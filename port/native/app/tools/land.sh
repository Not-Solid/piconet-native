#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# land.sh: the one way onto native/dev, and with it into D:\FZero\menu-dev (the folder the owner launches and plays).
#
#   land.sh BRANCH|COMMIT "what changed"        land it: native/dev and menu-dev move together, to one checked build
#   land.sh --docs BRANCH|COMMIT ["what"]        a change of .md files only: merged onto native/dev, nothing built or
#                                                published (refused when anything else changed)
#   land.sh --dry-run [--docs] BRANCH|COMMIT "what changed"
#                                                all of it, but published to D:\FZero\landtest-menu-dev and native/dev
#                                                left where it is (to test a change to the landing itself)
#   land.sh --check DIR                          the start check alone on DIR/piconet-native.exe; nothing landed. Its
#                                                DLLs: --runtime's, else DIR's own when it has them all, else menu-dev's
#                                                (said loudly when DIR's differ).
#                                                Another Aurora than menu-dev's starts with no warm cache (start-check.sh
#                                                case 4, a few % of frames lower): compare it only with another such check
#   land.sh [--dry-run] --to-builds              a flat folder (the program beside the start file, as before 2026-11-17)
#                                                made into the builds layout; the last section below
#   --runtime RTDIR: ship RTDIR's DLLs (all of DLLS in land-lib.sh, + aurora-present.pdb if there) instead of the
#                    ones menu-dev has. (VC_DLLS, the Visual C++ runtime's further libraries, come from the runtime
#                    folder when it has them, else from Microsoft's redistributable folder; Velopack's library always
#                    from its own folder: land-lib.sh.) (render1-vk20: Dawn's pipeline seed,
#                    initial_pipeline_cache.db, is read by no one since Dawn's removal and is not staged.)
#                    aurora-present.dll is NEVER a runtime folder's (the one repo, D1): every landing builds it from the
#                    same commit as the program (port/native/render/build-win.sh in the landing's worktree) and ships it
#                    with AURORA_COMMIT = that commit; --runtime chooses only the other DLLs (SDL, the C++ runtime).
#                    The renderer of menu-dev (RUNTIME.txt of its newest build, or the ledger
#                    ~/projects/mode-notes/land/runtimes.txt) must be an ancestor of the commit landed, checked in this
#                    repository (the one repo: a branch that did not merge native/dev would undo menu-dev's fixes and is
#                    refused; --runtime-older: on purpose). Before D1's import menu-dev's renderer was an aurora/live
#                    commit: the first landing after the import accepts it when the import commit's `import-aurora:` line
#                    contains it (checked once in LAND_AURORA_REPO, default ~/projects/aurora-live/recompcore, read only).
#
# "what changed" is one plain sentence for the owner; it goes into menu-dev's CHANGES.txt with the date and commit.
# Run it from anywhere: a real landing always runs the main checkout's copy (native/dev's own land.sh,
# ~/projects/piconet-native/port/native/app/tools/land.sh); a branch's changes to it count from the next landing.
#
# A landing NEVER waits for the owner's game (since 2026-11-17, native/buildsdir): every landing is a new folder
# D:\FZero\menu-dev\builds\TIME-COMMIT, the owner's start file opens the newest complete one, and no file of a build
# is ever changed once it is there (land-lib.sh's header has the layout). owner.sh still says when the owner plays;
# that is a note for whoever reads the log, never a stop.
#
# Everything below runs under ONE lock (~/projects/mode-notes/menu-dev-publish.lock), so landings go one at a time:
#   1. The commit: BRANCH|COMMIT is read once, before the lock, as an exact commit (what is landed is what was asked).
#      In the throwaway worktree ~/projects/land/one it is merged with native/dev as it is now (a fast-forward
#      when native/dev is in it, else a merge commit by deep40k). A conflict refuses: merge native/dev into the
#      branch, resolve, land again. Nothing to land (already in native/dev) exits 0.
#      --docs: every changed file must be a .md; then straight to step 5's ref move.
#   2. The build: build-fast.sh win of that exact tree (under the house locks, -j16, own compile errors fail it), the
#      tree untouched by it, and no game unit failing that land-tree-failed.tsv does not list. The protocol it builds
#      with (the main checkout's external/protocol) must be the commit's pin.
#      It waits in its own build queue (~/projects/mode-notes/land-build-queue.lock), never behind the agents' builds,
#      and never starts a walk of the build cache (BUILD_CACHE_EVICT=0).
#   3. Staging: D:\FZero\menu-dev-next is made as the owner's folder has it: builds\TIME-COMMIT with the program and
#      pdb, the runtime's DLLs (copied with their times: the program's cache stamp reads them), race.win, the fonts
#      and the mod bundle (~/projects/mode-notes/land/inputs), run.cmd (the build's start line) and aur-name.txt;
#      beside builds\ the start file and READ-ME.txt (all three texts from menu-dev/ beside this script, CRLF).
#      The Aurora cache: the one menu-dev's newest build uses when the runtime is the same (rt_key: the files
#      the program's stamp reads, by sum, size and time), so the owner's next start is warm; else a new one,
#      aur-TIME-COMMIT, filled by the start check.
#   4. The gates, in land-gates.txt's order (the merged tree's): the start check (start-check.sh: through the start
#      file, from a throwaway copy, with the check's own kept cache) and the exactness gate (exact-gate.sh: fixed
#      races byte-equal to the committed references). (render1-vk25: the sweep gate that ran before them is deleted,
#      main's ruling 11-26: tests/fzr_sweep drew through Dawn.) Any failure: nothing moved, menu-dev and native/dev as they were.
#   5. The landing, at once, whether a game runs or not: native/dev must still be what step 1 merged with, and
#      menu-dev's last commit (CHANGES.txt) in the new one. The staged build folder is renamed into menu-dev\builds
#      (a new name: no file of any other build is touched), a new cache beside it when it has one; then native/dev
#      moves to the new commit (git update-ref with the expected old value; if that fails the new folder is removed
#      again), the main checkout's files follow (read-tree), and only then the build is marked `complete`: from that
#      moment the start file opens it. READ-ME.txt is renewed at the top and CHANGES.txt gets its line; the start
#      file itself is renewed only when it changed and no game runs from the folder (else at a later landing; it
#      only finds the newest build, everything about a build is in its own run.cmd).
#   6. Cleanup: the newest LAND_KEEP_BUILDS (3) complete builds stay, and every build a game runs from (asked by
#      each process's exact path; no answer: nothing removed); the others are removed one named folder at a time
#      (safe_rmdir), and a cache no remaining build names goes too, once no game runs from the folder.
# The owner's files (data\, menu-tune.txt, garage-builds.json, last-run.txt, anything this script does not name) are
# never touched, moved or removed, by any step.
# Nothing else publishes to menu-dev: publish-dev.sh only runs the start check (--check).
# Logs: ~/projects/mode-notes/land/logs/ (one per run) and landed.txt (one line per landing).
#
# A dry run of its own: LAND_DRY_NAME=NAME-test with --dry-run publishes to D:\FZero\menu-dev-NAME-test and uses its
# own lock, worktree and build folders (~/projects/land/dry-NAME-test) and exact-gate runs, so testing the landing
# never holds up a landing. LAND_GATES_ONLY="start-check" (a dry run only): just the named gates ("" none).
#
# --to-builds, the switch of a flat folder (once; it never waits and can be run again): the flat program becomes
# the first build (its files COPIED into builds\TIME-COMMIT, compared byte for byte, start-checked through the new
# start file, then marked complete); the start file is renewed when no game runs from the folder; the flat program
# files (the program, its pdbs, race.win, fonts\, bundle\) are moved to menu-dev-previous once the start file opens
# builds and no game runs from the flat program. What could not be done yet is said, and done by a later run or the
# next landing. The owner's files stay exactly where they are (run.cmd names them there).
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
LAND_WHO=land
. "$here/land-lib.sh"
MAIN=$HOME/projects/piconet-native                # the one repo (D1): native/dev is its branch
MAIN_LAND=$MAIN/port/native/app/tools/land.sh
LW=$HOME/projects/land/one                        # the throwaway worktree of the one repo (detached; reset for every landing)
OUTB=$HOME/projects/land/fastbuild-one            # its build folder (build-fast.sh's OUT; the old runner's stays as it is)
OUTR=$HOME/projects/land/render-win               # the renderer's build folder (port/native/render/build-win.sh's BUILD)
RTB=$HOME/projects/land/runtime                   # the landing's runtime: pick_runtime's DLLs + the renderer built here
B=$HOME/projects/land/build                       # the program built for this landing
LOCK=$LAND_NOTES/menu-dev-publish.lock
BQ=$LAND_BUILD_QUEUE                              # the build queue of its build: the landings' own
RT061=/mnt/d/FZero/native-win/rt061
REAL=/mnt/d/FZero/menu-dev
START="Start Piconet menu demo.cmd"
BUNDLE_FILES="manifest.json mod.bin patches.json symbols.json"
GIT_ID=(-c user.name=deep40k -c user.email=pico@piconet.live)
CO="Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"

