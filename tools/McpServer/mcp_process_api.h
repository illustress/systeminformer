/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _MCP_PROCESS_API_H
#define _MCP_PROCESS_API_H

#include <ph.h>
#include <phapp.h>

// Neutral data structures for process information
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
    // Enhanced fields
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
    PPH_STRING* Environment; // Array of environment variable strings (NULL-terminated)
    ULONG EnvironmentCount;
} MCP_PROCESS_INFO, *PMCP_PROCESS_INFO;

typedef struct _MCP_PROCESS_LIST
{
    PMCP_PROCESS_INFO Processes;
    ULONG Count;
} MCP_PROCESS_LIST, *PMCP_PROCESS_LIST;

// API functions
NTSTATUS McpListProcesses(
    _Out_ PMCP_PROCESS_LIST ProcessList
    );

NTSTATUS McpGetProcessDetails(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeEnvironment,
    _Out_ PMCP_PROCESS_INFO ProcessInfo
    );

VOID McpFreeProcessList(
    _In_ PMCP_PROCESS_LIST ProcessList
    );

VOID McpFreeProcessInfo(
    _In_ PMCP_PROCESS_INFO ProcessInfo
    );

// Thread information structures
typedef struct _MCP_THREAD_INFO
{
    HANDLE ThreadId;
    HANDLE ProcessId;
    LONG BasePriority;
    LONG Priority;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    // Note: State, WaitReason, StartAddress, and ContextSwitches would require
    // additional queries beyond THREAD_BASIC_INFORMATION and are not included
} MCP_THREAD_INFO, *PMCP_THREAD_INFO;

typedef struct _MCP_THREAD_LIST
{
    PMCP_THREAD_INFO Threads;
    ULONG Count;
} MCP_THREAD_LIST, *PMCP_THREAD_LIST;

// Module information structures
typedef struct _MCP_MODULE_INFO
{
    PVOID BaseAddress;
    ULONGLONG Size;
    PPH_STRING FileName;
    PPH_STRING BaseName;
    ULONG LoadCount;
    PVOID EntryPoint;
} MCP_MODULE_INFO, *PMCP_MODULE_INFO;

typedef struct _MCP_MODULE_LIST
{
    PMCP_MODULE_INFO Modules;
    ULONG Count;
} MCP_MODULE_LIST, *PMCP_MODULE_LIST;

// Memory region information structures
typedef struct _MCP_MEMORY_REGION_INFO
{
    PVOID BaseAddress;
    ULONGLONG Size;
    ULONG Type;
    ULONG Protection;
    ULONG State;
    ULONGLONG WorkingSetSize;
} MCP_MEMORY_REGION_INFO, *PMCP_MEMORY_REGION_INFO;

typedef struct _MCP_MEMORY_LIST
{
    PMCP_MEMORY_REGION_INFO Regions;
    ULONG Count;
    ULONG TotalCount; // Total count before pagination/filtering
} MCP_MEMORY_LIST, *PMCP_MEMORY_LIST;

// Memory region filter structure
typedef struct _MCP_MEMORY_FILTER
{
    PULONG ProtectionFlags; // Array of protection flags to include (NULL = all)
    ULONG ProtectionCount;
    PULONG StateFlags; // Array of state values to include (NULL = all)
    ULONG StateCount;
    PULONG TypeFlags; // Array of type values to include (NULL = all)
    ULONG TypeCount;
    ULONGLONG MinSize; // Minimum region size (0 = no limit)
    ULONGLONG MaxSize; // Maximum region size (0 = no limit)
} MCP_MEMORY_FILTER, *PMCP_MEMORY_FILTER;

// Handle information structures
typedef struct _MCP_HANDLE_INFO
{
    HANDLE HandleValue;
    ULONG HandleType;
    PPH_STRING ObjectName;
    ULONG AccessMask;
    HANDLE ProcessId; // For system-wide enumeration
} MCP_HANDLE_INFO, *PMCP_HANDLE_INFO;

typedef struct _MCP_HANDLE_LIST
{
    PMCP_HANDLE_INFO Handles;
    ULONG Count;
} MCP_HANDLE_LIST, *PMCP_HANDLE_LIST;

// API functions for new tools
NTSTATUS McpListThreads(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_THREAD_LIST ThreadList
    );

NTSTATUS McpListModules(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MODULE_LIST ModuleList
    );

NTSTATUS McpListMemoryRegions(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MEMORY_LIST MemoryList
    );

NTSTATUS McpListHandles(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_HANDLE_LIST HandleList
    );

