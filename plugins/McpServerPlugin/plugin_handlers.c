/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <phdk.h>
#include <phnet.h>
#include <json.h>
#include <kphuser.h>
#include <mapimg.h>
#include <symprv.h>

// Forward declarations for network connection enumeration (System Informer SDK)
// Using forward declarations to avoid conflict with PH_NETWORK_ITEM in phapppub.h
#define PH_NETWORK_OWNER_INFO_SIZE 16
typedef struct _PH_NETWORK_CONNECTION
{
    ULONG ProtocolType;
    PH_IP_ENDPOINT LocalEndpoint;
    PH_IP_ENDPOINT RemoteEndpoint;
    MIB_TCP_STATE State;
    HANDLE ProcessId;
    LARGE_INTEGER CreateTime;
    ULONGLONG OwnerInfo[PH_NETWORK_OWNER_INFO_SIZE];
    ULONG LocalScopeId;
    ULONG RemoteScopeId;
} PH_NETWORK_CONNECTION, *PPH_NETWORK_CONNECTION;

BOOLEAN PhGetNetworkConnections(
    _Out_ PPH_NETWORK_CONNECTION *Connections,
    _Out_ PULONG NumberOfConnections
    );

BOOLEAN PhPrivilegeCheck(
    _In_ HANDLE TokenHandle,
    _In_ ULONG Privilege
    );
#include <hndlinfo.h>
#include <timezoneapi.h>
#include <errno.h>
#include "../../tools/thirdparty/jsonc/json_object.h"
#include "plugin_handlers.h"

// Local copies of configuration and enum name tables required by this plugin.
// These prevent unresolved externals when linking against the CMake-based build,
// while runtime Windows version checks use PhWindowsVersion (SDK callback).
ULONG WindowsVersion = WINDOWS_ANCIENT;

CONST PH_STRINGREF PhKThreadStateNames[] =
{
    PH_STRINGREF_INIT(L"Initialized"),
    PH_STRINGREF_INIT(L"Ready"),
    PH_STRINGREF_INIT(L"Running"),
    PH_STRINGREF_INIT(L"Standby"),
    PH_STRINGREF_INIT(L"Terminated"),
    PH_STRINGREF_INIT(L"Waiting"),
    PH_STRINGREF_INIT(L"Transition"),
    PH_STRINGREF_INIT(L"DeferredReady"),
    PH_STRINGREF_INIT(L"GateWait"),
    PH_STRINGREF_INIT(L"WaitingForProcessInSwap"),
};

CONST PH_STRINGREF PhKWaitReasonNames[] =
{
    PH_STRINGREF_INIT(L"Executive"),
    PH_STRINGREF_INIT(L"FreePage"),
    PH_STRINGREF_INIT(L"PageIn"),
    PH_STRINGREF_INIT(L"PoolAllocation"),
    PH_STRINGREF_INIT(L"DelayExecution"),
    PH_STRINGREF_INIT(L"Suspended"),
    PH_STRINGREF_INIT(L"UserRequest"),
    PH_STRINGREF_INIT(L"WrExecutive"),
    PH_STRINGREF_INIT(L"WrFreePage"),
    PH_STRINGREF_INIT(L"WrPageIn"),
    PH_STRINGREF_INIT(L"WrPoolAllocation"),
    PH_STRINGREF_INIT(L"WrDelayExecution"),
    PH_STRINGREF_INIT(L"WrSuspended"),
    PH_STRINGREF_INIT(L"WrUserRequest"),
    PH_STRINGREF_INIT(L"WrEventPair"),
    PH_STRINGREF_INIT(L"WrQueue"),
    PH_STRINGREF_INIT(L"WrLpcReceive"),
    PH_STRINGREF_INIT(L"WrLpcReply"),
    PH_STRINGREF_INIT(L"WrVirtualMemory"),
    PH_STRINGREF_INIT(L"WrPageOut"),
    PH_STRINGREF_INIT(L"WrRendezvous"),
    PH_STRINGREF_INIT(L"WrKeyedEvent"),
    PH_STRINGREF_INIT(L"WrTerminated"),
    PH_STRINGREF_INIT(L"WrProcessInSwap"),
    PH_STRINGREF_INIT(L"WrCpuRateControl"),
    PH_STRINGREF_INIT(L"WrCalloutStack"),
    PH_STRINGREF_INIT(L"WrKernel"),
    PH_STRINGREF_INIT(L"WrResource"),
    PH_STRINGREF_INIT(L"WrPushLock"),
    PH_STRINGREF_INIT(L"WrMutex"),
    PH_STRINGREF_INIT(L"WrQuantumEnd"),
    PH_STRINGREF_INIT(L"WrDispatchInt"),
    PH_STRINGREF_INIT(L"WrPreempted"),
    PH_STRINGREF_INIT(L"WrYieldExecution"),
    PH_STRINGREF_INIT(L"WrFastMutex"),
    PH_STRINGREF_INIT(L"WrGuardedMutex"),
    PH_STRINGREF_INIT(L"WrRundown"),
    PH_STRINGREF_INIT(L"WrAlertByThreadId"),
    PH_STRINGREF_INIT(L"WrDeferredPreempt"),
    PH_STRINGREF_INIT(L"WrPhysicalFault"),
    PH_STRINGREF_INIT(L"WrIoRing"),
    PH_STRINGREF_INIT(L"WrMdlCache"),
    PH_STRINGREF_INIT(L"WrRcu"),
};

// Helper: Map thread state and wait reason codes to human-readable names.
static PPH_STRING McpGetThreadStateString(
    _In_ ULONG ThreadState
    )
{
    static const PCWSTR threadStateNames[] =
    {
        L"Initialized",
        L"Ready",
        L"Running",
        L"Standby",
        L"Terminated",
        L"Waiting",
        L"Transition",
        L"DeferredReady",
        L"GateWait",
        L"WaitingForProcessInSwap"
    };

    if (ThreadState >= ARRAYSIZE(threadStateNames))
        return NULL;

    return PhCreateString(threadStateNames[ThreadState]);
}

static PPH_STRING McpGetWaitReasonString(
    _In_ ULONG WaitReason
    )
{
    static const PCWSTR waitReasonNames[] =
    {
        L"Executive",
        L"FreePage",
        L"PageIn",
        L"PoolAllocation",
        L"DelayExecution",
        L"Suspended",
        L"UserRequest",
        L"WrExecutive",
        L"WrFreePage",
        L"WrPageIn",
        L"WrPoolAllocation",
        L"WrDelayExecution",
        L"WrSuspended",
        L"WrUserRequest",
        L"WrEventPair",
        L"WrQueue",
        L"WrLpcReceive",
        L"WrLpcReply",
        L"WrVirtualMemory",
        L"WrPageOut",
        L"WrRendezvous",
        L"WrKeyedEvent",
        L"WrTerminated",
        L"WrProcessInSwap",
        L"WrCpuRateControl",
        L"WrCalloutStack",
        L"WrKernel",
        L"WrResource",
        L"WrPushLock",
        L"WrMutex",
        L"WrQuantumEnd",
        L"WrDispatchInt",
        L"WrPreempted",
        L"WrYieldExecution",
        L"WrFastMutex",
        L"WrGuardedMutex",
        L"WrRundown",
        L"WrAlertByThreadId",
        L"WrDeferredPreempt",
        L"WrPhysicalFault",
        L"WrIoRing",
        L"WrMdlCache",
        L"WrRcu"
    };

    if (WaitReason >= ARRAYSIZE(waitReasonNames))
        return NULL;

    return PhCreateString(waitReasonNames[WaitReason]);
}

// Type definitions for handlers (matching tools/McpServer/mcp_process_api.h)
typedef struct _MCP_PROCESS_INFO
{
    HANDLE ProcessId;
    HANDLE ParentProcessId;
    PPH_STRING ProcessName;
    PPH_STRING FileName;
    PPH_STRING CommandLine;
    ULONG SessionId;
    LARGE_INTEGER CreateTime;
    PPH_STRING UserName;
    BOOLEAN IsElevated;
    BOOLEAN IsDotNet;
    BOOLEAN IsWow64;
    BOOLEAN IsProtected;
    ULONG PriorityClass;
    FLOAT CpuUsage;
    ULONGLONG WorkingSetSize;
    ULONGLONG PrivateBytes;
    ULONG NumberOfThreads;
    ULONG NumberOfHandles;
    ULONGLONG PeakWorkingSetSize;
    ULONGLONG PeakVirtualSize;
    ULONGLONG PeakPageFileUsage;
    ULONGLONG PageFaultCount;
    ULONGLONG VirtualSize;
    ULONGLONG PageFileUsage;
    ULONGLONG ReadOperationCount;
    ULONGLONG WriteOperationCount;
    ULONGLONG ReadTransferCount;
    ULONGLONG WriteTransferCount;
    PPH_STRING* Environment;
    ULONG EnvironmentCount;
} MCP_PROCESS_INFO, *PMCP_PROCESS_INFO;

typedef struct _MCP_PROCESS_EVENT_INFO
{
    PPH_STRING EventType; // "create" or "exit"
    HANDLE ProcessId;
    PPH_STRING ProcessName;
    HANDLE ParentProcessId;
    LARGE_INTEGER CreateTime;
} MCP_PROCESS_EVENT_INFO, *PMCP_PROCESS_EVENT_INFO;

typedef struct _MCP_PROCESS_LIST
{
    PMCP_PROCESS_INFO Processes;
    ULONG Count;
} MCP_PROCESS_LIST, *PMCP_PROCESS_LIST;

typedef struct _MCP_PROCESS_EVENT_LIST
{
    PMCP_PROCESS_EVENT_INFO Events;
    ULONG Count;
    ULONG Capacity;
} MCP_PROCESS_EVENT_LIST, *PMCP_PROCESS_EVENT_LIST;

typedef struct _PLUGIN_PROCESS_EVENT_CACHE
{
    MCP_PROCESS_LIST Snapshot;
    BOOLEAN HasSnapshot;
    SRWLOCK Lock;
} PLUGIN_PROCESS_EVENT_CACHE, *PPLUGIN_PROCESS_EVENT_CACHE;

#define MCP_MONITOR_DEFAULT_DURATION_SECONDS 60
#define MCP_MONITOR_MAX_DURATION_SECONDS 3600
#define MCP_MONITOR_SLEEP_INTERVAL_MS 1000
#define MCP_MONITOR_INITIAL_EVENT_CAPACITY 32

#define MCP_EVENT_TYPE_CREATE L"create"
#define MCP_EVENT_TYPE_EXIT   L"exit"

#define MCP_PLUGIN_ERROR_KEY "__plugin_error"

static PLUGIN_PROCESS_EVENT_CACHE PluginProcessEventCache =
{
    { NULL, 0 },
    FALSE,
    SRWLOCK_INIT
};

static NTSTATUS PluginCaptureProcessSnapshot(
    _Out_ PMCP_PROCESS_LIST Snapshot
    )
{
    PVOID processes = NULL;
    PSYSTEM_PROCESS_INFORMATION processInfo;
    ULONG processCount = 0;
    ULONG index = 0;
    NTSTATUS status;

    if (!Snapshot)
        return STATUS_INVALID_PARAMETER;

    memset(Snapshot, 0, sizeof(MCP_PROCESS_LIST));

    status = PhEnumProcesses(&processes);
    if (!NT_SUCCESS(status))
        return status;

    processInfo = PH_FIRST_PROCESS(processes);
    while (processInfo)
    {
        processCount++;
        processInfo = PH_NEXT_PROCESS(processInfo);
    }

    if (processCount == 0)
    {
        PhFree(processes);
        return STATUS_SUCCESS;
    }

    Snapshot->Processes = PhAllocate(processCount * sizeof(MCP_PROCESS_INFO));
    if (!Snapshot->Processes)
    {
        PhFree(processes);
        return STATUS_NO_MEMORY;
    }

    memset(Snapshot->Processes, 0, processCount * sizeof(MCP_PROCESS_INFO));
    Snapshot->Count = processCount;

    processInfo = PH_FIRST_PROCESS(processes);
    while (processInfo && index < processCount)
    {
        PMCP_PROCESS_INFO info = &Snapshot->Processes[index];

        info->ProcessId = processInfo->UniqueProcessId;
        info->ParentProcessId = processInfo->InheritedFromUniqueProcessId;
        info->SessionId = processInfo->SessionId;
        info->CreateTime = processInfo->CreateTime;

        if (processInfo->ImageName.Buffer && processInfo->ImageName.Length > 0)
        {
            info->ProcessName = PhCreateStringFromUnicodeString(&processInfo->ImageName);
        }

        index++;
        processInfo = PH_NEXT_PROCESS(processInfo);
    }

    PhFree(processes);
    return STATUS_SUCCESS;
}

static VOID PluginFreeProcessSnapshot(
    _Inout_ PMCP_PROCESS_LIST Snapshot
    )
{
    ULONG i;

    if (!Snapshot)
        return;

    if (Snapshot->Processes)
    {
        for (i = 0; i < Snapshot->Count; i++)
        {
            if (Snapshot->Processes[i].ProcessName)
                PhDereferenceObject(Snapshot->Processes[i].ProcessName);
        }
        PhFree(Snapshot->Processes);
    }

    Snapshot->Processes = NULL;
    Snapshot->Count = 0;
}

static PMCP_PROCESS_INFO PluginFindProcessInfo(
    _In_ PMCP_PROCESS_LIST Snapshot,
    _In_ HANDLE ProcessId
    )
{
    ULONG i;

    if (!Snapshot || !Snapshot->Processes)
        return NULL;

    for (i = 0; i < Snapshot->Count; i++)
    {
        if (Snapshot->Processes[i].ProcessId == ProcessId)
            return &Snapshot->Processes[i];
    }

    return NULL;
}

static BOOLEAN PluginProcessMatchesFilters(
    _In_ PMCP_PROCESS_INFO ProcessInfo,
    _In_opt_ PPH_STRING NameFilter,
    _In_ BOOLEAN HasSessionFilter,
    _In_ ULONG SessionFilter
    )
{
    if (NameFilter)
    {
        if (!ProcessInfo->ProcessName)
            return FALSE;

        if (PhFindStringInStringRef(&ProcessInfo->ProcessName->sr, &NameFilter->sr, TRUE) == SIZE_MAX)
            return FALSE;
    }

    if (HasSessionFilter && ProcessInfo->SessionId != SessionFilter)
        return FALSE;

    return TRUE;
}

static BOOLEAN PluginEnsureEventCapacity(
    _Inout_ PMCP_PROCESS_EVENT_INFO* Events,
    _Inout_ PULONG Capacity,
    _In_ ULONG EventCount
    )
{
    PMCP_PROCESS_EVENT_INFO newBuffer;
    ULONG newCapacity;

    if (EventCount < *Capacity)
        return TRUE;

    newCapacity = (*Capacity == 0) ? MCP_MONITOR_INITIAL_EVENT_CAPACITY : (*Capacity * 2);
    if (*Events)
        newBuffer = PhReAllocate(*Events, newCapacity * sizeof(MCP_PROCESS_EVENT_INFO));
    else
        newBuffer = PhAllocate(newCapacity * sizeof(MCP_PROCESS_EVENT_INFO));
    if (!newBuffer)
        return FALSE;

    memset(&newBuffer[*Capacity], 0, (newCapacity - *Capacity) * sizeof(MCP_PROCESS_EVENT_INFO));
    *Events = newBuffer;
    *Capacity = newCapacity;
    return TRUE;
}

static BOOLEAN PluginAppendProcessEvent(
    _Inout_ PMCP_PROCESS_EVENT_INFO* Events,
    _Inout_ PULONG Capacity,
    _Inout_ PULONG EventCount,
    _In_ PCWSTR EventType,
    _In_ PMCP_PROCESS_INFO SourceInfo
    )
{
    PMCP_PROCESS_EVENT_INFO eventEntry;
    PPH_STRING eventTypeString;

    if (!PluginEnsureEventCapacity(Events, Capacity, *EventCount))
        return FALSE;

    eventEntry = &(*Events)[*EventCount];
    memset(eventEntry, 0, sizeof(MCP_PROCESS_EVENT_INFO));

    eventTypeString = PhCreateString(EventType);
    if (!eventTypeString)
        return FALSE;

    eventEntry->EventType = eventTypeString;
    eventEntry->ProcessId = SourceInfo->ProcessId;
    if (SourceInfo->ProcessName)
    {
        PhReferenceObject(SourceInfo->ProcessName);
        eventEntry->ProcessName = SourceInfo->ProcessName;
    }
    eventEntry->ParentProcessId = SourceInfo->ParentProcessId;
    eventEntry->CreateTime = SourceInfo->CreateTime;

    (*EventCount)++;
    return TRUE;
}

static BOOLEAN PluginTakeCachedProcessSnapshot(
    _Out_ PMCP_PROCESS_LIST Snapshot
    )
{
    BOOLEAN hasSnapshot = FALSE;

    if (!Snapshot)
        return FALSE;

    memset(Snapshot, 0, sizeof(MCP_PROCESS_LIST));

    AcquireSRWLockExclusive(&PluginProcessEventCache.Lock);
    if (PluginProcessEventCache.HasSnapshot && PluginProcessEventCache.Snapshot.Processes)
    {
        *Snapshot = PluginProcessEventCache.Snapshot;
        PluginProcessEventCache.Snapshot.Processes = NULL;
        PluginProcessEventCache.Snapshot.Count = 0;
        PluginProcessEventCache.HasSnapshot = FALSE;
        hasSnapshot = TRUE;
    }
    ReleaseSRWLockExclusive(&PluginProcessEventCache.Lock);

    return hasSnapshot;
}

static VOID PluginStoreProcessSnapshotInCache(
    _Inout_ PMCP_PROCESS_LIST Snapshot
    )
{
    if (!Snapshot)
        return;

    AcquireSRWLockExclusive(&PluginProcessEventCache.Lock);
    if (PluginProcessEventCache.HasSnapshot && PluginProcessEventCache.Snapshot.Processes)
    {
        PluginFreeProcessSnapshot(&PluginProcessEventCache.Snapshot);
    }

    PluginProcessEventCache.Snapshot = *Snapshot;
    PluginProcessEventCache.HasSnapshot = Snapshot->Processes != NULL;
    Snapshot->Processes = NULL;
    Snapshot->Count = 0;
    ReleaseSRWLockExclusive(&PluginProcessEventCache.Lock);
}

