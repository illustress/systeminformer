/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <json.h>
#include <filestream.h>
#include <thirdparty.h>
#include <errno.h>
#include <stdio.h>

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

    // Treat commonly used "false" tokens as an explicit disable signal.
    if (_wcsicmp(valueBuffer, L"0") == 0 ||
        _wcsicmp(valueBuffer, L"false") == 0 ||
        _wcsicmp(valueBuffer, L"no") == 0 ||
        _wcsicmp(valueBuffer, L"off") == 0 ||
        _wcsicmp(valueBuffer, L"disable") == 0 ||
        _wcsicmp(valueBuffer, L"disabled") == 0)
    {
        *ParsedValue = FALSE;
        result = TRUE;
    }
    // Treat commonly used "true" tokens as an explicit enable signal.
    else if (_wcsicmp(valueBuffer, L"1") == 0 ||
             _wcsicmp(valueBuffer, L"true") == 0 ||
             _wcsicmp(valueBuffer, L"yes") == 0 ||
             _wcsicmp(valueBuffer, L"on") == 0 ||
             _wcsicmp(valueBuffer, L"enable") == 0 ||
             _wcsicmp(valueBuffer, L"enabled") == 0)
    {
        *ParsedValue = TRUE;
        result = TRUE;
    }
    else
    {
        // Unrecognized values are treated as "no explicit preference".
        result = FALSE;
    }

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

// This routine initializes logging controlled via environment variables to help debug MCP traffic.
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
        // Default to logging enabled unless explicitly disabled via MCP_SERVER_LOG.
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

    // Step 3: Add id field only if provided (JSON-RPC 2.0: id must be string, number, or omitted, not null)
    if (IdObject)
    {
        json_object_get(IdObject);
        PhAddJsonObjectValue(responseObject, "id", IdObject);
    }
    // If IdObject is NULL, omit the id field entirely (don't set it to null)

    return responseObject;
}

