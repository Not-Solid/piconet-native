# Sim: the race step, rollback and exactness

As of native/dev fdd3e990 (2026-11-16). Current truth only; the dated history is port/native/sim/README.md and
port/native/app/README-rollback.md. Rules for every agent: handbook/README.md. The game's own frame and step order:
handbook/race-map.md.

## What the sim is

- The race is the decomp's C compiled natively. Nobody writes game code by hand.
  - Stage 0, port/native/portable: the generator. It reads the decomp and writes a tree clang compiles.
  - Stage 1, port/native/ppc: hand C for what has no C (matrix library, exact-float helpers, asm-only functions).
  - Stage 2, port/native/sim: the arena, the step entry, the frame routine for one step, the rule sites' C.
  - port/native/app links all of it with the core (port/core) into the whole game.
- The memory rule (sim_mem.h): memory holds the console's bytes, big-endian; C values are host values. Every load
  and store of game memory goes through `sim_ld*` / `sim_st*` and swaps. A pointer in memory is a 4-byte guest
  address, 0 is NULL. Guest address `a` is at host `ppc_mem_bias + a`.
- `ppc_mem_bias` is `__thread` (sim_mem.h), so the rollback worker's threads see their own arena.
- The arena (sim_arena.h, sim_arena.c): one 4 GiB reserved window. Committed: main memory plus the data window
  (0x80000000..0x81860000), the locked cache (0xE0000000, 256 KiB), the sim's stack (0x90000000, 1 MiB), the
  machine table (0x23800000, read only), presentation memory (0x81A00000, 38 MiB, shared by every arena, no step
  reads it: menu_pres.c) and the hardware registers (0xCC000000). Full table: sim_arena.h's header. Any other
  access faults and is reported with its guest address (`sim_os_fault_reporter`).
- The step runs on the sim's stack inside the window, so an address of a local stored in memory is a guest address.
  A host pointer stored to memory stops the sim (`sim_mem_fault`).

Why big-endian: a snapshot is a copy, the disc formats load with the game's own code, type punning stays exact,
and the checksum and undo log read the same bytes as on the console.

## The step boundary

Where the step runs (one place): app/app-sites.tsv replaces the simulation manager's call in fn_1_37AA8
(`fn_1_435C(...); fn_1_407C();`) by `app_step_site()` (app/app_step.c). It returns "stood"; a second row stops
the race clock for a stood step. Everything else of the frame (race clock, phase machine, presentation, frame
counters) is the game's own code around it.

One step, in order:
- app_step.c `app_step_site`: the session words, the core's network hook (`net_timed`, `core_session`), then
  `step_once` -> sim/sim_frame.c `sim_frame_site(extra)`.
