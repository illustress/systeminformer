/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <ph.h>
#include <json.h>
#include <thirdparty.h>
#include <errno.h>
#include <ctype.h>
#include <tlhelp32.h>
#include <shlobj.h>
#include "mcp_bridge.h"

#define PIPE_NAME L"\\\\.\\pipe\\SystemInformerMcpServer"
#define MAX_RETRY_ATTEMPTS 5
#define RETRY_DELAY_MS 500

// Debug logging state
BOOLEAN McpBridgeDebugLoggingEnabled = TRUE;
static HANDLE McpBridgeDebugLogHandle = INVALID_HANDLE_VALUE;
static SRWLOCK McpBridgeDebugLogLock = SRWLOCK_INIT;

// Named pipe handle
HANDLE McpBridgePipeHandle = INVALID_HANDLE_VALUE;

// Line buffer for stdin reading
static CHAR McpLineBuffer[65536];
static ULONG McpLineBufferPos = 0;

// MCP stdio framing state (mirrors tools/McpServerSimple/mcp_server.c)
#define MCP_BUFFER_SIZE (64 * 1024)
#define MCP_MAX_REQUEST_SIZE (4 * 1024 * 1024) // 4 MiB maximum
#define MCP_MAX_HEADER_SIZE (16 * 1024)        // 16 KiB maximum header size

typedef struct _MCP_READ_BUFFER
{
    PUCHAR Buffer;
    ULONG Size;
    ULONG Capacity;
} MCP_READ_BUFFER, *PMCP_READ_BUFFER;

static MCP_READ_BUFFER McpReadBuffer = { 0 };
static BOOLEAN McpRawJsonMode = FALSE;
static BOOLEAN McpFormatDetected = FALSE;

