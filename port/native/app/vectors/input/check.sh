#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# check.sh: every input vector (this folder) against the input module's code, with no game and no SDL (check.c).
#   SDL_INC  a folder with SDL3's headers (SDL3/SDL.h: types and enums only, nothing of SDL is linked); default: the
#            renderer's prebuilt SDL3 on the project's machine. CI fetches SDL's public headers (.github/workflows/ci.yml).
#   OUT      where the program is built (default: a new temporary folder)
# Exit 0: every row of every file the same.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); APP=$(cd "$here/../.." && pwd); N=$(cd "$APP/.." && pwd)
SDL_INC=${SDL_INC:-/mnt/d/FZero/aurora-r3/aurora/deps/sdl3_prebuilt-src/include}
[ -f "$SDL_INC/SDL3/SDL.h" ] || { echo "check: no SDL3 headers at $SDL_INC (SDL_INC=...)"; exit 2; }
OUT=${OUT:-$(mktemp -d)}
CC=${CC:-cc}
$CC -std=gnu17 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Wno-stringop-truncation \
  -I "$APP" -I "$N/sim" -I "$SDL_INC" -I "$here" \
  "$here/check.c" "$here/check_more.c" \
  "$APP/app_input_map.c" "$APP/app_input_names.c" "$APP/app_input_expr.c" "$APP/app_input_stick.c" \
  "$APP/app_input_adapter.c" "$APP/app_pad_words.c" \
  -lm -lpthread -o "$OUT/input-vectors"
"$OUT/input-vectors" "$here"
