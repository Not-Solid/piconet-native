# land-lib.sh: what land.sh, start-check.sh, exact-gate.sh and wincheck.sh share (sourced, never run).
#   say/die, the house locks, the owner's game (owner.sh + the programs running from one folder), a stop by exact PID,
#   safe_rmdir: the only way these scripts remove a folder (one of a fixed list of throwaway folders, never a glob),
#   and the builds layout of the owner's folder (below).
#
# The builds layout (2026-11-17, native/buildsdir): D:\FZero\menu-dev is a ROOT, not a program folder.
#   ROOT\Start Piconet menu demo.cmd   the owner's start file: opens the newest complete build
#   ROOT\builds\TIME-COMMIT\           one landing each: the program, the DLLs, the pdbs, fonts\, bundle\, race.win, the
#                                      seeds, RUNTIME.txt, run.cmd (its start line), aur-name.txt (the Aurora cache it
#                                      uses) and `complete`, written last. Never changed once made: a landing never
#                                      touches the files of a running game, so it never waits for one.
#   ROOT\data\, menu-tune.txt, last-run.txt   the owner's files, ONE copy for every build (run.cmd names them by
#                                      their full paths); never moved, renamed or deleted by any script.
#   ROOT\aur\, ROOT\aur-TIME-COMMIT\   Aurora's caches, one for each Aurora runtime: builds with the same Aurora share
#                                      one (a warm start after every landing); a landing with another Aurora brings a
#                                      new one, warmed by its start check, and the old one goes with its last build.
#   ROOT\READ-ME.txt, CHANGES.txt      current at the top.
#   ROOT\*.dll, initial_*.db, RUNTIME.txt   (for now) the newest build's runtime again, kept current by land.sh for
#                                      worktrees whose tools predate this layout (wincheck.sh's RT default). Nothing
#                                      runs from them; once they are removed land.sh makes no new ones.
# A flat folder (the program beside the start file, as before 2026-11-17) is still read: current_build answers ROOT.
LAND_NOTES=$HOME/projects/mode-notes
LAND_HOME=$LAND_NOTES/land                       # inputs/ (race.win, fonts, bundle, replays), refs/, logs/
LAND_INPUTS=$LAND_HOME/inputs
LOCKS=(flock -s "$LAND_NOTES/game240.lock" flock -s -o "$LAND_NOTES/heavy.lock")
# the landing's own build queue (build-fast.sh's BUILD_QUEUE_LOCK, set by land.sh for its build alone): landings go
# one at a time, so it has one user and a landing never stands in the agents' build line (build-queue.lock)
LAND_BUILD_QUEUE=$LAND_NOTES/land-build-queue.lock
DLLS="aurora-present.dll SDL3.dll VCRUNTIME140.dll VCRUNTIME140_1.dll
      MSVCP140.dll MSVCP140_ATOMIC_WAIT.dll libpng16.dll zlib1.dll"
# (render1-vk25) THE RENDERER's LISTS: what aurora-present reads beside the program (SDL_GetBasePath): the immediate forms' seed
# (lib/fzr/imm_seed.cpp; its start tells every key ahead, the cover holds until they are made). The renderer's build puts it
# beside the library (port/native/render/CMakeLists.txt, from backends/aurora/seed); a landing ships the one of the commit it
# builds (land.sh 2b), a package or a release the runtime's. Without it every immediate form is made in play.
FZR_LISTS="fzr_imm_seed.bin"
# The Visual C++ runtime's libraries a shipped DLL imports beyond the four in DLLS (aurora-present.dll: MSVCP140_2.dll).
# Shipped beside the program like those four (main, 2026-11-17: a 0.6.x launcher that updates itself runs no Setup, so
# the installer's prerequisite never reaches that player). Their source is Microsoft's redistributable folder of the
# build tools on this PC, the folder the four came from (their bytes equal its files', checked 2026-11-17), never
# System32. A landing takes each from the runtime folder when it has it, else from VC_REDIST (vc_dll), so no runtime
# folder made before has to carry it; a test's run folder gets it the same way (wincheck.sh).
# tools/imports-check.sh fails a folder whose files import a Visual C++ runtime library that is not in it.
VC_DLLS="MSVCP140_2.dll"
VC_REDIST=${VC_REDIST:-/mnt/c/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/VC/Redist/MSVC/14.51.36231/x64/Microsoft.VC145.CRT}
# vc_dll DIR NAME: the file to ship as NAME: DIR's, else the redistributable folder's (its names are lower-case);
# nothing when neither has it
vc_dll() {
  local low; low=$(tr 'A-Z' 'a-z' <<< "$2")
  if [ -f "$1/$2" ]; then echo "$1/$2"; elif [ -f "$VC_REDIST/$low" ]; then echo "$VC_REDIST/$low"; fi
}
# Velopack's C library (the program's updates: net/net_update.cpp), shipped beside the program as VELOPACK_DLL, the
# name the program's import table has for it (a delay-loaded import: a folder without it runs, its updates off). Its
# one source is the release as downloaded, the folder the build compiles and links against (tools/fastbuild.py
# VELOPACK_LIBC; ~/projects/velopack-libc/README.md: where it came from and its SHA-256), never a runtime folder or an
# earlier build: the program and its library are always of one version.
VELOPACK_LIBC=${VELOPACK_LIBC:-$HOME/projects/velopack-libc/1.2.161}
VELOPACK_DLL=velopack_libc.dll
VELOPACK_DLL_FROM=$VELOPACK_LIBC/lib/velopack_libc_win_x64_msvc.dll
OWNER_SH=${OWNER_SH:-$(dirname "${BASH_SOURCE[0]}")/owner.sh}
BUILD_NAME_RE='[0-9]{8}-[0-9]{6}-[0-9a-f]{8}'      # a build folder's name: its landing's time and commit
RT_STAMPED="aurora-present.dll"   # (app_prepgfx.c's stamp)

