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
#include "security_api.h"
#include "security_serializer.h"
#include "../common/common.h"
#include "security.h"

// Tool handler: dump_token_info
static NTSTATUS McpToolDumpTokenInfo(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId;
    BOOLEAN includeGroups = FALSE;
    BOOLEAN includePrivileges = FALSE;
    BOOLEAN includeAppContainer = FALSE;
    MCP_TOKEN_INFO tokenInfo;
    PVOID resultObject = NULL;
    PVOID flagsObj;

    memset(&tokenInfo, 0, sizeof(tokenInfo));

    // Step 1: Parse parameters
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    flagsObj = PhGetJsonObject(RequestParams, "flags");
    if (flagsObj)
    {
        includeGroups = McpParseBooleanParam(flagsObj, "includeGroups", FALSE);
        includePrivileges = McpParseBooleanParam(flagsObj, "includePrivileges", FALSE);
        includeAppContainer = McpParseBooleanParam(flagsObj, "includeAppContainer", FALSE);
    }

    // Step 2: Dump token info
    status = McpDumpTokenInfo(processId, includeGroups, includePrivileges, includeAppContainer, &tokenInfo);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON
    resultObject = McpSerializeTokenInfo(&tokenInfo);

    // Free token info
    McpFreeTokenInfo(&tokenInfo);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterSecurityTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register dump_token_info
    registration.Name = "dump_token_info";
    registration.Description = "Return process security token data (integrity level, privileges, groups, AppContainer)";
    registration.Handler = McpToolDumpTokenInfo;
    McpServerRegisterTool(&registration);
}
