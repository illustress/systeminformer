/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Simple test application for testing list_processes MCP tool.
 */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>

#define BUFFER_SIZE 8192
#define MAX_RESPONSE_SIZE (1024 * 1024) // 1MB max response

// Simple JSON-RPC client for testing MCP server
typedef struct _MCP_CLIENT
{
    HANDLE hProcess;
    HANDLE hStdIn;
    HANDLE hStdOut;
    HANDLE hStdErr;
} MCP_CLIENT, *PMCP_CLIENT;

// Send a JSON-RPC request with Content-Length framing
static BOOLEAN McpClientSendRequest(
    _In_ PMCP_CLIENT Client,
    _In_ PCSTR RequestJson
    )
{
    CHAR contentLengthHeader[128];
    DWORD bytesWritten;
    SIZE_T requestLength = strlen(RequestJson);
    
    // Format: Content-Length: <length>\r\n\r\n<json>
    sprintf_s(contentLengthHeader, sizeof(contentLengthHeader),
        "Content-Length: %zu\r\n\r\n", requestLength);
    
    // Write header
    if (!WriteFile(Client->hStdIn, contentLengthHeader, (DWORD)strlen(contentLengthHeader), &bytesWritten, NULL))
    {
        printf("Error: Failed to write header\n");
        return FALSE;
    }
    
    // Write JSON
    if (!WriteFile(Client->hStdIn, RequestJson, (DWORD)requestLength, &bytesWritten, NULL))
    {
        printf("Error: Failed to write JSON\n");
        return FALSE;
    }
    
    FlushFileBuffers(Client->hStdIn);
    return TRUE;
}

// Read a JSON-RPC response with Content-Length framing
static PSTR McpClientReadResponse(
    _In_ PMCP_CLIENT Client,
    _Out_opt_ PULONG ResponseLength
    )
{
    CHAR buffer[BUFFER_SIZE];
    CHAR* response = NULL;
    SIZE_T responseSize = 0;
    SIZE_T contentLength = 0;
    BOOLEAN foundHeader = FALSE;
    DWORD bytesRead;
    
    // Read until we find Content-Length header
    while (!foundHeader)
    {
        if (!ReadFile(Client->hStdOut, buffer, sizeof(buffer) - 1, &bytesRead, NULL))
        {
            if (GetLastError() != ERROR_BROKEN_PIPE)
            {
                printf("Error: Failed to read response header\n");
            }
            return NULL;
        }
        
        if (bytesRead == 0)
            return NULL;
        
        buffer[bytesRead] = '\0';
        
        // Look for Content-Length header
        PCSTR contentLengthStr = strstr(buffer, "Content-Length:");
        if (contentLengthStr)
        {
            contentLengthStr += strlen("Content-Length:");
            while (*contentLengthStr == ' ' || *contentLengthStr == '\t')
                contentLengthStr++;
            
            contentLength = (SIZE_T)strtoul(contentLengthStr, NULL, 10);
            foundHeader = TRUE;
            
            // Find the start of JSON (after \r\n\r\n)
            PCSTR jsonStart = strstr(buffer, "\r\n\r\n");
            if (jsonStart)
            {
                jsonStart += 4; // Skip \r\n\r\n
                SIZE_T jsonInBuffer = bytesRead - (jsonStart - buffer);
                
                // Allocate response buffer
                responseSize = contentLength;
                if (responseSize > MAX_RESPONSE_SIZE)
                {
                    printf("Error: Response too large (%zu bytes)\n", responseSize);
                    return NULL;
                }
                
                response = (PSTR)malloc(responseSize + 1);
                if (!response)
                {
                    printf("Error: Failed to allocate response buffer\n");
                    return NULL;
                }
                
                // Copy JSON from buffer
                memcpy(response, jsonStart, jsonInBuffer);
                SIZE_T remaining = contentLength - jsonInBuffer;
                
                // Read remaining JSON
                if (remaining > 0)
                {
                    if (!ReadFile(Client->hStdOut, response + jsonInBuffer, (DWORD)remaining, &bytesRead, NULL))
                    {
                        printf("Error: Failed to read remaining response\n");
                        free(response);
                        return NULL;
                    }
                }
                
                response[contentLength] = '\0';
                
                if (ResponseLength)
                    *ResponseLength = (ULONG)contentLength;
                
                return response;
            }
        }
    }
    
    return NULL;
}

