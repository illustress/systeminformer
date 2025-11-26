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

---

## Critical Issue #8: PhEnumProcessItems Requires Process Provider Initialization

### Problem
Attempted to use `PhEnumProcessItems()` from System Informer SDK to enumerate processes, but it crashed with access violation (0xC0000005).

### Why It Failed
`PhEnumProcessItems()` reads from a global hash set (`PhProcessHashSet`) that is populated by System Informer's process provider update thread. This hash set is only initialized and populated when:
1. `PhProcessProviderInitialization()` is called (internal function, not exported)
2. Process provider update thread is started via `PhRegisterProvider()` and `PhStartProviderThread()`
3. Full System Informer initialization sequence is completed (policies, settings, etc.)

In a minimal standalone server, we don't have the full initialization infrastructure.

### Solution: Use Windows APIs Directly
Instead of relying on System Informer's provider infrastructure, use Windows APIs directly:

```c
// Step 1: Create process snapshot
HANDLE snapshotHandle = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

// Step 2: Initialize and get first process
PROCESSENTRY32W processEntry;
processEntry.dwSize = sizeof(PROCESSENTRY32W);
Process32FirstW(snapshotHandle, &processEntry);

// Step 3: Enumerate all processes
do {
    // Build JSON object for each process
    // ...
} while (Process32NextW(snapshotHandle, &processEntry));

// Step 4: Clean up
CloseHandle(snapshotHandle);
```

### Advantages
- **No provider initialization needed** - Works in minimal standalone applications
- **Standard Windows API** - Well-documented and reliable
- **Immediate results** - No need to wait for provider thread to populate data
- **Simpler code** - Fewer dependencies on System Informer internals

### Limitations
- **Less detailed information** - `PROCESSENTRY32W` provides basic info (PID, parent PID, name)
- **File paths require separate call** - Need `QueryFullProcessImageName()` for full paths (may fail due to permissions)
- **No System Informer enhancements** - Missing features like CPU usage, memory stats, etc. that System Informer provides

### When to Use Each Approach

**Use Windows APIs (`CreateToolhelp32Snapshot`) when:**
- Building a minimal/standalone server
- Don't need System Informer's enhanced process information
- Want to avoid complex initialization sequences
- Need immediate process enumeration

**Use `PhEnumProcessItems()` when:**
- Running within full System Informer application context
- Need enhanced process information (CPU, memory, handles, etc.)
- Provider infrastructure is already initialized
- Using the full `McpServer` implementation

### Fix for McpServer
The full `McpServer` implementation should continue using `PhEnumProcessItems()` since it has proper provider initialization. The `McpServerSimple` version uses Windows APIs for simplicity.

---

## Critical Issue #9: Comprehensive Debug Logging Strategy

### Problem
When debugging crashes or unexpected behavior, it's difficult to identify exactly where the failure occurs without detailed logging.

### Solution: File-Based Debug Logging
Implement comprehensive debug logging that writes to a file with timestamps:

```c
// Debug log file handle (static, opened on first use)
static HANDLE McpDebugLogFile = INVALID_HANDLE_VALUE;
static BOOLEAN McpDebugLogInitialized = FALSE;

#define MCP_DEBUG_LOG(fmt, ...) \
    do { \
        CHAR debugMsg[512]; \
        DWORD bytesWritten; \
        SYSTEMTIME st; \
        \
        if (McpDebugLogFile == INVALID_HANDLE_VALUE) { \
            McpDebugLogFile = CreateFileW( \
                L"debug.log", \
                FILE_APPEND_DATA, \
                FILE_SHARE_READ | FILE_SHARE_WRITE, \
                NULL, \
                CREATE_ALWAYS, \
                FILE_ATTRIBUTE_NORMAL, \
                NULL); \
        } \
        \
        GetLocalTime(&st); \
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, \
            "[%04u-%02u-%02u %02u:%02u:%02u.%03u] " fmt "\r\n", \
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, \
            __VA_ARGS__); \
        \
        if (McpDebugLogFile != INVALID_HANDLE_VALUE) { \
            WriteFile(McpDebugLogFile, debugMsg, (DWORD)strlen(debugMsg), &bytesWritten, NULL); \
            FlushFileBuffers(McpDebugLogFile); \
        } \
        \
        OutputDebugStringA(debugMsg); \
    } while(0)
```

