/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_HANDLE_SERIALIZER_H
#define _TOOLS_HANDLE_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Handle serializer functions
PVOID McpSerializeHandleList(
    _In_ PMCP_HANDLE_LIST HandleList
    );

PVOID McpSerializeFileHandleList(
    _In_ PMCP_FILE_HANDLE_LIST FileHandleList
    );

#endif