FLAT_PROGRAM=(piconet-native.exe piconet-native.pdb aurora-present.pdb race.win fonts bundle)   # (--to-builds)

ARGS=("$@")
RTARG= DRY= DOCS= CHECK_DIR= AURCOMMIT= OLDER= TOBUILDS=
while [ $# -gt 0 ]; do
  case $1 in
    --runtime) RTARG=$(cd "${2:?--runtime RTDIR}" && pwd) || exit 1; shift 2;;
    --aurora-commit) AURCOMMIT=${2:?--aurora-commit C}; shift 2;;
    --runtime-older) OLDER=1; shift;;
    --dry-run) DRY=1; shift;;
    --docs) DOCS=1; shift;;
    --to-builds) TOBUILDS=1; shift;;
    --check) CHECK_DIR=$(cd "${2:?--check DIR}" && pwd) || exit 1; shift 2;;
    -h|--help) sed -n '2,20p' "$0"; exit 0;;
    -*) die "unknown option $1 (land.sh --help)";;
    *) break;;
  esac
done
if [ -n "$TOBUILDS" ]; then
  [ $# -eq 0 ] && [ -z "$DOCS$CHECK_DIR$RTARG" ] || die "--to-builds takes nothing else (but --dry-run)"
elif [ -z "$CHECK_DIR" ]; then
  REV=${1:?"land.sh BRANCH|COMMIT \"what changed\" (land.sh --help)"}
  WHAT=${2:-}
  [ -n "$DOCS" ] || [ -n "$WHAT" ] || die "what changed: one plain sentence for the owner"
  case $WHAT in *$'\n'*) die "what changed: one line";; esac
  [ $# -le 2 ] || die "too many arguments (the sentence goes in quotes)"
fi

# a real landing runs native/dev's own copy of this script
if [ -z "$DRY" ] && [ -z "$CHECK_DIR" ] && [ -f "$MAIN_LAND" ] && [ "$(readlink -f "$0")" != "$(readlink -f "$MAIN_LAND")" ]; then
  say "running native/dev's land.sh ($MAIN_LAND), not this copy"
  exec "$MAIN_LAND" "${ARGS[@]}"
fi

# the folders: the owner's, or the dry run's throwaway one (same layout); LAND_DRY_NAME: a dry run all of its own
if [ -n "$DRY" ] && [ -n "${LAND_DRY_NAME:-}" ]; then
  [[ $LAND_DRY_NAME =~ ^[a-z0-9]+-test$ ]] || die "LAND_DRY_NAME: NAME-test (lower-case letters and digits)"
  T=/mnt/d/FZero/menu-dev-$LAND_DRY_NAME
  LW=$HOME/projects/land/dry-$LAND_DRY_NAME/one; OUTB=$HOME/projects/land/dry-$LAND_DRY_NAME/fastbuild-one
  B=$HOME/projects/land/dry-$LAND_DRY_NAME/build; LOCK=$LAND_HOME/dry-$LAND_DRY_NAME.lock
  OUTR=$HOME/projects/land/dry-$LAND_DRY_NAME/render-win; RTB=$HOME/projects/land/dry-$LAND_DRY_NAME/runtime   # (its own lock: its own folders)
  BQ=$LAND_NOTES/build-queue.lock                 # (not under the land lock: its build queues with the agents')
  export EXACT_RUNS=/mnt/d/FZero/land-runs-$LAND_DRY_NAME
elif [ -n "$DRY" ]; then T=/mnt/d/FZero/landtest-menu-dev; else T=$REAL; fi
export EXACT_RUNS=${EXACT_RUNS:-/mnt/d/FZero/land-runs}   # (the exact gate's folder: land.sh's own; a gate run by hand gets one of its own)
NEXT=$T-next; CHK=$T-check; PREV=$T-previous

# --- 1a. the commit, read once (here, in the caller's checkout when it is one of this repo's)
if [ -z "$CHECK_DIR$TOBUILDS" ]; then
  G=(git); git rev-parse --git-dir > /dev/null 2>&1 || G=(git -C "$MAIN")
  SHA=$("${G[@]}" rev-parse --verify --quiet "$REV^{commit}") || die "$REV: no such branch or commit"
  BRANCH=$("${G[@]}" rev-parse --abbrev-ref "$REV" 2>/dev/null)
  "${G[@]}" show-ref --verify --quiet "refs/heads/$BRANCH" 2>/dev/null || BRANCH=
  git -C "$MAIN" cat-file -e "$SHA^{commit}" 2>/dev/null || die "$SHA is not in $MAIN's repository"
fi

mkdir -p "$LAND_HOME/logs" || die "cannot make $LAND_HOME/logs"
LOG=$LAND_HOME/logs/$(date +%Y%m%d-%H%M%S)-$(if [ -n "$CHECK_DIR" ]; then echo check; elif [ -n "$TOBUILDS" ]; then echo to-builds; else echo "${SHA:0:8}"; fi)$([ -n "$DRY" ] && echo -dry).txt
exec > >(tee -a "$LOG") 2>&1
say "log: $LOG"
[ -z "$CHECK_DIR$TOBUILDS" ] && say "landing ${SHA:0:8}${BRANCH:+ ($BRANCH)}$([ -n "$DOCS" ] && echo ', docs only')$([ -n "$DRY" ] && echo ', DRY RUN: published to '"$(winpath "$T")"', native/dev not moved')"

# --- the lock
exec 7> "$LOCK"
flock -x -n 7 || { say "waiting for the land lock (another landing or publish is running)"; flock -x 7; } \
  || die "the wait for the land lock ended without the lock: nothing done, land again"
say "the land lock is ours"
o=$(bash "$OWNER_SH" 2>&1) || true
[ -z "$o" ] || say "$o (a note: a landing does not wait for it)"
# what a folder runs now: its newest complete build; the folder itself while it is flat; nothing. One more case, for
# the hours around the switch: a land.sh from before the builds layout (it was waiting for the lock when the layout
# landed) puts its program beside the start file of a folder that has builds already. CHANGES.txt's last commit is
# then not the newest build's: the flat program is the current one (its runtime and its cache, aur, are what the
# next build follows), and the next landing or --to-builds makes it a build again.
current_of() {
  local c last; c=$(current_build "$1")
  if [ -n "$c" ] && [ "$c" != "$1" ] && [ -f "$1/piconet-native.exe" ] && [ -f "$1/CHANGES.txt" ]; then
    last=$(tr -d '\r' < "$1/CHANGES.txt" | awk 'NF >= 3 { c = $3 } END { print c }')
    [ "${last:0:8}" = "${c##*-}" ] || c=$1
  fi
  echo "$c"
}
CUR=$(current_of "$T")
REALCUR=$(current_of "$REAL")
# CMP: the folder the renderer checks compare with (check_runtime): the target's current build; a dry run
# into a folder with none compares with menu-dev's, as the real landing would (so a dry run proves the real path's checks)
CMP=$CUR
if [ -z "$CUR" ] && [ -n "$DRY" ] && [ -n "$REALCUR" ]; then CMP=$REALCUR; say "dry run: $(basename "$T") has no build: the renderer checks compare with menu-dev's current build ($(basename "$REALCUR"))"; fi
[ "$CUR" != "$T" ] || [ -z "$(builds_of "$T")" ] || say "the program beside the start file of $(winpath "$T") is newer than its builds (landed by a land.sh from before the builds layout): it is the current one"

# --- the runtime (the DLLs): --runtime, RT, the target's own, menu-dev's, 0.6.1's
pick_runtime() {
  if [ -n "$RTARG" ]; then RT=$RTARG; RTWHY="--runtime"
  elif [ -n "${RT:-}" ]; then RTWHY="RT"
  elif [ -n "$CHECK_DIR" ] && has_dlls "$CHECK_DIR"; then RT=$CHECK_DIR; RTWHY="the checked folder's own"
  elif [ -n "$CUR" ] && has_dlls "$CUR"; then RT=$CUR; RTWHY="$(basename "$T")'s own"
  elif [ -n "$REALCUR" ] && has_dlls "$REALCUR"; then RT=$REALCUR; RTWHY="menu-dev's"
  else RT=$RT061; RTWHY="0.6.1's"; fi
  has_dlls "$RT" || die "runtime $RT lacks one of: $(echo $DLLS)"
  local f
  for f in $VC_DLLS; do   # (land-lib.sh: the runtime folder's, else Microsoft's redistributable folder's)
    [ -n "$(vc_dll "$RT" "$f")" ] || die "no $f: neither the runtime $RT nor $VC_REDIST has it (land-lib.sh VC_DLLS)"
  done
  [ -f "$VELOPACK_DLL_FROM" ] || die "no $VELOPACK_DLL_FROM (land-lib.sh VELOPACK_LIBC: Velopack's library, shipped as $VELOPACK_DLL)"
  say "runtime: $RT ($RTWHY)"
}

# --- which Aurora: menu-dev's RUNTIME.txt names it; the ledger keeps every one shipped (date, commit, DLL sums)
RUNTIMES=$LAND_HOME/runtimes.txt
sum() { sha256sum "$1" 2>/dev/null | cut -d' ' -f1; }
aurora_of() {   # the Aurora commit of a runtime folder, or nothing
  local d=$1 c=
  [ -f "$d/AURORA_COMMIT" ] && c=$(tr -d '\r' < "$d/AURORA_COMMIT" | awk 'NF { print $1; exit }')
  [ -n "$c" ] || [ ! -f "$d/RUNTIME.txt" ] || c=$(tr -d '\r' < "$d/RUNTIME.txt" | awk '$1 == "aurora" && $2 != "unknown" { print $2; exit }')
  [ -n "$c" ] || [ ! -f "$RUNTIMES" ] || c=$(awk -v s="$(sum "$d/aurora-present.dll")" '$4 == s && $3 != "unknown" { c = $3 } END { print c }' "$RUNTIMES")
  if [ -z "$c" ]; then case $(basename "$d") in rt-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]*) c=$(basename "$d"); c=${c#rt-};; esac; fi
  echo "$c"
}
aurora_repo() {   # the repository that knows both commits: the one repo (or, once, the import's Aurora: check_runtime)
  git -C "$MAIN" cat-file -e "$1^{commit}" 2>/dev/null && git -C "$MAIN" cat-file -e "$2^{commit}" 2>/dev/null && { echo "$MAIN"; return 0; }
  return 1
}
RTAUR=
check_runtime() {   # refuses an Aurora that does not contain the target's (the rule in the header)
  local cur new repo CUR=$CMP
  if [ -n "$CUR" ] && [ -f "$CUR/aurora-present.dll" ] && cmp -s "$CUR/aurora-present.dll" "$RT/aurora-present.dll"; then
    RTAUR=$(aurora_of "$CUR"); say "Aurora: $(basename "$T")'s own (${RTAUR:-commit unknown})"; return 0
  fi
  new=${AURCOMMIT:-$(aurora_of "$RT")}
  RTAUR=$new
  [ -n "$CUR" ] && [ -f "$CUR/aurora-present.dll" ] || { say "Aurora: ${new:-commit unknown} into a new folder"; return 0; }
  cur=$(aurora_of "$CUR")
  [ -n "$new" ] || die "the runtime $RT changes $(basename "$T")'s Aurora (${cur:-commit unknown}), but its own commit is not known: --aurora-commit C (or an AURORA_COMMIT file in $RT)"
  if [ -z "$cur" ]; then say "WARNING: Aurora $new replaces $(basename "$T")'s, whose commit is not known (no RUNTIME.txt, not in $RUNTIMES)"; return 0; fi
  if ! repo=$(aurora_repo "$cur" "$new"); then
    local imp   # the first landing after D1: menu-dev's renderer is a pre-import aurora/live commit (land-lib.sh import_holds)
    if imp=$(import_holds "$cur" "$new" "$MAIN"); then
      say "Aurora: $new (the one repo), whose import ${imp:0:10} holds $(basename "$T")'s $cur (import-aurora: ${imp#* })"; return 0
    fi
    [ -n "$OLDER" ] || die "no Aurora repository knows both $cur ($(basename "$T")'s) and $new: LAND_AURORA_REPO=REPO (or --runtime-older to ship it unchecked)"
    say "WARNING: Aurora $new not checked against $cur (--runtime-older)"; return 0
  fi
  if git -C "$repo" merge-base --is-ancestor "$cur" "$new"; then
    say "Aurora: $new, which contains $(basename "$T")'s $cur ($repo)"
  elif [ -n "$OLDER" ]; then
    say "WARNING: Aurora $new does not contain $(basename "$T")'s $cur: shipped anyway (--runtime-older)"
  else
    die "Aurora $new does not contain $(basename "$T")'s Aurora $cur ($repo): it would undo its fixes (merge it, or --runtime-older on purpose)"
  fi
}

