/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_THREAD_SERIALIZER_H
#define _TOOLS_THREAD_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Thread serializer functions
PVOID McpSerializeThreadList(
    _In_ PMCP_THREAD_LIST ThreadList
    );

PVOID McpSerializeStackTraceList(
    _In_ PMCP_STACK_TRACE_LIST StackTraceList
    );

PVOID McpSerializeThreadWaitList(
    _In_ PMCP_THREAD_WAIT_LIST WaitList
    );

#endif
