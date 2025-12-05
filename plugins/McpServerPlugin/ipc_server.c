/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#include <phdk.h>
#include <json.h>
#include "../../tools/thirdparty/jsonc/json_object.h"
#include "mcpserverplugin.h"
#include "plugin_handlers.h"

#define MCP_PLUGIN_ERROR_KEY "__plugin_error"

static BOOLEAN PluginAddResultOrError(
    _In_ PVOID ResponseObject,
    _In_opt_ PVOID ResultObject
    );

#define PIPE_NAME L"\\\\.\\pipe\\SystemInformerMcpServer"
#define PIPE_BUFFER_SIZE (64 * 1024)

// Create security attributes for named pipe (allows client connections)
// Creates a simple ACL that allows Everyone to connect
static SECURITY_ATTRIBUTES* CreatePipeSecurityAttributes(VOID)
{
    static SECURITY_ATTRIBUTES securityAttributes = { 0 };
    static SECURITY_DESCRIPTOR securityDescriptor = { 0 };
    static PACL pipeAcl = NULL; // Keep ACL allocated for lifetime of security descriptor
    static BOOLEAN initialized = FALSE;
    PSID everyoneSid = NULL;
    ULONG aclSize;
    PACL newAcl = NULL;

    if (initialized)
        return &securityAttributes;

    // Initialize security descriptor
    if (!InitializeSecurityDescriptor(&securityDescriptor, SECURITY_DESCRIPTOR_REVISION))
        return NULL;

    // Create Everyone SID
    SID_IDENTIFIER_AUTHORITY worldAuthority = SECURITY_WORLD_SID_AUTHORITY;
    if (!AllocateAndInitializeSid(
        &worldAuthority,
        1,
        SECURITY_WORLD_RID,
        0, 0, 0, 0, 0, 0, 0,
        &everyoneSid))
    {
        return NULL;
    }

    // Calculate ACL size: ACL header + one ACE (Everyone)
    aclSize = sizeof(ACL) + 
              sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + 
              GetLengthSid(everyoneSid);

    // Allocate ACL
    newAcl = (PACL)LocalAlloc(LMEM_FIXED, aclSize);
    if (!newAcl)
    {
        FreeSid(everyoneSid);
        return NULL;
    }

    // Initialize ACL
    if (!InitializeAcl(newAcl, aclSize, ACL_REVISION))
    {
        LocalFree(newAcl);
        FreeSid(everyoneSid);
        return NULL;
    }

    // Add ACE: Allow Everyone full access to pipe
    if (!AddAccessAllowedAce(
        newAcl,
        ACL_REVISION,
        FILE_ALL_ACCESS, // Full access for simplicity
        everyoneSid))
    {
        LocalFree(newAcl);
        FreeSid(everyoneSid);
        return NULL;
    }

    // Set DACL in security descriptor
    if (!SetSecurityDescriptorDacl(&securityDescriptor, TRUE, newAcl, FALSE))
    {
        LocalFree(newAcl);
        FreeSid(everyoneSid);
        return NULL;
    }

    // Set up security attributes
    securityAttributes.nLength = sizeof(SECURITY_ATTRIBUTES);
    securityAttributes.lpSecurityDescriptor = &securityDescriptor;
    securityAttributes.bInheritHandle = FALSE;

    pipeAcl = newAcl; // Keep reference for lifetime
    initialized = TRUE;
    return &securityAttributes;
}