# build_name N8: TIME-N8, a name that sorts after every build the folder has (the start file opens the last by name)
build_name() {
  local n last t
  n=$(date +%Y%m%d-%H%M%S)-$1
  last=$(builds_of "$T" | head -1)
  if [ -n "$last" ] && [[ ! ${n:0:15} > ${last:0:15} ]]; then   # the same second, or a clock that went back
    t="${last:0:4}-${last:4:2}-${last:6:2} ${last:9:2}:${last:11:2}:${last:13:2}"
    n=$(date -d "@$(( $(date -d "$t" +%s) + 1 ))" +%Y%m%d-%H%M%S)-$1
  fi
  echo "$n"
}
crlf() { sed 's/\r$//; s/$/\r/' "$1" > "$2"; }
# stage_top TOOLS: the start file and READ-ME.txt of TOOLS/menu-dev into NEXT
stage_top() {
  local f
  mkdir -p "$NEXT" || die "cannot make $NEXT"
  for f in "$START" READ-ME.txt; do crlf "$1/menu-dev/$f" "$NEXT/$f" || die "copy $f"; done
}
# stage EXEDIR TOOLS NAME: NEXT made afresh as the owner's folder has it: the start file and READ-ME, and in
# builds/NAME (NB) EXEDIR's program, the runtime, the inputs and TOOLS/menu-dev's run.cmd
NB=
stage() {
  local src=$1 f
  NB=$NEXT/builds/$3
  safe_rmdir "$NEXT"
  mkdir -p "$NB/fonts" "$NB/bundle" || die "cannot make $NB"
  for f in $BUNDLE_FILES; do cp -p "$LAND_INPUTS/bundle/$f" "$NB/bundle/" || die "copy bundle $f"; done
  cp -p "$src/piconet-native.exe" "$NB/" || die "copy the program"
  [ ! -f "$src/piconet-native.pdb" ] || cp -p "$src/piconet-native.pdb" "$NB/" || die "copy the pdb"
  for f in $DLLS; do cp -p "$RT/$f" "$NB/" || die "copy $f"; done
  for f in $FZR_LISTS; do   # (land-lib.sh: the renderer's lists; a landing's runtime always has them, 2b; an older one may not)
    if [ -f "$RT/$f" ]; then cp -p "$RT/$f" "$NB/" || die "copy $f"; else say "WARNING: $(winpath "$RT") has no $f: the build's immediate forms are made in play"; fi
  done
  for f in $VC_DLLS; do cp -p "$(vc_dll "$RT" "$f")" "$NB/$f" || die "copy $f"; done
  cp -p "$VELOPACK_DLL_FROM" "$NB/$VELOPACK_DLL" || die "copy $VELOPACK_DLL"   # (land-lib.sh: Velopack's library)
  # every library the build's files import is in the build or part of Windows (imports-check.sh; reads only)
  local imports
  imports=$("$2/imports-check.sh" "$NB" 2>&1) || die "the staged build lacks a library its files import: $(tr '\n' ' ' <<< "$imports")"
  say "$(tail -1 <<< "$imports")"
  [ ! -f "$RT/aurora-present.pdb" ] || cp -p "$RT/aurora-present.pdb" "$NB/" || die "copy aurora-present.pdb"
  cp -p "$LAND_INPUTS/race.win" "$NB/race.win" || die "copy race.win"
  cp -rp "$LAND_INPUTS/fonts/." "$NB/fonts/" || die "copy fonts"
  crlf "$2/menu-dev/run.cmd" "$NB/run.cmd" || die "copy run.cmd"
  stage_top "$2"
  printf 'aurora %s\r\naurora-present.dll %s\r\n' "${RTAUR:-unknown}" "$(sum "$NB/aurora-present.dll")" > "$NB/RUNTIME.txt" \
    || die "write RUNTIME.txt"
}
# stage_cache: which Aurora cache the staged build uses (the header, step 3): KEEP_AUR 1 the folder's own (AURN its
# name, WARM its path), 0 a new one (AURN aur-NAME; WARM a dry run's first time: menu-dev's, when the runtime is the same)
KEEP_AUR=0 AURN= WARM=
stage_cache() {
  local a
  KEEP_AUR=0 AURN=aur-$(basename "$NB") WARM=
  if [ -n "$CUR" ]; then
    a=$(aur_name "$CUR")
    if [ -d "$T/$a" ] && same_rt "$CUR" "$NB"; then KEEP_AUR=1 AURN=$a WARM=$T/$a; fi
  fi
  if [ $KEEP_AUR = 0 ] && [ -n "$DRY" ] && [ -n "$REALCUR" ]; then
    a=$(aur_name "$REALCUR")
    [ -d "$REAL/$a" ] && same_rt "$REALCUR" "$NB" && WARM=$REAL/$a
  fi
  printf '%s\r\n' "$AURN" > "$NB/aur-name.txt" || die "write aur-name.txt"
}

