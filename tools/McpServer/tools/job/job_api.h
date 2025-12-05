/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_JOB_API_H
#define _TOOLS_JOB_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Job API functions
NTSTATUS McpGetJobDetails(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_JOB_INFO JobInfo
    );

NTSTATUS McpListJobMembers(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_JOB_MEMBER_LIST MemberList
    );

VOID McpFreeJobInfo(
    _Inout_ PMCP_JOB_INFO JobInfo
    );

VOID McpFreeJobMemberList(
    _Inout_ PMCP_JOB_MEMBER_LIST MemberList
    );

#endif
