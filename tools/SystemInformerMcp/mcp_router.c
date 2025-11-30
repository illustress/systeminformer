/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <ph.h>
#include <json.h>
#include <thirdparty.h>
#include "mcp_bridge.h"

// Handle MCP initialize method
static VOID HandleInitialize(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    )
{
    PVOID capabilities = NULL;
    PVOID serverInfo = NULL;
    PVOID result = NULL;
    PVOID id = NULL;

    *ResponseObject = PhCreateJsonObject();
    PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");

    // Extract id from request
    id = PhGetJsonObject(RequestObject, "id");
    if (id)
    {
        json_object_get(id);
        PhAddJsonObjectValue(*ResponseObject, "id", id);
    }

    // Build result with correct structure: { "protocolVersion": "...", "capabilities": {...}, "serverInfo": {...} }
    result = PhCreateJsonObject();
    capabilities = PhCreateJsonObject();
    PVOID tools = PhCreateJsonObject();
    PVOID resources = PhCreateJsonObject();
    serverInfo = PhCreateJsonObject();
    PhAddJsonObject(result, "protocolVersion", "2024-11-05");
    PhAddJsonObject(serverInfo, "name", "systeminformer-mcp");
    PhAddJsonObject(serverInfo, "version", "1.0.0");
    PhAddJsonObjectValue(capabilities, "tools", tools);
    // Explicitly declare resources support (even if empty) to match what Cursor expects
    PhAddJsonObjectValue(capabilities, "resources", resources);
    PhAddJsonObjectValue(result, "capabilities", capabilities);
    PhAddJsonObjectValue(result, "serverInfo", serverInfo);
    PhAddJsonObjectValue(*ResponseObject, "result", result);
}

