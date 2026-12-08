@echo off
rem SPDX-License-Identifier: MPL-2.0
rem This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
rem distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
rem Piconet menu demo (dev): the native program, the start menu over the demo race.
rem Full screen on the primary monitor, sound on, controllers on. Quit with Alt+F4.
rem Online pages: the Piconet test server. set PICONET_SERVER=ws://HOST:PORT/ws first for another server,
rem or set PICONET_NO_LOBBY=1 for none (then Online shows "No server").
rem
rem Each build has a folder of its own in builds\ (named by its date, time and commit); this file opens the newest
rem one that is complete. Your files (data\, menu-tune.txt, last-run.txt) stay in this folder, one copy for every build.
rem (set PICONET_START_SHOW=1 first: only says which build it would open.)
setlocal
set "ROOT=%~dp0"
set "BUILD="
for /f "delims=" %%d in ('dir /b /ad /o-n "%ROOT%builds" 2^>nul') do if not defined BUILD if exist "%ROOT%builds\%%d\complete" if exist "%ROOT%builds\%%d\run.cmd" set "BUILD=%ROOT%builds\%%d"
if defined PICONET_START_SHOW goto show
if defined BUILD goto run
if exist "%ROOT%piconet-native.exe" goto flat
echo No build of the program was found in "%ROOT%builds".
pause
exit /b 1

:show
if defined BUILD echo build: %BUILD%
if not defined BUILD if exist "%ROOT%piconet-native.exe" echo build: %ROOT% (the program beside this file)
if not defined BUILD if not exist "%ROOT%piconet-native.exe" echo build: none
exit /b 0

:run
rem (the build's own start line takes over here; nothing below this line is read again)
"%BUILD%\run.cmd" %*
exit /b 1

:flat
rem The folder as it was before builds\: the program beside this file.
cd /d "%ROOT%"
if not exist aur mkdir aur
set "SERVER_ARG=--lobby wss://piconet-test-coordinator.fly.dev/ws"
set "SERVER_WORD=Test Server"
if defined PICONET_SERVER set "SERVER_ARG=--lobby %PICONET_SERVER%"
if defined PICONET_SERVER set "SERVER_WORD=%PICONET_SERVER%"
if "%PICONET_NO_LOBBY%"=="1" set "SERVER_ARG="
if "%PICONET_NO_LOBBY%"=="1" set "SERVER_WORD=none"
echo Piconet menu demo is running (full screen on the primary monitor). Quit with Alt+F4.
echo Online: %SERVER_WORD%
echo The program's log is last-run.txt in this folder.
piconet-native.exe --disc-default "D:/FZero/F-Zero GX (USA).iso" --race-from race.win --demo --menu fonts --bundle bundle --data data --show --frames 1000000000 --aurora "%~dp0aurora-present.dll" --aurora-data aur %SERVER_ARG% %* > last-run.txt 2>&1
set "RC=%errorlevel%"
if not "%RC%"=="0" (
  echo The program stopped with an error. The end of last-run.txt says why.
  pause
)
exit /b %RC%
