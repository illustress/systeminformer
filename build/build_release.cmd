@echo off
@setlocal enableextensions
@cd /d "%~dp0\..\"

if not exist "tools\CustomBuildTool\bin\Release\%PROCESSOR_ARCHITECTURE%\CustomBuildTool.exe" (
    echo CustomBuildTool.exe not found. Run build\build_init.cmd first.
    exit /b 1
)

start /B /W "" "tools\CustomBuildTool\bin\Release\%PROCESSOR_ARCHITECTURE%\CustomBuildTool.exe" "-release"
if %ERRORLEVEL% neq 0 (
    echo MSBuild build failed.
    exit /b 1
)

echo.
echo Building SystemInformerMcp.exe with CMake...

REM Determine architecture and toolchain for CMake build
set CMAKE_TOOLCHAIN=
set CMAKE_BUILD_DIR=
set CMAKE_OUTPUT_DIR=
set RELEASE_OUTPUT_DIR=

if /i "%PROCESSOR_ARCHITECTURE%"=="AMD64" (
    set CMAKE_TOOLCHAIN=msvc-amd64
    set CMAKE_BUILD_DIR=build-release-msvc-64
    set CMAKE_OUTPUT_DIR=bin-cmake\Release64
    set RELEASE_OUTPUT_DIR=bin\Release64
) else if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" (
    set CMAKE_TOOLCHAIN=msvc-arm64
    set CMAKE_BUILD_DIR=build-release-msvc-arm64
    set CMAKE_OUTPUT_DIR=bin-cmake\ReleaseARM64
    set RELEASE_OUTPUT_DIR=bin\ReleaseARM64
) else if /i "%PROCESSOR_ARCHITECTURE%"=="x86" (
    set CMAKE_TOOLCHAIN=msvc-x86
    set CMAKE_BUILD_DIR=build-release-msvc-32
    set CMAKE_OUTPUT_DIR=bin-cmake\Release32
    set RELEASE_OUTPUT_DIR=bin\Release32
) else (
    echo Unsupported architecture: %PROCESSOR_ARCHITECTURE%
    echo SystemInformerMcp.exe will not be built.
    goto :end
)

REM Generate CMake configuration if it doesn't exist
if not exist "%CMAKE_BUILD_DIR%" (
    echo Generating CMake configuration...
    call "%~dp0build_cmake.cmd" "Visual Studio 17 2022" Release %CMAKE_TOOLCHAIN% generate
    if %ERRORLEVEL% neq 0 (
        echo CMake configuration generation failed.
        exit /b 1
    )
)

REM Build SystemInformerMcp target
echo Building SystemInformerMcp.exe...
cmake --build %CMAKE_BUILD_DIR% --target SystemInformerMcp --config Release
if %ERRORLEVEL% neq 0 (
    echo SystemInformerMcp.exe build failed.
    exit /b 1
)

echo SystemInformerMcp.exe built successfully.

REM Copy SystemInformerMcp.exe to release output directory
if exist "%CMAKE_OUTPUT_DIR%\SystemInformerMcp.exe" (
    echo Copying SystemInformerMcp.exe to %RELEASE_OUTPUT_DIR%...
    if not exist "%RELEASE_OUTPUT_DIR%" mkdir "%RELEASE_OUTPUT_DIR%"
    copy /Y "%CMAKE_OUTPUT_DIR%\SystemInformerMcp.exe" "%RELEASE_OUTPUT_DIR%\SystemInformerMcp.exe" >nul
    if %ERRORLEVEL% neq 0 (
        echo Failed to copy SystemInformerMcp.exe to release directory.
        exit /b 1
    )
    echo SystemInformerMcp.exe copied to %RELEASE_OUTPUT_DIR% successfully.
) else (
    echo Warning: SystemInformerMcp.exe not found in %CMAKE_OUTPUT_DIR%
    exit /b 1
)

:end
pause
