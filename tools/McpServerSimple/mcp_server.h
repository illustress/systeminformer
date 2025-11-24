/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _MCP_SERVER_H
#define _MCP_SERVER_H

#include <ph.h>
#include <stdio.h>

extern BOOLEAN McpDebugLoggingEnabled;

VOID McpInitializeDebugLogging(
    VOID
    );

VOID McpShutdownDebugLogging(
    VOID
    );

VOID McpDebugWriteLine(
    _In_z_ PCSTR Message
    );

#define MCP_DEBUG_PRINTF(...)                                     \
    do                                                            \
    {                                                             \
        if (McpDebugLoggingEnabled)                               \
        {                                                         \
            CHAR __debugBuffer[512];                              \
            _snprintf_s(__debugBuffer, sizeof(__debugBuffer), _TRUNCATE, __VA_ARGS__); \
            McpDebugWriteLine(__debugBuffer);                     \
        }                                                         \
    } while (0)

// Thread-safety note: The MCP server is designed for single-threaded operation
// over stdio (standard input/output). The global read buffer (McpReadBuffer)
// and tool registration table are not thread-safe. The server should be run
// in a single-threaded context, which is the standard model for MCP stdio servers.

NTSTATUS McpServerRun(
    VOID
    );

// Rolling buffer for preserving leftover bytes between requests
typedef struct _MCP_READ_BUFFER
{
    PUCHAR Buffer;
    ULONG Size;
    ULONG Capacity;
} MCP_READ_BUFFER, *PMCP_READ_BUFFER;

typedef NTSTATUS (NTAPI* PMCP_TOOL_HANDLER)(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    );

typedef struct _MCP_TOOL_REGISTRATION
{
    PCSTR Name;
    PCSTR Description;
    PMCP_TOOL_HANDLER Handler;
} MCP_TOOL_REGISTRATION, *PMCP_TOOL_REGISTRATION;

VOID McpServerRegisterTool(
    _In_ PMCP_TOOL_REGISTRATION Registration
    );

#endif




