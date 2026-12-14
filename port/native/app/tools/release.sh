#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# release.sh VERSION [options]: a release of the native program, its steps in order: build, package, (signing: none),
# upload the feed, publish the GitHub release, update the site. Without a publish flag it is a DRY RUN: it prints
# what every step would do (the commands, the files with their sizes and SHA-256, where they go) and changes nothing
# outside its output folder. README.md "The package and the updater"; handbook/app.md "Updates and the package".
#
# THE RULE (safety):
#   - Each publish step runs only with its own flag: --upload-feed, --github-release, --update-site. No flag implies
#     another; without them nothing is uploaded, published or written outside OUT.
#   - THE RELEASE's FILES are made ONE way: tools/release-stage.sh (--build; --linux build) builds the program AND the
#     renderer (render/build-win.sh; tools/build-aurora-linux.sh) from the commit released, the seed the tree's own, and
#     writes the stage's manifest STAGED_FROM (every file's MD5, "built" from the commit or "runtime"). A runtime folder
#     (--runtime) gives ONLY the third-party libraries (SDL, libpng, zlib, the Visual C++ ones; Velopack's from its own
#     folder). Every run (the dry run too) REFUSES to package a stage (--build's, --build-dir's, --linux's) or to go on
#     with a package (OUT/pkg, OUT/pkg-linux) whose program, renderer or seed is not the released commit's: release-stage.sh
#     check (the manifest names the commit, each file's MD5 holds, the program's build stamp is the commit's with no
#     changes, the seed's bytes are the commit's seed).
#   - THE CHECKS are ONE function (checks below), the same for the dry run and the publish: the rules of WHAT is released
#     (--from or --first-release, --linux-from or --linux-first-release, the versions newer than the earlier feeds', the
#     files' stamps, the notes' placeholders) are refused in every run; the publish's own (the worktree clean, its HEAD
#     the commit named by --commit, VERSION the program's APP_VERSION at that commit, the package made, the package's
#     notes this publish's, --notes for --github-release, --site for --update-site) are refused by a publish step,
#     before any network call, and said one by one by a dry run ("a publish now would refuse"). Then a publish asks the
#     live feeds (the network) and refuses unless VERSION is newer there too: the home's (a "not found" there is taken for
#     0.7.0 alone, its first release), and with --bridge-launcher piconet-launcher's (whose newest must be --from's
#     newest: the delta is from the version its players have).
#   - THE NOTES (--notes FILE, the owner's, never edited here): the text this script makes from them (OUT/notes.md: the
#     package's notes, the GitHub text, the site's page) has "build ?" filled with the released commit's short stamp
#     (7 characters, as 0.6.5's "## Version 0.6.5 · build 6907a9a (13 November 2026)") and "date ?" with the date of
#     this run ("29 November 2026"); a "?" standing alone anywhere else is a placeholder it cannot fill: REFUSED. The
#     package keeps the text it was made with (OUT/notes-packaged*.md): a publish on another day than the package's is
#     refused (package again: a new --out with --build-dir OLD/build).
#   - Every network call goes through one function, net(), its repository an argument. RELEASE_FAKE_NET=1 replaces it
#     (and the site's file writes) by a printer: the refusals and the plan are tested that way, never against GitHub
#     (tools/release-test.sh; RELEASE_FAKE_FEEDS=DIR gives the fake live feeds, net() below).
#   - The token is read inside net(), at the moment of use, from TOKEN_FILE (~/.config/fzgx/github-token-classic, the
#     file the 0.6.5 release used). It is never printed, never in a URL, a log or a file, and xtrace is off around
#     it. gh takes it as GH_TOKEN in its own environment only.
#   - An agent never runs a publish flag, not even to test it (handbook/README.md: releases need the owner).
#   - Before a release, on the build to be released: the whole smoke test, SMOKE_FULL=1 tools/smoke-gate.sh EXE
#     (handbook/driver.md "The smoke test": every page, every course, a lap, a lobby race on a local server; a
#     landing's gate runs only its boot and lap parts). This script does not run it.
#
# Where a release goes (the owner, 2026-11-29: "Yes, we will be doing a bridge. And releasing this as piconet-native."):
#   - THE HOME: github.com/piconet-live/piconet-native, the program's own repository. The program's feed is its
#     "latest release" download link (app/app_update.c UPDATE_FEED, the one place it is written). Every release goes
#     there: the Windows feed, Setup, the portable zip, and with --linux the Linux feed and AppImage; the site's
#     download links point there. 0.7.1 and every later version go there ALONE. Until the owner creates and pushes
#     the repository its address answers "not found" (a copy of 0.7.0 says "Couldn't check" and tries again later).
#   - THE BRIDGE (--bridge-launcher, 0.7.0 alone): the 0.6.5 launcher looks only at
#     github.com/piconet-live/piconet-launcher/releases/latest/download (Launcher.App/Branding.cs UpdateFeed in
#     ~/projects/release-065/piconet-launcher, read as a plain web folder by Velopack's SimpleWebSource; built into
#     every installed 0.6.x copy). So 0.7.0 is published there ONE LAST TIME, marked latest: the Windows feed's files
#     alone (releases.beta.json, the full package, the delta from 0.6.5 made by --from), the home's text with one
#     first line "Piconet has moved to github.com/piconet-live/piconet-native". An installed or portable 0.6.5 finds
#     0.7.0 there and updates into it; 0.7.0 then looks at the home. Never the Linux files (Linux had no 0.6.x), never
#     Setup or the portable zip (new players download from the home). It is ONE-TIME: refused for another version
#     unless --bridge-again; the owner archives piconet-launcher (and piconet-runner) a few days after the release,
#     and an archived repository takes no new release.
#   - THE ORDER, so the launcher's players are only sent to a release whose own address already works: the home's
#     draft, the bridge's draft (--upload-feed); the home published, its live feed read back (it must list VERSION as
#     its newest, else the bridge is held and the command to publish it later is said), then the bridge published
#     (--github-release).
#   - Pack id Piconet.Launcher, channel beta (the 0.6.5 release's; package.sh's real ones): an installed 0.6.5
#     recognises its update by them, so they stay. The files the feed holds, as the 0.6.5 release uploaded them
#     (D:\FZero\release-060\work\release\v065b, logs/07-upload.log) and as Velopack's library asks for them:
#     releases.beta.json, Piconet.Launcher-VERSION-beta-full.nupkg, Piconet.Launcher-VERSION-beta-delta.nupkg (with
#     --from), Piconet.Launcher-beta-Setup.exe, and the portable zip Piconet.Launcher-beta-Portable.zip (the name
#     0.6.5's had: package.sh; a copy that keeps every file in its own folder and updates itself, app_paths.h). A
#     release: tag vVERSION, title "Piconet VERSION", published, not a pre-release, the latest (the "latest release"
#     link skips drafts and pre-releases). Both repositories' releases are made by ONE path, gh with the files named
#     (`gh release create --draft`, then `gh release edit` publishes): 0.6.5's was `vpk "[win]" upload github`, which
#     uploads every asset the feed lists (Setup and the zip too) and so cannot make the bridge's.
#   - The site (piconet-site; 0.6.5's checkout ~/projects/site-061, branch release/0.6.5, commit 1b3cd14): the
#     download link src/data/release.json ({version, date, url, size, sha256} of the Setup, as 0.6.5's; and
#     "portable": {url, size, sha256} of the portable zip, "linux": the AppImage's with --linux: data only, the site's
#     download page names neither yet) and the notes page src/content/notes/X-Y-Z.md (frontmatter version, date,
#     order, summary, highlights), as piconet-gates' release/site.py wrote them. The script writes them and commits nothing; committing, merging and deploying the
#     site are the owner's (the site is the Fly app piconet-site, fly.toml; its deploy command is unverified here and
#     this script runs no Fly command).
#   - The tag's target: not named (gh's default, the repository's default branch; vpk's too), in both: the native
#     program's commit is not in piconet-launcher, and whether it is in piconet-native depends on what the owner
#     pushes there (unverified).
#
#   VERSION              three numbers (0.7.0); must be APP_VERSION of app/app_version.h at the commit
# Options:
#   --out DIR            the output folder [D:\FZero\release-VERSION, /mnt/d/FZero/release-VERSION]: new, or an earlier
#                        run's of the same VERSION, commit, pack id and channel (its package is then used as it is)
#   --commit SHA         the commit released (a publish step requires it: HEAD must be it) [HEAD]
#   --build              build it (the clean commit only, HEAD the commit): tools/release-stage.sh build win OUT/build:
#                        the program (build-fast.sh win) and the renderer (render/build-win.sh) of the commit, the seed
#                        the tree's, the third-party libraries (--runtime), Velopack's library, the fonts; STAGED_FROM
#   --build-dir DIR      a stage release-stage.sh made instead (an earlier OUT/build: its STAGED_FROM checked; a menu-dev
#                        build folder or a stage put together by hand has none and is refused)
#   --runtime DIR        where --build takes the third-party libraries ONLY [the newest menu-dev build's]
#   --from DIR           the earlier feed (a release's feed folder: releases.beta.json and its full package): the delta
#                        from it, and the feed file that lists every version (package.sh --from)
#   --first-release      there is no earlier feed: a publish step goes on without --from
#   --notes FILE         the release's text (markdown, written by the owner): filled ("THE NOTES" above: OUT/notes.md) the
#                        package's release notes; with the script's own "### Download" section after it
#                        (OUT/release-text.md: the installer, the portable zip, the AppImage with --linux, each with its
#                        link and size) the GitHub release's text and the site's notes page
#   --linux DIR|build    the Linux program too: DIR a Linux stage release-stage.sh made (release-stage.sh build linux DIR:
#                        piconet-native and libaurora-present.so of the commit, the seed, fonts/; its STAGED_FROM checked),
#                        or the word build: made here into OUT/build-linux (the clean commit only, as --build). Packed by
#                        package-linux.sh into OUT/pkg-linux with the pack id, the Linux channel
#                        (CHANNEL-linux: beta-linux; a feed file is one channel's, and the Windows full package's name
#                        would be the Linux one's on one channel) and the download name Piconet-linux-x86_64.AppImage.
#                        Its feed (releases.beta-linux.json, the full package, the delta with --linux-from) and the
#                        AppImage go to the same release; an installed AppImage updates from releases.beta-linux.json
#   --linux-from DIR     the earlier Linux feed (releases.beta-linux.json and its full package): the Linux delta, and the
#                        feed file that lists every Linux version
#   --linux-first-release  there is no earlier Linux feed (0.7.0: the first): a publish step goes on without --linux-from
#   --site DIR           the site's checkout (--update-site needs it; named, never assumed)
#   --bridge-launcher    THE BRIDGE (0.7.0 alone, "Where a release goes"): the publish steps ALSO make release vVERSION
#                        in piconet-launcher (the Windows feed's files; marked latest, after the home's). It needs
#                        --from (the 0.6.5 feed: the delta) or --bridge-without-delta, and VERSION newer than --from's
#                        and piconet-launcher's newest; refused for a version other than 0.7.0 unless --bridge-again
#   --bridge-without-delta  the bridge with no delta: Velopack takes a feed of one full package (every 0.6.5 player
#                        downloads all of it); the explicit word in place of --from
#   --bridge-again       the bridge for a version other than 0.7.0: the second explicit word (it is a one-time step)
#   --upload-feed        PUBLISH: upload the feed files and Setup (and --linux's feed and AppImage) to a DRAFT release
#                        vVERSION on the home (and with --bridge-launcher the Windows feed's files to piconet-launcher's)
#   --github-release     PUBLISH: make the draft vVERSION the published latest release, its text --notes (players
#                        get the update from this moment); with --bridge-launcher then piconet-launcher's
#   --update-site        PUBLISH: write the site's download link and notes page (not committed, not deployed)
# Signing: deferred, 0.7 ships unsigned. The one place it goes is marked SIGNING below (package.sh --sign TEMPLATE).
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd); app=$(cd "$here/.." && pwd); repo=$(cd "$app/../../.." && pwd)
REPO=piconet-live/piconet-native              # the home: every release (app/app_update.c UPDATE_FEED reads it)
REPO_URL=https://github.com/$REPO
BRIDGE_REPO=piconet-live/piconet-launcher     # the 0.6.5 launcher's feed: --bridge-launcher alone
BRIDGE_VERSION=0.7.0                          # the one version the bridge is for (and the home's first release)
feed_url() { echo "https://github.com/$1/releases/latest/download"; }   # REPO: its live feed's folder
FEED_URL=$(feed_url "$REPO")
PACK_ID=Piconet.Launcher
CHANNEL=beta
LCHANNEL=$CHANNEL-linux                  # the Linux channel: Windows' + "-linux"
LAPPIMAGE=Piconet-linux-x86_64.AppImage  # the Linux players' download (the release's asset)
TOKEN_FILE=${TOKEN_FILE:-$HOME/.config/fzgx/github-token-classic}
# ---- SIGNING: deferred (0.7 ships unsigned). Signing goes here: SIGN_TEMPLATE passed to package.sh --sign, the
# Azure Artifact Signing template of the launcher's release.sh (piconet-gates release/release.sh). Refused until then.
SIGN_TEMPLATE=
[ -z "${SIGN:-}" ] || { echo "release: REFUSED: SIGN is set, and signing is deferred (0.7 ships unsigned)" >&2; exit 1; }
# ----

