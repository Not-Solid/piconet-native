#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build.sh OUT [linux|win]: the disc checks' tool (tools/disccheck.c) on its own, for the gate and a look at an image
# (M2DISC.md). The same units the native program links (DISC_SRC, DISC_CXX below, read by app/build.sh).
#   linux  OUT/disccheck: SHA-256 from mbed TLS (MBEDTLS_DIR: the lobby link's 3.6.7, third_party-src)
#   win    OUT/disccheck.exe: SHA-256 from BCrypt (the MSVC + Windows SDK target of ../tools/win-toolchain.sh)
# Run under the house locks: flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); N=$(cd "$here/.." && pwd)
O=${1:?OUT}; P=${2:-linux}
mkdir -p "$O"; O=$(cd "$O" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
DISC_SRC="disc_sha256.c disc_text.c disc_image.c disc_folder.c disc_table.c disc_check.c disc_prepared.c disc_accept.c"
DISC_CXX="disc_record.cpp"
MBEDTLS_DIR=${MBEDTLS_DIR:-${NET_MBEDTLS:-$HOME/projects/native-dev/third_party-src/mbedtls-3.6.7/src/mbedtls-3.6.7}}
PICOJSON=$N/../core/third_party/picojson
python3 -I "$here/tools/mkpins.py" "$here/DiscPins.json" "$O/disc_pins_data.c"
CF="-std=gnu17 -O2 -g -Wall -Wextra -I $here"
CXF="-std=c++17 -O2 -g -Wall -Wextra -I $here -I $PICOJSON"
mkdir -p "$O/obj-$P"
if [ "$P" = linux ]; then
  T="--target=x86_64-unknown-linux-gnu -march=x86-64-v3"
  for f in sha256.c platform_util.c; do
    "$L/clang" $T -std=gnu17 -O2 -w -I "$MBEDTLS_DIR/include" -c "$MBEDTLS_DIR/library/$f" -o "$O/obj-$P/mbedtls_${f%.c}.o"
  done
  for f in $DISC_SRC; do "$L/clang" $T $CF -I "$MBEDTLS_DIR/include" -c "$here/$f" -o "$O/obj-$P/${f%.c}.o"; done
  for f in $DISC_CXX; do "$L/clang++" $T $CXF -c "$here/$f" -o "$O/obj-$P/${f%.cpp}.o"; done
  "$L/clang" $T $CF -c "$O/disc_pins_data.c" -o "$O/obj-$P/disc_pins_data.o"
  "$L/clang" $T $CF -c "$here/tools/disccheck.c" -o "$O/obj-$P/disccheck.o"
  "$L/clang++" $T -fuse-ld=lld -o "$O/disccheck" "$O/obj-$P"/*.o
  echo "build: $O/disccheck"
else
  . "$N/tools/win-toolchain.sh"
  for f in $DISC_SRC; do "$L/clang" $WIN_T $WIN_INC $CF -c "$here/$f" -o "$O/obj-$P/${f%.c}.o"; done
  for f in $DISC_CXX; do "$L/clang++" $WIN_T $WIN_INC $CXF -c "$here/$f" -o "$O/obj-$P/${f%.cpp}.o"; done
  "$L/clang" $WIN_T $WIN_INC $CF -c "$O/disc_pins_data.c" -o "$O/obj-$P/disc_pins_data.o"
  "$L/clang" $WIN_T $WIN_INC $CF -c "$here/tools/disccheck.c" -o "$O/obj-$P/disccheck.o"
  "$L/lld-link" /nologo /out:"$O/disccheck.exe" /subsystem:console /machine:x64 "$O/obj-$P"/*.o \
    $WIN_LIBPATH msvcrt.lib msvcprt.lib ucrt.lib vcruntime.lib oldnames.lib kernel32.lib bcrypt.lib /nodefaultlib:libcmt.lib
  echo "build: $O/disccheck.exe"
fi
