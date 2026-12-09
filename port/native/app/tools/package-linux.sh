#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# package-linux.sh BUILD OUT [options]: the Linux package of the native program, as Velopack packs it: one AppImage
# (the player's whole program, a single file that runs from anywhere) and its update feed (the full package, which
# holds that AppImage, and releases.CHANNEL.json), from a built Linux program folder. Standalone; release.sh --linux
# runs it with the release's pack id, the Linux channel (Windows' channel + "-linux": beta-linux) and the download name. It uploads and publishes NOTHING (no such step here). README.md "The package and the
# updater" (Linux), handbook/app.md "Updates and the package".
#   BUILD  a built Linux program folder: piconet-native, libaurora-present.so (or aurora-present.so, renamed), fonts/, and the
#          renderer's seed fzr_imm_seed.bin (read beside the program; its build puts it beside aurora-present.so).
#          Velopack's library comes from VELOPACK_LIBC (land-lib.sh:
#          lib/velopack_libc_linux_x64_gnu.so of the release the program compiled against), shipped as velopack_libc.so.
#   OUT    a new folder: OUT/Piconet.AppDir (what the AppImage holds, before vpk adds Velopack's two files), OUT/feed
#          (what vpk made: PACKID-CHANNEL.AppImage, PACKID-VERSION-CHANNEL-full.nupkg, releases.CHANNEL.json, ...),
#          OUT/files.txt (the AppDir's file list), OUT/imports.txt (imports-check-linux.sh's verdict), OUT/vpk.log,
#          OUT/symbols (BUILD's piconet-native.debug and libaurora-present.so.debug when there: kept, never packed)
#   --version V      the package's version; default APP_VERSION from app/app_version.h
#   --pack-id ID     Velopack's pack id; default Piconet.Test (throwaway). The real one only by name (the release's)
#   --channel C      Velopack's channel; default test-native-linux (throwaway). Linux needs a channel of its own: a feed
#                    file is one channel's, and Windows' packages are in releases.beta.json (and a full package's name,
#                    PACKID-VERSION-CHANNEL-full.nupkg, would be Windows' one's). The real one, beta-linux, only by name
#   --appimage-name N  the AppImage's file name in OUT/feed (the players' download): vpk's PACKID-CHANNEL.AppImage
#                    renamed, and assets.CHANNEL.json saying so; default vpk's name. The release's: Piconet-linux-x86_64.AppImage
#                    (the updater never asks for it: an update is the full or delta package releases.CHANNEL.json lists)
#   --from DIR       the version before (an earlier OUT, or a feed folder): its packages and feed files copied into
#                    OUT/feed first, so vpk makes a delta package and the feed file lists both versions
#   --notes FILE     the version's release notes (markdown)
#   --compression A  the AppImage's squashfs compression: gzip (default: vpk's, quick to read at the start) or xz
#                    (smaller, slower to read; vpk 1.2.161 takes no other)
# The AppImage: vpk's own Linux pack (`vpk pack` with no OS directive: Velopack.Packaging.Unix): the AppDir made here
# (its name ends .AppDir, so vpk takes it as it is), plus Velopack's usr/bin/sq.version and usr/bin/UpdateNix, then the
# system's mksquashfs and the AppImage runtime vpk carries (type2-runtime, static: no libfuse2 needed). Nothing is
# fetched. The AppImage's runtime gives the program APPIMAGE and APPDIR: app_install.c then knows the copy (an
# AppImage one, updated by UpdateNix) and writes the player's file types into their XDG folders at its start.
set -euo pipefail
die() { echo "package-linux: $*" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd); app=$(cd "$here/.." && pwd); repo=$(cd "$app/../../.." && pwd)
BUILD=${1:?BUILD}; OUT=${2:?OUT}; shift 2
VERSION=$(sed -n 's/^#define APP_VERSION "\(.*\)"$/\1/p' "$app/app_version.h")
TITLE=$(sed -n 's/^#define APP_NAME "\(.*\)"$/\1/p' "$app/app_version.h")
PACK_ID=Piconet.Test; CHANNEL=test-native-linux; FROM=; NOTES=; COMP=gzip; NAME=
while [ $# -gt 0 ]; do
  case $1 in
    --version) VERSION=${2:?}; shift 2;; --pack-id) PACK_ID=${2:?}; shift 2;; --channel) CHANNEL=${2:?}; shift 2;;
    --from) FROM=${2:?}; shift 2;; --notes) NOTES=${2:?}; shift 2;; --compression) COMP=${2:?}; shift 2;;
    --appimage-name) NAME=${2:?}; shift 2;;
    *) echo "package-linux: unknown option $1" >&2; exit 2;;
  esac
