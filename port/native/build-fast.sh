#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build-fast.sh linux|win|both|linux-arm64|android-arm64 [--to DIR]: the native program, built incrementally
# (tools/fastbuild.py says how).
#   linux  OUT/linux/piconet-native        (the same program as app/gen_tree.sh + sim/build.sh + app/build.sh)
#   linux-arm64    OUT/linux-arm64/piconet-native (AArch64 Linux; ARM64_SYSROOT; L-ARM.5, fastbuild.py ARM_TARGETS)
#   android-arm64  OUT/android-arm64/libmain.so   (the library port/android's APK loads; ANDROID_NDK_HOME)
#   win    OUT/win/piconet-native.exe/.pdb (the same as gen_tree.sh + sim/build.sh's x86-64-v3-win + app/build-win.sh)
#   both   one tree, both programs
#   --to DIR  also copy the program into DIR, a new folder (a build to run or hand on stays as it was built)
# OUT is FASTBUILD_OUT, else one folder per worktree beside it: `fastbuild` for a worktree named runner (~/projects/X/
# fastbuild for ~/projects/X/runner, the house layout), else fastbuild-NAME for a worktree named NAME (~/projects/
# fastbuild-a2c for ~/projects/a2c): until 2026-11-19 every worktree straight under ~/projects shared ~/projects/
# fastbuild, so one agent's build could overwrite another's (two builds of one OUT wait for each other, OUT/.lock, but
# the second builds its own tree over the first's). The tree is OUT/gen/tree, regenerated only when an input of it
# changed and then only the files whose text changed are written; ninja then rebuilds what those files and the edited
# sources reach.
# Environment as the old scripts': DECOMP, SPLIT, LLVM_BIN, SDL_INC, SDL3_DIR, PORTABLE_CACHE (the AST
# pass's cache; default the shared cache's), JOBS (16). Run under the house locks like any compile:
#   flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/build-fast.sh linux
# The shared build cache (README.md "The shared build cache"): every worktree's builds share the generator's results
# and the compiles' outputs by their inputs' content, in BUILDCACHE_DIR (~/projects/build-cache), capped at
# BUILDCACHE_CAP_GB (60), oldest out first. BUILD_SHARED_CACHE=0: this build folder's own caches only.
# Each build says its hits and misses (OUT/cache-log.txt has them by output). The cache's size is never walked in a
# build: tools/cache-evict.py estimates it from the misses and starts a walk on the side only when it is over the
# cap (BUILD_CACHE_EVICT=0: never from this build; land.sh's builds).
# The build queue: the generator and ninja run one build at a time (BUILD_QUEUE_LOCK, default
# ~/projects/mode-notes/build-queue.lock, exclusive), so builds finish one after another at full speed instead of
# side by side at a fraction of it. BUILD_QUEUE=0: no queue.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
runner=$(cd "$here/../.." && pwd)
target=${1:?linux|win|both|linux-arm64|android-arm64}; shift
TO=
while [ $# -gt 0 ]; do
  case $1 in --to) TO=${2:?--to DIR}; shift 2;; *) echo "build-fast: unknown argument $1"; exit 2;; esac
done
case $target in linux|win|both|linux-arm64|android-arm64) ;; *) echo "build-fast: linux, win, both, linux-arm64 or android-arm64"; exit 2;; esac
[ -z "$TO" ] || [ ! -e "$TO" ] || { echo "build-fast: $TO exists (never reuse a build name)"; exit 1; }
wt=$(basename "$runner")
OUT=${FASTBUILD_OUT:-$(dirname "$runner")/fastbuild$([ "$wt" = runner ] || echo "-$wt")}
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
NINJA=${NINJA:-$(command -v ninja || echo "$HOME/.local/bin/ninja")}
[ -x "$NINJA" ] || { echo "build-fast: no ninja ($NINJA)"; exit 1; }
exec 9> "$OUT/.lock"
flock -x 9
now() { date +%s.%N; }
secs() { python3 -c "print('%.1f' % ($2 - $1))"; }
if [ "${BUILD_SHARED_CACHE:-1}" != 0 ]; then
  export BUILDCACHE_DIR=${BUILDCACHE_DIR:-$HOME/projects/build-cache}
  mkdir -p "$BUILDCACHE_DIR"
  # the tools' key: every compile's key holds it (the LLVM's files by size and time, the scripts the compiles run)
  BUILDCACHE_TOOLKEY=$(python3 -I "$here/tools/buildcache.py" toolkey \
    "${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}" "$here/tools/winabi.py" "$here/sim/mklink.py")
  export BUILDCACHE_TOOLKEY
  export BUILDCACHE_LOG=$OUT/cache-log.txt     # (buildcache.py run: "hit OUT" or "miss OUT" for each step)
  : > "$BUILDCACHE_LOG"
