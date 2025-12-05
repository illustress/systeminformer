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
#include <memprv.h>
#include <hndlinfo.h>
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

// Helper: Format pointer as hex string
static PPH_STRING McpFormatPointer(
    _In_ PVOID Pointer
    )
{
    WCHAR buffer[PH_PTR_STR_LEN_1];
    PhPrintPointer(buffer, Pointer);
    return PhCreateString(buffer);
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

// Context structures for enumeration callbacks
typedef struct _MCP_THREAD_INFO {
    HANDLE ThreadId;
    HANDLE ProcessId;
    LONG BasePriority;
    LONG Priority;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
} MCP_THREAD_INFO, *PMCP_THREAD_INFO;

typedef struct _MCP_ENUM_THREAD_CONTEXT {
    PMCP_THREAD_INFO Threads;
    ULONG* Count;
    ULONG* Capacity;
} MCP_ENUM_THREAD_CONTEXT, *PMCP_ENUM_THREAD_CONTEXT;

typedef struct _MCP_MODULE_INFO {
    PVOID BaseAddress;
    ULONGLONG Size;
    PPH_STRING FileName;
    PPH_STRING BaseName;
    ULONG LoadCount;
    PVOID EntryPoint;
} MCP_MODULE_INFO, *PMCP_MODULE_INFO;

typedef struct _MCP_ENUM_MODULE_CONTEXT {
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

    // Resize array if needed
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

    // Get thread basic information
    status = PhGetThreadBasicInformation(ThreadHandle, &basicInfo);
    if (NT_SUCCESS(status))
    {
        threadInfo->ThreadId = basicInfo.ClientId.UniqueThread;
        threadInfo->ProcessId = basicInfo.ClientId.UniqueProcess;
        threadInfo->BasePriority = basicInfo.BasePriority;
        threadInfo->Priority = basicInfo.Priority;
    }

    // Get thread times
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

    // Resize array if needed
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

    // Copy module information
    moduleInfo->BaseAddress = Module->DllBase;
    moduleInfo->Size = Module->SizeOfImage;
    moduleInfo->LoadCount = Module->ObsoleteLoadCount;
    moduleInfo->EntryPoint = Module->EntryPoint;

    // Convert UNICODE_STRING to PPH_STRING for full DLL name
    if (Module->FullDllName.Buffer && Module->FullDllName.Length > 0)
    {
        fileName = PhCreateStringEx(Module->FullDllName.Buffer, Module->FullDllName.Length);
        moduleInfo->FileName = fileName;
    }

    // Convert UNICODE_STRING to PPH_STRING for base DLL name
    if (Module->BaseDllName.Buffer && Module->BaseDllName.Length > 0)
    {
        baseName = PhCreateStringEx(Module->BaseDllName.Buffer, Module->BaseDllName.Length);
        moduleInfo->BaseName = baseName;
    }

    (*enumContext->Count)++;
    return TRUE;
}

// Tool handler: list_threads
// Returns JSON array of thread information for a specific process
static PPH_STRING McpToolListThreads(
    _In_opt_ PVOID Arguments
    )
{
    HANDLE processHandle = NULL;
    HANDLE targetProcessId = NULL;
    PVOID jsonArray = NULL;
    PVOID jsonObject = NULL;
    PPH_STRING result = NULL;
    NTSTATUS status;
    ULONG threadCount = 0;
    ULONG threadCapacity = 16;
    PMCP_THREAD_INFO threads = NULL;

    MCP_DEBUG_PRINTF("McpToolListThreads: ENTER");

    // Step 1: Parse required processId parameter
    if (!Arguments)
    {
        MCP_DEBUG_PRINTF("McpToolListThreads: missing arguments");
        return PhReferenceEmptyString();
    }

    PVOID processIdObj = NULL;
    enum json_type argsType = json_object_get_type(Arguments);

    if (argsType == json_type_object)
    {
        processIdObj = PhGetJsonObject(Arguments, "processId");
    }
    else if (argsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(Arguments);
        if (paramCount >= 1)
            processIdObj = json_object_array_get_idx(Arguments, 0);
    }

    if (!processIdObj)
    {
        MCP_DEBUG_PRINTF("McpToolListThreads: missing processId parameter");
        return PhReferenceEmptyString();
    }

    targetProcessId = UlongToHandle((ULONG)json_object_get_int64(processIdObj));
    if (!targetProcessId)
    {
        MCP_DEBUG_PRINTF("McpToolListThreads: invalid processId");
        return PhReferenceEmptyString();
    }

    // Step 2: Open process (with exception handling)
    __try
    {
        status = PhOpenProcess(&processHandle, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, targetProcessId);
        if (!NT_SUCCESS(status))
        {
            status = PhOpenProcess(&processHandle, PROCESS_QUERY_LIMITED_INFORMATION, targetProcessId);
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        MCP_DEBUG_PRINTF("McpToolListThreads: EXCEPTION 0x%08X in PhOpenProcess()", exceptionCode);
        // Return valid empty JSON array on exception
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("McpToolListThreads: failed to open process, status=0x%08X", (ULONG)status);
        // Return valid empty JSON array on error
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    // Step 3: Allocate initial thread array
    threads = PhAllocate(threadCapacity * sizeof(MCP_THREAD_INFO));
    if (!threads)
    {
        NtClose(processHandle);
        return PhReferenceEmptyString();
    }

    // Step 4: Enumerate threads using callback pattern (with exception handling)
    __try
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
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        MCP_DEBUG_PRINTF("McpToolListThreads: EXCEPTION 0x%08X in PhEnumNextThread()", exceptionCode);
        if (threads)
            PhFree(threads);
        NtClose(processHandle);
        // Return valid empty JSON array on exception
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status) && status != STATUS_NO_MORE_ENTRIES)
    {
        if (threads)
            PhFree(threads);
        MCP_DEBUG_PRINTF("McpToolListThreads: enumeration failed, status=0x%08X", (ULONG)status);
        return PhReferenceEmptyString();
    }

    // Step 5: Create JSON array
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        if (threads)
            PhFree(threads);
        return PhReferenceEmptyString();
    }

    // Step 6: Serialize threads to JSON
    for (ULONG i = 0; i < threadCount; i++)
    {
        jsonObject = PhCreateJsonObject();
        if (!jsonObject)
            break;

        PhAddJsonObjectUInt64(jsonObject, "threadId", HandleToUlong(threads[i].ThreadId));
        PhAddJsonObjectUInt64(jsonObject, "processId", HandleToUlong(threads[i].ProcessId));
        PhAddJsonObjectInt64(jsonObject, "basePriority", threads[i].BasePriority);
        PhAddJsonObjectInt64(jsonObject, "priority", threads[i].Priority);
        PhAddJsonObjectInt64(jsonObject, "kernelTime", threads[i].KernelTime.QuadPart);
        PhAddJsonObjectInt64(jsonObject, "userTime", threads[i].UserTime.QuadPart);

        PhAddJsonArrayObject(jsonArray, jsonObject);
    }

    if (threads)
        PhFree(threads);

    // Step 7: Serialize JSON array to string
    SIZE_T jsonLength;
    PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (jsonString && jsonLength > 0)
    {
        result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
    }

    if (jsonArray)
        PhFreeJsonObject(jsonArray);

    MCP_DEBUG_PRINTF("McpToolListThreads: EXIT");
    return result ? result : PhReferenceEmptyString();
}

