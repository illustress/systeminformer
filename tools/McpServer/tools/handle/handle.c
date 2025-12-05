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
#include "handle_api.h"
#include "handle_serializer.h"
#include "../common/common.h"
#include "handle.h"

// Tool handler: list_handles
static NTSTATUS McpToolListHandles(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_HANDLE_LIST handleList;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&handleList, 0, sizeof(handleList));

    // Step 1: Parse required parameter: processId using shared helper.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get handle list from System Informer.
    status = McpListHandles(processId, &handleList);
    if (!NT_SUCCESS(status))
    {
        // Return clear error message for privilege issues.
        if (status == STATUS_PRIVILEGE_NOT_HELD)
        {
            // This will be converted to a JSON-RPC error by the server.
            return status;
        }
        return status;
    }

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeHandleList(&handleList);

    // Free handle list
    McpFreeHandleList(&handleList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: list_open_files
static NTSTATUS McpToolListOpenFiles(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_FILE_HANDLE_LIST fileHandleList;
    HANDLE processId = NULL;
    PPH_STRING filePathFilter = NULL;
    PVOID resultObject = NULL;
    PVOID filePathFilterObj = NULL;
    enum json_type paramsType;

    memset(&fileHandleList, 0, sizeof(fileHandleList));

    // Step 1: Parse optional processId and filePathFilter.
    if (RequestParams)
    {
        paramsType = json_object_get_type(RequestParams);

        if (paramsType == json_type_object)
        {
            status = McpParseOptionalProcessIdParam(RequestParams, &processId);
            if (!NT_SUCCESS(status))
                return status;

            filePathFilterObj = PhGetJsonObject(RequestParams, "filePathFilter");
        }
        else if (paramsType == json_type_array)
        {
            size_t paramCount = json_object_array_length(RequestParams);
            if (paramCount >= 1)
            {
                status = McpParseOptionalProcessIdParam(RequestParams, &processId);
                if (!NT_SUCCESS(status))
                    return status;
            }
            if (paramCount >= 2)
            {
                filePathFilterObj = json_object_array_get_idx(RequestParams, 1);
            }
        }

        if (filePathFilterObj)
        {
            filePathFilter = PhGetJsonObjectString(filePathFilterObj);
            if (filePathFilter && filePathFilter->Length == 0)
            {
                PhDereferenceObject(filePathFilter);
                filePathFilter = NULL;
            }
        }
    }

    // Step 2: Get file handle list.
    status = McpListOpenFiles(processId, filePathFilter, &fileHandleList);
    if (!NT_SUCCESS(status))
    {
        if (filePathFilter)
            PhDereferenceObject(filePathFilter);
        return status;
    }

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeFileHandleList(&fileHandleList);

    // Free file handle list
    McpFreeFileHandleList(&fileHandleList);

    if (filePathFilter)
        PhDereferenceObject(filePathFilter);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterHandleTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_handles
    registration.Name = "list_handles";
    registration.Description = "List all open handles for a specific process (may require SeDebugPrivilege)";
    registration.Handler = McpToolListHandles;
    McpServerRegisterTool(&registration);

    // Register list_open_files
    registration.Name = "list_open_files";
    registration.Description = "Enumerate file handles for a process or system-wide with path, access mask, and share mode";
    registration.Handler = McpToolListOpenFiles;
    McpServerRegisterTool(&registration);
}
