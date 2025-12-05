/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>
#include "mcp_server.h"
#include "tool_handlers.h"

// No process provider initialization needed - we use PhEnumProcesses() directly
// which doesn't require the process provider infrastructure

INT main(
    _In_ INT argc,
    _In_ PWSTR* argv
    )
{
    NTSTATUS status;

    // Step 0: Initialize debug logging first
    McpInitializeDebugLogging();
    MCP_DEBUG_PRINTF("main: start");
    MCP_DEBUG_PRINTF("main: image base %p", NtCurrentPeb()->ImageBaseAddress);

    // Set DLL directory to application directory so SystemInformer.exe can be found
    // This is needed for delay-loading SystemInformer.exe
    MCP_DEBUG_PRINTF("main: getting application directory via GetModuleFileNameW()");
    {
        WCHAR modulePath[MAX_PATH];
        DWORD pathLength = GetModuleFileNameW(NULL, modulePath, MAX_PATH);
        
        if (pathLength > 0 && pathLength < MAX_PATH)
        {
            WCHAR* lastBackslash = wcsrchr(modulePath, L'\\');
            if (lastBackslash)
            {
                *lastBackslash = L'\0';
                MCP_DEBUG_PRINTF("main: setting DLL directory to %ws", modulePath);
                SetDllDirectory(modulePath);
                MCP_DEBUG_PRINTF("main: DLL directory set");
            }
            else
            {
                MCP_DEBUG_PRINTF("main: no backslash found in module path, skipping DLL directory setup");
            }
        }
        else
        {
            MCP_DEBUG_PRINTF("main: GetModuleFileNameW() failed or path too long, skipping DLL directory setup");
        }
    }

    // Step 1: Initialize phlib
    MCP_DEBUG_PRINTF("main: calling PhInitializePhLib()");
    status = PhInitializePhLib(L"System Informer MCP Server Simple");
    MCP_DEBUG_PRINTF("main: PhInitializePhLib() returned status 0x%08X", (ULONG)status);
    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("main: PhInitializePhLib() failed, exiting");
        McpShutdownDebugLogging();
        return 1;
    }
    MCP_DEBUG_PRINTF("main: phlib initialized");

    // Step 1.5: Enable SeDebugPrivilege using System Informer SDK (required for querying protected processes)
    // Follow System Informer's standard privilege elevation pattern
    {
        HANDLE tokenHandle = NULL;
        BOOLEAN hasSeDebugPrivilege = FALSE;
        NTSTATUS privStatus;
        
        // Step 1: Try to enable SeDebugPrivilege using phlib helper
        privStatus = PhAdjustPrivilege(NULL, SE_DEBUG_PRIVILEGE, TRUE);
        
        if (NT_SUCCESS(privStatus))
        {
            MCP_DEBUG_PRINTF("main: PhAdjustPrivilege(SE_DEBUG_PRIVILEGE) returned success");
        }
        else
        {
            MCP_DEBUG_PRINTF("main: PhAdjustPrivilege(SE_DEBUG_PRIVILEGE) returned status=0x%08X", (ULONG)privStatus);
        }
        
        // Step 2: Verify the privilege is actually enabled
        privStatus = PhOpenProcessToken(
            NtCurrentProcess(),
            TOKEN_QUERY,
            &tokenHandle
            );
        
        if (NT_SUCCESS(privStatus))
        {
            hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
            NtClose(tokenHandle);
            
            if (hasSeDebugPrivilege)
            {
                MCP_DEBUG_PRINTF("main: SeDebugPrivilege verified as enabled - protected processes should be accessible");
            }
            else
            {
                MCP_DEBUG_PRINTF("main: SeDebugPrivilege not enabled - protected processes may not be accessible");
                MCP_DEBUG_PRINTF("main: Note: Run as administrator for full functionality");
            }
        }
        else
        {
            MCP_DEBUG_PRINTF("main: Failed to open process token to verify privilege (status=0x%08X)", (ULONG)privStatus);
        }
    }

    // Step 2: Run MCP server on stdio
    // Note: We use PhEnumProcesses() directly in tool handlers, so no provider initialization needed
    MCP_DEBUG_PRINTF("main: entering server loop");
    status = McpServerRun();
    MCP_DEBUG_PRINTF("main: McpServerRun() returned status 0x%08X", (ULONG)status);
    MCP_DEBUG_PRINTF("main: server loop exited (0x%08X)", (ULONG)status);

CleanupExit:
    MCP_DEBUG_PRINTF("main: entering cleanup");
    McpShutdownDebugLogging();
    MCP_DEBUG_PRINTF("main: cleanup complete, exiting");

    return NT_SUCCESS(status) ? 0 : 1;
}
