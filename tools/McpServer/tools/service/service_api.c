/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <svcsup.h>

#include "../../mcp_process_api.h"
#include "service_api.h"

NTSTATUS McpListServicesByProcess(
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN IncludeConfig, // default false for backward compatibility
    _Out_ PMCP_SERVICE_LIST ServiceList
    )
{
    NTSTATUS status;
    LPENUM_SERVICE_STATUS_PROCESS services = NULL;
    ULONG numberOfServices = 0;
    PMCP_SERVICE_INFO serviceInfos = NULL;
    ULONG i;
    ULONG filteredCount = 0;

    memset(ServiceList, 0, sizeof(MCP_SERVICE_LIST));

    // Step 1: Enumerate all services.
    status = PhEnumServices(&services, &numberOfServices);
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Count services for the target process.
    for (i = 0; i < numberOfServices; i++)
    {
        if (UlongToHandle(services[i].ServiceStatusProcess.dwProcessId) == ProcessId)
        {
            filteredCount++;
        }
    }

    if (filteredCount == 0)
    {
        PhFree(services);
        return STATUS_SUCCESS;
    }

    // Step 3: Allocate and populate service info.
    serviceInfos = PhAllocate(filteredCount * sizeof(MCP_SERVICE_INFO));
    if (!serviceInfos)
    {
        PhFree(services);
        return STATUS_NO_MEMORY;
    }

    filteredCount = 0;
    for (i = 0; i < numberOfServices; i++)
    {
        if (UlongToHandle(services[i].ServiceStatusProcess.dwProcessId) == ProcessId)
        {
            PMCP_SERVICE_INFO serviceInfo = &serviceInfos[filteredCount];
            HANDLE serviceHandle = NULL;

            memset(serviceInfo, 0, sizeof(MCP_SERVICE_INFO));

            serviceInfo->ServiceName = PhCreateString(services[i].lpServiceName);
            if (services[i].lpDisplayName)
            {
                serviceInfo->DisplayName = PhCreateString(services[i].lpDisplayName);
            }
            serviceInfo->ProcessId = ProcessId;
            serviceInfo->State = services[i].ServiceStatusProcess.dwCurrentState;
            serviceInfo->ServiceType = services[i].ServiceStatusProcess.dwServiceType;

            // Step 4: If includeConfig is true, query additional config.
            if (IncludeConfig)
            {
            // Open service handle for config queries.
            {
                SC_HANDLE serviceHandleValue = NULL;
                status = PhOpenService(
                    &serviceHandleValue,
                    SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS,
                    services[i].lpServiceName
                    );
                serviceHandle = serviceHandleValue;
            }

                if (NT_SUCCESS(status))
                {
                    LPQUERY_SERVICE_CONFIG serviceConfig = NULL;

                    // Query basic service config.
                    status = PhGetServiceConfig(serviceHandle, &serviceConfig);
                    if (NT_SUCCESS(status) && serviceConfig)
                    {
                        if (serviceConfig->lpBinaryPathName)
                            serviceInfo->BinaryPathName = PhCreateString(serviceConfig->lpBinaryPathName);
                        serviceInfo->StartType = serviceConfig->dwStartType;
                        serviceInfo->HasStartType = TRUE;
                        serviceInfo->ErrorControl = serviceConfig->dwErrorControl;
                        serviceInfo->HasErrorControl = TRUE;
                        if (serviceConfig->lpServiceStartName && serviceConfig->lpServiceStartName[0] != L'\0')
                            serviceInfo->ServiceAccount = PhCreateString(serviceConfig->lpServiceStartName);

                        // Query dependencies.
                        if (serviceConfig->lpDependencies && serviceConfig->lpDependencies[0] != L'\0')
                        {
                            PWSTR depPtr = serviceConfig->lpDependencies;
                            ULONG depCount = 0;
                            PPH_STRING* dependencies = NULL;
                            ULONG depCapacity = 8;

                            // Count dependencies.
                            while (*depPtr != L'\0')
                            {
                                SIZE_T depLen = wcslen(depPtr);
                                if (depLen > 0)
                                    depCount++;
                                depPtr += depLen + 1;
                            }

                            if (depCount > 0)
                            {
                                dependencies = PhAllocate(depCount * sizeof(PPH_STRING));
                                if (dependencies)
                                {
                                    depPtr = serviceConfig->lpDependencies;
                                    ULONG depIdx = 0;
                                    while (*depPtr != L'\0' && depIdx < depCount)
                                    {
                                        SIZE_T depLen = wcslen(depPtr);
                                        if (depLen > 0)
                                        {
                                            dependencies[depIdx] = PhCreateString(depPtr);
                                            depIdx++;
                                        }
                                        depPtr += depLen + 1;
                                    }
                                    serviceInfo->Dependencies = dependencies;
                                    serviceInfo->DependencyCount = depIdx;
                                }
                            }

                            PhFree(serviceConfig);
                        }
                        else
                        {
                            PhFree(serviceConfig);
                        }
                    }

                    // Query service config2 for description and delayed auto-start.
                    {
                        PPH_STRING description = NULL;
                        BOOLEAN delayedAutoStart = FALSE;

                        // Get description using helper function.
                        description = PhGetServiceDescription(serviceHandle);
                        if (description)
                        {
                            serviceInfo->Description = description;
                        }

                        // Get delayed auto-start using helper function.
                        if (PhGetServiceDelayedAutoStart(serviceHandle, &delayedAutoStart))
                        {
                            serviceInfo->DelayedAutoStart = delayedAutoStart;
                            serviceInfo->HasDelayedAutoStart = TRUE;
                        }

                        // Query trigger info if available (Windows 7+).
                        // Note: Trigger info is complex, so we'll skip it for now.
                        // Could be added later if needed.
                    }

                    NtClose(serviceHandle);
                }
                // If service handle open fails, continue without config (graceful degradation).
            }

            filteredCount++;
        }
    }

    PhFree(services);

    ServiceList->Services = serviceInfos;
    ServiceList->Count = filteredCount;

    return STATUS_SUCCESS;
}

VOID McpFreeServiceList(
    _Inout_ PMCP_SERVICE_LIST ServiceList
    )
{
    ULONG i;

    if (!ServiceList || !ServiceList->Services)
        return;

    for (i = 0; i < ServiceList->Count; i++)
    {
        PMCP_SERVICE_INFO serviceInfo = &ServiceList->Services[i];

        if (serviceInfo->ServiceName)
            PhDereferenceObject(serviceInfo->ServiceName);
        if (serviceInfo->DisplayName)
            PhDereferenceObject(serviceInfo->DisplayName);
        if (serviceInfo->Description)
            PhDereferenceObject(serviceInfo->Description);
        if (serviceInfo->BinaryPathName)
            PhDereferenceObject(serviceInfo->BinaryPathName);
        if (serviceInfo->ServiceAccount)
            PhDereferenceObject(serviceInfo->ServiceAccount);
        if (serviceInfo->TriggerInfo)
            PhDereferenceObject(serviceInfo->TriggerInfo);
        if (serviceInfo->Dependencies)
        {
            ULONG j;
            for (j = 0; j < serviceInfo->DependencyCount; j++)
            {
                if (serviceInfo->Dependencies[j])
                    PhDereferenceObject(serviceInfo->Dependencies[j]);
            }
            PhFree(serviceInfo->Dependencies);
        }
    }

    PhFree(ServiceList->Services);
    ServiceList->Services = NULL;
    ServiceList->Count = 0;
}
