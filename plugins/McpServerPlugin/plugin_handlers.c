/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <phdk.h>
#include <json.h>
#include <hndlinfo.h>
#include <errno.h>
#include "../../tools/thirdparty/jsonc/json_object.h"
#include "plugin_handlers.h"

// File-based debug logging for plugin
static HANDLE PluginLogHandle = INVALID_HANDLE_VALUE;
static SRWLOCK PluginLogLock = SRWLOCK_INIT;

VOID PluginLogInitialize(VOID)
{
    WCHAR logPath[MAX_PATH];
    SYSTEMTIME st;
    WCHAR modulePath[MAX_PATH];
    DWORD pathLength;
    CHAR debugMsg[512];

    // Get the DLL's module handle to get the plugin DLL path, not the host process path
    HMODULE hModule = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCWSTR)&PluginLogInitialize, &hModule))
    {
        pathLength = GetModuleFileNameW(hModule, modulePath, ARRAYSIZE(modulePath));
    }
    else
    {
        // Fallback: use NULL to get host process path (System Informer)
        pathLength = GetModuleFileNameW(NULL, modulePath, ARRAYSIZE(modulePath));
    }
    
    if (pathLength > 0 && pathLength < ARRAYSIZE(modulePath))
    {
        WCHAR *lastBackslash = wcsrchr(modulePath, L'\\');
        if (lastBackslash)
            *lastBackslash = L'\0';
        GetLocalTime(&st);
        swprintf_s(logPath, ARRAYSIZE(logPath),
            L"%s\\plugins\\mcp_plugin_%04u%02u%02u_%02u%02u%02u.log",
            modulePath, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    }
    else
    {
        GetLocalTime(&st);
        swprintf_s(logPath, ARRAYSIZE(logPath),
            L"mcp_plugin_%04u%02u%02u_%02u%02u%02u.log",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    }

    PluginLogHandle = CreateFileW(logPath, FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    
    // Log initialization
    if (PluginLogHandle != INVALID_HANDLE_VALUE)
    {
        PPH_BYTES utf8Path = PhConvertUtf16ToUtf8Ex(logPath, (ULONG)wcslen(logPath) * sizeof(WCHAR));
        if (utf8Path)
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[PluginLogInitialize] log file opened: %s", utf8Path->Buffer);
            OutputDebugStringA(debugMsg);
            OutputDebugStringA("\n");
            PhDereferenceObject(utf8Path);
        }
    }
    else
    {
        DWORD error = GetLastError();
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[PluginLogInitialize] failed to create log file, error=0x%08X", error);
        OutputDebugStringA(debugMsg);
        OutputDebugStringA("\n");
    }
}

VOID PluginLogWrite(PCSTR Message)
{
    CHAR buffer[1024];
    SYSTEMTIME st;
    DWORD bytesWritten;

    GetLocalTime(&st);
    _snprintf_s(buffer, sizeof(buffer), _TRUNCATE,
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u] %s\r\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        Message);

    OutputDebugStringA(buffer);

    if (PluginLogHandle != INVALID_HANDLE_VALUE)
    {
        AcquireSRWLockExclusive(&PluginLogLock);
        if (PluginLogHandle != INVALID_HANDLE_VALUE)
        {
            WriteFile(PluginLogHandle, buffer, (DWORD)strlen(buffer), &bytesWritten, NULL);
            FlushFileBuffers(PluginLogHandle);
        }
        ReleaseSRWLockExclusive(&PluginLogLock);
    }
}

// Handler for get_process_list - returns array of process items
// Uses PhEnumProcessItems() if provider is populated, otherwise falls back to PhEnumProcesses()
PVOID HandleGetProcessList(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    ULONG i;
    BOOLEAN useFallback = FALSE;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetProcessList] called");

    resultArray = PhCreateJsonArray();

    __try
    {
        // Step 1: Try to enumerate processes using System Informer SDK (requires provider to be populated)
        PluginLogWrite("[HandleGetProcessList] calling PhEnumProcessItems");
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessList] PhEnumProcessItems returned %lu processes", numberOfProcessItems);
        PluginLogWrite(debugMsg);

        // Step 2: If provider hasn't populated the hash set yet, fall back to PhEnumProcesses()
        if (numberOfProcessItems == 0)
        {
            PluginLogWrite("[HandleGetProcessList] PhEnumProcessItems returned 0, using fallback PhEnumProcesses");
            useFallback = TRUE;
            
            // Free the empty process items array if it was allocated
            if (processItems)
            {
                PhDereferenceObjects(processItems, numberOfProcessItems);
                PhFree(processItems);
                processItems = NULL;
            }
            
            PVOID processes = NULL;
            PSYSTEM_PROCESS_INFORMATION process = NULL;
            NTSTATUS status;
            PPH_STRING fileName = NULL;

            // Step 2a: Enumerate processes directly using Windows API (no provider needed)
            PluginLogWrite("[HandleGetProcessList] calling PhEnumProcesses (fallback)");
            status = PhEnumProcesses(&processes);
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessList] PhEnumProcesses returned status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
            if (NT_SUCCESS(status))
            {
                // Step 2b: Convert each SYSTEM_PROCESS_INFORMATION to JSON
                process = PH_FIRST_PROCESS(processes);
                ULONG processCount = 0;
                while (process)
                {
                    PVOID processObject = NULL;

                    __try
                    {
                        // Step 2b.1: Create JSON object for this process
                        processObject = PhCreateJsonObject();

                        // Step 2b.2: Add basic process fields from SYSTEM_PROCESS_INFORMATION
                        PhAddJsonObjectUInt64(processObject, "processId", HandleToUlong(process->UniqueProcessId));
                        PhAddJsonObjectUInt64(processObject, "parentProcessId", HandleToUlong(process->InheritedFromUniqueProcessId));

                        // Process name from ImageName
                        if (process->ImageName.Buffer && process->ImageName.Length > 0)
                        {
                            PPH_STRING processName = PhCreateStringFromUnicodeString(&process->ImageName);
                            if (processName)
                            {
                                PPH_BYTES utf8Name = PhConvertUtf16ToUtf8Ex(processName->Buffer, processName->Length);
                                if (utf8Name)
                                {
                                    PhAddJsonObject2(processObject, "name", utf8Name->Buffer, utf8Name->Length);
                                    PhDereferenceObject(utf8Name);
                                }
                                PhDereferenceObject(processName);
                            }
                        }

                        // Get file name (optional - may fail for some processes)
                        if (PH_IS_REAL_PROCESS_ID(process->UniqueProcessId))
                        {
                            if (NT_SUCCESS(PhGetProcessImageFileNameByProcessId(process->UniqueProcessId, &fileName)))
                            {
                                PPH_BYTES utf8Path = PhConvertUtf16ToUtf8Ex(fileName->Buffer, fileName->Length);
                                if (utf8Path)
                                {
                                    PhAddJsonObject2(processObject, "filePath", utf8Path->Buffer, utf8Path->Length);
                                    PhDereferenceObject(utf8Path);
                                }
                                PhDereferenceObject(fileName);
                                fileName = NULL;
                            }
                        }

                        // Step 2b.3: Add to result array
                        PhAddJsonArrayObject(resultArray, processObject);
                    }
                    __except(EXCEPTION_EXECUTE_HANDLER)
                    {
                        // Skip this process on exception
                        if (processObject)
                            PhFreeJsonObject(processObject);
                        if (fileName)
                        {
                            PhDereferenceObject(fileName);
                            fileName = NULL;
                        }
                    }

                    process = PH_NEXT_PROCESS(process);
                    processCount++;
                }
                _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessList] fallback processed %lu processes", processCount);
                PluginLogWrite(debugMsg);

                // Step 2c: Free the processes buffer
                if (processes)
                    PhFree(processes);
            }
            else
            {
                PluginLogWrite("[HandleGetProcessList] PhEnumProcesses failed");
            }
        }
        else
        {
            // Step 3: Convert each process item to JSON (provider was populated)
            PluginLogWrite("[HandleGetProcessList] using PhEnumProcessItems results (provider populated)");
            for (i = 0; i < numberOfProcessItems; i++)
            {
                PPH_PROCESS_ITEM processItem = processItems[i];
                PVOID processObject = NULL;

                __try
                {
                    // Step 3.1: Create JSON object for this process
                    processObject = PhCreateJsonObject();

                    // Step 3.2: Add process fields
                    PhAddJsonObjectUInt64(processObject, "processId", HandleToUlong(processItem->ProcessId));
                    if (processItem->ProcessName)
                    {
                        PPH_BYTES utf8Name = PhConvertUtf16ToUtf8Ex(processItem->ProcessName->Buffer, processItem->ProcessName->Length);
                        if (utf8Name)
                        {
                            PhAddJsonObject2(processObject, "name", utf8Name->Buffer, utf8Name->Length);
                            PhDereferenceObject(utf8Name);
                        }
                    }
                    if (processItem->FileName)
                    {
                        PPH_BYTES utf8Path = PhConvertUtf16ToUtf8Ex(processItem->FileName->Buffer, processItem->FileName->Length);
                        if (utf8Path)
                        {
                            PhAddJsonObject2(processObject, "filePath", utf8Path->Buffer, utf8Path->Length);
                            PhDereferenceObject(utf8Path);
                        }
                    }
                    PhAddJsonObjectUInt64(processObject, "parentProcessId", HandleToUlong(processItem->ParentProcessId));

                    // Step 3.3: Add to result array
                    PhAddJsonArrayObject(resultArray, processObject);
                }
                __except(EXCEPTION_EXECUTE_HANDLER)
                {
                    // Skip this process on exception
                    if (processObject)
                        PhFreeJsonObject(processObject);
                }
            }

            // Step 4: Free the process items array
            if (processItems)
            {
                PhDereferenceObjects(processItems, numberOfProcessItems);
                PhFree(processItems);
                processItems = NULL;
            }
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessList] EXCEPTION 0x%08X in outer try block", exceptionCode);
        PluginLogWrite(debugMsg);
        // Return empty array on exception
        if (resultArray)
        {
            PhFreeJsonObject(resultArray);
            resultArray = PhCreateJsonArray();
        }
        if (processItems)
        {
            PhDereferenceObjects(processItems, numberOfProcessItems);
            PhFree(processItems);
            processItems = NULL;
        }
    }

    SIZE_T arrayLength = json_object_array_length(resultArray);
    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessList] returning array with %zu items", arrayLength);
    PluginLogWrite(debugMsg);
    PluginLogWrite("[HandleGetProcessList] returning result");
    return resultArray;
}

