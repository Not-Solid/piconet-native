Start from handbook/menu.md; this file is the dated history.

# The Garage: handover (2026-11-16, the two rooms)

Where the native program's Garage stands, for whoever picks it up next. The owner chose direction C, "two rooms"
(design sheet frames C1, C1-4x3, C2, C3, L1, L1-4x3). Branch `native/garagerooms` (worktree
`~/projects/garage-rooms/runner`), off native/dev 46642d63. The sections after "The 2026-11-15 Garage" are the
earlier stations' record; their station list (CHOOSE, PARTS, PAINT, SETTING on the C-stick) is gone.

## The two rooms (menu_garage_ui.c)

- **SHOWROOM**: the machine picker on the left (CUSTOM / STOCK / MODS on L and R, opening on STOCK, the game's ids:
  the racing numbers), the machine on the stand at the right (the chosen one: moving the focus never changes it, A
  or a click picks and the stand swaps; owner 2026-11-16 "The machine in the viewport shouldn't change until it is
  selected"), its name, BODY/BOOST/GRIP letters and weight at the top right (the stand's machine's too), and the PAINT, EMBLEM and SETTING tiles beside it (Right from
  the grid's last column). A tile opens its panel in the grid's place; the machine glides left and stays. The tiles and
  the headline follow the machine on the stand. Buttons: A Use (or Open on a tile), Z Workshop, B Leave, C Turn.
- **PAINT** (C2): tabs BODY / COCKPIT / BOOSTER / TRAIL for a custom, MACHINE / TRAIL for a stock machine, on L and R;
  the colour picker below. TRAIL is one colour for the flame, the boost and the sparks, and only its hue is the
  player's (the swatches and the wheel; "The TRAIL" below). While TRAIL is open the stand's machine fires its trail in
  the colour shown, live (below, "The stand's trail").
- **WORKSHOP** (C3): the customs listed on the left ("+ NEW" first; C-left enters the list), the parts picker on the
  right, callouts with lines on the opened machine's BODY, COCKPIT and BOOSTER, the pilot written under the headline's
  letters ("PILOT Dr. STEWART", no line; owner 2026-11-16). A Fit, X Save, C Builds, Z Showroom. In the list Y starts a
  Move: up and down carry the build, A Drop, Y Delete, B Cancel (`garage_saved_rewrite`).
  - **Customs only** (owner 2026-11-16): a stock machine never stands in the Workshop. Going in (Z, or the room's
    name clicked) with a stock machine chosen puts the last custom used on the stand (this session's while the saved
    list has it, else the list's first the player may use), or a new one ("+ NEW") when none is saved
    (`workshop_custom`). The stock machine stays the racer's unless something is done there (a part or pilot fitted,
    a build used or made new, X): back in the Showroom, or leaving the Garage, with nothing done it is chosen again
    (`workshop_back`), and an untouched new custom is not saved.
  - **The opened machine's own view** (owner 2026-11-17: "doesn't pick a rotation angle that works to visually see
    everything in a pleasant way. It just is locked to whatever angle the other view had"; menu_garage_ui.c "the opened
    machine's own view", `view_*`): while the machine is open the Workshop's camera and the turntable are the view's.
    - Chosen from the parts as they lie: each part's box, measured once a part from the game's own drawing of it
      (`garage_parts_measure`, the grid fit's vertex tap on the three part draws in a corner laid back; kept for the
      session), put where the opening puts it.
    - The angle: a raised three-quarter view from the nose's side, the best of a table (28-76 degrees round from the
      nose, 16-40 up) by the spread's size in its frame, the clear space between the parts' outlines as seen, and the
      nearness of the view liked (`garage.open_view`: 52 round, 27 up). The machine's side shown: the one the turntable
      was nearer to.
    - The frame: distance, height and lens shift such that the whole spread (the part changed come forward too) fills
      the room between the builds list and the parts' grid less the callouts' (`garage.open_frame`).
    - It eases (0.6 s, the camera's curve; Reduced motion: at once) when the machine opens and when another part
      shows, and back when it closes: the camera to the room's own, the turntable to the angle it had, turning on from
      there (`gui_stand_turn`, menu.c `garage_spin`). The turntable stands still meanwhile, so the callouts stay put
      (owner 2026-11-16).
    - The player's own turn: the machine dragged with the pointer (half a turn the picture's width), added to the
      chosen angle and kept until the view is left; the frame follows it. No pad control yet: the Workshop's C-stick is
      the builds list's.
    - `GARAGE_VIEW_LOG=1`: each part's box as measured and each view chosen.
