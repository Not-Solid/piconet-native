Start from handbook/sim.md; this file is the dated history.

# port/native/sim: the native sim library (native runner, stage 2)

Stage 0 (`port/native/portable`) generates the sim's C from the decomp; stage 1 (`port/native/ppc`) writes what has
no C. This folder is what the race step needs around them: the arena, its loading, the step entry, and the
side-by-side comparison with today's recomp build. The study is `mode-notes/native-runner-study.md`.

## The memory rule (decided 2026-11-13)

The owner's decision: race state keeps the game's retail layout in one memory block, with pointers as 32-bit
offsets into it. This section makes that concrete for stage 0's generator and stage 1's hand C. The header is
`sim_mem.h`.

**Memory holds the console's bytes. C values are host values.**

| | Retail memory | Host values |
|---|---|---|
| What | the arena (main RAM at guest 0x80000000, the image's data window above it, the locked cache at 0xE0000000), the sim's own stack (also inside the window) | scalar locals and parameters whose address is never taken; every rvalue |
| Byte order | **big-endian**, as the console | host |
| A pointer | 4 bytes: the guest address, 0 = NULL | a host pointer |
| A function pointer | 4 bytes: the retail code address | a host function pointer |

Guest address `a` is at host `ppc_mem_bias + a` (stage 1's `ppc_mem.h`, one symbol for both): the window is 4 GiB
of reserved address space with the arena's parts committed at their guest addresses. A guest address is the
"32-bit offset into the arena" the owner named; it is the retail address itself, so the arena is byte for byte
the recomp's memory and 0 stays NULL (offset 0 from the arena's first byte would be a real place).

### Byte order: swapped on access, not at load

The arena stays big-endian and every load and store swaps (`sim_ld32` and the rest: one `movbe` on x86-64-v3, a
`rev` on AArch64). Reasons, strongest first:

1. **Seeding the arena from the recomp is a copy.** A snapshot of the recomp's memory at a step is the arena;
   in host order it would have to be swapped field by field, which needs the type of every byte of 24 MiB:
   course data, heap blocks and `.bss` of types the decomp does not know (`unk_` offsets, byte arrays read as
   words). Stage 1's harness already had to keep a per-byte field-size map for the few structures it tests
   (`fmap` in its test harness, ppc/test, removed 2026-12-07); for a whole race there is no such map.
2. **The disc formats stop being a risk** (study 6.1, risk 2). The course file, racing lines, collision trees and
   machine data are big-endian structures the game relocates in place (`fn_1_13B98`, `fn_1_13A28`). With a
   big-endian arena the game's own loader code, compiled natively, reads them as it does on the console. No
   loader per format to write, and none to get subtly wrong.
3. **Type punning stays exact.** The decomp's C reads a word's bytes, a float's bits, a halfword inside a word
   (`*(u16 *)((u8 *)p + 0x12)`), unions; in a big-endian arena each gives the console's value. In host order
   every access whose width differs from what the loader swapped as gives another value, silently.
4. **The checksum, the undo log, replays, the facts table and the comparison read the same bytes as today.**
   `checksum.cpp`'s `LoadBig32` works on the arena unchanged; comparing native and recomp state is `memcmp`.
5. **The pointer form needs the same rewrite anyway.** Retail layout means pointer members are 4 bytes, so the
   generator must already rewrite every read and write of a pointer-typed lvalue in memory (C cannot dereference
   a `u32`). The byte order extends that one rewrite from pointer-typed lvalues to every scalar lvalue in
   memory; it adds no new kind of edit.

The cost is a swap per memory access. The values a function keeps in registers are host values, so clang still
optimises across a function as it would without the rule. Measure it on the headless tool (study 6.1, risk 3);
`SIM_MEMORY_BIG_ENDIAN=0` keeps host order in memory for that comparison only (it needs the typed loader route).

### What the generator emits (stage 0)

1. **Types keep retail's layout.** A pointer member (data or function) is declared `sim_ptr32` (the generator
   keeps the pointee type from the decomp's AST to rewrite uses). `long` is already `int`. A bitfield becomes its
   unit's integer type and its uses `sim_bf_get32` / `sim_bf_set32` with MWCC's order (the first field in the
   most significant bits). Every `CHECK_SIZE` / `CHECK_OFFSET` then holds: `PORTABLE_RETAIL_LAYOUT=1` always.
2. **Retail objects** are: every global, everything reached through a pointer, every aggregate object (struct,
   union, array), including locals and by-value parameters, and every scalar local or parameter whose address
   is taken. Everything else is a host value.
3. **Every read of a scalar retail object** becomes `sim_ld8/16/32/64` (with the signed type's cast) or
   `sim_ldf` / `sim_ldd`, given the object's host address (`&lvalue`); every write `sim_st*`. Compound
   assignment, `++` and `--` read and write through one address computed once (a statement expression).
4. **A pointer-typed retail object**: read `SIM_LDP(T, lv)` (0 gives NULL), write `SIM_STP(lv, p)`.
   **A function pointer**: read `SIM_FN(T, sim_ld32(&lv))`, write `sim_st32(&lv, SIM_FA(fn))`.
5. **Whole-aggregate copies** (`*a = *b`, by-value arguments and returns) stay copies of bytes (`memcpy`): no
   swap. A local aggregate's initialiser with values becomes stores of each member.
6. **Globals have no definition in the native tree.** Each is retail memory at its retail address: a main.dol
   global at its address (`SIM_G(T, 0x80xxxxxx)`; named SDK globals from the decomp's `symbols.txt`), main.rel's
   `lbl_1_<section>_<off>` (with `__fzgx_offset_N` added) at `SIM_REL(T, k, off)`, `k` the REL section number;
   `sim_init` fills `sim_rel_section` from the module's header in the arena. The arena holds the data, so
   initialisers, `PORTABLE_ADDR32` and `tables/addr32.tsv` go away, and no game byte enters the tree.
7. **Calls** keep host pointers as arguments (stage 1's functions take host pointers already).
8. **A cast between a pointer and a 32-bit integer converts between a host pointer and a guest address**:
   `(T *)x` with `x` a `u32`/`s32` becomes `SIM_P(T, x)`, and `(u32)p` becomes `SIM_A(p)`. The decomp often holds an
   address in an integer that it loaded from memory and later casts back: `fn_1_407C` reads the task manager as a
   `u32` from `.bss 0xDAC` and walks `(u8 *)(mgr) + 24`. Pointer arithmetic on such an integer (`var_r31 += 4`) stays
   integer arithmetic on the guest address, which is right. A `void *` read straight from memory
   (`*(void **)((u8 *)p + 8)`) is a pointer-typed retail object (item 4).
9. **A function whose address can reach memory** gets a row in a generated table (`sim_fntab.c`: retail
   section and offset, native function), from `tables/functions.tsv` and `tables/address-taken.tsv`. A call
   through a pointer loaded from memory looks it up; an address with no row fails loudly with the address.

### The sim's stack

A scalar local whose address is taken is retail memory, and the step may store such an address into a structure
(a collision query on the stack pointing at a vector on the stack). So the step runs on a stack inside the window
(`sim_arena.h`: guest 0x90000000, not a retail range), entered with a stack switch; any address it stores is then
a guest address. A host pointer from outside the window stored to memory stops the sim (`sim_mem_fault`).

### What stage 1 changes

Its memory reads and writes go through `sim_mem.h` (its `PPC_PTR` reads and the locked cache's `ppc_lc_t`
members), and `PPC_PTR(T, 0)` must give NULL. Its harness gets simpler: both memories are big-endian, the
field-size map goes.

## A step's host data (2026-11-16, branch native/stepthreads)

**A step is a function of the running thread's arena and nothing else of the program's that can change.** The same
code runs a step on the game's thread and, at the same time, on the rollback worker's threads over arenas of their own
(`../app/app_worker.cpp`), and the game's thread copies `SIM_INST` out and in under them when it switches races
(`sim_inst.h`). So whatever a step's code keeps outside the arena is shared between threads unless it is declared one
of these (`sim_inst.h`, "What the code of a step may keep outside the arena"):

| Kind | What | How it is the thread's |
|---|---|---|
| the arena's | what belongs to the race a step runs: main.rel's and the other modules' section tables (`sim_rel_section`, `sim_module_section`), the game's page-table mapping (`SIM_ARENA_MAP`) | the instance page `SIM_ARENA_INST` (guest 0x90200000, host words, no console range), read through `ppc_mem_bias`: a race's own with no copy at a switch, a worker's own in its arena (copied from the game's at a job's start, `sim_arena_inst_into`) |
| `SIM_THREAD` | scratch of one call chain: the contact flag of `combat_cap`, the byte `sim_rule_view_bits` hands the camera, the results' load flag, the per-machine rollback's batch (`sim_lc_from`), the walk's counts | `__thread` |
| a cache | `SIM_STR_AT`: a string literal's offset from its unit's first range (its place in its module's data: the same in every arena and wherever the module is loaded), never a pointer | section `pstr`, the process's: every writer stores the same value (relaxed atomics) |
| frozen | tables written at set-up and read after: the function table (two copies, swapped whole at a module's link), the sine, tangent and arc tangent tables, the hooks | by never being written while a step runs |

`SIM_INST` is none of them: it is the console around a race (its clock, devices, sound), the game thread's. A worker's
step never reaches it. Where the game's code calls the console in a step (`../app/app_os.c`, `app_sound.c`,
`../gfx/gfx_dev.c`), the call on a worker's thread does to the arena what it does on the game's thread and nothing to
the console (a thread made or resumed leaves its state word and no record; the clock and the interrupts' word are the
worker's own; the drawing's bytes are dropped), or gives the job up, which then runs on the game's thread (an ARAM
request: the console's memory).

The instance page is not race state: the undo log, the per-machine rollback, a practice's saved moment, a worker's
memory comparison and a replay hold none of it (they hold main memory, the locked cache and the data window). It is
derived from main memory (the module list and each module's header) when a module is linked, which no session's race
does: every link and unlink says a line (`../app/app_module.c`), and none falls between a race's `rollback on` and its
end.

**What holds it.**
- Every build (`../tools/hostdata.py`, a step of the fast build before the link, Linux and Windows): each writable
  symbol of the step's objects (the tree, `sim/`, `ppc/`) is thread-local, one of `SIM_STR_AT`'s caches, or a row of
  `step-host-data.tsv` with its kind (frozen, race, host, sink) and reason; a new static with no row fails the build
  with its name, and so does a row nothing matches. A tree unit of the step's closures (step, uncertain) may have no
  row at all. The tree's decomp globals with no retail address (the ghost's state, the memory card's, two
  decompressors' static locals, a few pool strings and registers) are rows that say "no retail place yet": race
  state outside the arena, in units no step runs, to be given their places (`../portable/global-places.tsv`).
- A run (`../app/app_audit.c` with `APP_RERUN_AUDIT_WORKER=1`, the worker in "compare" so its jobs run on the game's
  thread; `../app/tools/stepaudit.py` judges it): every access of the program's writable data by a worker's step, by
  symbol. It fails on a write, on anything of `SIM_INST`, and on a read of anything not frozen or listed
  (`../app/step-audit.tsv`).

## The arena (`sim_arena.h`)

One window of 4 GiB reserved address space; guest address `a` is at `ppc_mem_bias + a`. Committed at their guest
addresses: main memory and the data window (0x80000000..0x81860000, 24 MiB + 384 KiB, one part), the locked cache
(0xE0000000, 256 KiB as the recomp maps it), and the sim's stack (0x90000000, 1 MiB). Everything else in the window
faults, and the fault is reported with its guest address (`sim_os_fault_reporter`), never a bare crash.

The sim heap is the game's own heap inside main memory: the snapshot holds the heap's state with the machines,
progress records, CPU blocks, mine countdowns and the mode block where the recomp allocated them, so the native step
reads them at the same addresses. Allocation inside a step (none seen in the step's tasks) would go through the
game's allocator `fn_80023D00` (asm-only, not yet in stage 1).

Why the whole of main memory and not only the sim's objects (the study's "well under 1 MB"): the snapshot is then
a copy, the course data and the heap need no list, and an address the step reads that nobody expected is still
the console's value. The undo log (stage 4) watches only the spans the step writes (`rollback-state.tsv`'s rows),
which is where the size matters.

## Seeding the arena: the snapshot route first, the loader route later

**Snapshot route (built).** The arena is the recomp's memory just before a step: the core's existing test dump
(`debug.dump {step, prefix}`: `.ram` main memory, `.l1` the locked cache, `.win` the data window;
`port/core/src/instruments.cpp`). `sim_arena_load_snapshot` copies the three files in and reads main.rel's sections
from its header (checked against the facts table). It is sound because the arena *is* the console's memory
(the memory rule): no field needs a type, no pointer needs fixing, and the race set-up (seats, grid, stats,
generators, the course file relocated, racing lines, collision trees, the heap) is exactly what the recomp built.
It is the fastest route to the first per-step comparison: the setup closure (270 functions) does not have to be
right before the step closure can be compared, so a divergence is the step's own.

**Loader route (later).** A race from the player's own disc files and the race block, with no recomp. Because the
arena is big-endian, it is not a loader per format: it is the game's own set-up code compiled natively
(`fn_1_3181C` seats, `fn_1_83070` cars_create, `fn_1_30054` race init, `fn_1_7ACDC` course_load, `fn_1_13B98` the
course relocation, `fn_1_C3A0C` racing lines; stage 0's setup closure) over an arena that holds the booted game:
main.rel placed and relocated as the pin does (`port/image/relink.py`, from the player's disc), main.dol's data, and
the OS heap the boot made. That boot state is the part with no C (OS init, the asm-only allocator), so the first
form of the loader route is a hybrid: a snapshot at a fixed point before any race (the same for every race), then
the native set-up from the race block, disc reads through a file shim over the prepared folder. It is checked
against the snapshot route: the arena after native set-up must equal a snapshot taken at the same step.

## The step entry (`sim_step.h`)

`sim_init(arena)` checks the arena holds a race, makes it the sim's memory, builds the function table and arms the
fault reporter. `sim_step(inputs)` writes the seats' 6-byte control records into the input ring at the step's slot
(as `Rollback::UseInputs`), runs the step body on the sim's stack and advances the step word. The body is
`sim_race_step`, which stops loudly today, for two reasons that are not this folder's to hide:

1. the generated tree does not follow the memory rule yet (it will define `portable_memory_rule`);
2. the image's frame routine for one step is not in C yet (the race map 2.1-2.3; `port/image/routines`
   `frame_entry`, `frame_replay`, `frame_tasks`, `netframe`, `standin_*`: the 109 race-changing sites).

What it will run, from a snapshot's own task lists (`port/native/tools/tasks.py`, step 700 of a 30-machine race):

| Prio | Task | Flags | In the tree | Natively |
|---|---|---|---|---|
| 2 | `fn_1_C42F4` CPU pre-pass | 0x101 | step | run |
| 3 | `fn_1_C4ABC` x30 CPU driver | 1 | step | run |
| 5 | `fn_1_35124` machine sound | 0 | no | presentation (OUT) |
| 7 | `fn_1_83858` x30 CarCalc | 1 | step | run |
| 8 | `fn_1_E49D4` PhysObjCalc | 0 | step | run (flag 0: in a frame's last step only, as the recomp) |
| 9 | `fn_1_850C4` CarUpdate | 1 | step | run |
| 10, 11 | `fn_1_98230` burner, `fn_1_58694` effects | 1 (the image's) | no | presentation; the effects' clear of car object +0x390 bit 0x200000 moves into the step (study 1.5) |
| 12 | `fn_1_128F54` Check, `fn_1_D2404` Face | 0 | no | presentation |
| 13 | `fn_1_2C768` dummy_count_up | 0 | step | run (CROSS: into the step) |
| 20 | `fn_1_90E0` chase camera | 1 (the image's) | uncertain | presentation (its own generator stream for the TV cameras' draws) |
| 21 | `fn_1_6394` CameraExec; `fn_1_789E8` StageCalc | 0 | no; uncertain | presentation; StageCalc into the step for what the collision reads |
| 22 | `fn_1_56D4C` x30 | 0 | no | presentation |
| 23 | `fn_1_9A5CC` BackGroundCalc | 1 (the image's) | step | run |
| 25, 31 | `fn_1_14A028` results, `fn_1_F7128` rumble | 0 | no | presentation / OUT |

So the native step walks the lists with a policy by retail address: a task of the sim set runs; a listed
presentation task is skipped and counted for the presentation side; any other address stops the step with its name.

## The game's pause (2026-11-15, branch native/pause; decomp 15729eaa)

Read from the decomp (main.rel; `R` is the race block .bss 0x3C30, the rule word its +0).

**Start, to the menu.** Every displayed frame MD_GAME's frame `fn_1_36B10` first clears the frame's pause flag
.bss 0x26B50. With no pause menu open (.bss 0x5104 == -1) it asks its ready test (inline `fn_1_36B10_ready`): phase
0x28 (the countdown) or 0x29 (the race), no hand-back under way, rule bit 0x08000000 clear (ours: "no pause menu",
set in every session of ours by racetasks, app_step.c), and a racing port's START newly pressed (`fn_1_40354`: .bss
0x9F8 entry +8, bit 0x1000). Then `fn_1_2EBB8` opens the pause menu (its items by flags, 0x2029 in a race) and
`fn_1_36B10` notes the port that paused (.bss 0x3C20), sets .bss 0x26B50 = 1 and rule bit 2, and calls the sound's
`fn_1_A0C68`. While the menu is open `fn_1_33A20` runs it each frame (`fn_1_2FAA0`) and sets .bss 0x26B50 again, and
`fn_1_36B10` returns before the race phase's update (`fn_1_3A330`: the timed-mode timer, the gap popup, the race-over
test, the results wait) and before counting its frames (.bss 0x26B4C). The late frame `fn_1_37AA8` reads
`fn_1_3EFA8` = (R+0x14C8, or rule bit 2, or .bss 0x26B50) and .bss 0x3C12.

| Part of the frame | In the game's pause |
|---|---|
| The simulation manager (.bss 0x25B88, `fn_1_407C`): the step | **skipped whole**, with every task in it (the table above): the CPUs, CarCalc, PhysObj, CarUpdate, the start countdown, and the presentation it holds too: the machine sound task `fn_1_35124`, the burner, the effects, Check and Face, the cameras' tasks (`fn_1_90E0`, `fn_1_6394`), StageCalc and BackGroundCalc, the rumble task `fn_1_F7128` |
| The game's replay catch-up (rule 0x800000) | skipped |
| The system manager .bss 0x5100 (fades, the rule block's reset handlers) | runs |
| Race clock R+0x1474, lap times | not counted (0x37BAC is inside `paused == 0`); a lap's time comes from it in the step, so it stands |
| OS time | R+0x1498 += the time paused (`now - R+0x14A0`); no step reads it (sim_sdk.c) |
| Machines, camera, effects and particles | stand: their tasks are the simulation manager's. The draw manager (.bss 0x25CA4, per viewport), `camera_update` (only while the camera object moves itself, `camera_get_flags`) and `fn_1_9A770` draw the scene as it stood |
| HUD and the 2D layer | drawn (`fn_1_C7224`), the values standing; the pause menu's box and items over it (`fn_1_2FAA0`, the font layer) |
| Sound | once, at Start: `fn_1_A0C68` sends the stop commands `fn_80063094(0x10, 0xA6000000)` and `(0x10, 0xA5100000)` (every effect channel), `fn_800674FC(1..3, 0xA0000300)` and `(0x10, 0xA0000400)`, and clears the request table .bss 0x6EA98+0x74C. The ADX music is not paused (no `ADXT_Pause`: that is `fn_1_A5864`'s, in the system's own stop `fn_1_E34`). Then the machine sound task stands with the step: the engines stay quiet, the music plays on, the menu's cursor sounds play |
| Rumble | every paused frame `fn_1_F7578`: `fn_8001D32C` (PADControlAllMotors, stop hard on all four) and the pads' rumble slots .bss 0x7F02C/0x7F03C cleared |
| Random state | the step's generators (the executable's 0x801A63C0, the CPUs' .data 0x3D230, the pre-pass's) are drawn only in the step: they stand. The effects' generator .data 0x1D628 is the drawing's too, not the simulation's |
| Frame counters | the program's frame count `lbl_801A66A0` runs (the menu's blink reads it); .bss 0x26B4C, the race clock and the step's frame counters stand |
| Resume (Continue) | `fn_1_33A20` takes the menu's choice (a code, not -2) and clears rule bit 2; from the next frame `fn_1_3EFA8` is 0 and the step runs on from exactly the state it stood at. The machine sound task gives the engines their sound again; the one-shots the stop cut are not played again |

**Simulation and presentation.** What the game's pause skips is one list, the simulation manager. It holds the race
simulation (the CPUs, the machines' step, the contact and race pass, the countdown, the race clock, the three step
generators: the state the image's checksum covers and the undo log rolls back) and also presentation that the step
writes and no step reads: the cameras, the burner and effects (restored with the race so that a rollback draws right,
outside the checksum), the sound and rumble requests (OUT: never rolled back, muted in a step run again, mute.py) and
the HUD's Check and Face. Everything outside the list (the draw manager per viewport, the HUD's drawing, the 2D
layer, the system manager, the sound driver's interrupt, ADX's streams) is presentation and keeps running in a pause.
So a paused frame is the same picture drawn again, and the race is exactly what the step left. The race map's classes
say the same (handbook/race-map.md 1: SIM, PRES-STEP, PRES-LAST, DRAW, OUT).

**Ours.** A race of ours sets rule 0x08000000, so the game's own pause never opens: Start is the core's. A mode's
`pause;` stands the step as the game does (sim_frame.c `sim_frame_site`: the simulation manager not walked, the mode
run in its place, the race clock not counted). Solo's RACE is a core practice (app/M0.md), whose Start pauses with
the rewind (practice_session.cpp). Since native/pausestep (menu/README.md "The pause as stood steps") a paused frame
at the front runs a step whose row stands (stick byte 0x81 in every seat's row, RACE_STANDS set): the step site
stands it with no mode run, holds the generator seed and the frame counters at the running-step count (STEP -
STOOD_STEPS), and calls the game's sound stop (fn_1_A0C68), motor stop (fn_1_F7578) and, at the resume, its sound
restart (fn_1_A0D20). Scrubbing puts the memory back before the step shown and runs that step again with the mute word
(ShowMoment); the stick scrubs; Start resumes after a 1 s countdown of stood steps.
The recomp's host turns its sound down while the core's bar says not `heard` (moderngekko replay_audio.cpp,
fzgx/sound_gate.h). Natively nothing took the bar, so every voice held its last mix through the pause and the
countdown: the engines held one note (30 seats: 20 voices running, none changing volume, mix or pitch over 5 s; -22.8
dBFS of held race sound under the music). Since native/pause the host takes the bar (app_core.cpp
ArenaHost::ReplayBar). While a practice stands, or a mode's pause stands a step (app_step.c), the race's sounds are let
down over 100 ms and the music plays on (app_sound.c, the menu's race-sounds gate), and the motors are held still
(app_input.c), as the game's pause does both. Nothing of the game's memory is touched.

Checked (Linux, headless, muted, `--wav` and FZGX_AXLOG; scratchpad pause/prun.sh, wavdiff.py, voices.py; the
rollback agents' tcmp.py and seqcmp.py):
- A 30-seat practice paused twice (300 and 100 frames, each with its countdown) equals the same race never paused at
  every step: checksum, race clock and the machines' states, 2133 of 2133. Its recording played back natively gives
  the same 2133 steps (0 differed). The build before the change gives the same trace and states line for line.
- Practice's pause, scrub, branch, save and load (port/configs/practice.json's pad script): 4400 trace lines and
  states equal to the build before's; 537 steps run again and 458 resumed, 0 differed.
- A mode's pause (the Lap Vote demo, one seat): steps 2080-2559 stand; equal to the build before's.
- Sound: bit for bit the build before's until Start; the held part gone within 100 ms (the music alone, -17.5 dBFS);
  back over 100 ms when the race runs again, then bit for bit the build before's (an echo tail aside, under -60 dB,
  gone in 0.5 s). No 5 ms block of the output repeats anywhere in either build.
- Not checked here: the motors (autopilot runs never rumble), the scrub bar (none is drawn natively: the stick
  scrubs the paused race with nothing on screen to say so), high refresh's pictures while standing (the core's
  runahead.cpp judges a standing frame, shared with the recomp).
- Since native/pausemenu (menu/README.md "The pause menu"): our pause menu draws over the core's pause in Solo and a
  practice, with the timeline the scrub bar was missing. `sim_frame_site` runs a silent re-run (the core's mute word,
  CONTROL+492 at 0xFFFFFFFF: a practice's or the replay scrubber's) through the whole task list instead of filter 1,
  so a jump forwards re-derives StageCalc's clock and the step-written presentation as the step did the first time;
  a relay's rollback re-runs are unchanged. Not checked: how the recomp's extra steps run for these.

## Building (`build.sh`)

`build.sh TREE PPC OUT` compiles every unit of stage 0's tree and stage 1's `ppc/` with the sim's flags for
x86-64-v3 and AArch64 into `OUT/<target>/libpiconet_sim.a`, then links the comparison tool for x86-64 (Linux).
AArch64 is objects and the archive: this PC has no AArch64 sysroot, so the OS layer compiles there against the
Linux ABI's own declarations and leaves the fault reporter out. `mklink.py` writes the link's generated parts and
its lists: `link.tsv` (every stub, and why), `tree-failed.tsv` (units that did not compile: their functions become
loud stubs), `dupes.tsv` (symbols defined twice: today only data, the tree's globals, which item 6 removes; a function
defined twice stops the build), `fntab-no-row.tsv` (functions some object defines that the generator's function table,
the tree's `src/portable/sim_fntab.c`, has no row for). `SIM_CFLAGS` adds flags to this folder's own units (a measuring
build: `SIM_CFLAGS=-DSIM_TASK_TIMERS`). No stub is silent: a function stub stops with its name, a data stub
is an unmapped address whose fault names it, and a stub named like a C library function stops the build.

## The first native-vs-recomp comparison (2026-11-13, branch `integration/native-first`)

The three stages merged into one local branch (stage 2 `feat/native-sim` 3356031, then stage 1 `feat/native-ppc`
a03fafa and stage 0 `feat/native-portable` 60f947c merged into it), the tree generated from that branch's generator
(`portable.py generate`, decomp 5ccb4540: 1007 functions, 992 units), built with `build.sh` against the branch's
`ppc/`. Fixes to stage 0's generator are separate commits tagged `[stage0]`, to be carried back.

**The step-700 snapshot** (`nsim-a1-1`: the 0.1.0 recording f2-v010-ctlw2, 30 machines, 29 CPUs, course set 13,
played on the 0.6.5 parts v065b) runs natively from step 700 to the recording's end (2931), and `simcompare.py`
finds **0 differing steps**: 301 steps (699..999) by checksum, race clock and the 30 machines' blocks and progress
records byte for byte, and 1932 more (1000..2931) by checksum and race clock (`--beyond-states`: the recomp's
traceStates covered 699..1000).

```
simrun --snapshot RUN/snap-before-1L --rows f2.rows --to 1000 --trace native.csv --body native \
       --symbols bundle-v065b/symbols.json
simcompare.py RUN/trace.csv native.csv
```

What stood between the pieces and the comparison, in the order the runs met it:

| Stop or difference | Cause | Fix |
|---|---|---|
| fault in fn_1_18784 at 0xFF5CA030, outside the arena | fn_1_17098's segment dispatch reaches fn_1_18FFC, which takes the pointers as `int` and converts them back (`SIM_P`); the window was not at a 4 GiB boundary, so a host pointer's low word was not its guest address | the window is aligned (`sim_mem.h`, "the window's alignment") |
| (the same dispatch, read with it) the second argument passed as a guest address | the decomp types it `u32`, and the handlers fn_1_19AE0, 1D0CC, 1DCD8, 1EBD4, 1B2A4, 1B010 read a host pointer | `[stage0]` site rows: the dispatch type takes `void *` |
| fn_1_7A6B4, fn_1_103030, fn_1_FA830 missing | StageCalc's and BackGroundCalc's callees in stop TUs, and the per-course call through .data 0x2ABAC | `[stage0]` seeds of the uncertain closure |
| fault in fn_1_6B48; the CPU pre-pass writing host bytes | harness names with no label had no place | `[stage0]` `global-places.tsv` |
| saved rbx overwritten in fn_1_266A8 | fn_1_2A2A4's quaternion local declared 12 bytes, written 16 | `[stage0]` site row |
| step 700, seat 0, strafe state +0x1EC and value +0x1F0 (a denormal natively, 0 in the recomp) | the step ran in the host's float mode, not FPSCR[NI]'s flush-to-zero and denormals-are-zero | `sim_step_with` enters stage 1's `ppc_fpenv_enter` |

**Speed** (`simrun --time 1`: steps back to back, no trace or compare in the timed part, single thread, clang 20.1.8
`-O2 -march=x86-64-v3` with the sim's rules (`-ffp-contract=off -fno-fast-math -frounding-math -fwrapv
-fno-strict-aliasing`), the big-endian arena, Linux under WSL2 on the owner's PC): a whole native step (every sim task,
the frame routine, the input ring, the stack switch) is a median of about 757,000 time stamp counter ticks
(223 us at the 3.394 GHz the recomp's probe converts with) over steps 700..999. The recomp's probe
(`debug.taskTimers`, the same counter) times only fn_1_850C4 (CarUpdate) and the 30 calls of fn_1_C4ABC (CPU driver)
a step; natively the same calls (`SIM_TASK_TIMERS`) take 372,000 ticks a step against the recomp's 3,931,000 (10.6x),
or 2,986,000 without the part the recomp spends in CoreTiming::Advance inside the calls (8.0x): CarUpdate 7.8x
(7.6x), the CPU driver 31x (11x). The recomp ran with its trace, state trace and probe on, dual-core, playing back.

## Choosing races by coverage (2026-11-13, branch `native/sim-finish`)

A coverage build (`build.sh` with `SIM_COVERAGE=1`) and `../tools/covered.py` say what a native run executed. With
the 54 rule rows in the tree (`gen_tree.sh`; the first comparison's tree had none), f2 alone reaches 84 of the 116
call places of the rows' C, 133 of the step closure's 403 functions, 16 of the uncertain closure's 118, none of the
frame (176), ghost (153) or setup (161) closures, and 2525 of 18630 branch directions. The races added, each
because it reaches code f2 does not:

| Race (recomp run) | Why | Native against the recomp |
|---|---|---|
| story38-1 (Lightning, hazard) `nsim-h38-1`, `nsim-h38b-1` | the hazards (fn_1_DFBBC, E07B8, E3C38), the scenery step: 142 functions and 975 branch directions more | 0 differing steps: 699..999 and 999..1099 by state, to 5751 by checksum and clock |
| story37-1 `nsim-h37-1` | hazard course 37 | 0 differing steps: 699..999 by state, to 2784 |
| story41-1 `nsim-h41-1`, `-h41d-1`, `-h41e-1` | course 41's moving scenery (mdlload.c), the segment handler fn_1_1EBD4, stcoli's object colliders: 37 functions more | 0 differing steps (699..999, 841..849, 954..959 by state, to 2254) once the presentation's race state is in the step (below); it first differed at step 955 |
| rollback: f2 every 8 steps (279), story38 every 5 (951) | the restore and the window run again as one frame (`simrun --rollback`) | 0 differing steps in the re-runs |

**Story41's step 955 was the presentation writing race state.** The per-viewport background pass (presentation
manager list 10: fn_1_9A7BC, then fn_1_9AD88, fn_1_9CC6C: fn_1_9C724 records the viewport's slot and its camera's
machine in .data 0x2A7E0 +0x60 / +0x5C, then fn_1_9BBE4 calls fn_1_9AF80(object, 1, 0) for every animated object)
starts a triggered animation (frame[slot] from -1 to 0 when the followed machine is inside the trigger,
fn_1_1FB80) and writes the animation into the object's position, rotation and scale: the colliders the step's
fn_1_15578 meets. On course 41 two gates close (objects at .heap 0x80A491E0 and 0x80A49460, x from -60 and 60 to
-10.88 and 10.88); the recomp starts them in frame 842, the native step never does, and seat 7 (the camera's machine)
passes where the recomp's meets the closed gate at step 955. Checked: natively from the recomp's own state before
step 955 the steps 955..960 are equal; fn_1_25A14's recompiled body on the native memory finds no contact either
(`fncheck`); the native step from the recomp's state before 842 leaves the frame at -1 where the recomp's frame
has 0. The same pass sets bit 0x800000 ("drawn") on the objects. `sim_race_step` now makes that part of the pass
(`view_pass` in `sim_frame.c`: fn_1_9AF80(object, 1, 0) for each animated object, once a displayed frame, for the
one viewport the presentation last set up); `sim_frame_site` does not, since its caller runs the game's own
presentation. Open: more than one viewport (fn_1_9C724 per viewport), and the pass depends on which machine each
viewport's camera follows, so two players watching different machines would not agree on course 41. Online play
already avoids it by its course list: the protocol's `CoursePool.Default` (the vote's and every lobby's courses) leaves
out 37, 38 and 41 by this rule ("on 41 each game would close the gates for its own racer"), and the handbook's
port-traps section 5 gives the test a course must pass (no instance with flag 0x40000 or an animator whose scene
object has a collider; one viewport). The core does nothing else to make the pass agree; the core itself still takes
37 to 45 in a match (files_match.cpp `COURSES`), but since exacthaz (2026-11-16) refuses 41 for the two kinds that
run steps again: a race over the relay and a practice (files_match.cpp `RollbackCourse`, with a log line), and the
scrubber is off on 41 (frame.cpp). The rule is the facts' `DRAWING_FEEDS_STEP` (`fzgx::DrawingFeedsStep`,
`SIM_DRAWING_FEEDS_STEP`, memmap `DRAWING_FEEDS_STEP`). Measured with a practice recording on each course, played
back with a rollback forced every frame (depth 1-20, worker off): 37 and 38 0 of 4539 steps differ, 41 1852 of 2393
from step 541; a straight race on 41 (Solo, a replay without the scrubber) still depends on the camera only. A rollback
re-run makes the pass once for its whole window (as the recomp's presentation does once a displayed frame), so a
native rollback on story41 differs from the recomp's plain playback from step 1383; its reference would be a recomp
run with the same rollbacks.

With the four races (f2, story38, story37, story41) the rows' C reaches 87 of 116 call places (23 functions never
run: the grid, mode, rolling start, mines preload, CPU seed, generator rows), the step closure 195 of 403, the
uncertain closure 54 of 131, frame 1 of 176, ghost 1 of 153, setup 0 of 161, and 4014 of 18734 branch directions
(f2 alone: 133, 16, 0, 0, 0 and 2525).

**Speed against the recomp** (`SIM_TASK_TIMERS`, the probe's counter, f2 steps 700..999): CarUpdate 99.1 us a step
natively (347,000 ticks) against the recomp's 2,720,000 without CoreTiming::Advance (7.8x), the CPU driver's 30
calls 12.9 us (45,000) against 379,000 (8.4x). The whole native step: median 247..269 us (864,000..941,000 ticks).
The probe times no whole recomp step (only those calls; CarCalc is not seen at the manager's call site), so the
whole-step ratio is at least 3.6x (the two timed calls alone against the whole native step) and about 8x if the
rest is like them; a probe hook around the simulation manager's call (fn_1_37AA8 at 0x37C14) would measure it.

**The whole recomp step (2026-11-13)**: the rollback log's `last_us` (port/core, commits f89c6a7 and caffa00) times
the game's code from a frame's last network hook to the image's host call right after the simulation manager's call
(sites_hfr.py's plan, main.rel 0x37C18): the frame's last step and the frame routine's tail. A test runner of the
0.6.5 parts with only that column added (`runner-nsp2`, a test build), f2 played back (run `nsim-sp2-1`: 2932 of 2932
steps equal to the recording; dual-core, the probe and its task timers on as replay-check sets them, no rollback, so
no undo log): **median 2,692 us a step** over steps 700..999 (p10 2,175, p90 3,561). The native step on the same steps,
run straight after (`simrun --time 1`, build n24): **median 232 and 236 us** in two runs. **11.5x.** The recomp's
figure includes the presentation tasks of a frame's last step (sound, effects, cameras, Check/Face, shadows, results,
rumble) and the frame routine's tail, which the native step leaves to the presentation; of it, CarUpdate is 793 us
and the CPU driver's calls 459 us a field (the probe's timers in the same run).

**A mode race (2026-11-14): Death Race, 0 differing steps.** `simrun --mode REPLAY` (`../tools/simmode.cpp`) runs
port/core's own mode interpreter at HOST_MODE over the arena. Death Race (`v065-death-race-meteor`, course 32, 30
machines; recomp run `nsim-dr1-1`, dump before step 700): **0 differing steps over 699..2127** (the 301 steps
699..999 by checksum, race clock and the 30 machines' state, 1128 more by checksum and race clock), the mode engine
called on each of the 1428 steps (build n33, tree r20). It took three fixes of our layer:

- the effects' random generator fn_1_584AC as a seed of stage 0's uncertain closure (a machine meeting a mine or an
  obstacle draws from it, fn_1_694A4);
- **integer division** (a compiler/platform class): x86's idiv traps on a divisor of 0 and on the least int by -1,
  where the console's divw gives a value (-1 for a negative dividend, else 0; divwu 0) and MWCC's remainder (divw,
  mullw, subf) the dividend. Step 721 met `ai->lane % (prog->unk_88 - 1)` with unk_88 == 1 in fn_1_C4ABC (retail
  0xC5680). Stage 1 has ppc_divw/divwu/modw/modwu; stage 0 sends every 32-bit / and % by a non-constant through
  them (41 places; diffcheck class `div`). A trap now reports itself as one (sim_os_posix.c);
- **a function passed where the definition takes an integer** (a task's callback to fn_1_3F8C, fn_1_4010,
  fn_80013428): the signature rule wrapped it in SIM_A and the memory rule stopped at the race's end (bg_win's
  fn_1_15E688); where a declaration had the callback as a function pointer it was not converted at all and the
  definition read the host pointer's low half. It is now SIM_FA, the retail code address (54 places).

That recording does not play on 0.6.5 as recorded (2118 of 2128 steps differ from it, the first at step 3); it is
still a valid comparison, since the oracle is the recomp's run on the same inputs, not the recording.

**The phase machine (2026-11-14).** The step's tail runs the game's own fn_1_36B10 between two steps, as the frame
does: the phase change, then the phase's update (the countdown's fn_1_39C60, the race's fn_1_3A330 with the timed
rule's timer, R+0xA8 and the race-over test). It replaced a copy of fn_1_3A330's race-over call alone; f2, story41-1
and the death race stay at 0. The guard now stops only on a phase other than the countdown (0x28) or the race
(0x29), a change to the results, and rule 0x800000.

**The rolling start (2026-11-14): 0 differing steps.** `v065-rolling-c33` (0.6.5's rolling start, mode "Rolling
rails", course 33, 30 machines; recomp run `nsim-ro1-1`, dump before step 100, states 99..400) under `simrun --mode`:
**0 differing steps over 99..3668** (the 301 steps 99..399 by checksum, race clock and the 30 machines' state, 3269
more by checksum and race clock), the countdown, the change to the race at step 362 and the race (build n43, tree
r22). The countdown and the race's start reach the SDK and the presentation in places `sim_sdk.c` now answers: the
start monitors' ARAM request (dropped), the music cue, the text driver's reset, OSGetTime (the race block's last
frame time, R+0x14A0: no step reads the clock words), OSIsThreadTerminated (the monitors' decoder thread, exited in
every recomp dump read; OSCancelThread stops) and DVDGetDriveStatus (idle). A second recomp run with the dump at step 440
(`nsim-ro2-1`, its trace identical to `nsim-ro1-1`'s) gives 0 differing steps natively over 439..3668 (439..699 by
state). The game heap's lists (pool table .sbss 0x801A6744, the free and used lists of each pool) after step 440,
native from the dump before step 100 against the recomp: pools 0-3 and 5 are the same block for block, pool 1 with
the four blocks the race's start frees (the monitors' buffers, fn_1_106B68). Pool 4 differs: the recomp allocates and
frees there between steps 100 and 440 and the native run does not (the native pool 4 is unchanged from step 100).
Pool 4 is the face board's own heap (256 KiB at 0x81235FA0, rollback-state.tsv `face-board-heap`): the new blocks
hold texture register lists (BP 0x81/0x85/0x89/0x95 words) and are listed in the face board's tables at
0x81235E60 and 0x81235F00, which .bss 0x7ACDC and 0x7ACE0 (`face-board-variables`) point at. face.c loads and frees
the top six's portrait models in the drawing pass (the Face task fn_1_D2404, a presentation task the walk skips), so
it is the presentation's; the native steps 100..440 left the pool as it was.

**The mode engine's float mode.** port/core's mode interpreter sets the host's MXCSR itself: `FloatControl`
(`port/core/src/mode.cpp`) puts 0x1F80 (round to nearest, denormals kept, every exception masked) around `mode::Run`
and `mode::GameStart` and restores the caller's after. The recomp's host call (`core.cpp` ModeCall) and `simmode.cpp`
both enter through `mode::Step`, so the engine computes in the same mode on both sides whatever the caller's
(the sim's 0x9FC0 flush-to-zero, or whatever the recomp's runtime has set); what Step does outside it (`hud::ShowFault`, the
block's reads) is integer only. Its library calls are exact ones (floor, ceil, round, trunc, fmod, lround). The
recomp builds port/core with MSVC's /fp:precise (no contraction), the sim with clang's -ffp-contract=off.

**m102 (2026-11-14): 0 differing steps.** The 0.5.x relay race m102 (5 machines, course 14; recomp run
`nsim-m102b-1`, dump before step 700): 0 differing steps over 699..5138 (699..999 by state) once the animation
pass's triggered start fn_1_9ADCC (burner.c) is a seed of the uncertain closure (build n44, tree r23).

**The results phase: no recording reaches it.** In every recording compared (f2, story37/38/41, m102, the Death
Race, the rolling start) the rows end before the phase machine changes to the results: the guard never stops, and the
recomp's playback runs 5 or 6 steps past the last row (f2's trace to 2936, m102's to 5144), not into the results. A
comparison needs a recomp run that goes on into the results with known inputs (the playback continued with neutral
pads, say) and the same inputs on the native side.

**Past the recording into the results (2026-11-14): runs, not compared to the recomp.** f2 (`nsim-a1-1`'s dump before
step 700) run natively on its rows and then 6000 steps of all-zero records (`simrun --pad 6000`, the core's NEUTRAL):
steps 700..8931 run with no stop (build n59, tree r28). What happens, in order (`simrun --flow 1` prints it):

- all 30 machines have finished by step 2225 (the earlier note that 29 CPUs were still racing at the recording's
  end was wrong: they finish between steps 2000 and 2225, inside the recording);
- step 2225: the race-over test (sim_seat.c) says "over" (END_OVER). It needs the host's END_OFFICIAL: simrun now
  writes it before each step as the core's lockstep playback does (OfficialSteps(step + 1), frame.cpp, and clears
  END_ASKED). Before, the arena kept the dump's value (701), the test asked on every frame and the race never ended;
- step 2681: fn_1_3A330 asks for the results (phase 0x2A) once the finish sequence is done; from step 2682 the phase
  is 0x2A (race_result), rule word 0x0C104000 -> 0x0C005000 (0x1000 the results, 0x100000 cleared). The recomp's own
  log of that run says the same moment: "playback: results: the recording's, before step 2683";
- the results phase then idles to the end of the run: its update (fn_1_3B7D4) waits for the results screen's menu
  (.bss 0x26B14, set by fn_1_320A4 from the results screen, GameResultCtrl, a presentation task the walk skips) and a
  choice (.bss 0x25BEA/0x25BEC). The machines keep driving (all 30 move in every step) and the race clock keeps
  counting (phase >= 0x29: fn_1_37AA8 at 0x37BAC), 8568 at step 8931; each machine's times stay as at its finish.

Sanity checks (no recomp reference past 2931): ranks are 0..29, each the place by finish time; every machine
finished; each machine's rank, laps, finish and best-lap times are unchanged from its finishing step to 8931; the race
clock at each machine's finishing step less its finish frames is 2 for all 30; **the native results equal the
recording's own results block (FZRS) field for field** (30 racers: rank, finished, out, laps, time, best lap). No
memory-rule stop. Steps 2682..2931 (the results' first 250 steps) are inside the recomp trace: 0 differing steps by
checksum and race clock, but that check is weak here (a run without the results phase gave 0 too: the checksum
covers machine blocks and progress records, which the change of phase does not touch).

What it took (each MISSING or memory-rule stop in turn):

| Stop | What | Change |
|---|---|---|
| the race never over | END_OFFICIAL stale | simrun writes the host's official steps |
| fn_1_A1588, ADXT_Stop | music at the race's end (fn_1_2DF98) | OUT stand-ins (sim_sdk.c) |
| store of fn_1_4E60 | the screen fade's task (alloc.c) on the game manager .bss 0x5100 | `[stage0]` seeds fn_1_4E60, fn_1_4DE0 |
| call to fn_1_3AEC4 | the phase table's race exit, results init and update | `[stage0]` frame seeds 0x3AEC4, 0x3B11C, 0x3B7D4 |
| store of fn_1_EE44 (a data stub) | the results' views register camera tasks (fn_1_5370) | mklink gives every stub named by its retail address a function-table row (sim_fn_stub_rows); a call through it still stops with the name |
| fn_1_A0C68 | sound channels stop | OUT stand-in |
| fn_1_14A17C | the results screen's words reset (sel_static_disp.c) | `[stage0]` seed (stores only) |
| SIGetType | the rumble's stop (PADControlAllMotors) | OUT stand-ins SIGetType (8, no response), SISetCommand, SITransferCommands |
| fault in fn_1_4DE0 | fn_1_426C calls a task's end callback with the object as a guest address | `[stage0]` site rows: the callback takes `void *` (asm 0x42CC: r3 = node +4) |
| fn_1_485A8 | results pictures (bitmap.c) | `[stage0]` seed of the query; OUT stand-ins for the load fn_1_48004 and free fn_1_4811C |

`frame_flow_guard` now runs the countdown, the race and the results (0x28..0x2B); any other phase, a change back to an
earlier phase, or rule 0x800000 still stops. `sim_race_handed_back()` (.bss 0x25BA0, set by every way out of the race)
ends the race: sim_race_step stops on a step after it, simrun stops cleanly at it.

**Not done / open:**
- the hand-back itself is not reached natively: the results' menu comes from the results screen (presentation), so
  no native run gets a choice; `sim_race_handed_back` and simrun's clean stop are unexercised;
- fail_result (0x2B, the time-limit end) is let through by the guard but its init and update (fn_1_3CDB0, 3CE94) are
  not in the set: it would stop MISSING;
- the arena differs from what the recomp would hold where the OUT stand-ins skip game memory: sound.c's music and
  channel words, bitmap.c's table and the heap blocks its loads would take; the fade's task sits on the game manager,
  which the native step does not walk, so the fade never completes natively;
- **a comparison** needs a recomp run that continues into the results with known inputs: a playback of f2 (or any
  recording) that goes on past its last row with neutral pads (the core's NEUTRAL) for some thousands of steps, with
  traceStates over the results' first steps and a dump after, against `simrun --pad N` on the same dump; plus a whole
  arena diff (ramdiff.py) to see the OUT differences above.

The six compared races (f2, story37/38/41, m102, the Death Race, the rolling start) stay at 0 differing steps over
their whole recordings on build n59.

**Not done:** the results phase's comparison (above), a ghost (the ghost closure and its 20 unplaced
.bss globals), the loader route (native race setup). ARAM stays outside the arena (stage 3a: 16 MiB beside it);
ARQPostRequest drops the start monitors' picture request (the countdown's, `sim_sdk.c`) and stops on any other.

## The demo race (2026-11-14, branch `native/demo-race`)

The race behind the start menu (scratchpad `menu-demo/SPEC.md`, "The demo race"): one course (Big Blue, course 16,
first), 30 machines, unlimited laps, seat 0 the player's own machine driven by its CPU, never out, a race that never
ends. **It needs no new rule and no mode engine: it is the game's own Practice free run**, which our mode word
`laps 0` (the Practice mode's `laps lap_count` at its default 0, "unlimited") already sets up, plus the core's "the AI
drives" record for seat 0. `sim_demo.h` / `sim_demo.c` hold the words and a check; `simrun --demo 1` runs it.

**The rules and where each comes from** [code]:

| What the spec asks | How | Where |
|---|---|---|
| unlimited laps, no finish | race block +16 laps 0, +20 race type 3 (what files_match.cpp writes for `laps 0`); the set-up `fn_1_36330` (0x3683C) then ORs **0x04008050** into the rule word for type 3: **0x40 no finish** (the finish test at 0x852B0 skips every machine; with laps 0 alone, P+0x118 >= R+0x4 would finish every machine at once) | `sim_demo_race_block` |
| seat 0 never out; the others "as the game does" | the same 0x04008050: **0x8000 Restore** for every machine (race map flow 4.5: off the course 180 steps, a breakdown in contact or on a strip 270, then back on the course with at least half energy); and race block **+304 flow 1** (the game's own out verdict, `sim_img_out(m, 1)`, which keeps Restore's machines in). A block with flow 0 (the recordings made before the word, f2 among them) keeps the image's old rule: a machine that explodes or falls is retired (flags2 0x90, sim_seat.c "uniform") whatever Restore says. f2's block met it: seat 0 destroyed in contact at step 78762 and retired. So the demo writes flow 1, as every current race (port/core practice and relay: FLOW_GAME_OUT) | `sim_demo_race_block` |
| the race never ends | 0x40 (nobody finishes, so `raceend.py`'s test never has a first finish) and Restore with flow 1 (seat 0 is never out, so "every player seat done" never holds); **0x04000000 no time limit** (the race-over test's 99-minute end at clock > 0x57030 is not taken) | the set-up's own bits |
| seat 0 CPU-driven | its control record `{0, 0x80, 0, 0, 0, 0}` every step: "the AI drives" (sim_seat.c `player_inputs` returns before writing any control), so the seat keeps the controls of the CPU driver the stand-in handed it to (fn_1_8D894, once) | `sim_demo_record` |
| the camera follows it | the stand-in seat (FZSI +4) is 0 and the seat routine writes it into viewport 0's camera record (.bss 0xF6C +2) every step | nothing to do (keep the D-pad off the game's pad, below) |

`sim_demo_check()` after a step returns a reason when the demo is not what it should be (phase not 0x28/0x29 or a
change to another asked for, a free-run bit lost or time over, the image's END_OVER, the hand-back started, a machine
finished, seat 0 retired, timed out or out by the verdict): a watchdog for the joined program.

**Run natively (build dm4, tree r28, x86-64-v3, Linux under WSL2).** The f2 dump before step 700 (`nsim-a1-1`: course
16, 30 machines, a 1-lap race) made the free run the race block sets up (`simrun --demo 1`: the block's demo words,
R+4 = 0, R+5 = 3, .data 0x5B7C = 3, rule word |= 0x04008050: 0x0C104000 -> 0x0C10C050; what fn_1_3ED8C, fn_1_3EF8C
and fn_1_36330 write for type 3; nothing else of the set-up reads the laps or the type for a race under way), seat 0
"the AI drives" from step 700:

```
simrun --snapshot RUN/nsim-a1-1/snap-before-1L --rows f2.rows --to 380000 --pad 378000 --demo 1 --states-every 1000 \
       --trace native.csv --body native --symbols bundle-v065b/symbols.json
```

- **steps 700..379999 (379,300 steps, 105 minutes of race) with no stop**: no MISSING, no memory-rule stop, no fault,
  and `sim_demo_check` held after every step; 170 s wall (447 us a step with the trace);
- **the race never ended**: phase 0x29 throughout, rule word 0x0C10C050 throughout, no machine finished, END_OVER 0;
- **laps**: seat 0 262 laps (1,300..1,800 steps a lap; best 0'20"761), the field 248..263; the stock count (f2: 1) is long passed. Lap counting (`fn_1_8A1B4` 0x8B044) clamps P+0x11C to 10000, about 70 hours
  of Big Blue: not a limit for a menu;
- **the race clock's top**: `fn_1_37AA8` stops the clock at 0x57E40 (360,000 steps, 100 minutes; here at step 360,363).
  The race goes on unchanged (laps counted, restores, CPUs driving, 30 of 30 moving in every 3,600-step line); only
  the times stop: race time P+0x1D8 stays at 99'59"999 (its own cap) and lap times stop counting. Nothing ends there,
  and the 99-minute end (0x57030) is off by 0x04000000. **A menu left running for hours** sees a frozen clock on the
  HUD (if it draws the timer); restarting the demo race every so often (e.g. at a course change) avoids it;
- **seat 0 stays in**: 26 restores of seat 0 (6 off the course, 1 destroyed in contact at step 78761: restored this
  time, with flow 1), never retired;
- **the others as the game's free run does**: 481 restores in all (52 off the course, 1 destroyed, the rest breakdowns
  in contact or on a strip), each back on the course after 180 or 270 steps with at least half energy; 0 retired, 0 finished.

No new function was reached that needed a seed: the restore (fn_1_2BF8C's gate, fn_1_22F90, fn_1_8A190) and everything
else the long run met was already in the sim set.

**Not checked:** no recomp reference (the spec asks no exactness for the demo; a recomp free-run dump of course 16 with
30 machines would be the reference, and the joined program's own set-up from the race block is the real start, not
the made-over f2 snapshot); the HUD in race type 3 (no FINAL LAP banner, `fn_1_327F8`; the lap counter `fn_1_CC280`
with lap count 0) is the presentation's.

### The recipe for the joined program (port/native/app, branch native/app)

0. **The library**: merge `native/demo-race` (sim_demo.c in build.sh's SIM_SRC, so `objs.txt` carries it into
   app/build.sh's link); include `sim_demo.h`.
1. **The race block** (app_main.c): after the block is in the arena (today `--race-from` f2's `.win`, later
   `app_race_block` from the launch file) and before the title is asked for, in demo mode:
   `sim_demo_race_block();` (laps 0, race type 3, Restore 1, flow 1; course 16, the 29 opponents, CPU level, seeds and
   grid stay the block's: f2's block is course 16 with 29 opponents already). `app_direct.c` then needs no change:
   `set_up` reads laps 0 (so it neither sets 0x04000000 nor clears 0x20000), calls `fn_1_3EF8C(3)` and
   `fn_1_3FCB0(0x8000)`, and `fn_1_3ED8C(0, 0, 1, 16, 1, 30, 0)`; MD_GAME's start `fn_1_36330` makes the rule word.
2. **The inputs** (app_step.c `app_step_site`): a demo session is a playback with no rows that never ends. Where the
   code tests `s_rows` for the session start and the gate, test `s_rows || s_demo`; in the running branch, instead of
   the rows' bounds check (which exits past the last row) and their copy, write seat 0's record:
   ```c
   if (s_demo) {
       sim_demo_record(app_g(SIM_INPUTS + ((step & 1023u) * 30u + SIM_DEMO_SEAT) * SIM_INPUT_SLOT));
   } else { /* the rows, as now */ }
   ```
   then the END_OFFICIAL / FINAL_STEPS words as now (the race-over test reads END_OFFICIAL).
3. **The watchdog** (after `sim_frame_site`, while CTL_RUNNING): `const char *why = sim_demo_check();` and on a
   reason, log it and let the menu start the race again (or stop loudly while testing). It never fired in the
   379,300-step run.
4. **The pad**: keep the game's PADStatus at rest during the demo (app_pad.c: port 0 connected, no buttons). The menu
   reads SDL itself. The image's stand-in seat switch (sim_seat.c: D-pad left/right, PAD_RAW bits 1 and 2) would
   otherwise move the driven and followed seat off seat 0, and any button state would go into the race.
5. **No mode engine** is needed: nothing of the demo runs per step outside the game's code. (A mode file saying the
   same is one line, `laps 0;`; files_match.cpp turns it into exactly the block words above.)

## Checks (2026-11-13, tree `s0/final` at decomp 5ccb4540, stage 1 at 043508f)

- **Both targets build**: 933 units, 921 compile on each; 12 do not against stage 1's real headers (stage 0's
  work: `fn_8006EFB4`, `fn_8006F3E4`, `fn_8006F5C4`, `fn_1_E1408`, `camera_update_state`, `fn_1_A888`, `fn_1_83CB0`,
  `fn_1_8B9B8`, `fn_1_18F28`, `fn_1_1EBD4`, `fn_1_28184`, `fn_1_2BF8C`). 280 function stubs (277 on AArch64), 846 data
  stubs, 357 data symbols defined twice, 935 rows in the function table.
  **Since then (checked 2026-11-14, tree r22 at 5ccb4540): all 1030 units compile on both targets.** The 12 were
  calls into stage 1's hand-written matrix and vector routines whose decomp C passes other arguments than the asm,
  and `site-overrides.tsv` (commit d2c5ea68, stage 1's boundary resolutions 1-8) corrects each against the asm. By
  class, and by whether a compared race (f2, story37/38/41, the Death Race, the rolling start; coverage build c44)
  reaches the corrected call:

  | Unit | Class (the row's reason) | Reached |
  |---|---|---|
  | `fn_1_83CB0` | register-riding argument: DC6C reads r3 only | yes: proven |
  | `fn_1_8B9B8` | register-riding argument: acos (D46C) reads f1, D6FC's result | yes: proven |
  | `fn_1_18F28` | register-riding argument: DBE4 reads no argument | yes: proven |
  | `fn_1_1EBD4` | float/pointer argument order: D5F0 is (src r3, dst r4, len f1) | yes: proven |
  | `fn_1_2BF8C` | float-as-void: values held from void calls (D5A4, DD48); its own f1 never read (a conflicting declaration) | yes: every corrected call reached, proven |
  | `fn_1_28184` | float/pointer argument order (D5F0) | partly: the function runs, the D5F0 calls do not: compiles, unproven |
  | `fn_8006EFB4` | register-riding argument (D8D8 reads r3 only); its declaration in camera's fn_1_90E0 (f32 return, argument order) | no: compiles, unproven |
  | `fn_8006F3E4`, `fn_8006F5C4`, `fn_1_A888` | register-riding argument: DAEC reads no argument (fn_1_A888's float return in fn_1_90E0's declaration) | no: compiles, unproven |
  | `fn_1_E1408` | float/pointer argument order (D5F0) | no: compiles, unproven |
  | `camera_update_state` | register-riding argument: DBAC's r3 is the previous call's result | no: compiles, unproven (the camera is the presentation's; the menu demo's free camera will reach it) |
- **The snapshot gives the recomp's checksum**: the 0.1.0 recording `f2-v010-ctlw2` (30 machines, 29 CPUs, course
  16) played on the released 0.6.5 parts (build v065b, 2932 of 2932 steps equal to the recording). The arena loaded
  from the dump before step 700 has checksum `edb90268`, the recomp's for step 699, and the same 30 machines' blocks
  and progress records, byte for byte.
- **The comparison catches a break at the right step and field**: with the reference body the 301 steps 699..999
  compare equal (the checksum computed natively on the arena equals the recomp's at every step). Broken on purpose:
  `--break 850:7:0x7C:0x1` (one bit of seat 7's position x) is reported at step 850, seat 7, block +0x07C,
  `position.x`, in the checksum; `--break 912:29:0x630:0x100` at step 912, seat 29, progress +0x010, the track
  frame's [1][0].

## What stage 0 and stage 1 must give

**Stage 0 (the generator):**
1. The memory rule ("What the generator emits", items 1-9), and `const int portable_memory_rule = 1;` in the tree
   once it holds.
2. The 12 units that do not compile against stage 1's headers (above).
3. Globals: no definitions (the 357 symbols defined twice are the per-function units each defining their TU's
   globals); each a `SIM_G` / `SIM_REL` place instead.
4. **Signatures** (`tables/signatures.tsv`, 179 rows; 151 of functions the tree defines): proposed rule. The
   defining unit's prototype wins (it is matched C: retail's register use is its), and every caller is compiled
   against it: a unit's own differing declaration is dropped and its arguments converted. A pointer in one
   declaration and a 32-bit integer in another is a guest address both ways (item 8: `SIM_P` / `SIM_A`). A call
   through `f()` with a float argument is made through the prototype (x86-64 would otherwise pass a double where the
   callee reads a single). Where the definition is stage 1's, stage 1's header wins. A caller that passes fewer
   float arguments than the definition reads (an argument riding in a register from earlier code)
   is not mechanical: one row per call site with the value retail had in that register, decided from the caller's
   assembly, kept in the generator's names layer. 36 rows have a float disagreement of some kind; each needs a look.
5. **Address-taken** (`tables/address-taken.tsv`, 60): every function the tree defines is in the function table
   (935 rows), so any native address in memory maps back. Of the 60, the draw manager's tasks that `fn_1_30054`
   registers (`fn_1_3F7A0`, `3F8EC`, `78EBC`, `7E9C4`, `9A7BC`, `E38D4`, `E39F0`, `E95B4`, `F78AC`, `F78D8`), the
   HUD drawers in `.rodata 0x5A68` and the loader's DVD callbacks are not the step's; the step's own lists hold only
   the tasks in the table above. Open: the scenery objects' handlers that `fn_1_82C70` (bg_cas) and `fn_1_154708`
   (bg_tow) take the address of: BackGroundCalc's per-object dispatch may call them in a step. Settle it the same
   way as the task lists: read the object list's handler words out of a snapshot (as `tasks.py` does) and add the
   ones a race registers to the sim set.

**Stage 1 (`ppc/`):**
1. Memory reads and writes through `sim_mem.h` (the `PPC_PTR` reads, the locked cache's `ppc_lc_t` members), with
   `PPC_PTR(T, 0)` giving NULL; its harness then keeps both memories big-endian and drops the field-size map.
2. The game's heap allocator `fn_80023D00` (asm-only) if any step allocates (none of the step's tasks seen so far).

## Watching after the finish (2026-11-17, native/afterfinish)

The image's spectator routines are C now (`sim_rules_spectate.c`): `spectate` and `spechud` after a frame's steps
(app_step.c, the core's races only: never the demo behind the menu), `specstep` before every step's walk and
`specwatch` at the walk's list 20 (sim_frame.c). Current truth: handbook/race-map.md "After the finish: watching".

**Deviation from the recomp, on purpose:** `speccontrols` (the image's own pad routine, which a recomp practice's
watcher used) is not ported. The core's spectator controls (spectator_frame.cpp, Role::KnockedOut) take the pad in a
practice too (LiveRole; practice_session.cpp calls SpectatorFrame and keeps D-pad left/right from its save and load
while the racer watches), so a replay, a relay race and a practice have one set of controls. Second addition:
`racing_again` (a practice rewound to before the finish gets its chase camera back; the image's out count stayed at
180 for the rest of the race).

**Kept as the recomp (the owner, 2026-11-16):** a plain Solo race shows its results 8 s after the finish and never
reaches watching; only a relay race with players still racing and a mode with `race_waits everyone` do.

**Proof:** a 30-seat practice with a waiting test mode, the AI on seat 0 (Linux, headless): finish at step 2304,
watching from 3038 (734 steps), racer 21 first; D-pad right/left 20, 28, 20; down to chase views 2 and 3 and the
course's cameras; X the leader. Trace and states byte-equal across three runs: never watched (`APP_NO_SPECTATE=1`),
watched, watched with those presses. From the menu (script: Solo, Practice, the mode, START): the observer's parts
told for 884 frames.

**Open:** the rewind case of `racing_again` was not run (no scripted pause in this work); the watcher's pace behind
live online (Host::SetPace is empty natively); a watcher in a race from a launch file has no observer parts (the
overlay is the menu's). (First person for a watched racer: done, the next section.)

## First person for the racer watched (2026-11-17, native/fpvwatch)

The owner: "The FPV view when spectating shows the machine inside." In first person (the chase camera's view 0) the
game hides the machine the camera sits in with the car's near-camera fade `fn_1_86A2C` (and fades its burner,
`fn_1_9A0A8`, and fits its effects), and finds "the machine of this viewport" by the machine's viewport slot, +0x475.
`fn_1_83070` gives that slot to the humans' machines only: 0 to seat 0, -1 to every other seat, in every race of ours.
Natively only the view's change was ported (raceview.py's `vo_port`, `vo_bits`), so view 0 could be chosen for any
racer (a spectator's or a replay's FIRST PERSON kind) while the hiding still asked "is this seat 0?": the racer
watched was drawn around the camera, and seat 0's own machine was the one faded near the camera.

The fix is the image's own, the other 25 rows of raceview.py (`SLOT_READS`, `SLOT_CALLS`), now in
rule-sites-picture.tsv: each of those reads of +0x475 goes through `sim_rule_view_slot(machine, slot)` (the effects'
two calls of `fn_1_86634` through `sim_rule_view_seat(seat, slot)`; sim_rules_picture.c), which gives 0 for the racer
the cameras follow and 0xFF for the others in a race of ours, and the game's own byte in a plain start. The racer is
`followed()`, the read the place icons and the face board use: the local seat while racing, the racer watched after
the finish, when out, live and in a replay. Three reads of the slot in the same functions that are not about the view
(0x68C60, 0x6A814, 0x6A990) stay the game's, as in the image. Nothing is written and no camera is touched (the one
camera rule holds: the view is the game's own chase camera in view 0); +0x475 itself stays seat 0's (the checksum
covers it).

Proof (m283.fzrp, 7 players, recorded from seat 0, played from the Replays page; FIRST PERSON, then the next racer):
- Pictures, Windows RTX, hidden and muted through wincheck (copy 1400, seat 1 watched in first person): before
  (menu-dev's build ca36b8af) the watched machine's body fills the picture; after, the road ahead with the leader's
  machine and its 1ST icon drawn. Seat 0 in first person is the same before and after.
- Exactness, Linux headless, the scrubber's front edge held to 2 steps a frame in the game's frames
  (`APP_REPLAY_FRONT=off`, `bufferSteps` 2) so the steps run with the choice: seats 1, 2 and 3 watched in first
  person from step 365: "0 of 3326 front steps differed from the recording; 0 of 3324 steps run at the play
  position differed", "3690 of 3878 steps compared with the recording, 0 differed"; the same lines with nobody
  watched. land.sh's exact gate (the demo and three replays, trace and states byte-equal to the references) is
  the landing's own check of the races nobody watches.
- Not run: a live watch after the finish in first person (it takes the same reads: the chase record's racer).
