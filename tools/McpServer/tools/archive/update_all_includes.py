#!/usr/bin/env python3
"""
Update include paths in all files to reflect new directory structure.
Run this after moving files to handlers/, api/, serializers/, and common/ subdirectories.
"""

import os
import re
from pathlib import Path

tools_dir = Path(r"d:\Projects\systeminformer\tools\McpServer\tools")

# Patterns for different file types
handler_patterns = [
    (r'#include\s+"(\w+_api\.h)"', r'#include "../api/\1"'),
    (r'#include\s+"(\w+_serializer\.h)"', r'#include "../serializers/\1"'),
    (r'#include\s+"common\.h"', r'#include "../common/common.h"'),
    (r'#include\s+"common_serializer\.h"', r'#include "../common/common_serializer.h"'),
]

api_patterns = [
    (r'#include\s+"(\w+_api\.h)"', r'#include "\1"'),  # Keep same directory
    (r'#include\s+"common\.h"', r'#include "../common/common.h"'),
    (r'#include\s+"common_serializer\.h"', r'#include "../common/common_serializer.h"'),
    # API files might include process_api.h for dependencies
    (r'#include\s+"process_api\.h"', r'#include "process_api.h"'),  # Same dir
]

serializer_patterns = [
    (r'#include\s+"(\w+_api\.h)"', r'#include "../api/\1"'),
    (r'#include\s+"(\w+_serializer\.h)"', r'#include "\1"'),  # Keep same directory
    (r'#include\s+"common\.h"', r'#include "../common/common.h"'),
    (r'#include\s+"common_serializer\.h"', r'#include "../common/common_serializer.h"'),
]

common_patterns = [
    (r'#include\s+"common\.h"', r'#include "common.h"'),  # Keep same
    (r'#include\s+"common_serializer\.h"', r'#include "common_serializer.h"'),  # Keep same
]

def update_file(file_path, patterns):
    """Update includes in a file based on patterns."""
    try:
        with open(file_path, 'r', encoding='utf-8') as f:
            content = f.read()
        
        original = content
        for pattern, replacement in patterns:
            content = re.sub(pattern, replacement, content)
        
        if content != original:
            with open(file_path, 'w', encoding='utf-8') as f:
                f.write(content)
            print(f"Updated: {file_path}")
            return True
    except Exception as e:
        print(f"Error updating {file_path}: {e}")
    return False

# Update handler files
handlers_dir = tools_dir / "handlers"
if handlers_dir.exists():
    for file in handlers_dir.glob("*.c"):
        update_file(file, handler_patterns)

# Update API files
api_dir = tools_dir / "api"
if api_dir.exists():
    for file in api_dir.glob("*.c"):
        update_file(file, api_patterns)

# Update serializer files
serializers_dir = tools_dir / "serializers"
if serializers_dir.exists():
    for file in serializers_dir.glob("*.c"):
        update_file(file, serializer_patterns)

# Update common files
common_dir = tools_dir / "common"
if common_dir.exists():
    for file in common_dir.glob("*.c"):
        update_file(file, common_patterns)

# Also update files still in tools/ directory (before they're moved)
for file in tools_dir.glob("*.c"):
    if file.name not in ["organize_files.ps1", "update_includes.ps1", "update_all_includes.py"]:
        # Determine which patterns to use based on filename
        if "_api.c" in file.name:
            update_file(file, api_patterns)
        elif "_serializer.c" in file.name:
            update_file(file, serializer_patterns)
        elif "common" in file.name:
            update_file(file, common_patterns)
        else:
            update_file(file, handler_patterns)

print("Include paths updated!")
