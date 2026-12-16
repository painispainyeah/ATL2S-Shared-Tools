@echo off
setlocal
cd /d "%~dp0"
where g++ >nul 2>nul
if errorlevel 1 (
    echo MinGW-w64 g++ was not found.
    echo Install MSYS2 UCRT64 and add C:\msys64\ucrt64\bin to PATH.
    echo In the MSYS2 UCRT64 terminal run:
    echo pacman -S --needed mingw-w64-ucrt-x86_64-gcc
    pause
    exit /b 1
)
echo Building A-Shell from the shared desktop source...
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -D_WIN32_WINNT=0x0601 ashell.cpp platform_win32.cpp -lgdi32 -luser32 -o ashell-windows.exe
if errorlevel 1 (
    echo.
    echo Build failed. See compiler errors above.
    pause
    exit /b 1
)
echo Build successful. Starting A-Shell...
start "" "ashell-windows.exe"
endlocal
