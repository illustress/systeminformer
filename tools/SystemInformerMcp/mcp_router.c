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
    PVOID requiredArray = NULL;
    PVOID id = NULL;
    PVOID processIdProperty = NULL;
    PVOID processIdPropertyOptional = NULL;
    PVOID moduleNameProperty = NULL;
    PVOID moduleNamePropertyRequired = NULL;
    PVOID moduleHashProperty = NULL;
    PVOID dumpTypeProperty = NULL;
    PVOID addressProperty = NULL;
    PVOID sizeProperty = NULL;
    PVOID threadIdProperty = NULL;
    PVOID filtersProperty = NULL;
    PVOID durationProperty = NULL;
    PVOID companyNameProperty = NULL;

    *ResponseObject = PhCreateJsonObject();
    PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");

    id = PhGetJsonObject(RequestObject, "id");
    if (id)
    {
        json_object_get(id);
        PhAddJsonObjectValue(*ResponseObject, "id", id);
    }

    toolsArray = PhCreateJsonArray();

    // Helper lambdas would be nice, but we inline to keep dependencies simple.

    // listProcesses
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listProcesses");
    PhAddJsonObject(toolObject, "description", "List all running processes.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // getProcessDetails
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "getProcessDetails");
    PhAddJsonObject(toolObject, "description", "Get detailed information about a specific process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // getProcessHandles
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "getProcessHandles");
    PhAddJsonObject(toolObject, "description", "Enumerate handles opened by a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listThreads
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listThreads");
    PhAddJsonObject(toolObject, "description", "List threads for a specific process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listModules
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listModules");
    PhAddJsonObject(toolObject, "description", "List modules/DLLs loaded in a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listMemoryRegions
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listMemoryRegions");
    PhAddJsonObject(toolObject, "description", "List memory regions for a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listNetworkConnections
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listNetworkConnections");
    PhAddJsonObject(toolObject, "description", "Surface TCP/UDP endpoints (optionally filtered by process).");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdPropertyOptional = PhCreateJsonObject();
    PhAddJsonObject(processIdPropertyOptional, "type", "number");
    PhAddJsonObject(processIdPropertyOptional, "description", "Process ID (optional)");
    PhAddJsonObjectValue(properties, "processId", processIdPropertyOptional);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listOpenFiles
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listOpenFiles");
    PhAddJsonObject(toolObject, "description", "Enumerate file handles for a process or system-wide.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdPropertyOptional = PhCreateJsonObject();
    PhAddJsonObject(processIdPropertyOptional, "type", "number");
    PhAddJsonObject(processIdPropertyOptional, "description", "Process ID (optional)");
    PhAddJsonObjectValue(properties, "processId", processIdPropertyOptional);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // getJobDetails
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "getJobDetails");
    PhAddJsonObject(toolObject, "description", "Report the job object attached to a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listJobMembers
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listJobMembers");
    PhAddJsonObject(toolObject, "description", "List all processes within the same job object.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // captureMinidump
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "captureMinidump");
    PhAddJsonObject(toolObject, "description", "Capture a diagnostic dump for a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    dumpTypeProperty = PhCreateJsonObject();
    PhAddJsonObject(dumpTypeProperty, "type", "string");
    PhAddJsonObject(dumpTypeProperty, "description", "Dump type: mini, normal, or full (default mini)");
    PhAddJsonObjectValue(properties, "dumpType", dumpTypeProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // queryProcessMemory
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "queryProcessMemory");
    PhAddJsonObject(toolObject, "description", "Read a region of a process's virtual address space.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    addressProperty = PhCreateJsonObject();
    PhAddJsonObject(addressProperty, "type", "string");
    PhAddJsonObject(addressProperty, "description", "Base address (hex string)");
    PhAddJsonObjectValue(properties, "address", addressProperty);
    sizeProperty = PhCreateJsonObject();
    PhAddJsonObject(sizeProperty, "type", "number");
    PhAddJsonObject(sizeProperty, "description", "Size in bytes (max 65536)");
    PhAddJsonObjectValue(properties, "size", sizeProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonArrayObject(requiredArray, json_object_new_string("address"));
    PhAddJsonArrayObject(requiredArray, json_object_new_string("size"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // suspendProcess
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "suspendProcess");
    PhAddJsonObject(toolObject, "description", "Suspend all threads in a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // resumeProcess
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "resumeProcess");
    PhAddJsonObject(toolObject, "description", "Resume suspended threads in a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listServicesByProcess
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listServicesByProcess");
    PhAddJsonObject(toolObject, "description", "List services hosted by the specified process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // searchModules
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "searchModules");
    PhAddJsonObject(toolObject, "description", "Search loaded modules by name or hash.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdPropertyOptional = PhCreateJsonObject();
    PhAddJsonObject(processIdPropertyOptional, "type", "number");
    PhAddJsonObject(processIdPropertyOptional, "description", "Process ID (optional)");
    PhAddJsonObjectValue(properties, "processId", processIdPropertyOptional);
    moduleNameProperty = PhCreateJsonObject();
    PhAddJsonObject(moduleNameProperty, "type", "string");
    PhAddJsonObject(moduleNameProperty, "description", "Module name/prefix");
    PhAddJsonObjectValue(properties, "moduleName", moduleNameProperty);
    moduleHashProperty = PhCreateJsonObject();
    PhAddJsonObject(moduleHashProperty, "type", "string");
    PhAddJsonObject(moduleHashProperty, "description", "Module hash");
    PhAddJsonObjectValue(properties, "moduleHash", moduleHashProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // getWindowTree
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "getWindowTree");
    PhAddJsonObject(toolObject, "description", "List top-level windows for a GUI process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // queryModuleExports
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "queryModuleExports");
    PhAddJsonObject(toolObject, "description", "Dump a module's export table.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    moduleNamePropertyRequired = PhCreateJsonObject();
    PhAddJsonObject(moduleNamePropertyRequired, "type", "string");
    PhAddJsonObject(moduleNamePropertyRequired, "description", "Module name");
    PhAddJsonObjectValue(properties, "moduleName", moduleNamePropertyRequired);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonArrayObject(requiredArray, json_object_new_string("moduleName"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // queryModuleImports
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "queryModuleImports");
    PhAddJsonObject(toolObject, "description", "List imported DLLs/functions from a module.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    moduleNamePropertyRequired = PhCreateJsonObject();
    PhAddJsonObject(moduleNamePropertyRequired, "type", "string");
    PhAddJsonObject(moduleNamePropertyRequired, "description", "Module name");
    PhAddJsonObjectValue(properties, "moduleName", moduleNamePropertyRequired);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonArrayObject(requiredArray, json_object_new_string("moduleName"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // captureThreadStack
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "captureThreadStack");
    PhAddJsonObject(toolObject, "description", "Capture stack traces for one or all threads in a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    threadIdProperty = PhCreateJsonObject();
    PhAddJsonObject(threadIdProperty, "type", "number");
    PhAddJsonObject(threadIdProperty, "description", "Thread ID (optional)");
    PhAddJsonObjectValue(properties, "threadId", threadIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // monitorProcessEvents
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "monitorProcessEvents");
    PhAddJsonObject(toolObject, "description", "Monitor process start/exit events with optional filters.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    filtersProperty = PhCreateJsonObject();
    PhAddJsonObject(filtersProperty, "type", "object");
    PhAddJsonObject(filtersProperty, "description", "Optional filters (name, session, eventTypes)");
    PhAddJsonObjectValue(properties, "filters", filtersProperty);
    durationProperty = PhCreateJsonObject();
    PhAddJsonObject(durationProperty, "type", "number");
    PhAddJsonObject(durationProperty, "description", "Duration in seconds (0 for snapshot, default 60)");
    PhAddJsonObjectValue(properties, "duration", durationProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // dumpTokenInfo
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "dumpTokenInfo");
    PhAddJsonObject(toolObject, "description", "Return security token details for a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listPerformanceCounters
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listPerformanceCounters");
    PhAddJsonObject(toolObject, "description", "Return per-process performance counters (IO, faults, CPU).");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // queryThreadWaits
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "queryThreadWaits");
    PhAddJsonObject(toolObject, "description", "Return wait reason/channel for threads in a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // listProcessModulesBySignature
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "listProcessModulesBySignature");
    PhAddJsonObject(toolObject, "description", "Search for modules by company name or hash across processes.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdPropertyOptional = PhCreateJsonObject();
    PhAddJsonObject(processIdPropertyOptional, "type", "number");
    PhAddJsonObject(processIdPropertyOptional, "description", "Process ID (optional)");
    PhAddJsonObjectValue(properties, "processId", processIdPropertyOptional);
    companyNameProperty = PhCreateJsonObject();
    PhAddJsonObject(companyNameProperty, "type", "string");
    PhAddJsonObject(companyNameProperty, "description", "Company name to match");
    PhAddJsonObjectValue(properties, "companyName", companyNameProperty);
    moduleNameProperty = PhCreateJsonObject();
    PhAddJsonObject(moduleNameProperty, "type", "string");
    PhAddJsonObject(moduleNameProperty, "description", "Module name to match");
    PhAddJsonObjectValue(properties, "moduleName", moduleNameProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // queryMemoryUsage
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "queryMemoryUsage");
    PhAddJsonObject(toolObject, "description", "Provide working set breakdown for a process.");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

    // enumerateApcQueue
    toolObject = PhCreateJsonObject();
    PhAddJsonObject(toolObject, "name", "enumerateApcQueue");
    PhAddJsonObject(toolObject, "description", "Inspect pending APCs for threads (requires KPH extensions).");
    inputSchema = PhCreateJsonObject();
    PhAddJsonObject(inputSchema, "type", "object");
    properties = PhCreateJsonObject();
    processIdProperty = PhCreateJsonObject();
    PhAddJsonObject(processIdProperty, "type", "number");
    PhAddJsonObject(processIdProperty, "description", "Process ID");
    PhAddJsonObjectValue(properties, "processId", processIdProperty);
    PhAddJsonObjectValue(inputSchema, "properties", properties);
    requiredArray = PhCreateJsonArray();
    PhAddJsonArrayObject(requiredArray, json_object_new_string("processId"));
    PhAddJsonObjectValue(inputSchema, "required", requiredArray);
    PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
    PhAddJsonArrayObject(toolsArray, toolObject);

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
        PhAddJsonObjectInt64(error, "code", -32602);
        PhAddJsonObject(error, "message", "Invalid params: params object required");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        return;
    }

    // Step 2: Extract tool name and arguments from params
    toolNameString = PhGetJsonValueAsString(paramsObject, "name");
    if (!toolNameString)
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObjectInt64(error, "code", -32602);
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
        PhAddJsonObjectInt64(error, "code", -32603);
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
    else if (strcmp(toolName, "listNetworkConnections") == 0)
    {
        pluginMethod = "list_network_connections";
    }
    else if (strcmp(toolName, "listOpenFiles") == 0)
    {
        pluginMethod = "list_open_files";
    }
    else if (strcmp(toolName, "getJobDetails") == 0)
    {
        pluginMethod = "get_job_details";
    }
    else if (strcmp(toolName, "listJobMembers") == 0)
    {
        pluginMethod = "list_job_members";
    }
    else if (strcmp(toolName, "captureMinidump") == 0)
    {
        pluginMethod = "capture_minidump";
    }
    else if (strcmp(toolName, "queryProcessMemory") == 0)
    {
        pluginMethod = "query_process_memory";
    }
    else if (strcmp(toolName, "suspendProcess") == 0)
    {
        pluginMethod = "suspend_process";
    }
    else if (strcmp(toolName, "resumeProcess") == 0)
    {
        pluginMethod = "resume_process";
    }
    else if (strcmp(toolName, "listServicesByProcess") == 0)
    {
        pluginMethod = "list_services_by_process";
    }
    else if (strcmp(toolName, "searchModules") == 0)
    {
        pluginMethod = "search_modules";
    }
    else if (strcmp(toolName, "getWindowTree") == 0)
    {
        pluginMethod = "get_window_tree";
    }
    else if (strcmp(toolName, "queryModuleExports") == 0)
    {
        pluginMethod = "query_module_exports";
    }
    else if (strcmp(toolName, "queryModuleImports") == 0)
    {
        pluginMethod = "query_module_imports";
    }
    else if (strcmp(toolName, "captureThreadStack") == 0)
    {
        pluginMethod = "capture_thread_stack";
    }
    else if (strcmp(toolName, "monitorProcessEvents") == 0)
    {
        pluginMethod = "monitor_process_events";
    }
    else if (strcmp(toolName, "dumpTokenInfo") == 0)
    {
        pluginMethod = "dump_token_info";
    }
    else if (strcmp(toolName, "listPerformanceCounters") == 0)
    {
        pluginMethod = "list_performance_counters";
    }
    else if (strcmp(toolName, "queryThreadWaits") == 0)
    {
        pluginMethod = "query_thread_waits";
    }
    else if (strcmp(toolName, "listProcessModulesBySignature") == 0)
    {
        pluginMethod = "list_process_modules_by_signature";
    }
    else if (strcmp(toolName, "queryMemoryUsage") == 0)
    {
        pluginMethod = "query_memory_usage";
    }
    else if (strcmp(toolName, "enumerateApcQueue") == 0)
    {
        pluginMethod = "enumerate_apc_queue";
    }
    else
    {
        PVOID error = PhCreateJsonObject();
        PhAddJsonObjectInt64(error, "code", -32601);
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
        PhAddJsonObjectInt64(error, "code", -32603);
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
        PhFreeJsonObject(pluginResponse);
        PVOID error = PhCreateJsonObject();
        PhAddJsonObjectInt64(error, "code", -32603);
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
        PhAddJsonObjectInt64(error, "code", -32603);
        PhAddJsonObject(error, "message", "Internal error: failed to serialize result");
        PhAddJsonObjectValue(*ResponseObject, "error", error);
        PhFreeJsonObject(pluginResult);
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
        PhAddJsonObjectInt64(error, "code", -32600);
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
        PhAddJsonObjectInt64(error, "code", -32603);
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
        PhAddJsonObjectInt64(error, "code", -32601);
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
