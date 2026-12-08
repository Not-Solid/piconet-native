#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# seam-check.sh EXE|DIR [CASE...]: races started from the menu behind the demo (app_direct.c "A race of the menu's behind
# the demo") are the same races as their launch texts in a fresh process. One scripted run per landing that touches how a
# race is set up (land.sh's exact gate covers launch files and the demo only). Headless on Windows as exact-gate.sh's
# runs: no Aurora, no window, muted, SDL_JOYSTICK_HIDAPI_GAMECUBE=0, its own data folder, the disc image read in place,
# a 170 s cap on each game process, under the house locks and the run gate.
#
# Cases (all when none is named):
#   solo      Solo > RACE > START (course 1, seed 7, 1 lap), handed back after step 600, then RETRY: two races in one
#             process, each prepared before its START (the RACE page's, then RETRY's on the page after the race). Each race's launch text (APP_RACE_LAUNCH_OUT) is raced in a fresh process: the trace and the
#             states (--trace) of each must be byte-equal over the steps both ran. The player has an emblem
#             (~/projects/mode-notes/land/inputs/emblem.gci as data/emblem/emblem.gci): each race must set it up
#             on its seat (the cars are made at the intro's end, in the shown race; a race whose cars are made in
#             the background sets none up: menu_emblem.c), and still be its fresh twin's race, which has none.
#   practice  Solo > PRACTICE > the second mode > START, against its launch text in a fresh process, the same way;
#             prepared before START as the RACE page's race is.
#   replays   each of the landing's replays (~/projects/mode-notes/land/inputs/replays: recorded by earlier builds;
#             SEAM_REPLAYS=DIR plays every .fzrp of DIR instead, e.g. the release corpus; SEAM_REPLAY_FRAMES the
#             menu run's bound, 9000: a recording longer than ~8300 steps needs more to reach its end)
#             played from the Replays page (with its scrubber): the core's own check against the recording must say
#             "N of N steps compared with the recording, 0 differed". The replay readies itself to its GO behind the
#             demo: it must wait "at its GO", and its cars, made there, get their emblems in its first frame shown
#             (EMBLEM_TEST_GCI gives seats 0 and 3 the landing's emblem: "2 seats' emblems set up" after the cut).
#             It opens paused on its first step (app_replays.c "The replay's start"): the scrubber is asked to stand
#             at its GO, before the cut, and must say "paused at step N" (here after the cut: with no renderer the
#             race waits at its GO without one more frame); the check's playback (APP_REPLAY_END_QUITS) then plays it
#             on by itself from the race's first step (a player presses A; a script: APP_REPLAYS_SCRIPT=F:keys:1).
#   preload   the RACE page's race prepared before START (app_direct.c "A race prepared before START"): the page at
#             rest (its race set up and loaded behind the demo), the course row stepped (that race let go, the next
#             prepared), then START: the cut comes at once, and the race is its launch text's race as in `solo`. The
#             race let go leaves nothing: no summary line, no replay folder, and the race after it is equal.
#   switch    Solo > RACE > START while the demo's own course switch is under way (--demo-frames: its background race
#             loading for the next course when START comes; APP_PRELOAD=0, or the page's race would stand prepared): that race is let go, the menu's race takes its place, and
#             it is its launch text's race as in `solo`.
#   shown     a replay played from the Replays page with the picture on: a hidden window and Aurora (RT's DLLs,
#             default those of D:\FZero\menu-dev's newest build, read only), on the clock. From PLAY to its GO no picture gap of a second or
#             more (the demo stays shown and moving), no field that showed nothing, and no cut that waited out a
#             warm-up's cap. (The other cases have no renderer, so no warm-up and no
#             cover of the menu's: the 3.2 s stand at PLAY of 2026-11-17 passed them all.)
#   end       Solo > RACE > START raced to its end (1 lap, the game's AI on the player's seat: APP_RACE_AUTOPILOT=1; the
#             pad's A on the results, FZGX_PAD): the results are left, the race hands back, and the game's own save
#             after the results is not started: no call of the memory card in the whole run (APP_CARD_LOG=1), so no
#             card message over the race's end and nothing written to the player's record ("After every race the
#             memory card is missing window comes up", 2026-11-17: no case raced a race to its results before).
# Every case also wants every race of its run to run alone (app_alone.h: past its GO no other race, no Garage job, no
# music of the menu's; the log's "alone:" lines), every race set up for the Wide Screen picture (the log's "picture:" lines: the
# screen option and one chase camera aspect for the demo's races and the menu's alike),
# "it loads behind the demo" and a cut in the log (the new path was the one taken), no fault, and
# the start's line (app_seam.h) with 0 fields that showed nothing; and every way back to the menu in the run with the
# demo loaded behind the race's fade (its own line with 0 fields that showed nothing).
# Prints a line a check and PASS or FAIL; exit 0 only when all pass. Run folders: D:\FZero\land-runs\seam-CASE (made
# again each run, deleted after a pass). An online race needs a server: NETRACE.md's set-up, not this script.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
LAND_WHO=seam-check
. "$here/land-lib.sh"
RUNS=/mnt/d/FZero/land-runs   # (land-lib.sh safe_rmdir's throwaway folder: this script's runs are seam-CASE)
MADE=()
DISC=${DISC:-D:/FZero/F-Zero GX (USA).iso}
SRC=${1:?"seam-check.sh EXE|DIR [solo practice replays preload switch end shown]"}; shift
if [ -f "$SRC" ]; then EXE=$SRC; elif [ -f "$SRC/piconet-native.exe" ]; then EXE=$SRC/piconet-native.exe
elif [ -f "$SRC/win/piconet-native.exe" ]; then EXE=$SRC/win/piconet-native.exe; else die "no piconet-native.exe at $SRC"; fi
CASES=("$@"); [ ${#CASES[@]} -gt 0 ] || CASES=(solo practice replays preload switch end shown)
mkdir -p "$RUNS" || die "cannot make $RUNS"
fail=0
ok() { say "ok: $*"; }
bad() { say "FAILED: $*"; fail=1; }

# folder NAME: a new run folder with the program, the demo's window, the fonts and the bundle
folder() {
  local d=$RUNS/$1
  MADE+=("$d")
  safe_rmdir "$d"; mkdir -p "$d/data" || return 1
  cp -p "$EXE" "$d/piconet-native.exe" && cp -p "$LAND_INPUTS/race.win" "$d/race.win" && cp -rp "$LAND_INPUTS/fonts" "$d/fonts" \
    && cp -rp "$LAND_INPUTS/bundle" "$d/bundle"
}
# game NAME LOG FRAMES ENV... -- ARGS...: one run in NAME's folder (ENV: NAME=VALUE, handed through WSLENV)
game() {
  local d=$RUNS/$1 log=$2 f=$3; shift 3
  local envs=(RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 APP_INST_STRICT=1) w=
  while [ $# -gt 0 ] && [ "$1" != -- ]; do envs+=("$1"); shift; done
  shift
  for e in "${envs[@]}"; do w+="${e%%=*}/w:"; done
  (cd "$d" && flock -s "$LAND_NOTES/check-gate.lock" flock -s "$LAND_NOTES/game-runs.lock" "${LOCKS[@]}" env "${envs[@]}" WSLENV="${w%:}" \
     timeout -k 5 170 ./piconet-native.exe --disc "$DISC" --data data --mute --log --frames "$f" "$@" < /dev/null > "$log" 2>&1)
  local rc=$?
  stop_left "$d"
  return $rc
}
menu_args() { echo --race-from race.win --demo --demo-seed 1 --menu fonts --menu-script script.txt --bundle bundle; }
# the log of a menu run: the new path taken, no fault, no field without a picture at a start
menu_log() {
  local n=$1 log=$RUNS/$1/log.txt starts=$2
  local behind cuts flt blank
  behind=$(grep -a -c 'it loads behind the demo' "$log"); cuts=$(grep -a -c 'races: the cut [0-9]* at copy' "$log")
  [ "$behind" -ge "$starts" ] && [ "$cuts" -ge "$starts" ] && ok "$n: $behind starts loaded behind the demo, $cuts cuts" \
    || bad "$n: $behind of $starts starts loaded behind the demo, $cuts cuts ($(winpath "$log"))"
  flt=$(tr -d '\r' < "$log" | grep -a -m1 -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)|was refused' | cut -c1-160)
  [ -z "$flt" ] || bad "$n: $flt"
  # (every start counts: a replay readies itself to its GO behind the demo, and the way back to the menu loads the demo
  # behind the race's fade: app_direct.c)
  blank=$(tr -d '\r' < "$log" | grep -a '^app: start: ' | grep -a -v -c '; 0 fields showed nothing' || true)
  [ "${blank:-0}" = 0 ] || bad "$n: $blank starts had fields that showed nothing: $(tr -d '\r' < "$log" | grep -a '^app: start: ' | grep -a -v -m1 '; 0 fields showed nothing' | cut -c1-140)"
  # the picture every race of the run was set up for (app_step.c picture_said, once a race at its step 30): the screen
  # option Wide Screen and one chase camera aspect for them all, the first demo race's (set up in the shown arena). A
  # race set up in the background without the screen option has Normal's cameras: "the 4:3 bug"
  local pics normal aspects
  pics=$(tr -d '\r' < "$log" | grep -a -c '^app: picture: '); normal=$(tr -d '\r' < "$log" | grep -a '^app: picture: ' | grep -a -v -c '(Wide Screen)')
  aspects=$(tr -d '\r' < "$log" | grep -a '^app: picture: ' | sed 's/.*aspect //' | sort -u | tr '\n' ' ')
  [ "$pics" -ge 2 ] && [ "$normal" = 0 ] && [ "$(wc -w <<< "$aspects")" = 1 ] && ok "$n: $pics races, each set up for Wide Screen, the chase camera's aspect ${aspects% }" \
    || bad "$n: the picture of its $pics races: $normal not set up for Wide Screen, the chase cameras' aspects $aspects($(tr -d '\r' < "$log" | grep -a '^app: picture: ' | grep -a -v -m1 '(Wide Screen)' | cut -c1-150))"
  # a real race runs alone (app_alone.h, the owner's rule of 2026-11-17): each race of the run says once, a second and
  # a half after it was shown and past its GO, that nothing else lives (no other race, no Garage job running, no music
  # of the menu's), and never that something does (BROKEN; the way back's demo near the end is the one exception)
  local alone broken shown
  shown=$(tr -d '\r' < "$log" | grep -a -c '^app: alone: .* is the shown race'); alone=$(tr -d '\r' < "$log" | grep -a -c '^app: alone: .* nothing else runs')
  broken=$(tr -d '\r' < "$log" | grep -a -c '^app: alone: BROKEN')
  [ "$shown" -ge "$starts" ] && [ "$alone" -ge "$starts" ] && [ "$broken" = 0 ] \
    && ok "$n: $alone of $shown races ran alone ($(tr -d '\r' < "$log" | grep -a -m1 -o 'nothing else runs (.*' | cut -c20-150)" \
    || bad "$n: $shown races shown, $alone said they ran alone at their GO, $broken faults: $(tr -d '\r' < "$log" | grep -a -m1 '^app: alone: BROKEN' | cut -c1-220)"
  # (a way back made the old way, the demo set up in the race's arena, says "handed back: the demo again" alone; a run
  # that ends before its race's title request has made none)
  local old_way behind_back
  old_way=$(tr -d '\r' < "$log" | grep -a -c '^app: the race from the menu handed back: the demo again$'); behind_back=$(tr -d '\r' < "$log" | grep -a -c 'the demo again, loaded behind the race.s fade')
  [ "$old_way" = 0 ] && { [ "$behind_back" = 0 ] || ok "$n: $behind_back ways back to the menu, the demo loaded behind the race's fade each time"; } \
    || bad "$n: $old_way ways back to the menu set the demo up in the race's place (the old way; $behind_back loaded it behind the race's fade)"
}
# twin NAME K FRAMES: the K-th race of NAME's menu run against its launch text in a fresh process (trace and states)
twin() {
  local n=$1 k=$2 f=$3 d=$RUNS/$1 l
  # (the K-th race shown is the core's L-th entered: a race prepared before its START and let go took a number too)
  l=$(tr -d '\r' < "$d/log.txt" | grep -a -o 'race [0-9]* from the menu is the shown race' | sed -n "${k}p" | cut -d' ' -f2)
  [ -n "$l" ] && [ -f "$d/launch-$l.json" ] || { bad "$n: no launch text of race $k (the race was not asked)"; return; }
  game "$n" "fresh-$k.txt" "$f" -- --config "launch-$l.json" --trace "$(winpath "$d")\\fresh-$k.csv" \
    || { bad "$n: race $k's fresh start: exit $? ($(winpath "$d")\\fresh-$k.txt)"; return; }
  local out
  out=$(python3 -I - "$d/trace.csv" "$d/fresh-$k.csv" "$k" <<'EOF'
import os, sys
def read(p):
    lines = [l.strip() for l in open(p) if l.strip()]
    segs, prev = [], None
    for i, l in enumerate(lines):
        step = int(l.split(',')[0])
        if prev is None or step <= prev:
            segs.append([])
        segs[-1].append(i)
        prev = step
    return lines, segs
menu, fresh, k = sys.argv[1], sys.argv[2], int(sys.argv[3])
ml, ms = read(menu)
fl, fs = read(fresh)
# (the menu run's trace: the demo, race 1, the demo after it, race 2, ...: the step word starts again at each)
seg = 2 * k - 1
if len(ms) <= seg or len(fs) != 1:
    print(f"BAD the menu run's trace has {len(ms)} parts (the demo first, then a race and a demo in turn), the fresh start's {len(fs)}"); sys.exit()
a, b = ms[seg], fs[0]
# (a race handed back, APP_RACE_HANDBACK_AT: its last line is taken after the hand-back's own end, the race clock 0)
if len(ms) > seg + 1 and ml[a[-1]].endswith(',0') and len(a) > 1:
    a = a[:-1]
n = min(len(a), len(b))
td = [j for j in range(n) if ml[a[j]] != fl[b[j]]]
rec = os.path.getsize(menu + '.states') // len(ml)
if rec * len(ml) != os.path.getsize(menu + '.states') or rec * len(fl) != os.path.getsize(fresh + '.states'):
    print("BAD the states files are not a whole record a trace line"); sys.exit()
sd, first = 0, None
with open(menu + '.states', 'rb') as x, open(fresh + '.states', 'rb') as y:
    x.seek(a[0] * rec); y.seek(b[0] * rec)
    for j in range(n):
        if x.read(rec) != y.read(rec):
            sd += 1
            first = j if first is None else first
word = "OK" if n >= 300 and not td and not sd else "BAD"
print(f"{word} {n} steps compared with its launch text in a fresh process: trace {len(td)} differ"
      + (f" (first at step {td[0]})" if td else "") + f", states {sd} differ" + (f" (first at step {first})" if sd else ""))
EOF
)
  case $out in OK*) ok "$n: race $k: ${out#OK }";; *) bad "$n: race $k: ${out#BAD }";; esac
}

for c in "${CASES[@]}"; do
  case $c in
  solo)
    folder seam-solo || die "cannot make the run folder"
    [ -f "$LAND_INPUTS/emblem.gci" ] || die "solo: no $LAND_INPUTS/emblem.gci (a GameCube emblem file of the game's: the player's emblem)"
    mkdir -p "$RUNS/seam-solo/data/emblem" && cp -p "$LAND_INPUTS/emblem.gci" "$RUNS/seam-solo/data/emblem/emblem.gci" || die "cannot copy the emblem"
    # the main page: SOLO, RACE, down to START; after the first race's hand-back the page's RETRY
    printf '%s\n' '400 a' '410 -' '470 a' '480 -' '540 d' '550 -' '570 d' '580 -' '600 d' '610 -' '630 d' '640 -' '700 a' '710 -' \
      '2700 a' '2710 -' > "$RUNS/seam-solo/script.txt"
    game seam-solo log.txt 4600 APP_RACE_SEED=7 APP_RACE_LAPS=1 APP_RACE_HANDBACK_AT=600 APP_RACE_LAUNCH_OUT=launch -- \
      $(menu_args) --trace "$(winpath "$RUNS/seam-solo")\\trace.csv" || bad "seam-solo: exit $?"
    menu_log seam-solo 2
    emb=$(tr -d '\r' < "$RUNS/seam-solo/log.txt" | grep -a -c "^emblem: 1 seats' emblems set up, 1 emblems (0 refused")
    [ "$emb" = 2 ] && ok "seam-solo: the player's emblem set up on their seat in both races" \
      || bad "seam-solo: the player's emblem was set up in $emb of 2 races ($(winpath "$RUNS/seam-solo")\\log.txt)"
    # (both were prepared before their START: the RACE page's while it stood at rest, RETRY's on the page after the race)
    go=$(tr -d '\r' < "$RUNS/seam-solo/log.txt" | grep -a -c 'is asked for: the race prepared before its START')
    [ "$go" = 2 ] && ok "seam-solo: both races were prepared before their START (the RACE page's and RETRY's)" \
      || bad "seam-solo: $go of 2 races were asked as the race prepared before START ($(winpath "$RUNS/seam-solo")\\log.txt)"
    twin seam-solo 1 2400; twin seam-solo 2 2400;;
  practice)
    folder seam-practice || die "cannot make the run folder"
    # SOLO, down to PRACTICE, into it, the second mode, START
    printf '%s\n' '400 a' '410 -' '470 d' '480 -' '500 d' '510 -' '530 d' '540 -' '560 d' '570 -' '620 a' '630 -' \
      '700 d' '710 -' '730 d' '740 -' '800 s' '810 -' > "$RUNS/seam-practice/script.txt"
    game seam-practice log.txt 3000 APP_RACE_SEED=7 APP_RACE_LAPS=1 APP_RACE_LAUNCH_OUT=launch -- \
      $(menu_args) --trace "$(winpath "$RUNS/seam-practice")\\trace.csv" || bad "seam-practice: exit $?"
    menu_log seam-practice 1
    mode=$(tr -d '\r' < "$RUNS/seam-practice/log.txt" | grep -a -m1 -o "Practice's mode .*; it loads" | cut -c1-60)
    [ -n "$mode" ] && ok "practice: ${mode%; it loads}" || bad "practice: the race asked has no mode"
    # (prepared before START as the RACE page's race: the first mode's while the page stood on it, let go at the cursor's
    # move, then the second mode's, raced from START)
    pre=$(tr -d '\r' < "$RUNS/seam-practice/log.txt" | grep -a -c "a race from the menu is prepared before its START.*Practice's mode")
    go=$(tr -d '\r' < "$RUNS/seam-practice/log.txt" | grep -a -c 'is asked for: the race prepared before its START')
    [ "$pre" -ge 1 ] && [ "$go" = 1 ] && ok "practice: $pre practices prepared before START, the last raced from START" \
      || bad "practice: $pre practices prepared before START, $go asked as the race prepared (1 wanted)"
    twin seam-practice 1 2400;;
  replays)
    for r in "${SEAM_REPLAYS:-$LAND_INPUTS/replays}"/*.fzrp; do
      n=seam-replay-$(basename "$r" .fzrp)
      folder "$n" || die "cannot make the run folder"
      mkdir -p "$RUNS/$n/data/replays" && cp -p "$r" "$RUNS/$n/data/replays/" || die "cannot copy $r"
      # the main page: down to REPLAYS (past CREATE), into it, PLAY
      printf '%s\n' '400 d' '410 -' '430 d' '440 -' '460 d' '470 -' '490 d' '500 -' '520 a' '530 -' '620 a' '630 -' > "$RUNS/$n/script.txt"
      [ -f "$LAND_INPUTS/emblem.gci" ] && cp -p "$LAND_INPUTS/emblem.gci" "$RUNS/$n/emblem.gci" || die "replays: no $LAND_INPUTS/emblem.gci"
      game "$n" log.txt "${SEAM_REPLAY_FRAMES:-9000}" APP_REPLAY_END_QUITS=1 EMBLEM_TEST_GCI=emblem.gci EMBLEM_TEST_SEATS=0,3 -- $(menu_args) || bad "$n: exit $?"
      menu_log "$n" 1
      # (asked to stand at its GO, before its cut; paused; the check's playback then plays on by itself from the race's first step)
      asked=$(tr -d '\r' < "$RUNS/$n/log.txt" | sed -n '1,/races: the cut 1 at copy/p' | grep -a -c 'at its GO: the scrubber is asked to stand on the race.s first step')
      stood=$(tr -d '\r' < "$RUNS/$n/log.txt" | sed -n "1,/the check's playback plays on/p" | grep -a -m1 -o 'scrubber: paused at step [0-9]*')
      on=$(tr -d '\r' < "$RUNS/$n/log.txt" | grep -a -m1 -o "the check's playback plays on to the replay's end from step [0-9]*")
      [ "$asked" = 1 ] && [ -n "$stood" ] && [ -n "$on" ] && ok "$n: asked to stand at its GO before its cut, ${stood#scrubber: }; $on" \
        || bad "$n: it did not open paused on its first step: asked at its GO before its cut $asked times (1 wanted); ${stood:-no \"scrubber: paused\" line}; ${on:-the playback was never played on} ($(winpath "$RUNS/$n")\\log.txt)"
      atgo=$(tr -d '\r' < "$RUNS/$n/log.txt" | grep -a -c 'races: the background race is ready at its GO')
      emb=$(tr -d '\r' < "$RUNS/$n/log.txt" | sed -n '/races: the cut 1 at copy/,$p' | grep -a -m1 -o "^emblem: [0-9]* seats' emblems set up")
      [ "$atgo" = 1 ] && [ "$emb" = "emblem: 2 seats' emblems set up" ] && ok "$n: it waited at its GO behind the demo; $emb in its first frame shown" \
        || bad "$n: waited at its GO $atgo times (1 wanted); after the cut: ${emb:-no emblems set up} ($(winpath "$RUNS/$n")\\log.txt)"
      dif=$(tr -d '\r' < "$RUNS/$n/log.txt" | grep -a -o -m1 'playback: [0-9]* of [0-9]* steps compared with the recording, [0-9]* differed')
      case $dif in *", 0 differed") ok "$n: $dif";; *) bad "$n: ${dif:-no \"playback: N of M steps compared\" line} ($(winpath "$RUNS/$n")\\log.txt)";; esac
    done;;
  preload)
    folder seam-preload || die "cannot make the run folder"
    d=$RUNS/seam-preload
    # SOLO, RACE, the page at rest; the course row stepped right; at rest again; down to START
    printf '%s\n' '400 a' '410 -' '470 a' '480 -' '620 r' '630 -' '760 d' '770 -' '790 d' '800 -' '820 d' '830 -' '850 d' '860 -' \
      '900 a' '910 -' > "$d/script.txt"
    game seam-preload log.txt 2800 APP_RACE_SEED=7 APP_RACE_LAPS=1 APP_RACE_HANDBACK_AT=600 APP_RACE_LAUNCH_OUT=launch -- \
      $(menu_args) --trace "$(winpath "$d")\\trace.csv" || bad "seam-preload: exit $?"
    menu_log seam-preload 1
    log=$(tr -d '\r' < "$d/log.txt")
    # (up to the race's hand-back: on the page after it RETRY's race is prepared in turn)
    upto=$(sed -n '1,/the race from the menu hands back/p' <<< "$log")
    pre=$(grep -a -c 'a race from the menu is prepared before its START' <<< "$upto"); let=$(grep -a -c 'is let go (its core ended in its own arena' <<< "$upto")
    go=$(grep -a -c 'is asked for: the race prepared before its START (it waits at its first picture)' <<< "$log")
    [ "$pre" = 2 ] && [ "$let" = 1 ] && [ "$go" = 1 ] && ok "preload: 2 races prepared, the first let go after it was set up, the second raced from START" \
      || bad "preload: $pre races prepared (2 wanted), $let let go after their set-up (1), $go asked while waiting at their first picture (1)"
    left=$(grep -a -c -E 'race summary|recording .*written' <<< "$(sed -n '1,/is asked for: the race prepared before its START/p' <<< "$log")")
    [ "$left" = 0 ] && [ ! -e "$d/data/replays" ] && ok "preload: the race let go left no summary and no recording" \
      || bad "preload: the race let go left something ($left summary or recording lines before START; data/replays $([ -e "$d/data/replays" ] && echo there || echo none))"
    first=$(grep -a -m1 '^app: start: Solo race: ' <<< "$log" | sed -n 's/.*the first picture \([0-9]*\) ms after the ask.*/\1/p')
    [ -n "$first" ] && ok "preload: START to the race's first picture $first ms" || bad "preload: no start line of the race"
    twin seam-preload 1 2400;;
  switch)
    folder seam-switch || die "cannot make the run folder"
    # as solo's first race; the demo's own switch is asked at its step 685, some 17 frames before START (the menu's frame 700 is the demo's step ~702)
    printf '%s\n' '400 a' '410 -' '470 a' '480 -' '540 d' '550 -' '570 d' '580 -' '600 d' '610 -' '630 d' '640 -' '700 a' '710 -' \
      > "$RUNS/seam-switch/script.txt"
    game seam-switch log.txt 2600 APP_PRELOAD=0 APP_RACE_SEED=7 APP_RACE_LAPS=1 APP_RACE_HANDBACK_AT=600 APP_RACE_LAUNCH_OUT=launch -- \
      $(menu_args) --demo-frames "${SEAM_SWITCH_AT:-685}" --trace "$(winpath "$RUNS/seam-switch")\\trace.csv" || bad "seam-switch: exit $?"
    menu_log seam-switch 1
    took=$(tr -d '\r' < "$RUNS/seam-switch/log.txt" | grep -a -m1 -o 'races: the background race (race #[0-9]*, [a-z ]*) is dropped: a race from the menu takes its place')
    [ -n "$took" ] && ok "switch: ${took#races: }" \
      || bad "switch: START did not come while the course switch's race was loading (no \"is dropped: a race from the menu takes its place\" line; SEAM_SWITCH_AT moves the switch)"
    twin seam-switch 1 2400;;
  end)
    folder seam-end || die "cannot make the run folder"
    d=$RUNS/seam-end
    # as solo's race; the pad's A every 40 fields from field 3600 on (the race's last minute and its results pages)
    printf '%s\n' '400 a' '410 -' '470 a' '480 -' '540 d' '550 -' '570 d' '580 -' '600 d' '610 -' '630 d' '640 -' '700 a' '710 -' > "$d/script.txt"
    pad=0:0; for f in $(seq 3600 40 5000); do pad+=",$f:100,$((f + 6)):0"; done
    game seam-end log.txt 4800 APP_RACE_SEED=7 APP_RACE_LAPS=1 APP_RACE_AUTOPILOT=1 APP_CARD_LOG=1 "FZGX_PAD=$pad" -- $(menu_args) || bad "seam-end: exit $?"
    menu_log seam-end 1
    log=$(tr -d '\r' < "$d/log.txt")
    left=$(grep -a -c 'the player left the results; stopping' <<< "$log"); back=$(grep -a -c 'the demo again, loaded behind the race.s fade' <<< "$log")
    [ "$left" = 1 ] && [ "$back" = 1 ] && ok "end: the race was raced to its results, left there and handed back" \
      || bad "end: the results were left $left times (1 wanted), the race handed back $back times (1) ($(winpath "$d")\\log.txt)"
    calls=$(grep -a -c '^app: card: CARD' <<< "$log"); held=$(grep -a -c "card: the game's save after the results is not taken" <<< "$log")
    saved=$(grep -a -c '^progress: the game saved to the card' <<< "$log")
    [ "$calls" = 0 ] && [ "$held" = 1 ] && [ "$saved" = 0 ] && ok "end: the game's save after the results was not started: no memory card call, nothing written to the record" \
      || bad "end: the game's save after the results: $calls memory card calls (0 wanted: $(grep -a -m1 '^app: card: CARD' <<< "$log")), the step held $held times (1), the record written $saved times (0)";;
  shown)
    RTD=${RT:-$(current_build /mnt/d/FZero/menu-dev)}   # (menu-dev's newest build: land-lib.sh, the builds layout)
    has_dlls "$RTD" || die "shown: no Aurora runtime in $RTD (RT=DIR)"
    r=$LAND_INPUTS/replays/m283.fzrp
    folder seam-shown || die "cannot make the run folder"
    d=$RUNS/seam-shown
    mkdir -p "$d/data/replays" "$d/aur" && cp -p "$r" "$d/data/replays/" || die "cannot copy $r"
    for f in $DLLS; do cp -p "$RTD/$f" "$d/" || die "copy $f"; done
    printf '%s\n' '400 d' '410 -' '430 d' '440 -' '460 d' '470 -' '490 d' '500 -' '520 a' '530 -' '620 a' '630 -' > "$d/script.txt"
    game seam-shown log.txt 1500 GFX_AURORA_STATS=1 -- $(menu_args) --show \
      --aurora "$(winpath "$d")\\aurora-present.dll" --aurora-data aur || bad "seam-shown: exit $?"
    menu_log seam-shown 1
    line=$(tr -d '\r' < "$d/log.txt" | grep -a -m1 '^app: start: replay: ')
    gap=$(sed -n 's/.*the longest picture gap \([0-9]*\)\.[0-9]* ms.*/\1/p' <<< "$line"); go=$(sed -n 's/.*; to GO \([0-9]*\) ms.*/\1/p' <<< "$line")
    cap=$(tr -d '\r' < "$d/log.txt" | grep -a -c 'races: the coming race is warm after .*(its cap')
    [ -n "$gap" ] && [ -n "$go" ] && [ "$gap" -lt 1000 ] && [ "$cap" = 0 ] \
      && ok "shown: the replay from PLAY to its GO: $go ms, the longest picture gap $gap ms, no warm-up ran to its cap" \
      || bad "shown: the replay's start: ${line:-no \"start: replay\" line with a GO} (the longest picture gap ${gap:-?} ms, to GO ${go:-?} ms, $cap warm-ups ran to their cap; $(winpath "$d")\\log.txt)";;
  *) die "unknown case $c";;
  esac
done
if [ $fail = 0 ]; then
  for d in "${MADE[@]}"; do safe_rmdir "$d"; done
  say "PASS"
else
  say "FAIL (the runs are kept in $(winpath "$RUNS"))"
fi
exit $fail
