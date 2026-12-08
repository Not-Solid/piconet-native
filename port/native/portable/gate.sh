#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# gate.sh DECOMP SPLIT OUT SIM [CLANG [PPC]]: the stage-0 gate, start to end.
#   1. generate OUT twice (the second run into OUT.again, with another job count and hash seed): byte-identical
#   2. every unit compiles for x86-64-v3 and AArch64 with the sim's float rules (check.py)
#   3. every changed line against the decomp, units and headers, is of a known mechanical class, and every
#      site the fused-multiply-add rule fuses is marked (diffcheck.py)
#   4. the generator's own tests
#   5. with PPC (stage 1's port/native, holding ppc/ppc_ops.h and ppc/ppc_mtx.h): the tree compiled against the
#      real headers, 0 errors on both targets (check/ is then that compile's logs)
# DECOMP: a checkout of the decomp at the pinned commit. SPLIT: split.sh's output for that commit.
# SIM: stage 2's port/native/sim (sim_mem.h, the memory rule every unit is written to).
# Heavy steps (the compiles) belong under the machine's build locks; this script takes none itself.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
decomp=$1; split=$2; out=$3; sim=$4; clang=${5:-${PORTABLE_CLANG:-clang}}; ppc=${6:-}
export PORTABLE_CLANG=$clang
python3 "$here/portable.py" generate --no-cache --decomp "$decomp" --split "$split" --out "$out" --clang "$clang" --stubs
PYTHONHASHSEED=4242 python3 "$here/portable.py" generate --no-cache --decomp "$decomp" --split "$split" --out "$out.again" \
  --clang "$clang" --stubs --jobs 5
if diff -r "$out" "$out.again" -x check > /dev/null; then
  echo "gate 3: two runs, byte-identical ($(cd "$out" && find . -type f -not -path './check/*' | sort | xargs sha256sum | sha256sum | cut -c1-16), $(find "$out" -type f -not -path '*/check/*' | wc -l) files)"
else
  echo "gate 3: THE TWO RUNS DIFFER" >&2; diff -rq "$out" "$out.again" -x check | head >&2; exit 1
fi
python3 "$here/check.py" "$out" --clang "$clang" --sim "$sim"
python3 "$here/diffcheck.py" --decomp "$decomp" "$out"
python3 -m unittest discover -s "$here/tests" 2>&1 | tail -3
if [ -n "$ppc" ]; then
  echo "against stage 1's headers ($ppc):"
  python3 "$here/check.py" "$out" --clang "$clang" --sim "$sim" --ppc "$ppc"
fi
