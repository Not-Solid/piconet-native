#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build.sh TREE PPC OUT: the native sim library for x86-64-v3 and AArch64.
#   TREE  stage 0's generated tree (port/native/portable: portable.py generate --out TREE)
#   PPC   stage 1's folder (port/native/ppc at the commit to link)
#   OUT   the build folder: OUT/<target>/libpiconet_sim.a, OUT/<target>/{link.tsv,dupes.tsv,tree-failed.tsv},
#         OUT/x86-64-v3/simrun (the comparison tool's native side, port/native/tools)
# Every unit of the tree is compiled; a unit that does not compile is listed in tree-failed.tsv and its functions
# become loud stubs (mklink.py): nothing is stubbed silently. AArch64: objects and the archive only (this PC has no
# AArch64 sysroot to link with). Compiles run under the house locks:
# SIM_CFLAGS adds flags to this folder's own units only (a measuring build: SIM_CFLAGS=-DSIM_TASK_TIMERS).
# SIM_COVERAGE=1: a coverage build, x86-64-v3 only: clang's source-based coverage on the tree, stage 1 and this
# folder (no value profiling: the counters only), simrun linked with the profile runtime; LLVM_PROFILE_FILE names
# the counts a run writes (llvm-profdata merge, llvm-cov report/export against OUT/x86-64-v3/simrun).
#   flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/sim/build.sh ...
# The native program's tree (port/native/app/build.sh's notes): SIM_TREE_CFLAGS adds flags to the tree's units
# (-DPORTABLE_DEVICES), SIM_TREE_INCDIR a folder of headers they include (port/native/gfx: portable_devices.h; its
# headers count in the object cache's key), SIM_TARGETS the targets (default: x86-64-v3 aarch64).
# OBJCACHE=DIR reuses a tree unit's object from an earlier build when the unit's text, the headers it can include
# (the tree's, stage 1's, this folder's, the generated facts), the compiler and the flags are the same (DIR/<sha256>.o);
# `build.sh --no-cache ...` compiles every unit. The run prints its hits and misses.
set -euo pipefail
[ "${1:-}" != "--no-cache" ] || { OBJCACHE=; shift; }
OBJCACHE=${OBJCACHE:-}
here=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "${1:?TREE}" && pwd); PPC=$(cd "${2:?PPC}" && pwd); O=${3:?OUT}; mkdir -p "$O"; O=$(cd "$O" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
J=${JOBS:-16}
TOOLS=$here/../tools
# the sim's rules (native-runner-study 2.1; stage 0's check.py and stage 1's build.sh): no contraction, no fast
# maths, wrapping integers, no strict aliasing, the optimiser leaves each float operation as written. The tree's
# units read the arena's base once a function (SIM_BIAS_ONCE: sim_mem.h SIM_BIAS)
COMMON="-std=gnu17 -O2 -ffp-contract=off -fno-fast-math -frounding-math -fwrapv -fno-strict-aliasing -fno-pic"
TREE_FLAGS="-fno-builtin -ffreestanding -nostdlibinc -w -DSIM_BIAS_ONCE -Wno-error=implicit-function-declaration -Wno-error=int-conversion
 -Wno-error=incompatible-pointer-types -Wno-error=implicit-int -Wno-error=incompatible-function-pointer-types
 -Wno-error=return-type ${SIM_TREE_CFLAGS:-}${SIM_TREE_INCDIR:+ -I $SIM_TREE_INCDIR}"
PPC_SRC="ppc_fp.c ppc_mem.c ppc_mtx.c ppc_rel.c ppc_stcoli.c ppc_rt.c"
COV=""; TARGETS=${SIM_TARGETS:-x86-64-v3 aarch64}
if [ "${SIM_COVERAGE:-0}" = 1 ]; then COV="-fprofile-instr-generate -fcoverage-mapping -mllvm -disable-vp=true"; TARGETS=x86-64-v3; fi
SIM_SRC="sim_arena.c sim_state.c sim_step.c sim_image.c sim_seat.c sim_frame.c sim_sdk.c sim_fastcast.c sim_imgdec.c sim_movie.c sim_axfx.c sim_demo.c $(cd "$here" && ls sim_rules*.c | tr '\n' ' ')"

mkdir -p "$O/gen"
python3 -I "$here/gen_facts.py" "$O/gen/sim_facts.h"
# Quick Play's courses, the demo's list (gen_courses.py): from the protocol beside its generated headers
PROTO_GEN=${PROTOCOL_GENERATED:-$here/../../../external/protocol/protocol/generated}
python3 -I "$here/gen_courses.py" "$PROTO_GEN/../.." "$O/gen/sim_courses.h" || exit 1
# the Practice page's built-in modes (../app/gen_modes.py): Quick Play's set from the protocol's quickplay folder
python3 -I "$here/../app/gen_modes.py" "$PROTO_GEN/../.." "$O/gen/app_modes.g.h" || exit 1

for target in $TARGETS; do
  case $target in
    x86-64-v3) T="--target=x86_64-unknown-linux-gnu -march=x86-64-v3"; HOSTINC="" ;;
    aarch64)   T="--target=aarch64-linux-gnu"; HOSTINC="-ffreestanding -nostdlibinc" ;;
    # Windows x86-64 (../tools/win-toolchain.sh): the tree and stage 1 as GNU C, this folder's units with the
    # Windows SDK's headers and sim_os_win.c for sim_os_posix.c; objects and the archive (the program's link is
    # port/native/app/build-win.sh)
    x86-64-v3-win) . "$here/../tools/win-toolchain.sh"; T=$WIN_TREE_T; HOSTINC="$WIN_T $WIN_INC" ;;
  esac
  OSFILE=sim_os_posix.c; OWNT=$T
  if [ "$target" = x86-64-v3-win ]; then OSFILE=sim_os_win.c; OWNT=; fi
  B=$O/$target; rm -rf "$B"; mkdir -p "$B/tree" "$B/ppc" "$B/sim"
  # the generated tree, one object per unit
  ( cd "$TREE/src" && find . -name '*.c' | sort ) > "$B/units.txt"
  INCHASH=
  if [ -n "$OBJCACHE" ]; then
    mkdir -p "$OBJCACHE"
    INCHASH=$( { find "$TREE/include" "$O/gen" -type f; find "$PPC" "$here" ${SIM_TREE_INCDIR:-} -maxdepth 1 -name '*.h'; } | sort \
      | xargs sha256sum | sed "s|  $TREE/|  TREE/|; s|  $O/|  OUT/|" | sha256sum | cut -c1-64)
  fi
  export L T COMMON TREE_FLAGS TREE PPC B here O OBJCACHE INCHASH COV
  if [ "$target" = x86-64-v3-win ]; then
    # the Windows target: the same units in two steps, the calls given SysV's integer widths (tools/winabi.py)
    export J HOSTINC WIN_T PPC_SRC SIM_SRC OSFILE SIM_CFLAGS=${SIM_CFLAGS:-}
    bash "$here/../tools/wincc-lib.sh"
  else
  xargs -P "$J" -I{} bash -c 'u={}; o="$B/tree/${u#./}"; o="${o%.c}.o"; mkdir -p "$(dirname "$o")"; k=;
    if [ -n "$OBJCACHE" ]; then
      k=$( { printf "%s\n" "$L $T $COMMON $COV $TREE_FLAGS -I. $INCHASH"; cat "$TREE/src/${u#./}"; } | sha256sum | cut -c1-64)
      if cp "$OBJCACHE/$k.o" "$o" 2> /dev/null; then echo hit >> "$B/cache.txt"; exit 0; fi
      echo miss >> "$B/cache.txt"
    fi
    if ! "$L/clang" $T $COMMON $COV $TREE_FLAGS -I "$TREE/include" -I "$PPC/.." -I "$PPC" -I "$here" -I "$O/gen" -c "$TREE/src/${u#./}" -o "$o" 2> "$o.err"; then
      printf "%s\t%s\n" "${u#./}" "$(grep -m1 -E "error:" "$o.err" | cut -c1-300)" >> "$B/tree-failed.tsv"; rm -f "$o";
    elif [ -n "$k" ]; then cp "$o" "$OBJCACHE/$k.o.$$" && mv "$OBJCACHE/$k.o.$$" "$OBJCACHE/$k.o"; fi' < "$B/units.txt"
  touch "$B/tree-failed.tsv"
  [ -z "$OBJCACHE" ] || echo "$target: object cache: $(grep -c hit "$B/cache.txt" || true) hits, $(grep -c miss "$B/cache.txt" || true) misses ($OBJCACHE)"
  # stage 1
  for f in $PPC_SRC; do
    "$L/clang" $T $COMMON $COV -ffreestanding -nostdlibinc -Wall -Wextra -Wno-unused-function -I "$PPC" -I "$here" -c "$PPC/$f" -o "$B/ppc/${f%.c}.o"
  done
  # ours
  for f in $SIM_SRC $OSFILE; do
    "$L/clang" $OWNT $COMMON $COV ${SIM_CFLAGS:-} $HOSTINC -Wall -Wextra -I "$here" -I "$O/gen" -I "$PPC" -c "$here/$f" -o "$B/sim/${f%.c}.o"
  done
  fi
  find "$B/tree" "$B/ppc" "$B/sim" -name '*.o' | sort > "$B/objs.txt"
  find "$B/sim" -name '*.o' | sort > "$B/own.txt"
  python3 -I "$here/mklink.py" --objs "$B/objs.txt" --own "$B/own.txt" --tree "$TREE" --nm "$L/llvm-nm" --objdump "$L/llvm-objdump" --out "$B"
  "$L/clang" $T $COMMON -ffreestanding -nostdlibinc -w -I "$here" -I "$O/gen" -c "$B/sim_stubs.c" -o "$B/sim/sim_stubs.o"
  if [ "$target" = x86-64-v3-win ]; then
    echo "$target: $(wc -l < "$B/units.txt") units, $(wc -l < "$B/tree-failed.tsv") did not compile; objects in $B/objs.txt"
    continue
  fi
  rm -f "$B/libpiconet_sim.a"
  "$L/llvm-ar" rcs "$B/libpiconet_sim.a" $(cat "$B/objs.txt") "$B/sim/sim_stubs.o"
  echo "$target: $(wc -l < "$B/units.txt") units, $(wc -l < "$B/tree-failed.tsv") did not compile; $(tail -n +2 "$B/dupes.tsv" | wc -l) symbols defined twice; $B/libpiconet_sim.a"
