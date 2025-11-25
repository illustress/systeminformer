# Test script for McpServer.exe
# Tests basic MCP protocol functionality

$ErrorActionPreference = "Stop"

# Path to the MCP server executable
# Try multiple possible locations
$possiblePaths = @(
    "bin-cmake\Debug64\McpServer.exe",
    "bin-cmake\Release64\McpServer.exe",
    "..\..\bin-cmake\Debug64\McpServer.exe",
    "..\..\bin-cmake\Release64\McpServer.exe"
)

$McpServerPath = $null
foreach ($path in $possiblePaths) {
    if (Test-Path $path) {
        $McpServerPath = (Resolve-Path $path).Path
        break
    }
}

if (-not (Test-Path $McpServerPath)) {
    Write-Host "Error: McpServer.exe not found at $McpServerPath" -ForegroundColor Red
    Write-Host "Please build the project first or update the path." -ForegroundColor Yellow
    exit 1
}

Write-Host "Testing McpServer.exe at: $McpServerPath" -ForegroundColor Green
Write-Host ""

# Function to send an MCP request with proper framing
function Send-McpRequest {
    param(
        [string]$JsonBody
    )
    
    $utf8Bytes = [System.Text.Encoding]::UTF8.GetBytes($JsonBody)
    $contentLength = $utf8Bytes.Length
    $header = "Content-Length: $contentLength`r`n`r`n"
    
    $headerBytes = [System.Text.Encoding]::ASCII.GetBytes($header)
    $fullMessage = $headerBytes + $utf8Bytes
    
    return $fullMessage
}

# Function to read MCP response
function Read-McpResponse {
    param(
        [System.IO.StreamReader]$Reader,
        [System.Diagnostics.Process]$Process,
        [int]$TimeoutMs = 5000
    )
    
    $startTime = Get-Date
    $headers = @{}
    
    # Read headers with timeout
    while ($true) {
        if ($Process.HasExited) {
            return $null
        }
        
        if ((Get-Date).Subtract($startTime).TotalMilliseconds -gt $TimeoutMs) {
            Write-Warning "Timeout waiting for headers"
            return $null
        }
        
        if ($Reader.Peek() -eq -1) {
            Start-Sleep -Milliseconds 50
            continue
        }
        
        $line = $Reader.ReadLine()
        if ([string]::IsNullOrWhiteSpace($line)) {
            break
        }
        
        if ($line -match "^([^:]+):\s*(.+)$") {
            $headers[$matches[1].Trim()] = $matches[2].Trim()
        }
    }
    
    if ($headers.ContainsKey("Content-Length")) {
        $contentLength = [int]$headers["Content-Length"]
        $buffer = New-Object byte[] $contentLength
        $bytesRead = 0
        $startTime = Get-Date
        
        # Read content
        while ($bytesRead -lt $contentLength) {
            if ($Process.HasExited) {
                Write-Warning "Process exited while reading content"
                return $null
            }
            
            if ((Get-Date).Subtract($startTime).TotalMilliseconds -gt $TimeoutMs) {
                Write-Warning "Timeout reading content (read $bytesRead of $contentLength bytes)"
                return $null
            }
            
            $chunkRead = $Reader.BaseStream.Read($buffer, $bytesRead, $contentLength - $bytesRead)
            if ($chunkRead -eq 0) {
                Start-Sleep -Milliseconds 10
                continue
            }
            $bytesRead += $chunkRead
        }
        
        $jsonString = [System.Text.Encoding]::UTF8.GetString($buffer, 0, $bytesRead)
        return $jsonString
    }
    
    return $null
}

# Start the MCP server process
Write-Host "Starting MCP server..." -ForegroundColor Cyan
$processStartInfo = New-Object System.Diagnostics.ProcessStartInfo
$processStartInfo.FileName = $McpServerPath
$processStartInfo.UseShellExecute = $false
$processStartInfo.RedirectStandardInput = $true
$processStartInfo.RedirectStandardOutput = $true
$processStartInfo.RedirectStandardError = $true
$processStartInfo.CreateNoWindow = $true

$process = New-Object System.Diagnostics.Process
$process.StartInfo = $processStartInfo

