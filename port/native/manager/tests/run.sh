#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# The team manager's own checks: builds the library, piconet-manager and the tests, runs the tests (test_manager.cpp),
# then plays one season at the command line with the stand-in race. No game and no disc; Linux or WSL with cmake, a
# C++20 compiler and liblzma's headers (liblzma-dev). About a minute.
#
#   port/native/manager/tests/run.sh
#
# MANAGER_BUILD: where it builds (default ~/.cache/piconet-manager/build).
set -euo pipefail
cd "$(dirname "$0")/../../../.."
[ -e external/protocol/protocol/generated/replay_file.g.h ] || git submodule update --init external/protocol
build=${MANAGER_BUILD:-$HOME/.cache/piconet-manager/build}
mkdir -p "$build"
cmake -S port/native/manager -B "$build" -DCMAKE_BUILD_TYPE=Release > "$build/configure.log" 2>&1 || { tail -20 "$build/configure.log"; exit 1; }
cmake --build "$build" -j "$(nproc)" > "$build/build.log" 2>&1 || { grep -E -A8 "error|Error" "$build/build.log" | head -60; exit 1; }

"$build/manager_tests"

# one season at the command line: a new team, each race written as its mode file and raced by the stand-in
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
m() { "$build/piconet-manager" --dir "$dir" "$@"; }
m new --name "Test Team" --tag TEST --seed 5 > /dev/null
m develop drive > /dev/null
m build standing 1 > /dev/null
for race in 1 2 3 4 5; do
    m race > /dev/null
    [ -s "$dir/Modes/Team Manager.fzmode" ] || { echo "manager: race $race wrote no mode file"; exit 1; }
    m simulate > /dev/null
done
m status | grep -q "season 2" || { echo "manager: five races did not end the season"; m status; exit 1; }
m table > /dev/null
m ledger > /dev/null
m online | grep -q "No" || { echo "manager: an empty Replays folder booked a race"; exit 1; }
echo "manager: a season at the command line: $(m status | grep -i -m1 ticket | sed 's/^ *//')"
echo "manager: PASS"