static BOOLEAN PluginRecordCreateEvents(
    _In_opt_ PMCP_PROCESS_LIST PreviousSnapshot,
    _In_ PMCP_PROCESS_LIST CurrentSnapshot,
    _In_ BOOLEAN WantCreate,
    _In_opt_ PPH_STRING NameFilter,
    _In_ BOOLEAN HasSessionFilter,
    _In_ ULONG SessionFilter,
    _Inout_ PMCP_PROCESS_EVENT_INFO* Events,
    _Inout_ PULONG EventCapacity,
    _Inout_ PULONG EventCount
    )
{
    ULONG i;

    if (!WantCreate || !CurrentSnapshot || CurrentSnapshot->Count == 0)
        return TRUE;

    for (i = 0; i < CurrentSnapshot->Count; i++)
    {
        PMCP_PROCESS_INFO currentInfo = &CurrentSnapshot->Processes[i];

        if (PreviousSnapshot && PluginFindProcessInfo(PreviousSnapshot, currentInfo->ProcessId))
            continue;

        if (!PluginProcessMatchesFilters(currentInfo, NameFilter, HasSessionFilter, SessionFilter))
            continue;

        if (!PluginAppendProcessEvent(
            Events,
            EventCapacity,
            EventCount,
            MCP_EVENT_TYPE_CREATE,
            currentInfo))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static BOOLEAN PluginRecordExitEvents(
    _In_opt_ PMCP_PROCESS_LIST PreviousSnapshot,
    _In_ PMCP_PROCESS_LIST CurrentSnapshot,
    _In_ BOOLEAN WantExit,
    _In_opt_ PPH_STRING NameFilter,
    _In_ BOOLEAN HasSessionFilter,
    _In_ ULONG SessionFilter,
    _Inout_ PMCP_PROCESS_EVENT_INFO* Events,
    _Inout_ PULONG EventCapacity,
    _Inout_ PULONG EventCount
    )
{
    ULONG i;

    if (!WantExit || !PreviousSnapshot || PreviousSnapshot->Count == 0)
        return TRUE;

    for (i = 0; i < PreviousSnapshot->Count; i++)
    {
        PMCP_PROCESS_INFO previousInfo = &PreviousSnapshot->Processes[i];

        if (PluginFindProcessInfo(CurrentSnapshot, previousInfo->ProcessId))
            continue;

        if (!PluginProcessMatchesFilters(previousInfo, NameFilter, HasSessionFilter, SessionFilter))
            continue;

        if (!PluginAppendProcessEvent(
            Events,
            EventCapacity,
            EventCount,
            MCP_EVENT_TYPE_EXIT,
            previousInfo))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static BOOLEAN PluginCompareSnapshots(
    _In_opt_ PMCP_PROCESS_LIST PreviousSnapshot,
    _In_ PMCP_PROCESS_LIST CurrentSnapshot,
    _In_ BOOLEAN WantCreate,
    _In_ BOOLEAN WantExit,
    _In_opt_ PPH_STRING NameFilter,
    _In_ BOOLEAN HasSessionFilter,
    _In_ ULONG SessionFilter,
    _Inout_ PMCP_PROCESS_EVENT_INFO* Events,
    _Inout_ PULONG EventCapacity,
    _Inout_ PULONG EventCount
    )
{
    if (!PluginRecordCreateEvents(
        PreviousSnapshot,
        CurrentSnapshot,
        WantCreate,
        NameFilter,
        HasSessionFilter,
        SessionFilter,
        Events,
        EventCapacity,
        EventCount))
    {
        return FALSE;
    }

    if (!PluginRecordExitEvents(
        PreviousSnapshot,
        CurrentSnapshot,
        WantExit,
        NameFilter,
        HasSessionFilter,
        SessionFilter,
        Events,
        EventCapacity,
        EventCount))
    {
        return FALSE;
    }

    return TRUE;
}

static PVOID PluginCreateErrorResult(
    _In_ LONG Code,
    _In_ PCSTR Message
    )
{
    PVOID wrapper = NULL;
    PVOID errorObject = NULL;

    wrapper = PhCreateJsonObject();
    errorObject = PhCreateJsonObject();
    if (!wrapper || !errorObject)
    {
        if (wrapper)
            PhFreeJsonObject(wrapper);
        if (errorObject)
            PhFreeJsonObject(errorObject);
        return NULL;
    }

    PhAddJsonObjectInt64(errorObject, "code", Code);
    PhAddJsonObject(errorObject, "message", Message);
    PhAddJsonObjectValue(wrapper, MCP_PLUGIN_ERROR_KEY, errorObject);
    return wrapper;
}

// File-based debug logging for plugin
static HANDLE PluginLogHandle = INVALID_HANDLE_VALUE;
static SRWLOCK PluginLogLock = SRWLOCK_INIT;
static ULONG PluginFileObjectTypeIndex = ULONG_MAX;
static PH_INITONCE PluginFileObjectTypeInitOnce = PH_INITONCE_INIT;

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

static ULONG PluginGetFileObjectTypeIndex(
    VOID
    )
{
    if (PhBeginInitOnce(&PluginFileObjectTypeInitOnce))
    {
        PluginFileObjectTypeIndex = PhGetObjectTypeNumberZ(L"File");
        PhEndInitOnce(&PluginFileObjectTypeInitOnce);
    }

    return PluginFileObjectTypeIndex;
}

// Handler for get_process_list - returns array of process items
// Uses PhEnumProcessItems() exclusively via the System Informer provider surface
PVOID HandleGetProcessList(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    ULONG i;
    NTSTATUS status;
    PVOID fallbackProcesses = NULL;
    PSYSTEM_PROCESS_INFORMATION systemProcess = NULL;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetProcessList] called");

    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        PluginLogWrite("[HandleGetProcessList] failed to allocate result array");
        return PluginCreateErrorResult(-32603, "Failed to allocate process list array");
    }

    __try
    {
        // Step 1: Try to enumerate processes using System Informer SDK (requires provider to be populated)
        PluginLogWrite("[HandleGetProcessList] calling PhEnumProcessItems");
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessList] PhEnumProcessItems returned %lu processes", numberOfProcessItems);
        PluginLogWrite(debugMsg);

        if (numberOfProcessItems == 0)
        {
            PluginLogWrite("[HandleGetProcessList] PhEnumProcessItems returned 0 processes; falling back to PhEnumProcesses");

            status = PhEnumProcesses(&fallbackProcesses);
            if (NT_SUCCESS(status) && fallbackProcesses)
            {
                systemProcess = PH_FIRST_PROCESS(fallbackProcesses);
                while (systemProcess)
                {
                    PVOID processObject = PhCreateJsonObject();
                    if (processObject)
                    {
                        PhAddJsonObjectUInt64(processObject, "processId", HandleToUlong(systemProcess->UniqueProcessId));
                        PhAddJsonObjectUInt64(processObject, "parentProcessId", HandleToUlong(systemProcess->InheritedFromUniqueProcessId));
                        PhAddJsonObjectUInt64(processObject, "sessionId", systemProcess->SessionId);
                        PhAddJsonObjectUInt64(processObject, "threadCount", systemProcess->NumberOfThreads);
                        PhAddJsonObjectInt64(processObject, "basePriority", systemProcess->BasePriority);
                        PhAddJsonObjectInt64(processObject, "kernelTime", systemProcess->KernelTime.QuadPart);
                        PhAddJsonObjectInt64(processObject, "userTime", systemProcess->UserTime.QuadPart);
                        PhAddJsonObjectUInt64(processObject, "createTime", systemProcess->CreateTime.QuadPart);
                        PhAddJsonObjectUInt64(processObject, "workingSetSize", systemProcess->WorkingSetSize);

                        if (systemProcess->ImageName.Buffer && systemProcess->ImageName.Length > 0)
                        {
                            PPH_BYTES utf8Name = PhConvertUtf16ToUtf8Ex(systemProcess->ImageName.Buffer, systemProcess->ImageName.Length);
                            if (utf8Name)
                            {
                                PhAddJsonObject2(processObject, "name", utf8Name->Buffer, utf8Name->Length);
                                PhDereferenceObject(utf8Name);
                            }
                            else
                            {
                                PhAddJsonObject(processObject, "name", "");
                            }
                        }
                        else
                        {
                            PhAddJsonObject(processObject, "name", "");
                        }

                        PhAddJsonArrayObject(resultArray, processObject);
                    }

                    systemProcess = PH_NEXT_PROCESS(systemProcess);
                }
            }
            else
            {
                PluginLogWrite("[HandleGetProcessList] fallback enumeration failed");
            }

            if (fallbackProcesses)
            {
                PhFree(fallbackProcesses);
                fallbackProcesses = NULL;
            }
        }
        else
        {
            // Step 2: Convert each process item to JSON (provider was populated)
            PluginLogWrite("[HandleGetProcessList] using PhEnumProcessItems results (provider populated)");
            for (i = 0; i < numberOfProcessItems; i++)
            {
                PPH_PROCESS_ITEM processItem = processItems[i];
                PVOID processObject = NULL;

                __try
                {
                    // Step 2.1: Create JSON object for this process
                    processObject = PhCreateJsonObject();

                    // Step 2.2: Add process fields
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

                    // Step 2.3: Add to result array
                    PhAddJsonArrayObject(resultArray, processObject);
                }
                __except(EXCEPTION_EXECUTE_HANDLER)
                {
                    // Skip this process on exception
                    if (processObject)
                        PhFreeJsonObject(processObject);
                }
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
        else
        {
            resultArray = PhCreateJsonArray();
        }

        if (!resultArray)
        {
            PluginLogWrite("[HandleGetProcessList] failed to allocate result array in exception handler");
            if (processItems)
            {
                PhDereferenceObjects(processItems, numberOfProcessItems);
                PhFree(processItems);
                processItems = NULL;
            }
            return PluginCreateErrorResult(-32603, "Failed to allocate process list array");
        }
        if (processItems)
        {
            PhDereferenceObjects(processItems, numberOfProcessItems);
            PhFree(processItems);
            processItems = NULL;
        }
    }

    if (processItems)
    {
        PhDereferenceObjects(processItems, numberOfProcessItems);
        PhFree(processItems);
        processItems = NULL;
    }

    if (fallbackProcesses)
    {
        PhFree(fallbackProcesses);
        fallbackProcesses = NULL;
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
        return PluginCreateErrorResult(-32602, "processId parameter required");
    }

    resultObject = PhCreateJsonObject();
    if (!resultObject)
        return PluginCreateErrorResult(-32603, "Out of memory");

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
            if (processItems)
            {
                PhDereferenceObjects(processItems, numberOfProcessItems);
                PhFree(processItems);
                processItems = NULL;
            }
            PhFreeJsonObject(resultObject);
            return PluginCreateErrorResult(-32602, "Process not found");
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
        PhFreeJsonObject(resultObject);
        resultObject = PluginCreateErrorResult(-32603, "Exception occurred while retrieving process details");
        PluginLogWrite("[HandleGetProcessDetails] exception - returning error");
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

_Function_class_(PH_ENUM_GENERIC_MODULES_CALLBACK)
static BOOLEAN NTAPI McpEnumGenericModuleCallback(
    _In_ PPH_MODULE_INFO Module,
    _In_opt_ PVOID Context
    );

// Memory usage information structures (for query_memory_usage)
typedef struct _MCP_MEMORY_REGION_USAGE_INFO
{
    PVOID BaseAddress;
    ULONGLONG Size;
    ULONG Type;
    ULONG Protection;
} MCP_MEMORY_REGION_USAGE_INFO, *PMCP_MEMORY_REGION_USAGE_INFO;

typedef struct _MCP_MEMORY_USAGE_INFO
{
    ULONGLONG WorkingSetSize;
    ULONGLONG PeakWorkingSetSize;
    ULONGLONG PrivatePages; // count
    ULONGLONG ShareablePages; // count
    ULONGLONG SharedPages; // count
    ULONGLONG PrivatePagesSize; // bytes
    ULONGLONG ShareablePagesSize; // bytes
    ULONGLONG SharedPagesSize; // bytes
    ULONGLONG PrivateCommitUsage;
    ULONGLONG SharedCommitUsage;
    PMCP_MEMORY_REGION_USAGE_INFO TopRegions; // NULL if not requested
    ULONG TopRegionCount;
} MCP_MEMORY_USAGE_INFO, *PMCP_MEMORY_USAGE_INFO;

// Helper: enumerate modules for a process using System Informer SDK only
static NTSTATUS PluginListModulesForProcess(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MODULE_INFO* Modules,
    _Out_ PULONG ModuleCount
    )
{
    HANDLE processHandle = NULL;
    ULONG localModuleCount = 0;
    ULONG moduleCapacity = 16;
    PMCP_MODULE_INFO localModules = NULL;
    NTSTATUS status;

    if (!Modules || !ModuleCount)
        return STATUS_INVALID_PARAMETER;

    *Modules = NULL;
    *ModuleCount = 0;

    // Step 1: Open process with required access rights.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        // Try with limited information access via System Informer SDK wrapper.
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
            ProcessId
            );
    }

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Allocate initial module array.
    localModules = PhAllocate(moduleCapacity * sizeof(MCP_MODULE_INFO));
    if (!localModules)
    {
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }

    // Step 3: Enumerate modules using PhEnumGenericModules (no raw Win32 calls).
    {
        MCP_ENUM_MODULE_CONTEXT enumContext;
        enumContext.Modules = localModules;
        enumContext.Count = &localModuleCount;
        enumContext.Capacity = &moduleCapacity;

        status = PhEnumGenericModules(
            ProcessId,
            processHandle,
            0, // Flags: 0 = modules only, no mapped files
            McpEnumGenericModuleCallback,
            &enumContext
            );

        // Update modules pointer in case callback reallocated the buffer.
        localModules = enumContext.Modules;
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status))
    {
        ULONG index;

        for (index = 0; index < localModuleCount; index++)
        {
            if (localModules[index].FileName)
                PhDereferenceObject(localModules[index].FileName);
            if (localModules[index].BaseName)
                PhDereferenceObject(localModules[index].BaseName);
        }

        PhFree(localModules);
        return status;
    }

    *Modules = localModules;
    *ModuleCount = localModuleCount;
    return STATUS_SUCCESS;
}

static VOID PluginFreeModuleArray(
    _In_reads_opt_(ModuleCount) PMCP_MODULE_INFO Modules,
    _In_ ULONG ModuleCount
    )
{
    ULONG index;

    if (!Modules)
        return;

    for (index = 0; index < ModuleCount; index++)
    {
        if (Modules[index].FileName)
            PhDereferenceObject(Modules[index].FileName);
        if (Modules[index].BaseName)
            PhDereferenceObject(Modules[index].BaseName);
    }

    PhFree(Modules);
}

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

typedef struct _PLUGIN_WINDOW_ENUM_CONTEXT
{
    HANDLE ProcessId;
    PVOID ResultArray;
    ULONG ZOrder;
} PLUGIN_WINDOW_ENUM_CONTEXT, *PPLUGIN_WINDOW_ENUM_CONTEXT;

typedef struct _PLUGIN_CHILD_ENUM_CONTEXT
{
    PVOID ChildArray;
} PLUGIN_CHILD_ENUM_CONTEXT, *PPLUGIN_CHILD_ENUM_CONTEXT;

static BOOLEAN NTAPI PluginEnumChildProc(
    _In_ HWND WindowHandle,
    _In_opt_ PVOID Context
    )
{
    PPLUGIN_CHILD_ENUM_CONTEXT childContext = (PPLUGIN_CHILD_ENUM_CONTEXT)Context;

    if (!childContext || !childContext->ChildArray)
        return TRUE;

    PVOID childValue = (PVOID)json_object_new_uint64((ULONGLONG)(ULONG_PTR)WindowHandle);
    if (childValue)
        PhAddJsonArrayObject(childContext->ChildArray, childValue);

    return TRUE;
}

static BOOLEAN NTAPI PluginEnumWindowProc(
    _In_ HWND WindowHandle,
    _In_opt_ PVOID Context
    )
{
    PPLUGIN_WINDOW_ENUM_CONTEXT context = (PPLUGIN_WINDOW_ENUM_CONTEXT)Context;
    CLIENT_ID clientId;
    PVOID windowJson = NULL;
    PPH_STRING windowTitle = NULL;
    PPH_STRING classNameString = NULL;
    PVOID childArray = NULL;
    PLUGIN_CHILD_ENUM_CONTEXT childContext;

    if (!context || !context->ResultArray)
        return TRUE;

    if (!NT_SUCCESS(PhGetWindowClientId(WindowHandle, &clientId)))
        return TRUE;

    if (clientId.UniqueProcess != context->ProcessId)
        return TRUE;

    windowJson = PhCreateJsonObject();
    if (!windowJson)
        return TRUE;

    PhAddJsonObjectUInt64(windowJson, "windowHandle", (ULONGLONG)(ULONG_PTR)WindowHandle);
    PhAddJsonObjectUInt64(windowJson, "processId", HandleToUlong(clientId.UniqueProcess));
    PhAddJsonObjectUInt64(windowJson, "threadId", HandleToUlong(clientId.UniqueThread));
    PhAddJsonObjectUInt64(windowJson, "style", (ULONG)PhGetWindowStyle(WindowHandle));
    PhAddJsonObjectUInt64(windowJson, "extendedStyle", (ULONG)PhGetWindowStyleEx(WindowHandle));
    PhAddJsonObjectUInt64(windowJson, "parentHandle", (ULONGLONG)(ULONG_PTR)GetAncestor(WindowHandle, GA_PARENT));
    PhAddJsonObjectUInt64(windowJson, "zOrder", context->ZOrder++);

    PhGetWindowTextEx(WindowHandle, PH_GET_WINDOW_TEXT_INTERNAL, &windowTitle);
    McpAddUtf16JsonField(windowJson, "title", windowTitle);
    if (windowTitle)
        PhDereferenceObject(windowTitle);

    {
        WCHAR classBuffer[256];
        if (GetClassName(WindowHandle, classBuffer, RTL_NUMBER_OF(classBuffer)) > 0)
            classNameString = PhCreateString(classBuffer);
        McpAddUtf16JsonField(windowJson, "className", classNameString);
        if (classNameString)
            PhDereferenceObject(classNameString);
    }

    childArray = PhCreateJsonArray();
    if (childArray)
    {
        childContext.ChildArray = childArray;
        PhEnumChildWindows(WindowHandle, 0, PluginEnumChildProc, &childContext);
        PhAddJsonObjectValue(windowJson, "childHandles", childArray);
    }
    else
    {
        PhAddJsonObject(windowJson, "childHandles", "[]");
    }

    PhAddJsonArrayObject(context->ResultArray, windowJson);
    return TRUE;
}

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

    {
        LONGLONG offsetInHundredNs = localFileTimeValue.QuadPart - utcFileTimeValue.QuadPart;

        if (offsetInHundredNs > 0)
            offsetMinutes = (offsetInHundredNs + 300000000LL) / 600000000LL;
        else if (offsetInHundredNs < 0)
            offsetMinutes = (offsetInHundredNs - 300000000LL) / 600000000LL;
        else
            offsetMinutes = 0;
    }

    absOffsetMinutes = (LONG)(offsetMinutes >= 0 ? offsetMinutes : -offsetMinutes);
    offsetHours = absOffsetMinutes / 60;
    offsetMinuteRemainder = absOffsetMinutes % 60;
    offsetSign = offsetMinutes >= 0 ? L'+' : L'-';

    if (swprintf_s(
        buffer,
        RTL_NUMBER_OF(buffer),
        L"%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d",
        localTime.wYear,
        localTime.wMonth,
        localTime.wDay,
        localTime.wHour,
        localTime.wMinute,
        localTime.wSecond,
        offsetSign,
        offsetHours,
        offsetMinuteRemainder) < 0)
    {
        return NULL;
    }

    return PhCreateString(buffer);
}

