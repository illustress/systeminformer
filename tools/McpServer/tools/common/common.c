/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <json.h>
#include "../../mcp_process_api.h"
#include "common.h"

// Shared helper to parse and validate processId parameter
NTSTATUS McpParseProcessIdParam(
    _In_ PVOID RequestParams,
    _Out_ PHANDLE ProcessId
    )
{
    PVOID processIdObj = NULL;
    enum json_type paramsType;

    if (!RequestParams)
        return STATUS_INVALID_PARAMETER;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        processIdObj = PhGetJsonObject(RequestParams, "processId");
    }
    else if (paramsType == json_type_array)
    {
        if (json_object_array_length(RequestParams) >= 1)
            processIdObj = json_object_array_get_idx(RequestParams, 0);
    }

    if (!processIdObj)
        return STATUS_INVALID_PARAMETER;

    {
        ULONGLONG processIdValue = PhGetJsonUInt64Object(processIdObj);

        // Validate that processId fits in ULONG (process IDs are 32-bit on Windows).
        if (processIdValue > ULONG_MAX)
            return STATUS_INVALID_PARAMETER;

        *ProcessId = UlongToHandle((ULONG)processIdValue);
    }

    return STATUS_SUCCESS;
}

// Shared helper to parse optional boolean parameter
BOOLEAN McpParseBooleanParam(
    _In_opt_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _In_ BOOLEAN DefaultValue
    )
{
    if (!RequestParams)
        return DefaultValue;

    {
        enum json_type paramsType = json_object_get_type(RequestParams);

        if (paramsType == json_type_object)
        {
            return PhGetJsonObjectBool(RequestParams, ParamName);
        }
        else if (paramsType == json_type_array)
        {
            // For positional params, we'd need to know the index - not used for booleans typically
            return DefaultValue;
        }
    }

    return DefaultValue;
}

// Shared helper to parse optional processId parameter (can be NULL for system-wide)
NTSTATUS McpParseOptionalProcessIdParam(
    _In_opt_ PVOID RequestParams,
    _Out_ PHANDLE ProcessId
    )
{
    PVOID processIdObj = NULL;
    enum json_type paramsType;

    *ProcessId = NULL;

    if (!RequestParams)
        return STATUS_SUCCESS;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        processIdObj = PhGetJsonObject(RequestParams, "processId");
    }
    else if (paramsType == json_type_array)
    {
        if (json_object_array_length(RequestParams) >= 1)
            processIdObj = json_object_array_get_idx(RequestParams, 0);
    }

    if (!processIdObj)
        return STATUS_SUCCESS; // Optional parameter not provided

    {
        ULONGLONG processIdValue = PhGetJsonUInt64Object(processIdObj);

        // Validate that processId fits in ULONG (process IDs are 32-bit on Windows).
        if (processIdValue > ULONG_MAX)
            return STATUS_INVALID_PARAMETER;

        *ProcessId = UlongToHandle((ULONG)processIdValue);
    }

    return STATUS_SUCCESS;
}

// Shared helper to parse hex address string to PVOID
NTSTATUS McpParseHexAddressParam(
    _In_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _Out_ PVOID* BaseAddress
    )
{
    PVOID addressObj = NULL;
    enum json_type paramsType;
    PPH_STRING addressString = NULL;
    ULONGLONG addressValue = 0;

    *BaseAddress = NULL;

    if (!RequestParams)
        return STATUS_INVALID_PARAMETER;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        addressObj = PhGetJsonObject(RequestParams, ParamName);
    }
    else if (paramsType == json_type_array)
    {
        // For positional params, would need index - not used for addresses typically
        return STATUS_INVALID_PARAMETER;
    }

    if (!addressObj)
        return STATUS_INVALID_PARAMETER;

    addressString = PhGetJsonObjectString(addressObj);
    if (!addressString)
        return STATUS_INVALID_PARAMETER;

    // Parse hex string (with or without 0x prefix)
    {
        PH_STRINGREF addressRef = addressString->sr;
        PH_STRINGREF trimmedRef = addressRef;

        // Skip 0x prefix if present
        if (addressRef.Length >= 2 &&
            addressRef.Buffer[0] == L'0' &&
            (addressRef.Buffer[1] == L'x' || addressRef.Buffer[1] == L'X'))
        {
            trimmedRef.Buffer += 2;
            trimmedRef.Length -= 2;
        }

        // Parse hex string
        if (!PhStringToInteger64(&trimmedRef, 16, &addressValue))
        {
            PhDereferenceObject(addressString);
            return STATUS_INVALID_PARAMETER;
        }
    }

    PhDereferenceObject(addressString);

    // Validate address fits in pointer size
#ifdef _WIN64
    // 64-bit: address can be up to 64 bits
    *BaseAddress = (PVOID)(ULONG_PTR)addressValue;
#else
    // 32-bit: address must fit in 32 bits
    if (addressValue > ULONG_MAX)
        return STATUS_INVALID_PARAMETER;
    *BaseAddress = (PVOID)(ULONG)addressValue;
#endif

    return STATUS_SUCCESS;
}

// Shared helper to parse size parameter with max limit
NTSTATUS McpParseSizeParam(
    _In_opt_ PVOID RequestParams,
    _In_ PCSTR ParamName,
    _In_ ULONGLONG MaxSize,
    _Out_ PULONGLONG Size
    )
{
    PVOID sizeObj = NULL;
    enum json_type paramsType;
    ULONGLONG sizeValue = 0;

    *Size = 0;

    if (!RequestParams)
        return STATUS_SUCCESS; // Optional parameter

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        sizeObj = PhGetJsonObject(RequestParams, ParamName);
    }
    else if (paramsType == json_type_array)
    {
        // For positional params, would need index
        return STATUS_SUCCESS; // Optional
    }

    if (!sizeObj)
        return STATUS_SUCCESS; // Optional parameter not provided

    sizeValue = PhGetJsonUInt64Object(sizeObj);

    if (sizeValue == 0 || sizeValue > MaxSize)
        return STATUS_INVALID_PARAMETER;

    *Size = sizeValue;
    return STATUS_SUCCESS;
}

// Shared helper to parse dump type parameter
NTSTATUS McpParseDumpTypeParam(
    _In_opt_ PVOID RequestParams,
    _Out_ PULONG DumpType
    )
{
    PVOID dumpTypeObj = NULL;
    enum json_type paramsType;
    ULONGLONG dumpTypeValue = 0;

    *DumpType = 1; // Default to normal

    if (!RequestParams)
        return STATUS_SUCCESS;

    paramsType = json_object_get_type(RequestParams);

    if (paramsType == json_type_object)
    {
        dumpTypeObj = PhGetJsonObject(RequestParams, "dumpType");
    }
    else if (paramsType == json_type_array)
    {
        size_t paramCount = json_object_array_length(RequestParams);
        if (paramCount >= 2)
            dumpTypeObj = json_object_array_get_idx(RequestParams, 1);
    }

    if (!dumpTypeObj)
        return STATUS_SUCCESS; // Use default

    dumpTypeValue = PhGetJsonUInt64Object(dumpTypeObj);

    if (dumpTypeValue > 2) // 0=minimal, 1=normal, 2=full
        return STATUS_INVALID_PARAMETER;

    *DumpType = (ULONG)dumpTypeValue;
    return STATUS_SUCCESS;
}
