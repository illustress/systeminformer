# MCP Server Implementation - Lessons Learned

This document captures the key lessons from debugging and fixing `McpServerSimple` to work with Cursor IDE. Use this to fix `tools/McpServer/mcp_server.c`.

## Problem Summary

The original `McpServerSimple` (1720+ lines) failed to communicate with Cursor despite appearing to process requests correctly. The stripped-down version (360 lines) now works.

---

## Critical Issue #1: JSON Serialization

### Problem
Used `PhGetJsonObjectString()` to serialize a JSON object to a string for output.

### Why It Failed
`PhGetJsonObjectString()` is for **reading the string value from a JSON string object**, not for serializing an entire JSON object to a string representation.

```c
// WRONG - returns empty string for non-string JSON objects
jsonString = PhGetJsonObjectString(JsonObject);

// CORRECT - serializes any JSON object to string
jsonString = json_object_to_json_string_length(JsonObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
```

### Fix for McpServer
In `McpJsonObjectToString()` (line ~261-280), the code correctly uses `json_object_to_json_string_length()`. This is fine.

**However**, check all places where JSON is being converted to string output.

---

## Critical Issue #2: Cursor Uses Raw JSON, Not MCP Stdio Framing

### Problem
The MCP specification defines stdio framing with `Content-Length` headers:
```
Content-Length: 123\r\n
\r\n
{"jsonrpc":"2.0",...}
```

But **Cursor sends raw newline-delimited JSON** (NDJSON):
```
{"jsonrpc":"2.0","method":"initialize","params":{},"id":1}
{"jsonrpc":"2.0","method":"tools/list","params":{},"id":2}
```

### Why Original Code Failed
`McpReadRequest()` waited indefinitely for `Content-Length` headers that never came. The server blocked on reading headers while Cursor waited for a response.

### Solution Options

**Option A: Support both formats (detect on first byte)**
```c
// Peek first byte to detect format
if (PeekNamedPipe(stdinHandle, peekBuffer, 1, &bytesRead, NULL, NULL))
{
    if (peekBuffer[0] == '{' || peekBuffer[0] == '[')
    {
        // Raw JSON mode - read line by line
        useRawJsonMode = TRUE;
    }
    else if (peekBuffer[0] == 'C')
    {
        // MCP stdio framing - read headers
        useRawJsonMode = FALSE;
    }
}
```

**Option B: Support raw JSON only (simpler)**
```c
// Read until newline, parse as JSON
static NTSTATUS McpReadLine(_Out_ PPH_STRING* Line)
{
    // Buffer data until we find \n
    // Return the line (excluding newline)
}
```

### Fix for McpServer
The current `McpReadRequest()` only supports MCP stdio framing. Either:
1. Add raw JSON detection (like the original McpServerSimple attempted)
2. Or simplify to raw JSON only (recommended for Cursor compatibility)

---

## Critical Issue #3: Response Format Must Match Request Format

### Problem
If client sends raw JSON, server must respond with raw JSON (no headers).

### Why It Failed
Server was sending:
```
Content-Length: 172\r\n
\r\n
{"jsonrpc":"2.0","result":...}
```

But Cursor expected:
```
{"jsonrpc":"2.0","result":...}\n
```

Cursor error: `Unexpected token 'C', "Content-Length: 172" is not valid JSON`

### Solution
```c
static NTSTATUS McpWriteResponse(_In_ PVOID JsonObject)
{
    // Serialize to UTF-8
    jsonString = json_object_to_json_string_length(JsonObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
    
    // Write JSON directly (no headers) followed by newline
    WriteFile(stdoutHandle, jsonString, jsonLength, &bytesWritten, NULL);
    WriteFile(stdoutHandle, "\n", 1, &bytesWritten, NULL);
    FlushFileBuffers(stdoutHandle);
}
```

### Fix for McpServer
`McpWriteResponse()` (line ~894-945) uses MCP stdio framing. Modify to:
1. Track whether client is using raw JSON mode
2. If raw JSON mode, skip the `Content-Length` header and just write JSON + newline

---

## Critical Issue #4: Line-Based Reading for Raw JSON

### Problem
`ReadFile()` on a pipe reads whatever bytes are available, not line-by-line.

