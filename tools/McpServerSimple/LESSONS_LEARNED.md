# MCP Server Implementation - Lessons Learned

This document captures the key lessons from debugging and fixing `McpServerSimple` and `SystemInformerMcp` to work with Cursor IDE. Use this to fix `tools/McpServer/mcp_server.c` or build new MCP servers.

## Problem Summary

The original `McpServerSimple` (1720+ lines) failed to communicate with Cursor despite appearing to process requests correctly. The stripped-down version (360 lines) now works. Additionally, `SystemInformerMcp` (the MCP bridge) had initialization and API usage issues.

---

## Critical Issue #0: PhInitializePhLib() MUST Be Called First

### Problem

Any standalone executable using phlib functions crashes immediately when calling functions like `PhConvertUtf8ToUtf16Ex`, `PhCreateJsonParserEx`, `PhCreateStringEx`, etc.

### Why It Failed

phlib maintains internal data structures (heaps, hash tables, string caches) that are initialized by `PhInitializePhLib()`. Without this initialization:

- Memory allocation functions fail
- String conversion functions crash
- JSON parsing functions crash
- Any phlib API call results in access violation

### Symptoms

- Process crashes silently with no error message
- Debug logs stop abruptly after the last successful log before the crash
- Exception code `0xC0000005` (access violation)

### Solution

**ALWAYS call `PhInitializePhLib()` at the start of `main()` before using ANY phlib functions:**

```c
INT main(INT argc, PWSTR* argv)
{
    NTSTATUS status;

    // Step 1: Initialize phlib FIRST (required for ALL phlib functions)
    status = PhInitializePhLib(L"MyApplicationName");
    if (!NT_SUCCESS(status))
    {
        // Cannot use phlib logging here - phlib not initialized!
        return 1;
    }

    // Now safe to use phlib functions
    // ...
}
```

### Key Points

1. **Call before ANY phlib function** - Even logging macros that use phlib internally
2. **Check return status** - Initialization can fail
3. **Application name parameter** - Used for settings, logging paths, etc.
4. **Cannot use phlib for error reporting** - If init fails, use raw Windows APIs

### Fix for New MCP Servers

Add this to the very beginning of `main()`:

```c
status = PhInitializePhLib(L"McpServerName");
if (!NT_SUCCESS(status))
{
    // Use raw Windows API for error since phlib isn't available
    OutputDebugStringW(L"PhInitializePhLib failed\n");
    return 1;
}
```

---

## Critical Issue #1: PhCreateJsonParserEx Returns NTSTATUS, Not BOOLEAN

### Problem

Code incorrectly treats `PhCreateJsonParserEx()` return value as a boolean, causing JSON parsing to appear to fail even when it succeeds.

### Why It Failed

`PhCreateJsonParserEx()` returns `NTSTATUS`, where `STATUS_SUCCESS` = 0. Using it like a boolean:

```c
// WRONG - STATUS_SUCCESS (0) becomes TRUE after negation!
if (!PhCreateJsonParserEx(&requestObject, requestLine, TRUE))
{
    // This branch executes even when parsing SUCCEEDS
    printf("JSON parsing failed");
}
```

When parsing succeeds:

- Function returns `STATUS_SUCCESS` (0)
- `!0` evaluates to `TRUE` (1)
- Error branch executes incorrectly

### Symptoms

- Log shows "failed to parse JSON request" for valid JSON
- Server skips all valid requests
- Server loops waiting for more input without processing anything

### Solution

**Use `NT_SUCCESS()` macro to check NTSTATUS return values:**

```c
// CORRECT - use NT_SUCCESS macro
NTSTATUS status = PhCreateJsonParserEx(&requestObject, requestLine, TRUE);
if (!NT_SUCCESS(status))
{
    printf("JSON parsing failed with status 0x%08X", (ULONG)status);
}
```

### Key Points

