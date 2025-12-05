/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_APC_SERIALIZER_H
#define _TOOLS_APC_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// APC serializer functions
PVOID McpSerializeApcList(
    _In_ PMCP_APC_LIST ApcList
    );

#endif