// IPC server thread - single client, blocking
_Function_class_(USER_THREAD_START_ROUTINE)
NTSTATUS NTAPI McpIpcServerThread(
    _In_ PVOID Parameter
    )
{
    HANDLE pipeHandle = INVALID_HANDLE_VALUE;
    BOOLEAN connected = FALSE;
    SECURITY_ATTRIBUTES* securityAttributes = NULL;

    while (McpServerIsRunning)
    {
        // Step 1: Get security attributes for pipe (allows client connections)
        securityAttributes = CreatePipeSecurityAttributes();

        // Step 2: Create named pipe
        pipeHandle = CreateNamedPipeW(
            PIPE_NAME,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            1, // Single instance
            PIPE_BUFFER_SIZE,
            PIPE_BUFFER_SIZE,
            0, // Default timeout
            securityAttributes // Use proper security to allow connections
            );

        if (pipeHandle == INVALID_HANDLE_VALUE)
        {
            // If pipe creation fails, wait a bit and retry
            Sleep(1000);
            continue;
        }

        McpPipeHandle = pipeHandle;

        // Step 2: Wait for client connection
        connected = ConnectNamedPipe(pipeHandle, NULL) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);

        if (connected)
        {
            // Step 3: Handle client connection
            HandlePluginClientConnection(pipeHandle);

            // Step 4: Disconnect and close
            DisconnectNamedPipe(pipeHandle);
            CloseHandle(pipeHandle);
            McpPipeHandle = INVALID_HANDLE_VALUE;
            pipeHandle = INVALID_HANDLE_VALUE;
        }
        else
        {
            CloseHandle(pipeHandle);
            McpPipeHandle = INVALID_HANDLE_VALUE;
            pipeHandle = INVALID_HANDLE_VALUE;
        }
    }

    // Cleanup on exit
    // Note: pipeHandle and McpPipeHandle may point to the same handle,
    // so we only need to close once. Check the global handle first.
    if (McpPipeHandle != INVALID_HANDLE_VALUE)
    {
        DisconnectNamedPipe(McpPipeHandle);
        CloseHandle(McpPipeHandle);
        McpPipeHandle = INVALID_HANDLE_VALUE;
    }
    // Also check local handle in case it's different (shouldn't happen, but be safe)
    else if (pipeHandle != INVALID_HANDLE_VALUE)
    {
        DisconnectNamedPipe(pipeHandle);
        CloseHandle(pipeHandle);
        pipeHandle = INVALID_HANDLE_VALUE;
    }

    return STATUS_SUCCESS;
}

// Handle a client connection - process requests until disconnect
VOID HandlePluginClientConnection(
    _In_ HANDLE PipeHandle
    )
{
    PPH_STRING requestLine = NULL;
    PVOID requestObject = NULL;
    PVOID responseObject = NULL;
    NTSTATUS status;
    
    OutputDebugStringA("[McpServerPlugin] IPC: client connected, starting request loop\n");
    
    // Reset static buffer for this connection to prevent cross-client contamination
    // This is done by resetting lineBufferPos in ReadFromPipe
    extern NTSTATUS ReadFromPipe(HANDLE, PPH_STRING*);
    // We'll reset it at the start of the first read

    while (McpServerIsRunning)
    {
        // Step 1: Read a line from pipe
        status = ReadFromPipe(PipeHandle, &requestLine);
        if (!NT_SUCCESS(status))
        {
            CHAR debugMsg[256];
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[McpServerPlugin] IPC: ReadFromPipe failed with status=0x%08X\n", (ULONG)status);
            OutputDebugStringA(debugMsg);
            break; // Client disconnected or error
        }

        // Step 2: Parse JSON request
        status = PhCreateJsonParserEx(&requestObject, requestLine, TRUE);
        if (!NT_SUCCESS(status))
        {
            CHAR debugMsg[256];
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[McpServerPlugin] IPC: JSON parse failed with status=0x%08X\n", (ULONG)status);
            OutputDebugStringA(debugMsg);
            PhDereferenceObject(requestLine);
            continue; // Skip invalid JSON
        }

        PhDereferenceObject(requestLine);

        // Step 3: Process request
        ProcessPluginRequest(requestObject, &responseObject);

        // Step 4: Send response
        if (responseObject)
        {
            SIZE_T jsonLength;
            PCSTR jsonString = json_object_to_json_string_length(responseObject, JSON_C_TO_STRING_PLAIN, &jsonLength);
            if (jsonString)
            {
                CHAR debugMsg[256];
                _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[McpServerPlugin] IPC: sending response (%zu bytes)\n", jsonLength);
                OutputDebugStringA(debugMsg);
                WriteToPipe(PipeHandle, jsonString, jsonLength);
            }
            PhFreeJsonObject(responseObject);
            responseObject = NULL;
        }
        else
        {
            OutputDebugStringA("[McpServerPlugin] IPC: no response object to send\n");
        }

        PhFreeJsonObject(requestObject);
        requestObject = NULL;
    }
    
    OutputDebugStringA("[McpServerPlugin] IPC: client disconnected, exiting request loop\n");
}

