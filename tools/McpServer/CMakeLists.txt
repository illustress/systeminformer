#
# Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
#
# This file is part of System Informer.
#

set(HEADERS
    "mcp_server.h"
    "tool_handlers.h"
    "mcp_process_api.h"
    "json_serializer.h"
)
source_group("Header Files" FILES ${HEADERS})

# Process category
set(PROCESS_FILES
    "tools/process/process.c"
    "tools/process/process.h"
    "tools/process/process_api.c"
    "tools/process/process_api.h"
    "tools/process/process_serializer.c"
    "tools/process/process_serializer.h"
)
source_group("Tools\\Process" FILES ${PROCESS_FILES})

# Thread category
set(THREAD_FILES
    "tools/thread/thread.c"
    "tools/thread/thread.h"
    "tools/thread/thread_api.c"
    "tools/thread/thread_api.h"
    "tools/thread/thread_serializer.c"
    "tools/thread/thread_serializer.h"
)
source_group("Tools\\Thread" FILES ${THREAD_FILES})

# Module category
set(MODULE_FILES
    "tools/module/module.c"
    "tools/module/module.h"
    "tools/module/module_api.c"
    "tools/module/module_api.h"
    "tools/module/module_serializer.c"
    "tools/module/module_serializer.h"
)
source_group("Tools\\Module" FILES ${MODULE_FILES})

# Memory category
set(MEMORY_FILES
    "tools/memory/memory.c"
    "tools/memory/memory.h"
    "tools/memory/memory_api.c"
    "tools/memory/memory_api.h"
    "tools/memory/memory_serializer.c"
    "tools/memory/memory_serializer.h"
)
source_group("Tools\\Memory" FILES ${MEMORY_FILES})

# Handle category
set(HANDLE_FILES
    "tools/handle/handle.c"
    "tools/handle/handle.h"
    "tools/handle/handle_api.c"
    "tools/handle/handle_api.h"
    "tools/handle/handle_serializer.c"
    "tools/handle/handle_serializer.h"
)
source_group("Tools\\Handle" FILES ${HANDLE_FILES})

# Network category
set(NETWORK_FILES
    "tools/network/network.c"
    "tools/network/network.h"
    "tools/network/network_api.c"
    "tools/network/network_api.h"
    "tools/network/network_serializer.c"
    "tools/network/network_serializer.h"
)
source_group("Tools\\Network" FILES ${NETWORK_FILES})

# Job category
set(JOB_FILES
    "tools/job/job.c"
    "tools/job/job.h"
    "tools/job/job_api.c"
    "tools/job/job_api.h"
    "tools/job/job_serializer.c"
    "tools/job/job_serializer.h"
)
source_group("Tools\\Job" FILES ${JOB_FILES})

# Service category
set(SERVICE_FILES
    "tools/service/service.c"
    "tools/service/service.h"
    "tools/service/service_api.c"
    "tools/service/service_api.h"
    "tools/service/service_serializer.c"
    "tools/service/service_serializer.h"
)
source_group("Tools\\Service" FILES ${SERVICE_FILES})

# Window category
set(WINDOW_FILES
    "tools/window/window.c"
    "tools/window/window.h"
    "tools/window/window_api.c"
    "tools/window/window_api.h"
    "tools/window/window_serializer.c"
    "tools/window/window_serializer.h"
)
source_group("Tools\\Window" FILES ${WINDOW_FILES})

# Control category (no serializer)
set(CONTROL_FILES
    "tools/control/control.c"
    "tools/control/control.h"
    "tools/control/control_api.c"
    "tools/control/control_api.h"
)
source_group("Tools\\Control" FILES ${CONTROL_FILES})

# Security category
set(SECURITY_FILES
    "tools/security/security.c"
    "tools/security/security.h"
    "tools/security/security_api.c"
    "tools/security/security_api.h"
    "tools/security/security_serializer.c"
    "tools/security/security_serializer.h"
)
source_group("Tools\\Security" FILES ${SECURITY_FILES})

# Performance category
set(PERFORMANCE_FILES
    "tools/performance/performance.c"
    "tools/performance/performance.h"
    "tools/performance/performance_api.c"
    "tools/performance/performance_api.h"
    "tools/performance/performance_serializer.c"
    "tools/performance/performance_serializer.h"
)
source_group("Tools\\Performance" FILES ${PERFORMANCE_FILES})

# APC category
set(APC_FILES
    "tools/apc/apc.c"
    "tools/apc/apc.h"
    "tools/apc/apc_api.c"
    "tools/apc/apc_api.h"
    "tools/apc/apc_serializer.c"
    "tools/apc/apc_serializer.h"
)
source_group("Tools\\APC" FILES ${APC_FILES})

