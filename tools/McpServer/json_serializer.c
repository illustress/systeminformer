/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>
#include <timezoneapi.h>

#include "json_serializer.h"

// Helper function to format time as ISO-8601
static PPH_STRING McpFormatIso8601Time(
    _In_ PLARGE_INTEGER Time
    )
{
    SYSTEMTIME systemTime;
    SYSTEMTIME localTime;
    FILETIME fileTime;
    FILETIME utcFileTime;
    FILETIME localFileTime;
    LARGE_INTEGER utcFileTimeValue;
    LARGE_INTEGER localFileTimeValue;
    LONGLONG offsetMinutes = 0;
    LONG absOffsetMinutes;
    LONG offsetHours;
    LONG offsetMinuteRemainder;
    WCHAR offsetSign;
    PPH_STRING result;
    WCHAR buffer[32];

    fileTime.dwLowDateTime = Time->LowPart;
    fileTime.dwHighDateTime = Time->HighPart;

    if (!FileTimeToSystemTime(&fileTime, &systemTime))
        return NULL;

    if (!SystemTimeToTzSpecificLocalTime(NULL, &systemTime, &localTime))
        return NULL;

    if (!SystemTimeToFileTime(&systemTime, &utcFileTime))
        return NULL;

    if (!SystemTimeToFileTime(&localTime, &localFileTime))
        return NULL;

    utcFileTimeValue.LowPart = utcFileTime.dwLowDateTime;
    utcFileTimeValue.HighPart = utcFileTime.dwHighDateTime;
    localFileTimeValue.LowPart = localFileTime.dwLowDateTime;
    localFileTimeValue.HighPart = localFileTime.dwHighDateTime;

    // Step 1: Validate SYSTEMTIME ranges before formatting
    if (localTime.wYear < 1601 || localTime.wYear > 30827 ||
        localTime.wMonth < 1 || localTime.wMonth > 12 ||
        localTime.wDay < 1 || localTime.wDay > 31 ||
        localTime.wHour > 23 ||
        localTime.wMinute > 59 ||
        localTime.wSecond > 59)
    {
        return NULL;
    }

    // Step 2: Calculate timezone offset in minutes with overflow protection
    {
        LONGLONG offsetInHundredNs = localFileTimeValue.QuadPart - utcFileTimeValue.QuadPart;
        
        if (offsetInHundredNs > 0)
        {
            offsetMinutes = (offsetInHundredNs + 300000000LL) / 600000000LL;
        }
        else if (offsetInHundredNs < 0)
        {
            offsetMinutes = (offsetInHundredNs - 300000000LL) / 600000000LL;
        }
        else
        {
            offsetMinutes = 0;
        }
    }
    
    absOffsetMinutes = (LONG)(offsetMinutes >= 0 ? offsetMinutes : -offsetMinutes);
    offsetHours = absOffsetMinutes / 60;
    offsetMinuteRemainder = absOffsetMinutes % 60;
    offsetSign = offsetMinutes >= 0 ? L'+' : L'-';

    // Step 3: Format as ISO-8601 with timezone: YYYY-MM-DDTHH:mm:ss±HH:MM
    {
        int charactersWritten = swprintf_s(buffer, sizeof(buffer) / sizeof(WCHAR), 
            L"%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d",
            localTime.wYear,
            localTime.wMonth,
            localTime.wDay,
            localTime.wHour,
            localTime.wMinute,
            localTime.wSecond,
            offsetSign,
            offsetHours,
            offsetMinuteRemainder);

        if (charactersWritten < 0)
            return NULL;
    }

    result = PhCreateString(buffer);
    return result;
}

// Helper function to add a UTF-16 JSON field (returns BOOLEAN for error handling)
static BOOLEAN McpAddUtf16JsonField(
    _In_ PVOID JsonObject,
    _In_ PCSTR Key,
    _In_opt_ PPH_STRING Value
    )
{
    SIZE_T utf8Length;
    PSTR utf8Buffer;

    if (!Value)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return TRUE;
    }

    if (!NT_SUCCESS(PhConvertUtf16ToUtf8Size(&utf8Length, PhGetString(Value), Value->Length)) || utf8Length == 0)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return TRUE;
    }

    utf8Buffer = PhAllocate(utf8Length);
    if (!utf8Buffer)
    {
        // Handle allocation failure gracefully by inserting sentinel string and propagating error.
        PhAddJsonObject(JsonObject, Key, "(allocation failed)");
        return FALSE;
    }

    if (NT_SUCCESS(PhConvertUtf16ToUtf8Buffer(utf8Buffer, utf8Length, NULL, PhGetString(Value), Value->Length)))
    {
        PhAddJsonObject2(JsonObject, Key, utf8Buffer, utf8Length);
        PhFree(utf8Buffer);
        return TRUE;
    }
    else
    {
        PhFree(utf8Buffer);
        PhAddJsonObject(JsonObject, Key, "(conversion failed)");
        return FALSE;
    }
}

// Update McpSerializeProcessInfo to check for failures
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

