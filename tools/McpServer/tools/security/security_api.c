/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <lsasup.h>
#include <phconfig.h>

#include "../../mcp_process_api.h"
#include "security_api.h"

NTSTATUS McpDumpTokenInfo(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeGroups,
    _In_ BOOLEAN IncludePrivileges,
    _In_ BOOLEAN IncludeAppContainer,
    _Out_ PMCP_TOKEN_INFO TokenInfo
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    HANDLE tokenHandle = NULL;
    PH_TOKEN_USER tokenUser;
    PH_TOKEN_OWNER tokenOwner;
    PTOKEN_PRIMARY_GROUP tokenPrimaryGroup = NULL;
    PTOKEN_GROUPS tokenGroups = NULL;
    PTOKEN_PRIVILEGES tokenPrivileges = NULL;
    PH_INTEGRITY_LEVEL integrityLevel;
    PPH_STRINGREF integrityString = NULL;
    TOKEN_ELEVATION_TYPE elevationType;
    BOOLEAN isElevated = FALSE;
    PTOKEN_GROUPS tokenCapabilities = NULL;
    PMCP_TOKEN_GROUP_INFO groupInfos = NULL;
    PMCP_TOKEN_PRIVILEGE_INFO privilegeInfos = NULL;
    PMCP_TOKEN_CAPABILITY_INFO capabilityInfos = NULL;
    ULONG i;

    memset(TokenInfo, 0, sizeof(MCP_TOKEN_INFO));

    // Step 1: Open process
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Open process token
    status = PhOpenProcessToken(
        processHandle,
        TOKEN_QUERY,
        &tokenHandle
        );
    if (!NT_SUCCESS(status))
    {
        NtClose(processHandle);
        return status;
    }

    // Step 3: Query basic token information (always included)
    memset(&tokenUser, 0, sizeof(tokenUser));
    status = PhGetTokenUser(tokenHandle, &tokenUser);
    if (NT_SUCCESS(status))
    {
        TokenInfo->UserSid = PhSidToStringSid(tokenUser.User.Sid);
        TokenInfo->UserName = PhGetSidFullName(tokenUser.User.Sid, TRUE, NULL);
    }

    memset(&tokenOwner, 0, sizeof(tokenOwner));
    status = PhGetTokenOwner(tokenHandle, &tokenOwner);
    if (NT_SUCCESS(status))
    {
        TokenInfo->OwnerSid = PhSidToStringSid(tokenOwner.Owner.Sid);
        TokenInfo->OwnerName = PhGetSidFullName(tokenOwner.Owner.Sid, TRUE, NULL);
    }

    status = PhGetTokenPrimaryGroup(tokenHandle, &tokenPrimaryGroup);
    if (NT_SUCCESS(status) && tokenPrimaryGroup)
    {
        TokenInfo->PrimaryGroupSid = PhSidToStringSid(tokenPrimaryGroup->PrimaryGroup);
        TokenInfo->PrimaryGroupName = PhGetSidFullName(tokenPrimaryGroup->PrimaryGroup, TRUE, NULL);
        PhFree(tokenPrimaryGroup);
    }

    status = PhGetTokenIntegrityLevelEx(tokenHandle, &integrityLevel, &integrityString);
    if (NT_SUCCESS(status))
    {
            TokenInfo->IntegrityLevel = integrityLevel;
        if (integrityString)
        {
            TokenInfo->IntegrityLevelString = PhCreateStringEx(integrityString->Buffer, integrityString->Length);
        }
    }

    status = PhGetTokenElevationType(tokenHandle, &elevationType);
    if (NT_SUCCESS(status))
    {
        TokenInfo->ElevationType = elevationType;
    }

    status = PhGetTokenElevation(tokenHandle, &isElevated);
    if (NT_SUCCESS(status))
    {
        TokenInfo->IsElevated = isElevated;
    }

    // Step 4: Query optional token information (only if flags set)
    if (IncludeGroups)
    {
        status = PhGetTokenGroups(tokenHandle, &tokenGroups);
        if (NT_SUCCESS(status) && tokenGroups)
        {
            TokenInfo->GroupCount = tokenGroups->GroupCount;
            if (TokenInfo->GroupCount > 0)
            {
                groupInfos = PhAllocate(TokenInfo->GroupCount * sizeof(MCP_TOKEN_GROUP_INFO));
                if (groupInfos)
                {
                    for (i = 0; i < tokenGroups->GroupCount; i++)
                    {
                        groupInfos[i].Sid = PhSidToStringSid(tokenGroups->Groups[i].Sid);
                        groupInfos[i].Name = PhGetSidFullName(tokenGroups->Groups[i].Sid, TRUE, NULL);
                        groupInfos[i].Attributes = tokenGroups->Groups[i].Attributes;
                    }
                    TokenInfo->Groups = groupInfos;
                }
                else
                {
                    // Allocation failed, but continue with partial result
                    TokenInfo->GroupCount = 0;
                }
            }
            PhFree(tokenGroups);
        }
    }

    if (IncludePrivileges)
    {
        status = PhGetTokenPrivileges(tokenHandle, &tokenPrivileges);
        if (NT_SUCCESS(status) && tokenPrivileges)
        {
            TokenInfo->PrivilegeCount = tokenPrivileges->PrivilegeCount;
            if (TokenInfo->PrivilegeCount > 0)
            {
                privilegeInfos = PhAllocate(TokenInfo->PrivilegeCount * sizeof(MCP_TOKEN_PRIVILEGE_INFO));
                if (privilegeInfos)
                {
                    for (i = 0; i < tokenPrivileges->PrivilegeCount; i++)
                    {
                        PPH_STRING privilegeName = NULL;

                        status = PhLookupPrivilegeName(&tokenPrivileges->Privileges[i].Luid, &privilegeName);
                        if (NT_SUCCESS(status) && privilegeName)
                        {
                            privilegeInfos[i].Name = privilegeName; // Already referenced
                        }
                        else
                        {
                            // Fallback to LUID string (format as HighPart:LowPart)
                            WCHAR luidBuffer[64];
                            swprintf_s(luidBuffer, ARRAYSIZE(luidBuffer), L"%08x:%08x",
                                tokenPrivileges->Privileges[i].Luid.HighPart,
                                tokenPrivileges->Privileges[i].Luid.LowPart);
                            privilegeInfos[i].Name = PhCreateString(luidBuffer);
                        }
                        privilegeInfos[i].Attributes = tokenPrivileges->Privileges[i].Attributes;
                    }
                    TokenInfo->Privileges = privilegeInfos;
                }
                else
                {
                    // Allocation failed, but continue with partial result
                    TokenInfo->PrivilegeCount = 0;
                }
            }
            PhFree(tokenPrivileges);
        }
    }

    if (IncludeAppContainer)
    {
        // Check Windows version (Windows 8+)
        if (WindowsVersion >= WINDOWS_8)
        {
            PH_TOKEN_APPCONTAINER appContainer;

            status = PhGetTokenAppContainerSid(tokenHandle, &appContainer);
            if (NT_SUCCESS(status) && appContainer.AppContainer.Sid)
            {
                TokenInfo->AppContainerSid = PhSidToStringSid(appContainer.AppContainer.Sid);
            }

            status = PhQueryTokenVariableSize(tokenHandle, TokenCapabilities, (PVOID*)&tokenCapabilities);
            if (NT_SUCCESS(status) && tokenCapabilities)
            {
                TokenInfo->CapabilityCount = tokenCapabilities->GroupCount;
                if (TokenInfo->CapabilityCount > 0)
                {
                    capabilityInfos = PhAllocate(TokenInfo->CapabilityCount * sizeof(MCP_TOKEN_CAPABILITY_INFO));
                    if (capabilityInfos)
                    {
                        for (i = 0; i < tokenCapabilities->GroupCount; i++)
                        {
                            capabilityInfos[i].Sid = PhSidToStringSid(tokenCapabilities->Groups[i].Sid);
                            capabilityInfos[i].Attributes = tokenCapabilities->Groups[i].Attributes;
                        }
                        TokenInfo->Capabilities = capabilityInfos;
                    }
                    else
                    {
                        TokenInfo->CapabilityCount = 0;
                    }
                }
                PhFree(tokenCapabilities);
            }
        }
        // On Windows 7 or earlier, AppContainer fields remain NULL (graceful degradation)
    }

    // Cleanup
    NtClose(tokenHandle);
    NtClose(processHandle);

    return STATUS_SUCCESS;
}

