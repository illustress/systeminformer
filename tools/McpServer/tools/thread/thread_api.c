/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <procprv.h>
#include <kphuser.h>

#include "../../mcp_process_api.h"
#include "thread_api.h"

// Context structure for thread enumeration callback
typedef struct _MCP_ENUM_THREAD_CONTEXT
{
    PMCP_THREAD_INFO Threads;
    ULONG* Count;
    ULONG* Capacity;
} MCP_ENUM_THREAD_CONTEXT, *PMCP_ENUM_THREAD_CONTEXT;

// Thread enumeration callback (file scope for MSVC compatibility)
_Function_class_(PH_ENUM_NEXT_THREAD)
static NTSTATUS NTAPI McpEnumThreadCallback(
    _In_ HANDLE ThreadHandle,
    _In_opt_ PVOID Context
    )
{
    NTSTATUS status;
    PMCP_ENUM_THREAD_CONTEXT enumContext = Context;
    PMCP_THREAD_INFO threadInfo;
    THREAD_BASIC_INFORMATION basicInfo;
    KERNEL_USER_TIMES timesInfo;

    // Step 1: Resize array if needed.
    if (*enumContext->Count >= *enumContext->Capacity)
    {
        ULONG newCapacity = *enumContext->Capacity * 2;
        PMCP_THREAD_INFO newThreads = PhReAllocate(enumContext->Threads, newCapacity * sizeof(MCP_THREAD_INFO));
        if (!newThreads)
            return STATUS_NO_MEMORY;
        enumContext->Threads = newThreads;
        *enumContext->Capacity = newCapacity;
    }

    threadInfo = &enumContext->Threads[*enumContext->Count];
    memset(threadInfo, 0, sizeof(MCP_THREAD_INFO));

    // Step 2: Get thread basic information.
    status = PhGetThreadBasicInformation(ThreadHandle, &basicInfo);
    if (NT_SUCCESS(status))
    {
        threadInfo->ThreadId = basicInfo.ClientId.UniqueThread;
        threadInfo->ProcessId = basicInfo.ClientId.UniqueProcess;
        threadInfo->BasePriority = basicInfo.BasePriority;
        threadInfo->Priority = basicInfo.Priority;
        // Note: State, WaitReason, StartAddress, and ContextSwitches are not available
        // in THREAD_BASIC_INFORMATION - they would require additional queries
    }

    // Step 3: Get thread times using NtQueryInformationThread.
    if (NT_SUCCESS(NtQueryInformationThread(
        ThreadHandle,
        ThreadTimes,
        &timesInfo,
        sizeof(timesInfo),
        NULL
        )))
    {
        threadInfo->KernelTime = timesInfo.KernelTime;
        threadInfo->UserTime = timesInfo.UserTime;
    }

    (*enumContext->Count)++;
    return STATUS_SUCCESS;
}

NTSTATUS McpListThreads(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_THREAD_LIST ThreadList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    ULONG threadCount = 0;
    ULONG threadCapacity = 16;
    PMCP_THREAD_INFO threads = NULL;
    MCP_THREAD_LIST tempList;

    memset(ThreadList, 0, sizeof(MCP_THREAD_LIST));
    memset(&tempList, 0, sizeof(tempList));

    // Step 1: Open process with required access rights.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        // Try with limited information access.
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_LIMITED_INFORMATION,
            ProcessId
            );
    }

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Allocate initial thread array.
    threads = PhAllocate(threadCapacity * sizeof(MCP_THREAD_INFO));
    if (!threads)
    {
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }

    // Step 3: Enumerate threads using callback pattern.
    {
        MCP_ENUM_THREAD_CONTEXT context;
        context.Threads = threads;
        context.Count = &threadCount;
        context.Capacity = &threadCapacity;

        status = PhEnumNextThread(
            processHandle,
            NULL,
            THREAD_QUERY_INFORMATION,
            McpEnumThreadCallback,
            &context
            );

        threads = context.Threads;
        threadCount = *context.Count;
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status) && status != STATUS_NO_MORE_ENTRIES)
    {
        if (threads)
            PhFree(threads);
        return status;
    }

    // Step 4: Success - assign to output.
    ThreadList->Threads = threads;
    ThreadList->Count = threadCount;

    return STATUS_SUCCESS;
}

VOID McpFreeThreadList(
    _Inout_ PMCP_THREAD_LIST ThreadList
    )
{
    if (!ThreadList || !ThreadList->Threads)
        return;

    PhFree(ThreadList->Threads);
    ThreadList->Threads = NULL;
    ThreadList->Count = 0;
}

