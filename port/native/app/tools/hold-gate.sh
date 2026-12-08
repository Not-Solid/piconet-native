#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# hold-gate.sh BUILD [BUILD_B]: the forced-hold gate ("pair14"). A 30-seat race of the lobby on a LOCAL server (never
# play.piconet.live or a Fly stack) whose relay clock runs slow against the host's, so both games hold frames
# (schedule.cpp CatchUpOrHold's held frame: RestoreTo(step, step - 1), the rollback worker's BasesHere), then each
# game's recording played back natively. Playback never holds a frame, so the playback gates (exact-gate.sh, the
# forced-rollback replays) never reach this path: on 2026-11-05 a rollback-worker change passed every playback gate
# and still desynced a race forced to hold (a held frame's RestoreTo freed undo entries a deferred Take pointed at).
# Whoever changes the rollback worker, the schedule (CatchUpOrHold) or the undo log runs this once. It is not one of
# land.sh's gates (land-gates.txt).
#
# BUILD: a Linux piconet-native (the file, or a build-fast.sh OUT with linux/piconet-native). Two games of it (or of
# BUILD and BUILD_B: then the server's --builds-together names both) race 28 bots:
#   1. The test server: a piconet-service checkout's prebuilt Online.Server.dll (SERVICE), from the run's own small
#      folder, on PORT/PORT+1, --no-announce, 2 laps on course 1, short votes, --allow-ai-inputs (the bots' and the
#      autopilot's "AI drives" record), --clock-rate CLOCKRATE (0.96); stopped by its exact PID.
#   2. The two natives, Linux headless (no window, muted, SDL_JOYSTICK_HIDAPI_GAMECUBE=0, throwaway PICONET_DOCUMENTS
#      and PICONET_LOCALAPPDATA), --demo then --lobby, each seat driven by the core's autopilot, debug.testLagMs LAG
#      (160) and jitterMs JITTER (15), the core's trace on; the player's default rollback settings (per-machine
#      rollback and the rollback worker on). Paced at 59.94 (--lobby), FRAMES (10000) and a 178 s cap
#      (in the runs of 2026-11-17 both games ended at the cap, exit 124, well after their race: not judged).
#      TRACE=1 also writes the native trace (--trace: trace.csv and its states, ~0.6 GB a game) for tools/simcompare.py.
#   3. BOTS (28) bots (Online.Bots --ai --clock-rate CLOCKRATE) once both games are in the lobby: 30 seats.
#   4. Each game's recording (USER/native-race/replays) played by the same program in a fresh process (a launch
#      file's "replay", no scrubber), its trace on.
# Passes (exit 0) only when: each game ran the race and held more than HOLD_FLOOR (30) frames (the race summary's
# held=, so a run whose clock never forced a hold cannot pass); the rollback worker adopted jobs in each; no fault,
# no desync line in either game's log or the server's; each recording plays back "N of M steps compared with the
# recording, 0 differed" (N at least 3000); each race's trace equals its playback's over every step both ran (each
# step's last line: the run the game kept; the worker's adopted steps leave theirs, kind W); and the two games' traces
# are equal over every step both ran. STATES='[0, 9000]' also
# traces the machines' states (traceStates, ~0.5 GB a game) and compares them.
# hold-gate.sh --check RUNDIR: judges a run folder again (no race).
#
# Run folder: HOLD_RUNS/RUN (default ~/projects/mode-notes/land/logs/hold-gate-TIME), a new name each run (~2 MB without
# TRACE or STATES; each game's program is a hard link of the build where it can be); nothing is deleted. Each side's
# folder (A/, B/) keeps log.txt, the race's core-trace.csv, race.fzrp, play.txt and play-core-trace.csv.
# Taken from: the scratchpad's rbw2/netrun30.sh (the race: 28 bots, lag/jitter, CLOCKRATE on server and bots),
# netrace/server.sh (the server's start), nativeland/native.sh (a native of the lobby: its flags and base.json) and
# rbw2/nrun.sh (the playback), as used for README-rollback.md's forced-hold rows; the judging and the playback's
# launch file as seam-online.sh's.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
LAND_WHO=hold-gate
. "$here/land-lib.sh"
SERVICE=${SERVICE:-$HOME/projects/integ-061/piconet-service}
DISC=${DISC:-/mnt/d/FZero/release-060/work/extracted/GFZE01}
PORT=${PORT:-47960}; LAG=${LAG:-160}; JITTER=${JITTER:-15}; BOTS=${BOTS:-28}; CLOCKRATE=${CLOCKRATE:-0.96}
FRAMES=${FRAMES:-10000}; PLAY_FRAMES=${PLAY_FRAMES:-12000}; HOLD_FLOOR=${HOLD_FLOOR:-30}
# SERVER_ARGS: more words for the server, after the gate's own (a later word wins), e.g. "--cpu-fill always --course 5"
# with BOTS=8: computer racers fill the seats the bots leave (a race with players and computer racers: lanes, 2026-11-21)
read -r -a SERVER_MORE <<< "${SERVER_ARGS:-}"
fail=0
ok() { say "ok: $*"; }
bad() { say "FAILED: $*"; fail=1; }

