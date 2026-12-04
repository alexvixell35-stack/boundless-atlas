@echo off
rem Builds atlas.asi (32-bit, static CRT) into out\ (or %ATLAS_OUT%). Needs Visual Studio with the x86 C++ tools and Node.
setlocal
set OUT=%~dp0out
if not "%ATLAS_OUT%"=="" set "OUT=%ATLAS_OUT%"
if not exist "%OUT%" mkdir "%OUT%"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio not found & exit /b 1)
rem page-core hash: compiled into atlas.asi and atlas-oop.dll alike, compared by the store's Hello (docs/025 section 3.3)
for /f "usebackq delims=" %%h in (`node "%~dp0pagecore-hash.ts" 2^>nul`) do set "PCH=%%h"
if not defined PCH (echo node pagecore-hash.ts failed & exit /b 1)
rem build commit for the version line: short sha, "+dirty" when tracked files differ from HEAD
set "ATLAS_SHA="
set "ATLAS_DIRTY="
for /f "usebackq delims=" %%c in (`git -C "%~dp0." rev-parse --short^=7 HEAD 2^>nul`) do set "ATLAS_SHA=%%c"
if not defined ATLAS_SHA set "ATLAS_SHA=unknown"
for /f "usebackq delims=" %%d in (`git -C "%~dp0." status --porcelain --untracked-files^=no 2^>nul`) do set "ATLAS_DIRTY=+dirty"
set "ATLAS_SHA=%ATLAS_SHA%%ATLAS_DIRTY%"
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /LD /O2 /MT /W4 /WX /D_CRT_SECURE_NO_WARNINGS /DATLAS_PAGECORE_HASH=%PCH% /DATLAS_COMMIT_ID=%ATLAS_SHA% /Fo"%OUT%\\" /Fe"%OUT%\atlas.asi" atlas.cpp pagedlots.cpp world8192.cpp rings.cpp freeze.cpp rebase.cpp oop.cpp seedsims.cpp physrebuild.cpp terrainpager.cpp paintpager.cpp heightpager.cpp fardesc.cpp longroute.cpp houseboat.cpp multiwindow.cpp /link /DLL kernel32.lib advapi32.lib || exit /b 1
rem log-format manifest next to the asi (tools/log-formats.ts): the build fails when extraction fails, so a log line the queues cannot check never ships silently
node "%~dp0..\..\tools\log-formats.ts" --out "%OUT%\log-formats.json" || (echo log-formats extraction failed & exit /b 1)
echo built %OUT%\atlas.asi (page core %PCH%, commit %ATLAS_SHA%)
