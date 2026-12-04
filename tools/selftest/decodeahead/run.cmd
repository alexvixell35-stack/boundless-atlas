@echo off
rem Offline self-check of native/atlas/decodecore.h (decode ahead, docs/022 section 8.8.29 step 7) (x86, as atlas.asi). Needs Visual Studio with the x86 tools.
setlocal
set OUT=%~dp0..\..\..\mods\atlas\out\selftest
if not exist "%OUT%" mkdir "%OUT%"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /O2 /MT /W4 /WX /EHsc /D_CRT_SECURE_NO_WARNINGS /Fo"%OUT%\\" /Fe"%OUT%\decodeahead-test.exe" decodeahead-test.cpp /link kernel32.lib >"%OUT%\decodeahead-build.log" || (type "%OUT%\decodeahead-build.log" & exit /b 1)
"%OUT%\decodeahead-test.exe"