# --- the top of the folder after a build went in (none of these ever waits)
# top_files: READ-ME.txt renewed; the start file only when it changed and no game runs from the folder
top_files() {
  local f why
  for f in READ-ME.txt "$START"; do
    [ -f "$NEXT/$f" ] || continue
    cmp -s "$NEXT/$f" "$T/$f" && continue
    if [ "$f" = "$START" ] && [ -f "$T/$f" ] && why=$(runs_from "$T"); then
      say "the start file changed, but a game runs from $(winpath "$T") ($why): it stays as it is until a landing (or --to-builds) finds none"
      continue
    fi
    mv -T "$NEXT/$f" "$T/$f" && say "$f renewed in $(winpath "$T")" || say "WARNING: could not put $f into $(winpath "$T")"
  done
}
# runs_flat: a program running from T's own flat program (T\piconet-native.exe exactly), or no answer
runs_flat() {
  local n w; n=$(natives); case "$n" in *checked*) ;; *) echo "no answer from PowerShell"; return 0;; esac
  w=$(winpath "$T")
  n=$(echo "$n" | grep -v '^checked$' | grep -i -F " $w\\piconet-native.exe" || true)
  [ -n "$n" ] && { echo "$n"; return 0; }
  return 1
}
# retire_flat: the flat program files out to PREV (by rename, the program first: it cannot move while it runs), once
# the folder has a complete build, its start file opens builds, and nothing runs from the flat program. The DLLs
# and RUNTIME.txt stay at the top (mirror_runtime). Says what it left and why.
retire_flat() {
  local why e moved=()
  [ -f "$T/piconet-native.exe" ] || return 0
  [ -n "$CUR" ] && [ "$CUR" != "$T" ] || { say "the flat program stays: the folder has no complete build yet"; return 0; }
  grep -q -F 'builds\%%d\complete' "$T/$START" 2>/dev/null \
    || { say "the flat program stays: the start file in $(winpath "$T") still opens it"; return 0; }
  if why=$(runs_flat); then
    say "the flat program stays while it runs ($why): moved out by a later landing or --to-builds"; return 0
  fi
  safe_rmdir "$PREV"; mkdir -p "$PREV" || { say "WARNING: cannot make $PREV: the flat program stays"; return 0; }
  for e in "${FLAT_PROGRAM[@]}"; do
    [ -e "$T/$e" ] || continue
    [ ! -L "$T/$e" ] || { say "WARNING: $(winpath "$T")\\$e is a link: left where it is"; continue; }
    if ! mv -T "$T/$e" "$PREV/$e"; then
      say "could not move $(winpath "$T")\\$e out (in use?): the flat program stays"
      for e in "${moved[@]}"; do mv -T "$PREV/$e" "$T/$e" || say "WARNING: could not move $e back into $(winpath "$T")"; done
      return 0
    fi
    moved+=("$e")
  done
  say "the flat program files (${moved[*]}) moved out of $(winpath "$T") into $(winpath "$PREV"); the builds are in builds\\"
}
# mirror_runtime BUILD: the top's DLLs and RUNTIME.txt made BUILD's (land-lib.sh's header: for older tools);
# only while the top has them and no flat program is left there (nothing runs from them then)
mirror_runtime() {
  local f n=0
  [ ! -f "$T/piconet-native.exe" ] && [ -f "$T/aurora-present.dll" ] || return 0
  for f in $DLLS $VC_DLLS RUNTIME.txt; do
    [ -f "$1/$f" ] || continue
    cmp -s "$1/$f" "$T/$f" && continue
    cp -p "$1/$f" "$T/$f.new" && mv -T "$T/$f.new" "$T/$f" && n=$((n + 1)) || say "WARNING: could not renew the top's copy of $f"
  done
  [ $n = 0 ] || say "the runtime files at the top of $(winpath "$T") renewed ($n; for tools older than the builds layout)"
}
# prune: the header's step 6 (run in a subshell: a failed removal must not fail a landing that has landed)
prune() {
  local keep=${LAND_KEEP_BUILDS:-3} n w b d a i=0 used=
  n=$(natives); case "$n" in *checked*) ;; *) say "cleanup: no answer from PowerShell about running programs: nothing removed"; return 0;; esac
  w=$(winpath "$T")
  for b in $(builds_of "$T"); do
    d=$T/builds/$b
    if [ -f "$d/complete" ]; then
      i=$((i + 1)); [ $i -gt "$keep" ] || { used+=" $(aur_name "$d")"; continue; }
    fi
    if echo "$n" | grep -i -q -F " $w\\builds\\$b\\"; then
      say "cleanup: $b stays: a game runs from it"; used+=" $(aur_name "$d")"; continue
    fi
    say "cleanup: removing $(winpath "$d")"; safe_rmdir "$d"
  done
  [ ! -f "$T/piconet-native.exe" ] || used+=" aur"   # (a flat program still there uses aur)
  for d in "$T/aur" "$T"/aur-*; do
    [ -d "$d" ] && [ ! -L "$d" ] || continue
    a=$(basename "$d"); [[ $a =~ ^aur(-$BUILD_NAME_RE)?$ ]] || continue
    case " $used " in *" $a "*) continue;; esac
    if echo "$n" | grep -i -q -F " $w\\"; then say "cleanup: the cache $a (no build uses it) stays while a game runs from the folder"; continue; fi
    say "cleanup: removing the cache $(winpath "$d") (no build uses it)"; safe_rmdir "$d"
  done
}

