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

// Shared helper to parse optional processId parameter (can be NULL for system-wide)
static NTSTATUS McpParseOptionalProcessIdParam(
    _In_opt_ PVOID RequestParams,
    _Out_ PHANDLE ProcessId
    )
{
    PVOID processIdObj = NULL;
    enum json_type paramsType;

    *ProcessId = NULL;

    if (!RequestParams)
        return STATUS_SUCCESS;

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
        return STATUS_SUCCESS; // Optional parameter not provided

    {
        ULONGLONG processIdValue = PhGetJsonUInt64Object(processIdObj);

        // Validate that processId fits in ULONG (process IDs are 32-bit on Windows).
        if (processIdValue > ULONG_MAX)
            return STATUS_INVALID_PARAMETER;

        *ProcessId = UlongToHandle((ULONG)processIdValue);
    }

    return STATUS_SUCCESS;
}

// Shared helper to parse hex address string to PVOID
static NTSTATUS McpParseHexAddressParam(
    _In_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _Out_ PVOID* BaseAddress
    )
{
    PVOID addressObj = NULL;
    enum json_type paramsType;
    PPH_STRING addressString = NULL;
    ULONGLONG addressValue = 0;

    *BaseAddress = NULL;

    if (!RequestParams)
        return STATUS_INVALID_PARAMETER;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        addressObj = PhGetJsonObject(RequestParams, ParamName);
    }
    else if (paramsType == json_type_array)
    {
        // For positional params, would need index - not used for addresses typically
        return STATUS_INVALID_PARAMETER;
    }

    if (!addressObj)
        return STATUS_INVALID_PARAMETER;

    addressString = PhGetJsonObjectString(addressObj);
    if (!addressString)
        return STATUS_INVALID_PARAMETER;

    // Parse hex string (with or without 0x prefix)
    {
        PH_STRINGREF addressRef = addressString->sr;
        PH_STRINGREF trimmedRef = addressRef;

        // Skip 0x prefix if present
        if (addressRef.Length >= 2 &&
            addressRef.Buffer[0] == L'0' &&
            (addressRef.Buffer[1] == L'x' || addressRef.Buffer[1] == L'X'))
        {
            trimmedRef.Buffer += 2;
            trimmedRef.Length -= 2;
        }

        // Parse hex string
        if (!PhStringToInteger64(&trimmedRef, 16, &addressValue))
        {
            PhDereferenceObject(addressString);
            return STATUS_INVALID_PARAMETER;
        }
    }

    PhDereferenceObject(addressString);

    // Validate address fits in pointer size
#ifdef _WIN64
    // 64-bit: address can be up to 64 bits
    *BaseAddress = (PVOID)(ULONG_PTR)addressValue;
#else
    // 32-bit: address must fit in 32 bits
    if (addressValue > ULONG_MAX)
        return STATUS_INVALID_PARAMETER;
    *BaseAddress = (PVOID)(ULONG)addressValue;
#endif

    return STATUS_SUCCESS;
}

// Shared helper to parse size parameter with max limit
static NTSTATUS McpParseSizeParam(
    _In_opt_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _In_ ULONGLONG MaxSize,
    _Out_ PULONGLONG Size
    )
{
    PVOID sizeObj = NULL;
    enum json_type paramsType;
    ULONGLONG sizeValue = 0;

    *Size = 0;

    if (!RequestParams)
        return STATUS_SUCCESS; // Optional parameter

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        sizeObj = PhGetJsonObject(RequestParams, ParamName);
    }
    else if (paramsType == json_type_array)
    {
        // For positional params, would need index
        return STATUS_SUCCESS; // Optional
    }

    if (!sizeObj)
        return STATUS_SUCCESS; // Optional parameter not provided

    sizeValue = PhGetJsonUInt64Object(sizeObj);

    if (sizeValue == 0 || sizeValue > MaxSize)
        return STATUS_INVALID_PARAMETER;

    *Size = sizeValue;
    return STATUS_SUCCESS;
}

