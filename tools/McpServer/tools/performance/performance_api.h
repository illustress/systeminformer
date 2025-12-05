/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_PERFORMANCE_API_H
#define _TOOLS_PERFORMANCE_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Performance API functions
NTSTATUS McpListPerformanceCounters(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_PERFORMANCE_COUNTERS Counters
    );

#endif
