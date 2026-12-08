#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# The fzmode gate: the C++ compiler against the C# one it ports, byte for byte (package, hash, share code, budget,
# errors and warnings, each at its line).
#   tests/gate.sh [--win] [--record]
# 1. the tables (src/gen/fzmode_tables.g.h) are what the protocol gives (tools/gen_tables.py --check)
# 2. builds the library and fzmodec for Linux (CMake + Ninja, -j16); --win also compiles and links fzmodec.exe with the
#    native program's Windows toolchain (port/native/tools/win-toolchain.sh; not run)
# 3. compares, on every .fzmode of the protocol repository, every source in the record tests/corpus.jsonl.xz (the mode
#    files found in ~/projects' checkouts, the C# test suite's 1250 compiled sources and its 2 library ones, and fuzz
#    variants) and FUZZ new fuzz variants of the protocol's files (seed FUZZ_SEED):
#      with the C# oracle (ORACLE: a command that compiles each path with Online.Protocol's ModeCompiler.Compile
#      and prints the same blocks as fzmodec, taking --library FILE and --stdin-list as fzmodec does; a small console
#      program over the protocol's net/src/Online.Protocol sources: tests/oracle/build.sh builds the three, default
#      their folder FZMODE_ORACLE_OUT): live, everything;
#      without it (or ORACLE=none): the record's sources against the C#'s answers kept in the record (the protocol files and new fuzz
#      variants need the oracle: they are counted as not compared).
# 4. the C entry points past the compile on the protocol's modes, and the sub-gates tests/gate_*.sh: gate_read.sh
#    (ModePackage.Read and ModeCode.Check on every compiled package and 4000 broken ones, against oracle-read) and
#    gate_terms.sh (ModePackage.Start, ModeStart.ToJson, ModeTerms, ModeMachines.Of over a spread of parameters and
#    teams, against oracle-terms); each keeps its own record in tests/ for a run without the oracles.
#    --record (with ORACLE) writes the record again from the oracle: after a protocol change, then review.
# Environment: PROTOCOL (default the runner's external/protocol), OUT (default the folder fzmode-gate beside this
# worktree), FUZZ (300), FUZZ_SEED (1), CXX/CC (default the native build's LLVM, else c++/cc), LLVM_BIN.
# Runs its compiles under the house locks itself.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
runner=$(cd "$here/../../.." && pwd)
WIN=0; RECORD=0
for a in "$@"; do
  case $a in --win) WIN=1;; --record) RECORD=1;; *) echo "gate: unknown argument $a"; exit 2;; esac
done
PROTOCOL=${PROTOCOL:-$runner/external/protocol}
OUT=${OUT:-$(dirname "$runner")/fzmode-gate}
FUZZ=${FUZZ:-300}
FUZZ_SEED=${FUZZ_SEED:-1}
LLVM_BIN=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
# the oracles tests/oracle/build.sh builds (FZMODE_ORACLE_OUT, default the folder fzmode-oracle beside the worktree)
ORACLE_DIR=${FZMODE_ORACLE_OUT:-$(dirname "$runner")/fzmode-oracle}
if [ -z "${ORACLE:-}" ] && [ -x "$ORACLE_DIR/oracle.sh" ]; then ORACLE=$ORACLE_DIR/oracle.sh; fi
if [ "${ORACLE:-}" != none ]; then
  [ -n "${ORACLE_READ:-}" ] || [ ! -x "$ORACLE_DIR/oracle-read.sh" ] || export ORACLE_READ=$ORACLE_DIR/oracle-read.sh
  [ -n "${ORACLE_TERMS:-}" ] || [ ! -x "$ORACLE_DIR/oracle-terms.sh" ] || export ORACLE_TERMS=$ORACLE_DIR/oracle-terms.sh
fi
ORACLE=${ORACLE:-}
[ "$ORACLE" != none ] || ORACLE=
if [ -x "$LLVM_BIN/clang++" ]; then CXX=${CXX:-$LLVM_BIN/clang++}; CC=${CC:-$LLVM_BIN/clang}; fi
CXX=${CXX:-c++}; CC=${CC:-cc}
LOCK=(flock -s "$HOME/projects/mode-notes/game240.lock" flock -s -o "$HOME/projects/mode-notes/heavy.lock")
[ -f "$PROTOCOL/net/src/Online.Protocol/Modes/ModeCompiler.cs" ] || { echo "gate: no protocol at $PROTOCOL"; exit 1; }
[ "$RECORD" = 0 ] || [ -n "$ORACLE" ] || { echo "gate: --record needs ORACLE"; exit 2; }
mkdir -p "$OUT"
fail=0

echo "gate: protocol $(git -C "$PROTOCOL" rev-parse --short HEAD 2>/dev/null || echo '?'), out $OUT, oracle ${ORACLE:-none (the records)}"
python3 -I "$here/tools/gen_tables.py" "$PROTOCOL" "$here/src/gen/fzmode_tables.g.h" --check || fail=1

"${LOCK[@]}" cmake -S "$here" -B "$OUT/linux" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$CXX" \
  -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_FLAGS="-march=x86-64-v3 -Werror" > "$OUT/cmake.txt"
"${LOCK[@]}" ninja -C "$OUT/linux" -j 16 > "$OUT/ninja.txt" || { cat "$OUT/ninja.txt" | tail -40; exit 1; }
FZ=$OUT/linux/fzmodec
echo "gate: linux $FZ"