- **SETTING**: the game's curve panel in the panel's place, as before. **EMBLEM**: see below.
- Z swings between the rooms (not with a panel open, while typing or moving a build); START leaves.

## The shared elements

### The machine picker (menu_mpick.h)

One element wherever a machine is chosen: the Showroom, the Workshop's PILOT grid (through the parts picker), Solo
RACE's MACHINE row, Practice's MACHINE row and the lobby's machine choice (L1).

- `mpick_cfg`: place (`x`, `y`), `cols`, `rows`, `cell_w`, `cell_h`, `gap`, `shelves` (`MPICK_SHELF_BIT` mask),
  `shelf_y`, `offered(machine)` (NULL all; else 0 hides it, or greys it with `show_all`), `no_new` (no "+ NEW"),
  `out_right` (Right past the last column answers `MPICK_OUT`), `hit_base` (`MPICK_HITS` pointer ids), `fill` (the
  share of the cell, width or height whichever comes first, a machine's drawn bounds fill at rest; 0 the one for all,
  0.90).
- **The fit** (2026-11-16, after "some vehicles ... take up a lot of room ... it overlaps"): every machine is fitted
  by its real drawn bounds. Each is measured once a session from the game's own drawing of it (`garage_grid_measure`,
  4 a frame at the picker's first draw, ~0.5 ms each: drawn in a 32 px corner put aside and laid back, gfx's vertex
  tap on, `gfx_vertex_tap_begin`); its outermost vertices along 192 directions stay in host memory. A fit
  (`grid_fit`, cached a room) is the scale at which its bounds on the screen at rest fill `fill` of the cell, cut
  down if its bounds over a whole turn at the focus's 1.08 would reach more than a fifth of a cell past its own
  (menu_mpick.c `TURN_REACH`; three wide-winged machines), and the lens shift that
  centres the bounds in the cell. The first fit (a sphere round the models' header spheres) knew neither where the
  game places a machine's separate parts nor its shape from the cells' view: boxy machines came out 1.5x larger than
  long ones and spilled over two cells. `GARAGE_GRID_FIT_LOG=1` says each machine's points, box and scale.
- `mpick_open(p, cfg, on, now)`, `mpick_chosen(p, b)` (the green outline), `mpick_input(p, now, pressed)` ->
  `MPICK_NONE / MOVED / PICKED / NEW / REFUSED / OUT`, `mpick_focus`, `mpick_rested`, `mpick_stats`,
  `mpick_draw(p, now, fold, a, live)`, `mpick_info_draw(p, x, y, hit0, now, a)` (the focused machine's name, letters,
  weight and its colours as a row of dots), `mpick_hover`, `mpick_click`. Lists: `mpick_lists`, `mpick_customs`,
  `mpick_custom`.
- **The sheet** (`mpick_sheet_open(s, title, on, offered, hit_base, now)`, `mpick_sheet_update` -> `STAY / PICKED /
  CLOSED / EXTRA / LOOK`, `mpick_sheet_draw(s, now, appear, scrim)`, `mpick_sheet_hover`, `mpick_sheet_click`): the
  title word, the grid, the info block, the buttons (A Choose, B BACK, L R Shelf, X and Y the focused machine's colour;
  `extra` for the C-stick's word, `all` for Z "All 41", `own_hints` when the page's own hint row shows A, Z and L R).
  The caller draws its own background (the scrim's black, or none).
- **A machine's colour on the sheet** (2026-11-17; the owner: "Selecting your own color for your machine in the
  'quick' menu should be like selecting a color/skin in Smash. You press X/Y to cycle through the colors to get to
  it."). Every stock machine has the colour it races in: one of its four stock colours, or its own paint when it has
  one (PAINT's). On any sheet (the lobby's machine choice, Practice's and Solo RACE's MACHINE) X takes the focused
  machine's next colour and Y the one before, round and round; the keyboard's X and Y keys the same; a click on a dot
  takes that colour, a click on the Y or X beside the dots steps. No page, no picker. The dots stand under the
  machine's name (`mpick_info_draw`): the colour it has is larger with a white ring, Y and X at the row's ends. The
  machine's own cell in the grid is painted at once (`garage_grid_look`: the grid machine's one texture file,
  `<name>_sv0.tpl`, the opponent set's, given the set's stock file or recoloured by the core's paint, as the stand's
  and a race's racers are), and every machine stands in the grid in its own colour (`looks_show`: one machine a
  picture after a load; a kept cell's key holds its colour). A custom build has its parts' three colours shown and
  nothing to step.
  - **Kept a machine**: the racer's `"looks"` in settings.json (app_core.h `app_settings_look_get` / `_put`), written
    at each change. A machine's own paint stays in its entry (`"color"`) beside a stock colour chosen, so stepping
    away from the paint does not lose it (app_core.cpp `KeptPaint`; `app_settings_racer_put` keeps it too).
  - **The machine raced**: a change on the Garage's own machine goes onto its build (`garage_edit_look`: the stand
    when it holds that machine, the demo's followed seat painted at the next frame, no swap) and to the lobby link
    (`mo_racer_kept`). `mpick_use` on another machine brings that machine's colour with it.
  - **Online**: the lobby's A sends the machine as the racer (menu_online.c: `mpick_use`, `garage_keep_edit`,
    `mo_racer_changed`, then the choice), a stock machine as a custom was already, so the colour the others see is the
    one on the dots; X or Y on the machine already sent sends the choice again at once.
  - **The Garage's button on the lobby's sheet** is the C-stick, either way (`MPICK_SHEET_EXTRA_BTN`; the keyboard's
    [ and ]); it was Y. With the sheet put away (B) Y opens the Garage as on the rest of the lobby's page.
  - **Costs known**: a machine's first colour reads its two texture sets from the disc on the game's thread (the
    core's one-machine cache: "garage: the grid's machine N in ...: painted (x ms)" in the log), and each change
    writes settings.json there, as an Options row does. A pad's Z never reaches the sheet in a lobby (Social takes it
    first, menu.c `ms_update`), so "All 41" is the keyboard's Z there: as before this change.
- `mpick_use(pick, out)`: the racer's rule for a pick (a stock machine keeps the setting, and its own look when it is
  the same machine, another machine comes in its own colour; every pick keeps the racer's TRAIL), then `garage_set`.
- Cells at rest are kept pictures (black and white captures laid back); shots keep the EFB's alpha, so a viewer shows
  the kept machines white where it is 0. Drop the alpha to look at shots (the screen ignores it).

### The outline (menu_gx.h `menu_gx_edge_*`, owner 2026-11-16)

No boxes round machines. Owner: "The green box when selecting a machine is still a problem ... go for something
different to highlight the vehicle"; picked "Outline its own shape". In the machine picker the machine chosen has D's
green round its own silhouette and the focus white (the chosen one focused keeps green), each easing in as the frames
did; in the Workshop's builds list the focus is the white outline (Quick 120 ms), a build being moved amber, and the
build in use a short green bar at the row's left (quieter than the focus).

- **How**: the drawing's cover M in a rectangle round it, blurred (the backing's 7-tap Gaussian, taps 0.85 EFB px
  apart, one pass a way) and kept as a mask; laid before the drawing as a flat ring, alpha clamp(16 k (blur(M) - t))
  (t 0.09, k 0.6): a band about 2 EFB px round the very silhouette, anti-aliased, thin parts included. The passes run in
  the rectangle itself, its picture put aside and laid back. M comes from a kept pair (1 - (white - black), the cells
  at rest: no new drawing) or from an image's alpha (stills: CUSTOM, the builds list). A moving cell (the focus turning,
  the chosen one turning back) has its pair drawn each frame with its turn mark (`garage_grid_capture(..., turning,
  ...)`), so high refresh's pictures between turn its outline with it. Kept masks are made again once a second (a pass
  the renderer left out does not stay). `GARAGE_OUTLINE=step,t,k` (tests) tries other numbers.
