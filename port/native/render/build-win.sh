#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build-win.sh [configure]: aurora-present.dll for Windows x86-64 from THIS tree (port/native/render), cross-built from WSL with
# clang-cl and lld-link against the installed MSVC 14.44 and Windows SDK 10.0.26100.0, with the 0.6.x release build's options
# and dependency sources (the one committed copy of the workers' build-win.sh; ONE-REPO.md 3). Into BUILD (default: the
# folder build-win beside the worktree: ~/projects/X/build-win for ~/projects/X/piconet). Under the house locks (BUILD_LOCKS), -j16.
# What stays outside the repo, by variable: AURORA_DEPS_WIN (the dependency sources, read only), AURORA_VK_SRC (render1-vk35: the
# local copies of glslang, Vulkan-Headers and VMA at the commits graphics/aurora/cmake/aurora_gx.cmake pins), AURORA_TOOLCHAIN_WIN (the
# clang-cl toolchain file), CMAKE, NINJA, BUILD_LOG (default BUILD/../build-win.log), BUILD_LOCKS (below). (render1-vk19: no Dawn:
# the renderer is Vulkan's alone, its loader opened at run time)
set -euo pipefail
SRC=$(cd "$(dirname "$0")" && pwd)
WT=$(cd "$SRC/../../.." && pwd)
B=${BUILD:-$(dirname "$WT")/build-win}
D=${AURORA_DEPS_WIN:-$HOME/projects/aurora-dlcache/deps-win-src}
VK=${AURORA_VK_SRC:-$HOME/linux-build/v061/work/ModernGekko/vendor/dolphin/Externals}
TC=${AURORA_TOOLCHAIN_WIN:-$HOME/projects/aurora-dlcache/win/clang-cl-windows.cmake}
CMAKE=${CMAKE:-$HOME/.local/share/uv/tools/cmake/lib/python3.14/site-packages/cmake/data/bin/cmake}
NINJA=${NINJA:-$HOME/.local/bin/ninja}
LOG=${BUILD_LOG:-$(dirname "$B")/build-win.log}
# the house locks of a shared machine (builds wait for its game and heavy locks): BUILD_LOCKS names their folder (default
# ~/projects/mode-notes, made when missing); BUILD_LOCKS= (set and empty) builds with no lock
LOCKS=${BUILD_LOCKS-$HOME/projects/mode-notes}
LOCK=()
if [ -n "$LOCKS" ]; then mkdir -p "$LOCKS"; LOCK=(flock -s "$LOCKS/game240.lock" flock -s -o "$LOCKS/heavy.lock"); fi
if [ "${1:-}" = configure ] || [ ! -f "$B/build.ninja" ]; then
  # ccache when it is installed (~/.local/bin/ccache; settings in ~/.config/ccache/ccache.conf): only a NEW build folder takes it
  CCL=(); [ -x "$HOME/.local/bin/ccache" ] && CCL=(-DCMAKE_C_COMPILER_LAUNCHER="$HOME/.local/bin/ccache" -DCMAKE_CXX_COMPILER_LAUNCHER="$HOME/.local/bin/ccache")
  "${LOCK[@]}" "$CMAKE" -S "$SRC" -B "$B" -G Ninja "${CCL[@]}" -DCMAKE_MAKE_PROGRAM="$NINJA" \
    -DCMAKE_TOOLCHAIN_FILE="$TC" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    "-DCMAKE_C_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /Z7" "-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /Z7" \
    "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=/DEBUG /OPT:REF /OPT:ICF" \
    \
    -DAURORA_SDL3_PROVIDER=package -DAURORA_SDL3_LINKAGE=shared \
    -DPNG_BUILD_ZLIB=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF \
    -DFT_DISABLE_BROTLI=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_PNG=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=TRUE -DFETCHCONTENT_BASE_DIR="$(dirname "$B")/deps-win" -DFETCHCONTENT_QUIET=ON \
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
    -DFETCHCONTENT_SOURCE_DIR_ABSEIL-CPP="$D/abseil-cpp" \
    -DFETCHCONTENT_SOURCE_DIR_FMT="$D/fmt" -DFETCHCONTENT_SOURCE_DIR_FREETYPE="$D/freetype" \
    -DFETCHCONTENT_SOURCE_DIR_PNG="$D/png" \
    -DFETCHCONTENT_SOURCE_DIR_SDL3_PREBUILT="$D/sdl3_prebuilt" \
    -DFETCHCONTENT_SOURCE_DIR_XXHASH="$D/xxhash" -DFETCHCONTENT_SOURCE_DIR_ZLIB="$D/zlib" \
    -DFETCHCONTENT_SOURCE_DIR_GLSLANG="$VK/glslang/glslang" -DFETCHCONTENT_SOURCE_DIR_VULKAN_HEADERS="$VK/Vulkan-Headers" \
    -DFETCHCONTENT_SOURCE_DIR_VMA="$VK/VulkanMemoryAllocator" > "$(dirname "$B")/configure-win.log" 2>&1 \
    || { grep -B2 -A12 "CMake Error" "$(dirname "$B")/configure-win.log" | head -60; exit 1; }
fi
"${LOCK[@]}" "$NINJA" -C "$B" -j16 gxruntime_aurora_present gxruntime_aurora_present_seeds gxruntime_aurora_present_spirv > "$LOG" 2>&1 || { grep -E "error|FAILED" "$LOG" | head -40; exit 1; }
tail -2 "$LOG"; ls -la "$B/aurora-present.dll"
