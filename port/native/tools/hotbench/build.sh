#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build.sh TREE OUT [a|b|b2|cov ...]: the hot-function bench (README.md here), Linux x86-64-v3 only. Never part of the
# game's build: nothing here is compiled unless this is run (or CMake's PICONET_HOTBENCH, OFF by default).
#   TREE  the generated tree the game was built from (build-fast.sh's FASTBUILD_OUT/gen/tree, or portable.py generate)
#   OUT   the bench's build folder: OUT/<form>/ holds sim/build.sh's library and OUT/hotbench-<form>
# Forms (README.md "The forms"):
#   a    the game's own: the tree with the game's flags (-DPORTABLE_DEVICES, port/native/gfx's portable_devices.h)
#   b    the same source, the arena's base a constant (fixed_bias.h), no write-gather page test on stores
#   b2   b without the low-page tests (exact only on an input where form a took none: main.c counts them)
#   cov  form a with clang's source-based coverage (the counts per line: hotppc.py maps them onto retail's code)
# The library is port/native/sim/build.sh's (its flags, its loud stubs for what does not compile); JOBS (default 4)
# compile jobs. Run it under the house build lock, e.g. flock -w 1800 ~/projects/render1-out/build-one.lock.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); native=$(cd "$here/../.." && pwd)
TREE=$(cd "${1:?TREE}" && pwd); O=${2:?OUT}; shift 2; mkdir -p "$O"; O=$(cd "$O" && pwd)
FORMS=${*:-a b}
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
export JOBS=${JOBS:-4} SIM_TARGETS=x86-64-v3
export PROTOCOL_GENERATED=${PROTOCOL_GENERATED:-$native/../../external/protocol/protocol/generated}
COMMON="--target=x86_64-unknown-linux-gnu -march=x86-64-v3 -std=gnu17 -O2 -ffp-contract=off -fno-fast-math -frounding-math -fwrapv -fno-strict-aliasing -fno-pic"
# form b's header: sim_mem.h with its one `__thread ppc_mem_bias` declaration replaced (the rest, the same file)
INC=$O/inc; mkdir -p "$INC"
sed 's|^extern __thread uint8_t \*ppc_mem_bias;|/* hotbench: ppc_mem_bias is a constant here (fixed_bias.h) */|' \
  "$native/sim/sim_mem.h" > "$INC/hotbench_sim_mem.h"
grep -q 'hotbench: ppc_mem_bias' "$INC/hotbench_sim_mem.h" || { echo "build.sh: sim_mem.h's bias declaration moved"; exit 1; }
cp "$here/fixed_bias.h" "$INC/"
for form in $FORMS; do
  F=$O/$form; extra=""; cov=0
  case $form in
    a)   tf="-DPORTABLE_DEVICES"; td=$native/gfx ;;
    # a-NAME: form a with HB_FLAGS more (one form a run; stage 1 built with them too): render1-vk66's measuring
    # switches, each mechanism alone (SIM_BIAS_PLAIN, PORTABLE_PIPE_ALL_STORES, PPC_MTX_V0; port/native/sim/sim_mem.h,
    # gfx/portable_devices.h, ppc/ppc_mtx.c), or PORTABLE_PIPE_AUDIT
    a-*) tf="-DPORTABLE_DEVICES ${HB_FLAGS:-}"; td=$native/gfx; extra="${HB_FLAGS:- }" ;;
    b)   tf="-I $INC -include fixed_bias.h"; td= ; extra="-I $INC -include fixed_bias.h" ;;
    b2)  tf="-I $INC -DHOTBENCH_NO_LOW_TESTS -include fixed_bias.h"; td= ; extra="-I $INC -DHOTBENCH_NO_LOW_TESTS -include fixed_bias.h" ;;
    cov) tf="-DPORTABLE_DEVICES"; td=$native/gfx; cov=1 ;;
    *) echo "build.sh: unknown form $form"; exit 2 ;;
  esac
  echo "== form $form: $(date '+%T')"
  B=$F/x86-64-v3
  # (sim/build.sh ends with simrun's link, which needs drawing words simrun does not define today: the library and
  # its stubs are what the bench takes, so only their absence fails here)
  # (HB_OBJCACHE=DIR: sim/build.sh's object cache, by each unit's text, flags and headers, instead of --no-cache)
  nc=--no-cache; [ -z "${HB_OBJCACHE:-}" ] || { nc=; export OBJCACHE=$HB_OBJCACHE; }
  SIM_TREE_CFLAGS="$tf" SIM_TREE_INCDIR="$td" SIM_COVERAGE=$cov "$native/sim/build.sh" $nc "$TREE" "$native/ppc" "$F" > "$F.log" 2>&1 \
    || [ -f "$B/libpiconet_sim.a" -a -f "$B/sim_stubs.ld" ] \
    || { echo "build.sh: sim/build.sh failed for form $form (tail of $F.log):"; tail -20 "$F.log"; exit 1; }
  echo "   library: $(wc -l < "$B/units.txt") units, $(wc -l < "$B/tree-failed.tsv") did not compile"
  # stage 1's matrix and float units in form b too (ppc_mem.c defines the bias: it stays as it is)
  pre=""
  if [ -n "$extra" ]; then
    mkdir -p "$F/ppcb"
    for f in ppc_fp.c ppc_mtx.c ppc_rel.c ppc_stcoli.c ppc_rt.c; do
      "$L/clang" $COMMON -ffreestanding -nostdlibinc -w $extra -I "$native/ppc" -I "$native/sim" -I "$native/gfx" -c "$native/ppc/$f" -o "$F/ppcb/${f%.c}.o"
      pre="$pre $F/ppcb/${f%.c}.o"
    done
  fi
  covf=""; [ $cov = 1 ] && covf="-fprofile-instr-generate"
  "$L/clang" $COMMON -g -Wall -Wextra -I "$native/sim" -I "$F/gen" -c "$here/main.c" -o "$F/main.o"
  "$L/clang" $COMMON -g -w -I "$native/sim" -I "$F/gen" -c "$here/host.c" -o "$F/host.o"
  # the first definition wins (--allow-multiple-definition): main.o and host.o, then form b's stage-1 objects, then the library
  "$L/clang" --target=x86_64-unknown-linux-gnu -fuse-ld=lld -no-pie $covf -o "$O/hotbench-$form" "$F/main.o" "$F/host.o" $pre \
    -Wl,--wrap=sim_os_reserve_shared -Wl,--wrap=fn_1_15578 -Wl,--wrap=sim_low_page -Wl,--wrap=sim_low_sink \
    -Wl,--whole-archive "$B/libpiconet_sim.a" -Wl,--no-whole-archive -Wl,--allow-multiple-definition "$B/sim_stubs.ld" \
    -lm -lpthread 2> "$F/link.txt" || { head -30 "$F/link.txt"; exit 1; }
  echo "   $O/hotbench-$form"
done