die() { echo "release: $*" >&2; exit 1; }
refuse() { echo "release: REFUSED ($STEP): $*" >&2; exit 3; }
STEP=arguments
VERSION=${1:-}; [ $# -gt 0 ] && shift
[[ $VERSION =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "VERSION is three numbers (release.sh 0.7.0 [options]; the header has the rule)"
OUT=/mnt/d/FZero/release-$VERSION; COMMIT=; DO_BUILD=; BUILD_DIR=; RUNTIME=; FROM=; FIRST=; NOTES=; LINUX=; SITE=
LFROM=; LFIRST=
BRIDGE=; BRIDGE_NODELTA=; BRIDGE_AGAIN=
UP_FEED=; UP_GH=; UP_SITE=
while [ $# -gt 0 ]; do
  case $1 in
    --out) OUT=${2:?}; shift 2;; --commit) COMMIT=${2:?}; shift 2;; --build) DO_BUILD=1; shift;;
    --build-dir) BUILD_DIR=${2:?}; shift 2;; --runtime) RUNTIME=${2:?}; shift 2;; --from) FROM=${2:?}; shift 2;;
    --first-release) FIRST=1; shift;; --notes) NOTES=${2:?}; shift 2;; --linux) LINUX=${2:?}; shift 2;;
    --site) SITE=${2:?}; shift 2;; --linux-from) LFROM=${2:?}; shift 2;; --linux-first-release) LFIRST=1; shift;;
    --bridge-launcher) BRIDGE=1; shift;; --bridge-without-delta) BRIDGE_NODELTA=1; shift;; --bridge-again) BRIDGE_AGAIN=1; shift;;
    --upload-feed) UP_FEED=1; shift;; --github-release) UP_GH=1; shift;; --update-site) UP_SITE=1; shift;;
    *) die "unknown option $1";;
  esac
