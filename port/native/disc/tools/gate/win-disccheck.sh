#!/bin/bash
# win-disccheck.sh EXE COMMAND PATH [--record FILE]: the Windows disccheck.exe run from WSL with its paths as Windows
# writes them (wslpath -w), so gate.py can hold the Windows build against the C# too (--c "win-disccheck.sh EXE").
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
exe=$1; cmd=$2; path=$3; shift 3
args=()
while [ $# -gt 0 ]; do
  if [ "$1" = --record ]; then args+=(--record "$(wslpath -w "$2")"); shift 2; else args+=("$1"); shift; fi
done
# a path that does not exist: wslpath writes it as it would be
win=$(wslpath -w "$path" 2>/dev/null || wslpath -w "$(dirname "$path")")
[ -e "$path" ] || win="$(wslpath -w "$(dirname "$path")")\\$(basename "$path")"
cd /mnt/c && "$exe" "$cmd" "$win" "${args[@]}" | tr -d '\r'
