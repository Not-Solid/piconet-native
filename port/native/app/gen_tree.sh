#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# gen_tree.sh PORTABLE DECOMP SPLIT OUT: the generated tree for the native program: stage 2's (port/native/sim/
# gen_tree.sh: stage 0's generator with the race's rule sites) with the presentation closure (--presentation), stage
# 3b's gfx-sites.tsv and this folder's app-sites.tsv as well. Nothing of
# stage 0's or stage 2's is changed: their folders are copied and the rows appended to the copy's table.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
P=$(cd "${1:?PORTABLE}" && pwd); D=$(cd "${2:?DECOMP}" && pwd); SP=$(cd "${3:?SPLIT}" && pwd); O=${4:?OUT}
[ ! -e "$O" ] || { echo "gen_tree: $O exists; give a new folder"; exit 1; }
mkdir -p "$O/in"; O=$(cd "$O" && pwd)
cp -r "$P" "$O/in/portable"; rm -rf "$O/in/portable/__pycache__"
# the drawing's rows (port/native/gfx/gfx-sites.tsv) but those stage 0's table already carries (the same file and
# text: [stage0] 3a5468b took the ones for units the sim's tree also has), then the program's own
{ echo; python3 -I - "$P/site-overrides.tsv" "$here/../gfx/gfx-sites.tsv" <<'PY'
import sys
def rows(p):
    return [l.rstrip("\n") for l in open(p) if l.strip() and not l.startswith(("#", "decomp commit"))]
have = {(r.split("\t")[1], r.split("\t")[3].strip()) for r in rows(sys.argv[1])}
for r in rows(sys.argv[2]):
    f = r.split("\t")
    if (f[1], f[3].strip()) not in have:
        print(r)
PY
  grep -v -e '^decomp commit' -e '^#' "$here/app-sites.tsv"; } >> "$O/in/portable/site-overrides.tsv"
SIM_GEN_ARGS=--presentation bash "$here/../sim/gen_tree.sh" "$O/in/portable" "$D" "$SP" "$O/gen"
ln -s gen/tree "$O/tree"
echo "gen_tree: $(grep -v -e '^decomp commit' -e '^#' -e '^$' "$here/app-sites.tsv" | wc -l) app rows in $O/tree"