// Free functions for new structures
VOID McpFreeThreadList(
    _Inout_ PMCP_THREAD_LIST ThreadList
    );

VOID McpFreeModuleList(
    _Inout_ PMCP_MODULE_LIST ModuleList
    );

VOID McpFreeMemoryList(
    _Inout_ PMCP_MEMORY_LIST MemoryList
    );

VOID McpFreeHandleList(
    _Inout_ PMCP_HANDLE_LIST HandleList
    );

// File handle information structures (for list_open_files)
typedef struct _MCP_FILE_HANDLE_INFO
{
    HANDLE HandleValue;
    HANDLE ProcessId; // For system-wide enumeration
    PPH_STRING FilePath;
    ULONG AccessMask;
    ULONG ShareMode;
    PPH_STRING LockInfo; // Optional lock information
} MCP_FILE_HANDLE_INFO, *PMCP_FILE_HANDLE_INFO;

typedef struct _MCP_FILE_HANDLE_LIST
{
    PMCP_FILE_HANDLE_INFO FileHandles;
    ULONG Count;
} MCP_FILE_HANDLE_LIST, *PMCP_FILE_HANDLE_LIST;

// Network connection information structures (for list_network_connections)
typedef struct _MCP_NETWORK_CONNECTION_INFO
{
    ULONG ProtocolType; // PH_NETWORK_PROTOCOL_TCP4, TCP6, UDP4, UDP6, etc.
    PPH_STRING LocalAddress;
    ULONG LocalPort;
    PPH_STRING RemoteAddress;
    ULONG RemotePort;
    ULONG State; // MIB_TCP_STATE for TCP, 0 for UDP
    HANDLE ProcessId;
    LARGE_INTEGER CreateTime;
} MCP_NETWORK_CONNECTION_INFO, *PMCP_NETWORK_CONNECTION_INFO;

typedef struct _MCP_NETWORK_CONNECTION_LIST
{
    PMCP_NETWORK_CONNECTION_INFO Connections;
    ULONG Count;
} MCP_NETWORK_CONNECTION_LIST, *PMCP_NETWORK_CONNECTION_LIST;

// Job object information structures (for get_job_details / list_job_members)
typedef struct _MCP_JOB_INFO
{
    PPH_STRING JobName;
    HANDLE ProcessId; // Process that belongs to the job
    BOOLEAN IsInJob;
    ULONG LimitFlags; // JOBOBJECT_LIMIT_* flags
    JOBOBJECT_BASIC_LIMIT_INFORMATION BasicLimits;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION ExtendedLimits;
    JOBOBJECT_BASIC_UI_RESTRICTIONS UIRestrictions;
    HANDLE* SiblingProcessIds; // Array of process IDs in the same job
    ULONG SiblingProcessCount;
} MCP_JOB_INFO, *PMCP_JOB_INFO;

typedef struct _MCP_JOB_MEMBER_LIST
{
    HANDLE* ProcessIds;
    ULONG Count;
} MCP_JOB_MEMBER_LIST, *PMCP_JOB_MEMBER_LIST;

// Memory query result structure (for query_process_memory)
typedef struct _MCP_MEMORY_QUERY_RESULT
{
    PVOID BaseAddress;
    ULONGLONG Size;
    PPH_STRING HexDump; // Hex dump string (16 bytes per line)
    PPH_STRING AsciiDump; // ASCII dump string (non-printable as '.')
    BOOLEAN IsReadable;
} MCP_MEMORY_QUERY_RESULT, *PMCP_MEMORY_QUERY_RESULT;

// Service information structures (for list_services_by_process)
typedef struct _MCP_SERVICE_INFO
{
    PPH_STRING ServiceName;
    PPH_STRING DisplayName;
    HANDLE ProcessId;
    ULONG State; // SERVICE_STATE_* constants
    ULONG ServiceType; // SERVICE_*_PROCESS, etc.
    // Optional config fields (only populated if includeConfig is true)
    PPH_STRING Description; // NULL if not requested or unavailable
    PPH_STRING BinaryPathName; // NULL if not requested or unavailable
    ULONG StartType; // SERVICE_*_START_TYPE, valid only if HasStartType is TRUE
    BOOLEAN HasStartType; // TRUE if StartType was successfully retrieved
    ULONG ErrorControl; // SERVICE_ERROR_*, valid only if HasErrorControl is TRUE
    BOOLEAN HasErrorControl; // TRUE if ErrorControl was successfully retrieved
    PPH_STRING* Dependencies; // NULL-terminated array, NULL if not requested
    ULONG DependencyCount;
    PPH_STRING ServiceAccount; // NULL if not requested or unavailable
    BOOLEAN DelayedAutoStart; // Valid only if HasDelayedAutoStart is TRUE
    BOOLEAN HasDelayedAutoStart; // TRUE if DelayedAutoStart was successfully retrieved
    PPH_STRING TriggerInfo; // NULL if not requested or unavailable
} MCP_SERVICE_INFO, *PMCP_SERVICE_INFO;

