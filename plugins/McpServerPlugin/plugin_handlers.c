/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <phdk.h>
#include <json.h>
#include <hndlinfo.h>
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
                PhFree(processItems);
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
            PhFree(processItems);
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
                PhFree(processItems);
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
            PhFree(processItems);
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        // Return error object on exception
        PhFreeJsonObject(resultObject);
        resultObject = PhCreateJsonObject();
        PhAddJsonObject(resultObject, "error", "Exception occurred");
        if (processItems)
            PhFree(processItems);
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
