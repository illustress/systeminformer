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

set(TOOL_HEADERS
    "tools/common.h"
    "tools/process.h"
    "tools/thread.h"
    "tools/module.h"
    "tools/memory.h"
    "tools/handle.h"
    "tools/network.h"
    "tools/job.h"
    "tools/service.h"
    "tools/window.h"
    "tools/control.h"
    "tools/security.h"
    "tools/performance.h"
    "tools/apc.h"
)
source_group("Tools\\Header Files" FILES ${TOOL_HEADERS})

set(TOOL_SOURCES
    "tools/common.c"
    "tools/process.c"
    "tools/thread.c"
    "tools/module.c"
    "tools/memory.c"
    "tools/handle.c"
    "tools/network.c"
    "tools/job.c"
    "tools/service.c"
    "tools/window.c"
    "tools/control.c"
    "tools/security.c"
    "tools/performance.c"
    "tools/apc.c"
)
source_group("Tools\\Source Files" FILES ${TOOL_SOURCES})

set(API_HEADERS
    "tools/process_api.h"
    "tools/thread_api.h"
    "tools/module_api.h"
    "tools/memory_api.h"
    "tools/handle_api.h"
    "tools/network_api.h"
    "tools/job_api.h"
    "tools/service_api.h"
    "tools/window_api.h"
    "tools/control_api.h"
    "tools/security_api.h"
    "tools/performance_api.h"
    "tools/apc_api.h"
)
source_group("Tools\\API Headers" FILES ${API_HEADERS})

set(SERIALIZER_HEADERS
    "tools/process_serializer.h"
    "tools/thread_serializer.h"
    "tools/module_serializer.h"
    "tools/memory_serializer.h"
    "tools/handle_serializer.h"
    "tools/network_serializer.h"
    "tools/job_serializer.h"
    "tools/service_serializer.h"
    "tools/window_serializer.h"
    "tools/security_serializer.h"
    "tools/performance_serializer.h"
    "tools/apc_serializer.h"
)
source_group("Tools\\Serializer Headers" FILES ${SERIALIZER_HEADERS})

set(SOURCES
    "main.c"
    "mcp_server.c"
    "tool_handlers.c"
    "mcp_process_api.c"
    "json_serializer.c"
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
    ${TOOL_HEADERS}
    ${TOOL_SOURCES}
    ${API_HEADERS}
    ${SERIALIZER_HEADERS}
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

