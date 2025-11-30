/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <procprv.h>
#include <phnative.h>
#include <memprv.h>
#include <hndlinfo.h>
#include <netprv.h>
#include <svcsup.h>
#include <symprv.h>
#include <kphuser.h>
#include <guisup.h>
#include <phbasesup.h>
#include <mapimg.h>
#include <lsasup.h>
#include <phconfig.h>

#include "mcp_process_api.h"

// Context structures for enumeration callbacks
typedef struct _MCP_ENUM_THREAD_CONTEXT
{
    PMCP_THREAD_INFO Threads;
    ULONG* Count;
    ULONG* Capacity;
} MCP_ENUM_THREAD_CONTEXT, *PMCP_ENUM_THREAD_CONTEXT;

typedef struct _MCP_ENUM_MODULE_CONTEXT
{
    PMCP_MODULE_INFO Modules;
    ULONG* Count;
    ULONG* Capacity;
} MCP_ENUM_MODULE_CONTEXT, *PMCP_ENUM_MODULE_CONTEXT;

// Thread enumeration callback (file scope for MSVC compatibility)
_Function_class_(PH_ENUM_NEXT_THREAD)
static NTSTATUS NTAPI McpEnumThreadCallback(
    _In_ HANDLE ThreadHandle,
    _In_opt_ PVOID Context
    )
{
    NTSTATUS status;
    PMCP_ENUM_THREAD_CONTEXT enumContext = Context;
    PMCP_THREAD_INFO threadInfo;
    THREAD_BASIC_INFORMATION basicInfo;
    KERNEL_USER_TIMES timesInfo;

    // Step 1: Resize array if needed.
    if (*enumContext->Count >= *enumContext->Capacity)
    {
        ULONG newCapacity = *enumContext->Capacity * 2;
        PMCP_THREAD_INFO newThreads = PhReAllocate(enumContext->Threads, newCapacity * sizeof(MCP_THREAD_INFO));
        if (!newThreads)
            return STATUS_NO_MEMORY;
        enumContext->Threads = newThreads;
        *enumContext->Capacity = newCapacity;
    }

    threadInfo = &enumContext->Threads[*enumContext->Count];
    memset(threadInfo, 0, sizeof(MCP_THREAD_INFO));

    // Step 2: Get thread basic information.
    status = PhGetThreadBasicInformation(ThreadHandle, &basicInfo);
    if (NT_SUCCESS(status))
    {
        threadInfo->ThreadId = basicInfo.ClientId.UniqueThread;
        threadInfo->ProcessId = basicInfo.ClientId.UniqueProcess;
        threadInfo->BasePriority = basicInfo.BasePriority;
        threadInfo->Priority = basicInfo.Priority;
        // Note: State, WaitReason, StartAddress, and ContextSwitches are not available
        // in THREAD_BASIC_INFORMATION - they would require additional queries
    }

    // Step 3: Get thread times using NtQueryInformationThread.
    if (NT_SUCCESS(NtQueryInformationThread(
        ThreadHandle,
        ThreadTimes,
        &timesInfo,
        sizeof(timesInfo),
        NULL
        )))
    {
        threadInfo->KernelTime = timesInfo.KernelTime;
        threadInfo->UserTime = timesInfo.UserTime;
    }

    (*enumContext->Count)++;
    return STATUS_SUCCESS;
}

// Module enumeration callback (file scope for MSVC compatibility)
_Function_class_(PH_ENUM_PROCESS_MODULES_CALLBACK)
static BOOLEAN NTAPI McpEnumModuleCallback(
    _In_ PLDR_DATA_TABLE_ENTRY Module,
    _In_opt_ PVOID Context
    )
{
    PMCP_ENUM_MODULE_CONTEXT enumContext = Context;
    PMCP_MODULE_INFO moduleInfo;
    PPH_STRING fileName = NULL;
    PPH_STRING baseName = NULL;

    // Step 1: Resize array if needed.
    if (*enumContext->Count >= *enumContext->Capacity)
    {
        ULONG newCapacity = *enumContext->Capacity * 2;
        PMCP_MODULE_INFO newModules = PhReAllocate(enumContext->Modules, newCapacity * sizeof(MCP_MODULE_INFO));
        if (!newModules)
            return FALSE;
        enumContext->Modules = newModules;
        *enumContext->Capacity = newCapacity;
    }

    moduleInfo = &enumContext->Modules[*enumContext->Count];
    memset(moduleInfo, 0, sizeof(MCP_MODULE_INFO));

            // Step 2: Copy module information.
            moduleInfo->BaseAddress = Module->DllBase;
            moduleInfo->Size = Module->SizeOfImage;
            // Use ObsoleteLoadCount for compatibility (LoadCount field varies by Windows version)
            moduleInfo->LoadCount = Module->ObsoleteLoadCount;
            moduleInfo->EntryPoint = Module->EntryPoint;

    // Step 3: Convert UNICODE_STRING to PPH_STRING for full DLL name.
    // Note: PhCreateStringEx already returns a referenced object, so no extra PhReferenceObject needed.
    if (Module->FullDllName.Buffer && Module->FullDllName.Length > 0)
    {
        fileName = PhCreateStringEx(Module->FullDllName.Buffer, Module->FullDllName.Length);
        moduleInfo->FileName = fileName;
    }

    // Step 4: Convert UNICODE_STRING to PPH_STRING for base DLL name.
    // Note: PhCreateStringEx already returns a referenced object, so no extra PhReferenceObject needed.
    if (Module->BaseDllName.Buffer && Module->BaseDllName.Length > 0)
    {
        baseName = PhCreateStringEx(Module->BaseDllName.Buffer, Module->BaseDllName.Length);
        moduleInfo->BaseName = baseName;
    }

    (*enumContext->Count)++;
    return TRUE;
}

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

// Thread enumeration wrapper
NTSTATUS McpListThreads(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_THREAD_LIST ThreadList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    ULONG threadCount = 0;
    ULONG threadCapacity = 16;
    PMCP_THREAD_INFO threads = NULL;
    MCP_THREAD_LIST tempList;

    memset(ThreadList, 0, sizeof(MCP_THREAD_LIST));
    memset(&tempList, 0, sizeof(tempList));

    // Step 1: Open process with required access rights.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        // Try with limited information access.
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_LIMITED_INFORMATION,
            ProcessId
            );
    }

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Allocate initial thread array.
    threads = PhAllocate(threadCapacity * sizeof(MCP_THREAD_INFO));
    if (!threads)
    {
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }

    // Step 3: Enumerate threads using callback pattern.
    {
        MCP_ENUM_THREAD_CONTEXT context;
        context.Threads = threads;
        context.Count = &threadCount;
        context.Capacity = &threadCapacity;

        status = PhEnumNextThread(
            processHandle,
            NULL,
            THREAD_QUERY_INFORMATION,
            McpEnumThreadCallback,
            &context
            );

        threads = context.Threads;
        threadCount = *context.Count;
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status) && status != STATUS_NO_MORE_ENTRIES)
    {
        if (threads)
            PhFree(threads);
        return status;
    }

    // Step 4: Success - assign to output.
    ThreadList->Threads = threads;
    ThreadList->Count = threadCount;

    return STATUS_SUCCESS;
}

// Module enumeration wrapper
NTSTATUS McpListModules(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MODULE_LIST ModuleList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    ULONG moduleCount = 0;
    ULONG moduleCapacity = 16;
    PMCP_MODULE_INFO modules = NULL;

    memset(ModuleList, 0, sizeof(MCP_MODULE_LIST));

    // Step 1: Open process with required access rights.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        // Try with limited information access.
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
            ProcessId
            );
    }

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Allocate initial module array.
    modules = PhAllocate(moduleCapacity * sizeof(MCP_MODULE_INFO));
    if (!modules)
    {
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }

    // Step 3: Enumerate modules using callback pattern.
    {
        MCP_ENUM_MODULE_CONTEXT context;
        context.Modules = modules;
        context.Count = &moduleCount;
        context.Capacity = &moduleCapacity;

        PH_ENUM_PROCESS_MODULES_PARAMETERS parameters;
        parameters.Callback = McpEnumModuleCallback;
        parameters.Context = &context;
        parameters.Flags = PH_ENUM_PROCESS_MODULES_TRY_MAPPED_FILE_NAME;

        status = PhEnumProcessModulesEx(processHandle, &parameters);

        // Update modules pointer in case callback reallocated the buffer.
        modules = context.Modules;
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status))
    {
        // Free any modules we allocated.
        {
            ULONG i;
            for (i = 0; i < moduleCount; i++)
            {
                if (modules[i].FileName)
                    PhDereferenceObject(modules[i].FileName);
                if (modules[i].BaseName)
                    PhDereferenceObject(modules[i].BaseName);
            }
        }
        PhFree(modules);
        return status;
    }

    // Step 4: Success - assign to output.
    ModuleList->Modules = modules;
    ModuleList->Count = moduleCount;

    return STATUS_SUCCESS;
}

// Helper to check if a region matches the filter criteria
static BOOLEAN McpMemoryRegionMatchesFilter(
    _In_ PPH_MEMORY_ITEM MemoryItem,
    _In_opt_ PMCP_MEMORY_FILTER Filter
    )
{
    ULONG i;

    if (!Filter)
        return TRUE; // No filter - match all

    // Check protection filter
    if (Filter->ProtectionCount > 0)
    {
        BOOLEAN matches = FALSE;
        for (i = 0; i < Filter->ProtectionCount; i++)
        {
            if (MemoryItem->Protect == Filter->ProtectionFlags[i])
            {
                matches = TRUE;
                break;
            }
        }
        if (!matches)
            return FALSE;
    }

    // Check state filter
    if (Filter->StateCount > 0)
    {
        BOOLEAN matches = FALSE;
        for (i = 0; i < Filter->StateCount; i++)
        {
            if (MemoryItem->State == Filter->StateFlags[i])
            {
                matches = TRUE;
                break;
            }
        }
        if (!matches)
            return FALSE;
    }

    // Check type filter
    if (Filter->TypeCount > 0)
    {
        BOOLEAN matches = FALSE;
        for (i = 0; i < Filter->TypeCount; i++)
        {
            if (MemoryItem->Type == Filter->TypeFlags[i])
            {
                matches = TRUE;
                break;
            }
        }
        if (!matches)
            return FALSE;
    }

    // Check size filters
    if (Filter->MinSize > 0 && MemoryItem->RegionSize < Filter->MinSize)
        return FALSE;
    if (Filter->MaxSize > 0 && MemoryItem->RegionSize > Filter->MaxSize)
        return FALSE;

    return TRUE;
}

// Memory region enumeration wrapper with filtering and pagination
NTSTATUS McpListMemoryRegions(
    _In_ HANDLE ProcessId,
    _In_opt_ PMCP_MEMORY_FILTER Filter,
    _In_ ULONG Page,
    _In_ ULONG PageSize,
    _Out_ PMCP_MEMORY_LIST MemoryList
    )
{
    NTSTATUS status;
    PH_MEMORY_ITEM_LIST memoryItemList;
    PLIST_ENTRY listEntry;
    ULONG totalFilteredCount = 0;
    ULONG outputCount = 0;
    PMCP_MEMORY_REGION_INFO regions = NULL;
    ULONG skipCount = 0;
    ULONG takeCount = 0;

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

    // Step 2: First pass - count filtered regions and determine pagination range.
    listEntry = memoryItemList.ListHead.Flink;
    while (listEntry != &memoryItemList.ListHead)
    {
        PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
        
        if (McpMemoryRegionMatchesFilter(memoryItem, Filter))
        {
            totalFilteredCount++;
        }
        
        listEntry = listEntry->Flink;
    }

    MemoryList->TotalCount = totalFilteredCount;

    if (totalFilteredCount == 0)
    {
        PhDeleteMemoryItemList(&memoryItemList);
        return STATUS_SUCCESS;
    }

    // Step 3: Calculate pagination range.
    skipCount = (Page - 1) * PageSize;
    takeCount = PageSize;
    if (skipCount >= totalFilteredCount)
    {
        // Page beyond available data - return empty result
        PhDeleteMemoryItemList(&memoryItemList);
        return STATUS_SUCCESS;
    }
    if (skipCount + takeCount > totalFilteredCount)
    {
        takeCount = totalFilteredCount - skipCount;
    }

    // Step 4: Allocate region array for paginated results.
    regions = PhAllocate(takeCount * sizeof(MCP_MEMORY_REGION_INFO));
    if (!regions)
    {
        PhDeleteMemoryItemList(&memoryItemList);
        return STATUS_NO_MEMORY;
    }

    // Step 5: Second pass - copy filtered and paginated memory region information.
    {
        ULONG filteredIndex = 0;
        listEntry = memoryItemList.ListHead.Flink;
        while (listEntry != &memoryItemList.ListHead && outputCount < takeCount)
        {
            PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
            
            if (McpMemoryRegionMatchesFilter(memoryItem, Filter))
            {
                // Check if this region is in the requested page
                if (filteredIndex >= skipCount)
                {
                    PMCP_MEMORY_REGION_INFO regionInfo = &regions[outputCount];

                    memset(regionInfo, 0, sizeof(MCP_MEMORY_REGION_INFO));

                    regionInfo->BaseAddress = memoryItem->BaseAddress;
                    regionInfo->Size = memoryItem->RegionSize;
                    regionInfo->Type = memoryItem->Type;
                    regionInfo->Protection = memoryItem->Protect;
                    regionInfo->State = memoryItem->State;
                    regionInfo->WorkingSetSize = memoryItem->TotalWorkingSetPages * PAGE_SIZE;

                    outputCount++;
                }
                
                filteredIndex++;
            }
            
            listEntry = listEntry->Flink;
        }
    }

    PhDeleteMemoryItemList(&memoryItemList);

    // Step 6: Success - assign to output.
    MemoryList->Regions = regions;
    MemoryList->Count = outputCount;
    MemoryList->Page = Page;
    MemoryList->PageSize = PageSize;

    return STATUS_SUCCESS;
}

// Handle enumeration wrapper
NTSTATUS McpListHandles(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_HANDLE_LIST HandleList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PSYSTEM_HANDLE_INFORMATION_EX handles = NULL;
    ULONG handleCount = 0;
    PMCP_HANDLE_INFO handleInfos = NULL;
    ULONG i;
    ULONG filteredCount = 0;

    memset(HandleList, 0, sizeof(MCP_HANDLE_LIST));

    // Step 1: Open process with required access rights.
    // Note: PROCESS_DUP_HANDLE is needed for PhGetHandleInformation to duplicate handles and get metadata.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_DUP_HANDLE,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_DUP_HANDLE,
            ProcessId
            );
    }

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Try primary method - PhEnumHandlesGeneric with snapshot (process-specific).
    status = PhEnumHandlesGeneric(
        ProcessId,
        processHandle,
        TRUE, // EnableHandleSnapshot
        &handles
        );

    // Step 3: Fallback to PhEnumProcessHandles if available (Windows 8+).
    if (!NT_SUCCESS(status))
    {
        PPROCESS_HANDLE_SNAPSHOT_INFORMATION processHandles = NULL;

        status = PhEnumProcessHandles(processHandle, &processHandles);
        if (NT_SUCCESS(status) && processHandles)
        {
            // Convert PROCESS_HANDLE_SNAPSHOT_INFORMATION to SYSTEM_HANDLE_INFORMATION_EX format.
            // For simplicity, we'll create a compatible structure.
            // Note: This is a simplified conversion - full implementation would need proper mapping.
            handleCount = processHandles->NumberOfHandles;
            if (handleCount > 0)
            {
                handleInfos = PhAllocate(handleCount * sizeof(MCP_HANDLE_INFO));
                if (handleInfos)
                {
                    for (i = 0; i < handleCount; i++)
                    {
                        PMCP_HANDLE_INFO handleInfo = &handleInfos[i];
                        PROCESS_HANDLE_TABLE_ENTRY_INFO* entry = &processHandles->Handles[i];

                        memset(handleInfo, 0, sizeof(MCP_HANDLE_INFO));
                        handleInfo->HandleValue = (HANDLE)(ULONG_PTR)entry->HandleValue;
                        handleInfo->HandleType = entry->ObjectTypeIndex;
                        handleInfo->AccessMask = entry->GrantedAccess;
                        handleInfo->ProcessId = ProcessId;
                    }
                    filteredCount = handleCount;
                }
            }
            PhFree(processHandles);
        }
    }
    else if (handles)
    {
        // Step 4: Filter handles for the target process and convert to MCP format.
        handleCount = handles->NumberOfHandles;
        if (handleCount > 0)
        {
            handleInfos = PhAllocate(handleCount * sizeof(MCP_HANDLE_INFO));
            if (handleInfos)
            {
                for (i = 0; i < handleCount; i++)
                {
                    PSYSTEM_HANDLE_TABLE_ENTRY_INFO_EX entry = &handles->Handles[i];

                    // Filter by process ID.
                    if (entry->UniqueProcessId == ProcessId)
                    {
                        PMCP_HANDLE_INFO handleInfo = &handleInfos[filteredCount];
                        PPH_STRING objectName = NULL;

                        memset(handleInfo, 0, sizeof(MCP_HANDLE_INFO));
                        handleInfo->HandleValue = entry->HandleValue;
                        handleInfo->HandleType = entry->ObjectTypeIndex;
                        handleInfo->AccessMask = entry->GrantedAccess;
                        handleInfo->ProcessId = entry->UniqueProcessId;

                        // Try to get object name (may fail for some handle types).
                        // Note: PhGetHandleInformation requires a handle to the process that owns the handle.
                        // Since PhEnumHandlesGeneric already filters by ProcessId, we can use processHandle.
                        {
                            PPH_STRING typeName = NULL;
                            if (NT_SUCCESS(PhGetHandleInformation(
                                processHandle,
                                entry->HandleValue,
                                entry->ObjectTypeIndex,
                                NULL,
                                &typeName,
                                &objectName,
                                NULL
                                )))
                            {
                                if (objectName)
                                {
                                    PhReferenceObject(objectName);
                                    handleInfo->ObjectName = objectName;
                                }
                                if (typeName)
                                    PhDereferenceObject(typeName);
                            }
                        }

                        filteredCount++;
                    }
                }
            }
        }
        PhFree(handles);
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status) && status != STATUS_ACCESS_DENIED)
        return status;

    if (status == STATUS_ACCESS_DENIED)
    {
        // Return clear error indicating privilege requirements.
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    // Step 5: Success - assign to output.
    HandleList->Handles = handleInfos;
    HandleList->Count = filteredCount;

    return STATUS_SUCCESS;
}

