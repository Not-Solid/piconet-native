#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# signal-check-linux.sh PROGDIR [SIGNAL ...]: a Linux program folder's end on a signal (app_window_sdl.c
# app_window_signals): for each SIGNAL (default TERM INT HUP) a player's start of PROGDIR/piconet-native in xwrap91's own
# Xvfb on lavapipe (never the desktop), muted, no lobby, throwaway folders in a new temporary folder; once its log says
# the session started the signal goes to exactly the PID started; it must end within 20 s with exit code 0, its log
# saying "closed (SIGNAME: ..." and "the end: every handler has run". Prints one line a signal and "signal-check: PASS"
# (exit 0), else FAIL and the logs' folder (exit 1). One game at a time, under the house locks, at most 100 s a signal.
# DISC: the extracted game (default the release's).
set -uo pipefail
P=$(cd "${1:?PROGDIR}" && pwd); shift
[ $# -gt 0 ] || set -- TERM INT HUP
X=${XWRAP:-$HOME/projects/deck-linux-work/tools/xwrap91.sh}
DISC=${DISC:-/mnt/d/FZero/release-060/work/extracted/GFZE01}
T=$(mktemp -d); fail=0
for S in "$@"; do
  O=$T/$S; mkdir -p "$O/docs" "$O/local/config/piconet" "$O/home" "$O/tmp"
  printf '{\n  "discPath": "%s"\n}\n' "$DISC" > "$O/local/config/piconet/settings.json"
  XWRAP_DPY=${XWRAP_DPY:-94} timeout -k 5 100 flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock \
    "$X" bash -c 'O=$1; S=$2; P=$3
      env --default-signal=INT --default-signal=HUP SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 PICONET_NO_LOBBY=1 \
        PICONET_DOCUMENTS=$O/docs PICONET_LOCALAPPDATA=$O/local HOME=$O/home TMPDIR=$O/tmp \
        XDG_CONFIG_HOME=$O/home/.config XDG_CACHE_HOME=$O/home/.cache XDG_DATA_HOME=$O/home/.local \
        "$P/piconet-native" --mute --log --frames 6000 > "$O/run.txt" 2>&1 < /dev/null &
      pid=$!; n=0
      until grep -q "app: the session starts" "$O/run.txt" || ! kill -0 $pid 2>/dev/null || [ $n -ge 300 ]; do sleep 0.2; n=$((n+1)); done
      sleep 2; t0=$(date +%s.%N); kill -$S $pid; ( sleep 20; kill -KILL $pid 2>/dev/null ) & k=$!
      wait $pid; rc=$?; kill $k 2>/dev/null
      echo "$rc $(echo "$(date +%s.%N) - $t0" | bc)" > "$O/result.txt"' sh "$O" "$S" "$P"
  read -r rc secs < "$O/result.txt" 2>/dev/null || rc=none
  if [ "$rc" = 0 ] && grep -q "closed (SIG$S: " "$O/run.txt" && grep -q "the end: every handler has run" "$O/run.txt"; then
    echo "signal-check: SIG$S: ended in $secs s, exit 0: $(grep -o "window: frame [0-9]*: closed (SIG$S[^)]*)" "$O/run.txt")"
  else echo "signal-check: SIG$S: FAIL (exit ${rc:-none}; log $O/run.txt)"; fail=1; fi
done
[ $fail = 0 ] && { echo "signal-check: PASS ($# signals; logs in $T)"; exit 0; }
echo "signal-check: FAIL (logs in $T)"; exit 1
