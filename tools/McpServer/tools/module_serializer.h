/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_MODULE_SERIALIZER_H
#define _TOOLS_MODULE_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Module serializer functions
PVOID McpSerializeModuleList(
    _In_ PMCP_MODULE_LIST ModuleList
    );

PVOID McpSerializeModuleSearchResult(
    _In_ PMCP_MODULE_SEARCH_RESULT SearchResult
    );

PVOID McpSerializeModuleExportList(
    _In_ PMCP_MODULE_EXPORT_LIST ExportList
    );

PVOID McpSerializeModuleImportList(
    _In_ PMCP_MODULE_IMPORT_LIST ImportList
    );

#endif
