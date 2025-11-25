/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Minimal MCP server header.
 */

#ifndef _MCP_SERVER_H
#define _MCP_SERVER_H

#include <ph.h>

// Tool handler function type - returns result as string
typedef PPH_STRING (*PMCP_TOOL_HANDLER)(
    _In_opt_ PVOID Arguments
    );

// Tool registration structure
typedef struct _MCP_TOOL_REGISTRATION
{
    PCSTR Name;
    PCSTR Description;
    PMCP_TOOL_HANDLER Handler;
} MCP_TOOL_REGISTRATION, *PMCP_TOOL_REGISTRATION;

// Register a tool with the server
VOID McpServerRegisterTool(
    _In_ PMCP_TOOL_REGISTRATION Registration
    );

// Run the MCP server (blocks until stdin closes)
NTSTATUS McpServerRun(
    VOID
    );

#endif
