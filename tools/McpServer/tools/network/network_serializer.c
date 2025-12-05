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
#include "network_serializer.h"
#include "../common/common_serializer.h"

PVOID McpSerializeNetworkConnectionList(
    _In_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ConnectionList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ConnectionList->Count; i++)
    {
        PVOID connectionJson;
        PMCP_NETWORK_CONNECTION_INFO connInfo = &ConnectionList->Connections[i];
        PPH_STRING createTimeString = NULL;

        connectionJson = PhCreateJsonObject();
        if (!connectionJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(connectionJson, "protocolType", connInfo->ProtocolType);
        PhAddJsonObjectUInt64(connectionJson, "localPort", connInfo->LocalPort);
        PhAddJsonObjectUInt64(connectionJson, "remotePort", connInfo->RemotePort);
        PhAddJsonObjectUInt64(connectionJson, "state", connInfo->State);
        PhAddJsonObjectUInt64(connectionJson, "processId", HandleToUlong(connInfo->ProcessId));

        if (!McpAddUtf16JsonField(connectionJson, "localAddress", connInfo->LocalAddress))
        {
            PhFreeJsonObject(connectionJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(connectionJson, "remoteAddress", connInfo->RemoteAddress))
        {
            PhFreeJsonObject(connectionJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Format create time as ISO-8601
        if (connInfo->CreateTime.QuadPart != 0)
        {
            createTimeString = McpFormatIso8601Time(&connInfo->CreateTime);
            if (createTimeString)
            {
                if (!McpAddUtf16JsonField(connectionJson, "createTime", createTimeString))
                {
                    PhDereferenceObject(createTimeString);
                    PhFreeJsonObject(connectionJson);
                    PhFreeJsonObject(jsonArray);
                    return NULL;
                }
                PhDereferenceObject(createTimeString);
            }
            else
            {
                PhAddJsonObject(connectionJson, "createTime", "");
            }
        }
        else
        {
            PhAddJsonObject(connectionJson, "createTime", "");
        }

        PhAddJsonArrayObject(jsonArray, connectionJson);
    }

    return jsonArray;
}
