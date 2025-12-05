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
- **Service mapping**: Map Windows services to their hosting processes (with optional detailed configuration)
- **Module search**: Find processes with specific loaded modules (by name or hash)
- **Window enumeration**: Get window information for GUI processes
- **Module exports/imports**: Dump PE export tables and import directories from loaded modules
- **Stack trace capture**: Capture stack traces for threads (requires SeDebugPrivilege, KPH recommended)
- **Process event monitoring**: Subscribe to process start/exit notifications via polling
- **Security token inspection**: Query process security tokens (integrity level, privileges, groups, AppContainer)
- **Performance counters**: Expose per-process performance metrics (IOPS, faults/sec, context switches/sec, CPU deltas)
- **Thread wait analysis**: Query thread wait reasons, wait channels, and blocked kernel objects
- **Module signature search**: Find processes with modules matching PE hash or company name (with hash caching)
- **Memory usage breakdown**: Provide working set analysis (private vs shareable, top allocations)
- **APC queue inspection**: Inspect pending APCs for threads (requires KPH extension - Phase 2)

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

### Module Export/Import Operations

- `PhLoadMappedImageEx()` - Load PE image from file path
- `PhLoadRemoteMappedImage()` - Load PE image from remote process memory
- `PhGetProcessMappedFileName()` - Get mapped file name for a base address
- `PhGetMappedImageExports()` - Parse export directory from mapped image
- `PhGetMappedImageImports()` - Parse import directory from mapped image
- `PhReadVirtualMemory()` - Read PE headers from remote process memory

### Stack Trace Operations

- `KphCaptureStackBackTraceThread()` - Capture stack trace via KPH (preferred, avoids thread suspension)
- `RtlWalkFrameChain()` - User-mode stack walking (32-bit)
- `StackWalk64()` - User-mode stack walking (64-bit)
- `NtSuspendThread()` / `NtResumeThread()` - Thread suspension/resumption for consistent stack capture
- `PhPrivilegeCheck()` - Check for SeDebugPrivilege
- `PhGetSymbolFromAddress()` - Resolve symbol names from addresses

### Process Event Monitoring

- `McpListProcesses()` - Enumerate current process snapshot
- `McpGetProcessDetails()` - Get detailed process information
- Polling-based mechanism with cached state for process start/exit detection

### Token Operations

- `PhOpenProcessToken()` - Open process token handle
- `PhGetTokenUser()` - Get token user SID
- `PhGetTokenOwner()` - Get token owner SID
- `PhGetTokenPrimaryGroup()` - Get primary group SID
- `PhGetTokenGroups()` - Get token groups (opt-in)
- `PhGetTokenPrivileges()` - Get token privileges (opt-in)
- `PhGetTokenIntegrityLevelEx()` - Get integrity level
- `PhGetTokenElevationType()` / `PhGetTokenElevation()` - Get elevation status
- `PhGetTokenAppContainerSid()` / `PhGetTokenCapabilities()` - Get AppContainer info (Windows 8+, opt-in)

### Performance Counter Operations

- `PhReferenceProcessItem()` - Reference PH_PROCESS_ITEM for delta access
- Accesses `PH_PROCESS_ITEM` delta fields: `IoReadDelta`, `IoWriteDelta`, `PageFaultsDelta`, `ContextSwitchesDelta`, `CpuKernelDelta`, `CpuUserDelta`
- Requires `PH_PROCESS_PROVIDER` to be initialized and running

### Thread Wait Operations

- `PhEnumProcesses()` - Enumerate processes to get `SYSTEM_THREAD_INFORMATION`
- `PhGetThreadLastSystemCall()` - Infer wait channel from last system call
- Accesses `ThreadState` and `WaitReason` from `SYSTEM_THREAD_INFORMATION`
- KPH can provide additional wait object resolution (if available)

### Module Signature Search

- `PhGetFileHash()` - Calculate SHA256 hash of module file
- `PhGetFileStandardInformation()` / `PhGetFileBasicInformation()` - Check file modification time for cache invalidation
- Hash caching with LRU eviction (1000 entries) to minimize disk I/O
- Filters by company name and module name before hashing

### Memory Usage Operations

