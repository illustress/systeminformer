/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>
#include <filestream.h>
#include <thirdparty.h>
#include <errno.h>

#include "mcp_server.h"
#include "tool_handlers.h"

static NTSTATUS McpWriteResponse(
    _In_ PPH_STRING ResponseJson
    );

static PVOID McpCreateErrorResponse(
    _In_ LONGLONG Code,
    _In_ PCSTR Message,
    _In_opt_ PVOID IdObject
    );

static NTSTATUS McpSendJsonObject(
    _In_ PVOID JsonObject
    );

// Helper to convert JSON object to UTF-16 string
static PPH_STRING McpJsonObjectToString(
    _In_ PVOID JsonObject
    )
{
    SIZE_T jsonLength;
    PCSTR jsonString;
    PPH_STRING result;

    jsonString = json_object_to_json_string_length(
        JsonObject,
        JSON_C_TO_STRING_PLAIN,
        &jsonLength
        );

    if (!jsonString || jsonLength == 0)
        return PhReferenceEmptyString();

    result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
    return result ? result : PhReferenceEmptyString();
}

#define MCP_MAX_REQUEST_SIZE (4 * 1024 * 1024) // 4 MiB maximum to prevent DoS attacks
#define MCP_MAX_HEADER_SIZE  (16 * 1024)       // 16 KiB maximum header size

static ULONG McpAdvanceCrlfState(
    _In_ ULONG CurrentState,
    _In_ UCHAR Byte
    )
{
    switch (CurrentState)
    {
    case 0:
        return Byte == '\r' ? 1 : 0;
    case 1:
        return Byte == '\n' ? 2 : (Byte == '\r' ? 1 : 0);
    case 2:
        return Byte == '\r' ? 3 : 0;
    case 3:
        return Byte == '\n' ? 4 : (Byte == '\r' ? 1 : 0);
    default:
        return 0;
    }
}

static ULONG McpInitCrlfStateFromTail(
    _In_reads_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length
    )
{
    ULONG state = 0;
    ULONG start = Length > 0 ? (Length >= 3 ? Length - 3 : 0) : 0;
    ULONG i;

    for (i = start; i < Length; i++)
        state = McpAdvanceCrlfState(state, Buffer[i]);

    return state;
}

static VOID McpSendErrorResponse(
    _In_ LONGLONG Code,
    _In_ PCSTR Message,
    _In_opt_ PVOID IdObject
    )
{
    PVOID responseObject;

    responseObject = McpCreateErrorResponse(Code, Message, IdObject);
    if (responseObject)
    {
        McpSendJsonObject(responseObject);
        PhFreeJsonObject(responseObject);
    }
}

#define MCP_MAX_TOOLS 32
#define MCP_BUFFER_SIZE (64 * 1024)

static MCP_TOOL_REGISTRATION McpToolTable[MCP_MAX_TOOLS];
static ULONG McpToolCount = 0;

static PVOID McpCreateErrorResponse(
    _In_ LONGLONG Code,
    _In_ PCSTR Message,
    _In_opt_ PVOID IdObject
    )
{
    PVOID responseObject;
    PVOID errorObject;

    // Step 1: Create response object with NULL check
    responseObject = PhCreateJsonObject();
    if (!responseObject)
        return NULL;

    PhAddJsonObject(responseObject, "jsonrpc", "2.0");

    // Step 2: Create error object with NULL check
    errorObject = PhCreateJsonObject();
    if (!errorObject)
    {
        PhFreeJsonObject(responseObject);
        return NULL;
    }

    PhAddJsonObjectInt64(errorObject, "code", Code);
    PhAddJsonObject(errorObject, "message", Message);
    PhAddJsonObjectValue(responseObject, "error", errorObject);

    if (IdObject)
    {
        json_object_get(IdObject);
        PhAddJsonObjectValue(responseObject, "id", IdObject);
    }
    else
    {
        PhAddJsonObjectValue(responseObject, "id", json_object_new_null());
    }

    return responseObject;
}

static NTSTATUS McpSendJsonObject(
    _In_ PVOID JsonObject
    )
{
    PPH_STRING responseJson;
    NTSTATUS status = STATUS_SUCCESS;

    responseJson = McpJsonObjectToString(JsonObject);
    if (responseJson && responseJson->Length > 0)
    {
        status = McpWriteResponse(responseJson);
        PhDereferenceObject(responseJson);
    }
    else
    {
        if (responseJson)
            PhDereferenceObject(responseJson);
        status = STATUS_INSUFFICIENT_RESOURCES;
    }

    return status;
}

