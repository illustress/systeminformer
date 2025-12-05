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
#include <stdio.h>
#include <excpt.h>

#include "mcp_server.h"
#include "tool_handlers.h"

BOOLEAN McpDebugLoggingEnabled = FALSE;

static HANDLE McpDebugLogHandle = INVALID_HANDLE_VALUE;
static SRWLOCK McpDebugLogLock = SRWLOCK_INIT;
static PWSTR McpDebugLogPath = NULL;
static const WCHAR McpDefaultLogFileName[] = L"mcp_server.log";

static BOOLEAN McpParseBooleanEnvironmentVariable(
    _In_ PCWSTR VariableName,
    _Out_ PBOOLEAN ParsedValue
    )
{
    DWORD requiredLength;
    PWSTR valueBuffer = NULL;
    BOOLEAN result = FALSE;

    requiredLength = GetEnvironmentVariableW(VariableName, NULL, 0);
    if (requiredLength == 0)
    {
        if (GetLastError() == ERROR_ENVVAR_NOT_FOUND)
            return FALSE;
        return FALSE;
    }

    valueBuffer = HeapAlloc(GetProcessHeap(), 0, requiredLength * sizeof(WCHAR));
    if (!valueBuffer)
        return FALSE;

    if (GetEnvironmentVariableW(VariableName, valueBuffer, requiredLength) == 0)
    {
        HeapFree(GetProcessHeap(), 0, valueBuffer);
        return FALSE;
    }

    if (_wcsicmp(valueBuffer, L"0") == 0 ||
        _wcsicmp(valueBuffer, L"false") == 0 ||
        _wcsicmp(valueBuffer, L"no") == 0 ||
        _wcsicmp(valueBuffer, L"off") == 0 ||
        _wcsicmp(valueBuffer, L"disable") == 0 ||
        _wcsicmp(valueBuffer, L"disabled") == 0)
    {
        *ParsedValue = FALSE;
    }
    else
    {
        *ParsedValue = TRUE;
    }

    result = TRUE;
    HeapFree(GetProcessHeap(), 0, valueBuffer);
    return result;
}

static BOOLEAN McpAssignLogPath(
    VOID
    )
{
    DWORD requiredLength;

    if (McpDebugLogPath)
        return TRUE;

    requiredLength = GetEnvironmentVariableW(L"MCP_SERVER_LOG_PATH", NULL, 0);
    if (requiredLength > 0)
    {
        PWSTR pathBuffer = HeapAlloc(GetProcessHeap(), 0, requiredLength * sizeof(WCHAR));
        if (!pathBuffer)
            return FALSE;

        if (GetEnvironmentVariableW(L"MCP_SERVER_LOG_PATH", pathBuffer, requiredLength) == 0)
        {
            HeapFree(GetProcessHeap(), 0, pathBuffer);
            return FALSE;
        }

        McpDebugLogPath = pathBuffer;
        return TRUE;
    }

    if (GetLastError() != ERROR_ENVVAR_NOT_FOUND)
        return FALSE;

    {
        SIZE_T defaultLength = ARRAYSIZE(McpDefaultLogFileName);
        PWSTR defaultBuffer = HeapAlloc(GetProcessHeap(), 0, defaultLength * sizeof(WCHAR));
        if (!defaultBuffer)
            return FALSE;
        wcscpy_s(defaultBuffer, defaultLength, McpDefaultLogFileName);
        McpDebugLogPath = defaultBuffer;
    }

    return TRUE;
}

