/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Authors:
 *
 *     System Informer Contributors
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>
#include <provider.h>
#include <procprv.h>

#include "mcp_server.h"
#include "tool_handlers.h"

#define MCP_PROVIDER_INTERVAL_MS 1000

static PH_PROVIDER_THREAD McpProviderThread;
static PH_PROVIDER_REGISTRATION McpProcessProviderRegistration;
static BOOLEAN McpProviderRegistered = FALSE;
static BOOLEAN McpProviderThreadStarted = FALSE;

static NTSTATUS McpInitializeProcessProvider(
    VOID
    )
{
    // Initialize process provider globals.
    if (!PhProcessProviderInitialization())
        return STATUS_UNSUCCESSFUL;

    PhInitializeProviderThread(&McpProviderThread, MCP_PROVIDER_INTERVAL_MS);

    PhRegisterProvider(&McpProviderThread, PhProcessProviderUpdate, NULL, &McpProcessProviderRegistration);
    McpProviderRegistered = TRUE;
    PhSetEnabledProvider(&McpProcessProviderRegistration, TRUE);

    // Prime process snapshot before serving requests.
    PhProcessProviderUpdate(NULL);

    PhStartProviderThread(&McpProviderThread);
    McpProviderThreadStarted = TRUE;

    return STATUS_SUCCESS;
}

static VOID McpShutdownProcessProvider(
    VOID
    )
{
    if (McpProviderThreadStarted)
    {
        PhStopProviderThread(&McpProviderThread);
        McpProviderThreadStarted = FALSE;
    }

    if (McpProviderRegistered)
    {
        PhUnregisterProvider(&McpProcessProviderRegistration);
        McpProviderRegistered = FALSE;
    }

    PhDeleteProviderThread(&McpProviderThread);
}

INT main(
    _In_ INT argc,
    _In_ PWSTR* argv
    )
{
    NTSTATUS status;

    // Initialize phlib
    if (!NT_SUCCESS(status = PhInitializePhLib(L"System Informer MCP Server")))
        return 1;

    // Initialize process provider support so SDK wrappers can resolve processes.
    status = McpInitializeProcessProvider();
    if (!NT_SUCCESS(status))
        goto CleanupExit;

    // Run MCP server on stdio
    status = McpServerRun();

CleanupExit:
    McpShutdownProcessProvider();
    // PhDeletePhLib() doesn't exist - cleanup is automatic

    return NT_SUCCESS(status) ? 0 : 1;
}
