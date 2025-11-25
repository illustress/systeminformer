/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Minimal MCP (Model Context Protocol) server implementation.
 * Handles raw JSON-RPC 2.0 over stdio (newline-delimited JSON).
 */

#include <ph.h>
#include <json.h>
#include <thirdparty.h>
#include "mcp_server.h"
#include "tool_handlers.h"

// Tool registry
#define MCP_MAX_TOOLS 32
static MCP_TOOL_REGISTRATION McpToolTable[MCP_MAX_TOOLS];
static ULONG McpToolCount = 0;

// Input buffer for accumulating data
static CHAR McpInputBuffer[65536];
static ULONG McpInputBufferPos = 0;

// Register a tool handler
VOID McpServerRegisterTool(
    _In_ PMCP_TOOL_REGISTRATION Registration
    )
{
    if (McpToolCount < MCP_MAX_TOOLS)
    {
        McpToolTable[McpToolCount] = *Registration;
        McpToolCount++;
    }
}

// Find a registered tool by name
static PMCP_TOOL_REGISTRATION McpFindTool(
    _In_ PCSTR Name
    )
{
    for (ULONG i = 0; i < McpToolCount; i++)
    {
        if (_stricmp(McpToolTable[i].Name, Name) == 0)
            return &McpToolTable[i];
    }
    return NULL;
}

