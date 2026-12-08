#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# run.sh OUT           the lobby client's C++ (port/native/net) built into OUT and held to the launcher's C#, over the
#                      vectors here: test_checks (the checks of what a coordinator sends, vectors/checks.tsv.xz) and
#                      test_session (the Quick Play session, vectors/sessions.tsv), test_mask (the chat's Hide swear
#                      words, chat_mask.cpp, held to Launcher.Core ChatMask.Of: vectors/masks.tsv.xz), test_rules (the
#                      custom lobbies' rules, custom_rules.cpp, held to Launcher.App's CustomRules, LobbyRulesEditor, ...:
#                      vectors/rules.tsv.xz), test_emblem_files (the emblems' disk cache, emblem_files.cpp: one file of
#                      slots; its own cases, in OUT/emblem-files), test_quick_when (the Quick Play page's YOU RACE IN
#                      and which lobbies this game joins, the race's end, the per-lobby ping's smoothing, quick_when.cpp;
#                      a race's rules as lines, custom_rules.cpp Lines: its own cases), test_presets (the presets' store,
#                      app/app_presets.cpp: its own cases on folders under OUT/presets-store, its checks presets-store.txt, its log
#                      presets-store.log), test_practice_presets (Practice's preset bodies, app/app_modes.cpp, over the
#                      program's list of modes: its own cases in OUT/practice-presets), test_lobby_numbers (one number
#                      for a lobby's life, lobby_numbers.cpp: its own cases), test_tv_state (Piconet TV's state file,
#                      tv_state.cpp: its own cases, written in OUT/tv-state).
# run.sh record OUT    the vectors recorded again first, from the launcher's own C# (record/: a released launcher's built
#                      assemblies, LauncherBin=...; nothing restored from the network), from make_checks.py's messages,
#                      the protocol's message vectors, make_sessions.py's scripted sessions (sessions.script) and
#                      make_rules.py's rules cases (rules.cases; Launcher.App's built assemblies beside LauncherBin's).
# run.sh record-rules OUT  only the rules' cases and vectors recorded again (the checks' vectors are of the protocol
#                      they were recorded with: a newer protocol checkout's message vectors are not 0.6.5's), then all
#                      run. MODES_PROTO: the protocol/ folder whose mode files make_rules.py takes (default the protocol's).
# CXX: the compiler (g++). Compiles and the recording's build run under the house locks:
#   flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/net/tests/run.sh OUT
set -euo pipefail
RECORD=0
[ "${1:-}" != "record" ] || { RECORD=1; shift; }
[ "${1:-}" != "record-rules" ] || { RECORD=2; shift; }
here=$(cd "$(dirname "$0")" && pwd)
net=$(cd "$here/.." && pwd)
# the protocol checkout; a fresh worktree's external/protocol is empty: PROTOCOL_GENERATED (as the builds take it) names
# another checkout's protocol/generated
proto=$net/../../../external/protocol/protocol; [ -z "${PROTOCOL_GENERATED:-}" ] || proto=$PROTOCOL_GENERATED/..
proto=$(cd "$proto" && pwd)
O=${1:?OUT}; mkdir -p "$O"; O=$(cd "$O" && pwd)
CXX=${CXX:-g++}

if [ "$RECORD" = 2 ]; then
  dotnet build "$here/record" -c Release --nologo -v q -o "$O/record" ${LauncherBin:+-p:LauncherBin="$LauncherBin"}
  python3 "$here/make_rules.py" "${MODES_PROTO:-$proto}" > "$here/rules.cases"
  dotnet "$O/record/Record.dll" rules "$here/rules.cases" "$O/rules.tsv"
  xz -9e -T1 -c "$O/rules.tsv" > "$here/vectors/rules.tsv.xz"
fi
if [ "$RECORD" = 1 ]; then
  python3 "$here/make_sessions.py" > "$here/sessions.script"
  python3 "$here/make_checks.py" > "$O/checks.made"
  dotnet build "$here/record" -c Release --nologo -v q -o "$O/record" ${LauncherBin:+-p:LauncherBin="$LauncherBin"}
  dotnet "$O/record/Record.dll" checks "$proto/tests/vectors/messages/messages.tsv" "$O/checks.made" "$O/checks.tsv"
  xz -9e -T1 -c "$O/checks.tsv" > "$here/vectors/checks.tsv.xz"
  mkdir -p "$O/work"
  dotnet "$O/record/Record.dll" sessions "$here/sessions.script" "$here/vectors/sessions.tsv" "$O/work"
  dotnet "$O/record/Record.dll" chattables "$net/chat_tables.inc"
  python3 "$here/make_masks.py" "$here" > "$O/masks.texts"
  dotnet "$O/record/Record.dll" chatmask "$O/masks.texts" "$O/masks.tsv"
  xz -9e -T1 -c "$O/masks.tsv" > "$here/vectors/masks.tsv.xz"
  python3 "$here/make_rules.py" "${MODES_PROTO:-$proto}" > "$here/rules.cases"
  dotnet "$O/record/Record.dll" rules "$here/rules.cases" "$O/rules.tsv"
  xz -9e -T1 -c "$O/rules.tsv" > "$here/vectors/rules.tsv.xz"
