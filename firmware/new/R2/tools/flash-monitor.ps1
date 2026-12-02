param(
    [string]$Port
)

$ErrorActionPreference = 'Stop'
$buildScript = Join-Path $PSScriptRoot 'build.ps1'

if ([string]::IsNullOrWhiteSpace($Port)) {
    $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    if ($ports.Count -eq 1) {
        $Port = $ports[0]
        Write-Host "Detected serial port: $Port"
    } else {
        if ($ports.Count -gt 1) { Write-Host "Detected serial ports: $($ports -join ', ')" }
        $Port = Read-Host 'Enter the camera serial port (for example COM5)'
    }
}

if ($Port -notmatch '^COM\d+$') {
    throw "Invalid serial port '$Port'. Enter a port such as COM5."
}

Write-Host "Building and flashing N16R2 to $Port..."
& $buildScript -Profile n16r2_psram -Action flash -Port $Port
if ($LASTEXITCODE -ne 0) { throw "Build/flash failed ($LASTEXITCODE)." }

Write-Host "Starting serial monitor on $Port at 115200 baud. Press Ctrl+C to stop."
& $buildScript -Profile n16r2_psram -Action monitor -Port $Port
if ($LASTEXITCODE -ne 0) { throw "Serial monitor exited with code $LASTEXITCODE." }
