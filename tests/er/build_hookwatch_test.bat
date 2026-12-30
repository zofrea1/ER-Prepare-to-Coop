@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the watch over our hooks (fps-unlock-er\src\er\core\hookwatch.cpp) against
rem tests\er\hookwatch_test.cpp, with the hook toolkit itself. Exit code 0 when all pass. Nothing of a game is touched.
setlocal
cd /d "%~dp0..\.."
set OUT=build\er_hookwatch_test
if not exist %OUT% mkdir %OUT%
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set ZDEF=/DZYDIS_STATIC_BUILD /DZYCORE_STATIC_BUILD
cmd /c "call %VCVARS% x64 >nul && cl /nologo /O2 /MT /W0 %ZDEF% /Ithird_party\zydis /c third_party\zydis\Zydis.c /Fo%OUT%\ && cl /nologo /MP /std:c++latest /O2 /MT /EHsc /W3 %ZDEF% /Isrc\er\coop /Ithird_party\safetyhook /Ithird_party\zydis /c fps-unlock-er\src\er\core\hook.cpp third_party\safetyhook\safetyhook.cpp /Fo%OUT%\ && cl /nologo /std:c++17 /O2 /MT /EHsc /W3 /WX /D_CRT_SECURE_NO_WARNINGS /DPTC_WATCH_HOOKS /Isrc\er /Ifps-unlock-er\src\er /Isrc\er\coop /Ifps-unlock-er\src\common tests\er\hookwatch_test.cpp fps-unlock-er\src\er\core\hookwatch.cpp %OUT%\hook.obj %OUT%\safetyhook.obj %OUT%\Zydis.obj /Fo%OUT%\ /Fe%OUT%\hookwatch_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
%OUT%\hookwatch_test.exe
