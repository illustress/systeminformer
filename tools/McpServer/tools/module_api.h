/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_MODULE_API_H
#define _TOOLS_MODULE_API_H

#include <ph.h>
#include "mcp_process_api.h"

// Module API functions
NTSTATUS McpListModules(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MODULE_LIST ModuleList
    );

NTSTATUS McpSearchModules(
    _In_ PPH_STRING ModuleName,
    _In_opt_ PPH_STRING ModuleHash,
    _In_opt_ HANDLE ProcessIdFilter,
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

NTSTATUS McpQueryModuleExports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _Out_ PMCP_MODULE_EXPORT_LIST ExportList
    );

NTSTATUS McpQueryModuleImports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _In_ BOOLEAN IncludeDelayImports,
    _Out_ PMCP_MODULE_IMPORT_LIST ImportList
    );

NTSTATUS McpListProcessModulesBySignature(
    _In_opt_ PPH_STRING ModuleHash,
    _In_opt_ PPH_STRING CompanyName,
    _In_opt_ PPH_STRING ModuleName,
    _In_opt_ HANDLE ProcessIdFilter,
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

VOID McpFreeModuleList(
    _Inout_ PMCP_MODULE_LIST ModuleList
    );

VOID McpFreeModuleSearchResult(
    _Inout_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

VOID McpFreeModuleExportList(
    _Inout_ PMCP_MODULE_EXPORT_LIST ExportList
    );

VOID McpFreeModuleImportList(
    _Inout_ PMCP_MODULE_IMPORT_LIST ImportList
    );

#endif