// Read a newline-delimited JSON line from pipe
NTSTATUS ReadFromPipe(
    _In_ HANDLE PipeHandle,
    _Out_ PPH_STRING* Line
    )
{
    static CHAR readBuffer[4096];
    static CHAR lineBuffer[65536];
    static ULONG lineBufferPos = 0;
    static HANDLE lastPipeHandle = INVALID_HANDLE_VALUE;
    DWORD bytesRead;
    PCHAR newlinePos;

    *Line = NULL;
    
    // Reset buffer if this is a new connection (different pipe handle)
    if (PipeHandle != lastPipeHandle)
    {
        lineBufferPos = 0;
        lastPipeHandle = PipeHandle;
    }

    while (TRUE)
    {
        // Check if we have a complete line in buffer
        newlinePos = memchr(lineBuffer, '\n', lineBufferPos);
        if (newlinePos)
        {
            ULONG lineLength = (ULONG)(newlinePos - lineBuffer);
            *Line = PhConvertUtf8ToUtf16Ex(lineBuffer, lineLength);

            // Remove line from buffer
            ULONG remaining = lineBufferPos - lineLength - 1;
            if (remaining > 0)
                memmove(lineBuffer, newlinePos + 1, remaining);
            lineBufferPos = remaining;

            return *Line ? STATUS_SUCCESS : STATUS_NO_MEMORY;
        }

        // Read more data
        if (!ReadFile(PipeHandle, readBuffer, sizeof(readBuffer), &bytesRead, NULL))
        {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
                return STATUS_END_OF_FILE;
            return PhDosErrorToNtStatus(error);
        }

        if (bytesRead == 0)
            return STATUS_END_OF_FILE;

        // Check buffer overflow
        if (lineBufferPos + bytesRead >= sizeof(lineBuffer))
            return STATUS_BUFFER_TOO_SMALL;

        // Append to line buffer
        memcpy(lineBuffer + lineBufferPos, readBuffer, bytesRead);
        lineBufferPos += bytesRead;
    }
}

// Write a JSON string to pipe (newline-delimited)
NTSTATUS WriteToPipe(
    _In_ HANDLE PipeHandle,
    _In_ PCSTR JsonString,
    _In_ SIZE_T JsonLength
    )
{
    DWORD bytesWritten;

    // Write JSON string
    if (!WriteFile(PipeHandle, JsonString, (DWORD)JsonLength, &bytesWritten, NULL))
        return PhDosErrorToNtStatus(GetLastError());

    // Write newline
    if (!WriteFile(PipeHandle, "\n", 1, &bytesWritten, NULL))
        return PhDosErrorToNtStatus(GetLastError());

    // Flush to ensure data is sent
    FlushFileBuffers(PipeHandle);

    return STATUS_SUCCESS;
}

static VOID PluginSetErrorResponse(
    _Inout_opt_ PVOID ResponseObject,
    _In_ LONG Code,
    _In_ PCSTR Message
    )
{
    PVOID error;

    if (!ResponseObject)
        return;

    error = PhCreateJsonObject();
    if (!error)
        return;

    PhAddJsonObjectInt64(error, "code", Code);
    PhAddJsonObject(error, "message", Message);
    PhAddJsonObjectValue(ResponseObject, "error", error);
}

