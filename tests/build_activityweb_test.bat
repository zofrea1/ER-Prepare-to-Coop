@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of src\shared\activityweb.h (tests\activityweb_test.cpp). An argument, "er" or "ds3",
rem also reads that page's file over the network. Exit code 0 when all pass.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
if not exist build\activityweb_test mkdir build\activityweb_test
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /WX tests\activityweb_test.cpp /Fobuild\activityweb_test\ /Febuild\activityweb_test\activityweb_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
build\activityweb_test\activityweb_test.exe %1
exit /b %errorlevel%
