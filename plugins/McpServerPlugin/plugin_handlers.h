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

#endif