typedef struct _MCP_SERVICE_LIST
{
    PMCP_SERVICE_INFO Services;
    ULONG Count;
} MCP_SERVICE_LIST, *PMCP_SERVICE_LIST;

// Window information structures (for get_window_tree)
typedef struct _MCP_WINDOW_INFO
{
    ULONG_PTR WindowHandle; // HWND as integer
    HANDLE ProcessId;
    HANDLE ThreadId;
    PPH_STRING Title;
    PPH_STRING ClassName;
    ULONG Style; // WS_* flags
    ULONG ExtendedStyle; // WS_EX_* flags
    ULONG_PTR ParentHandle; // Parent HWND, 0 if no parent
    ULONG_PTR* ChildHandles; // Array of child HWNDs
    ULONG ChildCount;
    ULONG ZOrder; // Relative Z-order position
} MCP_WINDOW_INFO, *PMCP_WINDOW_INFO;

typedef struct _MCP_WINDOW_TREE
{
    PMCP_WINDOW_INFO Windows; // Flat list of all windows
    ULONG Count;
} MCP_WINDOW_TREE, *PMCP_WINDOW_TREE;

// Module search result structure (for search_modules)
typedef struct _MCP_MODULE_SEARCH_MATCH
{
    HANDLE ProcessId;
    PPH_STRING ProcessName;
    PMCP_MODULE_INFO ModuleInfo; // Reuse existing module info structure
    PPH_STRING VersionInfo; // Optional version string
    PPH_STRING CompanyName; // Optional company name
} MCP_MODULE_SEARCH_MATCH, *PMCP_MODULE_SEARCH_MATCH;

typedef struct _MCP_MODULE_SEARCH_RESULT
{
    PMCP_MODULE_SEARCH_MATCH Matches;
    ULONG Count;
} MCP_MODULE_SEARCH_RESULT, *PMCP_MODULE_SEARCH_RESULT;

// API functions for new tools
NTSTATUS McpListOpenFiles(
    _In_opt_ HANDLE ProcessId, // NULL for system-wide
    _In_opt_ PPH_STRING FilePathFilter,
    _Out_ PMCP_FILE_HANDLE_LIST FileHandleList
    );

NTSTATUS McpListNetworkConnections(
    _In_opt_ HANDLE ProcessId, // NULL for all processes
    _Out_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    );

NTSTATUS McpGetJobDetails(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_JOB_INFO JobInfo
    );

NTSTATUS McpListJobMembers(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_JOB_MEMBER_LIST MemberList
    );

NTSTATUS McpCaptureMinidump(
    _In_ HANDLE ProcessId,
    _In_ ULONG DumpType, // 0=minimal, 1=normal, 2=full
    _In_opt_ PPH_STRING OutputPath, // NULL to auto-generate
    _Out_ PPH_STRING* DumpFilePath
    );

NTSTATUS McpQueryProcessMemory(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_ ULONGLONG Size, // Max 64KB enforced
    _Out_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    );

NTSTATUS McpSuspendProcess(
    _In_ HANDLE ProcessId
    );

NTSTATUS McpResumeProcess(
    _In_ HANDLE ProcessId
    );

NTSTATUS McpListServicesByProcess(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeConfig, // default false for backward compatibility
    _Out_ PMCP_SERVICE_LIST ServiceList
    );