done

case " $TARGETS " in *" x86-64-v3 "*) ;; *) exit 0;; esac
# the comparison tool's native side, x86-64 (Linux, with the C library), linked with every object of the library.
# A function defined twice stops the build. Data defined twice is the generated tree's globals, which each unit of
# a TU defines again: the memory rule removes every one of them (README, item 6), and until the tree follows it
# no tree code runs (sim_race_step refuses), so the link lets the first definition stand and says how many.
B=$O/x86-64-v3
# a stub must never stand in for a C library function the OS layer or the tool calls
clash=$(tail -n +2 "$B/link.tsv" | cut -f1 | sort | comm -12 - <(nm -D --defined-only /lib/x86_64-linux-gnu/libc.so.6 \
  /lib/x86_64-linux-gnu/libm.so.6 | awk '{print $3}' | sed 's/@.*//' | sort -u))
[ -z "$clash" ] || { echo "build: stubs named as C library functions: $clash"; exit 1; }
if awk -F'\t' 'NR > 1 && $2 == "function"' "$B/dupes.tsv" | grep -q .; then
  echo "build: functions defined twice (dupes.tsv): stage 0 or 1 must settle each"; exit 1; fi
echo "x86-64-v3: $(tail -n +2 "$B/dupes.tsv" | wc -l) data symbols defined by more than one unit (dupes.tsv; the memory rule removes them)"
"$L/clang" --target=x86_64-unknown-linux-gnu -march=x86-64-v3 $COMMON -Wall -Wextra -I "$here" -I "$O/gen" \
  -c "$TOOLS/simrun.c" -o "$B/simrun.o"