done
[ -z "$DO_BUILD" ] || [ -z "$BUILD_DIR" ] || die "--build or --build-dir, not both"
[ -z "$FROM" ] || [ -z "$FIRST" ] || die "--from or --first-release, not both"
[ -z "$NOTES" ] || [ -f "$NOTES" ] || die "no file $NOTES"
case $LINUX in *.AppImage) die "--linux takes the built Linux program folder (package-linux.sh's BUILD), not an AppImage: the release packs it with its own channel and name";; esac
LINUX_BUILD=; [ "$LINUX" != build ] || { LINUX_BUILD=1; LINUX=; }
[ -z "$LINUX" ] || [ -f "$LINUX/piconet-native" ] || die "--linux $LINUX: no piconet-native there (a Linux stage: release-stage.sh build linux DIR, or --linux build)"
[ -z "$LFROM" ] || [ -z "$LFIRST" ] || die "--linux-from or --linux-first-release, not both"
[ -n "$LINUX$LINUX_BUILD" ] || [ -z "$LFROM$LFIRST" ] || die "--linux-from / --linux-first-release without --linux"
[ -z "$LFROM" ] || [ -d "$LFROM" ] || die "--linux-from $LFROM is no folder"
[ -z "$FROM" ] || [ -d "$FROM" ] || die "--from $FROM is no folder"
[ -z "$BUILD_DIR" ] || [ -d "$BUILD_DIR" ] || die "--build-dir $BUILD_DIR is no folder"
# the bridge's own rules (before anything is made: a dry run that breaks them is no plan either)
if [ -n "$BRIDGE" ]; then
  STEP=bridge
  [ "$VERSION" = "$BRIDGE_VERSION" ] || [ -n "$BRIDGE_AGAIN" ] || refuse "--bridge-launcher is for $BRIDGE_VERSION alone: the bridge is a one-time step (the 0.6.5 launcher's players move to $REPO through it). From the version after it a release goes to $REPO alone, and $BRIDGE_REPO is archived (an archived repository takes no release). --bridge-again forces it for $VERSION"
  [ -n "$FROM" ] || [ -n "$BRIDGE_NODELTA" ] || refuse "--bridge-launcher without --from (the 0.6.5 feed): no delta, and the feed file would list $VERSION alone. Velopack takes that (every 0.6.5 player then downloads the full package), but it is said, not assumed: --bridge-without-delta"
  [ -z "$FROM" ] || [ -z "$BRIDGE_NODELTA" ] || die "--from or --bridge-without-delta, not both"
  STEP=arguments
else
  [ -z "$BRIDGE_NODELTA$BRIDGE_AGAIN" ] || die "--bridge-without-delta / --bridge-again without --bridge-launcher"
fi
PUBLISH=$UP_FEED$UP_GH$UP_SITE
FAKE=; [ "${RELEASE_FAKE_NET:-}" != 1 ] || FAKE=" (FAKE: printed only, nothing was made)"
. "$here/land-lib.sh"
die() { echo "release: $*" >&2; exit 1; }   # (after land-lib.sh's)

# ---- the one network function. Every call that leaves this PC is one of its kinds, the repository its argument;
# RELEASE_FAKE_NET=1 prints it.
#   net feed REPO [after]        GET REPO's live feed file (releases.beta.json of its latest release) to stdout; exit 4:
#                                not found (a 404: the repository has no release, or is not there yet); 1: no answer
#   net view REPO TAG            gh release view TAG --repo REPO --json ... (the release's state and assets) to stdout
#   net gh ARGS...               gh ARGS... (their --repo the repository) with GH_TOKEN (from TOKEN_FILE) in its
#                                environment only
# The fake's live feeds (the tests', tools/release-test.sh): RELEASE_FAKE_FEEDS=DIR answers `net feed OWNER/NAME` with
# DIR/NAME.json (DIR/NAME.after.json for the read after a publish), "not found" when there is none; without it a fake
# feed is not read (exit 5)
net() {
  { set +x; } 2> /dev/null
  local kind=$1; shift
  if [ "${RELEASE_FAKE_NET:-}" = 1 ]; then
    case $kind in
      feed)
        echo "NET (fake, not run): GET $(feed_url "$1")/$FEEDJSON${2:+ (read back after the publish)}" >&2
        [ -n "${RELEASE_FAKE_FEEDS:-}" ] || return 5
        [ -f "$RELEASE_FAKE_FEEDS/${1##*/}${2:+.$2}.json" ] || return 4
        cat "$RELEASE_FAKE_FEEDS/${1##*/}${2:+.$2}.json";;
      view) echo "NET (fake, not run): gh release view $2 --repo $1 --json isDraft,isPrerelease,assets (GH_TOKEN from $TOKEN_FILE)" >&2;;
      gh) echo "NET (fake, not run): $(printf '%q ' gh "$@")(GH_TOKEN from $TOKEN_FILE)" >&2;;
      *) echo "release: net: unknown kind $kind" >&2; return 1;;
    esac
    return 0
  fi
  case $kind in
    feed)
      local got=$OUT/live-${1//\//_}${2:+.$2}.json code
      code=$(curl -sSL --proto '=https' --proto-redir '=https' --max-time 60 -o "$got" -w '%{http_code}' "$(feed_url "$1")/$FEEDJSON") || return 1
      case $code in
        200) cat "$got";;
        404) return 4;;
        *) echo "release: $(feed_url "$1")/$FEEDJSON answered HTTP $code" >&2; return 1;;
      esac;;
    view|gh)
      [ -r "$TOKEN_FILE" ] || { echo "release: no token file $TOKEN_FILE" >&2; return 1; }
      case $kind in
        view) GH_TOKEN=$(< "$TOKEN_FILE") gh release view "$2" --repo "$1" --json isDraft,isPrerelease,assets;;
        gh) GH_TOKEN=$(< "$TOKEN_FILE") gh "$@";;
      esac;;
    *) echo "release: net: unknown kind $kind" >&2; return 1;;
  esac
}
# a write outside OUT (the site's checkout): RELEASE_FAKE_NET=1 prints it instead
outside_write() {   # SRC DEST
  if [ "${RELEASE_FAKE_NET:-}" = 1 ]; then echo "WRITE (fake, not done): $2 ($(stat -c %s "$1") bytes)" >&2; return 0; fi
  cp "$1" "$2"
}

