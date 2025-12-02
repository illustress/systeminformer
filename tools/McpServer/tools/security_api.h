/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_SECURITY_API_H
#define _TOOLS_SECURITY_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Security API functions
NTSTATUS McpDumpTokenInfo(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeGroups,
    _In_ BOOLEAN IncludePrivileges,
    _In_ BOOLEAN IncludeAppContainer,
    _Out_ PMCP_TOKEN_INFO TokenInfo
    );

VOID McpFreeTokenInfo(
    _Inout_ PMCP_TOKEN_INFO TokenInfo
    );

#endif
