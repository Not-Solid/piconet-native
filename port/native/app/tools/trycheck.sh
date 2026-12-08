#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# trycheck.sh TRY NAME [AURDATA]: THE CHECK THAT IS EXACTLY THE OWNER'S LAUNCH (nogx10, main 21:3x, step 0). ONE start of the try
# folder's own .cmd (TRY: a /mnt/d/... try folder holding the program, its renderer and the pipeline seed beside the exe, as the
# owner starts it), hidden and muted, through SLOT (default render1's game-slot.sh; the caller runs ~/projects/render1-out/tools/owner-once.sh alone before). The menu script
# (SCRIPT, default the try folder's try-script.txt: main page, then Garage, then Practice) and FRAMES (3600).
# AURDATA: none = the folder's own aur\ (the owner's path: cold at its first start, warm after); a NEW folder D:\... = a cold
# start with its Dawn cache and kept lists there (the .cmd's --aurora-data, its last word wins); an existing one = warm from it.
# The user folder is a NEW throwaway one, NAME's (TRY_USER, outside the try folder), its settings file copied in before the start
# (SETTINGS, default the defaults {}). EXTRA: more VAR=value for the game. The log: OUT/NAME/log.txt (OUT, default
# ~/projects/pn-nogx10-out/runs); then the counters (trykey.sh). ARGS (nogx11): more program words (the walk: --demo-course N).
# WIDE (nogxY, main 2026-11-23; default 1): THE WALK VISITS WHAT start-check VISITS, so a form the stock lists miss there shows
# here too (start-check's cold run missed forms at the Garage, the course switches behind the menu and Practice's race while
# this check, walking the Garage and one race on one demo course, passed): start-check's own menu script (the Garage opened and
# left twice, PRACTICE -> Race -> START), --demo-frames 250 (a course switch behind the menu every 250 demo frames) and 5400
# frames. WIDE=0: the old walk (SCRIPT, default try-script.txt; 3600 frames). SCRIPT / FRAMES given win either way.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
T=${1:?TRY}; N=${2:?NAME}; A=${3:-}
TW=$(wslpath -w "$T")
[ -f "$T/piconet-native.exe" ] || { echo "$T: no program"; exit 1; }
CMD=$(cd "$T" && ls *.cmd | head -1); [ -n "$CMD" ] || { echo "no .cmd in $T"; exit 1; }
O=${OUT:-$HOME/projects/pn-nogx10-out/runs}/$N
UR=${USERS:-/mnt/d/FZero/pn-nogx10-runs}/u-$N
[ -e "$O" ] || [ -e "$UR" ] && { echo "$N exists"; exit 1; }
mkdir -p "$O" "$UR/data" || exit 1
UW=$(wslpath -w "$UR")
if [ -n "${SETTINGS:-}" ]; then cp "$SETTINGS" "$UR/data/settings.json"; else echo '{}' > "$UR/data/settings.json"; fi
WIDE=${WIDE:-1}
if [ -z "${SCRIPT:-}" ] && [ "$WIDE" = 1 ]; then   # (start-check.sh's check-garage.txt, line for line)
  printf '%s\n' '700 d' '710 -' '720 d' '730 -' '770 a' '780 -' '1500 b' '1510 -' \
    '3300 a' '3310 -' '3800 b' '3810 -' '3900 u' '3910 -' '3920 u' '3930 -' '3940 u' '3950 -' '3980 a' '3990 -' \
    '4050 a' '4060 -' '4100 d' '4110 -' '4120 d' '4130 -' '4140 d' '4150 -' '4160 d' '4170 -' '4180 d' '4190 -' \
    '4230 a' '4240 -' > "$UR/script.txt" || exit 1
else S=${SCRIPT:-$T/try-script.txt}; cp "$S" "$UR/script.txt" || exit 1; fi
FR=${FRAMES:-$([ "$WIDE" = 1 ] && echo 5400 || echo 3600)}
PA=(--frames $FR --mute --menu-script "$UW\\script.txt")
[ "$WIDE" = 1 ] && PA+=(--demo-frames 250)
for w in ${ARGS:-}; do PA+=("$w"); done   # (nogx11: ARGS, more program words, e.g. --demo-course 16 for the walk)
if [ -n "$A" ]; then AU=$(wslpath -u "$A"); [ -e "$AU" ] || mkdir -p "$AU" || exit 1; PA+=(--aurora-data "$A"); fi
[ -n "${SHOTS:-}" ] && { mkdir -p "$UR/pics"; PA+=(--shots "$UW\\pics\\s:$SHOTS"); }
XE=(); XW=; for kv in ${EXTRA:-}; do XE+=("$kv"); XW="$XW:${kv%%=*}/w"; done
echo "trycheck $N $(date '+%F %T') load $(cut -d' ' -f1-3 /proc/loadavg) try $T cmd $CMD aurdata ${A:-own} frames $FR wide $WIDE extra ${EXTRA:-none} args ${ARGS:-none}" > "$O/info.txt"
t0=$(date +%s); cd /mnt/d || exit 1   # (cmd.exe refuses a UNC current folder)
# (render1-vk67) the game slot: SLOT (default render1's game-slot.sh, the one the render1 rules start games through; this line ran
# fzr2/slot.sh, the old fzr group's). Muted as the house's hidden test games are: --mute and APP_SOUND_OPEN_MUTED=1 (app_sound.c).
# (render1-vk77, E9) AURORA_PART_STATS=1: the window's lines trykey.sh reads ([fzr-stream], [fzr-core]) are said only with the stats switch
${SLOT:-$HOME/projects/render1-out/game-slot.sh} env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 \
  APP_SOUND_OPEN_MUTED=1 "TRY_USER=$UW" AURORA_NO_READBACK=1 AURORA_TEST_SIZE=2560x1440 AURORA_PART_STATS=1 "${XE[@]}" \
  WSLENV=RECOMP_NO_SHOW/w:AURORA_HIDDEN_WINDOW/w:SDL_AUDIODRIVER/w:SDL_JOYSTICK_HIDAPI_GAMECUBE/w:APP_SOUND_OPEN_MUTED/w:TRY_USER/w:AURORA_NO_READBACK/w:AURORA_TEST_SIZE/w:AURORA_PART_STATS/w$XW \
  /mnt/c/Windows/System32/cmd.exe /c "$TW\\$CMD" "${PA[@]}"
rc=$?; echo "rc $rc wall $(( $(date +%s)-t0 )) s load-after $(cut -d' ' -f1-3 /proc/loadavg)" | tee -a "$O/info.txt"
[ $rc = 75 ] && exit 75
tr -d '\r' < "$T/last-run.txt" > "$O/log.txt"
bash "$HERE/trykey.sh" "$O"
