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
#include "handle_serializer.h"
#include "../common/common_serializer.h"

PVOID McpSerializeHandleList(
    _In_ PMCP_HANDLE_LIST HandleList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!HandleList)
        return NULL;

    // Step 1: Create JSON array with NULL check
    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < HandleList->Count; i++)
    {
        PVOID handleJson;
        PMCP_HANDLE_INFO handleInfo = &HandleList->Handles[i];

        handleJson = PhCreateJsonObject();
        if (!handleJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(handleJson, "handleValue", HandleToUlong(handleInfo->HandleValue));
        PhAddJsonObjectUInt64(handleJson, "handleType", handleInfo->HandleType);
        PhAddJsonObjectUInt64(handleJson, "accessMask", handleInfo->AccessMask);
        PhAddJsonObjectUInt64(handleJson, "processId", HandleToUlong(handleInfo->ProcessId));

        if (!McpAddUtf16JsonField(handleJson, "objectName", handleInfo->ObjectName))
        {
            PhFreeJsonObject(handleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonArrayObject(jsonArray, handleJson);
    }

    return jsonArray;
}

PVOID McpSerializeFileHandleList(
    _In_ PMCP_FILE_HANDLE_LIST FileHandleList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!FileHandleList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < FileHandleList->Count; i++)
    {
        PVOID fileHandleJson;
        PMCP_FILE_HANDLE_INFO fileHandleInfo = &FileHandleList->FileHandles[i];

        fileHandleJson = PhCreateJsonObject();
        if (!fileHandleJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(fileHandleJson, "handleValue", HandleToUlong(fileHandleInfo->HandleValue));
        PhAddJsonObjectUInt64(fileHandleJson, "processId", HandleToUlong(fileHandleInfo->ProcessId));
        PhAddJsonObjectUInt64(fileHandleJson, "accessMask", fileHandleInfo->AccessMask);
        PhAddJsonObjectUInt64(fileHandleJson, "shareMode", fileHandleInfo->ShareMode);

        if (!McpAddUtf16JsonField(fileHandleJson, "filePath", fileHandleInfo->FilePath))
        {
            PhFreeJsonObject(fileHandleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(fileHandleJson, "lockInfo", fileHandleInfo->LockInfo))
        {
            PhFreeJsonObject(fileHandleJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonArrayObject(jsonArray, fileHandleJson);
    }

    return jsonArray;
}
