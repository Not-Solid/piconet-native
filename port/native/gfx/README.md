Start from handbook/gfx.md; this file is the dated history.

# port/native/gfx: the race drawn natively (stage 3b)

The game's own drawing code (the decomp's presentation closure, through the portable pass) runs natively over
stage 2's arena, writes the GX command stream into a modelled write-gather pipe, and Aurora (aurora-present, the
library the recomp's Aurora switch loads) draws that stream. Nothing here re-implements the drawing: the stream
is the game's.

## Pieces

- `gfx.h`: the interface (below). `gfx.c`: init, the display state, the presentation tasks, pictures.
- `gfx_frame.c`: a frame's front half (`gfx_frame_begin`: fn_8006FD1C's draw-done wait and the frame's draw
  lists) and back half (`gfx_draw_frame`: fn_1_37AA8 from the draw manager on, the viewports, the ordered draws,
  the 2D layers, the frame end fn_8006FEFC with the copy to the display).
- `gfx_dev.c`: the devices: the write-gather pipe (0xCC008000, a read-only page; `portable_devices.h` routes every
  store of the tree through `vsim_*`), the PI's CPU FIFO, the command processor reading the GP FIFO (unlinked: the
  game hands each frame's FIFO to the GP at the next frame's start), PE draw-done/token interrupts.
- `gfx_stream.c`: the stream's sinks (Aurora, a test file). `gfx_aurora.c`: aurora-present by dlopen.
- `gfx_sdk.c`, `gfx_asm.c`: the SDK pieces with no C in the decomp (time base, interrupts, WriteLightObjPS, ...),
  weak stand-ins stage 3a's program replaces (OSClearContext, OSSetCurrentContext, DVDGetDriveStatus, SIGetType).
- `gfx-sites.tsv`: site rows for units only the presentation closure has (stage 0's format).
- `gen_tree.sh`, `build.sh`: the tree (sim + presentation closure) and the test program `gfxrun`.
- `tools/`: `gfxrun` (a race drawn from a snapshot), `gxstream.py`, `ramcmp.py`, `piccmp.py`.

## Interface (for stage 3a)

```
gfx_init(arena, &cfg)          after the arena is loaded and GXInit has run in it
loop per frame:
  gfx_frame_begin()            _prolog's loop top: the draw-done wait, the GP FIFO handed over, draw lists
  fn_1_435C(system manager) + fn_1_407C   (the loop's own)
  set .bss 0xDAC (current manager) to the sim manager (.bss 0x25B88), then the step(s)
  gfx_run_presentation_tasks(arena)       until stage 2's step calls gfx_presentation_task in its walk
  gfx_draw_frame()             the back half; ends Aurora's picture
  fn_1_A0214 (sound), fn_1_4928 (delayed frees): the loop's, not gfx's
gfx_set_view_hook(fn, user)    optional: the drawn view per viewport (below)
gfx_take_picture / gfx_wait_pictures / gfx_get_counts / gfx_shutdown
```

Rules: Aurora is given main memory as the console's (RAM at `ppc_mem_bias + 0x80000000`, 24 MiB). Render scale 2
by default (at 1, with no window, this Aurora build reads back black on Linux). `AURORA_HIDDEN_WINDOW=1` is set:
the renderer never shows or focuses a window. The program must export none of its symbols (`build.sh`'s version
script): the tree defines floor, ldexp, qsort and fwide, and an exported one is what Dawn and the Vulkan driver
then call.

## The view (menu demo, high refresh)

`gfx_set_view_hook` calls the hook for viewport i after fn_1_5948 set that viewport's view (after = 0, before its
draws) and after fn_1_627C (after = 1, to restore). Compile-tested only. Still to find: which words to rewrite.
fn_1_5948 builds the viewport from the camera entry (camera_get_state_object, camera_update_state) into
camera_state (.bss, 0x24 bytes) and copies the camera's matrix (lbl_801A6D00 + 0x30) to the current matrix
(lbl_801A66CC); culling and billboards may read either, so the override likely belongs on the camera state before
fn_1_5948 (a hook point inside it, by a site row) rather than on the finished matrix.

## The check

The owner's rule: equal results to the recomp on the same inputs, our layer only. Both pictures go through the
same Aurora, so a difference is the stream's (the drawing's), not a renderer's.

1. Recomp: a dump at a step (stage 2's snapshot route: `snap-after-*.ram/.l1/.win`, the hook of step N+1).
   `gxstream.py frame RAM --out F` takes the frame the dump holds (its GP FIFO, read pointer to write pointer,
   then the copy to the display). `gfxrun --snapshot SNAP --feed F --aurora LIB --data DIR --png P` draws it.
2. Native: `gfxrun --snapshot snap-before-* --rows ROWS --to N+2 --stream S --dump-at N+1 --dump X.ram`; the
   frame's part of S fed the same way over the native memory (X.ram with the recomp's .l1/.win).
3. `piccmp.py REF NATIVE --name NAME --side F.png` prints the status-board line (equal %, within 2/255,
   over 16/255, mean, max, PSNR -> SAME/CLOSE/DIFFERS). `ramcmp.py` sorts memory differences
   (drawing/fixed/both).

Frames are chosen by code coverage (a course, the machines, the HUD, an effect), never by sweeps.

## Display-list cache (GFX_DL_CACHE, 2026-11-14; deleted, render1-vk111, 2026-11-27)