1. **All phlib functions returning NTSTATUS** must be checked with `NT_SUCCESS()`
2. **Never treat NTSTATUS as boolean** - 0 means success, not failure
3. **Log the status code** - Helps diagnose actual parsing errors
4. **Common NTSTATUS values:**
   - `STATUS_SUCCESS` (0x00000000) - Success
   - `STATUS_NO_MEMORY` (0xC0000017) - Memory allocation failed
   - `STATUS_INVALID_PARAMETER` (0xC000000D) - Invalid input

### Fix for McpServer

Search for all uses of `PhCreateJsonParserEx` and ensure they use `NT_SUCCESS()`:

```c
// Before (WRONG)
if (!PhCreateJsonParserEx(&obj, str, TRUE)) { /* error */ }

// After (CORRECT)
if (!NT_SUCCESS(PhCreateJsonParserEx(&obj, str, TRUE))) { /* error */ }
```

---

## Critical Issue #2: JSON Serialization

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

## Critical Issue #3: Cursor Uses Raw JSON, Not MCP Stdio Framing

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

## Critical Issue #4: Response Format Must Match Request Format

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

## Critical Issue #5: Line-Based Reading for Raw JSON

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

## Critical Issue #6: Include thirdparty.h for JSON Constants

### Problem

`JSON_C_TO_STRING_PLAIN` was undefined.

### Solution

```c
#include <thirdparty.h>  // Provides json-c constants
```

### Fix for McpServer

Already includes `<thirdparty.h>` - no change needed.

---

## Critical Issue #7: tools/list Must Include inputSchema

### Problem

Cursor requires `inputSchema` field for each tool.

### Original (wrong)

```json
{ "name": "get_time", "description": "..." }
```

### Fixed