// Free functions for new structures
VOID McpFreeThreadList(
    _Inout_ PMCP_THREAD_LIST ThreadList
    )
{
    if (!ThreadList || !ThreadList->Threads)
        return;

    PhFree(ThreadList->Threads);
    ThreadList->Threads = NULL;
    ThreadList->Count = 0;
}

VOID McpFreeModuleList(
    _Inout_ PMCP_MODULE_LIST ModuleList
    )
{
    ULONG i;

    if (!ModuleList || !ModuleList->Modules)
        return;

    for (i = 0; i < ModuleList->Count; i++)
    {
        if (ModuleList->Modules[i].FileName)
            PhDereferenceObject(ModuleList->Modules[i].FileName);
        if (ModuleList->Modules[i].BaseName)
            PhDereferenceObject(ModuleList->Modules[i].BaseName);
    }

    PhFree(ModuleList->Modules);
    ModuleList->Modules = NULL;
    ModuleList->Count = 0;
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

VOID McpFreeHandleList(
    _Inout_ PMCP_HANDLE_LIST HandleList
    )
{
    ULONG i;

    if (!HandleList || !HandleList->Handles)
        return;

    for (i = 0; i < HandleList->Count; i++)
    {
        if (HandleList->Handles[i].ObjectName)
            PhDereferenceObject(HandleList->Handles[i].ObjectName);
    }

    PhFree(HandleList->Handles);
    HandleList->Handles = NULL;
    HandleList->Count = 0;
}

// File handle enumeration wrapper (filters for file handles only)
NTSTATUS McpListOpenFiles(
    _In_opt_ HANDLE ProcessId,
    _In_opt_ PPH_STRING FilePathFilter,
    _Out_ PMCP_FILE_HANDLE_LIST FileHandleList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PSYSTEM_HANDLE_INFORMATION_EX handles = NULL;
    ULONG handleCount = 0;
    PMCP_FILE_HANDLE_INFO fileHandles = NULL;
    ULONG i;
    ULONG filteredCount = 0;
    static ULONG fileObjectTypeIndex = ULONG_MAX;
    static PH_INITONCE initOnce = PH_INITONCE_INIT;

    memset(FileHandleList, 0, sizeof(MCP_FILE_HANDLE_LIST));

    // Step 1: Get file object type index (once).
    if (PhBeginInitOnce(&initOnce))
    {
        fileObjectTypeIndex = PhGetObjectTypeNumberZ(L"File");
        PhEndInitOnce(&initOnce);
    }

    // Step 2: For process-specific enumeration, open the process.
    if (ProcessId)
    {
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_INFORMATION | PROCESS_DUP_HANDLE,
            ProcessId
            );

        if (!NT_SUCCESS(status))
        {
            status = PhOpenProcess(
                &processHandle,
                PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_DUP_HANDLE,
                ProcessId
                );
        }

        if (!NT_SUCCESS(status))
            return status;
    }

    // Step 3: Enumerate handles (system-wide or process-specific).
    if (ProcessId)
    {
        status = PhEnumHandlesGeneric(
            ProcessId,
            processHandle,
            TRUE, // EnableHandleSnapshot
            &handles
            );
    }
    else
    {
        // System-wide enumeration requires SeDebugPrivilege.
        status = PhEnumHandlesEx(&handles);
        if (!NT_SUCCESS(status))
        {
            if (status == STATUS_ACCESS_DENIED)
                return STATUS_PRIVILEGE_NOT_HELD;
            return status;
        }
    }

    if (!NT_SUCCESS(status))
    {
        if (processHandle)
            NtClose(processHandle);
        if (status == STATUS_ACCESS_DENIED)
            return STATUS_PRIVILEGE_NOT_HELD;
        return status;
    }

    // Step 4: Count file handles first (for allocation).
    handleCount = handles->NumberOfHandles;
    for (i = 0; i < handleCount; i++)
    {
        PSYSTEM_HANDLE_TABLE_ENTRY_INFO_EX entry = &handles->Handles[i];
        HANDLE targetProcessId = ProcessId ? ProcessId : entry->UniqueProcessId;

        // Filter for file handles only.
        if (entry->ObjectTypeIndex == fileObjectTypeIndex)
        {
            // If filtering by process, check match.
            if (ProcessId && entry->UniqueProcessId != ProcessId)
                continue;

            filteredCount++;
        }
    }

    if (filteredCount == 0)
    {
        PhFree(handles);
        if (processHandle)
            NtClose(processHandle);
        return STATUS_SUCCESS;
    }

    // Step 5: Allocate array and populate file handle info.
    fileHandles = PhAllocate(filteredCount * sizeof(MCP_FILE_HANDLE_INFO));
    if (!fileHandles)
    {
        PhFree(handles);
        if (processHandle)
            NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }

    filteredCount = 0;
    for (i = 0; i < handleCount; i++)
    {
        PSYSTEM_HANDLE_TABLE_ENTRY_INFO_EX entry = &handles->Handles[i];
        HANDLE targetProcessId = ProcessId ? ProcessId : entry->UniqueProcessId;

        // Filter for file handles only.
        if (entry->ObjectTypeIndex != fileObjectTypeIndex)
            continue;

        // If filtering by process, check match.
        if (ProcessId && entry->UniqueProcessId != ProcessId)
            continue;

        // Step 6: Get file handle information.
        {
            PMCP_FILE_HANDLE_INFO fileHandleInfo = &fileHandles[filteredCount];
            HANDLE targetProcessHandle = processHandle;
            NTSTATUS queryStatus;
            PPH_STRING filePath = NULL;
            PPH_STRING objectName = NULL;
            PPH_STRING typeName = NULL;
            OBJECT_BASIC_INFORMATION basicInfo = { 0 };

            memset(fileHandleInfo, 0, sizeof(MCP_FILE_HANDLE_INFO));

            // For system-wide enumeration, we need to open each process.
            if (!ProcessId)
            {
                queryStatus = PhOpenProcess(
                    &targetProcessHandle,
                    PROCESS_QUERY_INFORMATION | PROCESS_DUP_HANDLE,
                    targetProcessId
                    );
                if (!NT_SUCCESS(queryStatus))
                {
                    queryStatus = PhOpenProcess(
                        &targetProcessHandle,
                        PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_DUP_HANDLE,
                        targetProcessId
                        );
                }
                if (!NT_SUCCESS(queryStatus))
                {
                    // Skip this handle if we can't open the process.
                    continue;
                }
            }

            // Query handle information to get file path.
            queryStatus = PhGetHandleInformationEx(
                targetProcessHandle,
                entry->HandleValue,
                entry->ObjectTypeIndex,
                0,
                NULL,
                &basicInfo,
                &typeName,
                &objectName,
                NULL,
                NULL
                );

            if (NT_SUCCESS(queryStatus))
            {
                if (objectName)
                {
                    PhReferenceObject(objectName);
                    filePath = objectName;
                }
                if (typeName)
                    PhDereferenceObject(typeName);
            }

            // Apply file path filter if specified.
            if (FilePathFilter && filePath)
            {
                if (PhFindStringInStringRef(&filePath->sr, &FilePathFilter->sr, TRUE) == SIZE_MAX)
                {
                    // Doesn't match filter, skip.
                    if (filePath)
                        PhDereferenceObject(filePath);
                    if (!ProcessId && targetProcessHandle)
                        NtClose(targetProcessHandle);
                    continue;
                }
            }

            fileHandleInfo->HandleValue = entry->HandleValue;
            fileHandleInfo->ProcessId = targetProcessId;
            fileHandleInfo->FilePath = filePath;
            fileHandleInfo->AccessMask = entry->GrantedAccess;
            // ShareMode and LockInfo would require additional queries (FILE_OBJECT structure).

            if (!ProcessId && targetProcessHandle)
                NtClose(targetProcessHandle);

            filteredCount++;
        }
    }

    PhFree(handles);
    if (processHandle)
        NtClose(processHandle);

    // Step 7: Success - assign to output.
    FileHandleList->FileHandles = fileHandles;
    FileHandleList->Count = filteredCount;

    return STATUS_SUCCESS;
}

// Network connection enumeration wrapper
NTSTATUS McpListNetworkConnections(
    _In_opt_ HANDLE ProcessId,
    _Out_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    )
{
    NTSTATUS status;
    PMCP_NETWORK_CONNECTION_INFO connectionInfos = NULL;
    ULONG i;
    ULONG filteredCount = 0;

    memset(ConnectionList, 0, sizeof(MCP_NETWORK_CONNECTION_LIST));

    // Step 1: Get network connections from System Informer.
    // Note: PhGetNetworkConnections is not exported in a header, but we can use
    // PhEnumNetworkItemsByProcessId from netprv.h which is exported.
    if (ProcessId)
    {
        PPH_NETWORK_ITEM* networkItems = NULL;
        ULONG numberOfNetworkItems = 0;

        PhEnumNetworkItemsByProcessId(ProcessId, &networkItems, &numberOfNetworkItems);

        if (numberOfNetworkItems == 0)
            return STATUS_SUCCESS;

        connectionInfos = PhAllocate(numberOfNetworkItems * sizeof(MCP_NETWORK_CONNECTION_INFO));
        if (!connectionInfos)
        {
            for (i = 0; i < numberOfNetworkItems; i++)
            {
                if (networkItems[i])
                    PhDereferenceObject(networkItems[i]);
            }
            PhFree(networkItems);
            return STATUS_NO_MEMORY;
        }

        for (i = 0; i < numberOfNetworkItems; i++)
        {
            PPH_NETWORK_ITEM item = networkItems[i];
            PMCP_NETWORK_CONNECTION_INFO connInfo = &connectionInfos[filteredCount];

            if (!item)
                continue;

            memset(connInfo, 0, sizeof(MCP_NETWORK_CONNECTION_INFO));

            connInfo->ProtocolType = item->ProtocolType;
            connInfo->ProcessId = item->ProcessId;
            connInfo->State = item->State;
            connInfo->CreateTime = item->CreateTime;

            // Convert IP endpoints to strings.
            if (item->LocalAddressString)
            {
                PhReferenceObject(item->LocalAddressString);
                connInfo->LocalAddress = item->LocalAddressString;
            }
            connInfo->LocalPort = item->LocalEndpoint.Port;

            if (item->RemoteAddressString)
            {
                PhReferenceObject(item->RemoteAddressString);
                connInfo->RemoteAddress = item->RemoteAddressString;
            }
            connInfo->RemotePort = item->RemoteEndpoint.Port;

            PhDereferenceObject(item);
            filteredCount++;
        }

        PhFree(networkItems);
    }
    else
    {
        // For all processes, we need to use the internal PhGetNetworkConnections.
        // Since it's not exported, we'll enumerate all processes and collect their connections.
        // This is less efficient but works with the available API.
        PPH_PROCESS_ITEM* processItems = NULL;
        ULONG numberOfProcessItems = 0;
        ULONG j;

        PhEnumProcessItems(&processItems, &numberOfProcessItems);

        // First pass: count total connections.
        for (j = 0; j < numberOfProcessItems; j++)
        {
            PPH_NETWORK_ITEM* networkItems = NULL;
            ULONG numberOfNetworkItems = 0;

            if (!processItems[j])
                continue;

            PhEnumNetworkItemsByProcessId(processItems[j]->ProcessId, &networkItems, &numberOfNetworkItems);
            filteredCount += numberOfNetworkItems;

            for (i = 0; i < numberOfNetworkItems; i++)
            {
                if (networkItems[i])
                    PhDereferenceObject(networkItems[i]);
            }
            PhFree(networkItems);
        }

        if (filteredCount == 0)
        {
            for (j = 0; j < numberOfProcessItems; j++)
            {
                if (processItems[j])
                    PhDereferenceObject(processItems[j]);
            }
            PhFree(processItems);
            return STATUS_SUCCESS;
        }

        // Second pass: collect connections.
        connectionInfos = PhAllocate(filteredCount * sizeof(MCP_NETWORK_CONNECTION_INFO));
        if (!connectionInfos)
        {
            for (j = 0; j < numberOfProcessItems; j++)
            {
                if (processItems[j])
                    PhDereferenceObject(processItems[j]);
            }
            PhFree(processItems);
            return STATUS_NO_MEMORY;
        }

        filteredCount = 0;
        for (j = 0; j < numberOfProcessItems; j++)
        {
            PPH_NETWORK_ITEM* networkItems = NULL;
            ULONG numberOfNetworkItems = 0;

            if (!processItems[j])
                continue;

            PhEnumNetworkItemsByProcessId(processItems[j]->ProcessId, &networkItems, &numberOfNetworkItems);

            for (i = 0; i < numberOfNetworkItems; i++)
            {
                PPH_NETWORK_ITEM item = networkItems[i];
                PMCP_NETWORK_CONNECTION_INFO connInfo = &connectionInfos[filteredCount];

                if (!item)
                    continue;

                memset(connInfo, 0, sizeof(MCP_NETWORK_CONNECTION_INFO));

                connInfo->ProtocolType = item->ProtocolType;
                connInfo->ProcessId = item->ProcessId;
                connInfo->State = item->State;
                connInfo->CreateTime = item->CreateTime;

                if (item->LocalAddressString)
                {
                    PhReferenceObject(item->LocalAddressString);
                    connInfo->LocalAddress = item->LocalAddressString;
                }
                connInfo->LocalPort = item->LocalEndpoint.Port;

                if (item->RemoteAddressString)
                {
                    PhReferenceObject(item->RemoteAddressString);
                    connInfo->RemoteAddress = item->RemoteAddressString;
                }
                connInfo->RemotePort = item->RemoteEndpoint.Port;

                PhDereferenceObject(item);
                filteredCount++;
            }

            PhFree(networkItems);
            PhDereferenceObject(processItems[j]);
        }

        PhFree(processItems);
    }

    // Step 2: Success - assign to output.
    ConnectionList->Connections = connectionInfos;
    ConnectionList->Count = filteredCount;

    return STATUS_SUCCESS;
}

// Process suspension/resumption wrappers
NTSTATUS McpSuspendProcess(
    _In_ HANDLE ProcessId
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;

    // Step 1: Check for admin privileges (required for suspend/resume).
    if (!PhGetOwnTokenAttributes().Elevated)
        return STATUS_PRIVILEGE_NOT_HELD;

    // Step 2: Open process with suspend/resume access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_SUSPEND_RESUME,
        ProcessId
        );

    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Suspend the process.
    status = NtSuspendProcess(processHandle);

    NtClose(processHandle);

    return status;
}

NTSTATUS McpResumeProcess(
    _In_ HANDLE ProcessId
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;

    // Step 1: Check for admin privileges (required for suspend/resume).
    if (!PhGetOwnTokenAttributes().Elevated)
        return STATUS_PRIVILEGE_NOT_HELD;

    // Step 2: Open process with suspend/resume access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_SUSPEND_RESUME,
        ProcessId
        );

    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Resume the process.
    status = NtResumeProcess(processHandle);

    NtClose(processHandle);

    return status;
}

// Job object details wrapper
NTSTATUS McpGetJobDetails(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_JOB_INFO JobInfo
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    HANDLE jobHandle = NULL;
    KPH_LEVEL level;

    memset(JobInfo, 0, sizeof(MCP_JOB_INFO));

    // Step 1: Open process with query access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_LIMITED_INFORMATION,
        ProcessId
        );

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Check KPH level and open job object.
    level = KsiLevel();
    if (level >= KphLevelMed)
    {
        status = KphOpenProcessJob(
            processHandle,
            JOB_OBJECT_QUERY,
            &jobHandle
            );

        if (NT_SUCCESS(status) && status != STATUS_PROCESS_NOT_IN_JOB && jobHandle)
        {
            JobInfo->IsInJob = TRUE;

            // Step 3: Get job name.
            {
                PPH_STRING jobObjectName = NULL;
                PhGetHandleInformation(
                    NtCurrentProcess(),
                    jobHandle,
                    ULONG_MAX,
                    NULL,
                    NULL,
                    NULL,
                    &jobObjectName
                    );
                if (jobObjectName && jobObjectName->Length > 0)
                {
                    PhReferenceObject(jobObjectName);
                    JobInfo->JobName = jobObjectName;
                }
                else if (jobObjectName)
                {
                    PhDereferenceObject(jobObjectName);
                }
            }

            // Step 4: Get job limits.
            {
                JOBOBJECT_BASIC_LIMIT_INFORMATION basicLimits;
                if (NT_SUCCESS(PhGetJobBasicLimits(jobHandle, &basicLimits)))
                {
                    JobInfo->LimitFlags = basicLimits.LimitFlags;
                    JobInfo->BasicLimits = basicLimits;
                }
            }

            if (NT_SUCCESS(PhGetJobExtendedLimits(jobHandle, &JobInfo->ExtendedLimits)))
            {
                // Extended limits retrieved.
            }

            if (NT_SUCCESS(PhGetJobBasicUiRestrictions(jobHandle, &JobInfo->UIRestrictions)))
            {
                // UI restrictions retrieved.
            }
        }
        else if (status == STATUS_PROCESS_NOT_IN_JOB)
        {
            JobInfo->IsInJob = FALSE;
            status = STATUS_SUCCESS;
        }
    }
    else
    {
        // KPH not available, use NtIsProcessInJob.
        status = NtIsProcessInJob(processHandle, NULL);
        if (NT_SUCCESS(status))
        {
            JobInfo->IsInJob = (status == STATUS_PROCESS_IN_JOB);
        }
    }

    if (jobHandle)
        NtClose(jobHandle);
    NtClose(processHandle);

    JobInfo->ProcessId = ProcessId;

    return STATUS_SUCCESS;
}

