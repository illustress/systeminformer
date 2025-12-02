/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_SECURITY_SERIALIZER_H
#define _TOOLS_SECURITY_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Security serializer functions
PVOID McpSerializeTokenInfo(
    _In_ PMCP_TOKEN_INFO TokenInfo
    );

#endif
