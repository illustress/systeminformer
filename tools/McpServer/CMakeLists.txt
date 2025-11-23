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

set(SOURCES
    "main.c"
    "mcp_server.c"
    "tool_handlers.c"
    "mcp_process_api.c"
    "json_serializer.c"
)
source_group("Source Files" FILES ${SOURCES})

set(ALL_FILES
    ${HEADERS}
    ${SOURCES}
)

si_add_executable(McpServer ${ALL_FILES})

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
)

target_link_libraries(McpServer PRIVATE
    phnt
    phlib
    SystemInformer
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