- `sim_frame_site`: stepclock (main.dol frame counters from the running-step count), the mute words (control
  +488/+492), the stand test (practice pause: STOOD 2; a mode's pause: STOOD 1 and `sim_host_mode`), `rt_cam`,
  `simgen`, then `walk` (fn_1_407C over the simulation manager), `genlog`, `image_checksum`, the step word +1.
- More steps in the same frame (K > 0, a rollback's re-run): app_step.c `extra_steps_run`, the image's
  frame_entry.py loop: endtest and its cut, the delayed-free pass fn_1_4928, the hook, finwatch, the step.
- sim_frame.c `sim_race_step` is the same step plus the frame's tail (race clock, `view_pass`, phase machine
  fn_1_36B10, `racetasks`). Only the comparison tool uses it (tools/simrun.c `native_body`, via `sim_step`).

The task policy (sim_frame.c `s_tasks`, by retail address):
- RUN: the step's tasks (CPU drivers, CarCalc, PhysObjCalc, CarUpdate, BackGroundCalc, StageCalc, replay record and
  playback, Starter, Time Attack's car_status_check and GhostCalc fn_1_E9BA8, ...).
- SKIP / EFFECTS: presentation tasks (cameras, sound, burner, Check, Face, shadows, results, Time Attack's reward
  message fn_1_2DB50, Grand Prix's setting-screen pilot fn_1_8F62C and the finish's picture fn_1_40BE4 / fn_1_40D44,
  rumble). They go to
  `sim_presentation_task`. In the program that is app_step.c `presentation_task`, which runs every one of them (the
  program is the whole game) and wraps the two camera tasks in `menu_game_camera_restore` / `_apply`.
- The effects task writes one word the race reads: the car object's +0x390 bit 0x200000 ("this wreck explodes when
  touched": the contact pass destroys a touching machine that has it). The game clears it only for machines the local
  camera sees, so the row `eo_clear` (rule-sites-mines.tsv, the image's effects.py) clears it for every machine before
  the camera check. A step without the task makes the same write (`sim_rule_effects_clear`, EFFECTS). Until 2026-11-17
  the program had only the second and never reached it: two games of one online race split at a wreck's next contact.
- The rule behind it: a race rule of the image lives at its place in the game's code (a site row), so it runs
  whenever that code runs. A stand-in called only where a task is NOT run protects nothing once the task runs.
  sim/check_race_sites.py holds image-sites.tsv to it (every `race` row names a rule-sites table with a row on its
  function); it is the landing's first gate (land-gates.txt).
- CarCalc goes first to `sim_machines_task` = app/app_partial.cpp `app_partial_task` (per-machine rollback).
- Any address not in the table stops the program (`sim_missing`). The table is closed on purpose: a new task is loud.
- Which tasks run in a step before its frame's last: filter 1 (node flags), with .data 0x3599C cleared. A practice's
  step run again to show a moment (control +492 = 0xFFFFFFFF) runs whole (`whole` in `sim_frame_site`).

What the drawing writes that a step reads. The boundary is measured, not enforced. port/facts/rollback-state.tsv
has a row per region with `writer` and `fix`. Rows the drawing writes and a step reads, as of now:
- into-step (the writer should move into every step): car-presentation, background-words, frame-count-dummy,
  car-drawn-word.
- open (no fix chosen): simulation-memory (catch-all), allocator-blocks, viewport-record, delayed-free, projection,
  maths-area, collision-work-area, block-copy-buffer.
- settled (shown harmless): task-manager-words, hud-state-word, hud-entries, race-clock.
- rng-guard: the effects' generator (.data 0x1D628), saved and put back around stood frames (below).
- Course 41: the drawing's per-viewport pass starts triggered animations whose objects are the next step's
  colliders. So course 41 is always drawn. The rule is one facts row, `DRAWING_FEEDS_STEP` (port/facts/game.tsv),
  read as core `DrawingFeedsStep` (game_facts.h; present.cpp, spectator.cpp, frame.cpp, files_match.cpp),
  `SIM_DRAWING_FEEDS_STEP` (app_replays.c `app_replays_start_unseen`, sim_rules_follow.c) and memmap's (follow.py).
  sim_frame.c `view_pass` does the same pass for simrun. Relay races and practices refuse 41 (files_match.cpp
  `RollbackCourse`: a step run again differs there) and the scrubber is off on it; 37 and 38 measured equal.

Skipping the drawing:
- Late-frame skip: core present.cpp `Decide` (not with high refresh or run-ahead on, not on course 41, never two
  frames running). Native reads its answer in app/app_core.cpp `app_present_draw` / `app_present_skip`. Whether it
  ever fires natively with high refresh on: unverified.
- Draw only what is seen: `app_present_draw` returns 1 (draw nothing) under a replay start's cover.
- Both rest on the drawing feeding no step. That holds on the races tested; the open rows above say it is not a rule.

Pause never changes the race (owner rule):
- A stood step runs nothing of the race (STOOD 2). Frame counters come from the running steps.
- app_step.c `effects_rng_hold` / `effects_rng_put_back`: after a frame whose step stood, the effects' generator is
  written back before the next frame's steps and before the core's hook. Frames that show an earlier moment (rewind,
  load) keep their pulls.
- The game's own sound stop (fn_1_A0C68) at the first stood step and restart (fn_1_A0D20) at the first running step
  after it, however the race got there (sim_frame.c `s_se_stopped`, SIM_INST: the stop shuts the sound manager's
  channels, memory no rewind puts back). Until 12-09 the restart came only after a step that stood, so a jump that
  resumes at once (the pause menu's RETRY within the reach: the seek to the race's first moment) left every sound
  effect shut until the next pause's resume (retry-1).
- Latent: frame-count-dummy (R+0x14A8, .bss 0x50D8) is read only by Time Attack's check. Solo's Time Attack runs as a
  plain game (app_timeattack.c: one step a frame, no stood step, no rollback), so it holds; a Time Attack with our
  pause, a rewind or extra steps would have to hold it.

## Rollback and undo

One rollback library: the core's `Rollback` (port/core/src/rollback.h) over the undo log. Nothing in native saves
or restores memory by itself. The recomp's design, linked through the core.

- undo_log.h / undo_log.cpp: per step, 32-byte blocks of main memory and of the locked cache (`Undo.blocks`,
  `.scratch`) with their content before the step, plus the generator word. A kept entry's lists are of its own size
  (`FitEntry`; the gathering list goes back to the spare ones): 36 bytes a block. Measured 2026-11-20 over 7200 steps:
  a one-machine practice on Green Plant: Spiral ~17 KiB a step and keys ~12 KiB (the recomp's practice ~23 and ~12);
  the menu's 30-machine drive ~122 KiB and ~20 KiB (78% of the machine array's blocks change every step); Meteor
  Stream about twice the other courses.
- page_guard.h / page_guard.cpp: tracked pages made read-only; the first write to a page on any thread faults, the
  handler notes it and lets it go on. Two guards per process (0 the game's memory's, 1 the replay's front edge's
  arena's: `Rollback::OwnMemory`), one handler; other handlers are chained.
- Driven by the core's frame.cpp NormalStep: `SaveStep`, `RestoreTo`, `Resimulate` (K into control +8). The rollback
  path is taken in the race phase 0x29 only (frame.cpp `KindOfFrame`), so a countdown never rolls back.
- Restores are told to the renderer: undo_log's `Told` -> Host::Written -> gfx_mem_written (Aurora's textures).
- The scrubber's packer: zstd level 1 with the step before as prefix (core Pack/Unpack). The native host
  (app_core.cpp `ZstdLent`) lends each call a context from one pool for packing and one for unpacking, which it never
  frees: as many contexts as calls ran at once, not one set for each replay or log opened (until 2026-11-20 each thread's
  were made again and leaked). After an error the context is reset. At the end the log says how many were made.
- Packing behind (undo_behind.cpp, `Rollback::PackBehind(window)`; practice and the menu's drive: 1200 steps):
  units of 32 steps older than the window are packed with the scrubber's packer (`PackEntries` / `UnpackEntries`,
  lossless) on one process-wide thread. The game's thread only moves an old unit's entries into a job (one a step;
  `try_lock`, no waits) and takes results back. The packed unit nearest the window's top is unpacked ahead of a
  rewind (one at a time); a move into packed history (`Rollback::Fetch`) asks for its units and practice shows the
  moment it is at until they are back, and a unit asked for is not packed again for 600 frames. `RestoreTo` never
  restores from a packed unit: as a last resort it unpacks on the game's thread and says so (`BehindMustHave`).
  Rebase drops the units and jobs above, Final those below. `fzgx::ProcessEnd` turns the packer off (jobs then come
  back refused: the log keeps its entries) and `fzgx::Init` on again; a core's `Shutdown` leaves it on, so the menu's
  drive after an online race packs (until 2026-11-20 Shutdown turned it off).
  A unit that will not unpack (never seen: zstd is lossless) drops the log's history below that unit's end
  (`LoseBelow`); `RestoreTo` then goes to the new oldest step, returns false and logs it, and never restores half a
  moment. Practice's `Reach` uses the key below instead.
  The packer's and the freer's threads start through `StartApart` (undo_log.h); if a thread does not start, its work
  runs inline (nothing packed behind, a big log freed where it stops) and a line says so.
  Measured 2026-11-20, a 30-machine practice: ~3.3 times
  smaller (35.6 KiB a step against ~118); at step 3964 the log 149.3 MiB + 82.3 packed against 433.3; the far
  load from step 4799 to 1651 three frames later, no frame longer; 0 units unpacked on the game's thread.
  Test switch `FZGX_TEST_PACK_BEHIND=<steps>` (0: off). Core tests test_rollback_behind.cpp.
- `Rollback::Stop` (and the end of a log still active) hands a log of 64 MiB or more (entries, keys, packed units) to
  the process's freer (rollback.cpp `Freer`: one thread, a queue, never destroyed; what is queued at the process's end
  is left to the system). Nothing waits for it: not Stop, not the next Start, not ~Rollback. A practice's log is ~0.5
  GiB a lap; freeing 1.5 GiB on the game's thread held a practice's race end ~580 ms, and ~Rollback joining that free
  held the menu's D-pad course switch after a long drive up to 2.2 s (2026-11-20). Memory: logs queue beside each
  other only while the bytes waiting stay under 2 GiB (`FREEING_MOST`), else Stop waits for the queue first and says
  so ("a stopped log of N MiB waited"); one log alone always goes. `Rollback::Freeing` / `WaitFreed` for tests.
  practice_session.cpp `End` says how long its stop took.
- What a rollback puts back is port/facts/rollback-state.tsv's `restored` column. Its rules are checked by the
  core test `TestRollbacksStateList` (port/core/tests/test_rollback_state.cpp) and the image's list of memory never
  rolled back (untracked.py) by port/image/tests/test_rollback_state.py. sim_frame.c `sim_untracked_write` writes that
  list into control +0x700 before every hook.
- Per-machine rollback (app/app_partial.cpp, the recomp's lanes_partial*.cpp): on by default. The walk hands
  CarCalc to `app_partial_task`; a re-run runs only the machines that need it and puts the rest back. The units in
  sim/lc-tracked.tsv record locked-cache use (`SIM_LC_TRACKED`); during a batch the cache is made inaccessible, and
  any other access faults and runs the batch whole. The list decides speed, never correctness. Each listed unit is
  built twice (tools/fastbuild.py `lc_copies`): llvm-objcopy renames its functions to `fn_X__lct` / `fn_X__plain`
  (calls inside the set stay in their copy) and `fn_X` is a thunk (lc/lc_thunks.s) that jumps to the tracked copy
  only while `sim_lc_from` is set (a batch, the game's thread) and to the plain copy otherwise: CarUpdate, the
  worker's threads, per-machine off, offline and "check"'s whole run. `fastbuild.py lcnames` fails the build on a
  copy that takes a set function's address, defines writable data, or defines other functions than its twin.
  Test keys: `debug.partialRollback` "off" / "check" (each batch run whole and partly, memory compared).
- A machine that an earlier job of the batch wrote into (its records differ at its turn from the batch's start, once a
  job of the batch ran) runs instead of being put back (app_partial.cpp RunChosen, 2026-11-21): the last run's end
  was made from another start. The stop line counts it ("run for an earlier job's write into their records"). Measured
  0 (the lanes' audit finds no such write by the game's code), so it is a guard, not a cost. Test key
  `APP_PARTIAL_RUN_ALSO=<machine>,..`: those machines run in every run again (exact: a machine run from an unchanged
  start does again what it did).
- When it records (app_partial.cpp `PlainAt`, `Decide`; README-rollback.md "When per-machine rollback records"): a
  run again with 11 or more of 30 machines to run runs whole and plain and remembers nothing (the step's kept run,
  an earlier run of the same step at the same moment, stands); a new step is recorded only when the runs again a step
  times what each saves beats the record's price, else it runs as the path off does. From counts, never times. In the
  owner's case (30 humans, ~9 machines change a frame) it records nothing: the path off's cost; nor in a race of
  8 machines or fewer (`PlainAt` 0: every run again whole). Test keys
  `APP_PARTIAL_RECORD=always|never`, `APP_PARTIAL_PLAIN_AT=<machines>`; "check" with the rule's default may check
  nothing (nothing recorded): use `APP_PARTIAL_RECORD=always` for its counts.
- The record's moves (app_partial.cpp `LaneMove`, ppc_mem.c `sim_lc_move`): the matrix library's copy12 and copy9
  (ppc_mtx.c) within the scratch are made by the record, which keeps where each moved word came from. Every machine's
  job pushes mtxA (cache +0x00..+0x2F, the matrix the job before left) onto the matrix stack (in the cache, mtx_sp
  0xE0001A00) and pops it later, never using it otherwise; read as a plain read that was a live-in of every job, so
  each machine that ran failed the next one's check (a 30-seat re-run batch with 9 machines changed ran 16.8, 7.1 of
  them for mtxA alone). A word holding a moved start value is a `Carried` output: a put-back writes it from what its
  start word holds now (ppc_canon_bits where a copy canonicalised it). Any other access of such a word (read, a part
  written, LCStoreBlocks) makes the start value a live-in of its own word, as a read would have. A copy12 whose source
  words are all the job's own and whose destination words are all touched holds no start value: it takes its inline
  three moves first, as before the moves, and calls `sim_lc_move` only otherwise; a word moved from untouched keeps
  `MOVED_FROM` (0x10) above its written nibble so its writes stay inline. Not in the recomp
  (its record is per instruction): a deviation that only widens what a put-back may skip, proved by "check".
- The stop path: the last `app_worker_stop` runs in an atexit handler (app_main.c `atexit(app_core_shutdown)`).
  Anything code at exit reads must be a namespace static. Never a function static or a thread_local: they are gone
  before the handler runs.

## The rollback worker

Deep rollbacks run on a second context while the game goes on.
- Core: port/core/src/rollback_worker.cpp (W, jobs, compare, adopt), rollback_worker_guard.cpp (barred host
  entries), _kept.cpp, _pace.cpp (the "fit" rule), _pair.cpp. Header port/core/include/fzgx/rollback_worker.h.
- Native adapter: app/app_worker.cpp, the recomp's port/moderngekko rollback_worker.cpp on the native host.
  - W is a slot's own arena (`sim_arena_open`), handed to the core by `rollback_worker::SetMemory`.
  - `ppc_mem_bias`, `app_arena` and `sim_on_worker` are `__thread`.
  - Steps: app_step.c `app_step_worker` (finwatch, endtest, `worker_step`, the K loop with `app_worker_hook`).
  - W has its own clock and interrupt word (app_os.c), drops its drawing bytes (gfx), runs CarCalc whole, runs the
    presentation tasks plain (no menu camera).
  - A fault on W, a barred host entry, or the race's end cutting the steps gives the job up; it then runs sync.
- Modes (`debug.rollbackWorker`: "off", "compare", "check", "sync", "on", "async-check"): S1 "compare", "check"
  run on the game's thread; S2 "on" (players' default), "async-check" on a thread per slot, two slots. What "sync"
  does natively: unverified.
- No job starts before the step the race's start countdown is over (rollback_worker.cpp `AfterCountdown`,
  `Session::countdown_over`, from the countdown word `START_COUNTDOWN`): 422 measured, rolling start included.
