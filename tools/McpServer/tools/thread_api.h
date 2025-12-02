/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_THREAD_API_H
#define _TOOLS_THREAD_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Thread API functions
NTSTATUS McpListThreads(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_THREAD_LIST ThreadList
    );

NTSTATUS McpCaptureThreadStack(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _In_ ULONG MaxFrames,
    _In_ BOOLEAN IncludeSymbols,
    _Out_ PMCP_STACK_TRACE_LIST StackTraceList
    );

NTSTATUS McpQueryThreadWaits(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_THREAD_WAIT_LIST WaitList
    );

VOID McpFreeThreadList(
    _Inout_ PMCP_THREAD_LIST ThreadList
    );

VOID McpFreeStackTraceList(
    _Inout_ PMCP_STACK_TRACE_LIST StackTraceList
    );

VOID McpFreeThreadWaitList(
    _Inout_ PMCP_THREAD_WAIT_LIST WaitList
    );

#endif