try {
    $process.Start() | Out-Null
    $stdin = $process.StandardInput.BaseStream
    $stdout = New-Object System.IO.StreamReader($process.StandardOutput.BaseStream, [System.Text.Encoding]::UTF8)
    $stderr = New-Object System.IO.StreamReader($process.StandardError.BaseStream, [System.Text.Encoding]::UTF8)
    
    Write-Host "MCP server started (PID: $($process.Id))" -ForegroundColor Green
    
    # Check if process exited immediately
    Start-Sleep -Milliseconds 100
    if ($process.HasExited) {
        $exitCode = $process.ExitCode
        $errorOutput = $stderr.ReadToEnd()
        Write-Host "✗ Process exited immediately with code $exitCode" -ForegroundColor Red
        if ($errorOutput) {
            Write-Host "Error output:" -ForegroundColor Red
            Write-Host $errorOutput -ForegroundColor Red
        }
        exit 1
    }
    
    # Check for any initial stderr output
    $initialStderr = ""
    while ($stderr.Peek() -ge 0) {
        $line = $stderr.ReadLine()
        if ($line) {
            $initialStderr += $line + "`n"
        }
    }
    if ($initialStderr) {
        Write-Host "Initial stderr output:" -ForegroundColor Yellow
        Write-Host $initialStderr -ForegroundColor Yellow
    }
    
    Write-Host ""
    
    # Test 1: Initialize request
    Write-Host "Test 1: Sending initialize request..." -ForegroundColor Yellow
    $initRequest = @{
        jsonrpc = "2.0"
        id = 1
        method = "initialize"
        params = @{
            protocolVersion = "2024-11-05"
            capabilities = @{}
            clientInfo = @{
                name = "test-client"
                version = "1.0.0"
            }
        }
    } | ConvertTo-Json -Depth 10 -Compress
    
    $initMessage = Send-McpRequest -JsonBody $initRequest
    try {
        if ($process.HasExited) {
            Write-Host "✗ Process exited before we could write to stdin" -ForegroundColor Red
            $exitCode = $process.ExitCode
            $errorOutput = $stderr.ReadToEnd()
            Write-Host "Exit code: $exitCode" -ForegroundColor Red
            if ($errorOutput) {
                Write-Host "Error output:" -ForegroundColor Red
                Write-Host $errorOutput -ForegroundColor Red
            }
            exit 1
        }
        $stdin.Write($initMessage, 0, $initMessage.Length)
        $stdin.Flush()
    } catch {
        Write-Host "✗ Error writing to stdin: $_" -ForegroundColor Red
        if ($process.HasExited) {
            $exitCode = $process.ExitCode
            $errorOutput = $stderr.ReadToEnd()
            Write-Host "Process exited with code $exitCode" -ForegroundColor Red
            if ($errorOutput) {
                Write-Host "Error output:" -ForegroundColor Red
                Write-Host $errorOutput -ForegroundColor Red
            }
        }
        exit 1
    }
    
    Start-Sleep -Milliseconds 500
    
    # Check if process exited after writing
    if ($process.HasExited) {
        $exitCode = $process.ExitCode
        $errorOutput = $stderr.ReadToEnd()
        Write-Host "✗ Process exited unexpectedly after writing to stdin (code $exitCode)" -ForegroundColor Red
        if ($errorOutput) {
            Write-Host "Error output:" -ForegroundColor Red
            Write-Host $errorOutput -ForegroundColor Red
        }
        # Try to read any stdout output that might have been written
        $stdoutOutput = ""
        while ($stdout.Peek() -ge 0) {
            $stdoutOutput += $stdout.ReadLine() + "`n"
        }
        if ($stdoutOutput) {
            Write-Host "Stdout output before exit:" -ForegroundColor Yellow
            Write-Host $stdoutOutput -ForegroundColor Yellow
        }
        exit 1
    }
    
    $initResponse = Read-McpResponse -Reader $stdout -Process $process
    if ($initResponse) {
        $initJson = $initResponse | ConvertFrom-Json
        Write-Host "✓ Initialize response received" -ForegroundColor Green
        Write-Host "  Protocol Version: $($initJson.result.protocolVersion)" -ForegroundColor Gray
        Write-Host "  Server Name: $($initJson.result.serverInfo.name)" -ForegroundColor Gray
        Write-Host "  Server Version: $($initJson.result.serverInfo.version)" -ForegroundColor Gray
    } else {
        Write-Host "✗ No initialize response received" -ForegroundColor Red
        # Check for stderr output
        $errorOutput = ""
        while ($stderr.Peek() -ge 0) {
            $errorOutput += $stderr.ReadLine() + "`n"
        }
        if ($errorOutput) {
            Write-Host "Stderr output:" -ForegroundColor Yellow
            Write-Host $errorOutput -ForegroundColor Yellow
        }
        if ($process.HasExited) {
            Write-Host "Process exited with code $($process.ExitCode)" -ForegroundColor Red
        }
    }
    Write-Host ""
    
    # Test 2: List tools
    Write-Host "Test 2: Sending tools/list request..." -ForegroundColor Yellow
    $toolsListRequest = @{
        jsonrpc = "2.0"
        id = 2
        method = "tools/list"
        params = @{}
    } | ConvertTo-Json -Depth 10 -Compress
    
    $toolsListMessage = Send-McpRequest -JsonBody $toolsListRequest
    try {
        $stdin.Write($toolsListMessage, 0, $toolsListMessage.Length)
        $stdin.Flush()
    } catch {
        Write-Host "✗ Error writing to stdin: $_" -ForegroundColor Red
        if ($process.HasExited) {
            $exitCode = $process.ExitCode
            $errorOutput = $stderr.ReadToEnd()
            Write-Host "Process exited with code $exitCode" -ForegroundColor Red
            if ($errorOutput) {
                Write-Host "Error output:" -ForegroundColor Red
                Write-Host $errorOutput -ForegroundColor Red
            }
        }
        exit 1
    }
    
    Start-Sleep -Milliseconds 500
    
    $toolsListResponse = Read-McpResponse -Reader $stdout -Process $process
    if ($toolsListResponse) {
        $toolsListJson = $toolsListResponse | ConvertFrom-Json
        Write-Host "✓ Tools list response received" -ForegroundColor Green
        $toolCount = $toolsListJson.result.tools.Count
        Write-Host "  Found $toolCount tools:" -ForegroundColor Gray
        foreach ($tool in $toolsListJson.result.tools) {
            Write-Host "    - $($tool.name): $($tool.description)" -ForegroundColor DarkGray
        }
    } else {
        Write-Host "✗ No tools list response received" -ForegroundColor Red
    }
    Write-Host ""
    
    # Test 3: Call list_processes tool
    Write-Host "Test 3: Calling list_processes tool..." -ForegroundColor Yellow
    $listProcessesRequest = @{
        jsonrpc = "2.0"
        id = 3
        method = "tools/call"
        params = @{
            name = "list_processes"
            arguments = @{
                includeStats = $false
            }
        }
    } | ConvertTo-Json -Depth 10 -Compress
    
    $listProcessesMessage = Send-McpRequest -JsonBody $listProcessesRequest
    $stdin.Write($listProcessesMessage, 0, $listProcessesMessage.Length)
    $stdin.Flush()
    
    Start-Sleep -Milliseconds 1000
    
    $listProcessesResponse = Read-McpResponse -Reader $stdout -Process $process
    if ($listProcessesResponse) {
        $listProcessesJson = $listProcessesResponse | ConvertFrom-Json
        if ($listProcessesJson.error) {
            Write-Host "✗ Error response:" -ForegroundColor Red
            Write-Host "  Code: $($listProcessesJson.error.code)" -ForegroundColor Red
            Write-Host "  Message: $($listProcessesJson.error.message)" -ForegroundColor Red
        } else {
            Write-Host "✓ List processes response received" -ForegroundColor Green
            $processCount = $listProcessesJson.result.processes.Count
            Write-Host "  Found $processCount processes" -ForegroundColor Gray
            if ($processCount -gt 0) {
                Write-Host "  First 5 processes:" -ForegroundColor DarkGray
                $listProcessesJson.result.processes | Select-Object -First 5 | ForEach-Object {
                    Write-Host "    - PID $($_.processId): $($_.processName)" -ForegroundColor DarkGray
                }
            }
        }
    } else {
        Write-Host "✗ No list processes response received" -ForegroundColor Red
    }
    Write-Host ""
    
    Write-Host "All tests completed!" -ForegroundColor Green
    
} catch {
    Write-Host "Error during testing: $_" -ForegroundColor Red
    Write-Host $_.ScriptStackTrace -ForegroundColor Red
    
    # Try to read stderr
    if ($stderr) {
        $errorOutput = $stderr.ReadToEnd()
        if ($errorOutput) {
            Write-Host "`nStderr output:" -ForegroundColor Yellow
            Write-Host $errorOutput -ForegroundColor Yellow
        }
    }
} finally {
    # Cleanup
    if ($stdin -and -not $process.HasExited) {
        try {
            $stdin.Close()
        } catch {
            # Ignore errors when closing
        }
    }
    if ($stdout) {
        try {
            $stdout.Close()
        } catch {
            # Ignore errors when closing
        }
    }
    if ($stderr) {
        try {
            $stderr.Close()
        } catch {
            # Ignore errors when closing
        }
    }
    if (-not $process.HasExited) {
        try {
            $process.Kill()
            $process.WaitForExit(5000)
        } catch {
            # Ignore errors when killing
        }
    }
    $process.Dispose()
}

