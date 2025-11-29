/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#ifndef MCPSERVERPLUGIN_H
#define MCPSERVERPLUGIN_H

#define PLUGIN_NAME L"ProcessHacker.McpServerPlugin"

// Plugin globals (declared in main.c)
extern PPH_PLUGIN PluginInstance;
extern PH_CALLBACK_REGISTRATION PluginLoadCallbackRegistration;
extern PH_CALLBACK_REGISTRATION PluginUnloadCallbackRegistration;
extern BOOLEAN McpServerIsRunning;
extern HANDLE McpServerThreadHandle;
extern HANDLE McpPipeHandle;

// IPC server thread function
_Function_class_(USER_THREAD_START_ROUTINE)
NTSTATUS NTAPI McpIpcServerThread(
    _In_ PVOID Parameter
    );

// Handle a client connection
VOID HandlePluginClientConnection(
    _In_ HANDLE PipeHandle
    );

// Read from pipe (newline-delimited JSON)
NTSTATUS ReadFromPipe(
    _In_ HANDLE PipeHandle,
    _Out_ PPH_STRING* Line
    );

// Write to pipe (newline-delimited JSON)
NTSTATUS WriteToPipe(
    _In_ HANDLE PipeHandle,
    _In_ PCSTR JsonString,
    _In_ SIZE_T JsonLength
    );

// Process a JSON-RPC request from the client
VOID ProcessPluginRequest(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    );

#endif
