#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# testgame.sh: a test game staged, slotted and started the way wincheck.sh does it (testgame-lib.sh, shared), for the
# driver's client (port/native/driver/piconet_driver/start.py; handbook/driver.md). Two steps, so the client can hold the
# game's process by its exact PID:
#
#   testgame.sh stage DIR [EXE|BUILD] [--aurora DLL|DIR] [--cache AURDIR] [--cold]
#       DIR (new; it must not exist) gets the program (+ .pdb), the runtime of the program's own folder when it holds the
#       DLLs (a stage: its own renderer, never another build's), else of menu-dev's newest build (RT= or --aurora over it),
#       the seeds and the menu's fonts beside the program (a player's install: the build's fonts/, else the land
#       inputs'); AURDIR a throwaway copy of the warm Aurora cache when the DLLs are the warm build's (--cold: none).
#       Default EXE: menu-dev's newest complete build (read only). Says what it staged on stdout, one "word value" line
#       each: program, sha256, runtime, seed, blobs, fzr (fzr's lists beside the program), fonts, cache.
#   testgame.sh cache PROG AURDIR [--cold]
#       A throwaway copy of the warm Aurora cache into AURDIR for a game of the program staged in PROG (the driver stages
#       the program once per run and gives each game its own cache copy in its own sandbox).
#   testgame.sh run DIR [VAR=VALUE | VAR ...] -- [program words]
#       (a bare VAR: passed on from this environment, as a key must be, never on a command line.) The owner check (slots only), a game slot (WINCHECK_SLOTS / _OWNER, TESTGAME_WAIT_MIN minutes at most, default
#       10), the run gate and the house locks, then EXECS DIR/piconet-native.exe hidden and muted (testgame-lib.sh
#       TG_ENV) with the VARs through WSLENV, stdin closed: this process becomes the game's interop process, so its PID
#       is the game's on this side, and the slot and the locks are held exactly as long as the game runs.
#   testgame.sh run-linux XWRAP DIR [VAR=VALUE ...] -- PROGRAM [program words]
#       The same slot and locks, then execs the program under XWRAP (the rootless Xvfb wrapper, xwrap91.sh: its own X
#       display, so the window is shown to nobody) with SDL_AUDIODRIVER=dummy, SDL_JOYSTICK_HIDAPI_GAMECUBE=0 and the
#       VARs, in DIR.
# Messages go to stderr as "testgame: ...". Exit 1 before the exec: nothing was started.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
OWNER_SH=${OWNER_SH:-$here/owner.sh}
. "$here/land-lib.sh"
. "$here/testgame-lib.sh"
WAIT_MIN=${TESTGAME_WAIT_MIN:-10}
RT_GIVEN=${RT:-}   # (the caller's RT, before tg_defaults fills it with menu-dev's: stage's own-folder rule below)
tg_defaults
FONTS=${FONTS:-$LAND_INPUTS/fonts}
fail() { tg_say "$*"; exit 1; }

cmd=${1:-}; shift || true
case $cmd in
stage)
  D=${1:?testgame.sh stage DIR [EXE|BUILD] [--aurora X] [--cache AURDIR] [--cold]}; shift
  SRC= AUR= CACHE= COLD=0
  while [ $# -gt 0 ]; do
    case $1 in
      --aurora) AUR=${2:?}; shift 2;;
      --cache) CACHE=${2:?}; shift 2;;
      --cold) COLD=1; shift;;
      -*) fail "stage: unknown option $1";;
      *) [ -z "$SRC" ] || fail "stage: one program"; SRC=$1; shift;;
    esac
  done
  SRC=${SRC:-$MD}
  [ -n "$SRC" ] || fail "no program given and menu-dev has no complete build"
  if [ -f "$SRC" ]; then EXE=$SRC
  elif [ -f "$SRC/piconet-native.exe" ]; then EXE=$SRC/piconet-native.exe
  elif [ -f "$SRC/win/piconet-native.exe" ]; then EXE=$SRC/win/piconet-native.exe
  else fail "no piconet-native.exe at $SRC, $SRC/ or $SRC/win/"; fi
  EXE=$(cd "$(dirname "$EXE")" && pwd)/$(basename "$EXE")
  # THE PROGRAM's OWN RENDERER (rel-tools, 2026-11-29): a program whose folder holds its DLLs (a release's stage, a
  # landing's build folder) is tested with THEM, never with another build's: that folder is the runtime unless the
  # caller named one (RT=); a folder with aurora-present.dll alone gives it as --aurora would. A program alone in its
  # folder (build-fast.sh's output) takes menu-dev's newest runtime as before.
  ED=$(dirname "$EXE")
  if [ -z "$RT_GIVEN" ] && has_dlls "$ED"; then RT=$ED
  elif [ -z "$RT_GIVEN" ] && [ -z "$AUR" ] && [ -f "$ED/aurora-present.dll" ]; then AUR=$ED/aurora-present.dll; fi
  [ ! -e "$D" ] && [ ! -L "$D" ] || fail "$D exists (a run folder is always new)"
  mkdir -p "$D" || fail "cannot make $D"
  tg_stage "$D" "$EXE" "$AUR" || exit 1
  fonts=$(dirname "$EXE")/fonts; [ -d "$fonts" ] || fonts=$FONTS
  mkdir -p "$D/fonts" && cp -rp "$fonts/." "$D/fonts/" || fail "copy the fonts from $fonts"
  cache=none
  if [ -n "$CACHE" ]; then cache=cold; [ $COLD = 1 ] || tg_warm "$D" "$CACHE"; fi
  echo "program $EXE"
  echo "sha256 $(sha256sum "$EXE" | cut -c1-16)"
  echo "runtime ${AUR:-$RT}"
  echo "fzr ${fzrfrom:-none}"
  echo "fonts $fonts"
  echo "cache $cache"
  ;;
