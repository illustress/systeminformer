/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <dbghelp.h>

#include "../../mcp_process_api.h"
#include "control_api.h"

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
