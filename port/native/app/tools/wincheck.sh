#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# wincheck.sh: a picture check of the native program on the Windows GPU (the RTX), hidden and muted, in one command.
#
#   wincheck.sh EXE|DIR [options] [-- program args]    a run: EXE, DIR/piconet-native.exe or a fast-build OUT's win/
#   wincheck.sh --compare A B                          two runs' pictures, frame for frame (picture sums and shots)
#
# Options (defaults in brackets):
#   --aurora DLL|DIR   aurora-present.dll to use (DIR: any of the run's DLLs found in it) [RT: those of menu-dev's
#                      newest build, D:\FZero\menu-dev\builds\TIME-COMMIT]
#   --frames N         the program's own --frames: the run ends there and is read for a pass [1800]
#   --shots RANGE      the renderer's pictures by copy number: N, A-B, A-B/S (every S-th), comma-separated, or none
#                      [16 copies spread over the run; none with --paced]. A shot costs Aurora's presenter its readback
#                      (and until aurora/pace its PNG, 60-100 ms): in a paced run each shot put 4-8 frames behind and
#                      3-5 were never drawn (catch-ups), so a pacing measure takes none
#   --course N         --demo-course N (every demo race on course N)
#   --seed N           --demo-seed N [1, so two runs race the same]
#   --menu on|off      the start menu over the demo race (--menu fonts) or the demo race alone [on]
#   (pace)             [lockstep: no window, AURORA_TEST_LOCKSTEP=1: the game waits for Aurora, every frame drawn,
#                      every picture asked for taken; as fast as the GPU goes (~130 frames/s)]
#   --lockstep         the default, said out loud
#   --free             no lockstep: the game runs ahead and Aurora catches up (it drops frames, and past ~4900
#                      frames stops with "too many frames behind")
#   --paced            the player's pace: the program's own window (--show), hidden, on the clock at 59.94/s. It
#                      presents to the monitor. (2026-11-14 10:24-10:33 two such runs stalled, 62 s mid-run and at
#                      the exit until the cap: the picture wait for frames Aurora's catch-up never draws, fixed in
#                      native/screen 041afc04.) For pacing checks. One paced run at a time on the PC (step 3), and
#                      the pass rule on a busy PC is step 5's.
#   --blocking         AURORA_DRAWS_BLOCKING=1: draws wait for their pipelines (none skipped; repeatable pictures)
#   --sums             AURORA_TEST_PICTURE_SUMS: every frame read back and hashed (sums.csv), for --compare
#   --exact            --blocking --sums (lockstep) and APP_TEST_RACES_WHOLE=1 (a background race's or the Garage's
#                      loads run whole in the frame they are in, app_races.c, so they end in the same frame in every
#                      run): the setting for comparing two programs or two DLLs.
#                      The menu's motion takes a field a frame under lockstep (app_menu.c, app_frames_on_clock; the
#                      host's clock only --paced): two runs of one build give equal pictures, menu on (1692 of 1692,
#                      2026-11-18, native/efbdet; again native/detprep with a cache not prepared).
#                      And GFX_AURORA_WAIT_DRAWN=1 (gfx_aurora.c: the game goes on only once Aurora has decoded the
#                      frame, as lockstep alone waits only until Aurora takes it): Aurora never reads main memory the
#                      game wrote for a later frame, and every host wait on Aurora's decoding (gfx_fence_passed: the
#                      thumbnails' and the Garage's turns, the retire queue; a course switch's warm-up) ends in the same
#                      frame in every run (2026-11-19, native/exact-det: without it the main page's thumbnails started
#                      at copy 136 or 138 by Aurora's pace, 10-140 sums differing). The live fade of a course switch
#                      takes a field a copy under lockstep (app_races.c fade_now).
#   --env NAME=VALUE   one more variable for the program (through WSLENV), e.g. GFX_TEX_WRITES=0; repeatable
#   --cold             an empty Aurora cache [the cache of menu-dev's newest build copied, when its DLLs are the run's]
#   --name RUN         the run's name [the date and time]
#   --no-demo          no `--race-from race.win --demo`: the race comes from the program args after -- (a launch
#                      file: -- --config D:/.../f2.json); --course and --seed then mean nothing
#
# What a run does:
#   1. Asks owner.sh whether the owner plays. Never a stop (since 2026-11-14): it only picks the number of game slots
#      (step 3). A check that could not be made (owner.sh exit 2) is asked again every 2 min, WINCHECK_WAIT_MIN minutes
#      at most (default 60).
#   2. A new folder D:\FZero\wincheck-runs\RUN: the program (+ .pdb), the DLLs, race.win, the menu's fonts and a
#      throwaway copy of an Aurora cache. Nothing else on the PC is written; nothing of the owner's is used in place.
#   3. Takes a game slot: at most WINCHECK_SLOTS (default 8) test games of wincheck.sh run at once on the PC, of all
#      agents together; WINCHECK_SLOTS_OWNER (default 3) while owner.sh says the owner's game runs (2026-11-19: up to 3
#      test games per agent, about 8 in all). A slot is a lock file ~/projects/mode-notes/game-slot-N.lock (N from 1 to
#      WINCHECK_SLOTS) held with flock until the game ends; a run takes the first free one, and only while fewer than the
#      count are held, counted when the run starts (runs already going when the owner starts a game go on). None: it
#      tries again every 5 s (WINCHECK_WAIT_MIN minutes at most) and says so every 2 min. A run with a lower
#      WINCHECK_SLOTS counts only the first ones. --paced runs also go one at a time (paced-run.lock, taken before the
#      slot): four paced at once drew 15-99 of 492 frames each (step 5's numbers), two at once one 461 of 492.
#      Then the run gate as before (check-gate.lock, game-runs.lock): a publish's start check still runs alone on the
#      GPU. Other scripts' games (exact-gate.sh, seam-*.sh) take no slot.
#      Then it runs under the house locks, hidden (RECOMP_NO_SHOW=1, AURORA_HIDDEN_WINDOW=1), muted (--mute,
#      SDL_AUDIODRIVER=dummy), SDL_JOYSTICK_HIDAPI_GAMECUBE=0, stdin closed. The cap (TMO s, default 170) is on the
#      game process itself (timeout -k 5 on piconet-native.exe), and --frames ends the run before it. A program left
#      running after the cap is stopped by its exact PID (its path inside this run's folder).
#   4. Moves the pictures and the log into WINCHECK_OUT/RUN (~/projects/mode-notes/wincheck/RUN): run.txt, pics/ (written
#      opaque: the picture's alpha dropped, as a player's F12 screenshot, so no viewer shows its kept cells white), sheet.png
#      (a contact sheet), sums.csv (--sums), info.txt (what ran) and result.txt (the summary below).
#   5. Prints PASS or FAIL by the start check's rule (start-check.sh): the program exits 0 at its own frame limit; Aurora took in at least
#      90% of the copies the program sent and drew at least 95% of what it took in, with stopped 0 failed 0 fatal 0.
#      Also: every picture asked for was taken. Then the frame and timing lines.
#      --paced: there the 90%/95% are a measure of pace, and a busy PC makes them fall short with a sound build (the
#      cold-start runs of 2026-11-19, ~/projects/coldstart/README.md: 6 of 6 FAIL, 36-83% drawn, the unchanged build
#      too, at WSL load 17-23 on the PC's 16 threads, while the GPU was 12-43% busy, as in passing runs: 18-60%). So a
#      paced run reads the PC's CPU use through the game's run (Windows' \Processor(_Total)\% Processor Time, every 2 s:
#      cpu.csv, cpu.txt), and a shortfall with a mean of BUSY_CPU (90) % or more is "PASS (pace not measured: PC busy,
#      load ...)", not FAIL. 90%: the numbers of 2026-11-19 18:35-18:38 (menu-dev b1eff29b, --frames 600, warm, no
#      shots): a paced run beside a lockstep run drew every frame at 75% and at 93% (0 catch-ups), and two paced runs
#      one after the other (paced-run.lock) at 91% and 83% (0 catch-ups after copy 60): a busy PC alone does not break
#      the pace, and a shortfall below 90% is the build's: FAIL. At 90% or more the PC (8 cores, 16
#      threads) has no thread free most of the run, as WSL load over 16 means (the cold-start runs), and the run cannot
#      tell. The GPU's use is no measure of it: the four paced runs at once stalled at 52-58% CPU with the GPU at
#      435 MHz, 17% busy. Any other fault (exit, cap, stopped/failed/fatal, pictures) is FAIL whatever the load, and
#      lockstep keeps the rule as it is: the game waits for Aurora, so a shortfall there is a real fault.
#
# The Windows run folder stays (the run can be started again from it); D:\FZero\wincheck-runs is throwaway: delete
# old runs by their literal path. Linux/WSL (lavapipe) is not a picture check: its GPU is a CPU rasteriser and has
# drawn faults of its own (a black machine on 2026-11-14).
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
OWNER_SH=${OWNER_SH:-$here/owner.sh}
OUT=$(realpath -m "${WINCHECK_OUT:-$HOME/projects/mode-notes/wincheck}")   # (absolute: gpu.csv is written from /tmp)
# WINCHECK_RUNS=NAME: the run folders under D:\FZero\NAME instead (an agent's own throwaway root)
RUNS=/mnt/d/FZero/${WINCHECK_RUNS:-wincheck-runs}; RUNS_W='D:\FZero\'${WINCHECK_RUNS:-wincheck-runs}
. "$here/land-lib.sh"   # (current_build, aur_name: menu-dev's builds layout)
. "$here/testgame-lib.sh"   # (staging, game slots, the run gate and locks, the end of a program left: shared with the driver's testgame.sh)
RACE=${RACE:-$HOME/projects/mode-notes/land/inputs/race.win}   # nsim-a1-1's snap-before-1L.win (land.sh's inputs)
FONTS=${FONTS:-$HOME/projects/mode-notes/land/inputs/fonts}
DISC=${DISC:-D:/FZero/F-Zero GX (USA).iso}   # the owner's ISO, read in place (read only; app/README.md "A disc image read in place"); the extracted folder D:/FZero/release-060/work/extracted/GFZE01 gives the same bytes
TMO=${TMO:-170}
WAIT_MIN=${WINCHECK_WAIT_MIN:-60}
SLOTS=${WINCHECK_SLOTS:-8} SLOTS_OWNER=${WINCHECK_SLOTS_OWNER:-3}   # (step 3: game slots, all of them / while the owner plays)
SLOTDIR=$HOME/projects/mode-notes
# MD: menu-dev's newest complete build (menu-dev itself while it is flat); RT (read only: its DLLs copied; the program
# needs an Aurora with AURORA_FEATURE_DECODED, 0.6.1's has none); the warm cache: WARM=DIR (its DLLs and its aur\),
# else menu-dev's newest build and the cache it names (testgame-lib.sh tg_defaults)
tg_defaults
BUSY_CPU=90   # (step 5, --paced: the PC's mean CPU use in % from which a pace shortfall is not the build's)
DLLS="aurora-present.dll SDL3.dll VCRUNTIME140.dll VCRUNTIME140_1.dll
      MSVCP140.dll MSVCP140_ATOMIC_WAIT.dll libpng16.dll zlib1.dll"