copy)
  # testgame.sh copy SRC DST: a folder on a Windows drive copied by Windows (tg_wincopy) into DST (new); exit 1: not
  # copied (the caller copies another way)
  S=${1:?testgame.sh copy SRC DST}; T=${2:?testgame.sh copy SRC DST}
  [ -d "$S" ] && [ ! -e "$T" ] || fail "copy: $S must be a folder and $T must not exist"
  mkdir -p "$T" && tg_wincopy "$S" "$T" || fail "copy: robocopy could not copy $S"
  ;;
cache)
  # testgame.sh cache PROG AURDIR [--cold]: a throwaway copy of the warm Aurora cache into AURDIR (new) when PROG's
  # DLLs (a folder staged by `stage`) are the warm build's; says "cache warm (...)" or "cache cold" on stdout
  P=${1:?testgame.sh cache PROG AURDIR [--cold]}; A=${2:?testgame.sh cache PROG AURDIR [--cold]}
  [ -f "$P/piconet-native.exe" ] || fail "cache: no staged program in $P"
  [ ! -e "$A" ] || fail "cache: $A exists (a cache copy is always new)"
  cache=cold
  [ "${3:-}" = --cold ] || tg_warm "$P" "$A"
  echo "cache $cache"
  ;;
run|run-linux)
  XW=
  if [ "$cmd" = run-linux ]; then XW=${1:?run-linux XWRAP DIR ...}; shift; [ -x "$XW" ] || fail "no wrapper $XW"; fi
  D=${1:?testgame.sh run DIR [VAR=VALUE ...] -- [program words]}; shift
  [ -d "$D" ] || fail "no run folder $D"
  VARS=() NAMES=
  while [ $# -gt 0 ] && [ "$1" != -- ]; do
    case $1 in
      [A-Za-z_]*=*) VARS+=("$1"); NAMES+=:${1%%=*};;
      [A-Za-z_]*) case $1 in *[!A-Za-z0-9_]*) fail "run: VAR=VALUE or VAR before --, not $1";; esac
                  [ -n "${!1+x}" ] || fail "run: $1 is named but not in the environment"; NAMES+=:$1;;   # (a secret: never on a command line)
      *) fail "run: VAR=VALUE or VAR before --, not $1";;
    esac; shift
  done
  [ "${1:-}" = -- ] && shift
  tg_owner || exit 1
  tg_wait_slot || exit 1
  t_gate=$(date +%s)
  tg_hold_locks || exit 1
  tg_say "the run gate and the house locks taken in $(( $(date +%s) - t_gate )) s"
  cd "$D" || exit 1
  if [ -z "$XW" ]; then
    exec env "${TG_ENV[@]}" "${VARS[@]}" WSLENV="$TG_WSLENV$NAMES" ./piconet-native.exe "$@" < /dev/null
  fi
  P=${1:?run-linux: the program}; shift
  # (no RECOMP_NO_SHOW: the window is shown inside XW's own X display, seen by nobody, as a player's is; the pointer,
  # keys and typing need it. SDL_AUDIODRIVER=dummy and the adapter's guard as every test game)
  # (XWRAP_* are the wrapper's own; every other VAR is set inside it, for the program only: the wrapper finds its sysroot
  # by the real HOME)
  WV=() PV=()
  for v in "${VARS[@]}"; do case $v in XWRAP_*) WV+=("$v");; *) PV+=("$v");; esac; done
  exec env -u PULSE_SERVER "${WV[@]}" "$XW" env SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0 "${PV[@]}" "$P" "$@" < /dev/null
  ;;
*) fail "testgame.sh stage DIR [EXE] [--aurora X] [--cache AURDIR] [--cold] | run DIR [VAR=VALUE ...] -- [words] | run-linux XWRAP DIR ...";;
esac