# --- --check DIR: the start check alone
if [ -n "$CHECK_DIR" ]; then
  [ -f "$CHECK_DIR/piconet-native.exe" ] || die "no $CHECK_DIR/piconet-native.exe"
  pick_runtime
  # (2026-11-18: three checks of copies with another aurora-present.dll beside the program ran menu-dev's, unseen; and a
  # --runtime without seeds was checked cold, against warm)
  if [ "$RT" != "$CHECK_DIR" ]; then
    for f in $DLLS; do
      [ ! -f "$CHECK_DIR/$f" ] || [ "$(sum "$CHECK_DIR/$f")" = "$(sum "$RT/$f")" ] \
        || say "WARNING: $(winpath "$CHECK_DIR")\\$f is NOT the one checked: the runtime's is ($RTWHY; --runtime DIR to check DIR's)"
    done
  fi
  RTAUR=${AURCOMMIT:-$(aurora_of "$RT")}; stage "$CHECK_DIR" "$here" "$(date +%Y%m%d-%H%M%S)-00000000"
  [ -z "$REALCUR" ] || same_rt "$REALCUR" "$NB" \
    || say "NOTE: not menu-dev's Aurora: no warm copy of its cache (start-check.sh case 4, a few % of frames lower): compare it only with another such check"
  W=; [ -z "$REALCUR" ] || { a=$(aur_name "$REALCUR"); [ -d "$REAL/$a" ] && same_rt "$REALCUR" "$NB" && W=$REAL/$a; }
  LAND_KEEP_AUR=1 "$here/start-check.sh" "$NEXT" "$CHK" $W; rc=$?
  safe_rmdir "$NEXT"
  [ $rc = 0 ] && say "start check passed (--check: nothing landed)" || say "start check failed (--check: nothing landed)"
  exit $rc
