#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# split.sh DECOMP ORIG OUT [DTK]: dtk's split of the decomp tree DECOMP (its assembly per function), written to OUT
# without touching DECOMP. The portable pass reads the assembly for the call graph and the fused multiply-adds.
#   DECOMP  a checkout of the decomp at the commit to generate from (read only)
#   ORIG    a folder holding GFZE01/sys/main.dol and GFZE01/files/... from the user's own disc, as the decomp's
#           tools/prepare_orig.py leaves it (no game file is ever copied: OUT gets a link to it)
#   OUT     work folder; the split lands in OUT/build/GFZE01 (asm/, <module>/asm/, config.json)
#   DTK     decomp-toolkit's binary (default: dtk on PATH); the decomp pins its version in configure.py
set -euo pipefail
decomp=$(cd "$1" && pwd); orig=$(cd "$2" && pwd); out=$3; dtk=${4:-dtk}
mkdir -p "$out"; out=$(cd "$out" && pwd)
[ -f "$orig/GFZE01/sys/main.dol" ] || { echo "split: no GFZE01/sys/main.dol in $orig" >&2; exit 1; }
# dtk reads its config by paths relative to the folder it runs in: a copy of config/ (dtk must not write the
# decomp's own), a link to the disc files
[ ! -e "$out/config" ] || { echo "split: $out/config exists; give an empty folder" >&2; exit 1; }
cp -r "$decomp/config" "$out/config"
ln -sfn "$orig" "$out/orig"
git -C "$decomp" rev-parse HEAD > "$out/DECOMP_COMMIT"
(cd "$out" && "$dtk" dol split --no-update -j 16 config/GFZE01/config.yml build/GFZE01)
echo "split: $(find "$out/build/GFZE01" -name '*.s' | wc -l) asm files in $out/build/GFZE01 (decomp $(cut -c1-8 "$out/DECOMP_COMMIT"))"
