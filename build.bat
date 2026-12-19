@echo off
chcp 65001 >nul
title Yoizentra - build
setlocal
cd /d "%~dp0"

set "PRESET=release"
if /i "%~1"=="debug" set "PRESET=debug"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :novs
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto :novs

call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || goto :err

echo   Building Yoizentra (%PRESET%)...
cmake --preset %PRESET% >nul || goto :err
cmake --build --preset %PRESET% || goto :err

if /i "%PRESET%"=="release" (
    copy /y "build\release\Yoizentra.exe" "Yoizentra.exe" >nul || goto :err
    echo.
    echo   Done: "Yoizentra.exe" is next to this file.
)
if /i "%~1"=="test" (
    "build\release\yoizentra_tests.exe" || goto :err
)
exit /b 0

:novs
echo   [!] Visual Studio Build Tools with "Desktop development with C++" not found.
echo       Install them:  winget install Microsoft.VisualStudio.BuildTools
pause
exit /b 1

:err
echo   [!] Build failed - see the messages above.
if not "%YOIZENTRA_NOPAUSE%"=="1" pause
exit /b 1
