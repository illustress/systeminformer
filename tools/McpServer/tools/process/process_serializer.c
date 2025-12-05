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
#include "process_serializer.h"
#include "../common/common_serializer.h"

// External function for JSON string objects
extern PVOID PhCreateJsonStringObject(_In_ PCSTR Value);

PVOID McpSerializeProcessInfo(
    _In_ PMCP_PROCESS_INFO ProcessInfo,
    _In_ BOOLEAN IncludeStats
    )
{
    PVOID jsonObject;
    PPH_STRING timeString;

    if (!ProcessInfo)
        return NULL;

    // Step 1: Create JSON object with NULL check
    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    PhAddJsonObjectUInt64(jsonObject, "processId", HandleToUlong(ProcessInfo->ProcessId));
    PhAddJsonObjectUInt64(jsonObject, "parentProcessId", HandleToUlong(ProcessInfo->ParentProcessId));

    if (!McpAddUtf16JsonField(jsonObject, "processName", ProcessInfo->ProcessName)) goto CleanupFailure;
    if (!McpAddUtf16JsonField(jsonObject, "fileName", ProcessInfo->FileName)) goto CleanupFailure;
    if (!McpAddUtf16JsonField(jsonObject, "commandLine", ProcessInfo->CommandLine)) goto CleanupFailure;

    PhAddJsonObjectUInt64(jsonObject, "sessionId", ProcessInfo->SessionId);

    // Step 2: Format create time as ISO-8601
    timeString = McpFormatIso8601Time(&ProcessInfo->CreateTime);
    {
        BOOLEAN createTimeAdded = McpAddUtf16JsonField(jsonObject, "createTime", timeString);
        if (timeString)
            PhDereferenceObject(timeString);
        if (!createTimeAdded)
            goto CleanupFailure;
    }

    if (!McpAddUtf16JsonField(jsonObject, "userName", ProcessInfo->UserName)) goto CleanupFailure;

    PhAddJsonObjectInt64(jsonObject, "isElevated", ProcessInfo->IsElevated ? 1 : 0);
    PhAddJsonObjectInt64(jsonObject, "isDotNet", ProcessInfo->IsDotNet ? 1 : 0);
    PhAddJsonObjectInt64(jsonObject, "isWow64", ProcessInfo->IsWow64 ? 1 : 0);
    PhAddJsonObjectInt64(jsonObject, "isProtected", ProcessInfo->IsProtected ? 1 : 0);
    PhAddJsonObjectUInt64(jsonObject, "priorityClass", ProcessInfo->PriorityClass);

    // Step 3: Only include statistics if requested
    if (IncludeStats)
    {
        PhAddJsonObjectDouble(jsonObject, "cpuUsage", ProcessInfo->CpuUsage);
        PhAddJsonObjectUInt64(jsonObject, "workingSetSize", ProcessInfo->WorkingSetSize);
        PhAddJsonObjectUInt64(jsonObject, "privateBytes", ProcessInfo->PrivateBytes);
        PhAddJsonObjectUInt64(jsonObject, "numberOfThreads", ProcessInfo->NumberOfThreads);
        PhAddJsonObjectUInt64(jsonObject, "numberOfHandles", ProcessInfo->NumberOfHandles);

        // Enhanced fields
        PhAddJsonObjectUInt64(jsonObject, "peakWorkingSetSize", ProcessInfo->PeakWorkingSetSize);
        PhAddJsonObjectUInt64(jsonObject, "peakVirtualSize", ProcessInfo->PeakVirtualSize);
        PhAddJsonObjectUInt64(jsonObject, "peakPageFileUsage", ProcessInfo->PeakPageFileUsage);
        PhAddJsonObjectUInt64(jsonObject, "pageFaultCount", ProcessInfo->PageFaultCount);
        PhAddJsonObjectUInt64(jsonObject, "virtualSize", ProcessInfo->VirtualSize);
        PhAddJsonObjectUInt64(jsonObject, "pageFileUsage", ProcessInfo->PageFileUsage);
        PhAddJsonObjectUInt64(jsonObject, "readOperationCount", ProcessInfo->ReadOperationCount);
        PhAddJsonObjectUInt64(jsonObject, "writeOperationCount", ProcessInfo->WriteOperationCount);
        PhAddJsonObjectUInt64(jsonObject, "readTransferCount", ProcessInfo->ReadTransferCount);
        PhAddJsonObjectUInt64(jsonObject, "writeTransferCount", ProcessInfo->WriteTransferCount);

        // Environment variables (if present)
        if (ProcessInfo->Environment && ProcessInfo->EnvironmentCount > 0)
        {
            PVOID envArray = PhCreateJsonArray();
            if (envArray)
            {
                ULONG i;
                for (i = 0; i < ProcessInfo->EnvironmentCount; i++)
                {
                    if (ProcessInfo->Environment[i])
                    {
                        SIZE_T utf8Length;
                        PSTR utf8Buffer = NULL;
                        PVOID envStringJson = NULL;

                        // Convert UTF-16 to UTF-8 for JSON string object
                        if (NT_SUCCESS(PhConvertUtf16ToUtf8Size(&utf8Length, PhGetString(ProcessInfo->Environment[i]), ProcessInfo->Environment[i]->Length)))
                        {
                            utf8Buffer = PhAllocate(utf8Length);
                            if (utf8Buffer)
                            {
                                if (NT_SUCCESS(PhConvertUtf16ToUtf8Buffer(utf8Buffer, utf8Length, NULL, PhGetString(ProcessInfo->Environment[i]), ProcessInfo->Environment[i]->Length)))
                                {
                                    // Create JSON string object using json-c library directly
                                    // (PhCreateJsonStringObject exists but isn't in the header)
                                    envStringJson = PhCreateJsonStringObject(utf8Buffer);
                                    if (envStringJson)
                                    {
                                        PhAddJsonArrayObject(envArray, envStringJson);
                                    }
                                }
                                PhFree(utf8Buffer);
                            }
                        }
                    }
                }
                PhAddJsonObjectValue(jsonObject, "environment", envArray);
            }
        }
    }

    return jsonObject;

CleanupFailure:
    // Serialization failed - free partial JSON object to prevent memory leaks.
    PhFreeJsonObject(jsonObject);
    return NULL;
}

