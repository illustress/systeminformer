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

// Shared helper to parse and validate processId parameter
static NTSTATUS McpParseProcessIdParam(
    _In_ PVOID RequestParams,
    _Out_ PHANDLE ProcessId
    )
{
    PVOID processIdObj = NULL;
    enum json_type paramsType;

    if (!RequestParams)
        return STATUS_INVALID_PARAMETER;

    paramsType = json_object_get_type(RequestParams);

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

        // Validate that processId fits in ULONG (process IDs are 32-bit on Windows).
        if (processIdValue > ULONG_MAX)
            return STATUS_INVALID_PARAMETER;

        *ProcessId = UlongToHandle((ULONG)processIdValue);
    }

    return STATUS_SUCCESS;
}

// Shared helper to parse optional boolean parameter
static BOOLEAN McpParseBooleanParam(
    _In_opt_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _In_ BOOLEAN DefaultValue
    )
{
    if (!RequestParams)
        return DefaultValue;

    {
        enum json_type paramsType = json_object_get_type(RequestParams);

        if (paramsType == json_type_object)
        {
            return PhGetJsonObjectBool(RequestParams, ParamName);
        }
        else if (paramsType == json_type_array)
        {
            // For positional params, we'd need to know the index - not used for booleans typically
            return DefaultValue;
        }
    }

    return DefaultValue;
}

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
    BOOLEAN includeEnvironment = FALSE;
    PVOID resultObject = NULL;

    memset(&processInfo, 0, sizeof(processInfo));

    // Step 1: Parse required parameter: processId using shared helper.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional includeEnvironment parameter.
    includeEnvironment = McpParseBooleanParam(RequestParams, "includeEnvironment", FALSE);

    // Step 3: Get process details from System Informer.
    status = McpGetProcessDetails(processId, includeEnvironment, &processInfo);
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

// Tool handler: list_threads
static NTSTATUS McpToolListThreads(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_THREAD_LIST threadList;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&threadList, 0, sizeof(threadList));

    // Step 1: Parse required parameter: processId using shared helper.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get thread list from System Informer.
    status = McpListThreads(processId, &threadList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeThreadList(&threadList);

    // Free thread list
    McpFreeThreadList(&threadList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: list_modules
static NTSTATUS McpToolListModules(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_MODULE_LIST moduleList;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&moduleList, 0, sizeof(moduleList));

    // Step 1: Parse required parameter: processId using shared helper.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get module list from System Informer.
    status = McpListModules(processId, &moduleList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeModuleList(&moduleList);

    // Free module list
    McpFreeModuleList(&moduleList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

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

VOID McpRegisterAllTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_processes
    registration.Name = "list_processes";
    registration.Description = "Enumerate running processes with IDs, names, and optional CPU/memory stats";
    registration.Handler = McpToolListProcesses;
    McpServerRegisterTool(&registration);

    // Register get_process_details
    registration.Name = "get_process_details";
    registration.Description = "Retrieve full details for a specific PID (paths, memory, handles, user, etc.)";
    registration.Handler = McpToolGetProcessDetails;
    McpServerRegisterTool(&registration);

    // Register list_threads
    registration.Name = "list_threads";
    registration.Description = "List all threads for a specific process";
    registration.Handler = McpToolListThreads;
    McpServerRegisterTool(&registration);

    // Register list_modules
    registration.Name = "list_modules";
    registration.Description = "List all loaded modules/DLLs for a specific process";
    registration.Handler = McpToolListModules;
    McpServerRegisterTool(&registration);

    // Register list_memory_regions
    registration.Name = "list_memory_regions";
    registration.Description = "List all memory regions for a specific process";
    registration.Handler = McpToolListMemoryRegions;
    McpServerRegisterTool(&registration);

    // Register list_handles
    registration.Name = "list_handles";
    registration.Description = "List all open handles for a specific process (may require SeDebugPrivilege)";
    registration.Handler = McpToolListHandles;
    McpServerRegisterTool(&registration);
}
