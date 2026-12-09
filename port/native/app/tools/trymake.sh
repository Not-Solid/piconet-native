#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# trymake.sh BIN RT TRY [gx]: a NEW try folder TRY (/mnt/d/...) in the owner's layout (nogx10, from nogx9's mktry.sh): the program
# BIN/piconet-native.exe (+ .pdb) with the pipeline seed BESIDE IT (no gate runs seedless again: nogx9's find), the renderer
# RT/aurora-present.dll (+ .pdb), the DLLs (land-lib.sh's DLLS, VC_DLLS and VELOPACK_DLL: the lists a landing ships), bundle, fonts
# and race.win of the menu-dev build MD (default: menu-dev's newest complete build, land-lib.sh current_build), the owner's start
# file (nogx5-gone-try2's .cmd text, read only; every path %~dp0; named CMDNAME, default "Start Piconet GONE try.cmd"), an empty
# aur\, and, only when SCRIPT=FILE is given, the check's menu script try-script.txt (trycheck.sh's default walk, WIDE=1, writes
# its own). The start file passes no AURORA_* switch (nogxC2 B6). Every input is checked BEFORE the folder is made, so a missing
# one never leaves a half-made folder (render1-vk67: the old SCRIPT default, ~/projects/pn-nogx9-out/try-script.txt, is gone, and
# its failed copy stopped the script before the seed: a folder with no fzr_imm_seed.bin). Nothing is deleted; an existing TRY refuses.
set -eu
BIN=$1; RT=$2; T=$3; MODE=${4:-}
. "$(dirname "$0")/land-lib.sh"
# (nogxC2 B6: F's set is the product, its switches are gone: the start file passes none; there is no GX path left for `gx`)
[ "$MODE" = gx ] && { echo "trymake: gx: the GX path is gone (nogxC2 B2-B6)"; exit 2; }
if [ -n "${MD:-}" ]; then M=/mnt/d/FZero/menu-dev/builds/$MD; else M=$(current_build /mnt/d/FZero/menu-dev); fi
C="/mnt/d/FZero/nogx5-gone-try2/Start Piconet GONE try.cmd"
CN=${CMDNAME:-Start Piconet GONE try.cmd}
SEED=${IMMSEED:-$(dirname "$0")/../../render/backends/aurora/seed/fzr_imm_seed.bin}
FILES=; for f in $DLLS $VC_DLLS $VELOPACK_DLL race.win; do [ "$f" = aurora-present.dll ] || FILES="$FILES $f"; done
[ -e "$T" ] && { echo "$T exists"; exit 1; }
miss=
for f in $FILES bundle fonts; do [ -e "$M/$f" ] || miss="$miss $M/$f"; done
for f in "$BIN/piconet-native.exe" "$BIN/piconet-native.pdb" "$RT/aurora-present.dll" "$RT/aurora-present.pdb" "$C"; do
  [ -f "$f" ] || miss="$miss $f"; done
[ -z "${SCRIPT:-}" ] || [ -f "$SCRIPT" ] || miss="$miss $SCRIPT"
[ "${IMMSEED:-}" = none ] || [ -f "$SEED" ] || miss="$miss $SEED"
[ -z "$miss" ] || { echo "trymake: missing, nothing made:$miss"; exit 1; }
mkdir "$T" "$T/aur"
for f in $FILES; do cp "$M/$f" "$T/$f"; done
cp -r "$M/bundle" "$T/bundle"
cp -r "$M/fonts" "$T/fonts"
cp "$BIN/piconet-native.exe" "$T/piconet-native.exe"; cp "$BIN/piconet-native.pdb" "$T/piconet-native.pdb"
cp "$RT/aurora-present.dll" "$T/aurora-present.dll"; cp "$RT/aurora-present.pdb" "$T/aurora-present.pdb"
sed -e 's/ & set "AURORA_[A-Z0-9_]*=[^"]*"//g' "$C" > "$T/$CN"
[ -z "${SCRIPT:-}" ] || cp "$SCRIPT" "$T/try-script.txt"
# IMMSEED=FILE (render1 step 5, decision 19): the immediate forms' seed beside the program as fzr_imm_seed.bin (lib/fzr/imm_seed.hpp;
# the start's walk tells its keys ahead). Default: the tree's own, render/backends/aurora/seed/fzr_imm_seed.bin. IMMSEED=none: none
if [ "${IMMSEED:-}" != none ]; then cp "$SEED" "$T/fzr_imm_seed.bin"; fi
if [ -f "$RT/AURORA_COMMIT" ]; then cp "$RT/AURORA_COMMIT" "$T/AURORA_COMMIT"; fi
echo "trymake: runtime files from $M"
ls "$T"; sha256sum "$T/piconet-native.exe" "$T/aurora-present.dll" | cut -c1-16
# (a try folder holds the pdbs and race.win: it is for this PC; a folder for someone else is made by player-folder.sh)
echo "trymake: $T is for this PC (pdbs, race.win): never hand it on; a folder for someone else: $(dirname "$0")/player-folder.sh STAGE NEW"