VOID McpServerRegisterTool(
    _In_ PMCP_TOOL_REGISTRATION Registration
    )
{
    if (McpToolCount < MCP_MAX_TOOLS)
    {
        McpToolTable[McpToolCount] = *Registration;
        McpToolCount++;
    }
}

static PMCP_TOOL_REGISTRATION McpFindTool(
    _In_ PCSTR Name
    )
{
    ULONG i;

    for (i = 0; i < McpToolCount; i++)
    {
        if (_stricmp(McpToolTable[i].Name, Name) == 0)
            return &McpToolTable[i];
    }

    return NULL;
}

// Static rolling buffer to preserve leftover bytes between requests
static MCP_READ_BUFFER McpReadBuffer = { NULL, 0, 0 };

static NTSTATUS McpReadRequest(
    _Inout_ PMCP_READ_BUFFER ReadBuffer,
    _Out_ PPH_STRING* RequestJson
    )
{
    NTSTATUS status;
    HANDLE stdinHandle = GetStdHandle(STD_INPUT_HANDLE);
    UCHAR buffer[4096];
    DWORD bytesRead;
    ULONG contentLength = 0;
    BOOLEAN contentLengthFound = FALSE;
    ULONG headerEndOffset = 0;
    ULONG jsonBodyStart = 0;
    ULONG jsonBodyEnd = 0;
    PUCHAR jsonBytes = NULL;
    ULONG i;
    BOOLEAN headerFound = FALSE;
    BOOLEAN headerOverflow = FALSE;
    ULONG overflowMatchState = 0;
    ULONG overflowBodyBuffered = 0;

    if (stdinHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    // Step 1: Initialize buffer if needed.
    if (!ReadBuffer->Buffer)
    {
        ReadBuffer->Capacity = MCP_BUFFER_SIZE;
        ReadBuffer->Buffer = PhAllocate(ReadBuffer->Capacity);
        if (!ReadBuffer->Buffer)
            return STATUS_NO_MEMORY;
        ReadBuffer->Size = 0;
    }

    // Step 2: Read until we find the double CRLF (end of headers).
    // Start from any leftover bytes from previous request (already at buffer start).
    while (!headerFound)
    {
        // Check if we already have a complete header in the buffer.
        if (!headerOverflow && ReadBuffer->Size >= 4)
        {
            for (i = 0; i <= ReadBuffer->Size - 4; i++)
            {
                if (ReadBuffer->Buffer[i] == '\r' &&
                    ReadBuffer->Buffer[i + 1] == '\n' &&
                    ReadBuffer->Buffer[i + 2] == '\r' &&
                    ReadBuffer->Buffer[i + 3] == '\n')
                {
                    headerEndOffset = i;
                    jsonBodyStart = i + 4;
                    headerFound = TRUE;
                    break;
                }
            }
        }

        if (headerFound)
            break;

        // Step 3: Need more data - read from stdin.
        if (!ReadFile(stdinHandle, buffer, sizeof(buffer), &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
            {
                status = STATUS_END_OF_FILE;
                goto CleanupExit;
            }
            status = PhDosErrorToNtStatus(error);
            goto CleanupExit;
        }

        if (bytesRead == 0)
        {
            status = STATUS_END_OF_FILE;
            goto CleanupExit;
        }

        // Step 4: Resize buffer if needed (only if we're still storing header data).
        if (!headerOverflow && ReadBuffer->Size + bytesRead > ReadBuffer->Capacity)
        {
            ULONG newCapacity = ReadBuffer->Capacity * 2;
            PUCHAR newBuffer = PhReAllocate(ReadBuffer->Buffer, newCapacity);
            if (!newBuffer)
            {
                status = STATUS_NO_MEMORY;
                goto CleanupExit;
            }
            ReadBuffer->Buffer = newBuffer;
            ReadBuffer->Capacity = newCapacity;
        }

        // Step 5: Append to read buffer (respect header size limit).
        if (!headerOverflow)
        {
            ULONG bytesToCopy = bytesRead;

            if (ReadBuffer->Size + bytesRead > MCP_MAX_HEADER_SIZE)
            {
                if (ReadBuffer->Size >= MCP_MAX_HEADER_SIZE)
                {
                    bytesToCopy = 0;
                }
                else
                {
                    ULONG remaining = MCP_MAX_HEADER_SIZE - ReadBuffer->Size;
                    bytesToCopy = (bytesRead > remaining) ? remaining : bytesRead;
                }
                
                if (bytesToCopy < bytesRead)
                {
                    headerOverflow = TRUE;
                    overflowMatchState = McpInitCrlfStateFromTail(ReadBuffer->Buffer, ReadBuffer->Size);
                }
            }

            if (bytesToCopy > 0)
            {
                memcpy(ReadBuffer->Buffer + ReadBuffer->Size, buffer, bytesToCopy);
                ReadBuffer->Size += bytesToCopy;
            }

            if (headerOverflow && bytesToCopy < bytesRead)
            {
                ULONG i;

                for (i = bytesToCopy; i < bytesRead && !headerFound; i++)
                {
                    overflowMatchState = McpAdvanceCrlfState(overflowMatchState, buffer[i]);
                    if (overflowMatchState == 4)
                    {
                        headerFound = TRUE;
                        headerEndOffset = ReadBuffer->Size;
                        jsonBodyStart = ReadBuffer->Size;
                        overflowBodyBuffered = bytesRead - (i + 1);
                        break;
                    }
                }
            }
        }
        else
        {
            ULONG i;

            for (i = 0; i < bytesRead && !headerFound; i++)
            {
                overflowMatchState = McpAdvanceCrlfState(overflowMatchState, buffer[i]);
                if (overflowMatchState == 4)
                {
                    headerFound = TRUE;
                    headerEndOffset = ReadBuffer->Size;
                    jsonBodyStart = ReadBuffer->Size;
                    overflowBodyBuffered = bytesRead - (i + 1);
                    break;
                }
            }
        }
    }

    // Step 6: Parse Content-Length header (case-insensitive, anchored to start of line).
    {
        PSTR headersStart = (PSTR)ReadBuffer->Buffer;
        PSTR cursor = headersStart;
        PSTR headersEnd = headersStart + headerEndOffset;

        while (cursor < headersEnd)
        {
            PSTR lineEnd = cursor;
            while (lineEnd < headersEnd && !(*lineEnd == '\r' && lineEnd + 1 < headersEnd && lineEnd[1] == '\n'))
                lineEnd++;

            SIZE_T lineLength = lineEnd - cursor;
            if (lineLength >= 15 && _strnicmp(cursor, "Content-Length:", 15) == 0)
            {
                PSTR valuePtr = cursor + 15;
                PSTR endPtr;
                unsigned long long parsedLength;

                while (valuePtr < lineEnd && (*valuePtr == ' ' || *valuePtr == '\t'))
                    valuePtr++;

                // Check for invalid characters before parsing.
                if (valuePtr >= lineEnd || !isdigit((unsigned char)*valuePtr))
                {
                    status = STATUS_INVALID_PARAMETER;
                    goto CleanupExit;
                }

                errno = 0;
                parsedLength = strtoull(valuePtr, &endPtr, 10);

                if (valuePtr == endPtr ||
                    errno == ERANGE ||
                    parsedLength > ULONG_MAX)
                {
                    status = STATUS_INVALID_PARAMETER;
                    goto CleanupExit;
                }

                while (endPtr < lineEnd && (*endPtr == ' ' || *endPtr == '\t'))
                    endPtr++;

                if (endPtr != lineEnd)
                {
                    status = STATUS_INVALID_PARAMETER;
                    goto CleanupExit;
                }

                contentLength = (ULONG)parsedLength;
                contentLengthFound = TRUE;
                break;
            }

            if (lineEnd >= headersEnd)
                break;
            cursor = lineEnd + 2; // skip CRLF
        }
    }

    if (headerOverflow && !contentLengthFound)
    {
        ReadBuffer->Size = 0;
        status = STATUS_DATA_OVERRUN;
        goto CleanupExit;
    }

    if (contentLength == 0)
    {
        ULONG leftoverBytes = (ReadBuffer->Size > jsonBodyStart) ? (ReadBuffer->Size - jsonBodyStart) : 0;
        if (leftoverBytes > 0)
            memmove(ReadBuffer->Buffer, ReadBuffer->Buffer + jsonBodyStart, leftoverBytes);
        ReadBuffer->Size = leftoverBytes;
        status = STATUS_INVALID_PARAMETER;
        goto CleanupExit;
    }

    if (headerOverflow)
    {
        ULONG remainingBytes = contentLength;

        if (overflowBodyBuffered > remainingBytes)
            overflowBodyBuffered = remainingBytes;
        remainingBytes -= overflowBodyBuffered;

        // Drain remaining body bytes to keep stream in sync
        while (remainingBytes > 0)
        {
            ULONG toRead = remainingBytes > sizeof(buffer) ? sizeof(buffer) : remainingBytes;

            if (!ReadFile(stdinHandle, buffer, toRead, &bytesRead, NULL))
            {
                DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE)
                {
                    ReadBuffer->Size = 0;
                    status = STATUS_END_OF_FILE;
                    goto CleanupExit;
                }
                ReadBuffer->Size = 0;
                status = PhDosErrorToNtStatus(error);
                goto CleanupExit;
            }

            if (bytesRead == 0)
            {
                ReadBuffer->Size = 0;
                status = STATUS_END_OF_FILE;
                goto CleanupExit;
            }

            if (bytesRead > remainingBytes)
                bytesRead = remainingBytes;

            remainingBytes -= bytesRead;
        }

        // Clear buffer state completely after draining oversized request
        ReadBuffer->Size = 0;
        status = STATUS_INVALID_BUFFER_SIZE;
        goto CleanupExit;
    }

    // Step 7: Collect JSON body (may already be partially in readBuffer).
    jsonBodyEnd = jsonBodyStart + contentLength;

    if (contentLength > MCP_MAX_REQUEST_SIZE)
    {
        ULONG bufferedBodyBytes = (ReadBuffer->Size > jsonBodyStart) ? (ReadBuffer->Size - jsonBodyStart) : 0;
        ULONG remainingBytes = contentLength;

        if (bufferedBodyBytes > remainingBytes)
            bufferedBodyBytes = remainingBytes;

        remainingBytes -= bufferedBodyBytes;
        ReadBuffer->Size = 0;

        while (remainingBytes > 0)
        {
            ULONG toRead = remainingBytes > sizeof(buffer) ? sizeof(buffer) : remainingBytes;

            if (!ReadFile(stdinHandle, buffer, toRead, &bytesRead, NULL))
            {
                status = PhDosErrorToNtStatus(GetLastError());
                goto CleanupExit;
            }

            if (bytesRead == 0)
                break;

            if (bytesRead > remainingBytes)
                bytesRead = remainingBytes;

            remainingBytes -= bytesRead;
        }

        status = STATUS_FILE_TOO_LARGE;
        goto CleanupExit;
    }

    // Step 8: Check if we have the complete JSON body in the buffer.
    if (ReadBuffer->Size >= jsonBodyEnd)
    {
        // Complete request is in buffer.
        jsonBytes = PhAllocate(contentLength + 1);
        if (!jsonBytes)
        {
            status = STATUS_NO_MEMORY;
            goto CleanupExit;
        }
        memcpy(jsonBytes, ReadBuffer->Buffer + jsonBodyStart, contentLength);
        jsonBytes[contentLength] = 0;

        // Move leftover bytes to start of buffer for next request.
        if (ReadBuffer->Size > jsonBodyEnd)
        {
            ULONG leftoverBytes = ReadBuffer->Size - jsonBodyEnd;
            memmove(ReadBuffer->Buffer, ReadBuffer->Buffer + jsonBodyEnd, leftoverBytes);
            ReadBuffer->Size = leftoverBytes;
        }
        else
        {
            ReadBuffer->Size = 0;
        }
    }
    else
    {
        // Step 9: Need to read more data.
        jsonBytes = PhAllocate(contentLength + 1);
        if (!jsonBytes)
        {
            status = STATUS_NO_MEMORY;
            goto CleanupExit;
        }

        // Copy what we have.
        ULONG bytesFromBuffer = ReadBuffer->Size - jsonBodyStart;
        memcpy(jsonBytes, ReadBuffer->Buffer + jsonBodyStart, bytesFromBuffer);
        ULONG jsonBytesRead = bytesFromBuffer;

        // Read remaining bytes.
        while (jsonBytesRead < contentLength)
        {
            ULONG toRead = contentLength - jsonBytesRead;
            if (toRead > sizeof(buffer))
                toRead = sizeof(buffer);

            if (!ReadFile(stdinHandle, buffer, toRead, &bytesRead, NULL))
            {
                DWORD error = GetLastError();
                status = PhDosErrorToNtStatus(error);
                goto CleanupExit;
            }

            if (bytesRead == 0)
            {
                status = STATUS_END_OF_FILE;
                goto CleanupExit;
            }

            memcpy(jsonBytes + jsonBytesRead, buffer, bytesRead);
            jsonBytesRead += bytesRead;
        }
        jsonBytes[contentLength] = 0;

        // Clear buffer (all data consumed).
        ReadBuffer->Size = 0;
    }

    // Step 10: Convert UTF-8 to UTF-16.
    {
        DWORD conversionFlags = MB_ERR_INVALID_CHARS;
        int utf16Length = MultiByteToWideChar(CP_UTF8, conversionFlags, (PCSTR)jsonBytes, contentLength, NULL, 0);
        PWSTR utf16Buffer;

        if (utf16Length <= 0)
        {
            status = PhDosErrorToNtStatus(GetLastError());
            if (status == STATUS_NO_UNICODE_TRANSLATION)
                status = STATUS_DATA_ERROR;
            goto CleanupExit;
        }

        utf16Buffer = PhAllocate(utf16Length * sizeof(WCHAR));
        if (!utf16Buffer)
        {
            status = STATUS_NO_MEMORY;
            goto CleanupExit;
        }

        if (MultiByteToWideChar(CP_UTF8, conversionFlags, (PCSTR)jsonBytes, contentLength, utf16Buffer, utf16Length) == 0)
        {
            status = PhDosErrorToNtStatus(GetLastError());
            if (status == STATUS_NO_UNICODE_TRANSLATION)
                status = STATUS_DATA_ERROR;
            PhFree(utf16Buffer);
            goto CleanupExit;
        }

        *RequestJson = PhCreateStringEx(utf16Buffer, utf16Length * sizeof(WCHAR));
        PhFree(utf16Buffer);
        status = STATUS_SUCCESS;
    }

CleanupExit:
    if (jsonBytes)
        PhFree(jsonBytes);

    return status;
}

static NTSTATUS McpWriteResponse(
    _In_ PPH_STRING ResponseJson
    )
{
    NTSTATUS status;
    HANDLE stdoutHandle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD bytesWritten;
    PCHAR utf8Bytes = NULL;
    SIZE_T utf8Length = 0;
    CHAR contentLengthHeader[64];

    if (stdoutHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    // Step 1: Convert to UTF-8.
    status = PhConvertUtf16ToUtf8Size(&utf8Length, ResponseJson->sr.Buffer, ResponseJson->Length);
    if (!NT_SUCCESS(status))
        return status;

    utf8Bytes = PhAllocate(utf8Length);
    if (!utf8Bytes)
        return STATUS_NO_MEMORY;

    status = PhConvertUtf16ToUtf8Buffer(utf8Bytes, utf8Length, NULL, ResponseJson->sr.Buffer, ResponseJson->Length);
    if (!NT_SUCCESS(status))
        goto CleanupExit;

    // Step 2: Write Content-Length header (MCP stdio framing).
    sprintf_s(contentLengthHeader, sizeof(contentLengthHeader), "Content-Length: %llu\r\n\r\n", (unsigned long long)utf8Length);
    if (!WriteFile(stdoutHandle, contentLengthHeader, (ULONG)strlen(contentLengthHeader), &bytesWritten, NULL))
    {
        status = PhDosErrorToNtStatus(GetLastError());
        goto CleanupExit;
    }

    // Step 3: Write JSON body.
    if (WriteFile(stdoutHandle, utf8Bytes, (ULONG)utf8Length, &bytesWritten, NULL))
    {
        FlushFileBuffers(stdoutHandle);
        status = STATUS_SUCCESS;
    }
    else
    {
        status = PhDosErrorToNtStatus(GetLastError());
    }

CleanupExit:
    if (utf8Bytes)
        PhFree(utf8Bytes);

    return status;
}

static NTSTATUS McpProcessRequest(
    _In_ PVOID RequestJsonObject,
    _Out_ PBOOLEAN IsNotification,
    _Outptr_result_maybenull_ PVOID* ResponseObject
    )
{
    NTSTATUS status;
    PVOID methodObject;
    PVOID paramsObject;
    PVOID idObject = NULL;
    PPH_STRING methodString = NULL;
    PMCP_TOOL_REGISTRATION tool;
    PVOID builtResponse = NULL;
    PVOID resultObject = NULL;
    BOOLEAN isNotification = FALSE;

    *IsNotification = FALSE;
    *ResponseObject = NULL;

    // Step 1: Capture id up front for potential error responses.
    idObject = PhGetJsonObject(RequestJsonObject, "id");

    if (!idObject)
    {
        isNotification = TRUE;
        *IsNotification = TRUE;
    }

    // Step 2: Parse JSON-RPC request.
    methodObject = PhGetJsonObject(RequestJsonObject, "method");
    if (!methodObject)
    {
        if (!isNotification)
            builtResponse = McpCreateErrorResponse(-32600, "Invalid Request", idObject);
        status = STATUS_INVALID_PARAMETER;
        goto ReturnResponse;
    }

    // Step 3: Get method string - methodObject is a JSON string object.
    methodString = PhGetJsonObjectString(methodObject);
    if (!methodString || methodString->Length == 0)
    {
        if (!isNotification)
            builtResponse = McpCreateErrorResponse(-32600, "Invalid Request", idObject);
        status = STATUS_INVALID_PARAMETER;
        goto ReturnResponse;
    }

    paramsObject = PhGetJsonObject(RequestJsonObject, "params");

    // Step 4: Convert method string to UTF-8 for comparison.
    PSTR utf8Method = NULL;
    {
        int utf8Length = WideCharToMultiByte(CP_UTF8, 0, PhGetString(methodString), (int)(methodString->Length / sizeof(WCHAR)), NULL, 0, NULL, NULL);

        if (utf8Length > 0)
            utf8Method = PhAllocate(utf8Length + 1);

        if (!utf8Method && utf8Length > 0)
        {
            if (!isNotification)
                builtResponse = McpCreateErrorResponse(-32603, "Internal error: out of memory", idObject);
            status = STATUS_NO_MEMORY;
            goto ReturnResponse;
        }

        if (utf8Method)
        {
            if (WideCharToMultiByte(CP_UTF8, 0, PhGetString(methodString), (int)(methodString->Length / sizeof(WCHAR)), utf8Method, utf8Length, NULL, NULL) > 0)
            {
                utf8Method[utf8Length] = 0;
            }
        }
    }

    // Step 5: Handle MCP protocol methods.
    if (utf8Method && _stricmp(utf8Method, "initialize") == 0)
    {
        // Handle initialize request - return server capabilities.
        resultObject = PhCreateJsonObject();
        if (resultObject)
        {
            PVOID capabilities = PhCreateJsonObject();
            if (capabilities)
            {
                PVOID tools = PhCreateJsonObject();
                if (tools)
                {
                    PhAddJsonObjectValue(capabilities, "tools", tools);
                }
                PVOID experimental = PhCreateJsonObject();
                if (experimental)
                {
                    PhAddJsonObjectValue(capabilities, "experimental", experimental);
                }
                PhAddJsonObjectValue(resultObject, "capabilities", capabilities);
            }
            PhAddJsonObject(resultObject, "protocolVersion", "2024-11-05");
            PVOID serverInfo = PhCreateJsonObject();
            if (serverInfo)
            {
                PhAddJsonObject(serverInfo, "name", "System Informer MCP Server");
                PhAddJsonObject(serverInfo, "version", "1.0.0");
                PhAddJsonObjectValue(resultObject, "serverInfo", serverInfo);
            }
        }
        status = resultObject ? STATUS_SUCCESS : STATUS_NO_MEMORY;
    }
    else if (utf8Method && _stricmp(utf8Method, "tools/list") == 0)
    {
        // Handle tools/list request - return list of registered tools.
        resultObject = PhCreateJsonObject();
        if (resultObject)
        {
            PVOID toolsArray = PhCreateJsonArray();
            if (toolsArray)
            {
                ULONG i;
                for (i = 0; i < McpToolCount; i++)
                {
                    PVOID toolObject = PhCreateJsonObject();
                    if (toolObject)
                    {
                        PhAddJsonObject(toolObject, "name", McpToolTable[i].Name);
                        PhAddJsonObject(toolObject, "description", McpToolTable[i].Description);
                        PhAddJsonObjectValue(toolsArray, NULL, toolObject);
                    }
                }
                PhAddJsonObjectValue(resultObject, "tools", toolsArray);
            }
        }
        status = resultObject ? STATUS_SUCCESS : STATUS_NO_MEMORY;
    }
    else if (utf8Method && _stricmp(utf8Method, "tools/call") == 0)
    {
        // Handle tools/call request - extract tool name from params and call handler.
        if (!paramsObject)
        {
            if (!isNotification)
                builtResponse = McpCreateErrorResponse(-32602, "Invalid params", idObject);
            status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            PVOID nameObject = PhGetJsonObject(paramsObject, "name");
            PPH_STRING nameString = NULL;
            
            if (nameObject)
                nameString = PhGetJsonObjectString(nameObject);
            
            if (!nameString || nameString->Length == 0)
            {
                if (!isNotification)
                    builtResponse = McpCreateErrorResponse(-32602, "Invalid params: missing 'name'", idObject);
                status = STATUS_INVALID_PARAMETER;
                if (nameString)
                    PhDereferenceObject(nameString);
            }
            else
            {
                // Convert tool name to UTF-8 and find handler.
                int nameUtf8Length = WideCharToMultiByte(CP_UTF8, 0, PhGetString(nameString), (int)(nameString->Length / sizeof(WCHAR)), NULL, 0, NULL, NULL);
                PSTR nameUtf8 = NULL;
                
                if (nameUtf8Length > 0)
                    nameUtf8 = PhAllocate(nameUtf8Length + 1);
                
                if (nameUtf8)
                {
                    if (WideCharToMultiByte(CP_UTF8, 0, PhGetString(nameString), (int)(nameString->Length / sizeof(WCHAR)), nameUtf8, nameUtf8Length, NULL, NULL) > 0)
                    {
                        nameUtf8[nameUtf8Length] = 0;
                        tool = McpFindTool(nameUtf8);
                    }
                    PhFree(nameUtf8);
                }
                
                PhDereferenceObject(nameString);
                
                if (!tool)
                {
                    if (!isNotification)
                        builtResponse = McpCreateErrorResponse(-32601, "Tool not found", idObject);
                    status = STATUS_INVALID_PARAMETER;
                }
                else
                {
                    // Extract arguments from params.
                    PVOID arguments = PhGetJsonObject(paramsObject, "arguments");
                    status = tool->Handler(arguments, &resultObject);
                }
            }
        }
    }
    else
    {
        // Step 6: Try to find tool handler by direct method name (backward compatibility).
        tool = NULL;
        if (utf8Method)
        {
            tool = McpFindTool(utf8Method);
        }

        if (!tool)
        {
            if (!isNotification)
            {
                builtResponse = McpCreateErrorResponse(-32601, "Method not found", idObject);
            }
            status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            // Call tool handler.
            status = tool->Handler(paramsObject, &resultObject);
        }
    }

    // Step 7: Build response if we have a result (for initialize, tools/list, or successful tool calls).
    if (resultObject && !isNotification && !builtResponse)
    {
        builtResponse = PhCreateJsonObject();
        if (builtResponse)
        {
            PhAddJsonObject(builtResponse, "jsonrpc", "2.0");
            PhAddJsonObjectValue(builtResponse, "result", resultObject);
            if (idObject)
            {
                json_object_get(idObject);
                PhAddJsonObjectValue(builtResponse, "id", idObject);
            }
            else
            {
                PhAddJsonObjectValue(builtResponse, "id", json_object_new_null());
            }
            status = STATUS_SUCCESS;
        }
        else
        {
            PhFreeJsonObject(resultObject);
            status = STATUS_NO_MEMORY;
        }
    }
    else if (tool && !isNotification && !builtResponse)
    {
        // Step 8: Build response for tool calls that didn't produce a result object yet.
        builtResponse = PhCreateJsonObject();
        if (!builtResponse)
        {
            if (resultObject)
                PhFreeJsonObject(resultObject);
            status = STATUS_NO_MEMORY;
            goto ReturnResponse;
        }

        PhAddJsonObject(builtResponse, "jsonrpc", "2.0");
        if (NT_SUCCESS(status))
        {
            if (resultObject)
                PhAddJsonObjectValue(builtResponse, "result", resultObject);
        }
        else
        {
            CHAR errorMessage[64];
            PVOID errorObject;

            errorObject = PhCreateJsonObject();
            if (!errorObject)
            {
                PhFreeJsonObject(builtResponse);
                if (resultObject)
                    PhFreeJsonObject(resultObject);
                status = STATUS_NO_MEMORY;
                goto ReturnResponse;
            }

            PhAddJsonObjectInt64(errorObject, "code", status);
            sprintf_s(errorMessage, sizeof(errorMessage), "Tool execution failed (status 0x%08X)", (ULONG)status);
            PhAddJsonObject(errorObject, "message", errorMessage);
            PhAddJsonObjectValue(builtResponse, "error", errorObject);
        }
        if (idObject)
        {
            json_object_get(idObject);
            PhAddJsonObjectValue(builtResponse, "id", idObject);
        }
        else
        {
            PhAddJsonObjectValue(builtResponse, "id", json_object_new_null());
        }
    }
    else if (resultObject && isNotification)
    {
        // No response will be sent for notifications; free the serialized result.
        PhFreeJsonObject(resultObject);
        resultObject = NULL;
    }

ReturnResponse:
    if (utf8Method)
        PhFree(utf8Method);
    if (methodString)
        PhDereferenceObject(methodString);

    if (builtResponse)
    {
        *ResponseObject = builtResponse;
        builtResponse = NULL;
    }

    return status;
}

NTSTATUS McpServerRun(
    VOID
    )
{
    NTSTATUS status;
    NTSTATUS finalStatus = STATUS_SUCCESS;
    PPH_STRING requestJson = NULL;
    PVOID requestObject = NULL;

    // Step 1: Register all tools.
    McpRegisterAllTools();

    // Step 2: Main loop - read requests from stdin, process, write responses to stdout.
    while (TRUE)
    {
        BOOLEAN isNotification = FALSE;

        // Step 3: Read request.
        status = McpReadRequest(&McpReadBuffer, &requestJson);
        if (status == STATUS_END_OF_FILE)
        {
            finalStatus = STATUS_SUCCESS;
            break;
        }
        if (status == STATUS_FILE_TOO_LARGE)
        {
            McpSendErrorResponse(-32600, "Request too large", NULL);
            continue;
        }
        if (status == STATUS_DATA_OVERRUN)
        {
            McpSendErrorResponse(-32600, "Headers too large", NULL);
            finalStatus = status;
            break;
        }
        if (status == STATUS_INVALID_PARAMETER || status == STATUS_INVALID_BUFFER_SIZE)
        {
            McpSendErrorResponse(-32600, "Invalid Request", NULL);
            continue;
        }
        if (status == STATUS_DATA_ERROR)
        {
            McpSendErrorResponse(-32700, "Parse error", NULL);
            continue;
        }
        if (!NT_SUCCESS(status))
        {
            finalStatus = status;
            break;
        }

        // Step 4: Parse JSON directly from UTF-16 payload.
        status = PhCreateJsonParserEx(&requestObject, requestJson, TRUE);

        if (NT_SUCCESS(status) && requestObject)
        {
            PH_JSON_OBJECT_TYPE objectType = PhGetJsonObjectType(requestObject);

            if (objectType == PH_JSON_OBJECT_TYPE_ARRAY)
            {
                size_t batchCount = json_object_array_length(requestObject);

                if (batchCount == 0)
                {
                    McpSendErrorResponse(-32600, "Invalid Request", NULL);
                }
                else
                {
                    size_t batchIndex;
                    PVOID batchResponseArray = json_object_new_array();

                    for (batchIndex = 0; batchIndex < batchCount; batchIndex++)
                    {
                        PVOID batchEntry = json_object_array_get_idx(requestObject, (int)batchIndex);
                        PVOID batchResponseObject = NULL;
                        BOOLEAN batchNotification = FALSE;

                        if (!batchEntry || json_object_get_type(batchEntry) != json_type_object)
                        {
                            PVOID errorResponse = McpCreateErrorResponse(-32600, "Invalid Request", NULL);
                            if (errorResponse)
                                json_object_array_add(batchResponseArray, errorResponse);
                            continue;
                        }

                        (VOID)McpProcessRequest(batchEntry, &batchNotification, &batchResponseObject);

                        if (batchResponseObject)
                        {
                            json_object_array_add(batchResponseArray, batchResponseObject);
                        }
                    }

                    if (json_object_array_length(batchResponseArray) > 0)
                    {
                        McpSendJsonObject(batchResponseArray);
                    }

                    json_object_put(batchResponseArray);
                }
            }
            else if (objectType == PH_JSON_OBJECT_TYPE_OBJECT)
            {
                PVOID responseObject = NULL;

                status = McpProcessRequest(requestObject, &isNotification, &responseObject);
                if (responseObject)
                {
                    McpSendJsonObject(responseObject);
                    PhFreeJsonObject(responseObject);
                }
            }
            else
            {
                McpSendErrorResponse(-32600, "Invalid Request", NULL);
            }

            PhFreeJsonObject(requestObject);
            requestObject = NULL;
        }
        else
        {
            // Parse error - send JSON-RPC parse error response.
            McpSendErrorResponse(-32700, "Parse error", NULL);
        }

        if (requestJson)
        {
            PhDereferenceObject(requestJson);
            requestJson = NULL;
        }
    }

    // Step 5: Cleanup rolling buffer.
    if (McpReadBuffer.Buffer)
    {
        PhFree(McpReadBuffer.Buffer);
        McpReadBuffer.Buffer = NULL;
        McpReadBuffer.Size = 0;
        McpReadBuffer.Capacity = 0;
    }

    return finalStatus;
}