// Handler for get_process_details - returns detailed info for a specific process
PVOID HandleGetProcessDetails(
    _In_opt_ PVOID Params
    )
{
    PVOID resultObject = NULL;
    ULONG processId = 0;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    PPH_PROCESS_ITEM processItem = NULL;
    ULONG i;

    // Step 1: Extract processId from params
    if (Params)
    {
        processId = (ULONG)PhGetJsonValueAsUInt64(Params, "processId");
    }

    if (processId == 0)
    {
        // Invalid params - return error object
        resultObject = PhCreateJsonObject();
        PhAddJsonObject(resultObject, "error", "processId parameter required");
        return resultObject;
    }

    resultObject = PhCreateJsonObject();

    __try
    {
        // Step 2: Enumerate all processes and find the one with matching ID
        PhEnumProcessItems(&processItems, &numberOfProcessItems);

        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (HandleToUlong(processItems[i]->ProcessId) == processId)
            {
                processItem = processItems[i];
                break;
            }
        }

        if (!processItem)
        {
            PhAddJsonObject(resultObject, "error", "Process not found");
            if (processItems)
            {
                PhDereferenceObjects(processItems, numberOfProcessItems);
                PhFree(processItems);
                processItems = NULL;
            }
            return resultObject;
        }

        // Step 3: Build detailed process object
        PhAddJsonObjectUInt64(resultObject, "processId", HandleToUlong(processItem->ProcessId));
        if (processItem->ProcessName)
        {
            PPH_BYTES utf8Name = PhConvertUtf16ToUtf8Ex(processItem->ProcessName->Buffer, processItem->ProcessName->Length);
            if (utf8Name)
            {
                PhAddJsonObject2(resultObject, "name", utf8Name->Buffer, utf8Name->Length);
                PhDereferenceObject(utf8Name);
            }
        }
        if (processItem->FileName)
        {
            PPH_BYTES utf8Path = PhConvertUtf16ToUtf8Ex(processItem->FileName->Buffer, processItem->FileName->Length);
            if (utf8Path)
            {
                PhAddJsonObject2(resultObject, "filePath", utf8Path->Buffer, utf8Path->Length);
                PhDereferenceObject(utf8Path);
            }
        }
        PhAddJsonObjectUInt64(resultObject, "parentProcessId", HandleToUlong(processItem->ParentProcessId));
        PhAddJsonObjectUInt64(resultObject, "sessionId", (ULONGLONG)processItem->SessionId);
        PhAddJsonObjectInt64(resultObject, "basePriority", (LONGLONG)processItem->BasePriority);

        // Add more fields as needed

        // Step 4: Free the process items array
        if (processItems)
        {
            PhDereferenceObjects(processItems, numberOfProcessItems);
            PhFree(processItems);
            processItems = NULL;
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        // Return error object on exception
        PhFreeJsonObject(resultObject);
        resultObject = PhCreateJsonObject();
        PhAddJsonObject(resultObject, "error", "Exception occurred");
        if (processItems)
        {
            PhDereferenceObjects(processItems, numberOfProcessItems);
            PhFree(processItems);
            processItems = NULL;
        }
    }

    return resultObject;
}

