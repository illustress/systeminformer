# Quick script to check if System Informer is using the KPH kernel driver
# This checks the driver level by examining System Informer's process

param(
    [Parameter(Mandatory=$false)]
    [int]$ProcessId = 26776
)

Write-Host "Checking System Informer (PID $ProcessId) for KPH driver usage..."
Write-Host ""

# Check if process exists
$proc = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
if (-not $proc)
{
    Write-Host "Error: Process $ProcessId not found"
    exit 1
}

Write-Host "Process: $($proc.ProcessName) (PID: $ProcessId)"
Write-Host "Path: $($proc.Path)"
Write-Host ""

# Check if running as admin
$isAdmin = ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
Write-Host "Running as Administrator: $isAdmin"
Write-Host ""

# Note: We can't directly check KsiLevel() from PowerShell without loading the DLL
# But we can check if the driver service exists
Write-Host "Checking for KSystemInformer driver service..."
$service = Get-Service -Name "KSystemInformer" -ErrorAction SilentlyContinue
if ($service)
{
    Write-Host "  Service found: $($service.Name)"
    Write-Host "  Status: $($service.Status)"
    Write-Host "  Display Name: $($service.DisplayName)"
    Write-Host ""
    Write-Host "KPH driver IS installed and $($service.Status)"
} else {
    Write-Host "  Service not found"
    Write-Host ""
    Write-Host "KPH driver is NOT installed"
    Write-Host "System Informer is using user-mode APIs only"
}

Write-Host ""
Write-Host "Note: Even without the KPH driver, System Informer can access most processes"
Write-Host "      because most processes are NOT protected. Only Protected Process Light (PPL)"
Write-Host "      processes require the kernel driver."






