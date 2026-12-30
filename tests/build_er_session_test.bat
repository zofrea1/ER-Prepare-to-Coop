@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the Elden Ring session (src\er\coop\session.cpp; tests\er\session_test.cpp says
rem what it shows and what not). Arguments go to the test. Exit code 0 when all pass.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set OUT=build\er_session_test
if not exist %OUT% mkdir %OUT%
set CF=/nologo /std:c++17 /O2 /MD /EHsc /W4 /WX /utf-8 /Isrc\er /Isrc /Ifps-unlock-er\src\common
cmd /c "call %VCVARS% x64 >nul && cl %CF% /LD tests\er\session_player.cpp src\er\coop\session.cpp /Fo%OUT%\ /Fe%OUT%\session_player.dll /link /INCREMENTAL:NO && cl %CF% tests\er\session_test.cpp /Fo%OUT%\ /Fe%OUT%\session_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
for /l %%i in (0,1,63) do copy /y %OUT%\session_player.dll %OUT%\player%%i.dll >nul
cd %OUT%
.\session_test.exe %*