static PPH_STRING McpConvertIpEndpointToString(
    _In_ PPH_IP_ENDPOINT Endpoint,
    _In_ ULONG ScopeId
    )
{
    WCHAR addressString[80];
    ULONG addressStringLength;
    NTSTATUS status;

    if (Endpoint->Address.Type == PH_NETWORK_TYPE_IPV4)
    {
        addressStringLength = RTL_NUMBER_OF(addressString);
        status = PhIpv4AddressToString(
            &Endpoint->Address.InAddr,
            (USHORT)Endpoint->Port,
            addressString,
            &addressStringLength
            );
        if (NT_SUCCESS(status))
            return PhCreateStringEx(addressString, (addressStringLength - 1) * sizeof(WCHAR));
    }
    else if (Endpoint->Address.Type == PH_NETWORK_TYPE_IPV6)
    {
        addressStringLength = RTL_NUMBER_OF(addressString);
        status = PhIpv6AddressToString(
            &Endpoint->Address.In6Addr,
            ScopeId,
            (USHORT)Endpoint->Port,
            addressString,
            &addressStringLength
            );
        if (NT_SUCCESS(status))
            return PhCreateStringEx(addressString, (addressStringLength - 1) * sizeof(WCHAR));
    }

    return NULL;
}

static VOID McpAddIso8601JsonField(
    _In_ PVOID JsonObject,
    _In_ PCSTR Key,
    _In_opt_ PLARGE_INTEGER Time
    )
{
    PPH_STRING timeString;

    if (!Time || Time->QuadPart == 0)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return;
    }

    timeString = McpFormatIso8601Time(Time);
    if (timeString)
    {
        McpAddUtf16JsonField(JsonObject, Key, timeString);
        PhDereferenceObject(timeString);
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
    HANDLE targetProcessId = NULL;
    NTSTATUS status;
    ULONG moduleCount = 0;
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
        // Step 2: Enumerate modules using System Informer SDK helper.
        status = PluginListModulesForProcess(
            targetProcessId,
            &modules,
            &moduleCount
            );

        if (!NT_SUCCESS(status))
        {
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleGetProcessModules] enumeration failed, status=0x%08X", (ULONG)status);
            PluginLogWrite(debugMsg);
            PluginFreeModuleArray(modules, moduleCount);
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

        // Step 6: Free module array
        PluginFreeModuleArray(modules, moduleCount);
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
        if (modules)
            PluginFreeModuleArray(modules, moduleCount);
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
        resultObject = PluginCreateErrorResult(-32603, "Exception while enumerating memory regions");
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

// Handler for list_open_files - enumerates file handles optionally scoped to a process
PVOID HandleListOpenFiles(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    PPH_STRING filePathFilter = NULL;
    PSYSTEM_HANDLE_INFORMATION_EX handles = NULL;
    ULONG fileObjectTypeIndex;
    ULONG i;
    NTSTATUS status;
    PVOID resultArray = NULL;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleListOpenFiles] called");

    if (Params)
    {
        targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));

        PPH_STRING filterString = PhGetJsonValueAsString(Params, "filePathFilter");
        if (filterString)
        {
            if (filterString->Length == 0)
            {
                PhDereferenceObject(filterString);
            }
            else
            {
                filePathFilter = filterString;
            }
        }
    }

    fileObjectTypeIndex = PluginGetFileObjectTypeIndex();
    if (fileObjectTypeIndex == ULONG_MAX)
    {
        if (filePathFilter)
            PhDereferenceObject(filePathFilter);
        return PluginCreateErrorResult(-32603, "Unable to resolve file object type");
    }

    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        if (filePathFilter)
            PhDereferenceObject(filePathFilter);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    if (targetProcessId)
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

        if (!NT_SUCCESS(status))
        {
            PhFreeJsonObject(resultArray);
            if (filePathFilter)
                PhDereferenceObject(filePathFilter);
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleListOpenFiles] failed to open process %lu, status=0x%08X", HandleToUlong(targetProcessId), (ULONG)status);
            PluginLogWrite(debugMsg);
            return PluginCreateErrorResult(-32603, "Failed to open process for handle enumeration");
        }
    }

    if (targetProcessId)
    {
        status = PhEnumHandlesGeneric(targetProcessId, processHandle, TRUE, &handles);
    }
    else
    {
        status = PhEnumHandlesEx(&handles);
    }

    if (!NT_SUCCESS(status) || !handles)
    {
        if (handles)
            PhFree(handles);
        if (processHandle)
            NtClose(processHandle);
        if (filePathFilter)
            PhDereferenceObject(filePathFilter);

        if (status == STATUS_ACCESS_DENIED || status == STATUS_PRIVILEGE_NOT_HELD)
            return PluginCreateErrorResult(-32603, "Insufficient privileges to enumerate handles");

        return PluginCreateErrorResult(-32603, "Failed to enumerate handles");
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleListOpenFiles] enumerating file handles (process filter=%lu)", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    for (i = 0; i < handles->NumberOfHandles; i++)
    {
        PSYSTEM_HANDLE_TABLE_ENTRY_INFO_EX entry = &handles->Handles[i];
        HANDLE owningProcessId = targetProcessId ? targetProcessId : entry->UniqueProcessId;
        HANDLE owningProcessHandle = processHandle;
        PPH_STRING objectName = NULL;
        PPH_STRING typeName = NULL;
        PPH_STRING filePath = NULL;
        OBJECT_BASIC_INFORMATION basicInfo = { 0 };
        NTSTATUS queryStatus;
        BOOLEAN matchesFilter = TRUE;

        if (entry->ObjectTypeIndex != fileObjectTypeIndex)
            continue;

        if (targetProcessId && entry->UniqueProcessId != targetProcessId)
            continue;

        if (!targetProcessId)
        {
            queryStatus = PhOpenProcess(
                &owningProcessHandle,
                PROCESS_QUERY_INFORMATION | PROCESS_DUP_HANDLE,
                owningProcessId
                );
            if (!NT_SUCCESS(queryStatus))
            {
                queryStatus = PhOpenProcess(
                    &owningProcessHandle,
                    PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_DUP_HANDLE,
                    owningProcessId
                    );
            }

            if (!NT_SUCCESS(queryStatus))
                continue;
        }

        queryStatus = PhGetHandleInformationEx(
            owningProcessHandle,
            entry->HandleValue,
            entry->ObjectTypeIndex,
            0,
            NULL,
            &basicInfo,
            &typeName,
            &objectName,
            NULL,
            NULL
            );

        if (NT_SUCCESS(queryStatus) && objectName)
        {
            PhReferenceObject(objectName);
            filePath = objectName;
        }

        if (filePathFilter)
        {
            if (!filePath ||
                PhFindStringInStringRef(&filePath->sr, &filePathFilter->sr, TRUE) == SIZE_MAX)
            {
                matchesFilter = FALSE;
            }
        }

        if (matchesFilter)
        {
            PVOID fileObject = PhCreateJsonObject();
            PPH_BYTES utf8Path = NULL;

            PhAddJsonObjectUInt64(fileObject, "handleValue", HandleToUlong(entry->HandleValue));
            PhAddJsonObjectUInt64(fileObject, "processId", HandleToUlong(owningProcessId));
            PhAddJsonObjectUInt64(fileObject, "accessMask", entry->GrantedAccess);
            PhAddJsonObjectUInt64(fileObject, "shareMode", 0);

            if (filePath)
            {
                utf8Path = PhConvertUtf16ToUtf8Ex(filePath->Buffer, filePath->Length);
                if (utf8Path)
                {
                    PhAddJsonObject2(fileObject, "filePath", utf8Path->Buffer, utf8Path->Length);
                    PhDereferenceObject(utf8Path);
                }
                else
                {
                    PhAddJsonObject(fileObject, "filePath", "");
                }
            }
            else
            {
                PhAddJsonObject(fileObject, "filePath", "");
            }

            PhAddJsonObject(fileObject, "lockInfo", "");

            PhAddJsonArrayObject(resultArray, fileObject);
        }

        if (filePath)
            PhDereferenceObject(filePath);
        if (objectName)
            PhDereferenceObject(objectName);
        if (typeName)
            PhDereferenceObject(typeName);

        if (!targetProcessId && owningProcessHandle)
            NtClose(owningProcessHandle);
    }

    if (handles)
        PhFree(handles);
    if (processHandle)
        NtClose(processHandle);
    if (filePathFilter)
        PhDereferenceObject(filePathFilter);

    SIZE_T arrayLength = json_object_array_length(resultArray);
    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[HandleListOpenFiles] returning array with %zu items", arrayLength);
    PluginLogWrite(debugMsg);

    return resultArray;
}

PVOID HandleGetWindowTree(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    PVOID resultArray = NULL;
    PLUGIN_WINDOW_ENUM_CONTEXT context;

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetWindowTree] called");

    if (Params)
        targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));

    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    resultArray = PhCreateJsonArray();
    if (!resultArray)
        return PluginCreateErrorResult(-32603, "Out of memory");

    context.ProcessId = targetProcessId;
    context.ResultArray = resultArray;
    context.ZOrder = 0;

    PhEnumWindows(PluginEnumWindowProc, &context);

    return resultArray;
}

// Handler for list_network_connections - enumerates TCP/UDP connections
PVOID HandleListNetworkConnections(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    PPH_NETWORK_CONNECTION connections = NULL;
    ULONG numberOfConnections = 0;
    HANDLE filterProcessId = NULL;
    BOOLEAN filterByProcess = FALSE;
    BOOLEAN success;
    ULONG i;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleListNetworkConnections] called");

    if (Params)
    {
        ULONGLONG processIdValue = PhGetJsonValueAsUInt64(Params, "processId");
        if (processIdValue != 0)
        {
            filterProcessId = UlongToHandle((ULONG)processIdValue);
            filterByProcess = TRUE;
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
                "[HandleListNetworkConnections] filtering for processId=%lu",
                HandleToUlong(filterProcessId));
            PluginLogWrite(debugMsg);
        }
    }

    resultArray = PhCreateJsonArray();
    if (!resultArray)
        return PluginCreateErrorResult(-32603, "Out of memory");

    success = PhGetNetworkConnections(&connections, &numberOfConnections);
    if (!success || !connections)
    {
        PluginLogWrite("[HandleListNetworkConnections] PhGetNetworkConnections failed");
        if (connections)
            PhFree(connections);
        PhFreeJsonObject(resultArray);
        return PluginCreateErrorResult(-32603, "PhGetNetworkConnections failed");
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleListNetworkConnections] enumerated %lu connections before filtering",
        numberOfConnections);
    PluginLogWrite(debugMsg);

    for (i = 0; i < numberOfConnections; i++)
    {
        PPH_NETWORK_CONNECTION connection = &connections[i];
        PVOID connectionObject;
        PPH_STRING addressString;

        if (filterByProcess && connection->ProcessId != filterProcessId)
            continue;

        connectionObject = PhCreateJsonObject();
        if (!connectionObject)
            continue;

        PhAddJsonObjectUInt64(connectionObject, "protocolType", connection->ProtocolType);
        PhAddJsonObjectUInt64(connectionObject, "localPort", connection->LocalEndpoint.Port);
        PhAddJsonObjectUInt64(connectionObject, "remotePort", connection->RemoteEndpoint.Port);
        PhAddJsonObjectUInt64(connectionObject, "state", connection->State);
        PhAddJsonObjectUInt64(connectionObject, "processId", HandleToUlong(connection->ProcessId));

        addressString = McpConvertIpEndpointToString(&connection->LocalEndpoint, connection->LocalScopeId);
        McpAddUtf16JsonField(connectionObject, "localAddress", addressString);
        if (addressString)
            PhDereferenceObject(addressString);

        if (!PhIsNullIpAddress(&connection->RemoteEndpoint.Address))
        {
            addressString = McpConvertIpEndpointToString(&connection->RemoteEndpoint, connection->RemoteScopeId);
            McpAddUtf16JsonField(connectionObject, "remoteAddress", addressString);
            if (addressString)
                PhDereferenceObject(addressString);
        }
        else
        {
            PhAddJsonObject(connectionObject, "remoteAddress", "");
        }

        McpAddIso8601JsonField(connectionObject, "createTime", &connection->CreateTime);

        PhAddJsonArrayObject(resultArray, connectionObject);
    }

    PhFree(connections);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleListNetworkConnections] returning array with %zu items",
            arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for query_process_memory - reads process memory with hex/ASCII dumps
PVOID HandleQueryProcessMemory(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    PVOID baseAddress = NULL;
    ULONGLONG size = 0;
    ULONGLONG sizeValue = 0;
    PUCHAR buffer = NULL;
    SIZE_T bytesRead = 0;
    PVOID resultObject = NULL;
    PVOID addressObj = NULL;
    PPH_STRING addressString = NULL;
    ULONGLONG addressValue = 0;
    NTSTATUS status;
    ULONG i;
    PPH_STRING hexDump = NULL;
    PPH_STRING asciiDump = NULL;
    PPH_STRING hexAccumulator = NULL;
    CHAR debugMsg[512];
    const ULONGLONG MAX_MEMORY_QUERY_SIZE = 64 * 1024; // 64KB limit
    const ULONGLONG DEFAULT_SIZE = 256;

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleQueryProcessMemory] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    // Step 2: Parse required baseAddress (hex string).
    addressObj = PhGetJsonObject(Params, "baseAddress");
    if (!addressObj)
        return PluginCreateErrorResult(-32602, "baseAddress parameter required");

    addressString = PhGetJsonObjectString(addressObj);
    if (!addressString)
        return PluginCreateErrorResult(-32602, "baseAddress must be a string");

    // Parse hex string (with or without 0x prefix)
    {
        PH_STRINGREF addressRef = addressString->sr;
        PH_STRINGREF trimmedRef = addressRef;

        // Skip 0x prefix if present
        if (addressRef.Length >= 2 &&
            addressRef.Buffer[0] == L'0' &&
            (addressRef.Buffer[1] == L'x' || addressRef.Buffer[1] == L'X'))
        {
            trimmedRef.Buffer += 2;
            trimmedRef.Length -= 2;
        }

        // Parse hex string
        if (!PhStringToInteger64(&trimmedRef, 16, &addressValue))
        {
            PhDereferenceObject(addressString);
            return PluginCreateErrorResult(-32602, "Invalid baseAddress format (must be hex)");
        }
    }

    PhDereferenceObject(addressString);

    // Validate address fits in pointer size
#ifdef _WIN64
    baseAddress = (PVOID)(ULONG_PTR)addressValue;
#else
    if (addressValue > ULONG_MAX)
    {
        return PluginCreateErrorResult(-32602, "baseAddress too large for 32-bit system");
    }
    baseAddress = (PVOID)(ULONG)addressValue;