set(COMMON_HEADERS
    "tools/common/common.h"
    "tools/common/common_serializer.h"
)
source_group("Tools\\Common\\Header Files" FILES ${COMMON_HEADERS})

set(COMMON_SOURCES
    "tools/common/common.c"
    "tools/common/common_serializer.c"
)
source_group("Tools\\Common\\Source Files" FILES ${COMMON_SOURCES})

set(SOURCES
    "main.c"
    "mcp_server.c"
    "tool_handlers.c"
    "delayload_helper.c"
)
source_group("Source Files" FILES ${SOURCES})

set(SCHEMAS
    "schemas/process_info.json"
    "schemas/process_list.json"
    "schemas/thread_info.json"
    "schemas/module_info.json"
    "schemas/memory_region_info.json"
    "schemas/handle_info.json"
    "schemas/file_handle_info.json"
    "schemas/network_connection_info.json"
    "schemas/job_info.json"
    "schemas/memory_query_result.json"
    "schemas/service_info.json"
    "schemas/window_info.json"
    "schemas/module_search_result.json"
    "schemas/module_export_info.json"
    "schemas/module_import_info.json"
    "schemas/stack_trace_info.json"
    "schemas/process_event_info.json"
    "schemas/token_info.json"
    "schemas/performance_counters.json"
    "schemas/thread_wait_info.json"
    "schemas/memory_usage_info.json"
    "schemas/apc_info.json"
)
source_group("Schemas" FILES ${SCHEMAS})

set(ALL_FILES
    ${HEADERS}
    ${PROCESS_FILES}
    ${THREAD_FILES}
    ${MODULE_FILES}
    ${MEMORY_FILES}
    ${HANDLE_FILES}
    ${NETWORK_FILES}
    ${JOB_FILES}
    ${SERVICE_FILES}
    ${WINDOW_FILES}
    ${CONTROL_FILES}
    ${SECURITY_FILES}
    ${PERFORMANCE_FILES}
    ${APC_FILES}
    ${COMMON_HEADERS}
    ${COMMON_SOURCES}
    ${SOURCES}
    ${SCHEMAS}
)

si_add_executable(McpServer ${ALL_FILES})

# Copy schemas to output directory alongside executable at build time
# Use POST_BUILD so generator expressions ($<CONFIG>) are evaluated correctly
foreach(SCHEMA ${SCHEMAS})
    get_filename_component(SCHEMA_NAME ${SCHEMA} NAME)
    add_custom_command(TARGET McpServer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:McpServer>/schemas"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/${SCHEMA}"
            "$<TARGET_FILE_DIR:McpServer>/schemas/${SCHEMA_NAME}"
        COMMENT "Copying schema ${SCHEMA_NAME} to output directory"
    )
endforeach()

# Ensure SystemInformer is built before McpServer
add_dependencies(McpServer SystemInformer)

# Copy SystemInformer.exe to output directory since McpServer links against it
# SystemInformer is built as an executable with exports enabled, so it needs to be available
# Note: This must run AFTER SystemInformer is built, so we use POST_BUILD
add_custom_command(TARGET McpServer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:SystemInformer>"
        "$<TARGET_FILE_DIR:McpServer>/SystemInformer.exe"
    COMMENT "Copying SystemInformer.exe to output directory"
    DEPENDS SystemInformer
)

# Override subsystem to CONSOLE (si_add_executable sets it to WINDOWS)
# Remove the WINDOWS subsystem and add CONSOLE
get_target_property(current_link_options McpServer LINK_OPTIONS)
if(current_link_options)
    string(REPLACE "/SUBSYSTEM:WINDOWS,6.1" "/SUBSYSTEM:CONSOLE" new_link_options "${current_link_options}")
    set_target_properties(McpServer PROPERTIES LINK_OPTIONS "${new_link_options}")
else()
    target_link_options(McpServer PRIVATE /SUBSYSTEM:CONSOLE)
endif()

target_include_directories(McpServer PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${SI_ROOT}/SystemInformer/sdk/include"
    "${SI_ROOT}/SystemInformer/include"
    "${SI_ROOT}/kphlib/include"
)

target_link_libraries(McpServer PRIVATE
    phnt
    phlib
    SystemInformer
    delayimp
    ntdll
    winhttp
    user32
    gdi32
    advapi32
    ole32
    oleaut32
    secur32
    comdlg32
)

# Use delay-loading for SystemInformer.exe to avoid loading it at process startup
# This prevents STATUS_DLL_NOT_FOUND errors when SystemInformer.exe dependencies aren't available
target_link_options(McpServer PRIVATE
    /DELAYLOAD:SystemInformer.exe
)