// This routine initializes opt-in logging controlled via environment variables to help debug MCP traffic.
VOID McpInitializeDebugLogging(
    VOID
    )
{
    BOOLEAN requestedLoggingEnabled;

    // Step 1: Determine requested logging state.
    if (McpParseBooleanEnvironmentVariable(L"MCP_SERVER_LOG", &requestedLoggingEnabled))
    {
        McpDebugLoggingEnabled = requestedLoggingEnabled;
    }
    else
    {
        McpDebugLoggingEnabled = TRUE;
    }

    if (!McpDebugLoggingEnabled)
        return;

    // Step 2: Resolve log path from environment or fall back to the default file name.
    if (!McpAssignLogPath())
    {
        McpDebugLoggingEnabled = FALSE;
        return;
    }

    // Step 3: Open (or create) the log file in append mode so repeated runs preserve earlier traces.
    McpDebugLogHandle = CreateFileW(
        McpDebugLogPath,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
        );

    if (McpDebugLogHandle == INVALID_HANDLE_VALUE)
    {
        // Fall back to debugger output even if the file cannot be opened.
        OutputDebugStringW(L"[mcp-server] Failed to open log file; debugger output only.\r\n");
        return;
    }

    // Step 4: Seek to the end before writing new entries (FILE_APPEND_DATA already enforces this, but this
    // explicit call keeps the intent obvious).
    SetFilePointer(McpDebugLogHandle, 0, NULL, FILE_END);

    MCP_DEBUG_PRINTF("logging initialized (path=%ws)", McpDebugLogPath);
}

// This routine shuts logging down and closes the log handle so callers can rename or delete the trace.
VOID McpShutdownDebugLogging(
    VOID
    )
{
    HANDLE logHandleToClose = INVALID_HANDLE_VALUE;

    if (McpDebugLoggingEnabled)
        MCP_DEBUG_PRINTF("logging shutdown requested");

    // Step 1: Preserve the handle locally so we can close it outside the lock.
    AcquireSRWLockExclusive(&McpDebugLogLock);
    logHandleToClose = McpDebugLogHandle;
    McpDebugLogHandle = INVALID_HANDLE_VALUE;
    ReleaseSRWLockExclusive(&McpDebugLogLock);

    // Step 2: Close after releasing the lock to avoid holding it during kernel transitions.
    if (logHandleToClose != INVALID_HANDLE_VALUE)
        CloseHandle(logHandleToClose);

    // Step 3: Release path storage for deterministic cleanup.
    if (McpDebugLogPath)
    {
        HeapFree(GetProcessHeap(), 0, McpDebugLogPath);
        McpDebugLogPath = NULL;
    }

    McpDebugLoggingEnabled = FALSE;
}

// This helper writes a timestamped log entry to the configured sink (file plus debugger output when available).
VOID McpDebugWriteLine(
    _In_z_ PCSTR Message
    )
{
    SYSTEMTIME currentTime;
    CHAR formattedLine[1024];
    SIZE_T formattedLength;

    if (!McpDebugLoggingEnabled || !Message)
        return;

    // Step 1: Capture a millisecond-resolution timestamp for the log prefix.
    GetLocalTime(&currentTime);

    // Step 2: Format the final line, including process/thread identifiers for multi-agent diagnostics.
    _snprintf_s(
        formattedLine,
        sizeof(formattedLine),
        _TRUNCATE,
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u][pid %lu][tid %lu] %s",
        currentTime.wYear,
        currentTime.wMonth,
        currentTime.wDay,
        currentTime.wHour,
        currentTime.wMinute,
        currentTime.wSecond,
        currentTime.wMilliseconds,
        GetCurrentProcessId(),
        GetCurrentThreadId(),
        Message
        );

    formattedLength = strnlen_s(formattedLine, sizeof(formattedLine));

    // Step 3: Persist to the log file when available.
    AcquireSRWLockExclusive(&McpDebugLogLock);
    if (McpDebugLogHandle != INVALID_HANDLE_VALUE)
    {
        DWORD bytesWritten;
        WriteFile(McpDebugLogHandle, formattedLine, (DWORD)formattedLength, &bytesWritten, NULL);
        WriteFile(McpDebugLogHandle, "\r\n", 2, &bytesWritten, NULL);
        FlushFileBuffers(McpDebugLogHandle);
    }
    ReleaseSRWLockExclusive(&McpDebugLogLock);

    // Step 4: Mirror the message to the debugger so developers attached to the process can see it live.
    OutputDebugStringA(formattedLine);
    OutputDebugStringA("\r\n");
}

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

    MCP_DEBUG_PRINTF(
        "McpSendErrorResponse: code=%lld message=%s",
        Code,
        Message ? Message : "<null>"
        );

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

