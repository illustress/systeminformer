/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>
#include <thirdparty.h>

#include "../../mcp_server.h"
#include "performance_api.h"
#include "performance_serializer.h"
#include "../common/common.h"
#include "performance.h"

// Tool handler: list_performance_counters
static NTSTATUS McpToolListPerformanceCounters(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_PERFORMANCE_COUNTERS counters;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&counters, 0, sizeof(counters));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get performance counters.
    status = McpListPerformanceCounters(processId, &counters);
    if (!NT_SUCCESS(status))
    {
        if (status == STATUS_INVALID_PARAMETER)
        {
            // Process provider not running - return clear error
            return status;
        }
        return status;
    }

    // Step 3: Serialize to JSON.
    resultObject = McpSerializePerformanceCounters(&counters);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterPerformanceTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_performance_counters
    registration.Name = "list_performance_counters";
    registration.Description = "Expose per-process performance counters (IOPS, faults/sec, context switches/sec, CPU time deltas)";
    registration.Handler = McpToolListPerformanceCounters;
    McpServerRegisterTool(&registration);
}