// Handler for get_process_handles method - returns array of handles for a specific process
PVOID HandleGetProcessHandles(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    HANDLE processHandle = NULL;
    HANDLE targetProcessId = NULL;
    NTSTATUS status;
    PSYSTEM_HANDLE_INFORMATION_EX handles = NULL;
    ULONG handleCount = 0;
    ULONG i;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetProcessHandles] called");

    // Step 1: Extract processId from params
    if (Params)
    {
        targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    }

    if (!targetProcessId)
    {
        PluginLogWrite("[HandleGetProcessHandles] missing or invalid processId parameter");
        resultArray = PhCreateJsonArray();
        return resultArray;
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessHandles] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    resultArray = PhCreateJsonArray();

    __try
    {
        // Step 2: Open process with required access rights
        // Note: PROCESS_DUP_HANDLE is needed for PhGetHandleInformation to duplicate handles and get metadata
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

        if (!NT_SUCCESS(status))
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessHandles] failed to open process, status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
            return resultArray; // Return empty array
        }

        // Step 3: Enumerate all handles system-wide and filter by process ID
        // Note: PhEnumHandlesEx requires SeDebugPrivilege, but plugins run in System Informer context
        PluginLogWrite("[HandleGetProcessHandles] calling PhEnumHandlesEx");
        status = PhEnumHandlesEx(&handles);

        if (NT_SUCCESS(status) && handles)
        {
            // Step 4: Filter handles for the target process and convert to JSON array
            handleCount = (ULONG)handles->NumberOfHandles;
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessHandles] PhEnumHandlesEx returned %lu handles (filtering for process %lu)", handleCount, HandleToUlong(targetProcessId));
            PluginLogWrite(debugMsg);

            for (i = 0; i < handleCount; i++)
            {
                PSYSTEM_HANDLE_TABLE_ENTRY_INFO_EX entry = &handles->Handles[i];

                // Filter by process ID
                if (entry->UniqueProcessId == targetProcessId)
                {
                    PVOID handleObject = NULL;
                    PPH_STRING typeName = NULL;
                    PPH_STRING objectName = NULL;

                    __try
                    {
                        // Step 4.1: Create JSON object for this handle
                        handleObject = PhCreateJsonObject();

                        // Step 4.2: Add handle fields
                        PhAddJsonObjectUInt64(handleObject, "handleValue", (ULONGLONG)(ULONG_PTR)entry->HandleValue);
                        PhAddJsonObjectUInt64(handleObject, "handleType", entry->ObjectTypeIndex);
                        PhAddJsonObjectUInt64(handleObject, "accessMask", entry->GrantedAccess);

                        // Step 4.3: Try to get object type name
                        typeName = PhGetObjectTypeIndexName(entry->ObjectTypeIndex);
                        if (typeName)
                        {
                            PPH_BYTES utf8TypeName = PhConvertUtf16ToUtf8Ex(typeName->Buffer, typeName->Length);
                            if (utf8TypeName)
                            {
                                PhAddJsonObject2(handleObject, "typeName", utf8TypeName->Buffer, utf8TypeName->Length);
                                PhDereferenceObject(utf8TypeName);
                            }
                            PhDereferenceObject(typeName);
                        }

                        // Step 4.4: Try to get object name (may fail for some handle types)
                        if (NT_SUCCESS(PhGetHandleInformation(
                            processHandle,
                            entry->HandleValue,
                            entry->ObjectTypeIndex,
                            NULL,
                            NULL,
                            &objectName,
                            NULL)))
                        {
                            if (objectName)
                            {
                                PPH_BYTES utf8ObjectName = PhConvertUtf16ToUtf8Ex(objectName->Buffer, objectName->Length);
                                if (utf8ObjectName)
                                {
                                    PhAddJsonObject2(handleObject, "objectName", utf8ObjectName->Buffer, utf8ObjectName->Length);
                                    PhDereferenceObject(utf8ObjectName);
                                }
                                PhDereferenceObject(objectName);
                            }
                        }

                        // Step 4.5: Add to result array
                        PhAddJsonArrayObject(resultArray, handleObject);
                    }
                    __except(EXCEPTION_EXECUTE_HANDLER)
                    {
                        // Skip this handle on exception
                        if (handleObject)
                            PhFreeJsonObject(handleObject);
                        if (typeName)
                            PhDereferenceObject(typeName);
                        if (objectName)
                            PhDereferenceObject(objectName);
                    }
                }
            }

            PhFree(handles);
        }
        else
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessHandles] PhEnumHandlesEx failed, status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
        }

        // Step 6: Close process handle
        if (processHandle)
        {
            NtClose(processHandle);
            processHandle = NULL;
        }
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessHandles] EXCEPTION 0x%08X in outer try block", exceptionCode);
        PluginLogWrite(debugMsg);
        // Return empty array on exception
        if (resultArray)
        {
            PhFreeJsonObject(resultArray);
            resultArray = PhCreateJsonArray();
        }
        if (processHandle)
            NtClose(processHandle);
        if (handles)
            PhFree(handles);
    }

    SIZE_T arrayLength = json_object_array_length(resultArray);
    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessHandles] returning array with %zu items", arrayLength);
    PluginLogWrite(debugMsg);
    PluginLogWrite("[HandleGetProcessHandles] returning result");
    return resultArray;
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

typedef struct _MCP_MEMORY_FILTER {
    PULONG ProtectionFlags;
    ULONG ProtectionCount;
    PULONG StateFlags;
    ULONG StateCount;
    PULONG TypeFlags;
    ULONG TypeCount;
    ULONGLONG MinSize;
    ULONGLONG MaxSize;
} MCP_MEMORY_FILTER, *PMCP_MEMORY_FILTER;

typedef struct _MCP_VALUE_COUNT_ENTRY
{
    ULONG Value;
    ULONGLONG Count;
} MCP_VALUE_COUNT_ENTRY, *PMCP_VALUE_COUNT_ENTRY;

static PPH_STRING PluginGetJsonObjectString(
    _In_ PVOID JsonValue
    )
{
    const char* utf8String;
    size_t utf8Length;

    if (!JsonValue || json_object_get_type(JsonValue) != json_type_string)
        return NULL;

    utf8String = json_object_get_string(JsonValue);
    utf8Length = json_object_get_string_len(JsonValue);

    if (!utf8String)
        return NULL;

    return PhConvertUtf8ToUtf16Ex(utf8String, (ULONG)utf8Length);
}

static ULONGLONG PluginGetJsonUInt64Object(
    _In_ PVOID JsonValue
    )
{
    if (!JsonValue)
        return 0;

    switch (json_object_get_type(JsonValue))
    {
    case json_type_null:
        return 0;
    case json_type_boolean:
    case json_type_int:
        return (ULONGLONG)json_object_get_int64(JsonValue);
    case json_type_double:
        return (ULONGLONG)json_object_get_double(JsonValue);
    case json_type_string:
        {
            const char* utf8String = json_object_get_string(JsonValue);
            if (!utf8String)
                return 0;

            errno = 0;
            ULONGLONG value = _strtoui64(utf8String, NULL, 0);
            if (errno != 0)
                return 0;
            return value;
        }
    default:
        return 0;
    }
}

// Thread enumeration callback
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

    // Step 1: Resize array if needed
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

    // Step 2: Get thread basic information
    status = PhGetThreadBasicInformation(ThreadHandle, &basicInfo);
    if (NT_SUCCESS(status))
    {
        threadInfo->ThreadId = basicInfo.ClientId.UniqueThread;
        threadInfo->ProcessId = basicInfo.ClientId.UniqueProcess;
        threadInfo->BasePriority = basicInfo.BasePriority;
        threadInfo->Priority = basicInfo.Priority;
    }

    // Step 3: Get thread times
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