// Debug logging functions
VOID McpBridgeInitializeDebugLogging(
    VOID
    )
{
    WCHAR logPath[MAX_PATH];
    WCHAR projectRootPath[MAX_PATH] = { 0 };
    SYSTEMTIME st;

    // Step 1: Get executable path and navigate to project root
    // Executable is typically in: <project_root>\bin-cmake\Release64\SystemInformerMcp.exe
    // We need to go up 2 levels to get to project root
    WCHAR modulePath[MAX_PATH];
    DWORD pathLength = GetModuleFileNameW(NULL, modulePath, ARRAYSIZE(modulePath));
    
    if (pathLength > 0 && pathLength < ARRAYSIZE(modulePath))
    {
        // Navigate up from executable directory to project root
        // Path structure: D:\Projects\systeminformer\bin-cmake\Release64\SystemInformerMcp.exe
        // Strategy: Find "bin-cmake" in path and use everything before it as project root
        
        WCHAR *binCmakePos = wcsstr(modulePath, L"\\bin-cmake\\");
        if (binCmakePos)
        {
            // Found bin-cmake, extract everything before it
            *binCmakePos = L'\0';
            wcscpy_s(projectRootPath, ARRAYSIZE(projectRootPath), modulePath);
        }
        else
        {
            // Fallback: try navigating up 2 levels manually
            WCHAR *lastBackslash = wcsrchr(modulePath, L'\\');
            if (lastBackslash)
            {
                *lastBackslash = L'\0';  // Remove filename
                lastBackslash = wcsrchr(modulePath, L'\\');
                if (lastBackslash)
                {
                    *lastBackslash = L'\0';  // Go up one level
                    lastBackslash = wcsrchr(modulePath, L'\\');
                    if (lastBackslash)
                    {
                        *lastBackslash = L'\0';  // Go up another level
                        wcscpy_s(projectRootPath, ARRAYSIZE(projectRootPath), modulePath);
                    }
                }
            }
        }
        
        // Final fallback: use executable directory if navigation failed
        if (wcslen(projectRootPath) == 0)
        {
            GetModuleFileNameW(NULL, modulePath, ARRAYSIZE(modulePath));
            WCHAR *lastBackslash = wcsrchr(modulePath, L'\\');
            if (lastBackslash)
            {
                *lastBackslash = L'\0';
                wcscpy_s(projectRootPath, ARRAYSIZE(projectRootPath), modulePath);
            }
        }
    }
    

    // Step 2: Build absolute log file path
    // If running from Program Files, use user's LocalAppData to avoid permission issues
    GetLocalTime(&st);
    if (wcslen(projectRootPath) > 0)
    {
        // Check if we're running from Program Files (requires admin rights to write)
        BOOLEAN isProgramFiles = FALSE;
        if (wcsstr(projectRootPath, L"Program Files") != NULL || 
            wcsstr(projectRootPath, L"Program Files (x86)") != NULL)
        {
            isProgramFiles = TRUE;
        }
        
        if (isProgramFiles)
        {
            // Use LocalAppData for installed executables to avoid permission issues
            WCHAR localAppDataPath[MAX_PATH];
            if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, localAppDataPath)))
            {
                WCHAR logsDir[MAX_PATH];
                swprintf_s(logsDir, ARRAYSIZE(logsDir), L"%s\\SystemInformerMCP\\logs", localAppDataPath);
                CreateDirectoryW(logsDir, NULL);  // Ignore error if already exists
                
                swprintf_s(
                    logPath,
                    ARRAYSIZE(logPath),
                    L"%s\\SystemInformerMCP\\logs\\systeminformer_mcp_%04u%02u%02u_%02u%02u%02u.log",
                    localAppDataPath,
                    st.wYear,
                    st.wMonth,
                    st.wDay,
                    st.wHour,
                    st.wMinute,
                    st.wSecond
                    );
            }
            else
            {
                // Fallback to C:\logs if LocalAppData fails
                CreateDirectoryW(L"C:\\logs", NULL);
                swprintf_s(
                    logPath,
                    ARRAYSIZE(logPath),
                    L"C:\\logs\\systeminformer_mcp_%04u%02u%02u_%02u%02u%02u.log",
                    st.wYear,
                    st.wMonth,
                    st.wDay,
                    st.wHour,
                    st.wMinute,
                    st.wSecond
                    );
            }
        }
        else
        {
            // Development build: use project root/logs directory
            WCHAR logsDir[MAX_PATH];
            swprintf_s(logsDir, ARRAYSIZE(logsDir), L"%s\\logs", projectRootPath);
            CreateDirectoryW(logsDir, NULL);  // Ignore error if already exists
            
            swprintf_s(
                logPath,
                ARRAYSIZE(logPath),
                L"%s\\logs\\systeminformer_mcp_%04u%02u%02u_%02u%02u%02u.log",
                projectRootPath,
                st.wYear,
                st.wMonth,
                st.wDay,
                st.wHour,
                st.wMinute,
                st.wSecond
                );
        }
        
        // Debug: Log the determined paths
        MCP_BRIDGE_DEBUG_PRINTF("McpBridgeInitializeDebugLogging: project root=%ws, log path=%ws", projectRootPath, logPath);
    }
    else
    {
        // Final fallback: use C:\logs
        CreateDirectoryW(L"C:\\logs", NULL);
        swprintf_s(
            logPath,
            ARRAYSIZE(logPath),
            L"C:\\logs\\systeminformer_mcp_%04u%02u%02u_%02u%02u%02u.log",
            st.wYear,
            st.wMonth,
            st.wDay,
            st.wHour,
            st.wMinute,
            st.wSecond
            );
    }

    McpBridgeDebugLogHandle = CreateFileW(
        logPath,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
        );

    if (McpBridgeDebugLogHandle == INVALID_HANDLE_VALUE)
    {
        OutputDebugStringW(L"[systeminformer-mcp] Failed to open log file; debugger output only.\r\n");
        return;
    }

    // Also write the log path to stderr so tools like Cursor can see it
    {
        CHAR stderrMessage[512];
        DWORD bytesWritten;
        HANDLE stderrHandle = GetStdHandle(STD_ERROR_HANDLE);

        _snprintf_s(
            stderrMessage,
            sizeof(stderrMessage),
            _TRUNCATE,
            "[systeminformer-mcp] log file: %ws\r\n",
            logPath
            );

        if (stderrHandle && stderrHandle != INVALID_HANDLE_VALUE)
        {
            WriteFile(
                stderrHandle,
                stderrMessage,
                (DWORD)strlen(stderrMessage),
                &bytesWritten,
                NULL
                );
        }
    }

    MCP_BRIDGE_DEBUG_PRINTF("logging initialized (path=%ws)", logPath);
}

