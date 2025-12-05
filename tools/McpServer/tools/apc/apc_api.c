/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <kphuser.h>

#include "../../mcp_process_api.h"
#include "apc_api.h"

NTSTATUS McpEnumerateApcQueue(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_APC_LIST ApcList
    )
{
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(ThreadId);

    memset(ApcList, 0, sizeof(MCP_APC_LIST));

    // Step 1: Check if KPH is available.
    if (!KphCommsIsConnected())
    {
        return STATUS_NOT_IMPLEMENTED; // "APC enumeration requires KPH driver"
    }

    // Step 2: Check if KPH message KphMsgQueryThreadApcQueue exists.
    // The message does not exist in kphmsg.h, so return not implemented.
    // Phase 2: After KPH extension, check for message ID and implement full functionality.
    return STATUS_NOT_IMPLEMENTED; // "KPH message KphMsgQueryThreadApcQueue not available - KPH extension required (see Phase 2)"
}

VOID McpFreeApcList(
    _Inout_ PMCP_APC_LIST ApcList
    )
{
    if (!ApcList || !ApcList->Apcs)
        return;

    PhFree(ApcList->Apcs);
    ApcList->Apcs = NULL;
    ApcList->Count = 0;
}