// Module enumeration callback for PhEnumGenericModules
_Function_class_(PH_ENUM_GENERIC_MODULES_CALLBACK)
static BOOLEAN NTAPI McpEnumGenericModuleCallback(
    _In_ PPH_MODULE_INFO Module,
    _In_opt_ PVOID Context
    )
{
    PMCP_ENUM_MODULE_CONTEXT enumContext = Context;
    PMCP_MODULE_INFO moduleInfo;
    PPH_STRING baseName = NULL;

    // Step 1: Resize array if needed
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

    // Step 2: Copy module information from PH_MODULE_INFO
    moduleInfo->BaseAddress = Module->BaseAddress;
    moduleInfo->Size = Module->Size;
    moduleInfo->LoadCount = Module->LoadCount;
    moduleInfo->EntryPoint = Module->EntryPoint;

    // Step 3: Use provided file name (already a PPH_STRING)
    if (Module->FileName)
    {
        PhReferenceObject(Module->FileName);
        moduleInfo->FileName = Module->FileName;
        
        // Extract base name from file name
        PWSTR lastBackslash = wcsrchr(Module->FileName->Buffer, L'\\');
        if (lastBackslash)
        {
            baseName = PhCreateString(lastBackslash + 1);
        }
        else
        {
            baseName = PhReferenceObject(Module->FileName);
        }
        moduleInfo->BaseName = baseName;
    }
    else if (Module->Name)
    {
        // Fallback to Name if FileName is not available
        PhReferenceObject(Module->Name);
        moduleInfo->BaseName = Module->Name;
    }

    (*enumContext->Count)++;
    return TRUE;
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

// Helper: Add UTF-16 string field to JSON object
static VOID McpAddUtf16JsonField(
    _In_ PVOID JsonObject,
    _In_ PCSTR Key,
    _In_opt_ PPH_STRING Value
    )
{
    if (!Value || Value->Length == 0)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return;
    }

    PPH_BYTES utf8Bytes = PhConvertUtf16ToUtf8Ex(Value->Buffer, Value->Length);
    if (utf8Bytes)
    {
        PhAddJsonObject2(JsonObject, Key, utf8Bytes->Buffer, utf8Bytes->Length);
        PhDereferenceObject(utf8Bytes);
    }
    else
    {
        PhAddJsonObject(JsonObject, Key, "");
    }
}

typedef enum _MCP_MEMORY_CONSTANT_KIND
{
    McpMemoryConstantProtection,
    McpMemoryConstantState,
    McpMemoryConstantType
} MCP_MEMORY_CONSTANT_KIND;

typedef struct _MCP_MEMORY_CONSTANT_ENTRY
{
    PCWSTR Name;
    ULONG Value;
} MCP_MEMORY_CONSTANT_ENTRY, *PMCP_MEMORY_CONSTANT_ENTRY;

static BOOLEAN McpResolveMemoryConstant(
    _In_ PPH_STRING Name,
    _In_ MCP_MEMORY_CONSTANT_KIND Kind,
    _Out_ PULONG Value
    )
{
    ULONG i;
    const MCP_MEMORY_CONSTANT_ENTRY* table = NULL;
    ULONG tableCount = 0;

    static const MCP_MEMORY_CONSTANT_ENTRY protectionConstants[] = {
        { L"PAGE_NOACCESS", PAGE_NOACCESS },
        { L"PAGE_READONLY", PAGE_READONLY },
        { L"PAGE_READWRITE", PAGE_READWRITE },
        { L"PAGE_WRITECOPY", PAGE_WRITECOPY },
        { L"PAGE_EXECUTE", PAGE_EXECUTE },
        { L"PAGE_EXECUTE_READ", PAGE_EXECUTE_READ },
        { L"PAGE_EXECUTE_READWRITE", PAGE_EXECUTE_READWRITE },
        { L"PAGE_EXECUTE_WRITECOPY", PAGE_EXECUTE_WRITECOPY },
        { L"PAGE_GUARD", PAGE_GUARD },
        { L"PAGE_NOCACHE", PAGE_NOCACHE },
        { L"PAGE_WRITECOMBINE", PAGE_WRITECOMBINE },
#ifdef PAGE_TARGETS_INVALID
        { L"PAGE_TARGETS_INVALID", PAGE_TARGETS_INVALID },
#endif
#ifdef PAGE_TARGETS_NO_UPDATE
        { L"PAGE_TARGETS_NO_UPDATE", PAGE_TARGETS_NO_UPDATE },
#endif
#ifdef PAGE_ENCLAVE_THREAD_CONTROL
        { L"PAGE_ENCLAVE_THREAD_CONTROL", PAGE_ENCLAVE_THREAD_CONTROL },
#endif
#ifdef PAGE_ENCLAVE_UNVALIDATED
        { L"PAGE_ENCLAVE_UNVALIDATED", PAGE_ENCLAVE_UNVALIDATED },
#endif
#ifdef PAGE_ENCLAVE_DECOMMIT
        { L"PAGE_ENCLAVE_DECOMMIT", PAGE_ENCLAVE_DECOMMIT },
#endif
#ifdef PAGE_ENCLAVE_SS_FIRST
        { L"PAGE_ENCLAVE_SS_FIRST", PAGE_ENCLAVE_SS_FIRST },
#endif
#ifdef PAGE_ENCLAVE_SS_REST
        { L"PAGE_ENCLAVE_SS_REST", PAGE_ENCLAVE_SS_REST },
#endif
    };

    static const MCP_MEMORY_CONSTANT_ENTRY stateConstants[] = {
        { L"MEM_COMMIT", MEM_COMMIT },
        { L"MEM_FREE", MEM_FREE },
        { L"MEM_RESERVE", MEM_RESERVE },
        { L"MEM_DECOMMIT", MEM_DECOMMIT },
        { L"MEM_RELEASE", MEM_RELEASE },
        { L"MEM_RESET", MEM_RESET },
        { L"MEM_TOP_DOWN", MEM_TOP_DOWN },
        { L"MEM_WRITE_WATCH", MEM_WRITE_WATCH },
#ifdef MEM_PHYSICAL
        { L"MEM_PHYSICAL", MEM_PHYSICAL },
#endif
#ifdef MEM_RESET_UNDO
        { L"MEM_RESET_UNDO", MEM_RESET_UNDO },
#endif
    };

    static const MCP_MEMORY_CONSTANT_ENTRY typeConstants[] = {
        { L"MEM_IMAGE", MEM_IMAGE },
        { L"MEM_MAPPED", MEM_MAPPED },
        { L"MEM_PRIVATE", MEM_PRIVATE },
#ifdef MEM_PRIVATE_REPLACE
        { L"MEM_PRIVATE_REPLACE", MEM_PRIVATE_REPLACE },
#endif
#ifdef MEM_PRIVATE_UNKNOWN
        { L"MEM_PRIVATE_UNKNOWN", MEM_PRIVATE_UNKNOWN },
#endif
    };

    switch (Kind)
    {
    case McpMemoryConstantProtection:
        table = protectionConstants;
        tableCount = RTL_NUMBER_OF(protectionConstants);
        break;
    case McpMemoryConstantState:
        table = stateConstants;
        tableCount = RTL_NUMBER_OF(stateConstants);
        break;
    case McpMemoryConstantType:
        table = typeConstants;
        tableCount = RTL_NUMBER_OF(typeConstants);
        break;
    default:
        break;
    }

    for (i = 0; i < tableCount; i++)
    {
        if (PhEqualString2(Name, table[i].Name, TRUE))
        {
            *Value = table[i].Value;
            return TRUE;
        }
    }

    return FALSE;
}