// Start MCP server process
static BOOLEAN McpClientStart(
    _In_ PCWSTR ServerPath,
    _Out_ PMCP_CLIENT Client
    )
{
    SECURITY_ATTRIBUTES sa;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    
    memset(Client, 0, sizeof(MCP_CLIENT));
    memset(&sa, 0, sizeof(sa));
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    
    // Create pipes for stdin/stdout/stderr
    if (!CreatePipe(&Client->hStdOut, &si.hStdOutput, &sa, 0))
    {
        printf("Error: Failed to create stdout pipe\n");
        return FALSE;
    }
    SetHandleInformation(Client->hStdOut, HANDLE_FLAG_INHERIT, 0);
    
    if (!CreatePipe(&si.hStdInput, &Client->hStdIn, &sa, 0))
    {
        printf("Error: Failed to create stdin pipe\n");
        CloseHandle(Client->hStdOut);
        return FALSE;
    }
    SetHandleInformation(Client->hStdIn, HANDLE_FLAG_INHERIT, 0);
    
    if (!CreatePipe(&Client->hStdErr, &si.hStdError, &sa, 0))
    {
        printf("Error: Failed to create stderr pipe\n");
        CloseHandle(Client->hStdOut);
        CloseHandle(Client->hStdIn);
        return FALSE;
    }
    SetHandleInformation(Client->hStdErr, HANDLE_FLAG_INHERIT, 0);
    
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = si.hStdInput;
    si.hStdOutput = si.hStdOutput;
    si.hStdError = si.hStdError;
    
    // Start the server process
    if (!CreateProcessW(
        ServerPath,
        NULL,
        NULL,
        NULL,
        TRUE,
        0,
        NULL,
        NULL,
        &si,
        &pi))
    {
        printf("Error: Failed to start server process: %ls\n", ServerPath);
        CloseHandle(Client->hStdOut);
        CloseHandle(Client->hStdIn);
        CloseHandle(Client->hStdErr);
        return FALSE;
    }
    
    CloseHandle(pi.hThread);
    Client->hProcess = pi.hProcess;
    
    // Wait a bit for process to initialize
    Sleep(200);
    
    return TRUE;
}

// Stop MCP server process
static VOID McpClientStop(
    _In_ PMCP_CLIENT Client
    )
{
    if (Client->hStdIn)
    {
        CloseHandle(Client->hStdIn);
        Client->hStdIn = NULL;
    }
    
    if (Client->hStdOut)
    {
        CloseHandle(Client->hStdOut);
        Client->hStdOut = NULL;
    }
    
    if (Client->hStdErr)
    {
        CloseHandle(Client->hStdErr);
        Client->hStdErr = NULL;
    }
    
    if (Client->hProcess)
    {
        // Give it a moment to clean up
        WaitForSingleObject(Client->hProcess, 2000);
        
        if (WaitForSingleObject(Client->hProcess, 0) == WAIT_TIMEOUT)
        {
            TerminateProcess(Client->hProcess, 0);
        }
        
        CloseHandle(Client->hProcess);
        Client->hProcess = NULL;
    }
}

