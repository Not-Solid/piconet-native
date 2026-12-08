#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# package.sh BUILD OUT [options]: the Windows package of the native program, as Velopack packs it (Setup.exe, the full
# package and its feed file, and the portable zip PACKID-CHANNEL-Portable.zip: Velopack's `.portable`, Update.exe and
# the stub at its top, the package's files in `current`; unzipped anywhere it keeps every file of the player's in that
# folder and updates itself in place, app_paths.h), from a built program folder. It uploads and publishes NOTHING:
# there is no such step here (tools/release.sh uploads, by the owner's flags). README.md "The package and the updater".
#   BUILD  a built program folder: piconet-native.exe, the runtime's DLLs (land-lib.sh DLLS and VC_DLLS) and the renderer's
#          lists (FZR_LISTS: the immediate forms' seed), Velopack's
#          library (VELOPACK_DLL: the program's updates), and fonts/
#          (a menu-dev build folder has them all)
#   OUT    a new folder: OUT/pack (the package's files, as they are laid out in the installed `current`), OUT/feed
#          (what vpk made: PACKID-VERSION[-CHANNEL]-full.nupkg, with --from PACKID-VERSION[-CHANNEL]-delta.nupkg,
#          releases.CHANNEL.json, PACKID-CHANNEL-Setup.exe, PACKID-CHANNEL-Portable.zip, ...),
#          OUT/symbols (the pdbs, kept beside the package, never in it), OUT/files.txt (the package's file list)
#   --version V      the package's version; default APP_VERSION from app/app_version.h (a test's two packages: two V)
#   --pack-id ID     Velopack's pack id; default Piconet.Test (throwaway). The real one is Piconet.Launcher (the
#                    launcher's, so that an installed 0.6.x launcher updates into this program): only by name
#   --channel C      Velopack's channel; default test-native (throwaway). The real one is beta, only by name
#   --from DIR       the version before: an earlier OUT of this script, or a feed folder itself (a release's files:
#                    releases.CHANNEL.json and the full package it lists, same pack id and channel). Its packages and
#                    feed files are copied into OUT/feed first (DIR is left as it was), so that vpk makes a DELTA
#                    package from its newest full package to this one and the feed file lists both versions. An
#                    installed copy of that version then downloads the delta alone (app_update.h). No delta made, or
#                    not listed, stops the script. The delta's and the full package's sizes are said at the end.
#   --delta MODE     vpk's --delta: BestSpeed (vpk's default) or BestSize; only with --from
#   --icon FILE      the shortcuts' and Setup's icon (.ico); default app/piconet.ico (the launcher's, the program's own)
#   --notes FILE     the version's release notes (markdown)
#   --sign TEMPLATE  vpk's --signTemplate ({{file}} is replaced): unsigned without it (the launcher's release.sh, piconet-gates
#                    release/release.sh: SIGN_TEMPLATE is the Azure template; signing comes with the company)
# The Visual C++ runtime's libraries are in the package, beside the program (land-lib.sh DLLS and VC_DLLS;
# imports-check.sh checks the packed files' imports before anything is packed, and a missing one stops the script).
# The runtime is NOT the installer's prerequisite (no vpk --framework: see where vpk is called).
# The program is renamed Piconet.exe (the player's program; its display name lives in app_version.h only). No race.win,
# no bundle, no pdb in the package. The shortcuts' AppUserModelID is the pack id, as release.sh packs the launcher's. Packing for Windows from WSL uses vpk's cross-packing directive "[win]", as
# release.sh does; vpk is the .NET global tool (~/.dotnet/tools/vpk 1.2.161, the launcher's Velopack).
set -euo pipefail
die() { echo "package: $*" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd); app=$(cd "$here/.." && pwd); repo=$(cd "$app/../../.." && pwd)
BUILD=${1:?BUILD}; OUT=${2:?OUT}; shift 2
VERSION=$(sed -n 's/^#define APP_VERSION "\(.*\)"$/\1/p' "$app/app_version.h")
TITLE=$(sed -n 's/^#define APP_NAME "\(.*\)"$/\1/p' "$app/app_version.h")
PACK_ID=Piconet.Test; CHANNEL=test-native; FROM=; ICON=$app/piconet.ico; NOTES=; SIGN=; DELTA=
while [ $# -gt 0 ]; do
  case $1 in
    --version) VERSION=${2:?}; shift 2;; --pack-id) PACK_ID=${2:?}; shift 2;; --channel) CHANNEL=${2:?}; shift 2;;
    --from) FROM=${2:?}; shift 2;; --icon) ICON=${2:?}; shift 2;; --notes) NOTES=${2:?}; shift 2;;
    --sign) SIGN=${2:?}; shift 2;; --delta) DELTA=${2:?}; shift 2;;
    *) echo "package: unknown option $1" >&2; exit 2;;
  esac