### Why It Failed
If Cursor sends two requests quickly:
```
{"jsonrpc":"2.0","method":"initialize"...}\n{"jsonrpc":"2.0","method":"tools/list"...}\n
```

A single `ReadFile()` might return both. Without proper line parsing, the second request gets lost or corrupted.

### Solution
Implement buffered line reading:
```c
static CHAR McpInputBuffer[65536];
static ULONG McpInputBufferPos = 0;

static NTSTATUS McpReadLine(_Out_ PPH_STRING* Line)
{
    while (TRUE)
    {
        // Check for complete line in buffer
        PCHAR newlinePos = memchr(McpInputBuffer, '\n', McpInputBufferPos);
        if (newlinePos)
        {
            ULONG lineLength = (ULONG)(newlinePos - McpInputBuffer);
            *Line = PhConvertUtf8ToUtf16Ex(McpInputBuffer, lineLength);
            
            // Remove line from buffer
            ULONG remaining = McpInputBufferPos - lineLength - 1;
            if (remaining > 0)
                memmove(McpInputBuffer, newlinePos + 1, remaining);
            McpInputBufferPos = remaining;
            
            return STATUS_SUCCESS;
        }
        
        // Read more data
        ReadFile(stdinHandle, tempBuffer, sizeof(tempBuffer), &bytesRead, NULL);
        memcpy(McpInputBuffer + McpInputBufferPos, tempBuffer, bytesRead);
        McpInputBufferPos += bytesRead;
    }
}
```

### Fix for McpServer
The current `McpReadRequest()` handles this for MCP framing but not for raw JSON. Need to add line-based reading mode.

---

## Critical Issue #5: Include thirdparty.h for JSON Constants

### Problem
`JSON_C_TO_STRING_PLAIN` was undefined.

### Solution
```c
#include <thirdparty.h>  // Provides json-c constants
```

### Fix for McpServer
Already includes `<thirdparty.h>` - no change needed.

---

## Critical Issue #6: tools/list Must Include inputSchema

### Problem
Cursor requires `inputSchema` field for each tool.

### Original (wrong)
```json
{"name": "get_time", "description": "..."}
```

### Fixed
```json
{
  "name": "get_time",
  "description": "...",
  "inputSchema": {"type": "object", "properties": {}}
}
```

### Fix for McpServer
In `tools/list` handler (line ~1061-1086), add `inputSchema` to each tool:
```c
PVOID inputSchema = PhCreateJsonObject();
PhAddJsonObject(inputSchema, "type", "object");
PVOID properties = PhCreateJsonObject();
PhAddJsonObjectValue(inputSchema, "properties", properties);
PhAddJsonObjectValue(toolObject, "inputSchema", inputSchema);
```

---

## Critical Issue #7: Use PhAddJsonArrayObject for Arrays

### Problem
Used `PhAddJsonObjectValue(toolsArray, NULL, toolObject)` to add to array.

### Solution
```c
// WRONG
PhAddJsonObjectValue(toolsArray, NULL, toolObject);

// CORRECT
PhAddJsonArrayObject(toolsArray, toolObject);
```

### Fix for McpServer
Line 1079: `PhAddJsonObjectValue(toolsArray, NULL, toolObject);` should be `PhAddJsonArrayObject(toolsArray, toolObject);`

---

## Summary: Minimal Changes for McpServer

1. **Add raw JSON mode detection** in `McpReadRequest()` or create new `McpReadLine()` function
2. **Modify `McpWriteResponse()`** to skip Content-Length header when in raw JSON mode
3. **Add `inputSchema`** to tools/list response (line ~1074-1080)
4. **Fix array append** on line 1079: use `PhAddJsonArrayObject()`

---

## Minimal Working MCP Server Pattern

```c
// Read: Buffer until newline, parse as JSON
// Process: Route to handler, build result
// Write: Serialize JSON + newline, flush

while (TRUE)
{
    status = McpReadLine(&requestLine);  // Buffered line reading
    if (!NT_SUCCESS(status)) break;
    
    PhCreateJsonParserEx(&requestObject, requestLine, TRUE);
    McpProcessRequest(requestObject);  // Handles routing + response
    PhFreeJsonObject(requestObject);
}
```

The key insight: **Cursor expects simple newline-delimited JSON, not the full MCP stdio framing protocol.**

