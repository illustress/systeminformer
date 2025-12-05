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

typedef struct _MCP_VALUE_COUNT_ENTRY
{
    ULONG Value;
    ULONGLONG Count;
} MCP_VALUE_COUNT_ENTRY, *PMCP_VALUE_COUNT_ENTRY;

static BOOLEAN McpIncrementValueCountList(
    _Inout_opt_ PPH_LIST List,
    _In_ ULONG Value
    )
{
    ULONG i;
    PMCP_VALUE_COUNT_ENTRY entry;

    if (!List)
        return FALSE;

    for (i = 0; i < List->Count; i++)
    {
        entry = List->Items[i];
        if (entry && entry->Value == Value)
        {
            entry->Count++;
            return TRUE;
        }
    }

    entry = PhAllocate(sizeof(MCP_VALUE_COUNT_ENTRY));
    if (!entry)
        return FALSE;

    entry->Value = Value;
    entry->Count = 1;
    PhAddItemList(List, entry);
    return TRUE;
}

static VOID McpFreeValueCountList(
    _Inout_opt_ PPH_LIST List
    )
{
    ULONG i;

    if (!List)
        return;

    for (i = 0; i < List->Count; i++)
    {
        if (List->Items[i])
            PhFree(List->Items[i]);
    }

    PhDereferenceObject(List);
}

static PVOID McpValueCountListToJson(
    _In_opt_ PPH_LIST List
    )
{
    PVOID jsonObject;
    ULONG i;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    if (!List)
        return jsonObject;

    for (i = 0; i < List->Count; i++)
    {
        PMCP_VALUE_COUNT_ENTRY entry = List->Items[i];
        CHAR key[16];

        if (!entry)
            continue;

        _snprintf_s(key, sizeof(key), _TRUNCATE, "0x%08X", entry->Value);
        PhAddJsonObjectUInt64(jsonObject, key, entry->Count);
    }

    return jsonObject;
}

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
                                    extern PVOID PhCreateJsonStringObject(_In_ PCSTR Value);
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

// Helper to format pointer address as hex string
static PPH_STRING McpFormatPointer(
    _In_ PVOID Pointer
    )
{
    WCHAR buffer[PH_PTR_STR_LEN_1];
    PhPrintPointer(buffer, Pointer);
    return PhCreateString(buffer);
}

PVOID McpSerializeThreadList(
    _In_ PMCP_THREAD_LIST ThreadList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ThreadList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ThreadList->Count; i++)
    {
        PVOID threadJson;
        PMCP_THREAD_INFO threadInfo = &ThreadList->Threads[i];
        PPH_STRING startAddressString = NULL;

        threadJson = PhCreateJsonObject();
        if (!threadJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(threadJson, "threadId", HandleToUlong(threadInfo->ThreadId));
        PhAddJsonObjectUInt64(threadJson, "processId", HandleToUlong(threadInfo->ProcessId));
        PhAddJsonObjectInt64(threadJson, "basePriority", threadInfo->BasePriority);
        PhAddJsonObjectInt64(threadJson, "priority", threadInfo->Priority);
        PhAddJsonObjectInt64(threadJson, "kernelTime", threadInfo->KernelTime.QuadPart);
        PhAddJsonObjectInt64(threadJson, "userTime", threadInfo->UserTime.QuadPart);

        PhAddJsonArrayObject(jsonArray, threadJson);
    }

    return jsonArray;
}