// Handle MCP tools/list method
static VOID HandleToolsList(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    )
{
    PVOID toolsArray = NULL;
    PVOID toolObject = NULL;
    PVOID inputSchema = NULL;
    PVOID properties = NULL;
    PVOID id = NULL;

    *ResponseObject = PhCreateJsonObject();
    PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");

    // Extract id from request
    id = PhGetJsonObject(RequestObject, "id");
    if (id)
    {
        json_object_get(id);
        PhAddJsonObjectValue(*ResponseObject, "id", id);
    }

    // Build tools array
    toolsArray = PhCreateJsonArray();

    // Tool 1: listProcesses
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listProcesses");
    PhAddJsonObject(toolObject, "description", "List all running processes");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // Tool 2: getProcessDetails
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "getProcessDetails");
    PhAddJsonObject(toolObject, "description", "Get detailed information about a specific process");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    PVOID processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // Tool 3: getProcessHandles
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "getProcessHandles");
    PhAddJsonObject(toolObject, "description", "Get a list of handles for a specific process");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // Tool 4: listThreads
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listThreads");
    PhAddJsonObject(toolObject, "description", "List all threads for a specific process");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // Tool 5: listModules
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listModules");
    PhAddJsonObject(toolObject, "description", "List all loaded modules/DLLs for a specific process");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // Tool 6: listMemoryRegions
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listMemoryRegions");
    PhAddJsonObject(toolObject, "description", "List memory regions for a specific process with optional pagination, filtering, and summary");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    
    // Optional: page number (1-based, default: 1)
    PVOID pageProperty = PhCreateJsonObject();
    PhAddJsonObject(pageProperty, "type", "number");
    PhAddJsonObject(pageProperty, "description", "Page number (1-based, default: 1)");
    PhAddJsonObjectValue(properties, "page", pageProperty);
    
    // Optional: page size (default: 100, max: 1000)
    PVOID pageSizeProperty = PhCreateJsonObject();
    PhAddJsonObject(pageSizeProperty, "type", "number");
    PhAddJsonObject(pageSizeProperty, "description", "Number of regions per page (default: 100, max: 1000)");
    PhAddJsonObjectValue(properties, "pageSize", pageSizeProperty);
    
    // Optional: filters object
    PVOID filtersProperty = PhCreateJsonObject();
    PhAddJsonObject(filtersProperty, "type", "object");
    PhAddJsonObject(filtersProperty, "description", "Filter options for memory regions");
    PVOID filterProperties = PhCreateJsonObject();
    
    PVOID protectionFilter = PhCreateJsonObject();
    PhAddJsonObject(protectionFilter, "type", "array");
    PhAddJsonObject(protectionFilter, "description", "Array of protection flags to include (e.g., [\"PAGE_READONLY\", \"PAGE_EXECUTE_READWRITE\"])");
    PhAddJsonObjectValue(filterProperties, "protection", protectionFilter);
    
    PVOID stateFilter = PhCreateJsonObject();
    PhAddJsonObject(stateFilter, "type", "array");
    PhAddJsonObject(stateFilter, "description", "Array of state values to include (e.g., [\"MEM_COMMIT\", \"MEM_RESERVE\"])");
    PhAddJsonObjectValue(filterProperties, "state", stateFilter);
    
    PVOID typeFilter = PhCreateJsonObject();
    PhAddJsonObject(typeFilter, "type", "array");
    PhAddJsonObject(typeFilter, "description", "Array of type values to include (e.g., [\"MEM_IMAGE\", \"MEM_MAPPED\"])");
    PhAddJsonObjectValue(filterProperties, "type", typeFilter);
    
    PVOID minSizeFilter = PhCreateJsonObject();
    PhAddJsonObject(minSizeFilter, "type", "number");
    PhAddJsonObject(minSizeFilter, "description", "Minimum region size in bytes");
    PhAddJsonObjectValue(filterProperties, "minSize", minSizeFilter);
    
    PVOID maxSizeFilter = PhCreateJsonObject();
    PhAddJsonObject(maxSizeFilter, "type", "number");
    PhAddJsonObject(maxSizeFilter, "description", "Maximum region size in bytes");
    PhAddJsonObjectValue(filterProperties, "maxSize", maxSizeFilter);
    
    PhAddJsonObjectValue(filtersProperty, "properties", filterProperties);
    PhAddJsonObjectValue(properties, "filters", filtersProperty);
    
    // Optional: format (default: "full", can be "condensed")
    PVOID formatProperty = PhCreateJsonObject();
    PhAddJsonObject(formatProperty, "type", "string");
    PhAddJsonObject(formatProperty, "description", "Output format: 'full' (all fields) or 'condensed' (address, size, protection, state only)");
    PhAddJsonObject(formatProperty, "enum", "[\"full\", \"condensed\"]");
    PhAddJsonObjectValue(properties, "format", formatProperty);
    
    // Optional: summary (boolean, default: false)
    PVOID summaryProperty = PhCreateJsonObject();
    PhAddJsonObject(summaryProperty, "type", "boolean");
    PhAddJsonObject(summaryProperty, "description", "If true, return summary statistics instead of region list");
    PhAddJsonObjectValue(properties, "summary", summaryProperty);
    
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // Add tools array to result
    PVOID result = PhCreateJsonObject();
    PhAddJsonObjectValue(result, "tools", toolsArray);
    PhAddJsonObjectValue(*ResponseObject, "result", result);
}

// Handle MCP resources/list method
static VOID HandleResourcesList(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    )
{
    PVOID resourcesArray = NULL;
    PVOID id = NULL;

    *ResponseObject = PhCreateJsonObject();
    PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");

    // Extract id from request
    id = PhGetJsonObject(RequestObject, "id");
    if (id)
    {
        json_object_get(id);
        PhAddJsonObjectValue(*ResponseObject, "id", id);
    }

    // Return empty resources array (we don't expose resources, only tools)
    resourcesArray = PhCreateJsonArray();
    PVOID result = PhCreateJsonObject();
    PhAddJsonObjectValue(result, "resources", resourcesArray);
    PhAddJsonObjectValue(*ResponseObject, "result", result);
}

