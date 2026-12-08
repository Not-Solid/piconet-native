#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# imports-check-linux.sh DIR: every library the Linux program folder DIR (an AppImage's usr/bin) needs at load, and where
# a player's PC gets it: imports-check.sh's rule for Linux. Reads the dynamic section (NEEDED) of each ELF file in DIR
# with readelf. Every needed name must be one of two things, or the check fails (exit 1):
#   shipped   a file of DIR itself
#   system    part of every desktop Linux the program runs on (the list below: the C and C++ runtimes, X11, zlib, xz).
#             A new name goes in the list only with the reason it is on every desktop.
# Then the floor: the newest glibc and libstdc++ symbol versions the files need (weak ones left out: a missing one is
# only a feature off), said as the distributions that have them.
# And what must NOT be shipped: the libraries SDL and Dawn load by name while running (libpulse.so.0,
# libpipewire-0.3.so.0, libasound.so.2, libdbus-1.so.3, libudev.so.1, libvulkan.so.1, the X extensions, libwayland-*):
# the system's own are the ones that talk to its sound server, GPU driver and desktop; a copy beside the program would
# be the wrong version on another PC. They are in no NEEDED list, so a PC without them still starts (sound or the
# feature off). It reads only; nothing is written, run or downloaded. package-linux.sh runs it on the folder it packs.
set -euo pipefail
D=${1:?DIR}
[ -d "$D" ] || { echo "imports-check-linux: no folder $D" >&2; exit 2; }
command -v readelf > /dev/null || { echo "imports-check-linux: no readelf" >&2; exit 2; }
# libc.so.6, libm.so.6, ld-linux-x86-64.so.2: glibc. libgcc_s.so.1, libstdc++.so.6: GCC's runtime (every desktop's
# own programs need them). libX11.so.6: the X client library (X11 and XWayland desktops; the window is an X window).
# libz.so.1: zlib, liblzma.so.5: xz (both in every distribution's base system: the package manager needs them).
SYSTEM=" libc.so.6 libm.so.6 ld-linux-x86-64.so.2 libgcc_s.so.1 libstdc++.so.6 libX11.so.6 libz.so.1 liblzma.so.5
  libpthread.so.0 libdl.so.2 librt.so.1 "
SYSTEM=" $(echo $SYSTEM) "
NOT_SHIPPED="libpulse.so.0 libpulse-simple.so.0 libpipewire-0.3.so.0 libasound.so.2 libdbus-1.so.3 libudev.so.1 libvulkan.so.1
  libXext.so.6 libXcursor.so.1 libXi.so.6 libXrandr.so.2 libXfixes.so.3 libwayland-client.so.0 libwayland-cursor.so.0
  libwayland-egl.so.1 libxkbcommon.so.0 libdecor-0.so.0 libusb-1.0.so.0 libibus-1.0.so.5"
bad=0
for n in $NOT_SHIPPED; do
  if [ -e "$D/$n" ]; then echo "  $n: SHIPPED, but the system's own must be loaded (SDL/Dawn load it by name)"; bad=1; fi
done
glibc=0.0; cxx=3.4.0
while IFS= read -r f; do
  head -c 4 "$D/$f" | grep -q $'\x7fELF' || continue
  names=$(readelf -d "$D/$f" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort -u)
  for n in $names; do
    if [ -f "$D/$n" ]; then echo "  $f: $n shipped"
    elif [[ $SYSTEM == *" $n "* ]]; then echo "  $f: $n system"
    else echo "  $f: $n UNKNOWN (neither in the folder nor on every desktop Linux)"; bad=1
    fi
  done
  # the strong (not weak) versioned symbols this file takes from glibc and libstdc++
  v=$(objdump -T "$D/$f" 2>/dev/null | awk '$2 != "w" && /\*UND\*/' | grep -o 'GLIBC_2\.[0-9]*' | sort -t. -k2,2n | tail -1 | sed 's/GLIBC_//') || true
  [ -z "$v" ] || glibc=$(printf '%s\n%s\n' "$glibc" "$v" | sort -V | tail -1)
  v=$(objdump -T "$D/$f" 2>/dev/null | awk '$2 != "w" && /\*UND\*/' | grep -o 'GLIBCXX_3\.4\.[0-9]*' | sort -V | tail -1 | sed 's/GLIBCXX_//') || true
  [ -z "$v" ] || cxx=$(printf '%s\n%s\n' "$cxx" "$v" | sort -V | tail -1)
done < <(cd "$D" && find . -maxdepth 1 -type f | sed 's|^\./||' | sort)
# (for reading the floor: Ubuntu 24.04 has glibc 2.39 and GLIBCXX_3.4.33, Fedora 39 2.38 and 3.4.32, Debian 12 2.36 and
# 3.4.30, Ubuntu 22.04 2.35 and 3.4.30)
echo "  the floor: glibc $glibc, libstdc++ GLIBCXX_$cxx (Ubuntu 24.04: glibc 2.39, GLIBCXX_3.4.33; Ubuntu 22.04: 2.35, 3.4.30)"
[ $bad = 0 ] && echo "PASS" || { echo "FAIL"; exit 1; }
