/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_PROCESS_SERIALIZER_H
#define _TOOLS_PROCESS_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Process serializer functions
PVOID McpSerializeProcessInfo(
    _In_ PMCP_PROCESS_INFO ProcessInfo,
    _In_ BOOLEAN IncludeStats
    );

PVOID McpSerializeProcessList(
    _In_ PMCP_PROCESS_LIST ProcessList,
    _In_ BOOLEAN IncludeStats
    );

PVOID McpSerializeProcessEventList(
    _In_ PMCP_PROCESS_EVENT_LIST EventList
    );

#endif
