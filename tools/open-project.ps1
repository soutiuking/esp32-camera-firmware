param(
    [Parameter(Mandatory=$true)]
    [ValidateSet('new-r8','new-r2','old-r2','old-r8','simulator','sd-card-manager','serial-flasher','camera-lab-plugin','hardware')]
    [string]$Project
)
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$workspace = Join-Path $repository "workspaces/$Project.code-workspace"
if (-not (Test-Path -LiteralPath $workspace)) { throw "Workspace not found: $workspace" }
$codeCommand = Get-Command code.cmd -ErrorAction SilentlyContinue
$editor = if ($codeCommand) { $codeCommand.Source } else { 'E:\Microsoft VS Code\bin\code.cmd' }
if (-not (Test-Path -LiteralPath $editor)) { throw 'VS Code command was not found. Open the .code-workspace file directly.' }
& $editor --new-window $workspace
if ($LASTEXITCODE -ne 0) { throw 'VS Code could not open the selected project.' }
