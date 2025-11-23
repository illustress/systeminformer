# MCP Process Access Documentation

## Overview

The System Informer MCP server exposes process inspection capabilities through the Model Context Protocol (MCP), allowing AI agents to query system information without requiring the System Informer GUI.

## MVP Scope

The initial implementation (MVP) provides:

- **Process enumeration**: List all running processes
- **Process details**: Get detailed information about specific processes
- **JSON-RPC 2.0**: Standard protocol over stdio
- **JSON schemas**: Validated response formats

## Out of Scope (MVP)

- Network connection introspection
- Service control operations
- Write operations (terminate, suspend, resume, etc.)
- Thread, module, memory region, or handle enumeration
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
   - Parse MCP request parameters
   - Invoke SDK wrapper functions
   - Serialize results
   - Package JSON-RPC responses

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

### Data Structures

- `PH_PROCESS_ITEM` - System Informer process structure
- `MCP_PROCESS_INFO` - Neutral process structure for serialization

## Schema Validation

JSON schemas are located in `tools/McpServer/schemas/`:

- `process_info.json` - Individual process schema
- `process_list.json` - Process list array schema

Schemas follow JSON Schema Draft 7 and can be validated using standard tools.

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
    "processId": 1234
  },
  "id": 2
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

## Future Enhancements

1. **Additional Tools**

   - `list_threads` - Enumerate process threads
   - `list_modules` - List loaded DLLs
   - `list_memory_regions` - Memory region information
   - `list_handles` - Open handles enumeration

2. **Filtering and Pagination**

   - Filter by process name, user, session
   - Limit result count
   - Cursor-based pagination

3. **Security**

   - Authentication tokens
   - Role-based access control
   - Audit logging

4. **Transport Options**
   - HTTP/HTTPS server
   - WebSocket support
   - Named pipes
