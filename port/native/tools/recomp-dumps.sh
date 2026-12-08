#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# recomp-dumps.sh NAME REPLAY DUMP_STEP STATES_FROM STATES_TO: the recomp's side of the side-by-side comparison.
# One playback of REPLAY on a built recomp (the gates' replay-check.sh, unchanged), with the core's own test
# instruments in its launch file (protocol/formats.md 2, fzgx::Debug):
#   debug.trace       {run}\trace.csv: a line for every checksum kept (step, kind, checksum, race clock)
#   debug.traceStates [STATES_FROM, STATES_TO]: {run}\trace.csv.states, the machines' blocks and progress records
#                     after each of those steps
#   debug.dump        {run}\snap-before-K<kind>.ram/.l1/.win: the whole memory, the locked cache and the data window
#                     just before step DUMP_STEP runs (the arena's snapshot), and -after- just after it
# Out: <work>/port/runs/NAME-1. Headless, muted, hidden (RECOMP_NO_SHOW=1, windowNoActivate), no GameCube adapter,
# under game240.lock shared, after the owner check and the guard, with focusguard.ps1 and watch.ps1 beside it;
# the playback is cut at MAXS seconds (default 178).
# Settings (environment): W the work folder (default the 0.6.5 release's), G the gates tree, IMG the build
# (v065b: the released 0.6.5 parts), MACHINE recomp-kit's machine file for IMG, OWNER the owner check,
# GUARDS the folder of waitgame.sh / focusguard.ps1 / watch.ps1, LOGS a folder for this script's own logs.
set -uo pipefail
W=${W:-/mnt/d/FZero/release-060/work}
G=${G:-$HOME/projects/release-065/piconet-runner/port/gates}
IMG=${IMG:-v065b}
MACHINE=${MACHINE:?the machine file for IMG (recomp-kit)}
OWNER=${OWNER:?the owner check script (exit 0: the owner is not playing)}
GUARDS=${GUARDS:-/mnt/d/FZero/tools/guards}; GUARDS_WIN=$(wslpath -w "$GUARDS")
LOGS=${LOGS:-$W/scratch/native-sim}; mkdir -p "$LOGS"; LOGS_WIN=$(wslpath -w "$LOGS")
name=${1:?NAME}; replay=${2:?REPLAY}; dump=${3:?DUMP_STEP}; from=${4:?STATES_FROM}; to=${5:?STATES_TO}
if [ -z "${GAME240_LOCKED:-}" ]; then GAME240_LOCKED=1 exec flock -s "$HOME/projects/mode-notes/game240.lock" bash "$0" "$@"; fi
[ -f "$LOGS/STOP" ] && { echo "NOT RUN $name: STOP ($(cat "$LOGS/STOP"))"; exit 3; }
bash "$OWNER" || { echo "NOT RUN $name: the owner is playing"; exit 99; }
bash "$GUARDS/waitgame.sh" > "$LOGS/guard-$name.txt" 2>&1 || { echo "NOT RUN $name: guard: $(tail -1 "$LOGS/guard-$name.txt")"; exit 3; }
export RECOMP_NO_SHOW=1 SDL_JOYSTICK_HIDAPI_GAMECUBE=0 WSLENV="${WSLENV:-}:RECOMP_NO_SHOW:SDL_JOYSTICK_HIDAPI_GAMECUBE"
export PORT_WORK=$W PORT_LOCKS=${PORT_LOCKS:-/mnt/d/FZero/gx} PORT_AGENT=native-sim PORT_PRIORITY=normal
export BUSY_CHECK=${BUSY_CHECK:-}
secs=$(( ${MAXS:-178} + 45 ))
( cd "$LOGS" && powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "$GUARDS_WIN\\focusguard.ps1" \
    -Match "Replay-check-$name" -Seconds "$secs" -Log "$LOGS_WIN\\focus-$name.txt" < /dev/null > /dev/null 2>&1 ) &
GP=$!
( cd "$LOGS" && powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "$GUARDS_WIN\\watch.ps1" \
    -Match "Replay-check-$name" -Seconds "$secs" -Flag "$LOGS_WIN\\STOP" < /dev/null > "$LOGS/watch-$name.txt" 2>&1 ) &
WP=$!
SET="debug.windowNoActivate=true debug.trace={run}\\\\trace.csv debug.traceStates=[$from,$to]"
SET="$SET debug.dump={\"step\":$dump,\"prefix\":\"{run}\\\\\\\\snap\"}"
echo "$(date +%T) $name: $(basename "$replay") on $IMG, dump before step $dump, states $from..$to"
( cd "$G" && MACHINE=$MACHINE BUILD=$IMG BUNDLE=$W/port/bundle-$IMG GAME=$W/port/game-$IMG MAXS=${MAXS:-178} \
    CONFIG=playback HEADLESS=1 ARGS="" RUN_ENV="SDL_JOYSTICK_HIDAPI_GAMECUBE=0;RECOMP_NO_SHOW=1" SET="$SET" \
    ./replay-check.sh "$name" "$replay" 2>&1 | cut -c1-240 | tail -4 )
wait $WP; wait $GP
echo "focus: $(tail -1 "$LOGS/focus-$name.txt" 2>/dev/null | tr -d '\r')"; echo "watch: $(tail -1 "$LOGS/watch-$name.txt" 2>/dev/null | tr -d '\r')"
[ -f "$LOGS/STOP" ] && echo "STOP WRITTEN: $(cat "$LOGS/STOP")"
R=$W/port/runs/$name-1
ls -la "$R" | grep -E 'trace|snap' | cut -c24-
echo "$(date +%T) $name done: $R"