- What a step run again reaches outside the arena: app/app_audit.c (`APP_RERUN_AUDIT_EVERY=1`). Every such place
  must be W's own or unreachable on W.
- The replay's front edge is a third context of the same kind (app_worker.cpp "The replay's front edge"; core
  scrub_front.cpp): the whole race from its first step, countdown included, on one thread. What it met that W's jobs
  never ran: the countdown's ARAM read (read from the race's ARAM), a model's load from the disc (a worker's own
  directory, buffer and read: app_dvd.c), the rumble task's pad command (nothing on a worker: app_pad.c), a thread
  made (no record read: app_os.c). The same calls on W now do the same.
- The comparisons ("compare", "check", "async-check") leave out the kept words and the dead scratch
  (rollback_worker_kept.h `DeadScratchTable`): locked-cache words every step writes before any step reads them, whose
  value is a local's address on the sim's stack and so differs by the stack depth a step runs at. One today: cache
  +0x24B0, the collision work area's pointer to the record under test (rollback-state.tsv collision-work-area). A word
  goes there only when a watch of every access shows no read before a write in a step; one a step reads is state.
  The differing words are printed as the comparison read them (the cache through Host::Scratch).

## The rivals' smoothing through rollbacks

The image's smooth.py, sites_drawn.py, sites_shadow.py and sites_effects.py, ported (core rivals_smooth.h says how,
rivals.h when), with a rule of its own for the offset: each rival's offset is made by its OWN corrections only. When a
rollback moves a rival's place at the step last drawn (the place drawn from, against that step's end as the re-run or
the worker's adopted run left it), that difference is added; every frame every offset fades by 0.85. An isolated
correction (none for that rival the frame before) is added whole, so the rival is drawn on from where it was (the
image's look, kept by the owner 2026-12-08); one in a run of corrections fades from its own frame (whole, frame after
frame, a sum crossed the snap). A correction over 50 units even faded (a restore) is shown as the race has it, the
offset before kept; the offset snaps to 0 below 0.01 or not a number; only its part along the road is
kept for a machine on the road. The image's own rule (held every rival's offset on any frame that corrected any seat, rebuilt from a
dead-reckoned place) held offsets of 30+ units in a 30-seat race with a rollback nearly every frame; measured and
replaced (agent_docs/rivals-1/DESIGN.md). The local racer and the followed one are never smoothed. The record is the
image's, at layout::SMOOTH in the data window (48 bytes a seat), so its other readers work natively: the hit display's
lunge (hits.cpp), the spectator's places, the pictures between (runahead.cpp) and the race's summary line. Nothing a
step reads is written:
- Keep: every machine's place as each step begins (session.cpp's hook `RivalsKeep`, the worker's hook on its memory,
  copied over at `RivalsAdopted`), a ring of 128 steps on the host.
- Draw: sim_frame.c's walk at list 10 of the frame's LAST step (`sim_rivals_draw`, app_step.c; smooth_hook's place):
  each smoothed rival's drawn translation (+0x158/+0x168/+0x178).
- Shadow and effects follow from the record at their sites (sim_rules_picture.c `sim_rule_rivals_shadow`,
  `sim_rule_rivals_effect`: rows in rule-sites-picture.tsv).
- Restore: app_step.c `step_site_body` puts the race's places back first, before the hook and any step (where the
  drawn place still stands).
- `--rivals-log FILE` (tests): the binary record the offline measure reads.

## Lanes: CarCalc's machine jobs on several cores

A batch whose jobs all run (a first run, a run again the rule runs whole) can run on several threads at once, exactly
(app/app_partial.cpp "Lanes", app/app_lanes.cpp's threads, sim/sim_lanes.h).
- How: every job but the batch's last runs on a lane: a thread over the same arena (`ppc_mem_bias`, `app_arena` the
  game's; `sim_on_worker` 1, so the console's clock and interrupts' word are the thread's own, from the game's at the
  batch), on a stack of its own (the sim's stack's lowest 512 KiB, 64 KiB a lane, `sim_ctx`), with its own record of
  the locked cache over its own copy of the batch's starting scratch (`t_lane`, `sim_lc_rec` per thread). Lane 0 is
  the game's thread. The lanes take the jobs in game order, one at a time.
- The merge (`Merge`): the game's thread takes each job's result in game order as a put-back takes a kept run's: its
  live-ins must hold the values it read (else it and every later job run again), its outputs and moved words go into
  the batch's cache; its records are in place already (a job writes only its own machine's records: the audit below).
- Serial points (sim_lanes.h): where the game's code writes what another job reads outside its own records, a job on a
  lane stops before the write (`sim_rule_lane_serial`, its context left), and it and every job after it run again on
  the game's thread in their turn, from their records' starts (put back first). The places: sim/rule-sites-lanes.tsv
  (the effects and their generator, a sound's command, a course object's hit in fn_1_163BC, the hand-over and its heap,
  fn_1_8D894), the rumble's lookup (sim_rules_rumble.c), the sound queue's counts (sim_rules_mute.c), LCStoreBlocks and
  interrupts on (app_os.c), a copy out of the cache into main memory outside the job's records (ppc_mem.c), and an
  access of the arena's own cache the record missed (a fault, the context moved to `LaneFaulted`). The batch's last
  job (racer 0's: the stand-in's work of the frame) always runs on the game's thread.
- Our own code, lane-aware: the seat routine's uniform pass (sim_seat.c) takes only its own machine on a lane (each
  machine's records change only in its own job, and the last job's pass, on the game's thread, takes every machine as
  it ended: the serial result); the seat setting's word (sim_rules_seat.c) is the lane's own between fn_1_331EC's begin
  and end, and its end (0) is written at that job's turn.
- Guards: the per-machine guard's words and the course objects' flags are read before and after the lanes; a change
  (a write a serial point did not stop) is written back and the batch runs on one thread (stop line "guard written on
  a lane"). The lanes' stacks have canaries (a stack past its end: the batch on one thread and lanes off).
- The rumble's cross-machine read (fn_1_866B4, fn_1_864FC through fn_1_F7338): it decides whether fn_1_F73A8 writes
  pad 0's slot (.bss 0x7F02C), a read-modify-write of a word outside the job's records. Nothing of the race reads the
  slot and no checksum covers it (rollback-state.tsv `rumble`), but its bytes are memory: a serial point, not proved
  harmless. A step run again is muted (fn_1_F7338 returns before the lookup), so it stops only first runs.
  Per-machine rollback's put-back (its read side unguarded): put-backs happen only in runs again, where the read never
  runs (muted), and a kept first run's read decided only the slot's write, never its own records or cache: a put-back
  gives back exactly what a muted run again would leave (the slot, which no step reads, is not written either way).
- The rule (`LanesFor`, `APP_LANES_MODE` auto, constraint 2 of the brief): lanes only when the frame needs them. At
  each batch, the frame's work if it went on on one core: its work so far (from its pace's end, `app_frame_for_lanes`
  in app_main.c), the steps it still runs (a run again's: from this step to the newest and the new one; a new step's:
  itself) times a step's time on one core here, and its work after its last batch (the drawing and the host's turn
  before the next pace). Lanes when that passes the frame's budget: its period less a margin (`APP_LANES_MARGIN_US`,
  2500; `APP_LANES_BUDGET_US` a fixed budget). The period is the game's frame, 59.94 a second whatever the screen: High
  refresh's pictures between are Aurora's, and what their requests cost the game's thread is in the measured work
  after the last batch. Then as many lanes as the PC has idle threads (`IdleThreads`: Windows' GetSystemTimes over the
  last quarter second, our helpers' own work counted as idle), at most `APP_LANES`: with the PC 84-89% busy, lanes
  took a third to a half of the frames for +10-44% CPU and no gain. Every time is measured on this PC: a step's (from
  one batch to the next in the run of steps after a rollback; on one core and on lanes apart), the work after (from the
  frame's own work, an average of 16). It decides speed only (lanes end with the serial run's memory), so a time may
  decide it. Offline (a step a frame) and online without a deep rollback the batch stays on one core; a frame that
  falls behind takes lanes for the steps it has left. Re-runs that put back stay serial. (The October-style test "a
  whole batch on lanes beats one plain" is gone: the batches it compared were of other kinds and from other frames,
  and it left lanes off in most frames that needed them.)
- Threads (app_lanes.cpp `lanes::Run`): helpers made at their first use, asleep on a condition variable between batches
  (no spin, no poll); the game's thread works as lane 0, then waits on the last helper.
