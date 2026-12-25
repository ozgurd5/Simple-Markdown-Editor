@echo off
rem Builds the program and packs it into dist\SimpleMarkdownEditor-<version>-setup.exe. Needs Inno Setup 7: https://jrsoftware.org
setlocal
cd /d "%~dp0.."
call .\build.cmd || exit /b 1
for %%d in ("third_party\innosetup" "%LocalAppData%\Programs\Inno Setup 7" "%ProgramFiles%\Inno Setup 7" "%ProgramFiles(x86)%\Inno Setup 7") do if not defined ISCC if exist "%%~d\ISCC.exe" set "ISCC=%%~d\ISCC.exe"
if not defined ISCC echo Inno Setup 7 was not found. Get it from https://jrsoftware.org/isdl.php& exit /b 1
"%ISCC%" /Q installer\setup.iss || exit /b 1
echo The installer is in dist\
