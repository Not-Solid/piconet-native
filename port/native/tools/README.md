# port/native/tools: the native sim beside the recomp

The first gate of stage 2 (`mode-notes/native-runner-study.md` 6): the native step runs on the same inputs from
the same start as today's recomp build, and the machine state is compared every step. The recomp's side uses the
core's own test instruments; no new dump code.

| File | What |
|---|---|
| `recomp-dumps.sh NAME REPLAY DUMP_STEP FROM TO` | one playback through the gates' `replay-check.sh` with `debug.trace` (a line a step: step, kind, checksum, race clock), `debug.traceStates [FROM, TO]` (the machines' blocks and progress records after each step) and `debug.dump {step: DUMP_STEP}` (main memory, locked cache and data window before and after that step). Hidden, muted, no GameCube adapter, under game240.lock, owner check, guard, focusguard + watch |
| `replay_rows.py REPLAY ROWS` | the replay's control records per step, read with the protocol's generated reader |
| `simrun` (built by `../sim/build.sh`) | the arena from the dump, `sim_step` over the rows, the same trace and states written for the native side. `--body native` is the library's step; `--body reference --ref TRACE` writes the recomp's states back (proving the tool), `--break STEP:SEAT:OFFSET:XOR` changes one word on purpose |
| `simcompare.py REF NATIVE` | the first step whose checksum, race clock or state differs; each differing word with seat, block or progress record, offset, both values, the field (`port/facts/machine-state.csv`) and whether the checksum covers it |
| `tasks.py SNAPSHOT.ram TREE` | the simulation manager's tasks in a snapshot, against the tree's function list |
| `simrun --rollback N` | a native rollback every N steps: main memory and the locked cache kept before each window, the window run, put back and run again as one frame (extra steps first); `OUT.rb` is compared like `OUT` |
| `simrun --dump RAM` | main memory after the last step: with `--to N+1` from a dump before step N it is the twin of the recomp's `snap-after` file |
| `simrun --mode REPLAY`, `simmode.cpp` | a race with a game mode: the image's host call HOST_MODE (`sim_host_mode`) runs port/core's own mode interpreter (`mode.cpp`, as `mode::Step` without its log lines) on the arena, with the package of REPLAY's match as a playback reads it (`boot::ReadReplay`). Main memory and the locked cache are the arena's bytes; the data window is copied into the core's `ModData` before each call and back after it. port/core is compiled with clang++ and the sim's float rules (`../sim/build.sh`) |
| `simrun --demo 1` | the menu's demo race (`../sim/sim_demo.h`, `../sim/README.md` "The demo race") from a laps race's dump: the dump made into the game's free run (laps 0, race type 3, rule 0x04008050, flow 1), seat 0's record "the AI drives" every step, `sim_demo_check` after every step (a failure stops the run, exit 1), a `demo:` log of seat 0's laps and every machine off the course, destroyed, restored or retired. With `--pad N` it runs as long as asked; `--states-every N` keeps OUT.states small |
| `simrun --watch STEP:SEAT:OFF[:LEN]` or `STEP:@GUEST[:LEN]` | every store into that place during step STEP, with the host instruction (`addr2line -f -e simrun ADDR` names the generated function) |
| `ramdiff.py A.ram B.ram` | every byte two memories differ in, as ranges with main.rel's section and offset. Most of a frame-boundary dump differs for reasons outside the step (sound voices at 0x8015..0x8017, the presentation's buffers): compare against the same course's step-700 pattern |
| `fncheck.sh OUT ENTRY...`, `fncheck BEFORE OUT ENTRY SP R3..` | one function's recompiled body (the kept Linux module's chunks, as `ppc/test` links them) run on the memory the native step had at its call; `ramdiff.py OUT.ram` against the native memory after the call. Indirect targets (the segment handlers through .data 0x5548) are given as more ENTRYs |
| `covered.py COV.json TREE [--base B.json]` | what a coverage build's run executed (`../sim/build.sh` with `SIM_COVERAGE=1`): hand C per file, the rule rows' call places, tree functions per closure, branch directions; with `--base` only what a candidate race adds |
| `jtcheck.py TREE [-v] [FN..]`, `jtrows.py FN TU REL TABLE..` | every switch of a generated tree against retail's jump tables (dtk asm): a matching unit links retail's own table (units.json `pool`), so the decomp's case labels are never checked by matching, and natively the C's labels are the dispatch. Says ok, LABELS, ORDER or NOMATCH per table. `jtrows.py` (run in the decomp's src/) writes site-overrides rows that give a switch retail's labels (body k in source order takes the states of retail's place k in address order; each find unique in the text the rows before leave) and checks the result. 2026-11-15 over native/dev's set: 83 tables ok after the rows for fn_80028164, fn_1_847A8, fn_1_499BC, fn_1_AECCC; the four SDK flags left are the parser's (see the file). Since the pin d81aab3f0 (2026-11-22): asm per function (`.fn` slices, `.rel` tables), every function of a several-function unit; `--gate` (build-fast.sh, once per tree; `JTCHECK=0` skips) fails outside its KNOWN list and when the split is not the tree's commit: on the 15729eaa tree it names fn_10_BD64, on d81aab3f0's fn_12_2C9C4 only |
| `hostdata.py --readobj .. --allow ../sim/step-host-data.tsv --objs OBJS.txt --out REPORT.tsv` | the build's check of what a step's code keeps outside the arena (`../sim/README.md`, "A step's host data"): every writable symbol of the step's objects (the tree, `sim/`, `ppc/`; ELF or COFF) is thread-local, one of `SIM_STR_AT`'s caches, or a row of `step-host-data.tsv`; a step of the fast build before the link, on both targets. The run's side of it is `../app/tools/stepaudit.py` over `app_audit.c`'s audit of the rollback worker's steps |
| `arity.py SRC` | direct calls in the decomp source that pass fewer arguments than the callee's definition takes (the generator keeps them; natively the missing arguments are whatever the x86 registers held). At 5ccb4540: 593 calls, leads to check against the asm, not findings. The joined program met six (port/native/app/app-sites.tsv) |

## Use

```
W=/mnt/d/FZero/release-060/work; R=$W/port/runs/NAME-1
MACHINE=<recomp-kit machine file for the build> OWNER=<owner check> port/native/tools/recomp-dumps.sh NAME REPLAY 700 699 1000
python3 -I port/native/tools/replay_rows.py REPLAY rows.bin
OUT/x86-64-v3/simrun --snapshot $R/snap-before-1L --rows rows.bin --to 1000 --trace native.csv --body native
python3 -I port/native/tools/simcompare.py $R/trace.csv native.csv
```

The dump step and the states' range: the states must start one step before the dump (the snapshot's own line,
kind `S`, is compared too: that is the snapshot check) and cover every step the native side runs. A dump is 24 MiB;
states are 62 KiB a step for 30 machines.

## The corpus

From an inventory of every `.fzrp` on this PC (2026-11-13: 1,748 distinct recordings; the list is kept outside the
repository because it names the owner's folders). Which play on today's build follows `port/image/same-race.json`.

**The release corpus** (the 0.6.5 release's old-replay playbacks; `D:\FZero\release-060\work\port\old-replays-t061d`
and `...\scratch\rl\replays`): every released image has one.

| Recording | Released on | Machines | Course | Mode | Steps |
|---|---|---|---|---|---|
| f2-v010-ctlw2 | 0.1.0 | 30 (29 CPUs) | 16 | | 2,932 |
| m35 | 0.2.0/0.2.1 | 3 | 44 | | 9,013 |
| m24 | 0.2.2/0.2.3 | 5 | 14 | | 5,440 |
| m16 | 0.3.0 | 2 | 5 | | 11,297 |
| practice-24a01485 | 0.3.0 | 1 (practice) | 27 | | 2,192 |
| m283 | 0.5.0/0.5.1 | 7 | 36 | | 3,878 |
| m102 | 0.5.2-0.5.4 | 5 | 14 | | 5,139 |
| r4-c43 | 0.5.2-0.5.4 | 30 | 43 | | 664 |
| m14 | 0.6.0 | 4 | 29 | | 1,198 |
| m27 | 0.6.0 | 30 | 27 | Ghost race | 5,396 |
| v065-death-race-meteor | 0.6.5 | 30 (practice) | 32 | Death Race | 2,128 |
| v065-rolling-c33 | 0.6.5 | 30 (practice) | 33 | Rolling rails | 3,669 |

Beyond it, 920 recordings play on 0.6.5 by a direct row of same-race.json (6.56 M steps; 0.1.0: 146, 0.2.x: 389,
0.3.0: 11, 0.5.x: 173, 0.6.0: 188, 0.6.5: 13); 419 more only through a chain of rows (unproven: "never add a row by
reasoning"), 402 of dev images with no row, 5 unreadable (three pre-version-2 fork files, two refusal fixtures).
Game modes on the 0.6.0 image: Quick Play 64, Overdrive 43, Knockout 18, Death Race 11, Ghost race 11, Crown 8,
Checkpoint Frenzy, Glass Cannon, Speed open run, Teleport test 1 each.

**Missing:**
- **0.6.5 races**: only 13 agent practice runs; no relay race and no owner race on the released image yet, and no
  recording of any 0.6.5 release package (competitive, knockout, overdrive, death_race, crown) nor of the live-only
  ghost_race 0439958a on 0.6.5.
- **Hazard courses 37, 38, 41** (PhysObjCalc): only on the 0.1.0 image (six 30-seat runs in the P: archive,
  `2026-10-17\gx\port\runs\story37-1/-2`, `story38-1/-2`, `story41-1/-2`) and dev builds; none from 0.2.0 to 0.6.5.
- **Story mode, Grand Prix, Time Attack**: none can exist: a `.fzrp` records only relay races and practice. Story's
  scripted driver (`fn_1_12F4A8`), Time Attack's `fn_1_2FDBC` and ghost playback (`ghost.c`) need recordings of a
  new kind (the core's dump and trace on an offline race) before they can be compared.
- **Ghosts**: 11 Ghost race recordings on 0.6.0, none on 0.6.5.
- **30 player seats** on 0.3.0, 0.5.x, 0.6.5: none (30 machines with CPUs: plenty).

## Finding the function a difference starts in

1. `simcompare.py` gives the first differing step and words. If the recomp's state at that step is at hand (a second
   `recomp-dumps.sh` with the dump at that step), run natively from it: equal means the difference was carried in
   memory the trace does not hold, from an earlier step.
2. `simrun --dump` at that step against the recomp's `snap-before` (`ramdiff.py`) shows the carried state.
3. `simrun --watch` names the native function that stores (or does not store) the place.
4. `fncheck` runs a function's recompiled body on the native memory at its call: equal results move the search to
   the function's inputs. A debug copy of the tree (never the generated one) writes the memory at the call.

