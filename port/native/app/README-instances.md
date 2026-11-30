# Each race its own object, and the Garage its own (design, 2026-11-15)

The owner: "I think each race as their own object would be the fix for this. The garage data belongs to the 'garage'
object as well in that sense." This note is the design. No code is changed by it. Written against native/dev
a8cb2ca0.

## The problem class

Three crashes on 2026-11-15 had one cause: state outlived the race it belonged to, or was used through a race it did
not belong to.

1. **The second online race.** Leaving a race's results starts the game's card save task. Its work lives in heap 1.
   The next title request rebuilt heap 1 under the running task. Fixed by putting the boot's state back after a race
   (16037dfb, `app_direct.c` next_race, "A race in this process starts as a fresh boot's").
2. **The Solo hand-back.** OSPanic "ArchiveFreeARC: Current work is already freed". The Garage stand's archives were
   recorded in the race's archive table (main.rel .bss, `lbl_1_bss_897AC`). `app_fresh_put_game` then put back a table
   that did not hold them, so they were freed twice (menu/README.md, "Route C"; fixed by `garage_drop` before the
   race).
3. **The Shop after the seamless course switch.** The stand, swap and thumbnail models were loaded by the game's loader
   while the OLD race was current. Their bytes were in presentation memory, which the cut copies into the new arena.
   Their archive entries stayed in the old race's table. The Shop's preview then freed them through the new race's
   table: OSPanic. The short-term fix (native/garage-switch) gives the menu's models back in `app_races_cut` before the
   cut.

Each fix closes one door. The class stays open because of how ownership works today:
- the generated code works on one global current game, `ppc_mem_bias` plus the `SIM_INST` section;
- the menu calls the game's loaders on whichever race is current at that moment;
- the menu keeps raw guest offsets (`uint32_t`). A guest offset means the same address in every arena, so a stale
  offset does not fault. It reads or frees the other race's bytes without any error.

The rule this design enforces: **a resource's storage, its bookkeeping and its owner have one lifetime.** Whatever
holds the bytes also holds the table entries that free them, and they die together.

## 1. The race instance object

### What one race owns