// Job member enumeration wrapper
NTSTATUS McpListJobMembers(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_JOB_MEMBER_LIST MemberList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    HANDLE jobHandle = NULL;
    KPH_LEVEL level;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    HANDLE* siblingProcessIds = NULL;
    ULONG i;
    ULONG siblingCount = 0;

    memset(MemberList, 0, sizeof(MCP_JOB_MEMBER_LIST));

    // Step 1: Get job details to find the job handle.
    {
        MCP_JOB_INFO jobInfo;
        status = McpGetJobDetails(ProcessId, &jobInfo);
        if (!NT_SUCCESS(status) || !jobInfo.IsInJob)
        {
            McpFreeJobInfo(&jobInfo);
            return status;
        }
        McpFreeJobInfo(&jobInfo);
    }

    // Step 2: Open process and job.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_LIMITED_INFORMATION,
        ProcessId
        );

    if (!NT_SUCCESS(status))
        return status;

    level = KsiLevel();
    if (level >= KphLevelMed)
    {
        status = KphOpenProcessJob(
            processHandle,
            JOB_OBJECT_QUERY,
            &jobHandle
            );

        if (!NT_SUCCESS(status) || status == STATUS_PROCESS_NOT_IN_JOB || !jobHandle)
        {
            NtClose(processHandle);
            return status == STATUS_PROCESS_NOT_IN_JOB ? STATUS_SUCCESS : status;
        }
    }
    else
    {
        // KPH is required for job member enumeration - we can't enumerate members without it
        // Return clear error instead of empty list to indicate the operation cannot be performed
        NtClose(processHandle);
        return STATUS_NOT_SUPPORTED;
    }

    // Step 3: Enumerate all processes and check which ones are in the same job.
    PhEnumProcessItems(&processItems, &numberOfProcessItems);

    // First pass: count siblings.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (!processItems[i])
            continue;

        if (processItems[i]->ProcessId == ProcessId)
            continue; // Skip the target process itself.

        // Check if this process is in the same job.
        {
            HANDLE checkProcessHandle = NULL;
            HANDLE checkJobHandle = NULL;
            NTSTATUS checkStatus;
            BOOLEAN isInSameJob = FALSE;

            checkStatus = PhOpenProcess(
                &checkProcessHandle,
                PROCESS_QUERY_LIMITED_INFORMATION,
                processItems[i]->ProcessId
                );

            if (NT_SUCCESS(checkStatus))
            {
                checkStatus = KphOpenProcessJob(
                    checkProcessHandle,
                    JOB_OBJECT_QUERY,
                    &checkJobHandle
                    );

                if (NT_SUCCESS(checkStatus) && checkJobHandle)
                {
                    // Compare job objects using PhCompareObjects to check if they refer to the same object
                    if (NT_SUCCESS(PhCompareObjects(checkJobHandle, jobHandle)))
                    {
                        isInSameJob = TRUE;
                    }
                }

                if (checkJobHandle)
                    NtClose(checkJobHandle);
                NtClose(checkProcessHandle);
                
                if (isInSameJob)
                {
                    siblingCount++;
                }
            }
        }
    }

    if (siblingCount > 0)
    {
        siblingProcessIds = PhAllocate(siblingCount * sizeof(HANDLE));
        if (!siblingProcessIds)
        {
            for (i = 0; i < numberOfProcessItems; i++)
            {
                if (processItems[i])
                    PhDereferenceObject(processItems[i]);
            }
            PhFree(processItems);
            NtClose(jobHandle);
            NtClose(processHandle);
            return STATUS_NO_MEMORY;
        }

        // Second pass: collect sibling process IDs.
        siblingCount = 0;
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (!processItems[i])
                continue;

            if (processItems[i]->ProcessId == ProcessId)
                continue;

            {
                HANDLE checkProcessHandle = NULL;
                HANDLE checkJobHandle = NULL;
                NTSTATUS checkStatus;
                BOOLEAN isInSameJob = FALSE;

                checkStatus = PhOpenProcess(
                    &checkProcessHandle,
                    PROCESS_QUERY_LIMITED_INFORMATION,
                    processItems[i]->ProcessId
                    );

                if (NT_SUCCESS(checkStatus))
                {
                    checkStatus = KphOpenProcessJob(
                        checkProcessHandle,
                        JOB_OBJECT_QUERY,
                        &checkJobHandle
                        );

                    if (NT_SUCCESS(checkStatus) && checkJobHandle)
                    {
                        // Compare job objects using PhCompareObjects to check if they refer to the same object
                        if (NT_SUCCESS(PhCompareObjects(checkJobHandle, jobHandle)))
                        {
                            isInSameJob = TRUE;
                        }
                    }

                    if (checkJobHandle)
                        NtClose(checkJobHandle);
                    NtClose(checkProcessHandle);
                    
                    if (isInSameJob)
                    {
                        siblingProcessIds[siblingCount++] = processItems[i]->ProcessId;
                    }
                }
            }
        }
    }

    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    PhFree(processItems);

    if (jobHandle)
        NtClose(jobHandle);
    NtClose(processHandle);

    MemberList->ProcessIds = siblingProcessIds;
    MemberList->Count = siblingCount;

    return STATUS_SUCCESS;
}

// Minidump capture wrapper
NTSTATUS McpCaptureMinidump(
    _In_ HANDLE ProcessId,
    _In_ ULONG DumpType, // 0=minimal, 1=normal, 2=full
    _In_opt_ PPH_STRING OutputPath,
    _Out_ PPH_STRING* DumpFilePath
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    HANDLE fileHandle = NULL;
    PPH_STRING dumpPath = NULL;
    MINIDUMP_TYPE dumpTypeFlags = 0;
    ULONG accessMask = PROCESS_QUERY_INFORMATION | PROCESS_VM_READ;

    *DumpFilePath = NULL;

    // Step 1: Map dump type to flags.
    switch (DumpType)
    {
    case 0: // Minimal
        dumpTypeFlags =
            MiniDumpWithDataSegs |
            MiniDumpWithUnloadedModules |
            MiniDumpWithProcessThreadData |
            MiniDumpWithThreadInfo |
            MiniDumpIgnoreInaccessibleMemory;
        break;
    case 1: // Normal
        dumpTypeFlags =
            MiniDumpWithDataSegs |
            MiniDumpWithHandleData |
            MiniDumpScanMemory |
            MiniDumpWithUnloadedModules |
            MiniDumpWithProcessThreadData |
            MiniDumpWithFullMemoryInfo |
            MiniDumpWithThreadInfo |
            MiniDumpIgnoreInaccessibleMemory |
            MiniDumpWithTokenInformation;
        break;
    case 2: // Full
        dumpTypeFlags =
            MiniDumpWithDataSegs |
            MiniDumpWithFullMemory |
            MiniDumpWithHandleData |
            MiniDumpWithUnloadedModules |
            MiniDumpWithIndirectlyReferencedMemory |
            MiniDumpWithProcessThreadData |
            MiniDumpWithFullMemoryInfo |
            MiniDumpWithThreadInfo |
            MiniDumpIgnoreInaccessibleMemory |
            MiniDumpWithTokenInformation |
            MiniDumpWithAvxXStateContext;
        break;
    default:
        return STATUS_INVALID_PARAMETER;
    }

    // Step 2: Generate output path if not provided.
    if (!OutputPath)
    {
        PPH_STRING tempDirectory = NULL;
        PPH_STRING processName = NULL;
        PPH_STRING timestamp = NULL;
        LARGE_INTEGER systemTime;
        SYSTEMTIME localSystemTime;
        PPH_STRING dateStr = NULL;
        PPH_STRING timeStr = NULL;

        PhQuerySystemTime(&systemTime);
        PhLargeIntegerToLocalSystemTime(&localSystemTime, &systemTime);
        
        // Format as yyyyMMdd_HHmmss
        dateStr = PhFormatDate(&localSystemTime, L"yyyyMMdd");
        timeStr = PhFormatTime(&localSystemTime, L"HHmmss");
        if (dateStr && timeStr)
        {
            timestamp = PhFormatString(L"%s_%s", PhGetString(dateStr), PhGetString(timeStr));
        }
        if (dateStr)
            PhDereferenceObject(dateStr);
        if (timeStr)
            PhDereferenceObject(timeStr);
        if (!timestamp)
            timestamp = PhCreateString(L"unknown");

        // Get process name for filename.
        {
            PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(ProcessId);
            if (processItem && processItem->ProcessName)
            {
                PhReferenceObject(processItem->ProcessName);
                processName = processItem->ProcessName;
            }
            if (processItem)
                PhDereferenceObject(processItem);
        }

        if (!processName)
            processName = PhCreateString(L"process");

        // Get temp directory and build dump path
        {
            PPH_STRING fileNamePart = PhFormatString(
                L"%s_%lu_%s.dmp",
                PhGetString(processName),
                HandleToUlong(ProcessId),
                PhGetString(timestamp)
                );
            if (fileNamePart)
            {
                PH_STRINGREF fileNameRef = fileNamePart->sr;
                tempDirectory = PhGetTemporaryDirectory(&fileNameRef);
                PhDereferenceObject(fileNamePart);
                dumpPath = tempDirectory;
            }
            else
            {
                tempDirectory = PhGetTemporaryDirectory(NULL);
                if (tempDirectory)
                {
                    dumpPath = PhFormatString(
                        L"%s\\%s_%lu_%s.dmp",
                        PhGetString(tempDirectory),
                        PhGetString(processName),
                        HandleToUlong(ProcessId),
                        PhGetString(timestamp)
                        );
                    PhDereferenceObject(tempDirectory);
                    tempDirectory = NULL;
                }
            }
        }

        if (processName)
            PhDereferenceObject(processName);
        if (timestamp)
            PhDereferenceObject(timestamp);
        if (tempDirectory)
            PhDereferenceObject(tempDirectory);
    }
    else
    {
        PhReferenceObject(OutputPath);
        dumpPath = OutputPath;
    }

    // Step 3: Open process.
    status = PhOpenProcess(
        &processHandle,
        accessMask,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        PhDereferenceObject(dumpPath);
        return status;
    }

    // Step 4: Create dump file.
    {
        IO_STATUS_BLOCK ioStatusBlock;
        UNICODE_STRING fileName;
        OBJECT_ATTRIBUTES objectAttributes;

        PhStringRefToUnicodeString(&dumpPath->sr, &fileName);

        InitializeObjectAttributes(
            &objectAttributes,
            &fileName,
            OBJ_CASE_INSENSITIVE,
            NULL,
            NULL
            );

        status = NtCreateFile(
            &fileHandle,
            FILE_GENERIC_WRITE,
            &objectAttributes,
            &ioStatusBlock,
            NULL,
            FILE_ATTRIBUTE_NORMAL,
            FILE_SHARE_READ,
            FILE_OVERWRITE_IF,
            FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
            NULL,
            0
            );
    }

    if (!NT_SUCCESS(status))
    {
        NtClose(processHandle);
        PhDereferenceObject(dumpPath);
        return status;
    }

    // Step 5: Write minidump.
    {
        HRESULT hrStatus;

        hrStatus = PhWriteMiniDumpProcess(
            processHandle,
            ProcessId,
            fileHandle,
            dumpTypeFlags,
            NULL,
            NULL,
            NULL
            );

        if (HR_FAILED(hrStatus))
        {
            status = PhDosErrorToNtStatus(HRESULT_CODE(hrStatus));
        }
        else
        {
            status = STATUS_SUCCESS;
        }
    }

    NtClose(fileHandle);
    NtClose(processHandle);

    if (NT_SUCCESS(status))
    {
        *DumpFilePath = dumpPath;
    }
    else
    {
        PhDereferenceObject(dumpPath);
    }

    return status;
}

// Memory query wrapper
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

// Services by process wrapper
NTSTATUS McpListServicesByProcess(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeConfig, // default false for backward compatibility
    _Out_ PMCP_SERVICE_LIST ServiceList
    )
{
    NTSTATUS status;
    LPENUM_SERVICE_STATUS_PROCESS services = NULL;
    ULONG numberOfServices = 0;
    PMCP_SERVICE_INFO serviceInfos = NULL;
    ULONG i;
    ULONG filteredCount = 0;

    memset(ServiceList, 0, sizeof(MCP_SERVICE_LIST));

    // Step 1: Enumerate all services.
    status = PhEnumServices(&services, &numberOfServices);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Count services for the target process.
    for (i = 0; i < numberOfServices; i++)
    {
        if (UlongToHandle(services[i].ServiceStatusProcess.dwProcessId) == ProcessId)
        {
            filteredCount++;
        }
    }

    if (filteredCount == 0)
    {
        PhFree(services);
        return STATUS_SUCCESS;
    }

    // Step 3: Allocate and populate service info.
    serviceInfos = PhAllocate(filteredCount * sizeof(MCP_SERVICE_INFO));
    if (!serviceInfos)
    {
        PhFree(services);
        return STATUS_NO_MEMORY;
    }

    filteredCount = 0;
    for (i = 0; i < numberOfServices; i++)
    {
        if (UlongToHandle(services[i].ServiceStatusProcess.dwProcessId) == ProcessId)
        {
            PMCP_SERVICE_INFO serviceInfo = &serviceInfos[filteredCount];
            HANDLE serviceHandle = NULL;

            memset(serviceInfo, 0, sizeof(MCP_SERVICE_INFO));

            serviceInfo->ServiceName = PhCreateString(services[i].lpServiceName);
            if (services[i].lpDisplayName)
            {
                serviceInfo->DisplayName = PhCreateString(services[i].lpDisplayName);
            }
            serviceInfo->ProcessId = ProcessId;
            serviceInfo->State = services[i].ServiceStatusProcess.dwCurrentState;
            serviceInfo->ServiceType = services[i].ServiceStatusProcess.dwServiceType;

            // Step 4: If includeConfig is true, query additional config.
            if (IncludeConfig)
            {
            // Open service handle for config queries.
            {
                SC_HANDLE serviceHandleValue = NULL;
                status = PhOpenService(
                    &serviceHandleValue,
                    SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS,
                    services[i].lpServiceName
                    );
                serviceHandle = serviceHandleValue;
            }

                if (NT_SUCCESS(status))
                {
                    LPQUERY_SERVICE_CONFIG serviceConfig = NULL;

                    // Query basic service config.
                    status = PhGetServiceConfig(serviceHandle, &serviceConfig);
                    if (NT_SUCCESS(status) && serviceConfig)
                    {
                        if (serviceConfig->lpBinaryPathName)
                            serviceInfo->BinaryPathName = PhCreateString(serviceConfig->lpBinaryPathName);
                        serviceInfo->StartType = serviceConfig->dwStartType;
                        serviceInfo->HasStartType = TRUE;
                        serviceInfo->ErrorControl = serviceConfig->dwErrorControl;
                        serviceInfo->HasErrorControl = TRUE;
                        if (serviceConfig->lpServiceStartName && serviceConfig->lpServiceStartName[0] != L'\0')
                            serviceInfo->ServiceAccount = PhCreateString(serviceConfig->lpServiceStartName);

                        // Query dependencies.
                        if (serviceConfig->lpDependencies && serviceConfig->lpDependencies[0] != L'\0')
                        {
                            PWSTR depPtr = serviceConfig->lpDependencies;
                            ULONG depCount = 0;
                            PPH_STRING* dependencies = NULL;
                            ULONG depCapacity = 8;

                            // Count dependencies.
                            while (*depPtr != L'\0')
                            {
                                SIZE_T depLen = wcslen(depPtr);
                                if (depLen > 0)
                                    depCount++;
                                depPtr += depLen + 1;
                            }

                            if (depCount > 0)
                            {
                                dependencies = PhAllocate(depCount * sizeof(PPH_STRING));
                                if (dependencies)
                                {
                                    depPtr = serviceConfig->lpDependencies;
                                    ULONG depIdx = 0;
                                    while (*depPtr != L'\0' && depIdx < depCount)
                                    {
                                        SIZE_T depLen = wcslen(depPtr);
                                        if (depLen > 0)
                                        {
                                            dependencies[depIdx] = PhCreateString(depPtr);
                                            depIdx++;
                                        }
                                        depPtr += depLen + 1;
                                    }
                                    serviceInfo->Dependencies = dependencies;
                                    serviceInfo->DependencyCount = depIdx;
                                }
                            }

                            PhFree(serviceConfig);
                        }
                        else
                        {
                            PhFree(serviceConfig);
                        }
                    }

                    // Query service config2 for description and delayed auto-start.
                    {
                        PPH_STRING description = NULL;
                        BOOLEAN delayedAutoStart = FALSE;

                        // Get description using helper function.
                        description = PhGetServiceDescription(serviceHandle);
                        if (description)
                        {
                            serviceInfo->Description = description;
                        }

                        // Get delayed auto-start using helper function.
                        if (PhGetServiceDelayedAutoStart(serviceHandle, &delayedAutoStart))
                        {
                            serviceInfo->DelayedAutoStart = delayedAutoStart;
                            serviceInfo->HasDelayedAutoStart = TRUE;
                        }

                        // Query trigger info if available (Windows 7+).
                        // Note: Trigger info is complex, so we'll skip it for now.
                        // Could be added later if needed.
                    }

                    NtClose(serviceHandle);
                }
                // If service handle open fails, continue without config (graceful degradation).
            }

            filteredCount++;
        }
    }

    PhFree(services);

    ServiceList->Services = serviceInfos;
    ServiceList->Count = filteredCount;

    return STATUS_SUCCESS;
}

