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
#include "service_serializer.h"
#include "../common/common_serializer.h"

// External json-c functions
extern PVOID PhCreateJsonStringObject(_In_ PCSTR Value);
extern PVOID json_object_new_boolean(_In_ BOOLEAN Value);

PVOID McpSerializeServiceList(
    _In_ PMCP_SERVICE_LIST ServiceList
    )
{
    PVOID jsonArray;
    ULONG i;

    if (!ServiceList)
        return NULL;

    jsonArray = PhCreateJsonArray();
    if (!jsonArray)
        return NULL;

    for (i = 0; i < ServiceList->Count; i++)
    {
        PVOID serviceJson;
        PMCP_SERVICE_INFO serviceInfo = &ServiceList->Services[i];

        serviceJson = PhCreateJsonObject();
        if (!serviceJson)
        {
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        PhAddJsonObjectUInt64(serviceJson, "processId", HandleToUlong(serviceInfo->ProcessId));
        PhAddJsonObjectUInt64(serviceJson, "state", serviceInfo->State);
        PhAddJsonObjectUInt64(serviceJson, "serviceType", serviceInfo->ServiceType);

        if (!McpAddUtf16JsonField(serviceJson, "serviceName", serviceInfo->ServiceName))
        {
            PhFreeJsonObject(serviceJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        if (!McpAddUtf16JsonField(serviceJson, "displayName", serviceInfo->DisplayName))
        {
            PhFreeJsonObject(serviceJson);
            PhFreeJsonObject(jsonArray);
            return NULL;
        }

        // Add optional config fields (only if not NULL to maintain backward compatibility).
        if (serviceInfo->Description)
        {
            if (!McpAddUtf16JsonField(serviceJson, "description", serviceInfo->Description))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        if (serviceInfo->BinaryPathName)
        {
            if (!McpAddUtf16JsonField(serviceJson, "binaryPathName", serviceInfo->BinaryPathName))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        if (serviceInfo->HasStartType)
        {
            PhAddJsonObjectUInt64(serviceJson, "startType", serviceInfo->StartType);
        }

        if (serviceInfo->HasErrorControl)
        {
            PhAddJsonObjectUInt64(serviceJson, "errorControl", serviceInfo->ErrorControl);
        }

        if (serviceInfo->Dependencies && serviceInfo->DependencyCount > 0)
        {
            PVOID dependenciesArray = PhCreateJsonArray();
            if (dependenciesArray)
            {
                ULONG j;
                for (j = 0; j < serviceInfo->DependencyCount; j++)
                {
                    if (serviceInfo->Dependencies[j])
                    {
                        // Convert UTF-16 to UTF-8 for JSON string object
                        SIZE_T utf8Length = 0;
                        PSTR utf8Buffer = NULL;
                        PVOID depStringJson = NULL;

                        if (NT_SUCCESS(PhConvertUtf16ToUtf8Size(&utf8Length, PhGetString(serviceInfo->Dependencies[j]), serviceInfo->Dependencies[j]->Length)))
                        {
                            utf8Buffer = PhAllocate(utf8Length);
                            if (utf8Buffer)
                            {
                                if (NT_SUCCESS(PhConvertUtf16ToUtf8Buffer(utf8Buffer, utf8Length, NULL, PhGetString(serviceInfo->Dependencies[j]), serviceInfo->Dependencies[j]->Length)))
                                {
                                    depStringJson = PhCreateJsonStringObject(utf8Buffer);
                                    if (depStringJson)
                                    {
                                        PhAddJsonArrayObject(dependenciesArray, depStringJson);
                                    }
                                }
                                PhFree(utf8Buffer);
                            }
                        }
                    }
                }
            }
            PhAddJsonObjectValue(serviceJson, "dependencies", dependenciesArray);
        }

        if (serviceInfo->ServiceAccount)
        {
            if (!McpAddUtf16JsonField(serviceJson, "serviceAccount", serviceInfo->ServiceAccount))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        // DelayedAutoStart is only emitted if it was successfully retrieved.
        if (serviceInfo->HasDelayedAutoStart)
        {
            PVOID boolObj = json_object_new_boolean(serviceInfo->DelayedAutoStart);
            if (boolObj)
            {
                PhAddJsonObjectValue(serviceJson, "delayedAutoStart", boolObj);
            }
        }

        if (serviceInfo->TriggerInfo)
        {
            if (!McpAddUtf16JsonField(serviceJson, "triggerInfo", serviceInfo->TriggerInfo))
            {
                PhFreeJsonObject(serviceJson);
                PhFreeJsonObject(jsonArray);
                return NULL;
            }
        }

        PhAddJsonArrayObject(jsonArray, serviceJson);
    }

    return jsonArray;
}