static NTSTATUS McpSendJsonObject(
    _In_ PVOID JsonObject
    )
{
    PPH_STRING responseJson;
    NTSTATUS status = STATUS_SUCCESS;

    MCP_DEBUG_PRINTF("McpSendJsonObject: converting JSON object to string");
    responseJson = McpJsonObjectToString(JsonObject);
    if (responseJson && responseJson->Length > 0)
    {
        MCP_DEBUG_PRINTF("McpSendJsonObject: writing response (%lu bytes)", (ULONG)responseJson->Length);
        status = McpWriteResponse(responseJson);
        PhDereferenceObject(responseJson);
        MCP_DEBUG_PRINTF("McpSendJsonObject: response written, status=0x%08X", (ULONG)status);
    }
    else
    {
        MCP_DEBUG_PRINTF("McpSendJsonObject: failed to convert JSON object or empty response");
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

// Flag to track if client is using raw JSON (no MCP stdio headers)
// If true, responses should also be sent as raw JSON without headers
static BOOLEAN McpRawJsonMode = FALSE;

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

    MCP_DEBUG_PRINTF("McpReadRequest: enter");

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

    // Step 1.5: If already in raw JSON mode, handle all requests as raw JSON
    // Otherwise, peek at first bytes to detect if this is raw JSON (no headers)
    // Some clients send JSON directly without MCP stdio framing
    if (McpRawJsonMode && ReadBuffer->Size == 0)
    {
        // Already in raw JSON mode - read the entire request as JSON
        MCP_DEBUG_PRINTF("McpReadRequest: raw JSON mode active, reading entire request");
        status = ReadFile(stdinHandle, buffer, sizeof(buffer), &bytesRead, NULL);
        if (!status || bytesRead == 0)
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
                return STATUS_END_OF_FILE;
            return PhDosErrorToNtStatus(error);
        }
        
        // Resize buffer if needed
        if (bytesRead > ReadBuffer->Capacity)
        {
            ULONG newCapacity = bytesRead * 2;
            PUCHAR newBuffer = PhReAllocate(ReadBuffer->Buffer, newCapacity);
            if (!newBuffer)
                return STATUS_NO_MEMORY;
            ReadBuffer->Buffer = newBuffer;
            ReadBuffer->Capacity = newCapacity;
        }
        
        memcpy(ReadBuffer->Buffer, buffer, bytesRead);
        ReadBuffer->Size = bytesRead;
        
        // Read remaining data if needed (for large requests)
        while (bytesRead == sizeof(buffer))
        {
            status = ReadFile(stdinHandle, buffer, sizeof(buffer), &bytesRead, NULL);
            if (!status || bytesRead == 0)
                break;
            
            if (ReadBuffer->Size + bytesRead > ReadBuffer->Capacity)
            {
                ULONG newCapacity = (ReadBuffer->Size + bytesRead) * 2;
                PUCHAR newBuffer = PhReAllocate(ReadBuffer->Buffer, newCapacity);
                if (!newBuffer)
                    return STATUS_NO_MEMORY;
                ReadBuffer->Buffer = newBuffer;
                ReadBuffer->Capacity = newCapacity;
            }
            
            memcpy(ReadBuffer->Buffer + ReadBuffer->Size, buffer, bytesRead);
            ReadBuffer->Size += bytesRead;
        }
        
        // Treat entire buffer as JSON body
        jsonBodyStart = 0;
        jsonBodyEnd = ReadBuffer->Size;
        contentLength = ReadBuffer->Size;
        contentLengthFound = TRUE;
        headerFound = TRUE;
        headerEndOffset = 0;
        MCP_DEBUG_PRINTF("McpReadRequest: read %lu bytes as raw JSON", ReadBuffer->Size);
        goto SkipHeaderParsing;
    }
    
    // Step 1.6: Detect raw JSON mode on first request or when mode is unknown
    if (ReadBuffer->Size == 0 && !McpRawJsonMode)
    {
        UCHAR peekBuffer[16];
        DWORD peekBytesRead = 0;
        BOOLEAN peekSuccess = PeekNamedPipe(stdinHandle, peekBuffer, sizeof(peekBuffer), &peekBytesRead, NULL, NULL);
        
        if (peekSuccess && peekBytesRead > 0)
        {
            // Check if data starts with JSON (starts with '{' or '[')
            if (peekBuffer[0] == '{' || peekBuffer[0] == '[')
            {
                McpRawJsonMode = TRUE;
                MCP_DEBUG_PRINTF("McpReadRequest: detected raw JSON input (no headers), reading entire request");
                // Read all available data as JSON body
                status = ReadFile(stdinHandle, buffer, sizeof(buffer), &bytesRead, NULL);
                if (!status || bytesRead == 0)
                {
                    if (GetLastError() == ERROR_BROKEN_PIPE || GetLastError() == ERROR_HANDLE_EOF)
                        return STATUS_END_OF_FILE;
                    return PhDosErrorToNtStatus(GetLastError());
                }
                
                // Resize buffer if needed
                if (bytesRead > ReadBuffer->Capacity)
                {
                    ULONG newCapacity = bytesRead * 2;
                    PUCHAR newBuffer = PhReAllocate(ReadBuffer->Buffer, newCapacity);
                    if (!newBuffer)
                        return STATUS_NO_MEMORY;
                    ReadBuffer->Buffer = newBuffer;
                    ReadBuffer->Capacity = newCapacity;
                }
                
                memcpy(ReadBuffer->Buffer, buffer, bytesRead);
                ReadBuffer->Size = bytesRead;
                
                // Read remaining data if needed (for large requests)
                while (bytesRead == sizeof(buffer))
                {
                    status = ReadFile(stdinHandle, buffer, sizeof(buffer), &bytesRead, NULL);
                    if (!status || bytesRead == 0)
                        break;
                    
                    if (ReadBuffer->Size + bytesRead > ReadBuffer->Capacity)
                    {
                        ULONG newCapacity = (ReadBuffer->Size + bytesRead) * 2;
                        PUCHAR newBuffer = PhReAllocate(ReadBuffer->Buffer, newCapacity);
                        if (!newBuffer)
                            return STATUS_NO_MEMORY;
                        ReadBuffer->Buffer = newBuffer;
                        ReadBuffer->Capacity = newCapacity;
                    }
                    
                    memcpy(ReadBuffer->Buffer + ReadBuffer->Size, buffer, bytesRead);
                    ReadBuffer->Size += bytesRead;
                }
                
                // Treat entire buffer as JSON body
                jsonBodyStart = 0;
                jsonBodyEnd = ReadBuffer->Size;
                contentLength = ReadBuffer->Size;
                contentLengthFound = TRUE;
                headerFound = TRUE; // Skip header parsing
                headerEndOffset = 0;
                MCP_DEBUG_PRINTF("McpReadRequest: read %lu bytes as raw JSON", ReadBuffer->Size);
                goto SkipHeaderParsing;
            }
        }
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
                    MCP_DEBUG_PRINTF("McpReadRequest: found header end at offset %lu", i);
                    break;
                }
            }
            if (!headerFound && ReadBuffer->Size > 0)
            {
                // Log first and last few bytes to help debug
                ULONG logSize = ReadBuffer->Size < 100 ? ReadBuffer->Size : 100;
                MCP_DEBUG_PRINTF(
                    "McpReadRequest: scanning buffer size=%lu, no CRLF found yet (first %lu bytes: %.*s)",
                    ReadBuffer->Size,
                    logSize,
                    logSize,
                    ReadBuffer->Buffer
                    );
            }
        }

        if (headerFound)
            break;

        // Step 3: Need more data - read from stdin.
        MCP_DEBUG_PRINTF("McpReadRequest: issuing ReadFile for header bytes");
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
            MCP_DEBUG_PRINTF("McpReadRequest: ReadFile returned 0 bytes (EOF) while reading headers");
            status = STATUS_END_OF_FILE;
            goto CleanupExit;
        }

        MCP_DEBUG_PRINTF(
            "McpReadRequest: ReadFile header returned %lu bytes (buffered=%lu, total=%lu)",
            bytesRead,
            ReadBuffer->Size,
            ReadBuffer->Size + bytesRead
            );
        
        // Check if we're approaching or exceeding header size limit
        if (ReadBuffer->Size + bytesRead > MCP_MAX_HEADER_SIZE)
        {
            MCP_DEBUG_PRINTF(
                "McpReadRequest: WARNING - header size %lu exceeds limit %lu",
                ReadBuffer->Size + bytesRead,
                (ULONG)MCP_MAX_HEADER_SIZE
                );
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

        MCP_DEBUG_PRINTF(
            "McpReadRequest: scanning headers region length=%lu for Content-Length",
            headerEndOffset
            );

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

SkipHeaderParsing:
    if (headerOverflow && !contentLengthFound)
    {
        ReadBuffer->Size = 0;
        MCP_DEBUG_PRINTF("McpReadRequest: header overflow without Content-Length");
        status = STATUS_DATA_OVERRUN;
        goto CleanupExit;
    }

    if (contentLength == 0 && !contentLengthFound)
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

    // Step 7: Collect JSON body (may already be partially in readBuffer).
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

    // Step 2: Write response - use raw JSON if client sent raw JSON, otherwise use MCP stdio framing
    if (McpRawJsonMode)
    {
        // Raw JSON mode: send JSON directly without headers
        MCP_DEBUG_PRINTF("McpWriteResponse: sending raw JSON (no headers)");
    }
    else
    {
        // MCP stdio framing: send Content-Length header first
        sprintf_s(contentLengthHeader, sizeof(contentLengthHeader), "Content-Length: %llu\r\n\r\n", (unsigned long long)utf8Length);
        if (!WriteFile(stdoutHandle, contentLengthHeader, (ULONG)strlen(contentLengthHeader), &bytesWritten, NULL))
        {
            status = PhDosErrorToNtStatus(GetLastError());
            goto CleanupExit;
        }
    }

    // Step 3: Write JSON body.
    if (WriteFile(stdoutHandle, utf8Bytes, (ULONG)utf8Length, &bytesWritten, NULL))
    {
        // In raw JSON mode, add a newline after the JSON for better compatibility
        if (McpRawJsonMode)
        {
            CHAR newline = '\n';
            WriteFile(stdoutHandle, &newline, 1, &bytesWritten, NULL);
        }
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
    PMCP_TOOL_REGISTRATION tool = NULL;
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

    // Step 5: Handle MCP protocol methods and notifications.
    // Handle notifications/initialized - this is a notification that requires no response
    if (utf8Method && _stricmp(utf8Method, "notifications/initialized") == 0)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling notifications/initialized notification");
        // This is a notification - no response needed, just acknowledge it
        status = STATUS_SUCCESS;
        goto ReturnResponse;
    }
    else if (utf8Method && _stricmp(utf8Method, "initialize") == 0)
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
                PhAddJsonObject(serverInfo, "name", "Simple MCP Server");
                PhAddJsonObject(serverInfo, "version", "1.0.0");
                PhAddJsonObjectValue(resultObject, "serverInfo", serverInfo);
            }
        }
        status = resultObject ? STATUS_SUCCESS : STATUS_NO_MEMORY;
    }
    else if (utf8Method && _stricmp(utf8Method, "tools/list") == 0)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: handling tools/list");
        // Handle tools/list request - return list of registered tools.
        MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - creating result object, tool count=%lu", McpToolCount);
        resultObject = PhCreateJsonObject();
        if (resultObject)
        {
            MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - result object created, creating tools array");
            PVOID toolsArray = PhCreateJsonArray();
            if (toolsArray)
            {
                ULONG i;
                MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - iterating %lu tools", McpToolCount);
                for (i = 0; i < McpToolCount; i++)
                {
                    MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - processing tool %lu: name=%s, desc=%s", i, McpToolTable[i].Name ? McpToolTable[i].Name : "(null)", McpToolTable[i].Description ? McpToolTable[i].Description : "(null)");
                    PVOID toolObject = PhCreateJsonObject();
                    if (toolObject)
                    {
                        MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - tool object created, adding name");
                        PhAddJsonObject(toolObject, "name", McpToolTable[i].Name);
                        MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - name added, adding description");
                        PhAddJsonObject(toolObject, "description", McpToolTable[i].Description);
                        
                        // Step: Add inputSchema - required by MCP specification
                        // For tools with no parameters, use an empty object schema
                        PVOID inputSchema = PhCreateJsonObject();
                        if (inputSchema)
                        {
                            PhAddJsonObject(inputSchema, "type", "object");
                            PVOID properties = PhCreateJsonObject();
                            if (properties)
                            {
                                PhAddJsonObjectValue(inputSchema, "properties", properties);
                            }
                            PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
                            MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - inputSchema added");
                        }
                        
                        MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - description added, adding to array");
                        PhAddJsonArrayObject(toolsArray, toolObject);
                        MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - tool added to array");
                    }
                    else
                    {
                        MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - failed to create tool object for tool %lu", i);
                    }
                }
                MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - finished iterating tools");
                MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - adding tools array to result");
                PhAddJsonObjectValue(resultObject, "tools", toolsArray);
            }
            else
            {
                MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - failed to create tools array");
            }
        }
        else
        {
            MCP_DEBUG_PRINTF("McpProcessRequest: tools/list - failed to create result object");
        }
        status = resultObject ? STATUS_SUCCESS : STATUS_NO_MEMORY;
        MCP_DEBUG_PRINTF("McpProcessRequest: tools/list created resultObject=%p, status=0x%08X", resultObject, (ULONG)status);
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
                    status = tool->Handler(arguments, &resultObject);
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
            status = tool->Handler(paramsObject, &resultObject);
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
        MCP_DEBUG_PRINTF("McpProcessRequest: building response from resultObject");
        builtResponse = PhCreateJsonObject();
        if (builtResponse)
        {
            PhAddJsonObject(builtResponse, "jsonrpc", "2.0");
            PhAddJsonObjectValue(builtResponse, "result", resultObject);
            // Add id field only if provided (JSON-RPC 2.0: id must be string, number, or omitted, not null)
            if (idObject)
            {
                json_object_get(idObject);
                PhAddJsonObjectValue(builtResponse, "id", idObject);
            }
            // If idObject is NULL, omit the id field entirely (this should only happen for notifications,
            // but if we're building a response, we'll omit id rather than set it to null)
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
        // Add id field only if provided (JSON-RPC 2.0: id must be string, number, or omitted, not null)
        if (idObject)
        {
            json_object_get(idObject);
            PhAddJsonObjectValue(builtResponse, "id", idObject);
        }
        // If idObject is NULL, omit the id field entirely (don't set it to null)
    }
    else if (resultObject && isNotification)
    {
        // No response will be sent for notifications; free the serialized result.
        PhFreeJsonObject(resultObject);
        resultObject = NULL;
    }

