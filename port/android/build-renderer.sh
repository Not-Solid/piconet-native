#!/usr/bin/env bash
# build-renderer.sh ABI: the renderer (port/native/render, aurora-present: Vulkan, its loader opened at run time) for
# Android into port/android/build/native/ABI/libaurora-present.so, with the NDK's CMake toolchain (L-ANDROID.3,
# handbook/gfx.md "Android"). SDL3 from SDL_DIR, built shared (the APK's one libSDL3.so, the same as build-native.sh's);
# the renderer's other dependencies (abseil, fmt, freetype, png, zlib, xxHash, Vulkan-Headers, VMA, glslang) fetched by
# its CMake from their public repositories into the build folder. No shipped SPIR-V pack (its tool runs on the target).
# ANDROID_NDK_HOME: the NDK; ANDROID_API: the API level (29). BUILD: the build folder (port/android/build/render-ABI).
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
abi=${1:?ABI (arm64-v8a, x86_64)}
NDK=${ANDROID_NDK_HOME:?ANDROID_NDK_HOME (the NDK)}
SDL=${SDL_DIR:?SDL_DIR (the SDL3 checkout)}
API=${ANDROID_API:-29}
R=$(cd "$here/../native/render" && pwd)
B=${BUILD:-$here/build/render-$abi}
out=$here/build/native/$abi
mkdir -p "$B" "$out"
cmake -S "$R" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$abi" -DANDROID_PLATFORM="android-$API" \
  -DANDROID_STL=c++_static -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DAURORA_SDL3_PROVIDER=vendor -DAURORA_SDL3_LINKAGE=shared -DFETCHCONTENT_SOURCE_DIR_SDL="$SDL" \
  -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL=OFF \
  -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DFETCHCONTENT_QUIET=ON > "$B/configure.log" 2>&1 \
  || { tail -60 "$B/configure.log"; exit 1; }
ninja -C "$B" -k 0 gxruntime_aurora_present > "$B/build.log" 2>&1 || { grep -E "error:|FAILED" -A3 "$B/build.log" | head -150; exit 1; }
cp "$B/libaurora-present.so" "$out/"
echo "build-renderer: $abi: libaurora-present.so ($(stat -c %s "$out/libaurora-present.so") bytes)"
"$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" -d "$out/libaurora-present.so" | grep -E "NEEDED" || true
