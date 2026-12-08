#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# presence-test.sh BUILD OUT [CASES]: the Discord status (app_presence.c; handbook/app.md "Discord status") on Linux,
# headless, against tools/presence_fake.c (a unix socket in OUT's run folders, never Discord's own discord-ipc-N).
#   BUILD  a fast build's linux/piconet-native (or the folder holding it)
#   OUT    a new folder: a run folder a case (its log.txt, the fake's fake.txt: every frame the program sent)
#   CASES  [cards tour replay off option away cost]
#     cards   the cards over recorded state, the JSON and the settings reader (tools/presence_cards_test.c)
#     limit   the link's thread alone (presence_cards_test --link) wanted a new card every 200 ms for 21 s: one sent at
#             most every 5 s, the newest each time, the clear at the stop
#     tour    the main page, a Solo race (handed back at step 1500), the menus again: three cards, 5 s apart at least
#     replay  the Replays page's PLAY of the landing's replay m102, B back to the page: the menus again
#     off     settings.json "showOnDiscord": false: the fake gets nothing (not even a connection)
#     option  Options' Discord status row turned off and on again by a menu script: the card cleared, then back
#     away    the fake for 15 s, gone 15 s, a new one after: lost, tried again quietly, the card sent again
#     winfake (no check) OUT/presence_fake.exe built with the tree's Windows toolchain, for a Windows run
#     cost    the frame times (APP_FRAME_TIMES) with the status off and with it on and no endpoint at all
# Each game run is bounded (timeout 170 s; --frames ends it first), muted, no window, SDL_JOYSTICK_HIDAPI_GAMECUBE=0,
# under the house locks. Prints a line a check and PASS or FAIL.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
BUILD=${1:?presence-test.sh BUILD OUT [CASES]}; OUT=${2:?OUT}; shift 2
CASES=("$@"); [ ${#CASES[@]} -gt 0 ] || CASES=(cards limit tour replay off option away cost)
[ -d "$BUILD" ] && BUILD=$BUILD/piconet-native
[ -x "$BUILD" ] || { echo "presence-test: no program at $BUILD"; exit 2; }
[ ! -e "$OUT" ] || { echo "presence-test: $OUT exists (a new folder each time)"; exit 2; }
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
I=${LAND_INPUTS:-$HOME/projects/mode-notes/land/inputs}
DISC=${DISC:-/mnt/d/FZero/F-Zero GX (USA).iso}
LOCKS=(flock -s "$HOME/projects/mode-notes/game240.lock" flock -s -o "$HOME/projects/mode-notes/heavy.lock")
"$L/clang" -std=gnu17 -O2 -Wall -Wextra "$here/presence_fake.c" -o "$OUT/presence_fake" -lpthread || exit 1
fail=0
ok() { echo "ok: $*"; }
bad() { echo "FAILED: $*"; fail=1; }

# folder NAME: the run's folder with the demo's window, the fonts, the bundle and an empty data folder
folder() { mkdir -p "$OUT/$1/data" && cp -rp "$I/race.win" "$I/fonts" "$I/bundle" "$OUT/$1/"; }
# fake NAME SECONDS: the fake endpoint in NAME's folder (fake.sock, relative: a unix socket's path is short), its PID
fake() { (cd "$OUT/$1" && exec "$OUT/presence_fake" fake.sock fake.txt "$2") > /dev/null 2>&1 < /dev/null & echo $!; }
# unfake PID [NAME]: the fake stopped by its exact PID, once its command line says it is ours (first, at most 3 s for
# NAME's fake to log the client gone: the last frames read)
unfake() { for _ in $(seq 30); do [ -z "${2:-}" ] || tail -1 "$OUT/$2/fake.txt" 2>/dev/null | grep -q ' gone' && break; sleep 0.1; done
  if [ -r "/proc/$1/cmdline" ] && tr '\0' ' ' < "/proc/$1/cmdline" | grep -q "^$OUT/presence_fake "; then kill "$1"; fi; wait "$1" 2>/dev/null; }
# game NAME FRAMES ENV... -- ARGS...: one bounded run in NAME's folder
game() {
  local n=$1 f=$2; shift 2
  local envs=(SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0)
  while [ $# -gt 0 ] && [ "$1" != -- ]; do envs+=("$1"); shift; done
  shift
  (cd "$OUT/$n" && timeout -k 5 170 "${LOCKS[@]}" env "${envs[@]}" "$BUILD" --disc "$DISC" --data data --mute --log --frames "$f" \
     --race-from race.win --demo --demo-seed 1 --menu fonts --bundle bundle "$@" < /dev/null > log.txt 2>&1)
}
# cards NAME: the fake's SET_ACTIVITY frames, a line each: MS DETAILS / STATE [SMALL] since (none: the clear)
cards() {
  python3 -I - "$OUT/$1/fake.txt" <<'EOF'
import json, sys
for line in open(sys.argv[1], encoding='utf-8'):
    ms, op, *rest = line.rstrip('\n').split(' ', 2)
    if op != '1':
        continue
    a = json.loads(rest[0])['args'].get('activity')
    if a is None:
        print(ms, 'cleared'); continue
    print(ms, a['details'], '/', a.get('state', ''), '[' + a['assets'].get('small_image', '') + ']',
          'since' if 'timestamps' in a else '')
EOF
}
# gaps NAME: the least time between two cards sent (the clear at the end left out)
gaps() {
  python3 -I - "$OUT/$1/fake.txt" <<'EOF'
import json, sys
t = []
for line in open(sys.argv[1], encoding='utf-8'):
    ms, op, *rest = line.rstrip('\n').split(' ', 2)
    if op == '1' and json.loads(rest[0])['args'].get('activity') is not None:
        t.append(int(ms))
print(min((b - a for a, b in zip(t, t[1:])), default=999999))
EOF
}

for c in "${CASES[@]}"; do
  case $c in
  cards)
    "$L/clang" -std=gnu17 -O1 -Wall -Wextra -Wno-unused-function "$here/presence_cards_test.c" -o "$OUT/presence_cards_test" -lpthread \
      && "$OUT/presence_cards_test" > "$OUT/cards.txt"; r=$?
    [ $r = 0 ] && ok "cards: $(grep -c '^ok' "$OUT/cards.txt") checks ($OUT/cards.txt)" || { cat "$OUT/cards.txt"; bad "cards"; };;
  winfake)   # (not a check: OUT/presence_fake.exe, the fake for a Windows run's named pipe: README "Discord status")
    ( . "$here/../../tools/win-toolchain.sh" && "$L/clang" $WIN_T $WIN_INC -O2 -c "$here/presence_fake.c" -o "$OUT/presence_fake.obj" \
      && "$L/lld-link" /nologo /out:"$OUT/presence_fake.exe" /subsystem:console /machine:x64 "$OUT/presence_fake.obj" \
           $WIN_LIBPATH msvcrt.lib ucrt.lib vcruntime.lib legacy_stdio_definitions.lib kernel32.lib ) \
      && ok "winfake: $OUT/presence_fake.exe" || bad "winfake: not built";;
  limit)
    mkdir -p "$OUT/limit" && "$L/clang" -std=gnu17 -O1 -Wall -Wextra -Wno-unused-function "$here/presence_cards_test.c" \
      -o "$OUT/presence_cards_test" -lpthread || { bad "limit: the test did not build"; continue; }
    p=$(fake limit 60)
    (cd "$OUT/limit" && sleep 0.3 && "$OUT/presence_cards_test" --link fake.sock 21 > wanted.txt)
    unfake "$p" limit
    cards limit > "$OUT/limit/cards.txt"; cat "$OUT/limit/cards.txt"
    n=$(grep -c ' / Lap ' "$OUT/limit/cards.txt"); g=$(gaps limit); w=$(grep -c wanted "$OUT/limit/wanted.txt")
    [ "$n" -ge 4 ] && [ "$n" -le 5 ] && [ "$g" -ge 5000 ] && ok "limit: $w cards wanted over 21 s, $n sent, at least $g ms apart" \
      || bad "limit: $w wanted, $n sent, the least gap $g ms"
    grep -q 'cleared' "$OUT/limit/cards.txt" && grep -q 'the thread ended' "$OUT/limit/wanted.txt" && ok "limit: cleared at the stop, the thread ended" \
      || bad "limit: no clear at the stop, or the thread still ran";;
  tour)
    folder tour
    # the main page: SOLO, RACE, down to START (seam-check.sh's solo); the race handed back at its step 1500
    printf '%s\n' '400 a' '410 -' '470 a' '480 -' '540 d' '550 -' '570 d' '580 -' '600 d' '610 -' '630 d' '640 -' '700 a' '710 -' \
      > "$OUT/tour/script.txt"
    p=$(fake tour 170)
    game tour 4600 PICONET_DISCORD_PIPE=fake.sock APP_RACE_SEED=7 APP_RACE_LAPS=1 APP_RACE_HANDBACK_AT=1500 -- --menu-script script.txt \
      || bad "tour: exit $?"
    unfake "$p" tour
    cards tour > "$OUT/tour/cards.txt"; cat "$OUT/tour/cards.txt"
    seq=$(cut -d' ' -f2- "$OUT/tour/cards.txt" | sed 's/ \/.*//' | tr '\n' '|')
    case $seq in "In the menus|Racing solo|In the menus|cleared|") ok "tour: menus, the Solo race, menus, cleared at the end";;
      *) bad "tour: the cards $seq";; esac
    g=$(gaps tour); [ "$g" -ge 5000 ] && ok "tour: cards at least $g ms apart" || bad "tour: two cards $g ms apart";;
  replay)
    folder replay
    mkdir -p "$OUT/replay/data/replays" && cp -p "$I/replays/m102.fzrp" "$OUT/replay/data/replays/"
    # the main page: down to REPLAYS, into it, PLAY (seam-check.sh's replays); B at frame 2400 back to the page
    printf '%s\n' '400 d' '410 -' '430 d' '440 -' '460 d' '470 -' '520 a' '530 -' '620 a' '630 -' '2400 b' '2410 -' > "$OUT/replay/script.txt"
    p=$(fake replay 170)
    game replay 4400 PICONET_DISCORD_PIPE=fake.sock -- --menu-script script.txt || bad "replay: exit $?"
    unfake "$p" replay
    cards replay > "$OUT/replay/cards.txt"; cat "$OUT/replay/cards.txt"
    seq=$(cut -d' ' -f2- "$OUT/replay/cards.txt" | sed 's/ \/.*//' | tr '\n' '|')
    case $seq in "In the menus|Watching a replay|In the menus|cleared|") ok "replay: menus, the replay, menus, cleared at the end";;
      *) bad "replay: the cards $seq";; esac;;
  option)   # Options' "Discord status" (ONLINE, the fourth row) turned off, then on again 440 frames later; then the GAME tab
    folder option
    printf '%s\n' '400 d' '410 -' '430 d' '440 -' '460 d' '470 -' '490 d' '500 -' '520 d' '530 -' '560 a' '570 -' \
      '620 e' '630 -' '650 e' '660 -' '680 e' '690 -' '710 e' '720 -' '760 d' '770 -' '790 d' '800 -' '820 d' '830 -' \
      '860 a' '870 -' '1300 a' '1310 -' '1750 e' '1760 -' '1780 e' '1790 -' > "$OUT/option/script.txt"
    p=$(fake option 170)
    # (a headless run is not paced: 440 frames are under 2 s, so the least time between two cards is a test's 300 ms)
    game option 2300 PICONET_DISCORD_PIPE=fake.sock PICONET_DISCORD_GAP_MS=300 -- --menu-script script.txt || bad "option: exit $?"
    unfake "$p" option
    cards option > "$OUT/option/cards.txt"; cat "$OUT/option/cards.txt"
    seq=$(cut -d' ' -f2- "$OUT/option/cards.txt" | sed 's/ \/.*//' | tr '\n' '|')
    kept=$(grep -c '"showOnDiscord": *true' "$OUT/option/data/settings.json")
    case $seq in "In the menus|cleared|In the menus|cleared|") ok "option: the card, cleared by the row, back by the row, cleared at the end";;
      *) bad "option: the cards $seq";; esac
    [ "$kept" = 1 ] && [ "$(grep -a -c 'Discord status: off, the card cleared (Options)' "$OUT/option/log.txt")" = 1 ] \
      && ok "option: settings.json says showOnDiscord true again; the log said the off once" || bad "option: settings.json or the log";;
  off)
    folder off
    printf '{\n  "showOnDiscord": false\n}\n' > "$OUT/off/data/settings.json"
    p=$(fake off 60)
    game off 600 PICONET_DISCORD_PIPE=fake.sock -- || bad "off: exit $?"
    unfake "$p" off
    n=$(grep -c ' connected' "$OUT/off/fake.txt"); said=$(grep -a -c 'Discord status: off (settings.json showOnDiscord false)' "$OUT/off/log.txt")
    [ "$n" = 0 ] && [ "$said" = 1 ] && ok "off: nothing sent, no connection made; the log says it once" || bad "off: $n connections, the log's line $said times";;
  away)
    folder away
    p=$(fake away 15)
    ( sleep 30; cd "$OUT/away" && exec "$OUT/presence_fake" fake.sock fake2.txt 100 ) > /dev/null 2>&1 < /dev/null & q=$!
    game away 8000 PICONET_DISCORD_PIPE=fake.sock -- || bad "away: exit $?"
    unfake "$p"; unfake "$q"
    grep -a 'Discord status' "$OUT/away/log.txt"
    words=$(grep -a -o 'Discord status: [^(]*' "$OUT/away/log.txt" | sed 's/Discord status: //; s/ *$//; s/,.*//' | tr '\n' '|')
    first=$(grep -c ' 1 ' "$OUT/away/fake.txt"); second=$(grep -c '"details":"In the menus"' "$OUT/away/fake2.txt")
    case $words in "on|connected|connection lost|no Discord found|connected|") ok "away: connected, lost, tried again quietly, connected again";;
      *) bad "away: the log's words $words";; esac
    [ "$first" -ge 1 ] && [ "$second" -ge 1 ] && ok "away: the menus card sent to the first fake and again to the second" \
      || bad "away: cards $first to the first fake, $second to the second";;
  cost)
    folder cost-off; folder cost-on
    game cost-off 2400 APP_FRAME_TIMES=times.csv -- || bad "cost-off: exit $?"
    game cost-on 2400 APP_FRAME_TIMES=times.csv PICONET_DISCORD_PIPE=absent.sock -- || bad "cost-on: exit $?"
    python3 -I - "$OUT/cost-off/times.csv" "$OUT/cost-on/times.csv" <<'EOF'
import sys
for name, p in zip(("off", "on, no endpoint"), sys.argv[1:]):
    w = sorted(int(l.split(',')[2]) for l in open(p) if l[0].isdigit())
    w = w[len(w) // 10:]   # (the start's loads left out: the frames from the first tenth on)
    print(f"cost: {name}: {len(w)} frames, work median {w[len(w)//2]} us, p99 {w[len(w)*99//100]} us, mean {sum(w)/len(w):.0f} us")
EOF
    grep -a -c 'Discord status: no Discord found' "$OUT/cost-on/log.txt" | sed 's/^/cost: "no Discord found" lines in the run with it on: /';;
  *) echo "presence-test: unknown case $c"; exit 2;;
  esac
done
[ $fail = 0 ] && echo PASS || echo FAIL
exit $fail
