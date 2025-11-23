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

Once configured, Cursor will automatically use the MCP server when you ask questions about system processes. The server provides two main tools:

1. **`list_processes`** - Lists all running processes (with optional filtering)
2. **`get_process_details`** - Gets detailed information about a specific process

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

Lists all memory regions for a specific process.

**Parameters:**
- `processId` (required, integer): Process ID (PID)

**Response:** Array of memory region information objects (see `schemas/memory_region_info.json`)

**Example Request:**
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

## JSON Schemas

Schemas are located in the `schemas/` directory:
- `process_info.json` - Schema for individual process information
- `process_list.json` - Schema for process list responses
- `thread_info.json` - Schema for thread information
- `module_info.json` - Schema for module/DLL information
- `memory_region_info.json` - Schema for memory region information
- `handle_info.json` - Schema for handle information

Schemas are automatically copied to the output directory alongside the executable during build.

## Architecture

The server is organized into three layers:

1. **SDK Wrapper Layer** (`mcp_process_api.c/h`): Wraps System Informer SDK calls and converts PH structures to neutral C structs
2. **Serialization Layer** (`json_serializer.c/h`): Converts neutral structs to JSON using phlib's JSON helpers
3. **Tool Handlers** (`tool_handlers.c`): Parses MCP requests, invokes wrappers, and packages responses

The main server loop (`mcp_server.c`) handles JSON-RPC protocol, reads from stdin, and writes to stdout.

### Shared Parameter Parsing

Tool handlers use shared helper functions (`McpParseProcessIdParam`, `McpParseBooleanParam`) to ensure consistent parameter parsing and validation across all tools. This ensures uniform behavior and makes testing easier.

## Limitations (MVP)

- Read-only operations only (no process termination, suspension, etc.)
- Process information only (no threads, modules, memory regions, handles yet)
- No authentication
- Single transport (stdio only)

## Future Enhancements

- Additional tools: `list_threads`, `list_modules`, `list_memory_regions`, `list_handles`
- Filtering and pagination for large result sets
- Authentication and authorization
- Additional transports (HTTP, WebSocket)

