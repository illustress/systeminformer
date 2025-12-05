# Update include paths in all files to reflect new directory structure
$toolsDir = "d:\Projects\systeminformer\tools\McpServer\tools"

# Function to update includes in a file
function Update-Includes {
    param($filePath)
    
    $content = Get-Content $filePath -Raw
    $original = $content
    
    # Update handler includes (from tools/X.h to tools/handlers/X.h)
    $content = $content -replace '#include\s+"tools/(process|thread|module|memory|handle|network|job|service|window|control|security|performance|apc)\.h"', '#include "tools/handlers/$1.h"'
    
    # Update API includes (from tools/X_api.h to tools/api/X_api.h)
    $content = $content -replace '#include\s+"tools/(\w+_api\.h)"', '#include "tools/api/$1"'
    $content = $content -replace '#include\s+"(\w+_api\.h)"', '#include "tools/api/$1"'
    
    # Update serializer includes (from tools/X_serializer.h to tools/serializers/X_serializer.h)
    $content = $content -replace '#include\s+"tools/(\w+_serializer\.h)"', '#include "tools/serializers/$1"'
    $content = $content -replace '#include\s+"(\w+_serializer\.h)"', '#include "tools/serializers/$1"'
    
    # Update common includes
    $content = $content -replace '#include\s+"tools/common(\.h|_serializer\.h)"', '#include "tools/common/common$1"'
    $content = $content -replace '#include\s+"common(\.h|_serializer\.h)"', '#include "tools/common/common$1"'
    
    if ($content -ne $original) {
        Set-Content $filePath $content -NoNewline
        Write-Host "Updated: $filePath"
        return $true
    }
    return $false
}

# Update files in handlers directory
if (Test-Path "$toolsDir\handlers") {
    Get-ChildItem -Path "$toolsDir\handlers" -Filter "*.c" | ForEach-Object {
        Update-Includes $_.FullName
    }
}

# Update files in api directory
if (Test-Path "$toolsDir\api") {
    Get-ChildItem -Path "$toolsDir\api" -Filter "*.c" | ForEach-Object {
        Update-Includes $_.FullName
    }
}

# Update files in serializers directory
if (Test-Path "$toolsDir\serializers") {
    Get-ChildItem -Path "$toolsDir\serializers" -Filter "*.c" | ForEach-Object {
        Update-Includes $_.FullName
    }
}

# Update files in common directory
if (Test-Path "$toolsDir\common") {
    Get-ChildItem -Path "$toolsDir\common" -Filter "*.c" | ForEach-Object {
        Update-Includes $_.FullName
    }
}

# Also update files still in tools directory (before they're moved)
Get-ChildItem -Path $toolsDir -Filter "*.c" -File | ForEach-Object {
    Update-Includes $_.FullName
}

Write-Host "Include paths updated!"
