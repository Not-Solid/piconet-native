#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# wincc-lib.sh: sim/build.sh's compile of the library for the Windows target (x86-64-v3-win), in wincc.sh's two
# steps: every unit's SysV signatures (the tree, stage 1, sim/, and the program's SDK layer in app/ and gfx/, whose
# definitions the tree calls), the table of definitions, then every unit's Windows object with its calls rewritten
# (winabi.py). Called by sim/build.sh with its variables in the environment: L J T COMMON TREE_FLAGS TREE PPC B
# here O OBJCACHE INCHASH HOSTINC WIN_T PPC_SRC SIM_SRC OSFILE SIM_CFLAGS.
set -euo pipefail
W=$here/../tools/wincc.sh
N=$(cd "$here/.." && pwd)
RC=$N/render  # the renderer, in this repo (port/native/render: its include/gxruntime/aurora_present.h is the DLL's ABI)
mkdir -p "$B/sig/tree" "$B/sig/ppc" "$B/sig/sim" "$B/sig/app"
export KEYX="$INCHASH" W N
# 1. signatures (Linux's flags: the same as sim/build.sh's and app/build.sh's own)
xargs -P "$J" -I{} bash -c 'u={}; s="$B/sig/tree/${u#./}"; s="${s%.c}.sig"; mkdir -p "$(dirname "$s")";
  "$W" sig "$TREE/src/${u#./}" "$s" $COMMON $TREE_FLAGS -I "$TREE/include" -I "$PPC/.." -I "$PPC" -I "$here" -I "$O/gen" || true' < "$B/units.txt"
for f in $PPC_SRC; do
  "$W" sig "$PPC/$f" "$B/sig/ppc/${f%.c}.sig" $COMMON -ffreestanding -nostdlibinc -I "$PPC" -I "$here"
done
for f in $SIM_SRC sim_os_posix.c; do
  "$W" sig "$here/$f" "$B/sig/sim/${f%.c}.sig" $COMMON ${SIM_CFLAGS:-} -I "$here" -I "$O/gen" -I "$PPC"
done
SDL3_DIR=${SDL3_DIR:-/mnt/d/FZero/aurora-r3/aurora/deps/sdl3_prebuilt-src}
APPINC="-I $N/app -I $N/sim -I $N/ppc -I $O/gen -I $N/gfx -I $RC/include -I $N/audio/include -I $N/menu -I $SDL3_DIR/include -I $N/disc"
for f in $(cd "$N/app" && ls app_*.c); do
  OBJCACHE= "$W" sig "$N/app/$f" "$B/sig/app/${f%.c}.sig" $COMMON $APPINC || true
done
for f in $(cd "$N/gfx" && ls gfx*.c); do
  OBJCACHE= "$W" sig "$N/gfx/$f" "$B/sig/app/gfx_${f%.c}.sig" $COMMON $APPINC || true
done
# the start menu's units (menu/): their functions are called through gfx's hooks (menu_view, menu_overlay), so the
# table must name them as the program's own (SysV)
for f in $(cd "$N/menu" && ls menu*.c); do
  OBJCACHE= "$W" sig "$N/menu/$f" "$B/sig/app/menu_${f%.c}.sig" $COMMON $APPINC -I "$RC/include" || true
done
for f in $(cd "$N/audio/src" && ls *.c); do
  OBJCACHE= "$W" sig "$N/audio/src/$f" "$B/sig/app/nax_${f%.c}.sig" $COMMON -I "$N/audio/include" || true
done
# 2. the table: the strong definitions first (the program's SDK layer, the tree, stage 1, sim/), the stand-ins last
python3 -I "$N/tools/winabi.py" table "$B/winabi-table.tsv" \
  $(ls "$B"/sig/app/*.sig | grep -v '/gfx_gfx_sdk.sig$') $(find "$B/sig/tree" -name '*.sig' | sort) "$B"/sig/ppc/*.sig \
  $(ls "$B"/sig/sim/*.sig | grep -v '/sim_sdk.sig$') "$B/sig/app/gfx_gfx_sdk.sig" "$B/sig/sim/sim_sdk.sig"
echo "x86-64-v3-win: $(wc -l < "$B/winabi-table.tsv") definitions' SysV signatures ($B/winabi-table.tsv)"
# 3. objects
export TABLE=$B/winabi-table.tsv
xargs -P "$J" -I{} bash -c 'u={}; o="$B/tree/${u#./}"; o="${o%.c}.o"; s="$B/sig/tree/${u#./}"; s="${s%.c}.sig"; mkdir -p "$(dirname "$o")";
  if ! WINABI_GAME=1 "$W" obj "$TREE/src/${u#./}" "$s" "$TABLE" "$o" $T $COMMON $TREE_FLAGS -I "$TREE/include" -I "$PPC/.." -I "$PPC" -I "$here" -I "$O/gen" >> "$B/cache.txt"; then
    printf "%s\t%s\n" "${u#./}" "$(grep -m1 -E "error" "$o.err" | cut -c1-300)" >> "$B/tree-failed.tsv"; rm -f "$o"; fi' < "$B/units.txt"
touch "$B/tree-failed.tsv"
[ -z "$OBJCACHE" ] || echo "x86-64-v3-win: object cache: $(grep -c hit "$B/cache.txt" || true) hits, $(grep -c miss "$B/cache.txt" || true) misses ($OBJCACHE)"
for f in $PPC_SRC; do
  OBJCACHE= WINABI_GAME=1 "$W" obj "$PPC/$f" "$B/sig/ppc/${f%.c}.sig" "$TABLE" "$B/ppc/${f%.c}.o" $T $COMMON -ffreestanding -nostdlibinc \
    -Wall -Wextra -Wno-unused-function -I "$PPC" -I "$here" > /dev/null || { cat "$B/ppc/${f%.c}.o.err"; exit 1; }
done
for f in $SIM_SRC $OSFILE; do
  OBJCACHE= "$W" obj "$here/$f" "$B/sig/sim/${f%.c}.sig" "$TABLE" "$B/sim/${f%.c}.o" $COMMON ${SIM_CFLAGS:-} $HOSTINC \
    -Wall -Wextra -I "$here" -I "$O/gen" -I "$PPC" > /dev/null || { cat "$B/sim/${f%.c}.o.err"; exit 1; }
done
