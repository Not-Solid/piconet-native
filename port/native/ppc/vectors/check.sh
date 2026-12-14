#!/usr/bin/env bash
# check.sh: the float vectors' check (CI step "float vectors"; handbook/sim.md). Builds check.cpp with gekko_fp.h,
# ppc_fp.c and fzmode's GameSqrt and runs every row of every file in this folder, then of each folder named on the
# command line (the full sets), and says rows checked and rows different per file. It also checks that
# gekko_fp_table.h is what gekko_fp_table.py writes from the index files. Exit 1 on any difference.
#   port/native/ppc/vectors/check.sh [--hash] [FULL-SET-FOLDER...]
#     --hash: GameSqrt over all 2^32 singles, its FNV-1a 64 hash (gamesqrt.tsv's header names the expected one)
#   CC, CXX: the compilers (default cc, c++). x86-64: built for x86-64-v3 (hardware FMA), as the program is.
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
ppc=$(dirname "$here")
native=$(dirname "$ppc")
CC=${CC:-cc}
CXX=${CXX:-c++}
arch=""
[[ $(uname -m) == x86_64 ]] && arch="-march=x86-64-v3"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

python3 -I "$ppc/gekko_fp_table.py" --check

common="-O2 $arch -ffp-contract=off -fno-fast-math -fwrapv -fno-strict-aliasing -Wall -Wextra"
"$CC" -std=gnu17 $common -frounding-math -I "$ppc" -I "$native/sim" -c "$ppc/ppc_fp.c" -o "$out/ppc_fp.o"
for f in operators format; do   # fzmode's GameSqrt and what its file links
  "$CXX" -std=c++20 $common -I "$native/fzmode/src" -I "$native/fzmode/include" -c "$native/fzmode/src/$f.cpp" \
    -o "$out/$f.o"
done
"$CXX" -std=c++20 $common -c "$here/check.cpp" -o "$out/check.o"
"$CXX" -o "$out/check" "$out/check.o" "$out/ppc_fp.o" "$out/operators.o" "$out/format.o" -lm
"$out/check" "$here" "$@"
