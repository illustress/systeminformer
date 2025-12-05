/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_MEMORY_API_H
#define _TOOLS_MEMORY_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Memory API functions
NTSTATUS McpListMemoryRegions(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MEMORY_LIST MemoryList
    );

NTSTATUS McpQueryProcessMemory(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_ ULONGLONG Size,
    _Out_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    );

NTSTATUS McpQueryMemoryUsage(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeTopRegions,
    _In_ ULONG TopRegionCount,
    _In_ ULONGLONG MinRegionSize,
    _Out_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    );

VOID McpFreeMemoryList(
    _Inout_ PMCP_MEMORY_LIST MemoryList
    );

VOID McpFreeMemoryQueryResult(
    _Inout_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    );

VOID McpFreeMemoryUsageInfo(
    _Inout_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    );

#endif
