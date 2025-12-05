/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_JOB_SERIALIZER_H
#define _TOOLS_JOB_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Job serializer functions
PVOID McpSerializeJobInfo(
    _In_ PMCP_JOB_INFO JobInfo
    );

PVOID McpSerializeJobMemberList(
    _In_ PMCP_JOB_MEMBER_LIST MemberList
    );

#endif
