#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# build-embree.sh linux|win OUT: Embree's objects into OUT/embree (README.md here), for app/build.sh and app/build-win.sh:
# Embree 4.4.1 (github.com/RenderKit/embree, Apache-2.0), the acoustics bake's ray tracer (audio/acoustics/acou_bake.cpp),
# from its release source in ~/projects/native-dev/third_party-src (README.md: the archive's SHA-256), with the
# configure step done once (this folder's config.h, hash.h, include/embree4/rtcore_config.h: triangles only, AVX2 only,
# its own task system, static). Then the check that no object calls a C library name the game's tree defines
# (net/build-net.sh NET_TREE_LIBC). tools/fastbuild.py reads EMBREE_LOW, EMBREE_ISA, EMBREE_COM and EMBREE_DEFS from here.
#   EMBREE_SRC (the release source), LLVM_BIN; win: tools/win-toolchain.sh's WIN_T and WIN_INC.
# Run under the house locks (the callers are).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); N=$(cd "$here/../../.." && pwd)
target=${1:?linux|win}; O=${2:?OUT}
# CMake's lists for this configuration (cmake -DEMBREE_ISA_AVX2=ON, every other ISA, geometry and option off: README.md),
# as paths in the release: the units built with EMBREE_LOWEST_ISA (the API, the scene, the factories, and the kernels
# of the lowest ISA), the units only the ISA's own library has (CMake's NAME.cpp.avx2.cpp, which only includes NAME.cpp),
# and the common library's. (CMake builds 30 of the lowest's units again into its AVX2 library; with AVX2 the lowest ISA
# both builds are the same code in the same namespace, the lowest's with more, which CMake's two static libraries hide
# from the link: here, as plain objects, they are built once)
EMBREE_LOW="kernels/builders/primrefgen.cpp kernels/bvh/bvh.cpp kernels/bvh/bvh4_factory.cpp kernels/bvh/bvh8_factory.cpp kernels/bvh/bvh_builder.cpp kernels/bvh/bvh_builder_hair.cpp kernels/bvh/bvh_builder_hair_mb.cpp kernels/bvh/bvh_builder_morton.cpp kernels/bvh/bvh_builder_sah.cpp kernels/bvh/bvh_builder_sah_mb.cpp kernels/bvh/bvh_builder_sah_spatial.cpp kernels/bvh/bvh_builder_twolevel.cpp kernels/bvh/bvh_collider.cpp kernels/bvh/bvh_intersector1_bvh4.cpp kernels/bvh/bvh_refit.cpp kernels/bvh/bvh_rotate.cpp kernels/bvh/bvh_statistics.cpp kernels/common/acceln.cpp kernels/common/accelset.cpp kernels/common/alloc.cpp kernels/common/device.cpp kernels/common/geometry.cpp kernels/common/motion_derivative.cpp kernels/common/rtcore.cpp kernels/common/rtcore_builder.cpp kernels/common/scene.cpp kernels/common/scene_curves.cpp kernels/common/scene_grid_mesh.cpp kernels/common/scene_instance.cpp kernels/common/scene_instance_array.cpp kernels/common/scene_line_segments.cpp kernels/common/scene_points.cpp kernels/common/scene_quad_mesh.cpp kernels/common/scene_triangle_mesh.cpp kernels/common/scene_user_geometry.cpp kernels/common/scene_verify.cpp kernels/common/stat.cpp kernels/common/state.cpp kernels/geometry/curve_intersector_virtual_4i.cpp kernels/geometry/curve_intersector_virtual_4i_mb.cpp kernels/geometry/curve_intersector_virtual_4v.cpp kernels/geometry/curve_intersector_virtual_8i.cpp kernels/geometry/curve_intersector_virtual_8i_mb.cpp kernels/geometry/curve_intersector_virtual_8v.cpp kernels/geometry/instance_array_intersector.cpp kernels/geometry/instance_intersector.cpp kernels/geometry/primitive4.cpp kernels/subdiv/bezier_curve.cpp kernels/subdiv/bspline_curve.cpp kernels/subdiv/catmullrom_curve.cpp"
EMBREE_ISA="kernels/bvh/bvh_intersector1_bvh8.cpp kernels/geometry/primitive8.cpp"
EMBREE_COM="common/lexers/stringstream.cpp common/lexers/tokenstream.cpp common/math/constants.cpp common/simd/sse.cpp common/sys/alloc.cpp common/sys/barrier.cpp common/sys/condition.cpp common/sys/estring.cpp common/sys/filename.cpp common/sys/library.cpp common/sys/mutex.cpp common/sys/regression.cpp common/sys/sysinfo.cpp common/sys/thread.cpp common/tasking/taskschedulerinternal.cpp"
# CMake's flags for clang (common/cmake/clang.cmake, the AVX2 ISA's), without its warnings: -w, as the other libraries';
# the language: C++11 on Linux (CMake's), C++17 on Windows (MSVC's standard library takes no less: EMBREE_STD_WIN)
EMBREE_DEFS="-O3 -w -DNDEBUG -DEMBREE_STATIC_LIB -DEMBREE_TARGET_AVX2 -DTASKING_INTERNAL -fsigned-char -fno-strict-aliasing -fvisibility=hidden -fvisibility-inlines-hidden -mf16c -mavx2 -mfma -mlzcnt -mbmi -mbmi2"
EMBREE_STD_LINUX="-std=c++11"
EMBREE_STD_WIN="-std=c++17"
SRC=$HOME/projects/native-dev/third_party-src
L=${LLVM_BIN:-$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin}
E=${EMBREE_SRC:-$SRC/embree-4.4.1/src/embree-4.4.1}
NET_TREE_LIBC=$(sed -n 's/^NET_TREE_LIBC="\(.*\)"$/\1/p' "$N/net/build-net.sh")
# (this folder first: the sources' "../config.h" and "../hash.h" from kernels/common find it through include/)
INC="-I $here/include -I $here/include/embree4 -I $E/include"
mkdir -p "$O/embree"
case $target in
  linux) CF="--target=x86_64-unknown-linux-gnu -march=x86-64-v3 -fno-pic $EMBREE_STD_LINUX";;
  win)
    : "${WIN_T:?build-embree: win needs tools/win-toolchain.sh}"
    CF="$WIN_T -isystem $("$L/clang" -print-resource-dir)/include $WIN_INC -DNOMINMAX -DWIN32_LEAN_AND_MEAN $EMBREE_STD_WIN"
    ;;
  *) echo "build-embree: linux or win"; exit 2;;
esac
one() {   # one() PREFIX EXTRA-DEFS PATH...: JOBS (16) compiles at a time
  local p=$1 x=$2; shift 2
  for f; do
    while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-16}" ]; do wait -n || exit 1; done
    n=$(echo "${f%.cpp}" | tr / _); "$L/clang++" $CF $EMBREE_DEFS $x $INC -c "$E/$f" -o "$O/embree/${p}_$n.o" &
  done
}
one low -DEMBREE_LOWEST_ISA $EMBREE_LOW
one avx2 "" $EMBREE_ISA
one com "" $EMBREE_COM
while [ "$(jobs -rp | wc -l)" -gt 0 ]; do wait -n || { echo "build-embree: Embree did not compile"; exit 1; }; done
bad=$("$L/llvm-nm" -A -u "$O"/embree/*.o | grep -E " U ($(echo $NET_TREE_LIBC | tr ' ' '|'))$" || true)
[ -z "$bad" ] || { echo "build-embree: these call a C library name the game defines:"; echo "$bad"; exit 1; }
echo "build-embree: $(ls "$O"/embree/*.o | wc -l) objects in $O/embree"
