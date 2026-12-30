@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of a save that is marked read-only (src\er\coop\savecopy.h) against
rem tests\er\savecopy_test.cpp. Exit code 0 when all pass. Nothing of a game is touched.
setlocal
cd /d "%~dp0..\.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set OUT=build\er_savecopy_test
if not exist %OUT% mkdir %OUT%
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /WX /Isrc\er /D_CRT_SECURE_NO_WARNINGS tests\er\savecopy_test.cpp src\er\coop\savecopy.cpp /Fo%OUT%\ /Fe%OUT%\savecopy_test.exe /link /INCREMENTAL:NO advapi32.lib"
if errorlevel 1 exit /b 1
%OUT%\savecopy_test.exe