// Module search wrapper
NTSTATUS McpSearchModules(
    _In_ PPH_STRING ModuleName,
    _In_opt_ PPH_STRING ModuleHash,
    _In_opt_ HANDLE ProcessIdFilter,
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    PMCP_MODULE_SEARCH_MATCH matches = NULL;
    ULONG matchCount = 0;
    ULONG matchCapacity = 0;
    ULONG i;

    memset(SearchResult, 0, sizeof(MCP_MODULE_SEARCH_RESULT));

    // Step 1: Enumerate processes (all or filtered).
    if (ProcessIdFilter)
    {
        PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(ProcessIdFilter);
        if (!processItem)
            return STATUS_NOT_FOUND;

        processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
        if (!processItems)
        {
            PhDereferenceObject(processItem);
            return STATUS_NO_MEMORY;
        }
        processItems[0] = processItem;
        numberOfProcessItems = 1;
    }
    else
    {
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
    }

    if (numberOfProcessItems == 0)
    {
        if (ProcessIdFilter)
            PhFree(processItems);
        return STATUS_SUCCESS;
    }

    // Step 1.5: Check if hash matching is requested (not yet implemented).
    if (ModuleHash)
    {
        // Hash matching is not yet implemented - return clear error
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        if (ProcessIdFilter)
            PhFree(processItems);
        else
            PhFree(processItems);
        return STATUS_NOT_IMPLEMENTED;
    }

    matchCapacity = 16;
    matches = PhAllocate(matchCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
    if (!matches)
    {
        // Cleanup process items
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        if (ProcessIdFilter)
            PhFree(processItems);
        else
            PhFree(processItems);
        return STATUS_NO_MEMORY;
    }

    // Step 2: Search each process for matching modules.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        PPH_PROCESS_ITEM processItem = processItems[i];
        MCP_MODULE_LIST moduleList;
        ULONG j;

        if (!processItem)
            continue;

        // Step 3: Get modules for this process.
        status = McpListModules(processItem->ProcessId, &moduleList);
        if (!NT_SUCCESS(status))
            continue;

        // Step 4: Search modules for matches.
        for (j = 0; j < moduleList.Count; j++)
        {
            PMCP_MODULE_INFO moduleInfo = &moduleList.Modules[j];
            BOOLEAN nameMatches = FALSE;

            // Check name match (prefix or exact).
            if (moduleInfo->BaseName)
            {
                if (PhFindStringInStringRef(&moduleInfo->BaseName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                    nameMatches = TRUE;
            }
            if (!nameMatches && moduleInfo->FileName)
            {
                if (PhFindStringInStringRef(&moduleInfo->FileName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                    nameMatches = TRUE;
            }

            if (!nameMatches)
                continue;

            // Hash matching is checked earlier and returns STATUS_NOT_IMPLEMENTED if requested
            // No need to check here since we've already validated

            // Step 5: Add match.
            if (matchCount >= matchCapacity)
            {
                ULONG newCapacity = matchCapacity * 2;
                PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(matches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                if (!newMatches)
                {
                    // Out of memory, break.
                    break;
                }
                matches = newMatches;
                matchCapacity = newCapacity;
            }

            {
                PMCP_MODULE_SEARCH_MATCH match = &matches[matchCount];

                memset(match, 0, sizeof(MCP_MODULE_SEARCH_MATCH));

                match->ProcessId = processItem->ProcessId;
                if (processItem->ProcessName)
                {
                    PhReferenceObject(processItem->ProcessName);
                    match->ProcessName = processItem->ProcessName;
                }

                // Allocate new module info structure.
                match->ModuleInfo = PhAllocate(sizeof(MCP_MODULE_INFO));
                if (match->ModuleInfo)
                {
                    memset(match->ModuleInfo, 0, sizeof(MCP_MODULE_INFO));
                    match->ModuleInfo->BaseAddress = moduleInfo->BaseAddress;
                    match->ModuleInfo->Size = moduleInfo->Size;
                    match->ModuleInfo->LoadCount = moduleInfo->LoadCount;
                    match->ModuleInfo->EntryPoint = moduleInfo->EntryPoint;

                    if (moduleInfo->FileName)
                    {
                        PhReferenceObject(moduleInfo->FileName);
                        match->ModuleInfo->FileName = moduleInfo->FileName;
                    }
                    if (moduleInfo->BaseName)
                    {
                        PhReferenceObject(moduleInfo->BaseName);
                        match->ModuleInfo->BaseName = moduleInfo->BaseName;
                    }
                }

                // Note: VersionInfo and CompanyName would require reading file version info.
                // This can be enhanced later.

                matchCount++;
            }
        }

        McpFreeModuleList(&moduleList);
    }

    // Step 6: Cleanup process items.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    PhFree(processItems);

    SearchResult->Matches = matches;
    SearchResult->Count = matchCount;

    return STATUS_SUCCESS;
}

// Context structure for window enumeration
typedef struct _MCP_ENUM_WINDOW_CONTEXT
{
    HANDLE ProcessId;
    PMCP_WINDOW_INFO Windows;
    ULONG* Count;
    ULONG* Capacity;
} MCP_ENUM_WINDOW_CONTEXT, *PMCP_ENUM_WINDOW_CONTEXT;

// Window enumeration callback (file scope for MSVC compatibility)
_Function_class_(PH_WINDOW_ENUM_CALLBACK)
static BOOLEAN NTAPI McpEnumWindowProc(
    _In_ HWND WindowHandle,
    _In_opt_ PVOID Context
    )
    {
        PMCP_ENUM_WINDOW_CONTEXT context = (PMCP_ENUM_WINDOW_CONTEXT)Context;
        CLIENT_ID clientId;
        WCHAR className[256];
        WCHAR windowText[512];
        LONG style;
        LONG exStyle;
        HWND parentWindow;
        HWND childWindow;
        ULONG childCount = 0;
        ULONG_PTR* childHandles = NULL;

        // Get client ID (process/thread).
        if (!NT_SUCCESS(PhGetWindowClientId(WindowHandle, &clientId)))
            return TRUE; // Continue enumeration.

        // Filter by process ID.
        if (clientId.UniqueProcess != context->ProcessId)
            return TRUE;

        // Resize array if needed.
        if (*context->Count >= *context->Capacity)
        {
            ULONG newCapacity = *context->Capacity * 2;
            PMCP_WINDOW_INFO newWindows = PhReAllocate(context->Windows, newCapacity * sizeof(MCP_WINDOW_INFO));
            if (!newWindows)
                return FALSE; // Stop enumeration.
            context->Windows = newWindows;
            *context->Capacity = newCapacity;
        }

        {
            PMCP_WINDOW_INFO windowInfo = &context->Windows[*context->Count];

            memset(windowInfo, 0, sizeof(MCP_WINDOW_INFO));

            windowInfo->WindowHandle = (ULONG_PTR)WindowHandle;
            windowInfo->ProcessId = clientId.UniqueProcess;
            windowInfo->ThreadId = clientId.UniqueThread;

            // Get window text.
            {
                PPH_STRING windowTextStr = NULL;
                PhGetWindowTextEx(WindowHandle, PH_GET_WINDOW_TEXT_INTERNAL, &windowTextStr);
                if (windowTextStr)
                {
                    windowInfo->Title = windowTextStr;
                }
            }

            // Get class name.
            if (GetClassName(WindowHandle, className, RTL_NUMBER_OF(className)) > 0)
            {
                windowInfo->ClassName = PhCreateString(className);
            }

            // Get styles.
            style = (LONG)GetWindowLongPtr(WindowHandle, GWL_STYLE);
            exStyle = (LONG)GetWindowLongPtr(WindowHandle, GWL_EXSTYLE);
            windowInfo->Style = (ULONG)style;
            windowInfo->ExtendedStyle = (ULONG)exStyle;

            // Get parent.
            parentWindow = GetParent(WindowHandle);
            if (parentWindow)
            {
                windowInfo->ParentHandle = (ULONG_PTR)parentWindow;
            }

            // Count children.
            childWindow = GetWindow(WindowHandle, GW_CHILD);
            while (childWindow)
            {
                childCount++;
                childWindow = GetWindow(childWindow, GW_HWNDNEXT);
            }

            if (childCount > 0)
            {
                childHandles = PhAllocate(childCount * sizeof(ULONG_PTR));
                if (childHandles)
                {
                    ULONG idx = 0;
                    childWindow = GetWindow(WindowHandle, GW_CHILD);
                    while (childWindow && idx < childCount)
                    {
                        childHandles[idx++] = (ULONG_PTR)childWindow;
                        childWindow = GetWindow(childWindow, GW_HWNDNEXT);
                    }
                    windowInfo->ChildHandles = childHandles;
                    windowInfo->ChildCount = childCount;
                }
                else
                {
                    // Allocation failed - don't set ChildCount if we don't have handles
                    windowInfo->ChildHandles = NULL;
                    windowInfo->ChildCount = 0;
                }
            }
            else
            {
                windowInfo->ChildHandles = NULL;
                windowInfo->ChildCount = 0;
            }

            // Z-order is relative position in enumeration (approximate).
            windowInfo->ZOrder = *context->Count;

            (*context->Count)++;
        }

        return TRUE; // Continue enumeration.
}

// Window tree wrapper
NTSTATUS McpGetWindowTree(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_WINDOW_TREE WindowTree
    )
{
    NTSTATUS status;
    PMCP_WINDOW_INFO windows = NULL;
    ULONG windowCount = 0;
    ULONG windowCapacity = 0;

    memset(WindowTree, 0, sizeof(MCP_WINDOW_TREE));

    // Step 1: Enumerate windows.
    {
        MCP_ENUM_WINDOW_CONTEXT context;

        windowCapacity = 32;
        windows = PhAllocate(windowCapacity * sizeof(MCP_WINDOW_INFO));
        if (!windows)
            return STATUS_NO_MEMORY;

        context.ProcessId = ProcessId;
        context.Windows = windows;
        context.Count = &windowCount;
        context.Capacity = &windowCapacity;

        // Enumerate top-level windows using System Informer API.
        PhEnumWindows(McpEnumWindowProc, &context);

        // Also enumerate message-only windows.
        {
            HWND messageWindow = NULL;
            while ((messageWindow = FindWindowEx(HWND_MESSAGE, messageWindow, NULL, NULL)) != NULL)
            {
                McpEnumWindowProc(messageWindow, &context);
            }
        }
        
        // Use context.Windows (which may have been reallocated) instead of the original windows pointer
        WindowTree->Windows = context.Windows;
        WindowTree->Count = windowCount;
    }

    return STATUS_SUCCESS;
}

// Free functions for new structures
VOID McpFreeFileHandleList(
    _Inout_ PMCP_FILE_HANDLE_LIST FileHandleList
    )
{
    ULONG i;

    if (!FileHandleList || !FileHandleList->FileHandles)
        return;

    for (i = 0; i < FileHandleList->Count; i++)
    {
        if (FileHandleList->FileHandles[i].FilePath)
            PhDereferenceObject(FileHandleList->FileHandles[i].FilePath);
        if (FileHandleList->FileHandles[i].LockInfo)
            PhDereferenceObject(FileHandleList->FileHandles[i].LockInfo);
    }

    PhFree(FileHandleList->FileHandles);
    FileHandleList->FileHandles = NULL;
    FileHandleList->Count = 0;
}

VOID McpFreeNetworkConnectionList(
    _Inout_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    )
{
    ULONG i;

    if (!ConnectionList || !ConnectionList->Connections)
        return;

    for (i = 0; i < ConnectionList->Count; i++)
    {
        if (ConnectionList->Connections[i].LocalAddress)
            PhDereferenceObject(ConnectionList->Connections[i].LocalAddress);
        if (ConnectionList->Connections[i].RemoteAddress)
            PhDereferenceObject(ConnectionList->Connections[i].RemoteAddress);
    }

    PhFree(ConnectionList->Connections);
    ConnectionList->Connections = NULL;
    ConnectionList->Count = 0;
}

VOID McpFreeJobInfo(
    _Inout_ PMCP_JOB_INFO JobInfo
    )
{
    if (!JobInfo)
        return;

    if (JobInfo->JobName)
        PhDereferenceObject(JobInfo->JobName);
    if (JobInfo->SiblingProcessIds)
        PhFree(JobInfo->SiblingProcessIds);

    memset(JobInfo, 0, sizeof(MCP_JOB_INFO));
}

VOID McpFreeJobMemberList(
    _Inout_ PMCP_JOB_MEMBER_LIST MemberList
    )
{
    if (!MemberList || !MemberList->ProcessIds)
        return;

    PhFree(MemberList->ProcessIds);
    MemberList->ProcessIds = NULL;
    MemberList->Count = 0;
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

VOID McpFreeServiceList(
    _Inout_ PMCP_SERVICE_LIST ServiceList
    )
{
    ULONG i;

    if (!ServiceList || !ServiceList->Services)
        return;

    for (i = 0; i < ServiceList->Count; i++)
    {
        PMCP_SERVICE_INFO serviceInfo = &ServiceList->Services[i];

        if (serviceInfo->ServiceName)
            PhDereferenceObject(serviceInfo->ServiceName);
        if (serviceInfo->DisplayName)
            PhDereferenceObject(serviceInfo->DisplayName);
        if (serviceInfo->Description)
            PhDereferenceObject(serviceInfo->Description);
        if (serviceInfo->BinaryPathName)
            PhDereferenceObject(serviceInfo->BinaryPathName);
        if (serviceInfo->ServiceAccount)
            PhDereferenceObject(serviceInfo->ServiceAccount);
        if (serviceInfo->TriggerInfo)
            PhDereferenceObject(serviceInfo->TriggerInfo);
        if (serviceInfo->Dependencies)
        {
            ULONG j;
            for (j = 0; j < serviceInfo->DependencyCount; j++)
            {
                if (serviceInfo->Dependencies[j])
                    PhDereferenceObject(serviceInfo->Dependencies[j]);
            }
            PhFree(serviceInfo->Dependencies);
        }
    }

    PhFree(ServiceList->Services);
    ServiceList->Services = NULL;
    ServiceList->Count = 0;
}

VOID McpFreeWindowTree(
    _Inout_ PMCP_WINDOW_TREE WindowTree
    )
{
    ULONG i;

    if (!WindowTree || !WindowTree->Windows)
        return;

    for (i = 0; i < WindowTree->Count; i++)
    {
        if (WindowTree->Windows[i].Title)
            PhDereferenceObject(WindowTree->Windows[i].Title);
        if (WindowTree->Windows[i].ClassName)
            PhDereferenceObject(WindowTree->Windows[i].ClassName);
        if (WindowTree->Windows[i].ChildHandles)
            PhFree(WindowTree->Windows[i].ChildHandles);
    }

    PhFree(WindowTree->Windows);
    WindowTree->Windows = NULL;
    WindowTree->Count = 0;
}

VOID McpFreeModuleSearchResult(
    _Inout_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    ULONG i;

    if (!SearchResult || !SearchResult->Matches)
        return;

    for (i = 0; i < SearchResult->Count; i++)
    {
        if (SearchResult->Matches[i].ProcessName)
            PhDereferenceObject(SearchResult->Matches[i].ProcessName);
        if (SearchResult->Matches[i].ModuleInfo)
        {
            if (SearchResult->Matches[i].ModuleInfo->FileName)
                PhDereferenceObject(SearchResult->Matches[i].ModuleInfo->FileName);
            if (SearchResult->Matches[i].ModuleInfo->BaseName)
                PhDereferenceObject(SearchResult->Matches[i].ModuleInfo->BaseName);
            PhFree(SearchResult->Matches[i].ModuleInfo);
        }
        if (SearchResult->Matches[i].VersionInfo)
            PhDereferenceObject(SearchResult->Matches[i].VersionInfo);
        if (SearchResult->Matches[i].CompanyName)
            PhDereferenceObject(SearchResult->Matches[i].CompanyName);
    }

    PhFree(SearchResult->Matches);
    SearchResult->Matches = NULL;
    SearchResult->Count = 0;
}

// Module export query wrapper
NTSTATUS McpQueryModuleExports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _Out_ PMCP_MODULE_EXPORT_LIST ExportList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PPH_STRING resolvedModulePath = NULL;
    PH_MAPPED_IMAGE mappedImage;
    PH_REMOTE_MAPPED_IMAGE remoteMappedImage;
    PH_MAPPED_IMAGE_EXPORTS exports;
    BOOLEAN useRemoteImage = FALSE;
    BOOLEAN mappedImageInitialized = FALSE;
    BOOLEAN remoteImageInitialized = FALSE;
    PMCP_MODULE_EXPORT_INFO exportInfos = NULL;
    ULONG exportCapacity = 0;
    ULONG i;

    memset(ExportList, 0, sizeof(MCP_MODULE_EXPORT_LIST));
    memset(&mappedImage, 0, sizeof(mappedImage));
    memset(&remoteMappedImage, 0, sizeof(remoteMappedImage));
    memset(&exports, 0, sizeof(exports));

    // Step 1: Open process with PROCESS_QUERY_INFORMATION | PROCESS_VM_READ
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Resolve module path if not provided
    if (!ModulePath)
    {
        // Option A: Try to find in module list
        {
            MCP_MODULE_LIST moduleList;
            ULONG j;

            memset(&moduleList, 0, sizeof(moduleList));
            status = McpListModules(ProcessId, &moduleList);
            if (NT_SUCCESS(status))
            {
                for (j = 0; j < moduleList.Count; j++)
                {
                    if (moduleList.Modules[j].BaseAddress == BaseAddress)
                    {
                        if (moduleList.Modules[j].FileName)
                        {
                            PhReferenceObject(moduleList.Modules[j].FileName);
                            resolvedModulePath = moduleList.Modules[j].FileName;
                        }
                        break;
                    }
                }
                McpFreeModuleList(&moduleList);
            }
        }

        // Option B: Use PhGetProcessMappedFileName if still not found
        if (!resolvedModulePath)
        {
            status = PhGetProcessMappedFileName(processHandle, BaseAddress, &resolvedModulePath);
            if (!NT_SUCCESS(status))
            {
                resolvedModulePath = NULL;
            }
        }
    }
    else
    {
        PhReferenceObject(ModulePath);
        resolvedModulePath = ModulePath;
    }

    // Step 3: If modulePath is available, use PhLoadMappedImageEx (preferred)
    if (resolvedModulePath)
    {
        PH_STRINGREF modulePathRef = resolvedModulePath->sr;

        status = PhLoadMappedImageEx(&modulePathRef, NULL, &mappedImage);
        if (NT_SUCCESS(status))
        {
            mappedImageInitialized = TRUE;
            useRemoteImage = FALSE;
        }
        else
        {
            // File-based loading failed, fall back to remote parsing
            useRemoteImage = TRUE;
        }
    }
    else
    {
        // No path available, use remote-memory parsing
        useRemoteImage = TRUE;
    }

    // Step 4: If using remote image, initialize and load
    if (useRemoteImage)
    {
        MEMORY_BASIC_INFORMATION memoryInfo;
        SIZE_T returnLength;

        // Get memory region size
        status = NtQueryVirtualMemory(
            processHandle,
            BaseAddress,
            MemoryBasicInformation,
            &memoryInfo,
            sizeof(memoryInfo),
            &returnLength
            );
        if (!NT_SUCCESS(status))
        {
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }

        status = PhInitializeRemoteMappedImage(&remoteMappedImage, NULL, NULL);
        if (!NT_SUCCESS(status))
        {
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }
        remoteImageInitialized = TRUE;

        status = PhLoadRemoteMappedImagePageSize(
            &remoteMappedImage,
            processHandle,
            BaseAddress,
            memoryInfo.RegionSize
            );
        if (!NT_SUCCESS(status))
        {
            PhUnloadRemoteMappedImage(&remoteMappedImage);
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }

        // For remote images, we need to manually parse exports
        // Get export directory entry
        {
            PIMAGE_DATA_DIRECTORY exportDataDirectory = NULL;
            PVOID exportDirectoryBuffer = NULL;
            ULONG exportDirectorySize = 0;
            PIMAGE_EXPORT_DIRECTORY exportDirectory = NULL;
            PULONG addressTable = NULL;
            PULONG namePointerTable = NULL;
            PUSHORT ordinalTable = NULL;
            ULONG addressTableSize = 0;
            ULONG nameTableSize = 0;
            ULONG ordinalTableSize = 0;

            status = PhGetRemoteMappedImageDataEntry(
                &remoteMappedImage,
                IMAGE_DIRECTORY_ENTRY_EXPORT,
                &exportDataDirectory
                );
            if (!NT_SUCCESS(status) || !exportDataDirectory || exportDataDirectory->VirtualAddress == 0)
            {
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return STATUS_INVALID_IMAGE_FORMAT;
            }

            // Read export directory
            status = PhGetRemoteMappedImageDirectoryEntry(
                &remoteMappedImage,
                IMAGE_DIRECTORY_ENTRY_EXPORT,
                &exportDirectoryBuffer,
                &exportDirectorySize
                );
            if (!NT_SUCCESS(status))
            {
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return status;
            }

            exportDirectory = (PIMAGE_EXPORT_DIRECTORY)exportDirectoryBuffer;

            // Allocate arrays for export info
            exportCapacity = exportDirectory->NumberOfFunctions;
            if (exportCapacity == 0)
            {
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                ExportList->Count = 0;
                return STATUS_SUCCESS;
            }

            exportInfos = PhAllocate(exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));
            if (!exportInfos)
            {
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return STATUS_NO_MEMORY;
            }
            memset(exportInfos, 0, exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));

            // Read address table
            addressTableSize = exportDirectory->NumberOfFunctions * sizeof(ULONG);
            addressTable = PhAllocate(addressTableSize);
            if (!addressTable)
            {
                PhFree(exportInfos);
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return STATUS_NO_MEMORY;
            }

            status = PhReadVirtualMemory(
                processHandle,
                PTR_ADD_OFFSET(BaseAddress, exportDirectory->AddressOfFunctions),
                addressTable,
                addressTableSize,
                NULL
                );
            if (!NT_SUCCESS(status))
            {
                PhFree(addressTable);
                PhFree(exportInfos);
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return status;
            }

            // Read name pointer table and ordinal table if available
            if (exportDirectory->NumberOfNames > 0 && exportDirectory->AddressOfNames != 0)
            {
                nameTableSize = exportDirectory->NumberOfNames * sizeof(ULONG);
                namePointerTable = PhAllocate(nameTableSize);
                if (namePointerTable)
                {
                    status = PhReadVirtualMemory(
                        processHandle,
                        PTR_ADD_OFFSET(BaseAddress, exportDirectory->AddressOfNames),
                        namePointerTable,
                        nameTableSize,
                        NULL
                        );
                    if (!NT_SUCCESS(status))
                    {
                        PhFree(namePointerTable);
                        namePointerTable = NULL;
                    }
                }

                if (exportDirectory->AddressOfNameOrdinals != 0)
                {
                    ordinalTableSize = exportDirectory->NumberOfNames * sizeof(USHORT);
                    ordinalTable = PhAllocate(ordinalTableSize);
                    if (ordinalTable)
                    {
                        status = PhReadVirtualMemory(
                            processHandle,
                            PTR_ADD_OFFSET(BaseAddress, exportDirectory->AddressOfNameOrdinals),
                            ordinalTable,
                            ordinalTableSize,
                            NULL
                            );
                        if (!NT_SUCCESS(status))
                        {
                            PhFree(ordinalTable);
                            ordinalTable = NULL;
                        }
                    }
                }
            }

            // Populate export info array
            {
                ULONG exportIndex = 0;
                ULONG nameIndex;

                for (i = 0; i < exportDirectory->NumberOfFunctions; i++)
                {
                    ULONG rva = addressTable[i];
                    if (rva == 0)
                        continue; // Skip null entries

                    exportInfos[exportIndex].Ordinal = (USHORT)(exportDirectory->Base + i);
                    exportInfos[exportIndex].Address = PTR_ADD_OFFSET(BaseAddress, rva);

                    // Check if this is a forwarded export
                    if (rva >= exportDataDirectory->VirtualAddress &&
                        rva < exportDataDirectory->VirtualAddress + exportDataDirectory->Size)
                    {
                        // This is a forwarded export - read the forwarded name
                        CHAR forwardedNameBuffer[256];
                        SIZE_T bytesRead = 0;

                        status = PhReadVirtualMemory(
                            processHandle,
                            PTR_ADD_OFFSET(BaseAddress, rva),
                            forwardedNameBuffer,
                            sizeof(forwardedNameBuffer) - 1,
                            &bytesRead
                            );
                        if (NT_SUCCESS(status) && bytesRead > 0)
                        {
                            forwardedNameBuffer[bytesRead] = 0;
                            exportInfos[exportIndex].ForwardedName = PhConvertUtf8ToUtf16Ex(forwardedNameBuffer, bytesRead);
                        }
                    }

                    // Find name if available
                    if (namePointerTable && ordinalTable)
                    {
                        for (nameIndex = 0; nameIndex < exportDirectory->NumberOfNames; nameIndex++)
                        {
                            if (ordinalTable[nameIndex] == i)
                            {
                                ULONG nameRva = namePointerTable[nameIndex];
                                CHAR nameBuffer[256];
                                SIZE_T nameBytesRead = 0;

                                status = PhReadVirtualMemory(
                                    processHandle,
                                    PTR_ADD_OFFSET(BaseAddress, nameRva),
                                    nameBuffer,
                                    sizeof(nameBuffer) - 1,
                                    &nameBytesRead
                                    );
                                if (NT_SUCCESS(status) && nameBytesRead > 0)
                                {
                                    nameBuffer[nameBytesRead] = 0;
                                    exportInfos[exportIndex].Name = PhConvertUtf8ToUtf16Ex(nameBuffer, nameBytesRead);
                                }
                                break;
                            }
                        }
                    }

                    exportIndex++;
                }

                ExportList->Exports = exportInfos;
                ExportList->Count = exportIndex;
            }

            // Cleanup
            if (ordinalTable)
                PhFree(ordinalTable);
            if (namePointerTable)
                PhFree(namePointerTable);
            PhFree(addressTable);
            PhFree(exportDirectoryBuffer);
            PhUnloadRemoteMappedImage(&remoteMappedImage);
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return STATUS_SUCCESS;
        }
    }

    // Step 5: Get exports using file-based mapped image
    status = PhGetMappedImageExports(&exports, &mappedImage);
    if (!NT_SUCCESS(status))
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return status;
    }

    // Step 6: Allocate export info array
    exportCapacity = exports.NumberOfEntries;
    if (exportCapacity == 0)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        ExportList->Count = 0;
        return STATUS_SUCCESS;
    }

    exportInfos = PhAllocate(exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));
    if (!exportInfos)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }
    memset(exportInfos, 0, exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));

    // Step 7: Iterate exports and populate array
    {
        ULONG exportIndex = 0;

        for (i = 0; i < exports.NumberOfEntries; i++)
        {
            PH_MAPPED_IMAGE_EXPORT_ENTRY entry;
            PH_MAPPED_IMAGE_EXPORT_FUNCTION function;

            status = PhGetMappedImageExportEntry(&exports, i, &entry);
            if (!NT_SUCCESS(status))
                continue;

            exportInfos[exportIndex].Ordinal = entry.Ordinal;
            if (entry.Name)
            {
                exportInfos[exportIndex].Name = PhConvertUtf8ToUtf16(entry.Name);
            }

            // Get function address and check for forwarding
            status = PhGetMappedImageExportFunction(&exports, entry.Name, entry.Ordinal, &function);
            if (NT_SUCCESS(status))
            {
                exportInfos[exportIndex].Address = function.Function;
                if (function.ForwardedName)
                {
                    exportInfos[exportIndex].ForwardedName = PhConvertUtf8ToUtf16(function.ForwardedName);
                }
            }
            else
            {
                // Fallback: calculate address from RVA
                if (exports.AddressTable && i < exports.ExportDirectory->NumberOfFunctions)
                {
                    ULONG rva = exports.AddressTable[i];
                    if (rva != 0)
                    {
                        exportInfos[exportIndex].Address = PTR_ADD_OFFSET(BaseAddress, rva);
                    }
                }
            }

            exportIndex++;
        }

        ExportList->Exports = exportInfos;
        ExportList->Count = exportIndex;
    }

    // Cleanup
    PhUnloadMappedImage(&mappedImage);
    if (resolvedModulePath)
        PhDereferenceObject(resolvedModulePath);
    NtClose(processHandle);

    return STATUS_SUCCESS;
}