say() { echo "${LAND_WHO:-land}: $*"; }
die() { say "$*"; exit 1; }

has_dlls() { local f; for f in $DLLS; do [ -f "$1/$f" ] || return 1; done; }

# (render1-b5m6, decision 20; render1/land-changes.md STEP 2) THE IMMEDIATE FORMS' SEED: a form the packet route met that the
# shipped fzr_imm_seed.bin lacks is a COUNTED FAILURE, never a warning (the uber stand-in draws it, but making its pipeline in
# play is the stall the seed closed; nothing learns forms on a player's PC). seed_rule LOG: 0 when LOG has the renderer's
# "[fzr-imm] immediate forms not in the seed: N" line (lib/fzr/imm_seed.cpp finish) and every one says N = 0; else 1, the
# line and its named keys said (a log with no such line fails too: a count not said is not a count of 0).
# (render1-a3s7, main's ruling 2026-11-25 01:5x, UNTIL STEP 10 removes it with the route half) THE LIST SPANS' EXCUSE: forms
# "from a list call's span" (route 2: rec_read draw_packet, decision 34's backstop) are REPORTED, not failed, when the same
# run's cover reads 0 pipelines made after the lift and 0 items left out after it (the engine's cover line "AFTER IT LIFTED: ...",
# the run's totals; without it the told lines counted), i.e. the backstop worked. Only what is known is excused: every named
# key a list span and none unnamed (the renderer names the first 16 only, so a larger count is not excused). An immediate
# packet's or a part's form outside the seed fails as before.
seed_rule() {
  local log=$1 lines bad named n keys spans made left
  lines=$(tr -d '\r' < "$log" 2>/dev/null | grep -a '^\[fzr-imm\] immediate forms not in the seed: ' || true)
  if [ -z "$lines" ]; then
    say "start check: no \"[fzr-imm] immediate forms not in the seed\" line in $log (the seed's count was not said)"
    return 1
  fi
  bad=$(echo "$lines" | grep -av '^\[fzr-imm\] immediate forms not in the seed: 0 ' | head -2 || true)
  [ -n "$bad" ] || return 0
  named=$(tr -d '\r' < "$log" | grep -a '^\[fzr-imm\]   not in the seed: key ' | awk '!s[$0]++' || true)
  n=$(echo "$lines" | sed -n 's/^\[fzr-imm\] immediate forms not in the seed: \([0-9]*\) .*/\1/p' | sort -n | tail -1)
  keys=$(echo "$named" | sed -n 's/^\[fzr-imm\]   not in the seed: key \([0-9a-f]*\) .*/\1/p' | sort -u | wc -l)
  spans=$(echo "$named" | grep -a " from a list call's span " | sed -n 's/^\[fzr-imm\]   not in the seed: key \([0-9a-f]*\) .*/\1/p' | sort -u | wc -l)
  # the cover's totals: the engine's last cover line ("AFTER IT LIFTED: items left out N, stand-in draws S, pipelines made M"; the
  # told lines stop at 48), else the told lines counted
  local cl; cl=$(tr -d '\r' < "$log" 2>/dev/null | grep -a -o 'AFTER IT LIFTED: items left out [0-9]*, stand-in draws [0-9]*, pipelines made [0-9]*' | tail -1 || true)
  if [ -n "$cl" ]; then
    left=$(echo "$cl" | sed 's/.*items left out \([0-9]*\),.*/\1/'); made=$(echo "$cl" | sed 's/.*pipelines made \([0-9]*\)$/\1/')
  else
    made=$(grep -ac '^\[fzr-core\] (render1-a3s2) MADE AFTER THE LIFT' "$log" 2>/dev/null || true)
    left=$(grep -ac '^\[fzr-core\] THE COVER: left out after it lifted' "$log" 2>/dev/null || true)
  fi
  if [ "${n:-0}" -gt 0 ] && [ "$spans" = "${n:-0}" ] && [ "$keys" = "$spans" ] && [ "${made:-0}" = 0 ] && [ "${left:-0}" = 0 ]; then
    say "start check: immediate forms not in the shipped seed: $n, ALL list call spans EXCUSED (decision 34's backstop, until step 10; the cover: 0 made after the lift, 0 left out after it)"
    return 0
  fi
  say "start check: immediate forms NOT IN THE SHIPPED SEED (decision 20: a failure): $(echo "$bad" | cut -c1-200 | tr '\n' '|')"
  say "start check:   the list spans' excuse (until step 10) NOT taken: $n not in the seed, $keys named ($spans list call spans); the cover: ${made:-0} made after the lift, ${left:-0} left out after it"
  named=$(echo "$named" | head -8 | cut -c1-200)
  [ -z "$named" ] || say "start check:   the keys: $(echo "$named" | sed 's/^\[fzr-imm\]   not in the seed: //' | tr '\n' '|')"
  return 1
}