// Tool handler: list_modules
// Returns JSON array of loaded modules/DLLs for a specific process
static PPH_STRING McpToolListModules(
    _In_opt_ PVOID Arguments
    )
{
    HANDLE processHandle = NULL;
    HANDLE targetProcessId = NULL;
    PVOID jsonArray = NULL;
    PVOID jsonObject = NULL;
    PPH_STRING result = NULL;
    PPH_STRING baseAddressString = NULL;
    PPH_STRING entryPointString = NULL;
    NTSTATUS status;
    ULONG moduleCount = 0;
    ULONG moduleCapacity = 16;
    PMCP_MODULE_INFO modules = NULL;

    MCP_DEBUG_PRINTF("McpToolListModules: ENTER");

    // Step 1: Parse required processId parameter
    if (!Arguments)
    {
        MCP_DEBUG_PRINTF("McpToolListModules: missing arguments");
        return PhReferenceEmptyString();
    }

    PVOID processIdObj = NULL;
    enum json_type argsType = json_object_get_type(Arguments);

    if (argsType == json_type_object)
    {
        processIdObj = PhGetJsonObject(Arguments, "processId");
    }
    else if (argsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(Arguments);
        if (paramCount >= 1)
            processIdObj = json_object_array_get_idx(Arguments, 0);
    }

    if (!processIdObj)
    {
        MCP_DEBUG_PRINTF("McpToolListModules: missing processId parameter");
        return PhReferenceEmptyString();
    }

    targetProcessId = UlongToHandle((ULONG)json_object_get_int64(processIdObj));
    if (!targetProcessId)
    {
        MCP_DEBUG_PRINTF("McpToolListModules: invalid processId");
        return PhReferenceEmptyString();
    }

    // Step 2: Open process (with exception handling)
    __try
    {
        status = PhOpenProcess(&processHandle, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, targetProcessId);
        if (!NT_SUCCESS(status))
        {
            status = PhOpenProcess(&processHandle, PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, targetProcessId);
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        MCP_DEBUG_PRINTF("McpToolListModules: EXCEPTION 0x%08X in PhOpenProcess()", exceptionCode);
        // Return valid empty JSON array on exception
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("McpToolListModules: failed to open process, status=0x%08X", (ULONG)status);
        // Return valid empty JSON array on error
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    // Step 3: Allocate initial module array
    modules = PhAllocate(moduleCapacity * sizeof(MCP_MODULE_INFO));
    if (!modules)
    {
        NtClose(processHandle);
        return PhReferenceEmptyString();
    }

    // Step 4: Enumerate modules using callback pattern (with exception handling)
    __try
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

        // Update modules pointer in case callback reallocated the buffer
        modules = context.Modules;
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        MCP_DEBUG_PRINTF("McpToolListModules: EXCEPTION 0x%08X in PhEnumProcessModulesEx()", exceptionCode);
        // Free any modules we allocated
        for (ULONG i = 0; i < moduleCount; i++)
        {
            if (modules[i].FileName)
                PhDereferenceObject(modules[i].FileName);
            if (modules[i].BaseName)
                PhDereferenceObject(modules[i].BaseName);
        }
        PhFree(modules);
        NtClose(processHandle);
        // Return valid empty JSON array on exception
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status))
    {
        // Free any modules we allocated
        for (ULONG i = 0; i < moduleCount; i++)
        {
            if (modules[i].FileName)
                PhDereferenceObject(modules[i].FileName);
            if (modules[i].BaseName)
                PhDereferenceObject(modules[i].BaseName);
        }
        PhFree(modules);
        MCP_DEBUG_PRINTF("McpToolListModules: enumeration failed, status=0x%08X", (ULONG)status);
        return PhReferenceEmptyString();
    }

    // Step 5: Create JSON array
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        for (ULONG i = 0; i < moduleCount; i++)
        {
            if (modules[i].FileName)
                PhDereferenceObject(modules[i].FileName);
            if (modules[i].BaseName)
                PhDereferenceObject(modules[i].BaseName);
        }
        PhFree(modules);
        return PhReferenceEmptyString();
    }

    // Step 6: Serialize modules to JSON
    for (ULONG i = 0; i < moduleCount; i++)
    {
        jsonObject = PhCreateJsonObject();
        if (!jsonObject)
            break;

        // Format base address as hex string
        if (modules[i].BaseAddress)
        {
            baseAddressString = McpFormatPointer(modules[i].BaseAddress);
            if (baseAddressString)
            {
                McpAddUtf16JsonField(jsonObject, "baseAddress", baseAddressString);
                PhDereferenceObject(baseAddressString);
            }
            else
            {
                PhAddJsonObject(jsonObject, "baseAddress", "");
            }
        }
        else
        {
            PhAddJsonObject(jsonObject, "baseAddress", "");
        }

        PhAddJsonObjectUInt64(jsonObject, "size", modules[i].Size);
        McpAddUtf16JsonField(jsonObject, "fileName", modules[i].FileName);
        McpAddUtf16JsonField(jsonObject, "baseName", modules[i].BaseName);
        PhAddJsonObjectUInt64(jsonObject, "loadCount", modules[i].LoadCount);

        // Format entry point as hex string
        if (modules[i].EntryPoint)
        {
            entryPointString = McpFormatPointer(modules[i].EntryPoint);
            if (entryPointString)
            {
                McpAddUtf16JsonField(jsonObject, "entryPoint", entryPointString);
                PhDereferenceObject(entryPointString);
            }
            else
            {
                PhAddJsonObject(jsonObject, "entryPoint", "");
            }
        }
        else
        {
            PhAddJsonObject(jsonObject, "entryPoint", "");
        }

        PhAddJsonArrayObject(jsonArray, jsonObject);
    }

    // Free module strings
    for (ULONG i = 0; i < moduleCount; i++)
    {
        if (modules[i].FileName)
            PhDereferenceObject(modules[i].FileName);
        if (modules[i].BaseName)
            PhDereferenceObject(modules[i].BaseName);
    }
    PhFree(modules);

    // Step 7: Serialize JSON array to string
    SIZE_T jsonLength;
    PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (jsonString && jsonLength > 0)
    {
        result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
    }

    if (jsonArray)
        PhFreeJsonObject(jsonArray);

    MCP_DEBUG_PRINTF("McpToolListModules: EXIT");
    return result ? result : PhReferenceEmptyString();
}

