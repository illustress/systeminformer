/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <json.h>
#include <thirdparty.h>

#include "mcp_server.h"
#include "tool_handlers.h"

// Include category tool registration headers
#include "tools/process/process.h"
#include "tools/thread/thread.h"
#include "tools/module/module.h"
#include "tools/memory/memory.h"
#include "tools/handle/handle.h"
#include "tools/network/network.h"
#include "tools/job/job.h"
#include "tools/service/service.h"
#include "tools/window/window.h"
#include "tools/control/control.h"
#include "tools/security/security.h"
#include "tools/performance/performance.h"
#include "tools/apc/apc.h"

VOID McpRegisterAllTools(
    VOID
    )
{
    // Step 1: Register all process-related tools
    McpRegisterProcessTools();

    // Step 2: Register all thread-related tools
    McpRegisterThreadTools();

    // Step 3: Register all module-related tools
    McpRegisterModuleTools();

    // Step 4: Register all memory-related tools
    McpRegisterMemoryTools();

    // Step 5: Register all handle-related tools
    McpRegisterHandleTools();

    // Step 6: Register all network-related tools
    McpRegisterNetworkTools();

    // Step 7: Register all job-related tools
    McpRegisterJobTools();

    // Step 8: Register all service-related tools
    McpRegisterServiceTools();

    // Step 9: Register all window-related tools
    McpRegisterWindowTools();

    // Step 10: Register all control-related tools
    McpRegisterControlTools();

    // Step 11: Register all security-related tools
    McpRegisterSecurityTools();

    // Step 12: Register all performance-related tools
    McpRegisterPerformanceTools();

    // Step 13: Register all APC-related tools
    McpRegisterApcTools();
}