ReturnResponse:
    MCP_DEBUG_PRINTF("McpProcessRequest: ReturnResponse - builtResponse=%p, isNotification=%d", builtResponse, isNotification);
    if (utf8Method)
        PhFree(utf8Method);
    if (methodString)
        PhDereferenceObject(methodString);

    if (builtResponse)
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: setting ResponseObject to builtResponse");
        *ResponseObject = builtResponse;
        builtResponse = NULL;
    }
    else
    {
        MCP_DEBUG_PRINTF("McpProcessRequest: no builtResponse to return (isNotification=%d)", isNotification);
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
        if (!NT_SUCCESS(status))
        {
            MCP_DEBUG_PRINTF("McpServerRun: fatal status 0x%08X", (ULONG)status);
            finalStatus = status;
            break;
        }

        MCP_DEBUG_PRINTF("McpServerRun: received request payload");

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

                MCP_DEBUG_PRINTF("McpServerRun: processing single object request");
                status = McpProcessRequest(requestObject, &isNotification, &responseObject);
                MCP_DEBUG_PRINTF("McpServerRun: McpProcessRequest returned status=0x%08X, responseObject=%p, isNotification=%d", (ULONG)status, responseObject, isNotification);
                if (responseObject)
                {
                    MCP_DEBUG_PRINTF("McpServerRun: sending response object");
                    McpSendJsonObject(responseObject);
                    PhFreeJsonObject(responseObject);
                    MCP_DEBUG_PRINTF("McpServerRun: response sent and freed");
                }
                else
                {
                    MCP_DEBUG_PRINTF("McpServerRun: no response object to send (isNotification=%d)", isNotification);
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
