#!/usr/bin/env python3
"""
Final script to copy all remaining files to category directories.
"""

import shutil
from pathlib import Path

tools_dir = Path(r"d:\Projects\systeminformer\tools\McpServer\tools")

categories = {
    "module": ["module.c", "module.h", "module_api.c", "module_api.h", "module_serializer.c", "module_serializer.h"],
    "memory": ["memory.c", "memory.h", "memory_api.c", "memory_api.h", "memory_serializer.c", "memory_serializer.h"],
    "handle": ["handle.c", "handle.h", "handle_api.c", "handle_api.h", "handle_serializer.c", "handle_serializer.h"],
    "network": ["network.c", "network.h", "network_api.c", "network_api.h", "network_serializer.c", "network_serializer.h"],
    "job": ["job.c", "job.h", "job_api.c", "job_api.h", "job_serializer.c", "job_serializer.h"],
    "service": ["service.c", "service.h", "service_api.c", "service_api.h", "service_serializer.c", "service_serializer.h"],
    "window": ["window.c", "window.h", "window_api.c", "window_api.h", "window_serializer.c", "window_serializer.h"],
    "control": ["control.c", "control.h", "control_api.c", "control_api.h"],
    "security": ["security.c", "security.h", "security_api.c", "security_api.h", "security_serializer.c", "security_serializer.h"],
    "performance": ["performance.c", "performance.h", "performance_api.c", "performance_api.h", "performance_serializer.c", "performance_serializer.h"],
    "apc": ["apc.c", "apc.h", "apc_api.c", "apc_api.h", "apc_serializer.c", "apc_serializer.h"]
}

# Create all directories
for category in categories.keys():
    category_dir = tools_dir / category
    category_dir.mkdir(exist_ok=True)

# Copy all files
copied_count = 0
failed_count = 0

for category, files in categories.items():
    category_dir = tools_dir / category
    for filename in files:
        source = tools_dir / filename
        dest = category_dir / filename
        
        if source.exists():
            if dest.exists():
                print(f"  Already exists: {category}/{filename}")
            else:
                try:
                    shutil.copy2(str(source), str(dest))
                    print(f"  Copied: {filename} -> {category}/")
                    copied_count += 1
                except Exception as e:
                    print(f"  Failed to copy {filename}: {e}")
                    failed_count += 1
        else:
            print(f"  Not found: {filename}")

print(f"\nSummary: {copied_count} files copied, {failed_count} failed")
