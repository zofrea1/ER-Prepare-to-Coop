@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the Elden Ring edition's own items (src\er\coop\itemrows.h; tests\er\items_test.cpp
rem says what it shows). Exit code 0 when all pass.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set OUT=build\er_items_test
if not exist %OUT% mkdir %OUT%
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Isrc\er /Isrc /Ifps-unlock-er\src\common tests\er\items_test.cpp /Fo%OUT%\ /Fe%OUT%\items_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
rem The keys of the INI, of the code that reads them and of README.md must be the same.
set PYEXE=%LOCALAPPDATA%\Programs\Python\Python311\python.exe
if exist "%PYEXE%" (
    "%PYEXE%" tools\ini_keys_er.py --readme
    if errorlevel 1 exit /b 1
)
%OUT%\items_test.exe %*
if errorlevel 1 exit /b 1
rem The watch over our hooks (coophooks) has a test of its own; it is built and run here so that whoever runs the tests runs it.
call tests\er\build_hookwatch_test.bat
