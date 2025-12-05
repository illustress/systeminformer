/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_MEMORY_SERIALIZER_H
#define _TOOLS_MEMORY_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Memory serializer functions
PVOID McpSerializeMemoryList(
    _In_ PMCP_MEMORY_LIST MemoryList
    );

PVOID McpSerializeMemoryQueryResult(
    _In_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    );

PVOID McpSerializeMemoryUsageInfo(
    _In_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    );

#endif
