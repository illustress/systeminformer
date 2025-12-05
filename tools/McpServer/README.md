# System Informer MCP Server

This is an MCP (Model Context Protocol) server that exposes System Informer's process inspection capabilities to AI agents via JSON-RPC over stdio.

## Building

The MCP server is built as part of the System Informer project using CMake:

```bash
cd bin-cmake
cmake --build . --config Debug --target McpServer
```

The executable will be in `bin-cmake/Debug/McpServer.exe` (or `bin-cmake/Release/McpServer.exe` for Release builds).

## Running

The server communicates via stdin/stdout using JSON-RPC 2.0 with MCP stdio framing (Content-Length headers):

```bash
McpServer.exe
```

### Transport Protocol

The server uses MCP stdio framing, which requires Content-Length headers:

**Request Format:**
```
Content-Length: <number>\r\n\r\n<json-body>
```

**Response Format:**
```
Content-Length: <number>\r\n\r\n<json-body>
```

The Content-Length header specifies the exact number of bytes in the JSON body that follows. Headers are case-insensitive per MCP/LSP specification.

## Setting up in Cursor

Cursor IDE can use this MCP server to automatically query system process information. Once configured, you can ask Cursor questions about running processes and it will use the MCP server to retrieve the data.

### Step 1: Build the Server