static BOOLEAN McpParseFilterConstantValue(
    _In_ PVOID JsonValue,
    _In_ MCP_MEMORY_CONSTANT_KIND Kind,
    _Out_ PULONG Value
    )
{
    PH_JSON_OBJECT_TYPE valueType = PhGetJsonObjectType(JsonValue);

    if (valueType == PH_JSON_OBJECT_TYPE_STRING)
    {
        PPH_STRING stringValue = PluginGetJsonObjectString(JsonValue);
        BOOLEAN parsed = FALSE;

        if (stringValue)
        {
            parsed = McpResolveMemoryConstant(stringValue, Kind, Value);
            if (!parsed)
            {
                LONGLONG numericValue = 0;
                if (PhStringToInteger64(&stringValue->sr, 0, &numericValue) &&
                    numericValue >= 0 && numericValue <= ULONG_MAX)
                {
                    *Value = (ULONG)numericValue;
                    parsed = TRUE;
                }
            }

            PhDereferenceObject(stringValue);
        }

        return parsed;
    }

    {
        ULONGLONG numericValue = PluginGetJsonUInt64Object(JsonValue);
        if (numericValue <= ULONG_MAX)
        {
            *Value = (ULONG)numericValue;
            return TRUE;
        }
    }

    return FALSE;
}

static NTSTATUS McpParseMemoryFilterJson(
    _In_opt_ PVOID FiltersObj,
    _Out_ PMCP_MEMORY_FILTER Filter
    )
{
    PVOID protectionArray = NULL;
    PVOID stateArray = NULL;
    PVOID typeArray = NULL;
    ULONG i;

    memset(Filter, 0, sizeof(MCP_MEMORY_FILTER));

    if (!FiltersObj)
        return STATUS_SUCCESS;

    protectionArray = PhGetJsonObject(FiltersObj, "protection");
    if (protectionArray && PhGetJsonObjectType(protectionArray) == PH_JSON_OBJECT_TYPE_ARRAY)
    {
        ULONG arrayLength = PhGetJsonArrayLength(protectionArray);
        if (arrayLength > 0)
        {
            Filter->ProtectionFlags = PhAllocate(arrayLength * sizeof(ULONG));
            if (Filter->ProtectionFlags)
            {
                for (i = 0; i < arrayLength; i++)
                {
                    ULONG value = 0;
                    PVOID itemObj = PhGetJsonArrayIndexObject(protectionArray, i);
                    if (itemObj && McpParseFilterConstantValue(itemObj, McpMemoryConstantProtection, &value))
                    {
                        Filter->ProtectionFlags[Filter->ProtectionCount++] = value;
                    }
                }
            }
        }
    }

    stateArray = PhGetJsonObject(FiltersObj, "state");
    if (stateArray && PhGetJsonObjectType(stateArray) == PH_JSON_OBJECT_TYPE_ARRAY)
    {
        ULONG arrayLength = PhGetJsonArrayLength(stateArray);
        if (arrayLength > 0)
        {
            Filter->StateFlags = PhAllocate(arrayLength * sizeof(ULONG));
            if (Filter->StateFlags)
            {
                for (i = 0; i < arrayLength; i++)
                {
                    ULONG value = 0;
                    PVOID itemObj = PhGetJsonArrayIndexObject(stateArray, i);
                    if (itemObj && McpParseFilterConstantValue(itemObj, McpMemoryConstantState, &value))
                    {
                        Filter->StateFlags[Filter->StateCount++] = value;
                    }
                }
            }
        }
    }

    typeArray = PhGetJsonObject(FiltersObj, "type");
    if (typeArray && PhGetJsonObjectType(typeArray) == PH_JSON_OBJECT_TYPE_ARRAY)
    {
        ULONG arrayLength = PhGetJsonArrayLength(typeArray);
        if (arrayLength > 0)
        {
            Filter->TypeFlags = PhAllocate(arrayLength * sizeof(ULONG));
            if (Filter->TypeFlags)
            {
                for (i = 0; i < arrayLength; i++)
                {
                    ULONG value = 0;
                    PVOID itemObj = PhGetJsonArrayIndexObject(typeArray, i);
                    if (itemObj && McpParseFilterConstantValue(itemObj, McpMemoryConstantType, &value))
                    {
                        Filter->TypeFlags[Filter->TypeCount++] = value;
                    }
                }
            }
        }
    }

    {
        PVOID minSizeObj = PhGetJsonObject(FiltersObj, "minSize");
        if (minSizeObj)
            Filter->MinSize = PluginGetJsonUInt64Object(minSizeObj);

        PVOID maxSizeObj = PhGetJsonObject(FiltersObj, "maxSize");
        if (maxSizeObj)
            Filter->MaxSize = PluginGetJsonUInt64Object(maxSizeObj);
    }

    return STATUS_SUCCESS;
}

static VOID McpFreeMemoryFilter(
    _Inout_ PMCP_MEMORY_FILTER Filter
    )
{
    if (Filter->ProtectionFlags)
        PhFree(Filter->ProtectionFlags);
    if (Filter->StateFlags)
        PhFree(Filter->StateFlags);
    if (Filter->TypeFlags)
        PhFree(Filter->TypeFlags);
    memset(Filter, 0, sizeof(MCP_MEMORY_FILTER));
}

static BOOLEAN McpMemoryItemMatchesFilter(
    _In_ PPH_MEMORY_ITEM MemoryItem,
    _In_opt_ PMCP_MEMORY_FILTER Filter
    )
{
    ULONG i;

    if (!Filter)
        return TRUE;

    if (Filter->ProtectionCount > 0)
    {
        BOOLEAN matches = FALSE;
        for (i = 0; i < Filter->ProtectionCount; i++)
        {
            if (MemoryItem->Protect == Filter->ProtectionFlags[i])
            {
                matches = TRUE;
                break;
            }
        }
        if (!matches)
            return FALSE;
    }

    if (Filter->StateCount > 0)
    {
        BOOLEAN matches = FALSE;
        for (i = 0; i < Filter->StateCount; i++)
        {
            if (MemoryItem->State == Filter->StateFlags[i])
            {
                matches = TRUE;
                break;
            }
        }
        if (!matches)
            return FALSE;
    }

    if (Filter->TypeCount > 0)
    {
        BOOLEAN matches = FALSE;
        for (i = 0; i < Filter->TypeCount; i++)
        {
            if (MemoryItem->Type == Filter->TypeFlags[i])
            {
                matches = TRUE;
                break;
            }
        }
        if (!matches)
            return FALSE;
    }

    if (Filter->MinSize > 0 && MemoryItem->RegionSize < Filter->MinSize)
        return FALSE;

    if (Filter->MaxSize > 0 && MemoryItem->RegionSize > Filter->MaxSize)
        return FALSE;

    return TRUE;
}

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

