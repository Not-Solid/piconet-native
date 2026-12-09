Start from handbook/menu.md; this file is the dated history.

# port/native/menu: the start menu over the demo race

The owner's specification is SPEC.md in the coordinator's scratchpad (`menu-demo/`). This module draws the main
menu and the Solo page in 3D beside the followed machine (Direction D), with the prototype's camera following that
machine. The prototype is `blender/startmenu.py` and `menu_anim.py` in that scratchpad.

- The race behind the menu is drawn sharp, as the game draws it (the owner, 2026-11-14: the blurred calm pass "looks
  terrible"; it and the left wash are gone).
- The words have a dark backing: a soft black edge hugging each glyph, so they read over the bright floor.
- The motion follows the prototype's timeline.

Everything is drawn with the decomp's own GX library into the game's own picture, through two gfx hooks. Any
Aurora build draws it unchanged: no Aurora change was made.

## Files

| File | What it holds |
|---|---|
| `menu.h` | The interface (below). |
| `menu.c` | The pages, the input edges, the motion (hover, press spring, fold, orbit, open, title slide; back reverses), the camera override, and the geometry (glyph quads, leaning plates). |
| `menu_gx.c` | The drawing through the tree's GX functions: the arena block for the font texture and the copy keys, the words' backing pass, the text TEV set-up, and saving and restoring the game's GX state. |
| `menu_font.c` | Bakes Saira Condensed ExtraBold (display) and Saira Semi Condensed SemiBold (UI) as signed distance fields into one I8 texture. Uses `third_party/stb_truetype.h`, Dear ImGui's copy of stb_truetype 1.26 (public domain). The fonts are read unchanged from the launcher's assets (OFL). |
| `menu_follow.c`, `menu_follow.h` | The camera's follow: the camera that rides the road (`menu_road_*`, section "The camera rides the road") and the machine's frame smoothed (`menu_follow_*`, section "The camera's follow"): critically damped trackers on elapsed time. Pure math. |
| `menu_tune.c`, `menu_tune.h` | Live tuning: the menu's numbers (`MT`, and the pages' numbers menu.c registers) from `menu-tune.txt`, read again when it changes; the panel's input and its file writes. Section "Live tuning". |
| `menu_garage.c`, `menu_garage.h` | The Garage: the game's garage scene over the running race (backdrop, stand, light, the machine turning), the build edited live, saving, the race block on leaving, the music's level. Section "The Garage". |
| `menu_garage_rows.c` | The old placeholder page's value words and steps; only Solo -> RACE's MACHINE row still steps through it. |
| `menu_garage_ui.c` | The Garage's stations (section "The Garage's stations"): the frame, CHOOSE, PARTS, PAINT, EMBLEM (greyed), SETTING. |
| `menu_garage_shop.inc` | The Garage's SHOP station (included by menu_garage_ui.c; section "The game's progression"). |
| `menu_progress.c`, `menu_progress.h` | The game's progression: the record (the game's own save file in the data folder), the locks, buying, the .gci import. Section "The game's progression". |
| `menu_titleart.c`, `menu_titleart.h` | The game's own title art on the title view: its logo, PRESS START and copyright lines read from the player's disc and drawn where its title module draws them; the logo also as the main page's title. Sections "The title screen", "The main page's logo". |
| `menu_pres.c`, `menu_pres.h` | Presentation memory: 38 MiB at 0x81A00000 outside the game's heaps, one block shared by every arena, in zones (the menu's, the Garage's, a lease per race), allocated by the game's own heap code (its allocator words swapped in while a loader runs). Section "The Garage"; app/README-instances.md. |
| `menu_tune_panel.cpp` | The F1 panel: Dear ImGui 1.91.9b as vendored with Aurora (`IMGUI_DIR`, default `D:\FZero\aurora-r3\aurora\deps\imgui-src`), one C++ unit. It lays out the panel only; menu_gx.c draws its triangles. |
| `menu_gx.h` | The draw layer's interface for pages and overlays: images, fills, lines, the colour wheel, clipping, 3D tiles, hit regions, triangle lists. Section "The draw layer". |
| `menu_gx_imgui.h`, `menu_gx_imgui.cpp`, `menu_imgui_config.h` | Dear ImGui's draw data into menu_gx (the flattening any ImGui unit uses); the test page's ImGui part; the ImGui switches every unit shares (ImGui itself is compiled once, in menu_tune_panel.cpp). |
| `menu_gx_test.c` | The draw layer's test page (`MENU_GX_TEST=1`): every primitive in a cell over the menu. |
| `menu_ui.h`, `menu_ui.c` | The online screens' parts (section "Text entry, the on-screen keyboard and scrolling lists"): text in 1080ths, word wrap, shapes and clips, CPU clipping in a turned plane, hold-to-confirm, text fields, the pad's on-screen keyboard. |
| `menu_ui_list.c` | Scrolling lists (eased, pad/wheel/drag, paging, stick to the newest), every list's scroll bar (section "Scroll bars") and the chat history. |
| `menu_ui_test.c` | The text entry test page (`MENU_TEXT_TEST=1`): three fields, the keyboard, a chat of 500 lines, a turned roster. |
| `menu_picker.h`, `menu_picker.c` | The course picker's piece over a page (section "The course picker"); with music in it Course & Music (section "The demo picker"): Y on the main page, the course and the track of the demo. |
| `menu_coursepick.h`, `menu_coursepick.c` | The course picker (section "The course picker"): the one way a course is chosen; its cards, a line a venue, each course's track in 3D. |
| `menu_nowplaying.h`, `menu_nowplaying.c` | Now playing: the small piece at the top's middle of every menu page with the track that plays (section "Now playing"). |
| `menu_trackmap.h`, `menu_trackmap.c` | A course's track in 3D on a card, from its own course file (section "The track on a course card"): Course & Music's COURSE tab. Its tracks read ahead (`trackmap_prepare`, each menu frame: a card has its track from its first frame). The course pick's and the lobby vote's tile (menu_coursepick.h `cpk_tile_draw`) draws it. |
| `menu_confirm.h`, `menu_confirm.c` | A yes/no question over the menu (section "A yes/no question"): EXIT's, and any page's that asks one. |
| `menu_online.h`, `menu_online.c` | The online pages (section "Online: Join, the lobby and chat"): the Online page's words, the lobby's data and acts (the page itself: menu_lobby.c), the machine choice, the one chat log for the chat box; the view the program fills from the lobby link. |
| `menu_tags.c` | The name tags over the other racers' machines in a race, drawn first in the HUD's pass (menu.c menu_hud_piece: under the game's HUD and ours), each pixel tested against the world's depth at its anchor's (a wall hides it; a mode's tag at the nearest depth) (app/app_tags.h decides which, where, how big and how strong, and holds every number of the look): a soft dark backing with round corners and a small point, the name in MENU_UI, a mode's word above it; each tag under its flat slot's mark so a picture between moves it with its machine. |
| `menu_replays.h`, `menu_replays.c` | The Replays page (section "Replays"): the list in groups by date, the tabs, the details, rename, delete, play; the view the program fills (app/app_replays_list.inc). |
| `menu_replaybar.c` | What is drawn over a replay of the Replays page while it plays (section "Replays"): the scrubber's bar, the race order, the racer card, the course and camera. |
| `menu_social.h`, `menu_social.c`, `menu_social_test.c` | The chat box (section "The chat box"): one log of Lobby and Global lines in the corner, the name menu, the race's chat above the course map; a made-up lobby for tests. |
| `menu_setrow.h`, `menu_setrow.c` | The setting rows (section "Setting rows"): the one switch, choice, stepper, slider and range of every page, their look and what the buttons and the pointer do. |
| `menu_modepick.h`, `menu_modepick.c` | The mode picker (section "The mode picker"): the modes' list under BUILT-IN and YOURS, a mode's head, its rows handed over as setting rows; a filter per caller. |
| `menu_practice.c` | Solo -> PRACTICE (section "Practice"): the mode picker on the left, the mode's rows, the course, the machine and START on the right. |
| `menu_custom.h`, `menu_custom.c` | Online -> CUSTOM LOBBIES (section "Custom lobbies"): the browser, the create face, the host's Edit rules over the lobby's page. |
| `menu_quick.h`, `menu_quick.c` | Online -> QUICK PLAY (section "The Quick Play page"): the owner's layout B3, the hero card with the live lobby view, its facts and RACERS, and OTHER LOBBIES. |

## The interface (menu.h)

```c
int  menu_init(sim_arena *a, const menu_config *c);   /* once, after the arena holds the race; 0 = ok */
void menu_input(uint32_t held);                        /* each frame: MENU_BTN_UP/DOWN/OK/BACK held now */
void menu_update(double seconds);                      /* each frame: the motion clock */
void menu_view(void *user, uint32_t viewport, int after);  /* gfx_set_view_hook(menu_view, 0) */
void menu_overlay(void *user);                         /* gfx_set_overlay_hook(menu_overlay, 0) */
int  menu_active(void);
void menu_get_state(menu_state *out);                  /* page (0 main, 1 Solo), hover, moving */
```

`menu_config` has three fields:

- `font_dir`: the folder with `SairaCondensed-ExtraBold.ttf` and `SairaSemiCondensed-SemiBold.ttf`. In the launcher
  these are under `net/src/Launcher.App/Assets/Fonts/`; a delivery folder ships the two files plus OFL.txt.
- `seat`: the followed machine (0).
- `demo_course`, `demo_music`: the demo picker's choice as kept (section "The demo picker"). The status line under the
  main page's list ("Now racing · <course>", menu_set_status) is gone (owner 2026-11-15: "No point in keeping that
  little thing"), with its tuning numbers (`status.*`) and `--menu-status`.

The menu over a course switch (2026-11-14): the game's fade is its own full-screen quad (fn_8006CDA8 -> fn_8006CE44,
alpha from fn_8006CE1C), drawn in _prolog's loop before fn_1_9E1D0, so before the overlay hook: the menu is drawn over
it and stays at full brightness (measured on the 4090: the title's white and the plate's green stay 255 through all
30 fade fields). What did go wrong: the new course's first field (the go) has no view of ours (the view hook does not
override), and the overlay drew nothing, so the menu blinked out for that field. The overlay now draws on such a
field too, from the last view's camera (the menu is placed in the machine's frame; it needs no world view); before
the first view it still draws nothing. The loader's ~110 fields between run no overlay at all (stream bytes equal
within one menu frame, same seed, before and after).

### The gfx hooks (native/gfx, in this branch)

`gfx.h` / `gfx_frame.c` have three additions:

- `GFX_VIEW_BEFORE` (2): the view hook is also called before `fn_1_5948(i)`, where the camera record can be rewritten.
- `gfx_set_overlay_hook()`: called after `fn_1_9E1D0` and before `fn_8006FEFC`, on the arena stack. What it draws
  lands in that frame's picture.
- `gfx_hud_hidden()`: a presentation switch that hides the game's own HUD layers; its ONE owner (render1-vk144,
  app/app_hud.h) answers it once a frame at the shown race's drawing's start from the program's state (the menu over the
  race, the lobby's column, a scene load's hold, the drive's speed alone): nothing else writes it. It covers these layers:
  - The per-viewport HUD (timer, energy, speed): the joined program's app-sites.tsv row has `fn_1_37AA8`'s HUD
    test ask `gfx_hud_hidden()` beside the game's byte G+0x10 (gfx_draw_frame does the same). The menu writes no
    game memory for it: G+0x10 and the bytes beside it are race state the step reads between the view hooks (a word
    store there cleared 0x3C12 and `fn_1_3EF14` zeroed the race state each frame: native/app d1d2e07e).
  - Four more layers run as draw tasks or layers that also move their own state and start sounds, so they still run
    whole (skipping the banner task faulted the sound at about frame 1300):
    - the face board `fn_1_D27B8` (the racers' portraits: the green blob behind ONLINE at 900 was one);
    - the banners `fn_1_15C36C` (BOOSTER OK, lap, FINISH);
    - the message layer `fn_1_C6F8C` (the rivals' rings down the left edge with their places, the time HUD);
    - the font queue's drawing `fn_1_4FD64` (the 2D packets: the rings' black discs, the banners' texts).

    `gfx-sites.tsv` rows open a span over each, ended on every return by a cleanup variable. Inside the span the
    colour and alpha writes are off (`GXSetColorUpdate`/`GXSetAlphaUpdate`, put back after). The game's cache of
    both (lbl_801A6D38 +0xEC/+0xED) stays true. The font unit's display list `fn_1_545B8` is left alone: it draws
    Casino Palace's big screens and the machines' jet flames.

  The joined program needs its tree generated with these rows (port/native/app/gen_tree.sh reads gfx-sites.tsv).

### The per-frame flow

Each frame, the overlay and view hooks do the following:

1. `menu_view(BEFORE)` saves viewport 0's camera record, then writes into it:
   - eye, target and up;
   - both view matrices;
   - fovY (the prototype's 35 mm lens over the record's aspect);
   - the chase camera's kind (+0xA8) = 2, the game's own camera after the goal (it looks at the machine from
     outside). At 0 the draws take the followed seat's own-view forms: the burner (fn_1_98F28) draws its flames with
     no depth test, which showed them through the body from the front and side (owner, 2026-11-14). Some other
     own-view effects (sparks, speed streaks) switch to their spectator forms too, as after the goal. The demo's
     trace is unchanged (2200 frames, 1251 steps: byte-equal).

   It also hides the race HUD (gfx_hud_hidden, the HUD's one answer: a switch of gfx's, never the game's HUD byte G+0x10, whose word holds the race state the step reads) and sets the 2D-layers-off byte 0x801A66BB. From this, the game's own `fn_1_5948` builds the
   view, the projection and the culling.
2. `menu_view(after = 0)` adds the lens shift to the stored projection (0x8019F008[2] = 2 × shift) and resends it.
3. `menu_overlay` runs the passes in this order:
   - Copy the race whole (sharp).
   - Draw the words white on black as the backing's mask (the plate and the dot left out; the hovered word, black on
     the plate, gets none), then blur it a little at full size.
   - Put the race back and lay black under the words by the mask.
   - Draw the menu.
   - Restore the GX state: the TEV, ksel and cmode shadow registers are resent, the VAT slot and the dirty flags are
     put back, then `fn_80072808` invalidates the game's GX cache and `GXInvalidateTexAll` runs.
   - Fog: our passes clear BP 0xF1's fog select on the hardware only (menu_gx.c fog_off, from gfx's
     `gfx_shown_fog`) and the game's value is sent back with the rest; never the game's own fog switch and its cache,
     which a course without fog leaves saying "off" over the boot's select 4 (the menu's pipelines in that fog,
     skipped after a cut while they compiled: app/README.md "The menu after a cut to a course without fog").
   - Put the camera record and the HUD switches back. The game's next step sees its own camera.

Memory: 243,200 bytes (atlas plus texture objects) are taken from the top of the largest free heap cell, once, at
init. The copies are Aurora copy textures keyed by address; they write nothing to RAM.

### Joining it into native/app and native/win

`git merge-tree` shows no conflicts with native/app (dc15b011) or native/win (c354b327).

1. **Build:**
   - `gfx/build.sh` now compiles `menu.c menu_font.c menu_gx.c` into `OUT/menu/`, lists them in `objs.txt` and
     `own.txt`, and builds gfxrun with `-DGFX_MENU`.
   - The app builds compile gfx's sources from their own `GFX_SRC` list (`app/build.sh`, `app/build-win.sh`). Add a
     `MENU_SRC="menu.c menu_font.c menu_gx.c"` list beside it, compiled the same way with
     `-I "$N/menu"`.
   - All four files compile for `x86_64-pc-windows-msvc` with `tools/win-toolchain.sh`'s flags (checked
     2026-11-14), and native/win's audio already links SDL3.
2. **Init:** where the program calls `gfx_init`, follow it with:
   ```c
   menu_init(&arena, &(menu_config){.font_dir = FONTS, .seat = 0});
   gfx_set_view_hook(menu_view, 0);
   gfx_set_overlay_hook(menu_overlay, 0);
   ```
   (Since native/input the joined program's buttons come from app/app_input.c, app_input_menu_buttons.)
3. **Per frame:** before the step and drawing, after the SDL event pump:
   ```c
   menu_input(app_input_menu_buttons());
   menu_update(dt);
   ```
   `dt` is the real frame time in seconds.
4. **The demo race** is branch `native/demo-race` (`sim_demo.c`, see `port/native/sim/README.md`, "The demo race":
   race block laps 0, type 3, Restore, flow 1, seat 0's "the AI drives" record, and the watchdog). Two of its points
   matter here:
   - Keep the game's pad at rest while the menu shows. The menu reads SDL itself.
   - Leave seat 0 followed: the menu follows `sim_img_machine(seat)`.

   No mode engine is needed.

## Live tuning (menu-tune.txt and the F1 panel)

For the owner: the menu's look and motion can be changed while the program runs, with no rebuild.

- **The file**: `menu-tune.txt` beside `piconet-native.exe` (or the path in `MENU_TUNE`). With no file the menu is
  exactly as built. Each line is `name value...`; `#` starts a comment; colours are `#RRGGBB` or `#RRGGBBAA`; times are
  seconds. A line left out keeps its default. The program looks at the file four times a second and reads it again
  when it changes (its log says `menu tune: read ... at menu frame N`), so editing it in Notepad and saving is enough.
- **The panel**: press **F1** in the program's window (it is hidden until then; F1 again hides it). It shows every
  value as a slider, a drag (the camera and place vectors) or a colour picker, grouped like the file. The mouse drives
  it; Ctrl+click a slider to type a number. An `x` beside a value puts that one back to its default; "Reset all" puts
  every value back. Edits show at once and are written to the file 0.3 s after the last change ("Write the file"
  writes it now), so the file always holds the panel's state; to keep a look, keep the file. The menu's own keys keep
  working while the panel is open (not while a number is being typed).
- **To start a file**: open the panel and press "Write the file": it writes every value, each with a comment saying
  what it does.

What is tunable (the defaults were the constants bit for bit at native/tuning; menufb changed the title's, the Solo
list's and added the follow and anchor values, below):

| Group | Names |
|---|---|
| `text`, `plate`, `size` | `text.lean_deg` 12; `plate.lean_deg` 15, `plate.soft` 0.012; `size.idle_scale` 0.8 (the size order) |
| `camera` | `camera.lens_mm` 35 (the menu camera's lens) |
| `motion` | `fold_deg` 88, `title_slide` 2.2, and the timeline in seconds: `hover` 0.12, `press` 0.2, `enter` 0.1, `stagger` 0.02, `shut` 0.15, `gone` 0.0667, `open` 0.2, `orbit_at` 0.1, `orbit` 0.5, `open_at` 0.2, `title_in` 0.4333, `title` 0.32 |
| `ease` | `ease.out` 0.2 0.8 0.2 1 (D's EaseOut), `ease.orbit` 0.5 0 0.2 1 (cubic-bezier points), `ease.leave_pow` 2.4 |
| `spring` | the press spring: `dip` 0.06 at `dip_at` 0.25, `over` 0.03 at `over_at` 0.6 (shares of `motion.press`) |
| `colour`, `backing` | Direction D's tokens `colour.white`, `colour.dim`, `colour.accent`, `colour.black`; `backing.halo` 0.72 (the letters' dark backing; `MENU_HALO` still overrides it) |
| `main.*`, `solo.*` | per page: `camera`, `look` (x y z), `shift`; the list's `list_at` (x y z), `list_turn` (50 / 48), `list_scale`; `row_gap`; `word_size`, `word_at`, `word_dz`; `desc_size`, `desc_at`, `desc_dz`; `plate_h`, `plate_pad`; `follow` (1 smoothed, 0 fixed to the machine); a page with a title (main): `title_size`, `title_at`, `title_turn`, `title_scale`, and main's `logo` (the game's logo: its width, 0 turned or 1 flat); a page opened from another (solo): `anchor_at`, `anchor_turn`, `anchor_scale` |
| `follow` | the camera's follow (since 2026-11-14 menufb): `pos_s` 0.025, `turn_s` 0.25 (pitch and roll), `yaw_s` 0.1 (heading), `max_off` 0.4, `max_turn` 60, `max_drop` 0.15 |

How it is built:

- menu.c reads its numbers through `MT` (menu_tune.h) where it had constants (`#define T_HOVER MT.t_hover` and so on)
  and registers its pages' fields (`menu_tune_pages`, their present values the defaults). The file's numbers are kept
  as doubles and made floats only at the end (the spring's and the angles' derived values in double first), so every
  default equals the old float constant exactly (checked by a host test, scratchpad `tuning/t_tune.c`).
- The panel is drawn into the game's picture through menu_gx.c, like the menu (so the renderer's captures show it;
  no Aurora change): Dear ImGui's triangles with its font (Saira Semi Condensed, from the menu's font folder) as an
  I8 texture in a block of the game's heap taken when the panel first opens (64 KB), each vertex scaled from the
  window's pixels onto the EFB (the picture fills the window), each clip rectangle a scissor.
- Input: the program's window (app_window.c) passes F1, the mouse, the wheel and the editing keys to menu_tune.c; while
  the panel is open the pointer is the plain one and never hides at rest (app/README.md, "The pointer"). Without a window (tests) the panel lays itself out for
  1920x1080.
- On Windows the program's own functions use SysV's convention (tools/winabi.py). The panel unit is compiled as a plain
  Windows C++ object outside that rewrite; it calls none of the program's functions, and the program calls its two
  functions through `SIM_HOSTCALL` pointers, a struct pointer each. Its C library calls go to the C runtime's DLL
  (dllimport), and its sort is its own (the tree defines `qsort`). ImGui's SSE paths are off
  (`IMGUI_DISABLE_SSE`: the MSVC intrinsics headers would leave them as calls to link). It writes no imgui.ini.
- Build: app/build.sh's `MENU_CXX` and `CXXFLAGS`, used by build-win.sh and tools/fastbuild.py (both targets).
- Test switches: `MENU_TUNE=PATH` (another file), `MENU_TUNE_PANEL=1` (the panel open from the start),
  `MENU_TUNE_WRITE=PATH` (every value as it is at the start written to PATH, not watched).

The checks (2026-11-14, Windows, RTX 4090, hidden and muted, lockstep, `AURORA_TEST_PICTURE_SUMS` over every frame,
the demo pinned to course 16, script: hover down/down/up/up, open Solo, hover, back, open Solo again; runs in
`D:\FZero\tuning-runs\`, scripts in the scratchpad's `tuning/`):

- **Defaults are unchanged**: the d156a0e8 program (`c-d156`), this build with no file (`c-nofile`) and this build
  with a file holding every default (`c-defaults`, 75 values read): all 891 pictures equal frame for frame (884
  distinct pictures, so the motion is covered). Two runs of one program are equal too (`c-base`, `c-base2`).
- **Reload mid-run** (`c-reload`): the file edited about 6 s into the run (`colour.accent #FF3D3D`, `main.list_turn
  30`); the program read it at menu frame 776; the renderer's captures show the green plate and dot at copy 750 and
  red, with the list turned 30 degrees instead of 50, from copy 800 on (`tuning/reload-750-vs-800.png`).
- **The panel** (`c-panel`, `MENU_TUNE_PANEL=1`): drawn in the captures (`tuning/panel-open-copy420.png`); compared
  with `c-nofile` at the same copies only the panel's rectangle differs (the race and the menu are unchanged).

## The camera rides the road (menucam, 2026-11-14)

The owner (2026-11-14, after trying 7464895f): "the smoothness I think is really with the road itself. It jumps around
[...] this is a fast game that will bounce around, but we just need to find a way to make the camera feel smooth while
watching in this perspective even with really fast movements."

- **Why the road jumped.** The follow (below) smooths the machine's body frame, but the camera was still placed in it:
  every hover bounce, body tilt and hit of the machine moved the camera, so the road around the machine moved in the
  picture. Measured against the road under the machine (its point and normal, below), menufb's camera's height
  wobbled 0.061 units rms and the road's pitch in the picture 0.35 degrees rms (seed-1 demo, Drift Highway).
- **What it rides now** (`menu_road_*` in menu_follow.c; `road.on` 1): a frame built from the road at the machine,
  read from the game's own memory, nothing written, no game code re-made:
  - its **up**: the road's normal under the machine, the ground query's (`fn_1_27E34`: M+0x1BC, its point M+0x1D4,
    and M+0x1C8 = 20 less the height, 0 with no road within its reach, the point and normal then left as they were).
    It is the surface's own normal, so pipes, cylinders, the half pipe and loops need no case of their own: in a pipe
    it points at the axis, on a cylinder away from it. High over the road (a jump, a fall across a pipe) the
    machine's own up is taken instead, blended by the height between `road.h_lo` (2) and `road.h_hi` (12 Blender
    units), and wholly with no road in reach: the landing then needs no turn of its own (the first try switched at
    the landing and jolted 19 degrees a picture);
  - its **heading**: the course's forward at the machine's place (the progress record P = [M+0x49C]: its first 0x80
    bytes are `fn_1_8A1B4`'s copy of the track query's result at the machine's place, `fn_1_18784`'s record: +0x00 the
    course frame's matrix, +0x44 its point, the road's middle or a pipe's axis, +0x50 the forward, +0x5C its up,
    +0x7C the kind, 0x02000000 a road, 0x01000000 a pipe, bit 0 a cylinder, 0x00800000 a half pipe), turned by
    `road.heading` (0.5) of the machine's own heading against it. It never flipped in six courses. At 0 the course
    alone (the machine turns in the picture with its drift, up to ~25 degrees); at 1 the machine's. The course's
    forward is the road at the machine's place, so a bend is followed with no lag; a look-ahead was not needed;
  - its **place**: the machine's, less the wobble of its height over the road (the height smoothed, `road.height_s`
    0.25 s, the bounce taken out at most `road.max_off` 0.4 units, fading over `road.air_s` in the air).
- **Smoothing**: the frame's turn by a critically damped tracker as the follow's (pitch and roll `road.turn_s` 0.2 s,
  heading `road.yaw_s` 0.6 s; no lag at a steady turn rate, so a loop or a pipe's circle is followed on average
  exactly), sub-steps of 1/960 s, so 60 and 240 pictures a second give the same camera. Tried and dropped: two
  trackers in a row (rings), a saturated error (could not catch up: 120-degree jumps).
- **The floor**: the eye kept `road.floor` (0.5) over the road's plane under the machine. menufb's lift (against the
  rigid camera) is not used while riding the road: the camera no longer drops into the road with the machine's tilt.
- **Numbers** (an offline model over a MENU_DEBUG=2 log of menufb's camera, the same race; the model and the C agree
  within 0.03 units and 0.01 degrees on the program's own logs): the camera's pose against the road under the
  machine, wobble = what changes faster than ~0.15 s (rms), old -> new, and the rigid camera for scale:

  | Course | eye height (units) | road pitch (deg) | road roll (deg) | camera turn change a picture, deg rms (p99) |
  |---|---|---|---|---|
  | 14 Drift Highway | 0.061 -> 0.012 (rigid 0.089) | 0.35 -> 0.055 (0.61) | 0.24 -> 0.054 (0.65) | 0.28 (1.00) -> 0.10 (0.34) |
  | 1 Twist Road | 0.072 -> 0.026 | 0.39 -> 0.105 | 0.28 -> 0.109 | 0.30 (1.03) -> 0.11 (0.26) |
  | 9 Half Pipe | 0.099 -> 0.037 | 0.41 -> 0.18 | 0.37 -> 0.17 | 0.21 (0.80) -> 0.08 (0.27) |
  | 8 Loop Cross | 0.107 -> 0.059 | 0.53 -> 0.33 | 0.47 -> 0.35 | 0.23 (0.96) -> 0.21 (0.31) |
  | 13 Long Pipe | 0.081 -> 0.040 | 0.41 -> 0.24 | 0.43 -> 0.25 | 0.45 (1.73) -> 0.26 (0.85) |
  | 15 Cylinder Knot | 0.100 -> 0.065 | 0.54 -> 0.40 | 0.53 -> 0.43 | 0.34 (1.42) -> 0.20 (0.70) |

  At 240 pictures a second (the pictures between blended as app_hfr.c's blend_view) the camera's turn change is a
  quarter of these per picture for both. On curved courses (pipes, the cylinder, loops) the road's own normal under
  the machine moves with the machine's sideways jolts, so less is gained there. Loop Cross has one step of 18 degrees
  in the road's normal (a kink, view 1660 of that run): max 5.7 degrees a picture there, the rest smaller.
- **High refresh**: `menu_view_at` (menu.h) makes the camera of a picture between two true pictures: `camera_make`,
  the code of a true view, on a copy of the camera's state, so called with the next step's pose and road words at the
  real time it gives exactly the next view (`MENU_VIEW_AT_CHECK=1`: 1499 of 1499 views equal, difference 0). The
  menu's maths that blends poses (the page blend between the rigid and smoothed frames) is to move onto the core's
  `hfr_blend` once its C wrapper exists.
- **The race is untouched**: trace.csv and .states byte-equal with the camera live (native/dev 051ce414 vs this),
  menu on, script through Solo and back (1682 steps), and on course 13 (Long Pipe).
- `road.on 0` in menu-tune.txt (or the F1 panel) gives menufb's camera back, for comparing.

## The camera's follow (menufb, 2026-11-14)

The owner (2026-11-14): "the camera moving so rigidly makes the menu look too shaky. So maybe some blending/smoothing
would be good, but when it moves to certain other menu items, like the Garage, then that should go away".

- **What shook.** A follow log (`MENU_DEBUG=2`: one `menu: follow` line a view with the raw and the shown frame, and
  a `menu: floor` line with the floor lift below) of
  the demo (seed 1, Drift Highway, 1682 views) shows the body's matrix with a constant pitch and roll jitter of
  +-0.3 to 0.6 degrees that changes sign every frame, hits that roll it 4 to 6 degrees a frame, and landings that
  pitch it 11 to 16 degrees a frame for a few frames. The rigid camera put all of it into the background: its turn
  changed by 1.20 degrees a frame (rms; p99 4.25, max 11.2). The place jolts too (landings, side hits), but a place
  jolt moves the far world little, while a turn moves all of it.
- **What it does** (`menu_follow.c`): two critically damped trackers, `x' = v + 2a e, v' = a^2 e` (a double pole at
  -a = -1/tau, a velocity estimate of its own): one on the place, one on the turn (a quaternion; the error as a
  rotation vector, its part about the machine's up axis with `yaw_s`, pitch and roll with `turn_s`). A machine going
  straight or turning at a steady rate is followed with no lag; faster changes are let through less. Driven by the
  menu's clock (the host's, or a field a frame under lockstep and for scripts), cut into equal sub-steps of at most
  1/960 s with the target moved along from the last raw frame: 60 and 240 pictures a second give the same camera
  (host test: 0.07 at most, units or degrees, through a hit). A jump of more than 60 Blender units (a course switch,
  a respawn), a turn of more than 1.5 rad between two raw frames, or a gap of more than 0.5 s without a view starts
  afresh. What is shown is held softly (tanh) within `max_off` (Blender units) and `max_turn` of the machine.
- **The choice** (offline over that log, `scratchpad menufb/sim.py`, then the same numbers from the C code): the
  place is followed nearly rigidly (`pos_s` 0.025: longer places the machine off its spot in curves, the lateral
  acceleration's lag, and helps the background little), the turn smoothly (`turn_s` 0.25 for pitch and roll, `yaw_s`
  0.1 for the heading, which is steering more than shake and lagged 13-15 degrees in a hairpin at 0.25). Result over
  the run: the background's turn change 0.245 degrees a frame rms (p99 0.97, max 3.65), a fifth of the rigid
  camera's; the machine's place in the picture off its spot by 0.158 units on average (max 0.4, the limit); the
  turn off the machine's by 4.3 degrees on average (the shake it no longer follows), more in jumps and hits.
- **Per page**: `page_t.follow` (`main.follow`, `solo.follow`) is 1 (smoothed); 0 is the drawn matrix exactly (the
  old camera, unchanged bit for bit) for a page whose background is the machine's own (a Garage page: the game's own
  garage over the running race, live edits on the machine). Between two pages it is blended along the orbit. The
  trackers run on every view, so a page that turns it on finds them warm.
- **The camera's floor.** The menu's camera sits low beside the machine (1.28 Blender units over its floor, 8.7 out),
  and the rigid one is already inside the road or a wall now and then (seed-1 demo: 3 of 398 pictures, copies 1164,
  1168, 1496: a dark picture). A lagging pitch made it worse (9 of 398, copies 1148-1172 dark for half a second, on
  the way up a bank). So the eye is lifted back where it sits more than `follow.max_drop` (0.15) below the fixed
  camera's place along the machine's up, the lift smoothed (up in 0.04 s, back in 0.3 s; a lift that followed every
  frame brought back half the shake), the look point kept: 4 of 398 dark. With it the background's turn change is
  0.355 degrees a frame rms (p99 1.43) by the offline model, still under a third of the rigid camera's. A real fix
  (a camera that keeps out of walls) is not done.

## The anchor: the chosen word stays on the left (menufb, 2026-11-14)

The owner (2026-11-14): "If you're going to move the submenus more to the right then it should show the item you
selected on the left still."

- Opening Solo: the main page's other rows and its plate fold away as before; SOLO stays where it stood, turns white
  as the plate goes, and is the page's anchor. The Solo rows sit to its right (`solo.list_at`), the first on its line
  (a cascade), and swing open as before. The anchor's place is `solo.anchor_at` / `anchor_turn` / `anchor_scale` in
  the Solo camera's frame; by default SOLO's own place on the main page, so it holds still on the screen while the
  world orbits behind it. A future page opened from another row glides its word there with the orbit's easing.
- The anchor is full white with no plate, and the largest word on the page: in Direction D the green plate marks
  only the hovered row of the list in use, so a second (or dimmer) plate would read as a second focus; the size and
  the place say "where you are".
- The Solo page's separate title is gone: the anchor says SOLO, and two SOLOs on one page said it twice.
- Back runs the same backwards: SOLO and the main page's plate are held in the camera's frame while the other main
  rows swing in with the orbit (each page stands in its own camera's frame), the word turns black as the plate opens
  under it, and the main page's row takes it back at the end. Timings unchanged.
- Options and the Garage draw their own anchor word (OPTIONS / GARAGE at `GUI_ANCHOR_X/Y`) at rest; during the change
  draw_anchor's gliding word is the only one. Owner 2026-11-15: "When I click Options, Options already exists in the top
  left": Options' panel is open at 0.4 s and its fixed word showed then, while the glide lands at 0.6 s; opt_draw now
  takes `word_at_rest` (menu.c passes `!M.tr_on`). The Garage's fixed word waits for its rows (0.92 x the 1.1 s sweep
  + 0.2 s = 1.21 s), well after the glide lands, so it shows no early second word and is left as is.

## The rows fit the picture (menufit-1, 2026-12-06)

The owner (2026-12-06, a picture of the main page with EXIT focused): "This is too low and gets cut off." The rows
stand in the page's camera's frame, and the menu's lens fixes the width seen (`TAN_HALF_HFOV` over the aspect), so how
much of a list the picture's height holds depends on the picture's shape. The main page's seven rows (`rows_low` 2,
below) hung EXIT's plate 1.44% of the picture's height under its foot at every 16:9 picture: 21 pixels of 1440, 16 of
1080, 10 of 720 (the tree's rects; a model of these transforms matched every rect not cut to 4 digits). The picture is
16:9 or 4:3 whatever the window (Options' Aspect ratio; a window of another shape shows it with bars), so every window
a player has (2560x1440, a Steam Deck's 1280x800, 21:9, a 4:3 screen) showed it; the 4:3 picture held it (EXIT's foot
at 0.886).

The rule (`menu.c` `rows_fit`, `rows_fit_apply`), for every page laid in rows, whatever its row count:
- The room: from Now playing's box (`mnp_box`: the top left's, reserved on every screen) to the hint row (y 1030, 52
  high: every page's), keeping from each the 24 (1080ths of the picture's height) that pieces keep from the hint row
  (`PIP_BOTTOM`). Every row's plate, as it stands when that row is focused, must lie in it.
- A list the room holds stays where its page lays it (its `list_at`, gap, `rows_low`): 4:3 and the two-row pages are
  unchanged. One it does not hold is moved in, along its own up axis, just enough. One taller than the room is also
  made smaller, about the list's place, until it just fits: the main page at 16:9 (its rows, plate and words about
  5% smaller; the list from under Now playing to above the hint row).
- Applied in the list's frame after its scale, so the rows, the plate, the words, the pointer's boxes, the tree's rects
  and an anchor's start (`row_word_rel`) all follow. A child page's anchor place (`anchor_at`, the number that was the
  main page's first row's place) is not moved: the chosen word glides there from wherever its row stands, as every row
  but the first always did.
- Test: `driver/tests/tree/test_rows_fit.py` (the main page with each row focused, ONLINE, CREATE; the owner's
  screen, a Deck's window, 21:9, a 4:3 window, the 4:3 picture): rows inside the picture, clear of Now playing and the
  hints. It failed before (EXIT at 1.0).

## EXIT (owner 2026-11-15: "we need a quit option", named EXIT)

- The main page's last row, under OPTIONS. The five rows above stay where they stood (`rows_low` 1: EXIT hangs below
  the list's middle, so SOLO's place and the Solo anchor's are unchanged). Since CREATE, `rows_low` 2; since
  2026-12-06 the list is fitted into the picture ("The rows fit the picture"), which moves it when it hangs out.
- A press asks, with the yes/no question below (owner 2026-11-15: "It should just ask you if you're sure, and then you
  select YES or NO"; the earlier EXIT then EXIT? was "weird"): "EXIT THE GAME?", NO chosen. YES closes the program the
  way the window's close button does (menu_exit_take -> app_menu.c's exit_ask -> app_window_closed: the frame's end in
  app_main.c); NO, Back or a click off the question keeps it open. The row's word stays EXIT.
- Tests: a hidden run without a script, or a script's random clicks (?N), never close (logged instead); a script's own
  presses do (`menu: EXIT chosen: the program closes`, then "the window was closed").

### A yes/no question (menu_confirm.c, exitconfirm 2026-11-15)

One small piece any page can ask through (menu_confirm.h): `mcf_ask(id, "QUESTION?", now)`, then while
`mcf_asking() == id` the page gives it the buttons (`mcf_update`, MCF_YES or MCF_NO once) and it takes the pointer
(menu.c's menu_pointer_at and menu_click route to `mcf_pointer_at` / `mcf_click`); menu.c draws it last (`mcf_draw`,
flat). EXIT is its first user; leaving a lobby can be the next.

- Look (Direction D): the race and the page step back under a black veil (50%); a black leaning slab (the plate's
  lean) in the middle, as wide as its words need, with the question in the display face, pure white, and the two
  choices under it drawn as the main page's rows are: the chosen word whole and black on the green plate, the other
  white at 0.84 of its size. The plate slides between them (120 ms, EaseOut). The slab opens from its left edge as
  Options' panel does (200 ms) and shuts the same way (150 ms); reduced motion: no movement. The control line
  (A Choose, B Back, the device's glyphs) stands where X Drive stands, which hides meanwhile.
- Input: A takes the choice; B is NO; left/up chooses YES, right/down NO. The pointer: moving onto a choice moves the
  plate there, a click on it answers it, a click on the control line's A or B is that button, a click anywhere off the
  slab is NO (on the slab itself nothing). Hit items 0x4000.. (the pages' are 0x100.., the Garage's 0x2000..,
  Options' 0x3000..).
- The log says `menu: asks "EXIT THE GAME?" (NO chosen)` and `menu: "EXIT THE GAME?" answered NO|YES`.

## The pointer's hover (mousehover, 2026-11-15)

The owner, on mouse and keyboard: no feedback when the mouse is over an item, and only the word (SOLO) took a click,
not the green box around it. Both are fixed once, in the shared path every page's pointer goes through.

- **Hit areas: one box per item, the one it shows when focused.** The draw layer's regions (`menu_gx_hit_*`) are what
  the pointer reads, so each item's region is now the whole visible box, the same focused or not (no jitter at its
  edges): the pages' rows (main, Solo, Online, Quick Play, the race's options) register the plate's own leaning shape
  on their row (menu.c `draw_page`: as wide as the row's words and the plate's pad, `plate_h` high), the words' regions
  over it; Options' rows the chosen row's slab whole (label and value, the row's full height: no gaps between rows),
  a value's segments, arrows and bar over it; the lobby's cards to their ring's outer edge; Social's cards to the pad's
  ring; the Garage's stations to their word or bar, whichever is wider (its cells, parts, swatches and shop lines were
  already whole). EXIT's YES/NO and the hints were already their plates.
- **Hover is the focus** (menu.h `menu_hover`): the item the pointer moves onto takes the page's own focus at the next
  update, as the pad's Up and Down give it: the green plate glides to the row (its 120 ms EaseOut), Options' slab
  slides, the Garage's machine or part grows, the card's ring hops, Social's card is chosen. Chosen because the menu is
  pad-first with one focus, as games played with both do (Rocket League, Forza Horizon, Hades: the mouse moves the one
  selection, the pad goes on from it); a separate lighter hover state would leave two marks on the page at once.
  Only a move counts (not the first sample, not a pointer at rest), so a pad player whose pointer rests over an item
  is never taken back to it. The lobby's cards and EXIT's question already worked this way; the lobby now waits for a
  move too.
- **Items with no focus of their own** (the control line's hints, X Drive, Stats, the tabs that are not chosen, L R,
  the Garage's stations, shelves and pilots' column) are toned: the shape they show one tone up (white at 24% over
  it, D's Quick 120 ms EaseOut in and out; `draw_tone`, last over everything), while the pointer shows (moved in the
  last 120 menu frames, or on the Garage's and Options' pages, which keep it shown). The pointer's own look stays
  pointer_active over any item.
- **The tone's shape is the item's** (hovertone, 2026-11-19; the owner: a grey upright box around a leaning green
  tab plate, bigger than it). It was the upright bounding box of the hit region (`menu_gx_hit_box`), so a leaning or
  padded region got a box that neither leaned nor fitted. Now a region may carry a look, the shape its item shows
  (`menu_gx_hit_look`, `m2_hit_look_plate` / `m2_hit_look_rrect` named after the region): the tabs (Options,
  Replays, the picker) their plate's leaning shape where the plate would stand, Stats its pack's plate (round 10).
  The click area stays the region (generous); only the tone takes the look. A region without one tones its own quad
  (`menu_gx_hit_shape`), round 6 when it stands upright (D's chips and buttons), sharp when it leans; drawn by
  `menu_gx_quad_round` inside the region's clip.
- **No tone over an item that shows its focus.** The chosen tab (Options, Replays, the picker), the Garage's chosen
  room, PAINT tab and shop page say so (their hover answers 1). CONTROLLERS' cards, rows and keys (`mctl_hover`)
  and a custom lobby's password question (field, JOIN, CANCEL) take the focus on hover as every other page's rows,
  so their focused one is never toned twice. (The pad page's Layout row has its own hit ids since: its arrows had
  the ids of the rows under it.)
- **Clicks at the release** over the item the left button went down on (app_menu.c `menu_pointer_look`): a press
  carried off the item does nothing. Items that take the press (the Garage's colour ring and bars, a rail, Options'
  sliders, a timeline: menu.h `menu_look_takes_press`, every look from MENU_LOOK_SLIDE on) still act at the press. Social's places the same (the line and the on-screen keyboard keep the
  press: a caret goes where it lands).
- Log: `APP_INPUT_POINTER_LOG=1` adds `menu: frame N: a click on item I of page P (at its release)`; the hover is seen
  in the usual `menu: frame N: page P hover H` lines.

## The title (menufb, 2026-11-14)

The owner: "The Piconet logo kinda being on top of the car looks a bit odd I guess? Maybe it should just be more to the
top right." `main.title_at` 0.71 0.69 -3 (was 0.66 0.6), `title_scale` 0.54 (was 0.62): measured in the renderer's pictures, it spans 77-97% of the
picture's width and 7-18% of its height from the top (before: 73-96%, and 10-24% at 16:9, 20-31% at 4:3). The lens fixes the width seen, so a narrower
picture sees more above and below: the title's height is now kept as a share of the picture's (`title_at`'s y is
16:9's, scaled by 16/9 over the aspect), so at 4:3 (`--screen-normal`) it is not lower and nearer the machine.

## The title screen (nativetitle, 2026-11-15)

The owner (2026-11-15): "There is no PRESS START/PAUSE and the logo. Is it possible to have a start menu playing at the
camera setting the game uses for the attract window? Then when the player presses start it zooms into your vehicle and
shows the normal game menu?" `menu_config.title` (the joined program: app_menu.c `app_menu_title_choose`, once after the
settings are read).

- **Skip title screen** (owner 2026-11-16: "By default, the game should skip the title screen and take you straight to the
  main menu. However, make it an option that you can uncheck."): Options > GAME, `skipTitle` in settings.json, **on** by
  default (no settings too). On, the program opens on the main page over the running demo race (the chase camera, the
  course's music), as `--no-title` did: no title view, Back on the main page does nothing. Off, the title view below.
  Read at the start only (the row's line says "From the next start"). `--title` / `--no-title` override it for one start;
  the log says which: `menu: the main page first (Options' Skip title screen on)` / `menu: the title screen first (...)`.
  publish-dev.sh's start check (a new data folder: the default) starts on the main page and needs that line.

- **The camera is the game's.** The title's rules installer (fze.title.rel fn_8_784) calls fn_1_5370(1, 0): camera
  mode 9, the TV camera (fn_1_847C; its task fn_1_EE44, its record .bss 0xF70, 0x1E0 bytes). The demo's installer
  (sim_demo_rules) now makes the same call while the title shows (`sim_demo_camera(1)`), and the chase camera's
  fn_1_5370(0, 0) otherwise, as before. Set up inside MD_GAME (0x960 = 2), fn_1_EBE4 starts the TV camera in its state
  5: it follows racer 0 (record +6/+8 = 0: seat 0, the player's own machine, as the title follows its racer 0) for the
  whole race and never changes racer (fn_1_FCB0 picks another racer only in camera state 6); it cuts between its five
  shot kinds (record +2) every ~210 steps by the game's generator 0x801A63C0: kinds 0-3 ride with the machine 2-50
  Blender units away (fields 45-55 degrees), kind 4 is the trackside cameras, standing, zooming (fields 13-65), up to
  ~550 units away (MENU_DEBUG=3 logs it each view). Nothing of it is written by us: the title view does not override
  the camera, it only hides the race HUD as the pages do.
- **The switch.** menu_update asks for the TV camera on the title view and its flights and for the chase camera under
  the pages; `sim_demo_camera_switch()` makes the game's own call (fn_1_5370) at a frame's start while the demo race runs
  (MD_GAME, phase 0x28/0x29, no hand-back, not the free camera). The way in switches to the chase camera when it lands
  (the menu's camera overrides either, so the switch is not seen); the way out switches to the TV camera at once. A
  course switch on the title starts the next race with the TV camera from its set-up. Log: "menu: the game's camera is
  now ...".
- **The game's own title** (draw_title, menu_titleart.c; nativelogo, 2026-11-15). The owner: "I don't think it should
  say PICONET, instead that should just be the logo for the game", then "It should look like the original game until
  you press start." Until START the view shows what GX's title draws, from the player's disc (nothing of it is shipped
  or in the repo):
  - **Where it comes from.** The title module's "title" sub-mode frame (fze.title.rel, title.c fn_8_1C90; its .rodata
    0x0-0x34 holds the numbers) queues four font packets: bitmap group 3 picture 2 (the logo's white surround, I8
    584 x 128) at alpha 0.75, group 3 picture 0 (the F-ZERO GX logo, RGB5A3 584 x 128), both centred at x 320 with their
    top at y 120; group 1 picture 2's fourth row (PRESS START/PAUSE, 324 x 24) centred at x 320, top 362; group 1
    picture 0 cut to 250 x 34 (the two copyright lines) with its left bottom at (16, 464), in the left Wide Screen
    group. The font queue draws them far to near by z (3, 2, 1, 0.01), each its texels times white. PRESS START shows
    while the game's frame count & 0x18 is not 0: 24 frames of every 32. The groups' files are main.rel .data
    0xFCD4's records 1 and 3 by the game's language (US disc: bmp_e/bmp_adv.tpl.lz, bmp_e/bmp_advgc.tpl.lz).
  - **The route.** The title module is not in the native program (the generator walks main.dol and main.rel only), so
    its frame cannot run. menu_titleart.c reads the two files whole through the program's disc (menu.h
    menu_game_file: app_menu.c, app_disc.h, the LZ decode app_boot.h, the one main.rel is read with), keeps them in
    presentation memory (pres_alloc, told to the renderer), reads them as the game's bitmap loader fn_1_47AD4 does
    (count, 16-byte headers) and draws the four pictures with menu_gx_image_rect at those places, in that order and
    alpha. The menu's 2D space is the game's 640 x 480 over the whole picture, so each piece is squeezed across as the
    game's Wide Screen squeezes its groups (fn_1_4EDAC: x times 0.75 about the group's anchor, 320 for the centre
    group, 96 for the left), by 4:3 over the picture's shape (0.75 at 16:9, 1 at 4:3): every piece keeps its true
    shape and the game's height, centred pieces stay centred, the copyright stands where the game's Wide Screen puts
    it (titleaspect, 2026-11-15; the owner: "The F-ZERO GX logo on the title screen is stretched to fit the 16:9";
    until then a game unit across was a unit down in the 640 x 448 EFB's pixels: 24% too wide at 16:9, and 7% too
    narrow at 4:3, where they are now the game's own 640 x 480 shape). The main page's logo turned in 3D has its true shape
    from the 3D view; flat (`main.logo` 1) it now takes the same correction. The blink counts the menu's clock at 60 a second (the game's own count,
    lbl_801A66A0, stands still while the menu sets 0x801A66BB). A picture of another size than the retail one, or a
    file the disc lacks, is left out (logged); without the game's PRESS START the words "PRESS START" are written
    plainly in its place, so the view never shows nothing to do.
  - **The logo's fire** (titlefire, 2026-11-15; the owner: "Can we figure out that fire animation for the logo?").
    The game's own code and texels, section "The logo's fire" below.
  - **Ours:** "Enter or click" under PRESS START (the owner: keyboard and mouse players see the key), small, plain
    white at 72% in the interface face, with the words' dark backing; no plate. (The main page's PICONET title
    stayed at first; it is the logo too since mainlogo: section "The main page's logo".)
  - On START the art and the keys line leave with the pages' leaving easing (0.3 s) and come back as Back lands, as
    the wordmark did. Fixed to the view (MENU_MARK(0)).
  - Checked (2026-11-15, RTX 4090, wincheck lockstep --blocking): runs logo2 (Drift Highway: the title, START, the
    flight, the main page, Back, the art coming back) and logo3 (Twist Road; PRESS START in its off frames at copy
    240); Linux headless over a disc folder without the two files: "logo no, PRESS START no, copyright no", the title
    with the words alone, START and Back, exit 0. Pictures: scratchpad title2/shots/.
- **START** (the pad's Start or A, Enter, Space, a click anywhere: the menu's OK, `s` or `a` in a script) flies the
  camera from the TV camera's place to the main page's camera (title_blend) in one continuous move from any shot, the
  far trackside ones (~550 units) too: the look point from the TV camera's (its line of sight's nearest point to the
  machine) to the main page's; the eye's distance on a log scale; its direction turned on the sphere round the look
  point only within `title.turn` (3) times the main page camera's distance, so a far shot first closes in along the TV
  camera's own line of sight, which is clear (that camera sees the machine along it), and swings round the machine
  only near it (a straight line ran a body's length past the machine; an early swing at 60+ units could pass through
  scenery); up turned with the swing, lens shift and field blended with the share. Easing `title.ease` (.62 0 .12 1: a
  slow start, a long landing), 1.1 s for a TV camera 12 units away up to 1.7 s at 550 (log scale, `title.fly_s`,
  `title.reach`). The main page's rows open as the camera lands, as after the Garage's sweep. (Until menuhfr a shot
  beyond 200 units cut on a fade to black; the owner, 2026-11-15: "not a fan of the fade [...] it can just be a rapid
  camera move perhaps with some motion blur": gone, with `title.cut`.) A cut of the TV camera's own in mid flight (its
  shot kind changes) would jump the picture: from it on, the flight leaves from the camera before the cut, carried
  along with the machine.
- **Motion blur**: the one motion blur (gfx/README.md "Motion blur"; mblur, 2026-11-16: it replaced the flights' own grid
  blur and the Garage whip's). The world is smeared by its real motion on every picture; the machine the menu's camera
  follows is held sharp (`still_machine`: gfx.h `gfx_motion_still`, the main page, a flight, the drive's way in), so a
  flight smears the course about a sharp machine as before. Motion Blur off: sharp.
- **Roll** (flightroll, 2026-11-15; the owner: upside down at START "the rotation also needs to be keyframed as well
  to make it smooth and not jumpy"): the flight's roll is keyed on the machine's up in the picture, its angle in the
  game camera's picture eased to the main page's (about 0) with the flight's own share, spread over the whole flight
  (menu.c title_roll). The shorter way round at the flight's first view, then the way nearest the last view's, so it
  never flips. The flight in keeps the roll it left with (it only eases out); Back follows the game camera's as it
  moves, so it lands on it. Both ends are exact: the game camera's own up at the start, the main page's camera at the
  end; the drive flights (X, START from driving) use the same blend. Before, the two ups were blended straight with
  the eye's turn share (0 while a far camera closes in): nearly opposite, the blend passed near zero and the roll
  flipped in a frame or two at the end. `MENU_FLIGHT_LOG=1` logs each flight's views (`menu: flight in|out u ... roll
  to go ... deg (of ...)`).
- **Back** on the main page flies the other way (the same path backwards: the swing out near the machine, then out along
  the TV camera's line of sight onto its first shot, kind 2, which itself starts ~60 units behind and closes in): the
  rows fold, the TV camera is asked for, the flight leaves 0.12 s later (planned as it leaves), the words come back as
  it lands.
- **High refresh**: section "High refresh: every picture on its path".
- **The fixed record size**: the record saved and put back is 0x1E0 bytes for the TV camera (0x1FC was the chase
  record's; the TV's block is 0x1E0, fn_1_5124), which only matters now that the flight writes the TV record.
- Tunables: `title.art` (the game's art's size, 1 its own), `title.keys`, `title.fly_s`, `title.reach`, `title.ease`,
  `title.turn`, `title.words` (menu-tune.txt, F1). (`title.logo`, `title.prompt`, `title.breath` went with
  the wordmark, `title.cut` with the fade, `title.blur` with the flights' own blur.)
- Scripts: with the title shown (`--title`, or Skip title screen off) a menu script's first OK starts the flight (1.1-1.7
  s, up to ~100 frames before the main page takes input). By default (Skip title screen on) a script starts on the main
  page, as `--no-title` did; publish-dev.sh's check dropped its `40 s` on 2026-11-16.
- The demo race under the title is not the one under the chase camera: the TV camera's cuts draw from the game's
  generator 0x801A63C0, so a demo trace with the title differs from one without (presentation, no exactness gate;
  races from the menu start fresh through app_fresh.c as before).
- Checked (2026-11-15, RTX 4090, wincheck lockstep): runs title1-title5 (scratchpad wincheck/), START, Back, START again
  (a far trackside camera: then a cut, since menuhfr one move), a course switch on the title (Double Branches to Twist Road), and the start
  check's script with the race from Solo (5400 frames, PASS). Pictures: scratchpad title/shots/.

## High refresh: every picture on its path (menuhfr, 2026-11-15)

At 240 Hz the core's run-ahead draws three pictures between two true ones (fractions k/(n+1)); each must stand where the
camera is at its own time. Measured with `APP_HFR_PICTURE_LOG=1` (app_menu.c `T` rows: the camera a true picture
drew; app_core.cpp Redraw `B` rows: each picture between, the view it was drawn with, the lens taken back out, and `L`
rows: the lens the menu told) and the scratchpad's `menuhfr/pics.py`: a Catmull-Rom curve in time through the true
pictures; a picture is off its path when its eye, look, field or lens shift is further from the curve than half a
picture's step (with absolute floors for still pages). Hidden paced `--hfr` runs through wincheck, a script over every
move (title, START near and far, Back, page changes, Garage in and out, station swings, Options).

What was wrong (and the flicker on START): the pictures between a flight's true pictures were built from the TV
camera as it stood at the last true picture, while the true pictures followed the flight. Three of every four pictures
sat on one path and every fourth on another: a back-and-forth 60 times a second. The title view itself had no pictures
between at all (the core skipped the TV camera's mode 9), and the lens shift and zoom of every page change stepped at
60. Also: making the Garage's part thumbnails (~5-10 s after start, right when START is usually pressed) blacked the
whole picture outside the tile for those frames.

The fixes, through the core as the recomp does it:
- **The TV camera in the core** (runahead.cpp Take, mode 9): its record at .bss 0xF70 (eye +0x1C, field +0x58, aspect
  +0x60, the view it draws +0xFC, the next field's +0x12C, the followed seat +8, the shot kind +2); Judge takes a change
  of kind or seat as a cut. The view blended is +0xFC (the drawn one): +0x12C ran a field ahead. test_runahead.cpp
  checks it.
- **Menu moves as functions of picture time**: the core asks `runahead::SetHostCamera` (app_core.cpp) at each picture's
  time; `menu_view_at(pose, road, seconds, ...)` answers the flight (START/Back) from the fixed TV start carried with the
  machine, the main follow camera and the page orbits, with the core's own view blend (`menu_view_blend`, BlendView)
  for the TV camera between two true views. The lens is told per picture as a view-space affine (a = tan_true /
  tan_picture, b = the shift's difference) the redraw applies with the view.
- **The thumbnails** keep the picture and put it back around the tile (menu_gx_picture_keep/back).

Before and after (240 Hz, script-all, seed 1; pictures off path / pictures between):

| move | before | after |
| --- | --- | --- |
| title (TV camera) | 3261 off, 3336 of 3351 repeated | 31 off, 0 repeated |
| START | 2039 of 2994 off, 93 backward steps | 7 of 2148, 0 backward |
| Back | 1772 of 2052 | 2 of 1560 |
| main > Garage | 76 | 0 |
| Garage > main | 102 | 0 |
| station swing | 56 | 27 (the metric's own noise on a near-still turn) |
| other page orbits | 0 | 0 |

180 Hz (course 14), 120 (course 9) and 240 (course 8, far trackside starts at 409 and 248 units) are as clean; 60 Hz
draws no pictures between (catch-ups under load only). The race trace and the machines' states are byte-equal to the
build before (2400 frames, the menu script, `--trace`): the menu camera never touches the sim.

Open: with `--hfr 240` only (not `--hfr 0`, and in the build before too), some lockstep shots of the main page show the
pages drawn small and far; the host correction kinds stay near identity there. The next tool would be Aurora's redraw
shot table (the draw classes per picture).

## The logo's fire (titlefire, 2026-11-15)

**How the game does it** (decomp 15729eaa, src/rel/title/_prolog.c fn_8_0). The title's logo packet (fn_8_1C90: group
3 picture 0, white, alpha 1) carries fn_8_0 as its draw callback (flag 0x4000000). The font queue's packet draw
(fn_1_4EDAC) calls it after stage 0 is set (the logo's texels times C0, white) and before the four vertices; after
the quad, draw_reset puts one stage back. Each call is one step of the fire and its TEV set-up:
- **The fire**: two 16 x 16 I8 textures (title .bss 0x20, 256 bytes each, in GX's 8 x 4 tiles), .bss 0xC the one
  shown. A step: in the shown buffer, row 14's columns decay by 40 (to 0), and a column whose `x % 8` equals
  `OSGetTick() & 7` is set to 255; row 15 is cleared. Then for rows 1..14, each texel's
  `(2 (centre + left + right) + below + above) x 9 / 64` (clamped at 255) goes into the other buffer one row up:
  the heat rises and spreads. That buffer is flushed (DCFlushRange), made a texture object (I8, MIRROR on both axes)
  on GX_TEXMAP1, and becomes the shown one. The only randomness is the console's time base's low bits.
- **The TEV** (three stages, two texture coordinates): texture coordinate 0 the logo's own (identity), 1 the same
  through GX_TEXMTX0 = translate (0, 0.4) then scale (3.5, 0.67): the fire repeated 3.5 times across the logo, mirrored.
  Stage 1 samples the logo again through swap table 1 (R R R B): `COMP_R8_GT(a = TEXC (R), b = TEXA (B), c = TEXC)`
  into C2, so C2 is the red where red > blue and 0 elsewhere (the GX letters; F-ZERO's grey and the outlines are 0).
  Stage 2: `CPREV - TEXC(fire) x C2` (GX_TEV_SUB, clamped): the fire **darkens** the red letters, dark flames moving
  through them (the header's "adds" was wrong; the recomp's pictures show the same darkening).

**Natively** (menu_titleart.c, menu_gx.c `menu_gx_image_rect_with`):
- fn_8_0 is generated from the decomp like any taken function: simset.TITLE (`title`, module 8) in MODULE_NUMBER and
  portable.MODULES, fn_8_0 a seed of the presentation's walk (PRES_SEEDS); memrule's MODULE_PATHS names every module
  by its number (native/original's line). Its callees are the GX cache wrappers and SDK GX the tree already has, and
  ppc_mtx.c's matrix stack (asm entries already translated): no new asm-only function (asmcheck has nothing to check).
- Its data is the module's own: the menu reads fze.title.rel from the disc into presentation memory (its .bss beside,
  pres_alloc) and links it with the SDK's OSLink natively (app_module.c, as the game's loader links fze.option.rel;
  menu.h `menu_link_module`, set by app_menu.c). OSLink now takes any module the generated code has
  (sim_fntab_has_module, native/original's rule). Its .text is never run; nothing calls its _prolog. Log:
  "OSLink: module 8 linked at ...".
- **In every race**: the generated code finds the module's sections in `sim_module_section[8]`, which is each
  instance's own (sim_arena.c, SIM_INST). The link runs once, in the race running when the logo is first drawn; the
  race after a course switch had the row empty and fn_8_0 wrote its fire to guest 0 + 0xF0 (the owner's crash,
  2026-11-15: "sim: memory fault (a write) at host address 0x2000000F0", the first step after the cut with the main
  page up). The module and its .bss are presentation memory, the same in every instance, so the row kept from the
  link is put in for each call and the instance's own put back (menu_titleart.c fire).
- The logo's draw (title view and main page) calls it as the font queue does: `menu_gx_image_rect_with` sets the
  image's stage 0, makes the game's GX cache all invalid (fn_80072808) so each of fn_8_0's cached calls is sent, runs
  it, draws the quad, and invalidates the cache again and the menu's own texture-coordinate and stage caches.
- **Timing**: one step per game frame. The overlay runs once a frame; the pictures between at high refresh are
  Aurora's redraws of that frame's draws and run nothing. A second logo draw in the same frame (the title's and the
  main page's) puts the fire's .bss 0xC..0x224 back as it stood before the frame's step and runs it again.
- **The seed's time base** (app-sites.tsv row in fn_8_0): `OSGetTick() & 7` reads `menu_time_base()` instead. The
  program's OSGetTick is the race's virtual clock: +40 a read, so the same columns every frame (the fire stood still,
  two pictures alternating), and a read from the overlay moved the race's clock and ran the GPU devices. The menu's
  clock in console ticks (seconds x 60 x 675675, a sixtieth counted as a field) has moving low bits: the host's time
  when playing; a field a frame in lockstep tests and scripts (two runs draw the same fire). One value a frame (tried:
  +17 a read, a model of the console's loop: all columns hot together every eighth frame, the letters went black).
- The shape and aspect are the logo's as before (the Wide Screen squeeze, 0.75 at 16:9).

Checked (RTX 4090, wincheck lockstep --blocking, menu-dev's Aurora): tf6 copies 300-305 on the title: the fire maps
(menu-dev's picture minus ours inside GX) change every frame (mean change 0.9-1.8 grey levels a pixel, mean
darkening ~13); tf5 START, the main page's 3D logo and Back with a script (copies 480-560: no black frames). The
recomp's own title (D:\FZero\titlefire\recomp, the 0.6.1 runner booted plainly, START through the opening movie
with its automation pad) shows the same dark red letters with moving darker flames. Pictures: scratchpad
titlefire/strip.png (ours, 6 frames), strip-vs-recomp.png, gx-native-over-recomp.png.

## The title's music (titlemusic, 2026-11-15)

The owner: "The title screen should play the real title screen music." It does, by the game's own calls
(sim_demo.h, "The demo's music"; the decomp 15729eaa):
- **What GX does.** Its demo race runs inside MD_TITLE (.bss 0x960 = 10). The race's set-up leaves the course's music
  out there (fn_1_395CC -> fn_1_A1DCC returns at once for mode 10), and the title's rules installer fn_8_784 (title
  `_prolog.c` 578) starts the title's own: `fn_1_A1588(handles[0], 1)`, track 1 of main.rel's BGM table (.data
  0x2D7B8: `/snd/adx_bgm/adv_gc.adx`, at .data 0x2D93C's -80: -8.0 dB). fn_1_A1588 starts a track from its beginning
  whatever plays. adv_gc.adx is 172.4 s (44.1 kHz stereo) and not looped, so it plays once over a demo race (11040
  frames, 184 s) and the last 12 s are the race's own sounds. The race's end stops it (the title's `_epilog` ->
  fn_1_37E98 -> fn_1_A0AA4) and the next demo race starts it again from the top. The PRESS START sub-mode itself
  (fn_8_1C18, fn_8_1C90) starts no music. (So GX does not keep one title track playing across its demo races: each
  race starts it.)
- **The recomp** runs the title module itself, so it has no design of its own for this to port: native makes the
  title module's calls (the native program does not have fze.title.rel).
- **Natively.** The demo's installer (sim_demo_rules, which stands for fn_8_784) makes the same call while the title is
  asked for, and an app-sites row on fn_1_A1DCC (app_direct.c `app_demo_title_music`) leaves the course's music out for
  that set-up, as mode 10 does. The ADX is the game's: CRI's decoder, the AX mix, the same table volume; the WAV
  measures it at -7.9 to -8.3 dB in the mix (the course tracks the same).
- **The hand-over** (sim_demo_music_switch, at a frame's start while the demo race runs, as the camera's switch): the
  game's own fades. Out: the music word's bit 4 and fn_1_A2A70(4, 60 frames), the select screens' and the movie's way
  (fn_1_A266C lowers it each frame to -40 dB, then ADXT_Stop); then the other from its start with the game's fade in
  (bit 1 and fn_1_A2A70(1, 60), then the start call, as the movie starts its tracks). START: the title's track out
  (1 s), the course's in by `fn_1_A1DCC(course)`, the set-up's own call, so the course music under the menus is what
  it was. Back: the course's out, the title's track in from its start. One player (handle 0) at a time: no overlap.
  fn_1_A2A70 is reached only from other modules (movie, sel, winning), so simset.py seeds it into the app closure.
- **A course switch** with the title showing: the new race's set-up starts the title's track from the top, as GX's
  next demo race does. If the track still plays at the switch (it started late, after a Back), it fades out with the
  hand-back's picture fade (30 frames) instead of stopping at the race's end. Not kept across the switch: GX doesn't,
  the frames of the loads are not heard natively (app_frame_unshown), and keeping it would need a row to skip the
  game's own stop (fn_1_A0AA4).
- **One place for the choice:** `menu_music()` (menu.c): the title's on the title view and on Back's flight, the
  course's from START and under every page. GX's menus play their own: the select screens (mode, cup, course and machine
  select are all the sel module) `selector.adx` (track 45, looped, started with fn_1_A176C, which keeps a track that
  already plays, so it runs on between those screens), the Garage (customize) `customize.adx` (8) and `garage.adx`
  (15), Options `yobi2.adx` (55), the memory card screen `cardcheck.adx` (3, not on the US disc). A menu music of the
  game's would be a third case there.
- **Master Volume** (Options; "Volume" before): the title's track is in the game's mix like every sound, and
  app_sound_set_volume sets the output stream's gain. Music Volume scales it with the other music (section "The volume
  mix").
- **Log**: "menu: music: ..." for each start, fade and hand-over, with the track, its file and volume.
- Checked (2026-11-15, 10108808 + this): Linux muted runs and Windows lockstep runs (wincheck tm-w1, tm-w2, tm-s1:
  PASS), the mix as a WAV (`--wav`), measured with scratchpad titlemusic/tools/adxin (the track decoded, stepped at the
  voice's 16.16 ratio, found in the mix by correlation, its least-squares gain per window):
  - the title's track starts at the set-up (WAV 1.75 s, before the go), -8.0 dB (windows -7.9 .. -8.3) for its whole
    172 s; the switch at 184 s; the next race starts it from the top (188.3 s, -8.0 dB);
  - START (menu frame 600): the title's fades out over 1 s, fire.adx comes in from 13.0 s and is at -7.9 dB from
    14 s; Back (1300): fire.adx out, the title's track in from its start (24.7 s), -8.0 dB from 26.7 s; the switch
    at step 2400 with it playing: faded with the picture; race 2 (Casino Palace): the title's track from its set-up,
    START: casino.adx in at -7.9 dB;
  - traces byte-equal to the build before (trace.csv and its .states): Linux 2970 steps (START, Back, a switch),
    Windows 4770 steps (the same and a second START), and the start check's script with the race from Solo (4339
    steps: the demo, the Garage twice, the Solo race on Mute City).

## The race's sounds under the menus (titlemusic, 2026-11-15)

The owner: "Race sounds are muted completely until the test drive mechanism we talked about plays", and the music
is the title's on the title, the course's on the main menu and its pages and while driving, the garage music in the
Garage "as it is now".

- **What GX does:** its title demo has no race sounds (the recomp's title, DumpAudio: the music alone, the rest of the
  mix at -45 dBFS). Native's demo race had them all at about -20 dBFS under the music.
- **How, and why not in the game:** every race sound is a voice of the Sega sound driver. The ADX music is not, so the
  driver's port volume (command 0xA0100000, which the race's set-up sets to 127 for all ports: fn_1_34F38) was tried
  first. At 0 it took 3 dB off the rest and no more: the engines and the ride are the driver's looping voice streams,
  whose volumes the race's sound code sets every frame (fn_1_A2DF4 0xA5100000), so the game would have to be fought
  each frame. Instead, as the replay's sound gate and the Garage's Feather already do, the game is not touched. Its
  sound runs as ever, and the mixer hears less of every voice but the music's: `nax_voice_gain` (audio/nax.h) scales
  only what a voice adds to the buses, and the PB written back, its volume ramps and depop words included, is the
  same. The music's voices come from the game's own words: each of the two ADX players (sound.c's handles, main.rel
  .bss 0x6EAD0) streams through an AXRNA (ADXT +0x0C) with one ARAM buffer per channel (+0x18; size +0x20; channels
  +3), and a music voice's current address lies in it, as axrna_update_play reads it. app_sound.c, "the race's sounds
  under the menus".
- **The switch:** `menu_race_sounds(int on)` (menu.h) is the one call for the drive. 1 when the player starts driving
  the demo, 0 when the drive ends. The sounds fade either way over a quarter of a second (50 command lists). Under the
  menu (title, pages, Garage) they are off. In every race the menu hides for (Solo, a race from the menu), they are
  on, and the mix is then the console's to the bit (gain 32768 takes the old path). The menu's first word is at once,
  so the program's start does not fade. Tests: `DEMO_RACE_SOUNDS=A[,B]` drives from A s to B s of the menu's time.
- **The music while driving** is the course's: `menu_music()` gives the course's on every page but the title view.
- **The Garage** already plays the garage music: app_sound.c's Feather (customize.adx, the game's level -8.0 dB)
  over the game's sound turned down (the Garage section). Unchanged, as asked.
- **Log:** "menu: sounds: the race's sounds off/on ..." at each change, and "app: sound: the race's sounds
  heard/off under the menus (N music voices in the last list, M ADX buffers)" when a fade ends.
- Checked (2026-11-15), the same scripts as the music (scratchpad titlemusic/tools/adxin):
  - under the title the rest of the mix is -46 dBFS (it was -20 .. -23; the recomp's own title -45), the title's
    track still at -8.02 dB, correlation 0.998; under the pages after START, fire.adx at -8.00 dB, the rest -56 ..
    -69 dBFS; after Back the title's track again at -8.02 dB, the rest -46 dBFS;
  - driving (DEMO_RACE_SOUNDS=14,22): 2 music voices found in 4 ADX buffers. From the fade's end the mix matches the
    build before window for window (-8.17 dB, the rest -20.5 dBFS at 17 s). After 22 s it is off again;
  - traces byte-equal to the build before: Linux 2970 steps (off, and driving), Windows the start check's script
    with the Solo race (4339 steps, wincheck PASS). The Solo race's sound has the same level to 0.1 dB every second.
    Its samples are within 1 LSB (a constant -1 / -0.5 LSB DC on the left / right, -91.6 dBFS). That is the reverb's
    own history: the demo's engine reverb tail before the race is now absent, and the Garage's seconds are equal
    sample for sample.

## The main page's logo (mainlogo, 2026-11-15)

Asked whether the main page's PICONET title should become the game's logo too, the owner: "Yes it should." The main
page's title is now F-ZERO GX's logo from the player's disc (menu_titleart.c's: group 3 picture 0, its surround picture
2 under it at the game's 0.75, `title_art_logo_rect`), in the wordmark's place and with its motion and timing: its right
end where the word's right end was (`main.title_at`, `title_turn`, `title_scale`), its middle on the word's line; it
slides out when a page is chosen and in as the camera arrives, as the word did (draw_page, main_logo).
- **Turned in 3D, not flat.** Both were tried (`main.logo`'s second value: 0 turned, 1 flat to the view at the size of
  the turned one's middle, as the game draws it). Turned it stands in the page's perspective, "turned the other way"
  from the list as the owner placed the title, and its far end (F-ZERO) recedes; flat it read as a picture pasted over
  the 3D menu, and with no foreshortening it was wider for the same height and ran to the picture's right edge.
- **Size**: `main.logo` 2.2 wide in the title's units (the wordmark was ~1.35): measured in the renderer's pictures it
  spans about 67-97% of the width and 6-20% of the height from the top, clear of the list and over the machine's roof line.
- **Legibility**: the logo's own black outline and the white surround hold it over bright courses (Surface Slide's sand,
  Drift Highway's sky, a white wash): no backing of ours (the dark halo is the words' shape; images are not in its mask).
- **Without the disc file** (title_art_load found no logo) the PICONET wordmark is drawn as before. title_art_load now
  runs whatever `menu_config.title` says, as the main page needs it with `--no-title` too.
- Checked (2026-11-15, RTX 4090, wincheck lockstep --blocking): runs mlogo-final-26 (Surface Slide: the main page, SOLO
  chosen with the logo sliding out, the Solo page, Back with the logo back), mlogo-final-14 (Drift Highway) and
  mlogo-flat18-26 (the flat one, not taken). Pictures: scratchpad mainlogo/shots/ (sheet.png).

## The test switch (gfxrun)

`gfxrun --menu FONTDIR --menu-script FILE` takes the buttons from the script. Each line is `STEP KEYS`: from that
step on, KEYS are held, using `u`, `d`, `a`, `b`, or `-` for none. The clock is a fixed 1/60 s per step. Real keys
are never used.

`--png-every N --png-from S` waits for each picture and saves every Nth step as `PREFIX-sSTEP-COPY.ppm`.

Three environment variables are for tests only:

- `MENU_HALO` sets the backing's strength (0.72 by default; 0 turns it off).
- `MENU_TEST_FILL=RRGGBB` fills a solid colour behind the menu, to judge legibility on a bright background.
- `MENU_DEBUG=1` prints the followed machine's frame.

The test runs use the scratchpad's `menu-demo/mk.sh` (relink from gfx build b67), `run.sh` (hidden, muted, owner
check and locks), `script1.txt` and `sheet.py`.

## Choices (made without the owner, 2026-11-14)

- **Drawn in the game's own GX stream, not Aurora's overlay API.** The menu is in the readback pictures, works the
  same on Linux and Windows, and needs no Aurora change.
- **The words' backing** (the owner, 2026-11-14: "just a bit of black ... to the back of the letters"):
  - the words' own shapes drawn white by their brightness, blurred by one Gaussian pair at full size (sigma 2 EFB
    pixels);
  - laid black with alpha min(1, 2 × mask) × 0.72, so it is at full strength at a glyph's edge and gone 5 to 6 pixels
    out: a dark edge, no box;
  - read 0.6 px right and 1 px down: a slight drop shadow.
  - The race itself is not blurred, recoloured or washed. The calm pass and the left wash were removed, not just
    switched off.
- **Text:** signed distance fields, with the slope stages chosen from the on-screen size. The slope uses a constant
  (KONST 1/8) and no TEV colour register: TEVREG0 proved unreliable in some frames (the game's state).
- **The camera** is placed in the frame of the matrix the game draws the machine's body with (machine +0x14C, which
  `fn_1_84860` loads), smoothed by the page's follow (below). Until 2026-11-14 midday it was fixed to that matrix
  with no smoothing; the owner then found it "too shaky" (every hit's wobble went into the whole picture). The page
  orbit is an orbit in that frame. `MENU_DEBUG=1` confirms the matrix does not change between the view hook and the
  overlay: max change 0.
  - The prototype's numbers are used in model units; a bigger machine fills more of the frame (this test's seat 0 is
    about 1.3× the prototype's).
- **Other options:**
  - ONLINE and REPLAYS do the press spring only; no page opens. GARAGE opens the Garage. OPTIONS opens Options
    (`menu_options.c`: flat pages over the race, as the Garage's stations, drawn with `menu_2d.h`; the inventory is
    app/OPTIONS.md).
  - The Solo rows do the press spring only.
  - B on the main menu does nothing.
- **The swap table** 0 is set to RGBA for the menu's own drawing. The game leaves R R R A there in some frames,
  which turned the copies grey. It is restored afterwards with the other ksel registers.

## Evidence

Shots are in the scratchpad's `menu-demo/shots/`. Since 2026-11-14 they come from the joined program: native/menu
e69a4b3e (native/app 5caa076a merged; no calm pass, the words' backing), built in a separate detached worktree. The run:
- Linux, Aurora on lavapipe;
- the demo race on Casino Palace;
- script `menu-demo/app-script-full.txt`: hover ONLINE, back to SOLO, open Solo, hover STORY, B back;
- copies 900 to 1600, into the racing (`06-main-menu-racing.png`).

Exception: `22-legibility-white-and-teal-fill.png` is still the gfxrun test fill.

In every shot from 940 to 1600 the followed machine is in view. No race HUD, portrait, banner, banner text or rival
ring shows through.

**Baseline (menu off).** This build's frame 700, checked as in gfx's README "The check", equals the recomp's frame
(`gfx/chk/rec700`): equal 100.00%, PSNR inf. So the course draws; the dark sky is the course's own.

**The black machine body is in the recomp's picture too**, through the same Aurora build (lavapipe,
`AURORA_CPU_ADAPTER=1`). It is not the native drawing and not the menu's camera override. (`gfx/chk/rec-700` is a
broken, nearly black picture; `rec700` is the reference.)

**Legibility on the real course** (`23-legibility-real-course.png`): the race behind is sharp now, so the words
read by their backing alone, over the bright floor panels too.

## Driving the demo (demodrive, 2026-11-15)

The owner: "In the main menu, pressing X should allow you to race in the demo race, so you can test things out ...
restore must stay on in the demo race, we can't switch to another vehicle during the demo race. Pressing start
returns you back."

- **Keys.** X on the main page (the pad's X, the keyboard's X key, or a click on the page's "X Drive" hint at the
  bottom right, at the stations' right-hand margin, so it covers nothing (owner 2026-11-15); the X key is checked before OK, since the keyboard pad's A is that key too). START hands back (the
  pad's Start, the keyboard pad's Start key, Enter by default; the window's Esc or Backspace too). While driving the
  menu takes nothing else: the pad is the race's.
- **What X does, from the recomp.** The recomp hands a seat between its CPU driver and a pad by the seat's record
  alone: every machine stays a CPU machine (the hand-over fn_1_8D894 at the start), its CPU driver runs every step,
  and the image's seat routine (sim_seat.c player_inputs) puts the record's controls over the driver's unless the
  record is "the AI drives" ({0, 0x80, 0, 0, 0, 0}: port/core rejoin.cpp PadFor, frame.cpp AI_DRIVES). The local
  record is the game's own record of the pad (.bss 0xA88), each step, as practice takes it (practice_session.cpp
  PadRow, input delay 0). So app_step.c writes seat 0's record from .bss 0xA88 while driving and "the AI drives"
  otherwise; app_direct.c's app_pad_to_game gives the game the pad while driving. No game code and no new rows: the
  pad port and CPU flag of the machine are not touched (that is not how the recomp hands a seat over, and a hand-back
  that way needs a fresh CPU driver, fn_1_8D894). The hand-back is the rejoin's: the CPU driver's controls come back
  on the next step, the machine never stops.
- **The first step.** The pad becomes the game's at the frame after X (the game reads it before the menu sees X);
  the seat takes the pad's record only from a step whose pad read was the game's (app_pad.c app_pad_game_read), so
  no step runs on a pad read at rest. The X still held is not read by the game until let go (app_pad.c).
- **Restore stays on.** The demo is the game's free run (type 3: rule 0x04008050, Restore, no finish, no time limit;
  sim_demo.h) and a session (the no-pause rule 0x08000000, so the game's Start pause never comes). Driving changes
  none of it: only seat 0's record differs. The demo's watchdog (sim_demo_check) still checks every bit each step.
- **No vehicle change.** No page opens while driving, so neither the Garage nor its live swap (garage_race on leaving
  it) nor Solo's race can run.
- **The view.** PAGE_DRIVE is a page of no words, the title view's twin: the game's own chase camera on seat 0 (the
  title's TV camera is asked only for the title: sim_demo_camera(title_shown() && !drive_side())), the race's HUD
  shown (the menu's view hook hides it only on the title view and in flights), nothing of the menu drawn
  (menu_overlay at rest as with the menu off: the frame rate and inputs only). The flights both ways are the title's
  (title_way: the main page's rows fold, the camera flies from the main page's camera to the game's and back).
- **The course switch.** No cut ever comes under the drive's flights. The demo's own switch (its frames run, the
  Shuffle draw) is held while driving and for 600 steps (10 s) after the hand-back (app_step.c DRIVE_GRACE), then
  taken as before: the switch's fade never cuts in on driving or on the camera's way back. The one switch under the
  drive at rest is the player's own, the D-pad's (section "The D-pad's course", 2026-11-19).
- **A switch the player asked for comes first** (pickdrive, 2026-11-16; the owner: "If I pick a course in the course &
  music area, then very quickly back out of that menu and test drive, the whole thing breaks a bit"). A course picked in
  Course & Music (or the lobby's) is never held: it runs to its cut first, the grace after a drive included.
  - **X while it is under way** (loading, waiting at its gate, its circle, the pictures' blend after the cut) is taken at
    once: the X hint turns to "Drive once the course is in" on the green plate, and the drive starts when the switch is
    done (app_step.c `app_demo_switch_asked`, menu.h `menu_drive_later`, menu.c `drive_later`: no switch asked and the
    switch's show at CW_NONE), on the new course's machine. So the flights never overlap a cut (the flight reads the
    game's camera live), the cut only comes under the menu's own camera or the Garage's room, and the drive is on the
    race that stays. Any other press, a page or the picker lets the waiting X go; after 4 s (a switch that never
    comes) the drive starts on the race shown, the switch then held through its flight and cut once it has landed,
    as the D-pad's (section "The D-pad's course").
  - **The other entries**: the Garage lets the switch go on (its cut comes unseen under the room); Solo's race or the
    lobby's replaces the demo (the background race dropped, as before) and the pick stays kept for the demo after.
  - **START during the flight out** is kept (a change under way takes no other input) and taken as the flight lands:
    the flight back starts in that frame, the seat never the pad's.
  - **Fixed with it**: a background race's frames ran two of the shown race's hooks. Its camera tasks called the menu's
    camera put-back (app_step.c presentation_task): the shown race's chase record kept the menu's camera with its mode
    word +0xA8 = 2, and a drive then landed on the game's cycling camera (close and side shots changing every ~0.8 s:
    camera_update_transition's view count +0xA4) instead of the chase camera. And drive_hud (its kept mask is the
    process's) gave the race's HUD back in the background race, so the shown race kept the speed alone after START.
    The camera hooks now run in every race that has raced (the shown one, and one going out under a cut's live fade,
    which puts its own camera in its record), never in a background race booting or waiting at its gate (its running
    word 0); drive_hud runs in the shown race alone.
  - Not faults (checked on the owner's log): "the session starts" and phase 0x28/0x29 during the drive are the
    background race's boot lines (the shown race's steps go on); `app: menu: frame N: page` counts the menu's frames,
    `menu: frame N: the drive's flight has landed` and `step S (frame N)` the game's.
- **Rumble.** sim_rule_rumble_local_drives in a session now follows RumbleWanted's own rule: the local seat's record
  at the step is not "the AI drives" (before: never in a session). While driving the player's Rumble setting is read
  as it is now (app_input.c rumble_option; the core's option is the start's in the demo). This also lets a Solo race
  rumble (its records are the pad's; the core's RumbleAllowed still refuses playbacks and spectating).
- **Sound.** The owner has the race's sound effects muted in the menu's demo until the player drives: app_menu.c
  drive_sounds calls menu_race_sounds(1) as driving starts and (0) at START (the quarter-second fades are its own;
  section "The race's sounds under the menus"). The music stays the course's (menu_music: the title's only on the
  title view and on Back's flight to it, never on the drive's flights).

### A race's controls while driving (drivecam, 2026-11-15)

The owner, after trying it: "The test drive mode is in spectate mode it seems of some kind? Pressing right and left on
the dpad changes machines and pressing up and down do not change the camera angle." Then: hide everything but the
speed while driving, and the CPU drives on until the camera has flown into place.

- **Left/right switched machines** because the demo's gate set the control block's +0xA38 (TakeTheGo's word) as a
  replay's: with it the stand-in's D-pad seat switch (sim_seat.c, standin.py) moves the followed seat, the camera and
  the seat the record is laid over. The recomp sets it for a playback only (session.cpp TakeTheGo); a live race of
  ours, a Solo race too, has it 0. The demo's gate now writes it for the rows (a replay played as the race) alone.
  The demo itself never saw it: the pad is the game's only while driving.
- **Up/down did nothing** in any native race: the game changes the view in fn_1_ABAC from the pad port of the
  machine the camera follows (+0x474), and in a race of ours no machine has one (seat 0's goes with the hand-over to
  its CPU driver). The recomp's answer, raceview.py `port` and `bits`, is now two rows of rule-sites-picture.tsv
  (vo_port, vo_bits; sim_rules_picture.c sim_rule_view_bits): port 0, and the bits from byte 0 of the followed
  seat's row for the running step and-not the step before's (0x02 the next view, 0x01 the view before, which the
  default controller setting gives D-pad down and up). The view (camera record +0xA4) is the game's own, cycled by
  the game's own code (0 to 3; view 0 is the first person view). A Solo race takes it too. Picture only: a step's
  state does not read the view (raceview.py; checked: a Solo race's trace and states byte-equal with the up/down
  presses in it).
- **The view after the drive.** app_step.c keeps the demo's view at X and gives it back at START by the game's own
  setter (fn_1_715C(0, view), which switches the engine's sound class on leaving view 0), so the demo's camera and
  the main page's framing are as before the drive. The flight out reads the game's camera live, so the change of
  view under it is part of the flight.
- **The CPU drives through the flight in.** The seat takes the pad's record only once the flight from X has landed
  (menu.h menu_drive_seated: PAGE_DRIVE at rest), "the AI drives" before. The logs say both in the same frame:
  `menu: frame F: the drive's flight has landed` and `step S (frame F): seat 0 is the player's`.
- **The speed alone.** After the frame's steps, while driving, app_step.c drive_hud keeps only the speedometer's bit
  of the HUD part mask (.data 0x3D544, mode_hud.h PART_BITS[PART_SPEED] 0x08000000: what a mode's `hide` writes, the
  core's mode HUD pass) and leaves the faces board's task out (the window's WINDOW_FACES, mode_faces); the race's mask
  comes back at START. Parts with no bit of the mask (the lap banners, WRONG WAY) stay the game's, as for a mode.
- **No place icons in the demo** (demomarkers, 2026-11-15; the owner: "can we get rid of the 1st 2nd 3rd place
  markers on top of those racers?"). The 1ST/2ND/3RD icons over the leaders' machines are CheckDisp's
  (fn_1_12999C, called by the draw task fn_1_12907C), not a part of the mask. An app-sites row sets the function's
  own switch `mode` to 0 (the game's off, as a mode-9 race with .bss 0x9C+7 at 0) while app_direct.c
  app_demo_place_icons_off says so: the whole demo race, the CPU's drive and the player's; a race from the menu or the
  lobby keeps them. Drawing only: the demo's trace and states byte-equal to the program before, menu off and driving.
- **The flights' jump at high refresh.** The flights aimed at the chase record's +0xAC, the step before's view
  (fn_1_90E0 copies +0xDC there before it makes the new one), while the core's pictures between blend +0xDC
  (runahead.cpp's camera b): at 240 Hz each hand-over to or from the game's camera jumped by a step (owner: "a small
  jump to the correct camera position, and vice versa"). menu.c game_camera_read now reads the view the core blends
  (+0xDC; the TV record's +0xFC as before). The field and the lens shift were already blended with the pose
  (title_blend: the field's tangent and the shift by the flight's share), the aspect is the record's both ways.
  Checked with APP_HFR_PICTURE_LOG at --hfr 240 (wincheck): the eye's step per picture stays 1.14 units through the
  landing (before: 1.14 then 6.85) and through START's way out; the true picture before and after each hand-over
  differ by float noise (eye 0.0002 units, the field the race's own change).
- **Tests.** APP_DRIVE_LOG=1 also logs the stand-in seat, the seat the camera follows, its view and the camera mode on
  every change. scratchpad drivecam/pad.py: X, left/right (the followed seat stays 0), up/down (views 0 to 3), START
  (the view back), left/up after (nothing switches).

## What is left

- Windows: the earlier missing machine at the main-menu angle (shots-m5, before the byte fix) did not reproduce on
  Linux at the same copies. The Windows agent's later sheet (win/m6-sheet.png) shows it in view.
- Placeholder pages for the other options.
- An optional per-machine framing scale (distance by the machine's size).
- Live tuning: the panel's look on the owner's screen is unchecked by eye (the captures are the EFB's size); the
  panel follows the window's size, so a letterboxed picture (a picture shape set on Aurora) would need the
  picture's rectangle instead.

## The Garage (garage agent, 2026-11-14)

GARAGE on the main menu opens the game's garage over the demo race, which keeps running underneath. You edit a
build live on the game's own stand. When you leave, the followed seat races that build (demo only).

### What it is made of

- **Presentation memory** (`menu_pres.c`, `sim_arena.h` SIM_ARENA_PRES): 38 MiB at 0x81A00000 (32 MiB at 0x82000000 until 2026-11-15), above the game's 24 MiB
  and its heaps; since 2026-11-15 one block mapped into every arena, in zones (app/README-instances.md, "Stage 1,
  done").
  - The game's own heap code (OSCreateHeap fn_80008FB0, OSAllocFromHeap) allocates in it. While the Garage loads,
    the five allocator words (0x801A6410, 0x801A6738..0x801A6744) are swapped for ours (`pres_enter`/`pres_leave`), so
    the game's loaders (fn_1_D3884, fn_1_D358C, fn_1_80CC4, fn_1_14DB48) fill it.
  - The race's heaps are never touched. The menu's font field and copy keys moved there too (`pres_take`).
  - Aurora maps it (gfx_aurora.c ram_size to 0x83000000) and gfx_dev's display-list cache reads it.
  - Presentation-memory textures are rehashed every frame, until Aurora's tracked span (texture writes, 32 MiB)
    covers them. Every host write calls gfx_mem_written all the same.
- **The scene** is customize.rel's fn_3_20B3C, built from main.rel's functions:
  - the backdrop: fn_1_133E04, the bands of init/sel, which the garage task fn_3_29C94 draws first. init/sel is put
    into slot 1 of the menus' sets (.bss 0x38460) only while it draws. Its 2D frame pieces are left out: they would
    go to the race's 2D list.
  - the camera: the menu's own, mapped into the room (fn_8006F038, then lbl_8006DCDC).
  - the light: .data 0x1E5C0, its direction ×0.7 and turned 45°, set with fn_1_F7870.
  - the stand: CUSTOM_BASE of init/custom.gma, with the pulsing light on its 0x20000 materials. It turns against the
    machine, as in the game.
  - the machine: a stock one is a car object drawn by fn_1_870BC. A custom one is a real garage record (0x81C0) whose
    parts fn_1_14DB48 loads into a parts record (0xA20, detail level 1). It is drawn with fn_1_14E2DC under the
    record's paint (fn_1_151BDC; .bss 0x8ED88 is given back to the race afterwards).
  - the translucent parts (the stand's glass, cockpits) are flushed with fn_1_545B8, as the game's viewport does.
  - The picture is cleared by a copy with depth updates on: Dolphin and Aurora clear Z only then. The race's depth had
    hidden the machine.
- **The way in and out** (menu.c):
  - The camera sweeps once around the machine (garage.turns, whole turns on top of the way to the pose) over
    garage.sweep_s, eased by garage.ease, and lands on the garage pose (garage.camera, look, shift).
  - The race gives way to the room between garage.blend's two shares of the sweep's time, around its fastest point.
  - The turntable (garage.spin, °/s) eases in once the camera has arrived. On the way out it turns home before the
    blend, so the stand's machine and the racing one coincide.
  - Leaving runs the same path backwards. The Garage pages have follow 0.
- **The build** (`garage_build`) is the launcher's CustomBuild:
  - parts, a pilot, and a colour for each part: stock 0-3 from .rodata 0xD048, or own paint;
  - a stock machine and its four colours;
  - the machine setting;
  - an emblem slot (0, not drawn).
  - Names are the game's: fn_1_14FEAC (custom), fn_1_14EA74 (one part), the machines' table .data 0x28060 and the
    pilots' .data 0x212A8.
  - A new custom build is complete from the start: CustomBuild.First's parts, with the stock machine's pilot.
- **Saving**: SAVE appends the build to `garage-builds.json` beside the program (GARAGE_BUILDS overrides). The members
  are the match file's: `custom` {body, cockpit, booster, pilot, colors (each part's colour word)}, or `machine` with
  `stockColor` (0-3) or `color` {r, g, b} (own paint); plus `setting` and `name`. The name is the game's and never
  typed. A file of any size is kept whole (written beside, renamed over); the name is JSON-escaped.
- **Saved builds** (garage2): `garage_saved_count`/`garage_saved_at`/`garage_saved_label` read the file with core's
  JSON reader (`app_core_garage_builds`, picojson in app_core.cpp), again whenever its time or size changes (and after
  a save). Up to 4096 builds are listed, in the file's order. A build the Garage cannot make (a part of another kind,
  a machine past the 41, not an object) is left out and counted in the log. The first Garage's `colour` member is still
  read. Same-name builds are told apart by their place among their name: `same_name` of `same_names`, labelled
  "Blue Falcon 2/3". Checked with 604 entries (600 builds, 150 of one name, 3 bad ones, a quoted name).
- **Leaving** writes the build into the race block: seat 0's machine (0x32 for a custom one), its setting, and its
  custom entry. The entry goes through core's CustomEntry (files_match.cpp, the match start's own writer, by way of
  app_core_custom_entry).
  - The setting and a custom machine's stats act from the next step (the seat rules read the block each step).
  - The machine itself is made anew in the running race at once: route C, below.
- **Music** (app_sound.c): Feather is the game's customize.adx (44.1 kHz, looped, 80 s).
  - It is read when the Garage first opens, decoded as CRI decodes it (audio/src/adx.c), stepped to 32 kHz, and mixed
    over the game's sound at the game's own level for it (garage2, `feather_level`): its track's output volume in
    sound.c's table (.data 0x2D93C, track 8 of the paths .data 0x2D7B8: -80, i.e. -8.0 dB) through the MIX library's
    volume table (main.dol lbl_80128990): VE 13045 × main mix 32767, gain 0.398. Traced with SOUND_PB_LOG=1: a course's
    track at -80 plays as exactly those two words per side, steady through the race (Linux and Windows). Not traced: a
    default volume in customize.adx's own header (the course file's added nothing). The old measured -6 dB is the
    fallback when the tables are not found.
  - The game's sound is only turned down, the replay sound gate's way, so the course's music keeps its place.
  - Both levels follow the scene's blend over FEATHER_FADE (0.6 s). The WAV (tests) gets the mix.
- **Input**: MENU_BTN_LEFT/RIGHT (arrows, A/D, d-pad, stick across; script letters `l`, `r`) step a row's value.

### The engine and its pages

`menu_garage.h` is the engine; the pages sit on it and touch nothing else of the Garage:
- **the build**: `garage_begin` (start from the followed seat's build), `garage_get`, `garage_set` (the stand follows
  at once), `garage_first_custom` (a complete custom build from a stock one);
- **previews**: `garage_preview` (the stand shows another build: a hovered part or colour, or a saved build) and
  `garage_preview_end`. The edited build stays as it was;
- **saving and racing**: `garage_save` (a build, or NULL for the edited one) and `garage_race` (the race block);
- **the game's data**: `garage_name`, `garage_machine_name`, `garage_pilot_name`, `garage_part_name` and
  `garage_part_colour` (a part's four stock colours, for swatches);
- **colours** (garage2): `garage_part_stock`/`garage_part_paint`/`garage_machine_stock`/`garage_machine_paint` on a
  build; `garage_set_part_colour`/`garage_preview_part_colour` on the edited one (n 0-3, or -1 and an RGB);
  `garage_colour_word` (the race's word: CustomBuild.cs PartColourWords) and `garage_part_shown`;
- **saved builds** (garage2): `garage_saved_count`, `garage_saved_at`, `garage_saved_label` (above);
- **stats** (garage2): `garage_stats_of(build)`: the machine select's Body/Boost/Grip letters by the game's
  fn_1_137288 (a stock machine's from .data 0x416B8; a parts machine's through fn_1_1373B0 on a garage record of ours,
  named as the records' base lbl_1_bss_8B5EC for the one call and put back), the weight (a parts machine's by the
  garage's sum fn_1_14EF40, a stock one's its machine table row +4) and each part's grade and text
  (fn_1_14E9E4 +8, fn_1_14EE00); `garage_part_stats(part)` for a parts list. Calls run on the swap's own stack. Not
  done: the panel's stats chart (fn_1_13EF64 draws it from fn_1_14F6F8's row: a page can call it, nothing wraps it);
- **the scene and music**: `garage_draw` and `garage_music` (menu.c's sweep drives both).

menu.c owns the sweep, the blend and the turntable; `menu_garage_rows.c` is the placeholder page.

What the menu's draw layer (menu_gx.c) does not have yet, which the designed elements will need:
- **Textured quads from a texture other than the font atlas**:
  - a game texture (a TPL entry, e.g. part icons or emblem images);
  - a host-made RGBA picture in presentation memory (swatches with a texture, the emblem canvas).
  - Today menu_gx.c binds only its I8 font field and the EFB copy keys.
- **Per-vertex colour fills**: a gradient, a hue ring or a brightness bar for a colour wheel. `filled()` takes one
  colour; `quad()` takes four but is used only for glyphs.
- **3D inside a rectangle**: a part or a machine drawn small inside a tile (part previews in a list). That needs the
  viewport and scissor set to the tile and a projection for it (or a copy to a texture key, then a quad). Today the
  only 3D is the whole-picture scene.
- **Clipping**: a scissor rectangle for scrolling lists (Choose with hundreds of saved customs).
- **A canvas texture written by the host each frame**: the emblem editor, 64×64 RGB5A3 as the game's emblems are,
  sampled nearest, rehashed when written (gfx_mem_written).
- **Pointer input**: an analog cursor (stick) or the mouse over the picture, for a colour wheel and the emblem
  canvas. The menu has buttons only; menu_tune has the mouse for the panel.
- **Lines and outlines**: frames and selection outlines that are not plates (a thin-quad helper would do).

### The stand's sets: no garbage between machines (garageswitch, 2026-11-15)

Owner: "When switching vehicles in the garage there are a few in between frames that look like jarbled garbage."
- **The cause:** a stand change freed the old machine's models and loaded the new one at once, into the same memory of
  the presentation heap. Aurora decodes a frame after the game has gone on, from main memory as the game left it by then
  (gfx_dev.c "Texture writes told"; the GPU takes a frame's list at the next frame's start), so the old machine's last
  one or two frames were decoded after the new load had written over them: the old machine's shape with the new one's
  bytes as its textures (confetti; once its colours). Display lists were not the fault (the DL cache copies them at the
  call). Hidden lockstep runs over 10 CHOOSE switches (`D:\FZero\garageswitch-in\sw10.txt`): 14 such frames at
  `--hfr 0`, 18 at `--hfr 240` (true pictures; their pictures between repeat them).
- **The fix (`menu_garage.c`, "the stand's sets"):** the shown models are G's own fields as before; a change loads the
  new build into a set of its own (`SETS`, three: the next and two given up), shows it (`stand_flip`) and frees the
  set given up once Aurora has drawn the frames handed after it (`stand_tick`: `gfx_fence_passed(after)`, the fence
  Aurora's decoded count passes), as app_races.c frees a race after its cut. A colour change on the machine shown stays on its
  models. `garage_drop` and a course switch's new textures free every set at once, as before. After: 0 at both rates.
- **Held changes** (`garage_stand_hold`, `_pending`, `_flip`): a change can wait loaded until the caller shows it (the
  machine change, below). The draw reads what the shown set holds (`G.on`), not `view`.

### The machine change (render1-vk135, 2026-11-29; it replaced the switch's whip of 2026-11-15)

Owner (2026-11-23): "the Garage should be the same thing. The vehicle should deconstruct/reconstruct when changing"; (2026-11-29)
it replaces the Garage's spin and every other instance of a machine loading, unloading or changing. Every change of the stand's
models (CHOOSE's pick, a machine looked at, a part changed: a new set, `garage_stand_pending`) is held (`garage_stand_hold`) and
goes through THE ONE MACHINE CHANGE (app/app_sceneload.h `app_machine_change`, menu.c `garage_change`): the old machine un-builds
into the room (colour, see-through blue, violet, gone, pulled in to its centre; `machine_out` 0.25 s), the new set is shown once
it is gone (`garage_stand_flip`), and the new machine builds out from its centre (`machine_in` 0.3 s). The look is the scene
load's (Aurora lib/gx/sload*: its machine mode, the rows by their mark MENU_MARK(4)); the numbers are APP_SCENE_LOAD_NUMBERS'
`machine_*` (app_sceneload.c). A new pick during the build takes it over from the picture shown; during the way out the latest
one is shown when it is gone. Colours and paint on the same models change at once. The room not shown, or on its way out: a set
waiting is shown at once. Reduced motion changes nothing of it (no switch turns it off).
- **High refresh:** `menu_host_at`'s kind 3 (the machine) takes the turntable's turn since the true picture, as kind 2 (the
  stand); the machine's look moves its centre by that kind's correction (sload_numbers.cpp `machine_params_of`).

### CHOOSE: the machine raced apart from the focus (garageswitch, 2026-11-15)

Owner: "There also needs to be some feedback as to whether or not a machine is *actually* selected or not." The
machine raced (the edited build, what A chose: a stock machine in any colour, a custom one by its parts, pilot and
colours) has Direction D's selection, a 2 px accent ring with D's tile corners (9) round its cell, easing in over
Standard 200 ms when it moves. The focus is the pad's mark in the text colour: the cell grows as before and its bar
is now white (it was green, the colour that now means yours). Still: scratchpad `garageswitch/choose3d.png`.

### CHOOSE's machines, live (choose3d, 2026-11-15)

Owner: the portraits "can also be 3D models ... rotate as the game does it when you hover". The STOCK shelf's 41
machines are the machine select's own models, drawn live in their cells (menu_garage.c `garage_grid_*`); CUSTOM's
builds keep their stills (each its own parts: one load each), and the stills stand in when the models cannot be drawn.

- **Load** (the select's, sel.rel fn_10_924C): one archive, `vehicle/vehicle_sel.arc.lz` (2,669,529 bytes, 4,893,821
  unpacked), opened by fn_1_12A32C; 41 car entries (fn_1_80058, then the select's detail bit 1 << 1 at +4 and colour
  group 1 << 4 at +8) and fn_1_80C18 into 41 car objects of the menu's own (pres_alloc, 0x440 each), in the Garage's
  instance so everything lands in its zone: 4827 KiB of the Garage zone. One slot of the archive table
  (lbl_1_bss_897AC: 64 slots of 0x6C). simset.py seeds fn_1_80C18 and fn_1_12C5E4 into the presentation's walk.
- **Never in one frame** (2026-11-15, choose3d's second agent): done whole at CHOOSE's first draw it was one 37-60 ms
  frame. Now a *Garage job* (app_races.h `app_garage_post`, app/README-instances.md: "a long load in another instance
  belongs in slices"): `grid_load_in` runs in the Garage's instance in the frame's spare time (`races_budget`, as a
  background race's slices; a background race waits while a job is out, the I/O thread takes one job). The archive's
  file is read and unpacked by the game's own SOM reader a chunk at a time (fn_1_1304C / fn_1_1361C): each chunk's
  read goes to the I/O thread (`app_races_off`, the request not `s_serving`) and the thread is given back there when
  the slice is used; then fn_1_80C18 a machine a step (n = 1, its common-texture load and directory changes as its
  loop does them), `app_garage_yield` between. A job given back mid-way leaves the zone it is in (`pres_away`, the
  app's `app_garage_away` hook) and enters it again after (`pres_back`): pres_enter's state is the process's, and the
  race shown enters and leaves its own zones meanwhile. A synchronous request (`app_garage_call`) while a job is out
  finishes it first (logged); the thumbnails wait (`garage_thumbs_make`). Loaded **ahead** from the menu's start
  (`garage_grid_prepare`, from gui_thumbs: once a session, kept until CHOOSE has drawn them), so the Garage opens on
  them; after a give-back CHOOSE asks again and its cells stay empty until the machines come, then fade in a cell after
  another (12 ms apart, 0.25 s each). Stock stills are made only if the live machines can never be had
  (`garage_grid_state` -1). GARAGE_GRID_AHEAD=0 (tests): no load ahead.
- **Free** (fn_10_95A0's steps, the common textures left to the stand): the archive chosen, fn_1_12C5E4 (the objects'
  colour textures, the objects cleared), fn_1_12A734. Given back 10 s after CHOOSE's last draw (PARTS and PAINT
  between keep them), once Aurora has drawn past the last frame that drew them (the stand sets' rule); without the
  Garage's instance also before a race and at a course switch (garage_drop), as the stand's.
- **Draw**: one scene over the grid a frame (`menu_gx_scene_over`: the region's picture copied, its depth cleared by
  the copy, laid back a pixel wider than the copy so a render scale like 2.2 leaves no cleared column), then each
  machine in its box (the box's viewport) by fn_1_870BC as the select draws it (detail 1, colour 4), from the stills'
  view, lens and light, the lens over a square 1.35 times the still's so the turn stays inside. Machines not owned are
  tinted dark (fn_1_5621C, as the stills' ink). The frame's light counts (lbl_1_bss_6D7A8 + 0x14, + 0x16) are put back
  after the grid: 41 light set-ups in a frame stopped the game with OSPanic "light obj over" / "spec light over".
- **Shelf switch**: a row sliding in shows its machines at its own alpha (it popped in at half its slide): the grid's
  scene is laid back opaque, so `garage_grid_end` lays the kept picture back over each cell that is not at full
  (its still's square: the stills' cells abut) at 1 - alpha (`menu_gx_scene_end_rects`, no copy more).
- **Turn**: the focused machine turns as the select's (a degree a game frame, 60 a second); the one the focus left
  turns back over 0.25 s. At high refresh the two are marked MENU_MARK(5) and (6), menu_host_at's kinds 4 and 5
  (MENU_HOST_KINDS 6): `garage_grid_host` turns each about its own up axis in the cells' view by its speed as drawn
  (`garage_grid_turns`), V T(at) Ry(speed x seconds) T(-at) V^-1. Aurora takes 8 kinds from aurora/gridturn (4
  before: the room, its stand and the stand's machine hold 2-4); an older Aurora leaves kinds 5 and 6 as the true
  picture has them (60 steps a second, as before).

- **Kept at rest** (garagefps, 2026-11-16; the owner: "why does the garage drop to 60fps"): all 41 drawn live every
  frame, and again in each of high refresh's pictures between, took the Garage from about 130 pictures a second
  (before choose3d) to 29-60, true frames lost at the switches. Now each cell at rest (row open, faded in, not focused,
  not turning) has its machine drawn alone once, over black and over white (`garage_grid_capture`: its box's picture
  put aside and laid back after, `menu_gx_tile_aside` / `_back`, a pixel wider so a render scale like 2.2 leaves no
  cleared column), each copied (`menu_gx_keep_rect`, RGBA8 in presentation memory). From then on the pair is laid
  where the machine stands, over the room as it is now (`menu_gx_lay_kept`: black + room x (white - black), the
  machine's own blending by alpha; one quad a cell, in the grid's order) while its key holds: the machine, its
  darkening, its box in EFB pixels, the light record and the models' load (`garage_grid_key`) and the EFB's size.
  Only what moves is drawn live: the focused machine's turn, the one turning back, a row sliding or a machine fading
  in, and a cell not kept yet; the live scene's region is their boxes alone. At most 4 cells are kept a frame, and one
  kept cell is drawn again every 10 frames in turn (a pass the renderer left out, its pipeline not ready, does not
  stay). At rest: 40 laid, 1 live. GARAGE_GRID_KEEP=0 (tests): every cell live, as before; GARAGE_GRID_KEEP_LOG=1
  says the counts every 60 frames.
  - Pixel for pixel (the owner looks at 1440p): a copy is 1:1 only where Aurora's render scale maps its rectangle onto
    as many render pixels as its texture has texels. `menu_gx_rect_exact` grows each kept box by a few EFB pixels to
    such a rectangle (Aurora's float sums: floor(x s), ceil((x + w) s), lround(w s), from `gfx_render_size`, i.e.
    aurora_present_render_size, aurora/exactcopy), and the kept pair, the capture's put-aside too, is laid over exactly
    those render pixels with nearest sampling. An Aurora without the export (or a scale no nearby rectangle fits) falls
    back to the resampled copy (a little softer). Look (wincheck --exact, garage-script.txt, Garage-still copies
    470/720/1100/1440, kept vs GARAGE_GRID_KEEP=0, runtime aurora/exactcopy 8ed63d9 at the 2.2 scale): the machines
    the same pixels; in a 250x200 crop of cells 16% of pixels differ, by more than 8 of 255 only 17, none by more than
    32, all of it the room's backdrop lines (GARAGE_GRID_KEEP=0 resamples the grid region's room each frame through its
    scene copy). Before the 1:1 copies (one resample) 2% differed by more than 32, the machines' edges and textures
    softer. A first try that kept each cell with the room under it froze the backdrop's moving lines under the cells;
    the black/white pair does not.
  - The race's trace.txt and .states byte-equal kept and not (2100 frames, 1982 steps).
  - Paced at 240 (the owner's settings, scratchpad garagefps run2.sh, garage-script.txt: three visits with
    switches), back to back: see the branch's handover numbers.

#### Handover (2026-11-15, the agent that built it; then the second agent: published)

- **Branch** `native/choose3d` (worktree `~/projects/garageswitch/runner`), on stage 1 (29086445, the 38 MiB part with
  the 15 MiB Garage zone). Build: `PROTOCOL_GENERATED=~/projects/native-dev/runner/external/protocol/protocol/generated
  flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/build-fast.sh win
  --to <new folder>` (c1-c7 used). The two simset seeds regenerate the tree (about 2 min the first time).
- **Works** (wincheck at --hfr 240, scripts `D:\FZero\garageswitch-in\grid1.txt`, START then the Garage then two
  rights and a down; `grid2.txt`, the Garage and rest): all 41 drawn live, PASS, no faults. Fixed on the way: the
  light counts (OSPanic), black one-pixel columns at a render scale of 2.2 (lay-back a pixel wider), 41 copies a
  frame (now one scene and one copy for the grid).
- **Frame times** (the PC loaded throughout: the owner's game and other runs, so runs compared across runs differ by
  2-5x; the measure inside one run is the one to trust): `GARAGE_GRID_PHASES=1` turns the grid between the scene
  alone, all 41 and none every 120 frames; scratchpad `garageswitch/phases.py RUN` reads it. Lockstep (gr-ph-ls):
  frame 7.33 / 7.10 / 12.05 ms (scene alone / all 41 / none). Paced at 240 (gr-ph-pc): game thread 7.73 / 8.23 /
  11.61 ms, the interval 16.7 ms in all three. So the 41 machines cost about 0.5 ms of the game thread and nothing
  measurable on Aurora; the textures' rehash was not worth marking them unchanged (not done). Pictures shown a
  second per phase not measured (Aurora logs them every few seconds only).
- **Done after (the second agent, 2026-11-15)**: the load in slices and ahead (above; paced at 240 on the loaded PC,
  scratchpad garageswitch/ft/: before, CHOOSE's first frame 48.1 ms of game thread and a 59.3 ms interval; after,
  the job 7 slices of at most 7.2 ms in the frame's spare time at the menu's start, every frame's game thread at most
  10.9 ms there and at most 15.2 ms through the Garage's opening); the shelf fade; the smooth turn (aurora/live
  cc37231: test gs-turn-x40b, the picture between 40 times as far: the focused cell's mean colour difference to the
  true frame 10 later 15.1 against 26.1 for the still, a cell not turning 0.05). Published with that runtime.
- **Left**: (1) the scene's lay-back pipeline (menu_gx_scene_over, key a41d5afd740c96b1) is in no seed: with a cache
  that lacks it CHOOSE's first one or two frames show the grid's region black (Aurora skips the draw, the copy has
  cleared it); a cache warmed by a visit (menu-dev's, the publish check's) has it. The shipped seed should take it.
  (2) A stand change (A on another machine) is still one synchronous load, 39-44 ms (the stand's car object): the
  same Garage job could carry it, the old machine shown until the new one is in. GARAGE_GRID_TURN_X=N (a test) turns
  the pictures between N times as far.

### Parity with the game's garage (fze.customize.rel, module 3)

| The game's garage | Status |
|---|---|
| Garage room: backdrop (init/sel bands), stand (CUSTOM_BASE) with its pulsing light, the garage light, turntable | done |
| Four stands on a ring (four saved machines at once, CUSTOM_POINT markers on empty ones) | later: one stand, the build being edited (owner's default) |
| Stock machines on the stand | done (all 41, all unlocked) |
| Stock machine colour (four) | done |
| Stock machine own paint (beyond the game, as races do: core paint.cpp Recolor) | done (core FindCarCopy/PaintCarCopy, the stand and the swapped racer) |
| Parts: body, cockpit, booster (25 each), all unlocked | done |
| Part colour: four stock colours per part | engine done (garage_set_part_colour); the rows page still steps all three |
| Part colour: own paint (colour wheel, brightness) | engine done (per part RGB, on the stand and racing); no editor page yet |
| Pilot choice (41, FZCAR_SEL) | done (names from .data 0x212A8) |
| Machine setting (acceleration / top speed) | done (every whole value 0 to 100) |
| Machine name from the parts (never typed) | done (fn_1_14FEAC) |
| Stats view (the parts' grades, weight, the stats sum fn_1_14F6F8) | engine done (garage_stats_of: letters, weight, part grades); the chart fn_1_13EF64 and the page not |
| Save a build | done (garage-builds.json) |
| Load / delete / reorder saved builds (the stands' records) | load and list done (engine); delete and reorder not |
| The racing machine becomes the build | done: route C, the live swap (below) |
| Emblems: editor, pasting onto the body, the emblem draw fn_1_FCFA4 | later, tied to accounts (below) |
| Shop, tickets, unlocking parts | out: everything unlocked |
| Memory card screens (save to card, the garage's records on card) | out: replaced by the program's file |

### Emblems (later, tied to accounts)

The build keeps an `emblem` slot (a reference, 0 = none). The game's emblem draw (fn_1_FCFA4) takes a parts record
with flag 0x04000000 at +0x390 and the emblem texture's record. Emblem support needs:
- an editor: the game's own (64×64, RGB5A3) or ours;
- storage per account, with the image kept beside the build;
- travel online: the image hash in the match start, the image fetched from the account service, loaded into
  presentation memory, and drawn through fn_1_FCFA4 for the seat.

### Checks (2026-11-14, Windows RTX through wincheck)

- g16, g17 (lockstep): the way in and out, frame by frame (sheet.png), and stock, custom and parts changes on the
  stand. g17 has the backdrop.
- gtA/gtB: the race trace with a Garage visit is byte-equal to one without, step for step, up to the leave (step
  901 of 1182, when the race block takes the build). The machines' state blocks agree up to the same step.
- g17's WAV: the level rises 0.5 s after entering (Feather) and falls back to the race's mix after leaving.
- g19 (paced, 9,400 frames in 193 s, a 2,500-frame demo race): the Garage open through two course switches (the
  stand loaded again after each, the race's common textures being new), left at menu frame 5,500, the next demo race
  racing the custom build; PASS, no stop.
- g20: a custom build's parts in their own colours on the stand, as the race paints them (a garage record holds the
  part's stock colour 0 word where the race entry holds 0).

- Core tests after the CustomEntry split (2026-11-14, garage agent's last run): every core source and test built with
  g++ -O1 -Werror against the protocol at 33d9c8c, linked with -llzma. The test program exits 0, test_custom's exact
  entry bytes included. The same race block bytes come from the same match file.

### Route C: the live swap (garage2)

Leaving the Garage makes the followed seat's machine anew in the running race (`garage_race` → `garage_swap`, on its
own stack, the locked cache kept), with the set-up's own functions:
- **the racer** (0x620): two creations are made on copies of the racer and every block it points at (the CPU record
  0x484, the four 0xC0 blocks 0x488..0x494, 0x498, 0x49C: fn_1_22F90 resets them, so they are copied too). One copy
  gets the old build, the other the new one (fn_1_2277C with fn_1_83070's stats: the machine table's row or
  fn_1_14F6F8 of the parts; fn_1_14FEAC's name; the id +6; fn_1_C489C for the CPU record). Pointers inside the copies
  are relocated. Only the bits in which the two creations differ are written into the real racer: what a creation
  derives from the build, never the race's own state. GARAGE_SWAP_CHECK=1 snapshots main RAM and fails loudly if a
  creation writes outside its copies.
- **the car object** (0x440): the set-up's loader fn_1_818BC on a one-seat list, built from the seat's entry
  (.bss 0x25E9C) with the new id, colour bit and parts. It loads into presentation memory. Then the pilot
  (fn_1_A7294, fn_1_A744C) and the burner records (fn_1_983CC; the old ones are unlinked first). A stock machine in
  own paint is painted by core (paint.cpp FindCarCopy/PaintCarCopy, app_core_car_copy/_paint).
- The set-up's car object is kept and put back before the race frees its cars (fn_1_85688: an app-sites row calls
  `menu_garage_cars_end`), so the race's heap frees only what it allocated. A reswap frees ours first
  (fn_1_7F658, fn_1_A7728, fn_1_14DBCC; no leak across three swaps).

**Proven equal**:
- A swap to the same build (the identity) leaves the trace byte-equal to no visit: c10291f3 over 1182 steps, states
  files equal. This holds on Linux and Windows, after every merge, and with the stats and the saved list called.
- For a swap to a custom build, the creation-only fields (id, name, inertia 0xAC..0xB4, the max lengths, the four
  wheel and four point positions) equal the next race's set-up creation of that build (garage2/tools/swapcheck.py).

**Refused from the textin merge to 2026-11-15 (garagelive):** the swap's 1 MiB stack is a `pres_take` block, and the
font field grew with Latin-1 and Latin Extended-A (the menu's GX block 3189 KiB of the 4 MiB), so the stack was not
taken, `garage_init` did not check it, and every swap was refused ("from the next race's set-up"). Now the blocks are
5 MiB (4293 KiB used after the thumbnails and the title's art), `garage_init` fails loudly without the stack, a refusal
logs its reason (`garage: swap: not now (...)`) and a failed `pres_take` logs what was left.

**The choice kept** (garagelive, 2026-11-15):
- **Saved:** leaving the Garage writes the build into settings.json's `racer` as the launcher keeps it
  (Settings.cs RacerProfile; `app_settings_racer_put`): `machine` and its look in `looks` (`stockColor`, or `null`
  with `color`, and `setting`; WithMachine keeps the old machine's look), or `custom` {body, cockpit, booster, pilot,
  colors} with its setting in the look of `machine`. The file is written with Options' members too, so a start with
  no file yet keeps its own picture settings. Without `--data` nothing is saved.
- **At the start:** `garage_init` races the kept racer (`app_settings_racer_get`, LookOf): swapped into the running
  race (the menu starts after the first race's go). A file with a racer (the launcher's, or the default one Options
  writes with a name) is the machine raced.
- **No machine chosen** (owner's word 2026-11-15): a player with no racer (no settings, no `racer`, or one without a
  machine 0-40) races the Wild Goose, setting 100, stock colour 0 (`app_core.cpp` DEFAULT_MACHINE = 5: the disc's
  game/cardata.lz names its entry 5 Wild Goose). `app_settings_racer_get` returns 1 with that build: the demo races it
  at the start, the hello sends it online, and the default racer Options writes with a name (and the Garage's first
  write) has machine 5; the lobby session's `Racer` default too. A racer the player chose is read and kept as before.
  The launcher still defaults to Red Gazelle (Settings.cs RacerProfile.Default, machine 0).
- **Course switches and the game's controller options:** the race block holds the machine, setting and a custom's
  entry. A stock machine's colour or own paint is not in the block: `garage_frame` paints the seat's car copy once the
  next demo race runs (core's paint, as boot.cpp PaintMachines does a race's racers).
- **A race from the menu (Solo, a lobby's):** it starts from the boot's state (app_fresh.c restores main.rel's .bss,
  the archive table with it), so `garage_drop` gives the stand's and the thumbnail's models back first
  (`app_menu_race_fresh`, app_direct.c). Before, the first stand change after the race freed a slot the table no
  longer held: OSPanic "ArchiveFreeARC: Current work is already freed" at the demo after a Solo race in any machine
  but the demo's own. Back at the menu, `race_back` swaps the build in again.
- **A course switch behind the menu (two races, app/README.md "Two races at once"):** the cut copies presentation
  memory into the new arena, but the old race's tables (the archive table, its car objects) die with it. So
  `garage_races_leaving` (app_races.h `app_races_leaving`, app_menu.c, just before every cut, the old race still
  running) gives back the stand's and the thumbnail's models (`garage_drop`) and the live swap's model
  (`menu_garage_cars_end`); the stand loads again at its next draw in the new race. Before (crash-shop, 2026-11-15):
  the first stand change after a switch (the Shop's preview, CHOOSE's) freed the old race's archive slot in the new
  race's table, OSPanic "ArchiveFreeARC: Current work is already freed"; and the first race from the menu after a
  switch hit the same panic at the demo race's teardown (the swap's model, W.on still set, the new race's car objects
  at the same address). The background race now takes the shown race's race block when its load begins (app_races.c
  `app_races_hold_title`), so the Garage's machine races on after a switch (it fell back to the launch file's); a
  build raced while the next race loads is swapped in once it runs (`garage_frame`, `G.cut`). The background race's
  set-up makes no emblems (`menu_emblems_setup`, `app_races_background`), and the cut gives the old race's back.
- **Since stage 1 of app/README-instances.md (2026-11-15)** the two paragraphs above hold only without the Garage's
  own instance (`APP_GARAGE_INST=0`). With it, the stand, room, thumbnails, previews and swap models are loaded in
  that instance (its archive table, its car objects) and no race's tables hold them: `garage_drop` and the cut's
  give-back do nothing; at a cut only the live swap's loan ends (`loan_end`), and the emblems and the swap's pilot go
  with the old race's lease (`menu_emblems_forget`).
  **The loan at a live fade's cut** (fadeemblem, 2026-11-16): the old race runs and draws on for the fade (0.8 s) with
  the loan's models, so a loan ended at a cut is held (`W.held`) until the outgoing race is freed
  (`app_races_outgoing`: fading, or dying until Aurora has drawn past it), then given back once drawn past as any
  loan; its pilot is not freed at the cut (it lives in the old race's lease, freed with the race) and only the loan's
  copy forgets it, so the fading machine keeps its pilot. Before, the models were given back three frames after the
  cut: the fading Wild Goose drew its body in multicoloured noise (owner, menu-dev ecb1f6d7), and hidden runs of the
  same build faulted a few frames later (6 of 6, one paced: a write at a bad guest address in fn_80009AA8, a heap link). Checks
  (wincheck, hidden, `--demo-frames 300`, START only): no fault in 6 runs over 1-3 fades, shots in the fade at
  cut+1..+20 clean (seeds 1-3); traces and states of every race (APP_TRACE_RACES) byte-equal with ecb1f6d7 on their
  common steps, live fade and APP_LIVE_FADE=0 alike. Left: a second loan ended during the same fade (two swaps within
  0.8 s) still gives the held one back early (only two loan pairs).
  Checks (wincheck, hidden, scratchpad crash-shop): gs-base1 reproduces the panic on native/dev a8cb2ca0 (CHOOSE's
  preview after a cut); gs-fix1 (five cuts in the Garage, previews across them, the build carried: "machine 4" at
  every later set-up), gs-fix1-shop (the Shop's list previewed across two cuts), gs-fix1-block (a build raced during
  the load, swapped in after the cut); Solo after a cut equals its launch file (600 steps, trace and states), and a
  Solo race without a switch is byte-equal to a8cb2ca0's (whole trace and states).
- app_libc.c's sprintf reads %s arguments in presentation memory as guest addresses (the swap's stack is there: a
  custom's first name, a name-cache miss at the start, faulted).
- Checks (Linux runs, scratchpad garagelive/lx): swap at leaving (log "swapped in the running race"); kept across a
  course switch, a restart, title and Back, the controller options and a Solo race; stock colour, own paint and a
  custom kept; a Solo race's trace and states byte-equal to native/dev's with the default machine. Windows wincheck
  glive2: Iron Tiger behind the main menu after leaving.

**A build raced already is not swapped again** (garagefreeze, 2026-11-15): leaving the Garage after only looking at
other machines swapped the same build in again, the car object and the pilot loaded anew from the disc on the window's
thread (the owner's 4.9 s freeze, app/README.md "The disc's files kept open"). `racing_already` (the race block's
machine or parts and pilot, and the look the last swap gave, `G.raced`; the setting acts from the block alone) skips it;
the log says "already racing it (nothing made anew)". A real swap logs its time, disc reads and files opened.
`GARAGE_SWAP_SAME=1` (tests) swaps it as before.

**The pilot's files from the disc** (crash4b, 2026-11-16). A Solo race's second hand-back faulted in the swap's pilot
load (a read at guest 0x01B87718: fn_1_A7294 -> fn_1_A7E60 -> fn_1_12ADC8 -> fn_1_D35B0 -> fn_80071100 ->
fn_80078DA8). fn_1_A7E60 takes the pilot's .tpl and .gma from the race's archive slot the car object names (+0x324)
unless it is -1 (then from the disc). The game relocates a file inside that archive in place, once (its offsets made
addresses), and the set-up loads each seat's pilot from its slot once. The car object copied from the Garage's instance
carried the Garage's slot number, which names another seat's archive in the race: 0, then 4, then 5 over three
swaps. While that archive held another pilot the file was not found there and the disc served it. Slot 5 was seat
20's, a CPU racing Wild Goose's pilot, so the files were relocated a second time and read through addresses made
twice. `swap_model` now sets the slot to -1 before the pilot's load (`CAR_PILOT_SLOT`). The set-up's object, with its
own slot, is put back for the teardown as before.
Checks (Windows hidden lockstep, Solo with two demo cuts, a 1-lap race twice, results left: scratchpad crash4): before,
the second hand-back's swap faulted every time (s2, s4, s5); after, s6, s8, s9 ran both races and three swaps to the
frame limit, and an online finish (w7) went on to the demo. The race is unchanged: Linux traces of the same run
(t1, t3 before, t2 after) have both races and the demo after each equal in trace and states (2967 and 2904 steps;
the demo before the race differs between any two runs by its cuts' host timing).

**The machine's own shadow after a swap** (shadowfix, 2026-11-16; the owner's screenshot: Blue Falcon on the main page
over a wide, flat shadow, Golden Fox's). The game draws each machine's shadow picture once (CarShadowPreRend
fn_1_568F8: the record's +4 bit 0 says drawn; facts CAR_SHADOWS), from the car object its record names (+0x44,
fn_1_568EC), which is the seat's car object the swap loads anew in place. With the bit left set the shadow kept the
silhouette of the machine the race was set up with: the title demo's race block races Golden Fox (machine 2), and the
kept racer is swapped in at the start, so every start with a kept racer showed it, and every Garage change after.
`swap_model` now clears the swapped seat's bit (`shadow_again`, after checking the record names that car object): the
game's own task draws the new model's silhouette in the next picture and sets the bit again, as at a race's start and
as app_races.c's `shown_shadows_again` does after a cut. Memory of the drawing only. Checks (wincheck, lockstep, hidden,
the same menu script, a kept racer Blue Falcon; scratchpad sf-before3 / sf-after1): the start's Golden Fox -> Blue
Falcon, then the Garage to Golden Fox, Little Wyvern, Super Piranha and Blue Falcon again: before, every shadow was
Golden Fox's; after, each machine's own. The trace (4882 steps) and its states are byte-equal with and without the fix.

**Not equal** (by design or not done):
- the race's own state carries over from the old machine (speed, place, energy);
- the model sits in presentation memory, not the race heap;
- the burner list's order changes;
- the byte counters at .bss 0x6D82C+4/+8 keep the set-up's values;
- the parts-seat count (.bss 0x6D83C+0xC) and the parts pool are unchanged;
- the results records are not rewritten;
- emblems (fn_1_82C70) are skipped.

### Handover (garage agent, 2026-11-14)

garage2 owns the Garage engine from here: the live swap (route C), per-part paint, saved builds, stats and Feather's
level. menugx owns menu_gx.c. The engine's interface is `menu_garage.h`, and "The engine and its pages" lists what
menu_gx.c lacks. The scripts the checks used (s1.txt: in, edit, parts, save, out; s2.txt: a long stay through
course switches) are in D:\FZero\garage-check.

### Debug switches

`GARAGE_TEST=AMOUNT` draws the room at this much over any page (tests).
- `GARAGE_TEST_BUILD`: the edited build at the Garage's opening:
  - "custom B C K P c0 c1 c2 S" (part numbers within each kind, colours 0-3 or #RRGGBB);
  - "stock M c S";
  - "saved N" (the saved list's build N).
- `GARAGE_TEST_LIST=1`: the saved list's labels go to the log.
- `GARAGE_TEST_STATS=1`: every machine's and part's stats, and the edited build's, go to the log.
- `GARAGE_SWAP=0`: no live swap. `GARAGE_SWAP_CHECK=1`: the creation's write check. `GARAGE_SWAP_MASK=FILE`: the
  swapped bits.
- `SOUND_PB_LOG=1` (app_sound.c): each looped PCM16 voice's VE and main mix when they change (the BGM level trace).
- `GARAGE_HALO_LOG=1`: each picture of the room, whether the sorted list's translucent parts (the stand's blue ring)
  are drawn under the room's projection, and whether the emblem projectors were made in it. `GARAGE_HALO_OLD=1`: the
  room's projection not put back after the projectors (the blink of before, to compare). `GARAGE_OUTLINE_LOG=1`: each
  rectangle the picker lays back (`over` the live grid's, `tile` a capture's, `edge` an outline's), and whether it
  copies 1:1. "The ring's blink and the grid's box" below.

### The ring's blink and the grid's box (native/halo-steady, 2026-11-20)

Owner: "Everytime something is changed related to the vehicle in the garage, the halo ring below it flickers", and
"some kind of 'box' that messes with the background look ... a visual distortion" round the machine picked.
- **The ring.** The stand's blue ring is a translucent part of init/custom's stand: fn_1_55210 queues it in the sorted
  list and fn_1_545B8 draws it at garage_draw's end, with the projection then current. A change of the stand's machine
  (paint, emblem, part, setting, another machine) makes the stand's emblem shells again, and in that picture
  `stand_emblems_draw` runs the projectors' depth pass (fn_1_FD844) in a put-aside 128 x 128 corner: menu_gx's
  aside/back and the tile's end left the menu's 2D projection and the full-EFB viewport in place, so the emblems, the
  trail and the ring went out under the wrong projection: the ring gone for one picture (hidden lockstep run at
  2560x1440, the owner's data, two SETTING steps: the ring's arcs at 113/92/106 against 133/132/160 the pictures
  either side, and 98/104/106 against 135/174/165). Not the machine's reload: the stand's model, its pulse (its clock
  and texture matrix, logged per picture) and its sets never changed. Fix: the room's projection, viewport and
  scissor kept around the depth pass and put back.
- **The box.** The live grid's scene (`garage_grid_begin`, `menu_gx_scene_over`) put its tile (the boxes of the cells
  drawn live: the focused, turning machine) aside and laid it back by a quad a pixel wider each way, filtered, its
  texture clamped. At 2560x1440 the render scale is 4 x 3.214: the tile copied with its texels off the render
  pixels, so the background under it came back resampled, and the copy's last column and row stretched over one EFB
  pixel past its right and bottom edges (columns 688-691 and rows 675-677 equal to the last inside, measured). Fix:
  the rectangle put aside is one around the tile that copies 1:1 (as the captures' and the outlines' already were),
  laid back texel for render pixel, nearest; menu_gx_scene_end and _end_rects lay it at the copy's own render pixels.
- **The line** (native/garage-line, 2026-11-20). Owner: "The line still shows up in the garage, but it's less
  noticeable now": a thin light line across the bottom of the focused machine's rectangle (the white outline's), under
  the machine below it. Only with Anti-aliasing 4x MSAA (the owner's `auroraEdges` 4).
  The outline's passes (menu_gx_edge_kept, _image, _lay) drew r_quad, a quad of the rectangle's own EFB edges: at
  2560x1440 the focused cell's r is EFB rows 248-329, its bottom edge at render row 330 x 3.214 = 1060.6, inside
  render row 1060. The scissor (floor/ceil) lets the whole row through, but the quad covered only the samples above
  1060.6: the mask M = 1 - white + black kept the background's picture in the others, the blur carried it a row up,
  and the outline's white was laid along rows 1059-1060 (measured: mean +130 in R+G+B over the rows beside, 72 to 320
  across; none in the same run with `auroraEdges` 1). Fix: r_quad is rect_quad_off, rect_quad with texture offsets: the quad
  over r's render pixels whole (floor/ceil, texel for render pixel when r copies 1:1, else a pixel wider, clamped), as
  the lay-backs already were; edge_image's black fill the same. After: rows 1059-1060 as the rows beside (+1 to
  +4), no line in 27 shots of the focus moving down to Blood Hawk and turning (the owner's data, hidden lockstep).

### Handover (garage2, 2026-11-14)

Engine steps 1-6 are done and published:
- e79abbe5: the live swap;
- a405ce91: per-part colours, own paint and saved builds;
- 8e843827: stats and Feather's level.
Also d6cf8e5e, the crash fix for opening GARAGE on Windows: menu_pose_blend through a thunk in app_menu.c.
publish-dev's start check now opens the Garage twice.

What is left for the engine:
- delete and reorder of saved builds;
- the stats chart (fn_1_13EF64);
- the four-stand ring;
- emblems;
- a swap in real (non-demo) races, where the seat entries and the race block differ.
garageui owns the pages. The rows page uses only part of the API (no per-part colour, paint, saved list or stats yet).

Windows picture checks (wincheck, all PASS, looked at), in scratchpad/wincheck:
- g2a, g2st, g2th, g2b: custom, stock, three swaps and a course switch, after a merge;
- g2p1: per-part colours;
- g2p3, g2q1: own paint on a stock machine;
- g2s4, g2q2: a saved build from the 604-entry list;
- g2q3: a custom machine with a painted cockpit;
- bf-garage, bf2-garage: two Garage visits after the crash fix;
- g2st5: stats;
- g2fe: Feather's level.
Core tests: TestOneCarsPaint passes. In this worktree, test_pace (timing, under load) and test_minimap (needs the
launcher's PreviewPlacement.cs) fail and touch nothing of this.

Test scripts are in D:\FZero\garage2-check: sid.txt opens and leaves, s1.txt edits and saves, sthree.txt does three
swaps and a course switch, check-garage.txt is publish-dev's, and many.json is the 604-entry list. Linux runs (no
picture, ~8 s): scratchpad garage2/lx/run.sh.

## The Garage's stations (garagebuild, 2026-11-15)

The owner's design: Orbit's stations with Teardown's per-part moments (scratchpad `garageui2/DESIGN.md` and its stills).
`menu_garage_ui.c` replaces the placeholder rows. It uses the engine (`menu_garage.h`) and the draw layer only.

- **The ring:** five stations, CHOOSE, PARTS, PAINT, EMBLEM and SETTING, at the stills' angles.
  - The C-stick's left and right (a flick; keys `[`/`]`, script letters `[`/`]`; `MENU_BTN_CLEFT/CRIGHT`) swing the
    camera round the stand; on the Garage page the C-stick is not the analog cursor (`menu_cstick_buttons`). L/R
    (keys Q/E) switch CHOOSE's shelves, PARTS' part and PAINT's tab. The swing is a pure function of the menu clock
    (`gui_camera`), so the pictures between follow it: at 240 Hz, 3240 of 3240 were on the path.
  - The camera stops are tune values `garage.<station>.stop` (angle with the nose at 90, height, distance, look height)
    and `.lens` (mm, shift x, shift y). The menu has one lens, so a station's lens is kept by scaling its distance, and
    its vertical shift by its look height.
  - The way in lands on CHOOSE's stop; the way out starts from the station shown (`garage_rest_camera` in menu.c).
- **SHOP is in the ring only with Options' "Follow the game's progression"** (section "The game's progression"): it
  stands at 0 degrees and the ring has six stations; with the switch off it has the five above.
- **The frame:** GARAGE (78/1080, drawn in 2D where the main page's word lands), the dial (the current station
  largest, with the green bar; EMBLEM greyed), the control line and the headline (name, letter tiles, weight).
  - Everything flat is drawn in 2D (the picture's 1080ths) and fixed to the view (MENU_MARK(0)).
  - On a swing, the rows fold shut toward their left edges and the new ones open (DESIGN.md 6: `garage.station_time*`).
  - No text is smaller than 28/1080.
- **CHOOSE (owner 2026-11-15):** shelves CUSTOM | STOCK | MODS, L and R between them (no wrap), opening on STOCK.
  Each is a 7 x 6 grid (94/1080 cells) that never re-sorts, with the focused machine's strip under it (name; BODY,
  BOOST, GRIP, weight, pilot). No tiles, frames or wells (owner: "the grid should just show the machines on no box"):
  each cell is the machine itself, a thumbnail with a clear background drawn with its alpha. All at full light
  (owner: "why are the machines so dark"; they were dimmed to 66 %): the focused one grows 16 % over 0.12 s with D's
  green bar under it.
  - Thumbnails: one three-quarter view and one scale for every machine, so sizes compare honestly (not normalised).
    The view is from the machine's right, the side the Garage's camera sees at CHOOSE, under the stand's own light
    (the garage's light record, the same call): seen from the left the machines caught less of it and looked dull.
    The 41 stock machines first, then the saved builds, from the menu's start (`gui_thumbs`, called from
    `menu_overlay` after 2 s, so the Garage opens on them): `garage_thumb_ask` loads a build into objects beside the
    stand's (`thumb_swap`), `garage_thumbs_make` draws it in a 128-pixel EFB tile cleared to alpha 0 twice (the paint
    callback's colours reach the renderer a picture late) and keeps the second as an image (`menu_gx_tile_keep`, an
    EFB copy with its alpha). One every fourth picture; models freed three pictures after their last draw (freeing
    the stand's own mid-frame broke the renderer's stream). Each fades in over 0.2 s when it arrives. Kept for the
    session: 64 KiB of the presentation heap each (41 stock + 10 saved is about 3.2 MiB; about 6.2 MiB stays free).
    A build no longer saved (an edited one's old look) has its image copied over by the next one made
    (`menu_gx_tile_keep(into)`). Drawn 2 texels in from the edges: an opaque black line showed along the top edge.
  - STOCK: the 41 machines by number.
  - CUSTOM: "+ NEW" first as a plain glyph (A or Y: a new custom, to PARTS; resting on it previews what New starts
    from, the edited machine's own custom parts), then the saved builds in the file's order.
  - MODS: "No mods installed" until the program loads mods.
  - Resting 0.15 s on a cell previews it. A sets the build, START races it. The wheel scrolls a grid with more rows than
    it shows; a click on a shelf's name switches to it.
- **PARTS:** a custom machine opens, using `garage_open` (engine).
  - How it opens: the body's two attachment points in the parts record (+0x23C the cockpit's, +0x228 the booster's)
    are moved for the game's own `fn_1_14E2DC` and put back after it; the body's own offset is a translation of mtxA.
    When closed, the draw is exactly as before.
  - Tags join the parts (`garage_part_anchor`), placed outward from the machine (kept right of the grid).
  - The parts (owner 2026-11-15: a 5 x 5 grid per kind, as CHOOSE's, no boxes): L and R switch BODY / COCKPIT /
    BOOSTER (the row above the grid, as CHOOSE's shelves, the open part's tag following); the stick or d-pad moves in
    the 25 parts (ids 0-24, 25-49, 50-74, the game's order). Each cell is the part alone as a 3D thumbnail with its
    grade letter (green for A) and its weight against the fitted part's ("Fitted" on that one) under it, at 30 and
    28/1080. The focused part grows 16 % with D's green bar; resting 0.15 s on it puts it on the opened machine (a
    preview, its own colours; the tags name what the stand shows) and BECOMES gives the name under the grid. A fits
    it, Z held shows it on the closed machine, Y opens the pilots (the old bowed column, in the grid's place).
  - Part thumbnails (`garage_thumb_ask_part`): the part alone in the thumbnail's parts record (fn_1_14DB48's own steps,
    fn_1_12AB38 and fn_1_14D728, with the other two slots -1) and drawn by the game's own draw of its kind
    (fn_1_14DEC8 the body; fn_1_14E09C / fn_1_14E1E0 a cockpit or booster at a point), centred on its model's bounding
    sphere (the GCMF's +0x8, +0x14). One view and one scale per kind (`PART_VIEW`: bodies and cockpits from the front
    right, boosters from behind; the scale chosen by looking at all 75, so sizes compare within a kind), in a 96 x 64
    EFB tile (the parts are long and flat). Made by the same queue (`gui_thumbs`, one every 4th picture), after
    CHOOSE's, first when PARTS is open (its kind first): the 75 take about 5 s. 24 KiB each, 1.8 MiB for all 75
    (with 41 stock and 10 saved machines about 4.4 MiB of the heap stays free; each further saved build takes 64 KiB).
  - With the game's progression followed, parts not owned are locked (section "The game's progression"): one per-cell
    draw path (`draw_part_cell`) and one pick path (`part_pick`) ask `progress_part_locked`.
- **PAINT:** tabs (BODY, COCKPIT, BOOSTER; MACHINE for a stock machine; TRAIL greyed), swatches 1-4 and YOURS (the
  kept one framed white), RICHNESS and BRIGHTNESS bars, the hex value, and the hue ring in 3D round the part (MENU_MARK(1)).
  - The ring lies on the stand's floor (GARAGE_STAND_Z), as the stand's own blue graphic, and is drawn after the room
    tested against the room's depth (`menu_gx_3d_scene`: the menu camera's perspective with garage_draw's near and far
    planes over its scale, LEQUAL, never written), so the machine hides it where it stands in front (owner 11-15: it
    was drawn over the machine). The 2D stays on top (`menu_gx_2d`/`_3d` turn the test off again).
  - Moving previews; A keeps; B drops the preview.
  - A stock machine's swatches are its four sets' colours as the launcher shows them (`garage_machine_colour`: core
    paint.cpp `StockSwatches`, a port of Launcher.Core MachinePaint.Swatches: the texels of mip level 0 that differ
    between the four opponent-set files, each file's dominant colour lit to ~220), made once a machine. They also
    give RICHNESS, BRIGHTNESS, the hex value and the ring's knob their colour (before, a stock set had none: empty
    tiles, a black RICHNESS bar, an empty hex box).
  - A stock colour reaches the stand as own paint does: its copy is given that colour's stock file (core PaintCarCopy,
    as the race's seat is) and drawn as colour 0. The game draw's colour argument alone left it in colour 1's look.
- **SETTING (owner 2026-11-15: "The speed curve should follow how the game does its curve. It is calculated and much
  smaller"):** the machine select's own panel, at its own size under the stand: the curve is 230 x 143 of the game's
  640 x 480 (the one-player panel, sel_static_disp .rodata 0x8A5C), so 518 x 322/1080. The curve is the game's
  (`garage_curve`): fn_1_139440's numbers, the machine's parameters (a stock machine's row of the machine table, .data
  0x28060; a custom's from its parts, fn_1_14F6F8), fn_1_22B10 with setting / 100, then 750 steps of fn_1_229EC, every
  tenth step's speed and the last one's drawn as h * speed / 6.0 (.rodata 0x87DC), with the game's own curve constants
  (SEAT_SETTING 0 for the call). It follows the knob as it glides (the whole value shown). It is drawn as the game draws
  it: a strip from the foot up to each point, each point's colour the panel's shimmer (`garage_curve_colours`): a
  triangle wave between .rodata 0x8B88 (yellow) and 0x8B8C (cyan), phase 1 + 0.5 i / 750 - (frame % 220) / 220, mixed
  as fn_1_539CC does, alpha 0xA0. The game's red and blue (0x8B90, 0x8B94) are for a player who has decided, which the
  Garage has no moment for. The title BALANCE stands at the panel's top left (the one-player panel's picture 0x9B03
  carries it; fn_1_1375C0 writes the text only on the 2-4 player panels). The bar runs along its foot
  with the knob (D's green plate, the value on it); ACCELERATION and MAX SPEED stand at the bar's ends, as the game's
  words do. The ends' numbers are gone (they were 100 - value and the value: not the game's). Y sets the game's
  default, 50.
- **A new player's setting:** `garage_begin` starts at 50, the machine select's own (sel.rel fn_10_4D78 sets
  lbl_1_bss_8B3A0+0x9F to 50). Before this it was the demo seat's 100.
- **Saving:** leaving (B, START) keeps a custom or painted build in `garage-builds.json` when the list lacks it.
- **Mouse:** a click acts on the item under it (dial names swing there, drum and swap rows, tags, swatches, the make
  plate, the hints). The wheel scrolls lists and steps values. Dragging works on the ring, the bars and the rail
  (`menu_pointer` each frame); the look is pointer_active (MENU_LOOK_SLIDE / _SLIDING: the ring, the bars, the rail),
  pointer_active too for the machine turned on its stand and the emblem's square (MENU_LOOK_GRAB, owner 11-28).
- **Buttons:** `MENU_BTN_L/R/X/Y/Z/START` (menu.h). START is never OK (since 2026-11-20): it acts only where a page
  gives it its own job (the title view, Practice, a pause menu, the on-screen keyboard's Done, a password's Join, the
  Garage, the lobby's READY or REJOIN, the machine choice); elsewhere it does nothing.
- **Not done:**
  - the stock offer's 3D part pictures (its parts are listed in words);
  - favourites;
  - typing in the hex box (X);
  - TRAIL's colour (no engine call);
  - the emblem editor (waits for accounts);
  - mouse input never ran in a test: the rules allow no mouse.
- **Checks (Windows RTX, wincheck):**
  - The demo/f2/mines/custom traces are equal to c1ef405a's.
  - plain, practice and AX pass; AX's 1701 picture sums are equal.
  - A paced tour (every station, a part fitted, a colour previewed, leave) never went above 16.9 ms a frame.
  - In the scratchpad's `garagebuild/` folder: the tour is `tour.txt`, the checks are `checks.sh`, the shots are in
    `send/`.

## The game's progression (nativeprogress, 2026-11-15)

The owner's rule (2026-11-13): everything is unlocked; Options' "Follow the game's progression" (page GAME, Off by
default, settings.json `followProgression`) makes a player follow GX's own progression instead, machines included.
Online always has everything (no lock is asked there).

- **The state is the game's.** main.rel's progression block, `lbl_1_bss_7F0C0` (0x5360 bytes, TU spline.c):
  - +0 machines owned (41 bits), +8/+0x10 parts owned (75), +0x18 machines on sale, +0x20/+0x28 parts on sale;
  - +0x48 and +0x50/+0x58 the shop's NEW marks; +0x60 story records; +0xF4 course records;
  - +0x48F8 tickets (at most 99999); +0x4900.. the items (story chapters, AX courses, staff ghosts); +0x4956 cups
    cleared per machine.
  - Every read and change is the game's own function (`fn_1_F7BE4`, `fn_1_F809C`, `fn_1_F9028`, `fn_1_F8D10/38`,
    `fn_1_F7CAC`, `fn_1_F8214`, `fn_1_F946C` + `fn_1_F9888`, ...; seeds in simset.py's APP_SEEDS), run on the record's
    block put in the block's place for the call and taken out again (`block_in`/`block_out`: the TU's .bss span and the
    game's random seed are saved and put back), so a race never sees the record.
  - The parts' NEW marks are read by hand (+0x50/+0x58): the game's `fn_1_F8158` needs `__shl2i`, an MWCC helper the
    runtime does not have.
- **The record is the game's save file:** `DATA/progression/8P-GFZE-f_zero.dat.gci` (Dolphin's frame: the 64-byte
  directory entry, then the save's 0x8000 bytes). The game data (0x59E0 at 0x2060, main.rel's `lbl_1_bss_718E0`) holds
  the block at +0x1C0, scrambled by `fn_1_F85A0` and read back by `fn_1_F8918`; the checksum is `fn_1_1563E8`
  (CRC-16 from the third byte). A new save is the game's (`fn_1_F7A20`: 4 machines, 3 parts, 1 item, 0 tickets) and
  is written only when something changes (a temporary file, then a rename).
- **Import:** `--import-gci FILE` checks the file as the game's load does (checksum, kind 1, version 11) and as Dolphin
  names it (GFZE, 8P, f_zero.dat, 4 blocks), then copies it as it is into the record. The player's file is only read.
  A damaged or foreign file is refused with a plain reason in the log. From the menu: Options > GAME > Import save
  (shown with the switch on; app_menu.c `import_save_ask` / `import_save_frame`: the system's file dialog, opening in
  the Saves folder, the record's own; the same check, the reason in the row's line). The chosen file is only read: its
  bytes become the record, written into the Saves folder as the player's save; the file stays where it was.
- **With the switch on:**
  - CHOOSE draws locked stock machines dark and can't pick them; the strip says LOCKED and why ("In the Shop for N
    tickets", "Not in the Shop yet", or for a custom "Uses parts or a pilot you have not bought").
  - A locked edited build is changed to the first owned stock machine when the Garage opens and when Solo -> RACE is
    set up (`progress_keep_build`); RACE's MACHINE row steps over locked builds.
  - SHOP joins the ring at 0 degrees: MACHINES / PARTS / ITEMS pages (L R), a plain list (name, price or Owned),
    the tickets at the top right, a detail line (letters and weight, a part's grade and weight, an item's kind). A
    buy is the customize.rel shop's rule (`fn_3_AE74`, `fn_3_7038`, `fn_3_680C`): on sale, not owned, enough
    tickets; the record is written. Prices are the game's tables (.rodata 0x3DD8, 0x9CDC, 0x6E38).
  - Machines not yet on sale show `? ? ?`.
- **Not done:**
  - Tickets are earned only in Grand Prix and Story (the game's rewards in winning.rel and story_mode.rel); neither
    runs natively yet, so tickets come only from an imported save (tests: `PROGRESS_TEST_TICKETS=N`).
  - PARTS' grid (garagebuild2): a part not owned is drawn dark with nothing under it, never previewed on the machine
    nor fitted; the line under the grid says LOCKED and why ("In the Shop for N tickets", "Not in the Shop yet").
    "+ NEW" starts from owned parts (a part not owned becomes its kind's first owned one).
  - Solo -> RACE's AX courses are not locked; the record's story and cup state is kept but has no screens.
  - The new save's banner and icon are blank (the game draws them; a real console shows a plain entry).
  - The launcher may drop `followProgression` when it rewrites settings.json.
- **Checks (Windows RTX, wincheck):** traces (demo/f2/mines/30 custom) equal to the build before; plain, practice and
  AX pass; AX `--exact` equal. Linux: a new save's counts, an import round trip byte-equal, a damaged file refused, the
  buy rules (bought, too few tickets, owned already).

## The draw layer (menugx, 2026-11-14)

`menu_gx.h` is what the Garage's own elements and the native overlays draw with. Everything still goes through the
decomp's GX library into the game's picture (its data in program memory since native/hostdraw: the section "The
menu's drawing data in program memory"), inside `menu_gx_begin`/`_end`; nothing is drawn in
the words' mask pass. Points are in the loaded space: `menu_gx_2d()` (the EFB's pixels, x right, y down) or the
menu's 3D (`menu_gx_3d()` / `menu_gx_load_projection` + `menu_gx_load_mtx`). Clips, tiles and hits are in EFB pixels.

| Need (the Garage README's list) | What there is |
|---|---|
| quads from game textures | `menu_gx_image_tpl(set, i, flags)`: a texture of one of the game's texture sets (fn_80071484's: count, headers, file; read as fn_800718BC reads them), sampled where the game loaded it; `menu_gx_image_guest(addr, w, h, gx_format, flags)` for any texture data in guest memory (no colour-indexed formats). |
| quads from host textures | `menu_gx_image_new(w, h, MENU_GX_RGBA8 / RGB5A3 / ALPHA8, NEAREST / REPEAT)` in program memory (since native/hostdraw; presentation memory before), `menu_gx_image_write(im, x, y, w, h, pixels, stride)` from straight R G B A bytes (one byte for ALPHA8) into GX's tiles; each write gives the image a new version, which Aurora reads at its next draw. No PNG reader (below). |
| per-vertex colour fills | `menu_gx_draw(prim, verts, n, image)` (triangles, quads, strips, fans; vertex colour times the image, or the colour alone); `menu_gx_rect`, `menu_gx_rect4` (four corner colours, mixed bilinearly over div x div cells: one cell is Gouraud's two triangles, 16 the exact mix a saturation-value square needs), `menu_gx_image_rect`, `menu_gx_hue_disc` / `_ring`, `menu_gx_hsv`. |
| 3D inside a tile | `menu_gx_tile_begin(x0, y0, x1, y1)` / `_end`: the viewport and scissor are the tile's; the Garage's scene calls (`menu_gx_scene_begin/_end`, so `garage_draw` with the tile's aspect) put aside, clear (colour and depth, by a copy's clear of the tile's rectangle) and fill only the tile, and lay what was under it back at `1 - amount`. Works inside the menu's drawing (the game's state is the one put aside at `menu_gx_begin`; the page's space is loaded again after). |
| clipping | `menu_gx_clip_push(x0, y0, x1, y1)` / `_pop`: nested scissors, each inside the one before (and the tile). |
| the emblem canvas | a `MENU_GX_RGB5A3` image `MENU_GX_NEAREST`, written each frame with `menu_gx_image_write` (or by a writer of its own into `menu_gx_image_bytes`'s bytes, then `menu_gx_image_written`). |
| lines and outlines | `menu_gx_line(x0, y0, x1, y1, width, rgba)` (2D: a core and a one-pixel fringe to nothing, ImGui's anti-aliasing; under a pixel the fringe's alpha is the width), `menu_gx_outline` (inside the rectangle). |
| pointer input | not here (the input agent's app_input). The draw layer has hit regions: `menu_gx_hit_rect` / `_quad(id, ...)` while drawing (through the loaded space and the scissor), `menu_gx_hit(x, y, &u, &v)` next frame: the topmost id under an EFB point and the point's place inside it (exact under perspective: the plane's homography, inverted). The pages' rows are hit regions (menu.c: the row's plate shape, its word and description over it); `menu_pointer_at` says the row under the pointer, from which app_menu.c picks the pointer's look (pointer_active over a row), the hover's focus and the click ("The pointer's hover"). |
| a shape made once, drawn each frame | `menu_gx_list_put(at, prim, verts, n)` writes a draw command in GX's bytes (the menu's vertex format: position, colour) into a buffer of the caller's (any thread); the caller pads the list to 32 bytes and keeps it in its own memory; `menu_gx_list(list, size, tint)` draws it by one call of a list in program memory (`gfx_host_list`, gfx README "The host's own drawing data by host address"), its colours times `tint`. gfx_dev's list cache then hands Aurora its number, not its vertices. |
| depth for the menu's own 3D | `menu_gx_depth(MENU_GX_DEPTH_OFF / _WRITE / _TEST)`: none (every page), written whatever is there, or tested (LEQUAL) and written. The EFB's depth under the menu is the race's: a page lays its own first where it draws in depth (a course card: its frame's box near, the frame far). `menu_gx_2d` and `menu_gx_3d` turn it off. |
| ImGui lists for the overlays | `menu_gx_ui(list)`: vertices in a display's pixels laid onto an EFB rectangle (`dest`, or the whole EFB), a command per clip rectangle with its own image (ImTextureID = a menu_gx image) and a nearest-sampling flag. `menu_gx_imgui.h` flattens any `ImDrawData` into it (callbacks: `menu_gx_imgui_nearest(list, on)` is overlay.cpp's point-sampler switch). The tuning panel's drawing shares its triangle path. |

C++ units call these with SysV's convention on Windows (`MENU_GX_API`, as app_core.cpp since 051ce414); C calls a C++
unit through `SIM_HOSTCALL` pointers taking one struct pointer (as the tuning panel).

Choices:
- A host image's texels are a program-memory block of its own (`host_take`), given back when the image is freed
  (`host_give`; free once Aurora has drawn the frames that may have drawn from it). Before native/hostdraw a
  `pres_take` block, given back the same way. Up to 256 images; each slot's 32-byte texture
  object is kept for good. (Until 2026-11-16 a freed image kept its block for a later one that fit: section "Presentation
  blocks given back".)
- The 3D tile clears with a copy's clear of the tile's rectangle (as the full-picture scene does), not a depth quad.
- A model's own texture objects are not offered as images: a part or a machine is drawn by the game's own model draw in
  a tile.

### Draw only what is seen: full covers (raceskip, 2026-11-16)

The owner's rule: what nobody sees is not drawn; the race's step runs unchanged. **Rule for new views: a view that
covers the whole picture opaquely (the Garage's room now, any opaque page later) puts the race aside through
`menu_gx_scene_begin(rgba, race)` with `race` 0 (what its `menu_gx_scene_end` lays back) and so gets the skip; no
view skips the race any other way.** With `race` 0 outside a tile, `menu_gx_scene_begin` says `gfx_cover()` (gfx.h)
just before its copy with clear: the picture drawn so far in the frame is put aside and never shown nor read again in
it. A scene begun covered that then lays the race back says so once on stderr ("a scene begun as a full cover lays
the race back"): that frame lacked the race.

- **Aurora** (aurora/raceskip, `AURORA_FEATURE_COVER` 2048; an older Aurora is sent nothing and draws all):
  `gfx_cover` sends GX_AURORA COVER (0x50 0x0062, the word "COVR"). Aurora finds those 7 bytes in a frame's stream
  before decoding it, decodes everything before them with drawing off (the catch-up's "decoded, not drawn": every
  state kept, no draw, no copy) and draws on from the command. The game's drawing still runs and writes the same
  stream (byte-equal), so nothing the step reads changes.
- **Pictures between**: the held frame starts at its cut (always: the latest pass that begins with a copy's
  clear of colour and depth, every copy after it inside the cleared rectangle, no copy made before it read from it
  on, in this frame or carried to a later one). Under a cover the race's passes are not in the held frame at all.
- **Checked every frame** by the same rule: the first cleared pass after the cover must hide what came before, and no
  copy left out under a cover may be read before it is made again (in that frame or any later one). A failure says
  "aurora: cover: a cover's check failed"; covers are still left out after it (no fallback).
- Switches: AURORA_REDRAW_CUT_LOG=1 the counts every 600 frames ("covers: N frames in all,
  M with what was before left out"), =2 why a frame's cut is where it is; AURORA_REDRAW_CUT_CHECK=1 with
  AURORA_REDRAW_SHOTS shoots each picture between with and without the cut ("between" and "nocut", equal).
- Found on the way: the cut was refused in the Garage's capture frames (every 10th) because a copy read in a later
  frame was taken to forbid any cut after its pass. It is the other way round (such a copy's pass must be drawn, so
  the cut must come at or before it); fixed in aurora/raceskip.
- **Only when the race allows it** (`app_races_may_cover`, sampled at each frame's end by `app_races_cover_sample`):
  no course switch under way (the next race loading or waiting, warming, or the old one fading: the outgoing race
  keeps its last pictures and copies as the shown race for the fade), and no one-time picture in the coming frame (a
  machine's drop-shadow record not drawn yet: the game draws its silhouette and copies it once, then reads that copy
  every frame). The cut's shadows-again and the Garage's swap ask for those pictures; each ask
  (`app_races_picture_asked`) also refuses the cover for that frame and the next, since it may come before the race
  draws. Aurora's check found all three cases before these rules (a copy left out under the cover, read once the
  cover stopped). A stand change costs the Garage the skip for two frames, a course switch for its second or two.
- Checked (2026-11-16, the PC loaded, runs hidden and muted): lockstep `--exact` (APP_PREPGFX=0, a warm cache) with
  three stand changes, cover on against the race drawn under covers: trace.txt and .states byte-equal (1982 steps), every covered
  frame's picture sum equal; the frames that differ are uncovered main-page frames that differ between two runs of the
  same program too (a control pair). Paced at 240 with four course switches and two stand changes under the Garage:
  covers trusted throughout. Pictures between: AURORA_REDRAW_CUT_CHECK shots "between" = "nocut" byte for byte (16
  of 16). Paced at 240, the owner's settings (garage-script.txt, scratchpad raceskip/run3.sh, agg.py; the PC loaded,
  two other games running), back to back, pictures a second with the Garage still: before (no cut)
  124 and 99, the cut alone 186 and 180, cut and cover 226 and 230; the main page in the same runs 183-216. The
  Garage's frame was the cost (its true frame 6.5-8.8 ms of Aurora's thread against the main page's 3.8, which left
  no room for the pictures between); with the race left out it is the main page's rate.

### The test page (`MENU_GX_TEST=1`)

Twelve cells over the menu (dimmed): the game's textures (carcmntex.tpl's first six), a host RGBA8 picture linear and
nearest (whole and its middle eighth close), the RGB5A3 canvas written each frame (a moving dot, the frame count's bits;
again tinted at half alpha), gradients (one cell against 16, a bar), the colour wheel, lines 0.5 to 6 px and outlines,
40 rows scrolling in a clip, hit regions (a rectangle and a trapezoid with an 8 x 8 checker; a pointer on its own path,
the hit cell lit), two 3D tiles (the Garage's stand by `garage_draw`, the second at 0.6), and the ImGui overlay
(Saira's two faces, the leaning display line, a texture made in C++, a polyline, dots with rims, a nearest image, a
concave star, a gradient bar, a clipped scrolling list) with every cell's name. Its motion counts its own frames, so a
lockstep run repeats. Every 50 frames it prints the pointer and the hit (`menu_gx: hit ...`) and the regions, which
the scratchpad's `menugx/hitcheck.py` solves independently. `MENU_GX_FONTS` is the ImGui part's font folder (default
`fonts`, as the program's `--menu fonts`).

The checks (2026-11-14, Windows RTX 4090 through wincheck, lockstep, `--exact`, Aurora aurora/dev2 75660a1; base
native/dev 8ca8e33f, this branch's build `w3`):
- **Test page off**: 1391 of 1391 picture sums and 16 of 16 shots equal to the base (`mgx-base-tra` / `mgx-off-a`,
  1500 frames); the traces (1382 steps) and the machines' states byte-equal.
- **The tuning panel open** (`MENU_TUNE_PANEL=1`, one `MENU_TUNE` path for both): 691 of 691 picture sums equal
  (`mgx-base-panelb` / `mgx-panel-b`): the shared triangle path draws it as before.
- **Test page on** (`mgx-on-a`, 1000 frames): PASS; its trace is the base's over its 882 steps (the page writes no
  race state); 17 of 17 hit lines agree with an independent solve (`hitcheck.py`); the pictures by eye
  (scratchpad `menugx/testpage-sheet.png`).
- Linux (`build-fast.sh linux`) compiles.

## Emblems (emblem agent, 2026-11-15)

Every racer's GameCube emblem on their machine, in Solo and online races, drawn by the game's own emblem code
(menu_emblem.c/.h; rows in app/app-sites.tsv).

**The game's path** (decomp 15729eaa):
- fn_1_82724 (car.c), the race's cars, ends by giving each local player's car (i < 4, MD_GAME) to fn_1_82C70 with a
  work area from the race heap (4 x 0x10440; fn_1_FC414 zeroes it and builds the depth ramp, fn_1_FC51C/FC60C).
- fn_1_82C70: the garage record of the car's port (fn_1_36AD0: 4 records x 0x81C0); none when its byte 7 is 0.
  - It sets the work area: car, count 4, alpha 1, mode 0x40000000 (the car's own viewport only), and callbacks
    +0x10424 fn_1_FDB40 (test), +0x10428 fn_1_FDC00 (depth draw), +0x1042C fn_1_FDD7C (emblem draw).
  - car+0x3A4 = fn_1_7F254(record, levels): the "emb" shell models (fn_1_80F80: name_emb, _02emb, _03emb; parts
    machines fn_1_1502BC).
  - fn_1_FD844(record, work), then the task fn_1_FCFA4 at priority 0x12.
- The record: +0 flags (bit 31 used, bit 30 parts machine), +5 machine, +7 emblems on, slots at +0x20 + n x 0x2060.
  - Each slot: +0 part, +4 flags (bit 31), +8/+0xA rotations, +0x28 eye, +0x34 target, +0x40/+0x44 size, and at
    +0x60 the picture (64 x 64 RGB5A3, 8 KiB, the emblem file's payload at 0x2060).
  - Placement is per record, chosen in the paste editor. Its default (customize.rel fn_3_106FC): eye (0,0,5),
    target 0, rot_x 0x3FFF (from above), size 0.35.
- fn_1_FD844 builds each slot's projector (look-at, rotations; texture matrices 30 and 33). fn_1_FC760 renders the
  machine's depth from it into a 128 x 128 Z8 copy (near 2, far 8).
- Each frame fn_1_FCFA4 (FDB40's test: car index < 4, shells, level != 5) has fn_1_FDD7C draw the emb shell with
  material fn_1_FCA10. Its four TEV stages:
  - stage 0: the fragment's projector depth through a 16 x 16 ramp (texture matrix 30, q = view z);
  - stage 1: that ramp compared with the depth copy (A8_GT: only the surface nearest the projector);
  - stage 2: the emblem;
  - stage 3: a facing factor from the normal.
- The 0x04000000 flag at car+0x390 is "a parts machine" (fn_1_818BC from the seat entry), read only by drawing and
  loading code (car.c, car_test.c, bg_cas.c, game.c fn_1_3867C's results copy). The racer's own 0x4000000 (game.c)
  is another struct.
- The emblem save file: "fze" kind 4, version 1, 3 blocks; checksum fn_1_1563E8 over [2, size)
  (progress_gci_check).

**Ours.** Each seat with an emblem gets what fn_1_82C70 gives a port, in presentation memory, after the cars are made
(menu_emblems_setup). The differences:
- the record is ours: the paste default, the seat's machine and parts (sim_rule_custom_entry);
- count 1, mode 0x20000000 (every view);
- shells of levels 0-2;
- the depth pass at the first loaded level (a CPU car has no level 1);
- one task for all seats: fn_1_FCFA4's start row calls it for each (menu_emblems_task). The car manager's task pool
  is the game's fixed one.

Other rows: fn_1_FDB40's seat limit (30 while ours are set up), fn_1_85688's teardown (menu_emblems_end, before the
cars are freed), and fn_1_7EB8C/fn_1_7ECB8, which now compile.

The load's FIFO: the race load writes everything into one unlinked CPU FIFO, about 97% full in a 30-car race. Thirty
depth passes overran it, the draw-done was lost and the GPU watchdog fn_8006FDEC reset the game. gfx_fifo_catch_up
(gfx_frame.c, shared with the overlay below) runs the GPU over that FIFO in order once the frame before is read, after
each depth pass and before the first frame's draws.

**Our drawing is never in the game's FIFO** (native/gpuwatchdog, 2026-11-16). Everything the overlay hook draws (the
menu and its pages, the Garage's room and CHOOSE's machines, the lobby's cards, Social, the picker, the pause menu)
goes straight to the native command processor: gfx_frame.c's overlay_call reads the game's commands so far
(gfx_fifo_catch_up), turns on gfx_dev_direct (each write-gather burst read at once, written nowhere, the PI's write
pointer left where the game had it), runs the hook and turns it off; the game's frame end then goes into its FIFO as
before. High refresh's places count those bursts written and read alike. The pictures between are Aurora's redraws
(gfx_redraw_send), never FIFO commands.
- Why: the game's FIFO is 786,432 bytes a frame. In the Garage the race wrote 230-350 KB of it, the room about 60 KB
  and the menu's other draws about 195 KB; for two frames of a machine switch's whip the menu's part doubled and the
  frame came to 790,080 bytes. The write pointer lapped the frame's unread start, the GPU read a cut stream (a draw's
  vertex count out of garbage, 1.18 MB of "vertices" skipped), the draw-done was swallowed and the watchdog reset the
  game (3 of 4 runs of garagefix2's fit.txt, 2 of 2 here). With the overlay direct, 12 of 12 runs pass and the
  largest frame in the FIFO is 407,552 bytes.
- gfx_dev.c says once a program when a frame's unread FIFO bytes come within 10% of the FIFO's size, and once when
  they lap it (`gfx: a frame's commands ...`).
- Checked: the race's trace.txt and .states byte-equal to the build before (fit.txt, 1250 frames, 1131 steps, the
  Garage's switches); the main page and three Garage shots equal to the build before but for the FPS counter. The
  title's logo fire is drawn one fire step earlier than before: the copy of the frame before is now read before the
  overlay steps the fire, so the copy no longer carries the next frame's fire texture.

**Exactness** (2026-11-15): trace.csv and .states byte-equal, base 03560041 vs this branch with every seat given an
emblem.
- Linux: custom-all (30 parts machines), race.win, mines.win, three demo races with race switches.
- Windows: demo, f2 (replay rows), mines, custom with a switch, m0p1 (practice with 29 CPUs).
- No step reads any of it.

**Visible since Aurora's depth-copy fix (aurora/emblem 8d47eba, 2026-11-15).** The fault was not the texgen.
- The cause: Aurora read a raw EFB copy's format from BP 0x52 alone. The SDK's GXCopyTex marks a Z-format copy by
  setting the PE's pixel format to Z24 for the copy (Dolphin: BPStructs' is_depth_copy). Aurora honoured that only for
  Z16 (0xB), so fn_1_FC760's Z8 copy (realFormat 1) took the colour buffer's intensity. The fix is in
  recompcore lib/gx/regs.cpp decode_tex_copy_format: under Z24, formats 0/1/8/6/9/A/B/C are Z4, Z8, Z8, Z24X8, Z8M,
  Z8L, Z16 and Z16L.
- How it was found (scratchpad tg/):
  - the stream's emblem draw (emdraw.py, emrange.py): matrix 30 = rows (0, 1.333, 0, -4), (0, 21.333, 0, -64),
    (0, 1, 0, -5), so s/q = 1.333 + 2.667 / (y - 5); the shell's vertices inside the emblem have s/q 0.716-0.757;
  - the depth pass's vertices (emdepth.py): the machine's depth from the projector is 0.657-0.80;
  - a local Aurora probe (never committed: AURORA_PROBE_EMBLEM painted the material's TEV inputs) read the ramp
    0.62-0.74 and s/q 0.66-0.78, both right, but the depth copy 0.06-0.46. After the fix: 0.70-0.75, and 1.0 off the
    machine.
  - The earlier readings above (0.55, 1.0) were not of these values.
- Nothing else changed (wincheck --exact, every frame's picture sum, the emblem-less program, Aurora before vs after
  the fix, both built here):
  - the menu demo on courses 1, 13 and 22 (1391 of 1391 equal each);
  - the Garage twice with its thumbnails and a live swap (5291 of 5291).
  - A race from Solo is not repeatable run to run (the same Aurora twice differs from its start on, copy 1651), so it
    was compared only up to the race (1651 equal). In the decomp only fn_1_FC760 copies a Z format. A stream of a demo
    race had 2 Z24 copies (the emblem's clear and its depth) among 3686 copies.
- Where it shows: the paste editor's first placement looks straight down at the machine's middle. On most machines
  the cockpit covers that, so the emblem shows on the body either side of it, as the console draws it.
- Stale pictures: none. Race 1, 2 and 3 of one demo run (EMBLEM_TEST_GCI="s0;s1") showed s0, then s1, then s0 again.
  The pooled work areas are presentation memory (physical 0x02000000 up). Aurora hashes those texels at every use (its
  write tracking spans main memory only), and gfx_mem_written ignores them. Every rewrite (make_record, the work area)
  is reported anyway, in case that span grows.
- Cost of 30 emblems (hidden paced demo races, 1800 frames, back-to-back pairs, AURORA_STAGELOG + GFX_PACE_LOG):
  - per frame: within the noise of a shared PC. Aurora's drain median was 5.06 vs 5.20 ms at 60 and 4.56 vs 5.84 ms
    with high refresh (with vs without), with 0 catch-ups after copy 60 in three of four runs. The emblem draws add
    3% of the stream's bytes (6.7 KB a frame).
  - At the race's load, the 30 depth passes add about 30-300 ms (the load's two longest hand-overs: 659 vs 358 ms at
    60, 433 vs 406 ms with high refresh). The screen is black then.

**Online.** The emblem goes as base64 (10924 characters) in EnterQuickPlay, MachineChoice, CreateLobby and JoinLobby,
and comes back in SeatSetup.emblem.
- It is absent when a player has none.
- The protocol is on branch native/emblem-protocol (external/protocol ffe3266).
- Checked on both sides: lobby_checks.cpp EmblemText, Online.Protocol Emblems.Checked.
- 30 emblems make a match start of about 330 KB. Launchers read 1 MiB; the relay link carries only seats and tokens.
- The server change: piconet-service branch feat/emblems (b011c10, off integration/0.6.1). Without it the live
  server drops the field: not deployed.
- Local test (scratchpad emblem/bin/online2.sh): two Linux natives with different emblems; each race had "2 seats
  with an emblem".
- Windows, on screen (scratchpad tg/onlinewin.sh: the feat/emblems server built locally in WSL, two hidden Windows
  natives with a green and a blue emblem, 8 bots, autopilot, 1 lap): both logs had "2 seats with an emblem" and
  "2 seats' emblems set up". B's shot at copy 3425 shows A's green emblem on A's machine (tg/shots/online-B-sees-A-*).
  A never came close enough to B for a shot of B's blue (its "blue" hits were all the HUD band).

**Settings key for Options** (the options agent): `showOtherEmblems` in settings.json, true by default ("Show other
players' emblems"). Off shows only the player's own. It is a toggle on the ONLINE page (menu_options.c s_online,
MENU_OPT_SHOW_EMBLEMS; app_menu.c option_look/option_step/apply_now; app/OPTIONS.md), moved there from GAME on
2026-11-15.

**Test switches**: EMBLEM_TEST_GCI=FILE gives seats a picture (FILE;FILE2;... race n the n-th, round), EMBLEM_TEST_SEATS ("all" or 0,1,5), EMBLEM_TEST_OWN=N.
`--import-emblem FILE` takes the player's own (into DATA/emblem/emblem.gci with --data).
tools/emblem_gci.py makes an emblem file from a PNG or the disc's samples, and shows one. Sample files are in
D:\FZero\emblem-runs\in.

**An editor would need:**
- a 64 x 64 paint surface writing RGB5A3 (customize.rel's put-pixel fn_3_14794: opaque 5:5:5, else 3:4:4:4);
- the placement (eye, target, rotations, size, part) on the machine's emb shell, per record;
- saving as the emblem file.
Today's placement is the paste default for every seat. Online carries only the picture, so a chosen placement would
need its own field.

## Emblems: four slots (emblem4, 2026-11-16; research, nothing built)

The owner: "The game allows you to apply multiple emblems on a machine." Read from the decomp (15729eaa,
customize.rel `emb_paste_editor.c`, main.rel `bg_cas.c`, `custom_memcard.c`, `memcard.c`, `_prolog.c`) and the
disc's own strings. Earlier static notes: fzgx-multiplayer `archive/research/re-garage-emblem-editor.md` (marked
"prior" below where not re-read). Mockup: scratchpad `garage-redesign/sheet-C-emblems.png` (frames E1-E4,
`tools/dir_e.py`; machine renders `emb4/emb_render.py`, EEVEE).

### The pad record the paste editor reads (.bss 0x9F8, `fn_1_3308`)
0x14 bytes a port, five pairs of (pad buttons, a derived word): +0 held, +4 the frame before, +8 newly pressed,
+0xC released, +0x10 repeating (`fn_1_2F04`: first after 20 frames, then every 4). The buttons are the GC pad's
(LEFT 0x1, RIGHT 0x2, DOWN 0x4, UP 0x8, Z 0x10, A 0x100, B 0x200, X 0x400, Y 0x800, START 0x1000). The derived
word (`fn_1_1C00`): the main stick past +-20 (bits 0-3: left, right, down, up), the C stick (bits 4-7), the
analog L and R past 80 (bits 8, 9). The editor's "left" is d-pad LEFT or the stick left, with repeat.
Analog values (`lbl_1_bss_BF0`, stick and triggers / 100) drive the placement.

### 1. The paste editor (SMD_CUST_PASTE: `fn_3_11FF0` start, ten states)
The state word `lbl_3_bss_7EDD8+0xC` is one bit a state; the table at customize .data 0x1A40+ pairs each with its
function and the disc's prompt:

| Bit | Function | Prompt (disc) | Controls |
|---|---|---|---|
| 0x80000000 | `fn_3_F984` | Loading Emblem... | reads both cards' emblem files (`lbl_1_bss_77380`, 128 a card) |
| 0x40000000 | `fn_3_FD30` | Select a Place to Register the Emblem. | LEFT/RIGHT slot 1-4; A open the slot; X remove (asks "Remove Emblem?", `fn_3_104C4`); Y save and leave (only when something changed, `fn_3_11930`); B leave ("...without saving current changes. Is this OK?" when changed); Z preview |
| 0x20000000 | `fn_3_104C4` | Remove Emblem? | LEFT/RIGHT yes/no, A |
| 0x10000000 | `fn_3_10260` | Select Parts. | UP/DOWN the part (wraps), A, B back. Only when the machine has more than one part |
| 0x08000000 | `fn_3_106FC` | Select an Emblem. | LEFT/RIGHT along a strip of 9; analog L/R the shelf (3: card A, card B, the disc's samples + unlocked pilot emblems; starts on the samples); A takes it; B back |
| 0x04000000 | `fn_3_10B68` | (a yes/no; the disc's next prompt is an overwrite check, not read) | LEFT/RIGHT, A/B |
| 0x02000000 | `fn_3_10CB8` + `fn_3_11A38` | Apply Emblem. | below |
| 0x01000000 | `fn_3_118BC` | (preview) | free look (`fn_3_11A38`'s camera only); Z or B returns |
| 0x00800000 | `fn_3_1180C` | Completing processing... | leaves to the Garage |
| 0x00400000 | `fn_3_113AC` | Confirming save... | YES/NO; copies the four slots back into the garage record and saves the garage (`fn_1_130EE8`, `fn_1_131050`) |

**Taking a picture** (`fn_3_106FC`, A): the slot gets the picture (8 KiB copy into its +0x60), the part chosen,
flag bit 31, and the first placement: rot_x 0x3FFF (from straight above), rot_y 0, eye (0,0,5), target (0,0,0),
W = H = 0.35. State goes to Apply.

**Apply** (`fn_3_10CB8`, `fn_3_11A38`), the pad mapping the game shows ("Rotate Machine", "Move Camera", "Zoom",
"Preview", "Increase/Reduce Emblem Size", "Paste", "Peel off"):
- **Main stick up/down: tilt** (rot_x, `STATE+0x26`): 128 a frame, 256 after 40 frames held past 0.75; clamped
  **0x0800..0x3FFF = 11.25 to 90 degrees above the horizon**. The projector always looks down: nothing goes on
  an underside.
- **Main stick left/right: turn** (rot_y, `+0x28`): 256 a frame, 512 after 40; no limit (a full turn).
- **C stick: move** the projector's target in the view plane: 0.01 a frame, 0.025 after 20 frames, 0.05 after 40.
  The point is turned into the machine's frame and **clamped to the part's box** (`fn_3_12E4C`: customize .data
  0x1EEC, 0x20 bytes a machine: two floats, then the box's low and high corners; e.g. Red Gazelle
  (-2.5,-1,-3)..(2.5,2,3.5); a parts machine's box from .data 0x246C by the part's id), then the eye is set 5
  above it (eye (x,y,5), target (x,y,0)).
- **L/R analog: zoom** the camera: 0.1 a frame times (L - R), eye distance 4.5..7.0 (4.5..10 in preview).
- **X held: bigger, Y held: smaller.** 0.0005 a frame, +0.002 after 15 frames, +0.005 after 30; W and H move
  together, **0.05..0.35** (the first placement is the largest).
- **A: Paste** (the slot is set: copied from the working copy with bit 31), **A again: Peel off** (cleared to move
  again). Moving only changes the slot while it is not pasted.
- **B**: pasted, back to the slot list keeping it; not pasted, the slot is cleared and the editor goes back to the
  picture list (or the slot list).
- **Z: preview.**
- **There is no flip and no in-plane rotation in the paste editor.** Turning the machine under a top-down projector
  is the rotation; mirroring is the drawing editor's "Invert Emblem" and "Rotate Emblem" tools on the picture
  itself [prior].

**Parts.** `fn_3_11FF0` sets the record's part count: a parts machine three (Body, Cockpit, Booster Parts); a stock
machine **one** (its body), except **Fire Stingray** (machine 4: "Fire Stingray Body", "Fire Stingray Parts 1") two
and **Rainbow Phoenix** (machine 40: Body, Parts 1, Parts 2) three. The slot's +0 holds the part. **All four slots
may go on one part; a stock machine can carry all four on its body.** While a slot is placed, only the other slots
on the same part are drawn (`fn_3_11994`).

### 2. Pictures and save files
- **Each slot owns its picture**: 8 KiB at slot +0x60; `fn_1_FD844` points each slot's GX texture at its own copy
  (`GXInitTexObj(texobj, tex->image, 64, 64, RGB5A3)`). Two slots with the same emblem hold two copies; nothing
  is shared by reference, and deleting the emblem file never changes a machine.
- **Emblem file** ("fze", kind 4, version 1, 3 blocks): the picture alone, no placement (`emblem_gci_check`).
- **Garage file** ("fzc", kind 3, version 1): payload **four garage records**, 0x20700 bytes (`fn_1_1317C4`
  allocates 0x20700 for the kind-3 request; the Garage has four stands), 18 blocks [prior]. One record (0x81C0):
  +0 flags (bit 31 used, bit 30 a parts machine), +5 machine, +7 the number of used slots (`fn_3_113AC` recounts
  it), four slots at +0x20 + n x 0x2060, +0x81A0 a stock machine's id, +0x81A4/AC/B4 the three parts (id, colour).
  **A stock machine with emblems is a record too** (bit 30 clear; registered in SMD_CUST_FZCAR_SEL [prior]). So a
  player's real .gci garage file gives up to four machines, each with its four placed emblems, in exactly the
  record our race set-up already builds. The record is a known attack surface (fgx-re's part index at 0x81A4 /
  0x81B4): every imported or received record is checked field by field.
- One slot (0x2060): +0 part (s16), +4 flags (bit 31 used), +8 rot_x, +0xA rot_y (+0xC a third halfword, copied, not read by the draw), +0x10
  and +0x14 two floats the editor copies from the part's table row (fn_3_12FD4; not read by the draw), +0x28 eye,
  +0x34 target, +0x40 W, +0x44 H (0 turns the slot off in `fn_1_FD844`), +0x60 the picture.
- Replays carry the garage record whole [prior].

### 3. Four slots for thirty machines
- **Work area**: unchanged, 0x10440 a seat; it already has the four 0x4100 slots (texture object, matrices,
  128 x 128 Z8 depth picture). What moves is **our record**: today it lies in slots 1-3's room
  (menu_emblem.c `RECORD_AT 0x4200`, count 1). Four slots need it outside: 0x10440 + 0x81C0 = 0x18600 bytes a
  seat, **2.86 MiB for 30** (1.91 MiB today) of the 32 MiB presentation part. The work area's count becomes 4,
  the game's own value in `fn_1_82C70`; `fn_1_FD844` skips unused slots.
- **Depth copies**: one 128 x 128 Z8 EFB copy (`fn_1_FC760`) per used slot, **at set-up only**, never per frame.
  Up to 120 at a 30-car race's load instead of 30; the 30 measured 30-300 ms more black at the load, so up to
  roughly 0.1-1.2 s. The load FIFO is already safe (gfx_fifo_catch_up after each pass). A depth picture depends
  only on the machine, its parts, its level and the slot's placement, so it could be kept across races; measure
  first.
- **Per frame**: `fn_1_FCFA4` draws each used slot's shell once (`fn_1_FDD7C`, four TEV stages). 30 draws were
  6.7 KB a frame (3% of the stream, within noise); 120 would be about 27 KB. Also measure: Aurora hashes the
  presentation-memory texels at every use, so 120 x 8 KiB pictures a frame could cost more than the draws.
- **`lbl_1_data_3EFB0`** (8 bytes, one counter a car index) is read only in mode 0x40000000 (a car's own
  viewport). We use 0x20000000 (every view), which never touches it; four slots change nothing there. A split-screen
  per-viewport mode with more than 8 cars would need a row.
- Shells: unchanged (a parts machine already loads all three parts' shells); a slot's part picks the shell
  (`sel = record + part x 8 + 0x81A4` in `fn_1_FD844`).

### 4. Online: one machine's emblems
- What the receiver needs per used slot: the part (0-2), rot_x (s16), rot_y (s16), the target's x and y (eye is
  the target + 5 in the projector's frame), the size (W = H) and the picture: **17 bytes + 8 KiB**. The +0x10/+0x14
  floats come from the receiver's own table. Up to 4 slots: **32.8 KiB raw** a machine.
- Compressed (measured, the disc's 85 emblems): zlib-9 median **1.6 KiB**, worst 4.9 KiB a picture; xz about the
  same. Typical machine ~6.6 KiB, worst ~20 KiB; base64 x 1.33. A 30-player match start: about 265 KB typical,
  790 KB worst (330 KB today with one raw picture each; launchers read 1 MiB).
- Better: send each picture's hash in the match start and the pictures once (a cache keyed by hash; identical
  slots dedupe for free). Then a match start costs 4 x (17 + 32) bytes a player.
- Check on receipt: flags only bit 31; part below the machine's part count; rot_x 0x0800..0x3FFF; W = H in
  0.05..0.35; target inside the part's box (`fn_3_12E4C`'s table); finite floats.

### 5. Built: the engine (native/emblemstation, 2026-11-16)
- **The seat's record is pooled beside its work area** (menu_emblem.c `U.rec`, one 0x81C0 block of presentation memory a
  seat, kept across races like the work areas). The work area's count is 4, the game's (fn_1_82C70); fn_1_FD844 skips
  a slot whose flags lack bit 31, and fn_1_FCFA4 one whose texture pointer is 0.
- **Four slots a seat, host side** (menu_emblem.h `emblem_slot`, `emblem_set`): used, part, flip, tilt (rot_x), turn
  (rot_y), x, y (the target in the projector's frame), size (W = H), the picture. `emblem_race_seat_set(seat, set)`;
  `emblem_race_seat(seat, pic)` is one slot at the paste default. `emblem_record_fill` writes the game's record from a
  set (used by the race's set-up and the Garage's stand).
- **Every slot is checked at the set-up** against the seat's machine (`emblem_slot_check`), and one that fails is left
  off and logged ("seat N's emblem K left off: ..."):
  - part below the machine's part count (`emblem_part_count`: a parts machine 3; Fire Stingray (4) 2; Rainbow Phoenix
    (40) 3; else 1);
  - tilt 0x0800..0x3FFF (11.25 to 90 degrees);
  - size 0.05..0.35;
  - finite numbers;
  - the target inside the part's box (`emblem_part_box`), with a margin of 0.5 (EMBLEM_BOX_MARGIN). The editor's
    own clamp (fn_3_11A38) clamps the point in the machine's frame, then drops its depth in the projector's frame, so
    the stored points it makes lie a little outside the box. The boxes are fn_3_12E4C's two tables, read from the
    player's disc (fze.customize.rel, section 5 = .data: 0x1EEC, 44 rows by machine; 0x246C, 75 rows by part id).
    Rainbow Phoenix's part n reads row 40 + n (SpecialData: +0x508); Fire Stingray's second part reads row 43. Row 0
    reads (-2.5,-1,-3)..(2.5,2,3.5), as the research above.
- **FLIP** (owner 2026-11-16; the game has none) is plain data: the slot's picture goes into the record mirrored left to
  right (`emblem_pic_flip`, over the 4 x 4 tiles). The game's code reads the same record shape either way.
- **EMBLEM_TEST_SLOTS=N** (1-4, default 1): with EMBLEM_TEST_GCI, N slots a seat: the paste default, the two sides at
  45 degrees (the second flipped), a smaller one 1 unit back. The race's file list rotates through the slots.
- **Checked** (Windows, headless, base native/dev d0f182ea with one emblem a seat against this with four,
  scratchpad emblemst/wtraces.sh): demo (2282 steps), f2 replay (551), mines (1682), practice with 29 CPUs (4451):
  trace.csv and .states byte-equal. The 30 custom machines' run (custom-all, a demo switch at 400 frames) splits its
  two races at a step that changes run to run (base against base: 441 and 445); a pair that split at the same step
  was byte-equal, states too. Every run: "30 seats' emblems set up, 120 emblems", none refused, none left off.
- **Cost of 30 x 4 against 30 x 1** (hidden paced runs, menu off, back-to-back pairs, AURORA_STAGELOG + GFX_PACE_LOG,
  scratchpad emblemst/pace.sh and paceinfo.py):

  | pair | the load's longest hand-over (ms) | Aurora's drain, median after copy 200 (ms) |
  |---|---|---|
  | 1 | 327 vs 226 (the base run was noisy: 34 hand-overs over 20 ms) | 5.08 vs 2.99 |
  | 2 | 197 vs 211 | 2.87 vs 2.94 |
  | 3 | 206 vs 205 | 2.69 vs 2.91 |

  The 90 more depth passes add 0-30 ms of black at the load. A frame costs Aurora 0.07-0.22 ms more to decode (the
  drain holds the draws and the hashing of each picture's texels at each use). Hand-overs stayed at 16.68 ms (p99
  16.75). The presentation heap: 30 records take 0.97 MiB more ("2047 -> 757 KiB free" with 30 parts machines).
- Seen on the GPU (scratchpad emblemst/shot-crops.jpg): the side slots at 45 degrees and the one at the back on the
  followed machine.

## Emblems: the station (native/emblemstation, 2026-11-16)

The Garage's EMBLEM tile opens the station (menu_garage_emblem.c behind menu_garage_emblem.h; the approved sheet's
frames E1-E3). It works on the machine on the stand (the build in use: the Showroom's tiles are beside it).

- **SLOTS (E1)**: the four slots, 2 x 2 (number, picture, part, size, "Flipped"). A opens a slot (an empty one to the
  shelves, a used one to PLACE), X removes one (the shared question, menu_confirm.h: the menu's own handler takes the
  answer and `mcf_take(id)` hands it to the asker), B closes.
- **PICK (E2)**: MINE / SAMPLES / PILOTS on L and R (menu_emblem_shelf.c), 6 a row, 3 rows shown, the name and "n of N"
  under them. MINE is the emblem folder's .gci files, newest first (read again at each opening). SAMPLES and PILOTS
  are the disc's files/emblem/sample.bin (41) and chara.bin (44), 8 KiB each. A places it: an empty slot gets the
  paste editor's first placement, a used one keeps its placement and takes the new picture. The grid's pictures are
  the shelf's own images (`eshelf_image`, one per picture while the shelf holds it); `eshelf_image_of` (a picture by its
  bytes, 16 kept) is for the slots' few. Every checkerboard under a picture is `m2_checker` (two quads).
- **PLACE (E3)**: the paste editor's controls and rates (fn_3_11A38, fn_3_10CB8) on port 1's pad, read raw each frame
  (menu.h `menu_pad_raw`, fed by app_menu.c): the main stick (or the arrows: a stick pressed full) turns (256 a
  frame, 512 after 40) and tilts (128, 256 after 40; 11.25-90 degrees); the C-stick moves (0.01, 0.025 after 20, 0.05
  after 40), the point kept in the part's box as the editor keeps it (`emblem_slot_clamp`); X held bigger, Y held
  smaller (0.0005 a frame, + 0.002 after 15, + 0.005 after 30; 0.05-0.35). A pastes (kept at once), B gives the slot
  back as it was. Choices of ours: L and R change the part (a machine of more than one: a custom's BODY / COCKPIT /
  BOOSTER, Fire Stingray's and Rainbow Phoenix's PARTS 1 / 2), where the game zooms its camera; Z is FLIP (the
  stand already shows the machine live, so the game's preview has no use here).
  - **The placement square** (`garage_stand_emblem_frame`, drawn by the station): the projector's square drawn in
    the accent with corner handles, and its four edges fading on toward the target. The real projector comes from the
    work area: slot n's view matrix at +0xC0, W and H at +0x4104 / +0x4108. It is a frustum of half size W x H at
    distance 2 (fn_1_FC760: C_MTXFrustum, near 2, far 8) that looks from (x, y, 5) at (x, y, 0). The square stands
    where the middle ray enters the part's box. The edges fade out because the menu cannot test them against the
    machine's depth: by the time the menu draws, after the frame's EFB copies, the scene's depth is gone.
    menu_gx_3d_scene and a depth test were both tried in est-fr3 and est-fr4, and the lines still showed through the
    machine. Drawn at the target, the square sat inside the machine (est-fr1); drawn at the box's entry, it floated
    above it. The fading edges show where the picture lands (shots: scratchpad emblemst/fr5-crops.jpg).
  - The Garage leaves the station's own buttons alone (`gemb_own_buttons`). In PLACE and DRAW the C-stick no longer
    turns the stand. Before, it did both at once in PLACE.
- **DRAW (E4)** (menu_emblem_canvas.c for the canvas, the station for its view). Y on SLOTS opens it on the slot's
  picture, or a clear canvas for an empty slot. X on PICK opens it on the focused picture ("Draw from it").
  - **Canvas:** 64 x 64 RGB5A3 texels, one texel to one value, kept untiled in host memory and shown through a host
    RGBA8 image sampled nearest, over a checkerboard. Colours go in as the game's put-pixel writes them
    (fn_3_14794: opaque 5:5:5 at alpha 0xE0 or more, else 3:4:4:4), so what the canvas shows is what the file keeps.
  - **Moving:** the arrows (or the stick) move the cursor one texel on a press. Held, it moves one texel every other
    frame after 14 frames, one a frame after 40 and two after 90.
  - **Layout (emblem-flow step 7, mockup E2):** the panel is wider in DRAW (`gemb_panel_left`: 900 1080ths). The
    canvas, up to 512, is on the left. Under it: the cursor's x and y, ZOOM, GRID and MIRROR (each clickable), then
    the picture's chips ROTATE (a quarter clockwise), FLIP (left to right), CLEAR and SAMPLE (step 8). Right of it is
    the tools' column: TOOL (two chips a row), SIZE 1 2 3 5, COLOUR (the pen's swatch, X or a click opens the
    picker; the 8 recent colours beside it, two rows), SEE-THROUGH 0 15 40 70, UNDO / REDO and the green SAVE plate
    (START). FILLED (BOX and CIRCLE) is a word on the line under the canvas, with ZOOM, GRID and MIRROR. Every chip is clickable; the wheel over TOOL or SIZE
    steps it, over ZOOM or the canvas zooms (the canvas: at the pointer).
  - **Colour (step 9):** a colour kept from the picker (A, or the pointer) or taken by DROPPER goes first among
    the 8 recent colours, kept in settings.json "emblemColours" (`app_settings_emblem_colours_get/_put`); choosing
    one leaves their order alone. SEE-THROUGH is the game's four steps (0, 15, 40, 70 per cent), laid as alpha 0xFF,
    0xD9, 0x99, 0x4D (3:4:4:4 under 0xE0); DROPPER takes the nearest step with the colour.
  - **MY EMBLEMS' actions (step 10, on the home):** a shelf picture: A puts it on, Y edits it (MY EMBLEMS: saved
    over; a sample or a pilot: "Edit a copy", saved as a new one), X (MY EMBLEMS) opens MORE over the shelf: RENAME
    (the name field, the pads' keyboard with it; the file renamed and its card comment the name:
    `estore_emblem_rename`, a name taken refused), DUPLICATE ("NAME copy", `estore_emblem_copy`), DELETE (asked,
    default NO) and SHOW IN FOLDER (Explorer on the file, `app_menu_show_file`; not in a hidden run). The name line
    under the shelf has EDIT and MORE chips for the pointer.
  - **A slot's twin (step 11, on the home):** Z on a used slot copies it to the first free slot as its mirror image
    on the machine's other side (`slot_twin`: the projector's turn negated, the target's x negated, the picture
    flipped, so a shape pointing to the nose points to the nose on both sides; kept in its part's box). All four used:
    a line says to remove one first. Y on a used slot edits its picture (saved, the slot keeps it).
  - **Words and rings (step 13):** every word the station and its FILES / IMPORT screens draw is 28 or more in 1080ths
    (37 px at 2560 x 1440, Direction D's floor); the focus is a white ring (FILES' cells too, green before) and a
    chosen value a green one.
  - **Zoom and grid (step 8):** 1x, 2x or 4x; zoomed, the view follows the cursor (a texel's margin), so the stick
    pans it. The grid (on by default) marks each texel faintly and every eighth more. ROTATE, FLIP, CLEAR and a
    loaded sample are one undo step each. SAMPLE opens the disc's 41 samples over the canvas, eight a row; one
    chosen replaces the drawing.
  - **Tools:** L and R pick the tool: PEN, LINE, BOX, CIRCLE, FILL (the touching area of one value), DROPPER,
    ERASE (clear) and MOVE (held, the whole picture follows the cursor from where A went down; what comes in is
    clear). A draws. PEN and ERASE draw while A is held. LINE, BOX and CIRCLE take two presses (a circle: its
    middle, then a point on its edge), the shape shown from the first press. DROPPER takes the texel's colour (a
    clear texel: none) and goes back to PEN. The pen is a square of 1, 2, 3 or 5 texels (`ecanvas.pen`) for PEN,
    ERASE, LINE and the outlines; filled BOX and CIRCLE ignore it. The cursor shows the pen's square, and with
    MIRROR its twin.
  - **Other buttons:** X opens the colour picker (menu_cpick.h: white, black, red and blue as the four swatches, the
    pen's colour as YOURS). Y undoes, back over 24 strokes. Z is MIRROR (each change also mirrored left to right).
    The pad's D-pad (told apart from the keyboard's arrows by `menu_pad_raw`, as PLACE's views): Left / Right the
    size, Up redo (a new stroke forgets what redo had), Down the MORE sheet over the canvas (ROTATE, FLIP, CLEAR, LOAD
    A SAMPLE, GRID, SHAPES, SEE-THROUGH, then the recent colours as a row: the stick or the D-pad chooses, the Down
    that opened it moving nothing until let go; A does it, B closes. Until 2026-11-18 the D-pad was taken out of the
    sheet and its Down closed it, so a pad's D-pad could not move in the list). The C-stick's flick up or down zooms (its
    left and right turn the machine). The stick and the arrows move the cursor.
  - **The stand** wears the drawing on the slot while it is made: at most every 0.3 s after a change, since each
    showing is a depth pass.
  - **START saves** the drawing (emblem-flow step 6) in MY EMBLEMS: over the file it was opened from, else as a new
    emblem file (`estore_emblem_save`). A slot's own picture (Y on the slot) stays on that slot. Otherwise "PUT IT ON
    <MACHINE>?" (or "PUT IT ON SLOT n INSTEAD?", default YES): yes puts it on the slot and opens PLACE; no gives the
    slot back and shows the picture in MY EMBLEMS. **B** goes back: straight away when nothing was drawn, else after
    the question "LEAVE WITHOUT SAVING THE DRAWING?" (default NO). The slot then goes back to what it was.
  - **Checked** (est-dr2 to est-dr5, `--data data`): a drawing from a clear canvas (pen strokes with MIRROR, a box, the
    picker's red then blue, a fill), kept as data/emblem/emblem-*.gci, shown in MINE, placed and pasted. Draw from
    MINE's picture. The leave question. Shots: scratchpad emblemst/dr3-sheet.jpg, dr3-panel.png, dr4-panels.jpg,
    dr5.jpg.
  - Tests need `--data DIR`: without a data folder there is no emblem folder, and keeping says so on stderr (the
    drawing stays on the slot).
- **The stand wears the slots live** (menu_garage.c "the stand's emblems", `garage_stand_emblems`,
  `garage_stand_emblems_auto`): a car object of ours (a stock machine's a copy of the stand's, its models lent; a
  custom's made over the parts record: +0x390 the parts flag, +0x3A0 the parts record, +0x328 0x32), our record,
  the shells loaded by fn_1_7F254 once per machine, and fn_1_FD844 again at each change of the slots. fn_1_FD844
  runs right after the machine's own draw: run before it (at garage_draw's top) the depth pass's model draws met
  another vertex state and the renderer stopped ("draw vertex data overrun", gfx_dev's "display list ... runs past its
  end"). Its 128 x 128 corner of the EFB is put aside and laid back (menu_gx_rect_aside / _back, as the thumbnails).
  Each frame the game's own fn_1_FCFA4 draws the slots (mode 0x20000000, no per-frame test), mtxB set to the
  machine's matrix (fn_1_FDD7C draws in mtxB when the car has no race position). The stand's own car is freed by
  fn_1_7F658, which frees +0x3A4's shells too: so the shells never go on it. Shells given back wait 4 frames (the
  renderer may still read the frame before). With the station closed every machine shown wears its own kept set.
- **Kept** (menu_emblem_store.c): garage-emblems.bin beside garage-builds.json (tests: ESTORE_FILE), written whole at
  each change. Keys: "stock N" for a stock machine, "parts B C K" for a custom. **Choice**: a custom build's set goes
  by its three parts, so the racer's custom in settings.json (no field of its own) finds its set, and the placement is
  the parts' own (the boxes go by part id). Two saved builds with the same three parts share their emblems.
- **Raced**: a Solo race's seat 0 wears the racer's machine's set (`emblem_race_player`, app_core.cpp). A stock
  machine with no set kept yet wears the player's emblem file from before (DATA/emblem/emblem.gci) on slot 1, so
  nothing changes for a player who had one.
- **Emblem files** go through one function, `estore_emblem_dir` (today DATA/emblem/), which the user-data folder
  layout replaces. `estore_emblem_save` writes a picture as a new emblem file there (`emblem_gci_make`: the card
  entry, the save and its checksum by the game's fn_1_1563E8, as tools/emblem_gci.py); not used yet (the drawing
  editor).
- **Pilot emblems** are all open. With Options' "Follow the game's progression" on, pilot emblem n is open when the
  save owns machine n; the third-last needs machine 22 (id 21) and the last two machine 34 (id 33), as fn_3_F984
  reads them (fn_1_F7BE4).
- **Checked** (Windows RTX, wincheck, scratchpad emblemst/):
  - a walk (st1.txt: slot 1 a sample placed, turned, tilted and made smaller; slot 2 a pilot's, turned, tilted and
    flipped; closed): PASS, 0 display-list faults. Shots: emblemst/st4-sheet.jpg, st4-2500.jpg.
  - a custom (Muscle Cruiser, parts 3 28 53, est-cu2): the dragon on its body, the PART row there; cu2.jpg.
  - Remove with the question: rm1.jpg.
  - then a Solo race: "1 seats' emblems set up, 2 emblems".
  - Exactness: base native/dev 3ba56ae4 against this, the same menu script (the Garage with the stand wearing a kept
    set, the station opened and closed, then a Solo race wearing it), lockstep: trace.csv and .states byte-equal
    (2339 steps; trpair.sh est-tr1).

### Proven by script, and PLACE to mockup E3 (native/emblem-prove, 2026-11-18)

Each path below run hidden (wincheck embprove-1..4, `EMBLEM_TRACE=1`, scripts in ~/projects/emblem-prove/scripts):
PLACE's D-pad views (Up TOP, Right / Down next, Left back: TOP LEFT RIGHT NOSE TAIL NOSE); DRAW's D-pad size (1 2 3
2), Y undo then D-pad Up redo, C-stick flicks (zoom 2, 4, 2); MORE by the D-pad to the recent colours (Right, Up back
to SEE-THROUGH, Down, A takes the colour); a real keyboard (posted key messages, the pump's TranslateMessage) typing
IMPORT's NAME ("test-flag two" saved) and a RENAME ("test-flag won.gci"), Esc cancelling one; PLACE by the mouse (the
machine dragged turns the projector, the square dragged moves the picture, the wheel on it and the Size row dragged
size it, the View row steps, DONE pastes); Y "Edit a copy" of a sample and of a pilot's emblem (saved as new files,
"Put it on" yes and no).
- Faults found and fixed: the D-pad did nothing in MORE (above); the keyboard's [ ] (Move's glyph in PLACE) moved
  nothing (only the pad's C-stick was read; now across); the X Y glyph drew blank (menu_glyph.c `pair` knew L R
  only); the camera followed the square while it was dragged, so the square slid away from the pointer (it now holds
  until the drag ends, `gemb_place_grabbed`).
- PLACE as E3: the title PLACE + SLOT n, the picture with its name and "from MY EMBLEMS" / SAMPLES / PILOTS ("on this
  machine" when on no shelf), rows Turn tilt / Move / Size / Part / Flip / View with glyphs, the mouse's line, the
  green DONE plate; hints Done, Cancel, Turn, Move, Size, View (no View on a keyboard: its arrows turn); the panel 440
  wide; the camera nearer (garage.place distance share 0.75, was 0.95). The SIZE bar and PART plate went (the rows
  carry them). Not as E3: the BODY/BOOST/GRIP line above the panel stays (the Showroom's), so the panel starts lower;
  the turn and tilt's degrees are not shown; a keyboard moves across only (C has no up and down keys).

### The station's slowdown and the crash at the first emblem (native/emblemfix, 2026-11-16)
The owner: "The emblem editor first slows down the picture and game step, then it crashes when I try to select an
emblem" (menu-dev 40ae856b, 4x MSAA, High refresh 240).
- **The slowdown was PICK's checkerboards.** Each picture's checkerboard was 32 squares, each `m2_rrect` (a rounded
  rectangle of 40 points and its smoothed rim: two draws, ~200 vertices). PICK's 18 pictures made ~1,150 draws a
  frame: 6.6-8.4 ms of the menu's own time a call (timed around gemb_draw), and the renderer's work as much again.
  `m2_checker` (menu_2d.h) draws a checkerboard as one quad of an 8 x 8 image (and one plain quad when the even squares
  have a colour); PICK, DRAW's canvas and the import screens use it. PICK's grid also went through `eshelf_image_of`'s
  16 kept pictures, fewer than the 18 shown, so 18 images were made and freed every frame; it uses the shelf's own
  images now.
- **The crash was Aurora's, at the first depth copy.** Placing an emblem runs the projector's depth pass
  (fn_1_FD844 -> fn_1_FC760: a 128 x 128 Z8 copy of the machine's depth). Since aurora/emblem 8d47eba that copy is
  a true depth copy, and Aurora stopped the renderer for the run on any depth copy from a multisampled EFB ("Depth tex
  copies from multisampled EFB targets are not supported"). With Anti-aliasing 4x MSAA every race with an emblem lost
  its picture too (checked: a demo race with EMBLEM_TEST_GCI stopped at copy 11). Fixed in Aurora (aurora/emblemfix
  60b63e9 on aurora/live 7712a54: the depth conversions read sample 0 of a multisampled EFB); nothing changed here
  for it.
- **Measured** (Windows RTX, paced hidden runs at the owner's settings: 4x MSAA, High refresh 240; Deep Claw; the same
  menu script; both programs with the fixed Aurora so the run gets past the first emblem; two pairs back to back;
  pictures a second and the game's own frames a second over each window, the frame's work from APP_FRAME_TIMES, median):

  | window | before (40ae856b) | after |
  |---|---|---|
  | the Garage, CHOOSE | 203 / 214 pictures, 60 own, 10.5 / 9.8 ms | 202 / 172, 59-58 own, 10.2 / 11.6 ms |
  | SLOTS | 221 / 218, 60 own, 8.8 / 9.9 ms | 235 / 188, 60 own, 8.1 / 9.6 ms |
  | PICK on SAMPLES | **109 / 72, 27.5 / 19.6 own, 34.7 / 46.5 ms** | 223 / 187, 59.4 / 59.9 own, 9.2 / 10.9 ms |

  The PC was shared (the owner's game and other agents' runs), hence the spread between pairs.
- **Not reproduced**: the owner's log also had gfx_dev's "display list 82c0b980 (416 bytes): command da at 51 runs past
  its end" and Aurora's "draw vertex data overrun" just before the depth-copy stop. Runs placing emblems on a stock
  machine and on the owner's customs (Wonder Condor, after Blast Swallow and Round Shell-77 on the stand), paced at
  the owner's settings, had none (scratchpad efix/out/efix-own1).

### An emblem's alpha: blended, doubled (checked 2026-11-16, for picture import)
The game blends an emblem's partial alpha as true translucency; it has no alpha test. Read from the code, then shown
on the stand:
- **Colour and alpha** come from the TEV set up by fn_1_FCA10 (the shell material's callback fn_1_FCF50, set through
  fn_1_563B8). Stage 0 alpha is the depth ramp. Stage 1 is A8_GT: the projector's depth copy > the ramp gives K0's
  alpha (K0 = 0xFFFFFFFF, fn_800736C0), else 0. Stage 2 colour is the picture's colour; its alpha is the picture's
  alpha x the previous stage, **scale 2** (fn_80072E20(2, 0, 0, 1, 1, 0)), clamped. Stage 3 multiplies by the facing
  texture (surfaces turned away fade).
- **No alpha test**: GX's alpha compare is ALWAYS for every model draw (fn_8007001C sets
  GXSetAlphaCompare(ALWAYS, 0, AND, ALWAYS, 0)). Only the shadow map and a screen effect change it, and both set it
  back. fn_1_566EC(1, 0xFF), called by fn_1_FDD7C, is GXSetDstAlpha (fn_80037D40 writes cmode1), not a test.
- **Blended**: the model's translucent meshes draw with GX_BM_BLEND, SRCALPHA / INVSRCALPHA (fn_80075C78 through
  fn_800728A8; the defaults 4 and 5 unless the mesh names others). Without an alpha test, blending is the only way
  that alpha-0 texels leave the machine showing. They do.
- **What survives**: the drawn alpha is min(1, 2 x A). RGB5A3's 3-bit alpha widens to 0, 36, 73, 109, 146, 182, 219
  and 255 of 255. Doubled, that is clear, 0.29, 0.57, 0.86, then opaque for levels 4-7 (and for an opaque texel, the
  top bit set). So a picture shows **four steps of translucency**: clear, about 30 %, 60 % and 85 %. Anything at
  half or more is solid.
- **Shown** (est-alpha4, Wild Goose's stand, slot 1 a picture of eight row bands at levels 0-7, red left / white
  right, size 0.35): the bands draw as a ramp from red and white into the machine's gold, not as a hard edge.
  Shots: scratchpad emblemst/a4crop.png and a4crop2.png. The earlier column test (est-alpha2) put the bands on the
  edge-on axis, so it could not show this.
- **For import**: keep PNG alpha. Map it so that what shows matches the source: the drawn alpha a' = min(1, 2a). A
  source alpha s >= 0.93 (or >= 0xE0, the game's put-pixel rule, fn_3_14794) goes in opaque as 5:5:5. Otherwise use
  the 3-bit level nearest to s/2: s 0 -> 0, 0.29 -> 1, 0.57 -> 2, 0.86 -> 3. No level is ever above 3, because
  levels 4-7 only spend colour bits (4:4:4 against 5:5:5) for no gain. Soft edges survive in those four steps, so
  the import screen needs no edge threshold. The preview should draw the doubled alpha, as the stand does.

### Handover: what is left (2026-11-16)
1. **The drawing editor (E4)** is built (above). Not in it yet: pen sizes, an opacity for the pen (the game blends
   the four translucent steps: "An emblem's alpha"). The mouse: see item 4.
2. **Imports** (phase 3): built, "Emblems: imports" below.
3. **Online** (phase 4): built, "Emblems online, four slots" below.
4. Small: the stand camera does not zoom for PLACE (the sheet's E3 shows the machine larger); the slots' "+ NEW"
   box is small. The mouse is wired in every view since 2026-11-18 (native/polish-garage-emb-*): hover is focus,
   a click on the focused item is A, the wheel scrolls lists and steps rows; PLACE drags the picture (along the
   projector's square), the size bar and Turn and tilt; DRAW draws on press and drag (one undo step a stroke; LINE
   and BOX press at one end, let go at the other); PICTURE drags the square's view (its wheel zooms), the sliders'
   bars and, while erasing, the result. Right-click is Back, as on every page.

## Emblems: imports (native/emblemimport, 2026-11-16)

Pictures, emblem files and garage files brought into the EMBLEM station. menu_emblem_import.c (no drawing, no
buttons: decoding, fitting, the .gci checks, a worker thread, the watched folder, the file list's data),
menu_garage_import.c (the station's FILES and PICTURE screens), app/app_import.c (clipboard, open dialog, files opened
with the program), app_window.c (Ctrl+V, drops).

- **What comes in** is known by its first bytes, never its name (`eimp_kind`): PNG, JPG, a .gci of kind "fze" (an
  emblem file) or "fzc" (a garage file).
  - **A picture** goes to PICTURE. Decoded by stb_image v2.30 (menu/third_party, pinned in THIRD-PARTY-NOTICES.md),
    PNG and JPG only (`STBI_ONLY_PNG`, `STBI_ONLY_JPEG`, `STBI_NO_STDIO`, no SIMD: the menu units' MSVC intrinsics do
    not link). The size is checked before decoding (a PNG's own header first, then `stbi_info_from_memory`: 8192 x
    8192 at most, files 64 MB at most); every return checked. Kept at 1024 at most (shrunk by area).
  - **An emblem file** (`emblem_gci_check`: the game's checksum, kind 4) is copied as it came into the emblem folder
    as `<its name>.gci` (`-2`, `-3` ... when taken), unless MINE has the same picture. It shows in MINE at once.
  - **A garage file** (`eimp_garage_check`, then on the game's thread `emblem_slot_check` per slot): the frame by
    `progress_gci_check` ("fzc", kind 3, version 1, 0x40 + 0x24000 bytes, the game's checksum). Each used record of
    the four (0x81C0 bytes from 0x40 + 0x2060): flags only 0x80000000 / 0x40000000; machine id 0-40; a parts
    machine's three part ids each in its kind's range (body 0-24, cockpit 25-49, booster 50-74: **the exploit**, a
    part index of 0x84 at +0x81A4 / +0x81B4, stops here); the emblem count 0-4; each used slot's flags (bit 31 only),
    part 0-2, numbers finite, eye = target + (0, 0, 5), target z 0, W = H, then `emblem_slot_check` against the
    machine. A record that fails is left out, a slot left off; the notice counts both. A record that passes becomes a
    saved build (`garage_save`, unless an equal build is saved: `garage_same`) and its slots its kept set
    (`estore_put`, only when the machine has none kept: its pictures go to MINE then). Colour words map back to the
    stock colour (`garage_part_colour`), anything else is paint. Nothing of the file reaches the game but what passed,
    in our own record. Checked on the owner's real garage file (copied, read only): its build comes in as saved.
- **IMPORT** (the station's view `V_IMPORT`; emblem-flow step 12, mockup E4, the panel as wide as DRAW's). The title
  IMPORT and the file's name, its size under it. On the left: the picture with the square over it (corner handles),
  the rest dimmed. Under it: YOUR PICTURE (the square's part), ON THE MACHINE (the result as the game draws it: each
  translucent texel's alpha doubled, "An emblem's alpha") and REAL SIZE, then the style in words. On the right, the
  setting rows (menu_setrow.h):
  - FRAME: zoom, with A for MOVE (the arrows move the square). The C-stick or [ ] pans, L / R held zoom.
  - STYLE: LOGO (smooth, no dithering: flat colours, sharp edges), PHOTO (smooth, dithered) or PIXEL ART (each pixel
    kept). Smooth is the area average at 256 then 4 x 4, pixel art nearest at 64; dithering serpentine
    Floyd-Steinberg into each texel's 5 or 4 bits. PIXEL ART is the default for a picture 128 x 128 or smaller,
    PHOTO else.
  - BACKGROUND KEEP / REMOVE (only for a picture without alpha): REMOVE floods from the edges everything within
    TOLERANCE of the edge colour (the median of the square's edge pixels, per channel). TOLERANCE shows with REMOVE.
  - BRIGHTNESS, CONTRAST: -100 to 100.
  - ERASER: brush 1, 3 or 5. A starts erasing on the result (A held erases, Y gives all back, B done).
  - NAME: the file's name to start with; A types it (the pads' keyboard; a click types from the keyboard).
  - **The alpha rule** (`eimp_texel`): source alpha 0xE0 or more is opaque 5:5:5; anything less is 3:4:4:4 at the
    level nearest half the alpha (0-3).
  - **The stand** wears the result on the slot (at most every 0.3 s). START (the green SAVE EMBLEM plate) saves it in
    MY EMBLEMS by its NAME (`estore_emblem_save_as`: "NAME 2" when taken), then asks "PUT IT ON MACHINE?" as DRAW's
    save does. Y ("Draw on it") opens it in DRAW instead. B leaves, and the slot goes back to what it was.
- **The ways in** (all to `eimp_offer_path` / `eimp_offer_bytes`, read on the worker; the game's thread takes the
  results in `eimp_frame`, once a menu frame; a picture waiting opens the Garage and the station from the main page):
  - **IMPORT on the station's home** (2026-11-18, emblem-flow E1: beside + NEW EMBLEM, a blank canvas; the shelves on
    the same screen; Y on MY EMBLEMS too) opens FILES: IMPORT (the Import folder) and EMBLEMS (the Emblems folder's
    pictures: its emblem files are MINE) on L / R, 5 x 2 thumbnails (GARAGE / EMBLEM / ? badges), newest first. A
    opens, Y is Browse… (the system's open dialog: app_dialog.cpp's, the one STORAGE uses, with a PNG / JPG and a .gci
    filter, opening in the Emblems folder). Only the game's folders (the owner, 2026-11-20: "I'm not a fan of it
    looking in Desktop, it should all be folders that the game uses"): Pictures, Downloads and Desktop were FILES'
    folders until then.
    The listing is behind one function, `eimp_list_scan`, for a shared file list to replace.
  - **Ctrl+V** on the window (not while a field types or the tuning panel is open): the clipboard's "image/png"
    (`SDL_GetClipboardData`, Windows' registered "PNG" format).
  - **Drops**: the window is our own Win32 window (app_window.c), not SDL's, so there is no `SDL_EVENT_DROP_FILE`.
    It takes `WM_DROPFILES` (`DragAcceptFiles`), 16 files at most a drop.
  - **Opened with the program**: app_open handlers for .png, .jpg, .jpeg and .gci (paths in UTF-8 from app_open.c).
  - **The Import folder** (app_paths.h `APP_PATH_IMPORT`), looked at every 2 s. A file new to this run (name and time)
    is taken: a .gci as above, a picture fitted with PICTURE's first settings and kept in MINE as `<its name>.gci`
    (skipped when that file is there already).
- **Folders**: every one by `eimp_folder`: Emblems and Import, through app_paths.h, and no other. This module's paths
  are UTF-8 (Windows: the wide calls, so any name opens); the program's (system encoding) are turned into UTF-8 at
  the edge (`eimp_utf8_of_system`). Files we write into the emblem folder get ASCII names.
- **Notices**: the last thing brought in or refused, one plain sentence, 6 s at the panel's foot in SLOTS / PICK /
  FILES, and on stderr as `emblem: ...`.
- **No qsort in menu units on Windows**: the program's `qsort` comparator keeps SysV while the C library's qsort calls
  it in Windows' convention (winabi-table.tsv: `newest_first ... sysv`). The import list crashed at pc 7. The shelf's
  MINE sort (menu_emblem_shelf.c) had the same bug and crashed once MINE held two files; both now sort on their own.
- **Tests** (no dialog, no clipboard, no user folder of the owner's):
  - `EMBLEM_TEST_CLIPBOARD=FILE` is the clipboard's PNG.
  - `EMBLEM_TEST_BROWSE=FILE` is the dialog's answer.
  - `APP_TEST_DROP=FRAME:PATH` posts a drop to the program's own window at that frame (`--paced` only: the window).
  - The menu script's key `P` is Ctrl+V.
  - `--data DIR` gives the Emblems, Import and Machines folders (a hidden run without it has none).
- **Checked** (Windows RTX, wincheck, scratchpad eimp/wc):
  - eimp-r6, lockstep, D:\FZero\emblem-import-in\run2.txt: the folder watch takes stripes.gci and folder-logo.png;
    the paste opens PICTURE on a soft-alpha PNG, then DRAW. FILES opens machine-photo.jpg (as is, then with the
    background off), then pixel-ship.png. Browse answers. Then every bad file: a garage file with the exploit (both
    machines left out), its checksum broken, a short one, an emblem file with a broken checksum, a text file named
    .png, a cut PNG, random bytes as .jpg, a PNG saying 30000 x 30000. Each is refused with its sentence, and the
    program runs on. The real garage file comes in once ("1 was already saved" the second time).
  - eimp-r7, paced: a garage file on the command line (2 machines, 3 emblems, 1 slot with a NaN left off) and a drop
    of pixel-ship.png on the window, which opens PICTURE.
  - Exactness: menu-dev's c936b409 against this, the same script, with an Import folder that the new program takes 2
    files from during the race. Lockstep trace.csv and .states byte-equal (1382 lines; eimp-tr-old / -new).
- **Not done**: the mouse in FILES / PICTURE; a scrolled FILES list beyond 400 files; JPG EXIF rotation (stb_image
  ignores it: a phone photo can come in turned); the Import folder is not watched by the system (a 2 s look).

### Emblems online, four slots (phase 4; built 2026-11-17, native/emblems-online)
A machine's four emblems travel with the racer: the others see them on the machine in the race and one picture of
them beside the name in the lobby. Three repositories: the protocol (messages.toml `EmblemSlot`, `emblems`), the
service (Coordinator.Emblems.cs) and this program.
- **What a player sends**: the racer's kept set as a race's seat of theirs wears it (menu_emblem_store.h
  `emblem_racer_set`; app_menu.c `app_lobby_racer_emblems` -> net_lobby.h `app_lobby_set_emblems`), each used slot its
  placement (part, tilt, turn, x, y, size, flip) and its picture's NAME, the SHA-256 of the 8192 bytes (SHA-256 and
  not app_sha1.c's SHA-1: a name that comes from another player must not be forgeable). It rides with the racer
  wherever the racer goes out: the queue, a lobby's create and join, the machine choice (lobby_session.cpp). Told
  again when the Garage keeps a racer (MO_ACT_RACER, MO_ACT_RACER_KEPT). The single picture (`emblem`, base64) is no
  longer sent; a seat that still carries one (a game from before) is read as before.
- **Pictures once**: the lobby's state (PlayerInfo.emblems) and the match start (SeatSetup.emblems) carry names,
  never pictures. The server asks a player for the pictures it lacks (`emblemsWanted` -> `emblemPicture`); a game
  asks the server for the ones it lacks (`emblemAsk`, at most 16 on their way, asked again after 10 s) as soon as a
  lobby's player or a race's seat names one, so they are here before the race's set-up. A picture is taken only when
  it was asked for, is one picture, and its own bytes give its name (net_lobby.cpp Host `EmblemMessage`,
  `EmblemsFrame`; the hash is the system's: BCrypt on Windows, mbed TLS on Linux, as disc_sha256.c). Kept in host
  memory by name (480 at most, the oldest dropped), across links; what was asked is one link's (cleared at a new
  link).
- **The race**: app_core.cpp `OnlineEmblems` gives each seat its slots (menu_emblem.h `emblem_race_seat_slot`) with
  the pictures the link holds; the set-up checks every slot against the seat's machine as it does the player's own
  (`emblem_slot_check`: a slot that fails is left off). A picture not here at the set-up is left off and counted in
  the log ("N of their pictures not here yet"). The server gives a seat its emblems only when it races the player's
  own machine (not one a mode set, the nearest allowed, or the stock machine under a refused custom).
- **The lobby**: `mo_player.emblem` is the key of the first of the player's emblems whose picture is here
  (net_lobby.h `app_lobby_emblem_pixels`), so a member shows their emblem as soon as they join, before any race.
- **Hide**: Options' "Show other players' emblems" as before (every other player's, lobby and race), and one player's
  from the chat box's name menu (below, "Emblems: hide, report, the disk cache").
- **Proof** (~/projects/emblems-online/tools/race.sh: a local server of piconet-service feat/emblems-four, two Linux
  natives, 8 bots, 1 lap; r1): A wears four emblems, B three; each log has the other's pictures in the lobby
  ("EMBLEM-B 3/3", "EMBLEM-A 4/4") within 10 ms of joining and "2 seats' emblems set up, 7 emblems (0 refused ...)" at
  the race; 5234 steps both ran, 0 checksums and 0 states differ; no desync. port/native/net/tests/run.sh: 0
  differences. The protocol's check.sh and the service's tests (1102 passed) pass.
- **Not built**: pictures arriving after a race's set-up are not put on mid-race; with "Show other players' emblems"
  off (or a player hidden) the pictures are still fetched; a recording's playback shows no seat's emblems (as before);
  the player's own seat wears nothing online on a server from before (as before).

### Emblems: hide, report, the disk cache (native/emblemhide, 2026-11-17)
The owner (2026-11-16): imported pictures reach real players only with a per-player hide and a report. Three
repositories again: the protocol (`emblemReport`, `emblemReported`, `Welcome.emblemReports`), the service
(Coordinator.EmblemReports.cs) and this program (net/emblem_files.cpp, net_lobby.cpp, menu_social.c).
- **What a player sees** (as first built, in Social's LOBBY cards; since 2026-11-19 the chat box's name menu has Hide
  emblems and Report, section "The chat box"): under MESSAGE, MUTE and VIEW a
  second row, `HIDE EMBLEMS` (START) and `REPORT` (the C-stick); the mouse clicks them. HIDE EMBLEMS: that player's
  card shows no emblem (their machine's colour alone), and the chip reads `SHOW EMBLEMS`, which undoes it. REPORT:
  hides them too and the card's second line reads the answer for 6 s: `Reported`, `Not sent: too many reports`,
  `Not sent: the player left`, `Not sent: this server takes no reports` (a server whose welcome does not say
  emblemReports: one from before; nothing is sent to it, since a server from before answers an unknown message with
  bad_message), `Not sent: no link`. The tiles are 160 high (were 170) and the panel 732 (was 716) to make the row.
- **Where it takes effect**: the lobby's view (net_lobby.cpp `View`: `mo_player.emblems_hidden`, `emblem` 0), so every
  page that shows a member's emblem (Social's cards and avatar, the lobby page's roster) shows none; the race: a hidden
  player's seat is given no emblems at the set-up (app_core.cpp `OnlineEmblems`, by the seat's playerId:
  `app_lobby_player_emblems_hidden`; "N seats hidden" in its log line), as a seat that names none; a hide during the
  race stops drawing that seat's from then on (menu_emblem.c `menu_emblems_task` skips it:
  `app_lobby_seat_emblems_hidden`, the last match start's seat -> player); SHOW EMBLEMS during a race shows them from
  the next race when they were hidden at the set-up. Replays: a recording's playback shows no seat's emblems anyway.
- **Why it cannot change the race**: the switch sits where a seat's emblems are already allowed to differ between two
  games (a picture not here yet, Options' switch): the set-up's list of seats, and our own draw task's loop over the
  seats (fn_1_FCFA4 is the game's emblem draw, its work areas are ours in presentation memory). Proof: two races on a
  local server (~/projects/emblems-guard/tools/race.sh): h1, B hides A in the lobby (set-up "1 seats hidden"), reports
  A mid-race: 5203 steps both ran, 0 checksums and 0 states differ; h2, B shows A again before the race and hides A at
  20 s into it (seat 0's draw skipped from then on): 5260 steps, 0 checksums and 0 states differ.
- **Kept by the player's tag**: the hide list is `PROGRAM/hidden-emblems.txt` (app_paths.h `APP_PATH_PROGRAM`, beside
  settings.json), one `TAG NAME` a line, 500 at most (the oldest out), read when the link starts and written on the
  emblem files' worker after each change. The tag is the server's, worked out from the player's key: a native sends
  its key now (settings.json `playerKey`, Launcher.Core's PlayerKey: 32 random bytes, base64url, made once and kept:
  app_core.cpp `app_settings_player_key`), so its tag is the same at every visit to one server (before, the native sent
  none and got a random tag each visit). Keyed by the tag alone (one in 923,521): another server's key gives the same
  player another tag, and the list then simply does not match them there. A run without settings (--config) keeps a
  key for the run only (`PICONET_TEST_PLAYER_KEY`: a test's own).
- **Report**: `EmblemReport { playerId, pictures }` (the names this game holds for them, at most 4); the server names
  the pictures itself and keeps them (net/README.md, the service's Coordinator.EmblemReports.cs). Script verbs for
  tests: `hide NAME`, `show NAME`, `report NAME` (--lobby-script).
- **The disk cache**: ONE file, `CACHE/emblems/emblems.slots` (app_paths.h `APP_PATH_CACHE`: under
  PICONET_LOCALAPPDATA / %LOCALAPPDATA%\Piconet\Cache on a player's start, XDG_CACHE_HOME/piconet on Linux; a run
  with no folders has none: "no disk cache (no folders)"): 1024 fixed slots of 8192 bytes behind a table (per slot
  the picture's SHA-256, its last use, valid), 8 MiB of pictures. Before asking the server, a picture is looked for
  there; each picture the server sends is written there, into a free slot, else the one used longest ago (a read
  touches its use); the slot's bytes are written first, then its table entry (a crash leaves at worst one slot
  unusable). A slot is taken only when its bytes hash to its name, else it is let go and the picture asked of the
  server again (a damaged slot never spreads). The one-file-a-picture cache of before (`<sha256>.rgb5a3` in the same
  folder) is taken in at the first start, each file checked by its hash, and only the files taken are removed, each
  by its own path ("the files of before taken in: N moved into the cache file and removed"). Reads, writes, the
  folder's listing and the hide list are on one worker thread (net/emblem_files.cpp): no frame waits on a disk.
  Proof (native/polish-online-emblemfile, 2026-11-18, ~/projects/polish-online/tools/race.sh, local server): e1 (fresh)
  B makes the file and keeps A's four; e2 (B's folder holding the four `.rgb5a3` files the old program wrote on
  11-17, `PICONET_TEST_EMBLEM_NO_ASK=1`) logs "4 moved into the cache file and removed", has A's four "from the disk
  cache" ("EMBLEM-A 4/4"; A's own restart: "3 pictures in .../emblems.slots") and the race sets them up (7 emblems);
  e3 (a byte of one slot flipped) logs "19668d55 dropped (its slot's bytes are not its name's)", asks the server for
  1 picture and writes it again (its SHA-256 its name). All three 0 checksums and 0 states differ. Unit test:
  net/tests/test_emblem_files.cpp (restart, damaged slot, the slot used longest ago, migration, a file of another
  layout).

### Emblems: the outer ring stays clear (native/emblemring, 2026-11-17)
The fault (online, the test stack): another player's machine wearing four emblems drew with its upper body solid
black and two yellow patches. The pictures were a coloured square with a white F and an opaque black border out to
the edge.
- **The cause is the picture's edge, not the online path.** fn_1_FD844 makes each slot's texture
  `GXInitTexObj(texobj, image, 64, 64, RGB5A3, GX_CLAMP, GX_CLAMP, 0)`, and fn_1_FDD7C draws it on the part's whole
  "emb" shell. A fragment outside the picture's square takes the nearest edge texel, so an edge that is not clear
  paints the whole part (wherever the projector's depth test passes). The game never makes such a picture: its
  drawing editor puts rows 0 and 63 and columns 0 and 63 clear after a shape is drawn (customize.rel fn_3_16FD0,
  colour lbl_3_rodata_5EC = 0), and each of the disc's 85 pictures (sample.bin 41, chara.bin 44) has that ring clear.
  Ours did not keep it: the canvas drew to the edge, a fitted photo was opaque to the edge, and a picture from
  another player or a file was used as it came.
- **Shown to be the same on the wearer's own game**: the Garage's stand with the same four pictures (wincheck
  ering-g0, menu-dev's 6b09b99a) had the same black body. So the wire's fields, the slot order and the seat's set-up
  were not it.
- **The fix** (menu_emblem.h `emblem_pic_ring_clear`):
  - every picture that goes into a game record gets the ring clear (`emblem_record_fill`: the race's seats, the
    player's own and the others', and the Garage's stand). The kept picture, its file and its name online (the
    SHA-256 of its bytes) are not changed;
  - the canvas keeps it clear (menu_emblem_canvas.c: no tool writes the ring, a picture opened there loses what it
    had on it; the cursor stays on 1..62), and the picture fit clears it (menu_emblem_import.c `eimp_render`), so
    what DRAW and PICTURE show is what the machine shows, and the files we write are ones the console draws right.
- **Checked** (~/projects/emblem-ring): the Garage before and after (ering-g0, ering-g1); a local server with the
  normal mode alone, a Linux player wearing the four on machine 5 and the Windows program watching it (tools/local.sh,
  run on1); net/tests/run.sh 0 differences. Drawing only: no step reads a record.

### Emblems on the demo's machine (native/emblem-apply, 2026-11-19)

The owner: "Emblems don't seem to be applied. I put an emblem on and didn't see my vehicle with it" (menu-dev
7e0b53d5: an import put on Deep Claw, kept, then the demo driven with X).
- **Cause.** The demo's races carried no emblems at all (app_core.cpp cleared every seat for them, menu_emblems_setup
  set none up), so the machine behind the menu and the one driven from it never wore any; and leaving the Garage with
  only the emblems changed was "already racing it (nothing made anew)" (racing_already: emblems are not part of the
  build). A Solo or Practice race read them at its start and showed them; the lobby link was told them only when the
  build itself changed (garage_keep's early return).
- **The demo's followed seat** wears the emblems of the build it races: menu_garage.c `menu_demo_emblems` (the race
  block's build, `emblem_build_set`) is read at each demo race's set-up (menu_emblem.c, `demo_race`: app_step.c
  `app_step_demo_on` and not a race of the menu's).
- **A change at once.** Each menu frame `demo_emblems_frame` looks at the race block's build and `estore_changes`; on a
  change (an emblem added, moved, removed, mirrored, a twin; another machine) `menu_emblems_demo_set` puts the set on
  the seat in the running race: the record and work area made again (`seat_make`), the shells loaded when the car has
  none of ours, the task registered when the race had none (`lead_task`), and the depth pictures at the emblem task's
  next run (`project_pending`: the EFB's 128 x 128 corner put aside and laid back, as the stand). The lobby link is told
  the racer's emblems on every kept change (`mo_racer_kept`).
- **Swaps.** A swap (another machine, paint, colour) takes the seat's shells off its car object first
  (`menu_emblems_seat_off`: freed once Aurora is past them), since the swap hands the object to the loan or the
  set-up's copy and those are freed by the game's own teardown in another zone; the teardown (`menu_garage_cars_end`,
  freed now) and a course switch's cut (`garage_races_leaving`, with the lease) do the same. Then they are made again
  on the new object (`G.emblems_again`).
- **Never under a full cover.** The depth pictures are copied once and read every frame after; a frame under the menu's
  full cover (the Garage's scene, a page over a race that is being shown) leaves the race's drawing out, copies
  included, and the emblems compared with a depth picture never made showed nowhere. Both the live projection and
  the set-up ask for an uncovered picture (`app_races_picture_asked`). This also hit set-ups before: a Practice race
  shown under its page drew no emblems in one run of two (pq-fix4 against pq-base, the same build's set-up path).
- **Exactness.** Picture only; the game's calls in a running race run on a stack of our own (`own_call`, presentation
  memory) with the locked cache put back, as the swap's. A task of an older race still drawn with the pooled work area
  draws nothing (`inst_ref_mine`).
- **Checked** (Windows, hidden, wincheck --exact, scripts in ~/projects/emblem-apply/scripts): the station's script
  (Garage, put the test flag on the side, a mirrored twin, leave, X) against the base: trace.csv and .states
  byte-equal over 1582 steps; a demo with emblems kept from the start and two course switches: every common step's
  checksum and states equal (only the cut's step differs, as between two base runs: 27 steps). Shots: the demo's
  machine and the driven one wear the emblems after the change; a Practice race wears them; the stand as before.
- Not done: the machine pickers' thumbnails carry no emblems (they never did); online not run (the link is told; the
  others' come by the lobby as before).

### The emblem through the wing at the first start (native/emblem-first, 2026-11-20)

The owner: "When first loading into the game the emblem looks wrong. It looks like it is 'projected' to the part
below. Then switching courses fixes it." (Deep Claw from behind: a large PICONET on the body panel under the rear wing
as well as the small one on the wing's top.)
- **Cause.** The projectors' depth picture (fn_1_FD844 -> fn_1_FC760: the machine's depth from each projector, a
  128 x 128 Z8 copy) is drawn and copied once and read every frame after. Aurora leaves a draw out of its frame while
  its pipeline compiles (its default; `AURORA_DRAWS_BLOCKING=1` only in tests). When the machine's depth draws were
  left out, the copy held the corner's clear (far everywhere), every fragment under the projector passed the emblem's
  depth test (A8_GT against the copy), and the emblem showed on every surface the projector reaches, larger the further
  away (the frustum): through the wing onto the panel below. It stayed until a race's set-up made the picture again.
- **Why the first start.** The first demo race is set up with the race block's machine; the Garage swaps the followed
  seat's machine in, and its emblems are put on in the running race (`menu_emblems_demo_set`) and projected at the
  emblem task's next run, the first menu frame, right after the start's veil lifts, while that machine's pipelines
  still compile. The owner's two logs with the fault: the projection in that frame, Aurora's "frame 12: skipped 113 of
  640 draws, 16 pipelines missing". A course switch's race sets its emblems up at its first frame, its pipelines made
  by then. Not the depth state: the race's zmode at the pass is LEQUAL with updates on and depth before texturing, as at
  the set-up (logged in both a faulty and a sound run).
- **Fix.** Every fn_1_FD844 (the set-up's `seat_make`, `project_call` in the running race, the stand's
  `stand_emblems_draw`) runs between `menu_emblems_depth_wait(1)` and `(0)`: gfx_frame.c `gfx_draws_blocking` puts
  upstream Aurora's GX_AURORA_SET_DRAWS_BLOCKING in the FIFO, so those draws wait for their pipelines (a few ms, once a
  change); off again after (the run's AURORA_DRAWS_BLOCKING kept). gfx_dev.c's parser knows the command's length (4).
  `EMBLEM_PROJECT_NOWAIT=1`: as before (a test). The trace's projection line names its picture ("in picture 11").
- **Proven** (Windows, hidden, lockstep, 2560x1440 (AURORA_TEST_SIZE), runtime sceneload-rt-a20, a copy of
  r070-owner-data with demoCourse 36, Mute City; script: X at menu frame 300 (the drive), the pad's D-pad right at 1000
  (a course switch to 39); crops of copies 800 and 1650):
  - the fault depends on the compile's race, so it was forced: `--cold --no-seed` and AURORA_PIPELINE_THREADS=1. With
    `EMBLEM_PROJECT_NOWAIT=1`, 2 runs of 2 show the emblem through the wing at the first load, and after the switch too
    (that race's set-up pass lost its draws as well); waiting, 2 of 2 are right in both;
  - with the compile at full speed (`--cold --no-seed`): not waiting, 1 run of 3 faulty, waiting 2 of 2 right; the
    build before (a52a26ab) on Mute City, 1 of 1 faulty with a warm cache (the owner's picture: wrong at the first
    load, right after the switch), 0 of 1 cold. Fire Field (the copy's own demoCourse 17), warm: 0 of 2.
- Picture only: the commands go into the stream; no step reads anything of it (the exact gate, land.sh --dry-run).

## Avatar (native/lobby-avatar, 2026-11-20)

The emblem shown beside the player's name (lobbies, rosters, the Quick Play hero card; showing others' is the views'
work). One setting, settings.json `"avatar"` (app_core.h `app_settings.avatar`; app/OPTIONS.md): left out = Machine
emblem (the default), `"none"`, or a picture's name, the 64 lowercase hex SHA-256 of its 8192 bytes (an emblem slot's
online name, `eshelf_pic_name`), so a renamed file keeps it. Placement: the coordinator's decision, stills
qp-mockups/out/AV-a/b/c (drawn over captures, accepted 2026-11-20).

- **Resolving** (menu_emblem_store.c `emblem_avatar`): Machine emblem is the raced build's first used slot
  (`emblem_racer_set`: settings.json "racer", a stock machine's kept set or a custom's by its parts, the emblem file
  from before the station when none is kept); a build with no emblem has no avatar. A picture's name is looked up on
  the shelves (`eshelf_find_name`: MY EMBLEMS read at the first ask, each picture's name worked out once); one no
  longer there (its file deleted) reads as Machine emblem and the setting is kept (it comes back with the file).
- **Told to the link**: `emblem_avatar_frame`, each menu frame from app_menu.c, calls `menu_online_avatar_set` at the
  first frame and whenever the name changes (the setting, the racer, its emblems), with the picture's 8192 bytes (the
  link answers the server's ask for it from them, whichever shelf it came from); NULL, NULL for none. Log line
  `emblem: avatar told to the link: HEX (Machine emblem: PICO)`.
- **Options' door**: ONLINE, the row "Avatar" under Racer name (an action row; the app's look is its words for the log).
  Its value is the picture (52 square, the cell's ground and checkerboard, at the value's end) and its name ("Machine
  emblem", "None", or the shelf's name). A (or a click) opens the shelf as an opaque sheet under the row, the
  selection bar's width (MORE's look): the station's widget with two lead cells on MY EMBLEMS, MACHINE (the machine's
  picture under the word) and NONE; the value kept ringed green, the focus white; the name and "n of N" under. L R the
  shelves, A keeps and closes (a pilot's not unlocked: nothing), B closes as it was; the pointer: a cell takes the
  focus, the focused one keeps, the wheel scrolls, a click off the sheet closes. Hints Choose, Shelf, Back.
- **The station's door**: the shelf's picture that is the avatar (by its bytes, any kind: with Machine emblem it is the
  machine's first picture) wears an AVATAR tag, a dark chip astride the cell's foot. Z on the shelf, or the SET AS
  AVATAR chip beside EDIT and MORE, makes the focused picture the avatar (not on the avatar itself, nor a locked pilot).
  Z was free there (on the slots it is Copy to other side); the Garage's header no longer shows the room swing's Z
  glyph while a station is open (menu_garage_ui.c `draw_rooms`: that Z swings the rooms only with no station open).
- **One widget** (menu_emblem_shelf.h `eshelf_view`, `eshelf_view_draw`, `eshelf_picture`): the station's home shelf
  (its draw, the arrows, L R, the wheel, the cells' ids) moved out of menu_garage_emblem.c so both pages draw the same.
- **Proven** (hidden wincheck runs on a throwaway copy of the owner's data, scratchpad avatar/wc):
  - the station unchanged: one walk (focus over the slots and the shelf, L R, SAMPLES' second row, back up, a pick
    into PLACE, B out, ADD) with `EMBLEM_TRACE=1` on the build before (6ec766d3 + lobby-facts) and after: the 35 trace
    lines equal (av-walk-before / av-walk-after);
  - av-p1a (2560x1440): the picker, then NET, None, Machine emblem, Sample 2 (SAMPLES) and NET chosen, each logged
    ("option 95 is now", "avatar told to the link") and drawn in the row;
  - av-p1b (2560x1440, a new start): NET read back and told at the start; the station's tag on NET; Z on PICO: the tag
    moves, the setting written and told;
  - av-p2 / av-p3 (the lockstep size): the row and the picker after another start (PICO).
- **Not proven here**: the server's side (the plumbing worker's), a picture arriving for another player, the pad's
  real glyphs (the runs show the keyboard's).

## Emblems: snapping, faces, mouse and keys (native/emblem-pro, 2026-11-19)

The owner: "lacking some modern features ... snap the machine to a set number of degrees ... a 'from this face'
feature which snaps the camera to that face ... the emblem editor should be more powerful with a mouse and keyboard
... some of the mouse UI choices you use don't really match." Conventions taken, not made up: Shift snaps rotations to
15 degrees (Figma, Photoshop), Shift-drag keeps a move to one axis, a Snap switch as Blender's magnet, Blender's number
keys for views, Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z, Delete, Ctrl+D, arrows nudge.

- **Snapping.** `gemb_snap()` = the panel's Snap row (session only) XOR Shift held. Snapping: the projector's turn and
  tilt onto 15-degree marks (the stick in 15-degree steps every 12 frames, the Turn row's drag and wheel, the knob);
  sizes in 5 % of the largest (the corners); a move's middle onto the machine's centre line within `CENTRE_SNAP`. The
  home's turntable drag and orbit keys snap to 15 degrees too (`gui_station_step`, `station_orbit`).
- **Views.** Blender's digits (the top row or the number pad): 1 front, 3 right, 7 top, Ctrl for the other side (back,
  left; Ctrl+7 says no view from below: the game projects from above only); 4 6 8 2 orbit 15 degrees; + - and the
  wheel zoom (0.4-1.8 of the distance); Home the view back (PLACE: along the emblem; the home: the station's height,
  zoom 1). PLACE's preset views are the player's own camera (`CAM_FREE`, looking at the part's middle from the
  station's distance); the home's turn the turntable (`gui_station_view`), eased over 320 ms (Direction D's Emphasis).
- **From this face.** A still left click on the machine (PLACE), F (the face under the pointer, or under the emblem's
  middle), the panel's "Square to the face" row, or the pad's D-pad Down. The stand's draw is tapped
  (`gfx_vertex_tap` with its new `prim` callback) into a host-memory triangle list (menu_garage.c
  `garage_stand_pick_ask/take`), a pointer ray is cast against it (Moeller-Trumbore), the hit's normal is the
  area-weighted mean of the faces within 0.18 (scaled) and 25 degrees of it (one panel, not one triangle's facet), and
  it is brought back into the machine's frame through the draw's own matrix. `face_put` aims the projector straight
  into it (its tilt clamped to the game's 11.25-90 degrees: a face looking down says so), keeps the turn on a flat top,
  moves the square's middle there and switches the part when the point is in another's box; the camera
  (`CAM_FACE`) eases to look straight down the normal. Checked: the projector's way measured from the stand's frame
  equals `proj_axes`'s formula (trace `way`), and after a face pick it equals the face's normal.
- **Mouse.** PLACE: drag the square to move (Shift: one axis), the square corners size it, the round knob on its stem
  turns it about its middle; the wheel zooms everywhere over the scene (it no longer sizes over the square: the Size
  row's wheel does). Left drag on the machine, right drag or middle drag: orbit (PLACE: the player's own camera; the
  home: the turntable and the height). A right click with no move is still Back (`menu_pointer_owns_right`, CLICK_SLOP
  6). The home: a click on an emblem on the machine opens it in PLACE (`PICK_CHOOSE`, the smallest square holding the
  hit). Cursors: the cross over the machine in PLACE, the active pointer on the square (MENU_LOOK_GRAB), diagonal size over corners (by
  their screen corner), rotate over the knob and the Turn row, sideways size over the Size row, orbit while orbiting,
  the dropper and cross over the canvas (by tool).
- **Keys.** `menu_keys()` (menu.h `MENU_KEY_*`, read by DirectInput scan codes so they stand where they are on any
  layout; none while a field is typed in); scripts: `FRAME keys NAMES` (`help` is ?). Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z
  undo and redo (32 steps, host memory; PLACE's own steps are undone one by one and become one step when it closes;
  drags coalesce, a press with no move leaves none); Delete removes the slot with no question (undoable); Ctrl+D
  copies it to the next free slot (+0.08 across) and opens the copy; arrows nudge 0.01 (Shift 0.05) along the screen.
- **Shortcuts' card.** A "? Shortcuts" chip over the scene's lower left (shown with a keyboard or a pointer in use); ?
  or a click opens a two-column card of the keys and mouse actions, ? again or "Hide shortcuts" shuts it.
- **The colour wheel** runs the usual way now (red right, hues counter-clockwise: yellow upper right), the mirror of
  before (menu_cpick.c `wheel_at` `atan2(-dy, dx)`); the pad's Right still moves the knob clockwise.

## Text entry, the on-screen keyboard and scrolling lists (textin, 2026-11-15)

Engine parts for the coming online screens (lobby, chat), to the lobby design's list ("What the engine needs" in the
coordinator's `lobbydesign/out/DESIGN.md`). The screens use `menu_ui.h` only; nothing here draws unless a page calls it.

### The interface (menu_ui.h)

- **Frame.** `mui_frame(aspect, picture_width)` once per draw: returns the width in 1080ths. `mui_efb_x/y` and
  `mui_from_efb_x/y` convert.
- **Text.** `mui_text(_n)`, `mui_text_align`, `mui_text_width(_n)`, `mui_text_hit` (the caret's place from a pointer),
  `mui_wrap(face, s, size, width, starts, max)` (word wrap; long words are cut). UTF-8 everywhere; ASCII pairs kerned.
- **Shapes.** `mui_rect`, `mui_rrect` (rounded: `menu_gx_rrect`, a fan with a soft rim), `mui_plate`, `mui_line`,
  `mui_outline`, `mui_hit`; `mui_clip_push/pop` (screen rects, nested: menu_gx's scissor).
- **A turned plane.** `mui_plane_set(&p)`, then `mui_plane_text/rect/quad`: pieces are cut on the CPU against
  `p.clip` in the plane's own units (Sutherland-Hodgman) and fade over `p.fade` units at its top and bottom, for
  roster lists drawn in a 3D page's plane under any matrix.
- **Hold to confirm.** `mui_hold_update(&h, held, dt, fill_s, drain_s)`: `amount` 0..1 for the ring, `done` once.
- **Fields.** `mui_field_init(&f, kind, hint)`; kinds `MUI_FIELD_CHAT` (200), `NAME` (16, the server's letters, shown
  in capitals, no leading or double spaces), `PASSWORD` (64, drawn as dots), `PLAIN` (any max; lobby names use
  `MUI_LOBBY_NAME_MAX` 32). Limits count UTF-16 units after the server's filters (control and bidi characters
  dropped), as the server counts. `mui_field_key/insert/compose/take/pointer/draw`; events `MUI_SENT`, `MUI_CANCEL`,
  `MUI_TAB(_BACK)`, `MUI_PAGE_UP/DOWN`. Caret, selection (shift, mouse drag, Ctrl+A), Ctrl word moves, Ctrl+C/X/V,
  sideways scroll, a counter from 75% of the limit, a flash when refused.
- **Focus.** `mui_focus(&f)` / `mui_focus(0)`. While a field has focus every key goes to it except Enter, Esc, Tab
  and PgUp/PgDn (which come back as events); the program's side is `menu_text_active/input/key/compose/caret`.
- **On-screen keyboard.** `mui_osk_open/close/input/draw/pointer`, `mui_osk_set_quick` (the quick lines; chat starts
  with gg, gl, nice, one more). Rows: quick lines, four rows of ten (letters, symbols, accents pages), then shift,
  page, space, accents, del. A types (a quick line into an empty chat sends at once), X delete, Y space, START send,
  B close, L/R caret, Z page; held directions repeat (the menu's one repeat, below). A name field gets capitals only.
- **Held directions repeat.** `mui_repeat_update(&r, held, pressed, now)`: the menu's one repeat (owner 2026-11-15:
  "you are unable to simply hold the joystick to a direction to keep going in that direction on the slider"). A
  direction pressed and held steps again after 0.40 s, then 10 a second, 20 a second from 1.4 s held (a console
  menu's usual delay and rate); each direction on its own, at most one step an update, only for a hold the menu saw
  pressed (one held into the menu from a race does not repeat). It works on the menu's buttons, so on everything the
  ports and the window give them: the GameCube stick and D-pad, other pads' sticks and D-pads, the arrow keys.
  menu.c keeps one for the pages (`M.rep`, handed to `opt_update` and `gui_update` as `repeat`); the on-screen
  keyboard keeps its own. **What repeats:** Options' sliders (the three volumes, Motion Blur Shutter, Stick dead zone,
  C-Stick dead zone), the RACE page's Laps, the Garage's colour ring and its Richness and Brightness bars (PAINT), its
  setting slider (SETTING), the on-screen keyboard's keys. **What does not:** choices and toggles (a press a step: a
  choice such as Resolution or Anti-aliasing applies each value it passes, and the course list wraps), the rows up and
  down, the grids (CHOOSE, PARTS), the swatches and the paint's tabs. `MENU_REPEAT_LOG=1` says each repeat
  (`menu: repeat at T s: right (page P)`) and the Garage's values each repeat moves (`garage: held at T s: ...`).
- **Scroll.** `mui_scroll_init/update(pad_dir, dt)/wheel/page/stick/pointer/set_content/to_end/at_end/more_below/
  rows_visible/draw_bar`: eased offset (45 ms half-life), pad taps a line then accelerates to 5x on hold, drag with
  fling, variable row heights through `rows_visible(top[0..n])` (a binary search: only visible rows drawn).
- **Chat.** `mui_chat_init/add/update/draw/pointer/latest/free`: a ring of lines, each wrapped once when added; names
  grouped; stays at the newest line unless the player scrolled up, then a LATEST pill with a green dot.

### Choices

- Windows text comes from the program's own Win32 window (`app_window.c`): WM_CHAR (surrogate pairs), keys, and IMM32
  loaded at run time (composition, result, the candidate window placed at the caret), which is what SDL3 does inside.
  SDL's text input cannot be used because the window is not SDL's. The clipboard is CF_UNICODETEXT. Linux has no
  player window yet: when it gets one, its SDL_EVENT_TEXT_INPUT/EDITING feed the same `menu_text_*` calls.
- Steam Big Picture's keyboard is an option only, not depended on: under Big Picture or a Deck (`SteamTenfoot` /
  `SteamDeck` set) `steam://open/keyboard` could be offered instead of ours. Not built.
- The right stick is the menu's analog cursor; the screens read the pad's substick themselves and pass it to
  `mui_scroll_stick`.

### Font coverage

The atlas is 1024x948 (was 1024 wide, smaller): the UI face holds ASCII, Latin-1 (A1-FF), Latin Extended-A
(100-17F) and the marks – — ‘ ’ “ ” • … € (325 glyphs); the display face adds accented capitals (C0-DE, Extended-A
capitals, Ÿ; 145 glyphs; it has no lower case). Anything else draws as '?'.

Saira itself also has Vietnamese (90 of 96) but no Cyrillic (0), Greek (4 of the range), CJK, kana, Hangul or emoji.
Covering those needs a second atlas page or glyphs baked on demand into an LRU region from a fallback font. On disk:
Noto Sans JP (OFL, `C:\Windows\Fonts`: kana, about 12.7K CJK, some Cyrillic and Greek), DejaVu Sans in WSL (full
Cyrillic and Greek). Malgun (Hangul) is Windows' own and cannot ship. No emoji font. Not built.

### Checks (wincheck, hidden, script input)

Scripts in `D:\FZero\textin\` (s5.txt the full run). `ti-a1`..`ti-a5` PASS: typing, accents, paste, IME
composition, the '?' fallback, Ctrl+Backspace, Enter and START send, Tab/Shift+Tab, PgUp/PgDn, the keyboard by pad
(letters, space, delete, symbols page, caret, held repeat), B close then B leave, pad scroll, wheel, drag, the name
filter, the password. `ti-o2` PASS: Options' racer name typed and saved. The chat's drawing costs the same with 20,
500 and 5000 lines (160-260 µs a frame on average, 11-12 rows drawn). The menu's picture with the test page off
matches the base build (at most one level on a few pixels, as two base runs differ).

### Left out

The Linux SDL text path and clipboard (no window there yet); CJK, Cyrillic, Greek and emoji glyphs; Vietnamese
(does not fit this page with the rest); right-stick routing (above); Big Picture's keyboard.

## Scroll bars (native/scrollbars, 2026-11-19)

The owner (2026-11-19): "make scroll bars actually scroll and that you can drag them with the mouse." Until then each
list drew its own bar as an indicator only. Now one widget, `mui_bar` (menu_ui.h, menu_ui_list.c), is every list's
bar, and each list's private bar is gone.

- **What it does.** The thumb drags with the mouse: the list follows the pointer exactly and keeps the place on the
  thumb where it was taken. A press on the track pages toward the press (a view a page) and, held past 0.35 s, pages
  again every 50 ms until the thumb reaches the pointer (Windows' and Steam's lists; no jump). The wheel over the bar
  scrolls the list as over the list. Pad and keys are unchanged.
- **The look.** At rest Options' bar as before: the track RAISED, the thumb DIM, 8 wide, round. Under the pointer it
  widens to 12, the track takes the hover's white 24% and the thumb goes half way to white; while dragged the thumb
  is white. Eased in and out (D's Quick, 120 ms). Shown only when the content is taller than the view; the thumb is
  48 long at least. The pointer's area is 28 wide (wider than the drawn bar), the track's height.
- **The pointer's path.** Each bar drawn names a hit region (ids 0xF00000-0xF0000F, a slot a bar). menu.c asks the
  bars before the pages: `menu_pointer_at` gives no item under a bar (no hover focus, no click at the release; the
  look is the plain pointer, over the thumb and while dragged: owner 11-20 "a normal mouse"), `menu_pointer` gives a press on a bar and the drag that
  follows to the bar alone (no page's own pointer runs then, so no row is chosen and no content dragged, even when
  the pointer leaves the bar or is let go over a row), and the wheel over no item goes to a bar under it
  (`menu_pointer_wheel`, app_menu.c). Never under a question, the pause menu or Social's panel.
- **A list's side.** It keeps a `mui_bar`, calls `mui_bar_take` before reading its offset (a drag: be there at once;
  a page: go there with the list's own glide; wheel turns: the list's own wheel) and `mui_bar_draw` after its rows. A
  `mui_scroll` keeps one and takes its asks in `mui_scroll_update`, so its lists need only `mui_scroll_draw_bar`.
- **The lists on it**: Options (its rows, ABOUT's text), Replays, Custom lobbies (the browser and the rule editor's
  two panels), Create (MODS and BALANCE), the mode picker (Practice), the Garage's SHOP (rows: the list moves a row at a
  time, and the focus is no longer pulled back into view until it moves), the demo picker (its lists and the course
  cards), the chat history (menu_ui_test.c's). Lists that scroll without a bar (the EMBLEM station's pictures, the
  imports' files, the custom lobby's course cards) still have none.
- **Checked** (wincheck --paced, the menu script's window mouse `m@X,Y`: hidden, never the real mouse): Replays with 37
  rows, Options ABOUT and the demo picker's course cards: hover, a drag down and off the bar onto the rows, a release
  there (no click in the `APP_INPUT_POINTER_LOG` lines, the focus kept), a held track press paging to the end, a
  press above, wheel notches over the bar.

## Online: Join, the lobby and chat (lobbyui, 2026-11-15)

The first online screens, to the owner's design A "Trackside" (lobbydesign/out DESIGN.md and stills 01-04, A1-A6 in
the coordinator's scratchpad). The behaviour is the launcher's (0.6.5: Launcher.Core QuickPlaySession and
ServerStatusFeed, the Play page's lobby rows, StatusText's words, LobbyViewModel.Chat); this code shows it.

**The data path.** `menu_online.h` is the one interface: a plain-C view (fixed-width types only: the link is C++ of
another calling convention on Windows) that the program fills each frame (`menu_online_get`), the player's acts
passed back (`menu_online_act`), the chat lines by index (`menu_online_chat`), emblem pictures by key
(`menu_online_emblem`). app_menu.c sets the pointers when the program has a lobby link (`--lobby URL` with `--menu`);
without one the pages say "No server". net/net_lobby.cpp fills the view (net/README.md "The menus' link").

**Pages** (menu.c: `PAGE_ONLINE`, `PAGE_QUICK`, `PAGE_LOBBY` after `PAGE_DRIVE`).
- ONLINE (main page row ONLINE): QUICK PLAY and CUSTOM LOBBIES. CUSTOM LOBBIES is section "Custom lobbies"
  (dimmed only without a server). QUICK PLAY's
  line is "N online · M lobbies" from the server's status (GET /api/status, asked every 5 s while an online page
  shows, as the launcher's ServerStatusFeed), "Connecting" or "No answer".
- QUICK PLAY: ANY LOBBY first (the server's queue picks; its line names the lobby the launcher's rule would pick, the
  fullest with room, or "A new lobby"), then each lobby as QUICK PLAY N with its stage words (Gathering, Course vote,
  Machines, Racing · Lap x/y) and its seat ticks with players/capacity. A lobby of another release line is dimmed
  ("Version X") and cannot be joined. Up to 4 lobbies show besides ANY LOBBY. Any lobby is joined at any stage
  (JoinLobby by its Quick Play id; one racing takes the player as NEXT RACE). The hovered row's course shows top right:
  the venue in capitals and the course, over the game's own course-select picture of the venue (menu.c
  `quick_preview`, menu_titleart.h `title_art_venue`: the copy the vote's cards and the course picker show) on a
  leaning plate as wide as the names; a dark plate where the disc has no picture. `mo_quick_course` is the row's
  lobby's course.
- The lobby (A1): the camera turns into the lobby's race with the standard orbit (**not** the design's 2 s flight);
  the demo moves to the lobby's course when it differs (app_menu.c lobby_course: the next demo race, at the title
  request, app_direct.c `app_demo_course_next`). The roster in a plane turned in the world on the left: NEXT RACE
  (the player first, the gold bar over their name), then RACING n in live places, KOs last and "n more · k KO" at
  the foot; each row: place, emblem, the generic tag slot (`mo_player.mark`, empty today), name. The ping shows on the
  focused row's plate only. The title group on the right: QUICK PLAY N, "Venue · Course", NEXT RACE with the
  countdown when the server gives one (else LAP x/y while racing, or the stage), and READY (the start vote, ticked by
  default, START toggles it; in a custom lobby unticked at each gathering, as the 0.6.5 launcher's "Vote to start" was
  a click: the host starts with START RACE). Actions: Y GARAGE (the Garage, back to the lobby), X WARM-UP (dim, not built), B LEAVE
  (held 0.6 s, the plate fills; the lobby folds and the player lands on Quick Play with that lobby's row hovered).
  Up/down move the focus; A follows the focused racer (the camera's seat changes: a cut, not a swing), L/R step the
  followed racer.
- The race: at the match start the race path takes over (NETRACE.md), and after it the menu comes back on the
  lobby's page (app_menu.c `s_resume = 3`, `menu_show_lobby`).

**Chat**: the chat sidebar (A6) and its edge tab were replaced by Social, and Social by the chat box (section "The
chat box" below). The server's
limits and filters are the session's (lobby_checks).
Options > ONLINE "Hide swear words" (`hideSwearWords`, on by default as the launcher's) masks every line shown, the
player's own too, as the launcher's ChatMask (net/chat_mask.h, `menu_online_mask`); switched, the kept lines are
taken again the new way.

**Emblems** in roster rows: the player's own always; another player's once a match start has carried it
(SeatSetup.emblem). The protocol has no emblem in a lobby's member list, so a player who has not raced with you
shows none. Options' "Show other players' emblems" off shows only your own. The picture's bytes go as they are into
a 64 x 64 RGB5A3 image (16 kept).

**Tests** (scratchpad lobbyui/: bin/lan.sh, in/, runs/, shots/): the emblem branch's local server (ports 47960/1),
2 bots, two Linux natives and a Windows one through wincheck.sh, each with a menu script. The log lines
`menu online: N online, lobbies: ...` and `menu online: lobby ID, stage: names` say what the pages show.
- r3: join by name, A/B/C see each other, global chat both ways, C joins a racing lobby as NEXT RACE, leaves, ANY
  LOBBY makes QUICK PLAY 2 (gathering) beside QUICK PLAY 1 (racing); shots of Quick Play, the lobby, chat with the
  pad's keyboard.
- r6: lobby chat both ways (A and C), A and C race (2 seats with an emblem), both come back to the lobby's page, the
  other racer's emblem in A's roster, A leaves (hold B) and joins again by name.
- r8: C's "what the fuck, sh!tty boost" shows as "what the ****, ****** boost"; the Quick Play page on a bright course
  (white lines, black-slot seat ticks, the hints on a black band). r10 (A with --data): Y GARAGE from the lobby, the
  build kept, "racer: machine 2"; at the machine choice the server's lobby lists NATIVE-A on machine 2 (was 0).

**The racer.** The machine kept in settings.json "racer" (the Garage's) goes with the hello's racer at the link's
start, and after a Garage visit from the lobby (Y) to the session (`app_lobby_set_racer`, LobbySession::SetRacer),
which tells the server at the next machine choice (MachineChoice), as the launcher's Garage visit in a lobby does.
No server change.

**The lobby's votes** (lobbyvote, 2026-11-15; the behaviour is the launcher's 0.6.5 LobbyViewModel.Stages, its CPU
vote and LobbyViewModel.Machine). The look is the owner's pick of three directions (direction 1, the hand: "rows of
cards instead of crowding ... 5 at the max ... random would be its own row at the bottom"). Each card is its own
plane of the view (menu.c `menu_view_plane_local`: the hand plane, then the card's place, its turn in the fan and its
turn over), so it fans and flips in true 3D; `mo_draw_cards` draws them after the title group, and the left plane
keeps only Y GARAGE, X and B LEAVE while a hand is out.
- **Course vote** (stage starting with a CourseVote): a hand of cards at the picture's foot, rows of five at most,
  Random course its own row under them (its top shows; focused, it comes out whole). A card: the course's picture
  from the disc (bmp_e/stg/bmp_stg_*.tpl, the launcher's DiscArt.Venue map; Random face down), its laps and a spicy
  card's badge (amber) on it, the venue, the course, a tick a vote (the player's own gold), its chance with a bar
  (CourseDraw.Chances/Percent); the player's vote a gold edge. The focus is lifted out of the hand with the green
  ring. Left Right along a row, Up Down between rows, A (or a click) votes; it can change until the vote ends. The
  clock and "n of m voted" are in the title group.
- **The flip** (X, again to turn it back): the focused card comes up to the middle and turns over: the mode's whole
  line (VoteCard.about), its laps, the rules the card changes a line each (VoteCard.rules) and the lobby's stat pack
  (its label as the launcher's PackLabel). No course length or record: the protocol carries neither before a race.
- **The draw** (CourseChosen): CourseDraw ported (Parts, Landing, Position, Step: three passes ever slower, 2.8 s,
  then 0.9 s); the white ring hops from card to card as the pointer passes their votes, lifting the one it is on;
  then the card drawn comes up to the middle, larger, and the rest drop and darken. Random drawn turns over to the
  course it drew. The title then names it.
- **Machine choice** (ChoiceOpen): a hand of the machines the race takes, the one it stands on lifted out in the
  middle (the Garage's first, as the server allows it; GARAGE on its card). A machine's card: the machine select's
  three letters (BODY BOOST GRIP, garage_stats_of), its name, pilot and weight. L R or Left Right (or a click on a
  neighbour) pass the hand along (it goes round with six machines or more); A or START is Ready (MachineChoice;
  READY in gold on the card sent); once ready every pick is sent at once; 3 s before the end the machine shown is
  sent if nothing was (the launcher's buzzer). Y is the Garage (its machine is sent on the way back).
- **READY and CPU RACERS** while the lobby gathers: two small cards at the foot on the right (CPU RACERS only while
  the lobby votes on CPUs), each with its count (the start votes of the minimum; the launcher's "n of m"); a card
  played (yes) is white with black words. Right from the roster gives them the focus, Right Left between them, Left
  from the first back to the roster; A or a click plays one; START is READY anywhere in the lobby.
- **Memory** (the owner's crash, 2026-11-15, c737d964: a course switch's cut behind the vote, then the Garage's swap
  of the raced build: `sim: memory fault (a write) at host 0x11000; pc fn_1_1304C+0x6F4` under fn_1_12FD4, fn_1_12A4B0,
  fn_1_45730, fn_1_12A350, fn_1_818BC, the car load the swap runs on our heap). The first cards read each venue's
  whole file (150 KiB) into the presentation heap and kept all fourteen: 2.1 MiB, the heap down to 366 KiB, and the
  game's loader wrote through an allocation that failed. Now (the owner's rule: our art in our own memory) the file is
  read into the host, decoded, halved and coded again as CMPR (menu_titleart.c venue_copy: 320 x 196, 32 KB) into a
  menu_gx image of ours (`menu_gx_image_copy`, the new owned copy of already tiled texels), given back when the vote
  leaves the screen (`title_art_venues_release`). The title's art goes the same way (files read into the host, its four
  pictures copied). The swap starts a car load only with 1 MiB free in our heap (menu_garage.c SWAP_ROOM; else "not
  now", the build from the next race's set-up). With the Garage's areas (native/inst-obj-s1) the copies are menu_gx's,
  not the heap's: nothing of ours is left in what the areas divide.
- **The course behind the lobby** stays while the player is on the lobby's page (app_step.c: no next course at the
  demo's frames' end, no hand-back). It moves to the lobby's course (app_menu.c `lobby_course`): the course the vote
  drew once the draw shown has landed on it (`menu_online_drawn_course`, CourseChosen + CourseDraw's 2.8 s run; Random
  once named), else the machine choice's, else the lobby's race's. `app_demo_switch_course` (app_step.c) asks the
  switch at once, by the seamless one (a background race loads it, the cut under the switch's blend; the game's own
  hand-back only when no background race can be made), its cut not held by the lobby; the demo after a race of the
  lobby starts on it (app_direct.c). Out of the lobby (no lobby joined) the demo draws its courses again.
- **The held TV camera: GONE (render1-vk127, 2026-11-28).** The lobby's page showed the menu's race from a course's trackside TV
  camera (owner 2026-11-15). It did not frame the scene load's anchor, so the lobby's course switch was a plain cut and its
  way in and out a 0.6 s cross-fade. The owner, 2026-11-28: the wait in a lobby IS the menu's race (drivable, X / Start), and
  every change of world is the scene load: the lobby's page is over the menu's own camera, and its course switch is the
  world change (app/app_sceneload.h app_world_change). menu_tvcam.c went with it. The notes that were here are in git
  (menu/README.md before render1-vk127).

- **Title** top left, ending before Now playing (x 354): QUICK PLAY small, LOBBY n big (n blank before the status lists
  the lobby). A custom lobby: HOST and the host's name small, its name big with its lock.
- **The column** (x 36..570, y 174..1044): the race's course (venue big, then course, laps, the stat pack; members of
  the room n/m); the status plate; LAP n/m or FINAL LAP with the leader's name and time (live data) and a part a lap
  (the leader's laps done white: no share of a lap is sent); the rows READY (the next race's start vote; n of m while
  gathering), CPU RACERS (the CPU vote, in any stage, n of m), RULES (a custom lobby: its rules_summary; a Quick
  Play lobby: Quick Play's own rule lines, menu_online_view.qp_line, less what the column already says: Stats and Laps
  are on the course's line, the mode is the title's QUICK PLAY; so the field's essentials, "Racers 6 · CPU racers
  Always", and any rule that deviates (none: Quick Play's own have nothing moved); blank while none are known, a server
  from before. The fit rule: smaller to ML_EM(24), then cut with "...") and, for a custom lobby's host while it gathers, EDIT RULES and START RACE (START RACE on the screen's
  one green plate). A on a row: toggle, open, the editor, the start. Then the roster: NEXT RACE n and RACING n (n
  knocked out at its right), a row each with place, the player's avatar (a server that shows avatars, menu_online_view.avatars: drawn only when
  MO_AVATAR_SHOWN; none, on its way or hidden draw nothing, no square; a server from before: the machine's emblem as
  known), an empty flag slot, name (the
  player's gold bar under it), HOST, WATCHING (the followed racer's row raised), a team chip (a custom lobby with
  teams: A or a click changes it), KICK on the focused member a host may remove (X or a click), ping (amber from 150).
- **The status plate.** Racing: green, NEXT RACE, "after this race", and the figure the link works out
  (next_ms, next_kind) when there is one: "about" (the race's expected end, then the vote, the draw and the machine
  choice) or "at most" (the server's clocks) small before the big m:ss; none sent: the words alone, no number. Gathering
  without a countdown takes the same figure when one is sent. Race left: green,
  RACE LEFT / REJOIN (START or a click). Gathering, countdown: green unless the host's START RACE has it, YOU RACE
  NEXT and the real start time (starts_in_ms; blank while none). Vote: raised, COURSE VOTE, its clock, "you race in"
  the start time when sent, else n of m voted. Machine choice: raised, MACHINES and its clock. The page's clocks read
  m:ss as the stills (0:09). READY's value: n of m while gathering, else "you join the start" when ticked.
- **Scrolling.** The roster (and RULES' panel) is a mui_scroll list with the shared scroll bar (section "Scroll bars",
  native/scrollbars, merged in): pad focus kept in view, the wheel over it, a drag of the list, the bar's drag and
  paging (mui_scroll_draw_bar; mui_scroll_update takes its asks); never a "+ n more" line. Both lists' bar calls are
  in one function, ml_scroll_bar.
- **RULES** opens the lobby's rules (menu_online_rule MO_RULES_LOBBY) as label and value lines in a panel on the race's
  side (x from 606, stopping 27 before the chat's corner; y 133..955), scrolling; A on the row again or B shuts it.
- **The vote's cards** (render1-vk125, 2026-11-28; the owner's mock-up B, fzgx-docs agent_docs/online-flow/vote-cards-mock-b.png
  and vote-cards.md: "Your lobby vote mockup looks good. Do it.", no laps on the cards, the spicy cards' flags, "the
  track name MUST be on the card itself", no square box): up to twelve cards (MO_OPTIONS 12: Quick Play's eleven and
  Random) in two rows of six over the race's side, x 606 to W-36, from y ML_NP_Y1 + 28 (under Now playing, room for a
  top row's flag). A card is always a sixth of the grid: a hand of six or fewer is one row; seven to twelve are two
  rows, the first the longer (7: 4 and 3; 11: 6 and 5), sitting from the left; Random, the server's last option, ends
  it. A card: its course's TILE (108 high), the course pick's own (menu_coursepick.h `cpk_tile_draw`, the one drawing
  of a course wherever one is chosen: the leaning frame with the course's track in 3D from menu_trackmap.c; Random a
  "?" on the frame's well, kept until the draw lands on it), and under it, outside any box, the course's name in the
  display face (ML_EM(32), made smaller only when it would not fit its column: ml_fit) and one small line, its venue
  (Random: RANDOM and its card's track words). The card looked at: its tile's ring bright and its name on the green
  leaning plate in dark letters (the course pick's and the main menu's highlight), eased in and out over 120 ms. The
  votes: a leaning green tick (8 x 18) a vote along the tile's foot, the player's own white and first; more than fit
  (62% of the tile's width): the ticks and the count. A spicy card (VoteCard.badge: not the lobby's normal mode) has its
  mode's flag (the badge's word on a leaning ML_WARN chip: the mode files give no colours) on its tile's top edge.
  Behind the grid no panel: a soft dark fade (0x6C inside, to nothing over 72 past its edge). Left / right move in reading
  order (a row's end goes on to the next row), up / down go to the other row's card nearest the column (past the
  grid's edge the column's rows take them), A votes; the pointer's hover focuses, a click votes. (The old page and its
  switch MENU_LOBBY_OLD were deleted 2026-11-29, render1-vk140.)
- **The line under the grid** (the owner, 2026-11-28, on vote-details-line-mock.png: "It shouldn't show who's voting,
  just ticks"): one slim leaning strip (36 high) for the card looked at, the green mark at its left; no headings. A
  plain card: its laps ("4 LAPS", VoteCard laps) and the player's best on the course ("YOUR BEST 1'42\"310"): the
  player's own fastest stored ghost of the course (the ghost store, menu_timeattack.h menu_timeattack_ghosts: what
  TIME ATTACK's GHOST calls Best; the save's record table, menu_progress.c progress_course_time, holds the game's
  made-up records on a new save: 6'32"000 on Meteor Stream). It knows no stats pack and no mode, so it is the plain
  course's best, and a spicy card shows none; nothing when the player has none. A spicy card: its flag again, its mode's one sentence (VoteCard.about, the mode file's),
  its laps when it has a lap count. Random: what it draws from (its card's track words, "Any venue"; its
  about is the lobby mode's sentence). Never who voted (the column's
  voted / voters pips stay). The sentence gives way first (cut with three dots, ml_fit_cut), the laps and the best
  never. It follows the focus with the 120 ms ease and is gone during the draw. The old panel's other facts (STATS,
  RACERS, CPU RACERS, the deviating rules, CHANCE, VOTES) are no longer shown; the data stays on mo_option (mode,
  laps, about, rules, line[], quick_play: net_lobby.cpp PutOption from the VoteCard and rules::Lines) and the view.
- **The draw** (the owner's rule of 2026-10-14: "the roll happens on the cards, the winner widens, no separate
  strip"): once CourseChosen comes, the highlight hops along the cards as the draw's pointer runs and slows
  (menu_online.c draw_step over DRAW_RUN 2.8 s: mo_vote_draw_lit), lands on the drawn card, whose tile and name then
  grow 12% while the others fade (to 38%) over 320 ms (draw_landed: mo_vote_draw_landed); a Random card shows its
  course then. The hold (0.9 s) and the menu's course switch go on as before.
- **The clock's jump** (the service's `--vote-all-voted-seconds`, default 5): when every racer has voted the server
  sends the vote's CourseVote again with the time left; net/lobby_session.cpp keeps the player's vote and the counts
  for a CourseVote of the vote shown and moves the clock (menu_online.c logs "its end came nearer").
- **Proof of the cards** (render1-vk125, 2026-11-28, hidden, muted, Windows, a local server of the service's
  feat/course-vote-30s with Quick Play's rotation; the harness render1-vk125-out/proof/test_vote.py, runs n3a, n4a-n4d,
  the course pick test_pick.py run n2p): every card with its track from the vote's first frame (every course's track read
  ahead by then), the vote with no votes, a spicy card focused (OVERDRIVE, DEATH RACE, CROWN: the flag and the mode's
  sentence, no laps for a mode without a lap count), Random focused ("Any venue"), seven racers' ticks on several
  cards with the player's own white, the draw's run on the cards and the winner grown with the others faded, over Sand
  Ocean, Green Plant and Outer Space, at 2560x1440 and in a 1280x720 window (HIGH-STAKES JUMPS and the longest
  sentence fit), with HDR on. The clock's jump: the server's "every racer has voted (7): the vote ends in 5000 ms (it
  had 20772 ms left)" and the game's "its end came nearer: 4987 ms left (it had 20784)". Counts: FAILURE 0, the list
  rows' no kit 0, the lists' kits no room 0, made after the lift 0. Not seen: YOUR BEST (a test's ghost store is
  empty), a count past what fits (more than 9 votes on one card).
- **The scene load's places** (another team's work; no transition here): `menu_lobby_race_enter()` (menu_lobby.c,
  called from app_direct.c online_ask when the lobby's race is asked) and `menu_lobby_race_back()` (called from
  menu.c menu_show_lobby, back from the race to the page). Each only logs today.
- **Proof** (2026-11-19, hidden, muted, Windows, local packver server with bots, runs c1-c4, cu1-cu2 in the scratchpad
  harness lf/bin/run-lr.sh): gathering with nine members (the roster scrolled by the pad, the wheel, the bar's drag),
  RULES (a Quick Play lobby's panel is empty: no rules rows are sent for it), the vote (focus, the player's vote on the
  green plate, the odds), the draw (the cut), back in the lobby after a race, a custom lobby's host (HOST, EDIT RULES,
  START RACE on the plate, its rules wrapped and scrolling, its vote's cards with their mode and laps). Not seen: a
  countdown (starts_in_ms never came from this server: the start went straight to the vote), a spicy card (none in
  this server's Quick Play folder), the page while a race runs (a joiner watches in the spectator's view: the page shows
  over a running race only for a racer who left it, REJOIN).
- **Over a watched race** (2026-11-19): while the game's spectator watches the lobby's race (a joiner, a racer out
  or finished who stays: `mrb_live`, app_replays.c's live watch) the menu is off; menu.c's race overlay draws the page's
  title and column over it (ml_watch_draw), D2 too while a vote shows (its tiles' wells alone, no tracks: the
  tracks' drawer is the menu's own). The plate says NEXT RACE, "after this race"; the roster is in live places, the
  spectator's followed racer raised (WATCHING). The replay bar's order list and its hints are not drawn while the
  column shows (mrb_column 1; the drawing's switch only); its racer card moves beside the column (x 626, y 982) on its own black band as the hint row's, clear above that row (its band y 1016..1076), under the vote's panel (to 955), and ending before the chat's corner (ML_CHAT_X0 - 24, so the chat and our map are never under it from 16:9 up): a long name makes the machine and speed smaller (to 18/26), then leaves them out. While the column shows, nothing of the game's race HUD is drawn under it: gfx's HUD switch (gfx_set_hud_hidden, the menu demo's; menu_lobby.c hud_switch) leaves the race HUD fn_1_C7224 out of the late frame and turns the colour writes off in the face board, the viewport banners, the HUD's message layer and the font queue, each still run whole (no word a step reads is written); Full view and the watch's end put it back, and menu.c keeps our course map and Now playing with it (`hud_ours`). The game's place icons over the machines (1ST, 2ND: fn_1_12999C, an accessory of the world's pass, not the HUD) stay part of the picture; the column's panel is opaque (ML_WELL, over the race and on the page alike since 2026-11-20: at 0xEC a bright course showed through it on the page), so the icon of a machine under it no longer shows through. Pad:
  up / down the rows and the roster, A on a racer follows them (the spectator's own follow: mrb_ask_follow, through
  app_core_replay_click), L R the racer before / after, X Full view (the column hidden, the spectator's whole HUD back,
  its X hint saying Lobby) and back. Those buttons and B are the column's (B in Full view too): app_replays.c hands ml_watch_taken to
  app_core_watch_take, and the spectator's controls (port/core spectator_frame.cpp, Host::SpectatorClicks' `taken`)
  see them up; the game's own pad words are not touched. Left / right, Z and the C-stick stay the spectator's (left /
  right also move along the vote's cards while it shows). Tab is the race's chat (ms_race_*, its own zone). B held (in
  the column and in Full view; the hint row's Leave, in Full view the spectator's row's) leaves the lobby: menu_online.c's
  one hold (mo_leave_hold, 0.6 s, the page's too) fills the Leave hint's accent plate from the left, its word black past
  half (mo_hint_row; the page C's Leave hint fills the same way now, it had no drawing of its hold); filled, the watched
  race hands back as LEAVE RACE hands a race back (app_replays_quit gives ml_watch_leaving to app_step.c's hand-back; the
  core's OnlineOver tells the lobby RaceOver, not kept for a rejoin: a watcher is no racer), and menu_show_lobby takes
  it (ml_watch_leave_take): the page's first update leaves as the page's own hold does (mo_lobby_leave: LEAVE, Quick
  Play on its row, a custom lobby's browser). On the keyboard B is Esc or Backspace, which open the race's pause menu
  (app_pause.c app_live_frame): over the watch a tap opens it at its release (the hold under half), a hold leaves. Not here: Y Garage while watching (the Garage edits the followed seat's
  build in the race world shown, so it needs the watched race put down first: the scene load's work), the pointer over
  the column.
  The watch's end: once the lobby leaves "racing" (net_lobby.cpp WatchFrame: the server keeps the race's view through
  the next vote, so a new match was not waited for) the watching game is stopped and hands back to the page by itself
  (app_lobby_race_stop 2); a racer done with the race and on its results is handed back the same way once the lobby's
  next vote opens. The column's Full view ends with the watch: the page comes back whole. Proof (run w3, w5): the
  column over the watched race, Full view and back, L R stepping the followed racer, the hand-back to the page at the
  lobby's move (frame 4292, no press). Not seen: a vote or draw over a race's tail (the local bots' lobby gathered
  after the watch instead of voting).
- **Data added** (menu_online.h, marked blocks at the structs' ends; net_lobby.cpp fills them): mo_option.mode (the
  card's mode), leader_name / leader_ms (live place 1 and its totalMs), cpu_any / cpu_votes_now / cpu_needed_now (the
  CPU vote outside the gathering: the lobby's cpuFillVotes and its members' half and one).

## The camera shown is the game's camera (native/lobbycam, 2026-11-15)

**The rule** (owner 2026-11-15, after the held TV camera drew Aeropolis as white sky): the camera a view is drawn
from is always the game's own camera. Whatever a feature shows (the menu's pages, the title's flights, the course
switch's circling, the Garage's page, the lobby's held TV camera, and later spectating and replays), its camera is
written into the game's camera record before the game culls, picks its levels of detail, aims its billboards and
flares, places its 3D sound and computes its fog, and is written in again after a rollback or restore. No feature
overrides only the view at draw time. A new camera feature goes through this one path.

- **The path** (menu.c `menu_step_camera`, `menu_game_camera_apply`/`_restore`; app_step.c presentation_task): in the
  step, the app calls `menu_game_camera_restore` before each of the game's own camera tasks (fn_1_90E0 the chase
  camera, fn_1_EE44 the TV cameras) and `menu_game_camera_apply` after it. Restore puts back the record as the
  game's task left it (the game's camera advances from its own state, never from ours); apply writes the camera
  asked for into the record (the view at both of its places, the eye, the field; a chase record also its target, up
  and outside kind 2). From then until the next camera task the record is the camera shown: CameraExec, StageCalc,
  the draw manager, every view and the sound read it. A record that is no longer what was put in (a rollback, a
  rewind) is the game's own and is left alone; the next apply writes the camera in again.
- **What asks**: `menu_step_camera` gives the held TV camera (`tv_amount`) or the menu's own camera from the step's
  pose (`menu_view_at`, the same view menu_view draws). The title view and driving show the game's own camera and ask
  nothing. `MENU_GAME_CAMERA_OFF=1` (tests) turns the path off: the drawn view alone, as before.
- **A landing hands the record back in its own step** (native/btwdrive, 2026-11-16; the owner pressing X: "a single
  frame snap"). The page turns to a game page (the title, driving) at the frame's tick, before its step; that step
  asks nothing (`menu_step_camera`: `!tr_on && game_page`), so its culling, levels of detail and sound are the game's
  camera's and the landing's true picture is drawn from the game's own record. Before, that step still put in the
  menu's last camera (at the flight's end the game's camera of the step BEFORE, outside kind 2) and menu_view's
  game-page branch writes nothing: the landing's true picture and its three pictures between showed the machine a
  step further off (4.5 units at 990 km/h, with the chase camera 8.4 behind it), then the next frame was right.
  menu_view's game-page branch also calls `menu_game_camera_restore` first, so a landing in a frame without a step
  of its own cannot draw a camera of ours. Found with `MENU_DEBUG=3` (the record's eye in memory against the game's)
  and true pictures by copy (`wincheck.sh --shots A-B`): the fault was in the true frame, not a picture between.
- **A flight's step camera is built on this step's game camera** (native/btwdrive): `menu_game_camera_apply` reads
  the game's camera the task has just left (`menu_game_camera_next`) before it asks `menu_step_camera`. Before, the
  flight's share of the game's camera was the last draw's, a step old: the record a flight's step culled and placed
  its sound from lay up to a step from the camera its true picture then drew (lockstep, X then START: 2.7 units on
  average and 4.6 at most over the flight out, 1.3 and 1.5 over the flight in; now 0.005 and 0.008, the log's
  rounding). `MENU_DEBUG=3` prints the record's eye in memory at each view; scratchpad btwdrive/stepcam.py compares
  it with the eye drawn (the next `hfrpic T` row).
- **What hid the landing's fault, and what shows it now** (native/btwdrive). `game_record` gives the kept copy of the
  game's camera whenever the record holds ours, so `M.game`, the picture log's T rows (`M.dv_view`) and the view the
  core's tick takes (`menu_game_camera_own`) all said "the game's own" while the record in memory, which the game
  drew, held the menu's a step old. A game page's draw now takes a camera of ours out before anything reads the
  record (menu_view; `menu_game_camera_restore` returns 1 when it did), so those reads are of the memory the frame
  draws, and two lines say it if it ever happens again: "menu: view: the game's own camera is drawn, and this
  frame's step had left a camera of ours in its record" and "menu: tick: the game's own view was drawn with a
  camera of ours in its record". Both must stay unsaid. `MENU_DEBUG=3` also prints the eye of the record's view in
  memory and the chase record's kind. Aurora's redraw check (since removed) saw such a frame when it checked it (a paced run checking
  every frame: 269 of 383 draws "moved otherwise" at the landing's copy, each with a real move of
  0.0 px); the default one frame in 8 did not land on it in the owner's run.
- **The game's own camera is still read where it is wanted**: the title's flights leave from and land on the game's
  camera, and the pictures between follow it. `game_camera_read` reads the copy the game's camera task left
  (`game_record`), not the camera put in its place; without that the flights would aim at their own last picture.
- **Draw groups** (app-sites.tsv, fn_1_9CC6C after fn_1_9C724, `menu_view_groups`): a course's scenery and its track's
  pieces are drawn by groups (each placed object's +4 against the mask .data 0x2A7E0 +0x50, fn_1_9BBE4). fn_1_9C724
  makes the mask from the followed machine's place, not from the camera: the course's volumes the machine is in
  (fn_1_1FC98: the high bits, alike over most of a course) and the group of the track node it is on (its progress
  +0xB8 into the course header's nodes, .bss 0x3BE0 +8/+0xC; the node's segment +0x38: the low bits, which change
  along the course). This was Aeropolis's white sky: from a camera held far from the machine the track and towers of
  the camera's own place were in no group drawn, so the picture was the sky's colour with the dash plates and
  machines floating in it. It was not fog: the track left was sharp, and the dash plates, drawn outside the groups,
  had no track under them. `menu_view_groups` adds the groups of the camera shown: the volumes its eye is in, and the
  group of the track node nearest its eye and nearest the track point it serves (the held TV camera's). The node is
  the one whose checkpoint line (start +0x18, end +0x34 of each 0x50-byte checkpoint, as fn_1_16BA0 reads them) passes
  nearest. More is drawn, never less; the mask is the drawing's and is made again before each view.
  `MENU_GROUPS_LOG=1` logs each change, with the check: the node nearest the followed machine against the game's own
  node for it.
- **Sound**: the engines' 3D voices are placed by fn_1_727C -> fn_1_739C (the four machines nearest the camera's
  eye, the record's +0x10, or +0x1C for the TV record) and fn_1_A3D5C (pan from the view matrix 0x801A6D00, which
  fn_1_5948 makes from the record; volume from the distance to the eye, fn_1_681C). fn_1_727C runs at the end of each
  view's fn_1_5948, and on a frame the core skips drawing it runs alone from the record. Both now see the camera
  shown.
- **Exactness**: the camera record is presentation: the step writes it and never reads it back into the race.
- **Checks** (2026-11-15, scratchpad lobbycam2/):
  - **Aeropolis** (Windows, lockstep, `MENU_TVCAM_HOLD=1`, copy 750; aero-all.png): the share of white went from 0.86 to
    0.02 on course 5, from 0.72 to 0.07 on course 21 and from 0.10 to 0.04 on course 31. The towers, the corridor and the
    track are drawn where the sky was. The node lookup was checked against the game's own node for the followed
    machine: 9 = 9, 11 = 11, 24 = 24, 57 for 58 at a node's end.
  - **The pages** (tour script, path off against on, shots every 25 copies): the Garage's pictures are equal, and the
    main page's differ by under 1 of 255. The flights in and out take the same path and land on the game's camera.
    The only differences are the effects aimed at the camera shown (the burner's glow and sparks), and the pieces now
    drawn. The flight in's middle pictures differ as much between two runs of one program (46 of 255) as between off
    and on. Pictures after the course switch differ by the cut's own host timing (copy 678 against 695).
  - **Sound** (Linux, `DEMO_RACE_SOUNDS=0`, music volume 0, held camera on course 21, 100 s WAVs; wav-balance.txt):
    with the path on, the pack's engines come past the camera on lap 2 (60-75 s), rising from -34.5 dBFS to -19 dBFS
    and swinging from the left (-4 dB) to hard right (+13 to +20 dB). Between the passes only the ambient bed is
    heard. With the path off the engines are heard from the chase camera: about 15 dB louder throughout, within
    7 dB of the centre.
  - **Exactness** (Linux, quick play seed 1, `--trace`, path off against on): the held camera on course 21 (2600
    frames, 2482 steps) and the tour (pages, the course switch to Multiplex, the Garage, the flight out: 699 and 1728
    common steps) have equal traces and states on every common step.
  - `MENU_GCAM_LOG=1` logs a record the game changed while the camera shown was in it (left as the game's). In the
    tour that happened twice, at the camera's own mode changes.

## The lobby strip in the Garage (native/lobbystrip, 2026-11-16)

The owner: "When the player goes into the garage from a lobby, there is no information there about how the lobby is
going." While the player is in a lobby, the Garage shows a small strip (`menu_online.c` `mo_draw_strip`, drawn by
menu.c after the stations; flat, fixed to the view, in with the Garage's own share, coming down 16 from above). Its
place since 2026-11-20 (native/quick-b3; the owner: "The quick play gathering window when going to the garage should
be moved to the top of the screen where there's all that empty space"; it had stood at the top right under the
machine's name, y 212, and covered the PAINT card's title): the top band's middle, on the top plates' line (y 24,
menu_told.c TOP), centred, pushed right where it would reach Now playing's box (`mnp_box`: 24 clear of it). Its
tallest form (the course row and the "Garage closes" row, 202 high, to y 226) clears the machine's name, the BODY /
BOOST / GRIP row and the machine list, and ends far left of the top right corner (the FPS counter's): its widest,
620, ends at W/2 + 438 (checked 2026-11-20 at 2560x1440 on the owner's data in a Quick Play lobby: SHOWROOM, the
strip at 1037..1597 px of 2560 at RACE STARTS IN with Garage closes in 0'02).

- **What it says** (the lobby's own words): QUICK PLAY N and its players (members / seats, "3/6"); then what the lobby
  is doing with its clock: Gathering (and "n of m ready" while the start vote is open), Course vote in 0'15 (the
  start countdown), Course vote ends in 0'12, Course chosen, Race starts in 0'25 (the machine choice's end), Racing
  with LAP x/y (the player races the next one); under it the course drawn ("Port Town · Aero Dive · 1 lap") or the
  race's. The look is Social's feed tile: black at 0.85, corners 9, no text under 28/1080.
- **The warning**: from 10 s before the machine choice ends (`STRIP_WARN_MS`) the line is an amber band, RACE STARTS IN
  0'09, and a line says when the Garage closes (Garage closes in 0'04, the countdowns' form). A race that has started shows RACE STARTING.
- **The Garage closes by itself** (menu.c, `mo_strip_close`) 5 s before the machine choice ends (`STRIP_CLOSE_MS`,
  2 s ahead of the buzzer): as START leaves it, the build edited is raced and kept (settings.json "racer", and the saved
  builds when it is a custom or painted one), and the lobby link sends it at once as the machine choice
  (`app_lobby_set_racer`: ChooseMachine with its colours, custom parts and setting). A colour being set in PAINT (moved
  but not taken with A) is kept as A keeps it: what the stand shows is what races. Previews of other machines or parts
  are only previews and end. The lobby's hand then stands on the machine sent (`mo_racer_changed`). Y does not open
  the Garage from the lobby in those last seconds. When every racer has chosen the server starts the race at once, so
  the race may come sooner; a race that starts while the player is in the Garage closes it at once, and the build is
  kept for the next race (`garage_keep_edit`: not swapped into the demo, which is handing back).
- **Before** (checked on a local server, base2): the race started under the Garage with no warning, and with the
  machine the player had before the Garage (the buzzer sent the choice's start), not the one picked in the Garage.
- Log lines: `menu online: lobby strip: ...` (its words, when they change), `menu: the lobby's race is near: the Garage
  closes by itself`, `garage: closed by itself: the colour being set is kept`.
- **Checks** (2026-11-16, scratchpad lobbystrip/: bin/lan.sh, a local server, 2 AI bots, a Windows native, paced, hidden,
  muted): every phase shot at 16:9 and 4:3 (shots/send/). t3: the Garage from frame 1000, Blue Falcon picked, PAINT's
  ring moved and not taken; the Garage closed by itself at 0'05, the race's seat (its replay's match start) machine 6
  with paint 220,198,33, the same as settings.json "racer"; the race started at once (every racer had chosen). A Linux
  demo (seed 1, 2000 frames, a made-up lobby: MENU_SOCIAL_TEST, the Garage visited and left with START): trace.csv and its
  .states byte-equal to the program before (1882 steps). The strip is drawing only.
- Tests need `--data DIR`: without the player's settings the Garage's build never reaches the lobby link (its racer is
  read from settings.json), as before.

## Custom lobbies (native/customlobbies, 2026-11-17)

The launcher 0.6.5's Custom lobbies (CustomLobbiesView, CustomLobbiesViewModel, LobbyView's custom bar and host
panels) on the native menu. The link's side (part A) is net/net_lobby.cpp and `menu_online.h` (the view's custom
fields, `menu_online_custom_lobby` for the browser's rows, `menu_online_rule` for the editor's and All rules' rows,
`MO_ACT_BROWSE` .. `MO_ACT_NEXT_TEAM`; net/README.md "Custom lobbies"). Every lobby word, rule, summary and refusal is
the link's; the screens draw them and pass the player's acts on. The rows are copied by the link when the view is
taken, so after an act the page takes the view again at once (`mo_refresh`, menu_online.c).

**Pages.** `PAGE_CUSTOM` (menu.c, after `PAGE_REPLAYS`), a flat page of [menu_custom.c](menu_custom.c) (`mcl_*`) over
the demo race, as Practice's: Direction D's Well panels (corners 14), the focused row a Raised slab with a
green tick, the one primary a green leaning plate. Online's CUSTOM LOBBIES row is live: its line is the view's
`custom_line` ("N lobbies"), dimmed only when there is no server; A on it opens the browser (no server: nothing).

- **The browser** (anchor CUSTOM LOBBIES): CREATE (the one primary) above the list at the right; the heads LOBBY /
  HOST / PLAYERS / NOW; each lobby two lines: the lock where it has a password, its name, the host, players/capacity,
  its stage (the accent while racing), under it the rules that differ from Quick Play's. The list is asked for
  (MO_ACT_BROWSE on) only while the page shows (`mcl_frame`, each frame from menu.c) and off when it goes. Empty: "No
  server", the link's `custom_status`, or "No lobbies yet" (the launcher's words). The link's `custom_notice` (a join
  refused) shows under the list in the warning tone. A on a row joins (MO_ACT_CUSTOM_JOIN "ID"); a locked row opens
  a panel under the list first (the lock and the lobby's name, the password field, JOIN, Cancel; JOIN sends "ID PW").
  While `custom_awaiting` no second join is sent. In Quick Play the list is replaced by one row "In Quick Play" and
  the button "Leave Quick Play" (MO_ACT_LEAVE). B goes back to Online.
- **The create face** (anchor NEW LOBBY, MO_ACT_EDITOR_NEW): three panels from the rows' `panel`: 0 the modes (the
  mode under the cursor is the one chosen, its about line under it), 1 the name, the password and the mode's settings
  with CREATE at their foot and the summary beside it, 2 the lobby's own settings. Group headings in the faint caps;
  every row is a setting row (menu_setrow.h: CHOICE / STEPPER / SWITCH / RANGE / TEXT from the row's kind), its acts
  MO_ACT_RULE_STEP / RULE_SET / RULE_TEXT, the rows read again after each act (another mode brings other rows). A fixed
  course shows its course name as an item under the Course row; A there opens the course cards (menu_coursepick.h
  `cpk_grid_*`, MO_ACT_RULE_PICKER) in the rules' place, "CHOOSE THE COURSE" and Done; A on a card is
  MO_ACT_RULE_COURSE. CREATE is MO_ACT_CREATE; the link's editor notice (a refusal) shows under the panels. Once the
  view says `in_lobby` and `custom`, menu.c opens the lobby's page.
- **The lobby's page** (menu_online.c, a custom lobby): the title group is the lobby's name with its lock, HOST and
  the host's name, the rules summary (up to 3 lines) and the lobby notice. The gathering cards beside READY and CPU
  RACERS gain ALL RULES (All rules in the roster's place, two columns, a changed value in the accent; again: the
  roster) and, for the host while `host_can_edit`, EDIT RULES and START RACE (the green card; MO_ACT_START_RACE).
  Roster rows: the HOST mark on the host's row, the team word (a button where `team_changes`: A on the row or a click,
  MO_ACT_NEXT_TEAM), and for the host on a member's row "Kick" (X on the focused row, the actions row then reads X
  KICK, or a click; MO_ACT_KICK). Leaving (B, the leave card) goes back to the browser, not to Online; so does being
  kicked or the lobby closing (menu.c: `s_lobby_custom` and the view out of the lobby, not awaiting).
- **Edit rules** (MO_ACT_EDITOR_EDIT): the same editor flat over the lobby's page (the picture darkened, as the machine
  sheet), the same three panels as the create face, "SAVE RULES" (MO_ACT_SAVE) and Cancel (MO_ACT_EDITOR_CANCEL). While it
  shows menu.c gives it the buttons (`mcl_edit_update`) and the pointer.
- **The left panel, both faces** (native/presets-own-mode-ui, 2026-11-20): the PRESET row at its head (section
  "Presets"), then the mode picker's list (menu_modepick.h, filtered by `ed_allow`: BUILT-IN the program's built-ins
  whose names the link's mode row offers, YOURS the player's files; never the race with no mode),
  in place of the link's mode names drawn by hand. The link's MO_ROW_MODE row is no row of panel 1 on either face. The
  mode's own settings group in panel 1 has the mode's name as its heading on both faces and the mode's about line
  (`editor_about`) under it. Panels are opaque.
- **A host's own mode** (the launcher 0.6.5's From file..., ported; its words are the link's): moving the list's cursor
  chooses, as on Practice. A BUILT-IN mode is sent at once (MO_ACT_RULE_SET with its place among the row's names); one
  of YOURS once the cursor rests on it 0.15 s (`ed_mode_pick`, `ed_pend_frame`: a held stick passes over the files
  without the link reading each), or at once on a click, A or CREATE: MO_ACT_RULE_MODE_FILE with the row's path; taken,
  the editor's rows are the file's parameters and panel 1's heading its name. The mode already the editor's is never
  sent again (a file sent again would put its values back to its defaults). The cursor follows the link's choice when
  it moves (`ed_modes_follow`, `ed_on_choice`): `editor_mode_file` (the YOURS row with that file's name), an official
  name, or `editor_mode_served` (the lobby's own mode as the server holds it, on Edit rules: the YOURS row whose hash
  is the editor body's "modeHash", else no row has the cursor, `mmp_unselect`, and panel 1's heading names it). A
  refusal (the view's `editor_mode_note`: "That file is too big for a mode.", "Not a mode: line 5: ...", the server's
  "Mode not taken: ..." after CREATE or SAVE RULES) leaves the link's choice as it was, so the cursor stays on the
  mode refused, and shows on that row (`mmp_note`): the mode's name and under it the link's words in the warn tone,
  wrapped, four lines at most; the notice under the panels leaves out what the row says (a notice that is the note's
  head, "Mode not taken"), and says the note when no row has the cursor. While the cursor stands on a mode not sent
  yet or refused (`ed_blocked`), the editor's mode is still the last good one: CREATE / SAVE RULES are dimmed and do
  nothing (as Practice's START with a file that does not compile), A does not go to the settings.

**Controls.** Browser: Up/Down, A joins or opens CREATE, B Online. Editor: on the modes Up/Down choose the mode, A or
Right its settings; Y the PRESETS sheet (anywhere but a text row being typed and the course cards); on a row
Left/Right change it, A its next value (a range's other end); A on a text row types (the pads' keyboard, the text sent as typed, Esc puts it back);
L/R the panel before or after; START creates (saves); B the modes, B again Back (Edit rules: Cancel). Course cards: A picks, B Done. Pad Z stays Social's, so the lobby's custom
acts are gathering cards, not Z.

**Pointer ids**: the page 0x9000-0x96FF (rows 0x9000.., CREATE 0x9040, Leave Quick Play 0x9041, the password panel
0x9042-0x9044, panels 0x9048, hints 0x9050..; fixed course 0x9110.., CREATE / SAVE
RULES 0x9150, Cancel 0x9151, Done 0x9152, panels 0x9158.., hints 0x9160..; the rows 0x9200 + row * MSR_HITS + part;
the course cards 0x9600..), the lobby's roster buttons 0x9700-0x973F (Kick 0x9700 + row, the team 0x9720 + row), the
editor's modes (the mode picker's ids) 0x9B00-0x9BFF (until 2026-11-20 0x9100 + a mode).

**Log lines** ("menu custom: ..."): the browser's list each time it changes, the editor's rows when it opens, each row
changed with the summary after it, the course cards and the course picked, CREATE, a join and its password ask, the
lobby's page taken; menu_online.c's "menu online: custom lobby: START RACE / All rules / Edit rules", kick, team.

**Checked** (2026-11-17, Windows RTX, `wincheck.sh --paced --frames 8900`, hidden and muted, a local server with
`--quick-play` and a second (Linux) program that made the locked lobby "RIVAL's den"; the menu script by pad keys):
the browser listed RIVAL's den; CREATE; Laps 1 (a mode setting), CPU racers Always, Racers 28 (a lobby setting), the
fixed course Mute City: Serial Gaps from the cards; CREATE gave the lobby "SEAM's lobby" (host SEAM); START RACE;
match m5, 28 seats (27 CPUs) over the relay, the player finished 6th of 28; race over, the lobby forming again, the
lobby's page. The run's shot of the lobby's page showed the name cut ("SEAM'": the display face has capitals only)
and GATHERING running off the picture; both fixed after it (64e3f06d), not shot again.

**Left out.** A host's own stats file (Choose file, a .fzstats): the native program has no file picker (net/README.md
"Custom lobbies"). A host's own mode file is chosen among YOURS (the Modes folder), not by a file picker: a file
elsewhere is put there (or opened with the program, which copies it there). Empty seats (the launcher's "CPU" seats per `cpu_fill`): the Trackside roster
has no seat grid. No helper text of our own: every line is the link's or the launcher's label.

## The Quick Play page (native/lobby-qp, 2026-11-19; layout B3, native/quick-b3, 2026-11-20)

The owner chose layout B2-a (qp-mockups `out/R-B2a-table-wide.png`) on 2026-11-19, then B3 on 2026-11-20 (qp-mockups
`out/R-B3-quick-play.png`, from `tools/r_b3.py`: its numbers are the spec; its px at 1440 lines are 1080ths x 3/4
here): OTHER LOBBIES narrower, the hero card wider with a 16:9 picture, its facts beside it, and a real RACERS list.
No "+ 1 more" anywhere: a list with more than fits scrolls, with a bar that can be dragged. A flat page
(`menu_quick.c`) as Custom lobbies' is, over the race (the rows before it, menu.c's 3D rows, the hero test placement
`hero_overlay` and the switch `MENU_QUICK_OLD`, were deleted 2026-11-29, render1-vk140).

- **The places** (1080ths): OTHER LOBBIES is anchored at the frame's right (x1 = W - 36), 900 wide (B3's 1200 px at
  2560); the hero card from x 72 to 30 before it, at most 954 (B3's 1176 px at 16:9), y 196.5..975. Its picture at
  (90, 214.5) is 16:9, as wide as leaves the facts' column (21 + 237) its room, at most 588 x 330.75 (B3's 784 x 441
  at 2560); a narrower frame makes the picture smaller, never the facts' column. Everything under the picture stands
  relative to its foot.
- **The hero card**: the lobby ANY LOBBY named (`any_lobby`: the fullest joinable lobby with room, gathering or racing;
  none: the card says A NEW LOBBY and A asks the queue, as ANY LOBBY did). The picture: the live lobby view
  (`menu_hero_frame` at the picture's box in EFB pixels, app/README-views.md) once ready, a cut; the course's still
  before that, with the preview refused, the relay silent, or no race; the well with no course. LIVE and the red dot
  only while the live picture shows; "Lobby n". Over the picture's foot (darkened): the race's progress as its mode
  declares it (below, "The progress slot") with its bar, "Leader NAME" at the right where known, or what the lobby does
  (RACING with no live data yet, COURSE VOTE, MACHINES, WAITING). Beside the picture the facts, label over value, each
  only where known, a value wrapped at its " · " then at words, none past the picture's foot: MODE (the race's mode and
  laps, "Quick Play · 4 laps"), STATS (its stat pack), RELAY ("US East · 43 ms"), RULES (below). Under the picture
  SOONEST RACE FOR YOU or ANY LOBBY, the venue, the course, a hair line, RACERS (below), and JOIN (the one green plate;
  a white plate under it with the focus) with YOU RACE IN at its right. A on the card joins its lobby the way ANY LOBBY
  or its row did. Its lobby: SOONEST RACE FOR YOU, the joinable lobby with room whose YOU RACE IN is least, where any
  has a number; else ANY LOBBY's. The VOTE fact of B2-a is gone (B3 has none): the vote's clock is the big line's
  while no course is known, and the table's COURSE VOTE.
- **RACERS** (the hero, under the hair line): "RACERS" and n/seats at the left, then every racer of the lobby as a
  name, flowing left to right over lines 43.5 apart: the status's players (`mo_lobby.racer[]`, LobbyView.players) with
  their avatar's emblem in front (36, B3's 48 px at 1440) where its picture is here (SHOWN and its image made by
  `mo_emblem_image`; none, hidden or on its way: no emblem, no room), then the race's CPUs (RaceView.cpuMachines), each
  by its machine's pilot (`garage_pilot_name`) with a faint CPU after it. The player (`mo_racer.me`: their tag and
  name) under a gold line (ML_GOLD). Three lines in view; more scroll (the wheel over the list, `mui_scroll`, and the
  shared scroll bar at its right), back to the top when the card names another lobby; never "+ n more". RACERS n/seats
  counts the members only, as before (CPUs are in the list, not in n).
- **The hero with no course yet** (no course in the status's race or forming match): the picture stays the plain well
  (no still, no LIVE) with no word over its foot; the card's big line says what the lobby does, COURSE VOTE, MACHINES
  or WAITING (RACING), and under it only what the status sends: the vote's or the machine choice's time left ("0:09
  left": `vote_ms`, `choose_ms` from FormingMatchView.EndsInMs, net/quick_when.cpp), "Starts at n racers" (the voting
  minimum, below it), else nothing; no VOTE fact (its clock is that line), no "n of m voted" (not in the status).
  MODE, STATS, RELAY only where known. Once the course is known the venue and the still come in as usual. The
  lobby says "starting" through the vote and its draw ("vote's end": no vote clock, so no time under COURSE VOTE); the
  status names no course until the race exists, so the draw's course is not on the card (FormingMatchView has none).
- **OTHER LOBBIES** (right, 900 wide to W-36, from y 196.5; rows 111 high from 259.5, four shown, the panel ends at
  711, above the chat's lines): every other lobby in the server's order. A row: its number on its course's picture (108
  x 60.75), the venue and the course with the mode's badge under them (a spicy mode's: KNOCKOUT, DEATH RACE), RACERS
  n/seats and the dots (ten a row), NOW (the race's progress as its mode declares it, its bar, and under it "n knocked
  out" or "Leader 1'02\"" or "Leader NAME"; or WAITING and "n of 4 racers" / "n racers", COURSE VOTE, MACHINES),
  RACE IN (B3's head; FULL when full; "at most" or "about" over the time; "Starts at 4 racers"), PING. A lobby this
  game cannot join
  is faded (38%) with a warning chip in today's words: "Version 0.6" when it names a line, "Other version" when it
  names none (another build; no number made up). Joinable (net/quick_when.cpp `quick::Joinable`, as the server keeps
  lobbies: Coordinator.KeyOf): a lobby of this game's line; or, for a game that names no line, a lobby of no line whose
  build is this game's (the status's short build, `quick::Brief`). Any other is never the hero card, never SOONEST
  RACE FOR YOU, never previewed (the live view asks only for the hero's), and A on it joins nothing: its row says
  "Can't join from this version" for 2.5 s (the log: `menu: quick play: A on lobby ID, of another version`). A
  preview refused (no_such_lobby, ...) is held by the session, never said: the still stays; a lobby gone leaves the
  table with the next status. More than four rows scroll: the pad's focus
  keeps its row in view, the wheel scrolls (`mui_scroll`), and the shared scroll bar (section "Scroll bars": the
  list's `mui_scroll_draw_bar`, its drag and paging taken by `mui_scroll_update`) is dragged or pressed.
- **The progress slot** (native/quick-b3, 2026-11-20; net/README.md `quick::Progress`): a mode file may declare what
  its race counts down by (piconet-protocol MODE-REFERENCE.md "Progress": `progress laps`, the default;
  `progress time_left PARAM`; `progress players_left`; `progress score_leader`), and the server's status carries the
  figure worked out from the race's live report (`RaceView.progress`), left out where the report cannot give it. The
  page draws what the mode declares: the laps, "LAP n/m" (the hero's last lap FINAL LAP) and the bar by laps; the time
  left, "3:12 LEFT" and a bar of the clock's share run; the players left, "5 LEFT" and a bar of the share out, "3
  knocked out" under it; the score's leader, "23 POINTS" ("1840 M" for metres) and "Leader NAME", no bar. A figure not
  sent, a kind this game does not know, or a server from before: the laps, as before. Of the official modes Knockout
  and Overdrive declare the players left, Death Race and Crown the time left (Crown's holder is not in the live report;
  its points leader is the line under it), the others nothing.
- **YOU RACE IN** (net/quick_when.cpp `quick::When`, from the status's timing facts: piconet-service `StatusTimingTests`,
  the protocol handbook's "The Quick Play page's timing and mode in the status"; aged by the status's age, so it
  counts down between statuses). A lobby counting down to its start (StartsInMs) or on its way to a race (the vote,
  the draw shown, the machine choice: FormingMatchView.EndsInMs): the server's clocks left, "at most" (a vote or a
  choice can end sooner; the games' load after them is not counted: the server says no time for it). A race: the
  leader's laps left at its mean lap so far plus the clocks to the next race, "about", only with live data and the
  leader a lap done. A lobby below its voting minimum: "Starts at n racers", no number. Otherwise nothing. Every
  timer is read defensively (`quick::Known`): a negative or absent one is "not known", never a number, and a sum with
  one not known gives no figure. The straggler wait is in no sum: its rule value -1 ("until the last racer is back",
  sent as stragglerWaitMs -1000, as the test server does) has no upper bound, so a racing lobby has only the "about"
  from live data, or nothing (net/tests/test_quick_when.cpp, in tests/run.sh).
- **The lobby facts** (native/lobby-pages-qp, 2026-11-20; net/README.md "The lobby screens' last facts"):
  - PING (the table) and RELAY's ms (the hero): `mo_lobby.ping_ms`, this game's round trip to the lobby's relay, whole
    ms ("0" on a LAN: a real 0); none measured: blank (PING) or the region alone (RELAY).
  - RULES (the hero, one row 96..732, the house fit rule): Quick Play's rule lines (`menu_online_view.qp_line`, the
    link's `rules::Lines`: the essentials always, every other rule only as its deviation) less the essentials the card
    says elsewhere (Stats in STATS, Mode and Laps in MODE, Racers in RACERS n/m), "Label: value" with " · " between: on
    Quick Play's defaults that is "CPU racers: Vote" alone. Only for a race of Quick Play's own rules: a race with a
    mode's badge, or of another mode than Quick Play's, races a card whose rules the status does not carry: no row.
    Quick Play's rules not said: no row, no label.
  - MODE and STATS of a lobby still gathering (no match forming, no race): Quick Play's own (its Mode and Stats lines)
    until a race says its own.
  - YOU RACE IN: the time ("at most", "about": `when_kind`; "about" now also from the server's race end,
    `RaceView.endsInMs`), "Starts at n racers", and for a race with no figure the words "after this race" (the row's
    "After / this race", the plate's AFTER THIS RACE); FULL as before.
  - The racers' avatars: in B3 the emblems in front of the names in RACERS (above), each only where its picture is
    here: none, hidden (the hide list; Options' "Show other players' emblems" off hides every other's) or on its way:
    the name alone.
  - VOTE: B2-a's fact, gone in B3; with no course yet the vote's clock is the big line's.
  - A word too long for its room shrinks to 0.8 of its size, then is cut with "..." (`text_fit`, every fitted word).
  - The list only while it is the server's now (`live_list`: the link up, `mo_server() == 2`, and the status's last
    ask answered, `status_ok` and not `status_failed`). Else (the server gone, the link connecting, the status
    unanswered) the list kept is the past: no rows, no hero lobby (the card's well and its picture's well only, no
    JOIN; A does nothing, the queue is not asked), and the count line's place says why in the Online page's own words
    (`list_word`: "No server", "Connecting", "No answer"). A server stopped mid-run (2026-11-20, lockstep 1280x720):
    the link closed ("Lost the connection to the server"), the next status ask failed, the page went to "No answer"
    with no rows. Known open: the view's `server` stays 2 after the link closes (net_lobby.cpp View: from the
    session's player id), so the page knows the loss only from the failed status ask (up to one ask, 5 s, later); and
    the Online page's QUICK PLAY line (`mo_online_line`) still counts the list kept after a failed ask.
- **Real data only** (net/lobby-screens-data.md): a place the server sends nothing for stays blank, its layout kept.
  Blank, each drawn only once its fact comes: PING, RULES, the racers' avatars; and against a server from before the
  status's timing and mode facts, YOU RACE IN, "Starts at", the vote's seconds, the badge, MODE's name and STATS. The
  facts the client works out (net_lobby.cpp
  `QuickPageFacts`, the marked block at the end of `mo_lobby`): the leader's name and time and the knocked out from the
  race's live data, the relay region's words. The leader's name: a CPU by its machine's pilot (the seats after the
  players', RaceView.cpuMachines); a player by the name the server gives the race's leader (`RaceView.leader`,
  protocol b8f4e8b: the public status lists no race's players, StatusPage.Public, so nothing else names their seat),
  else by the race's players where a status lists them; from a server without either the player's seat is named by
  nothing (the line falls back to the leader's time or the knocked out). Before 2026-11-20 every leader of the public
  status read "Leader CPU" (the seat past an empty list). And the lobbies and racers past the list's cap of 8
  (`nlobby_all`, `racing_all`) for "n lobbies · m racing".
- **The title**: Online's QUICK PLAY row glides in as the anchor (`quick_rest_anchor`) when the page opens from
  Online; whenever no anchor glides into it (at rest, or a change from a page that is not its parent: the lobby's page
  after leaving a lobby) the page draws QUICK PLAY itself at its count line's alpha, so the two come in together
  (mqp_draw's `title_own`; before, the count line came in alone and the title only at rest).
- **Input**: Up/Down and L/R step through the hero card and the rows; A joins the focused lobby; B back to Online.
  The pointer: hover is the focus, a click is A, the wheel and the bar scroll. Hints: A Join, L R Lobbies, B Back
  (and the chat box's Tab Chat).
- **The hand-over**: A goes on as before (the lobby page, the menu's own change), through one named call,
  `menu_hero_join(lobby)` -> app_views.c `app_hero_handover`: the scene load's hook.
- **The chat's lines at rest**: three at most whenever this page is drawn, arriving, standing or leaving
  (`ms_rest_most(3)` each update from mqp_frame, taken by `ms_update` and held for every picture until the next: at
  high refresh several pictures share an update; a lower cap also holds at once, since a page change runs no
  ms_update: the lobby page's five went across the table while the page came in; the lines past the cap go at once;
  menu_social.c keeps five elsewhere), so they stay under the table at the right (1080ths y 727..966, right edge W-28). Now playing's box
  (x 354..754, y 24..112) is left free.
- **Sizes**: places and boxes are the still's px at 1440 lines x 3/4 (1080ths); a word's size there is an em, and the
  menu's text size is Blender's (ascender to descender, `em_per_size` 0.635 em for every Saira face), so the page's
  text calls convert it once (menu_quick.c `em`, `qtx`, `qtw`; `mqp_title_place` gives the converted size). Taken as
  Blender sizes until 2026-11-20, every word was 0.635 of the still's. Cap heights at 2560x1440 now equal the still's
  (title 65 px, OTHER LOBBIES 30, the hero's course 57).
- **The page's camera** (menu.c `s_pages[PAGE_QUICK]`): behind the followed machine, 15.5 back and 2.6 up, looking
  at a point 3.5 over it, no shift: the machine stands under the table in the free space right of the hero card, about
  the still's size (it moves sideways with the follow). Every other page's camera is in front of the machine, so the
  flight from Online turns half round it. Before 2026-11-20 the camera was in front and the machine stood behind the
  table, showing through its 0.9 well (the owner's red build on Fire Field).
- **The live view's camera**: the spectator's own (sim_rules_spectate.c: a watcher picks the leader 180 frames
  after it is out); no change made for the leader.
- **Pointer ids**: 0x9800-0x981F (the hero card 0x9800, rows 0x9801.., the table 0x9810, the hero's RACERS list 0x9811:
  its wheel scrolls the list, its hover and click are the card's; the bars are the shared bars' 0xF00000..).
- **Try**: D:\FZero\lobby-qp-try1 (two start files: a local server with bots in seven lobbies, and the game).

## The chat box (native/chatbox, 2026-11-19)

(The box below, its column, focus, fold and mark, was replaced on 2026-12-03 by the race's box everywhere: "One box,
Enter for the chat" below. "In races" and "A feed in a slot" still hold, but for the countdown's hold and the race's own
times, now the box's own clock.)

The owner: "I think at this moment, the "Social" menu is overengineered. I'm thinking it should be like how WOW or FF14
have a single chat box that you can change channels. The global shout channel and then the local channel, which would
in this case be the lobby." Of three looks (stills: scratchpad chatbox/out/chatbox-look-{A,B,C}.png) the owner took C,
the tower: "Look C is what I'm most going for." The box replaces Social (its LOBBY cards, CHAT, FRIENDS, RECENT and
the feed) entirely. It ends the 2026-10-14 rule that kept the global and lobby chats apart: one log holds both, each
line marked with its channel.

- **One log** (`menu_online.c`): both channels in the order the lines came (`mo_log_line`: name, player id, channel,
  the link's arrival number; 400 kept). The net's UI lines carry the sender's id and the arrival number
  (net_lobby.cpp `UiLine.id`, `.order`; `mo_chat_line.id`, `.order`). "Hide swear words" takes the log again.
  No protocol or server change.
- **The box** (`menu_social.c`, `menu_social.h`): one black tile per line (corners 9), the channel's colour as a bar
  down its left edge and on the name: Lobby green (#3DFF6A), Global blue (#4DA3FF); the player's own name gold.
  - At rest, in the bottom right corner over the page: the newest five tiles (a page may ask for fewer each frame:
    `ms_rest_most`; Quick Play three), each 10 s then fading over 1.5 s; a
    new one comes in over 0.25 s. Nothing under it moves.
  - Under the pointer or focused: a solid column 560 wide from the foot (976) up to 470 1080ths, about six lines, the
    older ones by the wheel (or the pad's up and down, the chosen line ringed).
  - Typing: a leaning plate names the channel before the line; Tab, a click on the plate, or a line starting with
    /g /global, /l /lobby, /s /say changes it. Not in a lobby: Global only (the channel list shows "Lobby (not in
    one)").
  - Folded: a button at the top folds the box down to a small corner mark (64 square); the mark has a dot (never a
    count) while new lines come. The fold is kept for the session only.
  - The server's refusal reason (and a report's answer) shows over the line for 6 s.
- **A name's menu**: a click or right-click on a name (a pad: X on the chosen line): Reply (@NAME typed on the line's
  channel), Mute (this program's own choice, by player id, never sent; a muted player's lines never show), View (a
  racer of the player's lobby: the lobby's camera on them), Hide emblems, Report (a member of the lobby: the link's
  hide list and report, net/README.md "Emblems: hide, report, the disk cache").
- **Keys**: Tab or a pad's Z (MENU_BTN_SOCIAL; never the keyboard port's Z) focuses the box; Enter types (the pad: A,
  with the pad's on-screen keyboard); Esc or B leaves; Y changes channel. Typing: Enter sends, Tab changes channel, Esc
  leaves. On a page the keyboard's Enter is the page's A, as its hints show it (chat-072: until 0.7.0 Enter opened
  the line on every page the box shows on, so the lobby's "Enter Vote", READY and CPU RACERS never took a keyboard's
  Enter). Hints by glyph: the page's own plus "Chat";
  focused, the box's own (keyboard: Enter Type, Y Channel, Back; pad: A Type, Y Channel, X Player, B Back).
- **One line, never closed by the program** (chat-072; the owner, 2026-11-30: "It should just stay above everything
  all the time"): the box's line and the race's are one (`S.typing`, `S.field`). Only the player closes it: Enter
  (sent, the words go), Esc or B (the words stay for the next open). A page change, a lobby stage, a load, the race's
  start, end and results, the way back: the line stays open with its words and caret. It has the keys only where it
  shows: the box's pages (`S.shown`, `ms_typing`) and the race's zone (`ms_race_typing`); on a page the box does not
  show on (the Garage, Options ...) it gives the keys back and takes them again when it shows. Carried into a race it
  is keyboard only (a line the pad's on-screen keyboard was typing is closed there, its words kept).
- **Drawn last**: the box is drawn at the end of the menu's frame (menu.c, `ms_draw_top`, after the told line, Now
  playing, the notices, a question and the HUD options); over a race the race's chat is the overlay's last piece.
- **Where it shows** (`chat_page` in menu.c): the main page and the pages under it over the race, the lobby page among
  them; never the title view, driving the demo, the Garage, Options, Practice, Replays, the custom browser or Create's
  flat pages, and never over Now playing or a race's HUD.
- **What the lobby page covers of the old cards**: its roster has NEXT RACE (the player first) and RACING in live
  places, each with the emblem on the machine's colour and the name; the camera follows a racer from it. Not on it:
  what the others are doing ("Garage", "Watching": the server never sent it, see below), players who are in the lobby
  but neither racing nor next (watchers), and MUTE (now the name menu's). The per-player lap was never sent either.
- **No one's status beyond the lobby**: no online count and no list of everyone online; that waits for accounts and
  status privacy. To show what lobby members are doing the protocol needs, per member (PlayerInfo): an activity the
  client reports (menus, Garage, Solo, replays) and the player's own lap.

### Styles (chat-0731, 2026-12-02): removed by chatkey-1

chat-0731 built `PICONET_CHAT_STYLE` tries (`enter`, `still`, `-arrows`, `rl`) beside 0.7.33's two-step chat (Tab focused
the box, Enter typed; on a page Enter was the page's A). chatkey-1 made `enter`'s keys the one way and removed the start
word, `still`, `-arrows`, `rl` (T / Y), `PICONET_CHAT_KEY` and the old box's states; the last tree with them is
native/rel-073 at 15591224.

### One box, Enter for the chat (chatkey-1, 2026-12-03)

The owner: "The chat box in the lobby feels 'slow' for some reason. The one that's used during the race feels nice and
snappy. It uses enter to open it. Can we just not use enter for anything other than chat?"; then "WoW/Counter Strike is
what most players will be familiar with on PC. ... It's simple, it's a text box with chat. That's all. The one used in
races looks good. Additionally, the chat box should never disappear/fade away even during transitions. It operates 'on
its own clock'".

- **Why the lobby's felt slow** (measured on 0.7.33 with the driver, scratch test_chat_before.py): the lobby took two
  keys (Tab focused the box, Enter typed), the race one; from the last key the line took typing as fast in both (2-6
  frames, the driver's own latency); the box's column then eased in over 0.2 s, the race's line over 0.12 s; and
  between the lobby and the race the box was missing from 35 of 53 samples (the vote, the machine choice, the load: its
  share faded with the page and the race's chat started over at the race, its lines from before dropped, the
  countdown's held to GO).
- **One box** (`ms_frame`, `ms_box_draw`): the race's zone, tiles, typed line and timing everywhere; the menu's column,
  its focus step, the fold and its corner mark, the solid-under-the-pointer state, the channel list, the pad's read-back
  and the box's own hint row are gone. Kept, in the simplest form: the channel (Tab, /g /l /s, a click on the plate),
  reading back (Page Up / Down, the wheel, while typing: the newest stay shown and the zone holds more), a name's menu
  by a click (Reply, Mute, View, Hide emblems, Report; the pages only), a pad's typing (Z, the on-screen keyboard over
  the line; the pages only), the refusal's note over the lines.
- **Its own clock**: a line's time is when it came (`box_clock`, real seconds), taken every frame wherever the player is;
  nothing resets it (the race no longer starts its lines over, the countdown no longer holds them). The lines still
  fade (6 s, then 1 s) on that clock; the owner may mean "never fade at all": open question.
- **Where**: `chat_placed` (menu.c): a chat page, or a change from or to one, or a race (the box adds: in a lobby,
  Chat in races not Off). Not on the Garage, Options, Practice, Replays, Create, the custom browser, the title, the
  drive: unchanged rule.
- **Keys**: handbook/menu.md "The chat box" and "The keyboard's Enter". Enter opens (the window's chat key,
  ready 2 over the pages, 1 over a race), Enter sends, Esc closes. The keyboard's Enter is never a menu's confirm; the
  pages the pointer covers take only Esc, Enter and Tab; Space confirms elsewhere.
- **Never the menu's** (pick-1, 2026-12-03; players: "they select a machine and then it doesn't pick the right
  machine"; the owner: "It prevents players from interacting with the menu", "It should just work like any other chat
  window like WoW"). Measured with the driver on 0.7.33 and on chatkey-1's first stage: the pad's Z on the MACHINE
  sheet (its own hint "Z All 41") gave the pad to the chat (0.7.33: focused, A typed; chatkey-1: the line and the
  pad's keyboard, A sent a quick line); a click on a machine while a line was open moved the sheet's focus mark and
  chose nothing, the line keeping every key and the pad; a line at rest took the click and the hover of what was
  under it. Each time the choice's buzzer sent the machine the choice started on. Now: Z is the sheet's there
  (`mo_sheet_uses_z`), a resting line's tile is the page's (only its name is the box's), a click off the open line
  closes it and goes on, the pad's B closes a line the keyboard opened. Proof: tests/bugs/test_chat_never_holds_menu.py.
- **Proof**: driver tests/bugs/test_chat_keys.py (Enter on each kind of page, frames lobby = race, a field ends with
  Enter, a name's menu, a refused line), test_chat_handover.py (the walk: the line across vote, machines, load, race,
  results; the box's missing frames 0 on both games; B's line's time across the load), tests/bugs/test_lobby_hint_click.py,
  tests/tree/test_lobby.py.

### Scrolling, wrapping, WoW's length (chatscroll-1, 2026-12-05)

The owner: "we need this too now: scrollable chat"; "the text box has a very short character limit before the message
gets cut off, it should just word wrap, and there should be a character limit but not short, what's wow's?". Every
point is WoW's default chat frame's, read in Blizzard's interface code (Gethe/wow-ui-source, branch live:
Blizzard_SharedXML/ScrollingMessageFrame.lua, Blizzard_ChatFrameBase/Mainline/ChatFrameOverrides.lua,
FloatingChatFrame.lua/.xml, ChatFrameEditBox.xml, Blizzard_FrameXML/Bindings_Standard.xml); the notes and pictures:
fzgx-docs agent_docs/chatscroll-1/NOTES.md.

- **History**: the box scrolls through the newest `HIST` 128 lines it shows (WoW: `SetMaxLines(128)`); the log keeps 400.
- **Wheel**: over the box (its zone, the lines above it, the bar's column: `H.area`) a notch is one message, up older
  (WoW's `FloatingChatFrame_OnMouseScroll`: `ScrollUp` / `ScrollDown`); the box takes it whole there (`ms_wheel`, asked
  first by app_menu.c through `menu_chat_wheel`: no row steps, no list or bar scrolls under it), only with two lines or
  more kept (WoW's bar shows from two). Anywhere else the wheel is the page's, as before.
- **Keys** (the line open only: closed, every key is the page's, the rule above): Page Up / Page Down a view less one
  (WoW's `PageUp`: `GetNumVisibleLines() - 1`), Shift+Page Down to the latest (WoW's Chat Bottom key). In a race the
  same keys with the line open; the pointer is hidden there, so no wheel.
- **A pad**: WoW's gamepad mode scrolls the chat it focuses with the right stick. Ours: only while a pad's line is
  open (its on-screen keyboard: the menu's pages), the C-stick up / down scrolls a message (held: again after 0.4 s,
  then every 0.15 s); every other button stays the keyboard's. Closed, the pad is the page's.
- **The place**: the view's foot is a line (`S.anchor`, its seq; 0 the latest), so a line arriving while scrolled up
  never moves the view (WoW's `AddMessage`: `ScrollUp` when the offset is not 0), nor does a line the race's setting
  hides (the nearest older one kept is the foot then). Sending or closing the line keeps the place (WoW's edit box
  never scrolls the frame). One box: the place holds across the lobby, the vote, the machine choice, the load, the
  race and the results.
- **Fade**: every scroll shows the lines again for their 6 s + 1 s (WoW's `ResetAllFadeTimes` on each `ScrollByAmount`,
  `ScrollToBottom`); a line arriving while scrolled up does too (WoW's `ScrollUp` in `AddMessage`). Scrolled or shown
  again, the box holds as many lines as its zone, else the newest three.
- **Jump to the latest** (WoW's `ScrollToBottomButton`, flashing while not at the bottom: 0.1 s in, 0.5 s lit, 0.1 s out,
  0.5 s dark): a small button at the zone's right foot while scrolled up, an arrow to a line; its click returns to the
  latest. Ours shows only while scrolled up (WoW's also shows, dim, under the pointer at the bottom, where it does
  nothing). The tree: `chat/latest`.
- **The bar**: the menu's shared one (`mui_bar`: dragged, paged by a press on the track, the wheel), at the zone's right,
  in messages; shown while the pointer is over the box, while held, and while scrolled up; in over 0.12 s, out over 1 s
  (WoW: the frame's `ScrollBar` fades in under the pointer and when the flash starts). The tree: `chat/scroll`.
- **Never the menu's**: still only a resting line's name, the jump (while shown) and the bar (while shown) take a
  click; the wheel only over the box.
- **Length**: 255 bytes of UTF-8 (WoW's chat edit box `visibleBytes="255"`; SendChatMessage's limit), counted in
  bytes, a character never split: 255 letters of English, 127 of most accented two-byte text, 85 of Japanese or
  Chinese. (Before: 200 UTF-16 units, the service's `ChatMaxLength`. The service still refuses a line over 200 UTF-16
  units whole, "bad_text" "1 to 200 characters": nobody gets it, the box shows that reason and gives the words back.)
- **Wrapping**: a line's words wrap at the zone's width (the first row beside the name, the rest indented 12 under it:
  WoW's `SetIndentedWordWrap`), a word longer than a row broken inside it; never cut. The first line of the view shows
  whole even when taller than the zone. The typed line wraps too (`mui_field_draw_wrapped`): it grows upward to hold the
  whole message and is one row again once sent or closed. The scroll counts messages, whatever their rows (WoW's).
- **Driver state** `chat`: `kept`, `back`, `lines`, `latest`, `bar` (handbook/driver.md). Log: `menu chat: scrolled N
  back of M`, `menu chat: back to the latest (its button)`.
- **Proof**: tests/bugs/test_chat_scroll.py.

### In races

The owner: "It should just be placed at the right side above the minimap as there's nothing there (and should fade
after a bit of time so it doesn't stay there and get in the way of a race)", and of typing: "typing IMO should just be
restricted to keyboard only. So that way your inputs can flow through."

- **Where**: a fixed zone (`ms_race_zone`, 1080ths at 16:9): x from W-551 to W-81 (1369..1839 at 1920 wide), y 455 to
  627; our course map's top is about 643, the speedometer below it. Drawn in menu.c `overlay_frame` while the menu is
  off; `mo_chat_frame` keeps the view and the lines coming then.
- **When**: the whole of the lobby's race the menu is off for: its load, count-down, race, results and the way back
  (until chat-072 it ended at the lobby's stage change, which the server makes at the race's end, under the results).
- **What**: over an online race the player sees (racing or watching), the newest lines as compact one-line tiles
  (`MS_TILES_COMPACT`, 470 wide), three at most, each 6 s then fading over 1 s. Everyone in the race sees them; never
  a muted player's or the player's own. (chatkey-1: the box keeps its own clock, so the count-down holds nothing back
  and a line's 6 s run on from when it came, across the load; the race's start resets nothing.)
- **Options > Online > Chat in races**: Off, Lobby (the default: the lobby's lines only), All. Off also turns race
  typing off. settings.json `raceChat` ("off", "lobby", "all").
- **Typing, keyboard only**: Enter opens the line in the zone (a plate with the channel and the field on a black
  backing; the words left in it before are there), Enter sends, Esc leaves, Tab changes channel. No pad binding and no on-screen keyboard in races. While the
  line is open only the keyboard's pad port reads released (`menu_text_active` covers `ms_race_typing`); every other
  controller drives on, with no forced neutral input.
- **Enter and Start**: the keyboard's Start is RETURN by default. While the race's chat may open, the window gives
  Enter's press to the chat (`app_window_chat_ready`, `app_window_chat_asked`, Windows and SDL alike) and Esc does
  Enter's job on the keyboard's pad instead (Start: the race's menu). Releases always reach the pad, so a key held
  from before is never left down. (chatkey-1: Enter is the chat's key, with no other one to choose;
  `PICONET_CHAT_KEY` is gone. In Solo, Practice and the drive, where no box shows, Enter stays the keyboard's Start.)
- Log lines: `menu chat: over the race (the lobby's|all)`, `race typing (Lobby|Global)`, `race typing closed`,
  `channel Global`.

### A feed in a slot

`ms_feed_draw(slot, size, most, a, now)` draws the newest lines' tiles stacked up from a slot's foot against its
right edge, in the box's size (the name over the words) or the compact one-line size. The race's chat uses it; a
later feed elsewhere finds its own free slot, as Now playing does.

### Tests

- `MENU_SOCIAL_TEST=DIR` (`menu_social_test.c`): a made-up lobby in place of the link: PILOT-1 (the player) to PILOT-6,
  a few global senders, lines of both channels interleaved, the stock emblems DIR/s*.gci (missing ones only logged).
  Never a server.
- `MENU_SOCIAL_TEST_DRIP=N`: from the menu's update N, one line more every 70 updates (ten, both channels, PILOT-5's for
  a mute); `MENU_SOCIAL_TEST_DRIP_EVERY=U` every U updates; `MENU_SOCIAL_TEST_DRIP_LOOP=1` round again.
- `MENU_SOCIAL_TEST_NOLOBBY=1`: online but in no lobby (Global only).
- `MENU_CHAT_POINTER_LOG=1`: the pointer's places in the box logged. `APP_GLYPHS_TEST=gamecube|keyboard` fixes the
  glyph set; the menu script's `t` is MENU_BTN_SOCIAL, `k` Enter.
- With the made-up lobby a Solo race counts as an online race, so the race's chat shows over it.
- Hidden test runs have no window, so their `wkey` lines never reach the window's Enter and Esc handling; the menu's
  Enter (`k`) opens the line as the window's does.
- Scratchpad chatbox/: looks.py and out/ (the looks, out/chatbox-built-menu.png, out/chatbox-built-race.png), runs/
  (kb1, m1, m2, p1, n2, r1, r2, r6). Log lines: `menu chat: ...` (focus, typing, sent, muted, view, channel).

## Button glyphs and the input display (native/glyphs, 2026-11-15)

The owner: "Let's use Kenney's input prompts." "For GameCube, can we use MOverlays own design? ... the show inputs
should be an option to show them on a separate window. If the player prefers."

- **Glyphs** (`menu_glyph.h`, `menu_button_glyph(action, x, y, size, alpha)`; `menu_button_glyph_plane` in a page's plane;
  `menu_button_action_of("A")` for pages that name hints by the GameCube's letters). Every hint that drew a letter in a
  white disc draws the button now: Options' control line and its L/R tab marks, the Garage's control line, its L/R
  marks and its C-stick station arrows, the main page's X Drive, the online pages' hint row, the chat's Z tab, the
  lobby's Y/X/B buttons, the on-screen keyboard's hints. Exit's line has words only (no letter): unchanged.
- **Which set** (`app_input.c` "the glyphs", the one input module): the device last touched. A port is touched when its
  pad changes (a button, or a stick or trigger pushed well past rest); the game window's keyboard or mouse when a key,
  a button, the wheel or an 8 px move comes (`app_window_touches`). The adapter's port and an SDL pad of type GameCube:
  m-overlay's own button art (A green, B red, X, Y, Z purple, Start, the D-pad's gate and pressed sides, the sticks;
  L and R are Kenney's GameCube triggers, the skin having bars, not buttons). Other pads: Kenney's Xbox, PlayStation
  or Switch set by `SDL_GetGamepadType`, face buttons by `SDL_GetGamepadButtonLabel`. Keyboard and mouse: Kenney's keys
  for the window's own menu keys (Enter, Esc, Q, E, X, Y, Z, [ ], the arrows; START the keyboard port's mapped Start).
- **Remapping**: a pad's glyph is the input its port's mapping gives the GameCube control (`Buttons/A` = `Button B`:
  OK shows that pad's B), read as the Controller page reads it (`app_input_control_text`). A control set to an
  expression with no single input shows its text in a key.
- **Art**: `art/kenney` (188 pictures of Input Prompts 1.5A, Double size, re-saved RGBA; CC0) and `art/m-overlay` (the
  launcher's Assets/PadOverlay; MIT), made into C data at the build (`app/tools/mkart.py`, as the cursors:
  `menu_art_data.c`, a picture's covered box only, one byte a pixel for one-colour pictures), resampled to the size
  drawn (`menu_art.c`, the recomp's `Sized`) and kept as menu_gx images (48 at most). THIRD-PARTY-NOTICES.md.
- **The input display** (`menu_inputs.c`): m-overlay's default skin, a port of the launcher's PadOverlay.cs/PadSkin.cs
  and the recomp's own drawing of it (piconet-runner 4531294a^: fzgx/inputs.h, inputs_overlay.cpp): the same layers in
  the same order (stick, C-stick, L and R, D-pad, the round buttons), the gates cut by the sticks' masks on the CPU
  when a stick moves (the recomp's stencil-free way), leaning sticks as a 6 x 6 grid on one projective map. The pad
  is `app_input_pad(0)` through PADClamp's maths (PadSkin.Clamp). In the picture: bottom left, 0.28 of the picture's
  height wide (the recomp's size), no plate, only while a race reads the pad (`MENU_INPUTS_OVER_MENU=1` for a shot).
  The old drawing (pad_button, stick, its plate) is gone.
- **Where** (Options, CONTROLLER, Show inputs: Off / In the picture / Separate window): `showInputs` (the launcher's,
  whose switch opened its window) and native's `inputsInPicture`. The window (`app/app_inputs_window.c`) is the
  launcher's Inputs window: 480 x 256 inside by default, the skin 2:1 in a 16 px margin over black, its place and size
  kept in `inputsWindow` (the launcher's member) and used again while the corner is on a screen; open while the
  setting says so, closed when it changes or the player closes it (the next start opens it again); live while a race
  reads the pad, at rest otherwise. It never takes the focus (WS_EX_NOACTIVATE, SW_SHOWNOACTIVATE, MA_NOACTIVATE).
  Hidden runs never open it; `APP_INPUTS_WINDOW_TEST=1` opens it in a test and logs whether the window in front stayed
  the same (no other program's title); `APP_INPUTS_WINDOW_DUMP=FILE.bmp` writes what it shows. Windows only.
- **Size** (owner 2026-11-15: "the A and B buttons ... look kinda big ... look at how other games do it"): one rule in
  `menu_button_glyph`, from the label's cap height (`menu_label_cap(face, text size)`): the visible shape (the
  pictures' covered box: Kenney's 16 px transparent margins are trimmed at the build) about 2.2 times the cap height,
  a little over the label's ascender-to-descender size, so the letter on a prompt is as tall as the label's capitals
  (Xbox accessibility guidelines, XAG 101: text inside glyphs meets the text's own size; console games' hint bars sit
  at about 2x). Each shape by its optical weight (menu_glyph.c `optical`): round buttons 2.2, square keys 2.04,
  shoulders and arrow pairs 1.81, triggers 2.09, the GameCube's A 2.2 and B 1.87 (the pad's big A); centred on the
  words' middle, `menu_button_glyph_gap` (0.7 cap, a third of a round glyph) before the word. Tried and dropped: 1.0
  to 1.2 times the cap height (the letters on Kenney's buttons became unreadable dots). Every hint uses it: the hint
  bars (Options, Garage, Exit's question, X Drive, online), the tabs' L and R, the lobby card's buttons, the keyboard.
- **Shade**: every glyph picture has a soft dark ring and drop under it (the words' own shadow), so white keys read on
  a white course.
- **Tests**: `APP_INPUT_VIRTUAL_TYPE=xbox|playstation|switch|gamecube` gives the virtual test pad that maker's USB ids
  (SDL's type follows). Its trigger axes are raw joystick axes: at rest -32768 (0 is half pressed).
- **GameCube-type pads by their letters** (owner 2026-11-15, `app_input.c` layout_for): the standard layout of an SDL
  pad of type GameCube maps its face buttons by the letter printed on them (`SDL_GetGamepadButtonLabel`), so A
  confirms, B goes back, X is X and Y is Y, as the game reads a GameCube pad; the hints show A/B/X/Y where GameCube
  players expect them. Other pads keep the positional layout. The adapter is 1:1 and needs none. Native only: the
  launcher's standard layout (StandardLayouts, the runner's SDL Gamepad profile) maps every pad by position
  (`Buttons/B` = `Button B`, SDL's east, which is a GameCube pad's X); when the launcher is retired this is the only
  one. Settings the launcher already wrote keep what they say.
- **Checked 2026-11-15**: hints with the GameCube, Xbox and keyboard sets; a race with the display in the picture; the
  window opened with the window in front unchanged; trace.csv and .states equal to menu-dev's a8cb2ca0 over a driven
  race (1381 steps).

## Preparing graphics (native/prepgfx, 2026-11-15)

While the program prepares the whole game's graphics (app/app_prepgfx.c, app/README.md "The whole game's graphics prepared
while the menu runs"), the menu shows it at the top's middle: "Preparing graphics" and the share done ("42%"), with a thin
track and its green fill under the words (menu.c draw_prepare, through `menu_prepare_amount`). The plate is the frame rate's
(menu_options.c opt_hud_draw at the top right: WELL at 0.86, corners 6, 24 from the top), the track like the Options
sliders' (ends round, the accent's fill; its empty part MENU_OFF): the two small status pieces look alike.

- Where: the top's middle is free on every page: the pages' titles stand at the top left (GARAGE, OPTIONS: the first
  place tried, the top left, covered the Garage's title), the logo and the frame rate at the top right, the lists from the
  left edge lower down, the hints and the Garage's dial at the bottom, the chat tab on the right edge.
- When: from START on. The title stays the game's own (the owner: it looks like the original until START), so the
  preparation runs under the title unseen. Not while the demo is driven (X), and not in a race: there the program holds the
  preparation (nothing compiled ahead while racing, the recomp's rule) and the indicator is gone; it comes back with the menu.
- Motion: in with D's EaseOut over 0.32 s; the fill follows the share over 0.2 s; when done it fills, stays 0.6 s and leaves
  over 0.42 s. No other words.

## The demo picker (owner 2026-11-15: "an interface which lets you select music and track for the attract menu")

Y on the main page (the GameCube's Y, the same button on other pads; the keyboard's Y; a click on the Y hint, which
the main page's hint line shows left of X Drive as "Course & Music") opens it; Y or B (Esc, the right button, a click
off it) closes it. It never takes the camera and the race goes on under it; the main page's rows fold shut toward the
left edge while it shows (its place) and open again after; the logo stays.

- **Look** (before native/music's Course & Music, below, which replaced it): one floating piece at the bottom left. The course is the disc's own picture of
  its venue (the course select's, title_art_venue: read once, kept in presentation memory beside the menu's other
  images, never in the game's heaps) in a leaning frame; beside it the venue in the display face (on the green plate
  when it is the one racing) and the course, and a leaning tick for each course of the demo's list, Shuffle first (the
  one looked at tall and white, the one racing green). Shuffle shows the Random card's picture and names what races
  now. Under them the track strip: the track looked at whole, the next ones after it smaller and dimmer, sliding along
  (120 ms); the one playing on the green plate, led by four green level bars: the music's four bands (app_sound.c
  `app_sound_music_levels`, band-pass filters at 90, 350, 1400 and 5600 Hz on the samples the program hands on,
  before Feather and the player's volume, so they move muted; under the menus the mix is the music alone, the race's
  sounds being off there), each against its own 4 s average, a 30 ms rise and a 300 ms fall; still with reduced
  motion. The filters take about 0.006 ms a frame, host memory only.
  The pad's mark (2 px white ring) is on the row Up/Down chose. Its control line: Left/Right Browse, A Choose, B Back.
- **Course**: Shuffle (the title's draw, the default) or any course of the demo's list (Quick Play's). Choosing one
  switches the demo there at once by the seamless switch (app_step.c `app_demo_switch_now`, app_direct.c
  `app_demo_course_next`; a background race already loaded for another course is let go first); while a course is
  kept the demo's frames switch nothing (`app_demo_course_pick`). Choosing Shuffle from a kept course switches to the
  draw's next.
- **Music**: "The course's own" (the default, the course's track named under it) or a track of the BGM table on the
  disc (main.rel .data 0x2D7B8, read at the start), each with the name players know: the course themes by the venue
  whose courses play them (fn_1_A1DCC's course-to-track bytes, .rodata 0x437C), a venue's second track "2", the two
  classic themes, the menus' and modes' tracks, the story's by their chapter, the pilots' themes by their pilots. The
  jingles are left out; all 41 pilot themes are in, each by the pilot the game's own table plays it for (main.rel
  .rodata 0x42FC by machine id, named by .data 0x212A8: arrows_t Super Arrow, arrowm_t Mrs. Arrow, arbingordon_t The
  Skull, sharock_t Phoenix; the catalogue is menu_music.c since native/music). After "The course's own" come All tracks and the player's playlists (section "The
  music library"). A pick is the music engine's demo choice (app_music.c `app_music_set_demo`): played by the host
  (app_sound.c's decks: read from the disc into host memory on a reader thread, decoded as the Garage's Feather is,
  looped, at the game's level for it), not by a race: the demo races leave their music out while it
  plays (sim_demo.h `sim_demo_music_host`), so a course switch, the picker's or the demo's own, goes on under it,
  neither restarted nor dipped (it is mixed after the switch's fade). A new pick fades the old one out (0.6 s) and the
  new one in from its start, the course's own music fading out under it with the game's fade (fn_1_A2A70). With "The
  course's own" each course plays its music as before: the old fades out over the switch's circle and the new in
  after the cut (no crossfade: the race loaded beside is never heard). The title view keeps the title's music.
- **Kept**: settings.json `demoCourse` and `demoMusic` (app/OPTIONS.md), read at the start: the first demo race is on
  the kept course.
- Proof of the music (mu1, 2026-11-15, lockstep, hidden, muted WAV): Mute City picked, then a course switch to
  Aeropolis Multiplex: the WAV's level holds through the switch and the cut (no dip, no restart), the new race's set-up
  starts no music, no title music anywhere in the switch. The bars (vz2): two moments of Mute City, each band moving
  apart from frame to frame.
- Proof (dp1-dp5, 2026-11-15, lockstep, hidden): Y opens it, three Rights and A switch the demo to Aeropolis Multiplex
  (the cut 678 ms after the ask), Down, Right and A play Mute City (track 25, mutecity.adx, faded in), B closes; the next
  start races Multiplex first and plays Mute City after START.

## Course & Music (native/music, 2026-11-15; the owner: "over 100 music tracks ... a lot of courses, in the future even more because of custom tracks")

The demo picker grew into one piece with three tabs (menu_picker.c), so it holds every track and course and more to
come. It opens on the tab it was left on; L and R (Q, E; a click on a tab or on the L and R marks) switch tabs. B goes
back a page or closes it, Y always closes it. The race and the camera go on under it.

- **COURSE**: the demo's courses as cards, a line a venue (the venue's word at the left, its courses' tracks in 3D in
  leaning frames after it, four a line: section "The track on a course card"), Shuffle first (the track of what races
  now). The pad moves along the cards
  and up and down to the nearest card of the next line; A races the one looked at (it stands on the green plate). The
  courses' switch is the old picker's (seamless, kept in `demoCourse`). The cards are the course picker (section "The
  course picker"), which every other course choice opens too.
- **MUSIC**: what the menus play. A search field (typed with the keyboard at once; a pad's A opens the on-screen
  keyboard; Enter or START keeps the filter, Esc empties it), Shuffle and Repeat (All, One), the playlists (each
  course's own, All tracks, Favourites, the player's, New playlist), then every track by its group. A plays the row;
  X marks a track a favourite (a green diamond on its row) or opens a playlist's page; Z adds a track to a playlist
  (a page of the playlists and New playlist). A theme's final-lap part is named "Mute City 2 (final lap)" (menu_music.c,
  every course theme with a second part). A track looked at for half a second is heard alone (app_music.c
  `app_music_preview`: deck 2, the playing decks held where they are); looking away, or closing, brings back what
  played where it was. The row playing has the level bars at its left, the chosen row is on the green plate.
- **A playlist's page**: its name (A types it), Play this playlist, Delete this playlist (A twice), its tracks
  (X removes one, L and R move it up and down). A new playlist opens here with its name being typed.
- **COURSE MUSIC**: every course (Quick Play's, then the story's), a heading a venue, with the music it races to:
  "Game's own" (with the course's own theme named) or the theme or playlist given it, in green. A opens the chooser:
  the playlists, then the COURSE THEMES one entry a theme (menu_music.c `menu_music_course_theme`: a course theme
  without its final-lap part, and the story's own), each with its final-lap part noted at the right ("Final lap: Outer
  Space 2", or "One part"), the level bars before the note on the one playing. X gives the course the game's own back.
  How a choice plays: section "Course music".
- **Now playing**: under every tab the four level bars, the track's name, and where it comes from (the course's own
  music, a playlist with Shuffle and Repeat, PREVIEW while one is heard); a word there for a moment after a change
  ("Added to Road Trip"). With a playlist playing, a Next mark at its right skips to the next track (the pointer's).
- **Many rows**: the rows' tops are laid out once a change (the view, the filter, the store) and only the rows in view
  are drawn and hit (menu_ui.h `mui_rows_visible`); the list scrolls by the pad (the focus kept in view), the wheel
  (it scrolls without moving the focus, until the pad moves it) and its bar.
- **The list's area** (owner's shot 2026-11-16: a venue's word and a card over the tabs): on every tab the list draws
  only between the tabs and the Now playing strip. Besides the GX scissor, everything is cut on the CPU
  (menu_picker.c `band_in`, BODY_Y0..BODY_Y1): a card's leaning frame is cut at the band's edges: its 3D track
  stays laid out on the whole card and shows only inside the cut frame (menu_trackmap.c: the near-depth box takes in
  the track's room as well as the frame), and the venue picture's coordinates are cut with it; a venue's word, a ring, a label and its plate draw only inside it, a row only when
  it is wholly inside, the focus plate clamped to it. (The owner's fault did not show in our runs, lockstep, paced
  240 Hz or with the owner's display settings; the CPU cut does not depend on the scissor.)
- **Pointer**: hover is focus (a row or a card), a click is A on it, a click on a tab switches to it, a click on a hint
  is its button, a click off the piece closes it; typing takes clicks on the on-screen keyboard and in the field.
- **Kept**: the playlists, the favourites (`favourites`, the tracks in the order marked), Shuffle, Repeat and the
  courses' music in settings.json's `music` member; the demo's music in `demoMusic` (app/OPTIONS.md).

### The track on a course card (native/trackcards, 2026-11-16; the owner: "the 3D preview of the track")

Every card of the COURSE tab showed its venue's picture, so the courses of a venue looked alike. Each card now draws
its course's track in 3D (menu_trackmap.c), the way the old launcher's course map drew it on the GPU
(net/src/Launcher.App/Controls/CourseMap.cs, Launcher.Core/MapCamera.cs): the road shaded by a light from above, the
card looked at turning once a minute about the course's middle, tilting 30 to 50 degrees above it and back every 23 s.
The lobby's vote cards keep their venue pictures.

- **The data.** The course's own file, stage/COLI_COURSENN.lz, the one the game races on (the launcher drew the course
  select's preview model, stage/selstNN.gma, which only the Quick Play courses have, and checked it against this file:
  Launcher.Tests RealDiscCourseMapTests.RoadCentres; fzgx-tools Fzgx.Coli ColiTrackReader). The track nodes (count and
  place at 0x08/0x0C, 12 bytes each), each node's checkpoints (0x50 bytes: the road's centre where it starts at 0x18,
  where it ends at 0x34, the width at 0x48). Of the disc's 37 course files, 36 build (Quick Play's and the story's,
  checked with a host build of menu_trackmap.c over every file); course 41 has a single checkpoint, so it has no track
  to draw and keeps the venue picture. A custom track's course file feeds the same reader.
- **Read once, off the frame.** The first card that asks for a course starts its read on a thread of its own
  (menu_game_file: the disc's file, LZ-decoded, in host memory), one course at a time; 1-2 ms each on the PC
  (0.4-22 ms under WSL's load). Until it is ready the card shows its frame alone. The shape is kept for the program's
  life; the course file's bytes are given back at once.
- **The shape.** The checkpoints joined into lanes (a split starts new ones), each lane thinned to what a card shows
  (Douglas-Peucker, 1/350 of the course's size), a ribbon of the road's width (between 1/24 and 1/11 of the course's
  size, so a card reads it) level across its way, so in a loop it is the road itself; shaded 0.55 edge-on to 1 facing
  the launcher's light. Under it the same ribbon flat on the ground, a tone up from the card (Theme's HoverColor): the
  heights read. A green bar (the accent) across the start. 33-337 points a course, 64-694 vertices a strip.
- **One call a frame.** The three draws are one GX display list (menu_gx_list_put), kept in program memory (at most
  ~23 KB a course; until native/hostdraw copied into presentation memory at the first draw); a card is the list's call through one matrix plus its frame. The
  frame's box is written near in depth (nothing drawn), the frame far (its colour, the Well tone), and the track is
  depth-tested: cut to the leaning frame, and hidden where it passes behind itself. The race's depth under the menu is
  not used by anything drawn after the menu.
- **The fit.** How far the shape stands across and down from its middle is measured once at 48 turns and 5 tilts; at
  each moment the lens is as large as the card lets it be at that turn and tilt (between the measured ones), so the
  turning track keeps inside its frame, grows and shrinks a little as it turns, and nothing jumps when a card starts or
  stops turning. A card stands at the turn that shows its course largest (the start the nearer way of nearly equal ones)
  and keeps the turn it was left at.
- **Look** (Direction D): the card's frame in the Well tone, the track pure white on the card looked at (with the white
  ring), 77% on the others, the ground's trace a tone up, the start green. With reduced motion nothing turns.
- **Cost.** `MENU_TRACKMAP_TIME=1` logs it every 600 frames. Ten cards in view (Windows, lockstep, hidden): 98.6 us a
  frame on average with the lists (355 us when every vertex went through the write-gather pipe each frame, the first
  try), 3871 vertices the GPU reads from the lists.
- **Checks** (Windows RTX through wincheck, lockstep, hidden, muted; script: the picker opened, the focus over four
  cards, A races Screw Drive, Up): trace.txt and .states byte-equal to the base build (1570 steps, 97.8 MB of states),
  the course switch from the picker included. Picture sums: the same as the base's up to the copy where the picker
  opens (the few that differ before it differ between two runs of the base too), different from there on.

### The course select's own model on tiles (removed 2026-11-28, render1-vk125)

`trackmap_models_draw` (the game's selstNN.gma course-select model on tiles, drawn by main.rel's fn_1_7B558; native/
lobby-faults 2026-11-19) and its test page `MENU_MODELS_TEST` are gone: the vote's cards draw the course pick's tile
(menu_coursepick.h `cpk_tile_draw`, the track from the course's COLI file). Its fault, for the record: in the owner's
try 6 (2026-11-28, vote m841) 8 of 11 cards had no model; the 3 that showed (5 Aeropolis Multiplex, 9 Lightning Half
Pipe, 27 Big Blue Ordeal) were exactly the sets made in that vote, the 8 others had been made in earlier votes. A set
was made once and kept for the program's life in presentation memory, but the renderer's kit of its meshes (Aurora
lib/fzr/geom.cpp: a file dropped when the game frees it or another file loads over its range; kit.cpp file_freed) did
not live as long, so a set made in an earlier vote drew rows with no kit: nothing.

## Now playing (native/nowplaying, 2026-11-17; the owner: "a little 'Now Playing' widget somewhere which shows the track that's currently being played. In races this is hidden")

One small piece on every screen that says what music plays (menu_nowplaying.c, `mnp_*`).

- **Where: one fixed box** (native/nowplaying-always, 2026-11-19; the owner: "the music at a spot at the top as well
  that doesn't change. Game mode designers must design around this"). It is the same spot on every screen: the menu's
  pages, the title view, the drive, races, Practice and replays (`mnp_box`). In 1080ths, with W the picture's width in
  them, x runs from W·102/640 + 48 to min(x0 + 400, W/2 − 206) and y from 24 to 112. At 16:9 that is x 354..754, y
  24..112. The box is the race HUD's top band between the faces' column (FACES, x 0-102 of 640) and RANK's POS
  (from 275), with 24 clear of the faces and 71 of RANK. It ends 31 short of the Preparing graphics plate in the top's
  middle and the frame rate's plate at the top right. The open piece fills at most the whole box; the chip at rest (44
  high) stands in its top half. Words too long for it are cut with "...". Nothing moves it: Preparing graphics no
  longer pushes it down, and there is no slot to choose.
- **Reserved for it in every race**: a mode's HUD keeps out of the box. MODE-REFERENCE.md "Reserved zones" (protocol)
  names it and the race chat's box, in hud_move's 640 x 480 units. When a mode places a part over either zone with
  `hud_move`, the core's log warns once per part (hud_move.cpp `ReservedOverlaps`, `RESERVED`): "fzgx: hud_move:
  warning: the mode places RANK over Now playing's box". The part stays where the mode put it.
- **What**: the four level bars (the picker's, `mpk_bars`, the same meter) and the track's name by the catalogue. The
  names come from one function, `mpk_playing` (menu_picker.c), which Course & Music's strip reads too. Open, the line
  over the name says "NOW PLAYING" and where the music comes from: under the course's own music the course (the venue
  left out when the theme has its name: "NOW PLAYING · Twist Road" over MUTE CITY), a playlist's name, nothing for a
  track picked alone. In the Garage (its share past half) the Garage's own track, Feather. A stream of the game's that
  the catalogue does not name (the course intro's `course_view`) says nothing: the piece leaves for it rather than
  show a file's name.
- **How it behaves**: a new track opens it for 4 s (`HOLD_S`): it comes down from the top edge (320 ms, D's EaseOut),
  the name in the display face. Then it shrinks (320 ms) to its rest, the bars and the name small, and stays: the
  piece is there to be looked at, and resting it is a chip of the top edge. A change is said once it has held 0.3 s
  (`SETTLE_S`), so the in-between words of a hand-over or a course switch never show. Under the course's own music
  the course is part of what changed (each course starts its music anew). The key is the engine's
  (`app_music_stream`): a track that goes on through a change of source keeps it, and the piece's words follow
  without opening (section "Course music").
- **On every menu screen** (2026-11-19; the owner: "The music player, it should be on all screens constantly
  showing"): every page and sheet, the title view (the title's track says no course: a menu's own track, `MM_MENUS`,
  has no "from" line, mpk_playing), the drive and its flights (menu.c overlay_frame draws it on the drive at rest,
  where the rest of the menu is not drawn), and Course & Music. Under Course & Music it is a chip at rest beside the
  picker's own strip (want 2). A pick or a preview changes its name in place and never opens it, because the strip at
  the panel's foot says the rest.
- **In races, Practice and replays** (the owner, 2026-11-19: "we have made sure that the music player doesn't show
  courses while in a race right? Perhaps that should be a bit streamlined"): the chip alone (want 3), drawn by
  overlay_frame over the race view while its HUD shows (not with the HUD hidden). It shows the bars and the track's
  name, with no source line and no course. It never opens. A new track's name fades in in place (`T_WORDS`, 200 ms),
  and the chip takes the new name's width inside the box. Every call takes one clock that runs in races too
  (menu.c `s_rs_now`), so a race's track change fades on time.
- **Checked by picture**:
  - Earlier: the title view, the main page, Practice, Online, Create, Replays, Options, the Garage's two rooms, Course
    & Music's COURSE and MUSIC tabs, and the drive on Mute City, Lightning and Outer Space (wincheck np2, np3,
    npd1/8/32).
  - 2026-11-19: a Practice race on Mute City · Twist Road with 30 machines, at the start, racing, and paused under the
    pause menu (race1, race2). The chip sits between the faces' column and POS, and the pause menu's STATS line is
    under it.
  - Split screen: none of ours exists yet. The original game's VS. Battle (Solo > F-ZERO GX) runs in its own process
    with no menu, so the piece is never drawn there. The owner's design draws each view as its own full 1P picture with
    the 1P HUD, and the layout only places the pictures. The proposal for then: the chip once, in the first view's
    picture, at that picture's box scaled to the view. That spot is reserved in every view, so it is clear in every
    layout and fixed per layout. The centre seam is not free under that design: the right-hand view's faces column
    stands there.
- Back from a screen it was away on with the same track it comes in at rest, with another it opens.
- **The pointer** (the main page at rest only): the pointer over it tones the plate one step up (Quick 120 ms), a
  click opens Course & Music on its MUSIC tab (`mpk_open_music`). Hit id 0x4A00 (`MNP_HIT`). The pad has Y there
  already; the piece takes no pad focus.
- **Reduced motion**: no slide and no change of size: plain fades (the two layouts fade through each other); the bars
  stand still.
- **Log**: "menu: now playing: NAME, FROM (key)" at each new track.

## The course picker (native/coursepick, 2026-11-16; the owner: "We need to have a reusable 'course picker' element so they are not simply scroll through boxes on every window that needs it")

Every place the menu chooses a course uses one element: Course & Music's COURSE cards, pulled out of menu_picker.c into
menu_coursepick.c (not a second version: the cards, the track maps, the venue pictures, the band cut and the focus
moves are the same code, now taking the caller's courses). The machine picker is the Garage rework's (menu_garage*.c).

- **Look** (Direction D, as Course & Music's COURSE tab, section "The track on a course card"): a line a venue, the
  venue's word in the display face at the left, its courses' tracks in 3D in leaning frames, four a line (from the
  band's width), the card looked at with the white ring and turning slowly, the chosen one's name on the green plate.
  Without music the piece's head is the caller's title on the green plate ("COURSE") and how many courses it offers;
  no Now playing strip, the cards go down to the piece's foot.
- **Controls**: Up and Down to the nearest card of the line above or under, Left and Right along the cards, A confirms,
  B closes (Y too for Course & Music, which Y opened). The pointer: hover is focus, a click is A on the card, the wheel
  scrolls, a click off the piece closes it.
- **The interface** (menu_coursepick.h). A caller opens the piece over its page with a spec, and menu.c gives the piece
  the buttons, the pointer and its drawing while it is open, on the page that opened it (it is let go when the page
  changes):
  ```c
  typedef struct cpk_spec {
      const uint32_t *courses; int n;  /* the courses offered, in order (a mode's, a lobby's, custom ones later);
                                        * NULL: every course, Quick Play's then the story's */
      int shuffle;                     /* a Shuffle card first (CPK_SHUFFLE, course 0) */
      uint32_t chosen;                 /* on the green plate, where the focus starts */
      int music;                       /* 1: Course & Music's MUSIC and COURSE MUSIC tabs and its Now playing strip */
      int backdrop;                    /* CPK_LIVE: the race goes on under it; CPK_NONE: a black ground */
      const char *title;               /* the head's word without music ("COURSE") */
      const char *confirm_word, *back_word;   /* A's and B's hints ("Choose", "Back"; "Race here", "Close") */
      int (*confirm)(void *user, uint32_t course);   /* what A does: switch the demo, set a row, vote; 1 closes it */
      void *user;
      const char *who;                 /* the log's name ("Practice") */
  } cpk_spec;
  void mpk_open_with(double now, const cpk_spec *spec);   /* menu_picker.h; mpk_open(now) is Course & Music's */
  ```
  A page that wants the cards inside a panel of its own (no piece) owns a `cpk_grid`: `cpk_grid_init(g, hit0,
  width)`, `cpk_grid_set(g, courses, n, shuffle, chosen, view_height, now)`, each update `cpk_grid_input(g, pressed,
  now, &course)` (1: A on a card) and `cpk_grid_update(g, dt)`, the pointer through `cpk_grid_owns/hover/click/wheel`,
  and `cpk_grid_draw(g, &band, now)` in the menu's flat drawing (menu_2d.h). The piece is such a part in a band.
- **The callers**:
  | Where | Courses | Confirming |
  |---|---|---|
  | Course & Music (Y on the main page) | the demo's list, Shuffle first, music in it | the demo races it at once by the seamless switch, kept in `demoCourse` (unchanged: section "The demo picker"); stays open |
  | Practice's Course row (menu_practice.c) | the mode's courses (Death Race's eleven), else the demo's list | sets the row; closes |
  | Solo -> RACE's COURSE row (menu.c) | the demo's list | sets the row (and NEXT COURSE after the race steps on from it); closes |
  The page under it folds away as the piece opens, as the main page's rows do under Course & Music: Practice's panels
  and hints (not drawn while it covers them), RACE's rows and its anchor word (which showed through the piece's
  91% black before it faded too). The race behind is the demo's, untouched: Practice and RACE preview no course live
  (the background race stays what Course & Music chose; one camera, the game's).
- **Not switched, and why**: the lobby's course vote (menu_online.c) is a hand of the server's few options with their
  modes, spicy badges, votes, chances and the draw, not a choice from a list; it keeps its cards. Social only names the
  course raced; Replays has no course filter (its tabs are All, Races, Practice); Grand Prix, Story and Time Attack
  have no pages yet. A custom lobby's course choice (not built natively) would open the piece with the lobby's list and
  a confirm that sends it.
- **Memory**: the cards' state is the caller's piece's (program memory); the track shapes and their lists are
  menu_trackmap.c's (host memory), the venue pictures menu_gx images given back when the piece is gone (mpk_hidden),
  as before. Only the lines in view are drawn.
- **Checks** (Windows RTX through wincheck, base menu-dev 46642d63 against this branch, the same Aurora; scratchpad
  wincheck cpk-*):
  - Course & Music (cpk-cm-base, cpk-cm-mine; `--exact`; Y, cards moved, A races Screw Drive, Shuffle, the MUSIC tab
    and back, close, open again, A races Aero Dive): the same log of choices and switches; the four races of the
    trace byte-equal race by race, states included (scratchpad cpk/racecmp.py: the live fade interleaves the old and
    the new race by the load's timing, so the lines interleave differently from run to run). The shots before the
    first switch are pixel-equal but for the Preparing graphics bar's progress; after it the switch's moment
    differs by a few steps between any two runs (the background load).
  - RACE and Practice (cpk-tour-base, cpk-tour-mine2; RACE's picker opened, moved, A; then Practice's, moved, A,
    START): the RACE row and the Practice row show the course picked; the demo race's trace and states byte-equal to
    the base's over the whole run (2282 steps), the pickers never touch it.
  - Practice races the course picked (Linux, scratchpad cpk/runs/pk1, with the bundle): "course 31 chosen in the
    course picker", then "Practice: Race on course 31" and the race asked for on course 31.
  - Paced, High refresh 240, APP_FRAME_RATE_LOG=1 (cpk-p240-*, while Preparing graphics still runs): Course & Music
    open, base median 230.8 pictures a second (mean 230.7), this branch 230.2 (228.4); Practice with the picker open
    median 218.8 and 211.8 in two runs, against Practice's page alone on the base 221.8. Neither reaches 240 steadily
    in the base either.
  - The start check (publish-dev.sh) covers the live switches.

## Presentation blocks given back (native/presleak, 2026-11-16)

The owner's log said `pres: no block of 31 KiB`: pres_take (menu_pres.c), the 5 MiB at the presentation part's top
for our own GX data, was a bump allocator, and nothing it handed out came back. In a long session it runs out, and a
failed block fails far from its cause.
- **The causes.** (1) menu_gx images: a freed image kept its block (`cap`) for a later image that fit; a slot holding
  one was never given to another size, and the first free block that fit was taken whatever its size. So a small
  image (the menu's resampled icons, menu_art.c; an emblem) could take a venue picture's freed 32000-byte block, and
  the next venue picture (title_art_venue: CMPR 320 x 200, 32000 bytes = "31 KiB") took a new block for good. (2) The
  course cards' track lists (menu_trackmap.c) were copied in at a card's first draw and kept for good: 30 lists,
  236 KiB, after one pass down the COURSE tab (541 -> 303 KiB free, never back).
- **The fix.** pres_take keeps a book of its blocks in host memory (nothing of it in guest memory): best fit from the
  top, free neighbours joined. `pres_give` gives a block back; it is free again once Aurora has drawn the frames that
  may read it (`gfx_fence_passed(after)`, the retire queue's rule, as app_races.c's old race), looked at
  each menu frame (`pres_tick` in menu_gx_begin) and by pres_take. menu_gx_image_free gives a host image's texels
  back. The cards keep their lists in host memory; the copy in presentation memory is made at a card's first draw and
  given back when Course & Music is gone (`mpk_hidden` -> `trackmap_release`), with the venue pictures
  (`title_art_venues_release`, as the vote does at its end). Not by enlarging the region: the room is the same 5 MiB.
- **What stays for good** (each taken once, bounded; since native/hostdraw most of it is program memory: section "The menu's drawing data in program memory"): the menu's GX block (font field, objects, copy room), each image
  slot's 32-byte texture object (256), the tuning panel's font, the Garage's scratch and 1 MiB swap stack,
  progress's record, block and name scratch. The menu zone (pres_alloc, the game's own allocator on our zone) is
  unchanged: the Garage's containers and thumbnails, the title art and its module, the emblems' work areas.
  The guest addresses are kept as u32 and made host pointers at each use (the part is shared by every arena, so they
  survive the course switch's cuts; README app "(f) A host pointer kept across the cut").
- **Proof** (Windows, lockstep, hidden, muted, 7000 frames, ~60 s each; scratchpad wincheck presleak-before1 and
  presleak-after1; the menu script opens Course & Music, goes down every line of course cards and back, picks a
  course on a different line (a seamless course switch), closes it, twelve times). Free presentation blocks when it
  opens: before 541, then 303 at every later opening (the lists held); after 541, then 540 at every opening (the lists
  given back at each close: "30 lists given back (236 KiB)"). The traces and the machines' states (`--trace`, 5874
  steps across the switches) are byte-equal between the two programs.
- **Also**: the picker's closing was drawn in the menu's first 150 ms (its `closed_at` started at 0); it
  starts as never shown.

## The menu's drawing data in program memory (native/hostdraw, 2026-11-16)

The owner (2026-11-16): our code and data live in program memory. The menu's own drawing data was in the guest's
presentation part (the 38 MiB block outside the game's heaps, menu_pres.c). It is now in program memory, and Aurora
reads it by host address (aurora/hostdraw: gfx README "The host's own drawing data by host address").
- **What moved.** The font field (I8, Latin-1 and Latin Extended-A). Every menu_gx image's texels (the title's
  art, the venue pictures, the menu's icons, the minimap's road and dots, the emblem canvas, the input display's gates,
  the ImGui atlas). The tuning panel's font. Every copy's memory: the frame's keys, the course switch's kept picture,
  the Garage's thumbnails and its black and white layers (`menu_gx_key`). The course cards' track lists
  (`menu_gx_list` now takes a host pointer). All of it uses `host_take` / `host_give` (menu_pres.h): zeroed, 64-byte
  aligned. A block given back is freed once Aurora has drawn the frames that may read it (`gfx_fence_passed(after)`,
  the same rule as `pres_give`). A copy's key is forgotten in Aurora (`gfx_host_forget_copy`) before its memory goes.
- **A copy's room** (`copy_room` in menu_gx.c, 2026-11-16). A key holds an RGBA8 texture of the copy's size in whole
  4x4 tiles, GX's size. A draw from a key whose copy Aurora has not made reads the key's memory as a texture of main
  memory's: a catch-up frame makes no copies, and in a quiet run it happened about 30 times. Before, keys were
  w x h x 4. Copy rectangles have even edges only, so a 56x74 CHOOSE cell's key had 16576 bytes and Aurora read 17024,
  past the block's end. Where that end was the heap's last committed page, Aurora hit an access violation in its texel
  hash (texture.cpp texel_hash, on the FIFO thread): the Garage at 240 under load, and btwscroll's start check at copy
  852. Follow-up for Aurora: such a draw should get a placeholder or the key's last good copy, not the key's host bytes.
- **MENU_TEST_HOST_GUARD=1** (a test, Windows). Each block of `host_take` sits in pages of its own, its end against a
  page no one may read (within the 64-byte alignment), and its pages are released when freed. A read past a block's end
  or of a block freed before its fence then faults at once in Aurora (its access violation line names the copy and the
  address) instead of reading a neighbour's bytes. With the old key sizes, run `sw10.txt --title` at 240 (the motion
  blur agent's Garage script, 7 saved builds) faulted at copy 434 and 435 in two of two runs; with `copy_room`, two of
  two were clean.
- **How it is drawn.** A texture still goes through the SDK's GXInitTexObj and GXLoadTexObj, so the map's sampling (wrap,
  filter, LOD) is the SDK's. Its BP image address is the GX objects' block, so no texture of main memory lies there.
  Then `gfx_host_texture` gives Aurora the texels by host address with a number and a version: an image's number is its
  slot and sampling, and each write (`menu_gx_image_write`, `_written`) takes a new version from one count for all.
  A copy (`fn_8003526C`, GXCopyTex) goes to that same block's address, named by its host key just before
  (`gfx_host_copy_key`); a draw from it loads number 0 at the key. A list is called by `gfx_host_list`, gfx_dev's own
  command, which the GPU side reads like a list in main memory.
- **What stays guest.** Data the game's own code loads, reads or writes, until "free structs": the Garage's machine
  models and stand (the game's loader, the garage zone), the swap's models and pilot (a race's lease), the emblems'
  shells and work areas (drawn by the game's emblem code), the title module and its fire (fze.title.rel's fn_8_0),
  progress's P.file and P.work. Also one 0x200-byte block of GX objects that the SDK reads by guest address (texture
  objects, colours, a matrix, the projection), the Garage's scratch and its 1 MiB swap stack.
  With an Aurora without `AURORA_FEATURE_HOST_COPIES` (an older runtime) the copies' memory is presentation memory again
  (`pres_alloc`), as before.
- **What the 38 MiB part holds now** (`MENU_MEM_LOG=1`: the zones, pres_take's blocks and the menu's program memory
  every 600 menu frames). Run hd-leak (Windows, lockstep, 5800 frames: five rounds of Course & Music opened, ten lines
  of cards down and up, a course raced from it (a live course switch), closed; the Garage in the first round):
  | Room | Size | Used |
  |---|---|---|
  | menu zone (pres_alloc) | 12 MiB | 425 KiB: the Garage's containers and grid objects, the title module, the emblems' work areas (the thumbnails' pictures, about 4.5 MiB, were here before) |
  | garage zone | 15 MiB | 1.0-6.0 MiB: the stand's machine and parts while the Garage shows, 1.2 MiB after |
  | leases 0 and 1 | 2 + 2 MiB | 0-13 KiB: a race's emblem shells, the swap's pilot |
  | pres_take | 5 MiB | 1078 KiB in 5 blocks: the swap stack (1 MiB), progress's file and block, the Garage's scratch, the GX objects (was 4579 KiB: the font field, the copies' room, every image) |
  | the GPU side | 2 MiB | Aurora's (unchanged) |
  Program memory for the menu's drawing: 3491 KiB at the first menu frame (the font field, the copies' keys), 5297 KiB
  with the cards and thumbnails, then 7229 KiB in 192 blocks from the first round's end to the run's end (0 waiting).
  The pres_take blocks stay at 1078 KiB and 4041 KiB free at every opening.
- **Proof** (Windows RTX through wincheck, lockstep, `--exact`, hidden, muted). A tour: the title, Course & Music
  (the cards turning, the focus over six cards and a line down), the Garage with a machine switch, back. And a Solo race
  on Long Pipe with the course map and the pause menu (`APP_PAUSE_SCRIPT=200:start,300:row:1`). Base b8db04b6 against
  this branch, with the same Aurora. All shots are pixel-equal with `GFX_AURORA_WAIT_DRAWN=1`: tour 28 of 28 (twice),
  race 12 of 12. The shots' frames-a-second box (top right) is masked: it differs between any two runs. The traces and
  machine states are byte-equal: tour 3000 frames (179.5 MB of states), race 2600 frames (95.9 MB).
  Without `GFX_AURORA_WAIT_DRAWN` a few shots differed in the logo's fire only (1 or 2 of 28, a different shot in each run
  of this branch; two runs of the base matched). The fire's state, logged per frame, was the same in every run. It is
  the title module's .bss in guest memory, double-buffered, and `AURORA_TEST_LOCKSTEP` lets the game run a frame ahead
  of Aurora (gfx_aurora.c), so Aurora can read a buffer the game has already stepped again. That is a race in the test
  mode, not in this change. Telling texture writes is not involved (`GFX_TEX_WRITES=0` gave the same). Picture sums
  (`--compare`) include the frames-a-second box, so they differ between any two runs.

## Setting rows (native/setrows, 2026-11-16; the owner: choices that repeat across pages are one shared element)

`menu_setrow.h`: one look and one behaviour for every setting on every page, by pad, keyboard and mouse. A page lays
its list out (where each row stands, the focus, the slab under it, the scroll) and keeps its values with its program;
the row's look and what the buttons and the pointer do are the element's.

**The kinds** (the look is the one Options had, Direction D; sizes in 1080ths: a row 64 high, its label at 34, the
values at 30, the value parts 48 high with corners 6, a switch 76 x 40):

| Kind | Look | Left / Right | Held | A | Pointer |
|---|---|---|---|---|---|
| `MSR_SWITCH` (Off / On) | the green switch at the values' end | Off / On | no | flips | a click on the row flips |
| `MSR_CHOICE` (named values) | 2-6 values as segments, the chosen filled green (from the values' column; reaching back toward the label when they need the room); else the value between arrows | a value back / on, held at the ends | no (each value passed applies) | the next, round to the first | a segment chooses it; an arrow steps; a click on the focused row is A |
| `MSR_STEPPER` (numbers) | the value between two arrows, never dimmed (both only when it has one value) | a step; a fresh press at an end goes round (Right at the last: A's next, round to the first; Left at the first: its mirror `MSR_DO_PREV`, round to the last) | goes on and stops at the ends (a held repeat never goes round) | the next, round to the first | arrows step, an arrow clicked at its end goes round as a fresh press; a click on the focused row is A |
| `MSR_SLIDER` (an amount) | bar, knob, the value at the right | a step | goes on | nothing | the bar dragged |
| `MSR_RANGE` (a min..max pair) | one bar, two knobs, the span filled (green with the focus), "50 – 100" at the right; the end being set has the larger knob | the end being set steps; the program keeps low <= high | goes on | the other end ("Other end" on the control line) | either knob dragged; a click on the bar moves the nearer end; where the knobs meet, the one that can move is on top |

**The interface:**

```c
typedef struct msr_look { int kind; char value[64]; int on; int count, chosen; const char *names[6];
                          int first, last; float amount; float lo, hi; } msr_look;    /* the row now, from its program */
typedef struct msr_place { float x0, x1, y, label_x, col_x, value_x1; } msr_place;     /* where it stands */
void msr_draw(const msr_place *p, const char *label, const msr_look *lk, int focused, int end, int hit_base,
              float a, msr_drawn *out);              /* hit ids hit_base + MSR_HIT_*: rows MSR_HITS (16) apart */
int  msr_keys(const msr_look *lk, int *end, uint32_t pressed, uint32_t repeat, msr_act *out);  /* 1: the row's */
int  msr_click(const msr_look *lk, int part, int was_focused, int *end, int *drag, msr_act *out);
int  msr_drag(const msr_look *lk, const msr_drawn *d, int *end, float x_efb, msr_act *out);
const char *msr_ok_word(const msr_look *lk);  int msr_changes(const msr_look *lk);         /* the control line */
typedef struct msr_source { void *user; int (*look)(void *, int row, msr_look *);
                            void (*step)(void *, int row, int end, int step);           /* -1, +1; 0 a switch flips */
                            void (*amount)(void *, int row, int end, float amount); } msr_source;
void msr_do(const msr_source *s, int row, const msr_act *a);   /* the act through the page's program */
```

A page's use: fill `msr_look` from its values, `msr_draw` each row in view, `msr_keys` on the focused row's buttons
(it returns 0 for what is the page's: Up, Down, B, ...), `msr_click` / `msr_drag` for the pointer, and `msr_do` with
the page's `msr_source` (A's "next, round to the first" and its mirror `MSR_DO_PREV` are walked as steps, a segment
as steps to it).

**A stepper goes round at its ends** (0.7.2, a player's request: "wrap around to the beginning instead of having to
scroll through all 90+ laps"): the rule is the element's (`msr_keys`, `msr_click` `round_at_end`): a fresh Left / Right
press, or an arrow clicked, at a stepper's end gives A's act (`MSR_DO_NEXT`) at the last and its mirror (`MSR_DO_PREV`)
at the first; a held repeat stays a step, which the page holds at the end. So every page whose rows run through
`msr_do` has it with no code of its own (Practice's mode parameters, a mode's Laps "By course" -> 1; RACE's Laps 99 ->
1; Options; Time Attack; Grand Prix). The pages that run acts themselves handle `MSR_DO_PREV` as A's mirror: the
custom lobby rules send it over the link (`MO_STEP_PREV`, net_lobby.cpp `StepRow`: Laps' Unlimited <-> the most, a
name past the most <-> the least), the emblem import's eraser brush walks it through `msr_do`. Choices, sliders, ranges
and switches are as before.

**Its users:**
- Options (menu_options.c): every switch, choice and slider; its text field (the racer name) and its actions (Set up
  in the game, the controls, Reset) stay the page's own rows. Pictures equal before and after (wincheck shots of
  DISPLAY, GRAPHICS with the slider focused, SOUND, CONTROLLER, GAME: 0 pixels differ in the panel).
- Practice (menu_practice.c): the mode's rows (the mode picker's), the Course and Machine rows (choices of many).
  Practice took Options' look: rows 64 high (were 60), labels 34 (were 30); eight rows show (were nine), the rest
  scroll.
- Solo -> RACE (menu.c `race_row_*`): its four rows take the element's behaviour (the course and the machine choices
  of many, the laps a stepper 1 to 99, the CPU level a choice of four); the words stay that 3D page's. A on a row
  now takes its next value as everywhere (before: the press only).
- The Garage's SETTING (menu_garage_ui.c `setting_look`): the slider's behaviour (a step of 1, held it goes on and then
  by 3, the bar dragged to any whole value: no steps of 5 since 12-05; Y the default stays the station's); its look stays the game's own panel (BALANCE,
  the curve, the plate on the bar), a designed piece.

- The music picker's Shuffle (a switch) and Repeat (All / One, a choice) (menu_picker.c `setting_*`): the element's
  behaviour (Left Off / All, Right On / One, A flips; before, Left and Right both flipped) and its value parts at the
  row's end (`msr_draw` with no label and no hit regions: the list's rows keep their own labels and pointer). Same
  result as before on a scripted Shuffle (settings.json `shuffle` true in both).

**Not moved, and why:** the lobby's READY and CPU RACERS cards (menu_online.c) are votes played as cards (the
lobby's design A), not setting rows.

**One term per setting** (the owner's rule), the sweep across the pages:
- Practice's "CPUs" (how many) beside a mode's "CPU racers" (Off / On) were two rows for one thing: now one stepper
  "CPU racers": Off, 1, 2, ... the racers the mode states less the player (Off only where the mode has a CPU choice;
  the race with no mode and the modes with `cpus on` go 1 to 29). The lobby's card says CPU RACERS too.
- A mode's "Machine setting from" and "Machine setting to" (Quick Play's) are one range row "Machine setting"
  ("100 – 100"), the lobby rule's term (custom lobby setup's "Machine setting 80 – 100").
- A choice's values show capitalised as every other value (Quick Play's Stats: GX Unleashed, F-Zero GX+, Stock,
  From file; the stat pack's own word `file`, the host's pack file, reads "From file": native reads no pack yet, so
  there is no file's name to show). The mode's words in its package are unchanged (app_modes.cpp `ChoiceWords`).
- Already one term: Laps, CPU level (Novice / Standard / Expert / Master on RACE, Practice and the modes), Course,
  Machine, Mines respawn, Boost from the start, Finish limit. The Garage's SETTING is a station's name (the game's
  word), not a row label.

## The mode picker (native/setrows, 2026-11-16)

`menu_modepick.h`: the modes the program lists (menu.h `menu_modes_*`: the race with no mode, Quick Play's set, the
player's .fzmode files) as one list under BUILT-IN and YOURS, each mode's badge and about line, and the chosen mode's
rows handed to the caller as setting rows. Moved out of Practice as it was (the list, the slab, the headings, YOURS'
None, the scroll, a file just opened chosen). New: a spicy mode (one with a `badge`) has a small amber dot on its row
and its title in the badge's amber (as the lobby's cards; a badge that says more than the name stands after it as a
chip).

```c
typedef int (*mmp_allow)(const menu_mode_row *row, void *user);   /* a caller's filter (NULL: every mode) */
void mmp_init(mmp_picker *p, int hit_base, float view_h, mmp_allow allow, void *user);
void mmp_enter(mmp_picker *p, double now);        /* the program scans the Modes folder; the list read */
int  mmp_changed(mmp_picker *p);                  /* the program's list changed; 1: moved to a file just opened */
int  mmp_move(mmp_picker *p, int step, double now);  void mmp_select(mmp_picker *p, int i, double now);
int  mmp_mode(const mmp_picker *p);               /* the program's index (menu_modes_*, app_modes_race), -1 none */
void mmp_unselect(mmp_picker *p);                 /* no row has the cursor (the caller's mode is none of the list's) */
void mmp_note(mmp_picker *p, int i, const char *note);   /* words under row i's name (warn tone, 4 lines at most) */
const menu_mode_row *mmp_current(const mmp_picker *p);  int mmp_hit(const mmp_picker *p, int id);
void mmp_draw_list(mmp_picker *p, float x0, float y0, float x1, float y1, float fold, float a, int focused, double now);
float mmp_draw_head(const mmp_picker *p, float x0, float y0, float x1, float a);   /* name, badge, about */
/* the hand-off: selected -> its rows, as setting rows (menu_setrow.h) */
int  mmp_rows(const mmp_picker *p);
int  mmp_row(const mmp_picker *p, int k, char *label, size_t n, msr_look *out);
void mmp_step(mmp_picker *p, int k, int end, int step);  void mmp_amount(mmp_picker *p, int k, int end, float amount);
extern const msr_source mmp_source;               /* a list of the mode's rows alone (user: the picker) */
```

A caller holds its own `mmp_picker` (several may stand at once over the one list), draws the list in its panel and
the head over its rows, lays `mmp_row` rows in its own list beside its own (Practice: Course, Machine, START), and
starts what it starts with `mmp_mode()`. Later callers: custom lobby rules, Quick Play queues (a filter: the
built-ins), Time Trial and Series. The values are the program's per mode for the session (app_modes.cpp), so a mode
set up on one page is set up on the others.

**The program's side** (app/app_modes.h): a mode's rows are made once at its compile (`MakeRows`): each parameter,
the machine setting's two ends found as Practice finds the CPU choice (the number parameters whose values move the
terms `machine-setting` and `machine-setting-high`) and shown as one `APP_PARAM_RANGE` row where the low end stands,
and the CPU racers (`APP_PARAM_STEPPER`) where the mode's CPU choice stands, else last. `app_modes_param_step(i, k,
end, step)` takes a range's end; `app_modes_param_amount` a range end's drag. The hooks stay C functions of app_menu.c
(the Windows calling convention: app/README.md "Calls through a pointer into a host unit"). What START races is
unchanged: the same values, the same `app_modes_race`.

**Checked:**
- Practice races as before (Linux, scratchpad practice/mrun.sh, the menu script in/ko20.menu: Knockout, First cut
  45 s -> 20 s by the row's Left, START; 4200 frames, 2256 live steps, seat 26 cut at step ~1804): the base build
  (native/dev 46642d63) and this one give byte-equal trace.csv, trace.csv.states and the mode trace.
- Windows RTX (wincheck, hidden, muted): the pages before (menu-dev 46642d63) and after; a range held (Machine setting
  100 -> 53 by a held Left, A, the high end to 99), the CPU racers held down to Off, both on the menu's repeat.

## Presets (native/presets-own-mode-ui, 2026-11-20; the owner: "Lobby settings in custom lobbies and practice need saveable presets")

`menu_presets.h` (`mps_*`): one shared element for a page's presets, a named set of its settings (the mode it names, the
mode's values, the page's own settings), on Practice, NEW LOBBY and Edit rules. The smallest version (owner
2026-11-20): save, load, delete; no rename.

- **The PRESET row** (`mps_head_draw`): the head of a page's left panel, above the modes: "PRESET" in the faint caps
  (the mode picker's heading's face, size and place), one row as a mode's row (56 high, the UI face at 32), the
  editor's hairline under it. Its value: "Default" (the page's settings equal its Default), the preset's name (white),
  "Custom" (none). It is the display and the pointer's target (the pointer's look, a click opens the sheet); the stick
  never goes onto it (phase 1's Up from the first mode passed over the modes and so changed the chosen mode, which a
  save would then have kept): **pad Y (or its key) opens the sheet from anywhere on the page**, "Presets" beside Y's
  glyph on the controls line (a click there opens it too). Y is nothing while a text row is typed or the course cards
  or a picker show; while the sheet shows Y is its Delete.
- **The PRESETS sheet** (`mps_open`, `mps_update`, `mps_draw`, `mps_draw_controls`, the pointer's `mps_hover` /
  `mps_click` / `mps_pointer`): in the settings' place (Practice: the right panel; the editor: panels 1 and 2 together,
  as the course cards), the left panel staying. "PRESETS" (display, 34) and two surface buttons Save and Done; the list,
  rows 64 (a real scroll bar when longer): Default, then the presets by name (34), at the right end the mode each
  names (30, secondary), "Changed" or "Missing" in the warn tone (Missing: the row dimmed, it cannot load). The focus
  is a Raised slab; the preset the settings equal has the green tick. Save: a name field in the first row's place
  ("Name", the preset in use's name in it, selected: typing replaces it), typed by the keyboard or (a pad's X) the pads' keyboard; Enter or A saves
  (the same name again replaces it; a name the store refuses keeps the field open, no words), Esc or B the list back.
  Controls: A Load, X Save, Y Delete (held 0.8 s, the fill as the Replays page's), B Done; with the pointer a click on
  a row loads, the buttons, Y's hint held deletes. No question box, no sentences.
- **The store** (`mps_store`, menu_presets.c, over the program's hooks in menu_presets.h: app/app_presets.cpp, a page's
  folder Documents\Piconet\Presets\Lobby or \Practice, NAME.fzpreset): a page gives an `mps_page` (its body now,
  its Default's body, Default's mode, a preset's state, a load) and each frame a key that moves when its settings may
  have changed; the rows and the one in use are worked out again only when that key or the store's rev moves (never
  every frame): the page's body compared as a string with the Default's and each preset's. Rows: Default (its mode
  the Default body's "mode": "Race" on Practice, the server's first official mode in a lobby), then the store's by
  name. State: a preset with "modeFile" is Missing when no file of YOURS has that name (menu_mode_row .file), Changed
  when it has another hash (`mps_file_state`); without one, a lobby preset whose mode the server's mode row does not
  name, or a Practice one whose mode is not in the program's list, is Missing. `menu_presets_scan` when a page with
  presets opens. Without the store's hooks: Default alone, Save does nothing.
- **Practice** (`ps_*`, menu_practice.c): the body `menu_practice_preset(mode, course)`, Default
  `menu_practice_preset_default(course)` (the course is no difference), the key the mode, the course, the rows' rev
  and the program's list's. A load: `menu_practice_preset_apply`, then the list's cursor on the mode it returns, the
  rows read again, the course it returns.
- **A lobby** (`ls_*`, menu_custom.c): the body is the link's `menu_online_preset`, Default `menu_online_preset_default`,
  the key a hash of the editor's rows, its mode, file and served mode. A load: a body with "modeFile" sends
  MO_ACT_RULE_MODE_FILE with that file's path (menu_mode_row.path) first, then MO_ACT_PRESET_LOAD with the body;
  Default is MO_ACT_PRESET_LOAD of the default body; the rows read again and the list's cursor on the editor's mode. A
  refusal is the editor's mode note (on the mode's row: "Custom lobbies").
- MENU_PRESETS_TEST=1 (`mps_test_source`): a made-up list per page in memory (Default; Friday Knockout, Knockout;
  Death Race 29; Tick Tally short, Tick Tally, Changed; League night, Crown; Old ladder, Pit Duel, Missing; Friday
  Knockout in use), nothing stored, a load lays nothing on the page.
- **Pointer ids** 0xB000-0xB1FF (the row 0xB000, Save 0xB001, Done 0xB002, the field 0xB003, the sheet 0xB004, hints
  0xB010.., the rows 0xB100 + row). Log lines "menu presets: ..." (the sheet opened with its rows, name, mode and
  state; closed; loaded, saved, deleted; "PAGE: the page's settings are Default / Custom / "NAME"" each time the PRESET
  row's value changes), "menu: Practice: preset ... laid", "menu: Practice: START: MODE on course N: BODY" (the
  settings raced, as a preset holds them), "menu custom: preset ... loaded", "menu custom: the modes' cursor on ..."
  (each time the cursor follows the link's choice).
- **The lobby's page under Edit rules** is not drawn (menu_lobby.c `ml_draw`): its title and its left column stood
  where the editor's title and panels stand, the lobby's name under EDIT RULES and the column's edges beside the
  editor's (seen 2026-11-20 at 2560x1440).
- **Checked** (2026-11-20, native/presets-own-mode-ui on native/presets-own-mode 7981c0ef, protocol b8f4e8b; logs in
  ~/projects/presets-own-mode/evidence/ui, pictures in ~/projects/presets-own-mode/stills/final):
  - Practice (Linux, headless, menu scripts): Knockout with Race length and First cut changed and course 3, saved as
    "Friday KO"; Quick Play then the preset loaded: Knockout on course 3, the row "Friday KO"; a value changed:
    Custom; Default loaded: Race, Default. A second program listed it (Presets\Practice\Friday KO.fzpreset), loaded it,
    saved "Spare" and deleted it by Y held (the file gone), saved "friday ko" over "Friday KO" (one file, replaced,
    the inner name the new one), START raced it (the START line's body). P-lines.txt.
  - A lobby (Linux, a local server): Tick Tally (YOURS) with Laps 1, Racers 29, Vote 5 s, Machine choice 30 s saved
    as "Tally night"; Quick Play (the row Custom: the lobby settings still differ); the preset loaded: the link's
    "sends" equal to those before the save, the row "Tally night"; CREATE; START RACE: the server's "match m3: mode
    Tick Tally (558b84960324), 1 laps", the race finished, the lobby forming again (APP_RACE_AUTOPILOT=1; the server
    needs --allow-ai-inputs). Then the file changed (another default, hash faa7e35b) and zz-tally removed: the sheet
    "Tally night ... Changed", "Zed night ... Missing"; A on Missing nothing; Tally night loaded from the file as it
    is now (its hash faa7e35b, the preset's values over it), the row Custom (the hash differs from the saved one); an
    official mode's preset (KO night, Knockout) saved and loaded. L1-lines.txt, L2-lines.txt.
  - Edit rules (Linux): the cursor on Tick Tally (YOURS) as served (its hash), Racers 28 saved by SAVE RULES, KO night
    loaded there and saved (the lobby on Knockout), B to the modes and B again Cancel. E1-lines.txt.
  - A joiner without the file (Windows, 2560x1440, sceneload-rt-a20) in a Linux host's lobby on its own mode: the
    lobby's page and ALL RULES with the mode's name, about line, code and values as any mode's. J1-lines.txt.
  - Windows, a copy of the owner's data with the test modes: the refusals on their rows, NEW LOBBY on Tick Tally, the
    sheet with Changed and Missing, Edit rules (W1-lines.txt); paced (its own hidden window, so the script's mouse
    reaches it): Y while the Name row is typed opens nothing; a click on the PRESET row opens the sheet, on Save the
    field, "..." refused with the field kept open, a name saved, a click on a row loads, Done closes
    (W6-pointer-lines.txt).
  - Not run, read in the code: Y over the course cards and the pickers (the cards return before Y in `ed_update`, the
    course and machine pickers take the buttons before `prk_update`'s Y); nothing reads the Presets folder in a frame
    (the scan, the writes and deletes are app_presets.cpp's worker's, the menu reads its lists in memory).
  - Holding Up over YOURS (L1): the rows passed at the repeat's pace are not sent; the row the hold starts on is
    (the repeat's first wait is longer than the 0.15 s rest). The one file sent is read and compiled by the link in
    the act (net/, not measured here).

## Practice (native/practice, 2026-11-16)

Solo -> PRACTICE (`menu_practice.c`; the list from `app/app_modes.cpp` through menu.h's `menu_modes_*` hooks). The
owner's design (2026-11-16): Built-in modes and Yours, a mode's parameters where it allows them, the course and the
machine, rewind and save states, the mode's state restored by both.

- **The list.** Race (no mode: the game's own rules, laps and CPU level), then BUILT-IN: Quick Play's set from the
  protocol (quickplay.toml's normal then spicy: Quick Play, Knockout, Ghost race, Overdrive, Death Race, Crown), read
  at build time by `app/gen_modes.py` into gen/app_modes.g.h, as gen_courses.py does; then YOURS: every .fzmode in
  DATA/Modes (`--data`), by file name. Compiled by port/native/fzmode on a worker thread; the page takes a finished
  list at a frame (`app_modes_frame`). A file that does not compile shows with the compiler's first error and cannot
  start. A .fzmode opened with the program is copied into DATA/Modes (app/README.md "Files opened").
- **The settings column** (since native/setrows the mode picker's rows as setting rows: section "The mode picker").
  The chosen mode's parameters (Number and Delay as steppers, Switch as Off/On, a Choice of 2-6 as segments), the
  machine setting's two ends as one range, the CPU racers, then Course ("Mute City · Twist Road": track names repeat
  across venues; A or a click on the row opens the course picker with the mode's courses, Left/Right and its arrows
  still step: section "The course picker") and Machine (the Garage's builds, locked ones passed over). Values are kept per mode for the session
  only.
- **CPU racers: Off, 1 .. 29** (coordinator, 2026-11-16: Practice has no vote; native/setrows: one row). The choice
  that says a mode's CPUs (the quickplay modes' `cpu_racers` Off/Vote/Always, found as the choice whose values change
  cpu-fill) and Practice's number of CPUs are one stepper: Off is the choice's Never value; 1 and up its Always value
  (Vote's when it has none) with that many CPUs, the racers the mode states less the player at most (29). A Vote
  default starts at the most. A mode with `cpus on` (no choice) and the race with no mode go 1 to 29.
- **START** races it through `app_race_ask` with the mode's match start (setup.mode), its CPU seats (cpu-fill Never:
  none; else the CPUs row's number), its laps (`fzmode_laps_for`) and
  the rules it states (boost from the start, mine regeneration, finish limit, the machine setting's range). The match
  id is `practice-XXXXXXXX`. After the race, RETRY and NEXT race the same Practice again; Back returns to the page.
- **The core** (port/core, shared; recomp debt): a practice takes any mode (files_match.cpp; protocol formats.md
  still says a practice's mode must be `solo`: to update). A `solo` mode says the practice's words (rewind, pause,
  save, countdown); any other is raced under Practice's own (practice_session.cpp WordsOfTheRace). A practice's one
  player is never put out as gone (mode.cpp). The mode's block is in the game's heap, so the undo log restores it.
- **The stat pack.** A mode that names a pack (`stats "GX Unleashed"`; Quick Play's Stats row: GX Unleashed, F-Zero
  GX+, Stock) races on it, as online: `app_modes_race` asks the mode's terms for the pack (`fzmode_terms_pack`,
  ModeTerms.Pack) and the race's launch text carries it as a match start does (setup.stats; the launcher's
  PracticeMatch.cs). The packs are the protocol's own files (protocol/packs/*.fzstats), carried as text
  (`app/gen_modes.py`, gen/app_modes.g.h) and read once on the modes' worker by the core's reader of a pack file
  (port/core `fzgx/stat_pack_text.h`: the launcher's StatPackText.Read and StatPack.ToWire in C++; what a pack may
  hold is judged by the match start's own rules, files_stats.cpp). The log says each pack with its fingerprint
  (`modes: stat pack NAME (FILE), fingerprint F`: the files' own first lines state the same ones) and the race's
  (`menu: Practice: ... stats NAME`; the core's `stat pack NAME (F): N of its N values written`). A name no pack has
  stops the start ("Stat pack not found", the launcher's rule). **Open:** the Stats row's "From file" (the host's own
  pack file) has no file to name yet and races on the disc's stats (the owner's word wanted: where a player's own
  .fzstats lives).
- **Checked** (Linux, the mode trace and stcmp.py, scratchpad practice/runs):
  - Knockout, First cut 20 s: a straight run against a rewind of 550 steps at the pause: 2040 steps, 0 differ. The
    cut (seat 26 out at step 1804) is undone by the rewind and fires again at the same steps.
  - Crown: save at step 566, load later: 1665 steps, 0 differ.
  - Tick Tally (a custom mode, Yours): a rewind of 800 steps: 1576 steps, 0 differ; the award fires again.
  - No mode: Solo RACE on this build against the base build: trace.csv and .states byte-equal; Practice's Race
    against the base's Solo RACE: 1546 steps, 0 differ.
  - Windows GPU (wincheck practice-shots-2, PASS): the page with Built-in and Yours, Knockout's parameters, Tick Tally,
    a Knockout practice race.

## The pause menu (native/pausemenu, 2026-11-15)

The owner: "Study how the game pauses and pauses the race while not breaking effects, then use that to build our own
pause menu that also allows us to rewind without any breaking artifacts." For Solo's race and any practice (the core's
practice: Solo's RACE is one). Over a race of the lobby (native/onlinerejoin) the race never stands: the same menu in
a live form, CONTINUE and LEAVE RACE, no timeline, the race going on beneath it (app/README.md "Leaving a running race
and rejoining it").

**What it is.** START in the race (or the window's Esc) pauses the core's practice the way it always did; once the
core says it stands paused (app_core.h `app_core_practice`), our menu opens over the standing picture: CONTINUE,
RETRY, REWIND, MUSIC, QUIT, with the rewind's timeline along the bottom (MUSIC, music-0731: Music On / Off, a switch,
its value On or Off after the word as the STATS line's; A flips it, Left Off, Right On, and the menu stays up; the live
form has CONTINUE, MUSIC, LEAVE RACE). The game's own race pause offers Continue, Retry,
Settings and Quit (fn_1_2EBB8's flags 0x2029, the names read from a RAM dump); we keep its choices and add REWIND. Settings (the game's machine-setting screen) is left out:
our Options page is a page of the menu over the demo, whose view hook moves the race camera, so showing it over a
standing race is not cheap.
- Files: `menu_pause.c/.h` (drawing, buttons, pointer), `app/app_pause.c` (the program's side: the core's seek and
  resume, the pad, quit and retry), `app/app_core.cpp` (the bar as the core tells it; Host::ReplayScrub and
  Host::PracticeAsk answered), `app/app_pad.c` (`app_pad_press`: one press of Start for the game's next read),
  `app/app_direct.c` (the pad is the menu's while it is up: the game reads it at rest, so neither the stick nor Start
  reaches the core's own scrub).
- Look (Direction D): the race stays whole, with no veil and no shades (owner 2026-11-15, after a black veil over the
  whole race and then shades behind the rows and the timeline: "just remove it and make the menu like the main menu in
  which it's just light shading around the text"): the words, the timeline's times, the hints and the countdown figure
  get the main page's dark backing hugging each glyph (menu.c menu_overlay: the pause drawn once as the backing's mask
  between menu_gx_halo_begin and menu_gx_halo_end at MT.halo, then drawn; the track is left out of the mask); the rows as the main page's, right of the game's face board, the chosen one black on the green leaning
  plate (120 ms EaseOut glide), the others pure white and smaller; the timeline: the reach a white track at 28%, the
  race up to the moment shown in green, a white knob with the moment's race time over it (1'45"300), the reach's ends'
  times quieter, the save (D-pad right) a gold leaning mark. On REWIND the track grows 6 -> 12 and the knob 14 -> 20:
  the row and the bar are one piece. Opens 200 ms, shuts 150 ms; reduced motion: no motion. After CONTINUE the core's
  second of countdown stands as a figure (3, 2, 1) in the middle.
- Controls: Up/Down choose; A takes it; START or B continue. On REWIND left/right scrub (a press one step; held, from
  the race's speed at 0.25 s to eight times it a second later); L/R five seconds on any row; A on REWIND goes on from
  the moment shown. Mouse: hover takes the focus and rows click at the release (the shared hit test of mousehover:
  menu.c `menu_pointer_at`, `menu_hover`, `menu_click` route to it while it is up); the bar is a drag (scrub look: MENU_LOOK_SCRUB).
- CONTINUE: the core's resume (Host::PracticeAsk PracticeResume): its countdown, then the race runs on from the moment
  shown (a branch when it is earlier than the present). RETRY: the race's first moment (the race phase's first step,
  the countdown; the rewind stands one step on, `Rewind::Earliest`: a moment is shown by running the step before it,
  and until 2026-11-18 a resume from the first itself waited for ever, the race standing at its start) and on at once
  (PracticeResumeNow), when the rewind still reaches it; past the reach (over five
  minutes in), a race from the menu is handed back and asked again (the page after the race with RETRY taken,
  `menu_after_retry`). QUIT: a race from the menu hands back to the menu by the hand-back a finished race takes
  (app_step.c; the core resumes at once so its restores stop, unheard and with the pad at rest under the fade); a
  practice launch file ends the program, as the recomp's practice does. A RETRY that cannot be taken (past the reach in
  a practice launch file) is dimmed, its reason under the rows (`mpz_view.retry_off`), and A on it keeps the menu up.
- Tests: `APP_PAUSE_SCRIPT="F:WORD,..."` (app_pause.c: start, back:N, ahead:N, to:STEP, row:N, continue, here, retry,
  quit), `APP_PAUSE_HIDDEN=1` (nothing drawn: a rewound picture against a straight one), `APP_SHOW_LOG=1` (the moment
  and copy each frame shows), `APP_MOMENT_DUMP` / `APP_MOMENT_DUMP_DRAWN=STEP:PREFIX` (app_step.c: the arena after a
  frame's steps, or before them with the frame before drawn, live or standing).

**What the game keeps outside the rollback, and what a rewound moment shows** (measured: the whole arena at a moment
shown after a rewind against the same moment played straight, bytes where two straight runs agree; scratchpad
pausemenu/momdiff.py, grouped by port/facts/rollback-state.tsv's rows; Mute City, 30 seats, the AI driving):
- **Backwards (the common rewind)**: every byte of main.rel's .data/.bss and the heaps equal to the straight moment's
  but one task-manager time word (settled), before and after the drawing: the effects' pools, the burners, the
  cameras and their smoothing, the skid marks, the shadows, the HUD's state. The undo log puts back what the drawing
  wrote between steps as well (its entries are whole memory per step), so drawing-advanced state comes back too. Its
  picture (Windows RTX, lockstep) matches the straight picture of that moment (mean difference 0.00: bit-exact, pair-1200-back.png).
- **Forwards (a jump ahead, the knob dragged right, R)**: the core reaches it from the key below and runs the steps
  between again, as a frame's extra steps. Those ran only the tasks flagged for steps before a frame's last (filter
  1), so StageCalc's clock, the effects the last-step tasks move and the frame-count words lagged by the jump.
  **Re-derived:** a practice's or the replay scrubber's silent re-run (the core's mute word +492 at SILENT; never a
  relay's rollback) now runs the whole task list, as the step ran the first time (sim/sim_frame.c `whole`). What still
  lags is what only the drawing advances (the rollback list's "state only the drawing advances": heap blocks of the
  drawing's, the allocator's blocks, the effects' generator's drawing pulls, the frame-count words of the frame
  entry): measured, the picture after a 2 s jump ahead differs from the straight one in 0.36% of its pixels, the
  burner flame's flicker only (crop-1320.png). It clears as the race runs on (0.29% three seconds after the resume, the
  same flame). A frame's drawing cannot be run for steps that are not drawn; the undo log keeps no after-images
  (Restore erases its entries), so a way forwards without running steps again does not exist in the core today.
- **Not put back, by design** (presentation the game also keeps running in its own pause): the sound manager and the
  voices (OUT); the HUD's slides, lap highlights and sprite pool, the face board (they animate on while standing, as
  in the game's pause); rumble (held still while standing: app_input.c); the GPU's state.
- **Sound** on resume: the race's sounds are let down while the race stands (app_sound.c, native/pause) and come back
  over 100 ms; the voices ran on unheard, so nothing stale returns, and the machine sound task drives them from the
  new moment's machines; the music never stops. Measured over a pause, 5 s back, 2 s ahead and the resume (R2's
  WAV): no repeated 5 ms block, the largest sample step at the resume 7220 against 11793 while racing (no click).
- **High refresh**: a standing frame runs no step on (the core's runahead.cpp `steps == 0`: no pictures between), so
  the paused picture is the true one at 60, steady; a scrub forwards one step a frame gets its pictures between.

**Exactness** (Linux, headless, muted, lockstep, 2 laps, 29 CPUs, APP_RACE_SEED=7): paused at step 1566, back 300
steps (5 s), ahead 120 (2 s), CONTINUE from 1386: the core's trace (checksum, race clock) and machine states at every
step equal the same race played straight, 2108 of 2108 steps, 0 differ (the rollback tools' tcmp.py); 299 steps run
again checked against their first run, 0 differed; 180 resumed steps against the dropped line, 0 differed. The core's
practice test (with the new `Resume` checks) 49403 checks, 0 failed (built alone: the whole core suite needs the
protocol's generated headers in the tree).

**Recomp debt (port/core, shared):** `Host::PracticeAsk` (fzgx/host.h, default 0: nothing asked) and
`practice::Rewind::Resume` (practice.h), read in practice_session.cpp only while paused: the recomp's host asks
nothing, so the recomp is unchanged. The recomp could put its own pause menu on them.

Screenshots: scratchpad `pausemenu/` (pause-menu-*.png, pause-resume-countdown.png, pair-*.png: straight | rewound |
difference x4).

**The music skipped in the pause (owner, playing ff2dbf0d; fixed 2026-11-16, 58fe8bae).** Natively the undo log had no
memory "never rolled back" (its start line: "0 pages and 0 parts"): the recomp's frame routine writes that list into the
control block's +0x700 on entry every frame (image/routines/untracked.py `untracked_write`: the sound system's heap
with both ADX players and their stream and decode buffers, the sound manager's variables, the face board's heap and
variables, the file loader, the HUD's presentation words, the sprite pool, the rumble, the countdown movie's request,
the lap list's highlight), and the native frame never did. So every paused frame's restore (ShowMoment) put the ADX
players' state back and CRI wrote the same stretch again: a muted WAV of a 10 s pause matches itself at a 185.6 ms lag
with correlation 1.00 (racing: at most 0.59), while the AX voice log shows the music voices' play heads advancing
steadily (220.5 nibbles a 5 ms list): the ring's data repeats. Every native rollback did the same (online corrections,
the scrubber). Now untracked.py names its run-time addresses (its asm byte for byte as before, checked for both
forms), sim/gen_facts.py emits the list into sim_facts.h (SIM_UT_*), and sim_frame.c `sim_untracked_write` writes it
before every network hook (app_step.c): "286 pages and 25 parts never rolled back". Proofs (Linux, muted):
- the 10 s pause: best self-match 0.39 at 2 ms (no loop); the trace and states of the race equal the run without the
  list, byte for byte; 159 steps run again, 0 differed;
- forced rollbacks (m14, `debug.forceRollback` every frame, depths 1-20: 820 rollbacks, 6478 steps run again): 1198 of
  1198 steps equal the plain run's and the recording's, 7676 of 7676 trace lines equal the recomp's forced run
  (D:\FZero\rollback-rc\m14-forced-whole) and the build before's; the music under the rollbacks: the build before
  shows the loop (0.64 at 92.8 and 185.6 ms), now none (0.22, the plain run 0.20). The race's one-shot sounds still
  differ from the plain run's under forced rollbacks (sounds of a step run again are dropped: mute.py), as before;
- the image's Python tests could not run here (keystone missing); untracked.asm() was compared instead.

**The menu over the intro and countdown (owner; fixed 54f9b1ae).** menu_pause.c's state started with its closing
time and its clock both 0 until a practice told its first bar (the race phase's first step), so the closing fade read
"closed just now" and the whole menu (and a stray plate) drew over the course intro and the countdown. It now starts
closed long ago. Shots: scratchpad `pausemenu/intro-sheet-before.jpg`, `intro-sheet-after.jpg` (copies 1300-2000).

## The pause as stood steps (native/pausestep, 2026-11-16)

The owner: the practice's pause is the game's own pause, the step running every frame with only the race held, paused
frames ordinary steps that the rewind's reach and the recording keep. And (2026-11-16) a pause must never change the
race: the paused race equals the same race never paused, step for step with the stood stretch left out.

**How.** A paused frame at the front runs a step whose row stands (practice.cpp `Rewind::NextStands`, a `Frame` with
`stand` and `count`; practice_session.cpp `StandRow`): the row is the step before's with byte 1 = `STAND_MARK` 0x81
(the stick byte; 0x80 is "the AI drives", so no pad gives 0x81) and bytes 2-3 the countdown's frames left
(big-endian, 0 for the pause itself). Byte 0 (the buttons) is the step before's, so a press after the pause is "new"
exactly as straight. The step site (sim_frame.c `sim_frame_site`) stands when every seat's row in the ring is marked:
STOOD = 2, the simulation manager not walked, no simulation generator draw, no camera pass, **no mode run** (the mode
block, RUNS and its stamps stay), the race clock not counted. At the pause's first stood step the game's own SE stop
(`fn_1_A0C68`), and every live stood step the motor stop (`fn_1_F7578`), as the game's paused frames; neither in a
step run again (the mute words). The 1 s countdown is 60 stood steps, then the race runs. Scrubbing restores
through the undo log as before; a frame whose memory is not the front's runs nothing (it shows the moment first); a
resume from an earlier moment branches there and runs its countdown's stood steps from it. Stood steps count in the
reach and the recording (a 10 s pause: 600 steps of both).

Only where the race says so: `RACE_STANDS` (race block +112) is 1 for a practice whose host opts in
(`Host::PracticeStands`: the native program's yes, `APP_PRACTICE_OLD_PAUSE` set for the old rewind pause; the core's
default no, so the recomp is unchanged) and for a replay whose header says practice; 0 in every relay race. A row
that happens to be marked in another race never stands it.

**The running-step count.** `STOOD_STEPS` (CONTROL + 0xF80) is the number of steps before this one that stood: the
core writes it before every step from its ledger of rows (rollback.cpp `StandLedger`, `Rollback::WriteStood`), so a
rollback, a branch or a playback gets it right with no word in the undo log. Running steps = STEP - STOOD_STEPS
(sim_frame.c `sim_running_steps`), the step number itself in any race that never stood.

**What is held (so a pause never changes the race).**
1. The simulation generator's seed (`simgen`) and the step's frame counters (stepclock) come from the running-step
   count, not the step. A stood step writes the last running step's value, so the drawn sway matrix (M+0x14C) a
   respawn reads stays as straight.
2. `fn_1_36B10`'s phase update (`fn_1_3A330`) and `.bss 0x26B4C++` are skipped after a row-stood step
   (app-sites.tsv, `sim_row_stood`), as the game's pause returns before them.
3. Stood rows keep byte 0 (above), so the next step's "newly pressed" reads are equal.
4. No mode run in a stood step: RUNS and the stamps are held.

**What still differs after a pause, and why it is not held** (whole-arena diff: two straight runs at step 1400 agree;
the same moment after a 659-step pause, step 2059, differs only in these). Display buffers, the GX FIFO and hardware
registers, the locked cache's graphics and frame-buffer records (drawing); 361 KiB of heap that is sound (the driver's
PCM cells 0x804DD7C0 and 0x804E9940, the AX allocator's reverb blocks 0x80574C40.., decayed in the silence); main.dol
0x8015D000-0x801A6xxx (AX, mixer, ADX, the sound manager); sound managers 1/3/4/5 and the rumble byte; the sound
driver's frame count (.bss 0x6F640) and its copy (.bss 0x50), +659 exactly, read only for the main loop's delta .bss 0
(equal, 1); .bss +8 (the FIFO's free space); the window's step-numbered words (the step, FINAL_STEPS, +492,
END_OFFICIAL, the checksum and input rings by step), SOUND_COMMANDS and STOOD_STEPS; the task manager's settled
words. Two the race could read, both decided: the effects' generator .data 0x1D628 (presentation: the effects and
the TV cameras' pick; no machine's step reads it and it differs between two games every step already: raceview.py,
sim/README.md) and R+0x14A4 (frame-count-dummy: overwritten every frame by fn_1_37AA8's `now`; its step reader
`dummy_count_up` fn_1_2C768 returns at once unless the mode is 0x29, Time Attack's check). R+0x1498, the game's paused
time sum, is not added to by ours: nothing reads it (fn_1_37AA8 writes it, fn_1_3A2C4 clears it).

**Side by side: fn_1_37AA8's paused branch and the stood step.**

| Part | The game's pause | A stood step |
|---|---|---|
| System manager | runs | runs |
| Simulation manager (every task) | skipped | skipped; the step site runs: the mute words, the stand test, STOOD 2, stepclock (held), the step word +1, the core's hook (rows, undo log, line); no simgen, camera pass, walk or mode |
| Replay catch-up | skipped | never ours |
| Race clock, lap times | not counted | not counted |
| SE stop fn_1_A0C68 | once, at Start | once, at the first stood step (live) |
| Sound restart fn_1_A0D20 | at the resume (fn_1_33A20) | at the first running step (live) after the stop, a jump's too (RETRY's seek and its resume at once; retry-1, 12-09) |
| Motor stop fn_1_F7578 | every paused frame | every live stood step |
| R+0x1498 += paused time | yes | no (no reader) |
| R+0x14A0 = now | yes | yes |
| Draw manager, camera_update, HUD, fn_1_9A770, 2D layer | run | run |
| fn_1_36B10 update, 26B4C++ | returns before them | skipped after a stood step |
| Menu | fn_1_2FAA0 | the host's pause menu |
| Frame counters 0x801A66A0.. | run on | held per step (stepclock), the main loop's +1 a frame as ever |
| Resume | rule bit 2 cleared, next frame runs | 60 stood countdown steps, then running steps; from an earlier moment a branch first |

**Proofs** (Linux, APP_RACE_SEED=7, 2 laps, scratchpad `pausestep/`; build b2, and b3 with the sound restart below: the
pause at 1000 to 1600, the 10 s pause with a rewind and its recording's playback run again on b3, equal as on b2):
- A pause at script frame 1000, CONTINUE at 1600 (659 stood: 599 + the countdown's 60) against the straight race:
  5326 of 5326 steps equal (checksum, race clock, states) to the race's end, the stood stretch left out
  (`stcmp.py`).
- The 10 s pause with a rewind (pause 1000, back 100 at 1700, continue 1710): 658 stood; 5326 of 5326 equal; 10
  steps run again, 0 differed. A rewind 600 back that branches into the running part: 5065 equal; 300 run again, 0
  differed.
- That race recorded and played back: 6214 of 6214 steps equal to the recording's checksums; the trace equals the
  live run's (6215 steps, 658 stood).
- Races that never stood, native against the recomp on the same inputs, 0 differences: m102 (5140 steps), m0p1 (5051,
  a practice with RACE_STANDS 1 and no pause), m27 (5397), r4 (665), m93 (9064), m35 (9014), m103 (8544, the recomp
  trace's length), m14 (1199). Older replays against their own checksums, 0 differed: m102, m27, r4, m93, m35, m14,
  and practice-24a01485 (2192 steps, a practice header: RACE_STANDS 1).
- port/core/tests/test_practice.cpp `TestThePauseAsStoodSteps`: stood steps at the front grow the reach, the
  countdown counts 60 to 1, a branch on a resume from earlier, a frame away from the front runs nothing, Start in
  the countdown stands again, `Resume(true)`.
- Sound (muted runs, the WAV the program writes; Settings' Music Volume and Sound Effects Volume set apart, scratchpad
  `pausestep/wavfx.py`): music alone, the paused run equals the straight run sample for sample over the whole 63.3 s
  (the music plays on through the pause and the resume as if nothing stood); race sounds alone, they stop at the
  pause (largest sample step 583 there, the race's own up to 13667: no click), stay silent through it (level 1
  against the straight run's 1642), and come back at the resume at the straight run's level for the same race moment
  (1200 against 1193 from 0.25 s on; largest step 460 there). The first build had no restart: the race sounds stayed
  shut after the resume, since fn_1_A0C68's stop closes the sound manager's channels and only the game's resume
  reopens them (`fn_1_A0D20`, which fn_1_33A20 calls: .bss 0x6F244 = 1, 0x6F240 = 0, bit 0x80 off in .bss 0x6F2C8's
  four words). sim_frame.c now calls it at the first running step after stood ones (live only).
- Shots (Windows, wincheck `ps-menu`, scratchpad `pausestep/wc/ps-menu/sheet.png`): the menu over the stood race with
  the reach growing (copies 2850-3000), 100 steps back (3050-3100), CONTINUE's branch and the countdown (3150-3250),
  the race running on (3300-3550).
**Recomp debt.** A practice recording with stood rows **cannot be played back by the recomp** until this is paid:
the recomp's image does not stand on the row mark, so it would run those steps as racing ones and leave the
recording at the pause. Today the recomp records no such row (its host's `PracticeStands` is no). What it needs:
- the image's step site to stand on `STAND_MARK` in every seat's row when `RACE_STANDS` is set, with no mode run
  (memmap.py lays out RACE_STANDS, STAND_MARK and STOOD_STEPS; nothing in the image reads them yet);
- the image's stepclock and simulation generator seed from step - STOOD_STEPS (hold 1);
- the fn_1_36B10 update and 26B4C skip after a stood step (hold 2: a site in the image, as app-sites.tsv's row);
- the SE stop at the first stood step, the motor stop at every live one, and the sound restart (fn_1_A0D20) at the
  first running step after them;
- then its host's `PracticeStands` yes.

## The volume mix (native/music, 2026-11-15; the owner: "settings for audio balance for music and SFX")

Options > SOUND: **Master Volume**, **Music Volume**, **Sound Effects Volume** (0-100 in fives, sliders that repeat
held, applied at once), then Other racers' sounds as before. Kept in settings.json: `gameVolume` (the launcher's key,
kept for Master), `musicVolume`, `effectsVolume` (native's own, 100 when absent). Master was "Volume": the label is
swept (OPTIONS.md, this file).

- **Master** is the output stream's gain, as before (Dolphin's CubebStream::SetVolume way: linear).
- **Music and Sound Effects** (app_sound.c `app_sound_set_mix`) are mixer gains, linear like Master's, through the hook
  the menus' race-sound gate already uses (`nax_voice_gain`): a voice playing inside one of the two ADX players' ARAM
  buffers is music, every other voice of the game (the Sega driver's) is an effect, with the gate's level over it. The
  host's own players (the Garage's Feather, the demo's picked track and everything the music engine plays) take Music
  Volume as they mix. Each level ramps over 10 command lists (50 ms). Only the buses hear it: the PBs written back are
  the game's own, so no state of a race changes at any level, and at 100/100 the mix is the console's to the bit.
- **No Voice Volume.** The announcer is not a stream: its lines are sequences of the Sega driver (commands 0xA906xx00
  places, 0xA907 numbers, 0xA913/0xA914 the pilots' names: sound.c fn_1_A5244, fn_1_A52B0, fn_1_A50C8), and the packs
  that hold them hold the race's effects too (`/snd/normal_se/PACK1.bin` serves sequence banks 06 07 08 09 0A: the
  announcer's 06/07 beside the race's 09; PACK2 13 14 10 11 12 15). Telling a driver voice's sequence apart needs the
  driver's voice-to-sequence link (fn_80068EB4's sequencer), not a buffer test like the music's; until that is mapped
  the announcer stays under Sound Effects (its row's line says so). The pilots' spoken lines in the story and the
  interviews are AHX streams on the second ADX player: they count as music.
- The demo picker's level bars read the mix after Music Volume: at 0 they stand still.

## The music library (native/music, 2026-11-15; the owner: "a playlist feature with music that stays consistently playing", "allow the user the ability to edit the music that plays in certain courses")

- **Catalogue** (menu_music.c, menu_music.h): every pickable track by its file's name on the disc, the name players
  know and its group (course themes, pilot themes, menus and modes, story). The BGM table's jingles are not in it.
  Custom music later adds entries.
- **Choices** are words (app_music.h): "" the course's own, a track's file name ("mutecity"), "@N" playlist N, "@all"
  All tracks (the catalogue as one playlist), "@fav" the favourites (as one playlist, in the order marked).
- **Store** (app_music.c over app_core.cpp): settings.json's `music` member: `shuffle`, `repeat` ("all" or "one"),
  `playlists` [{id, name, tracks}], `favourites` [tracks], `courses` {"course number": choice}; the demo's choice stays in `demoMusic` (the
  picker's key, a track's name before). Host memory only. Up to 32 playlists of 128 tracks. The edits
  (app_music_list_new/rename/delete/add/remove/move, app_music_set_course, _demo, _shuffle, _repeat_one) write the file
  at once; deleting a playlist sends every choice of it back to the course's own.
- **The engine** (app_music.c `app_music_frame`, called from menu.c's music step every frame, also during races, and
  once before each demo race's set-up: `app_music_demo_setup`, below):
  - the source: in the menu's demo the demo's choice, or with "The course's own" the demo course's own choice (so a
    course given a theme in COURSE MUSIC: the game plays it, section "Course music"); the title view keeps the
    game's title music. In a race (Solo, Practice, online) the host plays nothing: the game plays the course's music,
    the chosen one by the substitution (section "Course music");
  - a single track loops for as long as it is the source; a playlist plays its tracks in turn (Shuffle: a new order
    each time round, never the same track twice in a row at the turn), each through its loop twice (vgmstream's
    default) then a 4 s crossfade into the next; Repeat One keeps a playlist's track looping. A change of source fades
    over 1 s;
  - the source is the word, so a course switch that keeps it (the demo's playlist across every course) changes
    nothing that plays: never restarted, never dipped (the decks are mixed after the switch's fade);
  - tracks are read on a reader thread (one short-lived thread per file, app_disc_read is thread-safe), the next of a
    playlist as soon as one starts; the frame never reads the disc for music (the picker's old pick read 1.8-5 ms on
    the frame);
  - what the game would play is left out under the demo's MUSIC-tab choice by the races' set-ups (sim_demo_music_pick,
    the picker's way), and in the mixer while a preview is heard (app_sound.c `app_sound_game_music`).
  - The set-up must know the choice before it runs: the engine takes a turn at each title request of the demo
    (app_direct.c -> `app_music_demo_setup`: the program's first race, a course switch's, the demo again after a race
    of the menu's), for the view the menu asks then (the title's with Skip title screen off). The menu's own frames
    start at the first race's gate, after its set-up: until 2026-11-16 that set-up knew no choice and started the
    course's music, and the menu's first frame faded it out again under the chosen track (the owner: "it starts
    playing the course's music for a brief period then goes to the track I had set"). The track is read while the
    course loads and is on its deck at the menu's first frame.
  - `APP_MUSIC_LOG=1` (a test's, `app_music_log_frame`): each start and stop of the game's two music players and of
    the host's (the decks, Feather), with the frame, in every race's instance.
  - Proof (startmusic, 2026-11-16, lockstep, hidden, muted, `APP_MUSIC_LOG=1`, throwaway settings with `demoMusic`
    jamesmcloud_t; --demo-frames 500 for two course switches): Skip title screen on: no start of a game's music
    player in the run, the first player heard deck 0 with jamesmcloud_t at frame 120 (the gate is 118), each of the
    three set-ups "plays no music". The same with `@all` (mutecity first) and with the owner's kept course 9. Skip
    title screen off: the title's own music at the set-up (fn_1_A1588, adv_gc.adx), START fades it out and deck 0 is
    heard; no course music. A Solo race from the menu and QUIT (APP_PAUSE_SCRIPT): the demo's set-up after it plays
    no music, deck 0 heard at its gate. No `demoMusic`: as before, the game's player starts each course's music at
    its set-up. (Player 1 is the final-lap part fn_1_A2210 loads paused; it loads none when the set-up left the
    music out.)
  - Preview (app_music_preview, for the picker): the track on its own deck, the source's decks faded out and held
    where they are; ending it brings them back from there.
- **app_sound.c decks**: three host players (0 and 1 the source's, crossfading; 2 the preview's) with their own fade
  and an end (a playlist's track: its loop N times then silence), Music Volume over them.
- **Audio is not race state**: the engine reads the game's words and never writes a race's. Checked: a Solo race with
  its course given a track against the same race without, trace and states byte-equal (below, and section "Course
  music" for the game's own substitution).
- Proof (pl1, lockstep, hidden, muted WAV; a playlist of three short tracks as the demo's music, --demo-frames 1800):
  lightning_b, mutecity_b, rainbow_b and lightning_b again, each read in 0.6-2.8 ms on the reader thread, over four
  course switches; no 50 ms of the WAV under -27.5 dB from the music's start to the end (150 s).
- Proof (cm2, lockstep, hidden, muted WAV; a 2-lap Solo race, seed 1, course 1 given lightning_b, against the same
  race with no course music): the host played lightning_b over the game's course theme ("the host plays the source"),
  the two WAVs sample-equal up to the race's music and different after it; trace and states byte-equal (3439 lines).
  (The host no longer plays a race's music: section "Course music".)

## Course music (native/coursemusic, 2026-11-16; the owner: "The music feels hacked in ... if you pick for example, Outer Space on a course, then on the final lap when the music would change, it should play Outer Space 2. And the music list should only show Outer Space")

A course's chosen music is the game's own course music, given another theme at the game's own request: no flash of
the course's theme first, no host player in a race, and the game's machinery does the rest (the start, the final
lap's switch to the theme's second part, the pause, the fades, the finish and the results' music).
- **What GX does** (main.rel sound.c, the decomp 15729eaa):
  - `fn_1_A1DCC(course)` at the race's set-up (fn_1_395CC): the track from .rodata 0x437C[course] (the classic code's
    flags give 44 or 43; 0xFF and courses past 45 the cycle), the S_* volume words and S_TRACK (.bss 0x6EAC4) set, then
    player 0 started on the BGM table's path (fn_8004D18C) at its level (fn_8004BF0C).
  - `fn_1_A2210(course)` at the start (fn_1_39C60): .rodata 0x43B4[4*course] = {s8 final-lap track, pad, s16
    sequence}; player 1 loaded paused on the final-lap part, and the sequence sent to the sound driver
    (fn_80067898(se | 0xA8000000)); its callback fn_1_A04AC arms the switch (.bss 6F1E0/6F1E1) at the theme's own
    moments, again every few seconds. 6F242 = 1, 6F23C |= 0x20.
  - `fn_1_A24CC()` each frame (fn_1_A0978): with the leader on the final lap (progress +0x118 == laps - 1) and the
    switch armed: player 0 stopped, player 1 let go, 6F1E1 = 0, 6F23C &= ~0x20.
- **The themes** (bgm.py over the split's main.rel; app_music.c `bgm_names`): part 1, part 2, sequence:

  | Theme | Part 1 | Part 2 | Sequence |
  |---|---|---|---|
  | Mute City | 25 | 26 | 0x600 |
  | Casino Palace | 4 | 5 | 0xF00 |
  | Sand Ocean | 41 | 42 | 0xA00 |
  | Lightning | 20 | 21 | 0x700 |
  | Aeropolis | 50 | 51 | 0x400 |
  | Big Blue | 27 | 28 | 0xD00 |
  | Port Town | 33 | 34 | 0x800 |
  | Green Plant | 13 | 14 | 0x900 |
  | Fire Field | 11 | 12 | 0xC00 |
  | Cosmo Terminal | 9 | 10 | 0xE00 |
  | Phantom Road | 35 | 36 | 0xB00 |
  | Outer Space | 22 | 23 | 0x500 |

  One part: the classic Mute City (44) and Big Blue (43), the story's redcanyon (37), bblue (2), story7 (47), story9
  (48) (and Lightning on story course 41). Courses 22 and 30 take the cycle (0xFF): their music is never substituted.
- **The substitution** (app-sites.tsv rows in fn_1_A1DCC, fn_1_A2210, fn_1_A24CC; app_music.c `app_music_race_*`):
  - `app_music_race_begin(course)` (fn_1_A1DCC, after S_TRACK = 255) chooses for this race: a theme, or a playlist's
    track. The log says "music: course N races to X, its final lap Y (asked for W; the game's own A, B)".
  - `app_music_race_part1`: the path and level index fn_1_A1DCC hands player 0 is the chosen part 1 when it is the
    course's own part 1.
  - `app_music_race_part2`, `app_music_race_seq`: fn_1_A2210 loads the chosen part 2 into player 1 at its level, and
    sends the chosen theme's sequence, so the switch comes at the chosen theme's own moment. A chosen theme of one
    part: player 1 is left unloaded and the course's own sequence goes out (its switch is left out, below).
  - `app_music_race_switch` (fn_1_A24CC): 0 when the chosen theme has one part, so player 0 plays on through the final
    lap. The log says the switch once a race.
  - Only the file, the ADX level (the sound heap) and the sequence in the driver's queue (main.dol, below the undo
    log) change. Every word the race keeps (S_TRACK, the volume targets 6F31C..6F328, 6F23C, 6F242, the armed flags)
    is written as without course music; S_TRACK, the handles and 6F1E0/1 are in the untracked list anyway
    (image/routines/untracked.py). Players in one online race may each hear their own.
- **A playlist as course music**: each race of that course takes one of its tracks (in the playlist's order, or with
  Shuffle any but the one before), leaving out the final-lap parts (they come with their theme) and the tracks that do
  not loop (the title's, adv_gc). The track plays as a theme: a course theme switches to its part 2 on the final lap,
  any other (a pilot's theme, a menu's) plays on through the final lap. A playlist with no such track: the game's own.
- **On a story course** whose own music has one part the game sends no sequence: a chosen theme plays its part 1
  throughout, as GX's own music does there.
- **Under the menus**: the demo race with "The course's own" is a race like any: the course's chosen theme from its
  set-up. A change in COURSE MUSIC for the course racing restarts its music (sim_demo.c `sim_demo_music_again`: the
  game's fade out, then fn_1_A1DCC again). Skip (the strip's Next) with a playlist as the course's music does the same.
  The strip says "NOW PLAYING · Course music" and the track (app_music.c `game_now`: the file the game's player has
  open, `game_player_file`: ADXT_StartFname copies its name into the handle at +0xB0; player 0 while it plays, player 1
  once the final lap's switch lets it go (unpaused, +0x72). Only with neither under way the track word S_TRACK,
  through the substitution, 6F23C bit 0x20 telling part 1 from part 2. Until 2026-11-19 the word alone, and without a
  course music choice the bit was not read: fn_1_A2210 writes the final-lap part's word at the start, so every race
  was named "NAME 2 (final lap)" from its GO, the owner's "it thought Sand Ocean lap 2 was playing").
- **The level bars** (Now playing's and the strip's: menu_picker.c `meter_step`) are stepped once a frame on one clock:
  the open picker's (`mpk_update`, the menu's clock), else Now playing's (`mpk_meter`, menu.c `s_rs_now`, which runs in
  races too). Until 2026-11-19 both stepped it while Course & Music was open: after a race the two clocks differ, the
  second read found the levels emptied and a time going backwards, the bars went to a value off the scale and stayed
  there for the session (no bars at all: the owner's "no visualizer"). A value off the scale is now never kept.
  `APP_MUSIC_LOG=1` also says the levels read once a second of reads (app_sound.c).
- **A change of source under the same track** (native/music-same-track, 2026-11-19; the owner: "Setting the music to
  "Each course's own" restarts the music if it's the same theme/playing the same track"). Before, every change of
  the MUSIC tab's source stopped what played and started the new source's first track: from a playlist playing Mute
  City to each course's own on Twist Road the host's deck faded out and the game's player started mutecity again from
  its start (fn_1_A1DCC), and back the other way the host's deck started it from its start too. Now one rule
  (app_music.c `source_set`): when the track the new source plays now is the track heard, it goes on where it is.
  - The host's track, under another host source (a playlist, a track alone) that starts with it: the deck plays on;
    the new queue starts from it (Shuffle: the one heard comes first), its loops counted as the new source's.
  - The host's track, under each course's own whose music it is (the course's own track, its chosen theme, or a track
    its playlist may give a race: `own_plays`): the host keeps it, looped as the game's would be, until the shown race
    changes (the next course's cut, the title, a race), the course's music is changed or Skip; then the game's
    request plays as at any change to each course's own (`sim_demo_music_switch`: fn_1_A1DCC with its fade in). The
    game's player only starts a track from its beginning, so the host keeps the stream rather than handing it over;
    meanwhile the demo race's set-up leaves its music out, as under any host source.
  - The game's course music, under a host source that starts with that track: the host takes it over where the
    game's player is. The read comes in first (the game plays on meanwhile), then on the shown race's frame the
    engine asks the player's place by the game's own ADXT_GetTime (fn_8004C164, `sim_demo_music_time`: the samples
    heard, the loops counted; its time mode held at 0 for the call, as ADXT_Pause does, so it only reads), the deck
    is started at that sample (app_sound.c `hm_seek`: the 64 blocks before it decoded unheard so the ADX predictor's
    history is the stream's) and both cross over TAKE_S (20 ms: the deck in, the game's music voices out of the mix,
    `app_sound_game_music`). The game's player is then faded out and stopped by `sim_demo_music_switch` as at any
    change to a host source, unheard; its voices stay out of the mix until it has stopped.
  - The race's memory: nothing new is written. The game's own calls are the ones any change of source makes
    (the fade out, fn_1_A1DCC at the hand-over), only later in the kept case; the mix is the host's.
  - Now playing: its key is the engine's word for the stream (`app_music_stream`: the host's track, kept through
    such a change; "own:COURSE:TRACK" the game's), so a track that goes on never opens the piece; its words (where it
    comes from) follow at once.
  - Log: "music: the source is now X: T goes on ...", "music: T taken over from the game's player at S s".
- **A course switch under each course's own** (native/music-own-keep, 2026-11-20; the owner: "If the music is 'each
  course's own' and I change the track, then the music restarts even if it's the same track when I change course",
  and "The music abruptly changing I think also makes the point in which the track changes more obvious, so what
  about a quick crossfade?"). Before, the demo's course switch is a plain cut (the scene load's void): the old race was
  freed with its player, so its music stopped at once, and the new race's player, started at its set-up behind (a race
  behind runs no stream: its player waits at its header), opened its track from the beginning about 50 ms after the
  cut. The same track restarted; another came in at full level after a gap (WAV: -65 dB for 50 ms at the cut).
  Now the host plays the switch's part (app_music.c `carry_ask`, the cut in `app_music_frame`):
  - once the next course's race is set up behind (`app_music_demo_setup` counts it), the track the shown race's
    player plays is read and taken over where that player is (`take_over`, as at a change of source), and kept
    (`E.keep` with `E.keep_own`: the race's own music runs on under it, its voices out of the mix);
  - the next race's set-up keeps its music in under each course's own (`sim_demo_music_pick` -1 for a race set up
    behind, and while the race's own music runs under a kept track): its own track, final-lap part and sequence, as
    without the host;
  - at the cut, the new race's player plays the same track (`game_now`): the host's goes on, never restarted, and goes
    on through every later switch to the same track; another: the host's out and the game's in over `OWN_CROSS_S`
    (1.0 s, one number to tune), the game's from its start as it would be;
  - a kept track over the race's own music ends when that music changes (the final lap's switch, a new choice in
    COURSE MUSIC, Skip), crossfaded the same way; the title view and a real race end it as before. A demo race never
    reaches its final-lap switch (no start: fn_1_A2210 never runs in the demo; 283 s of one demo race loaded no
    player 1), so that path is unproven in a run. If it ever comes, the switch is at the new race's own moment of its
    own stream, not the host's place: the crossfade covers it.
  - The race's memory: nothing new is written, and less than before for a kept track at a switch (its set-up's own
    music, as without the host, rather than left out and started late). Only the mix and the host's decks differ.
  - Now playing: the key is the host's stream word through the carry (`app_music_stream`), so a track that goes on
    never opens the piece; another track opens it at the cut with the new course's words.
  - Log: "music: the course switch's next race is set up behind: T ...", "music: T taken over ... for the course
    switch", then "music: T goes on through the course switch: course N's own music is the same track" or "music: T is
    the course's own music's no more (the next course is shown): crossfaded into the game's own, U, over 1.00 s".
  - Proof (mok-a1 against mok-b0, the same build without it; Windows lockstep, hidden, muted WAV, seed 1, --demo-frames
    1500, courses 21, 34, 35, 25; `APP_MUSIC_TEST_COURSE=34:tower` so course 34's own is course 21's track): cut 1
    (tower to tower): tower taken at 25.078 s, then heard 25.96, 26.97, 27.96, 28.96 s ... 55.99 s on, no jump or
    stall in the run, Now playing not opened; before: lightning at 0.28 s. Cuts 2 and 3 (tower to forest, forest to
    sand): crossfaded, deck 0.57 and the game's voices 0.44 halfway, the 50 ms levels across cut 3 -22..-30 dB (before:
    -65, -51, -45 dB). mok-a3: --demo-course 21 (every race Dragon Slope, its own tower, no choice): carried through
    both cuts, no jump. mok-f1: the D-pad's course to course 24 (given tower): carried, then 17000 frames of one race,
    no jump. mok-c2: a playlist source (All tracks): no take, the deck on through three switches, no jump, as before.
    mok-d2 against mok-d0: the title view (--title): no take; the title's music started again by each demo race in
    both (the game's own, sim_demo.h). The start check (11 switches, no choices): three of one venue (rainbow, tower,
    sand) carried, the others crossfaded; its Solo race as before (no music of the menu's at its GO).
- **Tests**: `APP_MUSIC_TEST_COURSE=N:CHOICE[,N:CHOICE...]` gives course N that choice for one run, not kept (for launch files that
  read no settings.json, --config). `APP_MUSIC_TEST_DEMO=F=CHOICE[,F=CHOICE...]` gives the demo that music at program
  frame F, as the MUSIC tab's choice does (`app_music_set_demo`; "F=" each course's own). `APP_MUSIC_LOG=1` says,
  once a second of the shown race, where the heard track is: the host's deck and the game's music player (seconds
  played, the loops counted), the one heard, and "a jump" or "a stall" against the line before.
- Proof (cm-rM against cm-r0, Windows lockstep, hidden, muted WAV, Solo 2-lap race on course 1, 6600 frames; course 1
  given meteor = Outer Space): trace.csv and its states byte-equal (5539 steps); the WAVs sample-equal up to 27.79 s,
  the race music's first sample. With course music: meteor from 27.79 s (-8.0 dB), meteor_b from 61.59 s, no mutecity
  or mutecity_b in the mix (scratchpad adxin). Without: mutecity at 27.79 s, mutecity_b at 73.18 s (each theme's own
  sequence times its switch).
- Proof online (n2, n3; two Linux programs on a local Online.Server, 8 bots, testLagMs 60; A with
  APP_MUSIC_TEST_COURSE=1:meteor, B without): per-step checksums 0 of 6803 (n2) and 0 of 6956 (n3) different, the
  core's states (core-trace.csv.states) 0 different, no desync in the server's log. n3 forced rollbacks on A every step
  (debug.forceRollback, depths 1-20): 30812 re-runs, 36 rollbacks across the leader's final-lap step (1994); the switch
  still came (61.3 s) and A's WAV has meteor from 28.54 s, meteor_b from 62.34 s, no mutecity; the race finished.

## Replays (native/replays, 2026-11-16)

The main page's REPLAYS opens the player's replays; a replay plays over the menu's world like a race, and B brings
the page back with the demo behind it. The behaviour is the launcher's 0.6.5 Replays page, ported (no .NET).

- **The list** (`app/app_replays_list.inc`, C++ inside app_core.cpp): the launcher's ReplayFile.Listed,
  ReplayWords, ReplayDates, Replays.Racers and ReplayIndex in C++, over the core's own readers (fzgx::ReplayInfo,
  fzgx::mode::Read, fzgx::courses, fzgx::observer::MachineName). One worker thread reads the folder, deletes and
  renames. The frame thread never waits: the page opens at once on the last list and fills in when a read finishes
  (`menu_replays_get` swaps in the newest list). The index is `data/cache/replay-index-native.json` (FORMAT 2,
  raised whenever a row's words change). It is the launcher's idea in its own file. Each entry holds a file's path,
  length and write time, its row and its results lines, so a folder of known files reads in about 1.5 ms.
  The log says `replays: N replays in FOLDER, read in X ms (list V)`.
- **The page** (`menu_replays.c`, PAGE_REPLAYS in menu.c, Options' flat 2D in 1080ths):
  - Tabs ALL / RACES / PRACTICE with counts.
  - The list, newest first, in date groups (Today, Yesterday, Earlier this week, ...). Each row has the track, the
    venue, laps, mode and stat pack, the racer it is seen from with their paint and machine, the place "of N"
    (KO in red), the time, and when.
  - On the right, the chosen replay's details: the track, its words, the results (the recorder's line kept when it
    is further down), and the file's name, length and date.
  - Controls: up/down (with repeat), left/right a page, L R tabs, A or a click on the chosen row Play, X Rename (the
    keyboard types at once; the pad opens the on-screen keyboard), Y held 0.8 s Delete (the plate fills red),
    Z Show file (Explorer with the file selected, never on a hidden run), B back.
  - Rename refuses names a file cannot have and names already taken, with a line in the page's notice.
  - The display face has capitals only, so the track title is upper-cased.
- **Play** (`app/app_replays.c`, app_direct.c `app_replay_ask`, app_core.cpp `app_core_replay_begin`):
  - The demo hands back. The core is entered again from the boot's state, as Online's race is, with the launcher's
    playback launch text (the player's settings, bundle, replay {file, otherSounds}). The emblems come from the
    replay's own match.
  - The race camera is not kept for the menu after a replay.
  - The core's scrubber and spectator controls run it from the game's pad (spectator_frame.cpp): A pause or play,
    the stick scrub, L/R held four times the race's speed back or on, the D-pad's left/right the racer and up/down
    the camera kind, X the leader, Y the closest battle, Z the view (Observer, Game HUD, Clean); Start nothing. The
    keyboard has the recomp's keys ("The viewer's controls" below).
  - B is the one free button, so it returns. A standing scrubber is played first (KeyPause), because it puts its
    memory back each frame. The race then hands back through app_step.c's QUIT path, and the menu opens on Replays
    with that replay's row chosen (`menu_show_replays`).
  - A replay the core refuses brings the page back with "This replay does not play".
- **The bar** (`menu_replaybar.c`): drawn natively in menu_overlay, flat, with the pause menu's halo backing.
  - The foot bar: the recording, what is buffered, the race played in the accent green, a knob with the race time,
    lap ticks, the pause or play icon, and the total once known.
  - Top left the race order: 10 rows, the followed racer on the green plate, the gaps, LAP x/y.
  - Over the bar the racer card (place, paint, name, machine, speed). Top right the course and the camera kind.
  - A line of hints. Observer draws all of it, Game HUD only the bar and hints, Clean nothing.
  - The numbers come from the core's Host hooks (ReplayBar, ShowSpectator, ReplayTimeline), copied each frame
    (`app_core_replay`).
- **Tests**:
  - `MENU_REPLAYS_FOCUS=NAME` opens the page on that file's row.
  - `APP_REPLAYS_SCRIPT="F:keys:BITS,F:back"` sends the scrubber's ReplayKey bits or B at the replay's frame F.
  - The core's own check settings go through the launch text: `APP_REPLAY_END_QUITS=1`, `APP_REPLAY_SCRIPT` (its
    replayScript) and `APP_REPLAY_BUFFER_STEPS`.
  - The scratch tools are in ~/projects/replays/tools: fmtruns.sh plays each file from the menu on Windows through
    wincheck; lxrun.sh is a standalone Linux playback for reference.
- **Checks** (2026-11-16, Windows RTX through wincheck, hidden and muted; copies of the replays in
  D:\FZero\replays-agent):
  - Every format is step-equal standalone (the Linux build, `--config` playback without the scrubber): v2
    (f2-v010), v3 (Oct m35, m24), v4 and v6 (protocol vectors), v5 (Oct m16, practice-24a01485), v7 (m283), 8/7
    (m102, r4) and 8/9 (Nov m14, m27). All 12 have 0 steps differing.
  - From the menu, r4, practice-24a01485 and the owner's m12 pass. Two faults outside this page stop the rest:
    - Races from the menu with a stat pack give most racers the disc's machine weight (native/packfresh). Recomp
      recordings with GX Unleashed then differ from step 0. The owner's five native online matches were recorded
      with the same flaw, so they match from the menu and differ standalone.
    - The core's scrubber sometimes takes one front step's checksum one step late, then stops its front edge and
      the picture stands (f2 standalone with the scrubber: steps 716-717; with jumps too; queued for the core).
  - Scrubbing is step-equal: on m12 from the menu, 0 of 4660 front and 0 of 1008 play-position steps differ. That
    covers two bar scrubs, seven frame steps, jumps back and ahead from the pad's keys, and two racer changes.
  - Paced 240 (APP_PREPGFX=0): the main page shows 237 pictures a second and the list 192, with 0 catch-ups and the
    game frames' interval at most 21 ms. The page draws in 0.7-1.2 ms a picture (MENU_REPLAYS_TIME=1).
    The fitted texts are kept between pictures (text_fit), since measuring each picture cost as much as drawing.
  - Playback shows the high refresh rate (native/replayhfr, 2026-11-16; before, 60 pictures a second: the core's
    runahead.cpp InTheRace refused every pass while the scrubber played). See "High refresh in a replay" below.
- **High refresh in a replay** (native/replayhfr, 2026-11-16; core runahead.cpp, no native code):
  - **Why there was none.** Two guards of the core's InTheRace came up: `net::ScrubOn` and the camera object's
    +0x49 > 1. ScrubOn dates from the first run ahead (6417e491), when every pass ran a step ahead at the tick on the
    race's undo log: in a scrubbed replay that log is the scrubber's play log (its frame's entry is closed later, at
    ScrubFrame) and the two moments are exchanged after the tick, so a step ahead there would have run on the wrong
    log. Since AURORA_RUNAHEAD_AFTER (cfffbc13, on wherever the renderer redraws, natively always) no pass runs or
    writes anything of the game's: the tick takes the play position's memory before ScrubFrame, the drawing after the
    moments are exchanged back. So ScrubOn now refuses the step ahead only. +0x49 is the camera object's viewport
    count (hfr.cpp reads it the same): it refuses Versus's split screen, not a camera kind; kept.
  - **Which frames get pictures.** In a scrubbed replay only a frame whose play step is the next one from the picture
    before (RaceAtTheDrawing: at most one step since the tick): any move (a jump, a scrub, L/R held, a step back)
    brings memory from a key or the front's log, in which no presentation task ran, so it shows its true picture
    alone (and its next frame too: its tick is not the next step). Paused: the step before runs again, no step since
    the tick, 60 a second of a still picture; the resume gets its pictures from the standing picture.
  - **Camera kinds.** In a replay the spectator's TV, Auto, Fixed and first-person kinds draw from the chase record
    (the camera object's mode stays 0; measured: the record's view follows the TV shot), which is what the run
    ahead takes, so every kind gets its pictures between, and Judge's cut tests are the chase camera's. A live
    watcher's TV kinds use the TV record (mode 9), which Take already reads; never refused by these guards.
  - **Proof** (Windows RTX through wincheck, hidden and muted, Aurora menu-dev's; replays copied to
    D:\FZero\replayhfr-agent; APP_FRAME_RATE_LOG=1 gives pictures a second once a second):
    - From the Replays page, paced, High refresh 240: m27 239-241 pictures a second while it plays, in every camera
      kind (Chase, TV, Auto, Fixed 1 and 4, first person), after a pause and after a jump; 60 while paused. m14 the
      same (239.8). Before: 60 (menu-dev 213c6a07: 0 requests in the replay's frames).
    - A launch file's playback (paced): m27 median 237, mean 234 a second over the race.
    - Steps: m27 from the menu with kinds, pause, jump back 1800 steps and a scrub: 0 of 3149 front and 0 of 3508
      play steps differ; m14 with the same and a racer change: 0 of 834 and 0 of 1708.
    - High refresh 240 against off (launch file, lockstep, bufferSteps 4, a script of pause, jump, frame steps on
      and back, a scrub, kinds, a racer change): trace.csv and its .states byte-equal, m14 (2098 steps) and m27 (8349).
    - Picture classes (AURORA_REDRAW_SHOTS on m14 in Chase, TV, Fixed 1 and first person): every body draw of the
      followed and near machines in its own class; the pictures between sit between the stills. In m27's 30-machine
      race about a third of body draws go to another machine's class: distant pack machines (boxes a few pixels high
      near the horizon) whose places are 1-3 units apart, the renderer's nearest-place rule; the demo race has none.
    - m12 (the owner's online match) differs from step 0 in this build and in menu-dev's alike: recorded with the
      stat pack flaw (native/packfresh), not this change.
- **A .fzrp opened** (native/practice, 2026-11-16: app/README.md "Files opened"): app_replays.c
  `app_replays_open_file`, the `.fzrp` handler of app_open, plays it as the page's PLAY does once the demo can hand
  back (asked each frame, 20 s at most), and B returns to this page. A file opened while a race or a replay is on
  is not played (said in the log). Checked on Linux: r4-c43.fzrp on the command line plays to its end.
- **Left out**:
  - The venue pictures: title_art_venue reads the disc on the game's thread.
  - Teams in the results.

### A replay opens paused on its first frame and fades in (native/replayenter, 2026-11-17)

The owner: "Navigating into a replay is rather jarring as it just cuts straight to it. Can we start it paused at
frame 0 and fade into it or something?" (current truth: `handbook/app.md` "Races and instances").

- **What the player sees.** PLAY: the page stays over the moving demo and says the replay is starting (below). A
  second or two later the whole picture, the demo and the page, blends over 0.45 s into the replay, which stands on
  its first frame (0'00"000, the grid at GO) with its bar up and the pause mark on it. A plays.
- **Paused on the first step** (`app/app_replays.c` `app_replays_at_go`). The replay's background race finds its GO
  (`app_direct_race_at_go`, its own call, once) and asks the scrubber for KeyPause | KeyFirst (the core's own keys, as
  Home and Space): from its next frame the memory goes back to before the race's first step out of the play
  position's own log and that step is run again for a standing picture, as any pause. So the frame the race waits on
  for its warm-up is already the picture it opens with, and nothing of the countdown's end or the first steps is seen
  or heard before it. Nothing new in the step: a pause of the scrubber's, proven by the scrubber's own checks.
- **The page while it readies** (`menu_replays.c` `starting`, `MR_START_READYING`): the chosen row's time gives way to
  "Starting" in the green, a 4 px track along the slab's foot with a green length running it (eased, once every 1.1 s;
  how long the replay takes is not known), the other rows step back to 45 %, and the control line is Back's alone
  ("Cancel"). Nothing else is taken. Reduced motion: the track whole in the green, still.
- **Back cancels** (`MR_CANCEL`, `app_direct.c` `app_replay_cancel`): the replay is let go exactly as a race prepared
  before its START is (`app_races_race_drop`: freed at once before its set-up; after it, it ends its core itself in
  its own arena at its next field's end and is freed the frame after). The page stays as it was, over the demo that
  never left. Not in the two or three frames the picture is kept for the fade: B then hands the replay back as ever.
- **The fade** (menu.c "A replay's start", `rs_begin` / `rs_end`): once the replay waits at its GO, warmed
  (`app_replays_cut_ok`, `app_races_race_warmed`), the menu keeps the picture on the screen at that frame's end,
  after its own drawing (`menu_gx_fade_keep`: the demo and the page in one picture), lays it whole over the next
  frames, and the program asks the cut once it is laid. From the replay's first bar the kept picture is laid last in
  the frame, over the replay and its bar, at 1 - smooth01(t / RS_BLEND): the course switch's blend and curve, the
  time the replay's start always had (0.45 s). The kept picture is a still for those 0.45 s and the two or three
  frames before. Before, the page was drawn again over a kept picture of the race alone (`rs_page`: a second
  `menu_gx_begin` in the frame); with the page inside the kept picture the blend's frames are the race's own overlay
  plus one quad, and the bar comes up from under it.
- **Reduced motion**: no picture kept; a plain cut to the standing replay (`RS_PLAIN`).
- **A replay set up in the demo's place** (no second race possible) keeps the picture at PLAY, as before, and opens
  the same way: asked to stand at its first bar, the kept picture blending away over it.
- **A replay without the scrubber** (a course whose drawing feeds the step, a front edge that gave up) takes no keys:
  it opens playing, under the same fade.
- **The start's monitors** (`app/app_os.c` `app_os_run_workers`). The first standing picture had the three screens
  over the grid black. Their movie's worker (fn_1_106CAC, one picture a run, the picture chosen by the countdown's
  count: bg_common.c fn_1_1049E0) does not run in the start's unseen frames, so its first run came after the step the
  scrubber puts back each frame, and nothing ever asked the next picture. It now runs in the countdown's last 8
  fields (the facts table's START_COUNTDOWN below 68, new as `SIM_START_COUNTDOWN`): the screens hold their GO
  picture when the replay stands on its first step. (A replay dragged back to its first step had the same black
  screens before.)
- **Tests** play it themselves: `APP_REPLAYS_SCRIPT=F:keys:1` (the scrubber's Space at this unit's frame F);
  `APP_REPLAY_OPEN=playing` opens a replay playing, as before. A check's playback (`APP_REPLAY_END_QUITS=1`) is
  played on by the core itself the frame after it is paused (scrub.cpp: "the check's playback plays on to the
  replay's end"), from the race's first step: no key is to be sent with it (a key there would pause it again).
  `seam-check.sh replays` wants the scrubber's "paused at step N" before the cut and that play-on line, then 0 steps
  differed.
- **Not done**: the sound at the cut is not this change's (the menu's music ends where a race is shown: the
  race-start work, app/README.md "A real race runs alone"; whether it should fall with the 0.45 s of the blend is
  for the owner's ear); the course map and the frame rate line come on when the blend is over, as before; a second
  A pressed within the frames a let-go replay takes to leave is not taken.
- **Proof** (2026-11-17, Windows RTX through wincheck, hidden and muted, lockstep, r4-c43 from the Replays page; the
  script: PLAY, Back half a second later, PLAY again; pictures in mode-notes/wincheck/replayenter-3/pics):
  - Back: "let go before its GO ... its core ended in its own arena, its memory freed: the demo goes on"; the second
    PLAY readied itself as the first would have.
  - "paused at step 365" at its GO behind the demo, "ready at its GO", warm 0.05 s later, the picture kept, the cut
    three copies on (933), "opens at GO (step 365 shown, standing)"; it stood there 150 frames until the script's
    play ("playing at step 365"), played to its end and paused there by itself.
  - 0 of 300 front steps and 0 of 760 play steps differed from the recording.
  - Pictures: 645 the page starting; 940, 948 and 956 the blend; 964 to 1044 the standing first frame: 0'00"000, the
    pause mark, the bar and the race order, the grid's screens showing GO, no finish banner and no results.

### A replay opens at GO (native/replayfix, 2026-11-16)

The owner: "Replays should feel seamless to start. Course intro gets in the way." A replay now opens at the race's
first step (GO). Nobody sees the course intro or the countdown, but every step before GO is still simulated and checked.

- (2026-11-17: how a replay opens is the section above; the cover below is now the way of a replay set up in the
  demo's place only, and the kept picture has the page in it.)
- **What the player sees** (menu.c "A replay's start", `rs_overlay` at the top of menu_overlay): PLAY keeps that
  frame's demo picture (`menu_gx_fade_keep`, the race alone). From the next frame the kept picture is laid whole over
  a full cover (`menu_gx_scene_begin`: the race is put aside), with the Replays page drawn over it as it stood. This
  is a short still (the owner chose it over a live demo behind the page, and over a 30 fps demo, which would drop UI
  frames). At GO the still and the page blend away over the race in `RS_BLEND` (0.45 s). A replay the core refuses
  keeps the cover until the page is back over the demo, then blends into it.
- **The state** (app_replays.c `S.start`, menu_replays.h `MR_START_*`): HELD from PLAY until `app_core_replay_held`
  (app_core.cpp) goes to 0. That is when the core's board leaves LOADING at the race's first step (panel.h
  `until_race`, scrub.cpp Fork). Then SHOWN, or BACK when the core hands back first. The log says
  `replays: FILE opens at GO (step N): its start ran unseen, X s and F frames from PLAY`.
- **Unseen frames** (`app_replays_start_unseen`: HELD, and the cover already laid once):
  - app_core.cpp `app_present_draw` answers skip, and `app_present_skip` and `app_present_depth` follow it, so the
    frame draws nothing and makes no XFB copy. The cover stays on the screen, and the frame is neither paced nor
    heard (`app_frame_unshown`). The late-frame skip rests on the same guarantee: nothing a step reads comes from
    the drawing.
  - Course 41 is the exception: its drawing places scenery with a collider (core present.cpp), so its frames are drawn.
  - app_os.c `app_os_run_workers` runs no worker in these frames. The monitors' JPEG worker (fn_1_106CAC) was about
    30% of an unseen step, and the race never reads its writes (APP_NO_WORKERS gives the same checksums). It
    resumes at the first frame that is seen.
  - The menu draws nothing (`rs_overlay` returns 1).
  - The sound engine's DSP field still runs. Skipping it would leave the countdown's voices unprocessed, and they
    would play late, at GO.
- **PLAY to GO** (Windows RTX, paced, hidden and muted, m311, through wincheck): 0.43-0.46 s warm, 0.57 s
  cold (0.52 s cold in lockstep), 573 frames, with 0 of 208 play steps differing. Before this change the
  course intro and the countdown played on the screen. The first covered start, whose frames were still drawn and
  paced, took 3.0-3.8 s warm and 6 s cold; the core's draw skip alone took 1.97 s, and the unseen frames without the
  worker and menu cuts 1.23 s. On the lockstep build, 0.43 s splits into the hand-back 0.16 s, the intro and the gate
  0.06 s, and the 364 steps to GO 0.35 s (about 0.95 ms a step).
- **Proof that the steps are unchanged** (Linux, from the Replays page with the scrubber; front steps
  and play steps from the race's first step, playback steps from the start):
  - The owner's 0.6.5 replays: m307 0 of 14401 / 14399 (playback 14765 of 15026), m311 0 of 5861 / 5859 (6225 of
    6619), m322 0 of 22081 / 22079 (22445 of 22970), m339 0 of 17105 / 17103 (17469 of 17655), m347 0 of 11020 /
    11018 (11384 of 11683). Each opened at GO 0.57-0.80 s after PLAY (Linux, unpaced, no picture).
  - Standalone (a launch file, no scrubber), all five are step-equal over every step.
  - A Solo race recorded from the menu with GX Unleashed (Record practice on, 30 racers): 0 of 1961 / 1959 and 2325
    of 2325. Standalone: 2325 of 2325.
  - An online race (a local server, one native and nine bots, GX Unleashed): 0 of 2250 / 2248 from the menu.
    Standalone: 5300 of 5300.
- **Old native test builds' replays.** These are the native menu-dev online races recorded before native/packfresh
  (4534f08b), whose set-up laid the stat pack late. They differ from step 0 and are not supported (unreleased: no
  compatibility, and no notice; the generic "differs from the recording" log line says it). A pre-packfresh build
  played them with 0-2 differing steps.

#### Handed over (2026-11-16): one presentation state, then GO by the step-only path, then the mouse

An independent review found the shape of the unseen start wrong. The work is not started; this is the brief.

- **What is wrong.** `app_replays_start_unseen()` is one more "not seen" notion, checked at five sites:
  - app_core.cpp `app_present_draw`, `app_present_skip` and `app_present_depth`;
  - app_os.c `app_os_run_workers`;
  - menu.c `rs_overlay`, through `menu_replay_start_unseen`.

  It sits beside five others:
  - the core's late-frame skip (present.cpp `Decide` and `DRAW_SKIP`, read in app_present_draw and app_present_skip);
  - the mode word (`Word(layout::MODE)` in the same functions);
  - gfx.h `gfx_cover` (a full cover, from menu_gx_scene_begin);
  - gfx.h `gfx_background` (and `app_race_background`, app_races.c);
  - app_main.c `app_frame_unshown`, which is inferred after the fact from "no XFB copy since the last app_frame"
    (app_main.c, the `c.xfb_copies == s_copies_seen` line). It is read by the pacing (`app_window_frame`), the sound
    (app_sound.c `nax_queue_set_running` and the field's push), frame_times_end and the load log.

  The course-41 rule is now declared once (exacthaz, 2026-11-16): the facts row `DRAWING_FEEDS_STEP` (port/facts/game.tsv),
  read as `fzgx::DrawingFeedsStep` (game_facts.h: present.cpp, spectator.cpp, frame.cpp, files_match.cpp),
  `SIM_DRAWING_FEEDS_STEP` (app_replays.c, sim_rules_follow.c) and memmap `DRAWING_FEEDS_STEP` (follow.py).
- **The asked shape.**
  - One state for each frame: SHOWN, HELD (the picture before stays: a late-frame skip, a game load) or UNSEEN
    (nobody sees it: the replay start under the cover). It is set at the frame's tick, and every path reads it: the
    drawing (draw, skip, depth), the workers, the pacing, the sound and the menu's overlay.
  - "This course's drawing feeds the step" is declared once. The proposal is a core function `fzgx::DrawingFeedsStep()`
    (core.h; `net::DrawingFeedsStep(Guest&)` in present.cpp, also used by `Decide`). The host asks it at the tick
    and never sets UNSEEN where it says yes.
  - A sketch: app_view.h/.c owns the state. The tick in app_frame sets the next frame's view: UNSEEN when the
    replay's start is held and covered and the drawing does not feed the step, else SHOWN. A settle at the next
    app_frame turns SHOWN into HELD when no copy came, because the game's own loads are only known that way.
- **Open questions to settle first.**
  - Which frame a copy belongs to. present.cpp says a skipped drawing shows as "the next frame's begin copies no
    picture", so the "no copy" seen at app_frame N+1 may describe frame N's drawing.
  - Pacing and sound must follow the frame whose picture the field shows. A one-frame slip at the cover's first
    frame or at GO would pace or mute the wrong field.
  - Prove it with a paced Windows run (APP_FRAME_TIMES, APP_SOUND capture) at both edges, as well as with step
    equality.
- **Where the time goes now** (measured before the hand-over; the review's "~1.6 ms per unseen step" was from
  before the worker and menu cuts):
  - PLAY to GO is 0.43-0.46 s warm and 0.57 s cold, paced on Windows.
  - On the lockstep build: the demo's hand-back 0.16 s, the intro and gate 0.06 s, and 364 steps to GO 0.35 s
    (about 0.95 ms a step). It is 573 frames for 365 steps.
  - Linux APP_SAMPLE over the unseen steps: after the worker and menu cuts the rest is mostly the sim's own step. The
    sound engine's DSP field is about 8%, and must stay (the countdown's voices would play late). The input poll and
    the lobby are small.
- **GO by the scrubber's step-only path.** The idea is to run the 364 pre-GO steps as front steps, many a frame,
  with no frame loop around them (no field, no pad poll, no sound field). Measure what a front step costs first. A
  Linux fm run's front ran about 14400 race steps in about 45 s, near 3 ms a step with 30 machines, keys and checksums.
  The front may then be no cheaper than the plain unseen frame. Its sound must also come out right at GO.
- **Proofs, as before.** The five 0.6.5 replays (m307, m311, m322, m339, m347) step-equal from the menu and
  standalone. A Solo recording from the menu and an online recording (a local server, one native and bots, GX
  Unleashed) step-equal from the menu. PLAY to GO warm and cold, paced on Windows. The tools used here: a Solo
  recording needs the player's settings, so leave out `--config` and add `data/settings.json` with
  `{"recordPractice": true}`. Online recordings land in `--user-dir`'s native-race/replays.
- **The mouse in the replay viewer** (native/rplbugs, 2026-11-17; menu_replaybar.c `mrb_pointer_at`, `mrb_hover`,
  `mrb_click`, `mrb_pointer`, routed by menu.c's pointer layer while the bar is shown, as the pause menu's):
  - press or drag the bar to scrub (the core's own scrub, Host::ReplayScrub: the picture follows the pointer while
    held; let go, the replay goes on from there as it was);
  - click a racer in the race order to follow them, the wheel over the order for the one before or after;
  - click the camera's name (or the wheel over it) for the next camera kind;
  - click the play mark, the Play hint or the picture to pause or play; the hints' Racer, Camera, End and Back do
    what their buttons do; the right button is Back;
  - the part under a pointer that shows is toned (the pages' tone); no screen takes the pointer, so it hides at rest.
  - Nothing is asked while the start is covered (a second click of PLAY would pause a replay nobody sees).
- **Three faults the owner reported** (2026-11-16, fixed in native/rplbugs):
  - *A replay opened on a finished racer's camera.* menu_overlay left through the start's cover (`rs_overlay`)
    without `put_back`, so the camera record stayed taken from PLAY on; once the cover had blended away (0.45 s after
    GO) the record kept at PLAY (the demo's, with the menu's camera in it: the demo's seat and kind +0xA8 2, the
    game's finished camera) was laid into the replay's own. Measured on m347: chase state 0 until replay frame 391,
    then state 2 with the views changing; after a jump to the first step, state 0 again (the play log's memory).
    Now `put_back` in the cover's frames too.
  - *The D-pad's left and right ran through the racers.* Two switches acted: the core's spectator controls (once a
    displayed frame) and the image's own stand-in switch (sim_seat.c, inside every step, on for a replay by control
    block +0xA38). The image's "pressed before" word is the slot's, shared by all steps, while the pad is read into
    the play position's memory only: with front steps in the frame a held D-pad was newly pressed at every play step
    (m347, 30 frames held: 31 changes; now 1). Paced, a replay buffered a step a frame all the way through (then; "A
    replay buffers ahead at the player's pace" below), so it happened all the time. Now the native seat routine leaves the image's switch out (sim_seat.c
    `sim_img_seat_routine`); control block +0xA38 stays the replay's mark (sim_rules_spectate.c reads it).
  - *No mouse*: above.
  - Proof (wincheck `--paced`, hidden, muted, the menu script's pointer and FZGX_PAD's D-pad, m347): the opening's
    picture is the chase camera; the D-pad held 30 frames while buffering changes the racer once, a 3-frame press
    once; clicks follow a racer, change the camera kind, pause and play; a drag of the bar to its left end lands on
    the first step (364, 0'00"000) and the replay plays on from there; 0 of 1161 front and 0 of 968 play steps differ.

- **The viewer's controls** (native/rplctl, 2026-11-17; the owner: "A doesn't resume, it goes to the end? ... Start
  ... should probably not do anything. The joystick cannot be used to scrub"). A review of every control, then:
  - *The pad* (core spectator.cpp `Map`, scrub_move.cpp `PadScrub`): A pauses or plays (at the end: again from the
    start); Start turns the music on or off (Music On / Off, music-0731: it did nothing before); the stick's x scrubs by the practice rewind's own curve (practice.h `ScrubSpeed`: a
    quarter of the race's speed just off the centre, the race's own at half tilt, eight times at full tilt), playing
    or paused, and let go the replay goes on as it was; L and R held are exactly four steps a frame (they were three
    back and five on: the jump was counted from the next step, not from the picture); the pad's scrub is silent. The
    pad's jump to the end is gone (the bar and the End key have it). "The stick scrubbed before" was the recomp's
    Practice: its replay viewer had Start, L/R and A as native had.
  - *The standard buttons* (app_pad.c `layout_read`): a replay is watched, not driven, so the pad is read with the
    standard buttons whatever the port's racing layout (on Alternative the throttle trigger was the viewer's A, while
    B and the hints were the standard ones).
  - *The keyboard* (app_replays.c `app_replays_key`, from app_window.c's key messages): the recomp's keys through the
    core's own table (fzgx/replay_keys.h): Space, Left and Right five seconds (they repeat), Home, End, the comma and
    the full stop a frame; the brackets take the racer in race order and Up and Down the camera kind, as the D-pad. M
    turns the music on or off, as everywhere (app_menu.c `music_key_frame`).
    A port whose device is the keyboard reads at rest in a replay (app_pad.c), so an arrow is not the stick as well.
    Windows only (the Linux program has no window keyboard of its own yet).
  - *The hints* (menu_replaybar.c): the pad's row (A, the stick and L R, the D-pad, X, Y, Z, START Music, B) or the
    keyboard's (its M Music),
    by the device last touched (`menu_glyphs_keyboard`); the stick's glyph is the new action `MENU_GLYPH_STICK`.
  - Test: `APP_REPLAYS_SCRIPT` has `key:VK` (a key of the window's by its virtual-key code).
- **The camera on a change of racer** (native/rplctl, 2026-11-17; sim_rules_spectate.c `replay_chase`). The owner:
  "the camera seems to irrecoverably get stuck when switching vehicles to one where it's slightly to the side of the
  machine." The image only wrote the new racer into the chase camera's record and let the camera swing over by its
  own smoothing, from the other machine's turn, place and lean to a side (+0x7C, +0x80: a machine that slides). A
  replay that stands (paused, at its end) puts its memory back every frame and runs one step, so there the camera
  never came round. Now a change of the racer watched sets the chase camera up anew behind that racer with the game's
  own fn_1_5370, in the view it had (as a live watcher's chase mode does), in every step that finds the record on
  another racer. Measured (Linux, m27, the camera's distance from the machine followed, paused): before 27 to 1700
  units and the old lean; after 7 to 14 and no lean, at once and while it stands.
- **The place at the finish** (native/rplctl, 2026-11-17; sim_rules_follow.c `sim_rule_follow_banner`, one row of
  rule-sites-follow.tsv). The owner: at the end "there's the 1st 2nd 3rd ... but it's wrong". The banner's place is
  the results board's slot 0, which a step fills when the stand-in seat itself finishes: for any other racer watched,
  or in memory the scrubber brought, it held another racer's place or none (m102 at its end: 1ST for the racers
  placed 2 to 5). In a replay the place is now the racer watched's own (its progress record's). Not hidden at the
  last frame, as the owner first proposed: it is right there now (m102's end, the fifth racer followed: 5TH).
- **No place icon over the racer watched** (native/rplicon, 2026-11-17; sim_rules_picture.c `sim_rule_icon_port`, two
  rows of rule-sites-picture.tsv). The owner: "the 1st/2nd/3rd banner showing up above your racer while the replay is
  going". It is the game's own place icon (fn_1_12999C: 1ST, 2ND, 3RD over the machines in those places), which the
  game leaves out over the machine whose pad port is the viewport's. Only seat 0 has a port, so the icon stood over
  any other racer watched while it was in the first three (a replay, a race watched after the finish, a local racer
  in another seat). The recomp's rankicons.py, not ported until now: both reads of the port give 0 for the racer the
  HUD follows (the camera's racer, as the face board's mark reads it) and -1 for the others; 0 for all under a mode's
  hidden RANK. The other leaders keep their icons. The finish banner at the racer watched's own finish stays: the
  shared core gives it on purpose (scrub_show.cpp `FinishBanner`), as the recomp's viewer.
  Proof (Windows, wincheck, from the Replays page, m102, each of the five racers followed in turn): before, 1ST over
  NIKO5088 and 2ND over SAM while each was followed (mode-notes/wincheck/rplicon-before1); after, none over the racer
  followed and the icons over the others as before (rplicon-after1); 0 of 4603 front and 0 of 2405 play steps
  differ. A race watched live after the finish was not run: the same read.
- **Proof** (2026-11-17): Linux, m27 from a launch file with the scrubber, FZGX_PAD (the synthetic pad through
  app_pad.c): A pauses at step 517 and plays from 517; Start, nothing; the stick full left 637 to 365 in 60 frames
  (the start), half right 425 to 526; paused, a slight left 586 to 550 and it stays paused; the D-pad's right
  follows another racer with the camera behind it; L held 30 frames 550 to 430, R 490 to 610; 0 of 4373 front (its own thread) and
  0 of 1152 play steps differ. Windows (wincheck, from the Replays page, m102, a pause, a racer change, the end):
  PASS, 0 of 4603 and 0 of 2409.

- **A replay buffers ahead at the player's pace** (native/rplbuf, 2026-11-17). The recomp's design, unchanged in the
  shared core: the scrubber runs the rest of the race ahead of the picture on the game thread, as extra steps of each
  displayed frame, and keeps it in memory; its budget (`scrub_budget.cpp`) takes the frame's own work less what the
  game thread waited for the speed limit (`Host::ThreadClocks`; the recomp's adapter counts its emulator's throttle
  sleeps). The native host gave no clocks, so the pace's wait counted as work ("a frame's own work took 15.80 ms ...
  the host gives no clocks"), no frame had room, and the front edge stayed 60 steps ahead (1.0 step a frame).
  Now `app_window_frame` counts its pace's wait and `ArenaHost::ThreadClocks` hands it over (no ticks: no emulated
  processor). Nothing of a step changed: only how many front steps a frame runs.
  - Measures (wincheck `--paced`, hidden, muted, High refresh 240, from the Replays page; the PC shared with other
    agents' runs):
    - m102 (5 player seats, 4603 race steps, 77 s of race): buffered 6.3 s after its first picture, 732 steps a
      second (12.2 a frame); 232-240 pictures a second meanwhile; 4 of 377 frames over a field and a tenth (longest
      25 ms); the replay held 156 MiB at most (budget 512). End (the pad's A) 12 s in: "jump from step 1072 to step
      4965 ... in 2.40 ms". A drag of the bar from a quarter to its right end: steps 1351 to 4965, moving the memory
      0.22 ms a frame (12 ms at most). 0 of 4603 front and 0 of 1207 play steps differed.
    - m283 (format 7, 7 player seats, 3326 race steps): buffered in 12 to 19 s, 3 to 8 steps a frame by what else
      the PC ran (a front step with its hook 0.9 to 1.4 ms); 0 of 3326 front and 0 of 1941 play steps differed; 182
      MiB at most. In a stretch with the PC to itself: 6 to 8.5 steps a frame, a frame's work 11.4 ms (14.2 at
      most), 236-238 pictures a second. Under other programs' load the pictures drop with or without front steps
      (the old build beside it dropped the same seconds), and a frame filled to 90 % has less room for it.
  - The knobs are the core's: `bufferShare` (40) and the whole frame's 90 % (`WHOLE_SHARE`).
  - A run: `wincheck.sh BUILD --paced --frames 2500 --shots none --env MENU_REPLAYS_FOCUS=NAME --env
    "FZGX_PAD=0:0,2000:100,2006:0" -- --no-title --bundle B --data D --menu-script S` (S: three downs, OK, OK at 500
    for PLAY; `2100 m@0.25,0.9167`, `2130 m@0.60,0.9167`, `2160 m@0.94,0.9167`, `2220 -` drags the bar). Since
    native/seam2a the race appears some 2000 frames later in such a run: move the pad's and the pointer's frames.

- **A replay buffers in a second or two, on its own thread** (native/frontthread, 2026-11-17; the owner: "the faster
  option"). The scrubber's front edge no longer shares the game's frames: it runs in an arena of its own on a thread
  of its own, at the step's own speed (core `scrub_front.cpp`, `fzgx/replay_front.h`; the host's side `app_worker.cpp`
  "The replay's front edge", beside the rollback worker's contexts and with their step loop, `app_step_worker`). The
  game thread only plays and draws; the in-frame way (the entry above) stays for a PC below 4 hardware threads and as
  the tests' reference (`APP_REPLAY_FRONT=off`).
  - *The hand-over.* The front's thread alone touches its arena, its log and its keys. Each frame takes a copy of
    what it has published after a whole step (the front edge, where the racers finished, the timeline), and only if
    the copy's lock is free at that instant. A jump or a drag that needs the front's log, a key or its memory asks
    the thread aside: it parks between two steps and the game thread does the move; if it does not park within 3 ms
    the picture stands one frame and the move is taken at the next. The play position never passes the front edge.
  - *Priority and cores.* One thread, below the game's priority (Windows `THREAD_PRIORITY_BELOW_NORMAL`, Linux nice 5):
    where cores are short the game's, the renderer's and the sound's threads run first and buffering slows instead of
    the picture. The game's frames never wait on it but for a move's bounded wait.
  - *Each log its own guard.* The undo log's page guard holds two memories now (`page_guard.h`): the play position's
    log has the game's and no longer compares every page twice a frame; the front's has its arena's from its first step.
  - *What a front step reached of the console* (the audit, `APP_REPLAY_FRONT=sync APP_RERUN_AUDIT_WORKER=1
    APP_RERUN_AUDIT_EVERY=1`, `tools/stepaudit.py`: the same context by turns on the game thread). It runs the
    countdown too, which no rollback job does, and met: the rumble task's pad command and its "connected" test
    (`app_pad.c`), a thread made (`app_os.c`), a model's load from the disc at the race's start (`app_dvd.c`: a
    worker's own directory, buffer and read) and the start monitors' ARAM read (`app_sound.c`: the race's ARAM, read
    only). Each is now a worker's own or nothing on a worker's thread, the rollback worker's too. Audited clean
    (nothing written, nothing of `SIM_INST` but one constant string): m102 start and end, m283 start and end, m322
    (a mode) start and middle, m311 (a mode) middle.
  - *A give-up* (a fault in the front's arena, a host entry that is the game thread's; test:
    `APP_REPLAY_FRONT_FAIL_AT=N`) ends the scrubber and the replay plays on plainly, as on course 41: the test run
    played on to "5139 of 5139 steps compared, 0 differed".
  - Measures, Windows, `wincheck.sh --paced` (hidden, muted, High refresh 240, from the Replays page, the PC shared
    with other agents' runs):
    - m102 (5 machines, 4603 race steps, 77 s): buffered 1.25 s after its first picture (3684 steps a second; a step
      0.152 ms, its undo entry 16 us, key and packing 98 us); before 6.3 s. 234 pictures a second in the buffering
      second, 238 after. End (the script's `e`) 1 s in, while buffering: "jump from step 423 to step 3885 ... from
      the front edge at step 3887 in 0.89 ms". A drag to the far right: steps 1000 to 4965, 1.01 ms a frame. The
      game thread asked the front's thread aside 13 times: 0.02 ms waited on average, 0.25 ms at most, never missed.
      The replay held 131 MiB at most. 0 of 4603 front and 0 of 1107 play steps differed.
    - A 30-machine race of 2:56 (10572 race steps; recorded for this: a practice with 29 CPUs on course 1, seven
      laps): buffered in 15.3 s (690 steps a second; 826 a second in its first 10 s, before other programs' load took
      the thread's core, as its priority means). A step ran 0.94 ms and its packing 0.45 ms: the step's own speed is
      the floor (9.9 s for this race on one thread). In the game's frames (the same build, `APP_REPLAY_FRONT=off`)
      it never got ahead: 58 steps a second (1.0 a frame), the front edge at step 3363 of 10936 after 52 s, 611 of
      2959 frames longer than a field and a tenth, 113 to 229 pictures a second. On its own thread: 15 of 920 such
      frames (the longest 34.7 ms) and 211 to 239 pictures a second while it buffered. End 1 s in: 2.4 ms; a jump by a key 9.9 ms; the drag to the far
      right 10.4 ms a frame where the log was kept, with steps run again where the budget had dropped it (188 steps in
      4 moves; the budget's rule, unchanged: the replay held 512 MiB). 0 of 10572 front and 0 of 1398 play steps
      differed.
  - Linux headless, each 0 front and 0 play steps differed: m102, m283 (format 7, 7 machines: 1.7 s), r4-c43 (30
    machines, a recording with no settled end), m24, m16, m35 (8484 steps: 2.6 s), m307, m311, m339, m347, m322 (a
    mode, 22081 steps, six minutes: 6.5 s), the 30-machine race; and m102, m283 and r4-c43 again with a script of
    End, jumps, a drag while buffering, Home, pause and frame steps.
  - Left: the packing (a third of a heavy step) could go to a second thread; the 30-machine step itself pays the
    per-machine rollback's address test, which a front step never needs.


## The Garage's two rooms and the shared pickers (native/garagerooms, 2026-11-16)

The owner's direction C ("two rooms"): SHOWROOM (the machine picker, the machine on the stand, the PAINT / EMBLEM /
SETTING tiles opening panels over the same view) and WORKSHOP (the customs list with Move / Drop / Delete, the parts
picker, callouts), Z between them. GARAGE.md has the rooms, the interfaces of the three shared elements (machine
picker `menu_mpick.h`, colour picker `menu_cpick.h`, parts picker `menu_ppick.h`), the EMBLEM entry point
(`menu_garage_emblem.h`) and the TRAIL's path.

- The machine picker is also Solo RACE's and Practice's MACHINE row (A opens it as a sheet over the page; Left and
  Right still step) and the lobby's machine choice (L1: the race's machines, Z "All 41" greyed, X and Y the focused
  machine's colour, the C-stick GARAGE (Y until 2026-11-17), B BACK; a mode that sets the machines keeps the cards'
  hand). GARAGE.md "A machine's colour on the sheet".
- Grid fit: each stock machine's bounding sphere (its GCMF models' spheres at the grid's level, joined) is measured
  once at the grid's load ("garage: grid fit: 41 of 41 machines' bounds found (radius 1.46 to 3.29)"); a cell scales
  the machine so the sphere fills `fill` of the still's square and turns it about the sphere's centre.
- Shots of kept cells: the lay writes alpha 0 where the machine is, so a PNG viewer shows white machines; the screen
  ignores the alpha (native/dev's keep did the same). Drop the alpha before looking.
- Garage polish (native/garagepolish, owner 2026-11-16; GARAGE.md has each): the Showroom's stand keeps the chosen
  machine while the focus moves (it swaps on a pick); the Workshop holds customs only (a stock machine chosen opens it
  on the last custom used, or a new one, chosen back on the way out when nothing was done; MAKE A CUSTOM FROM THIS is
  gone); the pilot is written under the headline's letters, no callout line; the opened machine holds still; the parts
  grid's marks are outlines; PAINT > TRAIL fires the stand machine's trail live in the colour picked (our drawing with
  the game's sprite draw and effect textures, picture only).


## Options > CONTROLLERS (native/ctlmenu, 2026-11-16)

The owner's redesign (mockups: the coordinator's scratchpad garage-redesign/ K1-K8, sheet-controllers.png; decisions
2026-11-16): Forza Motorsport's controller page is the model. `menu_ctl.c` / `menu_ctl.h` draw it; the program's side
is `app/app_input_ctl.inc` (included at the end of app_input.c); the pictures are `menu/art/pads` and `menu_pads.inc`,
made by `app/tools/mkpads.py` from Kenney's whole-controller shapes (`menu/art/pads-src`, CC0).

- **Pages.** The ports page (a card a port: the device's shape, its system name, its layout; GENERAL beside them: Show
  inputs). An empty card takes a device only on a held A (Enter or Space on the keyboard; a GameCube controller's A on
  the adapter), 0.5 s (`CLAIM_HOLD` 30 fields), drawn as a ring filling round that device's silhouette on the card
  (menu_ctl.c `arc`, `silhouette`); its old port goes off. A card with a device never takes one (X frees it first); A
  opens it, X frees, Y the adapter, as before. Until 2026-11-20 any face button, Enter or Space moved a device at once,
  and the page's own X and Y were face buttons too (the pad audit: one X moved the pad to port 2, then freed port 2).
  Port 1 is never left empty while a higher port has something: the lowest such port moves up whole (app_input_ctl.inc
  `ports_lift`, after X, Y, a take, and each frame the page shows), so player 1 always has a controller (the audit: a
  pad on port 2 alone left the Solo race's machine at 0 km/h). Moving up was chosen over drawing an outlined PORT 1
  chip: it holds the rule everywhere (online too) with no state to explain, as consoles renumber players. A device on
  port 1 with nothing between does not take a higher card (it would only come back). The held press reads every SDL
  gamepad with its standard buttons (app_input.c `dev_std_frame`: its Default layout, ported or not). A controller's page
  (A on its card): the picture in a dark dialog with Forza's callout lines from each part to its glyph and action
  ("Not used" dim), the live test (anything pressed lights its hole and its label green), and the ACTIONS list:
  Layout Default / Alternative / Custom, Reset to default, then the game's ten actions with the GameCube control the
  player's save gives each and the button the port's mapping gives that control. A on an action captures its input
  (a press within 5 s; the east button held cancels); an input another action had swaps the two ("Swapped with ...").
  L/R go to the next port with a controller, Y the interim Advanced page (dead zones, Test rumble). A GameCube
  controller (the adapter, or SDL's GameCube type) gets the GameCube page: the picture and the game's own controls,
  "Set up in the game" (the game's Options > Controller, app_gameopts.c), nothing remapped; its callouts are the
  m-overlay GameCube glyphs for both (app_input_ctl.inc `ctl_port_of`; until 2026-11-20 an SDL GameCube-type pad, a
  PowerA wired one, had Xbox's LT, RB, RT and coloured A B X Y there).
- **No helper sentences** (2026-11-20, the owner's rule: labels and values only, the UI speaks). Gone: the empty
  card's "Press a button on the controller to set up" and "Any pad, the keyboard or a GameCube pad on the adapter."
  (now the four kinds' silhouettes and a pulsing A), the pad page's and the GameCube page's TEST line ("Press anything:
  it lights up ..."; the picture itself lights) and the RT line, the GameCube page's paragraph (its rows moved up), the
  line under the chosen row of GENERAL, ADVANCED and the GameCube page (`grow` has no line now), LIVE's "move the
  stick, pull the triggers", the Slide-at legend, and the keyboard page's legend and "Press anything". The Layout row
  stays a choice row that changes on A at once (as every choice row of these pages and Options does: `MSR_DO_NEXT`),
  not a list that opens.
- **Any pad works the menus** (2026-11-20, the pad audit: `app_input_menu_buttons` read the four ports only, so a
  second pad, or a PlayStation pad when the Xbox pad died, did nothing once the settings named one pad). Every connected
  SDL gamepad is read with its standard buttons (app_input.c `dev_std_frame`, `menu_bits`), a port's or not; the ports
  read through their own pad are the others (the keyboard port's mapping, the adapter's, a test's FZGX_PAD script:
  `port_menu_read`). The glyphs follow a pad no port has once it is touched (`s_touch.dev`, its standard layout's
  buttons). In Solo and Practice (their pages, `menu_on_solo`, and their races, never online or the lobby: those ports
  keep their rules), with port 1's device missing (off, unplugged, an adapter port with no controller), the first
  press of another pad (A, B, X, Y, START) takes port 1, its old port off, and still works the menu it was made in
  (app_input_ctl.inc `app_input_take_port1`, from app_menu.c each frame); drawn as a small PORT 1 chip at the top's
  middle with that pad's silhouette lighting from dim to green over 2.6 s (menu_ctl.c `mctl_note_*`; over a race under
  the HUD's top parts, menu.h `menu_hud_clear`). Tests: APP_INPUT_VIRTUAL2 (`_TYPE`, `_PLUG`) a second test pad.
- **A pad that drops mid-race** (2026-11-20, as other games do). Offline (Solo's race, Practice: a practice that tells
  its bar): port 1's pad going missing while the race runs presses Start on the game's pad (app_pause.c `PD`; app_pad.c
  lets that one press through a port with no controller, the read at rest), so the core pauses and our
  pause menu opens; under its rows the PORT 1 chip and that pad's silhouette, dimmed with an unplugged-cable glyph while
  it is missing (menu_ctl.c `mctl_glyph_unplugged`), lit green when it is back (`mpz_view.pad_*`), until the menu
  closes. Missing: the controller device port 1 had is no longer plugged in (`app_input_device_plugged`), or the
  adapter's controller is out. With no controller settings (a first start) port 1 follows the devices, so it may
  already have another pad (drawn lit, that pad's silhouette) or the keyboard (not the player's when they drove with a
  pad: still missing); checked 2026-11-20 both ways, a first start and written settings. Another pad's first press
  takes port 1 there too (above). Online (a race of the lobby: it never stands): while
  port 1 is set and its pad missing, a chip on the player's own race, centred under the HUD's top parts (menu.h
  `menu_hud_clear`, clear of Now playing's and the chat's reserved zones): the port's number on a warn-coloured plate and
  the pad's silhouette struck through (menu_ctl.c `mctl_note_missing`, set each frame by app_menu.c). Test switch
  `APP_TEST_ONLINE_CHIP=1`: an offline race counts as online for the chip, and a drop does not pause it (its look
  without a lobby).
- **GameCube adapter ports** (owner 2026-11-16: a freed port 1 could not get the adapter back; "GC adapters have up to
  4 ports"). A game port set to the adapter reads one of the adapter's four ports: Dolphin.ini [Core]
  `PiconetAdapterPortN = 1..4` (N the game port, 0-based as SIDeviceN; none: the same number; kept while the port is
  off or a controller, and through unplugging). Two game ports never read one adapter port: a choice that takes one
  turns the other game port off. On the ports page Y gives the focused card the adapter ("GameCube adapter": its own
  number, else the next free one) and on an adapter card goes to the next free adapter port ("Next adapter port"); the
  card's chip says ADAPTER PORT N. The card draws the adapter's state (2026-11-20, app_input.h `app_input_adapter_line`,
  app_input_ctl.inc `ctl_port_of`'s `adapter_state`, `adapter_pips`): not found, a dim outline of the GameCube
  controller; no driver (WinUSB's missing: SDL's "not supported"), the outline with a driver's chip crossed out and "No
  driver"; in use (another program holds it), the outline with a padlock and "In use"; open, the controller (white, dim
  while its adapter port is empty) and the adapter's four ports as pips, lit where a controller sits, this card's
  ringed. Labels only, no sentences. Tests: APP_INPUT_FAKE_ADAPTER_STATE ("FIELD:open|gone|nodriver|inuse,...", with
  APP_INPUT_FAKE_ADAPTER: app_input_adapter.c `fake_state`). While the ports page waits
  for a press the adapter is read too (a look every 2 s while it is not plugged in, SDL's own GameCube driver off), so
  A, B, X, Y or START on a GameCube controller on the adapter takes the focused port as the adapter port it is on
  (app_input_ctl.inc ctl_claim). Tests: APP_INPUT_FAKE_ADAPTER (app_input_adapter.c), an adapter of the test's own
  with a script per adapter port, no USB.
- **The pictures** (owner, final): Kenney's shapes as shipped for every pad, the GameCube's too: one solid silhouette
  whose buttons are holes (even-odd). mkpads.py bakes each shape and each part's hole (the hole and any island in it as
  a ring) into 1024 x 1024 coverage pictures (16 px a unit of Kenney's 64-unit box), plus the table: where each line
  starts (a hole's middle; a part with no hole of its own, the triggers, bumpers, small middle buttons, the GameCube's
  X/Y/Z/START, at a fixed point on the shape, the mockup's SOLID_AT). A part finds its hole as the nearest subpath
  within 2.5 units; the PlayStation D-pad as its four arrows (holes within 4 units, smaller than 8). Labels sit in a
  left and a right column by the part's side, sorted by the part's height, spread to the row gap and kept level with
  their part where they can be; START's above. The menu tints the shape #D2D6D2 and draws a lit hole in the accent.
  Kinds: xbox, ps, gc, steam (2015), steam2026 (Triton; the Steam Deck uses it: no Deck shape in the set), keyboard
  (the ports card only). Re-run `python3 app/tools/mkpads.py` after changing the table; mkart.py embeds the PNGs.
- **Which picture**: `app_input.c device_kind()`, the one answer (also the hint glyphs' set): Valve's USB ids first
  (28de: 1101/1102/1105/1106/1142 the 2015 pad, 1302-1305 Triton, 1205 the Deck), then SDL's gamepad type (Xbox,
  PlayStation, Switch, GameCube; SDL_GAMEPAD_TYPE_STEAM, new in 3.4.11, as GAMECUBE + 1 since our headers are
  3.4.10's), then the name. Steam pads get Kenney's Steam glyphs (the right stick's place is the right trackpad).
- **Layouts** (all three kept in GCPadNew.ini, the one storage, as Dolphin's expressions): Default is the standard
  gamepad layout (`app_input_layout_gamepad`, GameCube positions). Alternative: A = `Trigger R` > 0.97 (a full pull
  is the game's digital A), B = `Trigger L`, X = `Button X`, Y = `Button A`, Z = `Button B`, L/R (and their analog
  keys) = `Shoulder L`/`Shoulder R`, and Piconet's own key `Piconet/Accelerator = `Trigger R`` (Dolphin ignores
  unknown keys). Anything else is Custom. Reset writes Default again.
- **Owner decisions of 2026-11-16:**
  1. *The countdown*: decided, then dropped the same day. The finding behind it ("a partial pull stalls the start")
     was a reading taken after the unsteered machine had hit the walls ("The analog accelerator drives", below). A
     partial pull in the countdown revs and gets the rocket start, as a partial press does; nothing changes.
  2. *Menus keep the standard buttons on any layout*: built (native/ctlmenu2). A confirms, B goes back, the hints show
     the Default layout's buttons, our menus and the game's own (pause, results, its screens); the layout is read
     only while the race is driven. app/README.md "Menus keep the standard buttons" has the design and the checks
     (a recorded race and its playback equal, the pause included).
- **Phase 2** (native/ctlmenu2b, 2026-11-16), from the mockups K2, K6, K7 and the owner's "Rumble should be able to be
  set by port":
  - *Keyboard* (K6, the keyboard's port): the keyboard drawn in Kenney's keys (lit green: in use; white: the key being
    set, or held), the rows (each action, its GameCube control, a primary and a secondary key: `` `X` | `SPACE` ``), A
    captures a key (Esc cancels), a key another row has swaps, X clears, Y Reset to default (Custom only), the test
    strip (the actions whose keys are held). The stick has a row a way (Steer left/right, Nose down/up), the camera's
    D-pad two, Half steer the stick's modifier. app_input_ctl.inc `ctl_key_rows`.
  - *Advanced* (K7, Y on a pad's page): STICK Inner dead zone, Outer dead zone, Response curve, C-Stick dead zone;
    TRIGGERS Slide at; ACCELERATOR Accelerator curve (only with the analog accelerator); RUMBLE Rumble, Rumble strength,
    Test rumble (only when on); X Reset to default. LIVE: the stick read (a ring) and what the game gets (a dot) in the
    dead zones, the response curve with the stick's point on it, L and R with the Slide at line ("Slide" past it), the
    accelerator's pull and what the game gets, the rumble's bars. app/README.md "The Advanced page".
  - *GameCube page*: rows Set up in the game, Rumble (this port's AdapterRumbleN), Test rumble.
  - *General* (K2): Show inputs only (the global Rumble is gone: each port's own), with its picture as the race shows
    it (port 1's pad live).
  - *Ports*: the empty card shows the kinds it takes (Xbox, PlayStation, GameCube pads, the keyboard), two by two,
    and A (Enter on the keyboard) pulsing under them: held, it takes the port (2026-11-20: no words on it).
  - Checked: shots in scratchpad ctlmenu2/shots b2a, b2c, b2d (hidden lockstep runs, D:\FZero\ctlmenu-runs b2*.txt);
    the files written by `APP_INPUT_OPTIONS_TEST` steps (`tune`, `key`): a pad's Rumble off empties Rumble/Motor and
    the layout stays Alternative; the adapter port's Rumble off writes `AdapterRumble2 = False`.
- **Checked** (2026-11-16, Windows, hidden lockstep wincheck runs, menu-dev's runtime with SDL 3.4.20; a throwaway
  `--user-dir` per run: port 1 the virtual pad "Piconet Test Pad" with the Default layout, port 2 the keyboard, port 3
  the adapter; scripts in D:\FZero\ctlmenu-runs: a.txt the menu script, run.sh): every page at 2560x1440 and in the
  game's Normal (4:3) screen: ports, the Xbox page (south pressed: lit), the capture, Alternative (RT at 74%:
  "Accelerate 74%"), the GameCube page; the PlayStation, Steam (2015) and Steam (2026) pages by
  APP_INPUT_VIRTUAL_TYPE (playstation, steam = 28de:1102, steam2026 = 28de:1302: the log says "the glyphs are Steam").
  A layout change writes GCPadNew.ini (`port 1 has the Alternative layout`). Test pads: give SDL's virtual triggers
  -32768 at rest (0 is half pulled there, and lights LT and RT).
- **Adapter ports checked** (2026-11-16, lockstep wincheck, the fake adapter with controllers on its ports 1 and 3, port
  1 the adapter's, port 2 the keyboard): X frees port 1; A on adapter port 1 takes it back; Y on port 2 makes it
  adapter port 2, Y again adapter port 3 (1 is port 1's); A on adapter port 1 with port 2 focused moves it there and
  port 1 goes off. Dolphin.ini after: SIDevice0 = 0, SIDevice1 = 12, PiconetAdapterPort1 = 1.
- **The GameCube page's frame rate** (fixed 2026-11-16, owner: "when I select port 1 the FPS drops drastically"; their
  port 1 the adapter): menu_art.c kept 48 resampled images by their exact drawn size, and the GameCube page draws
  more (its callouts' m-overlay glyphs, up to five pictures each, each drawn with two shades, at two sizes), so every
  image was made again every frame on the main thread: the GC page's drawing took 30-300 ms, the game's frames fell to
  8-12 a second. Now an image is made at a ladder size (eight steps an octave, the first at or above the drawn size)
  and kept by it, 256 and 64 MB at most: a size that moves (an animation, a resized window) finds the same few images.
  The health line: "menu: N pictures made on K of the last 60 frames" when K reaches 10 (APP_MENU_ART_LOG=1: every
  frame's count; since the image service below it counts every owner's). Checked: paced, port 3 the adapter's GC page, High refresh 240: 60 game frames and 240 pictures a
  second (before 12 and 50); APP_MENU_RESIZE_TEST=1400:2800:300 (the picture's width swept up and down every frame)
  with the GC page open: images made at the ladder's steps in the first sweeps (and each new page's first frame), then
  none over the next three sweeps.
- **The image service** (2026-11-16, from the menu review; menu_gx.h "the image service"): menu_gx had 256 image
  slots in all and menu_art.c's cache could hold 256, the whole table, while the machine picker's stills hold up to
  75 + 128, the emblems theirs and the title and the lobby's course pictures theirs. With the slots gone menu_art
  resampled a picture, then failed to get a slot, and never gave back one of its own (it took its own empty entries
  first): every missing glyph again every frame. Now one pool of 1024 slots, each image counted to its owner (OTHER,
  ART, THUMBS, EMBLEMS, IMPORTS, VENUES, TITLE: `menu_gx_image_owner` around the making). Budgets: ART 256 and EMBLEMS
  192 are caches (an evict gives back the least recently drawn, never one drawn in the drawing now:
  `menu_gx_drawing`), THUMBS 204 (every still kept, never given back). A full pool asks the cache holding the most.
  menu_art.c gets the slot before it resamples; a picture that failed is remembered and asked again only once a slot
  has come back (`menu_gx_image_frees`); the shelves' emblems and the picker's stills the same (a still is a whole
  model draw: not drawn again while the pool stays full). The health line says, each 60 frames with a failure or a
  cache's give-back (APP_MENU_IMAGES_LOG=1: always), "menu: images: F failed, G given back by the caches, ...; slots
  U of 1024 (art a/256, thumbnails t/204, ...)". Checked on the GameCube page (port 3 the adapter, lockstep, 1400
  frames): 1024 slots, 148 in use (art 69, thumbnails 75, title 4), nothing failed or given back; MENU_GX_IMAGES=110
  (a pool too small for the page): 20 failed and 30 given back once, then 0 made, 0 failed for the rest (before the
  never-this-drawing rule: 3060 made every 60 frames, art remaking itself); MENU_GX_IMAGES=79 (thumbnails and title
  fill it): each page's new pictures fail once, remembered, then 0 failed, 0 made over the next eight 60-frame windows
  (before the remembering, 7-8 failed every 60 frames: the stills drawn again for nothing). Not done: art uploaded at its source size with the
  GPU scaling it (that would remove most resampling; the ladder keeps it rare already).
- **Pointer item ranges** (who owns which `menu_gx_hit` ids; a new page takes a free range): the pages' rows 0x100..,
  the Garage 0x2000-0x255F (menu_garage_ui.c IT_*: PAINT's colour picker 0x2340.., the EMBLEM station 0x2360-0x255F: its pens' picker first, then menu_garage_emblem.c K_*, its import screens from K_IMPORT 0x100: menu_garage_import.c G_*), Options 0x3000-0x3BFF (CONTROLLERS 0x3A00..), Replays
  0x3C00-0x3C30 and its rows 0x100000-0x1FFFFF (a line each, no cap; until 2026-11-18 at 0x4000.., over the question's
  and, from line 2048, the pause's), the question (menu_confirm.c) 0x4000-0x40FF and the pause 0x4800-0x48FF (both modal: asked first),
  the replay bar 0x4900-0x49FF (menu_replaybar.c, over a replay's race, the menu off),
  the lobby's machine sheet 0x5000.., Solo RACE's machine sheet 0x5400.. (+ MPICK_SHEET_HITS; TIME ATTACK's MACHINE row opens the same sheet), the main page's Stats
  0x5800 (menu.c `HIT_STATS`), Classic 0x5801 (`HIT_CLASSIC`), Practice
  0x6000-0x6820 and its machine sheet from 0x6820, the demo picker 0x7000-0x77FF, Create's MODS 0x7800-0x7BFF and
  BALANCE 0x7C00-0x7FFF (menu_create.c), Now playing 0x4A00 (menu_nowplaying.h), every list's scroll bar 0xF00000-0xF0000F (menu_ui.h MUI_BAR_HITS), presets (menu_presets.h) 0xB000-0xB1FF, Custom lobbies 0x9000-0x96FF (its editor's modes 0x9B00-0x9BFF) and
  its roster buttons on the lobby's page 0x9700-0x973F (section "Custom lobbies"), the hint row (menu_online.c `mo_hint_row`: the lobby's, the chat box's, the watch column's, Online's and Quick Play's) 0x9760-0x9769, Quick Play 0x9800-0x981F (section "The Quick Play page"), the lobby page C and its vote 0x9A00-0x9AFF
  (menu_lobby.c, menu_vote.c). Practice had 0x4000-0x4820, over
  Replays' rows, the question's and the pause's; moved 2026-11-16. Solo RACE's machine sheet had no pointer branch
  (the mouse could neither hover nor pick there); now wired as Practice's (menu.c `race_pick_open`). Checked (paced,
  scripted pointer): hover moved the focus over three machines, a click picked MIGHTY HURRICANE, RACE's MACHINE row
  showed it.
- **Exactness**: the demo, menu off, 1800 frames, `--trace`, the virtual pad holding south from field 300 through the
  Default layout: menu-dev's program (b3ef41c4) and this branch: trace.txt and trace.txt.states byte-equal (1682 steps).
- **The analog accelerator drives** (a race from snap-before-1L.win, 2400 frames, `--dump`; seat 0's speed at
  machine +0x17C and port 1's control record .bss 0xA88 at the end): Default with RT at 81% gives record
  `00 00 00 64 00 00` (RT is the GameCube R: a slide) and 0 km/h; Alternative, the same RT: `00 00 00 00 51 00`
  (accelerator 81, no digital A). Speeds: RT 81% from field 1800 (after GO) 950 km/h; 96% from field 1300 (through the
  countdown) 703 km/h; Default with south (A) held from 1300: 688 km/h. **Corrected 2026-11-16**: these speeds are
  read at frame 2400, after the unsteered machine has hit the walls (from about frame 1900), so they do not measure
  the start. An earlier line here said a partial pull held through the countdown (81% and 60% from field 1300) left
  the machine at 25-29 km/h for the race: that reading came after the crash too. There is no start rule against a
  partial pull. Shots (scratchpad `ctlmenu2/shots/dr-shots81ref`: RT 81% from field 1200, GO at about field 1313)
  show the game's rocket start: 256 km/h just after GO, 628 km/h 1.4 s later, 826-986 km/h down the straight. A rule
  that made the countdown all or nothing (owner decision of 2026-11-16, made on the old reading) was tried and taken
  out again (owner, the same day): the analog amount goes through in the countdown as before, and a partial pull revs
  and gets the rocket start. For a start's speed, read it in the first seconds after GO (shots or a dump at a
  frame there), not at the end of an unsteered run.

## LAN (removed 2026-11-17)

Online -> LAN (the servers heard on the local network, a join by address) was removed on 2026-11-17 by the owner's
decision; a separate LAN server program is the later way. The last tree with it is native/dev at 4ab59999
(net/README.md "LAN").

## Create: MODS and BALANCE (native/create-menu, 2026-11-17)

The owner approved a main-page section for what players make or collect (Forza Horizon's Creative Hub in spirit).
CREATE is the main page's fourth row (SOLO, ONLINE, GARAGE, CREATE, REPLAYS, OPTIONS, EXIT); its page is a 3D rows page
as SOLO's (PAGE_CREATE: Solo's camera, CREATE kept as the anchor), rows MODS (its value "3 on", `mc_row_value`) and
BALANCE. Tracks and Rulesets are not shown until they exist. MODS and BALANCE are flat pages as Practice's under SOLO
(PAGE_MODS, PAGE_BALANCE; `create_flat` in menu.c), drawn and driven by `menu_create.c` (`mc_*`, menu_create.h, the
contract with the program's app_mods.cpp and app_balance.cpp: the Replays data path).

- **The main page's seven rows.** `ROWS_MAX` 7; the rows are named (`ROW_SOLO` .. `ROW_EXIT`, menu.c) instead of
  numbers. `rows_low` 2 keeps SOLO where it stood (until 2026-12-06: the list is now fitted into the picture, "The
  rows fit the picture", and at 16:9 it moves). The X Drive and Y hints' hit ids were the main page's 6 and 7 (a
  seventh row's id is 6): they are now the title view's 6 and 7 (`HINT_PICKER`, `HINT_DRIVE`: the title takes no row
  hits). seam-check.sh's replays and shown cases walk down four rows to REPLAYS (they walked three).
- **MODS.** Chips Folder..., Import..., Open folder (MC_ADD_FOLDER, MC_ADD_FILE, MC_SHOW); in their line the import
  under way (its name, a bar of done/total, the chip Cancel: MC_CANCEL) or else the last refusal (amber); "Restart to
  apply" at the right of the page's word while `restart`. A card a mod, the first on top: its place, its picture (the
  program's RGBA8 written into a host image, owner MODS of the image service, a few a refresh, freed when the mod
  goes), or a Raised plate with its name in the display face; its name; the tag "Single player" (its reasons float
  under it while the card has the pad's focus or the pointer is on the tag); the setting rows' switch. An off card's
  picture and name are dimmed. The focused card shows two arrows (its place up, down).
- **BALANCE.** Chips Add (MB_ADD), Open folder (MB_SHOW); the packs under two headings, BUILT IN and YOURS, name with
  its version ("GX Unleashed v5": the file's `version` line, which every pack file has since 2026-11-19, a file
  without it refused; the same label on the main page's Stats, Practice's Stats line, the pause menu and an online
  card's back) and author; the player's own can be removed (MB_REMOVE); the last refusal in the chips' line.
- **Controls.** Pad: Up/Down a card (Up past the first: the chips, Left/Right among them, A presses one), A on/off,
  L/R move the mod up/down, Y Remove (then A Remove, B Keep: until 2026-11-20 Y held 0.8 s), X Import..., Z Open
  folder, B back to CREATE. Keyboard: arrows, Enter, Q/E, Y, X, Z, Esc. Mouse: the pointer's card or chip takes the
  focus; a click on a switch, a chip, an arrow or a hint acts; the Remove hint pressed and held removes; the wheel
  scrolls (as Replays': a click with LEFT/RIGHT). (Until 2026-11-18 the card's region was drawn last and took every
  click on its switch, arrows and tag: the last region drawn wins a point. It is now drawn first; checked with two
  mods in a throwaway --data: a click on the first card's switch turned it on, a click on its down arrow moved it
  down, mods.json says both.)
- **MENU_CREATE_TEST=1**: menu_create.c sets the hooks itself (when the program set none) to made-up lists: 8 mods
  (four on, one Single player with two reasons, one with a generated picture, an import at 40%), 5 packs (two the
  player's). Their acts change the lists ("menu: create test: ..." lines).
- **Checked** (wincheck, hidden, lockstep, MENU_CREATE_TEST=1, a pad script: MAIN down to CREATE, MODS: a card off,
  moved down, the Single player card's reasons, Y held removed it, up into the chips, Right; back; BALANCE down to
  YOURS): PASS; shots ~/projects/mode-notes/wincheck/create-menu-2 (main page's seven rows, CREATE) and create-menu-3.
  A dark shape at part alpha over the panel showed light (the scene through it), so the cards use solid tones and are
  cut at the panel by the scissor (`menu_gx_clip_push`); only their words fade at the ends. The pointer is not
  checked (it needs a paced run).
- **The launcher's pages, act for act (native/create-dialogs, 2026-11-20; owner: "the dialogs that they open and stuff
  they request aren't correct ... this is stuff that already exists in live").** The source of truth is the launcher
  0.6.5's Mods page (Views/ModsView.axaml(.cs), ViewModels/ModsViewModel.cs, ModTreeViewModel.cs, AppState.Mods.cs)
  and its stat pack picker (Views/StatPackPicker.cs). What the pages ask now:
  - **Folder...** (chip 1, first as in the launcher): the folder dialog "Import a mod's folder" (kind 7).
    **Import...** (X; chip 2): the system's file dialog "Import a mod", one filter "Mods" (*.zip *.7z), one file, no
    start folder (app_dialog.cpp kind 4).
    Both greyed (no click) while a mod is looked at, chosen or unpacked, as the launcher's Idle. A hidden run opens
    none and says what it would ask: `create: Import...: would ask: the system's file dialog "Import a mod", filter
    Mods (*.zip *.7z), one file, start: none`. The dialogs take their titles through SDL_ShowFileDialogWithProperties.
  - The pick is looked at (the import's survey: the chips' line shows its name, a bar and **Cancel**); a refusal goes
    to the warn line in the launcher's words. A mod of one part is then imported whole at once. A mod of several
    parts shows **the chooser** at the top of the list: its tree (the top row the whole mod, its folders with a tick of
    all, some or none and an arrow, its own text files, which open to their words), then **Cancel** and **IMPORT**
    (IMPORT only with a part ticked). B is Cancel while it shows. The ticks start as the import's defaults (every
    part but optional, other-region and, of lettered alternatives, all but the first); a press ticks a row all, or
    none of it when it was all ticked (ModTree.Press: the launcher's tree does not hold alternatives to one, and
    neither does this).
  - **A card** (no place number: "Mods on top take priority" over the list says the order): its picture (its own,
    else the disc's picture of the first course it touches, else its name's first letter), its name with an arrow
    where it has a tree, the tags **Single player** (amber) and **Code not used** (ModGuard.CodeWhy), their reasons
    on hover or with the pad's focus; its switch; on the focused card up and down, **Remove** (then **Remove** in red
    and **Keep**: A removes, B keeps), and **Stat pack** where its car data changes the race (the C-stick right). The
    pack is made of the car data's differences from the disc (mods/statpack.h, StatPackImport.Differences, version
    1) and written into the Balance folder, so Balance, the main page's stats setting and the lobbies' lists have it;
    the card then says **Show pack**, which opens the Balance page at that pack.
  - **A card's tree**: pressed (the pointer on its face, or Right with the pad; Left shuts it), a card with parts or
    text files opens its tree under itself, the launcher's ModTreeChoice: ticks saved at once (mods.json) and used
    from the next start; a mod of the first form shows its ticks only. A text file opens to its words (read on the
    worker), a line of the list each.
  - "No mods" when there is none. Open folder (Z) and "Restart to apply" are this program's own.
  - **BALANCE**: Add (X) opens "Choose a stat pack", one filter "Stat packs" (*.fzstats) (kind 5); the file is read
    whatever its name, refused in the launcher's words ("That file can't be read.", "That file is too big for a stat
    pack.", "Not a stat pack: ..."), else copied in as NAME.fzstats. Remove asks Remove or Keep, as a mod's (no hold).
  - Pad: on a card A on/off, Right/Left open/shut its tree, L R move, Y Remove, C-stick right Stat pack / Show pack;
    on a tree row A ticks (a text file: opens), Right/Left open/shut; on the chooser's buttons Left/Right and A.
  - **The game's folders, not the Desktop** (the owner over the launcher, 2026-11-20: "it should all be folders that
    the game uses"): every system picker opens in its kind's folder, made when missing (app_dialog.cpp KindOf: Mods for
    Import... and Folder..., Balance for Add, Emblems for the emblem station's Browse, Saves for Options' Import save,
    Ghosts for EXPORT GHOST; Options' STORAGE the folder the row has now, its disc row the current disc's folder; the
    first start's disc screen has no folder of the game's yet and opens where the system likes). The launcher's
    titles and filters are kept. A hidden run's line says the folder: `start: D:\...\Mods`.
  - **What the player puts in the folders shows with no picker**: Balance's YOURS is the Balance folder read again as
    the page opens, and as the main page opens (`menu_stats_scan`), whose Stats steps through the same list. In MODS, the Mods folder's .zip, .7z and folders
    with no manifest (`WaitingIn`, read with the list: never a mod's own folder or a `.part`) are listed under
    **IN THE MODS FOLDER**, each with **Import** (A, or the button): looked at as a picked file is (the chooser for a
    mod of several parts). One imported (a mod whose id, `ModImport::Id` of its file name, is in the list) shows no
    more; the file itself stays where the player put it.
- **Left out**: a card's pointer drag to reorder, any "selected" pack (the stat pack setting is elsewhere). Lines past
  256 (tags: 128) take no pointer.
- **2026-11-20 (native/r070-mods).** Classic lays the offline set of the mods that are on (app/README.md "The original
  game"); the Garage's MODS shelf lists the machines this start's mods lay files of, each a still made as the machine
  races (its `_p` archive, its own texture set: the select's `sv` set, which the stand and the grid use, is what a skin
  mod such as AM Tron's Golden Fox leaves stock). Checked hidden with that mod: MODS 1, Golden Fox in the mod's
  black and gold (STOCK's cell yellow), at the default size, at auroraSize 3 and on a copy of the owner's data.


## Rewinding the drive (native/drive-rewind, 2026-11-19; the owner: "the main menu should have the ability to rewind as well. Maybe the C-Stick to do this? Only when driving of course. It should pass as an easy to enter practice mode")

While the player drives the menu's demo (X, section "Driving the demo"), the C-stick rewinds it. Practice's rewind
does the work; there is no second rewind (memory: one rollback library).

- **Controls.** Hold the C-stick left: the picture stands and scrubs back, at the speed Practice's stick gives
  (`practice::ScrubSpeed`: slowly at the least tilt, 1x, up to 8x at full tilt). The C-stick read is the SDK's clamp of
  it (PADClamp's C-stick region: 15 of the raw value off, reach 59; section "Rewinding with the C-stick", "The tilt"),
  and `C_STICK_FULL` 52 counts as Practice's full tilt. Hold it right to go forward
  again; it never goes past the newest moment. Let go and the picture stays at the moment shown (owner 2026-11-19);
  A resumes: Practice's 1 s countdown runs (3, 2, 1, in the same look), then the race goes on from the moment shown
  and everything after it is dropped. L and R step one frame back and on; tilting again during the countdown stops
  it where it is. The same in every Practice: section "Rewinding with the C-stick". On the keyboard pad the C-stick
  is `J` (back) and `L` (forward) by default, whatever the player mapped. Mouse: none yet. A proposal: hold the right button and drag left or right, which the drive leaves
  free.
- **The hint** sits at the bottom left: the C-Stick glyph of the controller in use (the keyboard pad's key when typing
  drives), a left triangle and "Rewind". It moves up above the inputs display when that is on. While the picture stands,
  "A Resume" and "L R Frame" sit under the timeline's left end (x 360, y 950), and the pause menu's timeline is drawn
  with a hit box of its own (the pointer: section "Rewinding with the C-stick") (`mpz_draw_drive`, menu_pause.c; y 870, from x 360 to W-360: short of the course map's spot, x W-329 .. W-81, so nothing of the bar runs under the map; `DRIVE_BAR_X1`).
  The countdown's figure is at W/2, 470.
- **How it works.** `practice_session.cpp` Drive* runs a Practice of its own over the shown demo, which is not one of
  the core's sessions: its own Session (practice, seat 0), its undo log and keys over the demo's memory window
  (`app_core.cpp` InShownWindow), no files (`Words{.reach = practice::DRIVE_REACH}`). `practice::HoldToRewind` turns the C-stick into
  Practice's pad: a tilt is START, then the stick; A is START again. The hook is in app_step.c `drive_rewind`. It
  is called before every step once the demo's row is in the ring, and from `net_timed` for every step run again. The
  buffer is 2 min since 2026-11-20 (`practice::DRIVE_REACH`, 7200 steps; it was Practice's 5 min, `practice::WINDOW`,
  18000 steps): section "Save states in the drive".
- **Start and end.** The buffer begins at the pad's second step in the seat. When it began at the first, every moment
  shown after a rewind still had the chase camera's record in the CPU demo's mode 2 (`.bss 0xF6C` +0xA8), where
  fn_1_90E0 steps the view through the TV camera's transitions: the view went from 0 to 4 over one scrub (rw5,
  2026-11-19). START drops the buffer, every entry and key. If the picture is at an earlier moment when START comes
  (paused or counting down), one more frame runs the race on from that moment at once on the CPU's row, then the
  buffer is dropped. The course switch never cuts in: the demo's own switch is held while driving and for
  DRIVE_GRACE steps after.
- **The game's C-stick.** While the drive holds the seat, port 0's C-stick across goes to the rewind, and the game
  reads it centred (`app_pad.c`, `app_drive_takes_c_stick`). The stock game reads no C-stick in the race with its
  default controls: in two runs on course 8, one with the C-stick held left and down, all 1192 pictures and every
  seat record were the same. Its controller screen can still give the C-stick's axes a control (fn_1_1DF0 bits 16-19,
  read into the record by fn_1_21E4). A player who mapped one loses it while driving the menu's demo; the rewind wins
  there. In races the game gets the C-stick as ever. The menu's camera gets no C-stick while driving either.
- **Sound and music (owner 2026-11-19, on the first try copy: "Rewinding broke the music. Check the replay system").**
  The replay's scrubber and every practice handle sound three ways, and the drive now takes all three from the same
  code:
  1. The sound system's memory is never rolled back. That covers sound.c's .bss (the music word, the players' handles,
     the track word), the sound heap, the face board and the file loader. The host writes the list
     (`sim_untracked_write`, sim_frame.c, at CONTROL+0x700), and the undo log reads it as it starts (undo_log.cpp
     PutBack; scrub.cpp: "memory never rolled back (the sound system's ...)").
  2. Steps run again are silent: the mute word CONTROL+492 at SILENT, written by ShowMoment and the scrubber.
  3. While the picture stands, the host's gate lets the race's sounds down over 100 ms and the music plays on
     (`app_sound_race_stands`).
  The fault: the drive started its log before the host had written that list (the demo is no core session, so
  `net_timed`, which writes it before every core step, had not run). The log was taken with "0 pages and 0 parts never
  rolled back"; a practice's has 286 pages and 25 parts. So every rewind also put the sound system's memory back.
  `drive_rewind` now writes the list before the drive's start and before each frame's hook, as `net_timed` does. The
  core says "fzgx: drive: warning: no memory is listed as never rolled back" if it is ever missing again. The music
  is not paused while the picture stands, as in GX's own pause, so after the countdown it goes on from where it is,
  never restarted.
  - The check without ears: APP_MUSIC_LOG=1 logs, once a second, the music voice's advance (stalls, jumps), the
    other voices running (sound effects left on after a rewind show as a count that stays up), and every change of
    the game's music player's state or track word. Drive runs mus-fix3/fix4 (course 8, a 7 s rewind and back): one
    second-line at 44100 after another before, during and after, 0 stalls and 0 jumps, the player playing (3) on the
    same track throughout, the other voices back to the same 16-23 after the countdown. The undo log's own line
    matches a practice's: 286 pages and 25 parts never rolled back.
  - The same runs without the list (mus-nofix3/4) showed no difference in these numbers. They watch the player's
    state and the voice's position, not the stream's content: the fault is shown by the undo log's line and the core's
    warning, which the check reads.
- **Checks (Windows, 2026-11-19).**
  - rw1/rw2/rw7, course 8: rewind, forward, let go, branch. 509 steps were run again with 0 differing, and 261 steps
    resumed on the same inputs with 0 differing. The undo log held 122 MiB at most and the keys 14 MiB.
  - leak4: six drives in one run, each rewound and handed back while rewound or counting down. Every hand-back was
    "the seat goes back ... the race runs on from there at once", and the CPU drove the next step. The demo's watchdog
    stayed silent under APP_DEMO_STRICT=1. The process's commit at each drop was 1383, 1389, 1382, 1383, 1387 and
    1392 MiB, from a first start of 1373: no growth from drive to drive.

## Rewinding with the C-stick (native/practice-rewind-cstick, 2026-11-19; the owner: "rewind in practice is a bit broken, can we make it work the same as in the main menu? C-Stick?", then "It should require you to press A still to resume" and "L & R should advance or rewind 1 frame")

The drive's rewind and every Practice's are one: `practice::HoldToRewind` (practice.h, practice.cpp) called from
`practice_session.cpp` Frame for both, with the one hint and timeline (`mpz_draw_drive`, menu_pause.c).

- **Controls.**
  - Hold the C-stick left: the race stands and scrubs back at Practice's speeds (0.25x at the dead zone's edge to 8x
    at full tilt); right goes forward again, never past the newest moment.
  - Let go: the picture stays where it is, with the timeline up. The C-stick scrubs again from there.
  - L and R: one frame back or on (a game step, 1/60 s). Held: again after 0.35 s (`STEP_DELAY` 21 frames), then 15 a
    second (`STEP_EVERY` 4). Never past the newest moment. A stepped frame is shown as a scrub's moment is: silent
    (the mute word), the sound system's memory never put back.
  - A: resume. Practice's 1 s countdown (3, 2, 1), then the race runs on from the moment shown; what came after it is
    dropped (a branch). A held from the race when the tilt came resumes nothing: it takes a press.
  - Tilt during the countdown: it stands again where it was.
  - Practice: Start still opens the pause menu, racing or while the C-stick's picture stands (from there the pause is
    Start's, with its menu; the press itself resumes nothing). The D-pad's save and load are unchanged. The drive:
    START hands back to the CPU from the paused picture too.
  - Keyboard pad: the keys mapped to the game pad's controls, by default C-stick `J`/`L`, A `X`, L `Q`, R `W`, Start
    `Enter` (app_input_map.c's layouts). Enter is the pad's Start there, so it opens Practice's pause menu and is not
    a resume key.
- **Hints.** While racing: the C-Stick glyph, a left triangle, "Rewind" (bottom left). While the picture stands:
  "A Resume" and "L R Frame" under the timeline's left end. The glyphs are the race pad's
  (`MENU_GLYPH_RACE_A/L/R`, menu.h): the controller's buttons, or the keyboard pad's mapped keys, never the menu's
  Enter.
- **The tilt (2026-11-19, native/rewind-deadzone).** The owner's first drive on a real GameCube controller stood at
  its first step and never resumed ("it would just get stuck on the rewind and I couldn't unstuck it"): app_pad.c gave
  the rewind the C-stick with the origin taken off but not the SDK's clamp, and the rewind's dead zone was 6 of that.
  A GC pad's C-stick rests a few counts off its origin, so the rest was a tilt from the first frame: the race stood
  at the buffer's start, and A never resumed while the stick counted as tilted. (FZGX_PAD's and the virtual Xbox
  pad's sticks rest at exactly 0x80, so no test saw it.) Now `app_pad_status` gives the rewind PADClamp's own result
  (`clamp_stick` with the region of main.dol's data, the C-stick's 15/59/31), for every pad alike (the GC adapter,
  SDL's controllers, the keyboard pad), and `HoldToRewind::Merge` takes a tilt from half the clamped throw
  (`C_STICK_START` 30 of 59) until the stick is back under a quarter (`C_STICK_RELEASE` 15): hysteresis. A drive or a
  practice never begins in a rewind: a C-stick held as it begins counts only once it has been seen at rest. Each start
  logs the resting values: `input: the C-stick for the rewind: raw X Y (the origin X Y), X Y off it, clamped X Y`.
  Core test `TestTheCStickTakesAClearTilt`.
- **Where A, L and R are read.** From the host's pad as it is now (`Host::RewindButtons`, app_pad.c), not the game's
  record of its pad: while the picture stands that record is the shown moment's, put back with the rest of its memory.
- **The timeline's places.** `practice::Rewind` keeps the stood steps' stretches (`m_stood`; a stood step is one run
  while paused or counting down) and maps a step to its place on the timeline (`Timeline`: the stood steps below it
  not counted) and back (`StepAt`: a place's step, the end of its stood stretch, which looks the same as the race moment
  before it). The bar (`TellTheBar`, the drive's `DriveView`), the save's mark, the host's seek (`ReplayScrub`, the
  pause menu's and the pointer's), the stick's scrub (`Scrubbed`) and L and R (`StepBy`) all move over places, so the
  stood steps are never moments to pass through. They stay steps everywhere else: the line kept for the replay, the
  front, the reach and the keys are unchanged (core test `TestTheTimelineLeavesStoodStepsOut`: 662 stood steps kept in
  the line, none on the timeline). pal5: after an A resume the next pause's front was the race's own 3.217 s, the
  countdown's second not in it.
- **The countdown keeps the timeline** in Practice as in the drive: the C-stick's countdown gives the pause menu no
  figure (`app_pause.c`), so `mpz_draw_drive` draws the figure over the timeline (pal5).
- **The pointer** while it stands, as over a replay's bar (`mpz_drive_*`, menu_pause.c; routed in menu.c's pointer
  layer while `s_drive_drawn`): hover tones a part, a press on the timeline takes it (the scrub look) and the picture follows the drag,
  release leaves it paused there; "A Resume" clicked resumes (the countdown), the L and R glyphs step a frame, the wheel
  over any of them too. The asks go to the core as the pause menu's do (`app_core_practice_seek`, a place;
  `app_core_practice_resume`), for the drive and Practice alike (practice_session.cpp Frame reads `ReplayScrub` and
  `PracticeAsk` for both now). Not checked in a run: a hidden test window's size is 0, so the script's mouse never
  lands in it (pm4: the pointer never valid); the owner's try is the check.
- **No analog cursor.** A pad's C-stick past a quarter moves the pointer (app_input.c, the analog cursor); while the
  rewind has the C-stick it no longer does (pm2 showed the pointer sliding left with every rewind).
- **The clock.** The overlay's fades run on the race's clock (`s_rs_now`) in a race: the menu's own clock stands while
  the menu is off, so the timeline never faded in over a Practice (seen in pal1, fixed in pal3).
- **Practice's faults found (2026-11-19, Windows runs on course 8).**
  - Rewinding took four inputs and a menu: Start, down twice to REWIND, then hold the stick (prw2). Now: hold the
    C-stick.
  - The timeline held frozen moments. With `Words::stands` every frame paused at the front and every frame of a
    resume's countdown is a step of its own (stood: the race does not move), and each one went on the timeline. A
    second in Start's menu added 60 steps where nothing moves: in prw2 the pause opened at 966 and the timeline's front
    was 1064 when "back 300" was asked. After an A resume the countdown's 60 stood steps were there too: pal3's next
    pause had its front at 619 where the race had run some 558. Fixed (the coordinator's decision, 2026-11-19): the
    timeline shows and seeks over the race's own steps only (below, "The timeline's places").
  - What works: every step run again matched its first run (prw2; pal3: 437 checked, 0 differed). The music log
    showed no stall or jump in any run.
- **Checks (Windows, 2026-11-19).**
  - alr3, the drive: tilt, let go (the race clock stays at 250), L (249), R held 40 frames (+5: 254), A (the countdown,
    then "the race goes on from step 254"), a second tilt, then START from the paused picture ("the seat goes back ...
    the race runs on from there at once"). 369 steps run again, 0 differed.
  - pal3, Practice: tilt (481 to 90), let go, L (89), R held (94), A (the countdown, then on from step 458), a second
    tilt, then Start: the pause menu opens over the moment shown (387). pal2: Start held five frames over the
    C-stick's pause opens the menu and resumes nothing.
- **The game's C-stick.** While a Practice runs, port 0's C-stick across goes to the rewind and the game reads it
  centred (`app_drive_takes_c_stick`, app_step.c), as in the drive. Modes read only the seat's steer, accelerator,
  brake and boost, so no mode reads it. In other races the game gets it as ever.

## Save states in the drive (native/drive-save, 2026-11-20; the owner: "Menu I think max 2 minute" and "we need save states although I'm not sure what button for that, c stick up and down?")

The drive's rewind reaches back 2 minutes, and the C-stick saves and loads in the drive, Practice and Solo's practice
race: up saves, down loads (the coordinator's choice of buttons).

- **What the player gets.**
  - The drive: C-stick left rewinds as before; up saves the moment on screen; down goes back to it (Practice's 1 s
    countdown, then the race runs on from the save). One save; a new one replaces it. A load while the picture stands
    after a rewind, or during the countdown, does the same.
  - Practice and Solo's practice race: the same C-stick up and down, beside the D-pad's right and left, which stay.
  - The save goes when the drive ends (START hands back, or the D-pad's course switch), or when it falls out of the
    reach (2 min back in the drive, 5 min in Practice), or when the race branches from before it.
- **Hints, drawn (no sentences).** The racing hint row: C-Stick glyph ◀ Rewind, ▲ Save, ▼ Load (each with the C-stick
  glyph of its direction, `MENU_GLYPH_RACE_CUP/CDOWN`, menu.h, resolved in app_input.c `control_of` as "C-Stick/Up"
  and "C-Stick/Down": the pad's own stick art, the keyboard pad's mapped key, and the triangle beside it says the way). "Load" stands at 40% while no save is set (`LOAD_IDLE`); at a new save
  "Save"'s word is the save's gold, fading back to white over 0.8 s (`SAVED_GLOW_S`). While the picture stands the
  same two follow "A Resume" and "L R Frame", and the timeline carries the save's gold mark. `mpz_draw_drive`,
  menu_pause.c (`cstick_hint`); the save's place is the core's: `DriveView`'s and `app_core_practice_view`'s `save`
  (the one save as it is now, a timeline place), so the mark goes with the save.
- **How it works.** `practice::HoldToRewind::Merge` (practice.h, practice.cpp) takes the C-stick's two axes: a push up or
  down from rest, past half the throw (`C_STICK_START`) and more vertical than across, is Practice's D-pad right or
  left for that frame (`BUTTON_RIGHT` save, `BUTTON_LEFT` load: `Rewind::Next` as ever); one push, one save, until the
  stick is back under a quarter (`C_STICK_RELEASE`). A tilt across that began first stays a rewind; a push that began
  vertical never becomes one. START in the same frame goes first (the save waits a frame). The drive's C-stick comes
  with its hook (`DriveRewindHook`'s `c_stick_y`, app_step.c), a practice's from `Host::RewindStickY` (app_pad.c
  `app_pad_drive_c_stick_y`: PADClamp's value, up positive). Core test `TestTheCStickSavesAndLoads`.
- **The game reads no C-stick vertical in a race.** Read through the decomp: only the debug camera (gated by its
  flags), live_camera's gated path, two physics functions with no callers, port 2's car debug and the results scene
  (bg_win, where the C-stick is not taken). Checked: two drives on 0a8a9249, one with the C-stick held up then down
  (that build still passed the vertical to the game), gave byte-equal traces and states (2482 steps) and 2492 of
  2492 equal picture sums. The game gets a centred C-stick while the drive or a practice has it, as before.
- **The reach.** `practice::DRIVE_REACH` 7200 steps (`Words{.reach = practice::DRIVE_REACH}`, practice_session.cpp
  Begin); Practice and Solo keep `practice::WINDOW` (18000).
- **Memory (Windows, hidden drives at 2560x1440, the undo log + the keys as the drive logs them, MiB).**

  | Driving | Before (5 min reach) | After (2 min reach) |
  |---|---|---|
  | 1 min | 457.1 + 63.7 | 457.1 + 63.7 |
  | 2 min | 934.4 + 141.8 | 934.4 + 141.8 |
  | 3 min | 1426.6 + 224.1 | 1413.3 + 161.6 |
  | 4 min | 1901.2 + 306.4 | 1874.2 + 166.1 |
  | most | grows on: ~2.4 GiB + ~385 at 5 min (by the slope) | 1883.8 + 167.6 at 4.5 min |

  The keys stop at ~168 MiB. The log stops near 1.9 GiB, not at the first two minutes' 0.93 GiB: once entries are
  dropped, each new step's lists are the spare lists of dropped ones (undo_log.cpp `DropEntry`/`TakeSpare`), which
  keep their room. A drive with a 600-step reach showed it: 602 entries held, 64 MiB of content in 153 MiB of lists
  (75 MiB at the first pass). By the same measure a 5 min reach would have gone on towards ~4.6 GiB (an estimate).
  The lists' room is the undo log's (native/switch-hitch measures the per-step cost); this branch changes the reach
  only.
- **Checks (Windows, 2026-11-20).**
  - ds-drive-save, the drive (`--exact`, trace): save at step 1282, a load from 1582 (300 steps dropped), a load from
    a rewind (the picture at 1190), a save while the picture stood (1310) and its load. Every run again of the saved
    moment had the first run's checksum and seat 0's place (step 1281: 80164c28, 2452.6960 -2539.8406 -988.5393;
    step 1309: b09e7a72); 0 steps differed.
  - ds-mprac2, Practice started from the menu (Solo, PRACTICE, START; Mute City): save at 718, a load from 1018 and
    one from a rewind (the picture at 545); after each the memory was the saved moment's (f1672d2c, 120.2001 18.8168
    -398.0908); 114 steps run again and 199 resumed, 0 differed. Pictures: Save gold at the save, Load dim before it,
    the standing hints and the save's mark.
  - ds-prac4, Practice from a launch file (the exact gate's practice, autopilot): save at 551, two loads, then its
    recording played: 969 of 969 steps compared, 0 differed.
  - ds-switch, on a copy of the owner's data: save, then the D-pad's course switch: the rewind and its save dropped
    ("saves 1, loads 0"), the new course's drive began with none, and C-stick down twice loaded nothing (Load dim).

## The course intro skipped (native/race-start, 2026-11-19)

The owner: "let's skip the course intro as well. Course intro gets in the way of seamless course loading IMO. Is there a
better way to fade in to the race that looks more natural?"

### Where each race start showed the course intro (before this branch)

| Start | Course intro | Where it ran |
|---|---|---|
| Practice (its Race and its modes; the old Solo RACE: same path) | whole, about 850 fields (14 s on Mute City) | in the shown race, from the cut (app_races.c waited at its first picture) |
| Grand Prix, Time Attack (Solo modes, unreachable while `MAIN_SOLO` is 0) | whole, the game's own flow (0x25, 0x26, 0x27) | in the shown race |
| Online (racer, watcher, rejoin) | cut short (core.cpp `CutTheIntro`, owner 11-17) | behind the demo, to its gate |
| Replays page | cut short (core `CutTheIntro` "replay") | behind the demo, unseen, to its GO |
| Classic (the original game, another process) | whole, the game as it shipped (kept so: `app_original_on`) | its own process |

Where the time went: the intro is the game's phase 0x27, its countdown `.bss 0x26C28` from `fn_1_101C0()` (about 850 on
course 1), run before the race's first step. The game's own skip (`fn_1_391F0`: player 1's A or START) can only be taken
once the intro's fade from black is done and the course's loads are idle: about 140 fields in, then 30 fields of
closing fade. So the shortest intro the game allows is about 170 fields (2.8 s), and that is the part we keep, unseen.

### What changed

- **The game's own skip, as a site row** (app-sites.tsv, `fn_1_391F0`): `|| app_intro_skip()` beside the pad's A/START
  test. With it the game itself puts the countdown at 30 and starts its closing fade, exactly as a player's START would
  (the core's `CutTheIntro` writes the same word from outside and so misses the fade's start and its sound flags). It is
  each race's own word (`app_direct.c` `app_intro_skipped`, SIM_INST), set where the race is entered: `race_enter`
  (Practice / Solo: Options' setting; the lobby's race: always), `view_enter` (always), app_solo.c's old-way set-up
  (the setting). The demo never sets it; in Classic's process `app_intro_skip` is 0 whatever is set (`app_original_on`).
- **The switch**: Options > GAME > "Skip course intro" (settings.json `skipCourseIntro`, on by default; off: the view of
  the course first, as in the original game). Online races always skip it (owner 11-17). Tests: `APP_COURSE_INTRO=skip|show`.
- **The wait moves to the gate**: a race of the menu's whose intro is skipped no longer waits at its first picture
  (which would show the course's fade from black and at once the closing fade); it runs on behind the demo to its gate
  (the intro's last frame, `app_step.c` `core_session`, `app_races_bg_countdown`) and the cut shows its first step:
  the countdown, as a race of the lobby's. Its intro fields are not drawn (`app_races.c` `intro_unseen`) but its last 4,
  so the gate's frame is a whole drawn frame for the warm-up. Drawn, those ~176 fields took 1.9 s of slices beside the
  paced demo with some of 77 ms (run p-b1s); unseen, 179 ms, the longest 7.5 ms, 0 over budget (p-b2s).
- **Exactness**: the intro is before step 0. A Practice race with the intro skipped against the same launch text in a
  fresh process of the base build (intro whole): trace and states equal over all 1451 steps (p-b2 / p-fresh); against
  the base build's own menu race 738 of 738.

- **Replays, with and without the intro** (launch-file playbacks, headless, 2026-11-19): a Practice race recorded with
  the intro skipped (this branch) played in the base build (native/dev babaa14e) and in this one, and one recorded by
  the base build (intro whole) played in this one: 1430 of 1430 steps, 0 differed each; the landing's replays from
  earlier builds in this one: m102 5139 of 5139, r4-c43 664 of 664, 0 differed. (Playing them from the Replays page
  headless stood after "undo log: guard on at its step 1" in the base build as in this one, 170 s cap: not this
  branch's; not looked into.)
- **The course switch and seamless loading**: the demo's course switch (`app_demo_switch_now`) never had an intro (the
  demo's attract start), and a race prepared before START (README app "A race prepared before START") was loaded and
  warmed behind the demo already; what stood between START and racing was the intro, run in the shown race after the
  cut: about 850 fields (14 s) on Mute City, and longer on courses with a longer fly-over. Skipped, the intro's
  shortest form (about 170 fields, the game's own minimum) runs behind the demo, undrawn and faster than real time
  (the race at its gate 744 ms after it was made, run p-b2s, against 530 ms to its first picture before), so START
  shows the countdown at once.
- **Not done here**: how the race comes in after the cut (the scene load) is "Scene load (VR) handover" below.

## Scene load (VR) handover (native/race-start, 2026-11-19; for the scene-load coordinator)

The owner's direction since: one presentation system for every scene that appears (the race start, the demo's course
switch, a replay's start), drawn from the real scene as a green wireframe sweeping out from the player by depth, colour
filling in behind the front (Chapter 1's movie as the colour/line/timing reference only). Nothing of that is built.
What exists, on branch **native/race-in-proto** (commits 3f93b42b + 901e966e on top of native/race-start's intro skip;
not to land as is):

- **Today's race start, seen** (shots p-bases, p-b2s): START cuts from the menu over the demo to the race's first frame,
  black, then the game's own fade from black (fn_8006CE44's full-screen quad, alpha from fn_8006CE1C; about 15 frames)
  into the countdown's chase camera; the menu is gone in one frame. With the intro skipped that is the whole start.
- **The flow a reveal hooks into** (all on native/race-start): START or the prepared race's go -> `app_direct.c`
  `race_behind_frame` (the shown demo's frame) asks `app_races_want_cut(1)` once the race behind waits, warmed
  (`app_races_race_warmed`: its textures sent and its warm-up frame drawn hidden; that is the readiness signal today) ->
  `app_races.c` `app_races_cut` at the frame's end -> `app_direct_race_cut` -> `race_shown` (the menu off, the race
  alone). With the intro skipped the race waits at its gate (`app_races_bg_countdown`), so the cut's first frame is
  step 0, the countdown; the countdown's ~6 s are the natural time for a reveal.
- **The prototype's pieces, reusable** (menu.c section "A race's way in" on native/race-in-proto):
  - a gate before the cut: `menu_racein_cover(ready, same_course)`, called from race_behind_frame, returns 1 when the
    cut may come (the picture kept with `menu_gx_fade_keep` and laid whole, or a plate across);
  - the camera after the cut with the menu off: `menu_step_camera` answers from `ri_step_camera` (written into the
    game's record for the drawing only, menu_game_camera_apply's way, put back before the next camera task) and the
    pictures between ask the same move (`app_menu_view_between` -> `menu_racein_view_between`, the lens folded in as
    A); its clock is the race's step since the cut (`sim_img_control(124)`), so a true picture and its pictures between
    are one move;
  - the game's fade from black hidden: an app-sites row in `fn_8006CE44` (`app_fade_hidden`), drawing only;
  - the HUD hidden until its own beat (`gfx_set_hud_hidden`), the motion blur's shutter driven per frame
    (`gfx_set_motion_blur_shutter_ms`, the player's put back), flat overlays in `menu_overlay` with the menu off
    (`ri_flat`: m2_poly in a menu_gx frame);
  - three ways in, `APP_RACE_IN=flight|speed|wipe|auto`: a crane flight from the menu's last view (`M.dv_view`) to the
    chase camera on the same course with the kept picture dissolving; a speed-in from 90 units back with the shutter at
    33 ms and a white exposure settling; Direction D's leaning plate across, the cut under it, revealed over a short
    dolly. The owner's craft notes are in them: sound leads by 0.2 s (the race's sound starts at the cut, the picture
    0.2 s later), the HUD 0.15 s after the move, never a fade on a still picture. Not done: a luma dissolve and a
    crossfade in linear light (both want a shader pass: the kept picture is laid with fixed-function alpha in sRGB).
  - shots looked at: scratchpad rs/w5-flight.jpg, w5-speed.jpg, w5-wipe.jpg (runs w5-* in D:\FZero\race-start-runs).
    A try copy of the three and the plain cut (the build of 901e966e's content, one .cmd each, `APP_RACE_IN`):
    D:\FZero\race-start-try-20261119-1543; never shown to the owner.
    A straight flight line went through Mute City's towers and under its road (f-flight2); the crane path clears them
    there, on other courses unchecked.
- **What blocks "the race never loads"** (the race prepared behind the menu as the player picks, START a camera move into
  it): most of it exists. A race is already prepared before START (`app_race_prepare`, README app "A race prepared
  before START": the RACE/Practice page at rest 21 frames, loaded and warmed behind the demo). What is missing:
  (1) the demo shows its own course, not the prepared race's: a course row change would have to switch the demo too
  (the seamless switch exists: `app_demo_switch_now`) or the prepared race itself be shown under the page (its frames
  run only to its gate today, then it stands: its countdown is its first step, so it cannot run "its pre-start" before
  START without starting the race; a standing gate frame is all it has to show); (2) the countdown is step 0..364 of
  the race: any reveal that wants the race running before START would have to run in its intro instead (phase 0x27,
  before step 0: free to show and to cut, as today's skip shows) or in a presentation-only copy; (3) a different
  machine or course row lets the prepared race go and loads another (0.3-0.4 s behind the demo, measured), so the
  reveal must still be able to wait for readiness.
- **Readiness**: the cut waits for `app_races_race_warmed` (warm-up drawn hidden: pipelines asked for); the cold-start
  agent's signal replaces or joins it there. The prototypes start their move only after that gate.

## The D-pad's course (native/menu-dpad-course, 2026-11-19; the owner: "On the main menu, dpad left and right changes courses", then "and also while racing")

- **Keys.** A pad's D-pad Left and Right step the demo's course: on the main page while the rows have the focus, and
  in the drive (X) at rest. The stick's Right, the keyboard's Right arrow and the pointer go to Classic as before; the
  D-pad no longer does (on Classic the D-pad's Left goes back as Left does, its Right does nothing). How they are told
  apart: app_input.c `app_input_menu_buttons` sets `MENU_BTN_DLEFT` / `MENU_BTN_DRIGHT` (menu.h) beside
  `MENU_BTN_LEFT` / `MENU_BTN_RIGHT` from a port's standard D-pad bits only (never the stick's direction, nor the window's
  keys, nor a keyboard port's mapped D-pad: `app_input_port_keyboard`); a script's `pad` lines the same
  (app_menu.c `script_pad_buttons`). Every other page reads LEFT/RIGHT as before. While driving the menu takes START and
  the D-pad's two bits alone (app_menu.c), the rest of the pad is the race's. Keyboard: no course keys (none existed);
  the hint is hidden while the glyphs are the keyboard's.
- **One path.** The step is Course & Music's: its list in its order (menu_picker.c `mpk_course_step`, `demo_list`),
  wrapping, Shuffle left out (from Shuffle a step goes from the course racing); the choice is its card's A
  (`mpk_course_choose` -> `cm_confirm` -> `menu_demo_chosen`): the same setting (settings.json "demoCourse": a D-pad pick
  keeps that course, as a card does), the same switch (app_step.c `app_demo_switch_now`, the race loaded beside, the
  live fade). The music follows the switch's rules (each course's own by default).
- **No overlapping switches** (menu.c `dc_*`). A press while a switch is under way (`dc_busy`: `drive_later`, i.e. the
  player's ask not cut yet or its show running, or the last cut's old race still being let go,
  app_races.c `app_races_letting_go`, where app_races_want_next would refuse and the game's own hand-back would come)
  moves the pick alone; the latest pick is asked once it is done.
- **The D-pad browses** (2026-11-20; the owner: "Spamming the dpad when loading a course kinda breaks things, not
  completely but it doesn't select the right course. Maybe a brief period before the course becomes the 'selected
  course'?"). A pick (a press, or a hold's repeat: the menu's repeat, `mui_repeat_update`, 0.4 s then 10 a second) only
  moves the pending course (`s_dc.want`) and its name (`draw_course_picked`); it becomes the chosen course and its
  switch starts once the D-pad has rested `DC_SETTLE_S` (0.4 s: no pick, neither Left nor Right held) and no switch is
  under way (`dc_frame`). So a burst of presses, or a hold, gives one switch, to the last course; picks during a load
  move the pending course alone, and only the last one settled loads after it. A pick back to the course loading (or,
  none loading, the one shown: `dc_landing`) drops the pending one. The log: "picked (once the D-pad rests)", "picked
  (a switch is under way: it comes after, once the D-pad rests)", "the pick waiting is dropped: picked back to the
  loading course C", "the switch starts (the D-pad rested 0.40 s, N picks) to course C". Before: every pick made during a
  load cost a whole further load (~2 s); in the owner's log of 2026-11-20 five presses during 45's load (1, 3, 5, 7, 8:
  one list step each, Quick Play's list skips 2, 4 and 6) loaded 8, then a press back to 7 during 8's load loaded 7,
  then 5.
- **Feedback.** The course picked by name (venue in the display face, course in the UI face, "Screenshot saved"'s plate
  and accent dot) at the bottom's middle, a line above that notice (`draw_course_picked`; clear of hud_move.cpp
  RESERVED), from the press until 1.6 s after its switch; the main page's hints gain "D-pad Course" left of "Y Course
  & Music" (`HINT_COURSE`: a click steps on, a right-click back).
- **Under the drive.** app_step.c holds the switch through the drive's flights only: the player's ask cuts once the
  drive is seated (`app_menu_drive_seated`). menu.c `menu_course_switch_start` takes the live fade at drive rest (the
  outgoing race's camera is the game's chase camera as drawn, s_shown_cam), `overlay_frame` draws its kept picture.
  The new race's seat 0 is the pad's from its first step (its steps write the pad's record while driving, as ever);
  the machine is the demo's followed seat's build. The drive's rewind is the old course's: dropped as the switch is
  asked (`drive_rewind`), begun afresh on the new race; the D-pad is not taken while the rewind stands. START during
  the switch is kept and taken once it is done, so the flight back never comes under a cut. Without the live fade
  (APP_LIVE_FADE=0) the cut is plain.
- **Driving through a load** (2026-11-19, menu.c and app_sceneload.c "Driving through a load"; the owner: "if the player is
  driving when a load starts, the AI drives"). With the scene load on (Options' Simulation load, not Classic) the switch
  under the drive is a scene load instead of the live fade, and from its way out's first frame the AI drives seat 0
  (`menu_drive_ai`: app_step.c writes "the AI drives", the new race's seat too, so the paragraph above's "the pad's from
  its first step" holds only with the scene load off). The camera (2026-11-20, the owner: "moving to the position that
  the car starts to and be done as the level begins to load"; menu.c "Driving through a load", `dl_move_*`): from the
  chase camera's own place and motion at the way out's first frame it moves at once, on one smooth curve the short way
  round, to the new race's chase camera at its start, read from the race behind while it waits (the goal the game's
  chase camera eases to at that machine's speed: straight behind, the game's distance and height), there at rest at the
  build's start; from there it eases into the new race's own chase camera over `drive_settle` (1.3 s: done at the
  whole), which hides the game's own close-in from its too-far reset (r 9.48 to 6.66 over ~0.8 s; the demo's new race
  starts rolling at ~1030 km/h). `drive_swing` or `drive_turn` give the earlier orbits instead (their ease into the
  chase camera ends at the whole). The drive's HUD goes out with the old world and fades in over 1 s from the whole;
  the pad has the seat from the step after the whole (no countdown since 2026-11-20; the figures below were round 2's). The figure is one look wherever it counts (menu_pause.c `draw_figure`: the resume's countdown,
  the drive's rewind, this hand-back): pure white display figures at full strength from their first frame, the halo's
  dark backing hugging them. The D-pad's Up/Down (the game's view change) stay unread by the game while the AI has the
  seat, a press held across the hand-back until it is let go (app_pad.c). A D-pad pick during the
  load waits until it is whole (the orbit goes on, the figures after the last load); a pick during the figures stops
  them; START during the load is taken once it is whole and the camera is back on the chase view (no figures), the flight
  back as ever. Numbers and runs: ~/projects/scene-load/HOST.md section N.
- **The game and the D-pad in a race** (decomp, main.rel _prolog.c `fn_1_21E4`): a race reads the pad only through its
  record (.bss 0xA88), built from the controller configuration .bss 0xAA0 (defaults .rodata 0x108). The standard pad's
  configuration (type 1, [0]) puts the view change on the D-pad's Up/Down and nothing on Left/Right; the other two
  configurations (pad types 2 and 3) put the view on Left/Right and the pitch on Up/Down.
- **The game's D-pad wins in the drive** (owner 2026-11-19). When port 0's controller setup gives the D-pad's Left or
  Right any job (the view change on one of the other two setups, or a view, axis or button the player moved there in
  the game's own options), the drive's D-pad keeps the game's meaning and changes no course, and the drive's hint
  ("C-Stick ◀ Rewind", then "D-pad Course" otherwise: menu_pause.c `mpz_draw_drive`'s `course`) has no Course. Read
  as the game reads it, from its own data and tables, no rule of ours (app_step.c `app_drive_dpad_game`): the kind
  (.data 0x2B78, `fn_1_3BB0`) picks the setup (.bss 0xAA0 + 28 x 0/1/2, or the fixed .rodata 0x80); the view word (+6)
  through `button_direction`'s rows (.rodata 0xCC), the axes (+0/+2/+4) through `fn_1_1FE8`'s (.rodata 0xC4), the
  buttons (+8 .. +0x18) by `fn_1_1DF0`'s mask; the D-pad's Left/Right are bits 0x1/0x2 of the buttons' word. menu.c
  reads it each update while driving (`dc_frame`, `s_dc_game`); the program logs the setup's words on each change
  ("drive: the game's controller setup"). The main page is the menu's alone: its D-pad always steps the course.
