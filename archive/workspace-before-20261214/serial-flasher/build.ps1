$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$pythonExe = Join-Path $PSScriptRoot '..\.venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $pythonExe)) {
    python -m venv (Join-Path $PSScriptRoot '..\.venv')
    if ($LASTEXITCODE -ne 0) { throw '创建 Python 环境失败' }
}
& $pythonExe -m pip install -r requirements.txt
if ($LASTEXITCODE -ne 0) { throw '安装依赖失败' }
& $pythonExe -m unittest -v test_flasher
if ($LASTEXITCODE -ne 0) { throw '测试失败' }
& $pythonExe -m PyInstaller --noconfirm --clean --onefile --windowed --name 'ESP32烧录工具' --collect-all esptool --distpath . --workpath build esp32_flasher.py
if ($LASTEXITCODE -ne 0) { throw '打包失败' }
