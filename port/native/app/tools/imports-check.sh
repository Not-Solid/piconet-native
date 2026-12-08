#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# imports-check.sh DIR: every library the program folder DIR needs at load, and where a player's PC gets it.
# Reads the import tables (plain and delay-loaded) of each .exe and .dll in DIR with llvm-readobj. Every imported name
# must be one of two things, or the check fails (exit 1):
#   shipped   a file of DIR itself (found beside the program)
#   system    part of Windows 10 and later: the API sets (api-ms-win-*, ext-ms-*: the C runtime's among them) and the
#             system libraries listed below. A new name goes in the list only with the reason it is on every PC.
# Microsoft's Visual C++ runtime (MSVCP140*.dll, VCRUNTIME140*.dll, CONCRT140.dll, VCOMP140.dll ...) is NOT system: each
# of its libraries that is imported must be shipped (land-lib.sh DLLS and VC_DLLS). The package names no installer's
# prerequisite (tools/package.sh: no vpk --framework, main 2026-11-20), so this check is the only thing between a
# player and a missing runtime library. A missing one is said by name as "NOT SHIPPED".
# Velopack's library (velopack_libc.dll) is a delay-loaded import of the program: in its table, so it must be shipped
# (land-lib.sh VELOPACK_DLL), and its own imports are checked like any DLL's of the folder.
# Libraries a unit loads by name while running (Dawn's d3d12.dll / d3dcompiler_47.dll / vulkan-1.dll, SDL's probes) are
# not in any table and not checked here (README.md "The package's libraries").
# It reads only; nothing is written, run or downloaded. package.sh runs it on the folder it packs.
set -euo pipefail
D=${1:?DIR}
RO=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}/llvm-readobj
[ -x "$RO" ] || { echo "imports-check: no llvm-readobj at $RO" >&2; exit 2; }
[ -d "$D" ] || { echo "imports-check: no folder $D" >&2; exit 2; }
SYSTEM="kernel32.dll user32.dll gdi32.dll shell32.dll advapi32.dll ole32.dll oleaut32.dll ntdll.dll version.dll
  ws2_32.dll iphlpapi.dll bcrypt.dll crypt32.dll secur32.dll
  dbghelp.dll imm32.dll dxgi.dll setupapi.dll winmm.dll"
SYSTEM=" $(echo $SYSTEM) "   # (one line, a space around each name)
shipped=$(cd "$D" && find . -maxdepth 1 -type f \( -iname '*.dll' -o -iname '*.exe' \) | sed 's|^\./||' | tr 'A-Z' 'a-z' | sort)
bad=0; vc_shipped=
while IFS= read -r f; do
  names=$("$RO" --coff-imports "$D/$f" 2>/dev/null | sed -n 's/^ *Name: \(.*\.[A-Za-z]*\)$/\1/p' | tr 'A-Z' 'a-z' | sort -u)
  [ -n "$names" ] || continue
  line=
  for n in $names; do
    case $n in
      api-ms-win-*|ext-ms-*) continue;;
      msvcp[0-9]*.dll|vcruntime[0-9]*.dll|concrt[0-9]*.dll|vcomp[0-9]*.dll|vccorlib[0-9]*.dll|vcamp[0-9]*.dll)
        if grep -qxF "$n" <<< "$shipped"; then vc_shipped="$vc_shipped $n"; else line="$line $n(Visual-C++-runtime,NOT-SHIPPED)"; bad=1; fi
        continue;;
    esac
    if grep -qxF "$n" <<< "$shipped"; then continue; fi
    case $SYSTEM in *" $n "*) continue;; esac
    line="$line $n(UNKNOWN)"; bad=1
  done
  [ -z "$line" ] || echo "imports-check: $f needs$line"
done < <(cd "$D" && find . -maxdepth 1 -type f \( -iname '*.dll' -o -iname '*.exe' \) | sed 's|^\./||' | sort)
uniq_words() { tr ' ' '\n' <<< "$1" | sed '/^$/d' | sort -u | tr '\n' ' '; }
echo "imports-check: the Visual C++ runtime's libraries imported and found beside the program: $(uniq_words "$vc_shipped" | sed 's/ $//;s/^$/none/')"
if [ $bad != 0 ]; then
  echo "imports-check: FAILED: a library marked UNKNOWN or NOT-SHIPPED is neither in the folder nor part of Windows" >&2
  exit 1
fi
echo "imports-check: PASS: every import is shipped or part of Windows 10+"
