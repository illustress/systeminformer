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
    _Out_ PMCP_PROCESS_INFO ProcessInfo
    );

VOID McpFreeProcessList(
    _In_ PMCP_PROCESS_LIST ProcessList
    );

VOID McpFreeProcessInfo(
    _In_ PMCP_PROCESS_INFO ProcessInfo
    );

#endif

