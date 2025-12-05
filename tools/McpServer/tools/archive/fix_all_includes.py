#!/usr/bin/env python3
"""
Fix all include paths for category-based organization.
This updates includes in files that will be moved to category subdirectories.
"""

import os
import re
from pathlib import Path

tools_dir = Path(r"d:\Projects\systeminformer\tools\McpServer\tools")
categories = ["process", "thread", "module", "memory", "handle", "network", 
              "job", "service", "window", "control", "security", "performance", "apc"]

def fix_handler_includes(content, category):
    """Fix includes for handler files (will be in tools/{category}/)"""
    # Fix mcp_server.h - needs to go up two levels
    content = re.sub(r'#include\s+"mcp_server\.h"', r'#include "../../mcp_server.h"', content)
    content = re.sub(r'#include\s+"\.\./\.\./mcp_server\.h"', r'#include "../../mcp_server.h"', content)
    
    # Fix category API and serializer - same directory
    content = re.sub(rf'#include\s+"{category}_api\.h"', rf'#include "{category}_api.h"', content)
    content = re.sub(rf'#include\s+"{category}_serializer\.h"', rf'#include "{category}_serializer.h"', content)
    
    # Fix common - one level up
    content = re.sub(r'#include\s+"common\.h"', r'#include "../common/common.h"', content)
    content = re.sub(r'#include\s+"common_serializer\.h"', r'#include "../common/common_serializer.h"', content)
    content = re.sub(r'#include\s+"\.\./common/common\.h"', r'#include "../common/common.h"', content)
    
    # Fix category header - same directory
    content = re.sub(rf'#include\s+"{category}\.h"', rf'#include "{category}.h"', content)
    
    return content

def fix_api_includes(content, category):
    """Fix includes for API files (will be in tools/{category}/)"""
    # Fix mcp_process_api.h - needs to go up two levels
    content = re.sub(r'#include\s+"mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
    content = re.sub(r'#include\s+"\.\./\.\./mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
    
    # Fix category API header - same directory
    content = re.sub(rf'#include\s+"{category}_api\.h"', rf'#include "{category}_api.h"', content)
    
    # Fix process_api.h if needed (for module_api.c)
    if category == "module":
        content = re.sub(r'#include\s+"process_api\.h"', r'#include "../process/process_api.h"', content)
    
    # Fix common - one level up
    content = re.sub(r'#include\s+"common\.h"', r'#include "../common/common.h"', content)
    
    return content

def fix_serializer_includes(content, category):
    """Fix includes for serializer files (will be in tools/{category}/)"""
    # Fix mcp_process_api.h - needs to go up two levels
    content = re.sub(r'#include\s+"mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
    content = re.sub(r'#include\s+"\.\./\.\./mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
    
    # Fix category serializer header - same directory
    content = re.sub(rf'#include\s+"{category}_serializer\.h"', rf'#include "{category}_serializer.h"', content)
    
    # Fix common_serializer - one level up
    content = re.sub(r'#include\s+"common_serializer\.h"', r'#include "../common/common_serializer.h"', content)
    content = re.sub(r'#include\s+"\.\./common/common_serializer\.h"', r'#include "../common/common_serializer.h"', content)
    
    return content

def fix_common_includes(content):
    """Fix includes for common files (will be in tools/common/)"""
    # Fix mcp_process_api.h - needs to go up two levels
    content = re.sub(r'#include\s+"mcp_process_api\.h"', r'#include "../../mcp_process_api.h"', content)
    
    return content

def update_file(file_path):
    """Update includes in a file based on its type."""
    try:
        with open(file_path, 'r', encoding='utf-8') as f:
            content = f.read()
        
        original = content
        filename = file_path.name
        
        # Determine file type and category
        if "_api.c" in filename or "_api.h" in filename:
            category = filename.replace("_api.c", "").replace("_api.h", "")
            if category in categories:
                content = fix_api_includes(content, category)
        elif "_serializer.c" in filename or "_serializer.h" in filename:
            category = filename.replace("_serializer.c", "").replace("_serializer.h", "")
            if category in categories:
                content = fix_serializer_includes(content, category)
        elif "common" in filename:
            content = fix_common_includes(content)
        else:
            # Handler file
            category = filename.replace(".c", "").replace(".h", "")
            if category in categories:
                content = fix_handler_includes(content, category)
        
        if content != original:
            with open(file_path, 'w', encoding='utf-8') as f:
                f.write(content)
            print(f"Updated: {filename}")
            return True
    except Exception as e:
        print(f"Error updating {file_path}: {e}")
    return False

# Update all .c and .h files in tools directory
updated = 0
for file in tools_dir.glob("*.c"):
    if file.name not in ["organize_files.py", "update_category_includes.py", "update_all_includes.py", "fix_all_includes.py"]:
        if update_file(file):
            updated += 1

for file in tools_dir.glob("*.h"):
    if update_file(file):
        updated += 1

print(f"\nUpdated {updated} files with correct include paths for category-based organization.")
