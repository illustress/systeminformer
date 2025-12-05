/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Minimal MCP (Model Context Protocol) server implementation.
 * Handles raw JSON-RPC 2.0 over stdio (newline-delimited JSON).
 */

#include <ph.h>
#include <json.h>
#include <thirdparty.h>
#include <errno.h>
#include <ctype.h>
#include "mcp_server.h"
#include "tool_handlers.h"

// Debug logging state
BOOLEAN McpDebugLoggingEnabled = TRUE;
static HANDLE McpDebugLogHandle = INVALID_HANDLE_VALUE;
static SRWLOCK McpDebugLogLock = SRWLOCK_INIT;

// Tool registry
#define MCP_MAX_TOOLS 32
static MCP_TOOL_REGISTRATION McpToolTable[MCP_MAX_TOOLS];
static ULONG McpToolCount = 0;

// Format detection and buffers
#define MCP_BUFFER_SIZE (64 * 1024)
#define MCP_MAX_REQUEST_SIZE (4 * 1024 * 1024) // 4 MiB maximum
#define MCP_MAX_HEADER_SIZE (16 * 1024) // 16 KiB maximum header size

static BOOLEAN McpRawJsonMode = FALSE;
static BOOLEAN McpFormatDetected = FALSE;

// Line buffer for raw JSON mode (newline-delimited)
static CHAR McpLineBuffer[65536];
static ULONG McpLineBufferPos = 0;

// Read buffer for MCP stdio framing mode
typedef struct _MCP_READ_BUFFER
{
    PUCHAR Buffer;
    ULONG Size;
    ULONG Capacity;
} MCP_READ_BUFFER, *PMCP_READ_BUFFER;

static MCP_READ_BUFFER McpReadBuffer = { 0 };

// Debug logging functions
VOID McpInitializeDebugLogging(
    VOID
    )
{
    WCHAR logPath[MAX_PATH];
    SYSTEMTIME st;

    GetLocalTime(&st);
    swprintf_s(logPath, ARRAYSIZE(logPath), L"mcp_server_simple_%04u%02u%02u_%02u%02u%02u.log",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    McpDebugLogHandle = CreateFileW(
        logPath,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
        );

    if (McpDebugLogHandle == INVALID_HANDLE_VALUE)
    {
        OutputDebugStringW(L"[mcp-server-simple] Failed to open log file; debugger output only.\r\n");
        return;
    }

    MCP_DEBUG_PRINTF("logging initialized (path=%ws)", logPath);
}

VOID McpShutdownDebugLogging(
    VOID
    )
{
    HANDLE logHandleToClose = INVALID_HANDLE_VALUE;

    if (McpDebugLoggingEnabled)
        MCP_DEBUG_PRINTF("logging shutdown requested");

    AcquireSRWLockExclusive(&McpDebugLogLock);
    logHandleToClose = McpDebugLogHandle;
    McpDebugLogHandle = INVALID_HANDLE_VALUE;
    ReleaseSRWLockExclusive(&McpDebugLogLock);

    if (logHandleToClose != INVALID_HANDLE_VALUE)
        CloseHandle(logHandleToClose);

    McpDebugLoggingEnabled = FALSE;
}

VOID McpDebugWriteLine(
    _In_z_ PCSTR Message
    )
{
    CHAR buffer[1024];
    SYSTEMTIME st;
    DWORD bytesWritten;
    SIZE_T messageLength;
    SIZE_T totalLength;

    GetLocalTime(&st);
    messageLength = strlen(Message);
    _snprintf_s(buffer, sizeof(buffer), _TRUNCATE,
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u] %s\r\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        Message);
    totalLength = strlen(buffer);

    OutputDebugStringA(buffer);

    if (McpDebugLogHandle != INVALID_HANDLE_VALUE)
    {
        AcquireSRWLockShared(&McpDebugLogLock);
        if (McpDebugLogHandle != INVALID_HANDLE_VALUE)
        {
            WriteFile(McpDebugLogHandle, buffer, (DWORD)totalLength, &bytesWritten, NULL);
            FlushFileBuffers(McpDebugLogHandle);
        }
        ReleaseSRWLockShared(&McpDebugLogLock);
    }
}

// Register a tool handler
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