- `PhGetProcessWsCounters()` - Get working set counters (private/shareable pages)
- `PhGetProcessAppMemoryInformation()` - Get commit usage information
- `PhEnumProcessMemoryRegions()` - Enumerate memory regions with size filtering
- Explicit limits: `topRegionCount` max 50, `minRegionSize` 64KB minimum

### APC Queue Operations

- `KphCommsIsConnected()` - Check if KPH is available
- Requires KPH extension (`KphMsgQueryThreadApcQueue`) - currently returns `STATUS_NOT_IMPLEMENTED` (Phase 1)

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
- `MCP_MODULE_EXPORT_LIST`, `MCP_MODULE_EXPORT_INFO` - Module export structures
- `MCP_MODULE_IMPORT_LIST`, `MCP_MODULE_IMPORT_INFO` - Module import structures
- `MCP_STACK_TRACE_LIST`, `MCP_STACK_FRAME_INFO` - Stack trace structures
- `MCP_PROCESS_EVENT_LIST`, `MCP_PROCESS_EVENT_INFO` - Process event structures
- `MCP_TOKEN_INFO`, `MCP_TOKEN_GROUP_INFO`, `MCP_TOKEN_PRIVILEGE_INFO`, `MCP_TOKEN_CAPABILITY_INFO` - Token information structures
- `MCP_PERFORMANCE_COUNTERS` - Performance counter structures
- `MCP_THREAD_WAIT_LIST`, `MCP_THREAD_WAIT_INFO` - Thread wait information structures
- `MCP_MEMORY_USAGE_INFO`, `MCP_MEMORY_REGION_INFO` - Memory usage structures
- `MCP_APC_LIST`, `MCP_APC_INFO` - APC queue structures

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
- `module_export_list.json` - Module export list schema (includes export name, ordinal, address)
- `module_import_list.json` - Module import list schema (includes imported DLLs and functions)
- `stack_trace_list.json` - Stack trace list schema (includes frame addresses, symbols, offsets)
- `process_event_list.json` - Process event list schema (includes event type, process info, timestamps)
- `token_info.json` - Token information schema (includes integrity level, privileges, groups, AppContainer)
- `performance_counters.json` - Performance counters schema (includes I/O, memory, CPU deltas)
- `thread_wait_info.json` - Thread wait information schema (includes wait reason, channel, blocked object)
- `memory_usage_info.json` - Memory usage schema (includes working set breakdown, top regions)
- `apc_info.json` - APC information schema (includes APC type, routine addresses, pending status)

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

### Query Module Exports

```json
{
  "jsonrpc": "2.0",
  "method": "query_module_exports",
  "params": {
    "processId": 1234,
    "baseAddress": "0x7FF123456789",
    "modulePath": "C:\\Windows\\System32\\kernel32.dll"
  },
  "id": 18
}
```

### Query Module Imports

```json
{
  "jsonrpc": "2.0",
  "method": "query_module_imports",
  "params": {
    "processId": 1234,
    "baseAddress": "0x7FF123456789"
  },
  "id": 19
}
```

### Capture Thread Stack

```json
{
  "jsonrpc": "2.0",
  "method": "capture_thread_stack",
  "params": {
    "processId": 1234,
    "threadId": 5678
  },
  "id": 20
}
```

### Monitor Process Events

```json
{
  "jsonrpc": "2.0",
  "method": "monitor_process_events",
  "params": {
    "duration": 5000,
    "processNameFilter": "notepad.exe",
    "sessionFilter": 1,
    "eventTypes": ["start", "exit"]
  },
  "id": 21
}
```

### Dump Token Info

```json
{
  "jsonrpc": "2.0",
  "method": "dump_token_info",
  "params": {
    "processId": 1234,
    "includeGroups": false,
    "includePrivileges": false,
    "includeAppContainer": false
  },
  "id": 22
}
```

### List Performance Counters

```json
{
  "jsonrpc": "2.0",
  "method": "list_performance_counters",
  "params": {
    "processId": 1234
  },
  "id": 23
}
```

### Query Thread Waits

```json
{
  "jsonrpc": "2.0",
  "method": "query_thread_waits",
  "params": {
    "processId": 1234,
    "threadId": 5678
  },
  "id": 24
}
```

### List Process Modules by Signature

