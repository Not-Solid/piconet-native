#!/usr/bin/env bash
# hostcheck-deps.sh DIR: the third-party sources hostcheck.py's units include, fetched into DIR (shallow clones of
# their public repositories), and the environment that points hostcheck.py at them, printed as export lines:
#   eval "$(port/native/tools/hostcheck-deps.sh "$RUNNER_TEMP/deps")"
# The versions are the program's (Aurora's SDL3 line, Dear ImGui before 1.92's texture rework, mbed TLS 3.6, liblzma's API
# for the replay format, which Android has no system copy of).
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
d=${1:?DIR}
mkdir -p "$d"
get() {   # get NAME URL REF
  [ -d "$d/$1" ] || git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "$2" "$d/$1" >&2
}
get SDL https://github.com/libsdl-org/SDL.git release-3.4.10
get xxHash https://github.com/Cyan4973/xxHash.git v0.8.3
get zstd https://github.com/facebook/zstd.git v1.5.7
get imgui https://github.com/ocornut/imgui.git v1.91.9b
get mbedtls https://github.com/Mbed-TLS/mbedtls.git v3.6.4
get xz https://github.com/tukaani-project/xz.git v5.6.4
echo "export SDL_INC=$d/SDL/include XXHASH_DIR=$d/xxHash ZSTD_DIR=$d/zstd IMGUI_DIR=$d/imgui MBEDTLS_DIR=$d/mbedtls LZMA_INC=$d/xz/src/liblzma/api"
