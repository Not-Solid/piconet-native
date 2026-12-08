#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# smoke-gate.sh EXE: land.sh's gate "smoke" (land-gates.txt). The driver's
# smoke test (handbook/driver.md "The smoke test") on the build it lands, its land set (port/native/driver/smoke/parts.py
# LAND: boot and lap): parts that prove what the start check, the seam checks and the exact gate do not: a player's
# start of the build driven as a player plays it, through the menus' own paths (a practice lap driven through the pad
# and played back from REPLAYS to the same lap and place; each game's memory, frame times, log words and a clean quit
# with exit code 0). BEFORE A RELEASE the whole set runs once on the build to be released: SMOKE_FULL=1 (every page,
# every course, and a race of the lobby on a local server, its place against the race's results). One game a part, one after another;
# the summary table and each failing part's trace folder are printed (`drive trace DIR` reads one).
#   SMOKE_OUT   the run's folder (default ~/projects/mode-notes/land/logs/smoke-TIME)
#   SMOKE_FULL  1: every part (before a release: --full, 9-11 minutes), not the land set
#   SMOKE_TIMEOUT the whole run's bound in seconds (default 600; 1500 with SMOKE_FULL)
# A landing's games wait for no game cap (as its start check and exact gate do not): the driver's own cap check
# (DRIVE_GAME_CAP) is for agents' tests, so it is set wide here. What is tested is EXE's own folder: when it holds the
# DLLs (a release's stage, a landing's build folder) the games run ITS renderer and seed (testgame.sh stage), never
# another build's. The full set's local lobby server is a piconet-service build outside this repo, from ONE place:
# TREE_SERVICE (piconet_driver/lobby.py: its Online.Server and its protocol's stat pack; default the server candidate
# the release ships with, ~/projects/rel-server-out/service), on SMOKE_LOBBY_PORT (47970) and TREE_PORT (47962), each
# with the next port for its relay: why the online part is not in the land set; never play.piconet.live or Fly.
#   SMOKE_PARTS which parts, words [land]: `land` the driver's set above (SMOKE_FULL's with SMOKE_FULL=1); `story` CLASSIC
#               STORY (off by default until main turns it on): the original game from its title, SELECT MODE -> STORY,
#               one game through wincheck.sh (--exact, hidden, muted, a throwaway --data folder); PASS = the log's
#               `the game's mode 9.135` (Story) by frame SMOKE_STORY_BY (950) and `8.131` (its prologue movie) by
#               SMOKE_MOVIE_BY (1050), in a run of 1100 frames that wincheck passes. The pad (port 1) is the menus' own
#               path: START at the title, down, right (STORY), A. Why: on decomp d81aab3f the generator left SELECT
#               MODE's navigation table (a function's static) in host order, the cursor left every item and Story was
#               never entered, while every other gate passed (2026-11-22, pin3 / pin4). SMOKE_AURORA (a runtime
#               folder or DLL for wincheck's --aurora; default wincheck's), SMOKE_SETTINGS (a settings.json copied
#               into the throwaway data folder at the start; default none: the program's own defaults),
#               SMOKE_STORY_RUNS (the D:\FZero folder of the throwaway run folders, default smoke-story-runs; delete
#               old ones by their literal path).
set -u
here=$(cd "$(dirname "$0")" && pwd)
exe=${1:?smoke-gate.sh EXE}
drv=$here/../../driver
out=${SMOKE_OUT:-$HOME/projects/mode-notes/land/logs/smoke-$(date +%Y%m%d-%H%M%S)}
full=()
bound=600                                   # (the land set: about 100 s on a quiet PC; 250 s measured on a busy one)
[ "${SMOKE_FULL:-0}" = 1 ] && full=(--full) && bound=1500
parts=" ${SMOKE_PARTS:-land} "; parts=${parts//,/ }   # commas allowed, so a land-gates.txt line can say SMOKE_PARTS=land,story
rc=0
if [[ $parts == *" land "* ]]; then
  DRIVE_GAME_CAP=99 timeout -k 10 "${SMOKE_TIMEOUT:-$bound}" "$drv/drive" smoke "${full[@]}" --exe "$exe" \
    --pictures fail --out "$out" || rc=1
fi
if [[ $parts == *" story "* ]]; then
  # (a game's cap is wincheck's own TMO on the game process: no timeout around wincheck, so no game outlives its caller)
  name=story-$(date +%Y%m%d-%H%M%S)-$$
  rootw=${SMOKE_STORY_RUNS:-smoke-story-runs}
  d=/mnt/d/FZero/$rootw/p-$name; dw='D:\FZero\'$rootw'\p-'$name
  mkdir -p "$out" "$d/docs/Piconet" "$d/local/Piconet" || exit 1
  if [ -n "${SMOKE_SETTINGS:-}" ]; then
    cp "$SMOKE_SETTINGS" "$d/local/Piconet/settings.json" && cp "$SMOKE_SETTINGS" "$d/settings.json" || exit 1
  fi
  aur=(); [ -n "${SMOKE_AURORA:-}" ] && aur=(--aurora "$SMOKE_AURORA")
  pad=0:0,580:1000,590:0,700:4,710:0,760:2,770:0,820:100,830:0,880:100,890:0,940:100,950:0
  WINCHECK_SLOTS=${WINCHECK_SLOTS:-99} WINCHECK_RUNS=$rootw WINCHECK_OUT=$out/story TMO=${TMO:-150} \
    bash "$here/wincheck.sh" "$exe" "${aur[@]}" --exact --shots none --frames 1100 --name "$name" --menu off --no-demo \
    --env "PICONET_DOCUMENTS=$dw\\docs" --env "PICONET_LOCALAPPDATA=$dw\\local" --env "FZGX_PAD=$pad" \
    --env FZGX_PAD2=0:0 --env FZGX_PAD3=0:0 --env FZGX_PAD4=0:0 --env APP_ORIG_SEED=story \
    -- --original-game --data "$dw" > "$out/story.txt" 2>&1
  w=$?
  log=$out/story/$name/run.txt
  at() { tr -d '\r' < "$log" 2>/dev/null | sed -n "s/.*the game's mode ${1//./\\.} at frame \([0-9]*\).*/\1/p" | head -1; }
  s9=$(at 9.135); s8=$(at 8.131)
  if [ "$w" = 0 ] && [ -n "$s9" ] && [ "$s9" -le "${SMOKE_STORY_BY:-950}" ] && [ -n "$s8" ] && [ "$s8" -le "${SMOKE_MOVIE_BY:-1050}" ]; then
    echo "smoke: story PASS: Story (9.135) at frame $s9, its prologue (8.131) at frame $s8 ($log)"
  else
    echo "smoke: story FAIL: wincheck rc $w, Story (9.135) at frame ${s9:-never}, its prologue (8.131) at frame ${s8:-never}" \
         "(bounds ${SMOKE_STORY_BY:-950} / ${SMOKE_MOVIE_BY:-1050}; $log; the last mode: $(tr -d '\r' < "$log" 2>/dev/null |
         grep "the game's mode" | tail -1))"
    rc=1
  fi
fi
exit $rc