// Handler for get_process_threads method - returns array of threads for a specific process
PVOID HandleGetProcessThreads(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    HANDLE processHandle = NULL;
    HANDLE targetProcessId = NULL;
    NTSTATUS status;
    ULONG threadCount = 0;
    ULONG threadCapacity = 16;
    PMCP_THREAD_INFO threads = NULL;
    ULONG i;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetProcessThreads] called");

    // Step 1: Extract processId from params
    if (Params)
    {
        targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    }

    if (!targetProcessId)
    {
        PluginLogWrite("[HandleGetProcessThreads] missing or invalid processId parameter");
        resultArray = PhCreateJsonArray();
        return resultArray;
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessThreads] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    resultArray = PhCreateJsonArray();

    __try
    {
        // Step 2: Open process with required access rights
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
            targetProcessId
            );

        if (!NT_SUCCESS(status))
        {
            status = PhOpenProcess(
                &processHandle,
                PROCESS_QUERY_LIMITED_INFORMATION,
                targetProcessId
                );
        }

        if (!NT_SUCCESS(status))
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessThreads] failed to open process, status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
            return resultArray; // Return empty array
        }

        // Step 3: Allocate initial thread array
        threads = PhAllocate(threadCapacity * sizeof(MCP_THREAD_INFO));
        if (!threads)
        {
            NtClose(processHandle);
            return resultArray;
        }

        // Step 4: Enumerate threads using callback pattern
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
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessThreads] enumeration failed, status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
            if (threads)
                PhFree(threads);
            return resultArray;
        }

        // Step 5: Convert threads to JSON array
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessThreads] found %lu threads", threadCount);
        PluginLogWrite(debugMsg);

        for (i = 0; i < threadCount; i++)
        {
            PVOID threadObject = NULL;

            __try
            {
                // Step 5.1: Create JSON object for this thread
                threadObject = PhCreateJsonObject();

                // Step 5.2: Add thread fields
                PhAddJsonObjectUInt64(threadObject, "threadId", HandleToUlong(threads[i].ThreadId));
                PhAddJsonObjectUInt64(threadObject, "processId", HandleToUlong(threads[i].ProcessId));
                PhAddJsonObjectInt64(threadObject, "basePriority", threads[i].BasePriority);
                PhAddJsonObjectInt64(threadObject, "priority", threads[i].Priority);
                PhAddJsonObjectInt64(threadObject, "kernelTime", threads[i].KernelTime.QuadPart);
                PhAddJsonObjectInt64(threadObject, "userTime", threads[i].UserTime.QuadPart);

                // Step 5.3: Add to result array
                PhAddJsonArrayObject(resultArray, threadObject);
            }
            __except(EXCEPTION_EXECUTE_HANDLER)
            {
                // Skip this thread on exception
                if (threadObject)
                    PhFreeJsonObject(threadObject);
            }
        }

        if (threads)
            PhFree(threads);
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessThreads] EXCEPTION 0x%08X in outer try block", exceptionCode);
        PluginLogWrite(debugMsg);
        // Return empty array on exception
        if (resultArray)
        {
            PhFreeJsonObject(resultArray);
            resultArray = PhCreateJsonArray();
        }
        if (processHandle)
            NtClose(processHandle);
        if (threads)
            PhFree(threads);
    }

    SIZE_T arrayLength = json_object_array_length(resultArray);
    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessThreads] returning array with %zu items", arrayLength);
    PluginLogWrite(debugMsg);
    PluginLogWrite("[HandleGetProcessThreads] returning result");
    return resultArray;
}

// Handler for get_process_modules method - returns array of modules for a specific process
PVOID HandleGetProcessModules(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    HANDLE processHandle = NULL;
    HANDLE targetProcessId = NULL;
    NTSTATUS status;
    ULONG moduleCount = 0;
    ULONG moduleCapacity = 16;
    PMCP_MODULE_INFO modules = NULL;
    ULONG i;
    CHAR debugMsg[512];
    PPH_STRING baseAddressString = NULL;
    PPH_STRING entryPointString = NULL;

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetProcessModules] called");

    // Step 1: Extract processId from params
    if (Params)
    {
        targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    }

    if (!targetProcessId)
    {
        PluginLogWrite("[HandleGetProcessModules] missing or invalid processId parameter");
        resultArray = PhCreateJsonArray();
        return resultArray;
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessModules] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    resultArray = PhCreateJsonArray();

    __try
    {
        // Step 2: Open process with required access rights
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
            targetProcessId
            );

        if (!NT_SUCCESS(status))
        {
            status = PhOpenProcess(
                &processHandle,
                PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
                targetProcessId
                );
        }

        if (!NT_SUCCESS(status))
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessModules] failed to open process, status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
            return resultArray; // Return empty array
        }

        // Step 3: Allocate initial module array
        modules = PhAllocate(moduleCapacity * sizeof(MCP_MODULE_INFO));
        if (!modules)
        {
            NtClose(processHandle);
            return resultArray;
        }

        // Step 4: Enumerate modules using PhEnumGenericModules (exported from plugin SDK)
        {
            MCP_ENUM_MODULE_CONTEXT context;
            context.Modules = modules;
            context.Count = &moduleCount;
            context.Capacity = &moduleCapacity;

            status = PhEnumGenericModules(
                targetProcessId,
                processHandle,
                0, // Flags: 0 = modules only, no mapped files
                McpEnumGenericModuleCallback,
                &context
                );

            // Update modules pointer in case callback reallocated the buffer
            modules = context.Modules;
        }

        NtClose(processHandle);

        if (!NT_SUCCESS(status))
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessModules] enumeration failed, status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
            // Free any modules we allocated
            for (i = 0; i < moduleCount; i++)
            {
                if (modules[i].FileName)
                    PhDereferenceObject(modules[i].FileName);
                if (modules[i].BaseName)
                    PhDereferenceObject(modules[i].BaseName);
            }
            PhFree(modules);
            return resultArray;
        }

        // Step 5: Convert modules to JSON array
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessModules] found %lu modules", moduleCount);
        PluginLogWrite(debugMsg);

        for (i = 0; i < moduleCount; i++)
        {
            PVOID moduleObject = NULL;

            __try
            {
                // Step 5.1: Create JSON object for this module
                moduleObject = PhCreateJsonObject();

                // Step 5.2: Format base address as hex string
                if (modules[i].BaseAddress)
                {
                    baseAddressString = McpFormatPointer(modules[i].BaseAddress);
                    if (baseAddressString)
                    {
                        McpAddUtf16JsonField(moduleObject, "baseAddress", baseAddressString);
                        PhDereferenceObject(baseAddressString);
                        baseAddressString = NULL;
                    }
                    else
                    {
                        PhAddJsonObject(moduleObject, "baseAddress", "");
                    }
                }
                else
                {
                    PhAddJsonObject(moduleObject, "baseAddress", "");
                }

                PhAddJsonObjectUInt64(moduleObject, "size", modules[i].Size);
                McpAddUtf16JsonField(moduleObject, "fileName", modules[i].FileName);
                McpAddUtf16JsonField(moduleObject, "baseName", modules[i].BaseName);
                PhAddJsonObjectUInt64(moduleObject, "loadCount", modules[i].LoadCount);

                // Step 5.3: Format entry point as hex string
                if (modules[i].EntryPoint)
                {
                    entryPointString = McpFormatPointer(modules[i].EntryPoint);
                    if (entryPointString)
                    {
                        McpAddUtf16JsonField(moduleObject, "entryPoint", entryPointString);
                        PhDereferenceObject(entryPointString);
                        entryPointString = NULL;
                    }
                    else
                    {
                        PhAddJsonObject(moduleObject, "entryPoint", "");
                    }
                }
                else
                {
                    PhAddJsonObject(moduleObject, "entryPoint", "");
                }

                // Step 5.4: Add to result array
                PhAddJsonArrayObject(resultArray, moduleObject);
            }
            __except(EXCEPTION_EXECUTE_HANDLER)
            {
                // Skip this module on exception
                if (moduleObject)
                    PhFreeJsonObject(moduleObject);
                if (baseAddressString)
                {
                    PhDereferenceObject(baseAddressString);
                    baseAddressString = NULL;
                }
                if (entryPointString)
                {
                    PhDereferenceObject(entryPointString);
                    entryPointString = NULL;
                }
            }
        }

        // Step 6: Free module strings
        for (i = 0; i < moduleCount; i++)
        {
            if (modules[i].FileName)
                PhDereferenceObject(modules[i].FileName);
            if (modules[i].BaseName)
                PhDereferenceObject(modules[i].BaseName);
        }
        PhFree(modules);
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessModules] EXCEPTION 0x%08X in outer try block", exceptionCode);
        PluginLogWrite(debugMsg);
        // Return empty array on exception
        if (resultArray)
        {
            PhFreeJsonObject(resultArray);
            resultArray = PhCreateJsonArray();
        }
        if (processHandle)
            NtClose(processHandle);
        if (modules)
        {
            for (i = 0; i < moduleCount; i++)
            {
                if (modules[i].FileName)
                    PhDereferenceObject(modules[i].FileName);
                if (modules[i].BaseName)
                    PhDereferenceObject(modules[i].BaseName);
            }
            PhFree(modules);
        }
    }

    SIZE_T arrayLength = json_object_array_length(resultArray);
    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessModules] returning array with %zu items", arrayLength);
    PluginLogWrite(debugMsg);
    PluginLogWrite("[HandleGetProcessModules] returning result");
    return resultArray;
}

