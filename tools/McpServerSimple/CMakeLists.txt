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

# Ensure SystemInformer is built before McpServerSimple
add_dependencies(McpServerSimple SystemInformer)

# Copy SystemInformer.exe to output directory since McpServerSimple links against it
# SystemInformer is built as an executable with exports enabled, so it needs to be available
# Note: This must run AFTER SystemInformer is built, so we use POST_BUILD
add_custom_command(TARGET McpServerSimple POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:SystemInformer>"
        "$<TARGET_FILE_DIR:McpServerSimple>/SystemInformer.exe"
    COMMENT "Copying SystemInformer.exe to output directory"
    DEPENDS SystemInformer
)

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
    "${SI_ROOT}/SystemInformer/sdk/include"
    "${SI_ROOT}/SystemInformer/include"
    "${SI_ROOT}/kphlib/include"
)

target_link_libraries(McpServerSimple PRIVATE
    phnt
    phlib
    SystemInformer
    delayimp
    ntdll
    winhttp
)

# Use delay-loading for SystemInformer.exe to avoid loading it at process startup
# This prevents STATUS_DLL_NOT_FOUND errors when SystemInformer.exe dependencies aren't available
target_link_options(McpServerSimple PRIVATE
    /DELAYLOAD:SystemInformer.exe
    /DELAYLOAD:gdiplus.dll
)

# Test application for list_processes
add_executable(TestListProcesses
    "TestListProcesses.c"
)

target_link_options(TestListProcesses PRIVATE /SUBSYSTEM:CONSOLE)

# Ensure McpServerSimple is built before the test app
add_dependencies(TestListProcesses McpServerSimple)

# CheckKsiDriver - Test tool to check if KPH driver is loaded
# Note: SystemInformerSdk target doesn't exist in current build, so this is disabled
# Uncomment and fix dependencies if SystemInformerSdk is added to the build
#add_executable(CheckKsiDriver
#    "CheckKsiDriver.c"
#)
#
#target_link_options(CheckKsiDriver PRIVATE /SUBSYSTEM:CONSOLE)
#
#target_include_directories(CheckKsiDriver PRIVATE
#    "${CMAKE_CURRENT_SOURCE_DIR}"
#    "${SI_ROOT}/phnt/include"
#    "${SI_ROOT}/phlib/include"
#    "${SI_ROOT}/kphlib/include"
#    "${SI_ROOT}/SystemInformer/include"
#)
#
#target_link_libraries(CheckKsiDriver
#    phnt
#    phlib
#    kphlib_um
#    SystemInformerSdk
#    ntdll
#    winhttp
#    psapi
#)
#
#add_dependencies(CheckKsiDriver SystemInformerSdk)
#
#add_custom_command(TARGET CheckKsiDriver POST_BUILD
#    COMMAND ${CMAKE_COMMAND} -E copy_if_different
#        "$<TARGET_FILE:SystemInformerSdk>"
#        "$<TARGET_FILE_DIR:CheckKsiDriver>/SystemInformerSdk.dll"
#    COMMENT "Copying SystemInformerSdk.dll to output directory"
#    DEPENDS SystemInformerSdk
#)