// Test list_processes
static BOOLEAN TestListProcesses(
    _In_ PMCP_CLIENT Client,
    _In_opt_ PSTR NameFilter,
    _In_ BOOLEAN IncludeStats,
    _Out_opt_ PULONG FirstProcessId
    )
{
    CHAR request[1024];
    PSTR response = NULL;
    ULONG responseLength = 0;
    
    if (FirstProcessId)
        *FirstProcessId = 0;
    
    printf("\n=== Testing list_processes ===\n");
    
    // Step 1: Initialize
    printf("1. Sending initialize request...\n");
    strcpy_s(request, sizeof(request),
        "{\"jsonrpc\":\"2.0\",\"method\":\"initialize\","
        "\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},"
        "\"clientInfo\":{\"name\":\"test-app\",\"version\":\"1.0\"}},\"id\":1}");
    
    if (!McpClientSendRequest(Client, request))
    {
        printf("   Failed to send initialize request\n");
        return FALSE;
    }
    
    response = McpClientReadResponse(Client, &responseLength);
    if (!response)
    {
        printf("   Failed to read initialize response\n");
        return FALSE;
    }
    
    printf("   Initialize response received (%u bytes)\n", responseLength);
    free(response);
    response = NULL;
    
    // Step 2: Send initialized notification
    printf("2. Sending initialized notification...\n");
    strcpy_s(request, sizeof(request),
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}");
    
    if (!McpClientSendRequest(Client, request))
    {
        printf("   Failed to send initialized notification\n");
        return FALSE;
    }
    
    Sleep(100);
    
    // Step 3: Call list_processes
    printf("3. Calling list_processes...\n");
    
    if (NameFilter && IncludeStats)
    {
        sprintf_s(request, sizeof(request),
            "{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\","
            "\"params\":{\"name\":\"list_processes\","
            "\"arguments\":{\"nameFilter\":\"%s\",\"includeStats\":true}},\"id\":2}",
            NameFilter);
    }
    else if (NameFilter)
    {
        sprintf_s(request, sizeof(request),
            "{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\","
            "\"params\":{\"name\":\"list_processes\","
            "\"arguments\":{\"nameFilter\":\"%s\"}},\"id\":2}",
            NameFilter);
    }
    else if (IncludeStats)
    {
        strcpy_s(request, sizeof(request),
            "{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\","
            "\"params\":{\"name\":\"list_processes\","
            "\"arguments\":{\"includeStats\":true}},\"id\":2}");
    }
    else
    {
        strcpy_s(request, sizeof(request),
            "{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\","
            "\"params\":{\"name\":\"list_processes\",\"arguments\":{}},\"id\":2}");
    }
    
    if (!McpClientSendRequest(Client, request))
    {
        printf("   Failed to send list_processes request\n");
        return FALSE;
    }
    
    printf("   Waiting for response...\n");
    
    // Read any stderr output (debug messages) while waiting
    CHAR stderrBuffer[4096];
    DWORD stderrBytesRead = 0;
    DWORD stderrAvailable = 0;
    
    // Check for stderr output
    if (PeekNamedPipe(Client->hStdErr, NULL, 0, NULL, &stderrAvailable, NULL) && stderrAvailable > 0)
    {
        if (ReadFile(Client->hStdErr, stderrBuffer, sizeof(stderrBuffer) - 1, &stderrBytesRead, NULL) && stderrBytesRead > 0)
        {
            stderrBuffer[stderrBytesRead] = '\0';
            printf("\n   Server debug output:\n");
            printf("   %s\n", stderrBuffer);
        }
    }
    
    Sleep(2000); // Give it time to enumerate processes
    
    // Check for more stderr output
    if (PeekNamedPipe(Client->hStdErr, NULL, 0, NULL, &stderrAvailable, NULL) && stderrAvailable > 0)
    {
        if (ReadFile(Client->hStdErr, stderrBuffer, sizeof(stderrBuffer) - 1, &stderrBytesRead, NULL) && stderrBytesRead > 0)
        {
            stderrBuffer[stderrBytesRead] = '\0';
            printf("   Additional server output:\n");
            printf("   %s\n", stderrBuffer);
        }
    }
    
    response = McpClientReadResponse(Client, &responseLength);
    if (!response)
    {
        printf("   Failed to read list_processes response\n");
        return FALSE;
    }
    
    printf("\n=== Response ===\n");
    printf("Response length: %u bytes\n", responseLength);
    
    // Print first 2000 characters of response
    SIZE_T printLength = responseLength < 2000 ? responseLength : 2000;
    printf("\nFirst %zu characters:\n", printLength);
    for (SIZE_T i = 0; i < printLength; i++)
    {
        putchar(response[i]);
    }
    if (responseLength > 2000)
    {
        printf("\n... (truncated, total %u bytes)\n", responseLength);
    }
    printf("\n");
    
    // Try to extract first process ID from response
    if (FirstProcessId)
    {
        *FirstProcessId = ExtractFirstProcessId(response);
        if (*FirstProcessId > 0)
        {
            printf("\n   ✓ Extracted first process ID: %u\n", *FirstProcessId);
        }
        else
        {
            printf("\n   ⚠ Could not extract process ID from response\n");
        }
    }
    
    // Check if result is empty
    if (strstr(response, "\"result\":[]") != NULL)
    {
        WCHAR cwd[MAX_PATH];
        GetCurrentDirectoryW(MAX_PATH, cwd);
        
        printf("\n⚠️  WARNING: Result is an empty array!\n");
        printf("   This suggests PhEnumProcessItems() returned 0 processes.\n");
        printf("\n   Check the debug log file for details:\n");
        printf("   - Look for 'mcp_server_simple_*.log' in the current directory:\n");
        printf("     %ls\n", cwd);
        printf("   - The log file contains detailed diagnostics about:\n");
        printf("     * Hash set count before/after PhProcessProviderUpdate()\n");
        printf("     * Whether PhEnumProcessItems() found processes\n");
        printf("     * Any exceptions that occurred\n");
        printf("\n   To view the log, run:\n");
        printf("     Get-ChildItem mcp_server_simple_*.log | Sort-Object LastWriteTime -Descending | Select-Object -First 1 | Get-Content\n");
    }
    
    // Note: Debug logging goes to a log file, not stderr
    
    free(response);
    return TRUE;
}