# judge D: the checks above on run folder D (A/, B/, server/)
judge() {
  local D=$1 s log race held adopted bases sum flt pl n m k cmp
  for s in A B; do
    [ -f "$D/$s/log.txt" ] || { bad "$s: no log ($D/$s/log.txt)"; continue; }
    log=$(tr -d '\r' < "$D/$s/log.txt")
    sum=$(grep -a -m1 -o 'race summary: .*' <<< "$log")
    held=$(grep -a -o ' held=[0-9]*' <<< "$sum" | tail -1 | cut -d= -f2)
    [ -n "$held" ] || held=$(grep -a -o 'caught up [0-9]*, held [0-9]*' <<< "$log" | tail -1 | sed 's/.* //')
    # (the race's own worker lines: the last before its summary; the core's sessions before and after it have theirs)
    race=$(sed -n '1,/race summary: /p' <<< "$log")
    adopted=$(grep -a -o 'rollback worker S2: .* jobs [0-9]* ([^)]*), adopted [0-9]*' <<< "$race" | tail -1 | sed 's/.* //')
    bases=$(grep -a 'rollback worker S2: W ' <<< "$race" | tail -1 | grep -a -o 'bases made at the hook (a held frame) [0-9]*' | awk '{ n += $NF } END { print n + 0 }')
    say "$s: exit $(cat "$D/$s/rc.txt" 2>/dev/null || echo none); $(grep -a -o 'rollbacks=[0-9]* depth=[^ ]* catchups=[0-9]* held=[0-9]*' <<< "$sum" | tail -1)"
    [ -n "$sum" ] || bad "$s: no race summary line (the race did not run to its end)"
    [ -n "$held" ] && [ "$held" -gt "$HOLD_FLOOR" ] && ok "$s held $held frames (floor $HOLD_FLOOR)" \
      || bad "$s held ${held:-no} frames, not more than $HOLD_FLOOR: the hold was not forced"
    [ -n "$adopted" ] && [ "$adopted" -gt 0 ] && ok "$s: the rollback worker adopted $adopted jobs (bases made at a held frame: ${bases:-0})" \
      || bad "$s: the rollback worker adopted ${adopted:-no} jobs (is it on?)"
    flt=$(grep -a -m1 -i -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)|desync|was refused' <<< "$log" | cut -c1-200)
    [ -z "$flt" ] && ok "$s: no fault, no desync line" || bad "$s: $flt"
    if [ -f "$D/$s/play.txt" ]; then
      pl=$(tr -d '\r' < "$D/$s/play.txt" | grep -a -m1 -o 'playback: [0-9]* of [0-9]* steps compared with the recording, [0-9]* differed')
      read -r n m k <<< "$(sed 's/playback: \([0-9]*\) of \([0-9]*\) steps compared with the recording, \([0-9]*\) differed/\1 \2 \3/' <<< "$pl")"
      [ -n "$pl" ] && [ "$k" = 0 ] && [ "$n" -ge 3000 ] && ok "$s's recording played back: ${pl#playback: }" \
        || bad "$s's recording played back: ${pl:-no playback line} ($D/$s/play.txt)"
      flt=$(tr -d '\r' < "$D/$s/play.txt" | grep -a -m1 -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)' | cut -c1-200)
      [ -z "$flt" ] || bad "$s's playback: $flt"
    else
      bad "$s: no playback ($D/$s/play.txt)"
    fi
    if [ -f "$D/$s/core-trace.csv" ] && [ -f "$D/$s/play-core-trace.csv" ]; then
      cmp=$(python3 -I - "$D/$s/core-trace.csv" "$D/$s/play-core-trace.csv" <<'EOF'
import os, struct, sys
def last_runs(p):
    last = {}
    for l in open(p):
        f = l.strip().split(',')
        if len(f) >= 4 and f[0].isdigit():
            last[int(f[0])] = (f[2], f[3])
    return last
a, b = last_runs(sys.argv[1]), last_runs(sys.argv[2])
both = sorted(set(a) & set(b))
dif = [s for s in both if a[s] != b[s]]
def states(p):   # traceStates: a 16-byte head (magic, step, kind, size) then the record; each step's last kept
    d = {}
    with open(p, 'rb') as f:
        while True:
            h = f.read(16)
            if len(h) < 16:
                break
            _, step, _, size = struct.unpack('>IIII', h)
            d[step] = f.read(size)
    return d
sa, sb = sys.argv[1] + '.states', sys.argv[2] + '.states'
st, st_ok = "no states traced", True
if os.path.exists(sa) and os.path.exists(sb):
    x, y = states(sa), states(sb)
    common = sorted(set(x) & set(y))
    sd = [k for k in common if x[k] != y[k]]
    st_ok = bool(common) and not sd
    st = f"states equal over {len(common)} steps" if st_ok else f"states DIFFER in {len(sd)} of {len(common)} steps" + (f" (first at step {sd[0]})" if sd else "")
w = sum(1 for l in open(sys.argv[1]) if ',W,' in l)
word = "OK" if len(both) >= 3000 and not dif and st_ok else "BAD"
print(f"{word} the race's trace and its playback's: {len(both)} steps both ran ({w} of the race's lines are the rollback "
      f"worker's), {len(dif)} checksums differ" + (f" (first at step {dif[0]})" if dif else "") + f"; {st}")
EOF
)
      case $cmp in OK*) ok "$s: ${cmp#OK }";; *) bad "$s: ${cmp#BAD }";; esac
    else
      bad "$s: no trace of the race or of its playback"
    fi
  done
  if [ -f "$D/A/core-trace.csv" ] && [ -f "$D/B/core-trace.csv" ]; then
    cmp=$(python3 -I - "$D/A/core-trace.csv" "$D/B/core-trace.csv" <<'EOF'
import sys
def last_runs(p):
    last = {}
    for l in open(p):
        f = l.strip().split(',')
        if len(f) >= 4 and f[0].isdigit():
            last[int(f[0])] = (f[2], f[3])
    return last
a, b = last_runs(sys.argv[1]), last_runs(sys.argv[2])
both = sorted(set(a) & set(b))
dif = [s for s in both if a[s] != b[s]]
print(("OK" if len(both) >= 3000 and not dif else "BAD") + f" the two games' traces: {len(both)} steps both ran, "
      f"{len(dif)} checksums differ" + (f" (first at step {dif[0]})" if dif else ""))
EOF
)
    case $cmp in OK*) ok "${cmp#OK }";; *) bad "${cmp#BAD }";; esac
  fi
  if [ -f "$D/server/server.log" ]; then
    flt=$(grep -a -m1 -i desync "$D/server/server.log" | cut -c1-200)
    [ -z "$flt" ] && ok "the server logged no desync" || bad "the server: $flt"
  else
    bad "no server log"
  fi
}