PVOID McpSerializeModuleList(
    _In_ PMCP_MODULE_LIST ModuleList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ModuleList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ModuleList->Count; i++)
    {
        PVOID moduleJson;
        PMCP_MODULE_INFO moduleInfo = &ModuleList->Modules[i];
        PPH_STRING baseAddressString = NULL;
        PPH_STRING entryPointString = NULL;

        moduleJson = PhCreateJsonObject();
        if (!moduleJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Format base address as hex string
        if (moduleInfo->BaseAddress)
        {
            baseAddressString = McpFormatPointer(moduleInfo->BaseAddress);
            if (baseAddressString)
            {
                if (!McpAddUtf16JsonField(moduleJson, "baseAddress", baseAddressString))
                {
                    PhDereferenceObject(baseAddressString);
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }
                PhDereferenceObject(baseAddressString);
            }
            else
            {
                PhAddJsonObject(moduleJson, "baseAddress", "");
            }
        }
        else
        {
            PhAddJsonObject(moduleJson, "baseAddress", "");
        }

        PhAddJsonObjectUInt64(moduleJson, "size", moduleInfo->Size);

        if (!McpAddUtf16JsonField(moduleJson, "fileName", moduleInfo->FileName))
        {
            PhFreeJsonObject(moduleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(moduleJson, "baseName", moduleInfo->BaseName))
        {
            PhFreeJsonObject(moduleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(moduleJson, "loadCount", moduleInfo->LoadCount);

        // Format entry point as hex string
        if (moduleInfo->EntryPoint)
        {
            entryPointString = McpFormatPointer(moduleInfo->EntryPoint);
            if (entryPointString)
            {
                if (!McpAddUtf16JsonField(moduleJson, "entryPoint", entryPointString))
                {
                    PhDereferenceObject(entryPointString);
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }
                PhDereferenceObject(entryPointString);
            }
            else
            {
                PhAddJsonObject(moduleJson, "entryPoint", "");
            }
        }
        else
        {
            PhAddJsonObject(moduleJson, "entryPoint", "");
        }

        PhAddJsonArrayObject(jsonArray, moduleJson);
    }

    return jsonArray;
}

PVOID McpSerializeMemoryList(
    _In_ PMCP_MEMORY_LIST MemoryList,
    _In_ BOOLEAN CondensedFormat
    )
{
    PVOID jsonArray;
    PVOID resultObject;
    ULONG i;

    if (!MemoryList)
        return NULL;

    // Step 1: Create result object with pagination metadata
    resultObject = PhCreateJsonObject();
    if (!resultObject)
        return NULL;

    // Add pagination metadata
    PhAddJsonObjectUInt64(resultObject, "totalCount", MemoryList->TotalCount);
    PhAddJsonObjectUInt64(resultObject, "count", MemoryList->Count);
    PhAddJsonObjectUInt64(resultObject, "page", MemoryList->Page);
    PhAddJsonObjectUInt64(resultObject, "pageSize", MemoryList->PageSize);

    // Step 2: Create JSON array for regions
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        PhFreeJsonObject(resultObject);
        return NULL;
    }

    for (i = 0; i < MemoryList->Count; i++)
    {
        PVOID memoryJson;
        PMCP_MEMORY_REGION_INFO regionInfo = &MemoryList->Regions[i];
        PPH_STRING baseAddressString = NULL;

        memoryJson = PhCreateJsonObject();
        if (!memoryJson)
        {
            PhFreeJsonObject(jsonArray);
            PhFreeJsonObject(resultObject);
            return NULL;
        }

        // Format base address as hex string
        if (regionInfo->BaseAddress)
        {
            baseAddressString = McpFormatPointer(regionInfo->BaseAddress);
            if (baseAddressString)
            {
                if (!McpAddUtf16JsonField(memoryJson, "baseAddress", baseAddressString))
                {
                    PhDereferenceObject(baseAddressString);
                    PhFreeJsonObject(memoryJson);
                    PhFreeJsonObject(jsonArray);
                    PhFreeJsonObject(resultObject);
                    return NULL;
                }
                PhDereferenceObject(baseAddressString);
            }
            else
            {
                PhAddJsonObject(memoryJson, "baseAddress", "");
            }
        }
        else
        {
            PhAddJsonObject(memoryJson, "baseAddress", "");
        }

        PhAddJsonObjectUInt64(memoryJson, "size", regionInfo->Size);
        PhAddJsonObjectUInt64(memoryJson, "protection", regionInfo->Protection);
        PhAddJsonObjectUInt64(memoryJson, "state", regionInfo->State);

        // Add additional fields only if not condensed format
        if (!CondensedFormat)
        {
            PhAddJsonObjectUInt64(memoryJson, "type", regionInfo->Type);
            PhAddJsonObjectUInt64(memoryJson, "workingSetSize", regionInfo->WorkingSetSize);
        }

        PhAddJsonArrayObject(jsonArray, memoryJson);
    }

    PhAddJsonObjectValue(resultObject, "regions", jsonArray);
    return resultObject;
}

PVOID McpSerializeMemorySummary(
    _In_ PMCP_MEMORY_LIST MemoryList
    )
{
    PVOID summaryObject;
    ULONG i;
    ULONGLONG totalSize = 0;
    ULONGLONG totalWorkingSet = 0;
    PPH_LIST protectionCounts = NULL;
    PPH_LIST stateCounts = NULL;
    PPH_LIST typeCounts = NULL;
    PVOID protectionDist = NULL;
    PVOID stateDist = NULL;
    PVOID typeDist = NULL;

    if (!MemoryList)
        return NULL;

    summaryObject = PhCreateJsonObject();
    if (!summaryObject)
        return NULL;

    protectionCounts = PhCreateList(4);
    stateCounts = PhCreateList(4);
    typeCounts = PhCreateList(4);

    // Step 1: Calculate summary statistics
    for (i = 0; i < MemoryList->Count; i++)
    {
        PMCP_MEMORY_REGION_INFO regionInfo = &MemoryList->Regions[i];
        
        totalSize += regionInfo->Size;
        totalWorkingSet += regionInfo->WorkingSetSize;

        McpIncrementValueCountList(protectionCounts, regionInfo->Protection);
        McpIncrementValueCountList(stateCounts, regionInfo->State);
        McpIncrementValueCountList(typeCounts, regionInfo->Type);
    }

    // Step 2: Build summary JSON
    // Note: TotalCount represents all filtered regions, Count represents regions in this page/sample
    PhAddJsonObjectUInt64(summaryObject, "totalRegions", MemoryList->TotalCount);
    PhAddJsonObjectUInt64(summaryObject, "sampledRegions", MemoryList->Count);
    PhAddJsonObjectUInt64(summaryObject, "totalSize", totalSize);
    PhAddJsonObjectUInt64(summaryObject, "totalWorkingSetSize", totalWorkingSet);

    protectionDist = McpValueCountListToJson(protectionCounts);
    stateDist = McpValueCountListToJson(stateCounts);
    typeDist = McpValueCountListToJson(typeCounts);

    if (!protectionDist || !stateDist || !typeDist)
        goto Cleanup;

    PhAddJsonObjectValue(summaryObject, "protectionDistribution", protectionDist);
    PhAddJsonObjectValue(summaryObject, "stateDistribution", stateDist);
    PhAddJsonObjectValue(summaryObject, "typeDistribution", typeDist);

Cleanup:
    McpFreeValueCountList(protectionCounts);
    McpFreeValueCountList(stateCounts);
    McpFreeValueCountList(typeCounts);

    if (!protectionDist || !stateDist || !typeDist)
    {
        if (protectionDist)
            PhFreeJsonObject(protectionDist);
        if (stateDist)
            PhFreeJsonObject(stateDist);
        if (typeDist)
            PhFreeJsonObject(typeDist);
        PhFreeJsonObject(summaryObject);
        summaryObject = NULL;
    }

    return summaryObject;
}

PVOID McpSerializeHandleList(
    _In_ PMCP_HANDLE_LIST HandleList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!HandleList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < HandleList->Count; i++)
    {
        PVOID handleJson;
        PMCP_HANDLE_INFO handleInfo = &HandleList->Handles[i];

        handleJson = PhCreateJsonObject();
        if (!handleJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(handleJson, "handleValue", HandleToUlong(handleInfo->HandleValue));
        PhAddJsonObjectUInt64(handleJson, "handleType", handleInfo->HandleType);
        PhAddJsonObjectUInt64(handleJson, "accessMask", handleInfo->AccessMask);
        PhAddJsonObjectUInt64(handleJson, "processId", HandleToUlong(handleInfo->ProcessId));

        if (!McpAddUtf16JsonField(handleJson, "objectName", handleInfo->ObjectName))
        {
            PhFreeJsonObject(handleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonArrayObject(jsonArray, handleJson);
    }

    return jsonArray;
}

PVOID McpSerializeFileHandleList(
    _In_ PMCP_FILE_HANDLE_LIST FileHandleList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!FileHandleList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < FileHandleList->Count; i++)
    {
        PVOID fileHandleJson;
        PMCP_FILE_HANDLE_INFO fileHandleInfo = &FileHandleList->FileHandles[i];

        fileHandleJson = PhCreateJsonObject();
        if (!fileHandleJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(fileHandleJson, "handleValue", HandleToUlong(fileHandleInfo->HandleValue));
        PhAddJsonObjectUInt64(fileHandleJson, "processId", HandleToUlong(fileHandleInfo->ProcessId));
        PhAddJsonObjectUInt64(fileHandleJson, "accessMask", fileHandleInfo->AccessMask);
        PhAddJsonObjectUInt64(fileHandleJson, "shareMode", fileHandleInfo->ShareMode);

        if (!McpAddUtf16JsonField(fileHandleJson, "filePath", fileHandleInfo->FilePath))
        {
            PhFreeJsonObject(fileHandleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(fileHandleJson, "lockInfo", fileHandleInfo->LockInfo))
        {
            PhFreeJsonObject(fileHandleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonArrayObject(jsonArray, fileHandleJson);
    }

    return jsonArray;
}

PVOID McpSerializeNetworkConnectionList(
    _In_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ConnectionList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ConnectionList->Count; i++)
    {
        PVOID connectionJson;
        PMCP_NETWORK_CONNECTION_INFO connInfo = &ConnectionList->Connections[i];
        PPH_STRING createTimeString = NULL;

        connectionJson = PhCreateJsonObject();
        if (!connectionJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(connectionJson, "protocolType", connInfo->ProtocolType);
        PhAddJsonObjectUInt64(connectionJson, "localPort", connInfo->LocalPort);
        PhAddJsonObjectUInt64(connectionJson, "remotePort", connInfo->RemotePort);
        PhAddJsonObjectUInt64(connectionJson, "state", connInfo->State);
        PhAddJsonObjectUInt64(connectionJson, "processId", HandleToUlong(connInfo->ProcessId));

        if (!McpAddUtf16JsonField(connectionJson, "localAddress", connInfo->LocalAddress))
        {
            PhFreeJsonObject(connectionJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(connectionJson, "remoteAddress", connInfo->RemoteAddress))
        {
            PhFreeJsonObject(connectionJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Format create time as ISO-8601
        if (connInfo->CreateTime.QuadPart != 0)
        {
            createTimeString = McpFormatIso8601Time(&connInfo->CreateTime);
            if (createTimeString)
            {
                if (!McpAddUtf16JsonField(connectionJson, "createTime", createTimeString))
                {
                    PhDereferenceObject(createTimeString);
                    PhFreeJsonObject(connectionJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }
                PhDereferenceObject(createTimeString);
            }
            else
            {
                PhAddJsonObject(connectionJson, "createTime", "");
            }
        }
        else
        {
            PhAddJsonObject(connectionJson, "createTime", "");
        }

        PhAddJsonArrayObject(jsonArray, connectionJson);
    }

    return jsonArray;
}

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

PVOID McpSerializeMemoryQueryResult(
    _In_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    )
{
    PVOID memoryJson;
    PPH_STRING baseAddressString = NULL;

    if (!MemoryResult)
        return NULL;

    memoryJson = PhCreateJsonObject();
    if (!memoryJson)
        return NULL;

    // Format base address as hex string
    if (MemoryResult->BaseAddress)
    {
        baseAddressString = McpFormatPointer(MemoryResult->BaseAddress);
        if (baseAddressString)
        {
            if (!McpAddUtf16JsonField(memoryJson, "baseAddress", baseAddressString))
            {
                PhDereferenceObject(baseAddressString);
                PhFreeJsonObject(memoryJson);
                return NULL;
            }
            PhDereferenceObject(baseAddressString);
        }
        else
        {
            PhAddJsonObject(memoryJson, "baseAddress", "");
        }
    }
    else
    {
        PhAddJsonObject(memoryJson, "baseAddress", "");
    }

    PhAddJsonObjectUInt64(memoryJson, "size", MemoryResult->Size);
    PhAddJsonObjectUInt64(memoryJson, "isReadable", MemoryResult->IsReadable ? 1 : 0);

    if (!McpAddUtf16JsonField(memoryJson, "hexDump", MemoryResult->HexDump))
    {
        PhFreeJsonObject(memoryJson);
        return NULL;
    }

    if (!McpAddUtf16JsonField(memoryJson, "asciiDump", MemoryResult->AsciiDump))
    {
        PhFreeJsonObject(memoryJson);
        return NULL;
    }

    return memoryJson;
}

PVOID McpSerializeServiceList(
    _In_ PMCP_SERVICE_LIST ServiceList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ServiceList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ServiceList->Count; i++)
    {
        PVOID serviceJson;
        PMCP_SERVICE_INFO serviceInfo = &ServiceList->Services[i];

        serviceJson = PhCreateJsonObject();
        if (!serviceJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(serviceJson, "processId", HandleToUlong(serviceInfo->ProcessId));
        PhAddJsonObjectUInt64(serviceJson, "state", serviceInfo->State);
        PhAddJsonObjectUInt64(serviceJson, "serviceType", serviceInfo->ServiceType);

        if (!McpAddUtf16JsonField(serviceJson, "serviceName", serviceInfo->ServiceName))
        {
            PhFreeJsonObject(serviceJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(serviceJson, "displayName", serviceInfo->DisplayName))
        {
            PhFreeJsonObject(serviceJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Add optional config fields (only if not NULL to maintain backward compatibility).
        if (serviceInfo->Description)
        {
            if (!McpAddUtf16JsonField(serviceJson, "description", serviceInfo->Description))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        if (serviceInfo->BinaryPathName)
        {
            if (!McpAddUtf16JsonField(serviceJson, "binaryPathName", serviceInfo->BinaryPathName))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        if (serviceInfo->HasStartType)
        {
            PhAddJsonObjectUInt64(serviceJson, "startType", serviceInfo->StartType);
        }

        if (serviceInfo->HasErrorControl)
        {
            PhAddJsonObjectUInt64(serviceJson, "errorControl", serviceInfo->ErrorControl);
        }

        if (serviceInfo->Dependencies && serviceInfo->DependencyCount > 0)
        {
            PVOID dependenciesArray = PhCreateJsonArray();
            if (dependenciesArray)
            {
                ULONG j;
                for (j = 0; j < serviceInfo->DependencyCount; j++)
                {
                    if (serviceInfo->Dependencies[j])
                    {
                        // Convert UTF-16 to UTF-8 for JSON string object
                        SIZE_T utf8Length = 0;
                        PSTR utf8Buffer = NULL;
                        PVOID depStringJson = NULL;

                        if (NT_SUCCESS(PhConvertUtf16ToUtf8Size(&utf8Length, PhGetString(serviceInfo->Dependencies[j]), serviceInfo->Dependencies[j]->Length)))
                        {
                            utf8Buffer = PhAllocate(utf8Length);
                            if (utf8Buffer)
                            {
                                if (NT_SUCCESS(PhConvertUtf16ToUtf8Buffer(utf8Buffer, utf8Length, NULL, PhGetString(serviceInfo->Dependencies[j]), serviceInfo->Dependencies[j]->Length)))
                                {
                                    extern PVOID PhCreateJsonStringObject(_In_ PCSTR Value);
                                    depStringJson = PhCreateJsonStringObject(utf8Buffer);
                                    if (depStringJson)
                                    {
                                        PhAddJsonArrayObject(dependenciesArray, depStringJson);
                                    }
                                }
                                PhFree(utf8Buffer);
                            }
                        }
                    }
                }
            }
            PhAddJsonObjectValue(serviceJson, "dependencies", dependenciesArray);
        }

        if (serviceInfo->ServiceAccount)
        {
            if (!McpAddUtf16JsonField(serviceJson, "serviceAccount", serviceInfo->ServiceAccount))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        // DelayedAutoStart is only emitted if it was successfully retrieved.
        if (serviceInfo->HasDelayedAutoStart)
        {
            extern PVOID json_object_new_boolean(_In_ BOOLEAN Value);
            PVOID boolObj = json_object_new_boolean(serviceInfo->DelayedAutoStart);
            if (boolObj)
            {
                PhAddJsonObjectValue(serviceJson, "delayedAutoStart", boolObj);
            }
        }

        if (serviceInfo->TriggerInfo)
        {
            if (!McpAddUtf16JsonField(serviceJson, "triggerInfo", serviceInfo->TriggerInfo))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        PhAddJsonArrayObject(jsonArray, serviceJson);
    }

    return jsonArray;
}

PVOID McpSerializeWindowTree(
    _In_ PMCP_WINDOW_TREE WindowTree
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!WindowTree)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < WindowTree->Count; i++)
    {
        PVOID windowJson;
        PMCP_WINDOW_INFO windowInfo = &WindowTree->Windows[i];
        PVOID childArray;
        ULONG j;

        windowJson = PhCreateJsonObject();
        if (!windowJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(windowJson, "windowHandle", windowInfo->WindowHandle);
        PhAddJsonObjectUInt64(windowJson, "processId", HandleToUlong(windowInfo->ProcessId));
        PhAddJsonObjectUInt64(windowJson, "threadId", HandleToUlong(windowInfo->ThreadId));
        PhAddJsonObjectUInt64(windowJson, "style", windowInfo->Style);
        PhAddJsonObjectUInt64(windowJson, "extendedStyle", windowInfo->ExtendedStyle);
        PhAddJsonObjectUInt64(windowJson, "parentHandle", windowInfo->ParentHandle);
        PhAddJsonObjectUInt64(windowJson, "zOrder", windowInfo->ZOrder);

        if (!McpAddUtf16JsonField(windowJson, "title", windowInfo->Title))
        {
            PhFreeJsonObject(windowJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(windowJson, "className", windowInfo->ClassName))
        {
            PhFreeJsonObject(windowJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Serialize child handles array
        childArray = PhCreateJsonArray();
        if (childArray && windowInfo->ChildHandles && windowInfo->ChildCount > 0)
        {
            for (j = 0; j < windowInfo->ChildCount; j++)
            {
                PVOID intObj = (PVOID)json_object_new_uint64(windowInfo->ChildHandles[j]);
                if (intObj)
                {
                    PhAddJsonArrayObject(childArray, intObj);
                }
            }
            PhAddJsonObjectValue(windowJson, "childHandles", childArray);
        }
        else if (childArray)
        {
            // Empty array if no children or allocation failed
            PhAddJsonObjectValue(windowJson, "childHandles", childArray);
        }

        PhAddJsonArrayObject(jsonArray, windowJson);
    }

    return jsonArray;
}

PVOID McpSerializeModuleSearchResult(
    _In_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!SearchResult)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < SearchResult->Count; i++)
    {
        PVOID matchJson;
        PMCP_MODULE_SEARCH_MATCH match = &SearchResult->Matches[i];
        PVOID moduleJson;
        PPH_STRING baseAddressString = NULL;
        PPH_STRING entryPointString = NULL;

        matchJson = PhCreateJsonObject();
        if (!matchJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(matchJson, "processId", HandleToUlong(match->ProcessId));

        if (!McpAddUtf16JsonField(matchJson, "processName", match->ProcessName))
        {
            PhFreeJsonObject(matchJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(matchJson, "versionInfo", match->VersionInfo))
        {
            PhFreeJsonObject(matchJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(matchJson, "companyName", match->CompanyName))
        {
            PhFreeJsonObject(matchJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Serialize module info
        if (match->ModuleInfo)
        {
            moduleJson = PhCreateJsonObject();
            if (moduleJson)
            {
                // Format base address as hex string
                if (match->ModuleInfo->BaseAddress)
                {
                    baseAddressString = McpFormatPointer(match->ModuleInfo->BaseAddress);
                    if (baseAddressString)
                    {
                        if (!McpAddUtf16JsonField(moduleJson, "baseAddress", baseAddressString))
                        {
                            PhDereferenceObject(baseAddressString);
                            PhFreeJsonObject(moduleJson);
                            PhFreeJsonObject(matchJson);
                            PhFreeJsonObject(jsonArray);
                            return NULL;
                        }
                        PhDereferenceObject(baseAddressString);
                    }
                    else
                    {
                        PhAddJsonObject(moduleJson, "baseAddress", "");
                    }
                }
                else
                {
                    PhAddJsonObject(moduleJson, "baseAddress", "");
                }

                PhAddJsonObjectUInt64(moduleJson, "size", match->ModuleInfo->Size);
                PhAddJsonObjectUInt64(moduleJson, "loadCount", match->ModuleInfo->LoadCount);

                if (!McpAddUtf16JsonField(moduleJson, "fileName", match->ModuleInfo->FileName))
                {
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(matchJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }

                if (!McpAddUtf16JsonField(moduleJson, "baseName", match->ModuleInfo->BaseName))
                {
                    PhFreeJsonObject(moduleJson);
                    PhFreeJsonObject(matchJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }

                // Format entry point as hex string
                if (match->ModuleInfo->EntryPoint)
                {
                    entryPointString = McpFormatPointer(match->ModuleInfo->EntryPoint);
                    if (entryPointString)
                    {
                        if (!McpAddUtf16JsonField(moduleJson, "entryPoint", entryPointString))
                        {
                            PhDereferenceObject(entryPointString);
                            PhFreeJsonObject(moduleJson);
                            PhFreeJsonObject(matchJson);
                            PhFreeJsonObject(jsonArray);
                            return NULL;
                        }
                        PhDereferenceObject(entryPointString);
                    }
                    else
                    {
                        PhAddJsonObject(moduleJson, "entryPoint", "");
                    }
                }
                else
                {
                    PhAddJsonObject(moduleJson, "entryPoint", "");
                }

                PhAddJsonObjectValue(matchJson, "moduleInfo", moduleJson);
            }
        }

        PhAddJsonArrayObject(jsonArray, matchJson);
    }

    return jsonArray;
}

// Serialize module export list
PVOID McpSerializeModuleExportList(
    _In_ PMCP_MODULE_EXPORT_LIST ExportList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ExportList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ExportList->Count; i++)
    {
        PVOID exportJson;
        PMCP_MODULE_EXPORT_INFO exportInfo = &ExportList->Exports[i];
        PPH_STRING addressString = NULL;

        exportJson = PhCreateJsonObject();
        if (!exportJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(exportJson, "ordinal", exportInfo->Ordinal);

        if (exportInfo->Name)
        {
            if (!McpAddUtf16JsonField(exportJson, "name", exportInfo->Name))
            {
                PhDereferenceObject(exportJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(exportJson, "name", NULL);
        }

        addressString = McpFormatPointer(exportInfo->Address);
        if (addressString)
        {
            if (!McpAddUtf16JsonField(exportJson, "address", addressString))
            {
                PhDereferenceObject(addressString);
                PhFreeJsonObject(exportJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
            PhDereferenceObject(addressString);
        }
        else
        {
            PhAddJsonObject(exportJson, "address", "");
        }

        if (exportInfo->ForwardedName)
        {
            if (!McpAddUtf16JsonField(exportJson, "forwardedName", exportInfo->ForwardedName))
            {
                PhDereferenceObject(exportJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(exportJson, "forwardedName", NULL);
        }

        PhAddJsonArrayObject(jsonArray, exportJson);
    }

    return jsonArray;
}

// Serialize module import list
PVOID McpSerializeModuleImportList(
    _In_ PMCP_MODULE_IMPORT_LIST ImportList
    )
{
    PVOID jsonObject;
    PVOID jsonArray;
    ULONG i;

    if (!ImportList)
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

    for (i = 0; i < ImportList->Count; i++)
    {
        PVOID dllJson;
        PMCP_MODULE_IMPORT_DLL_INFO dllInfo = &ImportList->ImportDlls[i];
        PVOID entriesArray;
        ULONG j;

        dllJson = PhCreateJsonObject();
        if (!dllJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (dllInfo->DllName)
        {
            if (!McpAddUtf16JsonField(dllJson, "dllName", dllInfo->DllName))
            {
                PhDereferenceObject(dllJson);
                PhFreeJsonObject(jsonArray);
                PhFreeJsonObject(jsonObject);
                return NULL;
            }
        }
        else
        {
            PhAddJsonObject(dllJson, "dllName", "");
        }

        entriesArray = PhCreateJsonArray();
        if (entriesArray)
        {
            for (j = 0; j < dllInfo->EntryCount; j++)
            {
                PVOID entryJson;
                PMCP_MODULE_IMPORT_ENTRY_INFO entry = &dllInfo->Entries[j];

                entryJson = PhCreateJsonObject();
                if (entryJson)
                {
                    if (entry->Name)
                    {
                        if (!McpAddUtf16JsonField(entryJson, "name", entry->Name))
                        {
                            PhDereferenceObject(entryJson);
                            PhFreeJsonObject(entriesArray);
                            PhFreeJsonObject(dllJson);
                            PhFreeJsonObject(jsonArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(entryJson, "name", NULL);
                    }

                    PhAddJsonObjectUInt64(entryJson, "ordinal", entry->Ordinal);
                    PhAddJsonObjectUInt64(entryJson, "hint", entry->Hint);

                    PhAddJsonArrayObject(entriesArray, entryJson);
                }
            }
        }

        PhAddJsonObjectValue(dllJson, "entries", entriesArray);
        PhAddJsonArrayObject(jsonArray, dllJson);
    }

    PhAddJsonObjectValue(jsonObject, "importDlls", jsonArray);
    return jsonObject;
}

// Serialize stack trace list
PVOID McpSerializeStackTraceList(
    _In_ PMCP_STACK_TRACE_LIST StackTraceList
    )
{
    PVOID jsonObject;
    PVOID jsonArray;
    ULONG i;

    if (!StackTraceList)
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

    for (i = 0; i < StackTraceList->Count; i++)
    {
        PVOID traceJson;
        PMCP_STACK_TRACE_INFO trace = &StackTraceList->Traces[i];
        PVOID framesArray;
        ULONG j;

        traceJson = PhCreateJsonObject();
        if (!traceJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(traceJson, "threadId", HandleToUlong(trace->ThreadId));
        PhAddJsonObjectUInt64(traceJson, "frameCount", trace->FrameCount);
        PhAddJsonObjectUInt64(traceJson, "errorStatus", trace->ErrorStatus);

        framesArray = PhCreateJsonArray();
        if (framesArray && trace->Frames)
        {
            for (j = 0; j < trace->FrameCount; j++)
            {
                PVOID frameJson;
                PMCP_STACK_FRAME_INFO frame = &trace->Frames[j];
                PPH_STRING addressString = NULL;

                frameJson = PhCreateJsonObject();
                if (frameJson)
                {
                    addressString = McpFormatPointer(frame->Address);
                    if (addressString)
                    {
                        if (!McpAddUtf16JsonField(frameJson, "address", addressString))
                        {
                            PhDereferenceObject(addressString);
                            PhFreeJsonObject(frameJson);
                            PhFreeJsonObject(framesArray);
                            PhFreeJsonObject(traceJson);
                            PhFreeJsonObject(jsonArray);
                            return NULL;
                        }
                        PhDereferenceObject(addressString);
                    }
                    else
                    {
                        PhAddJsonObject(frameJson, "address", "");
                    }

                    if (frame->SymbolName)
                    {
                        if (!McpAddUtf16JsonField(frameJson, "symbolName", frame->SymbolName))
                        {
                            PhDereferenceObject(frameJson);
                            PhFreeJsonObject(framesArray);
                            PhFreeJsonObject(traceJson);
                            PhFreeJsonObject(jsonArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(frameJson, "symbolName", NULL);
                    }

                    if (frame->ModuleName)
                    {
                        if (!McpAddUtf16JsonField(frameJson, "moduleName", frame->ModuleName))
                        {
                            PhDereferenceObject(frameJson);
                            PhFreeJsonObject(framesArray);
                            PhFreeJsonObject(traceJson);
                            PhFreeJsonObject(jsonArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(frameJson, "moduleName", NULL);
                    }

                    PhAddJsonObjectUInt64(frameJson, "offset", frame->Offset);

                    PhAddJsonArrayObject(framesArray, frameJson);
                }
            }
        }

        PhAddJsonObjectValue(traceJson, "frames", framesArray);
        PhAddJsonArrayObject(jsonArray, traceJson);
    }

    PhAddJsonObjectValue(jsonObject, "traces", jsonArray);
    return jsonObject;
}

// Serialize process event list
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

// Serialize token info
PVOID McpSerializeTokenInfo(
    _In_ PMCP_TOKEN_INFO TokenInfo
    )
{
    PVOID jsonObject;
    ULONG i;

    if (!TokenInfo)
        return NULL;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    if (TokenInfo->UserSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "userSid", TokenInfo->UserSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "userSid", "");

    if (TokenInfo->UserName)
    {
        if (!McpAddUtf16JsonField(jsonObject, "userName", TokenInfo->UserName))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "userName", NULL);

    if (TokenInfo->OwnerSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "ownerSid", TokenInfo->OwnerSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "ownerSid", "");

    if (TokenInfo->OwnerName)
    {
        if (!McpAddUtf16JsonField(jsonObject, "ownerName", TokenInfo->OwnerName))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "ownerName", NULL);

    if (TokenInfo->PrimaryGroupSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "primaryGroupSid", TokenInfo->PrimaryGroupSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "primaryGroupSid", "");

    if (TokenInfo->PrimaryGroupName)
    {
        if (!McpAddUtf16JsonField(jsonObject, "primaryGroupName", TokenInfo->PrimaryGroupName))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "primaryGroupName", NULL);

    if (TokenInfo->Groups)
    {
        PVOID groupsArray = PhCreateJsonArray();
        if (groupsArray)
        {
            for (i = 0; i < TokenInfo->GroupCount; i++)
            {
                PVOID groupJson = PhCreateJsonObject();
                if (groupJson)
                {
                    if (TokenInfo->Groups[i].Sid)
                    {
                        if (!McpAddUtf16JsonField(groupJson, "sid", TokenInfo->Groups[i].Sid))
                        {
                            PhDereferenceObject(groupJson);
                            PhFreeJsonObject(groupsArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(groupJson, "sid", "");
                    }

                    if (TokenInfo->Groups[i].Name)
                    {
                        if (!McpAddUtf16JsonField(groupJson, "name", TokenInfo->Groups[i].Name))
                        {
                            PhDereferenceObject(groupJson);
                            PhFreeJsonObject(groupsArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(groupJson, "name", NULL);
                    }

                    PhAddJsonObjectUInt64(groupJson, "attributes", TokenInfo->Groups[i].Attributes);

                    PhAddJsonArrayObject(groupsArray, groupJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "groups", groupsArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "groups", NULL);
    }

    if (TokenInfo->Privileges)
    {
        PVOID privilegesArray = PhCreateJsonArray();
        if (privilegesArray)
        {
            for (i = 0; i < TokenInfo->PrivilegeCount; i++)
            {
                PVOID privilegeJson = PhCreateJsonObject();
                if (privilegeJson)
                {
                    if (TokenInfo->Privileges[i].Name)
                    {
                        if (!McpAddUtf16JsonField(privilegeJson, "name", TokenInfo->Privileges[i].Name))
                        {
                            PhDereferenceObject(privilegeJson);
                            PhFreeJsonObject(privilegesArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(privilegeJson, "name", "");
                    }

                    PhAddJsonObjectUInt64(privilegeJson, "attributes", TokenInfo->Privileges[i].Attributes);

                    PhAddJsonArrayObject(privilegesArray, privilegeJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "privileges", privilegesArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "privileges", NULL);
    }

    PhAddJsonObjectUInt64(jsonObject, "integrityLevel", TokenInfo->IntegrityLevel.Level);

    if (TokenInfo->IntegrityLevelString)
    {
        if (!McpAddUtf16JsonField(jsonObject, "integrityLevelString", TokenInfo->IntegrityLevelString))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "integrityLevelString", "");

    PhAddJsonObjectUInt64(jsonObject, "elevationType", TokenInfo->ElevationType);
    PhAddJsonObjectInt64(jsonObject, "isElevated", TokenInfo->IsElevated ? 1 : 0);

    if (TokenInfo->AppContainerSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "appContainerSid", TokenInfo->AppContainerSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "appContainerSid", NULL);

    if (TokenInfo->Capabilities)
    {
        PVOID capabilitiesArray = PhCreateJsonArray();
        if (capabilitiesArray)
        {
            for (i = 0; i < TokenInfo->CapabilityCount; i++)
            {
                PVOID capabilityJson = PhCreateJsonObject();
                if (capabilityJson)
                {
                    if (TokenInfo->Capabilities[i].Sid)
                    {
                        if (!McpAddUtf16JsonField(capabilityJson, "sid", TokenInfo->Capabilities[i].Sid))
                        {
                            PhDereferenceObject(capabilityJson);
                            PhFreeJsonObject(capabilitiesArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(capabilityJson, "sid", "");
                    }

                    PhAddJsonObjectUInt64(capabilityJson, "attributes", TokenInfo->Capabilities[i].Attributes);

                    PhAddJsonArrayObject(capabilitiesArray, capabilityJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "capabilities", capabilitiesArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "capabilities", NULL);
    }

    return jsonObject;
}

PVOID McpSerializePerformanceCounters(
    _In_ PMCP_PERFORMANCE_COUNTERS Counters
    )
{
    PVOID jsonObject;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    PhAddJsonObjectUInt64(jsonObject, "readOpsDelta", Counters->ReadOpsDelta);
    PhAddJsonObjectUInt64(jsonObject, "writeOpsDelta", Counters->WriteOpsDelta);
    PhAddJsonObjectUInt64(jsonObject, "otherOpsDelta", Counters->OtherOpsDelta);
    PhAddJsonObjectUInt64(jsonObject, "readBytesDelta", Counters->ReadBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "writeBytesDelta", Counters->WriteBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "otherBytesDelta", Counters->OtherBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "pageFaultsDelta", Counters->PageFaultsDelta);
    PhAddJsonObjectUInt64(jsonObject, "hardFaultsDelta", Counters->HardFaultsDelta);
    PhAddJsonObjectUInt64(jsonObject, "privateBytesDelta", Counters->PrivateBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "cpuKernelDelta", Counters->CpuKernelDelta);
    PhAddJsonObjectUInt64(jsonObject, "cpuUserDelta", Counters->CpuUserDelta);
    PhAddJsonObjectUInt64(jsonObject, "contextSwitchesDelta", Counters->ContextSwitchesDelta);

    // Always emit network counters as integers when available (even if zero).
    if (Counters->NetworkCountersAvailable)
    {
        PhAddJsonObjectUInt64(jsonObject, "bytesSent", Counters->BytesSent);
        PhAddJsonObjectUInt64(jsonObject, "bytesReceived", Counters->BytesReceived);
    }
    else
    {
        PhAddJsonObject(jsonObject, "bytesSent", NULL);
        PhAddJsonObject(jsonObject, "bytesReceived", NULL);
    }

    // Always emit disk counters as integers when available (even if zero).
    if (Counters->DiskCountersAvailable)
    {
        PhAddJsonObjectUInt64(jsonObject, "diskReadBytes", Counters->DiskReadBytes);
        PhAddJsonObjectUInt64(jsonObject, "diskWriteBytes", Counters->DiskWriteBytes);
    }
    else
    {
        PhAddJsonObject(jsonObject, "diskReadBytes", NULL);
        PhAddJsonObject(jsonObject, "diskWriteBytes", NULL);
    }

    {
        extern PVOID json_object_new_boolean(_In_ BOOLEAN Value);
        PVOID boolObj = json_object_new_boolean(Counters->ProviderInitialized);
        if (boolObj)
        {
            PhAddJsonObjectValue(jsonObject, "providerInitialized", boolObj);
        }
    }
    PhAddJsonObjectUInt64(jsonObject, "updateIntervalMs", Counters->UpdateIntervalMs);

    return jsonObject;
}

PVOID McpSerializeThreadWaitList(
    _In_ PMCP_THREAD_WAIT_LIST WaitList
    )
{
    PVOID jsonArray;
    ULONG i;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < WaitList->Count; i++)
    {
        PMCP_THREAD_WAIT_INFO waitInfo = &WaitList->Waits[i];
        PVOID waitJson = PhCreateJsonObject();
        if (waitJson)
        {
            PhAddJsonObjectUInt64(waitJson, "threadId", HandleToUlong(waitInfo->ThreadId));
            PhAddJsonObjectUInt64(waitJson, "processId", HandleToUlong(waitInfo->ProcessId));
            PhAddJsonObjectUInt64(waitJson, "threadState", waitInfo->ThreadState);

            // Add thread state string.
            if (waitInfo->ThreadState < MaximumThreadState && PhKThreadStateNames[waitInfo->ThreadState].Buffer)
            {
                PPH_STRING stateString = PhCreateString2(&PhKThreadStateNames[waitInfo->ThreadState]);
                if (stateString)
                {
                    if (!McpAddUtf16JsonField(waitJson, "threadStateString", stateString))
                    {
                        PhDereferenceObject(stateString);
                        PhDereferenceObject(waitJson);
                        continue;
                    }
                    PhDereferenceObject(stateString);
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "threadStateString", "");
            }

            PhAddJsonObjectUInt64(waitJson, "waitReason", waitInfo->WaitReason);

            // Add wait reason string.
            if (waitInfo->WaitReason < MaximumWaitReason && PhKWaitReasonNames[waitInfo->WaitReason].Buffer)
            {
                PPH_STRING reasonString = PhCreateString2(&PhKWaitReasonNames[waitInfo->WaitReason]);
                if (reasonString)
                {
                    if (!McpAddUtf16JsonField(waitJson, "waitReasonString", reasonString))
                    {
                        PhDereferenceObject(reasonString);
                        PhDereferenceObject(waitJson);
                        continue;
                    }
                    PhDereferenceObject(reasonString);
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "waitReasonString", "");
            }

            PhAddJsonObjectUInt64(waitJson, "waitTime", waitInfo->WaitTime);

            if (waitInfo->WaitChannel)
            {
                if (!McpAddUtf16JsonField(waitJson, "waitChannel", waitInfo->WaitChannel))
                {
                    PhDereferenceObject(waitJson);
                    continue;
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "waitChannel", NULL);
            }

            if (waitInfo->BlockedObjectHandle)
            {
                if (!McpAddUtf16JsonField(waitJson, "blockedObjectHandle", waitInfo->BlockedObjectHandle))
                {
                    PhDereferenceObject(waitJson);
                    continue;
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "blockedObjectHandle", NULL);
            }

            if (waitInfo->BlockedObjectType)
            {
                if (!McpAddUtf16JsonField(waitJson, "blockedObjectType", waitInfo->BlockedObjectType))
                {
                    PhDereferenceObject(waitJson);
                    continue;
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "blockedObjectType", NULL);
            }

            PhAddJsonArrayObject(jsonArray, waitJson);
        }
    }

    return jsonArray;
}

PVOID McpSerializeMemoryUsageInfo(
    _In_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    )
{
    PVOID jsonObject;
    ULONG i;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    PhAddJsonObjectUInt64(jsonObject, "workingSetSize", MemoryUsage->WorkingSetSize);
    PhAddJsonObjectUInt64(jsonObject, "peakWorkingSetSize", MemoryUsage->PeakWorkingSetSize);
    PhAddJsonObjectUInt64(jsonObject, "privatePages", MemoryUsage->PrivatePages);
    PhAddJsonObjectUInt64(jsonObject, "shareablePages", MemoryUsage->ShareablePages);
    PhAddJsonObjectUInt64(jsonObject, "sharedPages", MemoryUsage->SharedPages);
    PhAddJsonObjectUInt64(jsonObject, "privatePagesSize", MemoryUsage->PrivatePagesSize);
    PhAddJsonObjectUInt64(jsonObject, "shareablePagesSize", MemoryUsage->ShareablePagesSize);
    PhAddJsonObjectUInt64(jsonObject, "sharedPagesSize", MemoryUsage->SharedPagesSize);
    PhAddJsonObjectUInt64(jsonObject, "privateCommitUsage", MemoryUsage->PrivateCommitUsage);
    PhAddJsonObjectUInt64(jsonObject, "sharedCommitUsage", MemoryUsage->SharedCommitUsage);

    if (MemoryUsage->TopRegions && MemoryUsage->TopRegionCount > 0)
    {
        PVOID regionsArray = PhCreateJsonArray();
        if (regionsArray)
        {
            for (i = 0; i < MemoryUsage->TopRegionCount; i++)
            {
                PMCP_MEMORY_REGION_USAGE_INFO region = &MemoryUsage->TopRegions[i];
                PVOID regionJson = PhCreateJsonObject();
                if (regionJson)
                {
                    WCHAR addressBuffer[PH_PTR_STR_LEN_1];
                    PhPrintPointer(addressBuffer, region->BaseAddress);
                    PPH_STRING addressString = PhCreateString(addressBuffer);
                    if (addressString)
                    {
                        if (!McpAddUtf16JsonField(regionJson, "baseAddress", addressString))
                        {
                            PhDereferenceObject(addressString);
                            PhDereferenceObject(regionJson);
                            continue;
                        }
                        PhDereferenceObject(addressString);
                    }
                    else
                    {
                        PhAddJsonObject(regionJson, "baseAddress", "");
                    }

                    PhAddJsonObjectUInt64(regionJson, "size", region->Size);
                    PhAddJsonObjectUInt64(regionJson, "type", region->Type);
                    PhAddJsonObjectUInt64(regionJson, "protection", region->Protection);

                    PhAddJsonArrayObject(regionsArray, regionJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "topRegions", regionsArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "topRegions", NULL);
    }

    return jsonObject;
}

PVOID McpSerializeApcList(
    _In_ PMCP_APC_LIST ApcList
    )
{
    PVOID jsonArray;
    ULONG i;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ApcList->Count; i++)
    {
        PMCP_APC_INFO apcInfo = &ApcList->Apcs[i];
        PVOID apcJson = PhCreateJsonObject();
        if (apcJson)
        {
            PhAddJsonObjectUInt64(apcJson, "threadId", HandleToUlong(apcInfo->ThreadId));
            PhAddJsonObjectUInt64(apcJson, "processId", HandleToUlong(apcInfo->ProcessId));
            PhAddJsonObjectUInt64(apcJson, "apcType", apcInfo->ApcType);

            // Add APC type string.
            {
                PPH_STRING typeString = NULL;
                switch (apcInfo->ApcType)
                {
                case 0:
                    typeString = PhCreateString(L"User");
                    break;
                case 1:
                    typeString = PhCreateString(L"Kernel");
                    break;
                case 2:
                    typeString = PhCreateString(L"Normal");
                    break;
                case 3:
                    typeString = PhCreateString(L"Special");
                    break;
                default:
                    typeString = PhCreateString(L"Unknown");
                    break;
                }
                if (typeString)
                {
                    if (!McpAddUtf16JsonField(apcJson, "apcTypeString", typeString))
                    {
                        PhDereferenceObject(typeString);
                        PhDereferenceObject(apcJson);
                        continue;
                    }
                    PhDereferenceObject(typeString);
                }
                else
                {
                    PhAddJsonObject(apcJson, "apcTypeString", "");
                }
            }

            {
                WCHAR addressBuffer[PH_PTR_STR_LEN_1];
                PhPrintPointer(addressBuffer, apcInfo->RoutineAddress);
                PPH_STRING addressString = PhCreateString(addressBuffer);
                if (addressString)
                {
                    if (!McpAddUtf16JsonField(apcJson, "routineAddress", addressString))
                    {
                        PhDereferenceObject(addressString);
                        PhDereferenceObject(apcJson);
                        continue;
                    }
                    PhDereferenceObject(addressString);
                }
                else
                {
                    PhAddJsonObject(apcJson, "routineAddress", "");
                }
            }

            if (apcInfo->NormalRoutineAddress)
            {
                WCHAR addressBuffer[PH_PTR_STR_LEN_1];
                PhPrintPointer(addressBuffer, apcInfo->NormalRoutineAddress);
                PPH_STRING addressString = PhCreateString(addressBuffer);
                if (addressString)
                {
                    if (!McpAddUtf16JsonField(apcJson, "normalRoutineAddress", addressString))
                    {
                        PhDereferenceObject(addressString);
                        PhDereferenceObject(apcJson);
                        continue;
                    }
                    PhDereferenceObject(addressString);
                }
                else
                {
                    PhAddJsonObject(apcJson, "normalRoutineAddress", "");
                }
            }
            else
            {
                PhAddJsonObject(apcJson, "normalRoutineAddress", NULL);
            }

            {
                extern PVOID json_object_new_boolean(_In_ BOOLEAN Value);
                PVOID boolObj = json_object_new_boolean(apcInfo->IsPending);
                if (boolObj)
                {
                    PhAddJsonObjectValue(apcJson, "isPending", boolObj);
                }
                boolObj = json_object_new_boolean(apcInfo->IsInserted);
                if (boolObj)
                {
                    PhAddJsonObjectValue(apcJson, "isInserted", boolObj);
                }
            }

            PhAddJsonArrayObject(jsonArray, apcJson);
        }
    }

    return jsonArray;
}

