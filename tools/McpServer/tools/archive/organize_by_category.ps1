# Organize files by tool category (process, thread, module, etc.)
$toolsDir = "d:\Projects\systeminformer\tools\McpServer\tools"

# Categories and their files
$categories = @{
    "process" = @("process.c", "process.h", "process_api.c", "process_api.h", "process_serializer.c", "process_serializer.h")
    "thread" = @("thread.c", "thread.h", "thread_api.c", "thread_api.h", "thread_serializer.c", "thread_serializer.h")
    "module" = @("module.c", "module.h", "module_api.c", "module_api.h", "module_serializer.c", "module_serializer.h")
    "memory" = @("memory.c", "memory.h", "memory_api.c", "memory_api.h", "memory_serializer.c", "memory_serializer.h")
    "handle" = @("handle.c", "handle.h", "handle_api.c", "handle_api.h", "handle_serializer.c", "handle_serializer.h")
    "network" = @("network.c", "network.h", "network_api.c", "network_api.h", "network_serializer.c", "network_serializer.h")
    "job" = @("job.c", "job.h", "job_api.c", "job_api.h", "job_serializer.c", "job_serializer.h")
    "service" = @("service.c", "service.h", "service_api.c", "service_api.h", "service_serializer.c", "service_serializer.h")
    "window" = @("window.c", "window.h", "window_api.c", "window_api.h", "window_serializer.c", "window_serializer.h")
    "control" = @("control.c", "control.h", "control_api.c", "control_api.h")
    "security" = @("security.c", "security.h", "security_api.c", "security_api.h", "security_serializer.c", "security_serializer.h")
    "performance" = @("performance.c", "performance.h", "performance_api.c", "performance_api.h", "performance_serializer.c", "performance_serializer.h")
    "apc" = @("apc.c", "apc.h", "apc_api.c", "apc_api.h", "apc_serializer.c", "apc_serializer.h")
}

# Create category directories
foreach ($category in $categories.Keys) {
    $categoryDir = Join-Path $toolsDir $category
    if (-not (Test-Path $categoryDir)) {
        New-Item -ItemType Directory -Path $categoryDir -Force | Out-Null
        Write-Host "Created directory: $category"
    }
}

# Create common directory
$commonDir = Join-Path $toolsDir "common"
if (-not (Test-Path $commonDir)) {
    New-Item -ItemType Directory -Path $commonDir -Force | Out-Null
    Write-Host "Created directory: common"
}

# Move files to their category directories
foreach ($category in $categories.Keys) {
    $categoryDir = Join-Path $toolsDir $category
    foreach ($file in $categories[$category]) {
        $sourceFile = Join-Path $toolsDir $file
        if (Test-Path $sourceFile) {
            try {
                Move-Item -Path $sourceFile -Destination $categoryDir -Force -ErrorAction Stop
                Write-Host "Moved: $file -> $category/"
            } catch {
                Write-Warning "Failed to move $file : $_"
            }
        }
    }
}

# Move common files
$commonFiles = @("common.c", "common.h", "common_serializer.c", "common_serializer.h")
foreach ($file in $commonFiles) {
    $sourceFile = Join-Path $toolsDir $file
    if (Test-Path $sourceFile) {
        try {
            Move-Item -Path $sourceFile -Destination $commonDir -Force -ErrorAction Stop
            Write-Host "Moved: $file -> common/"
        } catch {
            Write-Warning "Failed to move $file : $_"
        }
    }
}

Write-Host "`nFile organization complete!"
Write-Host "Remaining files in tools/:"
Get-ChildItem -Path $toolsDir -File | Select-Object -ExpandProperty Name
