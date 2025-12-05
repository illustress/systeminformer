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
#include "memory_api.h"
#include "memory_serializer.h"
#include "../common/common.h"
#include "memory.h"

// Tool handler: list_memory_regions
static NTSTATUS McpToolListMemoryRegions(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_MEMORY_LIST memoryList;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&memoryList, 0, sizeof(memoryList));

    // Step 1: Parse required parameter: processId using shared helper.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get memory region list from System Informer.
    status = McpListMemoryRegions(processId, &memoryList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeMemoryList(&memoryList);

    // Free memory list
    McpFreeMemoryList(&memoryList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: query_process_memory
static NTSTATUS McpToolQueryProcessMemory(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId = NULL;
    PVOID baseAddress = NULL;
    ULONGLONG size = 0;
    MCP_MEMORY_QUERY_RESULT memoryResult;
    PVOID resultObject = NULL;

    memset(&memoryResult, 0, sizeof(memoryResult));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse required baseAddress.
    status = McpParseHexAddressParam(RequestParams, "baseAddress", &baseAddress);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Parse optional size (default to 256 bytes, max 64KB).
    status = McpParseSizeParam(RequestParams, "size", 64 * 1024, &size);
    if (!NT_SUCCESS(status))
        return status;

    if (size == 0)
        size = 256; // Default size

    // Step 4: Query process memory.
    status = McpQueryProcessMemory(processId, baseAddress, size, &memoryResult);
    if (!NT_SUCCESS(status))
        return status;

    // Step 5: Serialize to JSON.
    resultObject = McpSerializeMemoryQueryResult(&memoryResult);

    // Free memory result
    McpFreeMemoryQueryResult(&memoryResult);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: query_memory_usage
static NTSTATUS McpToolQueryMemoryUsage(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_MEMORY_USAGE_INFO memoryUsage;
    HANDLE processId = NULL;
    BOOLEAN includeTopRegions = FALSE;
    ULONG topRegionCount = 10;
    ULONGLONG minRegionSize = 65536; // 64KB default
    PVOID resultObject = NULL;
    PVOID topRegionCountObj = NULL;
    PVOID minRegionSizeObj = NULL;
    enum json_type paramsType;

    memset(&memoryUsage, 0, sizeof(memoryUsage));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional parameters.
    includeTopRegions = McpParseBooleanParam(RequestParams, "includeTopRegions", FALSE);

    if (RequestParams)
    {
        paramsType = json_object_get_type(RequestParams);
        if (paramsType == json_type_object)
        {
            topRegionCountObj = PhGetJsonObject(RequestParams, "topRegionCount");
            minRegionSizeObj = PhGetJsonObject(RequestParams, "minRegionSize");
        }
        else if (paramsType == json_type_array)
        {
            size_t paramCount = json_object_array_length(RequestParams);
            if (paramCount >= 2)
                topRegionCountObj = json_object_array_get_idx(RequestParams, 1);
            if (paramCount >= 3)
                minRegionSizeObj = json_object_array_get_idx(RequestParams, 2);
        }

        if (topRegionCountObj)
        {
            ULONGLONG countValue = PhGetJsonUInt64Object(topRegionCountObj);
            topRegionCount = (ULONG)min(countValue, 50ULL); // Enforce max 50
            if (topRegionCount == 0)
                topRegionCount = 10; // Default if 0
        }

        if (minRegionSizeObj)
        {
            ULONGLONG sizeValue = PhGetJsonUInt64Object(minRegionSizeObj);
            minRegionSize = max(sizeValue, 65536ULL); // Enforce min 64KB
        }
    }

    // Step 3: Get memory usage.
    status = McpQueryMemoryUsage(processId, includeTopRegions, topRegionCount, minRegionSize, &memoryUsage);
    if (!NT_SUCCESS(status))
        return status;

    // Step 4: Serialize to JSON.
    resultObject = McpSerializeMemoryUsageInfo(&memoryUsage);

    // Free memory usage info
    McpFreeMemoryUsageInfo(&memoryUsage);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterMemoryTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_memory_regions
    registration.Name = "list_memory_regions";
    registration.Description = "List all memory regions for a specific process";
    registration.Handler = McpToolListMemoryRegions;
    McpServerRegisterTool(&registration);

    // Register query_process_memory
    registration.Name = "query_process_memory";
    registration.Description = "Read a targeted virtual address range (hex dump + ASCII) from a process (max 64KB)";
    registration.Handler = McpToolQueryProcessMemory;
    McpServerRegisterTool(&registration);

    // Register query_memory_usage
    registration.Name = "query_memory_usage";
    registration.Description = "Provide working set breakdown (private vs shareable, top allocations with explicit limits)";
    registration.Handler = McpToolQueryMemoryUsage;
    McpServerRegisterTool(&registration);
}
