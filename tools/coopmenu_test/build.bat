@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds build\er-coopmenu-test\coopmenu_test.exe (see coopmenu_test.cpp). Not a part of any release.
setlocal
cd /d "%~dp0..\.."
set OUT=build\er-coopmenu-test
if not exist %OUT% mkdir %OUT%
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
cmd /c "call %VCVARS% x64 >nul && cl /nologo /O2 /MT /EHsc /W4 /std:c++17 /D_CRT_SECURE_NO_WARNINGS /Isrc\er /Ifps-unlock-er\src\er /Ifps-unlock-er\src\common tools\coopmenu_test\coopmenu_test.cpp src\er\coop\coopmenu.cpp src\er\coop\teamlogic.cpp fps-unlock-er\src\er\settings.cpp fps-unlock-er\src\common\settingspage.cpp fps-unlock-er\src\common\lang.cpp fps-unlock-er\src\common\lang_data.cpp fps-unlock-er\src\common\log.cpp src\coop_lang_data.cpp src\er\coop_lang_er.cpp /Fo%OUT%\ /Fe%OUT%\coopmenu_test.exe /link user32.lib gdi32.lib"
exit /b %errorlevel%