NTSTATUS McpSearchModules(
    _In_ PPH_STRING ModuleName, // Exact or prefix match
    _In_opt_ PPH_STRING ModuleHash, // Optional SHA256 hash
    _In_opt_ HANDLE ProcessIdFilter, // NULL to search all processes
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

NTSTATUS McpGetWindowTree(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_WINDOW_TREE WindowTree
    );

// Free functions for new structures
VOID McpFreeFileHandleList(
    _Inout_ PMCP_FILE_HANDLE_LIST FileHandleList
    );

VOID McpFreeNetworkConnectionList(
    _Inout_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    );

VOID McpFreeJobInfo(
    _Inout_ PMCP_JOB_INFO JobInfo
    );

VOID McpFreeJobMemberList(
    _Inout_ PMCP_JOB_MEMBER_LIST MemberList
    );

VOID McpFreeMemoryQueryResult(
    _Inout_ PMCP_MEMORY_QUERY_RESULT MemoryResult
    );

VOID McpFreeServiceList(
    _Inout_ PMCP_SERVICE_LIST ServiceList
    );

VOID McpFreeWindowTree(
    _Inout_ PMCP_WINDOW_TREE WindowTree
    );

VOID McpFreeModuleSearchResult(
    _Inout_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

// Module export information structures (for query_module_exports)
typedef struct _MCP_MODULE_EXPORT_INFO
{
    USHORT Ordinal;
    PPH_STRING Name; // NULL if exported by ordinal only
    PVOID Address;
    PPH_STRING ForwardedName; // NULL if not forwarded
} MCP_MODULE_EXPORT_INFO, *PMCP_MODULE_EXPORT_INFO;

typedef struct _MCP_MODULE_EXPORT_LIST
{
    PMCP_MODULE_EXPORT_INFO Exports;
    ULONG Count;
} MCP_MODULE_EXPORT_LIST, *PMCP_MODULE_EXPORT_LIST;

// Module import information structures (for query_module_imports)
typedef struct _MCP_MODULE_IMPORT_ENTRY_INFO
{
    PPH_STRING Name; // NULL if imported by ordinal only
    USHORT Ordinal; // Valid if Name is NULL
    USHORT Hint; // Name hint if available
} MCP_MODULE_IMPORT_ENTRY_INFO, *PMCP_MODULE_IMPORT_ENTRY_INFO;

typedef struct _MCP_MODULE_IMPORT_DLL_INFO
{
    PPH_STRING DllName;
    PMCP_MODULE_IMPORT_ENTRY_INFO Entries;
    ULONG EntryCount;
} MCP_MODULE_IMPORT_DLL_INFO, *PMCP_MODULE_IMPORT_DLL_INFO;

typedef struct _MCP_MODULE_IMPORT_LIST
{
    PMCP_MODULE_IMPORT_DLL_INFO ImportDlls;
    ULONG Count;
} MCP_MODULE_IMPORT_LIST, *PMCP_MODULE_IMPORT_LIST;

// Stack trace information structures (for capture_thread_stack)
typedef struct _MCP_STACK_FRAME_INFO
{
    PVOID Address;
    PPH_STRING SymbolName; // NULL if not resolved
    PPH_STRING ModuleName; // NULL if not resolved
    ULONGLONG Offset; // Offset from symbol base
} MCP_STACK_FRAME_INFO, *PMCP_STACK_FRAME_INFO;

typedef struct _MCP_STACK_TRACE_INFO
{
    HANDLE ThreadId;
    PMCP_STACK_FRAME_INFO Frames;
    ULONG FrameCount;
    NTSTATUS ErrorStatus; // STATUS_SUCCESS if capture succeeded
} MCP_STACK_TRACE_INFO, *PMCP_STACK_TRACE_INFO;

typedef struct _MCP_STACK_TRACE_LIST
{
    PMCP_STACK_TRACE_INFO Traces;
    ULONG Count;
} MCP_STACK_TRACE_LIST, *PMCP_STACK_TRACE_LIST;

// Process event information structures (for monitor_process_events)
typedef struct _MCP_PROCESS_EVENT_INFO
{
    PPH_STRING EventType; // "create" or "exit"
    HANDLE ProcessId;
    PPH_STRING ProcessName;
    HANDLE ParentProcessId;
    LARGE_INTEGER CreateTime;
} MCP_PROCESS_EVENT_INFO, *PMCP_PROCESS_EVENT_INFO;

typedef struct _MCP_PROCESS_EVENT_LIST
{
    PMCP_PROCESS_EVENT_INFO Events;
    ULONG Count;
} MCP_PROCESS_EVENT_LIST, *PMCP_PROCESS_EVENT_LIST;

// Process event cache for state management
typedef struct _MCP_PROCESS_EVENT_CACHE
{
    HANDLE* PreviousProcessIds;
    ULONG PreviousProcessCount;
    LARGE_INTEGER LastSnapshotTime;
    BOOLEAN Initialized;
} MCP_PROCESS_EVENT_CACHE, *PMCP_PROCESS_EVENT_CACHE;

// Token information structures (for dump_token_info)
typedef struct _MCP_TOKEN_GROUP_INFO
{
    PPH_STRING Sid;
    PPH_STRING Name; // Optional, may be NULL
    ULONG Attributes;
} MCP_TOKEN_GROUP_INFO, *PMCP_TOKEN_GROUP_INFO;

typedef struct _MCP_TOKEN_PRIVILEGE_INFO
{
    PPH_STRING Name;
    ULONG Attributes; // SE_PRIVILEGE_ENABLED, etc.
} MCP_TOKEN_PRIVILEGE_INFO, *PMCP_TOKEN_PRIVILEGE_INFO;

typedef struct _MCP_TOKEN_CAPABILITY_INFO
{
    PPH_STRING Sid;
    ULONG Attributes;
} MCP_TOKEN_CAPABILITY_INFO, *PMCP_TOKEN_CAPABILITY_INFO;

typedef struct _MCP_TOKEN_INFO
{
    PPH_STRING UserSid;
    PPH_STRING UserName;
    PPH_STRING OwnerSid;
    PPH_STRING OwnerName;
    PPH_STRING PrimaryGroupSid;
    PPH_STRING PrimaryGroupName;
    PMCP_TOKEN_GROUP_INFO Groups; // NULL if includeGroups is false
    ULONG GroupCount;
    PMCP_TOKEN_PRIVILEGE_INFO Privileges; // NULL if includePrivileges is false
    ULONG PrivilegeCount;
    PH_INTEGRITY_LEVEL IntegrityLevel;
    PPH_STRING IntegrityLevelString;
    TOKEN_ELEVATION_TYPE ElevationType;
    BOOLEAN IsElevated;
    PPH_STRING AppContainerSid; // NULL if not AppContainer or Windows < 8
    PMCP_TOKEN_CAPABILITY_INFO Capabilities; // NULL if not AppContainer or Windows < 8
    ULONG CapabilityCount;
} MCP_TOKEN_INFO, *PMCP_TOKEN_INFO;

// API functions for new tools
NTSTATUS McpQueryModuleExports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _Out_ PMCP_MODULE_EXPORT_LIST ExportList
    );

NTSTATUS McpQueryModuleImports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _In_ BOOLEAN IncludeDelayImports,
    _Out_ PMCP_MODULE_IMPORT_LIST ImportList
    );

