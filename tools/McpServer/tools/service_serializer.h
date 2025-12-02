/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_SERVICE_SERIALIZER_H
#define _TOOLS_SERVICE_SERIALIZER_H

#include <ph.h>
#include "mcp_process_api.h"

// Service serializer functions
PVOID McpSerializeServiceList(
    _In_ PMCP_SERVICE_LIST ServiceList
    );

#endif
