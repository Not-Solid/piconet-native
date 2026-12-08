#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build.sh TREE PPC OUT: the native renderer with the sim, x86-64-v3 (Linux), and its test tool gfxrun.
#   TREE  a tree with the presentation closure (gen_tree.sh)
#   PPC   stage 1's folder (port/native/ppc)
#   OUT   the build folder: OUT/gfxrun, OUT/{link.tsv,dupes.tsv,tree-failed.tsv} (stage 2's mklink.py), OUT/objs.txt
#   (the renderer's ABI header aurora_present.h: port/native/render/include, this repo's own)
#   GFX_TREE_CFLAGS  (environment) more flags for the tree's units: -fstack-protector-all finds a unit that writes
#               past a local (gfx_sdk.c's __stack_chk_fail names the function)
# One tree, one program: every unit of the tree (the sim's and the drawing's) is compiled with PORTABLE_DEVICES
# (portable.h: the write-gather pipe is a device, every other volatile access the arena's memory), with the sim's
# rules and flags (port/native/sim/build.sh, unchanged and not run here). Stage 2's own sources are compiled as there;
# sim_sdk.c's symbols are made weak, so where the tree now defines one of its no-op stand-ins (effect_car.c's spark
# requests) the game's function stands. A unit that does not compile is listed in tree-failed.tsv and its functions
# become stage 2's loud stubs (mklink.py). Run under the house locks:
#   flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/gfx/build.sh ...
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
SIM=$here/../sim
TREE=$(cd "${1:?TREE}" && pwd); PPC=$(cd "${2:?PPC}" && pwd); O=${3:?OUT}
[ ! -e "$O" ] || { echo "build: $O exists; give a new folder (build names are never reused)"; exit 1; }
mkdir -p "$O"; O=$(cd "$O" && pwd)
RC=$here/../render  # the renderer, in this repo (port/native/render/include: the DLL's ABI header)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
J=${JOBS:-16}
COMMON="-std=gnu17 -O2 -ffp-contract=off -fno-fast-math -frounding-math -fwrapv -fno-strict-aliasing -fno-pic"
TREE_FLAGS="-fno-builtin -ffreestanding -nostdlibinc -w -Wno-error=implicit-function-declaration -Wno-error=int-conversion
 -Wno-error=incompatible-pointer-types -Wno-error=implicit-int -Wno-error=incompatible-function-pointer-types
 -Wno-error=return-type -DPORTABLE_DEVICES ${GFX_TREE_CFLAGS:-}"
T="--target=x86_64-unknown-linux-gnu -march=x86-64-v3"
PPC_SRC="ppc_fp.c ppc_mem.c ppc_mtx.c ppc_rel.c ppc_stcoli.c ppc_rt.c"
SIM_SRC="sim_arena.c sim_state.c sim_step.c sim_image.c sim_seat.c sim_frame.c sim_sdk.c $(cd "$SIM" && ls sim_rules*.c | tr '\n' ' ') sim_os_posix.c"
GFX_SRC="gfx.c gfx_dev.c gfx_frame.c gfx_stream.c gfx_aurora.c gfx_sdk.c gfx_asm.c gfx_fzr.c gfx_fzr_copies.c gfx_fzr_hud.c gfx_fzr_geom.c gfx_fzr_imm.c gfx_fzr_lists.c gfx_fzr_given.c gfx_fzr_world.c"
# the start menu (../menu, README.md there): drawn through the gfx hooks; its input is the program's (app_input.c)
MENU_SRC="menu.c menu_font.c menu_gx.c menu_gx_test.c menu_tune.c menu_follow.c menu_pres.c menu_inst.c menu_garage.c menu_garage_rows.c menu_garage_ui.c menu_options.c menu_progress.c menu_titleart.c menu_ui.c menu_ui_list.c menu_ui_test.c menu_online.c"

mkdir -p "$O/gen" "$O/tree" "$O/ppc" "$O/sim" "$O/gfx" "$O/menu"
python3 -I "$SIM/gen_facts.py" "$O/gen/sim_facts.h"
( cd "$TREE/src" && find . -name '*.c' | sort ) > "$O/units.txt"
: > "$O/tree-failed.tsv"
export L T COMMON TREE_FLAGS TREE PPC O SIM here
xargs -P "$J" -I{} bash -c 'u={}; o="$O/tree/${u#./}"; o="${o%.c}.o"; mkdir -p "$(dirname "$o")";
  if ! "$L/clang" $T $COMMON $TREE_FLAGS -I "$TREE/include" -I "$PPC/.." -I "$PPC" -I "$SIM" -I "$here" -I "$O/gen" -c "$TREE/src/${u#./}" -o "$o" 2> "$o.err"; then
    printf "%s\t%s\n" "${u#./}" "$(grep -m1 -E "error:" "$o.err" | cut -c1-300)" >> "$O/tree-failed.tsv"; rm -f "$o"; fi' < "$O/units.txt"
