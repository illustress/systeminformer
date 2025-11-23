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

#include "mcp_server.h"
#include "tool_handlers.h"
#include "mcp_process_api.h"
#include "json_serializer.h"

// Tool handler: list_processes
static NTSTATUS McpToolListProcesses(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_PROCESS_LIST processList;
    PVOID resultObject = NULL;
    PPH_STRING nameFilterString = NULL;
    BOOLEAN includeStats = FALSE;
    ULONG i;
    ULONG filteredCount = 0;

    memset(&processList, 0, sizeof(processList));

    // Step 1: Parse optional parameters (support both named and positional params).
    if (RequestParams)
    {
        PVOID nameFilterObj = NULL;
        enum json_type paramsType = json_object_get_type(RequestParams);

        if (paramsType == json_type_object)
        {
            nameFilterObj = PhGetJsonObject(RequestParams, "nameFilter");
            includeStats = PhGetJsonObjectBool(RequestParams, "includeStats");
        }
        else if (paramsType == json_type_array)
        {
            size_t paramCount = json_object_array_length(RequestParams);

            if (paramCount >= 1)
                nameFilterObj = json_object_array_get_idx(RequestParams, 0);
            if (paramCount >= 2)
            {
                PVOID includeStatsObj = json_object_array_get_idx(RequestParams, 1);
                includeStats = json_object_get_boolean(includeStatsObj) ? TRUE : FALSE;
            }
        }

        if (nameFilterObj)
        {
            nameFilterString = PhGetJsonObjectString(nameFilterObj);
            if (nameFilterString && nameFilterString->Length == 0)
            {
                PhDereferenceObject(nameFilterString);
                nameFilterString = NULL;
            }
        }
    }

    // Step 2: Get process list from System Informer.
    status = McpListProcesses(&processList);
    if (!NT_SUCCESS(status))
    {
        if (nameFilterString)
            PhDereferenceObject(nameFilterString);
        return status;
    }

    // Step 3: Apply name filter if specified.
    if (nameFilterString)
    {
        for (i = 0; i < processList.Count; i++)
        {
            PMCP_PROCESS_INFO info = &processList.Processes[i];
            BOOLEAN matches = FALSE;

            if (info->ProcessName)
            {
                if (PhFindStringInStringRef(&info->ProcessName->sr, &nameFilterString->sr, TRUE) != SIZE_MAX)
                    matches = TRUE;
            }

            if (matches)
            {
                // Keep this process - move to filtered position if needed.
                if (filteredCount != i)
                {
                    processList.Processes[filteredCount] = processList.Processes[i];
                    memset(&processList.Processes[i], 0, sizeof(MCP_PROCESS_INFO));
                }
                filteredCount++;
            }
            else
            {
                // Free this process info.
                McpFreeProcessInfo(&processList.Processes[i]);
            }
        }
        processList.Count = filteredCount;
    }

    // Step 4: Serialize to JSON with includeStats flag.
    resultObject = McpSerializeProcessList(&processList, includeStats);

    // Free process list
    McpFreeProcessList(&processList);

    if (nameFilterString)
        PhDereferenceObject(nameFilterString);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: get_process_details
static NTSTATUS McpToolGetProcessDetails(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_PROCESS_INFO processInfo;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&processInfo, 0, sizeof(processInfo));

    // Step 1: Parse required parameter: processId (support named and positional).
    if (!RequestParams)
        return STATUS_INVALID_PARAMETER;

    {
        PVOID processIdObj = NULL;
        enum json_type paramsType = json_object_get_type(RequestParams);

        if (paramsType == json_type_object)
        {
            processIdObj = PhGetJsonObject(RequestParams, "processId");
        }
        else if (paramsType == json_type_array)
        {
            if (json_object_array_length(RequestParams) >= 1)
                processIdObj = json_object_array_get_idx(RequestParams, 0);
        }

        if (!processIdObj)
            return STATUS_INVALID_PARAMETER;

        {
            ULONGLONG processIdValue = PhGetJsonUInt64Object(processIdObj);
            
            // Step 2: Validate that processId fits in ULONG (process IDs are 32-bit on Windows).
            if (processIdValue > ULONG_MAX)
                return STATUS_INVALID_PARAMETER;
            
            processId = UlongToHandle((ULONG)processIdValue);
        }
    }

    // Step 3: Get process details from System Informer.
    status = McpGetProcessDetails(processId, &processInfo);
    if (!NT_SUCCESS(status))
        return status;

    // Step 4: Serialize to JSON (always include stats for get_process_details).
    resultObject = McpSerializeProcessInfo(&processInfo, TRUE);

    // Free process info
    McpFreeProcessInfo(&processInfo);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterAllTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_processes
    registration.Name = "list_processes";
    registration.Description = "List all running processes with basic information";
    registration.Handler = McpToolListProcesses;
    McpServerRegisterTool(&registration);

    // Register get_process_details
    registration.Name = "get_process_details";
    registration.Description = "Get detailed information about a specific process by PID";
    registration.Handler = McpToolGetProcessDetails;
    McpServerRegisterTool(&registration);
}

