# MCP Process Access Documentation

## Overview

The System Informer MCP server exposes process inspection capabilities through the Model Context Protocol (MCP), allowing AI agents to query system information without requiring the System Informer GUI.

## Tool Overview

The MCP server provides comprehensive system inspection capabilities:

### Core Process Tools

- **Process enumeration**: List all running processes with filtering
- **Process details**: Get detailed information about specific processes (with optional environment variables)
- **Thread enumeration**: List all threads for a process
- **Module enumeration**: List all loaded modules/DLLs for a process
- **Memory region enumeration**: List all memory regions for a process
- **Handle enumeration**: List all open handles for a process

### Advanced Inspection Tools

- **File handle enumeration**: Enumerate file handles with paths, access masks, and lock information
- **Network connection enumeration**: List active TCP/UDP connections per process or system-wide
- **Job object inspection**: Query job object details, limits, and member processes
- **Memory reading**: Read process memory with hex/ASCII dumps (up to 64KB)
- **Service mapping**: Map Windows services to their hosting processes
- **Module search**: Find processes with specific loaded modules (by name or hash)
- **Window enumeration**: Get window information for GUI processes

### Process Control Tools (Admin Required)

- **Process suspension**: Suspend all threads of a process
- **Process resumption**: Resume all threads of a process
- **Minidump generation**: Create process memory dumps (minimal, normal, or full)

### Protocol & Validation

- **JSON-RPC 2.0**: Standard protocol over stdio
- **JSON schemas**: Validated response formats for all tools
- **MCP stdio framing**: Content-Length headers for reliable communication

## Out of Scope

- Process termination
- Authentication and authorization
- Multi-transport support (HTTP, WebSocket)
- Real-time monitoring and event notifications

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
- `PhGetHandleInformationEx()` - Get extended handle information including file object metadata
- `PhGetHandleFileName()` - Get file path from file handle
- May require `SeDebugPrivilege` for cross-process handle enumeration

### File Handle Operations

- `PhEnumHandlesGeneric()` - Enumerate handles with filtering by object type
- `PhGetHandleInformationEx()` - Get file handle metadata (access mask, share mode)
- `PhGetHandleFileName()` - Resolve file path from handle

### Network Operations

- `PhEnumNetworkItemsByProcessId()` - Enumerate network connections for a specific process
- `PhGetNetworkConnections()` - Get all network connections (system-wide)
- Supports TCP4, TCP6, UDP4, UDP6 protocols
- Includes connection state information

### Job Object Operations

- `KphOpenProcessJob()` - Open job object for a process (requires KPH)
- `NtIsProcessInJob()` - Check if process is in a job (fallback)
- `PhGetJobExtendedLimits()` - Get job limit information
- `PhGetJobBasicUIRestrictions()` - Get UI restriction information
- `KphGetJobProcessIds()` - Enumerate processes in a job (requires KPH)

### Memory Operations

- `PhReadVirtualMemory()` - Read process memory
- `NtReadVirtualMemory()` - Native memory reading API
- Supports hex dump and ASCII representation generation

### Process Control Operations

- `NtSuspendProcess()` - Suspend all threads in a process
- `NtResumeProcess()` - Resume all threads in a process
- Requires `PROCESS_SUSPEND_RESUME` access and administrator privileges

### Service Operations

- `PhEnumServices()` - Enumerate all Windows services
- Service Control Manager (SCM) integration for service-to-process mapping

### Window Operations

- `PhEnumWindows()` - Enumerate top-level windows
- `PhGetWindowClientId()` - Get process/thread ID from window handle
- `PhGetWindowTextEx()` - Get window title text
- `GetClassName()` - Get window class name
- `GetWindowLongPtr()` - Get window styles
- `EnumChildWindows()` - Enumerate child windows

### Minidump Operations

- `PhWriteMiniDumpProcess()` - Generate process minidump
- Supports multiple dump types (minimal, normal, full)
- Automatic path generation with timestamps

### Data Structures

- `PH_PROCESS_ITEM` - System Informer process structure
- `MCP_PROCESS_INFO` - Neutral process structure for serialization
- `MCP_THREAD_LIST`, `MCP_MODULE_LIST`, `MCP_MEMORY_LIST`, `MCP_HANDLE_LIST` - Container structures
- `MCP_THREAD_INFO`, `MCP_MODULE_INFO`, `MCP_MEMORY_REGION_INFO`, `MCP_HANDLE_INFO` - Per-record structures
- `MCP_FILE_HANDLE_INFO`, `MCP_FILE_HANDLE_LIST` - File handle structures
- `MCP_NETWORK_CONNECTION_INFO`, `MCP_NETWORK_CONNECTION_LIST` - Network connection structures
- `MCP_JOB_INFO`, `MCP_JOB_MEMBER_LIST` - Job object structures
- `MCP_MEMORY_QUERY_RESULT` - Memory query result structure
- `MCP_SERVICE_INFO`, `MCP_SERVICE_LIST` - Service information structures
- `MCP_WINDOW_INFO`, `MCP_WINDOW_TREE` - Window information structures
- `MCP_MODULE_SEARCH_RESULT`, `MCP_MODULE_SEARCH_MATCH` - Module search structures

## Schema Validation

JSON schemas are located in `tools/McpServer/schemas/`:

- `process_info.json` - Individual process schema (includes enhanced fields: peak memory, page faults, I/O counters, optional environment array)
- `process_list.json` - Process list array schema
- `thread_info.json` - Thread information schema
- `module_info.json` - Module/DLL information schema
- `memory_region_info.json` - Memory region information schema
- `handle_info.json` - Handle information schema
- `file_handle_info.json` - File handle information schema (includes path, access mask, share mode, lock info)
- `network_connection_info.json` - Network connection schema (includes protocol, addresses, ports, state)
- `job_info.json` - Job object schema (includes limits, UI restrictions, member process IDs)
- `memory_query_result.json` - Memory query result schema (includes hex dump and ASCII dump)
- `service_info.json` - Service information schema (includes service name, display name, status, type)
- `window_info.json` - Window information schema (includes title, class, styles, parent/child relationships)
- `module_search_result.json` - Module search result schema (includes process info and module details)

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

