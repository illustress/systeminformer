/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <ph.h>
#include <json.h>
#include <thirdparty.h>
#include "mcp_bridge.h"

INT main(
    _In_ INT argc,
    _In_ PWSTR* argv
    )
{
    NTSTATUS status;

    // Step 1: Initialize debug logging
    McpBridgeInitializeDebugLogging();
    MCP_BRIDGE_DEBUG_PRINTF("main: start");

    // Step 2: Initialize phlib (required for string functions, JSON, etc.)
    status = PhInitializePhLib(L"SystemInformerMcp");
    if (!NT_SUCCESS(status))
    {
        MCP_BRIDGE_DEBUG_PRINTF("main: PhInitializePhLib failed (0x%08X)", (ULONG)status);
        McpBridgeShutdownDebugLogging();
        return 1;
    }
    MCP_BRIDGE_DEBUG_PRINTF("main: phlib initialized");

    // Step 3: Connect to plugin via named pipe
    status = McpBridgeConnectToPlugin();
    if (!NT_SUCCESS(status))
    {
        MCP_BRIDGE_DEBUG_PRINTF("main: failed to connect to plugin, exiting");
        McpBridgeShutdownDebugLogging();
        return 1;
    }
    MCP_BRIDGE_DEBUG_PRINTF("main: connected to plugin");

    // Step 4: Run MCP server loop
    MCP_BRIDGE_DEBUG_PRINTF("main: entering server loop");
    status = McpBridgeRun();
    MCP_BRIDGE_DEBUG_PRINTF("main: server loop exited (0x%08X)", (ULONG)status);

    // Step 5: Cleanup
    McpBridgeDisconnectFromPlugin();
    McpBridgeShutdownDebugLogging();

    return NT_SUCCESS(status) ? 0 : 1;
}
