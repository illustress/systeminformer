/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <ph.h>
#include <phapp.h>
#include <procprv.h>
#include <provider.h>
#include <json.h>
#include <thirdparty.h>
#include <phnative.h>
#include <lsasup.h>
#include "mcp_server.h"
#include "tool_handlers.h"

// Tool handler: get_time
// Returns current system time as a formatted string
static PPH_STRING McpToolGetTime(
    _In_opt_ PVOID Arguments
    )
{
    SYSTEMTIME systemTime;
    SYSTEMTIME localTime;
    CHAR buffer[256];

    GetSystemTime(&systemTime);
    GetLocalTime(&localTime);

    // Get timezone offset
    TIME_ZONE_INFORMATION tzInfo;
    DWORD tzResult = GetTimeZoneInformation(&tzInfo);
    LONG biasMinutes = tzInfo.Bias;
    if (tzResult == TIME_ZONE_ID_DAYLIGHT)
        biasMinutes += tzInfo.DaylightBias;
    else if (tzResult == TIME_ZONE_ID_STANDARD)
        biasMinutes += tzInfo.StandardBias;

    LONG offsetMinutes = -biasMinutes;
    LONG offsetHours = offsetMinutes / 60;
    LONG offsetMins = (offsetMinutes < 0 ? -offsetMinutes : offsetMinutes) % 60;

    // Get Unix timestamp
    LARGE_INTEGER systemTimeLarge;
    ULONG unixTimestamp = 0;
    PhQuerySystemTime(&systemTimeLarge);
    PhTimeToSecondsSince1970(&systemTimeLarge, &unixTimestamp);

    _snprintf_s(buffer, sizeof(buffer), _TRUNCATE,
        "UTC: %04u-%02u-%02uT%02u:%02u:%02uZ\n"
        "Local: %04u-%02u-%02uT%02u:%02u:%02u%+03ld:%02ld\n"
        "Unix timestamp: %lu",
        systemTime.wYear, systemTime.wMonth, systemTime.wDay,
        systemTime.wHour, systemTime.wMinute, systemTime.wSecond,
        localTime.wYear, localTime.wMonth, localTime.wDay,
        localTime.wHour, localTime.wMinute, localTime.wSecond,
        offsetHours, offsetMins,
        unixTimestamp);

    return PhConvertUtf8ToUtf16(buffer);
}

// Helper: Format FILETIME as ISO-8601 string
static PPH_STRING McpFormatIso8601Time(
    _In_ PLARGE_INTEGER Time
    )
{
    SYSTEMTIME systemTime;
    SYSTEMTIME localTime;
    FILETIME fileTime;
    WCHAR buffer[32];
    PPH_STRING result;

    fileTime.dwLowDateTime = Time->LowPart;
    fileTime.dwHighDateTime = Time->HighPart;

    if (!FileTimeToSystemTime(&fileTime, &systemTime))
        return NULL;

    if (!SystemTimeToTzSpecificLocalTime(NULL, &systemTime, &localTime))
        return NULL;

    // Format as ISO-8601: YYYY-MM-DDTHH:mm:ss
    if (swprintf_s(buffer, ARRAYSIZE(buffer),
        L"%04d-%02d-%02dT%02d:%02d:%02d",
        localTime.wYear, localTime.wMonth, localTime.wDay,
        localTime.wHour, localTime.wMinute, localTime.wSecond) < 0)
        return NULL;

    result = PhCreateString(buffer);
    return result;
}

// Helper: Add UTF-16 string field to JSON object
static VOID McpAddUtf16JsonField(
    _In_ PVOID JsonObject,
    _In_ PCSTR Key,
    _In_opt_ PPH_STRING Value
    )
{
    SIZE_T utf8Length;
    PSTR utf8Buffer;

    if (!Value || Value->Length == 0)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return;
    }

    if (!NT_SUCCESS(PhConvertUtf16ToUtf8Size(&utf8Length, PhGetString(Value), Value->Length)))
    {
        PhAddJsonObject(JsonObject, Key, "");
        return;
    }

    utf8Buffer = PhAllocate(utf8Length);
    if (!utf8Buffer)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return;
    }

    if (NT_SUCCESS(PhConvertUtf16ToUtf8Buffer(utf8Buffer, utf8Length, NULL, PhGetString(Value), Value->Length)))
    {
        PhAddJsonObject2(JsonObject, Key, utf8Buffer, utf8Length);
    }
    else
    {
        PhAddJsonObject(JsonObject, Key, "");
    }

    PhFree(utf8Buffer);
}