#endif

    // Step 3: Parse optional size (default to 256 bytes, max 64KB).
    sizeValue = PhGetJsonValueAsUInt64(Params, "size");
    if (sizeValue == 0)
        size = DEFAULT_SIZE;
    else if (sizeValue > MAX_MEMORY_QUERY_SIZE)
        return PluginCreateErrorResult(-32602, "size exceeds maximum (65536 bytes)");
    else
        size = sizeValue;

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleQueryProcessMemory] processId=%lu, baseAddress=0x%p, size=%llu",
        HandleToUlong(targetProcessId), baseAddress, size);
    PluginLogWrite(debugMsg);

    // Step 4: Open process with VM_READ access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryProcessMemory] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process for memory query");
    }

    // Step 5: Allocate buffer and read memory.
    buffer = PhAllocate((SIZE_T)size);
    if (!buffer)
    {
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    status = PhReadVirtualMemory(
        processHandle,
        baseAddress,
        buffer,
        (SIZE_T)size,
        &bytesRead
        );

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryProcessMemory] failed to read memory, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        PhFree(buffer);
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Failed to read process memory");
    }

    // Step 6: Generate hex dump (16 bytes per line).
    {
        ULONG lines = (ULONG)((bytesRead + 15) / 16);

        for (i = 0; i < lines; i++)
        {
            ULONG j;
            ULONG lineSize = (ULONG)min(16, bytesRead - (i * 16));
            PPH_STRING hexPart = NULL;
            PPH_STRING asciiPart = NULL;

            // Hex part.
            {
                PPH_STRING hexBytes = NULL;
                for (j = 0; j < lineSize; j++)
                {
                    PPH_STRING byteStr = PhFormatString(L"%02X ", buffer[i * 16 + j]);
                    if (hexBytes)
                    {
                        PPH_STRING temp = PhConcatStringRef2(&hexBytes->sr, &byteStr->sr);
                        PhDereferenceObject(hexBytes);
                        PhDereferenceObject(byteStr);
                        hexBytes = temp;
                    }
                    else
                    {
                        hexBytes = byteStr;
                    }
                }
                // Pad to 16 bytes if needed.
                while (j < 16)
                {
                    PPH_STRING padStr = PhCreateString(L"   ");
                    PPH_STRING temp = PhConcatStringRef2(&hexBytes->sr, &padStr->sr);
                    PhDereferenceObject(hexBytes);
                    PhDereferenceObject(padStr);
                    hexBytes = temp;
                    j++;
                }
                hexPart = hexBytes;
            }

            // ASCII part.
            {
                PWCHAR asciiChars = PhAllocate((lineSize + 1) * sizeof(WCHAR));
                if (asciiChars)
                {
                    for (j = 0; j < lineSize; j++)
                    {
                        UCHAR ch = buffer[i * 16 + j];
                        asciiChars[j] = (ch >= 32 && ch < 127) ? (WCHAR)ch : L'.';
                    }
                    asciiChars[lineSize] = UNICODE_NULL;
                    asciiPart = PhCreateString(asciiChars);
                    PhFree(asciiChars);
                }
            }

            // Combine hex and ASCII.
            {
                PPH_STRING line = NULL;
                if (hexPart && asciiPart)
                {
                    line = PhFormatString(L"%s  %s\r\n", PhGetString(hexPart), PhGetString(asciiPart));
                }
                else if (hexPart)
                {
                    line = PhFormatString(L"%s\r\n", PhGetString(hexPart));
                }

                if (line)
                {
                    if (hexAccumulator)
                    {
                        PPH_STRING temp = PhConcatStringRef2(&hexAccumulator->sr, &line->sr);
                        PhDereferenceObject(hexAccumulator);
                        PhDereferenceObject(line);
                        hexAccumulator = temp;
                    }
                    else
                    {
                        hexAccumulator = line;
                    }
                }

                if (hexPart)
                    PhDereferenceObject(hexPart);
                if (asciiPart)
                    PhDereferenceObject(asciiPart);
            }
        }

        hexDump = hexAccumulator;
    }

    // Step 7: Generate ASCII dump.
    {
        PWCHAR asciiChars = PhAllocate((bytesRead + 1) * sizeof(WCHAR));
        if (asciiChars)
        {
            for (i = 0; i < bytesRead; i++)
            {
                UCHAR ch = buffer[i];
                asciiChars[i] = (ch >= 32 && ch < 127) ? (WCHAR)ch : L'.';
            }
            asciiChars[bytesRead] = UNICODE_NULL;
            asciiDump = PhCreateString(asciiChars);
            PhFree(asciiChars);
        }
    }

    // Step 8: Create result object.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
    {
        if (hexDump)
            PhDereferenceObject(hexDump);
        if (asciiDump)
            PhDereferenceObject(asciiDump);
        PhFree(buffer);
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Format base address as hex string
    {
        PPH_STRING baseAddressString = PhFormatString(L"0x%p", baseAddress);
        if (baseAddressString)
        {
            McpAddUtf16JsonField(resultObject, "baseAddress", baseAddressString);
            PhDereferenceObject(baseAddressString);
        }
        else
        {
            PhAddJsonObjectUInt64(resultObject, "baseAddress", (ULONG_PTR)baseAddress);
        }
    }

    PhAddJsonObjectUInt64(resultObject, "size", bytesRead);
    PhAddJsonObject(resultObject, "isReadable", "true");

    if (hexDump)
    {
        McpAddUtf16JsonField(resultObject, "hexDump", hexDump);
        PhDereferenceObject(hexDump);
    }
    else
    {
        PhAddJsonObject(resultObject, "hexDump", "");
    }

    if (asciiDump)
    {
        McpAddUtf16JsonField(resultObject, "asciiDump", asciiDump);
        PhDereferenceObject(asciiDump);
    }
    else
    {
        PhAddJsonObject(resultObject, "asciiDump", "");
    }

    PhFree(buffer);
    NtClose(processHandle);

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleQueryProcessMemory] successfully read %zu bytes", bytesRead);
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for get_job_details - reports job object information for a process
PVOID HandleGetJobDetails(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    HANDLE jobHandle = NULL;
    PVOID resultObject = NULL;
    PVOID basicLimitsJson = NULL;
    PVOID extendedLimitsJson = NULL;
    PVOID uiRestrictionsJson = NULL;
    PVOID siblingArray = NULL;
    PPH_STRING jobObjectName = NULL;
    JOBOBJECT_BASIC_LIMIT_INFORMATION basicLimits;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION extendedLimits;
    JOBOBJECT_BASIC_UI_RESTRICTIONS uiRestrictions;
    NTSTATUS status;
    KPH_LEVEL level;
    BOOLEAN isInJob = FALSE;
    ULONG limitFlags = 0;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleGetJobDetails] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleGetJobDetails] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    // Step 2: Open process with query access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_LIMITED_INFORMATION,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleGetJobDetails] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 3: Check KPH level and open job object.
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
            isInJob = TRUE;

            // Step 4: Get job name.
            PhGetHandleInformation(
                NtCurrentProcess(),
                jobHandle,
                ULONG_MAX,
                NULL,
                NULL,
                NULL,
                &jobObjectName
                );
            if (jobObjectName && jobObjectName->Length == 0)
            {
                PhDereferenceObject(jobObjectName);
                jobObjectName = NULL;
            }

            // Step 5: Get job limits.
            if (NT_SUCCESS(PhGetJobBasicLimits(jobHandle, &basicLimits)))
            {
                limitFlags = basicLimits.LimitFlags;
            }
            else
            {
                memset(&basicLimits, 0, sizeof(basicLimits));
            }

            if (!NT_SUCCESS(PhGetJobExtendedLimits(jobHandle, &extendedLimits)))
            {
                memset(&extendedLimits, 0, sizeof(extendedLimits));
            }

            if (!NT_SUCCESS(PhGetJobBasicUiRestrictions(jobHandle, &uiRestrictions)))
            {
                memset(&uiRestrictions, 0, sizeof(uiRestrictions));
            }
        }
        else if (status == STATUS_PROCESS_NOT_IN_JOB)
        {
            isInJob = FALSE;
            status = STATUS_SUCCESS;
        }
    }
    else
    {
        // KPH not available, use NtIsProcessInJob (System Informer SDK wrapper).
        status = NtIsProcessInJob(processHandle, NULL);
        if (NT_SUCCESS(status))
        {
            isInJob = (status == STATUS_PROCESS_IN_JOB);
            status = STATUS_SUCCESS;
        }
    }

    // Step 6: Create result object.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
    {
        if (jobObjectName)
            PhDereferenceObject(jobObjectName);
        if (jobHandle)
            NtClose(jobHandle);
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    PhAddJsonObjectUInt64(resultObject, "processId", HandleToUlong(targetProcessId));
    PhAddJsonObjectUInt64(resultObject, "isInJob", isInJob ? 1 : 0);
    PhAddJsonObjectUInt64(resultObject, "limitFlags", limitFlags);

    if (jobObjectName)
    {
        McpAddUtf16JsonField(resultObject, "jobName", jobObjectName);
        PhDereferenceObject(jobObjectName);
    }
    else
    {
        PhAddJsonObject(resultObject, "jobName", "");
    }

    // Serialize basic limits
    basicLimitsJson = PhCreateJsonObject();
    if (basicLimitsJson)
    {
        PhAddJsonObjectInt64(basicLimitsJson, "perProcessUserTimeLimit", basicLimits.PerProcessUserTimeLimit.QuadPart);
        PhAddJsonObjectInt64(basicLimitsJson, "perJobUserTimeLimit", basicLimits.PerJobUserTimeLimit.QuadPart);
        PhAddJsonObjectUInt64(basicLimitsJson, "limitFlags", basicLimits.LimitFlags);
        PhAddJsonObjectUInt64(basicLimitsJson, "minimumWorkingSetSize", basicLimits.MinimumWorkingSetSize);
        PhAddJsonObjectUInt64(basicLimitsJson, "maximumWorkingSetSize", basicLimits.MaximumWorkingSetSize);
        PhAddJsonObjectUInt64(basicLimitsJson, "activeProcessLimit", basicLimits.ActiveProcessLimit);
        PhAddJsonObjectUInt64(basicLimitsJson, "affinity", basicLimits.Affinity);
        PhAddJsonObjectUInt64(basicLimitsJson, "priorityClass", basicLimits.PriorityClass);
        PhAddJsonObjectUInt64(basicLimitsJson, "schedulingClass", basicLimits.SchedulingClass);
        PhAddJsonObjectValue(resultObject, "basicLimits", basicLimitsJson);
    }

    // Serialize extended limits
    extendedLimitsJson = PhCreateJsonObject();
    if (extendedLimitsJson)
    {
        PhAddJsonObjectUInt64(extendedLimitsJson, "processMemoryLimit", extendedLimits.ProcessMemoryLimit);
        PhAddJsonObjectUInt64(extendedLimitsJson, "jobMemoryLimit", extendedLimits.JobMemoryLimit);
        PhAddJsonObjectUInt64(extendedLimitsJson, "peakProcessMemoryUsed", extendedLimits.PeakProcessMemoryUsed);
        PhAddJsonObjectUInt64(extendedLimitsJson, "peakJobMemoryUsed", extendedLimits.PeakJobMemoryUsed);
        PhAddJsonObjectValue(resultObject, "extendedLimits", extendedLimitsJson);
    }

    // Serialize UI restrictions
    uiRestrictionsJson = PhCreateJsonObject();
    if (uiRestrictionsJson)
    {
        PhAddJsonObjectUInt64(uiRestrictionsJson, "uIRestrictionsClass", uiRestrictions.UIRestrictionsClass);
        PhAddJsonObjectValue(resultObject, "uiRestrictions", uiRestrictionsJson);
    }

    // Sibling process IDs not included in get_job_details (use list_job_members for that)
    siblingArray = PhCreateJsonArray();
    if (siblingArray)
    {
        PhAddJsonObjectValue(resultObject, "siblingProcessIds", siblingArray);
    }

    if (jobHandle)
        NtClose(jobHandle);
    NtClose(processHandle);

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleGetJobDetails] successfully retrieved job info, isInJob=%d", isInJob);
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for list_job_members - lists all processes in the same job object
PVOID HandleListJobMembers(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    HANDLE jobHandle = NULL;
    PVOID resultArray = NULL;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    HANDLE* siblingProcessIds = NULL;
    ULONG i;
    ULONG siblingCount = 0;
    NTSTATUS status;
    KPH_LEVEL level;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleListJobMembers] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleListJobMembers] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    // Step 2: Open process and job.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_LIMITED_INFORMATION,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleListJobMembers] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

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
            if (status == STATUS_PROCESS_NOT_IN_JOB)
            {
                // Process not in job - return empty array
                resultArray = PhCreateJsonArray();
                return resultArray;
            }
            return PluginCreateErrorResult(-32603, "Failed to open job object");
        }
    }
    else
    {
        // KPH is required for job member enumeration
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "KPH required for job member enumeration");
    }

    // Step 3: Enumerate all processes and check which ones are in the same job.
    PhEnumProcessItems(&processItems, &numberOfProcessItems);

    // First pass: count siblings.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (!processItems[i])
            continue;

        if (processItems[i]->ProcessId == targetProcessId)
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

    // Step 4: Allocate array for sibling process IDs.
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
            return PluginCreateErrorResult(-32603, "Out of memory");
        }

        // Second pass: collect sibling process IDs.
        siblingCount = 0;
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (!processItems[i])
                continue;

            if (processItems[i]->ProcessId == targetProcessId)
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

    // Step 5: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        if (siblingProcessIds)
            PhFree(siblingProcessIds);
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        PhFree(processItems);
        NtClose(jobHandle);
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 6: Add process IDs to array.
    for (i = 0; i < siblingCount; i++)
    {
        PVOID intObj = (PVOID)json_object_new_int64((INT64)HandleToUlong(siblingProcessIds[i]));
        if (intObj)
        {
            PhAddJsonArrayObject(resultArray, intObj);
        }
    }

    // Cleanup
    if (siblingProcessIds)
        PhFree(siblingProcessIds);
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    PhFree(processItems);
    NtClose(jobHandle);
    NtClose(processHandle);

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleListJobMembers] found %lu processes in job", siblingCount);
    PluginLogWrite(debugMsg);

    return resultArray;
}

// Handler for suspend_process - suspends all threads in a process
PVOID HandleSuspendProcess(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    PVOID resultObject = NULL;
    NTSTATUS status;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleSuspendProcess] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleSuspendProcess] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    // Step 2: Open process with suspend/resume access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_SUSPEND_RESUME,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleSuspendProcess] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 3: Suspend process.
    status = PhSuspendProcess(processHandle);

    NtClose(processHandle);

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleSuspendProcess] failed to suspend process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to suspend process");
    }

    // Step 4: Create success result.
    resultObject = PhCreateJsonObject();
    if (resultObject)
    {
        PhAddJsonObjectUInt64(resultObject, "processId", HandleToUlong(targetProcessId));
        PhAddJsonObject(resultObject, "status", "suspended");
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleSuspendProcess] successfully suspended process");
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for resume_process - resumes suspended threads in a process
PVOID HandleResumeProcess(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    PVOID resultObject = NULL;
    NTSTATUS status;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleResumeProcess] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleResumeProcess] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    // Step 2: Open process with suspend/resume access.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_SUSPEND_RESUME,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleResumeProcess] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 3: Resume process.
    status = PhResumeProcess(processHandle);

    NtClose(processHandle);

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleResumeProcess] failed to resume process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to resume process");
    }

    // Step 4: Create success result.
    resultObject = PhCreateJsonObject();
    if (resultObject)
    {
        PhAddJsonObjectUInt64(resultObject, "processId", HandleToUlong(targetProcessId));
        PhAddJsonObject(resultObject, "status", "resumed");
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleResumeProcess] successfully resumed process");
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for capture_minidump - captures a diagnostic dump for a process
PVOID HandleCaptureMinidump(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    HANDLE fileHandle = NULL;
    PVOID resultObject = NULL;
    PPH_STRING dumpPath = NULL;
    PPH_STRING dumpTypeString = NULL;
    PPH_STRING processName = NULL;
    PPH_STRING timestamp = NULL;
    PPH_STRING tempDirectory = NULL;
    PPH_STRING fileNamePart = NULL;
    MINIDUMP_TYPE dumpTypeFlags = 0;
    ULONG dumpType = 0; // 0=mini, 1=normal, 2=full
    NTSTATUS status;
    HRESULT hrStatus;
    LARGE_INTEGER systemTime;
    SYSTEMTIME localSystemTime;
    PPH_STRING dateStr = NULL;
    PPH_STRING timeStr = NULL;
    PPH_PROCESS_ITEM processItem = NULL;
    CHAR debugMsg[512];
    ULONG accessMask = PROCESS_QUERY_INFORMATION | PROCESS_VM_READ;

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleCaptureMinidump] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    // Step 2: Parse optional dumpType (default to mini).
    dumpTypeString = PhGetJsonValueAsString(Params, "dumpType");
    if (dumpTypeString)
    {
        PWSTR dumpTypeBuffer = PhGetString(dumpTypeString);

        if (PhEqualStringZ(dumpTypeBuffer, L"mini", TRUE))
            dumpType = 0;
        else if (PhEqualStringZ(dumpTypeBuffer, L"normal", TRUE))
            dumpType = 1;
        else if (PhEqualStringZ(dumpTypeBuffer, L"full", TRUE))
            dumpType = 2;
        else
        {
            PhDereferenceObject(dumpTypeString);
            return PluginCreateErrorResult(-32602, "Invalid dumpType (must be mini, normal, or full)");
        }
        PhDereferenceObject(dumpTypeString);
    }

    // Step 3: Map dump type to flags.
    switch (dumpType)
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
        return PluginCreateErrorResult(-32602, "Invalid dumpType");
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleCaptureMinidump] processId=%lu, dumpType=%lu", HandleToUlong(targetProcessId), dumpType);
    PluginLogWrite(debugMsg);

    // Step 4: Generate output path.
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
    processItem = PhReferenceProcessItem(targetProcessId);
    if (processItem && processItem->ProcessName)
    {
        PhReferenceObject(processItem->ProcessName);
        processName = processItem->ProcessName;
    }
    if (processItem)
        PhDereferenceObject(processItem);

    if (!processName)
        processName = PhCreateString(L"process");

    // Get temp directory and build dump path
    fileNamePart = PhFormatString(
        L"%s_%lu_%s.dmp",
        PhGetString(processName),
        HandleToUlong(targetProcessId),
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
                HandleToUlong(targetProcessId),
                PhGetString(timestamp)
                );
            PhDereferenceObject(tempDirectory);
        }
    }

    if (processName)
        PhDereferenceObject(processName);
    if (timestamp)
        PhDereferenceObject(timestamp);
    if (tempDirectory)
        PhDereferenceObject(tempDirectory);

    if (!dumpPath)
    {
        return PluginCreateErrorResult(-32603, "Failed to generate dump path");
    }

    // Step 5: Open process.
    status = PhOpenProcess(
        &processHandle,
        accessMask,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        PhDereferenceObject(dumpPath);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleCaptureMinidump] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 6: Create dump file.
    {
        PH_STRINGREF fileNameRef = dumpPath->sr;
        status = PhCreateFile(
            &fileHandle,
            &fileNameRef,
            FILE_GENERIC_WRITE,
            FILE_ATTRIBUTE_NORMAL,
            FILE_SHARE_READ,
            FILE_OVERWRITE_IF,
            FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
            );
    }

    if (!NT_SUCCESS(status))
    {
        NtClose(processHandle);
        PhDereferenceObject(dumpPath);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleCaptureMinidump] failed to create dump file, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to create dump file");
    }

    // Step 7: Write minidump.
    hrStatus = PhWriteMiniDumpProcess(
        processHandle,
        targetProcessId,
        fileHandle,
        dumpTypeFlags,
        NULL,
        NULL,
        NULL
        );

    NtClose(fileHandle);
    NtClose(processHandle);

    if (HR_FAILED(hrStatus))
    {
        status = PhDosErrorToNtStatus(HRESULT_CODE(hrStatus));
        PhDereferenceObject(dumpPath);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleCaptureMinidump] failed to write minidump, hrStatus=0x%08X", (ULONG)hrStatus);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to write minidump");
    }

    // Step 8: Create result object.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
    {
        PhDereferenceObject(dumpPath);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    PhAddJsonObjectUInt64(resultObject, "processId", HandleToUlong(targetProcessId));
    PhAddJsonObjectUInt64(resultObject, "dumpType", dumpType);
    
    if (dumpType == 0)
        PhAddJsonObject(resultObject, "dumpTypeName", "mini");
    else if (dumpType == 1)
        PhAddJsonObject(resultObject, "dumpTypeName", "normal");
    else
        PhAddJsonObject(resultObject, "dumpTypeName", "full");

    {
        PPH_STRING dumpPathCopy = dumpPath;
        PhReferenceObject(dumpPathCopy);
        McpAddUtf16JsonField(resultObject, "dumpFilePath", dumpPathCopy);
        PhDereferenceObject(dumpPathCopy);
    }
    PhDereferenceObject(dumpPath);

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleCaptureMinidump] successfully created dump");
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for list_services_by_process - lists services hosted by a process
PVOID HandleListServicesByProcess(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    PVOID resultArray = NULL;
    LPENUM_SERVICE_STATUS_PROCESS services = NULL;
    ULONG numberOfServices = 0;
    ULONG i;
    BOOLEAN includeConfig = FALSE;
    NTSTATUS status;
    SC_HANDLE serviceHandle = NULL;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleListServicesByProcess] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    // Step 2: Parse optional includeConfig.
    includeConfig = PhGetJsonObjectBool(Params, "includeConfig");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleListServicesByProcess] processId=%lu, includeConfig=%d",
        HandleToUlong(targetProcessId), includeConfig);
    PluginLogWrite(debugMsg);

    // Step 3: Enumerate all services.
    status = PhEnumServices(&services, &numberOfServices);
    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleListServicesByProcess] failed to enumerate services, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to enumerate services");
    }

    // Step 4: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        PhFree(services);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 5: Filter services by process ID and serialize.
    for (i = 0; i < numberOfServices; i++)
    {
        if (UlongToHandle(services[i].ServiceStatusProcess.dwProcessId) == targetProcessId)
        {
            PVOID serviceObject = NULL;
            LPQUERY_SERVICE_CONFIG serviceConfig = NULL;
            PPH_STRING description = NULL;
            BOOLEAN delayedAutoStart = FALSE;
            BOOLEAN hasDelayedAutoStart = FALSE;

            serviceObject = PhCreateJsonObject();
            if (!serviceObject)
                continue;

            PhAddJsonObjectUInt64(serviceObject, "processId", HandleToUlong(targetProcessId));
            PhAddJsonObjectUInt64(serviceObject, "state", services[i].ServiceStatusProcess.dwCurrentState);
            PhAddJsonObjectUInt64(serviceObject, "serviceType", services[i].ServiceStatusProcess.dwServiceType);

            McpAddUtf16JsonField(serviceObject, "serviceName", PhCreateString(services[i].lpServiceName));
            if (services[i].lpDisplayName)
            {
                McpAddUtf16JsonField(serviceObject, "displayName", PhCreateString(services[i].lpDisplayName));
            }
            else
            {
                PhAddJsonObject(serviceObject, "displayName", "");
            }

            // Step 6: If includeConfig is true, query additional config.
            if (includeConfig)
            {
                status = PhOpenService(
                    &serviceHandle,
                    SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS,
                    services[i].lpServiceName
                    );

                if (NT_SUCCESS(status))
                {
                    // Query basic service config.
                    status = PhGetServiceConfig(serviceHandle, &serviceConfig);
                    if (NT_SUCCESS(status) && serviceConfig)
                    {
                        if (serviceConfig->lpBinaryPathName)
                        {
                            McpAddUtf16JsonField(serviceObject, "binaryPathName", PhCreateString(serviceConfig->lpBinaryPathName));
                        }
                        else
                        {
                            PhAddJsonObject(serviceObject, "binaryPathName", "");
                        }

                        PhAddJsonObjectUInt64(serviceObject, "startType", serviceConfig->dwStartType);
                        PhAddJsonObjectUInt64(serviceObject, "errorControl", serviceConfig->dwErrorControl);

                        if (serviceConfig->lpServiceStartName && serviceConfig->lpServiceStartName[0] != L'\0')
                        {
                            McpAddUtf16JsonField(serviceObject, "serviceAccount", PhCreateString(serviceConfig->lpServiceStartName));
                        }
                        else
                        {
                            PhAddJsonObject(serviceObject, "serviceAccount", "");
                        }

                        // Query dependencies.
                        if (serviceConfig->lpDependencies && serviceConfig->lpDependencies[0] != L'\0')
                        {
                            PVOID dependenciesArray = PhCreateJsonArray();
                            if (dependenciesArray)
                            {
                                PWSTR depPtr = serviceConfig->lpDependencies;
                                while (*depPtr != L'\0')
                                {
                                    SIZE_T depLen = wcslen(depPtr);
                                    if (depLen > 0)
                                    {
                                        PPH_STRING depString = PhCreateString(depPtr);
                                        if (depString)
                                        {
                                            PPH_BYTES utf8Bytes = PhConvertUtf16ToUtf8Ex(depString->Buffer, depString->Length);
                                            if (utf8Bytes)
                                            {
                                                PVOID depStringJson = json_object_new_string_len(
                                                    (PCSTR)utf8Bytes->Buffer,
                                                    utf8Bytes->Length
                                                    );
                                                if (depStringJson)
                                                {
                                                    PhAddJsonArrayObject(dependenciesArray, depStringJson);
                                                }
                                                PhDereferenceObject(utf8Bytes);
                                            }
                                            PhDereferenceObject(depString);
                                        }
                                    }
                                    depPtr += depLen + 1;
                                }
                                PhAddJsonObjectValue(serviceObject, "dependencies", dependenciesArray);
                            }
                        }

                        PhFree(serviceConfig);
                    }

                    // Query service description and delayed auto-start.
                    description = PhGetServiceDescription(serviceHandle);
                    if (description)
                    {
                        McpAddUtf16JsonField(serviceObject, "description", description);
                        PhDereferenceObject(description);
                    }
                    else
                    {
                        PhAddJsonObject(serviceObject, "description", "");
                    }

                    if (PhGetServiceDelayedAutoStart(serviceHandle, &delayedAutoStart))
                    {
                        PhAddJsonObjectUInt64(serviceObject, "delayedAutoStart", delayedAutoStart ? 1 : 0);
                    }

                    PhCloseServiceHandle(serviceHandle);
                    serviceHandle = NULL;
                }
            }

            PhAddJsonArrayObject(resultArray, serviceObject);
        }
    }

    PhFree(services);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleListServicesByProcess] returning array with %zu items", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for search_modules - searches loaded modules by name or hash
