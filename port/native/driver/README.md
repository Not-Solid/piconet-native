# port/native/driver: the driver's client, its tests, and its history

How to use the driver: `handbook/driver.md` (current truth, start there). The wire contract: `PROTOCOL.md`. This file
holds what the handbook points at: why it is built this way, every place the program decides differently in a test,
the raw protocol tool, and what the proofs showed when it was built.

## Design decisions (and why)

- **The game dials out; it never listens.** WSL is in NAT mode here: a Windows program reaches a WSL listener on
  127.0.0.1, the other direction needs a listener on a non-loopback address. So the client listens (in WSL, or on
  Linux natively) and the game connects to loopback. A build never has an endpoint, with or without the switch.
- **`--driver` is a player's word.** It does not make the start a test start (`app_start_is_player` stays 1), and
  nothing but the driver's own units reads it. The driver changes where input comes from and adds a reader. Any
  place the program decides differently because of a test goes into "Test-only decisions" below, to be fixed or
  argued.
- **Requests run on the game's thread, at one place in the frame.** No lock in any page, no read of half-drawn
  state. The socket's thread only moves lines.
- **The held clock.** In a lockstep run the game stands still between requests, so a test is deterministic: the same
  test gives the same frames, pictures and recording on every PC load. Runs on the real clock (sound, a lobby)
  are `free`; tests there wait on state.
- **A driven game never outlives its driver,** and never runs undriven. A dead runner cannot leave a game behind;
  the runner also ends its game by exact PID in every exit path.
- **Pads are SDL virtual gamepads** (what `APP_INPUT_VIRTUAL` already attaches): SDL lists them, the input module
  opens them, the player's port set-up and mapping apply, replays record them. Keys, text and the pointer enter the
  window's own queue. Nothing the OS would see: it works hidden and never touches focus or the real mouse.
- **The tree is said by the code that draws,** in the draw: `mt_node(id, role, label, rect, flags, value)` beside the
  draw call, mostly inside the shared elements (setting rows, lists, fields, the pickers, the question), so a page
  built from them is covered without a line of its own. What is not drawn is not in the tree. Off (no driver) a call
  site is one predictable branch on `menu_tree_on`.
- **Coverage is checked, not hoped for.** Every hit region with no node shows in the tree as `unnamed`; the smoke
  test fails on one. A new clickable thing must be named to land.
- **Locators are ids, or role plus label.** Rects are for the pointer and the trace, never for finding. An id is
  path-shaped (`options/display/vrr`) and never built from a label, so a reworded label breaks only tests that
  assert the words.
