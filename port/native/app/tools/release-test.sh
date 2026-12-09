#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# release-test.sh DIR: release.sh's plan and refusals (the home piconet-native, the bridge to piconet-launcher),
# through its fake network only: RELEASE_FAKE_NET=1 always, the live feeds from RELEASE_FAKE_FEEDS folders made here,
# TOKEN_FILE a path that does not exist. No network call, no token read, nothing written outside DIR.
# DIR: a NEW folder for the fake packages and every row's output (kept for reading). The publish rows go through
# release.sh's preflight, so run it on a CLEAN tree at the commit tested (APP_VERSION 0.7.0). Exit 0: every row passed.
# handbook/app.md "Updates and the package" (the bridge).
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd); R=$here/release.sh
T=${1:?release-test.sh DIR (a new folder)}
[ ! -e "$T" ] || { echo "release-test: $T exists (give a new folder)"; exit 2; }
mkdir -p "$T" && T=$(cd "$T" && pwd) || exit 2
HEAD=$(git -C "$here" rev-parse HEAD) || exit 2
[ -z "$(git -C "$here" status --porcelain)" ] || echo "release-test: the tree has changes: the publish rows will be refused by the preflight (commit first)"
export RELEASE_FAKE_NET=1 TOKEN_FILE=$T/no-token-here
unset RELEASE_FAKE_FEEDS

