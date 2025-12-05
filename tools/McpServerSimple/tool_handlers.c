/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <ph.h>
#include <json.h>
#include "mcp_server.h"
#include "tool_handlers.h"

// Tool handler: get_time
// Returns current system time as a formatted string
static PPH_STRING McpToolGetTime(
    _In_opt_ PVOID Arguments
    )
{
    SYSTEMTIME systemTime;
    SYSTEMTIME localTime;
    CHAR buffer[256];

    GetSystemTime(&systemTime);
    GetLocalTime(&localTime);

    // Get timezone offset
    TIME_ZONE_INFORMATION tzInfo;
    DWORD tzResult = GetTimeZoneInformation(&tzInfo);
    LONG biasMinutes = tzInfo.Bias;
    if (tzResult == TIME_ZONE_ID_DAYLIGHT)
        biasMinutes += tzInfo.DaylightBias;
    else if (tzResult == TIME_ZONE_ID_STANDARD)
        biasMinutes += tzInfo.StandardBias;

    LONG offsetMinutes = -biasMinutes;
    LONG offsetHours = offsetMinutes / 60;
    LONG offsetMins = (offsetMinutes < 0 ? -offsetMinutes : offsetMinutes) % 60;

    // Get Unix timestamp
    LARGE_INTEGER systemTimeLarge;
    ULONG unixTimestamp = 0;
    PhQuerySystemTime(&systemTimeLarge);
    PhTimeToSecondsSince1970(&systemTimeLarge, &unixTimestamp);

    _snprintf_s(buffer, sizeof(buffer), _TRUNCATE,
        "UTC: %04u-%02u-%02uT%02u:%02u:%02uZ\n"
        "Local: %04u-%02u-%02uT%02u:%02u:%02u%+03ld:%02ld\n"
        "Unix timestamp: %lu",
        systemTime.wYear, systemTime.wMonth, systemTime.wDay,
        systemTime.wHour, systemTime.wMinute, systemTime.wSecond,
        localTime.wYear, localTime.wMonth, localTime.wDay,
        localTime.wHour, localTime.wMinute, localTime.wSecond,
        offsetHours, offsetMins,
        unixTimestamp);

    return PhConvertUtf8ToUtf16(buffer);
}

VOID McpRegisterToolHandlers(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    registration.Name = "get_time";
    registration.Description = "Get current system time in ISO 8601 format (UTC and local time)";
    registration.Handler = McpToolGetTime;
    McpServerRegisterTool(&registration);
}
