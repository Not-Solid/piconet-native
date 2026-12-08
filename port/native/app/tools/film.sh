#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# film.sh NAME EXE|DIR AURORA_DIR DATA_WIN FRAMES FIRST_FRAME LAST_FRAME FIRST_COPY LAST_COPY [HOLD_MS] [-- program args]
# A film of a stretch of a run: every true picture and every picture between of copies FIRST_COPY..LAST_COPY, in
# order, from one lockstep run (no window, hidden, muted; the menu's clock a field a frame, so two runs give the same
# film). The program waits HOLD_MS (300) at the end of frames FIRST_FRAME..LAST_FRAME (APP_TEST_FRAME_HOLD), so
# that Aurora draws and shoots all the pictures between of each copy (AURORA_REDRAW_SHOTS with
# AURORA_REDRAW_SHOTS_ALL=1, AURORA_TEST_FORCE_PICTURES=1). A copy is about the program's frame less 109 (the boot's
# frames show nothing): take the frames a few wider than the copies. DATA_WIN: a throwaway Windows folder holding
# docs\ and local\Piconet\settings.json (PICONET_DOCUMENTS, PICONET_LOCALAPPDATA) and builds.json.
# Out: WINCHECK_OUT/NAME/pics (wincheck.sh's, default ~/projects/mode-notes/wincheck): s-still-COPY-K.png (the true
# picture, drawn the pictures' way) and s-between-COPY-K.png (K 0..2), and tables/ (each copy's draws: class, tag,
# place). film.py makes the strip. The pictures come uncompressed (5 MB each, 3 GB a film of 110 copies): they are
# written again compressed here when FILM_PY names a Python with PIL (film.py squash), about a fifth the size.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
NAME=${1:?}; SRC=${2:?}; AUR=${3:?}; V=${4:?}; FRAMES=${5:?}; FA=${6:?}; FB=${7:?}; CA=${8:?}; CB=${9:?}; shift 9
HOLD=300; case ${1:-} in ''|--) ;; *) HOLD=$1; shift;; esac
[ "${1:-}" != -- ] || shift
OUT=${WINCHECK_OUT:-$HOME/projects/mode-notes/wincheck}
TMO=${TMO:-175} timeout 400 bash "$here/wincheck.sh" "$SRC" --aurora "$AUR" --frames "$FRAMES" --shots none --name "$NAME" \
  --env "GARAGE_BUILDS=$V\\builds.json" --env "PICONET_DOCUMENTS=$V\\docs" --env "PICONET_LOCALAPPDATA=$V\\local" \
  --env "APP_TEST_FRAME_HOLD=$FA-$FB:$HOLD" --env "AURORA_REDRAW_SHOTS=$(seq -s, "$CA" "$CB")" --env AURORA_REDRAW_SHOTS_ALL=1 \
  --env AURORA_TEST_FORCE_PICTURES=1 ${FILM_ENV:+--env "$FILM_ENV"} \
  -- --shots "D:\\FZero\\wincheck-runs\\$NAME\\pics\\s:100" "$@" 2>&1 | grep -E 'wincheck .*(PASS|FAIL)|why|Aurora:|time:'
R=$OUT/$NAME; mkdir -p "$R/tables"
cp /mnt/d/FZero/wincheck-runs/"$NAME"/pics/*.csv "$R/tables/" 2>/dev/null
[ -z "${FILM_PY:-}" ] || "$FILM_PY" "$here/film.py" squash "$R"
echo "film: $(ls "$R/pics" | grep -c still) stills, $(ls "$R/pics" | grep -c between) pictures between in $R/pics"
