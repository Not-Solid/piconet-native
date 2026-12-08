#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build-net.sh linux|win OUT: the lobby link's objects into OUT/net (README.md, "The libraries"), for app/build.sh and
# app/build-win.sh: curl 8.23.0 (curl.se; HTTP only; Linux with mbedTLS 3.6.7 LTS and third_party/curl-linux/curl_config.h,
# Windows with Schannel and third_party/curl-win/curl_config.h, curl's lib/config-win32.h unguarded), from ~/projects/native-dev/third_party-src (README.md), the
# lobby's C++ (NET_SRC), app_sha1.c again as net_sha1_hex, then the check that no object calls a C library name the
# game's tree defines (NET_TREE_LIBC). tools/fastbuild.py reads NET_SRC, NET_CURL_OFF and NET_TREE_LIBC from here.
#   NET_CURL, NET_MBEDTLS (the release sources), LLVM_BIN, PROTOCOL_GENERATED; win: tools/win-toolchain.sh's WIN_T, WIN_INC,
#   and VELOPACK_LIBC (Velopack's C library as released, net_update.cpp's: tools/fastbuild.py says what of it is used).
# Run under the house locks (the callers are).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); N=$(cd "$here/.." && pwd)
target=${1:?linux|win}; O=${2:?OUT}
NET_SRC="net_thread.cpp net_lobby.cpp lobby_session.cpp lobby_checks.cpp chat_mask.cpp custom_rules.cpp host_mode_file.cpp net_feed.cpp net_update.cpp emblem_files.cpp quick_when.cpp lobby_numbers.cpp tv_state.cpp tv_feed.cpp"
NET_CURL_OFF="-DCURL_DISABLE_COOKIES -DCURL_DISABLE_AWS -DCURL_DISABLE_HEADERS_API"
NET_TREE_LIBC="qsort floor ldexp fwide sqrt"
# HTTP only on Windows: since 8.17 curl's HTTP_ONLY is CMake's alone (curl_setup.h no longer reads it), so the same
# protocols are turned off by name as the Linux header has them (curl-linux/curl_config.h's CURL_DISABLE_*)
NET_CURL_HTTP_ONLY="-DCURL_DISABLE_DICT -DCURL_DISABLE_FILE -DCURL_DISABLE_FTP -DCURL_DISABLE_GOPHER -DCURL_DISABLE_IMAP -DCURL_DISABLE_LDAP -DCURL_DISABLE_LDAPS -DCURL_DISABLE_MQTT -DCURL_DISABLE_POP3 -DCURL_DISABLE_IPFS -DCURL_DISABLE_RTSP -DCURL_DISABLE_SMTP -DCURL_DISABLE_TELNET -DCURL_DISABLE_TFTP"
SRC=$HOME/projects/native-dev/third_party-src
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
PROTO=${PROTOCOL_GENERATED:-$N/../../external/protocol/protocol/generated}
CURL=${NET_CURL:-$SRC/curl-8.23.0/src/curl-8.23.0}; MBED=${NET_MBEDTLS:-$SRC/mbedtls-3.6.7/src/mbedtls-3.6.7}
mkdir -p "$O/net"
case $target in
  linux)
    CF="--target=x86_64-unknown-linux-gnu -march=x86-64-v3 -fno-pic"
    CXXF="$CF -O2 -g"
    CURLF="$CF -O2 -w -fvisibility=hidden -DHAVE_CONFIG_H -DBUILDING_LIBCURL -DCURL_STATICLIB -DCURL_HIDDEN_SYMBOLS $NET_CURL_OFF -D_GNU_SOURCE -I $here/third_party/curl-linux -I $CURL/include -I $CURL/lib -I $MBED/include"
    ls "$MBED"/library/*.c | xargs -P "${JOBS:-16}" -I{} bash -c 'f={}; "$0" $1 -c "$f" -o "$2/net/mbedtls_$(basename "$f" .c).o"' \
      "$L/clang" "$CF -O2 -w -I $MBED/include -I $MBED/library" "$O" || { echo "build-net: mbedTLS did not compile"; exit 1; }
    ;;
  win)
    : "${WIN_T:?build-net: win needs tools/win-toolchain.sh}"
    RES=$("$L/clang" -print-resource-dir)
    CF="$WIN_T -isystem $RES/include $WIN_INC"
    CXXF="$CF -O2 -g -gcodeview -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_CRT_SECURE_NO_WARNINGS"
    CURLF="$CF -O2 -w -DHAVE_CONFIG_H -I $here/third_party/curl-win -DBUILDING_LIBCURL -DCURL_STATICLIB $NET_CURL_HTTP_ONLY -DUSE_SCHANNEL -DUSE_WINDOWS_SSPI -DUSE_IPV6 -DNOMINMAX -DWIN32_LEAN_AND_MEAN $NET_CURL_OFF -I $CURL/include -I $CURL/lib"
    ;;
  *) echo "build-net: linux or win"; exit 2;;
esac
for d in "" vtls vauth curlx vquic vssh vdns; do ls "$CURL/lib/$d" | grep '\.c$' | sed "s|^|$d/|"; done |
  xargs -P "${JOBS:-16}" -I{} bash -c 'f={}; n=$(echo "${f#/}" | tr / _); "$0" $1 -c "$2/lib/${f#/}" -o "$3/net/curl_${n%.c}.o"' \
    "$L/clang" "$CURLF" "$CURL" "$O" || { echo "build-net: curl did not compile"; exit 1; }
INC="-I $here -I $PROTO -I $PROTO/../cxx -I $CURL/include -DCURL_STATICLIB -I $N/fzmode/include"   # (fzmode.h: host_mode_file.cpp)
[ "$target" != win ] || INC="$INC -I ${VELOPACK_LIBC:-$HOME/projects/velopack-libc/1.2.161}/include"
for f in $NET_SRC; do
  # C++17 but the thread's (relay_packets.g.h is C++20; json_wire.h's Value cannot be C++20's: fastbuild.py says why)
  std="-std=c++17 -Wno-c++20-extensions"; [ "$f" = net_thread.cpp ] && std="-std=c++20"
  "$L/clang++" $CXXF $std -Wall -Wextra $INC -c "$here/$f" -o "$O/net/${f%.cpp}.o" || exit 1
done
"$L/clang" $CF -O2 -Wall -Wextra -Dapp_sha1_hex=net_sha1_hex -c "$N/app/app_sha1.c" -o "$O/net/net_sha1.o"
bad=$("$L/llvm-nm" -A -u "$O"/net/*.o | grep -E " U ($(echo $NET_TREE_LIBC | tr ' ' '|'))$" || true)
[ -z "$bad" ] || { echo "build-net: these call a C library name the game defines:"; echo "$bad"; exit 1; }
echo "build-net: $(ls "$O"/net/*.o | wc -l) objects in $O/net"
