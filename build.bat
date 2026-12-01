@echo off
setlocal
cd /d "%~dp0"

where windres >nul 2>nul
if errorlevel 1 (
    echo error: windres not found in PATH. Install MinGW-w64 and add its bin directory to PATH.
    exit /b 1
)
where g++ >nul 2>nul
if errorlevel 1 (
    echo error: g++ not found in PATH. Install MinGW-w64 and add its bin directory to PATH.
    exit /b 1
)

if not exist build mkdir build
if not exist dist mkdir dist

echo Compiling resources...
windres -I src -O coff app.rc build\app.res.o
if errorlevel 1 exit /b 1

echo Compiling Windows executable...
g++ -std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -finput-charset=UTF-8 -Isrc -mwindows ^
    src\main.cpp src\config.cpp src\renderer.cpp build\app.res.o ^
    -o dist\Crosshair.exe -static -static-libgcc -static-libstdc++ -Wl,--gc-sections ^
    -lcomctl32 -lcomdlg32 -lmsimg32 -lshell32 -luser32 -lgdi32
if errorlevel 1 exit /b 1

echo Built: %CD%\dist\Crosshair.exe
dir dist\Crosshair.exe
