# Handbook: start here

Piconet's native program is F-Zero GX built from the decomp: the game's C compiled for the PC (port/native), the
shared core (port/core: session, rollback, replays, modes, high refresh), drawn by our Aurora fork. One program,
`piconet-native.exe`, holds the game, the menu and the online link.

These pages are the current truth, one per area, at most ~300 lines each. Read the rules below, then only the page
for your area. The folder READMEs are the dated history: open a section there only when a handbook points at it.

## Map of areas

| Area | Handbook | Code | History |
|---|---|---|---|
| The program around the game: frame loop, threads, input, paths, disc, replays, races, workers, app-sites.tsv, Windows ABI | [app.md](app.md) | port/native/app, disc, net, tools | app/README.md, README-instances.md, README-windows.md |
| Drawing: the native GX device, Aurora, high refresh, captures | [gfx.md](gfx.md) | port/native/gfx, Aurora (aurora/live) | gfx/README.md |
| The interface: pages, menu_gx, art and fonts, Garage, Options, Replays, emblems | [menu.md](menu.md) | port/native/menu | menu/README.md, GARAGE.md |
| The race step, rollback and undo, the worker, exactness, facts tables, generator and site rows | [sim.md](sim.md) | port/native/sim, portable, ppc, port/core, port/facts | sim/README.md, app/README-rollback.md |
| The game's own race: frame, task table, events, machine, hook points | [race-map.md](race-map.md) | the decomp; rule sites in port/native/sim | none |
| Driving and checking the real program (Playwright for Piconet): the driver, its tests, the start report | [driver.md](driver.md) | port/native/driver, app/app_driver*.c, app/app_report.c | port/native/driver/README.md (PROTOCOL.md: the wire contract) |

