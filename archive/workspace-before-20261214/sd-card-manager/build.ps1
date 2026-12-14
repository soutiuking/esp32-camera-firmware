$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$managerPython = Join-Path $PSScriptRoot '..\.venv\Scripts\python.exe'
& $managerPython -m unittest -v test_card_core
if ($LASTEXITCODE -ne 0) { throw '文件读写测试失败' }
& $managerPython -m PyInstaller --noconfirm --clean --onefile --windowed --name 'SD卡图片管理工具' --distpath . --workpath build card_manager.py
if ($LASTEXITCODE -ne 0) { throw 'EXE打包失败' }
