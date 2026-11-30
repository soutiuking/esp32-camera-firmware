@echo off
setlocal
set "LAB_PYTHON=C:\Users\Lenovo\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe"
if not exist "%LAB_PYTHON%" set "LAB_PYTHON=python"
"%LAB_PYTHON%" "%~dp0lab.py" start
if errorlevel 1 (
    pause
    exit /b 1
)
start "" "http://127.0.0.1:8765"
