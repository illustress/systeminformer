/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <memprv.h>

#include "../../mcp_process_api.h"
#include "memory_api.h"

NTSTATUS McpListMemoryRegions(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MEMORY_LIST MemoryList
    )
{
    NTSTATUS status;
    PH_MEMORY_ITEM_LIST memoryItemList;
    PLIST_ENTRY listEntry;
    ULONG regionCount = 0;
    PMCP_MEMORY_REGION_INFO regions = NULL;

    memset(MemoryList, 0, sizeof(MCP_MEMORY_LIST));
    memset(&memoryItemList, 0, sizeof(memoryItemList));

    // Step 1: Query memory item list with flags for region type and working set counters.
    status = PhQueryMemoryItemList(
        ProcessId,
        PH_QUERY_MEMORY_REGION_TYPE | PH_QUERY_MEMORY_WS_COUNTERS,
        &memoryItemList
        );

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Count memory regions.
    listEntry = memoryItemList.ListHead.Flink;
    while (listEntry != &memoryItemList.ListHead)
    {
        regionCount++;
        listEntry = listEntry->Flink;
    }

    if (regionCount == 0)
    {

        PhDeleteMemoryItemList(&memoryItemList);
        return STATUS_SUCCESS;
    }

    // Step 3: Allocate region array.
    regions = PhAllocate(regionCount * sizeof(MCP_MEMORY_REGION_INFO));
    if (!regions)
    {
        PhDeleteMemoryItemList(&memoryItemList);
        return STATUS_NO_MEMORY;
    }

    // Step 4: Copy memory region information.
    {
        ULONG i = 0;
        listEntry = memoryItemList.ListHead.Flink;
        while (listEntry != &memoryItemList.ListHead && i < regionCount)
        {
            PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
            PMCP_MEMORY_REGION_INFO regionInfo = &regions[i];

            memset(regionInfo, 0, sizeof(MCP_MEMORY_REGION_INFO));

            regionInfo->BaseAddress = memoryItem->BaseAddress;
            regionInfo->Size = memoryItem->RegionSize;
            regionInfo->Type = memoryItem->Type;
            regionInfo->Protection = memoryItem->Protect;
            regionInfo->State = memoryItem->State;
            regionInfo->WorkingSetSize = memoryItem->TotalWorkingSetPages * PAGE_SIZE;

            i++;
            listEntry = listEntry->Flink;
        }
    }

    PhDeleteMemoryItemList(&memoryItemList);

    // Step 5: Success - assign to output.
    MemoryList->Regions = regions;
    MemoryList->Count = regionCount;

    return STATUS_SUCCESS;
}

VOID McpFreeMemoryList(
    _Inout_ PMCP_MEMORY_LIST MemoryList
    )
{
    if (!MemoryList || !MemoryList->Regions)
        return;

    PhFree(MemoryList->Regions);
    MemoryList->Regions = NULL;
    MemoryList->Count = 0;
}