for f in $PPC_SRC; do
  "$L/clang" $T $COMMON -ffreestanding -nostdlibinc -Wall -Wextra -Wno-unused-function -I "$PPC" -I "$SIM" -c "$PPC/$f" -o "$O/ppc/${f%.c}.o"
done
for f in $SIM_SRC; do
  "$L/clang" $T $COMMON -Wall -Wextra -I "$SIM" -I "$O/gen" -I "$PPC" -c "$SIM/$f" -o "$O/sim/${f%.c}.o"
done
"$L/llvm-objcopy" --weaken "$O/sim/sim_sdk.o"
for f in $GFX_SRC; do
  "$L/clang" $T $COMMON -Wall -Wextra -I "$here" -I "$SIM" -I "$O/gen" -I "$PPC" -I "$RC/include" \
    -c "$here/$f" -o "$O/gfx/${f%.c}.o"
done
for f in $MENU_SRC; do
  "$L/clang" $T $COMMON -Wall -Wextra -I "$here/../menu" -I "$here" -I "$SIM" -I "$O/gen" -I "$PPC" -I "$RC/include" \
    -c "$here/../menu/$f" -o "$O/menu/${f%.c}.o"
done
find "$O/tree" "$O/ppc" "$O/sim" "$O/gfx" "$O/menu" -name '*.o' | sort > "$O/objs.txt"
find "$O/sim" "$O/gfx" "$O/menu" -name '*.o' | sort > "$O/own.txt"
python3 -I "$SIM/mklink.py" --objs "$O/objs.txt" --own "$O/own.txt" --tree "$TREE" --nm "$L/llvm-nm" --objdump "$L/llvm-objdump" --out "$O"
# GFX_SURVEY=1 (a survey build, never a check): each function stub says its name once and returns 0, so one run
# lists every stub a frame reaches; the pictures and the stream of such a run mean nothing
if [ "${GFX_SURVEY:-0}" = 1 ]; then
  sed -i -E 's/^void ([A-Za-z_0-9]+)\(void\) \{ sim_missing\("([^"]*)"\); \}$/long \1(void) { extern void gfx_survey_hit(const char *); gfx_survey_hit("\2"); return 0; }/' "$O/sim_stubs.c"
  printf '#include <stdio.h>\n#include <string.h>\nvoid gfx_survey_hit(const char *w) { static const char *seen[4096]; static int n; for (int i = 0; i < n; i++) if (seen[i] == w) return; if (n < 4096) seen[n++] = w; fprintf(stderr, "SURVEY %%s\\n", w); }\n' > "$O/survey.c"
  "$L/clang" $T -O1 -c "$O/survey.c" -o "$O/survey.o"; echo "$O/survey.o" >> "$O/objs.txt"
fi
"$L/clang" $T $COMMON -ffreestanding -nostdlibinc -w -I "$SIM" -I "$O/gen" -c "$O/sim_stubs.c" -o "$O/sim_stubs.o"
"$L/clang" $T $COMMON -Wall -Wextra -DGFX_MENU -I "$here/../menu" -I "$here" -I "$SIM" -I "$O/gen" -I "$PPC" -c "$here/tools/gfxrun.c" -o "$O/gfxrun.o"
# The program exports none of its own symbols: the tree defines C library names (floor, ldexp, qsort, fwide), and an
# exported one is what every shared library then calls (Aurora, Dawn, the Vulkan driver: lavapipe's pictures came out
# black). Only the C library's own data the program copies (stderr) stays global.
printf '{ local: *; };\n' > "$O/exports.map"
"$L/clang" $T -fuse-ld=lld -no-pie -o "$O/gfxrun" "$O/gfxrun.o" $(cat "$O/objs.txt") "$O/sim_stubs.o" \
  -Wl,--allow-multiple-definition -Wl,--version-script="$O/exports.map" "$O/sim_stubs.ld" -ldl -lm -lpthread 2> "$O/gfxrun.link.txt" || { head -30 "$O/gfxrun.link.txt"; exit 1; }
echo "gfx: $(wc -l < "$O/units.txt") units, $(wc -l < "$O/tree-failed.tsv") did not compile; $(tail -n +2 "$O/link.tsv" | wc -l) stubs; $O/gfxrun"