// Free function for module export list
VOID McpFreeModuleExportList(
    _Inout_ PMCP_MODULE_EXPORT_LIST ExportList
    )
{
    ULONG i;

    if (!ExportList || !ExportList->Exports)
        return;

    for (i = 0; i < ExportList->Count; i++)
    {
        if (ExportList->Exports[i].Name)
            PhDereferenceObject(ExportList->Exports[i].Name);
        if (ExportList->Exports[i].ForwardedName)
            PhDereferenceObject(ExportList->Exports[i].ForwardedName);
    }

    PhFree(ExportList->Exports);
    ExportList->Exports = NULL;
    ExportList->Count = 0;
}

// Module import query wrapper
NTSTATUS McpQueryModuleImports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _In_ BOOLEAN IncludeDelayImports,
    _Out_ PMCP_MODULE_IMPORT_LIST ImportList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PPH_STRING resolvedModulePath = NULL;
    PH_MAPPED_IMAGE mappedImage;
    PH_MAPPED_IMAGE_IMPORTS imports;
    BOOLEAN useRemoteImage = FALSE;
    PMCP_MODULE_IMPORT_DLL_INFO importDllInfos = NULL;
    ULONG importDllCapacity = 0;
    ULONG i;

    memset(ImportList, 0, sizeof(MCP_MODULE_IMPORT_LIST));
    memset(&mappedImage, 0, sizeof(mappedImage));
    memset(&imports, 0, sizeof(imports));

    // Step 1: Open process and resolve module path (same logic as exports)
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    if (!ModulePath)
    {
        // Option A: Try to find in module list
        {
            MCP_MODULE_LIST moduleList;
            ULONG j;

            memset(&moduleList, 0, sizeof(moduleList));
            status = McpListModules(ProcessId, &moduleList);
            if (NT_SUCCESS(status))
            {
                for (j = 0; j < moduleList.Count; j++)
                {
                    if (moduleList.Modules[j].BaseAddress == BaseAddress)
                    {
                        if (moduleList.Modules[j].FileName)
                        {
                            PhReferenceObject(moduleList.Modules[j].FileName);
                            resolvedModulePath = moduleList.Modules[j].FileName;
                        }
                        break;
                    }
                }
                McpFreeModuleList(&moduleList);
            }
        }

        // Option B: Use PhGetProcessMappedFileName if still not found
        if (!resolvedModulePath)
        {
            status = PhGetProcessMappedFileName(processHandle, BaseAddress, &resolvedModulePath);
            if (!NT_SUCCESS(status))
            {
                resolvedModulePath = NULL;
            }
        }
    }
    else
    {
        PhReferenceObject(ModulePath);
        resolvedModulePath = ModulePath;
    }

    // Step 2: Map module image using file-based approach (remote parsing not yet implemented for imports)
    if (!resolvedModulePath)
    {
        NtClose(processHandle);
        return STATUS_NOT_SUPPORTED; // Remote import parsing not yet implemented
    }

    {
        PH_STRINGREF modulePathRef = resolvedModulePath->sr;

        status = PhLoadMappedImageEx(&modulePathRef, NULL, &mappedImage);
        if (!NT_SUCCESS(status))
        {
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }
    }

    // Step 3: Get imports using file-based mapped image
    imports.Flags = IncludeDelayImports ? PH_MAPPED_IMAGE_DELAY_IMPORTS : 0;
    status = PhGetMappedImageImports(&imports, &mappedImage);
    if (!NT_SUCCESS(status))
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return status;
    }

    // Step 4: Allocate import DLL info array
    importDllCapacity = imports.NumberOfDlls;
    if (importDllCapacity == 0)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        ImportList->Count = 0;
        return STATUS_SUCCESS;
    }

    importDllInfos = PhAllocate(importDllCapacity * sizeof(MCP_MODULE_IMPORT_DLL_INFO));
    if (!importDllInfos)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }
    memset(importDllInfos, 0, importDllCapacity * sizeof(MCP_MODULE_IMPORT_DLL_INFO));

    // Step 5: Iterate import DLLs
    for (i = 0; i < imports.NumberOfDlls; i++)
    {
        PH_MAPPED_IMAGE_IMPORT_DLL importDll;
        PMCP_MODULE_IMPORT_DLL_INFO dllInfo = &importDllInfos[i];
        PMCP_MODULE_IMPORT_ENTRY_INFO entries = NULL;
        ULONG j;

        status = PhGetMappedImageImportDll(&imports, i, &importDll);
        if (!NT_SUCCESS(status))
            continue;

        if (importDll.Name)
        {
            dllInfo->DllName = PhConvertUtf8ToUtf16(importDll.Name);
        }

        // Step 6: Iterate entries for this DLL
        dllInfo->EntryCount = importDll.NumberOfEntries;
        if (dllInfo->EntryCount > 0)
        {
            entries = PhAllocate(dllInfo->EntryCount * sizeof(MCP_MODULE_IMPORT_ENTRY_INFO));
            if (entries)
            {
                memset(entries, 0, dllInfo->EntryCount * sizeof(MCP_MODULE_IMPORT_ENTRY_INFO));

                for (j = 0; j < importDll.NumberOfEntries; j++)
                {
                    PH_MAPPED_IMAGE_IMPORT_ENTRY entry;

                    status = PhGetMappedImageImportEntry(&importDll, j, &entry);
                    if (NT_SUCCESS(status))
                    {
                        if (entry.Name)
                        {
                            entries[j].Name = PhConvertUtf8ToUtf16(entry.Name);
                            entries[j].Hint = entry.NameHint;
                        }
                        else
                        {
                            entries[j].Ordinal = entry.Ordinal;
                        }
                    }
                }

                dllInfo->Entries = entries;
            }
        }
    }

    ImportList->ImportDlls = importDllInfos;
    ImportList->Count = imports.NumberOfDlls;

    // Cleanup
    PhUnloadMappedImage(&mappedImage);
    if (resolvedModulePath)
        PhDereferenceObject(resolvedModulePath);
    NtClose(processHandle);

    return STATUS_SUCCESS;
}

