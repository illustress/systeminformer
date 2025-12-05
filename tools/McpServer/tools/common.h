/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_COMMON_H
#define _TOOLS_COMMON_H

#include <ph.h>
#include <json.h>

// Shared parameter parsing functions

NTSTATUS McpParseProcessIdParam(
    _In_ PVOID RequestParams,
    _Out_ PHANDLE ProcessId
    );

BOOLEAN McpParseBooleanParam(
    _In_opt_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _In_ BOOLEAN DefaultValue
    );

NTSTATUS McpParseOptionalProcessIdParam(
    _In_opt_ PVOID RequestParams,
    _Out_ PHANDLE ProcessId
    );

NTSTATUS McpParseHexAddressParam(
    _In_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _Out_ PVOID* BaseAddress
    );

NTSTATUS McpParseSizeParam(
    _In_opt_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _In_ ULONGLONG MaxSize,
    _Out_ PULONGLONG Size
    );

NTSTATUS McpParseDumpTypeParam(
    _In_opt_ PVOID RequestParams,
    _Out_ PULONG DumpType
    );

#endif
