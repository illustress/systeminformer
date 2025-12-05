/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_PROCESS_API_H
#define _TOOLS_PROCESS_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Process API functions
NTSTATUS McpListProcesses(
    _Out_ PMCP_PROCESS_LIST ProcessList
    );

NTSTATUS McpGetProcessDetails(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeEnvironment,
    _Out_ PMCP_PROCESS_INFO ProcessInfo
    );

NTSTATUS McpMonitorProcessEvents(
    _In_opt_ PPH_STRING NameFilter,
    _In_opt_ ULONG SessionFilter,
    _In_ BOOLEAN HasSessionFilter,
    _In_opt_ PPH_STRING* EventTypes,
    _In_ ULONG EventTypeCount,
    _In_ ULONG DurationSeconds,
    _Out_ PMCP_PROCESS_EVENT_LIST EventList
    );

VOID McpFreeProcessList(
    _In_ PMCP_PROCESS_LIST ProcessList
    );

VOID McpFreeProcessInfo(
    _In_ PMCP_PROCESS_INFO ProcessInfo
    );

VOID McpFreeProcessEventList(
    _Inout_ PMCP_PROCESS_EVENT_LIST EventList
    );

#endif
