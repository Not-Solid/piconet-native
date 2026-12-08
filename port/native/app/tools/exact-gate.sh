#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# exact-gate.sh EXE|DIR [--record]: the landing's exactness gate (land.sh runs it on the build it lands).
#
# Each case in exact-gate.tsv (beside this script) is raced by EXE on Windows, headless (no Aurora, no window), muted,
# SDL_JOYSTICK_HIDAPI_GAMECUBE=0, its own data folder, the disc image read in place, under a 170 s cap on the game
# process, three at a time under the house locks and the run gate. A demo ends at its --frames; a replay ends the
# program at its own end (FRAMES is only a bound) and must say "0 steps differed" (the core against the replay's own
# checksums). trace.csv and trace.csv.states must be byte-equal to the references: their SHA-256 are the case's line
# in exact-gate.tsv (committed); the trace.csv files themselves are kept in ~/projects/mode-notes/land/refs/SHA256 to
# show where a run differs (the .states by sum only: a demo's is ~140 MB). The inputs
# (~/projects/mode-notes/land/inputs) must match their SHA-256 in the table too.
#
# A `seat` case is the seat-swap check: the same recording played as seen from another of its player seats
# (FZGX_TEST_REPLAY_SEAT, the core's files_replay.cpp: the cameras, the HUD and the session's own seat are that
# seat's). A race never depends on the seat it is seen from, so the run must say it was seen from that seat, say
# "0 steps differed", and give the trace.csv and trace.csv.states of its `replay` case (the table's sums of the case
# it names; under --record, the sums just recorded). It holds the 2026-11-17 fault: the "explodes when touched" bit of
# a wreck was cleared only for machines the local camera saw, and two games of one online race split.
#
# A `practice` case is a practice recorded and played back: the launch file's match (MATCH, a file of the inputs: one
# player's seat on the test autopilot, CPU seats, a game mode) is raced as a practice for FRAMES frames and recorded,
# then the recording it just wrote is played by the same program. The playback must say "0 steps differed" and give
# the practice's own trace.csv and trace.csv.states byte for byte, and those are the table's sums. A `replay` case
# holds a playback to a recording made long ago; this one holds the recording run to its own playback: what a race
# reads must come from the race or the match, which a playback has too, never from the launch's own words. Two
# faults were of that kind: a mode without CPUs kept the practice's player by Options::practice (67735ccf), and a
# set-up without "rules" gave a seat naming no setting 50 in the practice and 100 in its playback (2026-11-17). The
# gate's match has both shapes: a mode with no `solo` and no `cpus`, a rolling start, no rules, CPU seats naming no
# setting.
#
#   --record   runs the cases and writes the references for EXE: refs/ gets the files, and the table's lines with the
#              new sums are printed (and written to exact-gate.tsv.new beside the table). Use it only for a change
#              that is meant to change a race; say why in the commit that changes exact-gate.tsv.
#
# Run folders: RUNS/CASE, made again each run. RUNS is EXACT_RUNS when it is set: land.sh sets D:\FZero\land-runs for
# its own gates, and a dry run's land-runs-NAME-test. Otherwise it is a folder of this run's own, D:\FZero\land-runs-pPID-test,
# deleted at the end of a pass (kept after a failure, for its logs; the last line names it). Two gates once shared the
# one default folder: on 2026-11-21 one of them deleted another's sx2 cases' files mid-run and failed a landing.
# A wider gate goes in as more case lines here, or as a gate of its own in land-gates.txt.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
LAND_WHO=exact-gate
. "$here/land-lib.sh"
TABLE=$here/exact-gate.tsv
OWN_RUNS=0   # (1: RUNS is this run's own folder, deleted after a pass)
if [ -n "${EXACT_RUNS:-}" ]; then RUNS=$EXACT_RUNS   # (land.sh's, a dry run's, a caller's: one of safe_rmdir's)
else RUNS=/mnt/d/FZero/land-runs-p$$-test; OWN_RUNS=1; fi
DISC=${DISC:-D:/FZero/F-Zero GX (USA).iso}   # the owner's ISO, read in place (read only)
REFS=$LAND_HOME/refs
PAR=${EXACT_PAR:-3}
# EXACT_WITH="CMD WORDS..": each game started through CMD (split on spaces), the program and its words after it, e.g.
# the driver's raw tool, which attaches a driver and adds --driver PORT (handbook/driver.md "Exactness"):
#   EXACT_WITH="python3 -I $here/driver-raw.py --requests FILE --cap 165 --"
# The cases, their words, the references and the verdict are unchanged: the gate then proves that the races are
# byte-equal with that start too. (The game's exit code is the command's: the raw tool returns it.)
read -r -a WITH <<< "${EXACT_WITH:-}"

