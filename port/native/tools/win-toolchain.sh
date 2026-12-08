# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# win-toolchain.sh (sourced): the Windows x86-64 target for the native builds, from this PC's Linux shell. The LLVM
# on disk (clang, lld-link) targets x86_64-pc-windows-msvc against the installed MSVC and Windows SDK (headers and
# import libraries read in place through /mnt/c, which is case-insensitive as the SDK's includes need). Nothing is
# downloaded or installed. The C runtime is the DLL one (ucrtbase, VCRUNTIME140): the tree defines C library names
# (floor, ldexp, qsort, fwide), and with the DLL runtime the C library's own calls stay inside its DLL, as the Linux
# build's version script keeps them inside libc.
#   WIN_VC   the MSVC tools folder   (default: VS 2022 Build Tools, MSVC 14.44.35207)
#   WIN_SDK  the Windows Kits 10 folder and WIN_SDK_VER its version (default 10.0.26100.0)
WIN_VC=${WIN_VC:-"/mnt/c/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207"}
WIN_SDK=${WIN_SDK:-"/mnt/c/Program Files (x86)/Windows Kits/10"}
WIN_SDK_VER=${WIN_SDK_VER:-10.0.26100.0}
# a folder of links without spaces (the flags are word-split by the build scripts)
WIN_SYSROOT=${WIN_SYSROOT:-$HOME/projects/native-win/sysroot}
if [ ! -e "$WIN_SYSROOT/vc/include/vcruntime.h" ] || [ ! -e "$WIN_SYSROOT/sdk/Include/$WIN_SDK_VER/um/windows.h" ]; then
  mkdir -p "$WIN_SYSROOT"; ln -sfn "$WIN_VC" "$WIN_SYSROOT/vc"; ln -sfn "$WIN_SDK" "$WIN_SYSROOT/sdk"
fi
[ -e "$WIN_SYSROOT/vc/include/vcruntime.h" ] || { echo "win-toolchain: no MSVC at $WIN_VC (WIN_VC=...)"; return 1; }
[ -e "$WIN_SYSROOT/sdk/Include/$WIN_SDK_VER/um/windows.h" ] || { echo "win-toolchain: no Windows SDK $WIN_SDK_VER at $WIN_SDK"; return 1; }
WIN_T="--target=x86_64-pc-windows-msvc -march=x86-64-v3 -fms-runtime-lib=dll"
# the generated tree and stage 1 (no system headers): GNU C as on Linux; MS compatibility off (it declares size_t
# itself, which the tree's types.h declares as the console's). The windows-itanium target: the same objects, calls
# and type sizes as windows-msvc's for C, but a call's arguments are evaluated left to right as on Linux; the MS C++
# ABI's target evaluates them right to left, and the decomp's C has calls whose order the language leaves open
# (fn_1_C3A0C's fn_1_17920(fn_1_214C4(&t, ...), 0, t) read t before the call that writes it: the CPU lines moved)
# No system headers: this target on a Linux shell searches the sysroot's /usr/include (-nostdlibinc does not stop it), so
# the sysroot is a folder that does not exist (clang's own stdint.h and the like stand alone)
WIN_TREE_T="--target=x86_64-pc-windows-itanium -march=x86-64-v3 -fno-ms-compatibility -fno-ms-extensions --sysroot=$WIN_SYSROOT/no-system-headers"
WIN_INC="-isystem $WIN_SYSROOT/vc/include -isystem $WIN_SYSROOT/sdk/Include/$WIN_SDK_VER/ucrt
 -isystem $WIN_SYSROOT/sdk/Include/$WIN_SDK_VER/um -isystem $WIN_SYSROOT/sdk/Include/$WIN_SDK_VER/shared
 -D_CRT_SECURE_NO_WARNINGS -D_CRT_NONSTDC_NO_DEPRECATE"
WIN_LIBPATH="/libpath:$WIN_SYSROOT/vc/lib/x64 /libpath:$WIN_SYSROOT/sdk/Lib/$WIN_SDK_VER/ucrt/x64
 /libpath:$WIN_SYSROOT/sdk/Lib/$WIN_SDK_VER/um/x64"
