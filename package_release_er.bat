@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Makes the Elden Ring edition's download, Prepare-to-Coop-v<version>-ER.zip. The update note (src\er\coop\updates.h)
rem looks for a file of this name on the releases' page.
rem   package_release_er.bat            into build\release
rem   package_release_er.bat <folder>   into that folder
rem It runs "build_er.bat release" first, so the zip always holds a release build of this tree: no remote control, no
rem hidden test keys, an INI without [Diagnostics]. That build then lies in build\er: run build_er.bat again before a test
rem (a release build does not swallow a test's achievements).
rem The zip holds PrepareToCoop-ER.exe, the folder PrepareToCoop (the DLL and its INI), README.md,
rem NOTICE.md, the license, and those of what the DLL has built in (NOTICE.md). tools\package_er.py writes
rem the zip and checks it; one that fails is deleted. The version is src\er\er_version.h's.
setlocal
cd /d "%~dp0"
set PSModulePath=
set VERSION=
for /f "tokens=3 delims= " %%v in ('findstr /c:"#define PTC_ER_VERSION" src\er\er_version.h') do set VERSION=%%~v
if "%VERSION%"=="" (
    echo Could not read the version from src\er\er_version.h
    exit /b 1
)
set OUTDIR=build\release
if not "%~1"=="" set OUTDIR=%~1

call "%~dp0build_er.bat" release
if errorlevel 1 exit /b 1

set FILES=build\release\files-er
if exist %FILES% rmdir /s /q %FILES%
mkdir %FILES%\PrepareToCoop
if not exist "%OUTDIR%" mkdir "%OUTDIR%"
call :add build\er\PrepareToCoop-ER.exe PrepareToCoop-ER.exe || exit /b 1
call :add build\er\PrepareToCoop\er_prepare_to_coop.dll PrepareToCoop\er_prepare_to_coop.dll || exit /b 1
call :add build\er\PrepareToCoop\ER-Prepare-to-Coop.ini PrepareToCoop\ER-Prepare-to-Coop.ini || exit /b 1
call :add fps-unlock-er\linux\launch_elden_ring.sh launch_elden_ring.sh || exit /b 1
call :add README.md README.md || exit /b 1
call :add NOTICE.md NOTICE.md || exit /b 1
call :add LICENSE LICENSE.txt || exit /b 1
call :add third_party\fps-unlock\LICENSE FPS-Unlock-LICENSE.txt || exit /b 1
call :add third_party\dearxan\LICENSE-MIT dearxan-LICENSE-MIT.txt || exit /b 1
call :add third_party\dearxan\LICENSE-APACHE dearxan-LICENSE-APACHE.txt || exit /b 1
call :add third_party\dearxan\THIRD-PARTY-ER.txt dearxan-THIRD-PARTY.txt || exit /b 1
call :add third_party\safetyhook\LICENSE SafetyHook-LICENSE.txt || exit /b 1
call :add third_party\zydis\LICENSE Zydis-LICENSE.txt || exit /b 1
call :add third_party\zydis\LICENSE-zycore Zycore-LICENSE.txt || exit /b 1

set ZIP=%OUTDIR%\Prepare-to-Coop-v%VERSION%-ER.zip
if exist "%ZIP%" del /q "%ZIP%"
python -I tools\package_er.py %FILES% "%ZIP%"
if errorlevel 1 exit /b 1
echo Made %ZIP%
exit /b 0

:add
copy /y "%~1" "%FILES%\%~2" >nul
if errorlevel 1 (
    echo Missing: %~1
    exit /b 1
)
exit /b 0