// Tool handler: list_memory_regions
// Returns JSON array of memory regions for a specific process
static PPH_STRING McpToolListMemoryRegions(
    _In_opt_ PVOID Arguments
    )
{
    HANDLE targetProcessId = NULL;
    PVOID jsonArray = NULL;
    PVOID jsonObject = NULL;
    PPH_STRING result = NULL;
    PPH_STRING baseAddressString = NULL;
    NTSTATUS status;
    PH_MEMORY_ITEM_LIST memoryItemList;
    PLIST_ENTRY listEntry;
    ULONG regionCount = 0;

    MCP_DEBUG_PRINTF("McpToolListMemoryRegions: ENTER");

    memset(&memoryItemList, 0, sizeof(memoryItemList));

    // Step 1: Parse required processId parameter
    if (!Arguments)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: missing arguments");
        return PhReferenceEmptyString();
    }

    PVOID processIdObj = NULL;
    enum json_type argsType = json_object_get_type(Arguments);

    if (argsType == json_type_object)
    {
        processIdObj = PhGetJsonObject(Arguments, "processId");
    }
    else if (argsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(Arguments);
        if (paramCount >= 1)
            processIdObj = json_object_array_get_idx(Arguments, 0);
    }

    if (!processIdObj)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: missing processId parameter");
        return PhReferenceEmptyString();
    }

    targetProcessId = UlongToHandle((ULONG)json_object_get_int64(processIdObj));
    if (!targetProcessId)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: invalid processId");
        return PhReferenceEmptyString();
    }

    // Step 2: Query memory item list with flags for region type and working set counters
    // Note: This can take a long time for processes with many memory regions
    // Add exception handling as it may access invalid memory
    __try
    {
        status = PhQueryMemoryItemList(
            targetProcessId,
            PH_QUERY_MEMORY_REGION_TYPE | PH_QUERY_MEMORY_WS_COUNTERS,
            &memoryItemList
            );
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXCEPTION 0x%08X in PhQueryMemoryItemList()", exceptionCode);
        
        if (exceptionCode == STATUS_ACCESS_VIOLATION)
        {
            MCP_DEBUG_PRINTF("McpToolListMemoryRegions: Access violation - process may be Protected Process Light (PPL) or otherwise inaccessible");
            MCP_DEBUG_PRINTF("McpToolListMemoryRegions: Note: Even with SeDebugPrivilege, some protected processes cannot be queried");
        }
        
        // Return valid empty JSON array on exception
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: failed to query memory, status=0x%08X", (ULONG)status);
        // Return valid empty JSON array on error
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    MCP_DEBUG_PRINTF("McpToolListMemoryRegions: PhQueryMemoryItemList succeeded, counting regions");

    // Step 3: Count memory regions (with safety limit to prevent huge responses and infinite loops)
    // Limit to 10000 regions to prevent response from being too large
    const ULONG MAX_REGIONS = 10000;
    PLIST_ENTRY visitedEntries[1000] = { 0 }; // Track visited entries to detect cycles
    ULONG visitedCount = 0;
    BOOLEAN cycleDetected = FALSE;
    
    __try
    {
        listEntry = memoryItemList.ListHead.Flink;
        while (listEntry != &memoryItemList.ListHead && regionCount < MAX_REGIONS)
        {
            // Check for cycle (corrupted list)
            for (ULONG i = 0; i < visitedCount && i < 1000; i++)
            {
                if (visitedEntries[i] == listEntry)
                {
                    cycleDetected = TRUE;
                    MCP_DEBUG_PRINTF("McpToolListMemoryRegions: cycle detected in list, breaking");
                    break;
                }
            }
            
            if (cycleDetected)
                break;
            
            // Store visited entry (simple circular buffer)
            if (visitedCount < 1000)
            {
                visitedEntries[visitedCount] = listEntry;
                visitedCount++;
            }
            else
            {
                // Wrap around
                visitedEntries[visitedCount % 1000] = listEntry;
                visitedCount++;
            }
            
            regionCount++;
            listEntry = listEntry->Flink;
            
            // Safety check: if Flink is NULL or invalid, break
            if (!listEntry)
            {
                MCP_DEBUG_PRINTF("McpToolListMemoryRegions: NULL list entry detected, breaking");
                break;
            }
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXCEPTION 0x%08X while counting regions", GetExceptionCode());
        PhDeleteMemoryItemList(&memoryItemList);
        // Return valid empty JSON array
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    if (regionCount == 0)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: found 0 memory regions (process may have exited or insufficient permissions)");
        PhDeleteMemoryItemList(&memoryItemList);
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXIT (empty)");
        return result ? result : PhReferenceEmptyString();
    }

    MCP_DEBUG_PRINTF("McpToolListMemoryRegions: found %lu memory regions", regionCount);

    // Step 4: Create JSON array
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        PhDeleteMemoryItemList(&memoryItemList);
        return PhReferenceEmptyString();
    }

    // Step 5: Serialize memory regions to JSON (with limit and cycle protection)
    ULONG processedCount = 0;
    PLIST_ENTRY visitedEntries2[1000] = { 0 };
    ULONG visitedCount2 = 0;
    BOOLEAN cycleDetected2 = FALSE;
    
    __try
    {
        listEntry = memoryItemList.ListHead.Flink;
        while (listEntry != &memoryItemList.ListHead && processedCount < MAX_REGIONS && processedCount < regionCount)
        {
            // Check for cycle
            for (ULONG i = 0; i < visitedCount2 && i < 1000; i++)
            {
                if (visitedEntries2[i] == listEntry)
                {
                    cycleDetected2 = TRUE;
                    MCP_DEBUG_PRINTF("McpToolListMemoryRegions: cycle detected while serializing, breaking");
                    break;
                }
            }
            
            if (cycleDetected2)
                break;
            
            // Store visited entry
            if (visitedCount2 < 1000)
            {
                visitedEntries2[visitedCount2] = listEntry;
                visitedCount2++;
            }
            else
            {
                visitedEntries2[visitedCount2 % 1000] = listEntry;
                visitedCount2++;
            }
            
            PPH_MEMORY_ITEM memoryItem = NULL;

            __try
            {
                memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
            }
            __except(EXCEPTION_EXECUTE_HANDLER)
            {
                MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXCEPTION 0x%08X accessing memory item", GetExceptionCode());
                PLIST_ENTRY nextEntry = listEntry->Flink;
                if (!nextEntry || nextEntry == listEntry)
                    break;
                listEntry = nextEntry;
                continue;
            }

            if (!memoryItem)
            {
                PLIST_ENTRY nextEntry = listEntry->Flink;
                if (!nextEntry || nextEntry == listEntry)
                    break;
                listEntry = nextEntry;
                continue;
            }

        jsonObject = PhCreateJsonObject();
        if (!jsonObject)
            break;

        // Format base address as hex string
        __try
        {
            if (memoryItem->BaseAddress)
            {
                baseAddressString = McpFormatPointer(memoryItem->BaseAddress);
                if (baseAddressString)
                {
                    McpAddUtf16JsonField(jsonObject, "baseAddress", baseAddressString);
                    PhDereferenceObject(baseAddressString);
                    baseAddressString = NULL;
                }
                else
                {
                    PhAddJsonObject(jsonObject, "baseAddress", "");
                }
            }
            else
            {
                PhAddJsonObject(jsonObject, "baseAddress", "");
            }

            PhAddJsonObjectUInt64(jsonObject, "size", memoryItem->RegionSize);
            PhAddJsonObjectUInt64(jsonObject, "type", memoryItem->Type);
            PhAddJsonObjectUInt64(jsonObject, "protection", memoryItem->Protect);
            PhAddJsonObjectUInt64(jsonObject, "state", memoryItem->State);
            PhAddJsonObjectUInt64(jsonObject, "workingSetSize", memoryItem->TotalWorkingSetPages * PAGE_SIZE);
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXCEPTION 0x%08X serializing region", GetExceptionCode());
            PhFreeJsonObject(jsonObject);
            jsonObject = NULL;
            listEntry = listEntry->Flink;
            continue;
        }

            PhAddJsonArrayObject(jsonArray, jsonObject);
            processedCount++;
            
            PLIST_ENTRY nextEntry = listEntry->Flink;
            if (!nextEntry || nextEntry == listEntry)
            {
                MCP_DEBUG_PRINTF("McpToolListMemoryRegions: invalid next entry, breaking");
                break;
            }
            listEntry = nextEntry;
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXCEPTION 0x%08X while serializing regions", GetExceptionCode());
        // Continue to cleanup and return what we have
    }

    if (processedCount >= MAX_REGIONS)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: truncated to %lu regions (limit reached)", MAX_REGIONS);
    }

    // Step 6: Cleanup memory list (with exception handling)
    __try
    {
        PhDeleteMemoryItemList(&memoryItemList);
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXCEPTION 0x%08X in PhDeleteMemoryItemList()", GetExceptionCode());
        // Continue - we still want to return the JSON we've built
    }

    // Step 6: Serialize JSON array to string
    SIZE_T jsonLength;
    PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (jsonString && jsonLength > 0)
    {
        result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
    }

    if (jsonArray)
        PhFreeJsonObject(jsonArray);

    MCP_DEBUG_PRINTF("McpToolListMemoryRegions: EXIT");
    return result ? result : PhReferenceEmptyString();
}