# ---- what is said
say() { echo "release: $*"; }
step() { STEP=$1; echo; echo "== step $2: $3"; }
files() {   # DIR NAME...: each file's size, SHA-256 and name
  local d=$1 f; shift
  for f in "$@"; do
    if [ -f "$d/$f" ]; then printf '    %11d  %s  %s\n' "$(stat -c %s "$d/$f")" "$(sha256sum "$d/$f" | cut -d' ' -f1)" "$f"
    else printf '    %11s  %-64s  %s\n' "-" "(not made)" "$f"; fi
  done
}
vkey() { python3 -I -c '
import json, re, sys
def key(v):
    m = re.match(r"(\d+)\.(\d+)\.(\d+)(?:-(.*))?$", v)
    return (int(m[1]), int(m[2]), int(m[3]), m[4] is None, m[4] or "") if m else (-1,)
mode = sys.argv[1]
if mode == "newest":   # the newest version a feed file (stdin) lists for the pack id
    a = [x["Version"] for x in json.load(sys.stdin)["Assets"] if x.get("PackageId", "").lower() == sys.argv[2].lower()]
    print(max(a, key=key) if a else "")
else:                  # "newer A B": exit 0 when A is newer than B
    sys.exit(0 if key(sys.argv[2]) > key(sys.argv[3]) else 1)
' "$@"; }

# ---- the commit, the tree, the version
cd "$repo" || die "no repository at $repo"
HEAD=$(git rev-parse HEAD)
DIRTY=$(git status --porcelain | head -3)
COMMIT_NAMED=${COMMIT:+1}
[ -n "$COMMIT" ] || COMMIT=$HEAD
COMMIT=$(git rev-parse --verify --quiet "$COMMIT^{commit}") || die "no commit $COMMIT here"
APPV=$(git show "$COMMIT:port/native/app/app_version.h" | sed -n 's/^#define APP_VERSION "\(.*\)"$/\1/p')
FFEED=; FROM_NEWEST=
if [ -n "$FROM" ]; then
  FROM=$(cd "$FROM" && pwd); FFEED=$FROM/feed; [ -d "$FFEED" ] || FFEED=$FROM
  [ -f "$FFEED/releases.$CHANNEL.json" ] || die "--from: no releases.$CHANNEL.json in $FFEED"
  FROM_NEWEST=$(vkey newest "$PACK_ID" < "$FFEED/releases.$CHANNEL.json")
fi
SETUP=$PACK_ID-$CHANNEL-Setup.exe; FULL=$PACK_ID-$VERSION-$CHANNEL-full.nupkg; DELTA=$PACK_ID-$VERSION-$CHANNEL-delta.nupkg
PORTABLE=$PACK_ID-$CHANNEL-Portable.zip   # (Velopack's portable zip: package.sh)
FEEDJSON=releases.$CHANNEL.json
LFULL=$PACK_ID-$VERSION-$LCHANNEL-full.nupkg; LDELTA=$PACK_ID-$VERSION-$LCHANNEL-delta.nupkg; LFEEDJSON=releases.$LCHANNEL.json
LFFEED=; LFROM_NEWEST=
if [ -n "$LFROM" ]; then
  LFROM=$(cd "$LFROM" && pwd); LFFEED=$LFROM/feed; [ -d "$LFFEED" ] || LFFEED=$LFROM
  [ -f "$LFFEED/$LFEEDJSON" ] || die "--linux-from: no $LFEEDJSON in $LFFEED"
  LFROM_NEWEST=$(vkey newest "$PACK_ID" < "$LFFEED/$LFEEDJSON")
fi
# the bridge's files: the Windows feed's alone (its feed file, the full package, the delta), its text the home's with
# one first line; and its delta from --from's newest (the version piconet-launcher's players have: checked live too)
BASSETS=(); BTEXT=
if [ -n "$BRIDGE" ]; then
  BASSETS=("$FULL"); [ -z "$FROM" ] || BASSETS+=("$DELTA")
  if [ -n "$FROM" ]; then
    STEP=bridge
    [ -n "$FROM_NEWEST" ] || refuse "--from's feed lists no $PACK_ID version"
    vkey newer "$VERSION" "$FROM_NEWEST" || refuse "$VERSION is not newer than $FROM_NEWEST, the newest in --from's feed (the version piconet-launcher's players have)"
    STEP=arguments
  fi
fi
OUT=$(realpath -m "$OUT"); MARK="version $VERSION commit $COMMIT pack $PACK_ID channel $CHANNEL"
echo "release $VERSION: commit ${COMMIT:0:12} (HEAD ${HEAD:0:12}$([ -n "$DIRTY" ] && echo ", the tree has changes")), APP_VERSION $APPV; pack id $PACK_ID, channel $CHANNEL; out $OUT"
echo "release: the home $REPO${BRIDGE:+; THE BRIDGE: the Windows feed to $BRIDGE_REPO too, after the home (--bridge-launcher)}"
if [ -n "$PUBLISH" ]; then echo "release: publish steps asked:${UP_FEED:+ --upload-feed}${UP_GH:+ --github-release}${UP_SITE:+ --update-site}"
else echo "release: DRY RUN (no publish flag): nothing is uploaded, published or written outside $OUT"; fi
[ "${RELEASE_FAKE_NET:-}" != 1 ] || echo "release: RELEASE_FAKE_NET=1: the network calls and the site's writes are printed, not made"

# ---- THE CHECKS: ONE function for the dry run and the publish (the header's "THE CHECKS"). checks args: the rules the
# arguments decide (before anything is built); checks all: every rule, once the files are made. A rule of what is
# released is refused in every run; a rule of the publish's own is refused by a publish step and said by a dry run.
WOULD=0
broken() {   # release|publish WHY
  if [ "$1" = release ] || [ -n "$PUBLISH" ]; then refuse "$2"; fi
  echo "release: a publish now would refuse ($STEP): $2"; WOULD=$((WOULD + 1))
}
checks() {
  local f; STEP=checks
  # what is released: the earlier feeds, the versions
  if [ -n "$FROM" ]; then
    [ -n "$FROM_NEWEST" ] || broken release "--from's feed lists no $PACK_ID version"
    vkey newer "$VERSION" "$FROM_NEWEST" || broken release "$VERSION is not newer than $FROM_NEWEST, the newest in --from's feed"
  else
    [ -n "$FIRST$BRIDGE_NODELTA" ] || broken release "no --from (the earlier feed): the feed file would list $VERSION alone (--first-release when there is no earlier one)"
  fi
  if [ -n "$LINUX$LINUX_BUILD" ]; then
    if [ -n "$LFROM" ]; then
      [ -n "$LFROM_NEWEST" ] || broken release "--linux-from's feed lists no $PACK_ID version"
      vkey newer "$VERSION" "$LFROM_NEWEST" || broken release "$VERSION is not newer than $LFROM_NEWEST, the newest in --linux-from's feed"
    else
      [ -n "$LFIRST" ] || broken release "no --linux-from (the earlier Linux feed): $LFEEDJSON would list $VERSION alone (--linux-first-release when there is none)"
    fi
  fi
  [ "${1:-all}" = all ] || return 0
  # the publish's own: the tree and the commit it runs from, the flags' needs
  [ -z "$DIRTY" ] || broken publish "the tree has changes (${DIRTY%%$'\n'*}): a release is one commit's"
  [ -n "$COMMIT_NAMED" ] || broken publish "no --commit: name the commit released"
  [ "$HEAD" = "$COMMIT" ] || broken publish "HEAD is ${HEAD:0:12}, not the commit named ${COMMIT:0:12}"
  [ "$APPV" = "$VERSION" ] || broken publish "the program's APP_VERSION at ${COMMIT:0:12} is $APPV, not $VERSION"
  { [ -n "$UP_GH" ] || [ -z "$PUBLISH" ]; } && [ -z "$NOTES" ] && broken publish "--github-release needs --notes FILE: the release's text (the script writes none)"
  [ -z "$UP_SITE" ] || [ -n "$SITE" ] || broken publish "--update-site needs --site DIR: the site's checkout (named, never assumed)"
  # the files made (their stamps were checked where they were made: release-stage.sh check, steps 1 and 2)
  if [ -f "$FEED/$FULL" ] && [ -f "$FEED/$SETUP" ] && [ -f "$FEED/$PORTABLE" ] && [ -f "$FEED/$FEEDJSON" ]; then
    [ "$STAMP" = "${COMMIT:0:12}" ] || broken release "the packaged program's build stamp is \"${STAMP:-none}\", not ${COMMIT:0:12} with no changes"
    if [ -n "$BRIDGE" ]; then
      for f in "${BASSETS[@]}" "$FEEDJSON"; do [ -s "$FEED/$f" ] || broken release "no $f in $FEED for the bridge"; done
      [ -s "$BTEXT" ] || broken release "no bridge text $BTEXT"
    fi
    notes_packaged "$OUT/notes-packaged.md" "the Windows package"
  else
    broken publish "no package of $VERSION in $FEED (run without a publish flag first, with --build or --build-dir)"
  fi
  if [ -n "$LINUX" ]; then
    for f in "${LASSETS[@]}"; do [ -s "$LFEED/$f" ] || broken release "no Linux $f in $LFEED"; done
    [ "$LSTAMP" = "${COMMIT:0:12}" ] || broken release "the Linux program's build stamp is \"${LSTAMP:-none}\", not ${COMMIT:0:12} with no changes"
    notes_packaged "$OUT/notes-packaged-linux.md" "the Linux package"
  fi
}
notes_packaged() {   # FILE WHAT: the package's notes are this run's text (the date of the publish)
  if [ -n "$NOTES" ]; then
    if [ ! -f "$1" ]; then broken publish "$2 was made without --notes: its update notes are empty (package again into a new --out)"
    elif ! cmp -s "$1" "$NOTES_TEXT"; then broken publish "$2's notes ($1) are not this run's text ($NOTES_TEXT: another date or notes file): package again into a new --out with --build-dir $OUT/build"; fi
  fi
}
checks args

# ---- the output folder: new, or this script's of the same release
if [ -e "$OUT" ]; then
  [ -f "$OUT/release.txt" ] || die "$OUT exists and is no output folder of this script (no release.txt)"
  [ "$(cat "$OUT/release.txt")" = "$MARK" ] || die "$OUT is \"$(cat "$OUT/release.txt")\", not \"$MARK\""
else
  df -BG --output=avail "$(dirname "$OUT")" 2> /dev/null | awk 'NR == 2 && $1 + 0 < 10 { exit 1 }' || die "under 10 GB free where $OUT goes"
  mkdir -p "$OUT" && echo "$MARK" > "$OUT/release.txt" || die "cannot make $OUT"
fi
PKG=$OUT/pkg; FEED=$PKG/feed; LPKG=$OUT/pkg-linux; LFEED=$LPKG/feed
[ -z "$LINUX_BUILD" ] || LINUX=$OUT/build-linux


# ---- the notes: the owner's text with its build and date filled (OUT/notes.md), else refused
NOTES_TEXT=
if [ -n "$NOTES" ]; then
  STEP=notes; NOTES_TEXT=$OUT/notes.md
  nfill=$(python3 -I - "$NOTES" "$NOTES_TEXT" "${COMMIT:0:7}" "$(LC_ALL=C date '+%-d %B %Y')" <<'PY'
import re, sys
src, out, build, date = sys.argv[1:]
text = open(src, encoding="utf-8").read()
filled = re.sub(r"\bbuild \?(?![\w?])", "build " + build, text)
filled = re.sub(r"\bdate \?(?![\w?])", date, filled)
left = [(n, l) for n, l in enumerate(filled.split("\n"), 1) if re.search(r"(?<![\w?])\?(?![\w?])", l)]
if left:
    sys.exit("; ".join(f"line {n}: {l.strip()[:120]}" for n, l in left[:3]))
open(out, "w", encoding="utf-8").write(filled)
heads = [l for l in filled.split("\n") if l.startswith("## ")]
print(heads[0] if heads else "(no ## heading)")
PY
) || refuse "$NOTES has a \"?\" placeholder this script cannot fill (it fills \"build ?\" and \"date ?\" alone; the notes are the owner's: edit them there)"
  say "the notes $NOTES filled into $NOTES_TEXT: $nfill"
fi

# ---- step 1: build (tools/release-stage.sh: the program AND the renderer of the commit; checked by its manifest)
step build 1 "build the program and the renderer of the commit (tools/release-stage.sh)"
stage_check() {   # SYSTEM DIR [--pack --manifest FILE]: refused unless DIR holds the commit's files (release-stage.sh check)
  local o
  o=$("$here/release-stage.sh" check "$1" "$2" "$COMMIT" "${@:3}" 2>&1) || { echo "$o" | sed 's/^/    /' >&2; refuse "$2 does not hold the $1 files of ${COMMIT:0:12} (release-stage.sh check, above)"; }
  echo "$o" | sed 's/^/    /'
}
stage_build() {   # SYSTEM DIR: release-stage.sh build (the clean commit, HEAD the commit)
  [ -z "$DIRTY" ] || refuse "the tree has changes (${DIRTY%%$'\n'*}): a release build is one commit's"
  [ "$HEAD" = "$COMMIT" ] || refuse "HEAD is ${HEAD:0:12}, not the commit named ${COMMIT:0:12}"
  say "running: tools/release-stage.sh build $1 $2${RUNTIME:+ --runtime $RUNTIME} (its log: $2.log)"
  "$here/release-stage.sh" build "$1" "$2" ${RUNTIME:+--runtime "$RUNTIME"} > "$2.log" 2>&1 || { tail -20 "$2.log" >&2; die "release-stage.sh build $1 failed (its log: $2.log)"; }
  grep -E '^release-stage: (win|linux) stage' "$2.log" | sed 's/^/    /'
}
BUILD=
if [ -f "$PKG/feed/$FULL" ]; then
  say "packaged already in $PKG (an earlier run of this release): no build"
elif [ -n "$BUILD_DIR" ]; then
  BUILD=$(cd "$BUILD_DIR" && pwd); say "the stage $BUILD (--build-dir): not built here"
elif [ -n "$DO_BUILD" ]; then
  BUILD=$OUT/build
  if [ -e "$BUILD" ]; then say "the stage $BUILD of an earlier run of this release: not built again"
  else stage_build win "$BUILD"; fi
else
  say "NOT built (--build builds it; --build-dir DIR uses a stage release-stage.sh made). It would run, from $repo:"
  echo "    tools/release-stage.sh build win $OUT/build${RUNTIME:+ --runtime $RUNTIME}: build-fast.sh win and render/build-win.sh of the commit,"
  echo "    the third-party libraries alone from the runtime (${RUNTIME:-$(current_build /mnt/d/FZero/menu-dev)}), $VELOPACK_DLL, fonts/, STAGED_FROM"
fi
[ -z "$BUILD" ] || stage_check win "$BUILD"
if [ -n "$LINUX_BUILD" ] && [ ! -f "$LFEED/$LFULL" ]; then
  if [ -e "$LINUX" ]; then say "the Linux stage $LINUX of an earlier run of this release: not built again"
  else stage_build linux "$LINUX"; fi
fi
# the build's own stamp: the commit it was built from, and "+changes" when its tree had edits
STAMP=
stamp_of() { strings -n 8 "$1" | grep -m1 -oE '\(build [0-9a-f]{12}(\+changes)?, ' | sed 's/^(build //;s/, $//'; }
if [ -n "$BUILD" ] && [ -f "$BUILD/piconet-native.exe" ]; then STAMP=$(stamp_of "$BUILD/piconet-native.exe")
elif [ -f "$PKG/pack/Piconet.exe" ]; then STAMP=$(stamp_of "$PKG/pack/Piconet.exe"); fi
[ -z "$STAMP" ] || say "the program's build stamp: $STAMP (the commit named: ${COMMIT:0:12})"

# ---- step 2: package (inside OUT: always run when there is a build and no package yet)
step package 2 "package (tools/package.sh, the real pack id and channel)"
pargs=(--version "$VERSION" --pack-id "$PACK_ID" --channel "$CHANNEL")
[ -z "$FROM" ] || pargs+=(--from "$FROM"); [ -z "$NOTES" ] || pargs+=(--notes "$NOTES_TEXT")
[ -z "$SIGN_TEMPLATE" ] || pargs+=(--sign "$SIGN_TEMPLATE")   # (SIGNING: empty, 0.7 ships unsigned)
if [ -f "$FEED/$FULL" ]; then
  say "packaged already: $PKG"
elif [ -n "$BUILD" ]; then
  cp -p "$BUILD/STAGED_FROM" "$OUT/staged-from-win.txt" || die "copy the stage's manifest"
  [ -z "$NOTES" ] || cp -p "$NOTES_TEXT" "$OUT/notes-packaged.md" || die "keep the package's notes"
  say "running: tools/package.sh $BUILD $PKG ${pargs[*]}"
  "$here/package.sh" "$BUILD" "$PKG" "${pargs[@]}" > "$OUT/package.log" 2>&1 || { tail -20 "$OUT/package.log" >&2; die "package.sh failed (its log: $OUT/package.log)"; }
  grep -E '^package: (the delta|Piconet|unsigned)|^imports-check: PASS' "$OUT/package.log" | sed 's/^/    /'
else
  say "NOT packaged (no build). It would run: tools/package.sh $OUT/build $PKG ${pargs[*]}"
fi
# the package's files are the stage's (the manifest kept beside the package): another build's are refused
[ ! -f "$FEED/$FULL" ] || stage_check win "$PKG/pack" --pack --manifest "$OUT/staged-from-win.txt"
echo "    unsigned: code signing is deferred (0.7 ships unsigned); Windows' SmartScreen warns at Setup"
feed_lists() {   # FEEDFILE FULL DELTA WANT_DELTA: the feed file lists VERSION's packages as the updater reads them
python3 -I - "$1" "$PACK_ID" "$VERSION" "$2" "$3" "$4" <<'PY'
import json, sys
path, pid, v, full, delta, want_delta = sys.argv[1:]
a = json.load(open(path, encoding="utf-8-sig"))["Assets"]
mine = {x["Type"]: x for x in a if x["PackageId"] == pid and x["Version"] == v}
assert mine.get("Full", {}).get("FileName") == full, "no Full " + full
if want_delta:
    assert mine.get("Delta", {}).get("FileName") == delta, "no Delta " + delta
print(f"    {path.rsplit('/', 1)[1]}: {len(a)} assets; {v}: " + ", ".join(f"{t} {x['FileName']}" for t, x in sorted(mine.items())))
PY
}
# the names Velopack's library and the 0.6.x launcher ask for, and the feed file listing them
[ ! -f "$FEED/$FULL" ] || feed_lists "$FEED/$FEEDJSON" "$FULL" "$DELTA" "${FROM:+delta}" || die "the feed file does not list the package as the updater reads it"

# ---- step 2 (Linux): the AppImage and its feed (tools/package-linux.sh, the Linux channel)
LSTAMP=
if [ -n "$LINUX" ]; then
  step package-linux 2L "the Linux package (tools/package-linux.sh, pack id $PACK_ID, channel $LCHANNEL, the download $LAPPIMAGE)"
  largs=(--version "$VERSION" --pack-id "$PACK_ID" --channel "$LCHANNEL" --appimage-name "$LAPPIMAGE")
  [ -z "$LFROM" ] || largs+=(--from "$LFROM"); [ -z "$NOTES" ] || largs+=(--notes "$NOTES_TEXT")
  if [ -f "$LFEED/$LFULL" ]; then
    say "packaged already: $LPKG"
  else
    LINUX=$(cd "$LINUX" && pwd)
    stage_check linux "$LINUX"
    cp -p "$LINUX/STAGED_FROM" "$OUT/staged-from-linux.txt" || die "copy the Linux stage's manifest"
    [ -z "$NOTES" ] || cp -p "$NOTES_TEXT" "$OUT/notes-packaged-linux.md" || die "keep the Linux package's notes"
    say "running: tools/package-linux.sh $LINUX $LPKG ${largs[*]}"
    "$here/package-linux.sh" "$LINUX" "$LPKG" "${largs[@]}" > "$OUT/package-linux.log" 2>&1 || { tail -20 "$OUT/package-linux.log" >&2; die "package-linux.sh failed (its log: $OUT/package-linux.log)"; }
    grep -E '^package-linux: (the AppImage|Piconet)|^  the floor|^PASS' "$OUT/package-linux.log" | sed 's/^/    /'
  fi
  [ -f "$LFEED/$LAPPIMAGE" ] || die "the Linux package has no $LAPPIMAGE"
  stage_check linux "$LPKG/Piconet.AppDir/usr/bin" --pack --manifest "$OUT/staged-from-linux.txt"
  feed_lists "$LFEED/$LFEEDJSON" "$LFULL" "$LDELTA" "${LFROM:+delta}" || die "the Linux feed file does not list the package as the updater reads it"
  [ ! -f "$LPKG/Piconet.AppDir/usr/bin/piconet-native" ] || LSTAMP=$(stamp_of "$LPKG/Piconet.AppDir/usr/bin/piconet-native")
  say "the Linux program's build stamp: ${LSTAMP:-none} (the commit named: ${COMMIT:0:12})"
fi

# ---- the files that leave this PC
ASSETS=("$SETUP" "$PORTABLE" "$FULL"); [ -z "$FROM" ] || ASSETS+=("$DELTA")
LASSETS=(); [ -z "$LINUX" ] || { LASSETS=("$LAPPIMAGE" "$LFULL"); [ -z "$LFROM" ] || LASSETS+=("$LDELTA"); LASSETS+=("$LFEEDJSON"); }
echo
echo "== the release's files, to the home $REPO_URL/releases/tag/v$VERSION:"
echo "  Windows, channel $CHANNEL (from $FEED):"
files "$FEED" "${ASSETS[@]}" "$FEEDJSON"
if [ -n "$LINUX" ]; then
  echo "  Linux, channel $LCHANNEL (from $LFEED):"
  files "$LFEED" "${LASSETS[@]}"
fi
# one release holds both feeds: no two files may share a name (GitHub keeps one asset per name)
clash=$(printf '%s\n' "${ASSETS[@]}" "$FEEDJSON" "${LASSETS[@]}" | sort | uniq -d)
[ -z "$clash" ] || die "two of the release's files have one name: $clash"
say "$(( ${#ASSETS[@]} + 1 + ${#LASSETS[@]} )) files, no two with one name"
# no file that leaves this PC holds the building user's names or home path (names-scan.py: the names from this run's
# environment, never from the repository; every packed file opened: the packages, Setup's, the zip, the AppImage).
# Every run (the dry run too) refuses a hit; release-stage.sh check scanned the stage's and the package's files already.
# (The bridge's files are the home's Windows feed files: scanned here.) handbook/app.md "Private names in shipped files"
# The same pass checks the notices (--notices): every file in them is matched by tools/notices-files.tsv to the parts of
# the THIRD-PARTY-NOTICES.md it ships with, and a file with no notice entry is refused (handbook/app.md "Known open").
STEP=names
leave=(); for f in "${ASSETS[@]/#/$FEED/}" "$FEED/$FEEDJSON" "${LASSETS[@]/#/$LFEED/}"; do [ ! -f "$f" ] || leave+=("$f"); done
if [ ${#leave[@]} -gt 0 ]; then
  nscan=$(python3 -I "$here/names-scan.py" --quiet --notices "${leave[@]}" 2>&1); nrc=$?
  echo "$nscan" | grep -E '^names-scan: ' | sed 's/^/    /'
  if [ "$nrc" != 0 ] && ! grep -q '^names-scan: REFUSED: ' <<< "$nscan" && grep -q '^names-scan: REFUSED (notices)' <<< "$nscan"; then
    refuse "a file that would leave this PC has no notice in the THIRD-PARTY-NOTICES.md it ships with (names-scan.py --notices, above: the file and what is missing): give it its part in THIRD-PARTY-NOTICES.md and its row in tools/notices-files.tsv"
  fi
  [ "$nrc" = 0 ] || refuse "a file that would leave this PC holds the building user's name or home path (names-scan.py, above: the file and the count; the names are never printed): build it again from a tree whose build maps them out (handbook/app.md \"Private names in shipped files\")"
else
  say "no packaged file yet: the names check (names-scan.py) runs on the files that leave this PC once they are made"
fi
if [ -n "$BRIDGE" ]; then
  echo "== THE BRIDGE's files, to https://github.com/$BRIDGE_REPO/releases/tag/v$VERSION (the Windows feed alone; no Setup, no portable zip, no Linux file):"
  files "$FEED" "${BASSETS[@]}" "$FEEDJSON"
  [ -n "$FROM" ] || say "THE BRIDGE HAS NO DELTA (--bridge-without-delta): every 0.6.5 player downloads the full package"
fi
[ -z "$NOTES" ] || { echo "    text: $NOTES ($(wc -l < "$NOTES") lines, $(stat -c %s "$NOTES") bytes, $(sha256sum "$NOTES" | cut -c1-64)), filled: $NOTES_TEXT"; }

# ---- the notes' download section (the script's: the files with their links and sizes), after the owner's text: the
# GitHub release's text and the site's notes page (OUT/release-text.md); the package's notes stay the owner's alone
DLBASE=$REPO_URL/releases/download/v$VERSION
TEXT=$OUT/release-text.md
python3 -I - "$OUT/download.md" "$DLBASE" "$FEED" "$SETUP" "$PORTABLE" "${LINUX:+$LFEED}" "${LINUX:+$LAPPIMAGE}" <<'PY' || die "the download section"
import os, sys
out, base, feed, setup, portable, lfeed, appimage = sys.argv[1:]
def size(d, f):
    p = os.path.join(d, f)
    return f"{round(os.path.getsize(p) / 2**20)} MB" if os.path.isfile(p) else "not made"
rows = [("Windows installer", setup, feed, "installs Piconet for your account and keeps it up to date"),
        ("Windows portable", portable, feed, "unzip it anywhere and run Piconet.exe: your files stay in that folder, "
         "and it keeps itself up to date there")]
if appimage:
    rows.append(("Linux", appimage, lfeed, "an AppImage: make it executable and run it"))
with open(out, "w", encoding="utf-8") as f:
    f.write("### Download\n\n")
    for what, name, d, how in rows:
        f.write(f"- {what}: [{name}]({base}/{name}) ({size(d, name)}): {how}.\n")
PY
{ [ -z "$NOTES" ] || { cat "$NOTES_TEXT"; echo; }; cat "$OUT/download.md"; } > "$TEXT"
echo "    the notes' download section ($OUT/download.md; after the text in $TEXT):"
sed 's/^/      /' "$OUT/download.md"
if [ -n "$BRIDGE" ]; then   # the bridge's text: one first line, then the home's (its links are the home's)
  BTEXT=$OUT/release-text-bridge.md
  { echo "Piconet has moved to [github.com/$REPO]($REPO_URL)"; echo; cat "$TEXT"; } > "$BTEXT"
  echo "    the bridge's text ($BTEXT): its first line \"$(head -1 "$BTEXT")\", then the home's"
fi

# ---- the live feeds (the network: a publish step only), after the checks
live_newest() {   # REPO [after]: REPO's live feed read (a network read): LIVE its newest version, LIVE_RC net's exit
  local j
  j=$(net feed "$@"); LIVE_RC=$?; LIVE=
  case $LIVE_RC in
    0) LIVE=$(vkey newest "$PACK_ID" <<< "$j") && [ -n "$LIVE" ] || refuse "$(feed_url "$1")/$FEEDJSON is no feed file of $PACK_ID";;
    4|5) ;;   # (not found; not read: the fake without RELEASE_FAKE_FEEDS)
    *) refuse "could not read the live feed $(feed_url "$1")/$FEEDJSON";;
  esac
}
live_checks() {   # VERSION newer than the home's live feed, and with the bridge than piconet-launcher's
  live_newest "$REPO"
  case $LIVE_RC in
    5) say "the live feed of $REPO: not read (fake)";;
    4) [ "$VERSION" = "$BRIDGE_VERSION" ] || refuse "$REPO has no latest release ($FEED_URL/$FEEDJSON: not found): $BRIDGE_VERSION was its first, so $VERSION expects one there"
       say "the live feed of $REPO: not found (no release there yet: $VERSION is its first)";;
    0) vkey newer "$VERSION" "$LIVE" || refuse "$VERSION is not newer than $LIVE, the newest in $REPO's live feed"
       say "the live feed of $REPO: newest $LIVE (older than $VERSION)";;
  esac
  [ -n "$BRIDGE" ] || return 0
  STEP=bridge
  live_newest "$BRIDGE_REPO"
  case $LIVE_RC in
    5) say "the live feed of $BRIDGE_REPO: not read (fake)";;
    4) refuse "$BRIDGE_REPO has no latest release ($(feed_url "$BRIDGE_REPO")/$FEEDJSON: not found): the bridge is for the players of its 0.6.5, and their feed is not there";;
    0) vkey newer "$VERSION" "$LIVE" || refuse "$VERSION is not newer than $LIVE, the newest in $BRIDGE_REPO's live feed (the bridge is made once)"
       [ -z "$FROM" ] || [ "$LIVE" = "$FROM_NEWEST" ] || refuse "--from's newest is $FROM_NEWEST, $BRIDGE_REPO's latest is $LIVE: the bridge's delta must be from the version its players have"
       say "the live feed of $BRIDGE_REPO: newest $LIVE (older than $VERSION${FROM:+; the delta is from it})";;
  esac
  STEP=checks
}
checks all
if [ -n "$PUBLISH" ]; then live_checks
elif [ "$WOULD" = 0 ]; then say "the checks: none refused (a publish would ask the live feeds next)"
else say "the checks: a publish now would refuse $WOULD thing(s), said above"; fi