### Best Practices
1. **Log entry/exit points** - Always log function entry and exit
2. **Log before risky operations** - Log before API calls that might fail
3. **Log exception details** - Include exception codes and context in exception handlers
4. **Log per-item progress** - For loops, log each iteration with identifying information
5. **Use step numbers** - Number major steps (Step 1, Step 2, etc.) for easy navigation
6. **Include timestamps** - Millisecond precision helps identify timing issues
7. **Flush after each write** - Ensures logs are written even if process crashes

### Example Logging Pattern
```c
MCP_DEBUG_LOG("ENTER: FunctionName");
MCP_DEBUG_LOG("Step 1: Description of operation");
__try {
    // Operation
    MCP_DEBUG_LOG("Step 1: Operation completed successfully");
} __except(EXCEPTION_EXECUTE_HANDLER) {
    MCP_DEBUG_LOG("Step 1: EXCEPTION 0x%08X", GetExceptionCode());
}
MCP_DEBUG_LOG("EXIT: FunctionName");
```

### Benefits
- **Easy crash diagnosis** - Last log entry shows where crash occurred
- **Performance analysis** - Timestamps show which operations are slow
- **Reproduction** - Logs help reproduce issues in different environments
- **No external tools needed** - Logs are in plain text files, easy to read

---

## Critical Issue #10: Tool Response Format Must Use MCP Content Structure

### Problem

Tool responses were being returned directly as JSON objects/arrays, causing validation errors in Cursor. The error log showed:

```
"code": "invalid_union",
"unionErrors": [
  {
    "issues": [
      {
        "code": "invalid_type",
        "expected": "object",
        "received": "array",
        "path": ["result"]
      }
    ]
  }
]
```

### Why It Failed

The MCP protocol requires tool call responses to be wrapped in a specific `content` structure. The server was returning:

```json
{
  "jsonrpc": "2.0",
  "id": 2,
  "result": [{"processId": 1234, ...}]  // ❌ Wrong: array directly in result
}
```

But Cursor expects:

```json
{
  "jsonrpc": "2.0",
  "id": 2,
  "result": {
    "content": [
      {
        "type": "text",
        "text": "[{\"processId\":1234,...}]"  // ✅ Correct: wrapped in content array
      }
    ]
  }
}
```

### Solution

Wrap all tool results in the MCP content format:

```c
// Step 1: Convert tool result (JSON string) to UTF-8
PPH_BYTES utf8Result = PhConvertUtf16ToUtf8Ex(toolResult->Buffer, toolResult->Length);
PhDereferenceObject(toolResult);

// Step 2: Create MCP content structure
PVOID contentItem = PhCreateJsonObject();
PVOID contentArray = PhCreateJsonArray();
PVOID result = PhCreateJsonObject();

// Step 3: Build content item with type="text" and text=<tool result>
PhAddJsonObject(contentItem, "type", "text");
PhAddJsonObject2(contentItem, "text", utf8Result->Buffer, utf8Result->Length);

// Step 4: Add content item to array
PhAddJsonArrayObject(contentArray, contentItem);

// Step 5: Add content array to result
PhAddJsonObjectValue(result, "content", contentArray);
```

### Key Points

1. **All tool results must be wrapped** - Even if the tool returns a JSON array or object, it must be serialized to a string and wrapped in `content[0].text`
2. **Content type is always "text"** - For tool responses, the content type is `"text"` containing the serialized result
3. **Works for all tools** - This applies to both simple text responses (`get_time`) and complex JSON responses (`list_processes`)
4. **Client parses the text** - The client will parse `result.content[0].text` as JSON to extract the actual data

### Fix for McpServer

In `McpHandleToolsCall()` or equivalent function, ensure tool results are wrapped in the content structure before being returned. The tool handler can return a JSON string (for arrays/objects) or plain text, but the response wrapper must format it as:

```json
{
  "content": [
    {
      "type": "text",
      "text": "<serialized tool result>"
    }
  ]
}
```

### Testing

After this fix, the test script should successfully parse:
```powershell
$contentText = $jsonResponse.result.content[0].text
$contentJson = $contentText | ConvertFrom-Json
```

---

## Critical Issue #12: Protected Process Light (PPL) Limitations - Why System Informer Can Access Protected Processes But We Cannot

### Problem

Even with `SeDebugPrivilege` enabled and running as administrator, `list_memory_regions` (and other tools) still return empty results for protected processes like PID 4 (System) or Protected Process Light (PPL) processes. However, System Informer itself can access these processes.

### Why System Informer Can Access Protected Processes

