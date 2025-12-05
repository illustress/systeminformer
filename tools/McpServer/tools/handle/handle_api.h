/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_HANDLE_API_H
#define _TOOLS_HANDLE_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Handle API functions
NTSTATUS McpListHandles(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_HANDLE_LIST HandleList
    );

NTSTATUS McpListOpenFiles(
    _In_opt_ HANDLE ProcessId,
    _In_opt_ PPH_STRING FilePathFilter,
    _Out_ PMCP_FILE_HANDLE_LIST FileHandleList
    );

VOID McpFreeHandleList(
    _Inout_ PMCP_HANDLE_LIST HandleList
    );

VOID McpFreeFileHandleList(
    _Inout_ PMCP_FILE_HANDLE_LIST FileHandleList
    );

#endif
