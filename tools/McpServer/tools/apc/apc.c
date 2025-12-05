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
#include "apc_api.h"
#include "apc_serializer.h"
#include "../common/common.h"
#include "apc.h"

// Tool handler: enumerate_apc_queue (Phase 1 - Stub)
static NTSTATUS McpToolEnumerateApcQueue(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_APC_LIST apcList;
    HANDLE processId = NULL;
    HANDLE threadId = NULL;
    PVOID resultObject = NULL;
    PVOID threadIdObj = NULL;
    enum json_type paramsType;

    memset(&apcList, 0, sizeof(apcList));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional threadId.
    if (RequestParams)
    {
        paramsType = json_object_get_type(RequestParams);
        if (paramsType == json_type_object)
        {
            threadIdObj = PhGetJsonObject(RequestParams, "threadId");
        }
        else if (paramsType == json_type_array)
        {
            if (json_object_array_length(RequestParams) >= 2)
                threadIdObj = json_object_array_get_idx(RequestParams, 1);
        }

        if (threadIdObj)
        {
            ULONGLONG threadIdValue = PhGetJsonUInt64Object(threadIdObj);
            if (threadIdValue > ULONG_MAX)
                return STATUS_INVALID_PARAMETER;
            threadId = UlongToHandle((ULONG)threadIdValue);
        }
    }

    // Step 3: Enumerate APC queue (Phase 1 - returns not implemented).
    status = McpEnumerateApcQueue(processId, threadId, &apcList);
    if (!NT_SUCCESS(status))
    {
        if (status == STATUS_NOT_IMPLEMENTED)
        {
            // Return clear error about KPH extension requirement
            return status;
        }
        return status;
    }

    // Step 4: Serialize to JSON (Phase 2 only).
    resultObject = McpSerializeApcList(&apcList);

    // Free APC list
    McpFreeApcList(&apcList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterApcTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register enumerate_apc_queue (Phase 1 - Stub)
    registration.Name = "enumerate_apc_queue";
    registration.Description = "Inspect pending APCs for threads (user + kernel queues) - requires KPH extension (Phase 2)";
    registration.Handler = McpToolEnumerateApcQueue;
    McpServerRegisterTool(&registration);
}
