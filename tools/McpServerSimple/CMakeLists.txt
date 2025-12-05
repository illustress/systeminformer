#
# Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
#
# This file is part of System Informer.
#

set(HEADERS
    "mcp_server.h"
    "tool_handlers.h"
)
source_group("Header Files" FILES ${HEADERS})

set(SOURCES
    "main.c"
    "mcp_server.c"
    "tool_handlers.c"
)
source_group("Source Files" FILES ${SOURCES})

set(ALL_FILES
    ${HEADERS}
    ${SOURCES}
)

si_add_executable(McpServerSimple ${ALL_FILES})

# Override subsystem to CONSOLE (si_add_executable sets it to WINDOWS)
# Remove the WINDOWS subsystem and add CONSOLE
get_target_property(current_link_options McpServerSimple LINK_OPTIONS)
if(current_link_options)
    string(REPLACE "/SUBSYSTEM:WINDOWS,6.1" "/SUBSYSTEM:CONSOLE" new_link_options "${current_link_options}")
    set_target_properties(McpServerSimple PROPERTIES LINK_OPTIONS "${new_link_options}")
else()
    target_link_options(McpServerSimple PRIVATE /SUBSYSTEM:CONSOLE)
endif()

target_include_directories(McpServerSimple PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${SI_ROOT}/SystemInformer/include"
)

target_link_libraries(McpServerSimple PRIVATE
    phnt
    phlib
    delayimp
    ntdll
    winhttp
)

# Use delay-loading for gdiplus.dll to avoid loading it at process startup
# This prevents STATUS_DLL_NOT_FOUND errors when gdiplus.dll dependencies aren't available
target_link_options(McpServerSimple PRIVATE
    /DELAYLOAD:gdiplus.dll
)

