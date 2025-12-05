/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <phconfig.h>

#include "../../mcp_process_api.h"
#include "performance_api.h"

// External variable from main.c indicating provider initialization
extern BOOLEAN McpProviderThreadStarted;

NTSTATUS McpListPerformanceCounters(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_PERFORMANCE_COUNTERS Counters
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM processItem = NULL;

    memset(Counters, 0, sizeof(MCP_PERFORMANCE_COUNTERS));

    // Step 1: Verify process provider is running.
    // Check if provider thread is started (indicates provider initialization completed).
    if (!McpProviderThreadStarted)
    {
        return STATUS_INVALID_PARAMETER; // Provider not initialized
    }

    // Step 2: Reference PH_PROCESS_ITEM for the process.
    processItem = PhReferenceProcessItem(ProcessId);
    if (!processItem)
    {
        return STATUS_NOT_FOUND;
    }

    // Step 3: Check if deltas are available.
    // Deltas require at least two provider update cycles.
    // TimeSequenceNumber starts at 0 and increments with each update.
    if (processItem->TimeSequenceNumber < 1)
    {
        // First snapshot - deltas not available yet.
        Counters->ProviderInitialized = FALSE;
        Counters->UpdateIntervalMs = 1000; // MCP_PROVIDER_INTERVAL_MS from main.c
        PhDereferenceObject(processItem);
        return STATUS_SUCCESS;
    }

    // Step 4: Extract deltas from PH_PROCESS_ITEM.
    Counters->ReadOpsDelta = processItem->IoReadCountDelta.Delta;
    Counters->WriteOpsDelta = processItem->IoWriteCountDelta.Delta;
    Counters->OtherOpsDelta = processItem->IoOtherCountDelta.Delta;
    Counters->ReadBytesDelta = processItem->IoReadDelta.Delta;
    Counters->WriteBytesDelta = processItem->IoWriteDelta.Delta;
    Counters->OtherBytesDelta = processItem->IoOtherDelta.Delta;
    Counters->PageFaultsDelta = processItem->PageFaultsDelta.Delta;
    Counters->HardFaultsDelta = processItem->HardFaultsDelta.Delta;
    Counters->PrivateBytesDelta = processItem->PrivateBytesDelta.Delta;
    Counters->CpuKernelDelta = processItem->CpuKernelDelta.Delta;
    Counters->CpuUserDelta = processItem->CpuUserDelta.Delta;
    Counters->ContextSwitchesDelta = processItem->ContextSwitchesDelta.Delta;

    // Step 5: Get provider update interval (default 1000ms).
    Counters->UpdateIntervalMs = 1000; // MCP_PROVIDER_INTERVAL_MS from main.c

    // Step 6: Extract network counters if Windows 11+.
    if (WindowsVersion >= WINDOWS_11_24H2)
    {
        Counters->BytesSent = processItem->NetworkCounters.BytesOut;
        Counters->BytesReceived = processItem->NetworkCounters.BytesIn;
        Counters->NetworkCountersAvailable = TRUE;
    }
    else
    {
        Counters->BytesSent = 0;
        Counters->BytesReceived = 0;
        Counters->NetworkCountersAvailable = FALSE;
    }

    // Step 7: Extract disk counters (always available from PH_PROCESS_ITEM).
    Counters->DiskReadBytes = processItem->DiskCounters.BytesRead;
    Counters->DiskWriteBytes = processItem->DiskCounters.BytesWritten;
    Counters->DiskCountersAvailable = TRUE;

    // Step 8: Mark as initialized.
    Counters->ProviderInitialized = TRUE;

    // Step 9: Dereference process item.
    PhDereferenceObject(processItem);

    return STATUS_SUCCESS;
}