PVOID HandleSearchModules(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    PPH_STRING moduleName = NULL;
    PPH_STRING moduleHash = NULL;
    HANDLE processIdFilter = NULL;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    ULONG i;
    NTSTATUS status;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleSearchModules] called");

    // Step 1: Parse parameters.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    {
        ULONGLONG processIdValue = PhGetJsonValueAsUInt64(Params, "processId");
        if (processIdValue != 0)
        {
            processIdFilter = UlongToHandle((ULONG)processIdValue);
        }
    }

    moduleName = PhGetJsonValueAsString(Params, "moduleName");
    moduleHash = PhGetJsonValueAsString(Params, "moduleHash");

    if (!moduleName && !moduleHash)
    {
        if (moduleName)
            PhDereferenceObject(moduleName);
        if (moduleHash)
            PhDereferenceObject(moduleHash);
        return PluginCreateErrorResult(-32602, "At least one of moduleName or moduleHash must be provided");
    }

    // Hash-based searching is not yet implemented (no raw Windows API fallback).
    if (moduleHash)
    {
        if (moduleName)
            PhDereferenceObject(moduleName);
        PhDereferenceObject(moduleHash);
        return PluginCreateErrorResult(-32603, "Module hash search is not implemented");
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleSearchModules] moduleName=%ws, processIdFilter=%lu",
        PhGetString(moduleName), HandleToUlong(processIdFilter));
    PluginLogWrite(debugMsg);

    // Step 2: Enumerate processes (all or filtered).
    if (processIdFilter)
    {
        PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(processIdFilter);
        if (!processItem)
        {
            PhDereferenceObject(moduleName);
            if (moduleHash)
                PhDereferenceObject(moduleHash);
            return PluginCreateErrorResult(-32603, "Process not found");
        }

        processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
        if (!processItems)
        {
            PhDereferenceObject(processItem);
            PhDereferenceObject(moduleName);
            if (moduleHash)
                PhDereferenceObject(moduleHash);
            return PluginCreateErrorResult(-32603, "Out of memory");
        }
        processItems[0] = processItem;
        numberOfProcessItems = 1;
    }
    else
    {
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
    }

    // Step 3: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        PhFree(processItems);
        if (moduleName)
            PhDereferenceObject(moduleName);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 4: Search each process for matching modules using System Informer SDK helpers.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        PPH_PROCESS_ITEM processItem = processItems[i];
        PMCP_MODULE_INFO modules = NULL;
        ULONG moduleCount = 0;
        ULONG moduleIndex;

        if (!processItem)
            continue;

        status = PluginListModulesForProcess(
            processItem->ProcessId,
            &modules,
            &moduleCount
            );

        if (!NT_SUCCESS(status) || !modules)
            continue;

        for (moduleIndex = 0; moduleIndex < moduleCount; moduleIndex++)
        {
            PMCP_MODULE_INFO moduleInfo = &modules[moduleIndex];
            BOOLEAN nameMatches = FALSE;

            // Check name match (prefix or substring, case-insensitive) against base and full name.
            if (moduleInfo->BaseName)
            {
                if (PhFindStringInStringRef(&moduleInfo->BaseName->sr, &moduleName->sr, TRUE) != SIZE_MAX)
                    nameMatches = TRUE;
            }
            if (!nameMatches && moduleInfo->FileName)
            {
                if (PhFindStringInStringRef(&moduleInfo->FileName->sr, &moduleName->sr, TRUE) != SIZE_MAX)
                    nameMatches = TRUE;
            }

            if (!nameMatches)
                continue;

            // Add match.
            {
                PVOID matchObject = PhCreateJsonObject();
                if (matchObject)
                {
                    PPH_STRING baseAddressString = NULL;

                    PhAddJsonObjectUInt64(matchObject, "processId", HandleToUlong(processItem->ProcessId));
                    if (processItem->ProcessName)
                    {
                        McpAddUtf16JsonField(matchObject, "processName", processItem->ProcessName);
                    }
                    else
                    {
                        PhAddJsonObject(matchObject, "processName", "");
                    }

                    if (moduleInfo->FileName)
                    {
                        McpAddUtf16JsonField(matchObject, "fileName", moduleInfo->FileName);
                    }
                    else
                    {
                        PhAddJsonObject(matchObject, "fileName", "");
                    }

                    baseAddressString = McpFormatPointer(moduleInfo->BaseAddress);
                    if (baseAddressString)
                    {
                        McpAddUtf16JsonField(matchObject, "baseAddress", baseAddressString);
                        PhDereferenceObject(baseAddressString);
                    }
                    else
                    {
                        PhAddJsonObject(matchObject, "baseAddress", "");
                    }

                    PhAddJsonObjectUInt64(matchObject, "size", moduleInfo->Size);

                    PhAddJsonArrayObject(resultArray, matchObject);
                }
            }
        }

        PluginFreeModuleArray(modules, moduleCount);
    }

    // Cleanup
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    PhFree(processItems);
    if (moduleName)
        PhDereferenceObject(moduleName);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleSearchModules] returning array with %zu items", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for list_process_modules_by_signature - searches modules by company/hash
PVOID HandleListProcessModulesBySignature(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    PPH_STRING moduleHash = NULL;
    PPH_STRING companyName = NULL;
    PPH_STRING moduleName = NULL;
    HANDLE processIdFilter = NULL;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    ULONG i;
    NTSTATUS status;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleListProcessModulesBySignature] called");

    // Step 1: Parse parameters.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    {
        ULONGLONG processIdValue = PhGetJsonValueAsUInt64(Params, "processId");
        if (processIdValue != 0)
        {
            processIdFilter = UlongToHandle((ULONG)processIdValue);
        }
    }

    moduleHash = PhGetJsonValueAsString(Params, "moduleHash");
    companyName = PhGetJsonValueAsString(Params, "companyName");
    moduleName = PhGetJsonValueAsString(Params, "moduleName");

    if (!moduleHash && !companyName && !moduleName)
    {
        if (moduleHash)
            PhDereferenceObject(moduleHash);
        if (companyName)
            PhDereferenceObject(companyName);
        if (moduleName)
            PhDereferenceObject(moduleName);
        return PluginCreateErrorResult(-32602, "At least one of moduleHash, companyName, or moduleName must be provided");
    }

    // Enforce SDK-only behavior: hash and company-name based matching are not yet implemented.
    if (moduleHash)
    {
        PhDereferenceObject(moduleHash);
        if (companyName)
            PhDereferenceObject(companyName);
        if (moduleName)
            PhDereferenceObject(moduleName);
        return PluginCreateErrorResult(-32603, "Module hash search is not implemented");
    }

    if (companyName)
    {
        PhDereferenceObject(companyName);
        if (moduleName)
            PhDereferenceObject(moduleName);
        return PluginCreateErrorResult(-32603, "Company name search is not implemented");
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleListProcessModulesBySignature] processIdFilter=%lu",
        HandleToUlong(processIdFilter));
    PluginLogWrite(debugMsg);

    // Step 2: Enumerate processes (all or filtered).
    if (processIdFilter)
    {
        PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(processIdFilter);
        if (!processItem)
        {
            if (moduleName)
                PhDereferenceObject(moduleName);
            return PluginCreateErrorResult(-32603, "Process not found");
        }

        processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
        if (!processItems)
        {
            PhDereferenceObject(processItem);
            if (moduleName)
                PhDereferenceObject(moduleName);
            return PluginCreateErrorResult(-32603, "Out of memory");
        }
        processItems[0] = processItem;
        numberOfProcessItems = 1;
    }
    else
    {
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
    }

    // Step 3: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        PhFree(processItems);
        if (moduleName)
            PhDereferenceObject(moduleName);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 4: Search each process for matching modules using System Informer SDK.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        PPH_PROCESS_ITEM processItem = processItems[i];
        PMCP_MODULE_INFO modules = NULL;
        ULONG moduleCount = 0;
        ULONG moduleIndex;

        if (!processItem)
            continue;

        status = PluginListModulesForProcess(
            processItem->ProcessId,
            &modules,
            &moduleCount
            );

        if (!NT_SUCCESS(status) || !modules)
            continue;

        for (moduleIndex = 0; moduleIndex < moduleCount; moduleIndex++)
        {
            PMCP_MODULE_INFO moduleInfo = &modules[moduleIndex];
            BOOLEAN matches = TRUE;

            if (moduleName && matches)
            {
                BOOLEAN nameMatches = FALSE;

                if (moduleInfo->BaseName)
                {
                    if (PhFindStringInStringRef(&moduleInfo->BaseName->sr, &moduleName->sr, TRUE) != SIZE_MAX)
                        nameMatches = TRUE;
                }
                if (!nameMatches && moduleInfo->FileName)
                {
                    if (PhFindStringInStringRef(&moduleInfo->FileName->sr, &moduleName->sr, TRUE) != SIZE_MAX)
                        nameMatches = TRUE;
                }

                if (!nameMatches)
                    matches = FALSE;
            }

            if (!matches)
                continue;

            // Add match.
            {
                PVOID matchObject = PhCreateJsonObject();
                if (matchObject)
                {
                    PPH_STRING baseAddressString = NULL;

                    PhAddJsonObjectUInt64(matchObject, "processId", HandleToUlong(processItem->ProcessId));
                    if (processItem->ProcessName)
                    {
                        McpAddUtf16JsonField(matchObject, "processName", processItem->ProcessName);
                    }
                    else
                    {
                        PhAddJsonObject(matchObject, "processName", "");
                    }

                    if (moduleInfo->FileName)
                    {
                        McpAddUtf16JsonField(matchObject, "fileName", moduleInfo->FileName);
                    }
                    else
                    {
                        PhAddJsonObject(matchObject, "fileName", "");
                    }

                    baseAddressString = McpFormatPointer(moduleInfo->BaseAddress);
                    if (baseAddressString)
                    {
                        McpAddUtf16JsonField(matchObject, "baseAddress", baseAddressString);
                        PhDereferenceObject(baseAddressString);
                    }
                    else
                    {
                        PhAddJsonObject(matchObject, "baseAddress", "");
                    }

                    PhAddJsonObjectUInt64(matchObject, "size", moduleInfo->Size);

                    PhAddJsonArrayObject(resultArray, matchObject);
                }
            }
        }

        PluginFreeModuleArray(modules, moduleCount);
    }

    // Cleanup
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    PhFree(processItems);
    if (moduleName)
        PhDereferenceObject(moduleName);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleListProcessModulesBySignature] returning array with %zu items", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for query_module_exports - dumps a module's export table
PVOID HandleQueryModuleExports(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    PVOID baseAddress = NULL;
    PVOID resultArray = NULL;
    PPH_STRING moduleName = NULL;
    PPH_STRING resolvedModulePath = NULL;
    PH_MAPPED_IMAGE mappedImage;
    PH_MAPPED_IMAGE_EXPORTS exports;
    PVOID addressObj = NULL;
    PPH_STRING addressString = NULL;
    ULONGLONG addressValue = 0;
    NTSTATUS status;
    ULONG i;
    BOOLEAN mappedImageInitialized = FALSE;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleQueryModuleExports] called");

    // Step 1: Parse required processId and moduleName.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    moduleName = PhGetJsonValueAsString(Params, "moduleName");
    if (!moduleName)
        return PluginCreateErrorResult(-32602, "moduleName parameter required");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleQueryModuleExports] processId=%lu, moduleName=%ws",
        HandleToUlong(targetProcessId), PhGetString(moduleName));
    PluginLogWrite(debugMsg);

    // Step 2: Open process.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        PhDereferenceObject(moduleName);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryModuleExports] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 3: Find module by name to get baseAddress.
    {
        PMCP_MODULE_INFO modules = NULL;
        ULONG moduleCount = 0;
        ULONG moduleIndex;
        BOOLEAN found = FALSE;

        status = PluginListModulesForProcess(
            targetProcessId,
            &modules,
            &moduleCount
            );

        if (!NT_SUCCESS(status) || !modules)
        {
            NtClose(processHandle);
            PhDereferenceObject(moduleName);
            return PluginCreateErrorResult(-32603, "Failed to enumerate modules");
        }

        for (moduleIndex = 0; moduleIndex < moduleCount; moduleIndex++)
        {
            PMCP_MODULE_INFO moduleInfo = &modules[moduleIndex];

            if (moduleInfo->BaseName &&
                PhEqualStringRef(&moduleInfo->BaseName->sr, &moduleName->sr, TRUE))
            {
                baseAddress = moduleInfo->BaseAddress;

                if (moduleInfo->FileName)
                {
                    PhReferenceObject(moduleInfo->FileName);
                    resolvedModulePath = moduleInfo->FileName;
                }

                found = TRUE;
                break;
            }
        }

        PluginFreeModuleArray(modules, moduleCount);

        if (!found)
        {
            NtClose(processHandle);
            PhDereferenceObject(moduleName);
            return PluginCreateErrorResult(-32603, "Module not found");
        }
    }

    // Step 4: If modulePath is available, use file-based mapping (preferred).
    if (resolvedModulePath)
    {
        PH_STRINGREF modulePathRef = resolvedModulePath->sr;
        status = PhLoadMappedImageEx(&modulePathRef, NULL, &mappedImage);
        if (NT_SUCCESS(status))
        {
            mappedImageInitialized = TRUE;
        }
        else
        {
            PhDereferenceObject(resolvedModulePath);
            resolvedModulePath = NULL;
        }
    }

    // Step 5: If file-based mapping failed, return error (remote parsing is complex).
    if (!mappedImageInitialized)
    {
        NtClose(processHandle);
        PhDereferenceObject(moduleName);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        return PluginCreateErrorResult(-32603, "Unable to map module image (file path required)");
    }

    // Step 6: Get exports.
    memset(&exports, 0, sizeof(exports));
    status = PhGetMappedImageExports(&exports, &mappedImage);
    if (!NT_SUCCESS(status))
    {
        PhUnloadMappedImage(&mappedImage);
        NtClose(processHandle);
        PhDereferenceObject(moduleName);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryModuleExports] failed to get exports, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to get module exports");
    }

    // Step 7: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        PhUnloadMappedImage(&mappedImage);
        NtClose(processHandle);
        PhDereferenceObject(moduleName);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 8: Serialize exports.
    for (i = 0; i < exports.NumberOfEntries; i++)
    {
        PH_MAPPED_IMAGE_EXPORT_ENTRY entry;
        PH_MAPPED_IMAGE_EXPORT_FUNCTION function;
        PVOID exportObject = NULL;
        PPH_STRING addressString = NULL;

        status = PhGetMappedImageExportEntry(&exports, i, &entry);
        if (!NT_SUCCESS(status))
            continue;

        exportObject = PhCreateJsonObject();
        if (!exportObject)
            continue;

        PhAddJsonObjectUInt64(exportObject, "ordinal", entry.Ordinal);

        if (entry.Name)
        {
            PPH_STRING nameString = PhConvertUtf8ToUtf16(entry.Name);
            if (nameString)
            {
                McpAddUtf16JsonField(exportObject, "name", nameString);
                PhDereferenceObject(nameString);
            }
            else
            {
                PhAddJsonObject(exportObject, "name", "");
            }
        }
        else
        {
            PhAddJsonObject(exportObject, "name", "");
        }

        // Get function address and check for forwarding.
        status = PhGetMappedImageExportFunction(&exports, entry.Name, entry.Ordinal, &function);
        if (NT_SUCCESS(status))
        {
            addressString = McpFormatPointer(function.Function);
            if (addressString)
            {
                McpAddUtf16JsonField(exportObject, "address", addressString);
                PhDereferenceObject(addressString);
            }
            else
            {
                PhAddJsonObject(exportObject, "address", "");
            }

            if (function.ForwardedName)
            {
                PPH_STRING forwardedString = PhConvertUtf8ToUtf16(function.ForwardedName);
                if (forwardedString)
                {
                    McpAddUtf16JsonField(exportObject, "forwardedName", forwardedString);
                    PhDereferenceObject(forwardedString);
                }
                else
                {
                    PhAddJsonObject(exportObject, "forwardedName", "");
                }
            }
        }
        else
        {
            // Fallback: calculate address from RVA.
            if (exports.AddressTable && i < exports.ExportDirectory->NumberOfFunctions)
            {
                ULONG rva = exports.AddressTable[i];
                if (rva != 0)
                {
                    PVOID calculatedAddress = PTR_ADD_OFFSET(baseAddress, rva);
                    addressString = McpFormatPointer(calculatedAddress);
                    if (addressString)
                    {
                        McpAddUtf16JsonField(exportObject, "address", addressString);
                        PhDereferenceObject(addressString);
                    }
                }
            }
            if (!addressString)
            {
                PhAddJsonObject(exportObject, "address", "");
            }
        }

        PhAddJsonArrayObject(resultArray, exportObject);
    }

    // Cleanup
    PhUnloadMappedImage(&mappedImage);
    NtClose(processHandle);
    PhDereferenceObject(moduleName);
    if (resolvedModulePath)
        PhDereferenceObject(resolvedModulePath);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryModuleExports] returning array with %zu exports", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for query_module_imports - lists imported DLLs/functions from a module