say() { echo "wincheck: $*"; }
TG_WHO=wincheck
die() { say "$*"; exit 1; }

if [ "${1:-}" = --compare ]; then
  [ $# -eq 3 ] || die "--compare A B (two runs in $OUT)"
  exec python3 "$here/wincheck.py" compare "$OUT/$2" "$OUT/$3"
fi

# --- arguments
SRC=${1:?"wincheck.sh EXE|DIR [options] [-- program args]; wincheck.sh --compare A B"}; shift
FRAMES=1800 SHOTS= COURSE= SEED=1 MENU=on LOCKSTEP=1 BLOCKING=0 SUMS=0 WHOLE=0 DRAWN=0 PACED=0 COLD=0 NAME= AUR=
XENV=()
while [ $# -gt 0 ]; do
  case $1 in
    --aurora) AUR=${2:?}; shift 2;;
    --frames) FRAMES=${2:?}; shift 2;;
    --shots) SHOTS=${2:?}; shift 2;;
    --course) COURSE=${2:?}; shift 2;;
    --seed) SEED=${2:?}; shift 2;;
    --menu) MENU=${2:?}; shift 2;;
    --lockstep) LOCKSTEP=1 PACED=0; shift;;
    --free) LOCKSTEP=0 PACED=0; shift;;
    --paced) LOCKSTEP=0 PACED=1; shift;;
    --blocking) BLOCKING=1; shift;;
    --sums) SUMS=1; shift;;
    --exact) LOCKSTEP=1 PACED=0 BLOCKING=1 SUMS=1 WHOLE=1 DRAWN=1; shift;;
    --env) case ${2:-} in [A-Za-z_]*=*) XENV+=("$2");; *) die "--env NAME=VALUE";; esac; shift 2;;
    --cold) COLD=1; shift;;
    --name) NAME=${2:?}; shift 2;;
    --no-demo) DEMO=0; shift;;
    --) shift; break;;
    *) die "unknown option $1 (program args go after --)";;
  esac