SRC=${1:?"exact-gate.sh EXE|DIR [--record]"}; RECORD=0
[ "${2:-}" != --record ] || RECORD=1
if [ -f "$SRC" ]; then EXE=$SRC; elif [ -f "$SRC/piconet-native.exe" ]; then EXE=$SRC/piconet-native.exe
else die "no piconet-native.exe at $SRC"; fi
[ -f "$TABLE" ] || die "no $TABLE"
mkdir -p "$RUNS" "$REFS" || die "cannot make $RUNS or $REFS"

# --- the inputs
bad=0
while read -r kind a b _; do
  [ "$kind" = input ] || continue
  s=$(sha256sum "$LAND_INPUTS/$a" 2>/dev/null | cut -d' ' -f1)
  [ "$s" = "$b" ] || { say "input $a: sha256 ${s:-missing}, the table says $b ($LAND_INPUTS/$a)"; bad=1; }
done < <(grep -v -E '^\s*(#|$)' "$TABLE")
[ $bad = 0 ] || die "the inputs differ from the table: nothing run"

# game DIR LOG RC FRAMES TRACE ARGS..: the program in DIR run once (hidden, muted, capped), its exit code into RC
# (SEAT_ENV: a seat case's switch)
game() {
  local d=$1 log=$2 rc=$3 f=$4 trace=$5 try; shift 5
  for try in 1 2; do
  (cd "$d" && flock -s "$LAND_NOTES/game-runs.lock" "${LOCKS[@]}" \
     env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 "${SEAT_ENV[@]}" \
     WSLENV=RECOMP_NO_SHOW/w:AURORA_HIDDEN_WINDOW/w:SDL_AUDIODRIVER/w:SDL_JOYSTICK_HIDAPI_GAMECUBE/w:FZGX_TEST_REPLAY_SEAT/w \
     timeout -k 5 170 "${WITH[@]}" ./piconet-native.exe --disc "$DISC" --data data --mute --log --frames "$f" \
     --trace "$(winpath "$d")\\$trace" "$@" < /dev/null > "$log" 2>&1)
  echo $? > "$d/$rc"
  stop_left "$d"
  # (main 2026-11-22, land-one2: WSL could not start the Windows program, "UtilAcceptVsock ... accept4 failed 110", the
  # log holding nothing else: a launch that never happened is started once more; a race that ran is never rerun)
  if [ "$try" = 1 ] && [ "$(cat "$d/$rc")" != 0 ] && grep -q 'UtilAcceptVsock' "$d/$log" && [ "$(grep -c -v 'UtilAcceptVsock' "$d/$log")" = 0 ]; then
    echo "$(date +%T) the program never started (WSL: $(head -1 "$d/$log" | tr -d '\r')): started once more" >> "$d/launch-retry.txt"
    sleep 5; continue
  fi
  break
  done
}

