@echo off
rem Builds everything in build\ and puts the program, ready to use, into dist\SimpleMarkdownEditor\.
rem Usage: build.cmd [target]   (with a target, only that is built and dist\ stays as it is)
setlocal
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS echo Visual Studio with the C++ tools was not found.& exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
set "MISSING="
if not exist third_party\md4c\entity.c set "MISSING=1"
if not exist third_party\fonts\LICENSE-JetBrainsMono.txt set "MISSING=1"
if defined MISSING echo The libraries are missing. Run: powershell -ExecutionPolicy Bypass -File scripts\get_libraries.ps1& exit /b 1
if not exist build\build.ninja cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
if not "%~1"=="" cmake --build build --target %1& exit /b
cmake --build build || exit /b 1
cmake --install build --prefix dist\SimpleMarkdownEditor