feedjson() {   # FILE CHANNEL VERSION:TYPE...: a feed file as package.sh's vpk writes it (the names the updater reads)
  python3 -I - "$@" <<'PY'
import json, sys
path, ch, specs = sys.argv[1], sys.argv[2], sys.argv[3:]
a = []
for s in specs:
    v, t = s.split(":")
    a.append({"PackageId": "Piconet.Launcher", "Version": v, "Type": t, "SHA1": "0" * 40, "SHA256": "0" * 64, "Size": 9,
              "FileName": f"Piconet.Launcher-{v}-{ch}-{t.lower()}.nupkg", "NotesMarkdown": "", "NotesHtml": ""})
json.dump({"Assets": a}, open(path, "w"))
PY
}
SEEDP=port/native/render/backends/aurora/seed/fzr_imm_seed.bin
seed() { git -C "$here" show "HEAD:$SEEDP" > "$1"; }   # FILE: the tree's seed at HEAD
manifest() {   # FILE COMMIT SYSTEM NAME:FILE...: a stage's manifest as release-stage.sh build writes it ("built" lines)
  local m=$1 c=$2 sys=$3 x; shift 3
  { echo "release-stage: the release files of commit $c ($sys), made by release-test.sh"; echo "commit $c"; echo "system $sys"
    for x in "$@"; do echo "built $(md5sum "${x#*:}" | cut -d' ' -f1) ${x%%:*}"; done; } > "$m"
}
mkstage() {   # DIR [STAMP]: a fake Windows stage of HEAD as release-stage.sh makes it (the program's stamp STAMP, else HEAD's)
  local d=$1 st=${2:-${HEAD:0:12}}
  mkdir -p "$d"
  printf 'fake Piconet 0.7.0 (build %s, Windows x86-64-v3)\n' "$st" > "$d/piconet-native.exe"
  echo "fake renderer of ${HEAD:0:12}" > "$d/aurora-present.dll"; seed "$d/fzr_imm_seed.bin"
  manifest "$d/STAGED_FROM" "$HEAD" win piconet-native.exe:"$d/piconet-native.exe" aurora-present.dll:"$d/aurora-present.dll" \
    fzr_imm_seed.bin:"$d/fzr_imm_seed.bin"
}
mkpkg() {   # OUT VERSION: a fake package folder release.sh takes as "packaged already" (Windows and Linux), its files
  local o=$1 v=$2 f p   # the stage's (the manifests kept beside it), its notes the filled text of notes.md
  mkdir -p "$o/pkg/feed" "$o/pkg/pack" "$o/pkg-linux/feed" "$o/pkg-linux/Piconet.AppDir/usr/bin"
  echo "version $v commit $HEAD pack Piconet.Launcher channel beta" > "$o/release.txt"
  p=$o/pkg/pack
  printf 'fake Piconet %s (build %s, Windows x86-64-v3)\n' "$v" "${HEAD:0:12}" > "$p/Piconet.exe"
  echo "fake renderer of ${HEAD:0:12}" > "$p/aurora-present.dll"; seed "$p/fzr_imm_seed.bin"
  manifest "$o/staged-from-win.txt" "$HEAD" win piconet-native.exe:"$p/Piconet.exe" aurora-present.dll:"$p/aurora-present.dll" \
    fzr_imm_seed.bin:"$p/fzr_imm_seed.bin"
  p=$o/pkg-linux/Piconet.AppDir/usr/bin
  printf 'fake Piconet %s (build %s, Linux x86-64-v3)\n' "$v" "${HEAD:0:12}" > "$p/piconet-native"
  echo "fake Linux renderer of ${HEAD:0:12}" > "$p/libaurora-present.so"; seed "$p/fzr_imm_seed.bin"
  manifest "$o/staged-from-linux.txt" "$HEAD" linux piconet-native:"$p/piconet-native" libaurora-present.so:"$p/libaurora-present.so" \
    fzr_imm_seed.bin:"$p/fzr_imm_seed.bin"
  cp "$T/notes.md" "$o/notes-packaged.md"; cp "$T/notes.md" "$o/notes-packaged-linux.md"
  for f in Piconet.Launcher-beta-Setup.exe Piconet.Launcher-beta-Portable.zip "Piconet.Launcher-$v-beta-full.nupkg" \
           "Piconet.Launcher-$v-beta-delta.nupkg"; do echo "fake $f" > "$o/pkg/feed/$f"; done
  feedjson "$o/pkg/feed/releases.beta.json" beta 0.6.5:Full "$v:Full" "$v:Delta"
  for f in Piconet-linux-x86_64.AppImage "Piconet.Launcher-$v-beta-linux-full.nupkg"; do echo "fake $f" > "$o/pkg-linux/feed/$f"; done
  feedjson "$o/pkg-linux/feed/releases.beta-linux.json" beta-linux "$v:Full"
}
mkfeed() {   # DIR NAME[.after] VERSION...: a fake live feed of the repository NAME
  local d=$1 n=$2 v s=(); shift 2
  mkdir -p "$d"
  for v in "$@"; do s+=("$v:Full"); done
  feedjson "$d/$n.json" beta "${s[@]}"
}

printf '### New\n\n- Piconet is one program now.\n' > "$T/notes.md"
mkpkg "$T/out-070" 0.7.0
mkdir -p "$T/linux-build" && : > "$T/linux-build/piconet-native"
mkdir -p "$T/from-065" "$T/from-070"
feedjson "$T/from-065/releases.beta.json" beta 0.6.4:Full 0.6.5:Full
feedjson "$T/from-070/releases.beta.json" beta 0.6.5:Full 0.7.0:Full
# the live feeds: OK (piconet-native not there yet, answering 404; after the publish it lists 0.7.0); the launcher's
# newest already 0.7.0; no launcher feed; the launcher at 0.6.4 (not --from's newest); the home silent after its publish
mkfeed "$T/feeds-ok" piconet-launcher 0.6.4 0.6.5; mkfeed "$T/feeds-ok" piconet-native.after 0.7.0
mkfeed "$T/feeds-launcher-070" piconet-launcher 0.6.5 0.7.0
mkdir -p "$T/feeds-none"
mkfeed "$T/feeds-launcher-064" piconet-launcher 0.6.4
mkfeed "$T/feeds-home-silent" piconet-launcher 0.6.5

FAILS=0; ROWS=0; FEEDS=
run() {   # NAME EXIT ARGS...: release.sh ARGS... (FEEDS: the live feeds' folder), its exit code compared
  NAME=$1; local want=$2; shift 2
  ROWS=$((ROWS + 1)); OK=1
  if [ -n "$FEEDS" ]; then RELEASE_FAKE_FEEDS=$FEEDS "$R" "$@" > "$T/$NAME.txt" 2>&1; else "$R" "$@" > "$T/$NAME.txt" 2>&1; fi
  RC=$?
  [ "$RC" = "$want" ] || bad "exit $RC, not $want"
}
bad() { OK=0; echo "    $NAME: $*"; }
has() { local p; for p in "$@"; do grep -qF -- "$p" "$T/$NAME.txt" || bad "no line with: $p"; done; }
lacks() { local p; for p in "$@"; do ! grep -qF -- "$p" "$T/$NAME.txt" || bad "a line with: $p"; done; }
order() {   # PATTERN...: each one's first line after the one before's
  local last=0 n p
  for p in "$@"; do
    n=$(grep -nF -- "$p" "$T/$NAME.txt" | head -1 | cut -d: -f1)
    [ -n "$n" ] && [ "$n" -gt "$last" ] || { bad "missing or out of order: $p"; return; }
    last=$n
  done
}
line_lacks() {   # LINE_PATTERN WORD...: the first line with LINE_PATTERN has none of the WORDs
  local l w; l=$(grep -F -m1 -- "$1" "$T/$NAME.txt") || { bad "no line with: $1"; return; }
  shift
  for w in "$@"; do [[ $l != *"$w"* ]] || bad "the line names $w: $l"; done
}
line_has() {
  local l w; l=$(grep -F -m1 -- "$1" "$T/$NAME.txt") || { bad "no line with: $1"; return; }
  shift
  for w in "$@"; do [[ $l == *"$w"* ]] || bad "the line lacks $w: $l"; done
}
row_end() {
  if [ "$OK" = 1 ]; then echo "PASS $NAME"; else echo "FAIL $NAME (its output: $T/$NAME.txt)"; FAILS=$((FAILS + 1)); fi
}
NATIVE=piconet-live/piconet-native; LAUNCHER=piconet-live/piconet-launcher

# 1. the plan of 0.7.0 with the bridge (no publish flag): both uploads, each with its repository, tag, files and
#    latest state, in the order home draft -> bridge draft -> publish home -> (home read back) -> publish bridge
run plan-bridge 0 0.7.0 --out "$T/out-070" --from "$T/from-065" --bridge-launcher --linux "$T/linux-build" --linux-first-release
order "== the release's files, to the home https://github.com/$NATIVE/releases/tag/v0.7.0" \
      "== THE BRIDGE's files, to https://github.com/$LAUNCHER/releases/tag/v0.7.0" \
      "3a. the home:" "$NATIVE: a DRAFT release v0.7.0" "gh release create v0.7.0 --repo $NATIVE --draft" \
      "3b. THE BRIDGE:" "$LAUNCHER: a DRAFT release v0.7.0" "gh release create v0.7.0 --repo $LAUNCHER --draft" \
      "4a. the home:" "$NATIVE: v0.7.0 published, marked the LATEST release" "gh release edit v0.7.0 --repo $NATIVE" \
      "4b. the home's address read back: https://github.com/$NATIVE/releases/latest/download/releases.beta.json" \
      "4c. THE BRIDGE:" "$LAUNCHER: v0.7.0 published, marked the LATEST release" "gh release edit v0.7.0 --repo $LAUNCHER"
line_has "gh release create v0.7.0 --repo $NATIVE" Setup.exe Portable.zip 0.7.0-beta-full.nupkg 0.7.0-beta-delta.nupkg \
  releases.beta.json Piconet-linux-x86_64.AppImage beta-linux-full.nupkg releases.beta-linux.json release-text.md
line_has "gh release create v0.7.0 --repo $LAUNCHER" 0.7.0-beta-full.nupkg 0.7.0-beta-delta.nupkg releases.beta.json release-text-bridge.md
line_lacks "gh release create v0.7.0 --repo $LAUNCHER" Setup Portable AppImage beta-linux
line_has "gh release edit v0.7.0 --repo $NATIVE" --latest --draft=false --prerelease=false
line_has "gh release edit v0.7.0 --repo $LAUNCHER" --latest --draft=false --prerelease=false release-text-bridge.md
has "its first line \"Piconet has moved to [github.com/$NATIVE](https://github.com/$NATIVE)\"" \
    "https://github.com/$NATIVE/releases/download/v0.7.0/Piconet.Launcher-beta-Setup.exe"
lacks "NET (fake" "REFUSED"
has "https://github.com/$NATIVE/releases/download/v0.7.0/Piconet-linux-x86_64.AppImage"
[ "$(head -1 "$T/out-070/release-text-bridge.md")" = "Piconet has moved to [github.com/$NATIVE](https://github.com/$NATIVE)" ] ||
  bad "the bridge text's first line: $(head -1 "$T/out-070/release-text-bridge.md")"
row_end
# (the site's links are the home's)
NAME=plan-bridge-site; ROWS=$((ROWS + 1)); OK=1
grep -q "\"url\": \"https://github.com/$NATIVE/releases/download/v0.7.0/Piconet.Launcher-beta-Setup.exe\"" "$T/out-070/site-release.json" ||
  bad "site-release.json's url is not the home's"
! grep -q piconet-launcher "$T/out-070/site-release.json" "$T/out-070/download.md" || bad "the site's data or the download section names piconet-launcher"
row_end

# 2. the bridge's refusals
run refuse-bridge-no-from 3 0.7.0 --out "$T/out-070" --bridge-launcher
has "release: REFUSED (bridge): --bridge-launcher without --from (the 0.6.5 feed)" "--bridge-without-delta"
row_end
run plan-bridge-no-delta 0 0.7.0 --out "$T/out-070" --bridge-launcher --bridge-without-delta
has "THE BRIDGE HAS NO DELTA (--bridge-without-delta)"
line_lacks "gh release create v0.7.0 --repo $LAUNCHER" delta.nupkg Setup Portable
row_end
run refuse-bridge-after-070 3 0.7.1 --out "$T/out-071-refused" --bridge-launcher --from "$T/from-065"
has "release: REFUSED (bridge): --bridge-launcher is for 0.7.0 alone: the bridge is a one-time step" "--bridge-again forces it"
[ ! -e "$T/out-071-refused" ] || bad "the refusal made its output folder"
row_end
run plan-bridge-again 0 0.7.1 --out "$T/out-071-again" --bridge-launcher --bridge-again --from "$T/from-065"
order "3a. the home:" "gh release create v0.7.1 --repo $NATIVE" "3b. THE BRIDGE:" "gh release create v0.7.1 --repo $LAUNCHER"
row_end
run refuse-bridge-not-newer-from 3 0.7.0 --out "$T/out-070" --bridge-launcher --from "$T/from-070"
has "release: REFUSED (bridge): 0.7.0 is not newer than 0.7.0, the newest in --from's feed"
row_end
run refuse-bridge-alone-word 1 0.7.0 --out "$T/out-070" --bridge-again --from "$T/from-065"
has "--bridge-without-delta / --bridge-again without --bridge-launcher"
row_end
# (publish flags, the fake network: the live feeds' checks)
FEEDS=$T/feeds-launcher-070
run refuse-bridge-not-newer-live 3 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --bridge-launcher --upload-feed
has "release: REFUSED (bridge): 0.7.0 is not newer than 0.7.0, the newest in $LAUNCHER's live feed (the bridge is made once)"
lacks "release create"
row_end
FEEDS=$T/feeds-none
run refuse-bridge-launcher-not-found 3 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --bridge-launcher --upload-feed
has "the live feed of $NATIVE: not found (no release there yet: 0.7.0 is its first)" "release: REFUSED (bridge): $LAUNCHER has no latest release"
lacks "release create"
row_end
FEEDS=$T/feeds-launcher-064
run refuse-bridge-delta-base 3 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --bridge-launcher --upload-feed
has "release: REFUSED (bridge): --from's newest is 0.6.5, $LAUNCHER's latest is 0.6.4"
row_end

# 3. the whole publish through the fake: the calls in their order; the bridge held while the home does not answer
FEEDS=$T/feeds-ok
run publish-bridge-fake 0 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --bridge-launcher --linux "$T/linux-build" \
  --linux-first-release --notes "$T/notes.md" --upload-feed --github-release
order "NET (fake, not run): GET https://github.com/$NATIVE/releases/latest/download/releases.beta.json" \
      "the live feed of $NATIVE: not found (no release there yet: 0.7.0 is its first)" \
      "NET (fake, not run): GET https://github.com/$LAUNCHER/releases/latest/download/releases.beta.json" \
      "the live feed of $LAUNCHER: newest 0.6.5 (older than 0.7.0; the delta is from it)" \
      "NET (fake, not run): gh release create v0.7.0 --repo $NATIVE --draft" \
      "NET (fake, not run): gh release create v0.7.0 --repo $LAUNCHER --draft" \
      "NET (fake, not run): gh release view v0.7.0 --repo $NATIVE" \
      "NET (fake, not run): gh release edit v0.7.0 --repo $NATIVE" \
      "(read back after the publish)" "the home's address answers: its live feed's newest is 0.7.0" \
      "NET (fake, not run): gh release view v0.7.0 --repo $LAUNCHER" \
      "NET (fake, not run): gh release edit v0.7.0 --repo $LAUNCHER" "release: done: --upload-feed --github-release"
line_lacks "NET (fake, not run): gh release create v0.7.0 --repo $LAUNCHER" Setup Portable AppImage beta-linux
line_has "NET (fake, not run): gh release create v0.7.0 --repo $NATIVE" Setup.exe Portable.zip Piconet-linux-x86_64.AppImage
lacks "REFUSED"
row_end
FEEDS=$T/feeds-home-silent
run publish-bridge-held 3 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --bridge-launcher --notes "$T/notes.md" \
  --upload-feed --github-release
has "NET (fake, not run): gh release edit v0.7.0 --repo $NATIVE" "THE BRIDGE IS NOT (its draft waits)" \
    "gh release edit v0.7.0 --repo $LAUNCHER --draft=false"
lacks "NET (fake, not run): gh release edit v0.7.0 --repo $LAUNCHER"
row_end

# 4. without the bridge: piconet-native alone
FEEDS=$T/feeds-ok
run publish-plain-fake 0 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --notes "$T/notes.md" --upload-feed --github-release
order "NET (fake, not run): gh release create v0.7.0 --repo $NATIVE" "NET (fake, not run): gh release edit v0.7.0 --repo $NATIVE"
lacks piconet-launcher "THE BRIDGE"
row_end
FEEDS=
run plan-071 0 0.7.1 --out "$T/out-071" --from "$T/from-070"
has "release: the home $NATIVE" "gh release create v0.7.1 --repo $NATIVE" "gh release edit v0.7.1 --repo $NATIVE" \
    "https://github.com/$NATIVE/releases/download/v0.7.1/Piconet.Launcher-beta-Setup.exe"
lacks piconet-launcher "THE BRIDGE" "NET (fake"
row_end
# (an older refusal still there: --linux takes the program folder)
run refuse-linux-appimage 1 0.7.1 --out "$T/out-071" --linux "$T/x.AppImage"
has "--linux takes the built Linux program folder"
row_end

# 5. the release's files: one way to make them (release-stage.sh), checked in every run, the dry run too: a stage's
#    program, renderer and seed are the commit's (its manifest STAGED_FROM; the program's stamp; the tree's seed)
mkstage "$T/stage-ok"
NAME=stage-check-ok; ROWS=$((ROWS + 1)); OK=1
"$here/release-stage.sh" check win "$T/stage-ok" "$HEAD" > "$T/$NAME.txt" 2>&1 || bad "exit $?, not 0"
has "release-stage: win stage $T/stage-ok: the files of ${HEAD:0:12}: program stamp ${HEAD:0:12}"
row_end
mkdir -p "$T/stage-none" && cp "$T/stage-ok/piconet-native.exe" "$T/stage-ok/aurora-present.dll" "$T/stage-none/"
run refuse-stage-no-manifest 3 0.7.0 --out "$T/out-stage-none" --from "$T/from-065" --build-dir "$T/stage-none"
has "has no manifest ($T/stage-none/STAGED_FROM)" "release: REFUSED (build): $T/stage-none does not hold the win files of ${HEAD:0:12}"
lacks "running: tools/package.sh"
row_end
mkstage "$T/stage-renderer"; echo "another build's renderer (menu-dev's)" > "$T/stage-renderer/aurora-present.dll"
run refuse-stage-renderer 3 0.7.0 --out "$T/out-stage-renderer" --from "$T/from-065" --build-dir "$T/stage-renderer"
has "REFUSED: $T/stage-renderer/aurora-present.dll is not the file the stage made" "release: REFUSED (build):"
lacks "running: tools/package.sh"
row_end
OTHER=$(git -C "$here" rev-parse HEAD~1)
mkstage "$T/stage-commit"; sed -i "s/^commit .*/commit $OTHER/" "$T/stage-commit/STAGED_FROM"
run refuse-stage-commit 3 0.7.0 --out "$T/out-stage-commit" --from "$T/from-065" --build-dir "$T/stage-commit"
has "is the stage of commit $OTHER, not the released ${HEAD:0:12}"
row_end
mkstage "$T/stage-stamp" "${HEAD:0:12}+changes"
run refuse-stage-stamp 3 0.7.0 --out "$T/out-stage-stamp" --from "$T/from-065" --build-dir "$T/stage-stamp"
has "the program's build stamp is \"${HEAD:0:12}+changes\", not ${HEAD:0:12} with no changes"
row_end
mkstage "$T/stage-seed"; echo "another seed" > "$T/stage-seed/fzr_imm_seed.bin"
manifest "$T/stage-seed/STAGED_FROM" "$HEAD" win piconet-native.exe:"$T/stage-seed/piconet-native.exe" \
  aurora-present.dll:"$T/stage-seed/aurora-present.dll" fzr_imm_seed.bin:"$T/stage-seed/fzr_imm_seed.bin"
run refuse-stage-seed 3 0.7.0 --out "$T/out-stage-seed" --from "$T/from-065" --build-dir "$T/stage-seed"
has "fzr_imm_seed.bin is not the seed of ${HEAD:0:12}"
row_end
mkstage "$T/stage-rt"; sed -i 's/^built \([0-9a-f]*\) aurora-present.dll$/runtime \1 aurora-present.dll/' "$T/stage-rt/STAGED_FROM"
run refuse-stage-runtime-renderer 3 0.7.0 --out "$T/out-stage-rt" --from "$T/from-065" --build-dir "$T/stage-rt"
has "names no aurora-present.dll built from the commit"
row_end
mkpkg "$T/out-swap" 0.7.0; echo "another build's renderer (menu-dev's)" > "$T/out-swap/pkg/pack/aurora-present.dll"
run refuse-pack-renderer 3 0.7.0 --out "$T/out-swap" --from "$T/from-065"
has "REFUSED: $T/out-swap/pkg/pack/aurora-present.dll is not the file the stage made" "release: REFUSED (package):"
row_end
run refuse-linux-stage 3 0.7.0 --out "$T/out-linux-none" --from "$T/from-065" --linux "$T/linux-build" --linux-first-release
has "$T/linux-build has no manifest" "release: REFUSED (package-linux): $T/linux-build does not hold the linux files"
lacks "running: tools/package-linux.sh"
row_end

# 6. one check function: the dry run refuses what the publish refuses (the arguments' rules), before anything is made
run refuse-linux-first-dry 3 0.7.0 --out "$T/out-070" --from "$T/from-065" --bridge-launcher --linux "$T/linux-build"
has "release: REFUSED (checks): no --linux-from (the earlier Linux feed)" "--linux-first-release when there is none"
lacks "== step"
row_end
FEEDS=$T/feeds-ok
run refuse-linux-first-publish 3 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --bridge-launcher --linux "$T/linux-build" --upload-feed
has "release: REFUSED (checks): no --linux-from (the earlier Linux feed)"
lacks "NET (fake"
row_end
FEEDS=
run refuse-no-from-dry 3 0.7.0 --out "$T/out-070"
has "release: REFUSED (checks): no --from (the earlier feed)"
row_end
run plan-says-publish-checks 0 0.7.0 --out "$T/out-070" --from "$T/from-065"
has "release: a publish now would refuse (checks): no --commit: name the commit released" \
    "release: a publish now would refuse (checks): --github-release needs --notes FILE" "release: the checks: a publish now would refuse 2 thing(s)"
row_end
run plan-checks-pass 0 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --notes "$T/notes.md"
has "release: the checks: none refused"
lacks "a publish now would refuse"
row_end

# 7. the notes: "build ?" and "date ?" filled in the text the script makes (the owner's file left as it is); any other
#    lone "?" refused; a publish on another day than the package's refused
printf '## Version 0.7.0 \xc2\xb7 build ? (date ?)\n\nText.\n\n### New\n\n- One program.\n' > "$T/notes-q.md"
cp "$T/notes-q.md" "$T/notes-q.orig"
run notes-filled 0 0.7.0 --out "$T/out-070" --from "$T/from-065" --notes "$T/notes-q.md"
DAY=$(LC_ALL=C date '+%-d %B %Y')
[ "$(head -1 "$T/out-070/release-text.md")" = "## Version 0.7.0 · build ${HEAD:0:7} ($DAY)" ] || bad "release-text.md's first line: $(head -1 "$T/out-070/release-text.md")"
grep -qF "## Version 0.7.0 · build ${HEAD:0:7} ($DAY)" "$T/out-070/site-notes.md" || bad "the site's notes page lacks the filled heading"
cmp -s "$T/notes-q.md" "$T/notes-q.orig" || bad "the notes file itself was changed"
has "release: the notes $T/notes-q.md filled into $T/out-070/notes.md: ## Version 0.7.0 · build ${HEAD:0:7} ($DAY)" \
    "a publish now would refuse (checks): the Windows package's notes"
row_end
printf '## Version 0.7.0 \xc2\xb7 build ? (date ?)\n\n- The download is ? MB. Why? Because.\n' > "$T/notes-left.md"
run refuse-notes-placeholder 3 0.7.0 --out "$T/out-070" --from "$T/from-065" --notes "$T/notes-left.md"
has "line 3: - The download is ? MB. Why? Because." "release: REFUSED (notes): $T/notes-left.md has a \"?\" placeholder"
row_end
FEEDS=$T/feeds-ok
run refuse-notes-other-day 3 0.7.0 --out "$T/out-070" --commit "$HEAD" --from "$T/from-065" --notes "$T/notes-q.md" --upload-feed --github-release
has "release: REFUSED (checks): the Windows package's notes ($T/out-070/notes-packaged.md) are not this run's text"
lacks "NET (fake"
row_end
FEEDS=

# 8. the names check (names-scan.py; handbook/app.md "Private names in shipped files"): a made-up name, in a list kept
#    outside the repository (PICONET_PRIVATE_NAMES), planted in a package's file, then in a file that leaves the PC
printf '# made up by release-test.sh\nZq Planted Realname\n' > "$T/private-names"
plant() { python3 -I -c 'import sys; open(sys.argv[1], "wb").write(b"\0" + "Zq Planted Realname".encode("utf-16-le"))' "$1"; }
cp -rp "$T/out-070" "$T/out-names-pack" && plant "$T/out-names-pack/pkg/pack/planted.dll"
export PICONET_PRIVATE_NAMES=$T/private-names
TS=$T; case $T in "$HOME"/*) TS="~${T#"$HOME"}";; esac   # (names-scan.py prints a path under the home folder as ~/...)
run refuse-names-pack 3 0.7.0 --out "$T/out-names-pack" --from "$T/from-065"
has "names-scan: REFUSED: $TS/out-names-pack/pkg/pack/planted.dll: listed name 1 times (0 UTF-8, 1 UTF-16)" \
    "holds the building user's name or home path"
lacks "Zq Planted" "Realname"
row_end
cp -rp "$T/out-070" "$T/out-names-feed" &&
  python3 -I -c '
import sys, zipfile
with open(sys.argv[1], "wb") as f:
    f.write(b"MZ" + b"\0" * 64)
with zipfile.ZipFile(sys.argv[1], "a", zipfile.ZIP_DEFLATED) as z:
    z.writestr("lib/app/Piconet.exe", "built by Zq Planted Realname")
' "$T/out-names-feed/pkg/feed/Piconet.Launcher-beta-Setup.exe"
run refuse-names-feed 3 0.7.0 --out "$T/out-names-feed" --from "$T/from-065"
has "names-scan: REFUSED: $TS/out-names-feed/pkg/feed/Piconet.Launcher-beta-Setup.exe!lib/app/Piconet.exe: listed name 1 times" \
    "release: REFUSED (names): a file that would leave this PC holds the building user's name or home path"
lacks "Zq Planted" "Realname"
row_end
run names-clean-pass 0 0.7.0 --out "$T/out-070" --from "$T/from-065"
has "names-scan: 0 file(s) with a hit" "listed name"
lacks "REFUSED (names)"
row_end
unset PICONET_PRIVATE_NAMES

echo
if [ "$FAILS" = 0 ]; then echo "release-test: PASS: $ROWS of $ROWS rows ($T)"; exit 0; fi
echo "release-test: FAIL: $FAILS of $ROWS rows ($T)"; exit 1
