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
#include "control.h"

// Tool handler: suspend_process
static NTSTATUS McpToolSuspendProcess(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Suspend process.
    status = McpSuspendProcess(processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Return success result.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    PhAddJsonObject(resultObject, "success", "true");

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: resume_process
static NTSTATUS McpToolResumeProcess(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Resume process.
    status = McpResumeProcess(processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Return success result.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    PhAddJsonObject(resultObject, "success", "true");

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: capture_minidump
static NTSTATUS McpToolCaptureMinidump(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId = NULL;
    ULONG dumpType = 1; // Default to normal
    PPH_STRING outputPath = NULL;
    PPH_STRING dumpFilePath = NULL;
    PVOID resultObject = NULL;
    PVOID outputPathObj = NULL;
    enum json_type paramsType;

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional dumpType.
    status = McpParseDumpTypeParam(RequestParams, &dumpType);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Parse optional outputPath.
    if (RequestParams)
    {
        paramsType = json_object_get_type(RequestParams);

        if (paramsType == json_type_object)
        {
            outputPathObj = PhGetJsonObject(RequestParams, "outputPath");
        }
        else if (paramsType == json_type_array)
        {
            size_t paramCount = json_object_array_length(RequestParams);
            if (paramCount >= 3)
                outputPathObj = json_object_array_get_idx(RequestParams, 2);
        }

        if (outputPathObj)
        {
            outputPath = PhGetJsonObjectString(outputPathObj);
            if (outputPath && outputPath->Length == 0)
            {
                PhDereferenceObject(outputPath);
                outputPath = NULL;
            }
        }
    }

    // Step 4: Capture minidump.
    status = McpCaptureMinidump(processId, dumpType, outputPath, &dumpFilePath);
    if (!NT_SUCCESS(status))
    {
        if (outputPath)
            PhDereferenceObject(outputPath);
        return status;
    }

    // Step 5: Serialize result (dump file path).
    resultObject = PhCreateJsonObject();
    if (!resultObject)
    {
        if (dumpFilePath)
            PhDereferenceObject(dumpFilePath);
        if (outputPath)
            PhDereferenceObject(outputPath);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    {
        PPH_BYTES utf8Path = NULL;
        if (dumpFilePath)
        {
            utf8Path = PhConvertStringToUtf8(dumpFilePath);
            if (utf8Path)
            {
                PhAddJsonObject2(resultObject, "dumpFilePath", utf8Path->Buffer, utf8Path->Length);
                PhDereferenceObject(utf8Path);
            }
            else
            {
                PhAddJsonObject(resultObject, "dumpFilePath", "");
            }
        }
        else
        {
            PhAddJsonObject(resultObject, "dumpFilePath", "");
        }
    }

    if (dumpFilePath)
        PhDereferenceObject(dumpFilePath);
    if (outputPath)
        PhDereferenceObject(outputPath);

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterControlTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register suspend_process
    registration.Name = "suspend_process";
    registration.Description = "Suspend all threads of a process (requires administrator privileges)";
    registration.Handler = McpToolSuspendProcess;
    McpServerRegisterTool(&registration);

    // Register resume_process
    registration.Name = "resume_process";
    registration.Description = "Resume all threads of a process (requires administrator privileges)";
    registration.Handler = McpToolResumeProcess;
    McpServerRegisterTool(&registration);

    // Register capture_minidump
    registration.Name = "capture_minidump";
    registration.Description = "Trigger a mini, normal, or full dump for a target process, returning the dump path";
    registration.Handler = McpToolCaptureMinidump;
    McpServerRegisterTool(&registration);
}