// Read a complete line (ending with \n) from stdin
static NTSTATUS McpReadLine(
    _Out_ PPH_STRING* Line
    )
{
    HANDLE stdinHandle = GetStdHandle(STD_INPUT_HANDLE);
    CHAR readBuffer[4096];
    DWORD bytesRead;
    PCHAR newlinePos;

    *Line = NULL;

    if (stdinHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    while (TRUE)
    {
        newlinePos = memchr(McpInputBuffer, '\n', McpInputBufferPos);
        if (newlinePos)
        {
            ULONG lineLength = (ULONG)(newlinePos - McpInputBuffer);
            *Line = PhConvertUtf8ToUtf16Ex(McpInputBuffer, lineLength);

            ULONG remaining = McpInputBufferPos - lineLength - 1;
            if (remaining > 0)
                memmove(McpInputBuffer, newlinePos + 1, remaining);
            McpInputBufferPos = remaining;

            return *Line ? STATUS_SUCCESS : STATUS_NO_MEMORY;
        }

        if (!ReadFile(stdinHandle, readBuffer, sizeof(readBuffer), &bytesRead, NULL))
        {
            if (GetLastError() == ERROR_BROKEN_PIPE)
                return STATUS_END_OF_FILE;
            return STATUS_UNSUCCESSFUL;
        }

        if (bytesRead == 0)
            return STATUS_END_OF_FILE;

        if (McpInputBufferPos + bytesRead >= sizeof(McpInputBuffer))
            return STATUS_BUFFER_OVERFLOW;

        memcpy(McpInputBuffer + McpInputBufferPos, readBuffer, bytesRead);
        McpInputBufferPos += bytesRead;
    }
}

// Write JSON response to stdout
static NTSTATUS McpWriteResponse(
    _In_ PVOID JsonObject
    )
{
    HANDLE stdoutHandle = GetStdHandle(STD_OUTPUT_HANDLE);
    SIZE_T jsonLength;
    PCSTR jsonString;
    DWORD bytesWritten;

    if (stdoutHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_HANDLE;

    jsonString = json_object_to_json_string_length(JsonObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
    if (!jsonString || jsonLength == 0)
        return STATUS_UNSUCCESSFUL;

    WriteFile(stdoutHandle, jsonString, (ULONG)jsonLength, &bytesWritten, NULL);
    WriteFile(stdoutHandle, "\n", 1, &bytesWritten, NULL);
    FlushFileBuffers(stdoutHandle);

    return STATUS_SUCCESS;
}

// Create a JSON-RPC 2.0 response
static PVOID McpCreateResponse(
    _In_ PVOID Result,
    _In_opt_ PVOID IdObject
    )
{
    PVOID response = PhCreateJsonObject();
    if (!response)
        return NULL;

    PhAddJsonObject(response, "jsonrpc", "2.0");
    PhAddJsonObjectValue(response, "result", Result);

    if (IdObject)
    {
        json_object_get(IdObject);
        PhAddJsonObjectValue(response, "id", IdObject);
    }

    return response;
}

// Create a JSON-RPC 2.0 error response
static PVOID McpCreateErrorResponse(
    _In_ LONGLONG Code,
    _In_ PCSTR Message,
    _In_opt_ PVOID IdObject
    )
{
    PVOID response = PhCreateJsonObject();
    PVOID error = PhCreateJsonObject();

    if (!response || !error)
    {
        if (response) PhFreeJsonObject(response);
        if (error) PhFreeJsonObject(error);
        return NULL;
    }

    PhAddJsonObject(response, "jsonrpc", "2.0");
    PhAddJsonObjectInt64(error, "code", Code);
    PhAddJsonObject(error, "message", Message);
    PhAddJsonObjectValue(response, "error", error);

    if (IdObject)
    {
        json_object_get(IdObject);
        PhAddJsonObjectValue(response, "id", IdObject);
    }
    else
    {
        CHAR fallbackId[32];
        sprintf_s(fallbackId, sizeof(fallbackId), "err-%lld", Code);
        PhAddJsonObject(response, "id", fallbackId);
    }

    return response;
}

// Handle initialize request
static PVOID McpHandleInitialize(VOID)
{
    PVOID result = PhCreateJsonObject();
    PVOID capabilities = PhCreateJsonObject();
    PVOID tools = PhCreateJsonObject();
    PVOID serverInfo = PhCreateJsonObject();

    if (!result || !capabilities || !tools || !serverInfo)
        goto Cleanup;

    PhAddJsonObjectValue(capabilities, "tools", tools);
    PhAddJsonObjectValue(result, "capabilities", capabilities);
    PhAddJsonObject(result, "protocolVersion", "2024-11-05");
    PhAddJsonObject(serverInfo, "name", "Simple MCP Server");
    PhAddJsonObject(serverInfo, "version", "1.0.0");
    PhAddJsonObjectValue(result, "serverInfo", serverInfo);

    return result;

Cleanup:
    if (result) PhFreeJsonObject(result);
    if (capabilities) PhFreeJsonObject(capabilities);
    if (tools) PhFreeJsonObject(tools);
    if (serverInfo) PhFreeJsonObject(serverInfo);
    return NULL;
}

// Handle tools/list request
static PVOID McpHandleToolsList(VOID)
{
    PVOID result = PhCreateJsonObject();
    PVOID toolsArray = PhCreateJsonArray();

    if (!result || !toolsArray)
        goto Cleanup;

    for (ULONG i = 0; i < McpToolCount; i++)
    {
        PVOID toolObj = PhCreateJsonObject();
        PVOID inputSchema = PhCreateJsonObject();
        PVOID properties = PhCreateJsonObject();

        if (!toolObj || !inputSchema || !properties)
        {
            if (toolObj) PhFreeJsonObject(toolObj);
            if (inputSchema) PhFreeJsonObject(inputSchema);
            if (properties) PhFreeJsonObject(properties);
            continue;
        }

        PhAddJsonObject(toolObj, "name", McpToolTable[i].Name);
        PhAddJsonObject(toolObj, "description", McpToolTable[i].Description);
        PhAddJsonObject(inputSchema, "type", "object");
        PhAddJsonObjectValue(inputSchema, "properties", properties);
        PhAddJsonObjectValue(toolObj, "inputSchema", inputSchema);
        PhAddJsonArrayObject(toolsArray, toolObj);
    }

    PhAddJsonObjectValue(result, "tools", toolsArray);
    return result;

Cleanup:
    if (result) PhFreeJsonObject(result);
    if (toolsArray) PhFreeJsonObject(toolsArray);
    return NULL;
}

// Handle tools/call request
static PVOID McpHandleToolsCall(
    _In_ PVOID ParamsObject
    )
{
    PPH_STRING nameString;
    PPH_BYTES utf8Name;
    PMCP_TOOL_REGISTRATION tool;
    PPH_STRING toolResult;
    PVOID result;
    PVOID contentArray;
    PVOID contentObj;
    PPH_BYTES utf8Result;

    nameString = PhGetJsonValueAsString(ParamsObject, "name");
    if (!nameString)
        return NULL;

    utf8Name = PhConvertUtf16ToUtf8Ex(nameString->Buffer, nameString->Length);
    PhDereferenceObject(nameString);
    if (!utf8Name)
        return NULL;

    tool = McpFindTool(utf8Name->Buffer);
    PhDereferenceObject(utf8Name);

    if (!tool)
        return NULL;

    toolResult = tool->Handler(PhGetJsonObject(ParamsObject, "arguments"));
    if (!toolResult)
        return NULL;

    result = PhCreateJsonObject();
    contentArray = PhCreateJsonArray();
    contentObj = PhCreateJsonObject();

    if (!result || !contentArray || !contentObj)
    {
        if (result) PhFreeJsonObject(result);
        if (contentArray) PhFreeJsonObject(contentArray);
        if (contentObj) PhFreeJsonObject(contentObj);
        PhDereferenceObject(toolResult);
        return NULL;
    }

    utf8Result = PhConvertUtf16ToUtf8Ex(toolResult->Buffer, toolResult->Length);
    PhDereferenceObject(toolResult);

    if (utf8Result)
    {
        PhAddJsonObject(contentObj, "type", "text");
        PhAddJsonObject(contentObj, "text", utf8Result->Buffer);
        PhDereferenceObject(utf8Result);
    }

    PhAddJsonArrayObject(contentArray, contentObj);
    PhAddJsonObjectValue(result, "content", contentArray);

    return result;
}

// Process a single JSON-RPC request
static NTSTATUS McpProcessRequest(
    _In_ PVOID RequestObject
    )
{
    PVOID paramsObj = PhGetJsonObject(RequestObject, "params");
    PVOID idObj = PhGetJsonObject(RequestObject, "id");
    PPH_STRING methodString;
    PPH_BYTES methodUtf8;
    PVOID result = NULL;
    PVOID response = NULL;
    BOOLEAN isNotification = (idObj == NULL);

    methodString = PhGetJsonValueAsString(RequestObject, "method");
    if (!methodString)
    {
        response = McpCreateErrorResponse(-32600, "Invalid Request", idObj);
        goto SendResponse;
    }

    methodUtf8 = PhConvertUtf16ToUtf8Ex(methodString->Buffer, methodString->Length);
    PhDereferenceObject(methodString);

    if (!methodUtf8)
    {
        response = McpCreateErrorResponse(-32603, "Internal error", idObj);
        goto SendResponse;
    }

    // Route to handler
    if (_stricmp(methodUtf8->Buffer, "initialize") == 0)
    {
        result = McpHandleInitialize();
    }
    else if (_stricmp(methodUtf8->Buffer, "notifications/initialized") == 0)
    {
        PhDereferenceObject(methodUtf8);
        return STATUS_SUCCESS;
    }
    else if (_stricmp(methodUtf8->Buffer, "tools/list") == 0)
    {
        result = McpHandleToolsList();
    }
    else if (_stricmp(methodUtf8->Buffer, "tools/call") == 0)
    {
        if (paramsObj)
        {
            result = McpHandleToolsCall(paramsObj);
            if (!result)
            {
                response = McpCreateErrorResponse(-32602, "Tool not found or invalid parameters", idObj);
                PhDereferenceObject(methodUtf8);
                goto SendResponse;
            }
        }
        else
        {
            response = McpCreateErrorResponse(-32602, "Invalid params", idObj);
            PhDereferenceObject(methodUtf8);
            goto SendResponse;
        }
    }
    else
    {
        response = McpCreateErrorResponse(-32601, "Method not found", idObj);
        PhDereferenceObject(methodUtf8);
        goto SendResponse;
    }

    PhDereferenceObject(methodUtf8);

    if (result && !isNotification)
        response = McpCreateResponse(result, idObj);
    else if (result)
        PhFreeJsonObject(result);

SendResponse:
    if (response)
    {
        McpWriteResponse(response);
        PhFreeJsonObject(response);
    }

    return STATUS_SUCCESS;
}

// Main server loop
NTSTATUS McpServerRun(VOID)
{
    NTSTATUS status;
    PPH_STRING requestLine;
    PVOID requestObject;

    McpRegisterToolHandlers();

    while (TRUE)
    {
        status = McpReadLine(&requestLine);
        if (!NT_SUCCESS(status))
            break;

        if (requestLine->Length == 0)
        {
            PhDereferenceObject(requestLine);
            continue;
        }

        status = PhCreateJsonParserEx(&requestObject, requestLine, TRUE);
        PhDereferenceObject(requestLine);

        if (!NT_SUCCESS(status))
            continue;

        McpProcessRequest(requestObject);
        PhFreeJsonObject(requestObject);
    }

    return status == STATUS_END_OF_FILE ? STATUS_SUCCESS : status;
}
