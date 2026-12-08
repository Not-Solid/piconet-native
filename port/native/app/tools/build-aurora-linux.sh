#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build-aurora-linux.sh BUILD: the player's Linux Aurora, BUILD/aurora-present.so (package-linux.sh takes it
# from a program folder as libaurora-present.so), from this repo's renderer (port/native/render, the CMake project;
# the same commit as the program) into the build folder BUILD (CMake's, created on the first build; the next
# builds are ninja's incremental ones: CMake reconfigures by itself when a CMakeLists changed). Nothing is downloaded:
# every dependency's source is a local folder, read only (DEPS: ~/projects/linux-port/deps, its aurora-src/; SDL: SDL_SRC,
# ~/projects/sdl-work/sdl-src, SDL 3.4.20), and CMake's fetched copies go to FETCH_DIR (BUILD/_deps). (render1-vk19: no Dawn:
# the renderer is Vulkan's alone, its loader opened at run time.) Under the house locks (BUILD_LOCKS), -j16.
# The rule for a player's PC (handbook/app.md "Linux sound", imports-check-linux.sh):
#  - no sysroot: the PC's own -dev packages (libpulse-dev, libpipewire-0.3-dev, libasound2-dev, libudev-dev,
#    libdbus-1-dev, libibus-1.0-dev, libx11-dev and the X extensions', libwayland-dev, libxkbcommon-dev) give SDL the
#    headers by pkg-config; nothing links to them: SDL's sound drivers (PipeWire, PulseAudio, ALSA), udev, D-Bus, IBus
#    and X's extensions are each loaded by name at their start (SDL_*_SHARED, SDL_DEPS_SHARED), so a PC without one
#    still starts with that feature off. JACK and sndio are not built (no desktop needs them for sound).
#  - no RUNPATH (CMAKE_SKIP_RPATH): the library finds nothing in a build folder.
#  - SDL static; the result needs only libX11, libz, libm, libstdc++, libgcc_s and libc (printed at the end).
# The toolchain: LLVM_BIN (~/linux-build/tools/LLVM-20.1.8-Linux-X64/bin), CMAKE (uv's cmake), NINJA (~/.local/bin/ninja).
set -euo pipefail
R=$(cd "$(dirname "$0")/../../render" && pwd); B=${1:?BUILD}  # the renderer: this repo's port/native/render
[ -f "$R/CMakeLists.txt" ] || { echo "build-aurora-linux: no $R/CMakeLists.txt"; exit 2; }
mkdir -p "$B"; B=$(cd "$B" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
D=${DEPS:-$HOME/projects/linux-port/deps}; SRC=$D/aurora-src; SDL_SRC=${SDL_SRC:-$HOME/projects/sdl-work/sdl-src}
# (render1-vk35) glslang, Vulkan-Headers and VMA: the local copies at the commits graphics/aurora/cmake/aurora_gx.cmake pins
VK=${AURORA_VK_SRC:-$HOME/linux-build/v061/work/ModernGekko/vendor/dolphin/Externals}
FETCH=${FETCH_DIR:-$B/_deps}
CMAKE=${CMAKE:-$HOME/.local/share/uv/tools/cmake/lib/python3.14/site-packages/cmake/data/bin/cmake}
NINJA=${NINJA:-$HOME/.local/bin/ninja}
for f in "$L/clang" "$CMAKE" "$NINJA" "$SDL_SRC/CMakeLists.txt"; do
  [ -e "$f" ] || { echo "build-aurora-linux: no $f"; exit 2; }; done
# the house locks of a shared machine: BUILD_LOCKS names their folder (default ~/projects/mode-notes, made when missing);
# BUILD_LOCKS= (set and empty) builds with no lock
LOCKS=${BUILD_LOCKS-$HOME/projects/mode-notes}
LOCK=()
if [ -n "$LOCKS" ]; then mkdir -p "$LOCKS"; LOCK=(flock -s "$LOCKS/game240.lock" flock -s -o "$LOCKS/heavy.lock"); fi
echo "build-aurora-linux: $(git -C "$R" log --oneline -1 2>/dev/null || echo "$R") into $B"
if [ ! -f "$B/build.ninja" ]; then
  # ccache when it is installed (~/.local/bin/ccache; settings in ~/.config/ccache/ccache.conf): only a NEW build folder takes it
  CCL=(); [ -x "$HOME/.local/bin/ccache" ] && CCL=(-DCMAKE_C_COMPILER_LAUNCHER="$HOME/.local/bin/ccache" -DCMAKE_CXX_COMPILER_LAUNCHER="$HOME/.local/bin/ccache")
  "${LOCK[@]}" "$CMAKE" -S "$R" -B "$B" -G Ninja "${CCL[@]}" -DCMAKE_MAKE_PROGRAM="$NINJA" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_C_COMPILER=$L/clang -DCMAKE_CXX_COMPILER=$L/clang++ \
    -DCMAKE_AR=$L/llvm-ar -DCMAKE_RANLIB=$L/llvm-ranlib -DCMAKE_LINKER=$L/ld.lld \
    "-DCMAKE_C_FLAGS=-msse4.1" "-DCMAKE_CXX_FLAGS=-msse4.1" -DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -g1" -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -g1" \
    "-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-Bsymbolic" -DCMAKE_SKIP_RPATH=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    \
    -DAURORA_SDL3_PROVIDER=vendor -DAURORA_SDL3_LINKAGE=static \
    -DPNG_BUILD_ZLIB=OFF -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF \
    -DSDL_X11_XSCRNSAVER=OFF -DSDL_X11_XTEST=OFF -DSDL_OSS=OFF -DSDL_LIBICONV=OFF -DSDL_OPENVR=OFF -DSDL_SHARED=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL=OFF \
    -DSDL_PULSEAUDIO=ON -DSDL_PULSEAUDIO_SHARED=ON -DSDL_PIPEWIRE=ON -DSDL_PIPEWIRE_SHARED=ON -DSDL_ALSA=ON -DSDL_ALSA_SHARED=ON \
    -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_DBUS=ON -DSDL_IBUS=ON -DSDL_LIBUDEV=ON -DSDL_DEPS_SHARED=ON \
    -DZLIB_INCLUDE_DIR=/usr/include -DZLIB_LIBRARY_RELEASE=/usr/lib/x86_64-linux-gnu/libz.so \
    -DFETCHCONTENT_BASE_DIR="$FETCH" -DFETCHCONTENT_QUIET=ON \
    -DFETCHCONTENT_SOURCE_DIR_ABSEIL-CPP=$SRC/abseil-cpp -DFETCHCONTENT_SOURCE_DIR_FMT=$SRC/fmt -DFETCHCONTENT_SOURCE_DIR_FREETYPE=$SRC/freetype \
    -DFETCHCONTENT_SOURCE_DIR_PNG=$SRC/png -DFETCHCONTENT_SOURCE_DIR_SDL="$SDL_SRC" \
    -DFETCHCONTENT_SOURCE_DIR_XXHASH=$SRC/xxhash \
    -DFETCHCONTENT_SOURCE_DIR_ZLIB=$SRC/zlib -DFETCHCONTENT_SOURCE_DIR_GLSLANG="$VK/glslang/glslang" \
    -DFETCHCONTENT_SOURCE_DIR_VULKAN_HEADERS="$VK/Vulkan-Headers" -DFETCHCONTENT_SOURCE_DIR_VMA="$VK/VulkanMemoryAllocator" > "$B/configure.log" 2>&1 \
    || { tail -30 "$B/configure.log"; exit 1; }
fi
"${LOCK[@]}" "$NINJA" -C "$B" -j16 gxruntime_aurora_present gxruntime_aurora_present_seeds gxruntime_aurora_present_spirv > "$B/build.log" 2>&1 || { grep -E "error|FAILED" "$B/build.log" | head -30; exit 1; }
tail -1 "$B/build.log"; ls -la "$B/aurora-present.so"
C=$(find "$FETCH/sdl-build" -maxdepth 3 -name SDL_build_config.h 2>/dev/null | head -1)
echo "SDL's audio drivers and loaded-by-name libraries ($C):"
[ -z "$C" ] || grep -E 'define SDL_AUDIO_DRIVER_|define SDL_(UDEV|LIBUSB)_DYNAMIC|define HAVE_(DBUS_DBUS|IBUS_IBUS)_H' "$C"
readelf -d "$B/aurora-present.so" | grep -E 'NEEDED|RPATH|RUNPATH'