System Informer uses the **KSystemInformer (KPH - Kernel Process Hacker) driver** to bypass PPL restrictions:

1. **Kernel-Mode Access**: The KPH driver runs in kernel mode, which can access protected processes that user-mode code cannot, even with `SeDebugPrivilege`.

2. **Driver Functions**: System Informer checks if the driver is loaded using `KsiLevel()`, and if available (typically `KsiLevel() >= KphLevelMed`), it uses kernel-mode functions:
   - `KphOpenProcess()` instead of `PhOpenProcess()`
   - `KphQueryVirtualMemory()` instead of `NtQueryVirtualMemory()`
   - `KphReadVirtualMemory()` for reading protected memory

3. **Bypass PPL**: The driver bypasses Protected Process Light (PPL) protections because kernel-mode code is not subject to the same access restrictions as user-mode code.

### Why McpServerSimple Cannot Access Protected Processes

`McpServerSimple` only uses **user-mode APIs**:
- `PhOpenProcess()` - user-mode API
- `PhQueryMemoryItemList()` - internally uses `NtQueryVirtualMemory()` (user-mode)
- `PhEnumProcessModulesEx()` - user-mode API
- `PhEnumNextThread()` - user-mode API

Even with `SeDebugPrivilege`, user-mode APIs cannot bypass PPL protections. This is by design in Windows - PPL is specifically designed to prevent user-mode access, even with elevated privileges.

### Solution Options

1. **Accept Limitations** (Current Approach):
   - Return empty arrays for protected processes
   - Document that protected processes require the KPH driver
   - This is the safest and most compatible approach

2. **Integrate KPH Driver Support** (Advanced):
   - Check if KPH driver is loaded using `KsiLevel()`
   - Use `KphOpenProcess()` and `KphQueryVirtualMemory()` when driver is available
   - Fall back to user-mode APIs when driver is not available
   - **Note**: This requires the KPH driver to be loaded, which requires:
     - Driver to be signed (or test signing enabled)
     - Appropriate privileges to load the driver
     - Driver installation and service setup

3. **Document the Limitation**:
   - Clearly document that protected processes cannot be queried without the KPH driver
   - Explain that this is expected Windows security behavior
   - Provide guidance on when KPH driver is needed

### Code Pattern (If Implementing KPH Support)

```c
// Check if KPH driver is available
if (KsiLevel() >= KphLevelMed)
{
    // Use kernel-mode APIs
    status = KphOpenProcess(&processHandle, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, ProcessId);
    if (NT_SUCCESS(status))
    {
        status = KphQueryVirtualMemory(processHandle, ...);
    }
}
else
{
    // Fall back to user-mode APIs
    status = PhOpenProcess(&processHandle, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, ProcessId);
    if (NT_SUCCESS(status))
    {
        status = NtQueryVirtualMemory(processHandle, ...);
    }
}
```

### Key Points

1. **PPL is by design**: Protected Process Light is specifically designed to prevent user-mode access, even with `SeDebugPrivilege`
2. **Kernel-mode bypass**: Only kernel-mode code (like the KPH driver) can bypass PPL restrictions
3. **Driver requirement**: Accessing protected processes requires the KPH driver to be loaded
4. **Security trade-off**: Loading a kernel driver is a significant security operation and may not be appropriate for all use cases
5. **Current behavior is correct**: Returning empty arrays for protected processes is the correct behavior when using only user-mode APIs

### References

- `KSystemInformer/README.md` - Driver documentation
- `SystemInformer/ksisup.c` - KPH driver support code
- `KSystemInformer/comms_handlers.c` - Driver communication handlers
- `kphlib/include/kphmsg.h` - KPH message definitions

---

## Summary: Process Enumeration Implementation

**For McpServerSimple:**
- ✅ Use `CreateToolhelp32Snapshot` + `Process32FirstW`/`Process32NextW`
- ✅ Add comprehensive debug logging to file
- ✅ Handle exceptions gracefully
- ✅ Return basic process information (PID, parent PID, name, file path when available)

**For full McpServer:**
- ✅ Continue using `PhEnumProcessItems()` after proper provider initialization
- ✅ Provides enhanced information (CPU, memory, handles, etc.)
- ✅ Requires full System Informer initialization sequence

---

## Critical Issue #11: Exception Handling for All SDK Calls

### Problem

