/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <phdk.h>
#include "mcpserverplugin.h"

PPH_PLUGIN PluginInstance;
PH_CALLBACK_REGISTRATION PluginLoadCallbackRegistration;
PH_CALLBACK_REGISTRATION PluginUnloadCallbackRegistration;

// Named pipe server state
BOOLEAN McpServerIsRunning = FALSE;
HANDLE McpServerThreadHandle = NULL;
HANDLE McpPipeHandle = INVALID_HANDLE_VALUE;

_Function_class_(PH_CALLBACK_FUNCTION)
VOID NTAPI LoadCallback(
    _In_ PVOID Parameter,
    _In_ PVOID Context
    );

_Function_class_(PH_CALLBACK_FUNCTION)
VOID NTAPI UnloadCallback(
    _In_ PVOID Parameter,
    _In_ PVOID Context
    );

LOGICAL DllMain(
    _In_ HINSTANCE Instance,
    _In_ ULONG Reason,
    _Reserved_ PVOID Reserved
    )
{
    switch (Reason)
    {
    case DLL_PROCESS_ATTACH:
        {
            PPH_PLUGIN_INFORMATION info;

            PluginInstance = PhRegisterPlugin(PLUGIN_NAME, Instance, &info);

            if (!PluginInstance)
                return FALSE;

            info->DisplayName = L"MCP Server Plugin";
            info->Author = L"System Informer";
            info->Description = L"Provides MCP server functionality via named pipes for SystemInformerMcp.exe";
            info->Url = NULL;
            info->HasOptions = FALSE;

            PhRegisterCallback(
                PhGetPluginCallback(PluginInstance, PluginCallbackLoad),
                LoadCallback,
                NULL,
                &PluginLoadCallbackRegistration
                );

            PhRegisterCallback(
                PhGetPluginCallback(PluginInstance, PluginCallbackUnload),
                UnloadCallback,
                NULL,
                &PluginUnloadCallbackRegistration
                );
        }
        break;
    }

    return TRUE;
}

_Function_class_(PH_CALLBACK_FUNCTION)
VOID NTAPI LoadCallback(
    _In_ PVOID Parameter,
    _In_ PVOID Context
    )
{
    NTSTATUS status;

    // Step 1: Set running flag
    McpServerIsRunning = TRUE;

    // Step 2: Start the IPC server thread
    // Use PhCreateThreadEx to get the thread handle for cleanup
    status = PhCreateThreadEx(&McpServerThreadHandle, McpIpcServerThread, NULL);
    if (!NT_SUCCESS(status))
    {
        McpServerIsRunning = FALSE;
        McpServerThreadHandle = NULL;
    }

    // Step 3: Note: Network provider enabling removed - we use PhGetNetworkConnections
    // directly in plugin_handlers.c which doesn't require the provider to be running.
    // This allows network connection enumeration to work even when the network monitor isn't active.
}

_Function_class_(PH_CALLBACK_FUNCTION)
VOID NTAPI UnloadCallback(
    _In_ PVOID Parameter,
    _In_ PVOID Context
    )
{
    // Step 1: Signal server thread to exit
    McpServerIsRunning = FALSE;

    // Step 2: Wait for thread to terminate (thread will clean up pipe handle)
    if (McpServerThreadHandle)
    {
        IO_STATUS_BLOCK cancelStatus = { 0 };

        // Cancel any pending synchronous I/O (ConnectNamedPipe/ReadFile) so the thread can exit
        NtCancelSynchronousIoFile(McpServerThreadHandle, NULL, &cancelStatus);

        WaitForSingleObject(McpServerThreadHandle, INFINITE);
        CloseHandle(McpServerThreadHandle);
        McpServerThreadHandle = NULL;
    }

    // Step 3: Final safety check - close pipe handle if still open
    // (shouldn't happen if thread cleaned up properly, but be safe)
    if (McpPipeHandle != INVALID_HANDLE_VALUE)
    {
        DisconnectNamedPipe(McpPipeHandle);
        CloseHandle(McpPipeHandle);
        McpPipeHandle = INVALID_HANDLE_VALUE;
    }
}