| Part | Where it is today | Per race today? |
|---|---|---|
| The arena: main memory 24 MiB, the data window, the locked cache, the sim's stack, the hardware page, the low page, the machine table's view | `sim_arena` (`sim_arena_open`, one 4 GiB window per race) | yes |
| The heaps (OSAlloc's array 0x801A6744, heap 0, the mode heap 1), the archive table (`lbl_1_bss_897AC`), the task manager, the card driver's entries and its tasks | inside main memory and main.rel .bss | yes, as bytes |
| The host's statics the game's run uses: the OS clock, alarms, interrupts, threads; VI; DVD (`s_cwd` is the current directory, plus the bounce buffer); AR/ARQ/AI and the DSP mail; the card's files and queue; CRI; the GX device (`gfx_dev.c` FIFO, PE, gather pipe); the demo and step words; the fresh copies; `sim_rel_section`, `sim_module_section`; `sim_gqr`; the tree's own host globals | the `SIM_INST` section (sim_inst.h), 145 KB, copied out and in by `run()` | yes |
| ARAM 16 MiB, the nax mixer and its delay lines, the CRI file buffer, the fresh boot's copies | host heap; their pointers are in `SIM_INST` | yes (freed by `app_races_free_state`) |
| The coroutine: its context on its own sim stack | `race.ctx` in app_races.c | yes |
| The sound voices | the race's mixer; only the shown race's output reaches the device | yes |
| Aurora's textures and EFB copies | one Aurora. Its main-memory base is moved at the cut (GX_AURORA_RAM_BASE, then all written) | shared, re-based |
| Run-ahead, rollback, the undo log, the board | the core (port/core): one session, only ever called by the shown race | shared, bound by convention |

### What sim_inst.h already gives

A race is `{arena, SIM_INST copy, ctx, phase}` (`app_races.c` `struct race`). `run(to)` saves the section, loads the
other one, and switches the bias and the stack. `make_background` boots a race from the disc and from the template
state (`app_races_template`). `free_race` frees the race's host buffers through its own state, then closes its
arena. Two fixed slots: `s_r[2]`.

### What is still global (from the code)

- **The current-instance pointers:** `ppc_mem_bias` (sim_mem.h) and `*app_arena` (app_main.c `s_arena`), switched by
  `run()`. (Since 2026-11-16 both are `__thread`, for the rollback worker, ~3% a step; since 2026-11-18 the whole
  `SIM_INST` section is thread-local too: ~/projects/inst-threads/DESIGN.md.)
- **The race table itself:** `app_races.c` `s_r[2]`, `s_shown`, `s_bg`, `s_dying`, `s_template`. The I/O job
  (`s_job`) allows one background race at a time.
- **The race flow:** `app_direct.c` `s_race_asked`, `s_menu_race`, `s_online_asked`, `s_race` (with the seat and id
  strings), `app_demo_on`, `app_demo_seed`, `s_demo_races`, `app_demo_course_next`. `s_demo_window` belongs to the
  process.
- **The core:** `app_core.cpp` `s_host` (ArenaHost: `Ram()` is `ppc_mem_bias + RAM`, asked for on each call),
  `s_started`, `s_menu_race`, `s_online`, `s_board`, `s_c`, `s_set_main` and `s_set_opponent`, and the core's own
  session (fzgx Init/Shutdown, undo log, page guard, run-ahead poses). Nothing records which race the session
  belongs to. It is only true by convention, because `app_race_background` keeps the background race out.
- **The presenter:** `gfx_dev.c` stream buffer (`s_out`), display-list cache (`s_dlc*`, emptied in `gfx_move_ram`),
  `s_dl_seen`, pending texture writes (`s_tw_*`, dropped in `gfx_move_ram`), and the GPU block's bump allocator
  (`s_wt_room`, in the top 2 MiB of presentation memory). In `gfx_aurora.c`: Aurora's one RAM base, its EFB copies
  and its texture cache. All of these are keyed by guest or host address.
- **The menu, which holds raw guest offsets into "the current race":**
  - `menu_pres.c` `P`: the five heap words, and `ours` and `game` for the swap. The presentation part's bytes are
    copied whole into the new arena at each cut (`app_races_cut`, 16 MiB).
  - `menu_garage.c` `G` (stand: car, record, parts, `G.common` = the race's `CAR_COMMON`, archive numbers in
    `car + 0x324`), `T` (thumbnail), `W` (swap: `W.objects` = the race's `CAR_OBJECTS`, `W.saved`, the burner nodes),
    and `car_copy` (the paint's texture address).
  - `menu_emblem.c` `U` (work areas, shells, the task in the race's display manager).
  - `menu_titleart.c` `A` (host-read files in our heap: no game bookkeeping).
- **Process services:** the sound device and its FIFO, the fade level (`app_sound_fade`), the disc
  (`app_the_disc`, read only), `sim_fntab` (the same in every race), the fault handler chain, input, the window.

### The object

`app_inst.h` / `app_inst.c` replaces `s_r[2]`. `app_races.c` keeps the policy: when to boot, when to cut. The switch
is the existing `run()` and the free is the existing `free_race`, generalised.

```c
typedef enum { INST_RACE, INST_GARAGE } inst_kind;
typedef struct inst {
    uint16_t id;          /* never reused in a process: 1, 2, 3, ... (log lines name it: "race #4") */
    uint16_t epoch;       /* +1 at each in-place reset of its memory (app_fresh_put_game, the title's fn_1_451C) */
    inst_kind kind;
    int phase;            /* booting, held, loading, ready, shown, dying (app_races.c's) */
    sim_arena arena;
    sim_ctx ctx;
    uint8_t *state;       /* its SIM_INST bytes while it does not run */
    int may_yield;        /* 1: its host work goes to the I/O thread and gives the thread back (a background race) */
    uint32_t lease_lo, lease_hi;   /* its zone of the shared presentation part (below), reset whole at its drop */
    uint64_t last_frame;  /* Aurora's frame count of the last picture that read it (free after it is drawn) */
} inst;

inst *inst_boot(inst_kind k);        /* arena + template state + ctx; boots on its own stack (background_main) */
void inst_run(inst *to);             /* run(): save, load, bias, gfx_background/app_race_background, ctx switch */
inst *inst_current(void);
void inst_reset_epoch(inst *i);      /* the in-place resets call it: every handle into its memory dies */
void inst_drop(inst *i);             /* the teardown contract, section 4; the arena and its host buffers freed whole */
```

The modules' per-race host buffers are freed through destructors that each module registers
(`inst_on_drop(app_sound_race_free)`), instead of the fixed list in `app_races_free_state`.

**The presentation part becomes one shared mapping.** Today each arena has its own 16 MiB at `SIM_ARENA_PRES`, and the
cut copies it. In the new design every instance's window maps the same pages there: Linux uses one `memfd_create`
mapped `MAP_SHARED|MAP_FIXED`. Windows uses one pagefile section: the window is reserved as two ranges around the hole
and `MapViewOfFileEx` is used at the hole, retrying as `sim_os_reserve` already does. The bytes are then the same at
the same guest address in every race and in the Garage instance, so Aurora can read them through any RAM base. The
cut's memcpy goes away. Main memory is not shared and stays one anonymous mapping per window, as the page guard needs
(ArenaHost::RamGuardable). No step reads the presentation part (menu_pres.h).

The shared part is split into zones. Each zone is an OS heap of the game's own kind, with its own five heap words,
entered with `pres_enter(zone)`:
- **menu** (owner: the process): `pres_take` blocks (the font atlas, GX blocks, the swap and fade keys, the title art);
- **garage** (owner: the Garage instance): everything the Garage loads;
- **lease k** (owner: race instance k, two or three slots): what the menu makes inside a race that dies with it (the
  emblem shells, the swap's pilot and burner records). It is reset whole at the race's drop.

The part grows from 16 MiB to 32 MiB (0x82000000..0x84000000 is free in the window). Because the part is shared, the
extra 16 MiB exists once, not once per race. The GPU block (`SIM_ARENA_PRES_GPU`) stays at the part's top, and the range Aurora reads as main memory (gfx_aurora.c, GX_AURORA_MEM_WRITTEN's size) grows with it.

## 2. The Garage object

### The options

| | (a) A Garage instance | (b) A host-side loader | (c) Borrow from the race, give back |
|---|---|---|---|
| What it is | A small game instance (its own arena, booted as the background race is) that runs only the game's loaders. Everything it loads goes into the garage zone of the shared part. The shown race draws it from there with the game's own draw calls, as today. | The models read from the disc's GMA/TPL by host code, building the car objects and parts records the game's draws read | Today's design plus a give-back at every cut, hand-back and reset (the short-term fix, generalised) |
| Game code | the game's own loaders, unchanged | a second version of fn_1_80CC4, fn_1_14DB48, fn_1_818BC and the texture objects: **against the rules** (no hand-written game code, never a second version) | the game's own |
| Removes the class | yes: the menu never writes a race's heaps, archive table or .bss. The Garage's bookkeeping lives in its own .bss. | yes, if done | no: every new feature must remember its give-back. Handles catch the mistakes but do not prevent them. |
| At a cut with the Garage open | nothing to do: the models are the Garage's | nothing | a reload in the cut's frame (disc reads, 5-30 ms) or a blank stand |
| Memory | about 42 MiB commit (main memory 24, ARAM 16, the stack 1, the locked cache, the window, the pages), of which an estimated 10-20 MiB is resident (to measure). Saves the cut's 16 MiB copy. | 0 | 0 |
| Time to build | about 1 day with the shared part (stage 1) | weeks, and refused | about 2 h per site, repeated |

### Recommendation: (a), with (c) kept only for what is truly the race's

**The Garage instance** boots from the disc into its own arena at the menu's start. It uses the background race's
boot path (`background_main`, the template state), in the shown race's spare time: 7 fields, 14-38 ms of slices
(measured, "Two races at once"). It then parks in a service loop at its title request, as `app_races_hold_title` parks.
It is never shown, never heard, never calls the core and never reaches the menu (`app_race_background` is 1 while it
runs). Its host work is done inline (`may_yield` 0), as the menu's loads are today.

**Service calls.** The menu does not call `fn_1_80CC4` and the others on the current race any more. It calls
`garage_inst_call(req)`: post the request, `inst_run(garage)`, and the service loop runs it on the Garage's own sim
stack, then `inst_run(shown)` back. The call has to run on that instance's stack, not as a plain call with the bias
swapped. A local whose address is taken lives on the caller's stack, inside the caller's window
(`sim_call_on_stack`), so a plain call would compute its guest address against the wrong bias and fault. A service
call costs two context switches and two copies of the 145 KB section, about 0.1 ms. The Garage batches its requests a
frame at a time. The service wraps each request in `pres_enter(garage zone)`, so every byte the game's loader
allocates lands in the shared part, and its archive entries, current directory (`fn_1_12AB38`) and counters land in
the Garage instance's own .bss. Writes into the shared part are told to Aurora (`gfx_mem_written`) whichever instance
makes them. A background race's other writes are not told.

**What moves into it:** the stand (init/custom.gma, the car object, the custom record and the parts record), the
thumbnails (`T`), the Shop's previews, and the swap's car model (`fn_1_818BC` on a one-seat list, written into the
Garage's own seat entry .bss 0x25E9C). The machines' common textures (`CAR_COMMON`, carcmntex.tpl) are loaded by the
Garage instance once, into its zone, with the set-up's own load. Stage 1 finds which function writes
`lbl_1_bss_6D82C` with a write watch. The stand and thumbnails then depend on the Garage's textures, not the race's:
the "the race's textures made anew: everything again" reload in `garage_frame` goes away.

**What stays the race's (option c, with owners):**
- the swap's car-object copy in the race's `CAR_OBJECTS` slot: it points at the Garage's models, given back by
  `menu_garage_cars_end` at the race's teardown, as now;
- the swap's pilot and burner records and the emblem shells, work areas and task: made inside the race, from the
  race's lease zone, by the game's functions under that race. The race's archive table and its lease have one owner
  and one lifetime.

**Lending.** When a race draws a Garage model (the swapped seat), the Garage records the loan: model, borrowing race
and epoch. The Garage does not free a lent model. A loan ends at `menu_garage_cars_end`, at a reswap, or when the
borrower dies, and that last case is detected from the epoch. The model is then freed once Aurora has drawn past the
borrower's last frame (its fence, `gfx_fence_passed`, the retire queue's rule). After a cut the swapped machine is lent to the
new race with no reload.

**Is a menu object needed?** Only as an owner. The menu zone (`pres_take`, the title art, menu_gx's blocks) belongs to
the process and is never freed. The menu holds no game bookkeeping. The title art is read by host code into our heap,
and only its texels are the game's files.

## 3. Handles with owners

Every guest offset the menu or host keeps across frames, from any instance, becomes a handle:

```c
typedef struct inst_ref { uint32_t guest; uint16_t owner; uint16_t epoch; } inst_ref;   /* 8 bytes */
inst_ref inst_ref_here(uint32_t guest);                       /* owner = the running instance and its epoch */
void *inst_ref_host_at(inst_ref r, const char *what, const char *where);   /* checked sim_host */
int inst_ref_live(inst_ref r);                                /* its owner exists and its epoch is current */
#define INST_HOST(r, what) inst_ref_host_at((r), (what), __FILE__ ":" APP_STR(__LINE__))
```

- **Reading through the wrong instance** (`r.owner` is not the running instance) and **reading a dead one** (the owner
  was dropped, or its epoch moved on: a fresh put, the title's heap remade) are both refused. The call returns NULL
  and the log gets one line, every time, in debug and in release:
  `inst: the stand's car object 0x82412A40 of garage #2 read while race #5 runs: refused (menu_garage.c:268)`.
  A refused free never reaches the game's free, so ArchiveFreeARC is never fed a slot the table does not hold.
  `APP_INST_STRICT=1`, which the test scripts and publish-dev's start check set, makes it `app_fail` with the same
  line.
- **Freeing** a held resource goes only through `inst_free(r, how)`, which runs `how` inside the owner instance
  (`garage_inst_call`, or the race's own service). If the owner is dead, the bytes went with it: the handle is
  cleared and the log says so with `-v`.
- **Zones** check the address too. A handle owned by the Garage must lie in the garage zone, and a lease handle in its
  race's zone (`pres_has` per zone).
- **The core session** records its owner (`app_core_race_begin` takes the running instance). A core entry point called
  from any other instance is refused with the same kind of line. Today only `app_race_background` checks this.
- Where it applies: `G`, `T`, `W`, `car_copy`, `U`, `menu_gx_fade_keep`'s key, the followed seat's repaint target,
  and app_direct's `s_race`. These are the menu's structs only. The generated code and the game's own pointers stay
  plain guest words. The cost is one compare on each menu access, outside every step.

## 4. The teardown contract

The order, at each end. Each step names who does it.

**A. A race ends inside its instance** (results left, then the title request: the Solo and online hand-back today,
the game's own course switch):
1. The game's own teardown runs (fn_1_85688). Its rows hand back the borrowed things: `menu_garage_cars_end` (the
   set-up's car object back, the loan ended) and the emblem teardown (shells freed from the lease, the task emptied).
2. The core session is closed (`app_core_race_end`): the undo log, run-ahead poses and the board. This happens
   before any of the race's memory changes.
3. `app_fresh_put_game`, then `inst_reset_epoch`: every handle into the race's memory dies. The lease zone is reset.
4. The demo or the next race is set up on the boot's state, as now.

**B. The cut** (the old race never runs again):
1. From `app_races_want_cut` on, the menu makes no new loans to the old race. The Garage's requests do not touch it,
   because they go to the Garage instance.
2. Aurora: `gfx_move_ram` to the new race's base (GX_AURORA_RAM_BASE, then all of memory written), and the
   display-list cache and pending texture writes are dropped, as now. The shared part needs no copy.
3. The core is told the race changed, as now (its poses start again).
4. Sound: the old output has faded (`app_sound_fade`), as now.
5. The old instance becomes `dying`. Its loans end (the Garage notes the borrower is gone) and its handles are dead
   from this moment.
6. The Garage lends the swapped model to the new race if the followed seat races the same build.
7. Once Aurora has drawn past the old race's last frame (`free_dying`): the I/O job is waited for, the module
   destructors run with its state loaded (sound and nax, fresh copies, the DVD bounce), its lease zone is reset, its
   ARAM and arena are closed, and the Garage frees the models whose loans ended.

**C. The hand-back** (a race from the menu back to the demo): today this is A. After stage 3 it is B: the race
instance is dropped whole and a fresh demo instance, booted behind the results, is cut in.

**D. The Garage instance.** It lives as long as the menu. If its zone fills, or it is ever reset, it is dropped whole
and booted again. Every Garage handle dies, the stand reloads, and loans are refused while it boots.

**E. The program's end.** Races are dropped first, then the Garage, then the shared part.

## 5. Exactness and the recomp

- A race's steps stay byte-equal. The Garage instance runs only between a race's frames, on its own arena and its
  own section, never inside a step. Today the menu writes the demo race's archive table and swaps its heap words. With
  the Garage instance it writes neither, so this is stricter than today.
- New check: the race's archive table and main.rel .bss after a Garage visit (open, edit, Shop, leave) are equal to
  a run without the visit, outside the swapped seat's car object.
- The identity swap stays byte-equal to no visit (c10291f3, 1182 steps), as menu/README.md "Route C" proves it now.
- The shared core (port/core) is not changed. `Host::Ram()` is already asked for on each call (guest.cpp, mode.cpp),
  so binding the session to an instance is native-side bookkeeping only. The recomp keeps its one Host and one
  context. The generator and the generated tree are not changed: `ppc_mem_bias` stays one global and `SIM_INST` stays
  the mechanism.
- Stage 3 makes exactness better. Each race from the menu becomes a true fresh boot, so the remaining step-0
  differences listed in "A race in this process starts as a fresh boot's" (main.dol's AX/CRI/GX state, heap 0's
  sound cells, ARAM's leftover samples) are equal to a launch file's. Only the boot clock stays different, as between
  any two boots.
- Proofs to keep at each stage: `solo.sh` (a Solo race after cuts equals its launch file, 600 steps), the launch-file
  start equal to menu-dev's, the 9 test replays byte-equal (7 equal to the recomp), online with two natives after
  different demos (0 steps differ), and m14 forced equal to the recomp.

## 6. How it relates to "free structs" (option b, later)

The free-structs project replaces guest byte layouts with native structs and gives a clean modding API. It is never
sold as speed. This work comes first and makes it easier in four ways:
- **The inventory.** Section 1's table, the `SIM_INST` section and the module destructors are the complete list of
  what a race is. That list is what native structs have to replace, and the audit in stage 2 keeps it complete.
- **The handles are the API's shape.** A mod, like the menu, holds typed handles with owners (a car object, a model,
  a parts record), never raw offsets. When a struct moves from guest bytes to a native struct, only the code behind
  the handle changes. Its users and the owner checks stay.
- **The Garage instance is the test bench.** A native loader for a model can be run beside the game's own loader in
  the Garage instance and compared byte for byte. That gives a differential check of each native struct, away from
  any race's steps. Mods that load their own models can get a zone of their own the same way.
- **Lifetimes are defined.** Native structs are owned by an instance and die with it (section 4), so they need no
  reference counting of their own.

## 7. Stages, with acceptance checks

Times are from measured work. The course switch's (b) and (c) landed in one day.

**Stage 0: owners and handles (about 2-3 h).** `app_inst.h` holds the id and epoch (on today's `s_r[2]`), with
`inst_ref` and `INST_HOST`. `G`, `T`, `W`, `car_copy`, `U` and the fade key are converted to handles, with a log line
only.
- The three crash scenarios are scripted: the Shop after 5 seamless cuts, a Solo hand-back in a non-demo machine, and
  two online races on a local server. Each wrong access logs its owner line before any OSPanic, or no line appears at
  all once the short-term fixes are in.
- `solo.sh` 600 steps are equal. The identity swap is equal over 1182 steps.

**Stage 0, done (native/inst-obj, 2026-11-15).** The race table (`app_races.c` `s_r[2]`) gives each race an id
never reused (race #1 the boot's, then one per background race) and an epoch, moved on by `app_fresh_put_game` (the
race's .data and .bss, its archive table with them, put back in place). `app_inst_now`, `app_inst_alive`,
`app_inst_refused` are the app's side; `menu/menu_inst.h` the menu's (`inst_ref`, `INST_OK`; weak, so gfxrun's one
arena is instance 1). Held with an owner: the stand's and the thumbnails' car objects and parts records (`G`, `T`),
the live swap (`W`), the paint's texture copy (`car_copy`), the emblems (`U`). A free through the wrong or a dead
instance is refused before the game's free; a refused draw forgets the model and the stand loads again. Deviations:
the epoch does not move at the title's `fn_1_451C` (heap 1 holds none of the menu's bookkeeping: the archive table is
.bss), and the process's own blocks (`pres_take`, the fade key, the swap's stack) carry no handle (their owner, the
process, is never refused). publish-dev's start check sets `APP_INST_STRICT=1`.
- With the short-term fixes in, no line in the scripted scenarios (Linux and Windows, headless, strict): the Garage
  open across 6-9 cuts with the stand previewing, the Shop with progression on across 6-9 cuts, a Solo race in
  another machine after cuts.
- With the cut's give-back left out (a test build): one refused line per stale model per cut (the stand's car object
  of race #1 used while race #2 runs, the parts record, a thumbnail's), and no OSPanic.
- `solo.sh`: 600 steps equal; the identity swap: 1182 steps equal (trace and states).

**Stage 1: the Garage object (about 1 day). This removes the whole class for the menu.**
- 1a, the shared presentation part (Linux memfd; Windows a section view in the window's hole), with zones and the
  32 MiB part. The cut's memcpy is removed.
  - A test writes through one window and reads through the other.
  - wincheck goes through two cuts with the Garage open.
  - Windows commit is measured before and after (it should fall by the copy's 16 MiB while two races exist).
- 1b, the Garage instance: boot, park, `garage_inst_call`. The stand, thumbnails, Shop previews and swap models move
  into it, along with its own common textures. Loans are added. The short-term hook in `app_races_cut` and
  `garage_drop` before a race become no-ops, kept one release as checks.
  - There is no OSPanic in the three scenarios with `APP_INST_STRICT=1`, plus 20 cuts with the Garage open.
  - The archive table and .bss are equal with and without a Garage visit (section 5).
  - The identity swap is equal over 1182 steps, and a Solo race after a Garage visit equals its launch file (716
    steps).
  - Garage open time and the instance's commit and resident size are measured and stated.
- 1c, leases: emblems and the swap's race-side records go into the race's lease.
  - Over 10 cuts with emblems on, each zone's free bytes level off (no leak).

**Stage 1, done (native/inst-obj-s1, 2026-11-15).**
- 1a: `sim_os_reserve_shared` maps one block at `SIM_ARENA_PRES` in every arena (Linux `memfd_create` + `MAP_SHARED`;
  Windows a pagefile section viewed into a hole of the window, reserved as two ranges around it). Each new arena is
  checked by a word written through one window and read through the other (`check_shared`, `app_fail` if not). The
  cut copies nothing. The part is 32 MiB, in zones (`menu_pres.c`): the menu's 12 MiB (the process's blocks), the
  Garage's 7 MiB, one 3 MiB lease per race slot (made anew when another race, or the same one after a reset in place,
  first enters it), `pres_take`'s 5 MiB, the GPU's 2 MiB. `pres_enter` takes the zone of the instance that runs.
- 1b: the Garage's instance (slot `GARAGE`, kind `APP_INST_GARAGE`, named "garage #N") boots at `garage_init` like a
  background race and parks at its title request in `garage_service`. `app_garage_call(fn, arg)` runs `fn` on its
  stack, bias and state; the stand, the room (init/custom, init/sel), the thumbnails, the Shop's previews and the
  swap's models load there by the game's own loaders, into its own archive table and its own `lbl_1_bss_6D82C`.
  Handles of its models are `INST_SEE`: drawable from any race while it lives. A race borrows the swap's models as a
  copy of the Garage's car object (two loan pairs); the loan ends in the race (`loan_end`, at a cut or the race's
  end) and the Garage frees the pair once Aurora has drawn past it. `garage_drop` before a race and the cut's
  give-back are no-ops with the instance on (`APP_GARAGE_INST=0` runs without one, as before).
- 1c: the swap's pilot and the emblems' shells are made in the race's lease and go with it; `menu_emblems_end` at the
  cut became `menu_emblems_forget` (nothing is given back).
- The room is the Garage's alone: its clock (the backdrop's bands, the stand's pulse) and its light no longer read
  the race's, so the race behind changing never moves it. At a course switch under the whole room there is no
  picture blend (the kept picture was the room's own and came back fading over it). A background race also gets the
  screen option every field (`app_core_screen_field`, the core's `ScreenField`): booted without it, a course
  switch's race set its cameras up for 4:3, and the menu's whole layout jumped at the cut (the owner's Garage
  "flicker").
- Proofs (Windows, headless unless said, `APP_INST_STRICT=1`): the Garage across 9 cuts with the stand previewing,
  0 refused, 0 faults, the Garage zone level at 6.2 MiB free; the Shop with progression across 6 cuts; Solo after
  3 cuts; 30 emblems across 9 cuts (about 1 MiB of a 3 MiB lease); `solo.sh` 600 steps equal; the identity swap
  1182 steps equal. With and without a Garage visit (no course switch, dumps at frame 900): the archive table equal,
  and the 18 .bss bytes that differ are the swapped machine's alone (the same 18 differ in stage 0, whose visit also
  changed `lbl_1_bss_6D82C`, the archive entries at 0x8A50D and four more ranges). Garage across a course switch
  (wincheck, every second picture): the largest change between two pictures at the cut is 1.68 (mean absolute,
  0-255) against 1.3-1.5 for ordinary ones; stage 0 had 11.5 and 20.2 for the menu's half.
- Paced at 240 Hz (wincheck --paced, --hfr 240, hidden), the Garage open across 7 cuts in 3000 frames: 1 catch-up
  (copy 301, before the Garage), no window stall (the longest gap between two pumps 469 ms at frame 119, the menu's
  start; stage 0's same run: 578 ms there and 99 catch-ups).
- Not run: two online races in a row on a local server. The one at hand (release-060's piconet-service, 0.6.0) held
  the lobby at its start vote (1 of 1 voted) for 90 s with the program queued from the menu and a bot, and no match
  started. That crash's cause (heap 1's card task) was fixed apart, 16037dfb.
- Memory (Windows): the Garage's instance boots in 7 fields, 23-35 ms; the process's commit +25 MiB, its working
  set +7 to +9 MiB. With two races at a gate the process commits 212 MiB against stage 0's 193 MiB (+25 the Garage,
  and the 32 MiB section once instead of 16 MiB per arena).

**After stage 1: the zones resized (2026-11-15).** The Garage's machine select in 3D (CHOOSE's grid: vehicle_sel.arc,
4.67 MiB, about 7.3 MiB while it loads) needs room in the Garage zone. The part cannot grow past guest 0x84000000:
GX addresses are 26 bits (gfx_dev.c masks CP's array bases and the FIFO's words to 0x03FFFFFF), so a model above
physical 64 MiB would be read from the game's memory. It grows down instead: from 0x81A00000 (the data window ends at
0x81860000), 38 MiB. Zones: the menu's 12 MiB, the Garage's 15 MiB (from 7), two leases of 2 MiB (from 3), pres_take's
5 MiB, the GPU's 2 MiB. Windows commits the section whole: +6 MiB for the process, once.

**Stage 2: race instances own all their state (about 1 day).**
- `app_inst.c` replaces `s_r[2]`, with module destructors and the core session's owner.
- The race flow of `app_direct.c` (`s_race`, `s_menu_race`) moves into the instance.
- `gfx_dev.c`'s address-keyed caches are flushed by `inst_run` when the shown instance changes.
- An audit script (`nm` over the objects) lists every file-scope static outside the `pinst` sections. Each one is
  classified as the process's or the instance's in this note, and an unclassified one fails publish-dev's check.
- Acceptance:
  - the audit is clean;
  - all section 5 proofs pass;
  - a 50-cut soak holds memory level;
  - the crash-m4 scenario passes.

**Stage 3: every race its own instance (about 1-2 days).**
- A Solo or online race boots as a background instance behind the menu. Its core session is entered inside it, on its
  stack and its bias: `EnterCore` writes the data window of the instance it runs in. It is then cut in.
- Its hand-back drops it whole, cutting to a demo instance booted during the results.
- `app_fresh.c`'s put-back retires: it is kept behind `APP_FRESH=put` for one release, then removed.
- Acceptance:
  - the step-0 difference list is empty but the clock;
  - online with two natives, 0 steps differ;
  - the recomp plays the replay with 0 differences;
  - the start latency from START to the gate is measured;
  - Windows commit with two races is stated.

**Later: the rollback worker as an instance.** The worker's second context natively (README-rollback.md, plan step 4)
becomes `inst_boot` of a copy instance. Its own thread still needs a per-thread memory base, which this design does
not add.

## 8. N objects

The menu's next pages (lobbies, replays, the track editor) are objects of the same kind: an instance each, alive
side by side, any number. What the design needs for N (nothing of it is built for more than today's three slots):
- **Slots, not pairs.** `app_races.c` keeps `s_r[SLOTS]` (`RACE_SLOTS` races, then the Garage); an instance is found
  by its id, and what it is by its kind (`app_inst_kind`), never by a slot number. The course switch's `1 - s_shown`
  is the one place that still pairs two race slots.
- **Memory per arena.** An arena reserves a 4 GiB window but commits only what its game touches: a background race 47 MiB
  by its gate, 73 MiB freed with the old one at a cut (Windows, headless), the Garage's parked instance 25 MiB (7-9
  MiB resident). The presentation part is one block for all; each
  instance kind has its zone and each race slot its lease, so N slots need N leases (`PRES_LEASES`) and the part's
  size grows with them (3 MiB a lease today). An instance that is not shown should be droppable whole and rebootable
  (the Garage reboots in under 40 ms).
- **Which one is heard.** The shown one alone: `app_sound.c` `sound_out` drops a background instance's lists (its
  game still makes them: its sound fields run). At a cut the old race fades out before it and the new one in after
  (`app_sound_fade`). Two heard at once (a lobby's race under a replay) would need a mix per instance.
- **Which one is shown.** One instance draws the picture (`s_shown`, `gfx_background` for the rest, whose draws are
  dropped). The menu draws over it from the process; an object that draws into the menu (the Garage's stand) does so
  through handles with its owner (`INST_SEE`), never by running.
- **An online race's step is never delayed.** The shown online race runs first each frame; the others only get the
  frame's spare time (`races_budget`: slices up to 8 ms, ended at a field). A request to another instance
  (`app_garage_call`) is a synchronous call on the main thread: it must stay short (1-3 ms on Windows) and never run
  while an online race steps; a long load in another instance belongs in slices, as a background race's boot is.

