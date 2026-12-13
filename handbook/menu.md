# Menu: the native program's interface (port/native/menu)

Current truth for agents, as of native/dev fdd3e990 (2026-11-16). Edit in place; never append a diary.
The dated history is [port/native/menu/README.md](../port/native/menu/README.md) (sections named below in quotes)
and [GARAGE.md](../port/native/menu/GARAGE.md). Read the house rules in [README.md](README.md) first.

## What it is

- The whole interface of the native program: the title view, the main page and its pages, the Garage, Options,
  Replays, Practice, Online and the lobby, the chat box, the pause menu, and what is drawn over a race.
- It is drawn over an always-running demo race, into the game's own picture, with the decomp's own GX library
  (gfx's view and overlay hooks). The race underneath steps on.
- Direction D is the look. The spec is the header of `Launcher.App/Theme/Theme.axaml` in the launcher repo.
- Our data lives in host memory (see "Memory"). Game code is never written here: the game's own functions draw its
  models, emblems, garage scene and title art.

## The frame (who calls what)

The program side is [app_menu.c](../port/native/app/app_menu.c).

1. `app_menu_start` fills the menu's hook pointers, calls `menu_init`, then sets
   `gfx_set_view_hook(menu_view, 0)` and `gfx_set_overlay_hook(menu_overlay, 0)`.
2. `app_menu_frame`, each frame: replays' frame, `menu_tune_frame`, `menu_input(held)`, the race/practice/lobby/exit
   asks, then `menu_update(dt)`. `dt` is one field (1/60 s under a script, 1001/60000 s off the clock), else the
   host clock. So two lockstep runs give equal pictures.
3. While the game draws: `menu_view(BEFORE)` writes the menu's camera into viewport 0's camera record; the race HUD
   is hidden under the pages by the HUD's one answer (`app_hud.c`, asked every shown frame; never the game's HUD byte
   G+0x10, which the step reads). The
   game's own `fn_1_5948` builds the view from it. `menu_view(after=0)` adds the lens shift.
