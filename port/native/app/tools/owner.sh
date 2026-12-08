#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# owner.sh: says when a game of the owner's runs: moderngekko-run.exe or Dolphin.exe from %LOCALAPPDATA%\Piconet.Launcher,
# C:\Piconet, D:\Piconet*, or a folder handed to the owner (D:\FZero\<name>-try<n>, D:\FZero\v06x-*), or
# piconet-native.exe (the native menu demo) from a -try<n> folder or anywhere in D:\FZero\menu-dev\ (its builds are in
# builds\TIME-COMMIT\ since 2026-11-17; agents' copies such as menu-dev-check or menu-dev-next don't count).
# Read-only process query; nothing is ever stopped.
#   exit 0: go on (since 2026-11-14 the owner's game is not a stop: "you shouldn't care if my game is open"; a running
#           one is only noted on stdout). Hidden, muted, no focus, no GC adapter, never the mouse or keys still hold.
#   exit 2: the check itself could not be made (callers stop).
# The repo's copy of the session scratchpad's rr/owner.sh (rebuilt 2026-11-13, piconet-native 2026-11-14), moved here
# 2026-11-16 (native/landpipe) so that land.sh and wincheck.sh no longer depend on a folder that is deleted.
# Since 2026-11-17 (native/buildsdir) nothing waits on this, land.sh included: every landing is a new folder in
# menu-dev\builds and no file of a running build is touched. The note only tells whoever reads it that the owner plays.
out=$(timeout 60 powershell.exe -NoProfile -Command "Get-CimInstance Win32_Process | Where-Object { \$_.Name -eq 'moderngekko-run.exe' -or \$_.Name -eq 'Dolphin.exe' -or \$_.Name -eq 'piconet-native.exe' } | Where-Object { \$_.CommandLine -notlike '*--crash-dump*' } | ForEach-Object { \"\$(\$_.ProcessId) \$(\$_.ExecutablePath)\" }; 'checked'" 2>/dev/null | tr -d '\r')
case "$out" in *checked*) ;; *) echo "owner check failed: no answer from PowerShell"; exit 2;; esac
g=$(echo "$out" | grep -v '^checked$' | grep -i -E 'AppData\\Local\\Piconet\.Launcher| C:\\Piconet| D:\\Piconet|-try[0-9]+\\|\\v06[0-9]-|\\FZero\\menu-dev\\')
[ -z "$g" ] || echo "note: the owner's game runs (not a stop since 2026-11-14): $g"
exit 0
