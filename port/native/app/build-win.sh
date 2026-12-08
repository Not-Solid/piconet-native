#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build-win.sh TREE LIB OUT: the native program for Windows x86-64 (piconet-native.exe), built on this PC's Linux
# side with the LLVM on disk against the installed MSVC and Windows SDK (../tools/win-toolchain.sh). The same sources
# as build.sh; README-windows.md says what differs.
#   TREE  the generated tree (gen_tree.sh)
#   LIB   stage 2's library build of that tree for the Windows target, with the drawing's devices:
#         SIM_TREE_CFLAGS=-DPORTABLE_DEVICES SIM_TREE_INCDIR=port/native/gfx SIM_TARGETS=x86-64-v3-win \
#         port/native/sim/build.sh TREE port/native/ppc LIB
#   OUT   a new folder: OUT/piconet-native.exe (+ .pdb), OUT/link-app.tsv
#   (the renderer's ABI header aurora_present.h: port/native/render/include, this repo's own)
# The link differs from Linux's in form only: lld-link has no --weaken (gfx_sdk.o and sim_sdk_app.o, the stand-ins
# any other definition replaces, are linked last under /force:multiple, where the first definition stands), no
# linker script (the unmapped data's absolute symbols come from app_data.s) and nothing to hide (a Windows program
# exports only what it marks). Linked at a fixed low base (0x400000) as the Linux program is non-PIE: the fault
# reports' return-address words and the data stubs' low addresses keep their meaning.
# Run under the house locks: flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); N=$(cd "$here/.." && pwd)
TREE=$(cd "${1:?TREE}" && pwd); LIB=$(cd "${2:?LIB}" && pwd); O=${3:?OUT}
[ ! -e "$O" ] || { echo "build: $O exists (never reuse a build name)"; exit 1; }
mkdir -p "$O"; O=$(cd "$O" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
DECOMP=${DECOMP:-$HOME/build/fzgx-native-src-d81aab3f0}
. "$N/tools/win-toolchain.sh"
B=$LIB/x86-64-v3-win
COMMON="-std=gnu17 -O2 -g -gcodeview -ffp-contract=off -fno-fast-math -frounding-math -fwrapv -fno-strict-aliasing"
RC=$N/render  # the renderer, in this repo (port/native/render: its include/gxruntime/aurora_present.h is the DLL's ABI)
INC="-I $here -I $N/sim -I $N/ppc -I $LIB/gen -I $N/audio/include -I $N/disc"
# the units and the link's wrapped names are build.sh's own (one list for both platforms)
APP_SRC=$(sed -n '/^APP_SRC="/,/"$/p' "$here/build.sh" | tr -d '"' | sed 's/^APP_SRC=//' | tr '\n' ' ')
GFX_SRC=$(sed -n 's/^GFX_SRC="\(.*\)"$/\1/p' "$here/build.sh")
WRAPS=$(grep -o -- '--wrap=[A-Za-z_0-9]*' "$here/build.sh" | sed 's/^--wrap=/-wrap:/' | sort -u | tr '\n' ' ')
NAX_SRC=$(grep -A1 'native AX mixer' "$here/build.sh" | sed -n 's/^for f in \(.*\); do$/\1/p')
# the start menu (port/native/menu), when build.sh lists it; the input module (app_input*.c) reads the SDL3.dll
# aurora-present loads as on Linux (SDL3's headers from SDL3_DIR; no import library)
MENU_SRC=$(sed -n 's/^MENU_SRC="\(.*\)"$/\1/p' "$here/build.sh")
SDL3_DIR=${SDL3_DIR:-/mnt/d/FZero/aurora-r3/aurora/deps/sdl3_prebuilt-src}
INC="$INC -I $N/menu -I $SDL3_DIR/include"
[ -n "$APP_SRC" ] && [ -n "$GFX_SRC" ] && [ -n "$NAX_SRC" ] || { echo "build: cannot read the units from build.sh"; exit 1; }
mkdir -p "$O/obj" "$O/last" "$O/core" "$O/lzma"
# the recomp's core (build.sh's CORE_CXX and sources; app_core.h) against the MSVC headers, as the runner's MSVC build
# of port/core (port/moderngekko/port.cmake: NOMINMAX, WIN32_LEAN_AND_MEAN, _CRT_SECURE_NO_WARNINGS, ws2_32), and
# liblzma (the compact replay file's xz parts) from Dolphin's Externals/liblzma, the copy the runner's Windows build
# links: its CMakeLists.txt's LZMA_SRCS with its include folders, LZMA_API_STATIC
CORE=$N/../core; PROTO=${PROTOCOL_GENERATED:-$N/../../external/protocol/protocol/generated}
CORE_CXX=$(sed -n 's/^CORE_CXX="\(.*\)"$/\1/p' "$here/build.sh" | sed 's/ -fno-pic//')
CORE_WIN_DEFS="-DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_CRT_SECURE_NO_WARNINGS -DLZMA_API_STATIC"
LZMA_DIR=${LZMA_DIR:-$HOME/linux-build/v061/work/ModernGekko/vendor/dolphin/Externals/liblzma}
[ -f "$LZMA_DIR/api/lzma.h" ] || { echo "build: no liblzma at $LZMA_DIR (LZMA_DIR=...)"; exit 1; }
CORE_INC="-I $CORE/include -I $CORE/src -I $CORE/third_party/picojson -I $PROTO -I $LZMA_DIR/api"
# clang's own intrinsics headers ahead of MSVC's: the MSVC STL's AVX2 paths (<filesystem>, -march=x86-64-v3) take
# _mm256_* as functions from MSVC's immintrin.h, which clang does not define
CORE_INC="-isystem $("$L/clang" -print-resource-dir)/include $CORE_INC"
export CORE_CXX CORE_WIN_DEFS CORE_INC LZMA_DIR
ls "$CORE"/src/*.cpp | xargs -P 16 -I{} bash -c 'f={}; "$L/clang++" $WIN_T $WIN_INC $CORE_CXX -gcodeview $CORE_WIN_DEFS -w $CORE_INC -c "$f" -o "$O/core/$(basename "$f" .cpp).o"' \
  || { echo "build: port/core did not compile"; exit 1; }
# the .fzmode compiler (build.sh's FZMODE_CXX), a plain Windows object as the core's
FZMODE=$N/fzmode
FZMODE_CXX=$(sed -n 's/^FZMODE_CXX="\(.*\)"$/\1/p' "$here/build.sh" | sed 's/ -fno-pic//')
for f in "$FZMODE"/src/*.cpp; do
  "$L/clang++" $WIN_T $WIN_INC $FZMODE_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra -isystem "$("$L/clang" -print-resource-dir)/include" \
    -I "$FZMODE/include" -I "$FZMODE/src" -c "$f" -o "$O/core/fzmode_$(basename "$f" .cpp).o" || { echo "build: fzmode did not compile"; exit 1; }
done
# the mod library (build.sh's MODS_CXX), plain Windows objects in a static library, as build.sh's
MODS=$N/mods
MODS_CXX=$(sed -n 's/^MODS_CXX="\(.*\)"$/\1/p' "$here/build.sh" | sed 's/ -fno-pic//')
mkdir -p "$O/mods"
for f in "$MODS"/src/*.cpp; do
  "$L/clang++" $WIN_T $WIN_INC $MODS_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra $CORE_INC -I "$MODS/include" -I "$MODS/src" \
    -I "$N/disc" -I "$N/menu/third_party" -c "$f" -o "$O/mods/$(basename "$f" .cpp).o" || { echo "build: the mod library did not compile"; exit 1; }
done
"$L/llvm-lib" /nologo /out:"$O/mods/mods.lib" "$O"/mods/*.o
"$L/clang++" $WIN_T $WIN_INC $CORE_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra $CORE_INC -I "$here" -I "$FZMODE/include" -c "$here/app_core.cpp" -o "$O/obj/app_core.o"
# the program's other C++ units over the core (fastbuild.py APP_CXX), linked with the core's objects
# (app_acou: the bake's tracer's header, Embree's, with its configured rtcore_config.h; no errno from the C library's
# math, whose sqrt the Linux tree defines as the game's)
EMBREE_INC="-I $N/audio/third_party/embree/include -I $N/audio/third_party/embree/include/embree4 -I ${EMBREE_SRC:-$HOME/projects/native-dev/third_party-src/embree-4.4.1/src/embree-4.4.1}/include"
for f in app_partial app_lanes app_worker app_dialog app_presets app_kdiag app_acou; do
  "$L/clang++" $WIN_T $WIN_INC $CORE_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra $CORE_INC -I "$here" -I "$N/sim" $([ $f = app_acou ] && echo "$EMBREE_INC -fno-math-errno") -c "$here/$f.cpp" -o "$O/core/$f.o"
done
"$L/clang++" $WIN_T $WIN_INC $CORE_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra $CORE_INC -I "$here" -I "$FZMODE/include" -I "$LIB/gen" -c "$here/app_modes.cpp" -o "$O/core/app_modes.o"
"$L/clang++" $WIN_T $WIN_INC $CORE_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra $CORE_INC -I "$here" -I "$LIB/gen" -c "$here/app_balance.cpp" -o "$O/core/app_balance.o"
"$L/clang++" $WIN_T $WIN_INC $CORE_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra $CORE_INC -I "$here" -I "$MODS/include" -I "$N/menu/third_party" -c "$here/app_mods.cpp" -o "$O/core/app_mods.o"
LZMA_INC="-I $LZMA_DIR -I $LZMA_DIR/api -I $LZMA_DIR/check -I $LZMA_DIR/common -I $LZMA_DIR/delta -I $LZMA_DIR/lz -I $LZMA_DIR/lzma -I $LZMA_DIR/rangecoder -I $LZMA_DIR/simple -I $LZMA_DIR/tuklib"
export LZMA_INC
sed -n '/^set(LZMA_SRCS/,/^)/p' "$LZMA_DIR/CMakeLists.txt" | grep -E '\.c$' | tr -d ' ' | xargs -P 16 -I{} bash -c 'f={}; "$L/clang" $WIN_T $WIN_INC -O2 -w -DHAVE_CONFIG_H -DLZMA_API_STATIC $LZMA_INC -c "$LZMA_DIR/$f" -o "$O/lzma/$(echo "$f" | tr / _ | sed "s/\.c$/.o/")"' \
  || { echo "build: liblzma did not compile"; exit 1; }
# each unit through wincc.sh: its calls given the SysV build's integer widths, by the library build's table and the
# unit's own SysV signatures (both made by sim/build.sh's Windows target: tools/wincc-lib.sh)
W=$N/tools/wincc.sh; TABLE=$B/winabi-table.tsv; SIG=$B/sig/app
export L WIN_T WIN_INC COMMON INC here N O RC W TABLE SIG
printf '%s\n' $APP_SRC | xargs -P 16 -I{} bash -c 'f={}; OBJCACHE= "$W" obj "$here/$f" "$SIG/${f%.c}.sig" "$TABLE" "$O/obj/${f%.c}.o" $WIN_T $WIN_INC $COMMON -Wall -Wextra -Wno-unused-parameter $INC -I "$N/gfx" > /dev/null || true'
printf '%s\n' $GFX_SRC | xargs -P 16 -I{} bash -c 'f={}; OBJCACHE= "$W" obj "$N/gfx/$f" "$SIG/gfx_${f%.c}.sig" "$TABLE" "$O/obj/gfx_${f%.c}.o" $WIN_T $WIN_INC $COMMON -Wall -Wextra $INC -I "$N/gfx" -I "$RC/include" > /dev/null || true'
printf '%s\n' $NAX_SRC | xargs -P 16 -I{} bash -c 'f={}; OBJCACHE= "$W" obj "$N/audio/src/$f" "$SIG/nax_${f%.c}.sig" "$TABLE" "$O/obj/nax_${f%.c}.o" $WIN_T $WIN_INC $COMMON -Wall -Wextra -I "$N/audio/include" > /dev/null || true'
if [ -n "$MENU_SRC" ]; then
  # the library's table names the menu's functions (wincc-lib.sh makes their signatures): gfx's hooks call menu_view
  # and menu_overlay through pointers, the program's own convention
  for f in $MENU_SRC; do [ -s "$SIG/menu_${f%.c}.sig" ] || { echo "build: $SIG/menu_${f%.c}.sig missing: rebuild the library"; exit 1; }; done
  export SDL3_DIR
  printf '%s\n' $MENU_SRC | xargs -P 16 -I{} bash -c 'f={}
    OBJCACHE= "$W" obj "$N/menu/$f" "$SIG/menu_${f%.c}.sig" "$TABLE" "$O/obj/menu_${f%.c}.o" $WIN_T $WIN_INC $COMMON -Wall -Wextra $INC -I "$N/gfx" -I "$RC/include" > /dev/null || true'
  for f in $MENU_SRC; do [ -s "$O/obj/menu_${f%.c}.o" ] || { echo "build: menu/$f did not compile"; cat "$O/obj/menu_${f%.c}.o.err"; exit 1; }; done
fi
# the tuning panel (C++, Dear ImGui): a plain Windows object, outside winabi's rewrite (it calls none of the program's
# functions; the program calls its two through SIM_HOSTCALL pointers)
MENU_CXX=$(sed -n 's/^MENU_CXX="\(.*\)"$/\1/p' "$here/build.sh")
IMGUI_DIR=${IMGUI_DIR:-/mnt/d/FZero/aurora-r3/aurora/deps/imgui-src}
for f in $MENU_CXX; do
  "$L/clang++" $WIN_T $WIN_INC -std=c++17 -O2 -g -gcodeview -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wall -Wextra \
    -I "$N/menu" -I "$N/sim" -I "$IMGUI_DIR" -c "$N/menu/$f" -o "$O/obj/menu_${f%.cpp}.o" || exit 1
done
# the lobby link (port/native/net: curl with Schannel, the lobby's C++): plain Windows objects in OUT/net, outside
# winabi's rewrite (they call none of the program's functions; app_main.c calls theirs as a host's)
export WIN_T WIN_INC
"$N/net/build-net.sh" win "$O" > "$O/net.txt" 2>&1 || { tail -30 "$O/net.txt"; exit 1; }
# the acoustics bake's ray tracer (Embree: audio/third_party/embree/README.md): plain objects in OUT/embree, outside winabi's rewrite
"$N/audio/third_party/embree/build-embree.sh" win "$O" > "$O/embree.txt" 2>&1 || { tail -30 "$O/embree.txt"; exit 1; }
# the disc checks (port/native/disc): plain Windows objects, outside winabi's rewrite (they call none of the program's
# functions); SHA-256 from BCrypt
DISC=$N/disc
DISC_SRC=$(sed -n 's/^DISC_SRC="\(.*\)"$/\1/p' "$DISC/build.sh"); DISC_CXX=$(sed -n 's/^DISC_CXX="\(.*\)"$/\1/p' "$DISC/build.sh")
mkdir -p "$O/disc"
python3 -I "$DISC/tools/mkpins.py" "$DISC/DiscPins.json" "$O/disc_pins_data.c"
for f in $DISC_SRC; do "$L/clang" $WIN_T $WIN_INC $COMMON -Wall -Wextra -I "$DISC" -c "$DISC/$f" -o "$O/disc/${f%.c}.o" || exit 1; done
for f in $DISC_CXX; do
  "$L/clang++" $WIN_T $WIN_INC $CORE_CXX -gcodeview $CORE_WIN_DEFS -Wall -Wextra $CORE_INC -I "$DISC" -c "$DISC/$f" -o "$O/disc/${f%.cpp}.o" || exit 1
done
"$L/clang" $WIN_T $WIN_INC $COMMON -w -I "$DISC" -c "$O/disc_pins_data.c" -o "$O/disc/disc_pins_data.o" || exit 1
# the cursor set (app/cursors) as data (build.sh's step): data only, outside winabi's rewrite (no functions)
python3 -I "$here/tools/mkcursors.py" "$here/cursors" "$O/app_cursor_data.c"
"$L/clang" $WIN_T $WIN_INC $COMMON -w -I "$here" -c "$O/app_cursor_data.c" -o "$O/obj/app_cursor_data.o" || exit 1
# the menu's pictures (menu/art) as data (build.sh's step): data only, outside winabi's rewrite
python3 -I "$here/tools/mkart.py" "$N/menu/art" "$O/menu_art_data.c"
"$L/clang" $WIN_T $WIN_INC $COMMON -w -I "$N/menu" -c "$O/menu_art_data.c" -o "$O/obj/menu_art_data.o" || exit 1
for f in $NAX_SRC; do [ -s "$O/obj/nax_${f%.c}.o" ] || { echo "build: audio/src/$f did not compile"; cat "$O/obj/nax_${f%.c}.o.err"; exit 1; }; done
for f in $APP_SRC; do [ -s "$O/obj/${f%.c}.o" ] || { echo "build: $f did not compile"; cat "$O/obj/${f%.c}.o.err"; exit 1; }; done
# the entry unit (build.sh ENTRY_SRC: the processor check before the C library starts): any x86-64, a host unit
ENTRY_SRC=$(sed -n 's/^ENTRY_SRC="\(.*\)"$/\1/p' "$here/build.sh"); ENTRY_FLAGS=$(sed -n 's/^ENTRY_FLAGS="\(.*\)"$/\1/p' "$here/build.sh")
for f in $ENTRY_SRC; do
  "$L/clang" ${WIN_T/-march=x86-64-v3/} $WIN_INC $COMMON $ENTRY_FLAGS -Wall -Wextra $INC -c "$here/$f" -o "$O/core/${f%.c}.o" || exit 1
done
for f in $GFX_SRC; do [ -s "$O/obj/gfx_${f%.c}.o" ] || { echo "build: gfx/$f did not compile"; cat "$O/obj/gfx_${f%.c}.o.err"; exit 1; }; done
# the stand-ins any other definition replaces (build.sh weakens them): linked last
mv "$O/obj/gfx_gfx_sdk.o" "$O/last/gfx_gfx_sdk.o"
OBJCACHE= "$W" obj "$N/sim/sim_sdk.c" "$B/sig/sim/sim_sdk.sig" "$TABLE" "$O/last/sim_sdk_app.o" $WIN_TREE_T $COMMON -ffreestanding -nostdlibinc -w $INC > /dev/null \
  || { cat "$O/last/sim_sdk_app.o.err"; exit 1; }
ls "$O"/obj/*.o "$O"/last/*.o > "$O/app-objs.txt"
python3 -I "$here/mkapp.py" --build "$B" --tree "$TREE" --decomp "$DECOMP" --portable "$N/portable" \
  --app-objs "$O/app-objs.txt" --nm "$L/llvm-nm" --split "${SPLIT:-$HOME/build/fzgx-native-split-d81aab3f0}" --out "$O"
# the loud stubs: the tree's names (a game unit: SysV's convention, winabi.py's apply_cc)
: > "$O/app_stubs.sig"
OBJCACHE= WINABI_GAME=1 "$W" obj "$O/app_stubs.c" "$O/app_stubs.sig" "$TABLE" "$O/obj/app_stubs.o" $WIN_TREE_T $COMMON -w $INC > /dev/null \
  || { cat "$O/obj/app_stubs.o.err"; exit 1; }
"$L/clang" $WIN_TREE_T $COMMON -w $INC -I "$TREE/include" -c "$O/app_fntab.c" -o "$O/obj/app_fntab.o"
"$L/clang" $WIN_TREE_T -c "$O/app_data.s" -o "$O/obj/app_data.o"
grep -v -e '/sim/sim_sdk.o$' "$O/objs.txt" > "$O/objs-link.txt"
# the program's icon (piconet-native.rc: piconet.ico as icon group 1), a .res lld-link takes as an input
"$L/llvm-rc" /no-preprocess /fo "$O/piconet-native.res" "$here/piconet-native.rc"
"$L/lld-link" /nologo /out:"$O/piconet-native.exe" /subsystem:windows /entry:app_cpu_entry /machine:x64 /base:0x400000 /dynamicbase:no \
  /debug /pdb:"$O/piconet-native.pdb" /force:multiple /opt:ref \
  "$O"/obj/*.o "$O"/core/*.o "$O"/lzma/*.o "$O"/net/*.o "$O"/embree/*.o "$O"/disc/*.o $(cat "$O/objs-link.txt") "$O"/last/*.o "$O/mods/mods.lib" \
  $WRAPS \
  $WIN_LIBPATH msvcrt.lib msvcprt.lib ucrt.lib vcruntime.lib oldnames.lib legacy_stdio_definitions.lib kernel32.lib user32.lib shell32.lib gdi32.lib ws2_32.lib dbghelp.lib advapi32.lib crypt32.lib secur32.lib bcrypt.lib iphlpapi.lib \
  "${VELOPACK_LIBC:-$HOME/projects/velopack-libc/1.2.161}/lib/velopack_libc_win_x64_msvc.dll.lib" delayimp.lib /delayload:velopack_libc.dll /nodefaultlib:libcmt.lib \
  /manifest:embed /manifestinput:"$here/piconet-native.manifest" "$O/piconet-native.res" \
  > "$O/link.txt" 2>&1 || { grep -v 'duplicate symbol\|>>> defined' "$O/link.txt" | head -40; exit 1; }
echo "build: $O/piconet-native.exe ($(grep -c 'duplicate symbol' "$O/link.txt" || true) names defined more than once, the first stands)"