done
[ -n "$VERSION" ] && [ -n "$TITLE" ] || die "no APP_VERSION / APP_NAME in $app/app_version.h"
[[ $VERSION =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$ ]] || die "the version $VERSION is not three numbers (and a pre-release)"
[[ $PACK_ID =~ ^[A-Za-z0-9.]+$ ]] && [[ $CHANNEL =~ ^[A-Za-z0-9-]+$ ]] || die "pack id or channel with other characters"
[ -d "$BUILD" ] || die "no folder $BUILD"
[ -f "$ICON" ] || die "no icon $ICON"
[ ! -e "$OUT" ] || die "$OUT exists (a package goes into a new folder)"
. "$here/land-lib.sh"   # (DLLS: the runtime's libraries, the list the landings use)
die() { echo "package: $*" >&2; exit 1; }   # (after land-lib.sh: its own die says "land")
for f in piconet-native.exe $DLLS $FZR_LISTS $VC_DLLS $VELOPACK_DLL; do   # (FZR_LISTS: the renderer's, read beside the program)
  [ -f "$BUILD/$f" ] || die "$BUILD has no $f"
done
# (the library the program was built against, not another version's: land-lib.sh VELOPACK_LIBC)
cmp -s "$BUILD/$VELOPACK_DLL" "$VELOPACK_DLL_FROM" || die "$BUILD/$VELOPACK_DLL is not $VELOPACK_DLL_FROM"
case $DELTA in ''|BestSpeed|BestSize) ;; *) die "--delta BestSpeed or BestSize";; esac
[ -z "$DELTA" ] || [ -n "$FROM" ] || die "--delta goes with --from (a delta is made from the version before)"
[ -d "$BUILD/fonts" ] || die "$BUILD has no fonts/"
VPK=${VPK:-$HOME/.dotnet/tools/vpk}
[ -x "$VPK" ] || die "no vpk at $VPK"
export DOTNET_ROOT=${DOTNET_ROOT:-$HOME/.dotnet} DOTNET_CLI_TELEMETRY_OPTOUT=1
if [ "$PACK_ID" = Piconet.Launcher ] || [ "$CHANNEL" = beta ]; then
  echo "package: the REAL pack id or channel ($PACK_ID, $CHANNEL): an installed launcher on it takes this package"
fi

# feed_newest FILE TYPE: "VERSION FILENAME SIZE" of the newest TYPE (Full, Delta) package of this pack id a feed file
# lists (the feed's own order of versions is not relied on: the highest by number, a release above its pre-releases)
feed_newest() {
  python3 -I -c '
import json, re, sys
def key(v):
    m = re.match(r"(\d+)\.(\d+)\.(\d+)(?:-(.*))?$", v)
    return (int(m[1]), int(m[2]), int(m[3]), m[4] is None, m[4] or "") if m else (-1,)
a = [x for x in json.load(open(sys.argv[1], encoding="utf-8-sig"))["Assets"]
     if x.get("Type") == sys.argv[2] and x.get("PackageId", "").lower() == sys.argv[3].lower()]
if a:
    x = max(a, key=lambda x: key(x["Version"]))
    print(x["Version"], x["FileName"], x["Size"])
' "$1" "$2" "$PACK_ID"
}
FROM_VERSION=
if [ -n "$FROM" ]; then
  [ -d "$FROM" ] || die "--from $FROM is no folder"
  FROM=$(cd "$FROM" && pwd)
  FF=$FROM/feed; [ -d "$FF" ] || FF=$FROM   # (an earlier OUT, or a feed folder itself)
  [ -f "$FF/releases.$CHANNEL.json" ] || die "--from: no releases.$CHANNEL.json in $FF (a feed of channel $CHANNEL)"
  read -r FROM_VERSION from_file _ < <(feed_newest "$FF/releases.$CHANNEL.json" Full) || true
  [ -n "$FROM_VERSION" ] || die "--from: $FF/releases.$CHANNEL.json lists no full package of $PACK_ID"
  [ -f "$FF/$from_file" ] || die "--from: $FF has no $from_file (the full package its feed file lists)"
  [ "$FROM_VERSION" != "$VERSION" ] || die "--from: $FF is version $VERSION itself"
