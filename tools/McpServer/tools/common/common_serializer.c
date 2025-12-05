/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <json.h>
#include <timezoneapi.h>

#include "../../mcp_process_api.h"

// Helper function to format time as ISO-8601
PPH_STRING McpFormatIso8601Time(
    _In_ PLARGE_INTEGER Time
    )
{
    SYSTEMTIME systemTime;
    SYSTEMTIME localTime;
    FILETIME fileTime;
    FILETIME utcFileTime;
    FILETIME localFileTime;
    LARGE_INTEGER utcFileTimeValue;
    LARGE_INTEGER localFileTimeValue;
    LONGLONG offsetMinutes = 0;
    LONG absOffsetMinutes;
    LONG offsetHours;
    LONG offsetMinuteRemainder;
    WCHAR offsetSign;
    PPH_STRING result;
    WCHAR buffer[32];

    fileTime.dwLowDateTime = Time->LowPart;
    fileTime.dwHighDateTime = Time->HighPart;

    if (!FileTimeToSystemTime(&fileTime, &systemTime))
        return NULL;

    if (!SystemTimeToTzSpecificLocalTime(NULL, &systemTime, &localTime))
        return NULL;

    if (!SystemTimeToFileTime(&systemTime, &utcFileTime))
        return NULL;

    if (!SystemTimeToFileTime(&localTime, &localFileTime))
        return NULL;

    utcFileTimeValue.LowPart = utcFileTime.dwLowDateTime;
    utcFileTimeValue.HighPart = utcFileTime.dwHighDateTime;
    localFileTimeValue.LowPart = localFileTime.dwLowDateTime;
    localFileTimeValue.HighPart = localFileTime.dwHighDateTime;

    // Step 1: Validate SYSTEMTIME ranges before formatting
    if (localTime.wYear < 1601 || localTime.wYear > 30827 ||
        localTime.wMonth < 1 || localTime.wMonth > 12 ||
        localTime.wDay < 1 || localTime.wDay > 31 ||
        localTime.wHour > 23 ||
        localTime.wMinute > 59 ||
        localTime.wSecond > 59)
    {
        return NULL;
    }

    // Step 2: Calculate timezone offset in minutes with overflow protection
    {
        LONGLONG offsetInHundredNs = localFileTimeValue.QuadPart - utcFileTimeValue.QuadPart;
        
        if (offsetInHundredNs > 0)
        {
            offsetMinutes = (offsetInHundredNs + 300000000LL) / 600000000LL;
        }
        else if (offsetInHundredNs < 0)
        {
            offsetMinutes = (offsetInHundredNs - 300000000LL) / 600000000LL;
        }
        else
        {
            offsetMinutes = 0;
        }
    }
    
    absOffsetMinutes = (LONG)(offsetMinutes >= 0 ? offsetMinutes : -offsetMinutes);
    offsetHours = absOffsetMinutes / 60;
    offsetMinuteRemainder = absOffsetMinutes % 60;
    offsetSign = offsetMinutes >= 0 ? L'+' : L'-';

    // Step 3: Format as ISO-8601 with timezone: YYYY-MM-DDTHH:mm:ss±HH:MM
    {
        int charactersWritten = swprintf_s(buffer, sizeof(buffer) / sizeof(WCHAR), 
            L"%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d",
            localTime.wYear,
            localTime.wMonth,
            localTime.wDay,
            localTime.wHour,
            localTime.wMinute,
            localTime.wSecond,
            offsetSign,
            offsetHours,
            offsetMinuteRemainder);

        if (charactersWritten < 0)
            return NULL;
    }

    result = PhCreateString(buffer);
    return result;
}

// Helper function to add a UTF-16 JSON field (returns BOOLEAN for error handling)
BOOLEAN McpAddUtf16JsonField(
    _In_ PVOID JsonObject,
    _In_ PCSTR Key,
    _In_opt_ PPH_STRING Value
    )
{
    SIZE_T utf8Length;
    PSTR utf8Buffer;

    if (!Value)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return TRUE;
    }

    if (!NT_SUCCESS(PhConvertUtf16ToUtf8Size(&utf8Length, PhGetString(Value), Value->Length)) || utf8Length == 0)
    {
        PhAddJsonObject(JsonObject, Key, "");
        return TRUE;
    }

    utf8Buffer = PhAllocate(utf8Length);
    if (!utf8Buffer)
    {
        // Handle allocation failure gracefully by inserting sentinel string and propagating error.
        PhAddJsonObject(JsonObject, Key, "(allocation failed)");
        return FALSE;
    }

    if (NT_SUCCESS(PhConvertUtf16ToUtf8Buffer(utf8Buffer, utf8Length, NULL, PhGetString(Value), Value->Length)))
    {
        PhAddJsonObject2(JsonObject, Key, utf8Buffer, utf8Length);
        PhFree(utf8Buffer);
        return TRUE;
    }
    else
    {
        PhFree(utf8Buffer);
        PhAddJsonObject(JsonObject, Key, "(conversion failed)");
        return FALSE;
    }
}

// Helper function to format pointer as hex string
PPH_STRING McpFormatPointer(
    _In_ PVOID Pointer
    )
{
    WCHAR buffer[PH_PTR_STR_LEN_1];
    PhPrintPointer(buffer, Pointer);
    return PhCreateString(buffer);
}
