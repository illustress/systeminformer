/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Authors:
 *
 *     System Informer Contributors
 *
 */

#include <ph.h>
#include <json.h>
#include <windows.h>

#include "mcp_server.h"
#include "tool_handlers.h"

INT main(
    _In_ INT argc,
    _In_ PWSTR* argv
    )
{
    NTSTATUS status;

    // Step 1: Initialize debug logging
    McpInitializeDebugLogging();
    MCP_DEBUG_PRINTF("main: start");
    MCP_DEBUG_PRINTF("main: image base %p", NtCurrentPeb()->ImageBaseAddress);

    // Step 2: Set DLL directory to application directory so DLL dependencies can be found
    // This is needed for DLLs that are loaded at process startup or during phlib initialization
    // Use Windows API directly since PhGetApplicationDirectory() requires phlib to be initialized
    {
        WCHAR modulePath[MAX_PATH];
        WCHAR* lastBackslash;
        DWORD pathLength = GetModuleFileNameW(NULL, modulePath, MAX_PATH);
        
        if (pathLength > 0 && pathLength < MAX_PATH)
        {
            // Find the last backslash to extract the directory
            lastBackslash = wcsrchr(modulePath, L'\\');
            if (lastBackslash)
            {
                // Null-terminate at the backslash to get the directory path
                *lastBackslash = L'\0';
                SetDllDirectory(modulePath);
                MCP_DEBUG_PRINTF("main: set DLL directory to %ws", modulePath);
            }
        }
    }

    // Step 3: Initialize phlib (minimal initialization for JSON support)
    if (!NT_SUCCESS(status = PhInitializePhLib(L"Simple MCP Server")))
    {
        MCP_DEBUG_PRINTF("main: phlib initialization failed (0x%08X)", (ULONG)status);
        return 1;
    }
    MCP_DEBUG_PRINTF("main: phlib initialized");

    // Step 4: Run MCP server on stdio
    MCP_DEBUG_PRINTF("main: entering server loop");
    status = McpServerRun();
    MCP_DEBUG_PRINTF("main: server loop exited (0x%08X)", (ULONG)status);

    // Step 5: Cleanup
    McpShutdownDebugLogging();

    return NT_SUCCESS(status) ? 0 : 1;
}



