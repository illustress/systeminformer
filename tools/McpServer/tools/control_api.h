/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_CONTROL_API_H
#define _TOOLS_CONTROL_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Control API functions
NTSTATUS McpSuspendProcess(
    _In_ HANDLE ProcessId
    );

NTSTATUS McpResumeProcess(
    _In_ HANDLE ProcessId
    );

NTSTATUS McpCaptureMinidump(
    _In_ HANDLE ProcessId,
    _In_ ULONG DumpType,
    _In_opt_ PPH_STRING OutputPath,
    _Out_ PPH_STRING* DumpFilePath
    );

#endif