done
[ -n "$VERSION" ] && [ -n "$TITLE" ] || die "no APP_VERSION / APP_NAME in $app/app_version.h"
[[ $VERSION =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$ ]] || die "the version $VERSION is not three numbers (and a pre-release)"
[[ $PACK_ID =~ ^[A-Za-z0-9.]+$ ]] && [[ $CHANNEL =~ ^[A-Za-z0-9-]+$ ]] || die "pack id or channel with other characters"
case $COMP in gzip|xz) ;; *) die "--compression gzip or xz";; esac
[ -z "$NAME" ] || [[ $NAME =~ ^[A-Za-z0-9._-]+\.AppImage$ ]] || die "--appimage-name $NAME: letters, digits, . _ - and .AppImage at the end"
case $NAME in *-full.nupkg|*-delta.nupkg|releases.*|assets.*|RELEASES*) die "--appimage-name $NAME is a feed file's name";; esac
[ -d "$BUILD" ] || die "no folder $BUILD"
[ ! -e "$OUT" ] || die "$OUT exists (a package goes into a new folder)"
AUR=$BUILD/libaurora-present.so; [ -f "$AUR" ] || AUR=$BUILD/aurora-present.so
for f in piconet-native fzr_imm_seed.bin fzr_imm_told.bin fzr_spirv.bin; do [ -f "$BUILD/$f" ] || die "$BUILD has no $f"; done
[ -f "$AUR" ] || die "$BUILD has no libaurora-present.so (or aurora-present.so)"
[ -d "$BUILD/fonts" ] || die "$BUILD has no fonts/"
head -c 4 "$BUILD/piconet-native" | grep -q $'\x7fELF' || die "$BUILD/piconet-native is not a Linux program"
VELOPACK_LIBC=${VELOPACK_LIBC:-$HOME/projects/velopack-libc/1.2.161}
VSO=$VELOPACK_LIBC/lib/velopack_libc_linux_x64_gnu.so
[ -f "$VSO" ] || die "no Velopack Linux library at $VSO"
command -v mksquashfs > /dev/null || die "no mksquashfs (squashfs-tools): vpk's Linux pack needs it"
VPK=${VPK:-$HOME/.dotnet/tools/vpk}
[ -x "$VPK" ] || die "no vpk at $VPK"
export DOTNET_ROOT=${DOTNET_ROOT:-$HOME/.dotnet} DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
case $CHANNEL in test-*) ;; *) echo "package-linux: the channel $CHANNEL is not a throwaway one: an AppImage on it takes this package";; esac

mkdir -p "$OUT/feed"
OUT=$(cd "$OUT" && pwd); AD=$OUT/Piconet.AppDir; BIN=$AD/usr/bin
ICONDIR=$AD/usr/share/icons/hicolor/256x256/apps
mkdir -p "$BIN/fonts" "$ICONDIR" "$AD/usr/share/mime/packages" "$AD/usr/share/doc/piconet"
cp -p "$BUILD/piconet-native" "$BIN/piconet-native"
cp -p "$AUR" "$BIN/libaurora-present.so"
cp -p "$BUILD/fzr_imm_seed.bin" "$BIN/fzr_imm_seed.bin"   # (the renderer's seed, read beside the program: SDL_GetBasePath)
cp -p "$BUILD/fzr_spirv.bin" "$BIN/fzr_spirv.bin"         # (gpu-1 piece 5: its shipped SPIR-V, read beside the program too)
cp -p "$BUILD/fzr_imm_told.bin" "$BIN/fzr_imm_told.bin"   # (gpu-2: the seed's told keys, read beside the program at the start)
cp -p "$VSO" "$BIN/velopack_libc.so"
# the symbol files (release-stage.sh's NAME.debug: the program and the renderer whole, with their debug data), kept
# beside the package for reading crash reports, never in it (as package.sh keeps the pdbs)
for f in piconet-native.debug libaurora-present.so.debug; do
  [ ! -f "$BUILD/$f" ] || { mkdir -p "$OUT/symbols" && cp -p "$BUILD/$f" "$OUT/symbols/"; } || die "keep $f in $OUT/symbols"