// Process a JSON-RPC request and build response
VOID ProcessPluginRequest(
    _In_ PVOID RequestObject,
    _Out_ PVOID* ResponseObject
    )
{
    PPH_STRING methodString = NULL;
    PPH_BYTES methodUtf8 = NULL;
    PCSTR method = NULL;
    PVOID params = NULL;
    PVOID result = NULL;
    PVOID id = NULL;

    *ResponseObject = NULL;

    // Step 1: Extract method
    methodString = PhGetJsonValueAsString(RequestObject, "method");
    if (!methodString)
    {
        // Invalid request - create error response
        *ResponseObject = PhCreateJsonObject();
        if (!*ResponseObject)
            return;
        PluginSetErrorResponse(*ResponseObject, -32600, "Invalid Request");
        PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");
        return;
    }

    methodUtf8 = PhConvertUtf16ToUtf8Ex(methodString->Buffer, methodString->Length);
    PhDereferenceObject(methodString);
    if (!methodUtf8)
    {
        *ResponseObject = PhCreateJsonObject();
        if (!*ResponseObject)
            return;
        PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");
        return;
    }

    method = (PCSTR)methodUtf8->Buffer;

    // Step 2: Extract params and id
    params = PhGetJsonObject(RequestObject, "params");
    id = PhGetJsonObject(RequestObject, "id");

    // Step 3: Dispatch based on method
    *ResponseObject = PhCreateJsonObject();
    PhAddJsonObject(*ResponseObject, "jsonrpc", "2.0");

    if (id)
    {
        json_object_get(id);
        PhAddJsonObjectValue(*ResponseObject, "id", id);
    }

    if (_stricmp(method, "get_process_list") == 0)
    {
        CHAR debugMsg[512];
        OutputDebugStringA("[McpServerPlugin] IPC: received get_process_list request\n");
        
        // Log method received with timestamp
        SYSTEMTIME st;
        GetLocalTime(&st);
        _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE,
            "[McpServerPlugin] IPC: get_process_list called at %04u-%02u-%02u %02u:%02u:%02u.%03u\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        OutputDebugStringA(debugMsg);
        
        result = HandleGetProcessList(params);
        if (result)
        {
            SIZE_T arrayLength = json_object_array_length(result);
            _snprintf_s(debugMsg, sizeof(debugMsg), _TRUNCATE, "[McpServerPlugin] IPC: HandleGetProcessList returned result with %zu items\n", arrayLength);
            OutputDebugStringA(debugMsg);
            
            if (arrayLength == 0)
            {
                OutputDebugStringA("[McpServerPlugin] IPC: WARNING - result array is EMPTY!\n");
            }
            
            PluginAddResultOrError(*ResponseObject, result);
        }
        else
        {
            OutputDebugStringA("[McpServerPlugin] IPC: HandleGetProcessList returned NULL\n");
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "get_process_details") == 0)
    {
        result = HandleGetProcessDetails(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "get_process_handles") == 0)
    {
        result = HandleGetProcessHandles(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "get_process_threads") == 0)
    {
        result = HandleGetProcessThreads(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "get_process_modules") == 0)
    {
        result = HandleGetProcessModules(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "get_process_memory_regions") == 0)
    {
        result = HandleGetProcessMemoryRegions(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "list_open_files") == 0)
    {
        result = HandleListOpenFiles(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "get_window_tree") == 0)
    {
        result = HandleGetWindowTree(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "list_network_connections") == 0)
    {
        result = HandleListNetworkConnections(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "query_process_memory") == 0)
    {
        result = HandleQueryProcessMemory(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "get_job_details") == 0)
    {
        result = HandleGetJobDetails(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "list_job_members") == 0)
    {
        result = HandleListJobMembers(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "suspend_process") == 0)
    {
        result = HandleSuspendProcess(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "resume_process") == 0)
    {
        result = HandleResumeProcess(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "capture_minidump") == 0)
    {
        result = HandleCaptureMinidump(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "list_services_by_process") == 0)
    {
        result = HandleListServicesByProcess(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "search_modules") == 0)
    {
        result = HandleSearchModules(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "list_process_modules_by_signature") == 0)
    {
        result = HandleListProcessModulesBySignature(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "query_module_exports") == 0)
    {
        result = HandleQueryModuleExports(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "query_module_imports") == 0)
    {
        result = HandleQueryModuleImports(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "capture_thread_stack") == 0)
    {
        result = HandleCaptureThreadStack(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "query_thread_waits") == 0)
    {
        result = HandleQueryThreadWaits(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "dump_token_info") == 0)
    {
        result = HandleDumpTokenInfo(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "list_performance_counters") == 0)
    {
        result = HandleListPerformanceCounters(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "query_memory_usage") == 0)
    {
        result = HandleQueryMemoryUsage(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "enumerate_apc_queue") == 0)
    {
        result = HandleEnumerateApcQueue(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else if (_stricmp(method, "monitor_process_events") == 0)
    {
        result = HandleMonitorProcessEvents(params);
        if (!PluginAddResultOrError(*ResponseObject, result))
        {
            PluginSetErrorResponse(*ResponseObject, -32603, "Internal error");
        }
    }
    else
    {
        // Method not found
        PluginSetErrorResponse(*ResponseObject, -32601, "Method not found");
    }

    PhDereferenceObject(methodUtf8);
}
static BOOLEAN PluginAddResultOrError(
    _In_ PVOID ResponseObject,
    _In_opt_ PVOID ResultObject
    )
{
    PVOID pluginError;

    if (!ResultObject)
        return FALSE;

    pluginError = PhGetJsonObject(ResultObject, MCP_PLUGIN_ERROR_KEY);
    if (pluginError)
    {
        json_object_get(pluginError);
        PhFreeJsonObject(ResultObject);
        PhAddJsonObjectValue(ResponseObject, "error", pluginError);
    }
    else
    {
        PhAddJsonObjectValue(ResponseObject, "result", ResultObject);
    }

    return TRUE;
}