NTSTATUS McpQueryProcessMemory(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_ ULONGLONG Size,
    _Out_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PUCHAR buffer = NULL;
    SIZE_T bytesRead = 0;
    ULONG i;
    PPH_STRING hexDump = NULL;
    PPH_STRING asciiDump = NULL;
    const ULONGLONG MAX_MEMORY_QUERY_SIZE = 64 * 1024; // 64KB limit

    memset(MemoryResult, 0, sizeof(MCP_MEMORY_QUERY_RESULT));

    // Step 1: Enforce size limit.
    if (Size > MAX_MEMORY_QUERY_SIZE)
        return STATUS_INVALID_PARAMETER;

    if (Size == 0)
        return STATUS_INVALID_PARAMETER;

    // Step 2: Open process with VM_READ access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        MemoryResult->IsReadable = FALSE;
        return status;
    }

    // Step 3: Allocate buffer and read memory.
    buffer = PhAllocate((SIZE_T)Size);
    if (!buffer)
    {
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }

    status = PhReadVirtualMemory(
        processHandle,
        BaseAddress,
        buffer,
        (SIZE_T)Size,
        &bytesRead
        );

    if (!NT_SUCCESS(status))
    {
        MemoryResult->IsReadable = FALSE;
        PhFree(buffer);
        NtClose(processHandle);
        return status;
    }

    MemoryResult->IsReadable = TRUE;
    MemoryResult->BaseAddress = BaseAddress;
    MemoryResult->Size = bytesRead;

    // Step 4: Generate hex dump (16 bytes per line).
    {
        PPH_STRING hexLine = NULL;
        PPH_STRING hexAccumulator = NULL;
        ULONG lines = (ULONG)((bytesRead + 15) / 16);

        for (i = 0; i < lines; i++)
        {
            ULONG j;
            ULONG lineSize = (ULONG)min(16, bytesRead - (i * 16));
            PPH_STRING hexPart = NULL;
            PPH_STRING asciiPart = NULL;

            // Hex part.
            {
                PPH_STRING hexBytes = NULL;
                for (j = 0; j < lineSize; j++)
                {
                    PPH_STRING byteStr = PhFormatString(L"%02X ", buffer[i * 16 + j]);
                    if (hexBytes)
                    {
                        PPH_STRING temp = PhConcatStringRef2(&hexBytes->sr, &byteStr->sr);
                        PhDereferenceObject(hexBytes);
                        PhDereferenceObject(byteStr);
                        hexBytes = temp;
                    }
                    else
                    {
                        hexBytes = byteStr;
                    }
                }
                // Pad to 16 bytes if needed.
                while (j < 16)
                {
                    PPH_STRING padStr = PhCreateString(L"   ");
                    PPH_STRING temp = PhConcatStringRef2(&hexBytes->sr, &padStr->sr);
                    PhDereferenceObject(hexBytes);
                    PhDereferenceObject(padStr);
                    hexBytes = temp;
                    j++;
                }
                hexPart = hexBytes;
            }

            // ASCII part.
            {
                PWCHAR asciiChars = PhAllocate((lineSize + 1) * sizeof(WCHAR));
                if (asciiChars)
                {
                    for (j = 0; j < lineSize; j++)
                    {
                        UCHAR ch = buffer[i * 16 + j];
                        asciiChars[j] = (ch >= 32 && ch < 127) ? (WCHAR)ch : L'.';
                    }
                    asciiChars[lineSize] = UNICODE_NULL;
                    asciiPart = PhCreateString(asciiChars);
                    PhFree(asciiChars);
                }
            }

            // Combine hex and ASCII.
            {
                PPH_STRING line = NULL;
                if (hexPart && asciiPart)
                {
                    line = PhFormatString(L"%s  %s\r\n", PhGetString(hexPart), PhGetString(asciiPart));
                }
                else if (hexPart)
                {
                    line = PhFormatString(L"%s\r\n", PhGetString(hexPart));
                }

                if (line)
                {
                    if (hexAccumulator)
                    {
                        PPH_STRING temp = PhConcatStringRef2(&hexAccumulator->sr, &line->sr);
                        PhDereferenceObject(hexAccumulator);
                        PhDereferenceObject(line);
                        hexAccumulator = temp;
                    }
                    else
                    {
                        hexAccumulator = line;
                    }
                }

                if (hexPart)
                    PhDereferenceObject(hexPart);
                if (asciiPart)
                    PhDereferenceObject(asciiPart);
            }
        }

        hexDump = hexAccumulator;
    }

    // Step 5: Generate ASCII dump.
    {
        PWCHAR asciiChars = PhAllocate((bytesRead + 1) * sizeof(WCHAR));
        if (asciiChars)
        {
            for (i = 0; i < bytesRead; i++)
            {
                UCHAR ch = buffer[i];
                asciiChars[i] = (ch >= 32 && ch < 127) ? (WCHAR)ch : L'.';
            }
            asciiChars[bytesRead] = UNICODE_NULL;
            asciiDump = PhCreateString(asciiChars);
            PhFree(asciiChars);
        }
    }

    PhFree(buffer);
    NtClose(processHandle);

    MemoryResult->HexDump = hexDump;
    MemoryResult->AsciiDump = asciiDump;

    return STATUS_SUCCESS;
}

VOID McpFreeMemoryQueryResult(
    _Inout_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    )
{
    if (!MemoryResult)
        return;

    if (MemoryResult->HexDump)
        PhDereferenceObject(MemoryResult->HexDump);
    if (MemoryResult->AsciiDump)
        PhDereferenceObject(MemoryResult->AsciiDump);

    memset(MemoryResult, 0, sizeof(MCP_MEMORY_QUERY_RESULT));
}

