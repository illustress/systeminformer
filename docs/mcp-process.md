# MCP Process Access Documentation

## Overview

The System Informer MCP server exposes process inspection capabilities through the Model Context Protocol (MCP), allowing AI agents to query system information without requiring the System Informer GUI.

## MVP Scope

The initial implementation (MVP) provides:

- **Process enumeration**: List all running processes
- **Process details**: Get detailed information about specific processes (with optional environment variables)
- **Thread enumeration**: List all threads for a process
- **Module enumeration**: List all loaded modules/DLLs for a process
- **Memory region enumeration**: List all memory regions for a process
- **Handle enumeration**: List all open handles for a process
- **JSON-RPC 2.0**: Standard protocol over stdio
- **JSON schemas**: Validated response formats

## Out of Scope (MVP)

- Network connection introspection
- Service control operations
- Write operations (terminate, suspend, resume, etc.)
- Authentication and authorization
- Multi-transport support

## Architecture

### Three-Layer Design

1. **SDK Wrapper Layer** (`mcp_process_api.c/h`)

   - Wraps System Informer SDK calls
   - Converts `PH_PROCESS_ITEM` structures to neutral `MCP_PROCESS_INFO` structs
   - Manages object lifetimes (reference counting)

2. **Serialization Layer** (`json_serializer.c/h`)

   - Converts neutral structs to JSON objects
   - Uses phlib's JSON helpers (`PhCreateJsonObject`, `PhAddJsonObject`, etc.)
   - Outputs schema-compliant JSON

3. **Tool Handlers** (`tool_handlers.c`)
   - Parse MCP request parameters using shared helpers
   - Invoke SDK wrapper functions
   - Serialize results
   - Package JSON-RPC responses
   - Shared parameter parsing helpers ensure consistent validation across all tools

### Server Loop

The main server (`mcp_server.c`) implements:

- MCP stdio framing with Content-Length headers
- JSON-RPC 2.0 request parsing
- Tool dispatch via registration table
- Response serialization and writing to stdout

### Transport Protocol

The server uses MCP stdio framing, which requires Content-Length headers for both requests and responses:

**Request Format:**

```
Content-Length: <number>\r\n\r\n<json-body>
```

**Response Format:**

```
Content-Length: <number>\r\n\r\n<json-body>
```

The Content-Length header specifies the exact number of bytes in the JSON body. Headers are case-insensitive (e.g., `Content-Length:`, `content-length:`, `Content-length:` are all accepted).

## SDK APIs Used

### Process Operations

- `PhEnumProcessItems()` - Enumerate all processes
- `PhReferenceProcessItem()` - Get process by PID
- `PhGetProcessImageFileName*()` - Get executable path
- `PhGetProcessCommandLine()` - Get command line
- `PhGetProcessPriorityClass()` - Get priority class
- `PhGetProcessEnvironment()` - Get process environment block (requires PROCESS_VM_READ)
- `PhEnumProcessEnvironmentVariables()` - Enumerate environment variables

### Thread Operations

- `PhOpenProcess()` - Open process handle (PROCESS_QUERY_INFORMATION | PROCESS_VM_READ)
- `PhEnumNextThread()` - Enumerate threads with callback
- `PhGetThreadBasicInformation()` - Get thread basic info
- `PhGetThreadTimes()` - Get thread CPU times

### Module Operations

- `PhEnumProcessModulesEx()` - Enumerate process modules with callback
- Supports mapped file name resolution via flags

### Memory Operations

- `PhQueryMemoryItemList()` - Query memory regions with flags
  - `PH_QUERY_MEMORY_REGION_TYPE` - Include region type information
  - `PH_QUERY_MEMORY_WS_COUNTERS` - Include working set counters

### Handle Operations

- `PhEnumHandlesGeneric()` - Primary method for handle enumeration (process-specific with snapshot)
- `PhEnumProcessHandles()` - Fallback method (Windows 8+, process-specific)
- `PhGetHandleInformation()` - Get handle object name and type
- May require `SeDebugPrivilege` for cross-process handle enumeration

### Data Structures

- `PH_PROCESS_ITEM` - System Informer process structure
- `MCP_PROCESS_INFO` - Neutral process structure for serialization
- `MCP_THREAD_LIST`, `MCP_MODULE_LIST`, `MCP_MEMORY_LIST`, `MCP_HANDLE_LIST` - Container structures
- `MCP_THREAD_INFO`, `MCP_MODULE_INFO`, `MCP_MEMORY_REGION_INFO`, `MCP_HANDLE_INFO` - Per-record structures

## Schema Validation

