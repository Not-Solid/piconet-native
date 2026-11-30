# RBPERF.md: rollback speed in the native program (branch native/rbperf, 2026-11-14)

Start: native/netrace a00c3c7f (the first online race, NETRACE.md) with native/dev ce82aec9 merged (clean). Goal: the
owner's 60 fps in 30-player races at all times; here, the r4 set-up's rollbacks (60 ms test lag) without stalls.
Order: (1) the undo log's write tracking natively, (2) the rollback worker, (3) per-machine rollback.

## Measuring

- `APP_FRAME_TIMES=FILE` (app_main.c, app_step.c; a measuring tool): a line a shown frame,
  `frame,steps,work_us,interval_us,step,net_us,first_us,extra_us,extra_fifo_bytes,extra_draws,races_us`: the steps it ran
  (re-runs too), its work (from the last pace's return to this frame's end, the pace's wait left out; a session's
  own wait inside the hook counts as work), its interval, the last step, the time in the network hook (NetSync), in
  the frame's first step, in its further steps, and the drawing's FIFO bytes and display-list calls inside the
  further steps, and the background race's slice in it (app_races.c). Since native/costmap (2026-11-17, ~/projects/costmap/README.md) nine
  columns more: `draw_us,overlay_us,tail_us,pace_us,cpu_us,step_cpu_us,net_cpu_us,draw_cpu_us,overlay_cpu_us` (the game's
  draw half, our overlay, the frame before's tail and pace, so interval = tail + pace + work, and the game thread's own CPU
  time in the work, its steps, the hook, the draw half and the overlay: Windows QueryThreadCycleTime, Linux
  CLOCK_THREAD_CPUTIME_ID); costmap/tools/split2.py reads them. Scratchpad `rbperf/ft.py`, `ftr.py` (the racing span: first to last frame of 2+ steps) and
  `split.py` (the parts by steps a frame).
- `rbperf/netrun-rc.sh NAME LINUX LAG DEBUG`: the same with the recomp (0.6.5 parts, rollback-rc's runner and module)
  in the Windows native's place: a bot hands it its seat (`--handoff`), the launch file is the match start as the
  launcher writes it. `NOTRACE=1` on either script: no core trace, no traceStates, no --trace (below: the traces'
  writes stalled Linux).
- `rbperf/netrun.sh NAME LINUX WIN LAG`: NETRACE.md's r4 (a local server, 2 laps, course 1, `--allow-ai-inputs`,
  `--builds-together` naming both programs; a Linux and a Windows native + 8 bots `--ai`; `debug.testLagMs`,
  `traceStates [0, 9000]` on both), the server stopped by its own PID.

## Log

### Step 1: the undo log's write guard natively (done)

