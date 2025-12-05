/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <guisup.h>

#include "../../mcp_process_api.h"
#include "window_api.h"

// Context structure for window enumeration
typedef struct _MCP_ENUM_WINDOW_CONTEXT
{
    HANDLE ProcessId;
    PMCP_WINDOW_INFO Windows;
    ULONG* Count;
    ULONG* Capacity;
} MCP_ENUM_WINDOW_CONTEXT, *PMCP_ENUM_WINDOW_CONTEXT;

// Window enumeration callback (file scope for MSVC compatibility)
_Function_class_(PH_WINDOW_ENUM_CALLBACK)
static BOOLEAN NTAPI McpEnumWindowProc(
    _In_ HWND WindowHandle,
    _In_opt_ PVOID Context
    )
{
    PMCP_ENUM_WINDOW_CONTEXT context = (PMCP_ENUM_WINDOW_CONTEXT)Context;
    CLIENT_ID clientId;
    WCHAR className[256];
    WCHAR windowText[512];
    LONG style;
    LONG exStyle;
    HWND parentWindow;
    HWND childWindow;
    ULONG childCount = 0;
    ULONG_PTR* childHandles = NULL;

    // Get client ID (process/thread).
    if (!NT_SUCCESS(PhGetWindowClientId(WindowHandle, &clientId)))
        return TRUE; // Continue enumeration.

    // Filter by process ID.
    if (clientId.UniqueProcess != context->ProcessId)
        return TRUE;

    // Resize array if needed.
    if (*context->Count >= *context->Capacity)
    {
        ULONG newCapacity = *context->Capacity * 2;
        PMCP_WINDOW_INFO newWindows = PhReAllocate(context->Windows, newCapacity * sizeof(MCP_WINDOW_INFO));
        if (!newWindows)
            return FALSE; // Stop enumeration.
        context->Windows = newWindows;
        *context->Capacity = newCapacity;
    }

    {
        PMCP_WINDOW_INFO windowInfo = &context->Windows[*context->Count];

        memset(windowInfo, 0, sizeof(MCP_WINDOW_INFO));

        windowInfo->WindowHandle = (ULONG_PTR)WindowHandle;
        windowInfo->ProcessId = clientId.UniqueProcess;
        windowInfo->ThreadId = clientId.UniqueThread;

        // Get window text.
        {
            PPH_STRING windowTextStr = NULL;
            PhGetWindowTextEx(WindowHandle, PH_GET_WINDOW_TEXT_INTERNAL, &windowTextStr);
            if (windowTextStr)
            {
                windowInfo->Title = windowTextStr;
            }
        }

        // Get class name.
        if (GetClassName(WindowHandle, className, RTL_NUMBER_OF(className)) > 0)
        {
            windowInfo->ClassName = PhCreateString(className);
        }

        // Get styles.
        style = (LONG)GetWindowLongPtr(WindowHandle, GWL_STYLE);
        exStyle = (LONG)GetWindowLongPtr(WindowHandle, GWL_EXSTYLE);
        windowInfo->Style = (ULONG)style;
        windowInfo->ExtendedStyle = (ULONG)exStyle;

        // Get parent.
        parentWindow = GetParent(WindowHandle);
        if (parentWindow)
        {
            windowInfo->ParentHandle = (ULONG_PTR)parentWindow;
        }

        // Count children.
        childWindow = GetWindow(WindowHandle, GW_CHILD);
        while (childWindow)
        {
            childCount++;
            childWindow = GetWindow(childWindow, GW_HWNDNEXT);
        }

        if (childCount > 0)
        {
            childHandles = PhAllocate(childCount * sizeof(ULONG_PTR));
            if (childHandles)
            {
                ULONG idx = 0;
                childWindow = GetWindow(WindowHandle, GW_CHILD);
                while (childWindow && idx < childCount)
                {
                    childHandles[idx++] = (ULONG_PTR)childWindow;
                    childWindow = GetWindow(childWindow, GW_HWNDNEXT);
                }
                windowInfo->ChildHandles = childHandles;
                windowInfo->ChildCount = childCount;
            }
            else
            {
                // Allocation failed - don't set ChildCount if we don't have handles
                windowInfo->ChildHandles = NULL;
                windowInfo->ChildCount = 0;
            }
        }
        else
        {
            windowInfo->ChildHandles = NULL;
            windowInfo->ChildCount = 0;
        }

        // Z-order is relative position in enumeration (approximate).
        windowInfo->ZOrder = *context->Count;

        (*context->Count)++;
    }

    return TRUE; // Continue enumeration.
}

NTSTATUS McpGetWindowTree(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_WINDOW_TREE WindowTree
    )
{
    NTSTATUS status;
    PMCP_WINDOW_INFO windows = NULL;
    ULONG windowCount = 0;
    ULONG windowCapacity = 0;

    memset(WindowTree, 0, sizeof(MCP_WINDOW_TREE));

    // Step 1: Enumerate windows.
    {
        MCP_ENUM_WINDOW_CONTEXT context;

        windowCapacity = 32;
        windows = PhAllocate(windowCapacity * sizeof(MCP_WINDOW_INFO));
        if (!windows)
            return STATUS_NO_MEMORY;

        context.ProcessId = ProcessId;
        context.Windows = windows;
        context.Count = &windowCount;
        context.Capacity = &windowCapacity;

        // Enumerate top-level windows using System Informer API.
        PhEnumWindows(McpEnumWindowProc, &context);

        // Also enumerate message-only windows.
        {
            HWND messageWindow = NULL;
            while ((messageWindow = FindWindowEx(HWND_MESSAGE, messageWindow, NULL, NULL)) != NULL)
            {
                McpEnumWindowProc(messageWindow, &context);
            }
        }
        
        // Use context.Windows (which may have been reallocated) instead of the original windows pointer
        WindowTree->Windows = context.Windows;
        WindowTree->Count = windowCount;
    }

    return STATUS_SUCCESS;
}

VOID McpFreeWindowTree(
    _Inout_ PMCP_WINDOW_TREE WindowTree
    )
{
    ULONG i;

    if (!WindowTree || !WindowTree->Windows)
        return;

    for (i = 0; i < WindowTree->Count; i++)
    {
        if (WindowTree->Windows[i].Title)
            PhDereferenceObject(WindowTree->Windows[i].Title);
        if (WindowTree->Windows[i].ClassName)
            PhDereferenceObject(WindowTree->Windows[i].ClassName);
        if (WindowTree->Windows[i].ChildHandles)
            PhFree(WindowTree->Windows[i].ChildHandles);
    }

    PhFree(WindowTree->Windows);
    WindowTree->Windows = NULL;
    WindowTree->Count = 0;
}