NTSTATUS McpCaptureThreadStack(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _In_ ULONG MaxFrames,
    _In_ BOOLEAN IncludeSymbols,
    _Out_ PMCP_STACK_TRACE_LIST StackTraceList
    );

NTSTATUS McpMonitorProcessEvents(
    _In_opt_ PPH_STRING NameFilter,
    _In_opt_ ULONG SessionFilter,
    _In_ BOOLEAN HasSessionFilter, // TRUE if SessionFilter was explicitly provided
    _In_opt_ PPH_STRING* EventTypes, // Array of "create" and/or "exit"
    _In_ ULONG EventTypeCount,
    _In_ ULONG DurationSeconds,
    _Out_ PMCP_PROCESS_EVENT_LIST EventList
    );

NTSTATUS McpDumpTokenInfo(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeGroups,
    _In_ BOOLEAN IncludePrivileges,
    _In_ BOOLEAN IncludeAppContainer,
    _Out_ PMCP_TOKEN_INFO TokenInfo
    );

// Free functions for new structures
VOID McpFreeModuleExportList(
    _Inout_ PMCP_MODULE_EXPORT_LIST ExportList
    );

VOID McpFreeModuleImportList(
    _Inout_ PMCP_MODULE_IMPORT_LIST ImportList
    );

VOID McpFreeStackTraceList(
    _Inout_ PMCP_STACK_TRACE_LIST StackTraceList
    );

VOID McpFreeProcessEventList(
    _Inout_ PMCP_PROCESS_EVENT_LIST EventList
    );

VOID McpFreeTokenInfo(
    _Inout_ PMCP_TOKEN_INFO TokenInfo
    );

