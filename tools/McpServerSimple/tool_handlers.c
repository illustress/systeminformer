/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <json.h>

#include "mcp_server.h"
#include "tool_handlers.h"

// Tool handler: get_time
// Returns current system time in ISO 8601 format
static NTSTATUS McpToolGetTime(
    _In_ PVOID RequestParams,
    _Out_ PVOID* Response
    )
{
    SYSTEMTIME systemTime;
    SYSTEMTIME localTime;
    PVOID resultObject = NULL;
    CHAR iso8601Buffer[64];
    CHAR timezoneBuffer[32];
    TIME_ZONE_INFORMATION timeZoneInfo;
    DWORD timeZoneResult;

    // Step 1: Get current system time (UTC)
    GetSystemTime(&systemTime);

    // Step 2: Get local time
    GetLocalTime(&localTime);

    // Step 3: Get timezone information
    timeZoneResult = GetTimeZoneInformation(&timeZoneInfo);
    
    // Step 4: Format UTC time as ISO 8601 (YYYY-MM-DDTHH:MM:SSZ)
    _snprintf_s(
        iso8601Buffer,
        sizeof(iso8601Buffer),
        _TRUNCATE,
        "%04u-%02u-%02uT%02u:%02u:%02uZ",
        systemTime.wYear,
        systemTime.wMonth,
        systemTime.wDay,
        systemTime.wHour,
        systemTime.wMinute,
        systemTime.wSecond
        );

    // Step 5: Format local time as ISO 8601, including an accurate timezone offset.
    CHAR localIso8601Buffer[64];
    LONG effectiveBiasMinutes = 0;

    if (timeZoneResult != TIME_ZONE_ID_INVALID)
    {
        // Windows bias values are the number of minutes to add to local time to get UTC.
        // Effective bias includes the base bias plus any standard or daylight adjustment.
        effectiveBiasMinutes = timeZoneInfo.Bias;

        if (timeZoneResult == TIME_ZONE_ID_STANDARD)
        {
            effectiveBiasMinutes += timeZoneInfo.StandardBias;
        }
        else if (timeZoneResult == TIME_ZONE_ID_DAYLIGHT)
        {
            effectiveBiasMinutes += timeZoneInfo.DaylightBias;
        }
    }

    // Calculate timezone offset string (e.g., +05:30 or -08:00) where the sign reflects local time relative to UTC.
    LONG totalOffsetMinutes = -effectiveBiasMinutes;
    LONG offsetSign = (totalOffsetMinutes >= 0) ? 1 : -1;
    LONG absoluteMinutes = totalOffsetMinutes * offsetSign;
    LONG offsetHours = (absoluteMinutes / 60) * offsetSign;
    LONG offsetMinutes = absoluteMinutes % 60;

    _snprintf_s(
        timezoneBuffer,
        sizeof(timezoneBuffer),
        _TRUNCATE,
        "%+03ld:%02ld",
        offsetHours,
        offsetMinutes
        );

    _snprintf_s(
        localIso8601Buffer,
        sizeof(localIso8601Buffer),
        _TRUNCATE,
        "%04u-%02u-%02uT%02u:%02u:%02u%s",
        localTime.wYear,
        localTime.wMonth,
        localTime.wDay,
        localTime.wHour,
        localTime.wMinute,
        localTime.wSecond,
        timezoneBuffer
        );

    // Step 6: Get Unix timestamp (seconds since 1970)
    LARGE_INTEGER systemTimeLarge;
    ULONG unixTimestamp = 0;
    PhQuerySystemTime(&systemTimeLarge);
    PhTimeToSecondsSince1970(&systemTimeLarge, &unixTimestamp);

    // Step 7: Create JSON response object
    resultObject = PhCreateJsonObject();
    if (!resultObject)
        return STATUS_NO_MEMORY;

    PhAddJsonObject(resultObject, "utc", iso8601Buffer);
    PhAddJsonObject(resultObject, "local", localIso8601Buffer);
    PhAddJsonObjectInt64(resultObject, "unixTimestamp", (LONGLONG)unixTimestamp);
    PhAddJsonObjectInt64(resultObject, "year", systemTime.wYear);
    PhAddJsonObjectInt64(resultObject, "month", systemTime.wMonth);
    PhAddJsonObjectInt64(resultObject, "day", systemTime.wDay);
    PhAddJsonObjectInt64(resultObject, "hour", systemTime.wHour);
    PhAddJsonObjectInt64(resultObject, "minute", systemTime.wMinute);
    PhAddJsonObjectInt64(resultObject, "second", systemTime.wSecond);
    PhAddJsonObjectInt64(resultObject, "millisecond", systemTime.wMilliseconds);

    *Response = resultObject;
    return STATUS_SUCCESS;
}

VOID McpRegisterAllTools(
    VOID
    )
{
    MCP_TOOL_REGISTRATION registration;

    // Register get_time tool
    registration.Name = "get_time";
    registration.Description = "Get current system time in ISO 8601 format (UTC and local time)";
    registration.Handler = McpToolGetTime;
    McpServerRegisterTool(&registration);
}

