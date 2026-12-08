@echo off
setlocal enabledelayedexpansion

echo ========================================================
echo  SlateSmartComp VST3 Builder - Windows 10 (Ableton Live 10)
echo ========================================================

where cmake >nul 2>nul
if %ERRORLEVEL% NEQ 0 (
    echo [ERROR] CMake not found in PATH. Install CMake 3.22+ first.
    exit /b 1
)

if not exist build mkdir build

cmake -B build -G "Visual Studio 17 2022" -A x64
if %ERRORLEVEL% NEQ 0 (
    echo [ERROR] CMake configure failed. Ensure Visual Studio 2022 C++ Desktop workload is installed.
    exit /b 1
)

cmake --build build --config Release --target SlateSmartComp_VST3 --parallel
if %ERRORLEVEL% NEQ 0 (
    echo [ERROR] VST3 build failed.
    exit /b 1
)

set "VST3_OUT=build\SlateSmartComp_artefacts\Release\VST3\SlateSmartComp.vst3"
echo.
echo [SUCCESS] Built VST3 bundle at: %VST3_OUT%
echo Copy "%VST3_OUT%" into "C:\Program Files\Common Files\VST3\"
echo Then rescan plug-ins in Ableton Live 10 ^(Preferences ^> Plug-Ins^).
pause