VOID McpBridgeShutdownDebugLogging(
    VOID
    )
{
    HANDLE logHandleToClose = INVALID_HANDLE_VALUE;

    if (McpBridgeDebugLoggingEnabled)
        MCP_BRIDGE_DEBUG_PRINTF("logging shutdown requested");

    AcquireSRWLockExclusive(&McpBridgeDebugLogLock);
    logHandleToClose = McpBridgeDebugLogHandle;
    McpBridgeDebugLogHandle = INVALID_HANDLE_VALUE;
    ReleaseSRWLockExclusive(&McpBridgeDebugLogLock);

    if (logHandleToClose != INVALID_HANDLE_VALUE)
        CloseHandle(logHandleToClose);

    McpBridgeDebugLoggingEnabled = FALSE;
}

VOID McpBridgeDebugWriteLine(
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

    if (McpBridgeDebugLogHandle != INVALID_HANDLE_VALUE)
    {
        AcquireSRWLockShared(&McpBridgeDebugLogLock);
        if (McpBridgeDebugLogHandle != INVALID_HANDLE_VALUE)
        {
            WriteFile(McpBridgeDebugLogHandle, buffer, (DWORD)totalLength, &bytesWritten, NULL);
            FlushFileBuffers(McpBridgeDebugLogHandle);
        }
        ReleaseSRWLockShared(&McpBridgeDebugLogLock);
    }
}

// Connect to plugin via named pipe with retry logic
NTSTATUS McpBridgeConnectToPlugin(
    VOID
    )
{
    ULONG retryCount = 0;
    NTSTATUS status = STATUS_UNSUCCESSFUL;

    MCP_BRIDGE_DEBUG_PRINTF("McpBridgeConnectToPlugin: attempting to connect to %ws", PIPE_NAME);

    while (retryCount < MAX_RETRY_ATTEMPTS)
    {
        McpBridgePipeHandle = CreateFileW(
            PIPE_NAME,
            GENERIC_READ | GENERIC_WRITE,
            0,
            NULL,
            OPEN_EXISTING,
            0,
            NULL
            );

        if (McpBridgePipeHandle != INVALID_HANDLE_VALUE)
        {
            MCP_BRIDGE_DEBUG_PRINTF("McpBridgeConnectToPlugin: connected successfully");
            // Reset read buffer for new connection
            PluginClientResetBuffer();
            return STATUS_SUCCESS;
        }

        DWORD error = GetLastError();
        if (error == ERROR_PIPE_BUSY)
        {
            retryCount++;
            MCP_BRIDGE_DEBUG_PRINTF("McpBridgeConnectToPlugin: pipe busy, retry %lu/%lu", retryCount, MAX_RETRY_ATTEMPTS);
            Sleep(RETRY_DELAY_MS);
        }
        else
        {
            MCP_BRIDGE_DEBUG_PRINTF("McpBridgeConnectToPlugin: CreateFileW failed with error %lu", error);
            return PhDosErrorToNtStatus(error);
        }
    }

    MCP_BRIDGE_DEBUG_PRINTF("McpBridgeConnectToPlugin: failed after %lu retries", MAX_RETRY_ATTEMPTS);
    return STATUS_UNSUCCESSFUL;
}

VOID McpBridgeDisconnectFromPlugin(
    VOID
    )
{
    if (McpBridgePipeHandle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(McpBridgePipeHandle);
        McpBridgePipeHandle = INVALID_HANDLE_VALUE;
        MCP_BRIDGE_DEBUG_PRINTF("McpBridgeDisconnectFromPlugin: disconnected");
    }
}

