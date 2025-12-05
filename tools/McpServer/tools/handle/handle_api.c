/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <hndlinfo.h>

#include "../../mcp_process_api.h"
#include "handle_api.h"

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
