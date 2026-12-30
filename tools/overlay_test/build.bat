@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds build\er-overlay-test\overlay_test.exe (see overlay_test.cpp). Not a part of any release.
setlocal
cd /d "%~dp0..\.."
set OUT=build\er-overlay-test
if not exist %OUT% mkdir %OUT%
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
cmd /c "call %VCVARS% x64 >nul && cl /nologo /O2 /MT /EHsc /W4 /std:c++17 /D_CRT_SECURE_NO_WARNINGS /Isrc\er /Ifps-unlock-er\src\er /Ifps-unlock-er\src\common tools\overlay_test\overlay_test.cpp fps-unlock-er\src\er\overlay12.cpp /Fo%OUT%\ /Fe%OUT%\overlay_test.exe /link d3d12.lib dxgi.lib user32.lib"
exit /b %errorlevel%