// Free function for module import list
VOID McpFreeModuleImportList(
    _Inout_ PMCP_MODULE_IMPORT_LIST ImportList
    )
{
    ULONG i, j;

    if (!ImportList || !ImportList->ImportDlls)
        return;

    for (i = 0; i < ImportList->Count; i++)
    {
        if (ImportList->ImportDlls[i].DllName)
            PhDereferenceObject(ImportList->ImportDlls[i].DllName);
        if (ImportList->ImportDlls[i].Entries)
        {
            for (j = 0; j < ImportList->ImportDlls[i].EntryCount; j++)
            {
                if (ImportList->ImportDlls[i].Entries[j].Name)
                    PhDereferenceObject(ImportList->ImportDlls[i].Entries[j].Name);
            }
            PhFree(ImportList->ImportDlls[i].Entries);
        }
    }

    PhFree(ImportList->ImportDlls);
    ImportList->ImportDlls = NULL;
    ImportList->Count = 0;
}

// Static cache for process event monitoring
static MCP_PROCESS_EVENT_CACHE McpProcessEventCache = { 0 };

// Stack trace capture wrapper
NTSTATUS McpCaptureThreadStack(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _In_ ULONG MaxFrames,
    _In_ BOOLEAN IncludeSymbols,
    _Out_ PMCP_STACK_TRACE_LIST StackTraceList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    HANDLE tokenHandle = NULL;
    BOOLEAN hasSeDebugPrivilege = FALSE;
    BOOLEAN isWow64Process = FALSE;
    BOOLEAN isWow64Server = FALSE;
    MCP_THREAD_LIST threadList;
    PMCP_STACK_TRACE_INFO traces = NULL;
    ULONG traceCount = 0;
    ULONG traceCapacity = 0;
    ULONG i;

    memset(StackTraceList, 0, sizeof(MCP_STACK_TRACE_LIST));

    // Step 1: Check if SeDebugPrivilege is enabled
    status = PhOpenProcessToken(
        NtCurrentProcess(),
        TOKEN_QUERY,
        &tokenHandle
        );
    if (NT_SUCCESS(status))
    {
        hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
        NtClose(tokenHandle);
    }

    // Step 2: Open process
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_SUSPEND_RESUME | PROCESS_VM_READ,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Detect process bitness
    status = PhGetProcessIsWow64(processHandle, &isWow64Process);
    if (!NT_SUCCESS(status))
    {
        NtClose(processHandle);
        return status;
    }

#ifdef _WIN64
    isWow64Server = FALSE;
#else
    isWow64Server = TRUE;
#endif

    // Check bitness mismatch: 32-bit server cannot walk 64-bit process
    if (isWow64Server && !isWow64Process)
    {
        NtClose(processHandle);
        return STATUS_INVALID_PARAMETER; // Bitness mismatch
    }

    // Step 4: Try KPH first if available
    {
        BOOLEAN kphAvailable = FALSE;

        // Check if KPH is available
        if (KphCommsIsConnected())
        {
            kphAvailable = TRUE;
        }

        if (kphAvailable)
        {
            // Use KPH for stack capture (no thread suspension needed)
            if (ThreadId)
            {
                // Single thread
                HANDLE threadHandle = NULL;
                PVOID* backTrace = NULL;
                ULONG capturedFrames = 0;

                status = PhOpenThread(
                    &threadHandle,
                    THREAD_QUERY_INFORMATION,
                    ThreadId
                    );
                if (NT_SUCCESS(status))
                {
                    backTrace = PhAllocate(MaxFrames * sizeof(PVOID));
                    if (backTrace)
                    {
                        status = KphCaptureStackBackTraceThread(
                            threadHandle,
                            0, // FramesToSkip
                            MaxFrames,
                            backTrace,
                            &capturedFrames,
                            NULL, // BackTraceHash
                            0 // Flags
                            );

                        if (NT_SUCCESS(status) && capturedFrames > 0)
                        {
                            traceCapacity = 1;
                            traces = PhAllocate(sizeof(MCP_STACK_TRACE_INFO));
                            if (traces)
                            {
                                PMCP_STACK_FRAME_INFO frames = NULL;

                                frames = PhAllocate(capturedFrames * sizeof(MCP_STACK_FRAME_INFO));
                                if (frames)
                                {
                                    ULONG j;

                                    memset(frames, 0, capturedFrames * sizeof(MCP_STACK_FRAME_INFO));

                                    for (j = 0; j < capturedFrames; j++)
                                    {
                                        frames[j].Address = backTrace[j];

                                        // Symbol resolution if requested
                                        if (IncludeSymbols)
                                        {
                                            // TODO: Implement symbol resolution using PhGetSymbolFromAddress
                                            // For now, just store the address
                                        }
                                    }

                                    traces[0].ThreadId = ThreadId;
                                    traces[0].Frames = frames;
                                    traces[0].FrameCount = capturedFrames;
                                    traces[0].ErrorStatus = STATUS_SUCCESS;
                                    traceCount = 1;
                                }
                                else
                                {
                                    PhFree(traces);
                                    traces = NULL;
                                    status = STATUS_NO_MEMORY;
                                }
                            }
                            else
                            {
                                status = STATUS_NO_MEMORY;
                            }
                        }

                        PhFree(backTrace);
                    }

                    NtClose(threadHandle);
                }
            }
            else
            {
                // All threads - enumerate and capture for each
                memset(&threadList, 0, sizeof(threadList));
                status = McpListThreads(ProcessId, &threadList);
                if (NT_SUCCESS(status) && threadList.Count > 0)
                {
                    traceCapacity = threadList.Count;
                    traces = PhAllocate(traceCapacity * sizeof(MCP_STACK_TRACE_INFO));
                    if (traces)
                    {
                        memset(traces, 0, traceCapacity * sizeof(MCP_STACK_TRACE_INFO));

                        for (i = 0; i < threadList.Count; i++)
                        {
                            HANDLE threadHandle = NULL;
                            PVOID* backTrace = NULL;
                            ULONG capturedFrames = 0;

                            status = PhOpenThread(
                                &threadHandle,
                                THREAD_QUERY_INFORMATION,
                                threadList.Threads[i].ThreadId
                                );
                            if (NT_SUCCESS(status))
                            {
                                backTrace = PhAllocate(MaxFrames * sizeof(PVOID));
                                if (backTrace)
                                {
                                    NTSTATUS captureStatus;

                                    captureStatus = KphCaptureStackBackTraceThread(
                                        threadHandle,
                                        0,
                                        MaxFrames,
                                        backTrace,
                                        &capturedFrames,
                                        NULL,
                                        0
                                        );

                                    if (NT_SUCCESS(captureStatus) && capturedFrames > 0)
                                    {
                                        PMCP_STACK_FRAME_INFO frames = NULL;

                                        frames = PhAllocate(capturedFrames * sizeof(MCP_STACK_FRAME_INFO));
                                        if (frames)
                                        {
                                            ULONG j;

                                            memset(frames, 0, capturedFrames * sizeof(MCP_STACK_FRAME_INFO));

                                            for (j = 0; j < capturedFrames; j++)
                                            {
                                                frames[j].Address = backTrace[j];
                                            }

                                            traces[traceCount].ThreadId = threadList.Threads[i].ThreadId;
                                            traces[traceCount].Frames = frames;
                                            traces[traceCount].FrameCount = capturedFrames;
                                            traces[traceCount].ErrorStatus = STATUS_SUCCESS;
                                            traceCount++;
                                        }
                                    }
                                    else
                                    {
                                        traces[traceCount].ThreadId = threadList.Threads[i].ThreadId;
                                        traces[traceCount].ErrorStatus = captureStatus;
                                        traceCount++;
                                    }

                                    PhFree(backTrace);
                                }

                                NtClose(threadHandle);
                            }
                        }
                    }
                    else
                    {
                        status = STATUS_NO_MEMORY;
                    }

                    McpFreeThreadList(&threadList);
                }
            }

            if (NT_SUCCESS(status))
            {
                StackTraceList->Traces = traces;
                StackTraceList->Count = traceCount;
                NtClose(processHandle);
                return STATUS_SUCCESS;
            }
            // If KPH failed, fall through to user-mode stack walking
        }
    }

    // Step 5: Fallback to user-mode stack walking (requires SeDebugPrivilege)
    if (!hasSeDebugPrivilege)
    {
        NtClose(processHandle);
        return STATUS_PRIVILEGE_NOT_HELD; // Explicit error, don't return empty frames
    }

    // User-mode stack walking with thread suspension is complex and requires dbghelp.dll
    // For now, return not implemented (can be enhanced later)
    NtClose(processHandle);
    return STATUS_NOT_IMPLEMENTED; // User-mode stack walking not yet implemented
}

// Free function for stack trace list
VOID McpFreeStackTraceList(
    _Inout_ PMCP_STACK_TRACE_LIST StackTraceList
    )
{
    ULONG i, j;

    if (!StackTraceList || !StackTraceList->Traces)
        return;

    for (i = 0; i < StackTraceList->Count; i++)
    {
        if (StackTraceList->Traces[i].Frames)
        {
            for (j = 0; j < StackTraceList->Traces[i].FrameCount; j++)
            {
                if (StackTraceList->Traces[i].Frames[j].SymbolName)
                    PhDereferenceObject(StackTraceList->Traces[i].Frames[j].SymbolName);
                if (StackTraceList->Traces[i].Frames[j].ModuleName)
                    PhDereferenceObject(StackTraceList->Traces[i].Frames[j].ModuleName);
            }
            PhFree(StackTraceList->Traces[i].Frames);
        }
    }

    PhFree(StackTraceList->Traces);
    StackTraceList->Traces = NULL;
    StackTraceList->Count = 0;
}

// Process event monitoring wrapper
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

// Free function for process event list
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

// Token info dump wrapper
NTSTATUS McpDumpTokenInfo(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeGroups,
    _In_ BOOLEAN IncludePrivileges,
    _In_ BOOLEAN IncludeAppContainer,
    _Out_ PMCP_TOKEN_INFO TokenInfo
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    HANDLE tokenHandle = NULL;
    PH_TOKEN_USER tokenUser;
    PH_TOKEN_OWNER tokenOwner;
    PTOKEN_PRIMARY_GROUP tokenPrimaryGroup = NULL;
    PTOKEN_GROUPS tokenGroups = NULL;
    PTOKEN_PRIVILEGES tokenPrivileges = NULL;
    PH_INTEGRITY_LEVEL integrityLevel;
    PPH_STRINGREF integrityString = NULL;
    TOKEN_ELEVATION_TYPE elevationType;
    BOOLEAN isElevated = FALSE;
    PTOKEN_GROUPS tokenCapabilities = NULL;
    PMCP_TOKEN_GROUP_INFO groupInfos = NULL;
    PMCP_TOKEN_PRIVILEGE_INFO privilegeInfos = NULL;
    PMCP_TOKEN_CAPABILITY_INFO capabilityInfos = NULL;
    ULONG i;

    memset(TokenInfo, 0, sizeof(MCP_TOKEN_INFO));

    // Step 1: Open process
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Open process token
    status = PhOpenProcessToken(
        processHandle,
        TOKEN_QUERY,
        &tokenHandle
        );
    if (!NT_SUCCESS(status))
    {
        NtClose(processHandle);
        return status;
    }

    // Step 3: Query basic token information (always included)
    memset(&tokenUser, 0, sizeof(tokenUser));
    status = PhGetTokenUser(tokenHandle, &tokenUser);
    if (NT_SUCCESS(status))
    {
        TokenInfo->UserSid = PhSidToStringSid(tokenUser.User.Sid);
        TokenInfo->UserName = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
    }

    memset(&tokenOwner, 0, sizeof(tokenOwner));
    status = PhGetTokenOwner(tokenHandle, &tokenOwner);
    if (NT_SUCCESS(status))
    {
        TokenInfo->OwnerSid = PhSidToStringSid(tokenOwner.Owner.Sid);
        TokenInfo->OwnerName = PhGetSidFullName(tokenOwner.Owner.Sid, TRUE, NULL);
    }

    status = PhGetTokenPrimaryGroup(tokenHandle, &tokenPrimaryGroup);
    if (NT_SUCCESS(status) && tokenPrimaryGroup)
    {
        TokenInfo->PrimaryGroupSid = PhSidToStringSid(tokenPrimaryGroup->PrimaryGroup);
        TokenInfo->PrimaryGroupName = PhGetSidFullName(tokenPrimaryGroup->PrimaryGroup, TRUE, NULL);
        PhFree(tokenPrimaryGroup);
    }

    status = PhGetTokenIntegrityLevelEx(tokenHandle, &integrityLevel, &integrityString);
    if (NT_SUCCESS(status))
    {
            TokenInfo->IntegrityLevel = integrityLevel;
        if (integrityString)
        {
            TokenInfo->IntegrityLevelString = PhCreateStringEx(integrityString->Buffer, integrityString->Length);
        }
    }

    status = PhGetTokenElevationType(tokenHandle, &elevationType);
    if (NT_SUCCESS(status))
    {
        TokenInfo->ElevationType = elevationType;
    }

    status = PhGetTokenElevation(tokenHandle, &isElevated);
    if (NT_SUCCESS(status))
    {
        TokenInfo->IsElevated = isElevated;
    }

    // Step 4: Query optional token information (only if flags set)
    if (IncludeGroups)
    {
        status = PhGetTokenGroups(tokenHandle, &tokenGroups);
        if (NT_SUCCESS(status) && tokenGroups)
        {
            TokenInfo->GroupCount = tokenGroups->GroupCount;
            if (TokenInfo->GroupCount > 0)
            {
                groupInfos = PhAllocate(TokenInfo->GroupCount * sizeof(MCP_TOKEN_GROUP_INFO));
                if (groupInfos)
                {
                    for (i = 0; i < tokenGroups->GroupCount; i++)
                    {
                        groupInfos[i].Sid = PhSidToStringSid(tokenGroups->Groups[i].Sid);
                        groupInfos[i].Name = PhGetSidFullName(tokenGroups->Groups[i].Sid, TRUE, NULL);
                        groupInfos[i].Attributes = tokenGroups->Groups[i].Attributes;
                    }
                    TokenInfo->Groups = groupInfos;
                }
                else
                {
                    // Allocation failed, but continue with partial result
                    TokenInfo->GroupCount = 0;
                }
            }
            PhFree(tokenGroups);
        }
    }

    if (IncludePrivileges)
    {
        status = PhGetTokenPrivileges(tokenHandle, &tokenPrivileges);
        if (NT_SUCCESS(status) && tokenPrivileges)
        {
            TokenInfo->PrivilegeCount = tokenPrivileges->PrivilegeCount;
            if (TokenInfo->PrivilegeCount > 0)
            {
                privilegeInfos = PhAllocate(TokenInfo->PrivilegeCount * sizeof(MCP_TOKEN_PRIVILEGE_INFO));
                if (privilegeInfos)
                {
                    for (i = 0; i < tokenPrivileges->PrivilegeCount; i++)
                    {
                        PPH_STRING privilegeName = NULL;

                        status = PhLookupPrivilegeName(&tokenPrivileges->Privileges[i].Luid, &privilegeName);
                        if (NT_SUCCESS(status) && privilegeName)
                        {
                            privilegeInfos[i].Name = privilegeName; // Already referenced
                        }
                        else
                        {
                            // Fallback to LUID string (format as HighPart:LowPart)
                            WCHAR luidBuffer[64];
                            swprintf_s(luidBuffer, ARRAYSIZE(luidBuffer), L"%08x:%08x",
                                tokenPrivileges->Privileges[i].Luid.HighPart,
                                tokenPrivileges->Privileges[i].Luid.LowPart);
                            privilegeInfos[i].Name = PhCreateString(luidBuffer);
                        }
                        privilegeInfos[i].Attributes = tokenPrivileges->Privileges[i].Attributes;
                    }
                    TokenInfo->Privileges = privilegeInfos;
                }
                else
                {
                    // Allocation failed, but continue with partial result
                    TokenInfo->PrivilegeCount = 0;
                }
            }
            PhFree(tokenPrivileges);
        }
    }

    if (IncludeAppContainer)
    {
        // Check Windows version (Windows 8+)
        if (WindowsVersion >= WINDOWS_8)
        {
            PH_TOKEN_APPCONTAINER appContainer;

            status = PhGetTokenAppContainerSid(tokenHandle, &appContainer);
            if (NT_SUCCESS(status) && appContainer.AppContainer.Sid)
            {
                TokenInfo->AppContainerSid = PhSidToStringSid(appContainer.AppContainer.Sid);
            }

            status = PhQueryTokenVariableSize(tokenHandle, TokenCapabilities, (PVOID*)&tokenCapabilities);
            if (NT_SUCCESS(status) && tokenCapabilities)
            {
                TokenInfo->CapabilityCount = tokenCapabilities->GroupCount;
                if (TokenInfo->CapabilityCount > 0)
                {
                    capabilityInfos = PhAllocate(TokenInfo->CapabilityCount * sizeof(MCP_TOKEN_CAPABILITY_INFO));
                    if (capabilityInfos)
                    {
                        for (i = 0; i < tokenCapabilities->GroupCount; i++)
                        {
                            capabilityInfos[i].Sid = PhSidToStringSid(tokenCapabilities->Groups[i].Sid);
                            capabilityInfos[i].Attributes = tokenCapabilities->Groups[i].Attributes;
                        }
                        TokenInfo->Capabilities = capabilityInfos;
                    }
                    else
                    {
                        TokenInfo->CapabilityCount = 0;
                    }
                }
                PhFree(tokenCapabilities);
            }
        }
        // On Windows 7 or earlier, AppContainer fields remain NULL (graceful degradation)
    }

    // Cleanup
    NtClose(tokenHandle);
    NtClose(processHandle);

    return STATUS_SUCCESS;
}