done
cp -p "$BUILD"/fonts/* "$BIN/fonts/"
cp -p "$repo/LICENSE" "$AD/usr/share/doc/piconet/LICENSE.txt"
cp -p "$repo/THIRD-PARTY-NOTICES.md" "$AD/usr/share/doc/piconet/THIRD-PARTY-NOTICES.md"
# the icon: the program's own (app/piconet.ico, the launcher's), its 256x256 picture, which the file holds as a PNG
python3 -I - "$app/piconet.ico" "$ICONDIR/piconet.png" << 'EOF'
import struct, sys
d = open(sys.argv[1], "rb").read()
n = struct.unpack("<HHH", d[:6])[2]
for i in range(n):
    w, h, _, _, _, _, size, off = struct.unpack("<BBBBHHII", d[6 + 16 * i:22 + 16 * i])
    if (w, h) == (0, 0) and d[off:off + 4] == b"\x89PNG":
        open(sys.argv[2], "wb").write(d[off:off + size])
        break
else:
    sys.exit("no 256x256 PNG picture in " + sys.argv[1])
EOF
cp -p "$ICONDIR/piconet.png" "$AD/piconet.png"
cp -p "$ICONDIR/piconet.png" "$AD/.DirIcon"
# AppRun: the AppImage's runtime starts it with APPDIR and APPIMAGE set; the program finds its files beside itself
cat > "$AD/AppRun" << 'EOF'
#!/bin/sh
HERE="$(dirname "$(readlink -f "$0")")"
exec "$HERE/usr/bin/piconet-native" "$@"
EOF
chmod 755 "$AD/AppRun"
# the AppImage's own desktop entry (the AppImage format's: what an AppImage manager shows and integrates). The player's
# own registration is the program's (app_install.c's XDG form: Exec names the AppImage file, the defaults set)
cat > "$AD/piconet.desktop" << EOF
[Desktop Entry]
Type=Application
Name=$TITLE
Exec=piconet-native %f
Icon=piconet
Terminal=false
Categories=Game;ArcadeGame;
MimeType=application/x-piconet-replay;application/x-piconet-mode;
StartupWMClass=$TITLE
X-AppImage-Version=$VERSION
EOF
cat > "$AD/usr/share/mime/packages/piconet.xml" << EOF
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-piconet-replay">
    <comment>$TITLE replay</comment>
    <icon name="piconet"/>
    <glob pattern="*.fzrp"/>
  </mime-type>
  <mime-type type="application/x-piconet-mode">
    <comment>$TITLE game mode</comment>
    <icon name="piconet"/>
    <glob pattern="*.fzmode"/>
  </mime-type>
</mime-info>
EOF
if command -v desktop-file-validate > /dev/null; then
  desktop-file-validate "$AD/piconet.desktop" || die "desktop-file-validate refused the AppImage's piconet.desktop"
fi
bad=$(cd "$AD" && find . \( -iname '*.pdb' -o -iname '*.debug' -o -iname 'race.win' -o -iname 'bundle' -o -iname 'run.cmd' -o -type l \) | head -5)
[ -z "$bad" ] || die "these must not be in the package: $bad"
# every library the program's files need at load is in usr/bin or on every desktop Linux; the ones SDL and Dawn load by
# name (sound servers, the GPU's Vulkan, D-Bus, udev) are the system's and never shipped
"$here/imports-check-linux.sh" "$BIN" | tee "$OUT/imports.txt" || die "a library the package needs is neither in it nor on every desktop Linux (imports-check-linux.sh)"
(cd "$AD" && find . -type f -printf '%s\t%P\n' | sort -k2) > "$OUT/files.txt"

if [ -n "$FROM" ]; then
  [ -d "$FROM" ] || die "--from $FROM is no folder"
  FF=$FROM/feed; [ -d "$FF" ] || FF=$FROM
  [ -f "$FF/releases.$CHANNEL.json" ] || die "--from: no releases.$CHANNEL.json in $FF (a feed of channel $CHANNEL)"
  for f in "$FF"/*-full.nupkg "$FF"/*-delta.nupkg "$FF"/releases.*.json "$FF"/assets.*.json; do
    [ ! -f "$f" ] || cp -p "$f" "$OUT/feed/"
  done
fi
args=(pack --packId "$PACK_ID" --packVersion "$VERSION" --packDir "$AD" --mainExe piconet-native --runtime linux-x64
      --packTitle "$TITLE" --packAuthors "$TITLE" --channel "$CHANNEL" --outputDir "$OUT/feed" --compression "$COMP")
[ -z "$NOTES" ] || args+=(--releaseNotes "$NOTES")
echo "package-linux: $PACK_ID $VERSION, channel $CHANNEL, $(wc -l < "$OUT/files.txt") files from $BUILD"
(cd "$OUT" && "$VPK" "${args[@]}") > "$OUT/vpk.log" 2>&1 || { tail -30 "$OUT/vpk.log" >&2; die "vpk pack failed (its log: $OUT/vpk.log)"; }
# (vpk names it PACKID-CHANNEL.AppImage, PACKID.AppImage on its default channel)
IMG=$OUT/feed/$PACK_ID-$CHANNEL.AppImage; [ -f "$IMG" ] || IMG=$OUT/feed/$PACK_ID.AppImage
full=$OUT/feed/$PACK_ID-$VERSION-$CHANNEL-full.nupkg; [ -f "$full" ] || full=$OUT/feed/$PACK_ID-$VERSION-full.nupkg
[ -f "$IMG" ] || die "vpk made no $IMG (its log: $OUT/vpk.log)"
[ -f "$full" ] && [ -f "$OUT/feed/releases.$CHANNEL.json" ] || die "vpk made no full package of $VERSION or no releases.$CHANNEL.json"
# the AppImage holds what was packed, and Velopack's two files beside the program
# (the squashfs starts where the runtime's ELF file ends: its section headers are its last part)
OFF=$(python3 -I -c 'import struct,sys; h=open(sys.argv[1],"rb").read(64); print(struct.unpack_from("<Q",h,40)[0]+struct.unpack_from("<H",h,58)[0]*struct.unpack_from("<H",h,60)[0])' "$IMG")
(unsquashfs -o "$OFF" -l "$IMG" 2> /dev/null || true) | sed 's|^squashfs-root/\?||' | grep -v '^$' | sort > "$OUT/appimage-files.txt"
for f in AppRun piconet.desktop usr/bin/piconet-native usr/bin/libaurora-present.so usr/bin/fzr_imm_seed.bin usr/bin/fzr_imm_told.bin usr/bin/fzr_spirv.bin usr/bin/velopack_libc.so usr/bin/UpdateNix usr/bin/sq.version; do
  grep -qx "$f" "$OUT/appimage-files.txt" || die "the AppImage has no $f (its listing: $OUT/appimage-files.txt)"
done
if [ -n "$NAME" ] && [ "$NAME" != "$(basename "$IMG")" ]; then
  [ ! -e "$OUT/feed/$NAME" ] || die "$OUT/feed/$NAME exists"
  mv "$IMG" "$OUT/feed/$NAME" || die "rename the AppImage to $NAME"
  A=$OUT/feed/assets.$CHANNEL.json
  [ ! -f "$A" ] || python3 -I - "$A" "$(basename "$IMG")" "$NAME" << 'PY' || die "assets.$CHANNEL.json: the AppImage's new name"
import json, sys
path, old, new = sys.argv[1:]
a = json.load(open(path, encoding="utf-8-sig"))
n = 0
for x in a:
    if x.get("RelativeFileName") == old:
        x["RelativeFileName"] = new; n += 1
assert n == 1, f"{old} is listed {n} times"
open(path, "w", encoding="utf-8").write(json.dumps(a))
PY
  IMG=$OUT/feed/$NAME
fi
echo "package-linux: the AppImage: $IMG ($(stat -c %s "$IMG") bytes, $(wc -l < "$OUT/appimage-files.txt") entries; sha256 $(sha256sum "$IMG" | cut -c1-16)...)"
echo "package-linux: made in $OUT/feed:"
(cd "$OUT/feed" && ls -l | awk 'NR > 1 { printf "  %10d  %s\n", $5, $9 }')
echo "package-linux: nothing was uploaded (this script has no upload step)"
