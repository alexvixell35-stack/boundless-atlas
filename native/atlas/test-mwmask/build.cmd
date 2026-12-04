@echo off
rem Builds and runs the multi-window mask core self-check (docs/049 MW-2) (x86, like atlas.asi) into out\. Needs Visual Studio with the x86 C++ tools.
rem   build.cmd              the check on ..\mwmaskcore.h
rem   build.cmd <dir> <tag>  the check on <dir>\mwmaskcore.h into out\mwmask<tag>.exe (a mutant: tools\selftest\mwmask\run.ts)
rem Exit 3 = did not compile, 1 = a check failed.
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 3)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 3
cd /d "%~dp0"
if not exist out mkdir out
set "INC=%~1"
if not defined INC set "INC=.."
cl /nologo /O2 /MT /W4 /WX /EHa /D_CRT_SECURE_NO_WARNINGS /I"%INC%" /Fo"out\\" /Fe"out\mwmask%~2.exe" mwmask.cpp >out\cl%~2.log 2>&1 || (type out\cl%~2.log & exit /b 3)
out\mwmask%~2.exe
