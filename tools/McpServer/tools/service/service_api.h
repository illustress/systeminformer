/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_SERVICE_API_H
#define _TOOLS_SERVICE_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Service API functions
NTSTATUS McpListServicesByProcess(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeConfig,
    _Out_ PMCP_SERVICE_LIST ServiceList
    );

VOID McpFreeServiceList(
    _Inout_ PMCP_SERVICE_LIST ServiceList
    );

#endif