4. `menu_overlay` ([menu.c](../port/native/menu/menu.c)) draws last: the race stays sharp; the words' dark backing
   is a mask pass (`menu_gx_halo_begin`/`_end`, the words drawn once as mask) then the real pass (`draw_menu`). The
   mask pass puts the whole race picture aside (`KEY_SHARP`) and lays it back texel for render pixel, nearest
   (`plain_from` of a whole copy: `rect_quad` where it copies 1:1, as every rectangle below), so the round trip
   changes no pixel (SDR, 2560x1440: 0 of 3686400 differ; laid back filtered it was 34%, a tenth-pixel shift). Any
   whole-picture round trip must stay exact (under HDR the old HUD limit, deleted by render1-vk94, took a changed pixel as
   drawn over and held the range above white back there, in blotches: the owner's "bunching" round the booster). Then
   view-fixed parts (`MENU_MARK(0)`), "Preparing graphics", the HUD extras, test pages, the F1 panel.
   `menu_gx_end` restores the game's GX state and invalidates its GX cache, and the camera record is put back.
5. With the menu off (a race, a replay, driving): `menu_overlay` draws only the race overlays (course map, pause
   menu, replay bar, frame rate, input display).

High refresh: pictures between two true pictures are drawn by the core's run-ahead. The menu answers them as
functions of picture time: `menu_view_at` (camera) and `menu_host_at` (host matrices per draw kind, tagged with
`gfx_draw_mark(MENU_MARK(kind))`, `MENU_HOST_KINDS` 8) in [menu.h](../port/native/menu/menu.h);
`app_menu_view_between`, `app_menu_host_held` in app_menu.c; the core calls `runahead::SetHostCamera`. A draw's mark
is told only by the call that loads its matrix: `menu_gx_load_in(frame, m)` (the pages' frame: menu.c `load`),
`menu_gx_load_mtx` and `menu_gx_2d` (no frame, as drawn), the Garage's `frame_room` / `frame_turning`
(menu_garage.c) and, for the game's backdrop, `backdrop_band` (the function's parts told through the `host_band`
site rows: its planes no frame, its bands the two scroll kinds). Never write a free-standing `gfx_draw_mark` in a page; a thing held before the
camera is loaded as its place before the camera (menu.c `s_held`). Aurora's redraw check counts any draw a picture
between moved otherwise than the next true picture had it (gfx.md "The check"). Details:
README "High refresh: every picture on its path"; the graphics side is [gfx.md](gfx.md).

## Pages and routing

- Pages are one enum in menu.c: `PAGE_MAIN, SOLO, GARAGE, PARTS, RACE, AFTER, OPTIONS, TITLE, DRIVE, ONLINE,
  QUICK, LOBBY, PRACTICE, REPLAYS, CUSTOM, CREATE, MODS, BALANCE, TIMEATTACK`. The main page's rows are named (`ROW_SOLO` .. `ROW_EXIT`);
  a script or test that walks to a row counts DOWN presses (seam-check.sh): a new row moves them. `s_pages[]` holds each 3D page's words, anchor and camera numbers.
- One state struct `M` in menu.c: `page`, a change under way (`tr_on`, `tr_from`, `tr_to`), a pending change
  (`pending_to`, `pending_at`), hover per page, the clock `now`.
- The camera is the only thing that moves between 3D pages (an orbit round the followed machine). Title and DRIVE
  use the game's own camera (TV camera, chase camera): `title_shown`, `drive_side` in menu.c.
- Flat pages (Options, Practice, Replays, Custom lobbies, the Garage's rooms) draw in the picture's 1080ths and
  own their input. menu.c opens and leaves them: `opt_draw`, `prk_draw`, `mcl_draw`, `gui_draw` from
  `draw_menu`.
- Routing is hand-written if-chains on `M.page` in `menu_update` (clicks), `draw_menu` and the pointer path. Modal
  pieces take input first, while they are open (closed, their ids are a page's again): the yes/no question
  (`mcf_asking` + `mcf_owns`, [menu_confirm.c](../port/native/menu/menu_confirm.c)), the course picker piece
  (`mpk_open_now` + `mpk_owns`, [menu_picker.c](../port/native/menu/menu_picker.c)). No input is taken while a
  change is under way.
- Pointer: `menu_pointer_at`, `menu_hover`, `menu_click` in menu.c. Hit regions are ids in EFB pixels
  (`menu_gx_hit*`); 3D rows are `HIT_ROW(pg, i)` = 0x100 + pg*8 + i. Flat pages use their own id ranges, listed in
  menu/README.md "Pointer item ranges" (a new piece takes a free one).
- Music per view is chosen in one place: `menu_music` in menu.c (Piconet TV, no page: its own bag, handbook/app.md
  "Piconet TV"). The engine is app's
  [app_music.c](../port/native/app/app_music.c); the catalogue is [menu_music.c](../port/native/menu/menu_music.c).
  A demo race's set-up starts the course's music unless the engine has given it the player's track first
  (`sim_demo_music_pick`): the engine takes a turn before every demo set-up (`app_music_demo_setup`, from
  app_direct.c's title request), not only in the menu's frames. A change of source never restarts the track heard
  when the new source plays that same track now (`source_set`: the host keeps it under each course's own until the
  shown race's own music changes, or takes the game's over where its player is). Under each course's own a demo
  course switch is the host's too (`carry_ask`): the game's track is taken over once the next race is set up behind,
  then at the cut carried on when the new course's own music is the same track, else crossfaded into the game's over
  `OWN_CROSS_S` (also the final lap's switch under a carried track). `APP_MUSIC_LOG=1` says each music player's start
  and, once a second, where the heard track is (a jump, a stall); `APP_MUSIC_TEST_DEMO=F=CHOICE,...` sets the demo's
  music at program frame F, `APP_MUSIC_TEST_COURSE=N:CHOICE,...` courses' music (menu/README.md "Course music").
- The demo course switch behind the menu: `menu_course_switch_start`/`_cut`/`_cancel` in menu.c. With the scene load
  on it is a world change (app_sceneload.c `app_world_change`, APP_WORLD_MENU: the D-pad's, the picker's, a lobby's
  course; and the demo's own switch once its race has run `app_demo_frames`, the title's 11040 steps, about 3 min 4 s,
  with nobody pressing: app_step.c), the lobby's page too. Not under the Garage's room (menu.c `menu_room_shown`, its way in and out too): the
  room is drawn before the post point, where the scene load acts on everything drawn, so the room, stand and machine
  were unbuilt to the void and built back as the course (a player: "it acts like it's generating a track", emb-2
  2026-12-01). The switch waits, its race ready behind, and plays on the page the player goes back to; one begun
  before its cut is let go, one past its cut ends at once (`demo_test`). Test: test_garage.py
  `test_course_switch_waits_for_the_room`; the demo's own switch, a player left in the Garage (0.7.3: "the view goes
  through the scene load"): test_garage_idle.py.
- The D-pad's course (owner 2026-11-19): on the main page (rows focused) and in the drive at rest, a pad's D-pad Left
  and Right (menu.h `MENU_BTN_DLEFT`/`DRIGHT`, set beside `MENU_BTN_LEFT`/`RIGHT` by app_input.c for a pad's D-pad
  only, never the stick, the keys or the keyboard port's mapped D-pad) step Course & Music's course (menu_picker.c
  `mpk_course_step`, its list and order, wrapping, Shuffle left out) and choose it as its card does
  (`mpk_course_choose`: settings.json "demoCourse", the same switch). menu.c section "The D-pad's course": `dc_*`; no
  overlapping switches (`dc_busy`: `drive_later` or app_races.c `app_races_letting_go`); the D-pad browses: a pick is
  the pending course only, switched to once the D-pad has rested `DC_SETTLE_S` (0.4 s) with none under way, so a burst
  or a hold gives one switch, to the last; a pick back to the course loading (or shown) drops the pending one; the name
  at the bottom's middle (`draw_course_picked`); the hint "D-pad Course" (`HINT_COURSE`, a click steps, right-click
  back; not with the keyboard's glyphs). Under the drive the switch is the live one (the game's chase camera as
  drawn), app_step.c lets the player's ask cut once the drive is seated, the drive's rewind is dropped at the ask and
  begins afresh on the new race, START is kept until the switch is done. With the scene load on it is a drive's load
  (menu.c "Driving through a load"): the AI drives through it; the camera moves at once to the new race's chase camera
  at its start (read from the race behind), there by the build's start, then eases into the game's own by the whole. Keys: none. In the drive only, when the
  game's own controller setup gives the D-pad's Left/Right a job (app_step.c `app_drive_dpad_game`, read from the
  game's setup data and tables), the D-pad stays the game's: no course, and no "Course" in the drive's hint.
- The drive's controls are a race's: the port's racing layout (app_pad.c) and the game's own controller options of the
  saved game (button settings, stick calibration, dead zones: core.h `DriveControllerOptions`, written from X on); the
  drive's START and D-pad course read the racing layout too (`app_pad_racing`). Before 0.7.34 the drive had the game's
  default options (the demo is no race of the core's). Test: `driver/tests/bugs/test_drive_game_controls.py`.
- The drive's rewind, save and load (menu/README.md "Rewinding the drive", "Rewinding with the C-stick", "Save states in
  the drive"): a practice of the core's own over the demo (practice_session.cpp Drive*, hooked in app_step.c
  `drive_rewind`), its reach 2 minutes (`practice::DRIVE_REACH`, 7200 steps; Practice and Solo keep 5,
  `practice::WINDOW`). The C-stick is the drive's and every practice's (`practice::HoldToRewind`): across the rewind,
  up saves, down loads (Practice's D-pad right and left, which stay in Practice; the drive's D-pad is the course's). One
  save; it goes with the rewind (START, the D-pad's course switch) and out of the reach. app_pad.c gives the game a
  centred C-stick meanwhile (`app_drive_takes_c_stick`). Drawn by menu_pause.c `mpz_draw_drive`: at rest the hint row
  "C-Stick ◀ Rewind", "▲ Save", "▼ Load" (Load at 40% with no save; Save's word in the save's gold for 0.8 s at a new
  save), the same two beside "A Resume" and "L R Frame" while the picture stands, and the save's gold mark on the
  timeline (also the pause menu's, from the save as it is now: `app_core_practice_view.save`).

## Drawing: menu_gx

[menu_gx.h](../port/native/menu/menu_gx.h), [menu_gx.c](../port/native/menu/menu_gx.c). README "The draw layer".

- Everything goes through the SDK's GX functions (shadow state kept); nothing writes registers by hand.
- Spaces: 3D (`menu_gx_load_projection` + `menu_gx_load_mtx`, the menu's camera) or 2D (`menu_gx_2d`, EFB pixels).
  Clips, tiles and hit regions are in EFB pixels.
- Primitives: rects, rounded rects, lines, outlines, the colour wheel (`menu_gx_hue_*`), triangle lists, clipping,
  3D tiles (`menu_gx_tile_begin`/`_end`: the game's own model draws into a tile), hit regions, ImGui draw data
  (`menu_gx_ui`).
- Copies: keep/lay of picture parts (`menu_gx_tile_keep`, `menu_gx_keep_rect`/`menu_gx_lay_kept`,
  `menu_gx_rect_aside`/`_back`, `menu_gx_edge_*` for outlines). They are EFB copies named by host keys
  (`gfx_host_copy_key`), not render targets.
- Images: `menu_gx_image_new/_write/_copy/_guest/_tpl/_free`. Host images (RGBA8, RGB5A3, ALPHA8, TILED) keep their
  texels in host memory; Aurora reads them by host address with a version per write (`gfx_host_texture`). Guest and
  tpl images sample the game's own texture data in place.
- The image service (menu_gx.h): one pool of 1024 slots, each image counted to an owner (`menu_gx_image_owner`
  around the making: art, thumbnails, emblems, imports, venues, title, other). Caches (art 256, emblems 192) have
  an evict; a full pool asks the largest; never an image drawn in this drawing (`menu_gx_drawing`). Failures are
  remembered until a slot comes back (`menu_gx_image_frees`). Counts in the health line ("menu: images: ...",
  `APP_MENU_IMAGES_LOG=1`); `MENU_GX_IMAGES=N` shrinks the pool for a test. menu/README.md "The image service".
- Windows ABI: the program's C is SysV (tools/winabi.py). A plain Windows C++ unit calls menu_gx through
  `MENU_GX_API` (sysv_abi). See [app.md](app.md).

## Text, fonts and pictures

- Fonts: [menu_font.c](../port/native/menu/menu_font.c) bakes Saira Condensed ExtraBold (display) and Saira Semi
  Condensed SemiBold (UI) as signed distance fields into one I8 atlas, 1024 wide, with stb_truetype. The files come
  from `menu_config.font_dir`. `menu_gx_init` copies the atlas into host memory (`host_take`); the baked linear copy
  is freed after.
- Text layout: two layouters exist. `mui_text*`/`mui_wrap` in [menu_ui.c](../port/native/menu/menu_ui.c), and the
  flat pages' `m2_tx` in [menu_garage_ui.c](../port/native/menu/menu_garage_ui.c) (96 glyphs a call; longer text is
  cut at spaces into pieces). Words in a turned plane: `mui_plane_text`.
- Pictures carried by the program: [menu_art.c](../port/native/menu/menu_art.c). `tools/mkart.py` makes
  `menu_art_data.c` from `menu/art` at build time (m-overlay skin, MIT; Kenney prompts, CC0; controller shapes).
  `menu_art_image` resamples a picture to a ladder size (eight steps an octave) at or above the drawn size and keeps
  it in the image service's art cache (256, 64 MB, least recently drawn given back).
- Button glyphs: [menu_glyph.c](../port/native/menu/menu_glyph.c). The program names a picture per action
  (`menu_glyph_look_of`, filled by app_input.c); drawn through `menu_art_image`; a key without a picture is its name
  in a white key.
- Input display: [menu_inputs.c](../port/native/menu/menu_inputs.c), m-overlay's default skin drawn from the pad as
  the game reads it (a port of the launcher's PadOverlay).
- The game's own title art from the disc: [menu_titleart.c](../port/native/menu/menu_titleart.c).

## Memory

- Host memory (ours): font atlas, every host image's texels, copy keys (with an Aurora that has host copies), the
  course cards' display lists, the tuning panel's font. `host_take`/`host_give` in
  [menu_pres.c](../port/native/menu/menu_pres.c).
- Presentation memory: `SIM_ARENA_PRES`, 38 MiB at 0x81A00000 (sim_arena.h), outside every game heap, shared by all
  arenas, never read by the step. `pres_take` holds the 0x200-byte GX objects block, the Garage's scratch, swap stack
  and stand trail, progress's record. Zones (menu, Garage, a lease per race slot) take what the game's own loaders
  allocate while `pres_enter`/`pres_leave` point the game's allocator at the zone.
- Still guest by design: data the game's code reads or writes (Garage models and stand, emblem shells and work areas,
  title module, progress's file). README "The menu's drawing data in program memory".
- A given-back block is free once Aurora has decoded the frames that may read it: its fence (gfx.h `gfx_fence`,
  `gfx_fence_passed`) in `pres_tick`/`host_tick`. The Garage's stand sets, grid and loans the same (`stand_tick`, the
  grid's drop, `loans_frame`), with no give-up caps.
- Guest addresses kept across frames are handles with owners: [menu_inst.c](../port/native/menu/menu_inst.c)
  (`inst_*`). A handle used in the wrong instance is refused with a log line (`APP_INST_STRICT=1` stops the program).
  app/README-instances.md "Handles with owners".
- `MENU_MEM_LOG=1` logs zones, pres blocks and host memory every 600 menu frames.
- The Garage zone is never made anew while the Garage's instance lives, so every load into it must give back all it
  made: CHOOSE's give-back runs fn_1_7F658 on each of its 41 objects before fn_10_95A0's steps, and a live swap's loan
  keeps its own archive number across `loan_end`'s copy (the race's copy names -1 there). Before 0.7.1 each lobby race
  lost ~330 KiB of it and a long session crashed at a machine choice (2026-11-30).
- A load into the Garage zone (the stand, CHOOSE, a swap) starts only when the zone's LARGEST free block holds it
  (`room_short`, `pres_zone_largest`; MACHINE_ROOM / SWAP_ROOM 1 MiB, GRID_ROOM 5.5 MiB): the game's loader writes
  through a failed allocation. Short: not started, logged once (`garage: ... not loaded: ...`), the stand empty or
  CHOOSE's cells empty as before a load; a machine can still be chosen.

## The Garage

History: [GARAGE.md](../port/native/menu/GARAGE.md). Engine [menu_garage.c](../port/native/menu/menu_garage.c)
(`garage_*` in [menu_garage.h](../port/native/menu/menu_garage.h)); rooms in menu_garage_ui.c (`gui_*`).

- The scene is the game's garage (customize.rel's `fn_3_20B3C`) done with main.rel's own functions, drawn in our
  layer while the race steps on. It loads in the Garage's own instance (`app_garage_boot/_call/_post`, weak, in
  app_races.c).
- `garage_build` is the build: stock machine and colour, or custom parts, paint, pilot, setting, trail colour.
- The TRAIL is a hue alone: every trail colour is held to one level (`sim_trail_locked`, sim/sim_trail.h: 204 and 51
  of 255, the game's own brightness and three times its richness; none is the game's own flame) in the picker (`cpick_hue_only`), the settings, the Garage (`garage_trail`) and
  where every seat's trail is drawn (sim_rules_picture.c `trail_word`). GARAGE.md "One level: the TRAIL is a hue".
- Two rooms: SHOWROOM (machine picker, the stand, PAINT / EMBLEM / SETTING tiles) and WORKSHOP (customs only: list,
  parts picker, callouts).
- Deleting a custom (menu_garage_ui.c `custom_delete`): the Showroom's Y held on a saved custom (REPLAYS' Y held
  Delete: `mui_hold` 0.8 s, the hint's plate fills; `showroom_delete`) and the Workshop list's Y then Y (Move, Delete).
  Its record goes from garage-builds.json (its paint is in it) and its emblem set from garage-emblems.bin when no saved
  custom left has its three parts (the store's key). The build in use deleted falls back as the racer does with no
  custom: its pilot's stock machine (the Workshop: chosen again on the way out, `ws_stock`, the stand the custom the
  Workshop opens on). Leaving keeps it and tells a lobby, as any choice. Log `garage: NAME deleted (...)`. SHOP ([menu_garage_shop.inc](../port/native/menu/menu_garage_shop.inc)) shows only with
  "Follow the game's progression" on.
- The 0.6.x launcher's saved customs (settings.json `racer.customs`, which the take-over leaves in our settings) are
  added to garage-builds.json once, at the Garage's start (menu_garage.c `launcher_customs`, after `G.ready`: the
  stock colours' words and the names are the game's): after the file's own machines, in the launcher's order, a stock
  colour 1-3 as the part's own word, a paint as its RRGGBB, the setting the launcher raced every custom with (the racer's
  machine's look); one the file holds already (parts, pilot, colours) or the Garage cannot make is left out, the
  launcher's raced `racer.custom` added last when it is none of them; the racer is not changed; "favourite" dropped.
  Written beside, read back, named; then `launcher-customs-taken.txt` beside settings.json, so a machine deleted later
  never comes back. No list: nothing, no marker. Log `garage: the 0.6.x launcher's custom machines (...)`.
- The Workshop's opened machine has a view of its own (`view_*` in menu_garage_ui.c, `gui_stand_turn`): the turntable
  and the Workshop's camera ease to an angle and a frame chosen from the parts' measured boxes
  (`garage_part_boxes`, `garage_parts_measure`), back when it closes; a pointer drag turns it. GARAGE.md "The opened
  machine's own view"; `GARAGE_VIEW_LOG=1`.
- The picker's MODS shelf (menu_mpick.c `modded_read`): the stock machines whose files this start's mods lay
  (`menu_mods_machine`: vehicle/NAME_e.arc.lz, NAME_p.arc.lz, vehicle/NAME/...; NAME `garage_machine_file`), the same
  ids and picks as STOCK, each a still made as the machine races (`garage_thumb_ask_raced`: its `_p` archive and own
  texture set, the mod's look). The start's overlay, so the start's shelf: a switch on the Mods page shows from the
  next start. Empty: "No mods installed" with none, else "No machines here". Log `garage: the MODS shelf: ...`.
- The machine picker's stock cells are fitted by each machine's real drawn bounds, measured once from the game's own
  drawing of it with gfx's vertex tap (GARAGE.md "The fit"; `GARAGE_GRID_FIT_LOG=1`).
- Every rectangle of the picture the Garage puts aside and lays back (the live grid's scene, `menu_gx_scene_over`; a
  capture's `menu_gx_rect_aside`/`_back`; an outline's passes) is one that copies 1:1 (`exact_axis`, `rect_quad`,
  nearest): the picture comes back to the pixel. The live grid's was the tile itself, laid back filtered by a quad a
  pixel wider (the owner's "box" round the focused machine, 2026-11-20); that way stays only where no rectangle near
  copies 1:1. `GARAGE_OUTLINE_LOG=1` logs each lay-back with its rectangle and whether it is exact.
- Every quad over such a rectangle (`rect_quad`/`rect_quad_off`; the outline's `r_quad`) covers its render pixels whole:
  never a quad of the rectangle's own EFB edges. At a render scale that is no whole number such an edge ends inside a
  render pixel, and with 4x MSAA (Anti-aliasing, `auroraEdges` 4) the samples past it keep what was under: the
  outline's mask took the background there and drew a light line along the focused machine's rectangle's bottom (the
  owner's line, 2026-11-20).
- The stand's emblem projectors (`stand_emblems_draw`: fn_1_FD844 in a put-aside corner, once a change of the stand's
  machine) keep the room's projection, viewport and scissor and put them back after: whatever the room draws later in
  that picture (the emblems, the trail, fn_1_545B8's translucent parts: the stand's blue ring) needs them. Without it
  the ring blinked out for one picture at every change (2026-11-20). `GARAGE_HALO_LOG=1` says per picture whether the
  ring is drawn under the room's projection; `GARAGE_HALO_OLD=1` leaves it as before (a test). The emblem pass, the
  PLACE square and the face pick read mtxA after the machine's draw as the machine's model-view: a custom's draw
  (fn_1_14E2DC) leaves mtxA at the booster's point, so garage_draw pushes mtxA before it and pops it after (without
  that a custom's emblems stood in the air behind its tail, 2026-12-01).
- Thumbnails: made a few at a time from 2 s after start, kept for the session in presentation memory
  (GARAGE.md "Where things are": machine 64 KiB, part 24 KiB).
- Progression and the game's save file: [menu_progress.c](../port/native/menu/menu_progress.c) (`progress_*`).
- Leaving with a changed build: the followed seat races it (the demo only); the live swap is in menu_garage.c.
- The demo's followed seat wears the emblems of the build it races (menu_garage.c `menu_demo_emblems`, read at each
  demo race's set-up), and any change shows at once (`demo_emblems_frame`, each menu frame: the race block's build and
  `estore_changes`; then `menu_emblems_demo_set` remakes the seat's record in the running race and the lobby link is
  told, `mo_racer_kept`). A swap takes the seat's shells off first (`menu_emblems_seat_off`) and they are made again
  on the new car object. menu/README.md "Emblems on the demo's machine".

## Emblems

- [menu_emblem.c](../port/native/menu/menu_emblem.c) (`emblem_*`): the game's 64x64 RGB5A3 emblems on any seat of
  a race. The player's own from a .gci; others' from the match start: four slots' placements and pictures' names,
  the pictures fetched once by name over the lobby link (menu/README.md "Emblems online, four slots"). Set up as the game's `fn_1_82C70`
  does for a local player and drawn by the game's emblem task `fn_1_FCFA4`. Work areas and records are in
  presentation memory, pooled across races. Picture only: no step reads it. A seat changed in the running race (the
  demo's followed seat): record and shells made on our own stack with the locked cache put back, the depth pictures at
  the emblem task's next run (`project_pending`, the EFB corner put aside) in a picture that is never under a full
  cover (`app_races_picture_asked`); the trace stays byte-equal (README "Emblems on the demo's machine").
- Every fn_1_FD844 (the set-up's `seat_make`, `project_call`, the stand's `stand_emblems_draw`) runs between
  `menu_emblems_depth_wait(1)` and `(0)`: its draws wait for their pipelines (gfx.h `gfx_draws_blocking`, Aurora's
  GX_AURORA_SET_DRAWS_BLOCKING). The depth copy is made once and read every frame after; a machine draw Aurora left out
  while its pipeline compiled left the copy far everywhere and the emblem showed through the rear wing onto the panel
  below until the next race (README "The emblem through the wing at the first start"). `EMBLEM_PROJECT_NOWAIT=1`: as
  before (a test).
- The EMBLEM station: [menu_garage_emblem.c](../port/native/menu/menu_garage_emblem.c) (`gemb_*`), four slots,
  shelves ([menu_emblem_shelf.c](../port/native/menu/menu_emblem_shelf.c)), canvas
  ([menu_emblem_canvas.c](../port/native/menu/menu_emblem_canvas.c)), the kept list `garage-emblems.bin`
  ([menu_emblem_store.c](../port/native/menu/menu_emblem_store.c)).
- In the station the turntable has no turn of its own (menu.c `garage_spin` asks `gui_turn_holds`): the C-stick (where
  the view does not use it) and a pointer drag on the machine (`IT_STAND`, `gui_turn_take`) turn it. Its camera is
  `station_camera` in menu_garage_ui.c (nearer and higher than the Showroom's; in PLACE along the projector, from
  `gemb_place_aim`, eased; a drag in PLACE turns the projector, `gemb_place_turn`; while the square is dragged,
  `gemb_place_grabbed`, it holds so the square follows the pointer). Tunable: garage.station, garage.place.
- PLACE is mockup E3 (emblem-flow out/e3-place.jpg): a narrower panel (`PLACE_PANEL`), the title PLACE (`gemb_title`)
  and the slot, the picture with its name and shelf (`place_name`, by its bytes), glyph rows (stick, C, X Y, L R, Z,
  D-pad; each clickable: Size dragged or wheeled, View steps), the mouse's line and the DONE plate (A). The keyboard's
  C keys ([ ]) move across.
- Test: `EMBLEM_TRACE=1` says the station's state in one line at each change (view, focus, PLACE's slot and square,
  DRAW's tool, size, zoom, sheet, colour, undo/redo, names typed).
- The avatar (the emblem shown beside the player's name; settings.json "avatar"): menu_emblem_store.h `emblem_avatar`
  turns the setting into a picture ("" Machine emblem: the raced build's first emblem, `emblem_racer_set`; "none"; else a
  picture's 64-hex name, `eshelf_find_name`; a name no longer on the shelves reads as Machine emblem, the setting kept).
  `emblem_avatar_frame` (app_menu.c, each menu frame) tells the link (menu_online.h `menu_online_avatar_set`) at the first
  frame and at each change, log "emblem: avatar told to the link: HEX (KIND: NAME)". Two doors: Options' ONLINE row
  "Avatar" (below) and the station's shelf: Z (or the SET AS AVATAR chip) on the focused picture; the avatar's picture
  wears an AVATAR tag on the shelf. menu/README.md "Avatar".
- Imports: [menu_emblem_import.c](../port/native/menu/menu_emblem_import.c) (`eimp_*`) runs one worker thread for
  files, folders and decoding (stb_image, PNG/JPG only); it touches no game memory. Its screens are
  [menu_garage_import.c](../port/native/menu/menu_garage_import.c) (`gimp_*`).

## Options

- [menu_options.c](../port/native/menu/menu_options.c) (`opt_*`): tabs DISPLAY, GRAPHICS, SOUND, CONTROLLERS,
  ONLINE, REPLAYS, GAME, STORAGE, ABOUT (`s_tab_word`). The rows are setting rows; the values are the program's through
  `menu_option_look/_step/_amount/_text/_capturing` (menu.h), filled in app_menu.c. The inventory of every setting is
  [app/OPTIONS.md](../port/native/app/OPTIONS.md). SOUND: Master volume, Music (On / Off), Music, Sound effects and
  Lobby sounds volume, Other racers' sounds, Console sound, then the heading SPATIAL AUDIO (a `ROW_HEAD` as STORAGE's:
  the owner's group for the placed sound, 2026-12-08) and under it Spatial audio (Stereo / Headphones / 5.1 / 7.1; a
  speaker layout the open device cannot play is greyed and cannot be chosen: the look's `shut`, below; handbook app.md
  "Spatial audio") and Acoustics (On / Off, live: handbook app.md "Acoustics"). ONLINE: Racer name, Avatar (its picture and name as the value; A opens the emblem shelf under the
  row, `avatar_*` in menu_options.c, Machine emblem and None its two lead cells; A keeps, B leaves), Show other players' emblems, Hide swear words, Chat in races, Discord status,
  Silent notices, Server (Official / Custom / None) and, with Custom, Server address (a text row: the page's field and
  on-screen keyboard, `edit_long` shows its field over the keyboard as STORAGE's paths; `menu_option_text` takes the item).
- CONTROLLERS: [menu_ctl.c](../port/native/menu/menu_ctl.c) (`mctl_*`), port cards and per-pad pages (Forza model).
  Shapes come from [menu_pads.inc](../port/native/menu/menu_pads.inc) (made by app/tools/mkpads.py; do not edit).
- STORAGE: [menu_storage.c](../port/native/menu/menu_storage.c) (`mst_*`): Game disc, Your files, Replays; the
  Advanced switch (`storageAdvanced`) shows the other folders (Emblems, Machines, Modes, Screenshots, Import, Saves; none
  yet for Ghosts, Mods, Courses: nothing uses them).
- ABOUT: [menu_about.c](../port/native/menu/menu_about.c) (`mab_*`): version and build, credits, one row per part of
  THIRD-PARTY-NOTICES.md (its `##`/`###` heading matched by a word in `s_known`, which names the row and its licence
  value; a heading no word matches keeps its words and no value; new headings must not hold an earlier entry's word); A opens the part's text (or LICENSE for Source code) in a scrolling
  viewer. Both files are carried in the program by `#embed` (tracked in the build's deps); no file is read.
- Over the race: frame rate and input display (`opt_hud_draw`). Words standing at the top right (the Garage's machine
  name, a controller page's device, the replay bar's course) keep clear of the frame rate's box: `opt_fps_clear`.

## Replays

- Page: [menu_replays.c](../port/native/menu/menu_replays.c) (`mr_*`), PAGE_REPLAYS: tabs ALL/RACES/PRACTICE, rows
  by date group, details, rename, hold-Y delete, play.
- The list is the program's, read off the game thread (app_replays_list.inc inside app_core.cpp) and handed over by
  `menu_replays_get`; the page never waits. Read once at the program's start too: that first read (on the list's
  worker, files last written before the run only) removes a stray NAME.fzrp.compact beside its recording and makes
  compact (the core's `CompactReplay`, a cut last step dropped) a recording a stopped program left. A race replay with
  no results is marked "Unfinished" (`mr_row.unfinished`, row and details); it plays to where it ends. Actions go back through `menu_replays_act`.
- Play: app/app_replays.c and the core; B returns through app_step.c's QUIT path and the page reopens on that row
  (`menu_show_replays`). The start-of-replay hooks `menu_replay_start_seen/_covered/_unseen` are filled by
  app_replays.c.
- Over a playing replay: [menu_replaybar.c](../port/native/menu/menu_replaybar.c) (`mrb_*`): scrubber, order,
  racer card, camera. Numbers come from the core; nothing here reads the game. The same parts without the scrubber
  stand over a live race the player watches after finishing or going out (`mrb_view.live`, fed by app_replays.c from
  `app_core_watch`; race-map.md "After the finish: watching").
- Its pointer is the menu's pointer layer (menu.c routes `menu_pointer_at/_hover/_click/menu_pointer` to `mrb_*`
  while the bar shows, as the pause menu's; ids 0x4900-0x49FF): the bar (press or drag: scrub), the race order's rows,
  the camera's name, the play mark, the picture (pause or play), the hints. It hides at rest (no screen takes it).
  What was asked waits in `mrb_asked`; app_replays.c hands it to the core (`app_core_replay_keys/_click/_scrub`).
- The racer watched has one owner, the core's spectator controls (spectator_frame.cpp, as live spectating); the
  image's own D-pad switch of the stand-in seat is left out of the native seat routine (sim_seat.c). A change of
  racer sets the chase camera up anew behind the new one (sim_rules_spectate.c `replay_chase`), and the finish
  banner's place is the racer watched's own (sim_rules_follow.c `sim_rule_follow_banner`). The game's place icon
  (1ST, 2ND, 3RD over a leader's machine) is left out over the racer watched (sim_rules_picture.c
  `sim_rule_icon_port`).
- The bar's hints are the pad's or the keyboard's by the device last touched; the list of controls is README.md
  "The viewer's controls".

## Create

- CREATE (main page row 4) is a 3D rows page as SOLO's: MODS (value "N on") and BALANCE. Both open flat pages drawn by
  [menu_create.c](../port/native/menu/menu_create.c) (`mc_*`, PAGE_MODS / PAGE_BALANCE, as Practice's under SOLO).
- The contract is [menu_create.h](../port/native/menu/menu_create.h): views the program fills (`menu_mods_get`,
  `menu_balance_get`, app_mods.cpp / app_balance.cpp), acts passed back; pictures are RGBA8 written into host images
  (image owner MODS). Nothing on a card says what a mod changes; the one tag is "Single player".
- Controls: A on/off, L/R order, Y held remove, X Add, Z Open folder, B back; chips above the list for the same.
  `MENU_CREATE_TEST=1` gives made-up lists. README "Create".

## Shared UI elements (use these; do not make another)

| Element | File (prefix) | Notes |
|---|---|---|
| Flat drawing in 1080ths, text, fields, on-screen keyboard, hold-to-confirm, key repeat | [menu_ui.c](../port/native/menu/menu_ui.c) (`mui_`) | README "Text entry" |
| Scrolling lists, chat history | [menu_ui_list.c](../port/native/menu/menu_ui_list.c) (`mui_`) | draws only visible rows |
| Flat page helpers | [menu_2d.h](../port/native/menu/menu_2d.h) (`m2_`, defined in menu_garage_ui.c) | |
| Setting rows: switch, choice, stepper, slider, range | [menu_setrow.c](../port/native/menu/menu_setrow.c) (`msr_`) | one look and one input on every page; a choice's values that cannot be chosen now are `shut` (greyed, a click does nothing, the program's steps pass over them; in the driver's tree each value of such a row is a node `KEY.N`, disabled when shut) |
| Yes/no question | [menu_confirm.c](../port/native/menu/menu_confirm.c) (`mcf_`) | modal |
| Course picker cards | [menu_coursepick.c](../port/native/menu/menu_coursepick.c) (`cpk_`) | the one way to pick a course |
| Course picker piece, Course & Music | [menu_picker.c](../port/native/menu/menu_picker.c) (`mpk_`) | modal |
| Now playing (the track that plays, one fixed box at the top left of every screen incl. races, Practice and replays (the chip alone there): `mnp_box`; a mode's HUD keeps out: hud_move.cpp `RESERVED`) | [menu_nowplaying.c](../port/native/menu/menu_nowplaying.c) (`mnp_`) | names, bars and meter are the picker's (`mpk_playing`, `mpk_bars`) |
| A course's track in 3D on a card | [menu_trackmap.c](../port/native/menu/menu_trackmap.c) (`trackmap_`) | from the course file |
| Emblem shelf (MY EMBLEMS / SAMPLES / PILOTS, 6 a row, focus, wheel, a tag, lead cells) and the one way to draw an emblem picture | [menu_emblem_shelf.c](../port/native/menu/menu_emblem_shelf.c) (`eshelf_view_*`, `eshelf_picture`) | the EMBLEM station's home and Options' Avatar |
| Machine picker | [menu_mpick.c](../port/native/menu/menu_mpick.c) (`mpick_`) | Garage, Practice, Solo RACE, lobby; on its sheets X and Y step the focused machine's colour, kept a machine (GARAGE.md "A machine's colour on the sheet") |
| Parts picker (with pilots) | [menu_ppick.c](../port/native/menu/menu_ppick.c) (`ppick_`) | |
| Colour picker | [menu_cpick.c](../port/native/menu/menu_cpick.c) (`cpick_`) | |
| Mode picker | [menu_modepick.c](../port/native/menu/menu_modepick.c) (`mmp_`) | rows handed out as setting rows; Practice and the custom lobby editor; a row's note (`mmp_note`: the editor's refusal), no row (`mmp_unselect`) |
| Presets: the PRESET row at a left panel's head, the PRESETS sheet (pad Y opens it), the store's rows | [menu_presets.c](../port/native/menu/menu_presets.c) (`mps_`) | a page gives an `mps_page` to `mps_store` (or its own `mps_source`); README "Presets" |
| Button glyphs | [menu_glyph.c](../port/native/menu/menu_glyph.c) (`menu_glyph_`) | |

## Other pages and parts

- Title view and logo: menu.c (PAGE_TITLE) and menu_titleart.c, shown only with Skip title screen off (or `--title`).
  README "The title screen".
- Practice: [menu_practice.c](../port/native/menu/menu_practice.c) (`prk_*`): modes from `menu_modes_*` (app_modes.cpp).
  A race runs on the stat pack its mode's file states (`stats "NAME"`, `stats stock`), else on the main page's Stats;
  the page names it as a plain value on START's line (`menu_mode_row.pack`). A mode's pack parameter has no row.
- The main page (owner 2026-11-18: "get rid of SOLO, and just replace it with PRACTICE. RACE goes away too"):
  PRACTICE, ONLINE, GARAGE, CREATE, REPLAYS, OPTIONS, EXIT (`ROW_*`; 0.76 apart, rows_low 2; then fitted into the
  picture like every row page's list: `rows_fit`, between Now playing's box and the hint row, moved in or made
  smaller only when it does not fit: menu README "The rows fit the picture"; at 16:9 it is made smaller). PRACTICE opens
  the Practice page itself (`practice_open`); its back and a practice race's page after (`PRACTICE_FROM`) go to the
  main page. Practice's built-in Race is RACE's race (Laps, CPU level, CPU racers, course, machine). `MAIN_SOLO 1`
  brings SOLO back as the first row: the Solo page, RACE, TIME ATTACK and GRAND PRIX are all kept in code, unreachable.
  CLASSIC (owner 2026-11-19: "an off to the side menu item", not a row; menu.c section "Classic", `classic_*`,
  `draw_classic`): a smaller word under the logo at the top right in the rows' look; Right from any row (the
  stick's or a key's; the D-pad's steps the course) focuses it
  (the rows' plate fades out), A or a click starts it, Left, Down or B go back; the pointer's hover focuses it as a
  row's. It starts the game as it shipped in a new process (`app_original_ask`: the program again with
  `--original-game`; app README "The original game"). The start check walks PRACTICE -> Race -> START, then Classic
  from the menu, B at the game's title and back to the menu.
- Solo's rows (menu.c `s_solo_all`, `s_solo_rows`; unreachable while `MAIN_SOLO` is 0): the page shows the ids listed
  in `s_solo_rows`, in that order; code names a row by its id (`solo_id`, `solo_row`), never its place, and the cursor
  rests on RACE (`solo_rest`). RACE and PRACTICE listed; GRAND PRIX, TIME ATTACK and STORY hidden with their code kept.
- Solo -> TIME ATTACK: PAGE_TIMEATTACK, 3D rows as RACE's (COURSE: the course picker; MACHINE: the Garage's build and
  RACE's machine picker sheet, `PICK_PAGE` in menu.c; GHOST: Best (the course's fastest stored ghost), each other
  stored ghost (its time and the name of the save's record of that time, `progress_record_name`), Staff, Off, "None"
  dim with none, the store read off the game thread by `menu_timeattack_ghosts`; EXPORT GHOST: the chosen stored ghost
  written as its .gci where the player picks (`menu_timeattack_export`, the save dialog; the copy on a thread of its own, "Saving" meanwhile), dim for Staff and Off, its
  line "Saved NAME.gci"; START, its value the course's record from the save, `progress_course_time`); the rows' words and acts in [menu_timeattack.c](../port/native/menu/menu_timeattack.c)
  (`mta_*`). START goes to the program by `menu_timeattack_start`; after the race the menu opens on the page
  (`menu_show_timeattack`). The race itself is the game's (app/app_timeattack.c).
- Solo -> GRAND PRIX: PAGE_GRANDPRIX, rows CUP (Ruby, Sapphire, Emerald, Diamond, AX), CLASS (Novice .. Master),
  MACHINE (the machine picker, as RACE's), START (its value the cup's five courses, the game's table fn_1_12EF24); the
  rows' words in [menu_grandprix.c](../port/native/menu/menu_grandprix.c) (`mgp_*`). With the progression followed, a
  cup or class the save has not opened says Locked by the game's own tests (`progress_cup_locked`: Diamond fn_1_FA070,
  AX fn_1_FA0BC(1); `progress_class_locked`: Master fn_1_F9FEC). START goes to the program by `menu_grandprix_start`;
  after the cup the menu opens on the page (`menu_show_grandprix`). The cup itself is the game's (app/app_grandprix.c).
- Stats, the main page's setting (owner 2026-11-17): the stat pack of every offline race, by name (settings.json
  `statPack`, GX Unleashed by default), out of `app_balance.h`'s list. menu.c `draw_stats` (the bottom line, left of the hints: L R or a click
  on the main page, `ITEM_STATS`, hit 0x5800; the same words as a plain value on the RACE, TIME ATTACK and GRAND PRIX pages; a Solo mode of the game's lays it at its title request, app_solo.c `app_solo_title`), the hooks
  `menu_stats_value` / `menu_stats_step` filled by app_menu.c (`app_stats_name`, `app_stats_json`). The pause menu
  names the race's pack (`mpz_view.stats`). Only the stat pack: no other rule belongs to it.
- "Screenshot saved" (the screenshot key's answer, F12): menu.c `saved_amount` / `draw_saved`, the hook
  `menu_screenshot_age` (app_menu.c `screenshot_age` over app_window.c's count of written screenshots). At the bottom's
  middle, in the menu's path after "Preparing graphics" and in the race overlay's before the frame rate; never drawn
  while a screenshot is on its way (`app_screenshot_on_way`), so no screenshot holds the notice of the one before. The
  same plate says "Music off" / "Music on" (tree `music_told`) when the M key or the replay viewer's Music changed it
  (hook `menu_music_told`, app_menu.c `music_told`); the newer of the two shows.
- Music On / Off (settings.json `musicOn`; app/app_music.h, app_menu.c `app_music_set`, the one place it changes
  outside its Options row): Options' SOUND row "Music" above Music volume; the pause menu's MUSIC (a switch: A flips it,
  Left Off, Right On, the menu stays: `MPZ_MUSIC_OFF/_ON`, app_pause.c, also over a race of the lobby); the replay
  viewer's Music (pad START, keyboard M, its hint clickable: `mrb_ask.music`, app_replays.c; START is the bar's in
  app_padowner.c R_REPLAY); the M key anywhere (app_window.c / app_window_sdl.c `app_window_music_asked`, read by
  app_menu.c `music_key_frame`: never while a field or the chat types, the tuning panel is open, Ctrl or Alt is held, a
  control is being set, or a keyboard port has M as one of its controls). The silence is the music's two gains in
  app_sound.c (`music_mix`: the game's music voices' `s_mx_music`, the host players' `hm_volume_step`), the same 50 ms
  ramp as Music volume; every player runs on unheard. Presentation only.
- Pause menu over a Solo race or practice: [menu_pause.c](../port/native/menu/menu_pause.c) (`mpz_*`). The program
  side ([app_pause.c](../port/native/app/app_pause.c)) owns the race and acts on the answer.
- Online, Quick Play, lobby: [menu_online.c](../port/native/menu/menu_online.c) (`mo_*`); the view comes from
  `menu_online_get`, actions go out by `menu_online_act`. The lobby's TV camera:
  [menu_tvcam.c](../port/native/menu/menu_tvcam.c).
- The lobby pages speak by drawn states, never by phrases (owner 2026-11-20: "Let the UI speak instead of words";
  [menu_lobby.h](../port/native/menu/menu_lobby.h) "the drawn states": `ml_ring`, `ml_timer`, `ml_pip`, `ml_seats`). A
  seat is a disc (taken) or a ring (free, the next one breathing); a pip the same, small, for ready, voted or chosen; a
  timer is a ring draining clockwise (an estimate: the ring in dashes), with its number only where the number is the
  value (0:28, n/m); a hold is a ring round the key's glyph, lit from the first press and filling. Where they stand:
  the lone player's plate (the voting minimum's seats), READY and CPU RACERS (pips), the vote's plate (who has voted),
  the machine sheet (menu_online.c `mo_draw_sheet`: the choice's clock and a pip a racer of the match, from
  `mo_player.in_match` / `chosen`), a results page (menu.c's race overlay, `ml_results_clock`: A in a ring draining to
  the A pressed for the player, from app_core.cpp `app_core_results_clock`), Leave (menu_online.c `hint`: B held on
  every lobby page, the machine sheet and the watch included), Quick Play's JOIN and RACE IN (menu_quick.c). New lobby
  facts are drawn with these; add no caption.
- The hint row (`mo_hint_row`): a click on a one-button hint is its button pressed (menu.c `s_hint_press`), Leave's the
  left button held on it as B held (`mo_hint_held`: the same ring, 0.6 s); a two-button hint (L R, Rows) takes none.
- A lobby's seats are slots (owner 2026-11-20: "Every player is a slot in those 30 ... CPUs don't count"; the
  launcher's numbered seat list). The lobby column's roster (menu_lobby.c `roster_list`, `roster_draw`): two columns of
  numbered slots, a member's emblem, name and ping in theirs (a racer's live place as its number, the followed racer
  marked by a bar), each player once, the free seats empty outlines; a CPU takes no slot. The hero card's RACERS
  (menu_quick.c `seat_grid`): the same, five across, the race's CPUs as a count apart. Quick Play with no lobby: the
  card is a new lobby's thirty seats, the player's own first (their racer name), and the button says NEW LOBBY; no
  caption stands over the lobby the card names.
- L R over a lobby's race spectated (the column and its Full view: menu_lobby.c `racer_step`; app_padowner.c R_WATCH,
  R_WATCH_FULL give the column L, R and the triggers) follow the racer before / after in the race's order, CPUs too,
  the same step as the D-pad's (menu_replaybar.c `mrb_racer_by`); the focus goes to that racer's row when it has one.
  Over the menu's race (nothing followed) they move the focus over the roster's racers. Proof: driver
  `tests/tree/test_lobby_spectate.py` (a bot racing among CPUs on a local server; an XInput pad's triggers, a
  GameCube-type pad's, the keyboard's Q and E).
- The lobby column (menu_lobby.c `ml_draw`) is as tall as what it holds: the head (the course once known, n/m), the
  plate (only its name's height with no figure), the lap row while a race runs, the race's facts (`facts_block`:
  MODE, LAPS, STATS and Quick Play's other rule lines, label over value; a rule off Quick Play's own in amber), the
  rows, the roster.
- A join is answered on Quick Play: menu_quick.c `join` asks and the page waits (`answer`; a ring turns round JOIN's A)
  until the lobby is the player's, then the lobby's page. A refusal stays on Quick Play, shown by state: full, the
  lobby's row stands FULL with every seat taken (the hero card names another lobby); gone, it leaves the list and its
  row fades out with empty seats. A FULL row takes no A (its focus ring is the outline's tone, the hints drop Join, an
  A pulses the ring amber). The lobby's page with no lobby and none on its way goes back to Quick Play by itself
  (menu_online.c `mo_lobby_update`).
- The lobby pages' words have one scale, `ML_TEXT` (menu_lobby.h; 0.8): `ML_EM` and menu_quick.c `em` read it; the
  titles keep the menu's own size (`ML_EM_TITLE`).
- The pad's START is START alone in the menus, never A too (app_input.c `app_input_menu_buttons`): in a lobby it is
  READY's button (REJOIN's when offered) and nothing else. Online (an online page, the custom lobby, an online race
  or watch) the menus read only the ports' pads; another pad's START opens no live pause menu (app.md "Input").
- READY's pips are the server's count of start votes (`LobbyState.startVotes`, menu_online.h `start_votes`), with the
  player's own vote counted at once and never twice (net_lobby.cpp `StartVotesShown`: the vote sent counts until a
  LobbyState newer than the send arrives). Until 2026-11-20 the pips counted the player's vote again on top of the
  server's count once others had voted.
- Custom lobbies: [menu_custom.c](../port/native/menu/menu_custom.c) (`mcl_*`, `PAGE_CUSTOM`): the browser, the
  create face and the host's Edit rules (the same editor flat over the lobby's page, which is not drawn under it:
  menu_lobby.c `ml_draw`); the lobby's page's custom parts (name and lock, HOST, the rules summary, ALL RULES / EDIT
  RULES / START RACE rows, HOST mark, team, Kick) are in menu_lobby.c (page C) and menu_online.c. Both editor faces have the same left panel: the PRESET row (menu_presets.h), then the mode picker's list
  filtered to the server's official modes and YOURS; one of YOURS is the host's own mode (MO_ACT_RULE_MODE_FILE), read and compiled on a thread of its own
  (net_lobby.cpp `ModeFile`, `ModeFileFrame`; `editor_mode_reading`): while it reads, its row shows three pulsing dots
  (menu_modepick.c `mmp_pending`) and CREATE / SAVE RULES are dimmed. A refusal shows on its row and dims them too
  (README "Custom lobbies"). The data is the link's ([menu_online.h](../port/native/menu/menu_online.h): the view's custom
  fields, `menu_online_custom_lobby`, `menu_online_rule`, `MO_ACT_BROWSE` .. `MO_ACT_NEXT_TEAM`; net/README.md
  "Custom lobbies"); after an act the page takes the view again (`mo_refresh`). README "Custom lobbies".
- LAN play (Online > LAN) was removed on 2026-11-17 by the owner's decision; a separate LAN server program is the
  later way. The last tree with it is native/dev at 4ab59999 (menu/README.md "LAN").
- The chat box: [menu_social.c](../port/native/menu/menu_social.c) (`ms_*`; menu/README.md "The chat box"): ONE box,
  the race's, everywhere it shows (chatkey-1; the owner, 2026-12-03: "It's simple, it's a text box with chat. That's
  all. The one used in races looks good ... It operates 'on its own clock'"). A fixed zone (`ms_race_zone`: right edge
  81 in, 455..627 1080ths, above the course map's place) on every page it shows on and over the lobby's race; the
  newest three lines as tiles, their words wrapped, never cut (Lobby green, Global blue, the player's own name gold), each in over 0.25 s,
  shown 6 s, faded over 1 s on the box's own clock (`box_clock`: real time; no page, sheet, load, race start or end
  stops, restarts or hides it). Where: online, on the menu's pages over the race (menu.c `chat_page`, `chat_placed`: a
  change from or to one included, never faded with it) and over the lobby's race (Options > Online > Chat in races:
  Off none, Lobby its lines only, All). One frame entry `ms_frame` (menu_update's start), one drawing `ms_box_draw`
  (last of the pages' frame and of the race's overlay). WoW's and Counter-Strike's keys: the keyboard's Enter opens
  the line at once wherever the box shows (the window gives it to the chat: menu.h `menu_chat_key`, 2 over the pages,
  1 over a race where Esc then does Start), Enter sends (an empty line closes), Esc closes (the words kept), Tab or
  /g /l /s change the channel, the line wraps and grows upward, 255 bytes at most (WoW's); scrolling is WoW's chat
  frame's (chatscroll-1, menu/README.md "Scrolling, wrapping, WoW's length"): 128 lines kept, the wheel over the box
  (a message a notch; elsewhere the page's), Page Up / Down and Shift+Page Down with the line open, a pad's line its
  C-stick, a line arriving while scrolled up never moves the view, the jump to the latest and the shared scroll bar at
  the zone's right; a pad's Z opens it with the
  on-screen keyboard (the pages only), except on the lobby's MACHINE sheet, where Z is the sheet's "All 41" (menu.c
  `mo_sheet_uses_z`; no "Chat" hint for a pad there). A click or right-click on a name: Reply, Mute, View, Hide
  emblems, Report. The box never holds the menu from a player who is not typing (pick-1; the owner: "like any other
  chat window like WoW"): a line at rest takes no hover and no click but on its name (`place_at`: the tile is the
  page's), and an open line closes at Esc, the pad's B (a keyboard's line too) or a click anywhere off it, that click
  going on to the page. One line (`S.typing`): it has the keys only where the box shows. The log is
  menu_online.c's (`mo_log_*`). A line the server refuses comes back on the closed line, all chosen
  (`sent_refused`). The driver's state `chat` counts the frames the box belonged on the screen, was drawn in and was
  missing from (`ms_frame_said`, `ms_frames_counted`), and its scroll (`ms_scroll_said`).
- The keyboard's Enter is the chat's and never a menu's confirm (chatkey-1): the window's Enter is `MENU_BTN_ENTER`
  alone (app_window.c, app_window_sdl.c `key_bit`), and no menu reads the keyboard port's pad with Enter held
  (app_input.c `app_input_menu_sources`, `s_enter_hidden`; its default Buttons/Start is RETURN). Space is the
  keyboard's confirm where the pointer does not cover a page; a text field being typed still ends with Enter (its own
  key). In a race without the chat (Solo, Practice, the drive) Enter stays the keyboard controller's Start as mapped.
  On keyboard and mouse the main page, ONLINE, QUICK PLAY and the lobby (with its vote and machine choice) are the
  pointer's: no key moves or acts there but Esc, Enter and Tab (menu.c `menu_keys_off`, `menu_keys_mask`; a hint whose
  key no longer acts shows the click, `menu_hint_glyph`); W A S D and Backspace act nowhere. The keyboard's glyphs:
  OK is Space; START on Enter shows the click in the menus, Esc over a race with the chat (app_input.c
  `keyboard_glyph`). The title says "Space or click". A pad is unchanged.
- Told: [menu_told.c](../port/native/menu/menu_told.c) (`mtd_*`): the server's notice banner (tiers; every page
  but the title view and the drive; closed by opening the chat's line), the message of the day (the Online page), and the
  link's reason line (menu_online.h `told`: a
  desync, a requeue and its cause, sent home, the link lost), flat at the top's middle under Now playing
  (`mnp_bottom`), on the online pages and the custom browser, and over the online race it came in (menu.c
  `overlay_frame`). It stays until the link takes it down (the player's act, their next race). A lobby or queue it
  ended (`told_home`) sends the Quick Play lobby's page back to Quick Play (`mo_lobby_update`). net/README.md "Told".
- Camera follow: [menu_follow.c](../port/native/menu/menu_follow.c), critically damped trackers, pure math.
- Live tuning: [menu_tune.c](../port/native/menu/menu_tune.c) reads `menu-tune.txt` again when it changes; the F1
  panel is [menu_tune_panel.cpp](../port/native/menu/menu_tune_panel.cpp) (Dear ImGui vendored with Aurora).

## Touch (L-ANDROID.4, 2026-12-13)

- The menu needs no touch code of its own: SDL makes a tap the left button's press and release
  (`SDL_HINT_TOUCH_MOUSE_EVENTS`, on by default), so every page that takes the mouse takes a finger.
- Lists scroll by dragging: `app_window_sdl.c` hands SDL's finger events to `app_touch_scroll_step`
  (app/app_input_touch.h): past 0.03 of the window's height from where it went down a finger is a drag, then each 0.06
  it moves is one wheel notch (down is +: the list follows the finger), only while the menu takes the pointer. The
  drag's own press is no click (its release is dropped). The rule is in app/vectors/touch's fixed checks.
- Known open: a page that acts on the press (not the release) still sees a drag's first touch as a press; nothing is
  pinch or long-press; not run on a device, and the program's own window on Android is not there yet
  (handbook/app.md "Android"), so this runs on desktop touch screens until it is.

## The menu and app boundary

- Menu to app: weak declarations of app functions, so a menu built without the app (gfxrun) links. Examples:
  `app_inst_*` (menu_inst.c), `app_garage_*`, `app_sound_garage*` (menu_garage.c), `app_music_frame`,
  `app_races_live` (menu.c), 24 in menu_picker.c.
- App to menu: `extern` function pointers the menu declares and app fills at start: `menu_option_*`, `menu_modes_*`,
  `menu_online_*`, `menu_demo_chosen`, `menu_pose_blend`, `menu_view_blend`, `menu_race_overlay`, `menu_timeattack_start` (app_menu.c
  `app_menu_start`); `menu_replays_*`, `menu_replay_start_*` (app_replays.c).
- A null hook means the feature is off; code must check before calling.
- Review counts (not re-counted): 46 hook pointers, 57 weak declarations, 23 hand-written prototypes.

## Invariants

- Our data in host memory, never the game's heaps (pres zones only for what the game's own loaders make).
- Never write race state the step reads. The HUD is hidden by gfx's switch, not G+0x10. The camera record is put back
  before the next step: every way out of `menu_overlay` calls `put_back` (the replay start's cover too).
- The shown view is the game's own camera record (the menu writes into it; the game builds view and culling).
- The UI never blocks the frame: folder reads and decodes go to workers (replay list, emblem import, modes scan).
- Every path through app_paths.h (see [app.md](app.md)). menu-tune.txt does not yet (Known open).
- One shared element per job (table above); one term per setting.
- Panels are opaque: no scenery through a page's panel or card (owner 2026-11-20: "I'm not sure why it's blending
  anything really"). A scrim that dims the race on purpose (the machine picker's) is not a panel.
- The driver's tree (menu_tree.h, [driver.md](driver.md) "The tree"): every hit region a page makes is named by a
  node beside its draw (`mt_node` with the HIT, or `mt_claim`), keyed by a stable lower-case key, never a label; a
  new page pushes its container (`mt_push(s_page_key[pg], MT_PAGE ...)` is menu.c's around the page's draw). The
  calls only observe: nothing a page decides or draws depends on them. `tests/tree/` fails on an unnamed region.

## How to test and prove

- Builds: the menu sources are `MENU_SRC`/`MENU_CXX` in [app/build.sh](../port/native/app/build.sh) and
  build-win.sh. A new file must be added there.
- Picture runs: `port/native/app/tools/wincheck.sh` from your own worktree (hidden, muted, lockstep by default,
  `--shots`, `--frames`, `--menu on|off`). Menu scripts: `--menu-script FILE` (app_menu.c header: `FRAME KEYS`,
  `KEYS@X,Y` for the pointer, `?N` random clicks; `pad HEX [SX SY CX CY]` port 1's pad as the raw view and the menu's
  buttons; `wkey NAME` / `wtype TEXT` real key messages posted to the program's own window; the pointer and the keys
  need that window, so `--paced`). A run starts on the main page (Options' Skip title screen, on by
  default); `--title` starts on the title view (its first OK is START), `--no-title` forces the main page.
- Test pages: `MENU_PRESETS_TEST=1` (the PRESET row and sheet with a made-up list), `MENU_GX_TEST=1` (every menu_gx primitive), `MENU_TEXT_TEST=1` (fields, keyboard, a long chat),
  `MENU_SOCIAL_TEST=DIR` (a made-up lobby), `GARAGE_TEST`, `GARAGE_GRID_FILL`, `GARAGE_GRID_KEEP=0`.
- High refresh: `APP_HFR_PICTURE_LOG=1` and a paced `--hfr` run (README "High refresh").
- Memory: `MENU_MEM_LOG=1`; watch for "no image slot left" and "pres: no block" in the log.
- Judge looks from few screenshots; the owner judges visuals live.

## Known open (as of fdd3e990)

From today's reviews: /tmp/scratch/fable-review-1116.md
(review 3/4 menu; 1/4 for the pres holds).

- Image pool: fixed 2026-11-16 (the image service above). Still open: art is resampled on the main thread
  (uploading at source size with GPU scaling would remove most of it).
- Routing if-chains in about 6 places, in different orders. (Solo RACE's picker pointer and the Practice/Replays id
  overlap fixed 2026-11-16; Replays' rows moved to 0x100000.. on 2026-11-18, clear of the question's and the pause's.)
- Lifetimes by frame count: blocks freed at drawn-to(handed + 2); a 120-frame force free (menu_garage.c `SET_MOST_WAIT`). If drawn-to
  drifts, `pres_take` holds grow ("pres: no block"). Fix planned: frame identity from Aurora.
- No offscreen target: the backing costs full copies and blur passes a frame, and pages draw twice (mask pass).
  About 11 keep/lay API families; `menu_gx_mask_pass` is tested in many places. Planned: host render targets.
- Sim-facing code in UI files: the road camera in menu.c, the live swap in menu_garage.c, the `m2_*` toolkit inside
  menu_garage_ui.c, two text layouters (one cuts at 96 glyphs).
- One click slot (`s_click_row`); the wheel is passed as 0 to `mr_pointer` (menu.c); `stat()` per call in
  menu_tune.c and others; many `getenv` calls, some per frame; menu-tune.txt is not under app_paths.
- Failures are silent log lines (fprintf), no asserts.
- The README file table lists about half the sources; its "Memory" paragraph (heap cell) is stale. Use the table below.

## Every source file

| File | What it holds |
|---|---|
| menu.h, menu.c | Interface; pages, motion, camera, routing, overlay, init (`menu_init`, `menu_update`, `menu_view`, `menu_overlay`) |
| menu_internal.h | Pieces shared between the menu's files (fonts, online, Garage UI) |
| menu_gx.h, menu_gx.c | Draw layer: images, shapes, copies, tiles, hits, GX state save/restore |
| menu_tree.h/.c | The driver's tree: the pages' nodes beside their draws, the tree's JSON and `wait`'s tree conditions |
| menu_gx_imgui.h/.cpp, menu_imgui_config.h | ImGui draw data into menu_gx; the test page's ImGui part; shared ImGui switches |
| menu_gx_test.c | `MENU_GX_TEST=1` page |
| menu_font.c | SDF font atlas bake |
| menu_art.h/.c | Program-carried pictures, resample, LRU of 256 |
| menu_glyph.h/.c | Button glyphs |
| menu_inputs.c, menu_pads.inc | Input display (m-overlay skin); controller shapes (generated) |
| menu_pres.h/.c | Presentation memory zones; host memory blocks |
| menu_inst.h/.c | Handles with owners |
| menu_follow.h/.c | Camera follow math |
| menu_tune.h/.c, menu_tune_panel.cpp | menu-tune.txt and the F1 panel |
| menu_titleart.h/.c | The game's title art |
| menu_garage.h/.c | Garage engine: scene, build, thumbnails, swap |
| menu_garage_ui.c, menu_garage_shop.inc, menu_2d.h | Garage rooms, SHOP, `m2_*` flat helpers |
| menu_garage_rows.c | Old placeholder rows; only Solo RACE's MACHINE row uses them |
| menu_progress.h/.c | Game progression and its save file |
| menu_mpick, menu_ppick, menu_cpick (.h/.c) | Machine, parts, colour pickers |
| menu_emblem.h/.c | Emblems on race machines |
| menu_garage_emblem, menu_emblem_shelf, menu_emblem_canvas, menu_emblem_store (.h/.c) | EMBLEM station, shelves, canvas, store |
| menu_emblem_import.h/.c, menu_garage_import.h/.c | Import worker; its screens |
| menu_options.c, menu_ctl.h/.c, menu_storage.h/.c, menu_about.h/.c | Options, CONTROLLERS, STORAGE, ABOUT |
| menu_setrow.h/.c | Setting rows |
| menu_modepick.h/.c, menu_practice.c | Mode picker; Practice page |
| menu_presets.h/.c | Presets: the PRESET row, the PRESETS sheet, the store's rows over the program's hooks (MENU_PRESETS_TEST=1: a made-up list) |
| menu_timeattack.h/.c | Solo's TIME ATTACK page's rows |
| menu_grandprix.h/.c | Solo's GRAND PRIX page's rows |
| menu_confirm.h/.c | Yes/no question |
| menu_picker.h/.c, menu_coursepick.h/.c, menu_trackmap.h/.c | Course picker piece, cards, 3D track |
| menu_music.h/.c | Music catalogue |
| menu_nowplaying.h/.c | Now playing: the track that plays, on every screen, in one fixed box (`mnp_box`) |
| menu_online.h/.c, menu_tvcam.h/.c | Online pages, lobby; lobby TV camera |
| menu_told.h/.c | Told: the online link's reason line (top middle on pages; over a race centred under the HUD's top parts where they stand: core hud_move ClearTop via menu_hud_clear) |
| menu_custom.h/.c | Custom lobbies: browser, create face, Edit rules |
| menu_social.h/.c, menu_social_test.c | The chat box and the race's chat; its made-up lobby |
| menu_ui.h/.c, menu_ui_list.c, menu_ui_test.c | Shared flat UI; lists; `MENU_TEXT_TEST=1` page |
| menu_pause.h/.c | Pause menu |
| menu_replays.h/.c, menu_replaybar.c | Replays page; replay bar |
| menu_create.h/.c | CREATE's MODS and BALANCE pages |
| art/, third_party/ | Pictures (mkart.py input); stb_truetype, stb_image |
