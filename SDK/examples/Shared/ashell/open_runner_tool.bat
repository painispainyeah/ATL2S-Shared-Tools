@echo off
setlocal
cd /d "%~dp0"
where py >nul 2>nul
if not errorlevel 1 (
    py -3 runner_tool.py
    exit /b %errorlevel%
)
where python >nul 2>nul
if not errorlevel 1 (
    python runner_tool.py
    exit /b %errorlevel%
)
echo Python 3 was not found on PATH.
pause
exit /b 1
