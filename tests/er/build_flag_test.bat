@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline tests of Elden Ring's world: how a change of a flag travels between several players
rem (flagsync_test.cpp), the one function that writes another game's flag into this one (flagstore_test.cpp, with a flag
rem manager of our own in the game's layout), that a look into our own world from a visit changes nothing that another thread stands
rem on (flagtree_test.cpp), both together between three games with the hooks in (flagwire_test.cpp), that
rem an ending or the next journey begins for nobody but the player whose world it is (ending_test.cpp), what a guest's own
rem world keeps of a visit (home_test.cpp: the rules; homewire_test.cpp: with the hooks in), what a guest's scripts are told
rem (ownworld_test.cpp), that nobody is paid for what was done before they came (rewards_test.cpp), which waits of the
rem scripts let the friends past (waits_test.cpp), the way into the Evergaols (rings_test.cpp, ringway_test.cpp), from when on
rem a boss is fought (fightstart_test.cpp), a number that would miss what a friend did, and the rewards that go by it (counts_test.cpp), the fights that begin at a sign
rem (signfight_test.cpp), the guests' talks (talkrules_test.cpp), what a friend hears of them (talk_test.cpp), that a gift to one player
rem goes to all of them, once (gifts_test.cpp, handout_test.cpp), what falls where somebody dies for good (leavings_test.cpp),
rem the graces that a teammate lights (gracelit_test.cpp), that a guest passes time for everybody (passtime_test.cpp), the key things that earlier builds lost on a visit (lostkeys_test.cpp), and the two numbers that some took home the wrong
rem way round (gurranq_test.cpp). Exit code 0 when all pass. FLAG_PART=1, 2 or 3 in the environment: only that part, in a folder of its own (all may run at once).
rem 2 has the tests with flagwire_player.dll.
rem A test that crashes ends with a negative number, which "if errorlevel 1" would let pass.
setlocal
cd /d "%~dp0..\.."
rem Another game's flag is written in one place only: nobody else names the game's function for it (taken.cpp: only as
rem what two of the game's calls lead to, for this player's own marks).
findstr /s /m /c:"kSetEventFlag" src\er\*.cpp src\er\*.h | findstr /v /i "flagstore.cpp taken.cpp testcmd.cpp" >nul
if not errorlevel 1 (
    echo FAILED: the game's SetEventFlag is used outside flagstore.cpp and the test commands:
    findstr /s /m /c:"kSetEventFlag" src\er\*.cpp src\er\*.h
    exit /b 1
)
rem And what goes into a guest's own world goes through one place, called by one file.
findstr /s /m /c:"write_home(" /c:"set_grace(" src\er\*.cpp | findstr /v /i "flagstore.cpp takehome.cpp" >nul
if not errorlevel 1 (
    echo FAILED: flagstore's write_home or set_grace is used outside takehome.cpp
    exit /b 1
)
rem Where our player was is forgotten at a load: deaths.cpp has the hook, which no test here runs.
findstr /c:"= coop::flagstore::forget_own_place()" src\er\coop\deaths.cpp >nul
if errorlevel 1 (
    echo FAILED: deaths.cpp no longer forgets at a load where our player was
    exit /b 1
)
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set OUT=build\flag_test%FLAG_PART%
if not exist %OUT% mkdir %OUT%
call %VCVARS% x64 >nul
set CC=cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /WX
if "%FLAG_PART%"=="2" goto second
if "%FLAG_PART%"=="3" goto third
rem ("cannot find the batch label": cmd reads on from the goto in pieces of 512 bytes, and in a file without CRs it misses a label
rem that lies across the end of one. Some letters more or less in this comment mend it.)
%CC% tests\er\flagsync_test.cpp src\er\coop\flagsync.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\flagsync_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\flagsync_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\flagstore_test.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\flagstore_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\flagstore_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\flagtree_test.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\flagtree_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\flagtree_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\ownworld_test.cpp src\er\coop\eventlists.cpp src\er\coop\rings.cpp /Fo%OUT%\ /Fe%OUT%\ownworld_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\ownworld_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\rings_test.cpp src\er\coop\rings.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\rings_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\rings_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\ringway_test.cpp src\er\coop\rings.cpp src\er\coop\teamlogic.cpp /Fo%OUT%\ /Fe%OUT%\ringway_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\ringway_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\fightstart_test.cpp src\er\coop\fightstart.cpp src\er\coop\fightplace.cpp src\er\coop\bossrooms.cpp src\er\coop\teamlogic.cpp /Fo%OUT%\ /Fe%OUT%\fightstart_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\fightstart_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\counts_test.cpp /Fo%OUT%\ /Fe%OUT%\counts_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\counts_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\rewards_test.cpp src\er\coop\pastdeeds.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\rewards_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\rewards_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\gifts_test.cpp src\er\coop\gifts.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\gifts_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\gifts_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\handout_test.cpp src\er\coop\gifts.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\handout_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\handout_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\leavings_test.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\leavings_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\leavings_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\lostkeys_test.cpp src\er\coop\gifts.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\lostkeys_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\lostkeys_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\gracelit_test.cpp src\er\coop\homegraces.cpp /Fo%OUT%\ /Fe%OUT%\gracelit_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\gracelit_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\passtime_test.cpp src\er\coop\teamlogic.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\passtime_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\passtime_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\gurranq_test.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\gurranq_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\gurranq_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\waits_test.cpp src\er\coop\waitrules.cpp src\er\coop\rings.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\waits_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\waits_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\talkrules_test.cpp src\er\coop\talkrules.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\talkrules_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\talkrules_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% /DFPSU_DIAGNOSTICS=1 /Ifps-unlock-er\src\common tests\er\talk_test.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\talk_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\talk_test.exe %*
if %errorlevel% neq 0 exit /b 1
if "%FLAG_PART%"=="1" exit /b 0
:third
%CC% tests\er\signfight_test.cpp /Fo%OUT%\ /Fe%OUT%\signfight_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\signfight_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\home_test.cpp src\er\coop\homerules.cpp src\er\coop\homegraces.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\home_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\home_test.exe
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\homeplay_test.cpp src\er\coop\homerules.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\homeplay_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
rem The visits of the port's workspace (quests/deeds.py writes them), if ER_VISITS names such a file.
%OUT%\homeplay_test.exe "%ER_VISITS%"
if %errorlevel% neq 0 exit /b 1
if "%FLAG_PART%"=="3" exit /b 0
:second
%CC% /LD /DFPSU_DIAGNOSTICS=0 /Ifps-unlock-er\src\common tests\er\flagwire_player.cpp src\er\coop\worldflags.cpp src\er\coop\eventlists.cpp src\er\coop\rings.cpp src\er\coop\flagsync.cpp src\er\coop\flagtable.cpp src\er\coop\taken.cpp src\er\coop\takehome.cpp src\er\coop\talkrules.cpp src\er\coop\homerules.cpp src\er\coop\homegraces.cpp src\er\coop\endings.cpp /Fo%OUT%\ /Fe%OUT%\flagwire_player.dll /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\flagwire_test.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\flagwire_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\flagwire_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\homewire_test.cpp src\er\coop\homerules.cpp src\er\coop\homegraces.cpp src\er\coop\flagtable.cpp /Fo%OUT%\ /Fe%OUT%\homewire_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\homewire_test.exe %*
if %errorlevel% neq 0 exit /b 1
%CC% tests\er\ending_test.cpp src\er\coop\flagtable.cpp src\er\coop\eventlists.cpp /Fo%OUT%\ /Fe%OUT%\ending_test.exe /link /INCREMENTAL:NO
if %errorlevel% neq 0 exit /b 1
%OUT%\ending_test.exe %*