// Handle MCP tools/call method
static VOID HandleToolsCall(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    )
{
    PPH_STRING toolNameString = NULL;
    PPH_BYTES toolNameUtf8 = NULL;
    PCSTR toolName = NULL;
    PVOID paramsObject = NULL;
    PVOID arguments = NULL;
    PVOID id = NULL;
    PVOID pluginRequest = NULL;
    PVOID pluginResponse = NULL;
    PVOID pluginResult = NULL;
    PVOID contentArray = NULL;
    PVOID contentItem = NULL;
    PCSTR pluginMethod = NULL;
    NTSTATUS status;

    *ResponseObject = PhCreateJsonObject();
    PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");

    // Extract id from request
    id = PhGetJsonObject(RequestObject, "id");
    if (id)
    {
        json_object_get(id);
        PhAddJsonObjectValue(*ResponseObject, "id", id);
    }

    // Step 1: Extract params object (MCP tools/call has params.name and params.arguments)
    paramsObject = PhGetJsonObject(RequestObject, "params");
    if (!paramsObject)
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32602");
        PhAddJsonObject(error, "message", "Invalid params: params object required");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        return;
    }

    // Step 2: Extract tool name and arguments from params
    toolNameString = PhGetJsonValueAsString(paramsObject, "name");
    if (!toolNameString)
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32602");
        PhAddJsonObject(error, "message", "Invalid params: tool name required");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        return;
    }

    toolNameUtf8 = PhConvertUtf16ToUtf8Ex(toolNameString->Buffer, toolNameString->Length);
    PhDereferenceObject(toolNameString);
    toolNameString = NULL; // Clear pointer to avoid double-free in error paths
    if (!toolNameUtf8)
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32603");
        PhAddJsonObject(error, "message", "Internal error");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        return;
    }

    toolName = (PCSTR)toolNameUtf8->Buffer;
    arguments = PhGetJsonObject(paramsObject, "arguments");

    MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: tool name=%s", toolName);

    // Step 2: Map MCP tool name to plugin method
    if (strcmp(toolName, "listProcesses") == 0)
    {
        pluginMethod = "get_process_list";
        MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: mapped to plugin method=%s", pluginMethod);
    }
    else if (strcmp(toolName, "getProcessDetails") == 0)
    {
        pluginMethod = "get_process_details";
    }
    else if (strcmp(toolName, "getProcessHandles") == 0)
    {
        pluginMethod = "get_process_handles";
    }
    else if (strcmp(toolName, "listThreads") == 0)
    {
        pluginMethod = "get_process_threads";
    }
    else if (strcmp(toolName, "listModules") == 0)
    {
        pluginMethod = "get_process_modules";
    }
    else if (strcmp(toolName, "listMemoryRegions") == 0)
    {
        pluginMethod = "get_process_memory_regions";
    }
    else
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32601");
        PhAddJsonObject(error, "message", "Method not found");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        PhDereferenceObject(toolNameUtf8);
        return;
    }

    // Step 3: Build plugin request
    pluginRequest = PhCreateJsonObject();
    PhAddJsonObject(pluginRequest, "method", pluginMethod);
    PhAddJsonObject(pluginRequest, "jsonrpc", "2.0");
    
    // Add id to request so plugin knows to send a response (not a notification)
    // Use a simple incrementing counter for request IDs
    static ULONG requestIdCounter = 1;
    PhAddJsonObjectUInt64(pluginRequest, "id", requestIdCounter++);
    
    if (arguments)
    {
        // Increment ref count before transferring ownership to prevent double-free
        // arguments is part of requestObject tree, but we're transferring it to pluginRequest
        json_object_get(arguments);
        PhAddJsonObjectValue(pluginRequest, "params", arguments);
    }

    // Step 4: Send request to plugin and get response
    MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: sending request to plugin (method=%s)", pluginMethod);
    status = PluginClientSendRequest(pluginRequest, &pluginResponse);
    PhFreeJsonObject(pluginRequest);

    MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: plugin response status=0x%08X, response=%p", (ULONG)status, pluginResponse);

    if (!NT_SUCCESS(status) || !pluginResponse)
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32603");
        PhAddJsonObject(error, "message", "Internal error: failed to communicate with plugin");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        PhDereferenceObject(toolNameUtf8);
        return;
    }

    // Step 5: Check if plugin response contains error or result
    PVOID pluginError = PhGetJsonObject(pluginResponse, "error");
    pluginResult = PhGetJsonObject(pluginResponse, "result");
    
    if (pluginError)
    {
        // Plugin returned an error - propagate it to MCP client
        // Increment ref count before freeing parent
        json_object_get(pluginError);
        PhFreeJsonObject(pluginResponse);
        PhAddJsonObjectValue(*ResponseObject, "error", pluginError);
        PhDereferenceObject(toolNameUtf8);
        return;
    }
    
    if (!pluginResult)
    {
        // No error and no result - this shouldn't happen but handle gracefully
        PhFreeJsonObject(pluginResponse);
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32603");
        PhAddJsonObject(error, "message", "Internal error: plugin returned no result");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        PhDereferenceObject(toolNameUtf8);
        return;
    }
    
    // Increment ref count on pluginResult before freeing parent to prevent use-after-free
    // PhGetJsonObject returns a borrowed pointer, so we need to take ownership
    json_object_get(pluginResult);
    PhFreeJsonObject(pluginResponse);

    // Step 6: Wrap plugin result in MCP content structure
    // Serialize plugin result to compact JSON string
    MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: serializing plugin result");
    SIZE_T jsonLength;
    PCSTR jsonString = json_object_to_json_string_length(pluginResult, JSON_C_TO_STRING_PLAIN, &jsonLength);
    MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: serialized result length=%zu bytes", jsonLength);
    
    // Check if result is empty array
    if (json_object_get_type(pluginResult) == json_type_array) {
        SIZE_T arrayLength = json_object_array_length(pluginResult);
        MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: plugin result is array with %zu items", arrayLength);
        if (arrayLength == 0) {
            MCP_BRIDGE_DEBUG_PRINTF("HandleToolsCall: WARNING - plugin returned EMPTY array!");
        }
    }
    if (!jsonString)
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32603");
        PhAddJsonObject(error, "message", "Internal error: failed to serialize result");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        PhFreeJsonObject(pluginResult); // Free pluginResult on error path
        PhDereferenceObject(toolNameUtf8);
        return;
    }

    // Create content structure
    contentArray = PhCreateJsonArray();
    contentItem = PhCreateJsonObject();
    PhAddJsonObject(contentItem, "type", "text");
    PhAddJsonObject2(contentItem, "text", jsonString, jsonLength);
    PhAddJsonArrayObject(contentArray, contentItem);

    PVOID result = PhCreateJsonObject();
    PhAddJsonObjectValue(result, "content", contentArray);
    PhAddJsonObjectValue(*ResponseObject, "result", result);

    // Free pluginResult after serialization (we took ownership with json_object_get)
    PhFreeJsonObject(pluginResult);

    PhDereferenceObject(toolNameUtf8);
}

