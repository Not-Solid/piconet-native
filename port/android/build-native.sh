#!/usr/bin/env bash
# build-native.sh ABI [--libmain FILE]: the APK's native libraries into port/android/build/native/ABI (the Gradle
# build's nativeLibs; handbook/app.md "Android"):
#   libSDL3.so   SDL3 from SDL_DIR (a checkout of the program's SDL line), built with the NDK's CMake toolchain
#   libmain.so   the program (--libmain: build-fast.sh android-arm64's OUT/android-arm64/libmain.so), or without it the
#                shell's stand-in (shell/main.c with port/native/app/entry_cpu.c: the shell proven without the game)
# ANDROID_NDK_HOME: the NDK (r28 or later); ANDROID_API: the API level (29). Then:
#   ./gradlew assembleDebug -PsdlDir=$SDL_DIR -Pabis=ABI
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
abi=${1:?ABI (arm64-v8a, x86_64)}; shift
libmain=
while [ $# -gt 0 ]; do
  case $1 in --libmain) libmain=${2:?FILE}; shift 2;; *) echo "build-native: unknown argument $1"; exit 2;; esac
done
NDK=${ANDROID_NDK_HOME:?ANDROID_NDK_HOME (the NDK)}
SDL=${SDL_DIR:?SDL_DIR (the SDL3 checkout)}
API=${ANDROID_API:-29}
case $abi in
  arm64-v8a) triple=aarch64-linux-android ;;
  x86_64) triple=x86_64-linux-android ;;
  *) echo "build-native: arm64-v8a or x86_64"; exit 2 ;;
esac
out=$here/build/native/$abi
sdlb=$here/build/sdl-$abi
mkdir -p "$out"
if [ ! -f "$sdlb/libSDL3.so" ]; then
  cmake -S "$SDL" -B "$sdlb" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$abi" -DANDROID_PLATFORM="android-$API" \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF > "$sdlb.cmake.txt"
  cmake --build "$sdlb" > "$sdlb.build.txt" || { tail -40 "$sdlb.build.txt"; exit 1; }
fi
cp "$sdlb/libSDL3.so" "$out/"
if [ -n "$libmain" ]; then
  cp "$libmain" "$out/libmain.so"
  echo "build-native: $abi: libSDL3.so, libmain.so (the program: $libmain)"
else
  cc="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang --target=$triple$API"
  $cc -O2 -fPIC -shared -Wall -Wextra -I "$SDL/include" -I "$here/../native/app" \
    "$here/shell/main.c" "$here/../native/app/entry_cpu.c" -L "$out" -lSDL3 -llog -o "$out/libmain.so"
  echo "build-native: $abi: libSDL3.so, libmain.so (the shell's stand-in)"
fi
