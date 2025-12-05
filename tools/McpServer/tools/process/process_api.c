/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <procprv.h>

#include "../../mcp_process_api.h"
#include "process_api.h"

// Process event cache for monitoring
static MCP_PROCESS_EVENT_CACHE McpProcessEventCache = { 0 };

NTSTATUS McpListProcesses(
    _Out_ PMCP_PROCESS_LIST ProcessList
    )
{
    PVOID processes = NULL;
    PSYSTEM_PROCESS_INFORMATION process = NULL;
    NTSTATUS status;
    ULONG processCount = 0;
    ULONG i = 0;
    HANDLE processHandle = NULL;
    PPH_STRING fileName = NULL;
    PPH_STRING commandLine = NULL;
    PPH_STRING userName = NULL;
    BOOLEAN isElevated = FALSE;
    BOOLEAN isWow64 = FALSE;
    BOOLEAN isProtected = FALSE;
    ULONG priorityClass = 0;

    memset(ProcessList, 0, sizeof(MCP_PROCESS_LIST));

    // Step 1: Enumerate processes directly using PhEnumProcesses (no provider needed)
    status = PhEnumProcesses(&processes);
    if (!NT_SUCCESS(status))
    {
        return status;
    }

    // Step 2: Count processes first
    process = PH_FIRST_PROCESS(processes);
    while (process)
    {
        processCount++;
        process = PH_NEXT_PROCESS(process);
    }

    if (processCount == 0)
    {
        if (processes)
            PhFree(processes);
        return STATUS_SUCCESS;
    }

    // Step 3: Allocate array with overflow protection
    if (processCount > (ULONG_MAX / sizeof(MCP_PROCESS_INFO)))
    {
        PhFree(processes);
        return STATUS_INTEGER_OVERFLOW;
    }

    ProcessList->Processes = PhAllocate(processCount * sizeof(MCP_PROCESS_INFO));
    if (!ProcessList->Processes)
    {
        PhFree(processes);
        return STATUS_NO_MEMORY;
    }
    ProcessList->Count = processCount;

    // Step 4: Convert each process to neutral structure
    process = PH_FIRST_PROCESS(processes);
    i = 0;
    while (process && i < processCount)
    {
        PMCP_PROCESS_INFO info = &ProcessList->Processes[i];
        memset(info, 0, sizeof(MCP_PROCESS_INFO));

        // Reset variables for this iteration
        processHandle = NULL;
        fileName = NULL;
        commandLine = NULL;
        userName = NULL;
        isElevated = FALSE;
        isWow64 = FALSE;
        isProtected = FALSE;
        priorityClass = 0;

        // Basic info from SYSTEM_PROCESS_INFORMATION
        info->ProcessId = process->UniqueProcessId;
        info->ParentProcessId = process->InheritedFromUniqueProcessId;
        info->SessionId = process->SessionId;
        info->CreateTime = process->CreateTime;
        info->NumberOfThreads = process->NumberOfThreads;
        info->WorkingSetSize = process->WorkingSetSize;
        info->PrivateBytes = process->PagefileUsage;
        info->PeakWorkingSetSize = process->PeakWorkingSetSize;
        info->PeakPageFileUsage = process->PeakPagefileUsage;
        info->VirtualSize = process->VirtualSize;
        info->PageFileUsage = process->PagefileUsage;
        info->PageFaultCount = process->PageFaultCount;
        info->ReadOperationCount = process->ReadOperationCount.QuadPart;
        info->WriteOperationCount = process->WriteOperationCount.QuadPart;
        info->ReadTransferCount = process->ReadTransferCount.QuadPart;
        info->WriteTransferCount = process->WriteTransferCount.QuadPart;

        // Process name from ImageName
        if (process->ImageName.Buffer && process->ImageName.Length > 0)
        {
            info->ProcessName = PhCreateStringFromUnicodeString(&process->ImageName);
        }

        // Get file name (optional - may fail for some processes)
        if (PH_IS_REAL_PROCESS_ID(process->UniqueProcessId))
        {
            if (NT_SUCCESS(PhGetProcessImageFileNameByProcessId(process->UniqueProcessId, &fileName)))
            {
                info->FileName = fileName;
                fileName = NULL; // Ownership transferred
            }
        }

        // Try to get additional info by opening the process (optional)
        if (PH_IS_REAL_PROCESS_ID(process->UniqueProcessId))
        {
            HANDLE tokenHandle = NULL;
            PS_PROTECTION protection = { 0 };

            // Try to open with limited access first (faster, works for more processes)
            if (NT_SUCCESS(PhOpenProcess(&processHandle, PROCESS_QUERY_LIMITED_INFORMATION, process->UniqueProcessId)))
            {
                // Get command line (optional)
                if (NT_SUCCESS(PhGetProcessCommandLine(processHandle, &commandLine)))
                {
                    info->CommandLine = commandLine;
                    commandLine = NULL; // Ownership transferred
                }

                // Get WOW64 status
                if (NT_SUCCESS(PhGetProcessIsWow64(processHandle, &isWow64)))
                {
                    info->IsWow64 = isWow64;
                }

                // Get priority class
                if (NT_SUCCESS(PhGetProcessPriorityClass(processHandle, &priorityClass)))
                {
                    info->PriorityClass = priorityClass;
                }

                // Get protection status
                if (NT_SUCCESS(PhGetProcessProtection(processHandle, &protection)))
                {
                    info->IsProtected = (protection.Type != 0);
                }

                // Get user name and elevation from token
                if (NT_SUCCESS(PhOpenProcessToken(processHandle, TOKEN_QUERY, &tokenHandle)))
                {
                    PH_TOKEN_USER tokenUser;

                    // Get user name
                    if (NT_SUCCESS(PhGetTokenUser(tokenHandle, &tokenUser)))
                    {
                        userName = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
                        if (userName)
                        {
                            info->UserName = userName;
                            userName = NULL; // Ownership transferred
                        }
                    }

                    // Get elevation status
                    if (NT_SUCCESS(PhGetTokenElevation(tokenHandle, &isElevated)))
                    {
                        info->IsElevated = isElevated;
                    }

                    NtClose(tokenHandle);
                    tokenHandle = NULL;
                }

                NtClose(processHandle);
                processHandle = NULL;
            }
            else
            {
                // Try with full access as fallback (may fail for protected processes)
                if (NT_SUCCESS(PhOpenProcess(&processHandle, PROCESS_QUERY_INFORMATION, process->UniqueProcessId)))
                {
                    if (NT_SUCCESS(PhGetProcessCommandLine(processHandle, &commandLine)))
                    {
                        info->CommandLine = commandLine;
                        commandLine = NULL;
                    }
                    if (NT_SUCCESS(PhGetProcessIsWow64(processHandle, &isWow64)))
                    {
                        info->IsWow64 = isWow64;
                    }
                    if (NT_SUCCESS(PhGetProcessPriorityClass(processHandle, &priorityClass)))
                    {
                        info->PriorityClass = priorityClass;
                    }
                    if (NT_SUCCESS(PhGetProcessProtection(processHandle, &protection)))
                    {
                        info->IsProtected = (protection.Type != 0);
                    }

                    // Get user name and elevation from token
                    if (NT_SUCCESS(PhOpenProcessToken(processHandle, TOKEN_QUERY, &tokenHandle)))
                    {
                        PH_TOKEN_USER tokenUser;

                        if (NT_SUCCESS(PhGetTokenUser(tokenHandle, &tokenUser)))
                        {
                            userName = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
                            if (userName)
                            {
                                info->UserName = userName;
                                userName = NULL;
                            }
                        }

                        if (NT_SUCCESS(PhGetTokenElevation(tokenHandle, &isElevated)))
                        {
                            info->IsElevated = isElevated;
                        }

                        NtClose(tokenHandle);
                        tokenHandle = NULL;
                    }

                    NtClose(processHandle);
                    processHandle = NULL;
                }
            }
        }

        // Note: IsDotNet and CpuUsage require process provider infrastructure
        // These are set to defaults (FALSE and 0.0) for now

        i++;
        process = PH_NEXT_PROCESS(process);
    }

    // Cleanup
    if (processes)
        PhFree(processes);
    if (fileName)
        PhDereferenceObject(fileName);
    if (commandLine)
        PhDereferenceObject(commandLine);
    if (userName)
        PhDereferenceObject(userName);
    if (processHandle)
        NtClose(processHandle);

    return STATUS_SUCCESS;
}