if [ "$WIN" = 1 ]; then
  . "$runner/port/native/tools/win-toolchain.sh"
  W=$OUT/win; mkdir -p "$W"
  # one line (WIN_INC has line breaks); clang's own intrinsics headers ahead of MSVC's (the STL's AVX2 paths), as
  # tools/fastbuild.py builds the native program's C++
  WF=$(echo $WIN_T -isystem "$("$LLVM_BIN/clang" -print-resource-dir)/include" $WIN_INC)
  objs=()
  for f in "$here"/src/*.cpp; do
    o=$W/$(basename "$f" .cpp).obj; objs+=("$o")
    echo "$LLVM_BIN/clang++ $WF -std=c++17 -O2 -Wall -Wextra -Werror -ffp-contract=off -fno-fast-math -I $here/include -I $here/src -c $f -o $o"
  done > "$W/compile.txt"
  echo "$LLVM_BIN/clang $WF -O2 -Wall -Wextra -Werror -I $here/include -c $here/tools/fzmodec.c -o $W/fzmodec.obj" >> "$W/compile.txt"
  "${LOCK[@]}" xargs -P 16 -I CMD sh -c CMD < "$W/compile.txt"
  # shellcheck disable=SC2086
  "$LLVM_BIN/lld-link" /nologo /out:"$W/fzmodec.exe" /subsystem:console /machine:x64 "$W/fzmodec.obj" "${objs[@]}" \
    $WIN_LIBPATH msvcrt.lib msvcprt.lib ucrt.lib vcruntime.lib oldnames.lib kernel32.lib /nodefaultlib:libcmt.lib
  echo "gate: windows $W/fzmodec.exe (built, not run)"
fi

# the inputs
C=$OUT/corpus
mkdir -p "$C"   # (files are written over; the lists say what runs)
kinds=$(python3 -I "$here/tests/corpus.py" unpack "$here/tests/corpus.jsonl.xz" "$C")
find "$PROTOCOL" -name '*.fzmode' -not -path '*/.git/*' | sort > "$C/protocol.list"
python3 -I "$here/tests/fuzz.py" "$FUZZ_SEED" "$FUZZ" "$C/newfuzz" $(cat "$C/protocol.list") > "$C/newfuzz.list"

run() {  # run COMPILER KIND OUTFILE
  local lib=()
  [ -f "$C/$2.library" ] && lib=(--library "$(cat "$C/$2.library")")
  "$1" "${lib[@]}" --stdin-list < "$C/$2.list" > "$3"
}
total=0
for k in $kinds protocol newfuzz; do
  run "$FZ" "$k" "$C/$k.cxx"
  n=$(wc -l < "$C/$k.list"); total=$((total + n))
  if [ -n "$ORACLE" ]; then
    run "$ORACLE" "$k" "$C/$k.csharp"
    python3 -I "$here/tests/corpus.py" compare "$C/$k.csharp" "$C/$k.cxx" "$k (live C#)" || fail=1
    if [ -f "$C/$k.expected" ] && ! cmp -s "$C/$k.expected" "$C/$k.csharp"; then
      echo "gate: $k: the C# no longer gives the record's answers (the protocol changed?): --record, then review"
      [ "$RECORD" = 1 ] || fail=1
    fi
  elif [ -f "$C/$k.expected" ]; then
    python3 -I "$here/tests/corpus.py" compare "$C/$k.expected" "$C/$k.cxx" "$k (recorded C#)" || fail=1
  else
    echo "$k: $n not compared (no ORACLE)"
  fi
done

# the C entry points past the compile, on the protocol's modes: the match start's package and hash are the compile's,
# and the package reads back as itself
"$FZ" --start --stdin-list < "$C/protocol.list" > "$C/protocol.start"
python3 -I - "$C/protocol.start" <<'PY' || fail=1
import base64, json, sys
blocks, n, bad = open(sys.argv[1], encoding="utf-8").read().split("\n== "), 0, 0
for b in blocks:
    f = dict(l.split(" ", 1) for l in b.split("\n")[1:] if " " in l)
    if f.get("package", "-") == "-":
        continue
    n += 1
    start = json.loads(f["start"])
    if base64.b64decode(start["package"]).hex() != f["package"] or start["hash"] != f["hash"] or f["read"] != f["hash"] \
            or not isinstance(json.loads(f["rules"]), dict):
        bad += 1
        print("  C API:", b.split("\n")[0])
print(f"c api: {n} compiled modes started and read back, {n - bad} as compiled")
sys.exit(1 if bad or n == 0 else 0)
PY

# the sub-gates (tests/gate_*.sh): the package read back, the match start and the terms; each told the build, the
# corpus folder and the oracle, each printing its counts and failing on a difference
for g in "$here"/tests/gate_*.sh; do
  [ -e "$g" ] || continue
  FZBUILD=$OUT/linux CORPUS=$C ORACLE=${ORACLE:-none} RECORD=$RECORD bash "$g" || fail=1
done

if [ "$RECORD" = 1 ]; then
  args=()
  for k in $kinds; do
    [ "$k" = fuzz ] && continue
    lib=-; [ -f "$C/$k.library" ] && lib=$(cat "$C/$k.library")
    args+=("$k" "$C/$k.list" "$C/$k.csharp" "$lib")
  done
  args+=(fuzz "$C/newfuzz.list" "$C/newfuzz.csharp" -)
  python3 -I "$here/tests/corpus.py" record "$here/tests/corpus.jsonl.xz" "${args[@]}"
fi

[ "$fail" = 0 ] && echo "gate: PASS ($total sources)" || echo "gate: FAIL"
exit $fail
