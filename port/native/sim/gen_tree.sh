#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# gen_tree.sh PORTABLE DECOMP SPLIT OUT: stage 0's generated tree with the race's rule sites in (rule-sites.tsv).
#   PORTABLE  stage 0's folder (port/native/portable at the commit to use; read only: it is copied)
#   DECOMP    the decomp checkout at the commit both tables were checked on
#   SPLIT     dtk's split of that commit (stage 0's split.sh)
#   OUT       a new folder: OUT/tree is the tree for build.sh; OUT/portable the copy of stage 0's generator that
#             made it (an existing OUT is refused: nothing is deleted)
#
# The image's rules that change the race become C at the place in the game's code where the image patched it
# (README.md, "The rule sites"). Each is a row of rule-sites.tsv, in the format and with the checks of stage 0's
# own site-overrides.tsv (sites.py): the decomp's exact text and what stands there instead, applied before every
# other pass, so the generator's passes (the memory rule among them) run over the rule's text as over the game's.
# Until stage 0's generator reads rule-sites.tsv beside its own table, this copies its folder and appends the rows
# to the copy's table: nothing of stage 0's is changed. Run under the house locks like any compile.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
P=$(cd "${1:?PORTABLE}" && pwd); D=$(cd "${2:?DECOMP}" && pwd); SP=$(cd "${3:?SPLIT}" && pwd); O=${4:?OUT}
CLANG=${CLANG:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin/clang}
[ ! -e "$O" ] || { echo "gen_tree: $O exists; give a new folder"; exit 1; }
mkdir -p "$O"; O=$(cd "$O" && pwd)
mkdir "$O/portable"
cp "$P"/*.py "$P"/*.tsv "$P"/*.sh "$O/portable/"
# rule-sites.tsv and every rule-sites-<group>.tsv beside it, in name order
{ cat "$P/site-overrides.tsv"; echo; for t in "$here"/rule-sites*.tsv; do grep -v -e '^decomp commit' "$t"; done; } \
  > "$O/portable/site-overrides.tsv"
# SIM_GEN_ARGS: more arguments for `portable.py generate` (the native program's tree: --presentation)
PORTABLE_PPC_MTX="$here/../ppc/ppc_mtx.h" python3 "$O/portable/portable.py" generate --decomp "$D" --split "$SP" --out "$O/tree" --clang "$CLANG" ${SIM_GEN_ARGS:-}
# every rule row must have been applied (stage 0's run stops on a row whose text is gone; this counts them)
rows=$(cat "$here"/rule-sites*.tsv | grep -v -e '^decomp commit' -e '^#' -e '^$' | wc -l)
echo "gen_tree: $rows rule rows in $O/tree"
