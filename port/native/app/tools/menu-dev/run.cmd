@echo off
rem SPDX-License-Identifier: MPL-2.0
rem This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
rem distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
rem run.cmd: this build's start line. "Start Piconet menu demo.cmd" (two folders up) opens the newest build's.
rem The program, its DLLs, fonts, bundle and race.win are this folder's. Your files are in the folder two up,
rem one copy for every build: data\ (settings, machines, replays ...), menu-tune.txt and last-run.txt.
rem The graphics cache is there too (the folder aur-name.txt names): builds with the same graphics runtime share it.
setlocal
set "B=%~dp0"
for %%r in ("%~dp0..\..") do set "ROOT=%%~fr"
cd /d "%ROOT%"
set "AUR=aur"
if exist "%B%aur-name.txt" set /p AUR=<"%B%aur-name.txt"
if not exist "%ROOT%\%AUR%" mkdir "%ROOT%\%AUR%"
set "MENU_TUNE=%ROOT%\menu-tune.txt"
set "SERVER_ARG=--lobby wss://piconet-test-coordinator.fly.dev/ws"
set "SERVER_WORD=Test Server"
if defined PICONET_SERVER set "SERVER_ARG=--lobby %PICONET_SERVER%"
if defined PICONET_SERVER set "SERVER_WORD=%PICONET_SERVER%"
if "%PICONET_NO_LOBBY%"=="1" set "SERVER_ARG="
if "%PICONET_NO_LOBBY%"=="1" set "SERVER_WORD=none"
echo Piconet menu demo is running (full screen on the primary monitor). Quit with Alt+F4.
echo Online: %SERVER_WORD%
echo The program's log is last-run.txt in this folder (the three starts before it: last-run-prev.txt, -prev2, -prev3).
rem The logs of the starts before are kept too, so a report about an earlier start (the first start of a new build) still
rem has its log: last-run.txt becomes last-run-prev.txt, that one -prev2, that one -prev3 (the oldest goes).
if exist "%ROOT%\last-run-prev2.txt" move /y "%ROOT%\last-run-prev2.txt" "%ROOT%\last-run-prev3.txt" > nul 2>&1
if exist "%ROOT%\last-run-prev.txt" move /y "%ROOT%\last-run-prev.txt" "%ROOT%\last-run-prev2.txt" > nul 2>&1
if exist "%ROOT%\last-run.txt" move /y "%ROOT%\last-run.txt" "%ROOT%\last-run-prev.txt" > nul 2>&1
"%B%piconet-native.exe" --disc-default "D:/FZero/F-Zero GX (USA).iso" --race-from "%B%race.win" --demo --menu "%B%fonts" --bundle "%B%bundle" --data "%ROOT%\data" --show --frames 1000000000 --aurora "%B%aurora-present.dll" --aurora-data "%ROOT%\%AUR%" %SERVER_ARG% %* > "%ROOT%\last-run.txt" 2>&1
set "RC=%errorlevel%"
rem The end in the log too, whoever ended the program: an end it cannot write itself (stopped from outside, a library
rem that ended the process) still leaves a line. -1 is Stop-Process's (a script's or a tool's kill by PID).
set "WHY="
if "%RC%"=="-1" set "WHY=: stopped from outside (a kill by another program)"
>> "%ROOT%\last-run.txt" echo run.cmd: the program ended with exit code %RC%%WHY%
if not "%RC%"=="0" (
  echo The program stopped with an error. The end of last-run.txt says why.
  pause
)
exit /b %RC%
