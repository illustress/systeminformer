/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>

#include "../../mcp_process_api.h"
#include "performance_serializer.h"
#include "../common/common_serializer.h"

// External json-c function
extern PVOID json_object_new_boolean(_In_ BOOLEAN Value);

PVOID McpSerializePerformanceCounters(
    _In_ PMCP_PERFORMANCE_COUNTERS Counters
    )
{
    PVOID jsonObject;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    PhAddJsonObjectUInt64(jsonObject, "readOpsDelta", Counters->ReadOpsDelta);
    PhAddJsonObjectUInt64(jsonObject, "writeOpsDelta", Counters->WriteOpsDelta);
    PhAddJsonObjectUInt64(jsonObject, "otherOpsDelta", Counters->OtherOpsDelta);
    PhAddJsonObjectUInt64(jsonObject, "readBytesDelta", Counters->ReadBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "writeBytesDelta", Counters->WriteBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "otherBytesDelta", Counters->OtherBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "pageFaultsDelta", Counters->PageFaultsDelta);
    PhAddJsonObjectUInt64(jsonObject, "hardFaultsDelta", Counters->HardFaultsDelta);
    PhAddJsonObjectUInt64(jsonObject, "privateBytesDelta", Counters->PrivateBytesDelta);
    PhAddJsonObjectUInt64(jsonObject, "cpuKernelDelta", Counters->CpuKernelDelta);
    PhAddJsonObjectUInt64(jsonObject, "cpuUserDelta", Counters->CpuUserDelta);
    PhAddJsonObjectUInt64(jsonObject, "contextSwitchesDelta", Counters->ContextSwitchesDelta);

    // Always emit network counters as integers when available (even if zero).
    if (Counters->NetworkCountersAvailable)
    {
        PhAddJsonObjectUInt64(jsonObject, "bytesSent", Counters->BytesSent);
        PhAddJsonObjectUInt64(jsonObject, "bytesReceived", Counters->BytesReceived);
    }
    else
    {
        PhAddJsonObject(jsonObject, "bytesSent", NULL);
        PhAddJsonObject(jsonObject, "bytesReceived", NULL);
    }

    // Always emit disk counters as integers when available (even if zero).
    if (Counters->DiskCountersAvailable)
    {
        PhAddJsonObjectUInt64(jsonObject, "diskReadBytes", Counters->DiskReadBytes);
        PhAddJsonObjectUInt64(jsonObject, "diskWriteBytes", Counters->DiskWriteBytes);
    }
    else
    {
        PhAddJsonObject(jsonObject, "diskReadBytes", NULL);
        PhAddJsonObject(jsonObject, "diskWriteBytes", NULL);
    }

    {
        PVOID boolObj = json_object_new_boolean(Counters->ProviderInitialized);
        if (boolObj)
        {
            PhAddJsonObjectValue(jsonObject, "providerInitialized", boolObj);
        }
    }
    PhAddJsonObjectUInt64(jsonObject, "updateIntervalMs", Counters->UpdateIntervalMs);

    return jsonObject;
}
