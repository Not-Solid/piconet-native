# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# testgame-lib.sh: how a test game on Windows is staged, given a game slot, run under the house locks and checked gone.
# Sourced (never run) by wincheck.sh and testgame.sh (the driver's start: port/native/driver, handbook/driver.md), so
# both stage, slot and start a game the same way. Needs land-lib.sh sourced first (current_build, aur_name, vc_dll,
# DLLS, VC_DLLS, VELOPACK_*). Every function says what went wrong on stderr and returns non-zero; none exits.
#
# The caller sets before use (wincheck.sh's names; the defaults are wincheck's):
#   OWNER_SH SLOTDIR SLOTS SLOTS_OWNER WAIT_MIN    (tg_owner, tg_take_slot)
#   RT WARM WARM_AUR                               (tg_stage, tg_warm; tg_defaults sets them from menu-dev's newest build)

tg_say() { echo "${TG_WHO:-testgame}: $*" >&2; }

# tg_defaults: RT, WARM, WARM_AUR, MD from menu-dev's newest complete build (read only), unless already set
tg_defaults() {
  MD=$(current_build /mnt/d/FZero/menu-dev)
  RT=${RT:-${MD:-/mnt/d/FZero/menu-dev}}
  if [ -n "${WARM:-}" ]; then WARM_AUR=$WARM/aur
  elif [ -n "$MD" ]; then WARM=$MD; WARM_AUR=/mnt/d/FZero/menu-dev/$(aur_name "$MD")
  else WARM=/mnt/d/FZero/menu-dev; WARM_AUR=$WARM/aur; fi
  SLOTDIR=${SLOTDIR:-$HOME/projects/mode-notes}
  SLOTS=${SLOTS:-${WINCHECK_SLOTS:-8}} SLOTS_OWNER=${SLOTS_OWNER:-${WINCHECK_SLOTS_OWNER:-3}}
  WAIT_MIN=${WAIT_MIN:-${WINCHECK_WAIT_MIN:-60}}
}

# The hidden, muted start's variables (through WSLENV): what every test game gets, nothing more
TG_ENV=(RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI_GAMECUBE=0)
TG_WSLENV=RECOMP_NO_SHOW:AURORA_HIDDEN_WINDOW:SDL_AUDIODRIVER:SDL_JOYSTICK_HIDAPI_GAMECUBE

