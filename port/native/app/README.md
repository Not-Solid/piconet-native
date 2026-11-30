Start from handbook/app.md; this file is the dated history.

# port/native/app: the native program around the race (native runner, stage 3a)

## Landing (current truth, 2026-11-17)

Every change reaches native/dev, and with it `D:\FZero\menu-dev` (the owner's folder), through one command:
`~/projects/native-dev/runner/port/native/app/tools/land.sh BRANCH "one plain sentence for the owner"`.
- Under one lock it merges BRANCH (read once, an exact commit) with native/dev in a throwaway worktree (a conflict
  refuses), builds that tree, runs the gates in `tools/land-gates.txt` (the start check, and `exact-gate.sh`: fixed
  races byte-equal to `tools/exact-gate.tsv`), then renames the new build's folder into `menu-dev\builds`
  and moves native/dev (`update-ref` against the old value). Nothing lands if any step fails. Never fast-forward
  native/dev by hand, and never publish into menu-dev any other way.
- **A landing never waits for the owner's game** (2026-11-17, native/buildsdir). menu-dev is a root, not a program
  folder: every landing is a new folder `builds\TIME-COMMIT` (the program, DLLs, pdbs, fonts, bundle, race.win,
  seeds, RUNTIME.txt, `run.cmd`, `aur-name.txt`, and `complete` written last), never changed once made. The owner's
  `Start Piconet menu demo.cmd` opens the newest complete one and hands over to its `run.cmd`, which names the
  owner's files at the top by full path: `data\`, `menu-tune.txt` (MENU_TUNE), `last-run.txt`: one copy for every
  build, never moved or removed by a script. Aurora's cache is at the top too, one for each Aurora runtime (`aur`,
  `aur-TIME-COMMIT`): builds with the same runtime share it, so a start after a landing is warm. The newest 3
  builds stay, and any build a game runs from. `tools/land-lib.sh`'s header has the layout; `current_build ROOT`
  answers the newest build's folder (what wincheck.sh's RT default reads). Until every worktree has these tools the
  top of menu-dev also keeps a copy of the newest runtime's DLLs for older tools; nothing runs from them.
- The start check keeps an Aurora cache of its own (`D:\FZero\menu-dev-check-aur`) and never waits for a game
  either; owner.sh only notes that the owner plays.
- `--docs`: .md files only, no build or publish. `--dry-run`: published to `D:\FZero\landtest-menu-dev` instead,
  native/dev untouched (`LAND_DRY_NAME=NAME-test`: a dry run with its own lock and folders, which holds up no
  landing). `--runtime RTDIR [--aurora-commit C]`: other DLLs; an Aurora not containing menu-dev's
  (its newest build's RUNTIME.txt) is refused.
- A change meant to change a race: `tools/exact-gate.sh BUILD --record`, commit the new `exact-gate.tsv` with why.
- The gate's `seat` cases are the seat-swap check: a recording seen from another of its player seats
  (`FZGX_TEST_REPLAY_SEAT`) must give the race of its `replay` case, byte for byte. `sx2` (inputs/seat/sx2-c7.fzrp) is a 30-seat relay race
  with wrecks and restores (course 7, 4797 steps), recorded 2026-11-17 by the build that fixed the camera's clear of
  a wreck's "explodes when touched" bit (handbook/sim.md, "The task policy").
- Inputs and reference traces: `~/projects/mode-notes/land/` (inputs/, refs/); logs in its logs/ and landed.txt.

The game's own boot and main loop, compiled from the decomp, running on the player's disc files: main.dol's init,
then main.rel's `_prolog` (the game's init and its endless loop), with the image's frame routine as C (stage 2's
`sim/`), a null renderer where stage 3b's Aurora goes, and the game's own sound code over the native mixer
(`audio/`, merged from `feat/native-audio`). The study: `mode-notes/native-runner-study.md` 0 item 2, 4, 6 row 3.

## Use

```
W=$SCRATCH; L="flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock"
$L port/native/app/gen_tree.sh port/native/portable DECOMP SPLIT $W/t1          # tree: stage 2's rule rows + app-sites.tsv
$L port/native/sim/build.sh $W/t1/tree port/native/ppc $W/b1                     # stage 2's library build (its last
                                                                                 # step refuses sim_sdk.c's two sound
                                                                                 # stubs the app closure defines)
$L port/native/app/build.sh $W/t1/tree $W/b1 $W/n1                               # OUT/piconet-native
$W/n1/piconet-native --disc D:/.../extracted/GFZE01 --frames 600 --log \
                     --race-from RUN/snap-before-1L.win                          # headless: no window, no sound device
```

`bootcheck DISC SNAPSHOT.ram` (`tools/`) compares the arena the boot loads with a recomp dump.

`--mode-file FILE.fzmode` (with `--config` and its match, one with no setup.mode): the program compiles the mode
itself (`port/native/fzmode`, the protocol's compiler ported byte for byte) and writes its start, the parameters at
their defaults, into the match's setup.mode, as the launcher writes it compiled; a compile error refuses the start.
Checked 2026-11-14: a practice (course 1, the AI driving) with protocol/quickplay/practice.fzmode precompiled
(`fzmodec --start`) and with `--mode-file`: trace.csv, its .states and the core's trace byte-equal over 3000 frames
(2051 steps), the recordings equal but for their time; without the mode the race differs from step 0.

## Fast build (`port/native/build-fast.sh`)

One command per target, incremental. The three steps above stay as they are and still work.

```
L="flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock"
$L port/native/build-fast.sh linux             # OUT/linux/piconet-native
$L port/native/build-fast.sh win               # OUT/win/piconet-native.exe and .pdb
$L port/native/build-fast.sh both --to DIR     # both from one tree, then copied into DIR/linux and DIR/win
```

- **The shared build cache and the build queue are on by default** (below). Build as always, with the command
  above; there is nothing to set. Every worktree's build reuses the generated tree, the generator's units and the
  compiles any other build already made from the same inputs, and builds take the machine one at a time (the
  log says `build-fast: build queue: waited N s`). To switch them off for one build: `BUILD_SHARED_CACHE=0`
  (only this build folder's own caches, as before) and `BUILD_QUEUE=0` (no queue), e.g.
  `BUILD_SHARED_CACHE=0 BUILD_QUEUE=0 $L port/native/build-fast.sh win`. land.sh builds through
  build-fast.sh, so its builds use both too, in a queue of its own (`land-build-queue.lock`: never behind yours).
- **OUT.** `FASTBUILD_OUT`, by default a folder of the worktree's own beside it: `~/projects/X/fastbuild` for
  `~/projects/X/runner`, `fastbuild-NAME` for a worktree named NAME (`~/projects/fastbuild-a2c` for `~/projects/a2c`;
  until 2026-11-19 those all shared `~/projects/fastbuild`). Use one OUT per worktree. Two builds into one OUT wait for each other (OUT/.lock).
- **`--to DIR`.** Copies the program into DIR, a new folder. A run or a build you hand on keeps the bytes it was
  built with while OUT moves on.
- **Environment.** The old scripts' variables: DECOMP, SPLIT, LLVM_BIN, RECOMPCORE, SDL_INC, SDL3_DIR and JOBS
  (16). `PORTABLE_CACHE` is the AST pass's cache, by default the shared build cache's (below; with
  `BUILD_SHARED_CACHE=0`, OUT/gen/astcache). `BUILD_SHARED_CACHE`, `BUILDCACHE_DIR`, `BUILDCACHE_CAP_GB`,
  `BUILD_CACHE_EVICT`, `BUILD_QUEUE` and `BUILD_QUEUE_LOCK`: the shared build cache and the build queue (below).
- **Logs.** OUT/gen/gen.txt (the generator), OUT/T/ninja.txt (every step it ran), OUT/T/tree-failed.tsv,
  mklink.txt, mkapp.txt and piconet-native*.link.txt.
- **Not built.** libpiconet_sim.a, simrun (the comparison tool; the seven-race gate keeps `sim/build.sh`) and the
  AArch64 objects.

How it works:

1. **The tree** (OUT/gen/tree) is regenerated only when one of its inputs changed. OUT/gen/stamp records them:
   the generator's files, the site tables (stage 0's, gfx-sites.tsv, app-sites.tsv, sim's rule-sites*.tsv, combined
   byte for byte as gen_tree.sh combines them, PORTABLE_SITES), ppc_mtx.h, the decomp's commit and state, the
   split's commit and the clang.
   - The generator runs with `--memo` (portable/README.md). A unit whose own inputs are unchanged is carried over.
   - Only files whose text changed are written, so their times change and nothing else's does.
2. **A ninja file** per target (`tools/fastbuild.py`), made again only when the tree's list of units, the build
   scripts or the environment change. It holds every unit of the tree, stage 1, sim/, the program's own files,
   mklink.py, mkapp.py and the link. The flags, source lists, wraps and link order are read from `sim/build.sh`,
   `app/build.sh` and `app/build-win.sh`, so the two builds cannot drift apart.
   - An object depends on its unit, its flags and the headers it includes (clang's -MMD list).
   - Every step writes its output only when the bytes change (ninja's restat). A unit whose object comes out the
     same does not relink.
   - A tree unit that does not compile leaves an empty object and OBJ.err. The lists skip it, and tree-failed.tsv
     names it (35 units, the same as sim/build.sh's).
   - Windows splits wincc.sh's steps (README-windows.md, "Fast build"). A unit's object depends on its own rows of
     winabi's table, not on the whole table.

Checked against the old scripts at native/win 07133865:

- **Tree.** The same tree byte for byte (PIN.json's generator hash aside).
- **Link inputs.** link.tsv, dupes.tsv, sim_stubs.*, fntab-no-row.tsv, the program's app_stubs.c, app_fntab.c,
  app_data.* and link-app.tsv, the winabi table and tree-failed.tsv are the same bytes.
- **Linux program.** .text, .rodata and .data are the same bytes as the old build's. An incremental build and a clean
  build in one OUT give the same file.
- **Windows program.** .text and .data are the same bytes in a clean and an incremental build. Only the link's two
  time stamps differ. Against the old build, .rdata differs by the PDB's path.
- **Behaviour.** The demo (2400 frames, 1451 steps) gives the same trace from the old and the new program, on Linux
  and on Windows. f2's race (1500 frames) gives the same trace on both systems.

Times (2026-11-14, under other agents' load, load average 10-16 on 16 threads):

| edit | old scripts, Linux (gen_tree + sim/build + build) | old, Windows (+ wincc lib + build-win) | build-fast linux | build-fast win |
|---|---|---|---|---|
| (d) nothing changed | 97 s (53 + 38 + 5) | 196 s (61 + 127 + 8) | 0.8 s | 0.7-2.7 s |
| (a) a C change in gfx/app/menu | 3-5 s (build.sh alone, an old library) to 97 s | 8 s (build-win.sh alone) to 196 s | 1-3 s | 3-5 s |
| (b) one site row, one unit | 97 s | 196 s | 5-7 s (generator 4-6 s) | 5-7 s |
| (c) a generator rule changing 384 units' text | 97 s + compiles | 196 s | generator 17-37 s + 3.6 s (384 compiles) | + 9 s |
| a clean build (empty OUT, AST cache warm) | 108 s | 185 s | 17 s + 19 s | 17 s + 78 s |

### The shared build cache and the build queue (native/buildcache, 2026-11-15)

About 74 worktrees each had their own build folder, so a fresh worktree's first build did everything again: the
generator over 4,059 units, then about 12,900 ninja steps. Now every worktree's build-fast.sh shares one cache by
content, and the builds take the machine one at a time.

Times (2026-11-15, Windows target, fresh build folders, measured while other agents' work kept the load average
at 7-90 on 16 threads; the "nothing cached" and "cache empty" rows ran back to back):

| build | generator | ninja (12,932 steps) | total |
| --- | --- | --- | --- |
| without the cache (`BUILD_SHARED_CACHE=0`), AST cache warm | 28.6 s | 245 s | 274 s |
| old tooling (native/dev 7e0a76bc), nothing cached | 49.1 s | 131 s | 180 s |
| with the cache, the cache empty (it fills) | 51.3 s | 184 s | 235 s |
| old tooling, AST cache warm (the best a fresh worktree had before) | 27.6 s | 131 s | 159 s |
| with the cache, the cache warm (a fresh worktree of a built commit) | 0.5 s (the tree) | 42 s (12,917 hits) | 42.6 s |
| another branch, one site row and one C string changed, its first build | 6.3 s (1 unit through the passes) | 141 s (136 misses, next to another build) | 147 s |
| the same branch after the C++ compiles were shared (below) | 0.1 s | 47 s (12,917 hits) | 47 s |

Filling an empty cache costs about 30% over a build without it (the wrapper starts once per step and stores every
output); every later build of those inputs, in any worktree, takes about 43 s instead of 159-274 s. The last two
rows are the same branch
(native/buildcache-t2): its first build with the cache missed only the steps its two changes reach, plus the 131
C++ compiles, which until then never shared across worktrees (now fixed). The old tooling's warm row ran right after
the empty-cache pair; the warm cache row ran 15 minutes earlier, not back to back with it. A one-file change was
not timed (it compiles that file and links, as before, plus one cache lookup per step ninja reruns).

**The cache** is `~/projects/build-cache` (BUILDCACHE_DIR) on the Linux disk. It is capped at 60 GB
(BUILDCACHE_CAP_GB). No build walks it: each build ends with `build-fast: cache: N hits, M misses` and hands its
misses to `tools/cache-evict.py`, which estimates the size from the last walk and the misses since. Only when the
estimate is over the cap (or the last walk is a day old) a walk starts on the side, waited for by nothing, and
removes the least recently used files down to 90% of the cap (`.evict.log` in the cache; `python3
port/native/tools/cache-evict.py state`). Until 2026-11-17 a build walked the cache every 10 minutes: at 460,000
files a walk took 10-15 minutes of disk, one was nearly always running, and every build's steps waited for the
disk. `BUILD_SHARED_CACHE=0` turns the cache off; the build folder's own caches are used then, as before. `python3
port/native/tools/buildcache.py stats` shows its size (itself a walk: 87 s on 2026-11-17 with the disk otherwise calm). Every file goes to a temporary name and is renamed into
place. A reader sees a whole file or none, and a missing file is a miss. So builds of different branches can read
and write it at the same time.

- **The generator** (tools/fastbuild.py `gen`):
  - **Trees** (`gen/trees`): a whole generated tree under the key OUT/gen/stamp is made from, without the
    worktree's folders. That key covers the generator's files, the four site tables as combined, ppc_mtx.h, the
    decomp's commit and state, the split and the clang. A fresh worktree whose generator inputs another build has
    already had gets its tree in about two seconds. It is written as the generator writes one: unchanged files keep
    their times.
  - **The memo** (`gen/memo`, portable.py's PORTABLE_MEMO_SHARED): each unit's results under its own memo key.
    That key is the hash of the unit's own inputs (its text after the site rows and macros, its rows, its functions)
    and of the inputs all units share (the generator's code, the headers, the memory rule's globals, the commits,
    the clang). Any branch whose unit has the same key carries it over. A different site row changes the key of the
    units it reaches, and only those go through the passes. The AST pass's check of what carried units read across
    units (MemoMiss) runs as before.
  - **The AST cache** (`gen/astcache`) is PORTABLE_CACHE's, unchanged: it was keyed by content already.
- **The compiles** (`obj/`, `blobs/`; tools/buildcache.py `run`, around every compile rule of fastbuild.py and
  mklink): ccache's "direct mode", stricter.
  - **Manifest key.** A hash of the tools' key, the environment that changes what a compiler does, the command,
    the outputs' names and the explicit inputs' contents. The tools' key covers the LLVM's files by size and time,
    winabi.py, mklink.py and buildcache.py. The worktree's two folders (the runner checkout and the build folder)
    appear in all of these as tokens.
  - **Candidates.** Under each manifest key, the headers the compile read (its depfile) are listed with their
    contents' hashes (LLVM, MSVC and SDK headers: their size and time). Also listed: the include paths that did not
    exist then. A header added later in an earlier search folder would be found first, and such a candidate no
    longer matches.
  - **Hit.** The outputs are written as the compile would write them, only where the bytes differ (restat). The
    depfile is included, re-rooted for ninja.
  - **Bound outputs.** An output that holds a worktree's folder anywhere other than text where a path can be written
    over (depfiles, error text, IR outside string constants) is "bound": only the same folders reuse it. Two flag
    changes keep this rare. First, compiles map the worktree's folders out of what they write:
    `-ffile-prefix-map=RUNNER=runner -ffile-prefix-map=OUT=fastbuild -fdebug-compilation-dir=.`, and on Windows
    `-gno-codeview-command-line -object-file-name=fastbuild/…`. Second, the C++ and disc units compile from the
    worktree's folder (a root too: `cd WORKTREE` in their command) with the source named `runner/port/…`; a
    generated source in the build folder keeps its whole name, which the prefix map writes as `fastbuild/…`. MS C++ names anonymous namespaces by a hash of the
    source's name as given. These flags hold with the cache on or off, so a build is the same either way. They change
    only debug info, internal symbol names and `__FILE__` (menu_inst.c prints only its last part).
- **Correctness.** A key holds every input's content. A different branch, generator row, header or flag gives a
  different key, never an old result. Checked 2026-11-15, Windows target. Every file of the
  build folder was compared, 21,290 files with 4,593 objects, against a build without the cache. The program a
  fresh folder took from the cache (12,917 hits) has every object, the .pdb and every intermediate file equal to
  the one compiled without the cache in the same folder. Its .exe differs only in the link's time stamp (the COFF
  header and the debug directory). 523 C and C++ objects hold a compile time stamp in their COFF header. That
  differs between any two builds, with or without the cache, and the linker drops it, so the objects are compared
  without those 4 bytes. Two builds at once with `BUILD_QUEUE=0` both wrote and read the cache: native/buildcache
  (all hits) and native/buildcache-t2 (136 misses). Each was equal in the same way to its own build without the
  cache. So was t2's later build of all hits taken from the other worktree's compiles. A build in another folder
  (fb-c1 against fb-r0) has the same objects. Only its .exe's PDB name and GUID and its text files' folder names
  differ. t2's generator put 1 unit through the passes and took 4,058 from the shared memo.

**The queue.** build-fast.sh takes `~/projects/mode-notes/build-queue.lock` exclusively around the generator and
ninja (after OUT/.lock; `BUILD_QUEUE=0`: no queue). It prints how long it waited. Several -j16 builds side by side
on 16 cores each ran at a fraction of the speed. One at a time, each finishes sooner, and the total stays the same.
The house locks are as they were: builds still run under `game240.lock` shared and `heavy.lock` shared. A test
game takes game240.lock shared beside them. A speed or pacing run takes it alone and waits for running builds, as
before (a queued build holds it shared while it waits).

Where the old time went:

- **Generator: 53 s.** One Python process over 3,760 units even with every AST result cached.
- **Linux library: 38 s with every object a cache hit.** mklink.py ran llvm-nm once per object (13 s), and the
  archive, the C++ core and simrun were rebuilt, which the program does not link.
- **Windows library: 104-127 s.** wincc.sh's object cache never hit across build folders, because its key holds the
  flags with the tree's and the build's absolute paths. Every build compiled every unit three times (signature, IR,
  code). Each object's key also held the whole winabi table, so any signature change anywhere missed every unit.

## No callbacks into the C library on Windows (qsort, bsearch)

Do not pass a function of ours to a C library function that calls it back (qsort, bsearch). On Windows the program's
functions take the Linux (SysV) calling convention (tools/winabi.py), and the tree defines qsort itself, so the
comparator stays SysV, while the call can reach the DLL CRT's qsort, which calls it with Windows' convention. On
2026-11-16 a qsort comparator in menu_tvcam.c ran fine on Linux and crashed every Windows run (a memory fault in
ucrtbase). Write the loop yourself (a plain sort or a best-first selection). A callback the OS must call (a window
procedure) keeps Windows' convention only where winabi sees its address handed outside the program (app_window.c's
window_proc, `CALLBACK`); check it on Windows.

## Calls through a pointer into a host unit (native/practice, 2026-11-16)

The same rule the other way: a C++ host unit compiled outside winabi (app_core.cpp, app_modes.cpp) keeps Windows'
convention, while every call through a pointer in the program's units is SysV. Never store such a function's address
in a hook or handler pointer: wrap it in a C function of an app unit (app_menu.c `modes_param_step`, app_main.c
`open_mode`). Found on Windows the first time: `app_modes_add_file` behind app_open's handler pointer got a garbage
path and refused every file; the menu's `app_modes_param_step` and `app_modes_courses` hooks had the same fault.

## Files opened, one program per data folder (`app_open.c`, native/practice, 2026-11-16)

- **A path on the command line** (an argument not starting with `-`; a .fzmode the system opens with the program) is
  queued and given, at the menu's next frame, to the handler of its extension (`app_open_handler`). `.fzmode`:
  app_modes_add_file (copied into DIR/Modes, " (2)" beside a different file of the same name; Practice goes to it).
  `.fzrp`: app_replays.c app_replays_open_file (plays it as the Replays page's PLAY; menu/README.md "Replays").
- **The hand-over (Windows).** The first program started with `--data DIR` holds the mutex
  `Local\PiconetNative-<H>` (H: FNV-1a 64 of DIR's full path, lower case, `\` separated) and writes its PID and a
  message-only window (class PiconetNativeOpenW) into the mapping `Local\PiconetNative-<H>-hwnd`. A later program on
  the same folder with paths sends each (absolute, UTF-8) as WM_COPYDATA ('PCOP') to that window only, after checking
  its PID and class, and ends with exit 0 before the game starts. Without paths it runs as before. Nothing is found
  by window class or title: the owner's game and agents' hidden tests share the class, never the data folder. No
  `--data`: no hand-over at all. Linux: the queue only.
- **Checked** (D:\FZero\practice-open-2): A on dataA; B on dataB with a path became its own folder's first and kept
  its file (dataB\Modes), nothing reached A; C on dataA, and E on `d:\fzero\PRACTICE-OPEN-2\DataA\`, handed their
  files to A in 0.1 s and ended; A copied both into dataA\Modes.

## Picture checks on the Windows GPU (`tools/wincheck.sh`)

Check pictures on Windows with the RTX, not under WSL: lavapipe is a CPU rasteriser with faults of its own (on
2026-11-14 it drew a machine black that the GPU draws right). One command, any agent:

```
tools/wincheck.sh OUT/win/piconet-native.exe [--frames 1800] [--shots 100-1000/100] [--course N] [--seed 1]
                  [--menu on|off] [--aurora DLL|DIR] [--exact] [--name RUN] [-- program args]
tools/wincheck.sh --compare RUN_A RUN_B
```

- **A run.** Asks owner.sh (tools/owner.sh) whether the owner plays (never a stop: it only picks the slot count),
  copies the program, the DLLs (0.6.1's, or `--aurora`), race.win, the fonts and a throwaway Aurora cache into a new `D:\FZero\wincheck-runs\RUN`, and runs the demo (with the menu by default) there:
  hidden, muted, no GameCube HIDAPI, under the house locks, the 170 s cap on the game process itself and `--frames`
  ending it. Default pace: lockstep with no window (the game waits for Aurora: every frame drawn, every picture
  taken, ~130 frames/s). `--paced` is the player's 59.94 in a hidden window; on 2026-11-14 it stalled twice (once
  mid-run, once at the exit), so it is for pacing checks only.
- **Game slots** (2026-11-19). At most `WINCHECK_SLOTS` (8) wincheck games at once on the PC, of all agents together,
  `WINCHECK_SLOTS_OWNER` (3) while the owner's game runs, counted when a run starts (flock on
  `~/projects/mode-notes/game-slot-N.lock`); `--paced` runs also one at a time (`paced-run.lock`: four at once drew
  3-20% of their frames). A publish's start check still runs alone (the run gate).
- **What it leaves** in `~/projects/mode-notes/wincheck/RUN/` (WINCHECK_OUT): `run.txt` (the log), `pics/s-aurora-COPY.png` (the renderer's own
  pictures), `sheet.png` (a contact sheet), `info.txt` (program and DLL hashes, mode, command), `result.txt`, and
  `sums.csv` with `--sums`.
- **The verdict.** PASS or FAIL by the start check's rule (exit 0 at the program's own frame limit; Aurora took in at
  least 90% of the copies sent, drew at least 95%, stopped/failed/fatal 0), and every picture asked for taken.
  `--paced` on a busy PC (Windows CPU use 90% or more through the run, cpu.txt): a shortfall of the 90%/95% alone is
  "PASS (pace not measured: PC busy, load ...)"; the threshold's numbers are in wincheck.sh's header. Then
  the frame lines, Aurora's line, the frames with skipped draws (pipelines still compiling: those pictures lack
  them; `--blocking` waits instead), and the time.
- **Comparing two programs or DLLs.** Run both with `--exact` (lockstep, draws blocking, picture sums), then
  `--compare A B`: every frame's picture sum and every shot's pixels, with the first differing shot beside the other
  and a mask of the pixels that differ. Picture sums need an Aurora that has them (aurora/dlcache c559667:
  `--aurora /mnt/d/FZero/aurora-dlcache/rt-memo`); with 0.6.1's DLL only the shots are compared. The menu's motion runs
  on the host clock, so menu pictures differ run to run until it settles (copies 100 and 200 in the check below).
- **Checked** (d156a0e8, 2026-11-14): default run, 1800 frames in 12 s, 1691 in / 1691 drawn, 16 of 16 pictures,
  PASS. Two `--exact --menu off` runs with rt-memo: 1091 of 1091 picture sums equal, 10 of 10 shots equal. With the
  menu on, 8 of 10 shots equal (100 and 200 differ: the menu's motion).

## The publish start check (`tools/start-check.sh`, native/startcheck, 2026-11-16)

Every landing runs one start check (start-check.sh's header is the full rule; it was publish-dev.sh's step 3): the start
file itself from a throwaway copy, hidden, muted, offline, APP_INST_STRICT=1, 5400 frames (~90 s paced, 170 s cap).
`land.sh --check DIR` (or `publish-dev.sh --check DIR`) runs the same check on DIR's program and lands nothing: the way to prove a change to
the check against an old build (it must fail there).

**What it covers, and why.** The main page first (Skip title screen's default, since 2026-11-16; START on the title before), two Garage visits, ~13-15 course switches behind the
menu (`--demo-frames 250`, the live fade), then a race from Solo. The first switch is the important one: the
followed seat races the Garage's build, swapped into the first demo race at the start (the live swap's loan, models
lent from the Garage's instance), and the cut ends that loan while the outgoing race still runs and draws it for its
0.8 s fade. The check requires that cut on the main page (the race in view), before the Garage's part thumbnails are
done (they work in the Garage's instance, so a loan given back too early is reused at once), and the outgoing race
faded before the first Garage visit. It fails, naming the line, on any fault or stop in the log, without its own
frame-limit line, or when that order is not met (so a later timing change cannot quietly drop the case).

**The miss it closes.** menu-dev 3defe3c4..e14f864d gave the loan back 3 frames after a live fade's cut, while the
fading race still drew and wrote it: scrambled colours on the fading machine, and a write fault at a bad guest address
(0x85BC.... / 0x86BC....) in fn_80009AA8 a few frames later in every hidden run with `--demo-frames 300` (fixed in
eb466273, menu/README.md "The loan at a live fade's cut"). The old check passed them all: with `--demo-frames 500` its
first cut came ~copy 550, after the thumbnails (and inside its first Garage visit), and the only cut with the loan is
the first (later races are set up with the build, no loan). Proof (`--check`, menu-dev's runtime): the old check
passes e14f864d (exit 0, 7 switches), and still does with only the first visit moved past the first cut; at 250 or 300
demo frames e14f864d faults at the first cut (exit 70 in ~9 s, the fault line in the verdict), and eb466273 passes
(13 switches, 5176 of 5192 drawn). Before, a fault showed only as "no Aurora line" with "exit 0": the start file
dropped the program's exit code (`if errorlevel 1` then `pause`); it now passes it on (`exit /b %RC%`, and the error
pause shows for negative crash codes too).

## The screen: resolution, true widescreen, high refresh (native/screen, 2026-11-14)

- **Resolution.** With a window (`--show`) Aurora draws at the window's own pixels times Options' Render scale (since
  render1 step 8, 2026-11-24: `renderScale` 50-100%, the old `auroraSize` and `AURORA_NATIVE` gone; Options' Resolution is
  the window's size, OPTIONS.md): 2560x1440 on the 1440p screen at 100%, frame buffer the picture's own rows (448 lines). The picture's shape is the
  game's screen option: Wide Screen 16:9 by default (app_frame writes SCREEN_OPTION), `--screen-normal` 4:3 with
  bars. The menu takes the same width (menu_config.picture_width).
- **True widescreen** (port/image/sites_view.py, the core's TRUE_ASPECT word): two app-sites rows at fn_1_5948 (no
  Wide Screen cut of fovy) and fn_1_A6FE8 (the word's aspect). They read the image's word as the core writes it;
  app_frame writes 16/9's bits in Wide Screen until the core's boot does (native/sitesport), and
  `--no-true-widescreen` writes 0. Drawing only: trace.csv byte-equal on and off (2481 steps, seed 7).
- **High refresh** (app_hfr.c; port/image/sites_hfr.py, the core's runahead.cpp AFTER/REDRAW, hfr_blend.cpp): one
  app-sites row at sites_hfr's site (fn_1_37AA8, before fn_1_3CC4) arms a read-only view watch (gfx_set_view_watch);
  at the drawn view it takes the machines' and camera's poses, judges them as Judge does, and sends Aurora a redraw
  request for the copy's stream position (aurora_present_frame_at): the true frame's draws drawn again at poses
  between this real step and the one before, n-1 pictures for n refreshes of the window's screen (240 Hz: 3 a
  frame; 200 Hz: 2-3; below 90 Hz none). The screen's rate is read every 60 frames (app_window_screen_hz), `--hfr N`
  caps it, `--hfr 0` is the game's 60. The switches are HIGH_REFRESH_SET's (gfx_aurora.c). No step ahead and no
  undo: the shipped design takes its poses after the true step, so no rollback is needed here. Where native
  differs: the view is taken at the drawn view after the menu's hook (the menu moves the chase camera), not at the
  site; the count of pictures follows the screen's refreshes, not multiples of 60; the late-frame skip
  (present.cpp) is not ported (it never runs while pictures between are drawn). The overlay's draws (the menu)
  carry Aurora's view mark (gfx_frame.c; Aurora AURORA_TAG_VIEW) with a sub-kind (menu.h MENU_MARK): 0, fixed to the
  view (the anchor word, the titles, the panel), stays where the true picture has it; 1 the pages, 2 the Garage's
  room, 3 its stand, 4 the machine on it (5, 6 CHOOSE's turning machines; 7, 8 the Garage backdrop's two scrolls) move
  by the menu's own correction for each picture (menu.c menu_host_at:
  the orbit's or the sweep's camera at the picture's moment, the turntable's turn; app_core.cpp hands them to
  Aurora's aurora_present_redraw_host with the request). The menu's own animations (folds, glides) stay at 60.
  trace.csv byte-equal with `--hfr 0` and on. APP_HFR_VIEW_LOG=1 logs each view asked and the pages' correction.
  APP_FRAME_RATE_LOG=1 (app_main.c app_frame): once a second the pictures shown (Aurora's count, the frame rate
  readout's) and the frames, for a paced run's log. Replays get pictures between too (menu README, "High refresh in a
  replay").
- **Which copy a request is for** (native/hfrghost, 2026-11-15): as the recomp counts it (recompcore
  FrameRedraw::WrittenPosition / ReadPosition): the request's place is the write-gather bursts the CPU has written by
  the tick (gfx_written_position), a copy's the bursts the GPU had read when it read the copy (gfx_copy_position,
  aurora_present_frame_at). The game fills each frame's FIFO while the GPU reads the one before (handed over at the
  next frame's start), so at the tick of frame N the copy last handed to Aurora is frame N-2's; frame N-1's, the one
  the request's camera and machines are of, comes later in frame N at the request's count, and Aurora waits for it.
  Before, both places were the bytes handed to Aurora: every request went with the copy before its own, a step
  older. In races the bodies sat ~0.5-0.9 units off the request's places (inside the 6-unit radius: classed right,
  corrected from the wrong step); in the menu (its camera turns with the machine, the rivals far) they were a step
  of the camera's turn off (0.7 deg on the main page, 11 deg in the swing to the Garage): World, left standing in
  the pictures between while the true pictures moved them, so doubled. Measured with Aurora's redraw shot tables
  (AURORA_REDRAW_SHOTS) and the draw marks: nearest draw to each machine's place 0.00 (was 0.5-65), as the
  recomp's tables (0.00 with the same DLL); a paced menu run of 4300 frames, body draws in their machine's class
  135445, none 369 (was 94717 / 17377 / 1043 another's); trace.csv and .states byte-equal `--hfr 0` and 240.
- **The places in bytes, and the TV camera's view** (native/hfrghost, 2026-11-15, owner: the Garage's way in and the
  title's TV camera "flickering left and right" at 240). (1) Both places are now bytes (bursts x 32, the recomp's
  units). Aurora takes a request with a copy up to kRedrawMostBurstsAfterCopy (4096) past it: a race's frame is ~8000
  bursts, but the menu's are 3400-4500, so in bursts the copy one step older was inside the slack too, and a
  presenter idle when the request came could pair them (hidden runs never did; the owner's screen can). In bytes the
  slack is 128 bursts. (2) The TV camera (mode 9: the title, the attract demo under the menu) is drawn with its
  record's +0x12C (fn_1_5948 loads it where it loads the chase's +0xDC); +0xFC is the step before's. The core's Take
  and the menu read +0xFC, so the title's requests had the view of the step before the machines' places: bodies
  4-7 units off (classed none or another's), and the pictures between a step behind the true ones. Now +0x12C
  (runahead.cpp Take, shared with the recomp's spectator TV camera; menu.c). Title tables: every body draw in its
  machine's class (was none 11308 / another's 2128); each title request's view equals the drawn +0x12C. Aurora's present
  log seemed to show pictures between after the next true frame (~41%); that is the log's hand-off time: the
  render worker presents them in order (one queue, a held frame's pictures stale once the next ends).
- **The places across a course switch's cut** (native/hfr60, 2026-11-15, owner: "something set it back to 60" with
  High refresh at 240). The places counted every race's bursts: the old race's last list, written and never read,
  left each request a list ahead of its copy from the first cut on, so none met its copy (Aurora: "request ahead of
  its frame" 1889 of 2400) and the pictures between stopped until the option was changed. Now the places are the
  shown race's (gfx_dev.c gfx_shown_written / gfx_shown_read): a background race's bursts are never in them, and the
  cut (gfx_move_ram) sets the read count to what was written less the new race's own unread bursts. Paced 240 run, four
  cuts (--demo-frames 500): before, 60 a second from the first cut; after, 180-225 through all four ("ahead of its
  frame" 12). `gfx: pictures shown: N a second, was M` is said whenever the shown rate changes (two seconds in a row
  off by more than 15%), so a player's log shows it.
- **The menu's clock** is a field a frame when the frames are not on the host's clock (AURORA_TEST_LOCKSTEP,
  `--no-pace`): two lockstep runs give equal pictures with the menu on.

## Input (`app_input.c`, native/input, 2026-11-14)

One module for every reader of input: the game's PAD reads (app_pad.c), the start menu (app_menu.c,
`app_input_menu_buttons`) and rumble. Ported, not re-solved; the sources are the recomp's Dolphin
(`forks/recompcore`, here `~/projects/integ-061/recompcore`), the runner (`port/moderngekko`), the core (`port/core`)
and the launcher (`launcher/`).

| Piece | From | Here |
|---|---|---|
| ports | Dolphin.ini `[Core] SIDeviceN` (6 controller, 12 adapter, 0 none; SIDevice0 default 6), `AdapterRumbleN`; the launcher's FirstStart when no settings (the adapter if a controller sits on it, else the first SDL gamepad with the standard layout, else the keyboard) | `read_settings`, `first_start` |
| mapping | GCPadNew.ini `[GCPadN]` as ControllerSettings.cs writes it; GCPadEmu::GetInput (buttons, MixedTriggers, the octagon gate, ReshapableInput's calibration, center, notches, modifier, dead zone, MapFloat); ExpressionParser.cpp's language (backtick controls, DEVICE:Name, ! - + * / % < > & ^ \| , parentheses; a text that fails to parse is one bareword) | `app_input_map.c` |
| devices | Dolphin's SDL backend names (Button S/E/W/N and A/B/X/Y, Pad N/S/W/E, Shoulder L/R, Left/Right X/Y +-, Trigger L/R, the plain joystick's Button i, Axis i+-, Hat i N/E/S/W; Motor, Motor L, Motor R), SDL/N/Name with N counted per name; DInput's keyboard (NamedKeys.h names, the combined Shift/Ctrl/Alt), counted only while the window has focus; SDL's hints as SDL.cpp sets them, controllers counting while the window is behind (BackgroundInput) | `update_devices`, `app_window_key` |
| adapter | GCAdapter.cpp: the scan every half second while a port wants it (the launcher's helper lets go as a game starts; the game keeps trying), 0x13, the 37-byte payloads, a new controller's origin, the rumble packet (none for wireless); over SDL's hidapi (SDL3.dll's own libusb backend), SDL's GameCube driver off while ours | `app_input_adapter.c` |
| SDK | SI's GetData and analog modes, the origin (UpdateOrigin, X+Y+Start for three seconds), SPEC2_MakeStatus, PADClamp, PADControlMotor's SI command | `app_pad.c` |
| rumble | the core's RumbleAllowed (rumble.cpp: the option, not spectating, not a replay), RumbleWanted's seat rule (no rumble in the native sessions: the demo's AI-driven seat, the playbacks; none once over the line); the image's rumble sites: seatport.py's 18 port reads and its lookup, sites.py `rumble` (mute.py) | `app_input_motor`, `sim/rule-sites-rumble.tsv`, `sim/sim_rules_rumble.c` |
| input delay | none: 0 in every native race (2026-11-15, no Input delay row: rollback covers it). The race texts' `match.delay` 0 (`app_core.cpp` `NO_ADDED_DELAY`; a launch file's not taken); the image slot +44 0 outside a session (standin.py: the capture lands that many steps on) | `app_core.cpp`, `app_direct.c` |
| controller options | the core's boot::WriteControllerOptions reads the save from Host::CardFolder: `<user>/GC/USA/Card A` or Dolphin.ini's `GCIFolderAPathOverride` | `app_core.cpp` ArenaHost |

`--user-dir DIR` is the launcher's user folder (the runner's): `DIR/Config/Dolphin.ini`, `DIR/Config/GCPadNew.ini`,
the card. Without it port 1 is the first start's.

**Whose the pad is** (M1): the game's PAD reads get the player's pad only in a race (`app_direct.c` app_pad_to_game).
While the demo runs (under the menu) and from a race's hand-back to the title the game reads every connected port at
rest (no button, sticks and triggers at their origin; an origin asked for is taken without the read's transfer error),
so the demo races on its own inputs and the menu has the pad alone (`app_input_menu_buttons` reads the ports directly).
A button still held as the pad comes back to the game stays unread until it is let go (app_pad.c), so the press that
started a race is not the race's. Checked (M1.md, step 1): presses all through the demo with its course switches, by
FZGX_PAD headless and by the virtual pad through a mapping on Windows: trace and states equal to the run without them
(before: different from the first step).

**A port's status** (app_pad.c, 2026-11-22): PADStatus is the SDK's 12 bytes: buttons u16 (0-1), stick x, y (2, 3),
c-stick x, y (4, 5), L, R (6, 7), A, B analog (8, 9), err s8 (10), padding (11, written 0, read by nobody). A port with no
controller reads PAD_ERR_NO_CONTROLLER (-1) at byte 10, an origin asked for PAD_ERR_TRANSFER (-3), a pad 0; on every
error bytes 0-9 are cleared, as the SDK's PADRead does (a dropped pad's last read is not kept). The game
tests byte 10 (main_rel's _prolog: fn_1_1304 asks PADReset for a -1 port and keeps the last read for a -3 one; fn_1_3308
clears a -1 port's input; PADClamp skips any error); until native/fzr9-pad1 the err was written at byte 11, so the game
saw every port as a pad. The log says the game's own view when it changes (its copy, .bss 0x9C8): `input: the game's
ports (field 13): 1 pad, 2 none, 3 none, 4 none` (with `FZGX_PAD2`: `2 pad`).

**Tests** (agents: always `SDL_JOYSTICK_HIDAPI_GAMECUBE=0`; the adapter is then never opened):
- `FZGX_PAD` (the recomp's FzgxProbe OverridePad, same text): port 1 from `FIELD:BUTTONS_HEX[:SX:SY[:CX:CY]],...`
  (fields from the program's frame number, sticks as GameCube bytes, each step held until the next).
- `APP_INPUT_VIRTUAL`: an SDL virtual gamepad "Piconet Test Pad" (SDL_AttachVirtualJoystick) driven by
  `FIELD:BUTTONS_HEX[:LX:LY[:RX:RY[:LT:RT]]],...` (SDL button bits: south 1, east 2, west 4, north 8, start 40,
  D-pad up 800, down 1000, left 2000, right 4000; axes as SDL's -32768..32767). Map it in a test user folder's
  GCPadNew.ini as `Device = SDL/0/Piconet Test Pad`.

**Checked** (2026-11-14, native/input):
- Equal with no input: the demo (`wincheck.sh --menu off --frames 1800 -- --trace trace.txt`) with menu-dev's program
  (2237ef6f) and this one: trace.txt and trace.txt.states byte-equal (1682 steps).
- The game receives inputs: a race from `nsim-a1-1/snap-before-1L.win` (no session: standin.py's capture), 2400
  frames. No input, twice: seat 0 on the grid at 0 km/h both times, the dumps 2 bytes apart (a heap word,
  0x813B4824/64). Linux with `FZGX_PAD` (A from frame 1300, then right, then left) and Windows with the virtual pad
  through a mapping with A and Y swapped (A on the pad's north button): seat 0 drives (370 and 333 km/h at the end).
- The menu: the virtual pad, the same mapping: D-pad down twice moves the hover 0 -> 1 -> 2, the south button (now Y)
  does nothing, the north (now A) opens the Garage, the D-pad and the stick left and right change its machine
  (Golden Fox -> Iron Tiger -> Fire Stingray -> Iron Tiger -> Golden Fox), east (B) goes back, the stick up moves the
  hover.
- Rumble: in the race from a window the game's requests reach the motors (89-97 commands); in the demo all are held
  (37-55).

**The controller helper** (`--controllers USER_FOLDER`, `app_input_helper.c`): the runner's controllers.cpp
RunControllerHelper on this module, the same commands and lines (Launcher.Core ControllerHelper.cs and
ControllerMessages.cs drive it unchanged): devices, ports, adapter, then ready once the device list has stood still;
watch, capture (Dolphin's InputDetector: the first input to rise 0.55 above its rest, its parent-most name, the
mapping window's expression), rumble (50 to 1000 ms), reload, adapter (only then is the adapter looked for, and only
while a port is set to it); a line that is no command is a problem; it ends with status 0 when its input closes. It
loads the SDL3.dll beside the program itself (no Aurora), reads the keyboard in the background (DInput's
DISCL_BACKGROUND), and has no rumble gate (no race). Checked 2026-11-14 on Windows with `scratchpad/input/helper_drive.py`
(the launcher's arguments, its test's exact lines `TheLauncherTalksToTheHelperInLines`): the virtual pad's north
button captured as `Button N`, its stick as `Left X+`; the keyboard with nothing pressed, an unknown device and a
listening replaced each say null; `hello` and an empty line are problems; with port 2 set to the adapter and
SDL_JOYSTICK_HIDAPI_GAMECUBE=0 the adapter line says error "not opened: SDL_JOYSTICK_HIDAPI_GAMECUBE=0"; the program
is gone 0.5 s after its input closes. A port the settings leave unset (no [GCPadN]) reads with Dolphin's own default mapping
(GCPad::LoadDefaults, `app_input_layout_dolphin`), in the helper and in a game, as the recomp; a section with no
Device names none (""). Unlike the runner there are no XInput or WGI devices (SDL's only, as in a game here).

**The pointer** (`app_input_pointer`, app_input.h): for menugx's hit regions. The mouse from the window (app_window.c:
the buttons held, the presses and releases between frames, the wheel), its point through the picture's rectangle (the
bars left out, `app_picture_shape`) into EFB pixels (`menu_gx_efb_width/height`); or the analog cursor, a connected
pad's C-stick past a quarter (full tilt the picture's width in a second), source 1, until the mouse moves or clicks.
Once a frame (a second call in a frame gives the same). `APP_INPUT_POINTER_LOG=1` says it in the log when it changes.
Checked: the virtual pad's right stick moves the analog cursor right to the edge (639) and up, the menu's hover
unmoved. The mouse itself is the owner's check (agents never move it).

**The pointer's look** (native/cursors, 2026-11-14): Piconet's own cursor set, embedded in the program.
- **The set.** `cursors/set/NAME_64/96/128.png` (the 100, 150 and 200 % sizes, straight RGBA) and `cursors/hotspots.txt`,
  both drawn by `cursors/make_cursors.py` (Pillow; the design sheet and debug overlays it also writes go to
  `$CURSOR_SHEET_DIR` and are not kept). Since 2026-11-15 the sizes are 64/96/128, 2x the first set's 32/48/64
  (Windows' own 32 at 100 %; owner: "2x normal size", after a 1.3x step at 42/63/84 the same day), redrawn from the
  32-unit design grid (`SCALES`), not upscaled; the hotspots scale with them (`hot_px`). The script reproduces the old
  32/48/64 images bit for bit at the old scales (the new 64 px set is the old 200 % one, identical). 128 px is
  `APP_CURSOR_SIZE_MAX`, the bound of app_cursor_win_make's all-zero mask (mkcursors.py refuses a larger size).
  `tools/mkcursors.py` makes them into `app_cursor_data.c` at build time (build.sh, build-win.sh, fastbuild.py's
  `cursor_data`; Python's zlib only): 43 cursors (busy's 4 frames counted), 129 images, about 5.1 MB of the program. The
  brush footprints are not embedded: the game builds them from the brush and the canvas's zoom.
- **The kinds.** `enum app_cursor` (app_input.h), grouped by screen: everywhere (pointer, pointer_active, text,
  not_allowed, busy, grab, grabbing), the Garage (cross, eyedropper, rotate, scale_*), both editors (zoom_in/out, orbit),
  the track editor (cross_ticks, add/remove_point, move_axis_x/y, move_height, curve_handle, pan, select_box/add/remove,
  snap, measure), the replay editor and spectator (scrub, trim_in/out, split, keyframe_add, target_pick, speed_drag,
  bookmark, slip, free_cam). APP_CURSOR_NONE (0) and APP_CURSOR_POINTER (1) are `app_input_pointer_wanted`'s 0 and 1.
- **Asking.** `app_input_pointer_wanted(kind)`: a screen takes the pointer (kind != 0: shown in that kind, never
  hidden at rest, the clicks the screen's); 0 lets it go. `app_input_pointer_kind(kind)`: this frame's look under the
  pointer, said each frame by the screen under it; with no ask it falls back to the taken kind, else the pointer. The
  menu (app_menu.c `menu_pointer_look`, a few lines after the menu's update) asks `menu_pointer_at` (menu.c: each
  row's word and description a hit region of the frame's drawing, `menu_gx_hit`) and shows pointer_active over a row,
  the pointer elsewhere; the Garage's pages take the pointer (shown at rest), the pages over the demo race do not.
  The look says what the item IS (menu.h `enum menu_look`) and one table in `menu_pointer_look` gives the cursor (owner
  11-28, "Change it"): a control that moves along its own line or ring (a slider's rail and knob, the colour ring and
  bars, the setting's rail) is pointer_active over it and while dragged; a timeline (the replay's bar, the pause
  menu's and the rewind's) is scrub; a thing picked up and moved freely (the emblem's square, the machine on its
  stand) is its own kind (MENU_LOOK_GRAB) shown as pointer_active for now (owner 11-28: the claw dropped; grab /
  grabbing stay in set/, unused by the menu).
  Nothing uses text or not_allowed yet: the menu has no text field and no row that refuses (the rows not built yet
  still take the press and show it).
- **At rest.** The rule is the recomp's own (`fzgx::strip::Pointer`, port/core; `app_core_pointer_rest`): with no
  screen taking the pointer (a race, the menus over the demo race) it hides once it has rested over the picture for
  2 s, and is back at its next move or press; never hidden off the picture or while the F1 panel is open. A screen
  that takes it (the Garage, the editors to come) keeps it shown. Hidden too while the pad's analog cursor is the
  pointer (the system pointer is not where the pointer is) and for free_cam (the game is to draw its reticle).
- **Windows** (app_window.c, app_cursor.c): each image made into an HCURSOR the first time it is shown
  (`CreateIconIndirect`: a 32-bit top-down DIB section of the straight-alpha pixels and an all-zero mask), the size
  from `GetDpiForWindow` (96 the 64 px, 144 the 96, 192 the 128; any other DPI the nearest to 64 * dpi / 96, a tie the
  larger: 120 the 96, 168 the 128), answered at `WM_SETCURSOR` and set at once on a change while the pointer is over the window; busy's
  frames every 110 ms. Windows draws them at their own size: the player's "pointer size" setting does not scale them.
  `APP_CURSOR_LOG=1` says each change of look (kind, size, DPI, shown or hidden and why); `APP_CURSOR_DPI=N` takes N
  for the window's DPI (tests).
- **DPI awareness**: per-monitor v2 from the start, declared by the recomp's own manifest
  (`port/moderngekko/src/runner.manifest`), which the Windows link embeds (`lld-link /manifest:embed
  /manifestinput:`, fastbuild.py and build-win.sh; lld-link merges it with its default manifest, `asInvoker`, as
  MSVC's link does for the runner). Before (checked 2026-11-14): the program declared none, the window was made
  DPI-unaware and the process turned per-monitor v2 only when Aurora's SDL started its video
  (`SDL_InitSubSystem(SDL_INIT_VIDEO)`, before the first frame; Windows then reported the window per-monitor v2 too),
  so on a scaled screen the window's size (`GetMonitorInfo`, read while unaware) could have been the scaled one. Now
  the window is made aware: `window: made with the thread's DPI awareness per-monitor v2, its own per-monitor v2,
  its DPI 96` and `GetDpiForWindow` right from its making at any scale. At 100 % (the owner's primary, DPI 96)
  nothing differs: the window 2560x1440 as before, the demo's trace and states equal, wincheck PASS.
- **Linux** (since 2026-11-17, native/linuxwin): the shown window's cursor is app_window_sdl.c's: each kind and size
  as `SDL_CreateSurfaceFrom(size, size, SDL_PIXELFORMAT_ARGB8888, ...)` + `SDL_CreateColorCursor` on SDL's thread (one
  cursor per kind, size and busy frame, cached), `SDL_SetCursor`/`SDL_HideCursor`; the same look rules, the busy frames
  by time, the size from SDL's window scale (or `APP_CURSOR_DPI`), the same `cursor:` log lines. The rest rule is
  port/core's, the same on both. README "The Linux window".
- **Checked**: `scratchpad/cursorbuild/test/cursortest.exe` made every kind at every size and frame through
  `app_cursor_win_make` (129 images): every hotspot as the table's, every colour bitmap read back (GetDIBits) equal
  to the embedded pixels and, written to PNG, to the source PNGs; drawn by Windows (DrawIconEx) on grey and magenta
  within 1 of a straight-alpha blend (an alpha probe, white at 128 and green at 64: drawn as the straight blend, far
  from a premultiplied one). In a hidden, muted, paced run with the virtual pad's right stick driving the analog cursor
  across the main page's rows, the log's look went pointer -> pointer_active -> pointer at each row's edges (SOLO,
  ONLINE, GARAGE, REPLAYS, OPTIONS), 32 px at the window's DPI 96; with `APP_CURSOR_DPI=144` and `192` the same at 48
  and 64 px. The demo's trace and states (1682 steps) byte-equal to menu-dev's program (5b7deb16), menu off and on.
  Not checked by an agent: the pointer on the screen, the rest hide and its return (the mouse is the owner's).
  The 1.3x set (2026-11-15, native/cursor13): cursortest.exe again, 129 images at 42/63/84 made, hotspots as the
  table's, readback exact, drawn within 0; the DPI pick 96 -> 42, 120/144 -> 63, 168/192 -> 84; the hotspot pixel the
  same colour as in the old set (pointer tip, cross centre, eyedropper tip, text bar). A hidden paced run (wincheck,
  1200 frames, PASS) logged `cursor: 129 images embedded, every kind at 42, 63 and 84 px` and `pointer at 42 px (DPI 96)`.
  The 2x set (the same day, same branch): cursortest.exe, 129 images at 64/96/128 made, every hotspot as the table's,
  readback exact, drawn within 0; DPI 96 -> 64, 120/144 -> 96, 168/192 -> 128; a hidden paced run (1200 frames, PASS)
  logged `every kind at 64, 96 and 128 px` and `pointer at 64 px (DPI 96)`.
- **Not yet**: the game-drawn pad pointer (below), the eyedropper's live swatch (its bulb is drawn green: a new
  cursor per colour, `DestroyCursor` the old), clicks on the menu's rows, and any screen using the kinds beyond
  pointer and pointer_active.

**The game-drawn pad pointer** (not built; the design's CURSORS.md, "what it needs from menu_gx.h"): while the analog
cursor is the pointer the system pointer is hidden, and nothing draws one yet. It is a sprite drawn into the game's
picture after `draw_menu()` and before `menu_tune_draw()` in menu.c's overlay (after `gfx_draw_mark(MENU_MARK(0))`:
fixed to the view, outside the halo pass), by a new call (e.g. `menu_pointer_draw()`):
- the sprite: `menu_gx_image_new(48, 48, MENU_GX_RGBA8, 0)` filled once with `menu_gx_image_write` from the embedded
  `pointer_48` (or 64) image (RGBA bytes from the ARGB words), drawn with `menu_gx_image_rect` after `menu_gx_2d()`;
- its rectangle in EFB units, not square: the EFB (640x448 here) is stretched to the picture, so a 48 px sprite is
  48 * efb_w / picture_w wide and 48 * efb_h / picture_h tall (`app_window_width/height`, `app_picture_shape()`,
  `menu_gx_efb_width/height()`, as `pointer_read` maps the mouse), the hotspot's offset scaled the same;
- optional, from the design: a trail (`menu_gx_draw(MENU_GX_STRIP, ...)` through the last ~7 positions, fading), a
  target ring (`menu_gx_line` arcs; a small `menu_gx_arc` helper), and on the emblem canvas the snapped footprint
  (`menu_gx_hit`'s u, v give the cell).
It shows a frame after the stick moves (about 4 ms at 240 Hz), fine for a stick.

**Not yet:** DInput joysticks (Dolphin's DInput backend for non-SDL pads), the mouse, the expression language's
functions (`if`, `toggle`, ...), the launcher's controller helper (`--controllers`, the runner's controllers.cpp RunControllerHelper: the JSON-lines
helper the launcher's Controller page talks to) and the core's netplay sessions (the per-player delay applies in the
image's capture; native sessions run no player seat yet).

## "Not responding": the window's pump and its watchdog (native/click-hang, 2026-11-15)

- **The fault.** The owner's menu-dev run (11:26, Windows' Application log: "Application Hang", event 1002) faded white
  and offered to close the program after a click, while the game and its pictures went on. The window's thread (the
  game's, which made it) took its messages every frame with PeekMessage, but Windows counts a thread as not answering
  when for 5 s it has neither waited for input nor taken a message: an empty PeekMessage is neither. Hidden runs with no
  input: `IsHungAppWindow` true from ~5 s on, for the whole run (hang-mode0); a click then goes to Windows' ghost of the
  window, never to the program, and the window stays "hung".
- **The fix** (`app_window_pump`): each pump first waits for input with no time to wait
  (`MsgWaitForMultipleObjectsEx(0, .., 0, QS_ALLINPUT, MWMO_INPUTAVAILABLE)`), the wait Windows counts; the waits for
  Aurora (its start, the pictures drawn: `gfx_config.pump`) pump too. The recomp's window answers by getting messages
  all the time (its own thread's loop every millisecond and its timers, moderngekko frame.cpp, Dolphin's
  `PlatformWin32::MainLoop`); the window stays on the game's thread here because everything its procedure touches
  (the menu's and the tuning panel's input) is that thread's.
- **The watchdog** (`app_watch.c`, always on, `APP_WATCH=0` off): a thread that wakes every 200 ms. More than 1 s
  (`APP_WATCH_MS`) without the messages taken: "window: stall: ..." with the window thread's stack named from the
  .pdb (dbghelp), again at 5 s, then "answers again" with the length. `IsHungAppWindow` true is said on its own line
  with a stack. The longest time between two pumps is said at the end.
- **A test's mouse**: the menu script's `KEYS@X,Y` (picture fractions), `m`/`n` held, `w`/`v` a wheel notch, `?N` a
  random click every N frames (some dragged): messages posted to the program's own window (`app_window_test_mouse`),
  never the real mouse. A hidden run's Folder row says the folder and opens no Explorer.
- **Proof**: idle 1500 frames paced (fix-idle1) no not-answering; click runs fix-clicks1 (10000 frames, 1111 clicks:
  the Garage's five stations, Options) and fix-clicks2 (9500 frames, 1445 clicks and 48 wheel notches over Options'
  eight tabs, the Folder row, the Garage's stations and shelves): Windows never counted the window hung, the longest
  time between two pumps 157 ms (at the start). The demo's trace and states (1682 steps) byte-equal to menu-dev's
  program, menu off and on. Scripts: D:\FZero\hang-runs\clicks1.txt, clicks2.txt, idle.txt.

- **Focus** (the owner, 2026-11-15: "for a frame the window loses focus and the taskbar shows"): each
  WM_ACTIVATEAPP, WM_ACTIVATE, WM_SETFOCUS and WM_KILLFOCUS is said in the log with the frame; on a loss the window in
  front and its program (PID, path, class, title). A hidden run's window (RECOMP_NO_SHOW=1) is WS_EX_NOACTIVATE |
  WS_EX_TOOLWINDOW at the bottom of the z-order (never the foreground, no taskbar button: the recomp's focus guard of
  2026-11-05), and Aurora's own SDL window is never-active in every run (AURORA_WINDOW_NEVER_ACTIVE, the pipeline
  build's hint). Checked on a hidden run (focus-h1) by a read-only window listing: ours 0x08000080, Aurora's
  0x08000180, nothing visible, the foreground the owner's; no activation line in its log. Windows programs started
  from WSL (powershell.exe, cmd.exe) have no console window (GetConsoleWindow 0), so the house's process queries do
  not flash one. Not proven yet: what took the owner's focus; the next player log names it.

## A hang: its dump, and the close that always closes (native/hang-close, 2026-11-20)

- **The fault.** The owner's menu-dev run, 11:29 (`data\Logs\piconet.held1.log`): a replay's deadlock, the game's
  thread in `Mtx_lock` under `fzgx::net::FrontStart` (scrub_front.cpp:460) for good. The watchdog said the stall at 1
  s and 5 s, but the window's messages are taken on a thread of its own (native/click-hang's window thread), so
  Windows still counted the window as answering: no "Not responding", no offer to end it, and Alt+F4, the X and the
  taskbar's Close were queued for the game's thread, which never took them. It ended by its PID about 70 min later.
- **What others do.** Chromium's hang watcher and its "kill on close" of a renderer that does not answer, Firefox's
  hang monitor, a game's watchdog thread: a thread of the program's own notices, writes a dump, and a close the
  program cannot take ends the process. Nothing is shown (the owner: "Let the UI speak").
- **The hang** (`app_hang.c`, run by app_watch.c's thread every 200 ms; Linux a thread of its own made with the
  window): 5 s without a pump (`app_hang_pumped` in `app_window_pump`: every frame and Aurora's waits) is a hang,
  except before the first pump, during a crash's report or the last resort (`app_crash_crashed`,
  `app_last_resort_said`: their boxes run on the game's thread), during the program's end (its own bound), and while
  the game's thread names its long work (`app_watch_doing`; no caller yet). The other long waits pump or run frames
  (loads, the first start's disc screen, the graphics' preparation on Aurora's threads, the file dialogs on SDL's
  thread): the owner's logs show at most 218 ms between two pumps outside these two faults. Then one dump
  (`app_crash_hang_dump`): `data\Logs\piconet-hang YYYY-MM-DD HH.MM.SS.dmp` by the crash's writer made at the start
  (`--crash-dump PID ASK`, the ask's kind ASK_HANG), asked from a thread of app_crash.c's own (`hang_thread`) so
  neither the watch nor the window waits on it; MiniDumpNormal + ThreadInfo + UnloadedModules + HandleData +
  ProcessThreadData (every thread's stack and state, the handles a thread may wait on) with a comment stream saying
  the hang; no exception. Its line: `hang: the dump is PATH (N bytes, written by the writer made at the start in T
  ms): Piconet hang: the game's thread has run no frame for 5156 ms (frame 899)`. When the pumps come back: `hang:
  the game's thread runs again after N ms without a frame (to frame F)`, the writer made ahead again (a crash later
  still allocates nothing) and the hang dumps pruned. The newest five hang dumps are kept (four at the start and
  after a hang, so the next makes five), apart from the crash dumps' five. A crash during a hang's dump takes the
  fallback writer (`s_writer_taken`). Linux: the line only (a core file is the system's business, as a crash's).
- **The close.** Windows: WM_CLOSE on the window's thread queues the close as before and starts a 250 ms timer
  (`CLOSE_TIMER`, `app_hang_close_asked` / `app_hang_close_tick`); the watch checks the same each 200 ms (with
  `APP_WINDOW_THREAD=0` it is the only clock). Linux: the window manager's WM_DELETE_WINDOW goes to the program's own
  X connection, read on the game's thread; the watch peeks the bytes waiting on that socket (`recv MSG_PEEK`: no Xlib
  call off the game's thread, nothing taken) for a ClientMessage for the window whose first word is WM_DELETE_WINDOW;
  SDL's own CLOSE_REQUESTED, if one comes, is noted from SDL's thread. A close the game's thread has taken
  (`app_window_closed`) is the healthy path, unchanged: Windowed's place saved, the clean end. Not taken in 2 s
  (counted from the first pump when asked during the start), or asked while a hang is declared: the dump if none was
  written for this stall (begun as soon as a close meets a stall of 1 s, so the end at 2 s does not wait for it;
  5 s at most), `hang: the program ends now: WHY; N ms since the game's last frame (frame F); its dump: PATH`, and
  TerminateProcess (`sim_os_exit(0)`; Linux `_exit(0)`). Exit code 0: the player asked for the end, and run.cmd's
  "The program stopped with an error" and its pause are for a nonzero code; nothing is shown. The lines go out by the
  system's own write (the hung thread may hold a stream's lock); the log is unbuffered (`_IONBF`), so nothing waits
  to be flushed.
- **The end.** `app_hang_ending` at "the program ends" (app_main.c): what follows (the sound's fade, `app_step_finish`,
  `app_gfx_end`, Classic's start again, exit's handlers) gets 5 s with no sign of life, counted from the end's start
  or its last pump (its waits for Aurora pump), and 30 s in all; then the dump, `hang: the program ends now: the
  program's end has not moved for 5 s` (or `took over 30 s`), the same end. The first form was a flat 5 s: a healthy
  Linux close under lavapipe (xwrap88) was ended by it, the end still waiting for Aurora's drawing and pumping 10 ms
  before; with the stillness rule it was still ended (5.1 s unpumped, Aurora's stop behind lavapipe's compiles), and
  without the watch (`APP_WATCH=0`) that end took 7.5 s: Linux gives 10 s. Windows' clean end measured 0.5-0.6 s (a
  close mid-way through the graphics' preparation too). A close taken whose end has not begun 15 s later (Classic's card hold
  is 10 s at most), or a hang after the close was taken: the same. Not bounded until native/r070-fix-a: the DLLs'
  detach inside ExitProcess (the watch's thread is gone by then); since then there is none (below). A watch that
  itself woke more than 2 s late (the PC slept) judges nothing that time.
- **The end after the handlers (native/r070-fix-a, 2026-11-20).** The clean end was `exit(0)`: exit's handlers, then
  ExitProcess, which kills every other thread where it stands and runs every DLL's detach; a detach waiting on what a
  killed thread held, or a fault there, never ended (the crash's hook then waited 25 s for its thread, already gone,
  and INFINITE for a box nobody could show): a windowless process, Velopack's Update.exe waiting on its PID. Now every
  end of ours is `app_exit(status)` (app_launch.h: app_main.c's end and main's return, app_original.c's two ends,
  OSResetSystem, `app_fail`, app_step.c's two): it arms the last atexit handler (`exit_code_at_end`, registered first),
  which says `app: the end: every handler has run; the process ends now (exit code N)`, flushes and ends the process
  by `sim_os_exit` (TerminateProcess; Linux `_exit`). An exit nobody of ours asked for (a library's `exit()`) goes on
  as before. app_crash.c keeps its crash thread's handle: a crash with that thread gone says so and waits for nothing;
  every wait on it ends with the thread too (`WaitForMultipleObjects`). APP_SAMPLE's atexit is now registered after
  the end's, so it still runs. Proof (Windows hidden, `D:\FZero\r070fixa-test\LB1`): a plain hidden run of the
  branch's head ended with that line and rc 0; `APP_TEST_CRASH=end,gone` (the crash's thread ended as ExitProcess would, then a fault in
  the last handler): `crash: no dump and no box: the crash's thread is gone (the process's end killed it)`, rc 70 in
  10 s in all (600 frames); `APP_TEST_CRASH=end` (its thread alive): the dump written by the writer made at the start
  (197031 bytes, 375 ms), rc 70.
- **Test switch.** `APP_TEST_HANG=FRAME[,MS]`, `APP_TEST_HANG=Ns[,MS]` or `APP_TEST_HANG=end[,MS]` (logged at the
  start): at frame FRAME (app_frame), N seconds after the first frame, or at the program's end
  (`app_hang_ending`), the game's thread takes an SRW lock it already holds (Linux a normal mutex twice): a deadlock
  for good, or with MS a wait of MS ms (a hang that ends). A test's close: `tools/wmclose.exe PID` posts WM_CLOSE to
  that exact PID's own window (class PiconetNative), as Alt+F4 does; built from `tools/wmclose.c` (its header).
- **Proof** (2026-11-20; Windows hidden runs, `--show` with RECOMP_NO_SHOW=1, muted, `--data` and PICONET_* throwaway,
  under D:\FZero\hang-runs; c3b8805d's program unless said; times by the harness's clock from the post to the
  process's end, interop included):
  - `APP_TEST_HANG=900`, a close 1 s after `hang: the dump is`: the dump at 5.1 s (1750597 bytes, 234 ms), the
    end 0.23 s after the post, `a close while the game's thread hangs`, rc 0. cdb.exe opens the dump: its comment
    `Piconet hang: the game's thread has run no frame for 5110 ms (frame 899)`, 60 threads, thread 0 in
    `RtlAcquireSRWLockExclusive` from `test_hang_now` / `app_hang_frame` / `app_frame`, 751 handles by type.
  - The same, the close 1 s into the hang: the dump begun at the close (1062 ms without a frame, `a close asked`),
    `the close was not taken in 2 s`, the end 2.29 s after the post, rc 0.
  - A healthy close (no hang, frame ~1150): `the window was closed; the program ends`, the end's lines and exit's
    handlers (`the longest time between two takes ...`), 0.36 s, rc 0, no hang line. Windowed (APP_WINDOW_MODE=1,
    dd719671+changes): the same, and settings.json holds the window's place. (A close mid-way through the old graphics' walk
    took 0.50 s.)
  - `APP_TEST_HANG=end`, 600 frames: `the program's end has not moved for 5 s`, its dump, rc 0, the process gone.
  - `APP_TEST_HANG=900,7000` (dd719671+changes): the dump at 5.1 s, `runs again after 7187 ms`; a new
    `--crash-dump PID ASK` writer, made at the recovery, listed under the game; the run to its frame limit, rc 0.
    `APP_TEST_HANG=400,6000` with six old hang dumps and a crash dump in Logs: two removed at the start, the third
    after the hang; four old hang dumps and the new one left, the crash dump untouched.
  - The try build (hang-try-1452) on a copy of menu-dev's data with `APP_TEST_HANG=20s`: the hang at frame 1260, a
    close 1 s later, the end 2.39 s after the post with its dump.
  - Linux, xwrap88's own Xvfb (lavapipe), `APP_TEST_HANG=25s` and xkeys' WM_DELETE_WINDOW 1 s into it: `the close
    was not taken in 2 s`, exit 0 2.26 s after the close was sent. A healthy close: `closed (the window manager's
    WM_DELETE_WINDOW)`, the clean end in 5.25 s, no hang line.
  - `land.sh --dry-run` (LAND_DRY_NAME=hangclose-test): the start check passed, the exact gate 7 of 7 byte-equal.

## The disc's files kept open (garagefreeze, 2026-11-15)

The owner's freeze leaving the Garage: the window stood 4891 ms (the watchdog's "4891 ms without its messages taken"),
its stack in `_wfopen`'s CreateFileW (NtCreateFile) under `read_now`, from the restore swap's pilot load
(fn_1_A7294/fn_1_A744C, a DVD read). Every DVD read opened its file anew; on a cold disk or under a virus scanner one
open can take seconds, on the window's thread.
- `app_disc.c` keeps each file open after its first read (`app_disc_kept`), as Dolphin opens the disc image once and
  serves every read from it (DiscIO's BlobReader): at most KEPT_MOST (192) at once, the least recently used closed past
  that. A read takes its handle out of the table and gives it back after, so the background race's I/O thread and the
  shown race never share one (the lock is held only to take and give back). `app_disc_counts` (`app_dvd_counts`):
  files opened and reads served. Test switch `DISC_KEEP=0`: every read opens its file, the way before.
- The Garage's leave no longer swaps a build the seat races already (menu README "Route C", `racing_already`).
- Measured (hidden lockstep, `D:\FZero\garageswitch-in\leave3.txt`: three leaves, the first after only looking at
  another machine): before, each swap 4-8 ms with 6 files opened; after, the look-only leave makes nothing (0 ms), a
  real change 3-4 ms with 1 file opened (one never read before: still opened on the window's thread; the Garage holding
  its own models, native/instances, takes that away). The whole 3330-frame run: 43.6 s with every read opening its
  file, 24.3 s with them kept. The watchdog was quiet in both (a warm disk here: the owner's seconds were the cold open).

### A disc image read in place (native/storage-iso, 2026-11-16)

`--disc` (and the player's "game disc" setting, through `app_disc_open`) also takes a plain ISO/GCM image, told by its
first bytes. It is opened once (one handle, the way Dolphin's BlobReader holds an image) and every read goes to its
file's place in the image with a positioned read (Windows ReadFile with the offset in an OVERLAPPED, else pread), so the
background race's I/O thread and the window's thread share the one handle. The table the game sees is the image's own
(the retail one, as the hand-extracted folder's sys/fst.bin), so a run from the image is byte-equal to one from that
folder (port/native/disc/M2DISC.md "The image read in place": the traces, the states and the picture sums, and the
timings). `app_disc_probe` / `--disc-probe PATH` says whether a path is a usable disc (a sentence when not), without
keeping it open.
- Everything reads through app_disc, never a host path: the game's DVD reads, the system files (boot.bin, bi2.bin,
  fst.bin, main.dol: an image has no main.dol.orig, its main.dol is the retail one), the music and the sound banks
  (app_music.c, app_sound.c), the menu's art (app_menu.c), the core's reads (app_core.cpp), the files told to Aurora
  (`app_disc_name`: the path under files/), the rays' models again (app_dvd.c), and (until render1-vk20) the walks over every model
  file: they listed the disc's table (sorted as the runner's walk of files/ was: the same 1766 files, 248 MB as the folder
  walk) and read with `app_disc_read_aside` (a folder's file opened and closed, not kept: the kept files stay the
  game's). `app_disc_host_path` is -1 for an image; nothing calls it for an image's file.
- The counts with their times (`app_disc_stats`) and `disc: WHAT at T ms: ...` lines (`app_disc_mark`: T since the
  process started) at the boot's files, the menu on, each load of the shown race ending (`a load ended (N frames
  showed nothing, M ms)`), the Garage's swap, CHOOSE's machines and the stand (its line says `loaded in X ms`), each
  course switch's race at its gate, a race from the menu and its go; the graphics' preparation says how long its walk
  read the disc. `DISC_ISO_MAP=1` maps the image instead of reading by place (measured: no better; not the default).

## A race from the menu (M0, native/m0, 2026-11-14)

Solo -> RACE -> START races the CPUs in the same process and hands back to the menu over the demo (the study, the
choices, the deviations and the proofs: `M0.md`). The demo hands back as at its course switch; at the title request
`app_direct.c` enters the core again (`app_core_race_begin`: fzgx::Shutdown, fzgx::Init with the launch text the
launcher would write for a practice with 29 CPU seats, read by fzgx::ParseLaunchFile) and sets the race up as a
launch file's; every native race hands back to the title (set-up +7 = 10), where `app_core_race_end` and the demo's
saved window bring the demo back. Leaving the results (state 8) sets the session's +0xA30 as the image's `leave`
does (app_step.c), so the core stops (session.cpp LeaveTheResults): a launch file's process ends there as the
recomp's does, and a race from the menu hands back to the title by the demo's hand-back instead. `--bundle DIR` names the mod bundle (needed for a race). Tests:
`APP_RACE_LAUNCH_OUT=PREFIX` (the text as PREFIX-N.json), `APP_CORE_WINDOW_RACE=PREFIX` (the window after Init),
`APP_RACE_SEED=N`, `APP_RACE_LAPS=N`, `APP_RACE_HANDBACK_AT=N` (the race hands back after step N, as if it were left), `APP_GATE_DUMP=PREFIX`
(the arena before every race's step 0, the demo's, a playback's and the core's: PREFIX-N.ram/.l1/.win/.lc/.hw/.aram),
`APP_TITLE_DUMP=PREFIX` (the same at each title request, heap 1 just made), `APP_FRESH=off` (the next section's reset
left out).

## A race in this process starts as a fresh boot's (native/fresh, 2026-11-15)

Every Piconet race starts from a fresh boot: the recomp's process, a native launch file's start, online, practice and
replays alike. A race started in this process (Solo -> RACE, a race of the lobby) did not: it followed the demo, or
an earlier race, and the game does not clear what its races are built from. Two natives that had shown different demo
courses desynced online from step 0 (NETRACE.md, "Known desync"). This is the game's own behaviour on a console too:
there a race after another starts from what the last one left (the locked cache is never cleared). Piconet resets it
because every other start of a race is a fresh boot; whatever starts a race in the same process later (a practice's
retry done by us rather than by the game, a rejoin) must make the same choice and go through the same reset.

**The cause.** The course-spline workspace, fn_1_14F04's `*0x801A66CC + 0x1B0`, lies in the locked cache
(0xE0000000). fn_1_17920 fills only the fields the segment's kind uses, and fn_1_8A1B4 copies 0x80 bytes of it into
every progress record (`memcpy(p, frame->unk_400[branch], 0x80)`, car.c). A course-1 race after a course-3 demo
therefore raced with course 3's P+0x3C/+0x40 (80.0, 60.0; the traceStates block +0x65C/+0x660), and its checksum
differed from step 0. A fresh boot has zeros there. Found by a write watch on that word: fn_1_23640 clears the record,
then fn_1_8A1B4's copy writes the old values.

**The reset** (`app_fresh.c`, called from `app_direct.c`'s title request). At the boot's first title request, the
moment every boot sets its first race up, the program keeps the state the game carries between races. A launch file's
boot and the demo's give the same bytes there (18 differ: the generator word the shuffle writes, the clock's date).
At a later title request whose race is in this process, it puts that state back:
- main.rel's .data and .bss (the game's state: the race block R, the setting table, the game-state blocks, the
  cameras, the effects' generator, the stage clock, the mode machine's words) and the locked cache, before the core is
  entered again for the race;
- the mode heap (heap 1: its first cells and its one free cell, as fn_1_451C makes it again from the same base),
  right after fn_1_451C. The program stops if the heap is not laid out as the boot's.

The game's own steps from there to the set-up then run again on those bytes, as at the boot: the title's sound start,
fn_1_F79C8, and the save's defaults (fn_1_4FEC, fn_1_C3378, fn_1_F7A20, which the boot runs once). Neither place holds
anything live at that moment. main.dol's state is not put back. It holds the SDK's and the middleware's live state
(OS, GX, the AX voices, the sound manager, CRI, VI, DVD); the only race state there is the executable's generator,
which the image's shuffle writes every frame up to the race. ARAM is not put back either: the sound manager in main.dol
still holds the common pack it loaded at the first title request, so ARAM must keep it (putting ARAM back left 464 KiB
of PACK0 missing).

**What is still different at step 0** (fresh launch file vs. the same race from the menu, Linux, every case below):
- main.dol, about 10 KiB: the AX voices and mixer (fn_80020-80026's buffers), AXFX, the sound manager (0x80193B48),
  CRI/ADX, DVD, GX's gxData and FIFO pointers, VI's counters, the OS time. Sound (OUT), drawing, and live device state.
- Below heap 0 (0x80425D1E, 0x80425EC0, up to 26 KiB): the shadow map's draw list, entries with fn_1_57E84's
  callbacks (drawing; dead entries, with their pool's words in .bss put back).
- Heap 0, up to 75 KiB: the sound driver's two first cells (0x804B5740, 0x804DD760) and the AX effects' delay lines
  (the cells of 0x1C20, 0x1F80, 0x24A0, 0x700, 0x280 bytes; sound).
- Above heap 1: the frame buffers 0x8155B000.. (drawing). The hardware page: 11-14 bytes of CP/PE/VI/PI registers.
- main.rel .bss, about 300 bytes: the sound driver's records with time stamps (.bss 0x6EA9F.., 0x6EE23), the task
  manager's time words (.bss 0xD84..0xDA0), the countdown camera's aspect (.bss 0x26C4D), and `.bss 0x50D4` (R+0x14A4,
  frame-count-dummy). That last one is a time value that the race map lists as read by a step (dummy_count_up, Time
  Attack's invalidation). Every boot has its own clock (the recomp's and the native's fresh boots differ there too),
  so it is not reset. Rewinding the virtual clock under the OS's alarms would not be safe.
- main.rel .data, 3 bytes: the burner's counter (.data 0x2A7E0; race map: shared, "consistent enough").
- Heap 1, 2 bytes at 0x813B4824/864: a texture object's image address (drawing). A few date bytes (the RTC).
- Heap 2, 3 bytes on course 16 only (0x80B45068): the m[0][0] of a projected light's texture matrix, which
  C_MTXLightPerspective writes from the view's aspect (0.72 in the fresh start, 0.54 from the menu: the 4:3 and the
  16:9 aspect). The countdown camera's aspect in .bss differs in the same way. This is drawing only.
- ARAM, after a demo on another course or an earlier race: sample data no pack of this race uses (sound).
No state the race map classes SIM differs. The checksum, the machine blocks and the progress records are equal from
step 0 in every case.

**Proofs** (2026-11-15, Linux unless said). A Solo race from the menu (a core practice with 29 CPUs; the menu has no
separate practice start) was compared with the same race's launch file in a fresh process. The trace and the states
were equal over the whole race in each of these cases:
- after demo course 1, 3 or 9 (1651 steps);
- after a Garage visit (716);
- after ten demo races on nine courses (726);
- course 16 after demo 3, and course 8 after demo 9 (1651).
Two races in one process (the first handed back at step 900, `APP_RACE_HANDBACK_AT`, then a second from the menu) were
both equal to the fresh start: 930 steps and 695 (to the frame limit). `APP_FRESH=off` gives the old difference at step
0. Online on a local server, with a different demo before the match on each side, the steps differing were 0:
- two Linux natives after demo 1 and 3: 0 of 6946, states 0;
- a Linux native after demo 3 and a Windows native after demo 1: 0 of 6912, states 0.
The server logged no desync line, and the recomp's playback of the demo-3 side's replay differed in 0 of 6946 steps.
Unchanged for a start that is already fresh:
- the Windows trace set (demo, f2, mines, 30 custom seats, practice) is byte-equal to 39b3bda5;
- wincheck plain and practice PASS, and AX `--exact` against 39b3bda5 has 1701 of 1701 sums equal;
- the 9 test replays are byte-equal to 39b3bda5, and 7 of them are equal to the recomp (0 differ);
- m14 forced is equal to the recomp's forced-whole run (7676 lines, 0 differ).

**The demo after a race starts from the boot's state too** (native/crashm4, 2026-11-15). The owner's second race of a
lobby faulted as the demo handed back to it: `sim: memory fault (a read) at guest address 0xF2816640`, pc in
fn_1_B6B28 (the card's messages, drawn each frame: `names[0] = w->unk_8C->unk_3F` with the card driver's entry 0,
.bss 0x716C8, busy). The cause: leaving a race's results starts the game's own save of its data (archive.c fn_1_131154
-> memcard.c fn_1_C24A4 -> the card task fn_1_AA6D8(0, 0, ..), its work at 0x8145C680 in heap 1). In the recomp the
race's process ends there (the core's stop); natively the game runs on to the title request, where fn_1_451C makes
heap 1 again under the running task, and the demo after the race kept the race's .bss with the entry still pointing
at the work. Its +0x8C became 0xF2816601 (the new heap's bytes), read the next time the demo handed back. Every race
of the lobby left at its results starts that save, so the first race after the boot was always fine and the second
faulted (the 30 seats of the owner's second race had no part: their set-up comes after the fault). The fix: at the
title request after a race in this process, main.rel's .data and .bss, the locked cache and heap 1 are put back as at
the boot (`app_fresh_put_game` in next_race's hand-back, as for a race), so the demo after a race is the boot's demo,
and the race's save is dropped as the recomp's process end drops it (the player's record is not written by it, as in
the recomp). Checks (Linux): two races of a lobby left at their results on a local server (cpu-fill always, 30 seats,
1 lap) faulted at the same address before (t1) and race on after (t2: m3 to its results, the demo, m4 started; the
card entry idle again at the demo); a Solo session of four races handed back at step 600 with the demo between, trace
and states byte-equal to native/dev's program over all 2774 steps (APP_RACE_SEED=7), each race equal to the first; a
Solo race run on 7939 steps (no hand-back) byte-equal too.

**A race in this process starts on its stat pack** (native/packfresh, 2026-11-16). A race from the menu with a stat
pack (online, a replay of the Replays page, Solo) gave most racers the disc's machine: the recomp-recorded m27 (GX
Unleashed) played from the menu differed from step 0 (`of 30 racers 7 hold their machines' weights from it and 23
another`), standalone it differed in 0 of 5396 steps, and native online recordings made from the menu did the
reverse. Two causes:
- *The racers are made before the pack is laid.* Racer creation (fn_1_83070 -> fn_1_82EDC) copies each racer's 45
  words from the car data's mapped view (0x23800000) once, in the frame the race is set up. A fresh boot's core lays
  the pack (port/core stat_pack.cpp, boot::OnFrame) in every frame before its title request. Natively the frame's
  tick (app_mode_hook -> app_core_tick) runs before next_race enters the core for the race, so the frame's tick was
  the demo's, the set-up ran right after in the same frame, and the pack came a frame late: every block word the
  pack changes (weight, the grips, the hover points, ...) was the disc's, and the words worked out of them at
  creation (+0xAC.., +0x220.., the corners) too. The fix: `app_core_race_entered` (app_core.cpp) runs the race's
  FrameTick once right after the core is entered (next_race: Solo, Online and the Replays page's
  replay; any new start of a race in this process takes the same call), so the race's words are in place as in a fresh boot. The run ahead's tick is not run again.
- *The pack outlived its race.* The pack is laid only where it has values and nothing put the car data back, so a
  race after a pack race (or the demo after it) raced on the old pack's values, and a seat's own row
  (const_pack.cpp LaySeatRows: "starts from the disc's block") started from them. The car data
  (SIM_CAR_DATA, 0x6000 bytes, the facts table's CAR_DATA) is now kept with the boot's state and put back with it
  in `app_fresh_put_game`, and its mapped view with it (app_os_mapping_written).

Checks (Linux, 2026-11-16; tests: `APP_RACE_STATS=FILE[,FILE..]` puts a pack on the N-th race from the menu, "-"
none; the arena dumps carry the mapped view as PREFIX-N.map):
- Solo from the menu with GX Unleashed (course 1, seed 7, 1 lap, after demo course 1) against its launch text in a
  fresh process: before, trace and states differ at step 0 (25 of 30 weights); after, 1726 of 1726 steps equal in
  trace and states, 30 of 30 weights. The whole arena at step 0 differs from the fresh start only where a race
  without a pack does (the list above: main.dol, below and in heap 0, the frame buffers, 307 bytes of .bss, the two
  texture-address bytes in heap 1; the car data, its view, the locked cache and the window equal).
- Two races in one process, the first with the pack and the second without (APP_RACE_HANDBACK_AT=300): each equal
  to its fresh twin over 300 steps, the car data at the second's step 0 the disc's.
- Without a pack (before and after): the menu race equal to its fresh twin over 1726 steps, the after-race equal to
  the before-race and the demo before it equal too.
- Replays from the menu (native/replays merged in a test branch, the call added there): m27 5396 of 5396 steps 0
  differed (10387 differed with native/replays' own program); m14 1198 of 1198, 0; m102 5139 of 5139, 2 differed at
  the scrubber's front edge (steps 644-645), which a standalone playback with the scrubber shows as well (steps
  723-724; 0 without it), so it is the scrubber's, not the start's.
- Online on a local server (integ-061's Online.Server with `--stat-pack gx-unleashed.fzstats`, 2 laps, course 1,
  8 bots `--ai`): two Linux natives after demo courses 3 and 1, 6719 steps both, checksums and states 0 differ, no
  desync line, 10 of 10 weights on both. Each side's recording played standalone natively: 6745 and 6719 steps, 0
  differed, states equal to the race's; side A's in the recomp (rollback-rc's 0.6.5 runner): 6745 of 6745, 0
  differed, 10 of 10 weights.
- Native recordings made from the menu before this (unreleased dev builds, m83 and others) no longer play exactly:
  accepted (no compatibility path for unreleased builds).


The RACE page (M1): COURSE, MACHINE, LAPS (1 to 99, default 3: the launcher's Laps stepper, Online.Protocol
HostRules.Laps; its Unlimited is left out, a race against CPUs with no lap count has no end yet), CPU LEVEL (Novice,
Standard, Expert, Master, default Master: HostRules.CpuLevel, the launcher's names), START. The launch text carries the
laps in `setup.laps` and the level in `setup.rules` (the whole RaceRules record, as PracticeMatch.cs writes it; at
Master the race block is the one M0's text without rules gave). The build raced stays chosen: back at the demo's gate
the followed seat races it when it is not already its build (menu.c race_back, the Garage's own garage_race).

After a race from the menu (M1) the menu comes back on the race's choices, as the game's own practice menu after the
results offers Retry, Select Course and Quit: RETRY (the course again, the same options, new seeds), NEXT COURSE (the
next of the RACE page's courses, which steps on with it), MAIN MENU; B goes to the RACE page to change an option. Each
race is set up through the same hand-back as the first (the demo between, until the menu is shown sooner). Rows
answer the pointer too: a left click chooses a row (its OK), the wheel over a row steps its value, the right button is
Back (app_menu.c menu_pointer_look, menu.c menu_click).

## A race of the menu's loads behind the demo (native/seam2a, 2026-11-17)

Before, START (Solo, Practice, a race of the lobby, a replay) dropped the background race, the demo handed back under
the game's fade (32 fields) and the race was set up in the demo's arena: the game's loader ran on the game thread for
~100 fields that showed nothing (80-260 ms a start, the seamless study of 2026-11-16). Now the race is a background race
from its ask (current truth: `handbook/app.md` "Races and instances"). The choices:
- **One core, two sides** (`fzgx/core.h` `Beside`). The race needs the core from its set-up on (its window from the
  launch text, the stat pack and the seats' rows laid before the racers are made, its frame tick in every load frame,
  its session's hook), and the shown demo needs it too (its screen words, high refresh's pictures between). The core
  is entered once, for the race, in the race's arena, exactly where a race of this process always entered it (its
  title request), and stays the race's; the calls the shown demo makes meanwhile are marked as a plain game's, which is
  what the demo is to the core anyway (it holds no core state of its own but the run ahead's plain state, which a race's
  set-up does not touch). Discarded: entering the core for the set-up and putting it back (two more Shutdown/Init pairs
  a start, and the load's own core calls, each frame's tick and the session's start, would still need the race's
  match); producing the launch text's words without the core (the core's lays keep state, and the load calls it);
  a second core (its statics are one set).
- **The race is a fresh boot.** The background race has raced nothing: its state at its title request is the boot's
  own, so nothing is put back (`app_fresh_put_game` is not called); it keeps that state (`app_fresh_take_game`, before
  the core's lays) for the demo that follows the race in its arena.
- **A core call in a background race never yields** (`ReadsHere`): its disc reads went to the I/O thread and the shown
  demo's own core calls ran inside it; the window copy (InWindow) then came back as the demo's, and a practice took the
  demo's go at its first hook (found by the first run: the race stepped through its intro).
- **Where it waits**: the first whole frame of its course intro (layer 2's count; without layers, the first field of
  phase 0x27), kept as the warm-up's frame. The cut is plain (no fade yet: the intro's own fade from black follows).
- A replay of the Replays page still runs its intro and countdown unseen after its cut (its start under the menu's cover).
- **The cover of a replay's start and the race behind the demo** (fixed 2026-11-17, native/rplwarm). The Replays page's
  cover goes on at PLAY (menu.c "A replay's start") and once laid makes the shown race's frames unseen
  (`app_replays_start_unseen`: nothing drawn, nothing copied, not paced). It was written when the demo was gone at
  PLAY; with the replay loading behind the demo the shown race is still the demo, and two things followed: the demo
  raced on unpaced under the cover (1400 steps in 3 s), and the cut waited for a warm-up whose frame is sent from the
  shown race's drawing (`gfx_run_frame_layers`, after `app_present_draw` has already left an unseen frame), so it never
  went and the cut came at the warm-up's 3 s cap: PLAY stood 3.2-3.8 s (0.54 s before 2a). Now the frames are unseen
  only once the replay's race is the shown one (`app_direct_race_behind`), and the cut to a replay under the cover
  takes no warm-up (`app_races_want_cut(2)`: its frame's copy goes to the picture the menu keeps for a fade, which is
  the cover's kept picture, and nobody sees the replay's first frames anyway). Measured (hidden window, on the clock,
  m283): PLAY to GO 1.33 s, the longest picture gap 21.7 ms; the load itself took 812 ms in 49 slices beside the
  demo's paced frames. `seam-check.sh shown` is this case; `switch` is START while the demo's own course switch loads.

Checks (Windows, headless, `tools/seam-check.sh` and `tools/seam-online.sh`, 2026-11-17): Solo twice in one process
(handed back at step 600, RETRY) each 630 of 630 steps equal to its launch text in a fresh process, trace and states;
a whole Solo race 1518 of 1518; Practice with a mode (Quick Play) 1216 of 1216; the landing's three replays from the
Replays page 0 steps differed (r4 664 of 664, m283 3690, m102 4967 compared). Online on a local server with GX
Unleashed (10 seats, 9 bots): the race asked at its match start, 10 of 10 racers on the pack's weights, its recording
played in a fresh process 0 steps differed in every run (five runs, 4148 to 5345 steps). The race's own trace and
states against that playback: equal over all 4847 steps with per-machine rollback and the rollback worker off (the
script's setting), and over 5258 and 4148 steps in two earlier runs; in two other runs 15 of 5321 and 12 of 5345
trace lines differed, in groups of 4-5 steps every 15 steps (the bots' input rhythm), the recording's checksums all
equal. Read as: a step corrected by per-machine rollback or on the worker leaves no new trace line (app_step.c
app_step_worker: "No trace"); not checked further.

Checked 2026-11-17 (native/seam3): the differing lines are the trace's bookkeeping, not the races behind the demo. The
same online race on the build before them (84a3a019, the old hand-back start, default rollback settings) shows the
same thing: 8 of 5005 lines differ (steps 900-902, 915-916, 1995-1997), each of those steps with only its first line,
the step after each group equal again, the recording played back 0 differed. The cause is the rollback worker alone
(per-machine rollback runs a step again through the game's hook, which traces it): its hook kept the step's checksum
and wrote no line, so an adopted step kept the line of its earlier run on predicted rows. Now the worker's steps
leave their line and state at the adoption (README-rollback.md "Proof of the worker"), and `seam-online.sh` runs on
the player's default settings: 0 of 5228 steps differ with 1435 of the race's lines the worker's, states equal; a
race forced to hold (`CLOCKRATE=0.96`) 0 of 5189 with 764 worker lines; both recordings played back 0 differed.

Emblems (checked the same day): a race of the menu's has its emblems. The game makes a race's cars at the end of its
course intro, in the shown race, long after the cut (`emblem: 1 seats' emblems set up` at frame 1686 of a Solo race
asked at 820), so `menu_emblems_setup`'s "nothing in a background race" does not meet it. It would meet any race
whose cars are made before its cut: the track shuffle's next course today (no emblems after a switch), and a replay
that waits at its GO in the background (the plan for replays): the set-up then has to move to the cut.
`seam-check.sh solo` has the player's emblem and wants it set up in both races.

## The way back to the menu loads the demo behind the race's fade (native/seam2c, 2026-11-17)

Before, a race of the menu's handed back under the game's fade (32 fields) and at its title request the demo's next
race was set up in the race's arena: the game's loader ran there for ~100 fields that showed nothing (92-332 ms,
the seamless study). Now that race is a background race from the hand-back on (current truth: `handbook/app.md`
"Races and instances"). The choices:
- **A fresh boot, as the race was.** The demo's race boots with the window main() left for the demo, which is the
  block the old way copied back before setting the demo up; nothing is put back (`app_fresh_put_game` is the old
  way's). It takes its course at its own title request, as a course switch's race does, about half a second earlier
  than before (the lobby's course and the picker's are read there).
- **The race's end stays at its title request**: `app_core_race_end` (the recording made compact, the summary, the
  lobby told), the menu's word and the track shuffle's end run in the frame the cut is asked, not at the hand-back.
- **Holding the title request.** The title is no module of this program, so the request cannot be given to the mode
  machine, and with no mode and no request `fn_1_ECC` calls its mode table's entry -1 (read in the decomp: both of its
  last branches). So the frames from the request to the cut start no mode: the entry returns at once
  (`app_mode_hold`, an app-sites row), the rest of the frame runs as in the frame that left the race, black. The demo's
  race gets their spare time. 19 fields were held in the first paced run.
- **The warm-up** is the cut's only if it could be sent: its frame goes with the shown race's drawing, and a race
  past its mode's exit draws no more. Sent during the fade, it is waited for; else the cut comes without it, as the
  old way had none.
- **The menu's music** is the demo's from the hand-back (`app_direct_back_coming`): the demo's race's set-up takes
  the music's turn as a demo's, and the fading race's frames no longer take the source back. A picked track or
  playlist so starts under the race's fade, half a second sooner than before.
- **RETRY at once**: a race asked in the first frame after the cut found the old race still being let go and took the
  old way; `app_races_want_race` lets it go there (`free_dying`).
- Not for a track shuffle's race (its end drops whatever background race is out), and the old way stays as the
  fallback.

Checks (2026-11-17, Windows): hidden and paced with Aurora, a Solo race handed back at step 600: `start: back to the
menu: the first picture 883 ms after the ask; 0 fields showed nothing; the longest picture gap 30.1 ms` (the ask is
the hand-back now, so the 533 ms of the fade are in it); the demo's race was ready 621 ms after it was made, 19
fields held. `seam-check.sh` wants every way back in its runs to go this way with 0 fields that showed nothing.

## A race prepared before START (native/seam2b, 2026-11-17)

With the race loading behind the demo, START still waited for the load: 153-328 ms headless, 0.75-0.86 s in the paced
runs here (the load in slices beside the demo's frames). The RACE page knows its race long before START, so it is set
up then (current truth: `handbook/app.md` "Races and instances"). The choices:
- **The same path, held at its cut.** A prepared race is a race of the menu's asked with `wait`: every step of 2a
  runs unchanged (the background boot, the core entered at its title request, the load, the wait at its first
  picture); only `race_behind_frame`'s ask for the cut waits for START. The seeds are drawn when the rows have stood
  for 21 frames, not at START: the same draw, earlier.
- **Letting go ends the core in the race's own arena.** The core reads guest memory through the running arena, so
  its end (the session's Shutdown) must run with the race's arena as the running one, as every race's end does at its
  title request. The first attempt in the design (`app_core_race_drop` as the shown game's call, never called before
  this) would have read the demo's memory as the race's. So a race let go after its set-up is run once more: at its
  next field's end, or where it waits, it calls the core's drop itself and waits to be freed. That takes a slice, not
  the shown frame's time; until it is gone no other race is asked (START pressed in those frames is taken when it is).
- **What a race let go leaves** (the check `seam-check.sh preload`): the core's lines for a session of 0 steps and
  nothing else: no summary line, no recording, no settings written (the race camera is kept only at
  `app_core_race_end`); its course map and its emblem table are cleared; the race after it is its launch text's race
  (630 of 630 steps, trace and states). The launch texts' numbers (`APP_RACE_LAUNCH_OUT`) count every race entered,
  so the core says which one is shown (`race N from the menu is the shown race`).
- **Warmed while it waits**: the warm-up runs as soon as it stands at its first picture, so START's cut needs no wait.
- **The RACE page's race, Practice's, and RETRY / NEXT COURSE** (the last two since native/prepall, 2026-11-17).
  Practice's page gives the mode, the course and a count that moves on with every change of a row
  (`menu_practice_peek`); the mode's match start is read when the rows have stood 21 frames (`app_modes_race`, as START
  reads it). On the page after a race the row under the cursor is the race prepared: RETRY's, or NEXT COURSE's on the
  next course (`after_peek_row`); moving to the other row lets it go and prepares that one. A track shuffle's practice
  is not prepared (its next courses' races are its own); the lobby's race has no seeds before its match start.
- While a race stands prepared the demo's own course switch is off, as for any asked race, so the demo behind the
  RACE page stays on its course; the shader prep is not held (`app_prepgfx_frame`).

Checks (2026-11-17, Windows). Hidden and paced with Aurora: prepared 21 frames after the page settled, ready 392 ms
later, warm 0.03 s after that; a course row step let it go and the next was ready in 309 ms; START cut in the same
frame. The demo's pictures while a race stood prepared: 211-222 a second (221-231 before), so the high refresh
pictures go on beside it. Two renderer shots with a race standing prepared: the demo and the RACE page, nothing of
the race. `seam-check.sh preload` (headless): 2 prepared, 1 let go, START to the first picture 6 ms, 630 of 630.

## A replay readies itself behind the demo and is cut to at its GO (native/seam2d, 2026-11-17)

The owner's decision: for a replay started from the menu the demo stays on the screen and moving while the replay
readies itself behind it, through the intro and the countdown, unseen; then the cut straight in at GO. No still
picture, even if the wait is longer. Before, the Replays page's cover (the demo's kept picture) stood from PLAY to GO
(current truth: `handbook/app.md` "Races and instances"). The choices:
- **The same background race, a later wait.** `race_field_end` waits for the core's word that the replay's GO has
  come (its board left LOADING, at the race's first step: what `app_core_replay_held` always meant) instead of the
  first picture. Which races do so is one predicate (`app_direct_race_to_go`); a race of the lobby held to a straight
  start would be named there.
- **Its frames before GO are not drawn**, as they were not under the cover (`app_races_bg_unseen` at the same present
  sites; the game's worker waits). They are cheap: 650 fields took 373 ms of slices in a paced run (87 slices, 1.49 s
  from the ask), against a first picture after ~0.4 s of load before. On a course whose drawing feeds the step they
  are drawn (into no renderer), as before.
- **Drawn again from GO**: the first whole frame after it is the cut's warm-up, so the cut comes two or three steps
  past GO (step 368 shown with GO at 364-365 for m283). Those first two drawn frames are a race's first drawing and
  ran 13 and 23 ms in one slice each: the demo's one late picture just before the cut (a 31.9 ms gap).
- **No cover, no picture kept**: the menu is told of no start. The Replays page stays live over the demo meanwhile.
- **The menu's camera** was put into any background race that runs (`presentation_task`: a fade's outgoing race needs
  it); a race of the menu's still behind the demo runs now, with the menu on, so it is excluded there.
- **Emblems.** The game makes a race's cars at its intro's end. That was the shown race until now; a race that waits
  at its GO has made them in the background, where `menu_emblems_setup` does nothing (its work areas, task and
  pictures are the shown race's). It keeps the set-up's words and runs in the race's first frame shown
  (`menu_emblems_shown`). The track shuffle's next course, which had no emblems after a switch, takes the same way.
- **Asks while a race is behind the demo** (a replay's two seconds, the lobby's race): `race_ask` and `online_ask`
  refuse while `s_behind` is set; before, a START there would have freed the other race's background race under
  the core entered for it.

Since native/replayenter (2026-11-17; menu/README.md "A replay opens paused on its first frame and fades in") the
replay does not play on from its cut. At its GO it is asked to stand on its first step (`app_direct_race_at_go` ->
`app_replays_at_go`), so the frame it waits on, the warm-up's, is the standing picture it opens with (step 365 shown
for m283, not 368). The cut is asked later than "as soon as it waits": `race_behind_frame` warms it where it waits
(`app_races_race_warm`, `app_races_race_warmed`) and asks the cut only once the menu has kept the picture on the
screen and laid it (`app_replays_cut_ok`), two or three frames. "No cover, no picture kept" above holds for the
second or two it readies itself: the demo moves on under the page, which says the replay is starting, and Back lets
it go there (`app_replay_cancel`, the prepared race's let-go: `race_unprepared` says which of the two it was).

Checks (2026-11-17, Windows). Hidden and paced with Aurora, m283 with EMBLEM_TEST_GCI on seats 0 and 3: `start:
replay: the first picture 1705 ms after the ask; 0 fields showed nothing; the longest picture gap 31.9 ms`; `emblem:
2 seats' emblems set up` in the first frame after the cut. `seam-check.sh replays` wants "ready at its GO", the two
emblems after the cut and 0 steps differed for each of the landing's replays; every start's line now has 0 fields
that showed nothing.

## A race of the lobby waits for its go behind the demo (native/onlinego, 2026-11-17)

Before, a race of the lobby was cut to at its first picture, ran the 30 fields its intro is cut to, and then stood at
its gate (the intro's last frame) in a loop on the game's thread until every game of the match had loaded and the
relay said go (`app_step.c` `core_session`): a still picture and a window that answered nothing for as long as the
slowest game took. Now that wait is behind the demo (current truth: `handbook/app.md` "Races and instances"):
- **The same background race, a later wait.** `app_direct_race_to_gate` names the lobby's race; `race_field_end` does
  not stop it at its first picture, so it runs its intro in the demo's spare time (drawn, into no renderer: its last
  frame is the warm-up's) and reaches the gate.
- **The gate's loop gives the thread back** (`app_races_gate_wait`): one call of the relay's hook a slice, a slice a
  frame of the shown demo (`app_races_frame` runs a race waiting at its gate). The demo's frames serve the lobby's link
  and the window. It is warmed there (`app_races_race_warm`: its textures sent a share a frame, its frame drawn hidden).
- **Ready once warm** (`app_races_gate_warm`): the race says ready to the relay (the control block's READY) only once
  its textures are sent and its warm-up is done, as the track shuffle's next course waits for its own; a warm-up that
  does not come is not waited for past its 3 s cap and 2 s. Said ready at its arrival (the first build), the game whose
  load was the match's last had its go before its warm-up: in a paced run the cut came 6 frames after the go (copy
  573, the cut 579), the race's first steps late against the relay's clock. Now the go can only find it warm: the
  paced run's ready 115 ms after its arrival at the gate, the go and the cut both at copy 559.
- **The cut in the frame of the go.** The slice in which the go came ends in `app_races_gate_went` (its line: "the
  relay's go came behind the demo at copy N"); back in the demo's frame `app_races_frame` makes the cut at once (the
  frame's own cut was before that call), so the race's first step runs in that frame and the countdown is its first
  picture shown. (Were it not warm, the cut would wait for it, as any cut; seam-online.sh fails on it.)
- **Emblems**: the cars are made at the intro's end, now behind the demo: set up in the race's first frame shown, as a
  replay's (`menu_emblems_shown`).
- **The lobby's page** takes no B-hold once its race has started (`menu.c`): leaving the lobby with its race entered
  behind the demo would leave that race waiting for a go that never comes.
- Not handled: a match the server ends before its go. The relay itself always goes once its ready time-out is past
  (120 s: the seats not ready go to the AI, `RaceSession.GoWhenReady`); only an operator's end or a relay that is gone
  leaves the gate without a go, and the core then says nothing to a game not yet racing (`TakeTheRelaysEnd` takes only
  a running race). The gate's 150 s stop (`app_fail`: the program ends) stays, as before; the difference is that the
  player waits on the moving demo and the lobby's page instead of a still picture. Its fix (drop the race behind the
  demo when the lobby says the match is over, and the demo goes on) needs the lobby's word for it (`net_lobby.cpp`).
- Tests: `seam-online.sh` checks the order (ready at the gate, the cut, the gate's go line), the go and the cut at one
  copy, and with `GARAGE=1` two test emblems set up after the cut; `SHOWN=1` runs it with Aurora on the clock (hidden
  window), `SHOTS=` the renderer's pictures kept with the logs.

## Watching a running race (native/onlinewatch, 2026-11-17)

A player in a Quick Play lobby whose race runs and who is not in it (joined during it, or requeued out of it) watches
it, and races the next one (the owner: "joiners during a race watch, then race next"). Everything that runs the race is
the core's spectator, as the recomp ran it for the launcher's Watch: port/core relay_wire.cpp (Joined's SPECTATOR and
RETURNING), rejoin.cpp (the catch-up under LOADING), spectate.cpp (lockstep on official frames, behind live),
spectator_frame.cpp (the controls). Host code only:
- **The lobby** (net/lobby_session.cpp `WatchRunningRace`, net_lobby.cpp `WatchFrame`): the launcher's watching of one
  race (`_watchingOnlyMatch`, WatchLeftRaceAsync, ported too) for the lobby's running race: WatchRace(true), the
  server's WatchStart is the race start (spectate), and once the lobby's race is another WatchRace(false). Not a race
  this game raced or watched already. When the lobby forms again (its racers back) the watching game is stopped
  (`app_lobby_race_stop` 2) so the next match finds no race running here (a start while one runs is refused).
- **The launch text** (`app_core_online_begin`): `"spectate": true` in "match" (MatchFile.Build's), nothing recorded
  (QuickPlaySession.Prepare). The race's view is not kept as the player's (`app_core_race_end`).
- **The catch-up behind the demo** (app_races.c s_gate 3 and 4, handbook/app.md): the go comes at once (the relay's
  race runs), the core holds LOADING until within CAUGHT_UP of the relay's frame; meanwhile the race runs in the demo's
  spare time, unseen, up to RETURN_CATCH_UP steps a frame with the thread given back between steps; then the cut, and
  the core's spectator watches in lockstep (the after-finish view: observer's parts, racer, camera, Leader, Battle,
  View, `app_replays.c` `app_core_watch`).
- Proof (local server, 1 lap on course 1; ~/projects/online6b/watch-run.sh, winwatch.sh): two Linux natives + 8 bots
  race, a third native joins 15 s after the go: it caught up at step 1108-1232 in ~3.5 s behind the demo, watched in
  lockstep, its trace equals a racer's over all 5366-5507 steps (0 differ; runs w1-w3), the relay's spectator check
  logged no difference, and it raced the next race (seat 0 of 4). The Windows native as the watcher (paced, menu on,
  2 laps, run v2): caught up at step 488, cut at copy 161, observer's parts shown; 6816 steps equal to a racer's.
- Measured: slices of the catch-up past their budget fell from 22 to 2 with the steps' give-back; the 2 left (44 and
  68 ms) are the countdown's first two frames (the machines' paint, the undo log's start), the same work a racer's
  first countdown frames do shown. Natively Host::SetPace is empty, so a watcher stays as far behind live as its
  catch-up and cut left it (~1-2 s in these runs: the core's SPECTATE_* speeds never act).

## Leaving a running race and rejoining it (native/onlinerejoin, 2026-11-17)

The launcher's Rejoin (QuickPlaySession.Rejoin.cs, AppState.Rejoin.cs): a player whose game left its race while their
racer raced is offered the race back while the lobby still runs it, and goes back into it in their own seat. Everything
that runs the race is the core's, as the recomp ran it: port/core rejoin.cpp (the Join of a game started again, the
catch-up under LOADING, the hand-back's counter), relay_wire.cpp (Joined RETURNING, SeatBack), session.cpp Shutdown
(EXIT_LEFT_RACING). Host code only:
- **The leave** (`app_pause.c` app_live_frame, `menu_pause.c` mpz_view.live): an online race never stands (netframe's
  no-pause rule flag), so START or Esc over a race of the lobby (`app_core_online_shown`: shown, past its catch-up)
  opens the pause menu's live form, CONTINUE and LEAVE RACE, the race going on beneath it with the pad at rest for the
  game. LEAVE RACE hands the race back as a practice's QUIT does; the core's end says EXIT_LEFT_RACING when the racer
  raced (as the launcher's game closed in its race), and `app_lobby_race_over(1)` keeps it (RaceOver rejoinable, the
  status "Race left"). A watcher's LEAVE RACE ends the watch.
- **The offer** (`menu_online.c`, the title group): while `LobbySession::CanRejoin` (the launcher's CanRejoin: the
  lobby still races that match, not over, no game of ours runs one) the page says RACE LEFT and REJOIN on the green
  plate (START, or a click); the hint line START Rejoin. B leaves the lobby as ever, and the Garage stays open (the
  race does not take the program: `mo_strip_race_started`). Not offered once the lobby's race is over or another.
- **The rejoin** (`MO_ACT_REJOIN` -> `LobbySession::Rejoin`): the same match start held for the game as a rejoin
  (`app_lobby_race_rejoin`), and `app_core_online_begin` writes `"rejoin": true` into "match" and records to the left
  race's replay file again (the core records beside it and moves its whole race over it once the relay gives it the
  race). The relay says the seat was away; the race catches up behind the demo exactly as a watcher's (app_races.c s_gate
  3/4), the AI driving the seat, then the cut, and SeatBack gives the seat back 240 steps later (the countdown monitors
  count it down). A race whose core asked to stop while still behind the demo (EXIT_RACE_OVER: the relay says it is
  over) is let go as the lobby lets one go (`app_core_online_stopped`, app_direct.c race_behind_frame).
- **The leave under rollbacks** (native/leave-race, 2026-11-18): the hand-back of a running race is left by the core
  at the next hook (core session.cpp `LeaveHandedBack`: no relay steps, the undo log stopped, the phase still Running
  so the race is kept for a rejoin). Before, a rollback every frame (the owner's test, 33 ms from the relay; or
  `"forceRollback": {"every": 1, "depths": [4, 5, 3]}` on a local server) put the hand-back's fade back each frame:
  the race went on under the player, the pause menu gone and no menu, until the window closed. Proof: rejoin-run.sh
  with that forceRollback on B, ~/projects/leave-race runs base2 (before: no hand-back in 8523 steps) and fix2 (after:
  the lobby's page with RACE LEFT 0.5 s after LEAVE RACE, REJOIN, the seat back, 5504 steps equal to A's).
- Not built: the launcher's Watch for a race left in a mode without rejoin (`CanWatchLeftRace`, ported in the session,
  offered nowhere: such a player's seat is gone, as in the launcher). Rejoining after the program itself ended: the
  next section.
- Proof (local server, 1 lap on course 1, two Linux natives + 8 bots; ~/projects/online6r/rejoin-run.sh): B (menu on)
  opens the pause menu 600 frames into its race and takes LEAVE RACE (relay: seat left at frame 872), its lobby script
  presses REJOIN 4 s later (back at frame 974), caught up at step 1046 behind the demo, cut, the seat its player's
  again from step 1336; B's trace equals A's over all 5492 steps (0 differ), no desync line (run r3). The Windows
  native as the leaver (paced, menu on; winrejoin.sh run v1): seat left at 992, back at 1673, the player's again from
  step 2125, 5413 steps equal to A's; the lobby page's offer in its shot at copy 1900.
- A relay drop with the game and the lobby's link open (the core's blackoutStep, 6 s; rejoin-run.sh MODE=blackout) is
  the core's own: it asks for its seat again after 1 s, the relay hands it back, 0 differ (run x1). A relay gone for
  good: the next section.

## Back into the race after the program ended (native/rejoinclose, 2026-11-17)

A program closed or crashed during an online race, started again, gets back into that race while it runs. The new
process holds no match start, so the service keeps the seat (service integration/0.7 `Coordinator.Rejoin.cs`: the
seat's token and the SHA-256 of the player's key, kept when their connection ends while their game still raced it) and
the lobby link asks for it (protocol ac9badf, native/rejoinclose-protocol):
- **The hello says rejoins** (`SessionConfig.rejoins`: the menus' link with a key; the launcher's recorded hello does not,
  so the recorded sessions are unchanged). A server that knows the key from a kept seat sends that race's match start
  again marked `rejoin`, once its relay sees the seat away (a game that joined while the relay still took the seat for
  raced raced from the start: run c1). A server from before passes over the member and never sends such a start.
- **The offer** (`LobbySession::OnRejoinOffer`, `RejoinOffered`): held as the race to rejoin (the in-run leave's
  `rejoinable_`), nothing started; passed over while a race of this program's runs, for a mode without rejoin, or a pack
  this program does not take. The Online pages tell "Your race is still on · Quick Play to rejoin it"; ONLINE's QUICK
  PLAY then asks for Quick Play at once (as ANY LOBBY) and opens the lobby's page (`mo_rejoin_offered`, menu.c), the
  server puts the player in the race's lobby as its racer and offers the start again, and the page offers RACE LEFT /
  REJOIN (`CanRejoin`). REJOIN is the in-run rejoin from there: the catch-up behind the demo, the seat back by SeatBack.
  No word on the main page (the told line is the Online pages'). Lobby script: `wait offered`.
- **The replay**: the rejoined race records to a new file (the core re-runs the race from step 0, so it holds the whole
  race); the ended program's partial file stays as it was.
- Proof (local server of integration/0.7, Linux, 2 laps on course 1, two natives + 8 bots; ~/projects/rejoinclose/close-run.sh
  run c2): B's program killed (SIGKILL by its PID) 12 s after the go; the server keeps its seat; C (another key, the same
  name) is offered nothing; B started again with its key and folders is offered the race 3 s later (the relay's silence),
  REJOINs: caught up at step 1139, the seat the player's again from step 1423, B2's trace equal to A's over all 6822
  steps (0 differ), no desync line; B3 (B's key after the race) a plain lobby. Against the server from before (b64de32,
  run o1): every hello taken, the race as ever, B2 offered nothing and watches the race (as before this change).
- **Queued before the offer; custom lobbies** (native/rejoin2, service feat/rejoin-custom d001cc2 in integration/0.7).
  A player who enters Quick Play before the server has seen their old program end is placed as anyone, often in the
  race's own lobby, where this program watches the running race (WatchRunningRace); the server then makes them the
  seat's racer at its tick (or takes them there from another Quick Play lobby) and offers the start. An offer for the
  race this program watches is now held (`RejoinWhileWatching`): the host stops the watching game (WatchFrame, as
  when the lobby moves on), and the page offers REJOIN; Rejoin says the watch off. A custom lobby's race is kept and
  offered the same; Quick Play takes the player back into that custom lobby, and so does joining it from the browser
  (no password asked of the seat's own player). Proof (local server, ~/projects/rejoin2/close-run.sh): q1
  (MODE=queuedfirst: B frozen by SIGSTOP, B2 queues and watches, then B killed): B2 offered while watching, the watch
  stopped, REJOIN, seat back at step 1971, 0 of 7113 steps differ; cu3 (MODE=custom: a locked custom lobby of two, B2
  joins it by id with no password): seat back at step 1398, 0 of 6731 differ.

## A race whose relay is gone never stops the picture (native/netwait, 2026-11-17)

Before, a relay gone mid-race (the server stopped: run d1) held the game's thread in the core's wait for official
inputs (session.cpp WaitFor, REJOIN_WAIT 120 s): no picture, no menu, no pause for 120 s; then the core left the race
and the game raced on alone with no end. The owner: the program never stops drawing. Now (port/core, native only):
- **The race stands, drawn.** A race's frame that needs official frames it does not have (the run-ahead limit
  MAX_AHEAD, the check of the race's end) waits only while the relay's official packets come (STALL_AFTER 100 ms: a
  late relay is waited for as before, every computed step the same); with none it is held, the schedule's own held
  frame (CatchUpOrHold: RestoreTo(step, step - 1), the step before run again), and the frame goes on to its drawing.
  The race runs up to MAX_AHEAD (24) steps on predictions, then stands where it is, camera, HUD and map drawn each
  frame, its sounds let down (`app_core_race_stands`). Why holding and not stepping on: the undo log reaches MAX_AHEAD
  steps; a relay heard again rolls back from there and catches up (RETURN_CATCH_UP) on official rows, exactly.
- **Told** (session.cpp WatchTheRelay -> Host::RaceLinkSaid -> net_lobby.cpp RaceLink): after 1 s of nothing from the
  relay (any packet of its own), the told line over the race: "Lost the connection to the race · trying to get back
  · N" ("Lost the connection to the server" as its base when the lobby's link dropped too), N the whole seconds left;
  taken down when the relay is heard again. The game asks for its seat meanwhile (AskForTheSeatAgain). Over a race
  the line (and a banner's first 10 s) sits centred under the race HUD's parts at the top, where they stand now
  (native/netwait2: the core's hud_move ClearTop through menu.h menu_hud_clear: the widescreen HUD, a mode's hud_move
  places and the classic HUD layout followed), at 16:9 with the game's HUD at rest 297/1080 from the top, under POS.
  (shot ~/projects/netwait2/runs/w1/wincheck/netwait2-w1/pics/s-aurora-001700.png); on the pages it stays at the top.
- **The count: 10 s** of silence (RELAY_LOST_END). Then the race is left as the window's stop leaves it
  (Host::RequestStop: the race hands back to the menu), kept for a rejoin (EXIT_LEFT_RACING: the lobby's page offers
  REJOIN if the lobby still runs it), the reason standing on the page. 10 s: a 6 s blackout comes back inside it, and
  the relay's own silences while it answers (its start barrier, at most 5 s, its pongs coming) are shorter.
- **LEAVE RACE works during the wait** (the pause menu is drawn as ever). A race handed back while it stands
  (`app_core_race_handed_back` -> net::RaceHandedBack) leaves at its next frame as a failed session does (a held
  frame would put its fade back each time), kept for a rejoin.
- **Lockstep frames stand** (native/netwait2): the countdown, the results and a watcher behind live run in lockstep,
  with no undo log to hold with. Their wait is now the held frames' (WaitFor `hold`: only while the relay's official
  packets come, STALL_AFTER); with none the frame stands (session.cpp StandsForTheRelay, net::FrameStands ->
  app_core_frame_stands -> sim_frame.c `sim_frame_stands`): the host's step runs no simulation and counts no step,
  as a practice's stood row but with no row (STOOD 2: no phase update, no race clock, the effects' generator held;
  the step word, the stood steps, the mute words, the step's checksum untouched; the race's sounds let down by the
  host), the frame is drawn, the next frame asks for the same step. So nothing of the race moves, and a relay heard
  again takes it on from that step: every step runs once, on its official row. The count, LEAVE RACE and the
  results' 2 s are as before (they now leave from a standing frame). Measured (local server stopped, rejoin-run.sh
  serverdrop; ~/projects/netwait2/README.md): countdown 10.0 s without a picture -> drawn throughout (longest gap
  100 ms: the STALL_AFTER wait at the outage's start); results 2.0 s -> 18.8 ms; watcher behind live 9.55 s ->
  17.6 ms. Exact: a 6 s blackout in the countdown (b-count1) and a 1 s one on the results (b-res1) resumed with
  0 of 5478 / 5376 steps differing from the other game.
- **The settling frame stands, and a relay that closes no new frame is not waited for** (native/netwait3). The frame
  that settles the race (the last rollback frame, which leaves the race phase) waited up to 10 s for its official
  frame. Its wait now comes first, before its undo entry is saved, and is the held frames' (WaitFor `hold`); late, it
  stands as a lockstep frame does (StandsForTheRelay: nothing run, drawn, the same frame again next frame), so the undo
  log is untouched and the next frame begins the same settle. The race's "over" notice and the results it takes are
  said once (Session::over_said). And STALL_AFTER now counts only official packets that bring a frame not held yet
  (Session::last_new_official; any packet still counts for the seat's re-ask): a relay that answers but closes no new
  frame (it resends its last ones while it waits on a slow or silent seat) held lockstep 1.2 s at the start barrier
  (b-mid3) and 2.1 s on the results (b-mid1). Run n-mid1 (6 s blackout, local server, ~/projects/netwait3): PASS, 0 of
  5440 steps differ, longest gap between presented frames over the whole run 113 / 116 ms (A / B). The core tests'
  late relays (harness.h WaitTillSent) now send what a frame is given before the frame begins (the host's clock moves
  a frame's time each frame whatever the PC's load: under load the countdown stood 26 frames and the race ended two
  steps late, which is why the settling frame's stand once seemed to break TestTheRacePhaseBackAfterTheRaceSettled),
  and FakeRace makes no phase update in a frame after one that stood (as app-sites.tsv fn_1_36B10). Core test:
  TestTheRaceEndsOnceOnOfficialInputs has a race whose relay closes nothing for 20 frames at its end: 19 stood, the
  race ends once, on the official inputs, its results those of the official race.
- Proof (local server; ~/projects/netwait rejoin-run.sh, winwait.sh, gaps.py over APP_FRAME_TIMES): server stopped
  15 s after the go (s3): both Linux natives drew on, the longest gap between two presented frames while the race
  stood 21.5 / 22.2 ms (before: ~120 s), told at 1.0 s, A handed back by itself at the count, B by LEAVE RACE 4 s in,
  both back on the menu, kept for a rejoin, exit 0 at their frame count. 6 s relay blackout (b2): stood 5.7 s, longest
  gap 43.8 ms, told and taken down, 0 of 5371 steps differ against A. Leave and rejoin (r2): PASS, 0 differ. The
  forced-hold gate (hold-gate.sh): PASS. Windows (winwait w2, hidden, paced): stood 9.6 s, longest gap 21.4 ms, the
  told line over the live race in the shot at copy 1700, Quick Play with the reason after.

## A real race runs alone (native/raceclean, 2026-11-17)

The owner, after a Quick Play race started while they were in the Garage: "I hear the garage music always in the
background. I believe this is due to starting a lobby not cleaning up other race objects. When a real race has
started, we should be cleaning up any other objects like that running in the background as a rule." Current truth:
`app_alone.h` (the rule, what ends and whose code ends it) and `handbook/app.md` "Races and instances".

- **The cause of the music.** The Garage's Feather is a host stream whose level the menu set each frame it drew
  (`menu_overlay` -> `garage_music` -> `app_sound_garage`). A race that took the program while the Garage's amount was
  above 0 left the stream at that level: the menu draws no more, so nothing lowered it until the menu came back. Since
  the races behind the demo (2a) the cut to a lobby's race comes a few tenths of a second after its match start, inside
  the Garage's sweep out ("the Garage closes by itself"), where before the demo's 32-field hand-back and the load gave
  the sweep time to end. Nothing of a race was left behind: the stream is the process's, not a race's.
- **One place.** `app_direct.c` `race_shown` is where a race from the menu becomes the shown race, by the cut to it or
  in the demo's place (the old way's three branches called the menu each for itself); it calls `app_alone_begin`.
  `race_over` is its end. The menu's part is `menu_hide` (the Garage's music wanted no more, its edit kept).
- **The Garage's job** (`app_garage_post`: CHOOSE's 41 machines, read ahead in slices for ~2 s from the menu's start)
  sent a race asked meanwhile the old way (the demo handed back, 100 fields showed nothing: the first run of this
  check, a match start 2 s after the menu came on) and then ran on in the race's own frames. It is held from the ask
  (`app_races_alone`) and goes on when the menu is back; the race loads behind the demo beside it (the I/O thread is
  one: the race's first slice waits for a read of the job's still out, `s_job_owner`).
- **The Garage's instance is not freed.** It is parked (no CPU, never heard) and holds the stand, the room and
  CHOOSE's machines in the shared presentation part: ~42 MiB of commit. Freeing it at every race start means its boot,
  the room's and the 41 machines' loads again at every way back (2-3 s of slices) and a teardown of `menu_garage.c`'s
  state that does not exist yet (README-instances.md "The teardown contract" D). The census names it "parked" and
  counts any request to it in a race as a fault.
- **The census** (`app_alone_frame`): each frame of a real race counts what else lives; one line a race past its GO
  (`alone: WHAT: at its GO nothing else runs (...)`), a line for each new fault (`alone: BROKEN: ...`). The way back's
  demo and its music, from the hand-back, are the one exception. `seam-check.sh` and `seam-online.sh` read them;
  `GARAGE=1 seam-online.sh` is the owner's case (the menu on, the Garage open at the match start).

## Where files are kept: the one path API (`app_paths.h`, native/storage, 2026-11-16)

Every folder or file of the player's is named by `app_paths.h`, and nowhere else. **Other agents (emblems, ghosts,
screenshots, courses, mods): call it, never build a user path.**

```c
const char *app_path(int kind);                 /* the folder ("" none: a test run with no folders) */
const char *app_path_make(int kind);            /* the same, made first (only when you write) */
int app_path_file(int kind, const char *name, int make, char *out, size_t n);   /* folder/name */
```

Kinds: the user files `APP_PATH_REPLAYS, GHOSTS, EMBLEMS, MACHINES, MODES, MODS, COURSES, SCREENSHOTS, IMPORT, SAVES,
BALANCE, TEXTURES, PRESETS` (each a folder under `APP_PATH_USER` unless the player gave it its own; settings key
`folders.presets`; a `--data` folder has it by its new name, `Presets`), and the program files `APP_PATH_PROGRAM`
(settings.json), `APP_PATH_INPUT` (recomp-user: the controllers), `APP_PATH_CACHE`, `APP_PATH_AURORA` (CACHE/aur, or
--aurora-data's), `APP_PATH_LOGS`. A C++ host unit calls them as they are (the header marks them `sysv_abi` there).
Paths are in the system's narrow encoding (Windows: the code page, as every fopen of the program); a UTF-8 path (typed,
a dialog's) goes through `app_path_from_utf8` first. Non-ASCII folder names outside the code page need the program to
run in UTF-8 (a manifest's activeCodePage, the recomp's manifest is shared): not done.

**The layout**, decided once at the start (`app_paths_init`, logged `paths: LAYOUT: your files ..., settings ...`):

| Layout | When | Your files | Settings, controllers | Caches | Logs |
|---|---|---|---|---|---|
| data folder | `--data DIR` (an explicit root: it wins; menu-dev) | DIR, the launcher's names: `replays`, `emblem`, `progression` (Saves), `Modes`; the new kinds by their names (`Ghosts`, `Machines` ...) | DIR/settings.json, DIR/recomp-user | DIR/cache | DIR/Logs |
| portable | `portable.txt` beside the program; Velopack's portable zip (the program in `current`, `.portable` beside it); Linux: an AppImage with `NAME.AppImage.home` beside it (native/portable) | the copy's folder: the program's; the zip's (beside `current`); the `.home` folder (`Replays`, `Ghosts` ...) | there, settings.json, recomp-user | Cache | Logs |
| installed | a player's start: a window shown and not hidden | Documents\Piconet (`Replays` ... `Saves`) | %LOCALAPPDATA%\Piconet | %LOCALAPPDATA%\Piconet\Cache | %LOCALAPPDATA%\Piconet\Logs |
| (Linux installed) | the same | XDG_DOCUMENTS_DIR/Piconet (user-dirs.dirs, else ~/Documents) | XDG_CONFIG_HOME/piconet | XDG_CACHE_HOME/piconet | XDG_STATE_HOME/piconet/Logs |
| none | anything else: a hidden or headless run without the above (every agent's test) | no folder, nothing written, as before --data | - | - | - |

- **Tests never touch the real folders**: a hidden run (`AURORA_HIDDEN_WINDOW`, `RECOMP_NO_SHOW`) or a run with no window
  gets no folders. To test the installed layout: `PICONET_DOCUMENTS=DIR1 PICONET_LOCALAPPDATA=DIR2` (both; throwaway
  folders stand for Documents and %LOCALAPPDATA%; on Linux DIR2/config, DIR2/cache, DIR2/state), whatever the window.
- **The player's choices** (settings.json, the launcher's format, OPTIONS.md): `userDataFolder` (your files' root),
  `replayFolder` (the launcher's key: Replays' own), `folders` {`ghosts`, `emblems`, `machines`, `modes`, `mods`,
  `courses`, `screenshots`, `import`, `saves`: PATH} (each kind's own), `cacheFolder`, `cacheMoveFrom` (a cache folder
  changed: its `aur` moved into the new one at the next start, before Aurora opens it), `discPath` (the game disc, the
  launcher's key). Each left out at its default. `app_core.h` `app_settings_get_storage` / `app_settings_put_storage`.
- **The disc**: `--disc` > settings.json `discPath` > `--disc-default` (the start file's: menu-dev's is the owner's ISO,
  read only).
- **Taken over once** (data folder): garage-builds.json and garage-emblems.bin beside the program (where the Garage kept
  them before) copied into Machines when Machines has none (read back and compared; the old ones left as they were).
- **Swept**: settings.json (app_core.cpp), recomp-user (app_input), progression and the card (menu_progress.c, the core's
  CardFolder), Modes (app_modes.cpp), the player's emblem and the emblem files (menu_emblem.c, menu_emblem_store.c),
  the Import folder (watched) and the emblem imports' files (menu_emblem_import.c `eimp_folder`),
  garage-builds.json and garage-emblems.bin (menu_garage.c, menu_emblem_store.c: GARAGE_BUILDS / ESTORE_FILE still win
  for tests), the replay folder (app_core.cpp), the replays' index (CACHE/replay-index-native.json), Aurora's cache
  (CACHE/aur when the start names none). Left: menu-tune.txt (a developer's tuning file beside the program) and the start
  file's last-run.txt (the start file's redirection; publish-dev reads it). (The pipeline build's `<user-dir>/Logs`, the
  launcher's `--build-pipelines`, is gone: the start's cover makes every pipeline, render1-vk20.) No screenshot writer exists yet: it takes `APP_PATH_SCREENSHOTS`.

**Moving** (`app_paths_move.c`, `app_move_start(from[], to[], n)`, on its own thread; `app_move_now` on the caller's):
DataMove.cs's way (Launcher.Core) with the old files removed at the end. Every file copied beside its place
(NAME.copying), read back and compared byte for byte, then named; a file already there with the same bytes counts as
moved, one with other bytes is kept and its old one left. Only when every file of every folder is in and checked once
more are the old files removed one by one, then their emptied folders (an RemoveDirectory of an empty folder only). A
link of any kind (junction, symbolic link, any reparse point; Linux a symlink) is never entered, copied or removed:
counted and left, so its folder stays. Refused: two folders inside each other, a drive's root, a folder holding the
program or its settings. Proof below.

**Options, STORAGE** (`menu/menu_storage.c`, the setting rows' page in `menu_options.c`): Game disc, Your files (your files'
root), Replays and Advanced (`storageAdvanced`, off by default); Advanced on adds each other kind, Graphics cache, Settings
and logs. A folder chosen for a row Advanced hides still applies (Your files' line: "Some kinds are kept elsewhere:
Advanced."). A path row (`MENU_OPT_PATH`): A types (the keyboard; the pads' on-screen
keyboard, the field shown above it), X Browse... (`app_dialog.cpp`: SDL3's SDL_ShowOpenFolderDialog, the disc's
SDL_ShowOpenFileDialog with ISO/GCM; a host unit, so SDL calls its callback in the system's convention), Y the default.
A change whose old folder holds files asks MOVE YOUR ... TO THE NEW FOLDER? (menu_confirm.h): YES moves (the row shows
`Moving: N%`, then the outcome), NO leaves them and new files go to the new folder. Modes, Saves and the emblem take
the new folders at once; the disc and the cache apply at the next start. A cache the start file names (--aurora-data,
menu-dev's `aur`, which publish-dev keeps) is shown fixed.

**Checked** (2026-11-16, Windows, hidden, the house locks; runs deleted after, logs in scratchpad `wincheck/stg-*`):
- *Fresh throwaway profile* (`stg-t1`, `stg-t1e`: PICONET_DOCUMENTS / PICONET_LOCALAPPDATA, a settings.json with
  recordPractice; --import-emblem, --import-gci, a .fzmode opened, GARAGE_TEST_BUILD and the start check's menu script
  to a race from Solo): `Documents\Piconet\Emblems\emblem.gci`, `Machines\garage-builds.json`, `Modes\practice.fzmode`,
  `Saves\8P-GFZE-f_zero.dat.gci`, `Replays\20261116-141503-solo-8ffea63c.fzrp`; settings in `Local\Piconet`.
- *An existing data folder* (`stg-t2`, a copy of menu-dev's data): settings read, the record read from progression,
  Modes from Modes, the emblem into emblem/; afterwards every file as before but settings.json's `racer` (the Garage's
  build kept, as before) and the new Machines\garage-builds.json. Adoption from beside the program: Linux, the same bytes.
- *A move with a junction* (`stg-t3`, `stg-t5`): data\replays with two replays, sub\note.txt and a junction `linked` to a
  folder outside holding keep.txt; Options > STORAGE > Replays typed `...\NewReplays`, YES: "Moved 3 files. 1 link left
  where it is, not followed."; the three in NewReplays, replays\ holds only the junction, keep.txt untouched and not
  copied.

## Presets (`app_presets.cpp`, native/presets-own-mode, 2026-11-20)

A preset is a named set of a page's settings (menu/menu_presets.h; the pages are the menu's, menu/README.md
"Presets"). The program's side: the store, Practice's bodies and a lobby's Default; the hooks set in app_menu.c
(`presets_hooks`). Save, load and delete a named set; no rename.

- **The store** (`app_presets.h`): a file a preset in the Presets folder (`APP_PATH_PRESETS`: Documents\Piconet\Presets;
  opened by app_main.c, the pages' folders made at their first write), a folder a page (`Lobby`, `Practice`),
  `NAME.fzpreset` = `{"piconetPreset":1,"page":"lobby"|"practice","name":"Friday Knockout","body":{...}}`. The body is
  the page's text byte for byte (equal settings, equal strings). The name shown is the inner name (a shared file
  shows under it; none: the file's stem); the file's name is the name made safe for Windows (`<>:"/\|?*` and control
  characters as `_`, trailing dots and spaces dropped, CON PRN AUX NUL COM1-9 LPT1-9 with a `_` after them; two names
  made alike get " (2)"). Names that differ only by case are one preset (ASCII, Latin-1, Latin Extended-A, Greek,
  Cyrillic): saving under one replaces it in its own file, under the new spelling. The folder's reading and every write
  and delete run on the store's own worker; a save or a delete changes the list at once (`app_presets_rev` moves on),
  a scan's list is taken at the frame's start (`app_presets_frame`, beside `app_modes_frame`); a scan asked before a
  save or a delete is read again after them. A delete is C's remove of exactly that file, never a folder.
  Every file's text is checked before picojson reads it (`app_json.h` `Parseable`, the file's SkipValue, shared:
  nested 64 deep at most, no number too large to be one; 60000 `[` overflowed the worker's stack and 1e999 ended the
  program, review 2026-11-20).
  Options > Storage moving the Presets folder calls `app_presets_open` again (menu_storage.c `folders_again`): the
  lists are emptied and read again from the new folder (until 2026-11-20 they stayed on the old one until a restart);
  a scan carries its folder, so the worker never reads `s_root`.
  The page deletes by the row's name (menu_presets.c `st_remove`: the store's preset at that row must still be the one
  shown). A save is written beside its file (`NAME.fzpreset.saving`) and moved over it, so a save over a preset never
  leaves it cut short.
  Limits:
  a file over 64 KB, not that object, of the other page or with no name it can have is skipped (one log line each);
  a body of 8192 bytes or more is refused; 255 a page (the first by name listed; a save past it refused); names
  1..32 UTF-16 units and 95 bytes once trimmed, no control characters. Log: `presets: lobby: N presets in DIR (k files
  skipped)`, `presets: saved "NAME" to PATH (N bytes)`, `presets: deleted "NAME": PATH`, `presets: skipped PATH: why`.
- **Practice's body** (`app_modes.h` app_modes_preset, _default, _apply):
  `{"mode":NAME,"modeFile":FILE,"modeHash":HASH,"values":{PARAM:VALUE,...},"cpus":N,"course":C}`, "modeFile" only
  for one of YOURS, "modeHash" only for a compiled mode, every parameter by name in the mode's order (the race with no
  mode `laps`, `cpu-level`; the track shuffle `laps`; a real's bits), "cpus" the CPU racers row's number where the
  mode has the row. Default is the race with no mode on its defaults on the page's course. Apply finds one of YOURS by
  its file's name (any case when none has it exactly), else by name; values from their defaults, set by name (a name
  gone dropped, a value brought into range, the machine setting's ends never crossed); the course when the mode races
  it. Logs `modes: a preset laid on Practice: NAME (place N); K values of names the mode has not dropped` or
  `modes: a preset's mode is not here: "NAME" in FILE`.
- **A lobby's Default** (net_lobby.cpp, net/README.md "Presets' link side").
- **Tests** (no game; net/tests/run.sh): `test_presets` (the store on folders of its own: saves, a scan again giving
  the same list and bodies, the case rule, names made safe, a delete, bad and shared files (60000 `[`, 1e999: the
  store before 2026-11-20 crashed on each), the limits, the folder moved: 59 checks) and
  `test_practice_presets` (every mode of the list laid back gives its own body, Default, values by name, CPU racers,
  the course, a mode not here: 23 checks).

## The player's settings and Options (M1)

`--data DIR` is the launcher's data folder (the path API's data folder layout, "Where files are kept"): `DIR/settings.json` (Launcher.Core Settings.cs) is read at the start in
place of a launch file, as the launch text the launcher would write from it, and `DIR/recomp-user` is the controllers'
user folder unless `--user-dir` names another. Options (main menu, OPTIONS: `menu/menu_options.c`, flat pages DISPLAY,
GRAPHICS, SOUND, CONTROLLER, ONLINE, REPLAYS, GAME) sets every launcher setting a player can use in native and writes
the file back. **[OPTIONS.md](OPTIONS.md)** is the inventory: every member, its key, what it does, how the recomp
applies it, native before and after, when it applies, what is kept and not shown and why, the GameCube adapter rule,
and the checks. menu-dev starts with `--data data`.

### The Controller page's ports (`app_input.c`, native/options-input, 2026-11-15)

The input module's side of Options' CONTROLLER page: all four ports as the launcher's Controller page sets them
(app_input.h, "Options' CONTROLLER page"; the menu rows are app_menu.c's). Ported from Launcher.Core (release-065):
Files/IniFiles.cs (IniText, IniLines.Get/Set), Files/ControllerFiles.cs (PortOf, Write, WriteFirstStart, WithKind,
WithPort, the dead zones), ControllerSettings.cs (PortSettings, PadControls.LayoutKeys/Plain, ControllerDevice.Offered/
Label, StandardLayouts.For/Applied/IsStandard/FirstStart) and the page's rules (Launcher.App ControllerViewModel*.cs:
OnKindIndexChanged, OnSelectedDeviceChanged, ResetLayout, DeadZonesChanged, Captured, CanRumble, ShowAdapter;
ControllerStart.cs ControllerWords: DeviceName, Layout, IsChoice, the adapter's words).

- **Reading.** The ports are the user folder's files (Dolphin.ini `[Core] SIDeviceN`, GCPadNew.ini `[GCPadN]`: Device,
  the 27 layout keys, the two dead zones), cached until a write, a new user folder, or (first start) a change of the
  devices. With no GCPadNew.ini (or no user folder) port 1 is what WriteFirstStart would write: first_choice's device
  (the adapter, else the first SDL gamepad, else the keyboard) with its standard layout, the same choice the game reads
  then. (Dolphin.ini there and GCPadNew.ini not: the game reads Dolphin's defaults until the first write, the page shows
  the first start, which the first write makes true.) A SIDeviceN the page does not offer is returned as its number.
- **Writing.** ControllerFiles.Write: Dolphin.ini's SIDeviceN always, GCPadNew.ini only for a controller port (Device,
  every layout key set or, unmapped, taken out, the dead zones as `15.0` or taken out at 0); every other line kept
  (IniLines.Set: names case-blind, the last line of a duplicated key kept and set, a new key after its section's last
  line that says something, a new section at the end); the file's BOM and line ends kept (a new file: `\r\n` on
  Windows, `\n` on Linux, as Environment.NewLine); a file is written only when a line differs, beside it and moved over;
  Config/ made. With no controller settings at all port 1's first start is written first. Each write is said:
  ``input: port 2's Buttons/A is now `Button N` (GCPadNew.ini written)``. The ports are read again at the next poll.
- **The page's rules as the launcher's.** Kind Controller on a port with no Device: the first offered gamepad no other
  controller port uses, with its standard layout; none free: kind only (the game then reads Dolphin's default mapping on
  the keyboard, as the recomp would). A device chosen: the same make (DeviceName and backend) keeps the mapping, any other
  gets its standard layout or, with none, an empty table. Reset: the plugged-in device's standard layout, dead zones
  kept. Captured L and R set their -Analog key too. Esc, Alt and the Windows key end a capture with nothing set.
  CanRumble: the adapter's port, or a controller whose plugged-in device has a motor and Rumble/Motor mapped. Device
  choice, Reset, dead zones and binds are refused (-1) unless the port is a controller (the page shows them only then).
- **Test rumble** (`app_input_rumble_test`): the port's motor on for 400 ms (the mapped Rumble/Motor, or the adapter's
  channel as AdapterRumbleN allows) outside RumbleAllowed's hold, stopped by the module's poll on the wall clock; the
  game's own stop commands do not cut it short.
- **The adapter** (`app_input_adapter_line`): the launcher's AdapterText/AdapterValue for an adapter port from the
  helper's states ("Adapter ready" / "Controller in port 3", "No GameCube adapter" / "Wii U switch", "No driver: WinUSB"
  / "Zadig", "In use by another program", "Adapter not opened" / the error; agents' runs: "not opened:
  SDL_JOYSTICK_HIDAPI_GAMECUBE=0"), never "In use by the game" (the game holds it here). A port set to the adapter
  while the game runs turns SDL's own GameCube driver off then, as at SDL's start (not checked: no adapter in agents'
  runs).
- **Not ported**: the runner's gamepad profile (`Sys/Profiles/GCPad/SDL Gamepad.ini`, not shipped with the native
  program: the launcher's copy of it, `app_input_layout_gamepad`, is used, as the launcher does without it); the page's
  "press to set" refuses a port with no Device, here such a controller port listens on the keyboard (Dolphin's default
  device, what the port reads), as M1's BUTTONS did.

### The Advanced page (a port's own settings, native/ctlmenu2b, 2026-11-16)

`app_input_tune` / `app_input_set_tune` / `app_input_reset_tune` (app_input.h): each port's own settings, in
GCPadNew.ini's `[GCPadN]` (Dolphin.ini for the adapter's rumble), a line left out at its default:
- Inner dead zone and C-Stick dead zone: Dolphin's `Main Stick/Dead Zone`, `C-Stick/Dead Zone` (as before).
- Outer dead zone `Piconet/Stick Outer` (50..99; none: Dolphin's Reshape): the main stick's distance past the inner
  dead zone scaled so it is full at that distance. Response curve `Piconet/Stick Curve` (Linear, Smooth d², Sharp
  d(2-d)) on that distance. Accelerator curve `Piconet/Accelerator Curve` on the analog accelerator's amount. Each is
  applied in app_input_map.c only when its key is set: a port without them is Dolphin's maths exactly.
- The inner dead zone's default stays 0% for every pad (measured 2026-11-20, the pad audit's question "does a
  slightly off-centre stick creep?"): the game's own PADClamp (app_pad.c, the clamp region main.dol gives it: min 15)
  takes 15 off the main stick's value and gives 0 below it, and Dolphin's maths gives an SDL stick about 1 a percent of
  its travel. A hidden practice race with the test pad's stick held at 2, 5, 8, 10, 12 and 15% (SDL's 655 .. 4915)
  and A held: the game read 2, 5, 8, 10, 12, 15, and after its clamp 0 each time; no creep, so no default of ours
  (other games' 8-10% is what the game's clamp already does). **Test switch** `APP_PAD_LOG=N`: every N-th PADClamp,
  port 1's main stick as read and after the clamp (`input: PADClamp: port 1's stick 8 0, after the game's clamp (min
  15) 0 0`).
- Slide at: Dolphin's `Triggers/Threshold` (90 when left out): the pull past which the game gets L or R.
- Rumble: a controller's `Rumble/Motor` (empty: off; on: its standard layout's motor expression) and its strength
  Dolphin's `Rumble/Motor/Range`; the adapter's port `AdapterRumbleN` (no strength: the GameCube motor is on or off).
  It is the port's own: a layout's change and Reset keep it, and the layout's match (Default / Alternative / Custom)
  ignores it. A new controller (another device taking the port) starts with the Advanced defaults and rumble on.
  The one global Rumble switch of before (settings.json `rumble`) is swept: Options no longer has it, the launch text
  never turns rumble off, and settings.json's member is taken out at the next save.
- The page's live look: `app_input_tune_live` (app_input_map_live: the main stick read and as the game gets it, the
  triggers and Slide at, the accelerator).

**Test switch** `APP_INPUT_OPTIONS_TEST=FILE` (off when unset): the page's calls from a script, one step a line
`FRAME VERB [PORT [ARG]]`, ports 1..4: `say` (every port as the page would show it: kind, device and label,
connected, layout words, dead zones, CanRumble, the adapter's words, the controls; the devices offered), `kind P
off|controller|adapter`, `device P ID`, `reset P`, `rumble P`, `deadzone P stick|cstick PERCENT`, `capture P KEY` (the
next input bound when it comes), `tune P inner|outer|curve|cstick|slide|accel|rumble|strength VALUE`, `tunereset P`,
`key P ROW SLOT NAME` and `keyclear P ROW SLOT` (the keyboard page's rows; `say` lists them and each port's own settings). The virtual pad (`APP_INPUT_VIRTUAL`) now has motors of its own: SDL's calls are
said (`input: APP_INPUT_VIRTUAL: the test pad's motors 65535 0`); its callback is defined for Windows only under
`_WIN32` so that it keeps Windows' convention (in no IR winabi's table reads, as app_window.c's window_proc).

**Checked** (2026-11-15; scripts in scratchpad `optinput/`: vtest.sh, lrun.sh, oracle/oracle.cs; files in
`D:\FZero\optinput-runs`):
- Windows, the virtual pad (wincheck PASS, hidden, muted, SDL_JOYSTICK_HIDAPI_GAMECUBE=0; `in\steps-full.txt` on a
  copy of `in\vuser`: ports 1 and 4 the keyboard, extra sections and keys, CRLF): port 2 made a controller took the
  virtual pad with the gamepad layout; Buttons/A, B and Triggers/L captured as `Button N`, `Button W`, `Shoulder L`
  (L-Analog too); dead zones 15 and 25; Test rumble: the pad's motors 65535 then 0 after 400 ms; port 3 a controller
  with no gamepad free (kind only), then the adapter ("Adapter not opened"); port 2 Reset ("Standard" again, dead
  zones kept); port 4 off ([GCPad4] kept); port 2 to the keyboard and back to the pad; the same kind again wrote
  nothing. Both files after the run are **byte-equal** to what the launcher's own Launcher.Core.dll (ControllerFiles,
  StandardLayouts, the page's rules transcribed in oracle.cs) writes for the same steps on the same folder (`u-full2`).
- An empty user folder (`steps-empty.txt`): port 2 made a controller first wrote port 1's first start (the virtual
  pad, `SIDevice0 = 6`, [GCPad1] whole) then `SIDevice1 = 6`; equal to the launcher's WriteFirstStart + Write (line
  ends aside: the oracle runs on Linux) (`u-empty1`). On Linux headless the same from an empty folder (keyboard first
  start, LF files).
- Linux headless, a race from snap-before-1L.win with f2.rows and FZGX_PAD presses, `--user-dir` a copy of vuser:
  trace (1171 lines) and states byte-equal to native/dev 03560041's program; the user folder's files untouched.

### The analog accelerator (`Piconet/Accelerator`, native/ctlmenu, 2026-11-16)

Options > CONTROLLERS' Alternative layout puts the accelerator on RT, analog. Where the game reads it: fn_1_3308
(main.rel _prolog) reads the pads (fn_1_1304) and fn_1_21E4 builds each port's 6-byte control record at .bss 0xA88
(byte 4 the accelerator 0..100, byte 5 the brake) from the save's button settings (.bss 0xAA0; fn_1_1DF0: a digital
bit gives 100, else the largest of the axes the word selects). That record is what races read, and what the game's
replays, Piconet's replays (Recorder rows) and online (net_internal.h PAD_RECORD, rollback INPUTS) carry: an analog
amount travels as it is, **no format change**. The game's own options cannot give RT's amount here: GX sets
PADSetAnalogMode(3), which zeroes analog A/B, and its L/R analog choices take the triggers the slides use.

So: a site row (app-sites.tsv, fn_1_3308, after fn_1_21E4, before the replay hook) raises record byte 4 to
`app_pad_throttle(port)` when that is larger, and only for a port whose mapping has `Piconet/Accelerator`
(app_input_map.c: its amount after the trigger dead zone, 0..100, in app_gcpad has_throttle/throttle; app_pad.c keeps
it for the port the game reads, -1 otherwise and in the background race). With no such key nothing is written: Default
races are the same bytes as before. A full pull also gives GameCube A (`Trigger R` > 0.97), for the game's menus.

A partial pull in the countdown goes through as it is: it revs and gets the game's rocket start (shots: RT 81% from
field 1200, 256 km/h just after GO). An all-or-nothing countdown rule was tried on 2026-11-16 because of a wrong
reading (speeds taken after an unsteered machine had hit the walls; menu/README.md "The analog accelerator drives")
and taken out the same day.

### Menus keep the standard buttons (native/ctlmenu2, owner 2026-11-16)

A layout (Alternative, Custom) changes racing only. Everywhere else every pad reads its Default's controls: A confirms,
B goes back, and the hints show those buttons. That covers our menus and the game's own (its pause, results and
screens). Keyboard and the GameCube adapter are not touched: the keyboard has no layouts, and a GameCube pad goes raw
to the game.

- **The standard buttons** (app_input.c `std_frame`): for a controller port whose device is an SDL gamepad,
  `app_input_map_with_layout` (app_input_map.c) builds a second mapping. It takes the port's own section with the
  Default layout's controls in place of its own (buttons, D-pad, stick directions, triggers, the accelerator). The
  device, calibrations, dead zones and rumble stay the port's. When the controls already are the Default's it builds
  nothing, and the port reads the same as before. The mapping is made again when the devices change.
  `app_input_pad_standard` gives that status; `app_input_menu_buttons` reads it for every port.
- **The glyphs** (app_input.c `app_glyph`): a gamepad's hint shows the Default layout's control for the action, not
  the port's mapping (on Alternative, A showed RT before).
- **The game's pad read** (app_pad.c `layout_read`, `app_pad_status`): the game reads the port's layout only while
  the race is being driven: mode MD_GAME (.bss 0x960 = 2), phase the countdown (0x28) or the race (0x29) (.bss
  0x3C2A), and not paused (fn_1_3EFA8). In every other state it reads the standard buttons. The game's state alone
  decides it, at the pad read (fn_1_3308, the frame's first step), so the control record the read makes is what the
  race, its replays and online carry, as before. A button the new mapping reads that was already held at the switch
  stays unread until it is let go (`held`), so a held RT does not become a press.
- **Checked** (Windows, lockstep, hidden; virtual pad xbox on port 1 with the Alternative layout, user dir `u-alt`):
  - South (A) chose SOLO, RACE, the laps and START.
  - In the race, START opened the pause and south chose CONTINUE. The pause's hints showed A and B.
  - The race was recorded (Settings recordPractice) and played back from the file: the scrubber reported "0 of 2360
    front steps differed from the recording; 0 of 3707 steps run at the play position differed". The live run's trace
    and the playback's are equal on all 2724 steps they share, the pause included.
  - Default exactness: the demo, menu off, 1800 frames, `--trace`, south held from field 300 on a Default pad. This
    branch against menu-dev's c4584ba4: trace.txt and trace.txt.states byte-equal.

## The game's own controller options (native/gameopts, 2026-11-15)

Options > CONTROLLER > SET UP IN THE GAME (the launcher's label) opens F-Zero GX's own controller options (Options,
Controller: Calibration, Customize, Controller Rumble) over the demo, the recomp's design (port/core options_screen.cpp)
at native's title request (`app_gameopts.c`): the demo's race hands back; Options is asked for in the title's place
(.bss 0x968 = 3) and the game's mode machine starts it (fze.option.rel read from the disc and linked, `app_module.c`);
once its first menu stands, the save is loaded as the title's card sequence loads it (fn_1_AA6D8(2, 0, ..) into
lbl_1_bss_718E0, then fn_1_C34F0); the controller menu is asked for (0x96A = 0x4D); the pad is the game's while the
player is in it. B there asks for the first menu: once it stands Options is left as its own B leaves it (0x970 = 1: its
fade, then the mode request), the module is unlinked, the title request is answered with the next demo race, and our
menu opens on CONTROLLER. The demo does not pause: it hands back and a new demo race starts after the visit.

The memory card (`app_card.c`): the SDK's CARD calls natively; slot A holds f_zero.dat, the progression record
(menu_progress.c, DATA/progression/8P-GFZE-f_zero.dat.gci). The game saves as on a console: f_zero.000 made and written,
f_zero.dat deleted, f_zero.000 renamed f_zero.dat; here both live in memory and the record changes once, at the
rename (progress_card_write: checked as an imported save, then written beside and moved over). The card's serial is
made from the save's four serial words (0x2066, 0x2060, 0x7580, 0x2200), so the game takes the player's file as it is
(Dolphin rewrites those words instead). Formatting is refused; another file name cannot be made. APP_CARD_LOG=1: a
line per call.

Races: the core's card folder (Host::CardFolder) is the record's folder when `--data` is given, so boot.cpp
WriteControllerOptions writes the player's button settings, stick calibration and dead zones into every race, Solo and
online, as the recomp does from its card. Without `--data`, the user folder's card as before.

What the generator needed: a third module (simset.OPT: fze.option.rel's 78 functions and the card driver's, seeded
from the driver's tables; SIM_RELM and sim_fntab_module place them where the game links the module); fn_1_4B6D4 and
fn_1_4B788 (asm only) in C (port/native/ppc/ppc_rel.c); site-overrides rows: the driver's dispatch fn_1_B4AC0 passes
its entry as a pointer, and fn_1_B03CC's (load) and fn_1_AD264's (save) case labels are retail's (the decomp labels
their blocks in order; checked against the jump tables). fn_1_AECCC and fn_1_B171C (the driver's kinds 1 and 3) have
the same fault and are not fixed: the controller options never reach them.
fze.option.rel's drawing passes GXColor by value to fn_800371F8 (asm, takes it by reference): site-overrides rows
pass it by reference in fn_4_1444, fn_4_18B8, fn_4_2394, fn_4_2700, fn_4_28FC.

Checked 2026-11-15 (scratchpad runs, seed 1): a scripted calibration (stick at +-127, diagonals 90) and button swap
saved twice; the record's port 1 stick gate held exactly those values, ports 2-4 the defaults; the next Solo race read
the player's options from it; --import-gci of that record kept it byte for byte and the race read it. On Windows a
virtual SDL pad through our mapping calibrated to +-101 / 71 (the GC octagon our layer gives), the same record
otherwise. A GC adapter port bypasses our layer (app_input.c port_status: the adapter's raw status), so the game's
calibration is the only one a real GC controller meets.

**The race's sounds stop at the hand-back** (native/sndexit, 2026-11-15). The owner heard the engines in the game's
Options. MD_GAME's exit (fn_1_37E98; also the title's _epilog when its demo race ran) stops the race's sound with
fn_1_A0AA4: stop commands to every channel (0xA6000000, 0xA5100000, 0xA0000300/400/100), then a wait on 0x6EAA4 for
the sound frame (fn_1_9FF58, the AI interrupt's), then the race's pack unloaded (fn_1_A116C) and the music stopped.
Natively nothing ran the interrupt inside the wait: its 100 ms ran out and the time-out's reset fn_1_A04C4 cleared the
driver's run flag 0x6EAA6. From then the driver did no work, so the race's voices kept their last loop (15 voices:
the engines, the rides and the race's music, at a fixed level) until the next sound start (the next race's title
request) set the flag again. A race-to-race course switch hid it; Options never has a sound start of its own.
- app-sites.tsv: fn_1_A0AA4's wait runs the AI tick (app_sound_tick), as fn_1_A0680's row does; the same for its
  twins fn_1_A1364 (the title's and the ranking's exit) and fn_1_A02F0 (a reset's sound shutdown).
- The visit runs the title's sound start (app_direct.c app_title_sound_start, which every title request runs) where
  Options is asked for in the title's place. The recomp's visit leaves a title that ran it. Without it the stop's
  commands leave Options' cursor sounds at volume 0 (VE 0); with it they play (VE 20438).
- site-overrides.tsv, fn_1_9FEE8: the effects' free hook takes the block as a u32, as its callers pass it
  (fn_800253F0, fn_8002420C, fn_80024C88, fn_80025C70). As a `void *` it read a guest address as a host pointer,
  so a game reset's sound shutdown stopped there.
Checked (scratchpad sndexit, level.py over --wav and FZGX_AXLOG): before the fix, from the hand-back on, 15 voices at
one fixed mix, the WAV at -11 dBFS through Options. After it, the race's voices go within 0.5 s of the fade to the
two of Options' music (/snd/adx_bgm/yobi2.adx, track 55, VE 13045 L/R) at -21 dBFS. The cursor's sounds start
voices at VE 20438. On B the game fades to silence (-93 dBFS), and the next demo race's sound returns 1.7 s later.

**The sound's two edges** (native/audioedges, 2026-11-15). The owner heard a brief stutter as the program started
and as it ended. Measured with `APP_SOUND_DEVICE_WAV=FILE` (app_sound.c: what the device is fed, as its thread pulls
it, into FILE, with FILE.csv a line a pull and FILE.push.csv a line a push; a muted run opens the device for it only on
SDL's dummy driver), in hidden paced runs that leave by the menu's EXIT (`SDL_AUDIO_DEVICE_SAMPLE_FRAMES=320`: 10 ms
pulls, as WASAPI's period).
- Start, before: the device ran from the game's eighth frame on an empty fifo, while the program was still starting
  (pushes 200-500 ms apart). The grid's race sounds came on a queue of 2 granules, and three 7 ms gaps and three
  replays followed in the first 100 ms; in the owner's start the menu's set-up then held the frames 7.5 s. Now the
  game's sound reaches the device only from the menu's start (app_sound_begin; at once without a menu), as the recomp
  has the course's load muted (LiftLoadPace). The device stays open but paused until the start hold is over, then starts
  with 40 ms queued (SOUND_START_GRANULES: half the fifo's target, Dolphin's own steady point). After: the first
  sound in the feed's first 8 ms, and no gap, replay or jump in the first 3.5 s (queue 6 to 15 granules).
- End, before: the device went on pulling through the drawing's teardown (100-250 ms). The fifo, still running,
  replayed its last granules (gap fill, fading) and the process's end cut it mid-sound (last 10 ms at peak 1116).
  Now app_sound_end runs first in the frame loop's end, and also at atexit. As the recomp's ShutdownSoundStream
  does, it turns the fifo's running off. The device's thread then fades its feed to zero over 10 ms and feeds silence.
  After 2048 frames of silence the stream is paused and destroyed. After: a 10 ms fade to 0, then 70 ms of exact
  silence, the device closed 100 ms after the end was asked, before the drawing's end.

## Time Attack (native/solo-modes, 2026-11-17, landing 1)

Solo > TIME ATTACK > START runs F-Zero GX's own Time Attack (race type 2) as a plain game: the game's fly-over,
countdown, pause (Continue, Retry, Settings, Select Course, Quit), results, name entry, autosave, records and menu
after the race; three laps alone, its in-session ghost. Program side `app_timeattack.c`, a visit like the game's
controller options: the demo hands back; at the title request the race starts from the boot's state
(`app_fresh_put_game`), the data window as main() left it with the image's MODE word and the session's words (control
+0x74, +0x78) at 0, so no image routine is in the game's hooks, no rule site of the image acts, no endtest, the pad is
the game's; app_direct.c's title request runs as for every race (heap, sound start, the save's defaults) and in place
of its set-up (`app_timeattack_title`) the player's save is loaded as the title loads it (the card task
fn_1_AA6D8(2, 0, ..) into lbl_1_bss_718E0, about 55 fields, the title request held by `app_mode_hold`; then
fn_1_C34F0, which also unpacks the game data with the records into .bss 0x7F0C0); then sel.rel's own set-up for Time
Attack (menu entry 2, one human and one racer, fn_1_EB29C, fn_1_34E08, picture groups 0x8B and 0xA1, no rule flags,
type 2, fn_1_3ED8C(0, 3, 1, course, 10, 1, 0), port 0's entry) and MD_GAME. Quit (title) and Select Course (mode 1,
taken as the title's) bring the demo back by next_race's way back of a race from the menu (`app_direct_menu_race`),
and the menu opens on the TIME ATTACK page. The order matters: the load comes after the boot's state is put back and
after the save's defaults (fn_1_C3378 clears the card image, fn_1_F7A20 the game data).

The frame-count check (fn_1_2C768 against the race clock, fn_1_35178) holds: a plain game has one step a frame, no
stood step, no rollback; the game's own pause stops step and clock together. What the generator needed: GhostCalc
(fn_1_E9BA8) kept the decomp's handler pool (.data 0x3E358) as host statics and did not compile; global-places.tsv now
places its table, state and pending words (.data 0x3E3F0, 0x3E52C, 0x3E530, read off its asm), where GhostDisp and
fn_1_EB080 read and write them. fn_1_EB29C is an app seed (simset.py). The closed task table has GhostCalc (RUN) and
fn_1_2DB50 (the results' reward message, SKIP to the presentation).

Checked (Linux headless, 6000 frames, menu script + FZGX_PAD): Solo > TIME ATTACK > START on course 1; the save loaded
(55 fields); the fly-over, countdown, GO; A held: 513 km/h after the start; the game's pause and Continue; pause, Retry
(its Yes/No: Left then A) back to the countdown and racing again; pause, Quit: the demo's next race and our menu on
the TIME ATTACK page. Race type 2 at every change and at the end; the race clock equal to the check's count
throughout (698 = 698 at the end). Not checked then: a finished run, high refresh on Windows, Save Ghost and Save
Replay (landing 2 below).
A Garage build races as itself since landing 3 below.

### Landing 2: ghosts and a finished run (native/ta-ghosts, 2026-11-17)

- **The GHOST row** (menu_timeattack.c, between MACHINE and START): Best with its time (the fastest ghost of the course
  in the Ghosts folder), Staff with its time (when the disc has ./staff_ghost/ghost%d.dat and the player has it: bought
  in the shop, fn_1_F21B8, when Options' "Follow the game's progression" is on; always with it off), Off; "None", dim,
  when the course has neither. The folder is read off the game thread (app_card.c `app_card_ghost_best`: a detached
  thread, two lists published with atomics, read again after a ghost is written or the page opens); the header is
  parsed for display only (entry + 0x2060: +1 course, +0x24 min, +0x25 s, +0x26 ms).
- **At START** (app_timeattack.c `ta_set_up`, a step app_solo.c polls before MD_GAME) as the course select does it: the save loaded, sel's menu state and
  fn_1_EB29C; with a ghost wanted fn_1_EB330 (the card's ghost list) polled by fn_1_EB4BC (1 while it runs, 0 when the
  list is in: about 180 fields), fn_1_F1D70 then fn_1_F1ED0(bit) (0 staff, i + 1 the list's entry i: for Best the
  course's fastest), then fn_1_EC910 (it does nothing unless fn_1_EB330 ran, so it runs for Staff too). With
  progression off and the staff ghost not bought, its bought bit (game data + 0x4938 + (a-1)*6+b, bit 4, a/b from
  fn_1_12EF80) is set around fn_1_EC910 alone and put back: the save never holds it.
- **Ghost files** (app_card.c): files 2..126 of slot A are any kind the game makes: ghosts (fzg, card type 2) are
  `APP_PATH_GHOSTS`/8P-GFZE-<name>.gci, replays (fzr) `APP_PATH_SAVES`; list (CARDGetStatus), read, create, write, set
  status, overwrite, rename and delete; written beside the file (.native-tmp) and moved over; read again at each mount.
  Host memory (malloc'd bytes, plain statics: the card is the game thread's, never the step's). The save (files 0 and
  1) is as before.
- **The card menu's state was split**: memcard.c's fn_1_BA144 unit (the card's file menu: Save Ghost, Save Replay)
  defines the card driver's state under names of its own (gPorts, gPortX, gCardResult, gCardBusy, gFiles, gSerials,
  gFlag8CD8, gMeta, gFlag94CC and the gaps); as host objects (step-host-data.tsv rows) it saw ports no task ever
  finished (unk_2 0, not 255) and returned "busy" forever. global-places.tsv now places them at retail .bss 0x716C8 ..
  0x7AB8C (read off fn_1_BA144's asm: r30 = lbl_1_bss_716C0, r29 = r30 + 0x10000), where the driver's other units
  read them as lbl_1_bss_716C8.
- **The name entry faulted** in sprintf (fn_1_147A04): the decomp's zeroed pool tables 35/36 hold relocated string
  pointers; site-overrides.tsv renames them to `fzgx_pool_lbl_1_rodata_92C0_unk_498` / `_unk_4F8` (retail .rodata
  0x9758, 0x97B8), placed by memrule's general rule.
- **Test switch APP_TA_AI_DRIVES=1** (tests only, off by default; shared with Grand Prix: app_solo.c
  `app_solo_cpu_drives`): at GO the game's CPU
  driver takes seat 0 (fn_1_8D894, the game's own hand-over for a finished human), its port byte (+0x474) put back so
  the game still counts port 0's player (fn_1_32A40's finish bookkeeping needs it, else the race never leaves phase
  0x29), and set to -1 the frame after the finish as the game's hand-over leaves it. Validity: the game's checks are
  untouched; the run stayed race type 2 (no 6) through the finish, the results and the save; its time is the CPU's.
- After a Time Attack the demo's followed machine is the Garage's build again (menu.c: `race_build_ready` at the
  page's entry; `menu_show_timeattack` no longer clears `s_race_back`).

Checked (Linux headless, one run of 13000 frames, throwaway --data, APP_TA_AI_DRIVES=1, menu script + FZGX_PAD):
course 1, ghost Staff (no saved ghost yet): the list in after 179 fields, the staff ghost on, the ghost task 16 then
-1 before the countdown; the CPU finished three laps in 1'23"509 as race type 2; results, name entry, rank, the
autosave (f_zero.000 renamed f_zero.dat in progression/); the after-race menu (items 23E8), Save Ghost: the game's card
menu, its file list, A to save: data/Ghosts/8P-GFZE-fzg0000001396632e58.dat.gci (0x6000 + 0x40 bytes; course 1,
1'23"509 in its header); the message closed, Quit (Left for Yes): the demo again and the page, then START: "ghost
Best 1'23"509"; the card's list, the ghost to ARAM ("1 card ghost(s)"), the ghost task 14, 16, -1, the countdown and
the race (phase 0x29, the ghost task playing). No sim_missing, no fault. Not checked: Retry against the run's ghost,
Save Replay (the fzr path exists, never run), the Staff value's dim/hidden cases on screen, a Windows run (the Windows
build compiles), the Ghosts folder moved by Options > Storage (app_paths_move.c moves every file of the folder: read,
not run), the demo's followed machine after the race (read, not run).

### Landing 3: custom machines race as themselves (native/ta-store, 2026-11-17)

The page's build (a stock machine, or a custom one: three parts, their colours, a pilot, and the emblems kept for it)
goes to the game the way its own machine select puts a garage machine there (`app_solo_machine.c/.h`, shared with
Grand Prix):
- **The page side** (app_menu.c `solo_build_of`): an `app_solo_build` in host memory: stock id and colour, or the three
  part ids, their colour words as a garage record holds them (`garage_record_words`: a part in its own colours is its
  stock colour 0 word; the race entry's 0 is the image's convention, not the game's), the pilot; the setting; the
  emblem set (`emblem_build_set`, the rule the racer's emblems follow). The menu's own race emblems are cleared
  (`emblem_race_clear`): the game draws the player's.
- **The set-up** (`app_solo_machine_lay(0)`, after the save is loaded, before fn_1_34E08): the four profiles cleared as
  sel.rel's start clears them (fn_10_3350); a stock machine with no emblem: its id and colour in the menu state, as
  the grid's; a custom (or a stock one with emblems): the customize module's garage record written into port 0's
  profile (fn_1_36AD0() + port * 0x81C0) by `emblem_record_fill` (flags 0xC0000000 or 0x80000000, the part entries
  at +0x81A4, the emblem slots and their count +7), then +0x81A0 the pilot (a stock one's id), +5 the select
  screen's slot 41, +8 the emblems' part count, the machine word 0x36 + port (fn_10_B2C8's restore). Then as sel's
  fn_10_436C: fn_1_12F10C(profiles) (the table archive.c's fn_1_12D404 names a garage machine's pilot from; without it
  the HUD's portrait was Captain Falcon's) and fn_1_12AF7C (their colours' table). Both are app seeds (simset.py).
- **The entries** (`app_solo_machine_entry`, fn_10_D2C's rule): a machine word above 40 becomes 50 + port for a parts
  machine, else the record's +0x81A0. fn_1_3EC88 then copies the entry into the profile's +4..+0xF (so +5 is 50
  from there on: the record and the ghost say 50, 0x32, a "custom" by the ghost's 0x29..0x39 test).
- The race reads the profile by port as the game does with a garage machine: the models (fn_1_3181C fn_1_14F38C),
  stats (fn_1_82EDC: the Time Attack's stats check passes), colours (fn_1_151C9C), name, the results' pilot and
  parts, the emblems (fn_1_82C70: shells and work set up). No image site acts (a plain game).
- Grand Prix (native/grandprix) needs: in its set-up, `app_solo_machine_lay(0)` in place of writing the machine,
  colour and setting words; in `app_solo_ports`, `x[1] = app_solo_machine_entry(p)`; its page start
  `app_solo_machine_take(&sb)` with `solo_build_of(b, &sb)` (app_menu.c), as `app_timeattack_ask` does.

Checked (Linux headless, throwaway --data, APP_TA_AI_DRIVES=1, APP_TA_LOG=1, GARAGE_TEST_BUILD "custom 3 12 20 5 1 0
#FF2040 60": body 3, cockpit 37, booster 70, pilot 5, colours stock 1 / own / paint; ESTORE_FILE with two emblems):
the profile laid (flags C0000000), seat 0 machine 50 with parts 3 37 70 and pilot 5 in the race block, its car's
emblem shells set up (fn_1_FD844's result 1); the CPU finished 1'30"178 as race type 2 (never 6), results, name
entry, save; the course's record 1 says machine 50, pilot 5, setting 60, parts 3 37 70. A stock build (7, colour 2)
the same as before: machine 7, record 1'29"988. Windows (wincheck, hidden, lockstep): the countdown and first seconds
show the custom machine (green body, red-pink booster) and Pico's portrait. Not checked: the emblems on screen (the
game's set-up of them is logged; the chase view hides the top), a stock machine with emblems, Grand Prix.
The generator: two app seed rows; the tree's existing units byte-identical (only sim_fntab.c, the tables and the new
unit fn_1_12AF7C.c differ).

### Landing 4: the ghost store (native/ta-store, 2026-11-17)

Ghosts are kept in our own store, never on a memory card's terms (`app_card.h`, app_card.c "the ghost store"):
- **The store** is the Ghosts folder (APP_PATH_GHOSTS), any number of files. Each ghost is the exact file the game's card
  writer makes (memcard.c fn_1_C062C kind 2: the 0x40-byte entry of our CARDCreate/CARDSetStatus, 0x6000 bytes with
  the game's checksum, kind 2, version 1, banner and icon, the 0x28-byte header and samples at +0x2060), so an export
  is the file itself and a .gci from Dolphin or a console loads unchanged. Names are Dolphin's (8P-GFZE-NAME.gci); a
  name already on disk gets "-2", "-3" (the game names files from the console's clock, which this program's runs
  repeat). The auto-saved best of each course lives in `Ghosts/Best/` (one per course; app_paths_move.c moves
  subfolders with the folder); every other file (Save Ghost's, dropped-in) is never removed or replaced by the program.
- **The card's view**: the game's card never lists the folder. At a Time Attack's set-up (app_timeattack.c LOADING,
  after the save is in) `app_card_ghost_view(course, wanted)` reads the store's headers once and the next mounts show
  the course's ghosts, the chosen file first, then the fastest, at most APP_CARD_VIEW_MAX (8; the game's list loads
  every listed ghost into its heap, 0x3E80 bytes each); for Staff and Off none; after the list is in
  (`app_card_ghost_view_end`) none, so the after-race Save Ghost and Save Replay have room and no stored ghost to
  overwrite or delete (their card screens show only the new file). Replays (Saves folder) are as before.
- **The auto-saved best** (app_timeattack.c `auto_save`): when the menu after a finished run opens (the results
  screen's state 10: the record and its save done), the run still race type 2, its ghost recorded to the finish (.bss
  0x7B18C, set by fn_1_EEB44) and not too long (.bss 0x7B190), and faster than every stored ghost of the course
  (`app_card_store_best`: the view's read, plus every ghost written since), the game's own Save Ghost is asked
  (fn_1_EB080(11), as the menu's): the compaction (11) and the card menu's set-up (12) run; at state 13 (the card
  screens, fn_1_EF4F8 over fn_1_BA144) the card menu's state is laid as BA144 leaves it on "save, slot A, the new file"
  with no file listed (+0x14 = 1, slot and row 0, rows 1, step 6) and state 5 asked as EF4F8 asks it; the header (5),
  the write request fn_1_C0510 (6), its wait (7) and the close (8) are the game's. The write's card task (fn_1_AA6D8 from
  fn_1_C062C, no flags: messages drawn, the last waiting for A) gets the flags of the game's own automatic record save
  (fn_1_C24A4's 0x2004: no message drawn, the last one timed) the first frame it exists, so no card screen and no
  question. The game's menu takes no input while its ghost save runs (fn_1_EB248). `app_card_ghost_auto` makes the
  next ghost file the course's best: written to Best/, then the course's other Best files removed.
- **The page** (menu_timeattack.c): GHOST offers Best, each other stored ghost of the course (time, and the name of the
  save's record with that time, decoded from the name entry's Shift-JIS: `progress_record_name`), Staff, Off; START
  passes a chosen file (MTA_GHOST_FILE), found in the game's list by its 0x28-byte header. EXPORT GHOST (dim for Staff,
  Off, none) writes the chosen stored ghost byte for byte (`app_card_ghost_export`) where the player picks in SDL's
  save dialog (app_dialog.cpp kind 6, SDL_ShowSaveFileDialog, offered "COURSE m'ss.mmm NAME.gci" in the Ghosts folder, made when missing);
  TIMEATTACK_TEST_EXPORT=FOLDER writes there with no dialog (tests); the row's line says "Saved NAME.gci".

Checked (Linux headless, throwaway --data, APP_TA_AI_DRIVES=1, course 1, runs in ~/projects/ta-store-runs):
r0b (the build before this change, stock 7): Save Ghost wrote Ghosts/8P-GFZE-fzg000000139547c790.dat.gci (1'30"735),
kept as the "older" file. r1c (fresh, custom build): no stored ghost; at the menu's opening the run (1'28"150) was
saved by itself: states 12, 13 (laid), 6, 7, 8, 0 in 66 frames, no button, flags 2024, Best/8P-GFZE-fzg...dc60.dat.gci;
then the menu's Save Ghost (its own card screens) wrote a kept Ghosts/8P-GFZE-fzg...4d28.dat.gci beside it; Quit; the
page's EXPORT GHOST wrote the file (24640 bytes, `cmp` equal to the store's). r2 (r1c's store + the older file + 10
copies + 130 ghosts of other courses, 143 files): the GHOST row's older file chosen (Left x3): the view 8 of the
course's 13, the game's list in after 219 fields, its entry 7 matched by header, ghost task 14, 16, -1, the race with
it; the run 1'31"311 not faster than 1'28"150: not saved; Save Ghost wrote a kept file among the 143. r3 (only the
exported file in a fresh Ghosts folder, GHOST Best): listed, loaded (header machine 50, parts 3 37 70), decoded and
raced; the run 1'27"578 faster: saved to Best/. r4 (only the older file, put in Best/ as an earlier auto best): raced
as Best, the run 1'27"578 faster: the new Best file written, the older one removed; Quit; EXPORT GHOST "Twist Road
1'27.578 AAAAAAAA.gci". Race type 2 throughout, no sim_missing, no fault. No real console or Dolphin ghost .gci on
this PC (Dolphin's GC folders hold none): the export's entry was compared against Dolphin's GCI layout (GFZE, 8P, 0xFF,
banner RGB5A3, name, time, image 0x60, icon RGB5A3, speed 3, public, start, 3 blocks, 0xFFFF, comment 4) and its frame
is the game's own writer's. Not checked: a Windows run, the save dialog itself (never opened by a test; the default
name's placement in SDL's dialog per platform unverified), Retry against the run's ghost after an auto-save (Retry ran,
the slot was not logged), the one frame the write's card task exists before its flags are set (a message may be drawn
for that frame), the frame's date text (OSTicksToCalendarTime's fixed date, app_os.c), the Ghosts folder moved by
Options > Storage with a Best subfolder (read, not run).

## Grand Prix (native/grandprix, 2026-11-17, landing 1)

Solo > GRAND PRIX (CUP, CLASS, MACHINE, START) runs F-Zero GX's own Grand Prix (race type 1) as a plain game, with
Time Attack's visit (`app_solo.c`: the demo hands back, the boot's state, the player's save loaded by the card task,
the mode's set-up, MD_GAME, the demo and the mode's page after). `app_grandprix.c` gives sel.rel's set-up for it (menu
entry 1, one human, 30 racers, the class at M+8 / M+0xA, the cup at M+0x8C, the machine, colour and setting;
fn_1_34E08's lineup, picture group 0x8B, no rule flags, type 1, fn_1_3ED8C(0, 3, 1, cup, 10, 30, 0), port 0's entry).
The five races are one MD_GAME: the game's course intro, machine setting, course view, countdown, race against 29
CPUs, results and standings, the next race's course loaded in place, retire (fail_result, a spare machine, the race
again), pause and Quit. The ports without a player get no machine (M+0xE -1, as sel leaves them): with the demo's
three left there, the setting screen loaded three more pilots (1.4 MB each) into the course heap and the third
allocation failed. New closed-table tasks: fn_1_8F62C (the setting screen's pilot), fn_1_40BE4 and fn_1_40D44 (the
finish's picture), all SKIP to the presentation. The humans' count is also in the select state's flags, M+0x94
0x20000000 for one (0x40000 two, neither three or four), as sel's machine select sets it from M+0x4 (fn_10_BD64);
`app_solo_ports` lays it for Time Attack and Grand Prix. The setting screen picks its layout by it (fn_1_12B120,
fn_1_132774): until 2026-11-18 it was never set and a lone player got the four-player split (a quarter-size BALANCE
panel and pilot in the top-left corner).

The cup's end asks for mode 14, the cup's ceremony (fze.winning.rel): see "Landing 2" below. Each race's results
save on their own (fn_1_1310FC, results state 9). After the last race's save, at race_result's exit, fn_1_2CBAC
(stcoli.c; type 1, race index 4) reads the cup's final place (R+0xDC): first place puts the cup cleared for the class
(fn_1_FA154) and its unlocks in the game data; every place's tickets (.bss 0x5138 +0, .rodata 0xDBE4[class][cup][i])
and the part or machine won wait in the reward block for the reward messages (fn_1_3FDA8 -> fn_1_2D524).

Test switch `APP_GP_TEST` (tests only, off by default; `APP_GP_LOG=1` a line a second, in the ceremony its message state): `drive` (or APP_TA_AI_DRIVES=1: the
game's CPU driver on seat 0 at each GO, app_solo.c `app_solo_cpu_drives`, fn_1_8D894 with the port kept: the finish
count R+0xC and the rewards go by the port), `out=N` (seat 0's energy held at 0 from 10 s into race N until a hit
retires it), `race=N` (race N of the cup after race 1), `laps=N` (the laps passed to fn_1_3ED8C, 3 without it: five
races and the ceremony fit one test run), `win` (implies drive: from each GO the 29 others are held to half seat 0's
speed, M+0x17C and the velocity M+0x94..0x9C scaled, so seat 0 comes first and the game's standings and rewards see
place 0; the reward block and the save are never touched).

The visit opts in to the game's own save after the results once the player's save is loaded (app_card.c "The game's
save after a race's results", `app_card_race_saves(1)`), and its hand-back
waits for a card task of the game's to end (fn_1_B7C00, bounded) before the race's arena goes.

Checked (Linux headless, the menu script, A taps, APP_INST_STRICT=1, no sim_missing): Solo > GRAND PRIX > START on
Ruby, Novice; races 1 to 4 in one run (courses 1, 16, 26, 8, each finished, results, save, the next course in place;
race 5 started when the run's frames ended); `race=5`: race 1, then race 5 (course 5) finished, mode 14 asked, the
autosave (the game data unchanged since the results' own save, so nothing written), the demo again on our page;
pause, Quit (Down x3, A, Left, A): our page; `out=1`: fail_result, 5 spare machines to 4, the race again. Not checked:
a cup won (a podium: the cup cleared written by the mode-14 autosave), GAME OVER, Master or the AX cup, Windows.

### Landing 2: the cup's ceremony (native/grandprix, 2026-11-17)

"finish" on the last race's results asks for mode 14 and the game's own mode machine runs it: the visit's `ending`
(gp_ending) answers APP_SOLO_RUN, app_solo.c's state OWN lets the frame go to the mode machine (fn_1_A96FC: the mode
heap, fze.winning.rel read from the disc and linked by app_module.c as module 15, its _prolog) and asks `ending` again
with the request its exit leaves. The ceremony: the cup's run on the last course with the machine, a board per race
(course, rank, time, best lap, top speed, points), the cup's total, then by place:
- not first (fn_15_DD8, fn_15_B90): "Thanks for playing!", A, a second scene, the reward messages (fn_1_3FDA8 ->
  fn_1_2D524: "You acquired N Tickets." adds them to the save's total G+0x48F8 by fn_1_F8D38; "New parts have just
  arrived!" gives the part, fn_1_F83F0), each closed by A, then the autosave its _prolog asked (fn_1_C2454, polled by
  fn_1_C24A4 and the card task), then mode S+0x190 = R+7, the title's: the demo again, our menu on the GRAND PRIX page;
- first: the ceremony fades out at once (no reward message, no poll of its autosave) and asks for mode 16, the
  interview, which shows the winner's reward messages and saves (Landing 3 below; this landing had a stand-in there).
What the generator needed (port/native/portable/README.md "More of the game's modules"): winning in the default tree;
CRI's AHX decoder its _prolog attaches to its second stream (fn_80051E64); 5 arity rows (four dead registers, read off
the asm; fn_1_2D524 gets the reward block, fn_1_106EB0 gets fn_1_86254(0)); retail places for the ceremony's three
.rodata constants and for the strings the pilot model loads (rob.c fn_1_96230, car.c fn_1_956EC) hand to the archive
(as host objects they broke the memory rule: a host address stored in game memory). No closed-table task: mode 14 runs
the game's own frame, not the race step. Two units of the tree before changed text: rob.c fn_1_96230 (its pools
placed) and fn_80055304 (a call the decomp names fn_80054608, not retail's, kept unresolved under its own name); both
stopped the sim before when reached, so no race ran them.

Checked (Linux headless, APP_INST_STRICT=1, menu script + A taps, throwaway data; no sim_missing, no fault):
- a won Ruby / Novice cup, `win,laps=1`: five races (courses 1, 16, 26, 8, 5), place 1, the ceremony 318 fields, mode
  16 asked, the stand-in's autosave written ("the game saved to the card"), the title, our page. Before the ceremony
  the reward block held 15 tickets (.rodata 0xDBE4[0][0][0]) and part 0x12; the save after: cup 1 cleared for Novice
  (byte [0x84420]+3 = 01), the pilot's five race bits (1F), tickets 0 (the interview's). A second start on the same
  data loads those fields;
- a cup not first, `drive,laps=1,race=5`: place 16, the ceremony, "You acquired 6 Tickets." (0xDBE4[0][0][4] = 6) and
  the part, its autosave ("6 tickets"), mode 10, our page; a second start reads 6 tickets (menu_progress: "the record
  read: 6 tickets") and part 6 owned.
- Windows (wincheck, lockstep, hidden): the cup's run with the boards and the machine, "Thanks for playing!", both
  reward messages (sheets in ~/projects/mode-notes/wincheck/ceremony-w1..w3).
Not checked: sound (muted runs), a Master / Expert / AX cup, the machine and class unlocks' messages, the ceremony's
replay path (flag 0x20000000, sub-mode 183), high refresh on the ceremony.

### Landing 3: the winner's interview, the Master ending's stand-in, the rewards (native/grandprix, 2026-11-17)

**The interview** (mode 16, fze.interview.rel, module 17) runs as the ceremony does (gp_ending: APP_SOLO_RUN), in the
default tree: the F-ZERO TV intro (the globe), the studio with the pilot and the host, "Select a Question" (three
questions; A picks one; fn_1_FA5A8 marks it heard in the save), the pilot's answer, "Thanks for playing!", the reward
messages (fn_17_9F8 -> fn_1_3FDA8: "You acquired N Tickets.", "New parts have just arrived!", the Diamond cup's and the
Master class's banners when fn_1_FA088 / fn_1_FA004 say they are new), the autosave its _prolog asks (fn_1_C2454,
polled), and its exit fn_17_6C8: the title's (our page), or for the Master class the pilot's ending movie (mode 8).
**The ending movie is not in the program** (it comes with Story's movie player): ONE marked stand-in in gp_ending
("THE ENDING MOVIE'S STAND-IN") writes the state the movie leaves when it plays to its end with no button pressed
(.bss 0x970 = 0, byte .bss 0x974 = 0, .bss 0x58+0x1C = 0 (no skip), .bss 0x8F578 = 0 (fn_1_157940), .bss 0x964 = 8 (the
mode machine's "previous mode" after the movie's exit), mode 16 asked: the movie's end asks its previous mode); the
mode machine then starts the interview again, the game's own: fn_17_C9C sees .bss 0x964 == 8, sets flag 0x200000, shows
the reward messages (a Master interview's first pass skips them, fn_17_9F8's class-3 branch), autosaves, asks the title.
What differs from the console: the movie (skipped); nothing else seen (pictures on Windows below); sound not heard.

**The generator** (all in the default tree, hashed before/after): simset MODULE_NUMBER IV = 17, MODULE_CLOSURES gains
IV, portable.MODULES gains it; the module's 5 rows moved from site-overrides-modules.tsv to site-overrides.tsv; the
module's own rows: 1 arity (camera_update_state(state) in fn_17_2B4) + arity-known.tsv's fn_17_4FE0 row from
native/original, 3 static locals placed at their retail .rodata (fn_17_613C 0x224, fn_17_9314 0x30C / 0x310), the host
pool fzgx_pool_table31 renamed to its retail place fzgx_pool_rodata_0x298 (fn_17_849C; a global-places row would leak
into main.rel's and option's units of the same name); atof is a C library function (MSL fn_80083E84: HOST_LIBC in
simset.py, names.py, sim/mklink.py; rep_memcard fn_1_15530C's 2 rows); CRI's AHX hook calls typed with a pointer first
argument (fn_800433F4, fn_80050180, fn_80053EB0, fn_80053F38: 16 rows; they faulted at the voice streams). The module
rows: sim_mem.h's section table grows from 16 to 31 rows after the arena map (rows 0-15 and the map do not move; row 16
is the map's and stays unused: SIM_MODULE_ROW_FREE), sim_step.c and app_module.c test SIM_MODULES. Existing units whose
text changed against 001db569: the four CRI functions above (reached only with an AHX decoder attached, never in a
race) and five rep_memcard units (fn_1_FA638's prototype now matches its definition, unsigned char); sim_fntab.c only
gains rows. One more row for Garage builds: sel_static_disp fn_1_135D7C declared fn_1_14FEAC as returning u32, so a
custom machine's name went to fn_1_4CF3C's %s as a guest address and the course intro faulted in vsnprintf (char *).

**Every reward a cup gives** (stcoli.c fn_1_2CBAC at race_result of the last race, R+0xA7 >= 4; its "cup" variable is
the class, fn_1_3FC9C; the cup is R+0xA6 - 1; G = the game data .bss 0x7F0C0, rec = the options record G+0x4B5C):

| reward | written by | save field | announced |
|---|---|---|---|
| cup cleared (place 1) | fn_1_FA154(class, cup) | rec+3+class, bit cup | (none; the page's locks) |
| Diamond cup opened | fn_1_FA038 when fn_1_4017C (rec+2 bit 0 already, or each of Ruby, Sapphire, Emerald cleared at Standard, Expert or Master) | rec+2 bits 0 (open, fn_1_FA070) and 1 (new) | interview banner (fn_1_FA088, cleared by FA0A0) |
| Master class opened | fn_1_F9FB4, class 2 (Expert) and fn_1_40224 (Expert Ruby, Sapphire, Emerald cleared) | rec+1 bits 0 (open, fn_1_F9FEC) and 1 (new) | interview banner (fn_1_FA004, cleared by FA01C) |
| the pilot cleared Master | fn_1_FA67C(R+0x156), class 3 | rec+0x5C+pilot = 1 | (none) |
| AX courses | the AX cup at any class: E6 entry 0 when fn_1_F8A38(0) clear; all four Master cups: courses 1-5 not yet owned (fn_1_2CBAC_unlock), EB = 1 | G+0x4904 bits (fn_1_F8A58) | reward message |
| tickets | 5138+0 = .rodata 0xDBE4[class][cup][place 1, 2, 3, <10, <20, else] (Novice Ruby 15/10/9/7/6/5 .. Master 55/43/40/32/28/8) | G+0x48F8 (fn_1_F8D38, at most 99999) | "You acquired N Tickets." |
| item / part | .rodata 0xDCDC[class][cup][2] (place 1 checks both, others one; 0xFFFE draws from 0xDD2C via fn_1_F8334; none: fn_1_2CBAC_bonus picks a part by level from 0xDD34) | machine: owned + new G+0x48 (fn_1_F7F48); part: G+0x20/0x28, new G+0x50 (fn_1_F83F0) | "New parts have just arrived!" / a machine message |
| staff ghost, class/mode | E3 (fn_1_F2008), EB (fn_1_F8C00, G+0x4910 bit 2*EB: meaning unverified) | as named | reward message |
| the pilot's race bits | fn_1_F9F2C per race won | G+0x4990.. (bits per pilot, class, cup) | (none) |

The AX cup's own lock in Grand Prix is G+0x4900's course bits (fn_1_FA0BC(1)), bought in the shop (fn_1_F946C), not a
cup's reward. menu_progress.c reads fn_1_F9FEC (Master), fn_1_FA070 (Diamond), fn_1_FA0BC(1) (AX) and fn_1_F8D10
(tickets): the fields the game writes. Spare machines by class: .rodata 0xDCD4 = 5 / 4 / 3 / 1.

Test words added: `cleared=C:CUPS[/C:CUPS]` (fn_1_FA154 at the set-up on the test's save, so one more win meets an
unlock's condition) and `over` (with `out=N`: every try of race N, so the spare machines run out). Both tests only.

Checked (Linux headless, APP_INST_STRICT=1, throwaway data, no sim_missing, no fault):
- won Ruby / Novice (`win,laps=1`): the interview from its first frame (steps 0-3, the question menu, A, the answer
  int_com2_1 / pico_1, steps 8-16 the reward messages: tickets, then the part), "the game saved to the card: 15
  tickets", mode 10, our page. Game data diff load -> after the interview: 0x25 part 0x12 owned, 0x55 its new bit,
  0x60-0x63 the save's scramble key (fn_1_F85A0, each save), 0x48FB tickets 15, 0x4994-0x4995 pilot 5's race bits,
  0x4B5F Ruby cleared for Novice, 0x4B71 question 1 heard; nothing else. A restart reads 15 tickets; with "Follow the
  game's progression" the page shows Diamond, AX and Master locked (right for that save);
- Master unlock (`cleared=2:23`, won Expert Ruby): the interview's both banners set (Diamond and Master new), saved:
  rec+1 = 01 (Master), rec+2 = 01 (Diamond), Expert cups 06 -> 07, 30 tickets, three parts; a restart with progression
  followed: "Diamond cup open, AX cup locked, Master class open";
- GAME OVER at Master (`out=1,over`): 1 spare, retire (0x2B) -> 0 spares, race 1 again, retire, phase 0x2D, the title,
  our page; nothing saved;
- won Master Ruby: the interview (no reward message: the Master branch), mode 8 asked, the stand-in, the interview again
  (flag 0x200000), 40 tickets and part 0x18 saved, mode 10, our page; rec+3+3 = 01, rec+0x5C+5 = 01 (pilot 5 cleared
  Master);
- a Garage build (custom 3 12 20, pilot 5, 2 emblems) in Grand Prix: seat 0 machine 50, parts 3 37 70, setting 60, in
  races 1, 2 and 3;
- Windows (wincheck solo-gp-iv2, lockstep, hidden, `win,laps=1,race=5`): the TV intro, the studio, "Select a Question"
  with its three questions, Pico's answer, "You acquired 15 Tickets.", "New parts have just arrived! Rapid Barrel", our
  page; PASS.
Not checked: sound (muted runs); an AX cup or all four Master cups (the AX courses' path); a machine as a cup's item;
the movie itself.
**The in-place load's stage heap (closed by Landing 4: each race its own instance).** Until Landing 4 only the Ruby cup
ran its five races: Sapphire (courses 14, 7, 11, then 13), Emerald (15, 10, then the third), Diamond (24, then the
second) and AX (31, 32, then the third) each faulted at a later course's load in place (phase 0x26): mdlload
fn_1_D3768's model allocation failed in the stage heap (heap 2, 6488064 bytes), so fn_1_1304C unpacked to guest 0x20.
Seen in the stage heap at each course intro of one instance (Ruby, the test word `inplace`): race 1 free 4579072 in 1
block; race 2 4587776; race 3 4368704 in 2 blocks; race 4 4179296 in 2 blocks (largest 4107328); race 5 4036608: from
race 2 on each load in place keeps one 175456-byte buffer (its pointer at main.rel .bss 0x2C09C) and a growing cell.
Whether the console keeps them too was never settled; the hunt stopped when the owner decided the races start in fresh
instances. Ruled out then: the test's CPU record, the missing wgoose files, a Garage build.

### Landing 4: each race its own instance (native/grandprix, 2026-11-17)

The owner's direction (2026-11-17): a Grand Prix race starts as every race from the menu does, in a fresh race
instance prepared behind the current screen and cut to; the cup's state is carried from one race's instance into the
next as data. So no course is ever loaded in place, and the stage heap of every race is a boot's own.

**The flow** (`app_solo.c` "Each race its own instance", `app_direct.c` `app_direct_solo_behind`, `app_races.c`):
- START on the GRAND PRIX page asks a background race (`app_solo_ask_behind`; none possible, APP_SEAMLESS=0 or no
  memory: the demo hands back and the cup runs in one instance, the way before). Its title request is the visit's:
  a plain game (no core), the player's save loaded by the game's card task, sel's set-up, MD_GAME asked. MD_GAME's
  start (fn_1_36330: the heaps, the 30 machines) runs behind the demo too, and the race waits at the phase machine's
  site (an app-sites row in fn_1_36B10, between a phase's exit and the next one's init: `app_phase_site`,
  `app_races_hold_first`), before its course intro's init, having drawn nothing. A plain cut (no warm-up: nothing was
  drawn), `race_shown`: the race is alone (app_alone.h). Its first frame shown is the course intro's first.
- At each race's results, once the results' own save is written (the results screen's state 10, its menu), the race
  asks for the cup's next (`app_solo_next`): a fresh boot again, the save loaded from the card by the game's own task
  (so the card's driver in that instance is as every later save needs it: an instance whose save was laid by hand
  never saved again), sel's set-up with three things from the race before read out of its memory (below), MD_GAME's
  start, the wait at the site. The player sees the results and standings meanwhile.
- "next race" then runs the game's own flow in the old instance: fn_1_30D84's 60 frames, the results' exit
  (fn_1_3C880: the standings counted, the course freed, the race of the cup counted on), and the phase machine comes
  to the course intro's init: the site. There, in that frame, the cut: `gp_carry(1)` copies the cup's state out of the
  old instance, the new one is the shown race, `gp_carry(0)` lays it in, and the init the old instance was about to
  run runs in the new one. No frame is added or lost against the game's own flow. The old instance never runs again
  and is freed as every cut's old race. (The next one not ready at that frame, test word `late`: the old one stands,
  its mode machine held, and the cut comes at a frame's end.)
- After race 5, "finish" asks for mode 14 in the last race's instance, and the ceremony and the interview run there
  as before (chosen over a fresh instance for them: fn_1_2DE00 and fn_1_2CBAC build the standings' copy and the
  reward block from the race block in that same instance at the last results' exit, and winning.rel / interview.rel
  read only those, the race block, M+8 and the game data; a fresh instance would need three more blocks carried and
  gains nothing, its heaps are a one-race instance's either way).
- The console's clock runs on across every cut (the new instance takes the shown one's at its title request and
  again at the cut, `app_time_set`), as on one console.

**The cup's state** (`app_grandprix.c` `gp_carry`, `gp_set_up`), read off the game's code (game.c fn_1_36330,
fn_1_3522C, fn_1_3181C, fn_1_3C880, fn_1_30D84, fn_1_359B8, fn_1_30054, fn_1_36B10; stcoli.c fn_1_2E268, fn_1_2E928,
fn_1_2CBAC, fn_1_2DE00; car.c fn_1_85934; winning.c, interview.c):

| what | where (main.rel) | written by | laid |
|---|---|---|---|
| the race of the cup | R+0xA7 (R = .bss 0x3C30) | fn_1_36330: 0; fn_1_3C880 counts on | at the cut |
| the spare machines | R+0x13F6 | fn_1_36330 by class; retry, settings, the 5-KO bonus (fn_1_32A40) | at the cut |
| the standings' order, the grid's order | R+0x1394[30], R+0xE[30] | fn_1_3F2A0; fn_1_85934 (race 2 on: by the place in the race before) | at the cut |
| each seat's cup record | R+0xD4 + seat * 0xA0, bytes 4..0x9F: points +4, KOs +6, rank +8, per race points +9, place +0xE, KOs +0x13, top speed +0x18, time +0x24, best lap +0x38, score +0x4C; parts +0x7C, machine +0x80, setting +0x81, pilot +0x82, the rank before +0x83, pilot-point bonuses +0x84 | fn_1_3181C, fn_1_2E928 (each finish), fn_1_3C880, fn_1_2E268 (sums at each race start) | at the cut (+0, the car's address, is the instance's own) |
| the game data | .bss 0x7F0C0, 0x5360 | fn_1_F9F2C (each race's bit), each save's key | at the cut |
| the save's card image | .bss 0x718E0, 0x59E8 | each results' save (fn_1_1310FC); the ports' records the setting screen reads | at the cut |
| the executable's generator | 0x801A63C0 | each race's seed is drawn from it at the setting screen's exit (fn_1_30054) | at the cut |
| the executable's frame count | 0x801A66A0 | the main loop; read by the race (stcoli.c fn_1_29A0C, phys.c fn_1_E3C38) | at the cut |
| the effects' and the cars' generators | .data 0x1D628, .data 0x277F0 | run on from race to race (effect.c, effect_car.c, enemy_ctrl.c fn_1_C8294; car.c fn_1_92554) | at the cut |
| the lineup (30 machines by seat) | .bss 0x26B5C | fn_1_34E08 -> fn_1_34AC0, drawn once a cup | at the set-up: the generator's word of the cup's first set-up is put back before fn_1_34E08, which draws and preloads the same 30 (checked against the race before's) |
| the setting sliders | M+0x9F..0xA2 (M = .bss 0x8B3A0) | the setting screen | at the set-up, before the ports' entries (fn_1_3EC88) |
| the humans' colour bits | .bss 0x523C[0..3] | fn_1_3EC88; the setting screen's exit (fn_1_38CF4) | at the set-up, after fn_1_3EC88 |
| the phase machine's last phase | .data 0x5B86 (s16) | fn_1_36B10 at each phase change (the site's `from`) | at the cut (the setting screen's exit, fn_1_38CF4, starts the race without the course view when it came from a retire, >= 0x28) |
| the cars' objects | the game heap's cells from the cars' block (.bss 0x6D838: 30 x 0x620) through the car states' (.bss 0x6D83C: 30 x 0x440): each car's parts, the burners' pool (.bss 0x6EA04), the blocks between | MD_GAME's start, once (car.c fn_1_82724); every race of the cup goes on with them in place, and a race start makes only part of them again | at the cut, byte for byte past each cell's header, only over the same cells (addresses and sizes) |

Not carried: the rest of R (the set-up's, the same every race; addresses and the game's hooks, this instance's own;
what every race start makes again: fn_1_359B8), the standings' copy .bss 0x525C and the reward block .bss 0x5138
(made in the last race's instance from R), the CPUs' level and generator (made again per race: fn_1_C3A0C, fn_1_C40A0
from the clock), the replay recorder (restarted by fn_1_30D84 and by a fresh fn_1_36330 alike).

**Why the cars' objects** (2026-11-17 evening; the rule: the results must be the in-place flow's, which is a real
console's, leftover state included). With only the table's other rows, race 2 on differed from the in-place flow
(test word `inplace`): in the first frame of the course view the cars' effect update (effect.c fn_1_58694 ->
fn_1_5944C -> effect_car.c fn_1_68284) drew once from the effects' generator in place and not at all fresh, and the
CPUs (enemy_ctrl.c fn_1_C8294) draw from the same generator. fn_1_68284 reads the car state's model slot +0x3BA (car.c:
fn_1_8DBB0 measures each slot once at MD_GAME's start, fn_1_8DD54 picks one a frame by distance, fn_1_8E084 steps it,
5 none): race 1 left 5 in all 30, a fresh start 3; carried alone, the fresh instance still set it to 0 / 1 in the
setting screen's first frame (that frame ran 609 more calls through fn_1_56724, the callback shadowmap.c hands its
pass, than in place: the cars' leftover flags and positions decide), so the player's car drew (`level >= 2 &&
fn_1_584AC() % 2`) in place only. Memory images at
the cut (the old instance, the new one, the `inplace` run: 24 MiB each, APP_GP_MEM) showed the game heap's 791 cells at
the same addresses and sizes in both instances, 287 of them with different bytes (83620): the 30 cars, their parts, the
burners' pool, the car states, and 4 kinds of small model blocks after them; no address word among the differing ones.
The cars' range (215 cells, 492128 bytes; 49-91 KB of them change at a cut) gives equal standings, game data and save
over the five races (proof below); the whole heap was tried first and gave the same. The rest of the images' difference
(the stage heap's freed course, the arena's other heaps, .data / .bss words the next race writes before it reads) is
not carried: nothing of it changed a result.

**Settings after a retire** (each its own instance too). On the retire's screen (phase 0x2B) Settings (fn_1_33A20 case
0x20: .bss 0x25CD0+0x1A0, the task fn_1_30824: a spare machine taken, music 0x2D, the stage freed) leads in place to the
setting screen (0x26), whose exit loads the course again in place (fn_1_38CF4 -> fn_1_30054 -> fn_1_7ACDC); with the
5-KO bonus spare machines that could repeat without end. Now the Settings choice asks the same race again in an instance
of its own (`gp_racing`, `app_solo_next`), whose MD_GAME start runs behind the retire's fade; `gp_behind` (app_solo.h
`behind`) lets it run its own first path there, drawn and heard by nobody: the course intro's init with the race of the
cup laid from the shown race (fn_1_382C4: the course, the effects' and cars' resets, the resource groups, music 0x2D:
the same music fn_1_30824 starts in place), its update as an A press leaves it (.bss 0x26C28 = 2: the loads, the
30-frame fade, 0x26 asked; no confirm sound), its exit; it waits before the setting screen's init. The old instance's
phase change 0x2B -> 0x26 is the cut (gp_next_phase), the carry is laid (the spare machine already taken, the race
not counted on, the phase machine's last phase 0x2B so the setting screen's exit starts the race without the course
view, as in place), and the new instance shows the setting screen; its exit loads the course as every race's.

**Proof** (2026-11-17 evening, Linux headless, the landed code with the probes stripped unless marked; APP_INST_STRICT=1,
the menu script + A taps, throwaway data and user folders, APP_TEST_RACES_WHOLE=1 + APP_TEST_CLOCK_FIELDS=1 so two runs
are frame-for-frame alike; `ref` = the same run with the test word `inplace` (every race of the cup in race 1's instance,
the game's own way, a console's), `new` = each race its own instance with NO other test word; "sums" = the standings
log's sum of the 30 cup records and the standings' order after each race and at the cup's end; game data = APP_GP_LOG=dump
of the game data after the last save; .gci = the card file, which differs only in bytes 0x28-0x2B, the directory entry's
time, the PC's clock at the write (app_card.c now_seconds), as two in-place runs at different hours do;
runs in ~/projects/gp-inst/runs):

| cup, class, test | instances | standings sums new = ref | game data and .gci | stage heap |
|---|---|---|---|---|
| Ruby, Novice, `drive,laps=1` (probed build) | 4 hand-overs, ceremony | 5 of 5 (CA38561D .. 739C5744) | equal after the ceremony (place 14, 6 tickets) | each race's intro free 4.5 MB in 1 block, GO equal to ref |
| Ruby, Novice, `win,laps=1` | 4, ceremony, interview | 5 of 5 (D5ED2873 .. 99FC8D04) | equal after the interview (15 tickets, the part) | flat |
| Sapphire, Novice, `win,laps=1` | 4, ceremony, interview | 5 of 5 (A9AC3006 .. 17106732) | equal after the interview | flat |
| Emerald, Novice, `win,laps=1` | 4 (race 5 past the 3-minute cap) | 4 of 4 (F1EA9141 .. 3D761987) | not reached; `race=5` run: ceremony, interview, 17 tickets saved | flat |
| Diamond, Novice, `win,laps=1` | 4, ceremony, interview | 5 of 5 (D401F67B .. 88E28113) | equal after the interview | flat |
| AX, Novice, `win,laps=1` | 4, ceremony (interview past the cap) | 5 of 5 (AC7D946A .. DFA60E44) | equal before the ceremony; .gci equal; `race=5` run: ceremony, interview, 20 tickets saved | flat |
| Ruby, retire in race 1 then Settings, `drive,laps=1,out=1` (Down + A on the retire's screen) | Settings + 4, ceremony | 5 of 5 (BAAA8FEE .. E518CAF5) | equal after the ceremony | GO of each race equal to ref |

Also (new only): GAME OVER (Master, `drive,out=1,over`: 1 spare, retire, Retry, 0 spares, retire, phase 0x2D, the
title; nothing saved); the Master unlock (Expert Ruby won, `win,laps=1,cleared=2:23`: 4 hand-overs, the interview, the
save's options record: Master opened 01, Diamond 01, Expert cups 07); a Garage build's cup (custom 3 12 20, `win,laps=1`:
machine 50, parts 3 37 70, setting 60 in all five races, place 1, the ceremony, the interview's save of 15 tickets;
its exit past the cap); Time Attack after the hand merge (course 1, APP_TA_AI_DRIVES=1: three laps, the record 1'22"718
saved, the results to state 10); Windows (wincheck gp-land-w1, lockstep, hidden, muted, Ruby `drive,laps=1`: PASS,
4848 of 4848 frames drawn, the cut at copy 4369 between the results menu's fade and the next course intro, then the
machine settings: sheet in ~/projects/mode-notes/wincheck/gp-land-w1). The exactness gate: land.sh's.
Not proven: Emerald's fifth race against in place and AX's / the Garage build's interview exit inside one run (the
3-minute cap at a loaded PC; their `race=5` runs and the other cups cover those screens); sound (muted runs); the
Settings instance on Windows; a retire's Settings at a later race of the cup (race 1's checked); in-place reference
runs past the in-place stage heap's limits (all five cups' in-place runs reached their last race here).

## The original game (`app_original.c`, native/origgame, 2026-11-18)

The main page's CLASSIC (until 2026-11-19 the row F-ZERO GX; before 2026-11-18 Solo > F-ZERO GX) starts F-Zero GX as it shipped: its logos, the memory card check, the title, SELECT MODE and every
mode from there (Grand Prix, VS. Battle, Time Attack, Practice, Story, Replay, Customize, Options, Pilot Profiles), all
the game's own code, generated as every other part. Owner 2026-11-15: "a small option somewhere to launch the original
game ... with none of our changes except for high refresh"; 2026-11-18: the Solo modes hidden, "a switch to play the
actual game somewhere on the main menu".

**A start of its own (restart, not in-process).** The row ends this program as the window's close does and starts it
again with the player word `--original-game` (`app_original.c` `start_again`: Windows `CreateProcessW` with the
program's own words re-quoted, Linux `posix_spawn` of /proc/self/exe). That start is a player's (the window, the
player's settings and folders) with no demo race and no menu: `app_main.c` takes the boot path of a plain run, so
main.rel's own mode machine runs from the boot. Why not in this process: the way back must work from anywhere in the
game's flow (a select screen, a race, a card screen, a cutscene), and in the menu's process every title request is
the menu's switching point (app_direct.c) and the races, the instances, the seam and the demo hold host state that a
hand-back from an arbitrary game state would have to unwind. In a process of its own nothing of ours is in the way, and
leaving is the console's own reset, which the game already does cleanly (below). Least code: no hand-back, no state to
put back, nothing in app_direct.c.

**The profile.** In the original game: the image's MODE word and the session's words stay 0 (no rule site of ours
acts, app_direct.c takes no title request, no endtest), no stat pack is laid (the disc's machine data), the Mute City
ground fix is off (`app_core_no_ground_fix`), no menu fonts, no demo. What stays the player's: high refresh (the core's
run-ahead pictures need no session) and the picture settings (`app_menu_settings_start`, the menu's own start of the
settings: Aurora's switches, the window mode, texture packs, motion blur), controller mapping (real GameCube pads raw to
the game as always; other pads and the keyboard through the player's mapping) and the sound volume.

**The way back.** The game's own soft reset: hold X, B and START (main.rel reset.c fn_1_D332C), or press Escape, which
is the console's Reset button here (`OSGetResetButtonState`, only in the original game), or press B at the title
screen (Classic's one change, owner 2026-11-19: "if you press B at the title screen you return to the Piconet menu";
vanilla B does nothing there): where title.c fn_8_954 would take START (no mode change asked, the title's state byte
2 set and 0x23D clear, port 1's pad with no error), a newly pressed B holds the Reset button for two frames and lets
it go, so the reset is the game's own, as Escape's (`original: B at the title screen`).

**Classic stays vanilla** (`app_original.h` `app_original_on`, 1 for the life of Classic's process): no rule site,
no stat pack, no intro skip; anything of ours that changes the game tests the flag and stays out. The one way in is
the player's mods (owner 2026-11-20: single player lives in Classic; native/r070-mods): `app_create_boot(1)` lays the
offline set of the mods that are on, every data file of theirs (a changed course, track model, car data, ghosts among
them), while Piconet's own process keeps the guarded set; code is never laid (one log line names it). Classic reads
the Mods list at its own start; the CLASSIC row first waits up to 3 s for the list's last write (`app_mods_settle`).
With no mod on nothing is laid: the disc as it is. The game waits for its
memory card, blacks the screen and calls `OSResetSystem`; in this start that ends the program and starts Piconet again
(the same words without `--original-game`). Closing the window waits for a card write in progress (the card task
fn_1_B7C00, at most 600 frames) so a save always finishes.

**The start from a start file that names its words (native/classic-start, 2026-11-19).** The program started again
carries the words it was started with, so from the menu-dev start file (`--demo --menu ... --race-from ... --bundle ...
--lobby ...`) the original game's start had them all and `app_main.c` refused them ("--original-game is the game's own
boot: no --demo, --menu, --race-from or --config", exit 2): the menu closed and nothing came (the owner: "selecting
F-Zero GX from the menu just crashes the game"; their data\Logs\piconet.log three times, 11-18 23:28 to 11-19 11:53).
Now the menu's words are set aside in the original game (said in its log) and kept for the way back, which starts the
menu with them again; `--config` (a launcher's race) is still refused. The original game never starts a lobby link
(a package's player start would have queued it into Quick Play at once). And the program started again gets the
environment the program was started with (`keep_env`, before any setenv of ours): inherited as it stood at the end,
Aurora's AURORA_HIDDEN_WINDOW=1 (gfx_aurora.c sets it in every run, for Aurora's own hidden window) made it a hidden
run's (`app_start_hidden_env`): no box for a refusal (the owner saw nothing), and in a player's start no player's
folders and no window counted as shown. The original game logs its mode at each change (`original: the game's mode
M.S`) and `original: the title screen takes START` once the title takes START (title.c fn_8_954's test: the title
module's state byte 2). The start check runs the start file a second time and chooses F-ZERO GX: the original game
must reach its title and end at its frame limit (tools/start-check.sh; `APP_ORIGINAL_SPAWN=N` lets a hidden run start
N programs along the chain, each given N - 1).

**Saves.** The game's memory card is the player's: slot A's f_zero.dat is the progression record menu_progress keeps
(`progression/8P-GFZE-f_zero.dat.gci` in the player's Piconet data folder; `--data DIR` in tests; checked: Options >
Memory Card > Manage Game Data > Save Game Data wrote it, "progress: the game saved to the card"). The original game's
first frame after OSInitAlloc (the heap context word lbl_801A6730 is -1 from then on) starts the record as the
menu's start does, so the title loads the player's save ("The Game Data has been loaded") and every save the game
makes is the record. A first start makes the game's new save in memory (no "create a save file?" question). The game's other card files are kept beside it
(app_card.c, native/origcard 2026-11-18): Customize's garage data (`fzc`, 18 blocks: `8P-GFZE-fzc.dat.gci`) and the
emblem editor's emblems (`fze`), as the replays (`fzr`) already were; main.rel's kinds table (.rodata 0x4AE0) has no
other. Checked: Customize > GARAGE asked to create its data, YES: "Garage Data was saved to the Memory Card in Slot A",
the .gci written; the next start's GARAGE opened straight on the saved data (no question).
The game's own save after a race's results is the player's here (`app_card_save_held` answers 0 in the original game;
native/origgp 2026-11-19): held as for a menu race, the Grand Prix stood at the end of race 1's results for ever.
Checked: Grand Prix, Mute City race 1 driven by the game's CPU driver (a test hook), FINISH, RESULTS, TOTAL RANKING
(100 points), "progress: the game saved to the card", the machine settings, race 2 (Casino Palace) started and run.

**What the generator needed.** The modules the menus reach, taken in like Options and the Grand Prix's (simset.py
`MODULE_NUMBER`, `MODULE_CLOSURES`): fze.title.rel (8), sel.rel (10), story (7), car_colchg (9), replay (13),
customize (3), pilotpoint (14), profile (16). Their rows: site-overrides-modules.tsv (signatures, arity, by-value
structs, CodeWarrior varargs as vsnprintf, prototype-scope structs, names made unique), arity-known.tsv (13 harmless
flags, each read off the asm), unlocated-known.tsv, and global-places.tsv for every harness pool a step object kept
as host data (hostdata.py): each read off the module's asm at its retail place (title, sel, story, customize,
pilotpoint, profile). `sim_mem.h` SIM_MODULES 30 (a function table row for every module id). New native functions:
`OSSetProgressiveMode`, fn_8003D4C0 (the Gekko's ECID, which a PC has none of: 0), `DVDCancelAsync` (reads end in
their call: nothing to cancel), `__shl2i` (ppc_rt.c, faithful to the asm).

**The movies** (native/origmovies, 2026-11-19). The Story's scenes, the opening movie (B on SELECT MODE, then the
logos) and the endings are CRI Sofdec files (`movie/*.sfd`: MPEG-1 video, ADX audio), played by fze.movie.rel (5, the
movie's mode) and fze.movie_module.rel (12, the player), now generated as the other modules (simset.py `ORIGINAL`,
`MODULE_NUMBER`). What they needed:
- CRI's middleware of main.dol, ADXT_Finish .. RNARES_Create's file (0x800410A4-0x8005C120), taken in whole
  (simset.py `MODULE_TAKE_DOL`): the player's audio and streams reach functions the sound never called (stubs before).
  Its arity fixes read off the asm: fn_8004ED3C/fn_8004ED18 pass a second word (site rows: fn_8005A668 stores r4 at
  +0xA0; fn_12_208C4 calls with `li r4,1`), and ADXT_InsertHdrSfa's flag is harmless (arity-known.tsv).
- The player's inline-asm units: the IDCT (fn_12_4F3C) and the motion kernels (fn_12_D55C, fn_12_DC78) are
  `sim/sim_movie.c`'s translations of their asm; those two and the YUYV converters (3C4A8, 3C8CC, never called on the
  GX path) are in land-tree-failed.tsv. Site rows for the guest-word calls, the skip count, three locals the decomp
  makes too small, the Y8/C44 converter, and MWSFSVM_Error's CodeWarrior varargs (vsnprintf, as the font's).
- SDK words: `VIGetNextField` (1: whole frames), `DVDCancel` and `DVDGetTransferredSize` (app_dvd.c: reads end in their
  call), `AISetStreamVolLeft/Right` (no disc streaming here).
- tools/winabi.py: a game function the link wraps with no row of its own (fn_80082928, sscanf, `--wrap`) takes its
  `__wrap_` row, so a call to it uses Windows' convention as the variadic wrapper does. Before, the subtitle scan
  (fn_5_3E74) read its arguments from the wrong registers and looped for ever.
- CRI's main server "now" (app_sound.c `app_cri_resume`): svm's executor for server 6 (fn_8004E9D8, called at a
  movie's start and stop) sets +0xC and resumes the main server until it clears it; on the console that thread runs at
  once, one pass. Natively the pass runs in the resume. Before, the resume ran nothing: 200 000 000 resumes (a
  second's stall at the movie's start), then svm's error, which at the movie's end reached a closed handle and the
  program stopped.
- The picture (Aurora d8c951f, aurora/live): the movie quad is drawn in the 2D ortho (near 0, far 1000) at z 0.0001,
  clip z -1.0000001, a hair in front of the near plane; the host clipped all of it (black). An orthographic
  projection's depth row is scaled by 1 - 1e-7, as Dolphin's clip depth; perspective draws are untouched (picture sums
  equal to 186cc5a's on courses 8, 11, 14 and the menu outside its own run-to-run frames; scaling every draw changed
  938 of 991 race frames). The YUV conversion is the game's own TEV (4 stages, I8 Y and IA8 UV).
Checked (hidden runs, `--original-game`): Story chapter 1's movie plays from its start (frame ~1536) to its end
(~5740, 70 s at 59.94: its audio is 69.9 s) and the chapter screen comes back; the opening movie plays after the logos;
pictures at copies 1700-4500 show the scenes. Sound: the run's device feed (APP_SOUND_DEVICE_WAV) matched against the
movie's own ADX track decoded from story00.sfd: 50 ms loudness correlates 0.6-0.97 piece by piece, the lag constant
(26.0-26.2 s over 50 s, paced at 59.94 with high refresh on): the movie's audio, at its speed. High refresh: the
game runs 59.9 frames a second through the movie, 60 pictures a second (no pictures between outside races), no stall.
After story01A, chapter 1's race: two faults, both site rows. (1) A write fault in the race set-up (fn_7_FB4):
fn_1_D35D4's `u8 local[0x58]` takes fn_1_45730's LoadResult, 0x5C bytes when the file is already in the load table
(story.rel preloads the course's), and the 4 bytes past it were D35D4's saved rbx, the caller's store address
(retail's frame has 0x60 bytes there); fn_1_D3768 (0x58) and fn_1_12A9BC (0x50) had the same short buffer, every
other caller already 0x5C or more. (2) At the end of the course view, the memory rule: the game's step slot +0xAC
is called with r3 = the game state (fn_1_395CC, as for +0xB0 and +0xC0 in fn_1_39C60/30824/3129C), the decomp's
GameStepFn takes nothing, and story's fn_7_21C8 reads its argument.

**Every mode to its end** (native/origmodes, 2026-11-19; tests: `APP_ORIG_CPU=1` the game's CPU driver on seat 0,
`APP_ORIG_SEED=story,master,diamond` the game's own setters at the first SELECT MODE, `FZGX_PAD2..4`; headless Linux
runs, ~400 frames a second). Faults, each a row:
- The game's variadic text functions (font.c fn_1_4AE0C, fn_1_4AF64, fn_1_4D784, sel's fn_10_1BFC4, MWSFSVM_Error,
  SVM_CallErr, fn_800565FC) format through `app_game_vsnprintf` (app_libc.c, sprintf's wrapper loop shared): a %s
  given as a guest word is read as the console's fn_8008077C reads it. story.rel passes names that way (fn_7_33F0's
  `(u32)` name, fn_7_3AB0's `u32 msg[4][3]`): the chapter screen stopped in the host's strlen.
- The movie object's table (movie_module lbl_12_data_D38) is called with r3 = the object at +0x1C (the stop,
  fn_5_3BF8) and +0x28 (mwSfdPause, fn_5_3F94 / fn_5_3FF0), typed `u32` in the decomp: typed `void *` so the guest
  word becomes the host pointer. The Master class's ending movie stopped at its end (fn_12_3A36C read 0x8077F698).
- fn_1_4E92C's second packet copy reads the first (retail 0x60(r1)); the decomp names that place
  `&loc_8.words[0x15] + 4`, natively stack bytes past loc_8: the mask texture was garbage and fn_1_4E220 faulted
  (Story chapter 2's course view, the end of the Master ending movie). Row: `loc_8 = loc_60`.
- The emblem editor's LOAD and SAVE commands (COMMAND row 6, toolkit states 15 and 16; native/classic-fault,
  2026-11-19, the owner's Classic at 17:41): their dimmed backdrop (customize.rel fn_3_BF1C) calls GXSetTevColor
  (fn_800371F8) with its colour by value, and the definition takes the copy's guest address (`u32 fzgx_color`, the
  colour-by-reference row of site-overrides.tsv). The call passed the colour's bytes 00 00 00 A0, read as the address
  0xA0000000: a read fault on the frame after A. The generator's by-value rule now covers a definition that takes a
  32-bit integer (memrule.py `width_edits`: a copy on the sim's stack, its guest address); the tree changed in that call
  only (three unused prototypes of fn_800744F8 too). Checked: Windows hidden, a throwaway save, CUSTOMIZE > EMBLEM
  EDITOR > LOAD by pad script: menu-dev ad4ce940 faulted at pc fn_800371F8 on the frame after A (as the owner's); with
  the fix LOAD read the card ("There is no Emblem Data"), B, then SAVE showed the card's file list over the dimmed editor.
- The reverse (native/byvalue-colours, 2026-11-19): ten definitions take a colour (or a 12-byte struct) by value and
  callers pass its address, as MWCC passes every aggregate; natively the colour was the low bytes of that address.
  Site rows give each definition `u32 fzgx_<name>` and a copy at the entry (site-overrides.tsv: fn_800081C8,
  fn_1_4D2AC, fn_1_535A0, fn_1_A9A28, fn_1_A9FFC, fn_1_AA188, fn_1_105CC8; site-overrides-modules.tsv: fn_3_177AC,
  fn_3_1B130, fn_10_1BFC4); the by-value callers pass a copy's address (memrule `width_edits`, now also around a
  compound literal). Seen: the memory card's message box (olive, now navy and silver), the emblem editor's canvas
  (solid green, now the transparent checker) and its Fill. Open: declarations that read a 4-byte struct result as a
  u32 or the reverse (fn_3_149AC, fn_1_539CC, fn_80007F70, fn_800081C8 in memcard/name_entry/customize): the bytes
  come back in host order.

## The finish and the results as the recomp's (native/finish, 2026-11-15)

Online races finished without the player's place, the announcer never called it, the results said PRACTICE and the
game's own 2D screens (the results, the game's controller options, the memory card messages) lacked their boxes.
- **The finish** (`sim/rule-sites-follow.tsv`, `sim/sim_rules_follow.c`): port/image/routines/follow.py's sites. The
  local machine's port reads (+0x475: 0 for the local seat, -1 for the others), the finished bit and the finish
  countdown (FINISH_COUNT in place of .bss 0x50EC), the place from 300 (the game's start was 0 under rule 0x04000000:
  the place came only at countdown 0, and the announcer's `fn_1_A5244(place)` at `start - 5` never ran), the results
  camera and the local racer's rows and names. frame_hud.py's finwatch and hudstate are C (`sim_rule_finwatch`, after
  each network hook and the frame's last step; `sim_rule_hudstate` and `sim_rule_results_watch` after the steps:
  app_step.c).
- **The results** (`sim/rule-sites-results.tsv`, `sim/sim_rules_results.c`): sites_modehud.py's results sites. The
  mode's heading (RESULTS, or the mode's own) and title, its points page, `results_times off`, the ranking counts and
  the rows' tags. A competitive race's player page keeps the game's PRACTICE, as the recomp does.
- **The result card's name** (native/lobby-faults, 2026-11-19; `car_name`, rule-sites-follow.tsv, fn_1_14267C
  0x14285C): under NAME the card drew the pilot's name (lbl_1_data_212A8 by fn_1_12C930(pilot): PICO for Wild Goose);
  in a match race (sim_img_race_on) it draws the car's seat's player name from the window's NAMES
  (`sim_rule_player_name_at`, as the standings' rows), the pilot's when the seat has none. The names are the core's
  GameText (files_match.cpp): A-Z (lower case drawn upper), 0-9, space, '.', '-', '&' kept as ','; others left out;
  at most 16 characters (the server refuses longer names and other characters: PlayerNames.IsValid).
- **Online results say VS, not PRACTICE** (native/lobby-faults, 2026-11-19; `mode_card`, rule-sites-results.tsv,
  fn_1_1424E8 0x142614): an online race runs as the game's race type 3, so the card's label (sprite 0x9901, bmp_resgc
  image 1: a strip of 8 rows, fn_1_1424E8 picks the row from the race type: 0-4 the GP cups, 5 VS BATTLE, 6 TIME
  ATTACK, 7 PRACTICE) and the standings' heading (fn_1_1461C8 mode 7) said PRACTICE. The boot (core boot.cpp) now sets
  window MODE_HUD bit VERSUS_WORDS (8192, mode_hud.h; memmap.py MODE_VERSUS_WORDS) for any match that is not a
  practice and writes "VS RESULTS" (the game's own heading of its mode 2, the versus results) as the window heading when
  no mode names one; the card's row 7 becomes 5, VS BATTLE (the game's own art). A practice keeps PRACTICE; a mode race
  keeps its own heading (RESULTS or `results_heading`) with the VS BATTLE card. Drawing only: the bit is read by that
  one site, the heading by the standings' heading site (mode_heading); no step reads either.
- **The 2D boxes** (portable/site-overrides.tsv renames + global-places.tsv places, the mechanism native/original's
  74f19e22 started for sel_static_disp; no new generator code): not a stretch. font.c's box functions (fn_1_53B14,
  fn_1_53BD8, fn_1_53C9C, fn_1_53E40) copied their parameters from the decomp's pool tables, host objects in host byte
  order: through the memory rule 1.0f read as 0, so every box piece had scale 0 and alpha 0. The tables are retail
  .rodata 0x26F8 (dtk's label in each function's assembly): renamed `fzgx_pool_font_26F8` in those units and placed.
  sel_static_disp.c and memcard.c name their pools from bases of their own (0x92C0 and 0x9828; 0x4AE0), so
  `fzgx_pool_rodata_58` was placed at .rodata 0x58, another TU's bytes: the results' packet templates and layout tables.
  Renamed per unit to `fzgx_pool_ssd_*` (placed in global-places.tsv) or to the label form
  `fzgx_pool_lbl_1_rodata_4AE0_unk_608` that memrule's general rule places. Each was checked against the retail bytes
  (scratchpad finish/tools/poolfind.py).
- **The ranking rows**: fn_1_144F40 keeps the list's scissor in four statics (`view_x0` .. `view_w1`); retail stores
  them at .bss lbl_1_bss_8E428 + 4 .. + 0x10, where the row packets' callbacks (fn_1_149BF4, fn_1_149C2C, flag
  0x04000000 in fn_1_4EDAC) read them for GXSetScissor. As host statics the callbacks read 0 and no row was drawn:
  renamed `fzgx_pool_lbl_1_bss_8E428_unk_4` .. `_unk_10`. fn_1_149B64 and fn_1_146C88 (results rows) now compile
  (native/original's prototype row and fzgx_pool_0B0 place); fn_1_146C88 draws each row's machine icon, its image tables
  fzgx_pool_450/460 placed at .rodata 0x9710/0x9720 (as host objects the ids were byte-swapped and fn_1_4FD64 faulted).
- Checked: trace.csv and .states byte-equal to the build before on four replays (m27, m102, r4, a death race); a local
  online race (scratchpad finish/tools/online.sh: Quick Play with a 1-lap competitive mode, CPUs always) shows the place
  at the finish as the recomp's playback of its replay does, and the ranking rows in their boxes; the announcer's place
  call is the one voice start the build before lacks in a playback of the same race (FZGX_AXLOG, finish/tools/voices.py); the game's controller options against the recomp's
  (`controllerSetup`).
- Not ported yet: banners.py. (Ported since: spectating after the finish, sim_rules_spectate.c; the rank icons,
  sim_rules_picture.c `sim_rule_icon_port`.)
  Other units copy host pools the same way (car fn_1_84860's burner colours; fn_1_14267C's fzgx_pool_108..194): not
  changed here.

## The replay scrubber's race-over cut (native/scrubfix, 2026-11-16)

**Fault.** A replay played with the scrubber on came out wrong a few hundred steps after the start or after a jump:
two front steps "one step shifted" (front step N showed the recording's hash of N - 1), then the play position ran one
step again from a key over and over with a new hash each time, and the picture froze. Which step varied run to run
(632, 654, 716, 741, 801, 993, 2102, 2127...), and it needed no jump. The scrubber off: 0 differed.

**Cause.** The front edge reaches the race's end while the play position is far behind. Its last step makes the race
look over, and the frame routine's `extra_cut` ends the frame's steps there with the front's memory in. The recomp's
image then stores control +12 = 0 (`extra_end`); the window hook turns that store into the core's call (core.cpp
WindowWritten -> scrub.cpp StepsDone), which takes the front's last step, stands the front edge and gives the play
position its memory back. The native frame (app_step.c `extra_steps_run`) wrote the word with `app_w32` and called
nothing. So the next frame's race-over test read the front's memory, the session settled the race on it, and from
there the two moments were crossed: the session ran its steps on the other moment's memory under its own step numbers
(the native step seeds its generator and frame counters from the step word), and each run again from a key started
from what the crossed frame before left. The step that showed it was simply where the play position stood when the
front got to the end (jumps only moved that point). The core's restore and keys were right; nothing outside the undo
log was missing.

**Fix.** `app_core_extra_end` (app_core.cpp), called after `extra_steps_run` writes +12 = 0: the core's call, as the
recomp's store makes it, in every frame that ran further steps (a no-op unless a scrubber's front step was cut). The
core says it loudly once if a host ever does this again: scrub.cpp `ScrubFrameBegins` at a frame's first hook ("a frame
begins with the front edge's memory in ... crossed from here"). The recomp needs no change: ModernGekko's window hook
(port/moderngekko/src/window.cpp) passes every image store to WindowWritten, so its cut always reached StepsDone.

**Proofs** (Linux headless, scratch folder ~/projects/scrubfix/work, the replays copied from release-060's
old-replays-t061d, menu-dev's bundle):
- f2-v010-ctlw2 with the scrubber, no jump: before 2-3 front steps or 1232 play steps differed; after 0 of 1862 front
  steps and 0 of 1860 play steps, "the front edge stands at step 2226". With "300:e" (e3): 0 and 0. A jump every 300
  frames (e2): 0 of 1862, 0 of 3898. A build without the call shows the new line.
- Runs again from keys (replayMemory 120, replayNear 64, bufferSteps 20, jumps back twice to each of four steps): 260
  steps run again in 5 moves, 0 differed from the recording.
- Every replay of the release corpus (10) with the scrubber and the jump-every-300 script: 0 front and 0 play steps
  differed in each; without the scrubber 0 differed in each; forced rollbacks (every 3 frames, depths 2/8/20) on m14,
  m102, r4-c43, m27: 0 differed (273 to 1672 rollbacks each).
- Practice (Solo from the menu, APP_RACE_SEED=7, 2 laps): a pause with 100 back and continue, and a 600-back branch,
  against the straight race (pausestep stcmp.py): 0 of 4657 and 0 of 4465 steps differ; 10 and 300 steps run again, 0
  differed.

## A replay with CPUs hung at its start (native/scrub-hang, 2026-11-20)

**Fault.** The owner chose a replay (m141: course 34, 30 racers, 29 of them CPUs) on the Replays page: the window
stalled at the race's start and Windows said Not responding. The log's stall reporter showed the game's thread in
scrub_front.cpp FrontStart, waiting for a lock (`Mtx_lock`), right after "the front edge runs on a thread of its own
from step 364" and the front's "guard on at its step 1".

**Cause.** A lock order, two locks taken the other way round on two threads. The front edge's thread, at its first
step, read the timeline's set-up (timeline.cpp Start -> SetupColours) inside its copy's lock (`shown_m`, Took). A CPU
seat names a machine and no colour, so its colour is the machine's swatch, `Host::MachineSwatch` ->
`app_core_machine_swatches`, which enters the core (`APP_CORE_ENTRY`: the core lock). The game's thread holds the core
lock for the whole of its core call (app_core_net) and, in FrontStart, waited for the front's first step by taking
`shown_m`. Neither went on. Every replay whose set-up has a CPU seat hung so, scene load or not, since the swatch
(26ec3875, 11-16) and the front edge's thread (88baa2cf, 11-17) met; a replay without CPU seats never asks for a
swatch (the owner's other six: none hung).

**Fix.** The front's thread never waits for a lock the game's thread can hold (scrub_front.cpp "The lock order"): the
set-up is read on the game's thread in FrontStart before the thread starts (`TimelineSetup`; Start reads it only when
nobody has, as the in-frame scrubber always did); and the game's thread never waits for `shown_m` (TryFor: the first
step's wait only tries it, 500 ms in all and said when it runs out; a hold's and the stop's copy 3 ms at most; a start
that finds it held runs the front in the game's frames). `app_core_machine_swatches` copies a made swatch with no lock
from any thread (only the program's first moments enter the core). Same colours and names, nothing of a step changed.

**Proofs** (Windows, hidden, muted, lockstep, 2560x1440, runtime sceneload-rt-a20; copies of the owner's replays and
settings; the runs' logs in ~/projects/scrub-hang-run/wc):
- Before (menu-dev 3709d25f): m141 from the command line as the Replays page's PLAY hung at the same place in each
  run, with the scene load and without it (the cap after "guard on at its step 1"); m128 (course 5, no CPU seat)
  and m339 (course 13) played.
- After (d87662a0, this branch on native/dev e7364373): m141 ten times with the scene load and once without, each
  with a script of plays, jumps (to the end, the start, steps 200 to 12000) and a dragged scrub back and forth
  (APP_REPLAY_SCRIPT): every run reached its frame limit; the whole replay buffered in 20-34 s on the front's
  thread; 0 of 14320 front steps and 0 of 1487-1585 play steps differed in each; a jump's hold 1.8-10.7 ms at most.
  m128 and m339: 0 of 2534 and 0 of 17105 front steps differed. The same on two earlier merges (a075c027: 7 runs,
  0e22e3be: 9 runs), 0 differed in every one, no "not free" or "not past its first step" line in any.
- The core tests: the same 4 checks fail on native/dev 3709d25f unchanged (test_minimap's launcher file, test_runahead
  662), none new.

## Discord status (native/discord, 2026-11-17)

The launcher's presence in the native program: `app_presence.c/.h`, one unit that only reads the program's state
(handbook/app.md "Discord status" is the current truth). Choices made, and why:

- **Our own IPC client, in C** (FINDINGS section 4's route): Discord's local RPC is a handshake and SET_ACTIVITY frames
  (little-endian opcode and length, a JSON text) over `\\.\pipe\discord-ipc-N` or a unix socket; about 300 lines.
  Not the Social SDK (a proprietary DLL), not the deprecated discord-rpc. The launcher's NuGet DiscordRichPresence
  1.6.1.70 speaks the same wire; the frames are written as it writes them (`activity_json`: details, state,
  timestamps.start in Unix ms, the assets, the one button "Get Piconet").
- **A C program unit, not a C++ host unit**: the state it reads is the program's (the race block's course,
  `menu_course_words`, the menu-facing calls), and a C unit is listed once (`APP_SRC`); the one host function it calls
  through a pointer, the board's reader, is called as `SIM_HOSTCALL` (checked in the Windows object: the argument in
  rcx). No JSON library in C: the frames are written by hand (`json_string` escapes) and settings.json's top-level
  `showOnDiscord` is found by a small scanner (`json_top_bool`; nested members skipped), read once at the start.
- **Its own thread, the game never waits**: the frame makes the card every 250 ms and hands it over under a lock it only
  tries and wakes the thread (`link_wake`); the thread does every connect, write and read and sleeps between (Windows: the pipe
  opened overlapped, one read waiting with the wake event beside it; until 2026-11-21 `PeekNamedPipe` every 100 ms; Linux: a
  non-blocking socket, `MSG_NOSIGNAL`, a write given up after 2 s). Cost, Linux headless, 2400 frames, two pairs back
  to back: work median 3413 / 3607 us and 3699 / 3543 us (off / on with no endpoint): no difference past the noise.
- **Test endpoint only, never the owner's Discord**: off in a hidden or headless run unless `PICONET_DISCORD_PIPE`
  names one (a name with `discord-ipc-` refused). `tools/presence_fake.c` is the endpoint (a socket on Linux, a pipe
  on Windows, built by `presence-test.sh ... winfake`); it ends by itself after its seconds.
- **Words**: PresenceWords' exactly. Solo's race and Practice are both the launcher's "Practising" card (the core runs
  both as a practice), with the elapsed time from the moment the race showed (the brief asked for it; the launcher's
  practice card had none). An online race's start is the launcher's HeardGo (the board's first time, back from now).

What was seen:

- Linux, `presence-test.sh` (cards: 26 checks; limit: 105 cards wanted in 21 s, 5 sent 5007 ms apart or more, the clear
  at the stop; tour: menus, "Practising / Mute City: Twist Road" with a start, menus, cleared; replay: menus, "Watching
  a replay", menus, cleared; off: no connection; away: connected, lost, no Discord found, connected, the card sent
  again).
- Windows, `wincheck.sh` hidden with the fake's pipe: menus, Practising with its start, menus, the clear at the end.
- Windows, a local server's lobby (seam-online.sh's run with the variable added): "In a lobby / 10 / 30 · choosing
  machines", "Mute City: Twist Road / Starting", "Lap 1 / 1 · 9th of 10" (then with the start), 5th, 4th, "Finished ·
  5th of 10", then "Watching / Mute City: Twist Road" (back in the lobby while its race goes on), cleared at the end.
- Outside this item: a replay played to its end with `APP_REPLAY_END_QUITS=1` in a Linux headless menu run hands back
  but never returns to the menu (the replay paused on its last picture; the demo's race waits at its gate to the frame
  limit). B during the replay returns normally.

Open: an Options row for `showOnDiscord`; the lobby's relay wait ("starting" in the launcher); Join and Spectate
buttons wait for accounts.

## What is where

| File | What |
|---|---|
| `app_paths.c`, `app_paths_move.c`, `app_dialog.cpp` | where the player's files are (the one path API), moving them, the system's folder dialog ("Where files are kept") |
| `app_import.c` | the system's side of the emblem imports: the clipboard's PNG, the open dialog (app_dialog.cpp's, a picture / .gci filter), .png .jpg .jpeg .gci opened with the program (menu/README.md "Emblems: imports") |
| `app_disc.c` | the disc folder: the disc's own file system table (`sys/fst.bin`, retail entry numbers), files read in place from `files/` |
| `app_boot.c` | the arena from the disc: the retail main.dol (`main.dol.orig` in a prepared folder; SHA-1 checked), low memory, and fze.sample.rel's work natively: line__.bin's XOR stream, its LZ decoder (SHA-1 of main.rel checked), OSLinkFixed at the pinned 0x801BA660 |
| `app_main.c` | the program: arena, boot, `sim_init`, the hardware-register page, then on the sim's stack in the Gekko's float mode: main.dol's init `fn_80005660`, main.rel placed (the arena's low end after it), `_prolog`. `VIWaitForRetrace` is the host's turn each frame (`app_frame`: the clock, the AI's 5 ms ticks, the frame limit) |
| `app_os.c` | OS: the virtual clock, the arena words (`__OSArenaLo/Hi`) as OSInit sets them, threads recorded and never run, interrupts, the page-table map/protect of the machine table, the asm-only init helpers (fn_800071B8 the hashed page table's allocation, fn_80005E0C, mathutil_init) |
| `app_dvd.c` | DVD over `app_disc`: the game's own file blocks, reads done at once with the callback before the call returns |
| `app_hw.c` | VI (the frame hook), CARD (no card), GX null renderer (getters answer where the game uses the answer) |
| `app_pad.c` | the SDK's PAD and SI over the input module: SI's GetData and origin, PADRead/PADClamp/PADSetAnalogMode as the SDK does them, PADControlMotor's SI command to the motor (section "Input") |
| `app_input.c`, `app_input.h` | the one input module (section "Input"): the ports from the player's settings, SDL's controllers, the keyboard, the tests' pads, rumble, the menu's buttons |
| `app_cursor.c`, `app_cursor.h`, `cursors/`, `tools/mkcursors.py` | Piconet's cursor set: the images and hotspots (`cursors/`), made into C data at build time (`mkcursors.py`), the kinds' images, the size for a DPI, an HCURSOR from an image (section "Input", "The pointer's look"); app_window.c shows them |
| `app_input_map.c` | a port's mapping as Dolphin applies it: GCPadNew.ini's controls, the expression language, the sticks' gate, calibration and dead zone, the triggers, the motor |
| `app_input_adapter.c` | the GameCube adapter (057e:0337) as Dolphin's GCAdapter.cpp reads it, over SDL's hidapi |
| `app_sound.c` | ARAM beside the arena (16 MiB, console byte order), AR/ARQ as copies, the AI DMA callback ticked by the frame loop, DSP task start |
| `app_hfr.c` | high refresh: sites_hfr's site, the poses of two real steps, Aurora's redraw requests at the screen's rate |
| `app_direct.c` | the image's direct.py in C: when the game asks for the title, the race block's race is set up and MD_GAME asked for |
| `app-sites.tsv` | the program's places in the game's code (stage 0's site format): the mode hook in fn_1_ECC, and the calls the generator gets wrong (below) |
| `mkapp.py`, `build.sh` | the link: the SDK layer, null stubs for drawing, LOUD stubs for the rest, a function-table row for every callback the game registers |

## Where it gets (2026-11-14 night, decomp 5ccb4540, native/app a2298d0e: tree t113, library b113, program n-153)

The joined program boots from the disc into the race block's race with picture (Aurora) and sound, runs it as the
demo race and shows the start menu over it:

1. **Boot to a race**: main.dol's init, `_prolog`, MD_GAME from the race block (app_direct.c), the course intro with
   its ADX music, the gate, the countdown, the race. Sound: the game's AX lists over the native mixer (app_sound.c:
   the DSP mails with the resume mail 0xCDD10003, the AI callback at 0x801A69A4), to SDL3 from aurora-present
   (one SDL: dlsym on the loaded library) and `--wav FILE`. The clock paces the program (59.94, app_window_frame,
   with a window or with sound), as the recomp's emulator keeps the console's speed (CoreTiming::Throttle); the
   sound follows the frames through Dolphin's MixerFifo ported (audio nax/fifo.h: pushed as made, never waiting;
   SDL's stream callback pulls on the device thread through app_core.cpp's thunk; over 80 ms the pull jumps back half
   a queue, empty it replays the last granules, fading). Until 2026-11-14 the speakers paced it (sound_out waited
   while 60 ms were queued), which gave the frames the device's bursts. APP_SOUND_LOG=1: the queue each second.
   APP_PACE_JITTER_MS=N (a test): paced frames up to N ms late at random.
2. **Equal to the recomp from the boot**: f2 (`--race-from nsim-a1-1 --rows f2.rows`) booted natively has every
   checksum of nsim-a1-1's trace equal from step 0 to 2682, and every machine block and progress record equal to
   run nboot-f2-1's states (0..449; `--trace` writes `.states`). What it took: the seats' block from the window
   dump (the crawl: every seat constant 0, fn_1_22B10's curve zeroed grip, turn and boost at step 183, every
   machine at 7 km/h), sites.py's seats insert (the race's machines over the game's list) and mm_shuffle, the
   machine table's mapping showing its bytes at once (fn_1_95C's strlen walk: names one byte apart).
3. **The demo race** (`--demo`, sim_demo.h): laps 0, free run, seat 0 driven by its CPU through the image's seat
   routines (installed natively, app_direct.c image_install), the watchdog quiet over 9051 steps (n-131).
4. **The menu** (`--menu FONTDIR [--menu-script FILE]`, app_menu.c, port/native/menu merged):
   started at the demo's gate; gfx's view and overlay hooks called from the game's own frame (three app-sites rows);
   its SDL input through aurora-present's SDL (then app_sdl_shim.h and menu_sdl.c; since native/input the input module, app_input.c). Shots of n-153 (lavapipe,
   scripted): main menu, the hover on Online, the Solo page; status "Online · Ruby Cup on Casino Palace" (course 16
   is Casino Palace, not Big Blue).

**Display lists in place (fixed 2026-11-14, 19106993; was "Open": Aurora's "draw vertex data overrun").** Aurora
decodes a frame only after its copy to the display (aurora_present_frame) and read a called list (GX_CMD_CALL_DL) from
main memory then. The game rewrites course lists once the draw-done is past, and the draw-done is answered at once
(gfx_dev.c), so Aurora read the later bytes under the frame's vertex state: list 0x812465A0 (192 bytes) changed at
copy 1319, one copy after its call, and Aurora stopped on it at frame ~1447 ("need 171840 bytes at pos 131, have 61";
the same on the RTX 4090). `GFX_DL_CHECK=1` says such lists (hash at the call, again at the next two copies);
`GFX_DL_INLINE=0` runs the old way and reproduces the stop. The GPU side (gfx_dev.c) now reads each list at its call,
as the console's CP does and as the recomp's GXCallDisplayList copies a list into Aurora's FIFO, and hands the sinks
its commands in place of the call (nested calls too); its CP writes update the CP's vertex state. Aurora is unchanged
(its CP register cache, the lead before, was not it). Cost: the stream grows ~13x (1.5 MB a frame on Casino Palace).
Still read by address at decode, as before: vertex arrays and textures (a rewrite shows as a wrong picture for a
frame, never a stop). Aurora-side alternative for later: aurora_present_write could copy called lists at write time.

**The demo's two faults (fixed 2026-11-14).** (1) The menu stored the word 1 at .bss 0x3C10 while the step ran
(the step runs between the view hooks, inside fn_1_407C): 0x3C12 went 0, fn_1_3EF14 zeroed the race info, and at the
go the sound's fn_1_A24CC read a null seat (host 0x118). The byte 0x3C10 is race state too (stcoli, fn_1_36330,
fn_1_37E98 read it), so the menu now writes neither: `gfx_set_hud_hidden` and an app-sites row on fn_1_37AA8's HUD
test (d1d2e07e; native/win's 63b73e26 stores the byte instead: take this one). (2) fn_1_6E140's Loc_T was 4 bytes
short of the 0xE8 it clears (class 12): the caller fn_1_69BCC's effect pointer was overwritten, fault at guest 0x18
at step ~5711 (fca629a4). With both: the demo with the menu ran 80000 frames headless (79051 steps, about 22 minutes of
race) without a stop (n-157), and with Aurora (lavapipe) 3360 frames (2411 steps, the Solo page over the race, no HUD)
before the 3-minute cap. The whole f2 from the boot is still equal to nsim-a1-1 to step 2682.

**The demo as GX's attract demo (native/attract, 2026-11-14).** GX's own demo is the title module's (fze.title.rel,
not native): the logo sub-mode (title.c fn_8_BE4) draws a course with the game's generator (x*0x676A4B6B+0x33CB on
0x801A63C0, ((x>>16&0x7FFF)>>8)%14 into {1,16,8,26,5,14,7,11,13,3,15,10,29,9}; Ordeal, case 14, is never drawn) and
sets up MD_GAME inside MD_TITLE with 30 CPUs, no human ports and rules installer fn_8_784 (_prolog.c): rule bits 0x1
and 0x100 make the first phase 0x28 (fn_1_36330: rule & 0x201), so there is no course intro, course view or countdown
(with 0x1 the race start has no Starter tasks and 0x29 follows at once), and the machines are made at the set-up
(fn_1_3522C's MD_TITLE branch). Its frame rule (fn_8_4D8, script {11040,0},{300,6}) hands the race back after 11040
frames; the title then shows its movie or draws the next course. The disc has no demo recordings. Ours:
- `--demo` takes that set-up: sim_demo_rules is the rules installer (.bss 0x25E74, an image routine) with
  SIM_DEMO_ATTRACT_RULES, an app-sites row lets fn_1_3522C make the machines at the set-up (app_demo_attract_setup),
  the draw is sim_demo_attract_draw over app_demo_seed, and the frame rule (sim_demo_rule) returns 2 after
  `--demo-frames` (11040) steps: the game's hand-back (fade, MD_TITLE asked for) is where app_direct sets up the next
  race. The gate is the race start (0x28/0x29 with the seat routines in). Old start: `--demo-grid`.
- The courses (native/demopool, 2026-11-15, the owner: every course Quick Play offers, no dev courses): the draw keeps
  the title's formula with the list's length for 14, over a list of course entries (sim_demo.h, "the demo's courses"),
  by default Quick Play's: the protocol's CoursePool.Default (net/src/Online.Protocol/CoursePool.cs, the server's
  vote pool and the launcher's backdrop list), read at build time by sim/gen_courses.py into gen/sim_courses.h with
  the protocol's names (courses.toml), never typed here. `--demo-courses game` takes the title's own 14. Solo's
  COURSE picker steps through the same list. An entry is a stage today; a custom course can become one later.
- Choices that differ from the game: the chase camera on seat 0 under the menu's pages (the title view uses the game's TV
  camera, fn_1_5370(1,0), as the title does since nativetitle 2026-11-15: menu/README.md "The title screen"); seat 0
  is the player's machine from the race block and the line-up is the block's (the title: Blue Falcon first, then
  random); type 3 free run with Restore and no finish (the title: type 6, rule 0x200000); the seed from the host clock
  (the title: OSGetTick ^ 0xCAE87FB5); the course's own music under the pages (the title view plays the title's own,
  adv_gc.adx, by fn_8_784's call, as the game: menu/README.md "The title's music"); the game's logo, PRESS START
  and copyright over the demo itself (the title shows them on a screen of their own, the demo races without them;
  menu/README.md "The title screen"), without the logo's fire; course 26 drawn
  again (sim_demo_attract_course_ready: it stops at fn_80078538, asm-only, no C; `--demo-every-course` keeps it).
- Times: the go is frame 118 (boot to frame 7, then the game's loader: fn_1_3F75C waits on its queue, which moves one
  step a field, about 3 fields a file, 33 files). A switch: 30 fields of fade, ~110 of loading, the go. Frames with no
  copy to the display are no longer paced (app_frame_unshown; `--pace-every-frame`), so the loads take the host's time:
  on the 4090, unpaced, program start to the go is 1.1 s (warm Aurora cache).
- What it found (site-overrides.tsv rows): memset undeclared in shadowmap fn_1_56858 (the first MD_GAME exit natively);
  fn_1_76C60's slot argument missing in fn_1_76BF8 and fn_1_761B8; 12-byte positions declared as one byte or word in
  bg_san fn_1_DC648 and burner fn_1_9ADCC (courses 10, 11, 26); fn_1_D8388's call with two arguments (bg_lig did not
  compile); fn_80036104's argument in fn_1_77B80; the delayed draw's callback and its words (fn_1_55A84, fn_1_55D6C).
  gfx_dev.c's EFB peek window is 8 MiB (course 14's lens flare peeks Z above +4 MiB).
- Checked: every drawn course but 26 runs 4000 frames with no stop; the demo with the menu ran 62000 frames headless
  (6 races, 5 switches, one redraw past 26) and 24000 frames on the 4090 with pictures. A fresh Aurora cache shows the
  first second of each new course black or partly drawn ("[pipelines] skipped"); a warm one does not.
- Closed in native/dev (2026-11-14): the fade is drawn before the overlay hook, so the menu stays bright through it;
  the menu blinked out for the new course's first field (no view), now drawn from its last camera (menu/README.md).
  (The status line that named the course racing, "Now racing · Twist Road", went on 2026-11-15 for the demo picker.)
- A background race gets the game's screen option every field (the core's ScreenField, 2026-11-15): the core wrote it
  only into the shown race, so the new race's cameras were set up Normal (4:3) and from the cut on its picture and the
  menu's flat pieces were stretched sideways by a third.
  It came back on 2026-11-17 with the way back's demo (native/seam2c): that race boots and is set up while the core
  still holds the race of the menu's that fades out, and `app_core_screen_field` did nothing while the core was
  Active, so the demo after every race had Normal's chase camera (aspect 1.333 under the Wide Screen picture) until
  its next course switch. Now the call is a plain game's beside that race (core.h Beside, for the one call) whenever
  the running background race is not the core's own (native/screen43): one place for every background race. The
  log says each race's picture once (`picture: ... the chase camera's aspect`, app_step.c `picture_said`), and
  `seam-check.sh` wants Wide Screen and one aspect for every race of each run (without the fix: 1.333 for the demo
  after each race of the menu's, 1.778 for the others).

**The decomp pin d81aab3f0 (native/fzr9-pin1, 2026-11-22; was 15729eaa).** Upstream main of 2026-11-20 (283
commits; it holds c6d2307c5, 2026-11-15, "sel.c fn_10_0 to fn_10_CFDC are one unit that owns .data 0x0-0xCFC").
Why: at 15729eaa sel.rel's fn_10_BD64 (the mode screen's exit) had wrong case labels, so Classic VS took Grand
Prix's branch (one human, 30 racers) and Grand Prix VS's; the GameCube build still matched because its jump table
came from retail's .data. Natively the C's labels are the dispatch.
- Where the pin lives: as before (every site table's `decomp commit` column; DECOMP/SPLIT of tools/fastbuild.py,
  app/build.sh, app/build-win.sh, tools/jtcheck.py; tools/jtrows.py's commit): ~/build/fzgx-native-src-d81aab3f0 (a
  worktree of ~/build/fzero-gx-decomp) and ~/build/fzgx-native-split-d81aab3f0 (portable/split.sh, dtk 1.8.3).
- What mattered: (1) the decomp's units.json now has units of SEVERAL consecutive blocks of one TU (86 such units,
  1074 functions; sel.rel's fn_10_0.c is 116): the generator took only a unit's first block. portable.py now takes
  all of them (units.py `units_text`, the decomp's tools/fzgx/tufile.py `units_gen_text`, block names through
  asmgraph.entry_name). 15729eaa's 13 multi-symbol units have no TU, so its tree is unchanged by this. (2) Rows on
  those units name the unit's file now (src/rel/main_rel/font/fn_1_49794.c for fn_1_499BC's rows, and so on).
  (3) fn_1_20A5C has matching C: it left stage 1 (names.py STAGE1_DECLS, ppc_rel.h, ppc_stcoli.c) as fn_1_163BC
  and fn_1_15578 did at 15729eaa (ppc/test's t_stc still calls stage 1's: to be built from a native object, as
  build.sh:104 does for those two). (4) The split writes a unit of several functions as one .s with `.rel FN,
  .L_ADDR` jump tables: tools/jtcheck.py reads both forms.
- Rows (1375 -> 1219): 156 dropped, each because the decomp covers it: 113 relabel rows (fn_80028164, fn_1_847A8,
  fn_1_49794/fn_1_499BC, fn_1_AD264, fn_1_AECCC, fn_1_B03CC; app-sites fn_1_106DB4): their switches match retail's
  jump tables with no row (jtcheck on the units before the rows); 43 more whose fix is now the decomp's own text
  (prototypes, returns, arities, typed tables). About 70 refiled (same text, the unit that holds the function now)
  and 25 re-anchored on new spelling of the same site. The per-row list with each reason: ~/projects/fzr9-pin/dec/
  (d5.out .. d8.out, dec-refile.tsv) and the hand-back fzr2/handbacks/pin1.md.
- The build gate (build-fast.sh, once per tree; `JTCHECK=0` skips): `tools/jtcheck.py TREE --gate` compares every
  switch with retail's jump table and fails on any table outside its KNOWN list; it also fails when the split is not
  of the tree's commit. On the 15729eaa tree it fails naming fn_10_BD64 (and fn_10_BEF8, fn_8_2660, fn_12_2C9C4,
  fn_12_670C); on d81aab3f0's tree it passes (129 tables, 8 known). fn_12_2C9C4 (movie_module) is KNOWN, not a
  label bug: its outer `switch (state)` has retail's 7 states as labels, and retail sends 0, 5 and 6 to the end
  only because the C's case 5 / case 6 bodies reload the value `state` holds. Merging those labels makes mwcc 1.3.2
  drop the jump table (608 -> 624 bytes of .text, no .data), so the decomp's text is the matching one, and
  jtrows.py pairs that table with sfply_IsTermAll's switch (it would make its `case 0` 4): no row.
- The memory rule at this pin (portable/memrule.py): an expression with a compound literal in it is located as any
  other (title fn_8_BE4's `*(u32 *)&blend = fn_800081C8((TitleColor){..}, ..)` stores were left in host order),
  and a compound literal copied whole needs no place (compound_literal builds it in arena order): 47 unlocated
  accesses -> 0, and 15 unlocated-known.tsv rows gone. A null pointer constant made an integer needs no SIM_A. A
  call clang cannot type that passes a struct by value is recorded as a call, so the struct goes as a copy's
  address (driver.c's debug-draw TU: fn_1_A9B70 calls fn_1_A9A28, whose colour-by-reference row makes it take a
  u32). voidret writes a declarator return type as `__typeof__(void (*)(u32)) fn_1_A8D84(void)`.
- Units that compile (14 fail, land-tree-failed.tsv's set at the new names: printf.c for parse_format.c and
  __pformatter.c; the VM's fn_800071B8 / fn_80007664, `asm {}` now in C, undefined at 15729eaa too). One unit per
  TU broke 8 units, fixed: effect_car's D5F0 order (8 rows: the TU's (f32, void *, void *) prototype), a
  screen_effect prototype row dropped (fn_1_76C60 is defined in the unit), story's fn_1_7BA48 row, a decomp
  `#undef` of a placed global (memrule restores the place), `&(GXColor){..}` (an lvalue on the sim stack), and a
  global declaration ending in NULL (located where NULL is used: car_colchg, name_entry, story, movie and the cvfs
  pair). Host code: menu_garage.c calls fn_1_D3884, fn_1_151BDC and fn_1_987D0 with guest addresses; d81aab3f0
  typed their parameters pointers (the garage's room faulted), so rows keep them u32 as before. Of the 718 game
  functions host code names, these three are the only ones it calls whose parameters changed kind.
- Proofs (Windows p3, 1e54595e): exact gate 7/7; seam-check replays m102 / m283 / r4 0 differed; parts off ==
  x-base-tie 791/791; check_race_sites 89/89 (now through units.json); switches gate ok (487 reads, as the
  base); Classic VS 2 players: M+4 0x00020002 written by fn_10_BD64 (was 0x00010002), two views side by side;
  Classic GP: 0x0001001E, 30 racers.
- Open: movie.rel's movie.c keeps its ~45 .bss statics as host objects (no labels, no global-places rows).

**The decomp pin 15729eaa (native/repin, 2026-11-14; was 5ccb4540).** Upstream main of 2026-11-14 04:30 (103
commits: "devices: natural C" rewrites of the SDK, the math library split into one unit per entry, ~330 data units).
- Where the pin lives: the `decomp commit` column of every site table (portable/site-overrides.tsv, gfx/gfx-sites.tsv,
  app/app-sites.tsv, sim/rule-sites*.tsv, portable/fma-*.tsv: the generator takes only rows of the checkout's commit)
  and the default DECOMP/SPLIT of tools/fastbuild.py, app/build.sh, app/build-win.sh: ~/build/fzgx-native-src-15729eaa
  (a worktree of ~/build/fzero-gx-decomp) and ~/build/fzgx-native-split-15729eaa (portable/split.sh, dtk 1.8.3). The
  old ~/build/fzgx-native-src stays at 5ccb4540 for the branches not yet moved.
- What mattered: (1) fn_1_163BC and fn_1_15578 (stcoli's wall searches) have matching C now: they left stage 1
  (names.py STAGE1_DECLS, ppc_rel.h, ppc_stcoli.c) and are generated. Kept as stage 1's, their new callers passed
  guest addresses (SIM_A) into stage 1's host-pointer arguments: a fault at the go. (2) 58 SDK objects became global,
  so the C spells `gxData` for `gxData_80177BA0` (GXInit's app-sites row changed). (3) fn_80078538 is NOT in C
  upstream: "fully decompiled" means every unit matches, 192 of them as hand-written .s (150 before), so it and the
  two strip routines after it are now in gfx_asm.c (below). Nothing else of ours names a changed function.
- Rows: every row still matches (the generator stops on a stale or unused one); 0 dropped, 1 changed (GXInit), the
  commit column moved on all. Rows on units whose text changed upstream (fn_1_A888, fn_1_2A500, fn_1_55D6C,
  fn_1_12F4A8, GXInit) were looked at by hand: the sites and arguments are as before. The generated trees differ in
  68 units, most "natural C" rewrites of the same operations.
- Units that do not compile: 34 before (both targets), 34 after.
- Exact: the demo's trace.csv and .states (machine blocks each step), seed 0x1234, old pin against new, equal on all
  13 drawn courses but 26 (3882 steps each, course 1 also). Course 26 has no old trace (it stopped at the go).
- **Course 26 (Sand Ocean, Surface Slide; called Lightning here before).** gfx_asm.c now has fn_80078538 (a skinned model's vertices on the CPU: influences
  streamed through the locked cache at 0xE0003800, a 3x4 matrix each, paired-single arithmetic as the assembly's,
  through ppc_ops.h) and fn_80078884 / fn_80078944 (fn_80078360's triangle strips of those vertices to the FIFO), from
  their assembly. 26 runs 4000 frames headless and draws on the RTX 4090 (repin-runs w26, wdraw: the arcs around the
  machine are drawn), and is back in the default draw (sim_demo_attract_course_ready says 1 for every course;
  `--demo-every-course` stays for a course that cannot run). Seed 0x47 draws 5, 26, 7, 11, 13, 16, 8: with the menu,
  `--demo-frames 2500`, 15210 steps headless with no stop.
- **Proven bit-exact (native/asmproof, 2026-11-14): fn_80078538, fn_80078884, fn_80078944.** ppc/test's t_skin runs
  each routine's recompiled code (the 0.6.5 module's chunks 80078538/84/944, DolRecomp's bodies of the very
  instructions, with the module's own psq/paired-single code and gather pipe) and gfx_asm.c's C on the same memory,
  and compares every byte: the vertex records, the locked cache from 0xE0003800 to 0xE0004200 (a refill at a ring
  offset in 0x200..0x3FF writes past the 16 KiB cache's end; the recomp's 256 KiB L1 and the arena both have room),
  all RAM every 1024 cases, every byte sent to the pipe, and r3. The locked cache's DMA on the recompiled side is the
  game runtime's (StaticRecompCore::HookSPRWrite's DMA_L branch, MMU::DMA_MemoryToLC), reproduced as the test's SPR hook.
  Inputs: 100000 random cases a routine (edge floats one in 24: +-0, denormals, infinities, quiet and signalling NaNs,
  tiny, huge, FLT_MIN, any bits; 0-influence vertices, >32 influences, ring wraps, r8 far below 0, unaligned streams,
  1 to 2000 vertices; strips of count 0, counts above 0xFFFF, totals <= 0 or short, all 16 flag combinations) and every
  call of a course 26 (Sand Ocean, Surface Slide) demo race (198 of fn_80078538: 545 vertices each, one influence a vertex, 3366 refills; 792 of
  fn_80078884, flags 0x6600; fn_80078944 is never called on any drawn course), recorded with gfx_asm.c's
  GFX_ASM_CAPTURE. Result: 0 differences; clang's branch coverage of the three C functions: every branch both ways
  but the (off) capture hook. NaN words of another sign or payload (x86's default NaN against an operand's NaN, or
  only the sign) are counted apart, as everywhere in the harness: they need a NaN or infinity in the input, and the
  race's inputs have none (no NaN, infinity or denormal in any float the routines read).
  One condition, not a difference: fn_80078538 clears its sums as x - x from what its caller left in f5 (both
  lanes), f7 (both lanes) and f8 (ps0); the C starts from 0, which is the same for every finite value. Were one of
  them an infinity or a NaN at the call, retail and the recomp would write NaN to every vertex of that model
  (ENTRY_NONFINITE=1 shows it); not observed (the arcs draw), not provable from the C callers.
  How: `test/build.sh OUT t_skin`, `CAPTURE=FILE OUT/t_skin-plain N all SEED` (DOL as run.sh). Capture:
  `GFX_ASM_CAPTURE=FILE piconet-native ... --demo-course 26` (the first 4000 calls).
- **The start movie's decoder (countdown monitors; native/picture-monitors, nativepicture 2026-11-14).** The monitors
  were black: the movie's worker thread fn_1_106CAC (made and resumed by fn_1_106D30, JPEG frames of jpeg/compo.arc
  into the 128 x 128 RGBA8 texture at 0x8145D520) never ran. app_os.c now runs a resumed worker to its end at the field
  wait (app_os_run_workers) and gives the decoder's PMC1-4 reads (fn_8000A020..50) 0; mathutil_init sets the GQRs as
  its asm does. sim/sim_imgdec.c has gqr.h's kernels, fn_8003B9AC / fn_8003BB30 (psvec_quant.h's macros, which clang
  cannot compile) and the four asm-only routines fn_8003AB08, fn_8003B010, fn_8003BCE4, fn_8003BD78, from the pinned
  decomp's assembly (15729eaa src/dol/*.s), register for register, assembly by evidence as gfx_asm.c. Transcription
  check: app/tools/asmcheck.py (`asmcheck.py FN.s sim_imgdec.c`) compares the float instruction sequence (operands, offsets, W bits, GQRs) of the .s with
  the C: fn_8003AB08 147 of 147, fn_8003B010 196 of 196 equal; the two small ones by hand.
  **Proven bit-exact on the movie: fn_8003AB08, fn_8003BCE4 and the GQR kernels** (the start movie decodes through
  fn_1_151AF0 mode 0, fn_8003CE74, which calls only these). The recomp (0.6.1 t061g runner, launch np-ax-movie.json, AX
  practice on Drift Highway) dumped RAM at 15 fields across the countdown (1360..1780 every 30); native dumped every
  decode (419) of the same race. Each of the 12 recomp dumps with the movie on holds a texture byte-equal to a native
  decode, in step (field 1450 + 30k = native decode 28 + 30k, k = 0..11), and the decoder's 16 KiB work buffer after
  it is equal too; the only bytes that differ are 18 of the heap cell's padding between texture and work buffer
  (uninitialised in both; native's zero). **Not exercised by any run yet, so not proven: fn_8003B010, fn_8003BD78,
  fn_8003B9AC, fn_8003BB30** (the decoder's modes 1 and 2 and the other chroma layout); a t_skin-style harness against
  the recomp's chunks would prove them. Other checks: `--exact` practice countdown against native/picture 5735cf18:
  only the monitors' pixels differ (from copy 888); `--exact` menu demo 1500 frames: all 1391 pictures equal; the demo
  trace and states (2282 steps) equal.
- **Still to prove (for the next agent whose run reaches them): fn_8003B010, fn_8003BD78, fn_8003B9AC, fn_8003BB30**
  (sim/sim_imgdec.c). They are transcribed and checked against their assembly, but no run has called them yet. The
  start movie decodes through fn_1_151AF0 mode 0 (fn_8003CE74), which uses fn_8003AB08 and fn_8003BCE4 only. The
  others belong to modes 1 and 2 (fn_8003CBB0: fn_8003B010; fn_8003C6D0: fn_8003B9AC, fn_8003BB30) and to
  fn_8003CE74's other chroma layout (fn_8003BD78). When a caller shows up (a stage background, a menu picture),
  prove the routine the same way: recomp RAM dumps against native decodes of the same JPEG, or a t_skin-style harness
  against the module's recompiled chunk.
- **Launch-file races in the picture checks (nativepicture, 2026-11-14).** The start movie's decoder made 7899862b
  and 1c260428 close at step 1 on integrate2's f2 launch file. In fn_8003B8A8's Huffman lookup,
  `((u8 *)(value + base[i]))[table]`, the sum is 0 for a length's first code, and the cast was SIM_P (0 -> NULL), so
  NULL + a guest address was read as a host address. memrule.py's index32 now makes an integer-cast base of a 32-bit
  index SIM_PA (class mem-addr, guest 0 = the arena's base), as the console adds. That touches 29 units, and they
  differ only where the cast value is 0. Checks for any change that can reach a race start from a launch file:
  f2 (`integrate2/trace.sh NAME EXE 1500 --config in\f2.json --rows in\f2.rows`: 551 steps, trace and states
  byte-equal to 5735cf18); the AX practice countdown (`wincheck ... --no-demo -- --config
  D:/FZero/sitesport2/modes/scoreax-win.json`, with --exact against the previous build); the demo trace. The
  monitors were proven again after the fix: 12 of 12 recomp textures equal to native decodes. (plain.json stops at
  OSLinkFixed headless in every build: it is a title start, not a race.)
- t_stc links again: its fn_1_163BC and fn_1_15578 tests take the generated units' objects of a native build
  (build.sh's STC_OBJS, a fast build's linux/tree), with the generated prototypes (fn_1_15578's eighth and ninth
  arguments guest addresses; linked -no-pie, the objects are -fno-pic). 200000 cases each: 0 differences (the guard
  build links the same two objects, so only its stage 1 part differs).

How to resume (scratchpad scripts; any equivalent works): `rt2.sh N` makes tree tN and library bN; `TR= LB= rb.sh M
frames tail [args]` builds n-M and runs f2's rows headless with a trace; `fr.sh M` runs the whole f2 and diffs every
checksum with nsim-a1-1's; `ra.sh M FRAMES COPIES [args]` runs with Aurora under xwrap.sh (lavapipe, hidden, muted)
and saves the pictures of those copies. Fonts: the launcher's `net/src/Launcher.App/Assets/Fonts`.
Stage 2's seven-race gate on the final generator (sim-only tree t119 from this branch's portable, without the one
GX-only site row that sim/gen_tree.sh refuses): 0 differing steps in all seven; story38/41, the Death Race and the
rolling start run their whole recordings, f2, story37 and m102 stop in the sim harness at OSDisableScheduler (from
fn_8004EB00: f2 at 2225, story37 2355, m102 4966) exactly as the tree before this night's changes does (t120), so not a
regression of them (scratchpad app/gate7.sh). Still open: f2's finish (step 2683, fn_1_5B30C: a null model).

## Guest 0 (nativeexact3, 2026-11-14)

The game reads and writes through pointers that are 0 in places (the results screen's models and effects). On the
console guest 0 is unmapped: Dolphin, which the recomp runs on, reads zeros there and drops the writes. Natively guest
0 is the host's NULL (sim_host), so these were memory faults. memrule.py's class mem-null:

- **Reads** through a pointer value go through `SIM_NZ(p)` (sim_mem.h): below 64 KiB it is the arena's base plus
  the value, read-only zeros there (SIM_LOW). A parameter read through and never assigned is checked once at the
  function's entry (`portable_nz_p`); a local whose every assignment is a named object's address is not checked; a
  pointer loaded only to be read through is `SIM_LDPA` (the guest address, no NULL); an integer cast to a pointer
  is `SIM_PA`.
- **Writes** go through `SIM_NZW(p)`: below 64 KiB a sink (sim_arena.c), so they are dropped (fn_80077F8C wrote
  to guest 4 on the results screen). A compound assignment at guest 0 reads the sink back, not zeros (never seen).
- **Cost.** exact2's check at every load cost 24% of a step. Value-level checks cost 6.7%. Measured on the demo
  (race.win, seed 1, 2282 steps, APP_STEP_TIME=1, Linux), three pairs back to back: median 338.9, 340.7 and 341.2 us
  against 318.0, 319.0 and 318.7 us for a build without any check (e1n). The reads alone (04a5a1fc) cost about 4.5%;
  the write sink adds the rest, because a parameter both read and written gets two entry checks. A form that
  might recover most of it, not tried yet: check a local once per assignment, as a parameter is checked once at
  the entry. That means a shadow `portable_nz_p` written after each `p = ..`, `p++` and `p += k` statement, with
  reads through the shadow and comparisons on `p` itself. The value itself cannot be swapped, because
  `if (p != NULL)` must still see 0. The demo's hot loops (fn_1_58994's `entry`: five reads to each `entry++`) read
  a local many times per assignment.
- **Host globals.** `*(volatile const u32 *)fzgx_pool_..` (a cast of a host global's own address) reads host
  bytes, not memory's (is_memory). fn_1_8D08's camera word and fn_1_7ECB8's CPU table were read byte-swapped:
  30-CPU races left the recomp's path at step 157 (demo) to 518 (M0's practice). The demo, mines and AX practice
  traces therefore changed in 5b36511d. A build without that rule gives menu-dev's demo trace again.
- **Pointer-to-pointer returns** are `sim_ptr32 *` (return_host): fn_1_58994_array_read's `AvlineHandler *`
  stepped 8 bytes a row through a table of 4-byte handlers, a fault after the race in a 30-racer practice.
- **Checks** (5b36511d): M0's p1.json (29 CPUs, 1 lap, through the results screen), m102 and m35: traces equal to
  the recomp's over 5051, 5140 and 7040 steps. f2 and the 30 custom seats are byte-equal to menu-dev's 8ed9a4e1.

## Short calls and where nativeexact3 stopped (2026-11-14, 94ce8210)

- **Reconciling the counts.** exact2's survey (4954 prototypes in 1449 units naming fewer parameters than the
  definition) counts declarations, not calls. In the generated tree, 4812 of them are never called in their unit
  (the decomp's units carry their TU's whole list of externs), and 142 have a call that passes fewer arguments:
  those are rows of tables/arity.tsv. The rule's 165 rows (one per caller and callee) also cover 23 short calls
  through a header's or a K&R `()` declaration, which the survey did not list. No prototype with a short call is
  left outside the table: a K&R `()` prototype whose calls pass all their arguments is not a short call.
- **The 60 flagged calls** (portable/arity-known.tsv) still pass nothing natively where retail passes a register.
  Next step: site rows that pass what the asm computes (as exact2's fn_1_34F38 rows do), in batches, each proven by
  the traces. Keep a call in arity-known.tsv only once it is proven harmless (the callee's path never reads the value),
  with the reason. Classes (the `why` column): an earlier call's leftover (`call:X`: r4.. as X left them, so read X's
  asm), a computed value (`ins:..`: the C expression the asm computes), the caller's own incoming register that
  its C does not name (a forwarder whose prototype is short too), f-register cases, and three the cast cannot spell
  (the call's own arguments are matched by register, not position).
- **m102's camera** (item 3): with 94ce8210 the trace equals the recomp's over all 5140 steps, but camera 0's
  block (0x813b5760) differs from the recomp's dump after step 1231 and equals it after 1230 (scratchpad
  nativeexact3/tools/bis.sh BUILD STEP: recomp dumps in D:\FZero\nativeexact-rc\m102qSTEP). +0x10 (position x) is
  off by about one unit, and +0x18 and +0x2c by one ulp. So one step's camera update takes another path or reads
  another input; the machines are equal (the trace). Not root-caused yet.
- Still open from the brief: results_preload/results_load/mode_story rows, m283 (host 0x20 in LCLoadBlocks), m103
  (step 64, seat 24), m27 (step 486), r4 (step 471). Recheck them on 94ce8210 first: the host-global fix (the CPU
  table) may have moved them.

## nativeexact4: what is equal, what is left (2026-11-14, native/exact4)

- **m102's camera** is now equal to the recomp's over all steps (c4038aad). A site row that shortens a call left the
  unit's decomp prototype behind, so clang made the call a RecoveryExpr. The memory rule did not visit its operands:
  fn_8006EFB4's `lbl_8006D8D8(arg0->unk_2)` read the camera's yaw in host byte order. The guard (d79094c5): the
  generator lists every RecoveryExpr and stops on one not in portable/recovery-known.tsv (39 rows, each with why).
- **m283, m27, r4**: 0 steps differ to the replay's end. **m103**: equal to the recomp's m103r over 8544 steps.
- **Short calls, batch 1** (442445dd, 3c28f1b7): site rows pass what the asm computes. These are the spline objects'
  u64 masks in r5:r6, fn_1_46C70's path, fn_8006A9B4's r3/r4, fn_1_44A4's word to fn_80065890, and the aspect to
  fn_1_DCE60. 30 rows are proven harmless in arity-known.tsv: retail's callee never reads the register before writing
  it. The proof is asm liveness from the entry, by `portable/arity_live.py` (env TREE, SPLIT).
  **Batch 2** (1dc8f644): site rows pass what the asm computes or forwards:
  - fn_8006953C gets the flags word.
  - fn_1_2D524 gets &lbl_1_bss_5138.
  - fn_8006F828 gets fn_1_A71AC's result in f1 (three phys units).
  - fn_8006B870 gets state->value (two ranking units).
  - fn_1_9724C takes and passes on its object to fn_1_98104.
  - fn_800885B8 (powf) takes and passes on f1 and f2.
  - The forward class (astpass.py) now runs to a fixed point. fn_8004EF48 -> fn_8005BE48 -> fn_8005A614 stores the
    ADX error callback: the word at 0x80190B70 now holds 0x800413EC, as on the console, where it held a host
    leftover (0x0072AA60).
  - Two more are proven harmless: fn_80006CE4 from fn_1_45850 and from fn_1_A5AA0.

  Traces after each batch: demo, f2, mines and 30 custom equal to the build before; m102, m0p1 and m35 equal to the
  recomp's.

  **6 calls are left** (rows of arity-known.tsv), with what retail passes (*reached* means run in m102):
  - fn_800549F0 from fn_8004A5F4 (*reached*): its C reads neither missing argument. In the asm, the file's handler
    at interface +0x1C is called with r4 = the interface and r5 = the incoming r5. The handler's table is built at
    run time, and I did not find it statically (fn_80057B9C's +0x1C store is SJMEM's, "SJMEM Error"). Find the cvFs
    DVD device's table, then prove r5 is dead there.
  - fn_1_548EC from fn_1_92554: r3 = fn_1_5448C's result. fn_1_5448C's C is void, so its definition must first
    return the pointer it leaves in r3.
  - fn_1_50190 from fn_1_50164: r3 is fn_1_50164's incoming r3 (its C takes four floats), so the forwarder needs
    the parameter, and its callers must pass it. The floats are f1..f6 = a, b, c, c, d, d.
  - fn_1_727BC from fn_1_72714: r3, r4 and r7 as incoming (another forwarder with parameters its C does not name).
  - fn_1_77200 from fn_1_729F8 (two calls): what r3 holds is not shown by arity.py; read the asm before the bl.
  - fn_1_408E8 from fn_1_2F294 (*reached*, the pause menu): r4 = lis lbl_1_data_5730@ha, the high half only (a
    leftover of the address being built), and r6/r7 are fn_1_2F294's incoming registers. Check which of them
    fn_1_408E8 reads.
- **The start movie's monitors** (47046711; gfx/README.md, "Worker textures held at their frame") are repeatable and
  drawn as the console draws them, with no wait. Before, Aurora read the movie's buffer after the worker had written
  the next picture. My first fix (2373d141, then 4cb2490a) waited for Aurora instead. That cost true frames at the
  countdown and showed the picture a frame early: it was published as 4cb2490a, and 47046711 replaces it.
- **An Aurora note** (causes found since: gfx/README.md "Catch-ups in the paced menu demo"): Aurora's catch-up decodes a frame without drawing it when 3 frames
  wait behind it, so that frame is never shown. The runs above had catch-ups at copies 11-13, at the start (3 of 8
  start-check runs), and at copies 3109-3114, the Garage's swap, in one run on a busy PC. `frames_drawn` then stays
  behind `frames_in` for the rest of the run: a wait for "every frame drawn" needs an escape (gfx_aurora_wait's
  "still" rule). That missing frame stopped 2038fc36's start check. To reproduce: the publish start check (menu ->
  Garage twice -> Solo race, 5400 frames paced), grep `catch-up:` in its log.
- **Not started:** results_preload/results_load/mode_story as rule rows (m93's heap), and the +6.7% null-check step
  cost (the generator-side form above).
- Tools (scratchpad nativeexact4): build.sh NAME, checks2.sh TAG OLD NEW (traces, wincheck plain/practice/AX),
  sc.sh NAME EXEDIR (publish-dev's start check, replicated; GFX_PACE_LOG into pace.csv), pace.py (the frame
  intervals of the menu and of the countdown, and Aurora's pace lines).

## nativeexact5: short calls done, the frame routine's preloads, the null-check cost (2026-11-14, native/exact5)

- **Short calls: none left unproven** (4d9c0338). Site rows pass what the asm computes or forwards:
  fn_1_92554 -> fn_1_548EC (fn_1_5448C's result, left in r3), fn_1_50164 -> fn_1_50190 (the packet in r3, f1..f6 =
  a, b, c, c, d, d), fn_1_72714 -> fn_1_727BC (slot, subregion), fn_1_729F8 -> fn_1_77200 (the object, r3 at the
  jump table's bctr). In arity-known.tsv: fn_800549F0 <- fn_8004A5F4 is harmless (cvFsAddDev fn_80055304 is called
  only by fn_8004EC34, for the MFS interface 0x801324F0 and the DVD one 0x80132260; their +0x1C handlers fn_8005A060
  and fn_80055D94 read only r3). fn_1_408E8 <- fn_1_2F294 is unreached (.bss 0x25C40 is stored only 0; 0 in every
  recomp dump). The arity count went from 38 flagged to 34, and every one of the 34 is a known row with its reason.
- **The frame routine's preloads and the results screen's loads** (5f24ed57; sim_rules_preload.c,
  rule-sites-preload.tsv). mode_story, results_preload and monitors_preload are C that app_step.c calls in sites.py's
  `frame` order (mines, mode, story, results, monitors). results_load works in two parts: the rows mark fn_1_3B11C's three
  fn_1_48004 calls, and fn_1_47AD4's row unpacks a preloaded group from memory and then joins the function's own tail at
  0x47D58. Checked with scratchpad nativeexact5/heap.py (OSAlloc's heaps of two RAM dumps) and win.py (PRELOAD,
  MONITORS):
  - Heaps 1..5 are equal to the recomp's on m93 (step 300) and on m102 (steps 1231 and 5100, the results screen with
    3 loads served). Before, the main heap was 0x47DA0 + 0x19040 off.
  - The PRELOAD and MONITORS words are equal on m0p1, m27, r4 and m102.
  - The three groups' unpacked pictures are equal.
  - m102 to its results screen, with --exact against the build before: 5991 picture sums and 10 shots equal.
  - m93 and m96 (mode races) do not have room for the results' files (state 3, as in the recomp), so their results
    screens read the disc as before.
- **Still different: heap 0** (0x80574C20, 0x20000 bytes). The recomp takes 24 blocks there in every race. Their sizes
  repeat three times (0x1C20, 0x1F80, 0x24A0, 0x700, 0x280, 0x1x0), then come 3 x 0xF20, 0x1BA0, 0x39A0 and 0x2FA0.
  The blocks hold small floats and ints that look like a sound effect's tables (reverb/delay). Native takes none.
  First lead: the allocator hook at 0x801A6D0C (class 8 below) and the AX effects' set-up.
- **Recomp image note.** mode_story's "loaded" word is MODE_HUD+8, which is also MODE_HUD_RANK (rank hidden). The
  native rule copies it as it is. The core writes the word at each frame's drawing, so the effect depends on the order
  within a frame. Worth a look on the recomp's side.
- **The null-check cost: the shadow form does not help.** I tried the "Guest 0" section's generator form: a shadow
  `portable_nzl[w]_p = SIM_NZ[W](p)` is declared after the local and set again after each assignment, and reads go
  through the shadow. It applied to locals whose every assignment's value is unused and that are read through more often
  than they are assigned: 3434 shadows in 716 units. The demo's trace and states were equal. The time did not change
  (APP_STEP_TIME, race.win seed 1, three pairs back to back, medians): 340.0/340.2/340.0 us before, 339.7/340.0/340.7
  us with the shadows. Not kept. The scratchpad's nativeexact5/memrule-nzl.py has it.
  What is left in the tree: 6777 SIM_NZ, 6135 SIM_NZW, and 1583 parameter entry checks. The next step needs a
  profile (no perf in WSL here), not another guess.
- **Sweep** (5f24ed57, Linux, each replay's own checksums): 16 replays beyond the test set had 0 steps differing.
  They were m6, m11, m18 and m28 (the owner's 0.6.1 try folders), five akc-study replays (m21, m24, two m33, m27),
  m32-P1 and c17a (rbcore), m106 and ordeal-try1 (owncorr), lv2-watcher (tvdirector), and m14, m16, m24 (t061d), f2-v010,
  practice-24a01485 and r4d. One replay could not be played: 20261105-204549-m33 (v061-release-try1). Its game mode
  has a setup word this build does not know (45), so the core refuses the mode and the start falls to OSLinkFixed. That
  is a mode-API gap, not an exactness one.

## nativeexact6: setup word 45, heap 0, the stage 2 gate (2026-11-14, native/exact6)

- **v061-release-try1/20261105-204549-m33 stays unplayable, as in the recomp.** Setup word 45 was `start_together`.
  It was removed on 2026-11-06 (protocol bf1e307, "never released"): `start_gap 0` took its place, and the id stays
  unused. The owner said on 11-06 that unreleased words get no compatibility. The replay
  was recorded by an unreleased try build. The recomp refuses it too: its core is the same code (files_mode.cpp), and
  the runner says "the race could not be set up from ..." and exits 2. Natively, the start used to fall through to the
  plain boot and stop on a MISSING OSLinkFixed (exit 71). Now it stops as the recomp's adapter does
  (app_core_race_refused, app_main.c: "piconet-native: the race could not be set up from FILE", exit 2; 1d6c226b).
- **Heap 0 (0x80574C20) is equal now, with the game's echo and reverb.** Its blocks are the AX effects' lines:
  aux A's high-quality reverb (lbl_80193680) and aux B's delay (lbl_801932A8). Chain:
  - The title's set-up (fze.title.rel fn_8_BE4) ends with the mode's sound start fn_1_A1340 -> fn_1_A0680 ->
    fn_1_A0D7C. For the title's mode 10 (and mode 7) that loads /snd/normal_se/PACK0.bin into the sound driver's slot
    0. No mode's exit unloads it (fn_1_A116C has no case for 7 or 10), so on the console and in the recomp it stays
    loaded into every race. The race's PACK1 goes into slot 1 after it (0x804C5760).
  - At the race, the effect set-up fn_8006331C looks for the group's pack. With PACK0 loaded it finds its record,
    takes the blocks in heap 0 (fn_80024308, fn_80025C28) and registers the callbacks. State +0x470 reads
    `01 03 00 00`: ReverbHi and delay, group 0.
  - The native program never ran the title (app_direct.c takes its request), so PACK0 was never loaded, no effect was
    set up, heap 0 stayed empty, and native races had no reverb and no delay.
  What changed:
  - app_direct.c, app_mode_hook: the title's sound start, fn_1_A1340 with .bss 0x960 set to MD_TITLE for the call
    (the recomp's boot runs the real title, direct.py). The word is put back after.
  - app-sites.tsv, fn_1_A0680: the sound start waits twice on 0x6EAA4, which the AX callback fn_1_9FF58 clears. On
    the console the AI's 5 ms interrupt runs that while the loop spins. Natively the AI ticks come from the frame loop,
    so the wait ran out its 100 ms and the time-out's reset fn_1_A04C4 cleared the pack table just loaded (the
    driver's area at 0x804B5760; the effect set-up then read a zero record, chose the standard reverb with no lines and
    faulted at guest 0). The loop now runs the AI tick itself (app_sound_tick), the interrupt the console would take.
  - site-overrides.tsv, fn_1_9FE74: the effects' allocator (AXFXSetHooks' alloc, stored by fn_80025D50) returns a
    pointer; three callers store it as one. Returned as the u32 block address, a delay line held 0x80574C40 as a host
    pointer outside the arena (MEMORY RULE BROKEN in fn_80023684).
  - site-overrides.tsv, fn_80020FA4: the aux callbacks' contexts as `void *` (they were u32: a host pointer outside the
    arena).
  - sim_mem.h, SIM_AT: a pointer below SIM_LOW is NULL plus k (fn_80064FDC's `(u8 *)(slot << 4)` + base, slot 0):
    the sum takes the arena's high half, as on the console.
  - sim/sim_axfx.c: fn_80023B70, fn_80023D00, fn_800248D4, fn_80024E6C and fn_80025004, the reverbs' and chorus'
    paired-single routines that the decomp has only as assembly: register-for-register C, each marked with its
    address (the precedent of gfx_asm.c and sim_imgdec.c). Checked against the assembly on generated inputs (scratchpad
    nativeexact6/axfx: axfxcheck.py, sidebyside.py, shapes.py: equal on all five). nax/fx.c agrees with them.
  Proof:
  - Heap 0 against the recomp's dumps: m93h300 26 used cells and the free cell equal; m102h5100 the same.
  - At m93 step 300: +0x470 equal (`01 03`), the second reverb block (lbl_801934A0) equal, the aux callbacks and their
    contexts equal. The reverb's and the delay's own words differ only in the lines' read and write positions and
    the filter state. Those follow the sound's 5 ms frames since the boot, and the native boot has fewer of them (no
    title). The same goes for the lines' samples.
  - The reverb is fed only by aux A. At step 300 aux A's input is silent in both (the race's sounds there go to aux B,
    the delay; the recomp's reverb lines still hold the title's tail). At the replay's end both have sound in the reverb's
    lines: of the first 0xD000 bytes of heap 0, 13236 of 13312 words are non-zero in each.
  - Sound against the recomp's DSP dump (DumpAudio, m93, 167 s, nax_wavcmp): the race's level was 3.0 dB under the
    recomp's and is 1.4 dB under now; in the 5 s after the start, 8.8 dB under before (no echo) and 1.0 dB now. The
    output is not sample-equal, for a reason not in this change: the native AI runs at 32000 Hz (200 frames to 59.94
    fields), the recomp's at 32028 Hz. The 1.4 dB left over is not explained yet; the recomp counts 130801 sound
    commands through its mute.py sites, and the native has none of those sites (0).
  - Race traces: the 9 test replays equal to the build before (byte for byte), and to the recomp where it has traces.
- **Stage 2's gate runs again** (a691a948). The sim set's tree had stopped generating, for three reasons:
  - Rows of units outside the sim set (56: the drawing's, from stage 0's table and rule-sites-picture/preload) were
    "rows that matched no file". [stage0] portable.py now lets them pass when the tree is the sim set alone, if the
    row names a known unit. The presentation tree still applies and checks every one.
  - 87 class-fix rows in units of the sim set (arity, guest addresses, va_info, void wrappers) were in app-sites.tsv,
    so the sim's tree flagged their calls. They moved to stage 0's site-overrides.tsv. The native program's tree is
    byte-identical (src/ of both trees diffed).
  - sim_rules_picture.c defined sim_rule_race_on a second time. mklink.py now stubs a game function the sim's own C
    calls when the sim tree lacks it (sim_rules_hud.c's fn_1_4962C). sim_sdk.c answers the scheduler pair, thread
    priority, resume, suspend and wake-up as app_os.c does (CRI's ADX lock at the race's end music, now in the sim set).
  Result (simrun vs the recomp's traces, whole recordings, rule-sites-preload.tsv in): f2 2930, story37 2783,
  story38 5750, story41 2253, m102 5137, the Death Race 2126 and the rolling start 3667 steps, 0 differing. Scratchpad
  nativeexact6/gates.sh N (the sim-only tree and library into gate/sN, sbN) and gate.sh N (the native program's tree,
  for comparison: its simrun stops at app crossings).
- **Pacing (main's question, rbperf b7).** b12b6a52 paces as ce82aec9 does. A Windows hidden window (wincheck
  --paced) gives 16.68 ms medians for the demo and f2. A Linux muted run with no window is unpaced in both
  (app_window_frame's rule since a261636b/8535c31a): the demo's 900 frames took 3.78 s on ce82aec9 and 3.77 s on
  b12b6a52.
- **A mode race's results screen from memory, equal to the recomp's** (item 4, no code change). The race: m0p1 with
  the textmode mode (scratchpad nativeexact6/lf/mm-textmode.json, practice, solo, 30 seats, autopilot), the recomp
  recorded locally (D:\FZero\nativeexact-rc\nx6-mmtext, dump at step 5100; no live servers). Natively (3f10a8e3,
  Linux, 6050 frames: the trace's last step is 5100):
  - the trace is equal to the recomp's over all 6051 steps (7000 frames: through the results screen);
  - the preload words (.win 0x10F10) are equal: state 2 (loaded), the results screen's three files 0x97, 0x99 and
    0x65 at 0x814CA3A0, 0x81525BE0 and 0x8153F820, 3 loads served from memory; the monitors' words and the mode
    flags are equal too;
  - heaps 0 to 5 are equal cell for cell (with the reverb fix, heap 0 too).

## nativesound: the race's sound against the recomp's (2026-11-15, native/sound)

What players hear in a race now matches the recomp's DSP dump (Dolphin's DSP HLE, which nax follows) in level and
spectrum. It is not sample-equal; what remains is at the end.
- **The AI's clock** (1bf0dcb5): Dolphin's rates. The AID interrupt comes every 2,427,840 CPU ticks (20 DMA blocks of
  121,392) against a VI field of 8,108,100, so there are 3.3396 lists a field at 32028.47 Hz (app_sound.c,
  app_sound_field). Before, native ran 200 lists a second (32000 Hz). The WAV, the fifo's input rate and the voice
  log use the same rate.
- **The race's sound commands** (c1ef405a). The sound.c functions the step and the frame call are taken into the app
  closure, and fn_80067344 is in the tree (simset.py APP_TAKE_FUNCTIONS). mute.py's and othersound.py's routines are
  rule rows (rule-sites-mute.tsv, rule-sites-othersound.tsv).
- **The machine sounds' pool** (0e7eb599). fn_1_A4268's .bss pool objects (fzgx_pool_obj_sound_*) were host statics,
  so sound_enabled read 0. App-sites rows rename them to lbl_1_bss_6EA98__<offset>. This brought back the ride loops
  (00999702, 57 starts on m93) and the 009DB952/009F8092 pair.
- **OS_TIMER_CLOCK** (7cff9fcf). The bus clock read through a macro inside a macro was read byte-swapped
  (memory-problems.tsv "load not located", 9 units; 0 now). The worst effect was in the sound driver's milliseconds
  per list (fn_80067974): its timers and sequences ran at a 17th of their speed, and the sequence callback
  fn_1_A04AC, which arms the final lap's music switch (fn_1_A24CC), never came. Stage 0 rows spell the uses as
  (OS_BUS_CLOCK / 4).
- **The interrupt's own time** (72aaef12). While app_sound_field runs a list, OSGetTick and OSGetTime read that
  interrupt's time (app_time_at_interrupt), so each list is about 5 ms after the last, not 17, 0, 0. On m102 the final
  lap's switch now comes at list 15892 against the recomp's 15895 (it was 15695 with the per-field clock).
- **Results** (native 72aaef12-equivalent s9/s11 against ns-m93v and ns-m102v; nax_wavcmp, axt/spec.c):

  | | m93 | m102 |
  |---|---|---|
  | level | -15.86 against -15.85 dBFS (-0.013 dB) | -16.48 against -16.46 (-0.020 dB) |
  | third-octave bands | all within 0.16 dB | all within 0.16 dB |
  | voice starts | 1517 against 1513; 1486 matched within 2 lists (1066 in the same list, 418 one list later than the recomp) | 358 against 358; 348 matched |
  | sound commands | 130795 against 130801 | 55163 against 55167 |

  Race traces stay byte-equal (all 9 test replays, the 4 Windows traces, AX --exact).
- **What remains (why it is not sample-equal):**
  - About 28% of sounds start one list later than in the recomp. Dolphin runs the game's work partway through a
    field, at a CPU time that varies. Native runs it all before the field's interrupts. Matching this would need the
    CPU's timing.
  - The race music starts 6 lists (30 ms) early natively (m93: 4731 against 4737; m102: 4674 against 4680). The ADX
    stream starts once its disc reads are in, and native has no model of Dolphin's DVD timing. So the music and the
    effects can't both be aligned at one lag: per 5 s, the correlation is 0.4-0.6 at the effects' lag.
  - A recycled voice's first list keeps the last sound's mix: mix differences at start, at envelope 0, so silent.
  - The first ~15 s differ because the boot has no title.
  - The recomp is not deterministic: two recomp runs of m93 are sample-equal only for the first 104 s.
- **Set aside:** a port of banners.py and the mode banners' sounds (sim_rules_banners.c, rule-sites-banners.tsv,
  sim_rules_mode.c sim_rule_mode_banners) is in `git stash` ("nativesound: banners and mode banners port
  (unproven)"). It is faithful to the image routines, but neither m93 nor m102 triggers it (+1 command on m93), so
  it is unproven against the recomp.
- **Menu catch-ups (main's question):** cb610926 and c1ef405a pace the same. Muted, paced, menu, 900 frames, two
  runs each: median 16.68 ms and 730-734 of 791 drawn for both, with catch-ups at the same copies (31-35, 80-83,
  129-131, 179-180). The AI clock does not cause them; with --mute no device opens and the frames follow the clock.
- Tools (scratchpad nativesound): build.sh, nrun.sh (AXLOG=1: the voice log), axt/axstarts, match.py (starts
  matched by sample and list), vtrace (one voice's mix by list), spec.c (spectrum and lag per 5 s), rall.sh,
  checks.sh.

## What the generator does wrong here (stage 0)

Each was met at run time and worked around with a row of `app-sites.tsv`; each is a class, not a site:

1. **An aggregate passed by value where the definition takes a pointer.** MWCC passes a struct argument by a pointer
   to a copy; the decomp declares `fn_800725DC(Color4)` in callers and defines `fn_800725DC(u32 *)`. Natively the
   caller passes the bytes in a register and the callee dereferences them (fault at 0xFFFFFFFF).
2. **A function cast to an integer or a data pointer.** `(u32)fn` passed to a `void *` parameter becomes
   `SIM_P(void, SIM_FA(fn))` (a host pointer into the arena at the code address; the callee's `SIM_FA` of it has no
   row); `(void *)fn` passed to a `u32` parameter becomes `SIM_A((void *)fn)` (a host pointer outside the window).
   Both must be the function's retail address (`SIM_FA`). The rows write `SIM_FA(fn)` themselves.
3. **A unit's own prototype of a stage 1 intrinsic** (`extern int __cntlzw(unsigned int)`) conflicts with
   `ppc_ops.h` once renamed (fn_80005660 did not compile).
4. **Integer division by zero traps on x86-64** and not on the Gekko (`divw` gives an undefined value). Met in the
   IPL font decoder over a zero header; the program reports the trap's pc (`on_fpe`). Natively every `/` and `%` on
   32-bit integers that retail does with `divw`/`divwu` needs stage 1's helper, or a proof the divisor is not 0.
5. The camera start `fn_1_8D08`: a pass removes its body (`no longer defines`); left out of the set.
6. **Missing arguments the asm passes on in registers** (arity): OSRestoreInterrupts without its level (interrupts
   stayed off, the draw-done wait timed out into OSResetSystem), OSAllocFromHeap without its size, the sound
   start's command list. tools/arity.py lists direct calls with fewer arguments than the definition. Since 7d8e7851 the
   generator follows them (portable/arity.py, tables/arity.tsv): 20 pass the caller's untouched parameter, 85 need
   nothing, 60 are listed in portable/arity-known.tsv with what the asm holds there (a new one stops the generator).
7. **Void wrappers whose result is used** (a tail call keeps r3 to the blr): archive.c's fn_1_12ADA0/fn_1_12AC00,
   mdlload's, a bare `blr` (fn_80008E30 returns its argument: the intro's length came out 0).
8. **Guest addresses where the callee takes a host pointer**: indirect calls typed with u32 parameters (the load
   queue's call command, CRI's cvFs/SJ interfaces: ReqRd, Close, StopTr, GetNumData), hooks returning guest
   addresses called as returning `void *` (the allocator hook 0x801A6D0C), `(char *)offset + (int)base` sums.
9. **Strings passed to sprintf as integers** (`%s` with a u32 from the names table, `(s32)ptr`): app_libc.c wraps
   sprintf and reads guest-range `%s` arguments as guest addresses. CodeWarrior's `__builtin_va_info` has no host
   form: the game's printf-likes use the host's vsnprintf (rows).
10. **Decomp switch cases off the asm's jump table** (fn_1_106DB4: cases from 2 on one early).
11. **Host pointers in words the game reads as code addresses**: a local array of function pointers (fn_1_52968),
    a callback parameter typed `void *` (fn_1_835E0), `void **` interface tables called through casts (SJ).

12. **Locals the retail code keeps contiguous, declared apart** (fn_1_48D80's quad: one array read off one pointer),
    **locals declared shorter than the SDK struct** (DVDFileInfo is 0x3C; fn_1_EE44's rotation; FontViewport's
    pad): writes past the local. A `-fstack-protector-all` tree (XCF in rt2.sh) names the function.
13. **Guest words passed where the callee takes a pointer, and indirect calls without the r3 the asm passes**
    (fn_80041BF8's callback, fn_1_3A330's mode hook): rows cast through `(void *)` with the argument.
14. **A void function declared to return u32** keeps its last call's r3: fn_8006F9A4 did not compile (35 units do
    not); **an undeclared memset** returned the local's host address cut to 32 bits (fn_1_6D6A8).
15. **Declarations whose float/double or narrow-integer types differ from the definition's** (fixed in the generator,
    memrule.width_edits, 45de6b5a): a float passed where the definition reads a double (fn_80088624's fn_80087E80),
    a double result read as an integer (fn_80088578, log10, was generated `unsigned int`), a u8/s8/u16 result read
    as s32 (fn_1_ABAC's fn_1_40BB4: the camera's view word 221 on Linux, the host leaves upper bits). The declaration
    takes the definition's type; ~970 units change in the app tree, 481 in the sim tree; the gate stays at 0.

16. **Calls clang cannot type** (a site row changed the argument count, the prototype kept the decomp's): their
    operands were left in host order (fn_8006EFB4's camera angle, m102 step 1231). Fixed in the memory rule;
    portable/recovery-known.tsv lists each, a new one stops the generator (portable/README.md, per-site overrides).

## Arena and ARAM (for stage 2, which owns the arena)

- ARAM is **not** in the arena: 16 MiB of its own (`app_aram`), console byte order, as the mixer reads it. No step
  reads ARAM; the undo log never needs it.
- The program commits one more part in the window: the hardware registers' page **0xCC000000..0xCC010000**, a sink
  for the game's direct register accesses and the write-gather pipe at 0xCC008000 (the null renderer leaves it
  unread; stage 3b takes the pipe's stream from there). Stage 2's `sim_arena.h` could own it as a part.
- The machine table's mapping (0x23800000) is filled when the game protects it (`fn_800075AC`), then read only,
  as `sim_arena.c` does from a snapshot.

## Two races at once: the course switch behind the menu (course-switch, 2026-11-15)

The owner: while the demo changes course, run the next race beside the shown one, then orbit the followed machine
once and fade to the new race, as the Garage's way in does; the music fades as now. Today the game's own fade runs,
then its loader takes the game thread for about 110 fields and the overlay draws nothing (menu/README.md, "The menu
over a course switch"). The design below is made to be reused for any race start (Solo, online): a second game
loads in the background while the shown one keeps running.

### (a) The design note, with numbers

**Measured** (Linux, headless, the null renderer, `APP_FIELD_CPU=FILE`: the game thread's own CPU time a field;
the machine under other agents' load, load average 24 on 16 threads, so these are upper bounds):

| part | fields | game thread CPU |
|---|---|---|
| the boot to the first title request (main.dol's init, _prolog, the title's set-up) | 7 | 25-100 ms |
| a course switch's loader (fn_1_3F75C, one step a field) | 110 | 267-479 ms |
| ... of which its two heaviest fields (the set-up's disc reads: app_disc_read, DVDFastOpen's name search) | 2 | 90-150 ms + 65-97 ms |
| ... the other 108 fields | 108 | under 5 ms each, most under 1 |
| a demo race's shown field with the menu | 1 | median 3.4 ms, p99 14.8 ms |

So the load itself is about 0.3-0.5 s of work (the owner's 1.8 s gap is the loader's fields unpaced plus the
renderer's first frame of the new course). Spread over the shown race's spare time (16.7 ms a field at 60 Hz minus
its own 3-5 ms), it takes some 30-50 fields: well under a second. The two heavy fields must be cut into pieces: the
background game gives the thread back inside its disc reads (each read, and every 1 MiB of a long one), so no piece is
longer than a read of 1 MiB.

**Memory per extra race:** the arena's committed parts, 41.8 MiB (main memory 24 MiB, presentation 16 MiB, the sim's
stack 1 MiB, the locked cache's window 256 KiB, the data window 384 KiB, the hardware page, the low page, the machine
table's view), ARAM 16 MiB (`app_aram`), and the host's per-race state (below), under 1 MiB, plus one sound mixer
(nax, its delay lines). About 58 MiB in all, for the few seconds the two exist (the old race is freed at the switch).

**One rule makes two races possible:** every game memory access goes through `ppc_mem_bias`, so a second arena is a
second 4 GiB window (sim_arena_open) and switching races is switching the bias. Two windows live side by side (a
second bias, not a remapping of one window): the shown race's pages are never touched, so the core's undo log and
its page guard (high refresh) are left as they are.

**What else a race owns (host state) and how each gets its second copy:**
- *The host's statics the game's run reads and writes* (the OS's clock, alarms, interrupts and threads, VI, DVD,
  AR/ARQ, AI, the DSP mail and the mixer pointer, CRI's server threads, the card's calls, the module loader, the fresh
  boot's copies, the demo and step words, the GX devices: FIFO, PE tokens, the pipe; the sim's rule state, main.rel's
  section table; and the tree's own host globals, about 50 KiB: the decomp's globals with no retail address (gFiles,
  gCard*, ghost*, view_*, fzgx_bss_*) and the generator's cached string-pool pointers SIM_STR_AT, which hold a host
  pointer into the window): all are placed in one linker section, "the race's host state". A race keeps its own copy
  of it; switching races copies the section out and the other's in (a memcpy, about 1 MiB). The tree's units get
  it from one line in the generator's portable.h (`#pragma clang section`); the host's files mark their per-race
  statics. Everything else is the process's, shared: the window, input, the menu, Aurora and the stream sink, the
  sound device and its FIFO, the core.
- *Heap buffers of a race:* ARAM, the nax mixer (and its effects' lines), the CRI file buffer, the fresh boot's
  copies: their pointers sit in the section, so each race has its own; the old race's are freed with it.
- *Aurora's textures, models and pipelines:* Aurora reads textures and arrays from one main-memory pointer given at
  its start, when it decodes a frame. The background race hands Aurora nothing (its GX stream is dropped at the pipe:
  "the background race draws nothing"). At the switch a new host command in the stream, after the old race's last
  frame, tells Aurora where main memory is from there on (GX_AURORA_RAM_BASE, an Aurora change on aurora/live), then
  "all of main memory written" (GX_AURORA_MEM_WRITTEN), so every texture is hashed again. Without that Aurora the
  course switch stays the game's own. The new course's pipelines are named ahead (gfx_pipelines_ahead) when its load
  starts, as the first course's are. The native display-list cache is emptied at the switch.
- *The sound voices:* the background race has its own mixer; its output is dropped (never sent to the FIFO), so it is
  silent whatever its voices do. At the switch the old race's output has faded out (the race-sounds gate's ramp over
  the orbit) and the new one's fades in.
- *The card layer:* the background boot reads the card as any boot does (read only; the progression is the
  player's); its calls' callbacks are its own (app_card.c's pending list is per race).
- *DVD reads:* the disc reader (app_the_disc) is the process's and read only; each race's open files and bounce
  buffer are its own.
- *The menu's pointers into game memory:* the menu's own things (atlas, Garage stand, emblems, swap stack, thumbnails)
  are in presentation memory (menu_pres.c), its own heap in the arena's presentation part: at the switch that part is
  copied into the new race's arena, so they stay where they are. The game's objects the menu reads (the followed
  machine, CAR_COMMON, the followed seat's repaint) are found again after the switch, as after today's loader.
  What the menu loaded *into the race's tables* (the Garage's models in the archive table, the live swap's car
  object, the emblems' shells and task) is given back just before the cut in the old race (`app_races_leaving`;
  menu/README.md "The choice kept"), and the next race is set up from the shown race's race block (copied in when its
  load begins), as the game's own switch sets it up from the one block.
- *High refresh:* the core's run-ahead and its poses act on the shown race only: the background race never calls the
  core (no session, no run-ahead, no step site). At the switch the core is told the race changed as at a course
  switch today (its poses start again from the new race's first true view).

**The background race is a fresh boot.** The background race cannot be a copy of the running one: the copy's sim stack
would hold host pointers into the old window. It boots from the disc into its own arena, on its own sim stack, from
the same host state the first boot started from (the race's host state as it was just before the boot, kept), with
the data window the core wrote then. Everything the process does once is left out of that boot (Aurora's start, the
window, the sound device, the menu's start, the core). It runs to its first title request and waits there: a ready
fresh boot, as every Piconet race wants (app_fresh.c makes later races look like one; this one is one). When the
shown demo race reaches its end (and only when not driving and DRIVE_GRACE has passed), the background race sets up
the next course and loads, then waits at its gate (the first field of its race).

**Time slicing on the game thread.** The two races are two coroutines on the one game thread: a small context switch
(the callee-saved registers and the stack pointer; on Windows the TEB's stack bounds too) between the two sim stacks.
In the shown race's field wait (app_frame), before the pace, the background race runs until its own field wait or
until a slice of the frame's spare time is used, giving the thread back at its disc reads. No worker thread: the
game's code and the host modules are written for one thread, and a per-thread memory base would cost every access.

**Drive mode:** the switch is asked by the same rule as today (never while driving, DRIVE_GRACE after it); the
background race may finish loading meanwhile and waits.

**Exactness:** Solo and online races run as before on the shown race; a background race is made only under the
demo and dropped when a race from the menu starts. A race after a seamless switch runs on a race that was a fresh
boot: its trace and states must equal a launch file's with APP_RACE_SEED fixed (checked at the end).

**Stages:** (b) two arenas, the background boot and load, the switch as a plain cut; (c) the orbit (the Garage's
sweep keyframes around the followed machine) and the crossfade (the old race's last picture kept, menu_gx_picture_keep,
and laid over the new race at a falling alpha as menu_gx_scene_end lays the race over the room).

### (b) Two arenas, the background load, the cut (done)

`app_races.c` (two races on the game thread), `sim_inst.h` / `sim_arena.c` (the race's host state, 145 KB, and the
coroutine switch; on Windows the state's ranges are read from the PE's `.pins*` sections, lld-link splitting them),
the background race's isolation in gfx (`gfx_background`), sound, pads and the core's entry points, and the cut
(`gfx_move_ram`: GX_AURORA_RAM_BASE, then all of main memory written; the old race freed once Aurora has drawn past
the frames counted at the cut; since the retire queue, `gfx_retire` frees it once Aurora reports it has decoded past its fence: freed at once it faulted, Aurora still decoding its frames).
Aurora: branch aurora/course-switch off aurora/live (`~/projects/aurora-cs`): GX_AURORA_RAM_BASE moves its main memory
(AURORA_FEATURE_RAM_BASE; without it the switch stays the game's own), and its kept EFB copies follow (their keys are
host addresses). The background race's host work (disc reads, the boot's SHA-1 and LZ, app_fresh's copy of the boot's
state) runs on an I/O thread (`app_disc_work`, `app_races_off`) while the race gives the thread back: with the work on
the game thread, slices ran to 27 ms (the reads of D:, a boot field). The DVD's current directory is the race's own.

**Measured** (Windows, RTX, wincheck, the menu over the demo, 400-frame demo races; `APP_RACES_LOG=1`,
`APP_FRAME_TIMES` gains `races_us`, the frame's slice):
- a background race: 7 fields to its title request (14-38 ms of slices), 118 fields to its gate, 150-390 ms of slices
  over 20-65 frames, 0.36-1.07 s from its making to ready; the longest slice 8-17 ms (budget 10.5 ms less the frame's
  work, at most 8 ms; a guest stretch between two host calls is not cut)
- paced runs (2000 frames, 3-4 cuts): frames holding a slice are late no more often than the others (7 of 189 over
  16.7 ms of work against 44 of 1699, cs-p4); the window's watch (APP_WATCH_MS=100) quiet but the start's two;
  catch-ups: none in most runs; after a cut to a course Aurora has not drawn yet, up to 5 (its textures decoded at
  their first draws, the work the game's own switch does under its black fields)
- memory: Windows commit 1430-1600 MiB after the frees (Aurora's caches with it), about +55 MiB while two races
  exist; Linux headless resident 93 -> 138 MiB over 9 cuts, levelling off
- exactness (Windows, headless; scratchpad cs/solo.sh): a Solo race from the menu after a seamless cut equals its
  launch text run from a file in a fresh process over 600 steps (trace and states); the launch-file start equals
  menu-dev's build (851 steps); the first demo race equals menu-dev's up to its end (330 steps)
- high refresh (`--hfr 240`, paced): two cuts, no catch-ups, no faults; the core is never called by the background race

### (c) The circle and the blend (done)

`menu.c` ("the course switch behind the menu"): when the next race is ready and the demo's end is reached (never
while driving, DRIVE_GRACE after it), the menu's camera circles the followed machine once with the Garage's sweep
(`garage.sweep_s` 1.1 s, its easing). Only the race's view turns (the eye and target in camera_make): the pages
stay. At the sweep's blend start (`garage.blend` 0.38) the old race's picture is kept (`menu_gx_fade_keep`, a key in
presentation memory of its own) and laid whole over the next frame, and the cut comes at that frame's end (a copy
made in the cut's own frame came over black). The new race's pictures come up from under it over the blend (0.26 s),
the circle going on around the new race's machine. The sound: the old race's output fades to nothing over the circle
to the cut and the new one's back over the rest (`app_sound_fade`, the process's output level; at 1 the sound is
untouched). On the title page (the game's TV camera) and the Garage the circle is left out and the pictures blend
alone. Hooks: `app_races_show_*` (app_menu.c sets them to `menu_course_switch_*`); `app_races_want_cut` from the
demo's step. Known: the new race begins at its gate with the game's own fade from black, so the old picture blends
into a dark race that then comes up; the menu's words move a few pixels at the cut (the new machine's frame).

**Landed** with native/dev 700449bd merged (camera_now is native/dev's: the page camera and the chat sidebar's shift;
the circle turns only camera_make's eye and target), checked again on the merged build (wincheck lockstep through two
cuts; solo.sh: 600 steps equal), and published to menu-dev with the runtime D:\FZero\course-switch-rt (its
aurora-present.dll built from aurora/course-switch 1cd840f = aurora/live 6b4bcab and the two commits above; the other
DLLs and the pipeline seeds menu-dev's).

### (d) Each race its own object, and the Garage its own (design)

The crashes of state outliving its race (the card task in heap 1, the Garage's archives freed through the wrong
table), and the plan that ends them, are in README-instances.md: a race instance object, a Garage instance with its
own arena whose models live in a shared presentation part, handles with owners, the teardown contract, and the stages.

### (e) What a race does once while in the background (native/demopool, 2026-11-15)

Two faults after the cut, each from something the next race did once while it ran in the background:
- **The machines' shadows** (the owner's screenshot: a large blocky dark patch on the road under and behind the
  followed machine). A machine's drop shadow is a 64x64 silhouette the game draws into the EFB and copies to its
  shadow record's texture *once*, in its first drawing (fn_1_568F8, CarShadowPreRend: the record's +4 bit 0 says
  drawn; facts CAR_SHADOWS). The background race's first drawing reaches no renderer, so Aurora never had the copy
  and read the texture from main memory no copy ever wrote. `app_races_hold_gate`, once the race is shown, clears
  that bit in every record (`shown_shadows_again`): the game's own task draws the silhouettes again in the first
  shown drawing. The log says how many records were drawn in the background.
- **The title's music under the main page.** The menu's asks (the title's or the course's music, the TV or the chase
  camera: `sim_demo_music`, `sim_demo_camera`) were per-race state (SIM_INST), so the background race kept the ask
  its host state was copied from at the first boot (the title view's): its set-up started the title's music
  (fn_8_784's fn_1_A1588), heard at the cut until the menu's hand-over faded it out, and began under the TV camera
  until the menu switched it. The asks are the process's now: the background race is set up with the ask of the
  moment.

### (f) A host pointer kept across the cut (crash4, 2026-11-16)

The owner's online race on course 10 (menu-dev 1cdac22a) ended with the program gone at the results' hand-back, with
no line after "the race from the menu hands back to the title" (exit 70). Every race from the menu, Solo or online,
crashed this way once a cut had come before it: the demo picker's course, the lobby moving the demo to the voted
course, or the demo's own course change.
- **The cause.** menu_progress.c kept its record, block and keep buffers as host pointers (`sim_host(pres_take(..))`),
  taken at the menu's start with the bias of the arena running then. The presentation part is one shared block, but
  each arena sees it through its own view at its own bias, and the cut frees the old race's arena with that view.
  Leaving the results starts the game's save. Its card mount (app_card.c `refresh` -> `progress_card_file` -> `seal`
  -> `block_in`) then wrote into the freed view: `memory fault (a write) at guest address 0x83DED8A0`, the keep's
  block, pc in VCRUNTIME140's memcpy. It came in with the course switch's two arenas (9be84e7e, 2026-11-15), not with
  that night's builds.
- **The fix.** The record and the block, which the game's functions read and write (fn_1_F85A0, fn_1_F8918,
  fn_1_1563E8), stay in presentation memory as guest addresses, made host pointers at each use (`pfile`, `pwork`). The
  keep, ours alone, is host memory (malloc). Swept for others: the menu_gx images and block, the tuning panel's font,
  the Garage's scratch and swap stack, and progress's name scratch keep guest addresses already. menu_inputs.c's
  pictures and app_card.c's files are host memory. Nothing else keeps a host pointer into the part.
- **Why it said nothing.** The fault reporter (sim_os_win.c) compared the stack pointer with the first arena's bias,
  which the cut had freed. So it walked 16 KiB above the sim's stack pointer, past the committed stack, and faulted
  again inside the report. The second fault took the silent path (`sim_os_exit(70)` with no line). The reporter now
  says the code, pc and address in a first line before anything else. It walks only up to the thread's own stack top
  (the TEB's StackBase, or the sim's stack) and names a guest address against the arena running now (ppc_mem_bias). A
  fault inside the report, or a second thread's fault during it, is said in one line before exit 70. sim_os_posix.c
  takes the same bias, and says its line before the walk.
- **Checks** (Windows, hidden, lockstep, muted, a local server; scratchpad crash4): before the fix 1cdac22a died at
  the hand-back (exit 70, no line) online on course 10 after the lobby's cut and Solo after two demo cuts; with it,
  three online finishes after a cut and a Solo finish after two cuts went on to the demo.

## The live fade (native/livefade, Aurora aurora/livefade, 2026-11-16)

The owner: "the camera view gets locked exactly to whatever the view for the next track is, then the fade should happen
while both races are still running. Once the first race has completely faded away, then it should end." Before, the
fade laid a still of the old race's last picture over the new race (menu_gx_fade_keep / _lay).

- **The warm-up** (app_races.c FADE_WARM). When the switch may come (app_races_want_cut) and the coming race waits at its
  gate, the frame of it that drew its machines' shadow pictures (its first drawing, the frame it stopped in at its gate:
  kept by gfx_dev.c with the GX state it began under, s_lay_shadow) is sent once at the start of a shown frame as
  Aurora's layer 2 (GXAurora.h GX_AURORA_LAYER), whole, under its own GX state and its own main memory; the menu copies
  the EFB and clears it after (menu_gx_layer_keep). Aurora counts per layer frame its draws and the pipelines not made
  yet (aurora_present_layer_stats; layer 2's count is live: those still not made). The fade starts once that frame has
  decoded and every pipeline it asked for is made, or when the frame draws nothing, or after WARM_CAP_S (3 s); the log
  says which. Why that frame: the cut draws the shown race's shadow pictures again, and their pipelines not made held
  Aurora's render worker 150-270 ms at the cut (copy waits, pipeline_block) where no other course had made them. The
  race itself does not run meanwhile (exact: nothing of it changes).
- **The cut at the fade's start.** The menu keeps the old race's picture a frame before the cut (CW_LIVE_KEEP, then
  CW_LIVE_KEEPING: a copy made in the cut's own frame was not there over the new race's first picture), laid only if
  layer 1 is ever missing; the camera is the new race's from that frame (no circle), and the cut is as before
  (gfx_move_ram, app_core_cut: the core, run ahead and high refresh are the new race's) except that layer 1's GX state
  is first forked from the old race's (gfx_layer_fork) and the old race is not freed: R_FADING. No picture stands
  still: a race's frame goes to the GP at its next field's start (fn_8006FD1C, the FIFO's swap), so the old race runs
  its first fields before the new race's first frame draws (app_races_hold_gate, s_old_first: until its first frame past
  its last shown one is whole, three at most; two, 7-13 ms paced), so that frame lays it. Each of its frames is read by
  the GPU at its field's end (app_races_field_end: gfx_fifo_catch_up, as the shown race's before the menu draws), so the
  frame of its field at a shown frame's end is whole for the next shown frame.
  The shown race's shadow pictures drawn again after the cut (shown_shadows_again, 6 a frame) are not waited for in
  that first pass (gfx_copy_waits_off, GX_AURORA_LAYER_NO_COPY_WAIT) and drawn again, waited for, after the fade.
- **The fade** (FADE_LIVE, FADE_S 0.8 s, the amount 1 - smoothstep). Each shown frame the old race runs one field
  (live_frame: its step and its drawing, as a background race: no core, no menu, no pads, its demo switch asked never),
  its stream kept as layer 1 and sent at the next shown frame's start, over its own memory, from its own game camera:
  menu.c menu_layer_view writes the menu's last view of it (taken at the start, layer_take) into its chase record before
  the game culls and draws, carried along with the followed machine's place, and puts the record back after (the
  one-camera rule). Its HUD is hidden. The menu lays the copy over the new race at the amount (menu_gx_layer_lay). Under
  FADE_HALF (0.5) it is drawn at half resolution, under FADE_STOP (0.06) no more (its last picture laid on). Layer 1 is
  sent only once one of its frames with draws is whole (its first is the end of its last shown frame: laid, black). Its
  machines' shadow pictures stay its own: Aurora keeps its copies at its own keys through the fade as well as moving
  them to the new race (APP_OLD_SHADOWS=1: drawn again in its frames, the way before). At the end: R_DYING, freed once
  Aurora has drawn past it (free_dying), its kept copies dropped first (gfx_layer_drop, GX_AURORA_LAYER_DROP).
- **High refresh** (native/fadecam, Aurora aurora/fadecam, 2026-11-16). The old race gets its own run-ahead pictures
  between, as the shown one: the core takes its machines and camera at each of its field ends (app_races_field_end:
  runahead::TakeLayer, keyed by the layer frame that field ends, gfx_layer_frames(1) + 1: a frame goes to the GP at its
  next field's start), and at each shown frame's Redraw gives Aurora the layer's corrections per picture (LayerFor,
  gfx_redraw_layer_send, aurora_present_redraw_layer, AURORA_FEATURE_REDRAW_LAYER): the frame laid (app_races_layer_key)
  carried to the next one as BlendView / BlendPose do. Aurora classes layer 1's draws against the layer's own machines
  (redraw.cpp layer_class: LayerWorld, LayerMachine + i). Before, the layer was held at the true frame (its half-size pass
  taken as offscreen, every draw class None) while the shown race moved: at 240 the old world stood at 60 under a moving
  picture. Also fixed: a layer switch re-maps the viewport and scissor at the layer's scale (gx.cpp layer_switch), where
  the half-size layer was partly drawn at full size (a second, doubled machine); a pass is marked half-size from the
  layer's draws (mark_pass_layer_scale), not at the menu's copy. APP_LAYER_LOG=1: the layer's key and places per Redraw.
- **The fade's camera** (menu.c layer_step_camera, cam_rebase). What "match" means here: the shown race's drawn view
  leads; the old race's game camera, set in its step before it culls (the one-camera rule), is that view carried from
  the shown machine's frame (its drawn pose, +0x14C, made rigid) into the old race's followed machine's frame: the same
  turn and offset relative to the machine (scaled by their size ratio), the same field and lens shift. So the machine
  stays put on the screen and only the world crossfades (measured with the fade's camera log, removed by render1-vk145:
  the machine at the same view-space place in both races, e.g. 0.000 -0.522 -8.805 in both). The relative pose lags one
  frame (the old race steps before the shown race's view is made). At the cut the menu's follow state is carried into the
  new machine's frame (cam_rebase), so the shown camera does not jump, and the road camera's target is eased from the old
  race's road frame to the new one's over 0.5 s (menu_road_carry: a target that stepped took the tracker's rate up at once,
  0.3 degrees a frame at the cut; render1-vk145). The camera itself is the one planner's (menu/menu_camplan.c). On the title (the game's TV camera) the old view is locked to the new race's TV shot from
  the cut (the owner's words above); the other way (the new race following the old one, a cut at the fade's end) was not
  taken. Before: the old view moved only by its machine's translation (menu_layer_correction, gone).
- **The old race's lists by number** (gfx_dev.c dlc_call, lay1_frame_end). Its calls went in place, ~4-5 MB a fade frame
  (a frame is ~0.3 MB), and Aurora's stream fell 20-50 ms behind: no pictures between through those fades. They now go
  through the display-list cache under entries of their own (layer 1): a list given in a kept frame is Aurora's from that
  frame's end; a frame left out (a newer one whole first) has its DL_DEFINEs put in before the next frame that goes; a new
  fade gives them again. Checked with GFX_DL_CACHE=2: 0 of 1.9 M calls wrong, lockstep and paced. APP_RACES_LOG: the
  lists given and frames left out per fade.
- **Proved (fadecam, 2026-11-16).** Traces and machine states equal step for step to the base build (363ba3ff with
  aurora 8ed63d9) per race over all common steps, fades included: main page races 1, 3, 4, 5 and title races 1, 3, 4
  (lockstep, --hfr 240). Redraw tables in the fade: layer 1 classed L-mach / L-world (base: its pass offscreen, all
  None), every body draw of either layer classed as its own machine (e.g. 620 of 620, 127 of 127). Paced 240 back to
  back with the base, two pairs: fade present-gap maxima base 21.7/19.1/52.8/28.8 and 32.0/26.0/17.7/34.1 ms, after
  21.3/50.4/22.6/23.1 and 31.5/20.3/21.4/25.0 ms (elsewhere 40/35 and 29/25 ms): the same, on a busy PC.
- **On aurora/live 4b32794** (aurora/raceskip's redraw cut and GX_AURORA_COVER; aurora/fadecam rebased onto it as
  e67bd31, AURORA_FEATURE_REDRAW_LAYER moved to 8192: COVER took 2048, aurora/hostdraw's HOST_COPIES has 4096). The cut
  keeps layer 1 in the pictures between (its pass begins the picture; the menu's copy of it is read after its clear), and
  its draws are still classed as its own (copy 400, 10 after the cut: L-mach 873, L-world 758, bodies own 503 of 503).
  Paced back to back on the same native build: pictures between 3943 (the tip alone), 3303 (with this), 2618 (the
  coordinator's build of the tip): within the PC's spread; fade maxima 24/37/23/22 ms against 23/20/12/22 and
  29/29/20/27. Redraw shots take ~18 s each and the fade runs on the wall clock: a shot inside a fade ends it at the next
  copy (the pictures after a shot are not the fade's); take one shot, after the cut.
- **Still slow** (not the camera's): in two of the script's four fades Aurora's true frame takes ~15 ms to present with
  both races (9 ms outside the fade), so those fades show ~70 presents over 50 copies (pictures between only where time
  is left); the third shows ~165. That is the cost of drawing both races (the old one at full size until FADE_HALF).
- **Sound** (app_sound.c, app_sound_live_fade). The old race's lists, made at its own fields, go into a ring at a
  falling level (0.8 of the fade, so it is silent before it is no longer drawn); the shown race's output adds them. The
  new race's own sound rises from silence over the fade (app_sound_fade). A track the picker named is mixed after both,
  untouched.
- **Switches.** APP_LIVE_FADE=0: the still, as before. GFX_LAYERS=0: no layers (and so the still). An Aurora without
  AURORA_FEATURE_LAYER: the still.
- **Aurora** (aurora/livefade): GX_AURORA_LAYER switches the stream's GXState to the layer's own (kept across frames,
  forked on request), main memory to the layer's without moving the kept copies (their keys are host addresses: each
  race's copies stay apart), hashes a layer's textures afresh (the told writes are the shown race's), gives a layer's
  draws neither to the rays nor to their capture, scales its viewport and scissor by the layer's divisor, and marks its
  notes for the redraw (redraw.cpp classify). A layer's HUD draws (AURORA_TAG_HUD) are left out, the draw tag is not
  carried across a switch, a layer's copies never wait (copy waits only in layer 0, and only for a copy of part of the
  EFB), a live cut keeps the outgoing race's copies at its keys (GX_AURORA_LAYER_FORK on layer 1, then the move), and
  GX_AURORA_LAYER_DROP / _NO_COPY_WAIT as above.
- **Proved (2026-11-16, after the merge of native/dev 3bac863f).** Each race's trace and machine states
  (APP_TRACE_RACES=1) equal, step for step, to the same race in runs without the live fade over all its steps, its fade
  included: races 1, 3 and 4 against APP_LIVE_FADE=0 runs where each raced alone longer (--demo-frames 450). No picture
  repeats at a cut and none is black (lockstep, every picture around each cut). Paced, back to back with the still: the
  longest present-to-present gap in the four fades 28/25/15/32 ms (the still's 621/17/12/40, elsewhere 39 and 23 ms);
  the sound (--wav, muted) has no gap and no click through four switches, where the still's dips near silence 0.2 s at
  each. Memory after each switch within the run-to-run spread (live 1551/1613/1666 MiB, the still 1498-1540/1568-1630/
  1614-1657 over two runs each).
- **Not the fade's.** Square yellow patches under the machines at one moment of the first demo race (copies ~366-373,
  course 21) are in menu-dev's own build too, with APP_LIVE_FADE=0 as well: the game's 128x128 shadow pictures are
  copied after a copy-with-clear that clears depth only (colour and alpha updates off). Another branch's.
- **The menu after a cut to a course without fog** (native/pickcut, 2026-11-16). After a course picked in Course &
  Music the first pictures after the cut lost the menu, the old race's layer and the logo's red, and showed the new
  race's own intro fade from black (lf-land5/7: "the picker's"). Not the picker's: the demo's own switch to such a
  course does the same (seed 148, course 21 to 1: pictures 362-364 dark), and both only while Aurora's cache lacks the
  pipelines (a warm menu-dev cache hid it; `--cold` shows it). The cause: the menu turned fog off through the game's
  own fog switch (fn_80072168(0), its cache at lbl_8019E250). Every race's boot writes BP 0xF1 = 0x800000 (fog select
  4, A = 0: no fog seen) while its cache says fog off, and a course without fog never writes 0xF1 again: the switch,
  believing fog off, sent nothing, so after the cut every quad of the menu (the layer's lay, the logo, the page) was a
  pipeline in fog select 4 that no picture had made, skipped while it compiled (~10 missing in the cut's frames).
  A course with fog (race 1 toggles 0x83DC00 / 0x03DC00) had the switch send select 0: the menu's usual pipelines.
  The fix: gfx_dev keeps the shown stream's 0xF1 as read (and the new race's at the cut, gfx_move_ram's give),
  `gfx_shown_fog`; menu_gx common_2d (fog_off) sends 0xF1 with its fog type (select and projection) cleared when not 0, on the hardware
  only, and restore_state sends the game's value back (taken once per hand-back: a scene of the game's own between
  may change it). The game's fog cache is no longer written by our code. Left: one frame at the cut still misses ~6
  pipelines of the new race's own (its shadows/effects, not the menu's) in a cold cache.
- **The drive** (pickdrive's X) waits through a live switch, its keep to its fade's end, as it waits through CW_AFTER
  (menu.c drive_later): no drive starts under a cut.
- **Recomp debt.** port/core runahead gains TakeLayer / ForgetLayer / LayerFor (a take ring for the outgoing race, MachineMoves factored out of Judge); the recomp never calls them.

## The track shuffle (native/trackshuffle, 2026-11-16, experimental)

The owner: every lap the track changes while driving, a quick fade to the new course right after the line, the next
course preloaded so the switch is immediate. Practice's built-in "Track shuffle (experimental)" (app_modes.cpp
Shuffle: laps only, no CPUs, never recorded as a replay: a replay holds one course). Code: `app_shuffle.c/.h`, the
`FOR_SHUFFLE` paths of `app_races.c`, `app_step.c` (`shuffle_bg`), menu.c `race_switch`.

- **The next course** is a shuffle bag over the demo's course list (`sim_demo_courses_now`), never the course shown,
  no repeats; drawn at the race's GO and after each switch while a line to switch at is ahead (`app_races_want_shuffle`).
  `APP_RACE_SEED` fixes the bag (tests). It boots as the menu's background race (two races at once, above) with the
  shown race's race block (`app_races_hold_title`) and its course; set up as a race of ours (intro and countdown), its
  course intro is cut short unseen as a replay's is (core.h `IntroCutUnseen`, the game's own skip), then the demo's CPU
  record drives its machine off the grid to 20 m past its start line (`app_shuffle_at_line`), where it waits
  (`app_races_hold_line`) and is warmed for the live fade at once.
- **At the line** (a laps rise below the total) the shown race asks the cut every frame; when the next course is not
  ready the switch waits and says so ("the next course is not ready at the line"), counted in the end line.
- **The cut** is `app_races_cut` with the live fade at `SHUFFLE_FADE_S` 0.3 s (menu.c's crossfade, both races drawn;
  the outgoing race's seat 0 repeats its last row: `app_shuffle_outgoing_row`). The data window goes from the old
  arena to the new (the new race block kept), `app_core_course_moved` restarts the practice's undo log and rewind
  (practice_session.cpp `PracticeMemoryMoved`) and the course map (`MinimapCourseChanged`). The old race goes by the
  drop path (gfx_retire).
- **The machine** (`shuffle_carry`, one function, a comment per field): the momentum scaled to the player's speed,
  M+0x17C, the base speed M+0x224 (the mode hold's pair: without it 1052 km/h fell to 585 in 0.2 s), energy, boost
  bits and counters, laps and their ground copies, the distance over laps, the lap/race times, the race clock and the
  chase camera's view (fn_1_715C). The view is the game's own camera throughout.
- **Sound and music** go as the menu's live switch does (`app_sound_live_fade`): the outgoing race's sound falls over
  the fade while the new race's, its course's own music with it, rises from silence. Not listened to yet (the tests
  are muted); a track kept across laps would need the music's state carried between races.

Measured (2026-11-16, Windows, paced, high refresh 240, wincheck tshuf-paced4, 3 laps, seed 7): the next course
ready 5.2-6.4 s after its ask (679 fields, 2.6-3.6 s of slices; ~1350 fields before the intro was cut); 0 waits at
the line in every run (Linux and Windows, 8 switches); the line to the new course's first frame 2 frames (40-50 ms).
Frame intervals: frames with a background slice p50 16.6 ms, p99 33.7, worst 88.9 (one 85.6 ms field of the next
course's, after its intro cut), 40 of 666 over 20.9 ms (a 240 picture late); the last lap, nothing beside it: p99
17.7, worst 22.5, 1 of 229. The cut's own frame is 40 ms (the cut's gfx_move_ram, ~17 ms, as the menu's switch).
Redraw checks through the fades as elsewhere (2 machine draws off by a few px). The process's memory stays level over
the switches (1915, 1968, 1937 MiB, the old race freed by gfx_retire). Open: the HUD is not drawn for ~0.2 s in the
fade (the outgoing layer draws no HUD and the new one's rises with its picture).
Test: `APP_SHUFFLE_CPU=1` (the demo's CPU drives the player's seat), `APP_RACE_LAPS=3 APP_RACE_SEED=7
APP_RACES_LOG=1`, the menu script 60 a, 130/150/170/190 d, 230 a, 330 d, 370 s (each with a release); the log's
"track shuffle:" lines (each switch, the speed 1/10/30 frames after it).

## The picture's settings at once (native/live-picture, 2026-11-15)

Options' picture rows apply while the program runs (OPTIONS.md "The picture's rows at once"): `app_settings_picture`
(app_core.cpp) applies the core's part (`fzgx::SetPicture`, `runahead::SetAsked`) and hands back Aurora's switches, which
app_menu.c's `apply_now` gives to `gfx_aurora_settings` (Aurora's `aurora_present_settings`, recompcore aurora/live). With
a window the start readies high refresh for 240 whatever the setting (Off: `runahead::SetAsked(0)`, `AURORA_REDRAW_IDLE=1`).
Ray tracing too since native/rtlive (below). Needs an Aurora with `aurora_present_settings` (aurora/live); with an older
one the start's switches stay and the menu says so in the log.

## Ray tracing at once (native/rtlive, 2026-11-15)

The Ray tracing row applies while the program runs, both ways (OPTIONS.md's Ray tracing row). The recomp has no live
switch to port: its runner starts a process per race with the set in the environment (port/core aurora_switches.cpp).
- The start (app_core.cpp): with a window the ray set is brought whatever the setting, with `AURORA_RT_SHOWN` 0 or 1;
  off, the set's `AURORA_ANISO_GX` is left to the setting. Aurora (recompcore aurora/rtlive, `gx/rt_rays.hpp`) then
  makes its device with the shared textures and compiles the live pass's shaders at the start, and every switch of
  the set (the reflection stages, the game's lights, the cards, soft cards, the raw float picture, `AURORA_THREADS_UP`,
  HDR) applies only while the rays are shown: with them off the pictures, pipelines and
  threads are the plain ones. HDR is chosen at the start only (rays on then).
- The files (app_dvd.c; DELETED by render1-vk25 with `aurora_present_model_file`, the rays being parked: a rebuild takes
  fzr's scene data, lib/gx/rt_parked.hpp): each race's opened entries (a bit an entry) and its last course file were
  remembered whatever the rays; while they were asked for, a model file went to Aurora the first time and a course file every
  time, the background race's marked (`aurora_present_model_file` later 2). Aurora keeps a scene for the shown race and one made
  ahead for the race behind it, swapped at the stream's `GX_AURORA_RAM_BASE` (rt_scene.cpp `cut`).
- On (`AuroraPictureSettings.rays`, app_menu.c `apply_now`): the files told again from a thread (`app_dvd_models_again`, deleted),
  the scene made on Aurora's scene thread, the rays' look's pipelines drawn of late made ahead (`prepare_look`), then
  the rays shown at a frame's start and the scene's targets made again in float (`request_scene_format`).
  `aurora_present_rays` tells the state; gfx_aurora.c hands its change to the core (`fzgx::SetRays`: the game's drop
  shadow) and the row says "Turning on." meanwhile. Off: at the next frame, the scene and its GPU structures let go.
- Made ahead before the rays are shown (aurora/rtlive 833692b): each draw's key worked out again in the rays' look by
  the draw path itself and compiled at both target formats (the frames before the targets are made again), on a queue
  of its own after the draws' own (`PipelinePriority::Look`); then on a thread of its own the live pass's targets, its
  composite and the course's GPU structures (a compute queue, waited for: `rt::live::warm`).
- Checked (wincheck rtl-flip8/9, hidden, the menu script turning the row on at copy 1500 and off at 5000 over the
  demo race): on after 2.6-3.0 s, no draw left out at the switch, the worst frame 85-114 ms then 25-50 ms frames for
  about 20 frames (the live pass's first frames: its textures and rules; was 191 and 537 ms); off 23-43 ms, then
  16.7 ms. The rays' steady frames are the rays' own cost (18-19 ms with catch-ups on course 34).
- For the whole-game preparation: `aurora_present_rays_compiled` (the live pass's compute shaders, compiled from the
  start with the rays off); its rays look is `look::rays()` (reflection stages kept: `AURORA_RT_LOOK=2`).

## The rays' memory (native/rtmem, Aurora aurora/rtmem f50758c, 2026-11-15)

The owner saw 8.5 GB with the rays on; hidden runs measured 1.6 GB -> 6.9-7.9 GB within 10 s of the rays going on (the
preparation off, the planner compiling nothing), 10.1 GB after course switches, kept when off. `AURORA_RT_MEMLOG=1`
(Aurora) prints every 10 s the commit, the process's video memory (DXGI local, non-local) and the live pass's memory by
kind; `=2` adds Dawn's objects by label and size. What it was, and what Aurora does now:
- 3.4 GB of full-size pass snapshots (Dawn 'Pass Snapshot Color' RGBA16F 33 MiB, 'Depth' 16.6 MiB): the before-blends
  picture is resolved up to 55 times a frame and the pool kept the most any frame took, in both frame slots, each entry
  with a colour and a depth. Now one shared snapshot a frame for it, each kind its own list, idle ones let go.
- 905 MiB of the frame jobs' arrays (474 MiB of commit a job whatever it drew): now committed as used (40-136 MiB).
- 960 MiB of acceleration-structure scratch (256 MiB a slot): now the frame's prebuild sizes.
- the rays' textures kept for good (+50 MiB a course, to the 8000 cap): now let go at each cut and at the off.
- the off lets go of the jobs, the slots' buffers, the pass's targets and the textures.
rtmem-f4 (paced, on at copy 918, cuts at 2159, 4352, 6494, off at 7011, on again at 8070): 2.9-3.6 GB with the rays on
across the cuts, 2.4 GB off (from 1.6 GB before the first on: the rays' look's pipelines stay, so on again took 1.2 s,
not 6.5 s). What stays with the rays on, about 1.9 GB: the course's textures for the rays (~370-480 MiB), the pass's
targets at 2560x1697 in float (~330 MiB), the float scene targets and snapshots (~300 MiB), three slots' frame buffers
for up to 360,000 vertices (~300 MiB), the jobs' arrays and chunks (~200 MiB), the course's structures (10 MB) and the
rays' look's pipelines.

## The graphics prepared behind the start's cover (render1-vk20, 2026-11-26)

The renderer draws on Vulkan and makes every pipeline it tells ahead before the start's cover lifts (the menu's start gate
holds the game until it has nothing left to make: app_main.c `start_gate`). What it made stays in Aurora's folder
(--aurora-data): the SPIR-V of each stage, keyed by the stage's own text, and the driver's VkPipelineCache; both are keyed
by content, so a cache is never emptied and any one is safe to start on. Measured on the owner's PC (render1-vk20, Windows,
the 663 pipelines told): a cold cache lifts the cover 35 s after the start, a whole one in under 6 s; 0 made after the lift.

The stamp (app_prepgfx.c): when the cover lifts, `pipelines-plain.stamp` (`pipelines-plain-ppl.stamp` with Per-pixel
lighting on) is written in Aurora's folder with the runtime's key (aurora-present beside the program, by size and time) and the graphics drivers'. A cache with this runtime's stamp is whole: start-check.sh and the driver's
`warm-linux` read it, and `APP_PREPGFX_EXIT=1` ends the program right after writing it (their fill of a cache).
`APP_FRAME_STATS=1` logs the menu's frame times every 10 s.

History: until Dawn's removal (render1-vk20) the program walked every model file of the disc while the menu ran
(native/prepgfx, 2026-11-15) and the launcher ran a pipeline build (`--build-pipelines`), both into Dawn's shader cache, with
a "Preparing graphics NN%" indicator per screen; all of it went with Dawn.

Machine shadows in a race's first frame (2026-11-15, Aurora aurora/shadowcopy b1c5372): the game draws each machine's
shadow picture once (CarShadowPreRend, fn_1_568F8: 30 EFB copies of 512x412 into I4 textures at frame 10 of the menu's
demo, the draws marked AURORA_TAG_SHADOW by sim_rules_picture.c's kinds_by_task). A cold start left 4-7 of each copy's
7-10 pipelines uncompiled (all "planned ahead, not made in time": the seed knows them; frame 10 comes 2 s after Aurora
starts, the seed's 3,500 keys are done at 4.3 s), so the copy took the EFB's leftovers: the blocky dark patch under the
machines. Aurora now waits for the shadow-marked draws' pipelines in a pass copied into a texture (14-56 ms once at a
cold start, 3.5 ms warm from Dawn's cache, then none; the log's "[pipelines] copy to a texture" lines). Not for every
copy: the scene is copied whole each frame, and waiting for all of it held a cold frame 641 ms (and it is whole again a
frame later). Nothing in native changed: its marks already reach Aurora.

Ray tracing turned on mid-preparation (2026-11-15, the owner's "stuck saying preparing graphics", Aurora aurora/raysprep
84e53d6): the race's files then reach Aurora's planner (for the rays' scene) and were planned in all four fogs the walk had
found, every form on both targets, in the rays' look: 20,000-50,000 kept forms, each a new shader's compile, in front of
the walk, so the walk stopped (rays-a2: 0 forms asked for 160 s, planned 102,436). Now the game's files are planned in
their races' fogs and, while the walk goes on, their forms past each shader's first wait behind it. rays-d2 (cold, rays
on at copy 531, off at 1811, on at 3011): the walk read 100% by 62 s and the share climbed 0-20% by 162 s, 27% 160 s
into the next run with the rays on from the start (the rays' look compiles at 60-100 forms a second, so a cold
preparation with the rays shown takes several minutes). The lines now end with the process's commit (MiB). The memory
the owner saw (8.5 GB) is the rays' own: 1.7 GB to 6.4 GB within 10 s of the rays going on, with the preparation off
(rays-b, rays-c) and with the planner compiling nothing (rays-e, AURORA_TEST_COUNT_ONLY=1), kept after they go off.

The walk's compile threads while the rays are shown (2026-11-15, Aurora aurora/prepfast c223b39): Aurora e5a50e0 gave the
walk a quarter of them (3) beside the rays, and the rays' look's new shaders cost 180-330 ms a compile there (88 ms with the
rays off; the compile's own CPU 113 ms against 71: the rest is waiting for the CPU), so it made 15-25 forms a second, about
half an hour for a cold preparation. All 13 fixed held the menu at 19-29 ms means on a loaded PC (rtmem-p13). Now they are
paced by the menu's frames (`[pipelines] the walk under the rays` every 10 s): one more after two seconds with no host frame
over 25 ms and no catch-up, a quarter fewer after a second with two or more, between 3 and 13. rtmem-a1 (cold, rays from
the start, PC load 28-35): 6240 forms in the first 141 s against 1648 at a fixed 3 (rtmem-p3), 7-13 threads from 80 s on at
57-90 forms a second with 0-12 frames over 25 ms per 10 s (p3: 13-138); the whole preparation at that pace about 8-9 min. On a
PC loaded past that (load 38, rtmem-a2) the menu is late with 3 threads too and the walk stays at 3, as before.

Still open: a key no seed and no earlier run knows, whose shader is none of the walk's (the course change's own 6 keys were
such: 95a3c788..., f34eecbb..., ddb81e62..., 223b7868..., ab3ebfb7..., cdd86644...), misses once on a PC (160-230 ms, 2
frames); it is then in pipeline_cache.db and compiled ahead at every later start. Adding them to the seed's sets would spare
even that first time.

## The course map in a race (native/minimap, 2026-11-16)

The owner: our own course map, "simple coloured dots, fairly small", in the corner where the game's map was, looking like
part of the game's HUD; the game's own map never drawn. The core already decided everything (port/core fzgx/minimap.h,
minimap_frame.cpp: the road read at the course's load, the game's map part cleared from the HUD mask every frame, which
racers show and how, map_hide and the other mode words, spectating's rules); the recomp drew it in port/moderngekko
(minimap.cpp, minimap_draw.cpp). Native now takes the two host calls and draws that design on its own drawing
(app_minimap.inc, included at the end of app_core.cpp):

- **Host::MinimapCourseLoaded** keeps the core's road in host memory; **Host::ShowMinimap** keeps the frame's dots. Both
  under a lock: the drawing reads them at the menu's overlay.
- **The road** is the recomp's coverage at 4x4 samples a pixel (white at 187/255, the start mark opaque in its yellow),
  one RGBA8 image in presentation memory (menu_gx, never a game heap) the size of the square in the frame buffer's
  pixels, made on a thread of its own once a course and size (0.8-3.3 ms measured), drawn as one quad. The view is
  always the game's own: the recomp's C-stick turn and tilt of the map is not here (the owner, 2026-11-17: the C-stick
  does nothing in a race; the game's own use of it, a racing action bound in its controller settings, is the game's).
- **The dots**: the recomp's sizes (0.011 of the square, you and the leader 0.0175, a dark rim 0.005 at 0.85, your white
  ring), in the core's order, three draws of textured quads (small, big, ring); a mode's map_char as the recomp's (the
  crown a polygon, a character in the menu's display face). The fade in and out with the HUD: 120 ms, ease-out.
- **The place**: the recomp's Place (0.23 of the picture's height, clear of the speed figure) in the picture's pixels,
  then onto the EFB; 16:9 and 4:3 both (the picture's shape, app_picture_shape).
- **Where it is drawn**: menu.c menu_overlay's race branch asks menu_race_overlay (app_menu.c race_overlay ->
  app_core_minimap) whether the map draws; when it does, in the menu's view mark 0 (fixed to the view), so with high
  refresh every picture between shows it where the true picture had it. The dots move at the game's 60, as the recomp's.
- **Where it shows**: wherever the core says: Solo (a core practice with 29 CPUs), its pause (hidden while the practice
  stands paused, the core's rule, back after CONTINUE), online races from the menu. The overlay hook belongs to the menu,
  so a race started from a launch file (--config without the menu: a replay, spectating, a launcher's practice) draws no
  map: native has no Replays page or spectating route for players yet; when one comes it runs under the menu and gets it.

**The CPUs' colours.** A CPU's seat names no "color", and the core's SetupColours made it black (every CPU dot black).
The launcher's race page took a CPU's machine's stock swatch (RaceViewModel.SeatColor: the opponent set's paint), so the
core now asks the host (Host::MachineSwatch, machine and stockColor); native answers from app_core_machine_swatches. The
recomp's host answers nothing and keeps black, as before. Working out 30 seats' swatches reads the disc for some 250-320
ms, so app_core_race_begin does it on a thread of its own (it was a 296 ms hitch at START on the game's thread), reading
the disc directly (app_disc_read_here): never through the races' I/O slot, which a background race may own.

**The core's state per race.** MinimapSummary (at the race's end) now clears the map's state, so the next race of the
same process loads its own road (the native program races many; before, the second race kept the first one's course).

**Checks** (Windows, hidden, muted, lockstep unless said; menu-dev's Aurora; Solo with 29 CPUs, the AI driving seat 0,
APP_RACE_SEED=7, two laps):
- Twist Road (1), Cylinder Knot (15), Mobius Ring (11), Split Oval (16, a split), Long Pipe (13, pipes): drawn, coloured,
  the start line check 30 of 30 behind the line, 30 moved.
- The dots against the race (FZGX_MINIMAP_LOG=15, Long Pipe, 210 frames x 30 racers): the dots at the same share of the
  lap stand within 0.03 of the map's 2 (median; 0.06 for 90%, the widest pipe sections 0.11: racers side by side); the
  places in the order of distance covered in 200 of 210 frames (the other 10: two racers within 0.1 m); the leader's
  role on rank 0 and yours on seat 0 in all 210; the dots crossing the line at (-0.635, 0.351), the start mark at
  (-0.633, 0.337).
- 4:3 (launch file "widescreen": false): the square stays square on the 4:3 picture, in the same corner.
- Practice: paused and rewound 5 s the map hides (the core's rule); after CONTINUE it is back with the rewound places.
- The game's run against the base (native/dev 158932f1, the same Solo race on Long Pipe, lockstep, `--trace`): the
  trace (the demo's 783 steps, the race's 1156) and its .states (120.8 MB) byte-equal; the map drawn in 1152 of them.
- Its cost: 0.039-0.052 ms a drawn picture on the game's thread (the overlay's calls included; the most 0.6-1.8 ms, the
  first, which makes the dot images); 4 draws and about 4.4 KB of stream a frame. Paced "Up to 240" (hidden window,
  3600 frames, base and map alternating twice, the PC shared and Aurora preparing graphics meanwhile): catch-ups base
  40 and 4, map 2 and 2; slow pictures between 60 and 32 against 16 and 5; late true frames 77 and 80 against 111 and
  135 (the most 8.0 and 6.3 ms past the usual against 6.3 and 5.3); one base run took 138 s for its 3600 frames (the PC).
  No cost the runs can tell from the PC's own noise.

FZGX_MINIMAP_LOG=N (core) logs every Nth shown frame each racer's place, distance, lap length and map point: the
check above (a script reads it: places, the spread by share of the lap, the line's crossing).

## The Linux window (native/linuxwin, 2026-11-17)

`--show` on Linux opens the program's own window, as on Windows: `app_window_sdl.c` (Linux's half of `app_window.c`'s
calls; `app_window.c` keeps Windows' half and the screenshot both share).

**Design.** The program makes a plain X window (libX11 by dlopen, no headers): the primary monitor's size and place
(XRandR, else the screen), borderless (`_MOTIF_WM_HINTS`), `_NET_WM_STATE_FULLSCREEN`, `WM_CLASS` piconet/Piconet,
`_NET_WM_PID`, `WM_DELETE_WINDOW`. Aurora presents into it (its host window, `AuroraPresentConfig.window` = the X
window). Aurora's SDL video thread is its present thread, so the program's SDL calls go there through
`SDL_RunOnMainThread` once SDL's video is up: `SDL_CreateWindowWithProperties(SDL_PROP_WINDOW_CREATE_X11_WINDOW_NUMBER)`
takes the window as SDL's (SDL selects its keys, focus, XI2 pointer), and an event watch copies the window's events
(by window id, strings copied) into a 1024-entry queue. Each frame the game thread drains it with handlers that mirror
`window_proc`: the menu's key bits and a tap latch (a press and its release in one pump still count), one key press
per pump (lavapipe's batched events stay ordered presses), DirectInput codes for the game's keyboard mapping
(`app_window_key`), F1 tune panel, F12 screenshot, `app_replays_key` (Windows VK codes), Alt held as Windows' system
keys, typed text to `menu_text_input` and composition to `menu_text_compose` (`SDL_StartTextInput` while a field
types; the IME area from the field), Ctrl+V / Shift+Insert (text: `menu_text_key(MUI_KEY_V)`; emblems:
`eimp_paste_key`), mouse moves, buttons, wheel, dropped files (`eimp_offer_path`), enter/leave, focus lost (keys
cleared), close. The clipboard is read and written on SDL's thread (X's selection answers through its pump): Ctrl+V
asks, the next frames take the answer (1 s at most). The cursor: app_cursor.c's pictures as SDL colour cursors (see
"Cursor" above). The window's own X connection reads only `WM_DELETE_WINDOW` (the window manager's close goes to the
window's maker). The pace is the existing 59.94 clock (the `paced` word app_frame gives, no third predicate).
`SDL_VIDEO_DRIVER=x11` is set (Aurora takes an X window only; Wayland desktops run it through XWayland).
`app_core.cpp`: on Linux the window readies no ray set (the rays' live pass is Direct3D 12's).

**Checked** (2026-11-17, a Linux Aurora of aurora/live 2edc891 built against SDL 3.4 with X11, in the rootless xwrap
with its own Xvfb 960x540, lavapipe, muted, throwaway folders; X events from a small Xlib client):
- the window 960x540 at 0,0, mapped; `window: SDL (x11) takes the window's input`, `has the keyboard focus`;
  Aurora `fatal 0`; F12 pictures written by Aurora's own capture (the Garage, a race).
- Keys (real X KeyPress through SDL): Down, Down, Return on the main page opens the Garage (`on the stand`); Solo,
  RACE, Down x4, START starts `race 1 from the menu`; `x` held (A) and the arrows drive: 119 km/h and steered on the
  race's picture (the first keyboard start picks `DInput/0/Keyboard Mouse`).
- Typing (`MENU_TEXT_TEST=1`): `typed "H": the field holds "H"` ... `sent "Hello Linux"`; Ctrl+A, Ctrl+C, End, Ctrl+V:
  `sent "abcabc"` (SDL's clipboard both ways).
- Pointer (`XWarpPointer`): `input: pointer at menu frame N: the mouse`; cursor `pointer_active` over a button,
  `hidden: at rest over the picture` 2 s after a move in a race.
- Close: `closed (the window manager's WM_DELETE_WINDOW)`, the program ends, exit 0.
- Hidden runs as before: start-check's menu script (main page, Garage twice, a Solo race) with `RECOMP_NO_SHOW=1`,
  native/dev ae9cff16 against this branch: the same lines but timing ones, both 4582 steps.
- Windows built from the same tree (`build-fast.sh both`); its window code is unchanged.

**Aurora (aurora/live) on Linux: exit hangs after a screenshot.** `shot_writer`'s static `std::condition_variable`
is destroyed at `exit()` while the detached writer thread waits on it; glibc's `pthread_cond_destroy` waits for its
waiters, so the process never ends after F12. The test runtime puts the three statics on the heap, never destroyed:
`std::mutex& lock = *new std::mutex; std::condition_variable &wake = *new std::condition_variable, &idle = *new
std::condition_variable; std::deque<std::function<void()>>& jobs = *new std::deque<std::function<void()>>;`.

**Open.** The window's input comes at Aurora's presents (SDL's pump is on its thread): it waits while that thread
does (a pipeline compile). High refresh and the screen's rate unverified (Xvfb reports 0 Hz; Aurora's Linux pacing
timers are Windows' only, mode-notes/linux-port.md). Sound: since native/r070-linux the Linux Aurora's SDL has
PipeWire, PulseAudio and ALSA, D-Bus, IBus and udev (built against the PC's -dev packages: "The Linux package" below);
heard output is unverified (the open was proven at gain 0). IBus/Fcitx composition: compiled in since then, not tested.
Mouse clicks through X are untested (no XTest in the private server; SDL events were).
The last resort's box on Linux came with native/startfix ("A crash, and the last resort on Linux"). `app_open.c`'s
Linux hand-over unchanged (a file opened from the desktop starts a second program; no hand-over to a running one).

## A player's start (native/playerstart, 2026-11-17)

The program starts like a game: a double-click reaches the main menu over the demo race, with no race.win, no bundle
and no console window. handbook/app.md "The start" is the current truth; this is how it was decided and proved.

- **No arguments.** `entry_cpu.c` `app_start_is_player` (no test word given) makes `app_main.c` take the start file's
  words itself: `--demo --menu <dir>/fonts`, shown, no frame limit, `aurora-present.dll` beside the program, the
  installed paths (Documents\Piconet, %LOCALAPPDATA%\Piconet), the disc from settings.json `discPath`. With no disc the
  run ends with "Piconet can't start: no F-Zero GX disc is chosen yet." No server address is built in.
- **The demo race and the image are the program's own.** race.win held only the race block and stock seat constants;
  `app_core_demo_blocks` writes the same blocks from a replay-style header through the core's `MatchOfHeader`. The
  bundle's mod.bin is read by native only for its 72-byte slot (its patches are never applied: the routines are C), so
  `Host::OwnImage` gives those bytes (equal to land inputs' mod.bin), and a launch text without `"bundle"` takes them
  (core: `TheBundle`; `ParseLaunchFile(text, out, host)` refuses a missing bundle only for a host without an image).
  The menu's races (Solo, online, the Replays page) leave `"bundle"` out when the program has none.
- **No console.** The link is `/subsystem:windows /entry:app_cpu_entry`: a double-click opens no console, and a GUI
  program still writes to a redirect or a pipe (WSL keeps the exit code: 75 seen), so land.sh, start-check.sh,
  run.cmd and the gates are unchanged. The recomp's runner was a GUI program too (DolphinQt WIN32_EXECUTABLE). From a
  command prompt with nothing redirected the output goes to that console (AttachConsole). The alternative, a console
  program that hides its console (FreeConsole), flashes a window on every double-click.
- **The own log.** A start with nowhere to write (no handle, or the null device) logs to `APP_PATH_LOGS/piconet.log`,
  piconet.1.log .. kept (the core's LogFileToWrite, the `--fzgx-log` rotation, keep 19).
- **Last resort.** `app_last_resort` (once a run) for main's refusals and `app_fail`: the player's words, the log's
  place, a message box only when a window is shown; hidden or headless runs only log it.
- **AVX2.** HostCpu.cs's list (SSE3, SSSE3, SSE4.1/4.2, POPCNT, LZCNT, MOVBE, CMPXCHG16B, LAHF, AVX, AVX2, FMA, F16C, BMI1,
  BMI2, the system saving AVX state). `entry_cpu.c` is built `-march=x86-64 -fno-stack-protector` and runs first (the
  Windows entry; Linux `.preinit_array`; the only Windows TLS callback is `__dyn_tls_dtor`); objdump finds no VEX or BMI
  instruction in it. It is named outside `app_*.c` so winabi does not give its functions SysV rows (as `app_cpu.c` it
  crashed on Windows).
- **UTF-8.** The program's own manifest (the recomp's DPI keys + `activeCodePage` UTF-8). What it changes: the A calls
  (`SHGetFolderPathA`, `GetModuleFileNameA`, `CreateFileA`, `FindFirstFileA`, `MoveFileExA`, `RegQueryValueExA`, ...),
  the CRT's fopen and argv, and the `CP_ACP` conversions (`app_path_from_utf8`, `app_dialog.cpp` `NarrowOf`, `app_open.c`,
  `app_window.c`'s `--title`) all become UTF-8, which the core and the menu already read. A probe (WideCharToMultiByte
  to CP_ACP with `&lost`, as app_paths.c does) under 1252 lost "Profil-é-日本"; under the manifest ACP is 65001 and
  the bytes come back whole, with no ERROR_INVALID_PARAMETER.
- **Version.** `app_version.h` ("Piconet", 0.7.0, line 0.7, engine "decomp"); fastbuild stamps `gen/app_build.g.h` from
  `git rev-parse HEAD` ("+changes" for a dirty tree). net_lobby.cpp (not touched here) should send `APP_LINE` and
  `app_build_commit()` instead of its own line and the program's SHA-1.
- **Recordings** carry engine `decomp 0.7.0 COMMIT12` and `module_sha1` the program file's SHA-1 (hashed on a thread at
  the core's start). Nothing reads them but the display; same-race.json names images, not engines.

**Checks** (Windows hidden and muted, SDL_JOYSTICK_HIDAPI_GAMECUBE=0, throwaway non-ASCII PICONET_DOCUMENTS and
PICONET_LOCALAPPDATA under D:\FZero\platform-start-*, settings.json `discPath` the ISO):
- player's start at 39d8434c, no race.win or bundle, 5400 frames with the start check's menu script: rc 0 in 105 s,
  `paths: installed: your files D:\FZero\platform-start-p4\Profil-é-日本\Documents\Piconet`, `the demo race is the
  program's own`, `no bundle named: the host's own image f5e1d70c (88 bytes)`, `race 1 from the menu ... is the shown
  race`, Aurora fatal 0.
- `>NUL` start: `Local\Piconet\Logs\piconet.log` begins `Piconet 0.7.0 (build ...)`; a second start rotated it to
  piconet.1.log. No disc: `last resort: "Piconet can't start: no F-Zero GX disc is chosen yet." (no message box: a
  hidden or headless start)`, rc 2. `APP_TEST_NO_AVX2=1`: rc 75, the message logged, no box.
- The demo's own blocks: `--demo --demo-seed 1 --frames 2400 --trace` gives states efd9faf6 (the exact gate's) with and
  without race.win (Linux). m102 with no bundle: 0 steps differed, trace and states equal to the bundle run (Linux;
  states 2a467e8f, the gate's). A native Solo recording: engine `decomp 0.7.0 7c42b9912b25+changes`, module_sha1 equal
  to the program's sha1sum; it plays back with 0 steps differed.
- exact-gate.sh: PASS, 4 races byte-equal (no reference changed). land.sh --check: start check passed.

## The start's hidden switches, latched (native/r070-fix-a, 2026-11-20)

handbook/app.md "The start" is the current truth. A pre-release review found the updates off for every Windows player.

- **The fault.** `app_update.c` `decide()` (the first frame) returned at `app_start_hidden_env()`, which read
  `AURORA_HIDDEN_WINDOW` from the live environment (`GetEnvironmentVariableA`); `gfx_aurora.c` `look_switches` sets
  that variable in every run at GXInit (Aurora's own window always stays hidden; its Windows shim calls
  SetEnvironmentVariableA and `_putenv_s`), so by the first frame every start was "hidden": no updates. Discord status
  (`app_presence.c`, its own getenv at its first frame) the same. 0ba97c07 had fixed the controllers' case alone
  (`app_show_asked`, read in `start` before the graphics). Linux was spared by chance: its read walked the start's
  `envp`, which setenv does not change.
- **The fix, at the root.** `entry_cpu.c` latches the switches at the process's entry (`app_cpu_entry` before
  `mainCRTStartup`; Linux `.preinit_array`) and every answer is that one: `app_start_hidden_env` (a hidden run) and
  `app_start_no_show_env` (RECOMP_NO_SHOW: the window's own rule, app_window.c / app_window_sdl.c /
  app_inputs_window.c, which read it live before). Every caller audited: updates, Discord status, the paths
  (`app_paths_init`), the official server, the Dolphin look, the disc screen's wait, the box (`app_start_no_box`,
  now also never with the window hidden), `app_show_asked` (kept, from the latch). No `getenv` of either variable
  decides anything any more (two log lines read it to say it). A child inheriting this environment: Update.exe's
  "Restart to update" starts the new version with `AURORA_HIDDEN_WINDOW=1` in it, which the latch would take for a
  hidden run (no updates, no player's folders); `gfx_aurora.c` therefore sets `PICONET_AURORA_HIDDEN_OWN=1` beside it
  when the start had none, and the latch leaves such an inherited variable out. (The other Aurora switches,
  `AURORA_NATIVE` and the like, still reach such a child as before: not hidden-run words.)
- **Test switches.** `APP_TEST_START_LOG=1`: the latch's answer and each decision in the log, also where a hidden run
  says nothing (`piconet-native: the start is ...; AURORA_HIDDEN_WINDOW now ...`, `updates: the start is ...: a
  player's rule says on|off`, the same for Discord status). `APP_TEST_START_AS_PLAYER=1`, only with RECOMP_NO_SHOW=1:
  the latch answers "a player's start" while the window stays hidden; no real controller is opened (`app_show_asked`
  stays 0), no box; the updater takes the player's rule first and then needs `PICONET_UPDATE_FEED` (the real feed is
  refused, said); Discord status says its decision and never links.
- **Proof** (Windows hidden, muted, SDL_JOYSTICK_HIDAPI_GAMECUBE=0, PICONET_NO_LOBBY=1; a hand-made installed layout
  under `D:\FZero\r070fixa-test\LB1` (vpk's update.exe as Update.exe, sq.version Piconet.Test 0.7.0 test-native), every
  user folder of the process in it; the feed a local folder):
  - a hidden test run (RECOMP_NO_SHOW=1 AURORA_HIDDEN_WINDOW=1 APP_TEST_START_LOG=1, no feed): `the start is a hidden
    run (RECOMP_NO_SHOW and AURORA_HIDDEN_WINDOW when the process started)`, `Discord status: off (a hidden or headless
    run)`, `updates: off (a hidden or headless run)`; rc 0.
  - a start with neither variable in its environment (RECOMP_NO_SHOW=1 + APP_TEST_START_AS_PLAYER=1 for the hidden
    window, the feed folder): at the start `AURORA_HIDDEN_WINDOW now unset`; at the first frame `AURORA_HIDDEN_WINDOW
    now 1; the window 2560 px wide: a player's rule says on`, then `updates: on: the installed copy ...LB1, Piconet.Test
    0.7.0 on channel test-native; the feed D:\FZero\r070fixa-test\feed-up (the test's ...)`, `Velopack's library reads
    this copy as Piconet.Test 0.7.0`, `updates: up to date`; `Discord status: on by a player's start's rules; never
    linked in a test`; rc 0.

## The package and the updater (native/update, 2026-11-17)

(handbook/app.md "Updates and the package" is the current truth.) What was built, the choices and why, the proofs, and
the rehearsal plan for the launcher 0.6.5 -> native jump.

**The package** (`tools/package.sh BUILD OUT [--version V] [--pack-id ID] [--channel C] [--from OLD_OUT] [--icon ICO]
[--notes MD] [--sign TEMPLATE]`): release.sh's vpk step for the native program. From a built folder (a menu-dev build
folder has everything) it lays `OUT/pack`: `Piconet.exe` (the program renamed), land-lib.sh's `DLLS`, `fonts/`, the two
`initial_*.db` seeds, `LICENSE.txt`, `THIRD-PARTY-NOTICES.md` (23 files, 161.5 MB); the pdbs go to `OUT/symbols`, never
in; race.win, bundle, run.cmd, links are refused. `vpk "[win]" pack --runtime win-x64 --aumid PACKID` into `OUT/feed`:
the full package (86.9 MB), `releases.CHANNEL.json`, Setup.exe (94 MB), the portable zip. Defaults are throwaway
(`Piconet.Test`, `test-native`): the real `Piconet.Launcher` / `beta` only by name (it says so). `--from` copies an
earlier OUT's feed in, so vpk makes a delta and the feed lists both. No upload step exists in it. Unsigned unless
`--sign`. No icon yet (the program has none: Velopack's default is used).

**The hooks and file types** (`app_install.c/.h`): `app_install_hook` is main's first call. Velopack's four words are
answered with no window, no log file, no folder (proved: the throwaway user folders stayed empty) and exit 0 at once
(0.03-0.10 s). Install and updated register `.fzrp` (`Piconet.Replay`, "Piconet replay": the launcher's names, so its
registration is taken over) and `.fzmode` (`Piconet.Mode`, "Piconet game mode") under HKCU\Software\Classes with
ReplayFileType.cs's five values each and its ownership rule (installed always; portable unless an installed copy that
is there owns it; dev never); uninstall releases only this program's. Updated also removed `ROOT\Launcher.App.exe`
(meant as Velopack's stub of the launcher's old main program) unless the package's main program is that name: no
0.6.x install ever had it (the stub is `Piconet Launcher.exe`, "The rehearsal" below), and native/r070-fix-a deleted it. The store is one
interface with two bodies chosen by a kind (no function pointers: the registry's body is Windows-only, and a Windows-only
function in a program pointer breaks the ABI rule): the registry, or a table (tests; `PICONET_TEST_CLASSES=FILE`).

(Later the same day the look, the download and the apply became Velopack's own library's, with delta packages:
"Delta updates through Velopack's library" below. The paragraph here is how it stood before.)

**The updater** (`app_update.c/.h`, `net/net_feed.cpp/.h`): Velopack's C library (velopack_libc) is not on this PC
(not in ~/.nuget/packages/velopack/1.2.161, the vpk tool store, aurora-r3's deps or Dolphin's Externals) and nothing may
be downloaded, so this is FINDINGS' fallback: our fetch, Velopack's mechanism. `net_feed.cpp` (a plain C++ unit of the
lobby link, in NET_SRC; self-contained so lobby_probe still links) reads `releases.CHANNEL.json` with json_wire, picks
the newest Full asset of the pack id newer than `sq.version`'s version (Velopack's version order), and fetches a file
with libcurl (redirects, https-only redirects, a 60 s stall limit, Schannel's revocation best effort as net_thread) or
from a folder, resuming a `.partial` and starting again when the server has no ranges. `app_update.c` holds the rules
(Updates.cs, UpdateViewModel.cs): a look at the start, every 2 h plus up to 5 min, after a race/practice/replay/lobby
when the last look is over 30 min old, never while one runs; a download is held at a race's start (curl's progress
callback ends the transfer; resumed after); SHA-256 (disc_sha256) and size checked before the file gets its name. At
the end by the player's choice (`app_window_closed`: the window's close or EXIT) with "autoUpdate" on:
`"ROOT\Update.exe" --silent apply --waitPid PID --package "ROOT\packages\FILE" --norestart` (UpdateExe.Apply's own
argument order, read from Velopack.dll 1.2.161; the flags checked in update.exe's strings), unless another program runs
from this copy's `current` (Updates.AGameRuns). A package downloaded before is found at the start by its name
(UpdatePendingRestart). Deltas are listed but not used: applying one needs `Update.exe patch` (not runnable in a test
here); the full package is fetched, as Velopack falls back to.

Choices, and why:
- Installed is Velopack's own locator rule (`current\`, `..\Update.exe`, `current\sq.version` with an id and a version),
  not the launcher's installed-copy.txt marker: the package carries sq.version itself, and the channel and pack id come
  from it (the feed file is the channel's). Velopack's portable zip (`.portable` above) updates too, as Velopack does;
  a portable.txt copy and `--data` never.
- With "autoUpdate" off the unit looks only when asked (the launcher's rule), keeps a package found from before, and
  applies nothing by itself (`app_update_restart_now` is "Restart to update").
- The apply at the end only (not at the next start, as Updates.PutInAtStart did): main's start may not grow, and an end
  that did not apply (a crash, a frame limit) keeps the package, which the next end applies.
- A test's feed never runs Update.exe: the command is logged (`PICONET_UPDATE_APPLY=run` is for the rehearsal only).
- No `rand()` for the spread (the game's tree defines the C library's names): the clock.

What a later menu row needs: `app_update_state(&info)` (stage, version, percent, can_restart) for an Options line
("Update ready 0.7.1 · it goes in when Piconet closes"), `app_update_check_now()` for "Check now", and
`app_update_restart_now()` then `app_window_closed = 1` (as EXIT) for "Restart to update"; an "Update automatically"
row writes `autoUpdate` (app_settings `auto_update`, read now; `app_settings_put` does not write it yet).

Proofs (hidden Windows runs from hand-made layouts under D:\FZero\platform-update-{hooks,b,c,e}: the package's files in
`current\`, a TEXT stand-in where Update.exe is, an empty `packages\`; feeds served by python on 127.0.0.1 and stopped by
their PID; logs kept in ~/projects/platform/update-work/evidence):
- (a) `--veloapp-install/updated/uninstall 0.7.0` with `PICONET_TEST_CLASSES`: a 0.6.x launcher's .fzrp taken over
  (7 values written: .fzrp's icon and command, .fzmode's five), the stub removed, both types released. `a-hooks.txt`.
  Unit test: `tools/install_types_test.c` (Linux, over the table: values, take-over, portable/dev rules, release, file
  store): passed.
- (b) 0.7.0 installed, feed with 0.7.1: found at the start, 86.9 MB downloaded and checked in 0.3-0.5 s while the menu
  ran, EXIT -> YES, then after "the program ends" the logged apply line. `b-run-final.txt`. A package from before:
  ready at the start without the feed; with "autoUpdate" off, kept at EXIT. `b-run-*.txt`.
- (c) a feed at 1.5 MB/s and a Solo race from the menu: "the download held while the race runs (26083328 bytes so
  far)", 26087416 at the end (4 KB in flight), no look during the race. Frame times of the race (frames 1500-3950):
  updater on 18 and 56 frames over 20 ms in two runs, off 3; the work means 4.14 / 5.59 / 3.93 ms. The spread is the
  shared PC's (other areas' games ran; the prepared pipelines at the race's start differed: 1536, 4384, 2272 forms): the
  unit's part during the race is a quarter second's state read and a napping thread. `c-*.txt/csv`.
- (d) no feed file, a dead port, a wrong SHA-256 (dropped, the part removed), a GitHub address (refused): one log line
  each, the program runs on, packages\ left empty. `run-d-*.txt`.
- (e) the installed layout hidden without the variable: no update line; a dev copy: off with the variable ("not an
  installed copy"), silent without; `--data`: off. `run-e-*.txt`.
Not run: an HTTPS feed (GitHub: not allowed), Update.exe itself, a race's end look (a Solo race outlasts 170 s), the
registry store (only the table), Linux.

Linux: since native/r070-linux (2026-11-20) the package is Velopack's AppImage and the updater is on in an AppImage
copy: "The Linux package" below.

### The rehearsal plan: launcher 0.6.5 -> native, on a throwaway channel (not run; the owner decides when)

Why not on the owner's own account: the real pack id is shared with the installed launcher
(%LOCALAPPDATA%\Piconet.Launcher), the launcher keeps its data in %LOCALAPPDATA%\fzgx-launcher whatever its pack id,
Setup makes shortcuts named after the pack's title, and both programs register .fzrp in the user's own classes. So the
rehearsal runs in a **separate local Windows account** (or Windows Sandbox, if this Windows has it): everything below
writes only inside that account's profile and its HKCU. The launcher's feed is fixed in 0.6.5 (Branding.UpdateFeed:
GitHub, latest release): a local feed cannot reach its look, so step 5 hands it the package as its own download would.

1. Make the account (owner, as administrator): Settings > Accounts > Other users > Add, "PiconetRehearsal", local, no
   Microsoft account. Writes: a new user and C:\Users\PiconetRehearsal at its first sign-in. Undo: remove the account
   (Settings > Accounts > Other users > Remove, "Delete account and data").
2. The old version, repacked under throwaway names (WSL, in a new folder; reads the 0.6.5 release's installer folder,
   writes nothing there): `vpk "[win]" pack --packId Piconet.Rehearsal --packVersion 0.6.5 --packDir
   /mnt/d/FZero/release-060/work/release/v065b/installer --mainExe Launcher.App.exe --packTitle "Piconet Rehearsal"
   --channel rehearsal --aumid Piconet.Rehearsal --outputDir ~/projects/platform/rehearsal/feed` (DOTNET_ROOT=~/.dotnet).
   Writes: that folder only. Undo: delete it.
3. The new version, from the newest menu-dev build: `port/native/app/tools/package.sh BUILD ~/projects/platform/rehearsal/native
   --pack-id Piconet.Rehearsal --channel rehearsal --version 0.7.0`. Writes: that folder only (the full package
   Piconet.Rehearsal-0.7.0-rehearsal-full.nupkg). Undo: delete it.
4. In the account: run `Piconet.Rehearsal-rehearsal-Setup.exe` (from step 2, copied to its Downloads). Writes:
   %LOCALAPPDATA%\Piconet.Rehearsal (Update.exe, current\, packages\ with the 0.6.5 full package, Piconet Rehearsal.exe
   stub), Desktop and Start menu "Piconet Rehearsal" shortcuts, HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Piconet.Rehearsal,
   the 0.6.5 hooks' HKCU\Software\Classes\.fzrp and \Piconet.Replay; Setup then starts the launcher, which writes
   %LOCALAPPDATA%\fzgx-launcher (its data). Check: the launcher opens and says it is up to date or cannot reach updates
   (its channel "rehearsal" is not on GitHub). Close it.
5. The jump, as the launcher's own download and "Restart to update" do it: copy the step 3 nupkg into
   %LOCALAPPDATA%\Piconet.Rehearsal\packages\, then (cmd in the account)
   `"%LOCALAPPDATA%\Piconet.Rehearsal\Update.exe" apply --package "%LOCALAPPDATA%\Piconet.Rehearsal\packages\Piconet.Rehearsal-0.7.0-rehearsal-full.nupkg"`.
   Velopack runs `Launcher.App.exe --veloapp-obsolete 0.6.5`, swaps current\ to the native package, runs
   `Piconet.exe --veloapp-updated 0.7.0` (the file types now name current\Piconet.exe; the stub Launcher.App.exe beside
   current\ removed: but the 0.6.x stub is `Piconet Launcher.exe`, see "The rehearsal" below) and starts Piconet.exe;
   it makes the stub Piconet.exe and re-points the shortcuts (FINDINGS' reading of Velopack: unverified until this step). Writes: current\
   replaced, packages\ (+ the nupkg), the classes values, %LOCALAPPDATA%\Piconet and Documents\Piconet (native's own
   data: it does not read fzgx-launcher's, so it asks for the disc). Check: the shortcuts start Piconet;
   `reg query HKCU\Software\Classes\Piconet.Replay\shell\open\command` names current\Piconet.exe; `.fzmode` too;
   a .fzrp double-click opens Piconet; no Launcher.App.exe beside current\.
6. The native's own update: make a 0.7.1 package (step 3 with `--version 0.7.1 --from` the step 3 folder), serve its
   feed folder on 127.0.0.1 from WSL, and start Piconet in the account with `PICONET_UPDATE_FEED=http://127.0.0.1:PORT`
   and `PICONET_UPDATE_APPLY=run`; let it download (the log under %LOCALAPPDATA%\Piconet\Logs says so), choose EXIT.
   Writes: packages\ (+ 0.7.1), then Velopack swaps current\ again and runs the hooks. Check: the next start says 0.7.1
   in its first log line's package (`updates: on: ... 0.7.1`).
7. Undo: Settings > Apps > "Piconet Rehearsal" > Uninstall (runs `Piconet.exe --veloapp-uninstall`: the file types
   released; Velopack removes %LOCALAPPDATA%\Piconet.Rehearsal, the shortcuts and the Uninstall key), delete
   %LOCALAPPDATA%\fzgx-launcher, %LOCALAPPDATA%\Piconet and Documents\Piconet in the account, then remove the account
   (step 1's undo), and delete ~/projects/platform/rehearsal.

The GitHub half (the launcher's look and download reaching a release) is not in this plan: it needs files uploaded to
the public repository's latest release. The launcher's code for it is unchanged since 0.5 -> 0.6.

### The rehearsal: 0.6.5 -> native, on the owner's account without installing (native/r070-rehearsal, 2026-11-20)

The plan above needs a separate Windows account; this rehearsal ran what can run without one, in hand-made layouts
under `D:\FZero\r070-rehearsal` (throwaway pack id `Piconet.Rehearsal`, channel `rehearsal`), every process with
LOCALAPPDATA, APPDATA, USERPROFILE, TEMP, TMP and the program's PICONET_* roots inside the layout. No Setup.exe, no
`Update.exe apply`, nothing installed. The full record (commands, log lines, verdicts): `~/projects/release-070/rehearsal/REHEARSAL.md`.

- **0.6.5's side**: `vpk pack` of the 0.6.5 installer folder under the throwaway id (2907 entries; against the real
  package only the nuspec, the stub's name, sq.version and Squirrel.exe's icon resource differ); the layout: its files
  as `current`, the REAL 0.6.5 package's Squirrel.exe as `Update.exe`, the stub as `ROOT\<title>.exe`, the full
  package in `packages`.
- **The feed's first jump is a delta.** The launcher's Velopack.dll (1.2.161, read with ilspycmd: `UpdateManager.
  CheckForUpdatesAsync`, `CreateDeltaUpdateStrategy`, `DownloadUpdatesAsync`) takes the deltas when its own full package
  is in `packages`, at most 10 of them, their sum not above the full package; release.sh's `--from` delta is 99.6% of
  it, so a 0.6.5 player downloads the delta and the launcher runs `Update.exe patch --old BASE --output TARGET.partial
  --root ROOT --delta DELTA`. That command, run with 0.6.5's own Update.exe: 1 delta patched in 11.3 s, the package's
  32 entries equal the feed's 0.7.0 full package's.
- **A chain of two deltas**: a 0.7.0 copy (the program's own updater, hidden, a feed on 127.0.0.1 listing 0.6.5,
  0.7.0, 0.7.1, 0.7.2): "0.7.2 found; downloading 2 delta packages from 0.7.0 (0.24 MB ...)", the server saw the feed
  file and the two deltas only, "0.7.2 is ready: built by Velopack from 2 delta packages ... in 7.1 s"; 32 of 32 entries
  equal. Velopack then left only the 0.7.2 full package in `packages`. Update.exe patch, started by the program, logs
  to `%USERPROFILE%\AppData\Local\velopack\velopack_ID.log` (started by hand with no such folder: TEMP): a test must
  point USERPROFILE into its root (the November 17 tests did not; where their patch log went is unverified).
- **The take-over** (a hidden first start with a 0.6.5 launcher folder made from the owner's data copy): settings.json
  (52 of 52 values equal, discPath added by hand), 7 replays, the card's save, 1 ghost, 1 game replay and the newest of
  3 emblems arrived byte for byte; the save gave 57 tickets; the second start took nothing.
- **Not run: `Update.exe apply`.** From Update.exe's own strings (no Velopack Rust source on this PC): apply writes
  HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\ID ("Writing uninstall registry key", "The app ID has
  changed, removing old uninstall registry entry"), finds and renames or re-targets .lnk files in the Desktop and Start
  menu known folders (shortcuts.rs), checks and may install prerequisites (prerequisite.rs; its help: "installing
  prerequisite runtimes if necessary"), and runs the hooks. The 0.6.5 launcher's `--veloapp-obsolete` (VelopackApp.Run,
  read) writes `velopack\velopack_Piconet.Rehearsal.log` under .NET's LocalApplicationData. None of these can be kept
  inside a folder on the owner's account: steps 4-7 of the plan above stay for a separate account.
- **The stub.** vpk names the stub `PackTitle ?? PackId` + ".exe" (WindowsPackCommandRunner, read): the 0.6.x
  packages carry `Piconet Launcher_ExecutionStub.exe`, so an installed launcher's stub is `ROOT\Piconet Launcher.exe`,
  not `Launcher.App.exe`, which `app_install_hook` removes. Run alone with the test's classes file, `--veloapp-updated`
  left `ROOT\Piconet Launcher.exe` in place. Not changed: whether removing it is right depends on what apply does with
  the old "Piconet Launcher" shortcuts (unverified), so it waits for the account rehearsal.

### Handover (2026-11-17)

Commits on native/update: 74a42694 (package.sh, notices), 49d3c833 (hooks, file types), 2dbe0911 (the updater), then
these docs. Test tools outside the repo: ~/projects/platform/update-work/bin (mkbuild.sh, mklayout.sh, upd-run.sh,
serve.sh, slowserve.py), the evidence beside them; the two test packages in update-work/pkg-A and pkg-B.

### The bridge: the home moves to piconet-native (native/rel-bridge, 2026-11-29)

The owner: "Yes, we will be doing a bridge. And releasing this as piconet-native." (handbook/app.md "The bridge" is the
current truth.) `UPDATE_FEED` is now piconet-live/piconet-native's latest release, still the one place; release.sh's
home (REPO, the site's links, the live check) is piconet-native, and `--bridge-launcher` (0.7.0 alone) also publishes
the Windows feed's three files in piconet-launcher, marked latest, after the home's release and only once the home's
own address lists 0.7.0, so an installed or portable 0.6.5 (whose feed is piconet-launcher's, built in) updates into
0.7.0, which then looks at the home. Choices: one upload path for both repositories, gh with the files named (`gh
release create --draft`, then `gh release edit --latest`), in place of 0.6.5's `vpk upload github`, which uploads every
asset the feed lists and so cannot leave Setup and the zip out of the bridge; one `net()` with the repository as its
argument; the home's live feed may answer "not found" for 0.7.0 only (its first release). Proofs, all without the
network: `tools/release-test.sh DIR` (new; there was no test file of release.sh before, only the dry runs written
down above): 16 of 16 rows on 1e820258 (the 0.7.0 plan with the bridge and its order, the site's links, the refusals:
no --from, a version after 0.7.0, not newer than --from's or piconet-launcher's newest, --from's newest not
piconet-launcher's, piconet-launcher not found; the whole fake publish in order; the bridge held while the home's
address does not answer; a 0.7.1 plan and a plain 0.7.0 publish naming piconet-native alone). The program (Windows,
build 1e820258aa65), hidden, from a hand-made installed layout (`D:\FZero\rel-bridge-bin\inst`, throwaway id
Piconet.Test, every user folder inside it): a feed on 127.0.0.1 answering 404 to everything (as the address answers
until piconet-native has a release): one request, `updates: the look found no answer
(http://127.0.0.1:48731/releases.test-native.json: The requested URL returned error: 404); tried again later`, the
stage FAILED (Options: "Couldn't check", "No answer. It tries again later."), no box, no second request, the menu ran
to its 1200 frames, exit 0; a dead port: `Failed to connect ... Could not connect to server`, the same; a local feed with
0.7.1 (the November 17 pkg-B): `0.7.1 found; downloading 1 delta package from 0.7.0 (1.43 MB ...)`, `0.7.1 is ready:
built by Velopack from 1 delta package ... in 6.2 s`. A hidden start with no feed override says `updates: off: a
hidden run`: by design no test start ever takes the real feed (APP_TEST_START_AS_PLAYER without a test's feed does not
look), so GitHub's own 404 was not seen. Not run: the two-delta chain (no 0.7.2 package here), any real upload.

## A crash, and the last resort on Linux (native/startfix, 2026-11-17)

handbook/app.md "The start" is the current truth; this is how it was decided and proved.

- **Where.** A crash is what the fault reporter takes (sim_os_win.c's vectored handler and unhandled-exception
  filter, sim_os_posix.c's SIGSEGV/SIGBUS/SIGFPE handler): it already wrote the what, pc, address and stack and then
  ended the process. Its new last call, `sim_os_crash_hook` (sim_os.h), is `app_crash.c`'s, after the report's line
  and before the unchanged exit (70; 73 for a Windows division trap; land.sh's start check, exact-gate.sh and
  wincheck read those codes and the `sim: ...` / `app: STOP` lines, so neither moved). Faults handled in front of the
  reporter (app_worker.cpp `OnFault`: W and the replay front; port/core page_guard.cpp; app_partial.cpp) return before
  it is reached. `on_trap` is untouched (its convention is exacthaz's item; the trap run below shows its line).
- **No recomp design to port.** The runner (port/moderngekko, the core) has no unhandled-exception filter or dump
  writer (grep MiniDumpWriteDump / SetUnhandledExceptionFilter: none); the launcher's LastResort.cs is the model for
  the words (one notice a run, the log by its place).
- **Safe where it runs.** The crashed thread may hold the heap's, the CRT streams' or the loader's lock, so the hook
  allocates nothing and takes no lock: the words are made at the start (`app_last_resort_words`), lines go out by
  WriteFile/write. The dump and the box need locks, so a thread made at the start does them, woken by an event (a
  pipe on Linux): Breakpad's in-process design. Windows waits 25 s at most for the dump (its writer another process), then for the box (a player
  closes it). A fault in the hook: Windows' reporter says "a fault while the fault before it was reported" (exit 70);
  on Linux the hook unblocks the fault signals first, so it is a second report and exit 70, never a silent kill.
- **The dump.** dbghelp's MiniDumpWriteDump (linked as app_watch.c links it), MiniDumpNormal + MiniDumpWithThreadInfo
  + MiniDumpWithUnloadedModules with the exception record: ~270 KB. Since 2026-11-19 (native/crash-path) it is
  written from another process, the program started again (the exception's pointers read from the crashed process:
  ClientPointers), as Microsoft advises: made at the start, suspended, in a kill-on-close job (`--crash-dump PID ASK`),
  resumed at the crash, which then allocates nothing. Started at the crash instead (`--crash-dump PID TID EP FILE`,
  the fallback) its CreateProcess waited for the heap's lock: APP_TEST_CRASH=F,heaplock had no dump in 3 of 3; in-process it stalled in 3 of 8
  faults (the writer suspends the other threads, then waits for a lock one of them holds: 0 bytes, the process alive
  until its cap), and the process now ends by TerminateProcess (sim_os_exit), never ExitProcess. `APP_PATH_LOGS/piconet-crash YYYY-MM-DD
  HH.MM.SS.dmp`, " (2)".. on a second in the same second; at the start the oldest are removed so a crash makes at
  most five. No folders (a hidden test without PICONET_*): "crash: no dump: no Logs folder".
- **Linux's box is SDL's, in a process of its own.** The first try called SDL_ShowSimpleMessageBox on the crash's
  thread: the box never came and the run ended "malloc(): unsorted double linked list corrupted". SDL wants its main
  thread (Aurora's present thread pumps SDL's events on the same X connection; SDL_ShowMessageBox touches the
  keyboard, cursor and mouse state first). So the program starts itself again (`/proc/self/exe --last-resort-box
  LIBRARY TEXT`, posix_spawn, waited for): a process with one thread loads aurora-present, shows the box (no
  SDL_Init; SDL's X11 box tries zenity first, then draws its own) and ends. Before aurora-present is loaded (a
  refusal at the start) and for the processor check (aurora-present is x86-64-v3 code): the desktop's zenity,
  kdialog, xmessage in that order, found on PATH, never installed; none: standard error only. SDL's X11 box leaves
  WM_NAME empty here (the C locale): a test finds it by size, not by name.
- **The box's rule** is one test with the window's: `app_start_no_box` (entry_cpu.c) says why none may be shown: a
  hidden or headless start (RECOMP_NO_SHOW, AURORA_HIDDEN_WINDOW, neither --show nor a player's start, Linux with no
  display), or WSL's desktop display (`app_start_wsl_desktop`, which app_window_sdl.c's guard now calls).

**Checks** (2026-11-17, builds of 4926cb87's tree; the lines are in the runs' logs, kept in
~/projects/platform/startfix-runs/evidence/):
- Windows, a hidden player's start (run-player.sh model, throwaway non-ASCII folders, ISO read only),
  `APP_TEST_CRASH=300`: `sim: fault: exception 0xC0000005 at pc 0x004821B1, address 0x00000008 (the program's code)`,
  the stack line, `crash: the program stopped on the fault above, on the game's thread, frame 300`, `crash: the dump
  is D:\FZero\startfix-w1\Profil-é-日本\Local\Piconet\Logs\piconet-crash 2026-11-17 08.39.13.dmp (276943 bytes)`,
  `last resort: "Piconet stopped because of an error." (no message box: a hidden or headless start)`. The dump
  opened with cdb.exe (Debugging Tools on the PC): "Access violation - code c0000005", `.ecxr` at
  `piconet_native!app_crash_frame+0xe1` called from `app_frame+0x3e2`. Redirected runs: game rc 70; `,thread` rc 70
  "on thread 11124 (not the game's)" with its dump; `,trap` rc 73 with on_trap's `app: STOP: arithmetic trap` line
  and a dump; `,nested` rc 70 with "a fault while the fault before it was reported".
- Windows, no crash: `land.sh --check` on the same build: start check passed (exit 0, 14 course switches, 5291 of
  5293 drawn). A replay (m102) with the scrubber on: `undo log: guard off: 41 first writes caught` and `190 first
  writes caught` (page-guard faults, handled on the game's and the front's threads), the front edge's context "0
  faults given up", 0 steps differed, rc 0, no crash line. No existing test makes W give a job up on purpose; that
  path is the same handler (`OnFault` resumes at `FaultExit`) before the reporter.
- Linux, headless (RECOMP_NO_SHOW): game, thread, trap, nested all rc 70 with the same lines (no dump: the system's
  core file). Inside xwrap88's private Xvfb, `--show`, `APP_TEST_CRASH=300` (and `,thread`): `said in SDL's message
  box (a process of its own)`; a test client (XQueryTree) saw the box mapped, 240x82 at 360,152, sent
  WM_DELETE_WINDOW, the box went in 0.2 s and the program ended rc 70. With `WAYLAND_DISPLAY` named there (the WSL
  guard): no window, `(no message box: WSL's desktop display (PICONET_WSLG=1 allows it))`, no box seen.
- Linux processor check (`APP_TEST_NO_AVX2=1`, rc 75): in the private X server with no helper "no zenity, kdialog or
  xmessage showed it"; with a stub `zenity` first on PATH (a script that records its words) "said by zenity" and
  the stub got `--error --no-markup --title=Piconet --text=Piconet can't run on this PC: ...`; on WSL's display
  (:0), --show or a player's start, the same stub on PATH: "no message box (WSL's desktop display ...)" and the stub
  never ran; hidden: "no message box (a hidden or headless start)". A refusal before Aurora (no disc, shown, private
  X server, the stub): the last resort said by zenity.

## Package, notices, version, icon and four Options rows (native/pkground, 2026-11-17)

(handbook/app.md "Updates and the package" and "Discord status", menu.md "Options" are the current truth.)

- **No portable zip.** `tools/package.sh` passes vpk's `--noPortable` (a hidden vpk 1.2.161 option, `vpk pack -H`) and
  stops if a portable file is in the feed anyway. Why: Velopack's portable copy keeps its files in Documents like an
  installed one, so it is not a portable copy and is not shipped. Proof: a package of update-work's build-A into a new
  folder made the full package, Setup.exe, RELEASES, assets and releases json, no Portable.zip
  (assets.test-native.json lists only Installer and Full).
- **The runtime libraries' notices** (THIRD-PARTY-NOTICES.md "The runtime libraries", made by a script that read each
  text from its file: ~/projects/aurora-dlcache/deps-win-src (the dependency sources Aurora's Windows build compiles,
  `FETCHCONTENT_SOURCE_DIR_*` of ~/projects/aurora-live/build-win.sh) and the Aurora tree in aurora-live's recompcore).
  What is in aurora-present.dll was read from build-win/build.ninja's link line: GXRuntime (GPL-3.0-or-later, the
  program's own licence) with Aurora (MIT), Abseil, {fmt}, FreeType (taken under the GPL, as its licence allows),
  Dear ImGui, magic_enum, SQLite, xxHash, Zstandard; Tracy is linked but compiled out (TRACY_ENABLE off: its one
  source is inside `#ifdef TRACY_ENABLE`), nod not linked (render1-vk39, 2026-11-26: Tracy and magic_enum since taken out of
  the renderer and its notices). Then Dawn (BSD-3, from its headers: the package has no
  licence file), SDL3, libpng, zlib-ng, the fonts (OFL, in fonts/OFL.txt), Apache 2.0's text once. Not in the file,
  because no text was found on this PC (DXC's two since gone, 2026-11-24): dxcompiler.dll (its strings say "Apache License v2.0 with LLVM Exceptions";
  the exception's text is not on disk), dxil.dll (Microsoft's, no licence file), the VC runtime (Microsoft's
  distributable code: VS's Redist.txt only points at a web page), and the libraries Dawn compiles into its DLL.
  The launcher's own notices file has only m-overlay (nothing to reuse).
- **The crates' notices in velopack_libc.dll** (THIRD-PARTY-NOTICES.md "velopack_libc.dll: the Rust crates",
  2026-11-17, the owner allowed the downloads, in two rounds): 61 packages, each text from the crate's own package of
  that version on crates.io (`~/projects/velopack-libc/licences/`: one folder per download, its README has every URL,
  SHA-256 and SPDX expression; the scripts in `~/projects/velopack-libc/tools/`). 41 are the ones the DLL names with
  versions. 20 more (19 crates the static library's symbols name without a version; getrandom is in twice, 0.2.17 and
  0.4.3) are pinned by Velopack's own `Cargo.lock` at its 1.2.161 tag; that lock also holds 40 of the 41 at the same
  versions with the same checksums (the one it lacks, rustc-demangle, is the Rust standard library's own dependency).
  52 are MIT or offer MIT among a choice (MIT taken): each one's copyright lines, the MIT text once (the files have
  the same words), and the `COPYRIGHT` files of rand, rand_core and utf8_iter. ring (ISC, with BoringSSL's and
  fiat-crypto's parts under Apache 2.0: the Apache text stays once, at the end), rustls-webpki and untrusted (ISC),
  subtle (BSD-3-Clause), icu_collections, icu_normalizer, icu_properties and zerovec (Unicode-3.0, one text) and
  zlib-rs (Zlib) have their own texts in full. No package has a NOTICE file. The Rust standard library: the DLL was
  built by rustc 1.101.0-nightly (c1070d693 2026-09-28) (the release's static library says so; the DLL's strings
  only say "nightly"), which has no release tag, so its `COPYRIGHT` and MIT line are the Rust repository's at that
  commit. Still not in the file: Rust's `COPYRIGHT-library.html` (the standard library's own third-party parts; it
  comes only with Rust's binary releases, not fetched).
- **The version in the online hello.** net_lobby.cpp's `kLine` is `APP_LINE` and the link's user agent
  `"piconet-native/" APP_VERSION` (app_version.h, so a version change is one line); `OwnBuild()` unchanged. The status
  feed's own fetch keeps its plain "piconet-native". Proof: both builds hold the string `piconet-native/0.7.0`
  (was `piconet-native/` + "0.7"), net/tests/run.sh passes (it now takes PROTOCOL_GENERATED like the builds, for a
  fresh worktree's empty external/protocol). The local-server lobby run (tools/seam-online.sh) was refused by the
  permission system and not run.
- **The program's icon.** `app/piconet.ico` is the launcher's own `Launcher.App/Assets/Icon/app.ico` (byte for byte,
  nine pictures); `app/piconet-native.rc` makes it icon group 1, compiled by the LLVM on disk's `llvm-rc
  /no-preprocess` into a .res that lld-link takes as an input (app/build-win.sh, tools/fastbuild.py's `wrc` edge).
  package.sh passes it to vpk by default (Setup.exe's and the shortcuts' icon). Proof: `llvm-readobj --coff-resources`
  of the built exe lists ICON (9 entries), GROUP_ICON (ID 1) and the MANIFEST still; the package's Setup.exe now holds
  ICON and GROUP_ICON (before: VERSIONINFO and MANIFEST only) and the full package carries setup.ico (177713 bytes);
  `land.sh --check` on the build passed (91 s, 12 course switches). The window carries it too (the
  taskbar, Alt+Tab): app_window.c `app_window_open`'s class takes `hIcon` / `hIconSm` from icon group 1.
- **The package's libraries** (main's decision 2026-11-17: the Visual C++ runtime is the installer's prerequisite,
  system DLLs are not copied in; **the prerequisite was dropped on 2026-11-20**, see "No Visual C++ prerequisite" at the
  end of this section's list). Found: `aurora-present.dll` imports `MSVCP140_2.dll`, which no build folder and no
  package carries (it loads on this PC from System32: the VC++ runtime is installed here). `tools/imports-check.sh DIR`
  lists every import of DIR's .exe and .dll files (llvm-readobj, plain and delay-loaded) as shipped, part of Windows
  10+, or the Visual C++ runtime's, and fails on any other name; package.sh runs it on the pack folder and passes
  `--framework vcredist143-x64`. On menu-dev's build cab63d6c: the program imports ADVAPI32, bcrypt, CRYPT32, dbghelp,
  GDI32, IPHLPAPI, KERNEL32, Secur32, SHELL32, USER32, WS2_32, the C runtime's API sets, MSVCP140, VCRUNTIME140,
  VCRUNTIME140_1; the DLLs add IMM32, ole32, OLEAUT32, SETUPAPI, VERSION, WINMM, dxgi, ntdll, core API sets, each
  other, and `MSVCP140_2.dll` (aurora-present.dll alone): "PASS", one name from the prerequisite alone. A folder
  with libpng16.dll and no zlib1.dll: "zlib1.dll(UNKNOWN)", exit 1. A test package (Piconet.Test, test-native,
  nothing uploaded): vpk's log "Runtime Dependency: vcredist143-x64", the nuspec
  `<runtimeDependencies>vcredist143-x64</runtimeDependencies>` (logs: ~/projects/platform/pkground-work/pkg6*.txt,
  pkg6-vpk.log). Not verified (no Setup or Update.exe is ever run here): Setup's fetch and install of the runtime.
- **MSVCP140_2.dll shipped** (main, 2026-11-17, after the entry above: an update from the 0.6.x launcher runs no
  Setup, so the prerequisite never reaches that player). land-lib.sh `VC_DLLS="MSVCP140_2.dll"`, taken at each landing
  from the runtime folder when it has it, else from `VC_REDIST` = `C:\Program Files (x86)\Microsoft Visual
  Studio\18\BuildTools\VC\Redist\MSVC\14.51.36231\x64\Microsoft.VC145.CRT` (`vc_dll`): the folder the four VC DLLs of
  `DLLS` came from (SHA-1 of MSVCP140, MSVCP140_ATOMIC_WAIT, VCRUNTIME140, VCRUNTIME140_1 in menu-dev's build equal
  that folder's files; the 2022 tools' 14.44 folder differs), not System32. `DLLS` itself is unchanged, so runtime
  folders made before (agents' `--runtime` folders, older builds) still pass `has_dlls`. land.sh stages it, mirrors it
  to the top, and runs imports-check.sh on the staged build (a missing library fails the landing); wincheck.sh puts
  it in a run folder; package.sh requires and packs it. imports-check.sh now fails on a Visual C++ runtime import
  that is not in the folder ("NOT-SHIPPED"); the prerequisite stays for new installs. The landing of this change ran
  the old land.sh (native/dev's copy runs a landing), so the first build carrying the file is the landing after it.
- **No Visual C++ prerequisite** (main, 2026-11-20, undoing the 2026-11-17 decision above; native/r070-vcredist).
  package.sh no longer passes `--framework vcredist143-x64`. Why: the program loads the runtime only from beside
  itself (app-local, which Microsoft supports), and with the prerequisite declared Setup and every `Update.exe apply`
  check for the installed runtime and install it when missing, which asks for administrator rights; the program's
  own apply is `--silent` (the rehearsal's finding: an update on a PC without the runtime could fail for a library
  the program never loads from there). Proof on the package of build 02994407 (packed for real with the throwaway
  id, nothing uploaded): the import tables read with objdump, each packed file against the package's own files:
  Piconet.exe MSVCP140, VCRUNTIME140, VCRUNTIME140_1; aurora-present.dll those and MSVCP140_2, MSVCP140_ATOMIC_WAIT;
  dxcompiler.dll MSVCP140,
  VCRUNTIME140, VCRUNTIME140_1; SDL3.dll, libpng16.dll, zlib1.dll VCRUNTIME140; dxil.dll and velopack_libc.dll none:
  all five names are in the package, none missing; no CONCRT or VCOMP import anywhere. Velopack's own Update.exe and
  stub import no Visual C++ library (static). vpk's log has no "Runtime Dependency" line and the nuspec no
  `runtimeDependencies`. imports-check.sh runs at every landing and before every pack and stops both on a missing
  one: it is the standing check. Not seen: a start on a PC that really has no runtime installed (this PC has it).
- **The four Options rows and the Solo card** (after the round, 2026-11-17; handbook/app.md "Discord status" and
  "Updates and the package", OPTIONS.md). ONLINE "Discord status"; GAME "Update automatically", "Check for updates",
  "Restart to update". `app_settings` has `show_on_discord` and writes it and `autoUpdate`. A Solo race's card:
  "Racing solo" + the course (app_direct.c `app_direct_race_is_practice` tells it from a Practice).

## The notices of every shipped part (native/r070-release, 2026-11-20)

(handbook/app.md "Known open" has what is still missing. Since 2026-11-24 dxcompiler.dll and dxil.dll, named below, no
longer ship and their notices are gone: the renderer is Vulkan only, native/render1-b8 a946227.) A package made by package.sh (Piconet.Test, nothing
uploaded) was listed and each third-party file traced to its source on this PC; THIRD-PARTY-NOTICES.md gained:
Zstandard 1.5.8 and xxHash 0.8.3 compiled into the program (Dolphin's Externals, fastbuild.py ZSTD_DIR/XXHASH_DIR);
Velopack's Update.exe (`Squirrel.exe`), the start stub (`Piconet_ExecutionStub.exe`) and Setup.exe by name, and the
81 crates their files name (32 shared with velopack_libc.dll, texts above; 49 listed without texts); Dawn's package
version and what its DLL holds (Tint, Abseil, SPIRV-Tools v2026.3 by its RTTI and version string); dxcompiler.dll
1.9.0.1 (Apache-2.0 WITH LLVM-exception by its own headers; the exception's text from the Rust toolchain's SPDX
texts); dxil.dll 1.8.2502.11 (bytes equal the Windows SDK 10.0.26100.0 bin\x64 copy; the SDK licence's Distributable
Code section, read from sdk_license.rtf with Windows' own RichTextBox); SDL 3.4.20 (built in ~/projects/sdl-work) with
HIDAPI's and yuv2rgb's licences and libusb 1.0.29 (LGPL-2.1-or-later, its COPYING) linked into SDL3.dll; the Visual
C++ runtime (bytes equal VC_REDIST's; Redist.txt only points at a web page, as does vc_redist.x64.exe's own theme,
read from its UX cabinet); the fonts' version and the OFL in full. ABOUT names the new rows (menu_about.c `s_known`).
Checked hidden at 1408x896 and at 2560x1440 on a copy of the owner's data (wincheck r070-about-a, r070-about-b).

## The first start (native/firststart, 2026-11-17)

Rebuilt from native/setup 8b6c08f2 (2026-11-15, 470 commits behind: its three new units brought over as files, every
hook made again in today's code, every path on app_paths.h). handbook/app.md "The start" has the current facts.

- **A new player** (no `--disc`, no usable `discPath`): the disc screen before the game boots, drawn by the program
  itself into its window (Direction D's tones, Saira from the fonts folder; GDI puts it there, Aurora takes the window
  at GXInit). Ways in: the one found (the launcher's disc or prepared game; Dolphin's game folders from Dolphin.ini
  `ISOPaths`, never in a hidden run or a test root unless `PICONET_DOLPHIN_USER` names one), CHOOSE FILE (SDL's file
  dialog), a path typed or pasted into the field under the buttons (quotes of "Copy as path" taken off; Enter checks),
  a file dropped on the window. The whole check (`disc_accept.c`) on a thread; refusals in plain words (not a disc,
  compressed RVZ/WIA/GCZ/CISO "Convert it to ISO in Dolphin", wrong game or version, modified, damaged). Accepted:
  settings.json `discPath`, the boot goes on in the same process. A disc kept before that is gone or unreadable: the
  same screen, saying so. Esc or the window's close ends the program.
- **A launcher player** (after 0.6.x updates itself into native): `app_setup_take_launcher` + `app_setup_take_settings`
  (handbook). Where the 0.6.5 launcher kept things (Launcher.Core `DataFolders.cs`, `DiscPrep.cs`, `ModLibrary.cs`,
  `RecompLaunch.cs`): `settings.json`, `replays` (unless `replayFolder` names the player's own folder elsewhere, which
  stays theirs), `recomp-user` (Config; GC/USA/Card A the save, emblems, ghosts as .gci), `recomp-game` (the prepared
  game), `Mods` + mods.json. It had no Modes folder (a host picked a .fzmode from their own files) and no emblem files
  beside the card's. Their disc: the image `discPath` names when it still reads, else the prepared game read in place,
  else the disc screen.
- **The take-over's own marker, its copies after the window (native/r070-fix-a, 2026-11-20).** Until then our
  settings.json was the marker, written first; the replays and the whole Mods library were then copied on the main
  thread before the window opened: a big library showed nothing, a player who ended the process left the rest untaken
  for good, and a settings.json deleted later took over again and put 0.6.5's save and emblem over 0.7's progress
  (`progress_import` at the start, menu_progress.c). Now: `launcher-taking.txt` (written first: the folder, and
  whether the Mods library is taken, decided while we have no `mods.json`) and `launcher-taken.txt` (written last, by
  the copies' thread, when both copies are whole) beside settings.json; settings.json only when we have none, its
  storage and disc (`app_setup_take_settings`) only then; the save and the emblem only when the native record and
  emblem are not there (`app_setup_taken_save` / `_emblem`, asked after the settings chose the folders); the replays
  and the Mods library by `app_setup_take_files`, called after `app_create_boot` (the window up, the start's Mods list
  read, so the list never sees half a library), on a thread of its own at below-normal priority. An end in the middle
  leaves `launcher-taking.txt`: the next start takes over again (`begun at an earlier start and not finished`), what is
  in counts as copied (same bytes), a half-copied file (NAME.copying) is made again.
  Proof (Windows hidden, muted; a hand-made installed layout `D:\FZero\r070fixa-test\LT3`, its 0.6.5 launcher folder
  `user\Local\fzgx-launcher` laid out from a copy of the owner's data as the rehearsal did (settings.json + discPath,
  7 replays, the card's save, game replay, ghost and 3 emblems under Dolphin's names) and a Mods library of 6 filler
  files (192 MB); 1500 frames a run):
  1. First start, `APP_TEST_TAKEOVER_HOLD_MS=600000` (the thread holds after the replays; the frame limit ends the run
     there): the small files, `the launcher's replays and Mods library: copied after the window is up`; the window's
     line (`window: 2560x1440 ... hidden`) before `the launcher's replays: 7 files copied`; the save taken over (57
     tickets), the newest emblem taken; rc 0; after it `launcher-taking.txt` ("mods 1"), no `launcher-taken.txt`, no
     Mods folder.
  2. The next start: `begun at an earlier start and not finished: again`, `settings.json not copied: the native
     program's own is there`, `the launcher's save ... not taken: the native save is there`, the same for the emblem,
     `replays: 0 files copied, 7 there already`, `Mods library: 6 files copied`, `the take-over is finished`;
     `progress: the record read: 57 tickets`. Byte-equal: 7/7 replays, 6/6 Mods files, the emblem (the newest of 3).
  3. settings.json deleted, the native emblem replaced by another one, `PROGRESS_TEST_TICKETS=1000` (the disc chosen by
     the setup script): no take-over at all; the record read (57) and changed to 1000 tickets; the emblem kept.
  4. settings.json AND `launcher-taken.txt` deleted (the worst case: an older build's folder): the take-over again,
     settings.json copied, `the launcher's save ... not taken: the native save is there`, the emblem the same,
     `progress: the record read: 1000 tickets`, the replaced emblem unchanged (same SHA-1), the marker written again.
- **The dialog's thread** (`app_dialog.cpp`): Windows: SDL starts a thread of its own for the system's dialog
  (SDL_windowsdialog.c), any caller is fine. Linux: the portal dialog uses SDL's D-Bus session connection, the one
  SDL's event pump reads on Aurora's thread: the call is handed to SDL's main thread with `SDL_RunOnMainThread`
  (not waited for), as app_window_sdl.c's calls are; before SDL's video is up it answers "no dialog". Read, not run
  (a real dialog is a window on the desktop).
- **Hooks in shared files:** app_main.c `start` (`--setup-script`, the take-over before `app_settings_open`, the disc
  screen before the disc is opened, `app_frame_number` during the screen); app_window.c (`app_window_typing_early`,
  `app_window_drop_to`, `app_window_post_drop`, `app_window_blit`, `app_window_blits`; WM_DROPFILES gives its first file
  to `app_window_drop_to` when set); app_window_sdl.c (the same names, no picture); app_paths.c/.h
  (`app_paths_launcher_data`); app_paths_move.c (`app_copy_now`); app_dialog.cpp; both build lists.
- **Tests:** `--setup-script FILE` ("FRAME drop PATH | choose PATH | type TEXT | paste TEXT | enter | keys KEYS | shot
  FILE.png"; the frame limit counts the screen's frames too).
- **Checked** 2026-11-17, hidden, throwaway folders named `Profil-é-日本` (scripts and logs in
  ~/projects/platform/firststart-work: run-first.sh, run-linux.sh): Windows new player (a wrong file refused "This is
  not a GameCube disc image.", a fake RVZ refused as compressed, the ISO's quoted path typed and accepted in 1.9 s,
  `discPath` written, 2292 of 2292 frames drawn, rc 0); a kept disc that is gone (the screen says so, the ISO dropped
  as a real WM_DROPFILES, accepted); a hand-made launcher folder (straight to the menu: settings, 2 controller files, 2
  replays and the emblem taken, the launcher's folder byte for byte as before, no disc screen); its second start takes
  nothing. Linux headless by script: the same new-player and launcher cases (a link in the launcher's replays left
  out). Not run: the real file dialog, a real pad or keyboard on the screen, a launcher save (.gci) and a Mods
  library in the stand-in.

## The disc look behind the screen (render1-vk176, 2026-11-29)

(handbook/app.md "The start" is the current truth.) The owner's portable 0.7.0 copy with no settings showed a black
borderless window for about two and a half minutes, then the disc screen: `find_disc` walked the Disc folder, the
0.6.x launcher's data and every folder Dolphin.ini lists (the owner's: two folders on another drive, Wii first) before
the first picture, on the thread the window waits for, opening every image there for its first 256 bytes. Nothing
read a whole image; the time was the drive's time per open times the images (measured: 0.06 ms an image on D:, 3.2 ms
on a network share, a black window of 10.5 s for 3000 images there; R: itself was not probed).

The rule: nothing that reads the player's drives runs before the first picture, and nothing the player waits for is
silent. `app_setup.c` "the disc look":
- **One look, on a thread of its own** (`look_start`, below normal priority), started right after the screen's first
  picture: the Disc folder, the launcher's disc (discPath, else its prepared game), Dolphin's folders; then the Disc
  folder again each second until the screen ends (the old per-second look on the screen's thread is gone). The screen
  reads its news each frame (`look_news`); the look never touches the screen's state.
- **The cheapest test first.** Every folder is listed first; an image is opened only if its name's end is an image's
  (.iso .gcm, .rvz .gcz .wia .ciso) and its size from the listing can be a GameCube disc's (at most 1,459,978,240
  bytes, 64 MiB more for a compressed one: a Wii image is never opened), names saying F-Zero or GFZE first, plain
  before compressed. Then its id (GFZE01 at the start: offered; inside a compressed header: offered when no plain one
  is found). What is offered is checked as before (USE THIS: the whole check, the same refusals).
- **Bounds** for the whole search: 15 s (the screen keeps that clock too, so a drive that holds one open longer does
  not hold the words), 2000 images opened, 20000 names listed. The player's own file (CHOOSE FILE, a drop, a path
  typed or pasted) ends the search; a find it makes later is not offered.
- **The words**, in the Disc folder's panel (its first line; the folder's place under it with its label; the ring as
  before): "Looking for your disc in Dolphin's folders..." (or "in the Disc folder...", "in the launcher's
  folder..."), then "No disc found by itself: choose your disc file" (under gamescope: "...: put it in the Disc
  folder"). A disc found: the panel as before (name, folder, DOLPHIN / LAUNCHER / DISC FOLDER).
- The log: `the disc screen's first picture at N ms of the process`, one line a place looked in (folders listed,
  names, images that may be the disc by name and size, opened, ms), the search's end and its bound.
- Found while writing it: `qsort` with a comparator of the program's crashes on Windows (README-windows.md "Calls":
  the comparator takes the program's convention, the CRT calls it in Windows'): the order is rank by rank, no sort.

Checked (Windows, hidden, muted, through `--setup-script`; `~/projects/render1-vk176-out/tools/run.sh`; the times are
WSL's clock from the launch, load 1-8; the reproduction's Dolphin folders by `PICONET_DOLPHIN_USER`): before = stage
`rel-bridge-bin/s1` (1e82025's program), after = this change.

| case | before: first picture (= the screen) | after: first picture | after: the look's answer |
|---|---|---|---|
| no Dolphin | 0.106 s | 0.111 s | nothing, at once |
| D:, 60 Wii (4.4 GB) + 100 GameCube images (sparse) + the US disc linked | 0.072 s | 0.065 s | found 0.080 s, 1 image opened |
| D:, the same without the disc | 0.066 s | 0.054 s | nothing, 0.070 s, 100 opened |
| a network share (`\\wsl.localhost`), 3000 small images + the disc | 10.506 s | 0.054 s | found 0.094 s, 1 opened |
| the share without the disc | 9.676 s | 0.053 s | its bound: 2000 opened, 6.3 s, "No disc found by itself" |

Also: CHOOSE FILE (the script's `choose`) 1.4 s into a running look ended it ("stopped" after 426 images), the disc
accepted, the game booted (exit 0); USE THIS on the disc found: accepted in 0.9 s, booted; a compressed image found
(`F-Zero GX.rvz`): offered, refused "This image is compressed (RVZ)."; the old script's drop of a text file refused
"This is not a GameCube disc image.", then the quoted path typed and accepted; a 0.6.5 launcher folder (settings.json
discPath): taken over, no disc screen, the launcher's folder unchanged. Not run: a real dialog, a shown window (a
hidden one gets no messages to drop), the time bound reached (the opened-images bound was).

## Delta updates through Velopack's library (native/deltas, 2026-11-17)

(handbook/app.md "Updates and the package" is the current truth.) Before: our own feed reader picked the newest full
package, so every update was the whole package (88.8 MB now). Now Velopack's C library decides, and an installed copy
takes the delta packages: one landing's change is 1.43 MB (1.6% of the full package).

**The library.** velopack_libc 1.2.161, the one download the owner allowed (2026-11-17): the Velopack release's
`velopack_libc_1.2.161.zip` in `~/projects/velopack-libc` (README there: the URL, SHA-256 31de8f2c..f17c20 equal to
the digest GitHub's release lists for it). The program uses its header, the import library of the x64 DLL, and the
DLL itself as `velopack_libc.dll` beside the program (2.7 MB; it imports only Windows' own libraries).

Choices, and why:
- **The DLL, not the static library**: the program's link has `/force:multiple` and the game's tree defines C library
  names (qsort, floor, ...); a Rust static library of 41 crates in that link could reach the game's own. The DLL keeps
  its calls inside itself (the rule the C runtime is under).
- **Delay-loaded** (`/delayload:velopack_libc.dll`, delayimp.lib): nothing loads at the start (main's start does not
  grow), a folder without the DLL (a test's copy made by an older list) still runs, and the import is still in the
  program's table, so imports-check.sh insists that a build or a package ships it. net_update.cpp loads it by its full
  path beside the program before the first call (never from another folder; no library: "updates: off (...)").
- **Our fetch stays, as the library's custom source** (`vpkc_new_source_custom_callback`): the library's own HTTP
  client (ureq + rustls with its bundled root certificates) cannot be stopped mid-download, so a download could not be
  held for a race; ours is libcurl with Windows' TLS and certificates, resumes by range, and waits inside the
  library's download call while a race runs. Feed file names and package names are checked as plain names before
  they are joined to the feed.
- **The glue is a C++ unit of net/** (`net_update.cpp`): the library calls back into it, and callbacks must be plain
  Windows functions (README-windows.md "Calls": app's C units are rewritten to the other convention). Its state is one
  object never freed: the program's end calls the apply while the thread may still be in a call.
- **`vpkc_app_run` is not called**: it is Velopack's start hook (the four hook words, apply-at-start). The hooks are
  app_install.c's (proved, no window, no folder) and the apply is at the end. The price: the library logs only after
  it (a probe: `vpkc_set_logger` alone gets no line), so its reasons reach the log through `vpkc_get_last_error`.
- **net_feed lost its feed reader** (json, version order, the pick): one decision maker. It keeps the text fetch and
  the file fetch. A resume answered with the whole file was already handled (curl's range error, then from nothing).
- **Parts**: Velopack downloads to `NAME.partial` and leaves a refused one there; our fetch would take a part of the
  full size for a finished resume (the server answers 416, which curl takes as done) and the same refusal would come
  back at every look. So what a download wrote and Velopack refused is removed (kept when the program ends
  mid-download or our own fetch gave up: going on from it is right), and a part of another size than the feed says is
  fetched again once.
- **The rebuilt package is not the feed's file**: Velopack patches file by file and zips again (93057132 bytes
  against the feed's 93064745). What is equal is every entry (`cmp-nupkg.py`: 32 of 32 by SHA-256).
- **Linux** (since native/r070-linux): Velopack's Linux library by dlopen, in an AppImage copy ("The Linux package").

**package.sh**: packs `velopack_libc.dll` (it must be the folder's own file); `--from DIR` takes an earlier OUT or a
feed folder, reads the newest full package from its feed file, and after vpk checks that this version's delta is
there, listed, of the listed size; `--delta BestSpeed|BestSize` (the same change: 1.43 MB packed in 17 s, or
0.94 MB in 45 s). A refused `--from` leaves no folder. `land-lib.sh` `VELOPACK_LIBC/VELOPACK_DLL`: landings
stage the DLL (the build that first carries it is the landing after the tools' own), wincheck's run folders get it.

Proofs (hidden, muted Windows runs, <= 80 s each, from hand-made installed layouts `D:\FZero\deltas-t1..t5`: package
0.7.0's files in `current\`, its own Squirrel.exe as `Update.exe`, the 0.7.0 full package in `packages\` as Setup
leaves it; the run's LOCALAPPDATA, APPDATA, TEMP in the layout's `user\`; feeds on 127.0.0.1 stopped by their PID;
logs in `~/projects/deltas/work/evidence`, tools in `~/projects/deltas/work/bin`). 0.7.0 = this branch's build, 0.7.1 =
native/dev 2db3cac1's build: a real one-landing difference.
- t1 (delta): "0.7.1 found; downloading 1 delta package from 0.7.0 (1.43 MB in place of the full package's 88.8 MB)",
  the server saw the feed file and the delta only, "ready: built by Velopack from 1 delta package ... in 4.9 s",
  every entry of the rebuilt package equal to the feed's full package's, EXIT -> YES, the logged apply.
- t3 (the delta damaged in the feed): the full package taken in its place, ready, its bytes the feed's.
- t4 (no package in `packages\`): the full package; (the full package damaged in the feed) "Checksum did not match
  ... (expected 9A05.., actual 142B..)", nothing ready; then with a good feed and that damaged part still there: one
  refusal, the part removed, the next look downloads all of it, ready, SHA-256 the feed's.
- t5 (a feed at 40 KB/s, a Solo race from the menu): "the download held while the race runs (524288 bytes so far)",
  no request in the server's log from then until the hand-back (52 s after the first), "the download goes on", a 206
  from byte 589824, the rest arrives. The run ended while Velopack patched; the next start (t5b) fetched the delta again and was ready.
- t6 (0.7.1 in `packages\` from before, no feed answering): "ready from an earlier run" (the library's
  UpdatePendingRestart), the logged apply at EXIT.
- net_feed alone on Linux (work/feedtest): hold and resume with ranges (206), without (200: from nothing), a folder.
Not run: `Update.exe apply` and the hooks (the rehearsal's; apply would write the owner's file types), a real HTTPS
feed, two or more deltas in a chain (Velopack's `MaximumDeltasBeforeFallback` 10 is its default), a copy without the
DLL (the message is by reading), "Restart to update" through the library, frame times during the patch.

## The window on a thread of its own (native/inst-f, 2026-11-19; ~/projects/inst-threads/DESIGN.md piece F1)

Windows' window was the game thread's: a drag or resize ran Windows' modal loop there and the game stood still until the
button was let go (the owner's complaint). Now `app_window.c` makes the window on a thread of its own (`window_thread`,
GetMessage), so the modal loop runs there and the game goes on. The window procedure is split in two, as Linux's
`app_window_sdl.c` already was: on the window's thread `window_proc` answers what Windows needs at once (WM_SETCURSOR
from the look the game chose, SetCapture/ReleaseCapture, the Windowed minimum, WM_DPICHANGED's frame, the IME's context
on/off and its composition strings: IMM32 answers only the window's thread, a drop's paths, WM_CLOSE, the black erase)
and queues the rest with the Shift/Ctrl/Alt state of that moment (GetKeyState is per thread); the game thread handles
the queue at `app_window_pump` (`handle_msg`, the old procedure's body: menu keys, the keyboard's pad, typing, F1, F12,
Ctrl+V, Alt+Enter, the pointer, the place kept, focus loss, the close). The game thread asks for the cursor's look
(`WM_APP_LOOK`) and the IME's state (`WM_APP_TEXT`) by posted messages; Display mode's switch is the game thread's
SetWindowPos, which Windows sends to the window's thread (it never waits for the game, so no deadlock). Messages that
come inside the switch are marked (`sw`) so its own WM_SIZE/WM_MOVE are not taken as the player's place. The Inputs
window stays on the game thread (its drag still holds the game). `APP_WINDOW_THREAD=0`: the window on the game thread.
Tests: `APP_TEST_WINDOW_MODAL=F:MS` (the window's thread in a loop of its own, as during a drag: "the game ran N frames
meanwhile"), `APP_TEST_WINDOW_CLOSE=F` (WM_CLOSE to the own window).
Checked (hidden paced Windows runs, 2026-11-19): a 3 s loop on the window's thread, the game ran 155 frames through it
(loaded PC; before: none); Alt+Enter's switch both ways (APP_TEST_WINDOW_TOGGLE), a PNG dropped (APP_TEST_DROP: the
emblem import screen opened), the close at frame 2600 ending the program; the same in `--original-game`; typing into
MENU_TEXT_TEST's field by real key messages equal to the build before. Not checked: focus changes (a test window never
takes the focus), an IME's composition (no IME in a test), a real drag.

## The course switch's race on a thread of its own (native/inst-f, 2026-11-19; DESIGN.md pieces F2, F3)

The menu's course switch (FOR_DEMO) loaded the next race as a coroutine of the game thread, in slices of the shown
frame (8 ms budgets, 40-90 slices a switch, some 15-30 ms over): the menu hitched while it loaded. Now each instance
that is not the shown one can live on a race thread of its own (`app_races.c` "Race threads"), from its boot to its
free: the thread loads the instance's host state into its own copy of SIM_INST and runs it in goes, each until it gives
the thread back (a field's end or its service loop's wait). Instances never move between threads (TLS addresses stay in
registers across a yield), so at the cut the race does not come to the shown thread: the shown race's role goes to
the race's thread (`rt_pass` / `rt_shown_take`): the shown counts of the stream (`gfx_role_give/take`: the background's
unread bytes and the shown writes), the game thread's words (`t_game_thread`, the seam's), the gfx layer and the
window's watchdog (`app_watch_follow`). The thread that showed the old race becomes a race thread itself, the old race
its instance (the main thread's own loop on a 512 KiB stack of its own: `rt_adopt`); a live fade's outgoing fields are
its goes, waited for (`live_frame`), and it frees the old race's host buffers on itself. One thread writes the shown
stream at any moment: the giver's last write is before its post, the taker's first after its wait; `out_put` counts
writes from a thread not holding the role (`gfx: the shown stream handed to another thread (hand-over N; writes from a
thread not holding it so far: K)` with `APP_RACES_LOG=1`). The core's run-ahead and high refresh follow the shown race
with it (the core's side is per thread, `app_core_inst_runs`; nothing waits for a race thread inside the core:
`rt_pass` fails if it is called inside an entry). The Garage's instance runs on its own race thread too (its requests
waited for, `run_sync`, so its order with the menu stays the coroutine's). Each go of the switch's race runs to a field's
end past 0.25 s (`RT_SLICE_S`); the shown thread posts the next when the last is over and never waits for it, except
at its title request (the race block copied, `hold_title`) and the cut. Both sides spin 0.5 ms before they block; a go
waited for (`run_sync`: the Garage's requests, a fade's outgoing field) is spun for up to 25 ms, the core let go first.
On by default since 2026-11-19 (the first cut's cost below solved); `APP_RACE_THREAD=0` goes back to all coroutines of
the game thread, `garage` (the Garage alone), `serial` (the shown thread waits for each go: the coroutine's order, a
check); views must be on runners (`APP_VIEW_THREAD=0`: `garage`).
Still coroutines of the game thread: FOR_RACE/BACK/SHUFFLE and the lobby's gate (piece F4), the Inputs window's pump.
Shared words the switch's race now touches beside the menu got locks or atomics (TSan, Linux headless menu demo over
6 cuts: 19 warnings -> 0): the disc's race-file record (`app_dvd.c` `tell_models`), the course music table
(`app_music.c` `race_lock`), the races' phases, the demo's music and camera asks (`sim_demo.c`), the emblem setup
(`menu_emblem.c`'s words are the thread's, `__thread`: a race set up beside records them on its own thread and wears
its followed seat's emblems at its first shown frame, on the same thread), the frame and stream counters.
Measured (2026-11-19, hidden paced Windows runs of one build, owner240 settings: 240 Hz high refresh, menu demo with a
switch every 250 demo frames, 3600 frames, 0 against 1 in 8 interleaved pairs on the shared PC, 0-8 other games
running; `phase.py`/`hitch.py` in ~/projects/inst-threads-f):
- The loading left the shown thread: the frames before each cut where 0 runs the next race's boot and warm-up slices
  (25-120 slices a switch, 150-450 ms, the longest 28-42 ms) took 1.4-1.7 s of the shown thread a run; with 1, 0 ms.
  The race loads in 30-60 ms on its thread (300-390 ms when its disc reads wait), so the cut comes on time (Linux: ~20
  frames sooner than 0's).
- But the frames got worse, not better (medians of the 8 runs each): frames over 33.4 ms 28.5 -> 61.5, over 25 ms
  91.5 -> 158, p99 33.1 -> 40.8 ms; Aurora's catch-ups 70.5 -> 256 and slow pictures between (over 8 ms, the 240 Hz
  measure) 233 -> 485. On a quiet PC (2 pairs): catch-ups 5 -> 47-51, all at the cuts (about 4 frames dropped at each,
  copies cut+2..cut+7: the cut's frame 18 -> 25 ms, then three quick frames), slow pictures between 64-72 -> 661-804.
  The outgoing race's fields of a live fade, waited for on the other thread, cost ~1.5 ms more each (12.4 against
  10 ms for the first two). The Garage alone on its thread (`garage`) measured as 0 (slow pictures 219/301 against
  293/298, Garage requests 0.72 against 0.34 ms).
- Exactly one writer of the shown stream at every hand-over (12 a run, "writes from a thread not holding it so far: 0");
  the hold gate PASS (its lobby races are coroutines, F4); TSan 0 warnings over 6 cuts.
Priorities (2026-11-19, later): a race thread beside the shown frame runs below normal priority; one whose go the shown
thread waits for (`run_sync`, a boot, a free) at normal; the thread that shows the race at the game thread's (normal,
MMCSS "Games" when the window's thread had it), handed over with the role (`app_window_thread_place`;
`APP_RACE_PRIORITY=0`: all at normal, as before). 9 interleaved runs with the PC's CPU logged (typeperf, 62-92% busy
on average, alike across the modes): frames over 33.4 ms 0 17/14/0, 1 with the priorities 1/3/3, 1 without them 3/1/4;
over 25 ms 87/60/1, 4/12/13, 15/3/10; Aurora's catch-ups 10/14/4, 54/72/47, 66/9/51; slow pictures between
210/222/550, 346/158/819, 573/503/102. So with the priorities the frames are level or better, the catch-ups still
worse. The catch-ups gather at the first cut (copies ~285-300 of 1; 0's first cut comes later, at 340-370, its loading
slower): Aurora's stage log (AURORA_STAGELOG) of one run each shows 1 with six presents of 65-109 ms between copies 285
and 350 against one of 62 ms in 0: the stream thread's display-list calls (st_dl_calls, up to 96 ms) beside the render
worker's uniforms (rd_uniforms 87 ms), and swapchain acquires of 78 ms. Whether that is the earlier cut landing on
Aurora's start (its pipeline work for the next course) or the hand-over itself is open: compare the later cuts alone
(Aurora prints 10 event lines a minute: count catch-ups by copy with a longer limit) and a first cut held to 0's time.
The cause (2026-11-19, later): the first shown race's arena was never recorded. A coroutine's switch (`run`) records
it at its first switch away; with race threads the game thread never switches before the first cut, so `s_r[0].arena`
stayed zero and the cut's fork, the live fade's layer-1 frames of the outgoing race and the old race's free read a
null bias: Aurora read the outgoing race's textures and lists at host 0x80000000 and up, not its memory, hashing 12 MB
in 120-220 ms (~100 MB/s, against 13-16 GB/s in its memory), 110-220 ms a frame through the first fade, ~40 frames not
drawn. Later cuts were right (their races come from `make_in`, which sets the arena). Fix: `app_races_template` records
`s_r[0].arena = *app_arena`; the layer's 12 MB now hash in 1.1-1.5 ms. Found with Aurora's stage log (thread states,
PC samples of its FIFO thread in the content hash) and a measuring Aurora (not landed) that logs hash bytes and time by
layer. `frames.csv` now carries the XFB copies, Aurora's frames in and drawn, page faults and the working set
(`catchups.py` in ~/projects/inst-threads-f counts catch-ups by copy: the first cut, later cuts, elsewhere, without
Aurora's 10-lines-a-minute limit); threads are named ("Piconet main", "Piconet race") for the stage log.
After the fix, 4 interleaved pairs (hidden paced Windows runs, owner240 settings, 3600 frames, the PC's CPU 41-59% on
average, alike across the modes), 0 against 1: catch-ups at the first cut / later cuts / elsewhere 1/2/0, 0/0/0, 0/0/0,
0/0/0 against 0/0/0, 0/0/0, 0/0/1, 0/0/0 (before the fix 1 had 47-72 against 0's 4-14); frames over 33.4 ms (from frame
600) 0/1/1/0 against 0/0/0/2; p99 18.7-18.9 against 18.6-19.1 ms; slow pictures between 46/15/20/21 against
30/34/18/24. The first cut still comes sooner with 1 (copy 288-292 against 301-319); a run whose cut came at 358 had
stalled the same before the fix, so the earlier cut was never the cause.
Left: the live fade's outgoing fields run as waited goes (~1.5 ms more each) instead of beside the shown frame;
FOR_RACE/BACK/SHUFFLE and the lobby's gate stay coroutines (F4).

## The Linux package (native/r070-linux, 2026-11-20)

(handbook/app.md "Updates and the package" is the current truth.) What was built, the choices and why, the proofs.

**What Velopack has for Linux on this PC** (nothing downloaded): vpk 1.2.161's tool store carries `vendor/UpdateNix_x64`
(static-pie), `vendor/appimagekit-runtime-x86_64` (type2-runtime 3d17002, static: libfuse inside, only `fusermount`
needed) and its Linux pack (Velopack.Packaging.Unix, read with ilspycmd: `LinuxPackCommandRunner`, `AppImageTool`);
velopack-libc 1.2.161 carries `lib/velopack_libc_linux_x64_gnu.so` (needs libc and libgcc_s; two weak GLIBC_2.39
symbols). The system has mksquashfs. So the AppImage is vpk's own, not appimagetool's: the approved appimagetool 1.9.1
(sum checked: ed4ce84f...eb0; its runtime type2 caf24f9) is not needed, as vpk's pack makes the AppImage that its
`UpdateNix` replaces and its full package holds (`CreateReleasePackage` zips the AppImage itself).

**The AppImage** (`tools/package-linux.sh BUILD OUT`): the AppDir made by the script (a folder named `.AppDir`: vpk
takes it as it is and adds `usr/bin/sq.version` and `usr/bin/UpdateNix`), `vpk pack --runtime linux-x64 --mainExe
piconet-native --compression gzip` (vpk 1.2.161 takes gzip or xz only), the listing read back with `unsquashfs -o
OFFSET -l` (OFFSET where the runtime's ELF ends). Why everything in `usr/bin`: the program finds its fonts,
`libaurora-present.so` and the seeds beside itself (app_main.c's player start), as Windows' `current\`. The AppImage's
own `piconet.desktop` (`Exec=piconet-native %f`, desktop-file-validate passes) is the AppImage format's; the player's
registration is the program's own (below). Velopack's AppRun was not used (it copies thumbnails into ~/.cache).

**The kind of copy** (`app_install_of`, Linux rule): Velopack's Linux locator, read from the library's strings
(`/usr/bin/`, `UpdateNix`, `sq.version`, `/var/tmp/velopack`, `$APPIMAGE`, "Specified AppImage path ... falling back to
$APPIMAGE"): the program in `APPDIR/usr/bin` (the runtime's mount or extract folder) with UpdateNix and sq.version,
`$APPIMAGE` an existing file. The explicit locator the updater hands the library: RootAppDir the AppImage file,
UpdateExePath `usr/bin/UpdateNix`, PackagesDir `/var/tmp/velopack/ID/packages`, ManifestPath `usr/bin/sq.version`,
CurrentBinaryDir `usr/bin`, IsPortable on (no installer on Linux: a reading, unverified). The packages folder is
Velopack's own, not the user's local share (the brief's guess).

**The updater on Linux**: the Windows rule unchanged (a player's start, shown, not hidden, not `--data` or
portable.txt, Velopack's layout, `autoUpdate`); `net_update.cpp` loads `velopack_libc.so` beside the program by dlopen
(RTLD_LOCAL) and finds its 11 calls by name (no delay-loaded import on Linux; one missing: off, said). The fetch is
net_feed's (curl + mbedtls; the CA bundle /etc/ssl/certs).

**File types on Linux**: the store of app_install.c got a second form of values (XDG) and a third body (the player's
XDG folders), chosen by the store, so the same claim/takes/release code serves both: `app_classes_table()` stays the
registry's form for the Windows cases of the unit test. Why one registration for two types: one program, one .desktop
file naming both MIME types, as desktops expect. Why the start claims: Velopack runs no hooks for an AppImage (no
Setup); the claim writes only what differs, so a start of the same AppImage writes nothing. Why not under WSL: WSLg
puts the distribution's .desktop files on Windows' Start menu. Why the profile's folders in a test: as app_paths.c's
test profile, a run with `PICONET_LOCALAPPDATA` never reaches the player's ~/.local/share or ~/.config.

**Proofs** (2026-11-20; work folder ~/projects/r070-linux-work: build-A the program folder, pkg-A 0.7.0, pkg-B 0.7.1
with `--from pkg-A`, `run-ai.sh` the AppImage's player start in xwrap88's private Xvfb, runs/):
- package-linux.sh: imports-check-linux PASS (floor glibc 2.38, GLIBCXX_3.4.32), desktop-file-validate passed, the
  AppImage 124717560 bytes with 34 entries (`AppRun`, `piconet.desktop`, `usr/bin/{piconet-native,libaurora-present.so,
  velopack_libc.so,UpdateNix,sq.version,...}`), the full package 123949541; pkg-B's delta 10419 bytes.
- `--version` by extract-and-run (TMPDIR the run's folder): `Piconet 0.7.0 (build 5887d4c921f3+changes, Linux x86-64-v3)`.
- `--veloapp-install 0.7.0` with XDG_DATA_HOME / XDG_CONFIG_HOME throwaway: `the AppImage copy .../Piconet.AppImage`,
  `4 values written`; the .desktop file validates; update-mime-database's globs2 has `*.fzrp` and `*.fzmode`;
  `gio info` (XDG folders the run's) gives `application/x-piconet-replay` for a .fzrp file, `gio mime` names
  piconet.desktop the default.
- The player's start (run ai1: no test word, 2400 frames, shown in Xvfb :88, `--mute`, the feed pkg-B's folder):
  `paths: installed`, `file types (.fzrp, .fzmode): 4 values written in .../local/data for the AppImage ...`, `menu:
  the main page first`, `updates: on: the AppImage copy ..., Piconet.Test 0.7.0 on channel test-native-linux`,
  `Velopack's library reads this copy as Piconet.Test 0.7.0`, `0.7.1 found; downloading the full package`, `0.7.1 is
  ready: the full package downloaded and checked by Velopack (118.2 MB) in 0.2 s: /var/tmp/velopack/Piconet.Test/
  packages/...` (/var/tmp a tmpfs of the run's namespace), `ready, not applied: the program did not end by the player's
  choice`; exit 0 in 52 s.
- install_types_test (Linux): passed (the Windows cases unchanged, the AppImage kinds, the XDG form over a table and the
  XDG body in its own profile with update-mime-database's output and a mimeapps.list of the player's kept).
- Windows: build-fast.sh win built; wincheck hidden start with `--data` a copy of the owner's whole data (r070-owner-data):
  PASS, `the main page first`, 1500 frames.
Not run: UpdateNix apply, Restart to update, the GitHub feed, a real desktop's double-click on a .fzrp.

**Sound on Linux.** The Linux runtime (`~/projects/r070-linux-aurora/build-linux.sh`, now `tools/build-aurora-linux.sh`; branch aurora/r070-linux-sound
= aurora/live 4b44e02 + 56911a2) is configured as the native/linuxwin test runtime was, but against the PC's own -dev
packages instead of the sysroot (libpulse-dev 16.1, libpipewire-0.3-dev 1.0.5, libasound2-dev 1.2.11, libudev-dev,
libdbus-1-dev, libibus-1.0-dev, libx11-dev and the X extensions'), no RUNPATH, `SDL_PULSEAUDIO`, `SDL_PIPEWIRE`,
`SDL_ALSA` each `_SHARED` (SDL_build_config.h: `SDL_AUDIO_DRIVER_PULSEAUDIO_DYNAMIC "libpulse.so.0"`,
`..._PIPEWIRE_DYNAMIC "libpipewire-0.3.so.0"`, `..._ALSA_DYNAMIC "libasound.so.2"`; `SDL_UDEV_DYNAMIC`, D-Bus and IBus
found), JACK and sndio off. aurora-present.so NEEDS only libX11, libz, libstdc++, libm, libgcc_s, libc. Two Aurora fixes
on that branch, for aurora/live: crt.cpp's beam counts were declared inside `#ifdef _WIN32` (aurora/live 4b44e02 did not
compile for Linux), and the `shot_writer` statics on the heap (the exit hang after F12, above).
- app_sound.c logs the driver SDL opened, the device's name and format, and SDL's driver list at every open;
  `APP_SOUND_OPEN_MUTED=1` opens the device under `--mute` at gain 0.
- Run snd1 (the AppImage's player start, Xvfb :88, `--mute`, `APP_SOUND_OPEN_MUTED=1`, `PULSE_SERVER` WSLg's socket):
  `sound: SDL's audio driver pulseaudio opened "RDP Sink": S16, 2 channels, 44100 Hz, 768-frame buffers (the game's
  32 kHz stereo converted by SDL) (muted: gain 0, APP_SOUND_OPEN_MUTED); SDL's audio drivers here: pipewire pulseaudio
  alsa disk dummy`; the device closed on silence at the end; exit 0. (No PipeWire server in WSL: SDL tried it first.)
- Run snd2: the same with libpulse.so.0, libpulse-simple.so.0, libpipewire-0.3.so.0 and libasound.so.2 hidden (/dev/null
  bound over them, the system's and the xwrap sysroot's, in the run's namespace): the main page, `sound: no audio device
  (Failed loading libasound.so.2: ... file too short); SDL's audio drivers here: ...`, exit 0: the program starts
  without them, sound off.
Not verified: sound heard (the proof is the open, at gain 0), PipeWire's own server, a real desktop's PulseAudio.

**The package on aurora/live f060005 (native/r070-linux2, 2026-11-20).** The Linux runtime's build is now in the repo:
`tools/build-aurora-linux.sh RECOMPCORE BUILD` (the configuration of ~/projects/r070-linux-aurora/build-linux.sh, with
the worktree and the build folder named, CMake's copies in BUILD/_deps, every source local). Built from aurora/live
f060005 (the scene load, AURORA_TEST_SIZE, the Linux fixes above) into a new folder: 3 min 48 s at -j16, the same
SDL_build_config.h lines and the same seven NEEDED names. The program from native/dev dfeb828a (`build-fast.sh linux`,
`PROTOCOL_GENERATED` native-dev's external/protocol at the pinned afba63d), packed 0.7.0 and 0.7.1 (`--from`, delta
7935 bytes). AppImage 125016568 bytes, 34 entries, imports PASS, floor glibc 2.38 / GLIBCXX_3.4.32.
- The run script is in the repo now: `tools/appimage-run.sh` (the work folder's run-ai.sh, with RUNS, DISC, XWRAP_DIR
  and SOUND below). Run ai4 (`FEED=.../pkg-F/feed tools/appimage-run.sh ai4 .../pkg-E/feed/
  Piconet.Test-test-native-linux.AppImage 2400 APP_SOUND_OPEN_MUTED=1`): `Piconet 0.7.0 (build dfeb828abb9d, Linux x86-64-v3)`, `file types (.fzrp, .fzmode): 4 values
  written in .../runs/ai3/local/data for the AppImage ...`, `menu: the main page first`, `updates: on: the AppImage copy
  ..., Piconet.Test 0.7.0 on channel test-native-linux`, `sound: SDL's audio driver pulseaudio opened "RDP Sink": S16, 2
  channels, 44100 Hz, 768-frame buffers ...`, `0.7.1 found; downloading the full package (... 118.5 MB ...)`, `0.7.1 is
  ready: the full package downloaded and checked by Velopack (118.5 MB) in 0.2 s`, `ready, not applied`; exit 0, 43 s; the real ~/.local/share, ~/.config and /var/tmp/velopack untouched after it.
- Why a rerun said `no audio device (ALSA: Couldn't open audio device)`: xwrap88 unsets `PULSE_SERVER` and gives the run
  a new `XDG_RUNTIME_DIR`, so libpulse finds no server (no variable, no `pulse/native` in the runtime folder, no X
  property on :88), PipeWire has no `pipewire-0` there, and SDL ends at ALSA, whose error is the one said. The earlier
  runs (snd1, ai2) passed `PULSE_SERVER=unix:/mnt/wslg/PulseServer` as a run variable; a run without it, whatever the
  calling shell has, finds none. The run script now does it the same way every time: `SOUND=wslg` (the default: SDL's own
  choice of driver, `PULSE_SERVER` WSLg's socket inside the run), `SOUND=none` (no server) or `SOUND=dummy`
  (`SDL_AUDIODRIVER=dummy`), `SDL_AUDIODRIVER` and `PULSE_SERVER` of the caller's shell removed, and run.txt's first line
  `run: sound MODE (...)`. Run snd3, `SOUND=none`: `sound: no audio device (ALSA: Couldn't open audio device: No such
  file or directory); SDL's audio drivers here: pipewire pulseaudio alsa disk dummy`, the main page, exit 0 (the
  rerun's line, now named). A player's PC: handbook/app.md "Linux sound" (the desktop session's PipeWire or PulseAudio).
- release.sh dry run (`RELEASE_FAKE_NET=1 tools/release.sh 0.7.0 --out .../rel-dry1 --linux .../pkg-E/feed/
  Piconet.Test-test-native-linux.AppImage`, no build, no publish flag): the release's files list `125016568
  18e59a84e481e2f9959093fd0efdd62c03199ce06848dc891c3e80c706f52db5  Piconet.Test-test-native-linux.AppImage`, and step 3
  would run `gh release upload v0.7.0 .../Piconet.Test-test-native-linux.AppImage --repo piconet-live/piconet-launcher`:
  the AppImage alone, under its own (a test pack's) name, no Linux feed. Then fixed (the coordinator's decision: the
  Linux channel is Windows' + "-linux", beta-linux; the download name Piconet-linux-x86_64.AppImage): release.sh
  `--linux DIR` packs the Linux program folder itself (package-linux.sh, new `--appimage-name`), lists both feeds, and
  refuses two files of one name.
- release.sh dry run 2 (`RELEASE_FAKE_NET=1 tools/release.sh 0.7.0 --out .../rel-dry2 --build-dir <menu-dev build
  20261120-053201-88758631> --first-release --linux .../build-E --linux-first-release`): step 2L `package-linux.sh ...
  --pack-id Piconet.Launcher --channel beta-linux --appimage-name Piconet-linux-x86_64.AppImage`, `releases.beta-linux.json:
  1 assets; 0.7.0: Full Piconet.Launcher-0.7.0-beta-linux-full.nupkg`; the files: Windows (channel beta)
  `Piconet.Launcher-beta-Setup.exe`, `Piconet.Launcher-0.7.0-beta-full.nupkg`, `releases.beta.json`; Linux (channel
  beta-linux) `Piconet-linux-x86_64.AppImage`, `Piconet.Launcher-0.7.0-beta-linux-full.nupkg`, `releases.beta-linux.json`;
  `6 files, no two with one name`; step 3 `(in .../pkg-linux/feed) gh release upload v0.7.0 Piconet-linux-x86_64.AppImage
  Piconet.Launcher-0.7.0-beta-linux-full.nupkg releases.beta-linux.json --repo piconet-live/piconet-launcher`; step 4's
  draft check names all six. `--linux X.AppImage` is refused (it takes the program folder).
- The update on the Linux channel (run ai5): 0.7.1 packed with `--from` rel-dry2's pkg-linux (pack id Piconet.Launcher,
  channel beta-linux, delta 10228 bytes); `FEED=.../pkg-L071/feed tools/appimage-run.sh ai5 .../rel-dry2/pkg-linux/feed/
  Piconet-linux-x86_64.AppImage 2400 APP_SOUND_OPEN_MUTED=1`: `updates: on: the AppImage copy ..., Piconet.Launcher
  0.7.0 on channel beta-linux`, `0.7.1 found; downloading the full package (Piconet.Launcher-0.7.1-beta-linux-full.nupkg,
  118.5 MB ...)`, `0.7.1 is ready ... /var/tmp/velopack/Piconet.Launcher/packages/Piconet.Launcher-0.7.1-beta-linux-full.nupkg`;
  exit 0, 43 s.
- After the merge of native/dev 88758631 (a comment in app_install.c): the program rebuilt (`Piconet 0.7.0 (build
  2e945668ab6e, Linux x86-64-v3)`), packed 0.7.0 on beta-linux as Piconet-linux-x86_64.AppImage (pkg-G), run ai6 with
  the same feed: the same lines (types written, the main page, `on channel beta-linux`, pulseaudio "RDP Sink", 0.7.1
  downloaded and checked, not applied), exit 0, 45 s; the real ~/.local/share, ~/.config and /var/tmp/velopack
  untouched. Kept in ~/projects/r070-linux-work: build-G, pkg-G, pkg-L071, rel-dry2, runs ai6, snd2, snd3 (the
  earlier folders named above are deleted).

## The Linux first start and the Steam Deck (native/deck-linux, 2026-11-20)

(handbook/app.md "The start" is the current truth.) A Linux player with no disc chosen got only the last resort's
error: the disc screen (app_setup.c) drew into Windows' window alone. Now:

- **The picture and input before SDL** (app_window_sdl.c): `app_window_blits` starts the program's own input on its
  own X connection (keys, buttons, motion, enter/leave, focus, expose), `app_window_blit` puts the screen's picture by
  XPutImage (an XImage of its own: ZPixmap, 32 bits, depth 24; a picture equal to the last one is not sent again unless
  an Expose came). Keys go through the same `key_event` as SDL's (keysyms mapped to SDL's codes; the typed character by
  XLookupString), so the menu's bits, the path field and its keys are the SDL path's. A paste asks the CLIPBOARD
  selection (UTF8_STRING) on that connection. `app_window_early_end` (the screen's end, and `attach_frame` before SDL
  is given the window) selects nothing again: X lets one client select ButtonPress. Xlib's calls for this are optional
  (missing: the screen keeps its old Linux behaviour).
- **Drops (XDND 5)** are read on that connection always: the source's messages are XSendEvent with no event mask, which
  X delivers to the window's maker (this program's connection), so SDL's own XDND never saw this window. A drop goes to
  the disc screen, else to the emblem import (`eimp_offer_path`, as SDL's DROP_FILE did).
- **SDL early** (app_setup.c `sdl_early`): Linux loads aurora-present (SDL is linked into it) before the screen, as
  Windows loads SDL3.dll: app_input.c binds it and starts the gamepads on the game's thread, which is SDL's events
  thread until Aurora starts SDL's video on its own (`SDL_IsMainThread` asks the video thread first; SDL.c).
- **The dialog** (app_dialog.cpp): SDL's symbols are looked up in aurora-present (RTLD_LOCAL; the global lookup never
  found them, so no Linux dialog ever opened, Options' Browse included). Before Aurora the dialog is asked on the
  game's thread and `app_dialog_pump` runs SDL's pump while it is open (the portal's answer is a D-Bus signal read
  there); SDL picks the portal, else zenity; when SDL has none, kdialog on PATH. The disc's dialog opens in the Disc
  folder. Under gamescope (GAMESCOPE_WAYLAND_DISPLAY or XDG_CURRENT_DESKTOP=gamescope: the Deck's Gaming Mode) no dialog
  is offered: a desktop's window may never be shown there.
- **The Disc folder** (`APP_PATH_DISC`, USER/Disc: ~/Documents/Piconet/Disc), made when the screen opens, looked in
  first and again each second while nothing is offered (also after a refusal): an image put there is offered.
- **The screen's words** (the house rule): the subtitle `F-Zero GX (USA) · ISO · GCM`, the found image as its name,
  folder and a source tag, the Disc folder as a label, its path and a ring of dots while it is looked in, `PATH` in the
  empty field, the legend as the pad's A/B or the keys Enter/Esc (by the last press; the pad's under gamescope). "Or
  type or paste the path here", "or drop the file here" and the sentence legend are gone (Windows too).

**Checked** (2026-11-20, ~/projects/deck-linux-work: tools/deck-run.sh, a player's first start with no settings.json
in xwrap's private Xvfb at 1280x800 (tools/xwrap91.sh, a copy of xwrap88 with the size and display), every folder a
throwaway one, D-Bus pointed at nothing; tools/xdeck.c sends X events: keys, clicks, an XDND drop from a window of its
own, a CLIPBOARD it owns, XGetImage pictures; runs/*/pics):
- d2: the US ISO bound read-only into the run's Disc folder while the screen is up: found within the second, Enter
  (X KeyPress), checked, accepted, discPath written, SDL took the window, the menu; 6000 frames, exit 0.
- a1: XDND: a text file named .iso dropped (refused "This is not a GameCube disc image."), then the ISO dropped:
  XdndStatus and XdndFinished accepted, the ISO accepted.
- b1: CHOOSE FILE with a stand-in zenity first on PATH: SDL's zenity dialog asked before Aurora, its answer accepted.
- c1: no zenity, a stand-in kdialog: `dialog: SDL has no dialog here`, kdialog asked with the Disc folder as its start
  and the filter `*.iso *.gcm|Game disc (ISO, GCM)`, accepted.
- e1: a click on the field, a path typed (refused "There is no file there."), Ctrl+A, Ctrl+V of the ISO's quoted path
  from the client's CLIPBOARD, Enter: accepted.
- d3, f1: gamescope's variables: no CHOOSE button, the legend the pad's; d3 with APP_INPUT_VIRTUAL_TYPE=steam2026: port 1
  the virtual pad, `the glyphs are Steam`, its A on the screen accepted the Disc folder's ISO.
- g1: the release dry run's AppImage (below): first start, Disc folder, the menu at 1280x800 (16:9 inside 16:10, bars
  above and below), then a Practice race on Mute City from the keys, frame rate shown (lavapipe on the CPU: 10-18 FPS),
  exit 0 at its frame limit. Runs cut by the 170 s cap end with Dawn faults in the teardown (after `exit 124` and the X
  server's end): not the program's run.
- u1: the update installed: a Piconet.Test 0.7.0 AppImage with PICONET_UPDATE_FEED a local folder holding 0.7.1 and
  PICONET_UPDATE_APPLY=run: downloaded, the window closed (WM_DELETE_WINDOW) a minute later, `0.7.1 handed to
  Velopack's Update.exe`, UpdateNix (its log in TMPDIR) `Package version 0.7.1 applied successfully`, the AppImage
  byte-equal to 0.7.1's, the next start `Velopack's library reads this copy as Piconet.Test 0.7.1`. (A close 3 s
  after the download under lavapipe was ended by the hang watch at 10 s, before the apply: the end waits for Aurora.)
- Windows: land.sh --dry-run (start check, Classic, exact 7 of 7) passed on 950c7828 (this branch over native/dev
  572459e7).
- release.sh 0.7.0 dry run (RELEASE_FAKE_NET=1, --linux the program folder of this commit with build-G's Aurora
  f060005): Piconet-linux-x86_64.AppImage 126945784 bytes, imports PASS (floor glibc 2.38, GLIBCXX_3.4.32).
Not run: a real desktop's portal, zenity or kdialog; a real pad; Steam Input; sound heard; gamescope itself.

## Portable copies (native/portable, 2026-11-20)

A portable copy keeps everything in its own folder: settings.json, recomp-user (controllers), Replays, Ghosts,
Emblems, Saves, Mods, Modes, Balance, Presets, Import, Textures, Disc, Cache (Aurora's graphics cache too) and Logs.
Nothing goes to Documents, %LOCALAPPDATA% or %APPDATA% (XDG folders on Linux), and no file types are registered
unless the player asks (Options > Storage > File types: Set). Options > Storage and About show `Layout: Portable`.

- **Kinds** (`app_paths_portable`, app_paths.c `portable_here`): `portable.txt` beside the program (never updated);
  Velopack's portable zip: the program in a folder named `current` with `.portable` beside it (root = the zip's
  folder, which every update keeps); Linux: an AppImage with `NAME.AppImage.home` beside it.
- **The Windows zip** is vpk's own (`PACKID-CHANNEL-Portable.zip`: `.portable`, `Update.exe`, the stub `Piconet.exe`,
  `current/`); package.sh checks its layout; release.sh ships it as an asset (vpk lists it as `Portable`), names it in
  the notes' generated "### Download" section and in the site's `release.json` (`portable`, and `linux`).
- **Updates in place**: as installed (the same feed and channel). A fresh zip has no `packages`, so its first update is
  the full package (91 MB), later ones deltas. Update.exe apply skips the uninstall key for a portable app ("Skipping
  uninstall entry for portable app.") and re-extracts the stub `ROOT\Piconet.exe`. The program starts Update.exe itself
  in a portable zip (`portable_apply`: the library's words plus `--log ROOT\Logs\velopack.log`): through the library,
  Velopack 1.2.161 logs into `%LOCALAPPDATA%\velopack\velopack_ID.log`.
- **Bug found and fixed (every Windows build since the crash writer)**: `other_copy_runs` took the crash writer, the
  program's own suspended child (app_crash.c), for another copy, so no update was ever applied at the player's end
  ("another Piconet runs from this folder"). It skipped this process's children from then; since native/r070-fix-a
  only the writer, by its PID (`app_crash_writer_pid`): skipping every child let the apply end Classic (below).
- **CLASSIC with an update ready (native/r070-fix-a)**: the main page's CLASSIC sets `app_window_closed` (the player's
  end) and starts Classic from the same file as this program ends (`app_original_at_end`), so the end handed the
  package to Update.exe, which ends what runs from the install folder: Classic. Now the end keeps it when CLASSIC was
  chosen (`app_original_asked`: `updates: V ready, kept: Classic starts in this program's place (applied at a later
  end)`), and any other child of this program counts as another copy. Proof (Windows hidden, a hand-made installed
  layout under `D:\FZero\r070fixa-test`, a local feed with a throwaway 0.7.1 package of 898 bytes, never applied: the
  test feed's apply is only logged): EXIT (the menu script's) with 0.7.1 ready: `the apply, not run (a test's feed):
  Velopack's "...Update.exe" would get ...0.7.1-test-native-full.nupkg (silent, no restart)`, so the writer made at the
  start was not counted; CLASSIC (APP_ORIGINAL_SPAWN=1) with 0.7.1 ready: `original: the program started again as the
  original game (process 7108)`, `updates: 0.7.1 ready, kept: Classic starts in this program's place`; Classic ran to
  its frame limit and kept it too (`not applied: the program did not end by the player's choice`).
- **0.6.5 portable players**: 0.6.5's portable zip is the same Velopack layout (`.portable`, `current`, the launcher's
  `data` beside it). After 0.6.5's Update.exe applies 0.7, the first start takes over `ROOT\data` as the installed
  take-over does (`app_paths_launcher_data`) and stays portable. The old stub `Piconet Launcher.exe` stays and still
  starts 0.7 (it is Velopack's generic stub: `Update.exe start` reads `mainExe`); the update adds `Piconet.exe`.
- **The Linux convention: the runtime's own `NAME.AppImage.home`.** It is AppImage's standard (type2-runtime; the
  runtime's `--appimage-portable-home` makes it) and the runtime points HOME there itself, so every library follows.
  The program finds it through `$APPIMAGE` (an absolute regular file, the program inside `$APPDIR`) and points
  XDG_CONFIG/CACHE/DATA/STATE_HOME inside it too: a desktop session may export them, and extract-and-run sets no
  HOME. `NAME.AppImage.config`, if the player made one, is kept as the XDG config. A marker file of our own would not
  move other libraries' files (Mesa's shader cache, fontconfig).
- **What still leaves the folder (not ours, not avoidable from the program)**: Velopack's stub (0.6.5's too) runs
  `Update.exe start`, which appends to `%LOCALAPPDATA%\velopack\velopack_ID.log` at every start through the top
  `Piconet.exe`; Update.exe apply makes the empty folder `%LOCALAPPDATA%\velopack` even with `--log`; the GPU driver
  (NVIDIA DXCache in LocalAppData and LocalLow) and Windows' D3D shader cache (`D3DSCache`) write by the user's
  profile. Starting `current\Piconet.exe` directly avoids the stub's log. Changing it means a Velopack change.

Proofs (hidden, muted runs; every process's USERPROFILE, LOCALAPPDATA, APPDATA, TEMP, TMP and PICONET_* pointed into a
throwaway profile under `D:\FZero\portable-test`; Windows' known folders follow USERPROFILE, checked with a probe;
a read-only sentinel of the real profile's Piconet, velopack and Desktop folders and HKCU keys, before and after):

- First start of a 0.7.0 portable zip (disc chosen by the setup script): "paths: portable", discPath in
  `ROOT\settings.json`; the profile gained only the driver's DXCache. HKCU (`reg export`, before and after, 90314
  keys): 12 changes, none naming piconet, fzrp, fzmode, velopack or the test folder (DirectInput, StreamDeck,
  AppModel, Explorer). The sentinel unchanged.
- 0.7.0 -> 0.7.1 from a feed on 127.0.0.1: the full package downloaded, handed over at the end, `current\sq.version`
  0.7.1 within 3 s; with `portable_apply` Velopack's log is `ROOT\Logs\velopack.log`.
- 0.6.5 -> 0.7: the REAL released 0.6.5 portable zip (its id and channel made `Piconet.Rehearsal`/`rehearsal`), its
  `data` laid out from a copy of the owner's data, the 0.7.0 package fetched from a local feed into `packages`,
  applied by 0.6.5's own Update.exe (`apply --silent --norestart --package`): both hooks ran (the 0.6.5 launcher's
  obsolete hook, 0.7's updated hook: no file types). First start through the old `Piconet Launcher.exe`: settings.json
  39 of 39 values equal, 7 replays, the save, the game's replay, the ghost and the emblem byte for byte, 57 tickets;
  `ROOT\data` untouched (14 of 14 hashes); the second start took nothing.
- Linux, the private Xvfb display: an AppImage with `.home` beside it, extract-and-run, a local feed: "paths:
  portable", Mesa's cache in `.home/.cache`, nothing in the throwaway HOME or XDG folders, no file types.
- `tools/paths_portable_test.c` (Linux; it copies itself into hand-made layouts and runs `--report`): portable.txt,
  the zip, `current` without `.portable`, `.portable` beside another folder, `.home` with the XDG override and
  `.config` kept, no `.home`, APPIMAGE outside APPDIR.

Not run: an AppImage update applied in place (Velopack's Linux apply), a portable copy on a drive the player cannot
write, a portable copy started from a second Windows account.

## The driver's game side (native/driver-game, 2026-11-21)

`--driver PORT` and the one-time key: the program dials the client on 127.0.0.1, proves the key and takes its
requests at one place in each frame (`app_driver.c`, `app_driver_proto.c`, `app_driver_keys.h`, `menu/menu_tree.c`;
the wire contract `port/native/driver/PROTOCOL.md`). Current truth, its commands, its proofs and its test-only
decisions: handbook/driver.md. Its tools here: `tools/driver-raw.py` (the protocol by hand), `tools/driver-test.sh`
(the unit test), `tools/driver-fuzz.sh` + `tools/driver_proto_fuzz.c` (the fuzzer); `tools/exact-gate.sh` takes
`EXACT_WITH` (each game started through a command: the gate with a driver attached).

## Threads that sleep when they have no work (native/idle-threads, 2026-11-21)

The owner's ask: every thread sleeps when it has no work, with no cost to the game's performance and nothing visible
changing. Measured first, every thread of the program in each state (hidden Windows runs through the driver, the
owner's data, 2560x1440 not used: CPU, not pictures; the PC shared with 1 to 4 other agents' games, 60-70% of its 16
CPUs busy). Tools: `tools/threadcpu.exe PID SECONDS` (each thread's CPU by its cycles, its wakes by the kernel's
context switches, its state and wait reason every 25 ms, the PC's load) and `tools/threadcpu-linux.py` (/proc);
`driver/tests/perf/test_idle_threads.py` (main page, Options, Practice racing and paused) and `test_idle_online.py`
(the lobby of a local server).

Windows, ms of CPU a second / wakes a second (main page with the demo, Options, lobby, Practice racing, paused):

| Thread | main | Options | lobby | Practice | paused | Waits on |
|---|---|---|---|---|---|---|
| Aurora render worker | 545/668 | 511/558 | 465/803 | 456/883 | 461/900 | work; a condition |
| game thread | 286/527 | 283/187 | 271/188 | 206/146 | 181/158 | its work; the pace's timer, then ~0.7 ms of Sleep(0) spin |
| Aurora FIFO processor | 232/277 | 184/129 | 128/111 | 140/111 | 133/111 | work; a condition |
| Aurora presenter ("Main thread") | 17/614 | 14/657 | 14/724 | 12/702 | 13/711 | an event and a timer; 250 us steps while a request is due (to the field's end since aurora/fzr2-core 2af6a9a03c, not measured here); ~2 ms/s of spin before a picture's moment |
| unnamed std::threads (16-20) | 338/1364 | 1/5 | 1/7 | 4/5 | 25/12 | conditions (the start's pipeline compiles; then the packer and freer) |
| D3D background threads (4) | 53/411 | 0 | 1 | 0 | 0 | conditions (the start's compiles) |
| NVIDIA driver threads (9) | 3/240 | 9/423 | 5/296 | 10/465 | 10/469 | the driver's own events |
| Aurora pace vblank | 2/272 | 2/271 | 2/249 | 2/257 | 2/261 | WaitForVBlank: one wake a refresh |
| Aurora picture carry | 2/227 | 1/144 | 1/74 | 0/10 | 0/14 | an event and a timer |
| Aurora texture workers (4) | 13/161 | 0 | 0 | 0 | 0 | conditions |
| Piconet race (the Garage's) | 4/9 | 0 | 1/2 | 0 | 0 | an event |
| Discord status (link_thread) | 0.2/13 | | | | | Sleep(100) poll (fixed, below) |
| Aurora VRR measure | 0.1/10 | 0.1/10 | 0.1/10 | 0.1/10 | 0.1/10 | Sleep(100) poll while VRR is not in use (Aurora; a condition since aurora/fzr2-core d3298b003c: 0/0 in a race, 2026-11-21) |
| watchdog (watch_thread) | 0.1/6 | 0.1/6 | 0.1/6 | 0.1/5 | 0.1/6 | Sleep(200): its period is its job |
| crash, hang dump, window, driver, I/O, emblem import | 0 | 0 | 0 | 0 | 0 | events, GetMessage, conditions |

Linux headless, a 30-seat race of a local server's lobby with rollbacks (one native, 29 bots, relay clock 0.96,
debug.testLagMs 160 / jitterMs 15: 78 worker jobs, 76 adopted): the game thread 192 ms/s at 61 wakes (its pace a
nanosleep, no spin: 80 us late at p50), the network thread 1.4 ms/s at 10 wakes (poll on its sockets), the rollback
workers ~0.2-1.2 ms/s at 1 wake (futex: conditions). Nothing spins or polls there.

Findings and what was done:
- **Discord status** (app_presence.c): looked every 100 ms for the program's life, with Discord or without. Now its
  thread sleeps until the game hands a new card (`link_wake`), Discord's bytes (Windows: the pipe opened overlapped,
  one read waiting with the wake event beside it; Linux: poll on the socket and a wake pipe), the stop or its next
  try / READY limit / card gap. Measured, hidden Windows runs linked to tools/presence_fake.exe (the main page, 20 s):
  the link's thread 0.23 ms/s at 13 wakes a second, Delay 99% (menu-dev 558cdad0, the PC 68% busy) -> 0.00 ms/s at 0
  wakes, waiting on its events 100% (this branch, the PC 100% busy); the card sent at the connection and cleared at
  the end in both. Linux: presence-test.sh's cards and limit (105 cards wanted in 21 s, 5 sent 5 s apart, the clear)
  pass; a link lost and back (the fake gone 3 s) connects again and sends; its tour, option and away cases fail
  alike on native/dev dd5f29ed and on this branch (not looked into).
- **The pace's spin** (app_window.c): the timer to 1 ms before the field, then Sleep(0) until it: ~0.7 ms a field
  (~42 ms of CPU a second, 4% of a core). The timer here wakes late p50 ~300, p99 620-690, p99.9 890-980 us, evenly
  over the first 0.6 ms (the system's timer at 0.5 ms, set by another program; no tick phase to aim at), the same at a
  player's priority (APP_PRIORITY=1). Aurora's measured margin (its presenter's rule) gave 600 us and left 12% of the
  fields past their moment (p99 3.3 ms) against 1.3% (p99 30 us) at 1 ms: a cost, so it stays. The end line `window:
  the pace: ...` (app_pace.h) now says it in every run (render1-vk81: the margin is 600 us, app_pace.h says why).
- Done in Aurora (aurora/fzr2-core 2af6a9a03c, 2026-11-21): the presenter no longer steps 250 us while a picture's
  request is due: it waits to the field's end (+50 us; the request's push wakes it); the old steps are gone. Paced owner240 Loop Cross 1800 frames, the PC loaded (CPU 82-83%): new 3835 pictures drawn, 19 passed by
  the clock, 16 frames without a request, "pictures shown: 230 a second" the whole run; old 3994, 12, 9, shown 168-226
  a second (four lines). No cost seen. threadcpu over 20 s of a paced owner240 race (tc-new / tc-old): the presenter
  ("Main thread") 15.1 / 13.8 ms of CPU and 638 / 648 wakes a second: in a 240 Hz race a request comes every field, so
  the steps rarely ran; the gain is where requests are late or missing. The VRR measure thread waits on a condition while
  VRR is not in use (d3298b003c; in_use's setters and shutdown wake it; was a 100 ms Sleep poll): 0 wakes a second in
  both runs (was 10).
- Left as they are: the watchdog's 200 ms (its job), the race threads' 0.5 ms spin before a blocking wait and
  run_sync's spin up to 25 ms (app_races.c: measured there, 0.26 against 0.81 ms a request), the updates thread's
  200 ms look for an ask (app_update.c `run`; an installed copy only, so not measurable in a hidden run: an event the
  ask sets would replace it), the launcher's tools (`--controllers` reads pads every 8 ms: its job; `--build-pipelines`
  reports every 500 ms).
- For the lanes ("machines on several cores"): sleeping workers measured faster than spinning ones in the recomp
  (history-speed-work.md, 12 October: 0.45 against 0.34 ms less a step on four lanes; spinning slowed the game's
  thread); a wake costs 9-13 us there. Wait on a condition or event per batch, a bounded spin only if measured to pay,
  name each thread, and measure it with threadcpu.exe.
