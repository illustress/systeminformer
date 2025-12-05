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
#include "job_serializer.h"
#include "../common/common_serializer.h"

PVOID McpSerializeJobInfo(
    _In_ PMCP_JOB_INFO JobInfo
    )
{
    PVOID jobJson;
    PVOID basicLimitsJson;
    PVOID extendedLimitsJson;
    PVOID uiRestrictionsJson;
    PVOID siblingArray;
    ULONG i;

    if (!JobInfo)
        return NULL;

    jobJson = PhCreateJsonObject();
    if (!jobJson)
        return NULL;

    PhAddJsonObjectUInt64(jobJson, "processId", HandleToUlong(JobInfo->ProcessId));
    PhAddJsonObjectUInt64(jobJson, "isInJob", JobInfo->IsInJob ? 1 : 0);
    PhAddJsonObjectUInt64(jobJson, "limitFlags", JobInfo->LimitFlags);

    if (!McpAddUtf16JsonField(jobJson, "jobName", JobInfo->JobName))
    {
        PhFreeJsonObject(jobJson);
        return NULL;
    }

    // Serialize basic limits
    basicLimitsJson = PhCreateJsonObject();
    if (basicLimitsJson)
    {
        PhAddJsonObjectInt64(basicLimitsJson, "perProcessUserTimeLimit", JobInfo->BasicLimits.PerProcessUserTimeLimit.QuadPart);
        PhAddJsonObjectInt64(basicLimitsJson, "perJobUserTimeLimit", JobInfo->BasicLimits.PerJobUserTimeLimit.QuadPart);
        PhAddJsonObjectUInt64(basicLimitsJson, "limitFlags", JobInfo->BasicLimits.LimitFlags);
        PhAddJsonObjectUInt64(basicLimitsJson, "minimumWorkingSetSize", JobInfo->BasicLimits.MinimumWorkingSetSize);
        PhAddJsonObjectUInt64(basicLimitsJson, "maximumWorkingSetSize", JobInfo->BasicLimits.MaximumWorkingSetSize);
        PhAddJsonObjectUInt64(basicLimitsJson, "activeProcessLimit", JobInfo->BasicLimits.ActiveProcessLimit);
        PhAddJsonObjectUInt64(basicLimitsJson, "affinity", JobInfo->BasicLimits.Affinity);
        PhAddJsonObjectUInt64(basicLimitsJson, "priorityClass", JobInfo->BasicLimits.PriorityClass);
        PhAddJsonObjectUInt64(basicLimitsJson, "schedulingClass", JobInfo->BasicLimits.SchedulingClass);
        PhAddJsonObjectValue(jobJson, "basicLimits", basicLimitsJson);
    }

    // Serialize extended limits (simplified - just key fields)
    extendedLimitsJson = PhCreateJsonObject();
    if (extendedLimitsJson)
    {
        PhAddJsonObjectUInt64(extendedLimitsJson, "processMemoryLimit", JobInfo->ExtendedLimits.ProcessMemoryLimit);
        PhAddJsonObjectUInt64(extendedLimitsJson, "jobMemoryLimit", JobInfo->ExtendedLimits.JobMemoryLimit);
        PhAddJsonObjectUInt64(extendedLimitsJson, "peakProcessMemoryUsed", JobInfo->ExtendedLimits.PeakProcessMemoryUsed);
        PhAddJsonObjectUInt64(extendedLimitsJson, "peakJobMemoryUsed", JobInfo->ExtendedLimits.PeakJobMemoryUsed);
        PhAddJsonObjectValue(jobJson, "extendedLimits", extendedLimitsJson);
    }

    // Serialize UI restrictions
    uiRestrictionsJson = PhCreateJsonObject();
    if (uiRestrictionsJson)
    {
        PhAddJsonObjectUInt64(uiRestrictionsJson, "uIRestrictionsClass", JobInfo->UIRestrictions.UIRestrictionsClass);
        PhAddJsonObjectValue(jobJson, "uiRestrictions", uiRestrictionsJson);
    }

    // Serialize sibling process IDs
    siblingArray = PhCreateJsonArray();
    if (siblingArray)
    {
        for (i = 0; i < JobInfo->SiblingProcessCount; i++)
        {
            PVOID intObj = (PVOID)json_object_new_int64((INT64)HandleToUlong(JobInfo->SiblingProcessIds[i]));
            if (intObj)
            {
                PhAddJsonArrayObject(siblingArray, intObj);
            }
        }
        PhAddJsonObjectValue(jobJson, "siblingProcessIds", siblingArray);
    }

    return jobJson;
}

PVOID McpSerializeJobMemberList(
    _In_ PMCP_JOB_MEMBER_LIST MemberList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!MemberList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < MemberList->Count; i++)
    {
        PVOID intObj = (PVOID)json_object_new_int64((INT64)HandleToUlong(MemberList->ProcessIds[i]));
        if (intObj)
        {
            PhAddJsonArrayObject(jsonArray, intObj);
        }
    }

    return jsonArray;
}
