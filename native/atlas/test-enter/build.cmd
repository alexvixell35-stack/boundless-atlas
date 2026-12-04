@echo off
rem Builds and runs the entered-lots core self-check (docs/036 section 13, G-695) (x86, like atlas.asi) into out\. Needs Visual Studio with the x86 C++ tools.
rem ENTER_CORE = the folder whose entercore.h is tested (tools/selftest/enter/run.ts: one folder per mutant); default: native\atlas.
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
set "CORE=%~dp0.."
if not "%ENTER_CORE%"=="" set "CORE=%ENTER_CORE%"
cl /nologo /O2 /MT /W4 /WX /EHa /D_CRT_SECURE_NO_WARNINGS /I"%CORE%" /Fo"out\\" /Fe"out\enter.exe" enter.cpp || exit /b 1
out\enter.exe