// Format detection and mode tracking
static BOOLEAN McpRawJsonMode = FALSE;
static BOOLEAN McpFormatDetected = FALSE;

// Line buffer for raw JSON mode (newline-delimited)
static CHAR McpLineBuffer[65536];
static ULONG McpLineBufferPos = 0;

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
        // Step 1: Check if we already have a complete line in the buffer
        newlinePos = memchr(McpLineBuffer, '\n', McpLineBufferPos);
        if (newlinePos)
        {
            ULONG lineLength = (ULONG)(newlinePos - McpLineBuffer);
            *Line = PhConvertUtf8ToUtf16Ex(McpLineBuffer, lineLength);

            // Step 2: Remove the processed line from buffer
            ULONG remaining = McpLineBufferPos - lineLength - 1;
            if (remaining > 0)
                memmove(McpLineBuffer, newlinePos + 1, remaining);
            McpLineBufferPos = remaining;

            return *Line ? STATUS_SUCCESS : STATUS_NO_MEMORY;
        }

        // Step 3: Read more data from stdin
        if (!ReadFile(stdinHandle, readBuffer, sizeof(readBuffer), &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
                return STATUS_END_OF_FILE;
            return PhDosErrorToNtStatus(error);
        }

        if (bytesRead == 0)
            return STATUS_END_OF_FILE;

        // Step 4: Check for buffer overflow
        if (McpLineBufferPos + bytesRead >= sizeof(McpLineBuffer))
        {
            MCP_DEBUG_PRINTF("McpReadLine: buffer overflow");
            return STATUS_BUFFER_OVERFLOW;
        }

        // Step 5: Append to line buffer
        memcpy(McpLineBuffer + McpLineBufferPos, readBuffer, bytesRead);
        McpLineBufferPos += bytesRead;
    }
}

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
        else if (ReadBuffer->Buffer && ReadBuffer->Size > 0)
        {
            peekByte = ReadBuffer->Buffer[0];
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
                    if (!ReadBuffer->Buffer)
                    {
                        ReadBuffer->Capacity = MCP_BUFFER_SIZE;
                        ReadBuffer->Buffer = PhAllocate(ReadBuffer->Capacity);
                        if (!ReadBuffer->Buffer)
                            return STATUS_NO_MEMORY;
                    }
                    ReadBuffer->Buffer[0] = peekByte;
                    ReadBuffer->Size = 1;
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

    // Step 3: MCP stdio framing mode (existing logic)
    // Initialize buffer if needed.
    if (!ReadBuffer->Buffer)
    {
        ReadBuffer->Capacity = MCP_BUFFER_SIZE;
        ReadBuffer->Buffer = PhAllocate(ReadBuffer->Capacity);
        if (!ReadBuffer->Buffer)
            return STATUS_NO_MEMORY;
        ReadBuffer->Size = 0;
    }

    // Step 4: Read until we find the double CRLF (end of headers).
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

        // Step 5: Need more data - read from stdin.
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

        // Step 6: Resize buffer if needed (only if we're still storing header data).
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

        // Step 7: Append to read buffer (respect header size limit).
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

    // Step 8: Parse Content-Length header (case-insensitive, anchored to start of line).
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

    if (headerOverflow && !contentLengthFound)
    {
        ReadBuffer->Size = 0;
        MCP_DEBUG_PRINTF("McpReadRequest: header overflow without Content-Length");
        status = STATUS_DATA_OVERRUN;
        goto CleanupExit;
    }

    if (contentLength == 0)
    {
        ULONG leftoverBytes = (ReadBuffer->Size > jsonBodyStart) ? (ReadBuffer->Size - jsonBodyStart) : 0;
        MCP_DEBUG_PRINTF("McpReadRequest: invalid Content-Length of zero");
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

    // Step 9: Collect JSON body (may already be partially in readBuffer).
    jsonBodyEnd = jsonBodyStart + contentLength;

    if (contentLength > MCP_MAX_REQUEST_SIZE)
    {
        ULONG bufferedBodyBytes = (ReadBuffer->Size > jsonBodyStart) ? (ReadBuffer->Size - jsonBodyStart) : 0;
        ULONG remainingBytes = contentLength;
        MCP_DEBUG_PRINTF(
            "McpReadRequest: request exceeds limit (%lu > %lu)",
            contentLength,
            (ULONG)MCP_MAX_REQUEST_SIZE
            );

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

    // Step 10: Check if we have the complete JSON body in the buffer.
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
        // Step 11: Need to read more data.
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

    // Step 12: Convert UTF-8 to UTF-16.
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

    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("McpReadRequest: exiting with status 0x%08X", (ULONG)status);
    }
    else if (RequestJson && *RequestJson)
    {
        MCP_DEBUG_PRINTF(
            "McpReadRequest: completed payload size=%lu bytes",
            (ULONG)(*RequestJson)->Length
            );
    }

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

    // Step 2: Write response in format matching request mode
    if (McpRawJsonMode)
    {
        // Raw JSON mode: Write JSON body directly followed by newline
        if (WriteFile(stdoutHandle, utf8Bytes, (ULONG)utf8Length, &bytesWritten, NULL))
        {
            // Write newline after JSON
            WriteFile(stdoutHandle, "\n", 1, &bytesWritten, NULL);
            FlushFileBuffers(stdoutHandle);
            status = STATUS_SUCCESS;
        }
        else
        {
            status = PhDosErrorToNtStatus(GetLastError());
        }
    }
    else
    {
        // MCP stdio framing mode: Write Content-Length header then JSON body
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
        MCP_DEBUG_PRINTF("McpProcessRequest: notification request detected");
    }

    // Step 2: Parse JSON-RPC request.
    MCP_DEBUG_PRINTF("McpProcessRequest: begin");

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

    MCP_DEBUG_PRINTF("McpProcessRequest: method=%s", utf8Method ? utf8Method : "<null>");
    }

    // Step 5: Handle MCP protocol methods.
    if (utf8Method && _stricmp(utf8Method, "initialize") == 0)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling initialize");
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
    else if (utf8Method && _stricmp(utf8Method, "notifications/initialized") == 0)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling notifications/initialized");
        // Handle initialized notification - no response needed for notifications
        status = STATUS_SUCCESS;
    }
    else if (utf8Method && _stricmp(utf8Method, "tools/list") == 0)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling tools/list");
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
                        
                        // Add inputSchema field (required by Cursor)
                        PVOID inputSchema = PhCreateJsonObject();
                        if (inputSchema)
                        {
                            PhAddJsonObject(inputSchema, "type", "object");
                            PVOID properties = PhCreateJsonObject();
                            PhAddJsonObjectValue(inputSchema, "properties", properties);
                            PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
                        }
                        
                        // Use PhAddJsonArrayObject for array append
                        PhAddJsonArrayObject(toolsArray, toolObject);
                    }
                }
                PhAddJsonObjectValue(resultObject, "tools", toolsArray);
            }
        }
        status = resultObject ? STATUS_SUCCESS : STATUS_NO_MEMORY;
    }
    else if (utf8Method && _stricmp(utf8Method, "tools/call") == 0)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling tools/call");
        // Handle tools/call request - extract tool name from params and call handler.
        if (!paramsObject)
        {
            MCP_DEBUG_PRINTF("McpProcessRequest: tools/call missing params field");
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
                        MCP_DEBUG_PRINTF("McpProcessRequest: tools/call requested tool=%s", nameUtf8);
                        tool = McpFindTool(nameUtf8);
                    }
                    PhFree(nameUtf8);
                }
                
                PhDereferenceObject(nameString);
                
                if (!tool)
                {
                    MCP_DEBUG_PRINTF("McpProcessRequest: requested tool not found");
                    if (!isNotification)
                        builtResponse = McpCreateErrorResponse(-32601, "Tool not found", idObject);
                    status = STATUS_INVALID_PARAMETER;
                }
                else
                {
                    // Extract arguments from params.
                    PVOID arguments = PhGetJsonObject(paramsObject, "arguments");
                    MCP_DEBUG_PRINTF("McpProcessRequest: invoking tool=%s via tools/call", tool->Name);
                    
                    // Step 1: Wrap tool handler in exception handler to prevent crashes
                    __try
                    {
                        status = tool->Handler(arguments, &resultObject);
                    }
                    __except(EXCEPTION_EXECUTE_HANDLER)
                    {
                        MCP_DEBUG_PRINTF(
                            "McpProcessRequest: exception 0x%08X in tool=%s handler",
                            GetExceptionCode(),
                            tool->Name
                            );
                        status = STATUS_UNSUCCESSFUL;
                        if (resultObject)
                        {
                            PhFreeJsonObject(resultObject);
                            resultObject = NULL;
                        }
                        // Send error response for exceptions
                        if (!isNotification && !builtResponse)
                        {
                            builtResponse = McpCreateErrorResponse(-32603, "Internal error: exception in tool handler", idObject);
                        }
                    }
                    
                    // Step 2: Wrap tool result in MCP content format (Issue #10)
                    // MCP protocol requires tool responses to be wrapped in content array with type="text"
                    if (NT_SUCCESS(status) && resultObject)
                    {
                        PVOID wrappedResult = NULL;
                        PVOID contentArray = NULL;
                        PVOID contentItem = NULL;
                        PPH_STRING resultJsonString = NULL;
                        PPH_BYTES resultUtf8 = NULL;
                        
                        MCP_DEBUG_PRINTF("McpProcessRequest: wrapping tool result in MCP content format");
                        
                        // Step 2a: Serialize tool result to JSON string
                        resultJsonString = McpJsonObjectToString(resultObject);
                        if (resultJsonString)
                        {
                            // Step 2b: Convert to UTF-8
                            resultUtf8 = PhConvertUtf16ToUtf8Ex(resultJsonString->Buffer, resultJsonString->Length);
                            PhDereferenceObject(resultJsonString);
                        }
                        
                        if (resultUtf8)
                        {
                            // Step 2c: Create MCP content structure
                            wrappedResult = PhCreateJsonObject();
                            contentArray = PhCreateJsonArray();
                            contentItem = PhCreateJsonObject();
                            
                            if (wrappedResult && contentArray && contentItem)
                            {
                                // Build content item with type="text" and text=<tool result as string>
                                PhAddJsonObject(contentItem, "type", "text");
                                PhAddJsonObject2(contentItem, "text", resultUtf8->Buffer, resultUtf8->Length);
                                
                                // Add content item to array
                                PhAddJsonArrayObject(contentArray, contentItem);
                                
                                // Add content array to result
                                PhAddJsonObjectValue(wrappedResult, "content", contentArray);
                                
                                // Replace resultObject with wrapped version
                                PhFreeJsonObject(resultObject);
                                resultObject = wrappedResult;
                                MCP_DEBUG_PRINTF("McpProcessRequest: successfully wrapped tool result in content format");
                            }
                            else
                            {
                                MCP_DEBUG_PRINTF("McpProcessRequest: failed to create content structure objects");
                                if (wrappedResult) PhFreeJsonObject(wrappedResult);
                                if (contentArray) PhFreeJsonObject(contentArray);
                                if (contentItem) PhFreeJsonObject(contentItem);
                                // Keep original resultObject on failure
                            }
                            
                            PhDereferenceObject(resultUtf8);
                        }
                        else
                        {
                            MCP_DEBUG_PRINTF("McpProcessRequest: failed to convert tool result to UTF-8");
                            // Keep original resultObject on failure
                        }
                    }
                    
                    MCP_DEBUG_PRINTF(
                        "McpProcessRequest: tool=%s completed with status=0x%08X",
                        tool->Name,
                        (ULONG)status
                        );
                }
            }
        }
    }
    else
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling direct tool invocation");
        // Step 6: Try to find tool handler by direct method name (backward compatibility).
        tool = NULL;
        if (utf8Method)
        {
            tool = McpFindTool(utf8Method);
        }

        if (!tool)
        {
            MCP_DEBUG_PRINTF(
                "McpProcessRequest: method not found (%s)",
                utf8Method ? utf8Method : "<null>"
                );
            if (!isNotification)
            {
                builtResponse = McpCreateErrorResponse(-32601, "Method not found", idObject);
            }
            status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            // Call tool handler.
            MCP_DEBUG_PRINTF("McpProcessRequest: invoking direct tool=%s", tool->Name);
            
            // Step 1: Wrap tool handler in exception handler to prevent crashes
            __try
            {
                status = tool->Handler(paramsObject, &resultObject);
            }
            __except(EXCEPTION_EXECUTE_HANDLER)
            {
                MCP_DEBUG_PRINTF(
                    "McpProcessRequest: exception 0x%08X in direct tool=%s handler",
                    GetExceptionCode(),
                    tool->Name
                    );
                status = STATUS_UNSUCCESSFUL;
                if (resultObject)
                {
                    PhFreeJsonObject(resultObject);
                    resultObject = NULL;
                }
                // Send error response for exceptions
                if (!isNotification && !builtResponse)
                {
                    builtResponse = McpCreateErrorResponse(-32603, "Internal error: exception in tool handler", idObject);
                }
            }
            
            // Step 2: Wrap tool result in MCP content format (Issue #10)
            // MCP protocol requires tool responses to be wrapped in content array with type="text"
            if (NT_SUCCESS(status) && resultObject)
            {
                PVOID wrappedResult = NULL;
                PVOID contentArray = NULL;
                PVOID contentItem = NULL;
                PPH_STRING resultJsonString = NULL;
                PPH_BYTES resultUtf8 = NULL;
                
                MCP_DEBUG_PRINTF("McpProcessRequest: wrapping direct tool result in MCP content format");
                
                // Step 2a: Serialize tool result to JSON string
                resultJsonString = McpJsonObjectToString(resultObject);
                if (resultJsonString)
                {
                    // Step 2b: Convert to UTF-8
                    resultUtf8 = PhConvertUtf16ToUtf8Ex(resultJsonString->Buffer, resultJsonString->Length);
                    PhDereferenceObject(resultJsonString);
                }
                
                if (resultUtf8)
                {
                    // Step 2c: Create MCP content structure
                    wrappedResult = PhCreateJsonObject();
                    contentArray = PhCreateJsonArray();
                    contentItem = PhCreateJsonObject();
                    
                    if (wrappedResult && contentArray && contentItem)
                    {
                        // Build content item with type="text" and text=<tool result as string>
                        PhAddJsonObject(contentItem, "type", "text");
                        PhAddJsonObject2(contentItem, "text", resultUtf8->Buffer, resultUtf8->Length);
                        
                        // Add content item to array
                        PhAddJsonArrayObject(contentArray, contentItem);
                        
                        // Add content array to result
                        PhAddJsonObjectValue(wrappedResult, "content", contentArray);
                        
                        // Replace resultObject with wrapped version
                        PhFreeJsonObject(resultObject);
                        resultObject = wrappedResult;
                        MCP_DEBUG_PRINTF("McpProcessRequest: successfully wrapped direct tool result in content format");
                    }
                    else
                    {
                        MCP_DEBUG_PRINTF("McpProcessRequest: failed to create content structure objects for direct tool");
                        if (wrappedResult) PhFreeJsonObject(wrappedResult);
                        if (contentArray) PhFreeJsonObject(contentArray);
                        if (contentItem) PhFreeJsonObject(contentItem);
                        // Keep original resultObject on failure
                    }
                    
                    PhDereferenceObject(resultUtf8);
                }
                else
                {
                    MCP_DEBUG_PRINTF("McpProcessRequest: failed to convert direct tool result to UTF-8");
                    // Keep original resultObject on failure
                }
            }
            
            MCP_DEBUG_PRINTF(
                "McpProcessRequest: direct tool=%s status=0x%08X",
                tool->Name,
                (ULONG)status
                );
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

    MCP_DEBUG_PRINTF("McpProcessRequest: exit status=0x%08X", (ULONG)status);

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
    MCP_DEBUG_PRINTF("McpServerRun: registered %lu tools", McpToolCount);

    // Step 2: Main loop - read requests from stdin, process, write responses to stdout.
    while (TRUE)
    {
        BOOLEAN isNotification = FALSE;

        MCP_DEBUG_PRINTF("McpServerRun: waiting for request...");

        // Step 3: Read request.
        status = McpReadRequest(&McpReadBuffer, &requestJson);
        if (status == STATUS_END_OF_FILE)
        {
            finalStatus = STATUS_SUCCESS;
            MCP_DEBUG_PRINTF("McpServerRun: stdin closed");
            break;
        }
        if (status == STATUS_FILE_TOO_LARGE)
        {
            MCP_DEBUG_PRINTF("McpServerRun: encountered oversized request");
            McpSendErrorResponse(-32600, "Request too large", NULL);
            continue;
        }
        if (status == STATUS_DATA_OVERRUN)
        {
            MCP_DEBUG_PRINTF("McpServerRun: header exceeded limit");
            McpSendErrorResponse(-32600, "Headers too large", NULL);
            finalStatus = status;
            break;
        }
        if (status == STATUS_INVALID_PARAMETER || status == STATUS_INVALID_BUFFER_SIZE)
        {
            MCP_DEBUG_PRINTF("McpServerRun: invalid request framing");
            McpSendErrorResponse(-32600, "Invalid Request", NULL);
            continue;
        }
        if (status == STATUS_DATA_ERROR)
        {
            MCP_DEBUG_PRINTF("McpServerRun: received malformed UTF-8 payload");
            McpSendErrorResponse(-32700, "Parse error", NULL);
            continue;
        }
        if (status == STATUS_BUFFER_OVERFLOW)
        {
            MCP_DEBUG_PRINTF("McpServerRun: request line too long");
            McpSendErrorResponse(-32600, "Request too large", NULL);
            continue;
        }
        if (status == STATUS_NO_MEMORY)
        {
            MCP_DEBUG_PRINTF("McpServerRun: out of memory");
            McpSendErrorResponse(-32603, "Internal error", NULL);
            continue;
        }
        if (!NT_SUCCESS(status))
        {
            MCP_DEBUG_PRINTF("McpServerRun: fatal status 0x%08X", (ULONG)status);
            finalStatus = status;
            break;
        }

        MCP_DEBUG_PRINTF("McpServerRun: received request payload");

        // Step 4: Validate that we have a non-empty request
        if (!requestJson || requestJson->Length == 0)
        {
            MCP_DEBUG_PRINTF("McpServerRun: received empty request");
            McpSendErrorResponse(-32600, "Invalid Request", NULL);
            if (requestJson)
            {
                PhDereferenceObject(requestJson);
                requestJson = NULL;
            }
            continue;
        }

        // Step 5: Parse JSON directly from UTF-16 payload.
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

    MCP_DEBUG_PRINTF("McpServerRun: exiting with status 0x%08X", (ULONG)finalStatus);

    return finalStatus;
}