if [ "${1:-}" = --check ]; then
  D=${2:?"hold-gate.sh --check RUNDIR"}; [ -d "$D" ] || die "no run folder $D"
  judge "$D"
  [ $fail = 0 ] && say "PASS ($D)" || say "FAIL ($D)"
  exit $fail
fi

exe_of() {
  if [ -f "$1" ]; then echo "$1"; elif [ -f "$1/linux/piconet-native" ]; then echo "$1/linux/piconet-native"
  elif [ -f "$1/piconet-native" ]; then echo "$1/piconet-native"; fi
}
A_EXE=$(exe_of "${1:?"hold-gate.sh BUILD [BUILD_B] | --check RUNDIR"}"); B_EXE=$(exe_of "${2:-$1}")
[ -n "$A_EXE" ] && [ -n "$B_EXE" ] || die "no Linux piconet-native at ${1} ${2:-}"
SERVER=$SERVICE/net/src/Online.Server/bin/Debug/net10.0/Online.Server.dll
BOTS_DLL=$SERVICE/net/src/Online.Bots/bin/Debug/net10.0/Online.Bots.dll
[ -f "$SERVER" ] && [ -f "$BOTS_DLL" ] || die "no built Online.Server/Online.Bots under $SERVICE"
[ -d "$DISC" ] || [ -f "$DISC" ] || die "no disc at $DISC"
RUN=${RUN:-hold-gate-$(date +%Y%m%d-%H%M%S)}
case $RUN in hold-gate-[A-Za-z0-9._-]*) ;; *) die "RUN is hold-gate-NAME";; esac
D=${HOLD_RUNS:-$LAND_HOME/logs}/$RUN
[ ! -e "$D" ] || die "$D exists (a new RUN each time)"
(exec 3<> "/dev/tcp/127.0.0.1/$PORT") 2>/dev/null && die "port $PORT is taken (PORT=...)"
mkdir -p "$D/server" || die "cannot make $D"
cp -p "$LAND_INPUTS/race.win" "$D/race.win" && cp -rp "$LAND_INPUTS/bundle" "$D/bundle" || die "cannot copy the land inputs"
build_of() { local s; s=$(sha1sum "$1" | cut -c1-40); echo "$s/$s/$s"; }
TOGETHER=()
if ! cmp -s "$A_EXE" "$B_EXE"; then
  { echo "$(build_of "$A_EXE") linux"; echo "$(build_of "$B_EXE") linux2"; } > "$D/server/builds.txt"
  TOGETHER=(--builds-together builds.txt)
