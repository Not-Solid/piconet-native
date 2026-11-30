#!/bin/bash
# fncheck.sh OUT ENTRY...: build fncheck (fncheck.c) into OUT/fncheck with the recompiled bodies of the functions at
# the guest addresses ENTRY (hex) and of every function they reach (port/native/ppc/test/chunks.py), from the kept
# Linux module build's chunk objects, as port/native/ppc/test/build.sh links its tests. Compile under the house locks:
#   flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock tools/fncheck.sh OUT 801E0150
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); native=$(dirname "$here"); T=$native/ppc/test
O=${1:?OUT folder}; shift; [ $# -gt 0 ] || { echo "fncheck.sh: no ENTRY" >&2; exit 2; }
mkdir -p "$O"; O=$(cd "$O" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
B=${MODULE_BUILD:-$HOME/linux-build/v061}
C=${CHUNKS:-$B/gen/cg-v061al/generated/chunks}
G=${GXRUNTIME_INCLUDE:-$B/work/ModernGekko/vendor/dolphin/GXRuntime/include}
R=${GXRUNTIME_OBJS:-$(find "$B/gen/mod-cg-v061al/CMakeFiles/gGFZE01_recomp.dir" -path '*GXRuntime/src/core/*.c.o' | sort | tr '\n' ' ')}
F="-std=c11 -O2 -ffp-contract=off -fno-fast-math -frounding-math -fwrapv -fno-strict-aliasing -Wall -Wextra -Wno-unused-function"
ch=$(python3 "$T/chunks.py" "$L/llvm-nm" "$C" "$O/chunk_index.txt" "$@" | tr '\n' ' ')
# closed_syms.h as build.sh's syms() writes it
for f in $ch; do "$L/llvm-nm" --defined-only "$f"; done | awk '
  $3 ~ /^func_[0-9A-F]+_closed$/ { a = substr($3, 6, 8); closed[a] = 1; print "PRESERVE_NONE ClosedResult " $3 "(CPUState *, uint64_t, uint64_t, uint64_t);" }
  $3 ~ /^func_[0-9A-F]+_budget$/ { a = substr($3, 6, 8); budget[a] = 1; print "void " $3 "(void);" }
  $3 ~ /^func_[0-9A-F]+$/ { a = substr($3, 6, 8); addr[m++] = a; print "void " $3 "(CPUState *);" }
  $3 ~ /^dolrecomp_(closed_ok|native_valid)_/ { print "extern unsigned char " $3 ";"; ok[n++] = $3 }
  END {
    print "static const GuestFn guest_fn_table[] = {"
    for (i = 0; i < m; i++) print "    {0x" addr[i] "u, " (closed[addr[i]] ? "func_" addr[i] "_closed" : "0") ", func_" addr[i] ", " (budget[addr[i]] ? "func_" addr[i] "_budget" : "0") "},"
    print "    {0, 0, 0, 0}};"
    print "static void closed_enable_all(void) {"; for (i = 0; i < n; i++) print "    " ok[i] " = 2;"
    print "    guest_fns = guest_fn_table; guest_fn_count = " m ";"; print "    native_table_fill();"; print "}" }' > "$O/closed_syms.h"
LIB="ppc_fp.c ppc_mem.c ppc_mtx.c ppc_rel.c ppc_stcoli.c ppc_rt.c"
objs=""
for f in $LIB; do "$L/clang" $F -march=x86-64-v3 -I"$native/sim" -c "$native/ppc/$f" -o "$O/${f%.c}.o"; objs="$objs $O/${f%.c}.o"; done
# an archive (llvm-ar replaces its members): the harness takes only the members it names
"$L/llvm-ar" rcs "$O/libppc.a" $objs; objs="$O/libppc.a"
"$L/clang" $F -march=x86-64-v3 -I"$G" -I"$O" -I"$T" -I"$native/sim" -c "$here/fncheck.c" -o "$O/fncheck.o"
"$L/clang" -fuse-ld=lld -o "$O/fncheck" "$O/fncheck.o" $objs $ch $R -lm
echo "fncheck.sh: $O/fncheck ($(echo $ch | wc -w) chunks)"