What: the core already has the recomp's guard (undo_guard.cpp, page_guard.cpp: every page of main memory the log does
not watch write-protected once the 120 learning steps are over, a first write caught by its fault, and only the
watched and the written pages compared). It is the host's to allow (Host::RamGuardable); the native host said no
(the base class's answer), so every page was compared before a frame's own step and the one after. Now:
- `ArenaHost::RamGuardable` true (app_core.cpp): every write into main memory is the processor's, in user mode,
  through the arena's one anonymous mapping (no other view of it), on whatever thread: the generated code's stores,
  sim/, gfx/ (the write-gather pipe's bursts into the FIFO), the core's Guest writes.
- The one write the system made into main memory, the DVD's read (app_dvd.c: fread straight into the arena), now
  goes through a buffer of the program's own and a copy: a read() into a protected page is refused (EFAULT; Windows'
  ReadFile ERROR_NOACCESS), it does not fault. The program's other file reads go to its own buffers, or into the data
  window before any race (--race-from). Same bytes either way.
- The guard's handler goes in front of sim_os's fault reporter (Linux: sigaction chained to it; Windows: a vectored
  handler first in line) and hands it every other fault. No change in port/core.

Exactness:
- m14 forced (debug.forceRollback every frame, depths 1-20, 820 rollbacks, 6478 re-runs), Linux: the trace (every
  run) and the states equal the recomp's forced-whole run line for line, 7677 of 7677; and equal the same build
  without the guard (b0), 7677 of 7677. `debug.undoLog "both"` (the guard's log checked against every page compared,
  every step): "7312 steps compared with every page: the log the same at every step".
- r4-c43 forced (mines, 2909 runs): equal the recomp's forced-whole run (2909 of 2909, states too; nativeexact4 made
  the plain native equal the recording past step 471 since README-rollback's table) and equal b0's.
- The netrace race with the guard (n1L150, 150 ms test lag, Linux + Windows): the two core traces 7106 steps, 0
  checksums and 0 states differ; each side's replay played back natively (7106 and 7124 steps, 0 differed from the
  recording) and in the recomp (rollback-rc's runner and module, 0.6.5 parts: 7106 and 7124 steps, 0 differed),
  every playback's trace and states equal the race's over its 7106 steps.
- M0's trace set on Windows, b0 against the guard build: the demo (2282), f2 (551), mines (1682), 30 custom (782),
  p1 (practice with 29 CPUs, 4451, the guard on in it): trace and states byte-equal.
- The guard's lines: on at the log's step 121 (about 4500 pages write-protected), 0 first writes on other threads.

Numbers (b0 = before, b1/b2 = the guard; Linux and Windows natives + 8 bots + the server on this PC):

| Run | Side | undo log a frame | racing span work p50 / p99 / max | rollback frames' work (median) |
|---|---|---|---|---|
| m14 forced (playback, unpaced) | Linux | 850 -> 320 us | 3.52 -> 1.66 / 11.3 -> 11.0 / (172: a 1-step frame, both) | 2 steps 3.25 -> 1.29 ms; 21 steps 5.48 -> 3.61 ms |
| netrace 60 ms (n0 -> n1) | Linux | 946-982 -> 102-109 us | 2.58 -> 1.71 / 4.79 -> 5.79 / 16.7 -> 115 (*) | 5 steps 4.57 -> 2.72 (4 steps) |
| | Windows | 1018-1056 -> 101-108 us | 2.78 -> 1.96 / 5.16 -> 5.16 / 13.8 -> 16.3 | 4 steps 4.87 -> 3.03 |
| netrace 150 ms (n0L150 -> n1L150) | Linux | 992 -> ~100 us | 2.96 -> 1.90 / 7.24 -> 5.01 / 127.6 -> 244.8 (*) | 10 steps 6.91 -> 4.53 |
| | Windows | 1027 -> ~100 us | 3.21 -> 2.16 / 8.04 -> 5.73 / 20.6 -> 18.7 | 10 steps 7.60 -> 4.90; 11: 8.26 -> 5.60 |

(*) One frame of 2 steps (a catch-up) on the Linux side of 115-245 ms in three of the four runs, b0's too: not the
guard's (below). The races' rollbacks: 60 ms ~110 a race, depth 3-4; 150 ms ~100-111, depth 9-13, 8-19 catch-ups.
The longest frames of a whole run are not the race's: the countdown's first (Linux 225-268 ms, Windows 900-1100 ms:
the log's start, StartTracking's copy and hash of 18.6 MiB, and the machines' paint) in both builds.

### Step 1b: XXH3 as the native page hash (done)

`ArenaHost::PageHash` is XXH3 (Dolphin's Externals/xxhash, header only), as the recomp's adapter's. The undo log hashes
every unwatched page at its start and in each whole comparison (the 120 learning steps from the race phase's start,
the guard's first step); the base class's multiply-and-mix made those steps ~1 ms each natively. m283 forced (30
seats, 26152 re-runs), Linux, racing span: work p50 3.05 -> 2.80, p99 7.55 -> 6.51, max 27.8 -> 14.6 ms (the learning
steps' rollbacks: a 21-step frame at step 384 27.8 -> 9.0 ms); m14 forced's 172 ms frame (StartTracking's hash of
every page) gone (max 14.4). Exactness: m283 forced 30031 of 30031 lines and states equal b0's; m14 forced and r4
forced equal the recomp's (7677, 2909); M0's trace set byte-equal (b0 against b3).

### The traces stalled Linux

The netrace runs' Linux side had a 115-260 ms frame of 2 steps now and then, b0's too: the traces (traceStates
[0, 9000] in the core's trace and the native --trace's states, ~470 MB a race) filled the page cache and the
writeback's throttling stopped the game's write. With no traces (n3L150q, b3, 150 ms): racing span, Linux work p50
1.43, p99 3.41, max 14.8 ms, interval max 20.9 ms; Windows 1.76 / 4.01 / 11.6, interval max 20.8 ms. Exactness runs
keep their traces; timing runs go without.

### Where a rollback frame's time goes, native against the recomp (2026-11-14)

The same set-up back to back (`NOTRACE=1`): Linux native b4 + the recomp (sync, per-machine rollback on, its default)
+ 8 bots; and Linux + Windows natives b4. Medians, ms. The recomp's parts are its own lines ("rollback worker S2:
sync mode ... a step 0.56 ms, a frame's own", "frames by kind").

| 150 ms lag (depth ~10) | Native Linux | Native Windows | Recomp (Windows) |
|---|---|---|---|
| rollback frame (10 re-runs) | 3.79 | 3.86 | 9.46 average (14.3 at most) |
| restore (the core's line) | ~0.08 | ~0.12 | ~0.08 |
| re-run steps, simulation (a step) | 1.20 (0.13) | 1.22 (0.14) | ~5.6 (0.56) |
| network hook (NetSync: session, SaveStep, the window's copies) | 0.77 (~0.06 a step) | 0.81 | in its 0.56 |
| the shown frame's own step | 0.17 | 0.17 | in "a frame's own" |
| the drawing, its hand-over, the frame's rest | 1.57 | 1.50 | "a frame's own" 1.97 |
| plain frame | 1.93 | 2.31 | 3.53 |

60 ms (depth 3-5): native 4-step frame 2.52 (re-runs 0.42, hook 0.36, drawing and the rest 1.54); recomp shallow 6.35,
plain 3.67, a re-run 0.59.

- **Re-runs do not draw** natively: sim_frame_site(1) is the manager's walk with filter 1; the frame's drawing half is
  the frame function's own, after its last step. Inside the further steps: 0 FIFO bytes, 0 display-list calls (m283
  forced, every netrace run). The walk runs the presentation tasks the race phase flags into every step (cameras,
  burners, effects, CarShadowCalc), as the recomp's does: state, not drawing.
- A native re-run is ~0.2 ms (0.13-0.14 the step, ~0.06 the hook) against the recomp's 0.56 with per-machine rollback
  (the recomp re-runs only the machines whose inputs or reads changed). A third of the native re-run is the hook:
  InWindow copies the 384 KiB data window into the core's copy and back at every call (~0.75 MB), and SaveStep
  compares the watched pages (~200).

### The race start's long frames: the colours' paint (fixed) and the disc (2026-11-14)

`APP_SAMPLE=FILE` (app_main.c, Linux, a measuring tool): every 0.5 ms of wall time the game's thread's pc and the
return addresses on its stack, by frame and step (`APP_SAMPLE_FRAMES=N` writes them at frame N); scratchpad
`rbperf/samp.py`, `samp2.py` name them. What the countdown's first steps spent, by sample:
- **Step 6: the core's colours** (session.cpp at the hook, boot::PaintMachines -> paint.cpp). It reads every racer
  machine's stock files from the disc (ReadSet), copied all 24 MiB of main memory into a vector (zeroed first), then
  looked up every 32-byte block's first 32 bytes in a map of vectors (786432 look-ups). Linux, the disc on local
  ext4, m283: 25 ms in the hook. **Fixed in port/core paint.cpp**: LoadedCopies reads the memory in place
  (Guest::Ram) and asks a sorted list of the files' first 8 bytes before the map (std::array keys): the same copies
  in the same order. 25 -> 6.1 ms (what is left is the files' reads and the recolouring).
- **Step 2 (and 4): the game's own loads**: DVDReadAsyncPrio (natively a read done at once) of the course's music
  stream (snd/adx_bgm/mutecity.adx opened at the go) and the machines' textures, through CRI's server: 13.7 ms
  locally (Linux), ~20 ms on Windows. Not changed.
- **The disc folder over WSL's 9P** (/mnt/d: the tests' disc): every read slow, step 2 108-231 ms, step 6 165-218 ms
  on Linux. A test artifact (a player's disc is local; copied to ext4 the same steps take 14 and 25 ms). The
  Windows side's 430-450 ms at step 12 was its session waiting (LockstepFrame's sleep) for the Linux side's slow
  disc: the countdown runs lockstep, so one side's stall stalls every side.
- Exactness (paint): m283 playback trace and states byte-equal with and without; "5 machines repainted, 2 skipped (5
  copies loaded)" both; m14 forced equals the recomp, 7677 of 7677; M0's trace set (Windows, b0 against b6) byte-equal;
  core tests (port/core/tests/run.sh on a copy with the protocol and a launcher beside it): 76356 checks, 0 failed.
- **Owed (the recomp)**: paint.cpp is the recomp's too. By reasoning its races are unchanged (the same copies, found in
  the same order, from the same bytes: nothing writes main memory between the read and the search on the game's
  thread); a recomp build with this core and one race with colours (a launch file's match) are owed.

### The finish freeze after native/dev's preloads (merged 025d9acb, native/dev b12b6a52)

m283 (a race without a mode) played back, the frame of step 3691 (the finish): the disc over 9P 104 ms; the disc local,
before the merge 7.4 ms; after it 4.1 ms ("results pictures: 3 of 3 files in memory (read before the start gate), 3
loads served from memory"). The 105 ms of the netrace runs was the 9P disc's reads; with nativeexact5's preloads the
finish loads nothing from the disc. m14 forced after the merge equals the recomp (7677 of 7677, states too).

### The last netrace run, b7 (150 ms, local disc on Linux, no traces)

- The countdown: the Windows side's 430 ms at step 12 is gone; step 12 now costs 121-126 ms on **both** sides, all of
  it in the network wait (net_us), so a third party (the server or the 8 bots) is what both wait on there. Steps 2-10:
  15-30 ms frames, most of it the lockstep's wait too. Not found further.
- The race is **not** a valid measurement: the Linux side ran its race unpaced (race fps=596, held=4597 shown frames
  without a step), so its 10500-frame limit ended it after 39 s (exit 4) and the Windows side raced on against a gone
  peer (55-105 ms waits every ~9 frames from step 4118). b0-b6's runs paced at 60; b7 holds native/dev's merge
  (b12b6a52), so its presentation change (held frames without a frame pace in a hidden test copy) is the suspect.
  Not looked into: check whether a hidden copy of native/dev alone does the same before any online run of b7.
  **Found (2026-11-15, nativeland):** not native/dev's. netrun.sh set `APP_SAMPLE=` (empty) when SAMPLE was unset, and
  the sampler took an empty value as on: its signal every 0.5 ms cut the Linux pace's nanosleep short. app_main.c now
  takes an empty APP_SAMPLE as off; b7's own program paces at 59.94 with --lobby (600 frames in 10.0 s).

## Left, and the plan (handover)

1. **(d) The data window's copies at every core call: audited, not attached** (2026-11-21, native/step-levers).
   Done: `CopyToChanged` / `CopyFromChanged` (guest.cpp; app_core.cpp InWindow, app_worker.cpp WindowIn/WindowOut):
   the same bytes, each 1 KiB block compared and copied only when it differs. The two copies of a call 43 -> 18 us
   (ET late); frame work -1 to -4.5% in Linux pairs (the copies run outside the step's own time, so APP_STEP_TIME
   does not show them; ft.py's frame work does).
   Not done, the attach: ModData over the arena's window itself (`explicit ModData(u8* window)` exists in the core),
   InWindow then copying nothing. Dropped because it cannot gain measurably: what is left is 18 us a call, 36344 calls
   in an ET late race with the worker on, ~0.65 s of the race's ~34 s of frame work (~4811 frames, median ~7 ms):
   at most ~2%, inside the pairs' spread (M5's two sides, both lever 2, differ by 1.6%). And it needs changes that
   are not free (below).
   The audit (a temporary build, not committed; evidence/window-audit.txt in ~/projects/step-levers): ModData's Read,
   Write, CopyTo, CopyFrom, Clear and Restore noted each access, inside InWindow or not, with the arena and thread.
   Two races, ET late worker on (36344 calls) and Loop Cross 30-seat practice forced (9826 calls):
   - outside a call, after the first call: reads that differ from the arena 0, writes 0;
   - game writes in a call 0, another arena (ppc_mem_bias switched) 0, another thread 0;
   - outside uses: boot::Prepare and Init write before the first call (the arena does not exist yet: with the window
     attached they must write the arena, or be copied in once); RumbleAllowed reads 0x8181007c; in practice
     mode::Record, Move, RollSave and Stat read 0x8181370c (35220 each), all equal to the arena;
   - an earlier audit: the game writes the frame routine's control block, 0x81810000..0x81810F78, between calls; the
     core writes one or two pages in a call.
   So the attach is safe in those two races. Not covered: the lobby, the demo and the menus, background races, the
   worker's own window (rw::Window in W's arena), Windows. What attaching would need: Data() over the arena before
   Init (or Prepare's writes copied in once); the whole `CopyFrom` at the race starts (app_core.cpp, two places) made
   no-ops or kept for a second arena; one ModData per arena (background races, the worker's W); the uncovered flows
   audited the same way. Proof then: m14/m96 forced against the recomp, M0's set, a netrace race's replays, the
   forced-hold gate, exact-gate.sh on Windows.
   Tried and dropped, PGO (lever 3 of the step-levers brief): a Linux-trained profile gained 3-6% a step on Linux,
   Windows unmeasured; dropped by the coordinator (a training step per release, a profile that goes stale, a build
   that differs from an outside builder's). Nothing of it was committed.
2. **The countdown's step 2/4** (13.7 ms Linux, ~20 ms Windows, local disc): the game's DVD reads, made at once
   natively (the console's are asynchronous): the course's music stream (mutecity.adx at the go) and the machines'
   textures. Next: which reads and how many bytes (a count in DVDReadAsyncPrio), then a read-ahead of the files the
   race start opens, during the gate's wait.
3. **The undo log's 120 learning steps** compare every page (now with XXH3): a rollback in them (the race phase's first
   2 seconds) still costs ~0.3-0.5 ms a step more than later.
4. **Steps 2 and 3 of the brief (the worker, per-machine rollback)** are not where frames are lost now (a 10-step
   rollback frame 3.8 ms, a 21-step one on 30 seats 5.5 ms median, 9 ms at most, on this PC). The pieces, when a
   slower PC's 30-player measurement asks for them:
   - worker: `ppc_mem_bias` per thread (Linux measured free; Windows faulted at boot in fn_1_12860, not found: the
     Windows tree's TLS access is the standard _tls_index/gs:0x58 sequence, so look at every extern declaration,
     app_core.cpp's C++ one included); a second arena (sim_arena_open) whose RAM and locked cache the core's W uses
     (a core hook so WorkerMemory takes host memory: default the vectors, the recomp unchanged); the worker's loop as
     app_step.c's K loop on W (endtest_extra, fn_1_4928, the mapping sync, the hook as rw::Hook in W's window,
     step_once(1)); the host entries a step reaches outside the arena made per thread or OffLimits on W: the
     write-gather pipe's burst code (gfx_dev.c: its statics), sound (AX calls), sim_host_mode (rw::ModePoint on W),
     HostHud, the machine table's view (app_os_mapping_sync), the trace. An audit tool first: the program's
     .data/.bss write-protected around a re-run step (as gfx_dev.c's GFX_TEX_WATCH), every writing pc named.
   - per-machine rollback: README-rollback's list (the machines' task fn_1_83858 per machine as C, its locked-cache
     reads/writes, the FP environment, the guard words, ModeRecord/ModeStat/ModeRollSave). Per re-run step natively
     ~0.13 ms of simulation against the hook's ~0.06: lanes would cut the first only.

Builds: ~/projects/native-dev/rbperf-builds/b0 (base) .. b7 (all of the above, native/dev merged); the
fast build's folder ~/projects/native-dev/fastbuild-rbperf.