VOID McpFreeTokenInfo(
    _Inout_ PMCP_TOKEN_INFO TokenInfo
    )
{
    ULONG i;

    if (!TokenInfo)
        return;

    if (TokenInfo->UserSid)
        PhDereferenceObject(TokenInfo->UserSid);
    if (TokenInfo->UserName)
        PhDereferenceObject(TokenInfo->UserName);
    if (TokenInfo->OwnerSid)
        PhDereferenceObject(TokenInfo->OwnerSid);
    if (TokenInfo->OwnerName)
        PhDereferenceObject(TokenInfo->OwnerName);
    if (TokenInfo->PrimaryGroupSid)
        PhDereferenceObject(TokenInfo->PrimaryGroupSid);
    if (TokenInfo->PrimaryGroupName)
        PhDereferenceObject(TokenInfo->PrimaryGroupName);
    if (TokenInfo->IntegrityLevelString)
        PhDereferenceObject(TokenInfo->IntegrityLevelString);

    if (TokenInfo->Groups)
    {
        for (i = 0; i < TokenInfo->GroupCount; i++)
        {
            if (TokenInfo->Groups[i].Sid)
                PhDereferenceObject(TokenInfo->Groups[i].Sid);
            if (TokenInfo->Groups[i].Name)
                PhDereferenceObject(TokenInfo->Groups[i].Name);
        }
        PhFree(TokenInfo->Groups);
    }

    if (TokenInfo->Privileges)
    {
        for (i = 0; i < TokenInfo->PrivilegeCount; i++)
        {
            if (TokenInfo->Privileges[i].Name)
                PhDereferenceObject(TokenInfo->Privileges[i].Name);
        }
        PhFree(TokenInfo->Privileges);
    }

    if (TokenInfo->AppContainerSid)
        PhDereferenceObject(TokenInfo->AppContainerSid);

    if (TokenInfo->Capabilities)
    {
        for (i = 0; i < TokenInfo->CapabilityCount; i++)
        {
            if (TokenInfo->Capabilities[i].Sid)
                PhDereferenceObject(TokenInfo->Capabilities[i].Sid);
        }
        PhFree(TokenInfo->Capabilities);
    }

    memset(TokenInfo, 0, sizeof(MCP_TOKEN_INFO));
}
