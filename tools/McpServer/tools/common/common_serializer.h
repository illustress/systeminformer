/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#ifndef _TOOLS_COMMON_SERIALIZER_H
#define _TOOLS_COMMON_SERIALIZER_H

#include <ph.h>

// Shared serializer helper functions
PPH_STRING McpFormatIso8601Time(
    _In_ PLARGE_INTEGER Time
    );

BOOLEAN McpAddUtf16JsonField(
    _In_ PVOID JsonObject,
    _In_ PCSTR Key,
    _In_opt_ PPH_STRING Value
    );

PPH_STRING McpFormatPointer(
    _In_ PVOID Pointer
    );

#endif