// Find a registered tool by name
static PMCP_TOOL_REGISTRATION McpFindTool(
    _In_ PCSTR Name
    )
{
    for (ULONG i = 0; i < McpToolCount; i++)
    {
        if (_stricmp(McpToolTable[i].Name, Name) == 0)
            return &McpToolTable[i];
    }
    return NULL;
}

// Read a complete line (ending with \n) from stdin for raw JSON mode
static NTSTATUS McpReadLine(
    _Out_ PPH_STRING* Line
    )
{
    HANDLE stdinHandle = GetStdHandle(STD_INPUT_HANDLE);
    CHAR readBuffer[4096];
    DWORD bytesRead;
    PCHAR newlinePos;

    *Line = NULL;

    if (stdinHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    while (TRUE)
    {
        newlinePos = memchr(McpLineBuffer, '\n', McpLineBufferPos);
        if (newlinePos)
        {
            ULONG lineLength = (ULONG)(newlinePos - McpLineBuffer);
            *Line = PhConvertUtf8ToUtf16Ex(McpLineBuffer, lineLength);

            ULONG remaining = McpLineBufferPos - lineLength - 1;
            if (remaining > 0)
                memmove(McpLineBuffer, newlinePos + 1, remaining);
            McpLineBufferPos = remaining;

            return *Line ? STATUS_SUCCESS : STATUS_NO_MEMORY;
        }

        if (!ReadFile(stdinHandle, readBuffer, sizeof(readBuffer), &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
                return STATUS_END_OF_FILE;
            return PhDosErrorToNtStatus(error);
        }

        if (bytesRead == 0)
            return STATUS_END_OF_FILE;

        if (McpLineBufferPos + bytesRead >= sizeof(McpLineBuffer))
        {
            MCP_DEBUG_PRINTF("McpReadLine: buffer overflow");
            return STATUS_BUFFER_OVERFLOW;
        }

        memcpy(McpLineBuffer + McpLineBufferPos, readBuffer, bytesRead);
        McpLineBufferPos += bytesRead;
    }
}

// Read request with format detection (supports both raw JSON and MCP stdio framing)
static NTSTATUS McpReadRequest(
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
    ULONG i;
    BOOLEAN headerFound = FALSE;

    *RequestJson = NULL;

    if (stdinHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    // Step 1: Detect format on first request (peek at first byte)
    if (!McpFormatDetected)
    {
        UCHAR peekByte;
        DWORD peekBytesRead = 0;
        BOOLEAN hasData = FALSE;

        // Check if we have data in the line buffer (from previous raw JSON reads)
        if (McpLineBufferPos > 0)
        {
            peekByte = (UCHAR)McpLineBuffer[0];
            hasData = TRUE;
        }
        // Check if we have data in the read buffer (from previous MCP framing reads)
        else if (McpReadBuffer.Buffer && McpReadBuffer.Size > 0)
        {
            peekByte = McpReadBuffer.Buffer[0];
            hasData = TRUE;
        }
        // Otherwise, read one byte to detect format
        else
        {
            if (ReadFile(stdinHandle, &peekByte, 1, &peekBytesRead, NULL) && peekBytesRead == 1)
            {
                hasData = TRUE;
                // Store the byte back in the appropriate buffer
                if (peekByte == '{' || peekByte == '[')
                {
                    // Raw JSON mode - store in line buffer
                    McpLineBuffer[0] = (CHAR)peekByte;
                    McpLineBufferPos = 1;
                }
                else
                {
                    // MCP framing mode - store in read buffer
                    if (!McpReadBuffer.Buffer)
                    {
                        McpReadBuffer.Capacity = MCP_BUFFER_SIZE;
                        McpReadBuffer.Buffer = PhAllocate(McpReadBuffer.Capacity);
                        if (!McpReadBuffer.Buffer)
                            return STATUS_NO_MEMORY;
                    }
                    McpReadBuffer.Buffer[0] = peekByte;
                    McpReadBuffer.Size = 1;
                }
            }
        }

        if (hasData)
        {
            if (peekByte == '{' || peekByte == '[')
            {
                McpRawJsonMode = TRUE;
                MCP_DEBUG_PRINTF("McpReadRequest: detected raw JSON mode");
            }
            else
            {
                McpRawJsonMode = FALSE;
                MCP_DEBUG_PRINTF("McpReadRequest: detected MCP stdio framing mode");
            }
            McpFormatDetected = TRUE;
        }
        else
        {
            // No data available yet, default to MCP framing for backward compatibility
            McpRawJsonMode = FALSE;
            McpFormatDetected = TRUE;
            MCP_DEBUG_PRINTF("McpReadRequest: no data for detection, defaulting to MCP framing");
        }
    }

    // Step 2: Handle raw JSON mode (newline-delimited)
    if (McpRawJsonMode)
    {
        status = McpReadLine(RequestJson);
        if (NT_SUCCESS(status) && *RequestJson)
        {
            MCP_DEBUG_PRINTF(
                "McpReadRequest: raw JSON line read, size=%lu bytes",
                (ULONG)(*RequestJson)->Length
                );
        }
        return status;
    }

    // Step 3: MCP stdio framing mode - initialize buffer if needed
    if (!McpReadBuffer.Buffer)
    {
        McpReadBuffer.Capacity = MCP_BUFFER_SIZE;
        McpReadBuffer.Buffer = PhAllocate(McpReadBuffer.Capacity);
        if (!McpReadBuffer.Buffer)
            return STATUS_NO_MEMORY;
        McpReadBuffer.Size = 0;
    }

    // Step 4: Read until we find the double CRLF (end of headers)
    // Start from any leftover bytes from previous request
    while (!headerFound)
    {
        // Check if we already have a complete header in the buffer
        if (McpReadBuffer.Size >= 4)
        {
            for (i = 0; i <= McpReadBuffer.Size - 4; i++)
            {
                if (McpReadBuffer.Buffer[i] == '\r' &&
                    McpReadBuffer.Buffer[i + 1] == '\n' &&
                    McpReadBuffer.Buffer[i + 2] == '\r' &&
                    McpReadBuffer.Buffer[i + 3] == '\n')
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

        // Need more data - read from stdin
        if (!ReadFile(stdinHandle, buffer, sizeof(buffer), &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
                return STATUS_END_OF_FILE;
            return PhDosErrorToNtStatus(error);
        }

        if (bytesRead == 0)
            return STATUS_END_OF_FILE;

        // Resize buffer if needed
        if (McpReadBuffer.Size + bytesRead > McpReadBuffer.Capacity)
        {
            ULONG newCapacity = McpReadBuffer.Capacity * 2;
            PUCHAR newBuffer = PhReAllocate(McpReadBuffer.Buffer, newCapacity);
            if (!newBuffer)
                return STATUS_NO_MEMORY;
            McpReadBuffer.Buffer = newBuffer;
            McpReadBuffer.Capacity = newCapacity;
        }

        // Append to read buffer (respect header size limit)
        ULONG bytesToCopy = bytesRead;
        if (McpReadBuffer.Size + bytesRead > MCP_MAX_HEADER_SIZE)
        {
            if (McpReadBuffer.Size >= MCP_MAX_HEADER_SIZE)
            {
                bytesToCopy = 0;
            }
            else
            {
                ULONG remaining = MCP_MAX_HEADER_SIZE - McpReadBuffer.Size;
                bytesToCopy = (bytesRead > remaining) ? remaining : bytesRead;
            }
        }

        if (bytesToCopy > 0)
        {
            memcpy(McpReadBuffer.Buffer + McpReadBuffer.Size, buffer, bytesToCopy);
            McpReadBuffer.Size += bytesToCopy;
        }
    }

    // Step 5: Parse Content-Length header
    {
        PSTR headersStart = (PSTR)McpReadBuffer.Buffer;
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

                if (valuePtr >= lineEnd || !isdigit((unsigned char)*valuePtr))
                {
                    return STATUS_INVALID_PARAMETER;
                }

                errno = 0;
                parsedLength = strtoull(valuePtr, &endPtr, 10);

                if (valuePtr == endPtr ||
                    errno == ERANGE ||
                    parsedLength > ULONG_MAX)
                {
                    return STATUS_INVALID_PARAMETER;
                }

                contentLength = (ULONG)parsedLength;
                contentLengthFound = TRUE;
                MCP_DEBUG_PRINTF(
                    "McpReadRequest: Content-Length parsed as %lu bytes",
                    contentLength
                    );
                break;
            }

            if (lineEnd >= headersEnd)
                break;
            cursor = lineEnd + 2; // skip CRLF
        }
    }

    if (!contentLengthFound)
    {
        ULONG leftoverBytes = (McpReadBuffer.Size > jsonBodyStart) ? (McpReadBuffer.Size - jsonBodyStart) : 0;
        if (leftoverBytes > 0)
            memmove(McpReadBuffer.Buffer, McpReadBuffer.Buffer + jsonBodyStart, leftoverBytes);
        McpReadBuffer.Size = leftoverBytes;
        return STATUS_INVALID_PARAMETER;
    }

    if (contentLength == 0)
    {
        ULONG leftoverBytes = (McpReadBuffer.Size > jsonBodyStart) ? (McpReadBuffer.Size - jsonBodyStart) : 0;
        MCP_DEBUG_PRINTF("McpReadRequest: invalid Content-Length of zero");
        if (leftoverBytes > 0)
            memmove(McpReadBuffer.Buffer, McpReadBuffer.Buffer + jsonBodyStart, leftoverBytes);
        McpReadBuffer.Size = leftoverBytes;
        return STATUS_INVALID_PARAMETER;
    }

    if (contentLength > MCP_MAX_REQUEST_SIZE)
    {
        MCP_DEBUG_PRINTF(
            "McpReadRequest: request exceeds limit (%lu > %lu)",
            contentLength,
            (ULONG)MCP_MAX_REQUEST_SIZE
            );
        // Drain the oversized request to keep stream in sync
        ULONG remainingBytes = contentLength;
        ULONG bufferedBodyBytes = (McpReadBuffer.Size > jsonBodyStart) ? (McpReadBuffer.Size - jsonBodyStart) : 0;
        if (bufferedBodyBytes > remainingBytes)
            bufferedBodyBytes = remainingBytes;
        remainingBytes -= bufferedBodyBytes;

        while (remainingBytes > 0)
        {
            ULONG toRead = remainingBytes > sizeof(buffer) ? sizeof(buffer) : remainingBytes;
            if (!ReadFile(stdinHandle, buffer, toRead, &bytesRead, NULL))
            {
                DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE)
                    return STATUS_END_OF_FILE;
                return PhDosErrorToNtStatus(error);
            }
            if (bytesRead == 0)
                return STATUS_END_OF_FILE;
            if (bytesRead > remainingBytes)
                bytesRead = remainingBytes;
            remainingBytes -= bytesRead;
        }

        McpReadBuffer.Size = 0;
        return STATUS_INVALID_BUFFER_SIZE;
    }

    // Step 6: Collect JSON body (may already be partially in buffer)
    ULONG bufferedBodyBytes = (McpReadBuffer.Size > jsonBodyStart) ? (McpReadBuffer.Size - jsonBodyStart) : 0;
    ULONG remainingBytes = contentLength - bufferedBodyBytes;

    // Read remaining body bytes if needed
    while (remainingBytes > 0)
    {
        ULONG toRead = remainingBytes > sizeof(buffer) ? sizeof(buffer) : remainingBytes;

        if (!ReadFile(stdinHandle, buffer, toRead, &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
                return STATUS_END_OF_FILE;
            return PhDosErrorToNtStatus(error);
        }

        if (bytesRead == 0)
            return STATUS_END_OF_FILE;

        if (bytesRead > remainingBytes)
            bytesRead = remainingBytes;

        // Resize buffer if needed
        if (McpReadBuffer.Size + bytesRead > McpReadBuffer.Capacity)
        {
            ULONG newCapacity = McpReadBuffer.Capacity * 2;
            PUCHAR newBuffer = PhReAllocate(McpReadBuffer.Buffer, newCapacity);
            if (!newBuffer)
                return STATUS_NO_MEMORY;
            McpReadBuffer.Buffer = newBuffer;
            McpReadBuffer.Capacity = newCapacity;
        }

        memcpy(McpReadBuffer.Buffer + McpReadBuffer.Size, buffer, bytesRead);
        McpReadBuffer.Size += bytesRead;
        remainingBytes -= bytesRead;
    }

    // Step 7: Extract JSON body and convert to string
    PUCHAR jsonBytes = McpReadBuffer.Buffer + jsonBodyStart;
    *RequestJson = PhConvertUtf8ToUtf16Ex((PCSTR)jsonBytes, contentLength);

    // Step 8: Preserve any leftover bytes for next request
    ULONG totalRead = jsonBodyStart + contentLength;
    ULONG leftoverBytes = McpReadBuffer.Size - totalRead;
    if (leftoverBytes > 0)
    {
        memmove(McpReadBuffer.Buffer, McpReadBuffer.Buffer + totalRead, leftoverBytes);
    }
    McpReadBuffer.Size = leftoverBytes;

    if (!*RequestJson)
        return STATUS_NO_MEMORY;

    MCP_DEBUG_PRINTF(
        "McpReadRequest: completed payload size=%lu bytes",
        contentLength
        );

    return STATUS_SUCCESS;
}

// Write JSON response to stdout (supports both formats)
static NTSTATUS McpWriteResponse(
    _In_ PVOID JsonObject
    )
{
    HANDLE stdoutHandle = GetStdHandle(STD_OUTPUT_HANDLE);
    SIZE_T jsonLength;
    PCSTR jsonString;
    DWORD bytesWritten;
    CHAR headerBuffer[64];

    if (stdoutHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    jsonString = json_object_to_json_string_length(JsonObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (!jsonString || jsonLength == 0)
        return STATUS_UNSUCCESSFUL;

    if (McpRawJsonMode)
    {
        // Raw JSON mode: Write JSON body directly followed by newline
        WriteFile(stdoutHandle, jsonString, (ULONG)jsonLength, &bytesWritten, NULL);
        WriteFile(stdoutHandle, "\n", 1, &bytesWritten, NULL);
    }
    else
    {
        // MCP stdio framing mode: Write Content-Length header followed by JSON body
        _snprintf_s(headerBuffer, sizeof(headerBuffer), _TRUNCATE,
            "Content-Length: %llu\r\n\r\n", (ULONGLONG)jsonLength);
        WriteFile(stdoutHandle, headerBuffer, (ULONG)strlen(headerBuffer), &bytesWritten, NULL);
        WriteFile(stdoutHandle, jsonString, (ULONG)jsonLength, &bytesWritten, NULL);
    }

    FlushFileBuffers(stdoutHandle);
    return STATUS_SUCCESS;
}

// Create a JSON-RPC 2.0 response
static PVOID McpCreateResponse(
    _In_ PVOID Result,
    _In_opt_ PVOID IdObject
    )
{
    PVOID response = PhCreateJsonObject();
    if (!response)
        return NULL;

    PhAddJsonObject(response, "jsonrpc", "2.0");
    PhAddJsonObjectValue(response, "result", Result);

    if (IdObject)
    {
        json_object_get(IdObject);
        PhAddJsonObjectValue(response, "id", IdObject);
    }

    return response;
}

// Create a JSON-RPC 2.0 error response
static PVOID McpCreateErrorResponse(
    _In_ LONGLONG Code,
    _In_ PCSTR Message,
    _In_opt_ PVOID IdObject
    )
{
    PVOID response = PhCreateJsonObject();
    PVOID error = PhCreateJsonObject();

    if (!response || !error)
    {
        if (response) PhFreeJsonObject(response);
        if (error) PhFreeJsonObject(error);
        return NULL;
    }

    PhAddJsonObject(response, "jsonrpc", "2.0");
    PhAddJsonObjectInt64(error, "code", Code);
    PhAddJsonObject(error, "message", Message);
    PhAddJsonObjectValue(response, "error", error);

    if (IdObject)
    {
        json_object_get(IdObject);
        PhAddJsonObjectValue(response, "id", IdObject);
    }
    else
    {
        CHAR fallbackId[32];
        sprintf_s(fallbackId, sizeof(fallbackId), "err-%lld", Code);
        PhAddJsonObject(response, "id", fallbackId);
    }

    return response;
}

// Handle initialize request
static PVOID McpHandleInitialize(VOID)
{
    PVOID result = PhCreateJsonObject();
    PVOID capabilities = PhCreateJsonObject();
    PVOID tools = PhCreateJsonObject();
    PVOID serverInfo = PhCreateJsonObject();

    if (!result || !capabilities || !tools || !serverInfo)
        goto Cleanup;

    PhAddJsonObjectValue(capabilities, "tools", tools);
    PhAddJsonObjectValue(result, "capabilities", capabilities);
    PhAddJsonObject(result, "protocolVersion", "2024-11-05");
    PhAddJsonObject(serverInfo, "name", "Simple MCP Server");
    PhAddJsonObject(serverInfo, "version", "1.0.0");
    PhAddJsonObjectValue(result, "serverInfo", serverInfo);

    return result;

Cleanup:
    if (result) PhFreeJsonObject(result);
    if (capabilities) PhFreeJsonObject(capabilities);
    if (tools) PhFreeJsonObject(tools);
    if (serverInfo) PhFreeJsonObject(serverInfo);
    return NULL;
}

// Handle tools/list request
static PVOID McpHandleToolsList(VOID)
{
    PVOID result = PhCreateJsonObject();
    PVOID toolsArray = PhCreateJsonArray();

    if (!result || !toolsArray)
        goto Cleanup;

    for (ULONG i = 0; i < McpToolCount; i++)
    {
        PVOID toolObj = PhCreateJsonObject();
        PVOID inputSchema = PhCreateJsonObject();
        PVOID properties = PhCreateJsonObject();

        if (!toolObj || !inputSchema || !properties)
        {
            if (toolObj) PhFreeJsonObject(toolObj);
            if (inputSchema) PhFreeJsonObject(inputSchema);
            if (properties) PhFreeJsonObject(properties);
            continue;
        }

        PhAddJsonObject(toolObj, "name", McpToolTable[i].Name);
        PhAddJsonObject(toolObj, "description", McpToolTable[i].Description);
        PhAddJsonObject(inputSchema, "type", "object");
        PhAddJsonObjectValue(inputSchema, "properties", properties);
        PhAddJsonObjectValue(toolObj, "inputSchema", inputSchema);
        PhAddJsonArrayObject(toolsArray, toolObj);
    }

    PhAddJsonObjectValue(result, "tools", toolsArray);
    return result;

Cleanup:
    if (result) PhFreeJsonObject(result);
    if (toolsArray) PhFreeJsonObject(toolsArray);
    return NULL;
}

// Handle tools/call request
static PVOID McpHandleToolsCall(
    _In_ PVOID ParamsObject
    )
{
    PPH_STRING nameString;
    PPH_BYTES utf8Name;
    PMCP_TOOL_REGISTRATION tool;
    PPH_STRING toolResult;
    PVOID result = NULL;
    NTSTATUS status;

    MCP_DEBUG_PRINTF("McpHandleToolsCall: begin");

    nameString = PhGetJsonValueAsString(ParamsObject, "name");
    if (!nameString)
    {
        MCP_DEBUG_PRINTF("McpHandleToolsCall: missing name field");
        return NULL;
    }

    utf8Name = PhConvertUtf16ToUtf8Ex(nameString->Buffer, nameString->Length);
    PhDereferenceObject(nameString);
    if (!utf8Name)
    {
        MCP_DEBUG_PRINTF("McpHandleToolsCall: failed to convert name to UTF-8");
        return NULL;
    }

    MCP_DEBUG_PRINTF("McpHandleToolsCall: looking for tool=%s", utf8Name->Buffer);
    tool = McpFindTool(utf8Name->Buffer);
    PhDereferenceObject(utf8Name);

    if (!tool)
    {
        MCP_DEBUG_PRINTF("McpHandleToolsCall: tool not found");
        return NULL;
    }

    MCP_DEBUG_PRINTF("McpHandleToolsCall: invoking tool handler");
    toolResult = tool->Handler(PhGetJsonObject(ParamsObject, "arguments"));
    if (!toolResult)
    {
        MCP_DEBUG_PRINTF("McpHandleToolsCall: tool handler returned NULL");
        return NULL;
    }

    MCP_DEBUG_PRINTF("McpHandleToolsCall: tool handler returned string, length=%lu", (ULONG)(toolResult->Length / sizeof(WCHAR)));

    // Step 1: Convert tool result (JSON string) to UTF-8 for MCP content format
    // MCP protocol requires tool responses to be wrapped in content array with type="text"
    PPH_BYTES utf8Result = PhConvertUtf16ToUtf8Ex(toolResult->Buffer, toolResult->Length);
    PhDereferenceObject(toolResult);

    if (!utf8Result)
    {
        MCP_DEBUG_PRINTF("McpHandleToolsCall: failed to convert tool result to UTF-8");
        return NULL;
    }

    // Step 2: Create MCP content structure: { "content": [{ "type": "text", "text": "<json string>" }] }
    PVOID contentItem = PhCreateJsonObject();
    PVOID contentArray = PhCreateJsonArray();
    result = PhCreateJsonObject();

    if (!contentItem || !contentArray || !result)
    {
        MCP_DEBUG_PRINTF("McpHandleToolsCall: failed to create JSON objects for content structure");
        if (contentItem) PhFreeJsonObject(contentItem);
        if (contentArray) PhFreeJsonObject(contentArray);
        if (result) PhFreeJsonObject(result);
        PhDereferenceObject(utf8Result);
        return NULL;
    }

    // Step 3: Build content item with type="text" and text=<tool result as string>
    PhAddJsonObject(contentItem, "type", "text");
    PhAddJsonObject2(contentItem, "text", utf8Result->Buffer, utf8Result->Length);

    // Step 4: Add content item to array
    PhAddJsonArrayObject(contentArray, contentItem);

    // Step 5: Add content array to result
    PhAddJsonObjectValue(result, "content", contentArray);

    PhDereferenceObject(utf8Result);
    MCP_DEBUG_PRINTF("McpHandleToolsCall: successfully created MCP content structure");
    return result;
}

// Process a single JSON-RPC request
static NTSTATUS McpProcessRequest(
    _In_ PVOID RequestObject
    )
{
    PVOID paramsObj = PhGetJsonObject(RequestObject, "params");
    PVOID idObj = PhGetJsonObject(RequestObject, "id");
    PPH_STRING methodString;
    PPH_BYTES methodUtf8;
    PVOID result = NULL;
    PVOID response = NULL;
    BOOLEAN isNotification = (idObj == NULL);

    MCP_DEBUG_PRINTF("McpProcessRequest: begin");
    methodString = PhGetJsonValueAsString(RequestObject, "method");
    if (!methodString)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: missing method field");
        response = McpCreateErrorResponse(-32600, "Invalid Request", idObj);
        goto SendResponse;
    }

    methodUtf8 = PhConvertUtf16ToUtf8Ex(methodString->Buffer, methodString->Length);
    PhDereferenceObject(methodString);

    if (!methodUtf8)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: failed to convert method to UTF-8");
        response = McpCreateErrorResponse(-32603, "Internal error", idObj);
        goto SendResponse;
    }

    MCP_DEBUG_PRINTF("McpProcessRequest: method=%s", methodUtf8->Buffer);
    // Route to handler
    if (_stricmp(methodUtf8->Buffer, "initialize") == 0)
    {
        result = McpHandleInitialize();
    }
    else if (_stricmp(methodUtf8->Buffer, "notifications/initialized") == 0)
    {
        PhDereferenceObject(methodUtf8);
        return STATUS_SUCCESS;
    }
    else if (_stricmp(methodUtf8->Buffer, "tools/list") == 0)
    {
        result = McpHandleToolsList();
    }
    else if (_stricmp(methodUtf8->Buffer, "tools/call") == 0)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling tools/call");
        if (paramsObj)
        {
            result = McpHandleToolsCall(paramsObj);
            if (!result)
            {
                MCP_DEBUG_PRINTF("McpProcessRequest: tools/call failed");
                response = McpCreateErrorResponse(-32602, "Tool not found or invalid parameters", idObj);
                PhDereferenceObject(methodUtf8);
                goto SendResponse;
            }
            MCP_DEBUG_PRINTF("McpProcessRequest: tools/call succeeded");
        }
        else
        {
            MCP_DEBUG_PRINTF("McpProcessRequest: tools/call missing params");
            response = McpCreateErrorResponse(-32602, "Invalid params", idObj);
            PhDereferenceObject(methodUtf8);
            goto SendResponse;
        }
    }
    else
    {
        response = McpCreateErrorResponse(-32601, "Method not found", idObj);
        PhDereferenceObject(methodUtf8);
        goto SendResponse;
    }

    PhDereferenceObject(methodUtf8);

    if (result && !isNotification)
        response = McpCreateResponse(result, idObj);
    else if (result)
        PhFreeJsonObject(result);

SendResponse:
    if (response)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: sending response");
        McpWriteResponse(response);
        PhFreeJsonObject(response);
        MCP_DEBUG_PRINTF("McpProcessRequest: response sent");
    }
    else
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: no response to send (notification)");
    }

    MCP_DEBUG_PRINTF("McpProcessRequest: exit");
    return STATUS_SUCCESS;
}

// Main server loop
NTSTATUS McpServerRun(VOID)
{
    NTSTATUS status;
    PPH_STRING requestLine;
    PVOID requestObject;

    MCP_DEBUG_PRINTF("McpServerRun: registering tool handlers");
    McpRegisterToolHandlers();
    MCP_DEBUG_PRINTF("McpServerRun: registered %lu tools", McpToolCount);

    while (TRUE)
    {
        MCP_DEBUG_PRINTF("McpServerRun: waiting for request...");
        status = McpReadRequest(&requestLine);
        MCP_DEBUG_PRINTF("McpServerRun: McpReadRequest returned status 0x%08X", (ULONG)status);
        if (status == STATUS_END_OF_FILE)
        {
            MCP_DEBUG_PRINTF("McpServerRun: stdin closed");
            break;
        }
        if (status == STATUS_FILE_TOO_LARGE || status == STATUS_INVALID_BUFFER_SIZE)
        {
            MCP_DEBUG_PRINTF("McpServerRun: encountered oversized request");
            // Send error response
            PVOID errorResponse = McpCreateErrorResponse(-32600, "Request too large", NULL);
            if (errorResponse)
            {
                McpWriteResponse(errorResponse);
                PhFreeJsonObject(errorResponse);
            }
            continue;
        }
        if (status == STATUS_DATA_OVERRUN)
        {
            MCP_DEBUG_PRINTF("McpServerRun: header exceeded limit");
            PVOID errorResponse = McpCreateErrorResponse(-32600, "Headers too large", NULL);
            if (errorResponse)
            {
                McpWriteResponse(errorResponse);
                PhFreeJsonObject(errorResponse);
            }
            break;
        }
        if (status == STATUS_INVALID_PARAMETER || status == STATUS_INVALID_BUFFER_SIZE)
        {
            MCP_DEBUG_PRINTF("McpServerRun: invalid request framing");
            PVOID errorResponse = McpCreateErrorResponse(-32600, "Invalid Request", NULL);
            if (errorResponse)
            {
                McpWriteResponse(errorResponse);
                PhFreeJsonObject(errorResponse);
            }
            continue;
        }
        if (!NT_SUCCESS(status))
        {
            MCP_DEBUG_PRINTF("McpServerRun: read failed with status 0x%08X", (ULONG)status);
            break;
        }

        if (!requestLine || requestLine->Length == 0)
        {
            MCP_DEBUG_PRINTF("McpServerRun: received empty request, skipping");
            if (requestLine)
                PhDereferenceObject(requestLine);
            continue;
        }

        MCP_DEBUG_PRINTF("McpServerRun: parsing JSON request (length=%lu)", (ULONG)requestLine->Length);
        status = PhCreateJsonParserEx(&requestObject, requestLine, TRUE);
        PhDereferenceObject(requestLine);

        if (!NT_SUCCESS(status))
        {
            MCP_DEBUG_PRINTF("McpServerRun: JSON parsing failed with status 0x%08X", (ULONG)status);
            continue;
        }

        MCP_DEBUG_PRINTF("McpServerRun: processing request");
        McpProcessRequest(requestObject);
        MCP_DEBUG_PRINTF("McpServerRun: request processed");
        PhFreeJsonObject(requestObject);
    }

    MCP_DEBUG_PRINTF("McpServerRun: exiting with status 0x%08X", (ULONG)status);
    return status == STATUS_END_OF_FILE ? STATUS_SUCCESS : status;
}
