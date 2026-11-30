# Views: other instances drawn into the shown frame (picture in picture)

Written 2026-11-18 against native/dev 3550b902 and aurora/live cdb7b44. The first view is the main page's picture in
picture: a saved replay played on a loop in a tile at the bottom right, while the demo races behind the menu. It is
off by default.

## Switches (test, off by default)

| Switch | What it does |
|---|---|
| `APP_PIP=1` | the main page's picture in picture |
| `APP_PIP_REPLAY=FILE` | its replay (else the newest race of the replay folder: not a practice, 20 s or longer first) |
| `APP_PIP_MODE=still\|drawn` | its high refresh: `still` (default) draws it in true frames only; `drawn` draws it again in every picture between |
| `APP_PIP_EVERY=N` | every N-th field of it drawn (1, the default: 60 pictures a second; 2: 30) |
| `APP_VIEWS_LOG=1` | a line every 10 s per view, besides the end line |

## The model

- **A view** is an instance slot after the Garage's (`app_races.c` `VIEW0 + v`, `APP_VIEWS` = 4). It has its own
  arena, game camera, sim stack and muted sound. It draws as Aurora layer `GFX_VIEW_LAYER + v` (3..10; layers 1 and 2
  stay the live fade's). The menu copies that layer's corner to a key of its own (`menu_gx_view_keep`) and lays the
  key where it wants (`menu_gx_view_lay`). The corner is ONE rectangle (render1-vk172, aurora_present.h `AURORA_LAYER_SIDE`,
  gfx.h `gfx_layer_side`): Aurora draws the whole layer into it and the menu's copy keeps and clears exactly it, so nothing
  of the view stays in the shown picture (before: an exact 1/3 drawn, an even 1/3 cleared, the card's two lines); THE
  LAYER CHECK line (`[layer]`) counts layers drawn and taken out whole, FAILURES 0.
- **Per view**: its layer's GX state (Aurora `s_layerStates`), its kept frames, display-list cache entries and pending
  sends (gfx_dev.c `struct lay` per layer, a queue of sends), its key, its scale, its pacing (one field a shown frame
  once it races, every N-th drawn) and its high-refresh mode. Nothing in the view model assumes one view.
- **What limits it to one view today**: the core. A replay needs the core's session, and the core has one
  (`s_session`). The view's replay is the core's race beside the shown demo (`Beside`/`s_owner`, as the Replays page's
  is), played with `"scrubber": false`. So N views can run, but only one of them can be core-driven (a replay or,
  later, a watched race). The PiP lives only on the main page and gives the core back when the page is left or any race
  is asked (`app_views_busy`).
- **One-camera rule**: the view is its own instance, so its picture is its own game camera's (the replay's spectator
  camera). Nothing of the menu's camera reaches it.
- **Draw only what is seen**: a view that is not visible draws nothing (`app_races_bg_unseen`), and neither do the
  fields between its drawn ones. Its sim steps on. A layer is sent only when its instance drew a new whole frame.
- **Looping**: at the playback's end (the core's stop) the view's instance is freed and booted again.
- **Exactness**: the playback checks every step's checksum against the recording, as any playback does.
- **Threads** (2026-11-18, `~/projects/inst-threads/DESIGN.md` piece B; `app_races.c` "Runners"): a view lives on a
  thread of its own, a runner, from its boot to its free (it never moves: a frame on its stack may keep a thread-local
  address across the call that gives the thread back). The runner loads the view's `SIM_INST` state into its own
  thread-local copy (`sim_inst.h`: `SIM_INST` and the tree's host objects are `__thread`), runs one field of it a go
  and says done. The game thread asks a field (`runner_go`) at `views_frame` when the runner is idle and the view's
  last layer frame has gone into the stream, and takes its whole frame at `views_layers` (one frame of latency, as
  before); it never waits for a runner in a frame. `APP_VIEW_THREAD=0`: views are the game thread's coroutines as
  before; `=serial`: the game thread waits for each field (the same as a coroutine): the DEFAULT in a run not paced on the
  clock (a test's lockstep, `--exact`, `--no-pace`: `app_frames_on_clock`), so a view's frames are in step with the frame
  that shows them and two runs alike give the view's box alike pictures (the session coordinator's decision 2026-11-22
  04:55: a view's thread is free only in paced play; `=1` frees it all the same). What a runner shares,
  and how: the core (one recursive lock around every `app_core_*` entry and the program's hooks into it,
  `APP_CORE_ENTRY`; the running instance's side, `fzgx::Beside`, put back at each thread's outermost entry; nothing
  waits for a runner while holding it, `app_core_unlock_all`; the end line `the core's lock:` counts runners' entries
  and every wait), gfx_dev (the reading's state per thread, the display-list cache under a spinlock, a view layer's
  bytes taken at its send, the shown stream's counts written only by the shown race's thread), the log (`app_say` one
  write). A runner's disc reads wait on its own thread (`app_races_off`), its loading slices end at each field's end.
  Linux test without Aurora: `GFX_LAYERS_NO_AURORA=1` (layers and views on, their bytes nowhere), for TSan
  (`FASTBUILD_SANITIZE=thread`; `sim_ctx_switch` tells TSan each switch as a fiber's). What TSan found shared and how
  each is kept apart now: the shown stream's output buffer (`out_flush` returns on a background race), the CP's
  `gfx_gpu_run` guard, the draw marks (`sim_rules_picture.c`), the drawing's generator guard (`app_step.c`
  `s_fx_arena`), the worker-texture switch and the locked-cache count are each thread's; the coming race's GX state
  (`s_bgs`) and next textures are written by the coming race alone (a view's GXInit no longer resets them); a
  background race never polls the pads (`app_pad_connected` answers port 1, as on a worker), sends motor commands or
  takes the shown race's mode hold (`app_mode_hold`); the disc's directory is each race's own (`app_dvd.c`); a view on
  its runner tells the rays no files and sets up no emblems; the HUD and race-sound words are atomic.

## Where a view's layer goes

- The shown race's frame N ends with its copy to the display, written into the game's FIFO at the frame's end;
  frame N+1's drawing start (`app_races.c` `frame_layers` → `views_layers`) sends each view's layer and then the menu
  copies its corner to the view's key (`menu_gx_view_keep`, a clearing copy). Aurora's frame must read: N's copy to
  the display, the view's layer, the key's copy, the shown race's draws. A view's passes first in the frame is also
  what lets Aurora leave them out of the pictures between (its end line `views: ... 0 with another draw first`).
- `gfx_dev.c` `gfx_layer_send`: for a view's layer it first makes the command processor read every byte the shown race
  has written so far (`view_caught_up`: `gfx_fifo_catch_up` and the write-gather pipe read straight), then queues the
  layer and puts it in at once. Where that cannot be done (the GPU has not read the frame before), the layer waits for
  its place in the stream by the byte counts (`lay_due`), as a fade's layers 1 and 2 always do. The end line
  `views: their layers put in after the shown race's bytes so far, all read first, N times; by their place in the
  stream M times; the stream's read and written counts uneven at K of them` (`app_views_report`, `gfx_view_puts`);
  M and K should stay 0.
- Why: by the byte counts the place was 30 bytes early on the owner's demo course (Fire Field, settings.json
  `demoCourse` 17), so the layer went in before the end of frame N's copy to the display. The view was drawn into
  frame N over its menu and the key took the cleared corner: the menu showed the view's whole raw picture at the top
  left and a black tile (the owner's 2026-11-20 report, at 2560x1440 with their settings). Catching up before the
  layer is queued matters: queued first, the catch-up's own reading put it in by its place on the way.
- The 30 bytes: `gfx.c` `display_state` (the copy filter, the display copy's y scale and the copy clear: six BP
  commands of 5 bytes) is given to the command processor at `gfx_init` through `gfx_dev_feed`, which counted them read
  and never written. Only the program's first race runs `gfx_init` (a background race runs `gfx_init_background`), so
  the boot demo's counts stayed 30 apart for its whole life; whether a place by them fell inside a command that mattered
  was the bytes' luck (Fire Field's display copy, other courses not). `gfx_dev_feed` now counts them written too.
  Check: the end line's `the stream's read and written counts uneven at 0 of them` (a send with all read and the two
  counts apart says so once on stderr). The same fault put a course switch's warm-up layer 2 (sent while the boot
  demo is shown, `APP_SCENE_LOAD=0`) in before the shown frame's copy to the display (`GFX_LAYER_DEBUG=1`: "sent at
  copy 654 ... put in after copy 654"; fixed: "sent 638 ... after copy 639"); what that did on screen is unverified.
  Layer 1 (after the cut, the new race shown) was never affected.
- A fade's layers 1 and 2 keep their place by the byte counts (decided 2026-11-20): with the counts even that place is
  the views' place, and catching up would make the command processor read the frame's backlog on the game thread in a
  live fade's frames, the heaviest the menu has (two races drawn). While a view lives, a view's send in the same frame
  puts the fade's layer queued before it in with it, all read (run f2: PiP on, `APP_SCENE_LOAD=0`, D-pad switches:
  layer 2 sent with 640 copies read, in after copy 641; layer 1's 30 sends in after copies 647 to 675, one each). A send of layer 1 or 2 with
  the read count past the written one (never right: the 30 bytes' kind) says so once on stderr and counts in the end
  line's `uneven`. With the scene load on (the default) a course switch sends layer 2 only (its warm-up).
- How to check: `APP_PIP=1` on a copy of the owner's settings.json (Fire Field demo), the end lines above, and a
  shot of the main page (the tile shows the replay; the top left the menu).

## High refresh

A view's frames ride inside the shown frame. Aurora's presenter sees one true frame and one present, so the pace
counters, the request per true frame and its pairing stay the shown race's alone. A background instance never runs the
core's run ahead, never answers a draw request and never touches the shown race's takes. **No view counts in the shown
timeline.**

- `still`: meant to leave the still layers' passes out of each picture between (Aurora `GX_AURORA_LAYER_STILL`). The
  Vulkan walk never read it: such a view is drawn again in every picture between, as `drawn`. render1-vk79
  (2026-11-27) removed the unread marks (`RenderPass::layerMask/stillMask`); the way to bring it back is the walk's
  still pieces (vk.cpp `is_still`, the portraits' atlas), with a held-clock compare of the pictures between.
- `drawn`: the view's passes are drawn again in each picture between, as drawn (no correction).
- Later, `own`: a view with its own pictures between (core `TakeLayer`/`LayerFor` keyed by layer).

Lines that show a count slipping:
- `app: views: view 0 ...` at its end and every 10 s: fields raced, frames whole, layers sent, the same frame sent
  again, its field and its drawing on the game thread (mean, p50, p99), boot time, lives and loops.
- `races: view 0 ... races`: its boot time and the process's memory before and after.
- `app: views: view 0's layer as Aurora decoded it`: frames, draws and decode time.
- `[aurora-present] views:`: true frames that held still passes, passes left out, pictures between that drew none of
  a still view, and frames where none was left out (with the reason).

## Costs

Measured 2026-11-18 on the owner's PC (RTX 4090, 240 Hz), Windows, hidden and muted, paced, High refresh 240, the
menu over the demo race, a warm cache, 4200 frames a run, back to back with the same build (`~/projects/pip/run.sh`,
`stats.py`). The PiP played m102.fzrp (a 30-machine race). From frame 1200 on.

| | PiP off (3 runs) | still, 60/s (5 runs) | drawn, 60/s (3 runs) | still, every 2nd: 30/s (1 clean run) |
|---|---|---|---|---|
| main view pictures/s, mean (worst second) | 219-230 (180-208) | 156-189 (81-98) | 151-200 (93-106) | 200 (140) |
| true-frame interval p50 / p99 | 16.67 / 18.3-18.6 ms | 16.67 / 18.6-19.1 ms | 16.68 / 18.4-18.8 ms | 16.70 / 18.8 ms |
| game thread a frame p50 / p99 | 3.4-3.8 / 5.3-5.6 ms | 4.2-5.1 / 6.5-7.0 ms | 3.8-4.5 / 6.3-6.5 ms | 4.1 / 6.5 ms |
| the PiP's field on the game thread, mean (p99) | - | 2.5-3.2 (3.8-5.3) ms | 2.4-2.6 (3.2-4.4) ms | 1.6 (3.3) ms |
| of it its drawing (game draw code + GX translation), mean | - | 1.1-1.6 ms | 1.2-1.5 ms | 0.8 ms |
| the main view's own drawing, p50 | 1.4-1.6 ms | 1.4-1.7 ms | 1.2-1.5 ms | 1.3 ms |
| render worker: a true frame's end (mean) | 4.0-4.7 ms | 6.7-8.0 ms | 6.5-8.7 ms | 5.5 ms |
| render worker: a picture between (mean) | 2.2-2.4 ms | 2.5-3.0 ms | 3.2-3.9 ms | 2.2 ms |
| Aurora's stream thread: the PiP layer's decode | - | 3-4 ms a PiP frame | 2-4 ms | 2.6-3.5 ms |
| GPU: true frame / picture between | 1.2-1.8 / 0.7-1.4 ms | 1.5-2.0 / 0.9-1.2 ms | 1.8-2.3 / 1.4-1.7 ms | 1.4-1.6 / 1.0-1.2 ms |
| memory at the PiP's first frame | - | commit +77..+112 MiB, working set +60..+95 MiB | | |

Its boot takes 200-420 ms (7 fields to its title request, then its course's load in slices of the shown frames' spare
time). A whole replay played in the tile: 5139 of 5139 steps compared with the recording, 0 differed, results the
recording's; it looped and played again.

With the view on its runner (piece B, 2026-11-18 late, one build back to back, 4 interleaved rounds of 2400 frames,
the PC busy with other builds: WSL load 1-12; the game thread's figure here is its work plus its tail, where a
coroutine view's field ran):

| | PiP off | drawn, the game thread's coroutine | drawn, on its runner |
|---|---|---|---|
| main view pictures/s, median of the rounds (each) | 188 (1 run) | 126 (87, 119, 133, 140) | 164 (54, 142, 186, 198) |
| game thread work + tail p50 | 6.4 ms | 8.3 ms | 4.7 ms |

The spread of a mode is wider than the gap between modes: the render worker's CPU per picture between with the tile
(3.3-4.7 ms against 4.17 ms at 240) moves with the host's load, in every mode. The runner gives the game thread back the
tile's field (~3.5 ms a frame); the pictures between come back only with the render worker's cost (piece D).

What it means:
- The main view's **true frames keep their time**: interval and late frames as with the PiP off. No count slips: every
  frame is sent once, every still pass is left out of the pictures between, and no frame had a still pass after
  another draw or a first pass that did not begin cleared whole.
- The **pictures between drop** from ~225 to ~170 a second (60/s tile) or ~200 (30/s tile). The limit is the render
  worker: the PiP's draws (~4100 a frame, as many as the shown race's own: a whole 30-machine race at a quarter of the
  size) are encoded in each true frame (+3.5 ms), so fewer pictures between fit in the worker's 4.17 ms a picture.
  `still` makes the pictures between cheaper than `drawn` (2.5-3.0 against 3.2-3.9 ms), but the true frame's cost is
  the same.
- **Each view adds roughly its own race's cost**: its step and drawing on the game thread (~2.5-3 ms at 60/s), its
  draws on the render worker in every true frame, its stream on Aurora's decode thread. Several views multiply it.
  What scales it down: fewer pictures a second for a tile (`APP_PIP_EVERY`), and a smaller draw count per view (a
  later step: the game's own lower detail for a small view, or fewer machines drawn).

## The live lobby view (native/lobby-hero, 2026-11-19)

The Quick Play page's hero card shows the race of the lobby the player would join soonest, as it runs now, in a tile
(850 x 360 of a 2560 x 1440 picture). The page shows the course's still until the view is ready, then cuts to it. The
player is in no lobby and takes no seat. On by default on the try branch native/lobby-qp (the page's hero card,
menu/README.md "The Quick Play page", draws it in the card's picture, 642 x 270 1080ths), and only where the server
offers previews (Welcome.previews: else nothing asks the server and nothing boots); `APP_HERO=0` turns it off.

| Switch | What it does |
|---|---|
| `APP_HERO=0` | the live lobby view (view 1) off (unset or 1: on) |
| `APP_HERO_MATCH=FILE` | TEST: the spectator's match start it plays from a file, for whichever lobby is asked (a watching bot's handoff: `Online.Bots --watch --handoff FILE`), instead of the server's preview |
| `APP_HERO_RELAY=HOST` | its relay's host when the start names none (else the lobby link's server, `app_lobby_server_host`) |
| `APP_HERO_EVERY=N` | its pictures: every N-th field (1: 60 a second; 2: 30; 3: 20) |
| `APP_HERO_MODE=still\|drawn` | its high refresh, as the PiP's |

The interface (all on the game thread):
- The page (menu side, `menu_internal.h`): `menu_hero_frame(id, x, y, w, h)` each frame the card shows lobby `id` in that
  box (EFB pixels): asks for it, drawn at the largest divisor of the picture that still covers the box, and once ready
  lays its last picture cropped to the box's shape (`menu_gx_view_lay_cover`; corners are the page's). 0: nothing laid,
  the page shows the course's still. `menu_hero_let_go(why)` at once; `menu_hero_join(id)` on JOIN. `mo_quick_live`:
  the lobby ANY LOBBY joins, when it races.
- The program (`app_views.h`): `app_hero_ask(id, scale)` (every frame it is wanted; a frame without lets it go),
  `app_hero_ready(id)`, `app_hero_view()`, `app_hero_let_go(why)`, `app_hero_handover(id)`.
- **The scene load's hook**: `app_hero_handover` (app_views.c), called by JOIN on the Quick Play page (menu.c, the
  `mo_quick_choose` branch, through `menu_hero_join`). Today it lets the view go at once (the join's race needs the
  core's one session) and the join goes on as any; view 1's key (menu_gx.c `s_vk[1]`) still holds the last live picture
  until another is kept into it.

How it works:
- **Its start** is the server's preview (piconet-service and piconet-protocol `feat/lobby-preview`;
  net/lobby-preview-proposal.md): `hero_preview` asks `app_lobby_preview(id, 1)` (net_lobby.h, PreviewRace) once for the
  lobby asked, takes the PreviewStart held for it (`app_lobby_preview_start`, copied on the game thread: the view's runner
  reads the copy), and says `app_lobby_preview(id, 0)` when the card lets it go. A server without `previews` in its
  welcome is asked nothing (the still stays). A refusal (no_such_lobby, no_spectators, rate_limited, ...) is never said
  by the session (lobby_session.cpp holds it); the card asks again after 10 s. A start whose race ended, was refused or
  went silent is spent (by its text's hash): the lobby's next race's start boots it again.
- **The race over in the view**: LIVE and the live picture show only while the view has a race picture. Once the
  view's game leaves the race (its phase word, sim_image.h SIM_PHASE, read at each of its fields' ends on its runner:
  `app_races_view_game_phase`; seen at 0x29, the race, then anything else: the finish, the results, whose pictures
  are not the race's), or its layer drew no new whole frame for 1 s (HERO_STILL_S), the card cuts back to the course's
  still with no LIVE and no notice, the view is let go and that start spent; the preview stays asked, so the lobby's
  next race's start (the server sends it to a previewer as it starts) boots the view again. The log: `views: the live
  lobby view's race phase 0x..` as it changes, then `cuts back to the course's still (lobby ID): WHY`.
- **A silent relay**: no new official frame for 3 s once frames came (`app_core_view_watch_have`, `fzgx::OfficialHave`,
  read only): let go without a word, the card back on the course's still, the server asked again after 10 s.
- **A race that stands** (the relay's frames stopped: a server gone, a relay stalled): the lockstep frame stands and is
  drawn again, so the view's whole frames go on while its picture is one still frame. Its race's step
  (`app_core_view_watch_have() - _ahead()`) not grown for 1 s (HERO_STILL_S) while shown: `app_hero_ready` says no, the
  card shows the course's still with no LIVE, and the picture is laid again once it steps (log: `... has not stepped for
  a second`, `... steps again`). Before (2026-11-20, run h2c: the local server stopped mid-preview) the card showed the
  frozen frame under LIVE for the 3 s until the silent relay let it go.
- **Its race** is the core's spectator (`app_core_view_watch_begin`, app_core.cpp `OnlineBegin`, shared with the lobby's
  race): `"spectate": true`, no recording, no status board, no snapshots or RaceOver, no emblems, the lobby told nothing
  (`s_view_watch`; the relay's link words not the lobby page's). Booted in its slot at the page's ask (`hero_frame`),
  entered at its title request (app_direct.c `view_enter`: `app_views_watch`). Its gate turns give its runner back
  (app_step.c, `app_races_view_wait`), never the lobby link's frame (the shown race's).
- **Never waits for the relay inside the core**: the view's runner holds the core's lock in every hook, so a wait there
  would hold the game thread's core entries. `Host::WaitsForTheRelay` (port/core host.h; native: false while
  `s_view_watch`): WaitFor takes the packets that came once and returns as late; the lockstep frame stands (drawn, its
  step not run) and the next field asks again; the gate's 1 ms sleep is left out.
- **Nothing shown until live**: not visible (not drawn: `app_races_bg_unseen`) until `app_core_view_watch_state` says 2
  (the board past LOADING and the gate); its next whole frame is kept, then `app_hero_ready`.
- **Hurried** until live (`app_races_view_hurry`, app_races.c `view_hurries`): on its runner its fields run one after
  another (a go at most 100 ms) through its load, its cut intro before the relay's go, and its catch-up while a whole
  catch-up field (the core's RETURN_CATCH_UP, 30 steps) of the relay's frames is in hand (`fzgx::OfficialAhead`, read
  only). Then one field a shown frame, as every view, at most one ask a frame (`view_field_ask`: every 2nd field ran
  ~106 fields a second before, the lockstep standing every other one); more than 30 frames behind live, a second field
  in a go (the core's own way back, Host::SetPace, is empty natively).
- **Let go** (`hero_end`): a frame without the page's ask, `app_hero_let_go`, JOIN, any race asked (`app_views_busy`),
  a lobby match start held for the game, another lobby asked. Its core ends in its arena at its next field's end and it
  is freed the frame after (the PiP's way). Its race over, refused, or not live a minute after its course's first frame: that start is spent.
- **One core**: the PiP and the live view never live together (each boots only while the other's slot is empty).
- **Exactness**: its steps are the core spectator's own on official rows; only their pace changes. Not compared with a
  racer here: the bots send no checksums (`--no-checksums`), so the relay's spectator check compared 0 (unverified).

Lines: `views: the live lobby view ...` (asked, boots, races, caught up with fields at once, ready, let go, hands over),
`views: view 1 so far` with APP_VIEWS_LOG=1 (fields, frames, second fields, the relay's frames in hand).

The harness: `~/projects/lobby-hero-work/hero.sh` (a copy of the scratchpad's): a local Online.Server (packver's build),
29 AI bots racing 12 laps of course 1 with a CPU fill (30 machines), one bot watching whose spectator's start is the
file (given HOLD s after the go), the Windows native hidden, paced, muted, High refresh 240, its script to the Quick Play
page. `hero2.sh RUN PACKETS WAIT`: the same on the server of `feat/lobby-preview` (the native asks for the preview
itself; PACKETS the relay's `--watcher-catch-up-packets`; SPLIT=1 runs coordinator and relay apart and stops the relay
SILENT_AT s after the native starts). `limits.sh RUN`: the preview's rules on that server with bots only.

### Measured (2026-11-19, the owner's PC, RTX 4090; hidden, paced, muted, High refresh 240)

The tile in `still` mode at scale 1/3 (853 x 480 drawn, cropped to 850 x 360), live from frame ~1000; frames 2400-8400
read (6000 a run). Two rounds back to back (m2, m3: the pairs below); the tile off in each round.

| | off | 60/s | 30/s | 20/s |
|---|---|---|---|---|
| pictures/s, mean | 232.0, 234.1 | 228.6, 231.8 | 228.2, 230.6 | 229.9, 230.1 |
| pictures/s, worst second | 193.0, 198.8 | 176.8, 174.6 | 179.0, 180.5 | 196.9, 179.6 |
| pictures/s, 10th percentile second | 212.6, 217.8 | 198.9, 202.6 | 200.8, 203.9 | 209.9, 201.9 |
| game thread work p50 / p99 ms | 2.90 / 6.58, 2.64 / 5.30 | 3.03 / 6.27, 2.69 / 5.25 | 2.67 / 5.46, 2.58 / 5.15 | 2.74 / 6.69, 2.62 / 5.19 |
| true frames late (> 20.7 ms) | 19, 8 | 20, 4 | 7, 11 | 12, 4 |
| render worker's frame end ms | 1.95, 1.72 | 2.86, 2.57 | 2.10, 2.13 | 2.17, 2.02 |
| the tile's field on its runner, mean ms | - | 3.05, 2.64 | 1.94, 1.99 | 1.95, 1.81 |
| of it drawing, ms | - | 0.92, 0.81 | 0.38, 0.42 | 0.29, 0.27 |

- True-frame interval p50 16.67-16.69 ms in every run. Frames in hand while live 10-29; second fields 1-10 a run.
- **A hitch once, when the view starts**: worst true frame 35-56 ms (game work 22-43 ms, frames ~1007-1011) against at
  most 26 ms with the tile off; the game thread's longest wait for the core's lock 18-43 ms (the core's entry or boot).
  Not chased.
- **Catch-up** (run c4: a race 120.3 s in, 29 player seats + 1 CPU = 30 machines): start read the frame it was given,
  the course's first frame ~83 ms later, caught up 6.14 s after that; the first live picture kept **6.27 s** after the
  start was given. 7570 frames at ~1233 frames/s. Races 22-25 s in: ready 1.45-2.0 s after the ask.
- **Catch-up on the server's preview** (runs p40b, p10a, back to back, the native asking at the Quick Play page itself;
  a race 121 s in at the ask, 29 player seats + 1 CPU): the relay's spectator window at 40 packets: first live picture
  **6.94 s** after the ask (caught up at the relay's frame 7663, the race 127.8 s in); at 10 packets **7.12 s** (frame
  7671, 128.0 s). So the relay's window is NOT what bounds it on this PC (c4's "relay ceiling" was arithmetic, and
  wrong): both ~1100 of the relay's frames a second, ~112 of the view's fields a second (~9 ms each, 712 of 775 hurried
  one after another). The bound is the view's own catch-up on its runner (not yet looked into: frames per field, the
  go's 100 ms, the core's catch-up steps). The window at 40 costs nothing measured and helps a PC that catches up faster.
- **Recommendation: 60/s** (`APP_HERO_EVERY=1`). Its cost on this PC is inside the run-to-run spread of 30/s and 20/s
  (about -3 pictures/s mean, about -20 on the worst second); 30/s halves the tile's own runner time (weaker PCs).
- Functional (run f3): Quick Play page live in 1.45 s; B: let go, freed; A again: rebooted, live in 4.0 s; JOIN: hands
  over, let go, freed, the lobby's own watch caught up behind the demo by the existing path (~12 s).

- **On a real local server of `feat/lobby-preview`** (2026-11-19; scratchpad hero/bin `hero2.sh`, `limits.sh`): the idle
  native on the Quick Play page asked for lobby l20's preview and showed its race live (run p40b: the course card only
  at frame 880, the live tile at 1500); its player never in the lobby's roster or counts (/api/status mid-run: l20 29
  players, the native not among them; the server's players online 30 = 29 bots + the native, as any player on the
  page). The relay stopped (SIGSTOP of the relay process, coordinator and relay apart, run s40c): "relay went silent"
  3 s later, let go, the card back on the course's still with nothing said; the server asked again 10 s later (the
  same, spent start: nothing booted). Bots only (run L1): a forming lobby's previewer got the start at its race's go;
  a repeat ask the same token; three asks at once, two `rate_limited`; previewers 1-16 given tokens, the 17th
  `no_spectators`, a member's watch then given its token; an unknown id, another build's lobby and a locked lobby
  `no_such_lobby`; entering Quick Play ended a preview ("they entered Quick Play"); each start and stop a log line.

### Known open
- The hitch above at its start (and, unmeasured, at its end).
- The spectator camera follows racer 0, not the leader. No emblems.
- Exactness against a racer unverified (bots send no checksums).
- Catch-up bound by the view itself (~1100 relay frames a second here, 40 packets or 10): ~7 s for a race 2 minutes in.
- The scene load could hand the caught-up view race over on JOIN instead of letting it go and catching up again.
- The page's real card (the lobby redesign's). The server's preview is on `feat/lobby-preview` (service and protocol),
  not deployed: a server without it says no `previews` and the card stays on the course's still.

## Next steps (for the Quick Play tiles)

- **A core session per instance** (size: M for replay tiles, L for watched live races). The core keeps one session
  (`s_session`, a `unique_ptr<Session>` used across 10 files) plus process-wide parts: the freeze pulse, the run
  ahead, the rollback worker, the data window, the relay and the host's stop. Replay tiles need only the playback
  part: the session, the freeze pulse, the data window and the stop, switched with the instance (as `SIM_INST` state
  is switched in `app_races.c` run()), and no run ahead, rollback worker or scrubber for a view. A watched lobby race
  also needs the relay's connection and its rollback per instance. The native side is ready: views are N slots,
  layers 3..10, a key and pacing per view; `app_views.c` then picks one replay per tile.
- **The render worker's cost per view**: encode a view's passes once and reuse them (a still view's passes are left out
  of the pictures between already; its true-frame encode could move to its own command buffer, encoded on another
  thread), or draw small views with fewer draws.
- Mode `own` for views (core `TakeLayer`/`LayerFor` keyed by layer, Aurora's request with a list of layers).
- Layer textures are hashed whole at every load (Aurora `texel_hash_now`): a per-layer memo fed by that instance's told
  writes would cut the decode time.
- The I/O thread takes one job: a view's boot waits while the demo's next course loads, and the other way round.
