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
} MCP_MEMORY_LIST, *PMCP_MEMORY_LIST;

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

#endif