### List Open Files

```json
{
  "jsonrpc": "2.0",
  "method": "list_open_files",
  "params": {
    "processId": 1234,
    "filePathFilter": "C:\\Windows"
  },
  "id": 7
}
```

### List Network Connections

```json
{
  "jsonrpc": "2.0",
  "method": "list_network_connections",
  "params": {
    "processId": 1234
  },
  "id": 8
}
```

### Get Job Details

```json
{
  "jsonrpc": "2.0",
  "method": "get_job_details",
  "params": {
    "processId": 1234
  },
  "id": 9
}
```

### List Job Members

```json
{
  "jsonrpc": "2.0",
  "method": "list_job_members",
  "params": {
    "processId": 1234
  },
  "id": 10
}
```

### Capture Minidump

```json
{
  "jsonrpc": "2.0",
  "method": "capture_minidump",
  "params": {
    "processId": 1234,
    "dumpType": 2,
    "outputPath": "C:\\dumps\\process_1234.dmp"
  },
  "id": 11
}
```

### Query Process Memory

```json
{
  "jsonrpc": "2.0",
  "method": "query_process_memory",
  "params": {
    "processId": 1234,
    "baseAddress": "0x7FF123456789",
    "size": 512
  },
  "id": 12
}
```

### Suspend Process

```json
{
  "jsonrpc": "2.0",
  "method": "suspend_process",
  "params": {
    "processId": 1234
  },
  "id": 13
}
```

### Resume Process

```json
{
  "jsonrpc": "2.0",
  "method": "resume_process",
  "params": {
    "processId": 1234
  },
  "id": 14
}
```

### List Services by Process

```json
{
  "jsonrpc": "2.0",
  "method": "list_services_by_process",
  "params": {
    "processId": 1234
  },
  "id": 15
}
```

### Search Modules

```json
{
  "jsonrpc": "2.0",
  "method": "search_modules",
  "params": {
    "moduleName": "kernel32",
    "processIdFilter": 1234
  },
  "id": 16
}
```

### Get Window Tree

```json
{
  "jsonrpc": "2.0",
  "method": "get_window_tree",
  "params": {
    "processId": 1234
  },
  "id": 17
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

### File Handle Enumeration

- Process-specific: Requires `PROCESS_QUERY_INFORMATION`
- System-wide: Requires `SeDebugPrivilege`
- Returns `STATUS_PRIVILEGE_NOT_HELD` if system-wide enumeration attempted without privileges

### Network Connection Enumeration

- No special privileges required
- Uses System Informer's network provider (`netprv.c`)
- Supports both IPv4 and IPv6 connections

### Job Object Queries

- Requires KPH (KSystemInformer) for full functionality
- Falls back to `NtIsProcessInJob` if KPH unavailable
- May return limited information without KPH

### Memory Reading

- Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ` access
- Maximum 64KB per query to prevent resource exhaustion
- Returns `STATUS_ACCESS_DENIED` if memory is not readable

### Process Control (Suspend/Resume)

- Requires `PROCESS_SUSPEND_RESUME` access
- Requires administrator privileges (elevated process)
- Returns `STATUS_PRIVILEGE_NOT_HELD` if not elevated

### Minidump Generation

- Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUMP` access
- Some dump types may require administrator privileges
- Full dumps can be very large (entire process memory)

### Service Enumeration

- No special privileges required
- Uses Service Control Manager (SCM) APIs
- May require elevated privileges for some service information

### Window Enumeration

- No special privileges required
- Uses standard Windows window enumeration APIs
- Only returns windows for the specified process

## Network Connection States

TCP connection states returned by `list_network_connections`:

- `LISTENING`: Server socket waiting for connections
- `ESTABLISHED`: Active connection
- `TIME_WAIT`: Connection closing, waiting for timeout
- `CLOSE_WAIT`: Remote side closed, local side waiting to close
- `FIN_WAIT_1`, `FIN_WAIT_2`: Connection closing states
- `CLOSING`: Both sides closing simultaneously
- `LAST_ACK`: Final acknowledgment state
- `SYN_SENT`, `SYN_RECEIVED`: Connection establishment states

UDP connections show no state (stateless protocol).

## Job Object Limits

Job objects can enforce various limits on member processes:

- **CPU Limits**: Per-job CPU rate limits, CPU affinity
- **Memory Limits**: Working set limits, commit charge limits
- **I/O Limits**: I/O rate limits, I/O priority
- **UI Restrictions**: Desktop access, system parameters, display settings
- **Process Limits**: Maximum number of processes, active processes

The `get_job_details` tool returns these limits when available.

## Minidump Types

The `capture_minidump` tool supports three dump types:

1. **Minimal (0)**: Basic process information, thread stacks, loaded modules
   - Smallest size, fastest generation
   - Useful for basic crash analysis

2. **Normal (1)**: Includes handle data, unloaded modules, memory info, thread info
   - Balanced size and information
   - Most common choice for debugging

3. **Full (2)**: Complete memory dump with all process memory
   - Largest size, includes all memory pages
   - Useful for complete forensic analysis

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

4. **Additional Operations**
   - Process termination
   - Thread creation/termination
   - Memory writing (with safety checks)
   - Registry key enumeration

5. **Real-time Monitoring**
   - Event notifications for process creation/termination
   - Network connection monitoring
   - Performance counter subscriptions