PVOID McpSerializeProcessList(
    _In_ PMCP_PROCESS_LIST ProcessList,
    _In_ BOOLEAN IncludeStats
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ProcessList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ProcessList->Count; i++)
    {
        PVOID processJson = McpSerializeProcessInfo(&ProcessList->Processes[i], IncludeStats);
        if (processJson)
        {
            PhAddJsonArrayObject(jsonArray, processJson);
        }
        else
        {
            // Serialization failed - clean up and abort.
            PhFreeJsonObject(jsonArray);
            return NULL;
        }
    }

    return jsonArray;
}

PVOID McpSerializeProcessEventList(
    _In_ PMCP_PROCESS_EVENT_LIST EventList
    )
{
    PVOID jsonObject;
    PVOID jsonArray;
    ULONG i;

    if (!EventList)
        return NULL;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        PhFreeJsonObject(jsonObject);
        return NULL;
    }

    for (i = 0; i < EventList->Count; i++)
    {
        PVOID eventJson;
        PMCP_PROCESS_EVENT_INFO event = &EventList->Events[i];

        eventJson = PhCreateJsonObject();
        if (!eventJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (event->EventType)
        {
            if (!McpAddUtf16JsonField(eventJson, "eventType", event->EventType))
            {
                PhDereferenceObject(eventJson);
                PhFreeJsonObject(jsonArray);
                PhFreeJsonObject(jsonObject);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(eventJson, "eventType", "");
        }

        PhAddJsonObjectUInt64(eventJson, "processId", HandleToUlong(event->ProcessId));

        if (event->ProcessName)
        {
            if (!McpAddUtf16JsonField(eventJson, "processName", event->ProcessName))
            {
                PhDereferenceObject(eventJson);
                PhFreeJsonObject(jsonArray);
                PhFreeJsonObject(jsonObject);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(eventJson, "processName", "");
        }

        PhAddJsonObjectUInt64(eventJson, "parentProcessId", HandleToUlong(event->ParentProcessId));
        PhAddJsonObjectUInt64(eventJson, "createTime", event->CreateTime.QuadPart);

        PhAddJsonArrayObject(jsonArray, eventJson);
    }

    PhAddJsonObjectValue(jsonObject, "events", jsonArray);
    return jsonObject;
}
