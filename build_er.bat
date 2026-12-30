@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds Prepare to Co-op Edition for Elden Ring, as it lies in the game's folder, in build\er\:
rem   PrepareToCoop-ER.exe                    the launcher (src\er\launcher.cpp)
rem   PrepareToCoop\er_prepare_to_coop.dll    the DLL it loads into the game (the host and the co-op)
rem   PrepareToCoop\ER-Prepare-to-Coop.ini
rem   build_er.bat               diagnostics build (RemoteControl and the hidden test keys built in; every run's
rem                              achievements are swallowed unless TestNoAchievements = false)
rem   build_er.bat release       without them, and without the swallow: never started by us
rem   build_er.bat releasetest   the release build with the tests' achievement swallow, always on, and nothing else
rem                              changed (PTC_TEST_NO_AWARDS, src\er\coop\achievements.h), in build\er-releasetest\: what
rem                              our own tests start in the place of a release build. Never in a zip.
rem The host is the Elden Ring FPS Unlock, the submodule fps-unlock-er: its sources.txt, compiled with our names, boxes and address
rem table (src\er\product.h, refusal.h, addresses.inc). The co-op's sources are in src\er\sources.txt; a listed file that does
rem not exist yet is compiled from its stub (src\er\coop\stubs\<name>.cpp, src\er\stubs\<name>.cpp). The other editions'
rem builds are separate; from them this build takes src\coop_lang_data.cpp.
rem The address tables (src\er\addresses.inc) are made by tools\er_addresses.py gen; this build only checks that the
rem table is as new as the two addresses.txt and versions\ (their contents' checksum is its first line).
setlocal EnableDelayedExpansion
cd /d "%~dp0"
if not exist fps-unlock-er\sources.txt (
    echo The Elden Ring FPS Unlock is missing. Run: git submodule update --init
    exit /b 1
)
set OUT=build\er
if /i "%~1"=="releasetest" set OUT=build\er-releasetest
set OBJ=%OUT%\obj
for %%d in (%OBJ%\host %OBJ%\coop %OBJ%\hook %OBJ%\launcher %OUT%\PrepareToCoop) do (
    if not exist %%d mkdir %%d
    del /q %%d\*.obj 2>nul
)

set PYEXE=%LOCALAPPDATA%\Programs\Python\Python311\python.exe
if exist "%PYEXE%" (
    "%PYEXE%" tools\er_addresses.py fresh
    if errorlevel 1 goto :failed
    "%PYEXE%" tools\er_checked_sites.py
    if errorlevel 1 goto :failed
    "%PYEXE%" tools\ini_keys_er.py
    if errorlevel 1 goto :failed
    "%PYEXE%" tools\lang_er.py check --brief
    if errorlevel 1 goto :failed
)

set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set DIAG=
set KIND=diagnostics build
if /i "%~1"=="release" set DIAG=/DFPSU_DIAGNOSTICS=0
if /i "%~1"=="release" set KIND=release build
if /i "%~1"=="releasetest" set DIAG=/DFPSU_DIAGNOSTICS=0 /DPTC_TEST_NO_AWARDS=1
if /i "%~1"=="releasetest" set KIND=release build with the test's achievement swallow
rem The INI is the release's in both.
set INIKIND=%~1
if /i "%~1"=="releasetest" set INIKIND=release

rem dearxan's library: pinned, SHA-256 checked, fetched once (tools\fetch_dearxan.ps1).
set PSModulePath=
powershell -NoProfile -ExecutionPolicy Bypass -File tools\fetch_dearxan.ps1 -OutDir build\third_party
if errorlevel 1 exit /b 1
set DEARXAN=build\third_party\dearxan-0.5.8\dearxan.lib

rem The host's sources, and the co-op's with the stubs for what is not ported yet.
set RSP_HOST=%OBJ%\host.rsp
set RSP_COOP=%OBJ%\coop.rsp
> %RSP_HOST% (for /f "usebackq eol=# delims=" %%f in ("fps-unlock-er\sources.txt") do @echo fps-unlock-er\%%f)
type nul > %RSP_COOP%
set STUBS=
set STUB_COUNT=0
for /f "usebackq eol=# delims=" %%f in ("src\er\sources.txt") do (
    if exist "%%f" (
        >> %RSP_COOP% echo %%f
    ) else if exist "%%~dpfstubs\%%~nxf" (
        >> %RSP_COOP% echo %%~dpfstubs\%%~nxf
        set STUBS=!STUBS! %%~nf
        set /a STUB_COUNT+=1
    ) else (
        echo src\er\sources.txt: %%f does not exist and has no stub
        exit /b 1
    )
)

rem The commit this build is made from ("+" when the tree has changes), for the log's first co-op line.
set COMMIT=unknown
for /f %%h in ('git rev-parse --short HEAD 2^>nul') do set COMMIT=%%h
git diff --quiet HEAD -- 2>nul || set COMMIT=%COMMIT%+
rem ... and the branch it was made on (a diagnostics build names it: two test builds are not taken for each other).
set BRANCH=
for /f %%b in ('git branch --show-current 2^>nul') do set BRANCH=%%b
set VERSION=
for /f "tokens=3 delims= " %%v in ('findstr /c:"#define PTC_ER_VERSION" src\er\er_version.h') do set VERSION=%%~v
if "%VERSION%"=="" (
    echo Could not read the version from src\er\er_version.h
    exit /b 1
)
> %OBJ%\ptc_build.h echo #define PTC_COMMIT "%COMMIT%"
>> %OBJ%\ptc_build.h echo #define PTC_BRANCH "%BRANCH%"
>> %OBJ%\ptc_build.h echo #define PTC_VERSION_NUMS %VERSION:.=,%,0

set CFLAGS=/nologo /D_CRT_SECURE_NO_WARNINGS /O2 /MT /EHsc /W3 %DIAG%
rem A diagnostics build knows which of its hooks have run (fps-unlock-er\src\er\core\hookwatch.h; command coophooks).
set WATCH=/DPTC_WATCH_HOOKS /FIcore\hookwatch.h
if not "%DIAG%"=="" set WATCH=
set ZDEF=/DZYDIS_STATIC_BUILD /DZYCORE_STATIC_BUILD
rem The include order: src\er ahead of src (config.h, title.h, product.h), then the FPS Unlock's.
set INC=/Isrc\er /Isrc /I%OBJ% /Ifps-unlock-er\src\er /Ifps-unlock-er\src\common /Ithird_party\dearxan\include
rem 1. the host; 2. the co-op; 3. the hook toolkit and SafetyHook (C++23) and Zydis (C); then one link.
cmd /c "call %VCVARS% x64 >nul && rc /nologo /Isrc\er /I%OBJ% /fo %OBJ%\coop.res src\er\coop.rc && cl %CFLAGS% %WATCH% /MP /std:c++17 /c %INC% @%RSP_HOST% /Fo%OBJ%\host\ && cl %CFLAGS% %WATCH% /MP /std:c++17 /c %INC% @%RSP_COOP% /Fo%OBJ%\coop\ && cl %CFLAGS% /MP /std:c++latest /c %ZDEF% /Ifps-unlock-er\src\er /Ithird_party\safetyhook /Ithird_party\zydis fps-unlock-er\src\er\core\hook.cpp third_party\safetyhook\safetyhook.cpp /Fo%OBJ%\hook\ && cl /nologo /O2 /MT /W0 /c %ZDEF% /Ithird_party\zydis third_party\zydis\Zydis.c /Fo%OBJ%\hook\ && link /nologo /DLL /OPT:REF /INCREMENTAL:NO /OUT:%OUT%\PrepareToCoop\er_prepare_to_coop.dll /MAP:%OUT%\er_prepare_to_coop.map %OBJ%\host\*.obj %OBJ%\coop\*.obj %OBJ%\hook\*.obj %OBJ%\coop.res %DEARXAN% kernel32.lib user32.lib gdi32.lib advapi32.lib shell32.lib ole32.lib ntdll.lib dbghelp.lib userenv.lib ws2_32.lib winhttp.lib wtsapi32.lib && rc /nologo /Isrc\er /I%OBJ% /fo %OBJ%\launcher.res src\er\launcher.rc && cl %CFLAGS% /std:c++17 %INC% fps-unlock-er\src\er\launcher.cpp fps-unlock-er\src\er\core\eac.cpp /Fo%OBJ%\launcher\ /Fe%OUT%\PrepareToCoop-ER.exe /link /SUBSYSTEM:WINDOWS /INCREMENTAL:NO %OBJ%\launcher.res kernel32.lib user32.lib advapi32.lib shell32.lib"
if errorlevel 1 exit /b 1

powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_ini_er.ps1 -Out %OUT%\PrepareToCoop\ER-Prepare-to-Coop.ini %INIKIND%
if errorlevel 1 exit /b 1

echo Built %OUT%\PrepareToCoop-ER.exe, PrepareToCoop\er_prepare_to_coop.dll and its INI (%KIND%, commit %COMMIT%)
if %STUB_COUNT% gtr 0 echo Stubs (%STUB_COUNT%, not ported yet):%STUBS%
exit /b 0

rem (An "exit /b 1" inside a block in brackets is lost when cmd /c starts this file without "call": the caller read 0.)
:failed
exit /b 1