// Tool handler: list_processes
// Returns JSON array of process information using System Informer SDK
// Supports optional parameters: nameFilter (string) and includeStats (boolean)
static PPH_STRING McpToolListProcesses(
    _In_opt_ PVOID Arguments
    )
{
    PVOID processes = NULL;
    PSYSTEM_PROCESS_INFORMATION process = NULL;
    PVOID jsonArray = NULL;
    PVOID jsonObject = NULL;
    PPH_STRING timeString = NULL;
    PPH_STRING nameFilterString = NULL;
    PPH_STRING processName = NULL;
    PPH_STRING fileName = NULL;
    BOOLEAN includeStats = FALSE;
    SIZE_T jsonLength;
    PCSTR jsonString = NULL;
    PPH_STRING result = NULL;
    NTSTATUS status;
    ULONG processCount = 0;
    ULONG filteredCount = 0;

    MCP_DEBUG_PRINTF("McpToolListProcesses: ENTER");

    // Step 1: Parse optional parameters (support both named and positional params)
    MCP_DEBUG_PRINTF("McpToolListProcesses: parsing parameters");
    if (Arguments)
    {
        PVOID nameFilterObj = NULL;
        enum json_type paramsType = json_object_get_type(Arguments);

        if (paramsType == json_type_object)
        {
            nameFilterObj = PhGetJsonObject(Arguments, "nameFilter");
            includeStats = PhGetJsonObjectBool(Arguments, "includeStats");
        }
        else if (paramsType == json_type_array)
        {
            size_t paramCount = json_object_array_length(Arguments);

            if (paramCount >= 1)
                nameFilterObj = json_object_array_get_idx(Arguments, 0);
            if (paramCount >= 2)
            {
                PVOID includeStatsObj = json_object_array_get_idx(Arguments, 1);
                includeStats = json_object_get_boolean(includeStatsObj) ? TRUE : FALSE;
            }
        }

        if (nameFilterObj)
        {
            nameFilterString = PhGetJsonObjectString(nameFilterObj);
            if (nameFilterString && nameFilterString->Length == 0)
            {
                PhDereferenceObject(nameFilterString);
                nameFilterString = NULL;
            }
        }
    }

    // Step 2: Enumerate processes directly using PhEnumProcesses (no provider needed)
    MCP_DEBUG_PRINTF("McpToolListProcesses: calling PhEnumProcesses() directly");
    __try
    {
        status = PhEnumProcesses(&processes);
        if (!NT_SUCCESS(status))
        {
            MCP_DEBUG_PRINTF("McpToolListProcesses: PhEnumProcesses() failed with status 0x%08X", (ULONG)status);
            if (nameFilterString)
                PhDereferenceObject(nameFilterString);
            jsonArray = PhCreateJsonArray();
            if (jsonArray)
            {
                jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
                if (jsonString && jsonLength > 0)
                {
                    result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
                }
                PhFreeJsonObject(jsonArray);
            }
            return result ? result : PhReferenceEmptyString();
        }
        MCP_DEBUG_PRINTF("McpToolListProcesses: PhEnumProcesses() succeeded");
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        MCP_DEBUG_PRINTF("McpToolListProcesses: EXCEPTION 0x%08X in PhEnumProcesses()", GetExceptionCode());
        if (nameFilterString)
            PhDereferenceObject(nameFilterString);
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    // Step 3: Count processes first (for logging)
    process = PH_FIRST_PROCESS(processes);
    while (process)
    {
        processCount++;
        process = PH_NEXT_PROCESS(process);
    }
    MCP_DEBUG_PRINTF("McpToolListProcesses: found %lu processes", processCount);

    if (processCount == 0)
    {
        MCP_DEBUG_PRINTF("McpToolListProcesses: no processes found, returning empty array");
        if (processes)
            PhFree(processes);
        if (nameFilterString)
            PhDereferenceObject(nameFilterString);
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    // Step 3: Create JSON array
    MCP_DEBUG_PRINTF("McpToolListProcesses: creating JSON array");
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        MCP_DEBUG_PRINTF("McpToolListProcesses: failed to create JSON array");
        if (processes)
            PhFree(processes);
        if (nameFilterString)
            PhDereferenceObject(nameFilterString);
        return PhReferenceEmptyString();
    }

    // Step 4: Convert each process to JSON object
    MCP_DEBUG_PRINTF("McpToolListProcesses: processing %lu processes", processCount);
    process = PH_FIRST_PROCESS(processes);
    while (process)
    {
        BOOLEAN shouldInclude = TRUE;
        PPH_STRING processNameStr = NULL;
        PPH_STRING fileNameStr = NULL;
        PPH_STRING commandLineStr = NULL;
        PPH_STRING userNameStr = NULL;
        HANDLE processHandle = NULL;
        HANDLE tokenHandle = NULL;
        BOOLEAN isElevated = FALSE;
        BOOLEAN isWow64 = FALSE;
        BOOLEAN isProtected = FALSE;
        UCHAR priorityClass = 0;
        PS_PROTECTION protection = { 0 };

        // Step 4a: Get process name from ImageName
        if (process->ImageName.Buffer && process->ImageName.Length > 0)
        {
            processNameStr = PhCreateStringFromUnicodeString(&process->ImageName);
        }

        // Step 4b: Apply name filter if specified
        if (nameFilterString && processNameStr)
        {
            if (PhFindStringInStringRef(&processNameStr->sr, &nameFilterString->sr, TRUE) == SIZE_MAX)
            {
                shouldInclude = FALSE;
            }
        }

        if (!shouldInclude)
        {
            if (processNameStr)
                PhDereferenceObject(processNameStr);
            process = PH_NEXT_PROCESS(process);
            continue;
        }

        // Step 4c: Get file name (optional - may fail for some processes)
        if (PH_IS_REAL_PROCESS_ID(process->UniqueProcessId))
        {
            if (NT_SUCCESS(PhGetProcessImageFileNameByProcessId(process->UniqueProcessId, &fileNameStr)))
            {
                // Got file name
            }
            else
            {
                fileNameStr = NULL;
            }
        }

        // Step 4d: Get additional info by opening the process (optional)
        if (PH_IS_REAL_PROCESS_ID(process->UniqueProcessId))
        {
            // Try to open with limited access first (faster, works for more processes)
            if (NT_SUCCESS(PhOpenProcess(&processHandle, PROCESS_QUERY_LIMITED_INFORMATION, process->UniqueProcessId)))
            {
                // Get command line (optional)
                if (NT_SUCCESS(PhGetProcessCommandLine(processHandle, &commandLineStr)))
                {
                    // Got command line
                }

                // Get WOW64 status
                PhGetProcessIsWow64(processHandle, &isWow64);

                // Get priority class
                PhGetProcessPriorityClass(processHandle, &priorityClass);

                // Get protection status
                PhGetProcessProtection(processHandle, &protection);
                isProtected = (protection.Type != 0);

                // Get user name and elevation from token
                if (NT_SUCCESS(PhOpenProcessToken(processHandle, TOKEN_QUERY, &tokenHandle)))
                {
                    PH_TOKEN_USER tokenUser;

                    // Get user name
                    if (NT_SUCCESS(PhGetTokenUser(tokenHandle, &tokenUser)))
                    {
                        userNameStr = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
                    }

                    // Get elevation status
                    PhGetTokenElevation(tokenHandle, &isElevated);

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
                    if (NT_SUCCESS(PhGetProcessCommandLine(processHandle, &commandLineStr)))
                    {
                        // Got command line
                    }
                    PhGetProcessIsWow64(processHandle, &isWow64);
                    PhGetProcessPriorityClass(processHandle, &priorityClass);
                    PhGetProcessProtection(processHandle, &protection);
                    isProtected = (protection.Type != 0);

                    // Get user name and elevation from token
                    if (NT_SUCCESS(PhOpenProcessToken(processHandle, TOKEN_QUERY, &tokenHandle)))
                    {
                        PH_TOKEN_USER tokenUser;

                        if (NT_SUCCESS(PhGetTokenUser(tokenHandle, &tokenUser)))
                        {
                            userNameStr = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
                        }

                        PhGetTokenElevation(tokenHandle, &isElevated);

                        NtClose(tokenHandle);
                        tokenHandle = NULL;
                    }

                    NtClose(processHandle);
                    processHandle = NULL;
                }
            }
        }

        // Step 4e: Create JSON object
        jsonObject = PhCreateJsonObject();
        if (!jsonObject)
        {
            if (processNameStr)
                PhDereferenceObject(processNameStr);
            if (fileNameStr)
                PhDereferenceObject(fileNameStr);
            if (commandLineStr)
                PhDereferenceObject(commandLineStr);
            if (userNameStr)
                PhDereferenceObject(userNameStr);
            process = PH_NEXT_PROCESS(process);
            continue;
        }

        // Step 4f: Add basic process information (matching McpServer format)
        PhAddJsonObjectUInt64(jsonObject, "processId", HandleToUlong(process->UniqueProcessId));
        PhAddJsonObjectUInt64(jsonObject, "parentProcessId", HandleToUlong(process->InheritedFromUniqueProcessId));

        McpAddUtf16JsonField(jsonObject, "processName", processNameStr);
        McpAddUtf16JsonField(jsonObject, "fileName", fileNameStr);
        McpAddUtf16JsonField(jsonObject, "commandLine", commandLineStr);

        PhAddJsonObjectUInt64(jsonObject, "sessionId", process->SessionId);

        // Step 4g: Format create time as ISO-8601
        timeString = McpFormatIso8601Time(&process->CreateTime);
        if (timeString)
        {
            McpAddUtf16JsonField(jsonObject, "createTime", timeString);
            PhDereferenceObject(timeString);
            timeString = NULL;
        }
        else
        {
            PhAddJsonObject(jsonObject, "createTime", "");
        }

        McpAddUtf16JsonField(jsonObject, "userName", userNameStr);

        // Step 4h: Add boolean flags (matching McpServer format)
        PhAddJsonObjectInt64(jsonObject, "isElevated", isElevated ? 1 : 0);
        PhAddJsonObjectInt64(jsonObject, "isDotNet", 0); // Note: IsDotNet requires process provider, set to 0 for now
        PhAddJsonObjectInt64(jsonObject, "isWow64", isWow64 ? 1 : 0);
        PhAddJsonObjectInt64(jsonObject, "isProtected", isProtected ? 1 : 0);
        PhAddJsonObjectUInt64(jsonObject, "priorityClass", priorityClass);

        // Step 4i: Add statistics if requested (matching McpServer field names)
        if (includeStats)
        {
            // CPU usage (set to 0.0 since we don't have process provider for accurate calculation)
            PhAddJsonObjectDouble(jsonObject, "cpuUsage", 0.0);
            
            // Memory
            PhAddJsonObjectUInt64(jsonObject, "workingSetSize", process->WorkingSetSize);
            PhAddJsonObjectUInt64(jsonObject, "privateBytes", process->PagefileUsage);
            PhAddJsonObjectUInt64(jsonObject, "numberOfThreads", process->NumberOfThreads);
            PhAddJsonObjectUInt64(jsonObject, "numberOfHandles", process->HandleCount);
            
            // Enhanced fields (matching McpServer format)
            PhAddJsonObjectUInt64(jsonObject, "peakWorkingSetSize", process->PeakWorkingSetSize);
            PhAddJsonObjectUInt64(jsonObject, "peakVirtualSize", 0); // Not available in SYSTEM_PROCESS_INFORMATION
            PhAddJsonObjectUInt64(jsonObject, "peakPageFileUsage", process->PeakPagefileUsage);
            PhAddJsonObjectUInt64(jsonObject, "pageFaultCount", process->PageFaultCount);
            PhAddJsonObjectUInt64(jsonObject, "virtualSize", process->VirtualSize);
            PhAddJsonObjectUInt64(jsonObject, "pageFileUsage", process->PagefileUsage);
            PhAddJsonObjectUInt64(jsonObject, "readOperationCount", process->ReadOperationCount.QuadPart);
            PhAddJsonObjectUInt64(jsonObject, "writeOperationCount", process->WriteOperationCount.QuadPart);
            PhAddJsonObjectUInt64(jsonObject, "readTransferCount", process->ReadTransferCount.QuadPart);
            PhAddJsonObjectUInt64(jsonObject, "writeTransferCount", process->WriteTransferCount.QuadPart);
        }

        // Step 4j: Add to array
        PhAddJsonArrayObject(jsonArray, jsonObject);
        jsonObject = NULL;
        filteredCount++;

        // Cleanup
        if (processNameStr)
            PhDereferenceObject(processNameStr);
        if (fileNameStr)
            PhDereferenceObject(fileNameStr);
        if (commandLineStr)
            PhDereferenceObject(commandLineStr);
        if (userNameStr)
            PhDereferenceObject(userNameStr);
        if (processHandle)
            NtClose(processHandle);
        if (tokenHandle)
            NtClose(tokenHandle);

        process = PH_NEXT_PROCESS(process);
    }

    MCP_DEBUG_PRINTF("McpToolListProcesses: processed %lu processes, %lu included after filtering", processCount, filteredCount);

    // Step 5: Serialize JSON array to string
    MCP_DEBUG_PRINTF("McpToolListProcesses: serializing JSON array");
    jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (jsonString && jsonLength > 0)
    {
        MCP_DEBUG_PRINTF("McpToolListProcesses: JSON serialized, length=%llu", (ULONGLONG)jsonLength);
        result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
        if (result)
        {
            MCP_DEBUG_PRINTF("McpToolListProcesses: result string created, length=%lu", (ULONG)(result->Length / sizeof(WCHAR)));
        }
        else
        {
            MCP_DEBUG_PRINTF("McpToolListProcesses: failed to convert JSON to UTF-16");
        }
    }
    else
    {
        MCP_DEBUG_PRINTF("McpToolListProcesses: JSON serialization failed or empty");
    }

    // Step 6: Cleanup
    MCP_DEBUG_PRINTF("McpToolListProcesses: entering cleanup");
    if (processes)
    {
        PhFree(processes);
        processes = NULL;
    }
    if (jsonArray)
        PhFreeJsonObject(jsonArray);
    if (jsonObject)
        PhFreeJsonObject(jsonObject);
    if (timeString)
        PhDereferenceObject(timeString);
    if (nameFilterString)
        PhDereferenceObject(nameFilterString);

    MCP_DEBUG_PRINTF("McpToolListProcesses: EXIT, returning %lu processes", filteredCount);
    return result ? result : PhReferenceEmptyString();
}

// Tool handler: get_process_details
// Returns detailed information about a specific process by processId
// Supports optional parameter: includeEnvironment (boolean)
static PPH_STRING McpToolGetProcessDetails(
    _In_opt_ PVOID Arguments
    )
{
    PVOID processes = NULL;
    PSYSTEM_PROCESS_INFORMATION process = NULL;
    PVOID jsonObject = NULL;
    PPH_STRING timeString = NULL;
    PPH_STRING processName = NULL;
    PPH_STRING fileName = NULL;
    PPH_STRING commandLineStr = NULL;
    PPH_STRING userNameStr = NULL;
    BOOLEAN includeEnvironment = FALSE;
    SIZE_T jsonLength;
    PCSTR jsonString = NULL;
    PPH_STRING result = NULL;
    NTSTATUS status;
    HANDLE targetProcessId = NULL;
    BOOLEAN processFound = FALSE;
    HANDLE processHandle = NULL;
    HANDLE tokenHandle = NULL;
    BOOLEAN isElevated = FALSE;
    BOOLEAN isWow64 = FALSE;
    BOOLEAN isProtected = FALSE;
    UCHAR priorityClass = 0;
    PS_PROTECTION protection = { 0 };

    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: ENTER");

    // Step 1: Parse required processId parameter and optional includeEnvironment
    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: parsing parameters");
    if (!Arguments)
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: missing arguments");
        return PhReferenceEmptyString();
    }

    PVOID processIdObj = NULL;
    enum json_type argsType = json_object_get_type(Arguments);

    if (argsType == json_type_object)
    {
        processIdObj = PhGetJsonObject(Arguments, "processId");
        includeEnvironment = PhGetJsonObjectBool(Arguments, "includeEnvironment");
    }
    else if (argsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(Arguments);
        if (paramCount >= 1)
            processIdObj = json_object_array_get_idx(Arguments, 0);
        if (paramCount >= 2)
        {
            PVOID includeEnvObj = json_object_array_get_idx(Arguments, 1);
            includeEnvironment = json_object_get_boolean(includeEnvObj) ? TRUE : FALSE;
        }
    }

    if (!processIdObj)
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: missing processId parameter");
        return PhReferenceEmptyString();
    }

    // Step 2: Extract processId (support both integer and string)
    enum json_type processIdType = json_object_get_type(processIdObj);
    if (processIdType == json_type_int)
    {
        targetProcessId = ULongToHandle((ULONG)json_object_get_int64(processIdObj));
    }
    else if (processIdType == json_type_string)
    {
        PPH_STRING processIdString = PhGetJsonObjectString(processIdObj);
        if (processIdString)
        {
            ULONG64 processIdValue64 = 0;
            if (PhStringToInteger64(&processIdString->sr, 10, (PLONG64)&processIdValue64) && 
                processIdValue64 <= ULONG_MAX && processIdValue64 >= 0)
            {
                targetProcessId = ULongToHandle((ULONG)processIdValue64);
            }
            PhDereferenceObject(processIdString);
        }
    }

    if (!targetProcessId || !PH_IS_REAL_PROCESS_ID(targetProcessId))
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: invalid processId");
        return PhReferenceEmptyString();
    }

    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: looking for processId=%lu", HandleToUlong(targetProcessId));

    // Step 3: Enumerate processes to find the target process
    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: calling PhEnumProcesses()");
    __try
    {
        status = PhEnumProcesses(&processes);
        if (!NT_SUCCESS(status))
        {
            MCP_DEBUG_PRINTF("McpToolGetProcessDetails: PhEnumProcesses() failed with status 0x%08X", (ULONG)status);
            return PhReferenceEmptyString();
        }
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: PhEnumProcesses() succeeded");
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: EXCEPTION 0x%08X in PhEnumProcesses()", GetExceptionCode());
        return PhReferenceEmptyString();
    }

    // Step 4: Find the target process
    process = PH_FIRST_PROCESS(processes);
    while (process)
    {
        if (process->UniqueProcessId == targetProcessId)
        {
            processFound = TRUE;
            break;
        }
        process = PH_NEXT_PROCESS(process);
    }

    if (!processFound)
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: process not found");
        if (processes)
            PhFree(processes);
        return PhReferenceEmptyString();
    }

    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: process found");

    // Step 5: Get process name from ImageName
    if (process->ImageName.Buffer && process->ImageName.Length > 0)
    {
        processName = PhCreateStringFromUnicodeString(&process->ImageName);
    }

    // Step 6: Get file name (optional - may fail for some processes)
    if (NT_SUCCESS(PhGetProcessImageFileNameByProcessId(targetProcessId, &fileName)))
    {
        // Got file name
    }

    // Step 7: Get additional info by opening the process (optional)
    // Try to open with limited access first (faster, works for more processes)
    if (NT_SUCCESS(PhOpenProcess(&processHandle, PROCESS_QUERY_LIMITED_INFORMATION, targetProcessId)))
    {
        // Get command line (optional)
        if (NT_SUCCESS(PhGetProcessCommandLine(processHandle, &commandLineStr)))
        {
            // Got command line
        }

        // Get WOW64 status
        PhGetProcessIsWow64(processHandle, &isWow64);

        // Get priority class
        PhGetProcessPriorityClass(processHandle, &priorityClass);

        // Get protection status
        PhGetProcessProtection(processHandle, &protection);
        isProtected = (protection.Type != 0);

        // Get user name and elevation from token
        if (NT_SUCCESS(PhOpenProcessToken(processHandle, TOKEN_QUERY, &tokenHandle)))
        {
            PH_TOKEN_USER tokenUser;

            // Get user name
            if (NT_SUCCESS(PhGetTokenUser(tokenHandle, &tokenUser)))
            {
                userNameStr = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
            }

            // Get elevation status
            PhGetTokenElevation(tokenHandle, &isElevated);

            NtClose(tokenHandle);
            tokenHandle = NULL;
        }

        NtClose(processHandle);
        processHandle = NULL;
    }
    else
    {
        // Try with full access as fallback (may fail for protected processes)
        if (NT_SUCCESS(PhOpenProcess(&processHandle, PROCESS_QUERY_INFORMATION, targetProcessId)))
        {
            if (NT_SUCCESS(PhGetProcessCommandLine(processHandle, &commandLineStr)))
            {
                // Got command line
            }
            PhGetProcessIsWow64(processHandle, &isWow64);
            PhGetProcessPriorityClass(processHandle, &priorityClass);
            PhGetProcessProtection(processHandle, &protection);
            isProtected = (protection.Type != 0);

            // Get user name and elevation from token
            if (NT_SUCCESS(PhOpenProcessToken(processHandle, TOKEN_QUERY, &tokenHandle)))
            {
                PH_TOKEN_USER tokenUser;

                if (NT_SUCCESS(PhGetTokenUser(tokenHandle, &tokenUser)))
                {
                    userNameStr = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
                }

                PhGetTokenElevation(tokenHandle, &isElevated);

                NtClose(tokenHandle);
                tokenHandle = NULL;
            }

            NtClose(processHandle);
            processHandle = NULL;
        }
    }

    // Step 8: Create JSON object
    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: failed to create JSON object");
        if (processes)
            PhFree(processes);
        if (processName)
            PhDereferenceObject(processName);
        if (fileName)
            PhDereferenceObject(fileName);
        if (commandLineStr)
            PhDereferenceObject(commandLineStr);
        if (userNameStr)
            PhDereferenceObject(userNameStr);
        return PhReferenceEmptyString();
    }

    // Step 9: Add basic process information (matching McpServer format)
    PhAddJsonObjectUInt64(jsonObject, "processId", HandleToUlong(process->UniqueProcessId));
    PhAddJsonObjectUInt64(jsonObject, "parentProcessId", HandleToUlong(process->InheritedFromUniqueProcessId));

    McpAddUtf16JsonField(jsonObject, "processName", processName);
    McpAddUtf16JsonField(jsonObject, "fileName", fileName);
    McpAddUtf16JsonField(jsonObject, "commandLine", commandLineStr);

    PhAddJsonObjectUInt64(jsonObject, "sessionId", process->SessionId);

    // Step 10: Format create time as ISO-8601
    timeString = McpFormatIso8601Time(&process->CreateTime);
    if (timeString)
    {
        McpAddUtf16JsonField(jsonObject, "createTime", timeString);
        PhDereferenceObject(timeString);
        timeString = NULL;
    }
    else
    {
        PhAddJsonObject(jsonObject, "createTime", "");
    }

    McpAddUtf16JsonField(jsonObject, "userName", userNameStr);

    // Step 11: Add boolean flags (matching McpServer format)
    PhAddJsonObjectInt64(jsonObject, "isElevated", isElevated ? 1 : 0);
    PhAddJsonObjectInt64(jsonObject, "isDotNet", 0); // Note: IsDotNet requires process provider, set to 0 for now
    PhAddJsonObjectInt64(jsonObject, "isWow64", isWow64 ? 1 : 0);
    PhAddJsonObjectInt64(jsonObject, "isProtected", isProtected ? 1 : 0);
    PhAddJsonObjectUInt64(jsonObject, "priorityClass", priorityClass);

    // Step 12: Always include statistics for get_process_details (matching McpServer behavior)
    // CPU usage (set to 0.0 since we don't have process provider for accurate calculation)
    PhAddJsonObjectDouble(jsonObject, "cpuUsage", 0.0);
    
    // Memory
    PhAddJsonObjectUInt64(jsonObject, "workingSetSize", process->WorkingSetSize);
    PhAddJsonObjectUInt64(jsonObject, "privateBytes", process->PagefileUsage);
    PhAddJsonObjectUInt64(jsonObject, "numberOfThreads", process->NumberOfThreads);
    PhAddJsonObjectUInt64(jsonObject, "numberOfHandles", process->HandleCount);
    
    // Enhanced fields (matching McpServer format)
    PhAddJsonObjectUInt64(jsonObject, "peakWorkingSetSize", process->PeakWorkingSetSize);
    PhAddJsonObjectUInt64(jsonObject, "peakVirtualSize", 0); // Not available in SYSTEM_PROCESS_INFORMATION
    PhAddJsonObjectUInt64(jsonObject, "peakPageFileUsage", process->PeakPagefileUsage);
    PhAddJsonObjectUInt64(jsonObject, "pageFaultCount", process->PageFaultCount);
    PhAddJsonObjectUInt64(jsonObject, "virtualSize", process->VirtualSize);
    PhAddJsonObjectUInt64(jsonObject, "pageFileUsage", process->PagefileUsage);
    PhAddJsonObjectUInt64(jsonObject, "readOperationCount", process->ReadOperationCount.QuadPart);
    PhAddJsonObjectUInt64(jsonObject, "writeOperationCount", process->WriteOperationCount.QuadPart);
    PhAddJsonObjectUInt64(jsonObject, "readTransferCount", process->ReadTransferCount.QuadPart);
    PhAddJsonObjectUInt64(jsonObject, "writeTransferCount", process->WriteTransferCount.QuadPart);

    // Step 13: Handle includeEnvironment parameter (if requested)
    // Note: Environment variables require PROCESS_VM_READ access and may fail for protected processes
    if (includeEnvironment)
    {
        PVOID environmentArray = PhCreateJsonArray();
        if (environmentArray)
        {
            // Try to get environment variables
            HANDLE envProcessHandle = NULL;
            if (NT_SUCCESS(PhOpenProcess(&envProcessHandle, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, targetProcessId)))
            {
                PVOID environment = NULL;
                ULONG environmentLength = 0;
                ULONG enumerationKey = 0;
                PH_ENVIRONMENT_VARIABLE variable;
                
                if (NT_SUCCESS(PhGetProcessEnvironment(envProcessHandle, isWow64, &environment, &environmentLength)))
                {
                    // Enumerate environment variables using System Informer helper
                    enumerationKey = 0;
                    while (NT_SUCCESS(PhEnumProcessEnvironmentVariables(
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
                            // Convert to UTF-8 for JSON
                            PPH_BYTES envVarUtf8 = PhConvertUtf16ToUtf8Ex(envVarString->Buffer, envVarString->Length);
                            if (envVarUtf8)
                            {
                                PhAddJsonObject2(environmentArray, NULL, envVarUtf8->Buffer, envVarUtf8->Length);
                                PhDereferenceObject(envVarUtf8);
                            }
                            PhDereferenceObject(envVarString);
                        }
                    }
                    
                    PhFreePage(environment);
                }
                
                NtClose(envProcessHandle);
            }
            
            PhAddJsonObjectValue(jsonObject, "environment", environmentArray);
        }
    }

    // Step 14: Serialize JSON object to string
    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: serializing JSON object");
    jsonString = json_object_to_json_string_length(jsonObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (jsonString && jsonLength > 0)
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: JSON serialized, length=%llu", (ULONGLONG)jsonLength);
        result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
        if (result)
        {
            MCP_DEBUG_PRINTF("McpToolGetProcessDetails: result string created, length=%lu", (ULONG)(result->Length / sizeof(WCHAR)));
        }
        else
        {
            MCP_DEBUG_PRINTF("McpToolGetProcessDetails: failed to convert JSON to UTF-16");
        }
    }
    else
    {
        MCP_DEBUG_PRINTF("McpToolGetProcessDetails: JSON serialization failed or empty");
    }

    // Step 15: Cleanup
    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: entering cleanup");
    if (processes)
    {
        PhFree(processes);
        processes = NULL;
    }
    if (jsonObject)
        PhFreeJsonObject(jsonObject);
    if (timeString)
        PhDereferenceObject(timeString);
    if (processName)
        PhDereferenceObject(processName);
    if (fileName)
        PhDereferenceObject(fileName);
    if (commandLineStr)
        PhDereferenceObject(commandLineStr);
    if (userNameStr)
        PhDereferenceObject(userNameStr);
    if (processHandle)
        NtClose(processHandle);
    if (tokenHandle)
        NtClose(tokenHandle);

    MCP_DEBUG_PRINTF("McpToolGetProcessDetails: EXIT");
    return result ? result : PhReferenceEmptyString();
}

VOID McpRegisterToolHandlers(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register get_time tool
    registration.Name = "get_time";
    registration.Description = "Get current system time in ISO 8601 format (UTC and local time)";
    registration.Handler = McpToolGetTime;
    McpServerRegisterTool(&registration);

    // Register list_processes tool
    registration.Name = "list_processes";
    registration.Description = "Enumerate running processes with IDs, names, and optional CPU/memory stats";
    registration.Handler = McpToolListProcesses;
    McpServerRegisterTool(&registration);

    // Register get_process_details tool
    registration.Name = "get_process_details";
    registration.Description = "Get detailed information about a specific process by processId, with optional environment variables";
    registration.Handler = McpToolGetProcessDetails;
    McpServerRegisterTool(&registration);
}
