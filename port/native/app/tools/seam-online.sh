#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# seam-online.sh EXE|DIR: a race of the lobby set up behind the demo (app_direct.c "A race of the menu's behind the demo")
# is the race its recording holds. On a LOCAL server only (never play.piconet.live or a Fly stack): NETRACE.md's set-up.
#
#   1. The test server (a piconet-service checkout's prebuilt Online.Server.dll, SERVICE) from a small folder, on
#      PORT/PORT+1, with a stat pack (PACK: the lobby's races carry it), 1 lap on course 1, short votes,
#      --allow-ai-inputs; stopped by its PID.
#   2. The program on Windows, headless as exact-gate.sh's runs (no Aurora, no window, muted, no GC adapter), with
#      --lobby at WSL's own address, its seat driven by the core's autopilot, the core's trace and states on; 9 bots
#      (Online.Bots --ai) fill the lobby, so the match start comes with its seeds and the stat pack.
#   3. The race's recording (USER/native-race/replays) played by the same program in a fresh process (a launch file's
#      "replay", no scrubber) with the trace and states on.
# The race runs on the player's default rollback settings (per-machine rollback and the rollback worker on): a step the
# worker ran leaves its line (kind W) and state at its job's adoption (core instruments.cpp TraceAdopted), so every
# step's last trace line and state record are the run the game kept. (Until 2026-11-17 the worker's steps left no line
# and the race's trace kept their predicted runs: 8 to 15 of ~5000 steps differed from the playback, the recording's
# own checksums all equal; on the start path before the races behind the demo too.) ROLLBACK=off: both off, every late
# input a whole re-run on the game's thread.
# CLOCKRATE=R (e.g. 0.96): the relay's and the bots' clocks against the host's, a race forced to hold frames (the
# rollback worker's gate: playbacks never hold one). PORT and RUN (the run folder's name) let two runs go side by side.
# LAG=MS, JITTER=MS: the game's own test lag (debug.testLagMs: a round trip added to each packet between it and the
# relay) and jitter (debug.jitterMs); LAPS=N, COURSE=N: the server's race (1 lap on course 1 by default); HITS=1: the core's
# hit log (debug.hitLog, hits-race.csv and hits-play.csv beside the server's log) and the image's test logs
# (debug.dump.step past the race: the game's one-shot sounds as `sim: sound` lines of game-log.txt and play-log.txt) of the
# race and of its playback.
# FORCE='{"every": N, "depths": [...]}': the race's own forced rollbacks besides the lag (debug.forceRollback).
# MIXED=EXE_B: a second game, of another build, in the same lobby and race (the server's --builds-together names both:
# 0.7.x players of different builds race together). It runs from D/B with its own copies and launch file (the same lag
# and logs); the run passes only when it ran the race with no fault and no desync line, the server logged no desync, and
# its race trace's checksums equal the first game's over every step both ran (what the two games compare).
# Passes when: the race loaded behind the demo AFTER the match start (the log's order), waited at its gate for the
# relay's go there and was cut to at the go; it ran alone (app_alone.h); the stat pack was
# laid before the racers were made (the core's line: every racer holds its machine's weight from the pack); the race's
# course intro was cut short (an online race starts at the countdown: core.cpp FrameTick; the playback below runs the
# intro whole, so equal steps there also say the intro's length reaches no step); no fault, no
# desync line; the playback says 0 steps differed; and the two traces and states are equal over every step both ran.
# SHOWN=1: the program with the picture on, as seam-check's `shown`: a hidden window and Aurora (RT's DLLs, default those
# of D:\FZero\menu-dev's newest build, read only), the frames on the clock; SHOTS=LIST (wincheck's copy numbers: N,A-B,
# A-B/S) the renderer's own pictures, kept with the logs below (pics/).
# Prints a line a check and PASS or FAIL. Run folders: D:\FZero\land-runs\RUN (seam-online; deleted after a pass) and
# ~/projects/mode-notes/land/logs/RUN-server (the server's, and the game's log.txt as game-log.txt).
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
RUN=${RUN:-seam-online}
case $RUN in seam-online|seam-online-[a-z0-9]*) ;; *) echo "seam-online: RUN is seam-online or seam-online-NAME"; exit 2;; esac
LAND_WHO=$RUN
. "$here/land-lib.sh"
SERVICE=${SERVICE:-$HOME/projects/integ-061/piconet-service}
PACK=${PACK:-$HOME/projects/integ-061/protocol/protocol/packs/gx-unleashed.fzstats}
PORT=${PORT:-47950}
DISC=${DISC:-D:/FZero/F-Zero GX (USA).iso}
SRC=${1:?"seam-online.sh EXE|DIR"}
if [ -f "$SRC" ]; then EXE=$SRC; elif [ -f "$SRC/piconet-native.exe" ]; then EXE=$SRC/piconet-native.exe
elif [ -f "$SRC/win/piconet-native.exe" ]; then EXE=$SRC/win/piconet-native.exe; else die "no piconet-native.exe at $SRC"; fi
SERVER=$SERVICE/net/src/Online.Server/bin/Debug/net10.0/Online.Server.dll
BOTS=$SERVICE/net/src/Online.Bots/bin/Debug/net10.0/Online.Bots.dll
[ -f "$SERVER" ] && [ -f "$BOTS" ] && [ -f "$PACK" ] || die "no built Online.Server/Online.Bots under $SERVICE, or no $PACK"
D=/mnt/d/FZero/land-runs/$RUN; DW=$(winpath /mnt/d/FZero/land-runs)\\$RUN; DU=${DW//\\//}
SD=$LAND_HOME/logs/$RUN-server
ROLL=; [ "${ROLLBACK:-}" != off ] || ROLL='"partialRollback": "off", "rollbackWorker": "off", '
RATE=(); [ -z "${CLOCKRATE:-}" ] || RATE=(--clock-rate "$CLOCKRATE")
fail=0
ok() { say "ok: $*"; }
bad() { say "FAILED: $*"; fail=1; }
safe_rmdir "$D"; mkdir -p "$D/data" "$D/user" "$SD" || die "cannot make the run folders"
cp -p "$EXE" "$D/piconet-native.exe" && cp -p "$LAND_INPUTS/race.win" "$D/race.win" && cp -rp "$LAND_INPUTS/bundle" "$D/bundle" \
  || die "cannot fill $D"
IP=$(ip -4 addr show eth0 | sed -n 's/.*inet \([0-9.]*\).*/\1/p' | head -1)
[ -n "$IP" ] || die "no address of WSL's own (eth0)"
S=$(sha1sum "$EXE" | cut -c1-40); BUILD=$S/$S/$S
# GARAGE=1: the menu on, the link queued at once, and the player in the Garage (from the main page) when the match
# starts: the bots come only once the Garage's music is heard (APP_MUSIC_LOG says each music player). The owner's case
# of 2026-11-17: the Garage's music stayed under the lobby's race.
MENU=(); MUSIC=()
if [ "${GARAGE:-}" = 1 ]; then
  cp -rp "$LAND_INPUTS/fonts" "$D/fonts" || die "cannot copy the fonts"
  printf '%s\n' '120 d' '130 -' '150 d' '160 -' '200 a' '210 -' > "$D/script.txt"
  cp -p "$LAND_INPUTS/emblem.gci" "$D/emblem.gci" || die "no $LAND_INPUTS/emblem.gci"
  MENU=(--menu fonts --menu-script script.txt --lobby-queue); MUSIC=(APP_MUSIC_LOG=1 EMBLEM_TEST_GCI=emblem.gci EMBLEM_TEST_SEATS=0,3)
fi
SHOW=(); SHOWENV=()
if [ "${SHOWN:-}" = 1 ]; then
  RTD=${RT:-$(current_build /mnt/d/FZero/menu-dev)}
  has_dlls "$RTD" || die "SHOWN=1: no Aurora runtime in $RTD (RT=DIR)"
  for f in $DLLS; do cp -p "$RTD/$f" "$D/" || die "copy $f"; done
  mkdir -p "$D/aur" "$D/pics" || die "cannot make $D/aur"
  SHOW=(--show --aurora "$DW\\aurora-present.dll" --aurora-data aur); SHOWENV=(GFX_AURORA_STATS=1)
  [ -z "${SHOTS:-}" ] || SHOW+=(--shots "$DW\\pics\\s:$(python3 -I "$here/wincheck.py" shots "$SHOTS")")
fi
LAGW=; [ -z "${LAG:-}${JITTER:-}" ] || LAGW="\"testLagMs\": ${LAG:-0}, \"jitterMs\": ${JITTER:-0}, "
[ -z "${FORCE:-}" ] || LAGW="$LAGW\"forceRollback\": $FORCE, "
HITW=; [ "${HITS:-}" != 1 ] || HITW="\"hitLog\": \"$DU/hits-race.csv\", \"dump\": {\"step\": 900000, \"prefix\": \"$DU/never\"}, "
printf '{"about": "seam-online: a race of the lobby", "widescreen": true,\n "debug": {"autopilot": true, %s%s%s"trace": "%s/core-trace.csv", "traceStates": [0, 9000]}}\n' \
  "$ROLL" "$LAGW" "$HITW" "$DU" > "$D/base.json"
TOGETHER=(); NB=9
if [ -n "${MIXED:-}" ]; then
  [ -f "$MIXED" ] || die "MIXED: no program at $MIXED"
  mkdir -p "$D/B/data" "$D/B/user" && cp -p "$MIXED" "$D/B/piconet-native.exe" && cp -p "$LAND_INPUTS/race.win" "$D/B/race.win" \
    && cp -rp "$LAND_INPUTS/bundle" "$D/B/bundle" || die "cannot fill $D/B"
  HITB=${HITW//hits-race.csv/B\/hits-race.csv}; HITB=${HITB//never/B\/never}
  printf '{"about": "seam-online: the second game of a mixed lobby", "widescreen": true,\n "debug": {"autopilot": true, %s%s%s"trace": "%s/B/core-trace.csv", "traceStates": [0, 9000]}}\n' \
    "$ROLL" "$LAGW" "$HITB" "$DU" > "$D/B/base.json"
  SB=$(sha1sum "$MIXED" | cut -c1-40)
  if [ "$SB" != "$S" ]; then
    printf '%s A\n%s B\n' "$BUILD" "$SB/$SB/$SB" > "$SD/mixed.builds"; TOGETHER=(--builds-together mixed.builds)
  fi
  NB=8
fi

# 1. the server (from its own small folder; its PID is the dotnet process's)
# QUICKPLAY=FOLDER: the server's Quick Play rotation (--quick-play: a quickplay.toml and its mode files, e.g. Death Race's
# start_gap as the normal option) in place of the fixed lap race; LAPS and COURSE are then the mode's own
RACEW=(--laps "${LAPS:-1}" --course "${COURSE:-1}"); [ -z "${QUICKPLAY:-}" ] || RACEW=(--quick-play "$QUICKPLAY")
(cd "$SD" && exec dotnet "$SERVER" --name seam-online --control-port "$PORT" --relay-port $((PORT + 1)) --no-announce "${RACEW[@]}" \
   --vote-seconds 5 --choose-seconds 5 --allow-ai-inputs --stat-pack "$PACK" "${RATE[@]}" "${TOGETHER[@]}" > server.log 2>&1) &
spid=$!
for _ in $(seq 60); do (exec 3<> "/dev/tcp/127.0.0.1/$PORT") 2>/dev/null && break; sleep 1; done
kill -0 "$spid" 2>/dev/null && (exec 3<> "/dev/tcp/127.0.0.1/$PORT") 2>/dev/null || die "the server did not start ($SD/server.log)"

# 2. the program and the bots
(cd "$D" && flock -s "$LAND_NOTES/check-gate.lock" flock -s "$LAND_NOTES/game-runs.lock" "${LOCKS[@]}" \
   env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 APP_INST_STRICT=1 "${MUSIC[@]}" "${SHOWENV[@]}" \
   WSLENV=RECOMP_NO_SHOW/w:AURORA_HIDDEN_WINDOW/w:SDL_AUDIODRIVER/w:SDL_JOYSTICK_HIDAPI_GAMECUBE/w:APP_INST_STRICT/w:APP_MUSIC_LOG/w:EMBLEM_TEST_GCI/w:EMBLEM_TEST_SEATS/w:GFX_AURORA_STATS/w \
   timeout -k 5 170 ./piconet-native.exe --disc "$DISC" --data data --race-from race.win --demo --demo-seed 1 --mute --log \
   --frames 9000 --bundle bundle --config base.json --user-dir "$DU/user" --lobby "ws://$IP:$PORT/ws" --lobby-name SEAM "${MENU[@]}" "${SHOW[@]}" \
   --trace "$DW\\trace.csv" < /dev/null > log.txt 2>&1; echo $? > rc.txt) &
gpid=$!
bgpid=
if [ -n "${MIXED:-}" ]; then
  (cd "$D/B" && flock -s "$LAND_NOTES/check-gate.lock" flock -s "$LAND_NOTES/game-runs.lock" "${LOCKS[@]}" \
     env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 APP_INST_STRICT=1 \
     WSLENV=RECOMP_NO_SHOW/w:AURORA_HIDDEN_WINDOW/w:SDL_AUDIODRIVER/w:SDL_JOYSTICK_HIDAPI_GAMECUBE/w:APP_INST_STRICT/w \
     timeout -k 5 170 ./piconet-native.exe --disc "$DISC" --data data --race-from race.win --demo --demo-seed 1 --mute --log \
     --frames 9000 --bundle bundle --config base.json --user-dir "$DU/B/user" --lobby "ws://$IP:$PORT/ws" --lobby-name SEAMB \
     < /dev/null > log.txt 2>&1; echo $? > rc.txt) &
  bgpid=$!
  for _ in $(seq 160); do grep -a -q 'status: Lobby' "$D/B/log.txt" 2>/dev/null && break; kill -0 "$bgpid" 2>/dev/null || break; sleep 1; done
fi
# (the bots once the program is in the lobby: its start may wait at the run gate)
for _ in $(seq 160); do grep -a -q 'status: Lobby' "$D/log.txt" 2>/dev/null && break; kill -0 "$gpid" 2>/dev/null || break; sleep 1; done
if [ "${GARAGE:-}" = 1 ]; then
  for _ in $(seq 60); do grep -a -q "the host's Feather is heard" "$D/log.txt" 2>/dev/null && break; kill -0 "$gpid" 2>/dev/null || break; sleep 1; done
fi
timeout -k 5 165 dotnet "$BOTS" --server "ws://127.0.0.1:$PORT/ws" --count "$NB" --build "$BUILD" --line 0.7 --start-voters "$NB" --expect 10 \
  --no-checksums --frames 9000 --timeout 160 --ai "${RATE[@]}" > "$SD/bots.log" 2>&1 &
bpid=$!
wait "$gpid"; [ -z "$bgpid" ] || wait "$bgpid"; wait "$bpid"
kill "$spid" 2>/dev/null; wait "$spid" 2>/dev/null
stop_left "$D"; [ -z "${MIXED:-}" ] || stop_left "$D/B"
log=$(tr -d '\r' < "$D/log.txt")
l() { grep -a -n -m1 -E "$1" <<< "$log" | cut -d: -f1; }
l_match=$(l 'a race of the lobby is asked for'); l_cut=$(l 'races: the cut [0-9]* at copy')
grep -a -q 'a race of the lobby is asked for .*: it loads behind the demo' <<< "$log" && [ -n "$l_cut" ] && [ "$l_match" -lt "$l_cut" ] \
  && ok "the lobby's race was asked at its match start, loaded behind the demo and cut to (log lines $l_match, $l_cut)" \
  || bad "the lobby's race did not load behind the demo (asked at line ${l_match:-none}, cut ${l_cut:-none}; $DW\\log.txt)"
# the picture each race of the run was set up for (app_step.c picture_said): Wide Screen and one chase camera aspect,
# the demo's and the lobby's race alike (a race set up in the background without the screen option has Normal's cameras)
pics=$(grep -a -c '^app: picture: ' <<< "$log"); normal=$(grep -a '^app: picture: ' <<< "$log" | grep -a -v -c '(Wide Screen)')
aspects=$(grep -a '^app: picture: ' <<< "$log" | sed 's/.*aspect //' | sort -u | tr '\n' ' ')
[ "$pics" -ge 2 ] && [ "$normal" = 0 ] && [ "$(wc -w <<< "$aspects")" = 1 ] && ok "$pics races, each set up for Wide Screen, the chase camera's aspect ${aspects% }" \
  || bad "the picture of its $pics races: $normal not set up for Wide Screen, the chase cameras' aspects $aspects"
w=$(grep -a -m1 -o "of [0-9]* racers [0-9]* hold their machines' weights from it[^;]*" <<< "$log")
case $w in "of "*" and 0 another") ok "the stat pack: $w";; "of "*) bad "the stat pack: $w";; *) bad "no line of the stat pack's weights in the log";; esac
cutl=$(grep -a -m1 -o 'online race: the course intro is cut short unseen ([0-9]* fields of it left out)' <<< "$log")
[ -n "$cutl" ] && ok "the race starts at the countdown: $cutl" || bad "the race's course intro was not cut short (no line of the core's)"
# the race waits for the relay's go behind the demo (app_races.c app_races_gate_wait): ready at its gate first, then
# the cut, then the gate's own line as the shown race; and no field of the start showed nothing. (Its cars are made at
# the intro's end, now behind the demo: their emblems are set up in its first frame shown, menu_emblem.c
# menu_emblems_shown; GARAGE=1 gives seats 0 and 3 the landing's emblem and wants both after the cut.)
l_go=$(l "the gate: the core's go"); l_gate=$(l 'races: the background race is ready at its gate, ')
startl=$(grep -a -m1 '^app: start: online race: ' <<< "$log")
[ -n "$l_go" ] && [ -n "$l_cut" ] && [ -n "$l_gate" ] && [ "$l_gate" -lt "$l_cut" ] && [ "$l_cut" -lt "$l_go" ] && grep -q '; 0 fields showed nothing' <<< "$startl" \
  && ok "the race waited for its go behind the demo and was cut to at the go (ready at its gate at log line $l_gate, the cut $l_cut, the go $l_go); $(cut -d';' -f1-3 <<< "${startl#app: start: online race: }")" \
  || bad "the race did not wait for its go behind the demo (ready at its gate at line ${l_gate:-none}, the cut ${l_cut:-none}, the go ${l_go:-none}; ${startl:-no start line})"
gw=$(grep -a -m1 -o "races: the relay's go came behind the demo at copy [0-9]*" <<< "$log"); cw=$(grep -a -m1 -o 'races: the cut [0-9]* at copy [0-9]*' <<< "$log")
[ -n "$gw" ] && [ "${gw##* }" = "${cw##* }" ] && ok "the cut in the frame of the relay's go (both at copy ${cw##* })" \
  || bad "the cut was not in the frame of the go (${gw:-no line of the go behind the demo}; ${cw:-no cut})"
if [ "${GARAGE:-}" = 1 ]; then
  emb2=$(sed -n '/races: the cut 1 at copy/,$p' <<< "$log" | grep -a -m1 -o "^emblem: [0-9]* seats' emblems set up")
  [ "$emb2" = "emblem: 2 seats' emblems set up" ] && ok "$emb2 in the race's first frame shown (its cars were made behind the demo)" \
    || bad "after the cut: ${emb2:-no emblems set up} (2 seats wanted)"
fi
# a real race runs alone (app_alone.h): past its GO no other race, no Garage job, no music of the menu's
alone=$(grep -a -m1 '^app: alone: .* nothing else runs' <<< "$log"); broken=$(grep -a -c '^app: alone: BROKEN' <<< "$log")
[ -n "$alone" ] && [ "$broken" = 0 ] && ok "${alone#app: alone: }" \
  || bad "the race did not run alone: ${alone:-no line at its GO}; $broken faults: $(grep -a -m1 '^app: alone: BROKEN' <<< "$log" | cut -c1-200)"
if [ "${GARAGE:-}" = 1 ]; then
  # (silent before the race's GO, the countdown's end: the cut is the countdown's first frame, the quarter second of
  # Feather's end runs in it)
  l_fe=$(l "the host's Feather is heard"); l_end=$(l 'sound: a race starts: Feather ends'); l_sil=$(l "the host's Feather is silent")
  l_rgo=$(l 'race clock: the race phase begins at step')
  again=$(sed -n "${l_sil:-999999},\$p" <<< "$log" | sed -n '/races: the cut 1 at copy/,/hands back to the title/p' | grep -a -c "the host's Feather is heard")
  [ -n "$l_fe" ] && [ -n "$l_cut" ] && [ "$l_fe" -lt "$l_match" ] && [ -n "$l_end" ] && [ -n "$l_sil" ] && [ "$l_sil" -gt "$l_cut" ] && [ "$l_sil" -lt "${l_rgo:-0}" ] && [ "$again" = 0 ] \
    && ok "the Garage was open at the match start (its music heard from log line $l_fe): ended at the cut (line $l_end), silent before the race's GO (line $l_sil, the GO $l_rgo), not heard again in the race" \
    || bad "the Garage's music: heard at line ${l_fe:-none} (the match start at ${l_match:-none}), ended at ${l_end:-none}, silent at ${l_sil:-none} (the cut ${l_cut:-none}, the race's GO ${l_rgo:-none}), heard again $again times"
fi
emb=$(grep -a -m1 -o "emblem: [0-9]* seats' emblems set up, [0-9]* emblems" <<< "$log")
say "emblems: ${emb:-no set-up line (no seat of this race carries one)}"
flt=$(grep -a -m1 -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)|desync|was refused' <<< "$log" | cut -c1-160)
[ -z "$flt" ] || bad "$flt"
grep -a -i -q desync "$SD/server.log" && bad "the server logged a desync ($SD/server.log)"
if [ -n "${MIXED:-}" ]; then
  blog=$(tr -d '\r' < "$D/B/log.txt" 2>/dev/null)
  bsum=$(grep -a -m1 -o 'race summary: .*' <<< "$blog" | grep -a -o 'end=[a-z]*\|rollbacks=[0-9]* depth=[^ ]*' | tr '\n' ' ')
  [ -n "$bsum" ] && ok "the second game ($(sha1sum "$MIXED" | cut -c1-12)) ran the race: $bsum" || bad "the second game has no race summary ($DW\\B\\log.txt)"
  flt=$(grep -a -m1 -E '^(sim: (fault|memory fault|bus error|illegal instruction|stack overflow|arithmetic trap)|app: STOP)|desync|was refused' <<< "$blog" | cut -c1-160)
  [ -z "$flt" ] && ok "the second game: no fault, no desync line" || bad "the second game: $flt"
  cmpab=$(python3 -I - "$D/core-trace.csv" "$D/B/core-trace.csv" <<'PYEOF'
import sys
def last_runs(p):
    last = {}
    for l in open(p):
        f = l.strip().split(',')
        if len(f) >= 4 and f[0].isdigit():
            last[int(f[0])] = f[2]
    return last
a, b = last_runs(sys.argv[1]), last_runs(sys.argv[2])
both = sorted(set(a) & set(b))
dif = [s for s in both if a[s] != b[s]]
print(("OK" if len(both) >= 1000 and not dif else "BAD") + f" the two games' race checksums: {len(both)} steps both ran (to step {both[-1] if both else 0}), {len(dif)} differ" + (f" (first at step {dif[0]})" if dif else ""))
PYEOF
)
  case $cmpab in OK*) ok "${cmpab#OK }";; *) bad "${cmpab#BAD }";; esac
  cp -p "$D/B/log.txt" "$SD/game-b-log.txt" 2>/dev/null
