/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_NETWORK_SERIALIZER_H
#define _TOOLS_NETWORK_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Network serializer functions
PVOID McpSerializeNetworkConnectionList(
    _In_ PMCP_NETWORK_CONNECTION_LIST ConnectionList
    );

#endif