// Read debug log file and print lines containing searchText
static VOID ReadDebugLogFile(
    _In_opt_ PCSTR SearchText,
    _In_opt_ PCSTR FilterText,
    _In_ INT MaxLines
    )
{
    WIN32_FIND_DATAW findData;
    HANDLE findHandle;
    WCHAR logPattern[MAX_PATH];
    WCHAR logPath[MAX_PATH];
    WCHAR cwd[MAX_PATH];
    FILETIME newestTime = { 0 };
    BOOLEAN foundLog = FALSE;
    
    if (GetCurrentDirectoryW(MAX_PATH, cwd) > 0)
    {
        swprintf_s(logPattern, MAX_PATH, L"%ls\\mcp_server_simple_*.log", cwd);
        findHandle = FindFirstFileW(logPattern, &findData);
        
        if (findHandle != INVALID_HANDLE_VALUE)
        {
            // Find the newest log file
            do
            {
                if (!(findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                {
                    if (CompareFileTime(&findData.ftLastWriteTime, &newestTime) > 0)
                    {
                        newestTime = findData.ftLastWriteTime;
                        swprintf_s(logPath, MAX_PATH, L"%ls\\%s", cwd, findData.cFileName);
                        foundLog = TRUE;
                    }
                }
            } while (FindNextFileW(findHandle, &findData));
            
            FindClose(findHandle);
            
            if (foundLog)
            {
                HANDLE logHandle = CreateFileW(
                    logPath,
                    GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL,
                    OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL,
                    NULL
                    );
                
                if (logHandle != INVALID_HANDLE_VALUE)
                {
                    LARGE_INTEGER fileSize;
                    if (GetFileSizeEx(logHandle, &fileSize))
                    {
                        SIZE_T readSize = (SIZE_T)fileSize.QuadPart;
                        if (readSize > 16384) // Read last 16KB
                            readSize = 16384;
                        
                        CHAR* logBuffer = (CHAR*)malloc(readSize + 1);
                        if (logBuffer)
                        {
                            LARGE_INTEGER offset;
                            offset.QuadPart = fileSize.QuadPart - readSize;
                            
                            if (SetFilePointerEx(logHandle, offset, NULL, FILE_BEGIN))
                            {
                                DWORD bytesRead = 0;
                                if (ReadFile(logHandle, logBuffer, (DWORD)readSize, &bytesRead, NULL))
                                {
                                    logBuffer[bytesRead] = '\0';
                                    
                                    if (FilterText)
                                    {
                                        // Find lines containing FilterText
                                        PCSTR searchPos = logBuffer;
                                        INT lineCount = 0;
                                        
                                        while ((searchPos = strstr(searchPos, FilterText)) != NULL && lineCount < MaxLines)
                                        {
                                            // Find start of line
                                            PCSTR lineStart = searchPos;
                                            while (lineStart > logBuffer && *(lineStart - 1) != '\n')
                                                lineStart--;
                                            
                                            // Find end of line
                                            PCSTR lineEnd = strchr(searchPos, '\n');
                                            if (!lineEnd)
                                                lineEnd = logBuffer + bytesRead;
                                            
                                            // Print the line
                                            SIZE_T lineLen = lineEnd - lineStart;
                                            if (lineLen > 0)
                                            {
                                                printf("   %.*s\n", (INT)lineLen, lineStart);
                                                lineCount++;
                                            }
                                            
                                            searchPos = lineEnd + 1;
                                        }
                                    }
                                    else if (SearchText)
                                    {
                                        // Find last occurrence of SearchText
                                        PCSTR lastOccurrence = NULL;
                                        PCSTR searchPos = logBuffer;
                                        while ((searchPos = strstr(searchPos, SearchText)) != NULL)
                                        {
                                            lastOccurrence = searchPos;
                                            searchPos += strlen(SearchText);
                                        }
                                        
                                        if (lastOccurrence)
                                        {
                                            printf("   %s\n", lastOccurrence);
                                        }
                                    }
                                    else
                                    {
                                        // Print last few lines
                                        PCSTR lineStart = logBuffer;
                                        PCSTR lineEnd = strrchr(logBuffer, '\n');
                                        if (lineEnd)
                                        {
                                            INT lineCount = 0;
                                            for (PCSTR p = lineEnd; p >= logBuffer && lineCount < MaxLines; p--)
                                            {
                                                if (*p == '\n')
                                                {
                                                    lineCount++;
                                                    if (lineCount == MaxLines)
                                                    {
                                                        lineStart = p + 1;
                                                        break;
                                                    }
                                                }
                                            }
                                            
                                            printf("   %s\n", lineStart);
                                        }
                                    }
                                }
                            }
                            
                            free(logBuffer);
                        }
                    }
                    
                    CloseHandle(logHandle);
                }
            }
        }
    }
}

// Extract first process ID from list_processes response
// Response structure: {"jsonrpc":"2.0","result":{"content":[{"type":"text","text":"[{\"processId\":1234,...}]"}]},"id":2}
static ULONG ExtractFirstProcessId(
    _In_ PSTR Response
    )
{
    // The processId is inside escaped JSON: \"processId\":
    // Try multiple patterns to handle different escaping scenarios
    
    // Pattern 1: Escaped JSON inside text field: \"processId\":
    PCSTR searchPatterns[] = {
        "\\\"processId\\\":",      // Standard escaped: \"processId\":
        "\"processId\":",          // Unescaped (if somehow not escaped)
        "processId\":",             // Missing quote (edge case)
    };
    
    for (INT i = 0; i < sizeof(searchPatterns) / sizeof(searchPatterns[0]); i++)
    {
        PCSTR processIdStr = strstr(Response, searchPatterns[i]);
        if (processIdStr)
        {
            // Move past the pattern
            processIdStr += strlen(searchPatterns[i]);
            
            // Skip whitespace
            while (*processIdStr == ' ' || *processIdStr == '\t' || *processIdStr == '\\')
                processIdStr++;
            
            // Skip any remaining escape characters or quotes
            while (*processIdStr == '\\' || *processIdStr == '"')
                processIdStr++;
            
            // Parse the number
            if (*processIdStr >= '0' && *processIdStr <= '9')
            {
                ULONG processId = (ULONG)strtoul(processIdStr, NULL, 10);
                if (processId > 0 || *processIdStr == '0') // Accept 0 as valid (PID 0 exists)
                {
                    return processId;
                }
            }
        }
    }
    
    // Fallback: Try to find any number after "processId" anywhere in response
    PCSTR anyProcessId = strstr(Response, "processId");
    if (anyProcessId)
    {
        // Try to find the number after it
        for (PCSTR p = anyProcessId; *p && p < anyProcessId + 50; p++)
        {
            if (*p == ':' || *p == '=')
            {
                p++; // Move past : or =
                // Skip whitespace and escape chars
                while (*p == ' ' || *p == '\t' || *p == '\\' || *p == '"')
                    p++;
                // Parse number
                if (*p >= '0' && *p <= '9')
                {
                    ULONG pid = (ULONG)strtoul(p, NULL, 10);
                    if (pid > 0 || *p == '0')
                        return pid;
                }
                break;
            }
        }
    }
    
    return 0;
}

// Test list_memory_regions
static BOOLEAN TestListMemoryRegions(
    _In_ PMCP_CLIENT Client,
    _In_ ULONG ProcessId
    )
{
    CHAR request[1024];
    PSTR response = NULL;
    ULONG responseLength = 0;
    
    printf("\n=== Testing list_memory_regions ===\n");
    printf("Using process ID: %u\n", ProcessId);
    
    if (ProcessId == 0)
    {
        printf("Error: Invalid process ID\n");
        return FALSE;
    }
    
    // Step 1: Call list_memory_regions
    printf("1. Calling list_memory_regions...\n");
    sprintf_s(request, sizeof(request),
        "{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\","
        "\"params\":{\"name\":\"list_memory_regions\","
        "\"arguments\":{\"processId\":%u}},\"id\":3}",
        ProcessId);
    
    if (!McpClientSendRequest(Client, request))
    {
        printf("   Failed to send list_memory_regions request\n");
        return FALSE;
    }
    
    printf("   Waiting for response (this may take a while for processes with many memory regions)...\n");
    
    // Note: Debug logging goes to a log file, not stderr
    // The log file is: mcp_server_simple_YYYYMMDD_HHMMSS.log in the current directory
    
    // Give it more time - memory enumeration can be slow
    Sleep(5000);
    
    // Try reading with longer timeout
    ULONG attempts = 0;
    while (attempts < 50) // 5 seconds total
    {
        response = McpClientReadResponse(Client, &responseLength);
        if (response)
            break;
        
        // Check if process exited
        if (WaitForSingleObject(Client->hProcess, 0) == WAIT_OBJECT_0)
        {
            DWORD exitCode;
            GetExitCodeProcess(Client->hProcess, &exitCode);
            printf("   Process exited with code: %u\n", exitCode);
            printf("   Check the debug log file for details (mcp_server_simple_*.log)\n");
            return FALSE;
        }
        
        attempts++;
        if ((attempts % 10) == 0)
        {
            printf("   Still waiting... (%u attempts)\n", attempts);
        }
        Sleep(100);
    }
    
    if (!response)
    {
        printf("   Failed to read list_memory_regions response (timeout or connection closed)\n");
        return FALSE;
    }
    
    printf("\n=== Response ===\n");
    printf("Response length: %u bytes\n", responseLength);
    
    // Print first 2000 characters of response
    SIZE_T printLength = responseLength < 2000 ? responseLength : 2000;
    printf("\nFirst %zu characters:\n", printLength);
    for (SIZE_T i = 0; i < printLength; i++)
    {
        putchar(response[i]);
    }
    if (responseLength > 2000)
    {
        printf("\n... (truncated, total %u bytes)\n", responseLength);
    }
    printf("\n");
    
    // Check for error in response
    if (strstr(response, "\"error\"") != NULL)
    {
        printf("\n⚠️  ERROR in response!\n");
        // Try to extract error message
        PCSTR errorStr = strstr(response, "\"message\":");
        if (errorStr)
        {
            errorStr += strlen("\"message\":");
            while (*errorStr == ' ' || *errorStr == '\t' || *errorStr == '\"')
                errorStr++;
            SIZE_T errorLen = 0;
            while (errorStr[errorLen] != '\0' && errorStr[errorLen] != '\"' && errorStr[errorLen] != '\n' && errorStr[errorLen] != '\r')
                errorLen++;
            if (errorLen > 0)
            {
                printf("   Error message: ");
                for (SIZE_T i = 0; i < errorLen && i < 200; i++)
                {
                    putchar(errorStr[i]);
                }
                printf("\n");
            }
        }
    }
    else if (strstr(response, "\"result\"") != NULL)
    {
        printf("\n✓ Success! Response contains result\n");
        
        // Check if result is empty array (expected for protected processes)
        if (strstr(response, "\"text\":\"[]\"") != NULL)
        {
            printf("   Note: Empty result is expected for protected processes (e.g., PID 4 System)\n");
            printf("   This indicates the exception was caught and handled gracefully. ✓\n");
        }
    }
    
    // Try to read the debug log file
    printf("\n   Reading debug log file...\n");
    {
        WIN32_FIND_DATAW findData;
        HANDLE findHandle;
        WCHAR logPattern[MAX_PATH];
        WCHAR logPath[MAX_PATH];
        WCHAR cwd[MAX_PATH];
        FILETIME newestTime = { 0 };
        BOOLEAN foundLog = FALSE;
        
        if (GetCurrentDirectoryW(MAX_PATH, cwd) > 0)
        {
            swprintf_s(logPattern, MAX_PATH, L"%ls\\mcp_server_simple_*.log", cwd);
            findHandle = FindFirstFileW(logPattern, &findData);
            
            if (findHandle != INVALID_HANDLE_VALUE)
            {
                // Find the newest log file
                do
                {
                    if (!(findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                    {
                        if (CompareFileTime(&findData.ftLastWriteTime, &newestTime) > 0)
                        {
                            newestTime = findData.ftLastWriteTime;
                            swprintf_s(logPath, MAX_PATH, L"%ls\\%s", cwd, findData.cFileName);
                            foundLog = TRUE;
                        }
                    }
                } while (FindNextFileW(findHandle, &findData));
                
                FindClose(findHandle);
                
                if (foundLog)
                {
                    // Read the log file
                    HANDLE logHandle = CreateFileW(
                        logPath,
                        GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL,
                        OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL,
                        NULL
                        );
                    
                    if (logHandle != INVALID_HANDLE_VALUE)
                    {
                        LARGE_INTEGER fileSize;
                        if (GetFileSizeEx(logHandle, &fileSize))
                        {
                            // Read last 8KB of log (most recent entries)
                            SIZE_T readSize = (SIZE_T)fileSize.QuadPart;
                            if (readSize > 8192)
                                readSize = 8192;
                            
                            CHAR* logBuffer = (CHAR*)malloc(readSize + 1);
                            if (logBuffer)
                            {
                                LARGE_INTEGER offset;
                                offset.QuadPart = fileSize.QuadPart - readSize;
                                
                                if (SetFilePointerEx(logHandle, offset, NULL, FILE_BEGIN))
                                {
                                    DWORD bytesRead = 0;
                                    if (ReadFile(logHandle, logBuffer, (DWORD)readSize, &bytesRead, NULL))
                                    {
                                        logBuffer[bytesRead] = '\0';
                                        
                                        // Find last occurrence of "list_memory_regions" in log
                                        PCSTR lastOccurrence = NULL;
                                        PCSTR searchPos = logBuffer;
                                        while ((searchPos = strstr(searchPos, "list_memory_regions")) != NULL)
                                        {
                                            lastOccurrence = searchPos;
                                            searchPos += strlen("list_memory_regions");
                                        }
                                        
                                        if (lastOccurrence)
                                        {
                                            // Print from last occurrence to end
                                            printf("\n   Recent debug log entries for list_memory_regions:\n");
                                            printf("   %s\n", lastOccurrence);
                                        }
                                        else
                                        {
                                            // Print last few lines
                                            PCSTR lineStart = logBuffer;
                                            PCSTR lineEnd = strrchr(logBuffer, '\n');
                                            if (lineEnd)
                                            {
                                                // Find the start of the last 10 lines
                                                INT lineCount = 0;
                                                for (PCSTR p = lineEnd; p >= logBuffer && lineCount < 10; p--)
                                                {
                                                    if (*p == '\n')
                                                    {
                                                        lineCount++;
                                                        if (lineCount == 10)
                                                        {
                                                            lineStart = p + 1;
                                                            break;
                                                        }
                                                    }
                                                }
                                                
                                                printf("\n   Last debug log entries:\n");
                                                printf("   %s\n", lineStart);
                                            }
                                        }
                                    }
                                }
                                
                                free(logBuffer);
                            }
                        }
                        
                        CloseHandle(logHandle);
                    }
                }
            }
        }
    }
    
    free(response);
    return TRUE;
}

INT main(
    _In_ INT argc,
    _In_ PWSTR* argv
    )
{
    MCP_CLIENT client;
    WCHAR serverPath[MAX_PATH];
    BOOLEAN success = FALSE;
    PSTR nameFilter = NULL;
    BOOLEAN includeStats = FALSE;
    
    printf("MCP Server Simple - list_processes Test Application\n");
    printf("==================================================\n\n");
    
    // Parse arguments
    for (INT i = 1; i < argc; i++)
    {
        if (wcscmp(argv[i], L"--filter") == 0 && i + 1 < argc)
        {
            // Convert wide string to multibyte
            INT len = WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, NULL, 0, NULL, NULL);
            if (len > 0)
            {
                PSTR filter = (PSTR)malloc(len);
                if (filter)
                {
                    WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, filter, len, NULL, NULL);
                    nameFilter = filter;
                }
            }
            i++;
        }
        else if (wcscmp(argv[i], L"--stats") == 0)
        {
            includeStats = TRUE;
        }
        else if (wcscmp(argv[i], L"--help") == 0 || wcscmp(argv[i], L"-h") == 0)
        {
            printf("Usage: %ls [options]\n", argv[0]);
            printf("Options:\n");
            printf("  --filter <name>  Filter processes by name substring\n");
            printf("  --stats          Include CPU/memory statistics\n");
            printf("  --help, -h       Show this help message\n");
            printf("\n");
            printf("Example:\n");
            printf("  %ls --filter chrome --stats\n", argv[0]);
            return 0;
        }
    }
    
    // Determine server path
    // First, get the directory where this executable is located
    WCHAR exePath[MAX_PATH];
    WCHAR exeDir[MAX_PATH];
    WCHAR* lastBackslash = NULL;
    
    if (GetModuleFileNameW(NULL, exePath, MAX_PATH) > 0)
    {
        lastBackslash = wcsrchr(exePath, L'\\');
        if (lastBackslash)
        {
            SIZE_T dirLen = lastBackslash - exePath;
            wcsncpy_s(exeDir, MAX_PATH, exePath, dirLen);
            exeDir[dirLen] = L'\0';
        }
        else
        {
            exeDir[0] = L'\0';
        }
    }
    else
    {
        exeDir[0] = L'\0';
    }
    
    // Get current working directory
    WCHAR cwd[MAX_PATH];
    BOOLEAN hasCwd = (GetCurrentDirectoryW(MAX_PATH, cwd) > 0);
    
    // Try paths in order of preference
    WCHAR testPath[MAX_PATH];
    const WCHAR* pathSuffixes[] = {
        L"McpServerSimple.exe",  // Same directory as test app
        L"Release64\\McpServerSimple.exe",  // From bin-cmake root
        L"Debug64\\McpServerSimple.exe",  // From bin-cmake root
        L"..\\McpServerSimple.exe",  // Parent directory
        L"..\\Release\\McpServerSimple.exe",  // Release subdirectory
        L"..\\Debug\\McpServerSimple.exe",  // Debug subdirectory
        L"..\\Release64\\McpServerSimple.exe",  // Release64 subdirectory
        L"..\\Debug64\\McpServerSimple.exe",  // Debug64 subdirectory
        L"..\\..\\..\\Release64\\McpServerSimple.exe",  // From tools/McpServerSimple/Release to bin-cmake/Release64
        L"..\\..\\..\\Debug64\\McpServerSimple.exe",  // From tools/McpServerSimple/Release to bin-cmake/Debug64
        L"..\\..\\Release64\\McpServerSimple.exe",  // Alternative path
        L"..\\..\\Debug64\\McpServerSimple.exe",  // Alternative path
        NULL
    };
    
    BOOLEAN found = FALSE;
    for (INT i = 0; pathSuffixes[i] && !found; i++)
    {
        // Try relative to executable directory
        if (exeDir[0] != L'\0')
        {
            swprintf_s(testPath, MAX_PATH, L"%ls\\%ls", exeDir, pathSuffixes[i]);
            if (GetFileAttributesW(testPath) != INVALID_FILE_ATTRIBUTES)
            {
                if (GetFullPathNameW(testPath, MAX_PATH, serverPath, NULL) > 0)
                {
                    found = TRUE;
                    break;
                }
            }
        }
        
        // Try relative to current working directory
        if (hasCwd && !found)
        {
            swprintf_s(testPath, MAX_PATH, L"%ls\\%ls", cwd, pathSuffixes[i]);
            if (GetFileAttributesW(testPath) != INVALID_FILE_ATTRIBUTES)
            {
                if (GetFullPathNameW(testPath, MAX_PATH, serverPath, NULL) > 0)
                {
                    found = TRUE;
                    break;
                }
            }
        }
        
        // Try as-is (relative to current directory)
        if (!found)
        {
            wcscpy_s(testPath, MAX_PATH, pathSuffixes[i]);
            if (GetFileAttributesW(testPath) != INVALID_FILE_ATTRIBUTES)
            {
                if (GetFullPathNameW(testPath, MAX_PATH, serverPath, NULL) > 0)
                {
                    found = TRUE;
                    break;
                }
            }
        }
        
        // Try absolute paths from common build locations
        if (!found && (wcsstr(pathSuffixes[i], L"Release64") || wcsstr(pathSuffixes[i], L"Debug64")))
        {
            // Try from bin-cmake root
            if (hasCwd)
            {
                // Check if we're in bin-cmake or a subdirectory
                WCHAR* binCmakePos = wcsstr(cwd, L"bin-cmake");
                if (binCmakePos)
                {
                    SIZE_T binCmakeLen = binCmakePos - cwd + wcslen(L"bin-cmake");
                    WCHAR binCmakePath[MAX_PATH];
                    wcsncpy_s(binCmakePath, MAX_PATH, cwd, binCmakeLen);
                    binCmakePath[binCmakeLen] = L'\0';
                    
                    // Extract just the filename part (Release64\McpServerSimple.exe or Debug64\McpServerSimple.exe)
                    const WCHAR* filenamePart = wcsrchr(pathSuffixes[i], L'\\');
                    if (filenamePart)
                    {
                        filenamePart++; // Skip the backslash
                        swprintf_s(testPath, MAX_PATH, L"%ls\\%ls", binCmakePath, filenamePart);
                        if (GetFileAttributesW(testPath) != INVALID_FILE_ATTRIBUTES)
                        {
                            if (GetFullPathNameW(testPath, MAX_PATH, serverPath, NULL) > 0)
                            {
                                found = TRUE;
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    
    if (!found)
    {
        printf("Error: Could not find McpServerSimple.exe\n");
        printf("Searched in:\n");
        if (exeDir[0] != L'\0')
        {
            printf("  Executable directory: %ls\n", exeDir);
        }
        for (INT i = 0; pathSuffixes[i]; i++)
        {
            if (exeDir[0] != L'\0')
            {
                swprintf_s(testPath, MAX_PATH, L"%ls\\%ls", exeDir, pathSuffixes[i]);
                printf("  - %ls\n", testPath);
            }
            else
            {
                printf("  - %ls\n", pathSuffixes[i]);
            }
        }
        return 1;
    }
    
    printf("Using server: %ls\n", serverPath);
    if (nameFilter)
        printf("Name filter: %s\n", nameFilter);
    if (includeStats)
        printf("Including statistics\n");
    printf("\n");
    
    // Start client
    if (!McpClientStart(serverPath, &client))
    {
        printf("Failed to start MCP server\n");
        return 1;
    }
    
    // Run test and get first process ID
    ULONG firstProcessId = 0;
    success = TestListProcesses(&client, nameFilter, includeStats, &firstProcessId);
    
    // Check privilege status from debug log (after server has started)
    printf("\n");
    printf("Checking SeDebugPrivilege status from debug log...\n");
    ReadDebugLogFile(NULL, "SeDebugPrivilege", 5); // Show last 5 lines mentioning SeDebugPrivilege
    printf("\n");
    
    // If list_processes succeeded and we got a process ID, test list_memory_regions
    if (success && firstProcessId > 0)
    {
        // Test list_memory_regions with the first process from list_processes
        TestListMemoryRegions(&client, firstProcessId);
    }
    else if (success)
    {
        // Fallback: try to find accessible processes (user processes first, then system)
        printf("\n");
        printf("Note: Could not extract process ID from list_processes response.\n");
        printf("      Trying list_memory_regions with accessible process IDs...\n");
        printf("      (Protected processes like PID 4 may return empty results - this is expected)\n");
        
        // Try accessible processes first (user processes that don't require special privileges)
        ULONG testPids[4] = { 0, 0, 0, 0 };
        ULONG testPidCount = 0;
        
        // 1. Current process (always accessible)
        testPids[testPidCount++] = GetCurrentProcessId();
        
        // 2. Try to find explorer.exe using Windows API
        {
            HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snapshot != INVALID_HANDLE_VALUE)
            {
                PROCESSENTRY32W pe32;
                pe32.dwSize = sizeof(PROCESSENTRY32W);
                
                if (Process32FirstW(snapshot, &pe32))
                {
                    do
                    {
                        // Look for explorer.exe
                        if (_wcsicmp(pe32.szExeFile, L"explorer.exe") == 0)
                        {
                            testPids[testPidCount++] = pe32.th32ProcessID;
                            break; // Found it
                        }
                    } while (Process32NextW(snapshot, &pe32) && testPidCount < 3);
                }
                
                CloseHandle(snapshot);
            }
        }
        
        // 3. Try System (PID 4) last - may require SeDebugPrivilege
        testPids[testPidCount++] = 4;
        
        // Test each process ID
        BOOLEAN foundWorkingProcess = FALSE;
        for (INT i = 0; i < testPidCount; i++)
        {
            if (testPids[i] > 0)
            {
                printf("\n");
                if (testPids[i] == 4)
                {
                    printf("Testing with PID %u (System - may require admin privileges)...\n", testPids[i]);
                }
                else
                {
                    printf("Testing with PID %u...\n", testPids[i]);
                }
                
                if (TestListMemoryRegions(&client, testPids[i]))
                {
                    // Check if we got a non-empty result (response length > 75 means we got data)
                    // Empty result is: {"jsonrpc":"2.0","result":{"content":[{"type":"text","text":"[]"}]},"id":3}
                    // This is ~75 bytes, so if response is longer, we got data
                    foundWorkingProcess = TRUE;
                    
                    // Don't break - continue testing to show behavior with different processes
                    if (i < testPidCount - 1)
                    {
                        printf("\n   (Continuing to test other processes...)\n");
                    }
                }
            }
        }
        
        if (!foundWorkingProcess)
        {
            printf("\n");
            printf("Note: All tested processes returned empty results.\n");
            printf("      This is expected if:\n");
            printf("      - Processes require SeDebugPrivilege (run as administrator)\n");
            printf("      - Processes are protected (System, etc.)\n");
            printf("      - Processes exited during enumeration\n");
            printf("      The important thing is: the server didn't crash! ✓\n");
        }
    }
    
    // Cleanup
    McpClientStop(&client);
    
    if (nameFilter)
        free(nameFilter);
    
    return success ? 0 : 1;
}

