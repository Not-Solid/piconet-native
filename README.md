# piconet-native

F-Zero GX built from its decompilation as a native PC program, with Piconet's online races.

## What it is

One program, `piconet-native` (`piconet-native.exe` on Windows), holds the game, its menu and the online link.

- The game's code is the C of the F-Zero GX decompilation
  ([karamzov123/fzero-gx-decomp](https://github.com/karamzov123/fzero-gx-decomp)). A generator
  (`port/native/portable`) turns it into a tree that clang compiles: mechanical changes, plus the program's hook
  calls at the places the site tables name (`*-sites.tsv`). The tree is generated at build time and never committed.
- Around the game: boot, frame loop, window, input, sound, paths and disc (`port/native/app`), the race step with
  rollback and replays (`port/native/sim`, `port/core`), the menu (`port/native/menu`) and the lobby client
  (`port/native/net`).
- The renderer, `aurora-present`, is a library beside the program, built from `port/native/render` on WebGPU (Dawn).

No game data is stored here: no generated code, dumps, saved states, profiles or replays of real races. A build reads
your own disc image.

## Platforms

- Windows x86-64: `port/native/build-fast.sh win` and `port/native/render/build-win.sh`, cross-built from WSL with
  clang and lld-link against the installed MSVC and Windows SDK.
- Linux x86-64: `port/native/build-fast.sh linux` and `port/native/app/tools/build-aurora-linux.sh`.
- The program is compiled for x86-64-v3 and refuses to start on a processor without AVX2.

## Requirements

- WSL (Ubuntu) with Python 3, CMake, Ninja and LLVM 20.1.8 for Linux (`LLVM_BIN`).
- For the Windows program: Visual Studio 2022 Build Tools (MSVC 14.44.35207) and Windows SDK 10.0.26100.0, read in
  place from WSL (`WIN_VC`, `WIN_SDK`, `WIN_SDK_VER`: `port/native/tools/win-toolchain.sh`).
- A checkout of the decompilation at commit `15729eaa6070e12291941704a8b7e51fb2495012` (`DECOMP`), and
  decomp-toolkit (`dtk`) at the version the decompilation's `configure.py` pins.
- Your own disc image of F-Zero GX (USA), as an ISO, and its `sys/main.dol` and `files/` as the decompilation's
  `tools/prepare_orig.py` leaves them.
- The program's libraries as source folders: SDL3's headers (`SDL3_DIR`; `SDL_INC` for Linux), Dear ImGui
  (`IMGUI_DIR`), Zstandard (`ZSTD_DIR`), xxHash (`XXHASH_DIR`), liblzma (`LZMA_DIR`), libcurl (`NET_CURL`),
  Mbed TLS (`NET_MBEDTLS`, Linux), Velopack's C library (`VELOPACK_LIBC`, Windows). Their versions are in
  [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
- The renderer's dependency sources in one folder (`AURORA_DEPS_WIN`) and a clang-cl CMake toolchain file
  (`AURORA_TOOLCHAIN_WIN`); for Linux, the same sources (`DEPS`) and SDL's source (`SDL_SRC`). The pinned versions are in
  `port/native/render/graphics/aurora/cmake/AuroraDependencyVersions.cmake`.
- The interface's fonts, Saira Condensed and Saira Semi Condensed (SIL Open Font License 1.1), in `fonts/` beside the
  program.

## Building

In WSL, in a clone:

    git submodule update --init                          # external/protocol
    port/native/portable/split.sh DECOMP ORIG SPLIT      # once per decompilation commit: dtk's split
    DECOMP=... SPLIT=... LLVM_BIN=... BUILD_QUEUE=0 \
        port/native/build-fast.sh win --to OUT           # linux | win | both
    port/native/render/build-win.sh                      # aurora-present.dll, into BUILD

`ORIG` is the folder that holds `GFZE01/sys/main.dol` and `GFZE01/files/`. `build-fast.sh` builds incrementally and
copies the program (with its `.pdb` on Windows) into `OUT`, a new folder. `build-win.sh` builds into `BUILD`, by
default `build-win` beside the clone.

## Running

The program folder holds `piconet-native.exe`, `aurora-present.dll`, the libraries listed under "The runtime
libraries" in THIRD-PARTY-NOTICES.md, and `fonts/`. Started with no arguments, the program opens the menu over a demo
race in its own window. On the first start it asks for the disc image (an ISO or GCM, or an extracted game folder) and
checks it. The command-line options are listed at the top of `port/native/app/app_main.c`.

## Checks

What needs no disc and no GPU (the hosted CI's `checks` job: `switches`, `race-sites`, float vectors, `fzmode`,
input vectors) runs on any Linux or WSL machine with Python 3, CMake, Ninja and a C/C++ compiler:

    port/native/tools/ci-local.sh              # all of them; or name some: switches race-sites float fzmode input

A change lands only after the gates in `port/native/app/tools/land-gates.txt` pass on the built Windows program, in
this order:

| Gate | What it checks |
|---|---|
| `race-sites` | every race rule of the patch image is a site row of the generated tree |
| `switches` | every test switch the source reads has its row in `port/native/driver/SWITCHES.md` |
| `start-check` | the staged build, started as a player starts it, from a throwaway copy |
| `exact` | fixed races and replays, raced headless: the trace and the machines' state after every step equal the SHA-256 sums in `exact-gate.tsv` |
| `start-report` | a player's start, driven: every unit reports its start decision |
| `smoke` | a player's start driven through the menus: boot and a lap, played back to the same place |

On every push and pull request, `.github/workflows/ci.yml` runs the `switches` and `race-sites` gates and the fzmode compiler's gate on a hosted runner, with no disc and no GPU. Its `arm64-vectors` job runs the float and input vectors on an arm64 runner: every row must equal the x86-64 recording (L-ARM).

Two of them need no game: `python3 -I port/native/sim/check_race_sites.py` and
`python3 -I port/native/driver/switches.py --gate`.

## Limits

- The build and the gates run on the project's own machine. Elsewhere, every variable above must name its input.
- The renderer's dependency sources, its toolchain file and the fonts are not in the repository.
- The `start-check`, `exact`, `start-report` and `smoke` gates need the disc and recorded inputs that are not in the
  repository.
- The gates run on Windows only. The Linux program is built by the same scripts and is not gated.

## Layout

| Path | What it is |
|---|---|
| `port/native/` | the native program: [port/README.md](port/README.md) lists its folders |
| `port/native/render/` | the renderer, a CMake project. `graphics/aurora/` is carried over from Aurora: `lib/fzr/` is the renderer's own draw path (fzr), `lib/gx/` Aurora's translation of the game's GX commands, `lib/gfx/` frames, pipelines and their cache, `lib/webgpu/` the WebGPU device. `include/gxruntime/aurora_present.h` is the interface the program loads |
| `port/core/` | the shared race core in C++20: a race from a launch file or a replay, the relay link, rollback, replays |
| `port/facts/` | the table of the game's addresses, offsets and limits, and the headers generated from it |
| `port/image/` | the patch image's routines and memory map, read by the build |
| `handbook/` | the developer handbook, one page per area: start at [handbook/README.md](handbook/README.md) |
| `external/protocol` | [piconet-protocol](https://github.com/piconet-live/piconet-protocol), a submodule: the shared file formats and messages |

## Contributing

Fork, branch, and open a pull request: [CONTRIBUTING.md](CONTRIBUTING.md). Bigger changes go to Piconet's
[Discord](https://discord.gg/DcauFmsGh) first.

Most of the code in this repository was written with an AI coding agent. Every change passes the same gates.

## Licence

Copyright (C) 2026 the Piconet authors.

The Piconet authors' work in this repository is under the Mozilla Public License 2.0 ([LICENSE](LICENSE)). Releases up
to 0.7.34 were published under GPL-3.0-or-later and stay under it.

Source files carry `SPDX-License-Identifier: MPL-2.0` and the licence's Exhibit A notice. For the repository's own
documents and data files, and for `port/native/render/graphics/aurora` (most of its files carry no header, as Aurora's
do not), the notice is here:

> This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
> distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

The renderer (`port/native/render`) is ours under the same licence, with lines carried over from Aurora, which are
MIT, under Aurora's notice in `port/native/render/graphics/aurora/LICENSE`; where the renderer's code came from and
what is still Aurora's: `port/native/render/THIRD_PARTY.md`.

Not under this licence: the game's own code and data. The program's game code is generated at build time from the
F-Zero GX decompilation (CC0), and a few files here are C written from the game's own assembly, function by function:
`port/native/ppc/ppc_mtx.*`, `ppc_rel.*`, `ppc_rt.*`, `ppc_stcoli.c`, `port/native/gfx/gfx_asm.c`,
`port/native/sim/sim_axfx.c`, `sim_imgdec.c`, `sim_movie.c`, `port/native/audio/src/adx.c` and `fx.c` (with
`include/nax/adx.h` and `fx.h`). They carry no licence line.

Third-party code in the tree and the libraries shipped with the program: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
This software is based in part on the work of the FreeType Team. Portions of this software are copyright © 2026 The
FreeType Project (https://freetype.org). All rights reserved.
