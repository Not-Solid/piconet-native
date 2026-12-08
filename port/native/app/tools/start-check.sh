#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# start-check.sh STAGE CHECK [WARM_AUR]: the start check of a staged menu-dev folder (land.sh's gate "start-check";
# also land.sh --check). STAGE holds what would be published, as the owner's folder has it (land-lib.sh, "The builds
# layout"): the start file, and in builds/NAME/ the program, the DLLs, race.win, fonts, bundle and run.cmd (a flat
# STAGE, the program beside the start file, is checked the same way). CHECK is a throwaway folder (one of
# land-lib.sh's safe_rmdir list), made as a copy of STAGE (its build marked complete there) and deleted after.
# Exit 0: passed. The check's log is kept as CHECK-last-run.txt beside CHECK.
#
# The Aurora cache of the check. It never waits for a game, the owner's or any other. The renderer makes every pipeline it
# tells ahead behind the start's cover, from what its cache holds (the SPIR-V of each stage keyed by the stage's text, the
# driver's VkPipelineCache: both keyed by content, so any cache is safe to start on), and the program writes the plain look's
# stamp when the cover lifts (app_prepgfx.c): a WHOLE cache is one with that stamp. A cold cache only makes the cover longer
# (about 35 s on the owner's PC, render1-vk20); nothing is drawn before it lifts. In order:
#   1. the check's own, CHECK-aur, kept from an earlier check (moved in and out by rename: no copy), when it is whole
#      and of this same Aurora runtime (CHECK-aur.key: land-lib.sh rt_key);
#   1b. the check's own of ANOTHER Aurora runtime, when it is whole (render1-vk20: content-keyed, what did not change is
#      found, the rest made under the cover); the Per-pixel lighting form is then prepared after a pass as for a new runtime
#      (fill_ppl, below). LAND_REUSE_AUR=0: never (such a cache is deleted and the check starts from 2-3);
#   2. a copy of WARM_AUR (the cache of the folder the owner plays from, given when its runtime is STAGE's), when it
#      is whole and no game runs from its folder, before and after the copy: a running game writes it, and a copy
#      taken then is half-written (crash4b, 2026-11-16). It becomes the check's own after a pass;
#   3. none: the shipped seeds, every pipeline made under the start's cover, and said.
# A whole cache is kept as CHECK-aur after a pass (after a failure it is deleted with CHECK, so a cache a faulty build
# left can never fail the checks after it). With LAND_KEEP_AUR=0 (the published build gets a cache of its own; by
# default when no WARM_AUR is given) a pass also leaves the check's cache as STAGE/aur.
# CHECK_FRAMES (5400) and CHECK_DEMO_FRAMES (250) as below. Moved out of publish-dev.sh 2026-11-16 (native/landpipe);
# the builds layout and the check's own cache 2026-11-17 (native/buildsdir).
#
# The check: the start file itself, run from CHECK, a throwaway copy of STAGE: hidden
# (RECOMP_NO_SHOW=1, AURORA_HIDDEN_WINDOW=1), muted (--mute, SDL_AUDIODRIVER=dummy),
# SDL_JOYSTICK_HIDAPI_GAMECUBE=0, APP_INST_STRICT=1 (a game resource used through the wrong race stops the
# program: app/README-instances.md), CHECK_FRAMES frames (default 5400, 90 s paced), a 170 s cap, under the locks.
# The menu script check-garage.txt (written into the copy) starts on the main page (Options' Skip title screen,
# on by default: the check's data folder is new), stays there through the first course switch and its fade,
# then opens the Garage twice and leaves it (menu frames 750-1500
# and 3300-3800: the stand, the live swap, the swap back; switches come inside each visit), as a player would.
# --demo-frames 250 (CHECK_DEMO_FRAMES): the demo race changes course behind the menu every 250 of its frames
# (the title's own is 11040, never reached in the check), so the check crosses ~15 seamless course switches (a
# crash right after a cut, 2026-11-15 0b21acfa, passed the check before); it passes only when at least one came.
# The first switch is the one that matters most (fadeemblem, 2026-11-16): the followed seat races the Garage's
# build, swapped into the first demo race at the start (the live swap's loan: models lent from the Garage's
# instance), and the cut ends that loan while the outgoing race still runs and draws it for its live fade (0.8 s).
# The cut comes ~copy 300, while the Garage's instance still makes the 75 parts' thumbnails (one every 4 menu
# frames from menu time 2 s, done ~copy 400-550; made in the Garage's instance, whose heap the loan goes back
# to), so a loan given back too early is reused at once and the fading race's writes into it fault. With
# --demo-frames 500 the first
# cut came ~copy 550, after the thumbnails (and inside the first Garage visit), and the builds
# 3defe3c4..e14f864d, which gave the loan back 3 frames after the cut and faulted a few frames later in every
# hidden run with --demo-frames 300, passed every publish (and still pass with that cut moved out of the Garage
# at 500; they fail this check at 250 and 300, exit 70 in ~9 s). So the check passes only when the log
# shows, in this order: the swap at the start ("swapped in the running race"), a live fade, the first cut, then
# the thumbnails made and the outgoing race faded, and only after the fade the Garage's stand.
# Passes when the program exits 0 at its own frame limit ("CHECK_FRAMES frames: the frame limit"), Aurora drew at
# least 95% of the frames given, with nothing failed, the log has no fault or stop line (sim: fault / memory
# fault / app: STOP ...: named in the verdict; the start file passes the program's exit code on), and the log
# shows the Garage opened. Offline: PICONET_NO_LOBBY=1 (the start file then gives no --lobby, so the check never
# connects to the test server); the check fails if the log names any address that is not this PC's own.
# The copy is deleted afterwards.
# A failed check keeps its run (native/fault-pc0, 2026-11-19: a fault's log was overwritten by the retry's pass, and
# its crash dump went with CHECK): CHECK-last-run.txt is always the last run's, and a failure's log, console and crash
# dumps (data\Logs\piconet-crash *.dmp) are copied first into $LAND_HOME/check-fails/TIME-BUILD (its path said in the
# verdict; the newest CHECK_FAILS_KEEP, 20, kept). Every rule that failed is said, the first one's numbers too.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
LAND_WHO=start-check
. "$here/land-lib.sh"
STAGE=${1:?"start-check.sh STAGE CHECK [WARM_AUR]"}; CHECK=${2:?CHECK}; WARM=${3:-}
CHECK_FRAMES=${CHECK_FRAMES:-5400}
CHECK_DEMO_FRAMES=${CHECK_DEMO_FRAMES:-250}
CHECK_SHOT=${CHECK_SHOT:-$(( CHECK_FRAMES * 3 / 4 ))}   # (nogxY) the late picture's copy number: the blank check
START="Start Piconet menu demo.cmd"
LASTLOG=$CHECK-last-run.txt
CACHE=$CHECK-aur; CACHEKEY=$CHECK-aur.key
# the staged build: builds/NAME (exactly one), or the folder itself when it is flat
if [ -d "$STAGE/builds" ]; then
  names=($(builds_of "$STAGE"))
  [ ${#names[@]} -eq 1 ] || die "$STAGE/builds holds ${#names[@]} builds: a staged folder has exactly one"
  BREL=builds/${names[0]}
  [ -f "$STAGE/$BREL/run.cmd" ] || die "$STAGE/$BREL has no run.cmd"
else BREL=.; fi
[ -f "$STAGE/$BREL/piconet-native.exe" ] && [ -f "$STAGE/$START" ] || die "$STAGE is not a staged folder (no program or start file)"
AURN=$(aur_name "$STAGE/$BREL")
KEY=$(rt_key "$STAGE/$BREL")

safe_rmdir "$CHECK"
cp -rp "$STAGE" "$CHECK" || die "cannot make $CHECK"
[ "$BREL" = . ] || echo "start check" > "$CHECK/$BREL/complete" || die "cannot mark the check's build complete"
CAUR=$CHECK/$AURN
[ ! -e "$CAUR" ] || safe_rmdir "$CAUR"
# (whole: the plain look's stamp; the rays' look is never prepared while ray tracing is off until its rework with bloom,
# app_core.h app_rays_available, so its stamp is not asked for)
whole() { [ -f "$1/pipelines-plain.stamp" ]; }
copy_warm() {   # WARM into CAUR; 1 (and why said) when its game runs, before or during the copy, or the copy fails
  local wf why; wf=$(dirname "$WARM")
  if why=$(runs_from "$wf"); then
    say "start check: $(winpath "$WARM") is not copied, its game runs ($why): no waiting"; return 1
  fi
  cp -rp "$WARM" "$CAUR" || { safe_rmdir "$CAUR"; say "start check: could not copy $(winpath "$WARM")"; return 1; }
  if why=$(runs_from "$wf"); then
    safe_rmdir "$CAUR"; say "start check: a game started from $(winpath "$wf") during the copy of its cache ($why): the copy dropped"; return 1
  fi
}
REUSED=0
if [ -d "$CACHE" ] && [ -f "$CACHEKEY" ] && [ "$(cat "$CACHEKEY")" = "$KEY" ] && whole "$CACHE" && mv -T "$CACHE" "$CAUR"; then
  cache="the check's own, kept from an earlier check"
elif [ "${LAND_REUSE_AUR:-1}" != 0 ] && [ -d "$CACHE" ] && whole "$CACHE" && mv -T "$CACHE" "$CAUR"; then
  REUSED=1
  cache="the check's own of another Aurora runtime (content-keyed: what did not change is found, the rest made under the cover)"
else
  safe_rmdir "$CACHE"   # (another runtime's, not whole, or with no key)
  if [ -n "$WARM" ] && [ -d "$WARM" ] && whole "$WARM" && copy_warm; then
    cache="a copy of $(winpath "$WARM")"
  else
    cache="none: the shipped seeds, every pipeline made under the start's cover"
  fi
fi
mkdir -p "$CAUR" || die "cannot make $CAUR"
say "start check: the Aurora cache: $cache"
# The main page from the start (Skip title screen's default; the title's START left out since 2026-11-16), through the
# first cut and its fade (cut ~copy 300, faded ~350: the loan's cut in view, step 3 above); the Garage visited
# (README "The Garage"): down twice to GARAGE, open, leave (across two or three cuts); again later (a second
# swap, across another); then up to PRACTICE (the main page's first row since 2026-11-18), open it, A on its first mode
# (Race: the game's own rules, 29 CPUs), down past Laps, CPU level, CPU racers, Course and Machine to START: a race from
# the menu (M0), started in the same process
printf '%s\n' '700 d' '710 -' '720 d' '730 -' '770 a' '780 -' '1500 b' '1510 -' \
  '3300 a' '3310 -' '3800 b' '3810 -' '3900 u' '3910 -' '3920 u' '3930 -' '3940 u' '3950 -' '3980 a' '3990 -' \
  '4050 a' '4060 -' '4100 d' '4110 -' '4120 d' '4130 -' '4140 d' '4150 -' '4160 d' '4170 -' '4180 d' '4190 -' \
  '4230 a' '4240 -' \
  > "$CHECK/check-garage.txt" || die "cannot write the check's menu script"
say "start check: $CHECK_FRAMES frames, hidden and muted, through \"$START\", the main page first, the course switched behind the menu every $CHECK_DEMO_FRAMES demo frames (the first on the main page with the live swap's loan), the Garage opened and left twice, then a race from Practice"
t0=$(date +%s)
# The run gate (wincheck.sh): the check holds the gate so no new test game starts, and waits for running ones to end
# (each is capped near 3 min), so the check has the GPU to itself. The wait is outside the check's own 170 s cap.
say "start check: waiting for test games to end (the run gate)"
(cd "$CHECK" && flock -x "$HOME/projects/mode-notes/check-gate.lock" flock -x "$HOME/projects/mode-notes/game-runs.lock" timeout 170 "${LOCKS[@]}" env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy \
   SDL_JOYSTICK_HIDAPI_GAMECUBE=0 GFX_AURORA_STATS=1 PICONET_NO_LOBBY=1 APP_INST_STRICT=1 \
   WSLENV=RECOMP_NO_SHOW:AURORA_HIDDEN_WINDOW:SDL_AUDIODRIVER:SDL_JOYSTICK_HIDAPI_GAMECUBE:GFX_AURORA_STATS:PICONET_NO_LOBBY:APP_INST_STRICT/w \
   cmd.exe /c "$START" --mute --frames "$CHECK_FRAMES" --demo-frames "$CHECK_DEMO_FRAMES" --menu-script check-garage.txt \
   --shots "$(winpath "$CHECK")\\late:$CHECK_SHOT" < /dev/null > check-console.txt 2>&1)
rc=$?
secs=$(( $(date +%s) - t0 ))
stop_left "$CHECK"   # the cap was hit and the program outlived cmd: exactly that PID, our own copy's
stats=$(grep -a 'gfx: Aurora: ' "$CHECK/last-run.txt" 2>/dev/null | tail -1 | tr -d '\r')
cp -p "$CHECK/last-run.txt" "$LASTLOG" 2>/dev/null
# The data folder (nogxE2, 2026-11-23): never assumed to be CHECK/data. A try copy's start file puts it in user\data
# (TRY_USER), the owner's in data (--data data); the Classic logs and the Per-pixel setting below go where the program
# looks. Taken from what the started program says it uses ("start: paths: ...; your files X, settings Y", app_paths.c
# app_report "paths"); when its log says none, from the start file's own --data word (%~dp0 and TRY_USER's default read).
data_of_start() {   # the start file's --data folder, as a WSL path; empty when it cannot be read
  local w td
  w=$(tr -d '\r' < "$CHECK/$START" | tr '&' '\n' | sed -n 's/.*--data "\([^"]*\)".*/\1/p; s/.*--data \([^ "]*\).*/\1/p' | head -1)
  [ -n "$w" ] || return 0
  td=$(tr -d '\r' < "$CHECK/$START" | sed -n 's/.*set "TRY_USER=\([^"]*\)".*/\1/p' | head -1)
  w=${w//%%TRY_USER%%/$td}; w=${w//%TRY_USER%/$td}
  w=${w//%~dp0/}; w=${w//\\//}
  case $w in [A-Za-z]:/*) wslpath -u "$w";; /*) echo "$w";; *) echo "$CHECK/$w";; esac
}
UDATA=$(tr -d '\r' < "$LASTLOG" 2>/dev/null | sed -n 's/^start: paths: .*; your files \(.*\), settings \(.*\)$/\1/p' | head -1)
SDATA=$(tr -d '\r' < "$LASTLOG" 2>/dev/null | sed -n 's/^start: paths: .*; your files \(.*\), settings \(.*\)$/\2/p' | head -1)
if [ -n "$UDATA" ] && [ -n "$SDATA" ]; then
  UDATA=$(wslpath -u "$UDATA"); SDATA=$(wslpath -u "$SDATA"); dwhy="the program's log"
else
  UDATA=$(data_of_start); SDATA=$UDATA; dwhy="the start file's --data (the log names none)"
fi
[ -n "$UDATA" ] || die "the data folder: neither the program's log nor $START names it"
say "start check: the data folder: $(winpath "$UDATA") (settings $(winpath "$SDATA")), from $dwhy"
fin=$(echo "$stats" | sed -n 's/.*Aurora: \([0-9]*\) frames in, \([0-9]*\) drawn.*/\1/p')
drawn=$(echo "$stats" | sed -n 's/.*Aurora: \([0-9]*\) frames in, \([0-9]*\) drawn.*/\2/p')
ok=0
[ $rc -eq 0 ] && [ -n "$drawn" ] && [ "$fin" -ge $(( CHECK_FRAMES * 9 / 10 )) ] && [ $(( drawn * 100 )) -ge $(( fin * 95 )) ] \
  && echo "$stats" | grep -q 'stopped 0 failed 0 fatal 0' && ok=1
# (each part of that rule said when it failed: the land log of b8112b10, 2026-11-19 01:22, failed with exit 0 and no
# reason, Aurora having drawn 4868 of 5293 frames, 92%)
[ $rc -eq 0 ] || say "start check: the program's exit code is $rc, not 0$([ $rc = 124 ] && echo " (the 170 s cap)")"
if [ -z "$drawn" ]; then say "start check: no \"gfx: Aurora:\" line in the log"
else
  [ "$fin" -ge $(( CHECK_FRAMES * 9 / 10 )) ] || say "start check: Aurora took in $fin frames, under 90% of $CHECK_FRAMES"
  [ $(( drawn * 100 )) -ge $(( fin * 95 )) ] || say "start check: Aurora drew $drawn of the $fin frames it took in ($(( drawn * 100 / (fin > 0 ? fin : 1) ))%), under 95%"
  echo "$stats" | grep -q 'stopped 0 failed 0 fatal 0' || say "start check: Aurora stopped or failed: $stats"
fi
# a fault or a stop names itself (the exit code is the start file's, which passes the program's on)
faults=$(tr -d '\r' < "$CHECK/last-run.txt" 2>/dev/null | grep -a -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)|too many (frames|bytes) behind' | head -3 | cut -c1-240 || true)
[ -z "$faults" ] || { say "start check: the program faulted or stopped: $(echo "$faults" | tr '\n' '|')"; ok=0; }
# (render1-b5m3, decision 28) an invalid GX value the renderer clamped (it never stops a player's game) is an error: it fails here
invalid=$(tr -d '\r' < "$CHECK/last-run.txt" 2>/dev/null | grep -a '^\[aurora\] INVALID GX VALUE' | head -2 | cut -c1-200 || true)
[ -z "$invalid" ] || { say "start check: the renderer clamped an invalid GX value: $(echo "$invalid" | tr '\n' '|')"; ok=0; }
# (render1-b5m6, decision 20) a form the shipped immediate seed lacks, met anywhere in the run (the menu, the Garage, the race
# started from the menu): a failure (land-lib.sh seed_rule)
seed_rule "$CHECK/last-run.txt" || ok=0
grep -aq "^app: $CHECK_FRAMES frames: the frame limit" "$CHECK/last-run.txt" 2>/dev/null \
  || { [ $ok = 0 ] || say "start check: no \"$CHECK_FRAMES frames: the frame limit\" line (the run did not end by --frames)"; ok=0; }
started=$(grep -ac "^app: menu: the main page first" "$CHECK/last-run.txt" 2>/dev/null || true)
[ "${started:-0}" -ge 1 ] || { [ $ok = 0 ] || say "start check: the program did not open on the main page (Skip title screen's default)"; ok=0; }
garage=$(grep -ac '^garage: .* on the stand' "$CHECK/last-run.txt" 2>/dev/null || true)
[ "${garage:-0}" -ge 1 ] || { [ $ok = 0 ] || say "start check: the Garage never opened (no stand in the log)"; ok=0; }
# (render1-a3s8) the Garage DREW its machines: the renderer's last count of the Garage's machine meshes drawn by the route (MODEL's
# mark VIEW with the host's machine bit; models.cpp stats_line). 0 = the stand empty (MODEL's mark born without the bit, 11-25)
g_drawn=$(tr -d '\r' < "$CHECK/last-run.txt" 2>/dev/null | grep -a -o "THE GARAGE's machine meshes drawn by the route [0-9]* (no part claimed [0-9]*)" | tail -1 || true)
g_n=$(echo "$g_drawn" | sed -n 's/.*by the route \([0-9]*\) .*/\1/p')
[ "${g_n:-0}" -ge 1 ] || { say "start check: the Garage drew no machine (${g_drawn:-no Garage count line in the log})"; ok=0; }
cuts=$(grep -ac 'races: the cut [0-9]* at copy' "$CHECK/last-run.txt" 2>/dev/null || true)
[ "${cuts:-0}" -ge 1 ] || { [ $ok = 0 ] || say "start check: no course switch behind the menu came (--demo-frames $CHECK_DEMO_FRAMES)"; ok=0; }
# the loan's cut in view (step 3): the start's swap, a live fade, the first cut, then the thumbnails done and the
# outgoing race faded, the stand after the fade
at() { grep -a -n -m1 -E "$1" "$CHECK/last-run.txt" 2>/dev/null | cut -d: -f1; }
l_swap=$(at "^garage: the followed seat races .*, swapped in the running race")
l_live=$(at "^app: races: a course switch's fade is live")
l_cut=$(at 'races: the cut [0-9]* at copy')
l_thumbs=$(at "^garage: the 75 parts' thumbnails made")
# (the old race gone: the live fade's end, or with the scene load on, the load's end at the course switch)
l_faded=$(at '^app: races: the outgoing race .* has faded at copy|^app: scene load: over \(the course switch\)')
l_stand=$(at '^garage: .* on the stand')
if ! { [ -n "$l_swap" ] && [ -n "$l_live" ] && [ -n "$l_cut" ] && [ -n "$l_thumbs" ] && [ -n "$l_faded" ] \
       && [ -n "$l_stand" ] && [ "$l_swap" -lt "$l_live" ] && [ "$l_live" -lt "$l_cut" ] && [ "$l_cut" -lt "$l_thumbs" ] \
       && [ "$l_cut" -lt "$l_faded" ] && [ "$l_faded" -lt "$l_stand" ]; }; then
  [ $ok = 0 ] || say "start check: the first course switch was not the live swap's loan cut in view during the Garage's thumbnails (log lines: swap ${l_swap:-none}, live fade ${l_live:-none}, cut ${l_cut:-none}, thumbnails ${l_thumbs:-none}, faded ${l_faded:-none}, the stand ${l_stand:-none}; wanted swap < live < cut < thumbnails, cut < faded < stand)"
  ok=0
fi
# (nogxY, R1 part A: THE REFERENCES ARE GONE'S) The GX path's three self-checks that stood here (AURORA_MAT_MEMO=check,
# AURORA_TEX_MEMO=check, AURORA_FZR_LEARN=check) went with it, and the renderer's own verify that replaced them
# (AURORA_FZR_LIST_KEEP_VERIFY: its `[fzr-keep] ... kept items since the start` line) went with the lists by number (render1 step 3,
# d070df0: no kept items are left to verify, so that check could never pass; removed by render1-a3s7).
# THE BLANK CHECK (nogxY; main 2026-11-23: a build that draws nothing passed this check, which counted frames and never looked
# at one): ONE picture late in the run (copy CHECK_SHOT, 3/4 of CHECK_FRAMES: the Practice page's way) must not be near-blank
# (picblank.py: at least 64 distinct colours, no colour on more than 98% of it; real GONE frames hold 24k-75k colours, the most
# common on 1-20%). Kept beside the check as CHECK-late.png (an empty file when there was none); a missing picture fails too.
late=$CHECK/late-aurora-$(printf %06d "$CHECK_SHOT").png
blank=$(python3 -I "$here/picblank.py" "$late" 2>&1 | tail -1)
cp -p "$late" "$CHECK-late.png" 2>/dev/null || : > "$CHECK-late.png"
case $blank in *": PASS") say "start check: the late picture (copy $CHECK_SHOT): ${blank#*.png: }";;
  *) say "start check: the late picture (copy $CHECK_SHOT) is blank or missing: $blank"; ok=0;; esac
# (fzr's burners' sprites check, AURORA_FZR_SPRITES_FAST=check, went with step 3's engine at STEP F: nogx2)
raced=$(grep -ac '^piconet-native: race 1 from the menu: course' "$CHECK/last-run.txt" 2>/dev/null || true)
[ "${raced:-0}" -ge 1 ] || { [ $ok = 0 ] || say "start check: no race from the menu started (PRACTICE -> Race -> START)"; ok=0; }
# offline: no address in the log but this PC's own (the lobby link logs its URL: net_lobby.cpp "the network thread runs")
away=$(tr -d '\r' < "$CHECK/last-run.txt" 2>/dev/null | grep -a -o -i -E '\b(wss?|https?)://[^ /"]*' \
  | grep -v -i -E '://(localhost|127\.[0-9.]+|\[::1\])(:[0-9]+)?$' | sort -u | tr '\n' ' ' || true)
[ -z "$away" ] || { say "start check: the log names an address off this PC ($away): the check must stay offline"; ok=0; }
say "start check: exit $rc in ${secs} s; ${cuts:-0} course switches; ${stats:-no Aurora line} (log: $(winpath "$LASTLOG"))"
# START_CHECK_PARTS (nogxY): "all" (the default: the gate as it is) or "menu" (a proof run under the test games' 3 minutes: the
# menu's run above only, Classic's round trip below left out and said so; never in land-gates.txt)
OMENU=$CHECK-original-menu.txt; OGAME=$CHECK-original-game.txt; OBACK=$CHECK-original-back.txt
if [ "${START_CHECK_PARTS:-all}" = menu ]; then
  say "start check: Classic from the menu and back: LEFT OUT (START_CHECK_PARTS=menu: a proof run, not the gate)"
else
# Classic from the menu and back (native/classic-start and native/classic, 2026-11-19): the start file again, from the
# same copy (its cache warm by now), its menu script moving Right from the rows to CLASSIC and A; the menu ends and
# starts the program again as the original game (app_original.c start_again: the menu's words and --original-game, the
# start's environment), which must reach the game's title screen ("the title screen takes START"); then B at the title
# (port 1 by FZGX_PAD at frame ORIG_B, after the title came at ~372 in 2026-11-19's runs) must take it back to Piconet
# by the game's own reset ("B at the title screen", "the game reset itself", "the program started again, Piconet"),
# and the menu started again must reach its main page; its own pick of CLASSIC (the same script) then starts nothing
# (APP_ORIGINAL_SPAWN=2: the hidden run starts two programs along the chain). That start had never run from this start
# file: its words were refused (exit 2) and the owner saw the menu close (2026-11-18/19). The two later programs have no
# console: each writes a log of its own in the data folder's Logs (UDATA above) (piconet.log, piconet.1.log, or piconet.heldN.log while the one
# before still holds piconet.log), told apart by their lines. The check waits for the last
# one's end (ORIG_WAIT_S, 120 s), then stops exactly a PID still there. ORIG_FRAMES (1500) is every program's --frames.
# Kept: CHECK-original-menu.txt, CHECK-original-game.txt and CHECK-original-back.txt beside CHECK.
ORIG_FRAMES=${ORIG_FRAMES:-1500}; ORIG_WAIT_S=${ORIG_WAIT_S:-120}; ORIG_B=${ORIG_B:-800}
OMENU=$CHECK-original-menu.txt; OGAME=$CHECK-original-game.txt; OBACK=$CHECK-original-back.txt
printf '%s\n' '700 r' '710 -' '760 a' '770 -' > "$CHECK/check-original.txt" || die "cannot write Classic's menu script"
LOGS=$UDATA/Logs
for f in "$LOGS"/piconet*.log; do [ ! -f "$f" ] || mv -f "$f" "$f.before"; done   # (never read as these runs')
say "start check: Classic from the menu and back: CLASSIC chosen, the game's title within $ORIG_FRAMES frames, B there at frame $ORIG_B, the menu again"
t1=$(date +%s)
(cd "$CHECK" && flock -x "$HOME/projects/mode-notes/check-gate.lock" flock -x "$HOME/projects/mode-notes/game-runs.lock" "${LOCKS[@]}" env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy \
   SDL_JOYSTICK_HIDAPI_GAMECUBE=0 PICONET_NO_LOBBY=1 APP_INST_STRICT=1 APP_ORIGINAL_SPAWN=2 FZGX_PAD="0:0,$ORIG_B:200,$((ORIG_B + 6)):0" \
   LOGS="$LOGS" ORIG_WAIT_S="$ORIG_WAIT_S" \
   WSLENV=RECOMP_NO_SHOW:AURORA_HIDDEN_WINDOW:SDL_AUDIODRIVER:SDL_JOYSTICK_HIDAPI_GAMECUBE:PICONET_NO_LOBBY:APP_INST_STRICT:APP_ORIGINAL_SPAWN:FZGX_PAD/w \
   bash -c 'timeout 120 cmd.exe /c "Start Piconet menu demo.cmd" --mute --frames '"$ORIG_FRAMES"' --menu-script check-original.txt < /dev/null > check-original-console.txt 2>&1; rc=$?
     for i in $(seq 1 "$ORIG_WAIT_S"); do   # (until the last program has ended: the menu again, or the original game with no B)
       back=$(grep -al "^app: menu: the main page first" "$LOGS"/piconet*.log 2>/dev/null | head -1)
       [ -n "$back" ] && grep -aq -E "no program started|last resort|^sim: (fault|memory fault)" "$back" && break
       orig=$(grep -al "^piconet-native: the original game" "$LOGS"/piconet*.log 2>/dev/null | head -1)
       [ -n "$orig" ] && grep -aq -E "^\[aurora\] shutdown: |last resort|^sim: (fault|memory fault)" "$orig" \
         && ! grep -aq "B at the title screen" "$orig" && break
       sleep 1
     done
     sleep 3; exit $rc')
orc=$?
osecs=$(( $(date +%s) - t1 ))
stop_left "$CHECK"   # (a program outlived the wait: exactly its PID, our own copy's)
cp -p "$CHECK/last-run.txt" "$OMENU" 2>/dev/null
: > "$OGAME"; : > "$OBACK"
for f in "$LOGS"/piconet*.log; do   # (which is which: the original game's says so; a log still held by the program
  [ -f "$f" ] || continue          # before is piconet.heldN.log, app_launch.c)
  if grep -aq '^piconet-native: the original game' "$f"; then cp -p "$f" "$OGAME"
  elif grep -aq '^app: menu: the main page first' "$f"; then cp -p "$f" "$OBACK"; fi
done
ook=1
[ $orc -eq 0 ] || { say "start check: Classic: the menu's exit code is $orc, not 0"; ook=0; }
grep -aq '^app: original: the program started again as the original game' "$OMENU" \
  || { say "start check: Classic: the menu did not start it (no \"the program started again as the original game\" in its log)"; ook=0; }
ofaults=$(cat "$OGAME" "$OBACK" | tr -d '\r' | grep -a -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)|last resort|^piconet-native: --original-game' | head -3 | cut -c1-240 || true)
[ -z "$ofaults" ] || { say "start check: Classic faulted, stopped or refused its start: $(echo "$ofaults" | tr '\n' '|')"; ook=0; }
for want in '^app: original: the title screen takes START' '^app: original: B at the title screen' \
            '^app: original: the game reset itself' '^app: original: the program started again, Piconet'; do
  grep -aq -E "$want" "$OGAME" || { [ $ook = 0 ] || say "start check: Classic: no \"${want#^app: }\" in $(winpath "$OGAME")"; ook=0; }
done
grep -aq '^app: menu: the main page first' "$OBACK" \
  || { [ $ook = 0 ] || say "start check: Classic: the menu started again did not reach its main page ($(winpath "$OBACK"))"; ook=0; }
say "start check: Classic: $([ $ook = 1 ] && echo passed || echo FAILED) in ${osecs} s (logs: $(winpath "$OMENU"), $(winpath "$OGAME"), $(winpath "$OBACK"))"
[ $ook = 1 ] || ok=0
fi
# a failure's run kept (the header): the log, the console and the crash dumps, before CHECK goes
if [ $ok != 1 ]; then
  FAILS=$LAND_HOME/check-fails
  bname=$(basename "$BREL"); [ "$bname" != . ] || bname=flat
  KEPT=$FAILS/$(date +%Y%m%d-%H%M%S)-$(echo "$bname" | tr -c 'A-Za-z0-9._\n-' _)
  if mkdir -p "$KEPT" && cp -p "$LASTLOG" "$KEPT/last-run.txt" 2>/dev/null; then
    cp -p "$CHECK/check-console.txt" "$KEPT/" 2>/dev/null
    cp -p "$OMENU" "$OGAME" "$OBACK" "$CHECK/check-original-console.txt" "$KEPT/" 2>/dev/null   # (Classic's case)
    for d in "$UDATA"/Logs/piconet-crash*.dmp; do [ -f "$d" ] && cp -p "$d" "$KEPT/"; done
    say "start check: the failed run kept: $KEPT ($(ls "$KEPT" | wc -l) files)"
  else
    say "start check: the failed run could not be kept in $KEPT"
  fi
  # the newest CHECK_FAILS_KEEP kept, the older removed one by one (safe_rmdir: names of this form only)
  ls -1 "$FAILS" 2>/dev/null | grep -E '^[0-9]{8}-[0-9]{6}-[A-Za-z0-9._-]+$' | sort -r | tail -n +$(( ${CHECK_FAILS_KEEP:-20} + 1 )) \
    | while read -r old; do safe_rmdir "$FAILS/$old"; done
fi
# The other lighting form (coldstart, 2026-11-19): the check runs with the default settings, so a cache it fills is whole for
# Per-pixel lighting off only (pipelines-plain.stamp); a player with it on (the owner) then made the lit pipelines under the
# cover at the first start of every new Aurora. So a cache this check hands to the published build (a new runtime's:
# LAND_KEEP_AUR=0) is filled for that form too before it goes: the start file once more with "perPixelLighting": true in the
# copy's settings and APP_PREPGFX_EXIT=1 (app_prepgfx.c: the program ends once the start's cover has lifted and
# pipelines-plain-ppl.stamp is written), hidden and muted, offline, FILL_FRAMES (9000) and the 170 s cap. Its pass is that
# stamp; without it (the cap) the cache keeps what was made and the player's first start goes on from there: said, never a
# failure of the check. Its log: CHECK-fill-last-run.txt. LAND_FILL_PPL=0 leaves it out.
fill_ppl() {
  [ "${LAND_FILL_PPL:-1}" != 0 ] || { say "start check: the Per-pixel lighting form not prepared (LAND_FILL_PPL=0)"; return; }
  # (a reused cache's lit stamp is another Aurora's: filled again for this one, 1b above)
  [ $REUSED = 1 ] || [ ! -f "$CAUR/pipelines-plain-ppl.stamp" ] || { say "start check: the cache is prepared for Per-pixel lighting already"; return; }
  python3 -I -c 'import json, os, sys
p = sys.argv[1]
d = json.load(open(p)) if os.path.exists(p) else {}
d["perPixelLighting"] = True
json.dump(d, open(p, "w"), indent=2)' "$SDATA/settings.json" || { say "start check: could not set Per-pixel lighting in the copy's settings"; return; }
  say "start check: preparing the new cache for Per-pixel lighting too (at most ${FILL_FRAMES:-9000} frames, 170 s)"
  local t1=$(date +%s) frc
  (cd "$CHECK" && flock -x "$HOME/projects/mode-notes/check-gate.lock" flock -x "$HOME/projects/mode-notes/game-runs.lock" timeout 170 "${LOCKS[@]}" env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy \
     SDL_JOYSTICK_HIDAPI_GAMECUBE=0 PICONET_NO_LOBBY=1 APP_PREPGFX_EXIT=1 \
     WSLENV=RECOMP_NO_SHOW:AURORA_HIDDEN_WINDOW:SDL_AUDIODRIVER:SDL_JOYSTICK_HIDAPI_GAMECUBE:PICONET_NO_LOBBY:APP_PREPGFX_EXIT/w \
     cmd.exe /c "$START" --mute --frames "${FILL_FRAMES:-9000}" < /dev/null > fill-console.txt 2>&1)
  frc=$?
  stop_left "$CHECK"
  cp -p "$CHECK/last-run.txt" "$CHECK-fill-last-run.txt" 2>/dev/null
  if [ -f "$CAUR/pipelines-plain-ppl.stamp" ]; then
    say "start check: the cache is prepared for Per-pixel lighting too, in $(( $(date +%s) - t1 )) s ($(grep -a -m1 'prepgfx: the graphics are prepared' "$CHECK/last-run.txt" | tr -d '\r' | cut -c1-120))"
  else
    say "start check: the Per-pixel lighting form not prepared whole in $(( $(date +%s) - t1 )) s (exit $frc): the player's first start with it goes on from what was made (log: $(winpath "$CHECK-fill-last-run.txt"))"
  fi
}
# after a pass: the check's cache into STAGE as aur (LAND_KEEP_AUR=0: the published build gets a cache of its own;
# by default when no WARM was given), and a whole one kept as the check's own for the checks after (the header)
keep=${LAND_KEEP_AUR:-$([ -n "$WARM" ] && echo 1 || echo 0)}
[ $ok != 1 ] || [ "$keep" = 1 ] || fill_ppl   # (whole or not: a capped check leaves no stamp)
if [ $ok = 1 ] && whole "$CAUR"; then
  if [ "$keep" != 1 ]; then safe_rmdir "$STAGE/aur"; cp -rp "$CAUR" "$STAGE/aur" || ok=0; fi
  mv -T "$CAUR" "$CACHE" && printf '%s\n' "$KEY" > "$CACHEKEY" || say "start check: the check's cache could not be kept"
elif [ $ok = 1 ] && [ "$keep" != 1 ]; then
  safe_rmdir "$STAGE/aur"; mv -T "$CAUR" "$STAGE/aur" || ok=0
fi
safe_rmdir "$CHECK"
[ $ok = 1 ] || die "start check failed"
say "start check passed"