# run_case NAME FRAMES KIND INPUT [SEED|SEAT]: one run into $RUNS/NAME; prints nothing, leaves log.txt, rc.txt
# (a practice case: its playback after it, play.csv, play-log.txt, play-rc.txt)
run_case() {
  local n=$1 f=$2 kind=$3 in=$4 seed=${5:-1} d=$RUNS/$1 dw args SEAT_ENV=()
  dw=$(winpath "$d")
  safe_rmdir "$d"; mkdir -p "$d/data" || return 1
  cp -p "$EXE" "$d/piconet-native.exe" || return 1
  case $kind in
    demo) cp -p "$LAND_INPUTS/$in" "$d/race.win" || return 1
          args=(--race-from race.win --demo --demo-seed "$seed");;
    replay|seat) [ "$kind" != seat ] || SEAT_ENV=(FZGX_TEST_REPLAY_SEAT="$seed")
          mkdir -p "$d/bundle" && cp -rp "$LAND_INPUTS/bundle/." "$d/bundle/" && cp -p "$LAND_INPUTS/$in" "$d/replay.fzrp" || return 1
          printf '{ "about": "exact-gate %s", "bundle": "%s", "widescreen": true, "replay": { "file": "%s", "scrubber": false } }\n' \
            "$n" "${dw//\\//}/bundle" "${dw//\\//}/replay.fzrp" > "$d/replay.json"
          args=(--config replay.json);;
    practice) mkdir -p "$d/bundle" && cp -rp "$LAND_INPUTS/bundle/." "$d/bundle/" && cp -p "$LAND_INPUTS/$in" "$d/match.json" || return 1
          { printf '{ "about": "exact-gate %s: the practice", "bundle": "%s", "widescreen": true, "debug": { "autopilot": true },\n' \
              "$n" "${dw//\\//}/bundle"
            printf '  "match": { "practice": true, "record": "%s", "match":\n' "${dw//\\//}/practice.fzrp"
            cat "$d/match.json"; printf '} }\n'; } > "$d/practice.json"
          printf '{ "about": "exact-gate %s: its recording played", "bundle": "%s", "widescreen": true, "replay": { "file": "%s", "scrubber": false } }\n' \
            "$n" "${dw//\\//}/bundle" "${dw//\\//}/practice.fzrp" > "$d/replay.json"
          args=(--config practice.json);;
    *) echo "unknown kind $kind" > "$d/log.txt"; echo 99 > "$d/rc.txt"; return 1;;
  esac
  game "$d" log.txt rc.txt "$f" trace.csv "${args[@]}"
  # (a practice's recording played: it ends the program at its own end, the frames are only a bound)
  [ "$kind" != practice ] || game "$d" play-log.txt play-rc.txt $((f + 1500)) play.csv --config replay.json
}

# --- the runs
# (the seat cases last, whatever the table's order: each is judged against its replay case)
mapfile -t CASES < <(grep -v -E '^\s*(#|$)' "$TABLE" | awk '$1 == "demo" || $1 == "replay" || $1 == "practice"'
                     grep -v -E '^\s*(#|$)' "$TABLE" | awk '$1 == "seat"')