fi
say "run $D: A $A_EXE, B $B_EXE; relay clock $CLOCKRATE, lag $LAG / jitter $JITTER, $BOTS bots"

# 1. the server (from its own small folder; its PID is the dotnet process's: exec)
(cd "$D/server" && exec dotnet "$SERVER" --name hold-gate --control-port "$PORT" --relay-port $((PORT + 1)) --no-announce \
   --laps 2 --course 1 --vote-seconds 5 --choose-seconds 5 --allow-ai-inputs --clock-rate "$CLOCKRATE" "${TOGETHER[@]}" "${SERVER_MORE[@]}" \
   > server.log 2>&1) &
spid=$!
for _ in $(seq 60); do (exec 3<> "/dev/tcp/127.0.0.1/$PORT") 2>/dev/null && break; sleep 1; done
kill -0 "$spid" 2>/dev/null && (exec 3<> "/dev/tcp/127.0.0.1/$PORT") 2>/dev/null || die "the server did not start ($D/server/server.log)"
stop_server() {   # (its exact PID, once its command line says it is this run's server)
  ps -p "$spid" -o args= 2>/dev/null | grep -q -F -- "Online.Server.dll --name hold-gate --control-port $PORT " && kill "$spid"
  wait "$spid" 2>/dev/null; say "server $spid stopped"
}

