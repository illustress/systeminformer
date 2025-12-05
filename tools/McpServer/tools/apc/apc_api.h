/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_APC_API_H
#define _TOOLS_APC_API_H

#include <ph.h>
#include "mcp_process_api.h"

// APC API functions
NTSTATUS McpEnumerateApcQueue(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_APC_LIST ApcList
    );

VOID McpFreeApcList(
    _Inout_ PMCP_APC_LIST ApcList
    );

#endif