[ ${#CASES[@]} -gt 0 ] || die "no cases in $TABLE"
say "$(basename "$EXE") ($(sha256sum "$EXE" | cut -c1-16)): ${#CASES[@]} cases, $PAR at a time"
flock -s "$LAND_NOTES/check-gate.lock" true   # the run gate: wait while a start check waits or runs
t0=$(date +%s); i=0
for c in "${CASES[@]}"; do
  read -r kind name frames in seed_or_t _ <<< "$c"
  seed=1; { [ "$kind" = demo ] || [ "$kind" = seat ]; } && seed=$seed_or_t   # (a seat case: the seat it is seen from)
  run_case "$name" "$frames" "$kind" "$in" "$seed" &
  i=$((i + 1)); [ $((i % PAR)) -ne 0 ] || wait
done
wait
say "runs done in $(( $(date +%s) - t0 )) s"

# --- the verdict
# (a seat case's references are its replay case's: the table's, or under --record the ones this run gives)
declare -A REF_T REF_S
fail=0; NEWT=
for c in "${CASES[@]}"; do
  read -r kind name frames in f5 f6 f7 _ <<< "$c"
  if [ "$kind" = demo ]; then want_t=$f6; want_s=$f7
  elif [ "$kind" = seat ]; then
    want_t=${REF_T[$f6]:-}; want_s=${REF_S[$f6]:-}
    [ -n "$want_t" ] || { say "$name: FAIL: its replay case \"$f6\" is not a replay line of the table (or did not run cleanly)"; fail=1; continue; }
  else want_t=$f5; want_s=$f6; fi
  d=$RUNS/$name; rc=$(cat "$d/rc.txt" 2>/dev/null || echo none)
  t=$(sha256sum "$d/trace.csv" 2>/dev/null | cut -d' ' -f1); s=$(sha256sum "$d/trace.csv.states" 2>/dev/null | cut -d' ' -f1)
  lines=$(wc -l < "$d/trace.csv" 2>/dev/null || echo 0)
  notes=; log=$(tr -d '\r' < "$d/log.txt" 2>/dev/null)
  [ "$rc" = 0 ] || notes="$notes exit $rc;"
  flt=$(grep -a -m1 -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)' <<< "$log" | cut -c1-160)
  [ -z "$flt" ] || notes="$notes $flt;"
  if [ "$kind" = seat ]; then     # the switch took: both of the core's lines name the seat
    [ "$(grep -a -c -E "^core: fzgx: (replay|playing back) .*seen from seat $f5(,|\$)" <<< "$log")" = 2 ] \
      || notes="$notes not seen from seat $f5 (FZGX_TEST_REPLAY_SEAT did not take);"
  fi
  if [ "$kind" = practice ]; then   # the practice ran to its frames and recorded; the rest is its recording's playback
    grep -a -q "^app: $frames frames: the frame limit" <<< "$log" || notes="$notes the practice: no frame-limit line;"
    [ -s "$d/practice.fzrp" ] || notes="$notes the practice wrote no recording;"
    prc=$(cat "$d/play-rc.txt" 2>/dev/null || echo none)
    [ "$prc" = 0 ] || notes="$notes its playback: exit $prc;"
    log=$(tr -d '\r' < "$d/play-log.txt" 2>/dev/null)
    flt=$(grep -a -m1 -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)' <<< "$log" | cut -c1-160)
    [ -z "$flt" ] || notes="$notes its playback: $flt;"
    cmp -s "$d/trace.csv" "$d/play.csv" \
      || notes="$notes its playback's trace differs from the practice's ($(cmp "$d/trace.csv" "$d/play.csv" 2>&1 | head -1 | sed 's/^.*differ: //'));"
    cmp -s "$d/trace.csv.states" "$d/play.csv.states" || notes="$notes its playback's states differ from the practice's;"
  fi
  if [ "$kind" != demo ]; then    # a replay ends the program at its end (the core's stop, exit 0)
    dif=$(grep -a -o -m1 'the replay ended at step [0-9]*; [0-9]* steps differed' <<< "$log")
    case $dif in *"; 0 steps differed") ;; *) notes="$notes replay check: ${dif:-no \"the replay ended\" line};";; esac
    grep -a -q '^app: the core asked the program to stop (exit code 0)' <<< "$log" || notes="$notes no stop at the replay's end (FRAMES too few?);"
  else
    grep -a -q "^app: $frames frames: the frame limit" <<< "$log" || notes="$notes no frame-limit line;"
  fi
  if [ $RECORD = 1 ] && [ "$kind" != seat ]; then
    [ -z "$notes" ] || { say "$name: cannot record:$notes (log $(winpath "$d")\\log.txt)"; fail=1; continue; }
    REF_T[$name]=$t; REF_S[$name]=$s
    cp -p "$d/trace.csv" "$REFS/$t" || die "cannot copy into $REFS"   # the trace only: a demo's .states is ~140 MB
    if [ "$kind" = demo ]; then NEWT+="demo	$name	$frames	$in	$f5	$t	$s"$'\n'
    else NEWT+="$kind	$name	$frames	$in	$t	$s"$'\n'; fi
    say "$name: recorded ($lines trace lines): trace $t, states $s"
    continue
  fi
  [ "$kind" != replay ] || { REF_T[$name]=$want_t; REF_S[$name]=$want_s; }
  where=
  if [ "$t" != "$want_t" ]; then
    where=" trace.csv differs"
    [ -f "$REFS/$want_t" ] && [ -n "$t" ] && where="$where ($(cmp "$REFS/$want_t" "$d/trace.csv" 2>&1 | head -1 | sed 's/^.*differ: //'))"
  fi
  [ "$s" = "$want_s" ] || where="$where trace.csv.states differs"
  [ -z "$where" ] || notes="$notes$where;"
  if [ -z "$notes" ] && [ "$kind" = seat ]; then say "$name: equal to $f6, seen from seat $f5 ($lines trace lines)"
  elif [ -z "$notes" ]; then say "$name: equal ($lines trace lines)"
  else say "$name: FAIL:$notes (run $(winpath "$d"))"; fail=1; fi
done
if [ $RECORD = 1 ]; then
  [ $fail = 0 ] || die "not recorded: a case did not run cleanly, or a seat case differs from its replay case"
  { grep -v -E '^(demo|replay|practice)\s' "$TABLE"; printf '%s' "$NEWT"; } > "$TABLE.new"
  say "recorded; the table with the new sums: $TABLE.new (move it over exact-gate.tsv and commit it with the reason)"
  [ $OWN_RUNS = 0 ] || safe_rmdir "$RUNS"
  exit 0
fi
[ $fail = 0 ] || { [ $OWN_RUNS = 0 ] || say "the run folders are kept for their logs: $(winpath "$RUNS") (delete it when read)"
                  die "FAIL: a race is not byte-equal to its reference (exact-gate.tsv)"; }
say "PASS: ${#CASES[@]} races byte-equal to their references"
[ $OWN_RUNS = 0 ] || { safe_rmdir "$RUNS"; say "this run's own folder deleted ($(winpath "$RUNS"))"; }