// Free function for token info
VOID McpFreeTokenInfo(
    _Inout_ PMCP_TOKEN_INFO TokenInfo
    )
{
    ULONG i;

    if (!TokenInfo)
        return;

    if (TokenInfo->UserSid)
        PhDereferenceObject(TokenInfo->UserSid);
    if (TokenInfo->UserName)
        PhDereferenceObject(TokenInfo->UserName);
    if (TokenInfo->OwnerSid)
        PhDereferenceObject(TokenInfo->OwnerSid);
    if (TokenInfo->OwnerName)
        PhDereferenceObject(TokenInfo->OwnerName);
    if (TokenInfo->PrimaryGroupSid)
        PhDereferenceObject(TokenInfo->PrimaryGroupSid);
    if (TokenInfo->PrimaryGroupName)
        PhDereferenceObject(TokenInfo->PrimaryGroupName);
    if (TokenInfo->IntegrityLevelString)
        PhDereferenceObject(TokenInfo->IntegrityLevelString);

    if (TokenInfo->Groups)
    {
        for (i = 0; i < TokenInfo->GroupCount; i++)
        {
            if (TokenInfo->Groups[i].Sid)
                PhDereferenceObject(TokenInfo->Groups[i].Sid);
            if (TokenInfo->Groups[i].Name)
                PhDereferenceObject(TokenInfo->Groups[i].Name);
        }
        PhFree(TokenInfo->Groups);
    }

    if (TokenInfo->Privileges)
    {
        for (i = 0; i < TokenInfo->PrivilegeCount; i++)
        {
            if (TokenInfo->Privileges[i].Name)
                PhDereferenceObject(TokenInfo->Privileges[i].Name);
        }
        PhFree(TokenInfo->Privileges);
    }

    if (TokenInfo->AppContainerSid)
        PhDereferenceObject(TokenInfo->AppContainerSid);

    if (TokenInfo->Capabilities)
    {
        for (i = 0; i < TokenInfo->CapabilityCount; i++)
        {
            if (TokenInfo->Capabilities[i].Sid)
                PhDereferenceObject(TokenInfo->Capabilities[i].Sid);
        }
        PhFree(TokenInfo->Capabilities);
    }

    memset(TokenInfo, 0, sizeof(MCP_TOKEN_INFO));
}

// Performance counters wrapper
NTSTATUS McpListPerformanceCounters(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_PERFORMANCE_COUNTERS Counters
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM processItem = NULL;

    memset(Counters, 0, sizeof(MCP_PERFORMANCE_COUNTERS));

    // Step 1: Verify process provider is running.
    // Check if provider thread is started (indicates provider initialization completed).
    extern BOOLEAN McpProviderThreadStarted;
    if (!McpProviderThreadStarted)
    {
        return STATUS_INVALID_PARAMETER; // Provider not initialized
    }

    // Step 2: Reference PH_PROCESS_ITEM for the process.
    processItem = PhReferenceProcessItem(ProcessId);
    if (!processItem)
    {
        return STATUS_NOT_FOUND;
    }

    // Step 3: Check if deltas are available.
    // Deltas require at least two provider update cycles.
    // TimeSequenceNumber starts at 0 and increments with each update.
    if (processItem->TimeSequenceNumber < 1)
    {
        // First snapshot - deltas not available yet.
        Counters->ProviderInitialized = FALSE;
        Counters->UpdateIntervalMs = 1000; // MCP_PROVIDER_INTERVAL_MS from main.c
        PhDereferenceObject(processItem);
        return STATUS_SUCCESS;
    }

    // Step 4: Extract deltas from PH_PROCESS_ITEM.
    Counters->ReadOpsDelta = processItem->IoReadCountDelta.Delta;
    Counters->WriteOpsDelta = processItem->IoWriteCountDelta.Delta;
    Counters->OtherOpsDelta = processItem->IoOtherCountDelta.Delta;
    Counters->ReadBytesDelta = processItem->IoReadDelta.Delta;
    Counters->WriteBytesDelta = processItem->IoWriteDelta.Delta;
    Counters->OtherBytesDelta = processItem->IoOtherDelta.Delta;
    Counters->PageFaultsDelta = processItem->PageFaultsDelta.Delta;
    Counters->HardFaultsDelta = processItem->HardFaultsDelta.Delta;
    Counters->PrivateBytesDelta = processItem->PrivateBytesDelta.Delta;
    Counters->CpuKernelDelta = processItem->CpuKernelDelta.Delta;
    Counters->CpuUserDelta = processItem->CpuUserDelta.Delta;
    Counters->ContextSwitchesDelta = processItem->ContextSwitchesDelta.Delta;

    // Step 5: Get provider update interval (default 1000ms).
    Counters->UpdateIntervalMs = 1000; // MCP_PROVIDER_INTERVAL_MS from main.c

    // Step 6: Extract network counters if Windows 11+.
    if (WindowsVersion >= WINDOWS_11_24H2)
    {
        Counters->BytesSent = processItem->NetworkCounters.BytesOut;
        Counters->BytesReceived = processItem->NetworkCounters.BytesIn;
        Counters->NetworkCountersAvailable = TRUE;
    }
    else
    {
        Counters->BytesSent = 0;
        Counters->BytesReceived = 0;
        Counters->NetworkCountersAvailable = FALSE;
    }

    // Step 7: Extract disk counters (always available from PH_PROCESS_ITEM).
    Counters->DiskReadBytes = processItem->DiskCounters.BytesRead;
    Counters->DiskWriteBytes = processItem->DiskCounters.BytesWritten;
    Counters->DiskCountersAvailable = TRUE;

    // Step 8: Mark as initialized.
    Counters->ProviderInitialized = TRUE;

    // Step 9: Dereference process item.
    PhDereferenceObject(processItem);

    return STATUS_SUCCESS;
}

// Thread wait information wrapper
NTSTATUS McpQueryThreadWaits(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_THREAD_WAIT_LIST WaitList
    )
{
    NTSTATUS status;
    HANDLE tokenHandle = NULL;
    BOOLEAN hasSeDebugPrivilege = FALSE;
    PVOID processes = NULL;
    PSYSTEM_PROCESS_INFORMATION processInfo = NULL;
    PSYSTEM_THREAD_INFORMATION threads = NULL;
    PMCP_THREAD_WAIT_INFO waits = NULL;
    ULONG waitCount = 0;
    ULONG waitCapacity = 0;
    ULONG i;

    memset(WaitList, 0, sizeof(MCP_THREAD_WAIT_LIST));

    // Step 1: Check for SeDebugPrivilege.
    status = PhOpenProcessToken(
        NtCurrentProcess(),
        TOKEN_QUERY,
        &tokenHandle
        );
    if (NT_SUCCESS(status))
    {
        hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
        NtClose(tokenHandle);
    }

    // Step 2: If privilege not available, return error.
    if (!hasSeDebugPrivilege)
    {
        return STATUS_ACCESS_DENIED;
    }

    // Step 3: Get process snapshot using PhEnumProcesses.
    status = PhEnumProcesses(&processes);
    if (!NT_SUCCESS(status))
    {
        return status;
    }

    // Step 4: Find the target process.
    processInfo = PhFindProcessInformation(processes, ProcessId);
    if (!processInfo)
    {
        PhFree(processes);
        return STATUS_NOT_FOUND;
    }

    // Step 5: Allocate wait info array.
    threads = processInfo->Threads;
    if (ThreadId)
    {
        // Single thread - find it.
        waitCapacity = 1;
        waits = PhAllocate(sizeof(MCP_THREAD_WAIT_INFO));
        if (!waits)
        {
            PhFree(processes);
            return STATUS_NO_MEMORY;
        }
        memset(waits, 0, sizeof(MCP_THREAD_WAIT_INFO));

        for (i = 0; i < processInfo->NumberOfThreads; i++)
        {
            if (threads[i].ClientId.UniqueThread == ThreadId)
            {
                waits[0].ThreadId = ThreadId;
                waits[0].ProcessId = ProcessId;
                waits[0].ThreadState = threads[i].ThreadState;
                waits[0].WaitReason = threads[i].WaitReason;
                waits[0].WaitTime = threads[i].WaitTime;
                waitCount = 1;
                break;
            }
        }

        if (waitCount == 0)
        {
            PhFree(waits);
            PhFree(processes);
            return STATUS_NOT_FOUND;
        }
    }
    else
    {
        // All threads.
        waitCapacity = processInfo->NumberOfThreads;
        waits = PhAllocate(waitCapacity * sizeof(MCP_THREAD_WAIT_INFO));
        if (!waits)
        {
            PhFree(processes);
            return STATUS_NO_MEMORY;
        }
        memset(waits, 0, waitCapacity * sizeof(MCP_THREAD_WAIT_INFO));

        for (i = 0; i < processInfo->NumberOfThreads; i++)
        {
            waits[i].ThreadId = threads[i].ClientId.UniqueThread;
            waits[i].ProcessId = ProcessId;
            waits[i].ThreadState = threads[i].ThreadState;
            waits[i].WaitReason = threads[i].WaitReason;
            waits[i].WaitTime = threads[i].WaitTime;
            waitCount++;
        }
    }

    // Step 6: Attempt wait channel resolution if KPH is available.
    if (KphCommsIsConnected())
    {
        // KPH available - could query wait block information if KPH message exists.
        // For now, leave wait channel fields as NULL (Phase 1 fallback).
        // Phase 2: Add KPH message to query wait channel.
    }
    else
    {
        // Step 7: Fallback - try to infer wait object using PhGetThreadLastSystemCall.
        // This is best-effort and may not always work.
        for (i = 0; i < waitCount; i++)
        {
            if (waits[i].ThreadState == Waiting)
            {
                HANDLE threadHandle = NULL;
                THREAD_LAST_SYSCALL_INFORMATION lastSyscall;

                status = PhOpenThread(
                    &threadHandle,
                    THREAD_QUERY_INFORMATION,
                    waits[i].ThreadId
                    );
                if (NT_SUCCESS(status))
                {
                    if (NT_SUCCESS(PhGetThreadLastSystemCall(threadHandle, &lastSyscall)))
                    {
                        // Could infer object type from system call number.
                        // For now, leave as NULL (best-effort).
                    }
                    NtClose(threadHandle);
                }
            }
        }
    }

    PhFree(processes);

    WaitList->Waits = waits;
    WaitList->Count = waitCount;

    return STATUS_SUCCESS;
}

// Hash cache entry structure
typedef struct _MCP_MODULE_HASH_CACHE_ENTRY
{
    PPH_STRING FilePath;
    LARGE_INTEGER FileSize;
    LARGE_INTEGER LastWriteTime;
    PPH_STRING HashString;
} MCP_MODULE_HASH_CACHE_ENTRY, *PMCP_MODULE_HASH_CACHE_ENTRY;

static MCP_MODULE_HASH_CACHE_ENTRY* McpModuleHashCache = NULL;
static ULONG McpModuleHashCacheCount = 0;
static ULONG McpModuleHashCacheCapacity = 0;
static PH_FAST_LOCK McpModuleHashCacheLock = PH_FAST_LOCK_INIT;