NTSTATUS McpCaptureThreadStack(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _In_ ULONG MaxFrames,
    _In_ BOOLEAN IncludeSymbols,
    _Out_ PMCP_STACK_TRACE_LIST StackTraceList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    HANDLE tokenHandle = NULL;
    BOOLEAN hasSeDebugPrivilege = FALSE;
    BOOLEAN isWow64Process = FALSE;
    BOOLEAN isWow64Server = FALSE;
    MCP_THREAD_LIST threadList;
    PMCP_STACK_TRACE_INFO traces = NULL;
    ULONG traceCount = 0;
    ULONG traceCapacity = 0;
    ULONG i;

    memset(StackTraceList, 0, sizeof(MCP_STACK_TRACE_LIST));

    // Step 1: Check if SeDebugPrivilege is enabled
    status = PhOpenProcessToken(
        NtCurrentProcess(),
        TOKEN_QUERY,
        &tokenHandle
        );
    if (NT_SUCCESS(status))
    {
        hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
        NtClose(tokenHandle);
    }

    // Step 2: Open process
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_SUSPEND_RESUME | PROCESS_VM_READ,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    // Step 3: Detect process bitness
    status = PhGetProcessIsWow64(processHandle, &isWow64Process);
    if (!NT_SUCCESS(status))
    {
        NtClose(processHandle);
        return status;
    }

#ifdef _WIN64
    isWow64Server = FALSE;
#else
    isWow64Server = TRUE;
#endif

    // Check bitness mismatch: 32-bit server cannot walk 64-bit process
    if (isWow64Server && !isWow64Process)
    {
        NtClose(processHandle);
        return STATUS_INVALID_PARAMETER; // Bitness mismatch
    }

    // Step 4: Try KPH first if available
    {
        BOOLEAN kphAvailable = FALSE;

        // Check if KPH is available
        if (KphCommsIsConnected())
        {
            kphAvailable = TRUE;
        }

        if (kphAvailable)
        {
            // Use KPH for stack capture (no thread suspension needed)
            if (ThreadId)
            {
                // Single thread
                HANDLE threadHandle = NULL;
                PVOID* backTrace = NULL;
                ULONG capturedFrames = 0;

                status = PhOpenThread(
                    &threadHandle,
                    THREAD_QUERY_INFORMATION,
                    ThreadId
                    );
                if (NT_SUCCESS(status))
                {
                    backTrace = PhAllocate(MaxFrames * sizeof(PVOID));
                    if (backTrace)
                    {
                        status = KphCaptureStackBackTraceThread(
                            threadHandle,
                            0, // FramesToSkip
                            MaxFrames,
                            backTrace,
                            &capturedFrames,
                            NULL, // BackTraceHash
                            0 // Flags
                            );

                        if (NT_SUCCESS(status) && capturedFrames > 0)
                        {
                            traceCapacity = 1;
                            traces = PhAllocate(sizeof(MCP_STACK_TRACE_INFO));
                            if (traces)
                            {
                                PMCP_STACK_FRAME_INFO frames = NULL;

                                frames = PhAllocate(capturedFrames * sizeof(MCP_STACK_FRAME_INFO));
                                if (frames)
                                {
                                    ULONG j;

                                    memset(frames, 0, capturedFrames * sizeof(MCP_STACK_FRAME_INFO));

                                    for (j = 0; j < capturedFrames; j++)
                                    {
                                        frames[j].Address = backTrace[j];

                                        // Symbol resolution if requested
                                        if (IncludeSymbols)
                                        {
                                            // TODO: Implement symbol resolution using PhGetSymbolFromAddress
                                            // For now, just store the address
                                        }
                                    }

                                    traces[0].ThreadId = ThreadId;
                                    traces[0].Frames = frames;
                                    traces[0].FrameCount = capturedFrames;
                                    traces[0].ErrorStatus = STATUS_SUCCESS;
                                    traceCount = 1;
                                }
                                else
                                {
                                    PhFree(traces);
                                    traces = NULL;
                                    status = STATUS_NO_MEMORY;
                                }
                            }
                            else
                            {
                                status = STATUS_NO_MEMORY;
                            }
                        }

                        PhFree(backTrace);
                    }

                    NtClose(threadHandle);
                }
            }
            else
            {
                // All threads - enumerate and capture for each
                memset(&threadList, 0, sizeof(threadList));
                status = McpListThreads(ProcessId, &threadList);
                if (NT_SUCCESS(status) && threadList.Count > 0)
                {
                    traceCapacity = threadList.Count;
                    traces = PhAllocate(traceCapacity * sizeof(MCP_STACK_TRACE_INFO));
                    if (traces)
                    {
                        memset(traces, 0, traceCapacity * sizeof(MCP_STACK_TRACE_INFO));

                        for (i = 0; i < threadList.Count; i++)
                        {
                            HANDLE threadHandle = NULL;
                            PVOID* backTrace = NULL;
                            ULONG capturedFrames = 0;

                            status = PhOpenThread(
                                &threadHandle,
                                THREAD_QUERY_INFORMATION,
                                threadList.Threads[i].ThreadId
                                );
                            if (NT_SUCCESS(status))
                            {
                                backTrace = PhAllocate(MaxFrames * sizeof(PVOID));
                                if (backTrace)
                                {
                                    NTSTATUS captureStatus;

                                    captureStatus = KphCaptureStackBackTraceThread(
                                        threadHandle,
                                        0,
                                        MaxFrames,
                                        backTrace,
                                        &capturedFrames,
                                        NULL,
                                        0
                                        );

                                    if (NT_SUCCESS(captureStatus) && capturedFrames > 0)
                                    {
                                        PMCP_STACK_FRAME_INFO frames = NULL;

                                        frames = PhAllocate(capturedFrames * sizeof(MCP_STACK_FRAME_INFO));
                                        if (frames)
                                        {
                                            ULONG j;

                                            memset(frames, 0, capturedFrames * sizeof(MCP_STACK_FRAME_INFO));

                                            for (j = 0; j < capturedFrames; j++)
                                            {
                                                frames[j].Address = backTrace[j];
                                            }

                                            traces[traceCount].ThreadId = threadList.Threads[i].ThreadId;
                                            traces[traceCount].Frames = frames;
                                            traces[traceCount].FrameCount = capturedFrames;
                                            traces[traceCount].ErrorStatus = STATUS_SUCCESS;
                                            traceCount++;
                                        }
                                    }
                                    else
                                    {
                                        traces[traceCount].ThreadId = threadList.Threads[i].ThreadId;
                                        traces[traceCount].ErrorStatus = captureStatus;
                                        traceCount++;
                                    }

                                    PhFree(backTrace);
                                }

                                NtClose(threadHandle);
                            }
                        }
                    }
                    else
                    {
                        status = STATUS_NO_MEMORY;
                    }

                    McpFreeThreadList(&threadList);
                }
            }

            if (NT_SUCCESS(status))
            {
                StackTraceList->Traces = traces;
                StackTraceList->Count = traceCount;
                NtClose(processHandle);
                return STATUS_SUCCESS;
            }
            // If KPH failed, fall through to user-mode stack walking
        }
    }

    // Step 5: Fallback to user-mode stack walking (requires SeDebugPrivilege)
    if (!hasSeDebugPrivilege)
    {
        NtClose(processHandle);
        return STATUS_PRIVILEGE_NOT_HELD; // Explicit error, don't return empty frames
    }

    // User-mode stack walking with thread suspension is complex and requires dbghelp.dll
    // For now, return not implemented (can be enhanced later)
    NtClose(processHandle);
    return STATUS_NOT_IMPLEMENTED; // User-mode stack walking not yet implemented
}

