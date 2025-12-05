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
#include "network_api.h"
#include "network_serializer.h"
#include "../common/common.h"
#include "network.h"

// Tool handler: list_network_connections
static NTSTATUS McpToolListNetworkConnections(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_NETWORK_CONNECTION_LIST connectionList;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&connectionList, 0, sizeof(connectionList));

    // Step 1: Parse optional processId.
    status = McpParseOptionalProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get network connection list.
    status = McpListNetworkConnections(processId, &connectionList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeNetworkConnectionList(&connectionList);

    // Free connection list
    McpFreeNetworkConnectionList(&connectionList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterNetworkTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_network_connections
    registration.Name = "list_network_connections";
    registration.Description = "Surface active TCP/UDP endpoints owned by a process or all processes";
    registration.Handler = McpToolListNetworkConnections;
    McpServerRegisterTool(&registration);
}
