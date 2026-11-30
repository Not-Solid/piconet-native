# port

The native program and the parts it is built from. The handbook ([handbook/README.md](../handbook/README.md)) has one
page per area; the folder READMEs below hold each folder's history.

| Folder | What it is |
|---|---|
| `core/` | The race core, a C++20 library compiled into the program: a race set up from a launch file or a replay, the link to the relay, rollback, replays recorded and played. `third_party/picojson` is BSD-2-Clause. |
| `facts/` | One table of the game's addresses, offsets, masks and limits (`game.tsv`); the code includes the numbers generated from it (`generated/`). |
| `image/` | The patch image: PowerPC routines and data (`mod.bin`) and the patched words of the game's code (`patches.json`), both made by `build.py`, not stored. The program's build reads its memory map (`routines/`). |
| `native/` | The native program, below. |

## native

| Folder | What it is |
|---|---|
| `portable/` | The generator: the decompilation's C turned into a tree that clang compiles (`split.sh`, `portable.py`). |
| `ppc/` | What the generated code calls: the exact PowerPC float operations (`ppc_ops.h`), the DOL's matrix library in C (`ppc_mtx.h`), and main.rel's functions that exist only as assembly, in C (`ppc_rel.h`). |
| `sim/` | The race step built from the generated tree, its rule-site tables and the rollback. |
| `app/` | The program around the game: boot, frame loop, threads, window, input, paths, replays, the start; the build's unit lists (`build.sh`) and the landing tools (`tools/`). |
| `gfx/` | The program's GX device: the game's drawing code writes its command stream there, and the renderer draws it. |
| `render/` | The renderer, `aurora-present`, a CMake project (`build-win.sh`). |
| `menu/` | The interface: the menu over the demo race, Garage, Options, Replays, emblems. |
| `net/` | The online link: lobbies, races over the relay, updates. |
| `audio/` | The sound: the console's AX mixer and ADX music in C, played through SDL. |
| `disc/` | The disc checks: images, folders, the file table, pinned hashes (`DiscPins.json`). |
| `fzmode/` | The compiler of the game-mode files (`.fzmode`), a C++ port of the protocol's. |
| `mods/` | The Mods page's library. |
| `driver/` | The test driver for the running program, its tests and the switch table (`SWITCHES.md`). |
| `tools/` | The build's tools (`fastbuild.py`, the Windows toolchain and call conversion) and the comparison tools. |

`build-fast.sh linux|win|both [--to DIR]` builds the program incrementally ([README.md](../README.md), "Building").

No game data lives here: no generated code, dumps, saved states, profiles or replays of real races.
