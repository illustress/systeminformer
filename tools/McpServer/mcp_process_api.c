/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <procprv.h>

#include "mcp_process_api.h"

NTSTATUS McpListProcesses(
    _Out_ PMCP_PROCESS_LIST ProcessList
    )
{
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    ULONG i;

    memset(ProcessList, 0, sizeof(MCP_PROCESS_LIST));

    // Step 1: Enumerate processes using System Informer SDK
    PhEnumProcessItems(&processItems, &numberOfProcessItems);

    if (numberOfProcessItems == 0)
        return STATUS_SUCCESS;

    // Step 1: Allocate array with overflow protection
    if (numberOfProcessItems > (ULONG_MAX / sizeof(MCP_PROCESS_INFO)))
    {
        // Clean up enumerated process items.
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        PhFree(processItems);
        return STATUS_INTEGER_OVERFLOW;
    }

    ProcessList->Processes = PhAllocate(numberOfProcessItems * sizeof(MCP_PROCESS_INFO));
    if (!ProcessList->Processes)
    {
        // Clean up enumerated process items.
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        PhFree(processItems);
        return STATUS_NO_MEMORY;
    }
    ProcessList->Count = numberOfProcessItems;

    // Step 2: Convert each process item to neutral structure.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        PPH_PROCESS_ITEM processItem = processItems[i];
        PMCP_PROCESS_INFO info = &ProcessList->Processes[i];

        memset(info, 0, sizeof(MCP_PROCESS_INFO));

        info->ProcessId = processItem->ProcessId;
        info->ParentProcessId = processItem->ParentProcessId;
        if (processItem->ProcessName)
            PhReferenceObject(processItem->ProcessName);
        info->ProcessName = processItem->ProcessName;
        if (processItem->FileName)
            PhReferenceObject(processItem->FileName);
        info->FileName = processItem->FileName;
        if (processItem->CommandLine)
            PhReferenceObject(processItem->CommandLine);
        info->CommandLine = processItem->CommandLine;
        info->SessionId = processItem->SessionId;
        info->CreateTime = processItem->CreateTime;
        if (processItem->UserName)
            PhReferenceObject(processItem->UserName);
        info->UserName = processItem->UserName;
        info->IsElevated = !!processItem->IsElevated;
        info->IsDotNet = !!processItem->IsDotNet;
        info->IsWow64 = !!processItem->IsWow64Process;
        info->IsProtected = !!processItem->IsProtectedProcess;
        info->PriorityClass = processItem->PriorityClass;
        info->CpuUsage = processItem->CpuUsage;
        info->WorkingSetSize = processItem->VmCounters.WorkingSetSize;
        info->PrivateBytes = processItem->VmCounters.PrivateUsage;
        info->NumberOfThreads = processItem->NumberOfThreads;
        info->NumberOfHandles = processItem->NumberOfHandles;

        // Step 3: Dereference the process item (we've copied what we need).
        PhDereferenceObject(processItem);
    }

    PhFree(processItems);

    return STATUS_SUCCESS;
}

NTSTATUS McpGetProcessDetails(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_PROCESS_INFO ProcessInfo
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM processItem = NULL;

    memset(ProcessInfo, 0, sizeof(MCP_PROCESS_INFO));

    // Step 1: Get process item from System Informer.
    processItem = PhReferenceProcessItem(ProcessId);
    if (!processItem)
        return STATUS_NOT_FOUND;

    // Step 2: Copy process information to neutral structure.
    ProcessInfo->ProcessId = processItem->ProcessId;
    ProcessInfo->ParentProcessId = processItem->ParentProcessId;
    if (processItem->ProcessName)
        PhReferenceObject(processItem->ProcessName);
    ProcessInfo->ProcessName = processItem->ProcessName;
    if (processItem->FileName)
        PhReferenceObject(processItem->FileName);
    ProcessInfo->FileName = processItem->FileName;
    if (processItem->CommandLine)
        PhReferenceObject(processItem->CommandLine);
    ProcessInfo->CommandLine = processItem->CommandLine;
    ProcessInfo->SessionId = processItem->SessionId;
    ProcessInfo->CreateTime = processItem->CreateTime;
    if (processItem->UserName)
        PhReferenceObject(processItem->UserName);
    ProcessInfo->UserName = processItem->UserName;
    ProcessInfo->IsElevated = !!processItem->IsElevated;
    ProcessInfo->IsDotNet = !!processItem->IsDotNet;
    ProcessInfo->IsWow64 = !!processItem->IsWow64Process;
    ProcessInfo->IsProtected = !!processItem->IsProtectedProcess;
    ProcessInfo->PriorityClass = processItem->PriorityClass;
    ProcessInfo->CpuUsage = processItem->CpuUsage;
    ProcessInfo->WorkingSetSize = processItem->VmCounters.WorkingSetSize;
    ProcessInfo->PrivateBytes = processItem->VmCounters.PrivateUsage;
    ProcessInfo->NumberOfThreads = processItem->NumberOfThreads;
    ProcessInfo->NumberOfHandles = processItem->NumberOfHandles;

    PhDereferenceObject(processItem);

    return STATUS_SUCCESS;
}

VOID McpFreeProcessList(
    _In_ PMCP_PROCESS_LIST ProcessList
    )
{
    ULONG i;

    if (!ProcessList || !ProcessList->Processes)
        return;

    for (i = 0; i < ProcessList->Count; i++)
    {
        McpFreeProcessInfo(&ProcessList->Processes[i]);
    }

    PhFree(ProcessList->Processes);
    ProcessList->Processes = NULL;
    ProcessList->Count = 0;
}

VOID McpFreeProcessInfo(
    _In_ PMCP_PROCESS_INFO ProcessInfo
    )
{
    if (!ProcessInfo)
        return;

    if (ProcessInfo->ProcessName)
        PhDereferenceObject(ProcessInfo->ProcessName);
    if (ProcessInfo->FileName)
        PhDereferenceObject(ProcessInfo->FileName);
    if (ProcessInfo->CommandLine)
        PhDereferenceObject(ProcessInfo->CommandLine);
    if (ProcessInfo->UserName)
        PhDereferenceObject(ProcessInfo->UserName);
}

