#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# A race's mode file on the game's own mode interpreter (mode_sim.cpp): builds the manager with the core's sources
# and runs the fake races. No game and no disc; what run.sh needs. The core's sources take about four minutes the
# first time and are kept in the build folder.
#
#   port/native/manager/tests/mode_sim.sh
#
# MANAGER_SIM_BUILD: where it builds (default ~/.cache/piconet-manager/sim).
set -euo pipefail
cd "$(dirname "$0")/../../../.."
[ -e external/protocol/protocol/generated/replay_file.g.h ] || git submodule update --init external/protocol
build=${MANAGER_SIM_BUILD:-$HOME/.cache/piconet-manager/sim}
mkdir -p "$build"
cmake -S port/native/manager -B "$build" -DCMAKE_BUILD_TYPE=Release -DMANAGER_MODE_SIM=ON > "$build/configure.log" 2>&1 || { tail -20 "$build/configure.log"; exit 1; }
[ -e "$build/libmanager_core.a" ] || echo "mode_sim: compiling the core (once)"
cmake --build "$build" --target manager_mode_sim -j "$(nproc)" > "$build/build.log" 2>&1 || { grep -E -A8 "error|Error" "$build/build.log" | head -60; exit 1; }
"$build/manager_mode_sim"