System Informer SDK functions (e.g., `PhOpenProcess`, `PhEnumNextThread`, `PhEnumProcessModulesEx`, `PhQueryMemoryItemList`, `PhEnumHandlesGeneric`) can throw access violations (`STATUS_ACCESS_VIOLATION`, exception code `0xC0000005`) when:

1. **Insufficient privileges** - Process requires `SeDebugPrivilege` but it's not enabled
2. **Protected processes** - System processes (PID 4) or protected processes cannot be accessed
3. **Process exited** - Target process terminated during enumeration
4. **Invalid memory access** - SDK attempts to read memory that's no longer valid
5. **Corrupted data structures** - Process state changed during enumeration

### Why It Failed

Without exception handling, these access violations cause the entire server process to crash, closing the connection and losing all state.

### Solution: Wrap All SDK Calls in Exception Handlers

**Rule: ALL System Informer SDK calls must be wrapped in `__try/__except` blocks.**

```c
// CORRECT: SDK call with exception handling
__try
{
    status = PhOpenProcess(&processHandle, PROCESS_QUERY_INFORMATION, targetProcessId);
    if (!NT_SUCCESS(status))
    {
        status = PhOpenProcess(&processHandle, PROCESS_QUERY_LIMITED_INFORMATION, targetProcessId);
    }
}
__except(EXCEPTION_EXECUTE_HANDLER)
{
    ULONG exceptionCode = GetExceptionCode();
    MCP_DEBUG_PRINTF("ToolName: EXCEPTION 0x%08X in PhOpenProcess()", exceptionCode);
    
    // Return valid empty JSON array on exception (not empty string)
    jsonArray = PhCreateJsonArray();
    if (jsonArray)
    {
        SIZE_T jsonLength;
        PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
        if (jsonString && jsonLength > 0)
        {
            result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
        }
        PhFreeJsonObject(jsonArray);
    }
    return result ? result : PhReferenceEmptyString();
}
```

### Key Points

1. **Always return valid JSON** - Return `[]` (empty array) not empty string on exceptions
2. **Log the exception code** - Use `GetExceptionCode()` to log `0xC0000005` (access violation) or other codes
3. **Clean up resources** - Close handles, free memory before returning
4. **Don't crash the server** - Exception handling prevents server crash and connection loss
5. **Apply to all SDK functions**:
   - `PhOpenProcess()` - Can fail on protected processes
   - `PhEnumNextThread()` - Can fail if process state changes
   - `PhEnumProcessModulesEx()` - Can fail on protected processes
   - `PhQueryMemoryItemList()` - Can fail on protected processes or if memory is inaccessible
   - `PhEnumHandlesGeneric()` - Can fail without SeDebugPrivilege
   - `PhEnumProcesses()` - Can fail if system state changes

### Example Pattern

```c
// Step 1: SDK call with exception handling
__try
{
    status = PhSdkFunction(...);
}
__except(EXCEPTION_EXECUTE_HANDLER)
{
    ULONG exceptionCode = GetExceptionCode();
    MCP_DEBUG_PRINTF("ToolName: EXCEPTION 0x%08X in PhSdkFunction()", exceptionCode);
    
    // Cleanup
    if (resource)
        CleanupResource(resource);
    
    // Return valid empty JSON array
    jsonArray = PhCreateJsonArray();
    if (jsonArray)
    {
        SIZE_T jsonLength;
        PCSTR jsonString = json_object_to_json_string_length(jsonArray, JSON_C_TO_STRING_PLAIN, &jsonLength);
        if (jsonString && jsonLength > 0)
        {
            result = PhConvertUtf8ToUtf16Ex(jsonString, jsonLength);
        }
        PhFreeJsonObject(jsonArray);
    }
    return result ? result : PhReferenceEmptyString();
}

// Step 2: Check status
if (!NT_SUCCESS(status))
{
    // Handle normal error (not exception)
    // Also return valid JSON array
}
```

### Benefits

- **Server stability** - No crashes from access violations
- **Connection preservation** - Client connection stays open
- **Better error reporting** - Exceptions logged with codes
- **Graceful degradation** - Returns empty results instead of crashing
- **User experience** - Client receives valid JSON response (empty array) instead of connection error

### Testing

Test with protected processes to verify exception handling:
- Process ID 4 (System) - Requires SeDebugPrivilege
- Protected processes - May require elevated privileges
- Terminated processes - Process exits during enumeration

### Fix for McpServer

Apply the same exception handling pattern to all SDK calls in the full `McpServer` implementation.