# safe_rmdir PATH: removes PATH only when it is one of the throwaway folders below, spelled exactly (no glob, no ..)
# (land-runs-pPID-test whole: an exact gate's own folder, exact-gate.sh)
safe_rmdir() {
  local p=$1
  case $p in *[*?[]*|*..*|*//*|*/) die "safe_rmdir: refusing \"$p\" (glob, .. or a trailing /)";; esac
  local root='/mnt/d/FZero/(menu-dev|landtest-menu-dev|menu-dev-[a-z0-9]+-test)' b=$BUILD_NAME_RE
  [[ $p =~ ^$root-(next|check|previous|staging|check-aur)$ ]] \
    || [[ $p =~ ^$root-(next|check)/aur(-$b)?$ ]] \
    || [[ $p =~ ^$root/builds/$b$ ]] \
    || [[ $p =~ ^$root/aur(-$b)?$ ]] \
    || [[ $p =~ ^/mnt/d/FZero/land-runs(-[a-z0-9]+-test)?/[A-Za-z0-9][A-Za-z0-9._-]*$ ]] \
    || [[ $p =~ ^/mnt/d/FZero/land-runs-p[0-9]+-test$ ]] \
    || [[ $p =~ ^$HOME/projects/land/(dry-[a-z0-9]+-test/)?(build|runtime)$ ]] \
    || [[ $p =~ ^$LAND_HOME/check-fails/[0-9]{8}-[0-9]{6}-[A-Za-z0-9._-]+$ ]] \
    || die "safe_rmdir: \"$p\" is not one of the throwaway folders"
  [ ! -e "$p" ] && [ ! -L "$p" ] && return 0
  rm -rf -- "$p" || die "safe_rmdir: could not remove $p"
  [ ! -e "$p" ] || die "safe_rmdir: $p is still there"
}

# natives: "PID PATH" of every piconet-native.exe, then "checked" (read-only process query); a program's crash-dump
# writer (a suspended second piconet-native.exe --crash-dump, ended with it by a job: app_crash.c) is left out
natives() {
  timeout 60 powershell.exe -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name='piconet-native.exe'\" | Where-Object { \$_.CommandLine -notlike '*--crash-dump*' } | ForEach-Object { \"\$(\$_.ProcessId) \$(\$_.ExecutablePath)\" }; 'checked'" 2>/dev/null | tr -d '\r'
}
winpath() { wslpath -w "$1"; }

# runs_from DIR: prints the programs running from DIR or any folder inside it (DIR\piconet-native.exe,
# DIR\builds\NAME\piconet-native.exe: the exact path each process was started from); returns 0 when there is one or
# the question could not be answered
runs_from() {
  local n w; n=$(natives); case "$n" in *checked*) ;; *) echo "no answer from PowerShell"; return 0;; esac
  w=$(winpath "$1")
  n=$(echo "$n" | grep -v '^checked$' | grep -i -F " $w\\" || true)
  [ -n "$n" ] && { echo "$n"; return 0; }
  return 1
}