// Handler for get_process_memory_regions method - returns array or summary of memory regions for a specific process
PVOID HandleGetProcessMemoryRegions(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    NTSTATUS status;
    PH_MEMORY_ITEM_LIST memoryItemList;
    PLIST_ENTRY listEntry;
    MCP_MEMORY_FILTER filter;
    ULONG page = 1;
    ULONG pageSize = 100;
    BOOLEAN summary = FALSE;
    BOOLEAN condensedFormat = FALSE;
    PPH_STRING formatString = NULL;
    PVOID resultObject = NULL;
    PVOID regionsArray = NULL;
    ULONGLONG totalFilteredCount = 0;
    ULONGLONG filteredIndex = 0;
    ULONGLONG skipCount = 0;
    ULONGLONG takeCount = 0;
    ULONG outputCount = 0;
    CHAR debugMsg[512];
    PPH_LIST protectionCounts = NULL;
    PPH_LIST stateCounts = NULL;
    PPH_LIST typeCounts = NULL;
    ULONGLONG totalSize = 0;
    ULONGLONG totalWorkingSet = 0;

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetProcessMemoryRegions] called");

    memset(&memoryItemList, 0, sizeof(memoryItemList));
    memset(&filter, 0, sizeof(filter));

    if (Params)
    {
        targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));

        {
            PVOID pageObj = PhGetJsonObject(Params, "page");
            if (pageObj)
            {
                ULONGLONG pageValue = PluginGetJsonUInt64Object(pageObj);
                if (pageValue >= 1 && pageValue <= 10000)
                    page = (ULONG)pageValue;
            }

            PVOID pageSizeObj = PhGetJsonObject(Params, "pageSize");
            if (pageSizeObj)
            {
                ULONGLONG pageSizeValue = PluginGetJsonUInt64Object(pageSizeObj);
                if (pageSizeValue >= 1 && pageSizeValue <= 1000)
                    pageSize = (ULONG)pageSizeValue;
            }

            PVOID filtersObj = PhGetJsonObject(Params, "filters");
            if (filtersObj)
            {
                status = McpParseMemoryFilterJson(filtersObj, &filter);
                if (!NT_SUCCESS(status))
                {
                    PluginLogWrite("[HandleGetProcessMemoryRegions] failed to parse filters");
                    McpFreeMemoryFilter(&filter);
                    resultObject = PhCreateJsonObject();
                    if (resultObject)
                        PhAddJsonObject(resultObject, "error", "Invalid filters");
                    return resultObject;
                }
            }

            PVOID formatObj = PhGetJsonObject(Params, "format");
            if (formatObj)
            {
                formatString = PluginGetJsonObjectString(formatObj);
                if (formatString)
                {
                    if (PhEqualString2(formatString, L"condensed", TRUE))
                        condensedFormat = TRUE;
                    PhDereferenceObject(formatString);
                    formatString = NULL;
                }
            }

            summary = PhGetJsonObjectBool(Params, "summary");
        }
    }

    if (!targetProcessId)
    {
        PluginLogWrite("[HandleGetProcessMemoryRegions] missing or invalid processId parameter");
        resultObject = PhCreateJsonObject();
        if (resultObject)
            PhAddJsonObject(resultObject, "error", "Missing or invalid processId");
        McpFreeMemoryFilter(&filter);
        return resultObject;
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessMemoryRegions] processId=%lu page=%lu pageSize=%lu summary=%s condensed=%s",
        HandleToUlong(targetProcessId), page, pageSize, summary ? "true" : "false", condensedFormat ? "true" : "false");
    PluginLogWrite(debugMsg);

    if (summary)
    {
        protectionCounts = PhCreateList(4);
        stateCounts = PhCreateList(4);
        typeCounts = PhCreateList(4);
    }

    __try
    {
        status = PhQueryMemoryItemList(
            targetProcessId,
            PH_QUERY_MEMORY_REGION_TYPE | PH_QUERY_MEMORY_WS_COUNTERS,
            &memoryItemList
            );

        if (!NT_SUCCESS(status))
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessMemoryRegions] PhQueryMemoryItemList failed (0x%08X)", (ULONG)status);
            PluginLogWrite(debugMsg);
            resultObject = PhCreateJsonObject();
            if (resultObject)
                PhAddJsonObject(resultObject, "error", "Unable to enumerate memory regions");
            McpFreeMemoryFilter(&filter);
            return resultObject;
        }

        // First pass: count filtered regions (and build summary distribution if requested)
        listEntry = memoryItemList.ListHead.Flink;
        while (listEntry != &memoryItemList.ListHead)
        {
            PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);

            if (McpMemoryItemMatchesFilter(memoryItem, &filter))
            {
                totalFilteredCount++;
                if (summary)
                {
                    totalSize += memoryItem->RegionSize;
                    totalWorkingSet += memoryItem->TotalWorkingSetPages * PAGE_SIZE;
                    McpIncrementValueCountList(protectionCounts, memoryItem->Protect);
                    McpIncrementValueCountList(stateCounts, memoryItem->State);
                    McpIncrementValueCountList(typeCounts, memoryItem->Type);
                }
            }

            listEntry = listEntry->Flink;
        }

        if (summary)
        {
            PVOID protectionDist = McpValueCountListToJson(protectionCounts);
            PVOID stateDist = McpValueCountListToJson(stateCounts);
            PVOID typeDist = McpValueCountListToJson(typeCounts);

            resultObject = PhCreateJsonObject();
            if (!resultObject || !protectionDist || !stateDist || !typeDist)
            {
                if (resultObject)
                    PhFreeJsonObject(resultObject);
                if (protectionDist)
                    PhFreeJsonObject(protectionDist);
                if (stateDist)
                    PhFreeJsonObject(stateDist);
                if (typeDist)
                    PhFreeJsonObject(typeDist);
                resultObject = PhCreateJsonObject();
                if (resultObject)
                    PhAddJsonObject(resultObject, "error", "Failed to build summary");
            }
            else
            {
                PhAddJsonObjectUInt64(resultObject, "totalRegions", totalFilteredCount);
                PhAddJsonObjectUInt64(resultObject, "sampledRegions", totalFilteredCount);
                PhAddJsonObjectUInt64(resultObject, "totalSize", totalSize);
                PhAddJsonObjectUInt64(resultObject, "totalWorkingSetSize", totalWorkingSet);
                PhAddJsonObjectValue(resultObject, "protectionDistribution", protectionDist);
                PhAddJsonObjectValue(resultObject, "stateDistribution", stateDist);
                PhAddJsonObjectValue(resultObject, "typeDistribution", typeDist);
            }

            PhDeleteMemoryItemList(&memoryItemList);
            McpFreeMemoryFilter(&filter);
            McpFreeValueCountList(protectionCounts);
            McpFreeValueCountList(stateCounts);
            McpFreeValueCountList(typeCounts);
            PluginLogWrite("[HandleGetProcessMemoryRegions] returning summary result");
            return resultObject;
        }

        // Pagination calculations
        skipCount = (ULONGLONG)(page - 1) * (ULONGLONG)pageSize;
        takeCount = (ULONGLONG)pageSize;
        if (skipCount >= totalFilteredCount)
        {
            takeCount = 0;
        }
        else if (skipCount + takeCount > totalFilteredCount)
        {
            takeCount = totalFilteredCount - skipCount;
        }

        resultObject = PhCreateJsonObject();
        regionsArray = PhCreateJsonArray();
        if (!resultObject || !regionsArray)
        {
            if (resultObject)
                PhFreeJsonObject(resultObject);
            if (regionsArray)
                PhFreeJsonObject(regionsArray);
            resultObject = PhCreateJsonObject();
            if (resultObject)
                PhAddJsonObject(resultObject, "error", "Out of memory");
            PhDeleteMemoryItemList(&memoryItemList);
            McpFreeMemoryFilter(&filter);
            return resultObject;
        }

        PhAddJsonObjectUInt64(resultObject, "page", page);
        PhAddJsonObjectUInt64(resultObject, "pageSize", pageSize);
        PhAddJsonObjectUInt64(resultObject, "totalCount", totalFilteredCount);

        // Second pass: collect paginated regions
        filteredIndex = 0;
        outputCount = 0;
        listEntry = memoryItemList.ListHead.Flink;
        while (listEntry != &memoryItemList.ListHead && outputCount < takeCount)
        {
            PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);

            if (McpMemoryItemMatchesFilter(memoryItem, &filter))
            {
                if (filteredIndex >= skipCount && outputCount < takeCount)
                {
                    PVOID regionObject = PhCreateJsonObject();
                    PPH_STRING baseAddressString = NULL;

                    if (!regionObject)
                        break;

                    if (memoryItem->BaseAddress)
                    {
                        baseAddressString = McpFormatPointer(memoryItem->BaseAddress);
                        if (baseAddressString)
                        {
                            McpAddUtf16JsonField(regionObject, "baseAddress", baseAddressString);
                            PhDereferenceObject(baseAddressString);
                            baseAddressString = NULL;
                        }
                        else
                        {
                            PhAddJsonObject(regionObject, "baseAddress", "");
                        }
                    }
                    else
                    {
                        PhAddJsonObject(regionObject, "baseAddress", "");
                    }

                    PhAddJsonObjectUInt64(regionObject, "size", memoryItem->RegionSize);
                    PhAddJsonObjectUInt64(regionObject, "protection", memoryItem->Protect);
                    PhAddJsonObjectUInt64(regionObject, "state", memoryItem->State);

                    if (!condensedFormat)
                    {
                        PhAddJsonObjectUInt64(regionObject, "type", memoryItem->Type);
                        PhAddJsonObjectUInt64(regionObject, "workingSetSize", memoryItem->TotalWorkingSetPages * PAGE_SIZE);
                    }

                    PhAddJsonArrayObject(regionsArray, regionObject);
                    outputCount++;
                }

                filteredIndex++;
            }

            listEntry = listEntry->Flink;
        }

        PhAddJsonObjectUInt64(resultObject, "count", outputCount);
        PhAddJsonObjectValue(resultObject, "regions", regionsArray);

        PhDeleteMemoryItemList(&memoryItemList);
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessMemoryRegions] caught exception 0x%08X", exceptionCode);
        PluginLogWrite(debugMsg);
        if (memoryItemList.ListHead.Flink)
            PhDeleteMemoryItemList(&memoryItemList);
        if (resultObject)
        {
            PhFreeJsonObject(resultObject);
            resultObject = NULL;
        }
        if (regionsArray)
        {
            PhFreeJsonObject(regionsArray);
            regionsArray = NULL;
        }
        resultObject = PhCreateJsonObject();
        if (resultObject)
            PhAddJsonObject(resultObject, "error", "Exception while enumerating memory regions");
    }

    McpFreeMemoryFilter(&filter);
    McpFreeValueCountList(protectionCounts);
    McpFreeValueCountList(stateCounts);
    McpFreeValueCountList(typeCounts);

    if (!resultObject)
        resultObject = PhCreateJsonObject();

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessMemoryRegions] returning result (count=%lu total=%llu)", outputCount, totalFilteredCount);
    PluginLogWrite(debugMsg);

    return resultObject;
}