fi

FLAGS="-std=c++17 -O1 -Wall -Wextra -Werror -I$net -I$proto/generated -I$proto/cxx"
# the .fzmode compiler (port/native/fzmode) for a host's own mode file (host_mode_file.cpp): its own float rules
fzm=$net/../fzmode; mkdir -p "$O/fzmode"
ls "$fzm"/src/*.cpp | xargs -P 16 -I{} bash -c 'f={}; "$0" -std=c++17 -O1 -ffp-contract=off -fno-fast-math -I "$1/include" -I "$1/src" -c "$f" -o "$2/fzmode/$(basename "$f" .cpp).o"' \
  "$CXX" "$fzm" "$O" || { echo "run.sh: fzmode did not compile"; exit 1; }
"$CXX" $FLAGS "$here/test_checks.cpp" "$net/lobby_checks.cpp" -o "$O/test_checks" &
"$CXX" $FLAGS "$here/test_session.cpp" "$net/lobby_session.cpp" "$net/lobby_checks.cpp" "$net/custom_rules.cpp" -o "$O/test_session" &
"$CXX" $FLAGS "$here/test_mask.cpp" "$net/chat_mask.cpp" -o "$O/test_mask" &
"$CXX" $FLAGS -I "$fzm/include" "$here/test_rules.cpp" "$net/custom_rules.cpp" "$net/host_mode_file.cpp" "$net/lobby_checks.cpp" "$O"/fzmode/*.o -o "$O/test_rules" &
"$CXX" $FLAGS "$here/test_emblem_files.cpp" "$net/emblem_files.cpp" -pthread -o "$O/test_emblem_files" &
"$CXX" $FLAGS "$here/test_quick_when.cpp" "$net/quick_when.cpp" "$net/custom_rules.cpp" "$net/lobby_checks.cpp" -o "$O/test_quick_when" &
# the presets' store (app/app_presets.cpp: C++20, its worker), on folders of its own under OUT/presets-store
app=$net/../app
"$CXX" -std=c++20 -O1 -Wall -Wextra -Werror -pthread -I "$app" -I "$net/../../core/third_party/picojson" "$here/test_presets.cpp" "$app/app_presets.cpp" -o "$O/test_presets" &
# Practice's preset bodies (app/app_modes.cpp: C++20) over the program's own list, Quick Play's set from the protocol
mkdir -p "$O/gen"; python3 -I "$app/gen_modes.py" "$proto/.." "$O/gen/app_modes.g.h"
"$CXX" -std=c++20 -O1 -Wall -Wextra -Werror -pthread -I "$app" -I "$net/../../core/third_party/picojson" -I "$fzm/include" -I "$O/gen" \
  "$here/test_practice_presets.cpp" "$app/app_modes.cpp" "$O"/fzmode/*.o -o "$O/test_practice_presets" &
"$CXX" $FLAGS "$here/test_lobby_numbers.cpp" "$net/lobby_numbers.cpp" -o "$O/test_lobby_numbers" &
"$CXX" $FLAGS "$here/test_tv_state.cpp" "$net/tv_state.cpp" -o "$O/test_tv_state" &
wait %1 && wait %2 && wait %3 && wait %4 && wait %5 && wait %6 && wait %7 && wait %8 && wait %9 && wait %10
xz -dc "$here/vectors/checks.tsv.xz" > "$O/checks.tsv"
"$O/test_checks" "$O/checks.tsv"
"$O/test_session" "$here/vectors/sessions.tsv"
xz -dc "$here/vectors/masks.tsv.xz" > "$O/masks.tsv"
"$O/test_mask" "$O/masks.tsv"
xz -dc "$here/vectors/rules.tsv.xz" > "$O/rules.tsv"
"$O/test_rules" "$O/rules.tsv"
"$O/test_emblem_files" "$O/emblem-files"
"$O/test_quick_when"
mkdir -p "$O/presets-store"
"$O/test_presets" "$O/presets-store" > "$O/presets-store.txt" 2> "$O/presets-store.log" \
  || { grep FAIL "$O/presets-store.txt"; tail -1 "$O/presets-store.txt"; exit 1; }
tail -1 "$O/presets-store.txt"
mkdir -p "$O/practice-presets"   # (its Modes files written again each run)
"$O/test_practice_presets" "$O/practice-presets" > "$O/practice-presets.txt" 2> "$O/practice-presets.log" \
  || { grep FAIL "$O/practice-presets.txt"; tail -1 "$O/practice-presets.txt"; exit 1; }
tail -1 "$O/practice-presets.txt"
"$O/test_lobby_numbers"
mkdir -p "$O/tv-state"
"$O/test_tv_state" "$O/tv-state"
