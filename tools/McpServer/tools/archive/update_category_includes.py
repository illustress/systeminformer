#!/usr/bin/env python3
"""
Update include paths for category-based organization.
All files for a category (process, thread, etc.) are in the same directory.
"""

import os
import re
from pathlib import Path

tools_dir = Path(r"d:\Projects\systeminformer\tools\McpServer\tools")
categories = ["process", "thread", "module", "memory", "handle", "network", 
              "job", "service", "window", "control", "security", "performance", "apc"]

def update_file_includes(file_path, category):
    """Update includes in a file based on its category directory."""
    try:
        with open(file_path, 'r', encoding='utf-8') as f:
            content = f.read()
        
        original = content
        
        # For files in category directories, all category files are in the same directory
        # So process.c can include "process_api.h" and "process_serializer.h" directly
        
        # Update API includes - same directory
        content = re.sub(r'#include\s+"\.\./api/(\w+_api\.h)"', r'#include "\1"', content)
        content = re.sub(r'#include\s+"(\w+_api\.h)"', lambda m: f'#include "{m.group(1)}"' if category in m.group(1) else m.group(0), content)
        
        # Update serializer includes - same directory
        content = re.sub(r'#include\s+"\.\./serializers/(\w+_serializer\.h)"', r'#include "\1"', content)
        content = re.sub(r'#include\s+"(\w+_serializer\.h)"', lambda m: f'#include "{m.group(1)}"' if category in m.group(1) else m.group(0), content)
        
        # Update common includes - use ../common/
        content = re.sub(r'#include\s+"\.\./common/common(\.h|_serializer\.h)"', r'#include "../common/common\1"', content)
        content = re.sub(r'#include\s+"common(\.h|_serializer\.h)"', r'#include "../common/common\1"', content)
        
        # Update handler includes - same directory
        content = re.sub(r'#include\s+"\.\./handlers/(\w+)\.h"', r'#include "\1.h"', content)
        
        # Update mcp_process_api.h include - it's in parent directory
        content = re.sub(r'#include\s+"mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
        content = re.sub(r'#include\s+"\.\./\.\./mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
        
        # Update mcp_server.h include
        content = re.sub(r'#include\s+"mcp_server\.h"', r'#include "../../mcp_server.h"', content)
        
        if content != original:
            with open(file_path, 'w', encoding='utf-8') as f:
                f.write(content)
            print(f"Updated: {file_path}")
            return True
    except Exception as e:
        print(f"Error updating {file_path}: {e}")
    return False

# Update files in each category directory
for category in categories:
    category_dir = tools_dir / category
    if category_dir.exists():
        for file in category_dir.glob("*.c"):
            update_file_includes(file, category)
        for file in category_dir.glob("*.h"):
            update_file_includes(file, category)

# Update common files
common_dir = tools_dir / "common"
if common_dir.exists():
    for file in common_dir.glob("*.c"):
        update_file_includes(file, "common")
    for file in common_dir.glob("*.h"):
        update_file_includes(file, "common")

# Also update files still in tools/ directory (before they're moved)
for file in tools_dir.glob("*.c"):
    if file.name not in ["organize_files.ps1", "update_includes.ps1", "update_all_includes.py", 
                         "organize_by_category.ps1", "update_category_includes.py"]:
        # Try to determine category from filename
        for category in categories:
            if category in file.name.lower():
                update_file_includes(file, category)
                break

print("Include paths updated for category-based organization!")
