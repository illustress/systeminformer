#
# Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
#
# This file is part of System Informer.
#

set(HEADERS
    "mcp_bridge.h"
)
source_group("Header Files" FILES ${HEADERS})

set(SOURCES
    "main.c"
    "mcp_bridge.c"
    "mcp_router.c"
    "SystemInformerMcp.manifest"
)
source_group("Source Files" FILES ${SOURCES})

set(ALL_FILES
    ${HEADERS}
    ${SOURCES}
)

si_add_executable(SystemInformerMcp ${ALL_FILES})

# Override subsystem to CONSOLE
get_target_property(current_link_options SystemInformerMcp LINK_OPTIONS)
if(current_link_options)
    string(REPLACE "/SUBSYSTEM:WINDOWS,6.1" "/SUBSYSTEM:CONSOLE" new_link_options "${current_link_options}")
    set_target_properties(SystemInformerMcp PROPERTIES LINK_OPTIONS "${new_link_options}")
else()
    target_link_options(SystemInformerMcp PRIVATE /SUBSYSTEM:CONSOLE)
endif()

# Enable manifest embedding
target_link_options(SystemInformerMcp PRIVATE /MANIFEST:EMBED)

target_include_directories(SystemInformerMcp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${SI_ROOT}/SystemInformer/sdk/include"
    "${SI_ROOT}/SystemInformer/include"
    "${SI_ROOT}/kphlib/include"
)

target_link_libraries(SystemInformerMcp PRIVATE
    phnt
    phlib
    ntdll
    ole32
    user32
    advapi32
    gdi32
    comdlg32
    winhttp
    shell32
)