JSON schemas are located in `tools/McpServer/schemas/`:

- `process_info.json` - Individual process schema (includes enhanced fields: peak memory, page faults, I/O counters, optional environment array)
- `process_list.json` - Process list array schema
- `thread_info.json` - Thread information schema
- `module_info.json` - Module/DLL information schema
- `memory_region_info.json` - Memory region information schema
- `handle_info.json` - Handle information schema

Schemas follow JSON Schema Draft 7 and can be validated using standard tools. Schemas are automatically copied to the output directory during build.

## Example Usage

### List All Processes

```json
{
  "jsonrpc": "2.0",
  "method": "list_processes",
  "params": {},
  "id": 1
}
```

### Get Process Details

```json
{
  "jsonrpc": "2.0",
  "method": "get_process_details",
  "params": {
    "processId": 1234,
    "includeEnvironment": false
  },
  "id": 2
}
```

### List Threads

```json
{
  "jsonrpc": "2.0",
  "method": "list_threads",
  "params": {
    "processId": 1234
  },
  "id": 3
}
```

### List Modules

```json
{
  "jsonrpc": "2.0",
  "method": "list_modules",
  "params": {
    "processId": 1234
  },
  "id": 4
}
```

### List Memory Regions

```json
{
  "jsonrpc": "2.0",
  "method": "list_memory_regions",
  "params": {
    "processId": 1234
  },
  "id": 5
}
```

### List Handles

```json
{
  "jsonrpc": "2.0",
  "method": "list_handles",
  "params": {
    "processId": 1234
  },
  "id": 6
}
```

### Response Format

```json
{
  "jsonrpc": "2.0",
  "result": {
    "processId": 1234,
    "processName": "notepad.exe",
    "fileName": "C:\\Windows\\System32\\notepad.exe",
    "commandLine": "notepad.exe",
    "sessionId": 1,
    "userName": "DOMAIN\\user",
    "isElevated": 0,
    "cpuUsage": 0.5,
    "workingSetSize": 12345678,
    "privateBytes": 9876543,
    "numberOfThreads": 3,
    "numberOfHandles": 45
  },
  "id": 2
}
```

## Build Integration

The MCP server is integrated into the System Informer CMake build system:

- `tools/McpServer/CMakeLists.txt` - Build configuration
- `tools/CMakeLists.txt` - Subdirectory inclusion
- Links against: `phnt`, `phlib`, `SystemInformer`

## Testing

Smoke tests can be performed by sending properly formatted MCP requests via stdin. Note that the server requires Content-Length headers:

**Example using PowerShell:**

```powershell
$json = '{"jsonrpc":"2.0","method":"list_processes","params":{},"id":1}'
$jsonBytes = [System.Text.Encoding]::UTF8.GetBytes($json)
$header = "Content-Length: $($jsonBytes.Length)`r`n`r`n"
$headerBytes = [System.Text.Encoding]::UTF8.GetBytes($header)
$stream = New-Object System.IO.MemoryStream
$stream.Write($headerBytes, 0, $headerBytes.Length)
$stream.Write($jsonBytes, 0, $jsonBytes.Length)
$request = $stream.ToArray()
$stream.Close()
$request | .\McpServer.exe
```

**Example using a proper MCP client:**
The server is designed to work with standard MCP clients that handle Content-Length framing automatically. Direct pipe testing requires manual header construction.

## Access Rights and Privileges

### Process Access Rights

Most operations require:

- `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ` (preferred)
- Falls back to `PROCESS_QUERY_LIMITED_INFORMATION` when full access is unavailable

### Thread Access Rights

- `THREAD_QUERY_INFORMATION` - Required for thread enumeration

### Handle Enumeration

- Primary: `PhEnumHandlesGeneric` with snapshot (process-specific, requires `PROCESS_QUERY_INFORMATION`)
- Fallback: `PhEnumProcessHandles` (Windows 8+, requires `PROCESS_QUERY_INFORMATION`)
- May require `SeDebugPrivilege` for cross-process handle enumeration
- Returns `STATUS_PRIVILEGE_NOT_HELD` if access is denied

### Environment Variables

- Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ` access
- Only included when `includeEnvironment` parameter is explicitly set to `true`
- Can be large, so opt-in design avoids unnecessary performance cost

## Future Enhancements

1. **Filtering and Pagination**

   - Filter by process name, user, session
   - Limit result count
   - Cursor-based pagination

2. **Security**

   - Authentication tokens
   - Role-based access control
   - Audit logging

3. **Transport Options**
   - HTTP/HTTPS server
   - WebSocket support
   - Named pipes