NTSTATUS McpGetProcessDetails(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeEnvironment,
    _Out_ PMCP_PROCESS_INFO ProcessInfo
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM processItem = NULL;
    HANDLE processHandle = NULL;
    PVOID environment = NULL;
    ULONG environmentLength = 0;
    ULONG enumerationKey = 0;
    PH_ENVIRONMENT_VARIABLE variable;
    ULONG envVarCount = 0;
    ULONG envVarCapacity = 0;
    PPH_STRING* envVarArray = NULL;
    ULONG i;

    memset(ProcessInfo, 0, sizeof(MCP_PROCESS_INFO));

    // Step 1: Get process item from System Informer.
    processItem = PhReferenceProcessItem(ProcessId);
    if (!processItem)
        return STATUS_NOT_FOUND;

    // Step 2: Copy basic process information to neutral structure.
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

    // Step 3: Copy enhanced fields from VmCounters and IoCounters.
    ProcessInfo->PeakWorkingSetSize = processItem->VmCounters.PeakWorkingSetSize;
    ProcessInfo->PeakVirtualSize = processItem->VmCounters.PeakVirtualSize;
    ProcessInfo->PeakPageFileUsage = processItem->VmCounters.PeakPagefileUsage;
    ProcessInfo->PageFaultCount = processItem->VmCounters.PageFaultCount;
    ProcessInfo->VirtualSize = processItem->VmCounters.VirtualSize;
    ProcessInfo->PageFileUsage = processItem->VmCounters.PagefileUsage;
    ProcessInfo->ReadOperationCount = processItem->IoCounters.ReadOperationCount;
    ProcessInfo->WriteOperationCount = processItem->IoCounters.WriteOperationCount;
    ProcessInfo->ReadTransferCount = processItem->IoCounters.ReadTransferCount;
    ProcessInfo->WriteTransferCount = processItem->IoCounters.WriteTransferCount;

    // Step 4: Read environment variables if requested (requires PROCESS_VM_READ).
    if (IncludeEnvironment)
    {
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
            ProcessId
            );

        if (NT_SUCCESS(status))
        {
            status = PhGetProcessEnvironment(
                processHandle,
                !!processItem->IsWow64Process,
                &environment,
                &environmentLength
                );

            if (NT_SUCCESS(status) && environment)
            {
                // Step 5: Count environment variables first.
                enumerationKey = 0;
                while (NT_SUCCESS(PhEnumProcessEnvironmentVariables(
                    environment,
                    environmentLength,
                    &enumerationKey,
                    &variable
                    )))
                {
                    envVarCount++;
                }

                // Step 6: Allocate array and populate it.
                if (envVarCount > 0)
                {
                    envVarCapacity = envVarCount + 1; // +1 for NULL terminator
                    envVarArray = PhAllocate(envVarCapacity * sizeof(PPH_STRING));
                    if (envVarArray)
                    {
                        enumerationKey = 0;
                        i = 0;
                        while (i < envVarCount && NT_SUCCESS(PhEnumProcessEnvironmentVariables(
                            environment,
                            environmentLength,
                            &enumerationKey,
                            &variable
                            )))
                        {
                            // Format as "NAME=VALUE"
                            PPH_STRING envVarString = PhFormatString(
                                L"%wZ=%wZ",
                                &variable.Name,
                                &variable.Value
                                );
                            if (envVarString)
                            {
                                envVarArray[i] = envVarString;
                                i++;
                            }
                        }
                        envVarArray[i] = NULL; // NULL terminator
                        ProcessInfo->Environment = envVarArray;
                        ProcessInfo->EnvironmentCount = i;
                    }
                }

                PhFreePage(environment);
            }

            NtClose(processHandle);
        }
    }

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
    ULONG i;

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

    // Free environment variables array if present.
    if (ProcessInfo->Environment)
    {
        for (i = 0; i < ProcessInfo->EnvironmentCount; i++)
        {
            if (ProcessInfo->Environment[i])
                PhDereferenceObject(ProcessInfo->Environment[i]);
        }
        PhFree(ProcessInfo->Environment);
        ProcessInfo->Environment = NULL;
        ProcessInfo->EnvironmentCount = 0;
    }
}