done
case $FRAMES in ''|*[!0-9]*) die "--frames N";; esac
case $MENU in on|off) ;; *) die "--menu on|off";; esac
case $SLOTS:$SLOTS_OWNER in [1-9]*:[1-9]*) case $SLOTS$SLOTS_OWNER in *[!0-9]*) die "WINCHECK_SLOTS, WINCHECK_SLOTS_OWNER: numbers from 1";; esac;;
  *) die "WINCHECK_SLOTS, WINCHECK_SLOTS_OWNER: numbers from 1";; esac
NAME=${NAME:-$(date +%m%d-%H%M%S)}
case $NAME in *[!A-Za-z0-9._-]*|.*) die "--name: letters, digits, . _ - only";; esac
# paced, the run takes FRAMES/59.94 s plus the start: keep it inside the cap (and the house's ~3 min)
[ $PACED = 0 ] || [ $LOCKSTEP = 1 ] || [ "$FRAMES" -le $(( (TMO - 20) * 5994 / 100 )) ] \
  || die "--frames $FRAMES paced takes longer than the ${TMO} s cap allows ($(( (TMO - 20) * 5994 / 100 )) at most)"

if [ -f "$SRC" ]; then EXE=$SRC
elif [ -f "$SRC/piconet-native.exe" ]; then EXE=$SRC/piconet-native.exe
elif [ -f "$SRC/win/piconet-native.exe" ]; then EXE=$SRC/win/piconet-native.exe
else die "no piconet-native.exe at $SRC, $SRC/ or $SRC/win/"; fi
EXE=$(cd "$(dirname "$EXE")" && pwd)/$(basename "$EXE")