// Module search by signature wrapper
NTSTATUS McpListProcessModulesBySignature(
    _In_opt_ PPH_STRING ModuleHash,
    _In_opt_ PPH_STRING CompanyName,
    _In_opt_ PPH_STRING ModuleName,
    _In_opt_ HANDLE ProcessIdFilter,
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    PMCP_MODULE_SEARCH_MATCH matches = NULL;
    ULONG matchCount = 0;
    ULONG matchCapacity = 0;
    ULONG i, j;

    memset(SearchResult, 0, sizeof(MCP_MODULE_SEARCH_RESULT));

    // At least one filter must be provided.
    if (!ModuleHash && !CompanyName && !ModuleName)
    {
        return STATUS_INVALID_PARAMETER;
    }

    // Step 1: If only moduleName and/or companyName provided (no hash), reuse existing search.
    if (!ModuleHash)
    {
        if (!ModuleName)
        {
            // Company name only - enumerate all modules and filter by company name.
            // Enumerate processes (all or filtered).
            if (ProcessIdFilter)
            {
                PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(ProcessIdFilter);
                if (!processItem)
                    return STATUS_NOT_FOUND;

                processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
                if (!processItems)
                {
                    PhDereferenceObject(processItem);
                    return STATUS_NO_MEMORY;
                }
                processItems[0] = processItem;
                numberOfProcessItems = 1;
            }
            else
            {
                PhEnumProcessItems(&processItems, &numberOfProcessItems);
            }

            if (numberOfProcessItems == 0)
            {
                // No processes to search - clean up and return empty result.
                if (processItems)
                    PhFree(processItems);
                SearchResult->Matches = NULL;
                SearchResult->Count = 0;
                return STATUS_SUCCESS;
            }

            matchCapacity = 16;
            matches = PhAllocate(matchCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
            if (!matches)
            {
                for (i = 0; i < numberOfProcessItems; i++)
                {
                    if (processItems[i])
                        PhDereferenceObject(processItems[i]);
                }
                PhFree(processItems);
                return STATUS_NO_MEMORY;
            }

            // Enumerate all modules and filter by company name.
            for (i = 0; i < numberOfProcessItems; i++)
            {
                PPH_PROCESS_ITEM processItem = processItems[i];
                MCP_MODULE_LIST moduleList;
                ULONG j;

                if (!processItem)
                    continue;

                // Get modules for this process.
                status = McpListModules(processItem->ProcessId, &moduleList);
                if (!NT_SUCCESS(status))
                    continue;

                // Filter modules by company name.
                for (j = 0; j < moduleList.Count; j++)
                {
                    PMCP_MODULE_INFO moduleInfo = &moduleList.Modules[j];
                    BOOLEAN companyMatches = FALSE;

                    if (moduleInfo->FileName)
                    {
                        PH_IMAGE_VERSION_INFO versionInfo;
                        PhInitializeImageVersionInfoEx(&versionInfo, &moduleInfo->FileName->sr, TRUE);

                        if (!PhIsNullOrEmptyString(versionInfo.CompanyName))
                        {
                            if (PhFindStringInStringRef(&versionInfo.CompanyName->sr, &CompanyName->sr, TRUE) != SIZE_MAX)
                            {
                                companyMatches = TRUE;
                            }
                        }

                        PhDeleteImageVersionInfo(&versionInfo);
                    }

                    if (companyMatches)
                    {
                        if (matchCount >= matchCapacity)
                        {
                            ULONG newCapacity = matchCapacity * 2;
                            PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(matches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                            if (!newMatches)
                            {
                                // Out of memory - free collected matches and return error.
                                McpFreeModuleList(&moduleList);
                                // Free all collected matches and their referenced strings.
                                for (ULONG k = 0; k < matchCount; k++)
                                {
                                    if (matches[k].ProcessName)
                                        PhDereferenceObject(matches[k].ProcessName);
                                    if (matches[k].ModuleInfo)
                                    {
                                        if (matches[k].ModuleInfo->FileName)
                                            PhDereferenceObject(matches[k].ModuleInfo->FileName);
                                        if (matches[k].ModuleInfo->BaseName)
                                            PhDereferenceObject(matches[k].ModuleInfo->BaseName);
                                        PhFree(matches[k].ModuleInfo);
                                    }
                                }
                                PhFree(matches);
                                // Cleanup process items.
                                for (i = 0; i < numberOfProcessItems; i++)
                                {
                                    if (processItems[i])
                                        PhDereferenceObject(processItems[i]);
                                }
                                PhFree(processItems);
                                // Return error - no partial results on OOM.
                                return STATUS_NO_MEMORY;
                            }
                            matches = newMatches;
                            matchCapacity = newCapacity;
                        }

                        // Create match entry with deep-copied module info.
                        PMCP_MODULE_SEARCH_MATCH match = &matches[matchCount];
                        memset(match, 0, sizeof(MCP_MODULE_SEARCH_MATCH));

                        match->ProcessId = processItem->ProcessId;
                        if (processItem->ProcessName)
                        {
                            PhReferenceObject(processItem->ProcessName);
                            match->ProcessName = processItem->ProcessName;
                        }

                        // Allocate new module info structure and deep-copy.
                        match->ModuleInfo = PhAllocate(sizeof(MCP_MODULE_INFO));
                        if (match->ModuleInfo)
                        {
                            memset(match->ModuleInfo, 0, sizeof(MCP_MODULE_INFO));
                            match->ModuleInfo->BaseAddress = moduleInfo->BaseAddress;
                            match->ModuleInfo->Size = moduleInfo->Size;
                            match->ModuleInfo->LoadCount = moduleInfo->LoadCount;
                            match->ModuleInfo->EntryPoint = moduleInfo->EntryPoint;

                            if (moduleInfo->FileName)
                            {
                                PhReferenceObject(moduleInfo->FileName);
                                match->ModuleInfo->FileName = moduleInfo->FileName;
                            }
                            if (moduleInfo->BaseName)
                            {
                                PhReferenceObject(moduleInfo->BaseName);
                                match->ModuleInfo->BaseName = moduleInfo->BaseName;
                            }
                        }

                        matchCount++;
                    }
                }

                McpFreeModuleList(&moduleList);
            }

cleanup_company_only:
            // Cleanup process items.
            for (i = 0; i < numberOfProcessItems; i++)
            {
                if (processItems[i])
                    PhDereferenceObject(processItems[i]);
            }
            PhFree(processItems);

            SearchResult->Matches = matches;
            SearchResult->Count = matchCount;

            return STATUS_SUCCESS;
        }

        // Call existing McpSearchModules with module name.
        status = McpSearchModules(ModuleName, NULL, ProcessIdFilter, SearchResult);
        if (!NT_SUCCESS(status))
        {
            return status;
        }

        // Filter by company name if provided.
        if (CompanyName && SearchResult->Count > 0)
        {
            PMCP_MODULE_SEARCH_MATCH filteredMatches = NULL;
            PMCP_MODULE_SEARCH_MATCH originalMatches = SearchResult->Matches;
            ULONG originalCount = SearchResult->Count;
            ULONG filteredCount = 0;
            ULONG filteredCapacity = 0;

            for (i = 0; i < originalCount; i++)
            {
                PMCP_MODULE_SEARCH_MATCH match = &originalMatches[i];
                BOOLEAN companyMatches = FALSE;

                // Get version info for this module to check company name.
                if (match->ModuleInfo && match->ModuleInfo->FileName)
                {
                    PH_IMAGE_VERSION_INFO versionInfo;
                    PhInitializeImageVersionInfoEx(&versionInfo, &match->ModuleInfo->FileName->sr, TRUE);

                    if (!PhIsNullOrEmptyString(versionInfo.CompanyName))
                    {
                        if (PhFindStringInStringRef(&versionInfo.CompanyName->sr, &CompanyName->sr, TRUE) != SIZE_MAX)
                        {
                            companyMatches = TRUE;
                        }
                    }

                    PhDeleteImageVersionInfo(&versionInfo);
                }

                if (companyMatches)
                {
                    if (filteredCount >= filteredCapacity)
                    {
                        ULONG newCapacity = filteredCapacity == 0 ? 16 : filteredCapacity * 2;
                        PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(filteredMatches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                        if (!newMatches)
                        {
                            // Free what we've allocated so far (shallow copies, so just free the array).
                            if (filteredMatches)
                                PhFree(filteredMatches);
                            // Free original matches (including all references).
                            McpFreeModuleSearchResult(SearchResult);
                            return STATUS_NO_MEMORY;
                        }
                        filteredMatches = newMatches;
                        filteredCapacity = newCapacity;
                    }

                    // Copy match (shallow copy - references are kept).
                    filteredMatches[filteredCount] = *match;
                    filteredCount++;
                }
                else
                {
                    // This entry doesn't match - free its references before we lose the pointer.
                    if (match->ProcessName)
                        PhDereferenceObject(match->ProcessName);
                    if (match->ModuleInfo)
                    {
                        if (match->ModuleInfo->FileName)
                            PhDereferenceObject(match->ModuleInfo->FileName);
                        if (match->ModuleInfo->BaseName)
                            PhDereferenceObject(match->ModuleInfo->BaseName);
                        PhFree(match->ModuleInfo);
                    }
                }
            }

            // Free original matches array (referenced objects have been either moved to filteredMatches or freed above).
            PhFree(originalMatches);

            // Update result with filtered matches.
            SearchResult->Matches = filteredMatches;
            SearchResult->Count = filteredCount;
        }

        return STATUS_SUCCESS;
    }

    // Step 2: Hash provided - need to enumerate and hash modules.
    // Enumerate processes (all or filtered).
    if (ProcessIdFilter)
    {
        PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(ProcessIdFilter);
        if (!processItem)
            return STATUS_NOT_FOUND;

        processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
        if (!processItems)
        {
            PhDereferenceObject(processItem);
            return STATUS_NO_MEMORY;
        }
        processItems[0] = processItem;
        numberOfProcessItems = 1;
    }
    else
    {
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
    }

    if (numberOfProcessItems == 0)
    {
        if (ProcessIdFilter)
            PhFree(processItems);
        return STATUS_SUCCESS;
    }

    matchCapacity = 16;
    matches = PhAllocate(matchCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
    if (!matches)
    {
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        if (ProcessIdFilter)
            PhFree(processItems);
        else
            PhFree(processItems);
        return STATUS_NO_MEMORY;
    }

    // Step 3: Search each process for matching modules.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        PPH_PROCESS_ITEM processItem = processItems[i];
        MCP_MODULE_LIST moduleList;
        ULONG j;

        if (!processItem)
            continue;

        // Get modules for this process.
        status = McpListModules(processItem->ProcessId, &moduleList);
        if (!NT_SUCCESS(status))
            continue;

        // Search modules for matches.
        for (j = 0; j < moduleList.Count; j++)
        {
            PMCP_MODULE_INFO moduleInfo = &moduleList.Modules[j];
            BOOLEAN nameMatches = TRUE;
            BOOLEAN companyMatches = TRUE;
            BOOLEAN hashMatches = FALSE;

            // Check name match if provided.
            if (ModuleName)
            {
                nameMatches = FALSE;
                if (moduleInfo->BaseName)
                {
                    if (PhFindStringInStringRef(&moduleInfo->BaseName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                        nameMatches = TRUE;
                }
                if (!nameMatches && moduleInfo->FileName)
                {
                    if (PhFindStringInStringRef(&moduleInfo->FileName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                        nameMatches = TRUE;
                }
            }

            // Check company name match if provided.
            if (CompanyName && nameMatches && moduleInfo->FileName)
            {
                PH_IMAGE_VERSION_INFO versionInfo;
                PhInitializeImageVersionInfoEx(&versionInfo, &moduleInfo->FileName->sr, TRUE);

                companyMatches = FALSE;
                if (!PhIsNullOrEmptyString(versionInfo.CompanyName))
                {
                    if (PhFindStringInStringRef(&versionInfo.CompanyName->sr, &CompanyName->sr, TRUE) != SIZE_MAX)
                    {
                        companyMatches = TRUE;
                    }
                }

                PhDeleteImageVersionInfo(&versionInfo);
            }

            // Only hash if name and company match (if provided).
            if (nameMatches && companyMatches && moduleInfo->FileName)
            {
                PPH_STRING calculatedHash = NULL;
                BOOLEAN foundInCache = FALSE;

                // Step 4: Check hash cache.
                PhAcquireFastLockShared(&McpModuleHashCacheLock);
                for (ULONG k = 0; k < McpModuleHashCacheCount; k++)
                {
                    PMCP_MODULE_HASH_CACHE_ENTRY cacheEntry = &McpModuleHashCache[k];
                    if (PhEqualStringRef(&cacheEntry->FilePath->sr, &moduleInfo->FileName->sr, TRUE))
                    {
                        // Check file size and last write time to verify cache is still valid.
                        HANDLE fileHandle = NULL;
                        FILE_STANDARD_INFORMATION fileInfo;
                        LARGE_INTEGER lastWriteTime;

                        if (NT_SUCCESS(PhCreateFile(
                            &fileHandle,
                            &moduleInfo->FileName->sr,
                            FILE_GENERIC_READ,
                            FILE_ATTRIBUTE_NORMAL,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_OPEN,
                            FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
                            )))
                        {
                            FILE_BASIC_INFORMATION basicInfo;
                            if (NT_SUCCESS(PhGetFileStandardInformation(fileHandle, &fileInfo)) &&
                                NT_SUCCESS(PhGetFileBasicInformation(fileHandle, &basicInfo)))
                            {
                                lastWriteTime = basicInfo.LastWriteTime;
                                if (fileInfo.EndOfFile.QuadPart == cacheEntry->FileSize.QuadPart &&
                                    lastWriteTime.QuadPart == cacheEntry->LastWriteTime.QuadPart)
                                {
                                    // Cache hit.
                                    PhReferenceObject(cacheEntry->HashString);
                                    calculatedHash = cacheEntry->HashString;
                                    foundInCache = TRUE;
                                }
                            }
                            NtClose(fileHandle);
                        }
                        break;
                    }
                }
                PhReleaseFastLockShared(&McpModuleHashCacheLock);

                // Step 5: Calculate hash if not in cache.
                if (!foundInCache)
                {
                    HANDLE fileHandle = NULL;
                    PH_HASH_CONTEXT hashContext;
                    LARGE_INTEGER fileSize;
                    ULONG64 bytesRemaining;
                    BYTE buffer[PAGE_SIZE * 2];
                    ULONG bytesRead;

                    status = PhCreateFile(
                        &fileHandle,
                        &moduleInfo->FileName->sr,
                        FILE_GENERIC_READ,
                        FILE_ATTRIBUTE_NORMAL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
                        );

                    if (NT_SUCCESS(status))
                    {
                        if (NT_SUCCESS(PhGetFileSize(fileHandle, &fileSize)) &&
                            NT_SUCCESS(PhInitializeHash(&hashContext, Sha256HashAlgorithm)))
                        {
                            bytesRemaining = fileSize.QuadPart;

                            while (bytesRemaining > 0)
                            {
                                ULONG toRead = (ULONG)min(bytesRemaining, sizeof(buffer));
                                status = PhReadFile(fileHandle, buffer, toRead, NULL, &bytesRead);
                                if (!NT_SUCCESS(status) || bytesRead == 0)
                                    break;

                                PhUpdateHash(&hashContext, buffer, bytesRead);
                                bytesRemaining -= bytesRead;
                            }

                            if (NT_SUCCESS(status))
                            {
                                status = PhFinalHashString(&hashContext, &calculatedHash);
                            }
                        }

                        NtClose(fileHandle);
                    }

                    // Step 6: Add to cache (if successful).
                    if (NT_SUCCESS(status) && calculatedHash)
                    {
                        FILE_STANDARD_INFORMATION fileInfo;
                        LARGE_INTEGER lastWriteTime;

                        if (NT_SUCCESS(PhCreateFile(
                            &fileHandle,
                            &moduleInfo->FileName->sr,
                            FILE_GENERIC_READ,
                            FILE_ATTRIBUTE_NORMAL,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_OPEN,
                            FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
                            )))
                        {
                            FILE_BASIC_INFORMATION basicInfo;
                            if (NT_SUCCESS(PhGetFileStandardInformation(fileHandle, &fileInfo)) &&
                                NT_SUCCESS(PhGetFileBasicInformation(fileHandle, &basicInfo)))
                            {
                                lastWriteTime = basicInfo.LastWriteTime;
                                PhAcquireFastLockExclusive(&McpModuleHashCacheLock);

                                // Check if cache is full (limit 1000 entries).
                                if (McpModuleHashCacheCount >= 1000)
                                {
                                    // Simple LRU: remove first entry (oldest).
                                    if (McpModuleHashCache[0].FilePath)
                                        PhDereferenceObject(McpModuleHashCache[0].FilePath);
                                    if (McpModuleHashCache[0].HashString)
                                        PhDereferenceObject(McpModuleHashCache[0].HashString);
                                    memmove(&McpModuleHashCache[0], &McpModuleHashCache[1], (McpModuleHashCacheCount - 1) * sizeof(MCP_MODULE_HASH_CACHE_ENTRY));
                                    McpModuleHashCacheCount--;
                                }

                                // Add new entry.
                                if (McpModuleHashCacheCount >= McpModuleHashCacheCapacity)
                                {
                                    ULONG newCapacity = McpModuleHashCacheCapacity == 0 ? 16 : McpModuleHashCacheCapacity * 2;
                                    PMCP_MODULE_HASH_CACHE_ENTRY newCache = PhReAllocate(McpModuleHashCache, newCapacity * sizeof(MCP_MODULE_HASH_CACHE_ENTRY));
                                    if (newCache)
                                    {
                                        McpModuleHashCache = newCache;
                                        McpModuleHashCacheCapacity = newCapacity;
                                    }
                                }

                                if (McpModuleHashCacheCount < McpModuleHashCacheCapacity)
                                {
                                    PMCP_MODULE_HASH_CACHE_ENTRY cacheEntry = &McpModuleHashCache[McpModuleHashCacheCount];
                                    PhReferenceObject(moduleInfo->FileName);
                                    cacheEntry->FilePath = moduleInfo->FileName;
                                    cacheEntry->FileSize = fileInfo.EndOfFile;
                                    cacheEntry->LastWriteTime = lastWriteTime;
                                    PhReferenceObject(calculatedHash);
                                    cacheEntry->HashString = calculatedHash;
                                    McpModuleHashCacheCount++;
                                }

                                PhReleaseFastLockExclusive(&McpModuleHashCacheLock);
                            }

                            NtClose(fileHandle);
                        }
                    }
                }

                // Step 7: Compare hash.
                if (calculatedHash)
                {
                    if (PhEqualStringRef(&calculatedHash->sr, &ModuleHash->sr, FALSE))
                    {
                        hashMatches = TRUE;
                    }
                    PhDereferenceObject(calculatedHash);
                }
            }

            if (nameMatches && companyMatches && hashMatches)
            {
                // Step 8: Add match.
                if (matchCount >= matchCapacity)
                {
                    ULONG newCapacity = matchCapacity * 2;
                    PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(matches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                    if (!newMatches)
                    {
                        break;
                    }
                    matches = newMatches;
                    matchCapacity = newCapacity;
                }

                {
                    PMCP_MODULE_SEARCH_MATCH match = &matches[matchCount];

                    memset(match, 0, sizeof(MCP_MODULE_SEARCH_MATCH));

                    match->ProcessId = processItem->ProcessId;
                    if (processItem->ProcessName)
                    {
                        PhReferenceObject(processItem->ProcessName);
                        match->ProcessName = processItem->ProcessName;
                    }

                    // Allocate new module info structure.
                    match->ModuleInfo = PhAllocate(sizeof(MCP_MODULE_INFO));
                    if (match->ModuleInfo)
                    {
                        memset(match->ModuleInfo, 0, sizeof(MCP_MODULE_INFO));
                        match->ModuleInfo->BaseAddress = moduleInfo->BaseAddress;
                        match->ModuleInfo->Size = moduleInfo->Size;
                        if (moduleInfo->FileName)
                        {
                            PhReferenceObject(moduleInfo->FileName);
                            match->ModuleInfo->FileName = moduleInfo->FileName;
                        }
                        if (moduleInfo->BaseName)
                        {
                            PhReferenceObject(moduleInfo->BaseName);
                            match->ModuleInfo->BaseName = moduleInfo->BaseName;
                        }
                        match->ModuleInfo->LoadCount = moduleInfo->LoadCount;
                        match->ModuleInfo->EntryPoint = moduleInfo->EntryPoint;
                    }

                    matchCount++;
                }
            }
        }

        McpFreeModuleList(&moduleList);
    }

    // Cleanup process items.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    if (ProcessIdFilter)
        PhFree(processItems);
    else
        PhFree(processItems);

    SearchResult->Matches = matches;
    SearchResult->Count = matchCount;

    return STATUS_SUCCESS;
}

// Memory usage wrapper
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

// APC enumeration wrapper (Phase 1 - Stub)
NTSTATUS McpEnumerateApcQueue(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_APC_LIST ApcList
    )
{
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(ThreadId);

    memset(ApcList, 0, sizeof(MCP_APC_LIST));

    // Step 1: Check if KPH is available.
    if (!KphCommsIsConnected())
    {
        return STATUS_NOT_IMPLEMENTED; // "APC enumeration requires KPH driver"
    }

    // Step 2: Check if KPH message KphMsgQueryThreadApcQueue exists.
    // The message does not exist in kphmsg.h, so return not implemented.
    // Phase 2: After KPH extension, check for message ID and implement full functionality.
    return STATUS_NOT_IMPLEMENTED; // "KPH message KphMsgQueryThreadApcQueue not available - KPH extension required (see Phase 2)"
}

// Free functions for new structures
VOID McpFreeThreadWaitList(
    _Inout_ PMCP_THREAD_WAIT_LIST WaitList
    )
{
    ULONG i;

    if (!WaitList || !WaitList->Waits)
        return;

    for (i = 0; i < WaitList->Count; i++)
    {
        if (WaitList->Waits[i].WaitChannel)
            PhDereferenceObject(WaitList->Waits[i].WaitChannel);
        if (WaitList->Waits[i].BlockedObjectHandle)
            PhDereferenceObject(WaitList->Waits[i].BlockedObjectHandle);
        if (WaitList->Waits[i].BlockedObjectType)
            PhDereferenceObject(WaitList->Waits[i].BlockedObjectType);
    }

    PhFree(WaitList->Waits);
    WaitList->Waits = NULL;
    WaitList->Count = 0;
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

VOID McpFreeApcList(
    _Inout_ PMCP_APC_LIST ApcList
    )
{
    if (!ApcList || !ApcList->Apcs)
        return;

    PhFree(ApcList->Apcs);
    ApcList->Apcs = NULL;
    ApcList->Count = 0;
}

