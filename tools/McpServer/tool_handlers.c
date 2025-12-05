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

typedef enum _MCP_MEMORY_CONSTANT_KIND
{
    McpMemoryConstantProtection,
    McpMemoryConstantState,
    McpMemoryConstantType
} MCP_MEMORY_CONSTANT_KIND;

typedef struct _MCP_MEMORY_CONSTANT_ENTRY
{
    PCWSTR Name;
    ULONG Value;
} MCP_MEMORY_CONSTANT_ENTRY, *PMCP_MEMORY_CONSTANT_ENTRY;

static BOOLEAN McpResolveMemoryConstant(
    _In_ PPH_STRING Name,
    _In_ MCP_MEMORY_CONSTANT_KIND Kind,
    _Out_ PULONG Value
    )
{
    ULONG i;
    const MCP_MEMORY_CONSTANT_ENTRY* table = NULL;
    ULONG tableCount = 0;

    static const MCP_MEMORY_CONSTANT_ENTRY protectionConstants[] = {
        { L"PAGE_NOACCESS", PAGE_NOACCESS },
        { L"PAGE_READONLY", PAGE_READONLY },
        { L"PAGE_READWRITE", PAGE_READWRITE },
        { L"PAGE_WRITECOPY", PAGE_WRITECOPY },
        { L"PAGE_EXECUTE", PAGE_EXECUTE },
        { L"PAGE_EXECUTE_READ", PAGE_EXECUTE_READ },
        { L"PAGE_EXECUTE_READWRITE", PAGE_EXECUTE_READWRITE },
        { L"PAGE_EXECUTE_WRITECOPY", PAGE_EXECUTE_WRITECOPY },
        { L"PAGE_GUARD", PAGE_GUARD },
        { L"PAGE_NOCACHE", PAGE_NOCACHE },
        { L"PAGE_WRITECOMBINE", PAGE_WRITECOMBINE },
#ifdef PAGE_TARGETS_INVALID
        { L"PAGE_TARGETS_INVALID", PAGE_TARGETS_INVALID },
#endif
#ifdef PAGE_TARGETS_NO_UPDATE
        { L"PAGE_TARGETS_NO_UPDATE", PAGE_TARGETS_NO_UPDATE },
#endif
#ifdef PAGE_ENCLAVE_THREAD_CONTROL
        { L"PAGE_ENCLAVE_THREAD_CONTROL", PAGE_ENCLAVE_THREAD_CONTROL },
#endif
#ifdef PAGE_ENCLAVE_UNVALIDATED
        { L"PAGE_ENCLAVE_UNVALIDATED", PAGE_ENCLAVE_UNVALIDATED },
#endif
#ifdef PAGE_ENCLAVE_DECOMMIT
        { L"PAGE_ENCLAVE_DECOMMIT", PAGE_ENCLAVE_DECOMMIT },
#endif
#ifdef PAGE_ENCLAVE_SS_FIRST
        { L"PAGE_ENCLAVE_SS_FIRST", PAGE_ENCLAVE_SS_FIRST },
#endif
#ifdef PAGE_ENCLAVE_SS_REST
        { L"PAGE_ENCLAVE_SS_REST", PAGE_ENCLAVE_SS_REST },
#endif
    };

    static const MCP_MEMORY_CONSTANT_ENTRY stateConstants[] = {
        { L"MEM_COMMIT", MEM_COMMIT },
        { L"MEM_FREE", MEM_FREE },
        { L"MEM_RESERVE", MEM_RESERVE },
        { L"MEM_DECOMMIT", MEM_DECOMMIT },
        { L"MEM_RELEASE", MEM_RELEASE },
        { L"MEM_RESET", MEM_RESET },
        { L"MEM_TOP_DOWN", MEM_TOP_DOWN },
        { L"MEM_WRITE_WATCH", MEM_WRITE_WATCH },
#ifdef MEM_PHYSICAL
        { L"MEM_PHYSICAL", MEM_PHYSICAL },
#endif
#ifdef MEM_RESET_UNDO
        { L"MEM_RESET_UNDO", MEM_RESET_UNDO },
#endif
    };

    static const MCP_MEMORY_CONSTANT_ENTRY typeConstants[] = {
        { L"MEM_IMAGE", MEM_IMAGE },
        { L"MEM_MAPPED", MEM_MAPPED },
        { L"MEM_PRIVATE", MEM_PRIVATE },
#ifdef MEM_PRIVATE_REPLACE
        { L"MEM_PRIVATE_REPLACE", MEM_PRIVATE_REPLACE },
#endif
#ifdef MEM_PRIVATE_UNKNOWN
        { L"MEM_PRIVATE_UNKNOWN", MEM_PRIVATE_UNKNOWN },
#endif
    };

    switch (Kind)
    {
    case McpMemoryConstantProtection:
        table = protectionConstants;
        tableCount = RTL_NUMBER_OF(protectionConstants);
        break;
    case McpMemoryConstantState:
        table = stateConstants;
        tableCount = RTL_NUMBER_OF(stateConstants);
        break;
    case McpMemoryConstantType:
        table = typeConstants;
        tableCount = RTL_NUMBER_OF(typeConstants);
        break;
    default:
        break;
    }

    for (i = 0; i < tableCount; i++)
    {
        if (PhEqualString2(Name, table[i].Name, TRUE))
        {
            *Value = table[i].Value;
            return TRUE;
        }
    }

    return FALSE;
}