- **`press()` is the pad's path, `click()` the pointer's.** `press` moves the focus with the D-pad toward the node
  (by the tree's focus, bounded) and presses A; `click` puts the pointer on the node's rect and clicks. Both are what
  a player does; neither sets focus or calls a page's function.
- **The log slice is the client's.** The runner owns the game's output file and cuts it by offset at each reply; the
  game keeps no second log.
- **Python, standard library only.** Agents run in WSL with python3 and no pytest; nothing may be installed. Tests
  are plain functions taking `game`; the runner is ours (`drive run`), small, with `-k`, one process per test file.

## The raw protocol tool (app/tools/driver-raw.py)

`python3 -I port/native/app/tools/driver-raw.py --requests FILE [--env N=V].. [--log F] [--transcript F] -- PROGRAM
[words]`: the protocol by hand, without the client: it listens (the client's port rule), makes the key, starts the
program, does the handshake, sends the file's lines and prints the replies, and always ends its game by exact PID.
For the game side's own proofs, so a fault is not hidden by the client's care.

driver-raw.py's request files: one line sent as it is (bytes: a malformed line is a test too), one reply waited for
each; `#` comments; `@nowait LINE`, `@sleep S`, `@long N`, `@hex HEX`, `@close`, `@expect-end`, `@click HIT` (the
middle of the hit region's node, from `tree`). Its modes for the refusals: `--key-mode none|bad|wrong-auth|no-switch`,
`--listener none|silent`, `--proto N`; `--watchdog S` ends a game that gives no reply by its exact PID (exit 121).

## Test-only decisions

The driver's starts are a player's start (`piconet-native.exe --driver PORT --mute`, no test word:
`app_start_is_player` 1) plus the switches below. No unit has an `if (driver)` in what it decides.

The switches a test sets are "The start is a player's start" above, and these:

| What | Where it is read | Why |
|---|---|---|
| A private Xvfb, shown; `PICONET_DISCORD_PIPE` a sandbox endpoint (Linux) | xwrap91.sh; `app_presence.c:778` | a hidden Linux run is headless; a shown start links Discord |
| `AURORA_TEST_LOCKSTEP=1` (held clock) | `app_driver.c:1324`, Aurora | the held clock exists only in a lockstep run |
| `--demo-seed 1`, `AURORA_DRAWS_BLOCKING=1 GFX_AURORA_WAIT_DRAWN=1 APP_TEST_RACES_WHOLE=1` (determinism tests) | `app_main.c`, Aurora, `gfx_aurora.c`, `app_races.c` (wincheck `--exact`) | the demo course is drawn from the clock and pipelines compile in their own time: without them two runs differ |
| `APP_TEST_CRASH`, `APP_TEST_HANG`, `APP_TEST_START_AS_PLAYER` | `app_crash.c`, `app_hang.c`, `entry_cpu.c` | the crash, hang and as-player tests |

The smoke test (milestone 4) adds no switch to the program (`drive warm-linux` alone sets `APP_PREPGFX_EXIT=1`,
`app_prepgfx.c`, the start check's own). Its lap part runs lockstep (`AURORA_TEST_LOCKSTEP=1`,
above); `recordPractice` and `demoCourse` are given in the sandbox's settings.json as a player's own settings
(`Game.start(settings=...)`, which refuses `playerKey` and `discPath`); its online part's server is a local
Online.Server, reached with the player's `--lobby` word, its UDP bridged on Windows (`piconet_driver/lobby.py`: the
environment's gap, not the program's).

What the program decides differently in such a start (2026-11-21, native/driver-report; "fix now" only when under
~50 lines and a player's start is unchanged; a release is close, so anything else is "report"):

| Where | What differs in a test | Recommendation |
|---|---|---|
| `app_update.c:483`, `app_presence.c:820` | APP_TEST_START_AS_PLAYER stopped before the rules: updates said "on by a player's start's rules" for a dev copy; Discord never read showOnDiscord | FIXED (b352d067): the rules all the way, only the real feed or link never taken |
| `app_update.c:456`, `app_presence.c:782` | a hidden or windowless run: updates and Discord off before their rules | keep (no test takes the feed or links the owner's Discord); APP_TEST_START_AS_PLAYER tests the rules |
| `app_main.c:936`, `:969` | the official server: never in a hidden run | keep; a server test gives `--lobby` a local server |
| `app_main.c:1209`; `app_input.c:77`, `:426`, `:959`, `:1069` | hidden or as-player: no real controller opened, SDL's GameCube driver and the adapter off | keep (never the owner's pads); virtual pads take the player's path |
| `app_main.c:1227` | `app_paths_init(.., player_start=0)` in a hidden run: no system folders made | keep (the sandbox's are given) |
| `app_main.c:1248` | `app_install_start` (file types, an AppImage's) not in a hidden run | keep; report: no test covers it |
| `app_setup.c:272` | Dolphin's user folders not looked in (hidden, headless, not installed, or PICONET_LOCALAPPDATA) | keep; a test gives `PICONET_DOLPHIN_USER` |
| `app_setup.c:1853` | the disc screen never waits in a hidden run (it ends with the reason) | report: a driver test of the disc screen needs a hidden run that waits there |
| `entry_cpu.c:226` (`app_start_no_box`) | no message box in a hidden or headless start; a shown Linux start's crash box keeps the process until a player closes it | keep; the client ends a crash that stays 30 s after its event |
| `app_menu.c:878` | EXIT in a hidden run (no script) does not close the program | report: a test of EXIT can only see the choice; it quits with `quit` |
| `app_window.c:1466`, `:1492`, `:988` | a hidden window: no-activate, a tool window, the bottom of the z-order; no screenshot key | keep (house rules) |
| `app_inputs_window.c:241` | the Inputs window never opened in a hidden run | report: a test of "Separate window" needs `APP_INPUTS_WINDOW_TEST=1` |
| `app_window_sdl.c:1727` | Linux, RECOMP_NO_SHOW: headless, no window | keep; the driver runs Linux shown in its own Xvfb |
| `app_menu.c` `--menu-script` | replaces the input module's buttons and fixes the clock at 1/60 | the driver replaces it (milestone 5) |

Found while building it: the window's key reads were gated on `GetForegroundWindow() == hwnd`, never true for a
hidden window, so `wkey`/`wtype`/test mouse needed `--paced` (and a wincheck lockstep run, with no `--show`, has no
window at all). Fixed for every start, not for the driver: the gate is the foreground OR the focus the window's own
messages gave (`WM_SETFOCUS`/`WM_KILLFOCUS`); the driver gives a hidden window that message once it is up.

## What the proofs showed (2026-11-21, when it was built)

What they showed on 2026-11-21 (native/driver-game; Windows hidden and muted, a player's start; Linux in xwrap's
private Xvfb; logs and pictures in that worker's hand-back):
- `--driver` starts: handshake, ping, a pad's D-pad moving the main page's focus, a key, a click on an unnamed node
  (Options), `text` kept in Options > Online > Racer name, `state`, `quit` (exit 0); Windows and Linux, default size
  and 2560x1440, once on a copy of the owner's data. No switch: no `piconet-driver` thread, no TCP socket.
- exit 78 in bounded time (Windows / Linux): no key 0.5 / 0.2 s, a malformed key, a key with no switch, another
  key's MAC 1.4 / 0.2 s, nobody listening 2.3 / 0.2 s, a silent listener 10.0 / 10.4 s, protocol 2. Malformed lines
  each answered, the game going on (`busy` for a second request); a 64 KiB + 1 or non-UTF-8 line: `fatal` "framing";
  the link closed by the client: exit 0; `APP_TEST_HANG=100`: the `hang` event, then the end by PID.
- held clock: the same requests twice (`--demo-seed 1`, wincheck's `--exact` switches): the same replies frame for
  frame, byte-equal shots. Exact gate PASS twice with a driver attached (silent and free; held, one `advance`).
- driven: a Practice race (A, the stick, RB) recorded as a player's; played back "0 steps differed", 1424 rows; twice
  with `APP_RACE_SEED=1`: traces, states, inputs, checksums and chunks equal but the header's `recorded` time.
- cost with no driver (99e6d43e against this, three runs each, 1500 hidden lockstep menu frames): 5.2 / 5.1 / 4.5 ms
  a frame before, 4.6 / 5.3 / 5.3 ms after: within the runs' spread. Without a driver only one branch in `app_frame`,
  one in `app_input_poll`, `app_driver_end`'s test and the key gate's `|| s_focus_msg` run.

- the tree: `tests/tree/` 8 of 8 on Windows at the default size, at 2560x1440 and on a copy of the owner's data, no
  unnamed node on the covered pages; a row moved to the end of its tab in a scratch build was still found by id;
  the held clock twice: 29 tree files, 0 differ. With no driver the menu's draw (median, 3 alternating runs of 1500
  frames, before / after the 232 call sites): main 735 762 574 / 637 626 604 us, Options 891 1099 1016 / 1000 1153
  860 us: within the runs' spread. With a driver a 52-node page's collection costs 28 us a frame (driver_tree_bench.c).
- the client: `selftest/real` and `tests/real` 12 of 12 on Windows (default size, 2560x1440, owner data) and on Linux
  in a private Xvfb; the same frames [185, 191, 236, 242, 243, 311, 319] with pictures step, fail and off; a test's
  time 13-14 s before the program was staged once a run, 5-11 s after.
- the fuzzer with the tree's conditions: 12.09 M inputs in 10 minutes, 0 found.

## The smoke test (milestone 4, 2026-11-21, native/driver-smoke)

- **Race state from one read-only accessor.** `app_core_race_facts_of` (`app/app_core.cpp`) reads the shown race
  through the core's own readers (`net::ReadRacer`, `out_test::Out`, `net::ViewedRacer`, the facts table), so
  `app_driver.c` holds no game address and writes nothing; with no driver it is never called. The online board's
  `place` was dropped: it is 0 unless a mode places the racers (`board_race.cpp` ModeOnTheSnapshot), and its reader
  (`app_lobby_board_reader`, a host function called through a pointer from a program unit) faults on Windows (the
  driver-migrate worker found it). The seat is the one the game's seat routines use (`layout::SLOT` + 4), so a machine
  that is out stays the player's (the followed racer switches to the leader).
- **The pilot, not counted presses.** A held or a fixed stick cannot finish a lap (Long Pipe: off the course), so the
  lap is driven by pure pursuit on `race.pos` along the demo machine's own line, the stick's sense measured first.
  Sonic Oval (36) is kept (`smoke/line-36.json`): flat enough that a lap needs no brake.
- **The lap part is lockstep, the online part free.** Under the held clock the PC's load never changes what the
  pad does at a frame; an online race runs on the server's clock, so it waits on state.
- **Health from measurements**, the bounds in `piconet_driver/health.py` (numbers below); the start's memory is taken
  once the first page stands still, so the start's own loads are not the test's growth.
- **The Linux warm cache** is the Linux runtime's own Aurora cache (pipelines and shaders made under lavapipe):
  Windows' cache cannot be used (another driver, another pipeline format). `drive warm-linux` makes it once a
  runtime (`APP_PREPGFX_EXIT=1` runs, each one going on from the last, until `pipelines-plain.stamp`), kept in
  `~/projects/mode-notes/driver-linux-warm/KEY/`; every Linux start copies it. Measured 2026-11-21 (load 12-38):
  three 3-minute runs reached 11%, 30% and 6% (the walk starts again at every start: its files read anew, 22-100% of
  them in a run, the forms asked again; Dawn's cache helps only the forms already made), a fourth had read nothing
  after 135 s. A whole cache needs one walk to its end in one game: longer than the house's 3 minutes under
  lavapipe, so none was made (the owner's or the coordinator's call: one longer game once a runtime).
- **What made it flaky, and what was changed** (rep5 before its last form, 2026-11-21): a course's burst of long
  frames when other agents' builds or games took the CPU or the GPU (Surface Slide 43 at WSL load 35, Multiplex 44 at
  5.8, where quiet runs had 0-5): now a game or a course fails only when slow throughout, a burst is said (NOTE); the
  lap's long frames over a fixed 120 (142 in 4590 frames on a busy PC): now 60 + 15% of the frames; online, the
  stick's sense measured as 0 when the relay took the input late (the machine then steered into a wall for 3000
  frames): now taken only once the turn shows; the lap came within 10 s of the 3-minute cap with its line sampled:
  the kept line now (`SMOKE_SAMPLE_LINE=1` samples). After the server's race the next match may already be choosing
  machines (one voter is enough): the online part takes that sheet.
- **Measured** (`drive smoke --full --repeat 5`, the merged build 3e4cf70f, WSL load 0.6-13, median 4, 2767 s): boot,
  pages, pages-online, courses, online 5 of 5; lap 4 of 5 (the fifth never started: WSL's interop, "UtilAcceptVsock:
  accept4 failed 110", exit 1 before the program ran). Medians: boot 10.5 s, pages 95.3, pages-online 16.1, courses
  278.1 (30 courses, 8-10 s each; one switch took 24 s on a busy PC), lap 80.3, online 82.3. The land set by
  `smoke-gate.sh`: 202 s at load 3-4, 323 s at load 30-60 (its boot's start alone 73 s).
- **The owner's size and data, Linux.** `--size 2560x1440` (testsize-rt-1, its cache cold): every part passed but
  courses, whose commit grew 1794 MB while the graphics were prepared during the walk: a cold start now has its own
  bounds (said); there a course switch took 46-245 frames (1.4-4.7 s) where the default runtime takes 415-470 (8 s),
  the cause not looked into. `--owner-data`: the course list opens at the course chosen last (the walk now goes to
  its top first), the start holds more memory (commit 1560 MB at rest) and REPLAYS lists the owner's races (the newest
  row is taken); fifteen courses a game ran past the 3-minute cap at load 60 (now three games of ten). `--full
  --linux`: boot, pages, pages-online, online passed; the end after quit 12-18 s (Known open).
