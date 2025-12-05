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

PVOID McpSerializeFileHandleList(
    _In_ PMCP_FILE_HANDLE_LIST FileHandleList
    );

PVOID McpSerializeNetworkConnectionList(
    _In_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    );

PVOID McpSerializeJobInfo(
    _In_ PMCP_JOB_INFO JobInfo
    );

PVOID McpSerializeJobMemberList(
    _In_ PMCP_JOB_MEMBER_LIST MemberList
    );

PVOID McpSerializeMemoryQueryResult(
    _In_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    );

PVOID McpSerializeServiceList(
    _In_ PMCP_SERVICE_LIST ServiceList
    );

PVOID McpSerializeWindowTree(
    _In_ PMCP_WINDOW_TREE WindowTree
    );

PVOID McpSerializeModuleSearchResult(
    _In_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

PVOID McpSerializeModuleExportList(
    _In_ PMCP_MODULE_EXPORT_LIST ExportList
    );

PVOID McpSerializeModuleImportList(
    _In_ PMCP_MODULE_IMPORT_LIST ImportList
    );

PVOID McpSerializeStackTraceList(
    _In_ PMCP_STACK_TRACE_LIST StackTraceList
    );

PVOID McpSerializeProcessEventList(
    _In_ PMCP_PROCESS_EVENT_LIST EventList
    );

PVOID McpSerializeTokenInfo(
    _In_ PMCP_TOKEN_INFO TokenInfo
    );

PVOID McpSerializePerformanceCounters(
    _In_ PMCP_PERFORMANCE_COUNTERS Counters
    );

PVOID McpSerializeThreadWaitList(
    _In_ PMCP_THREAD_WAIT_LIST WaitList
    );

PVOID McpSerializeMemoryUsageInfo(
    _In_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    );

PVOID McpSerializeApcList(
    _In_ PMCP_APC_LIST ApcList
    );

// Include category serializer headers
#include "tools/process/process_serializer.h"
#include "tools/thread/thread_serializer.h"
#include "tools/module/module_serializer.h"
#include "tools/memory/memory_serializer.h"
#include "tools/handle/handle_serializer.h"
#include "tools/network/network_serializer.h"
#include "tools/job/job_serializer.h"
#include "tools/service/service_serializer.h"
#include "tools/window/window_serializer.h"
#include "tools/security/security_serializer.h"
#include "tools/performance/performance_serializer.h"
#include "tools/apc/apc_serializer.h"

#endif