NTSTATUS McpMonitorProcessEvents(
    _In_opt_ PPH_STRING NameFilter,
    _In_opt_ ULONG SessionFilter,
    _In_ BOOLEAN HasSessionFilter, // TRUE if SessionFilter was explicitly provided
    _In_opt_ PPH_STRING* EventTypes,
    _In_ ULONG EventTypeCount,
    _In_ ULONG DurationSeconds,
    _Out_ PMCP_PROCESS_EVENT_LIST EventList
    )
{
    NTSTATUS status;
    MCP_PROCESS_LIST currentSnapshot;
    MCP_PROCESS_LIST previousSnapshot;
    PMCP_PROCESS_EVENT_INFO events = NULL;
    ULONG eventCapacity = 0;
    ULONG eventCount = 0;
    ULONG i, j;
    BOOLEAN wantCreate = FALSE;
    BOOLEAN wantExit = FALSE;
    LARGE_INTEGER startTime;
    LARGE_INTEGER currentTime;
    ULONG elapsedSeconds = 0;

    memset(EventList, 0, sizeof(MCP_PROCESS_EVENT_LIST));

    // Parse event types
    if (EventTypes && EventTypeCount > 0)
    {
        for (i = 0; i < EventTypeCount; i++)
        {
            if (EventTypes[i])
            {
                if (PhEqualStringZ(PhGetString(EventTypes[i]), L"create", TRUE))
                    wantCreate = TRUE;
                else if (PhEqualStringZ(PhGetString(EventTypes[i]), L"exit", TRUE))
                    wantExit = TRUE;
            }
        }
    }
    else
    {
        // Default to both if not specified
        wantCreate = TRUE;
        wantExit = TRUE;
    }

    // Get current snapshot
    memset(&currentSnapshot, 0, sizeof(currentSnapshot));
    status = McpListProcesses(&currentSnapshot);
    if (!NT_SUCCESS(status))
        return status;

    // Get previous snapshot from cache
    memset(&previousSnapshot, 0, sizeof(previousSnapshot));
    if (McpProcessEventCache.Initialized && McpProcessEventCache.PreviousProcessIds)
    {
        // Reconstruct previous snapshot from cached PIDs
        previousSnapshot.Count = McpProcessEventCache.PreviousProcessCount;
        if (previousSnapshot.Count > 0)
        {
            previousSnapshot.Processes = PhAllocate(previousSnapshot.Count * sizeof(MCP_PROCESS_INFO));
            if (previousSnapshot.Processes)
            {
                for (i = 0; i < previousSnapshot.Count; i++)
                {
                    // Get process details for cached PID
                    // Keep the ProcessId even if details fail, so exit events can be detected
                    previousSnapshot.Processes[i].ProcessId = McpProcessEventCache.PreviousProcessIds[i];
                    status = McpGetProcessDetails(McpProcessEventCache.PreviousProcessIds[i], FALSE, &previousSnapshot.Processes[i]);
                    if (!NT_SUCCESS(status))
                    {
                        // Process no longer exists or inaccessible - zero everything except ProcessId
                        // so the exit detection loop can still find it
                        HANDLE savedPid = previousSnapshot.Processes[i].ProcessId;
                        memset(&previousSnapshot.Processes[i], 0, sizeof(MCP_PROCESS_INFO));
                        previousSnapshot.Processes[i].ProcessId = savedPid;
                    }
                }
            }
        }
    }

    // Allocate event array
    // Initialize with at least a small capacity to support dynamic growth in polling loop
    eventCapacity = currentSnapshot.Count + (previousSnapshot.Count > 0 ? previousSnapshot.Count : 0);
    if (eventCapacity == 0)
        eventCapacity = 16; // Minimum capacity for polling loop
    
    events = PhAllocate(eventCapacity * sizeof(MCP_PROCESS_EVENT_INFO));
    if (!events)
    {
        McpFreeProcessList(&currentSnapshot);
        if (previousSnapshot.Processes)
        {
            for (i = 0; i < previousSnapshot.Count; i++)
                McpFreeProcessInfo(&previousSnapshot.Processes[i]);
            PhFree(previousSnapshot.Processes);
        }
        return STATUS_NO_MEMORY;
    }
    memset(events, 0, eventCapacity * sizeof(MCP_PROCESS_EVENT_INFO));

    // Compare snapshots to detect create/exit events
    if (wantCreate)
    {
        // Find processes in current but not in previous (create events)
        for (i = 0; i < currentSnapshot.Count; i++)
        {
            BOOLEAN found = FALSE;

            if (previousSnapshot.Processes)
            {
                for (j = 0; j < previousSnapshot.Count; j++)
                {
                    if (previousSnapshot.Processes[j].ProcessId == currentSnapshot.Processes[i].ProcessId)
                    {
                        found = TRUE;
                        break;
                    }
                }
            }

            if (!found)
            {
                // Apply filters
                BOOLEAN matches = TRUE;

                if (NameFilter && currentSnapshot.Processes[i].ProcessName)
                {
                    if (PhFindStringInStringRef(&currentSnapshot.Processes[i].ProcessName->sr, &NameFilter->sr, TRUE) == SIZE_MAX)
                        matches = FALSE;
                }

                if (matches && HasSessionFilter)
                {
                    if (currentSnapshot.Processes[i].SessionId != SessionFilter)
                        matches = FALSE;
                }

                if (matches)
                {
                    events[eventCount].EventType = PhCreateString(L"create");
                    events[eventCount].ProcessId = currentSnapshot.Processes[i].ProcessId;
                    if (currentSnapshot.Processes[i].ProcessName)
                    {
                        PhReferenceObject(currentSnapshot.Processes[i].ProcessName);
                        events[eventCount].ProcessName = currentSnapshot.Processes[i].ProcessName;
                    }
                    events[eventCount].ParentProcessId = currentSnapshot.Processes[i].ParentProcessId;
                    events[eventCount].CreateTime = currentSnapshot.Processes[i].CreateTime;
                    eventCount++;
                }
            }
        }
    }

    if (wantExit && previousSnapshot.Processes)
    {
        // Find processes in previous but not in current (exit events)
        for (i = 0; i < previousSnapshot.Count; i++)
        {
            if (previousSnapshot.Processes[i].ProcessId == 0)
                continue; // Skip invalid entries

            BOOLEAN found = FALSE;

            for (j = 0; j < currentSnapshot.Count; j++)
            {
                if (currentSnapshot.Processes[j].ProcessId == previousSnapshot.Processes[i].ProcessId)
                {
                    found = TRUE;
                    break;
                }
            }

            if (!found)
            {
                // Apply filters
                BOOLEAN matches = TRUE;

                if (NameFilter && previousSnapshot.Processes[i].ProcessName)
                {
                    if (PhFindStringInStringRef(&previousSnapshot.Processes[i].ProcessName->sr, &NameFilter->sr, TRUE) == SIZE_MAX)
                        matches = FALSE;
                }

                if (matches && HasSessionFilter)
                {
                    if (previousSnapshot.Processes[i].SessionId != SessionFilter)
                        matches = FALSE;
                }

                if (matches)
                {
                    events[eventCount].EventType = PhCreateString(L"exit");
                    events[eventCount].ProcessId = previousSnapshot.Processes[i].ProcessId;
                    if (previousSnapshot.Processes[i].ProcessName)
                    {
                        PhReferenceObject(previousSnapshot.Processes[i].ProcessName);
                        events[eventCount].ProcessName = previousSnapshot.Processes[i].ProcessName;
                    }
                    events[eventCount].ParentProcessId = previousSnapshot.Processes[i].ParentProcessId;
                    events[eventCount].CreateTime = previousSnapshot.Processes[i].CreateTime;
                    eventCount++;
                }
            }
        }
    }

    // If duration > 0, enter polling loop
    if (DurationSeconds > 0)
    {
        PhQuerySystemTime(&startTime);

        while (elapsedSeconds < DurationSeconds)
        {
            Sleep(1000); // Sleep 1 second

            PhQuerySystemTime(&currentTime);
            elapsedSeconds = (ULONG)((currentTime.QuadPart - startTime.QuadPart) / 10000000);

            // Get new snapshot
            {
                MCP_PROCESS_LIST newSnapshot;
                ULONG k, l;
                BOOLEAN found;

                memset(&newSnapshot, 0, sizeof(newSnapshot));
                status = McpListProcesses(&newSnapshot);
                if (NT_SUCCESS(status))
                {
                    // Compare newSnapshot with currentSnapshot to find new events
                    // Find processes in newSnapshot but not in currentSnapshot (create events)
                    if (wantCreate)
                    {
                        for (k = 0; k < newSnapshot.Count; k++)
                        {
                            found = FALSE;
                            for (l = 0; l < currentSnapshot.Count; l++)
                            {
                                if (currentSnapshot.Processes[l].ProcessId == newSnapshot.Processes[k].ProcessId)
                                {
                                    found = TRUE;
                                    break;
                                }
                            }

                            if (!found)
                            {
                                // Apply filters
                                BOOLEAN matches = TRUE;

                                if (NameFilter && newSnapshot.Processes[k].ProcessName)
                                {
                                    if (PhFindStringInStringRef(&newSnapshot.Processes[k].ProcessName->sr, &NameFilter->sr, TRUE) == SIZE_MAX)
                                        matches = FALSE;
                                }

                                if (matches && HasSessionFilter)
                                {
                                    if (newSnapshot.Processes[k].SessionId != SessionFilter)
                                        matches = FALSE;
                                }

                                if (matches)
                                {
                                    // Grow event array if needed
                                    if (eventCount >= eventCapacity)
                                    {
                                        ULONG newCapacity = eventCapacity * 2;
                                        if (newCapacity == 0)
                                            newCapacity = 16;
                                        events = PhReAllocate(events, newCapacity * sizeof(MCP_PROCESS_EVENT_INFO));
                                        if (!events)
                                        {
                                            McpFreeProcessList(&newSnapshot);
                                            McpFreeProcessList(&currentSnapshot);
                                            if (previousSnapshot.Processes)
                                            {
                                                for (i = 0; i < previousSnapshot.Count; i++)
                                                    McpFreeProcessInfo(&previousSnapshot.Processes[i]);
                                                PhFree(previousSnapshot.Processes);
                                            }
                                            return STATUS_NO_MEMORY;
                                        }
                                        memset(&events[eventCapacity], 0, (newCapacity - eventCapacity) * sizeof(MCP_PROCESS_EVENT_INFO));
                                        eventCapacity = newCapacity;
                                    }

                                    events[eventCount].EventType = PhCreateString(L"create");
                                    events[eventCount].ProcessId = newSnapshot.Processes[k].ProcessId;
                                    if (newSnapshot.Processes[k].ProcessName)
                                    {
                                        PhReferenceObject(newSnapshot.Processes[k].ProcessName);
                                        events[eventCount].ProcessName = newSnapshot.Processes[k].ProcessName;
                                    }
                                    events[eventCount].ParentProcessId = newSnapshot.Processes[k].ParentProcessId;
                                    events[eventCount].CreateTime = newSnapshot.Processes[k].CreateTime;
                                    eventCount++;
                                }
                            }
                        }
                    }

                    // Find processes in currentSnapshot but not in newSnapshot (exit events)
                    if (wantExit)
                    {
                        for (k = 0; k < currentSnapshot.Count; k++)
                        {
                            found = FALSE;
                            for (l = 0; l < newSnapshot.Count; l++)
                            {
                                if (newSnapshot.Processes[l].ProcessId == currentSnapshot.Processes[k].ProcessId)
                                {
                                    found = TRUE;
                                    break;
                                }
                            }

                            if (!found)
                            {
                                // Apply filters
                                BOOLEAN matches = TRUE;

                                if (NameFilter && currentSnapshot.Processes[k].ProcessName)
                                {
                                    if (PhFindStringInStringRef(&currentSnapshot.Processes[k].ProcessName->sr, &NameFilter->sr, TRUE) == SIZE_MAX)
                                        matches = FALSE;
                                }

                                if (matches && HasSessionFilter)
                                {
                                    if (currentSnapshot.Processes[k].SessionId != SessionFilter)
                                        matches = FALSE;
                                }

                                if (matches)
                                {
                                    // Grow event array if needed
                                    if (eventCount >= eventCapacity)
                                    {
                                        ULONG newCapacity = eventCapacity * 2;
                                        if (newCapacity == 0)
                                            newCapacity = 16;
                                        events = PhReAllocate(events, newCapacity * sizeof(MCP_PROCESS_EVENT_INFO));
                                        if (!events)
                                        {
                                            McpFreeProcessList(&newSnapshot);
                                            McpFreeProcessList(&currentSnapshot);
                                            if (previousSnapshot.Processes)
                                            {
                                                for (i = 0; i < previousSnapshot.Count; i++)
                                                    McpFreeProcessInfo(&previousSnapshot.Processes[i]);
                                                PhFree(previousSnapshot.Processes);
                                            }
                                            return STATUS_NO_MEMORY;
                                        }
                                        memset(&events[eventCapacity], 0, (newCapacity - eventCapacity) * sizeof(MCP_PROCESS_EVENT_INFO));
                                        eventCapacity = newCapacity;
                                    }

                                    events[eventCount].EventType = PhCreateString(L"exit");
                                    events[eventCount].ProcessId = currentSnapshot.Processes[k].ProcessId;
                                    if (currentSnapshot.Processes[k].ProcessName)
                                    {
                                        PhReferenceObject(currentSnapshot.Processes[k].ProcessName);
                                        events[eventCount].ProcessName = currentSnapshot.Processes[k].ProcessName;
                                    }
                                    events[eventCount].ParentProcessId = currentSnapshot.Processes[k].ParentProcessId;
                                    events[eventCount].CreateTime = currentSnapshot.Processes[k].CreateTime;
                                    eventCount++;
                                }
                            }
                        }
                    }

                    // Update currentSnapshot for next iteration
                    McpFreeProcessList(&currentSnapshot);
                    currentSnapshot = newSnapshot;
                }
            }
        }
    }

    // Update cache with current snapshot
    {
        HANDLE* cachedPids = NULL;

        if (currentSnapshot.Count > 0)
        {
            cachedPids = PhAllocate(currentSnapshot.Count * sizeof(HANDLE));
            if (cachedPids)
            {
                for (i = 0; i < currentSnapshot.Count; i++)
                {
                    cachedPids[i] = currentSnapshot.Processes[i].ProcessId;
                }
            }
        }

        // Free old cache
        if (McpProcessEventCache.PreviousProcessIds)
            PhFree(McpProcessEventCache.PreviousProcessIds);

        McpProcessEventCache.PreviousProcessIds = cachedPids;
        McpProcessEventCache.PreviousProcessCount = currentSnapshot.Count;
        PhQuerySystemTime(&McpProcessEventCache.LastSnapshotTime);
        McpProcessEventCache.Initialized = TRUE;
    }

    // Cleanup
    McpFreeProcessList(&currentSnapshot);
    if (previousSnapshot.Processes)
    {
        for (i = 0; i < previousSnapshot.Count; i++)
            McpFreeProcessInfo(&previousSnapshot.Processes[i]);
        PhFree(previousSnapshot.Processes);
    }

    EventList->Events = events;
    EventList->Count = eventCount;

    return STATUS_SUCCESS;
}

VOID McpFreeProcessEventList(
    _Inout_ PMCP_PROCESS_EVENT_LIST EventList
    )
{
    ULONG i;

    if (!EventList || !EventList->Events)
        return;

    for (i = 0; i < EventList->Count; i++)
    {
        if (EventList->Events[i].EventType)
            PhDereferenceObject(EventList->Events[i].EventType);
        if (EventList->Events[i].ProcessName)
            PhDereferenceObject(EventList->Events[i].ProcessName);
    }

    PhFree(EventList->Events);
    EventList->Events = NULL;
    EventList->Count = 0;
}
