/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <kphuser.h>

#include "../../mcp_process_api.h"
#include "job_api.h"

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
