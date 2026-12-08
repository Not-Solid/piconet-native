#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build.sh REAL_DLL OUT_DIR: aurora-trace.dll (the recorder, a proxy of REAL_DLL: its jump stubs are made from REAL_DLL's own
# export table) and tracereplay.exe, for Windows x86-64 from this Linux shell with clang-cl and lld-link (the toolchain of
# ~/projects/aurora-dlcache/win/clang-cl-windows.cmake, read in place). OUT_DIR is made new. Two small files: no build lock.
set -euo pipefail
REAL=${1:?REAL_DLL (the aurora-present.dll the proxy stands before)}; OUT=${2:?OUT_DIR (new)}
here=$(cd "$(dirname "$0")" && pwd); G=$(cd "$here/../../../.." && pwd)   # GXRuntime
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}; S=${WIN_SYSROOT:-$HOME/projects/native-win/sysroot}; V=10.0.26100.0
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 1; }
mkdir -p "$OUT/gen"
"$L/llvm-readobj" --coff-exports "$REAL" | awk '$1=="Name:"{print $2}' | sort > "$OUT/gen/names.txt"
[ -s "$OUT/gen/names.txt" ] || { echo "no exports read from $REAL"; exit 1; }
sed 's/.*/X(&)/' "$OUT/gen/names.txt" > "$OUT/gen/exports.inc"
OWN="aurora_present_start aurora_present_list_put aurora_present_frame aurora_present_settings aurora_present_motion_blur aurora_present_per_pixel_lighting aurora_present_picture_shape aurora_present_stop"
for n in $OWN; do grep -qx "$n" "$OUT/gen/names.txt" || { echo "$REAL has no $n"; exit 1; }; done
# THE RECORDER'S EXPORTS (fzr9-trace2): every aurora_present_rec_* export of REAL, recorded by ONE rule from its prototype in
# these headers (genrec.py); the build FAILS when one cannot be (no prototype, a parameter the rule cannot size)
F=$G/graphics/aurora/lib/fzr
python3 "$here/genrec.py" "$OUT/gen/names.txt" "$OUT/gen" "$F"/*.hpp "$G"/include/gxruntime/*.h || { echo "the recorder's exports cannot all be recorded"; exit 1; }
{ echo "/* made by build.sh from $(basename "$REAL")'s export table: every export the proxy does not look at, forwarded */"
  echo "extern void* aurora_trace_real[];"
  i=0; while read -r n; do
    case " $OWN $(tr '\n' ' ' < "$OUT/gen/rec_names.txt") " in *" $n "*) ;; *) echo "__declspec(dllexport) __attribute__((naked)) void $n(void) { __asm__(\"jmpq *aurora_trace_real+$((i*8))(%rip)\"); }";; esac
    i=$((i+1)); done < "$OUT/gen/names.txt"; } > "$OUT/gen/stubs.c"
INC="/imsvc$S/vc/include /imsvc$S/sdk/Include/$V/ucrt /imsvc$S/sdk/Include/$V/um /imsvc$S/sdk/Include/$V/shared"
LIB="/libpath:$S/vc/lib/x64 /libpath:$S/sdk/Lib/$V/ucrt/x64 /libpath:$S/sdk/Lib/$V/um/x64"
C="$L/clang-cl --target=x86_64-pc-windows-msvc -fuse-ld=lld /nologo /O2 /MT /W3 -D_CRT_SECURE_NO_WARNINGS $INC /I$G/include /I$F /I$OUT/gen"
cd "$OUT"
$C /LD "$here/aurora_trace.c" gen/stubs.c /Fo:gen/ /Fe:aurora-trace.dll /link $LIB /noimplib
$C "$here/tracereplay.c" /Fo:gen/ /Fe:tracereplay.exe /link $LIB
n=$(wc -l < gen/names.txt); e=$("$L/llvm-readobj" --coff-exports aurora-trace.dll | grep -c 'Name:')
echo "aurora-trace.dll: $e exports of the real DLL's $n; $(sha256sum "$REAL" | cut -c1-16) $REAL"
[ "$e" = "$n" ] || { echo "the proxy's exports are not the real DLL's"; exit 1; }
# THE COVERAGE CHECK: every aurora_present_rec_* the DLL exports is one of the proxy's recording wrappers, none a jump stub
r=$(grep -c '^aurora_present_rec_' gen/names.txt); w=$(grep -c . gen/rec_names.txt); s=$(grep -c 'void aurora_present_rec_' gen/stubs.c || true)
echo "the recorder's exports: $r in the DLL, $w recorded by the rule, $s forwarded unrecorded"
[ "$r" = "$w" ] && [ "$s" = 0 ] || { echo "the proxy does not record every aurora_present_rec_* export"; exit 1; }
sha256sum "$REAL" | cut -c1-64 > REAL_SHA256
ls -la aurora-trace.dll tracereplay.exe
