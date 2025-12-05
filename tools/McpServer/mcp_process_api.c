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

// Memory region enumeration wrapper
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

