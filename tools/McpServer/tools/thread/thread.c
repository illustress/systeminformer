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
#include "thread_api.h"
#include "thread_serializer.h"
#include "../common/common.h"
#include "thread.h"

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

// Tool handler: capture_thread_stack
static NTSTATUS McpToolCaptureThreadStack(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId;
    HANDLE threadId = NULL;
    ULONG maxFrames = 64;
    BOOLEAN includeSymbols = FALSE;
    MCP_STACK_TRACE_LIST stackTraceList;
    PVOID resultObject = NULL;
    PVOID threadIdObj;
    PVOID maxFramesObj;
    ULONGLONG threadIdValue;

    memset(&stackTraceList, 0, sizeof(stackTraceList));

    // Step 1: Parse parameters
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    threadIdObj = PhGetJsonObject(RequestParams, "threadId");
    if (threadIdObj)
    {
        threadIdValue = PhGetJsonUInt64Object(threadIdObj);
        if (threadIdValue > ULONG_MAX)
            return STATUS_INVALID_PARAMETER;
        threadId = UlongToHandle((ULONG)threadIdValue);
    }

    maxFramesObj = PhGetJsonObject(RequestParams, "maxFrames");
    if (maxFramesObj)
    {
        ULONG parsedMaxFrames = (ULONG)PhGetJsonUInt64Object(maxFramesObj);
        if (parsedMaxFrames > 0 && parsedMaxFrames <= 256)
        {
            maxFrames = parsedMaxFrames;
        }
    }

    includeSymbols = McpParseBooleanParam(RequestParams, "includeSymbols", FALSE);

    // Step 2: Capture stack trace
    status = McpCaptureThreadStack(processId, threadId, maxFrames, includeSymbols, &stackTraceList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON
    resultObject = McpSerializeStackTraceList(&stackTraceList);

    // Free stack trace list
    McpFreeStackTraceList(&stackTraceList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: query_thread_waits
static NTSTATUS McpToolQueryThreadWaits(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_THREAD_WAIT_LIST waitList;
    HANDLE processId = NULL;
    HANDLE threadId = NULL;
    PVOID resultObject = NULL;
    PVOID threadIdObj = NULL;
    enum json_type paramsType;

    memset(&waitList, 0, sizeof(waitList));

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

    // Step 3: Get thread wait information.
    status = McpQueryThreadWaits(processId, threadId, &waitList);
    if (!NT_SUCCESS(status))
    {
        if (status == STATUS_ACCESS_DENIED)
        {
            // SeDebugPrivilege not available - return clear error
            return status;
        }
        return status;
    }

    // Step 4: Serialize to JSON.
    resultObject = McpSerializeThreadWaitList(&waitList);

    // Free wait list
    McpFreeThreadWaitList(&waitList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterThreadTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_threads
    registration.Name = "list_threads";
    registration.Description = "List all threads for a specific process";
    registration.Handler = McpToolListThreads;
    McpServerRegisterTool(&registration);

    // Register capture_thread_stack
    registration.Name = "capture_thread_stack";
    registration.Description = "Capture stack traces for one or all threads in a process (requires SeDebugPrivilege, KPH recommended)";
    registration.Handler = McpToolCaptureThreadStack;
    McpServerRegisterTool(&registration);

    // Register query_thread_waits
    registration.Name = "query_thread_waits";
    registration.Description = "Return wait reason, wait channel (if available), and blocked kernel object for each thread (requires SeDebugPrivilege)";
    registration.Handler = McpToolQueryThreadWaits;
    McpServerRegisterTool(&registration);
}
