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
#include "window_serializer.h"
#include "../common/common_serializer.h"

// External json-c function
extern PVOID json_object_new_uint64(_In_ ULONG_PTR Value);

PVOID McpSerializeWindowTree(
    _In_ PMCP_WINDOW_TREE WindowTree
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!WindowTree)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < WindowTree->Count; i++)
    {
        PVOID windowJson;
        PMCP_WINDOW_INFO windowInfo = &WindowTree->Windows[i];
        PVOID childArray;
        ULONG j;

        windowJson = PhCreateJsonObject();
        if (!windowJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(windowJson, "windowHandle", windowInfo->WindowHandle);
        PhAddJsonObjectUInt64(windowJson, "processId", HandleToUlong(windowInfo->ProcessId));
        PhAddJsonObjectUInt64(windowJson, "threadId", HandleToUlong(windowInfo->ThreadId));
        PhAddJsonObjectUInt64(windowJson, "style", windowInfo->Style);
        PhAddJsonObjectUInt64(windowJson, "extendedStyle", windowInfo->ExtendedStyle);
        PhAddJsonObjectUInt64(windowJson, "parentHandle", windowInfo->ParentHandle);
        PhAddJsonObjectUInt64(windowJson, "zOrder", windowInfo->ZOrder);

        if (!McpAddUtf16JsonField(windowJson, "title", windowInfo->Title))
        {
            PhFreeJsonObject(windowJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(windowJson, "className", windowInfo->ClassName))
        {
            PhFreeJsonObject(windowJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Serialize child handles array
        childArray = PhCreateJsonArray();
        if (childArray && windowInfo->ChildHandles && windowInfo->ChildCount > 0)
        {
            for (j = 0; j < windowInfo->ChildCount; j++)
            {
                PVOID intObj = json_object_new_uint64(windowInfo->ChildHandles[j]);
                if (intObj)
                {
                    PhAddJsonArrayObject(childArray, intObj);
                }
            }
            PhAddJsonObjectValue(windowJson, "childHandles", childArray);
        }
        else if (childArray)
        {
            // Empty array if no children or allocation failed
            PhAddJsonObjectValue(windowJson, "childHandles", childArray);
        }

        PhAddJsonArrayObject(jsonArray, windowJson);
    }

    return jsonArray;
}
