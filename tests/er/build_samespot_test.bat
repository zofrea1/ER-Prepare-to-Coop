@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of two and more players on one point (src\er\coop\samespot.h; tests\er\samespot_test.cpp
rem says what it shows). Exit code 0 when all pass.
setlocal
cd /d "%~dp0..\.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set OUT=build\er_samespot_test
if not exist %OUT% mkdir %OUT%
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /WX tests\er\samespot_test.cpp /Fo%OUT%\ /Fe%OUT%\samespot_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
%OUT%\samespot_test.exe %*