# 2. the two natives
native() {   # native SIDE EXE: a game of the lobby in D/SIDE
  local s=$1 d=$D/$1
  mkdir -p "$d/user" "$d/docs" "$d/local" && { ln "$2" "$d/piconet-native" 2>/dev/null || cp -p "$2" "$d/piconet-native"; } || return 1
  printf '{"about": "hold-gate: a race of the lobby forced to hold", "widescreen": true,\n "debug": {"autopilot": true, "trace": "%s/core-trace.csv", "testLagMs": %s, "jitterMs": %s%s}}\n' \
    "$d" "$LAG" "$JITTER" "${STATES:+, \"traceStates\": $STATES}" > "$d/base.json"
  (cd "$d" && "${LOCKS[@]}" env SDL_JOYSTICK_HIDAPI_GAMECUBE=0 SDL_AUDIODRIVER=dummy PICONET_DOCUMENTS="$d/docs" \
     PICONET_LOCALAPPDATA="$d/local" timeout -k 5 178 ./piconet-native --disc "$DISC" --race-from "$D/race.win" --demo --mute \
     --frames "$FRAMES" --bundle "$D/bundle" --config base.json --user-dir "$d/user" --lobby "ws://127.0.0.1:$PORT/ws" \
     --lobby-name "HOLD-$s" ${TRACE:+--trace "$d/trace.csv"} < /dev/null > log.txt 2>&1; echo $? > rc.txt)
}
native A "$A_EXE" & apid=$!
native B "$B_EXE" & bpid=$!
# 3. the bots, once both games are in the lobby
for _ in $(seq 160); do
  grep -a -q 'status: Lobby' "$D/A/log.txt" 2>/dev/null && grep -a -q 'status: Lobby' "$D/B/log.txt" 2>/dev/null && break
  kill -0 "$apid" 2>/dev/null && kill -0 "$bpid" 2>/dev/null || break; sleep 1
done
timeout -k 5 170 dotnet "$BOTS_DLL" --server "ws://127.0.0.1:$PORT/ws" --count "$BOTS" --build "$(build_of "$A_EXE")" --line 0.7 \
  --start-voters "$BOTS" --expect $((BOTS + 2)) --no-checksums --frames 9000 --timeout 165 --ai --clock-rate "$CLOCKRATE" \
  > "$D/server/bots.log" 2>&1 &
cpid=$!
wait "$apid"; wait "$bpid"; wait "$cpid"; say "bots: exit $?"
stop_server

# 4. each recording in a fresh process
play() {   # play SIDE
  local d=$D/$1 rec
  rec=$(find "$d/user" "$d/docs" -name '*.fzrp' 2>/dev/null | head -1)
  [ -n "$rec" ] || { say "$1: the race left no recording"; return 1; }
  cp -p "$rec" "$d/race.fzrp" && mkdir -p "$d/play-user" "$d/play-docs" "$d/play-local" || return 1
  printf '{"about": "hold-gate: the recording played", "bundle": "%s/bundle", "widescreen": true,\n "replay": {"file": "%s/race.fzrp", "scrubber": false},\n "debug": {"trace": "%s/play-core-trace.csv"%s}}\n' \
    "$D" "$d" "$d" "${STATES:+, \"traceStates\": $STATES}" > "$d/play.json"
  (cd "$d" && "${LOCKS[@]}" env SDL_JOYSTICK_HIDAPI_GAMECUBE=0 SDL_AUDIODRIVER=dummy PICONET_DOCUMENTS="$d/play-docs" \
     PICONET_LOCALAPPDATA="$d/play-local" timeout -k 5 175 ./piconet-native --disc "$DISC" --config play.json \
     --user-dir "$d/play-user" --mute --frames "$PLAY_FRAMES" < /dev/null > play.txt 2>&1)
}
play A & a2=$!; play B & b2=$!; wait "$a2"; wait "$b2"

judge "$D"
[ $fail = 0 ] && say "PASS ($D)" || say "FAIL ($D)"
exit $fail
