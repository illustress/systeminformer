#!/usr/bin/env python3
"""
Copy remaining files to category directories and fix include paths.
"""

import re
from pathlib import Path

tools_dir = Path(r"d:\Projects\systeminformer\tools\McpServer\tools")

categories = {
    "network": ["network.c", "network.h", "network_api.c", "network_api.h", "network_serializer.c", "network_serializer.h"],
    "job": ["job.c", "job.h", "job_api.c", "job_api.h", "job_serializer.c", "job_serializer.h"],
    "service": ["service.c", "service.h", "service_api.c", "service_api.h", "service_serializer.c", "service_serializer.h"],
    "window": ["window.c", "window.h", "window_api.c", "window_api.h", "window_serializer.c", "window_serializer.h"],
    "control": ["control.c", "control.h", "control_api.c", "control_api.h"],
    "security": ["security.c", "security.h", "security_api.c", "security_api.h", "security_serializer.c", "security_serializer.h"],
    "performance": ["performance.c", "performance.h", "performance_api.c", "performance_api.h", "performance_serializer.c", "performance_serializer.h"],
    "apc": ["apc.c", "apc.h", "apc_api.c", "apc_api.h", "apc_serializer.c", "apc_serializer.h"]
}

def fix_includes(content, category):
    """Fix include paths for files in category subdirectories."""
    # Fix mcp_server.h -> ../../mcp_server.h
    content = re.sub(r'#include\s+"mcp_server\.h"', r'#include "../../mcp_server.h"', content)
    # Fix mcp_process_api.h -> ../../mcp_process_api.h (if not already fixed)
    content = re.sub(r'#include\s+"mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
    # Fix common.h -> ../common/common.h
    content = re.sub(r'#include\s+"common\.h"', r'#include "../common/common.h"', content)
    # Fix common_serializer.h -> ../common/common_serializer.h
    content = re.sub(r'#include\s+"common_serializer\.h"', r'#include "../common/common_serializer.h"', content)
    # Fix category_api.h -> category_api.h (same directory, keep as is)
    # Fix category_serializer.h -> category_serializer.h (same directory, keep as is)
    # Fix category.h -> category.h (same directory, keep as is)
    return content

copied_count = 0
fixed_count = 0

for category, files in categories.items():
    category_dir = tools_dir / category
    category_dir.mkdir(exist_ok=True)
    
    for filename in files:
        source = tools_dir / filename
        dest = category_dir / filename
        
        if source.exists():
            if dest.exists():
                print(f"  Already exists: {category}/{filename}")
            else:
                try:
                    # Read source file
                    with open(source, 'r', encoding='utf-8', errors='ignore') as f:
                        content = f.read()
                    
                    # Fix include paths
                    fixed_content = fix_includes(content, category)
                    if fixed_content != content:
                        fixed_count += 1
                    
                    # Write to destination
                    with open(dest, 'w', encoding='utf-8', newline='\n') as f:
                        f.write(fixed_content)
                    
                    print(f"  Copied and fixed: {filename} -> {category}/")
                    copied_count += 1
                except Exception as e:
                    print(f"  Failed to copy {filename}: {e}")
        else:
            print(f"  Not found: {filename}")

print(f"\nSummary: {copied_count} files copied, {fixed_count} files had includes fixed")
