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
#include "security_serializer.h"
#include "../common/common_serializer.h"

PVOID McpSerializeTokenInfo(
    _In_ PMCP_TOKEN_INFO TokenInfo
    )
{
    PVOID jsonObject;
    ULONG i;

    if (!TokenInfo)
        return NULL;

    jsonObject = PhCreateJsonObject();
    if (!jsonObject)
        return NULL;

    if (TokenInfo->UserSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "userSid", TokenInfo->UserSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "userSid", "");

    if (TokenInfo->UserName)
    {
        if (!McpAddUtf16JsonField(jsonObject, "userName", TokenInfo->UserName))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "userName", NULL);

    if (TokenInfo->OwnerSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "ownerSid", TokenInfo->OwnerSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "ownerSid", "");

    if (TokenInfo->OwnerName)
    {
        if (!McpAddUtf16JsonField(jsonObject, "ownerName", TokenInfo->OwnerName))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "ownerName", NULL);

    if (TokenInfo->PrimaryGroupSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "primaryGroupSid", TokenInfo->PrimaryGroupSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "primaryGroupSid", "");

    if (TokenInfo->PrimaryGroupName)
    {
        if (!McpAddUtf16JsonField(jsonObject, "primaryGroupName", TokenInfo->PrimaryGroupName))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "primaryGroupName", NULL);

    if (TokenInfo->Groups)
    {
        PVOID groupsArray = PhCreateJsonArray();
        if (groupsArray)
        {
            for (i = 0; i < TokenInfo->GroupCount; i++)
            {
                PVOID groupJson = PhCreateJsonObject();
                if (groupJson)
                {
                    if (TokenInfo->Groups[i].Sid)
                    {
                        if (!McpAddUtf16JsonField(groupJson, "sid", TokenInfo->Groups[i].Sid))
                        {
                            PhDereferenceObject(groupJson);
                            PhFreeJsonObject(groupsArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(groupJson, "sid", "");
                    }

                    if (TokenInfo->Groups[i].Name)
                    {
                        if (!McpAddUtf16JsonField(groupJson, "name", TokenInfo->Groups[i].Name))
                        {
                            PhDereferenceObject(groupJson);
                            PhFreeJsonObject(groupsArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(groupJson, "name", NULL);
                    }

                    PhAddJsonObjectUInt64(groupJson, "attributes", TokenInfo->Groups[i].Attributes);

                    PhAddJsonArrayObject(groupsArray, groupJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "groups", groupsArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "groups", NULL);
    }

    if (TokenInfo->Privileges)
    {
        PVOID privilegesArray = PhCreateJsonArray();
        if (privilegesArray)
        {
            for (i = 0; i < TokenInfo->PrivilegeCount; i++)
            {
                PVOID privilegeJson = PhCreateJsonObject();
                if (privilegeJson)
                {
                    if (TokenInfo->Privileges[i].Name)
                    {
                        if (!McpAddUtf16JsonField(privilegeJson, "name", TokenInfo->Privileges[i].Name))
                        {
                            PhDereferenceObject(privilegeJson);
                            PhFreeJsonObject(privilegesArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(privilegeJson, "name", "");
                    }

                    PhAddJsonObjectUInt64(privilegeJson, "attributes", TokenInfo->Privileges[i].Attributes);

                    PhAddJsonArrayObject(privilegesArray, privilegeJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "privileges", privilegesArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "privileges", NULL);
    }

    PhAddJsonObjectUInt64(jsonObject, "integrityLevel", TokenInfo->IntegrityLevel.Level);

    if (TokenInfo->IntegrityLevelString)
    {
        if (!McpAddUtf16JsonField(jsonObject, "integrityLevelString", TokenInfo->IntegrityLevelString))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "integrityLevelString", "");

    PhAddJsonObjectUInt64(jsonObject, "elevationType", TokenInfo->ElevationType);
    PhAddJsonObjectInt64(jsonObject, "isElevated", TokenInfo->IsElevated ? 1 : 0);

    if (TokenInfo->AppContainerSid)
    {
        if (!McpAddUtf16JsonField(jsonObject, "appContainerSid", TokenInfo->AppContainerSid))
        {
            PhFreeJsonObject(jsonObject);
            return NULL;
        }
    }
    else
        PhAddJsonObject(jsonObject, "appContainerSid", NULL);

    if (TokenInfo->Capabilities)
    {
        PVOID capabilitiesArray = PhCreateJsonArray();
        if (capabilitiesArray)
        {
            for (i = 0; i < TokenInfo->CapabilityCount; i++)
            {
                PVOID capabilityJson = PhCreateJsonObject();
                if (capabilityJson)
                {
                    if (TokenInfo->Capabilities[i].Sid)
                    {
                        if (!McpAddUtf16JsonField(capabilityJson, "sid", TokenInfo->Capabilities[i].Sid))
                        {
                            PhDereferenceObject(capabilityJson);
                            PhFreeJsonObject(capabilitiesArray);
                            PhFreeJsonObject(jsonObject);
                            return NULL;
                        }
                    }
                    else
                    {
                        PhAddJsonObject(capabilityJson, "sid", "");
                    }

                    PhAddJsonObjectUInt64(capabilityJson, "attributes", TokenInfo->Capabilities[i].Attributes);

                    PhAddJsonArrayObject(capabilitiesArray, capabilityJson);
                }
            }
        }
        PhAddJsonObjectValue(jsonObject, "capabilities", capabilitiesArray);
    }
    else
    {
        PhAddJsonObject(jsonObject, "capabilities", NULL);
    }

    return jsonObject;
}