# tg_stage D EXE AUR: the program (+ .pdb) and its runtime into the new folder D: RT's DLLs (AUR: a DLL or a folder
# of them over those), the Visual C++ and Velopack libraries as a landing ships them, and the renderer's lists (land-lib.sh
# FZR_LISTS) from EXE's folder, else AUR's, else RT. Sets fzrfrom.
tg_stage() {
  local D=$1 EXE=$2 AUR=$3 f s n d pdb
  cp -p "$EXE" "$D/piconet-native.exe" || { tg_say "copy the program"; return 1; }
  pdb=${EXE%.exe}.pdb; [ ! -f "$pdb" ] || cp -p "$pdb" "$D/piconet-native.pdb"
  for f in $DLLS; do cp -p "$RT/$f" "$D/" || { tg_say "copy $f"; return 1; }; done
  for f in ${VC_DLLS:-}; do s=$(vc_dll "$RT" "$f"); [ -z "$s" ] || cp -p "$s" "$D/$f" || { tg_say "copy $f"; return 1; }; done   # (land-lib.sh: as a landing ships them)
  [ ! -f "${VELOPACK_DLL_FROM:-}" ] || cp -p "$VELOPACK_DLL_FROM" "$D/$VELOPACK_DLL" || { tg_say "copy $VELOPACK_DLL"; return 1; }   # (the same)
  if [ -n "$AUR" ]; then
    if [ -d "$AUR" ]; then n=0; for f in $DLLS; do [ ! -f "$AUR/$f" ] || { cp -p "$AUR/$f" "$D/" && n=$((n+1)); }; done
      [ $n -gt 0 ] || { tg_say "--aurora $AUR: none of the DLLs in it"; return 1; }
    else cp -p "$AUR" "$D/aurora-present.dll" || { tg_say "--aurora $AUR"; return 1; }; fi
  fi
  # the renderer's lists read beside the program (render1-b5c, 2026-11-24; render1-vk25: the immediate forms' seed fzr_imm_seed.bin
  # alone, lib/fzr/imm_seed.cpp, SDL_GetBasePath: the stock lists have no reader), each from the program's own folder (trymake.sh
  # puts it there), else AUR's folder, else RT; a file found nowhere is left out (said in fzrfrom)
  fzrfrom=
  for f in $FZR_LISTS; do s=
    for d in "$(dirname "$EXE")" "${AUR:-}" "$RT"; do [ -n "$d" ] && [ -d "$d" ] && [ -f "$d/$f" ] && { s=$d/$f; break; }; done
    if [ -n "$s" ]; then cp -p "$s" "$D/$f" || { tg_say "copy $f"; return 1; }; fzrfrom="$fzrfrom $s"; else fzrfrom="$fzrfrom $f:none"; fi
  done
  fzrfrom=${fzrfrom# }
  return 0
}

# tg_warm D AURDIR: a throwaway copy of the warm Aurora cache (WARM_AUR) into AURDIR when the run's DLLs (in D) are the
# warm build's; sets cache ("cold" or "warm (a copy of ...)")
tg_warm() {
  cache=cold
  if [ -d "$WARM_AUR" ] && cmp -s "$WARM/aurora-present.dll" "$1/aurora-present.dll"; then
    mkdir -p "$2" || return 0
    if tg_wincopy "$WARM_AUR" "$2"; then cache="warm (a copy of $WARM_AUR, by robocopy)"
    else cp -rp "$WARM_AUR/." "$2/" && cache="warm (a copy of $WARM_AUR)"; fi
  fi
  return 0
}

# tg_wincopy SRC DST: a folder on a Windows drive copied by Windows itself (robocopy, junctions and links left out,
# no retries): 0.4 s for the 510 MB warm cache where cp through WSL's file system takes 7 s. Non-zero (nothing to trust
# in DST): the caller copies with cp.
tg_wincopy() {
  local ws wd rc
  case $1$2 in /mnt/[a-z]/*/mnt/[a-z]/*) ;; *) return 1;; esac
  command -v robocopy.exe >/dev/null 2>&1 || return 1
  ws=$(wslpath -w "$1") && wd=$(wslpath -w "$2") || return 1
  (cd /mnt/c && robocopy.exe "$ws" "$wd" /E /XJ /SL /COPY:DT /R:0 /W:0 /NJH /NJS /NFL /NDL /NP >/dev/null 2>&1); rc=$?
  [ $rc -lt 8 ]   # (robocopy: 0-7 copied or nothing to copy, 8 and up a failure)
}

# tg_owner: asks owner.sh whether the owner plays (never a stop: it only picks the number of game slots). A check that
# could not be made is asked again every 2 min, WAIT_MIN minutes at most. Sets nslots, slotwhy.
tg_owner() {
  local t0 o rc
  t0=$(date +%s)
  while o=$(bash "$OWNER_SH" 2>&1); rc=$?; [ $rc -ne 0 ]; do
    [ $(( $(date +%s) - t0 )) -lt $(( WAIT_MIN * 60 )) ] || { tg_say "gave up after $WAIT_MIN min: ${o:-owner.sh $rc}"; return 1; }
    tg_say "waiting (${o:-owner.sh $rc}); again in 2 min"; sleep 120
  done
  nslots=$SLOTS slotwhy=
  case $o in *"the owner's game runs"*)   # (owner.sh's note: never a stop, only fewer slots)
    [ "$SLOTS_OWNER" -ge "$SLOTS" ] || nslots=$SLOTS_OWNER; slotwhy=", the owner plays";; esac
  return 0
}

# tg_take_slot: the first free slot of 1..SLOTS, kept (fd SFD) only while fewer than nslots are held. 0 taken, 1 none
# (busy: how many are held), 2 a slot file cannot be opened. A probe of a held slot is flock -n on it alone.
tg_take_slot() {
  local i f fd
  SLOT= busy=0
  for i in $(seq 1 "$SLOTS"); do
    f=$SLOTDIR/game-slot-$i.lock
    if [ -z "$SLOT" ]; then
      exec {fd}>> "$f" || return 2
      if flock -n "$fd"; then SLOT=$i SFD=$fd; continue; fi
      exec {fd}>&-
    elif flock -n "$f" true; then continue; fi
    busy=$((busy + 1))
  done
  [ -n "$SLOT" ] && [ $busy -lt "$nslots" ] && return 0
  [ -z "$SLOT" ] || { exec {SFD}>&-; SLOT=; }
  return 1
}

# tg_wait_slot: tg_take_slot again every 5 s, WAIT_MIN minutes at most, saying so every 2 min; then says the slot
tg_wait_slot() {
  local t2 told=0 r
  t2=$(date +%s)
  while tg_take_slot; r=$?; [ $r -ne 0 ]; do
    [ $r -eq 1 ] || { tg_say "cannot open the slot files in $SLOTDIR"; return 1; }
    [ $(( $(date +%s) - t2 )) -lt $(( WAIT_MIN * 60 )) ] || { tg_say "gave up after $WAIT_MIN min: no game slot ($busy of $nslots in use$slotwhy)"; return 1; }
    [ $(( $(date +%s) - told )) -lt 120 ] || { tg_say "waiting for a game slot: $busy of $nslots in use$slotwhy; tried again every 5 s"; told=$(date +%s); }
    sleep 5
  done
  tg_say "game slot $SLOT ($((busy + 1)) of $nslots in use$slotwhy)"
}

# tg_hold_locks: the run gate (a publish's start check takes check-gate.lock and game-runs.lock alone, so no test game
# shares the GPU with it: wait at the gate while a check waits or runs, then run beside other test runs with
# game-runs.lock shared), then the house locks shared. Held on fds (TG_LOCK_FDS) until tg_release_locks, inherited by
# a program the caller execs.
tg_hold_locks() {
  local f fd
  if ! flock -n -s "$SLOTDIR/check-gate.lock" true; then
    tg_say "waiting at the run gate ($SLOTDIR/check-gate.lock): a landing's start check runs; test games wait for it"
    flock -s "$SLOTDIR/check-gate.lock" true || { tg_say "cannot take $SLOTDIR/check-gate.lock"; return 1; }
  fi
  TG_LOCK_FDS=()
  for f in game-runs.lock game240.lock heavy.lock; do
    exec {fd}>> "$SLOTDIR/$f" || { tg_say "cannot open $SLOTDIR/$f"; return 1; }
    flock -s "$fd" || { tg_say "cannot take $SLOTDIR/$f"; return 1; }
    TG_LOCK_FDS+=("$fd")
  done
}
tg_release_locks() { local fd; for fd in "${TG_LOCK_FDS[@]}"; do exec {fd}>&-; done; TG_LOCK_FDS=(); }

# tg_left DW: "PID PATH" of each piconet-native.exe started from the Windows folder DW (its crash-dump writer left out);
# read-only process query
tg_left() {
  timeout 60 powershell.exe -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name='piconet-native.exe'\" | Where-Object { \$_.CommandLine -notlike '*--crash-dump*' } | ForEach-Object { \"\$(\$_.ProcessId) \$(\$_.ExecutablePath)\" }" 2>/dev/null \
    | tr -d '\r' | grep -i -F " $1\\piconet-native.exe" || true
}

# tg_end_left DW: a program from DW still running (it outlived the interop) is stopped by its exact PID
tg_end_left() {
  local left pid
  left=$(tg_left "$1")
  [ -n "$left" ] || return 0
  pid=${left%% *}; tg_say "the program still runs after the cap ($left): stopping PID $pid"
  powershell.exe -NoProfile -Command "Stop-Process -Id $pid" 2>/dev/null; sleep 3
}
