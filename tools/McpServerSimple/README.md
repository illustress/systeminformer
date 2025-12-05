# Simple MCP Server

This is a simplified MCP (Model Context Protocol) server with a single `get_time` tool for testing MCP functionality in Cursor.

## Building

The MCP server is built as part of the System Informer project using CMake:

```bash
cd bin-cmake
cmake --build . --config Debug --target McpServerSimple
```

The executable will be in `bin-cmake/Debug64/McpServerSimple.exe` (or `bin-cmake/Release64/McpServerSimple.exe` for Release builds).

## Running

The server communicates via stdin/stdout using JSON-RPC 2.0 with MCP stdio framing (Content-Length headers):

```bash
McpServerSimple.exe
```

## Setting up in Cursor

1. **Build the Server** - Ensure the MCP server is built (see [Building](#building) section above).

2. **Configure Cursor** - Edit the MCP settings file:

   ```
   %APPDATA%\Cursor\User\globalStorage\saoudrizwan.claude-dev\settings\cline_mcp_settings.json
   ```

   **Configuration File Content**:

   ```json
   {
     "mcpServers": {
       "simple-mcp": {
         "command": "D:\\Projects\\systeminformer\\bin-cmake\\Debug64\\McpServerSimple.exe",
         "args": [],
         "env": {}
       }
     }
   }
   ```

   **Important Notes**:
   - Replace the path with the **absolute path** to your `McpServerSimple.exe`
   - Use double backslashes (`\\`) or forward slashes (`/`) in Windows paths
   - If using Release build, change `Debug64` to `Release64` in the path

3. **Restart Cursor** - Close and reopen Cursor for the changes to take effect.

## Available Tools

### `get_time`

Returns the current system time in multiple formats.

**Parameters**: None

**Returns**:

```json
{
  "utc": "2024-11-24T23:30:45Z",
  "local": "2024-11-24T18:30:45-05:00",
  "unixTimestamp": 1732414245,
  "year": 2024,
  "month": 11,
  "day": 24,
  "hour": 23,
  "minute": 30,
  "second": 45,
  "millisecond": 123
}
```

## Debug Logging

Debug logging is **enabled by default**. You can explicitly control it with the `MCP_SERVER_LOG` environment variable:

```bash
REM Enable logging (default)
set MCP_SERVER_LOG=1

REM Disable logging
set MCP_SERVER_LOG=0

McpServerSimple.exe
```

Logs will be written to `mcp_server.log` in the current directory, or to the path specified by `MCP_SERVER_LOG_PATH`. If `MCP_SERVER_LOG` is not set or set to an unrecognized value, logging remains enabled by default.