// Main MCP request router
VOID McpBridgeProcessRequest(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    )
{
    PPH_STRING methodString = NULL;
    PPH_BYTES methodUtf8 = NULL;
    PCSTR method = NULL;
    PVOID id = NULL;

    *ResponseObject = NULL;

    // Extract method
    methodString = PhGetJsonValueAsString(RequestObject, "method");
    if (!methodString)
    {
        // Invalid request
        *ResponseObject = PhCreateJsonObject();
        PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");
        id = PhGetJsonObject(RequestObject, "id");
        if (id)
        {
            json_object_get(id);
            PhAddJsonObjectValue(*ResponseObject, "id", id);
        }
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32600");
        PhAddJsonObject(error, "message", "Invalid Request");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        return;
    }

    methodUtf8 = PhConvertUtf16ToUtf8Ex(methodString->Buffer, methodString->Length);
    PhDereferenceObject(methodString);
    if (!methodUtf8)
    {
        *ResponseObject = PhCreateJsonObject();
        PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");
        id = PhGetJsonObject(RequestObject, "id");
        if (id)
        {
            json_object_get(id);
            PhAddJsonObjectValue(*ResponseObject, "id", id);
        }
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32603");
        PhAddJsonObject(error, "message", "Internal error");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        return;
    }

    method = (PCSTR)methodUtf8->Buffer;

    MCP_BRIDGE_DEBUG_PRINTF("McpBridgeProcessRequest: method=%s", method);

    // Route to appropriate handler
    if (_stricmp(method, "tools/call") == 0)
    {
        MCP_BRIDGE_DEBUG_PRINTF("McpBridgeProcessRequest: handling tools/call");
        HandleToolsCall(RequestObject, ResponseObject);
    }
    else if (_stricmp(method, "initialize") == 0)
    {
        MCP_BRIDGE_DEBUG_PRINTF("McpBridgeProcessRequest: handling initialize");
        HandleInitialize(RequestObject, ResponseObject);
    }
    else if (_stricmp(method, "notifications/initialized") == 0)
    {
        // Notifications don't get responses - just ignore
        PhDereferenceObject(methodUtf8);
        return;
    }
    else if (_stricmp(method, "tools/list") == 0)
    {
        MCP_BRIDGE_DEBUG_PRINTF("McpBridgeProcessRequest: handling tools/list");
        HandleToolsList(RequestObject, ResponseObject);
    }
    else if (_stricmp(method, "resources/list") == 0)
    {
        MCP_BRIDGE_DEBUG_PRINTF("McpBridgeProcessRequest: handling resources/list");
        HandleResourcesList(RequestObject, ResponseObject);
    }
    else
    {
        // Method not found
        *ResponseObject = PhCreateJsonObject();
        PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");
        id = PhGetJsonObject(RequestObject, "id");
        if (id)
        {
            json_object_get(id);
            PhAddJsonObjectValue(*ResponseObject, "id", id);
        }
        PVOID error = PhCreateJsonObject();
        PhAddJsonObject(error, "code", "-32601");
        PhAddJsonObject(error, "message", "Method not found");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
    }

    PhDereferenceObject(methodUtf8);
}

