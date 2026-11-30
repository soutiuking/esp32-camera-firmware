param([switch]$NoBrowser, [switch]$TestBench)
$ErrorActionPreference = 'Stop'
$pythonCommand = Get-Command python -ErrorAction SilentlyContinue
$bundledPython = 'C:\Users\Lenovo\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe'
$labPython = if (Test-Path -LiteralPath $bundledPython) { $bundledPython } elseif ($pythonCommand) { $pythonCommand.Source } else { throw 'Python 3 is required.' }
& $labPython (Join-Path $PSScriptRoot 'lab.py') start
if ($LASTEXITCODE -ne 0) { throw 'Camera Lab failed to start.' }
if (-not $NoBrowser) {
    $labUrl = if ($TestBench) { 'http://127.0.0.1:8765/lab' } else { 'http://127.0.0.1:8765/' }
    Start-Process $labUrl
}
