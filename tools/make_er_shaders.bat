@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Compiles the Elden Ring overlay's shaders into headers (src\er\shaders\*.h, committed). Only needed after a change to
rem the .hlsl; build_er.bat does not run it.
setlocal
cd /d "%~dp0..\src\er\shaders"
set FXC="C:\Program Files (x86)\Windows Kits\10\bin\10.0.22621.0\x64\fxc.exe"
%FXC% /nologo /O3 /T vs_5_0 /E vs_main /Vn kOverlay12Vs /Fh overlay12_vs.h overlay12.hlsl || exit /b 1
%FXC% /nologo /O3 /T ps_5_0 /E ps_main /Vn kOverlay12Ps /Fh overlay12_ps.h overlay12.hlsl || exit /b 1
