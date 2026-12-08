#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# start-report-gate.sh EXE: land.sh's gate "start-report" (land-gates.txt). One hidden start of the build as a player
# (APP_TEST_START_AS_PLAYER=1: a player's decisions, the window hidden), through the driver, asserting the start
# report (handbook/driver.md "State and the start report"): every unit says a row, none was decided by the hidden
# switch, updates and Discord status follow a player's rules, the pads are virtual, the driver attached. The test is
# port/native/driver/tests/real/test_gate_as_player.py; its trace stays in the run's folder (drive trace DIR reads a
# failure). About 15-25 s: the program staged once, one game.
#   START_REPORT_OUT   the run's folder (default ~/projects/mode-notes/land/logs/start-report-TIME)
# A landing's games wait for no game cap (as its start check and exact gate do not): the driver's own cap check
# (DRIVE_GAME_CAP) is for agents' tests, so it is set wide here.
set -u
here=$(cd "$(dirname "$0")" && pwd)
exe=${1:?start-report-gate.sh EXE}
drv=$here/../../driver
out=${START_REPORT_OUT:-$HOME/projects/mode-notes/land/logs/start-report-$(date +%Y%m%d-%H%M%S)}
DRIVE_GAME_CAP=99 exec timeout -k 10 300 "$drv/drive" run "$drv/tests/real/test_gate_as_player.py" --exe "$exe" \
  --pictures off --out "$out"
