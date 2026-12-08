#!/bin/bash
# tests/run.sh [OUT]: the mod library's tests on Linux: builds src/*.cpp with the tests, the core's .lz unpacker
# (port/core src/art.cpp), the disc checks' SHA-256 and pins (port/native/disc: disc_sha256.c over mbed TLS,
# DiscPins.json through tools/mkpins.py) and runs them. The zip and 7z readers (src/archive_zip.cpp,
# src/archive_7z.cpp) when they are there, else tests/archive_stub.cpp ("not readable"). No game, no disc.
#   OUT                 the build folder (default a temporary one, removed after)
#   MODS_FUZZ_SECONDS   run the fuzz cases this long each (default: a few thousand inputs)
#   MODS_DOWNLOADS, MODS_DISC, MODS_OUT   the real mods' import (test_real.cpp), skipped without them
#   MODS_SANITIZE=1     built with AddressSanitizer and UBSan
#   argv after OUT      a test name's part: only those tests
# Run under the house locks:
#   flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/mods/tests/run.sh
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
N=$(cd "$here/.." && pwd)
CORE=$(cd "$N/../core" && pwd)
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
MBEDTLS_DIR=${MBEDTLS_DIR:-${NET_MBEDTLS:-$HOME/projects/native-dev/third_party-src/mbedtls-3.6.7/src/mbedtls-3.6.7}}
# the protocol's generated headers (stat_ranges.g.h): this checkout's, else the main checkout's (a fresh worktree's
# external/protocol is empty)
PROTO=${PROTOCOL_GENERATED:-$N/../../external/protocol/protocol/generated}
[ -f "$PROTO/stat_ranges.g.h" ] || PROTO=$HOME/projects/native-dev/runner/external/protocol/protocol/generated
if [ -n "${1:-}" ]; then O=$1; shift; mkdir -p "$O"; O=$(cd "$O" && pwd); keep=1; else O=$(mktemp -d); keep=0; fi
[ "$keep" = 1 ] || trap 'rm -rf "$O"' EXIT
T="--target=x86_64-unknown-linux-gnu -march=x86-64-v3"
INC="-I $here/include -I $here/src -I $CORE/include -I $CORE/src -I $CORE/third_party/picojson -I $PROTO -I $N/disc"
CXX="-std=c++20 -O1 -g -Wall -Wextra -Werror -ffp-contract=off -fno-fast-math"
SAN=""; [ "${MODS_SANITIZE:-0}" = 0 ] || SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
CXX="$CXX $SAN"
mkdir -p "$O/obj"
python3 -I "$N/disc/tools/mkpins.py" "$N/disc/DiscPins.json" "$O/disc_pins_data.c" > /dev/null
units=()
for f in "$here"/src/*.cpp; do units+=("$f"); done
if [ ! -f "$here/src/archive_zip.cpp" ] && [ ! -f "$here/src/archive_7z.cpp" ]; then units+=("$here/tests/archive_stub.cpp"); fi
for f in "$here"/tests/*.cpp; do [ "$(basename "$f")" = archive_stub.cpp ] || units+=("$f"); done
units+=("$CORE/src/art.cpp")
pids=()
for f in "${units[@]}"; do
  o="$O/obj/$(basename "$(dirname "$f")")_$(basename "$f" .cpp).o"
  "$L/clang++" $T $CXX $INC -c "$f" -o "$o" & pids+=($!)
done
for f in sha256.c platform_util.c; do
  "$L/clang" $T -std=gnu17 -O2 -w -I "$MBEDTLS_DIR/include" -c "$MBEDTLS_DIR/library/$f" -o "$O/obj/mbedtls_${f%.c}.o" & pids+=($!)
done
"$L/clang" $T -std=gnu17 -O2 -Wall -I "$N/disc" -I "$MBEDTLS_DIR/include" -c "$N/disc/disc_sha256.c" -o "$O/obj/disc_sha256.o" & pids+=($!)
"$L/clang" $T -std=gnu17 -O2 -Wall -I "$N/disc" -c "$O/disc_pins_data.c" -o "$O/obj/disc_pins_data.o" & pids+=($!)
ok=1
for p in "${pids[@]}"; do wait "$p" || ok=0; done
[ "$ok" = 1 ] || { echo "run.sh: the build failed"; exit 1; }
"$L/clang++" $T $SAN -fuse-ld=lld -o "$O/test_mods" "$O"/obj/*.o -llzma
gzip -dc "$here/tests/ModListings/unleashed_504.tsv.gz" > "$O/unleashed_504.tsv"
cp "$here/tests/ModListings/gxtreme_v5.tsv" "$O/"
mkdir -p "$O/tmp"
MODS_TEST_LISTINGS=$O MODS_TEST_TMP=$O/tmp "$O/test_mods" "$@"
