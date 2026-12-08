#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# libc-test.sh [OUT]: the game's sprintf (app_libc.c) on this system's C library: libc_test.c, built on the host with gcc
# and the address and undefined-behaviour sanitizers, then run. Prints "libc_test: PASS (N checks, 0 failed)" and exits
# 0, else the failures and 1. OUT: the build's folder (a new temporary one by default). Run it on Linux: its first part
# (a text formatted onto itself, the machines' file names) fails only where the host's snprintf empties the destination
# first, as glibc's does.
set -euo pipefail
app=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
gcc -std=gnu17 -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra \
  -I"$app" -I"$app/../sim" "$app/tools/libc_test.c" "$app/app_libc.c" -o "$out/libc_test"
ASAN_OPTIONS=detect_leaks=1 "$out/libc_test"