# ---- one release's upload and publish, the same for both repositories (the home, then the bridge)
upload_draft() {   # REPO TEXT PATH...: a DRAFT release vVERSION on REPO holding the files PATH... (their names the assets)
  local r=$1 text=$2; shift 2
  local a=(release create "v$VERSION" --repo "$r" --draft --title "Piconet $VERSION" --notes-file "$text" "$@") f
  echo "    $r: a DRAFT release v$VERSION (not the latest yet: drafts are never \"latest\"), $# files:"
  for f in "$@"; do echo "      ${f##*/}"; done
  if [ -n "$UP_FEED" ]; then
    net gh "${a[@]}" || refuse "the upload to $r failed"
    say "uploaded to the draft v$VERSION on $r$FAKE"
  else
    echo "    it would run: $(printf '%q ' gh "${a[@]}") (GH_TOKEN from $TOKEN_FILE)"
  fi
}
publish_release() {   # REPO TEXT NAME...: the draft vVERSION on REPO checked (it holds NAME...), then published, latest
  local r=$1 text=$2; shift 2
  local p=(release edit "v$VERSION" --repo "$r" --draft=false --prerelease=false --latest --title "Piconet $VERSION" --notes-file "$text") v
  echo "    $r: v$VERSION published, marked the LATEST release, its text ${text##*/}"
  if [ -n "$UP_GH" ]; then
    v=$(net view "$r" "v$VERSION") || refuse "no release v$VERSION on $r (--upload-feed makes the draft)"
    if [ "${RELEASE_FAKE_NET:-}" != 1 ]; then
      python3 -I -c '
import json, sys
r = json.loads(sys.argv[1]); names = {a["name"] for a in r["assets"]}
miss = set(sys.argv[2:]) - names
if not r["isDraft"]: sys.exit("v is published already")
if miss: sys.exit("the draft lacks " + ", ".join(sorted(miss)))
' "$v" "$@" || refuse "the draft v$VERSION on $r is not this release's whole upload"
    fi
    net gh "${p[@]}" || refuse "gh release edit on $r failed"
    say "v$VERSION is published on $r: https://github.com/$r/releases/tag/v$VERSION$FAKE"
  else
    echo "    it would check the draft (gh release view: a draft holding $*), then run:"
    echo "      $(printf '%q ' gh "${p[@]}") (GH_TOKEN from $TOKEN_FILE)"
  fi
}