# the host's mode engine (simrun --mode): port/core's sources and simmode.cpp, C++20 with the same float rules (no
# contraction, no fast maths: the runner's MSVC build of these files is /fp:precise); the protocol's generated headers
# (port/setup/pins.tsv REPO_PROTOCOL: external/protocol, a submodule) as port/core/tests/run.sh takes them
CORE=$here/../../core; PROTO=${PROTOCOL_GENERATED:-$here/../../../external/protocol/protocol/generated}
[ -f "$PROTO/mode_words.g.h" ] || { echo "build: the protocol's generated headers are not at $PROTO (PROTOCOL_GENERATED=...)"; exit 1; }
mkdir -p "$B/core"
CXXF="-std=c++20 -O2 -ffp-contract=off -fno-fast-math -fwrapv -fno-strict-aliasing -fno-pic -w -I $CORE/include -I $CORE/src -I $CORE/third_party/picojson -I $PROTO"
export CXXF
( ls "$CORE"/src/*.cpp; echo "$TOOLS/simmode.cpp" ) | xargs -P "$J" -I{} bash -c 'f={}; "$L/clang++" --target=x86_64-unknown-linux-gnu -march=x86-64-v3 $CXXF -c "$f" -o "$B/core/$(basename "$f" .cpp).o"'
"$L/clang++" --target=x86_64-unknown-linux-gnu -fuse-ld=lld -no-pie ${COV:+-fprofile-instr-generate} -o "$B/simrun" "$B/simrun.o" "$B"/core/*.o \
  -Wl,--whole-archive "$B/libpiconet_sim.a" -Wl,--no-whole-archive -Wl,--allow-multiple-definition "$B/sim_stubs.ld" -lm -lpthread -llzma 2> "$B/simrun.link.txt" || { cat "$B/simrun.link.txt" | head -30; exit 1; }
echo "x86-64-v3: $B/simrun"
