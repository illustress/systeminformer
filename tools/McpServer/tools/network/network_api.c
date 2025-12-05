/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <netprv.h>

#include "../../mcp_process_api.h"
#include "network_api.h"

// Forward declaration for PhGetNetworkConnections (not exported in header)
BOOLEAN PhGetNetworkConnections(
    _Out_ PPH_NETWORK_CONNECTION *Connections,
    _Out_ PULONG NumberOfConnections
    );

// Helper function to convert IP endpoint to string
static PPH_STRING McpConvertIpEndpointToString(
    _In_ PPH_IP_ENDPOINT Endpoint,
    _In_ ULONG ScopeId
    )
{
    // Use reasonable buffer sizes: IPv4 with port is ~22 chars, IPv6 with port is ~65 chars
    WCHAR addressString[80];
    ULONG addressStringLength;
    NTSTATUS status;

    if (Endpoint->Address.Type == PH_NETWORK_TYPE_IPV4)
    {
        addressStringLength = RTL_NUMBER_OF(addressString);
        status = PhIpv4AddressToString(
            &Endpoint->Address.InAddr,
            (USHORT)Endpoint->Port,
            addressString,
            &addressStringLength
            );
        if (NT_SUCCESS(status))
        {
            return PhCreateStringEx(addressString, (addressStringLength - 1) * sizeof(WCHAR));
        }
    }
    else if (Endpoint->Address.Type == PH_NETWORK_TYPE_IPV6)
    {
        addressStringLength = RTL_NUMBER_OF(addressString);
        status = PhIpv6AddressToString(
            &Endpoint->Address.In6Addr,
            ScopeId,
            (USHORT)Endpoint->Port,
            addressString,
            &addressStringLength
            );
        if (NT_SUCCESS(status))
        {
            return PhCreateStringEx(addressString, (addressStringLength - 1) * sizeof(WCHAR));
        }
    }

    return NULL;
}

// Helper function to convert PH_NETWORK_CONNECTION to MCP_NETWORK_CONNECTION_INFO
static VOID McpConvertNetworkConnection(
    _In_ PPH_NETWORK_CONNECTION Connection,
    _Out_ PMCP_NETWORK_CONNECTION_INFO ConnInfo
    )
{
    memset(ConnInfo, 0, sizeof(MCP_NETWORK_CONNECTION_INFO));

    ConnInfo->ProtocolType = Connection->ProtocolType;
    ConnInfo->ProcessId = Connection->ProcessId;
    ConnInfo->State = Connection->State;
    ConnInfo->CreateTime = Connection->CreateTime;
    ConnInfo->LocalPort = Connection->LocalEndpoint.Port;
    ConnInfo->RemotePort = Connection->RemoteEndpoint.Port;

    // Convert local endpoint to string
    ConnInfo->LocalAddress = McpConvertIpEndpointToString(
        &Connection->LocalEndpoint,
        Connection->LocalScopeId
        );

    // Convert remote endpoint to string (only if not null/zero)
    if (!PhIsNullIpAddress(&Connection->RemoteEndpoint.Address))
    {
        ConnInfo->RemoteAddress = McpConvertIpEndpointToString(
            &Connection->RemoteEndpoint,
            Connection->RemoteScopeId
            );
    }
}

NTSTATUS McpListNetworkConnections(
    _In_opt_ HANDLE ProcessId,
    _Out_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    )
{
    NTSTATUS status = STATUS_SUCCESS;
    PMCP_NETWORK_CONNECTION_INFO connectionInfos = NULL;
    PPH_NETWORK_CONNECTION connections = NULL;
    ULONG numberOfConnections = 0;
    ULONG i;
    ULONG filteredCount = 0;
    BOOLEAN success;

    memset(ConnectionList, 0, sizeof(MCP_NETWORK_CONNECTION_LIST));

    // Step 1: Use System Informer SDK to get network connections directly
    // PhGetNetworkConnections uses System Informer's PhLoadLibrary and PhGetDllBaseProcedureAddress
    // internally, so it's using System Informer SDK, not raw Windows APIs
    success = PhGetNetworkConnections(&connections, &numberOfConnections);
    if (!success || numberOfConnections == 0)
    {
        return STATUS_SUCCESS;
    }

    // Step 2: Filter by ProcessId if specified
    if (ProcessId)
    {
        for (i = 0; i < numberOfConnections; i++)
        {
            if (connections[i].ProcessId == ProcessId)
                filteredCount++;
        }
    }
    else
    {
        filteredCount = numberOfConnections;
    }

    // Step 3: Allocate MCP format array
    if (filteredCount == 0)
    {
        PhFree(connections);
        return STATUS_SUCCESS;
    }

    connectionInfos = PhAllocate(filteredCount * sizeof(MCP_NETWORK_CONNECTION_INFO));
    if (!connectionInfos)
    {
        PhFree(connections);
        return STATUS_NO_MEMORY;
    }

    // Step 4: Convert PH_NETWORK_CONNECTION to MCP_NETWORK_CONNECTION_INFO
    filteredCount = 0;
    for (i = 0; i < numberOfConnections; i++)
    {
        if (ProcessId && connections[i].ProcessId != ProcessId)
            continue;

        McpConvertNetworkConnection(&connections[i], &connectionInfos[filteredCount]);
        filteredCount++;
    }

    // Step 5: Cleanup
    PhFree(connections);

    // Step 6: Success - assign to output
    ConnectionList->Connections = connectionInfos;
    ConnectionList->Count = filteredCount;

    return STATUS_SUCCESS;
}

VOID McpFreeNetworkConnectionList(
    _Inout_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    )
{
    ULONG i;

    if (!ConnectionList || !ConnectionList->Connections)
        return;

    for (i = 0; i < ConnectionList->Count; i++)
    {
        if (ConnectionList->Connections[i].LocalAddress)
            PhDereferenceObject(ConnectionList->Connections[i].LocalAddress);
        if (ConnectionList->Connections[i].RemoteAddress)
            PhDereferenceObject(ConnectionList->Connections[i].RemoteAddress);
    }

    PhFree(ConnectionList->Connections);
    ConnectionList->Connections = NULL;
    ConnectionList->Count = 0;
}