fi

# --- --to-builds: a flat folder made into the builds layout (the header's last section); never waits
if [ -n "$TOBUILDS" ]; then
  [ -f "$T/piconet-native.exe" ] || { say "$(winpath "$T") has no flat program: nothing to switch"; exit 0; }
  if [ "$CUR" = "$T" ]; then   # no build yet (or none as new): the flat program becomes the newest one, as a checked copy
    last=$(tr -d '\r' < "$T/CHANGES.txt" 2>/dev/null | awk 'NF >= 3 { c = $3 } END { print c }')
    [[ $last =~ ^[0-9a-f]{8} ]] || die "$(winpath "$T")\\CHANGES.txt names no commit for the program there"
    BNAME=$(build_name "${last:0:8}")
    RT=$T; RTAUR=$(aurora_of "$T"); has_dlls "$RT" || die "$T lacks one of: $(echo $DLLS)"
    stage "$T" "$here" "$BNAME"
    for f in piconet-native.exe piconet-native.pdb $DLLS aurora-present.pdb race.win; do
      [ ! -e "$T/$f" ] && [ ! -e "$NB/$f" ] && continue
      cmp -s "$T/$f" "$NB/$f" || { safe_rmdir "$NEXT"; die "the copy's $f is not $(winpath "$T")'s: nothing changed"; }
    done
    for f in fonts bundle; do
      diff -r -q "$T/$f" "$NB/$f" > /dev/null || { safe_rmdir "$NEXT"; die "the copy's $f\\ is not $(winpath "$T")'s: nothing changed"; }
    done
    # its cache is the flat program's own, aur (the copy's runtime files have the same sums, sizes and times, or
    # the program would empty it)
    same_rt "$T" "$NB" || { safe_rmdir "$NEXT"; die "the copy's runtime files do not have the times of $(winpath "$T")'s (its cache would be emptied): nothing changed"; }
    KEEP_AUR=1 AURN=aur WARM=; [ ! -d "$T/aur" ] || WARM=$T/aur
    printf '%s\r\n' "$AURN" > "$NB/aur-name.txt" || die "write aur-name.txt"
    say "the flat program of $(winpath "$T") (${last:0:8}) copied and compared; its start check, through the new start file"
    LAND_KEEP_AUR=$KEEP_AUR "$here/start-check.sh" "$NEXT" "$CHK" $WARM < /dev/null \
      || { safe_rmdir "$NEXT"; die "the start check failed: nothing changed in $(winpath "$T")"; }
    DEST=$T/builds/$BNAME
    mkdir -p "$T/builds" && mv -T "$NB" "$DEST" || { safe_rmdir "$NEXT"; die "could not move the build into $(winpath "$T")\\builds: nothing changed"; }
    printf '%s  %s  (the flat program, --to-builds)\r\n' "${last:0:8}" "$(date '+%Y-%m-%d %H:%M:%S')" > "$DEST/complete" \
      || die "could not mark $(winpath "$DEST") complete"
    say "the first build: $(winpath "$DEST") (complete)"
    CUR=$DEST
  else
    safe_rmdir "$NEXT"; stage_top "$here"
  fi
  top_files
  retire_flat
  mirror_runtime "$CUR"
  safe_rmdir "$NEXT"
  shown=$(cd "$T" && PICONET_START_SHOW=1 WSLENV=PICONET_START_SHOW/w cmd.exe /c "$START" < /dev/null 2> /dev/null | tr -d '\r' | grep '^build: ')
  say "the start file of $(winpath "$T") opens: ${shown#build: }"
  [ -f "$T/piconet-native.exe" ] && say "not finished: the flat program is still there (the reason is above); run --to-builds again, or the next landing does it" \
    || say "$(winpath "$T") is in the builds layout"
  exit 0
fi

# --- 1b. native/dev now, and the merge
BASE=$(git -C "$MAIN" rev-parse --verify native/dev) || die "no native/dev"
if git -C "$MAIN" merge-base --is-ancestor "$SHA" "$BASE"; then
  say "${SHA:0:8} is already in native/dev (${BASE:0:8}): nothing to land"; exit 0
fi
SYNC=
if [ -z "$DRY" ] && [ "$(git -C "$MAIN" symbolic-ref -q HEAD)" = refs/heads/native/dev ]; then
  SYNC=1
  git -C "$MAIN" diff --quiet --ignore-submodules HEAD \
    || die "the main checkout ($MAIN, native/dev) has uncommitted changes: they would be overwritten (commit or move them first)"
fi
if git -C "$MAIN" worktree list --porcelain | grep -xF "worktree $LW" > /dev/null; then
  git -C "$LW" merge --abort > /dev/null 2>&1
  git -C "$LW" checkout -q --detach --force "$BASE" && git -C "$LW" clean -fdq || die "cannot reset $LW"
else
  mkdir -p "$(dirname "$LW")"
  [ ! -e "$LW" ] || die "$LW exists but is not a worktree of $MAIN: move it away by hand"
  git -C "$MAIN" worktree add -q --detach "$LW" "$BASE" || die "cannot make the worktree $LW"
fi
if git -C "$LW" merge-base --is-ancestor "$BASE" "$SHA"; then
  git -C "$LW" checkout -q --detach "$SHA" || die "cannot check out $SHA"
  say "a fast-forward: native/dev ${BASE:0:8} -> ${SHA:0:8}"
else
  if ! git -C "$LW" "${GIT_ID[@]}" merge -q --no-ff --no-edit -m "Merge ${BRANCH:-${SHA:0:8}} into native/dev (land.sh)

${WHAT:-Documentation.}

$CO" "$SHA" > "$LOG.merge" 2>&1; then
    conf=$(git -C "$LW" diff --name-only --diff-filter=U | head -20 | tr '\n' ' ')
    git -C "$LW" merge --abort > /dev/null 2>&1
    die "${SHA:0:8} conflicts with native/dev ${BASE:0:8} (${conf:-see $LOG.merge}): merge native/dev into the branch, resolve, land again"
  fi
  say "merged ${SHA:0:8} with native/dev ${BASE:0:8}"