NTSTATUS McpQueryMemoryUsage(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeTopRegions,
    _In_ ULONG TopRegionCount, // max 50 enforced in handler
    _In_ ULONGLONG MinRegionSize, // min 64KB enforced in handler
    _Out_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PPH_PROCESS_ITEM processItem = NULL;
    PH_PROCESS_WS_COUNTERS wsCounters;
    PROCESS_JOB_MEMORY_INFO appMemoryInfo;
    PMCP_MEMORY_REGION_USAGE_INFO topRegions = NULL;
    ULONG topRegionCount = 0;
    PH_MEMORY_ITEM_LIST memoryItemList;
    PLIST_ENTRY listEntry;
    PMCP_MEMORY_REGION_USAGE_INFO regionArray = NULL;
    ULONG regionArrayCount = 0;
    ULONG regionArrayCapacity = 0;

    memset(MemoryUsage, 0, sizeof(MCP_MEMORY_USAGE_INFO));
    memset(&wsCounters, 0, sizeof(wsCounters));
    memset(&appMemoryInfo, 0, sizeof(appMemoryInfo));
    memset(&memoryItemList, 0, sizeof(memoryItemList));

    // Step 1: Open process with PROCESS_QUERY_INFORMATION.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Get working set information using PhGetProcessWsCounters.
    status = PhGetProcessWsCounters(processHandle, &wsCounters);
    if (NT_SUCCESS(status))
    {
        MemoryUsage->PrivatePages = wsCounters.NumberOfPrivatePages;
        MemoryUsage->ShareablePages = wsCounters.NumberOfShareablePages;
        MemoryUsage->SharedPages = wsCounters.NumberOfSharedPages;
        MemoryUsage->PrivatePagesSize = wsCounters.NumberOfPrivatePages * PAGE_SIZE;
        MemoryUsage->ShareablePagesSize = wsCounters.NumberOfShareablePages * PAGE_SIZE;
        MemoryUsage->SharedPagesSize = wsCounters.NumberOfSharedPages * PAGE_SIZE;
    }

    // Step 3: Get commit usage using PhGetProcessAppMemoryInformation (if available).
    status = PhGetProcessAppMemoryInformation(processHandle, &appMemoryInfo);
    if (NT_SUCCESS(status))
    {
        MemoryUsage->PrivateCommitUsage = appMemoryInfo.PrivateCommitUsage;
        MemoryUsage->SharedCommitUsage = appMemoryInfo.SharedCommitUsage;
    }

    // Step 4: Get VM counters from PH_PROCESS_ITEM.
    processItem = PhReferenceProcessItem(ProcessId);
    if (processItem)
    {
        MemoryUsage->WorkingSetSize = processItem->VmCounters.WorkingSetSize;
        MemoryUsage->PeakWorkingSetSize = processItem->VmCounters.PeakWorkingSetSize;
        PhDereferenceObject(processItem);
    }

    // Step 5: If includeTopRegions is true, enumerate and sort regions.
    if (IncludeTopRegions && TopRegionCount > 0)
    {
        // Enumerate memory regions using PhQueryMemoryItemList.
        status = PhQueryMemoryItemList(
            ProcessId,
            PH_QUERY_MEMORY_REGION_TYPE,
            &memoryItemList
            );
        if (NT_SUCCESS(status))
        {
            // Step 6: First pass - count regions that meet minimum size requirement.
            listEntry = memoryItemList.ListHead.Flink;
            while (listEntry != &memoryItemList.ListHead)
            {
                PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
                if (memoryItem->RegionSize >= MinRegionSize)
                {
                    regionArrayCount++;
                }
                listEntry = listEntry->Flink;
            }

            // Step 7: Allocate array for all qualifying regions.
            if (regionArrayCount > 0)
            {
                regionArray = PhAllocate(regionArrayCount * sizeof(MCP_MEMORY_REGION_USAGE_INFO));
                if (regionArray)
                {
                    // Step 8: Collect all qualifying regions.
                    ULONG collectedCount = 0;
                    listEntry = memoryItemList.ListHead.Flink;
                    while (listEntry != &memoryItemList.ListHead)
                    {
                        PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);

                        // Filter by minimum size.
                        if (memoryItem->RegionSize >= MinRegionSize)
                        {
                            regionArray[collectedCount].BaseAddress = memoryItem->BaseAddress;
                            regionArray[collectedCount].Size = memoryItem->RegionSize;
                            regionArray[collectedCount].Type = memoryItem->Type;
                            regionArray[collectedCount].Protection = memoryItem->Protect;
                            collectedCount++;
                        }

                        listEntry = listEntry->Flink;
                    }

                    // Step 9: Sort by size (descending) - simple bubble sort for small arrays.
                    for (ULONG i = 0; i < collectedCount - 1; i++)
                    {
                        for (ULONG j = 0; j < collectedCount - i - 1; j++)
                        {
                            if (regionArray[j].Size < regionArray[j + 1].Size)
                            {
                                MCP_MEMORY_REGION_USAGE_INFO temp = regionArray[j];
                                regionArray[j] = regionArray[j + 1];
                                regionArray[j + 1] = temp;
                            }
                        }
                    }

                    // Step 10: Take top N regions (already sorted, just limit count).
                    topRegionCount = min(collectedCount, TopRegionCount);
                    if (topRegionCount > 0)
                    {
                        topRegions = PhAllocate(topRegionCount * sizeof(MCP_MEMORY_REGION_USAGE_INFO));
                        if (topRegions)
                        {
                            memcpy(topRegions, regionArray, topRegionCount * sizeof(MCP_MEMORY_REGION_USAGE_INFO));
                        }
                        else
                        {
                            topRegionCount = 0;
                        }
                    }
                }
            }

            PhDeleteMemoryItemList(&memoryItemList);
        }

        if (regionArray)
            PhFree(regionArray);
    }

    MemoryUsage->TopRegions = topRegions;
    MemoryUsage->TopRegionCount = topRegionCount;

    NtClose(processHandle);

    return STATUS_SUCCESS;
}

VOID McpFreeMemoryUsageInfo(
    _Inout_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    )
{
    if (!MemoryUsage)
        return;

    if (MemoryUsage->TopRegions)
    {
        PhFree(MemoryUsage->TopRegions);
        MemoryUsage->TopRegions = NULL;
    }

    MemoryUsage->TopRegionCount = 0;
    memset(MemoryUsage, 0, sizeof(MCP_MEMORY_USAGE_INFO));
}