# ---- step 3: upload the feed (draft releases: the home's, then the bridge's)
step upload-feed 3 "upload the feed and Setup to a DRAFT release v$VERSION${BRIDGE:+, then a draft of THE BRIDGE}"
[ -n "$UP_FEED" ] || say "NOT run (--upload-feed runs it). In this order:"
HOME_FILES=("${ASSETS[@]/#/$FEED/}" "$FEED/$FEEDJSON"); [ -z "$LINUX" ] || HOME_FILES+=("${LASSETS[@]/#/$LFEED/}")
echo "  3a. the home:"
upload_draft "$REPO" "$TEXT" "${HOME_FILES[@]}"
if [ -n "$BRIDGE" ]; then
  echo "  3b. THE BRIDGE:"
  upload_draft "$BRIDGE_REPO" "$BTEXT" "${BASSETS[@]/#/$FEED/}" "$FEED/$FEEDJSON"
fi

# ---- step 4: publish the GitHub releases (the home's first; the bridge's only once the home's address answers)
step github-release 4 "publish v$VERSION as the latest release (players update from then on)${BRIDGE:+; then THE BRIDGE}"
[ -n "$UP_GH" ] || say "NOT run (--github-release runs it). In this order:"
echo "  4a. the home:"
publish_release "$REPO" "$TEXT" "${HOME_FILES[@]##*/}"
if [ -n "$BRIDGE" ]; then
  bpub="gh release edit v$VERSION --repo $BRIDGE_REPO --draft=false --prerelease=false --latest --title 'Piconet $VERSION' --notes-file $BTEXT"
  echo "  4b. the home's address read back: $FEED_URL/$FEEDJSON must list $VERSION as its newest, else the bridge waits"
  if [ -n "$UP_GH" ]; then
    STEP=bridge
    live_newest "$REPO" after
    if [ "$LIVE_RC" = 5 ]; then say "the home's address: not read (fake)"
    elif [ "$LIVE_RC" = 0 ] && [ "$LIVE" = "$VERSION" ]; then say "the home's address answers: its live feed's newest is $VERSION"
    else refuse "$FEED_URL/$FEEDJSON does not list $VERSION as its newest yet (${LIVE:-not found}): the home is published, THE BRIDGE IS NOT (its draft waits). Once that address lists $VERSION: $bpub"; fi
  fi
  echo "  4c. THE BRIDGE:"
  publish_release "$BRIDGE_REPO" "$BTEXT" "${BASSETS[@]}" "$FEEDJSON"
