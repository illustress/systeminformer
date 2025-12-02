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
#include "mcp_process_api.h"
#include "json_serializer.h"
#include "common.h"
#include "process.h"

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

// Tool handler: monitor_process_events
static NTSTATUS McpToolMonitorProcessEvents(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    PPH_STRING nameFilter = NULL;
    ULONG sessionFilter = 0;
    PPH_STRING* eventTypes = NULL;
    ULONG eventTypeCount = 0;
    // Default to 60 seconds for monitoring duration if not specified
    // This enables polling behavior by default. Set to 0 for immediate snapshot only.
    ULONG durationSeconds = 60;
    MCP_PROCESS_EVENT_LIST eventList;
    PVOID resultObject = NULL;
    PVOID filtersObj;
    PVOID nameFilterObj;
    PVOID sessionFilterObj;
    PVOID eventTypesObj;
    PVOID durationObj;
    ULONG i;

    memset(&eventList, 0, sizeof(eventList));

    // Step 1: Parse parameters
    filtersObj = PhGetJsonObject(RequestParams, "filters");
    if (filtersObj)
    {
        nameFilterObj = PhGetJsonObject(filtersObj, "nameFilter");
        if (nameFilterObj)
        {
            nameFilter = PhGetJsonObjectString(nameFilterObj);
        }

        sessionFilterObj = PhGetJsonObject(filtersObj, "sessionFilter");
        if (sessionFilterObj)
        {
            sessionFilter = (ULONG)PhGetJsonUInt64Object(sessionFilterObj);
        }

        eventTypesObj = PhGetJsonObject(filtersObj, "eventTypes");
        if (eventTypesObj && PhGetJsonObjectType(eventTypesObj) == PH_JSON_OBJECT_TYPE_ARRAY)
        {
            ULONG arrayLength = PhGetJsonArrayLength(eventTypesObj);
            if (arrayLength > 0)
            {
                eventTypes = PhAllocate(arrayLength * sizeof(PPH_STRING));
                if (eventTypes)
                {
                    for (i = 0; i < arrayLength; i++)
                    {
                        PVOID eventTypeObj = PhGetJsonArrayIndexObject(eventTypesObj, i);
                        if (eventTypeObj)
                        {
                            eventTypes[eventTypeCount] = PhGetJsonObjectString(eventTypeObj);
                            if (eventTypes[eventTypeCount])
                                eventTypeCount++;
                        }
                    }
                }
            }
        }
    }

    // Step 2: Parse duration parameter (optional)
    // - If not provided: defaults to 60 seconds (enables polling)
    // - If set to 0: immediate snapshot only (no polling)
    // - If set to 1-3600: polling for specified duration in seconds
    durationObj = PhGetJsonObject(RequestParams, "duration");
    if (durationObj)
    {
        ULONG parsedDuration = (ULONG)PhGetJsonUInt64Object(durationObj);
        if (parsedDuration == 0)
        {
            // Explicit 0 means immediate snapshot only
            durationSeconds = 0;
        }
        else if (parsedDuration > 0 && parsedDuration <= 3600)
        {
            // Valid polling duration (1-3600 seconds)
            durationSeconds = parsedDuration;
        }
        // If parsedDuration > 3600, keep default of 60 (could also return error, but keeping default for compatibility)
    }

    // Step 3: Monitor process events
    status = McpMonitorProcessEvents(nameFilter, sessionFilter, sessionFilterObj != NULL, eventTypes, eventTypeCount, durationSeconds, &eventList);
    
    // Cleanup event types
    if (eventTypes)
    {
        for (i = 0; i < eventTypeCount; i++)
        {
            if (eventTypes[i])
                PhDereferenceObject(eventTypes[i]);
        }
        PhFree(eventTypes);
    }
    if (nameFilter)
        PhDereferenceObject(nameFilter);

    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON
    resultObject = McpSerializeProcessEventList(&eventList);

    // Free event list
    McpFreeProcessEventList(&eventList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterProcessTools(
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

    // Register monitor_process_events
    registration.Name = "monitor_process_events";
    registration.Description = "Subscribe to process start/exit notifications (with filters, polling-based)";
    registration.Handler = McpToolMonitorProcessEvents;
    McpServerRegisterTool(&registration);
}
