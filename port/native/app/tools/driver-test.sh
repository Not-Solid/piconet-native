#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# driver-test.sh [OUT]: the driver protocol's unit test (driver_proto_test.c over app_driver_proto.c and app_sha1.c),
# built on the host with gcc and the address and undefined-behaviour sanitizers, then run. Prints
# "driver_proto_test: PASS (N checks, 0 failed)" and exits 0, else the failures and 1. OUT: the build's folder (a new
# temporary one by default).
set -euo pipefail
app=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
gcc -std=gnu17 -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra \
  -I"$app" -I"$app/../menu" "$app/tools/driver_proto_test.c" "$app/app_driver_proto.c" "$app/app_sha1.c" \
  "$app/../menu/menu_tree.c" -lm -o "$out/driver_proto_test"
ASAN_OPTIONS=detect_leaks=1 "$out/driver_proto_test"
