@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of Elden Ring's free play vault (src\er\vault.h; tests\er\vault_test.cpp says what it
rem shows). Exit code 0 when all pass.
setlocal
cd /d "%~dp0..\.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set OUT=build\er_vault_test
if not exist %OUT% mkdir %OUT%
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Isrc\er tests\er\vault_test.cpp /Fo%OUT%\ /Fe%OUT%\vault_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
%OUT%\vault_test.exe %*
