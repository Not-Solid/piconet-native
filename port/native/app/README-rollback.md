Start from handbook/sim.md; this file is the dated history.

# Rollback in the native program (branch native/rollback)

The recomp's rollback ported to the native program: the core's undo log (`Rollback`, port/core/src/rollback.h), the
frame routine's extra steps (K > 0), the host's packer, restores told to the renderer, the rollback worker, practice
with rewind. One rollback library (`Rollback` over the undo log); nothing here saves or restores memory by itself.

## Inventory (2026-11-14, native/dev 75ef21c7)

What the core already does by itself, once the native program calls it where the image calls the host:

| Piece | Core files | Drives it | Native today |
|---|---|---|---|
| undo log, restore, re-simulate | rollback.cpp/h, undo_log.cpp, undo_moments.cpp, undo_pack.cpp, undo_guard.cpp, page_guard.cpp | frame.cpp NormalStep: BeginRollbackFrame (SaveStep), CheckPredictions (RestoreTo), RunSteps (`Rollback::Resimulate`: K into control +8) | linked (app_core.cpp), reached through NetSync; K > 0 stops the program (app_step.c) |
| catch-up, hold | schedule.cpp CatchUpOrHold | the same K; a hold RestoreTo(step, step - 1) | as above |
| forced rollbacks, late rows (tests) | session.cpp, frame.cpp `Forcing`, debug.forceRollback / lateSteps | a playback's race phase goes the rollback path | as above |
| scrubber | scrub*.cpp, timeline*.cpp | Host::Pack/Unpack (its log's units), ReplayKeys/ReplayScrub/ReplayBar | no Pack/Unpack, no bar |
| practice with rewind | practice.cpp, practice_session.cpp | launch file `practice`, the pad block (.bss 0x998), Rollback::Rebase and keys, Resimulate | the session is never called for a match (app_step.c core_session: playbacks only) |
| rollback worker | rollback_worker*.cpp | the HOST's second CPU context (adapter rollback_worker.cpp: Begin, TakeBase, Hook, ModePoint, OffLimits) | app_worker.cpp (2026-11-16, below): a second arena per slot, the memory base per thread |
| per-machine rollback | partial_log.cpp | the adapter's lanes_partial*.cpp (the machines' task on lanes) | none (re-simulations run whole) |
| run ahead with steps ahead | runahead.cpp Next | the image's guest calls | refused at the start (AFTER/REDRAW only) |

The image's frame routine with K > 0 (port/image/routines/frame_entry.py `call1` .. `extra_end`): netsync, finwatch,
endtest, stepclock, filters, replay (filter 1 and .data 0x3599C cleared when K > 0), manager, genlog, checksum,
net_step; then while K: endtest_extra and `extra_cut`, the delayed-free pass fn_1_4928, the race clock (phase 0x29 on,
not a stood step), on the last one filters and +460, netsync, finwatch, stepclock, manager, genlog, checksum,
net_step, +16 += 1, K -= 1; +12 (re-simulating) 1 through the loop, 0 after.

## Plan

