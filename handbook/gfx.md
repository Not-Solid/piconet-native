# Graphics: the native GX device, Aurora, high refresh

As of native/dev fdd3e990 and aurora/live 60b63e9 (2026-11-16; high-refresh timing as of Aurora 4e1daee; object slots as of native/objslots, 2026-11-17). Current truth only; the dated history is
`port/native/gfx/README.md`. Edit this file in place when the code changes.

**THE GX PATH IS DELETED (R1 part B, nogxC2, 2026-11-23; native/nogxC2 from 5bc83dd).** The renderer draws by fzr alone,
from the records, and nothing else is built:
- Aurora's GX decode and draw units are gone: `lib/gx` command_processor, regs, fifo's decode, dl, gx.cpp, shader_info,
  shader, pipeline, attr_fmt and the census gx_reads (B2); every `#if !defined(AURORA_GX_STATE_GONE)` half in lib/fzr, lib/gx,
  lib/gfx and lib/dolphin/gx, and the GONE define itself (B1-B3); the GX tests and the sweep's GX reference (B4).
- THE TYPED FRAME LIST is the only transport (B2p): `aurora_present_list_alloc` / `_put`; `aurora_present_write`, the
  32 KiB feed and `aurora_backend_gx_write_burst` are gone. Traces (aurora-trace.dll) record each list entry's original
  bytes as their `B` records, so the trace format and every trace recorded before are unchanged.
- The host (B5): `gfx_dev.c` passes no GX draw byte to Aurora wherever Aurora is on (`gfx: no GX draw passed: ...` at exit;
  a run with no Aurora keeps its `--stream` file as before); the original game takes the same parts as every mode;
  the preparing walk is never made (`APP_PREPGFX=1` still walks).
- The switches (B6): F's set is the product. The ~40 cut-out switches (`AURORA_FZR_GEN`, `_MENU`, `_HUD_IMM`, `_REC_*`,
  `_SLOAD_*`, `_LIST_*`, `_TEX_*`, `_COPY_REC`, `AURORA_REDRAW_SERIAL`, ..., and step F's assertion) are read by nothing; a
  start file passes none. Every fzr part is always on, in every mode, the original game's too (`kDefaultParts`, 0x3FF;
  the part mask switch is gone, render1-vk76); `AURORA_FZR_GEOM=check` stays an instrument.
- Paragraphs below that say a draw is "settled by the GX path", "given back to the GX path" or name `command_processor.cpp`,
  `regs.cpp`, `gx.cpp` or a switch's `=0` are HISTORY: the code they name is gone. What still holds of the GX state is
  `g_gxState`'s fields read by the record writers and the copy executor (handbacks/nogxC2.md lists every read left).

## What it is

The game's own drawing code (the decomp, through the generator) runs natively over the race's arena. It writes
the console's GX command stream into a modelled write-gather pipe. `port/native/gfx` plays the console's
hardware for that stream and hands it to Aurora (aurora-present), whose fzr renderer draws it on the GPU from the
records the host writes beside it (the GX decode is deleted: above).
Nothing here re-implements the drawing: the stream is the game's. Why this way: equal pictures to the recomp
come for free, since both feed the same Aurora.

## Files