fi
NEW=$(git -C "$LW" rev-parse HEAD)
N8=${NEW:0:8}
say "the commit to land: $N8"

# --- the ref move and the main checkout (step 5's end), and the record
move_ref() {
  if [ -n "$DRY" ]; then
    [ "${LAND_TEST_FAIL:-}" != ref ] || { say "dry run: LAND_TEST_FAIL=ref: the ref move fails here (a test of the undo)"; return 1; }
    say "dry run: native/dev stays ${BASE:0:8} (a landing would move it to $N8)"; return 0
  fi
  git -C "$MAIN" update-ref -m "land.sh: $N8${BRANCH:+ ($BRANCH)}" refs/heads/native/dev "$NEW" "$BASE" || return 1
  say "native/dev: ${BASE:0:8} -> $N8"
  if [ -n "$SYNC" ]; then
    git -C "$MAIN" read-tree -m -u "$BASE" "$NEW" \
      || say "WARNING: native/dev moved, but the main checkout's files could not follow (git -C $MAIN read-tree -m -u ${BASE:0:8} $N8)"
  fi
}
record() { printf '%s  %s  %s  %s  %s  %s\n' "$(date '+%Y-%m-%d %H:%M')" "$N8" "${BASE:0:8}" "${BRANCH:-${SHA:0:8}}" "$1" "${WHAT:-}" >> "$LAND_HOME/landed.txt"; }

# --- --docs: .md files only, no build, no publish
if [ -n "$DOCS" ]; then
  other=$(git -C "$MAIN" diff --name-only "$BASE" "$NEW" | grep -v -E '\.md$' | head -10 | tr '\n' ' ')
  [ -z "$other" ] || die "--docs: more than .md files changed ($other): land it without --docs"
  [ -n "$(git -C "$MAIN" diff --name-only "$BASE" "$NEW")" ] || die "--docs: nothing changed"
  move_ref || die "native/dev moved while landing (outside land.sh): nothing landed, land again"
  [ -n "$DRY" ] || record docs
  say "$([ -n "$DRY" ] && echo "dry run: would land" || echo landed) $N8 (docs only: nothing built or published)"
  exit 0
fi

# --- the runtime's other DLLs, before the build (the renderer is built below, from the same commit)
pick_runtime

# --- 2. the build
PIN=$(git -C "$MAIN" ls-tree "$NEW" external/protocol | awk '{print $3}')
HAVE=$(git -C "$MAIN/external/protocol" rev-parse HEAD 2>/dev/null)
[ "$PIN" = "$HAVE" ] || die "the commit pins external/protocol at ${PIN:0:8}, the main checkout has ${HAVE:0:8} (git -C $MAIN submodule update external/protocol)"
safe_rmdir "$B"; mkdir -p "$(dirname "$B")" "$OUTB"
say "building $N8 (build-fast.sh win)"
(cd "$LW" && "${LOCKS[@]}" env FASTBUILD_OUT="$OUTB" JOBS=16 BUILD_QUEUE_LOCK="$BQ" BUILD_CACHE_EVICT=0 \
   PROTOCOL_GENERATED="$MAIN/external/protocol/protocol/generated" \
   PORTABLE_CACHE="${PORTABLE_CACHE:-$HOME/projects/build-cache/gen/astcache}" \
   port/native/build-fast.sh win --to "$B") || die "the build failed: nothing landed"
[ -f "$B/piconet-native.exe" ] || die "the build left no program: nothing landed"
[ "$(git -C "$LW" rev-parse HEAD)" = "$NEW" ] && [ -z "$(git -C "$LW" status --porcelain --untracked-files=no)" ] \
  || die "the build changed the tree it built ($LW): nothing landed"
BASELINE=$LW/port/native/app/tools/land-tree-failed.tsv
newfail=$(comm -23 <(cut -f1 "$OUTB/win/tree-failed.tsv" | sort -u) <(grep -v -E '^\s*(#|$)' "$BASELINE" | cut -f1 | sort -u))
[ -z "$newfail" ] || die "game units that no longer compile (not in land-tree-failed.tsv): $(echo $newfail) (errors: $OUTB/win/gen or OBJ.err): nothing landed"
say "built: $(sha256sum "$B/piconet-native.exe" | cut -c1-16); $(wc -l < "$OUTB/win/tree-failed.tsv") game units did not compile, as the baseline allows"
# --- 2b. the renderer, from the same tree (the one repo): aurora-present.dll + .pdb into the landing's runtime folder
say "building the renderer of $N8 (port/native/render/build-win.sh)"
(cd "$LW" && "${LOCKS[@]}" env BUILD_LOCKS= BUILD="$OUTR" BUILD_LOG="$LAND_HOME/render-win.log" port/native/render/build-win.sh) > /dev/null \
  || die "the renderer's build failed ($LAND_HOME/render-win.log): nothing landed"
safe_rmdir "$RTB"; mkdir -p "$RTB" || die "mkdir $RTB"
for f in $DLLS; do [ "$f" = aurora-present.dll ] || cp -p "$RT/$f" "$RTB/" || die "copy $f"; done
for f in $VC_DLLS; do [ ! -f "$RT/$f" ] || cp -p "$RT/$f" "$RTB/" || die "copy $f"; done
cp -p "$OUTR/aurora-present.dll" "$OUTR/aurora-present.pdb" "$RTB/" || die "copy the renderer"
for f in $FZR_LISTS; do cp -p "$OUTR/$f" "$RTB/" || die "copy the renderer's $f (its build puts it beside the library)"; done
echo "$NEW" > "$RTB/AURORA_COMMIT"
RT=$RTB; RTWHY="built from $N8 (+ $RTWHY's other DLLs)"
check_runtime

# --- 3. staging
BNAME=$(build_name "$N8")
stage "$B" "$LW/port/native/app/tools" "$BNAME"
stage_cache
say "staged $(winpath "$NB"); Aurora cache: $([ $KEEP_AUR = 1 ] && echo "$(basename "$T")'s $AURN, as its newest build" || echo "a new one, $AURN, filled by the start check${WARM:+ (warmed from $WARM)}")"

