#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# gen_tree.sh PORTABLE DECOMP SPLIT OUT: stage 0's generated tree with the presentation closure (--presentation) and
# the race's rule sites (port/native/sim/rule-sites*.tsv), for the native renderer's build (build.sh).
# The same steps as port/native/sim/gen_tree.sh (which this does not change): stage 0's folder copied to OUT/portable,
# the rule rows and the renderer's own (gfx-sites.tsv) appended to the copy's site table, then `portable.py generate --presentation`. OUT must be new.
# Run under the house locks like any compile.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
P=$(cd "${1:?PORTABLE}" && pwd); D=$(cd "${2:?DECOMP}" && pwd); SP=$(cd "${3:?SPLIT}" && pwd); O=${4:?OUT}
CLANG=${CLANG:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin/clang}
[ ! -e "$O" ] || { echo "gen_tree: $O exists; give a new folder"; exit 1; }
mkdir -p "$O"; O=$(cd "$O" && pwd)
mkdir "$O/portable"
cp "$P"/*.py "$P"/*.tsv "$P"/*.sh "$O/portable/"
{ cat "$P/site-overrides.tsv"; echo; for t in "$here"/../sim/rule-sites*.tsv "$here"/gfx-sites.tsv; do grep -v -e '^decomp commit' -e '^#' "$t"; done; } \
  > "$O/portable/site-overrides.tsv"
python3 "$O/portable/portable.py" generate --presentation --decomp "$D" --split "$SP" --out "$O/tree" --clang "$CLANG"
