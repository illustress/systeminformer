#
# Copyright (c) 2022 Winsider Seminars & Solutions, Inc.  All rights reserved.
#
# This file is part of System Informer.
#

add_subdirectory(thirdparty)
add_subdirectory(peview)
# Legacy MCP server binaries (McpServer, McpServerSimple) are no longer built.
# SystemInformerMcp is the replacement entrypoint used by Cursor and other MCP clients.
add_subdirectory(SystemInformerMcp)
