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
#include "service_api.h"
#include "service_serializer.h"
#include "../common/common.h"
#include "service.h"

// Tool handler: list_services_by_process
static NTSTATUS McpToolListServicesByProcess(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_SERVICE_LIST serviceList;
    HANDLE processId = NULL;
    BOOLEAN includeConfig = FALSE; // Default false for backward compatibility
    PVOID resultObject = NULL;

    memset(&serviceList, 0, sizeof(serviceList));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional includeConfig parameter (default false).
    includeConfig = McpParseBooleanParam(RequestParams, "includeConfig", FALSE);

    // Step 3: Get service list.
    status = McpListServicesByProcess(processId, includeConfig, &serviceList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 4: Serialize to JSON.
    resultObject = McpSerializeServiceList(&serviceList);

    // Free service list
    McpFreeServiceList(&serviceList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterServiceTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_services_by_process
    registration.Name = "list_services_by_process";
    registration.Description = "Map services hosted inside service hosts (svchost, w3wp, etc.) for a specific process";
    registration.Handler = McpToolListServicesByProcess;
    McpServerRegisterTool(&registration);
}