# default pictures: 16 copies from 30 to about the run's end (the boot shows nothing for ~110 frames)
[ -n "$SHOTS" ] || [ $PACED = 0 ] || SHOTS=none
if [ "$SHOTS" = none ]; then SHOTLIST=
elif [ -z "$SHOTS" ]; then
  last=$(( FRAMES - 130 )); [ $last -ge 60 ] || last=60
  SHOTS=$(python3 -c "import sys; a,b=30,$last; print(','.join(str(a+(b-a)*i//15) for i in range(16)))")
fi
[ "$SHOTS" = none ] || SHOTLIST=$(python3 "$here/wincheck.py" shots "$SHOTS") \
  || die "--shots: N, A-B or A-B/S, comma-separated, or none"

D=$RUNS/$NAME; DW="$RUNS_W\\$NAME"; R=$OUT/$NAME
[ ! -e "$D" ] || die "run $NAME exists: $DW (pick another --name)"
[ ! -e "$R" ] || die "run $NAME exists: $R"

# --- 1. the owner
tg_owner 2>&1 || exit 1

# --- 2. the run folder
mkdir -p "$D/aur" "$D/pics" "$R/pics" || die "cannot make $D or $R"
tg_stage "$D" "$EXE" "$AUR" 2>&1 || exit 1
[ $SUMS = 0 ] || grep -a -q AURORA_TEST_PICTURE_SUMS "$D/aurora-present.dll" \
  || say "this aurora-present.dll has no picture sums (the 0.6.1 one): only the shots can be compared" \
         "(D:\\FZero\\aurora-dlcache\\rt-memo (c559667) has them: --aurora /mnt/d/FZero/aurora-dlcache/rt-memo)"
