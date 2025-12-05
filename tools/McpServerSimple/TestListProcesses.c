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
    _In_ BOOLEAN IncludeStats
    )
{
    CHAR request[1024];
    PSTR response = NULL;
    ULONG responseLength = 0;
    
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
    
    // Read any remaining stderr output (reuse variables declared above)
    stderrBytesRead = 0;
    stderrAvailable = 0;
    
    if (PeekNamedPipe(Client->hStdErr, NULL, 0, NULL, &stderrAvailable, NULL) && stderrAvailable > 0)
    {
        if (ReadFile(Client->hStdErr, stderrBuffer, sizeof(stderrBuffer) - 1, &stderrBytesRead, NULL) && stderrBytesRead > 0)
        {
            stderrBuffer[stderrBytesRead] = '\0';
            printf("\n   Final server output:\n");
            printf("   %s\n", stderrBuffer);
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
    
    // Run test
    success = TestListProcesses(&client, nameFilter, includeStats);
    
    // Cleanup
    McpClientStop(&client);
    
    if (nameFilter)
        free(nameFilter);
    
    return success ? 0 : 1;
}