fi

mkdir -p "$OUT/pack/fonts" "$OUT/feed" "$OUT/symbols"
OUT=$(cd "$OUT" && pwd); P=$OUT/pack
cp -p "$BUILD/piconet-native.exe" "$P/Piconet.exe"
for f in $DLLS $FZR_LISTS $VC_DLLS $VELOPACK_DLL; do cp -p "$BUILD/$f" "$P/"; done
cp -p "$BUILD"/fonts/* "$P/fonts/"
cp -p "$repo/LICENSE" "$P/LICENSE.txt"
cp -p "$repo/THIRD-PARTY-NOTICES.md" "$P/THIRD-PARTY-NOTICES.md"
for f in piconet-native.pdb aurora-present.pdb; do [ ! -f "$BUILD/$f" ] || cp -p "$BUILD/$f" "$OUT/symbols/"; done
# what never goes in: a test's or a landing's files, debug symbols, links
bad=$(cd "$P" && find . \( -iname '*.pdb' -o -iname 'race.win' -o -iname 'bundle' -o -iname 'run.cmd' -o -type l \) | head -5)
[ -z "$bad" ] || die "these must not be in the package: $bad"
[ -z "$(find "$P" -mindepth 2 -type d)" ] || die "a folder below fonts/ in the package"
(cd "$P" && find . -type f -printf '%s\t%P\n' | sort -k2) > "$OUT/files.txt"
# every library the packed files need at load is in the package or part of Windows; the Visual C++ runtime's are in
# the package (imports-check.sh: nothing of the runtime is asked of the player's PC, by Setup or by an update)
"$here/imports-check.sh" "$P" | tee "$OUT/imports.txt" || die "a library the package needs is neither in it nor part of Windows (imports-check.sh)"

if [ -n "$FROM" ]; then
  # the earlier versions' packages and feed files (their Setup is their own: left out)
  for f in "$FF"/*-full.nupkg "$FF"/*-delta.nupkg "$FF"/releases.*.json "$FF"/assets.*.json "$FF"/RELEASES*; do
    [ ! -f "$f" ] || cp -p "$f" "$OUT/feed/"
  done
fi

# No --framework vcredist143-x64 (main's decision 2026-11-20, undoing 2026-11-17's): the program ships the Visual C++
# runtime's libraries beside it (app-local, which Microsoft supports), so nothing needs the prerequisite; and with
# it declared, Setup and every `Update.exe apply` check for the installed runtime and install it when missing, which
# asks for administrator rights: the program's own apply is --silent, so an update on a PC without the runtime could
# fail for a library the program never loads from there. What makes this safe is imports-check.sh above: every
# Visual C++ library any packed .exe or .dll imports must be in the package, or nothing is packed.
args=(pack --packId "$PACK_ID" --packVersion "$VERSION" --packDir "$P" --mainExe Piconet.exe
      --runtime win-x64 --aumid "$PACK_ID" --packTitle "$TITLE" --packAuthors "$TITLE" --channel "$CHANNEL" --outputDir "$OUT/feed")
args+=(--icon "$ICON")
[ -z "$DELTA" ] || args+=(--delta "$DELTA")
[ -z "$NOTES" ] || args+=(--releaseNotes "$NOTES")
[ -z "$SIGN" ] && echo "package: unsigned (--sign TEMPLATE signs)" || args+=(--signTemplate "$SIGN")
echo "package: $PACK_ID $VERSION, channel $CHANNEL, $(wc -l < "$OUT/files.txt") files from $BUILD"
(cd "$OUT" && "$VPK" "[win]" "${args[@]}") > "$OUT/vpk.log" 2>&1 || { tail -30 "$OUT/vpk.log" >&2; die "vpk pack failed (its log: $OUT/vpk.log)"; }
# (vpk names the package PACKID-VERSION-full.nupkg on its default channel, PACKID-VERSION-CHANNEL-full.nupkg on another)
full=$OUT/feed/$PACK_ID-$VERSION-$CHANNEL-full.nupkg; [ -f "$full" ] || full=$OUT/feed/$PACK_ID-$VERSION-full.nupkg
[ -f "$full" ] && [ -f "$OUT/feed/releases.$CHANNEL.json" ] ||
  die "vpk made no full package of $VERSION or no releases.$CHANNEL.json (its log: $OUT/vpk.log)"
# the portable zip (vpk names it PACKID-CHANNEL-Portable.zip, PACKID-Portable.zip on its default channel): Velopack's
# portable layout, which app_paths.c and app_install.c recognise (`.portable` beside `current`, Update.exe, the program
# in `current` with its sq.version); at its top nothing else but the stub
portable=$OUT/feed/$PACK_ID-$CHANNEL-Portable.zip; [ -f "$portable" ] || portable=$OUT/feed/$PACK_ID-Portable.zip
[ -f "$portable" ] || die "vpk made no portable zip (its log: $OUT/vpk.log)"
python3 -I -c '
import sys, zipfile
names = set(zipfile.ZipFile(sys.argv[1]).namelist())
need = {".portable", "Update.exe", "current/Piconet.exe", "current/sq.version", "current/velopack_libc.dll"}
miss = sorted(need - names)
top = sorted({n.split("/")[0] for n in names} - {".portable", "Update.exe", "current"})
if miss: sys.exit(f"package: the portable zip lacks {miss}")
if top != ["Piconet.exe"]: sys.exit(f"package: the portable zip has {top} at its top (only the stub Piconet.exe beside current)")
print(f"package: the portable zip: {len(names)} files; .portable, Update.exe and the stub Piconet.exe beside current/")
' "$portable" || die "the portable zip is not Velopack's portable layout: $portable"
if [ -n "$FROM" ]; then
  # the delta: made, listed in the feed file as this version's, with the size the feed says
  read -r dv dfile dsize < <(feed_newest "$OUT/feed/releases.$CHANNEL.json" Delta) || true
  [ "${dv:-}" = "$VERSION" ] || die "vpk made no delta package of $VERSION from $FROM_VERSION (its log: $OUT/vpk.log)"
  [ -f "$OUT/feed/$dfile" ] && [ "$(stat -c %s "$OUT/feed/$dfile")" = "$dsize" ] || die "the delta $dfile is not as the feed file lists it"
  fsize=$(stat -c %s "$full")
  DELTA_SAYS=$(awk -v d="$dsize" -v f="$fsize" -v a="$FROM_VERSION" -v b="$VERSION" -v n="$dfile" 'BEGIN {
    printf "package: the delta %s -> %s: %s, %.2f MB; the full package %.1f MB (the delta is %.1f%% of it)", a, b, n, d / 1048576, f / 1048576, 100 * d / f }')
fi
echo "package: the package's files ($OUT/files.txt):"
awk -F'\t' '{ printf "  %10d  %s\n", $1, $2; t += $1 } END { printf "  %10d  in all (%.1f MB)\n", t, t / 1048576 }' "$OUT/files.txt"
echo "package: made in $OUT/feed:"
(cd "$OUT/feed" && ls -l | awk 'NR > 1 { printf "  %10d  %s\n", $5, $9 }')
[ -z "$FROM" ] || echo "$DELTA_SAYS"
echo "package: nothing was uploaded (this script has no upload step)"
