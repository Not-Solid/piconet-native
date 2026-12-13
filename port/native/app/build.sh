#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build.sh TREE LIB OUT: the native program (piconet-native) for x86-64-v3 Linux: the game's boot and loop, stage 2's
# step and stage 3b's drawing (port/native/gfx) in one program.
#   TREE  the generated tree with the app and presentation closures (gen_tree.sh)
#   LIB   stage 2's library build of that tree with the drawing's devices: SIM_TREE_CFLAGS=-DPORTABLE_DEVICES
#         SIM_TREE_INCDIR=port/native/gfx SIM_TARGETS=x86-64-v3 port/native/sim/build.sh TREE port/native/ppc LIB
#   OUT   a new folder: OUT/piconet-native, OUT/link-app.tsv (how each name the tree needs is settled: mkapp.py)
#   (the renderer's ABI header aurora_present.h: port/native/render/include, this repo's own)
# Stage 2's and stage 3b's SDK stand-ins (sim_sdk.c, gfx_sdk.c) are made weak: where the tree (sound.c's requests)
# or this program's SDK layer (the OS, the clock, VI, DVD, SI) defines a name, that stands.
# The program exports none of its symbols (exports.map): the tree defines C library names (floor, ldexp, qsort,
# fwide), and an exported one is what Aurora, Dawn and the Vulkan driver would then call.
# Run under the house locks: flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); N=$(cd "$here/.." && pwd)
TREE=$(cd "${1:?TREE}" && pwd); LIB=$(cd "${2:?LIB}" && pwd); O=${3:?OUT}
[ ! -e "$O" ] || { echo "build: $O exists (never reuse a build name)"; exit 1; }
mkdir -p "$O"; O=$(cd "$O" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
DECOMP=${DECOMP:-$HOME/build/fzgx-native-src-d81aab3f0}
B=$LIB/x86-64-v3
T="--target=x86_64-unknown-linux-gnu -march=x86-64-v3"
COMMON="-std=gnu17 -O2 -g -ffp-contract=off -fno-fast-math -frounding-math -fwrapv -fno-strict-aliasing -fno-pic"
RC=$N/render  # the renderer, in this repo (port/native/render: its include/gxruntime/aurora_present.h is the DLL's ABI)
INC="-I $here -I $N/sim -I $N/ppc -I $LIB/gen -I $N/audio/include -I $N/disc"
APP_SRC="app_main.c app_driver.c app_driver_proto.c app_report.c app_setup.c app_import.c app_boot.c app_disc.c app_sha1.c app_os.c app_dvd.c app_hw.c app_pad.c app_pad_words.c app_sound.c app_sound_records.c app_sound_render.c app_sound_dir.c app_sound_acou.c app_music.c app_direct.c app_fresh.c app_seam.c app_solo_machine.c app_original.c
 app_step.c app_libc.c app_menu.c app_window.c app_window_sdl.c app_launch.c app_input.c app_input_map.c app_input_names.c app_input_expr.c app_input_stick.c app_input_adapter.c app_input_helper.c app_input_touch.c app_input_touch_sdl.c
 app_cursor.c app_padowner.c app_flow.c app_module.c app_card.c app_gameopts.c app_solo.c app_timeattack.c app_grandprix.c app_watch.c app_races.c app_views.c app_inputs_window.c app_prepgfx.c app_pause.c app_replays.c app_open.c
 app_audit.c app_paths.c app_paths_move.c app_objects.c app_sceneload.c app_hud.c app_flat.c app_create.c app_alone.c app_start.c app_crash.c app_hang.c app_presence.c app_install.c app_update.c app_tv.c app_tags.c app_mirror.c"
# the unit that runs before any x86-64-v3 instruction (entry_cpu.c: the processor check, the build's name): compiled for
# any x86-64, without a stack protector, outside the Windows ABI rewrite (a host unit), linked beside the core
ENTRY_SRC="entry_cpu.c"
ENTRY_FLAGS="-march=x86-64 -fno-stack-protector"
GFX_SRC="gfx.c gfx_dev.c gfx_frame.c gfx_stream.c gfx_aurora.c gfx_sdk.c gfx_asm.c gfx_fzr.c gfx_fzr_copies.c gfx_fzr_hud.c gfx_fzr_geom.c gfx_fzr_imm.c gfx_fzr_lists.c gfx_fzr_given.c gfx_fzr_world.c"
# the start menu (port/native/menu/README.md); its buttons from the input module (app_input.c, on aurora-present's SDL)
MENU_SRC="menu.c menu_about.c menu_font.c menu_gx.c menu_gx_test.c menu_tune.c menu_follow.c menu_camplan.c menu_pres.c menu_inst.c menu_garage.c menu_garage_rows.c menu_garage_ui.c menu_options.c menu_progress.c menu_titleart.c menu_emblem.c menu_ui.c menu_ui_list.c menu_ui_test.c menu_online.c menu_art.c menu_inputs.c menu_glyph.c menu_confirm.c menu_social.c menu_social_test.c menu_picker.c menu_coursepick.c menu_trackmap.c menu_music.c menu_pause.c menu_replays.c menu_replaybar.c menu_practice.c menu_mpick.c menu_ppick.c menu_cpick.c menu_garage_emblem.c menu_emblem_store.c menu_emblem_shelf.c menu_emblem_canvas.c menu_emblem_import.c menu_garage_import.c menu_setrow.c menu_modepick.c menu_presets.c menu_storage.c menu_ctl.c menu_custom.c menu_quick.c menu_create.c menu_nowplaying.c menu_told.c menu_timeattack.c menu_grandprix.c menu_lobby.c menu_lobby_words.c menu_vote.c menu_tree.c menu_tags.c"
# the tuning panel (menu/menu_tune_panel.cpp): Dear ImGui as vendored with Aurora, one C++ unit, no runtime of its own
MENU_CXX="menu_tune_panel.cpp menu_gx_imgui.cpp"
IMGUI_DIR=${IMGUI_DIR:-/mnt/d/FZero/aurora-r3/aurora/deps/imgui-src}
CXXFLAGS="-std=c++17 -O2 -g -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wall -Wextra"
SDL_INC=${SDL_INC:-$HOME/linux-build/v061/work/ModernGekko/vendor/dolphin/Externals/SDL/SDL/include}
# the recomp's core (port/core, app_core.h): every source of it and app_core.cpp, C++20 with the sim's float rules (no
# contraction, no fast maths: the runner's MSVC build of these files is /fp:precise), as sim/build.sh builds them for
# simrun; the protocol's generated headers from port/setup/pins.tsv's REPO_PROTOCOL (external/protocol, a submodule)
CORE=$N/../core; PROTO=${PROTOCOL_GENERATED:-$N/../../external/protocol/protocol/generated}
CORE_CXX="-std=c++20 -O2 -g -ffp-contract=off -fno-fast-math -fwrapv -fno-strict-aliasing -fno-pic"
[ -f "$PROTO/launch_file.g.h" ] || { echo "build: the protocol's generated headers are not at $PROTO (PROTOCOL_GENERATED=...)"; exit 1; }
CORE_INC="-I $CORE/include -I $CORE/src -I $CORE/third_party/picojson -I $PROTO"
mkdir -p "$O/obj" "$O/core"
ls "$CORE"/src/*.cpp | xargs -P "${JOBS:-16}" -I{} bash -c '"$0" $1 -w $2 -c "$3" -o "$4/core/$(basename "$3" .cpp).o"' \
  "$L/clang++" "$T $CORE_CXX" "$CORE_INC" {} "$O"
# the .fzmode compiler (port/native/fzmode, app_core.cpp's --mode-file): C++17 with its own float rules (CMakeLists.txt:
# the reals as the C# works them), beside the core's objects
FZMODE=$N/fzmode
FZMODE_CXX="-std=c++17 -O2 -g -ffp-contract=off -fno-fast-math -fno-pic"
for f in "$FZMODE"/src/*.cpp; do
  "$L/clang++" $T $FZMODE_CXX -Wall -Wextra -I "$FZMODE/include" -I "$FZMODE/src" -c "$f" -o "$O/core/fzmode_$(basename "$f" .cpp).o"
done
# the mod library (port/native/mods, the Mods page's): C++20, a static library, so that only what the program calls is
# linked (its zip and 7z readers, src/archive_*.cpp, need liblzma and stb_image). (llvm-ar replaces members by name.)
MODS=$N/mods
MODS_CXX="-std=c++20 -O2 -g -fno-pic"
MODS_INC="-I $MODS/include -I $MODS/src $CORE_INC -I $N/disc -I $N/menu/third_party"
mkdir -p "$O/mods"
for f in "$MODS"/src/*.cpp; do
  "$L/clang++" $T $MODS_CXX -Wall -Wextra $MODS_INC -c "$f" -o "$O/mods/$(basename "$f" .cpp).o"
done
"$L/llvm-ar" rcs "$O/mods/libmods.a" "$O"/mods/*.o
"$L/clang++" $T $CORE_CXX -Wall -Wextra $CORE_INC -I "$here" -I "$FZMODE/include" -c "$here/app_core.cpp" -o "$O/obj/app_core.o"
# the program's other C++ units over the core (fastbuild.py APP_CXX), linked with the core's objects
# (app_acou: the bake's tracer's header, Embree's, with its configured rtcore_config.h; no errno from the C library's
# math, whose sqrt the Linux tree defines as the game's)
EMBREE_INC="-I $N/audio/third_party/embree/include -I $N/audio/third_party/embree/include/embree4 -I ${EMBREE_SRC:-$HOME/projects/native-dev/third_party-src/embree-4.4.1/src/embree-4.4.1}/include"
for f in app_partial app_lanes app_worker app_dialog app_presets app_kdiag app_acou; do
  "$L/clang++" $T $CORE_CXX -Wall -Wextra $CORE_INC -I "$here" -I "$N/sim" $([ $f = app_acou ] && echo "$EMBREE_INC -fno-math-errno") -c "$here/$f.cpp" -o "$O/core/$f.o"
done
"$L/clang++" $T $CORE_CXX -Wall -Wextra $CORE_INC -I "$here" -I "$FZMODE/include" -I "$LIB/gen" -c "$here/app_modes.cpp" -o "$O/core/app_modes.o"
# the stat packs' list (app_balance.cpp: Create's Balance), with the built-in packs' text
"$L/clang++" $T $CORE_CXX -Wall -Wextra $CORE_INC -I "$here" -I "$LIB/gen" -c "$here/app_balance.cpp" -o "$O/core/app_balance.o"
# the player's mods (app_mods.cpp over port/native/mods: Create's Mods)
"$L/clang++" $T $CORE_CXX -Wall -Wextra $CORE_INC -I "$here" -I "$MODS/include" -I "$N/menu/third_party" -c "$here/app_mods.cpp" -o "$O/core/app_mods.o"
for f in $APP_SRC; do
  "$L/clang" $T $COMMON -Wall -Wextra -Wno-unused-parameter $INC -I "$N/gfx" -I "$N/menu" -I "$SDL_INC" -c "$here/$f" -o "$O/obj/${f%.c}.o"
done
for f in $ENTRY_SRC; do
  "$L/clang" $T $COMMON $ENTRY_FLAGS -Wall -Wextra $INC -c "$here/$f" -o "$O/core/${f%.c}.o"
done
# the cursor set (app/cursors) as data: tools/mkcursors.py's app_cursor_data.c (app_cursor.h)
python3 -I "$here/tools/mkcursors.py" "$here/cursors" "$O/app_cursor_data.c"
"$L/clang" $T $COMMON -w -I "$here" -c "$O/app_cursor_data.c" -o "$O/obj/app_cursor_data.o"
# the menu's pictures (menu/art: m-overlay's skin, Kenney's glyphs) as data: tools/mkart.py's menu_art_data.c (menu_art.h)
python3 -I "$here/tools/mkart.py" "$N/menu/art" "$O/menu_art_data.c"
"$L/clang" $T $COMMON -w -I "$N/menu" -c "$O/menu_art_data.c" -o "$O/obj/menu_art_data.o"
for f in $MENU_SRC; do
  "$L/clang" $T $COMMON -Wall -Wextra $INC -I "$N/gfx" -I "$N/menu" -I "$RC/include" -I "$SDL_INC" -c "$N/menu/$f" -o "$O/obj/menu_${f%.c}.o"
done
for f in $MENU_CXX; do
  "$L/clang++" $T $CXXFLAGS -fno-pic -I "$N/menu" -I "$N/sim" -I "$IMGUI_DIR" -c "$N/menu/$f" -o "$O/obj/menu_${f%.cpp}.o"
done
for f in $GFX_SRC; do
  "$L/clang" $T $COMMON -Wall -Wextra $INC -I "$N/gfx" -I "$RC/include" -c "$N/gfx/$f" -o "$O/obj/gfx_${f%.c}.o"
done
# the native AX mixer (port/native/audio): the DSP's half of the sound (app_sound.c)
for f in ax_list.c ax_voice.c ax_accel.c ax_src.c ax_mix.c adx.c fx.c queue.c resample.c render.c render_fx.c render_acou.c; do
  "$L/clang" $T $COMMON -Wall -Wextra -I "$N/audio/include" -c "$N/audio/src/$f" -o "$O/obj/nax_${f%.c}.o"
done
# the lobby link (port/native/net: curl, mbedTLS, the lobby's C++): OUT/net, linked as the core is
"$N/net/build-net.sh" linux "$O" > "$O/net.txt" 2>&1 || { tail -30 "$O/net.txt"; exit 1; }
# the acoustics bake's ray tracer (Embree: audio/third_party/embree/README.md): plain objects in OUT/embree
"$N/audio/third_party/embree/build-embree.sh" linux "$O" > "$O/embree.txt" 2>&1 || { tail -30 "$O/embree.txt"; exit 1; }
"$L/llvm-objcopy" --weaken "$O/obj/gfx_gfx_sdk.o"
# stage 2's stand-ins, weak: sound.c's own requests (the app closure) and the SDK layer's names stand
"$L/clang" $T $COMMON -ffreestanding -nostdlibinc -w $INC -c "$N/sim/sim_sdk.c" -o "$O/obj/sim_sdk_app.o"
"$L/llvm-objcopy" --weaken "$O/obj/sim_sdk_app.o"
# the disc checks (port/native/disc, its README M2DISC.md): its units as disc/build.sh lists them, linked beside the
# core (they define none of the tree's names); SHA-256 from mbed TLS on Linux, the one the lobby link links
DISC=$N/disc
DISC_SRC=$(sed -n 's/^DISC_SRC="\(.*\)"$/\1/p' "$DISC/build.sh"); DISC_CXX=$(sed -n 's/^DISC_CXX="\(.*\)"$/\1/p' "$DISC/build.sh")
MBEDTLS_DIR=${MBEDTLS_DIR:-${NET_MBEDTLS:-$HOME/projects/native-dev/third_party-src/mbedtls-3.6.7/src/mbedtls-3.6.7}}
[ -n "$DISC_SRC" ] && [ -f "$MBEDTLS_DIR/library/sha256.c" ] || { echo "build: no disc units or no mbed TLS at $MBEDTLS_DIR"; exit 1; }
mkdir -p "$O/disc"
python3 -I "$DISC/tools/mkpins.py" "$DISC/DiscPins.json" "$O/disc_pins_data.c"
# (mbed TLS's own objects, sha256.c among them, are the lobby link's: OUT/net, build-net.sh)
for f in $DISC_SRC; do "$L/clang" $T $COMMON -Wall -Wextra -I "$DISC" -I "$MBEDTLS_DIR/include" -c "$DISC/$f" -o "$O/disc/${f%.c}.o"; done
for f in $DISC_CXX; do "$L/clang++" $T $CORE_CXX -Wall -Wextra -I "$DISC" -I "$CORE/third_party/picojson" -c "$DISC/$f" -o "$O/disc/${f%.cpp}.o"; done
"$L/clang" $T $COMMON -w -I "$DISC" -c "$O/disc_pins_data.c" -o "$O/disc/disc_pins_data.o"
ls "$O"/obj/*.o > "$O/app-objs.txt"
python3 -I "$here/mkapp.py" --build "$B" --tree "$TREE" --decomp "$DECOMP" --portable "$N/portable" \
  --app-objs "$O/app-objs.txt" --nm "$L/llvm-nm" --split "${SPLIT:-$HOME/build/fzgx-native-split-d81aab3f0}" --out "$O"
"$L/clang" $T $COMMON -w $INC -c "$O/app_stubs.c" -o "$O/obj/app_stubs.o"
"$L/clang" $T $COMMON -w $INC -I "$TREE/include" -c "$O/app_fntab.c" -o "$O/obj/app_fntab.o"
grep -v -e '/sim/sim_sdk.o$' "$O/objs.txt" > "$O/objs-link.txt"
printf '{ local: *; };\n' > "$O/exports.map"
"$L/clang" $T -fuse-ld=lld -no-pie -o "$O/piconet-native" "$O"/obj/*.o "$O"/core/*.o "$O"/net/*.o "$O"/embree/*.o "$O"/disc/*.o $(cat "$O/objs-link.txt") "$O/mods/libmods.a" \
  -Wl,--allow-multiple-definition -Wl,--version-script="$O/exports.map" "$O/app_data.ld" -ldl -lm -lpthread \
  -Wl,-Bstatic -lstdc++ -Wl,-Bdynamic -llzma \
  -Wl,--wrap=GXFinishInterruptHandler -Wl,--wrap=GXTokenInterruptHandler -Wl,--wrap=sprintf -Wl,--wrap=fn_80082928 \
  2> "$O/link.txt" || { head -40 "$O/link.txt"; exit 1; }
echo "build: $O/piconet-native"
