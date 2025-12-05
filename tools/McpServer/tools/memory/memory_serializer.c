/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>

#include "../../mcp_process_api.h"
#include "memory_serializer.h"
#include "../common/common_serializer.h"

PVOID McpSerializeMemoryList(
    _In_ PMCP_MEMORY_LIST MemoryList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!MemoryList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < MemoryList->Count; i++)
    {
        PVOID memoryJson;
        PMCP_MEMORY_REGION_INFO regionInfo = &MemoryList->Regions[i];
        PPH_STRING baseAddressString = NULL;

        memoryJson = PhCreateJsonObject();
        if (!memoryJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Format base address as hex string
        if (regionInfo->BaseAddress)
        {
            baseAddressString = McpFormatPointer(regionInfo->BaseAddress);
            if (baseAddressString)
            {
                if (!McpAddUtf16JsonField(memoryJson, "baseAddress", baseAddressString))
                {
                    PhDereferenceObject(baseAddressString);
                    PhFreeJsonObject(memoryJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }
                PhDereferenceObject(baseAddressString);
            }
            else
            {
                PhAddJsonObject(memoryJson, "baseAddress", "");
            }
        }
        else
        {
            PhAddJsonObject(memoryJson, "baseAddress", "");
        }

        PhAddJsonObjectUInt64(memoryJson, "size", regionInfo->Size);
        PhAddJsonObjectUInt64(memoryJson, "type", regionInfo->Type);
        PhAddJsonObjectUInt64(memoryJson, "protection", regionInfo->Protection);
        PhAddJsonObjectUInt64(memoryJson, "state", regionInfo->State);
        PhAddJsonObjectUInt64(memoryJson, "workingSetSize", regionInfo->WorkingSetSize);

        PhAddJsonArrayObject(jsonArray, memoryJson);
    }

    return jsonArray;
}

PVOID McpSerializeMemoryQueryResult(
    _In_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    )
{
    PVOID memoryJson;
    PPH_STRING baseAddressString = NULL;

    if (!MemoryResult)
        return NULL;

    memoryJson = PhCreateJsonObject();
    if (!memoryJson)
        return NULL;

    // Format base address as hex string
    if (MemoryResult->BaseAddress)
    {
        baseAddressString = McpFormatPointer(MemoryResult->BaseAddress);
        if (baseAddressString)
        {
            if (!McpAddUtf16JsonField(memoryJson, "baseAddress", baseAddressString))
            {
                PhDereferenceObject(baseAddressString);
                PhFreeJsonObject(memoryJson);
                return NULL;
            }
            PhDereferenceObject(baseAddressString);
        }
        else
        {
            PhAddJsonObject(memoryJson, "baseAddress", "");
        }
    }
    else
    {
        PhAddJsonObject(memoryJson, "baseAddress", "");
    }

    PhAddJsonObjectUInt64(memoryJson, "size", MemoryResult->Size);
    PhAddJsonObjectUInt64(memoryJson, "isReadable", MemoryResult->IsReadable ? 1 : 0);

    if (!McpAddUtf16JsonField(memoryJson, "hexDump", MemoryResult->HexDump))
    {
        PhFreeJsonObject(memoryJson);
        return NULL;
    }

    if (!McpAddUtf16JsonField(memoryJson, "asciiDump", MemoryResult->AsciiDump))
    {
        PhFreeJsonObject(memoryJson);
        return NULL;
    }

    return memoryJson;
}

PVOID McpSerializeMemoryUsageInfo(
    _In_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    )
{
    PVOID jsonObject;
    ULONG i;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    PhAddJsonObjectUInt64(jsonObject, "workingSetSize", MemoryUsage->WorkingSetSize);
    PhAddJsonObjectUInt64(jsonObject, "peakWorkingSetSize", MemoryUsage->PeakWorkingSetSize);
    PhAddJsonObjectUInt64(jsonObject, "privatePages", MemoryUsage->PrivatePages);
    PhAddJsonObjectUInt64(jsonObject, "shareablePages", MemoryUsage->ShareablePages);
    PhAddJsonObjectUInt64(jsonObject, "sharedPages", MemoryUsage->SharedPages);
    PhAddJsonObjectUInt64(jsonObject, "privatePagesSize", MemoryUsage->PrivatePagesSize);
    PhAddJsonObjectUInt64(jsonObject, "shareablePagesSize", MemoryUsage->ShareablePagesSize);
    PhAddJsonObjectUInt64(jsonObject, "sharedPagesSize", MemoryUsage->SharedPagesSize);
    PhAddJsonObjectUInt64(jsonObject, "privateCommitUsage", MemoryUsage->PrivateCommitUsage);
    PhAddJsonObjectUInt64(jsonObject, "sharedCommitUsage", MemoryUsage->SharedCommitUsage);

    if (MemoryUsage->TopRegions && MemoryUsage->TopRegionCount > 0)
    {
        PVOID regionsArray = PhCreateJsonArray();
        if (regionsArray)
        {
            for (i = 0; i < MemoryUsage->TopRegionCount; i++)
            {
                PMCP_MEMORY_REGION_USAGE_INFO region = &MemoryUsage->TopRegions[i];
                PVOID regionJson = PhCreateJsonObject();
                if (regionJson)
                {
                    PPH_STRING addressString = McpFormatPointer(region->BaseAddress);
                    if (addressString)
                    {
                        if (!McpAddUtf16JsonField(regionJson, "baseAddress", addressString))
                        {
                            PhDereferenceObject(addressString);
                            PhDereferenceObject(regionJson);
                            continue;
                        }
                        PhDereferenceObject(addressString);
                    }
                    else
                    {
                        PhAddJsonObject(regionJson, "baseAddress", "");
                    }

                    PhAddJsonObjectUInt64(regionJson, "size", region->Size);
                    PhAddJsonObjectUInt64(regionJson, "type", region->Type);
                    PhAddJsonObjectUInt64(regionJson, "protection", region->Protection);

                    PhAddJsonArrayObject(regionsArray, regionJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "topRegions", regionsArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "topRegions", NULL);
    }

    return jsonObject;
}
