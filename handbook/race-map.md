# Race map: what runs in a race step and a frame

The race side of F-Zero GX (NTSC-U `GFZE01`, `main.rel`): what runs in a race step and in a displayed frame, what
each part reads and writes, where a mode or rule hooks it, and what a rollback must do with it. Start here for game
modes and rules, rollback, high refresh, replays and their checks.

As of native/dev fdd3e990. The game facts come from a static reading of the game's code (decomp C and main.rel asm)
plus one measured trace (10-29). They were not re-read for this page. What this page says about OUR code (native
places, image routines, the facts table) was checked against the tree. How the native step is built: handbook/sim.md.

Companion pages, not yet in this repo: race-map-flow.md (contact and race pass, ranking, progress, every event and KO
path, results, HUD), race-map-machine.md (one machine: flags, stats, energy, boost, walls, surfaces, CPU drivers) and
race-map-rollback.md (frame phases, what a rollback puts back, the measured writers). Code that cites them
(core mode.cpp, rollback_worker.cpp, image sites_energy.py) means the 10-29 copies in the rolling-line checkout's
docs/handbook/. Where an older research note and this map differ, this map holds.

## 1. How to read it

**Tags.** **[code]** read at the address given (or in matched decomp C); **[docs]** from our notes; **[measured]**
seen in a run; **[inf]** concluded, not read or watched. Experiments are named En (section 8).

**Addresses.**
- `fn_1_X` and a bare `0xX` are main.rel `.text` offsets, as the decomp names them. Site lists use **file offsets =
  text + 0xDC**; a guest address is text + 0x801BA73C (main.rel pinned at 0x801BA660). Example: the mode point
  0x8548C is guest 0x8023FBC8 (port/native/sim/image-sites.tsv row `mode_point`).
- `.bss X` = 0x803746A0 + X; `.data X` = 0x80327C60 + X.
- **R** = the race-setup block `.bss 0x3C30` (0x14B8 bytes, saved in replays; word +0x0 is the **rule word**).
  **G** = the game-state block `.bss 0x3C00`. **CM** = the car manager `.bss 0x6D820`. **M** = a machine's 0x620-byte
  block (array at `[CM+0x18]`, count CM+0x2A; index = M+0x4). **P** = its progress record `[M+0x49C]` (0x1FC bytes).
  **FZRC** = our race block (`port/image/routines/memmap.py` RACE; native `sim_image.h` SIM_IMG_RACE).
- Guest addresses: R 0x803782D0, CM 0x803E1EC0, machine array pointer 0x803E1ED8, race clock 0x80379744 (R+0x1474).
- Native code names these with macros: `sim_image.h` (SIM_R, SIM_RACE_TYPE = R+5, ...), `SIM_TEXT`/`SIM_DATA`.

**Rollback classes** (every row carries one):

| Class | Meaning |
|---|---|
| SIM | simulation state: a step reads it, the undo log puts it back, a re-run step recomputes it |
| SIM-FRAME | simulation state written **once a displayed frame**, outside the steps: a rollback restores the memory but does not run the writer again; it must be made step-safe |
| PRES-STEP | presentation run in **every** step (task flag bit 1), restored and re-run with the race: cameras, banner timers, effects, burner |
| PRES-LAST | presentation (flag 0) run only in a frame's **last** step under the netcode, every step of a straight run |
| DRAW | the draw manager and per-viewport drawing: reads state, writes picture state |
| OUT | requests to the outside (sound, rumble, ARAM): written by a step, never rolled back, muted in a re-run step |
| CROSS | a word presentation writes and a step reads (or the reverse): needs a fix (section 6) |
| VISUAL | a machine-block word restored with the block but left out of the checksum |

## 2. The frame and the step

### 2.1 One displayed frame [code]

`_prolog`'s loop, every displayed frame:
1. the input layer `fn_1_3308` (pads -> `.bss 0xA88` 6-byte records; replay playback overwrites them);
2. the mode machine `fn_1_ECC` -> MD_GAME's frame `fn_1_36B10`: the rule callback R+0xA8, pause, the sub-mode frame;
   in a race `fn_1_3A330`: the timed-mode timer, the leader's gap popup `fn_1_15E44C`, the race-over test R+0xCC
   and the results wait `fn_1_2DF98`;