// Shared helper to parse dump type parameter
static NTSTATUS McpParseDumpTypeParam(
    _In_opt_ PVOID RequestParams,
    _Out_ PULONG DumpType
    )
{
    PVOID dumpTypeObj = NULL;
    enum json_type paramsType;
    ULONGLONG dumpTypeValue = 0;

    *DumpType = 1; // Default to normal

    if (!RequestParams)
        return STATUS_SUCCESS;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        dumpTypeObj = PhGetJsonObject(RequestParams, "dumpType");
    }
    else if (paramsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(RequestParams);
        if (paramCount >= 2)
            dumpTypeObj = json_object_array_get_idx(RequestParams, 1);
    }

    if (!dumpTypeObj)
        return STATUS_SUCCESS; // Use default

    dumpTypeValue = PhGetJsonUInt64Object(dumpTypeObj);

    if (dumpTypeValue > 2) // 0=minimal, 1=normal, 2=full
        return STATUS_INVALID_PARAMETER;

    *DumpType = (ULONG)dumpTypeValue;
    return STATUS_SUCCESS;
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

// Tool handler: query_process_memory
static NTSTATUS McpToolQueryProcessMemory(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId = NULL;
    PVOID baseAddress = NULL;
    ULONGLONG size = 0;
    MCP_MEMORY_QUERY_RESULT memoryResult;
    PVOID resultObject = NULL;

    memset(&memoryResult, 0, sizeof(memoryResult));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse required baseAddress.
    status = McpParseHexAddressParam(RequestParams, "baseAddress", &baseAddress);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Parse optional size (default to 256 bytes, max 64KB).
    status = McpParseSizeParam(RequestParams, "size", 64 * 1024, &size);
    if (!NT_SUCCESS(status))
        return status;

    if (size == 0)
        size = 256; // Default size

    // Step 4: Query process memory.
    status = McpQueryProcessMemory(processId, baseAddress, size, &memoryResult);
    if (!NT_SUCCESS(status))
        return status;

    // Step 5: Serialize to JSON.
    resultObject = McpSerializeMemoryQueryResult(&memoryResult);

    // Free memory result
    McpFreeMemoryQueryResult(&memoryResult);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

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

// Tool handler: list_services_by_process
static NTSTATUS McpToolListServicesByProcess(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_SERVICE_LIST serviceList;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&serviceList, 0, sizeof(serviceList));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get service list.
    status = McpListServicesByProcess(processId, &serviceList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeServiceList(&serviceList);

    // Free service list
    McpFreeServiceList(&serviceList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: search_modules
static NTSTATUS McpToolSearchModules(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_MODULE_SEARCH_RESULT searchResult;
    PPH_STRING moduleName = NULL;
    PPH_STRING moduleHash = NULL;
    HANDLE processIdFilter = NULL;
    PVOID resultObject = NULL;
    PVOID moduleNameObj = NULL;
    PVOID moduleHashObj = NULL;
    enum json_type paramsType;

    memset(&searchResult, 0, sizeof(searchResult));

    // Step 1: Parse required moduleName.
    if (!RequestParams)
        return STATUS_INVALID_PARAMETER;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        moduleNameObj = PhGetJsonObject(RequestParams, "moduleName");
        moduleHashObj = PhGetJsonObject(RequestParams, "moduleHash");
        status = McpParseOptionalProcessIdParam(RequestParams, &processIdFilter);
        if (!NT_SUCCESS(status))
            return status;
    }
    else if (paramsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(RequestParams);
        if (paramCount >= 1)
            moduleNameObj = json_object_array_get_idx(RequestParams, 0);
        if (paramCount >= 2)
            moduleHashObj = json_object_array_get_idx(RequestParams, 1);
        if (paramCount >= 3)
        {
            // Parse the third array element as processId, not the entire array
            PVOID processIdObj = json_object_array_get_idx(RequestParams, 2);
            if (processIdObj)
            {
                // Parse the process ID from the specific array element with proper validation
                enum json_type elemType = json_object_get_type(processIdObj);
                if (elemType == json_type_int)
                {
                    ULONGLONG processIdValue = json_object_get_int64(processIdObj);
                    // Validate that processId fits in ULONG and is non-negative (process IDs are 32-bit on Windows)
                    if (processIdValue > ULONG_MAX || processIdValue < 0)
                    {
                        if (moduleName)
                            PhDereferenceObject(moduleName);
                        if (moduleHash)
                            PhDereferenceObject(moduleHash);
                        return STATUS_INVALID_PARAMETER;
                    }
                    processIdFilter = ULongToHandle((ULONG)processIdValue);
                }
                else if (elemType == json_type_string)
                {
                    PPH_STRING processIdStr = PhGetJsonObjectString(processIdObj);
                    if (processIdStr)
                    {
                        ULONG64 pid64 = 0;
                        if (PhStringToInteger64(&processIdStr->sr, 10, (PLONG64)&pid64) && pid64 <= ULONG_MAX && pid64 >= 0)
                        {
                            processIdFilter = ULongToHandle((ULONG)pid64);
                        }
                        else
                        {
                            PhDereferenceObject(processIdStr);
                            if (moduleName)
                                PhDereferenceObject(moduleName);
                            if (moduleHash)
                                PhDereferenceObject(moduleHash);
                            return STATUS_INVALID_PARAMETER;
                        }
                        PhDereferenceObject(processIdStr);
                    }
                }
            }
        }
    }

    if (!moduleNameObj)
        return STATUS_INVALID_PARAMETER;

    moduleName = PhGetJsonObjectString(moduleNameObj);
    if (!moduleName || moduleName->Length == 0)
    {
        if (moduleName)
            PhDereferenceObject(moduleName);
        return STATUS_INVALID_PARAMETER;
    }

    if (moduleHashObj)
    {
        moduleHash = PhGetJsonObjectString(moduleHashObj);
        if (moduleHash && moduleHash->Length == 0)
        {
            PhDereferenceObject(moduleHash);
            moduleHash = NULL;
        }
    }

    // Step 2: Search modules.
    status = McpSearchModules(moduleName, moduleHash, processIdFilter, &searchResult);
    if (!NT_SUCCESS(status))
    {
        if (moduleName)
            PhDereferenceObject(moduleName);
        if (moduleHash)
            PhDereferenceObject(moduleHash);
        return status;
    }

    // Step 3: Serialize to JSON.
    resultObject = McpSerializeModuleSearchResult(&searchResult);

    // Free search result
    McpFreeModuleSearchResult(&searchResult);

    if (moduleName)
        PhDereferenceObject(moduleName);
    if (moduleHash)
        PhDereferenceObject(moduleHash);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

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

// Tool handler: query_module_exports
static NTSTATUS McpToolQueryModuleExports(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId;
    PVOID baseAddress = NULL;
    PPH_STRING modulePath = NULL;
    MCP_MODULE_EXPORT_LIST exportList;
    PVOID resultObject = NULL;
    PVOID modulePathObj;

    memset(&exportList, 0, sizeof(exportList));

    // Step 1: Parse parameters
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    status = McpParseHexAddressParam(RequestParams, "baseAddress", &baseAddress);
    if (!NT_SUCCESS(status))
        return status;

    modulePathObj = PhGetJsonObject(RequestParams, "modulePath");
    if (modulePathObj)
    {
        modulePath = PhGetJsonObjectString(modulePathObj);
    }

    // Step 2: Query exports
    status = McpQueryModuleExports(processId, baseAddress, modulePath, &exportList);
    if (modulePath)
        PhDereferenceObject(modulePath);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON
    resultObject = McpSerializeModuleExportList(&exportList);

    // Free export list
    McpFreeModuleExportList(&exportList);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: query_module_imports
static NTSTATUS McpToolQueryModuleImports(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    HANDLE processId;
    PVOID baseAddress = NULL;
    PPH_STRING modulePath = NULL;
    BOOLEAN includeDelayImports = FALSE;
    MCP_MODULE_IMPORT_LIST importList;
    PVOID resultObject = NULL;
    PVOID modulePathObj;

    memset(&importList, 0, sizeof(importList));

    // Step 1: Parse parameters
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    status = McpParseHexAddressParam(RequestParams, "baseAddress", &baseAddress);
    if (!NT_SUCCESS(status))
        return status;

    modulePathObj = PhGetJsonObject(RequestParams, "modulePath");
    if (modulePathObj)
    {
        modulePath = PhGetJsonObjectString(modulePathObj);
    }

    includeDelayImports = McpParseBooleanParam(RequestParams, "includeDelayImports", FALSE);

    // Step 2: Query imports
    status = McpQueryModuleImports(processId, baseAddress, modulePath, includeDelayImports, &importList);
    if (modulePath)
        PhDereferenceObject(modulePath);
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Serialize to JSON
    resultObject = McpSerializeModuleImportList(&importList);

    // Free import list
    McpFreeModuleImportList(&importList);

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

    durationObj = PhGetJsonObject(RequestParams, "duration");
    if (durationObj)
    {
        ULONG parsedDuration = (ULONG)PhGetJsonUInt64Object(durationObj);
        if (parsedDuration > 0 && parsedDuration <= 3600)
        {
            durationSeconds = parsedDuration;
        }
    }

    // Step 2: Monitor process events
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

    // Register list_open_files
    registration.Name = "list_open_files";
    registration.Description = "Enumerate file handles for a process or system-wide with path, access mask, and share mode";
    registration.Handler = McpToolListOpenFiles;
    McpServerRegisterTool(&registration);

    // Register list_network_connections
    registration.Name = "list_network_connections";
    registration.Description = "Surface active TCP/UDP endpoints owned by a process or all processes";
    registration.Handler = McpToolListNetworkConnections;
    McpServerRegisterTool(&registration);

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

    // Register capture_minidump
    registration.Name = "capture_minidump";
    registration.Description = "Trigger a mini, normal, or full dump for a target process, returning the dump path";
    registration.Handler = McpToolCaptureMinidump;
    McpServerRegisterTool(&registration);

    // Register query_process_memory
    registration.Name = "query_process_memory";
    registration.Description = "Read a targeted virtual address range (hex dump + ASCII) from a process (max 64KB)";
    registration.Handler = McpToolQueryProcessMemory;
    McpServerRegisterTool(&registration);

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

    // Register list_services_by_process
    registration.Name = "list_services_by_process";
    registration.Description = "Map services hosted inside service hosts (svchost, w3wp, etc.) for a specific process";
    registration.Handler = McpToolListServicesByProcess;
    McpServerRegisterTool(&registration);

    // Register search_modules
    registration.Name = "search_modules";
    registration.Description = "Find processes with loaded modules matching name/prefix or hash, including version info";
    registration.Handler = McpToolSearchModules;
    McpServerRegisterTool(&registration);

    // Register get_window_tree
    registration.Name = "get_window_tree";
    registration.Description = "Return top-level windows, styles, titles, and Z-order for GUI processes";
    registration.Handler = McpToolGetWindowTree;
    McpServerRegisterTool(&registration);

    // Register query_module_exports
    registration.Name = "query_module_exports";
    registration.Description = "Dump export table (name/ordinal/address) from a module";
    registration.Handler = McpToolQueryModuleExports;
    McpServerRegisterTool(&registration);

    // Register query_module_imports
    registration.Name = "query_module_imports";
    registration.Description = "List imported DLLs and their functions from a module";
    registration.Handler = McpToolQueryModuleImports;
    McpServerRegisterTool(&registration);

    // Register capture_thread_stack
    registration.Name = "capture_thread_stack";
    registration.Description = "Capture stack traces for one or all threads in a process (requires SeDebugPrivilege, KPH recommended)";
    registration.Handler = McpToolCaptureThreadStack;
    McpServerRegisterTool(&registration);

    // Register monitor_process_events
    registration.Name = "monitor_process_events";
    registration.Description = "Subscribe to process start/exit notifications (with filters, polling-based)";
    registration.Handler = McpToolMonitorProcessEvents;
    McpServerRegisterTool(&registration);

    // Register dump_token_info
    registration.Name = "dump_token_info";
    registration.Description = "Return process security token data (integrity level, privileges, groups, AppContainer)";
    registration.Handler = McpToolDumpTokenInfo;
    McpServerRegisterTool(&registration);
}