# --- the builds layout (the header)
# builds_of ROOT: the names of ROOT's build folders, newest first (complete or not)
builds_of() {
  [ -d "$1/builds" ] || return 0
  ls -1 "$1/builds" 2>/dev/null | grep -E "^$BUILD_NAME_RE\$" | sort -r
}
# current_build ROOT: the folder the start file would open: the newest complete build; ROOT itself while it is a flat
# folder with no build yet (the program beside the start file); nothing when there is no program at all
current_build() {
  local b
  for b in $(builds_of "$1"); do
    [ -f "$1/builds/$b/complete" ] && [ -f "$1/builds/$b/piconet-native.exe" ] && { echo "$1/builds/$b"; return 0; }
  done
  [ -f "$1/piconet-native.exe" ] && echo "$1"
  return 0
}
# aur_name BUILD: the name of the Aurora cache folder (in the root) that a build uses: its aur-name.txt, else "aur"
aur_name() {
  local a=
  [ ! -f "$1/aur-name.txt" ] || a=$(tr -d '\r' < "$1/aur-name.txt" | awk 'NF { print $1; exit }')
  [[ $a =~ ^aur(-$BUILD_NAME_RE)?$ ]] || a=aur
  echo "$a"
}
# rt_key DIR: what the program's own cache stamp reads of a runtime (app_prepgfx.c: each file's size and time), with
# each file's sum: two folders with one key share a whole Aurora cache (another runtime's is safe too, content-keyed,
# but not whole for it: start-check.sh 1b)
rt_key() {
  local f
  for f in $RT_STAMPED; do
    if [ -f "$1/$f" ]; then echo "$f $(sha256sum "$1/$f" | cut -d' ' -f1) $(stat -c '%s %y' "$1/$f")"; else echo "$f none"; fi
  done
}
same_rt() { [ "$(rt_key "$1")" = "$(rt_key "$2")" ]; }

# (owner_busy and wait_owner are gone with the builds layout, 2026-11-17: nothing here waits for the owner's game.)

# stop_left DIR: a program still running from DIR after its cap (our own throwaway copy): stop exactly its PID
stop_left() {
  local left pid
  left=$(runs_from "$1") || return 0
  case $left in "no answer"*) say "could not ask whether a program still runs from $1"; return 0;; esac
  pid=${left%% *}
  case $pid in ''|*[!0-9]*) return 0;; esac
  say "the program in $(winpath "$1") still runs after its cap ($left): stopping PID $pid"
  powershell.exe -NoProfile -Command "Stop-Process -Id $pid" 2>/dev/null; sleep 3
}

# --- the renderer's history (land.sh check_runtime): the import rules for a pre-import renderer. (render1-vk25: THE SWEEP GATE
# that stood here is deleted, main's ruling 11-26: tests/fzr_sweep drew and read back through Dawn against Dawn-made goldens;
# the generator's check is vk_bench compiling every text, and the game's counts: told = made, 0 made in play.)
LAND_AURORA_REPO=${LAND_AURORA_REPO:-$HOME/projects/aurora-live/recompcore}  # the pre-import Aurora (read only)

# import_holds OLD NEW REPO: THE ONE RULE for a pre-import renderer (land.sh's check_runtime): when NEW's
# history in REPO holds the import commit and its `import-aurora:` line is OLD or contains it (LAND_AURORA_REPO), prints
# "IMPORT AURORA" (the import commit, the Aurora it names) and returns 0; else 1. Read from the commit message, no hash here.
import_holds() {
  local imp aur
  imp=$(git -C "$3" log -1 --format=%H --grep='^import-aurora: ' "$2" 2>/dev/null)
  [ -n "$imp" ] || return 1
  aur=$(git -C "$3" log -1 --format=%B "$imp" | sed -n 's/^import-aurora: //p' | awk 'NF { print $1; exit }')
  [ -n "$aur" ] || return 1
  [ "$aur" = "$1" ] || git -C "$LAND_AURORA_REPO" merge-base --is-ancestor "$1" "$aur" 2>/dev/null || return 1
  echo "$imp $aur"
}

# import_native_holds OLD NEW REPO: the first landing after D1 (main 2026-11-22). menu-dev's program (CHANGES.txt) is a pre-import
# native/dev commit of the old runner repository, which no one-repo commit has as an ancestor. It is held when NEW's history in REPO
# has the import commit and that commit's `import-native:` line is OLD or contains it (LAND_NATIVE_REPO, read only). Prints the
# import commit and its native commit; exit 1 when it does not hold.
LAND_NATIVE_REPO=${LAND_NATIVE_REPO:-$HOME/projects/mode-integ/piconet-runner}   # the pre-import native/dev (read only)
import_native_holds() {
  local imp nat
  imp=$(git -C "$3" log -1 --format=%H --grep='^import-native: ' "$2" 2>/dev/null)
  [ -n "$imp" ] || return 1
  nat=$(git -C "$3" log -1 --format=%B "$imp" | sed -n 's/^import-native: //p' | awk 'NF { print $1; exit }')
  [ -n "$nat" ] || return 1
  case "$nat" in "$1"*) ;; *) git -C "$LAND_NATIVE_REPO" merge-base --is-ancestor "$1" "$nat" 2>/dev/null || return 1 ;; esac
  echo "$imp $nat"
}