```json
{
  "jsonrpc": "2.0",
  "method": "list_process_modules_by_signature",
  "params": {
    "moduleHash": "a1b2c3d4e5f6...",
    "companyName": "Microsoft Corporation",
    "moduleName": "kernel32.dll"
  },
  "id": 25
}
```

### Query Memory Usage

```json
{
  "jsonrpc": "2.0",
  "method": "query_memory_usage",
  "params": {
    "processId": 1234,
    "includeTopRegions": true,
    "topRegionCount": 10,
    "minRegionSize": 65536
  },
  "id": 26
}
```

### Enumerate APC Queue

```json
{
  "jsonrpc": "2.0",
  "method": "enumerate_apc_queue",
  "params": {
    "processId": 1234,
    "threadId": 5678
  },
  "id": 27
}
```

### List Services by Process (with Config)

```json
{
  "jsonrpc": "2.0",
  "method": "list_services_by_process",
  "params": {
    "processId": 1234,
    "includeConfig": true
  },
  "id": 28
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

### Module Export/Import Queries

- Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ` access
- Module path resolution: attempts lookup via `McpListModules`, falls back to `PhGetProcessMappedFileName`
- Remote-memory PE parsing: used when file path unavailable (in-memory modules)
- Returns `STATUS_INVALID_IMAGE_FORMAT` if PE headers are invalid

### Stack Trace Capture

- Requires `SeDebugPrivilege` (returns `STATUS_PRIVILEGE_NOT_HELD` if not held)
- Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_SUSPEND_RESUME` access
- KPH recommended: avoids thread suspension, provides kernel-mode traces
- Without KPH: manually suspends/resumes threads, may miss kernel frames
- Bitness matching: 32-bit server cannot walk 64-bit stacks (returns error)
- Returns explicit error if KPH unavailable and thread suspension fails

### Process Event Monitoring

- No special privileges required
- Polling-based: compares snapshots over specified duration
- Cached state: maintains previous process list for diff calculation
- Filters: process name, session ID, event types (start/exit)
- Performance: polling interval depends on snapshot cost

### Token Information Queries

- Requires `PROCESS_QUERY_INFORMATION` access
- Groups/privileges/AppContainer: opt-in flags (default `false`) to avoid large buffer allocations
- AppContainer APIs: Windows 8+ only, gracefully handles older OS versions
- Returns `STATUS_ACCESS_DENIED` if token cannot be opened

### Performance Counters

- Requires `PH_PROCESS_PROVIDER` to be initialized and running
- Returns `STATUS_INVALID_PARAMETER` if provider not initialized
- Deltas available after two update cycles (provider collects snapshots periodically)
- Update interval: typically 1 second (configurable via `MCP_PROVIDER_INTERVAL_MS`)

### Thread Wait Queries

- Requires `SeDebugPrivilege` (returns `STATUS_ACCESS_DENIED` if not held)
- Requires `PROCESS_QUERY_INFORMATION` on every PID (via `PhEnumProcesses`)
- Fallback approach: always returns state/reason, attempts channel resolution only if KPH available
- Wait channel/blocked object: may be `null` if not resolvable without KPH

### Module Signature Search

- No special privileges required
- Hash calculation: cached per file path (LRU, 1000 entries)
- Cache invalidation: checks file size and modification time
- Performance: filters by name/company before hashing to minimize disk I/O
- File access errors during hashing: handled gracefully (skips module)

### Memory Usage Queries

- Requires `PROCESS_QUERY_INFORMATION` access
- Top regions enumeration: explicit limits prevent performance issues
  - `topRegionCount`: maximum 50 regions
  - `minRegionSize`: minimum 64KB (filters small regions)
- Returns `STATUS_ACCESS_DENIED` if process cannot be opened

### APC Queue Enumeration

- Requires KPH (KSystemInformer) driver extension
- Currently returns `STATUS_NOT_IMPLEMENTED` (Phase 1)
- Phase 2: requires `KphMsgQueryThreadApcQueue` message to be added to KPH driver
- Returns explicit error message indicating KPH extension requirement

### Service Configuration (Extended)

- `list_services_by_process` with `includeConfig: true`:
  - Requires `SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS` access
  - May require elevated privileges for some service information
  - New fields are optional in JSON schema for backward compatibility
  - Returns `STATUS_ACCESS_DENIED` if service config cannot be queried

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
