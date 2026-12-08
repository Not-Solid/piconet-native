#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# mkrt.sh RT [BUILD]: a test runtime folder RT (a NEW folder, e.g. /mnt/d/FZero/<name>-rt-1): menu-dev's newest build's
# DLLs and both pipeline seeds, with BUILD's aurora-present.dll (+ .pdb; BUILD as build-win.sh's default) and an
# AURORA_COMMIT file holding THIS tree's commit (the one repo: the program and the DLL are of the same commit).
set -euo pipefail
SRC=$(cd "$(dirname "$0")" && pwd); WT=$(cd "$SRC/../../.." && pwd)
R=${1:?mkrt.sh RT [BUILD]}; B=${2:-$(dirname "$WT")/build-win}
. "$WT/port/native/app/tools/land-lib.sh"
MD=$(current_build /mnt/d/FZero/menu-dev)
[ ! -e "$R" ] || { echo "mkrt: $R exists"; exit 1; }
mkdir -p "$R"
for f in MSVCP140.dll MSVCP140_2.dll MSVCP140_ATOMIC_WAIT.dll SDL3.dll VCRUNTIME140.dll VCRUNTIME140_1.dll \
         libpng16.dll zlib1.dll; do cp -p "$MD/$f" "$R/"; done
cp -p "$B/aurora-present.dll" "$B/aurora-present.pdb" "$R/"
git -C "$WT" rev-parse HEAD > "$R/AURORA_COMMIT"
echo "$R from $MD: $(ls "$R" | wc -l) files"
