# Where the renderer's code came from

This folder (`port/native/render`, built as `aurora-present.dll` / `libaurora-present.so`) is under the Mozilla Public
License 2.0 (the repository's `LICENSE`), like the program. Most of it is ours. It began as two outside projects; this
note says what is left of each and under which licence.

The files of `graphics/aurora` carry no licence headers (Aurora's own files have none, and most of them mix Aurora's
lines with ours). For the Piconet authors' work in that folder this is the licence's Exhibit A notice:

> This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
> distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

Aurora's lines in it stay under Aurora's MIT licence (below). The few files there that do carry a header say
`MPL-2.0` (wholly ours) or `MPL-2.0 AND MIT` (ours, holding lines carried over from Aurora: `lib/core.cpp`,
`lib/window.cpp`, `lib/window.hpp`). (It replaces the former `graphics/aurora/UPSTREAM.md` and `PATCHES.md`, which listed
Aurora's pin and the patch series on it; both are in git history.)

## GXRuntime (GPL-3.0-or-later)

The folder was imported (2026-11-22) from the recomp core's `GXRuntime`, a runtime for statically recompiled GameCube
games by Tomoeko, jw and Douglas Whittingham (last outside commit: recompcore `52c6b46ab5`, 2026-09-04). Its CPU core
(which mirrored Dolphin's interpreter, GPL-2.0-or-later), guest memory, devices, GX frontend, tests and its Aurora glue
are deleted (render1-vk35, render1-vk39). Nothing of its authors' code is left in this folder or in the program: the
build file's opening lines and `.gitignore` were written anew and its `LICENSE` file removed (the repository's `LICENSE`
covers this folder), and the reciprocal estimate tables that came from it are replaced by `port/native/ppc/gekko_fp.h`,
built from the processor's recorded outputs. A test folder that was never shipped (`port/native/ppc/test`) held
older copies; it was removed on 2026-12-07. The presenter that came in the same
folder (`backends/aurora/aurora_present.cpp`, `include/gxruntime/aurora_present.h`) was written by the Piconet authors.

## Aurora (MIT)

`graphics/aurora` began as Aurora (https://github.com/encounter/aurora, "Copyright (c) 2022 Luke Street", MIT: its
`LICENSE` is kept in `graphics/aurora/LICENSE` and quoted in the program's `THIRD-PARTY-NOTICES.md`), taken at upstream
`5179721f` (2026-10-12) with our patches on it. Aurora's application layer, GX API, command processor, input, ImGui,
Dawn / WebGPU back end, window, start-up and helpers are deleted or rewritten. Still substantially Aurora's (more than
half of each file's lines unchanged from that base, render1-vk49's count):

- the GameCube SDK headers the renderer reads: `include/dolphin/types.h`, `gx.h`, `vi.h` and `gx/*.h`;
- `include/aurora/math.hpp`, `texture.hpp`, most of `gfx.hpp` / `gfx.h`; `lib/internal.hpp`; `lib/gx/gx_fmt.hpp`,
  most of `lib/gx/gx.hpp`, `fifo.hpp`, `command_processor.hpp`;
- in `lib/gfx`: the texture packs (`texture_replacement.*`), the texel decoders (`texture_convert.*`, `texture_format.cpp`,
  `tex_*_conv.hpp`), `dds_io.*`, `png_io.*`, `render_worker.*`, `lru_cache.hpp`, `resource_cache.*`, `frame_packet.hpp`,
  `texture.hpp`, `hash.hpp`, `types.hpp`, `encoding.hpp`, `resources.hpp`, `pipeline_cache.hpp`, `clear.hpp`;
- `lib/dolphin/gx/GXTexture.cpp`, `gx.hpp`; `lib/dolphin/vi/*`;
- the build's `graphics/aurora/CMakeLists.txt`, `extern/CMakeLists.txt` and most of `cmake/`; `.clang-format`.

Files that keep a smaller share of Aurora's lines: `lib/gfx/recording.*`, `frame.cpp`, `texture.cpp`, `lib/gx/texture.*`,
`pipeline.hpp`, `include/dolphin/gx/GXAurora.h`, `lib/window.cpp` and a few others. Everything else is ours
(`lib/fzr`, `lib/vk`, `lib/screen`, `lib/core`, `backends/aurora`, most of `lib/gx`, the tests).

The libraries the build fetches and links (Abseil, xxHash, {fmt}, zlib-ng, libpng, FreeType, SDL3, glslang,
Vulkan-Headers, Vulkan Memory Allocator) and their notices: `THIRD-PARTY-NOTICES.md` at the repository's root.
