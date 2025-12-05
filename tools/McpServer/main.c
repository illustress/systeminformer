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
#include <excpt.h>

#include "mcp_server.h"
#include "tool_handlers.h"

#define MCP_PROVIDER_INTERVAL_MS 1000

BOOLEAN McpProviderThreadStarted = TRUE;

static LONG McpLogExceptionFilter(
    _In_opt_ PEXCEPTION_POINTERS ExceptionPointers
    )
{
    if (ExceptionPointers && ExceptionPointers->ExceptionRecord)
    {
        PVOID exceptionAddress = ExceptionPointers->ExceptionRecord->ExceptionAddress;
        MCP_DEBUG_PRINTF(
            "provider: exception 0x%08X at %p during PhProcessProviderInitialization",
            ExceptionPointers->ExceptionRecord->ExceptionCode,
            exceptionAddress
            );

        PVOID stack[16] = { 0 };
        USHORT captured = RtlCaptureStackBackTrace(0, ARRAYSIZE(stack), stack, NULL);
        for (USHORT i = 0; i < captured; i++)
        {
            MCP_DEBUG_PRINTF("provider: stack[%hu] = %p", i, stack[i]);
        }

        if (NtCurrentPeb() && NtCurrentPeb()->Ldr)
        {
            PLIST_ENTRY moduleList = &NtCurrentPeb()->Ldr->InMemoryOrderModuleList;
            for (PLIST_ENTRY entry = moduleList->Flink; entry != moduleList; entry = entry->Flink)
            {
                PLDR_DATA_TABLE_ENTRY ldrEntry = CONTAINING_RECORD(entry, LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
                PVOID base = ldrEntry->DllBase;
                ULONG size = ldrEntry->SizeOfImage;
                if (exceptionAddress >= base && exceptionAddress < (PBYTE)base + size)
                {
                    ULONG_PTR offset = (ULONG_PTR)exceptionAddress - (ULONG_PTR)base;
                    MCP_DEBUG_PRINTF(
                        "provider: exception module %wZ base %p offset 0x%Ix",
                        &ldrEntry->BaseDllName,
                        base,
                        offset
                        );
                    break;
                }
            }
        }
    }
    else
    {
        MCP_DEBUG_PRINTF("provider: exception during PhProcessProviderInitialization (no context)");
    }

    return EXCEPTION_EXECUTE_HANDLER;
}

static NTSTATUS McpInitializeProcessProvider(
    VOID
    )
{
    MCP_DEBUG_PRINTF("provider: initialization handled by embedded System Informer core");
    return STATUS_SUCCESS;
}

static VOID McpShutdownProcessProvider(
    VOID
    )
{
    MCP_DEBUG_PRINTF("provider: shutdown skipped (owned by System Informer core)");
}

INT main(
    _In_ INT argc,
    _In_ PWSTR* argv
    )
{
    NTSTATUS status;

    McpInitializeDebugLogging();
    MCP_DEBUG_PRINTF("main: start");
    MCP_DEBUG_PRINTF("main: image base %p", NtCurrentPeb()->ImageBaseAddress);

    // Set DLL directory to application directory so SystemInformer.exe can be found
    // This is needed for delay-loading SystemInformer.exe
    // Use Win32 API instead of PhGetApplicationDirectory() to avoid potential hangs
    MCP_DEBUG_PRINTF("main: getting application directory via GetModuleFileNameW()");
    {
        WCHAR modulePath[MAX_PATH];
        DWORD pathLength = GetModuleFileNameW(NULL, modulePath, MAX_PATH);
        
        if (pathLength > 0 && pathLength < MAX_PATH)
        {
            WCHAR* lastBackslash = wcsrchr(modulePath, L'\\');
            if (lastBackslash)
            {
                *lastBackslash = L'\0';
                MCP_DEBUG_PRINTF("main: setting DLL directory to %ws", modulePath);
                SetDllDirectory(modulePath);
                MCP_DEBUG_PRINTF("main: DLL directory set");
            }
            else
            {
                MCP_DEBUG_PRINTF("main: no backslash found in module path, skipping DLL directory setup");
            }
        }
        else
        {
            MCP_DEBUG_PRINTF("main: GetModuleFileNameW() failed or path too long, skipping DLL directory setup");
        }
    }

    // Initialize phlib
    MCP_DEBUG_PRINTF("main: calling PhInitializePhLib()");
    status = PhInitializePhLib(L"System Informer MCP Server");
    MCP_DEBUG_PRINTF("main: PhInitializePhLib() returned status 0x%08X", (ULONG)status);
    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("main: PhInitializePhLib() failed, exiting");
        return 1;
    }
    MCP_DEBUG_PRINTF("main: phlib initialized");

    // Initialize process provider support so SDK wrappers can resolve processes.
    MCP_DEBUG_PRINTF("main: calling McpInitializeProcessProvider()");
    status = McpInitializeProcessProvider();
    MCP_DEBUG_PRINTF("main: McpInitializeProcessProvider() returned status 0x%08X", (ULONG)status);
    if (!NT_SUCCESS(status))
    {
        MCP_DEBUG_PRINTF("main: McpInitializeProcessProvider() failed, going to cleanup");
        goto CleanupExit;
    }
    MCP_DEBUG_PRINTF("main: process provider initialized");

    // Run MCP server on stdio
    MCP_DEBUG_PRINTF("main: entering server loop");
    status = McpServerRun();
    MCP_DEBUG_PRINTF("main: McpServerRun() returned status 0x%08X", (ULONG)status);
    MCP_DEBUG_PRINTF("main: server loop exited (0x%08X)", (ULONG)status);

CleanupExit:
    McpShutdownProcessProvider();
    McpShutdownDebugLogging();
    // PhDeletePhLib() doesn't exist - cleanup is automatic

    return NT_SUCCESS(status) ? 0 : 1;
}
