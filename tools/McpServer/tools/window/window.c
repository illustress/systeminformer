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
#include "window_api.h"
#include "window_serializer.h"
#include "../common/common.h"
#include "window.h"

// Tool handler: get_window_tree
static NTSTATUS McpToolGetWindowTree(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_WINDOW_TREE windowTree;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&windowTree, 0, sizeof(windowTree));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get window tree.
    status = McpGetWindowTree(processId, &windowTree);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeWindowTree(&windowTree);

    // Free window tree
    McpFreeWindowTree(&windowTree);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterWindowTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register get_window_tree
    registration.Name = "get_window_tree";
    registration.Description = "Return top-level windows, styles, titles, and Z-order for GUI processes";
    registration.Handler = McpToolGetWindowTree;
    McpServerRegisterTool(&registration);
}
