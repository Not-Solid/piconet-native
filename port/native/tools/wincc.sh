#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# wincc.sh: one C unit for the Windows target with the SysV build's integer argument and result widths
# (tools/winabi.py says why). Two steps, the table of every definition's SysV signature made between them:
#   wincc.sh sig SRC OUT.sig FLAGS...            the unit's SysV signatures (its IR for x86-64 Linux at -O0)
#   wincc.sh obj SRC SIG TABLE OUT.o FLAGS...     the Windows object: the unit's Windows IR, its calls rewritten
#                                                 (winabi.py patch), then code (FLAGS carry the Windows target)
# Environment: L (the LLVM bin folder); OBJCACHE (optional: DIR/<sha256>.sig and .o), KEYX (more text for the cache
# key: the headers' hash); WINABI_GAME=1 for a game unit (the tree, stage 1, the stubs: winabi.py's apply_cc). A unit that does not compile leaves no output and its error in OUT.err.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
WA=$here/winabi.py
mode=$1; shift
key() { { printf '%s\n' "$*" "${KEYX:-}" "game=${WINABI_GAME:-} float=${WINABI_FLOAT_FIX:-}" "$(sha256sum "$WA" "$here/../sim/mklink.py" | cut -c1-64)"; cat "$SRC"; } | sha256sum | cut -c1-64; }
if [ "$mode" = sig ]; then
  SRC=$1; OUT=$2; shift 2
  k=; if [ -n "${OBJCACHE:-}" ]; then k=$(key sig "$@"); cp "$OBJCACHE/$k.sig" "$OUT" 2> /dev/null && exit 0; fi
  "$L/clang" --target=x86_64-unknown-linux-gnu -march=x86-64-v3 "$@" -O0 -S -emit-llvm -o "$OUT.ll" "$SRC" 2> "$OUT.err" || { rm -f "$OUT.ll"; exit 1; }
  python3 -I "$WA" sig "$OUT.ll" "$OUT" && rm -f "$OUT.ll" "$OUT.err"
  [ -z "$k" ] || { cp "$OUT" "$OBJCACHE/$k.sig.$$" && mv "$OBJCACHE/$k.sig.$$" "$OBJCACHE/$k.sig"; }
  exit 0
fi
[ "$mode" = obj ] || { echo "wincc.sh sig|obj ..."; exit 2; }
SRC=$1; SIG=$2; TABLE=$3; OUT=$4; shift 4
k=; if [ -n "${OBJCACHE:-}" ]; then k=$(key obj "$@" "$(sha256sum "$TABLE" | cut -c1-64)"); cp "$OBJCACHE/$k.o" "$OUT" 2> /dev/null && { echo hit; exit 0; }; echo miss; fi
"$L/clang" "$@" -S -emit-llvm -o "$OUT.w.ll" "$SRC" 2> "$OUT.err" || { rm -f "$OUT.w.ll"; exit 1; }
[ -s "$SIG" ] || : > "$SIG"
python3 -I "$WA" patch "$TABLE" "$SIG" "$OUT.w.ll" "$OUT.p.ll" 2>> "$OUT.err" || exit 1
# code from the rewritten IR: the same target and float rules, no second optimisation of the IR
"$L/clang" "$@" -Wno-unused-command-line-argument -Xclang -disable-llvm-passes -c "$OUT.p.ll" -o "$OUT" 2>> "$OUT.err" || { rm -f "$OUT"; exit 1; }
rm -f "$OUT.w.ll" "$OUT.p.ll" "$OUT.err"
[ -z "$k" ] || { cp "$OUT" "$OBJCACHE/$k.o.$$" && mv "$OBJCACHE/$k.o.$$" "$OBJCACHE/$k.o"; }
exit 0
