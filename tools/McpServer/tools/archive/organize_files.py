#!/usr/bin/env python3
"""
Organize files by category - moves all files to their category subdirectories.
"""

import os
import shutil
from pathlib import Path

tools_dir = Path(r"d:\Projects\systeminformer\tools\McpServer\tools")

# Categories and their files
categories = {
    "process": ["process.c", "process.h", "process_api.c", "process_api.h", "process_serializer.c", "process_serializer.h"],
    "thread": ["thread.c", "thread.h", "thread_api.c", "thread_api.h", "thread_serializer.c", "thread_serializer.h"],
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
    "apc": ["apc.c", "apc.h", "apc_api.c", "apc_api.h", "apc_serializer.c", "apc_serializer.h"],
    "common": ["common.c", "common.h", "common_serializer.c", "common_serializer.h"]
}

# Create directories
for category in categories.keys():
    category_dir = tools_dir / category
    category_dir.mkdir(exist_ok=True)
    print(f"Created/verified directory: {category}")

# Move files
moved_count = 0
failed_count = 0

for category, files in categories.items():
    category_dir = tools_dir / category
    for filename in files:
        source = tools_dir / filename
        dest = category_dir / filename
        
        if source.exists():
            try:
                # Try copy + delete approach (works better with locked files)
                shutil.copy2(str(source), str(dest))
                # Try to remove source, but don't fail if it's locked
                try:
                    source.unlink()
                    print(f"Moved: {filename} -> {category}/")
                except:
                    print(f"Copied (source locked): {filename} -> {category}/ (delete source manually)")
                moved_count += 1
            except Exception as e:
                print(f"Failed to move {filename}: {e}")
                failed_count += 1
        else:
            # Check if already in destination
            if dest.exists():
                print(f"Already in place: {filename} in {category}/")
            else:
                print(f"Not found: {filename}")

print(f"\nSummary: {moved_count} files moved, {failed_count} failed")
print(f"\nRemaining files in tools/:")
for item in tools_dir.iterdir():
    if item.is_file() and item.suffix in ['.c', '.h']:
        print(f"  {item.name}")
