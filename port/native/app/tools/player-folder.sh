#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# player-folder.sh STAGE NEW: THE way to make a folder that leaves this PC by hand (a test build for a player, a try
# build sent on) from a stage folder (release-stage.sh build's, or any built program folder): NEW, a new folder, gets
# STAGE's files WITHOUT the symbol files (*.pdb, *.debug: kept here for reading crash reports), the stage's manifest
# (STAGED_FROM) and logs, then names-scan.py scans NEW whole (packed files opened). A hit: NEW is marked
# NOT-FOR-PLAYERS.txt (the refusal lines) and the script exits 3; nothing is deleted. Clean: NEW/NAMES-CHECKED.txt says
# when, from which stage and commit, and the scan's summary, and the script exits 0. A folder put together another way
# is scanned before it leaves with `port/native/app/tools/names-scan.py FOLDER` (handbook/app.md "Private names in
# shipped files"). The names are this user's own, from the environment; none is ever printed.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
die() { echo "player-folder: $*" >&2; exit 1; }
S=${1:?player-folder.sh STAGE NEW}; N=${2:?player-folder.sh STAGE NEW}
[ -d "$S" ] || die "no folder $S"
[ ! -e "$N" ] || die "$N exists (a new folder each time)"
mkdir -p "$N"
tar -C "$S" --exclude='*.pdb' --exclude='*.PDB' --exclude='*.debug' --exclude=STAGED_FROM --exclude='*.log' -cf - . | tar -C "$N" -xf -
left=$(cd "$S" && find . -type f \( -iname '*.pdb' -o -iname '*.debug' -o -name STAGED_FROM -o -name '*.log' \) | wc -l)
commit=; [ ! -f "$S/STAGED_FROM" ] || commit=$(sed -n 's/^commit //p' "$S/STAGED_FROM" | head -1)
echo "player-folder: $N from $S${commit:+ (commit ${commit:0:12})}: $(find "$N" -type f | wc -l) files; $left left out (symbol files, the manifest, logs)"
set +e
out=$(python3 -I "$here/names-scan.py" --quiet "$N" 2>&1); rc=$?
set -e
echo "$out" | grep -E '^names-scan: (REFUSED|[0-9])'
if [ "$rc" != 0 ]; then
  { echo "NOT FOR PLAYERS: player-folder.sh refused this folder (names-scan.py exit $rc, $(date '+%Y-%m-%d %H:%M'))."
    echo "$out" | grep -E '^names-scan: (REFUSED|[0-9])'; } > "$N/NOT-FOR-PLAYERS.txt"
  die "REFUSED: $N holds the building user's name or home path (above; marked $N/NOT-FOR-PLAYERS.txt): build it again from a tree whose build maps them out"
fi
{ echo "Checked by port/native/app/tools/player-folder.sh, $(date '+%Y-%m-%d %H:%M'): no file holds the building user's names or home path."
  echo "From the stage $(basename "$S")${commit:+, commit $commit}."
  echo "$out" | grep -E '^names-scan: [0-9]'; } > "$N/NAMES-CHECKED.txt"
echo "player-folder: $N may leave this PC (NAMES-CHECKED.txt written; a file added later is not checked: run names-scan.py again)"
