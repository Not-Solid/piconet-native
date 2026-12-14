#!/usr/bin/env bash
# check.sh: the touch pad's and tilt steering's vectors (L-ANDROID.5, L-ANDROID.6; touch_check.c says what they are,
# handbook/app.md "Touch and tilt"). Builds app_input_touch.c at -O2 and -O0 with the host's own compiler defaults
# (no -ffp-contract flag: the file turns contraction off itself) and runs both against touch.tsv.
#   port/native/app/vectors/touch/check.sh [--record]   (--record: write touch.tsv; the recording is the x86-64 build's)
# CC: the compiler (default cc). Exit 1 on any difference.
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
app=$(cd "$here/../.." && pwd)
CC=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
build() {   # build NAME FLAGS...
  local name=$1; shift
  "$CC" -std=gnu17 -Wall -Wextra "$@" -I "$app" -DTOUCH_TSV_DEFAULT="\"$here/touch.tsv\"" \
    "$app/app_input_touch.c" "$here/touch_check.c" -o "$out/$name" -lm
}
if [[ ${1:-} == --record ]]; then
  [[ $(uname -m) == x86_64 ]] || { echo "check.sh --record: the recording is the x86-64 build's" >&2; exit 2; }
  build o2 -O2
  "$out/o2" --record > "$here/touch.tsv"
  echo "wrote $here/touch.tsv"; exit 0
fi
build o2 -O2
build o0 -O0
"$out/o2"
"$out/o0"