cp -p "$RACE" "$D/race.win" || die "copy race.win"
[ $MENU = off ] || { mkdir -p "$D/fonts" && cp -rp "$FONTS/." "$D/fonts/"; } || die "copy the fonts"
cache=cold; [ $COLD = 1 ] || tg_warm "$D" "$D/aur"

ARGS=(--disc "$DISC" --mute --log --frames "$FRAMES"
      --aurora "$DW\\aurora-present.dll" --aurora-data aur)
[ -z "$SHOTLIST" ] || ARGS+=(--shots "$DW\\pics\\s:$SHOTLIST")
[ "${DEMO:-1}" = 0 ] || ARGS+=(--race-from race.win --demo)
[ $PACED = 0 ] || ARGS+=(--show)
[ $MENU = off ] || ARGS+=(--menu fonts)
[ -z "$COURSE" ] || ARGS+=(--demo-course "$COURSE")
[ -z "$SEED" ] || ARGS+=(--demo-seed "$SEED")
ARGS+=("$@")
ENV=("${TG_ENV[@]}" GFX_AURORA_STATS=1)
WSLV=$TG_WSLENV:GFX_AURORA_STATS
[ $LOCKSTEP = 0 ] || { ENV+=(AURORA_TEST_LOCKSTEP=1); WSLV+=:AURORA_TEST_LOCKSTEP; }
[ $BLOCKING = 0 ] || { ENV+=(AURORA_DRAWS_BLOCKING=1); WSLV+=:AURORA_DRAWS_BLOCKING; }
[ $SUMS = 0 ] || { ENV+=("AURORA_TEST_PICTURE_SUMS=$DW\\sums.csv"); WSLV+=:AURORA_TEST_PICTURE_SUMS; }
[ $WHOLE = 0 ] || { ENV+=(APP_TEST_RACES_WHOLE=1); WSLV+=:APP_TEST_RACES_WHOLE; }
[ $DRAWN = 0 ] || { ENV+=(GFX_AURORA_WAIT_DRAWN=1); WSLV+=:GFX_AURORA_WAIT_DRAWN; }
# Motion Blur ON in every check (its default is off since 2026-11-22; the references are blurred): AURORA_MBLUR=1 unless an
# --env AURORA_MBLUR=VALUE says otherwise; `--env AURORA_MBLUR=` (empty) leaves it unset: the program's own default
mb=1; for e in "${XENV[@]}"; do case $e in AURORA_MBLUR=*) mb=;; esac; done
[ -z "$mb" ] || { ENV+=(AURORA_MBLUR=1); WSLV+=:AURORA_MBLUR; }
for e in "${XENV[@]}"; do [ "$e" = AURORA_MBLUR= ] && continue; ENV+=("$e"); WSLV+=:${e%%=*}; done
mode=$([ $PACED = 1 ] && echo "paced (hidden window, 59.94/s)" || { [ $LOCKSTEP = 1 ] && echo lockstep || echo free; })
[ $BLOCKING = 0 ] || mode="$mode, draws blocking"
[ $SUMS = 0 ] || mode="$mode, picture sums"
[ $WHOLE = 0 ] || mode="$mode, background loads whole"
[ $DRAWN = 0 ] || mode="$mode, each frame decoded before the next"
[ -z "$mb" ] || mode="$mode, AURORA_MBLUR=1 (wincheck's own)"
[ ${#XENV[@]} = 0 ] || mode="$mode, ${XENV[*]}"
{
  echo "run      $NAME  $(date '+%Y-%m-%d %H:%M:%S')"
  echo "program  $EXE  sha256 $(sha256sum "$EXE" | cut -c1-16)"
  echo "aurora   ${AUR:-$RT/aurora-present.dll}  sha256 $(sha256sum "$D/aurora-present.dll" | cut -c1-16)"
  echo "cache    $cache"
  echo "fzr      ${fzrfrom:-none}"
  echo "mode     $mode; menu $MENU; course ${COURSE:-drawn}; seed ${SEED:-host clock}; frames $FRAMES; cap ${TMO} s"
  echo "folder   $DW"
  echo "command  ${ENV[*]} piconet-native.exe ${ARGS[*]}"
} > "$R/info.txt"
sed 's/^/  /' "$R/info.txt" | grep -v '^  command'

# --- 3. the run: a game slot, then the cap on the game process itself
PFD=
if [ $PACED = 1 ]; then   # one paced run at a time (step 3): its pace is measured with no other paced game presenting
  exec {PFD}>> "$SLOTDIR/paced-run.lock" || die "cannot open $SLOTDIR/paced-run.lock"
  flock -n "$PFD" || { say "waiting for the paced run before this one to end (one paced run at a time)"
    flock -w $(( WAIT_MIN * 60 )) "$PFD" || die "gave up after $WAIT_MIN min: another paced run holds $SLOTDIR/paced-run.lock"; }
fi
tg_wait_slot 2>&1 || exit 1   # (the slot: a lock file ~/projects/mode-notes/game-slot-N.lock held on fd SFD)
say "running $FRAMES frames, $mode"
t1=$(date +%s.%N)
# The GPU's power state through the run (nvidia-smi, when the PC has it): a run can settle at low clocks (P3, 0.8-2 GHz
# instead of P0 2.8 GHz; the driver's clocking, every GPU pass 2-4x slower) and is then no cost measurement (gpu.csv)
smi=; if command -v nvidia-smi.exe > /dev/null; then
  (exec {SFD}>&-; [ -z "$PFD" ] || exec {PFD}>&-; cd /tmp && exec timeout $((TMO + 15)) nvidia-smi.exe --query-gpu=timestamp,pstate,clocks.gr,utilization.gpu,clocks_throttle_reasons.active \
     --format=csv,noheader,nounits -lms 500 > "$R/gpu.csv" 2> /dev/null) & smi=$!
fi
# The PC's CPU through the run (--paced: step 5's busy PC): Windows' total, one value every 2 s, stamped with this
# side's clock (the WSL clock runs at its own rate, so it is compared only with itself: started.txt and the end), ended
# by cpu.stop in the run folder (or the cap)
cpu=; if [ $PACED = 1 ]; then
  (exec {SFD}>&-; [ -z "$PFD" ] || exec {PFD}>&-; cd /tmp && timeout $((TMO + 15)) powershell.exe -NoProfile -Command "Get-Counter -Counter '\Processor(_Total)\% Processor Time' -SampleInterval 2 -Continuous | ForEach-Object { if (Test-Path '$DW\cpu.stop') { exit }; [int]\$_.CounterSamples[0].CookedValue }" 2> /dev/null \
     | while IFS= read -r v; do printf '%(%s)T %s\n' -1 "${v%$'\r'}"; done > "$R/cpu.csv") & cpu=$!
fi
# The run gate: a publish's start check takes check-gate.lock and game-runs.lock alone, so no test game shares the
# GPU with it (start checks failed on frames drawn while several agents' games ran, 2026-11-15/16). A run waits at
# the gate while a check is waiting or running, then runs beside other test runs (game-runs.lock shared).
tg_hold_locks 2>&1 || exit 1
(cd "$D" && sh -c 'date +%s > started.txt && exec "$@"' sh \
   env "${ENV[@]}" WSLENV="$WSLV" timeout -k 5 "$TMO" ./piconet-native.exe "${ARGS[@]}" < /dev/null > run.txt 2>&1)
rc=$?
tg_release_locks
tend=$(date +%s)
secs=$(echo "$(date +%s.%N) - $t1" | bc | sed 's/^\./0./' | cut -c1-6)
tg_end_left "$DW" 2>&1   # (the cap was hit and the program outlived the interop: stopped by exactly this run's PID)

[ -z "$smi" ] || { [ "$(ps -o comm= -p $smi 2>/dev/null)" = timeout ] && kill $smi; wait $smi 2>/dev/null; }
exec {SFD}>&-; [ -z "$PFD" ] || exec {PFD}>&-   # the game slot (and the paced turn): free for the next run
busy_pc=
if [ -n "$cpu" ]; then
  : > "$D/cpu.stop"; wait $cpu 2> /dev/null   # (ends at its next sample, 2 s at most; the cap otherwise)
  load=$(awk -v a="$(cat "$D/started.txt" 2> /dev/null || echo "$tend")" -v b="$tend" '$1 >= a && $1 <= b && $2 ~ /^[0-9]+$/ { n++; s += $2; if ($2 > m) m = $2 } END { if (n) printf "%.0f %d %d", s / n, n, m }' "$R/cpu.csv")
  wsl=$(cut -d' ' -f1 /proc/loadavg)
  if [ -n "$load" ]; then
    read -r lmean ln lmost <<< "$load"
    echo "cpu      the PC's CPU use through the game's run: mean $lmean%, most $lmost% ($ln samples, 2 s each); WSL load $wsl" > "$R/cpu.txt"
    [ "$lmean" -lt $BUSY_CPU ] || busy_pc="load $lmean% CPU (mean of $ln samples; ${BUSY_CPU}% or more is busy), WSL load $wsl"
  else echo "cpu      not measured (no samples in cpu.csv)" > "$R/cpu.txt"; fi
fi

# --- 4. collect
cp -p "$D/run.txt" "$R/run.txt"
mv "$D/pics/"*.png "$R/pics/" 2>/dev/null
[ ! -f "$D/sums.csv" ] || cp -p "$D/sums.csv" "$R/sums.csv"
python3 "$here/wincheck.py" opaque "$R" > /dev/null || say "the shots keep their alpha"   # (as a player's F12 shot: RGB)
python3 "$here/wincheck.py" sheet "$R" > /dev/null || say "no contact sheet"

# --- 5. the summary
python3 "$here/wincheck.py" result "$R" "$rc" "$secs" "$FRAMES" "$SHOTLIST" "$TMO" "$PACED" "$busy_pc" | tee "$R/result.txt"
[ ! -s "$R/cpu.txt" ] || tee -a "$R/result.txt" < "$R/cpu.txt"
[ ! -s "$R/gpu.csv" ] || awk -F', *' '$4 + 0 >= 10 { n++; if ($2 == "P0") p++; c[n] = $3 } END { if (n) { asort(c); printf "gpu      P0 in %d%% of the %d busy samples, clock median %d MHz%s\n", 100 * p / n, n, c[int((n + 1) / 2)], (p < 0.9 * n ? ": low clocks for part of the run (the driver'"'"'s power state): GPU costs not comparable" : "") } }' \
  "$R/gpu.csv" | tee -a "$R/result.txt"
grep -q '^wincheck .*: PASS' "$R/result.txt"
