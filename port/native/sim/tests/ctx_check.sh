#!/usr/bin/env bash
# ctx_check.sh: sim_arena.c's context switch on this host (ctx_check.c says what is checked; L-ARM.5). CC: the compiler.
# The rest of sim_arena.c is linked unresolved (the test calls only sim_ctx_make and sim_ctx_switch).
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
sim=$(dirname "$here")
native=$(dirname "$sim")
CC=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
python3 -I "$sim/gen_facts.py" "$out/sim_facts.h"   # (sim_arena.c's facts header, as the build makes it)
f="-std=gnu17 -O2 -Wall -Wextra -I $sim -I $native/ppc -I $out"
"$CC" $f -c "$sim/sim_arena.c" -o "$out/arena.o"
"$CC" $f -c "$here/ctx_check.c" -o "$out/check.o"
"$CC" -no-pie -o "$out/ctx_check" "$out/check.o" "$out/arena.o" -Wl,--unresolved-symbols=ignore-all
"$out/ctx_check"
