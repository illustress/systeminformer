/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_WINDOW_API_H
#define _TOOLS_WINDOW_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Window API functions
NTSTATUS McpGetWindowTree(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_WINDOW_TREE WindowTree
    );

VOID McpFreeWindowTree(
    _Inout_ PMCP_WINDOW_TREE WindowTree
    );

#endif