PVOID HandleQueryModuleImports(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    PVOID resultArray = NULL;
    PPH_STRING moduleName = NULL;
    PPH_STRING resolvedModulePath = NULL;
    PH_MAPPED_IMAGE mappedImage;
    PH_MAPPED_IMAGE_IMPORTS imports;
    BOOLEAN includeDelayImports = FALSE;
    NTSTATUS status;
    ULONG i;
    BOOLEAN mappedImageInitialized = FALSE;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleQueryModuleImports] called");

    // Step 1: Parse required processId and moduleName.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    moduleName = PhGetJsonValueAsString(Params, "moduleName");
    if (!moduleName)
        return PluginCreateErrorResult(-32602, "moduleName parameter required");

    includeDelayImports = PhGetJsonObjectBool(Params, "includeDelayImports");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleQueryModuleImports] processId=%lu, moduleName=%ws, includeDelayImports=%d",
        HandleToUlong(targetProcessId), PhGetString(moduleName), includeDelayImports);
    PluginLogWrite(debugMsg);

    // Step 2: Open process.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        PhDereferenceObject(moduleName);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryModuleImports] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 3: Find module by name to get path.
    {
        PMCP_MODULE_INFO modules = NULL;
        ULONG moduleCount = 0;
        ULONG moduleIndex;
        BOOLEAN found = FALSE;

        status = PluginListModulesForProcess(
            targetProcessId,
            &modules,
            &moduleCount
            );

        if (!NT_SUCCESS(status) || !modules)
        {
            NtClose(processHandle);
            PhDereferenceObject(moduleName);
            return PluginCreateErrorResult(-32603, "Failed to enumerate modules");
        }

        for (moduleIndex = 0; moduleIndex < moduleCount; moduleIndex++)
        {
            PMCP_MODULE_INFO moduleInfo = &modules[moduleIndex];

            if (moduleInfo->BaseName &&
                PhEqualStringRef(&moduleInfo->BaseName->sr, &moduleName->sr, TRUE))
            {
                if (moduleInfo->FileName)
                {
                    PhReferenceObject(moduleInfo->FileName);
                    resolvedModulePath = moduleInfo->FileName;
                }

                found = TRUE;
                break;
            }
        }

        PluginFreeModuleArray(modules, moduleCount);

        if (!found)
        {
            NtClose(processHandle);
            PhDereferenceObject(moduleName);
            return PluginCreateErrorResult(-32603, "Module not found");
        }
    }

    // Step 4: Map module image using file-based approach.
    if (resolvedModulePath)
    {
        PH_STRINGREF modulePathRef = resolvedModulePath->sr;
        status = PhLoadMappedImageEx(&modulePathRef, NULL, &mappedImage);
        if (NT_SUCCESS(status))
        {
            mappedImageInitialized = TRUE;
        }
        else
        {
            PhDereferenceObject(resolvedModulePath);
            resolvedModulePath = NULL;
        }
    }

    if (!mappedImageInitialized)
    {
        NtClose(processHandle);
        PhDereferenceObject(moduleName);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        return PluginCreateErrorResult(-32603, "Unable to map module image (file path required)");
    }

    // Step 5: Get imports.
    imports.Flags = includeDelayImports ? PH_MAPPED_IMAGE_DELAY_IMPORTS : 0;
    status = PhGetMappedImageImports(&imports, &mappedImage);
    if (!NT_SUCCESS(status))
    {
        PhUnloadMappedImage(&mappedImage);
        NtClose(processHandle);
        PhDereferenceObject(moduleName);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryModuleImports] failed to get imports, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to get module imports");
    }

    // Step 6: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        PhUnloadMappedImage(&mappedImage);
        NtClose(processHandle);
        PhDereferenceObject(moduleName);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 7: Serialize imports.
    for (i = 0; i < imports.NumberOfDlls; i++)
    {
        PH_MAPPED_IMAGE_IMPORT_DLL importDll;
        PVOID dllObject = NULL;
        PVOID entriesArray = NULL;
        ULONG j;

        status = PhGetMappedImageImportDll(&imports, i, &importDll);
        if (!NT_SUCCESS(status))
            continue;

        dllObject = PhCreateJsonObject();
        if (!dllObject)
            continue;

        if (importDll.Name)
        {
            PPH_STRING dllNameString = PhConvertUtf8ToUtf16(importDll.Name);
            if (dllNameString)
            {
                McpAddUtf16JsonField(dllObject, "dllName", dllNameString);
                PhDereferenceObject(dllNameString);
            }
            else
            {
                PhAddJsonObject(dllObject, "dllName", "");
            }
        }
        else
        {
            PhAddJsonObject(dllObject, "dllName", "");
        }

        // Iterate entries for this DLL.
        entriesArray = PhCreateJsonArray();
        if (entriesArray)
        {
            for (j = 0; j < importDll.NumberOfEntries; j++)
            {
                PH_MAPPED_IMAGE_IMPORT_ENTRY entry;
                PVOID entryObject = NULL;

                status = PhGetMappedImageImportEntry(&importDll, j, &entry);
                if (NT_SUCCESS(status))
                {
                    entryObject = PhCreateJsonObject();
                    if (entryObject)
                    {
                        if (entry.Name)
                        {
                            PPH_STRING nameString = PhConvertUtf8ToUtf16(entry.Name);
                            if (nameString)
                            {
                                McpAddUtf16JsonField(entryObject, "name", nameString);
                                PhDereferenceObject(nameString);
                            }
                            else
                            {
                                PhAddJsonObject(entryObject, "name", "");
                            }
                            PhAddJsonObjectUInt64(entryObject, "hint", entry.NameHint);
                        }
                        else
                        {
                            PhAddJsonObject(entryObject, "name", "");
                            PhAddJsonObjectUInt64(entryObject, "ordinal", entry.Ordinal);
                        }

                        PhAddJsonArrayObject(entriesArray, entryObject);
                    }
                }
            }

            PhAddJsonObjectValue(dllObject, "entries", entriesArray);
        }

        PhAddJsonArrayObject(resultArray, dllObject);
    }

    // Cleanup
    PhUnloadMappedImage(&mappedImage);
    NtClose(processHandle);
    PhDereferenceObject(moduleName);
    if (resolvedModulePath)
        PhDereferenceObject(resolvedModulePath);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryModuleImports] returning array with %zu DLLs", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for capture_thread_stack - captures stack traces for threads
PVOID HandleCaptureThreadStack(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE targetThreadId = NULL;
    PVOID resultArray = NULL;
    HANDLE processHandle = NULL;
    HANDLE tokenHandle = NULL;
    BOOLEAN hasSeDebugPrivilege = FALSE;
    ULONG maxFrames = 64;
    BOOLEAN includeSymbols = FALSE;
    NTSTATUS status;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleCaptureThreadStack] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    {
        ULONGLONG threadIdValue = PhGetJsonValueAsUInt64(Params, "threadId");
        if (threadIdValue != 0)
        {
            targetThreadId = UlongToHandle((ULONG)threadIdValue);
        }
    }

    {
        ULONGLONG maxFramesValue = PhGetJsonValueAsUInt64(Params, "maxFrames");
        if (maxFramesValue >= 1 && maxFramesValue <= 256)
        {
            maxFrames = (ULONG)maxFramesValue;
        }
    }

    includeSymbols = PhGetJsonObjectBool(Params, "includeSymbols");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleCaptureThreadStack] processId=%lu, threadId=%lu, maxFrames=%lu",
        HandleToUlong(targetProcessId), HandleToUlong(targetThreadId), maxFrames);
    PluginLogWrite(debugMsg);

    // Step 2: Check if SeDebugPrivilege is enabled.
    status = PhOpenProcessToken(
        NtCurrentProcess(),
        TOKEN_QUERY,
        &tokenHandle
        );
    if (NT_SUCCESS(status))
    {
        hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
        NtClose(tokenHandle);
    }

    // Step 3: Check if KPH is available.
    if (!KphCommsIsConnected())
    {
        if (!hasSeDebugPrivilege)
        {
            return PluginCreateErrorResult(-32603, "KPH or SeDebugPrivilege required for stack capture");
        }
        // User-mode stack walking not yet implemented
        return PluginCreateErrorResult(-32603, "Stack capture requires KPH (not yet implemented without KPH)");
    }

    // Step 4: Open process.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_SUSPEND_RESUME | PROCESS_VM_READ,
        targetProcessId
        );

    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleCaptureThreadStack] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 5: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 6: Use KPH to capture stack.
    if (targetThreadId)
    {
        // Single thread.
        HANDLE threadHandle = NULL;
        PVOID* backTrace = NULL;
        ULONG capturedFrames = 0;

        status = PhOpenThread(
            &threadHandle,
            THREAD_QUERY_INFORMATION,
            targetThreadId
            );

        if (NT_SUCCESS(status))
        {
            backTrace = PhAllocate(maxFrames * sizeof(PVOID));
            if (backTrace)
            {
                status = KphCaptureStackBackTraceThread(
                    threadHandle,
                    0, // FramesToSkip
                    maxFrames,
                    backTrace,
                    &capturedFrames,
                    NULL, // BackTraceHash
                    0 // Flags
                    );

                if (NT_SUCCESS(status) && capturedFrames > 0)
                {
                    PVOID traceObject = PhCreateJsonObject();
                    if (traceObject)
                    {
                        PVOID framesArray = PhCreateJsonArray();
                        if (framesArray)
                        {
                            ULONG i;
                            for (i = 0; i < capturedFrames; i++)
                            {
                                PVOID frameObject = PhCreateJsonObject();
                                if (frameObject)
                                {
                                    PPH_STRING addressString = McpFormatPointer(backTrace[i]);
                                    if (addressString)
                                    {
                                        McpAddUtf16JsonField(frameObject, "address", addressString);
                                        PhDereferenceObject(addressString);
                                    }
                                    else
                                    {
                                        PhAddJsonObject(frameObject, "address", "");
                                    }

                                    // Symbol resolution if requested (not yet implemented).
                                    if (includeSymbols)
                                    {
                                        PhAddJsonObject(frameObject, "symbolName", "");
                                        PhAddJsonObject(frameObject, "moduleName", "");
                                    }

                                    PhAddJsonArrayObject(framesArray, frameObject);
                                }
                            }
                            PhAddJsonObjectValue(traceObject, "frames", framesArray);
                        }
                        PhAddJsonObjectUInt64(traceObject, "threadId", HandleToUlong(targetThreadId));
                        PhAddJsonObjectUInt64(traceObject, "frameCount", capturedFrames);
                        PhAddJsonArrayObject(resultArray, traceObject);
                    }
                }

                PhFree(backTrace);
            }

            NtClose(threadHandle);
        }
    }
    else
    {
        // All threads - enumerate and capture for each.
        {
            ULONG threadCount = 0;
            ULONG threadCapacity = 16;
            PMCP_THREAD_INFO threads = NULL;
            ULONG i;

            threads = PhAllocate(threadCapacity * sizeof(MCP_THREAD_INFO));
            if (threads)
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

                if (NT_SUCCESS(status) || status == STATUS_NO_MORE_ENTRIES)
                {
                    for (i = 0; i < threadCount; i++)
                    {
                        HANDLE threadHandle = NULL;
                        PVOID* backTrace = NULL;
                        ULONG capturedFrames = 0;

                        status = PhOpenThread(
                            &threadHandle,
                            THREAD_QUERY_INFORMATION,
                            threads[i].ThreadId
                            );

                if (NT_SUCCESS(status))
                {
                    backTrace = PhAllocate(maxFrames * sizeof(PVOID));
                    if (backTrace)
                    {
                        NTSTATUS captureStatus;

                        captureStatus = KphCaptureStackBackTraceThread(
                            threadHandle,
                            0,
                            maxFrames,
                            backTrace,
                            &capturedFrames,
                            NULL,
                            0
                            );

                        if (NT_SUCCESS(captureStatus) && capturedFrames > 0)
                        {
                            PVOID traceObject = PhCreateJsonObject();
                            if (traceObject)
                            {
                                PVOID framesArray = PhCreateJsonArray();
                                if (framesArray)
                                {
                                    ULONG j;
                                    for (j = 0; j < capturedFrames; j++)
                                    {
                                        PVOID frameObject = PhCreateJsonObject();
                                        if (frameObject)
                                        {
                                            PPH_STRING addressString = McpFormatPointer(backTrace[j]);
                                            if (addressString)
                                            {
                                                McpAddUtf16JsonField(frameObject, "address", addressString);
                                                PhDereferenceObject(addressString);
                                            }
                                            else
                                            {
                                                PhAddJsonObject(frameObject, "address", "");
                                            }

                                            if (includeSymbols)
                                            {
                                                PhAddJsonObject(frameObject, "symbolName", "");
                                                PhAddJsonObject(frameObject, "moduleName", "");
                                            }

                                            PhAddJsonArrayObject(framesArray, frameObject);
                                        }
                                    }
                                    PhAddJsonObjectValue(traceObject, "frames", framesArray);
                                }
                                PhAddJsonObjectUInt64(traceObject, "threadId", HandleToUlong(threads[i].ThreadId));
                                PhAddJsonObjectUInt64(traceObject, "frameCount", capturedFrames);
                                PhAddJsonArrayObject(resultArray, traceObject);
                            }
                        }

                        PhFree(backTrace);
                    }

                            NtClose(threadHandle);
                        }
                    }
                }

                if (threads)
                    PhFree(threads);
            }
        }
    }

    NtClose(processHandle);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleCaptureThreadStack] returning array with %zu traces", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for query_thread_waits - returns wait reason/channel for threads
PVOID HandleQueryThreadWaits(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE targetThreadId = NULL;
    PVOID resultArray = NULL;
    HANDLE tokenHandle = NULL;
    BOOLEAN hasSeDebugPrivilege = FALSE;
    PVOID processes = NULL;
    PSYSTEM_PROCESS_INFORMATION processInfo = NULL;
    PSYSTEM_THREAD_INFORMATION threads = NULL;
    NTSTATUS status;
    ULONG i;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleQueryThreadWaits] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    {
        ULONGLONG threadIdValue = PhGetJsonValueAsUInt64(Params, "threadId");
        if (threadIdValue != 0)
        {
            targetThreadId = UlongToHandle((ULONG)threadIdValue);
        }
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleQueryThreadWaits] processId=%lu, threadId=%lu",
        HandleToUlong(targetProcessId), HandleToUlong(targetThreadId));
    PluginLogWrite(debugMsg);

    // Step 2: Check for SeDebugPrivilege.
    status = PhOpenProcessToken(
        NtCurrentProcess(),
        TOKEN_QUERY,
        &tokenHandle
        );
    if (NT_SUCCESS(status))
    {
        hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
        NtClose(tokenHandle);
    }

    if (!hasSeDebugPrivilege)
    {
        return PluginCreateErrorResult(-32603, "SeDebugPrivilege required for thread wait information");
    }

    // Step 3: Get process snapshot using PhEnumProcesses.
    status = PhEnumProcesses(&processes);
    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryThreadWaits] failed to enumerate processes, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to enumerate processes");
    }

    // Step 4: Find the target process.
    processInfo = PhFindProcessInformation(processes, targetProcessId);
    if (!processInfo)
    {
        PhFree(processes);
        return PluginCreateErrorResult(-32603, "Process not found");
    }

    // Step 5: Create result array.
    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        PhFree(processes);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 6: Serialize thread wait information.
    threads = processInfo->Threads;
    if (targetThreadId)
    {
        // Single thread - find it.
        for (i = 0; i < processInfo->NumberOfThreads; i++)
        {
            if (threads[i].ClientId.UniqueThread == targetThreadId)
            {
                PVOID waitObject = PhCreateJsonObject();
                if (waitObject)
                {
                    PhAddJsonObjectUInt64(waitObject, "threadId", HandleToUlong(targetThreadId));
                    PhAddJsonObjectUInt64(waitObject, "processId", HandleToUlong(targetProcessId));
                    PhAddJsonObjectUInt64(waitObject, "threadState", threads[i].ThreadState);

                    // Add thread state string.
                    {
                        PPH_STRING stateString = McpGetThreadStateString(threads[i].ThreadState);
                        if (stateString)
                        {
                            McpAddUtf16JsonField(waitObject, "threadStateString", stateString);
                            PhDereferenceObject(stateString);
                        }
                        else
                        {
                            PhAddJsonObject(waitObject, "threadStateString", "");
                        }
                    }

                    PhAddJsonObjectUInt64(waitObject, "waitReason", threads[i].WaitReason);

                    // Add wait reason string.
                    {
                        PPH_STRING reasonString = McpGetWaitReasonString(threads[i].WaitReason);
                        if (reasonString)
                        {
                            McpAddUtf16JsonField(waitObject, "waitReasonString", reasonString);
                            PhDereferenceObject(reasonString);
                        }
                        else
                        {
                            PhAddJsonObject(waitObject, "waitReasonString", "");
                        }
                    }

                    PhAddJsonObjectUInt64(waitObject, "waitTime", threads[i].WaitTime);

                    // Wait channel requires KPH (not yet implemented).
                    PhAddJsonObject(waitObject, "waitChannel", NULL);
                    PhAddJsonObject(waitObject, "blockedObjectHandle", NULL);
                    PhAddJsonObject(waitObject, "blockedObjectType", NULL);

                    PhAddJsonArrayObject(resultArray, waitObject);
                }
                break;
            }
        }
    }
    else
    {
        // All threads.
        for (i = 0; i < processInfo->NumberOfThreads; i++)
        {
            PVOID waitObject = PhCreateJsonObject();
            if (waitObject)
            {
                PhAddJsonObjectUInt64(waitObject, "threadId", HandleToUlong(threads[i].ClientId.UniqueThread));
                PhAddJsonObjectUInt64(waitObject, "processId", HandleToUlong(targetProcessId));
                PhAddJsonObjectUInt64(waitObject, "threadState", threads[i].ThreadState);

                // Add thread state string.
                {
                    PPH_STRING stateString = McpGetThreadStateString(threads[i].ThreadState);
                    if (stateString)
                    {
                        McpAddUtf16JsonField(waitObject, "threadStateString", stateString);
                        PhDereferenceObject(stateString);
                    }
                    else
                    {
                        PhAddJsonObject(waitObject, "threadStateString", "");
                    }
                }

                PhAddJsonObjectUInt64(waitObject, "waitReason", threads[i].WaitReason);

                // Add wait reason string.
                {
                    PPH_STRING reasonString = McpGetWaitReasonString(threads[i].WaitReason);
                    if (reasonString)
                    {
                        McpAddUtf16JsonField(waitObject, "waitReasonString", reasonString);
                        PhDereferenceObject(reasonString);
                    }
                    else
                    {
                        PhAddJsonObject(waitObject, "waitReasonString", "");
                    }
                }

                PhAddJsonObjectUInt64(waitObject, "waitTime", threads[i].WaitTime);

                // Wait channel requires KPH (not yet implemented).
                PhAddJsonObject(waitObject, "waitChannel", NULL);
                PhAddJsonObject(waitObject, "blockedObjectHandle", NULL);
                PhAddJsonObject(waitObject, "blockedObjectType", NULL);

                PhAddJsonArrayObject(resultArray, waitObject);
            }
        }
    }

    PhFree(processes);

    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryThreadWaits] returning array with %zu threads", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultArray;
}

