/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <ph.h>
#include <windows.h>
#include "mcp_server.h"

INT main(
    _In_ INT argc,
    _In_ PWSTR* argv
    )
{
    NTSTATUS status;

    // Set DLL directory to application directory for dependency resolution
    {
        WCHAR modulePath[MAX_PATH];
        DWORD pathLength = GetModuleFileNameW(NULL, modulePath, MAX_PATH);
        
        if (pathLength > 0 && pathLength < MAX_PATH)
        {
            WCHAR* lastBackslash = wcsrchr(modulePath, L'\\');
            if (lastBackslash)
            {
                *lastBackslash = L'\0';
                SetDllDirectory(modulePath);
            }
        }
    }

    // Initialize phlib
    status = PhInitializePhLib(L"Simple MCP Server");
    if (!NT_SUCCESS(status))
        return 1;

    // Run MCP server
    status = McpServerRun();

    return NT_SUCCESS(status) ? 0 : 1;
}
