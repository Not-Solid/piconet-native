#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# party.fzmode on a fake race (party_sim.cpp): builds the mode compiler, the core's sources and the test, then runs
# the races below and says each one's result. No game and no disc; Linux or WSL with g++, cmake and liblzma's headers.
#
#   port/native/app/modes/tests/party_sim.sh [-v]     -v: every race's whole report, not its last lines alone
#
# PARTY_SIM_BUILD: where the built parts are kept (default ~/.cache/piconet-party-sim; the core's objects take about
# four minutes the first time and are kept by their sources' hash).
set -euo pipefail
if [ "${1:-}" = "-v" ]; then VERBOSE=1; fi
cd "$(dirname "$0")/../../../../.."
root=$PWD
[ -e external/protocol/.git ] || git submodule update --init external/protocol
build=${PARTY_SIM_BUILD:-$HOME/.cache/piconet-party-sim}
mkdir -p "$build"
core=port/core
flags="-std=c++20 -O1 -I$root/$core/include -I$root/$core/src -I$root/$core/third_party/picojson -I$root/external/protocol/protocol/generated"

# the mode compiler
cmake -S port/native/fzmode -B "$build/fzmode" -DCMAKE_BUILD_TYPE=Release > "$build/fzmode.log" 2>&1
cmake --build "$build/fzmode" --target fzmodec -j "$(nproc)" >> "$build/fzmode.log" 2>&1 || { tail -20 "$build/fzmode.log"; exit 1; }

# the core's objects, kept by the hash of its sources and headers
key=$( (echo "$flags" | sed "s|$root||g"; g++ --version | head -1; cat $core/src/*.cpp $core/src/*.h $core/include/fzgx/*.h) | sha256sum | cut -c1-16)
obj=$build/core-$key
if [ ! -e "$obj/done" ]; then
    echo "party_sim: compiling the core (once for these sources)"
    mkdir -p "$obj"
    ls "$root"/$core/src/*.cpp | xargs -P "$(nproc)" -I{} sh -c 'g++ '"$flags"' -c "$1" -o "'"$obj"'/$(basename "$1" .cpp).o"' _ {}
    touch "$obj/done"
fi
g++ $flags port/native/app/modes/tests/party_sim.cpp "$obj"/*.o -llzma -o "$build/party_sim"

mode=port/native/app/modes/party.fzmode
"$build/fzmode/fzmodec" "$mode" | sed -n 2,4p | tr '\n' ' '; echo
# the parameters: length, interval (steps), beeps, speed, chaos, vision, energy effects, CPU racers, CPU level
start() {   # start NAME [PARAMS]: the mode's match start, its parameters the defaults or PARAMS
    "$build/fzmode/fzmodec" --start "$mode" | grep '^start ' | cut -c7- > "$build/$1.json"
    [ -z "${2:-}" ] || python3 -I -c 'import json,sys; d=json.load(open(sys.argv[1])); d["params"]=json.loads(sys.argv[2]); json.dump(d,open(sys.argv[1],"w"))' "$build/$1.json" "$2"
}
start default
start long   '[36000,900,1,1,1,1,1,1,3]'   # 10 min, an effect every 15 s: 39 draws, every effect and a second bag
start speed  '[36000,900,1,1,0,0,0,1,3]'   # one kind alone: a bag of few effects, begun again often
start chaos  '[36000,900,1,0,1,0,0,1,3]'
start vision '[36000,900,1,0,0,1,0,1,3]'
start energy '[36000,900,1,0,0,0,1,1,3]'
start none   '[7200,900,1,0,0,0,0,1,3]'    # every kind off: no effect, the race alone

failed=0
verbose=${VERBOSE:-}
for run in "default 1" "default 2" "default 3 spread" "long 1" "long 7" "long 99" "long 12345 spread" "speed 5" "chaos 9" "vision 4" "energy 3" "none 4"; do
    set -- $run
    status=0; "$build/party_sim" "$build/$1.json" "$2" ${3:-} > "$build/out.txt" 2>&1 || status=$?
    if [ -n "$verbose" ] || [ $status -ne 0 ]; then cat "$build/out.txt"; fi
    echo "party_sim: $run: $(grep -c '^FAIL' "$build/out.txt" || true) failed checks, $(grep '^draws' "$build/out.txt" | cut -d, -f1-2), $(grep '^most operations' "$build/out.txt" | cut -d'(' -f1), $(tail -1 "$build/out.txt")"
    [ $status -eq 0 ] || failed=$((failed + 1))
done
[ $failed -eq 0 ] && echo "party_sim: PASS" || { echo "party_sim: FAIL ($failed races)"; exit 1; }
