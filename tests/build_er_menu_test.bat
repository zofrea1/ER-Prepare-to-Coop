@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem The Co-op settings page without the game (tools\coopmenu_test: with the friends list and without it), and the activity
rem page's reader (tests\activityweb_test.cpp). Exit code 0: all checks passed.
setlocal
cd /d "%~dp0.."
call tools\coopmenu_test\build.bat
if errorlevel 1 exit /b 1
set OUT=build\er-coopmenu-test
for %%m in (friends nofriends) do (
    if not exist %OUT%\%%m mkdir %OUT%\%%m
    %OUT%\coopmenu_test.exe %OUT%\%%m %%m
    if errorlevel 1 exit /b 1
)
call tests\build_activityweb_test.bat
exit /b %errorlevel%