3. MD_GAME's late frame `fn_1_37AA8`:
   - the **system manager** `[G+0x1500]` (pause overlay, rule block reset handlers), once a frame, also paused;
   - unless paused (`fn_1_3EFA8`): **the step** = the simulation manager `[G+0x21F88]` run by `fn_1_407C`.
     Native: app/app-sites.tsv replaces this call by `app_step_site()` (app/app_step.c), which runs 1 + K steps;
   - the game's own replay catch-up (rule bit 0x00800000): task filter 1, `.data 0x3599C` cleared, input layer +
     simulation manager per counted step. Our re-simulation copies exactly this;
   - **the race clock** R+0x1474 += 1 when the phase G+0x2A >= 0x29 (RACE), capped at 0x57E40 (100 min). Native:
     an app-sites.tsv row skips the count for a step that stood (a pause); extra steps count it too;
   - the **draw manager** `[G+0x220A4]` once per viewport (`fn_1_58C4`, `fn_1_5948`), the camera, `fn_1_9A770`, the
     HUD `fn_1_C7224` (skipped while G+0x10 is set; native also while `gfx_hud_hidden()`), `fn_1_627C`. Native wraps
     the viewport's view with `gfx_run_view_hook` (app-sites.tsv rows in fn_1_37AA8.c).

So **every once-a-frame reader** (race-over test, results wait, timed-mode timer, gap popup, drawing) sees the
previous frame's last step. The pause test freezes the step and the clock, not the system manager.

### 2.2 The task manager [code]

- `fn_1_3F8C(name, func, arg, prio)` inserts a 0x24-byte node (+0 func, +4 arg, +8 next, +0xC prev, +0x14 group
  flags, +0x1C time spent) **at the head** of list `prio`: equal priorities run newest first.
- `fn_1_407C` walks lists 0..31, skips list n when bit n of manager+0x10 is set, and with a non-zero filter
  (manager+0x14) runs only nodes whose flags & filter != 0. Native: `sim_frame.c` `walk`.
- **Flag 1 = the game's own "race" tasks**, kept by its replay fast-forward: `fn_1_83858`, `fn_1_C4ABC`,
  `fn_1_850C4`, `fn_1_34924`, `fn_1_1049E0`, `fn_1_1050D0` (draw manager), and 0x101 for `fn_1_C42F4`. All others 0.
- **Ours** runs every step of a frame but the last with filter 1, so flag-0 tasks run in the last step only. It adds
  bit 1 in every step to six flag-0 tasks: from phase 0x28 to the two cameras `fn_1_90E0`, `fn_1_EE44` (a camera
  button pressed in the countdown is redone by a rollback), and from phase 0x29 to `fn_1_15E1E8`, `fn_1_9A5CC`,
  `fn_1_58694`, `fn_1_98230`. Native: `sim_frame.c` `rt_cam` (image: `frame_tasks.py` `rt_cam`). The HUD banners'
  countdowns `fn_1_15E220` (BOOST POWER, FINAL LAP, the time extension) get bit 1 at their registration, and the
  countdown starts its banner (voice and timer) in the step, where the drawing did once a frame: a rollback over the
  lap line said the banner again (image `banners.py`; native rule-sites-banners.tsv, sim_rules_banners.c, 2026-12-01).