// Send a JSON request to plugin and wait for response
NTSTATUS PluginClientSendRequest(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    )
{
    SIZE_T jsonLength;
    PCSTR jsonString;
    DWORD bytesWritten;

    *ResponseObject = NULL;

    if (McpBridgePipeHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    // Step 1: Serialize request to compact JSON
    jsonString = json_object_to_json_string_length(RequestObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (!jsonString)
        return STATUS_INSUFFICIENT_RESOURCES;

    MCP_BRIDGE_DEBUG_PRINTF("PluginClientSendRequest: sending request (length=%zu)", jsonLength);
    
    // Force flush immediately to ensure this log appears
    if (McpBridgeDebugLogHandle != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(McpBridgeDebugLogHandle);
    }

    // Step 2: Write JSON + newline to pipe
    if (!WriteFile(McpBridgePipeHandle, jsonString, (DWORD)jsonLength, &bytesWritten, NULL))
    {
        MCP_BRIDGE_DEBUG_PRINTF("PluginClientSendRequest: WriteFile failed (error=%lu)", GetLastError());
        return PhDosErrorToNtStatus(GetLastError());
    }

    if (!WriteFile(McpBridgePipeHandle, "\n", 1, &bytesWritten, NULL))
    {
        MCP_BRIDGE_DEBUG_PRINTF("PluginClientSendRequest: WriteFile (newline) failed (error=%lu)", GetLastError());
        return PhDosErrorToNtStatus(GetLastError());
    }

    FlushFileBuffers(McpBridgePipeHandle);

    // Step 3: Read response
    NTSTATUS readStatus = PluginClientReadResponse(ResponseObject);
    
    if (!NT_SUCCESS(readStatus))
    {
        MCP_BRIDGE_DEBUG_PRINTF("PluginClientSendRequest: PluginClientReadResponse failed with status=0x%08X", (ULONG)readStatus);
    }
    
    return readStatus;
}

// Static buffer for reading plugin responses (preserved across calls)
// Note: PluginLineBuffer needs to be large enough for responses with many handles
// A process can have thousands of handles, each ~100-500 bytes of JSON
// Increased from 64KB to 4MB to handle large responses
static CHAR PluginReadBuffer[4096];
static CHAR PluginLineBuffer[4 * 1024 * 1024];  // 4 MB buffer
static ULONG PluginLineBufferPos = 0;

// Reset plugin read buffer (called on new connection)
VOID PluginClientResetBuffer(
    VOID
    )
{
    PluginLineBufferPos = 0;
}

// Read a JSON response from plugin
NTSTATUS PluginClientReadResponse(
    _Out_ PVOID* ResponseObject
    )
{
    DWORD bytesRead;
    PCHAR newlinePos;
    PPH_STRING responseLine = NULL;

    *ResponseObject = NULL;

    if (McpBridgePipeHandle == INVALID_HANDLE_VALUE)
    {
        MCP_BRIDGE_DEBUG_PRINTF("PluginClientReadResponse: pipe handle is invalid");
        return STATUS_INVALID_HANDLE;
    }
    
    // Do NOT reset lineBufferPos here - preserve any buffered data from previous reads
    // The buffer accumulates data and removes only the processed line, keeping leftovers
    // This handles pipelined responses correctly (Critical Issue #4 from LESSONS_LEARNED.md)

    while (TRUE)
    {
        // Check if we have a complete line in buffer
        newlinePos = memchr(PluginLineBuffer, '\n', PluginLineBufferPos);
        if (newlinePos)
        {
            ULONG lineLength = (ULONG)(newlinePos - PluginLineBuffer);
            
            responseLine = PhConvertUtf8ToUtf16Ex(PluginLineBuffer, lineLength);

            // Remove line from buffer, keep leftovers for next response
            ULONG remaining = PluginLineBufferPos - lineLength - 1;
            if (remaining > 0)
                memmove(PluginLineBuffer, newlinePos + 1, remaining);
            PluginLineBufferPos = remaining;

            if (!responseLine)
            {
                MCP_BRIDGE_DEBUG_PRINTF("PluginClientReadResponse: PhConvertUtf8ToUtf16Ex failed (no memory)");
                return STATUS_NO_MEMORY;
            }

            // Parse JSON response
            NTSTATUS parseStatus = PhCreateJsonParserEx(ResponseObject, responseLine, TRUE);
            
            if (!NT_SUCCESS(parseStatus))
            {
                // Log error with response preview for debugging
                CHAR preview[256];
                ULONG previewLen = lineLength < 255 ? lineLength : 255;
                memcpy(preview, PluginLineBuffer, previewLen);
                preview[previewLen] = '\0';
                
                MCP_BRIDGE_DEBUG_PRINTF("PluginClientReadResponse: PhCreateJsonParserEx failed with status=0x%08X, preview: %.200s", (ULONG)parseStatus, preview);
                
                PhDereferenceObject(responseLine);
                return STATUS_INVALID_PARAMETER;
            }

            PhDereferenceObject(responseLine);
            return STATUS_SUCCESS;
        }

        // Read more data
        if (!ReadFile(McpBridgePipeHandle, PluginReadBuffer, sizeof(PluginReadBuffer), &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                return STATUS_END_OF_FILE;
            MCP_BRIDGE_DEBUG_PRINTF("PluginClientReadResponse: ReadFile failed, error=%lu", error);
            return PhDosErrorToNtStatus(error);
        }

        if (bytesRead == 0)
        {
            return STATUS_END_OF_FILE;
        }

        // Check buffer overflow
        if (PluginLineBufferPos + bytesRead >= sizeof(PluginLineBuffer))
            return STATUS_BUFFER_TOO_SMALL;

        // Append to line buffer
        memcpy(PluginLineBuffer + PluginLineBufferPos, PluginReadBuffer, bytesRead);
        PluginLineBufferPos += bytesRead;
    }
}

// Read a line from stdin (buffered, newline-delimited) - used for raw JSON mode
NTSTATUS McpReadLine(
    _Out_ PPH_STRING* Line
    )
{
    HANDLE stdinHandle = GetStdHandle(STD_INPUT_HANDLE);
    CHAR readBuffer[4096];
    DWORD bytesRead;
    PCHAR newlinePos;

    *Line = NULL;

    if (stdinHandle == INVALID_HANDLE_VALUE)
    {
        MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: stdin handle is invalid");
        return STATUS_INVALID_HANDLE;
    }

    MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: starting, buffer has %lu bytes", McpLineBufferPos);

    while (TRUE)
    {
        // Check if we have a complete line in buffer
        newlinePos = memchr(McpLineBuffer, '\n', McpLineBufferPos);
        if (newlinePos)
        {
            ULONG lineLength = (ULONG)(newlinePos - McpLineBuffer);
            MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: found newline, line length=%lu, calling PhConvertUtf8ToUtf16Ex...", lineLength);
            
            // Debug: show first 100 chars of buffer before conversion
            {
                CHAR debugBuf[128];
                ULONG copyLen = (lineLength > 100) ? 100 : lineLength;
                memcpy(debugBuf, McpLineBuffer, copyLen);
                debugBuf[copyLen] = '\0';
                MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: buffer content: %s", debugBuf);
            }
            
            *Line = PhConvertUtf8ToUtf16Ex(McpLineBuffer, lineLength);
            MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: PhConvertUtf8ToUtf16Ex returned %p", *Line);

            // Remove line from buffer
            ULONG remaining = McpLineBufferPos - lineLength - 1;
            if (remaining > 0)
                memmove(McpLineBuffer, newlinePos + 1, remaining);
            McpLineBufferPos = remaining;

            if (*Line)
            {
                MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: success, returning line of %lu chars", (ULONG)((*Line)->Length / sizeof(WCHAR)));
                return STATUS_SUCCESS;
            }
            else
            {
                MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: PhConvertUtf8ToUtf16Ex failed, returning STATUS_NO_MEMORY");
                return STATUS_NO_MEMORY;
            }
        }

        MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: no newline yet, calling ReadFile (buffer=%lu bytes)", McpLineBufferPos);

        // Read more data
        if (!ReadFile(stdinHandle, readBuffer, sizeof(readBuffer), &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: ReadFile failed, error=%lu", error);
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
                return STATUS_END_OF_FILE;
            return PhDosErrorToNtStatus(error);
        }

        MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: ReadFile returned %lu bytes", bytesRead);

        if (bytesRead == 0)
        {
            MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: ReadFile returned 0 bytes (EOF)");
            return STATUS_END_OF_FILE;
        }

        // Log first few bytes for debugging
        if (bytesRead > 0)
        {
            CHAR debugPreview[64];
            ULONG previewLen = (bytesRead > 60) ? 60 : bytesRead;
            memcpy(debugPreview, readBuffer, previewLen);
            debugPreview[previewLen] = '\0';
            // Replace control characters for logging
            for (ULONG i = 0; i < previewLen; i++)
            {
                if (debugPreview[i] < 32 || debugPreview[i] > 126)
                    debugPreview[i] = '.';
            }
            MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: data preview: %.60s", debugPreview);
        }

        // Check buffer overflow
        if (McpLineBufferPos + bytesRead >= sizeof(McpLineBuffer))
        {
            MCP_BRIDGE_DEBUG_PRINTF("McpReadLine: buffer overflow");
            return STATUS_BUFFER_OVERFLOW;
        }

        // Append to line buffer
        memcpy(McpLineBuffer + McpLineBufferPos, readBuffer, bytesRead);
        McpLineBufferPos += bytesRead;
    }
}

// Read MCP request with format detection (supports both raw JSON and MCP stdio framing)
NTSTATUS McpReadRequest(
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
                MCP_BRIDGE_DEBUG_PRINTF("McpReadRequest: detected raw JSON mode (first byte=0x%02X '%c')", 
                    (unsigned int)peekByte, (peekByte >= 32 && peekByte < 127) ? (char)peekByte : '.');
            }
            else
            {
                McpRawJsonMode = FALSE;
                MCP_BRIDGE_DEBUG_PRINTF("McpReadRequest: detected MCP stdio framing mode (first byte=0x%02X '%c')", 
                    (unsigned int)peekByte, (peekByte >= 32 && peekByte < 127) ? (char)peekByte : '.');
            }
            McpFormatDetected = TRUE;
        }
        else
        {
            // No data available yet, default to MCP framing
            McpRawJsonMode = FALSE;
            McpFormatDetected = TRUE;
            MCP_BRIDGE_DEBUG_PRINTF("McpReadRequest: no data for detection, defaulting to MCP framing");
        }
    }

    // Step 2: Handle raw JSON mode (newline-delimited)
    if (McpRawJsonMode)
    {
        status = McpReadLine(RequestJson);
        if (NT_SUCCESS(status) && *RequestJson)
        {
            MCP_BRIDGE_DEBUG_PRINTF(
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
                MCP_BRIDGE_DEBUG_PRINTF(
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
        MCP_BRIDGE_DEBUG_PRINTF("McpReadRequest: invalid Content-Length of zero");
        if (leftoverBytes > 0)
            memmove(McpReadBuffer.Buffer, McpReadBuffer.Buffer + jsonBodyStart, leftoverBytes);
        McpReadBuffer.Size = leftoverBytes;
        return STATUS_INVALID_PARAMETER;
    }

    if (contentLength > MCP_MAX_REQUEST_SIZE)
    {
        MCP_BRIDGE_DEBUG_PRINTF(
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
    {
        PUCHAR jsonBytes = McpReadBuffer.Buffer + jsonBodyStart;
        *RequestJson = PhConvertUtf8ToUtf16Ex((PCSTR)jsonBytes, contentLength);
    }

    // Step 8: Preserve any leftover bytes for next request
    {
        ULONG totalRead = jsonBodyStart + contentLength;
        ULONG leftoverBytes = McpReadBuffer.Size - totalRead;
        if (leftoverBytes > 0)
        {
            memmove(McpReadBuffer.Buffer, McpReadBuffer.Buffer + totalRead, leftoverBytes);
        }
        McpReadBuffer.Size = leftoverBytes;
    }

    if (!*RequestJson)
        return STATUS_NO_MEMORY;

    MCP_BRIDGE_DEBUG_PRINTF(
        "McpReadRequest: completed payload size=%lu bytes",
        contentLength
        );

    return STATUS_SUCCESS;
}

// Write JSON response to stdout (supports both formats)
NTSTATUS McpWriteResponse(
    _In_ PVOID JsonObject
    )
{
    HANDLE stdoutHandle = GetStdHandle(STD_OUTPUT_HANDLE);
    SIZE_T jsonLength;
    PCSTR jsonString;
    DWORD bytesWritten;
    DWORD totalBytesWritten;
    ULONG bytesToWrite;
    ULONG bytesRemaining;
    BOOLEAN writeSuccess;
    CHAR headerBuffer[64];
    NTSTATUS status = STATUS_SUCCESS;

    if (stdoutHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    jsonString = json_object_to_json_string_length(JsonObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (!jsonString || jsonLength == 0)
        return STATUS_UNSUCCESSFUL;

    if (McpRawJsonMode)
    {
        // Raw JSON mode: Write JSON body directly followed by newline
        MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: writing raw JSON mode response (%zu bytes)", jsonLength);
        
        // Step 1: Write JSON body (handle partial writes)
        bytesRemaining = (ULONG)jsonLength;
        totalBytesWritten = 0;
        while (bytesRemaining > 0)
        {
            bytesToWrite = bytesRemaining;
            writeSuccess = WriteFile(stdoutHandle, jsonString + totalBytesWritten, bytesToWrite, &bytesWritten, NULL);
            if (!writeSuccess || bytesWritten == 0)
            {
                status = PhDosErrorToNtStatus(GetLastError());
                MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: WriteFile failed, status=0x%08X, wrote %lu of %lu bytes", 
                    (ULONG)status, totalBytesWritten, (ULONG)jsonLength);
                return status;
            }
            totalBytesWritten += bytesWritten;
            bytesRemaining -= bytesWritten;
        }
        
        // Step 2: Write newline
        writeSuccess = WriteFile(stdoutHandle, "\n", 1, &bytesWritten, NULL);
        if (!writeSuccess || bytesWritten != 1)
        {
            status = PhDosErrorToNtStatus(GetLastError());
            MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: failed to write newline, status=0x%08X", (ULONG)status);
            return status;
        }
        
        MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: wrote %lu bytes + newline", totalBytesWritten);
    }
    else
    {
        // MCP stdio framing mode: Write Content-Length header followed by JSON body
        _snprintf_s(headerBuffer, sizeof(headerBuffer), _TRUNCATE,
            "Content-Length: %llu\r\n\r\n", (ULONGLONG)jsonLength);
        MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: writing framed response (header + %zu bytes)", jsonLength);
        
        // Step 1: Write header
        writeSuccess = WriteFile(stdoutHandle, headerBuffer, (ULONG)strlen(headerBuffer), &bytesWritten, NULL);
        if (!writeSuccess)
        {
            status = PhDosErrorToNtStatus(GetLastError());
            MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: failed to write header, status=0x%08X", (ULONG)status);
            return status;
        }
        
        // Step 2: Write JSON body (handle partial writes)
        bytesRemaining = (ULONG)jsonLength;
        totalBytesWritten = 0;
        while (bytesRemaining > 0)
        {
            bytesToWrite = bytesRemaining;
            writeSuccess = WriteFile(stdoutHandle, jsonString + totalBytesWritten, bytesToWrite, &bytesWritten, NULL);
            if (!writeSuccess || bytesWritten == 0)
            {
                status = PhDosErrorToNtStatus(GetLastError());
                MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: WriteFile failed, status=0x%08X, wrote %lu of %lu bytes", 
                    (ULONG)status, totalBytesWritten, (ULONG)jsonLength);
                return status;
            }
            totalBytesWritten += bytesWritten;
            bytesRemaining -= bytesWritten;
        }
        
        MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: wrote header + %lu bytes", totalBytesWritten);
    }

    // Step 3: Flush stdout to ensure data is sent
    FlushFileBuffers(stdoutHandle);
    MCP_BRIDGE_DEBUG_PRINTF("McpWriteResponse: flushed stdout");
    return STATUS_SUCCESS;
}