// Main MCP server loop
NTSTATUS McpBridgeRun(
    VOID
    )
{
    PPH_STRING requestLine = NULL;
    PVOID requestObject = NULL;
    PVOID responseObject = NULL;
    NTSTATUS status;

    MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: entering main loop");

    while (TRUE)
    {
        // Step 1: Read MCP request from stdin (supports MCP framing and raw JSON)
        status = McpReadRequest(&requestLine);
        if (!NT_SUCCESS(status))
        {
            if (status == STATUS_END_OF_FILE)
            {
                MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: stdin closed, exiting");
                status = STATUS_SUCCESS;
            }
            else
            {
                MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: McpReadLine failed (0x%08X)", (ULONG)status);
            }
            break;
        }

        MCP_BRIDGE_DEBUG_PRINTF(
            "McpBridgeRun: received request (length=%lu chars)",
            (ULONG)(requestLine ? requestLine->Length / sizeof(WCHAR) : 0)
            );

        // Debug: dump full JSON string
        if (requestLine)
        {
            PPH_BYTES utf8 = PhConvertUtf16ToUtf8Ex(requestLine->Buffer, requestLine->Length);
            if (utf8)
            {
                MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: JSON content: %.*s", 
                    (int)(utf8->Length > 500 ? 500 : utf8->Length), utf8->Buffer);
                PhDereferenceObject(utf8);
            }
        }

        // Step 2: Parse JSON request
        status = PhCreateJsonParserEx(&requestObject, requestLine, TRUE);
        if (!NT_SUCCESS(status))
        {
            MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: failed to parse JSON request (status=0x%08X)", (ULONG)status);
            PhDereferenceObject(requestLine);
            continue; // Skip invalid JSON
        }

        PhDereferenceObject(requestLine);

        // Step 3: Process request
        McpBridgeProcessRequest(requestObject, &responseObject);

        // Step 4: Send response
        if (responseObject)
        {
            MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: writing response");
            
            // Log response details before writing
            SIZE_T responseSize = 0;
            PCSTR responsePreview = json_object_to_json_string_length(responseObject, JSON_C_TO_STRING_PLAIN, &responseSize);
            if (responsePreview && responseSize > 0) {
                SIZE_T previewLen = responseSize < 100 ? responseSize : 100;
                CHAR preview[101];
                memcpy(preview, responsePreview, previewLen);
                preview[previewLen] = '\0';
                MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: response preview (first %zu bytes): %s", previewLen, preview);
                MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: full response size: %zu bytes", responseSize);
            }
            
            NTSTATUS writeStatus = McpWriteResponse(responseObject);
            MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: McpWriteResponse returned status=0x%08X", (ULONG)writeStatus);
            
            PhFreeJsonObject(responseObject);
            responseObject = NULL;
        }
        else
        {
            MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: no response object to write");
        }

        PhFreeJsonObject(requestObject);
        requestObject = NULL;
    }

    MCP_BRIDGE_DEBUG_PRINTF("McpBridgeRun: exiting main loop");
    return status;
}