// Tool handler: list_handles
// Returns JSON array of open handles for a specific process (may require SeDebugPrivilege)
static PPH_STRING McpToolListHandles(
    _In_opt_ PVOID Arguments
    )
{
    HANDLE processHandle = NULL;
    HANDLE targetProcessId = NULL;
    PVOID jsonArray = NULL;
    PVOID jsonObject = NULL;
    PPH_STRING result = NULL;
    NTSTATUS status;
    PSYSTEM_HANDLE_INFORMATION_EX handles = NULL;
    ULONG handleCount = 0;
    ULONG filteredCount = 0;
    typedef struct _HANDLE_INFO {
        HANDLE HandleValue;
        ULONG HandleType;
        PPH_STRING ObjectName;
        ULONG AccessMask;
        HANDLE ProcessId;
    } HANDLE_INFO, *PHANDLE_INFO;
    PHANDLE_INFO handleInfos = NULL;

    MCP_DEBUG_PRINTF("McpToolListHandles: ENTER");

    // Step 1: Parse required processId parameter
    if (!Arguments)
    {
        MCP_DEBUG_PRINTF("McpToolListHandles: missing arguments");
        return PhReferenceEmptyString();
    }

    PVOID processIdObj = NULL;
    enum json_type argsType = json_object_get_type(Arguments);

    if (argsType == json_type_object)
    {
        processIdObj = PhGetJsonObject(Arguments, "processId");
    }
    else if (argsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(Arguments);
        if (paramCount >= 1)
            processIdObj = json_object_array_get_idx(Arguments, 0);
    }

    if (!processIdObj)
    {
        MCP_DEBUG_PRINTF("McpToolListHandles: missing processId parameter");
        return PhReferenceEmptyString();
    }

    targetProcessId = UlongToHandle((ULONG)json_object_get_int64(processIdObj));
    if (!targetProcessId)
    {
        MCP_DEBUG_PRINTF("McpToolListHandles: invalid processId");
        return PhReferenceEmptyString();
    }

    // Step 2: Open process with required access rights (with exception handling)
    // Note: PROCESS_DUP_HANDLE is needed for PhGetHandleInformation to duplicate handles and get metadata
    __try
    {
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_INFORMATION | PROCESS_DUP_HANDLE,
            targetProcessId
            );

        if (!NT_SUCCESS(status))
        {
            status = PhOpenProcess(
                &processHandle,
                PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_DUP_HANDLE,
                targetProcessId
                );
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        MCP_DEBUG_PRINTF("McpToolListHandles: EXCEPTION 0x%08X in PhOpenProcess()", exceptionCode);
        // Return valid empty JSON array on exception
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("McpToolListHandles: failed to open process, status=0x%08X", (ULONG)status);
        // Return valid empty JSON array on error
        jsonArray = PhCreateJsonArray();
        if (jsonArray)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString && jsonLength > 0)
            {
                result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
            }
            PhFreeJsonObject(jsonArray);
        }
        return result ? result : PhReferenceEmptyString();
    }

    // Step 3: Try primary method - PhEnumHandlesGeneric with snapshot (process-specific) (with exception handling)
    __try
    {
        status = PhEnumHandlesGeneric(
            targetProcessId,
            processHandle,
            TRUE, // EnableHandleSnapshot
            &handles
            );
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        MCP_DEBUG_PRINTF("McpToolListHandles: EXCEPTION 0x%08X in PhEnumHandlesGeneric()", exceptionCode);
        status = STATUS_UNSUCCESSFUL; // Force fallback
    }

    // Step 4: Fallback to PhEnumProcessHandles if available (Windows 8+) (with exception handling)
    if (!NT_SUCCESS(status))
    {
        PPROCESS_HANDLE_SNAPSHOT_INFORMATION processHandles = NULL;

        __try
        {
            status = PhEnumProcessHandles(processHandle, &processHandles);
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            ULONG exceptionCode = GetExceptionCode();
            MCP_DEBUG_PRINTF("McpToolListHandles: EXCEPTION 0x%08X in PhEnumProcessHandles()", exceptionCode);
            status = STATUS_UNSUCCESSFUL;
        }

        if (NT_SUCCESS(status) && processHandles)
        {
            // Convert PROCESS_HANDLE_SNAPSHOT_INFORMATION to our format
            handleCount = processHandles->NumberOfHandles;
            if (handleCount > 0)
            {
                handleInfos = PhAllocate(handleCount * sizeof(HANDLE_INFO));
                if (handleInfos)
                {
                    for (ULONG i = 0; i < handleCount; i++)
                    {
                        PHANDLE_INFO handleInfo = &handleInfos[filteredCount];
                        PROCESS_HANDLE_TABLE_ENTRY_INFO* entry = &processHandles->Handles[i];

                        memset(handleInfo, 0, sizeof(HANDLE_INFO));
                        handleInfo->HandleValue = (HANDLE)(ULONG_PTR)entry->HandleValue;
                        handleInfo->HandleType = entry->ObjectTypeIndex;
                        handleInfo->AccessMask = entry->GrantedAccess;
                        handleInfo->ProcessId = targetProcessId;
                        filteredCount++;
                    }
                }
            }
            PhFree(processHandles);
        }
    }
    else if (handles)
    {
        // Step 5: Filter handles for the target process and convert to our format
        handleCount = handles->NumberOfHandles;
        if (handleCount > 0)
        {
            handleInfos = PhAllocate(handleCount * sizeof(HANDLE_INFO));
            if (handleInfos)
            {
                for (ULONG i = 0; i < handleCount; i++)
                {
                    PSYSTEM_HANDLE_TABLE_ENTRY_INFO_EX entry = &handles->Handles[i];

                    // Filter by process ID
                    if (entry->UniqueProcessId == targetProcessId)
                    {
                        PHANDLE_INFO handleInfo = &handleInfos[filteredCount];
                        PPH_STRING objectName = NULL;

                        memset(handleInfo, 0, sizeof(HANDLE_INFO));
                        handleInfo->HandleValue = entry->HandleValue;
                        handleInfo->HandleType = entry->ObjectTypeIndex;
                        handleInfo->AccessMask = entry->GrantedAccess;
                        handleInfo->ProcessId = entry->UniqueProcessId;

                        // Try to get object name (may fail for some handle types) (with exception handling)
                        {
                            PPH_STRING typeName = NULL;
                            __try
                            {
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
                            __except(EXCEPTION_EXECUTE_HANDLER)
                            {
                                ULONG exceptionCode = GetExceptionCode();
                                MCP_DEBUG_PRINTF("McpToolListHandles: EXCEPTION 0x%08X in PhGetHandleInformation(), skipping object name", exceptionCode);
                                // Continue without object name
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
    {
        if (handleInfos)
        {
            for (ULONG i = 0; i < filteredCount; i++)
            {
                if (handleInfos[i].ObjectName)
                    PhDereferenceObject(handleInfos[i].ObjectName);
            }
            PhFree(handleInfos);
        }
        MCP_DEBUG_PRINTF("McpToolListHandles: enumeration failed, status=0x%08X", (ULONG)status);
        return PhReferenceEmptyString();
    }

    if (status == STATUS_ACCESS_DENIED)
    {
        if (handleInfos)
        {
            for (ULONG i = 0; i < filteredCount; i++)
            {
                if (handleInfos[i].ObjectName)
                    PhDereferenceObject(handleInfos[i].ObjectName);
            }
            PhFree(handleInfos);
        }
        MCP_DEBUG_PRINTF("McpToolListHandles: access denied - may require SeDebugPrivilege");
        return PhReferenceEmptyString();
    }

    // Step 6: Create JSON array
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        if (handleInfos)
        {
            for (ULONG i = 0; i < filteredCount; i++)
            {
                if (handleInfos[i].ObjectName)
                    PhDereferenceObject(handleInfos[i].ObjectName);
            }
            PhFree(handleInfos);
        }
        return PhReferenceEmptyString();
    }

    // Step 7: Serialize handles to JSON
    for (ULONG i = 0; i < filteredCount; i++)
    {
        jsonObject = PhCreateJsonObject();
        if (!jsonObject)
            break;

        PhAddJsonObjectUInt64(jsonObject, "handleValue", HandleToUlong(handleInfos[i].HandleValue));
        PhAddJsonObjectUInt64(jsonObject, "handleType", handleInfos[i].HandleType);
        PhAddJsonObjectUInt64(jsonObject, "accessMask", handleInfos[i].AccessMask);
        PhAddJsonObjectUInt64(jsonObject, "processId", HandleToUlong(handleInfos[i].ProcessId));
        McpAddUtf16JsonField(jsonObject, "objectName", handleInfos[i].ObjectName);

        PhAddJsonArrayObject(jsonArray, jsonObject);
    }

    // Free handle strings
    if (handleInfos)
    {
        for (ULONG i = 0; i < filteredCount; i++)
        {
            if (handleInfos[i].ObjectName)
                PhDereferenceObject(handleInfos[i].ObjectName);
        }
        PhFree(handleInfos);
    }

    // Step 8: Serialize JSON array to string
    SIZE_T jsonLength;
    PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (jsonString && jsonLength > 0)
    {
        result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
    }

    if (jsonArray)
        PhFreeJsonObject(jsonArray);

    MCP_DEBUG_PRINTF("McpToolListHandles: EXIT");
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

    // Register list_threads tool
    registration.Name = "list_threads";
    registration.Description = "List all threads for a specific process";
    registration.Handler = McpToolListThreads;
    McpServerRegisterTool(&registration);

    // Register list_modules tool
    registration.Name = "list_modules";
    registration.Description = "List all loaded modules/DLLs for a specific process";
    registration.Handler = McpToolListModules;
    McpServerRegisterTool(&registration);

    // Register list_memory_regions tool
    registration.Name = "list_memory_regions";
    registration.Description = "List all memory regions for a specific process";
    registration.Handler = McpToolListMemoryRegions;
    McpServerRegisterTool(&registration);

    // Register list_handles tool
    registration.Name = "list_handles";
    registration.Description = "List all open handles for a specific process (may require SeDebugPrivilege)";
    registration.Handler = McpToolListHandles;
    McpServerRegisterTool(&registration);
}
