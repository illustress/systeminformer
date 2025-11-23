/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _JSON_SERIALIZER_H
#define _JSON_SERIALIZER_H

#include <ph.h>
#include <json.h>
#include "mcp_process_api.h"

PVOID McpSerializeProcessInfo(
    _In_ PMCP_PROCESS_INFO ProcessInfo,
    _In_ BOOLEAN IncludeStats
    );

PVOID McpSerializeProcessList(
    _In_ PMCP_PROCESS_LIST ProcessList,
    _In_ BOOLEAN IncludeStats
    );

PVOID McpSerializeThreadList(
    _In_ PMCP_THREAD_LIST ThreadList
    );

PVOID McpSerializeModuleList(
    _In_ PMCP_MODULE_LIST ModuleList
    );

PVOID McpSerializeMemoryList(
    _In_ PMCP_MEMORY_LIST MemoryList
    );

PVOID McpSerializeHandleList(
    _In_ PMCP_HANDLE_LIST HandleList
    );

#endif

