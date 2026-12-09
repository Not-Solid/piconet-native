#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# release-stage.sh: THE ONE WAY a release's files are made, and the check that a folder holds them (release.sh's rule:
# the program, the renderer and the seed of a release are the released commit's; a runtime folder gives only the
# third-party libraries). release.sh --build and --linux build run it; handbook/app.md "Updates and the package".
#
#   release-stage.sh build win|linux DIR [--runtime RT]
#       From THIS tree, clean, at its HEAD (refused otherwise): the program (build-fast.sh win|linux --to DIR, under the
#       house locks) AND the renderer (render/build-win.sh, or tools/build-aurora-linux.sh, in a build folder of this
#       worktree's own, below), the seed beside it (the tree's port/native/render/backends/aurora/seed/fzr_imm_seed.bin,
#       copied by the renderer's build: checked equal) and the shipped SPIR-V (fzr_spirv.bin, made by the renderer's build
#       after the library: render/tools/fzr_spirv_pack; a "built" line like the rest), then, Windows: the third-party libraries alone from RT (land-lib.sh
#       DLLS without aurora-present.dll: SDL, libpng, zlib, the Visual C++ ones; VC_DLLS by vc_dll; Velopack's library
#       from VELOPACK_DLL_FROM) [RT: menu-dev's newest build, read only]; both: the fonts (LAND_INPUTS). Last, DIR/STAGED_FROM:
#       the commit, and every file's MD5 with where it came from ("built" from the commit, "runtime" from RT).
#       The renderer's build folders (CMake's; incremental): RENDER_BUILD_WIN, RENDER_BUILD_LINUX [beside the worktree:
#       ~/projects/release-render-WT/win/build and .../linux/build]; a folder CMake configured for another tree is refused.
#       Windows' renderer build: render/build-win.sh's -j16 and locks; JOBS for build-fast.sh (16). The protocol's
#       generated headers: PROTOCOL_GENERATED, else this tree's external/protocol, else ~/projects/native-dev/runner's,
#       each only when checked out at the commit's pin (refused otherwise).
#   release-stage.sh check win|linux DIR COMMIT [--pack] [--manifest FILE]
#       Exit 0 when DIR holds the release files of COMMIT, else "REFUSED" lines and exit 3: FILE (default DIR/STAGED_FROM)
#       names COMMIT and the system; the program, the renderer and the seed are "built" lines and DIR's files have their
#       MD5s; every "runtime" line is a third-party library (never the renderer, the seed or the program) and its MD5
#       holds; the program's own build stamp is COMMIT's first 12 with no "+changes"; the seed's bytes are COMMIT's
#       seed (git show). --pack: DIR is a package's files (package.sh's pack/: the program as Piconet.exe; or
#       package-linux.sh's Piconet.AppDir/usr/bin) and FILE the stage's manifest kept beside the package (release.sh:
#       OUT/staged-from-SYSTEM.txt); the symbol files (pdbs, Linux's .debug) are not looked for there.
#       Last, names-scan.py over DIR (its symbol files left out): a file holding the building user's names or home
#       path is REFUSED (handbook/app.md "Private names in shipped files").
#       Linux's stage: the program and the renderer stripped of their debug data, kept whole as NAME.debug beside them.
# Why a manifest and not the renderer's own stamp: aurora-present carries no build stamp (only the program does:
# tools/fastbuild.py build_stamp); the manifest is written by the step that built it, from the clean commit, and every
# later step checks the files against it, so a renderer, seed or program dropped in from another build is refused.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd); native=$(cd "$here/../.." && pwd); repo=$(cd "$native/../.." && pwd)
. "$here/land-lib.sh"
say() { echo "release-stage: $*"; }
die() { echo "release-stage: $*" >&2; exit 1; }
refuse() { echo "release-stage: REFUSED: $*" >&2; exit 3; }
SEED_PATH=port/native/render/backends/aurora/seed/fzr_imm_seed.bin
SEED=fzr_imm_seed.bin
SPV=fzr_spirv.bin   # (gpu-1 piece 5: the shipped SPIR-V, made by the renderer's build beside the library: render/tools/fzr_spirv_pack)
TOLD=fzr_imm_told.bin   # (gpu-2: the seed's told keys, made by the same step: the rule over the records, lib/fzr/imm_seed.hpp)
md5() { md5sum "$1" | cut -d' ' -f1; }
stamp_of() { strings -n 8 "$1" | grep -m1 -oE '\(build [0-9a-f]{12}(\+changes)?, ' | sed 's/^(build //;s/, $//'; }
# the system's files: BUILT (from the commit; the first three are required), THIRD (the runtime's, Windows)
files_of() {   # SYSTEM: sets PROG REND BUILT THIRD
  case $1 in
    win) PROG=piconet-native.exe; REND=aurora-present.dll; BUILT="$PROG $REND $SEED $TOLD $SPV piconet-native.pdb aurora-present.pdb"
         THIRD="$(for f in $DLLS; do [ "$f" = "$REND" ] || echo "$f"; done) $VC_DLLS $VELOPACK_DLL";;
    linux) PROG=piconet-native; REND=libaurora-present.so; BUILT="$PROG $REND $SEED $TOLD $SPV $PROG.debug $REND.debug"; THIRD=;;
    *) die "win or linux, not $1";;
  esac
}
in_list() { local w; for w in $2; do [ "$w" = "$1" ] && return 0; done; return 1; }

