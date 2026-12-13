#!/usr/bin/env bash
# check.sh: the matrix vectors (L-ARM.3; mtx_check.c says what they are, handbook/sim.md "The matrix library's fast
# paths"). Builds ppc_mtx.c, ppc_mem.c and ppc_fp.c with the program's float flags and runs every entry against mtx.tsv:
#   x86-64: -march=x86-64-v3 in modes 0 (fast paths), 1 (both ways, compared) and 2 (old code), then once more with
#           -DPPC_TINY_GUARD=1 (the tested forms of every non-x86 host, so also no fast paths)
#   any other host (AArch64): its own build, mode 0 (the old code: MTX_FAST is 0 there)
#   port/native/ppc/vectors/mtx/check.sh [--record]   (--record: write mtx.tsv from the x86-64-v3 build, mode 0)
# CC: the compiler (default cc; clang or gcc). Exit 1 on any difference.
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
ppc=$(cd "$here/../.." && pwd)
native=$(dirname "$ppc")
CC=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
x86=0; [[ $(uname -m) == x86_64 ]] && x86=1
common="-std=gnu17 -O2 -ffp-contract=off -fno-fast-math -frounding-math -fwrapv -fno-strict-aliasing -Wall -Wextra"
build() {   # build NAME EXTRA-FLAGS...
  local name=$1; shift
  mkdir -p "$out/$name"
  for f in ppc_mtx ppc_mem ppc_fp; do
    "$CC" $common "$@" -I "$ppc" -I "$native/sim" -c "$ppc/$f.c" -o "$out/$name/$f.o"
  done
  "$CC" $common "$@" -I "$ppc" -I "$native/sim" -DMTX_TSV_DEFAULT="\"$here/mtx.tsv\"" -c "$here/mtx_check.c" \
    -o "$out/$name/mtx_check.o"
  "$CC" -o "$out/$name/mtx_check" "$out/$name"/*.o -lm
}
if [[ ${1:-} == --record ]]; then
  [[ $x86 == 1 ]] || { echo "check.sh --record: the recording is the x86-64-v3 build's" >&2; exit 2; }
  build v3 -march=x86-64-v3
  "$out/v3/mtx_check" --record > "$here/mtx.tsv"
  echo "wrote $here/mtx.tsv"; exit 0
fi
if [[ $x86 == 1 ]]; then
  build v3 -march=x86-64-v3
  for m in 0 1 2; do "$out/v3/mtx_check" --mode $m --nan-exact; done
  build tested -march=x86-64-v3 -DPPC_TINY_GUARD=1
  "$out/tested/mtx_check"
else
  build host
  "$out/host/mtx_check"
fi