// Handler for dump_token_info - returns security token details for a process
PVOID HandleDumpTokenInfo(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    HANDLE tokenHandle = NULL;
    PVOID resultObject = NULL;
    PH_TOKEN_USER tokenUser;
    PH_TOKEN_OWNER tokenOwner;
    PTOKEN_PRIMARY_GROUP tokenPrimaryGroup = NULL;
    PTOKEN_GROUPS tokenGroups = NULL;
    PTOKEN_PRIVILEGES tokenPrivileges = NULL;
    PH_INTEGRITY_LEVEL integrityLevel;
    PPH_STRINGREF integrityString = NULL;
    TOKEN_ELEVATION_TYPE elevationType;
    BOOLEAN isElevated = FALSE;
    PTOKEN_GROUPS tokenCapabilities = NULL;
    BOOLEAN includeGroups = FALSE;
    BOOLEAN includePrivileges = FALSE;
    BOOLEAN includeAppContainer = FALSE;
    NTSTATUS status;
    ULONG i;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleDumpTokenInfo] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    includeGroups = PhGetJsonObjectBool(Params, "includeGroups");
    includePrivileges = PhGetJsonObjectBool(Params, "includePrivileges");
    includeAppContainer = PhGetJsonObjectBool(Params, "includeAppContainer");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleDumpTokenInfo] processId=%lu, includeGroups=%d, includePrivileges=%d, includeAppContainer=%d",
        HandleToUlong(targetProcessId), includeGroups, includePrivileges, includeAppContainer);
    PluginLogWrite(debugMsg);

    // Step 2: Open process.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION,
        targetProcessId
        );
    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleDumpTokenInfo] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 3: Open process token.
    status = PhOpenProcessToken(
        processHandle,
        TOKEN_QUERY,
        &tokenHandle
        );
    if (!NT_SUCCESS(status))
    {
        NtClose(processHandle);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleDumpTokenInfo] failed to open token, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process token");
    }

    // Step 4: Create result object.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
    {
        NtClose(tokenHandle);
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 5: Query basic token information (always included).
    memset(&tokenUser, 0, sizeof(tokenUser));
    status = PhGetTokenUser(tokenHandle, &tokenUser);
    if (NT_SUCCESS(status))
    {
        PPH_STRING userSid = PhSidToStringSid(tokenUser.User.Sid);
        if (userSid)
        {
            McpAddUtf16JsonField(resultObject, "userSid", userSid);
            PhDereferenceObject(userSid);
        }
        else
        {
            PhAddJsonObject(resultObject, "userSid", "");
        }

        PPH_STRING userName = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
        if (userName)
        {
            McpAddUtf16JsonField(resultObject, "userName", userName);
            PhDereferenceObject(userName);
        }
        else
        {
            PhAddJsonObject(resultObject, "userName", "");
        }
    }
    else
    {
        PhAddJsonObject(resultObject, "userSid", "");
        PhAddJsonObject(resultObject, "userName", "");
    }

    memset(&tokenOwner, 0, sizeof(tokenOwner));
    status = PhGetTokenOwner(tokenHandle, &tokenOwner);
    if (NT_SUCCESS(status))
    {
        PPH_STRING ownerSid = PhSidToStringSid(tokenOwner.Owner.Sid);
        if (ownerSid)
        {
            McpAddUtf16JsonField(resultObject, "ownerSid", ownerSid);
            PhDereferenceObject(ownerSid);
        }
        else
        {
            PhAddJsonObject(resultObject, "ownerSid", "");
        }

        PPH_STRING ownerName = PhGetSidFullName(tokenOwner.Owner.Sid, TRUE, NULL);
        if (ownerName)
        {
            McpAddUtf16JsonField(resultObject, "ownerName", ownerName);
            PhDereferenceObject(ownerName);
        }
        else
        {
            PhAddJsonObject(resultObject, "ownerName", "");
        }
    }
    else
    {
        PhAddJsonObject(resultObject, "ownerSid", "");
        PhAddJsonObject(resultObject, "ownerName", "");
    }

    status = PhGetTokenPrimaryGroup(tokenHandle, &tokenPrimaryGroup);
    if (NT_SUCCESS(status) && tokenPrimaryGroup)
    {
        PPH_STRING primaryGroupSid = PhSidToStringSid(tokenPrimaryGroup->PrimaryGroup);
        if (primaryGroupSid)
        {
            McpAddUtf16JsonField(resultObject, "primaryGroupSid", primaryGroupSid);
            PhDereferenceObject(primaryGroupSid);
        }
        else
        {
            PhAddJsonObject(resultObject, "primaryGroupSid", "");
        }

        PPH_STRING primaryGroupName = PhGetSidFullName(tokenPrimaryGroup->PrimaryGroup, TRUE, NULL);
        if (primaryGroupName)
        {
            McpAddUtf16JsonField(resultObject, "primaryGroupName", primaryGroupName);
            PhDereferenceObject(primaryGroupName);
        }
        else
        {
            PhAddJsonObject(resultObject, "primaryGroupName", "");
        }

        PhFree(tokenPrimaryGroup);
    }
    else
    {
        PhAddJsonObject(resultObject, "primaryGroupSid", "");
        PhAddJsonObject(resultObject, "primaryGroupName", "");
    }

    status = PhGetTokenIntegrityLevelEx(tokenHandle, &integrityLevel, &integrityString);
    if (NT_SUCCESS(status))
    {
        PhAddJsonObjectUInt64(resultObject, "integrityLevel", (ULONGLONG)integrityLevel.Level);
        if (integrityString)
        {
            PPH_STRING integrityStringObj = PhCreateStringEx(integrityString->Buffer, integrityString->Length);
            if (integrityStringObj)
            {
                McpAddUtf16JsonField(resultObject, "integrityLevelString", integrityStringObj);
                PhDereferenceObject(integrityStringObj);
            }
            else
            {
                PhAddJsonObject(resultObject, "integrityLevelString", "");
            }
        }
        else
        {
            PhAddJsonObject(resultObject, "integrityLevelString", "");
        }
    }
    else
    {
        PhAddJsonObjectUInt64(resultObject, "integrityLevel", 0);
        PhAddJsonObject(resultObject, "integrityLevelString", "");
    }

    status = PhGetTokenElevationType(tokenHandle, &elevationType);
    if (NT_SUCCESS(status))
    {
        PhAddJsonObjectUInt64(resultObject, "elevationType", elevationType);
    }
    else
    {
        PhAddJsonObjectUInt64(resultObject, "elevationType", 0);
    }

    status = PhGetTokenElevation(tokenHandle, &isElevated);
    if (NT_SUCCESS(status))
    {
        PhAddJsonObjectUInt64(resultObject, "isElevated", isElevated ? 1 : 0);
    }
    else
    {
        PhAddJsonObjectUInt64(resultObject, "isElevated", 0);
    }

    // Step 6: Query optional token information.
    if (includeGroups)
    {
        status = PhGetTokenGroups(tokenHandle, &tokenGroups);
        if (NT_SUCCESS(status) && tokenGroups)
        {
            PVOID groupsArray = PhCreateJsonArray();
            if (groupsArray)
            {
                for (i = 0; i < tokenGroups->GroupCount; i++)
                {
                    PVOID groupObject = PhCreateJsonObject();
                    if (groupObject)
                    {
                        PPH_STRING groupSid = PhSidToStringSid(tokenGroups->Groups[i].Sid);
                        if (groupSid)
                        {
                            McpAddUtf16JsonField(groupObject, "sid", groupSid);
                            PhDereferenceObject(groupSid);
                        }
                        else
                        {
                            PhAddJsonObject(groupObject, "sid", "");
                        }

                        PPH_STRING groupName = PhGetSidFullName(tokenGroups->Groups[i].Sid, TRUE, NULL);
                        if (groupName)
                        {
                            McpAddUtf16JsonField(groupObject, "name", groupName);
                            PhDereferenceObject(groupName);
                        }
                        else
                        {
                            PhAddJsonObject(groupObject, "name", "");
                        }

                        PhAddJsonObjectUInt64(groupObject, "attributes", tokenGroups->Groups[i].Attributes);

                        PhAddJsonArrayObject(groupsArray, groupObject);
                    }
                }
                PhAddJsonObjectValue(resultObject, "groups", groupsArray);
            }
            PhFree(tokenGroups);
        }
    }

    if (includePrivileges)
    {
        status = PhGetTokenPrivileges(tokenHandle, &tokenPrivileges);
        if (NT_SUCCESS(status) && tokenPrivileges)
        {
            PVOID privilegesArray = PhCreateJsonArray();
            if (privilegesArray)
            {
                for (i = 0; i < tokenPrivileges->PrivilegeCount; i++)
                {
                    PVOID privilegeObject = PhCreateJsonObject();
                    if (privilegeObject)
                    {
                        PPH_STRING privilegeName = NULL;

                        status = PhLookupPrivilegeName(&tokenPrivileges->Privileges[i].Luid, &privilegeName);
                        if (NT_SUCCESS(status) && privilegeName)
                        {
                            McpAddUtf16JsonField(privilegeObject, "name", privilegeName);
                            PhDereferenceObject(privilegeName);
                        }
                        else
                        {
                            // Fallback to LUID string.
                            WCHAR luidBuffer[64];
                            swprintf_s(luidBuffer, ARRAYSIZE(luidBuffer), L"%08x:%08x",
                                tokenPrivileges->Privileges[i].Luid.HighPart,
                                tokenPrivileges->Privileges[i].Luid.LowPart);
                            McpAddUtf16JsonField(privilegeObject, "name", PhCreateString(luidBuffer));
                        }

                        PhAddJsonObjectUInt64(privilegeObject, "attributes", tokenPrivileges->Privileges[i].Attributes);

                        PhAddJsonArrayObject(privilegesArray, privilegeObject);
                    }
                }
                PhAddJsonObjectValue(resultObject, "privileges", privilegesArray);
            }
            PhFree(tokenPrivileges);
        }
    }

    if (includeAppContainer)
    {
        // Check Windows version (Windows 8+).
        if (PhWindowsVersion >= WINDOWS_8)
        {
            PH_TOKEN_APPCONTAINER appContainer;

            status = PhGetTokenAppContainerSid(tokenHandle, &appContainer);
            if (NT_SUCCESS(status) && appContainer.AppContainer.Sid)
            {
                PPH_STRING appContainerSid = PhSidToStringSid(appContainer.AppContainer.Sid);
                if (appContainerSid)
                {
                    McpAddUtf16JsonField(resultObject, "appContainerSid", appContainerSid);
                    PhDereferenceObject(appContainerSid);
                }
                else
                {
                    PhAddJsonObject(resultObject, "appContainerSid", "");
                }
            }
            else
            {
                PhAddJsonObject(resultObject, "appContainerSid", "");
            }

            status = PhQueryTokenVariableSize(tokenHandle, TokenCapabilities, (PVOID*)&tokenCapabilities);
            if (NT_SUCCESS(status) && tokenCapabilities)
            {
                PVOID capabilitiesArray = PhCreateJsonArray();
                if (capabilitiesArray)
                {
                    for (i = 0; i < tokenCapabilities->GroupCount; i++)
                    {
                        PVOID capabilityObject = PhCreateJsonObject();
                        if (capabilityObject)
                        {
                            PPH_STRING capabilitySid = PhSidToStringSid(tokenCapabilities->Groups[i].Sid);
                            if (capabilitySid)
                            {
                                McpAddUtf16JsonField(capabilityObject, "sid", capabilitySid);
                                PhDereferenceObject(capabilitySid);
                            }
                            else
                            {
                                PhAddJsonObject(capabilityObject, "sid", "");
                            }

                            PhAddJsonObjectUInt64(capabilityObject, "attributes", tokenCapabilities->Groups[i].Attributes);

                            PhAddJsonArrayObject(capabilitiesArray, capabilityObject);
                        }
                    }
                    PhAddJsonObjectValue(resultObject, "capabilities", capabilitiesArray);
                }
                PhFree(tokenCapabilities);
            }
        }
        else
        {
            PhAddJsonObject(resultObject, "appContainerSid", "");
        }
    }

    // Cleanup
    NtClose(tokenHandle);
    NtClose(processHandle);

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleDumpTokenInfo] successfully retrieved token info");
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for list_performance_counters - returns per-process performance counters
PVOID HandleListPerformanceCounters(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    PVOID resultObject = NULL;
    PPH_PROCESS_ITEM processItem = NULL;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleListPerformanceCounters] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleListPerformanceCounters] processId=%lu", HandleToUlong(targetProcessId));
    PluginLogWrite(debugMsg);

    // Step 2: Reference PH_PROCESS_ITEM for the process.
    processItem = PhReferenceProcessItem(targetProcessId);
    if (!processItem)
    {
        return PluginCreateErrorResult(-32603, "Process not found");
    }

    // Step 3: Create result object.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
    {
        PhDereferenceObject(processItem);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 4: Check if deltas are available.
    if (processItem->TimeSequenceNumber < 1)
    {
        // First snapshot - deltas not available yet.
        PhAddJsonObjectUInt64(resultObject, "providerInitialized", 0);
        PhAddJsonObjectUInt64(resultObject, "updateIntervalMs", 1000);
        PhDereferenceObject(processItem);
        return resultObject;
    }

    // Step 5: Extract deltas from PH_PROCESS_ITEM.
    PhAddJsonObjectUInt64(resultObject, "readOpsDelta", processItem->IoReadCountDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "writeOpsDelta", processItem->IoWriteCountDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "otherOpsDelta", processItem->IoOtherCountDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "readBytesDelta", processItem->IoReadDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "writeBytesDelta", processItem->IoWriteDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "otherBytesDelta", processItem->IoOtherDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "pageFaultsDelta", processItem->PageFaultsDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "hardFaultsDelta", processItem->HardFaultsDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "privateBytesDelta", processItem->PrivateBytesDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "cpuKernelDelta", processItem->CpuKernelDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "cpuUserDelta", processItem->CpuUserDelta.Delta);
    PhAddJsonObjectUInt64(resultObject, "contextSwitchesDelta", processItem->ContextSwitchesDelta.Delta);

    // Step 6: Get provider update interval (default 1000ms).
    PhAddJsonObjectUInt64(resultObject, "updateIntervalMs", 1000);

    // Step 7: Extract network counters if Windows 11+.
    if (PhWindowsVersion >= WINDOWS_11_24H2)
    {
        PhAddJsonObjectUInt64(resultObject, "bytesSent", processItem->NetworkCounters.BytesOut);
        PhAddJsonObjectUInt64(resultObject, "bytesReceived", processItem->NetworkCounters.BytesIn);
        PhAddJsonObjectUInt64(resultObject, "networkCountersAvailable", 1);
    }
    else
    {
        PhAddJsonObjectUInt64(resultObject, "bytesSent", 0);
        PhAddJsonObjectUInt64(resultObject, "bytesReceived", 0);
        PhAddJsonObjectUInt64(resultObject, "networkCountersAvailable", 0);
    }

    // Step 8: Extract disk counters.
    PhAddJsonObjectUInt64(resultObject, "diskReadBytes", processItem->DiskCounters.BytesRead);
    PhAddJsonObjectUInt64(resultObject, "diskWriteBytes", processItem->DiskCounters.BytesWritten);
    PhAddJsonObjectUInt64(resultObject, "diskCountersAvailable", 1);

    // Step 9: Mark as initialized.
    PhAddJsonObjectUInt64(resultObject, "providerInitialized", 1);

    // Step 10: Dereference process item.
    PhDereferenceObject(processItem);

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleListPerformanceCounters] successfully retrieved performance counters");
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for query_memory_usage - provides working set breakdown for a process
PVOID HandleQueryMemoryUsage(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE processHandle = NULL;
    PVOID resultObject = NULL;
    PPH_PROCESS_ITEM processItem = NULL;
    PH_PROCESS_WS_COUNTERS wsCounters;
    PROCESS_JOB_MEMORY_INFO appMemoryInfo;
    PH_MEMORY_ITEM_LIST memoryItemList;
    PLIST_ENTRY listEntry;
    PMCP_MEMORY_REGION_USAGE_INFO regionArray = NULL;
    ULONG regionArrayCount = 0;
    PMCP_MEMORY_REGION_USAGE_INFO topRegions = NULL;
    ULONG topRegionCount = 0;
    BOOLEAN includeTopRegions = FALSE;
    ULONG topRegionCountParam = 0;
    ULONGLONG minRegionSize = 64 * 1024; // 64KB default
    NTSTATUS status;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleQueryMemoryUsage] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    includeTopRegions = PhGetJsonObjectBool(Params, "includeTopRegions");

    {
        ULONGLONG topRegionCountValue = PhGetJsonValueAsUInt64(Params, "topRegionCount");
        if (topRegionCountValue >= 1 && topRegionCountValue <= 50)
        {
            topRegionCountParam = (ULONG)topRegionCountValue;
        }
        else if (includeTopRegions)
        {
            topRegionCountParam = 10; // Default
        }
    }

    {
        ULONGLONG minRegionSizeValue = PhGetJsonValueAsUInt64(Params, "minRegionSize");
        if (minRegionSizeValue >= 64 * 1024)
        {
            minRegionSize = minRegionSizeValue;
        }
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleQueryMemoryUsage] processId=%lu, includeTopRegions=%d, topRegionCount=%lu, minRegionSize=%llu",
        HandleToUlong(targetProcessId), includeTopRegions, topRegionCountParam, minRegionSize);
    PluginLogWrite(debugMsg);

    // Step 2: Open process with PROCESS_QUERY_INFORMATION.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION,
        targetProcessId
        );
    if (!NT_SUCCESS(status))
    {
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleQueryMemoryUsage] failed to open process, status=0x%08X", (ULONG)status);
        PluginLogWrite(debugMsg);
        return PluginCreateErrorResult(-32603, "Failed to open process");
    }

    // Step 3: Create result object.
    resultObject = PhCreateJsonObject();
    if (!resultObject)
    {
        NtClose(processHandle);
        return PluginCreateErrorResult(-32603, "Out of memory");
    }

    // Step 4: Get working set information using PhGetProcessWsCounters.
    memset(&wsCounters, 0, sizeof(wsCounters));
    status = PhGetProcessWsCounters(processHandle, &wsCounters);
    if (NT_SUCCESS(status))
    {
        PhAddJsonObjectUInt64(resultObject, "privatePages", wsCounters.NumberOfPrivatePages);
        PhAddJsonObjectUInt64(resultObject, "shareablePages", wsCounters.NumberOfShareablePages);
        PhAddJsonObjectUInt64(resultObject, "sharedPages", wsCounters.NumberOfSharedPages);
        PhAddJsonObjectUInt64(resultObject, "privatePagesSize", wsCounters.NumberOfPrivatePages * PAGE_SIZE);
        PhAddJsonObjectUInt64(resultObject, "shareablePagesSize", wsCounters.NumberOfShareablePages * PAGE_SIZE);
        PhAddJsonObjectUInt64(resultObject, "sharedPagesSize", wsCounters.NumberOfSharedPages * PAGE_SIZE);
    }
    else
    {
        PhAddJsonObjectUInt64(resultObject, "privatePages", 0);
        PhAddJsonObjectUInt64(resultObject, "shareablePages", 0);
        PhAddJsonObjectUInt64(resultObject, "sharedPages", 0);
        PhAddJsonObjectUInt64(resultObject, "privatePagesSize", 0);
        PhAddJsonObjectUInt64(resultObject, "shareablePagesSize", 0);
        PhAddJsonObjectUInt64(resultObject, "sharedPagesSize", 0);
    }

    // Step 5: Get commit usage using PhGetProcessAppMemoryInformation (if available).
    memset(&appMemoryInfo, 0, sizeof(appMemoryInfo));
    status = PhGetProcessAppMemoryInformation(processHandle, &appMemoryInfo);
    if (NT_SUCCESS(status))
    {
        PhAddJsonObjectUInt64(resultObject, "privateCommitUsage", appMemoryInfo.PrivateCommitUsage);
        PhAddJsonObjectUInt64(resultObject, "sharedCommitUsage", appMemoryInfo.SharedCommitUsage);
    }
    else
    {
        PhAddJsonObjectUInt64(resultObject, "privateCommitUsage", 0);
        PhAddJsonObjectUInt64(resultObject, "sharedCommitUsage", 0);
    }

    // Step 6: Get VM counters from PH_PROCESS_ITEM.
    processItem = PhReferenceProcessItem(targetProcessId);
    if (processItem)
    {
        PhAddJsonObjectUInt64(resultObject, "workingSetSize", processItem->VmCounters.WorkingSetSize);
        PhAddJsonObjectUInt64(resultObject, "peakWorkingSetSize", processItem->VmCounters.PeakWorkingSetSize);
        PhDereferenceObject(processItem);
    }
    else
    {
        PhAddJsonObjectUInt64(resultObject, "workingSetSize", 0);
        PhAddJsonObjectUInt64(resultObject, "peakWorkingSetSize", 0);
    }

    // Step 7: If includeTopRegions is true, enumerate and sort regions.
    if (includeTopRegions && topRegionCountParam > 0)
    {
        // Enumerate memory regions using PhQueryMemoryItemList.
        memset(&memoryItemList, 0, sizeof(memoryItemList));
        status = PhQueryMemoryItemList(
            targetProcessId,
            PH_QUERY_MEMORY_REGION_TYPE,
            &memoryItemList
            );
        if (NT_SUCCESS(status))
        {
            // First pass - count regions that meet minimum size requirement.
            listEntry = memoryItemList.ListHead.Flink;
            while (listEntry != &memoryItemList.ListHead)
            {
                PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
                if (memoryItem->RegionSize >= minRegionSize)
                {
                    regionArrayCount++;
                }
                listEntry = listEntry->Flink;
            }

            // Allocate array for all qualifying regions.
            if (regionArrayCount > 0)
            {
                regionArray = PhAllocate(regionArrayCount * sizeof(MCP_MEMORY_REGION_USAGE_INFO));
                if (regionArray)
                {
                    // Collect all qualifying regions.
                    ULONG collectedCount = 0;
                    listEntry = memoryItemList.ListHead.Flink;
                    while (listEntry != &memoryItemList.ListHead)
                    {
                        PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);

                        // Filter by minimum size.
                        if (memoryItem->RegionSize >= minRegionSize)
                        {
                            regionArray[collectedCount].BaseAddress = memoryItem->BaseAddress;
                            regionArray[collectedCount].Size = memoryItem->RegionSize;
                            regionArray[collectedCount].Type = memoryItem->Type;
                            regionArray[collectedCount].Protection = memoryItem->Protect;
                            collectedCount++;
                        }

                        listEntry = listEntry->Flink;
                    }

                    // Sort by size (descending) - simple bubble sort for small arrays.
                    for (ULONG i = 0; i < collectedCount - 1; i++)
                    {
                        for (ULONG j = 0; j < collectedCount - i - 1; j++)
                        {
                            if (regionArray[j].Size < regionArray[j + 1].Size)
                            {
                                MCP_MEMORY_REGION_USAGE_INFO temp = regionArray[j];
                                regionArray[j] = regionArray[j + 1];
                                regionArray[j + 1] = temp;
                            }
                        }
                    }

                    // Take top N regions (already sorted, just limit count).
                    topRegionCount = min(collectedCount, topRegionCountParam);
                    if (topRegionCount > 0)
                    {
                        topRegions = PhAllocate(topRegionCount * sizeof(MCP_MEMORY_REGION_USAGE_INFO));
                        if (topRegions)
                        {
                            memcpy(topRegions, regionArray, topRegionCount * sizeof(MCP_MEMORY_REGION_USAGE_INFO));
                        }
                        else
                        {
                            topRegionCount = 0;
                        }
                    }
                }
            }

            PhDeleteMemoryItemList(&memoryItemList);
        }

        if (regionArray)
            PhFree(regionArray);

        // Serialize top regions.
        if (topRegionCount > 0)
        {
            PVOID topRegionsArray = PhCreateJsonArray();
            if (topRegionsArray)
            {
                ULONG i;
                for (i = 0; i < topRegionCount; i++)
                {
                    PVOID regionObject = PhCreateJsonObject();
                    if (regionObject)
                    {
                        PPH_STRING baseAddressString = McpFormatPointer(topRegions[i].BaseAddress);
                        if (baseAddressString)
                        {
                            McpAddUtf16JsonField(regionObject, "baseAddress", baseAddressString);
                            PhDereferenceObject(baseAddressString);
                        }
                        else
                        {
                            PhAddJsonObject(regionObject, "baseAddress", "");
                        }

                        PhAddJsonObjectUInt64(regionObject, "size", topRegions[i].Size);
                        PhAddJsonObjectUInt64(regionObject, "type", topRegions[i].Type);
                        PhAddJsonObjectUInt64(regionObject, "protection", topRegions[i].Protection);

                        PhAddJsonArrayObject(topRegionsArray, regionObject);
                    }
                }
                PhAddJsonObjectValue(resultObject, "topRegions", topRegionsArray);
            }

            PhFree(topRegions);
        }
    }

    NtClose(processHandle);

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleQueryMemoryUsage] successfully retrieved memory usage");
    PluginLogWrite(debugMsg);

    return resultObject;
}