The cache that gave Aurora a called list's bytes once and then its number (GX_AURORA_DL_DEFINE / CALL / FREE / VERIFY,
GFX_DL_CACHE, GFX_DL_KEEP, GFX_DL_SKIP and its write marks) is gone with Aurora's reader of those commands. A called list
is walked at its call for what the CPU waits on (gfx_dev.c dl_walk: draw-dones, tokens, copies, nested calls) and counted;
its bytes never reach Aurora, so nothing a list draws is drawn (in the menu walk at cacebce: the course cards' track maps,
menu_trackmap.c, 36 host lists and 2641 calls; the game's own lists were 0 calls).

## The host's own drawing data by host address (native/hostdraw, 2026-11-16)

Our own drawing (the menu's: port/native/menu README.md "The menu's drawing data in program memory") keeps its textures,
copies and display lists in program memory, so it needs no place in the guest's memory. It tells them in the stream
where the drawing is (gfx.h, the game's thread, a few bytes into the write-gather pipe):
- `gfx_host_list(list, size)`: gfx_dev's own command (0x50, sub `GFX_HOST_LIST_CALL` 0x00F1, a u64 pointer and the
  size), read when the GPU side reads it exactly as a call of a list in main memory (by number through the list cache,
  keyed by the pointer with bit 63 set, or in place) and never passed on: Aurora gets the list's bytes, not the pointer.
- `gfx_host_texture(map, texels, w, h, format, id, version)`: Aurora's GX_AURORA_LOAD_TEXOBJ after the map's BP
  registers (the SDK's GXLoadTexObj): Aurora keeps the texture by (id, version) and reads the texels when that pair is
  first drawn; id 0 reads them at every draw, or draws the copy named by that address.
- `gfx_host_copy_key(physical, key)`: GX_AURORA_COPY_DEST_HOST: copies to a texture at BP 0x4B address `physical` (one
  of ours: menu_gx.c's GX objects' block) are named by the host key from here on (aurora_present_features
  AURORA_FEATURE_HOST_COPIES, `gfx_host_copies()`).
- `gfx_host_forget_copy(key)`: GX_AURORA_DESTROY_COPY_TEX, before the key's memory is anyone else's. (A texture
  needs none: a slot's number takes a new version with each image, one count for all.)
- `gfx_draws_blocking(on)` (gfx_frame.c): GX_AURORA_SET_DRAWS_BLOCKING and its byte (upstream Aurora's
  AuroraSetDrawsBlocking, in the FIFO in order): the draws after it wait for their pipelines (1), or go Aurora's way
  again (0: left out of their frame while their pipeline compiles; the run's AURORA_DRAWS_BLOCKING=1 kept). Around a
  drawing copied once and read every frame after: the emblem projectors' depth pictures (menu/README.md "The emblem
  through the wing at the first start").
The stream parser knows each of these commands' lengths (aur_length). A stream file (gfx_stream_has_file) carries the
host addresses as they were: the file's reader cannot follow them (the menu's tests do not write one).

## Texture writes told (GFX_TEX_WRITES, 2026-11-14)

Aurora hashed every texture's bytes in main memory at every use (XXH3_128; the stream's textures have no object of
their own): 14.5% of its FIFO thread. The console's GPU reads main memory, not the processor's cache, so the game
stores a range from the cache before the GPU may read what it wrote (DCFlushRange, DCFlushRangeNoSync, DCStoreRange;
the decomp does after unpacking models and archives, after font pixels, after its made textures), and DMA writes
memory directly. With an Aurora that has `AURORA_FEATURE_TEX_WRITES` (recompcore aurora/texwrite):

- the app's SDK layer tells `gfx_mem_written` (gfx.h) of every such write: app_os.c's cache calls and LCStoreBlocks,
  app_dvd.c's DVD read, app_sound.c's ARQ to main memory, and the menu's own atlas (menu_gx.c flushes it);
- gfx_dev.c holds a frame's bytes until its copy to the display and puts the ranges written during the frame first
  (`GX_AURORA_MEM_WRITTEN phys size`; `GX_AURORA_TEX_WRITES mode` once). Aurora decodes a frame after the game has
  finished it, so a texture under a range written during the frame is hashed again at its first use in it, as
  without the word; a texture under none keeps its hash. (Told where the write falls in the stream, a draw before an
  ARAM slot fill in its own frame, fn_1_45890, showed the earlier bytes: the first try, found by the check.)

Switches: `GFX_TEX_WRITES=0` off, `=2` Aurora's check (every texture hashed, each reuse compared). Off by itself with
an Aurora without the feature and with `--stream`. Aurora keeps a small audit in normal runs (a reused hash made again
now and then; one that differs and is not told within 8 frames turns the reuse off for the run). Test aids:
`GFX_AURORA_WAIT_DRAWN=1` (the game goes on only when Aurora has drawn the frame) and `GFX_TEX_WATCH=ADDR[:SIZE]`
(Linux: every store into the range with its pc, and each range told over it).

Checked (native/texwrite, aurora/texwrite; ~/projects/texwrite/README.md has the runs): pictures off vs on with
`AURORA_TEST_LOCKSTEP=1` and every frame hashed, `--demo-seed 1` (without it the demo's course comes from the clock):
Windows 1291 of 1291 equal with `GFX_AURORA_WAIT_DRAWN=1` (course 14) and 1291 of 1291 without it (course 10); WSL
481 of 489 with the 8 off by one copy at copies 11-18 in the off run (a picture missing at the start, the same
pictures in order). `GFX_TEX_WRITES=2`, Windows, demo with the menu and two course switches (`--demo-frames 600`,
courses 14, 9, 29), 1671 frames: 742,246 reuses checked, 0 changed, 0 wrong; again on native/dev eb52a973 with
aurora/screen 89b38c8 under it: 934,612 checked, 0 wrong, and the pictures off vs on 1671 of 1671 equal (the same run,
`GFX_AURORA_WAIT_DRAWN=1`). Numbers (Windows, Casino Palace demo,
copies 400..1300, five back-to-back pairs, ms a frame): the texture hashes 0.38-0.66 -> 0.03-0.07; FIFO thread lower
in 5 of 5 pairs by 0.13-0.47 (median -0.44, about -15%); drain lower in 5 of 5.

**Presentation memory told too (native/efbdet, 2026-11-18).** Since 8ae0ff02 (2026-11-15) the presentation part starts
at physical 0x01A00000, inside the 32 MiB whose hashes Aurora reuses, but `gfx_mem_written` still dropped every write
past main memory. The title logo's fire (menu_titleart.c, a 16 x 16 I8 texture in the menu zone, stepped and flushed
every frame) then kept its first hash; Aurora's audit found it changed at frame 140 and turned hash reuse off for the
rest of every run that showed the logo, and which bytes that first hash had read hung on how far Aurora was behind
(two `wincheck --exact` runs of one build differed in 363 of 1692 frames). Now the part's writes are told as main
memory's are, a background race's and the Garage instance's included (the part is one block for every arena), and a
cut keeps the part's ranges for the next frame's front (it tells all of main memory only). Paced Windows demo with the
menu, 1800 frames, back to back: Aurora's texture hashes 0.60 -> 0.11 ms a frame (stage log `st_tex_hash`, mean; p50
0.58 -> 0.10), reuse on for the whole run (1.47 M hashes reused, 0 wrong); the game thread's CPU unchanged.

## Worker textures held at their frame (nativeexact4, 2026-11-14)

The start countdown's monitors show a JPEG movie that a worker thread of the game's decodes (fn_1_106CAC, one frame
each time, into one of two 64 KiB RGBA8 buffers, 0x8145D520 and 0x8146D540). On the console that thread runs while the
game thread waits for the field (fn_8006FEFC's VIWaitForRetrace), and the game copies the frame to the display only
after that wait, at the top of its loop (fn_8006FD1C: GXSetDrawDone, then GXCopyDisp). The GPU has drawn the frame's
monitors from the buffer long before the worker writes it. Aurora gets a frame at its copy and decodes it afterwards,
so it read the buffer after the worker's write: which picture a frame showed depended on the threads' timing (wincheck
`--exact`: ~90 of 1701 frames differed between two runs of one program).

gfx_dev.c now reads these buffers as the frame is drawn, as dl_expand reads a display list at its call.
`gfx_worker_writes(1)` / `(0)` (app_os_run_workers) mark the worker's run. Each range it stores for the GPU
(`gfx_mem_written`: its DCFlushRange) is noted. A frame's first texture image base inside a noted range (BP 0x94..0x97,
0xB4..0xB7) copies the range into the next of 16 places in the GPU side's own block. That block is the top 2 MiB + 64 KiB of the
presentation part (`SIM_ARENA_PRES_GPU`), and menu_pres.c stays below it. The image bases in the range then point at
that copy for the frame. A frame with no write since keeps the copy before. Nothing waits. The end of a run logs the
counts ("gfx: worker textures held at their frame"); `GFX_WT_LOG=1` logs each write and each frame's copy. (Aurora
hashes the copies at every use: its told-writes tracking covers physical memory below 32 MiB only.)

`gfx_tex_hold(addr, size)` (gfx.h) holds a range of the game's own thread the same way from the start, and
`gfx_tex_unhold` lets it go (held again at the same place, it takes its own places back). The module linker holds the
textures in app_module.c's HELD table while their module is linked: the title logo's fire (module 8, Piconet's title
and Classic's) and Select Machine's warp band (module 10, IA8 4 x 128, filled at its draw each frame). Unheld, two
Classic walks of one build differed at both (render1 step 6: the packet route read them after the next frame's
write). A texture found later that the game's thread writes after its draw gets a row there. The title module's step (fn_8_0) writes its seed rows, with no flush, into the
buffer the frame before drew, while Aurora may still be decoding that frame; on the console the GPU had drawn it first.
Unheld, the drawn fire hung on Aurora's lag: lockstep pictures differed from `GFX_AURORA_WAIT_DRAWN=1`'s at the logo in
nearly every frame. Held, they are equal.

What it replaced: 2373d141 waited before the worker until Aurora had drawn every frame handed over (4cb2490a gave the
wait an escape). That made the pictures repeatable, but a frame ahead of the console's: the frame drawn before the field
wait is handed over only at its copy, after the worker. It also cost the countdown's true frames, measured through the
publish start check at 240 Hz paced, copies 4880 to the end. Before the wait: mean 16.68 ms a frame, p99 16.8, 2 frames
over 25 ms (two runs). With it: mean 17.08 and 17.69, p99 17.4 and 60.1, 3 and 8 over 25 ms, plus a 100 ms stall when
the escape fired.

Proof: wincheck `--exact` AX practice, two runs of one program: 1701 of 1701 pictures equal. The monitors now differ
from the waiting build's at the 178 odd copies after a decode: the picture shows one frame later, as on the console.
Traces equal (demo, f2, mines, 30 custom: trace and states). The worker's writes are read by no race state:
`APP_NO_WORKERS=1` gives the same AX trace and states over 1851 steps.

## Draw identities and motion (AURORA_GBUF, gfxfound, 2026-11-14)

The foundation of the modern-graphics work (later: bloom from real emissive, shadows, per-pixel light, motion blur,
rays). Picture-only and off by default: with `AURORA_GBUF` unset nothing of it exists in Aurora (no attachment, no
uniform byte, no shader line) and the marks below change no picture. Design and inventory: scratchpad gfxfound/DESIGN.md.

- **What each draw is** comes from the game's own draw sites (sites_marks.py's design, sitesport's three rows extended,
  `sim/sim_rules_picture.c` "Aurora's draw marks"): the task manager fn_1_407C's call of a draw-manager task (the kind of
  the task's function: CarDisp BODY with its machine, BackGroundDisp COURSE, StageDisp/PhysObjDisp SCENERY, the
  EffectDisp tasks EFFECT, CarShadowPreRend/PhysShadowPreRend SHADOW, Face/markers/banners HUD), the DrawOrdSys walker
  (BURNER with machine and slot; a callback's own kind; else the kind its node was queued with, kept at fn_1_5489C), the
  particle/trail flush (EFFECT) and the HUD spans (app-sites.tsv: fn_1_C7224, fn_1_C6F8C, the main loop's 2D section).
  The menu's draws are kind 3 (gfx_frame.c overlay_mark, now whenever Aurora draws). Marks nest; only a change is told.
  Kinds: aurora_present.h AURORA_TAG_* (1 body, 2 burner, 3 menu, 4 course, 5 scenery, 6 effect, 7 shadow, 8 HUD).
  The course's road, rails and props are one kind: the game draws them in one loop (fn_1_9BBE4) with no flag between.
- **Motion** is all Aurora's (lib/gx/redraw.cpp motion_true_frame, with `AURORA_REDRAW=1`): nothing is sent from
  here. A true picture's draws are found again in the frame before by a key (mark, texture, count, first bytes, position
  array); its motion is that draw's own matrix then, corrected by its class toward the last picture between shown (the
  same requests the redraw already gets, whether app_hfr or the core's hfr sends them). A picture between's motion is
  the correction of the picture before it. Draws met for the first time move as the camera does; flat draws (HUD, menu
  text) have none.
- **Aurora** (aurora/gfxfound, lib/gx/gbuffer.hpp): `AURORA_GBUF=1` adds `ids` (RG32Uint: .r the surface, .g the top
  draw; machine | kind << 8 | material << 16) and `motion` (RGBA16Float: .xy surface, .zw top, render pixels back to
  the picture before) to the EFB passes. `AURORA_GBUF_VIEW=1` shows the surface's identities over the picture (colour
  by kind, each machine its own hue, shades by material), `2` the surface's motion (hue = direction, brightness =
  length), `3` / `4` the top draw's identities / motion.
- **HDR** (aurora/gfxfound, Step 2; scratchpad gfxfound/DESIGN.md "Step 2"): `AURORA_LOOK_RAW=2` is the float EFB with
  every game clamp kept (differs from the 8-bit picture by one step on 27-46% of pixels, more at burner glows: blends
  keep fp16 and are not cut at 1); `AURORA_LOOK_HDR=1` sends it to an HDR screen as scRGB (below paper white the SDR
  picture exactly); `AURORA_HDR_CAPTURE=1` writes each shot also as `-hdr.exr` (linear, 1.0 = paper) and
  `-hdr-preview.png`. Off by default; the 8-bit picture stays the game-exact one.

## Motion blur (mblur, 2026-11-16)

One motion blur for everything (the owner, 2026-11-16): menu camera flights, the Garage whip, the drive's way in and
races, under Options' **Motion Blur** switch (`motionBlur`; on by default, see "The second draw" below) and **Motion Blur Shutter** (`motionBlurShutter`,
milliseconds). It replaced the menu's two grid blurs (menu.c blur_draw and whip_blur_draw,
menu_gx.c menu_gx_blur_grid, `title.blur`, Motion Blur Strength). Presentation only: nothing the game reads.

**The default strength is one number**: `GFX_MOTION_BLUR_SHUTTER_DEFAULT` in `gfx/gfx_motion_blur.h`, 4 (ms). The owner
chose 4 ms on 2026-11-16 from a 4 ms / 2 ms comparison at 1600 km/h ("It can be adjusted later if needed"). Change that
one line to change it everywhere: the settings' default (app_core.cpp), the Options row's fallback (app_menu.c) and the
renderer's start (gfx_frame.c) all read it. It must be one of `GFX_MOTION_BLUR_SHUTTERS` in the same file.

