/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 */

#ifndef PLUGIN_HANDLERS_H
#define PLUGIN_HANDLERS_H

// Handler for get_process_list method
PVOID HandleGetProcessList(
    _In_opt_ PVOID Params
    );

// Handler for get_process_details method
PVOID HandleGetProcessDetails(
    _In_opt_ PVOID Params
    );

// Handler for get_process_handles method
PVOID HandleGetProcessHandles(
    _In_opt_ PVOID Params
    );

// Handler for get_process_threads method
PVOID HandleGetProcessThreads(
    _In_opt_ PVOID Params
    );

// Handler for get_process_modules method
PVOID HandleGetProcessModules(
    _In_opt_ PVOID Params
    );

// Handler for get_process_memory_regions method
PVOID HandleGetProcessMemoryRegions(
    _In_opt_ PVOID Params
    );

// Handler for list_open_files method
PVOID HandleListOpenFiles(
    _In_opt_ PVOID Params
    );

// Handler for get_window_tree method
PVOID HandleGetWindowTree(
    _In_opt_ PVOID Params
    );

// Handler for list_network_connections method
PVOID HandleListNetworkConnections(
    _In_opt_ PVOID Params
    );

// Handler for query_process_memory method
PVOID HandleQueryProcessMemory(
    _In_opt_ PVOID Params
    );

// Handler for get_job_details method
PVOID HandleGetJobDetails(
    _In_opt_ PVOID Params
    );

// Handler for list_job_members method
PVOID HandleListJobMembers(
    _In_opt_ PVOID Params
    );

// Handler for suspend_process method
PVOID HandleSuspendProcess(
    _In_opt_ PVOID Params
    );

// Handler for resume_process method
PVOID HandleResumeProcess(
    _In_opt_ PVOID Params
    );

// Handler for capture_minidump method
PVOID HandleCaptureMinidump(
    _In_opt_ PVOID Params
    );

// Handler for list_services_by_process method
PVOID HandleListServicesByProcess(
    _In_opt_ PVOID Params
    );

// Handler for search_modules method
PVOID HandleSearchModules(
    _In_opt_ PVOID Params
    );

// Handler for list_process_modules_by_signature method
PVOID HandleListProcessModulesBySignature(
    _In_opt_ PVOID Params
    );

// Handler for query_module_exports method
PVOID HandleQueryModuleExports(
    _In_opt_ PVOID Params
    );

// Handler for query_module_imports method
PVOID HandleQueryModuleImports(
    _In_opt_ PVOID Params
    );

// Handler for capture_thread_stack method
PVOID HandleCaptureThreadStack(
    _In_opt_ PVOID Params
    );

// Handler for query_thread_waits method
PVOID HandleQueryThreadWaits(
    _In_opt_ PVOID Params
    );

// Handler for dump_token_info method
PVOID HandleDumpTokenInfo(
    _In_opt_ PVOID Params
    );

// Handler for list_performance_counters method
PVOID HandleListPerformanceCounters(
    _In_opt_ PVOID Params
    );

// Handler for query_memory_usage method
PVOID HandleQueryMemoryUsage(
    _In_opt_ PVOID Params
    );

// Handler for enumerate_apc_queue method
PVOID HandleEnumerateApcQueue(
    _In_opt_ PVOID Params
    );

// Handler for monitor_process_events method
PVOID HandleMonitorProcessEvents(
    _In_opt_ PVOID Params
    );

#endif