1. **K > 0** in app_step.c: the loop above around sim_frame_site(1) (stage 2's step already takes `extra`), with
   sim_img_endtest for endtest/endtest_extra and `extra_cut`, fn_1_4928 before each extra step, control +8/+12/+16.
2. **Restores told**: every write of the undo log into the live memory (Restore, Apply, Exchange, Adopt, Rebase,
   TakeKey, TakeOver, Discard) reaches Host::Written, block-coalesced in the core, so gfx_mem_written (and native/exact's
   app_os_mapping_written: the machine table's view at 0x23800000) sees it. Small edits in undo_log.cpp,
   undo_moments.cpp.
3. **Pack/Unpack**: zstd level 1 with the step before as raw prefix, as the adapter's replay_host.cpp, from Dolphin's
   Externals/zstd on disk (built like liblzma).
4. **Worker**: natively it needs a second arena and the generated code's memory base per thread (one global
   `ppc_mem_bias` today) plus W's allowlist around the presentation tasks. Until that exists the core is told the
   host has no second context: rollbacks run sync, said in the start's line.
5. **Practice**: the core's session for a `practice` launch file (no relay), so practice.cpp/practice_session.cpp run
   as in the recomp, through the same launch-file words.
6. **Proof** (differential only): a playback with forced rollbacks (debug.forceRollback, depths 1 to 20) equal to the
   same playback without, natively; and equal to the recomp's trace and states on the same replay; stock playbacks
   unchanged; wincheck and GFX_TEX_WRITES=2 through restores.

## Log
- **K > 0 (app_step.c `extra_steps`)**: frame_entry.py's loop around sim_frame_site. Checked on m14 (1198 steps)
  with `debug.forceRollback {"every": 1, "depths": [1,2,3,5,8,13,20,7,4,16]}` (820 rollbacks, depth 1 to 20, 6478
  steps run again): the native trace (F/M/L lines, every run) equals the recomp's run of the same file with
  `partialRollback "off"` line for line and machine state for state (7677 of 7677); its final steps equal the plain
  native run's and the recording's (0 of 1198 differed); the core's re-simulation audit 0.
- **Restores told** (core undo_log.h `Told` at every write into live main memory; ArenaHost::Written gathers a core
  call's writes into runs). **Packer**: the adapter's zstd code (level 1, raw prefix), zstd from Dolphin's Externals
  (tools/fastbuild.py ZSTD_DIR). m14 with the scrubber natively: 27 units packed 4.86x, 834 front steps, 0 differed.
- **Worker**: until 2026-11-16 the core was told the native host has no second context (SetNoContext); now
  app_worker.cpp runs the core's W on its own threads (below), and the start's line says the mode.
- **Practice**: the core's session runs a `practice` launch file (app_core_session). port/configs/practice.json
  natively (FZGX_PAD = its pad script): saves, a pause and scrub, a branch, a load and a second save as the core
  logs them; the run's recording, played back by the recomp: 2561 of 2561 steps equal. The race's end then faults in
  fn_1_5B30C (effects, under fn_1_58994) at the results, with or without a rewind: the results fault nativeexact
  owns, not the rollback.
- **Windows** (wincheck, menu-dev's Aurora, GFX_TEX_WRITES=2): m14 forced (820 rollbacks, depth 1-20) PASS, its core
  trace and states equal the recomp's (7676 runs), Aurora's check mode 0 wrong over 1010615 checks; restores add
  ~14k told ranges over the plain run's 21k. Plain m14 the same, equal to the recomp.

## Proof (2026-11-14): what is covered, and how

Differential only: the same launch file natively and in the recomp (0.6.5 parts v065b, `D:\FZero\rollback-rc`), the
core's `debug.trace` + `traceStates` (every step run, re-runs included: kind F/M/L, checksum, race clock, the
machines' blocks and progress records). Tools in scratchpad `rollback/tools/` (nrun.sh, rc.sh, rcl.sh, seqcmp.py,
tcmp.py). Forcing: `debug.forceRollback {"every": 1, "depths": [1,2,3,5,8,13,20,7,4,16]}` (every frame; 20 is the
most the key takes); the recomp's reference with `partialRollback "off"` (native re-simulations run whole).

| Input | What it reaches | Native forced = recomp forced (sequence) | Native forced = native plain (final) |
|---|---|---|---|
| m14 (1198 steps, a stat pack) | restore depth 1-20, 820 rollbacks, 6478 re-runs; the machine table's view | 7677 of 7677 lines and states (Linux), 7676 (Windows) | 1199 of 1199, states too |
| m96 (4870 steps, a game mode) | the mode's rules in re-runs (ModeCall per step), 4492 rollbacks, 35474 re-runs | 40345 of 40345 lines (checksum, clock); states differ only at machine 0 +0x485..0x487 (the pointer words, outside the checksum), already in the plain run: not rollback | 4871 of 4871, states too |
| r4 (664 steps, mines) | 4 mines off and 2 back inside rolled-back windows, 286 rollbacks | (native plain differs from the recording from step 471: nativeexact's) | 665 of 665, states too |
| m14 scrubber | Pack/Unpack (zstd), the scrubber's two moments and keys | 0 of 834 front steps differ from the recording | |
| practice.json | Rebase, keys, save/load, branch, the pause's scrub | its recording played back by the recomp: 2561 of 2561 | |
| m14 forced, Windows, GFX_TEX_WRITES=2 | restores told to Aurora | Aurora's check mode: 0 wrong of 1010615 | wincheck PASS |

A control build with the restores not told (Told a no-op) gives the same 0 wrong on m14 forced (20923 ranges told
against 35632): m14's restores put back no memory a texture is drawn from, so this check shows the restores reach
Aurora and break nothing, not that a missed one would be caught here.

Core tests (port/core/tests/run.sh, on a copy with the protocol and a launcher checkout beside it): this branch 3-4
failures in test_pace.cpp 742 and test_pace_delay.cpp 94/117 (the paced-race margins), and once test_runahead.cpp
248/258; the native/dev base 75ef21c7 gives 0 and then 4 (test_pace 742, test_pace_delay 94, 117 twice) on a second
run: the pace checks fail under the PC's load either way. test_runahead's two came once, not on the rerun.

Not covered, and why:
- **pair14 / forced holds** (CatchUpOrHold's held frame, RestoreTo(step, step - 1)): only a relay session holds; a
  playback's schedule never does, so no playback proof here reaches it. Native since native online: the forced-hold
  race, `tools/hold-gate.sh BUILD` (below, "Proof of the worker"), run by any change to rollback, schedule or undo.
- **A restore across a course switch**: no core session spans two courses (the undo log starts with a race and stops
  at its end); the menu's demo, which switches courses, has no session.
- **Wrecks**: none of the replays that play natively breaks a machine; m283 (30 seats) faults natively at its end
  (the results fault).
- **Per-machine rollback**: native since 2026-11-16 (below). **The worker** ("on"/"async-check"): native since 2026-11-16 (below).
- **Run ahead with a step ahead** (AURORA_RUNAHEAD_AFTER=0): the core's Next hands the host the image's guest pcs to
  call (the step wrapper, the draw code); the shipped design is AFTER/REDRAW, which needs no step ahead, so it stays
  refused at the start as before.

## The worker natively: what it needs, the thread-local base measured

The core's worker runs a job's steps on a second CPU context over a private memory W (rollback_worker.cpp), with
the adapter supplying the context (Begin, TakeBase, Hook, ModePoint, OffLimits, the allowlist). Natively that is a
second arena (24 MiB + the locked cache + the window) and the game's code reading memory through a per-thread base:
the generated tree, sim/ and gfx read one global `ppc_mem_bias`.
- Measured (worktree `~/projects/native-rollback/tls`, `_Thread_local ppc_mem_bias` everywhere): Linux, m14's
  scrubber front step 0.13-0.17 ms against 0.14-0.16 ms (two pairs back to back): no difference above the noise
  (local-exec TLS is one segment-relative load). Windows: the build links but faults at boot (a null read in
  fn_1_12860 at main.rel's prolog), cause not found; Windows' TLS (the TEB's slot array) costs more than Linux's.
  (2026-11-16, below: `__thread` at every declaration boots and runs on Windows; ~3% a step on both systems.)
- Also needed: W's allowlist around the presentation tasks the race phase flags into every step (cameras, effects,
  burners, the HUD's countdown): natively they are the game's own code writing the drawing's state (gfx), which W
  must not reach.

## Per-machine rollback natively (branch native/rbworker, 2026-11-16)

app_partial.cpp is port/moderngekko lanes_partial*.cpp on the native host, the same rules (Choose: rows, previous
rows, the machine's start blocks; PutBack: the job's locked-cache live-ins checked, its outputs and blocks put back;
RunChosen with the guard words; Remember, KEEP 32, keyed by Rollback::Moments; "check" mode; the stats line). On by
default (no key or `"partialRollback"` without a mode), `"off"` turns it off, as in the recomp.
- **The call**: sim_frame.c's walk hands the machines' task (CarCalc, fn_1_83858) to `sim_machines_task`
  (app_partial_task), which collects the walk's run of machine nodes as the batch's jobs and calls the generated
  task once per machine (`mgr+8` set to the job's node, as the adapter's runner). Later calls of the walk in that
  batch return at once. Only in a race of the core's session (app_core_session), never in a background race.
- **Not ported, and why**: registers, cycles, CR, FPSCR and the return slot (a C function returns; the rounding state is
  the program's own, fixed); HandOff (no CPU core to hand an instruction to); "writes" mode.
- **The locked cache's record**: natively the cache is plain memory (bias + 0xE0000000), so the record is made by the
  accessors. The units in `sim/lc-tracked.tsv` are compiled with `SIM_LC_TRACKED`: their sim_ld*/sim_st* and their
  whole struct copies (the memory rule spells a struct's place copied from or into memory `SIM_LCR(place)` /
  `SIM_LCW(place)`: the place itself in every other unit) test the address and, in a batch, go to the lane's buffer
  through LaneAt (a nibble a word read before written, with its value; a nibble written). During a batch the arena's
  cache is made inaccessible (mprotect / VirtualProtect; a SIGSEGV handler / vectored handler): any other access
  faults, the lane is given back and the batch's jobs from there on run whole in every later run. So the list only
  decides how often put-backs happen, never whether a result is right. The list was found by `lcloop.sh` (scratchpad
  rbw): run m14 and m283 forced, map the fault pcs to units, add them, again, until no fault is left (one libc
  memcpy fault a race remains: the game's own copy out of the cache, which runs whole).
- **Cost**: the tracked units (mostly stcoli, the collision code) pay an address test at every access in every step:
  m14 without rollbacks, the step's median 117-142 us untracked against 172-235 us tracked (two pairs back to back, a
  busy PC). A batch's record: m283 forced (7 machines), 365 us a first run, 87 us a run again (1 machine run, 6 put
  back), the step's mean 259 us off against 280 us on.
- **Proof**: m14 forced (every frame, depths 1-20; 6478 re-runs, each re-running 1 of 4 machines): native with
  per-machine rollback on = the recomp's forced run (rollback-rc m14-forced-whole), 7677 of 7677 lines and states,
  Linux; Windows 7676 of 7676 (its last step untraced, as before). m283 forced (19607 runs): on = off, every line.
  "check" (each re-run batch run whole and partly from the same memory, RAM, cache, window and the tree's host data
  compared): m14 steps 1-1198 (two runs, 6486 batches checked) 0 differing; m283 steps 1-500, 1015 checked, 0
  differing.
- **Older replays** (forced every 2 frames, depths 1-20, per-machine on): m24, m27, m102, f2-v010, practice-24a01485
  and r4-c43 all steps compared with the recording, 0 differed; m35 and m16 (cut by --frames at step 8399 and 7799)
  equal to per-machine off line for line (45263 and 42569 lines).
- **Online, 30 seats** (scratchpad rbw/netrun30.sh: a local server, two Linux natives + 28 bots --ai, testLagMs 60 and
  jitterMs 20 on both natives, 2 laps; both natives and the bots on this one busy PC, so read the times as relative):

  | Race | Steps both, differ | Desync lines | Rollbacks A / B (depth mean, most) | A re-run step | Worst rollback frame A / B (restore + re-runs) | Frame work p50 / p99 A |
  |---|---|---|---|---|---|---|
  | n30-off (per-machine off) | 6753, 0 | 0 | 275 (11.6, 24) / 225 (5.4, 13) | 1.0 ms (B 1.4) | 38.8 / 41.4 ms | 4.72 / 45.1 ms |
  | n30-on (on, the default) | 6926, 0 | 0 | 111 (6.4, 9) / 146 (7.4, 11) | 0.72 ms (B 0.73) | 7.6 / 9.9 ms | 3.41 / 21.0 ms |

  The two races' rollbacks differ (the network's timing), so the fair figure is a re-run step's cost: about 30-50%
  less with per-machine rollback at 30 seats. A step's first run costs more (its record: a batch of 30 machines
  ~0.8 ms against the task's plain run), which every step pays.
- **The check's own lesson**: the generated code's locals are on the host's stack (sim/README.md), and a job leaves a
  local's address in the cache (m283 +0x24B0), so the whole and the partial run of "check" go through the same host
  calls (RunChosen), or that word differs by the frames' sizes.

## Per-machine rollback measured, and the matrix stack's moves (branch native/partial-native, 2026-11-21)

**How measured.** Times across processes on the shared PC swung 30-40% (other agents' games), so the main numbers
are from inside one process: `debug.partialRollback "check"` runs each re-run batch three times from the same memory
and times them (whole as with the path off, whole with the record as a first run, partly as a run again). The
owner's case is a 30-seat recording (a hold-gate race's, course 1) played with `lateSteps` 9 (150 ms), `lateSeats`
9 of 29 and `lateNoise` 20: 9 machines' predictions change in each frame, as ~30% of 30 human seats' inputs do (the
human recordings change 0.17-0.45 a seat a step: m283, m35). Tools: scratchpad `pn/` (prun.sh, late.sh, rb.py, ft.py).

**Found.** In that case a re-run batch ran 16.8 of 30 machines, 7.1 of them for a failed locked-cache check, every one
of them on mtxA (cache +0x00..+0x2F): each job pushes the matrix the job before left onto the matrix stack (in the
cache, mtx_sp 0xE0001A00) and pops it later, and the record took the push's read as a live-in. Each machine that ran
made the next one run. The batch run partly cost 398 us against 308 us whole with the path off (1.29 times): per-machine
rollback made a re-run step dearer than off, and a first run paid the record (501 us, 1.63 times).

**Changed.** copy12 / copy9 within the scratch go through the record's move (sim/README: app_partial.cpp `LaneMove`,
handbook sim.md). Failed checks 7.1 -> 0 a batch, machines run 16.8 -> 10.5-11.2.

| Case (check's in-process times, us) | whole, no record | whole, record | partly | machines run / of |
|---|---|---|---|---|
| course 1, 30 seats, 9 late (before the moves) | 308 | 501 | 398 | 19.7 / 30 |
| the same, with the moves | 285-387 | 501-689 | 259-347 | 11.2 / 30 |
| the same, with copy12's inline moves first (e9f2cd4f) | 240-243 | 387-396 | 198-199 | 11.2 / 30 |
| r4-c43, 30 machines, forced (rows the same) | 244 | 440 | 94 | 1.0 / 30 |
| Loop Cross practice, 30, forced | 266 | 550 | 93 | 2.2 / 30 |
| m102, 5 machines, forced | 68 | 129 | 72 | 1.0 / 5 |

(The last three rows were measured before e9f2cd4f.) The moves' own cost on a first run, alternating with and
without in one process, was +59 us a 30-machine batch (463 against 405 us); e9f2cd4f then took the record's move out
of the copies that hold no start value (a profile of first runs had LaneMove at 17.5% of the batch), which brought
the first run back under the moves' cost and the re-run batch 258 -> 199 us. So in the owner's case a frame (one
first run, ~9 steps run again) now saves 9 x ~43 us on the re-runs and pays ~150 us more on its first run than with
the path off: CarCalc's part of the frame 2430 -> ~2180 us, about 10% (the re-run batch alone 18%), short of the
recomp's "at least 40%" because 11 of 30 machines still run (9 changed, ~2 whose live-ins they wrote) and a first
run pays the record (1.6 times). sim_lc_move declining such copies too (b-prof3) gained nothing (240 / 396 / 198)
and was not kept. Per-machine rollback pays
where few machines change a step (bots, AI seats, holds and catch-ups: the hold race re-ran 2.5 of 30) and costs in a
small race (5 machines: the batch's fixed part, ~60 us, is more than the machines it skips).

**Exactness.** "check", 0 differing: course 1 late case 1770 (and ~8250 in a run cut at the 178 s cap, none printed),
r4-c43 forced 2244, m102 forced 6879, m283 forced ~6480 (cut at the cap at step ~1200, none printed), Loop Cross
practice forced 7908; the course 1 late case again on the merged build, Linux and Windows: 1770 each, 0 differing.
Every playback 0 differed. The forced-hold gate passed (held 128 and 135 frames, 59 and 39 jobs adopted; failed
checks 0 where native/dev's hold race had 879 in 1762 re-runs, machines a re-run batch 2.5 -> 1.9), and exact-gate.sh
passed (7 races byte-equal).

**The other gaps, measured.**
- The worker's steps run the task whole, as the recomp's W did (port/moderngekko rollback_worker.cpp: "the machines'
  task runs whole on W"): a port of the recomp, not a shortcut. W is off the game's thread; at an adoption the game's
  kept runs of W's steps are forgotten (also the recomp's), and a later sync rollback into them runs whole: counted at
  the end ("runs again with no last run"): 16 of 855 re-runs in a 1600-frame late playback.
- Block copies out of the cache (LCStoreBlocks: the fast fill fn_800793D4): 1 a race on courses 1, 14, 36, 43; on
  Loop Cross 2.3 a step, 1.16 jobs a re-run batch run whole for it (~17 us of a ~500 us step).
- The tracked units' address test with the path off: measured in concurrent pairs and removed (next section).

## The tracked units built twice (branch native/step-levers, 2026-11-21)

The step study (~/projects/step-profile/REPORT.md) found the tracked units 3-5 times larger than plain (fn_1_19AE0
15,674 instructions against 3,056) and their tests ~26% of a plain step, paid by CarUpdate too: it calls the tracked
collision casts outside any batch. Now each unit of sim/lc-tracked.tsv is compiled twice (tools/fastbuild.py
`lc_copies`): plain and with SIM_LC_TRACKED. llvm-objcopy renames each copy's functions, definitions and calls alike,
to `fn_X__plain` and `fn_X__lct`; `fn_X` is a thunk (OUT/lc/lc_thunks.s: the thread's `sim_lc_from`, then a jump to
one copy; no frame, every argument register untouched) that every other caller and every function-table row reaches.
`sim_lc_from` is set only between BeginRun and EndRun (or a fault) on the game's thread, so the tracked copies run
only in a recorded batch; with it NULL the tracked code's every test falls through to the plain access, so the two
copies compute the same and the copy chosen is speed only. ppc_mtx.c's three table pointers are the plain build's
(`#if !defined(SIM_LC_TRACKED)`); the generator's read-only pool tables in a tracked copy are renamed with it.
`fastbuild.py lcnames` fails the build when a tracked copy defines writable data, when the two copies define different
functions, or (Linux) when a copy takes a set function's address instead of calling it (the table knows only `fn_X`).

Measured (Linux, concurrent pairs, 1-3 other games; task timers, `SIM_TASK_TIMERS`; ET = Emperor's Trial cm7, LC =
Loop Cross cm2, 30 seats; "late" = 9 seats 9 steps late, lateNoise 20; us a step):

| Case | Base (ca23148d) | Two copies | |
|---|---|---|---|
| ET late, worker off: first step's walk / a re-run's | 778.6 / 534.6 | 721.9 / 463.0 | -7.3% / -13.4% |
| ... CarUpdate first / re-run | 237.5 / 265.8 | 182.2 / 202.3 | -23% / -24% |
| ... CarCalc first / re-run (the record, and the thunks) | 460.1 / 201.7 | 470.9 / 203.2 | +2.4% / +0.7% |
| ... a frame: first + 9 re-runs | 5.59 ms | 4.89 ms | -12.5% |
| LC late, worker off: first / re-run walk | 613.6 / 490.8 | 568.2 / 421.9 | -7.4% / -14.0% |
| ... a frame | 5.03 ms | 4.37 ms | -13.2% |
| ET plain, per-machine off (offline's path) | 598.7 | 448.5 | -25.1% |
| Worker's mean step, late ET / LC, worker on | 1.15 / 1.31 ms | 1.01 / 1.11 ms | -12% / -15% |

The record behaves the same (ET late: 43918 batches, 350295 machines run, 27 failed checks in both). With the two
copies, per-machine off is less work than on in the owner's case (ET late, same build: a frame 4.45 ms off against
4.80 on): a re-run's CarCalc is 204 us whole and plain against 198 us for 11 machines tracked plus the bookkeeping.
The worker line's step (rollback_worker.cpp, S2 line) is now the mean of the worker's measured steps; it gave slot
0's smoothed latest, which a pace retry sets to the game's. End to end with the worker on, the fit rule kept more
rollbacks on the game's thread with the cheaper steps, so frames are not like for like (ET: work median 3.29 -> 3.41
ms with 484 -> 1382 frames re-run on the game's thread; LC: 3.09 -> 2.95 ms, p99 10.9 -> 9.1 ms).

"check"'s three timings are no longer like for like: its whole run without the record now runs the plain copies,
which leaves the tracked code cold for the next two (course 1 late case: 227 / 557 / 315 us against 240 / 387 / 198
before); the pairs above are the measure.

Proof (build 8acf87ff): "check", 0 differing: course 1 late case 1770 checked (Linux and Windows, the same counts as
before: 19783 machines run, 0 failed checks), r4-c43 forced 2244, Loop Cross 30-seat practice forced 3719 (1800
frames), m102 forced 3719 (1800 frames); "async-check" (forced, rule "always"): m102 375 and r4-c43 15 adoptions
compared, memory differs in 0; late case with the worker on: ET 5240 of 5240 steps, 0 differed; the forced-hold gate
PASS (held 129 and 126 frames, 48 and 50 jobs adopted, 6810 / 6811 steps 0 differed, traces equal); exact-gate.sh on
Windows PASS (7 races byte-equal).

## When per-machine rollback records (branch native/step-levers, 2026-11-21)

Lever 1b, lighter bookkeeping (app_partial.cpp): a job put back keeps its kept record (PutBack marks it; Remember
copies records only for the jobs that ran), and Remember compares a put-back machine's end with memory (`Same`) and
gathers it only when a later job wrote it. Tried and dropped: Choose comparing each start in place, span by span,
gathering only those that differ: slower than a gather and one long compare (a first run's choose 15.0 against 7.9
us, a run again's 14.2 against 11.8; ET late, the record always, a concurrent pair). What is left of 1b is small:
remember ~1 us a step less (457 against 499 ms a race), the step equal to 1a's (559.7 against 560.7 us, ET late, the
record always). The bookkeeping is ~20 us a step, not the study's 74-88: the time is in the record and the first
run, which the rule below takes on. Same choices as before: the late case's "check" (record always, never whole)
gives 1a's counts exactly.

Phases (`APP_PARTIAL_PHASES=1`: us a batch by phase, and batches by the machines they ran; ET late, 30 seats, worker
off, 18fbc3c8, unloaded): a run again with 9 machines run costs choose 8.2, begin 3.0, the task 133.2, put-backs 14.1,
end 6.5, remember 7.7 (~187 us); the same batch whole and plain ~204 us; a first run with the record ~502 us (the
task 434.8, remember 17.9) against ~200 plain. By machines run (loaded, 2-5 games): 9 run 259 us, 10 run 271, 11 run
287, whole and plain 277. So a run again pays from about 10-11 machines to run down, and the first run's record
(+~300 us a step, every step online) pays only while enough runs again follow it that run few machines.

The rule (app_partial.cpp `PlainAt`, `Estimate`, `Decide`, `RunWhole`), from counts only, never times (the same race
makes the same choices on every PC; which run is recorded is speed only, the put-backs check what they read):

- A run again whose machines to run (Choose's choice, plus the kept run's own reruns) reach `PlainAt(J)` (11 of 30:
  costs FIXED 9.5 + TRACKED 2.1 a machine + CHOOSE 1.5 against J, in machines run plain) runs whole and plain
  (`RunWhole`) and remembers nothing: the step's kept run, an earlier run of the same step at the same moment, stands
  for its next run as validly as the last one.
- At each new step `Decide` records it only when the runs again a step (an average) times what each saves against a
  whole plain run beats the record's price (J x 1.1 + 10), a 10% margin either way. The machines a run again will
  run come from the rows (`Estimate`: the machines whose rows changed at this step or an earlier step of the same run
  of steps since its last run, kept in either mode) plus an average of what Choose adds. A step not recorded runs as
  the path off does (the walk's own calls: `passing`); its runs again find no kept run and run the same way.
- Test keys: `APP_PARTIAL_RECORD=always|never`, `APP_PARTIAL_PLAIN_AT=<machines>` (0: always whole, 31: never).
  The stop line "the rule: ..." gives the whole runs, the steps recorded and run plain, the turns and the averages.
  `APP_PARTIAL_RUN_ALSO=<machine>,..` (2026-11-21): those machines run in every run again, which exercises the guard
  against a put-back over an earlier job's write (handbook/sim.md, per-machine rollback).

Measured (Linux, concurrent pairs, games during the run in brackets; b-base = b6cb8d4c, 1a merged with native/dev,
where per-machine records every step; the rule = 1c15c2dd, which b8c1338a changes only where it records; "off" =
`partialRollback` off in the rule's build; "a frame" = the steps' time over the race's frames; ET = Emperor's Trial
cm7, LC = Loop Cross cm2, "late" = 9 seats 9 steps late, lateNoise 20, worker off unless said):

| Case | The rule | Against | |
|---|---|---|---|
| Owner's case, ET late: a step / a frame | 478.9 us / 4.03 ms | b-base 510.4 / 4.30 | -6.2% [3-4] |
| Owner's case, LC late | 402.3 / 3.84 | b-base 446.6 / 4.27 | -9.9% [3-4] |
| ET late, the study's timers (q7-style): first + 9 re-runs | 428.1 + 9 x 458.2 = 4.55 ms | 1a 717.6 + 9 x 461.6 = 4.87 | -6.6% [1-3] |
| LC late, timers | 325.9 + 9 x 390.0 = 3.84 ms | 1a 551.1 + 9 x 416.7 = 4.30 | -10.7% [2-3] |
| ET late, worker on (end to end): work median / p99, frames over 16.7 ms | 4.16 / 12.2 ms, 6 | 1a 4.42 / 12.0, 7 | -5.8% [2-4] |
| LC late, worker on | 6.86 / 11.8 ms, 4 | 1a 7.53 / 13.6, 10 | -8.9% [3-4] |
| ET late, against off in the same build (us a step) | 562.2 | off 561.7 | +0.1% [3-5] |
| LC late, against off | 437.8 | off 439.6 | -0.4% [3-5] |
| ET plain playback (no runs again) | 583.9 | off 583.0 | +0.2% [3-5] |
| ET, 2 seats late (few machines change) | 462.7 | off 528.9 | -12.5% [3-4] |

In the owner's case (30 humans, ~9 machines change a frame) the rule records nothing and the step is the path off's
(the first step 717 -> 428 us; a re-run is the same either way, ~460); with few machines changing (bots, holds, two
late seats) it records and keeps per-machine's gain. With the worker on, the cheaper first step keeps more rollbacks
on the game's thread (ET: 1771 -> 1929 frames with re-runs).

Proof (b8c1338a, Linux and Windows; async-check's first two, m102's check and the hold gate on 1c15c2dd, the same
rule): "check", 0 differing: course 1 late case with the record always and never whole (`APP_PARTIAL_PLAIN_AT=31`)
1770 checked, 19783 machines run, 0 failed checks (1a's counts); the same with whole runs from 11 (the default) 1415
run whole, 355 checked (Windows the same counts); r4-c43 forced (record always, whole from 2) 23 whole, 2221
checked; m102 forced 3719 checked (1800 frames); Loop Cross 30-seat practice forced with the default rule (whole from
2) 444 steps recorded, 461 plain, 3469 checked. The rule's default in the late case records nothing, so its "check"
checks nothing: 6883 of 6883 steps, 0 differed. "async-check" (m102 forced, the worker's rule "always"): the rule
371, record always 375, record always with put-backs (whole from 2) 392 and 376 adoptions compared, memory differs in
0. The forced-hold gate PASS twice: the rule (held 130 / 132 frames, 154 / 144 jobs adopted, 6780 steps 0 differed,
traces equal; per-machine recorded nothing) and `APP_PARTIAL_RECORD=always` (held 123 / 131, adopted 102 / 86, 1264
/ 1308 runs again on the game's thread, 41 / 35 of them whole). exact-gate.sh on Windows PASS (7 races byte-equal).

Where a step's time is now, for the next work (lanes: the machines' task on lanes, as the adapter's
lanes_partial*.cpp; native/step-levers, 2026-11-21, ET late, 30 seats, Linux): in the owner's case the rule records
nothing, so a first run is plain (~430 us) and a run again runs whole and plain (~460 us). A run again with 9
machines run, when recorded, splits as choose 8, begin 3, the machines' task 133, put-backs 14, end 7, remember 8 us
(`APP_PARTIAL_PHASES=1`): the task is the part lanes would cut, the bookkeeping is ~20 us. Outside the step, per
core call: the data window's copies 18 us (only the blocks that differ; RBPERF.md (d), the attach audited and not
done), the network hook ~0.06 ms of a re-run. The function lookup (`sim_fn_host`) is a hash since lever 2 (-6.8% a
step). The step study: ~/projects/step-profile/REPORT.md; measuring tools and evidence: ~/projects/step-levers/tools
(pair2.sh concurrent pairs, alt.sh alternating singles, winpair.sh Windows pairs, ft.py frame work) and evidence/.

## The rollback worker natively (branch native/rbwork, 2026-11-16)

The recomp's adapter (port/moderngekko rollback_worker.cpp) on the native host, app_worker.cpp; the core's worker is
unchanged but for one hook. What each part of the recomp's design is natively:

| Recomp adapter | Native |
|---|---|
| W: the core's WorkerMemory, two vectors | the slot's own arena (sim_arena_open at its first job), given to the core by `rollback_worker::SetMemory` (the only core change; never set, the vectors stay: the recomp is unchanged) |
| a second CPUState over W | the running thread's memory base: `ppc_mem_bias` and `app_arena` are `__thread` (every declaration; the generator's AST prelude and its stub header keep the old spelling, which only types the parse) |
| the context from the game's registers at the hook, `Run`'s dispatch loop | `app_step_worker` (app_step.c): `call1`'s finwatch and endtest, the first step, then extra_steps_run's loop with the hook W's own, on the arena's own sim stack (a `sim_ctx` made each job) |
| `HookRead/Write` for the window; the data window | the core keeps W's window in its ModData (`rw::Window`): copied into W's arena before each core call and back after (as InWindow does for the game's) |
| `HOST_NET` -> `rw::Hook`, `HOST_MODE` -> `rw::ModePoint` | `app_worker_hook`, `HostMode` on W -> `app_worker_mode` |
| per-thread pipe, W's bytes dropped (S3) | `gfx_wg_put8` drops and counts on W (`SetPipePerThread(true)`) |
| no clock, interrupts deferred | app_os.c: W's own clock (the game's at the job's start, +40 a read) and interrupts' word; no GPU run, nothing delivered |
| the statistics table's translated reads | the machine table's view copied into W's arena at each job's start; app_os_mapping_sync on W keeps W's own |
| the machines' task runs whole on W | app_partial_task returns 0 on W |
| hardware or a host call gives up | W's presentation part and hardware page inaccessible; a fault on W (signal / vectored handler) resumes at `FaultExit`, which leaves the job's context; HostHud on W gives up |
| `SetContextStop`, `OffLimits` | the stop is taken at the next hook or mode point |
| texture writes | gfx_mem_written (DCStore*, LCStoreBlocks) nothing on W |
| the presentation's tasks (cameras) | run plain on W; a job does not start while the menu's camera is held in the game's record (the demo's, never a session's) |

S1 ("compare", "check") runs the context on the game's thread after the network hook (inside app_core_net's window
call), S2 ("on", "async-check") on a thread per slot; two slots (W2 from 6 usable threads). The threads are joined
before the core's Shutdown (app_worker_stop) and at exit.

**The worker's end lines at the program's exit (native/exitstatics, 2026-11-16).** The last app_worker_stop runs in
an atexit handler registered at main's start (app_main.c `atexit(app_core_shutdown)`), and with the worker on
(b6c31701) it writes the S2-S6 lines there. A function's static built after main's start (at the first race's stop: a
race from the menu) is destroyed before that handler runs (statics and atexit handlers end in reverse order of their
start). guard::Barred()'s map was one: S5 walked a freed tree at exit, so after a race from the menu the program's
quit faulted (`sim: fault ... address 0xFFFFFFFFFFFFFFFF`, pc in std::string's `_Large_mode_engaged`, the S5 line
missing: exit 70, the start file's error pause) or hung (a walk round a reused node: the check's 170 s cap), or went
by, as the freed memory happened to be. The map and CommonBar's "told once" map are now namespace statics (built
before main, they outlive every handler main registers). Anything the stop's path reads must be a namespace static,
never a function's static or a thread_local (on Linux a main-thread thread_local is gone before the atexit handlers
too: Mode()'s two strings are read there, harmless while they are short, a known hazard).

**What a step run again reaches outside the arena** (app_audit.c, `APP_RERUN_AUDIT_EVERY=1`, m14 forced, 100 re-run
steps, every access): reads of tables (sin/atan/tan, the function map, main.rel's sections, the options), of
`ppc_mem_bias`, `app_arena`, `sim_lc_from` (the game's batch: another arena's cache is never it), the menu's camera
switch; writes only by the clock and interrupts (s_time, s_irq), the drawing's pipe and FIFO (s_gather, s_fifo_*,
gfx_dev_counts...), app_step.c's own bookkeeping and trace, and LCStoreBlocks' count. Each is now W's own or not
reached on W. The audit had to learn to run with the program's handlers: it keeps itself in front of them (the undo
log's guard puts itself in front at its starts), leaves the PLT's GOT open, hands a fault not its own to the handler
before it (opening the segment for that step), and can trap every access (the trap flag; `APP_RERUN_AUDIT_OPEN`
leaves big read-only tables open, `APP_RERUN_AUDIT_MOST` audits the first N steps).

**The Windows boot fault of the earlier attempt** did not come back: with `__thread` at every declaration the
Windows build boots and runs every proof below.

## Proof of the worker (2026-11-16, native/rbwork)

Tools in scratchpad `rbw2/` (nrun.sh, winrun.sh, netrun30.sh with CLOCKRATE, ftimes.py; the rollback tools' tcmp.py
and seqcmp.py). The recomp's reference: `D:\FZero\rollback-rc\m14-forced-whole` and `m96-forced-whole` (worker off,
per-machine off). Per-machine rollback on (the default) in every native run.

| Run | Native | Result |
|---|---|---|
| m14 forced every frame, depths 1-20, "compare" (S1) | Linux | 410 jobs, 410 compared: memory, moments, checksums and rows differ in 0 |
| the same, "check" | Linux | 410 jobs, 0 differ; the whole trace = the recomp's, 7677 of 7677 lines and states |
| the same, "on" (S2, rule "always"; both slots) | Linux | 200 adopted; every step's final checksum, clock and states = the recomp's (1199 of 1199) |
| the same, "async-check" | Linux | 59 adoptions compared with their sync rollback: 0 differ; final = recomp's, 1199 of 1199 |
| the same, "on" / "async-check" | Windows | 345 adopted / 227 compared, 0 differ; final = recomp's, 1198 of 1198 (the last step untraced, as before) |
| m96 forced (a game mode: the mode point on W) "on" | Linux | 179 adopted; final = recomp's, 4871 of 4871, states too |
| m24, m27, m102, f2-v010, practice-24a01485, r4-c43, forced every 2 (1-20), "on" | Linux | 5440, 5396, 5139, 2932, 2192, 664 steps compared with the recording: 0 differed (1105, 367, 1201, 193, 499, 18 jobs adopted) |
| forced hold: 30 seats, the relay clock 0.96 (server and bots `--clock-rate 0.96`), lag 160 / jitter 15, worker on (the player's default) | Linux | held 128 and 133 frames, 98 and 113 jobs adopted, 2 bases made at a held frame (BasesHere); no desync; each game's recording played back: 6949 and 6950 steps, 0 differed |
| the same forced hold, `tools/hold-gate.sh` on native/dev 2bda3fdc (2026-11-17, after native/frontthread 1209bdbd), twice | Linux | held 127 and 136, then 155 and 114 frames; 180 and 155, then 205 and 212 jobs adopted (1, then 4 bases at a held frame); no desync; recordings played back 6751 and 6951, then 6947 and 6947 steps, 0 differed; each race's trace = its playback's and the other game's |
| 30 seats lag 160 / jitter 15, on | Linux | no desync; both recordings played back 0 differed (6999, 7013 steps) |
| publish-dev --check (menu, 13 course switches, the Garage twice, a Solo race) | Windows | passed (at exit by luck: see "The worker's end lines at the program's exit") |

Jobs ended without an adoption only for the core's own reasons (a page neither log watched, a catch-up, the race's
end); 0 faults on W, 0 host entries outside the list. Until 2026-11-17 a trace's last line for a step a job ran was
the game's predicted run (the core traced W's steps only in the mode trace): two games' core traces differed there in
an online race (the adopted steps), while the recordings (which hold the adopted checksums) played back equal. Since
then W takes each step's clock (and state, for traceStates) at its hook and the adoption writes the step's line, kind
W (`instruments.cpp` TraceOnWorker / TraceAdopted, `rollback_worker.cpp` AdoptJob): every step's last line is the run
the game kept, and `tools/seam-online.sh` compares a live race with its playback on the default settings
(`CLOCKRATE=0.96` there is the forced-hold race). With no trace asked nothing of it runs.

**Frame times, 30 seats** (two Linux natives + 28 bots + the server on one busy PC: read as relative; race frames from
the countdown's end; `rb` the sync rollbacks' restore + re-runs on the game's thread):

| Race | Worker | Frame work p50 / p99 (A, B), ms | Sync rollbacks (A, B), restore+re-runs p99 / max, ms | Jobs adopted (A, B) |
|---|---|---|---|---|
| lag 60 / jitter 20 | on | 3.34 / 8.01, 3.22 / 7.55 | 99: 6.21 / 6.21, 96: 6.09 / 6.09 | 1, 0 (the rest fit as sync) |
| lag 60 / jitter 20 | off | 3.14 / 8.08, 3.27 / 32.7 | 103: 6.78 / 16.0, 121: 5.90 / 5.90 | - |
| lag 160 / jitter 15 | on | 3.15 / 14.2, 3.23 / 24.4 | 115: 10.2 / 11.0, 124: 10.7 / 11.0 | 18, 16 |
| lag 160 / jitter 15 | off | 3.37 / 24.9, 3.38 / 32.6 | 150: 15.8 / 364, 144: 10.4 / 12.9 | - |

The rule ("fit") gives a job only to a rollback that would not fit in the frame as a sync one, so at these lags most
rollbacks stay sync (7-12 steps, ~0.6 ms a step run again natively); the worker takes the deepest (13-16 steps).

**Costs**: the memory base per thread, m14 plain, a step's time back to back: Linux median 123.4 / 123.6 us before,
127.5 / 128.0 us after (`APP_STEP_TIME`); Windows (frame times' first step; `APP_STEP_TIME`'s report then faulted at exit on
Windows, its qsort callback: its own sort since 2026-11-21) p50 132 / 131 us before, 136 / 136 after: about 3% on both. With
per-machine on, Linux 191.5 -> 195.1 us median.

**Per-machine's own cost (not changed here)**: the tracked units pay their address test in every step (117-142 ->
172-235 us). The worker gives no clean way to pay it only when rollback can happen: W runs the machines' task whole,
but the tracked units are the same code on both threads, and paying only online would need the tracked units built
twice (tracked and plain) and chosen per race, which nothing in the worker's design provides.

## What a worker's step may reach (native/stepthreads, 2026-11-16)

The rule, its kinds and its two checks are in `../sim/README.md`, "A step's host data". For this file's worker:

- A job's steps run the same code as the game's thread, at the same time. Before this branch they shared with it:
  `combat_cap`'s contact flag (sim_rules_mode.c: a hit outside a contact on one thread took the mode's cap while the
  other thread was inside a contact call), `SIM_STR_AT`'s caches (447 host pointers into the arena of whichever
  thread evaluated a string literal first), the byte `sim_rule_view_bits` hands the camera, and `SIM_INST` words the
  game's thread copies out and in at a switch of races (the modules' section tables, read at every global of
  main.rel; the machine table's mapping words, read at every step site).
- `SIM_INST` is the game thread's. A worker's arena has its own instance page (`SIM_ARENA_INST`: the section tables and
  the mapping words), copied from the game's arena at the job's start (`sim_arena_inst_into`, with the machine
  table's view). The console calls a step makes are the worker's own or nothing on its thread: the clock and the
  interrupts' word (as before), the scheduler's count, a thread made or resumed (its state word in the arena, no
  record: the game thread's own run of the step made it), the pipe's bytes dropped with no read of the program's
  data; an ARAM request gives the job up (the start monitors' picture request, countdown steps 364 to 405, below the
  first step a threaded job goes back to: `worker_from` 422).
- The audit of a job's steps (the worker in "compare", `APP_RERUN_AUDIT_WORKER=1 APP_RERUN_AUDIT_EVERY=1`, judged by
  `tools/stepaudit.py`) reaches, on m14 (start and end), m96 (a mode), m283 (30 seats, start and middle) and a
  12-machine race with the combat cap: the function table, the three maths tables and their pointers, the image's
  routine table, the three hooks, and the worker's own slot. Nothing written, nothing of `SIM_INST`. Run it with
  `"partialRollback": "off"`: the per-machine record's fault handler and the audit's hand each other's faults on in
  a circle otherwise (the audit now says such a fault before it ends the run).

## Pause frames' writes (audit, 2026-11-16, native/pauseaudit)

The owner's rules: a paused race comes out exactly like the same race never paused (anything the simulation reads that
presentation changes while the race stands is held fixed: an owner-chosen exception to console-faithfulness, pause
only); one rollback library. The audit: every guest memory write the frames that stand make (practice pause, rewind,
save/load, the replay scrubber, run-ahead at High refresh 240, steps run again), classed against what a rollback puts
back: (a) tracked, restored; (b) untracked and read by no step: presentation; (c) read by a later step and not put
back. A pause at the front restores nothing, so there tracked and untracked alike stay as the stood frames left them.

**Method** (existing tools only; scratchpad `pauseaudit/`, run.sh = pausestep's, nrun.sh = rbw2's): the Solo race of
the pausestep proofs (Linux, headless, muted, APP_RACE_SEED=7, 2 laps, 29 CPUs). `APP_MOMENT_DUMP` /
`APP_MOMENT_DUMP_DRAWN` dumps of the whole arena; pausemenu's `momdiff.py` (grouped by port/facts/rollback-state.tsv
rows; bytes where two straight runs agree): (1) a stood frame's dump against a later stood frame's: what the stood
frames write; (2) each case's moment against the same race moment played straight (the stood stretch skipped): what
stays different; the run-time untracked list read from the window dump (control +0x700: 22 ranges). `stcmp.py` for
the race (checksum, clock, the machines' blocks and progress records, step by step). Readers from the decomp.

**What the stood frames write, and the class** (P3: a pause at step 1366 with the menu's rows moved, 659 stood):

| Region | Who writes it while the race stands | Rolled back | Read by a step | Class |
|---|---|---|---|---|
| effects' generator .data 0x1D628 (0x80345288) | the drawing's and the frame's own pulls, every stood frame | tracked | yes: the machines' sparks at a contact (fn_1_694A4 from stcoli), the effects' tasks, the course's effects | **(c), fixed below** |
| ... and through it: effects' serial .bss 0x6C850, the effect table .data 0x1D650-0x1D6C0, the effects' pools (heap 0x80425E60..), trail points (heap 0x80C4F690, 0x4AC apart), effect floats (0x81235C65.., 0x8139721D..) | the steps after the pause, from the generator | tracked | effects only | gone with the fix |
| sound heap (untracked 0x804B5740-0x80594C20: the driver's PCM cells, AX reverb blocks 0x80574C40.., mix buffers 0x8058BA80..) | the sound driver and AX, every 5 ms | untracked | no | (b) |
| sound managers 1-5 (.bss 0x6EA98-0x6F5C0, untracked parts) | the lean sound fn_1_A3654 (the draw half), the SE stop at the first stood step, the restart fn_1_A0D20 at the first running step | untracked | the machine sound update (a frame's last step): sound only; muted in steps run again (rule-sites-mute.tsv: neither sends nor remembers, mute.py's design) | (b) |
| rumble .bss 0x7F028-0x7F04C | the motor stop fn_1_F7578, every live stood step | untracked | no | (b) |
| face board heap (untracked 0x81235BC0, 256 KiB) | its portraits; after a load its cells differ | untracked | no (its six from the race order every frame) | (b) |
| countdown movie request .bss 0x85814 | Starter's ARQPostRequest, in steps run again too | untracked | no; native ARQ completes at once (app_sound.c: no queue to loop) | (b) |
| below the log: AX/mixer/ADX 0x8015D000-0x801A6xxx, GX, VI, OS | sound, drawing | not restored | no | (b) |
| main.dol frame counters 0x801A66A0.. | the main loop, every frame | not restored | yes: set per step from the running-step count (stepclock, hold 1) | settled |
| display buffers 0x8155B000-0x81800000 | drawing | not restored | no | (b) |
| task manager words .bss 0xD90; the draw manager's task nodes' counters (heap 0x805986DA/FE, nodes 0x21/0x22: fn_1_58994, fn_1_12907C) | the managers, every frame | tracked | their own bookkeeping, written before read | (b), settled |
| .bss 0x50D4 (R+0x14A4, frame-count-dummy) | fn_1_37AA8's `now`, every frame | tracked | only by fn_1_2C768 in mode 0x29 (Time Attack's frame-count check: R+5 = 6 when they disagree) | **latent (c)**: no Time Attack natively; the future Time Trial must hold it |
| system frame count .bss 0x26C20, drawn counts 0x80363E44 and .bss 0x71808, the sound driver's counts .bss 0x50 and 0x6F640, FIFO room .bss 0x8 | the frame, the drawing | tracked | no | (b) |
| pad records .bss 0x998 (pad clamp), 0x9C8, 0x9F8, 0xCC0, 0xD58 | the frame's pad read | tracked | 0x998 from the core's rows every step (settled); 0x9F8 only by debug objects (phys.c fn_1_E733C) and presentation | (b) |
| 2D text work .bss 0x4E6D0 (font.c) | the HUD and 2D layer | tracked | no | (b) |
| camera smoothing words (heap 0x81160FF9..) | camera_update in stood frames | tracked | the camera's own tasks; equal to straight again ~1000 steps after the resume, no effect seen to differ | (b), as the game's own pause |

Steps run again (forced rollbacks, m14, 820 rollbacks depth 1-20, worker off and on; the scrubber's play position)
leave, besides the rows above, what only the drawing advances behind (projection .bss 0x6F608, stage clock,
background words, mode frame count: rollback-state.tsv's open and into-step rows): presentation; the re-simulation
audit finds 0 machine words different. Run-ahead at 240 writes no guest memory (AFTER/REDRAW: Aurora redraws, the view
watch only reads).

**The fault and the fix.** The effects' generator: while the race stood, every frame's drawing drew from it, so the
first running step after a pause or a resume's countdown found it advanced by the stood frames and the effects after
it (sparks, pools, trail points) went another way than straight. app_step.c `effects_rng_hold` /
`effects_rng_put_back`: after a frame whose step stood (STOOD 2) the generator's value is kept and written back
before the next frame's steps, before the core's hook (so the undo log's entries and keys hold the held value): the
drawing's pulls saved and put back around it (rollback-state.tsv's `rng-guard`), around stood frames only. A frame that
shows an earlier moment (a rewind, a load: the core runs the step before it again, then the frame draws) keeps its
pulls: they are the ones that step's own frame drew straight (a first try that held them too left rewinds one frame's
pulls short). The paused picture's burner flicker stands still with it (each stood frame draws from the same value).

**Proofs** (b0 = native/dev a6961cce, b3 = the fix):

| Case | Race (stcmp) | Arena after, against straight |
|---|---|---|
| pause 659 stood, rows moved | 5726 of 5726 equal (b0 and b3) | b0: the generator and the effects differ from 35 steps after the resume to the end; b3: only (b) rows |
| rewind 100 (branch 52 steps before the pause) | 5555 of 5555 | b0: generator, serial, effect table, pools; b3: only (b) rows |
| rewind 600 | 5055 of 5055 | the same |
| rewind into the stood stretch (258 stood) | 5557 of 5557 | the same |
| save, load 700 steps later | 4965 of 4965 | b3: the effects equal; the face board's heap cells differ (b) |
| High refresh 240, two pauses and a rewind (419 stood) | 5726 equal; trace and states byte-equal to High refresh off | |
| replay scrubber, m14 (pause, frame ahead, jumps back and on, end) | 0 of 834 front, 0 of 1099 play steps differ (b0 and b3) | |
| forced rollbacks, m14, worker off / on | 0 of 1198 differ from the recording; audit 0 words | presentation rows above |
| straight race; practice-24a01485, m102 played back | b3 = b0 byte for byte; 2192 and 5139 steps, 0 differed | |

The countdown: the core takes the rollback path in the race phase only (frame.cpp KindOfFrame: phase 0x29), so an
online countdown (0x28) never rolls back; the forced runs start at the race's first step while the start monitors'
movie still posts (its record untracked, written by steps run again: (b)).

The worker's countdown bar (rollback_worker.cpp `AfterCountdown`, exacthaz 2026-11-16): a job may not go back before
the step at which the race's start countdown is over. That step is read from the race, not a constant (it was
`COUNTDOWN_END = 422`): WorkerFrame records `Session::countdown_over` at the first race-phase step that finds the
game's countdown word at 0 (facts `START_COUNTDOWN`, REL_BSS + 0x26C68, 420 down to 0; at 0 fn_1_34924 takes the
Starter, StarterDisp and the movie away). Measured: step 422 on m14 and on a 30-seat mode race, the old constant. The
rolling start moves the machines before GO but leaves the countdown as it is. `debug.rollbackWorker.from` (tests) still
replaces it.
