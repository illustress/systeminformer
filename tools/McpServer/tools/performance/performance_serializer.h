/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_PERFORMANCE_SERIALIZER_H
#define _TOOLS_PERFORMANCE_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Performance serializer functions
PVOID McpSerializePerformanceCounters(
    _In_ PMCP_PERFORMANCE_COUNTERS Counters
    );

#endif
