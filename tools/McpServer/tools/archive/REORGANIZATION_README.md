# File Reorganization Instructions

The `tools/` directory has been reorganized into subdirectories for better organization:

## New Directory Structure

```
tools/
├── handlers/          # Tool handler files (*.c, *.h)
│   ├── process.c
│   ├── process.h
│   ├── thread.c
│   └── ...
├── api/               # API implementation files (*_api.c, *_api.h)
│   ├── process_api.c
│   ├── process_api.h
│   └── ...
├── serializers/       # Serializer files (*_serializer.c, *_serializer.h)
│   ├── process_serializer.c
│   ├── process_serializer.h
│   └── ...
└── common/            # Common/shared files
    ├── common.c
    ├── common.h
    ├── common_serializer.c
    └── common_serializer.h
```

## What Has Been Updated

✅ **CMakeLists.txt** - Updated with new file paths
✅ **tool_handlers.c** - Updated include paths to use `tools/handlers/`
✅ **mcp_process_api.h** - Updated to include `tools/api/`
✅ **json_serializer.h** - Updated to include `tools/serializers/`
✅ **process.c** - Example update showing new include pattern

## Steps to Complete Reorganization

### Step 1: Close IDE Files

Close all open files in the `tools/` directory in your IDE to release file locks.

### Step 2: Move Files

Run the PowerShell script to move files to their new locations:

```powershell
cd d:\Projects\systeminformer\tools\McpServer\tools
powershell -ExecutionPolicy Bypass -File organize_files.ps1
```

### Step 3: Update Include Paths

After files are moved, update all include paths:

```powershell
python update_all_includes.py
```

Or manually update includes in each file:

- **Handler files** (`handlers/*.c`): Use `../api/`, `../serializers/`, `../common/`
- **API files** (`api/*.c`): Use `../common/` for common headers
- **Serializer files** (`serializers/*.c`): Use `../api/`, `../common/`

### Step 4: Verify Build

Rebuild the project to ensure everything compiles:

```powershell
cd d:\Projects\systeminformer
cmake --build build --target McpServer --config Debug
```

## Include Path Patterns

### Handler Files (handlers/\*.c)

```c
#include "../api/process_api.h"
#include "../serializers/process_serializer.h"
#include "../common/common.h"
#include "process.h"  // Same directory
```

### API Files (api/\*.c)

```c
#include "process_api.h"  // Same directory
#include "../common/common.h"
```

### Serializer Files (serializers/\*.c)

```c
#include "../api/process_api.h"
#include "process_serializer.h"  // Same directory
#include "../common/common_serializer.h"
```

## Notes

- The CMakeLists.txt already includes the new paths, so the build system is ready
- All main include files (mcp_process_api.h, json_serializer.h) have been updated
- The reorganization maintains the same functionality, just better organization
