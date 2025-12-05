/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>

#include "mcp_process_api.h"
#include "thread_serializer.h"
#include "../common/common_serializer.h"

PVOID McpSerializeThreadList(
    _In_ PMCP_THREAD_LIST ThreadList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ThreadList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ThreadList->Count; i++)
    {
        PVOID threadJson;
        PMCP_THREAD_INFO threadInfo = &ThreadList->Threads[i];
        PPH_STRING startAddressString = NULL;

        threadJson = PhCreateJsonObject();
        if (!threadJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(threadJson, "threadId", HandleToUlong(threadInfo->ThreadId));
        PhAddJsonObjectUInt64(threadJson, "processId", HandleToUlong(threadInfo->ProcessId));
        PhAddJsonObjectInt64(threadJson, "basePriority", threadInfo->BasePriority);
        PhAddJsonObjectInt64(threadJson, "priority", threadInfo->Priority);
        PhAddJsonObjectInt64(threadJson, "kernelTime", threadInfo->KernelTime.QuadPart);
        PhAddJsonObjectInt64(threadJson, "userTime", threadInfo->UserTime.QuadPart);

        PhAddJsonArrayObject(jsonArray, threadJson);
    }

    return jsonArray;
}

PVOID McpSerializeStackTraceList(
    _In_ PMCP_STACK_TRACE_LIST StackTraceList
    )
{
    PVOID jsonObject;
    PVOID jsonArray;
    ULONG i;

    if (!StackTraceList)
        return NULL;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
    {
        PhFreeJsonObject(jsonObject);
        return NULL;
    }

    for (i = 0; i < StackTraceList->Count; i++)
    {
        PVOID traceJson;
        PMCP_STACK_TRACE_INFO trace = &StackTraceList->Traces[i];
        PVOID framesArray;
        ULONG j;

        traceJson = PhCreateJsonObject();
        if (!traceJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(traceJson, "threadId", HandleToUlong(trace->ThreadId));
        PhAddJsonObjectUInt64(traceJson, "frameCount", trace->FrameCount);
        PhAddJsonObjectUInt64(traceJson, "errorStatus", trace->ErrorStatus);

        framesArray = PhCreateJsonArray();
        if (framesArray && trace->Frames)
        {
            for (j = 0; j < trace->FrameCount; j++)
            {
                PVOID frameJson;
                PMCP_STACK_FRAME_INFO frame = &trace->Frames[j];
                PPH_STRING addressString = NULL;

                frameJson = PhCreateJsonObject();
                if (frameJson)
                {
                    addressString = McpFormatPointer(frame->Address);
                    if (addressString)
                    {
                        if (!McpAddUtf16JsonField(frameJson, "address", addressString))
                        {
                            PhDereferenceObject(addressString);
                            PhFreeJsonObject(frameJson);
                            PhFreeJsonObject(framesArray);
                            PhFreeJsonObject(traceJson);
                            PhFreeJsonObject(jsonArray);
                            return NULL;
                        }
                        PhDereferenceObject(addressString);
                    }
                    else
                    {
                        PhAddJsonObject(frameJson, "address", "");
                    }

                    if (frame->SymbolName)
                    {
                        if (!McpAddUtf16JsonField(frameJson, "symbolName", frame->SymbolName))
                        {
                            PhDereferenceObject(frameJson);
                            PhFreeJsonObject(framesArray);
                            PhFreeJsonObject(traceJson);
                            PhFreeJsonObject(jsonArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(frameJson, "symbolName", NULL);
                    }

                    if (frame->ModuleName)
                    {
                        if (!McpAddUtf16JsonField(frameJson, "moduleName", frame->ModuleName))
                        {
                            PhDereferenceObject(frameJson);
                            PhFreeJsonObject(framesArray);
                            PhFreeJsonObject(traceJson);
                            PhFreeJsonObject(jsonArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(frameJson, "moduleName", NULL);
                    }

                    PhAddJsonObjectUInt64(frameJson, "offset", frame->Offset);

                    PhAddJsonArrayObject(framesArray, frameJson);
                }
            }
        }

        PhAddJsonObjectValue(traceJson, "frames", framesArray);
        PhAddJsonArrayObject(jsonArray, traceJson);
    }

    PhAddJsonObjectValue(jsonObject, "traces", jsonArray);
    return jsonObject;
}

PVOID McpSerializeThreadWaitList(
    _In_ PMCP_THREAD_WAIT_LIST WaitList
    )
{
    PVOID jsonArray;
    ULONG i;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < WaitList->Count; i++)
    {
        PMCP_THREAD_WAIT_INFO waitInfo = &WaitList->Waits[i];
        PVOID waitJson = PhCreateJsonObject();
        if (waitJson)
        {
            PhAddJsonObjectUInt64(waitJson, "threadId", HandleToUlong(waitInfo->ThreadId));
            PhAddJsonObjectUInt64(waitJson, "processId", HandleToUlong(waitInfo->ProcessId));
            PhAddJsonObjectUInt64(waitJson, "threadState", waitInfo->ThreadState);

            // Add thread state string.
            if (waitInfo->ThreadState < MaximumThreadState && PhKThreadStateNames[waitInfo->ThreadState].Buffer)
            {
                PPH_STRING stateString = PhCreateString2(&PhKThreadStateNames[waitInfo->ThreadState]);
                if (stateString)
                {
                    if (!McpAddUtf16JsonField(waitJson, "threadStateString", stateString))
                    {
                        PhDereferenceObject(stateString);
                        PhDereferenceObject(waitJson);
                        continue;
                    }
                    PhDereferenceObject(stateString);
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "threadStateString", "");
            }

            PhAddJsonObjectUInt64(waitJson, "waitReason", waitInfo->WaitReason);

            // Add wait reason string.
            if (waitInfo->WaitReason < MaximumWaitReason && PhKWaitReasonNames[waitInfo->WaitReason].Buffer)
            {
                PPH_STRING reasonString = PhCreateString2(&PhKWaitReasonNames[waitInfo->WaitReason]);
                if (reasonString)
                {
                    if (!McpAddUtf16JsonField(waitJson, "waitReasonString", reasonString))
                    {
                        PhDereferenceObject(reasonString);
                        PhDereferenceObject(waitJson);
                        continue;
                    }
                    PhDereferenceObject(reasonString);
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "waitReasonString", "");
            }

            PhAddJsonObjectUInt64(waitJson, "waitTime", waitInfo->WaitTime);

            if (waitInfo->WaitChannel)
            {
                if (!McpAddUtf16JsonField(waitJson, "waitChannel", waitInfo->WaitChannel))
                {
                    PhDereferenceObject(waitJson);
                    continue;
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "waitChannel", NULL);
            }

            if (waitInfo->BlockedObjectHandle)
            {
                if (!McpAddUtf16JsonField(waitJson, "blockedObjectHandle", waitInfo->BlockedObjectHandle))
                {
                    PhDereferenceObject(waitJson);
                    continue;
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "blockedObjectHandle", NULL);
            }

            if (waitInfo->BlockedObjectType)
            {
                if (!McpAddUtf16JsonField(waitJson, "blockedObjectType", waitInfo->BlockedObjectType))
                {
                    PhDereferenceObject(waitJson);
                    continue;
                }
            }
            else
            {
                PhAddJsonObject(waitJson, "blockedObjectType", NULL);
            }

            PhAddJsonArrayObject(jsonArray, waitJson);
        }
    }

    return jsonArray;
}
