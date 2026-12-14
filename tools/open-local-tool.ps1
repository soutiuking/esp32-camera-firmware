param(
    [Parameter(Mandatory=$true)]
    [ValidateSet('sd-card-manager','serial-flasher')]
    [string]$Tool,
    [string]$HubPath = 'D:\esp32相机'
)
$ErrorActionPreference = 'Stop'
$fileName = if ($Tool -eq 'sd-card-manager') { 'SD卡图片管理工具.exe' } else { 'ESP32烧录工具.exe' }
$original = Join-Path (Join-Path (Join-Path $HubPath '04-历史归档\整理前副本') $Tool) $fileName
if (-not (Test-Path -LiteralPath $original)) { throw "Deployed executable was not found: $original" }
# Interactive tool explicitly opened by clicking its launcher.
Start-Process -FilePath $original -WorkingDirectory (Split-Path -Parent $original)