cmd=${1:-}; shift || true
case $cmd in
build)
  SYS=${1:?build win|linux DIR}; D=${2:?build win|linux DIR}; shift 2
  RT=
  while [ $# -gt 0 ]; do case $1 in --runtime) RT=${2:?}; shift 2;; *) die "unknown option $1";; esac; done
  files_of "$SYS"
  [ ! -e "$D" ] || die "$D exists (a stage is always a new folder)"
  dirty=$(git -C "$repo" status --porcelain | head -3)
  [ -z "$dirty" ] || refuse "the tree has changes (${dirty%%$'\n'*}): a release's files are one commit's"
  COMMIT=$(git -C "$repo" rev-parse HEAD)
  wt=$(basename "$repo"); RB=$(dirname "$repo")/release-render-$wt/$SYS/build
  [ "$SYS" = win ] && RB=${RENDER_BUILD_WIN:-$RB} || RB=${RENDER_BUILD_LINUX:-$RB}
  if [ -f "$RB/CMakeCache.txt" ]; then   # (an incremental folder: only this tree's renderer)
    home=$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$RB/CMakeCache.txt")
    [ "$home" = "$native/render" ] || refuse "the renderer's build folder $RB was configured for $home, not this tree's $native/render"
  fi
  if [ "$SYS" = win ]; then
    RT=${RT:-$(current_build /mnt/d/FZero/menu-dev)}
    [ -n "$RT" ] && [ -d "$RT" ] || die "no runtime folder (--runtime RT; default menu-dev's newest build)"
    for f in $DLLS; do [ "$f" = "$REND" ] || [ -f "$RT/$f" ] || die "the runtime $RT has no $f"; done
  fi
  # the protocol's generated headers: PROTOCOL_GENERATED when set; else the tree's own external/protocol, else the main
  # checkout's, each only at the commit's pin (0.7.3's first stage took the main checkout's older protocol and failed)
  PROTO=${PROTOCOL_GENERATED:-}
  if [ -z "$PROTO" ]; then
    pin=$(git -C "$repo" ls-tree HEAD external/protocol | awk '{print $3}')
    [ -n "$pin" ] || die "the commit pins no external/protocol"
    for c in "$repo/external/protocol" "$HOME/projects/native-dev/runner/external/protocol"; do
      [ -f "$c/protocol/generated/launch_file.g.h" ] && [ "$(git -C "$c" rev-parse HEAD 2>/dev/null)" = "$pin" ] &&
        { PROTO=$c/protocol/generated; break; }
    done
    [ -n "$PROTO" ] || refuse "no protocol checkout at the commit's pin ${pin:0:8} (this tree's external/protocol and the main checkout's are empty or at another commit: PROTOCOL_GENERATED=the protocol/generated of a checkout at the pin)"
  fi
  say "$SYS stage of ${COMMIT:0:12} into $D: the program (build-fast.sh $SYS), the renderer ($RB)${RT:+, the third-party libraries from $RT}; the protocol $PROTO"
  PROTOCOL_GENERATED=$PROTO \
    flock -s "$LAND_NOTES/game240.lock" flock -s -o "$LAND_NOTES/heavy.lock" "$native/build-fast.sh" "$SYS" --to "$D" ||
    die "the program's build failed"
  [ -f "$D/$PROG" ] || die "the program's build made no $D/$PROG"
  mkdir -p "$RB"
  if [ "$SYS" = win ]; then
    BUILD=$RB BUILD_LOG=$RB/../build-win.log "$native/render/build-win.sh" || die "the renderer's build failed (render/build-win.sh, its log $RB/../build-win.log)"
    out=$RB/aurora-present.dll
  else
    "$here/build-aurora-linux.sh" "$RB" > "$RB/../build-linux.log" 2>&1 || { tail -20 "$RB/../build-linux.log" >&2; die "the renderer's build failed (build-aurora-linux.sh)"; }
    out=$RB/aurora-present.so
  fi
  [ -f "$out" ] && [ -f "$RB/$SEED" ] && [ -f "$RB/$TOLD" ] && [ -f "$RB/$SPV" ] || die "the renderer's build made no $out, $RB/$SEED, $RB/$TOLD or $RB/$SPV"
  cmp -s "$RB/$SEED" "$repo/$SEED_PATH" || die "$RB/$SEED is not the tree's $SEED_PATH"
  [ "$RB/$SPV" -nt "$out" ] || die "$RB/$SPV is older than $out: not made from this build's renderer"
  [ "$RB/$TOLD" -nt "$out" ] || die "$RB/$TOLD is older than $out: not made from this build's renderer"
  cp -p "$out" "$D/$REND" && cp -p "$RB/$SEED" "$D/$SEED" && cp -p "$RB/$TOLD" "$D/$TOLD" && cp -p "$RB/$SPV" "$D/$SPV" || die "copy the renderer"
  [ "$SYS" != win ] || [ ! -f "$RB/aurora-present.pdb" ] || cp -p "$RB/aurora-present.pdb" "$D/" || die "copy the renderer's pdb"
  if [ "$SYS" = linux ]; then
    # Linux ships no debug data, as Windows ships no pdb: the program and the renderer are stripped of it (their code,
    # symbols and unwind tables as built: a crash line's offsets are the same) and kept whole beside them as NAME.debug,
    # which package-linux.sh puts in OUT/symbols, never in the AppImage (addr2line -e NAME.debug reads a crash's
    # addresses). Why: the debug data is where a build's absolute paths live, so a folder no prefix map covers (a
    # library built elsewhere) cannot reach a player through it. handbook/app.md "Private names in shipped files"
    OBJCOPY=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}/llvm-objcopy
    for f in $PROG $REND; do
      cp -p "$D/$f" "$D/$f.debug" && "$OBJCOPY" --strip-debug "$D/$f" || die "strip $f's debug data ($OBJCOPY)"
    done
  fi
  if [ "$SYS" = win ]; then
    for f in $DLLS; do [ "$f" = "$REND" ] || cp -p "$RT/$f" "$D/" || die "copy $f"; done
    for f in $VC_DLLS; do s=$(vc_dll "$RT" "$f"); [ -n "$s" ] || die "no $f"; cp -p "$s" "$D/$f" || die "copy $f"; done
    cp -p "$VELOPACK_DLL_FROM" "$D/$VELOPACK_DLL" || die "copy $VELOPACK_DLL"
  fi
  mkdir -p "$D/fonts" && cp -rp "$LAND_INPUTS/fonts/." "$D/fonts/" || die "copy the fonts"
  {
    echo "release-stage: the release files of commit $COMMIT ($SYS), made $(date '+%Y-%m-%d %H:%M:%S %Z') by port/native/app/tools/release-stage.sh"
    echo "commit $COMMIT"
    echo "system $SYS"
    for f in $BUILT; do [ ! -f "$D/$f" ] || echo "built $(md5 "$D/$f") $f"; done
    for f in $THIRD; do echo "runtime $(md5 "$D/$f") $f"; done
    [ -z "$RT" ] || echo "runtime-from $RT"
  } > "$D/STAGED_FROM"
  say "$D/STAGED_FROM:"; sed 's/^/    /' "$D/STAGED_FROM"
  # a folder made from this stage by hand leaves this PC only through player-folder.sh (no symbols, scanned)
  say "this stage holds the symbol files (they never leave this PC); a folder for someone else: $here/player-folder.sh $D NEW"
  exec "$0" check "$SYS" "$D" "$COMMIT"
  ;;