- **Aurora** (aurora/mblur, `AURORA_FEATURE_MBLUR` 65536; GXRuntime lib/gx/mblur.hpp says how): with `AURORA_MBLUR=1`
  (gfx_aurora.c sets it unless the environment says otherwise) every scene pass keeps a two-channel motion target (RG16F,
  at the EFB's MSAA count): each pixel's move since the picture shown before, true frames and pictures between alike
  (the redraw's per-draw projection of that picture). Where the host says the world is drawn, an encoder task blurs the
  EFB along that motion at full resolution: McGuire 2012's tile-max and neighbour-max (8 x 8 blocks, then 3 x 3 tiles),
  up to 20 jittered taps a pixel, foreground and background told apart by depth; taps outside the picture the display
  copy takes count for nothing (no edge streaks). The length is the motion times shutter / (the time since the picture
  before), so 60 and 240 pictures a second blur the same.
- **The post point** (gfx.h `gfx_post_point`, GX_AURORA_POST 0x0068: a cut flag and the shutter in seconds): once a frame,
  in draw_body after the ordered draws (fn_1_545B8), before the 2D section, the HUD and the overlay, so the HUD and the
  menu stay sharp. In the Garage the room is drawn by the menu's overlay, so the menu posts after `garage_draw` instead
  (`gfx_set_post_owner`). Motion Blur off: a post of no time (the place alone), the picture as before.
- **Off costs nothing** (`gfx_set_motion_blur` -> `gfx_aurora_motion_blur` -> Aurora's `aurora_present_motion_blur`): the
  motion target is in the scene's passes only while Motion Blur is on. The settings are read before Aurora starts
  (app_step.c `app_gx_ready`), so a player with it off starts without the target (`AURORA_MBLUR_TARGET=0`, set by
  gfx_aurora.c `look_switches`). A change in Options is taken as a change of Anti-aliasing is: the scene's pipelines
  drawn of late made ahead, then the targets made again at a frame's start (about half a second: each of
  Aurora's GX shaders has one source, on or off, and the shipped shader blobs hold its form for both). Why: the target alone doubled a
  picture between's GPU time (0.41 ms against 0.21 ms in a 240 race at 2560x1440 with 4x MSAA), and with a second target
  the scene loses dual-source blending. Measured after: 0.24-0.26 ms off, 0.87-0.97 ms on at 4 ms.
  The scene load does not read the target (render1-vk121): its machine is its own draws, drawn after the look by their
  marks (Aurora lib/gx/sload.hpp), with the blur on or off.
- **What on costs** (the same race, an RTX 4090; hidden runs, pairs back to back): a true frame 1.5-1.6 ms against 1.0-1.1 ms,
  a picture between 0.9-1.0 ms against 0.22 ms (the blur's three passes 0.5-0.6 ms of it, the target and the prepass
  draws the rest). `AURORA_GPU_TIMES=1` prints these every 600 pictures.
- **The second draw, and how it went** (`GFX_MOTION_BLUR_DEFAULT`, gfx_motion_blur.h: off on 2026-11-16, on again on
  2026-11-17). The game blends almost everything with a fixed destination alpha (802 of 831 scene draws on the main
  page), which Aurora does in one draw with dual-source blending; WebGPU allows that with one colour target only, and
  the motion target is a second, so each such draw took an alpha draw first. On the render worker a true frame of the
  main page cost 13.1 ms against 7.9 ms, and the start check drew 4647 of its 5192 frames: the default went off.
  Since Aurora's **alpha marks** (GXRuntime lib/gx/pipeline.hpp `alpha_mark`) the colour draw alone marks a stencil
  where it lands and one small fill writes the fixed alpha into the marked samples before anything reads alpha (about
  four fills a frame): no alpha draw is left, and the render worker's true frame costs what it does with Motion Blur
  off (medians of six interleaved runs: off 5.7-6.5 ms, marks 5.2-6.6, alpha draws 7.3-10.0).
  What the marks change in the picture, measured in a race (2026-11-17, D3D12, an RTX 4090, pictures of 1408 x 896,
  the blur's own pass left out): every sample's alpha is the alpha draws'; with one sample a pixel the pictures are
  byte-equal (HDR's float scene too). With 4x MSAA about 1,850 pixels a picture differ from the alpha draws' (two
  identical runs differ on 50): 800 by 1, 340 by 2 to 7, 710 by 8 or more (55 at most), the large ones on edges under
  something bright and see-through (the hologram sign, a canopy's glass); with the blur's pass, 3,230 (540 by 8 or
  more). The marks are not what differs, the alpha draws are: a blended draw that writes alpha alone made the GPU store
  one colour, the average, for all four samples of every pixel it covered whole (found of the marks' first fill, read
  sample by sample; the fill now writes with the blender off), and each alpha draw was such a draw. Against the picture
  with Motion Blur off (one target, dual-source) the marks differ on 775 pixels (29 by 8 or more), the alpha draws
  did on 2,330 (730). The owner took the marks' picture on 2026-11-17 (the alpha draws are gone); pictures and
  numbers: GXRuntime lib/gx/pipeline.hpp `alpha_mark`.
- **No motion** at a cut: the core's camera cuts (runahead.h `CameraCuts`, the Judge's cuts and the host's own camera
  of none), the host's course switch (`app_core_cut` -> `gfx_motion_cut`), the first frame, and a camera that turned
  more than 30 degrees in one picture.
- **A machine held sharp** (`gfx_motion_still`, GX_AURORA_MOTION_STILL 0x0069: 1 + the machine): its body draws
  (`AURORA_TAG_BODY`'s machine) write no motion. The menu holds the machine its own camera follows (menu/README.md), so a
  title flight smears the course about a sharp machine; a race's camera follows its machine anyway.

## What a surface is, from the game's records (rtid, 2026-11-15)

A second word pair beside the draw mark, told only when Aurora asks for it (`AURORA_FEATURE_DRAW_IDENT`, given by an
Aurora with `AURORA_GBUF=1`, `AURORA_RT=1` or `AURORA_IDENT=1`): GX_AURORA `SET_DRAW_IDENT` (0x50, sub 0x0061, two
u32: the material word and the object word; GXAurora.h AURORA_IDENT_*), gfx_frame.c gfx_draw_ident. Asked for by no
Aurora (every player's start), the rules return at their first line and the stream is byte for byte the one before
(proof below). Rows: `sim/rule-sites-ident.tsv` (applied before rule-sites-picture.tsv); code: `sim/sim_rules_ident.c`.
No table by name: a custom course or model gets its words the same way.

- **Material** (fn_800789D8 and fn_80078360, each mesh's draw, from the mesh record and its model's layer records):
  the layer count, unlit, reflection layer (and its strength K, the strongest), world-specular layer, cut-out, bump,
  an add layer (combine colour op 1: glow and light maps), vertex colour, distortion, material colour, two-sided,
  no fog, in the model's translucent list, the blend's source and destination. The course loop's one-material
  models (fn_80077E0C) give their first mesh's word for the placement.
- **Object** (fn_1_9BBE4, each placement after its culling): the placement's flags say sky (0x200000) and track
  (0x80010: drawn where machine shadows fall); else ground when the model's radius times its scale is a quarter of
  the course's extent (the static collision box) or more, else a building or prop. Flags kept: no depth write,
  animated, has a collider, mine. Track meshes are split by up to 24 of their vertices placed by the placement:
  road (within the nearest checkpoint's half width + 1 m, and the vertex normal across the line out from the centre
  line: no up vector, so loops and walls work too), side (rails, curbs: within 15 m more) or the track's other parts;
  a strip where half of them lie on one static collision surface type (dash, jump, ...) or, on the road, in one AI
  area (recover, boost, jump). Dirt, ice and lava are embedded track segments, not in either list: not marked yet.
  Custom machines: fn_1_151C3C / fn_1_151C78 (the part's draw: body, cockpit, booster and the part id). Deferred
  translucent draws keep the object they were queued under (fn_1_5489C / fn_1_547F8). Per placement and mesh the
  split is cached (8192 entries, cleared when the course changes).
- **Views**: `AURORA_GBUF_VIEW=1` uses the object word where there is one (road blue, side cyan, track's other parts
  navy, ground brown, buildings green, sky pale, strips hatched: recover green, dash/boost yellow, jump orange);
  `AURORA_GBUF_VIEW=5` is the material view (reflective silver by strength, world specular gold, unlit and adding
  light orange, lit additive pink-red, unlit alone dim orange, cut-out blue-grey, plain grey, no mesh record near
  black, distortion purple). Aurora: `ids` is RGBA32Uint now (.r surface mark, .g top mark, .b material, .a object).
- **The rays** get both words in each captured draw (rt_format.hpp DrawRec, after `stage`: frame keys unchanged).
  `AURORA_IDENT_STATS=N` prints every N captured frames how the rays' derived rules (rt_rules.hpp) agree with the
  records (rt_ident.cpp). Rules are not switched to the records yet.
- **Cost**: two commands per mesh drawn (11 bytes each), ~5% more stream (153.3 MB vs 145.5 MB over 590 copies).
  gfx_dev.c's stream parser knows the command's length (11 bytes, sub 0x0061); a parser that took it as the 7-byte
  draw mark cut the stream and lost the frame's draw-done (the game's GPU-late reset, then a stop in the sound
  shutdown, fn_1_9FEE8: see below).
- **Proof that nothing changes without it** (wincheck --exact, base 03560041 vs this, rtid-rt1 Aurora): course 1
  menu off 900 frames: picture sums 791 of 791 equal, race trace 782 lines equal; menu on with three demo races
  (--demo-frames 400, 1500 frames): 1171 of 1171 equal; menu on into the Garage with two machine swaps: 689-691 of
  691, the differing frames only the swaps' (320, 519), which differ the same way between two runs of the unchanged
  base build.
- **Found on the way**: the sound shutdown's free hook fn_1_9FEE8 takes the reverb's delay lines as `void *` from
  fn_8002420C's u32: with a game reset (any cause) the native program stops there ("MEMORY RULE BROKEN ... from
  fn_1_9FEE8", value 0x8057AC80). Same kind as the site-overrides.tsv row for fn_1_9FE74; not fixed here.

## The rays' course scene: the files the game opens (rtid, 2026-11-15)

(Ray tracing is off for now, 2026-11-18: AURORA_RT is dropped from the environment unless APP_RAYS=1, app_core.h
`app_rays_available`, so none of this runs. render1-vk25, 2026-11-26: the files' feed below, app_dvd.c tell_models ->
gfx_aurora_model_file -> aurora_present_model_file, is DELETED: the rays are parked, a rebuild takes fzr's scene data.) With the rays on (AURORA_RT, the Ray tracing option's switch set), each file the game opens that might hold models
(app_pipebuild.c app_might_hold_models, the emulator's FileMonitor.cpp MightHoldModels) and each course collision file
goes to Aurora whole the first time (app_dvd.c tell_models -> gfx_aurora_model_file -> aurora_present_model_file), as
the recomp's disc monitor sends them. Aurora's rays build the course from them once at the load (rt_scene.cpp: placed
from the file, kept on the GPU, the frame's static draws skipped). Before this the native program never sent them: the
rays rebuilt every frame from the captured draws. Mute City practice start, 30 machines, RTX 4090 lockstep, per 300
frames: triangles built a frame 30-40k -> 3.9-5.1k, CPU translation beside the game 14-19 ms -> 2-5 ms, GPU all
4.4-5.8 ms -> 2.3-4.7 ms (the recomp's own: 4.2-5.0k, 3.6-5.8 ms, 2.5-4.0 ms). Rays off: nothing is sent (Aurora's
pipeline planning as before).

## Rays: native against the recomp, and the records against the rules (rtid, 2026-11-15)

- **Same picture.** Practice start (30 machines) on Mute City Twist Road, Big Blue Drift Highway, Fire Field Cylinder
  Knot and Lightning Loop Cross, rays on through the launch file's auroraRayTracing (the log's "fzgx: aurora: ray
  tracing on, switches set: AURORA_RT=1 ..." line, the same set as the recomp's), native beside the 0.6.5-line recomp
  runner (hfrparity's copy): the same copies look the same (scratchpad rtid/send/rt-*.png). The game's own drop shadow
  is already left out natively with rays on (port/core game_shadow::Frame through app_present_draw's DRAW_ASK, and
  PLAIN_DRAW in the demo): VIEW 3 shows the shadow draw with rays off and none with rays on.
- **Cost** (RTX 4090, lockstep, mean of the 300-frame windows; native | recomp): GPU all 3.4-3.8 | 2.6-4.4 ms, CPU
  translation 3.5-4.2 | 2.8-4.2 ms, rules 1.8-2.8 | 1.6-2.6 ms. High refresh 240 on Mute City (paced): native picture
  between 1.85 ms mean, 22 catch-ups, 3 slow pictures between, 64 late true frames; recomp 2.65 ms, 45, 39, 83.
- **Rules against records** (AURORA_IDENT_STATS, the ray scene off so every draw meets the rules, 1500 frames each):
  reflective, world-specular and additive agree on 99.6-100% of draws (both read the same layer setup). The rest:
  sky placements the rules do not treat as sky (65-197k draws a course, none the other way except 6-8k ground or
  building draws called sky); glow and light: the game's unlit draws that add light (light maps, lamps, the Mute City
  city lights, Lightning's road) mostly not glowing by the rules' brightness test (640k-1.1M draws), while the rules
  make a lit road glow on Big Blue (116k) and Fire Field (24k); translucent outside the additive ones: both ways,
  mostly buildings. Machines: the rules see a normal-lookup shine where no world-specular layer is (21-30k) and miss
  some reflection layers (26-35k).
- **Not covered yet**: dirt, slip and lava strips (embedded track segments: the segment tree, fn_1_1B010's test);
  tube and cylinder roads read as side (their centre line is the tube's axis: a segment's tube flag would tell).

## Catch-ups in the paced menu demo (nativepace, 2026-11-15)

- **What a catch-up is** (aurora_present.cpp, `most_waiting_to_draw`): Aurora's presenter takes a true frame with 3 or
  more queued behind it, decodes it for its state and never presents it. The player sees the picture before it held,
  then a jump of two steps. The host's hand-overs (`GFX_PACE_LOG`) stay even at 16.68 ms. The stall is on Aurora's thread,
  and `AURORA_QUEUE_LOG=<file>` shows the queue grow. The log prints at most 10 catch-up lines a minute; the end's
  `events: catch-ups N` line has the true count.
- **The periodic ones came from the measure itself.** wincheck takes 16 shots by default. For each one the presenter
  waited for the readback, then wrote the PNG on its own thread: a 14.7 MB copy plus Adler and CRC sums, byte by byte,
  60-100 ms. The catch-ups at copies 31-35, 80-83, 129-131 and 179-180 follow the shots at 30, 79, 128 and 178, and
  garagebuild's "every ~76 copies" is the same spacing for a longer `--frames`. 3 paced runs with shots had 44-67
  catch-ups; 3 without had 0. aurora/pace 98563cc writes shots on a thread of their own (0 catch-ups in 5 of 6 runs with
  16 shots; the sixth run fell behind from copy 667 onward and has not been explained). wincheck `--paced` takes no shots
  unless asked (`--shots none`), and its result has a `pace:` line with the catch-ups after copy 60. No player path takes
  shots: `debug.auroraShots` and `--shots` only. With no window, Aurora reads back every frame it has time for
  (`no_readback` is off), and that is a test path too.
- **The start's catch-up** (copy 11-13: every cold-cache start, about one warm start in three) was the gate frame. It
  hands Aurora the course's lists for the first time (2.9 MB, 4560 list calls, 44 ms of `st_dl_calls`) while the warm-up
  still compiles. Aurora spent 85 ms on it and the next frame. Copies 2-10 are black, and the fade-in starts at 11.
  app_main.c's start hold (d99eb35c) makes the frame after the gate wait for Aurora, then restarts the clock's schedule
  (`app_window_pace_restart`), so black copy 10 stays up 55-78 ms longer. 6 of 6 cold starts went from 1 catch-up to 0.
- **Course changes** (`--demo-frames 600`, 3 runs of 2400 frames with 3 changes each) had no catch-ups.
- **Still open, not catch-ups:** "late true frames" (GPU work done 2-10 ms past the usual: 20-120 in a 900-frame run)
  and 0-5 "slow pictures between" (8-22 ms on the render worker). At 240 Hz these can cost one refresh each and were not
  measured on a shown window (agent runs are hidden).

## The launch's first picture and the pipeline misses (nativepace2, 2026-11-15)

- **Copy 1 was grey (64/255).** The game's boot clear (fn_80070774: it sets the copy clear colour black, then copies the
  EFB to the display with clear) copied an EFB Aurora had cleared to the SDK's GXInit grey: Aurora's own start runs GXInit
  and begins each frame with a clear to the copy clear colour. gfx_aurora.c sets the copy clear colour black (BP 0x4F/0x50)
  in Aurora's stream before its empty copy 0, the console's EFB at the start (the IPL's last picture faded to black).
  Copies 1-8 are black now. The program's own window (app_window.c) paints itself black (class brush and erase) until
  Aurora's first picture: before, it showed unpainted for the 0.5-1 s of Aurora's start (not seen: hidden runs only).
- **The misses** (`[pipelines] MISS`) came from the seed's sets: recorded in lockstep, without the pictures between, they
  lacked the paced program's keys (both keys of the first fade-in picture's miss, frame 11 cold), the keys a course reached
  by the demo's switch draws (its racers: the frame 591-642 miss), the Garage's Choose thumbnails (no seed had them: 40
  draws at frame 231) and all of a race from Solo (371 of 1318 draws left out of its first picture cold, 563 draws in 12
  frames). Keys in no set are dropped from the warm-up once the host names a set, so each missed at its first draw on
  every start. The boot's own frame-2 draw (the EFB clear's pipeline) and frames 4-5 came after ~1500 others in the queue
  (aurora/pace 7e6f4ff: the sets remade from paced runs, a set "solo race" the menu asks before "garage", the boot's keys
  first, EFB clears wait for their pipelines). Cold, paced, the Garage twice and a race from Solo: 0 draws left out; 4
  course changes: 0.

## Late frames and slow pictures between (nativepace2, 2026-11-15)

Measured in back-to-back pairs of hidden paced 900-frame runs (menu demo, warm caches), with `AURORA_STAGELOG` (the
threads' sampled states, `L` rows the machine's CPU busy), `GFX_PACE_LOG` (the host's hand-overs) and Aurora's event counts.
The PC was shared with other agents' compiles all along (Windows' CPU at 81-100%, WSL's load 20-46).

- **The host's hand-overs** were 16.68 ms apart on a quiet PC, but on a PC at 100% CPU 38-148 a run came over 20 ms
  (up to 97 ms), the frames queued behind and Aurora skipped some (catch-ups 8-20). The game's thread was then mostly
  waiting (on Aurora and its own timer), its late hand-overs all at moments the machine was 100% busy (38% at on-time
  ones). A shown window now runs the process above normal priority (app_window.c; `APP_PRIORITY=1` asks for it in a
  hidden run, `0` refuses it), the compile threads staying below the process's normal. 3 pairs, same program, normal
  vs above: hand-overs over 20 ms 38/148/90 -> 6/1/2 (the most 47-95 ms -> 20-22), catch-ups 8/14/20 -> 3/4/2, slow
  pictures between 6/18/18 -> 5/5/6. Hidden runs (agents', beside the owner's game) keep normal priority.
- **Slow pictures between** (8-22 ms on the render worker): the worker is not short of CPU then but waiting in the kernel
  (wait reasons Executive and UserRequest, 60-90% of the samples, against 91-98% running in pictures under 3 ms), in one
  of three places: the swap chain's next texture (`rd_t_acquire`, 3-7.5 ms), the present (10 ms) or the uniform upload
  (`rd_uniforms`, 5-10 ms). The upload is one span of 2 MB a picture on average (up to 7.7 MB, its blocks lie densely
  through the buffer: a gap of 4 KiB still made 3 writes of 2 MB), 0.3 ms on average; a smaller gap changed nothing.
  These are waits on the GPU and the swap chain, not our CPU work.
- **Late true frames** (the true frame's GPU work done 2-10 ms past its running average) come in runs of 5-12
  consecutive frames as the average climbs (4.85 -> 8.19 ms, copies 80-91 of one run), not with compiles (all done by
  0.9 s warm). Priority does not change them (61/37/35 vs 62/40/32). With `AURORA_PRESENT_FIFO=0` (the newest present
  takes the screen) they were 3-4x fewer in 2 pairs (78 -> 16, 63 -> 22), so in hidden runs most of the GPU lag is the
  FIFO present's queue. Not changed: a hidden window's presents are not a screen's, and FIFO is what keeps a shown
  window's pictures on their refreshes. What a shown window could change: the presents go to a real 240 Hz flip
  queue (its acquire and present waits are the screen's cadence, not DWM's hidden-window path), so both the late true
  frames and the acquire/present waits must be measured there before FIFO or the swap chain's depth is touched.

## The course switch's stutter: the next race's textures made ahead (native/hfr60, 2026-11-15; handover)

Owner: "When loading a new track in the main menu, there is an extremely brief stutter." Measured in hidden paced
240 Hz runs with four seamless cuts each (`wincheck.sh B --paced --frames 2700 -- --hfr 240 --demo-frames 500`, with
GFX_AURORA_LOG, AURORA_STAGELOG, APP_FRAME_TIMES, APP_RACES_LOG=1; tools in the scratchpad's hfr60/: cutstats.py,
gapstats.py, loadstats.py, pcsym.py):
- **The hitch is the cut.** In each cut's first 2-3 frames Aurora's stream thread decoded draws for 30-90 ms
  (st_dl_calls; normal 2-5 ms), so true frames came 50-100 ms apart. Code samples inside those stretches
  (AURORA_STAGELOG_PC=Aurora_FIFO_processor, symbolized with llvm-symbolizer against menu-dev's aurora-present.dll)
  were about two thirds new textures (convert_texture, new_static_texture_2d, texel hashing, the driver making the
  resources): the new course's textures made at their first draws, the work the game's own switch hides under its
  black fields. Texture re-hashing after "main memory moved" is ~0.4 ms; pipeline misses skip draws and never block
  (pipelines are native/prepgfx's, not this).
- **Made ahead.** gfx_dev.c keeps every texture the background race's stream loads (each map's mode0, mode1, image0 at
  its image3 write; palettes left out) and, once that race waits at its gate, gfx_next_textures_step sends them a share a
  frame (NEXT_TEXTURE_BYTES 320 KiB of texels; 768 KiB put up to 15 ms on the stream thread in one frame) with their
  texels in the shown race's stream: Aurora's GX_AURORA_PREPARE_TEXTURE (aurora/stutter) hashes, decodes and uploads
  each into its content cache, so the cut's draws find them (content-keyed: the same bytes at the new arena are hits).
  app_races_ready waits until all are sent (an Aurora without AURORA_FEATURE_PREPARE_TEXTURE: at once, as before). Per
  cut 540-641 textures, 4.2-5.7 MB, over ~15 frames before the cut; over a run 321 made, 2012 already cached.
- **The presentation copy ahead.** The cut's 16 MiB copy of the menu's presentation memory into the new arena took
  4-6 ms of the cut's frame (first writes to untouched pages); copied ahead 2 MiB a frame while the race waits, the
  cut's copy is 1.8-2.6 ms. Since stage 1 of app/README-instances.md (2026-11-15) the presentation part is one block
  mapped into every arena: the cut copies nothing, and the copy ahead is gone.
- **Results** (time lost to late true frames in copies C-5..C+25 of each cut; back-to-back pairs, the PC's load
  20-35): pair at a run baseline of 7 ms/30 copies: before 21-45 ms, after (textures) 15-24, after (textures and
  copy, b-5) 16-23; pair at baseline 19: before 38/129/52/40, after 33/79/34/18; the cut's longest list decode
  before 17-41 ms, after 6-15. What is left at a cut: one true frame 10-14 ms late (cut + 2): the gate frame's own
  game-thread work (~10 ms against 3-4: the copy above, gfx_move_ram 0.3-1.8 ms, the new race's first frame with the
  Garage's swap and repaint) and Aurora's first frame of the new race (2 MB of list definitions after the list cache is
  dropped at the cut, 5-11 ms).
- **The slices** (the background race's 8-10 ms on the owner's PC; 4-5 ms median, 10-14 most here): frames holding a
  slice lost about as much as frames without, 82 against 70 and 81 against 75 ms per 100 copies, late by over 4 ms
  4-5% against 3-4%. A small cost, within this PC's noise, not a visible piece of the stutter in these runs; the
  owner's late true frames after a load fell in the frames where the new course's pipeline set compiles (prepgfx's).
- **Checked by picture** (2026-11-15, 5486ad20 on aurora/live 24fc53d): `GFX_NEXT_TEXTURES=0` turns the textures made
  ahead off. Lockstep runs with every picture summed (`wincheck.sh --exact --menu off -- --demo-frames 500`, three cuts),
  on against off: the races after cuts 1 and 4 (courses 34 and 25) give the same picture in every frame from the cut's
  first on (564 and 164 frames, offset only by the cut's later copy). Course 35 after a cut matched in no pair, off
  against off and on against on too (as the first race, without a cut, it repeats exactly: 591 of 591), so that is the
  switch's own, not the textures': its stills look right. Tools: scratchpad hfr60/sumsmap.py RUN_A RUN_B.
- **Next:** (1) the coordinator merges aurora/stutter (24fc53d) into aurora/live; then native/hfr60 is published on
  a runtime built from that aurora/live (menu-dev's runtime has no PREPARE_TEXTURE: the native side then does what it
  did). (2) The gate frame: keep the list cache across the cut (gfx_move_ram drops every list; each call is checked
  against main memory by memcmp, so the old race's copies are no danger, but check the reasoning in "Display-list
  cache" before changing it), and find what else of the ~7 ms is the Garage's (menu_garage.c's swap at the cut).
  (3) Correctness: compare a picture after a cut with and without the textures made ahead (the content key makes them
  the same texture; not yet checked by picture).
  Kept for it: D:\FZero\stutter-rt (menu-dev's DLLs with aurora/stutter 24fc53d's aurora-present.dll and .pdb, built
  by ~/projects/aurora-stutter/build-win.sh), its evidence/ (the baseline-19 pair's present and frame logs, the four
  scripts), the build ~/projects/native-hfr60/b-6 (9657275f's tree).

## The course switch's stutter, round 2 (native/stutter2, 2026-11-15)

Measured in hidden paced 240 Hz runs, four cuts each, back-to-back pairs, the PC loaded by other agents' games (the
scratchpad's hfr60/measure.sh BUILD NAME [--env ...]: wincheck --paced --frames 2700 -- --hfr 240 --demo-frames 500 with
the logs; ingaps.py, stagecopies.py, cutpc.py beside it). APP_RACES_LOG=1 now times the cut's frame in parts and counts
the list calls of the cut's first frames.
- **The game thread hands every copy over on time through the cut** (in_us 16-17 ms apart at C-1..C+4 in 15 of 16
  cuts): the cut's frame is the presentation copy 1.4-3 ms, gfx_move_ram 0.4-1.3 ms, the new race's frame 1.4-5 ms.
  The visible hitch is Aurora's: the new race's first frame (copy C+2) presented 25-36 ms after the one before.
- **That frame drew three times what a frame of the race draws**: 1323 list calls against 338 (other courses 2071/1003,
  1639/650), the 30 machines' silhouettes drawn again at once (shown_shadows_again, after the background race's were
  lost) with 30 copies. Now 6 a frame over the cut's first 5 frames, which lie in the game's own fade from black (stills
  checked: nothing shows). Aurora's drain of that frame 15-23 -> 10-12 ms, the next frame's submit 8-9 -> 3-6 ms and
  its slot waits gone; C+2's gap 25-30 -> 22-26 ms on the courses other than 35 (pairs of 8 cuts).
  `APP_SHADOWS_PER_FRAME=0`: all at once, the way before.
- **The display-list cache is kept across the cut** (each call is compared with the new race's memory as ever; Aurora's
  stored lists are bytes only). The first frames give 120-370 lists (0.5-1.4 MB) instead of 1373-1636 (1.4-2.4 MB);
  gfx_move_ram 0.4-1.3 -> 0.02 ms. Equal picture sums with and without (courses 34 and 25, every frame), GFX_DL_CACHE=2:
  0 wrong in 460k calls. No change in the visible gap could be told from the noise. `GFX_DL_KEEP=0`: dropped as before.
- **The textures**: with GFX_DL_CACHE=0 (every load seen) the cut's first frames load 112-288 textures, all made ahead,
  none with a palette; the 10-11 others are EFB copies (the menu's 640x448 keeps in presentation memory, the shadows).
- Left: the first frame still decodes ~10 ms (normal 3-5) and course 35's first 40 frames run at Aurora's limit
  (17 ms a frame, GPU-bound: begin_slot_wait ~10 ms; on this loaded PC). Course 35 after a cut also differs from run to
  run (as the first race it repeats), with or without any of this.

## The course switch's stutter, round 3 (native/cutframe, 2026-11-15)

The owner still felt "a small pause" on 62b1f837. Measured as before (scratchpad hfr60/measure2.sh, framegaps.py: every
present, true or between, by its time; cutwin.py: the longest screen interval from copy C to C+4 against the same window
elsewhere in the run), the worst screen interval at a cut was 22-31 ms (the screen's frame 4.2 ms), always the one
ending at C+2 (the first frame drawing the new race, 1.2-1.75 MB of stream):
- **No pictures between for the frame the cut resumes** (~14 ms of it). The new race resumes inside a frame whose tick it
  had in the background, so the core's run ahead had no pass for it; the next frame's step is not the previous one + 1
  either (none_state). The title page's own machine (the menu's drawing, moved by its host corrections) stood a whole
  60 Hz frame and more. Now **held pictures** (core runahead.h SetHostHeld, HoldNext): a frame the race has no pictures
  between for (a cut, a step that is not the next, out of the race, a camera cut, the host's camera with no view) gets
  them anyway while the host has drawing of its own that moves: every correction the identity (the race's true picture
  held), the menu's own drawing moved by menu_host_at at each picture's moment (app_menu.c app_menu_host_held, the true
  lens). app_races_cut calls app_core_cut (HoldNext) for the resumed frame. `APP_HFR_HELD=0`: none, the way before.
  Pairs on the loaded PC (8 cuts each way): the cut's worst interval 7.5-15.5 ms (one 35.9: that C+2 hashed its
  textures for 16 ms, the PC paging) against 17.4-37.7 without; the same window elsewhere in those runs: median 8-9 ms,
  90th 10-16 ms.
  Recomp debt: the recomp's adapter sets no SetHostHeld (it has no drawing of its own over a race), so nothing changes
  there; a host drawing over the recomp's race would need the same hook.
- **The textures (c)**: the 11-25 "not made ahead" (5.8-7.1 MB) were the menu's own images in presentation memory
  (640x448 RGBA8 and the like, physical 0x1A00000 and up, the same block before and after the cut: Aurora has them); the
  log now counts them apart ("the menu's own"). The course's own misses left: 1-8, 0-0.12 MB. The picker agent's course
  5 hitch (18 pipeline misses) is pipelines: native/prepgfx's.
- **The lists (b)**: Aurora's GX_AURORA_DL_DEFINE stores the bytes only; every GX_AURORA_DL_CALL decodes them again
  (command_processor.cpp). Defining the new race's lists ahead would move a copy of ~1 MB, not the decode: not done.
- Left: C+2 itself, Aurora 11-14 ms from its hand-over to its present (normal 4-5): drain +6-8 ms (list decode +1-3,
  texture hashes +0.5, every texture rehashed once since the cut marks all of main memory written; the rest the frame's
  draws) and the end of frame on the render worker +2-6 ms. Its pictures between are passed by the clock.

### Handover: draw the coming race hidden before its cut (planned, not started; 2026-11-15)

The owner's plan (via the coordinator): the race loaded beside is never drawn, so its first real draws (pipelines,
lists, textures, the first frame's drain) all land on C+2. Draw it offscreen for its last ~0.5-1 s before the cut (true
frames only, 60 a second or every other one, into a target never shown), and hold the cut until N hidden frames in a row
have 0 pipeline misses and a near-normal drain (capped at ~3 s; log why it cut). The fade covers the wait. What is known
for it:
- **Where the background race stands.** It waits at its gate in app_step.c (the step half of a frame, phase 0x28/0x29 for
  the demo) through app_races_hold_gate; it runs no frames while it waits. The frames before the gate do draw the course
  (the textures made ahead and the GX state given at the cut both come from them: next_tex_reg, s_bgs), so the stream of
  its last drawn frame before the gate shows what C+2 will draw. The resumed frame itself (C+1) draws nothing (0 list
  calls, 0 draws).
- **Why that frame and not a new one.** Drawing a new frame of a race at its gate means running its draw half with no
  step: the game's draw code writes main memory (matrix stacks, its display-list buffers, counters), so it needs an undo
  (the core's Rollback) to keep the race exact. Replaying the recorded stream of its last drawn frame needs neither: the
  native program keeps the bytes (with its list calls, as dl_expand turned them) and the memory they read stays as it is
  while the race waits.
- **The native side (gfx_dev.c).** Today out_put drops everything while gfx_background is set. Keep the background
  frame's bytes from its start to its XFB copy (a buffer per frame; the last whole one kept), and at the shown race's
  frame ends during the gate wait send them bracketed: a new Aurora command "hidden frame" with the background arena's
  RAM base, the bytes, "hidden end" with the shown race's base. The list cache's ids are shared by both races (each call
  is checked against the memory current when it is written: the background's for its frames).
- **The Aurora side (a new branch off aurora/live).** A hidden frame must: save and restore the whole GX state (the
  command processor's CP/XF/BP state, g_gxState, the texture objects' cache); draw into a private EFB target and keep its
  EFB copies apart (the copy textures are kept by address, and both races use the same addresses), never present or count
  its XFB copy as a frame, never touch the redraw's held frame (pictures between) or the rays' scene; and bypass the
  texture hash memos (texel_hash_now keys them by physical address: a background frame's hash would be taken for the
  shown race's texture at the same address), i.e. hash with NoGuest. A "decode only" variant (pipeline configs made and
  their compiles asked for, textures resolved, nothing encoded) would give the pipelines and textures for less GPU time,
  but warms neither the render worker's end of frame nor the bind groups; measure both.
- **Readiness.** Aurora would report per hidden frame its pipeline misses and drain time (an aurora_present_* call the
  program reads at the gate); the cut waits for N clean frames in a row or the cap.
- **Measure.** measure2.sh/framegaps.py/cutwin.py (scratchpad hfr60), pairs, the shown race's frame times while the hidden
  frames are drawn (the stream thread's drain grows by a hidden frame's ~4-10 ms each time: alternate frames, or every
  third, if the shown pictures lose their slot), and picture sums with --exact to prove the shown pictures equal.
- Known costs at C+2 now (round 3 above): Aurora 11-14 ms from hand-over to present, drain +6-8 ms (lists +1-3, texture
  hashes +0.5, every texture hashed again since the cut marks all memory written), the render worker's end of frame
  +2-6 ms, plus a course's missing pipelines (course 5: 18, "planned by nothing" keys that no seed, run or walk had).

## The host's drawing in the pictures between (native/viewcut, 2026-11-16)

Owner, at 240: the Garage's machine grid "doubling/triple vision" when the shelf changes, the chosen machine's green
outline a detached blob, the background on the Garage's way in and out, and "the camera jumps" entering drive mode.
Found with Aurora's redraw shot tables (AURORA_REDRAW_SHOTS) and APP_HFR_PICTURE_LOG (scratchpad menuhfr/pics.py):
- **The grid** (shot tables at the shelf switch, owner's settings, 2560x1440, MSAA 4): of the live cells' draws 701 to
  1164 a frame carried mark 0, not the menu's MENU_MARK(0), so the redraw classed them World and moved them by the race
  camera's correction (lens and shift included: cells scattered and resized); their outlines (flat, as drawn) stayed:
  the "green blob" is the chosen machine's silhouette ring left where the machine was. Cause: the menu's drawing calls
  the game's own draws (fn_1_870BC, the flush fn_1_545B8), whose mark sites (sim_rules_picture.c) pushed and popped the
  sim's own stack: the flush's EFFECT span ended on "none", and the deferred parts queued inside kept none. The stand
  was classed as the room (0x302, not turning) the same way.
- **Fix, two layers.** (1) Inside the overlay (gfx_frame.c overlay_call) the host's mark rules: the sim's marks are
  not told there and a node queued there keeps the host's (sim_rule_mark_host). (2) The overlay is a scope Aurora knows
  (GX_AURORA_HOST_SCOPE, AURORA_FEATURE_HOST_SCOPE, aurora/viewcut): a draw in it is the host's in every picture between
  (as drawn, or its MENU_MARK's host correction), never the race camera's or a race machine's, whatever it runs; one not
  marked as the host's is counted and said ("[redraw] host drawing: N of its M draws not marked as the host's"; the
  run's end line "redraw host drawing: ... not marked as the host's N in all" is the check: 0). Shot tables after: the
  grid's draws 0x300 (as drawn), the stand 0x303 (turning); still against picture between at the switch 66723 and
  185568 pixels differ before, 1549 and 1290 after (the turning cells, as meant).
- **Drive's landing** (AURORA_RUNAHEAD_CUT_LOG=1, new: each camera cut and what of the camera changed): "mode 0/0,
  follow 0/0, state 00020000/00000000": the tick took the chase record with the menu's camera in it (menu.c
  menu_game_camera_apply writes +0xA8 = 2, and a view a frame older than the game's own), so the landing was a cut and
  its pictures held (the race stood a field). The tick now takes the game's own record (menu.h menu_game_camera_own,
  around runahead::Begin; nothing of the game's runs between): no cut, and the landing's pictures between on the path
  (eyes 616.76 / 615.62 / 614.48 between 617.90 and 613.35). A continuity test on the host's own views (as the
  core's Judge) was tried and dropped: the menu's flights move ~1000 units a second, 63 START pictures were held.
- **The menu camera's road** (app_menu.c app_menu_view_between): the ground's point and normal were blended from a
  step with no road in reach (the game leaves them as they were) to one with it: the first picture between turned 3
  degrees off the path (the Garage's way out, the main page after a jump). Now blended only when both steps found it.
  menu.c game_camera_between also blends two game views only within the core's camera test (40 units, 30 degrees).
- **A display list with a command past its end** (gfx_dev.c dl_expand_bytes) is cut there, not passed on (Aurora read
  past it and stopped: the emblem crash), and said with its vertex state and the host's mark then.
- Test tool note: AURORA_REDRAW_SHOTS at copies 1 or 2 apart stopped Aurora's presenter (both builds); 4 apart works.

## The pictures between checked (native/btwroot, aurora/btwroot, 2026-11-16)

Owner, at 240: the Garage's background doubles on the way in and on the way out. Cause: the backdrop (the game's
fn_1_133E04, drawn with cameras of its own, the same in every true picture while the menu's camera sweeps) went out
under the room's mark, MENU_MARK(2), which menu_garage.c told at the scene's start, apart from the room's camera. The
pictures between moved it with the menu camera's correction and each true picture put it back.

The root was not that one mark. A picture between is built from a second description of motion kept by hand (the
host's marks, menu_host_at's maths per kind, the race's classes inferred from geometry), and nothing compared what a
picture between did with what the next true frame really had. Three parts:

- **The check** (Aurora `redraw.cpp` `check_next`, at each held frame's end). When true frame N comes, each of its
  perspective draws with a matrix of its own is found in held frame N-1 by its key (mark, texture, count, first
  bytes, position array). Three points of it are put on the screen three ways: as N-1 drew them, as N draws them,
  and as the last picture between drawn put them (its class's correction). "Moved otherwise": off its fraction of
  the real move by more than 2 px (at 1080 lines) plus a fifth of that move. Left out: a real move over 0.6 of the
  half screen (a cut), the same model drawn several times when two are nearly as near, a true frame after one not
  drawn (a gap), flat draws, view-space and vertex-matrix draws, offscreen passes, layers, the Icon/Over/ByVertex
  classes. It ran one true frame in 8 and is gone now with its switches (render1-vk76; the draws' keys stay, which
  `gbuffer::kept()` uses). Its end line was:
  `[aurora-present] redraw check: N draws in M frames ... K moved otherwise (H the host's) ...; by class ...`.
  **H is the health number of the host's marks: a new non-zero H in a menu walk is a wrong mark or a missing
  correction.** A race has a few a frame that are no wrong class: course parts that move by themselves, a lens
  that changes. Cost, 30-machine demo race: 84 us on a checked frame (render worker), 10 us a frame averaged, plus
  the keys 43 ns a draw, 10 us a frame averaged (Aurora's thread): about 0.02 ms a frame.
- **A mark is told only by the call that loads its matrix.** menu_gx: `menu_gx_load_in(frame, m)` (the pages':
  menu.c `load`) and `menu_gx_load_mtx` / `menu_gx_2d` (no frame); every scene starts in no frame
  (`menu_gx_scene_begin`, `_scene_over`, `_rect_aside`) and the page's matrix and frame come back together after
  it. menu.c's and the flat pages' free-standing marks are gone (30). What is held before the camera (the anchor
  word, its plate, the title's words, the view's planes) is loaded as its place before the camera itself
  (`s_held`), no longer as camera times place under a mark of "fixed". The Garage: `frame_room`, `frame_turning`
  load the game's matrices and tell the mark; the backdrop is `frame_backdrop`: MENU_MARK_OWN
  (`AURORA_TAG_VIEW_OWN`, 255: drawn as the true picture has it, known to move by itself, counted apart by the
  check and not as moved otherwise; an older Aurora draws it the same).
- **The film** (`app/tools/film.sh`, `film.py`): every true picture and picture between of a stretch of copies from
  one lockstep run (`APP_TEST_FRAME_HOLD=A-B:MS` makes the program wait at the end of those frames so Aurora draws
  and shoots all three), `film.py measure` (a box's shift in each picture against its true picture) and `strip`
  (true | three between | next true | the four laid over, runs one under the other).

Numbers (paced 240, the owner's settings, every frame checked; the host's draws moved otherwise, before -> after):
Garage entry 2629 in 38 checked frames (worst 384 px) -> 37 in 86 (worst 170 px); Garage at rest 766 in 172 -> 0 in
184; CHOOSE open 394 -> 0; shelf switches 321 and 327 -> 0 and 0; Garage exit 3644 in 82 (worst 817 px) -> 88 in 68
(worst 73 px); drive-mode landing 18 in 19 -> 42 in 39 (the same draws, more frames checked); course crossfades 0 ->
0; Replays page opening 33 -> 33. The film's measure of the backdrop, pictures between against their true picture:
entry copy 298 15/33/44 px -> 0/0/0, exit copy 628 11/18/28 px -> 0/0/0.

What the check still reports in the menu (none of it a wrong mark; each a thing that moves by itself between two
true pictures and has no correction, so it steps at the true pictures' rate):
- the backdrop's scroll: its three bands move toward the eye by the room's clock (fn_1_133E04's loops: 0.05 and
  0.075 units a field), median 4 px a field, up to 32 px as a ring passes the eye; counted apart (MENU_MARK_OWN),
  about 144 draws a frame in the Garage;
- a page's words folding away or in during a page change (menu.c `draw_page`, the rows' fold and the logo; 25 to
  170 px over about ten frames) and the anchor word's glide (`draw_anchor`; up to 36 px a field in the film);
- the stand's glass and the cockpit's (the game's sorted list, drawn under the room's mark at garage_draw's end):
  5 to 14 px over the first eight frames of the way out, while the turntable whips.
Not checked: the outgoing race of a course fade (layer 1), and a replay playing (in a hidden run no picture was
sent while the replay played; not looked into).

## The Garage backdrop's scroll in the pictures between (native/btwscroll, aurora/btwscroll, 2026-11-16)

The backdrop's three bands stepped at the true pictures' rate at 240 (above: counted apart, MENU_MARK_OWN). They are a
closed law of the room's clock (fn_1_133E04: band piece n at z = (n - 5) * spacing - spacing * (clock % wrap) / period
under the function's second camera), so the coming true picture's places are known when the pictures are asked:

- **The function says its parts.** Three rows in app-sites.tsv call `sim_rule_host_band(n)` (sim_rules_picture.c: a
  hook only a host that plays the function sets; the game's own menus: nothing) at its start (0: the two planes),
  before the rings' loop (1) and before the side frames and the last band (2). The Garage's hook (menu_garage.c
  `backdrop_band`) tells no frame, MENU_MARK(7) and MENU_MARK(8). MENU_MARK_OWN is gone.
- **The corrections** (menu.h kinds 6 and 7, MENU_HOST_KINDS 8, `garage_backdrop_host`): each band's move from the
  clock as drawn to the clock the coming picture will have (garage_draw's own count: the game's frame counter moves at
  a frame's end, the request is made at the next one's start), by the game's law at both, less the whole spacings of a
  wrap; times the picture's share; along the third column of the band camera's view (the game's mtxB after the
  function): V T(0, 0, move) V^-1. The rings 0.075 units a field (0.1 over their wrap, the game's own), the others 0.05.
- **Their own lens.** The backdrop is drawn with the game's projection, not the menu camera's: the lens of a picture
  between is not put ahead of these kinds (menu.h MENU_HOST_OWN_LENS, app_menu.c), or the way in and out would
  scale it.
- **The check** (Aurora): a
  scrolling row's new end piece is left out (the nearest draw of the frame before must be under 0.45 as far as the
  next nearest, was 0.5: at the last band's wrap, each 160 fields, the new far piece was taken for the old far one).

Numbers (the walk of "The pictures between checked", paced 240, every frame checked): Garage at rest 598 checked
frames, 117,072 draws: 0 moved otherwise, 0 moving by themselves (before: 0 moved otherwise with about 144 draws a
frame counted apart, 101,672 in the run; with the first Aurora of this change 3, the last band's far piece at each
wrap). With the scroll told backwards (GARAGE_BAND_X=-1, a test): 3346 in 235 of 236 frames, so the check reads the
bands. Way in 32 in 5 frames, way out 26 in 13: the pages' words and the stand's glass as before, none the backdrop's.

Still at 60 in the Garage: the first plane's texture moves by the clock (its texture matrix, fn_1_133E04's
lbl_8006D7F4 call; read from the code, unverified by a picture): no correction moves a texture matrix.

What it costs (native/btwdrive's measure, 2026-11-16: the Garage alone at rest, paced 240 at 2560x1440 MSAA 4, warm
cache, the same tree with and without the scroll, three runs each, alternating, Aurora's stage log
`AURORA_STAGELOG`; medians of 715 to 1043 pictures a run, microseconds):

| | picture (rd_picture) | uniform write (rd_uniforms) | patch (rd_patch) | encode | submit (rd_t_submit) |
|---|---|---|---|---|---|
| without | 2815, 2803, 2600 | 55, 54, 53 | 23, 6, 9 | 361, 356, 331 | 1433, 1521, 1321 |
| with | 2558, 2484, 2643 | 79, 80, 73 | 23, 16, 19 | 357, 330, 338 | 1320, 1266, 1365 |

The scroll's 144 corrected draws cost about 25 us a picture, all of it the uniform write: the patched blocks go to
the GPU as one span from the first to the last (frame.cpp `redraw_held`), and the backdrop is the frame's first
drawing, so the span now starts at the buffer's start. A corrected draw itself is one 64-byte copy and one 4x4
product (0.1 us). The picture's whole cost does not move outside the runs' spread (about 300 us between runs of one
build). The two failed start checks of the first landing tries (93% of frames drawn) were not the scroll: both
shipped a new Aurora DLL, so their cache was cold, and on that evening's PC the Garage runs of both builds drew 93
to 100% of their frames (without: 1141, 1128, 1192 of 1192; with: 1164, 1106, 1122, 1191).

Where a Garage picture's 2.2 to 2.8 ms goes (`AURORA_REDRAW_SURVEY`): the held frame is 10 passes for 215 draws,
each pass on the 2560x1697 MSAA 4 target and 8 of them ending in a full-size resolve (four hold one or two draws:
the menu's round trips through the EFB split the frame). Handing the passes to Dawn is half the picture (1.2 to
1.5 ms), encoding 0.3 ms, the corrections under 0.1 ms; building the frame's render bundles ahead costs another
0.55 to 0.63 ms a true frame (`rd_prebuild`). The pass count is the cost, not the draws' classes.

## Object slots: things of the race that move by themselves, in the pictures between (native/btwmeteor, aurora/btwcost, 2026-11-16)

The check's largest number in a race was Meteor Stream (course 32): about 8 world draws a frame "moved otherwise"
(6052 of 148,195 checked draws in one run), the rocks falling past the track. A picture between gave them the
camera's correction alone, so they stood in the world for three pictures and jumped at the true one.

They are in a machine's case: state the step advances (100 entries of 0x44C bytes at the background object + 0x434:
+0 kind, +4 life, +8 place, +0x20 velocity, +0x2C/+0x2E angles, +0x38 scale; fn_1_FED34 adds the velocity and the
spins), drawn from that state alone (fn_1_FF038: a streak sprite laid in the view from place and velocity, and for
a rock its model at T(place) S(scale) Ry Rx). So the next pose is in memory when the pictures are asked.

- **Aurora**: a mark kind `AURORA_TAG_OBJECT` (9, bits 0-7 slot + 1) and one call beside the host kinds',
  `aurora_present_redraw_objects(corrections, pictures, slots)`: one 4x4 per slot per picture for the next request,
  the draw's whole correction (P' = P * C). 128 slots (`AURORA_REDRAW_OBJECT_SLOTS`), `AURORA_FEATURE_OBJECT_SLOTS`
  (131072). redraw.cpp classes such a draw by its mark alone (class Object - slot), whatever its matrix looks like;
  a slot not told for every picture of the request falls to its data's class, as before. The check reads the class
  (its own end line: "redraw objects: N draws a frame by their slot; the check: moved otherwise W of M") and knows
  the draw across frames without its slot (slots are per frame). `tag_machine` gives no machine for the mark.
- **Native** (`app/app_objects.c`): three site rows in fn_1_FF038 call the rule `object_slot`
  (sim_rules_picture.c) before an entry's streak (part 0) and before a rock's model (part 1), `mark_end` after
  each; the smoke puffs stay outside. The rule's hook hands out slots per true frame in draw order, tells the
  mark, and keeps the entry's drawn pose in host memory. At the request (app_core.cpp `Redraw`, the next frame's
  draw-half start: the next step has run) each slot's entry is read again: where its place is the drawn one plus
  its velocity, its own move in the world at the picture's share (the place alone for the streak, the whole pose
  for the model: place and scale straight, the angles the short way), never past the next true pose; an entry
  that began again, or two steps on, gets no move. `Redraw` puts it between the camera's correction and the true
  view: C = camera x V x W x V^-1. With all 128 slots taken a draw keeps the mark around it and its old class.
  Nothing of the race's memory is written. `APP_OBJECT_SLOTS=0` (a test): none. The run's end line:
  "app: object slots: N asked for by the draws, R refused, ...".
- **Numbers** (the demo race on course 32, paced 240, every frame checked, 1367 frames, Aurora with the motion
  blur's commits under it): 47.6 draws a frame under a slot; of 21,684 checked 92 moved otherwise; the world's 264 of
  94,204 (before: about 6000 in 750 frames). 46,648 slots asked for, none refused; 46,320 slot reads moved by their
  own step, 366 were left to the camera. With 64 slots, the first build, 2188 of the same 46,648 were refused (4.7%)
  and the world's number was 340: hence 128.
- **Open** then: the generic stage objects (done since: the next section). What the world's 264 still were: mostly
  the course's own animated placements (28 of 85,972 once they had slots; the smoke puffs are left to the camera on
  purpose).
- **Viewers**: the meteors are not the same for two viewers of one race and never were: their step places them from
  the viewer's camera and draws from the effects' generator, which the drawing and every rollback advance too
  (port/facts/rollback-state.tsv `partial-guard-effects-generator` has the proof run). No step of the race reads them.

## One path for everything that moves by itself (native/objslots, 2026-11-17)

Object slots began as Meteor Stream's own reader. The owner: every self-moving stage object goes through them, the
meteors on the same general system. What moved by itself and stepped at 60 inside a 240 picture, measured first
(`APP_OBJECT_LOG`, below, joined to the check's per-draw lines by each draw's place in the view; paced runs with
`--demo-grid`: the intro, the countdown and the race's start):

| Course | What moves | Moving a frame | The check |
|---|---|---|---|
| 14 | animated placements of the course loop (placement 307: one model of 68 mesh draws, 8.2 units a frame; 306; some 20 small ones in the intro's shots) | 7.0 placements (25 in the intro) | 33 to 68 draws a frame 8 to 9.5 px off a 14 px move |
| 1 | the same kind (placement 415, 40 mesh draws) | 5.9 | 4.9 px |
| 27 | the same kind, slow (0.3 units a frame) | 1.1 | under its limit |
| 11 | the same kind (1.2 units a frame) | 1.5 | 4.2 px, one draw |
| 16 | the same kind, the most (up to 57 units a frame) | 18.8 | under its limit where the camera was |
| all | the countdown's starter: four turning pieces in two passes, and the whole starter leaving after GO | 8 pieces; 15 draws a frame for 30 frames after GO | 24 to 36 px off a 48 px move |

All of one case: state the game advances before the frame's drawing (the placements' place, angles and scale by
BackGroundCalc fn_1_9A5CC -> fn_1_9AF80 from their animation keys; the starter by its step fn_1_1049E0 and the
executable's pass count), drawn from that state alone (fn_1_9BBE4: the matrix at +0x3C, or T Rz Ry Rx S; StarterDisp
fn_1_1050D0: T Ry M [the second pass's scale] Rx).

- **The path** (`app/app_objects.c`, its header): `KINDS`, one row a kind: a reader that gives the pose as the product
  of terms the draw composes, and the kind's properties (`always`, `place_only`, `velocity`). Things are kept by
  address and part from frame to frame, in host memory (16384 places). A thing gets a slot at its draw when it moves:
  at once for an `always` kind, else from the frame after its pose changed (so a course's hundred standing
  placements take none). At the request its pose is read again and blended term by term. A move is the thing's own
  when its place is the drawn one plus its record's velocity (a kind with one), else when in line with the move
  before (at most twice it and a unit: runahead.cpp's rule for the camera's flights): a loop's wrap or an entry begun
  again gets the camera's correction alone.
- **The meteors** are two rows of the table (streak: `always`, `place_only`, velocity +0x20; rock: `always`, velocity
  +0x20, T S Ry Rx) with their three site rows as they were; their own reader is gone. That they differ between two
  viewers needs nothing: a slot reads this viewer's memory.
- **Rows**: two in fn_1_9BBE4 (after a placement's culling, kind 2 from its record or 3 at a matrix the caller gave;
  `mark_end` before the state's restore), eight in fn_1_1050D0 (each model's draw: kind 4, the pass and the piece in the
  word above). The loop's deferred meshes keep the slot's mark (mark_queued).
- **Not covered**: placements evaluated at their draw, per viewer by the game's own design (flag 0x40000 or a list at
  +0x38; courses 14 and 27 have 0.35 to 0.54 such draws a frame, 1.2 to 1.5 units a frame some 2400 units away: under
  a pixel); placements drawn at a matrix their caller gave (bg_for's physics objects, bg_aur's parts: kind 3 has no
  reader, the log counts them; none on the courses measured); the bob of flag 0x100000 (0.0245 units a frame; 84 such
  placements on course 11 would each take a slot every frame); a skinned placement's bones; texture scrolls.
- **The measuring tool**: `APP_OBJECT_LOG=1` prints at the run's end, by kind and sort, the draws a frame, how many
  moved by themselves (the draw's matrix in the world from the game's own two, mtxA and mtxB, against the frame
  before's: whatever the kind can read) and how many had a slot; `=2` each such draw with its place in the view.
- **Numbers** (paced 240, every frame checked, 1500 frames; before = `APP_OBJECT_SLOTS=0`):
  | Course | The world's draws moved otherwise, before | after | The slots' draws moved otherwise | Slots asked, refused, the most in a frame |
  |---|---|---|---|---|
  | 14 | 3568 of 1,163,094 (1168 frames) | 178 of 823,466 (986 frames) | 43 of 44,514 | 13,705, 0, 24 |
  | 1 | 3129 of 397,090 (934 frames) | 34 of 97,714 (260 frames: a loaded PC) | 0 of 5893 | 13,452, 0, 19 |
  | 32 (the race alone, as the meteors' run) | 264 of 94,204 (the meteors' landing) | 28 of 85,972 (1370 frames) | 95 of 29,897 (then: 92 of 21,684) | 57,209, 0, 109 |

  The host's 0 and fatal 0 in every run. What is left of the world's on 14 and 1 is mostly the frames at the intro's
  cuts (a frame with no pictures between counted against the frame before's last picture). Courses 27, 11 and 16: the
  same pairs are in the landing's report (their moves are under the check's limit: slots asked and refused are the
  measure there).
- **Slots**: course 32 took 109 of the 128 in one frame of its race once its placements had slots too, and 115 with
  the starter in the countdown (0 refused). So the count is the library's own: Aurora aurora/objslots holds 255 (all
  the mark's byte can name) and says so (`aurora_present_redraw_object_slots`); the program asks
  (`gfx_object_slots`, 128 for a library without the call) and hands out no slot past it. Checked both ways on
  course 32: "all 128 in use" with the library before, "all 255 in use; 115 the most in a frame" with the new one.
- **Seen, not this work's**: course-marked draws at a machine's place in the countdown are classed as that machine's
  (4 to 9 a frame, 3 to 16 px off): Aurora's classify, queued with the coordinator.

## Every phase of a race at the full rate (native/hfrall, 2026-11-17)

Owner: "the whole game elsewhere should run at 240 now" (the course intro ran at 60). Where the game was still shown at
60, all of it in the core's run-ahead (`port/core/src/runahead.cpp`; native adds no gate of its own for a shown race):

- the course intro (phase 0x27), the finish's tail and the results (0x2A) of a race of ours, and every phase but 0x29 of a
  plain game: `InTheRace` / `InThePlainRace` took phases 0x28 and 0x29 of a running race only, an old caution from the
  step ahead (which needs the race's undo log; native has no step ahead, its pictures write nothing);
- under it the real cause: a pass was "the race's next step" (`Begin`: step == last + 1; at the drawing 1 to 30 steps
  run), and those frames run no step.

The frame pass (`CourseFrame`, `Run::pass_frames`, `DrawnNow`): every drawing's take of the machines and the camera is
kept, and the tick after it holds a pass when its own take is that one bit for bit; the request then goes from the
tick's take to the drawing's as a race frame's does. Nothing of the game's runs again or is written. A frame in which
nothing taken moved gets none; a change of phase, a scrubber's jump or a step back between the tick and the drawing
gets none. `AURORA_RUNAHEAD_FRAMES=0` is the way before.

The intro's camera is the TV camera (mode 9) with shot kind 5 following no machine (0xFFFF): its flights move 0.1 to
9.3 units a frame on course 14 (seven shots) and 8.0 at most on course 36, and a cut between two shots is a jump of 814
to 2094 units with no change of kind or state. `Judge`'s margin (10 units for a camera that follows nothing) held on
both courses by a hair, so a camera that follows no machine now also passes a move in line with the frame before's (at
most twice it and a unit: `FLIGHT_SHARE`, `FLIGHT_MARGIN`); a jump stays a cut. The results' camera is mode 9 following
the racer (state 2): `Judge` as in the race.

Measured (wincheck --paced, a replay from its launch file, RTX 4090, 240 Hz; the run-ahead's new end line "frames with
pictures between of the frames ticked, by the game's phase"):

| run | 0x27 intro | 0x28 countdown | 0x29 race | 0x2A results |
|---|---|---|---|---|
| m283 (course 36), before (`AURORA_RUNAHEAD_FRAMES=0`) | 0/355 | 362/362 | 3320/3327 (5 cuts) | 0/188 |
| m283, after | 349/355 (1 cut) | 362/362 | 3320/3327 (5 cuts) | 187/188 |
| m102 (course 14), after, to frame 1500 | 832/844 (7 cuts: its shots) | 362/362 | 186/186 | |

The redraw check on every frame, m283 whole, paced: before, 4857 draws moved otherwise (0
the host's) in 1245 of 3574 checked frames, the worst 477.4 px (the race's: a camera cut); after, 5212 (0 the host's) in
1284 of 4191 frames, the worst 477.4 px, catch-ups 0, the longest drought 6 frames. By phase (the same run with
the check's per-draw lines, whose text costs Aurora's thread catch-ups: a breakdown, not a pacing measure): the intro 0
draws, the results 10 draws in 5 frames (14.3 px at most), the countdown 34 in 3 frames; the rest the race's, as before.
Course 14's intro: 1531 world draws in 45 of ~820 frames; 72 of them over 20 px in the 6 frames of its shots' cuts (a
frame with no pictures, counted against the frame before's), the rest about 40 course draws a frame that move by
themselves in the world (8 to 14 px off real moves of 15 to 24 px): the known kind (object slots), now seen in the intro
too, stepping at 60 there as in a race.

Left at 60, each a real limit or kept on purpose: a paused picture (nothing of it moves; the menu over it has held
pictures), a replay's play position moved otherwise than by the next step and a practice's rewind (memory brought from
a key or the log), two views in one picture (split screen, camera modes 10 and 6), the debug camera, a 60 Hz screen, the
first frame after a cut. And flat draws in every phase (the game's 2D: the title card, FINISH!, the results pages'
slides, fades; the HUD's values are the step's and stay so): the next work (handbook/gfx.md "Known open").

## Flat parts: the game's own 2D in the pictures between (native/flat240, aurora/flat240, 2026-11-17)

Owner: "the whole game ... should run at 240 now." After the phases (above) what still stepped at 60 inside a 240
picture was the game's flat drawing: a picture between redraws the held true frame, and a flat draw had no class.

Measured first (a measuring Aurora, branch aurora/flatmeasure: `AURORA_TEST_FLAT_MOVES=1` says each true frame's flat
draws that moved against the frame before's, by texture; two replays, paced 240, pixels at 1080 lines a true frame):

| Part | When | Move a frame | How long | What moves it |
|---|---|---|---|---|
| FINISH! (six letters zoom in, then stretch out) | the race's end | median 168 px, up to 1300 | 48 frames | fn_1_15C6C0(count, view) |
| The place stamp (zooms down 20x to 1x) | after FINISH! | 171 to 180 px | 19 frames | the same function |
| The title card (course name, bar, laps) | the intro, 2.3 s | bar up to 35 px, text up to 27 px, 110 to 140 glyphs | 140 frames | fn_1_D0428: an eased x the draw itself advances |
| CHECK (a rival behind) | most of a race | median 14 to 15 px, one draw | ~1000 frames | fn_1_12907C, from the rival's place |
| Results pages | a page appears | 200 to 590 px | 5 to 6 frames | the page's state machine |
| Fades | intro 142 frames, others 30 | 0.7% and 3.3% of brightness | | a counter over a length |
| Lap banners, lap time, gap popup | (a replay hides the HUD: not measured) | from the code: 8 frames out, 15 to 30 in | | u8 counters of the HUD entry (fn_1_15EFEC) |
| The race HUD (speed, energy, timers) | | 0 | | the step's values: never moved |

Decided with the owner: FINISH!, the place stamp, the title card and the banners are moved; CHECK last; the results
pages are dropped (5 to 6 frames) and so are fades (a 0.7 to 3.3% step of brightness is not seen: no alpha correction
in Aurora); the HUD's values stay the step's. Our own flat parts move under 0.3 px a frame (the map's dots): left.

Not done, and why: matching the flat draws of two true frames inside Aurora when the next is in hand. Measured: the
next frame's notes were in hand at picture 1 / 2 / 3 in 0 of 3912, 0 of 3824, 1 of 3528 (m283) and 1 of 2964, 8 of
2936, 4 of 2292 (m102): the presenter ends the held frame's pictures exactly when the next frame's decoding ends.

**The way.** A part's place in the next true frame is not in memory when the pictures are asked (the game computes it
inside that frame's drawing, 1 to 2 ms later), but it is a law of a counter, and the game's own function is that law:

- **The call ahead** (rows in app-sites.tsv, the rules `flat_*` in sim_rules_picture.c). At the part's draw site the
  game's function is called once more, before its own call, with the count one on. While it runs (`flat_capture`, the
  game thread's alone: thread-local, the rollback worker's steps never see it) each packet it queues is kept by the
  host and not queued (fn_1_4F734's row), the sprite grid's six words go to the rules' own copy (fn_1_51564 writes
  them, fn_1_5158C reads them through the same offsets), and a sound's start returns at once (fn_1_A2D84, fn_1_A5244;
  the sound queue's own rule refuses one that got further, before any of its counts). Nothing of the game's is written.
- **The host** (`app/app_flat.c`). The part's own packets are paired with the call ahead's (the next one in order with
  the same picture, cut and flags: a piece that comes in or goes out between the two counts has no pair, the others
  keep theirs). At the queue's draw (fn_1_4FD64's rows) each paired packet goes out under a slot's mark. At the request
  (app_core.cpp `Redraw`) the part's count is read again (its kind's reader): only when it is the one the call ahead
  was made for does each slot get the move from where its packet was drawn to where the game's function put it one
  count on, at each picture's share: T(x, y) S(kx, ky) T(-x0, -y0), taken through the Wide Screen squeeze when the
  packet has it. A count that is anything else (the part ended, a step stood, a jump): no move.
- **A slanted picture** (FINISH!'s letters: the vertex callback fn_1_15C5A4 moves the two top vertices across by a
  fixed amount after the placement): the scale must not grow the slant, so its share is taken back by y (one shear
  term). Without it the top edge was 4.7 px off in the letters' bounce and 60 px in the stretch out. A packet with any
  other callback than the two known, a turned one or a perspective one is left as drawn ("for their shape").
- **Aurora** (aurora/flat240): the mark `AURORA_TAG_FLAT` (10, bits 0-7 slot + 1), `aurora_present_redraw_flat` (64
  slots, a 4x4 a slot a picture, P' = P * C in the space the 2D's vertices are sent in), `AURORA_FEATURE_FLAT_SLOTS`
  (524288). Beside the object slots, whose code it does not touch (an object slot is a world move put between the
  camera's correction and the view; a flat part's is used as it is). A change of mark to or from a flat slot starts
  a new uniform. The check reads them (`check_flat`: vertex by vertex, the same draw of the next true frame being the
  nearest flat-marked one with its texture and vertex count); end line "redraw flat parts".
- **Kinds** (`flat_ahead`'s part): 0 FINISH! and the place stamp, fn_1_15C6C0(count, view) from fn_1_15DFD4; the count
  is the view's finish countdown, in a race of ours the local racer's (the follow rule's FINISH_COUNT, written at
  every step boundary). A new part: a row calling its function a count on (a function that takes the count by value,
  or its state through a pointer the host can copy), a reader of its count, and a run of the test below.

- **A shift part** (kind 1, the title card, native/flat240b). The card's bar and its course name slide in on an x the
  draw itself eases (`d = (target - x) * rate; x += d`, fn_1_CFB28 for the bar's .data 0x3D554 and fn_1_D0428 for the
  name's 0x3D558), so its function cannot be called ahead (it would advance the value, and the name's text sets the
  game's shared text settings). It need not be: the next true frame's x is the same expression applied once more to
  the x just stored. Rows say that beside the game's own lines (a value, nothing written): fn_1_CFB28's for the bar,
  fn_1_D0428's `flat_tell` for the name, read back in fn_1_CFCA4 (`flat_told`) where the name is placed from its
  argument: the three outline passes at `(s32)x` (whole pixels: their move is the difference of the two truncations),
  the text at x itself. `flat_shift(piece, dx, dy)` opens a span; every packet queued until `flat_end` is the piece's
  (a run of the queue) and goes out under ONE slot, moved by the share of (dx, dy), across by its 0.75 under the Wide
  Screen squeeze. Any flat packet may be in a span whatever its callback (a move alone; the title's callbacks set
  texture matrices from the texture's own coordinates). At the request the count must be the next (the intro's
  countdown, .bss 0x26C28, one less a step) and the eased value's bits the ones the draw left. The laps and the record
  line of the card stand.

- **The lap banners** (kinds 2 and 3, fn_1_15EFEC, native/flat240b). The HUD entry of a view (.bss 0x8FDA8 + 0x34 a
  view) holds u8 counts that tasks of the step count down (fn_1_15E1E8, fn_1_15E220; 255 is "just started", set to 120
  by the draw). Two parts move, each by its own count:
  - kind 2, FINAL LAP's four pieces that fly in from 350 px out over 10 counts (fn_1_15E7F4(entry, view), byte 2: 35
    px of 640 a frame): the function reads its count through the entry pointer, so its call ahead gets the rules' own
    copy of the entry with the count one on (`flat_copy`; 255 now is 119 a step later). The copy can only be a call's
    ARGUMENT: a pointer the function keeps in a struct of its own is a game address (fn_1_15EFEC's `player.p` could
    not hold it).
  - kind 3, the banner after the first lap (picture 0x940B, byte 1: squeezed out over its last 8 counts), placed by
    fn_1_15EFEC's own lines: no function to call. A loop row runs those lines twice, the first pass under
    `flat_ahead` with the count read one on (`- flat_pass`), the second as ever. The lines write the function's
    locals alone (the 255 -> 120 store is before them).
  The time-extension banner (picture 0x9431, byte 0xA, started by fn_1_15E764 in races with a time limit: folds over 30
  counts, squeezed out over the last 8) is the same form of lines and the same three rows would do (flat_ahead around
  ` loc_60 = lbl_1_rodata_26F8;` to its fn_1_4F734, `v11 = player.p->unk_A - flat_pass`). No rows: no race of ours
  shows it, so its pass ahead cannot be proven by a run yet.
  In an online race the counts are sometimes not one less a frame later (a frame held, or the count one or two UP
  again: seen 4 times in one 120-count banner): the request then leaves the part where it was drawn, and the check
  says such a draw "moved otherwise" when the jump is large (1 in a race).
  Not moved: the lap time (byte 3) and the gap popup (fn_1_15EC40, byte 9). Both are text squeezed in and out across
  over 15 counts, and text cannot be called ahead: every text call sets the game's shared text settings (.bss 0x4B9CC,
  written by 39 functions) and the text's cursor. Their glyphs do pass the queue, so a span that scales about the
  text's anchor (as flat_shift moves) could carry them, with the squeeze of the count one on taken from the function's
  own three-way lines by a loop row; not built (an edge moves under 5 px a frame).
- **The CHECK marker** (fn_1_12907C) is not a law of a count: its x is the rival's place seen through the view's
  camera (mtxB and the projection words .bss 0x6F608, both left by the view's own drawing), its turn an angle of the
  same. The next true frame's needs the next step's machines AND that frame's camera set-up, which the game makes
  inside that frame's drawing: at the request the camera in mtxB is still the frame before's. It also writes the
  matrix scratch of the locked cache. Calling it at the request would need the game's camera set-up run first, on a
  scratch of the host's (`sim_lc_from`); a turned packet also needs the slot's move to carry a turn. Not built.

**Tests** (permanent switches): `APP_TEST_FLAT_AHEAD=1` takes main memory, the data window and the locked cache before
every call ahead and compares them after it (end line "N calls ahead checked, B bytes of game memory changed"; the
first 16 changed addresses are said); `APP_TEST_FLAT_LOG=1` says each part call's packets, the call ahead's and its
own (`flatlog A|N frame count n picture x y sx sy flags`); `APP_FLAT_PARTS=0` the way before. The end line "app: flat
parts:" has the calls ahead, the packets and sounds kept back, the sounds that reached the sound queue (must be 0),
the slots, and of the slots a request read how many moved and how many were left.

**Numbers** (m283 whole from its launch file, RTX 4090, 240 Hz): 480 calls ahead, 1612 packets kept back, 1 sound
kept back (the place's voice at count start - 5) and 0 at the sound queue; 0 bytes of game memory changed in 480
checked calls (lockstep); paced with every frame checked: 1589 slots, all moved by their count, Aurora's check of them
0 moved otherwise of 1581 (8 not found: a part's last frame), catch-ups 0.
With the title card (the same replay): 990 shift spans (3 a frame for 330 frames: the bar, 135 outline glyphs, 9
letters), 47850 packets under 990 slots, all moved; Aurora's check of the flat slots 0 moved otherwise of 46676 (153
not found: a part's last frame), the worst 0.0 px. The bar's first moves are 15 px of 640 a frame, the name's 12.
With the lap banners (a HUD-on race: 3 laps on a local server with 9 bots, the seat on the autopilot, paced,
every frame checked, the memory compare on): 762 calls ahead (FINISH!, the place, 171 of FINAL LAP's pieces, 141 of the
lap-1 banner), 0 bytes of game memory changed in 762 checked calls, 1 sound kept back and 0 at the sound queue; of the
slots a request read 2285 moved and 13 were left (the count not the next); Aurora's check of the flat slots 0 moved
otherwise of 23099 (159 not found). A replay hides the game's HUD: such a race is the only run that shows these parts.

## Where it stands (2026-11-13, b51)

- Steps 700 to 1086 of the f2 race (nsim-a1-1) draw natively with no stub reached: 387 frames, ~265k draws.
  Step 1087: Face's draw loads a file (fn_1_566A0 -> DVDChangeDir): needs stage 3a's disc layer.
- Frame 700, native vs recomp through the same Aurora: equal 24.99%, within 2/255 30.11%, over 16/255 57.35%,
  mean 47.45, PSNR 12.1 dB -> DIFFERS.
- The top difference: the course, the sky and the machine bodies are missing natively. The recomp's frame has 443
  display-list calls, the native one 34; the native run leaves out ~411 scenery calls (models 0x806BAA20 to
  0x8112A9C0, BP E3 and per-object TEV colours E0/E1). The effects, the course lines, the CHECK sign, the place
  badge's parts draw. Without the scenery the copy clear colour shows (yellow in later frames). Cause not found
  yet; leads: the draw tasks queue the models and DrawOrdSys (fn_1_545B8) emits them; the 13 units that do not
  compile include bg_lig fn_1_D6C10/D744C (Lightning's scenery) and burner fn_1_9AABC, though no stub of theirs
  was reached.
