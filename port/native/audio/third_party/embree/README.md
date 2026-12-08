# Embree (the acoustics bake's ray tracer)

The acoustics bake (`../../acoustics/acou_bake.cpp`, in the program through `app/app_acou.cpp`) traces its rays with
Embree, compiled into the program statically from its release source, the way the lobby link's curl and mbedTLS are
(`net/README.md`, "The libraries"): the release is downloaded once into a new folder of its own,
`~/projects/native-dev/third_party-src/embree-4.4.1/` (the archive, its checksum, and `src/`, the archive unpacked),
and is only ever read. Nothing of Embree's own build (CMake) runs in the program's build.

| Library | Version | From | Checked |
|---|---|---|---|
| Embree | 4.4.1 | https://github.com/RenderKit/embree/archive/refs/tags/v4.4.1.tar.gz | SHA-256 `dcf338cc61b636c871ccf370e673bfd380c5ecb71ce49ad50f28e1d4ec9995dc`, the archive as downloaded (2026-12-07; GitHub's tag archive: no published sum or signature checked) |

Licence: Apache License 2.0, Copyright 2009-2021 Intel Corporation (`THIRD-PARTY-NOTICES.md`, "Embree"). Of the
third-party code in Embree's `third-party-programs.txt`, none is in the units built here (TBB, OIDN and DPC++ are
other builds'; OpenSubdiv's, GLFW's, ImGui's and the others' are the tutorials'; sse2neon, MIT, is the ARM build's).

## The configuration

What CMake 3.31.6 wrote for this configure, done once (2026-12-07, LLVM 20.1.8's clang, with
`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` for the lists), kept here:

```
cmake SRC -DCMAKE_BUILD_TYPE=Release -DEMBREE_STATIC_LIB=ON -DEMBREE_TASKING_SYSTEM=INTERNAL -DEMBREE_ISPC_SUPPORT=OFF \
  -DEMBREE_TUTORIALS=OFF -DEMBREE_ISA_SSE2=OFF -DEMBREE_ISA_SSE42=OFF -DEMBREE_ISA_AVX=OFF -DEMBREE_ISA_AVX2=ON \
  -DEMBREE_ISA_AVX512=OFF -DEMBREE_GEOMETRY_TRIANGLE=ON -DEMBREE_GEOMETRY_QUAD=OFF -DEMBREE_GEOMETRY_CURVE=OFF \
  -DEMBREE_GEOMETRY_SUBDIVISION=OFF -DEMBREE_GEOMETRY_USER=OFF -DEMBREE_GEOMETRY_INSTANCE=OFF \
  -DEMBREE_GEOMETRY_INSTANCE_ARRAY=OFF -DEMBREE_GEOMETRY_GRID=OFF -DEMBREE_GEOMETRY_POINT=OFF -DEMBREE_RAY_PACKETS=OFF \
  -DEMBREE_FILTER_FUNCTION=OFF -DEMBREE_RAY_MASK=OFF -DEMBREE_BACKFACE_CULLING=OFF -DEMBREE_COMPACT_POLYS=OFF \
  -DEMBREE_STAT_COUNTERS=OFF -DEMBREE_SYCL_SUPPORT=OFF -DEMBREE_ZIP_MODE=ON
```

- `include/embree4/rtcore_config.h`: CMake's, as written.
- `config.h`: CMake's `kernels/config.h`, its one include made one step shorter (it sits beside `include/` here).
- `hash.h`: CMake's `kernels/hash.h` (`RTC_HASH ""`: no git hash in a release archive).
- The sources find these first: `-I include -I include/embree4` before the release's `include`; the sources'
  `"../config.h"` and `"../hash.h"` (from `kernels/common`) resolve against `include/` to this folder.
- Triangles only, one ray at a time (`rtcIntersect1`, `rtcOccluded1`), AVX2 only (the program's x86-64-v3 floor),
  Embree's own task system (no TBB), no ISPC, no GPU.

## The build

`build-embree.sh linux|win OUT` (the old scripts', `app/build.sh` and `app/build-win.sh`) and `tools/fastbuild.py`
`embree_units` (which reads the lists and flags from the script) compile 67 units into OUT/embree:

- `EMBREE_LOW`: CMake's `embree` library (`-DEMBREE_LOWEST_ISA`), the API, the scene, the builders and the kernels.
- `EMBREE_ISA`: the two units only its `embree_avx2` library has. CMake builds 30 of the lowest's units into that
  library again; with AVX2 as the lowest ISA the two builds are the same code in the same namespace (the lowest's with
  more), which CMake's two static libraries hide from its link. As plain objects here they are built once.
- `EMBREE_COM`: its `sys`, `math`, `simd`, `lexers` and `tasking` libraries.
- `EMBREE_DEFS`: CMake's flags for clang (`common/cmake/clang.cmake`, the AVX2 ISA's), without its warnings; C++11 on
  Linux as CMake's, C++17 on Windows (MSVC's standard library takes no less: `EMBREE_STD_LINUX`, `EMBREE_STD_WIN`).
- Windows: plain Windows objects, outside winabi's rewrite (they call none of the program's functions).
- Then the check that no object calls a C library name the game's tree defines (`net/build-net.sh` `NET_TREE_LIBC`).

## Again after a new Embree

Download and check the release into `~/projects/native-dev/third_party-src/embree-NEW/`, run the configure above into
a build folder outside the repository, copy its three headers here (the include line in `config.h` as above), and take
the three lists from its `compile_commands.json` (`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`): the units with
`EMBREE_LOWEST_ISA`, the `.avx2.cpp` units whose included file is not among those, and the rest. Bump `BAKE_VERSION`
in `app/app_acou.cpp` (the players' kept bakes are then made anew; Embree's version is in the key too).

## ARM

Embree builds for AArch64 with NEON through its bundled sse2neon (`common/simd/arm`, MIT): a `-DEMBREE_ARM`
configure of its own, its own three headers and lists, and sse2neon's notice. Not done.