- Native runs a closed task table, `sim_frame.c` `s_tasks`: an unknown task address stops the program (sim.md).
- **First person view** = the chase camera's view 0 (image `raceview.py`). The machine's viewport slot M+0x475 stays
  seat 0's (the checksum covers it); instead 25 reads about the view answer 0 for the followed racer and 0xFF for the
  others. A replay played in another view gives the same checksums [measured: fp3, 2074/2074, rollbacks to depth 17].
  Native: all 28 raceview rows are in rule-sites-picture.tsv: `vo_port` / `vo_bits` (fn_1_ABAC, the view's change) and
  the 25 reads (sim_rules_picture.c `sim_rule_view_slot`, `sim_rule_view_seat`): the car's near-camera fade
  fn_1_86A2C (which hides the machine the camera sits in), the burner's fade fn_1_9A0A8 and the effects' view tests
  answer for the racer the cameras follow (the same `followed` as the place icons and the face board), so the racer
  watched after the finish, when out, live or in a replay is hidden in first person and seat 0's machine is drawn.
- **TV cameras `fn_1_EE44`** exist only for camera configurations 6, 9, 10. Our races run configuration 0 to the
  finish [measured]. At the first port machine's finish `fn_1_3B11C` calls `fn_1_5370(1, N)` (configuration 9);
  the task then draws from the executable's generator 0x801A63C0 at each shot change (about every 210 steps).

### 2.2a After the finish: watching [code]

What happens once the local racer has crossed the line or is out (native: sim_rules_follow.c, sim_rules_spectate.c;
image: frame_hud.py, frame_spectate.py, frame_specwatch.py, raceend.py):
- FINISH! from 480 to 300 steps of the finish countdown, the place from 300, the game's own finish camera on the
  racer's machine, the AI driving it.
- The results begin 480 steps after the last **player** seat's finish (the endtest). So a plain Solo race never
  reaches watching: its results come 8 s after the finish (the owner, 11-16: kept as the recomp).
- If the race is still on 734 steps (FINISH_SPECTATE) after the local finish, or 180 frames after the local racer is
  out, the racer watches: an online race with players still racing, or a mode with `race_waits everyone`. First
  followed: the best-placed racer still racing (a finisher), the leader (a racer out). `spectate` after a frame's
  steps sets control +248 (180), +56 and +252.
- While watching, `specstep` (before every step's walk) writes the choices into the game's own cameras and sets one
  up anew with fn_1_5370; `specwatch` (at the walk's list 20) leaves a racer who went out in that step; `spechud`
  keeps port 0's HUD. The choices are the core's spectator controls (spectator_frame.cpp, Role::KnockedOut: D-pad
  left/right the racer in race order, up/down the camera kind, X the leader, Y the battle, Z the view; no scrub), for
  a relay race and a practice alike. Natively there is no `speccontrols` (the image's own pad routine).
- A local racer who races again (a practice rewound) gets its chase camera back in the next step (`racing_again`).
- Picture only: a race watched, with any racer or camera chosen, has the trace and states of the race not watched
  (`APP_NO_SPECTATE=1` is the test's switch; checked on a 30-seat practice with a waiting mode).
- The observer's parts over a race watched (the order, the racer's card, the camera kind, the buttons) are the replay
  bar's with no bar: app_core.h `app_core_watch`, app_replays.c (`live`), menu_replaybar.c. Only in a race from the
  menu (the overlay is the menu's).
- The game's place icons (1ST, 2ND, 3RD over the leaders' machines, fn_1_12999C) are left out over the racer the HUD
  follows, racing, watching and in a replay (rankicons.py: sim_rules_picture.c `sim_rule_icon_port`).
- The watcher's pace behind live online: Host::SetPace is empty natively, so the core keeps the watch's speed itself
  (spectate.cpp WatchersSteps, since dd8d16dd: a frame of no step below speed 1, two official steps above it) for
  the race shown; a race run in the background (app_race_background: Host::FrameCanStand false) keeps one step a frame.

### 2.3 The step: every simulation task in run order

Priority, flag and registrar [code]. "0->1" = flag 0, given bit 1 by us. Native policy column: `s_tasks` in sim_frame.c.

| Prio | Task (registered by) | Flag | Role | Class | Native |
|---|---|---|---|---|---|
| 0 | `fn_1_F3AB0`, `fn_1_F326C` (`fn_1_395CC`) | 0 | replay record / playback | SIM | RUN |
| 2 | `fn_1_C42F4` EnemyTotalControlMain | 0x101 | CPU pre-pass: pair masks, routes, rubber band getters, a second LCG | SIM | RUN |
| 3 | `fn_1_C4ABC` x each CPU | 1 | CPU driver, seat n-1 first | SIM | RUN |
| 5 | `fn_1_34F38` sound_init -> `fn_1_35124` machine sound | 0 | engine sound | OUT | SKIP |
| 7 | `fn_1_83858` x each machine CarCalc | 1 | **the car task** (2.4); seat n-1 first | SIM | RUN, via `sim_machines_task` |
| 8 | `fn_1_E49D4` PhysObjCalc | 0 | physics objects that push and damage machines; filled only on courses 37, 38, 41 | **SIM run as flag 0** | RUN |
| 9 | `fn_1_850C4` CarUpdate | 1 | **the contact and race pass** | SIM | RUN |
| 10 | `fn_1_98230` Burner | 0->1 | engine and boost flames | PRES-STEP | SKIP |
| 11 | `fn_1_58694` effect update | 0->1 | effects; clears car object +0x390 bit 0x200000, which the contact pass reads (the game: only for machines the camera sees; ours: for every machine, row `eo_clear`) | PRES-STEP (CROSS, contained by `eo_clear`) | EFFECTS |
| 12 | `fn_1_128F54` Check | 0 | per viewport, nearest rival behind, for rank markers | PRES-LAST | SKIP |
| 12 | `fn_1_D2404` Face | 0 | face board; ours marks the followed racer (`sites_faces.py`) | PRES-LAST | SKIP |
| 13 | `fn_1_2C768` dummy_count_up | 0 | counter `[R+0x14A8]` += 1 in phase 0x29; Time Attack compares it | **CROSS**: into-step | RUN |
| 13 | `fn_1_34924` start_countdown, `fn_1_1049E0` Starter | 1 | the countdown | SIM | RUN |
| 13 | `fn_1_15E1E8` count_down_event, `fn_1_15E220` ex_time_cnt | 0->1 | HUD event timers, banners | PRES-STEP | SKIP |
| 20 | `fn_1_90E0` chase, `fn_1_EE44` TV (0->1); `fn_1_DCED0` FixCameraExec (0) | | cameras | PRES-STEP / PRES-LAST | SKIP |
| 21 | `fn_1_789E8` StageCalc | 0 | course animation: clock `.data 0x1DFA4`, fades `.bss 0x6D620`; a step reads a fade on course 8 | **CROSS**: into-step | RUN |
| 21 | `fn_1_6394` CameraExec | 0 | camera support | PRES-LAST | SKIP |
| 22 | `fn_1_56D4C` (per player) | 0 | per-player presentation (native name: CarShadowCalc) | PRES-LAST | SKIP |
| 23 | `fn_1_9A5CC` BackGroundCalc | 0->1 | scene objects and mines; **writes energy +0x184 and surface flags +0x218** | SIM | RUN |
| 25 | `fn_1_14A028` GameResultCtrl | 0 | results screens' state machine | PRES-LAST | SKIP |
| 29 | `fn_1_E9BA8` GhostCalc (`fn_1_E9770`) | 0 | Time Attack: machine 0 sampled into the run's ghost, the ghosts played; nothing of the race reads it | SIM run as flag 0 | RUN |
| 30 | `fn_1_2FDBC` car_status_check | 0 | Time Attack (type 2), seat 0: stats compare; registered in Solo's Time Attack only | SIM run as flag 0 | RUN |
| 30 | `fn_1_2DB50` reward message | 0 | Time Attack's results with a reward message | PRES-LAST | SKIP |
| - | `fn_1_8F62C` the setting screen's pilot (`fn_1_12D404`) | | Grand Prix phase 0x26: a pilot per port with a machine (+0xE not -1) | PRES | SKIP |
| - | `fn_1_40BE4`, then `fn_1_40D44` (`fn_1_40E08`) | | Grand Prix: the finish's picture of the results, copied to ARAM | PRES | SKIP |
| 31 | `fn_1_F7128` RumbleMain | 0 | the pads' motors | OUT | SKIP |

SKIP and EFFECTS tasks go to `sim_presentation_task`; the program's `presentation_task` (app_step.c) runs every one.
The draw manager's tasks (once per viewport, DRAW) include `fn_1_E95B4` PhysShadowPreRend and `fn_1_F78AC`
GameCalcLight: they are draw tasks, not simulation tasks [code]. Others: `fn_1_8DD54` SetAllCarLOD, `fn_1_9A7BC`
BackGroundDisp, `fn_1_58994` and `fn_1_12907C` rank markers, `fn_1_1050D0` StarterDisp, `fn_1_15C36C` HUD, `fn_1_D27B8`
FaceDisp, and `fn_1_7BAF8`, `7E9C4`, `78EBC`, `E38D4`, `E39F0`, `F78D8`, `545B8`, `F23E8`, `58D38`, `3F8EC`, `7EAE8`,
`58C6C`. A race whose mode draws ghosts (window flag GHOST_TASK: seat.look ghost or GHOST_GAP) has one more, ours:
the ghost task at GhostDisp's priority 0x1A (sim_rules_ghost.c, put in the set by fn_1_36330's set-up after fn_1_E9770, bound
at the key 0x8180FFD0): each seat `mode_look` set aside, Time Attack's two passes (fn_1_EE530), then GHOST_GAP. Drawing only. The burner is its own deferred
draw (fn_1_98F28), so an invisible seat's flames are a row of their own (ghost_burner: look 2 draws none); a ghost's
flames stay full, as in the recomp.

### 2.4 Inside the car task `fn_1_83858(M)` [code]

1. M+0x614 = 0, M+0x610 = 0 (contact UI, side-attack strength).
2. Controls: flag 0x80 -> zero; flag 0x04000000 -> the CPU's block copied in (`fn_1_C6ED4`); port M+0x474 = -1 ->
   zero; else the pad record by the control scheme M+0x590.
3. Flag 0x1 when CM+0x158 is set (dead in a race: CM+0x15C stays 0).
4. **The pre-hook** `[CM+0x30]` = `fn_1_331EC`, the rule hook: start hold, lap-1 boost rule, the dormant per-machine
   callback R+0xD0, the setting table, the stats rebuild, flag 0x1 under Restore. Native rule sites in
   rule-sites-seat.tsv (`custom_step`, setting calls; C in sim_rules_seat.c).
5. **`fn_1_236CC` the machine step**: the restore gate `fn_1_2BF8C`, then the physics.
6. `fn_1_83CB0` (the point behind and above, +0x4A0).
7. CM+0xD4[seat] -= 1 when non-zero: the hit flash, set to 18 by the car drawing `fn_1_86E08`. A drawing-written
   word the step counts down: CROSS, no simulation reader.

## 3. Ranking and progress

- **Ranking** `fn_1_8B9B8(R)`, every step from the contact pass through CM+0x154. Groups: finished (flag 0x10000, by
  P+0x1D8 frames + P+0x1DC fraction, ascending); racing (Restore set, or 0x08000000 clear; by distance P+0xF8,
  descending); retired; flag 0x20000000 last. **Ties keep the previous step's order.** Outputs: CM+0x23C[r] = seat,
  CM+0x21C[seat] = r, P+0x115 = r, **R+0xE[r] = seat (current standing, not the grid)**, R+0xA = machines still in the
  race (finished included), R+0xB = finished. SIM.
- **Course progress** `fn_1_8A1B4(M, 0, R)`, every machine from the contact pass and the restore's placement: lap
  clock P+0x160, checkpoint search, skip limit (1000 m; 1500 on course 3), wrong way (P+0x10C after 30 steps,
  P+0x110 = changed this step), **P+0xF8 = lap length x P+0x11C + lap distance**, laps P+0x118, lap times, and
  **machine flag 0x40000 = the lap event**, set at 0x8B4E4, cleared at the next step's start: it lives one step [E1].

## 4. Race events

| Event | Where, when | Read it at the mode point as | Class |
|---|---|---|---|
| Countdown and GO | countdown `.bss 0x26C68` from 420; GO = phase G+0x2A becomes 0x29 when the count is below 60 | phase 0x29, or race clock != 0 | SIM |
| Lap crossed | flag 0x40000 set in `fn_1_8A1B4`; booked by `fn_1_327F8` | flag 0x40000, or P+0x118 rose | SIM + PRES-STEP |
| Final lap | `fn_1_327F8`: P+0x118 = laps - 1 and race type != 3 | P+0x118 = R+0x4 - 1 | SIM |
| Finish | `fn_1_250F8`: flag 0x10000, bonus M+0x210 | flag 0x10000 rose | SIM |
| Out | the verdict `fn_1_32600` -> `fn_1_32200`, booked in `fn_1_32A40` | the verdict became true | SIM |
| Restore | Restore rule (R bit 0x8000): M+0x214 = 180 in `fn_1_24A4C`, 270 for a broken-down machine (flag 0x80; the decomp's unset `contact` is the caller's non-zero r30 on the console: site row, wreck-2), 180 again with flag 0x40000000; exit at 20 | M+0x214 != 0 | SIM |
| Race over | `fn_1_33890` once a frame; ours: the endtest (image `raceend.py`; native sim_seat.c, app_step.c) | the `END_*` words | SIM-FRAME made step-safe |

**Every path that takes a machine out** [code]: energy below 0 (`fn_1_24F10`); a contact explosion (-> `fn_1_25004`);
a fall or strip KO (`fn_1_24A4C`); a wall or death surface (`fn_1_2A694`, `fn_1_2A8D0`); the skip limit (0x8B750);
lost course (0x8AAF8, flag 0x800); a CPU at rest (0x24DBC, 0x08000000); time over and the timed mode (`fn_1_32600`,
0x10000000); versus's last human (`.bss 0x25B98` > 420).

**Race types** (R+0x5) [code]: 0 versus; 1 Grand Prix; 2 Time Attack; 3 free run (Practice); 4 no finish; 5 special
KO rules; 6 laps. Native: the type comes from the race block (`SIM_IMG_RACE_TYPE`, set up in app_direct.c); demo races
use 3 (sim_demo.c); sim_rules_results.c sets 1 for a moment around a results call and puts it back.

**Grand Prix's phases** (type 1, Solo's GRAND PRIX, app_grandprix.c) [run]: 0x25 course intro (`fn_1_382C4`: the
course of R+0xA6 / R+0xA7 by the cup table `fn_1_12EF24`), 0x26 the machine setting (`fn_1_3867C`: a pilot model per
port whose menu machine M+0xE is not -1, `fn_1_12D404`, then the course loaded in place), 0x27 course view, 0x28
countdown, 0x29 race, 0x2A results (its own save `fn_1_1310FC`; at its exit `fn_1_2CBAC`, then the next race while
R+0xA7 < 4, else mode 14 asked: the ceremony, fze.winning.rel; for a winner it fades out to mode 16, the interview, which
gives the winner's tickets and items and saves; for any other place its reward messages `fn_1_3FDA8` -> `fn_1_2D524`
add them, then its autosave, then mode S+0x190), 0x2B fail_result (a retire: a spare machine R+0x13F6 used, back to 0x28). The race is
over when the finished humans R+0xC reach R+0xD (`fn_1_33890`); the finish counts a human by its port M+0x474.

## 5. The machine (short)

- **Flags** M+0x0: 0x2 airborne, 0x10 landed this step, **0x20 boosting**, 0x40 boost request, 0x80 broken down,
  0x200 CPU rules, **0x400 has driven since the start or a restore**, 0x800 destroyed, 0x10000 finished, 0x40000 lap
  event, 0x02000000 machine contact this step, 0x00800000 / 0x01000000 wall / other plane push, 0x04000000
  AI-driven, 0x08000000 retired.
- **Stats**: `fn_1_331EC` rebuilds every seat's 0xB4 block each step but copies it into the machine only without
  flag 0x04000000. Ours hides that flag during the hook call (image `standin.py`; native sim_seat.c, the rule hook's wrapper), so every
  seat is rebuilt each step [E6]. 0x04000000 is not a CPU marker in our races.
- **Energy** M+0x184, max M+0x5DA = 100; out below 0 (strict); pit +1.1111112 a step; restore refills to >= 50; KO
  credit +6.67.
- **Contact** `fn_1_239C4`, all pairs i < j, i-major. **M+0x514 is an immunity mask** (0x80000000 >> j; -1 during a
  restore and 60 steps after). The game keeps **no record of who hit whom** beyond the step.
- **Slide** (hover-corner flag 4): set on the ground, cleared in the air.
- **G+0x22704[p] is max speed** (M+0xD8); `.bss 0x26B04[p]` and result record +0x13 hold **skulls** (M+0x482).

## 6. Presentation and rollback

- **The rule**: anything a step reads stays restored. Once-a-frame code may write only memory no step reads, or memory
  it rewrites whole from step state. A once-a-frame writer of step-read memory moves into every step; a random word
  shared by step and drawing is saved and put back around the drawing.
- **Measured**: port/facts/rollback-state.tsv, columns `writer` and `fix`. As of now: 8 into-step (car-presentation,
  stage-clock, background-words, timed-mode-timer, frame-count-dummy, mode-frame-count, stage-fades, car-drawn-word),
  8 open (simulation-memory, allocator-blocks, viewport-record, delayed-free, projection, maths-area,
  collision-work-area, block-copy-buffer), 1 rng-guard (the effects' generator `.data 0x1D628`), 3 untrack, 7
  settled, 2 done (leader-gap-pending, lap-list-entries). Which rows native handles and how: sim.md.
- **Static**: PhysObjCalc and car_status_check / dummy_count_up's Time Attack test are SIM run as flag 0; the
  timed-mode timer R+0xA4 moves once a frame (SIM-FRAME): a desync in any timed mode under the netcode.
- **Events the drawing misses** in a frame of 1 + K steps: the lap sound (reads flag 0x40000 at draw time) and the
  wrong-way sign and voice (P+0x110): an event in any step but the last is lost [code + inf].

## 7. Hook points

Native rows live in port/native/sim/rule-sites-*.tsv (C in the matching sim_rules_*.c); image-sites.tsv maps each
image site to its native place.

| Need | Point | Kind | Notes |
|---|---|---|---|
| **game_start**: a mode's setup, once | `fn_1_34924`'s entry: the countdown task's first step; machines made, none stepped | new site | a step's: a rollback runs it again |
| **The mode point**: a mode's logic, once per step | 0x8548C, the `lwz r3, 0x15C(r31)` after `fn_1_850C4`'s race-callback loop | site `mode_point` (rule-sites-mode.tsv, sim_rules_mode.c) | sees the step's final results; every step, extra ones included; mode block in the game heap (SIM) |
| Book a decision in the same step | 0x8544C (before the race-callback loop, after ranking) | new site | ranking sees it only at s+1 |
| **Per-seat rule, before the machine step** | pre-hook `fn_1_331EC`; join 0x33244 runs for every seat after the lap-1 rule | wrapper / site | humans and CPUs alike |
| Dormant per-machine callback | R+0xD0 (0x803783A0), called `fn(R, M)` at 0x33248 when non-zero | data | no module writes it; replays copy R [E13] |
| **Stat override** | 0x3364C (`custom_step` / seat sites, rule-sites-seat.tsv); 0x33814 for vanilla CPU seats | existing site | never scale M fields in place for a CPU (it compounds) |
| **Boost refusal** | clear flag 0x40 at 0x33244; in physics 0x27280 -> 0x2734C; dash plate 0x2718C -> 0x2725C | new site | the mode point is too late |
| Force a boost | set flag 0x40 at the pre-hook | data | the game's own start applies |
| Boost / dash-plate length | `boost_length` 0x272D0, `dash_plate` 0x271C4 | existing sites | |
| Boost cost | M+0x4DC per seat, written at the pre-hook every step | data | default 1.0 |
| Pit rate | `fn_1_289B4` 0x28CAC (`lfs` of `.rodata 0xAE0`) | new site | |
| **Hit recording** | 0x851B8 `extsb r3, r28` (i in r28, j in r27); clear at 0x85128; KO pairing 0x246D4/0x24714 | new site | the game has no such record |
| Damage, knockback, wall, bounce, spin | 0x242DC knockback, 0x24588/0x24674 damage, 0x245BC/0x246A8 spin, 0x269D4 wall damage, 0x26BC4 bounce | sites | stock bits by default |
| Energy, damage, KO credit | write M+0x184 clamped to [0, max] at the mode point; `fn_1_24F10(M, x)` for damage; `fn_1_2A318` credit | data / game routine | never write <= 0 to KO: call `fn_1_24F10` |
| Ranking override | wrap CM+0x154 and re-install each call, or write CM+0x23C/0x21C, P+0x115, R+0xE after it | wrapper / data | |
| Skip limit | the `lfs` at 0x8A470/0x8A484, or the r25 test at 0x8B73C | new site | |
| Refuse a restore | 0x24CB8 | new site | |
| Respawn a seat | M+0x214 = 180 with the flags `fn_1_248C0` wants | data | not proven safe [inf] |
| Eliminate a seat | answer "out" in our verdict (image `outtest.py`; native sim_seat.c, core out_test.h) | existing | booked at s+1 |
| Stock banners | call `fn_1_15E540`, `fn_1_15E5E4`, `fn_1_15E764` from the mode point | game routine | re-simulated safely |
| Speed scale | P (M+0x94) x= f and M+0x17C x= abs(f) at the mode point | data | teleports (M+0x7C) are not safe: track caches go stale |

## 8. Open

Measured on 10-29 (nine headless playbacks, the 0.5.2 trace build): E1 lap event lasts one step (confirmed); E3
first step's order = grid order, seat 0 at the back (confirmed); E4 dummy_count_up written once per drawn step,
restores reset it (confirmed); E6 stats rebuilt every step for all seats (confirmed for ours; vanilla CPU skip
open); E7 wall bits (confirmed); E9 PhysObjCalc slots on 37 and 38 filled, forced rollbacks passed, no hazard hit
happened (divergence open); E11 pit +1.1111 a step capped at 100 (confirmed); E13 R+0xD0 is 0 on four courses.
Not run: E5 timed-mode timer, E14 the leader's gap popup. Open: E2 coin-slot counts in Practice and courses 29, 39;
E8 meaning of group A's +0x280 word; E10 the set half of car object +0x390; E12 the drawing's use of car data +0x49.

Not known:
- The thrust term scaled by flag 0x2000 in `fn_1_26F34` 0x27714; what `fn_1_9D260` (active layer mask) returns.
- A reader of machine flags 0x100 / 0x80000000 a search cannot see.
- Whether a pointer in R+0xD0 would travel with replays' copy of R (`fn_1_3EF14`).
- `fn_1_131C08` and `fn_1_FDB40` (touch +0x390 bit 0x200000) have no caller in main.rel.
- Who draws the executable's generator 0x801A63C0 on courses 8, 15, 25; which courses animate StageCalc objects.
- Rule word bits 0x2, 0x10000, 0x20000; the names of race types 4 and 5.

Why this page is the reference: it was written 10-29 to replace scattered research notes (re-machines-physics,
re-controls-ai-race, versus-race-flow, machine-state-map) and corrected them in 15 places (flag 0x20 = boosting,
M+0x514 = immunity mask, skulls not places, Grand Prix = type 1, and more).

Sources: the decomp's matched C (fzero-gx-decomp `src/rel/main_rel/`), the main.rel disassembly, port/image/routines
(netframe.py, frame_entry.py, frame_tasks.py, frame_replay.py, raceend.py, outtest.py, banners.py, memmap.py,
direct.py, standin.py, untracked.py, mute.py, raceview.py), port/facts (rollback-state.tsv, machine-state.csv,
game.tsv), and port/native/sim (sim_frame.c, image-sites.tsv, rule-sites-*.tsv).