Not yet handbooked (read their READMEs): port/native/net/README.md (online link), port/native/fzmode/README.md
(mode files), port/native/mods/README.md (the Mods page's library), port/native/portable/README.md (the generator in depth), port/core/README.md, port/facts/README.md,
port/native/tools/README.md, port/native/disc/M2DISC.md, port/native/manager/README.md (the team manager, a base on its own
feature branch).

## Keeping these pages

- Change the code, change the page in the same commit. Edit in place; never append a dated diary entry.
- Current truth only: what exists, where (file and function), how it works, the invariants, what is open, how to
  test. History gets one line at most ("why it is this way"); the story goes into the folder README.
- Each page has a "Known open" list. Add what you find; remove what you fix.
- Say "unverified" rather than guess. Check the tree before claiming a gap (grep first).
- Keep each page under ~300 lines. When one grows past it, cut history, not facts.

## The machine and its locks

- Compiles and game runs go under both locks:
  `flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock <cmd>`.
  Full speed: -j16, no nice. Use the caches (generate --cache / $PORTABLE_CACHE, OBJCACHE=DIR,
  port/native/build-fast.sh).
- A fresh worktree has an empty external/protocol: build with
  `PROTOCOL_GENERATED=~/projects/native-dev/runner/external/protocol/protocol/generated`.
- Never wait on the owner's game. Test programs on Windows are hidden (RECOMP_NO_SHOW=1, AURORA_HIDDEN_WINDOW=1),
  muted (--mute, SDL_AUDIODRIVER=dummy), SDL_JOYSTICK_HIDAPI_GAMECUBE=0 (through WSLENV with /w). They never take
  focus, move the mouse, send keys, SetForegroundWindow or HWND_TOPMOST. At most ~3 minutes a run, ended by --frames.
- Hidden and headless runs get no user folders unless PICONET_DOCUMENTS / PICONET_LOCALAPPDATA point at throwaway
  roots. Never the owner's real Documents or LOCALAPPDATA. Throwaway copies of any user or config folder.
- Screenshots only by the renderer's own capture (port/native/app/tools/wincheck.sh --shots), few of them.
- A test of what a player sees and does: write it with the driver (`port/native/driver/drive run`, handbook/driver.md);
  `drive doctor` first says what a run needs. Every start says `start: UNIT: DECIDED: WHY` lines in its log.
- A new test switch (a `getenv`, a test word) gets its row and class in `port/native/driver/SWITCHES.md` in the same
  commit: land.sh's gate `switches` fails without it, and the reads outside `app/entry_cpu.c` may only go down
  (`port/native/driver/switches-reads.max`).
- Run wincheck.sh only from your own worktree based on the current native/dev; land.sh from anywhere (below).
- Never run an unbounded find or du over the scratchpad or D:\FZero; name exact folders.
- Never write into C:\Piconet, D:\Piconet, %LOCALAPPDATA%, %APPDATA%, P:\ (except P:\Piconet-Repos), an existing
  D:\FZero\*-try* folder, or D:\FZero\release-060\work. Make your own new folders. Delete your own run folders as
  soon as the result is reported (a run is 0.7-1 GB); keep only what a report names as evidence.
- Never connect a test to play.piconet.live or any Fly stack: local server only.

## Banned

pkill, killall, pgrep (any form, including wait loops), taskkill, kill by pattern, --no-verify, force-push, rm with a
variable or wildcard, sudo, any download or install. Stop a process only by its exact inspected PID. If the
permission system refuses a command, stop that line of work and report it; never route around a refusal.

## Git

- Work in your own worktree off native/dev:
  `git -C ~/projects/native-dev/runner worktree add ~/projects/<name> -b native/<name> native/dev`.
- Commit as `git -c user.name=deep40k -c user.email=pico@piconet.live commit`; the message ends with
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Small commits. Local branches only: no push.
- native/dev is checked out in ~/projects/native-dev/runner. It moves only by
  `git -C ~/projects/native-dev/runner merge --ff-only <commit>`. Never `branch -f`, `update-ref`, `read-tree` or
  `reset` on it. If the fast-forward fails, stop and report.

## How to land

The owner wants one current build: finished, checked work lands at once. One command, nothing else:
`~/projects/native-dev/runner/port/native/app/tools/land.sh BRANCH "one plain player sentence"` (commit first).
It takes the land lock, merges BRANCH with the current native/dev (a conflict refuses: merge native/dev into your
branch, resolve, run it again), builds, runs the start check and the exactness gate, then moves native/dev and
menu-dev together. It never waits for the owner's game: each landing is a new folder in `D:\FZero\menu-dev\builds`
and the owner's start file opens the newest (so `D:\FZero\menu-dev\piconet-native.exe` is gone: the newest build
is `current_build /mnt/d/FZero/menu-dev` of `tools/land-lib.sh`, which wincheck.sh uses by itself; merge native/dev
before running an older worktree's tools). Never write into menu-dev or its builds. Never fast-forward native/dev by hand, never publish into menu-dev any other way, never hold the
lock yourself or point it elsewhere. `--docs BRANCH` for a change of .md files only; `--dry-run` to test the landing.
A change meant to change a race records new references (`exact-gate.sh BUILD --record`) in the same branch.
A landing's build has its own build queue (`land-build-queue.lock`): it never waits behind agents' test builds.

The sentence is plain player words, no internal names. land.sh's header is the full rule; port/native/app/README.md
"Landing" is the short form.

A branch that ships its own Aurora runtime builds it from the current aurora/live tip (~/projects/aurora-live).
Agents may build test runtimes from their own aurora/* branches; only the main thread moves aurora/live.

## How the code is made

- **Game code is never hand-written.** Game behaviour comes from the decomp through the generator's rows
  (app-sites.tsv, site-overrides.tsv, simset.py). An asm-only function gets a faithful translation, as in
  gfx/gfx_asm.c. See sim.md "The generator and the site rows".
- **Reuse, never a second version.** The recomp solved most problems first (high refresh, run-ahead, present, host
  camera, window, sound, input): look at its design (port/core, port/moderngekko, port/image/sites_*.py) and port it
  through the linked core. State why for any deviation. The recomp and launcher are retiring: a shared-engine change
  is judged and tested for native only.
- **Deviations are switches.** Anything off the game's intended behaviour is a rule or setting with stock as default.
- **Our code stays out of the game's memory.** Our art, textures, buffers and state live in host memory (menu_gx
  images, our own allocations), never in the game's heaps or arena. Reading game data is fine; copy what we keep.
  A limit that is a heap size: raise it or give it to the owning object. A layout limit: free the structs.
- **Every user or program path goes through app_paths.h** (`app_path`, `app_path_make`, `app_path_file`). See
  app.md "Paths".
- **The rollback stop path reads only namespace statics** (README-rollback.md): never add a function-static that
  exit-time code reads.

## Rules of the race and the picture

- **Exactness is the heart.** The race is bit-exact with the console. A change that can touch the race is proven by
  equal results on chosen inputs (pick them by code coverage, not replay sweeps): sim.md "How to test and prove".
- **The step boundary.** Nothing the drawing does may change what a step reads, except rows listed and fixed in
  port/facts/rollback-state.tsv. The boundary is measured, not enforced: sim.md "The step boundary".
- **One camera.** The rendered view is always the game's own camera; culling, LOD and sound follow it. One path,
  re-applied after a rollback.
- **Draw only what is seen.** A race part nobody sees is never drawn; its step still runs.
- **Pause never changes the race.** Anything the sim reads that changes while paused is held fixed: a paused race
  equals a straight race.
- **Replays from every earlier build must play.** Keep old formats readable.
- **The UI never blocks.** No frame drop in the interface for a load or a wait.

## Shared work: issues, board, pull requests

Work from outside the project machine is coordinated by issues named by ROADMAP IDs, a board and one pull request per
issue: [AGENTS.md](../AGENTS.md). It changes no rule on this page; landing stays `land.sh`.

## Working notes

- Decide engineering choices yourself and report them; bring the owner only real product choices.
- Near your context limit: commit, write a handover in the folder README, report.
- Reviews of 2026-11-16 (the Known open lists cite them):
  /tmp/scratch/fable-review-1116.md
  (a scratchpad file: may be cleared; the lists carry the gist).