Ensure the MCP server is built (see [Building](#building) section above). The executable should be at:
- **Debug**: `bin-cmake/Debug/McpServer.exe`
- **Release**: `bin-cmake/Release/McpServer.exe`

### Step 2: Configure Cursor

Cursor uses MCP servers via a configuration file. Create or edit the MCP settings file:

**Location**: 
```
%APPDATA%\Cursor\User\globalStorage\saoudrizwan.claude-dev\settings\cline_mcp_settings.json
```

Or on Windows, typically:
```
C:\Users\<YourUsername>\AppData\Roaming\Cursor\User\globalStorage\saoudrizwan.claude-dev\settings\cline_mcp_settings.json
```

**Configuration File Content**:

```json
{
  "mcpServers": {
    "systeminformer": {
      "command": "D:\\Projects\\systeminformer\\bin-cmake\\Release\\McpServer.exe",
      "args": [],
      "env": {}
    }
  }
}
```

**Important Notes**:
- Replace the path with the **absolute path** to your `McpServer.exe`
- Use double backslashes (`\\`) or forward slashes (`/`) in Windows paths
- If using Debug build, change `Release` to `Debug` in the path
- The server name (`systeminformer`) can be any identifier you prefer

### Step 3: Restart Cursor

After saving the configuration file:
1. Close Cursor completely
2. Reopen Cursor
3. The MCP server should automatically start when Cursor initializes

### Step 4: Verify Setup

You can verify the server is working by asking Cursor questions like:
- "List all running processes using the MCP server"
- "Get details about process ID 1234"
- "Show me processes with 'chrome' in the name"

### Step 5: Using the MCP Tools

Once configured, Cursor will automatically use the MCP server when you ask questions about system processes. The server provides 17 tools for comprehensive system inspection:

**Core Process Tools:**
1. **`list_processes`** - Lists all running processes (with optional filtering)
2. **`get_process_details`** - Gets detailed information about a specific process
3. **`list_threads`** - Lists all threads for a process
4. **`list_modules`** - Lists all loaded modules/DLLs for a process
5. **`list_memory_regions`** - Lists all memory regions for a process
6. **`list_handles`** - Lists all open handles for a process

**Advanced Tools:**
7. **`list_open_files`** - Enumerates file handles with paths and access information
8. **`list_network_connections`** - Lists active TCP/UDP network connections
9. **`get_job_details`** - Gets job object information for a process
10. **`list_job_members`** - Lists all processes in the same job object
11. **`capture_minidump`** - Generates process memory dumps
12. **`query_process_memory`** - Reads process memory with hex/ASCII dumps
13. **`suspend_process`** - Suspends all threads of a process (admin required)
14. **`resume_process`** - Resumes all threads of a process (admin required)
15. **`list_services_by_process`** - Maps services to their hosting processes
16. **`search_modules`** - Finds processes with specific loaded modules
17. **`get_window_tree`** - Gets window information for GUI processes

See the [Available Tools](#available-tools) section below for detailed information about each tool.

### Troubleshooting

**Server Not Starting**:
- Verify the path to `McpServer.exe` is correct and absolute
- Check that the executable exists at that location
- Ensure you have proper permissions to run the executable

**Permission Issues**:
- The MCP server needs appropriate permissions to query process information
- On Windows, it may need to run with elevated privileges for some process details

**Check Logs**:
- Cursor may log MCP server errors in its developer console
- Open Cursor's developer tools (Help → Toggle Developer Tools) to see any errors

**Test the Server Manually**:
You can test the server manually using PowerShell (see the [Testing](#testing) section in `docs/mcp-process.md` for examples).

### Verbose Logging

The server now records structured traces (timestamp, process ID, thread ID, and message) to `mcp_server.log` next to the executable by default. These logs make it easier to diagnose handshake issues (for example, stalled `ListOfferings` requests).

- Set `MCP_SERVER_LOG=0` (or `false`, `off`, `no`) to disable logging entirely.
- Set `MCP_SERVER_LOG=1` (or `true`, `on`) to explicitly enable logging when the default was overridden elsewhere.
- Set `MCP_SERVER_LOG_PATH=C:\temp\si-mcp.log` (or any absolute path) to redirect the trace file.

Changes take effect the next time `McpServer.exe` starts. The server also mirrors each entry to the Windows debugger output stream for live monitoring.

### Alternative: Using Cursor's Settings UI

Some versions of Cursor may have a UI for MCP configuration:
1. Open Cursor Settings (Ctrl+,)
2. Search for "MCP" or "Model Context Protocol"
3. Add a new MCP server with:
   - **Name**: `systeminformer`
   - **Command**: Full path to `McpServer.exe`
   - **Args**: (leave empty)

## Available Tools

### `list_processes`

Lists all running processes with basic information.

**Parameters:**
- `nameFilter` (optional, string): Filter processes by name substring
- `includeStats` (optional, boolean): Include CPU/memory statistics

**Response:** Array of process information objects (see `schemas/process_list.json`)

**Example Request:**
```json
{
  "jsonrpc": "2.0",
  "method": "list_processes",
  "params": {
    "includeStats": true
  },
  "id": 1
}
```

### `get_process_details`

Gets detailed information about a specific process.

**Parameters:**
- `processId` (required, integer): Process ID (PID)
- `includeEnvironment` (optional, boolean): Include environment variables (requires PROCESS_VM_READ access, default: false)

**Response:** Process information object (see `schemas/process_info.json`)

**Example Request:**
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

### `list_threads`

Lists all threads for a specific process.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Array of thread information objects (see `schemas/thread_info.json`)

**Example Request:**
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

**Access Rights:** Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ` (falls back to `PROCESS_QUERY_LIMITED_INFORMATION` if unavailable)

### `list_modules`

Lists all loaded modules/DLLs for a specific process.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Array of module information objects (see `schemas/module_info.json`)

**Example Request:**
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

**Access Rights:** Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ` (falls back to `PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ` if unavailable)

### `list_memory_regions`

Lists all memory regions for a specific process with optional pagination, filtering, and condensed output.

**Parameters:**
- `processId` (required, integer): Process ID (PID)
- `page` (optional, integer, default: `1`): 1-based page number
- `pageSize` (optional, integer, default: `100`, max: `1000`): Number of regions per page
- `filters` (optional, object):
  - `protection` (array): Allowed protection flags. Accepts numeric values or symbolic names such as `PAGE_READONLY`, `PAGE_READWRITE`, etc.
  - `state` (array): Allowed state values (numeric or symbolic `MEM_COMMIT`, `MEM_RESERVE`, `MEM_FREE`)
  - `type` (array): Allowed type values (numeric or symbolic `MEM_PRIVATE`, `MEM_MAPPED`, `MEM_IMAGE`)
  - `minSize` / `maxSize` (integer): Minimum/maximum region size in bytes
- `format` (optional, string): `"full"` (default) or `"condensed"` (omits `type` and `workingSetSize`)
- `summary` (optional, boolean, default: `false`): If `true`, returns aggregated statistics instead of the region list

**Response:** Object containing pagination metadata (`page`, `pageSize`, `count`, `totalCount`) plus either:
- `regions`: Array of memory region information objects (see `schemas/memory_region_info.json`) when `summary` is `false`
- Summary fields (`totalRegions`, `sampledRegions`, `totalSize`, `totalWorkingSetSize`, `protectionDistribution`, `stateDistribution`, `typeDistribution`) when `summary` is `true`

**Example Request:**
```json
{
  "jsonrpc": "2.0",
  "method": "list_memory_regions",
  "params": {
    "processId": 1234,
    "page": 2,
    "pageSize": 50,
    "filters": {
      "protection": ["PAGE_EXECUTE_READ"],
      "state": ["MEM_COMMIT"],
      "minSize": 4096
    },
    "format": "condensed"
  },
  "id": 5
}
```

**Access Rights:** Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ` (falls back to `PROCESS_QUERY_LIMITED_INFORMATION` if unavailable)

### `list_handles`

Lists all open handles for a specific process.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Array of handle information objects (see `schemas/handle_info.json`)

**Example Request:**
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

**Access Rights & Privileges:**
- Primary method: `PhEnumHandlesGeneric` with handle snapshot (process-specific, requires `PROCESS_QUERY_INFORMATION`)
- Fallback: `PhEnumProcessHandles` (Windows 8+, requires `PROCESS_QUERY_INFORMATION`)
- May require `SeDebugPrivilege` for cross-process handle enumeration
- Returns `STATUS_PRIVILEGE_NOT_HELD` if access is denied due to insufficient privileges

### `list_open_files`

Enumerates file handles for a process or system-wide, including file paths, access masks, share modes, and lock information.

**Parameters:**
- `processId` (optional, integer): Process ID (PID). If omitted, enumerates system-wide (requires `SeDebugPrivilege`)
- `filePathFilter` (optional, string): Filter file handles by path substring (case-insensitive)

**Response:** Array of file handle information objects (see `schemas/file_handle_info.json`)

**Example Request:**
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

**Access Rights & Privileges:**
- Process-specific enumeration: Requires `PROCESS_QUERY_INFORMATION`
- System-wide enumeration: Requires `SeDebugPrivilege`
- Returns `STATUS_PRIVILEGE_NOT_HELD` if system-wide enumeration is attempted without privileges

### `list_network_connections`

Lists active TCP/UDP network connections owned by a process or all processes.

**Parameters:**
- `processId` (optional, integer): Process ID (PID). If omitted, lists connections for all processes

**Response:** Array of network connection information objects (see `schemas/network_connection_info.json`)

**Example Request:**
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

**Response Fields:**
- `protocol`: Connection protocol (TCP4, TCP6, UDP4, UDP6)
- `localAddress`, `localPort`: Local endpoint
- `remoteAddress`, `remotePort`: Remote endpoint (if connected)
- `state`: Connection state (for TCP: LISTENING, ESTABLISHED, TIME_WAIT, etc.)

### `get_job_details`

Gets job object information for a process, including limits, UI restrictions, and membership.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Job information object (see `schemas/job_info.json`)

**Example Request:**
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

**Response Fields:**
- `jobId`: Job object ID
- `name`: Job object name (if available)
- `limits`: Job limits (CPU, memory, etc.)
- `uiRestrictions`: UI restrictions (desktop access, etc.)
- `memberProcessIds`: Array of process IDs in the job

**Note:** Requires KPH (KSystemInformer) for full functionality. Falls back gracefully if KPH is unavailable.

### `list_job_members`

Lists all processes that belong to the same job object as the specified process.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Array of process IDs in the same job object

**Example Request:**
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

**Note:** Returns empty array if the process is not in a job object.

### `capture_minidump`

Generates a minidump file for a target process. Supports minimal, normal, and full dump types.

**Parameters:**
- `processId` (required, integer): Process ID (PID)
- `dumpType` (optional, integer): Dump type (0=minimal, 1=normal, 2=full). Default: 1 (normal)
- `outputPath` (optional, string): Output file path. If omitted, generates path in temp directory with timestamp

**Response:** Object with `dumpFilePath` field containing the path to the generated dump file

**Example Request:**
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

**Dump Types:**
- **0 (Minimal)**: Basic process information, thread stacks, loaded modules
- **1 (Normal)**: Includes handle data, unloaded modules, memory info, thread info
- **2 (Full)**: Complete memory dump with all process memory

**Access Rights:** Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUMP`

**Note:** Some dump types may require administrator privileges.

### `query_process_memory`

Reads a specified virtual address range from a process and returns both hex dump and ASCII representation.

**Parameters:**
- `processId` (required, integer): Process ID (PID)
- `baseAddress` (required, string): Base address in hex format (e.g., "0x7FF123456789")
- `size` (optional, integer): Number of bytes to read (default: 256, max: 65536)

**Response:** Memory query result object (see `schemas/memory_query_result.json`)

**Example Request:**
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

**Response Fields:**
- `baseAddress`: The base address queried (hex string)
- `size`: Number of bytes read
- `hexDump`: Hex dump formatted as 16 bytes per line
- `asciiDump`: ASCII representation (non-printable characters shown as '.')

**Access Rights:** Requires `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ`
**Size Limit:** Maximum 64KB per query to prevent resource exhaustion

### `suspend_process`

Suspends all threads of a process. This is a write operation that requires administrator privileges.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Object with `success` field set to `true` on success

**Example Request:**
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

**Access Rights & Privileges:**
- Requires `PROCESS_SUSPEND_RESUME` access
- Requires administrator privileges (elevated process)
- Returns `STATUS_PRIVILEGE_NOT_HELD` if not elevated

### `resume_process`

Resumes all threads of a process. This is a write operation that requires administrator privileges.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Object with `success` field set to `true` on success

**Example Request:**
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

**Access Rights & Privileges:**
- Requires `PROCESS_SUSPEND_RESUME` access
- Requires administrator privileges (elevated process)
- Returns `STATUS_PRIVILEGE_NOT_HELD` if not elevated

### `list_services_by_process`

Maps Windows services to their hosting processes. Useful for identifying which services are running in service hosts (svchost.exe, w3wp.exe, etc.).

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Array of service information objects (see `schemas/service_info.json`)

**Example Request:**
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

**Response Fields:**
- `serviceName`: Service internal name
- `displayName`: Service display name
- `processId`: Process ID hosting the service
- `status`: Service status (RUNNING, STOPPED, etc.)
- `serviceType`: Service type (WIN32_SHARE_PROCESS, etc.)

### `search_modules`

Finds all processes that have a specific module loaded. Supports name/prefix matching and optional hash verification.

**Parameters:**
- `moduleName` (required, string): Module name or prefix to search for (case-insensitive)
- `moduleHash` (optional, string): SHA256 hash to verify (if provided, only exact hash matches are returned)
- `processIdFilter` (optional, integer): Limit search to a specific process ID

**Response:** Array of module search result objects (see `schemas/module_search_result.json`)

**Example Request:**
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

**Response Fields:**
- `processId`: Process ID with matching module
- `processName`: Process name
- `fileName`: Full path to module file
- `baseAddress`: Module base address (hex string)
- `size`: Module size in bytes
- `version`: Module version information
- `company`: Module company name

**Note:** Searches both module base name and full file name. If `processIdFilter` is provided, only that process is searched; otherwise, all processes are enumerated.

### `get_window_tree`

Gets window information for GUI processes, including top-level windows, styles, titles, class names, and Z-order.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Array of window information objects (see `schemas/window_info.json`)

**Example Request:**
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

**Response Fields:**
- `windowHandle`: Window handle (hex string)
- `title`: Window title text
- `className`: Window class name
- `style`: Window style flags
- `exStyle`: Extended window style flags
- `processId`: Process ID owning the window
- `threadId`: Thread ID owning the window
- `parentHandle`: Parent window handle (if any)
- `childHandles`: Array of child window handles
- `zOrder`: Approximate Z-order position

## JSON Schemas

Schemas are located in the `schemas/` directory:
- `process_info.json` - Schema for individual process information
- `process_list.json` - Schema for process list responses
- `thread_info.json` - Schema for thread information
- `module_info.json` - Schema for module/DLL information
- `memory_region_info.json` - Schema for memory region information
- `handle_info.json` - Schema for handle information
- `file_handle_info.json` - Schema for file handle information
- `network_connection_info.json` - Schema for network connection information
- `job_info.json` - Schema for job object information
- `memory_query_result.json` - Schema for memory query results
- `service_info.json` - Schema for service information
- `window_info.json` - Schema for window information
- `module_search_result.json` - Schema for module search results

Schemas are automatically copied to the output directory alongside the executable during build.

## Architecture

The server is organized into three layers:

1. **SDK Wrapper Layer** (`mcp_process_api.c/h`): Wraps System Informer SDK calls and converts PH structures to neutral C structs
2. **Serialization Layer** (`json_serializer.c/h`): Converts neutral structs to JSON using phlib's JSON helpers
3. **Tool Handlers** (`tool_handlers.c`): Parses MCP requests, invokes wrappers, and packages responses

The main server loop (`mcp_server.c`) handles JSON-RPC protocol, reads from stdin, and writes to stdout.

### Shared Parameter Parsing

Tool handlers use shared helper functions (`McpParseProcessIdParam`, `McpParseBooleanParam`) to ensure consistent parameter parsing and validation across all tools. This ensures uniform behavior and makes testing easier.

## Limitations

- No authentication
- Single transport (stdio only)
- Memory queries limited to 64KB per request
- Some operations require administrator privileges (clearly documented per tool)

## Future Enhancements

- Filtering and pagination for large result sets
- Authentication and authorization
- Additional transports (HTTP, WebSocket)
- Process termination and other write operations
- Real-time monitoring and event notifications