- **Cost** (paced at 240, the grid open, menu frames 600-1900, back to back with menu-dev 40ae856b): before 207 and 225
  pictures a second, after 226 and 235: no cost seen above the noise.

### The colour picker (menu_cpick.h)

Four swatches and YOURS, the hue ring, RICHNESS and BRIGHTNESS bars, HEX. No Garage words in it: Paint (each part,
the machine, TRAIL) uses it now, and the emblem editor's pens can.

- `cpick_load(c, nswatch, swatch, kept, own, hit_base)`, `cpick_input(c, now, held, pressed, repeat)` ->
  `CPICK_NONE / PREVIEW / KEEP / BACK / DROP`, `cpick_value(c, &n, &rgb)` (a swatch n, or -1 and RRGGBB00),
  `cpick_rgb`, `cpick_typing`, `cpick_draw(c, x, y, w, now)` (returns its height), `cpick_click`, `cpick_pointer`,
  `cpick_hover`. `CPICK_HITS` pointer ids from `hit_base`.
- HEX is the menu's text field (`menu_ui.h` `mui_field`, MUI_FIELD_PLAIN, 7 characters) with the Replays rename's
  on-screen keyboard (`mui_osk`) for a pad: they do hex as they are (3 or 6 digits, an optional #). X opens it from any
  row; the colour previews while typing.
- A hue alone: `cpick_hue_only(c, richness, brightness)` after `cpick_load` (the TRAIL). The rows are the swatches and
  the wheel; no RICHNESS, BRIGHTNESS or HEX is drawn, moved or clicked, and whatever colour is loaded shows at the
  caller's level.
- The wheel under the pointer (`wheel_at`): the ring and its knob are drawn through a matrix that turns
  `menu_gx_hue_ring`'s upward y down again, so on the picture the hues run clockwise from red at the right. Until
  2026-11-17 the pointer read them the other way round, and a press or drag chose the hue mirrored top to bottom (the
  emblem editor's pens too: the same wheel).

### The parts picker (menu_ppick.h)

The Workshop's BODY / COCKPIT / BOOSTER / PILOT 5 x 5 grids as one element (PILOT is a machine picker on STOCK).

- `ppick_open(p, fitted, x, y, hit_base, now)`, `ppick_input(p, fitted, now, pressed)` -> `PPICK_NONE / MOVED / KIND /
  PICKED / REFUSED`, `ppick_kind`, `ppick_focus(p, &kind)`, `ppick_rested`, `ppick_with_focus` (the build with the
  focused part fitted, for a preview), `ppick_draw(p, fitted, now, fold, a)`, `ppick_hover`, `ppick_click`, and the
  part words `ppick_part_name / grade / weight`. `PPICK_HITS` pointer ids.
- The marks are outlines, as the machine picker's (owner 2026-11-16): the fitted part green round its own shape, the
  focus white (Quick 120 ms in), the fitted one focused keeps green; `menu_gx_edge_image` from the part picture's alpha,
  one `menu_gx_edge` per cell (`ppick.edge[25]`), kept while its picture and rectangle stay (made again once a second).

### EMBLEM (menu_garage_emblem.h): the emblem station (README.md "Emblems: the station", 2026-11-16: SLOTS, the
shelves, PLACE built; the drawing editor next)

The Showroom's EMBLEM tile and its panel call only these: `gemb_tile(x0, y0, x1, y1, a)` (the tile's picture; 0 none:
the tile says "None yet"), `gemb_open(now)`, `gemb_update(now, pressed, held, repeat)` -> `GEMB_STAY / GEMB_CLOSE`,
`gemb_draw(now, x0, y0, x1, y1, fold)` (the panel's area) and `gemb_hints(buttons, words, max)`. Today it shows the
player's emblem (`emblem_own`) and B closes. The emblem editor replaces menu_garage_emblem.c behind the same calls.

### EMBLEM: snapping, faces, mouse and keys (native/emblem-pro, 2026-11-19; README.md "Emblems: snapping, faces,
mouse and keys")

What the pointer does in the station now (the audit, against what it did):
- Right click over the 3D view: Back (as everywhere) only when it did not move (`menu_pointer_owns_right`, CLICK_SLOP 6
  px); a right or middle drag orbits (PLACE: the player's own camera round the emblem; the home: turntable + height).
- Left drag on the machine: orbits the camera (was: turned the projector, i.e. moved the emblem by dragging empty
  space). The emblem moves only by its own square, corners and knob (Forza's and Blender's split: navigate the view on
  the model, edit with handles).
- Left click (no move) on the machine: PLACE puts the emblem on that face, square to it; the home opens the emblem
  under the pointer in PLACE (before: nothing).
- Wheel: zoom everywhere over the scene, the square included (was: size over the square); the Size row's wheel sizes.
- Handles: square corners (size, Shift/Snap in 5s), a round knob on a stem (turn about the middle, Shift/Snap 15
  degrees); before only corner ticks and no handles.
- Cursors: cross over the machine in PLACE, grab/grabbing on the square, the diagonal size cursor matching each corner
  on screen, rotate on the knob and the Turn row, sideways on the Size row, orbit while orbiting, dropper/cross on the
  canvas by tool (only pointer/active/grab/grabbing were mapped before; app_menu.c's table covers all MENU_LOOKS).
- A press that moves nothing leaves no undo step (`undo_drop_same`).
- The colour wheel runs counter-clockwise (red right, yellow upper right); the pad's Right still turns the knob
  clockwise. The polish lead's note 2 recommended it.
- For the hover-tone agent (draw_tone, menu_gx hit helpers): nothing found in the station that needs their change.

Tests (Windows, hidden, muted, paced; ~/projects/emblem-pro/run.sh NAME SPEC FRAMES SHOTS, specs in
~/projects/emblem-pro/scripts, throwaway user folders under D:\FZero\emblem-runs\in): ep-t2 (views, face by D-pad
Down: projector way = formula way = the face normal), ep-t3 / ep-m1 (card, corner, Ctrl+Z, nudge, Ctrl+D, 3, 7,
Delete), ep-t4 (corner shrink 0.35 -> 0.192, undo/redo, home keys 1, Ctrl+3, Home, wheel, right drag), ep-t6/t7 (knob
with Shift: -15 then -45 degrees, the camera holding; F under the pointer: the nose's top, the camera straight down
without a spin), ep-c1 (the wheel). Main page rows changed: the Garage is 3 Downs (ROW_GARAGE) now.

Not proven / left: a real mouse's feel (only posted messages); a face that looks down (the game projects from above:
the tilt stops at 11.25 degrees and the panel says so); translucent parts (glass) are not in the pick; Snap is
remembered for the session only.

## The TRAIL

The racer's, not a build's: `garage_build.trail` (RRGGBB00; 0 the game's own). It races in the
race block's `RACE_TRAILS` entry of the followed seat (normal = boost = sparks, `0x01RRGGBB`; picture only), is kept in
settings.json's racer as `"trail": {"normal", "boost", "sparks"}` (app_core.cpp), and goes online as the racer's
`BoostTrail` (`app_lobby_machine.trail`, net_lobby.cpp PutMachine).

### One level: the TRAIL is a hue (owner 2026-11-17)

"The brightness for the booster ... allows the user to tune it down to the bottom and make it invisible. ... We lock
their brightness and richness. And just let them set the color." (The flame's textures are grey and added to the
picture, so a dark colour draws nothing; the stand's flame took the picker's colour as it was, and a race lifted it only
to 96 of 255, the core's `TRAIL_LEAST_BRIGHTNESS`.)

- **The level**: `sim_trail_locked` (sim/sim_trail.h) keeps a colour's hue and puts its strongest part at 204 and its
  weakest at 51 of 255 (brightness 0.8, richness 0.75). The brightness is the game's own: the disc's nozzle colours
  (each machine's .fmi, the entries fn_1_983CC reads, +0x60 idle and +0x6C boost) are 204 at the strongest and 153 at
  the weakest (richness 0.25) on 95 of the 98 stock nozzles (41 machines and the three common sets), idle and boost
  alike: Blue Falcon's idle is 153 153 204, its boost 153 204 153; the three others are one grey nozzle of `rrock` and
  `sphan`'s two at brightness 0.9. The first landing (72831653) took the game's richness too (weakest 153); the owner
  the same day: "I do want stronger colour", the flame burnt near white and the hues were hard to tell apart. At 51
  the weak parts still add up to a white core where the flame's sprites overlap, so a boost glows. The game's own
  flame is a TRAIL of none (the first swatch): each machine's own colours, exactly as the disc has them. A colour
  with no hue (a grey, black, white) is none. Whole numbers, so holding a held colour gives itself.
- **The picker** is hue-only on TRAIL (`cpick_hue_only`, GARAGE_TRAIL_RICHNESS / _BRIGHTNESS in menu_garage.h): the
  game's-own swatch, YOURS and the wheel.
- **Saved.** settings.json's `"trail"` is held when read and when written (app_core.cpp `app_settings_racer_get/_put`),
  and `garage_trail` holds everything the Garage takes (the picker, the settings, the race block, the stand's flame):
  one saved dark or grey keeps its hue and comes back at the level. garage-builds.json has no TRAIL.
- **Every racer, online and in replays.** The picture's sites read each seat's words through `trail_word`
  (sim_rules_picture.c), which holds them: whatever a match start, a replay's header or another player's program put
  in the race block, the flame, boost and sparks are drawn at the level. Picture only, as before. The core's own lift
  (files_match.cpp TrailWord, `TRAIL_LEAST_BRIGHTNESS`, the protocol's `BoostTrail.Lifted`) is left as the launcher
  and server have it: it is under this level, so it changes nothing here. It goes with the protocol's next revision
  (a facts row the protocol's C# is generated from).

A change shows at once, wherever the machine is drawn next (owner 2026-11-17: "The flame trail doesn't update until the
game restarts"):

- **The demo's race.** A burner record takes its idle and boost colours once, at its creation (fn_1_9885C, the
  `trail_record` site); only the sparks are read at each spawn. A build whose TRAIL alone changed is no swap
  (`racing_already`), so `race_build_of` has the seat's burner records made anew from the block's words
  (`trail_again`: the old ones out, fn_1_983CC from the car object's nozzles, as the set-up and the swap make them).
  The log says "the followed seat's trail is RRGGBB from now". A new demo race set up from a block without the racer's
  TRAIL gets it the same way once it runs (`garage_frame`): the demo after a race from the menu (its window is the
  start's again, app_direct.c: the block from before the Garage's first word), and a TRAIL changed while a course
  switch loaded.
- **A race from the menu** (Solo RACE, Practice). The seat is `garage_race_seat`: the build's members and the racer's
  `"trail"`; the core puts it in the race's block (files_match.cpp TrailOfSeat). `garage_seat_members` alone (the saved
  builds' text) has no TRAIL: it is the racer's, not a build's.
- **Online.** `garage_keep` tells the lobby link each time the racer is kept (`mo_racer_kept`, `MO_ACT_RACER_KEPT`,
  net_lobby.cpp `app_lobby_keep_racer`: the racer alone, no machine choice made with it), wherever the Garage was left
  from. Before, the link had the program's start's racer until a Garage visit from a lobby.

### The stand's trail (owner 2026-11-16: "the trail fires live on PAINT > TRAIL")

`garage_stand_trail(on, rgb)` (menu_garage.h), asked each frame by the UI while PAINT > TRAIL shows, with the colour
shown (the one being picked; 0 the machine's own idle and boost colours). Drawn in `garage_draw` after the machine
(`stand_trail_draw`, MENU_MARK(4): it turns with the machine), picture only:

- The race's flames are its burner records (burner.c fn_1_983CC / fn_1_988DC / fn_1_98F28) and its sparks are effects
  in the race's pool; both draw the race's random numbers. None of it is used. The nozzles are read from the stand's
  machine's file as fn_1_983CC reads them (a stock car object, a custom's parts record +0x6E0; 0x38 bytes each: +0x44
  point, +0x50 way, +0x5C size, +0x60/+0x6C idle and boost colours). The sprites are laid out as fn_1_98F28 lays out
  its flame, glow and trail of blobs, drawn with the race's own effect textures (lbl_1_bss_38458's emitters +0x88,
  +0x70, +0x168; read only) by the game's sprite draw fn_1_9E608 under fn_1_98F28's blend. Our clock, our random
  numbers; the sparks are ours (blobs thrown from the nozzles while it boosts).
- A boost every 2.6 s (fn_1_988DC's 60-frame count and speed rise, the speed capped at 6 rather than the game's 10: on
  a still stand the plume filled the room); eased in and out over about 0.12 s.
- Nothing is written but our sprites (presentation memory, `FL.buf`) and the drawing's state. The race's own trail is
  still only the race block's `RACE_TRAILS`, set when the build is raced (leaving the Garage).

## Tests (Windows, wincheck with `--aurora /mnt/d/FZero/menu-dev`)

Menu scripts in D:\FZero\garagerooms-in (builds.json: 9 customs): s2.txt (Showroom, PAINT, Workshop), s3.txt (TRAIL
violet, then the race), p1.txt (Practice's MACHINE row), r1.txt (Solo RACE's MACHINE row), l1.txt with
`MENU_SOCIAL_TEST=DIR MENU_SOCIAL_TEST_CHOICE=1` (the made-up lobby's machine choice: offered only, All 41, a pick
sent). `GARAGE_GRID_FILL=F` draws every grid with fill F; `GARAGE_GRID_KEEP=0` draws every cell live.

## Still open (the two rooms)

(The lobby's machine sheet takes the pointer since 2026-11-17: menu.c routes its items, 0x5000.. + MPICK_SHEET_HITS,
to menu_online.c `mo_sheet_hover` / `mo_sheet_click` while the sheet shows, as Practice's and Solo RACE's sheets.)

- The Showroom's machine size was set by eye against C1; the owner judges. The grid's fill is one number for every
  picker (menu_mpick.c `FILL`).
- CUSTOM's stills and the parts' pictures are still fitted by spheres (`thumb_draw`, `PART_VIEW`).
- MODS (2026-11-20, native/r070-mods): the stock machines this start's mods lay files of, each a still as it races
  (handbook/menu.md "The Garage"). The stand and the STOCK cell still show the select's set, which a skin mod leaves
  stock.

## The 2026-11-15 Garage

## Done and published

| Commit | What |
|---|---|
| 4bb690de, 9d64d9f3, 42396b06 | Paint (YOURS, the ring's knob on the ring's own colour, the controls follow the previewed colour), the tag clear of the knob's path, Setting's sizes |
| 6eaeeeef | Choose as a grid: shelves CUSTOM / STOCK / MODS on L and R, opening on STOCK; the stations on the C-stick (keys `[` `]`); L and R switch the part in Parts and the tab in Paint |
| 8ef18edc | The grid shows the machines themselves (3D thumbnails with alpha, no boxes); focus grows and gets D's green bar; "+ NEW" is a plain glyph and previews what New starts from |
| 3f5212f2 | Thumbnails at full light, taken from the machine's right (the stand camera's side) |
| 91444844 | Setting: the game's own speed curve (`garage_curve`, fn_1_139440's numbers) at the game's size, with the bar, the knob and the two end words |
| 6f9bc2c9 | Parts as a 5 x 5 grid per kind (BODY / COCKPIT / BOOSTER on L and R): each part alone as a 3D thumbnail (one view and scale per kind), its letter and weight change under it, BECOMES under the grid; the focused part on the opened machine with its tag |
| f19579e3 | With the game's progression followed: parts not owned drawn dark with no name and refused, the strip says why ("In the Shop for N tickets" / "Not in the Shop yet"); "+ NEW" and MAKE A CUSTOM start from owned parts (merges native/progress 34e38174) |
| 5bd4c787 | Setting: the curve in the game's shimmer (`garage_curve_colours`: fn_1_139440's yellow/cyan triangle wave, fn_1_539CC's mix, alpha 0xA0) and the title BALANCE at the panel's top left |

Checks for each: the 4 traces equal (demo, f2, mines, custom), wincheck plain, practice and AX (sums equal), paced
16:9 shots looked at, and the publish start check.

## Still open

- **Parts, the opened booster:** when the machine opens for Parts, the booster moves far to the right and its tag
  covers part of it. The opening's offsets (`garage_open`) and the tag's place (clamped to x >= 750) want tuning by
  looking, booster by booster.
- **The game's own Setting screen for comparison:** not captured. The native program boots past the game's menus,
  and driving Dolphin would need focus and keys, which agent tests may not use. The panel's numbers come from the
  game itself (.rodata 0x8A5C: one-player panel id 39683, bg (16, 12), w 246, h 143, bar y 159, words at x 15 and
  245); the curve and its colours are computed from the game's own functions and constants.
- **BALANCE, as the game has it:** the one-player panel's title is part of its picture (0x9B03); fn_1_1375C0 writes the
  text "BALANCE" (.data 0x41AF8, font 4, spacing -4) only on the 2-4 player panels. Ours is D's display type at the
  panel's top left. The shimmer's red and blue (.rodata 0x8B90, 0x8B94) are the game's colours for a player who has
  decided; the Garage has no such moment, so it always uses yellow and cyan.
- **Not done (from the brief):** favourites, typing a hex colour, the TRAIL colour, the emblem editor, the mouse
  (written, untested).
- **Trade-off:** on the Garage page the C-stick moves between stations, so the analog cursor is off there
  (`menu_cstick_buttons`).
- Paced Parts tours: 0 catch-ups on the final builds; earlier pairs varied (new 12/0/16/0 against old 6/0/0/0), which
  looks like noise around the Garage's opening and pipeline compiles. Start check at the Parts publish: 5183 of 5191
  frames drawn.

## Progression (done, nativeprogress and Parts)

- `menu_progress.h`: `progress_part_locked(id)` is called in Parts' one draw path (`draw_part_cell`) and its one pick
  path (`part_pick`); `first_custom()` in menu_garage_ui.c swaps parts not owned for the kind's first owned part, for
  "+ NEW" (and the Workshop's new custom when none is saved). Tests set the switch with a `--data` folder whose
  settings.json has `"followProgression": true`, and the tickets with `PROGRESS_TEST_TICKETS=N`.

## Hooks

- **Stations:** one list at the top of menu_garage_ui.c: `enum { ST_CHOOSE, ... STATIONS }` with the parallel
  arrays `s_word`, `s_key`, `s_stop`, `s_lens`. A station present only with a switch on needs a skip in the C-stick
  swing (`gui_update`, CLEFT/CRIGHT) and in the dial (`draw_dial`).
- **Choose's cells and Parts' cells:** one draw path each (`cell_entry` in `draw_choose`, `draw_part_cell`) and one
  pick path each (`choose_input`'s A/START branch, `part_pick`).

## Where things are

- Engine: `menu_garage.c/h` (stand, thumbnails, stats, `garage_curve`); UI: `menu_garage_ui.c`; draw layer
  `menu_gx.c` (`menu_gx_tile_keep(into)` keeps a tile with its alpha).
- Thumbnails: one every 4th picture from 2 s after the menu starts, two draws each (the paint callback), kept for the
  session, in the presentation heap (about 10 MiB). A machine's is 128 EFB px RGBA8, 64 KiB; a part's is
  `GARAGE_PART_W` x `GARAGE_PART_H` (96 x 64), 24 KiB, so the 75 parts take 1.8 MiB. With the 41 stock machines and 10
  saved builds, about 4.4 to 4.5 MiB stays free; each further saved build takes 64 KiB. At Parts the parts' thumbnails
  are made first (the log says when all 75 are made).
- Part thumbnails: `PART_VIEW` in menu_garage.c (per kind: spin, eye height, the sphere radius that fills the
  height), the part's model sphere from its GCMF header (+0x08 centre, +0x14 radius), drawn by the kind's own draw
  (fn_1_14DEC8 / fn_1_14E09C / fn_1_14E1E0) after the game's loader (fn_1_14D728).
- Test tours (menu frames count from the menu's start, not the program's): D:\FZero\garagebuild-in\tour8.txt
  (STOCK moves, then CUSTOM), tour9.txt (CUSTOM), tour12.txt and tour13.txt (Setting, the knob to 100 and to 0); D:\FZero\garagebuild2-in\tp1-tp4.txt (Parts).