```json
{
  "name": "get_time",
  "description": "...",
  "inputSchema": { "type": "object", "properties": {} }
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

## Critical Issue #8: Use PhAddJsonArrayObject for Arrays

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

1. **Initialize phlib** - Call `PhInitializePhLib()` at the start of `main()` before any other phlib function
2. **Use NT_SUCCESS() for NTSTATUS** - Check `PhCreateJsonParserEx()` return value with `NT_SUCCESS()`, not as boolean
3. **Add raw JSON mode detection** in `McpReadRequest()` or create new `McpReadLine()` function
4. **Modify `McpWriteResponse()`** to skip Content-Length header when in raw JSON mode
5. **Add `inputSchema`** to tools/list response
6. **Fix array append** - Use `PhAddJsonArrayObject()` instead of `PhAddJsonObjectValue(array, NULL, item)`

---

## Minimal Working MCP Server Pattern

```c
INT main(INT argc, PWSTR* argv)
{
    NTSTATUS status;

    // Step 1: Initialize phlib FIRST (required for ALL phlib functions)
    status = PhInitializePhLib(L"McpServer");
    if (!NT_SUCCESS(status))
        return 1;

    // Step 2: Main loop - Read, Parse, Process, Write
    while (TRUE)
    {
        status = McpReadLine(&requestLine);  // Buffered line reading
        if (!NT_SUCCESS(status)) break;

        // Use NT_SUCCESS() to check NTSTATUS return value
        status = PhCreateJsonParserEx(&requestObject, requestLine, TRUE);
        if (!NT_SUCCESS(status))
        {
            PhDereferenceObject(requestLine);
            continue;  // Skip invalid JSON
        }

        McpProcessRequest(requestObject);  // Handles routing + response
        PhFreeJsonObject(requestObject);
    }

    return 0;
}
```

### Key Insights

1. **Initialize phlib first** - `PhInitializePhLib()` must be called before any other phlib function
2. **Use NT_SUCCESS() for NTSTATUS** - Never treat NTSTATUS as boolean; 0 means success
3. **Cursor uses raw JSON** - Simple newline-delimited JSON, not MCP stdio framing with Content-Length headers

---

## Critical Issue #9: PhEnumProcessItems Requires Process Provider Initialization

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

## Critical Issue #10: Comprehensive Debug Logging Strategy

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

## Critical Issue #11: Tool Response Format Must Use MCP Content Structure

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
        "text": "[{\"processId\":1234,...}]" // ✅ Correct: wrapped in content array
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

## Critical Issue #12: Exception Handling for All SDK Calls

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

---

## Critical Issue #13: Protected Process Light (PPL) Limitations - Why System Informer Can Access Protected Processes But We Cannot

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

## Critical Issue #14: "Ordinal Not Found" Error - Common Controls v6.0 Manifest Requirement

### Problem

When running CheckKsiDriver.exe (or any executable linked against SystemInformerSdk.dll), Windows displays:

```
CheckKsiDriver.exe - Ordinal Not Found
The ordinal 345 could not be located in the dynamic link library
D:\Projects\systeminformer\bin-cmake\tools\McpServerSimple\Release\SystemInformerSdk.dll
```

### Root Cause Analysis

This error is **NOT** actually about SystemInformerSdk.dll exports. The deep analysis revealed:

1. **SystemInformerSdk.dll imports from COMCTL32.dll by ordinal**:

   - Ordinal 344 = `TaskDialog`
   - Ordinal 345 = `TaskDialogIndirect`
   - Ordinal 381 = `LoadIconWithScaleDown`

2. **Windows has TWO versions of COMCTL32.dll**:

   - **v5.82** (default in System32) - Does NOT have ordinals 343-349, 378-381
   - **v6.0** (in WinSxS) - HAS TaskDialogIndirect at ordinal 345

3. **The Windows SDK's comctl32.lib** expects the v6.0 ordinals, but without a manifest, Windows loads v5.82.

### Why It Failed

The phlib code uses `TaskDialogIndirect` for message dialogs (`PhShowTaskDialog`). The Windows SDK's `comctl32.lib` imports this function by ordinal 345. At runtime:

- **Without v6.0 manifest**: Windows loads COMCTL32.dll v5.82 from System32
- v5.82 exports skip from ordinal 342 to 382 (ordinals 343-381 don't exist)
- DLL loader fails to find ordinal 345 → error dialog

### Solution: Add Common Controls v6.0 Manifest

Create a manifest file that specifies Common Controls v6.0:

**CheckKsiDriver.manifest:**

```xml
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity name="CheckKsiDriver" processorArchitecture="*" version="1.0.0.0" type="win32"/>
  <description>System Informer KSI Driver Check Tool</description>
  <dependency>
    <dependentAssembly>
      <assemblyIdentity type="win32" name="Microsoft.Windows.Common-Controls" version="6.0.0.0" processorArchitecture="*" publicKeyToken="6595b64144ccf1df" language="*"/>
    </dependentAssembly>
  </dependency>
  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">
    <security>
      <requestedPrivileges>
        <requestedExecutionLevel level="asInvoker" uiAccess="false"/>
      </requestedPrivileges>
    </security>
  </trustInfo>
</assembly>
```

**CMakeLists.txt changes:**

```cmake
add_executable(CheckKsiDriver
    "CheckKsiDriver.c"
    "CheckKsiDriver.manifest"  # Add manifest file
)