check)
  SYS=${1:?check win|linux DIR COMMIT}; D=${2:?}; C=${3:?}; shift 3
  PACK=; M=
  while [ $# -gt 0 ]; do case $1 in --pack) PACK=1; shift;; --manifest) M=${2:?}; shift 2;; *) die "unknown option $1";; esac; done
  files_of "$SYS"
  M=${M:-$D/STAGED_FROM}
  C=$(git -C "$repo" rev-parse --verify --quiet "$C^{commit}") || die "no commit $3 here"
  [ -d "$D" ] || refuse "no folder $D"
  [ -f "$M" ] || refuse "$D has no manifest ($M): a release's files are made by release-stage.sh build (release.sh --build), never put together by hand or taken from another build's folder"
  mc=$(sed -n 's/^commit //p' "$M" | head -1); ms=$(sed -n 's/^system //p' "$M" | head -1)
  [ "$mc" = "$C" ] || refuse "$M is the stage of commit ${mc:-none}, not the released ${C:0:12}"
  [ "$ms" = "$SYS" ] || refuse "$M is a ${ms:-?} stage, not $SYS"
  name_in() { if [ -n "$PACK" ] && [ "$1" = piconet-native.exe ]; then echo Piconet.exe; else echo "$1"; fi; }
  bad=0
  for f in $PROG $REND $SEED; do
    grep -q "^built [0-9a-f]\{32\} $f\$" "$M" || refuse "$M names no $f built from the commit"
  done
  while read -r kind sum f; do
    case $kind in built|runtime) ;; *) continue;; esac
    if [ "$kind" = runtime ]; then in_list "$f" "$THIRD" || refuse "$M takes $f from a runtime folder: a runtime gives only the third-party libraries ($(echo $THIRD))"; fi
    case $f in *.pdb|*.debug) [ -z "$PACK" ] || continue;; esac
    g=$D/$(name_in "$f")
    if [ ! -f "$g" ]; then echo "release-stage: REFUSED: $g is not there ($M lists it)" >&2; bad=1
    elif [ "$(md5 "$g")" != "$sum" ]; then echo "release-stage: REFUSED: $g is not the file the stage made ($kind, MD5 $(md5 "$g") where $M says $sum): another build's file was put in its place" >&2; bad=1; fi
  done < "$M"
  [ $bad = 0 ] || exit 3
  st=$(stamp_of "$D/$(name_in "$PROG")")
  [ "$st" = "${C:0:12}" ] || refuse "the program's build stamp is \"${st:-none}\", not ${C:0:12} with no changes"
  [ "$(md5 "$D/$SEED")" = "$(git -C "$repo" show "$C:$SEED_PATH" | md5sum | cut -d' ' -f1)" ] ||
    refuse "$D/$SEED is not the seed of ${C:0:12} ($SEED_PATH)"
  # no file that goes into a package holds the building user's names or home path (names-scan.py: the names from this
  # run's environment, never from the repository; the symbol files, .pdb and .debug, are kept beside a package, never
  # in it, and are left out here). handbook/app.md "Private names in shipped files"
  nscan=$(python3 -I "$here/names-scan.py" --quiet --leave-out-symbols "$D" 2>&1); nrc=$?
  echo "$nscan" | grep -E '^names-scan: (REFUSED|[0-9])' | sed 's/^/    /' >&2
  [ "$nrc" = 0 ] || refuse "$D holds the building user's name or home path (names-scan.py, above: the file and the count; the names are never printed)"
  say "$SYS $([ -n "$PACK" ] && echo package || echo stage) $D: the files of ${C:0:12}: program stamp $st, $REND $(md5 "$D/$REND" | cut -c1-8) and $SEED $(md5 "$D/$SEED" | cut -c1-8) as built from the commit ($(grep -c '^runtime ' "$M") third-party libraries as staged)"
  ;;
*) die "release-stage.sh build win|linux DIR [--runtime RT] | check win|linux DIR COMMIT [--pack] [--manifest FILE]";;
esac