static BOOLEAN McpParseFilterConstantValue(
    _In_ PVOID JsonValue,
    _In_ MCP_MEMORY_CONSTANT_KIND Kind,
    _Out_ PULONG Value
    )
{
    PH_JSON_OBJECT_TYPE valueType = PhGetJsonObjectType(JsonValue);

    if (valueType == PH_JSON_OBJECT_TYPE_STRING)
    {
        PPH_STRING stringValue = PhGetJsonObjectString(JsonValue);
        BOOLEAN parsed = FALSE;

        if (stringValue)
        {
            parsed = McpResolveMemoryConstant(stringValue, Kind, Value);
            if (!parsed)
            {
                LONGLONG numericValue = 0;
                if (PhStringToInteger64(&stringValue->sr, 0, &numericValue) &&
                    numericValue >= 0 && numericValue <= ULONG_MAX)
                {
                    *Value = (ULONG)numericValue;
                    parsed = TRUE;
                }
            }

            PhDereferenceObject(stringValue);
        }

        return parsed;
    }

    {
        ULONGLONG numericValue = PhGetJsonUInt64Object(JsonValue);
        if (numericValue <= ULONG_MAX)
        {
            *Value = (ULONG)numericValue;
            return TRUE;
        }
    }

    return FALSE;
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

// Helper to parse memory region filter from JSON
static NTSTATUS McpParseMemoryFilter(
    _In_opt_ PVOID FiltersObj,
    _Out_ PMCP_MEMORY_FILTER Filter
    )
{
    PVOID protectionArray = NULL;
    PVOID stateArray = NULL;
    PVOID typeArray = NULL;
    PVOID minSizeObj = NULL;
    PVOID maxSizeObj = NULL;
    ULONG i;

    memset(Filter, 0, sizeof(MCP_MEMORY_FILTER));

    if (!FiltersObj)
        return STATUS_SUCCESS; // No filter - all regions included

    // Parse protection filter array
    protectionArray = PhGetJsonObject(FiltersObj, "protection");
    if (protectionArray && PhGetJsonObjectType(protectionArray) == PH_JSON_OBJECT_TYPE_ARRAY)
    {
        ULONG arrayLength = PhGetJsonArrayLength(protectionArray);
        if (arrayLength > 0)
        {
            Filter->ProtectionFlags = PhAllocate(arrayLength * sizeof(ULONG));
            if (Filter->ProtectionFlags)
            {
                for (i = 0; i < arrayLength; i++)
                {
                    PVOID itemObj = PhGetJsonArrayIndexObject(protectionArray, i);
                    ULONG value = 0;
                    if (itemObj && McpParseFilterConstantValue(itemObj, McpMemoryConstantProtection, &value))
                    {
                        Filter->ProtectionFlags[Filter->ProtectionCount] = value;
                        Filter->ProtectionCount++;
                    }
                }
            }
        }
    }

    // Parse state filter array
    stateArray = PhGetJsonObject(FiltersObj, "state");
    if (stateArray && PhGetJsonObjectType(stateArray) == PH_JSON_OBJECT_TYPE_ARRAY)
    {
        ULONG arrayLength = PhGetJsonArrayLength(stateArray);
        if (arrayLength > 0)
        {
            Filter->StateFlags = PhAllocate(arrayLength * sizeof(ULONG));
            if (Filter->StateFlags)
            {
                for (i = 0; i < arrayLength; i++)
                {
                    PVOID itemObj = PhGetJsonArrayIndexObject(stateArray, i);
                    ULONG value = 0;
                    if (itemObj && McpParseFilterConstantValue(itemObj, McpMemoryConstantState, &value))
                    {
                        Filter->StateFlags[Filter->StateCount] = value;
                        Filter->StateCount++;
                    }
                }
            }
        }
    }

    // Parse type filter array
    typeArray = PhGetJsonObject(FiltersObj, "type");
    if (typeArray && PhGetJsonObjectType(typeArray) == PH_JSON_OBJECT_TYPE_ARRAY)
    {
        ULONG arrayLength = PhGetJsonArrayLength(typeArray);
        if (arrayLength > 0)
        {
            Filter->TypeFlags = PhAllocate(arrayLength * sizeof(ULONG));
            if (Filter->TypeFlags)
            {
                for (i = 0; i < arrayLength; i++)
                {
                    PVOID itemObj = PhGetJsonArrayIndexObject(typeArray, i);
                    ULONG value = 0;
                    if (itemObj && McpParseFilterConstantValue(itemObj, McpMemoryConstantType, &value))
                    {
                        Filter->TypeFlags[Filter->TypeCount] = value;
                        Filter->TypeCount++;
                    }
                }
            }
        }
    }

    // Parse size filters
    minSizeObj = PhGetJsonObject(FiltersObj, "minSize");
    if (minSizeObj)
    {
        Filter->MinSize = PhGetJsonUInt64Object(minSizeObj);
    }

    maxSizeObj = PhGetJsonObject(FiltersObj, "maxSize");
    if (maxSizeObj)
    {
        Filter->MaxSize = PhGetJsonUInt64Object(maxSizeObj);
    }

    return STATUS_SUCCESS;
}

// Helper to free memory filter
static VOID McpFreeMemoryFilter(
    _Inout_ PMCP_MEMORY_FILTER Filter
    )
{
    if (Filter->ProtectionFlags)
        PhFree(Filter->ProtectionFlags);
    if (Filter->StateFlags)
        PhFree(Filter->StateFlags);
    if (Filter->TypeFlags)
        PhFree(Filter->TypeFlags);
    memset(Filter, 0, sizeof(MCP_MEMORY_FILTER));
}

// Tool handler: list_memory_regions
static NTSTATUS McpToolListMemoryRegions(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_MEMORY_LIST memoryList;
    MCP_MEMORY_FILTER filter;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;
    ULONG page = 1;
    ULONG pageSize = 100;
    BOOLEAN summary = FALSE;
    PPH_STRING formatString = NULL;
    BOOLEAN condensedFormat = FALSE;

    memset(&memoryList, 0, sizeof(memoryList));
    memset(&filter, 0, sizeof(filter));

    // Step 1: Parse required parameter: processId using shared helper.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional parameters
    if (RequestParams)
    {
        PVOID pageObj = PhGetJsonObject(RequestParams, "page");
        if (pageObj)
        {
            ULONGLONG pageValue = PhGetJsonUInt64Object(pageObj);
            if (pageValue > 0 && pageValue <= 10000) // Reasonable max
                page = (ULONG)pageValue;
        }

        PVOID pageSizeObj = PhGetJsonObject(RequestParams, "pageSize");
        if (pageSizeObj)
        {
            ULONGLONG pageSizeValue = PhGetJsonUInt64Object(pageSizeObj);
            if (pageSizeValue > 0 && pageSizeValue <= 1000) // Max 1000 per page
                pageSize = (ULONG)pageSizeValue;
        }

        PVOID filtersObj = PhGetJsonObject(RequestParams, "filters");
        if (filtersObj)
        {
            status = McpParseMemoryFilter(filtersObj, &filter);
            if (!NT_SUCCESS(status))
            {
                McpFreeMemoryFilter(&filter);
                return status;
            }
        }

        PVOID formatObj = PhGetJsonObject(RequestParams, "format");
        if (formatObj)
        {
            formatString = PhGetJsonObjectString(formatObj);
            if (formatString)
            {
                if (PhEqualString2(formatString, L"condensed", TRUE))
                    condensedFormat = TRUE;
                PhDereferenceObject(formatString);
                formatString = NULL;
            }
        }

        summary = McpParseBooleanParam(RequestParams, "summary", FALSE);
    }

    // Step 3: Get memory region list from System Informer with filters and pagination.
    // Note: If summary is true, we want all filtered regions (no pagination) for accurate statistics.
    if (summary)
    {
        // Get all filtered regions for summary calculation
        status = McpListMemoryRegions(processId, &filter, 1, 1000000, &memoryList);
    }
    else
    {
        // Apply pagination for normal list view
        status = McpListMemoryRegions(processId, &filter, page, pageSize, &memoryList);
    }
    McpFreeMemoryFilter(&filter);
    if (!NT_SUCCESS(status))
        return status;

    // Step 4: Serialize to JSON with format options.
    if (summary)
    {
        resultObject = McpSerializeMemorySummary(&memoryList);
    }
    else
    {
        resultObject = McpSerializeMemoryList(&memoryList, condensedFormat);
    }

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
    BOOLEAN includeConfig = FALSE; // Default false for backward compatibility
    PVOID resultObject = NULL;

    memset(&serviceList, 0, sizeof(serviceList));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional includeConfig parameter (default false).
    includeConfig = McpParseBooleanParam(RequestParams, "includeConfig", FALSE);

    // Step 3: Get service list.
    status = McpListServicesByProcess(processId, includeConfig, &serviceList);
    if (!NT_SUCCESS(status))
        return status;

    // Step 4: Serialize to JSON.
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

// Tool handler: list_performance_counters
static NTSTATUS McpToolListPerformanceCounters(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_PERFORMANCE_COUNTERS counters;
    HANDLE processId = NULL;
    PVOID resultObject = NULL;

    memset(&counters, 0, sizeof(counters));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get performance counters.
    status = McpListPerformanceCounters(processId, &counters);
    if (!NT_SUCCESS(status))
    {
        if (status == STATUS_INVALID_PARAMETER)
        {
            // Process provider not running - return clear error
            return status;
        }
        return status;
    }

    // Step 3: Serialize to JSON.
    resultObject = McpSerializePerformanceCounters(&counters);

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

// Tool handler: list_process_modules_by_signature
static NTSTATUS McpToolListProcessModulesBySignature(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_MODULE_SEARCH_RESULT searchResult;
    PPH_STRING moduleHash = NULL;
    PPH_STRING companyName = NULL;
    PPH_STRING moduleName = NULL;
    HANDLE processIdFilter = NULL;
    PVOID resultObject = NULL;
    PVOID moduleHashObj = NULL;
    PVOID companyNameObj = NULL;
    PVOID moduleNameObj = NULL;
    enum json_type paramsType;
    BOOLEAN hasFilter = FALSE;

    memset(&searchResult, 0, sizeof(searchResult));

    // Step 1: Parse optional filters (at least one must be provided).
    if (!RequestParams)
        return STATUS_INVALID_PARAMETER;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        moduleHashObj = PhGetJsonObject(RequestParams, "moduleHash");
        companyNameObj = PhGetJsonObject(RequestParams, "companyName");
        moduleNameObj = PhGetJsonObject(RequestParams, "moduleName");
        status = McpParseOptionalProcessIdParam(RequestParams, &processIdFilter);
        if (!NT_SUCCESS(status))
            return status;
    }
    else if (paramsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(RequestParams);
        if (paramCount >= 1)
            moduleHashObj = json_object_array_get_idx(RequestParams, 0);
        if (paramCount >= 2)
            companyNameObj = json_object_array_get_idx(RequestParams, 1);
        if (paramCount >= 3)
            moduleNameObj = json_object_array_get_idx(RequestParams, 2);
        if (paramCount >= 4)
        {
            PVOID processIdObj = json_object_array_get_idx(RequestParams, 3);
            if (processIdObj)
            {
                ULONGLONG processIdValue = PhGetJsonUInt64Object(processIdObj);
                if (processIdValue > ULONG_MAX)
                    return STATUS_INVALID_PARAMETER;
                processIdFilter = UlongToHandle((ULONG)processIdValue);
            }
        }
    }

    // Step 2: Convert JSON strings to PPH_STRING.
    if (moduleHashObj)
    {
        PPH_STRING hashString = PhGetJsonObjectString(moduleHashObj);
        if (hashString)
        {
            moduleHash = hashString;
            hasFilter = TRUE;
        }
    }

    if (companyNameObj)
    {
        PPH_STRING companyString = PhGetJsonObjectString(companyNameObj);
        if (companyString)
        {
            companyName = companyString;
            hasFilter = TRUE;
        }
    }

    if (moduleNameObj)
    {
        PPH_STRING nameString = PhGetJsonObjectString(moduleNameObj);
        if (nameString)
        {
            moduleName = nameString;
            hasFilter = TRUE;
        }
    }

    if (!hasFilter)
    {
        if (moduleHash)
            PhDereferenceObject(moduleHash);
        if (companyName)
            PhDereferenceObject(companyName);
        if (moduleName)
            PhDereferenceObject(moduleName);
        return STATUS_INVALID_PARAMETER; // At least one filter required
    }

    // Step 3: Search modules by signature.
    status = McpListProcessModulesBySignature(moduleHash, companyName, moduleName, processIdFilter, &searchResult);

    // Cleanup strings
    if (moduleHash)
        PhDereferenceObject(moduleHash);
    if (companyName)
        PhDereferenceObject(companyName);
    if (moduleName)
        PhDereferenceObject(moduleName);

    if (!NT_SUCCESS(status))
        return status;

    // Step 4: Serialize to JSON.
    resultObject = McpSerializeModuleSearchResult(&searchResult);

    // Free search result
    McpFreeModuleSearchResult(&searchResult);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: query_memory_usage
static NTSTATUS McpToolQueryMemoryUsage(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_MEMORY_USAGE_INFO memoryUsage;
    HANDLE processId = NULL;
    BOOLEAN includeTopRegions = FALSE;
    ULONG topRegionCount = 10;
    ULONGLONG minRegionSize = 65536; // 64KB default
    PVOID resultObject = NULL;
    PVOID topRegionCountObj = NULL;
    PVOID minRegionSizeObj = NULL;
    enum json_type paramsType;

    memset(&memoryUsage, 0, sizeof(memoryUsage));

    // Step 1: Parse required processId.
    status = McpParseProcessIdParam(RequestParams, &processId);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Parse optional parameters.
    includeTopRegions = McpParseBooleanParam(RequestParams, "includeTopRegions", FALSE);

    if (RequestParams)
    {
        paramsType = json_object_get_type(RequestParams);
        if (paramsType == json_type_object)
        {
            topRegionCountObj = PhGetJsonObject(RequestParams, "topRegionCount");
            minRegionSizeObj = PhGetJsonObject(RequestParams, "minRegionSize");
        }
        else if (paramsType == json_type_array)
        {
            size_t paramCount = json_object_array_length(RequestParams);
            if (paramCount >= 2)
                topRegionCountObj = json_object_array_get_idx(RequestParams, 1);
            if (paramCount >= 3)
                minRegionSizeObj = json_object_array_get_idx(RequestParams, 2);
        }

        if (topRegionCountObj)
        {
            ULONGLONG countValue = PhGetJsonUInt64Object(topRegionCountObj);
            topRegionCount = (ULONG)min(countValue, 50ULL); // Enforce max 50
            if (topRegionCount == 0)
                topRegionCount = 10; // Default if 0
        }

        if (minRegionSizeObj)
        {
            ULONGLONG sizeValue = PhGetJsonUInt64Object(minRegionSizeObj);
            minRegionSize = max(sizeValue, 65536ULL); // Enforce min 64KB
        }
    }

    // Step 3: Get memory usage.
    status = McpQueryMemoryUsage(processId, includeTopRegions, topRegionCount, minRegionSize, &memoryUsage);
    if (!NT_SUCCESS(status))
        return status;

    // Step 4: Serialize to JSON.
    resultObject = McpSerializeMemoryUsageInfo(&memoryUsage);

    // Free memory usage info
    McpFreeMemoryUsageInfo(&memoryUsage);

    if (!resultObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    *Response = resultObject;
    return STATUS_SUCCESS;
}

// Tool handler: enumerate_apc_queue (Phase 1 - Stub)
static NTSTATUS McpToolEnumerateApcQueue(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    NTSTATUS status;
    MCP_APC_LIST apcList;
    HANDLE processId = NULL;
    HANDLE threadId = NULL;
    PVOID resultObject = NULL;
    PVOID threadIdObj = NULL;
    enum json_type paramsType;

    memset(&apcList, 0, sizeof(apcList));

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

    // Step 3: Enumerate APC queue (Phase 1 - returns not implemented).
    status = McpEnumerateApcQueue(processId, threadId, &apcList);
    if (!NT_SUCCESS(status))
    {
        if (status == STATUS_NOT_IMPLEMENTED)
        {
            // Return clear error about KPH extension requirement
            return status;
        }
        return status;
    }

    // Step 4: Serialize to JSON (Phase 2 only).
    resultObject = McpSerializeApcList(&apcList);

    // Free APC list
    McpFreeApcList(&apcList);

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

    // Register list_performance_counters
    registration.Name = "list_performance_counters";
    registration.Description = "Expose per-process performance counters (IOPS, faults/sec, context switches/sec, CPU time deltas)";
    registration.Handler = McpToolListPerformanceCounters;
    McpServerRegisterTool(&registration);

    // Register query_thread_waits
    registration.Name = "query_thread_waits";
    registration.Description = "Return wait reason, wait channel (if available), and blocked kernel object for each thread (requires SeDebugPrivilege)";
    registration.Handler = McpToolQueryThreadWaits;
    McpServerRegisterTool(&registration);

    // Register list_process_modules_by_signature
    registration.Name = "list_process_modules_by_signature";
    registration.Description = "Find processes with modules matching PE hash or company name (hash calculation is cached)";
    registration.Handler = McpToolListProcessModulesBySignature;
    McpServerRegisterTool(&registration);

    // Register query_memory_usage
    registration.Name = "query_memory_usage";
    registration.Description = "Provide working set breakdown (private vs shareable, top allocations with explicit limits)";
    registration.Handler = McpToolQueryMemoryUsage;
    McpServerRegisterTool(&registration);

    // Register enumerate_apc_queue (Phase 1 - Stub)
    registration.Name = "enumerate_apc_queue";
    registration.Description = "Inspect pending APCs for threads (user + kernel queues) - requires KPH extension (Phase 2)";
    registration.Handler = McpToolEnumerateApcQueue;
    McpServerRegisterTool(&registration);
}
