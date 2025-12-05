# Organize files into subdirectories
$toolsDir = "d:\Projects\systeminformer\tools\McpServer\tools"

# Create directories
New-Item -ItemType Directory -Path "$toolsDir\handlers" -Force | Out-Null
New-Item -ItemType Directory -Path "$toolsDir\api" -Force | Out-Null
New-Item -ItemType Directory -Path "$toolsDir\serializers" -Force | Out-Null
New-Item -ItemType Directory -Path "$toolsDir\common" -Force | Out-Null

# Move handler files
Get-ChildItem -Path $toolsDir -Filter "*.c" | Where-Object { $_.Name -notmatch "_api|_serializer|^common" } | Move-Item -Destination "$toolsDir\handlers\" -Force
Get-ChildItem -Path $toolsDir -Filter "*.h" | Where-Object { $_.Name -notmatch "_api|_serializer|^common" } | Move-Item -Destination "$toolsDir\handlers\" -Force

# Move API files
Get-ChildItem -Path $toolsDir -Filter "*_api.c" | Move-Item -Destination "$toolsDir\api\" -Force
Get-ChildItem -Path $toolsDir -Filter "*_api.h" | Move-Item -Destination "$toolsDir\api\" -Force

# Move serializer files
Get-ChildItem -Path $toolsDir -Filter "*_serializer.c" | Move-Item -Destination "$toolsDir\serializers\" -Force
Get-ChildItem -Path $toolsDir -Filter "*_serializer.h" | Move-Item -Destination "$toolsDir\serializers\" -Force

# Move common files
Get-ChildItem -Path $toolsDir -Filter "common*.c" | Move-Item -Destination "$toolsDir\common\" -Force
Get-ChildItem -Path $toolsDir -Filter "common*.h" | Move-Item -Destination "$toolsDir\common\" -Force

Write-Host "Files organized successfully!"