fi
[ -n "$UP_GH" ] || [ -n "$NOTES" ] || echo "    (it refuses without --notes FILE: the release's text)"

# ---- step 5: the site
step update-site 5 "the site's download link and notes page (written, not committed or deployed)"
SITE_REL=src/data/release.json; SITE_NOTE=src/content/notes/${VERSION//./-}.md
DL=$DLBASE/$SETUP
if [ -f "$FEED/$SETUP" ]; then
  python3 -I - "$VERSION" "$DL" "$FEED/$SETUP" "$OUT/site-release.json" "${NOTES:+$TEXT}" "$OUT/site-notes.md" \
    "$FEED/$PORTABLE" "$DLBASE/$PORTABLE" "${LINUX:+$LFEED/$LAPPIMAGE}" "${LINUX:+$DLBASE/$LAPPIMAGE}" <<'PY' || die "the site's files"
import datetime, hashlib, json, os, re, sys
v, url, setup, out, notes, nout, portable, purl, appimage, aurl = sys.argv[1:]
def file_data(path, link):
    data = open(path, "rb").read()
    return {"url": link, "size": f"{round(len(data) / 2**20)} MB", "sha256": hashlib.sha256(data).hexdigest()}
rel = {"version": v, "date": datetime.date.today().isoformat(), **file_data(setup, url)}
if os.path.isfile(portable):   # (the portable zip; and the AppImage with --linux: the site's data, its page names neither yet)
    rel["portable"] = file_data(portable, purl)
if appimage and os.path.isfile(appimage):
    rel["linux"] = file_data(appimage, aurl)
open(out, "w", encoding="utf-8").write(json.dumps(rel, indent=2) + "\n")
if notes:   # the notes page as piconet-gates' release/site.py made it: the first sentences of the first bullets
    body = open(notes, encoding="utf-8").read().strip()
    sections, cur = [], None
    for l in body.split("\n"):
        if l.startswith("### Details") or l.startswith("### Download") or l.startswith("#### "): cur = None
        elif l.startswith("### "): cur = []; sections.append(cur)
        elif cur is not None and l.startswith("- "): cur.append(l[2:])
        elif cur is not None and cur and l.startswith("  "): cur[-1] += " " + l.strip()
    def sentence(t):
        t = " ".join(t.replace("**", "").split())
        return re.split(r"(?<=\.)\s", t, maxsplit=1)[0].rstrip(".") + "."
    picks = []
    for row in range(4): picks += [sentence(s[row]) for s in sections if row < len(s)]
    picks = picks[:4]
    x, y = (int(n) for n in v.split(".")[1:3]); q = lambda t: json.dumps(t, ensure_ascii=False)
    with open(nout, "w", encoding="utf-8") as f:
        f.write(f"---\nversion: {q(v)}\ndate: {q(rel['date'])}\norder: {x * 100 + y}\nsummary: {q(' '.join(picks[:2]))}\nhighlights:\n")
        f.writelines(f"  - {q(h)}\n" for h in picks)
        f.write("---\n" + body + "\n")
for k, r in [("setup", rel)] + [(k, rel[k]) for k in ("portable", "linux") if k in rel]:
    print(f"    {k}: {r['url']} ({r['size']}, {r['sha256']})")
PY
fi
if [ -n "$UP_SITE" ]; then
  SITE=$(cd "$SITE" && pwd) || refuse "no folder $SITE"
  [ -f "$SITE/$SITE_REL" ] && [ -d "$SITE/$(dirname "$SITE_NOTE")" ] || refuse "$SITE is no checkout of the site (no $SITE_REL)"
  [ -z "$(git -C "$SITE" status --porcelain)" ] || refuse "$SITE has changes that are not committed"
  [ -f "$OUT/site-release.json" ] || refuse "no Setup packaged: nothing to link"
  outside_write "$OUT/site-release.json" "$SITE/$SITE_REL" || refuse "write $SITE_REL"
  if [ -f "$OUT/site-notes.md" ] && [ ! -e "$SITE/$SITE_NOTE" ]; then outside_write "$OUT/site-notes.md" "$SITE/$SITE_NOTE" || refuse "write $SITE_NOTE"
  else say "the notes page: $([ -e "$SITE/$SITE_NOTE" ] && echo "kept, it is there already" || echo "none (no --notes)")"; fi
  [ "${RELEASE_FAKE_NET:-}" = 1 ] || git -C "$SITE" status --short
  say "the site: read the notes page's summary and highlights, commit, merge and deploy it (the owner's; this script deploys nothing)"
else
  say "NOT run (--update-site --site DIR runs it). It would write in the site's checkout (made in $OUT):"
  echo "    $SITE_REL     <- $OUT/site-release.json"
  [ -n "$NOTES" ] && echo "    $SITE_NOTE  <- $OUT/site-notes.md (unless the page is there already)" || echo "    $SITE_NOTE: none (no --notes)"
  echo "    then the owner commits, merges and deploys the site (Fly app piconet-site; its deploy command: unverified)"
fi
echo
if [ -n "$PUBLISH" ]; then say "done:${UP_FEED:+ --upload-feed}${UP_GH:+ --github-release}${UP_SITE:+ --update-site}$FAKE"
else say "DRY RUN done: nothing was uploaded, published or written outside $OUT"; fi
