# Final script to organize files by category
# Run this after closing all files in the IDE

$toolsDir = "d:\Projects\systeminformer\tools\McpServer\tools"

Write-Host "Creating category directories..."
$categories = @("process", "thread", "module", "memory", "handle", "network", "job", "service", "window", "control", "security", "performance", "apc", "common")
foreach ($cat in $categories) {
    $dir = Join-Path $toolsDir $cat
    if (-not (Test-Path $dir)) {
        New-Item -ItemType Directory -Path $dir -Force | Out-Null
        Write-Host "  Created: $cat"
    }
}

Write-Host "`nMoving files..."

# Process
$files = @("process.c", "process.h", "process_api.c", "process_api.h", "process_serializer.c", "process_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "process\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> process/" }
    }
}

# Thread
$files = @("thread.c", "thread.h", "thread_api.c", "thread_api.h", "thread_serializer.c", "thread_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "thread\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> thread/" }
    }
}

# Module
$files = @("module.c", "module.h", "module_api.c", "module_api.h", "module_serializer.c", "module_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "module\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> module/" }
    }
}

# Memory
$files = @("memory.c", "memory.h", "memory_api.c", "memory_api.h", "memory_serializer.c", "memory_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "memory\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> memory/" }
    }
}

# Handle
$files = @("handle.c", "handle.h", "handle_api.c", "handle_api.h", "handle_serializer.c", "handle_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "handle\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> handle/" }
    }
}

# Network
$files = @("network.c", "network.h", "network_api.c", "network_api.h", "network_serializer.c", "network_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "network\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> network/" }
    }
}

# Job
$files = @("job.c", "job.h", "job_api.c", "job_api.h", "job_serializer.c", "job_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "job\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> job/" }
    }
}

# Service
$files = @("service.c", "service.h", "service_api.c", "service_api.h", "service_serializer.c", "service_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "service\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> service/" }
    }
}

# Window
$files = @("window.c", "window.h", "window_api.c", "window_api.h", "window_serializer.c", "window_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "window\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> window/" }
    }
}

# Control
$files = @("control.c", "control.h", "control_api.c", "control_api.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "control\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> control/" }
    }
}

# Security
$files = @("security.c", "security.h", "security_api.c", "security_api.h", "security_serializer.c", "security_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "security\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> security/" }
    }
}

# Performance
$files = @("performance.c", "performance.h", "performance_api.c", "performance_api.h", "performance_serializer.c", "performance_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "performance\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> performance/" }
    }
}

# APC
$files = @("apc.c", "apc.h", "apc_api.c", "apc_api.h", "apc_serializer.c", "apc_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "apc\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> apc/" }
    }
}

# Common
$files = @("common.c", "common.h", "common_serializer.c", "common_serializer.h")
foreach ($file in $files) {
    $src = Join-Path $toolsDir $file
    $dst = Join-Path $toolsDir "common\$file"
    if (Test-Path $src) {
        Move-Item $src $dst -Force -ErrorAction SilentlyContinue
        if (Test-Path $dst) { Write-Host "  Moved: $file -> common/" }
    }
}

Write-Host "`nOrganization complete!"
Write-Host "`nRemaining files:"
Get-ChildItem -Path $toolsDir -File | Where-Object { $_.Extension -in @(".c", ".h") } | Select-Object -ExpandProperty Name
