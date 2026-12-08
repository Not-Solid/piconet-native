#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# driver-fuzz.sh [seconds, default 60] [seed, default the clock] [folder for the build and what is found]: fuzzes the
# driver protocol's reader (driver_proto_fuzz.c over app_driver_proto.c and app_sha1.c), port/core/tests/fuzz.sh's
# way: built with gcc and the address and undefined-behaviour sanitizers (and float-cast-overflow), a structured
# mutation loop on one core (no coverage guidance, nothing downloaded). A fault stops that process; its input is kept
# (found-N.bin, the sanitizer's report in found-N.log; run it again with `driver_proto_fuzz --one found-N.bin`) and the
# loop goes on from the next seed. Exit 1 when anything was found.
set -u
app=$(cd "$(dirname "$0")/.." && pwd)
seconds=${1:-60}
seed=${2:-$(date +%s)}
out=${3:-$(mktemp -d)}
mkdir -p "$out/run"
gcc -std=gnu17 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined,float-cast-overflow \
  -fno-sanitize-recover=undefined,float-cast-overflow -Wall -Wextra -I"$app" \
  -I"$app/../menu" "$app/tools/driver_proto_fuzz.c" "$app/app_driver_proto.c" "$app/app_sha1.c" "$app/../menu/menu_tree.c" \
  -lm -o "$out/driver_proto_fuzz" || exit 2
s=$seed found=0 runs=0 end=$(( $(date +%s) + seconds ))
while :; do
  left=$(( end - $(date +%s) ))
  [ $left -le 0 ] && break
  if ! ASAN_OPTIONS=abort_on_error=0:detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1 \
       taskset -c 0 "$out/driver_proto_fuzz" "$left" "$s" "$out/run" > "$out/run/run.log" 2>&1; then
    found=$((found + 1))
    cp "$out/run/current.bin" "$out/found-$found.bin"
    head -60 "$out/run/run.log" > "$out/found-$found.log"
    echo "driver-fuzz: FOUND (seed $s): $(grep -m1 -E 'ERROR|runtime error|hang|rule broken' "$out/found-$found.log")"
  else
    tail -1 "$out/run/run.log"
  fi
  s=$((s + 1))
done
echo "driver-fuzz: $found found; build and inputs in $out"
[ $found -eq 0 ]