target_link_options(CheckKsiDriver PRIVATE /SUBSYSTEM:CONSOLE /MANIFEST:EMBED)
```

### Debugging Methodology

The debugging process that identified this issue:

1. **Check exe imports with dumpbin**:

   ```powershell
   dumpbin /IMPORTS CheckKsiDriver.exe | Select-String "SystemInformerSdk" -Context 0,10
   ```

   Result: CheckKsiDriver imports ordinals 1108 and 1021 (correct)

2. **Check DLL imports with dumpbin**:

   ```powershell
   dumpbin /IMPORTS SystemInformerSdk.dll | Select-String "COMCTL32|ordinal" -Context 5,0
   ```

   Result: Found ordinal 345 and 381 imports from COMCTL32.dll

3. **Check COMCTL32 exports**:

   ```powershell
   dumpbin /EXPORTS C:\Windows\System32\comctl32.dll | Select-String "34[0-9]|38[0-9]"
   ```

   Result: Ordinals 343-349 and 378-381 missing!

4. **Check WinSxS v6.0 COMCTL32**:

   ```powershell
   dumpbin /EXPORTS "C:\Windows\WinSxS\..._6.0.22621...\comctl32.dll" | Select-String "344|345|381"
   ```

   Result: Found ordinals 344=TaskDialog, 345=TaskDialogIndirect, 381=LoadIconWithScaleDown

5. **Verify SDK expectations**:
   ```powershell
   dumpbin /EXPORTS "C:\Program Files (x86)\Windows Kits\10\Lib\...\comctl32.lib" | Select-String "TaskDialog"
   ```
   Result: SDK expects ordinal 345 for TaskDialogIndirect

### Key Insights

1. **Windows error messages can be misleading** - The error said ordinal 345 wasn't in SystemInformerSdk.dll, but the actual issue was COMCTL32.dll

2. **Ordinal-based imports are version-sensitive** - When a function is imported by ordinal (not name), the DLL version must match exactly

3. **v5.82 vs v6.0 Common Controls** - Major difference in exports; v6.0 has TaskDialog, LoadIconWithScaleDown, etc.

4. **Manifest controls DLL loading** - The SxS manifest determines which WinSxS version of COMCTL32 is loaded

5. **Always check the import chain** - Don't stop at the first DLL; trace through all dependencies

### Affected Functions

Any code using these functions requires the v6.0 manifest:

- `TaskDialog()`
- `TaskDialogIndirect()`
- `LoadIconWithScaleDown()`
- `LoadIconMetric()`

In System Informer/phlib, this includes:

- `PhShowTaskDialog()` (phlib/util.c)
- `PhShowMessage()` / `PhShowMessage2()`
- Any error dialogs or confirmation prompts

### Prevention

**For all new executables that link against phlib or SystemInformerSdk:**

1. Create a manifest file with Common Controls v6.0 dependency
2. Add manifest to CMakeLists.txt sources
3. Add `/MANIFEST:EMBED` linker option
4. Verify manifest is embedded: check for `.rsrc` section and search for "6.0.0.0" in binary

### Testing

```powershell
# Verify manifest is embedded
$bytes = [System.IO.File]::ReadAllBytes("MyApp.exe")
$text = [System.Text.Encoding]::ASCII.GetString($bytes)
if ($text -match "Microsoft\.Windows\.Common-Controls.*?6\.0\.0\.0") {
    Write-Host "SUCCESS: Common Controls v6.0 manifest embedded"
} else {
    Write-Host "WARNING: Manifest not found - will fail with ordinal errors"
}
```

---

## Critical Issue #15: DEF File LIBRARY Directive for SDK DLLs

### Problem

When building SystemInformerSdk.dll from SystemInformer.def, the generated import library may have incorrect ordinal resolution if the DEF file lacks a `LIBRARY` directive.

### Root Cause

The `GenerateSdkDef.cmake` script was designed to replace `LIBRARY SystemInformer` with `LIBRARY SystemInformerSdk`, but SystemInformer.def didn't have a LIBRARY line at all. The regex replacement did nothing.

### Solution

Update `GenerateSdkDef.cmake` to ADD the LIBRARY directive if it doesn't exist:

```cmake
file(READ "${INPUT_FILE_ABS}" _def_contents)

# Check if LIBRARY directive exists
if(_def_contents MATCHES "^LIBRARY")
    # LIBRARY directive exists - replace it
    string(REGEX REPLACE "^LIBRARY[^\n]*" "LIBRARY SystemInformerSdk" _sdk_def_contents "${_def_contents}")
else()
    # No LIBRARY directive found - add it before EXPORTS
    string(REGEX REPLACE "EXPORTS" "LIBRARY SystemInformerSdk\n\nEXPORTS" _sdk_def_contents "${_def_contents}")
endif()

file(WRITE "${OUTPUT_FILE_ABS}" "${_sdk_def_contents}")
```

### Key Insight

When generating SDK DLLs from existing DEF files, always verify the LIBRARY directive is present and correct. A missing LIBRARY directive can cause subtle ordinal resolution issues at runtime.