fi
if [ "${BUILD_QUEUE:-1}" != 0 ]; then
  qlock=${BUILD_QUEUE_LOCK:-$HOME/projects/mode-notes/build-queue.lock}   # one build at a time on this machine
  mkdir -p "$(dirname "$qlock")"
  exec 8> "$qlock"
  tq=$(now)
  flock -x -n 8 || { echo "build-fast: waiting in the build queue (another build is compiling)"; flock -x 8; }
  echo "build-fast: build queue: waited $(secs $tq $(now)) s"
fi
t0=$(now)
python3 -I "$here/tools/fastbuild.py" gen "$OUT/gen"
# every switch's case labels against retail's jump tables (tools/jtcheck.py --gate): natively the C's labels are
# the dispatch, and matching never checks them (a matching unit may link retail's own table). Once per tree (the
# generator's stamp); JTCHECK=0 skips it for one build.
if [ "${JTCHECK:-1}" != 0 ] && [ "$(cat "$OUT/gen/jtcheck.ok" 2>/dev/null)" != "$(cat "$OUT/gen/stamp")" ]; then
  python3 -I "$here/tools/jtcheck.py" "$OUT/gen/tree" --gate > "$OUT/gen/jtcheck.txt" 2>&1 \
    || { grep -v '^    ' "$OUT/gen/jtcheck.txt" | tail -20; echo "build-fast: jump tables differ from retail's (log $OUT/gen/jtcheck.txt)"; exit 1; }
  tail -1 "$OUT/gen/jtcheck.txt"
  cp "$OUT/gen/stamp" "$OUT/gen/jtcheck.ok"
fi
# the lobby's words and clocks have one source (tools/lobbywords.py --gate, menu/menu_lobby_words.h): a lobby screen
# that writes a term, a clock or a face rule of its own stops the build. Every build (a few files read, ~50 ms)
lw=$(python3 -I "$here/tools/lobbywords.py" --gate) \
  || { echo "$lw" | tail -20; echo "build-fast: a lobby screen goes around the record (menu/menu_lobby_words.h)"; exit 1; }
echo "$lw" | tail -1
t1=$(now)
for t in linux win linux-arm64 android-arm64; do
  [ "$target" = both ] && [ $t != linux ] && [ $t != win ] && continue
  [ "$target" = both ] || [ "$target" = $t ] || continue
  ts=$(now)
  if [ $t = win ]; then
    . "$here/tools/win-toolchain.sh"
    export WIN_T WIN_TREE_T WIN_INC WIN_LIBPATH
  fi
  python3 -I "$here/tools/fastbuild.py" ninja $t "$OUT/$t" "$OUT/gen/tree" > /dev/null
  NINJA_STATUS="[%f/%t] " "$NINJA" -f "$OUT/$t/build.ninja" -j "${JOBS:-16}" > "$OUT/$t/ninja.txt" 2>&1 \
    || { grep -v '^\[' "$OUT/$t/ninja.txt" | head -60; echo "build-fast: $t failed (log $OUT/$t/ninja.txt)"; exit 1; }
  steps=$(grep -c '^\[' "$OUT/$t/ninja.txt" || true)
  failed=$(wc -l < "$OUT/$t/tree-failed.tsv")
  exe=$OUT/$t/piconet-native; [ $t = win ] && exe=$exe.exe
  if [ $t = android-arm64 ]; then cp -p "$exe" "$OUT/$t/libmain.so"; exe=$OUT/$t/libmain.so; fi
  echo "build-fast: $t: $steps steps in $(python3 -c "print('%.1f' % ($(now) - $ts))") s, $failed tree units did not compile; $exe"
  if [ -n "$TO" ]; then
    d=$TO; [ "$target" = both ] && d=$TO/$t
    mkdir -p "$d"; cp -p "$exe" "$d/"; [ $t = win ] && cp -p "$OUT/win/piconet-native.pdb" "$d/"
    echo "build-fast: copied to $d"
  fi
done
echo "build-fast: generator $(secs $t0 $t1) s, total $(secs $t0 $(now)) s"
if [ "${BUILD_QUEUE:-1}" != 0 ]; then exec 8>&-; fi
# the cache: this build's hits and misses, and its size (cache-evict.py: no walk here; one on the side, waited for by
# nothing, only when the estimate is over the cap)
if [ "${BUILD_SHARED_CACHE:-1}" != 0 ]; then
  hits=$(grep -c '^hit ' "$BUILDCACHE_LOG" || true); misses=$(grep -c '^miss ' "$BUILDCACHE_LOG" || true)
  echo "build-fast: cache: $hits hits, $misses misses"
  nowalk=; [ "${BUILD_CACHE_EVICT:-1}" != 0 ] || nowalk=--no-walk
  python3 -I "$here/tools/cache-evict.py" after-build "$misses" $nowalk || true
fi