// Performance counters structure (for list_performance_counters)
typedef struct _MCP_PERFORMANCE_COUNTERS
{
    // I/O operation deltas (per second)
    ULONGLONG ReadOpsDelta;
    ULONGLONG WriteOpsDelta;
    ULONGLONG OtherOpsDelta;
    // I/O transfer deltas (per second)
    ULONGLONG ReadBytesDelta;
    ULONGLONG WriteBytesDelta;
    ULONGLONG OtherBytesDelta;
    // Memory deltas (per second)
    ULONGLONG PageFaultsDelta;
    ULONGLONG HardFaultsDelta;
    ULONGLONG PrivateBytesDelta;
    // CPU deltas (per second)
    ULONGLONG CpuKernelDelta;
    ULONGLONG CpuUserDelta;
    ULONGLONG ContextSwitchesDelta;
    // Network counters (Windows 11+)
    ULONGLONG BytesSent;
    ULONGLONG BytesReceived;
    BOOLEAN NetworkCountersAvailable; // TRUE if network counters are supported on this OS
    // Disk counters
    ULONGLONG DiskReadBytes;
    ULONGLONG DiskWriteBytes;
    BOOLEAN DiskCountersAvailable; // TRUE if disk counters are available
    // Provider status
    BOOLEAN ProviderInitialized;
    ULONG UpdateIntervalMs;
} MCP_PERFORMANCE_COUNTERS, *PMCP_PERFORMANCE_COUNTERS;

// Thread wait information structure (for query_thread_waits)
typedef struct _MCP_THREAD_WAIT_INFO
{
    HANDLE ThreadId;
    HANDLE ProcessId;
    ULONG ThreadState; // KTHREAD_STATE
    ULONG WaitReason; // KWAIT_REASON
    ULONG WaitTime; // milliseconds
    PPH_STRING WaitChannel; // NULL if not available
    PPH_STRING BlockedObjectHandle; // NULL if not available
    PPH_STRING BlockedObjectType; // NULL if not available
} MCP_THREAD_WAIT_INFO, *PMCP_THREAD_WAIT_INFO;

typedef struct _MCP_THREAD_WAIT_LIST
{
    PMCP_THREAD_WAIT_INFO Waits;
    ULONG Count;
} MCP_THREAD_WAIT_LIST, *PMCP_THREAD_WAIT_LIST;

// Memory usage information structure (for query_memory_usage)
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

// APC information structure (for enumerate_apc_queue - Phase 2)
typedef struct _MCP_APC_INFO
{
    HANDLE ThreadId;
    HANDLE ProcessId;
    ULONG ApcType; // 0=User, 1=Kernel, 2=Normal, 3=Special
    PVOID RoutineAddress;
    PVOID NormalRoutineAddress; // NULL if not normal APC
    BOOLEAN IsPending;
    BOOLEAN IsInserted;
} MCP_APC_INFO, *PMCP_APC_INFO;

typedef struct _MCP_APC_LIST
{
    PMCP_APC_INFO Apcs;
    ULONG Count;
} MCP_APC_LIST, *PMCP_APC_LIST;

// Extend MCP_SERVICE_INFO with optional config fields
// Note: These fields are only populated if includeConfig is true
// (fields added to existing structure, see below)

// API functions for new tools
NTSTATUS McpListPerformanceCounters(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_PERFORMANCE_COUNTERS Counters
    );

NTSTATUS McpQueryThreadWaits(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_THREAD_WAIT_LIST WaitList
    );

NTSTATUS McpListProcessModulesBySignature(
    _In_opt_ PPH_STRING ModuleHash,
    _In_opt_ PPH_STRING CompanyName,
    _In_opt_ PPH_STRING ModuleName,
    _In_opt_ HANDLE ProcessIdFilter,
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

NTSTATUS McpQueryMemoryUsage(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeTopRegions,
    _In_ ULONG TopRegionCount, // max 50
    _In_ ULONGLONG MinRegionSize, // min 64KB
    _Out_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    );

NTSTATUS McpEnumerateApcQueue(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_APC_LIST ApcList
    );


// Free functions for new structures
VOID McpFreeThreadWaitList(
    _Inout_ PMCP_THREAD_WAIT_LIST WaitList
    );

VOID McpFreeMemoryUsageInfo(
    _Inout_ PMCP_MEMORY_USAGE_INFO MemoryUsage
    );

VOID McpFreeApcList(
    _Inout_ PMCP_APC_LIST ApcList
    );

// Include category API headers
#include "tools/process/process_api.h"
#include "tools/thread/thread_api.h"
#include "tools/module/module_api.h"
#include "tools/memory/memory_api.h"
#include "tools/handle/handle_api.h"
#include "tools/network/network_api.h"
#include "tools/job/job_api.h"
#include "tools/service/service_api.h"
#include "tools/window/window_api.h"
#include "tools/control/control_api.h"
#include "tools/security/security_api.h"
#include "tools/performance/performance_api.h"
#include "tools/apc/apc_api.h"

#endif

