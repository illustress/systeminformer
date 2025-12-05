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
#include "job_api.h"
#include "job_serializer.h"
#include "../common/common.h"
#include "job.h"

// Tool handler: get_job_details
static NTSTATUS McpToolGetJobDetails(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_JOB_INFO jobInfo;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&jobInfo, 0, sizeof(jobInfo));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get job details.
    status = McpGetJobDetails(processId, &jobInfo);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeJobInfo(&jobInfo);

    // Free job info
    McpFreeJobInfo(&jobInfo);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: list_job_members
static NTSTATUS McpToolListJobMembers(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_JOB_MEMBER_LIST memberList;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&memberList, 0, sizeof(memberList));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get job member list.
    status = McpListJobMembers(processId, &memberList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeJobMemberList(&memberList);

    // Free member list
    McpFreeJobMemberList(&memberList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterJobTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register get_job_details
    registration.Name = "get_job_details";
    registration.Description = "Report the job object that a process belongs to, including limits and UI restrictions";
    registration.Handler = McpToolGetJobDetails;
    McpServerRegisterTool(&registration);

    // Register list_job_members
    registration.Name = "list_job_members";
    registration.Description = "List all processes in the same job object as the specified process";
    registration.Handler = McpToolListJobMembers;
    McpServerRegisterTool(&registration);
}