- Test keys: `APP_LANES_MODE` off | auto | on | check (off the default; measured below), `APP_LANES=<2..8>`
  (default 8, at most the hardware threads less one). "check": each such batch run on lanes, then serially from the
  same memory, compared word by word (main memory, scratch, data window, the tree's host data); the serial run goes on.
  Stop lines `fzgx: lanes:` (counts, the frames that used lanes, the rule's measures, times, helpers' wake and work),
  `fzgx: lanes: jobs stopped at a serial point, by place`, `fzgx: lanes check:` and the process's CPU time (so far,
  and since the race's first batch a frame).
- Proved 2026-11-21 (Emperor's Trial cm7, 30 seats, 9 late 150 ms, worker off): lanes check on 4 lanes, every 8th
  batch, 706 batches 0 words differing on Linux, and 0 differing lines on Windows to step ~3500; the recording played
  with lanes on 2, 4, 8 (Linux) and 4, 8 (Windows): 5240 of 5240 steps, 0 differed; partialRollback "check" with
  lane-made records (record always): no differing batch in 826 rollbacks. Serial stops: 24 in 43,880 batches (rumble
  12, a course object's hit 12). Again with the rule of now (Windows, 8 lanes, every 8th batch checked): cm7 late 5485
  batches and Loop Cross cm2 late 5000, 0 words differing; cm2 with forced rollbacks (every 4th) 667, 0;
  partialRollback "check" with lanes on 8: 0 differing; the forced-hold gate with lanes on 4 (Linux): PASS; the exact
  gate (Windows, the default): PASS.
- Measured 2026-11-21 (Windows, the owner's PC: 8 cores / 16 threads; Emperor's Trial cm7 played back unpaced;
  concurrent pairs, so both runs of a pair see the same load, recorded as the PC's busy % and the games running;
  ~/projects/lanes/b3/evidence; "a frame" = race frames from step 430, ~4800; CPU = the process's, every thread, since
  the race's first batch). Owner's case (9 seats 150 ms late, worker off), frame work median / p99 ms, frames over
  16.7 ms, CPU ms a frame:

  | Pair (PC busy) | off | auto | fixed |
  |---|---|---|---|
  | 57% | 11.9 / 16.4, 41, 10.5 | 11.8 / 15.5, 20, 10.9 | |
  | 61% | 11.6 / 15.5, 30, 10.3 | 11.5 / 14.9, 12, 10.6 | |
  | 74% | 12.5 / 21.4, 280, 10.9 | 12.4 / 21.5, 309, 12.5 | |
  | 55%, 59% | 11.6 / 16.0, 32, 9.9; 12.0 / 16.2, 35, 10.6 | | 4: 11.8 / 15.4, 15, 14.9; 12.4 / 15.4, 26, 16.7 |
  | 63%, 70% | | 12.2 / 16.6, 44, 11.6; 12.7 / 18.2, 206, 12.8 | 8: 11.6 / 15.5, 24, 17.5; 11.8 / 17.3, 65, 18.1 |

  Light case (the same recording played straight, a step a frame): off 2.70 / 5.4-6.3 ms, 0 over, 3.2-3.3 ms CPU;
  auto the same to 0.01 ms, lanes woken in 0 frames (1-6 frames of 5058 in 2 of 9 runs on a busy PC). The rollback
  worker on (the player's default) takes the deep rollbacks: off 6.0 / 13.6 ms, 12 over; auto 6.1 / 13.7, 13 over,
  the same CPU (65% busy); 8 lanes gained nothing at 90% busy (108 against 129 over). With the PC 84-89% busy lanes
  gained nothing in any mode tried and cost CPU (hence `IdleThreads`). A hold (`APP_LANES_HOLD=30`: lanes kept for
  30 frames after one needed them) cost +20% CPU for no clear gain. Linux under WSL (earlier, single runs): lanes
  lose (median step off 497 us, 2 lanes 868, 4 752, 8 933: helpers take 150-900 us to wake there and a job costs ~2.5
  times its serial time); no real Linux PC was reachable. So the default stays off everywhere: auto costs nothing
  where it is not needed and halves the frames over the budget only with the worker off on a half-busy PC.
- The audit that found the serial points (app/app_lanes.cpp "The audit"): build `FASTBUILD_SIM_DEFS=-DSIM_MEM_AUDIT
  FASTBUILD_OUT=<its own folder> build-fast.sh linux`, run with `APP_LANE_AUDIT=1 APP_PARTIAL_RECORD=always
  APP_PARTIAL_PLAIN_AT=31`; the stop prints `fzgx: lanes audit:` lines (pairs of places that would see another order on
  lanes, game's thread only). 2026-11-21 (online, 20 computer racers on Multiplex, 9 seats late, 3,495 batch runs;
  forced r4-c43, 770): no job of the game's code writes into another machine's records; the seat routine and the seat
  setting's word (ours) and the rare writes listed above were the rest.

## SIM_INST: two races on one thread

- sim/sim_inst.h: a race is an arena plus the host statics its run touches. Those statics are thread-local, in one TLS
  section (`SIM_INST` in host files; `SIM_HOST_OBJ`, which the generator writes at every declaration of the tree's host
  objects, memrule.py `host_object_mark`): each thread has its own copy (~/projects/inst-threads/DESIGN.md piece A).
  The game thread switching its races copies ITS copy out and in (`sim_inst_save` / `sim_inst_load`, sim_arena.c; used
  by app/app_races.c), with the tree's plain `SIM_INST_UNIT` sections (now only their markers). An extern declaration
  of a member says `__thread` too (the link refuses a mismatch). The range in a thread's block: Linux the section
  `pinstt` moved by a marker alone in `pinsttm`; Windows the markers of `.tls$PINST_A` and `_Z` (sorted before the C
  runtime's `.tls$ZZZ`).
- Each race runs on its own sim stack as a coroutine (`sim_ctx_make`, `sim_ctx_switch`; x86-64 asm in sim_arena.c).
- Rule for a new host static the step touches: per race -> `SIM_INST`; per thread (worker) -> `__thread`; if both
  apply, think. A plain static read or written by the step is shared by both races and by W's threads.
- The section's size and the sim stack are outside the undo log's model (review 2/4); the size is unverified here.

## Exactness: what "equal" means

- The state checksum: core checksum.cpp `StateChecksum`. FNV-1a over each machine's block (0x620 bytes) and progress
  record (0x1FC bytes), less the words in `BLOCK_SKIP` / `PROGRESS_SKIP` (made from port/facts/machine-state.csv:
  pointers and drawing-only words), then a game mode's block whole and each machine's mode max energy.
- sim_frame.c `image_checksum` is the image's own: machines and progress only, into the image's checksum ring.
- Traces (`--trace OUT`, the core's `debug.trace`): step, kind (F/M/L), checksum, race clock. `OUT.states`: the
  machines' blocks and progress records after each step (`debug.traceStates`). With `--original-game` no step of
  ours runs: the line and the row are written once a GAME frame at its end instead (kind G, the program's frame
  number for the step; app_step.c `app_step_trace_original_frame`), so a lockstep pad walk gives two files that must be
  byte-equal whatever draws them (Classic's race unchanged by the renderer: sha256 of both, GONE vs RUN).
- Playback compares each step's checksum with the recording's (core playback.cpp: "N of M steps compared with the
  recording, K differed").
- A race never depends on the seat it is seen from (the local seat, the racer watched, the camera). The test's switch
  `FZGX_TEST_REPLAY_SEAT=N` (core files_replay.cpp) plays a recording as seen from player seat N: the header's seat
  (the stand-in slot the cameras and the HUD follow) and the session's own seat. The trace and states must be those
  of the recording played as it was made. The exactness gate holds it (`seat` cases of exact-gate.tsv).
- What a step reads comes from the race or the match, never from the launch's Options, which a playback does not
  have. Being a practice is `boot::Match::practice` (files.h): ReadPractice sets it, a playback takes the header's
  `practice`. mode.cpp `Run` reads it to keep a practice's one player in a mode without CPUs (GonePlayers); it read
  Options::practice until 2026-11-16, and every practice recorded with such a mode then retired seat 0 in playback.
- A playback reads the header's match as the match start read it. One default is the recording's age: a seat naming
  no machine setting is 50, and 100 only in a recording from before the host's rules (no "rules" in its set-up AND a
  version below 7: files_replay.cpp MatchOfHeader). Until 2026-11-17 the missing "rules" alone said so, and a practice
  from a launch file without them (written by hand; the game's own pages always write them) played its CPU seats at
  100 after racing them at 50: every step differed from the settings' own (183, or a rolling start's 2 or 3).
- The exactness gate's `practice` case holds both: a practice with a mode and CPU seats recorded, its recording
  played by the same program, the two traces and states byte-equal (exact-gate.sh).
- Not compared by any of these: the generators (only through what they move), mines, course objects, the race block,
  heaps, HUD, sound, the presentation. "0 differed" means the set above only.
- Floats: `-ffp-contract=off`; fused sites only where retail fused them (portable/tables/fma.tsv, `verify_fma.py`
  against MWCC). The game's own libm and `qsort` are compiled from the game; only stdio/memory/string go to the host
  libc (simset.py `HOST_LIBC`). The sized memory and string calls (memcpy, memset, memmove, memcmp, memchr, strncpy,
  strncat, strncmp) pass the unit's 32-bit word where the host reads a 64-bit size_t, and a 32-bit argument's upper
  half is undefined in both native conventions: every tree unit calls them through memory_rule.c's `portable_*`
  functions, which take the word and hand it on zero-extended (portable.h `PORTABLE_LIBC_SIZED`, names.py; a unit the
  locked cache tracks keeps sim_mem.h's `sim_lc_memset`/`sim_lc_memcpy`, also 32-bit). Without it the compiler left a
  host pointer's high half there: Classic's REPLAY list (memcard.c fn_1_B22AC's strncpy, 21 became 0x100000015)
  filled 4 GiB and stopped on a write past the arena (0.7.1 to 0.7.34; test bugs/test_classic_replay_card.py).
- How a change is proven (owner rule): equal results on the same inputs. References are the recordings (replays
  carry a checksum a step) and, for traces, earlier runs of the same file. The recomp is retiring: shared-engine
  changes are judged for native only. Inputs are chosen by code coverage, never by sweeping replays or modes.

## The facts tables (port/facts)

- game.tsv: every address, offset, mask and limit the core, the image, the server and the launcher share. Columns
  and how to add a row: port/facts/TABLE.md. Never type a number the table has.
- generate.py writes generated/facts.h (`fzgx::layout`, `game`, `limits`, `wire`, `file`), generated/facts.py and
  the protocol's GameFacts.g.cs. `generate.py --check` fails when one is stale.
- layout-today.tsv: keeps the order and comments of the old core `layout.h` so `fzgx::layout` opens the same.
- machine-state.csv: the map of a machine's state; the checksum's skip masks come from it. tests/places.tsv ties
  the `machine` group's rows to it.
- rollback-state.tsv: the rollback state list (above). Nothing is generated from it; tests hold the code to it.
- The sim reads the facts through sim/gen_facts.py -> `sim_facts.h` (build folder, never committed), plus every
  number of port/image/routines/memmap.py as `SIM_IMG_<NAME>`.

## The generator and the site rows

- portable.py `generate --decomp --split --out --clang [--stubs]` writes the tree; gate.sh generates twice,
  compiles both targets, classifies the diff and runs the tests. Output is never edited and never committed.
- simset.py: which functions are generated, walked from seeds through dtk's asm on every run. Closures: step,
  frame, setup, ghost, uncertain, app, and the presentation (`PRES_SEEDS`), plus the Options and title modules.
- memrule.py: the memory rule as edits over clang's AST (mem-decl, mem-global, mem-load, mem-store, ...).
- sites.py + site-overrides.tsv: one row per site where the decomp's C is right for the Gekko and wrong elsewhere.
  Columns: decomp commit, file, occurrence, find, replace, why (the asm evidence). A row whose text is gone, or a
  table made on another commit, stops the run. Rows are applied before every other pass.
- recovery-known.tsv lists each clang RecoveryExpr whose text is known right; a new one stops the generator.
- unlocated-known.tsv lists each access the memory rule could not locate (left as written, so host order), with
  why that is right; a new one stops the generator (since 2026-11-18: fn_1_438AC's `((struct {...} *)p)->x *= s`
  went unnoticed in memory-problems.tsv and squashed every character's bones flat in x).
- uninit-known.tsv lists each read of a local before it is set (clang's three uninitialized warnings, run in the AST
  pass; the tree itself compiles with -w) in the race's closures, with its verdict read off the asm; a new one stops
  the generator; every hit is in tables/uninit.tsv. Since 2026-12-09 (wreck-2: fn_1_24A4C's `contact`, the restore's
  +90, held only because clang folded the unset read to 1 on both targets). Two rows are `open` (drawing only; owner's call).
- A global with no place whose initialiser holds addresses (a harness's table of string pointers) stops the generator:
  place it in global-places.tsv. Left extern it linked to a data stub, and on Windows the stubs' low addresses
  (0x10000) are never reserved, so a read gave the process's own memory (fix-2: Classic's ATTACH EMBLEM, 0.7.53).
- Rule sites: sim/rule-sites.tsv and rule-sites-<group>.tsv put each race-changing rule of the recomp's image
  (port/image/sites_*.py, port/image/routines/*.py) as C at the same place of the game's code; the C they call is
  sim/sim_rules_*.c, written instruction by instruction from the image's routine. sim/gen_tree.sh appends them to
  a copy of site-overrides.tsv; app/gen_tree.sh adds gfx/gfx-sites.tsv and app/app-sites.tsv after.
- sim/image-sites.tsv: the inventory of the image's 415 sites (89 race, 313 presentation, 9 setup, 2 frame,
  2 glue) and where each lives natively ("-" for 10 since 2026-12-07: pin, linked, tags, starter_arq, which have no
  native place by design, and smooth_hook, shadow_follow and the four effect_draw rows, being ported on
  native/rivals-1). Hand-kept, and held by sim/check_race_sites.py: every row whose native place names a site table
  (rule-sites*.tsv, app-sites.tsv, gfx-sites.tsv), race or not, must have a row of it on its function.
- Asm-only functions are faithful translations of the asm: ppc/, sim_axfx.c, sim_imgdec.c, sim_fastcast.c, and
  gfx/gfx_asm.c.

## The exact float helpers (ppc/ppc_ops.h)

The Gekko's float arithmetic as the reference defines it (the recompiled game following Dolphin's Jit64 with NI set);
its header comment is the full rule. Plain C arithmetic is the reference under the sim's float mode (MXCSR 0x9FC0:
flush-to-zero, denormals-are-zero). Two operations need more, and each has two forms that give the same bits:
- The plain forms (`PPC_PLAIN_FORMS` 1: x86-64 with FMA under NI, the default there): `ppc_fmadds` / `ppc_fmsubs` are
  the single-precision fused instruction written out (vfmadd213ss / vfmsub213ss, frA the destination: the reference's
  form, so a NaN's bits are the reference's too), `ppc_canon` (psq_l, psq_st, float arguments and results) is one
  subtraction of zero. No test, no branch, no move to an integer register.
- The tested forms (`PPC_PLAIN_FORMS` 0: AArch64, where a fused result that rounds up to FLT_MIN is flushed; x86 only
  in a measuring build's second copies): the integer canon, and the fused builtin with a
  test that sends a zero or tiny result to the reference sequence (`ppc_fmadds_slow`). The test fired on 23% of the
  fused operations of a race and never changed a bit on x86.
- The plain forms are the reference ONLY under the sim's float mode (in the host's default mode a denormal passes
  `ppc_canon` unchanged). Every thread that runs the game's code is in that mode from its start: the game's thread
  (app_main.c `ppc_fpenv_enter` around `game_main`), the rollback worker's and the replay's front edge's (app_worker.cpp
  `_mm_setcsr`), the lanes' (app_partial.cpp), the races' runners (app_races.c), simrun and gfxrun (`ppc_fpenv_enter`).
  The core's mode engine leaves the mode for its own arithmetic (mode.cpp `FloatControl`) and calls no helper. A fault
  handler that redirects a thread returns through the saved context, which restores the mode. Code that may run in
  another mode uses `ppc_canon_bits` (the integer form): the per-machine rollback's put-back. A new thread that runs the game's code must take the game's thread's MXCSR first.
- The check: a build with `FASTBUILD_SIM_DEFS=-DPPC_MODE_CHECK` reads the mode at every plain form's call; its exit
  line `app: float mode check|N calls|N OUTSIDE the sim's mode` must say 0 outside (2026-11-21, Linux: Emperor's Trial cm7 late with the rollback worker on and 8 lanes on,
  1,628,540,758 calls, 0 outside).
- Proven once (2026-11, a test harness in ppc/test, removed 2026-12-07 by native/mpl-2 because it held rules derived
  from GPL code and built against GXRuntime; the results stand, the runs cannot be repeated from the tree): canon on
  every one of the 2^32 singles; the four fused operations on every triple of 390 special singles and on built sweeps
  (products and sums at the FLT_MIN edge, exact ties, overflow, NaNs of any payload), a NaN's bits included; the
  packed instructions lane by lane, with both the Linux and the Windows compiler; both forms held to the old
  recompiled game's bodies for ppc_ops, the matrix library, ppc_rel, ppc_rt, ppc_stcoli and gfx_asm.c's skinning
  routines. What checks these forms now: the float vectors (`ppc_fmadds_slow`, `ppc_fmadds_d`, `ppc_fmsubs_d`, below),
  a `-DPPC_MODE_CHECK` build (above), `APP_MTX=check` and the exact gate.
- The processor's own results (`ppc/gekko_fp.h`, one copy for the program: the sim through ppc_ops.h and ppc_fp.c, the
  mode interpreters' GameSqrt in port/core and fzmode): the estimates `gekko_frsqrte` / `gekko_fres` (a 32-word table
  each, `gekko_fp_table.h`, written by `gekko_fp_table.py` from the recorded outputs `vectors/frsqrte_index.tsv` and
  `fres_index.tsv`: never edit the table by hand), the multiplier's 25 bits `gekko_round25` (its rule in the header) and
  the once-rounded single fused multiply-add `gekko_fma_single_d` (the host's double FMA; only a result on a midpoint
  between singles takes the exact integer path). The check: `port/native/ppc/vectors/check.sh [FULL-SET-FOLDER]`
  (every row of every vectors file, CI's "float vectors"; `--hash` runs GameSqrt over all 2^32 singles; CI's job
  `arm64-vectors` runs both on an arm64 runner, L-ARM.1), and port/core's
  `TestTheGamesSquareRootIsTheProcessors`. A change there must keep every row; the exact gate is the race's proof.
- NaN results of `ppc_fmadds_d` / `ppc_fmsubs_d` on hosts other than x86 (`ppc_fp.c` `PPC_NAN_BY_RULE`): AArch64's
  fused instruction picks and signs NaNs differently from x86 (the addend's NaN first, a negated NaN addend in
  fnmsub, a positive default NaN; 748 rows of fmadds_d.tsv on the arm64 runner), so there a NaN result is written
  out by the reference's rule: the first NaN of frA, the rounded frC, frB (its own sign), made quiet; else the
  negative default NaN. x86's machine code is unchanged (the rule is compiled out); check.sh also builds the rule on
  x86 and holds it to the same rows. The single forms (`ppc_fmadds_tested`) are not covered on AArch64 yet (L-ARM.3).
  Cost (clean-float-1, 2026-12-06, one core, gcc -O2 x86-64-v3, quiet: no): gekko_frsqrte 0.8 ns a call over an empty
  loop (5.2 ns more than a multiply-add when each call waits for the one before), gekko_fres 1.4 ns (4.7 ns),
  gekko_round25 and the fused single's common path 0.0 to 0.1 ns. The demo race of the exact gate against the release
  line's program (APP_FRAME_TIMES, two runs each, alternated, hidden, no renderer, quiet: no): the step's median 340 us
  against 345 us, the sim tasks' 347 us against 354 us, inside the runs' own spread (two runs of one program: 12% apart).
- Also proven there and not used yet (no game measurement): fctiwz / fctiw / the floor as Jit64's minsd and one
  conversion, slw / srw / sraw as 64-bit shifts, round25 in a vector register. Not exact, never to be used: the double
  fused operation with one narrowing (it differs wherever Jit64's tie correction applies).
- Measured 2026-11-21, in one process (the measuring build below: each step on the plain or on the tested forms by a
  coin; the owner's case, Emperor's Trial cm7, 30 seats, 9 late 150 ms, worker off, per-machine off; 1-3 other games
  on the PC): a step on the plain forms against the tested ones, median: Linux -6.7% and -5.9% a first run, -6.6% and
  -6.5% a run again (two runs); Windows -7.5% and -7.1%. The coin switches the 35 tracked units only (collision, the
  matrix library, the car units of the machines' task: 53,661 instructions and 4,433 conditional jumps with the
  tested forms, 49,479 and 3,748 with the plain ones); every other unit runs the plain forms on both sides, so the
  whole gain is at least this. Every playback said 5240 of 5240 steps, 0 differed, each step on either side.
- A measuring build with second copies (tools/fastbuild.py `FASTBUILD_LC_AB="<flags>"`, never the players'): each unit
  of sim/lc-tracked.tsv is built a second time with those flags in place of the record's, and the thunks pick the
  second copies while `sim_ab_side` is set. `APP_COPIES=ab` runs each step on one side by a coin and says `app: copies
  ab|first run|...` and `|run again|...` (the first copies against the second, median, mean, trimmed mean, fastest
  tenth); `APP_COPIES=second` runs the second copies only. With `debug.partialRollback "off"` only (the second copies
  record nothing). `FASTBUILD_LC_AB=-DPPC_PLAIN_FORMS=0` is the tested forms against the plain ones. The same
  FASTBUILD_OUT serves; build again without the switch for the players' program.

## The matrix library's fast paths

ppc/ppc_mtx.c is the game's own math (main.dol 0x8006D044..0x8006E5B4), about a quarter of a step. Its header comment
"the fast paths" is the full rule; in short:
- Each entry that writes mtxA or transforms by it has `X_old` (the code as it was) and, on x86-64 with AVX2 and FMA in
  the plain copy, `X_fast`: the same operations in the same order on a matrix row or column in SSE lanes, 16 bytes a
  load and a store. The tracked copy (per-machine rollback's record, lanes), AArch64 and the lanes' audit are
  `X_old` only.
- A fast path stores only what `X_old` would: a fused lane that `ppc_fmadds` would hand to its slow sequence is made by
  that sequence in place (the transforms and translates) or sends the call to `X_old`; every computed lane must be a
  zero or a normal number (so `ppc_canon` changes nothing and no NaN or infinity took part), else nothing is stored
  and `X_old` runs. A NaN's bits are therefore always `X_old`'s.
- Every writer of mtxA stores whole rows (a word of a row it does not write is written again as it was). A writer
  that stored single words would stall the next row load: convert writers together. Left on word stores, too rare to
  matter (under 2 calls a step): the 3x3 setters 0x8006D7B0 / D95C / D998, the general inverse 0x8006DD7C, the 3x3
  copies out of mtxA 0x8006DC34 / DD48.
- Test key `APP_MTX=check` (app_step.c; ppc_mtx_check.h `ppc_mtx_mode` 1): every such call runs both ways from the
  same memory and all they wrote is compared; the exit lines `app: mtx check|GROUP|calls|fast path stored|sent to the
  old code|DIFFERING` must say 0 DIFFERING. A build with `-DAPP_MTX_AB` on app_step.c (a measuring build, never the
  players') adds `APP_MTX=ab` (each step on the old code or the fast paths by a coin, `app: mtx ab` lines) and `old`.
- Tests: `APP_MTX=check` (above) on recorded races, and the exact gate. Until 2026-12-07 a harness in ppc/test also
  held both ways to the old recompiled game's bodies and the fast paths to the old code on random and edge inputs
  under both float modes; it was removed with the GPL-derived code (native/mpl-2).
- The matrix vectors (L-ARM.3, `port/native/ppc/vectors/mtx/check.sh`, CI on x86-64 and arm64): every entry of
  ppc_mtx.h, 20,000 calls each on chosen inputs (normal singles of moderate exponent, zeros, denormals, infinities,
  quiet and signalling NaNs, every angle), everything it can change hashed (result, the locked cache's block, the
  buffers, the matrix stack) into `mtx.tsv`, recorded from the x86-64-v3 fast paths. Held to it: x86-64-v3 in modes
  0, 1 (0 DIFFERING) and 2, NaN bits included; x86-64 with `-DPPC_TINY_GUARD=1` (the tested forms) and AArch64 (old
  code, tested forms, the host's FMA and FPCR) with every NaN counted as one value. The stand-in tables are exact
  values, not the game's (the code is tested, not the data). Result 2026-12-13: every entry equal on all of them; on
  the tested forms 32 entries (x86) and 36 (AArch64 under qemu; the arm64 runner's count is in CI's log) differ only
  in a NaN's sign or payload: the default NaN's sign and which NaN operand survives are the host's (ppc_ops.h
  "NaNs"). So two hosts give the same bits as long as no NaN is made; that a race never makes one is the exact gate's
  to show on arm64 (L-ARM.6, Known open).

## x86-only spots (L-ARM.2)

Every place that only builds or only behaves on x86-64, and what an ARM (AArch64: Linux arm64, Android) build does
instead. The C/C++ list is made by `python3 -I port/native/tools/x86_sites.py` (every spot, guarded or not: x86
intrinsics and their headers, the time stamp counter, CPUID/XGETBV, MXCSR, x86 register names in a fault handler); CI's
`x86-sites` step (`--gate`) fails on an unguarded spot that `port/native/tools/x86-sites-known.tsv` does not list, and on
a listed one that is gone. A spot is guarded when it sits in a branch taken only on x86 (`__x86_64__`, `_M_X64`,
`__SSE*__`, `__AVX*__`, `__FMA__`, `PPC_HOST_X86`, `MTX_FAST`, `AURORA_RING_SSE`, or the `#else` of their negation).
Third-party code (`third_party/`, `render/backends`) keeps its own guards.

Guarded (an ARM build compiles the twin):

| Where (grep) | x86 | ARM twin |
|---|---|---|
| ppc/ppc_mtx.c:16 `MTX_FAST` | the matrix library's AVX2/FMA fast paths | `X_old`, the plain C every copy has; bit-equal by the matrix vectors (L-ARM.3) |
| ppc/ppc_ops.h:63 `PPC_HOST_X86` | the fused forms on x86's FMA under MXCSR FTZ/DAZ | the tested forms (`PPC_TINY_GUARD`, `PPC_PLAIN_FORMS` 0) |
| ppc/ppc_fp.c:88 `PPC_HOST_X86` | the sim's float mode in MXCSR (0x9FC0) | FPCR (FZ, round to nearest); `PPC_NAN_BY_RULE` writes a fused NaN by the x86 rule (L-ARM.1) |
| sim/sim_mem.h:50 `__x86_64__` | `SIM_BIAS` read by `movq %fs:` | `ldr` from the thread slot |
| sim/sim_arena.c:324 `__x86_64__` | `sim_ctx_switch` (two races on one thread) | AArch64's own (x19-x30, d8-d15; L-ARM.5, sim/tests/ctx_check.sh) |
| sim/sim_step.h:102, sim_frame.c:97, sim_rules_geom.c:708, gfx/gfx_fzr.c:490 | `rdtsc` (measuring) | CNTVCT_EL0 or 0 |
| sim/sim_os_posix.c:18,267 | the fault handler's x86 registers | AArch64's `uc_mcontext` |
| app/app_partial.cpp:488, gfx/gfx_dev.c:1244 | the fault's pc and stack | no pc in the log line |
| app/app_input_expr.c:221, app_kdiag.cpp:110, app_main.c:505 | x86-only measurements | none |
| port/core/src/mode.cpp:37 | the mode interpreter's MXCSR (IEEE, 0x1F80) | the host's default mode (IEEE) |
| render/.../gfx/upload_read.hpp:9 | streaming loads from write-combined memory | `memcpy` |
| render/.../vk/ring.cpp:13 `AURORA_RING_SSE` | ImGui's rsqrt estimate (a picture, not a race) | `1/sqrt` (a rim's normal may differ by an ulp) |
| render/.../gx/redraw.cpp:51 | `rdtsc` (measuring) | none |

Unguarded (each a row of x86-sites-known.tsv with its twin; `open` rows were L-ARM.5's work, all done there, `win` rows sit in
Windows-only code, Windows being x86-64 only, `macro` rows are MTX_PATH arguments dropped when `MTX_FAST` is 0): the
float mode of the rollback worker, the lanes and the view runners (`_mm_getcsr` / `_mm_setcsr` in app_worker.cpp,
app_partial.cpp, app_races.c: race-relevant, the twin is FPCR), spin-wait `pause` (app_races.c, app_music.c), the fault
handlers' `REG_RIP` / `REG_RSP` (app_worker.cpp, app_partial.cpp, app_audit.c), `rdtsc` (gfx_dev.c, simrun.c,
hotbench, threadcpu, the renderer's stagecpu.cpp), entry_cpu.c's XGETBV (the CPU floor: L-ARM.4).

Build lines (not C; `grep -rnE 'x86-64-v3|--target=x86_64' port --include=*.sh --include=*.py`): tools/fastbuild.py
(the program's build: `-march=x86-64-v3`, `--target=x86_64-unknown-linux-gnu` / `x86_64-pc-windows-msvc`),
app/build.sh, gfx/build.sh, disc/build.sh, net/build-net.sh, mods/tests/run.sh, tools/win-toolchain.sh,
hotbench/build.sh, fzmode/tests/gate.sh. sim/build.sh already builds `aarch64` objects; portable/check.py compiles
every unit for both. The arm64 and android-arm64 targets are L-ARM.5.

## The rolling start on the racing lines

A mode's `rolling_start` with no `start_gap` runs up to the line on the course's four CPU lines (the old runner's
feat/rolling-line, 2026-11-13, ported in rollstart-1). Core mode.cpp `RollsOnLines`, `RollLinesBegin`, `RollLines`:
at the race start each seat's line is chosen by grid order (1st on line 1, 2nd on line 2, ..., 5th on line 1 again,
`ROLL_GIVEN`; `ROLL_OWN` keeps the seat's own line for GO), and each seat gets one run-up spot (`ROLL_SPOTS`: distance
back from its grid spot, v/216 x the steps left to GO, and across, the line's sample); the record flag `ROLL_PLACE`
asks the mode point (sim_rules_mode.c `roll_place`) to put the machine there once. The placing is built from the
game's own pieces, not its "put racer" fn_1_85F90 (rollstart-2): at-distance and course frame; the line's point on
the record of the driver's own branch (fn_1_207DC, as fn_1_C3A0C builds the CPU lines); a ray through that point,
ROLL_REACH either side, then slabs twice as deep each time out to 1000 m, so the nearest surface is the line's road
(fn_1_892FC's ray kept the lowest deck: Serial Gaps, and missed the line on banks: Meteor Stream; Surface Slide's right
half runs 20 m under the course's surface); the corners' normal as fn_1_892FC but in the point's own road frame (fn_1_207DC's mtxA, the surface's on a
pipe's wall: Long Pipe; turned and its normal kept on the road's side for a record drawn from its other side, as
fn_1_203E4 gives the frame: Cylinder Knot); the start set-up fn_1_23500 called with its
prototype (fn_1_85F90 calls it unprototyped, so natively it reads speed 0 at 1000 km/h exactly: the Trident hop, and
garbage otherwise: the NaN guard); the spot's checkpoint the one the machine's position is in (fn_1_21644: at a seam
the distance's ends a hair short, the seeding's checkpoint list P+0x9C is empty and the machine drops for two steps:
Intersection, Spiral, Sonic Oval); last, the restore drop's settle (fn_1_2BF8C: the body points' last points 1 m over
the machine, one fn_1_25A14), so the first step's corner queries have their history (without it the game takes the
corners for off the road where decks or branches meet and the machine falls through). Through
the countdown the CPU block's hold of the grid column (0x08000000) is cleared and "no rival" (0x4) held until GO.
Whether a race rolls this way is one word of the race block, `RACE_ROLLING_LINES` (+116): practice sets it; a match
takes it from its set-up's `rollingLines` (the coordinator writes it only when every racer's hello said
`rollingLines`, so a race with a game that lacks the start rolls as before); a replay takes it from its header's
`rollingLines` (absent: the old start). FZGX_TEST_NO_ROLLING_LINES=1 makes a game act as one without the start (its
hello says nothing, the word stays 0): the exact gate's old references and the mixed-version tests.
FZGX_TEST_ROLL_NO_RUNUP=1 (test only, a survey's comparison) makes the word 2: the same start placed at the grid
spots, with no run-up. Both are latched at the start (app/entry_cpu.c) and reach the core through the host
(Host::RollingLines, Host::RollingLinesWithoutRunUp).

## A mode's end and the machines after it

When a mode ends the race (`end_race`, `clock_limit`: core mode.cpp `After` -> `EndClause`, the block's end word 2) no
mode run fills the seats' records again (`Run` returns at its top), so what the records say at the end step holds for
every step after it. A player seat's controls come from its pad in the stand-in (sim_seat.c `player_inputs`) unless the
machine has finished (flag 0x10000, the game's own finish hands it to its CPU driver) or its mode record has HAND. From
rule set 3 (api 0.7.60, mode.cpp `END_HANDS_TO_CPU_SINCE`) the end writes HAND (and the block's HANDED bit) for every
seat neither finished nor out, so every machine still racing drives on under the CPU behind the results, as after a
finish, from the step after the end, on every game and in the replay; older packages keep their pads (their replays
play as raced). A `hand_to_cpu` issued in the run that ends the race changes nothing by itself (the records take the
mask at the next run). The driver reads it as `race.seats_now` (speeds, finished, handed). Proof:
port/native/driver/tests/bugs/test_end_hands_to_cpu.py; core test `TestTheEndHandsRacingSeatsToTheCpu`.

A seat the mode disqualified (`seat.disqualified`, rule set 3; mode.h `DISQUALIFIED`, a bit a seat in the engine page)
gets from the end clause the game's own DISQUALIFIED row: its results record's state (+0xE for the race's slot) 0xFE,
the byte the game writes itself for a machine that went out (fn_1_2E928) and the times list draws as DISQUALIFIED in
place of a time (fn_1_144F40 copies it, fn_1_148950 draws it). No time and no `seat.result_time` are written for it, its
row comes after every other (END_ORDER, held by `HoldOrder`, which gives such a seat no place back), and nothing else
reads the bit: before the end the race is the same, and at the end the seat is handed to the CPU as any seat still
racing (it is not out). Fast lap disqualifies every racer with no lap at the clock. The driver reads the rows as
`race.lap_times.row` and `.order`. Proof: core test `TestTheMachineDisqualifiedAtTheEnd`; driver tests
`test_create_page_modes.py` (`test_practice_fast_lap_*`).

## Files in port/native/sim

| File | What |
|---|---|
| sim_mem.h | the memory rule: `sim_ld*`/`sim_st*`, `SIM_G`, `SIM_REL`, `SIM_P`/`SIM_A`, `ppc_mem_bias` |
| sim_arena.h/.c | the window, its parts, the snapshot route, main.rel's sections, the sim stack, SIM_INST copy, `sim_ctx_switch` |
| sim_step.h/.c | `sim_init`, `sim_step`, `sim_step_with`/`_here`, the function table's lookups (`sim_fn_host`: a hash of the retail address, built and checked against the binary search at every table build: a step -6.8%, ET late, Linux pair) |
| sim_frame.c | the frame routine for one step, the task walk and policy, checksum, untracked list, `view_pass` |
| sim_inst.h | `SIM_INST`, two races, `sim_ctx` |
| sim_image.h/.c | what the image's routines read and write; routines entered through a pointer |
| sim_trail.h | a boost trail colour held to the trails' one level (`sim_trail_locked`): the picture's sites, the Garage and the settings |
| sim_state.h/.c | MachineState and StateChecksum over an arena (the comparison's) |
| sim_seat.c | the image's seat routines (standin*, outtest, raceend) in C |
| sim_rules_*.c | the rule sites' C: core (CPU, generator, seed), mode (combat, wrecks), mines (mines, grid, gap popup, effects clear), follow, hud (HUD moves), modehud, ghost (a seat drawn as Time Attack's ghost: its task, pilot, shadow, voice), results, picture, ident (Aurora draw identities), mute, othersound, preload, rumble, playersound (the local racer's player-only sounds: seatport.py's sound half), seat |
| rule-sites*.tsv | the rule rows (format of site-overrides.tsv) |
| image-sites.tsv | inventory of the image's sites |
| lc-tracked.tsv | units built twice, plain and with `SIM_LC_TRACKED` (per-machine rollback's record; fastbuild `lc_copies`) |
| sim_sdk.c | step reaches outside the sim with a plain native meaning; the rest are loud stubs |
| sim_axfx.c, sim_imgdec.c, sim_fastcast.c | asm-only SDK parts in C (reverb, JPEG decoder, fast casts) |
| sim_os.h, sim_os_posix.c, sim_os_win.c | the OS layer: window, files, fault reporter, stack bounds |
| sim_demo.h/.c | the menu's demo race: words and check |
| sim_fntab.h, mklink.py | retail address <-> native function table; the link's generated parts |
| gen_facts.py, gen_courses.py | sim_facts.h; the demo's course list from the protocol |
| build.sh, gen_tree.sh | the library (x86-64-v3, AArch64 objects; OBJCACHE, SIM_COVERAGE); the tree with rule rows |

## Known open
- NaN bits across hosts (L-ARM.3): the matrix vectors are equal on x86-64 and AArch64 for every number, but a NaN's
  sign and payload are the host's (default NaN negative on x86, positive on AArch64; the surviving operand). A race
  that made a NaN and wrote it to memory would checksum differently on the two; none is known to (ppc_ops.h), and
  L-ARM.6's exact gate on arm64 is the proof still to run.

- Windows: the data stubs' range (mkapp.py, 0x10000 + 0x100 a stub) is already mapped when the program starts, so
  `sim: the data stubs' addresses could not be reserved` is said in every run and a read of a stub does not fault
  (verified 2026-12-09, fix-2). Every remaining data stub is a function's retail address only stored, never read
  (checked against the generated text at d81aab3f0); a stub read would take the process's own memory.

From the 2026-11-16 reviews (review 2/4 and the merged plan:
/tmp/scratch/fable-review-1116.md).
- sim_rules_mode.c:284 `static int contact_call` is a plain static: not `SIM_INST`, not `__thread`. W's threads step
  while the game thread steps, so a rare combat-cap desync is possible. Still present. The whole class (SIM_INST is
  shared with W too; SIM_STR_AT's host-pointer caches; the view bits) is handed to the sim-area agent:
  /tmp/scratch/exacthaz-threads.md,
  branch native/exacthaz-threads.
- The drawing writes step-read state (rollback-state.tsv into-step and open rows) and nothing enforces the boundary.
  The only fence is course 41 (facts `DRAWING_FEEDS_STEP`, since exacthaz one declared property). Custom tracks and the
  unseen replay start are at risk. Proposal: machine-checked step read/write set.
- The task set in a step is inferred from `extra` and the mute word (sim_frame.c:438-444). Flag-0 tasks run only in
  a frame's last step. The task table is closed: an unseen task stops the program (story, Time Trial risk).
- The checksum set is narrow (above). Coverage was 4014 of 18734 branch directions (as of 11-13). port/check.sh and
  CI run nothing of port/native (CI runs on main only, and not while the repo is private). Proof tools live in
  scratchpads.
- The frame routine exists four times: port/image/routines, sim_race_step, app_step.c `extra_steps_run`,
  `app_step_worker`.
- image-sites.tsv (415 rows) is hand-kept; check_race_sites.py holds every row that names a site table (since
  2026-12-07), not the rows that name a C file or "-".
- Done (proto-2, 2026-12-05): fn_1_85F90 ("put racer at course distance", car.c) called the start set-up fn_1_23500
  through `extern void fn_1_23500();`, so natively the speed arrived as a double and the callee read the low half: 0
  for every integer speed. The generator's class `prototype` (portable/calltypes.py) now makes every such call
  through the definition's types, and stops on a new one it cannot settle. What it changed: Story's chapters 4, 5 and
  6 (their machines placed at speed now start moving, as on the console), a Garage-built machine drawn faded, and the
  original game's select screens. Not start_gap's grid spread (sim_rules_mines.c): its speed is the standing grid's
  constant zero (fn_1_8616C, `lfs f1` of 0.0), which arrived as 0 before and after, so a start_gap race is the same
  race (the note here said otherwise; research/unprototyped-calls.md). That holds while no online mode sets the rule
  word's 0x100 (the game's own 1000 km/h grid, fn_1_35BC4 -> fn_1_86194): with it, a 0.7 build before the repair and
  one after would place the grid differently. A mode's `rolling_start` sets its speed in the core (mode.cpp), not
  through the grid.
- Done (exacthaz): `EXTRA_STEPS` is read as `layout::EXTRA_STEPS_AT` everywhere; the worker's countdown bar is read
  from the race (422 on a rolling start too: 362 is GO, the countdown word reaches 0 at step 421).
- 37 bare `sim_img_control(N)` offsets in port/native C (the review counted 53 with another pattern).
- practice_session.cpp, the run path ("the race goes on from step"): when `Reach` comes back at another step than the
  one asked for (a key below, or a log that no longer reaches it after a unit would not unpack), it only Warns and goes
  on from the step asked for. The shown moment (`ShowMoment`) runs forward from the key; the run path does not.
- Per-machine rollback's price (README-rollback.md "Per-machine rollback measured", "The tracked units built
  twice", "When per-machine rollback records"): the record makes a first run's machines' task 2.5 times its plain
  cost (Emperor's Trial, 30 machines: ~470 against ~190 us). The rule records only where it pays, so per-machine is
  now never measurably dearer than off (owner's case ET / LC late: +0.1% / -0.4%, plain playback +0.2%) and keeps
  its gain where few machines change (2 seats late: -12.5%). What is left: the owner's case gets nothing from it;
  a cheaper record (the tracked copies' tests, Remember's gathers) would move the crossover (11 of 30) up.
- The worker's steps run the machines' task whole (as the recomp's W); an adoption forgets the game's kept runs of
  its steps (<1% of re-runs then run whole: hold gate 13 and 16 of ~1700). Jobs with a block copy out of the cache run
  whole (Loop Cross: 1.16 jobs a re-run batch, ~3% of a step; 1 copy a race elsewhere).
- Lanes (above) are off by default: on a real Linux PC they are unmeasured (only WSL, where they lose), and on Windows
  auto gains only with the rollback worker off. Their cost per batch on lanes (records, merge, waking cold helpers)
  about equals what the parallel jobs save on a quiet PC; a cheaper lane batch would move that.
- The tree and the core build with `-w` (sim/build.sh); no warning class for uninitialised locals.
- A main-thread thread_local read at exit (core Mode()'s two strings) is a known hazard (README-rollback.md).

## How to test and prove

House rules first: locks, hidden and muted runs, at most ~3 minutes, own folders (handbook/README.md).
- A replay natively: the core's playback line "N of M steps compared with the recording, K differed".
- A trace to compare: `piconet-native ... --trace OUT` (app_main.c), then tools/simcompare.py REF OUT: the first
  differing step, seat, block offset, field name and whether the checksum covers it.
- Forced rollbacks: launch key `debug.forceRollback {"every": 1, "depths": [1,2,3,5,8,13,20,7,4,16]}`; the result
  must equal the same run without (final steps and states).
- Per-machine and worker checks: `debug.partialRollback "check"`, `debug.rollbackWorker "check"` / "async-check".
- Re-run reach: `APP_RERUN_AUDIT_EVERY=1` (app_audit.c).
- The game's one-shot sounds (voices, banners' words, hits): with the image logs on (launch keys `debug.dump.step` and `.prefix`, a
  step the race never reaches, e.g. 900000), every sound start command (0xA9xxxxxx) of the game's thread is a log line
  `sim: sound ID at step N[ (run again)][, dropped]` (sim_rules_mute.c `sound_said`): N is the step running, or after
  a frame's steps the next one (the drawing's). A moment said twice, or late against its playback, shows there;
  seam-online.sh `LAG=MS JITTER=MS LAPS=N HITS=1` races one game on a local server with the game's own test lag.
  A menu race with them: write it out with `APP_RACE_LAUNCH_OUT`, add the `debug.dump` keys, race it with `--config`
  (driver/tests/bugs/test_mode_banner_said.py: a mode's `stock_banner`, said by sim_rules_modehud.c `mode_banners`).
- The sim alone: tools/simrun from a recomp dump (`--body native`, `--rollback N`, `--watch`, `--break` to prove the
  tool), tools/ramdiff.py. Corpus and use: port/native/tools/README.md.
- Choosing inputs: a coverage build (sim/build.sh `SIM_COVERAGE=1`), tools/covered.py with `--base` for what a
  candidate race adds.
- The matrix library: `APP_MTX=check` on recorded races (above).
- The float helpers: the float vectors (`port/native/ppc/vectors/check.sh`) and a `-DPPC_MODE_CHECK` build's exit
  line (above).
- The generator: portable/gate.sh (twice, both targets, diff classes, tests); tools/jtcheck.py for switch tables.
- Facts: `port/facts/generate.py --check`; port/facts/check.sh.
- Core tests: port/core/tests/run.sh (needs the protocol checkout). test_pace* fail under PC load either way.
- A change to rollback, schedule or undo also passes the forced-hold gate (pair14): `port/native/app/tools/hold-gate.sh
  BUILD` (a Linux build; a local server's 30-seat race with the relay clock at 0.96, lag 160 / jitter 15, the worker on,
  ~6 min). Passing: both games held more than 30 frames, the worker adopted jobs, no fault or desync line, both
  recordings play back 0 differed and the traces agree. Last passed 2026-11-17 on native/dev 2bda3fdc.
