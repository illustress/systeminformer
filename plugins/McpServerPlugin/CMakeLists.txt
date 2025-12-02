#
# Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
#
# This file is part of System Informer.
#

set(HEADERS
    "mcpserverplugin.h"
    "plugin_handlers.h"
)
source_group("Header Files" FILES ${HEADERS})

set(SOURCES
    "main.c"
    "ipc_server.c"
    "plugin_handlers.c"
)
source_group("Source Files" FILES ${SOURCES})

set(ALL_FILES
    ${HEADERS}
    ${SOURCES}
)

si_add_plugin(McpServerPlugin ${ALL_FILES})

target_link_libraries(McpServerPlugin PRIVATE
    thirdparty
    user32
    advapi32
)
