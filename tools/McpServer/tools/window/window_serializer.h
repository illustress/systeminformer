/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_WINDOW_SERIALIZER_H
#define _TOOLS_WINDOW_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Window serializer functions
PVOID McpSerializeWindowTree(
    _In_ PMCP_WINDOW_TREE WindowTree
    );

#endif
