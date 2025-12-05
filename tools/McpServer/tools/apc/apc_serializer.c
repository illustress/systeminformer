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
#include "apc_serializer.h"
#include "../common/common_serializer.h"

// External json-c function
extern PVOID json_object_new_boolean(_In_ BOOLEAN Value);

PVOID McpSerializeApcList(
    _In_ PMCP_APC_LIST ApcList
    )
{
    PVOID jsonArray;
    ULONG i;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ApcList->Count; i++)
    {
        PMCP_APC_INFO apcInfo = &ApcList->Apcs[i];
        PVOID apcJson = PhCreateJsonObject();
        if (apcJson)
        {
            PhAddJsonObjectUInt64(apcJson, "threadId", HandleToUlong(apcInfo->ThreadId));
            PhAddJsonObjectUInt64(apcJson, "processId", HandleToUlong(apcInfo->ProcessId));
            PhAddJsonObjectUInt64(apcJson, "apcType", apcInfo->ApcType);

            // Add APC type string.
            {
                PPH_STRING typeString = NULL;
                switch (apcInfo->ApcType)
                {
                case 0:
                    typeString = PhCreateString(L"User");
                    break;
                case 1:
                    typeString = PhCreateString(L"Kernel");
                    break;
                case 2:
                    typeString = PhCreateString(L"Normal");
                    break;
                case 3:
                    typeString = PhCreateString(L"Special");
                    break;
                default:
                    typeString = PhCreateString(L"Unknown");
                    break;
                }
                if (typeString)
                {
                    if (!McpAddUtf16JsonField(apcJson, "apcTypeString", typeString))
                    {
                        PhDereferenceObject(typeString);
                        PhDereferenceObject(apcJson);
                        continue;
                    }
                    PhDereferenceObject(typeString);
                }
                else
                {
                    PhAddJsonObject(apcJson, "apcTypeString", "");
                }
            }

            {
                PPH_STRING addressString = McpFormatPointer(apcInfo->RoutineAddress);
                if (addressString)
                {
                    if (!McpAddUtf16JsonField(apcJson, "routineAddress", addressString))
                    {
                        PhDereferenceObject(addressString);
                        PhDereferenceObject(apcJson);
                        continue;
                    }
                    PhDereferenceObject(addressString);
                }
                else
                {
                    PhAddJsonObject(apcJson, "routineAddress", "");
                }
            }

            if (apcInfo->NormalRoutineAddress)
            {
                PPH_STRING addressString = McpFormatPointer(apcInfo->NormalRoutineAddress);
                if (addressString)
                {
                    if (!McpAddUtf16JsonField(apcJson, "normalRoutineAddress", addressString))
                    {
                        PhDereferenceObject(addressString);
                        PhDereferenceObject(apcJson);
                        continue;
                    }
                    PhDereferenceObject(addressString);
                }
                else
                {
                    PhAddJsonObject(apcJson, "normalRoutineAddress", "");
                }
            }
            else
            {
                PhAddJsonObject(apcJson, "normalRoutineAddress", NULL);
            }

            {
                PVOID boolObj = json_object_new_boolean(apcInfo->IsPending);
                if (boolObj)
                {
                    PhAddJsonObjectValue(apcJson, "isPending", boolObj);
                }
                boolObj = json_object_new_boolean(apcInfo->IsInserted);
                if (boolObj)
                {
                    PhAddJsonObjectValue(apcJson, "isInserted", boolObj);
                }
            }

            PhAddJsonArrayObject(jsonArray, apcJson);
        }
    }

    return jsonArray;
}