// Free function for stack trace list
VOID McpFreeStackTraceList(
    _Inout_ PMCP_STACK_TRACE_LIST StackTraceList
    )
{
    ULONG i, j;

    if (!StackTraceList || !StackTraceList->Traces)
        return;

    for (i = 0; i < StackTraceList->Count; i++)
    {
        if (StackTraceList->Traces[i].Frames)
        {
            for (j = 0; j < StackTraceList->Traces[i].FrameCount; j++)
            {
                if (StackTraceList->Traces[i].Frames[j].SymbolName)
                    PhDereferenceObject(StackTraceList->Traces[i].Frames[j].SymbolName);
                if (StackTraceList->Traces[i].Frames[j].ModuleName)
                    PhDereferenceObject(StackTraceList->Traces[i].Frames[j].ModuleName);
            }
            PhFree(StackTraceList->Traces[i].Frames);
        }
    }

    PhFree(StackTraceList->Traces);
    StackTraceList->Traces = NULL;
    StackTraceList->Count = 0;
}

NTSTATUS McpQueryThreadWaits(
    _In_ HANDLE ProcessId,
    _In_opt_ HANDLE ThreadId,
    _Out_ PMCP_THREAD_WAIT_LIST WaitList
    )
{
    NTSTATUS status;
    HANDLE tokenHandle = NULL;
    BOOLEAN hasSeDebugPrivilege = FALSE;
    PVOID processes = NULL;
    PSYSTEM_PROCESS_INFORMATION processInfo = NULL;
    PSYSTEM_THREAD_INFORMATION threads = NULL;
    PMCP_THREAD_WAIT_INFO waits = NULL;
    ULONG waitCount = 0;
    ULONG waitCapacity = 0;
    ULONG i;

    memset(WaitList, 0, sizeof(MCP_THREAD_WAIT_LIST));

    // Step 1: Check for SeDebugPrivilege.
    status = PhOpenProcessToken(
        NtCurrentProcess(),
        TOKEN_QUERY,
        &tokenHandle
        );
    if (NT_SUCCESS(status))
    {
        hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
        NtClose(tokenHandle);
    }

    // Step 2: If privilege not available, return error.
    if (!hasSeDebugPrivilege)
    {
        return STATUS_ACCESS_DENIED;
    }

    // Step 3: Get process snapshot using PhEnumProcesses.
    status = PhEnumProcesses(&processes);
    if (!NT_SUCCESS(status))
    {
        return status;
    }

    // Step 4: Find the target process.
    processInfo = PhFindProcessInformation(processes, ProcessId);
    if (!processInfo)
    {
        PhFree(processes);
        return STATUS_NOT_FOUND;
    }

    // Step 5: Allocate wait info array.
    threads = processInfo->Threads;
    if (ThreadId)
    {
        // Single thread - find it.
        waitCapacity = 1;
        waits = PhAllocate(sizeof(MCP_THREAD_WAIT_INFO));
        if (!waits)
        {
            PhFree(processes);
            return STATUS_NO_MEMORY;
        }
        memset(waits, 0, sizeof(MCP_THREAD_WAIT_INFO));

        for (i = 0; i < processInfo->NumberOfThreads; i++)
        {
            if (threads[i].ClientId.UniqueThread == ThreadId)
            {
                waits[0].ThreadId = ThreadId;
                waits[0].ProcessId = ProcessId;
                waits[0].ThreadState = threads[i].ThreadState;
                waits[0].WaitReason = threads[i].WaitReason;
                waits[0].WaitTime = threads[i].WaitTime;
                waitCount = 1;
                break;
            }
        }

        if (waitCount == 0)
        {
            PhFree(waits);
            PhFree(processes);
            return STATUS_NOT_FOUND;
        }
    }
    else
    {
        // All threads.
        waitCapacity = processInfo->NumberOfThreads;
        waits = PhAllocate(waitCapacity * sizeof(MCP_THREAD_WAIT_INFO));
        if (!waits)
        {
            PhFree(processes);
            return STATUS_NO_MEMORY;
        }
        memset(waits, 0, waitCapacity * sizeof(MCP_THREAD_WAIT_INFO));

        for (i = 0; i < processInfo->NumberOfThreads; i++)
        {
            waits[i].ThreadId = threads[i].ClientId.UniqueThread;
            waits[i].ProcessId = ProcessId;
            waits[i].ThreadState = threads[i].ThreadState;
            waits[i].WaitReason = threads[i].WaitReason;
            waits[i].WaitTime = threads[i].WaitTime;
            waitCount++;
        }
    }

    // Step 6: Attempt wait channel resolution if KPH is available.
    if (KphCommsIsConnected())
    {
        // KPH available - could query wait block information if KPH message exists.
        // For now, leave wait channel fields as NULL (Phase 1 fallback).
        // Phase 2: Add KPH message to query wait channel.
    }
    else
    {
        // Step 7: Fallback - try to infer wait object using PhGetThreadLastSystemCall.
        // This is best-effort and may not always work.
        for (i = 0; i < waitCount; i++)
        {
            if (waits[i].ThreadState == Waiting)
            {
                HANDLE threadHandle = NULL;
                THREAD_LAST_SYSCALL_INFORMATION lastSyscall;

                status = PhOpenThread(
                    &threadHandle,
                    THREAD_QUERY_INFORMATION,
                    waits[i].ThreadId
                    );
                if (NT_SUCCESS(status))
                {
                    if (NT_SUCCESS(PhGetThreadLastSystemCall(threadHandle, &lastSyscall)))
                    {
                        // Could infer object type from system call number.
                        // For now, leave as NULL (best-effort).
                    }
                    NtClose(threadHandle);
                }
            }
        }
    }

    PhFree(processes);

    WaitList->Waits = waits;
    WaitList->Count = waitCount;

    return STATUS_SUCCESS;
}

VOID McpFreeThreadWaitList(
    _Inout_ PMCP_THREAD_WAIT_LIST WaitList
    )
{
    ULONG i;

    if (!WaitList || !WaitList->Waits)
        return;

    for (i = 0; i < WaitList->Count; i++)
    {
        if (WaitList->Waits[i].WaitChannel)
            PhDereferenceObject(WaitList->Waits[i].WaitChannel);
        if (WaitList->Waits[i].BlockedObjectHandle)
            PhDereferenceObject(WaitList->Waits[i].BlockedObjectHandle);
        if (WaitList->Waits[i].BlockedObjectType)
            PhDereferenceObject(WaitList->Waits[i].BlockedObjectType);
    }

    PhFree(WaitList->Waits);
    WaitList->Waits = NULL;
    WaitList->Count = 0;
}
