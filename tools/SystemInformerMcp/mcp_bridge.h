/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#ifndef MCP_BRIDGE_H
#define MCP_BRIDGE_H

#include <ph.h>

extern BOOLEAN McpBridgeDebugLoggingEnabled;
extern HANDLE McpBridgePipeHandle;

// Debug logging
VOID McpBridgeInitializeDebugLogging(
    VOID
    );

VOID McpBridgeShutdownDebugLogging(
    VOID
    );

VOID McpBridgeDebugWriteLine(
    _In_z_ PCSTR Message
    );

#define MCP_BRIDGE_DEBUG_PRINTF(...)                                     \
    do                                                            \
    {                                                             \
        if (McpBridgeDebugLoggingEnabled)                               \
        {                                                         \
            CHAR __debugBuffer[512];                              \
            _snprintf_s(__debugBuffer, sizeof(__debugBuffer), _TRUNCATE, __VA_ARGS__); \
            McpBridgeDebugWriteLine(__debugBuffer);                     \
        }                                                         \
    } while (0)

// Plugin connection
NTSTATUS McpBridgeConnectToPlugin(
    VOID
    );

VOID McpBridgeDisconnectFromPlugin(
    VOID
    );

// Plugin communication
VOID PluginClientResetBuffer(
    VOID
    );

NTSTATUS PluginClientSendRequest(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    );

NTSTATUS PluginClientReadResponse(
    _Out_ PVOID* ResponseObject
    );

// MCP server
NTSTATUS McpBridgeRun(
    VOID
    );

// Process MCP request
VOID McpBridgeProcessRequest(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    );

// Read line from stdin (raw JSON mode)
NTSTATUS McpReadLine(
    _Out_ PPH_STRING* Line
    );

// Read MCP request from stdin (supports MCP stdio framing and raw JSON)
NTSTATUS McpReadRequest(
    _Out_ PPH_STRING* RequestJson
    );

// Write response to stdout (supports MCP stdio framing and raw JSON)
NTSTATUS McpWriteResponse(
    _In_ PVOID JsonObject
    );

#endif