# --- 4. the gates
GATES=$LW/port/native/app/tools/land-gates.txt
[ -f "$GATES" ] || die "no $GATES"
while read -r -a g; do
  [ ${#g[@]} -gt 0 ] || continue; case ${g[0]} in \#*) continue;; esac
  name=${g[0]}; cmd=()
  if [ -n "$DRY" ] && [ -n "${LAND_GATES_ONLY+x}" ]; then
    case " $LAND_GATES_ONLY " in *" $name "*) ;; *) say "dry run: gate $name left out (LAND_GATES_ONLY)"; continue;; esac
  fi
  for a in "${g[@]:1}"; do
    case $a in @STAGE@) cmd+=("$NEXT");; @CHECK@) cmd+=("$CHK");; @EXE@) cmd+=("$NB/piconet-native.exe");;
               @WARM@) [ -z "$WARM" ] || cmd+=("$WARM");; *) cmd+=("$a");; esac
  done
  say "gate $name: ${cmd[*]}"
  t0=$(date +%s)
  (cd "$LW" && LAND_KEEP_AUR=$KEEP_AUR "${cmd[@]}") < /dev/null
  rc=$?
  [ $rc = 0 ] || { safe_rmdir "$NEXT"; die "gate $name failed (exit $rc): nothing landed, menu-dev and native/dev unchanged"; }
  say "gate $name passed in $(( $(date +%s) - t0 )) s"
done < "$GATES"
if [ $KEEP_AUR = 0 ] && [ ! -d "$NEXT/aur" ]; then
  [ -n "$DRY" ] && [ -n "${LAND_GATES_ONLY+x}" ] || { safe_rmdir "$NEXT"; die "the start check left no aur in $NEXT: nothing landed"; }
  mkdir -p "$NEXT/aur"; say "dry run: no start check ran: the new cache $AURN starts empty"
fi

# --- 5. the landing: the build into the folder, then native/dev, then `complete`. It waits for nothing: the build's
# folder is new, and no file of another build, running or not, is touched (the header).
LINE="$(date '+%Y-%m-%d %H:%M')  $N8${BRANCH:+ ($BRANCH)}  $WHAT"
DEST=$T/builds/$BNAME
now=$(git -C "$MAIN" rev-parse native/dev)
if [ "$now" != "$BASE" ]; then
  [ -n "$DRY" ] && say "dry run: native/dev moved meanwhile (${now:0:8}), outside the land lock" \
    || { safe_rmdir "$NEXT"; die "native/dev moved while landing (${BASE:0:8} -> ${now:0:8}, outside land.sh): nothing landed, land again"; }
fi
if [ -f "$T/CHANGES.txt" ]; then   # the publishing rule: what the folder runs now must be in what replaces it
  last=$(tr -d '\r' < "$T/CHANGES.txt" | awk 'NF >= 3 { c = $3 } END { print c }')
  if [ -n "$last" ] && ! { git -C "$MAIN" cat-file -e "$last^{commit}" 2>/dev/null && git -C "$MAIN" merge-base --is-ancestor "$last" "$NEW"; }; then
    if impn=$(import_native_holds "$last" "$NEW" "$MAIN"); then
      say "$(basename "$T") runs $last, a pre-import native/dev commit held by the import ${impn%% *} (import-native: ${impn#* })"
    elif [ -n "$DRY" ]; then say "dry run: $(basename "$T") runs $last, not in $N8 (a dry run's own folder: its merges are throwaway)"
    else safe_rmdir "$NEXT"; die "$(basename "$T") runs $last (CHANGES.txt), which is not in $N8: nothing landed"; fi
  fi
fi
# a dry run also asks the publishing rule of the REAL menu-dev (main 2026-11-22: d4's dry run printed "a landing would refuse here"
# and no one read it; land-one1 then refused at its end): a refusal there fails the dry run, after its folder is published
DRY_REFUSE=
if [ -n "$DRY" ] && [ -f "$REAL/CHANGES.txt" ]; then
  rlast=$(tr -d '\r' < "$REAL/CHANGES.txt" | awk 'NF >= 3 { c = $3 } END { print c }')
  if [ -n "$rlast" ] && ! { git -C "$MAIN" cat-file -e "$rlast^{commit}" 2>/dev/null && git -C "$MAIN" merge-base --is-ancestor "$rlast" "$NEW"; } \
     && ! import_native_holds "$rlast" "$NEW" "$MAIN" > /dev/null; then
    DRY_REFUSE="menu-dev runs $rlast (CHANGES.txt), which is not in $N8"
  fi
fi
unland() { safe_rmdir "$DEST"; [ $KEEP_AUR = 1 ] || safe_rmdir "$T/$AURN"; safe_rmdir "$NEXT"; }   # (not complete: never opened)
[ ! -e "$DEST" ] || { safe_rmdir "$NEXT"; die "$(winpath "$DEST") exists already: nothing landed"; }
mkdir -p "$T/builds" && mv -T "$NB" "$DEST" || { unland; die "could not move the build into $(winpath "$T")\\builds: nothing landed"; }
if [ $KEEP_AUR = 0 ]; then
  [ ! -e "$T/$AURN" ] && mv -T "$NEXT/aur" "$T/$AURN" || { unland; die "could not move the new cache into $(winpath "$T")\\$AURN: nothing landed"; }
fi
if ! move_ref; then
  say "native/dev moved while landing (outside land.sh): removing the new build's folder again"
  unland
  die "nothing landed: land again"
fi
printf '%s  %s\r\n' "$N8" "$(date '+%Y-%m-%d %H:%M:%S')" > "$DEST/complete" \
  || say "WARNING: native/dev is $N8, but $(winpath "$DEST") could not be marked complete: the start file still opens the build before (write the file \"complete\" there)"
printf '%s\r\n' "$LINE" >> "$T/CHANGES.txt" || say "WARNING: could not add the line to $(winpath "$T")\\CHANGES.txt: $LINE"
if [ -z "$DRY" ]; then
  record publish
  s=$(sum "$DEST/aurora-present.dll")   # the ledger: every Aurora menu-dev has run
  awk -v s="$s" '$4 == s { f = 1 } END { exit !f }' "$RUNTIMES" 2>/dev/null \
    || printf '%s  %s  %s  %s\n' "$(date '+%Y-%m-%d %H:%M')" "${RTAUR:-unknown}" "$s" "$RT" >> "$RUNTIMES"
fi
say "$([ -n "$DRY" ] && echo "dry run: published $N8 to" || echo "landed $N8: native/dev and") $(winpath "$DEST") ($LINE); Aurora cache $AURN ($([ $KEEP_AUR = 1 ] && echo "the folder's, kept" || echo 'new, from the check'))"
# after the landing (it has landed whatever happens below): the top of the folder, and the cleanup
CUR=$DEST
(top_files; retire_flat; mirror_runtime "$DEST"; safe_rmdir "$NEXT") \
  || say "WARNING: the folder's top was not all renewed (the landing itself is done)"
(prune) || say "WARNING: the cleanup did not finish (the landing itself is done)"
[ -z "$DRY_REFUSE" ] || die "dry run FAILED: $DRY_REFUSE: a real landing would refuse at the publishing rule"
exit 0
