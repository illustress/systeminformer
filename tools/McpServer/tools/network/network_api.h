/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_NETWORK_API_H
#define _TOOLS_NETWORK_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Network API functions
NTSTATUS McpListNetworkConnections(
    _In_opt_ HANDLE ProcessId,
    _Out_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    );

VOID McpFreeNetworkConnectionList(
    _Inout_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    );

#endif
