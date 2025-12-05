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
#include "module_api.h"
#include "module_serializer.h"
#include "../common/common.h"
#include "module.h"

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

VOID McpRegisterModuleTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register list_modules
    registration.Name = "list_modules";
    registration.Description = "List all loaded modules/DLLs for a specific process";
    registration.Handler = McpToolListModules;
    McpServerRegisterTool(&registration);

    // Register search_modules
    registration.Name = "search_modules";
    registration.Description = "Find processes with loaded modules matching name/prefix or hash, including version info";
    registration.Handler = McpToolSearchModules;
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

    // Register list_process_modules_by_signature
    registration.Name = "list_process_modules_by_signature";
    registration.Description = "Find processes with modules matching PE hash or company name (hash calculation is cached)";
    registration.Handler = McpToolListProcessModulesBySignature;
    McpServerRegisterTool(&registration);
}