fi
rec=$(ls "$D"/user/native-race/replays/*.fzrp 2>/dev/null | head -1)
[ -n "$rec" ] || { bad "the race left no recording"; say "FAIL (the run is kept in $DW)"; exit 1; }
cp -p "$rec" "$D/race.fzrp"

# 3. the recording in a fresh process
printf '{ "about": "seam-online: the recording played", "bundle": "%s/bundle", "widescreen": true,\n  "replay": { "file": "%s/race.fzrp", "scrubber": false },\n  "debug": {%s"trace": "%s/play-core-trace.csv", "traceStates": [0, 9000]} }\n' \
  "$DU" "$DU" "${HITW//hits-race/hits-play}" "$DU" > "$D/replay.json"
(cd "$D" && flock -s "$LAND_NOTES/game-runs.lock" "${LOCKS[@]}" \
   env RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 \
   WSLENV=RECOMP_NO_SHOW/w:AURORA_HIDDEN_WINDOW/w:SDL_AUDIODRIVER/w:SDL_JOYSTICK_HIDAPI_GAMECUBE/w \
   timeout -k 5 170 ./piconet-native.exe --disc "$DISC" --data data --mute --log --frames 9000 --config replay.json \
   < /dev/null > play.txt 2>&1)
stop_left "$D"
dif=$(tr -d '\r' < "$D/play.txt" | grep -a -o -m1 'the replay ended at step [0-9]*; [0-9]* steps differed')
case $dif in *"; 0 steps differed") ok "the recording in a fresh process: $dif";; *) bad "the recording in a fresh process: ${dif:-no \"the replay ended\" line}";; esac
out=$(python3 -I - "$D/core-trace.csv" "$D/play-core-trace.csv" <<'EOF'
import os, sys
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
# (the core's traceStates: records of a 16-byte head, magic, step, kind, size, then the machines' blocks and progress
# records; each step's last record is the run the game kept: the game's thread's, or the worker's at its adoption)
import struct
def states(p):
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
st = "no states files"
if os.path.exists(sa) and os.path.exists(sb):
    x, y = states(sa), states(sb)
    common = sorted(set(x) & set(y))
    sd = [k for k in common if x[k] != y[k]]
    st = f"states equal over {len(common)} steps" if common and not sd else f"states DIFFER in {len(sd)} of {len(common)} steps"
w = sum(1 for l in open(sys.argv[1]) if ',W,' in l)
word = "OK" if len(both) >= 1000 and not dif and "equal" in st else "BAD"
print(f"{word} the race and its recording's playback: {len(both)} steps both ran ({w} lines of the race's are the rollback worker's), {len(dif)} checksums differ"
      + (f" (first at step {dif[0]})" if dif else "") + f"; {st}")
EOF
)
case $out in OK*) ok "${out#OK }";; *) bad "${out#BAD }";; esac
cp -p "$D/log.txt" "$SD/game-log.txt" 2>/dev/null   # (the game's log kept beside the server's, the run folder goes)
cp -p "$D/play.txt" "$SD/play-log.txt" 2>/dev/null
[ "${HITS:-}" != 1 ] || cp -p "$D/hits-race.csv" "$D/hits-play.csv" "$SD/" 2>/dev/null
[ "${SHOWN:-}" != 1 ] || [ -z "$(ls "$D/pics" 2>/dev/null)" ] || { mkdir -p "$SD/pics" && cp -p "$D"/pics/*.png "$SD/pics/"; }
if [ $fail = 0 ]; then safe_rmdir "$D"; say "PASS"; else say "FAIL (the run is kept in $DW; the server's log in $SD)"; fi
exit $fail