| File | What it holds |
|---|---|
| `port/native/gfx/gfx.h` | The whole interface: config, frame halves, hooks, high-refresh requests, layers, host data, settings |
| `gfx.c` | `gfx_init` (device pages, FIFO registers, Aurora's start), `gfx_init_background`, presentation-task walk (gfxrun only), `gfx_take_picture`, `gfx_get_counts`, `gfx_shutdown` |
| `gfx_frame.c` | The frame halves as the decomp has them (`gfx_frame_begin`, `gfx_draw_frame`: gfxrun only), and the hooks the native program calls: `gfx_run_view_hook`, `gfx_run_overlay_hook`, `gfx_run_frame_layers`, `gfx_draw_mark`, `gfx_draw_ident`, `gfx_cover`, `gfx_draws_blocking` (a one-time drawing's draws wait for their pipelines), `gfx_fifo_catch_up`, `gfx_hud_layer_begin/_end`, motion-blur switches |
| `gfx_dev.c` | The devices: CP/PE/VI/PI/MI pages, write-gather pipe, CPU FIFO, the GPU-side command reader, display lists, the list cache, texture writes, worker textures, layers, next-race textures, host drawing data |
| `gfx_stream.c` | The stream's sinks: Aurora, or a test file (`gfx_stream_open`, records `B` bytes / `M` marks) |
| `gfx_aurora.c` | aurora-present loaded at run time (`gfx_aurora_start`), the frame hand-over (`gfx_aurora_frame`), waits (`gfx_aurora_wait_drawn`, `gfx_aurora_behind`), the retire queue (`gfx_fence`, `gfx_retire`), high-refresh sends (`gfx_redraw_send`, `_host`, `_layer_send`), settings, preparation and pipeline build |
| `gfx_sdk.c` | SDK pieces the drawing reaches with a plain native meaning (`OSGetTime`, interrupts, `OSPanic`) and weak stand-ins |
| `gfx_asm.c` | Asm-only drawing functions in C from their assembly (`WriteLightObjPS`, `fn_80078538`, `fn_80078884`, ...). The model for any asm-only function |
| `gfx_fzr_world.c`, `gfx_fzr_world.h` | The held course's game side: the piece, the per-route STATE templates, the held view and sort records ("The held course") |
| `gfx_internal.h`, `portable_devices.h` | Internal calls; routes every device store of the tree through `vsim_*` |
| `gfx-sites.tsv` | 60 site rows for units only the presentation closure has (GXLoadTexObj, HUD-span switches on fn_1_D27B8, fn_1_15C36C, fn_1_C6F8C, fn_1_4FD64, ...) |
| `gen_tree.sh`, `build.sh` | The renderer-only tree and the test program `gfxrun` (the native program's build is `port/native/build-fast.sh` / `app/build-win.sh`, which compile `GFX_SRC` too) |
| `tools/gfxrun.c` | A race drawn from a snapshot, a frame at a time |
| `tools/gxstream.py`, `piccmp.py`, `ramcmp.py` | Stream extraction from a recomp dump, picture compare, memory-difference sort |

Outside this folder: `port/core/src/runahead.cpp` (the high-refresh plan, linked core), `port/native/app/app_core.cpp`
(`Redraw`, `StartRunAhead`: the bridge to gfx), `port/native/app/app-sites.tsv` (rows that call the hooks from
the game's frame), `port/native/sim/sim_rules_picture.c` and `sim_rules_ident.c` (draw marks and identities from
the game's own draw sites; rows from `port/image/sites_marks.py`), `port/native/menu/menu_gx.c` (our own GX drawing
and captures; see handbook/menu.md).

## The frame

In the native program the game's own `_prolog` loop and `fn_1_37AA8` run (generated from the decomp). Rows in
`app-sites.tsv` add our calls at fixed places:

- `fn_1_37AA8` draw-half start: `app_present_draw` (may skip the frame's drawing), `app_core_hfr_site` (the
  high-refresh plan), then `gfx_run_frame_layers` (other races' frames sent before the shown race's draws).
- Around each viewport's `fn_1_5948`: `gfx_run_view_hook(i, GFX_VIEW_BEFORE)`, then `(i, 0)`; after `fn_1_627C`:
  `(i, 1)`. The menu's camera rewrites the camera record before and puts it back after.
- `_prolog` after `fn_1_9E1D0` (depth peeks): `app_present_depth`, then `gfx_run_overlay_hook` (the menu draws
  into the same picture). The copy to the display is the next frame's start (`fn_8006FD1C`).

`gfx_frame_begin` / `gfx_draw_frame` (`gfx_frame.c` `begin_body`, `draw_body`) are the same frame written out by
hand for `tools/gfxrun.c` only. `gfx_run_presentation_tasks` (`gfx.c`) is gfxrun's too.

All gfx calls run on the game thread, on the race's sim stack, in the race's float mode. Races are coroutines of
that one thread (`port/native/sim/sim_inst.h`); per-race device state is `SIM_INST`. Aurora runs its own threads
(decode, presenter, render worker). See handbook/app.md for the program's threads.

## The GX device (`gfx_dev.c`)

- Device pages (CP 0xCC000000, PE 0xCC001000, VI, PI, MI) are committed arena memory; registers hold what is
  written; the GPU-side ones (PI write pointer, CP FIFO pointers, PE status and token) are written back as the
  console's GPU would.
- Write-gather pipe at 0xCC008000 (a read-only page; `portable_devices.h` routes stores to `gfx_wg_put8/16/32`).
  32-byte bursts go to the CPU FIFO in main memory and, linked, to the sinks.
- The GPU side (`gpu_read`, `gfx_gpu_run`) reads commands as the CP does. The pipe takes whole words (`gfx_wg_put16/32`;
  byte by byte only across a burst or with `GFX_DEV_DEBUG`); `gpu_read` copies a whole command at once, keeps each
  vertex format's size by the state's value, and passes the bytes it only passes on as one run (flushed before any
  command with an effect: marks, tokens, lists, Aurora commands, the layer's place). The catch-up
  (`gfx_fifo_catch_up`) reads the FIFO in runs (`gfx_dev_read_ahead_run`); a copy inside a run counts the bursts read as
  a block at a time did. Where a menu frame's reading goes (2026-11-18, Windows): about 1.2 ms, of which the list
  cache's calls 0.3 (their memcmp 0.23: ~1040 calls, 2.6 MB a frame; 46 of 4.3 M calls ever changed). Draw-done (BP 0x45) and tokens
  (BP 0x47/0x48) are answered at once by the SDK's own handlers. A copy to the display (BP 0x52, XFB bit) ends a
  frame and hands it to Aurora (`gfx_aurora_frame`).
- EFB peeks (0xC8000000 window) are plain memory and read 0. Course 14's lens flare peeks Z.
- **Display lists**: a called list (`GX_CMD_CALL_DL`) is read at its call, as the CP does, and its commands go to
  the sinks in place of the call. Why: Aurora decodes later, after the game may have rewritten the list.
  `GFX_DL_INLINE=0` passes calls through (old way, checks only).
- **No list is drawn** (render1-vk111): the list cache (`GFX_DL_CACHE`, `GFX_DL_KEEP`, `GFX_DL_SKIP`) went; a called list is
  walked at its call for the words the CPU waits on (draw-done, tokens, copies, nested calls) and counted (`gfx: display lists:
  N calls walked, none drawn`), and its bytes never reach Aurora. What it drew (the course cards' track maps) is not drawn.
- **fzr: our own renderer, part by part** (Aurora `lib/fzr/fzr.hpp`, the contract; `gfx/gfx_fzr.c`; native-render STUDY.md):
  a part (course, effects, burners, machines, HUD, menu, shadows) reads the game's decisions at its draw sites and puts
  packets in the stream with `gfx_fzr_put(part, op, bytes)` at the game's own drawing of it; Aurora's part draws them
  (retained meshes under the game's material, or its own pipelines) and leaves out the GX draws it took over.
  A bit a part; every part is always on, `--original-game` too (Aurora fzr.hpp `kDefaultParts` = 0x3FF, no switch). The
  probe (bit 15, outside that set): each draw mark
  told again as a packet and checked where it lands (`[fzr] probe` line with `AURORA_PART_STATS`). A part sets itself up
  in `part_NAME_init` (listed in fzr.cpp `init_parts`), may retain more kinds' lists (`Hooks::retainKinds`) and may take
  whole GX draws of its kinds (`claimKinds`, `gxDraw`, `flush`: each settled by the GX path, its GPU draw handed over).
- **fzr's checks and marks** (fzr2 P1). A part's picture is judged by `app/tools/piccheck.py OLD NEW` (the part's bit off
  vs on, same frames: per pixel the difference after a 1-px edge slip both ways, beyond 8/255 counted; a frame fails past
  0.5% beyond or a 16x16 tile over 12.5%; heat maps; exit 0/1/2; HDR captures checked below and above white) and shown to
  the owner by `app/tools/sidebyside.sh` (old | part at 2560x1440 on a throwaway copy of the owner's data, race, menu,
  Garage and with `--classic` a Classic walk; one game a call, the script taking native-render's fzr2/slot.sh itself: never
  call it under slot.sh, it stops): each file's header says how. Its Piconet games are wincheck `--exact` WITH the sums:
  without them (its first version) a copy's shot was at times one field off under the owner's 240 Hz setting, old vs old
  too; with them old vs old is pixel-equal at the shots (Loop Cross race; the menu but for the owner's FPS counter and a few
  single pixels at 1/255). The sums themselves differ between two runs on the owner's data (295 of 691 equal, shots equal:
  not a proof there). Classic: `--classic-exact` (the blocking capture put Classic's pairs a moment apart).
  Draw-mark kind 14 SCREEN (sim_rules_picture.c `TAG_SCREEN`, rows in rule-sites-picture.tsv; bits 0-7 which; 13 is
  the 2D queue's QUEUE2D): the original game's own screens: 1 the menus' backdrop fn_1_133E04, 2 a select screen's
  picture (`sim_rule_mark_picture` around fn_1_8D3F8's and fn_1_8D210's clear quad, content callback and flush: Time
  Attack's course preview and the like), 3 the draw task fn_1_132488 (between races, the race intro's screen), 4 the
  draw task fn_1_13C1A0 (the race's load plate), 5 a picture's content while the game's mode is Customize (Classic's
  Garage room, the shop's and the emblem editor's pictures), 6 the movie module's frame fn_5_2E00. Inside a shadow's
  mark the picture's mark stands (Story's shadow volumes, phys.c fn_1_E8938). Aurora treats 14 as no mark.
  Machines and pilots drawn outside CarDisp (`sim_rule_mark_menu_body` / `_end` around the game's own model draws of a
  car: fn_1_870BC the body, fn_1_14E2DC a parts machine's pieces, fn_1_9250C and fn_1_92530 a pilot's model): under a
  SCREEN mark they are BODY with no machine (bits 0-7 0, as the Time Attack ghost's), so the machines part claims them
  by kind and SCREEN stays the scene part's; a pilot under no mark too; under any other mark nothing changes, nor for a
  machine under no mark; inside the host's own drawing (Piconet's
  Garage: menu_garage.c calls the same draws) the host's VIEW mark is told with bit 16 set (`MARK_HOST_MACHINE`, tag |
  0x10000) for the span and the host's mark again after it: kind 3 and its bits 0-7 stand, so the pictures between
  read the same. The countdown's starter (StarterDisp fn_1_1050D0) is SCENERY by `kinds_by_task` (a piece with a slot
  OBJECT, its depth box HELPER). The cup's ceremony (winning.rel) and the winner's interview (interview.rel) run the
  race's draw tasks from managers of their own (`mark_draw_manager`: winning's .bss +0x10 / +0x28, interview's +0x18):
  the task marks hold there too (the podium and the studio are COURSE by BackGroundDisp), a task the table does not
  name is SCENERY there, the pilots' task fn_1_92530 BODY. The boot logos' packets (title.rel fn_8_EC4) are HUD.
  Classic GP walk (lockstep): machine select 7698 GX draws BODY, 180 SCREEN (the backdrop, the pictures' clear
  quads), none unmarked; the race's start none unmarked (330 before). `APP_ORIG_GP_RACE=N` (app_original.c,
  tests only): race N of the cup follows race 1 (6: race 1 is the last), so the ceremony and interview fit one test run. In
  Classic, wincheck's picture sums differ between two runs of the SAME program (the title's demo and the race): compare
  shots there, not sums.
- **Order-free draws** (`AURORA_PART_STATS`: `order` and `alpha 1 proven ... draw build` per kind): a blended draw
  writing depth counts as order-free only when its TEV alpha is exactly 1 for every texel and vertex it can see (the
  textures' alpha as converted, the registers, konst, the channels; an interpolated vertex alpha never counts). Loop
  Cross: 178 of the course's 321 GPU draws a frame, Big Blue 498 of 565. Sorting them by material (the course part,
  `AURORA_SORT_KINDS`) is NOT the same picture (depth ties in the far course, 14-19 pixels a picture one step apart)
  and gains little (Big Blue: render worker -0.2 ms a picture): a switch, off.
- **Texture bind groups remembered** (Aurora gx.cpp `build_bind_groups`, on; `AURORA_BIND_MEMO=0` off, `=ab` a test that
  times it on and off in alternate frames): a draw's texture group found by its sampled views and sampler values instead of
  hashing the whole descriptor and looking each sampler up; the same group, touched once a frame. About 0.4 us less a GX
  draw's group (Loop Cross: -0.16 ms of stream decode a frame); same pictures (--exact, three courses).
- **fzr parts' pictures between** (Aurora fzr.hpp Hooks `takeHeld`, `heldBlocks`, `picture`; `PictureView`): a part that
  draws with uniform blocks of its own keeps what a true frame drew (taken at the frame's end beside the GX path's notes)
  and corrects its blocks for each picture between with the same camera and machine corrections redraw.cpp applies to
  the GX path's; nothing changes while no part sets them.
- **fzr core: batches and slots** (Aurora `lib/fzr/batch.hpp`; native-render fzr2/INTERFACE.md). GONE (render1-vk92, the
  sweep after stage 1's cut: no part made a batch or reserved slots or data since the engines went; batch_make / set / draw /
  view, the slots' and data's reserve and their counters deleted; the models draw from the render worker's room, batch.hpp
  worker_put). What it was: a part's draws as a
  batch (items: its pipeline, bind groups, a retained mesh, a range of slots as instances) recorded once into a render
  bundle and kept across true frames while the draw set stays the same; `batch_draw` puts it at its place in the stream
  (a custom draw, so the held frame's replay executes the same bundle in every picture between; where it sits among GX
  draws that run as one bundle, its items are recorded into that run instead, so it does not split it:
  `AURORA_FZR_CORE_INLINE=0` not). Batch draws one right after another cost a Draw each: recorded into a run a later
  one sets only what differs from the one before it; drawn directly they go in one ExecuteBundles and nothing is set
  again on the pass after them. A batch draw between two GX draws pays the two changes of pipeline layout (GX's, the
  part's, GX's again: ~2-3 GX draws' worth), so alternations with the GX path are what to count, not batch draws.
  `AURORA_BATCH_DRAW_PATH=0` the path as it was (bits: 1 the GX path's two shared groups set only before a draw that
  needs them, 2 the lean direct batch draw, 4 batch draws in a row share their bindings). Per-frame values live in
  slots (a storage buffer at a fixed place: model-view in the true view, a motion class, the part's own values) and data
  ranges, uploaded once a true frame before its submit; a picture between writes only the corrections table (a mat4 a
  motion class, from the same Picture redraw.cpp corrects the GX path's draws with). Nothing runs until a part makes a
  batch. Part bits: Scene 7, Copies 8, Geom 9 (`AURORA_FZR_GEOM` set and not 0 turns it on), Core 14 (the probe, outside the parts on).
  `AURORA_FZR_CORE_PROBE=ITEMS,INSTANCES[,SPLITS]` (a test, with the Core bit) a probe batch of triangles of no area
  before the first course draw (at SPLITS course draws in a row), `=vis` 8 magenta markers on the road (drawn over it); `[fzr-core]` line with AURORA_PART_STATS.
  A part still on custom draws (not batches) may give its draw type a bundle callback (gfx.hpp `DrawTypeDescriptor::bundle`,
  `bundleConstant`): its draw is then recorded once into the GX bundle run it sits in (or a bundle of its own) as the true
  frame's pass is encoded, and the pictures between replay it with nothing encoded again. Measured: it saves the callback's
  encoding only (~2.3 us a custom draw a picture between); the draw's recording into Direct3D 12 at the submit is paid in a
  bundle as outside one, so the picture between did not move for the sprites' ~21 draws: not a lever.
  `AURORA_KEEP_RUNS=1` (off by default until a paced film pair proves it): a GX bundle run equal, command for command, to a
  run of the true frame before keeps that frame's bundle: the building of a true frame's bundles -0.10 to -0.15 ms (of
  0.37-0.70), nothing in a picture between. The rule both tests confirm: a picture between pays per COMMAND that Dawn records
  (a Draw with its own pipeline and groups 0.8-1.4 us, one that changes nothing ~0.14 us, an instance ~nothing), so only
  fewer Draws, fewer state sets, fewer passes and tasks make it cheaper.
  A claimed kind in `Hooks::unsettledKinds` is handed to its part before the GX settle; taking it there leaves every other
  draw as taking it after the settle does (probe: `AURORA_FZR_CORE_PROBE_TAKE=1` with `_UNSETTLED=K` against `_CLAIM=K`,
  equal pictures; the course's settle is ~0.95 ms of stream decode a frame on Loop Cross).
  `AURORA_REDRAW_APART_ROT=1` (off by default: it changes the shipped motion blur): the true frame's motion picks a same-key
  draw's "before" by translation, then rotation (two halves of one object at one place: Multiplex's smear).
  Under `AURORA_TEST_LOCKSTEP=1` a slot's before is the frame before's slot uncorrected, as the GX path's.
  Two opt-in hooks no part sets yet (fzr.hpp): `Hooks::observeGivenBack` (an unsettled claimed draw the part gave back is
  shown to its `observe` once settled) and `Hooks::claimBits16Kinds` / `claimBits16Mask` / `claimBits16Value` (a kind claimed
  only for draws whose tag's bits 16-23 match, `fzr::claimer_tag`: the Garage's machine models under the host's VIEW mark).
  Where a picture between's CPU goes (Loop Cross 30 machines, 240, the owner's settings; a GX draw in a bundle run costs
  1.2-1.4 us a picture; Dawn records the picture into Direct3D 12 at the submit, half the picture's CPU): fzr2/INTERFACE.md
  "Measured, batch 3".
  An item's GX destination alpha (`BatchItem::dstAlpha`): the core sets the blend constant on the pass before each run of
  items of one constant (a bundle cannot); a batch of one constant joins a GX bundle run like a GX draw of it, one of
  several is drawn directly. `batch_visible` (a count below an item's instances) records nothing again: the core sets the
  slots' hidden flag (`kSlotHidden`; the prelude's `fzr_clip` puts them outside the picture) as it uploads them.
  Layer passes (`gfx::begin_layer_pass` / `end_layer_pass`, recording.cpp:
  the HDR 2D layer's target): a pass into an RGBA16F target of the EFB's size and samples while the EFB's pass is set aside
  (no resolve, no break), cleared at the frame's first, replayed in pictures between; `gfx::layer_target` gives the
  composite its texture. Offscreen targets take a sample count (`gfx::begin_offscreen(w, h, samples)`, resolved at each
  pass end); a copy of the depth inside one binds the depth aspect alone, as the EFB's pass does (recording.cpp
  `OffscreenCacheEntry::depthRead`, `AURORA_GFX_OFFSCREEN_DEPTH_READ`: a view of depth and stencil is refused). Probe tests: `AURORA_FZR_CORE_PROBE_ALPHA=1|2` (items with blend constants), `_VISIBLE=N`, `_LAYER=1`; with
  `_ALPHA=1` and with `_LAYER=1` the pictures are the base's (Loop Cross `--exact` 2560x1440, 791 of 791 sums); `=vis`
  with `_VISIBLE=4` shows 4 of its 8 markers in odd frames, in their pictures between too.
  The texture pool (`lib/fzr/pool.hpp`): `pool::layer` gives a static texture (new_static_texture_2d's, which now carry
  CopySrc) a class (format, GX format, size, mips) and a layer of that class's 2D array, READY IN THE FRAME THAT FIRST ASKS:
  the frame's new layers go into a command buffer of the pool's own, submitted in the frame's end item before the frame's
  own (from the frame's staging upload when the texture was made in that frame, else from the texture), and a class made
  bigger is made at once on the render worker (its queue is in order, so before the pass holding the draw is encoded).
  `pool::view` is the array's view with the GX swizzle: the true frame's (LIVE), or inside a picture between the one as of
  the last submitted true frame (SHOWN: a picture between of the held frame is submitted before the frame being encoded);
  holders re-make on `version` / `made_stamp`. Kept while asked, let go 240 stream frames after its last ask. A class's
  arrays start small: 1 layer, doubled as layers are asked (1, 2, 4, ...), so an array is at most twice its textures
  (`AURORA_FZR_POOL_FIRST=N`, a test: the first array's layers; 8 = the start before 2026-11-22). The owner's data, Loop
  Cross, the generated route: 26.9 MiB of arrays, 40.1 MiB with the pack pooled (with an 8-layer start: 66.8 / 104.7).
  `AURORA_FZR_POOL_LATE=1` (a test): the old timing (an empty Ref in the first frame, the copy at the end of the frame's
  encoder: Classic's machine select gave back `texture 32.6` a frame in its first window; now 0.0 in every window).
  The pack pooled (always, since 2026-11-22, the session coordinator: "it is generic"): texture-pack replacements pooled too, classes by their own size
  and format (the stats line `[fzr-pool]` gives the arrays' MiB against the pooled sources' own). On the owner's data
  (HD textures, Loop Cross, warm in-run A/B window 601-1200) it takes the texture groups set a frame from 245.2 to 8.3
  (course 180.9 -> 6.3, machines 63.3 -> 1.0) and the draws with their own texture group to 0; pictures within 1/255. Test: `AURORA_FZR_CORE_PROBE_POOL=1` (every GX draw's stage 0
  texture asked) with `AURORA_FZR_CORE_POOL_CHECK=N` (N copies read back against their sources): 176 of 176 equal and
  the pictures the base's (791 of 791). `AURORA_GPU_WIDE_BINDINGS=1` asks the adapter's sampled textures and samplers
  per shader stage (binding arrays; else 16).
  The texture table (`lib/fzr/table.hpp`; INTERFACE.md section 9, "Bind-once"): the pool's class arrays in ONE bind group
  a batch binds once, so a draw names each map in its own record (`table::word`: layer, class index, four bits for the
  part's sampler place) and its item sets no texture state (`BatchItem::table`, `tableGroup`, `cls`). Array form (with
  `AURORA_GPU_WIDE_BINDINGS=1` and room on the adapter: 48 classes a table here): one binding array of texture arrays,
  one layout entry with bindingArraySize, the group's entries at binding + i. Classes form (the fallback): a group a class triple, set where it differs in the game's order. The table holds no sampler (a part's own group; `table::sampler` / `sampler_set` are a fixed set of 16 for a
  part that fits it). The core sets a pipeline, a group, the table or a buffer only where it differs from the item
  before; the stats line `[fzr-core] a picture between, the batch bundles executed` counts items, state-less items and
  each kind of set. What a Draw pays in a picture between (measured, Loop Cross): nothing set 0.14 us, a group ~0.03 us,
  a pipeline inside one pipeline layout ~0.2 us, a pipeline with another layout ~0.52 us (a GX draw 0.65-0.84 us): every
  material shares one pipeline layout. A batch draw (any custom draw) drawn directly costs ~4.6 us by itself (the pass
  encoder's custom-draw path: a part wants few batch draws, long ones). Test: `AURORA_FZR_CORE_PROBE_TABLE=a|t` (the course's draws mirrored as probe
  items with their own groups / through the table; `_SHOW=1` a grid of their textures, `_REPEAT=R`, `_PIPES=N`,
  `_LAYOUTS=1`): the grid's pictures are equal drawn with own groups, through the Array form and through the Classes form
  (791 of 791 each), and with no part using the table the pictures are the base's (791 of 791). Unverified on AMD.
  `Hooks::unsettledKinds`: a claimed kind's draw handed to its part before the GX settle (no pipeline find, bind groups
  or uniform block; `GxDraw::unsettled`), settled as a GX draw only when given back; test
  `AURORA_FZR_CORE_PROBE_UNSETTLED=K` (kind K's draws all given back: the base's pictures, 791 of 791);
  `fzr::gx_vertex_buffer` / `gx_index_buffer` give such a part the GX path's buffers without a custom draw.
- **Retained lists' pipelines remembered** (Aurora command_processor.cpp `mat`, on by default since 2026-11-19, `AURORA_MAT_MEMO=0` off; the start
  check runs it as `=check` and fails on any hit that differs;
  `=check` makes every hit again and counts differences (a line every 600 stream frames: hits checked, how many differ), `=ab` times it on and off in alternate frames): a retained list's
  settled pipeline (config, shader info, cache key) is kept with a hash of the pipeline registers at its call
  (`GXState::pipeRegHash`, regs.cpp: each BP/CP/XF register the register tables mark DirtyPipeline is an XOR term, changed
  at each write) plus the polygon offsets, format, primitive, target layout, drawsBlocking and per-pixel lighting; the
  list's next call with the same key skips making it again. Loop Cross: 1.94 -> 0.97 us a call (~0.3 ms of stream decode
  a frame); Big Blue 1.50 -> 0.76. Never with the rays, soft cards, the neutral look or the look shadow.
- **fzr machines** (Aurora `lib/fzr/part_machines.cpp`, always on; ~/projects/fzr-machines/README.md):
  step 1 keeps the machines' geometry on the GPU: the lists CarDisp calls under the body mark are retained as the course's
  (one GPU draw each under the call's own GX state; same pictures). Step 2a: `gfx/gfx_fzr_machines.c` puts each drawn
  machine's slot packet in the stream at CarDisp's entry and end (`sim_fzr_body`, sim_rules_picture.c's mark_body and its
  end: slot, detail level, machine id, colour variant, car flags, world and view matrices, part matrices); Aurora keeps a
  slot a machine a layer. `AURORA_FZR_MACHINES_CHECK=1` (a test) compares every body draw's matrix with its slot's
  (`[fzr] machines` line with `AURORA_PART_STATS`). Step 2b: every model the machine's drawing draws is told too (rule
  sites `model_draw` at the model draws fn_80077F8C/fn_800780A4/fn_80077E7C -> `sim_fzr_model`: the model, mtxA and a
  stitched pilot's palette), and a fading machine's model DrawOrdSys draws later (mark_deferred -> `sim_fzr_body` 2/3);
  the check then matches every draw of a span (`=2` tells the first not matched). (The host file is `gfx_*.c`:
  fastbuild's signature pass globs `gfx/gfx*.c`.)
  Step 3 (fzr2, ~/projects/fzr2-machines/README.md; looks-the-same bar): with the part on, the body kind's GX draws are
  claimed (the GX path still settles each: block, textures, notes) and drawn by the part as ONE custom draw a run (until
  anything else enters the pass) with one GPU Draw a group of the same GX pipeline, texture group and destination alpha:
  the GX shader edited to find each vertex's draw in a table (vertex pulling: indices read from the index buffer as
  storage) and to read its uniform values from its GX block in place (the uniform buffer as storage, the shader's own
  struct laid out by WGSL's rules), so pictures between and the motion blur move it as before with no hook of the part's. See-through draws keep the game's order; only draws proven alpha 1 (order class 0) are
  grouped across others. `AURORA_FZR_MACHINES_DRAW=0` step 2 only, `=keep` consecutive groups only;
  `AURORA_FZR_MACHINES_DUMP=FILE` each pipeline's WGSL; `AURORA_FZR_MACHINES_BATCH=1` (a test) a run as the core's batch
  (recorded into the held frame's GX bundle runs), each item with its group's destination alpha (`BatchItem::dstAlpha`);
  Loop Cross pictures == the custom draw's (789/791 sums), `=2` the old cost test (no destination alpha).
  `AURORA_FZR_MACHINES_SCREEN=1` (a test; P5 owns the SCREEN kind): kind 14 claimed too, its which-2 draws (a select
  screen's models: Classic's machine select) drawn as the bodies, the kind's others given back (unmerged).
  Loop Cross, 30 machines: ~240 GX draws a frame -> ~194 GPU Draws (a run holds ~152 distinct pipeline + texture groups but
  only ~27 pipelines: machines of one model already share a Draw a group; textures across models keep the count up); the
  menu's demo race ~381 -> ~343. `AURORA_FZR_MACHINES_POOL=1` (a test) draws through the core's texture pool (`fzr/pool.hpp`:
  static textures in 2D arrays by class, a layer a draw in the part's table, groups by each map's class and sampler):
  pictures pass, ~194 -> ~144 Draws (the machines' ~250 textures are ~58 classes). `=2` (with `AURORA_GPU_WIDE_BINDINGS=1`,
  the core's device-limits switch) one WGSL binding array of the class arrays (this Dawn: textures only, no sampler
  arrays; 40 at binding 16; samplers stay one a map): groups by pipeline and sampler set: Loop Cross ~194 -> ~116 Draws,
  pictures pass on this NVIDIA (the array index varies inside a Draw: AMD unverified); `=3` the same with the index
  uniform in a Draw (a check). In-run A/B (paced 240,
  loaded PC, +-0.1 ms noise): race window within noise with the custom draw and with batches (a picture between -0.00,
  true frame +0.03; on the final head -0.01 / -0.04); `=2` costs the render worker a picture between +0.06..+0.14 ms in
  4 runs (true frame -0.04..+0.01, GPU -0.03..-0.07): fewer Draws do not pay here, so the pools stay off; menu demo: custom draw true frame -0.3..-0.9 ms, a picture between -0.0..-0.1; batches a picture
  between -0.06..-0.12, true frame p50 +0.15. Owner data (a throwaway copy of their whole data, MSAA 4, HDR, HD textures,
  their machine and emblem in the menu's demo race): race, menu and Garage pictures pass the check (2560x1440 and the
  default size); the menu's demo race with their settings is not repeatable run to run (one frame of each pair, even old
  vs old, is another moment). Classic (the machines part, `AURORA_FZR_MACHINES_SCREEN=1`, GP walk): machine select
  pixel-equal to the GX path, 6,875 of 7,337 GX draws taken -> 829 Draws, but 1,400 GPU draws in all vs the GX path's
  1,122 (its other SCREEN draws unmerged, pipelines still being made): not a gain until the mark and the texture pool.
  The Garage's machines (the host's VIEW mark with bit 16, `sim_rules_picture.c`
  `mark_menu_body`) go through the model engine with bit 3 (step 4, below).
  Step 4 (fzr batch 3, ~/projects/fzr2-machines/README.md; the part's way with bit 3 since its checks passed; bit 3 is
  always on; `AURORA_FZR_MACHINES_ENGINE=0` is step 3, `=2` step 3 for the give-backs with
  `AURORA_FZR_MACHINES_UNSETTLED=0`; `AURORA_FZR_MACHINES_SCREEN=1` works with `=0` only): bit 3 draws the body kind through the ONE model engine (Aurora `lib/fzr/models.hpp`, the course's:
  our materials from the GMA records, the core's batches): `sim_rule_mesh_draw` tells each mesh drawn under the BODY mark
  (`sim_fzr_body_mesh` -> `gfx_fzr_machines.c` op 6 MESH, the course's op MESH), each draw goes to `models::take` with its
  machine's motion class (`fzr::machine_class` of the mark's machine) and an exact instance key (machine and layer);
  what the engine gives back goes to the GX path. The body kind is claimed before the GX settle (`Hooks::unsettledKinds`;
  `AURORA_FZR_MACHINES_UNSETTLED=0` after it). `AURORA_FZR_MACHINES_WHY=1` (a test) counts the give-backs
  by the mesh's reason. Loop Cross (default data, 12.9 machines drawn): 190.3 body draws a frame; with batch 4c's engine
  alone 161.0 drawn by the engine in 2.6 batches (given back: stitched pilots 29.2), with the pilots part alone 176.6 in
  6.0 batches (given back: a world specular layer beside two more layers 13.2); both together (int-7, the machines part): 189.7 drawn in 1.2 batches, given back 0.0 refused, 0.4 texture, 0.1 compiling.
  A material holds FOUR textures (fzr batch 4c: plain + reflection + a world specular layer, which is two: the highlight
  ramp, then the layer's texture; `material::kLayers`, the table's `kMaps`, `BatchItem::cls[4]`, the record's fourth word
  and sampler place; still one pipeline layout). The stitched pilots (model attribute 4: each vertex carries a matrix index,
  GX_PNMTX0..9) are drawn by the engine (28.7 a frame): an instance's ten
  bones sit in a range of the engine's own in the part's data (`models.cpp` "PILOTS": each bone's matrix relative to the
  slot's own, the same of the true frame before by the slot's key, its normal matrix; the range doubles at a frame's end
  when a frame's stitched draws found no room), its place in the spare w of the instance record's first vec4; the batch
  vertex stage (`material.cpp`) picks the vertex's bone, so the core's camera, class corrections and pictures between
  apply as to a rigid body, and the motion vector takes the bone of the frame before. No per-draw state, layout or bind
  group of its own. A skinned model (attribute 8) stays the GX path's. World specular layers are drawn. The reflection's dual-transform
  texgen (16.5) and the flash's extra TEV stage (8.8) are drawn (both given back, the old way:
  102.2 drawn in 20.5 batches). The machines part alone tells its body meshes itself (`sim_rule_mesh_draw` knows `sim_fzr_body_mesh`): Loop Cross and the
  menu's demo race at 2560x1440 with it alone are within the bound in every picture checked (max 1). Classic's machine select
  (the course and machines parts): 643.0 of 911.9 body draws drawn, its picture equal to the old path's.
  The Garage (fzr batch 4b): inside the host's drawing
  `sim_rule_mesh_draw` tells the meshes of each machine span (`menu_body_host`) to `sim_fzr_body_mesh` too; the part claims
  VIEW draws whose tag bits 16-23 are 1 (`Hooks::claimBits16Kinds`; the host's other VIEW draws stay the GX path's), retains
  VIEW's lists, and takes each draw inside a told mesh with the host correction its VIEW sub-kind names (1-8; exact instance
  keys: the n-th machine drawn with that mesh this frame). Draws fixed to the view (sub-kind 0 or 255: the Workshop's builds
  list stills, most of the Showroom grid) are given back: the engine's class 0 is World, and on the owner's data (motion blur
  on) the stills took a false blur. The engine has the class for them since fzr batch 4c (`models::object_slot(e,
  models::kNoMotion)`: class None, held still, never moved by the anchor); the part does not call it yet. A rebuilt model at
  the same addresses (a part or paint changed): the part reads each told Garage mesh's GMA records at its first draw and,
  when they differ from what that address held, the engine forgets its materials (`models::race_memory`) before drawing it.
  `AURORA_FZR_MACHINES_GARAGE=0`: not claimed. Default data, the Garage walk that paints and fits a part: 48-138 Garage
  draws a frame claimed, 0-95 of them fixed to the view, 22-53 drawn; pictures pass (1408 and 2560x1440; a copy of the
  owner's data at 2560x1440: equal but the per-pixel lighting the materials do not do yet). Pictures pass (Loop Cross 1408 and 2560x1440, menu demo: max 1; the
  owner's data at 2560x1440 once the core took a batch slot's true-frame "before" from the held frame under
  `AURORA_TEST_LOCKSTEP`, as the GX path: before, a passing machine's blur differed in lockstep runs with pictures between). In-run A/B (blocks of 60 frames): neutral (race: a true frame
  -0.04..-0.11 ms, a picture between -0.02..+0.03, decode -0.02; menu demo decode -0.59 on a loaded PC): one Draw a mesh
  either way (machines of one model rarely meet), so the engine gains nothing in pictures between until items of one
  pipeline share a Draw (vertex pulling as step 3, textures by the pool) and the give-backs stop splitting its batches.
- **fzr burners and effects: in the build, always on** (~/projects/fzr-burners3/README.md; part bits 2 and 1). Why
  they were long off: with MSAA off they are bit-equal to the GX path in every check below, but
  with MSAA 4 about one pixel a 2560x1440 picture still differs by 1 beyond two parts-off runs' own difference (pixels
  differing from all three parts-off runs over 7 shots: both parts 8-11, burners 5-10, effects 4-7, a parts-off run against
  the other two 1-4; two pixels of one shot repeat in every parts-on run), and their time gain is small (below).
  Proof with MSAA off: `--exact` picture sums equal, both parts on vs off, on Loop Cross, Mute City,
  Big Blue, Sand Ocean Lateral Shift (the most effects) at the default size and 2560x1440, the menu (motion blur on and off),
  the course switch flow, picture in picture, SDR, a texture pack replacing every texture, the owner's data, the 240 film
  (pictures between byte-equal) and `--original-game` (no part, sums equal). With MSAA 4 a run is drawn with the GX path's
  own Draw boundaries (part_burners.cpp `Payload`: one Draw where the GX path makes a GPU draw, its merges inside it, under
  one pipeline and one bind-group set), because the GPU's MSAA result for overlapping blended sprites follows where draws
  begin and end (a dump of the MSAA samples, `AURORA_TEST_PASS_DUMP_RECT`: the GX path's flame pixels' four samples equal
  where one Draw a run kept them apart). MSAA 4 is itself not repeatable (two parts-off runs: 5-8 single pixels by 1 in 7
  shots at 2560x1440, Loop Cross); parts on vs off 6-16 (effects alone 5-12, burners alone 6-15), all by 1; one Draw a run
  (`AURORA_FZR_BURNERS_MERGE=1`, a test) 382-390. The pixels left (effects alone too) stay with `AURORA_FZR_BURNERS_RUN=1`
  (a GX draw a custom draw), `AURORA_FZR_TEST_UBUF_PROJ=1` (the projection from the uniform block) and `AURORA_FZR_TEST_ONE_TEX=1`
  (slot 0's texture alone), and go with `AURORA_FZR_BURNERS=0`: the part's own draw, but not its Draw boundaries, projection
  source or 4-texture sampling (its varyings are flat); untried: an indexed Draw as the GX path's. A scene load's anchor's own burners and effects (gx/sload.hpp `defers`) go
  to the GX path, which keeps them aside. Gain (Loop Cross / menu at 240): ~0.07 ms of stream decode (the burners' own quads,
  never settled) and a pipeline and bind-group set a run instead of a draw (Draw calls as many as the GX path's). Measured
  inside one run (an in-run A/B: the parts on in even stream frames, off in odd ones, each kind's costs
  apart; paced 240, the owner's settings, 3 runs a scene): the render worker -0.05 to -0.07 ms a true frame (Loop Cross 30
  machines, the menu; Sand Ocean -0.015), nothing in a picture between (Sand Ocean +0.02), nothing on the GPU, and no decode
  gain against the GX path drawing the same packets (+0.02-0.04). So a texture-group and uniform-offset change costs at most
  ~0.5 us a true frame and below the noise in a picture between; a Draw with no state change ~0.25 / ~0.18 us
  (one Draw a run in odd frames). Back-to-back pairs spread +-0.3 ms here: the A/B was the measure
  (~/projects/fzr-burners3/README.md, worker 7). (The start check's sprites check, `AURORA_FZR_SPRITES_FAST=check`, went with
  step 3's engine at STEP F, nogx2.)
- **fzr burners** (Aurora `lib/fzr/part_burners.cpp`, part bit 2; no host packets in step 1;
  ~/projects/fzr-burners/README.md): the burner mark's GX draws are claimed (still settled by the GX path: blocks, notes,
  marks; a draw it would merge comes as that merge, `Hooks::gxExtend`) and a run of sprites is drawn under one GX pipeline of
  the GX path's own (its shader reading each sprite's own block and vertices) with the GX path's Draw boundaries (above).
  Loop Cross, 30 machines: ~300 GX draws and packets a frame in ~12 runs of ~218 Draws (the GX path's ~218 GPU draws).
  STEPS 1-3 HERE ARE HISTORY (STEP F, nogx2, the sweep-on-removal rule): their code (the claimed GX draws under the GX path's
  edited pipelines, step 3's kept quads) and switches (`AURORA_FZR_BURNERS=0`, `AURORA_FZR_BURNERS_MERGE`,
  `AURORA_FZR_BURNERS_RUN`, `AURORA_FZR_SPRITES_FAST`, `AURORA_FZR_SPRITES_OWN`) are removed; step 4 below is the engine.
  `[fzr] burners:` / `effects:` lines with `AURORA_PART_STATS`: the kind's GX draws observed and the packets.
  **fzr effects** (part bit 1) is the same engine on the effects' mark: the sprites and one-texture
  particle quads (Loop Cross: ~38 GX draws a frame in ~1 run of ~11.5 Draws); lines and models stay the GX path's. Each fragment
  samples all 4 of a run's textures in uniform flow (a branch on the slot is undefined; explicit gradients differ).
  Step 2a (~/projects/fzr-burners2/README.md): with either part on, rows in the sprite drawers fn_1_9EA94 and fn_1_9E608
  (rule-sites-picture.tsv `fzr_sprite_*`, sim_rules_picture.c `sim_fzr_sprite`/`sim_fzr_quad`, `gfx/gfx_fzr_sprites.c`)
  keep every state call and GXBegin with no vertices (the SDK's state flush stays), leave out the empty triangles and the
  vertex words, and send each quad as the GX draw command the game did not write (op 1 QUAD); Aurora draws it through
  the GX path (`fzr::gx_command`; a claimed kind's empty GXBegin is dropped), so notes and pictures between are the GX
  path's. Same pictures (--exact, three courses). `APP_TEST_FZR_SPRITES=skip` (a cost test: sprites not drawn).
  Step 3 (~/projects/fzr-burners3/README.md): a burner quad that fits its run is drawn by the part itself (no GX settle; its own
  192-byte record, noted to the redraw as a GX draw; `fzr::state_epoch` says when the GX path would merge it);
  (Its `AURORA_FZR_SPRITES_FAST` was removed with it at STEP F.)
  Step 4 (fzr phase 2, ~/projects/fzr2-sprites/README.md; the bar "looks the same"): THE sprite engine, Aurora
  `lib/fzr/sprites.hpp/.cpp` (one engine for every part that draws quads: burners, effects, the 2D; INTERFACE.md "sprites").
  A run's Draw is recorded into the held frame's GX bundle run it sits in (gfx `DrawTypeDescriptor::bundle`; the blend
  constant by `bundleConstant`), so a picture between replays it with nothing encoded again and the GX run is not split
  (as a direct draw each run cost a picture between ~7 us: the 2D's SDR A/B in blocks went from -0.070 to +0.044 ms);
  `AURORA_FZR_SPRITES_BUNDLE=0`: the direct draw (a test). The stats line `[fzr] NAME own:` says where settled()'s time goes.
  With a part on, its host quads are drawn by OUR shader, instanced (6 vertices an instance, a quad an instance, one Draw a
  run), never settled by the GX path and never by a GX pipeline (`sprites::quad`). A blend class is a `fzr::material_key`,
  learned once from the first quad of that key the GX path settles; its pipeline is the GX path's states (blend, depth,
  stencil, targets) with our shader; the GX source is read only to tell the shape: one TEV stage whose colour and alpha are
  sums of K0, C0, C1 and texture 0 (the stage's own formula text over the quad's values), the GX depth fog, the fixed alpha
  and the targets (colour, or colour + the motion blur's motion), else not a class (the GX path's). A quad's record (256
  bytes: K0, projection, size/LOD bias, viewports, AURORA_GBUF block, fog, C0, C1) and vertices are in the frame's buffers
  and noted to the redraw as a GX draw; a quad the GX path would merge (`fzr::state_epoch` unchanged) takes the quad before's
  record and note, so pictures between are corrected as the GX path's (240 film, Loop Cross, MSAA off: 60/60 byte-equal).
  `sprites::settled` draws a claimed GX quad the GX path settled (the 2D's way: its vertices, projection, position matrix and
  motion block read from where the GX path put them); `AURORA_FZR_SPRITES_SETTLED=1` tests that entry on these kinds.
  Particles (fn_1_9F164, ptclput.c list A) and glows (fn_1_9F4B4, list B) are packets too (rule rows `fzr_sprite_*`). The
  effects' line strips (avline.c's AvDraw_, shadowmap fn_1_57A70: rows `fzr_line_*`, `sim_fzr_line`, op 3 LINESTRIP) are
  drawn by the engine too (`sprites::line_strip`: an instance a segment, the GX path's own widening, the vertex colour
  through the class's stage, the course view matrix in the record). The effects' models stay the GX path's.
  `[fzr] burners own:` / `effects own:` lines with `AURORA_PART_STATS`;
  `AURORA_FZR_BURNERS_DUMP=FILE` writes each class's verdict (why not a class).
- **fzr HUD** (Aurora `lib/fzr/part_hud.cpp`, always on): the game's HUD and 2D draws (marks HUD 8, FLAT 10, QUEUE2D 13)
  are the part's, drawn straight from their packets (`fzr/packet_draw.cpp`). The HDR HUD limit that once read this part's
  coverage (`lib/gx/hdr_hud*`: Dawn's known coverage, then Vulkan's snapshot-and-blur guess) is deleted (render1-vk94).
  The game's 2D as one batch (~/projects/fzr2-2d/README.md, the design; fzr2 INVENTORY.md "The game's 2D"): every 2D draw of
  the race HUD and the original menus is a packet of the game's queue, drawn by fn_1_4FD64. With the part on the host marks
  that draw by the part's packets (ops 1 QUEUE_BEGIN with the packets queued, 2 QUEUE_END; rows `2d_flush` in
  sim/rule-sites-2d.tsv, sim/sim_rules_2d.c, gfx/gfx_fzr_hud.c) and pushes the draw mark QUEUE2D (13) inside that span (the
  flat parts' FLAT 10 marks nest in it; part off: no mark, today's stream). The part claims kinds 13 and 10: a GX_QUADS draw of
  the packet format of the plain form (one TEV stage C1 + C0 x texture, SRCALPHA/INVSRCALPHA, one texture) is drawn by the
  sprite engine (`lib/fzr/sprites.hpp` `settled()`: our shader, instanced, each quad's projection and motion block read from
  its own GX block, so pictures between and the motion blur move it as the GX path's draw); the rest (the outline's 5 TEV
  stages, two-texture packets, a quad whose class is still being made) is given back and drawn by the GX path at its place.
  The HDR step's known coverage has every claimed draw: a quad the engine takes by the engine's own run (one Draw of the
  run's instances in the coverage pass, under the class's coverage pipeline: `sprites.hpp` CoverRun; a window bit a quad),
  a draw given back by its own DrawData (`AURORA_FZR_HUD_COVER_RUNS=0`, a test: every draw by its own DrawData, batch 2's
  way): ~16 coverage draws a picture where there were ~86. `AURORA_FZR_HUD_TAKE=0` (a test): claimed,
  all given back; `AURORA_FZR_HUD_CLAIM=0`: the observer only. Lines `[fzr] hud 2d:` and `[fzr] hud own:`. Loop Cross: 80
  quads a frame in 9.6 draws, 6 draws given back; 2560x1440 SDR --exact pictures equal to the part off (691/691).
  `AURORA_FZR_HUD_UNSETTLED=1` (off by default; to be the default once the core has `Hooks::unsettledNotesOwn` and
  `GxDraw::vtx` and the engine makes its own notes with them):
  the queue's kind 13 is claimed BEFORE the GX settle (`Hooks::unsettledKinds`; FLAT 10 stays settled), so the stream thread
  builds no GX draw (pipeline find, uniform block, texture bind group) for a quad the engine draws: `sprites.hpp`
  `unsettled()` reads K0, C0, C1, the projection, the texture (the GX path's own resolve of the one slot when the
  generation has none yet) and the class (by the material key; keys of one GX pipeline share its class) from the GX state.
  What it gives back is settled, drawn by the GX path and shown to the part again (`Hooks::observeGivenBack`: the known
  coverage's record, the engine's teacher). The anchor rule (part_hud.cpp's head comment): the core notes every draw of
  draw_prim for the pictures between with the draw cache's block, taken or not, so a quad is taken only under an
  orthographic projection and after a 2D draw of the same queue span was settled (each span's first plain quad and the
  perspective packets stay settled; "after" is checked by the frame's uniform bytes, so a draw of another mark inside the
  span ends it), and the engine makes no note of its own: a name tag over a machine taken so is not moved with its machine
  in a picture between. Line `[fzr] hud unsettled:`. Loop Cross: 79.1 of 80.1 plain quads a frame taken before the settle,
  7.0 draws settled (6.0 the multi-stage form, 1.0 the anchor); true frames 691/691 and the pictures-between film 30/30
  byte-equal to the settled claim. Measured with the in-run block A/B (HDR race, 2026-11-21): no decode gain over the
  settled claim (paced pair -0.212 against -0.070 ms a frame, `--exact` pair -0.022 against -0.624, inside the windows'
  spreads): the 2D part's stream cost is the engine's own flushes, not the settle.
  `APP_TEST_2D=1` (a measure): every GXBegin of the shown frame counted as the queue's
  packets, other draws inside it, packets drawn at once, other GX of the game's, the host's; by mark and caller (`[2d]`
  lines every `APP_TEST_2D_EVERY` copies; ~/projects/fzr2-2d/tools/2dsum.py makes a table a screen).
- **fzr menu: our own menu** (Aurora `lib/fzr/part_menu.cpp`, Part::Menu, bit 5, off by default; no host packets, no rows;
  ~/projects/fzr4-menu/README.md "The route"; native-render fzr2/INVENTORY.md "Our menu"): port/native/menu draws ONLY with
  the decomp's own GX library (`menu/menu_gx.c`: GXBegin and the write gather, `GXLoadTexObj` + `gfx_host_texture`, `GXCopyTex`
  with host keys), under the host's VIEW mark with bits 16-23 == 0 (1 is the Garage's machine models, the machines part's). So
  a menu draw reaches fzr settled like a draw of the game's 2D, and the route is BY THE MARK, GENERATED: the part claims the
  mark's draws whole and the generator (materials from the GX state at the draw) draws them; no menu element is recognised
  and nothing changes in port/native/menu. Counted: the whole menu is 29 forms (distinct shader configs) and 42 pipeline
  states (main, OPTIONS, QUICK PLAY, the lobby: 20 / 32; a page 7-17 forms). Switches: `AURORA_FZR_MENU=1` sees the draws and
  claims none (`=keys`: the 24 most drawn state keys too); `AURORA_FZR_MENU=claim` (the route's first step, a test) claims
  every one and gives it back to the GX path, counted, until the generator has its entry for a draw of the frame's own
  vertices (a claimed draw never merges, so GPU = GX meanwhile: the lobby 915 a frame instead of 164). With
  `AURORA_PART_STATS=N` a `[fzr] menu:` line: GX / GPU draws a frame, claimed and given back, forms and pipeline states in
  the window and since the start, the classes (fill, clear, text, image, lay, blur, composite, game: a way to read a page),
  the frame's passes and those that hold menu draws. Several parts may claim one kind by bits 16-23 (fzr.cpp claims():
  machines == 1 and the menu == 0 at once). The main page over the demo race (owner240, 2560x1440): 70 GX -> 56 GPU draws a
  frame in 4 of the frame's 19 passes; its four whole-picture copies a frame are all the words' dark backing (menu_gx.c
  `menu_gx_halo_begin/_end`), not a blur of the race. Pictures off vs `claim`: piccheck PASS at 1408x896 and 2560x1440 (picture
  sums are not a measure here: the old path twice differs in 236 of 592 frames' sums). The walks that measure a page:
  ~/projects/fzr4-menu/tools/walk (the game driver; `test_menu_walk_lobby.py` on this PC's own test server).
- **fzr picture copies** (Aurora `lib/fzr/part_copies.cpp`, part 8, always on; host
  `gfx/gfx_fzr_copies.c`, rows `sim/rule-sites-copies.tsv` + `sim/sim_rules_copies.c`; ~/projects/fzr2-copies/README.md: every
  copy the game makes and the design): a picture the game renders to a texture in a corner of the EFB is drawn into a copy
  target of its own instead: the host tells where its drawing begins (op 1 BEGIN: the EFB rectangle, the game's own values)
  and ends (op 2 END); Aurora opens an offscreen pass of the rectangle's render size there (the EFB's pass set aside whole,
  not ended), with the EFB's logical size and scale and its origin moved by whole pixels (gx `g_copyTargetMap`), so the
  draws and the game's own GXCopyTex land on the same pixels and the copy texture keeps its name (the destination).
  Built for the racers' portraits (FaceDisp fn_1_D27B8: 12 copies, i.e. 12 EFB pass breaks, a race's true frame), the
  machines' silhouettes (fn_1_568F8) and the select screens' pictures (car.c fn_1_8D3F8: Classic's machine select and the
  other select pictures). The target has the EFB's samples (MSAA), and at its end the EFB's
  rectangle is cleared as the game's last copy cleared it (gfx::push_clear_rect), so the EFB after a target is the EFB after
  the copies. Left: a 1/255 step on some texels of a copy smaller than its source (the copy conversion's bilinear filter at
  UVs made from another source size; `AURORA_FZR_COPIES_FULL=1`, a test, makes the target the EFB's whole size at origin 0:
  then MSAA off is byte-equal to the part off). `AURORA_FZR_COPIES_WHAT=MASK` (a test): only the targets of those kinds (bit 1
  portraits, 3 silhouettes, 4 select pictures, 5 the Story boulders' picture, 6 a projector's depth). In Classic too.
  `[fzr] copies:` line with `AURORA_PART_STATS` (targets a frame, by kind, and the stream's own
  time a target). Rows also for the Story boulders' picture (car.c fn_1_8D210, what 5: only in a call that copies) and a
  projector's depth (bg_cas.c fn_1_FC760, what 6: a 128x128 Z8 depth copy; the emblems' projection makes the same call for
  every machine that wears emblems, fn_1_FD844). A depth picture is a target like any other since batch 5: its copies read
  the target's depth through the offscreen pass's view of the depth aspect alone (the core's `recording.cpp` start_offscreen,
  `AURORA_GFX_OFFSCREEN_DEPTH_READ`), whatever the scene's depth format (before it the attachment's own view was bound, and
  with a stencil beside the depth, Depth32FloatStencil8 = the motion blur's alpha marks, Dawn refused the bind group and
  Direct3D removed the device at the next pipeline: the menu on a player's data with emblems). So the kind (`what`) decides
  nothing: a target is its rectangle with the EFB's samples, and what a copy takes from it (source box, format, destination,
  filter, scale, clear) is the copy command's registers, converted by the GX path's own copy conversion.
  Not targets: the boost refraction (its mask is
  drawn over what the corner holds; its picture is a snapshot of the world, the GX copy itself), the screen effects (snapshots).
  The pass the world is drawn in: with the portraits in a target the EFB's first pass is taken up again and holds the whole
  world, so `restore_efb` gives it a continuation pass's room (2048 commands; without it the list grew ~19 times a frame under
  the course's draws: 1.1-1.8 ms of the menu's stream decode), and command lists' memory is
  recycled (`lib/gfx/frame_packet.hpp` `command_memory`: a copy's new pass asked the heap for a fresh 327 KB block, 16 a menu
  frame). A true frame with a target still counts as beginning with a whole
  clear for the tail rule (`frame.cpp` `frame_begins_cleared`: the target's passes are handed over before the EFB's first
  pass and touch no EFB; with only op 0 looked at every such true frame drew the held frame's tail again: ~0.2 ms of the
  render worker a true frame in a race, `AURORA_TEST_TAIL_FIRST_OP=1`).
- **fzr generated materials** (Aurora `lib/fzr/gen.hpp`, `lib/gx/shader.cpp` `gen_form`, `gx.hpp` `GenForm`;
  `AURORA_FZR_GEN=1`, off by default; owner 2026-11-21: "generated materials should be what is used regardless"). The
  model engine's materials are meant to come from the GX state the game set at the draw, not from a hand-written reading
  of a GMA mesh's records (`fzr::material` stays as a measured speed layer): Aurora's own GX shader generator has a second
  output form, the SAME shader text with (1) every `ubuf` value read from the draw's record in the core's storage array
  by the instance (`ub_NAME()` accessors; the record = a 3-vec4 head + the GX uniform block of the state's ShaderInfo,
  filled by build_uniform's own fill, `gx::uniform_block`), (2) every texture through the core's table and the fixed
  sampler page (`gen_sample`, up to 8 maps), (3) the vertices from the engine's retained list bytes by the generator's
  own fetch, (4) one pipeline layout for every form, the pipeline itself the GX path's own for the state
  (`gx::create_pipeline_gen`). Key: the draw's whole PipelineConfig, learnt at a mesh's first real draw
  (`gen::learn`). The GX path's own shader sources are byte for byte what they were (`AURORA_SHADER_HASHES=1`: one
  `[shader-src]` line a source; Loop Cross: 788 of 788 equal before and after). State (batch 5): Loop Cross's course
  makes 111 forms, 111 pipelines, none refused; a STUB in models.cpp (`GEN STUB`, `AURORA_FZR_GEN_DRAW=N`: the first N
  meshes, a large N all) draws the course's table draws by their generated form inside the engine's batches: 291.4 of
  291.4 drawn draws a frame, 2560x1440 against the old path at 2/255: max 1 outside the known motion note (the tube at
  picture 400), max 1 against the hand-written materials everywhere. Batch 6 (2026-11-22): (a) HEADS: a form is the
  generated body + a head. `gen::Head::Table` (every map through the table, one pipeline layout) and `gen::Head::Own`,
  the own-group head for a texture the pool refuses (a texture pack's replacement, an EFB copy, a live emblem, a host
  texture, a movie frame): the maps are plain bindings of group 1 (`gen::own_layout()`, binding n = GX map n,
  `gen::own_group(views)`), the samplers still the page. Another client (the immediate route, the sweep) writes its own
  head and calls `gx::create_pipeline_gen`; `GenForm::ask`: `OwnClip` = the clip position, the place before and the
  motion are the GX path's own lines from the record's own projection, `LineHead` = a line / point config gets a form
  (the head's `gen_line(inst)` says which line an instance is), `Whole` = the block byte for byte; `gen::head_plain` is
  the smallest such head, `gen::head_maps_own` writes the maps of any. (b) THE RECORD is compact: a matrix array of the
  GX block holds only the matrices the form reads, found from the reads the generator itself wrote (`GenForm::rec`: the
  record's vec4 i = which vec4 of the GX block; the draw's current matrix or a constant index): 27-165 vec4 over the
  seed (mean 54.5; whole 150.2), Loop Cross 28-85 (mean 43.7; before 112-223). (c) F1: a texgen from COLOR0 / COLOR1
  whose channel no TEV stage reads (the GX path's own source is invalid there) draws in the generated form only: its
  ShaderInfo counts that channel as sampled (`build_shader_info(config, true)`). (d) Range fog's factor is computed at
  the pixel from the record's Fog (the GX table's formula). (e) Matrix-indexed vertices have a place before
  (`gen_prev_idx`: the vertex by its bone of the true frame before, from the engine's bone set). (f) `gen::learn`
  answers from the last eight forms by one compare (`gen::same`). The seed proof (`AURORA_FZR_GEN_SEED=<a pipeline
  cache db>`): 2153 ShaderConfigs in five classes (table, own group, plain, F1 made, range fog forced), refused 0; no
  form: 39 soft cards only (the rays' soft cards: no default game makes one). NOT yet: draws
  the hand-written path gives back (the stub rides on its acceptance), the stub's use of the own-group head (the
  engine's lines), pipelines before the first draw. `AURORA_FZR_GEN_TIME=1` (a measure): learn's and fill's own time
  on the stream thread, in the `gen:` counts. (g) THE FOG TYPE IS DATA (`GenForm::FogData`, always on inside
  `AURORA_FZR_GEN`): the key leaves the fog type out, `gen::fill` writes
  the draw's type into the record head's word 3 (low 4 bits; 0 none), the form picks the curve at the pixel: the seed's
  2153 ShaderConfigs become 1190, Loop Cross's pictures stay bit-equal. `AURORA_FZR_GEN_SEED_CLASSES=MASK` picks the
  seed proof's classes (0x20: the fog class).
  `AURORA_FZR_GEN_DUMP=N` prints the first N forms' WGSL and every refused one's; the `[fzr] course` line ends with the
  `gen:` counts.
  THE STATE STRUCT (batch 6, the re-aim; gen.hpp `State`): everything a form or its record depends on is PASSED IN:
  `State::key` (the form's text and pipeline state: stages, swaps, indirect, texgens, channels, alpha compare, the vertex
  description, blend / depth / cull; `gen::form_id(key, head)` = THE FORM ID, what `same()` compares) and `State::values`
  (plain words and floats: matrices and the matrix index, tev / konst / channel colours, lights, fog, scales, each map's
  size and bias, the viewports, the identity words). `gen::fill(form, values, ...)` and `gen::block(info, config, values,
  dst)` read only it. ONE adapter reads the GX path's state: `gen::values_from_gx` / `state_from_gx` and today's face
  `fill(form, dst, ...)`, the last functions of gen.cpp (the recorder writes the same struct on the game's thread later:
  fzr2/RECORDER.md). For other clients: `GenForm::OwnArrays` (the
  head keeps `abuf`), `gen::head_maps_pairs` (a texture group of texture + sampler pairs), `gen::head_text` (the engine's
  head with every map and `gen_tex_r`, for the uber form), `gen::set_program` (the record head's word 3 bits 8-31),
  `gen::fixed_key` + `gx::gen_options` + `gx::create_pipeline_mod` (a pipeline's state apart from its text).
  THE DESTINATION ALPHA'S VALUE IS DATA (on by default since batch 8; `AURORA_FZR_GEN_DSTDATA=0`: in the key, as before):
  a form's key holds only the destination alpha's class (none, 0, written); the value is the blend constant the client
  sets at the draw (no form's text and no pipeline state holds it). Decided by one pair (Loop Cross, every part of 0x19F
  + the generator, 2560x1440, exact): the pictures equal bit for bit, 166 forms -> 156; the seed: 5383 pipeline keys ->
  5033.
  THE SLOT-FREE KEY (nogxB2, always on; gen.cpp "THE SLOT-FREE KEY", `canon_slots` / `make_alias`): a config that differs
  from a form already made only in WHICH texture / post-transform matrix slots its texgens use (GX_TEXMTXn, GX_PTTEXMTXn),
  or in texgens no TEV or indirect stage samples, is an ALIAS of that form: it draws by the form's pipeline and text, and
  its record map (`GenForm::rec`) is the form's with each such matrix vec4 moved to the alias's own slot of the same rank
  (dense, by first use in texgen order; texgens sharing a matrix keep sharing). Under Compact the text reads matrices by
  their compacted place, so the slot lived on only in that map: one map a config, made once at learn; fill() is
  unchanged, so a draw costs nothing more. An alias makes no pipeline and is not written to the kept list. GX_TEXMTXn
  stays in the key when the array is read by a per-vertex index (matrix index attributes, lines); GX_PNMTXn always does.
  Counted in the `gen:` line (`the slot-free key: N aliases ..., M refused`; refused = the layout differs: made as its own)
  and the first 24 logged (`form X: drawn by form Y's pipeline`). Why: cold runs met slot twins at random course switches
  after the preparing ring had lifted and made a pipeline in play for each (nogxA2's tail). TEST ONLY:
  `AURORA_FZR_GEN_SLOTS=2` makes every slotted form's core from its REVERSED twin (rank r on GX_TEXMTX(9-r) /
  GX_PTTEXMTX(19-r): the compacted order opposite) and draws the real one as its alias: an exact run with it gives the
  default's picture sums (the alias path's proof).
  THE ONE RECORD (batch 8; gen.hpp `Member`, `member_at`, `member_dim`): a draw's record is filled ONCE, by
  `gen::fill(form, values, ...)`, in the specialised form's own Compact layout, and every other form of the same state
  (the uber form) reads THAT record: `gen::member_at(form, Member, index)` = the first vec4 of that member's element in
  the record's block, or `kAbsent` (a table made once at learn: `block()`'s own dry pass, the same lines noting the
  places, + the inverse of `GenForm::rec`). Matrix arrays under Compact: the slot of matrix i at a fixed place, or
  index `kCurrentMtx` = the one slot that holds the draw's current matrix. Which members a record holds follows THE
  FORM'S OWN KEY (never the live GX controls), so no form's text can disagree with the record; a draw changes form by
  its pipeline alone. The proof with no game and no device: `fzr_gen_unit.exe fzr_imm_seed.bin` (Aurora tests/fzr_gen_unit,
  built with `-DAURORA_VK_BENCH=ON`; render1-vk25: the immediate forms' seed, the keys the game tells ahead, in place of
  Dawn's pipeline database): over the seed's configs every member `block()` writes is found by `member_at` at the place
  the record holds it (`IN ALL N forms, 0 mismatches`, a self-test that must count mismatches, `fzr_gen_unit: PASS`).
- **fzr Program** (Aurora `lib/fzr/uber.hpp/.cpp`): `uber::Program`, a material's TEV program and vertex side as 104
  words (26 vec4: w0 w1 i0, a stage's four words, the V words from 68, the indirect stages' I words at 100; the layout in
  uber.hpp); `uber::program_from_gx(ShaderConfig)` is its GX adapter and `uber::expressible` names what it cannot hold. T
  (`lib/fzr/text.hpp`) makes each Program's own text. The uber form that ran these words at the pixel (its class texts,
  `class_of`, `key`, `create_pipeline`, `pipeline_for`, `seed_line`, the sweep's `--b uber` / `--uber-seed`) is deleted
  (render1 step 10, the twins' deletion).
- **fzr recorder, step 1** (Aurora `lib/fzr/rec.hpp` / `rec.cpp`, CORE; here `gfx/gfx_dev.c` "THE RECORDER", `gfx_aurora.c`
  `gfx_aurora_rec_sym`; fzr2/RECORDER.md 3-4): the register shadow and the keys where the game's GX bytes are read. With
  `AURORA_FZR_REC=1` every register write the reader passes (BP, CP, XF's registers and memory: in the stream, in a list
  read in place, in a list called by number when it holds any, in the state given at a cut) also goes to the library's
  shadow (`aurora_present_rec_bp / _cp / _xf / _tag`), which keeps a hash a group (FORM, MTX, POST, LIGHT, TEV, FOG, TEXV, VIEW,
  LINE, TEXTURES, TARGET, ARRAYS, TAG) moved only by a write that changes a value; each draw and each list call takes its
  ids (`aurora_present_rec_draw`: form, layout, the groups). `AURORA_FZR_REC_CHECK=1` (`=N`: a line every N frames): the ids
  also ride in the stream, one GX_AURORA_FZR packet of part 13 in front of each draw / list call, and the stream's thread
  checks that each id determines what the GX path holds there (`gen::form_id` of `populate_pipeline_config`'s key, the key's
  vertex part, the members of `gen::Values`): `[fzr-rec] check: ... checked N, differed 0`, the first difference of a group
  whole. Both switches are read in the library (`aurora_present_rec_mode`); off, the reader asks one static and nothing else
  changes. Only the shown stream's writer is recorded (a view's and a fade's layers: not yet). At exit `gfx: recorder (...)`:
  draws, list calls, register writes and how many change a value, and how often each id moved, a frame. Measured (Loop
  Cross, 30 machines, 2560x1440, paced): the reader's 1.28 ms a frame becomes 1.41 ms with the shadow on (`GFX_READ_TIMES`).
- **fzr recorder, step 2, first half** (Aurora `lib/fzr/rec.*`, CORE; here only `gfx_dev.c dlc_call_bytes_body`'s recorder
  block): THE STATE FROM THE SHADOW. `rec::state_of(shadow, op)` builds the generated form's key (`gx::PipelineConfig`, what
  `populate_pipeline_config` makes of the GX path's settled state) and `rec::values_of(shadow, groups, values)` the members of
  `gen::Values` a group holds, from the registers alone. THE FORM TABLE (`rec::key_of(id)`): a draw's form id -> its key, built
  once an id at the first draw that meets it (about 5 a frame in a race after the start), and `gen::form_id` of it. A list
  call's ids ARE the MESH DRAW record: the reader writes the list's own number into them (`fzr_rec_ids::geometry` = the
  stream's list number + 1). `AURORA_FZR_REC_VERIFY=N` (the proof; it also puts the ids in the stream; a line every N
  frames): the stream's thread compares, at every draw and list call, the table's key FIELD BY FIELD and each value group's
  members with the GX path's (`[fzr-rec] verify: keys N, fields differed 0; values' members N, differed 0`), and, where the
  engine's generated route takes a list's draw (`AURORA_FZR_GEN=1`), the form's whole record made from the
  MESH DRAW record alone with the one the engine's adapter filled (`[fzr-rec] mesh records: N a frame, differed 0`); the
  first difference of each kind is printed whole (`[fzr-rec] verify: FIRST DIFFERENCE of ...`). The engine does not draw from
  the records yet. Not in the records yet: the render viewport (the host's target mapping), the textures (step 4), the tag's
  identity word.
- **fzr engine, THE LIST TAKEN AT ITS CALL** (engine8, CUTOUT E1 + E2; Aurora `lib/gx/command_processor.cpp` retain's
  `list_spans`, `lib/fzr/models.cpp` take_gen / `fzr::list_record`). `AURORA_FZR_LIST_TAKE=1` (off by default; an Aurora library
  switch; it needs the records in the stream: `AURORA_FZR_REC_DRAW=1`): a converted list is kept as SPANS (each run of one
  vertex format and one primitive kind: a list of several formats is several spans, each its own form). Its first call goes the
  GX way and learns (every span taken by its claiming part, a MESH DRAW record there); every later call hands each span to its
  part AT THE CALL, unsettled, with the record's key and values: nothing of the list is settled (no pipeline config, uniform or
  GX draw). A list given again (DEFINE: the reader found its bytes changed) forgets its memo. A span its part gives back is drawn
  the GX way (never a hole). `[fzr-take] a frame: N list calls at the conversion: TAKEN AT THE CALL T (...); the GX way G:
  learning, no record, the record's ids moved, no unsettled claimer, the notes' own case, A/B's B; ... lists never converted:
  register writes / lines / points / a size` every 600 stream frames. Still the GX path's under it:
  the lists the conversion does not take (walked: lines / points, register writes, indexed attributes, a mark not retained),
  the render viewport and the textures (take_gen, until the VIEWPORT and TEXTURE records), the motion blur's notes of a taken
  span (the GX path's note, as a retained call's).
- **fzr engine, EVERY LIST KIND KEPT; THE ENGINE'S READERS ON RECORDS** (engine9, CUTOUT row 1, M1, M5, row 6; Aurora
  `command_processor.cpp` retain::kinds / list_spans, `lib/fzr/models.cpp` take_gen / `record_render_viewport` / `note_values`,
  `batch.cpp` batch_draw (gone: render1-vk92), `part_shadows.cpp`, `part_scene.cpp`, `material.cpp` vertex_layout(key), `lib/gx/redraw.cpp` note_draw).
  `AURORA_FZR_LIST_ALL=1` (off; with `AURORA_FZR_LIST_TAKE=1`): the conversion keeps the lists of EVERY mark kind (no kind table);
  each span is claimed at the call by the rule of an immediate draw of its kind; one no claimer takes goes the GX way (the take
  line's `the conversion's calls by mark kind: TAKEN AT THE CALL ...; retained, given to the GX way ...`). `AURORA_FZR_REC_READ=1`
  (off; only with `AURORA_FZR_REC_WIDE=1`): the engine's parts read the TARGET at a draw from its record (the render viewport =
  the record's viewport mapped by the host's target mapping), the batch's camera viewport is its draws' own, the shadows' step and
  the scene part's layout / site come from the draw's KEY, and a note's matrix / projection from the noted draw's record (a draw's
  own or a list's call's). Off: as before. `AURORA_PART_STATS` is read once (`fzr::partstats_on()`).
- **fzr recorder, step 2's cut-over and the record's content by id** (worker rec4; Aurora `lib/fzr/rec.*`, CORE; `models.cpp
  take_gen`'s lines behind the switch). `AURORA_FZR_REC_DRAW=1` (off by default; it puts the ids in the stream like
  `_CHECK`): the engine's generated route takes a list draw's KEY from the form table (`rec::key_of` of the list call's MESH
  DRAW record, `rec::record_now(list)`) and its VALUES from the record's rows (`rec::values_for`: the feed, written at the
  reader while the switch or `_VERIFY` is on), the ident from the record's tag (`rec::ident_of`), not from the GX path's
  settled draw; `[fzr-rec] drawn from records: N a frame; by the GX path's settled values M (no record of the list a, the
  record not this draw's b)` every 600 frames. Still the GX path's under the switch: the call (take_gen runs at the claimed
  GX draw, so the settle still happens), the textures and their sizes, the render viewport, the skin's matrices. The engine's
  hand-over to the proof is the typed `rec::seen(rec::Packet{...})`. THE TAG: the host's mark words are kept raw by slot
  (`rec::tag_of` on the writer's thread, `rec::tag_words` / `word_of` by a draw's TAG id on any thread); the check line's
  `mark N/0` = the record's draw mark against the stream's at every draw. THE MEMO: a form id an instance met before is not
  looked up under the tables' mutex again (`[fzr-rec] memo:`; `AURORA_FZR_REC_MEMO=0`: as before, a measure). THE TEXTURE-SET
  ID: `fzr_rec_ids::group[TEXTURES]` is now made at the reader from the maps the draw's form samples (a map's image
  registers 0 and 3 and its palette register), plus the reader's half: the part of its mode registers 0 / 1 the GX path's
  sampler reads (wraps, filters, anisotropy, the LOD range; not the LOD bias), for a paletted format the palette loads so
  far (BP 0x65), and the serial of the last copy of the picture to a texture (BP 0x52) at the map's address (BP 0x4B). Its
  check: `[fzr-rec] imm texture ids per map ... differed 0`, the cause line `[fzr-rec] imm texture id's cause` (which of
  the three moved where the GX path's texture group moved). Not in it: a write of the CPU's to a texture's memory (none
  met on Loop Cross, Classic's gp walk or the menu's main page).
- **fzr recorder, step 3's first half: immediate draw records, proven** (Aurora `lib/fzr/rec_imm.hpp` / `rec_imm.cpp`, CORE;
  here `gfx/gfx_dev.c` "THE RECORDER, step 3" above `gpu_read`, the draw branch of `gpu_read_body` and one line in its skip).
  `AURORA_FZR_REC_IMM=1` (with `AURORA_FZR_REC=1`): a draw command of the shown stream gets a record: its vertex bytes copied
  into the recorder's own vertex store as they pass, its ids, a values record (`gen::Values` from the shadow, written when a
  value group moved) and the merge word (which ids moved since the draw right before: 0 = the GX path's merge). A draw with
  no vertices (the host's empty draw: a part's packet carries them) gets no span. The GONE build: the record rides in the
  stream (part 13, op 4) for the packet route. (Its compare with the settled draw, `AURORA_FZR_REC_IMM_CHECK` and its
  `[fzr-rec] imm records / notes / dispatch / texture ids / coverage` lines, is deleted: render1 step 5, no GX path left.) Nothing draws from the
  records yet; not recorded: a list's draws (by number or read in place), a background writer's, indexed arrays' bytes.
- **fzr recorder, THE WIDE RECORD** (worker rec7; Aurora `lib/fzr/rec.*`, CORE; here `gfx/gfx_dev.c`: one recorder block in
  `gpu_read_body`'s command branch). Every record carries its VALUES (the value groups' ids: `rec::values_for`) and its TARGET
  (`rec::target_for`: the game's own viewport, scissor and projection type from the VIEW group's registers, made as gx
  `regs.cpp` makes them; the host's mapping onto the render target stays the drawing side's: `gx::map_logical_viewport` /
  `map_logical_scissor` of it). A HOST PACKET (`GX_AURORA_FZR` of any part but the recorder's own 13) has no draw: the reader
  gives it its own record (kind 2) in front of it, unless its state is the newest record's (kind 3: none sent; that record
  holds its values and target). Aurora: `rec::host_now()` (the host packet's record inside its handler), `rec::record_newest()`.
  `AURORA_FZR_REC_WIDE=1` (off): the ids in the stream for every draw, list call and host packet, and the rows written;
  with `AURORA_FZR_REC_CHECK=N` the stream's thread compares every record's values member by member and its target (and the
  target's mapping against the GX path's render viewport / scissor) with the GX state there: `[fzr-rec] wide record (N frames):
  draws and list calls ... differed 0; HOST PACKETS ... differed 0; host packets met M a frame, K of them the newest record's
  state`. `AURORA_FZR_REC_WIDE_AB=N` (a measure): the wide part only in even blocks of N display copies (`[fzr-rec] wide A/B`
  lines; the game thread's CPU by half from `APP_FRAME_TIMES`'s copies column). Proof and cost: fzr2/handbacks/rec7.md.
  THE VALUES' ARENA (worker rec10, default with the rows written): the writer APPENDS each values row into a ring of 16
  chunks of 2 MiB it alone writes (no lock, no map); readers (values_for / arrays_for / target_for) find rows through their own
  index; a row any record names is appended again once its chunk is 4 chunks behind, so a reader up to 12 chunks behind reads
  it, one further gets "gone" (counted), never another content. `AURORA_FZR_REC_ARENA=0` (a measure): rec7's tables under the
  mutex. Tag rows: a reader's cache (host_of / tag_words take the mutex only at a first sight). Line `[fzr-rec] values'
  arena (rec10)`. `AURORA_FZR_REC_TEX_AB=N` (a measure): the TEXTURE record's rows only in even blocks of N display copies
  (`[fzr-rec] texture A/B`). A host packet's TEXTURES id is a texture-set id with rows (its form's maps, else every loaded
  map); GX_AURORA_LOAD_TEXOBJ (a host texture) is fed to `aurora_present_rec_texobj` (rec_command) and mixed into the map's
  TEXTURE id until the map's image0 / image3 is written again (TexRecord's host words; checked in the texture line).
  Proof and cost: fzr2/handbacks/rec10.md.
  EACH WRITER ITS OWN RECORDS (worker rec11): a view's bytes (GFX_VIEW_LAYER ..) are recorded by an instance of their own,
  made on the view's runner thread (ids in the stream only); its ids ride in its layer's bytes, and the writer is cut at each
  of its frames (`aurora_present_rec_cut`: a frame goes in whole or not at all, so no host packet's record leans on a frame
  left out). Every layer command is followed by a WRITER packet (part 13 op 7: the writer, whether its bytes continue, the
  layer's words): `rec::record_newest()` / `host_now()` are the CURRENT writer's own (null in a fade's layers, which have no
  instance yet); a view's records take the put-in's layer words into their TAG. Frame packets, the immediate store and a
  layer's copy to the display stay the shown writer's. Lines `[fzr-rec] writers (rec11)`, the host line's `records in a
  layer > 0`. Proof: fzr2/handbacks/rec11.md.
  THE START COPY (worker rec12): where the GX path forks a layer's state (gx.cpp layer_switch's own rule: the FORK flag or
  the layer's first entry), the reader puts the register images of the writer before (its instance, on the game thread, where
  its bytes so far stand) in front of the WRITER packet (part 13 op 8, `aurora_present_rec_start`). A view's writer is a
  PIECES writer (`aurora_present_rec_pieces`): its value rows are register images (its registers and which it wrote), and
  `values_for` / `target_for` / `arrays_for` compose them on the stream's thread: a register the view wrote is its own, one it
  never wrote the start's (the GX path's forked state), by bit (a write under BP's mask register writes only its bits). Left
  different, the GX path's fault: a view's own writes in its frames never put in (its load's GXInit: line width, coordinate
  scales) never reach the GX path's layer state; the record keeps them. Line `[fzr-rec] writers (rec12)`. Proof:
  fzr2/handbacks/rec12.md.
  THE HOST PALETTES AND THE RESTART (worker rec13): GX_AURORA_LOAD_TLUT (26 bytes; the reader knows its length) goes to
  `aurora_present_rec_tlut`: a host palette by slot, as the GX path's loaded TLUT slots (BP 0x65 into a slot under 20 sets its
  entries too), mixed into the TEXTURE id of every paletted host texture naming it and given in its TexRecord (`hostTlut*`);
  the resolve by id draws such a row from the record, so no host row is left to the GX path (`[tex3]` line: paletted ones left 0).
  `gfx_layer_forget` of a view asks its writer's restart (`aurora_present_rec_forget`, on the view's thread at its next bytes):
  its written bits leave its ids by the rule they came in, so a view made again composes over its new start only. Lines
  `[fzr-rec] (rec13) a writer restarted`; `AURORA_FZR_REC_FORGET_TEST=1` (a unit check at the first instance, off). Proof:
  fzr2/handbacks/rec13.md.
  THE FADES' LAYERS TOO (rec14, second item): gfx_dev.c `rec_layer` gives every layer from 1 its own writer's instance by the
  views' rule (the outgoing race 1, the coming race's warm-up 2: pieces, cut at each frame, op 7 at each layer command, the
  start where the GX path forks); it restarts at `gfx_layer_forget` of any layer and at a background writer's device reset
  (where the reader resets that race's GX state). Line `[fzr-rec] writers (rec11): records a frame by writer: ... 2 N`.
  Proof: fzr2/handbacks/rec14.md.
- **fzr textures by id** (Aurora `lib/gx/texture.cpp` `byid`, CUTOUT M3; `AURORA_FZR_TEX_BY_ID=1`, off by default; needs the
  TEXTURE record's feed, e.g. `AURORA_FZR_REC_WIDE=1` with the ids in the stream). A sampled map's texture is resolved from the
  draw's TEXTURE record (`rec::record_newest()` of a draw, layer 0; `rec::textures_for`): the record's registers, the texels at
  its address, the palette from its own source (`recomp::resolve_tlut_at`), a copy at the address from texture.cpp's own table of
  copies; then the same content-keyed caches as the GX path (the same handle). Kept by the record's `resolved` id (registers +
  palette load serial + last copy serial + the content serial of the CPU writes told): a write or a reload makes a new id. Where
  the record cannot stand (another layer, a list call's inner draws, a host packet, no row) the GX path's resolve as before,
  counted. The draw routes ask `gx::texture::bind_by_id(map, bind)` (the engine's take, the sprite engine's quads, `texture_of`).
  `=2` checks (both; the GX path's kept), `=3` audits (both; the record's drawn): `[tex-id] (tex1) resolve by id (...): a frame
  N maps from the TEXTURE record ... checked N: differed 0` every 300 frames. `AURORA_FZR_TEX_BY_ID_LISTS=1` (unproven): a list
  call's inner draws by the call's record too. Proof: fzr2/handbacks/tex1.md.
  THE VALUES' ARENA (worker rec10, default with the rows written): the writer APPENDS each values row into a ring of 16
  chunks of 2 MiB it alone writes (no lock, no map); readers (values_for / arrays_for / target_for) find rows through their own
  index; a row any record names is appended again once its chunk is 4 chunks behind, so a reader up to 12 chunks behind reads
  it, one further gets "gone" (counted), never another content. `AURORA_FZR_REC_ARENA=0` (a measure): rec7's tables under the
  mutex. Tag rows: a reader's cache (host_of / tag_words take the mutex only at a first sight). Line `[fzr-rec] values'
  arena (rec10)`. `AURORA_FZR_REC_TEX_AB=N` (a measure): the TEXTURE record's rows only in even blocks of N display copies
  (`[fzr-rec] texture A/B`). A host packet's TEXTURES id is a texture-set id with rows (its form's maps, else every loaded
  map); GX_AURORA_LOAD_TEXOBJ (a host texture) is fed to `aurora_present_rec_texobj` (rec_command) and mixed into the map's
  TEXTURE id until the map's image0 / image3 is written again (TexRecord's host words; checked in the texture line).
  Proof and cost: fzr2/handbacks/rec10.md.
  EACH WRITER ITS OWN RECORDS (worker rec11): a view's bytes (GFX_VIEW_LAYER ..) are recorded by an instance of their own,
  made on the view's runner thread (ids in the stream only); its ids ride in its layer's bytes, and the writer is cut at each
  of its frames (`aurora_present_rec_cut`: a frame goes in whole or not at all, so no host packet's record leans on a frame
  left out). Every layer command is followed by a WRITER packet (part 13 op 7: the writer, whether its bytes continue, the
  layer's words): `rec::record_newest()` / `host_now()` are the CURRENT writer's own (null in a fade's layers, which have no
  instance yet); a view's records take the put-in's layer words into their TAG. Frame packets, the immediate store and a
  layer's copy to the display stay the shown writer's. Lines `[fzr-rec] writers (rec11)`, the host line's `records in a
  layer > 0`. Proof: fzr2/handbacks/rec11.md.
  THE START COPY (worker rec12): where the GX path forks a layer's state (gx.cpp layer_switch's own rule: the FORK flag or
  the layer's first entry), the reader puts the register images of the writer before (its instance, on the game thread, where
  its bytes so far stand) in front of the WRITER packet (part 13 op 8, `aurora_present_rec_start`). A view's writer is a
  PIECES writer (`aurora_present_rec_pieces`): its value rows are register images (its registers and which it wrote), and
  `values_for` / `target_for` / `arrays_for` compose them on the stream's thread: a register the view wrote is its own, one it
  never wrote the start's (the GX path's forked state), by bit (a write under BP's mask register writes only its bits). Left
  different, the GX path's fault: a view's own writes in its frames never put in (its load's GXInit: line width, coordinate
  scales) never reach the GX path's layer state; the record keeps them. Line `[fzr-rec] writers (rec12)`. Proof:
  fzr2/handbacks/rec12.md.
- **fzr textures by id** (Aurora `lib/gx/texture.cpp` `byid`, CUTOUT M3; `AURORA_FZR_TEX_BY_ID=1`, off by default; needs the
  TEXTURE record's feed, e.g. `AURORA_FZR_REC_WIDE=1` with the ids in the stream). A sampled map's texture is resolved from the
  draw's TEXTURE record (`rec::record_newest()` of a draw, layer 0; `rec::textures_for`): the record's registers, the texels at
  its address, the palette from its own source (`recomp::resolve_tlut_at`), a copy at the address from texture.cpp's own table of
  copies; then the same content-keyed caches as the GX path (the same handle). Kept by the record's `resolved` id (registers +
  palette load serial + last copy serial + the content serial of the CPU writes told): a write or a reload makes a new id. Where
  the record cannot stand (another layer, a list call's inner draws, a host packet, no row) the GX path's resolve as before,
  counted. The draw routes ask `gx::texture::bind_by_id(map, bind)` (the engine's take, the sprite engine's quads, `texture_of`).
  `=2` checks (both; the GX path's kept), `=3` audits (both; the record's drawn): `[tex-id] (tex1) resolve by id (...): a frame
  N maps from the TEXTURE record ... checked N: differed 0` every 300 frames. `=1` is byte-equal to the switch off (LC exact
  2560 everything on, 791/791): `texture_of` answers by id only a map the texture generation already resolved (`byid::g_gen`,
  as the memos it replaces: a map not yet resolved is not answered, so the parts' fast paths take the same draws).
  `AURORA_FZR_TEX_LAYER=1` (off by default; `=2` checks, `[tex-layer]` line): texture.cpp's "another layer" from the record's
  TAG slot 10 (`rec::host_of`), not `g_layer`. `AURORA_FZR_TEX_BY_ID_LISTS=1` (a list call's inner draws by the call's row when
  the record says the list writes no texture register inside) and `AURORA_FZR_TEX_BY_ID_LEARN=1` (the learned binds' proofs by
  id): off by default, byte-equal since tex3 (the texture-set id names the maps' mode registers whole, so a set's row holds the
  LOD bias its record is drawn with; `=2`'s `[tex3] split` line and the list / learned checks: differed 0). The `[tex2] side
  effects` line (with the switch) counts texture_of's answers and the learned binds' codes. Proof: fzr2/handbacks/tex1.md,
  tex2.md, tex3.md.
- **fzr recorder, THE HOST PACKET'S FORM, THE SPRITE READERS, THE TEXTURE RECORD** (worker rec8; Aurora `lib/fzr/rec.*`,
  `sprites.cpp`; here `gfx/gfx_dev.c`). A host packet's record names the packet's FIRST PAYLOAD BYTE when it is a GX draw byte
  in the bytes read with it (the sprite engine's quads and strips): its form and layout are that vertex format's as a draw in
  line mode 0, checked in the `[fzr-rec] check` line's form / layout rows. `AURORA_FZR_REC_SPRITES=1` (off; with
  `AURORA_FZR_REC_WIDE=1`): the sprite engine reads its draws' state (colours, fog, projection, matrix, line width, viewport,
  scissor, cull mode, vertex description, TEV stage 0's map) from the record, the GX state only where there is none (a
  layer's bytes, a draw inside a list). THE TEXTURE RECORD (`rec::textures_for`, `rec::texture_set_resolved`): per sampled
  map an id from the image, palette (with its TMEM load) and sampler registers and the last copy into its address, its
  upload record (address, size, format, levels, the palette's source); the texels' CONTENT joins on Aurora's stream thread
  from the writes told, which the reader also sends the recorder (part 13 op 5, beside `GX_AURORA_MEM_WRITTEN` at the
  frame's front and at a cut). Check with `AURORA_FZR_REC_CHECK=N`: `[fzr-rec] texture records (rec8): ... differed 0`.
  Proof: fzr2/handbacks/rec8.md.
- **STEP F's ASSERTION** (worker nogx1p, CUTOUT F; always on, no switch; Aurora tells the host by
  `AURORA_FEATURE_NO_GX`): the reader (`gfx/gfx_dev.c`) passes NO GX draw byte to Aurora (a draw command and its vertices are not
  handed over; the recorder still reads them), `gfx: no GX draw passed: ...` at exit. With
  `AURORA_GX_READS=1` the instrument asserts zero GX reads and zero decoded bytes every window: `[gx-reads] NO_GX copies a-b: PASS
  0 GX reads, 0 decoded bytes` or `FAILURE ...` (its sites the line above: THE RUNTIME NET, what still reads the GX path).
- **THE LIST TAKER, CUTOUT E1** (worker nogx5e; `lib/fzr/lists.cpp`, GONE build only, plugged into the record reader by
  `fzr::stream::set_list_taker`): a list the host gives by number (GX_AURORA_DL_DEFINE / _CALL / _FREE) is drawn AT ITS CALL, in the
  stream's order, from a memo keyed by the list's number and the call's layout id: converted once into the retained regions
  (`fzr::mesh_make`, triangle indices from the primitive), spans by vertex format and primitive, each handed UNSETTLED to the claimer
  of the call record's mark through `fzr::gx_draw` (the claimed dispatch: the game's order across parts holds). A mark no engine
  takes unsettled, or a span given back, is drawn by the immediate route from the call's record (`rec_read::draw_packet` per draw).
  Not drawn = `rec::fallback("lists.cpp call: ...")` by cause (a FAILURE under NO_GX). Line every 300 stream frames: `[fzr-lists]
  ... list calls N, drawn at the call N (spans, GX draws), ... NOT DRAWN: ...` and `spans by the mark's kind (engine / immediate)`.
  Open: a list with a draw of another vertex format than its first (its VAT row is not in the call's record) is not drawn, counted.
- **A HOST PACKET's record for its own draws** (nogx5e): `gx::texture::bind_by_id` accepts a kind-2 record (the texture set in force
  at the packet), and a packet of lines / points takes its own line mode's form (`aurora_present_rec_draw` kind 2): the burners' /
  effects' packets drawn by `rec_read::draw_packet` (`AURORA_FZR_PACKET_REC=1` in the RUN build) get their textures and their lines.
- **The motion blur in the GONE build** (nogx6c, fault (b)): the blur's true-frame numbers (redraw.cpp `motion_true_frame`: the
  fields, the cut, each noted draw's "picture before") come from the redraw's NOTES. In RUN the GX path notes every draw it decodes;
  in GONE nothing did, so (1) the held notes were empty in every frame and an empty list read as "no frame before": a cut every true
  frame, the blur's scale 0 (`AURORA_TEST_MBLUR_LOG=1`: `[mblur-true] ... cut 1` in 281 of 281). Now "no frame before" is "no
  frame held yet" (`s_heldAny`). (2) The immediate route's own draws are noted from their form and record (rec_imm.cpp
  `note_route`: the key's position attribute and stride, the form's block place `ShaderInfo::gbAt`, the matrix by
  `fzr::note_values`), so effects, streaks and the burners' quads move as in RUN and the camera comes from the notes by the GX
  path's own rule. The engines' batches need no note (their slots carry their own motion, batch.cpp `core_upload`). Loop Cross
  exact 900 2560 against RUN everything on (166fc173): copies 300, 600, 750 equal, 450 186 px in 3 tiles (an effect line over
  a machine's edge, box 1120,1136-1168,1184: open). A camera from the list calls' records instead was measured worse (not kept).
- **The claimer's taker and the one cull rule in the GONE build** (nogx6h): (1) the record reader hands a CLAIMED record to its
  claimer's taker (`imm::take_record`, with the Facts: the form's key, the block's bytes, the TARGET the reader set, the projection's
  kind; rec_imm.cpp `draw_placed`), and a merge to its span taker (`imm::take_span`, new): before, it drew by `draw_key` alone and
  the HUD's HDR coverage was never told (`[fzr] hud: ... 0.0 told`), so the portraits' see-through windows showed the guess's flat
  SDR 136 where RUN shows the HDR world (owner data, Loop Cross 750, box 208,912-320,976: now within 1/255 of RUN). (2) A part's
  packet of vertex bytes (`rec_read::draw_packet`) follows the same cull as immediate records and list calls (`stream::culls_mark`:
  a frame left out, a mark kind the layer culls): not drawn, no note. (3) A test: `AURORA_TEST_CAMERA_LOG=COPY` prints that true
  frame's camera and each note's match (`[cam-log]`) and the route's kind-8 draws noted around it (`[cam-route]`).
- **Who drew a pixel's motion: AURORA_TEST_NOTE_PAINT** (nogx6j; GONE build only; a test, off by default; read it with the
  `AURORA_MBLUR_SHOW=5` velocity view, nogx6i's patch: `~/projects/pn-nogx6j-out/mblur-show-2to5.patch`, not in the tree). Each noted
  draw's "before" is its own projection shifted so its velocity names it: |x| = 3 x its mark's kind, |y| = 8 x its record kind (0 the
  route's own record, 1 a packet's, 2 none) + 2 x its matches in the frame before; the engine's slots with no "before" get |y| about 30,
  x 0 (batch.cpp). A see-through draw's velocity is scaled by its coverage (the spark below: about 1/8). `AURORA_TEST_CAMERA_LOG=COPY`
  now prints every note (no 600-line cap: that cap hid the 2D queue's 79 notes at the frame's end) with its record kind (`rk`).
  Found with it (Loop Cross 450, the box 1120,1136-1168,1184): the line there is a kind-6 effect spark drawn by the route from its own
  record, perspective, with no "before"; it is a new streak every frame (shots 449 / 450 / 451). RUN moves it as the world by its
  camera (a HUD span, about the identity): (-0.875, +1.19) px; GONE gives it none (the rule "a draw with no before has no motion").
- **The reader's place: stores hold what a record in flight names** (nogx7; `lib/fzr/rec.cpp` top, `rec_imm.cpp` Ring): the writers
  table rows at their draws and the reader reads a record when its frame reaches it, which in paced play can be hundreds of frames
  later (the menu demo's cold start: 569-1800 frames waiting). Every store that lets parts go (the values' arena, the texture-set
  table, the immediate records' vertex and values stores, their frame-ends table: 4096 slots) stamps a part with the frame being
  recorded and lets it go only once the reader has read past that frame (+8 for a view's piece): `rec::frame_handed` (aurora_present_frame),
  `rec::frame_fed` (the present thread's feed), `rec::read_through` (pipe.cpp drain). Until then the store GROWS (counted) and gives
  the growth back to the system once read past (freed by the reader after its drain). A build whose reader never says its place (RUN)
  keeps every bound as before. The line every reader window: `[fzr-rec] (nogx7) rows held for the reader: ...` (behind now / at most,
  buffers made / grown, taken back still named, lost, gone, given back) and `[fzr-rec] (nogx7) the immediate records' stores held ...`.
- **THE COPY COMMAND FROM THE RECORD** (worker copy1, CUTOUT M4; Aurora `lib/dolphin/gx/GXFrameBuffer.cpp`, `copy_rec.hpp`,
  `lib/fzr/part_copies.cpp`, `lib/gfx/recording.cpp`; the record is rec9's: each copy command's registers, part 13 op 6 in
  front of its BP 0x52). `AURORA_FZR_COPY_REC=1` (off by default; needs the ids in the stream: `AURORA_FZR_REC_WIDE=1` or
  `_CHECK`): the texture copy, the display copy and their clears are made from the COPY / CLEAR record (`rec::copy_now`),
  every copy by one rule; the copies part's viewport / scissor and clear, the frame's first clear and viewport, and "is this
  a copy target" (the redraw cut) from the newest record's TARGET and THE CLEAR RECORD (`rec::copy_newest`, `copy_at`). A copy
  with no record is made from the GX state as before, counted. `=2`: and every member compared with the GX state's:
  `[fzr-copy] copies from the record (copy1, ...): N copies (M to the display), K made from the record; no record: ...;
  P members compared with the GX path's: differed 0 (...)` every 300 display copies. Compiled with `AURORA_GX_STATE_GONE`
  (the GX path gone: nogx0's probe, F) only the record exists. Proof: fzr2/handbacks/copy1.md.
- **fzr textures by id** (Aurora `lib/gx/texture.cpp` `byid`, CUTOUT M3; `AURORA_FZR_TEX_BY_ID=1`, off by default; needs the
  TEXTURE record's feed, e.g. `AURORA_FZR_REC_WIDE=1` with the ids in the stream). A sampled map's texture is resolved from the
  draw's TEXTURE record (`rec::record_newest()` of a draw, layer 0; `rec::textures_for`): the record's registers, the texels at
  its address, the palette from its own source (`recomp::resolve_tlut_at`), a copy at the address from texture.cpp's own table of
  copies; then the same content-keyed caches as the GX path (the same handle). Kept by the record's `resolved` id (registers +
  palette load serial + last copy serial + the content serial of the CPU writes told): a write or a reload makes a new id. Where
  the record cannot stand (another layer, a list call's inner draws, a host packet, no row) the GX path's resolve as before,
  counted. The draw routes ask `gx::texture::bind_by_id(map, bind)` (the engine's take, the sprite engine's quads, `texture_of`).
  `=2` checks (both; the GX path's kept), `=3` audits (both; the record's drawn): `[tex-id] (tex1) resolve by id (...): a frame
  N maps from the TEXTURE record ... checked N: differed 0` every 300 frames. `AURORA_FZR_TEX_BY_ID_LISTS=1` (unproven): a list
  call's inner draws by the call's record too. Proof: fzr2/handbacks/tex1.md.
- **fzr shadows** (Aurora `lib/fzr/part_shadows.cpp`, part 6, always on; host `gfx/gfx_fzr_copies.c`:
  op 1 MESH of part 6, and `sim/sim_rules_picture.c`: `sim_fzr_shadow_mesh`, the decal's `MARK_SHADOW_DECAL`). What
  the game draws for a machine's shadow, all under the SHADOW mark (shadowmap.c): (1) the silhouette's picture
  (CarShadowPreRend fn_1_568F8: the body's meshes drawn flat, green, unlit, replace, depth written, under an orthographic 6x6
  box into the 128x128 corner; once a machine, again after a cut: about 250 strips a machine); (2) its copy into the machine's
  64x64 I4 texture (the copies part's target, `what` 3); (3) the decal (fn_1_571E8: one quad of 4 vertices x y z s t a
  machine in the sorted translucent flush, colour C0, alpha the silhouette's, alpha compare above 79, blend INVDSTALPHA +
  DSTALPHA: its strength is the alpha the course wrote, so the game's order around it is kept; depth LEQUAL or, nearer
  than 6.1, ALWAYS; never written). The part tells the three apart and hands each to its engine: the decal to the sprite
  engine (`sprites::settled`), the silhouette's meshes to the model engine (`models::take` of the mesh the host tells:
  mesh_draw's `sim_fzr_shadow_mesh`, sent while the part is on). No shader is written for either: both are GX states at the
  draw (the game's mesh hook fn_1_56724 leaves the GMA material out, so the model file describes the wrong material), the
  generator's forms. WHAT IS CLAIMED follows the steps, because a claimed draw given back never merges (the mark claimed
  whole with no engine taking the meshes pushed 7398 GPU draws in the frame that makes 30 silhouettes, against ~800):
  by default (`AURORA_FZR_SHADOWS_STEPS=2`) the part claims the decals ALONE, told by the mark's bits 16-23 (the host marks
  the road decal `MARK_SHADOW_DECAL`; `Hooks::claimBits16Kinds`), and the silhouettes' draws stay the GX path's whole, merged
  as with the part off (the same GPU draw count); with bit 0 (`=3`, a trial) the mark is claimed whole, its lists retained and
  each silhouette draw offered to the model engine. Today neither engine takes its draws, so the picture is the GX path's:
  the sprite engine has no class for a shader with an alpha compare (it takes generated materials next), and the model
  engine gives every silhouette draw back as "not retained" (the pass runs once, at the first frame a machine's lists are
  seen, before anything retained them; behind that stand its gates for an orthographic projection and a material from the
  GX state). `AURORA_FZR_SHADOWS_LOG=F0-F1` (each claimed draw of those stream frames with the GX state the game set),
  `[fzr] shadows:` (seen, drawn, given back by reason, meshes told, what is claimed), the sprite engine's `[fzr] shadows
  own:` and, with bit 0, `[fzr] shadows models:` lines with `AURORA_PART_STATS`.
- **fzr immediate** (Aurora `lib/fzr/immediate.hpp`; fzr batch 6; no mask bit of its own: its clients' switches turn it on,
  all off by default). THE ONE ROUTE for draws that are not retained: a settled GX draw of the frame's own vertices (a
  GXBegin run) drawn by the GENERATED form of its GX state (`gx::create_pipeline_gen`) with the route's own head: the
  vertices where the GX path put them in the frame's vertex buffer, the record = the draw's own GX uniform block in place
  in the frame's uniform buffer (bound once as a storage array), the textures = the GX path's texture group of the draw
  (any map: host textures, copies), one head word a Draw in the frame's storage buffer. A draw the GX path would have
  merged into the one before (the same state) is appended to the open Draw by an index list, in the game's order.
  Nothing is written a case. Clients: our menu (`AURORA_FZR_MENU=1`: part_menu.cpp claims VIEW with bits 16-23 == 0),
  the game's 2D (`AURORA_FZR_HUD_IMM=1`: QUEUE2D + FLAT; `=2`: HUD 8 too; each taken draw is told to the HDR step's known
  coverage by its own GX record, so the HDR rule's picture is unchanged; while coverage is asked a merge is its own
  Draw), the shadow's decals (part_shadows.cpp's decal step, `AURORA_FZR_SHADOWS_IMM=0` to turn it off there). Given
  back, counted by reason in `[fzr] NAME imm:` (`AURORA_PART_STATS`): lines / points, soft cards, indexed arrays, an
  alpha pass first, a form the device refused. A form's pipeline is built at its first draw, blocking (counted with its
  ms in the line). Tests: `AURORA_FZR_IMM=0` (the route off: every client gives back), `AURORA_FZR_IMM_DUMP=N` (WGSL),
  `AURORA_FZR_IMM_BUNDLE=0`. Proof: fzr2/handbacks/imm.md.
  Its ENTRY takes a RECORD (`imm::draw(Part, Record, FormMaker)` / `imm::extend(Part, Span)`: a span of the frame's
  vertices, the form's id, the target layout's id, the layer, the values record's place, the textures' group), the shape
  of fzr2/RECORDER.md's IMMEDIATE DRAW; `draw_frame_vertices(GxDraw)` / `extend_frame_vertices(GxExtend)` are the GX
  ADAPTER in front of it (the only reads of the GX path's settled draw), so a recorder can feed the entry directly.
  The route against the sprite engine on the same claimed draws (an in-run A/B, since removed): fzr2/handbacks/imm2.md.
  THE CATCH-ALL (`AURORA_FZR_IMM_ALL=1`, off; fzr batch 7, imm3): every draw of the frame's
  own vertices no part takes is the route's (Aurora `Part::All`, bit 13): a kind no part claims and none
  observes, a draw its claimer gave back (settled or not); the core's dispatch asks only "claimed (and drawn)? retained?". A
  retained list's draw stays the GX path's (the engine's), and so does an observed kind's (its observer is promised the GX
  path's draws); both counted in `[fzr] imm all:` with AURORA_PART_STATS beside the route's reasons; the measure
  `[part-stats] the GX path drew itself a frame: N GX draws; KIND n`. `AURORA_FZR_IMM_ALL_KINDS=MASK` (a test: only those
  mark kinds taken, to find a fault by halves). Proof: fzr2/handbacks/imm3.md.
  Since imm4 (fzr batch 9): OBSERVERS NEVER BLOCK DRAWING: a kind a part only watches (`Hooks::observeKinds`: the scene part's
  kinds with its drawing off, the burners' and effects' own mode, the menu's view kind) is the catch-all's too; the observer
  is shown each draw first (`fzr::taken_observer`; a merge the route took comes with `GxExtend::into` null), then the route
  draws it. So the burners' and effects' other quads (they come back through `fzr::gx_command`) are the route's. The route
  takes INDEXED ARRAYS (gx `GenForm::OwnArrays`: the Draw's head is 16 words, the 12 array starts after the 4) and LINES AND
  POINTS (`GenForm::LineHead`: an instance a line, one word a line after the head). What the GX
  path still draws with everything on is retained lists only (the engine's).
  Since imm5 (fzr batch 10): `Part::All` is 12 (engine4's d2bca61c56; 13 is the sweep's test part and the recorder's packet
  number). ONE ROUTE FOR THE HUD: with `AURORA_FZR_IMM_ALL=1` and no
  `AURORA_FZR_HUD_IMM` set the 2D part runs as `AURORA_FZR_HUD_IMM=2` (`=0` / `=1` stay switches). The
  burners' and effects' quads and line strips were measured by the route (handed back as GX commands, the catch-all's)
  against the instanced classes on the same draws (an in-run A/B, since removed). The scene
  load's mark reaches a body the route draws the GX path's way: a taken draw keeps its redraw note, so redraw.cpp's
  `load_mark` writes the mark into its uniform block's motion projection, which the route's form reads in place (no slot,
  so no slot code). Proof: fzr2/handbacks/imm5.md.
  Since imm6 (fzr batch 12): AN OBSERVER TAKES THE ROUTE'S RECORD: `Hooks::observe(const imm::Record&, const imm::Span&)` and
  `observeExtend(const imm::Span&)`, given the Record the route's adapter makes of the settled draw (`imm::record_of`, the
  same one `draw()` gets); what an observer may ask of its ids (the form's state, the first texture, the projection) is
  `imm::facts`. Only the burners' classes' teacher and the HUD coverage keep the GX draw beside it (`observeGx` /
  `observeExtendGx`). The HUD line counts apart "before the HDR step is open" and "after it without HDR coverage".
  On Options the effects' "not of this shape" (~410 a frame: the effect mark's own GX draws, not the host's quads) are the
  catch-all's: the count's line is 0.0 there. Proof: fzr2/handbacks/imm6.md.
  Since cut2d1 (the cut-out's 2D column): THE TWO GX READERS TAKE THE RECORD TOO. The burners' / effects' classes' teacher
  (`sprites::learn(Record)`) reads the Record's span and the form's own state (`imm::facts`: its config and vertex layout), keyed by
  the form id; the HUD's HDR coverage (`hud::Rec`) holds the Record's span, index list, values' place, texture group and head words
  (no replayed GX DrawData; `imm::facts` adds values bytes, viewport / scissor, range fog's place, `piece`). Test switches, off:
  `AURORA_FZR_IMM_REC_LEARN_CHECK=1` (line `[fzr] sprites learn check`) and `AURORA_FZR_HUD_COVER_CHECK=1` (`[fzr] hud cover check`)
  compare each with what the GX draw gave: `differed 0`. Proof: fzr2/handbacks/cut2d1.md.
- **fzr scene models** (Aurora `lib/fzr/part_scene.cpp`, bit 7, always on; `gfx/gfx_fzr_scene.c`;
  ~/projects/fzr2-scene/README.md): the GMA models that are neither the course nor a machine, drawn by the course part's model
  engine (Aurora `lib/fzr/models.hpp`, one Engine a part; `fzr::material`; the core's batches). The split is by draw mark:
  COURSE (the whole course loop fn_1_9BBE4, the sky and the venue backdrop included) is the course part's; OBJECT (the things
  with an object slot: animated placements, Meteor Stream's meteors and sky, the starter), SCENERY (StageDisp, PhysObjDisp,
  Story's set pieces) and SCREEN (P1's marks, bits 0-7 which: 1 the menus' backdrop, 2 Time Attack's course preview and the
  select pictures, 3 between races, 4 the load plate, 5 Customize's room) are this part's. Host: at object_slot's place
  (sim_rules_picture.c `sim_fzr_scene`, after the slot is given) a thing with a slot is told as op 1 PLACE (sort, slot, the
  thing's address = its stable id, R+8, R+0, R+0x2C, mtxA); at the mesh draw fn_800789D8 under those three marks
  (`sim_fzr_scene_mesh` in `mesh_draw`, beside the course's `sim_fzr_mesh`) op 2 MESH (model, mesh, layers; zeros at its end).
  Aurora: OBJECT and SCENERY are claimed and handed to the engine (`models::take`); each OBJECT draw's motion class is its
  object slot's (`models::object_slot`, so pictures between move it as the GX draw) and its instance key is its thing
  (`models::object_key`: its "before" is its own slot of the frame before, never a guess by position). What the engine does not take (no told mesh: the meteor streaks, which are sprites; a material it cannot make)
  is given back to the GX path. Their lists are retained as the course's.
  The claimed kinds come before the GX settle (`Hooks::unsettledKinds`; the engine
  takes them since aurora/fzr3-course 1da0fbccc0; pictures pass on Meteor Stream and Port Town);
  SCREEN is claimed too and the engine draws every sub-kind. Tests (off by default), bisecting a picture
  fault per draw: `AURORA_FZR_SCENE_MESHES=LO-HI` (hex mesh header addresses: only those go to the engine),
  `AURORA_FZR_SCENE_DRAWLOG=F0-F1` (each claimed draw of those stream frames: mark, mesh, translation, channels, TEV stages,
  texgens, blend, taken or not; and each PLACE's mtxA). `[fzr] scene:` lines with `AURORA_PART_STATS`: slots told,
  GPU draws observed, the material cover and what the engine drew; the engine's own `[fzr] fzr scene:` lines with
  `AURORA_FZR_COURSE_LOG=N`. `APP_FZR_SCENE_LOG=N` (a measuring tool, no part needed): every N frames a `fzr scene:` line of
  the course loop's placements by how they move, by route, sharing a scene object, and the models drawn most by name.
  Picture check (--exact, 2560x1440): Meteor Stream and Port Town pass. Multiplex's one failing copy (450) is the GX path's
  own motion, not the part: two halves of one object at the same place (object slots 6 and 7, mirrored) tie in redraw.cpp's
  `apart()` (translation only), so the GX path gives one half the other's rotation as its "before" (a false smear); the part
  keys them exactly. With a rotation tie-break in `apart()` the pair passes (fzr2/REQUESTS.md 17:38, the core's file).
  Without motion blur part on == part off byte for byte there.
  Known open: the in-run A/B (blocks of 60) is about neutral on Meteor Stream and costs on Port Town (every object a different
  mesh: items, not instances).
- **fzr geometry at load** (Aurora `lib/fzr/geom.hpp/.cpp`, `AURORA_FZR_GEOM=1`, off unless set; `gfx/gfx_fzr_geom.c`,
  `sim/rule-sites-geom.tsv` + `sim/sim_rules_geom.c`; ~/projects/fzr4-geom/README.md; native-render fzr2/INTERFACE.md "geom"): the
  game's model geometry known to the renderer from its load to its free. Rule rows (read only) at the model file's set-up
  fn_80078DA8's end (every loader ends in it: fn_80070F44 a file, fn_80071044 the sound memory, fn_80071100 memory) and at its
  free fn_800711A8's entry tell each GMA as a packet of part 9 (LOAD / FREE: the race's memory and the file header's address);
  `sim_rules_geom.c` keeps the files loaded now in a table of the host's own; they are told only from the race shown (a worker's
  writes are dropped and a background instance's stream reaches no one: the Garage's instance, which loads the menu's and the
  Garage's machines, the CHOOSE stills and the parts' thumbnails into presentation memory; a course switch's coming race; a
  view), at its next load, free or mesh draw (the mesh draw fn_800789D8's row: before any draw of a model reaches the stream), so
  files loaded before Aurora started or in another instance are known before they are drawn. A file in presentation memory
  (one block at the same guest address in every arena) is known by its guest address whichever instance loaded it and whichever
  race draws it. A race's memory freed whole (`sim_arena_close`, a course switch's old race once Aurora has decoded past it)
  frees every file it loaded (`sim_geom_arena_gone`): the game frees none of them itself there. Aurora converts each file once: every mesh's display lists (the game's own walk: the two
  lists, the stitched pair) into ONE vertex pool (the lists' GX vertex bytes as they are, what `material.cpp`'s fetch reads) and
  ONE index pool (uint32 triangles, the GX path's own), with a stable id a mesh (`geom::find` by what the MESH op carries,
  `by_id`), freed with its file; pools and tables grow, nothing is keyed by a name. Models with skinned or effect vertices
  (attributes 8, 0x10) are counted, not converted. A STITCHED model's (attribute 4: each vertex names a matrix slot 1..8 by its PNMTXIDX)
  slots are what the game's uploads LEAVE in them (worm-1, `sticky_bones.hpp`): the model's table (fn_80078C28), then mesh after
  mesh its own table (fn_80078BC4 at fn_800789D8's start) and its stitched pair's; an entry 0xFF loads nothing, so the slot keeps
  the bone the mesh before loaded. `Mesh::bones[1]` / `[2]` hold the result per mesh and `bones_of` (models_draw.cpp) binds them.
  Before worm-1 a 0xFF fell back to the MODEL's table: on the disc 13 of the worm's 28 lists (Sand Ocean's WORM_SKL0, courses 25
  and 26) and 2-20 lists of every close-up pilot (chara/*_500, *_1000 and the story hands) drew parts on another bone. Each
  stitched list's named slots are kept (`List::slots`); a list naming a slot that holds no bone of its model (at the load) or one
  the palette lacks (at the draw) is counted and THE HELD CHECK fails on it (`[fzr] geom:` line: stitched lists, of them naming a
  slot with no bone). Nothing draws with it yet (the model engine takes it next). `[fzr] geom:` line
  with `AURORA_PART_STATS` (files, models, meshes, bytes, loads, frees, the stream thread's load time), `AURORA_FZR_GEOM_LOG=1` a
  line a file. `AURORA_FZR_GEOM=check`: rows at the mesh draw fn_800789D8 tell each mesh drawn (op MESH) and every GX draw between
  is compared with the mesh's conversion, vertex bytes byte for byte (`gfx::staged_verts`) (`[fzr] geom check: N meshes compared,
  N equal, 0 differ, 0 drawn but never registered`: Loop Cross with the menu, two course switches behind it, the Garage's CHOOSE
  and stand). `AURORA_FZR_GEOM_LOG=1` also prints the tables' sizes after each load and free. The switch turns bit 9 (`fzr::Part::Geom`) on.
- **fzr course and materials** (Aurora `lib/fzr/part_course.cpp` + `lib/fzr/models.hpp/.cpp` (the model engine) +
  `lib/fzr/material.hpp/.cpp`, part bit 0, always on; `gfx/gfx_fzr_course.c`; ~/projects/fzr2-course/README.md;
  native-render fzr2/INTERFACE.md "material"): the course's retained lists drawn with OUR OWN WGSL materials made from each
  mesh's GMA records (mesh header + layer records: kinds Plain, AlphaMask, Reflection; GX per-vertex lighting of the colour
  channel and GX_ALPHA0, and fog in the shader; no TEV emulation). The rule rows `mesh_draw` / `mesh_draw_end` at the mesh
  draw fn_800789D8 tell each mesh drawn under the course's mark (op MESH); the course's GX draws are claimed, and a retained
  list's draw inside a told mesh whose material is ours is drawn by the model engine (an `fzr::Engine` a part: `models::make /
  mesh / object_slot / take / flush / frame_end`; the scene part uses the same engine); anything else is given back to the GX
  path (`[fzr] course` line with `AURORA_FZR_COURSE_LOG=N`: the reasons and categories; the line's timing runs only then).
  The course's draws are claimed BEFORE the GX settle (`Hooks::unsettledKinds`: no pipeline find, bind groups or uniform
  block for a draw the engine takes): the engine resolves each layer's texture
  itself, from the mesh's learned bind while gx `use_raw_slot` holds, else through the texture path. It draws on the core's
  batches from the first frame end (the vertex buffer is `fzr::gx_vertex_buffer()`): an instance is a slot (its model-view,
  motion class World or the object slot's) and 21 vec4 of data (normal matrix, the layers' texgen matrices, colours, lights,
  LOD biases, its frame record: the projection of the frame before and the fog, shared by the frame's instances), a batch per
  place between given-back draws in the game's own order (`AURORA_FZR_COURSE_SORT=1` groups proven-opaque draws by mesh).
  State-less draws (one Draw a mesh, in the game's order; what an item still sets is counted by the `[fzr] course count`
  line with `AURORA_FZR_COURSE_LOG=N`: items, distinct pipelines and groups, the sets recorded, the sets left were each
  recorded only on change, and what a pipeline change differs in): the SAMPLERS are a fixed set, one group layout of 16 for
  every batch pipeline, a layer's sampler picked in the shader by 4 bits of the instance record; a course has more than 16
  (Loop Cross 24), so the set has pages of 16 (a draw's samplers in one page) and a LOD clamp at or past the texture's last
  mip counts as none. The pixel stage reads only its
  three values of the record and the vertex stage reads a float from one word of the vertex bytes
  (`AURORA_FZR_MODELS_FETCH=0`: the old way; the byte-wise fetch cost ~0.15 ms of GPU a
  picture). The CULL MODE is data: the pipeline culls nothing and the pixel stage drops the faces the game culls by two bits
  of the record, so a mesh's two lists (DL0 culled front, DL1 back) share one pipeline (against a
  pipeline a cull mode, Loop Cross: pipeline sets 203 -> 121 a frame, the part's draws 364 -> 292 us a picture between).
  TEXTURES go through the core's texture table (`lib/fzr/table.hpp`): a texture word a layer in the instance record (the
  layer in its pool class's array and the class's place in the table), so an item names no texture group; the table is
  group 1 (`BatchItem::table`), the sampler page group 2, the vertices group 3, and `table::layout()`, the one sampler
  layout and the vertex layout are the same three objects for every material: ONE pipeline layout for every batch pipeline,
  so a pipeline change keeps every group bound. The table's Array form (`AURORA_GPU_WIDE_BINDINGS=1`) binds it once a
  bundle; its Classes form (the default device) where an item's class triple differs from the item before. A draw whose
  textures the pool does not hold (EFB copies, dynamic or replaced textures) keeps
  its own texture group on ONE texture layout of three places whatever its layer count (unused places a 1x1 texture): a
  second pipeline layout, met only at those draws. A table holds as many classes as the device gives a stage sampled
  textures (48 on the owner's PC; Loop Cross's course has 46, Big Blue's more): the engine makes one more table when a
  draw's classes find no room, the same layout. A material makes the pipeline of the form its draws take, never both
  for nothing.
  `AURORA_FZR_MODELS_ONELAYOUT=0`: a texture layout a layer count, as before. What an item still sets: its pipeline where
  the shader or the blend differs. The part declares the course mark's lists retained (`Hooks::retainKinds`), so it
  draws in Classic too.
  Batch 5 (generated materials need it of the engine): NO draw is given back as "still compiling": a batch pipeline not
  made yet is asked at the flush (`fzr::pipeline_need`).
  THE MAKERS (lib/fzr/batch.cpp): every fzr pipeline is made on the core's maker threads from ONE queue: what is
  registered or prepared ahead (the seed's sets told ahead, the kept list) in the background, below normal, in the order
  asked; a draw's need moves its pipeline to the front at once (one maker serves only the front, at normal priority; a
  maker already at work on it is raised); the generator's and the immediate route's makes take `fzr::PipelineTurn` (one
  error scope at a time, a draw's ask first). WHEN A DRAW WAITS (`fzr::draws_wait_for_pipelines`): in lockstep and
  draws-blocking runs (`AURORA_TEST_LOCKSTEP=1`, `AURORA_DRAWS_BLOCKING=1`, the host's draws-blocking command: every
  picture compared) until made, as before; in play NOT AT ALL (a bound of 0 us): the items of a pipeline
  not made are left out of that frame and drawn once it is made, as the GX path leaves out a draw whose pipeline compiles
  (a per-pipeline bound of 2 ms drew 29-36 of 892 cold menu-demo frames). The immediate route's forms the same way in
  play (made on the makers, "its pipeline being made" in its line). The engine's line says it: `pipelines WAITED FOR at a
  draw ...; asked to the makers' front N, not made within the bound N (items left out of a frame N)`; a wait of 20 ms or
  more is told with its cause. Background makers: a quarter of the CPU threads, 2-4.
  A form a draw first needs goes on the kept forms list then (the seed's too), so the next start feeds it first.
  THE HYBRID (nogx6u: a draw whose form was not made drew by an uber twin) and the uber form are DELETED (render1 step 10,
  the twins' deletion): every form is made up front, and one missing after the lift is left out, counted and told.
  NO MAKERS' TURN BY DEFAULT (nogx6v, main's (c)): Dawn's error scopes are PER THREAD in the Dawn linked here, proven by our own
  test `port/native/render/tests/dawn_scopes` (build.sh OUT; `dawn_scopes.exe` on a D3D12 device, no game: a scope pushed on
  thread A gets NoError while thread B's error goes uncaptured; B cannot pop A's scope; 8 threads x 300 rounds of push / make /
  pop, buffers and shader modules: 0 mismatches -> `dawn_scopes: PER THREAD`; RESULT-rtx4090-d3d12.txt), so every maker makes
  side by side under its own scope.
  THE COVER (nogx6v, main's (a): every pipeline a screen needs made BEFORE it shows; batch.hpp "THE COVER"): fzr has its say
  in the start's veil (`gfx::set_veil_ready`): the veil lifts only on a true frame the GX path's count calls whole AND with
  nothing of fzr's left out of a frame since the frame before AND nothing on the makers
  (the screen's told-ahead sets and kept forms, every pipeline its draws asked). While it holds
  for them `aurora_present_veil` returns 3 and the host's cap is 45 s instead of 5 (`APP_VEIL_MAKING_CAP=S`); frames go on
  under it (no wait anywhere). Counted from the first shown frame: the engine's line ends `THE COVER: lifted at N ms (N
  pipelines made under it, N true frames held for fzr's); AFTER IT LIFTED: items left out N, pipelines
  made N`; `[veil] shown ... held for fzr's pipelines N ms`. Later starts make the kept forms from Dawn's cache on disk (no
  shipped compiled blobs).
  THE COVER WAITS FOR WHAT WOULD BE LEFT OUT (nogx6y): every form, the immediate route's and anything left out; a form
  for a LATER screen (batch.cpp `g_later` / `g_frontLater`) is made after everything it waits for (`for a later screen, not
  made now N`). The stand-ins (the uber twins) are deleted (render1 step 10). Every item left out after the lift is
  told with its drawer, form or pipeline and cause (`[fzr-core] THE COVER: left out after it lifted, at N ms: ...`, the
  first 48; `fzr::pipeline_told`).
  A LAYOUT AHEAD (nogxF, main 2026-11-22: "a picture setting takes effect only once the new layout's forms are made"): the
  owner's first run of this build left 111,319 draws out after Anti-aliasing and Motion Blur were changed in Options (each new
  target layout's forms were made with nothing held: the cover is the start's alone). Now, where fzr alone draws, the
  presenter's change of MSAA / the motion target (`aurora_present.cpp` apply_settings) first asks `fzr::layout_ahead(scene
  now, scene then)`: every core pipeline known for the scene's layout is queued for the new one, the route is asked for the
  new layout (gpu-1 piece 4: the motion target is no attachment of the scene's layout any more, so Motion Blur on or off is the
  same layout and changes no pipeline; `imm::layout_ahead`: its kept, stock and met forms and the sets
  told ahead, taken at its next flush on the stream thread), and the change is made when `fzr::layout_ahead_waiting()` is 0:
  the picture stays as it was meanwhile, no cover, no ring, nothing waits in a frame. Bound 90 s (`FZR_LAYOUT_WAIT_AT_MOST`),
  then the change anyway, said with `!!!`. Lines: `[fzr-core] A LAYOUT AHEAD: target ...`, `[fzr-imm] A LAYOUT AHEAD: ...`,
  `[aurora-present] A LAYOUT AHEAD: MSAA n, motion target on|off: fzr's forms made after N ms`. The test:
  `AURORA_TEST_PICTURE_AT=COPY:MSAA:MOTION[,...]` (the asked MSAA and motion target from each copy on). NOT done: HDR's and
  per-pixel lighting's changes (`prepare_look`: a format or a look, the same hole).
  THE UP-FRONT PREPARATION (nogx10; the owner 2026-11-22: every shader prepared up front, behind one preparing screen, and kept):
  it is always on. At the host's first named set, EVERY named set of the seed (32-33 sets, ~1,940 distinct GX states) is told to fzr's sink:
  the engine's generated forms and, by default, the route's too (`AURORA_FZR_PREPARE_ROUTE=0`: the engine's alone, main's (A); with
  it a warm start met 1,527 route items it had never made), every job holding THE COVER. The route also reads a stock list
  `fzr_seed_imm.bin` beside the program (a kept list from a walk). The engine's forms come from the disc walk (lib/fzr/disc_walk.cpp walk_gma), each mesh's set-up run with the
  defaults and again for every runtime state the game draws it with, BY RULE from the disc's records ("THE RUNTIME VARIANTS BY
  RULE": haze, Big Blue's hook, scene alpha, silhouettes, Sand Ocean, emblems, and the machines' ghost pass: fn_80074A60(4, 1)'s
  additive blend, with the scene alpha for a 0x100 mesh; ghost-1: +92 forms, none made after the lift in a 30-ghost race). THE PREPARING SCREEN: the cover plus one thin ring at the centre
  (faint track, white arc = jobs made / asked), drawn only while veiled and preparing, now with the words "Preparing graphics" under it, by the ring's own pass
  (`lib/vk/ring.cpp`, render1-vk39: ImGui is gone from the renderer, the same triangles and glyphs). Measured
  on this PC (load 3-7): ~3,040 jobs, all made by 56-61 s cold (the host's 45 s cap lifts the cover first), warm the cover lifts at
  3.7-10 s. The cover line says `THE RUN'S MAKES: N asked, M made, the last ended at T ms`; the record fallbacks after the cover
  are counted apart (`AFTER THE COVER PASS 0`). A DRAW READ IN PLACE IS A DRAW (gfx_dev.c draw_in_place): a display list read in
  place (not by number) gives each draw the pipe's rule; under NO_GX its GX bytes never reach the stream (the coming race's
  warm-up, layer 2, reads every list in place: its draws are now recorded as ids and not drawn; its picture is never shown).
  THE START GATE, ONE BAR, THE FADE-IN (nogxD2, the owner's findings on nogxB2's try): the game stands while the preparing screen
  holds. app_main.c start_gate, at the demo's start hold: while `gfx_prepare_waiting()` (aurora_present_prepare_waiting: the cover
  holds and fzr's makers or the other target layouts still have work) the host turns only its window and hands the presenter frames
  of the cover alone (`aurora_present_idle_frame`); the race, its clock and its sound go on from the same frame once every pipeline
  is made (`start gate: the game held at frame N` / `open after T ms`). `APP_START_GATE=0`: off (the race runs under the cover, as
  before). Nothing of the preparation reads the game's stepping (same pipelines made, 0 after the lift, cold). While the gate holds
  the draws' own maker makes preparation jobs too. THE RING IS ONE BAR: made / whole, whole = the jobs asked + the other layouts
  left (other_layouts tells their count, `ONE BAR: N other target layouts planned`) x the largest layout's jobs; at most 5% until
  the drawers' forms and the layouts' plan are told; the shown fill never goes back (`ONE BAR: the ring at N%`, every 10%). THE
  FADE-IN: after the lift the cover, ring and words are drawn over the picture at 1 - ease(t / 180 ms), ease = cubic-bezier(.2,.8,.2,1)
  (`AURORA_PREPARE_FADE_LOG=1` a line a picture); no blank frame (`THE FADE-IN: ...`).
  The owner's launch as one check: `port/native/app/tools/trycheck.sh TRY NAME [AURDATA]` (trymake.sh makes TRY, trykey.sh reads it).
  GONE MAKES NOTHING OF THE GX PATH AHEAD (nogx6v, main's (d)): the pipeline cache queues no GX
  pipeline ahead (known keys, seed rows, named sets, the screen's list, the prep walk's forms: a GONE run compiled ~3,600 of
  them on 14 threads, never drawn); fzr's forms still come from the same sets through the sinks; a draw's own ask is made
  as before; the walk's forms count as done at the sink, and no "built" mark is written for Dawn's cache.
  So that a form is met at load: the hand-written materials' forms are kept in a
  per-user list (`<cachePath>/fzr_forms.txt`, a Desc a line; `fzr_forms_seed.txt` beside the runtime is read too;
  `AURORA_FZR_FORMS=0` off, `AURORA_FZR_FORMS_FILE=path` for tests) and started at the engine's first draw of the next
  run; generated forms take the list that exists, the seed's named sets (`gfx::set_pipelines_ahead_sink` tells fzr a
  set's GX states when the host asks it ahead). A cold Dawn cache makes a pipeline in 0.15-3 s on the owner's PC, so the
  seed's shader blobs must be built with the parts on. The table holds GX's eight maps a draw (`table::kMaps` 8,
  `BatchItem::cls[8]`; a hand-written material reads the first four) and the engine makes as many tables as the classes
  need (never "full").
  Batch 6: THE GENERATED ROUTE IN FRONT (models.cpp `take_gen`). With `AURORA_FZR_GEN=1` a told, retained mesh's draw is
  drawn by the generated form of its GX state whatever that state is (indirect stages, any blend or compare, no depth, an
  orthographic projection, stitched vertices with the engine's bone set): the form kept with the mesh's list and verified
  at each draw by `gen::same` (one compare), every map the form samples bound by its GX map through the table (up to 8),
  the record of the form's own size filled at the draw, the item's pipeline the form's. A map the pool does not hold (a
  copy, a target, a dynamic texture, a replacement, a first copy not landed yet, no table with room) sends the draw to the
  generator's OWN-GROUP head (`gen::Head::Own`), never to the GX path; the `[fzr] LABEL generated:` line counts it by
  reason (`own group: N a frame`) beside `forms first met at a draw` (a pipeline not made when its first draw came: the
  blocking build). The hand-written materials are a speed layer by switch only: `AURORA_FZR_GEN_HAND=1` (that layer
  first, the generated form for what it gives back). The records' room grows from the
  data (65536 vec4 an engine at first, twice what a frame wanted after a frame without room). The CORE's slots and data have no total (batch 13):
  a reserve that finds no range grows the room there and then (doubled until it fits, up to the device's storage binding;
  the render worker makes its buffers as large before the first draw that carries the size), one line a growth
  (`[fzr-core] the core's room: ...`) and the totals in `[fzr-core] the core's room (from the data)`; the pages walk with
  everything on and a view: slots 16384, data 32 MiB, 7 growths, `no room` 0.0 by every cause.
  Its ENTRY takes a record (`gen_draw(GenDraw)`: geometry, form, layout, values, texture ids) and ONE adapter
  (`take_gen`) in front of it holds every read of the GX draw, `g_gxState` and the PipelineConfig (COMMON "THE RE-AIM").
  ONE seam: the generator's own (gx `GenForm` + lib/fzr/gen.*); material.hpp section 9 keeps only the named sets told
  ahead (`gen_from_gx`, `gen_ahead_take`); the second seam and `AURORA_FZR_GEN_PROBE` are deleted.
  GEOMETRY AT THE FIRST DRAW (batch 7; the core's generic fallback, `fzr::geometry_first`, `AURORA_FZR_GEO_FIRST=0|1`,
  default as `AURORA_FZR_GEN`): a stored list called under a mark a part claims is converted at that first call whatever
  the frame's budget (`AURORA_RETAIN_BUDGET` held lists back for frames: "not retained" in a race's first window) and is
  offered to its part as ONE retained draw before the GX path's note conditions are asked (an orthographic list, the
  shadows' silhouettes, never reached a part before); `GxDraw::list` is the list's own number (+ 1; 0 the frame's own
  vertices) and `listWhy` why a call was decoded. A draw with no mesh told by the host is keyed by its list. Draws with no
  list (immediate vertices under a model mark, e.g. course 17's quads) stay "no mesh": the immediate route's. With
  `AURORA_FZR_COURSE_LOG=N` each engine prints `[fzr] LABEL geometry a frame:` (no mesh / not retained, by reason) and the
  rows met most. The generated records take a second range in the same frame when a frame outgrows the first.
  THE FRAME'S OWN VERTICES UNDER AN ENGINE'S MARK (batch 8; always on): a draw
  with no list and no told mesh is handed to the immediate route IN PLACE, in the game's order (`imm::flush`, the engine's
  pending batch, then `imm::draw_frame_vertices(part, draw)`; merges by the parts' `gxExtend` -> `models::extend`). The route
  reads a settled draw: a part that claims unsettled asks for it settled with `fzr::settled_again(part)` and gets the SAME
  claim's gxDraw once more (`given_back_taker` answers with the asking part; no second claim site). Course 17 (the owner's
  demo course): `no mesh 0.0` (was 120-147 a frame). The generated line's tail counts them (taken + merged, given back).
  THE ORDER RULE of a hand-over (`fzr::ordered`): every part's pending batch is flushed before it (as before an unclaimed GX
  draw), the engine's own batch never passes the route's open Draw (`flush_now` pushes it first), and while it is open
  another part's claimed draw or packet flushes it first. (Without it Meteor Stream's copy 320 had a notch in a light.)
  ROOM BY CAUSE, THE CAP FROM THE DATA (batch 8): `kMostInstances` is the first range's size, not a cap: a frame that asks
  for more instances takes the next range inside the frame (slots + the instances' data, twice the one before, kept);
  a give-back for room is left only when the CORE has none, by cause in the generated line (`the core's slots`, `the core's
  data for instances`, `the core's data for records`), with `instances: most a frame N, room R in K ranges`.
  `Part::All` (the catch-all) is part 12: 13 is the sweep's test part and the recorder's packet number.
  LAYERS AND VIEWS (batch 11; always on): ONE Engine a (part, layer). The engine a part made is layer 0's; a draw decoded in another
  layer (1 the course switch's outgoing race, 2 the coming race's warm-up, 3.. the views: picture in picture, a split
  screen) goes to that layer's OWN engine, made at the layer's first call (`models.cpp of_layer`): its own anchor, seen
  groups, camera, frame records, instance ranges (a first range of 256, grown inside the frame that asks) and counts, and
  its own lines (`[fzr] course layer 2: ...`). Only the generated route draws another layer (the hand-written layer stays
  layer 0's). In a picture between a layer's draws move as the GX path's redraw moves them: layer 1 by its own camera's
  or machine's correction (`motion::LayerWorld` / `LayerMachine0`), the warm-up's and a view's are drawn as they are (no
  class). So the warm-up warms fzr's own forms: the coming race's lists are learnt and their pipelines made (blocking)
  while layer 2 is drawn. A line `[fzr] NAME GX draws: a frame S seen, D drawn by the engine` counts GX draws (a retained
  list's own draws: `GxDraw::gxDraws`), where the line above it counts calls.
  With `AURORA_FZR_COURSE_LOG=N` a second line tells the FLUSH PLACES BY REASON a frame (what ended each batch: an alpha
  mark, another projection, a command that is no draw, a draw of its own given back by its give-back counter, a draw of
  another mark entering).
  Motion in a true frame: a mesh drawn once in both frames keeps its key (its own slot of the frame before); every other
  instance that stands in the world (seen first, or a mesh placed several times) moves as the world through the engine's
  anchor slot (a matrix carried by the camera's move; `Slot::user1`), as the GX path moves a
  new draw; things with an object slot or an `object_key` keep their own. The previous projection is the engine's own (the
  core's camera record is stale for a batch not drawn in the frame before). Each layer's coordinate is the game's texgen
  (`LayerDesc::tg`: a UV set, the normal or the position through a 2x4 matrix; the 3x4 / normalized / post-matrix forms too:
  Mute City's reflections, the machines'. With them the picture check
  goes beyond its bound in three known places, each the GX path's own motion: it gives one mesh placed several times a
  motion a whole blur tile long, which `AURORA_MBLUR_SHOW=1` shows and the mesh does not have: Loop Cross picture 200 at
  1408x896 and picture 400 at 2560x1440, Mute City picture 1000). A draw with
  one TEV stage more than its material, the game's colour added to or multiplied into the finished material (out = prev +
  konst, the machines' flash; out = prev x konst; the alpha pass the same way), is drawn as that material with one more
  step, its colour a value of the instance (Loop Cross 2.3 course draws a
  frame, 8.8 body draws). A world specular layer (records flag 0x8000; the game's two stages: its own highlight ramp
  texture, looked up by the normal toward the light, times the mesh's specular colour, then out = prev + the layer's
  texture x that highlight) is two entries of the description, each with its own texture, sampler and texgen
  (`Kind::Specular`, `Kind::SpecularTex`); the highlight colour is a value of the instance, in a row of its texgen rows.
  Only where a mesh's texgen matrices do not fit the instance's 8 rows (a specular layer beside a reflection), a first
  matrix that is the draw's normal matrix takes no row (the lit normal) and a post matrix whose third row is 0 0 0 1
  takes two; both are checked at each draw, and a draw that fails is given back. Loop Cross at
  2560x1440: inside these meshes' pixels old against new differed by at most 1/255 (76 with the highlight dropped).
  Under the host's Per-pixel lighting (`gx::ppl_on()`) a lit material on a batch lights at the pixel as the GX path's
  shader does (`Desc::pad[1]`: the view-space position interpolated, the normal normalized again, the same lights and
  attenuation; the setting is part of the mesh memo's key, so a change while running makes new materials).
  Port Town on the owner's data
  (the scene part, picture 250): 0 px beyond the bound, max 1 (lit at the vertex: 121 px, max 22 on a ramp's top).
  Additive materials
  are drawn; a vertex-coloured mesh whose alpha channel takes its register is drawn. As the
  GX path: each layer's LOD bias, the 7/12 pixel centre, fog by the GX fog the game set, the fixed destination alpha written
  exactly (GXSetDstAlpha: Replace by the draw, else dual-source blending; the machines' road shadow reads it). Not bit for bit
  (floats): judged by the picture check. Open: Mute City's frame-350 blur tile inside the boost trail (not the keys, the
  matrices before, the previous projection, the order or the reflections), bump layers (emboss), indirect draws, draws with two or more TEV stages past the material, skinned models (attribute 8), and draws that
  write no depth (`_NODEPTH=1` draws them) stay on the GX path. Other test switch: `_TRACE=N`.
- **Retained course lists** (Aurora, always on for `0x10`, the course's draw mark; command_processor.cpp
  "Retained display lists"): a course list called by number is converted once into GPU-kept vertices and triangle
  indices and every later call is one GPU draw under the call's own GX state. Same pictures (exact runs, picture sums,
  Loop Cross / Mute City / Big Blue); course decode about halved. A list given again (changed in memory) or freed
  forgets its copy (space reused 16 frames later); a list given again soon after each conversion three times stays on
  the stream. The original game (`--original-game`) retains the same way: its GP walk was equal retained and not
  (parts off, `--exact`, 2560x1440 and the default size), its course's decode 4.0-6.2 -> 1.8-2.7 ms a frame
  (course view to racing, 2560x1440). `AURORA_PART_STATS=600` prints a `[retain]` line.
- **Texture writes told** (`GFX_TEX_WRITES`, on with `AURORA_FEATURE_TEX_WRITES`): `gfx_mem_written` tells Aurora
  which main memory changed so it re-hashes textures there. Every writer the game's flushes do not cover must call it.
- **Worker textures held** (`gfx_worker_writes`): ranges the game's worker threads write (the monitors' JPEG
  decode) are drawn from a copy made at that frame.
- **Host drawing data** (`gfx_host_list`, `gfx_host_texture`, `gfx_host_copy_key`, `gfx_host_forget_copy`):
  our own lists, texels and EFB-copy targets live in host memory and are named in the stream, never placed in
  game memory (house rule: our code out of game memory).
- **Second command-length table**: `command_length` / `aur_length` (`gfx_dev.c` ~557-588) size commands for the
  device's own reading. Unknown Aurora sub-commands default to 7 bytes. Keep it in step with `GXAurora.h`.
- `gfx_dev_direct`, `gfx_shown_fog`: our drawing straight to the GPU between the game's bytes (menu `common_2d`).
- **Vertex tap** (`gfx_vertex_tap_begin/_end`, gfx.h): while on (our drawing, direct), each called list is walked at
  its call and every vertex position told in the space its position matrix gives (direct positions only; XF
  matrices as loaded inside the span). The Garage's grid measures each machine's drawn bounds with it, once.
  The tap is the thread's that began it (`__thread`): a race on another thread (the course switch's, beside the
  Garage's thread) never reads into it. One tap for the process faulted at a null call when that race read a list
  as the Garage's thread ended its tap (2026-11-19, native/fault-pc0).

## The held course (world-s2, stage 1 of "the renderer holds the course")

The course loop fn_1_9BBE4 (its main call from fn_1_9CC6C) no longer draws the course: the renderer holds it and draws it per
view (fzgx-docs `research/renderer-held-course.md`; game side `gfx/gfx_fzr_world.c` + `gfx_fzr_world.h`, rows `app/app-sites.tsv`
"world-s2"; renderer side Aurora `lib/fzr/world.hpp/.cpp` and `models_draw.cpp` `world_*`, `part_models.cpp` `held_places`).

- **Held**: a placement whose scene object's models are all drawn from rows (no model with attrs & 0x1C: skinned, stitched,
  rewritten vertices). The rest (skinned objects with their own route fn_1_9D3E8, and the flares' ray query fn_1_15578 inside it)
  stay in the loop as before. The loop keeps the per-viewer evaluation for every placement (course 41 needs it) and the shown test;
  a held placement then leaves it (`gfx_world_held`), its world matrix made by the game's own calls from identity when its pose
  moved (`gfx_world_pose_due` / `gfx_world_pose`). Nothing the step reads is written.
- **Records** (run records 11..14, always the large form; `gfx_fzr_world.h`): PIECE (told when a race's first loop runs where its
  stream is drawn, again at the 30th view and every 600th: a run the renderer had no room for loses its records; and at a race's first
  view in front after views behind: a course switch's coming race tells it behind, where its frames reach no renderer), DROP, FRAME (the
  placements and mesh headers that changed, and a 64th of them again each view), HELD view / sort point / end. A piece's owner
  is its race's own number (`s_owner`, SIM_INST: W's address is every race's, the section is copied in and out), so the race
  behind a course switch tells its piece beside the shown race's; the same owner's next piece replaces its last. The log says
  each piece told (`[gfx] (world-s2) a piece told`) and its first three views (`[fzr] (world-s2) piece N's view`).
- **Per view** the renderer does what the loop did after the evaluation: the content tests with the view's group mask (the game's
  word for its view), lap bits, hidden; the matrix (bob, billboard, far clamp); the level-of-detail rules fn_1_79C88 / 79E54 /
  7A240 ported once; the mine's model and fade; the frustum fn_1_54F5C with the game's planes; the route (two passes, the track's
  destination alpha 128, the one-material run, the sky, the sorted path fn_1_55210 / fn_1_553C4).
- **Material state (approach b)**: `gfx_world_begin`, before the loop, runs the game's setters once per route signature (light
  hook, destination alpha, depth write) and writes each state as a STATE record (`gfx_fzr_state_template`); the settings block
  is put back after. The renderer sets the per-placement words by the game's rules: the scroll matrices and switches
  (fn_1_5616C), the scene colour (fn_80074C74), the scene alpha (fn_80077B04).
- **Translucent order**: a queued draw keeps its DrawOrdSys bucket (fn_1_5448C / fn_1_54448 with the table in force) and its
  place among the queued nodes (the node allocator's place at its turn); the walk (`gfx_world_walk` in fn_1_547F8) writes a sort
  point before each queued node (its bucket as an index in the whole table at BurnerState +0x68, as the held view's buckets
  are: a view's table, DrawOrdSys +0x30, is a part of it), so the renderer draws a held translucent mesh where the game's queue would have (the farther
  bucket first; in a bucket, the later queued first); `gfx_world_walk_end` the rest.
- **The region mask from a view's inputs** (world-s3): `world::region_mask(piece, Region, eye, venue, course)` is fn_1_9C724's
  rule: the trigger volumes holding the place (fn_1_1FC98) | Big Blue's water by the eye's height | the groups given | the track
  node's group. The game's own view carries what fn_1_9C724 used, read where it uses it: a site at its end (`app-sites.tsv`
  "world-s3") hands its place (guest-endian bytes), group and stored totals to `gfx_world_region_seen`; the menu's extra groups
  join by `gfx_world_region_more`. On these inputs the function gives the game's word on 100.00% of views (whole laps, 26
  courses). The main view still draws with the game's word. A view with no node of its own holds group 0x7FFFFFFF (every group:
  covering; the place alone does not tell the game's node: a rule by the nearest checkpoints covered 92% of views on course 21).
  The check runs with AURORA_PART_STATS: `[fzr] (world-s3) THE REGION MASK course N: views, the same, covering, placements its
  mask passes, the game's, every group's`.
- **Other views** (world-s3, stage 2 "a list of views"): a host sets the frame's other views on the game thread
  (`gfx_world_more`, gfx.h `gfx_world_more_view`: camera = the piece's last held view times `move` (world -> world), its own
  region inputs, level-of-detail factor `lod`, a rectangle or the whole picture). Each is written after the sorted pass's end
  (WH_MORE), in a run of its own; the renderer draws it from the held piece with its own VIEW record (the lights carried into its
  camera, its viewport and scissor), opaque then its queued meshes far to near. A rectangle is cleared first by the stream thread
  (part_models.cpp `push_clear_rect`). No other view: nothing written, nothing drawn. Test switch `APP_TEST_VIEW=x,y,w[,deg]` (a
  rectangle at x, y, width w as shares of the picture, the camera turned deg about the followed machine). Line: `[fzr] (world-s3)
  THE OTHER VIEWS a frame: ...`. What another view does not show: effects (burners, sparks, trails, the road shadow and decals),
  anything outside the held course; machines since world-s4 (below).
- **Machines for any view** (world-s4, stage 3). The game poses a machine and only the game can: its pose depends on its level
  of detail (car +0x3BA), read by the pilot, the 41 part callbacks and the custom assembly. So the game's rules stay whole and run
  per view, and the renderer keeps the poses and draws them per view:
  - **Level of detail per view** (`gfx_machines_lod`, a site row wrapping SetAllCarLOD fn_1_8DD54's body): after the game's own
    run, the body runs again for each other view with mtxB = the game's camera times the view's move and fn_1_84644's camera taken
    by the move (`gfx_machine_view_cam`). The rule's memory (.bss 0x6D980 / 0x6D9A0) is kept per view in gfx. Every word it
    writes is put back (+0x3BA, the memory, .data 0x1FFE0, mtxA / mtxB). Only with one viewport, the race drawn, no calibration.
  - **CarDisp poses for every view** (site rows on fn_1_84860): `gfx_machine_need` runs fn_1_54E34 under each other view's
    camera; the draw block loops once per distinct detail a view sees the machine at (`gfx_machine_pose`), the game's view's last,
    +0x3BA set to the posed detail and set back after. The pilot is posed once a frame (`gfx_machine_pilot_once`). The road
    shadow is drawn only when the game's view draws the machine. A pose another view needs is bracketed by WH_POSE .. WH_POSE_END.
    With no other view nothing is written and the loop runs once: the stream is the one before.
  - **The renderer keeps and draws them** (models_draw.cpp `pose_open`, `pose_row`, `more_machines`): rows inside a pose are
    kept for the frame by (layer, seat, detail), a stitched row with its palette. A pose only another view needs is not drawn in
    the game's view. WH_MORE lists the machines a view sees (seat | detail << 8). The view draws them after the course's opaque
    through K = B move B^-1 on matrix 0, the normal matrix, mtxA and the palette, with the VIEW record each row names carried into
    the view (`more_view`). The scene load's anchor is never kept aside for another view.
  - **Not covered**: a wreck (flags 0x200000) is posed for the game's view only: its draw takes a node of DrawOrdSys's pool and
    queues it into the game's view's sorted walk (fn_1_55210), so a pose for another view would draw it in the game's view
    (counted: "wrecks not shown"). The followed machine faded near the camera (fn_1_86A2C: only under ~4.1 units, never at the
    chase camera) also takes the sorted path. The detail factor `lod` of a rectangle view is not applied to machines.
  - **Lines**: renderer `[fzr] (world-s4) THE MACHINES FOR OTHER VIEWS a frame: ...` (AURORA_PART_STATS); game thread `gfx:
    (world-s4) THE MACHINES FOR OTHER VIEWS over N frames with them: ...` every 1800 such frames, with the game thread's cost (the
    rule again, the view tests, the poses only other views need) under GFX_ROW_TSC=1. APP_TEST_VIEW's value must be under 16
    characters (the start's latch reads it into 16 bytes; a longer one leaves the view off): `0.6,0.1,0.3,180`.
- **Rows**: each mesh of a drawn model a row as the game thread's (`world_rows`: numbers from kNumbers on, STATE versions from
  0xC000), so entries, preparing, motion ("before"), slots and the scene load's anchor are the row path's own. Object slots:
  a held placement that has moved asks `sim_object_slot` each view (game thread).
- **Line**: `[fzr] (world-s2) THE HELD COURSE a frame: ...` (views, placements tested / shown / with a model / drawn, rows, queued
  rows drawn at the walk, left out, pieces, THE REGION MASK same / covering %).
- **Test**: `tests/fzr_world_unit` (store add / replace / drop, a freed race's drop, frame changes, content tests, frustum, level of detail,
  queued meshes, bucket, region mask): `g++ -std=c++17 -I lib lib/fzr/world.cpp tests/fzr_world_unit/fzr_world_unit.cpp`.
  Looks and costs (measurements, not gates; driver `tests/perf/`): `test_world_crops.py` (the menu race's same frames on a list of
  courses under the held clock, for two builds side by side; the scene load's pictures too), `test_world_classic.py` (Classic: the
  title's own demo race, or Story's chapter N, default 5 = course 41, reached as a player reaches it), `test_world_cost.py` (30
  machines at the owner's settings: GPU passes, pictures between, the game thread's drawing parts; the demo's draw seeded, so two
  builds race the same races; `WORLD_VIEW` gives either test APP_TEST_VIEW). A race freed (`gfx_world_race_free`) keeps its
  piece's id (process-wide, locked); the next shown race's view writes the DROPs, so a piece goes with its race (world-s3; the
  renderer's age rule is deleted).
- **Known differences from the loop** (by design, noted): a placement without scroll gets slot 0's switch off and keeps the
  template's TEXMTX7..9 switches (the loop left them as the placement before set them); the one-material run and the scene
  object 0x20 route draw with the model's own first mesh's material and the placement's own state; bob and billboard angles by
  the C library's sine and atan2, not the game's tables; value_38 (DrawOrdSys +0x38, the queued meshes' bucket offset) follows
  the loop's order from its value at the loop's start (`gfx_world_begin`), set by the held placements' routes only: a placement
  left in the loop (skinned) neither sets it for the held ones nor sees what a held two-pass placement would have set.

## The rows' tables and THE HELD CHECK

- **Versions** (`gfx_fzr_geom.c` head comment): the game thread writes a STATE (a model's set-up words), a VIEW (projection,
  viewport, scissor, the lights, the fog) and the immediate rows' SHAPE / VALUES / PROGRAM / TEX records by version, 1, 2, .. in
  the frame (they start again at each frame mark), each before the first row that names it and again only when its bytes
  changed. A model row names (STATE | VIEW << 16), an immediate row VALUES | VIEW << 16. The render worker keeps each kind's
  records of the frame by layer (`models_draw.cpp` run(): `tab.states`, `tab.views`, `tab.tex`, ...) and CLEARS EACH TABLE AT
  ITS OWN VERSION 1 (shopfix-1). Before, the first STATE cleared the VIEWs too: since render1-vk102 an immediate row writes the
  VIEW in force, so a frame opening with the game's 2D (VIEW 1) and drawing its first model under the same view (STATE 1, no
  new VIEW) lost that VIEW, and every model row of the frame was dropped ("no state") with every immediate row after it ("no
  view", then counted nowhere). Seen in Classic: the F-ZERO SHOP's machine page (5.109: 21 empty cells, 528 rows a frame), in
  every 0.7 release since render1-vk102. The held course's own VIEWs (from 0xC000) go at the first STATE, with its store.
- **THE HELD CHECK** (render1-vk171; `models_draw.cpp` held_check, every build): `[fzr] THE HELD CHECK (render1-vk171) WHEN:
  PASS|FAILURE: ...` a second after each cut, every second while anything is dropped and every 600 frames. FAILURE: model
  files told and not held, rows dropped (no kit, no entry, no state, a list row's no kit, an immediate row's no view; by
  race), immediate rows' textures not bound. A "no state" drop names the record missing (a model row's STATE or VIEW, an
  immediate row's VIEW) and the first such row (its layer, the versions it named, the table sizes, its mark). Not a failure,
  said when any: the rows drawn by less than their records ask (`Entry::plainWhy`, `hookNotPorted`): no texture stage by the
  mesh's flag 0x80, by the game's simple switch (lbl_801A6D58, the game's own choice), every layer's texture object 0 in the
  kit's records, and a material hook (lbl_801A6D40) not ported (its stages left out), the first named.
  THE MARKERS ARE READ IN THE STREAM's ORDER (amd-5, `models_draw.cpp` expand: by Marker::id, not by pass): a target begun
  while the EFB pass has no reader (gfx recording.cpp `suspend_efb`) puts the EFB pass after the target's, and the records its
  markers carried (the frame's STATEs and VIEWs so far) were read after the target's rows naming them: "no state". A frame
  left out to catch up never seals its EFB pass, so on a slow PC the Garage's kept still lost its machine (0.7.50, a player's
  Radeon: marks 00000300, 00010305; here with `AURORA_VK_TRY=slowbatch=150`: 16,514 rows dropped before, 0 after). The line
  ends `frames whose markers the passes held out of the stream's order, read in the stream's N (since the start N)`.
  `driver/tests/flow/test_flow.py` and `tests/bugs/test_classic_shop_machines.py` fail on its FAILURE.
- **The file a drawn model is in** (`gfx_fzr_given.c` file_of, THE WATCH BY WHAT IS DRAWN, render1-vk151): a drawn model stamps
  its file drawn and a told file not drawn for two frames has its read set compared at its first draw. The file is the one whose
  header is the nearest at or below the model ONLY IF it holds the model (`file_holds`: the header's range or one of its read
  set's ranges), else the file whose read set holds it (shopfix-1). The select screens' and Customize's loader lays a file's
  header AFTER its models, so before, the nearest header below was another file's: the true file was never stamped drawn, its
  read set never compared again once told, and the texture objects the game writes into its layer records after the copy were
  never seen: the kit kept texture object 0 in every layer and drew the shop's custom parts with no texture stage (mesh colours
  only). The held line's "every layer's texture object 0" counts such rows; `gfx: (shopfix-1) the models' rows of meshes with
  layers ...` at the end counts the game's own records at the draw for the same question (all objects 0 / one set).
- **A file's copy at its first draw** (shopfix-1; `sim_rules_geom.c` sim_geom_pending / sim_geom_tell_drawn): the game binds a
  file's layers to their textures after its set-up, in the same frame (a race's start: its machines' parts to their paint and
  common files). A file of the shown race (or the presentation part) whose copy is still due is told, its copy taken, only where
  a draw is coming on that thread: a model's entry (sim_rule_geom_model), a race's frame going in (sim_geom_race_drawn), the
  held course's frame (gfx_fzr_world.c); or after its frame start took the copy (sim_geom_checked). A load's or a free's
  telling no longer takes it, so the copy is the file as drawn, never set up again at its first draw (a race start set 46-185
  files up again, 6-24 ms of one frame). The watch's tables count frames from 1 (`gv_race::frame`): a file's `drawn` 0 is
  "never", and a table made inside a frame (by its files' copies) had frame 0, so a race's first frame compared nothing at the
  first draw and drew the files the game bound after the copy with no texture for that frame.

## Two races, layers, the course switch

- `gfx_background` (set in `app_races.c` race switch): a background race's stream is read by the devices (its
  waits answered) and handed to no sink; hooks are not called for it.
- `gfx_layer` 1 = the outgoing race of a fade, 2 = the coming race. `gfx_layer_send` puts that race's last whole
  frame into the shown stream as an Aurora layer (`GX_AURORA_LAYER`, `AURORA_FEATURE_LAYER`; `GFX_LAYERS=0` off).
- `gfx_move_ram` at the cut: Aurora reads main memory at the new arena from here on (`GX_AURORA_RAM_BASE`). The
  background race's GX state is handed over too (`gfx_dev.c` "The background race's GX state"). Its XF memory goes in the
  XF memory's own blocks (`xf_block`: matrices 12 words at 0x000 / 0x500, normal matrices 9 at 0x400, lights 16 at 0x600, the
  viewport, the projection): a load never crosses one and a matrix's begins at its first word, because Aurora's XF loader
  places a load by its first word's matrix (runs of 16 from anywhere put the coming race's matrices four words off in the GX
  path, while the recorder took them by address: rec15). After it, every array base (CP 0xA0-0xAF) of the shown stream the
  coming race did not write is written again: a base is a physical address, now in the new race's memory, and the GX path
  resolves it only at a write. Line (APP_RACES_LOG) `gfx: the new race's GX state given to Aurora at the cut: N commands
  (rec15: ...; words of a matrix never written, given as 0: 0; the shown array bases it did not write, again: M)`.
  Proof (f15c, the race walk's course switch, `AURORA_FZR_REC_CHECK=100`): every value member, padding included, the wide
  record and the array bases `differed 0` in every window after the cut (fzr2/handbacks/rec15.md).
- `gfx_next_textures_go/_step`: the next race's textures sent ahead a share a frame (`GX_AURORA_PREPARE_TEXTURE`;
  `GFX_NEXT_TEXTURES=0` off).
- **The retire queue** (`gfx_aurora.c`, gfx.h): `gfx_retire(fn, arg, what)` runs `fn(arg)` on the game thread
  (`gfx_retire_tick`, from `app_main.c`'s frame) once Aurora's own `aurora_present_decoded()` (frames handed over whose
  reading of main memory is over; Aurora's `AURORA_FEATURE_DECODED`, required at the start) has reached the fence taken
  then: `gfx_fence()` = frames handed + 2 (the GP reads a frame's list at the next frame's start; a layer waits for that
  read, `gfx_layer_send`). A race's arena is closed this way (`app_races.c` `free_race`); the menu's given-back blocks
  and the Garage's sets, grid and loans free by `gfx_fence_passed` (handbook/menu.md). Never waits. No wait or free
  reads Aurora's drawn count (it leaves out catch-ups); `gfx_aurora_wait_drawn`, `gfx_aurora_wait` and
  `gfx_aurora_behind` read the decoded count too. End line
  `gfx: retire: N freed ...`. (The warm-up layer and its test `APP_TEST_RACES_DROP_AT_WARM` are gone, render1-vk79
  2026-11-27: every pipeline is prepared up front, so no warm-up frame is sent.)
- **A freed race's packet queue** (`gfx_fzr.c` `gfx_fzr_race_free`, called by `app_races.c` `app_races_free_state` with
  the race's state loaded): the queue's buffers (`s_pk`, SIM_INST: the library's pool, one a frame, up to 8 MiB), the runs
  its entries not taken point to (a model file's copy among them) and the run being built (`gfx_geom_race_free`) are the
  race's own and nobody takes them after it. Given back at once when nothing of them was handed to the drain; a buffer the
  drain holds references into (the race was shown) goes with the race's arena by the retire queue
  (`gfx_fzr_race_buffers_retire` in `free_race_arena`). Line per freed race: `gfx: a freed race's packet queue: N buffers
  (X MiB) given back, M once Aurora has decoded past them, R runs not taken`. Before (0.7.2) they stayed for the process:
  on Windows the committed memory grew by about 15 MiB a race (20 Practice races in one game: 1954 -> 2222 MiB from race 2
  to 20), the census of committed blocks (`VirtualQueryEx` by allocation base) showing ~8 MiB heap blocks 4 -> 20 over 8
  races, their heads the pool's front and queue entries. Fixed: 1958 -> 1953 MiB from race 2 to 10, those blocks at the
  pool's own keep (8-10). A headless run has no Aurora and no queue: only a drawn run shows it (mem-1, 2026-12-01).

## Aurora

- **Where**: recompcore's `GXRuntime` (not in this repo). The live branch is `aurora/live` in
  `~/projects/aurora-live/recompcore` (tip 60b63e9 as of this writing). Key files there:
  `GXRuntime/include/gxruntime/aurora_present.h` (the API, `AURORA_TAG_*`, `AURORA_FEATURE_*`),
  `backends/aurora/aurora_present.cpp`, `graphics/aurora/lib/gx/redraw.cpp` (pictures between),
  `lib/gfx/frame.cpp` (held frame, cut), `lib/gfx/recording.cpp` (cut and cover checks), `lib/fzr/` (the renderer),
  `graphics/aurora/include/dolphin/gx/GXAurora.h` (our stream commands).
- **Build link**: native compiles against `$RECOMPCORE/GXRuntime/include` (`app/build-win.sh`, `gfx/build.sh`) and
  opens `aurora-present.dll` at run time (`gfx_aurora.c` `gfx_aurora_start`, `RTLD_LOCAL`; the library is
  `-Bsymbolic`). Optional exports are looked up by name; a missing one turns that feature off.
- **Features** are asked with `aurora_present_features` and gate every newer command (DL cache, tex writes, RAM
  base, layers, cover, host copies, draw ident, redraw layer).
- **Runtime rule**: a publish that ships its own runtime builds it from the current `aurora/live` tip (it holds
  aurora/emblem, aurora/rtid and live picture settings; an older DLL drops draw identities and the seamless course
  switch). Agents may build test runtimes from their own aurora/* branches in their own folders; only the main
  thread moves aurora/live. `land.sh --runtime RTDIR [--aurora-commit C] BRANCH "..."` ships one (refused when
  its Aurora does not contain menu-dev's, RUNTIME.txt in its newest build's folder); without it the DLLs of
  menu-dev's newest build stay (`D:\FZero\menu-dev\builds\TIME-COMMIT`, README.md "How to land").
  (render1-vk25) The one seed the renderer reads beside the program is the immediate forms' `fzr_imm_seed.bin`: the renderer's
  build copies it beside the library, a landing ships the one of the commit it builds (land-lib.sh FZR_LISTS; land.sh 2b), a
  package and a release the runtime's. Dawn's pipeline seed (`initial_pipeline_cache.db`) and its shader table are deleted with
  Dawn. A new seed only when `gx::PipelineConfig` changes (its size or `GXPipelineConfigVersion`: the file is then unread).
  (gpu-1 piece 5) Beside it, `fzr_spirv.bin`: THE SHIPPED SPIR-V of the seed's stages (lib/vk/spirv_pack.hpp), made by the
  renderer's build after the library (render/tools/fzr_spirv_pack: the seed told through the start's own path on the scene
  layouts the settings make, no device), shipped the same way (FZR_LISTS); a stage is found by its whole source (128-bit XXH3),
  so the pack never gives a stage the wrong SPIR-V; what it lacks (the disc walk's forms, a mod's) is compiled at the first
  start and kept in the player's `vk_spirv.bin`. The start's MADE AHEAD line counts "from the shipped SPIR-V".
  (gpu-seed-1) The file is read PER CALLER (`imm_seed_expand::per_caller`; the seed's README): a family is told only the states its
  own drawers can set, never every family x every state; the log's `[fzr-imm] THE SEED PER CALLER` line gives the keys. A draw the
  seed missed is made in play and said: `[fzr] imm forms: ... NOT IN THE SEED (made in play) N`, the lift line's route jobs made
  after the lift, `[vk] pipelines: ... made by a draw N`. Each must be 0 in a sweep.
  (gpu-2) THE SEED's TWO HALVES (lib/fzr/imm_seed.hpp; the seed's README). The committed records hold only what no model file
  gives: the code-set forms and the named drawers' records (348 records). The renderer's build runs the rule over them and ships
  the told keys beside the program (`fzr_imm_told.bin`, made by fzr_spirv_pack), which the first frame reads as they are
  (`[fzr-imm] THE SEED (gpu-2: ...): N keys read in X ms`): the start never expands. Every model mesh's record comes from THE DISC
  WALK (disc_walk.cpp imm_record: the walk's list keys as the game's GX state holds them, the neutral K2 / K3 post stages cut,
  with the Per-pixel lighting form), mods included. The walk's thread runs the rule over the records plus its own and keeps the
  keys it adds with its result (`fzr_walk.bin`, format 2, keyed on both seed files too): `[fzr-walk] (gpu-2) THE SEED's WALK
  PART`. The seed is COMPLETE when that part is told; the cover waits for it. A form asked before then is made in front and judged
  when the seed completes. The lift line ends with `the immediate forms NOT IN THE SEED (made in play) N`, which land-lib.sh's
  seed check reads (0, or the landing fails).
- **The start's veil** (Aurora `aurora_present_veil`, AURORA_FEATURE_VEIL, lib/gfx/frame.cpp `veil`; native `gfx_veil`, app_menu.c
  "The start's veil"): the presented picture held black from Aurora's first one (the present's blit left out, its clear alone)
  while every frame is still decoded and drawn, so each draw's pipeline is asked for; once the menu is on over the demo race (a
  demo with no menu: its first go; Classic: the original game's first frame with its heaps, classic-1) the host asks to show and Aurora shows from the first true frame handed over after the ask and drawn whole (pipeline_cache `take_frame_draws`: the render
  worker's count of a true frame's draws and those left out), its pictures between with it; after VEIL_CAP_S (5 s) the host
  shows it whole or not. One `[veil]` line per change (`AURORA_VEIL_LOG=1`: each held frame's count); the host's `app: start:
  the picture shown N ms after the menu came on`. Test shots read the display copy: they show the frame under the veil.
  `APP_VEIL=0` off. ~/projects/coldstart/README.md has the cold and warm numbers.
- **Start switches** (`gfx_aurora.c` `look_switches`): `AURORA_HIDDEN_WINDOW=1`, `AURORA_WINDOW_NEVER_ACTIVE=1`
  always. Into the program's window the frame buffer is the window's pixels times Options' Render scale (aurora-present's
  follow_window; `AURORA_NATIVE` and Resolution 2x-4x are gone since render1 step 8). High refresh's switches
  (`AURORA_REDRAW` and pacing) are the core's (`aurora_switches.cpp` `HIGH_REFRESH_SET`), set before Aurora loads.
- **Dawn's safety** (Aurora `webgpu/gpu.cpp`): release builds run with Dawn's validation and robustness off
  (`skip_validation`, `disable_robustness`), so a call breaking WebGPU's rules is undefined behaviour on the GPU, not an
  error. `AURORA_DAWN_SAFE=2` (a check) gives both back and only tells each error (`[aurora-dawn] error #N`), so one run
  lists every message; `=1` gives them back with errors fatal. Robustness changes the shaders: a cold cache, frames
  dropped while compiling. Aurora be398aa ran clean (menu walk + race, SDR/HDR, MSAA 1/4, 240/60, CRT, rays); run it
  after a change to passes, formats or copies. `AURORA_DAWN_TRUSTED=7` (no lazy clears, residency, names) measured no
  gain (2026-11-18, ~/projects/aurora-dawnfast/README.md): off.
- **Settings while running** (`gfx_aurora_settings`, `gfx_picture_settings`): MSAA, anisotropy, colour filter,
  vsync, Resolution (lines each), pictures between, rays, HDR. Taken between two frames.
- **Ray tracing is off for now** (owner 2026-11-18: bloom from HDR highlights needs the RT reworked; the code stays).
  One switch, `app_rays_available()` (app_core.h): 0 unless `APP_RAYS=1`. Off: the Options row hidden, no launch key /
  setting / race text brings the ray set (`ParseLaunch`/`ReadLaunch` in app_core.cpp clear `aurora_ray_tracing`),
  `AURORA_RT_SHOWN=0` always (Aurora's `rt_rays.hpp` takes a host that says nothing as rays wanted and shown: its
  preparation then walked "under the rays" at a quarter of its threads), `AURORA_RT` dropped from the environment before Aurora starts (so no ray device, shared textures,
  live pass, ray pipelines or course files), prepgfx walks the plain look only and its stamp alone is a whole cache
  (start-check.sh too). `rayTracing` in settings.json kept as read. HDR is independent and unchanged.
- **HDR** (Options > GRAPHICS > HDR, settings.json `hdr`, off by default; app/OPTIONS.md): Aurora's own setting
  (`AURORA_FEATURE_HDR` 262144; recompcore `lib/webgpu/hdr.hpp`). The program sets `AURORA_HDR=0|1` at every start
  (`app_core.cpp`, the player's settings), so HDR is the row's and no longer one of the ray set's switches; while running the
  settings' `hdr` word switches it (`gfx_picture_settings.hdr`), and `gfx_aurora_hdr()` says the state for the row (2 on,
  1 being readied, 0 off, below 0 why it cannot be: the screen is not in HDR mode). The surface (step D, our own Dawn;
  `hdr::pick`, one `[hdr] the pick` line at start, from the surface's own Vulkan list): scRGB where listed, else HDR10 (the
  10-bit ST.2084 swap chain, device toggle `vulkan_hdr10_swap_chain`, final_pass's PQ encode link at the same paper white
  and peak, HDR10 metadata at configure), else SDR; `AURORA_HDR_PICK=scrgb|hdr10|sdr` forces one (a test). Off Windows a
  surface that lists an HDR space is taken as an HDR display (gamescope). On: that surface, a float
  scene with the game's own stage clamps (what is above white comes from the blends: boosts, engines, sparks, flares,
  sky; with the rays shown, from their look too). Picture only: the stream and the step are the same either way. `AURORA_HDR_TEST_ON=1` takes any screen as an HDR one
  (tests: the float captures then hold the HDR picture, `--shots` writes `-hdr.exr` beside each PNG). (The HUD's limit that
  held the range above white back after the world's place, `lib/gx/hdr_hud*`, is deleted: render1-vk94.)
- **Alpha compares by coverage** (Aurora `lib/gx/pipeline.cpp` `alpha_coverage`, `shader.cpp` "Alpha compare, a sample at a
  time"; since aurora/a2c, 2026-11-17): with 4x MSAA a draw's alpha compare is made at each of the pixel's four samples
  (the fragment's sample mask), so the edge it cuts is smoothed as a polygon's is. Each sample holds the game's own
  result for a pass or a fail; with MSAA off the shaders are as before (picture sums equal, 491 of 491). F-Zero GX has
  only 7 such keys of 5245 in the seed: the machines' drop shadows (alpha above 79, blended by the destination's alpha)
  and one unblended draw of alpha above 0. Its fences, panels, grids and foliage are blended textures and polygons with
  no alpha compare, so this does nothing for them.
- **Motion blur** (gfx/README.md "Motion blur"): one blur for menus and races, Aurora's (`AURORA_FEATURE_MBLUR` 65536,
  `AURORA_MBLUR=1` at every start). OFF by default since 2026-11-22 (the owner; `gfx/gfx_motion_blur.h`
  `GFX_MOTION_BLUR_DEFAULT`): Options' Motion Blur turns it on. `AURORA_MBLUR=1` in the environment turns it on whatever the
  settings say (`gfx_motion_blur_forced`): wincheck.sh sets it for every check (the references are blurred);
  `--env AURORA_MBLUR=` there leaves the program's own default. `gfx_post_point` / `gfx_run_post_point` say where the world is drawn (GX_AURORA_POST,
  the shutter in it); `gfx_set_motion_blur` also tells Aurora (`gfx_aurora_motion_blur`), whose scene keeps the motion
  target only while it is on (off costs what no blur costs; the scene load's pass then keeps a box on the road under
  its machine real, app_sceneload.c `road_box`). The default shutter is the one number in
  `gfx/gfx_motion_blur.h`. `AURORA_GPU_TIMES=1` prints each picture's GPU time and the blur's. The tiles' largest blur is
  chosen by the speed before the clamp (Aurora lib/gx/mblur.cpp, `AURORA_MBLUR_TIE`, on by default since fzr batch 4c,
  Aurora 5fbd256dd9): without it every clamped pixel ties and float noise turned a whole 3x3-tile patch to another
  pixel's direction (Loop Cross copy 250, Mute City 350). `AURORA_MBLUR_TIE=0` gives the old choice: the blurred pictures
  of builds before it (picture sums 791 of 791 equal on Loop Cross, exact.json, 2560x1440); with the switch on, blurred
  pictures differ from those builds only where blocks reach the clamp (up to 0.14% of pixels beyond 8/255); unblurred
  pictures and races do not change.
  A row's "before" (its model-view of the true frame before: fzr `models_draw.cpp` `before_of`) is the same draw's: the
  same number (the game thread's mesh, material and thing), in the same picture place (the render viewport, `place_of`),
  the same count among that number's rows there. A number that names another thing than the frame before has none
  (`another_thing`, as an immediate row's `imm_before`). The place held a one-picture smear of the anchor machine after a
  lobby race's cut (start-1, 2026-12-02; 0.7.3 too): the game draws each machine once more for its drop shadow's picture
  (`app_races.c` `shown_shadows_again`, 6 machines a frame after the cut) under the machine's own number and mark;
  counted with the body, that silhouette was the number's first row, and the next frame the body took its model-view.
  Machine 0's shadow lands next to the cut's own frame, so the spectate path (its anchor any racer) showed it most.
  `[fzr] THE ROW BEFORE CHECK` tells the first 12 frames where either happened (those rows given no wrong "before").
  `AURORA_MBLUR_FAST` (fzr batch 12; the default since batch 14): the gather's form, the value naming the taps it fetches
  before it weighs them: unset or `8` = eight (THE DEFAULT), `4` = four, `0` = the old form (one tap at a time; kept for
  one release). All three draw the same taps, weights and order: Loop Cross and Big Blue at 2560x1440, exact.json, 791 of
  791 picture sums equal to `0` and to the base, the menu 312 of 312, `AURORA_MBLUR_SHOW=1` 411 of 411. On the Vega 11 at
  2560x1440 the gather is ~10 of the blur's ~14 ms; eight taps take ~1.9 ms off it, four 1.3-1.9; the 4090 shows no clear
  change. `=ab` (or `ab8`) and `ab4` alternate `0` and that form by blocks of 60 true frames in one run; with `AURORA_GPU_TIMES=1|2` the blur's passes apart (copy,
  prep, tiles, gather) print as `[mblur-ab]` lines.
- Main memory is given to Aurora as the console's (RAM at `ppc_mem_bias + 0x80000000`, 24 MiB).
- **Aurora's threads and Dawn's device lock** (Aurora 755fa0d, 2026-11-17; recompcore `lib/webgpu/gpu.cpp`): Aurora
  calls its Dawn device from several threads at once (the stream's thread decodes the next frame and makes bind
  groups, textures and samplers; the render worker draws the held frame's pictures between and makes a bind group
  for each display copy's conversion). The device is therefore made with Dawn's `ImplicitDeviceSynchronization`:
  without it Dawn's device calls take no lock, and its D3D12 sampler heap cache (a plain hash set every bind group
  with a sampler reads and writes) broke under two threads: an access violation at `webgpu_dawn.dll+0x1c2638` on
  both threads at the first course switch's cut (start check of 7d89f7bb, 1 in 6 that day). Any new Aurora thread that
  calls the device is covered by the same lock; the log says `[aurora-dawn] NO device lock` if a device ever lacks it.
  Tests: `AURORA_TEST_BIND_GROUP_RACE=2` (many more bind groups at those two places, a set that grows) with
  `AURORA_TEST_NO_DEVICE_LOCK=1` (the device as it was) faults within seconds (7 runs of 7, `wincheck.sh --paced`);
  without the second switch it runs clean (5 of 5, 60 s each). `webgpu_dawn.dll` is a prebuilt package with no PDB:
  its frames are read from its code (recompcore `lib/gfx/bind_group_race.hpp`; ~/projects/aurora-bindrace/README.md).
- The program exports none of its symbols (the tree defines floor, ldexp, qsort, fwide; an exported one would be
  called by Dawn or the driver). See handbook/app.md, ABI rules.
- **The frame's buffers** (lib/gfx frame.hpp `StagingLayout`, frame.cpp `frame_buffers_end` / `frame_buffers_grow`,
  recording.cpp `note_overflow`): a frame's vertices (32 MiB), indices (8), uniforms and storage go through a staging buffer
  of its own layout. NO SILENT DROP: a draw or block with no room is left out whole and counted by the buffer that was full;
  the first frame with one says `[frame-buffers] FAILURE: frame N left out ...`, and every 600 frames and at the run's end
  `[frame-buffers] frames A-B | the run: ... the most a frame used: vertices X of Y MiB, ... left out N ...; grown G (the
  last at frame F): PASS 0` (counts only, no clock). The uniforms (24 MiB first) and the storage (16 MiB first) GROW: at a
  frame's start, when the frame before used more than half or had no room, the size doubles (up to the device's largest
  storage binding): the GPU buffers and the two shared bind groups are made again on the render worker, waited for, and
  each staging buffer at its next use (`[frame-buffers] grown at frame N`); every other holder keys its bind group by the
  buffer or makes it at its use. A race's growth count must be 0. The vertices and indices do not grow yet (the retained
  lists' regions sit past their sizes in the same GPU buffers: they need a buffer of their own first): out of room they are
  loud and counted. Test: `AURORA_TEST_FRAME_BUFFERS=<bytes>` (the uniforms and storage start that small, 1 MiB at least).

## High refresh (pictures between)

Real frames come at 60; Aurora draws extra pictures between them by drawing the held true frame again with
corrections. The game bakes the view into each position matrix, so a correction `C = V_new * V_old^-1` after the
modelview moves a draw by the camera's change; a machine's draws take `C_i = V_new * W_i * V_old^-1`.

Flow:

1. The core's plan (`port/core/src/runahead.cpp`): `Begin` at the frame tick (`app_core_tick`), the request at the
   drawing's start (`RaceAtTheDrawing`, DRAW_ASK 1). Two kinds of pass, the same two takes of the machines and the
   camera (the tick's and the drawing's) and the same request:
   - a race frame (`InTheRace`, `InThePlainRace`): the next step of a running race, phases 0x28 and 0x29;
   - a frame pass (`CourseFrame`): any other frame of the course, phases 0x27 to 0x2A (the course intro, a plain
     game's countdown, the finish's tail, the results). Such frames run no step, so the state says the frame follows
     the one drawn before it: every drawing's take is kept (`DrawnNow`) and the tick after it must hold it bit for
     bit. A frame in which nothing taken moved gets none (a picture that stands). `AURORA_RUNAHEAD_FRAMES=0` turns
     the frame pass off (the way before, for comparisons).
   None while paused (the host's drawing over it has held pictures, item 3), with more than one view in the picture
   (split screen, camera modes 10 and 6), for the debug camera, on a 60 Hz screen, after a camera cut (`Judge`), or
   for a move of a replay's play position other than the next step (a scrub, fast forward, a practice's rewind).
   A camera that follows no machine (the intro's flights) is cut by a jump out of line with the frame before's move.
   `app_core_hfr_site` (the older plan's row) does nothing natively (hfr.cpp is not started).
2. The core calls `Redraw` in `app_core.cpp`, which fills `gfx_redraw` (camera and each machine's 4x4 per picture,
   up to `GFX_REDRAW_MOST` 7), the host's corrections (`gfx_redraw_host`), and layer 1's own request
   (`gfx_redraw_layer_send`, via `runahead::LayerFor`). Then `gfx_redraw_send`.
3. The host camera (menu over the demo race) is asked per picture through `runahead::SetHostCamera` ->
   `app_menu_view_between`. `SetHostHeld` keeps the menu moving in frames with no race pictures (a cut). One camera
   rule: the rendered view is always the game's camera; corrections only move it between real frames. The one between's
   two ends are in the same terms (hfr-flip, 2026-12-02): the near end's field is the projection drawn, the far end's a
   camera record's, so the far end goes through the game's own rule from record to projection as measured at the near end
   (`app_view_drawn`'s `field`, `menu_record_field`: in the game's Wide Screen fn_1_5948 multiplies the field by 0.8660254).
   Before, every picture between of the menu's pages went toward the uncut field (zoomed out up to 11% at the third, about
   the race's centre) and the true picture came back: a 60 Hz sawtooth of everything the menu draws except what has no
   correction (a dialog), the owner's "the menu pulses, EXIT THE GAME? does not". The end line `[camera] the one between's
   far end: N requests judged ..., M FAILURES` checks each request's far end against the next true picture's field.
4. Pairing: a request carries `position` = `gfx_written_position()` (bytes written by the tick). Aurora matches it to
   the true frame whose display copy sits at that stream place (`gfx_copy_position`). See `gfx_aurora.c` above
   `bursts_read` for the slack.
5. Timing (Aurora `aurora_present.cpp` `run`: the presenter and the carry): each picture is asked at its moment less
   the cost estimate (`redraw_cost_ms`, `redraw_cost_first_ms`, learnt from pictures drawn, a sample counted at most a
   field) and passed when the estimate says it cannot make its moment. A held frame whose pictures were all passed
   moves the estimates half way back to their start (`estimates_back`): before, one 179 ms picture made every later
   picture pass and 240 fell to 60 for the rest of the run (pacestuck). The end line `redraw drought` gives the
   longest run of true frames asked for pictures with none drawn (a run of 8 gets an event line). Test:
   `AURORA_TEST_SLOW_PICTURE=<copy>:<ms>,...` makes the first picture drawn at or after that copy slower.

What a picture between costs the render worker (Aurora d3d4109, 2026-11-18; profile: `AURORA_STAGELOG` with
`AURORA_STAGELOG_PC=Aurora_render_worker` and `AURORA_STAGELOG_PC_DEPTH=16`, ~/projects/aurora-btwcpu/README.md): it draws
the held frame's passes again from render bundles, so its CPU is mostly Dawn recording those ~660 draws into a D3D12
command list at the submit and NVIDIA's driver taking them (SetPipelineState for ~370 pipeline changes the most), then
the present: about 0.85 ms of ~1.3 that no reuse inside WebGPU can take away (Dawn records a bundle's commands again at
each execution, and a command buffer is submitted once). The rest is spread thin (encode 0.10, patch 0.06, vertices 0.06).
- Draw batching (Aurora 34f6e88, 2026-11-18; ~/projects/drawbatch/PLAN.md): Aurora already merges a GX draw into the draw before
  when no state changed (`command_processor.cpp` draw_prim): 87-92% of the game's ~6-14k draws a view; ~700-1100 GPU draws are
  left, 62-79% of them at a pipeline change (half of those fixed-function state), the rest at texture changes; only 2-19% differ
  in uniforms alone. `AURORA_DRAW_STATS=N` gives these per view every N frames. The worker's per-draw cost was cut three ways:
  the held frame's uniforms (~2.1 KB a draw) come from a host copy the stream thread writes beside the upload buffer
  (`AURORA_HELD_UNIFORMS=0` the old read-back, 1.1-4 ms a true frame; `_CHECK=1` compares both); a true frame draws from the
  bundles its pictures between replay, so each draw is recorded once (`AURORA_TRUE_BUNDLES=0` direct); a draw sets its index
  buffer, groups and immediates only when they change (`AURORA_DRAW_FILTER=0` every set). All three: same GPU work, picture sums
  equal (race 1091/1091 at 240 and 60, menu equal outside its own nondeterministic frames 135-429).
- Picture between writes gathered (on by default since Aurora dc88834; `AURORA_REDRAW_SCATTER=0` the old writes): the
  patched projections (~1400 blocks of 64 bytes, otherwise one write of the span from the first to the last, ~1 MB a
  picture) and the moved vertices (~40 queue writes) go as one upload and a small compute pass at the picture's start
  (`gfx/redraw_upload`). Owner240 ABBA pairs (drawbatch, 2026-11-19), render worker ms a picture between, gathered vs
  old: menu 2.9-3.2 vs 3.2, race 1.77 vs 2.15, picture-in-picture tile 3.5 vs 4.9. `AURORA_REDRAW_SCATTER_CHECK=1|2`
  draws a shot picture both ways (4 of 4 equal; in lockstep only the first few `AURORA_REDRAW_SHOTS` get saved).
- MMCSS "Games" for the worker only with `AURORA_RENDER_MMCSS=1` (a test): not shown to help. With the game's thread at
  normal priority the b88b8fe landing's check left 1130 frames not drawn; in the menu demo, off/on gave 3862/3544
  pictures between (0/7 catch-ups) with the game at normal priority and no clear difference with it in MMCSS.
- The presenter's "worker busy waits" (the `redraw:` line) are event waits (AURORA_PRESENT_SLOTS=1), not spins; the only
  spins are the pace hold's and the presenter's last ~0.6 ms after a high-resolution timer (the end line "pace" counts
  them: ~50 ms a 1800-frame run at 240).
- The menu demo at 240 sometimes falls to ~1100-1900 pictures between in 30 s with 10+ frames not drawn, whatever the
  switches and with no other game running; then every GPU pass is 3-5x slower (`AURORA_GPU_TIMES=2`). Compare menu
  runs in alternation, several each.
The run's end line `[aurora-present] redraw CPU: ...` gives the worker's own CPU a picture between (mean, p50, p90, p99)
and its items by kind; the `redraw:` line's "cost mean" is wall time (waits for a CPU and the swap chain included).
`AURORA_GPU_TIMES=2`: the end line "GPU parts" gives each op's GPU time a picture (passes by index, tasks by label, the
present's steps), true frames and pictures between apart.
What a picture costs the GPU (`AURORA_GPU_TIMES=2`, the owner's set: 2560x1440 window, EFB 2560x1697, HDR, MSAA 4, 16x,
motion blur, 240; race demo, Aurora 5651c1b): a picture between ~1.44 ms, a true frame ~2.05 (at 240: ~38% of the
RTX 4090's time). Between: the world's pass ~0.55, motion blur ~0.4-0.5 (prep compute, tiles, gather), HDR's HUD limit
~0.16 at its start (a resolve of the blurred EFB, the cut), the HUD's pass ~0.05, the display copy, the pass after it
~0.07 (the copy's clear of the EFB, and its resolve), present parts ~0.1 (resample, blit, HDR output). The marks are
empty compute passes without barriers, so a part's time can spill into the next; the sum is exact. Every EFB pass
resolves the whole EFB at its end (with MSAA): the HUD limit's end now reads the HUD pass's resolve
(`gfx::efb_resolved_fresh`; `AURORA_HDR_HUD_REUSE=0` the old way, `AURORA_HDR_HUD_REUSE_CHECK=1` compares both on the GPU:
0 texels differed): 1.50 -> 1.44 ms a picture between. The passes after the display copy are left out of a picture
between (Aurora d2e807f, `AURORA_REDRAW_TAIL=0` off, `_CHECK=1` counts): it presents its own copy and the next picture
begins with a whole clear; a picture or true frame after one that does not begin so has them drawn first (demo race: 4000
left out, 1351 true frames after one all began with a clear): 1.45 -> 1.38 ms. The menu has none (draws follow its copy).
The true frame's 12 offscreen passes (0-11, each a 512x412 copy) resolve the whole EFB, but that is not their cost: a
partial resolve (the part's samples copied, the GPU resolving them; ~/projects/aurora-gpu2/attic) saved ~0.005 ms a pass,
and it is not bit-exact: the GPU's resolve of the same samples differed by 1 f16 step at 71909 menu texels (HDR, MSAA 4)
with how the surface held them. Not landed.
Comparing start checks: `land.sh --check` of another Aurora than menu-dev's runs without a warm cache (start-check.sh
case 4): compare it only with another cold check (e0076aa 7 and 29 frames not drawn against 8df39b3 built the same way 40
and 108; menu-dev's own, warm, 0-2).

Draw classes (Aurora `redraw.cpp` `classify`, from each draw's own data):

- Offscreen pass (other size, or ends in a copy smaller than half the picture: shadows, portraits): none.
- `AURORA_TAG_VIEW` mark (our menu fixed to the view): none; sub-kind `AURORA_TAG_VIEW_FRAME`+j: the host's
  correction j (menu pages, Garage room and stand, CHOOSE's turning machines, the Garage backdrop's two scrolls: kinds
  6 and 7, `MENU_MARK(7)` and `(8)`, moved by the game's own law for the bands, `menu_garage.c`
  `garage_backdrop_host`); sub-kind `AURORA_TAG_VIEW_OWN` (255): none, and said to move by itself, counted apart by
  the check below (no user since native/btwscroll).
- The host's drawing (`gfx_frame.c` `overlay_call`, Aurora's host scope `GX_AURORA_HOST_SCOPE`, feature 16384):
  its `VIEW` mark's class, or none when unmarked (counted: the end line "redraw host drawing ... not marked as the
  host's N", which must stay 0). Inside it the game's own marks are not told (`sim_rule_mark_host`): a game draw
  site the host calls (the Garage cells) keeps the host's mark. gfx/README.md "The host's drawing in the pictures
  between".
- Orthographic (HUD): none, except a flat part (next); natively the name tags are the host's own flat slots (below).
- `AURORA_TAG_FLAT` mark with a slot told (flat parts, below): that slot's correction, a flat draw by the mark alone.
- Identity position matrix (trails, flames, sparks) all within 10 of one machine: that machine's; else the camera's,
  vertices near a machine moved by its move (full within 3, none at 8).
- Scaled model 4-40 above a machine (rank icon): `Icon`. Matrix translation within `Radius` 6 of a machine: that
  machine's. World-space draw near a machine: `ByVertex`. Else `World` (the camera's).
- Layer 1 draws of the followed machine use its tag (body, burner, shadow).
- `AURORA_TAG_OBJECT` mark with a slot told: that slot's correction, by the mark alone (object slots, below).

Object slots (`app/app_objects.c`; gfx/README.md "Object slots" and "One path for everything that moves by itself"):
the one path for a thing of the race that moves by itself in the world and whose next pose is in memory when the
pictures are asked (the game advances it before the frame's drawing). Its draw site calls the rule `object_slot`
(sim_rules_picture.c; rows in app-sites.tsv) with its record and `part` (the kind in the low byte, the site's own word
above), `mark_end` after its draws. `KINDS` in app_objects.c is the one table: a kind's reader gives the pose as the
product of terms the game's draw composes (place, turns, scale, a matrix), and its properties say the rest: `always`
(every one drawn moves: a slot at once; else from the frame after its pose changed), `place_only` (moved by its place
alone), `velocity` (the record's: the move is its own exactly when place = drawn + velocity; without one, when in line
with the move before: at most twice it and a unit, the camera's flight rule). A new thing is one KINDS row and a
reader. At the request (`app_core.cpp` `Redraw`) each slot's thing is read again and its own move in the world at each
picture's share goes between the camera's correction and the true view (`gfx_redraw_objects`,
`AURORA_FEATURE_OBJECT_SLOTS`; as many slots as the library says it holds, `gfx_object_slots`: 255 from Aurora
aurora/objslots, 128 before). Reads game memory, writes none. Today's kinds: Meteor Stream's meteors (streak, rock),
the course loop's placements posed from their own record (fn_1_9BBE4: the animated scenery of every course), the
countdown's starter (fn_1_1050D0: its turning pieces and its flight). Not covered: placements evaluated at their draw,
per viewer (flag 0x40000 or a list at +0x38; under a pixel where measured), placements drawn at a matrix their caller
gave (bg_for, bg_aur: no reader yet), a placement's bob (flag 0x100000: 0.0245 units a frame). `APP_OBJECT_SLOTS=0`:
none. `APP_OBJECT_LOG=1|2` (a measuring tool): what moves by itself at the draw sites by the game's own matrices,
whatever its kind can read: the end table by kind and sort, with 2 each such draw (place in the view). The end line: "app: object slots: N asked for by the draws, ...".

Marks: `gfx_draw_mark` sets Aurora's draw tag (`AURORA_TAG_BODY`, `_BURNER`, `_COURSE`, `_SCENERY`, `_EFFECT`,
`_SHADOW`, `_HUD`, `_VIEW`) from the game's own draw sites (`sim_rules_picture.c` `mark_*`) and from the menu
(`MENU_MARK`). Only `VIEW` and layer-1 tags change a class today; body marks are only counted
(`tagSame`/`tagOther`) as a check of the inferred class. `gfx_draw_ident` adds material/object identities for rays.

Cut (Aurora `frame.cpp` `held_cut_op`, `recording.cpp` `CutFrame`): pictures between start from the last pass that
begins with the EFB cleared whole, when nothing earlier is read later. `AURORA_REDRAW_CUT_LOG=2` says why a cut
was not used.

Cover (`gfx_cover`, only from `menu_gx.c` `menu_gx_scene_begin`): a full-cover view says the picture so far is never
seen or read again; Aurora leaves it out of the true frame and its pictures between (`GX_AURORA_COVER`), always. Aurora
checks each covered frame by the cut's rule and says a failed check (`aurora: cover: a cover's check failed`). This is "draw only what is seen": the game's drawing still runs,
the step is unchanged.

## VRR

As of native/vrr and Aurora aurora/vrr (2026-11-17; the runtime with it, Aurora 841e3d6 (520c731 read the wrong window: VRR was always greyed), shipped in menu-dev from eeb97405 on). Options > DISPLAY > "VRR (G-Sync / FreeSync)",
settings.json `vrr`, off by default (app/OPTIONS.md). Presentation only: the stream, the step, the game's camera and the run
ahead's plan are the same either way. (Black frame insertion, the second row native/vrr brought, was removed 2026-11-17 for CRT
simulation below: it was driven through VRR, and the owner chose the CRT beam simulator instead.)

- **Where**: Aurora `lib/webgpu/vrr.hpp/.cpp` (the display, the present mode, the measure), `aurora_present.cpp` (`apply_vrr`,
  `pace::vrr_hold`, `aurora_present_vrr`), feature `AURORA_FEATURE_VRR` 2097152. Native: `gfx.h` `gfx_aurora_vrr`,
  `gfx_aurora_picture_hz`, `gfx_aurora_picture_rate`, `gfx_picture_settings.vrr`; `app_core.cpp` (`AURORA_VRR=0|1` at every
  start, `TheScreen`, `TellPictureRate`); `app_menu.c` (the row's look).
- **What a display can do** is read, never assumed: tearing presents (`DXGI_FEATURE_PRESENT_ALLOW_TEARING`), the VRR
  range from the display's EDID as Windows keeps it (AMD's FreeSync block, HDMI's VRR block, or a continuous-frequency
  display's range limits spanning 2x or more; the top is the mode's rate now), the window covering its screen. The
  start's `[vrr] display ...` lines say it for every display.
- **Whether the driver's G-SYNC / FreeSync is on cannot be read** (no Windows or DXGI call says so; only the vendors'
  own libraries). It is measured while VRR is in use: the screen's refreshes (`IDXGIOutput::WaitForVBlank`) against the
  presents made, half a second at a time: `[vrr] measured on ...: N refreshes/s for M presents/s: VRR seen active` or
  `NOT active`. The VRR row says which. `AURORA_VRR_ASSUME_ACTIVE=1` skips the measure (a hidden window; a screen where
  the measure is wrong).
- **VRR's rule for the screen's refresh** (main's decision 2026-11-17: VRR must never cost a 240 Hz screen its real
  240): the program tells Aurora the pictures a second High refresh gives the screen (`app_core.cpp`
  `TellPictureRate`: the run ahead's own `PicturesASecond` of the setting and the screen's rate, 60 with it off;
  `gfx_aurora_picture_rate`, Aurora's `aurora_present_picture_rate`). When they fill the screen's refresh (within 2%:
  240 on 240 Hz, 60 on a 60 Hz screen) VRR is not put in use (`vrr::at_top`): the surface keeps its own present mode
  and the pace its fixed-refresh grid, exactly as with the row off, and the rows say "as with VRR off"
  (`gfx_vrr.vrr` = `GFX_VRR_AT_TOP`, 2). Under the refresh (the game's 60 a second, High refresh's 180 on a 200 Hz
  screen, Up to 120 on 240 Hz) VRR is in use. While CRT simulation is wanted VRR is
  not in use at all (`vrr::hold_off`: it needs the screen's fixed refresh), whatever the row says; as asked again after.
- **VRR in use** (the row on, the display able, the pictures under the refresh): the surface's present mode is
  Immediate (Direct3D 12: sync interval 0 with the tearing flag, the one a variable refresh follows in a borderless
  window), whatever Vertical sync says. Presents stay at or under the cap `max - max*max/3600` Hz (189 of 200, 138
  of 144): the run ahead's screen rate is that cap (`gfx_aurora_picture_hz`), so High refresh gives the largest whole
  multiple of 59.94 under it (180 on a 200 Hz screen). Each picture between goes out at its own moment after its true
  frame, and no present sooner after the one before than the screen's shortest refresh and 2% (`pace::vrr_hold`; the
  fixed-refresh grid of AURORA_PACE is not used meanwhile). `AURORA_VRR_PRESENT=fifo`: presents queue to the
  refreshes instead (a driver's VRR follows those too; they wait at the range's top instead of tearing).
- **Tests**: `AURORA_VRR_TEST_RANGE=<min>-<max>` (the window's display taken as one with that range, for a hidden
  run), `AURORA_VRR_ASSUME_ACTIVE=1`. The end's line `[aurora-present] pace: VRR: ...` (the presents' spacing with High
  refresh).

## CRT simulation (the Blur Busters CRT beam simulator)

As of native/crt and Aurora aurora/crt (2026-11-17, owner's decision: the motion-clarity option; the upstream fetched by the
owner's leave, github.com/blurbusters/crt-beam-simulator 734786a, MIT, THIRD-PARTY-NOTICES.md; the fetched copy and its hashes:
~/projects/crt-beam-sim/README.md). Options > DISPLAY > "CRT simulation (motion clarity)", settings.json `crtSimulation`, off by
default. Its runtime: Aurora 47be93f (aurora/live), shipped with menu-dev from 2026-11-17. Presentation only: the stream, the step and the game's camera are the same either way.

- **Where**: Aurora `lib/gfx/crt.hpp/.cpp` (the shader, a WGSL translation of `crt-simulator.glsl`; the presenting thread),
  `lib/aurora.cpp`'s tail (the true frame drawn into the simulator's source instead of the surface), `aurora_present.cpp`
  (`apply_crt`, `aurora_present_crt`), `gpu.cpp` (`select_present_mode`: Fifo while wanted), feature `AURORA_FEATURE_CRT`
  4194304. Native: `gfx.h` `gfx_aurora_crt`, `gfx_picture_settings.crt`; `app_core.cpp` (`AURORA_CRT=0|1` at every start);
  `app_menu.c` (the row, and the High refresh, VRR and HDR rows' lines while it runs).
- **The shader** as upstream, its defaults: GAMMA 2.4, LCD_ANTI_RETENTION on (with its slew), SCAN_DIRECTION 1 (top to
  bottom), SPLITSCREEN off, FPS_DIVISOR 1; GAIN_VS_BLUR 0.7 at 240 Hz and above, 0.5 at 120 Hz, in a line between (0.63 at 200
  Hz); FRAMES_PER_HZ = the screen's mode rate / 59.94 (the game's paced rate, not 60): 4.004 at 240 Hz, 3.337 at 200 Hz. Ours:
  its frame fetch reads the three pictures the thread binds (the upstream demo shifts one texture), and its beam position and
  FRAMES_PER_HZ come as numbers from the thread, which keeps the beam's phase.
- **Each refresh presented**: the true frame (59.94 a second) is drawn once into the simulator's source, in its one command
  buffer as always (`crt::published` after its submit). A thread of its own, `Aurora CRT beam` (time-critical), waits for each
  refresh of the window's screen (`IDXGIOutput::WaitForVBlank`, no lock held), then copies in the newest picture when it is new
  and presents one pass of the shader with VSync (Fifo, whatever Vertical sync says), right after the refresh. Nothing is queued
  ahead: the surface has two buffers, and a picture queued ahead made the next one's texture wait for the refresh, so the thread
  missed half its waits (measured). A present call that waits half a refresh leaves the next refresh's picture out, so a full
  queue never holds Dawn's device lock in a wait. A refresh the thread missed moves the beam on by the refreshes that went by
  (its clock is the screen's): a refresh's index is the time since the first wake over the mode's refresh, less the waits'
  usual lateness (followed slowly, at most 1/400 refresh a wake), rounded; a wait that returns again inside a refresh's blank
  is not counted twice. (Counting gap by gap counted 2425 refreshes in 10 s on 240 Hz: each extra one a scan with no
  picture, so a held one; counting from the earliest wake walked back with stray returns.) Hidden runs (2026-11-17, 45 s of racing): 0 to 6 refreshes missed in 2400 once racing, on 240 and
  200 Hz; on a loaded PC (other agents compiling) about half were missed and the game itself ran slow.
- **The beam and the game's pictures**: a scan is FRAMES_PER_HZ refreshes; the picture a scan shows is taken at the scan's last
  refresh before (the one that already paints its top: the shader's "current" frame). None newer then: the scan shows the
  picture before again (a console's late frame on a CRT: one picture held a scan longer, never black, never a band). The beam is
  locked to the game's pictures: each picture's arrival is compared with its aim (half a scan before the refresh it is taken
  at: the middle of the refreshes it can be taken in, as much room early as late) and the beam's phase nudged by at most 0.02 refresh a scan, so the two never drift apart
  (no picture held every ~16 s from 60 against 59.94). The shader's "older than 3 frames returns black" never applies: its
  three frames are always real pictures. An adaptive aim that rose with each held picture was tried and dropped:
  it went to a whole scan, pictures that came in pairs were then taken a scan early and the next scan held (11% held); with the
  aim at half a scan, about 1 scan in 100 held once racing (hidden runs, 240 and 200 Hz).
- **Only for 60 fps play**: it runs while the program tells Aurora 60 pictures a second (`TellPictureRate`, the same word as
  VRR's rule) and asks for no pictures between. High refresh and CRT simulation are one choice (2026-11-18, the owner's "something
  is setting the FPS to 60"): turning CRT simulation on sets High refresh Off, choosing Up to 120 / 240 turns it Off, both saved
  (`app_menu.c` option_step); High refresh Off never starts it by itself, and a settings.json with both on starts with High
  refresh, crtSimulation written false (`app_core.cpp` SettingsOf, app_settings_open). On a screen under 120 Hz it is greyed
  with the screen's rate.
- **Its stop leaves high refresh as it was** (Aurora aurora/crt-hfr, 2026-11-18): the pictures between of a true frame wait
  until the worker has counted its present (`pace::g_true_presented` against `g_true_sent`). The true frames the beam's thread
  presented were never counted, so after CRT simulation had run once, every picture between waited from then on and none was
  drawn until the next start (the owner's run: 935 true frames in a row from the first High refresh after it). `aurora.cpp`'s
  tail now tells `g_beforePresent` once for every true frame, presented by the surface or not.
- **The screen in HDR mode with the game's HDR off**: the upstream's own requirement is SDR=on, HDR=off ("Will NOT work well
  with some FALD and MiniLED"). Our SDR picture does not take the screen out of HDR mode: with Windows's HDR on for it and the
  game's HDR off, the row says to turn HDR on (the scan then uses the headroom) or Windows's HDR off. The owner's first try
  (2026-11-17, Windows HDR on, the 240 Hz screen with 1260 nits full frame: local dimming) was "just messed up"; its
  screenshot is one refresh, which by design is dark with only the bright pixels lit behind the beam and black ahead of it.
  `AURORA_CRT_SELFCHECK=1` (Aurora 2026-11-17) proves the pass itself: a still picture's refreshes over whole scans summed in
  linear light equal the picture times GAIN_VS_BLUR (240 Hz: 1.0004, worst row 0.93; 200 Hz: 0.9986, worst row 0.90; no row
  dark), so the shader, the formats (BGRA8Unorm, sRGB curve both ways) and the rows' mapping are right.
- **On time every refresh** (Aurora 89f0e6d): the beam's thread is time-critical and in MMCSS's "Games" task at critical
  priority; its first start raises the game's picture threads above normal (`thread::raise_picture_threads`, as
  AURORA_THREADS_UP's). Each second with refreshes missed is said (`[crt] N s in: M refreshes missed in the last second`,
  at most 10 lines a minute): a missed refresh shows the refresh before again, so that part of the scan gets its light
  twice and the next part none (a flicker). Hidden run, 240 Hz, once racing: 1 to 3 missed in 2400 (before: 4 to 47).
  What cannot be read: Dawn gives no swapchain (D3D12Backend.h: the device and queue only), so neither a present's own
  statistics (PresentCount against PresentRefreshCount) nor whether the window is in independent flip or composed by DWM;
  DXGI's own refresh count (IDXGIOutput::GetFrameStatistics) is refused for a window (DXGI_ERROR_INVALID_CALL), so the
  refreshes are counted on the clock (above). With Windows's HDR on, an SDR (BGRA8) surface is composed by DWM (Windows
  maps it to the screen's HDR with the sRGB curve and its SDR white level: the shader's own sRGB curve, GAMMA 2.4's, matches
  that exactly; the composition's own timing is not readable).
- **In HDR** (Aurora 2026-11-17, the owner keeps HDR): with the game's HDR on, the scan runs in HDR. The true frame's picture
  goes through the HDR final pass into the source (RGBA16Float scRGB, `present_format()`), and the pass works in linear light
  with no sRGB decode or encode. Each refresh's whole light is the screen's peak (`hdr::peak()`, the HDR path's own: the
  display's, or AURORA_HDR_PEAK_NITS), and the gain is 1, so the picture is as bright as without it, the headroom carrying the
  boost (`[crt] in HDR: ...` says how long the paper white's pulse is: 240 Hz, 240 nits paper, 1260 nits peak: 0.76 of a
  scan's 4.004 refreshes; the 200 Hz LG at 409 nits: 1.96 of 3.34). A pixel brighter than the peak a refresh can give is lit
  every refresh instead (as without it), never clipped. The self-check runs on it too (whole scans: FRAMES_PER_HZ the
  nearest refreshes / scans, 4/1 for 4.004 and 10/3 for 3.3367; over 4 refreshes of a 4.004 scan a dim pixel's short pulse
  at the bottom edge fell outside, 0.84 of that row in HDR): 240 Hz 0.9998 (worst row 0.9996), 200 Hz 0.9998 (0.9996).
  Hidden runs once racing: 240 Hz 1 to 3 refreshes missed in 2400 (one run of five missed 16% with the GPU busy with
  something else), 200 Hz 0 to 5 in 2000. **Fallback** (Aurora f3a29ac): a tenth of the refreshes missed 5 seconds in a row in
  HDR, from 10 s after the start (the start's own load, a cold cache compiling, missed a quarter for 3 seconds), sets HDR
  aside while it runs (`[crt] HDR set aside while it runs: ...`; `crt::hdr_set_aside`, apply_hdr asks HDR off; the row:
  "On, in SDR: the HDR scan could not keep up ..."; HDR tried again at the next start). In the menu demo with the owner's
  data (the try copy, hidden) the HDR scan missed 20 to 30% (17 to 80 a second) and was set aside after 14 s; SDR there
  misses 1 to 2%. The cause, measured and fixed below (**Its own queue**): the beam shared Dawn's one queue with the game.
  Still unknown: the screen's own HDR tone curve, ABL and local dimming follow each refresh (the upstream: "HDR boost adds
  banding", "Will NOT work well with some FALD and MiniLED"; the row says a screen with local dimming may still react).
- **Its own queue and swap chain** (Aurora 8df39b3, aurora/crthdr, 2026-11-17; replaces the Dawn surface path above for the
  beam's presents). Measured first (fence times on a watcher thread, hidden, the owner's settings, menu demo): the HDR menu's
  true frame takes 5.0-5.2 ms of GPU time (SDR 3.6-3.7 ms) against a 4.17 ms refresh at 240 Hz; on Dawn's one queue the beam's
  per-refresh work was done 2 or more refreshes after its wake in about 29% of refreshes (about half submitted behind game
  work), and its Dawn calls waited on Dawn's device lock while the menu compiled pipelines (up to 70 ms). A probe queue of our
  own finished its work within half a refresh 88% of the time and within one 98%, high and normal priority alike. Now: the
  true frame draws into three shared textures (SharedTextureMemoryD3D12Resource, simultaneous access; their DXGI shared
  fences, feature SharedFenceDXGISharedHandle, asked only when AURORA_CRT is set at the start); the beam's thread makes no
  Dawn call: on its own D3D12 queue (PRIORITY_HIGH; GLOBAL_REALTIME is refused without the privilege) it copies the newest
  picture whose work is done (one not done yet waits for the next refresh: the beam never waits for the game), runs the
  shader (an HLSL translation of the same WGSL, compiled by the shipped dxcompiler.dll at start) and presents its own
  flip-discard swap chain (3 buffers, Present(1,0), scRGB G10 for RGBA16Float, sRGB G22 for 8-bit). The window has one
  flip-model swap chain at a time: `gpu.cpp` `configure_surface` lets Dawn's surface go (and makes a fresh unconfigured one)
  while CRT is wanted, `crt::take_window` takes the window, and the beam's thread retries the swap chain each refresh until
  Dawn's is gone (refused with E_ACCESSDENIED for 4 to 23 tries, 33 to 243 ms; given up after 5 s: state NoD3D12, the row
  "CRT simulation is not available here", Dawn's surface configured again); `crt::give_back_window` hands it back. While the
  window is the beam's the render worker presents nothing of its own (`aurora.cpp` notShown, timewarp's warp job). Hidden
  runs, the owner's settings, 60 s after the first 10 s: HDR menu 240 Hz 0 missed (before: 0.6% by the thread's count, 29% of
  the GPU work late), 200 Hz 0 missed (before: 13-16%, HDR set aside at about 50 s); SDR menu 240 Hz about 0.1% (before 1-2%);
  HDR demo race 240 Hz 1 in 60 s; off/on 4 times and HDR set aside while running (ResizeBuffers to 8-bit) fine; self-checks
  HDR 240 0.9998, HDR 200 0.9997, SDR 1.0000. A missed refresh now also counts work done 1 refresh or more after its wake
  (fence time), not only the thread's own lateness. Dawn's cache keys unchanged (the shipped seeds all found). The swap
  chain's own frame statistics are logged but meaningless for a hidden window. Not proven: what the screen shows; whether the
  owner's window keeps independent flip with our swap chain; the 50-250 ms with no new picture when CRT turns on or off or HDR
  changes; a resize or fullscreen change while it runs; device loss. Test hooks: `AURORA_CRT_TEST_TOGGLE=<s>` (off and on
  every s seconds), `AURORA_CRT_TEST_HDR_ASIDE=<s>` (HDR set aside at s seconds as if it could not keep up).
- **Set aside while it runs**: VRR (`vrr::hold_off`). It starts once the window's swap chain is the beam's (`crt::take_window`,
  above); the start line `[crt] on: ...` gives the screen, FRAMES_PER_HZ, GAIN_VS_BLUR (SDR) and whether HDR is on.
- **The end's line** `[crt] at the end: ...` (or `stopped`): refreshes counted, waits for a refresh, refreshes the thread
  missed, presents, ones left out to drain the queue, present calls that waited, scans, pictures taken / held a scan longer /
  passed by a newer one, the pictures' arrival past their aim and the beam's nudges.
- **Tests**: `AURORA_CRT_GAIN=<0.1-1>` (GAIN_VS_BLUR), `AURORA_CRT_AHEAD=<0-2>` (pictures queued ahead, 0),
  `AURORA_CRT_MARGIN=<refreshes>` (the arrival's aim, half a scan without it).
- **Not proven by an agent** (hidden windows): how it looks; that the screen shows each present one refresh in turn (the
  thread's counts say what it made, not what the screen showed); banding on these two LCDs (the upstream: best on OLED, SDR,
  gamma 2.4, no strobing).

## Flat parts (the game's own 2D at the full rate)

`app/app_flat.c`, the rules `flat_*` in `sim/sim_rules_picture.c`, rows in `app/app-sites.tsv`; gfx/README.md "Flat
parts" has the measure, the reasons and the numbers.

- The game's 2D is packets: a part's function places them from a counter and queues them (`fn_1_4F734`), the queue is
  drawn later in the frame (`fn_1_4FD64`). The next true frame's place is not in memory when the pictures are asked.
- So the part's draw site calls the game's own function once more with the count one on (the call ahead): its packets
  are kept by the host and not queued, its sprite-grid words and its sounds are kept out of the game. The part's own
  packets are paired with them, drawn under a slot's mark (`AURORA_TAG_FLAT`), and at the request each slot moves from
  where it was drawn to where the game put it one count on, only if the part's count is then that one.
- Today: kind 0, FINISH! and the place stamp (`fn_1_15C6C0` from `fn_1_15DFD4`); kind 1, the intro's title card
  (`fn_1_D0428`), a shift part; kinds 2 and 3, the lap banners of `fn_1_15EFEC` (FINAL LAP's four flying
  pieces `fn_1_15E7F4`, called ahead on a copy of the HUD entry; the banner after lap 1, placed in the function's own
  lines, run twice by a loop row).
- Three ways to make a call ahead, by what the part's code allows: a function that takes the count (kind 0); a function
  that reads it through a pointer: `flat_copy`, the rules' own copy of the entry with the count one on (kind 2, only as a
  call's ARGUMENT: a pointer the game keeps in a struct is a game address); lines inside a bigger function: a loop row
  around them, the first pass under `flat_ahead` reading the count one on (kind 3, the lines must write locals
  alone). Text cannot be called ahead: every text call sets the game's shared text settings (39 functions write them).
- A shift part (`flat_part`, `flat_tell`/`flat_told`, `flat_shift`): a part whose place is a value the DRAW itself eases
  cannot be called ahead. Its row says, beside the game's own line, the same expression applied once more to the value
  just stored; every packet queued in the span (to `flat_end`) moves by the difference under ONE slot (a course name is
  145 glyphs). Nothing is called twice. The move is made only if the count is the next and the eased value still the
  one the draw left.
- Rule: a call ahead writes NO game memory and starts no sound. Every new part is proven with `APP_TEST_FLAT_AHEAD=1`
  (all of main memory, the data window and the locked cache compared around every call ahead: "0 bytes of game memory
  changed") and the end line's "sounds that reached the sound queue 0". The capture flag is thread-local: the rollback
  worker's steps never see it.
- Other switches: `APP_TEST_FLAT_LOG=1` (each part's packets), `APP_FLAT_PARTS=0` (off). Aurora's check reads the
  slots' draws: end line "redraw flat parts: ... moved otherwise W of M".
- Needs an Aurora with `AURORA_FEATURE_FLAT_SLOTS` (524288); without it nothing is told and the parts step as before.
- The name tags (`app/app_tags.h`, drawn by `menu/menu_tags.c` in the HUD's own host piece right after the post point:
  `gfx_set_hud_piece`, under the game's HUD and ours; each pixel depth-tested against the world at its anchor's depth, LEQUAL,
  never written; a mode's tag at the nearest depth) take the slots from the top, given before the game's own parts take theirs
  from the bottom (`app_tags_slots_held`): each tag's draws carry `AURORA_TAG_FLAT` with its slot inside the host's scope
  (`gfx_fzr_geom.c` imm_motion: a host draw of kind 10 is a flat slot's), and at the request (`app_core.cpp` Redraw,
  `app_tags_between`) each slot is told the shift of its anchor: the anchor moved by the camera's correction and its
  machine's own move in that picture, through the view's projection, and an ordinary tag's depth row moved to its anchor's
  depth there (menu's flat 2D: depth = ClipDepthScale x (z - P23)). One view only (no pictures between in split screen).
  Driver state `tags.between` holds each tag's place in the last request's pictures.

## Custom textures (Dolphin's texture packs)

Options' "Load custom textures" (app/OPTIONS.md). The work is Aurora's (recompcore `lib/gfx/texture_replacement.cpp`,
upstream's texture replacement with Dolphin's names); native only says where (`gfx_texture_packs`, gfx.h; app_menu.c
`custom_textures_apply`: the Textures folder, `APP_PATH_TEXTURES`, and `disc_pins_game.game_id`).

- **Names**: Dolphin's `TextureInfo::CalculateTextureName`: `tex1_WxH[_m]_<XXH64 of the base level at its block size>`
  `[_<XXH64 of the palette's used range>|_$]_<fmt>`; `_m` when the texture's min filter uses mips; `_mipN` files are its
  levels, `_arb` arbitrary mips. Looked up as Dolphin does: the exact name, then the palette wildcard `_$`, then `$`.
  C14X2's palette range is hashed with Dolphin's byte-order slip, so names match its dumps. Proof (2026-11-18): Dolphin's
  own dump (the 0.6.5 recomp's VideoCommon, course 1) against native's: all 411 textures both saw have the same names.
- **Which**: only textures with a guest address (the game's memory: `guestPhys`); host textures (`GX_AURORA_LOAD_TEXOBJ`)
  and EFB copies never. Packs off and no dump: no source key is made, nothing hashed (the off picture is byte-identical).
- **No stalls**: the pack folders are listed on Aurora's "Aurora texture packs" thread; replacements read and decoded on its
  low-priority texture workers; the game's own texture is drawn until the replacement is published, at most 4 MB a frame
  (`ReplacementPublishBudgetBytes`). Replacements live in Aurora's host and GPU memory (LRU, 4 GB), never in game memory.
- **The whole pack read ahead** (Aurora c668b82; Dolphin's "Prefetch Custom Textures", automatic, no row): a pack whose
  files fit a quarter of the GPU's own memory (Dawn's device-local heaps, at most 3 GB; 1 GB when the GPU does not say;
  `AURORA_TEXPACK_PREFETCH_MB=N` instead, 0 never) is read whole from the program's start, 32 files at a time on the
  workers, published behind the replacements a draw asked for within the 4 MB a frame. The F-Zero GX HD pack (1927 files,
  306 MB) is in GPU memory ~2.2 s after the start, in the menu's first frames; every texture after that, the start-line
  monitors' countdown too (a new texture every 2 frames, never in time otherwise), is drawn replaced from its first draw.
  A larger pack is read at first draws (thumbnails first, then the file). Why a race from the menu read nothing ahead
  before: the only read-ahead (`prefetch` from `prepare_static_texture`) is fed by a course switch's background race
  (gfx_dev.c `gfx_next_textures_*`, its stream's texture loads); a Solo race (Time Attack) is the game's own load in the
  shown instance and a Grand Prix race waits behind having drawn nothing, so no texture of theirs is known before its draw.
  The end line counts replacements at their texture's first draw: there / not yet.
- **Cost** (2026-11-18, course 1 demo race, 10-file pack): hashing 502 textures, 3.1 MB, 0.3 ms over 1800 frames;
  publishes 0.05-3.5 ms each on Aurora's thread; frame times as off (present p50 1.67 ms both).
- **Dump**: `PICONET_DUMP_TEXTURES=1` (Textures\Dump\GFZE01) or `=FOLDER`: Dolphin's Dump Textures, PNG, level 6, each name
  once, `_mipN` files; written on the "Aurora texture dump" thread. `_arb` is not detected (Dolphin's default too).
- **Logs**: `AURORA_TEXPACK_LOG=1` prints each replacement published (its ms) and each read ahead; the end of a run prints
  the textures named and the replacements' totals.
- **Not done**: DXT3 (BC2) DDS (Aurora has no BC2 format); not yet tried: the row switched in a running game, the Textures
  folder moved in Storage, real community packs.

## Captures

- **Test pictures**: `gfx_config.shots` / the program's `--shots PREFIX:N,..` write `PREFIX-aurora-<copy>.png`
  from Aurora's own readback. A shot of a picture between also writes `PREFIX-draws-<copy>.csv`: each draw's class,
  pass, tag and nearest machine (`redraw.cpp` `write_table`). Read that table first for any high-refresh fault.
- **The player's screenshot** (F12, app_window.c): `gfx_screenshot(path_utf8)` -> Aurora's `aurora_present_screenshot`
  (`AURORA_FEATURE_SCREENSHOT` 1048576; a missing bit or export: `GFX_SHOT_NONE`, the key does nothing). The first true
  picture Aurora draws after the ask goes through the test shots' readback (the display copy: game, HUD and menus as drawn,
  at the render size, before the colour filter and the window's scaling) and is written as an opaque RGB PNG (libpng, level
  6) on the shots' writer thread; `gfx_screenshot_done` gives the newest finished number and whether it was written. One at
  a time (a second ask while one is on its way is refused). HDR on: the float picture cut at white, as the test shots' PNG
  (the stage clamps' SDR picture; the range above white is lost). The presenter waits for that one readback: one hitch.
- Test shots and the screenshot share one PNG writer (Aurora `lib/gfx/png_io.cpp` `write_png_file`, libpng): the test
  shots RGBA, stored (level 0, so the writer keeps up with a film).
- `gfx_take_picture`: the newest finished picture without a window (tests, gfxrun). With the program's window none
  comes back.
- **EFB copies**: the game's copies go through Aurora as on the console. Our copies to host targets are named by a
  host key (`gfx_host_copy_key`, `AURORA_FEATURE_HOST_COPIES`); `gfx_host_forget_copy` frees one. The menu's
  keep/lay families (`menu_gx_rect_aside/_back`, `menu_gx_picture_keep/_back`, `menu_gx_layer_keep`, the
  `KEY_T0..T2` blur keys) are EFB round trips inside the live frame: handbook/menu.md.
- `gfx_render_size`: render vs logical size, so a copy can be 1:1 (`menu_gx_rect_exact`).
- **Capture programs (OBS)**: OBS's Game Capture hooks the swap chain through its implicit Vulkan layer
  (`VK_LAYER_OBS_HOOK`); the game enables no layer and disables none. The start says the layers the loader offers
  (`[vk]: Vulkan layers the loader offers ...`, lib/vk/vk_core.inl `make_instance`); the swap chain's size, format,
  colour space and present mode at the start and at each remaking (`[vk-present] swap chain N (why)`), the window
  mode (`app: window:`) and the GPU (`[vk]: using GPU`) were already said. Window match: title `Piconet`, class
  `PiconetNative`, exe `Piconet.exe` in installed copies. Measured 2026-12-02 (OBS 32.0.2, RTX 4090, HDR desktop;
  agent_docs/obs-win-1/STATE.md): hooked in every mode and through every swap chain remaking; HDR10 needs the source's
  RGB10A2 space Rec. 2100 (PQ); BitBlt is black; WGC needs Force SDR on an HDR desktop.
- **Without present wait (a Radeon's log; amdlog-1, 2026-12-06)**: AMD's Windows driver on RX 5000 / 6000 has no
  `VK_KHR_present_wait`, so `lib/vk/pace.cpp` has no latency wait there (FIFO's 3 images may queue two presents behind the
  screen). Logged only, on such a device only (`lib/vk/present.cpp` NoWaitLog; nothing waits on it, no image count, mode or
  present changes; a device with present wait prints none of it):
  - At each swap chain, after `[vk-present] swap chain N`: `no present wait on this device: the surface's image count least
    L, most M (we made K, MODE); composite alpha offered/taken; transform now/offered; usage offered` (the driver's surface).
  - Every 10 s: `[vk-present] no present wait, the last 10 s: N acquires (MODE): the acquire call p50 / most; X handed back an
    image not yet free; Y still not free at the next acquire; Z with no fence to look; P presents: the present call p50 /
    most; F acquires found no image`. Each acquire gets a fence that is only LOOKED AT (timeout 0) just after the acquire and at
    each later acquire, never waited on.
  - Reading it: acquire calls of about a refresh less the frame's work, with X near 0 = the driver blocks in the acquire until
    the presentation engine lets an image go: it FLIPS and FIFO holds us. Acquire calls near 0 with X near N = it hands the
    image back early and the frame's GPU work waits for it in the queue (seen in `[vk-pace]`'s true frames' GPU done after the
    tail's submit and "late by 2 ms", printed while pictures between are drawn). Acquire calls near 0 with X near 0 = the
    image was free at once: the driver COPIES (composes), or the queue never filled. Y = images still held a whole frame
    later: the queue ran deep. A present call of a refresh or more = the driver blocks in the present instead. Not had
    without changing behaviour: the moment a picture reaches the screen (that is present wait itself), and the GPU done time
    at 60 (its empty submit runs only with pictures between).
  - Ask a Radeon player for `%LOCALAPPDATA%\Piconet\Logs\piconet.log` as a file after a Piconet practice race at Up to 240 and
    one at 60 with VSync on. agent_docs/amdpace-1/STATE.md has the measurements behind this.

## Mirror mode (mirror-1, 2026-12-13)

- The host's Mirror mode (app/app_mirror.h, handbook/app.md "Mirror mode") rides on GX_AURORA_POST: flags bits 8-9
  (`GX_AURORA_POST_MIRROR_SHIFT/_MASK`, GXAurora.h) say the columns, 0 none. `gfx_set_mirror(seen, columns)`: gfx tells
  `seen` each shown view at `gfx_run_view_hook`'s 0 and asks `columns` at `gfx_run_post_point` (every shown frame; only
  the race's own post carries them, never the overlay's after the Garage's room). Sent only to an Aurora with
  `AURORA_FEATURE_MIRROR` (32: `gfx_aurora_has_mirror`).
- Aurora (`lib/gx/mirror_vk.cpp`): the POST handler (lib/fzr/stream.cpp) pushes a "Mirror" encoder task after the motion
  blur's (the blur reads world, motion and depth as drawn) and before the scene load's keep (a dissolve keeps what is
  shown). The task copies the EFB's colour (MSAA resolved, post_vk `take`) and draws it back mirrored in each column of
  the display copy's rectangle (texelFetch, no filtering; columns of whole pixels, the last taking the rest); again in every
  picture between (`.again`). Then the depth: its depth aspect copied out and back one pixel column at a time, each to
  its mirrored place (vkCmdCopyImage, MSAA alike), so what tests depth after the post (the name tags) meets the world
  where it is shown; for that every depth target (`vk.cpp` `target_for`) has TRANSFER_DST. Motion and stencil stay as
  drawn. A format or MSAA change retires the old pipeline (`vk::retire`).
- Test: unverified on a GPU (the depth copies included); the fragment stage compiles (glslang, Vulkan 1.3). A check: a race with the row on, a
  shot (`wincheck.sh --shots`) against the same frame off, flipped (`piccmp.py`), the HUD's area excepted.

## Android (L-ANDROID.3, 2026-12-13)

- **Build**: `port/android/build-renderer.sh ABI` builds aurora-present with the NDK's CMake toolchain into
  `port/android/build/native/ABI/libaurora-present.so` (Android packs only `lib*.so`: the target's prefix is `lib` there;
  it links `android` and `log`). SDL3 is the renderer's line (3.4.20, `AuroraDependencyVersions.cmake`), built shared: the
  APK's one `libSDL3.so`. Every other dependency is fetched by the renderer's own CMake. No SPIR-V pack ships (its tool,
  `fzr_spirv_pack`, is a target program the build machine cannot run; the first start compiles the stages).
- **Code**: the surface is `VK_KHR_android_surface` from SDL's `SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER`
  (`vk/present.cpp`, before the `__linux__` branch: Android defines `__linux__` too); the loader is `libvulkan.so` when
  `libvulkan.so.1` is not there (`vk_core.inl`); bionic's `sched_getaffinity`/`sched_setaffinity` stand in for
  `pthread_*affinity_np` (`thread.cpp`); the thread sampler (`AURORA_THREAD_SAMPLE`, RIP and glibc's backtrace) is
  Linux x86-64 only (`AURORA_TSAMPLE`); on Android a tap is the left button again (`window.cpp`,
  `SDL_HINT_TOUCH_MOUSE_EVENTS` 1: the menus' touch, handbook/menu.md "Touch").
- **Proof** (CI `android` / `shell`): built and linked for arm64-v8a and x86_64 (NEEDED: libandroid, liblog, libSDL3,
  libm, libz, libdl, libc), packed into the APK, and on the x86_64 emulator the shell's stand-in loads it and finds
  `aurora_present_start` (`start: renderer: ...`). Not started there: the stand-in has no game to draw.
- **Known open**: nothing drawn on Android yet (the program's own window and its start on Android are not there:
  handbook/app.md "Android"); frame time with 30 machines unmeasured (a device, L-ANDROID.8); the library is large
  unstripped (Gradle strips it in the APK).

## Invariants

- The stream is the game's. Game behaviour comes from the decomp through site rows (`gfx-sites.tsv`,
  `app-sites.tsv`, rule rows); asm-only functions are faithful translations as in `gfx_asm.c`. Never hand-write
  game drawing.
- Drawing never changes what the step reads. A presentation switch turns colour/alpha writes off
  (`gfx_hud_layer_begin`) rather than skipping game code that also moves state (HUD byte G+0x10 stays the game's).
  Known crossings are listed in `port/facts/rollback-state.tsv`; see handbook/sim.md.
- Our art, buffers and copies live in host memory (host lists, textures, copy keys), never game heaps.
- One camera: the drawn view is the game's camera; the view hook rewrites only around `fn_1_5948` and restores after.
- Draw only what is seen: hidden parts are left out by Aurora (cover, cut, `gfx_background`), never by skipping
  game code the step needs.
- Pause never changes the race: no pictures between while paused (runahead.cpp `InTheRace`, `CourseFrame`).
- Pictures between are picture only: nothing of the game's runs again or is written for them, in any phase. A flat
  part's call ahead runs the game's own placement function at the true frame's drawing, with no write to game memory.
- Every main-memory writer outside the game's flushes calls `gfx_mem_written`.
- A newer Aurora feature is always gated on `aurora_present_features`; an older DLL must still run.

## Switches (environment, tests only unless said)

(nogxC2 B6: the cut-out's AURORA_FZR_* switches and step F's assertion switch are gone, with no row; F's set is the only path.
render1-vk76: every fallback, compare and old-way switch is gone too, with no row.)

`GFX_DL_INLINE`, `GFX_DL_CHECK`, `GFX_TEX_WRITES`, `GFX_TEX_WATCH`, `GFX_LAYERS`,
`GFX_LAYER_DEBUG`, `GFX_NEXT_TEXTURES`, `GFX_WT_LOG`, `GFX_BG_STATE`, `GFX_DEV_DEBUG`, `GFX_READ_TIMES` (the GPU side's
reading by part: all, list cache calls and their compare, lists in place, the hand-over to Aurora; an end line), `APP_OVERLAY_PARTS`
(the overlay's parts by page and the game's FIFO read before it, `gfx_fifo_catch_up`; an end table), `GFX_DRAW_TIMES` (draw-half
CPU time), `GFX_AURORA_STATS=1` (the `gfx: Aurora: N frames in, M drawn` line the start check reads),
`GFX_AURORA_WAIT_DRAWN=1`, `GFX_AURORA_LOG`, `GFX_PACE_LOG`, `AURORA_TEST_LOCKSTEP`, `AURORA_DRAWS_BLOCKING`,
`AURORA_TEST_RENDER_SCALE=N` (50-100: Render scale in a hidden run), `AURORA_REDRAW*`, `AURORA_MBLUR_TIE=0` (the blur's old tile maximum: "Motion blur" above), `AURORA_RETAIN_LOG`, `AURORA_RETAIN_BUDGET`, `AURORA_PART_STATS=N`
with `APP_DRAW_PARTS=1` (draws and decode by the game's draw-mark kind; the game thread's drawing by task). `PICONET_DUMP_TEXTURES`, `AURORA_TEXPACK_LOG`: "Custom textures" above. Most default on when the Aurora has the feature; `=0` turns off.
`AURORA_REDRAW_COST=N` (a
`[redraw-cost]` table every N pictures between: the render worker's own CPU of each stretch of a picture between; with
`AURORA_REDRAW_LEAVE=1,2,4,8,16` the pictures in turn whole and without one kind of command, wrong pictures, a measure only:
1 GX bundle runs, 2 GX draws drawn directly, 4 custom draws, 8 batch draws (drawn directly, and those recorded into GX
runs: such a run is executed from a second bundle recorded without them), 16 tasks that run again,
`AURORA_REDRAW_LEAVE_TASK=TEXT` by label, 32 the between task, 64 texture copies, 128 a render pass of no draw, 256 a render
pass that ends in a copy of the EFB into a texture; a `[redraw-cost] bundle runs` line every
600 true frames). `AURORA_CUSTOM_BUNDLES=0` (no custom draw recorded into a bundle run). `AURORA_KEEP_RUNS=1` (off by
default; `=ab` a measure): GX bundle runs equal to a run of the true frame before keep its bundle.
`AURORA_TEST_FRAME_BUFFERS=<bytes>` (the uniforms and storage start that small and grow: "The frame's buffers" above). `AURORA_FZR_LIST_KEEP` (ON by default; `=0` the old path): a stored list's draw whose form, layout, value-group ids, list content, span, target layout, texture stamp and texels are unchanged takes the binds, samplers and tables of its last full pass (models.cpp `keep_check`); `AURORA_FZR_LIST_KEEP_VERIFY=1` makes every would-be hit a full pass and compares each kept field (`[fzr-keep]` lines, `differ` must be 0). `AURORA_FZR_LIST_KEEP_VERIFY=N` (N > 1, nogxY) does so for every Nth hit only and keeps the others: a paced run's sample (start-check: 256); =1 for the exact and lockstep checks. `AURORA_FZR_REC_LEAN` (ON by default; `=0` the old path): the game thread's recorder with the same ids, rows and counts (a BP write of the held value with no act returns at once, moved groups by their set bits, the writer's hot counts per instance, a "same" host packet writes its kind only; rec.cpp). The kept hit, lean (always): its pending counts read before they are exchanged, an equal bind not assigned again (texture.cpp). `AURORA_FZR_TRANSPORT` (ON by default; `=0` the old stream; off by itself under `AURORA_TRACE` and with a stream file, which record the stream): THE TYPED FRAME LIST. The native reader (gfx_dev.c) writes a shown frame as entries (8-byte head: kind, complete, the command's length, size; then the command's original bytes: a host command with its follow, a BP copy, or a run of stream bytes) into buffers the library lends (`aurora_present_list_alloc` / `_put` / `_free`), handed over whole: no frame vector, no 32 KiB feed into the pipe's buffer, no framing for a whole entry (lib/fzr/tlist.cpp, stream.cpp `walk`: an entry is dispatched in place only when the framing is idle and it is whole by the reader's own length table, else its bytes are read as stream bytes, so the dispatch is the stream's, call for call). The pieces fed and not read (frames not drawn) are bound: a LOUD line past 8 pending, a drain at 64 pieces or 64 MB; `[fzr-tlist]` lines by window and at the end, and `[fzr-mem]` (page faults, commit, working-set peak, both settings). The stage instrument's rows end with `| max` (the longest single clocked entry: one stall scaled by the sampling is not a per-call cost). `AURORA_FZR_ROW_RETIRE` (ON by default; `=0` the old path): the readers' row index lets a taken-back chunk's rows go in the order they were scanned, a few at every scan, instead of one pass over the whole index at 2^17 rows (9.6-13.1 ms on the stream thread every 300-600 frames; rec.cpp `rows_retire`); what a read returns is unchanged. `AURORA_FZR_ROW_STATS=1` (off; a measure, never in a result's run): the row reads' counts with the kept line, each list call's record clocked whole (calls over 1 ms, the longest), the index's sweeps and the readers' waits for it (`[fzr-rec] (nogxX)` lines). A stage clocked 1 call in 61 (`AURORA_STAGE_CPU`) shows a single stall x61: read a lap's outlier window against `AURORA_FZR_ROW_STATS` before calling it a per-call cost. `AURORA_TEST_BIND_GROUP_RACE=<n>` and `AURORA_TEST_NO_DEVICE_LOCK=1`: "Aurora's threads and Dawn's device lock" above.

## How to test and prove

- House run rules apply (handbook/README.md): hidden, muted, no adapter, bounded `--frames`, under the locks, throwaway user
  folders, shots only by the renderer's capture, few of them.
- **Which GPU drew** (lib/vk/vk_core.inl `make_device`, the choice lib/vk/gpu_choice.hpp `choose_gpu`, hotfix-071c): every
  device is checked against the requirements' one list (lib/vk/requirements.hpp `req::first_unmet` over plain facts, filled
  by vk_core.inl `first_unmet`; 13: amd-072 added the resources a stage >= 8,256, the table's layout's stage total; gpu-1
  piece 1 replaced the EDS3 blend row by dual-source blending (dualSrcBlend, maxFragmentDualSrcAttachments >= 1), piece 2
  deleted the vertex input row (VK_EXT_vertex_input_dynamic_state: no draw sets a vertex input any more), piece 3 the
  graphics pipeline libraries row (every pipeline whole); intel-1 moved the three texture rows to the UPDATE-AFTER-BIND limits and added descriptorBindingSampledImage-
  UpdateAfterBind: "The texture table and the device's limits" below), one line each:
  `[vk]: GPU N: NAME (KIND, api, driver): can present to the window; meets the requirements` (or `lacks WHAT`), then
  `[vk]: using GPU N (NAME): WHY`. The game takes a discrete GPU that presents and meets the list, else an integrated one,
  else (only when no discrete or integrated GPU presents: lavapipe on Linux by `VK_DRIVER_FILES=.../lvp_icd.json`, a
  virtual GPU) any other; none: the start fails naming the first discrete GPU's lack (else the first integrated one's).
  Test: tests/vk_gpu_choice (no device, `-DAURORA_VK_BENCH=ON` or by hand as its CMakeLists says: `vk_gpu_choice: PASS`);
  `AURORA_TEST_UNMET=1` counts multi-draw indirect as missing on every device (the start's message).
- **The texture table and the device's limits** (intel-1; Intel UHD on Windows refused 0.7.33: its plain limit is 200 sampled
  images a stage). The table's set (lib/vk/table.hpp, 8,192 views) is UPDATE-AFTER-BIND: its set layout (sets.cpp
  `set_layout`, the table's set only: UPDATE_AFTER_BIND_POOL + the binding's UPDATE_AFTER_BIND) and its pools (table.cpp,
  UPDATE_AFTER_BIND_BIT); the device enables descriptorBindingSampledImageUpdateAfterBind (required). Such a set counts only
  against the update-after-bind limits (Intel: 1,048,576 a stage); every set without the flag counts against the plain limits
  and the update-after-bind ones. The table's rule is unchanged: a version is never written once a frame may bind it. (amd-5)
  A NEW VERSION IS WRITTEN WHERE IT DIFFERS, NEVER COPIED: each slot has a stamp bumped at its change; a version is a set
  taken back from the spares (sets the frames that bound them let go: at most 16 kept) or allocated, and only the slots whose
  stamp differs from the set's own are written (one VkWriteDescriptorSet a run of slots). Before, each version copied the
  whole last one (8,192 descriptors, VkCopyDescriptorSet): the copy READS descriptor memory, which AMD's Windows driver keeps
  in GPU memory the CPU reads uncached, so a frame making tens of versions (the Garage: 19 in one walk) stalled 100 ms to
  3.6 s on a Radeon (0.7.50, a player's RX 6600 XT; 0.014 ms a version here). `AURORA_VK_TRY=tablecopy`: the copy as before
  (a comparison only). Every 600 frames `[vk] (amd-5) the texture table since the start: N versions (the most in one true
  walk, from spares, sets allocated and their ms, pools), descriptors written in writes, copied, vkUpdateDescriptorSets ms, the
  versions' ms; spares kept, freed; the way`. THE CHECK OF EVERY LAYOUT (lib/vk/layout_limits.cpp, installed by make_device before any layout): every set
  layout, pipeline layout and update-after-bind pool the renderer makes is judged as the specification does (per stage and per
  layout, plain for the sets without the flag, update-after-bind for all; push sets, bound sets, push constants); over a limit:
  `[vk-limits] OVER THE LIMIT: pipeline layout N, STAGE stage: HAVE WHAT (LIMIT NAME) > LIMIT` once (the layout is made; ask a
  player's log for this line). `AURORA_TEST_LIMITS=intel` replaces every device's descriptor limits by the Intel report's
  (vulkan.gpuinfo.org 30486 / 38533) before the list and the check read them, and says each pipeline layout's counts
  (`[vk-limits] pipeline layout N: ...`). NON-UNIFORM SAMPLING (gen.cpp `nus`): glslang leaves the OpSampledImage of
  `sampler2D(gtab[nonuniformEXT(i)], s[nonuniformEXT(j)])` undecorated; the constructor is wrapped in `nonuniformEXT(...)` so
  the image instruction's operand carries NonUniform (the texts change: one cold preparation after the update; the seed holds
  configs, not texts, and is unchanged). THE WALK (intel-1, `AURORA_TEST_LIMITS=intel`, the menu over the demo race with
  motion blur: 20 pipeline layouts, 0 over a limit): the table's layouts (3-4 sets, the table's one update-after-bind) take a
  stage 8,192 sampled images + 6 other resources against the update-after-bind limits, and in the sets without the flag 16
  samplers, 5 storage buffers, 1 dynamic uniform buffer (Intel plain: 64 / 200 / 16); Dev::layout 8 sampled images + 8
  samplers + 3 storage buffers; the passes (copies, scene load, motion blur, filter, present, ring) at most 3 samplers, 2
  storage images, 2 storage buffers a stage; push sets at most 5 descriptors (32). Not made in that run: RT's layouts.
- **A pipeline the driver refused** (amd-072; an AMD RX 6650 XT's Windows driver at the first start): a pipeline of the
  game's that `vkCreateGraphicsPipelines` refuses no longer ends the process from the maker thread (VKCHECK's exit 3): the entry
  fails, `[vk] pipelines: REFUSED BY THE DRIVER (N): WHAT of text H: vkCreateGraphicsPipelines returned R (NAME)` once a refusal,
  and the first one's words go to the host (lib/vk/pipelines.cpp `refused`, Aurora `aurora_present_pipelines_refused`, native
  `gfx_pipelines_refused`). app_main.c `pipelines_refused_noted` (the start gate's turns, every frame's end) ends the gate, and the
  program ends at that frame's end by its one end path (the hang bound armed; exit 70) with the last resort's message:
  `Piconet can't start: the graphics card's driver could not make the game's graphics pipelines (...)`. No other way of drawing.
  (app_fail from inside the gate's turn left Aurora's stop waiting on its thread with no bound: never end the program mid-gate.)
  `AURORA_TEST_PIPELINE_FAIL=1` counts the first pipeline of a told form as refused (the driver not asked): the message's test.
  `AURORA_VK_TRY=WORD,...` (vk.hpp `vk_try`; OFF by default, never a player's default): experiments for a driver that refuses
  or misdraws them, one build trying each on such a card: `nocache`, `serial`, `nowave`, `nonu`; (amd-0731, the black screen on
  the same cards) `asamd` (make_device answers as those Radeons for the answers the code branches on: present id + wait 0,
  swapchain maintenance 1 0; its own line `[vk]: AURORA_VK_TRY asamd: ...`), `fifo` (plain FIFO, no present
  mode switched; `[vk-present] swap chain ... FIFO`), `sdrsafe` (no VK_EXT_swapchain_colorspace on the instance: the surface lists
  sRGB only, and the swap chain is SDR whatever HDR asks); (lost-1) `lost` / `lost=N` (below).
  `bgra` (the SDR swap chain B8G8R8A8_UNORM where listed: AMD's driver lists R8G8B8A8_UNORM first). An ordinary window instead
  of Borderless needs no word: Alt+Enter or Options > DISPLAY, or `APP_WINDOW_MODE=1` at the start.
  (amd-5) `tablecopy` (the texture table's versions copied whole, as before: above), `slowbatch=N` (a test of a slow PC: N ms
  of each true walk's batch phase slept, an eighth at each marker; frames are left out to catch up and kept tiles made as on
  a slow Radeon). One `[vk] AURORA_VK_TRY, the renderer's try words in force (experiments, never a player's default): WORDS`
  line at every start, `none` when none. A PLAYER'S TRY (amd-5, app_main.c `vk_try_start`, no new environment variable): the
  words from the command line's `--vk-try WORDS` (the Velopack stub's arguments after `--` are not proven to reach the game), from a
  file `vk-try.txt` beside settings.json (words split by spaces, commas or lines; `#` notes to the line's end; letters, digits,
  `=` and `_` kept, lower-cased) and from AURORA_VK_TRY at the start are joined and set as AURORA_VK_TRY before Aurora loads;
  the log's top says `start: try words: WORDS|none: ...` with where each came from. THE LONG WALK LINE (vk.cpp frame_end):
  a true walk over its bound says `[vk] walk: frame N LONG ...` (its first 24, then at most one a second, with the count not
  said) and a second line `[vk] walk: frame N LONG (amd-5), the batch phase's X ms: the texture table's versions (spares written
  again, sets allocated in ms, pools made; descriptors written in writes, copied; vkUpdateDescriptorSets ms); kept sets made
  N in ms; pipelines bound for the first time in the run N in ms; draws' pipelines looked up anew N in ms; draws recorded N in
  ms (state commands, indirect draws); [slept N ms (slowbatch),] X ms the rest (the models' rows, our lookups); the table's
  spares N`. Short frames pay only the counters. RETIRES IN A TRUE WALK (amd-5, vk.cpp `retire`): what is retired while a
  true frame's walk records goes with the NEXT true frame's slot, never its own: the pictures between re-execute the true
  frame's recorded pieces until the next true frame, so a set it retired was freed while still bound (the old texture table's
  versions, vkFreeDescriptorSets on a set a pending command buffer uses). (gpu-1 piece 3 deleted the library words `dropmod`,
  `nolto`, `keepdup`, `linkfmt`, `stagefmt` and `nolib`: said as unknown now.) Renderer switches have no SWITCHES.md row: switches.py scans app, menu,
  net and gfx only, and its check refuses a row the scanned tree does not read. (The EFB copies AMD made are made with their modules alive until the link
  and no VkPipelineCache: lib/gx/post_vk.cpp `graphics`.)
- **A lost device, any failed Vulkan call** (lost-1, 2026-12-08: a player's RX 6600 XT on AMD's Windows driver 26.11.2, 0.7.50,
  `vkQueueSubmit2 ... failed: -4 (line 284)` = VK_ERROR_DEVICE_LOST at frame 53, ~0.2 s after the cover's lift). No thread of the
  renderer calls exit any more: before, VKCHECK's exit(3) ran the program's exit handlers on the render worker beside the game's
  thread; they read the game's arena through `ppc_mem_bias` (null on a thread that never ran game code: `app_os_mapping_report`
  read 0 + 0x90200F88, the instance page's machine-table record), a crash box, a frozen window, a process that never ended.
  Now every VKCHECK (vk.cpp; device.cpp and vk_core.inl through `VK_FAILED`), a submit and its fence wait (the result taken
  under the queue lock, said after it), `vkDeviceWaitIdle`, and DEVICE_LOST at acquire, present and the frame-done watch go to
  lib/vk/lost.cpp `failed`: ONE line `[vk] DEVICE FAILURE: CALL returned R (NAME) at FILE:LINE on thread ID "NAME"; the
  Commands' kind; frame N; M ms after the cover's lift`; on a lost device what the driver tells (VK_EXT_device_fault, enabled
  in make_device where offered, deviceFault only: `[vk] device fault (...)`: its description, address infos, vendor infos; the
  start says `[vk]: DEVICE FAULT REPORTS (VK_EXT_device_fault): enabled | listed, its feature not offered | not offered`); for
  the frame's own submit (frame_end's `lost::Scope`) `[vk] the failed submit held: ...` (the items' indirect draws of the walk,
  the most commands in one, textures made and uploads this frame) and the walk's counts (`[vk] walk (the frame whose submit
  failed)`); and the recent past, since the GPU may have faulted on an earlier submit not yet done: `[vk] the frames submitted
  last (the GPU done up to frame D ...)` with the last 6 frames' passes, draw commands, indirect draws, pipelines bound for the
  first time, textures made and uploads, each `done` or `NOT known done`, and `[vk] the last N images and buffers let go` (the
  last 32 destroys with the frame walked and the frame done then). Then the words go to the host (`aurora_present_device_failed`, native `gfx_device_failed`) and Log.fatal stops
  the renderer for the run (aurora_present.cpp `on_fatal` parks that thread; no "the game is still running" notice for a device
  failure). app_main.c `device_failed_noted` (the start gate's turns, every frame's end) ends the program at that frame's end by
  the refusal's path: the last resort's message (a lost device: `Piconet stopped because the graphics card stopped responding.
  Start the game again. If it keeps happening, updating the graphics driver may help.`), the hang bound, exit 70. A second
  failure on another thread: one `(again, after the first)` line, that thread parks. The belt (app_launch.c): an exit() of a
  library's on a thread that is not main's and has no `ppc_mem_bias` runs none of the game's end handlers (`app: the end:
  exit() was called on thread N, not the game's ...`), tells the player once and ends the process at once (exit 70).
  Test: `AURORA_VK_TRY=lost` (the third true frame's submit after the cover's lift answers VK_ERROR_DEVICE_LOST, the driver not
  called) or `lost=N` (frame N's). `AURORA_VK_TRY=robust` (an experiment for a player whose device is lost, never a default):
  robustBufferAccess and robustImageAccess enabled where the device has them (`[vk]: AURORA_VK_TRY robust: ...`): a loss that
  goes away with it was an out-of-bounds read. (amd-6) ON BY DEFAULT ON AMD's OWN DRIVER (driverID AMD_PROPRIETARY: Windows'
  Adrenalin; RADV and every other card unchanged), a stop-gap for the lost device of a player's RX 6650 XT on 0.7.51 (lost at
  every start without it, not with it): device.cpp `VK_TRY_ROBUST`; `AURORA_VK_TRY=norobust` turns it off there (a test). The
  start says `[vk]: ROBUST ACCESS on (AMD's own driver: ...)`.
  (amd-6, a player's RX 6650 XT on 0.7.51: VK_EXT_device_fault "an invalid read" 62 ms after the lift) Each frame row of the
  recent past also says `its buffers (amd-6): records H bytes 0..N, storage H ..., GX vertices H (this frame's N bytes), GX
  indices H ..., indirect H bytes A..B` (lost.hpp Sent). THE FAULT ADDRESS's OWNER (lib/vk/addrmap.cpp, `AURORA_VK_TRY=addrmap`,
  off by default): VK_EXT_debug_utils + VK_EXT_device_address_binding_report where offered, the driver's reports of every GPU
  address range bound and unbound kept; at a fault each address is said against them (`[vk]   IN: memory H 0x..0x.. BOUND |
  UNBOUND (let go) at T ms`, `OURS: buffer|image H at its memory's offset O ... made by ..., alive | LET GO at T ms`, `JUST
  PAST: ...`); without the word: `the address's owner: NOT LEARNT` (the game never learns its memory's GPU addresses).
  THE LIFE CHECK (lib/vk/lifecheck.cpp, `AURORA_VK_TRY=lifecheck`, a test on any card, off by default): installed over the
  device's entry points at make_device (`VK_DEVICE_MADE`). NOTHING is destroyed: destroy() (device.cpp), vkDestroy* of views,
  images, buffers, pipelines, samplers, vkFreeMemory, vkFreeDescriptorSets, a pool's destroy and vkFreeCommandBuffers mark the
  objects dead with WHO let them go (retire / retire_frame carry their caller's file:line, the list and the frame told: frame.hpp
  `std::source_location`) and keep them. Every vkCmd naming an object is noted with the pass recording (walk_pass); at EVERY
  vkQueueSubmit2 each primary and each executed secondary is checked (a secondary run again by a picture between: `RUN AGAIN`):
  a dead object, a bound set's contents (a dead buffer/view/sampler; in the texture table: any slot naming a dead view: the
  table has no PARTIALLY_BOUND, so every slot must be valid), a range past its buffer (index ranges, each indirect command's
  index range, dynamic offsets, copies), an indirect draw's commands changed since its first submit, a set without
  update-after-bind written after its bind, a copy into indices a re-run piece reads; THE ENGINE's DATA-DRIVEN READS (the
  slots, the slots before and the data buffers watched from batch.cpp make_gpu, every CPU write into them shadowed from
  upload.cpp): each draw's instances against the slots, each slot's user0 + 20 against the data, the generated forms' record
  base fzr_data[user0 + 20] (.y .z .w) against the data; and at each vkCmdDraw, a pushed image smaller than the rendering's
  area (a texelFetch at the pixel would read past it); and at every let-go, set write and
  command buffer begin, whether a submit not yet done (its fence not signalled) names it. Findings: `[vk-life] FAILURE (KIND,
  #N): ...` (the first 48 of each kind), and `[vk-life] THE LIFE CHECK (frame N | at the device failure): submits checked ...,
  FAILURES: ...: PASS|FAILURE` every 600 true frames and at a failure. Memory grows for the run (a test). Two more test words
  (amd-6, off by default, never a fix by default): `retirehold[=N]` (every submit's retire list held N submits more, 8 when no
  N, at most 240: run when the slot of the submit N later is waited, so a let-go outlasts N more submits on the one queue) and
  `walkwhole` (every picture between walked whole, none runs the true frame's recorded pieces again: the path the GPU time by
  pass takes).
  READS INSIDE THEIR IMAGES AND BUFFERS (amd-6, the Vulkan rules without robust access): every texelFetch / imageLoad of our
  own passes at a pixel is clamped to the image (`min(px, textureSize - 1)`: the scene load's look, machine and lay, the
  colour filter, HDR's PQ pass, the motion blur gather's pixel fetches, the G-buffer view, the EFB copies' MSAA blit; the
  others were already clamped or guarded: the copies' depth and XFB, the blur's prep and tiles, the scene load's depth,
  keep-depth and measure). Every data-driven index of the engine's texts goes through the prelude's `fzr_si` / `fzr_pi` /
  `fzr_di` (batch.cpp glsl_prelude: min against the array's length; in range unchanged, out of range the last element), and
  the motion twin's projection before (gen.cpp gen_prev) is skipped when its place fa < 4 (the core's place before kept).
- **Every pipeline is made whole** (gpu-1 piece 3; replaced amd-3's safe level, its ladder and THE CLIMB): the game's, the EFB
  clear's and the passes' pipelines are made by vk_core.inl `monolithic` on every card (no graphics pipeline library, no link,
  the libraries' extensions never enabled and not required). Deleted with it: lib/vk/whole.cpp (`vk_safe_level.txt`, the vendor
  rule, the black picture's climb), `AURORA_VK_LEVEL`, `AURORA_VK_PIPELINES`, `AURORA_TEST_PROBE_BLACK`, Dev::level / whole. The
  black-screen probe's lines stay (a diagnosis). One line a start: `[vk]: PIPELINES: every pipeline made whole (...driver id,
  name, info, version)`. Cost measured before (amd-3, cold, the menu over the demo race, whole against libraries): Vega 11 RADV
  lifted at 25.3 s vs 23.1 s, a frame's GPU time equal (1.30 vs 1.34 ms); RTX 4090 56.0 s vs 31.4 s (NVIDIA's compiler; the
  driver's own cache cold both); pictures equal. A warm start takes them from the driver's cache (vk_pipeline_cache.bin).
- **The blend is the pipeline's, on every card** (gpu-1 piece 1; replaced the amd-3 level 2 and the EDS3 blend of levels 0/1;
  no extended dynamic state 2 or 3 is enabled). A pipeline is a (text, targets + SAMPLE COUNT, own, blend) Key (pipelines.cpp
  `formats_key`, `blend_key`: every target's enable, equation and write mask; the equation zeroed when blending is off).
  THE ONE U STATE: every family form on a layout of one colour target (any sample count, alpha coverage too) gets the BlendData
  text (gen_pipeline.cpp `blend_data`) and, where the GX equation is one U takes (form_key.hpp (6) `u_codes`: source ZERO / ONE /
  SA / ISA x destination ZERO / ONE / SA / ISA / SC / ISC, the screen IDC/ONE, the logic ops COPY / INVCOPY / SET / CLEAR / NOOP,
  any fixed alpha, any write mask), the one dual-source state: colour (ONE, ONE_MINUS_SRC1_COLOR), alpha (ONE,
  ONE_MINUS_SRC1_ALPHA), mask RGBA; out = S0 + D x (1 - S1), S0 / S1 from the record's Data.y blend word (form_key `blend_word`,
  gen_source.cpp's BlendData output). forms.cpp `make` folds such a form's blend (form_key `fold_blend`) so its draws share one
  pipeline. Any other equation (DC/ONE, IDA/DA, logic INV, ...) is the GX equation's own factors, static (dual-source remapped).
  A layout of two colour targets (Motion Blur's motion target) keeps the GX equations static (VUID-09239: no dual source there).
  VARIANTS made ahead (pipes::ahead): the told blend (`Recipe::bk`), the depth-less draw's (`bkNoZ`, attNoZ), the HDR HUD twin's
  (`bkTwin`: MIN on RGB, alpha kept, the same text; only for an RGBA16F target and a text with gen_twin), and every clear blend
  of the formats (`pipes::clear_blends`: target 0's mask RGB / A / RGBA / none x the rest's). vk.cpp `draw_item` binds the
  variant; a variant not made ahead is made at the draw (THE LIFT CHECK FAILURE line). post_vk `graphics`/`fullscreen` take the
  pass's static blend and sample count (the scene load's lay: CONSTANT_COLOR over ONE_MINUS_CONSTANT_COLOR, its constant the
  one dynamic blend value, `set_blend_constant`). Why: yuzu blacklisted EDS3 blend on AMD's Windows driver (its PR 10946), DXVK
  never makes blend dynamic, AMD's XGL decides dual-source blending at a pipeline's making from its static blend, and RX 400/500
  and Intel drivers lack EDS3 blend.
- **What is dynamic, and the static state rule** (amd-0731; AMD Radeons on Windows: "Preparing graphics", then a black screen,
  no crash). lib/vk/vk_core.inl make_device: the lists Dev::dynVI/dynPR/dynFS/dynFO are the same on every device that meets the
  requirements (the core 1.3 states, the blend constants; the colour blend and the sample count are static, the pipeline's; gpu-1 piece 2:
  no vertex input state, every pipeline's vertex input is empty: THE VERTICES ARE PULLED, below).
  NEVER dynamic, their features not enabled: the logic op (enable and op), the sample mask, alpha to coverage: no draw uses them
  (GX logic ops are blends; the alpha compare by coverage writes gl_SampleMask). Before, a device with EDS2 logicOp 0 and EDS3
  logicOpEnable 1 (the reports' RX 6650 XT / 6800 XT, AMD's driver) was the only one made with the op's enable dynamic and the op
  itself static CLEAR (a zeroed create info): spec-valid, but on a driver that takes the static op where the enable is dynamic,
  every colour write is zeros. THE STATIC STATE RULE (vk_core.inl States, output.cpp, ring.cpp): every static value equals what
  set_state sets at a pass's start (logic op off + COPY, sample mask all ones, no coverage,
  depth/stencil tests off with ALWAYS/KEEP/0xFF, CCW, fill); viewport/scissor counts 0 (required with the *_WITH_COUNT states).
  set_state sets every listed state. Every draw of a dynamic-state pipeline follows set_state
  in its own command buffer and rendering (walk_pass, post_vk begin_draw; the recorded pieces are secondaries, a pass inside one);
  the static pipelines (output's blit/PQ, the ring) are bound only in the tail, where the one later dynamic pipeline (the colour
  filter) goes through begin_draw. A changed list or static value changes every pipeline's driver cache key: the first start after
  it makes all pipelines again (the SPIR-V cache stays; the old entries stay in vk_pipeline_cache.bin, unread). The log:
  `[vk]: dynamic states by name: vertex input: ...; ...; static: logic op (off, COPY), sample mask (all), alpha to coverage (off)`.
- **The motion has a pass of its own** (gpu-1 piece 4; replaced the scene layout's second colour target and the alpha marks):
  the scene's layout is ONE colour target and a Depth32Float depth, Motion Blur on or off (gfx/frame.cpp
  `scene_render_target_layout_at`; `screen::scene_depth_format`). After each EFB pass, while the motion target is kept
  (`screen::g_graphicsConfig.motion`), vk.cpp `motion_pass` draws the pass's SURFACE draws again into the motion target alone
  (RG16Float at the scene's samples) over the pass's final depth, loaded and never written: a surface is the old target's rule,
  a draw that writes its colour and either its depth or, unblended, its whole colour (the z word's motion class, fzr
  form_key.hpp (7) bits 10-11; a draw with no z word: its recipe's state). A draw that wrote its depth passes where it is as
  near as that depth or nearer, with 2 units of bias toward the viewer (its twin's vertex stage is not its colour text's one
  SPIR-V); a draw that wrote none keeps its own test. The pass's clears that clear the depth clear the motion there (as
  `clears_with_depth` did); the motion pass clears where its pass clears its depth. Each draw's pipeline there is its form's
  MOTION TWIN (fzr/gen_pipeline.cpp `tell_motion_twin`; `GenForm::MotionOnly`): the same Program, class, head and record, a
  fragment that writes the motion alone (its discards kept: the alpha compare, the coverage mask), told with every form on a
  scene layout while `AURORA_MBLUR=1` (the host may turn Motion Blur on at any time) and made ahead with it (`pipes::ahead`,
  `Recipe::motion`). Lines: `the motion pass (gpu-1 piece 4): passes, draws, depth clears, surface draws with no twin` in
  `[vk] walk`; the GPU time by pass names its segment "the motion pass". The colour texts write no motion. The alpha marks
  (the stencil beside the depth) were unreached and are deleted (gpu-1 piece 5: the fill, the marking state, the clear's marked fill).
- **The vertices are pulled** (gpu-1 piece 2; replaced render1-vk61's vertex input): every text reads its vertices from
  storage (`vbuf`, set 3: the shared vertex buffer), no draw binds a vertex buffer or sets a vertex input. The baked models'
  lists (fzr geom.hpp "THE BAKED VERTICES": converted once into a little-endian stream, 15 locations per layout) keep their
  bake; each layout's DESCRIPTOR (geom `descriptor`: the stride, each location's format and place) is put once in the vertex
  buffer (kit.cpp `layout_place`, never retired), a baked list's record head word 0 names its byte place, and the baked text
  (gen_source.cpp `vertex_helpers_in`) reads the 15 inputs by it at gl_VertexIndex (the sub-draw's vertex offset included),
  each integer turned into its value as a float as the SCALED fetch did (the SCALED formats' probe and the bake's float steps
  are gone: one stream for every card). The draw key of the models (models_draw.cpp Key) no longer holds the layout.
- **The black-screen probe** (amd-0731; lib/vk/frame_tail.cpp `probe_*`, asked by fzr batch.cpp at the cover's lift through
  `vk::probe_ask`): at the next presented frame with a picture, and again 5 s later (and once at 90 s after the first frame when
  no lift came), 8 x 8 single pixels of the picture handed to the tail (`finished_picture`: the display copy, or with an identity
  copy the EFB itself) and 8 x 8 of the window's image after the blit and the ring (the swap chain image; HDR10: the float picture
  before the PQ pass) are copied in the tail's own command buffer (128 one-pixel copies, four layout changes) and read when that
  slot comes round (no wait). One line each: `[vk-probe] at the cover's lift: the picture handed to the present (WxH, format F,
  64 points ...): ALL BLACK|NOT BLACK (N of 64 points black, the brightest V/255) | the window's image (...): ... | the last true
  frame walked: frame N: passes P drawn D, draw commands C (batch items I, EFB clears E), copies K done J; display copies since
  the start X (identities Y); pictures presented Z, black frames B`. Reading it: picture black = the game's draws (family A:
  state, driver); picture right and window black = the tail's blit (output.cpp, a plain pipeline) or later; both right and the
  screen black = the presentation (family B: the swap chain, the compositor). The player's F12 (`gfx_screenshot`) reads the same
  `finished_picture` (efb_readback.cpp `after_submit_vk`): it proves the picture, never the tail or the present.
- **Picture check on Windows**: `port/native/app/tools/wincheck.sh EXE|DIR [--frames N] [--shots RANGE]` (lockstep
  by default; `--exact` = blocking draws + picture sums + background loads whole + no graphics preparation
  (APP_PREPGFX=0: the "Preparing graphics NN%" plate shows how far the compile threads got, and is drawn whenever the
  run's copied cache is not whole, e.g. after every new Aurora; 2026-11-18 it made 1258 of 1692 menu frames differ)
  for comparing two builds or DLLs; `--compare A B`;
  `--paced` for pacing, no shots). Run it only from a worktree on current native/dev.
  Since native/exact-det (2026-11-19) `--exact` also sets `GFX_AURORA_WAIT_DRAWN=1`: the game goes on only once Aurora
  has decoded the frame (lockstep alone waits only until Aurora takes it). Without it a host wait on Aurora's decoded
  count (`gfx_fence_passed`: the main page's thumbnails, the Garage's turns, the retire queue; a course switch's warm-up)
  ended in a frame that followed Aurora's pace: the main page's thumbnails started at copy 136 in some runs and 138 in
  others, 10-148 menu sums differing (motion blur on or off). A course switch's live fade runs on the copies under
  lockstep (app_races.c `fade_now`: it took 0.8 s of the host's clock, 3-7 frames in a slow run and ~100 in a fast one;
  every frame after the first switch differed). With both, two runs give equal picture sums and equal packet sums: races
  on Loop Cross, Mute City, Big Blue; the menu with motion blur; the menu with two course switches
  (`-- --demo-frames 600`). Race pictures are the same as before the change. ~/projects/exact-det/README.md has the runs.
  With race threads on (default since 7fe50342) the switch's race loads on its own thread beside the shown frame, so the
  frame it is ready in followed that thread's pace (the cut at copy 625-631, ~1063 sums differing); under
  APP_TEST_RACES_WHOLE (`--exact`) the shown race's thread now runs it whole in its frame, each go waited for, as the
  coroutine's (app_races.c app_races_frame).
  At the cut the thread giving the shown race away now ends its own go before it wakes the new race's thread
  (app_races.c rt_pass): ended after, on a loaded PC, it cleared the new thread's first go to the outgoing race, which
  then ran a field more and was a field ahead through the fade (about 1 fade in 25: 47 sums differing, 2026-11-19,
  ~/projects/switch-det/README.md). `APP_TEST_PASS_LATE_MS=20` makes that thread late at every cut (a test).
  Two `--exact` runs of one build give equal sums with HDR and motion blur at 240 (Aurora b4bb714, 491 of 491; before,
  224-480 differed: the sums' readback took a picture between still drawn while the next frame decoded, and the blur
  followed how many pictures between were drawn; under AURORA_TEST_LOCKSTEP the true frame's blur is from the frame
  before, a field). With MSAA 4 a few edge pixels still differ by 1 (the GPU's own: one picture drawn twice in one run
  differs the same way): compare pictures exactly with MSAA off, or allow 1 at single pixels. Where two runs part:
  `AURORA_TEST_PACKET_SUMS=<file>` (each frame's data hashed by part) and `AURORA_TEST_PASS_SUMS=<file>` (the EFB after
  each pass; `_DUMP`/`_DUMP_FRAME`/`_DUMP_RECT` write it, and MSAA samples with depth), ~/projects/aurora-gpu2/README.md.
- **GPU clocks in a cost run**: a hidden menu demo at 240 sometimes settles with the GPU in P3 at 0.8-2 GHz instead of P0
  at 2.8 GHz (1 run in 12, 2026-11-18): every GPU pass 2-4x slower, ~1100-1900 pictures between instead of ~3900. It is
  the driver's clocking: the GPU is busy only ~35% of the time (each picture's work starts after its CPU part), so it is
  never asked for more, and the pictures dropped at the low clock keep it that way. wincheck's last line says it
  (`gpu      P0 in N% of the busy samples`, gpu.csv from nvidia-smi): a run under 90% is no cost measurement, run it again.
- **Exactness of the stream**: `gfx/README.md` "The check": recomp dump -> `gxstream.py frame`, `gfxrun --feed` vs
  native `gfxrun --stream`, then `piccmp.py` (SAME/CLOSE/DIFFERS) and `ramcmp.py`. Frames chosen by code coverage,
  never sweeps. Last recorded result is from before the joined program (README 11-13 section): unverified today.
- **High refresh**: the run-ahead's end line "frames with pictures between of the frames ticked, by the game's
  phase" says how much of each phase ran at the full rate (and its cuts); `AURORA_RUNAHEAD_FRAMES_LOG=<file>` writes
  each pass's camera numbers. Then pictures:
  `app/tools/film.sh` (every true picture and picture between of a stretch of copies) and `film.py measure|strip`;
  single shots of pictures between plus their `-draws-*.csv`; tagSame/tagOther counts in Aurora's log.
- **The GX-state sweep** (fzr batch 5, Aurora tests/fzr_sweep: a grid of GX states drawn offscreen, read back and compared
  cell by cell with goldens, and a landing gate): DELETED by render1-vk25 (main's ruling, 2026-11-26): it drew and read back
  through Dawn against Dawn-made goldens. The generator's check is vk_bench compiling every text of the seed, and the game's
  counts (told = made, 0 made in play). Its history: git log of tests/fzr_sweep and land-lib.sh.
- **Landing**: the start check (start-check.sh) reads Aurora's frames-in/drawn line; how to land: handbook/README.md.

## Known open

From the reviews of 2026-11-16 (`fable-review-1116.md` in the main session's scratchpad:
/tmp/scratch/fable-review-1116.md).
Assigned agents in brackets.

- Frame identity is a count (frames handed, Aurora's decoded count), not an id per frame: requests for pictures
  between still pair by stream position (next item).
- Requests pair to true frames by stream byte position (`gfx_aurora.c` `gfx_redraw_send` area, five counter
  adjust sites in `gfx_dev.c`). Has gone wrong twice (240 -> 60 silently).
- Motion class is inferred (geometry, sticky tag, next copy size, default World); declared marks are only counted
  (`redraw.cpp` `classify`; `frame.cpp` half-size guess). Since 2026-11-16 every class is checked against the next
  true frame (the check above), and the check tries the game's marks too (its second end line: draws whose mark
  names another class, better / worse / both wrong): the numbers for classing the race by marks.
- Things that move by themselves between two true pictures and have no correction step at 60 in the pictures
  between: a page's words folding and the anchor word's glide during a page change, the stand's glass at the
  Garage's way out, the Garage backdrop's first plane's texture scroll (unverified), and of the course's parts the
  ones object slots do not cover (above: placements evaluated at their draw, placements at a caller's matrix, the
  bob, a skinned placement's bones, texture scrolls).
  gfx/README.md "The pictures between checked" and "The Garage backdrop's scroll" have the sizes.
- Course-marked draws at a machine's place are classed as that machine's (4 to 9 a frame in the countdown, 3 to 16 px
  off): `classify` by the data alone; the check's marks line says the mark's class would be right. [queued]
- Object slots: Meteor Stream takes 115 in a frame (meteors, placements, the starter); a library before aurora/objslots
  holds 128, later ones 255 (all the mark's byte can name). Refused slots are counted in the end line.
- Flat parts still at 60 inside a 240 picture: the lap time and the gap popup (texts squeezed in and out over 15
  frames: see above), the time-extension banner (picture 0x9431: no race of ours shows it, so no proof run), the CHECK marker (gfx/README.md "Flat parts" says why it is another kind of
  work). Decided with the owner
  (2026-11-17) and NOT to be built: fades (a 0.7 to 3.3% step of brightness a frame is not seen), the results pages'
  slides (5 to 6 frames), our map's dots (under 0.3 px a frame); the HUD's values are the step's and are never moved.
  A flat part's alpha is not moved either.
- The check does not read layers (the outgoing race of a course fade), flat draws without a slot, view-space draws or the
  Icon/Over/ByVertex classes.
- Undrawn catch-up frames make no texture copies (Aurora `regs.cpp` ~446): one-shot captures are lost silently.
- No host render-to-texture: captures are EFB round trips in the live frame, replayed in pictures between,
  droppable, named by raw memory, freed by frame-count guesses. Plan: an Aurora capture primitive. [queued after viewcut]
  The game's own render-to-texture corners have one now (fzr picture copies, always on: the
  portraits, the silhouettes, the select screens' pictures); the menu's captures and the world snapshots (boost
  refraction, screen effects: the GX copy, a pass break, is already the snapshot WebGPU allows) do not.
- Second GX parser in `gfx_dev.c` (`command_length`/`aur_length`, default 7, unknown counted only); has happened
  (an 11-byte ident).
- Emblem display-list overruns still live: `gfx_dev.c` ~717-722 forwards a list whose command runs past its end.
  Plan: drop and log. [viewcut]
- `gfx_background` tested ~34 times in `gfx_dev.c`; `runahead.cpp` carries a retired step-ahead engine; the
  request is copied through four structs; host/layer corrections are separate "for next send" calls
  (`app_core.cpp` `Redraw`).
- Failures are silent or fatal: no per-frame health line (images made, textures created, untagged overlay draws,
  malformed lists). [viewcut, ctlmenu2]
- Outline access-violation guess only lowers a rate; repro under ASan before trusting.
- The music thread can run the race switcher (`app_races.c`, which sets `gfx_background`/`gfx_layer`) through a
  hooked disc read (review 4/4 item 2; handbook/app.md). gfx assumes the game thread only: whether a gfx call is
  reached from that thread is unverified. [exacthaz]
- Per-frame CPU waste still there (waste audit 2026-11-19, the out-of-process sampler; ms of CPU a true frame, menu / race /
  PiP, owner240 settings): the stream thread copies vertex bytes into the frame's host buffer before Dawn's WriteBuffer
  copies them again, and sends 2.1 KB of uniforms a draw (0.73 / 0.54 / 1.04: drawbatch #4); static textures are hashed
  and made again in steady state (0.18 / 0.04 / 0.43: inst-threads piece C); `app_core.cpp` `InWindow` copies the core's
  384 KB window both ways around every core call (0.16 / 0.19 / 0.24); the pace's last-millisecond `Sleep(0)` spin
  (`app_window.c`, 0.5 in the race; an adaptive timer margin was tried and did not shorten it on a loaded PC, so it
  stays). Fixed then: PiP's percentiles, the frame-rate stats and per-frame getenvs (native), and on the stream thread
  the pipeline lookup, the target layout's hash and stagelog's guards (Aurora 186cc5a; ~0.85 of those three items' ~1.7 ms gone, menu).

- **The scene load under fzr: the anchor's mark from the engine (batch 8 `sload`; fzr2/TAIL.md 4; handbacks/sload.md).** The
  scene load's pass keeps ONE thing real, the anchor's body, by a mark in the motion target (x beyond any picture, y a whole
  code of pixels: lib/gx/sload.hpp). The GX path writes it into its own draws' notes (redraw.cpp `load_mark`); a body drawn by
  the model engine carried none, so with the machines part on the load voided the anchor with the world (shown: Loop Cross,
  the load held at the violet step, 164,294 px in the anchor's box). Now: `lib/fzr/motion_override.*` (CORE: no kind number,
  no game name): the game layer's rows say which tags carry an identity (`lib/fzr/part_sload.cpp`: BODY, the low byte); the
  scene load says once a stream frame (its ONE line, sload.cpp `take_marks`) which identity is overridden and hands its own
  `mark`; the engine asks at its flush (models.cpp, lines marked "sload (batch 8)") and puts the answer where the frame
  record's projection of the picture before goes, the slot never "still".
  KNOWN LIMITS: (1) the answer is the frame before's (a batch is flushed before the frame's own command is read): the load's
  FIRST true frame has no mark; (2) PICTURES BETWEEN: the engine's motion there is the class correction (batch.cpp
  `fzr_clip_prev`), which no record's projection reaches: the mark is in true frames only until the core's batch shader takes
  a slot-level override (asked in REQUESTS.md); (3) the kept-aside classes (the anchor's burners / effects, glows, the HUD
  before the world's place, helpers) are still the GX path's `sload::defers`: a retained glow drawn by the engine is NOT kept
  aside (the end line: `0 glow draws kept aside` with the course part on).
- **The scene load under fzr, second step (batch 9 `sload2`; handbacks/sload2.md): the mark is SLOT-LEVEL, and the order rule.**
  The three limits above are gone or changed: (1), (2) the mark is now the core's, per slot and per picture: the engine's flush
  writes a marked draw's override code into its slot (`kSlotOverride`, the code in `Slot::flags >> 8`; `motion_override::code`),
  `sload::take_marks` hands the frame's override as numbers (`set(base, step, id, all)`: place before = place now + base + code
  x step), `core_take` carries it with the frame and every picture's header holds it (rows 1, 2 of the corrections' header),
  and the prelude's `fzr_motion_px` returns it whatever the picture: true frames, pictures between and the load's first frame
  (batch 8's frame-record lines are gone). (3) `lib/fzr/order.*` (CORE): rows of wait classes from the game layer
  (part_sload.cpp), the waiting classes from presentation (sload.cpp `order_waits`), `after_pass(tag)` -> None / Defer / Skip,
  asked by the dispatch (fzr.cpp `gx_draw` / `gx_extend`): a draw whose mark waits is no part's and the GX path's keep-aside
  takes it at the settle (the glows: 8 a frame kept aside again). NOT BUILT:
  fzr's own deferred list (`AURORA_FZR_SLOAD_ORDER=1`); the immediate route's bodies carry no code. Shots of pictures between
  in a held load: hold.sh with `APP_TEST_FRAME_HOLD=305-318:800 AURORA_REDRAW_SHOTS=200,201,202 AURORA_REDRAW_SHOTS_ALL=1
  AURORA_TEST_FORCE_PICTURES=1` (~/projects/fzr8-sload/tools/hold.sh, cmpany.sh).
