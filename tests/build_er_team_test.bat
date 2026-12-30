@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the Elden Ring edition's team logic (src\er\coop\teamlogic.cpp, bossrooms.cpp).
rem Exit code 0 when all pass. Arguments go to the test (tests\er_team_test.cpp).
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
if not exist build\er_team_test mkdir build\er_team_test
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /WX tests\er_team_test.cpp src\er\coop\teamlogic.cpp src\er\coop\bossrooms.cpp /Fobuild\er_team_test\ /Febuild\er_team_test\er_team_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
build\er_team_test\er_team_test.exe %*
