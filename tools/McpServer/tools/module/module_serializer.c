/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>

#include "mcp_process_api.h"
#include "module_serializer.h"
#include "../common/common_serializer.h"

PVOID McpSerializeModuleList(
    _In_ PMCP_MODULE_LIST ModuleList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ModuleList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ModuleList->Count; i++)
    {
        PVOID moduleJson;
        PMCP_MODULE_INFO moduleInfo = &ModuleList->Modules[i];
        PPH_STRING baseAddressString = NULL;
        PPH_STRING entryPointString = NULL;

        moduleJson = PhCreateJsonObject();
        if (!moduleJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Format base address as hex string
        if (moduleInfo->BaseAddress)
        {
            baseAddressString = McpFormatPointer(moduleInfo->BaseAddress);
            if (baseAddressString)
            {
                if (!McpAddUtf16JsonField(moduleJson, "baseAddress", baseAddressString))
                {
                    PhDereferenceObject(baseAddressString);
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }
                PhDereferenceObject(baseAddressString);
            }
            else
            {
                PhAddJsonObject(moduleJson, "baseAddress", "");
            }
        }
        else
        {
            PhAddJsonObject(moduleJson, "baseAddress", "");
        }

        PhAddJsonObjectUInt64(moduleJson, "size", moduleInfo->Size);

        if (!McpAddUtf16JsonField(moduleJson, "fileName", moduleInfo->FileName))
        {
            PhFreeJsonObject(moduleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(moduleJson, "baseName", moduleInfo->BaseName))
        {
            PhFreeJsonObject(moduleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(moduleJson, "loadCount", moduleInfo->LoadCount);

        // Format entry point as hex string
        if (moduleInfo->EntryPoint)
        {
            entryPointString = McpFormatPointer(moduleInfo->EntryPoint);
            if (entryPointString)
            {
                if (!McpAddUtf16JsonField(moduleJson, "entryPoint", entryPointString))
                {
                    PhDereferenceObject(entryPointString);
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }
                PhDereferenceObject(entryPointString);
            }
            else
            {
                PhAddJsonObject(moduleJson, "entryPoint", "");
            }
        }
        else
        {
            PhAddJsonObject(moduleJson, "entryPoint", "");
        }

        PhAddJsonArrayObject(jsonArray, moduleJson);
    }

    return jsonArray;
}

PVOID McpSerializeModuleSearchResult(
    _In_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!SearchResult)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < SearchResult->Count; i++)
    {
        PVOID matchJson;
        PMCP_MODULE_SEARCH_MATCH match = &SearchResult->Matches[i];
        PVOID moduleJson;
        PPH_STRING baseAddressString = NULL;
        PPH_STRING entryPointString = NULL;

        matchJson = PhCreateJsonObject();
        if (!matchJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(matchJson, "processId", HandleToUlong(match->ProcessId));

        if (!McpAddUtf16JsonField(matchJson, "processName", match->ProcessName))
        {
            PhFreeJsonObject(matchJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(matchJson, "versionInfo", match->VersionInfo))
        {
            PhFreeJsonObject(matchJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(matchJson, "companyName", match->CompanyName))
        {
            PhFreeJsonObject(matchJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Serialize module info
        if (match->ModuleInfo)
        {
            moduleJson = PhCreateJsonObject();
            if (moduleJson)
            {
                // Format base address as hex string
                if (match->ModuleInfo->BaseAddress)
                {
                    baseAddressString = McpFormatPointer(match->ModuleInfo->BaseAddress);
                    if (baseAddressString)
                    {
                        if (!McpAddUtf16JsonField(moduleJson, "baseAddress", baseAddressString))
                        {
                            PhDereferenceObject(baseAddressString);
                            PhFreeJsonObject(moduleJson);
                            PhFreeJsonObject(matchJson);
                            PhFreeJsonObject(jsonArray);
                            return NULL;
                        }
                        PhDereferenceObject(baseAddressString);
                    }
                    else
                    {
                        PhAddJsonObject(moduleJson, "baseAddress", "");
                    }
                }
                else
                {
                    PhAddJsonObject(moduleJson, "baseAddress", "");
                }

                PhAddJsonObjectUInt64(moduleJson, "size", match->ModuleInfo->Size);
                PhAddJsonObjectUInt64(moduleJson, "loadCount", match->ModuleInfo->LoadCount);

                if (!McpAddUtf16JsonField(moduleJson, "fileName", match->ModuleInfo->FileName))
                {
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(matchJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }

                if (!McpAddUtf16JsonField(moduleJson, "baseName", match->ModuleInfo->BaseName))
                {
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(matchJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }

                // Format entry point as hex string
                if (match->ModuleInfo->EntryPoint)
                {
                    entryPointString = McpFormatPointer(match->ModuleInfo->EntryPoint);
                    if (entryPointString)
                    {
                        if (!McpAddUtf16JsonField(moduleJson, "entryPoint", entryPointString))
                        {
                            PhDereferenceObject(entryPointString);
                            PhFreeJsonObject(moduleJson);
                            PhFreeJsonObject(matchJson);
                            PhFreeJsonObject(jsonArray);
                            return NULL;
                        }
                        PhDereferenceObject(entryPointString);
                    }
                    else
                    {
                        PhAddJsonObject(moduleJson, "entryPoint", "");
                    }
                }
                else
                {
                    PhAddJsonObject(moduleJson, "entryPoint", "");
                }

                PhAddJsonObjectValue(matchJson, "moduleInfo", moduleJson);
            }
        }

        PhAddJsonArrayObject(jsonArray, matchJson);
    }

    return jsonArray;
}

PVOID McpSerializeModuleExportList(
    _In_ PMCP_MODULE_EXPORT_LIST ExportList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ExportList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ExportList->Count; i++)
    {
        PVOID exportJson;
        PMCP_MODULE_EXPORT_INFO exportInfo = &ExportList->Exports[i];
        PPH_STRING addressString = NULL;

        exportJson = PhCreateJsonObject();
        if (!exportJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(exportJson, "ordinal", exportInfo->Ordinal);

        if (exportInfo->Name)
        {
            if (!McpAddUtf16JsonField(exportJson, "name", exportInfo->Name))
            {
                PhDereferenceObject(exportJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(exportJson, "name", NULL);
        }

        addressString = McpFormatPointer(exportInfo->Address);
        if (addressString)
        {
            if (!McpAddUtf16JsonField(exportJson, "address", addressString))
            {
                PhDereferenceObject(addressString);
                PhFreeJsonObject(exportJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
            PhDereferenceObject(addressString);
        }
        else
        {
            PhAddJsonObject(exportJson, "address", "");
        }

        if (exportInfo->ForwardedName)
        {
            if (!McpAddUtf16JsonField(exportJson, "forwardedName", exportInfo->ForwardedName))
            {
                PhDereferenceObject(exportJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(exportJson, "forwardedName", NULL);
        }

        PhAddJsonArrayObject(jsonArray, exportJson);
    }

    return jsonArray;
}

PVOID McpSerializeModuleImportList(
    _In_ PMCP_MODULE_IMPORT_LIST ImportList
    )
{
    PVOID jsonObject;
    PVOID jsonArray;
    ULONG i;

    if (!ImportList)
        return NULL;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        PhFreeJsonObject(jsonObject);
        return NULL;
    }

    for (i = 0; i < ImportList->Count; i++)
    {
        PVOID dllJson;
        PMCP_MODULE_IMPORT_DLL_INFO dllInfo = &ImportList->ImportDlls[i];
        PVOID entriesArray;
        ULONG j;

        dllJson = PhCreateJsonObject();
        if (!dllJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (dllInfo->DllName)
        {
            if (!McpAddUtf16JsonField(dllJson, "dllName", dllInfo->DllName))
            {
                PhDereferenceObject(dllJson);
                PhFreeJsonObject(jsonArray);
                PhFreeJsonObject(jsonObject);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(dllJson, "dllName", "");
        }

        entriesArray = PhCreateJsonArray();
        if (entriesArray)
        {
            for (j = 0; j < dllInfo->EntryCount; j++)
            {
                PVOID entryJson;
                PMCP_MODULE_IMPORT_ENTRY_INFO entry = &dllInfo->Entries[j];

                entryJson = PhCreateJsonObject();
                if (entryJson)
                {
                    if (entry->Name)
                    {
                        if (!McpAddUtf16JsonField(entryJson, "name", entry->Name))
                        {
                            PhDereferenceObject(entryJson);
                            PhFreeJsonObject(entriesArray);
                            PhFreeJsonObject(dllJson);
                            PhFreeJsonObject(jsonArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(entryJson, "name", NULL);
                    }

                    PhAddJsonObjectUInt64(entryJson, "ordinal", entry->Ordinal);
                    PhAddJsonObjectUInt64(entryJson, "hint", entry->Hint);

                    PhAddJsonArrayObject(entriesArray, entryJson);
                }
            }
        }

        PhAddJsonObjectValue(dllJson, "entries", entriesArray);
        PhAddJsonArrayObject(jsonArray, dllJson);
    }

    PhAddJsonObjectValue(jsonObject, "importDlls", jsonArray);
    return jsonObject;
}