// Handler for enumerate_apc_queue - inspects pending APCs for threads
PVOID HandleEnumerateApcQueue(
    _In_opt_ PVOID Params
    )
{
    HANDLE targetProcessId = NULL;
    HANDLE targetThreadId = NULL;
    PVOID resultArray = NULL;
    CHAR debugMsg[512];

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleEnumerateApcQueue] called");

    // Step 1: Parse required processId.
    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    targetProcessId = UlongToHandle((ULONG)PhGetJsonValueAsUInt64(Params, "processId"));
    if (!targetProcessId)
        return PluginCreateErrorResult(-32602, "processId parameter required");

    {
        ULONGLONG threadIdValue = PhGetJsonValueAsUInt64(Params, "threadId");
        if (threadIdValue != 0)
        {
            targetThreadId = UlongToHandle((ULONG)threadIdValue);
        }
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleEnumerateApcQueue] processId=%lu, threadId=%lu",
        HandleToUlong(targetProcessId), HandleToUlong(targetThreadId));
    PluginLogWrite(debugMsg);

    // Step 2: Check if KPH is available.
    if (!KphCommsIsConnected())
    {
        return PluginCreateErrorResult(-32603, "KPH required for APC enumeration");
    }

    // Step 3: Check if KPH message KphMsgQueryThreadApcQueue exists.
    // The message does not exist in kphmsg.h, so return not implemented.
    return PluginCreateErrorResult(-32603, "KPH message KphMsgQueryThreadApcQueue not available - KPH extension required");
}

// Handler for monitor_process_events - monitors process start/exit events
PVOID HandleMonitorProcessEvents(
    _In_opt_ PVOID Params
    )
{
    PVOID resultArray = NULL;
    PPH_STRING nameFilter = NULL;
    ULONG sessionFilter = 0;
    BOOLEAN hasSessionFilter = FALSE;
    ULONG durationSeconds = MCP_MONITOR_DEFAULT_DURATION_SECONDS;
    MCP_PROCESS_LIST currentSnapshot;
    MCP_PROCESS_LIST previousSnapshot;
    PMCP_PROCESS_EVENT_INFO events = NULL;
    ULONG eventCapacity = 0;
    ULONG eventCount = 0;
    BOOLEAN wantCreate = FALSE;
    BOOLEAN wantExit = FALSE;
    BOOLEAN havePreviousSnapshot = FALSE;
    ULONG elapsedSeconds;
    NTSTATUS status;
    CHAR debugMsg[512];
    PVOID resultObject = NULL;
    BOOLEAN success = FALSE;
    ULONG i;

    memset(&currentSnapshot, 0, sizeof(currentSnapshot));
    memset(&previousSnapshot, 0, sizeof(previousSnapshot));

    if (PluginLogHandle == INVALID_HANDLE_VALUE)
        PluginLogInitialize();

    PluginLogWrite("[HandleMonitorProcessEvents] called");

    if (!Params)
        return PluginCreateErrorResult(-32602, "Parameters required");

    //
    // Parameter parsing:
    // - Preferred path: use the "filters" object as described by the MCP tools/list schema
    //   (filters: { name, session, eventTypes }) plus optional top-level "duration".
    // - Backward compatibility: if "filters" is not present, fall back to legacy flat
    //   parameters: nameFilter, session, eventTypes, duration.
    //
    {
        PVOID filtersObject = PhGetJsonObject(Params, "filters");

        if (filtersObject)
        {
            //
            // New schema: filters.name, filters.session, filters.eventTypes.
            //
            PPH_STRING nameString = PhGetJsonValueAsString(filtersObject, "name");
            if (nameString)
            {
                nameFilter = nameString;
            }

            {
                ULONGLONG sessionValue = PhGetJsonValueAsUInt64(filtersObject, "session");
                if (sessionValue != 0)
                {
                    sessionFilter = (ULONG)sessionValue;
                    hasSessionFilter = TRUE;
                }
            }

            {
                PVOID eventTypesObject = PhGetJsonObject(filtersObject, "eventTypes");
                if (eventTypesObject && json_object_get_type(eventTypesObject) == json_type_array)
                {
                    size_t eventTypeLength = json_object_array_length(eventTypesObject);
                    size_t index;

                    for (index = 0; index < eventTypeLength; index++)
                    {
                        PVOID value = json_object_array_get_idx(eventTypesObject, index);
                        PCSTR typeName = json_object_get_string(value);

                        if (!typeName)
                            continue;

                        if (_stricmp(typeName, "create") == 0)
                            wantCreate = TRUE;
                        else if (_stricmp(typeName, "exit") == 0)
                            wantExit = TRUE;
                    }
                }
            }
        }
        else
        {
            //
            // Legacy schema: nameFilter, session, eventTypes at the top level.
            //
            nameFilter = PhGetJsonValueAsString(Params, "nameFilter");

            {
                ULONGLONG sessionValue = PhGetJsonValueAsUInt64(Params, "session");
                if (sessionValue != 0)
                {
                    sessionFilter = (ULONG)sessionValue;
                    hasSessionFilter = TRUE;
                }
            }

            {
                PVOID eventTypesObject = PhGetJsonObject(Params, "eventTypes");
                if (eventTypesObject && json_object_get_type(eventTypesObject) == json_type_array)
                {
                    size_t eventTypeLength = json_object_array_length(eventTypesObject);
                    size_t index;

                    for (index = 0; index < eventTypeLength; index++)
                    {
                        PVOID value = json_object_array_get_idx(eventTypesObject, index);
                        PCSTR typeName = json_object_get_string(value);

                        if (!typeName)
                            continue;

                        if (_stricmp(typeName, "create") == 0)
                            wantCreate = TRUE;
                        else if (_stricmp(typeName, "exit") == 0)
                            wantExit = TRUE;
                    }
                }
            }
        }
    }

    //
    // duration is always read from the top level, matching the tools/list schema.
    //
    {
        ULONGLONG durationValue = PhGetJsonValueAsUInt64(Params, "duration");
        if (durationValue <= MCP_MONITOR_MAX_DURATION_SECONDS)
        {
            durationSeconds = (ULONG)durationValue;
        }
        else if (durationValue > MCP_MONITOR_MAX_DURATION_SECONDS)
        {
            durationSeconds = MCP_MONITOR_MAX_DURATION_SECONDS;
        }
    }

    //
    // If the caller did not specify eventTypes, default to monitoring both creates and exits.
    //
    if (!wantCreate && !wantExit)
    {
        wantCreate = TRUE;
        wantExit = TRUE;
    }

    _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
        "[HandleMonitorProcessEvents] duration=%lu seconds create=%d exit=%d sessionFilter=%d",
        durationSeconds, wantCreate, wantExit, hasSessionFilter ? sessionFilter : 0);
    PluginLogWrite(debugMsg);

    status = PluginCaptureProcessSnapshot(&currentSnapshot);
    if (!NT_SUCCESS(status))
    {
        resultObject = PluginCreateErrorResult(-32603, "Failed to enumerate processes");
        goto Cleanup;
    }

    havePreviousSnapshot = PluginTakeCachedProcessSnapshot(&previousSnapshot);
    if (havePreviousSnapshot)
    {
        if (!PluginCompareSnapshots(
            &previousSnapshot,
            &currentSnapshot,
            wantCreate,
            wantExit,
            nameFilter,
            hasSessionFilter,
            sessionFilter,
            &events,
            &eventCapacity,
            &eventCount))
        {
            resultObject = PluginCreateErrorResult(-32603, "Out of memory");
            goto Cleanup;
        }
    }

    PluginFreeProcessSnapshot(&previousSnapshot);

    if (durationSeconds > 0)
    {
        for (elapsedSeconds = 0; elapsedSeconds < durationSeconds; elapsedSeconds++)
        {
            MCP_PROCESS_LIST nextSnapshot;
            memset(&nextSnapshot, 0, sizeof(nextSnapshot));

            Sleep(MCP_MONITOR_SLEEP_INTERVAL_MS);

            status = PluginCaptureProcessSnapshot(&nextSnapshot);
            if (!NT_SUCCESS(status))
            {
                resultObject = PluginCreateErrorResult(-32603, "Failed to enumerate processes");
                PluginFreeProcessSnapshot(&nextSnapshot);
                goto Cleanup;
            }

            if (!PluginCompareSnapshots(
                &currentSnapshot,
                &nextSnapshot,
                wantCreate,
                wantExit,
                nameFilter,
                hasSessionFilter,
                sessionFilter,
                &events,
                &eventCapacity,
                &eventCount))
            {
                PluginFreeProcessSnapshot(&nextSnapshot);
                resultObject = PluginCreateErrorResult(-32603, "Out of memory");
                goto Cleanup;
            }

            PluginFreeProcessSnapshot(&currentSnapshot);
            currentSnapshot = nextSnapshot;
        }
    }

    PluginStoreProcessSnapshotInCache(&currentSnapshot);

    resultArray = PhCreateJsonArray();
    if (!resultArray)
    {
        resultObject = PluginCreateErrorResult(-32603, "Out of memory");
        goto Cleanup;
    }

    for (i = 0; i < eventCount; i++)
    {
        PVOID eventObject = PhCreateJsonObject();
        PPH_STRING createTimeString;

        if (!eventObject)
            continue;

        if (events[i].EventType)
            McpAddUtf16JsonField(eventObject, "eventType", events[i].EventType);
        else
            PhAddJsonObject(eventObject, "eventType", "");

        PhAddJsonObjectUInt64(eventObject, "processId", HandleToUlong(events[i].ProcessId));

        if (events[i].ProcessName)
            McpAddUtf16JsonField(eventObject, "processName", events[i].ProcessName);
        else
            PhAddJsonObject(eventObject, "processName", "");

        PhAddJsonObjectUInt64(eventObject, "parentProcessId", HandleToUlong(events[i].ParentProcessId));

        createTimeString = McpFormatIso8601Time(&events[i].CreateTime);
        if (createTimeString)
        {
            McpAddUtf16JsonField(eventObject, "createTime", createTimeString);
            PhDereferenceObject(createTimeString);
        }
        else
        {
            PhAddJsonObject(eventObject, "createTime", "");
        }

        PhAddJsonArrayObject(resultArray, eventObject);
    }

    success = TRUE;
    resultObject = resultArray;

Cleanup:
    if (!success && resultArray)
        PhFreeJsonObject(resultArray);

    if (events)
    {
        for (i = 0; i < eventCount; i++)
        {
            if (events[i].EventType)
                PhDereferenceObject(events[i].EventType);
            if (events[i].ProcessName)
                PhDereferenceObject(events[i].ProcessName);
        }
        PhFree(events);
    }

    PluginFreeProcessSnapshot(&currentSnapshot);
    PluginFreeProcessSnapshot(&previousSnapshot);

    if (nameFilter)
        PhDereferenceObject(nameFilter);

    if (success)
    {
        SIZE_T arrayLength = json_object_array_length(resultArray);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[HandleMonitorProcessEvents] returning array with %zu events", arrayLength);
        PluginLogWrite(debugMsg);
    }

    return resultObject ? resultObject : PluginCreateErrorResult(-32603, "Internal error");
}
