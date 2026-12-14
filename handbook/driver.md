# The driver: driving and checking the real program

The driver is how an agent starts the player's own program, plays it as a player would, sees what a player sees and
checks it. Think of Playwright: a test finds an item by what it is, presses it, waits for a state and asserts, and a
failed test leaves a trace that explains it. Use it for every proof that the interface or a start does what you
say. Rules: `README.md`. The wire contract: `port/native/driver/PROTOCOL.md`. Why it is built this way, the raw
protocol tool and what the proofs showed: `port/native/driver/README.md`.

## Five minutes

```python
# port/native/driver/tests/tree/test_options.py
from piconet_driver import expect

def test_switch_set_and_saved(game):             # the runner starts a game for each test and always ends it
    game.row('OPTIONS').press()                  # find by role and label, focus it with the pad, A
    game.wait(page='options')                    # waits are in frames, never seconds (default 600)
    game.find(id='options/tabs/game').click()    # find by id, click with the pointer
    row = game.find(id='options/game/reduced_motion')
    row.set('On')                                # step the row until it shows On
    expect(row).state('checked')                 # waits before it fails
    game.wait(still=30)
    assert game.settings().get('reducedMotion') is True
```

```
D=port/native/driver
$D/drive doctor                                # run this first: what a run needs, one line each, and what to fix
$D/drive run $D/tests/tree --exe OUT           # a build (a folder, a build-fast OUT, or the .exe); hidden, muted
$D/drive run $D/tests/tree -k switch           # only the tests whose name has the word; no --exe: the newest landed
$D/drive run PATH --size 2560x1440             # CHECK RULES: the owner's size (runtime D:\FZero\testsize-rt-1)
$D/drive run PATH --owner-data                 # CHECK RULES: a throwaway copy of D:\FZero\r070-owner-data
$D/drive run PATH --linux --exe OUT            # the Linux program (a build-fast.sh OUT), in a private Xvfb
$D/drive tree [--page ID] --exe OUT            # start a game, print its tree as an outline, end it
$D/drive trace RUN/test_file/test_name         # a trace as text (what you read); --html: one page for the owner
$D/drive run $D/tests/test_example.py --fake   # the fake game (no program): try a test's shape
$D/drive selftest                              # the driver's own tests, no game (70 in about 35-55 s)
```

A failure prints what was asked, what was there instead (the nearest ids and labels, the page, the tree), and the
trace's folder. Runs go to `~/projects/mode-notes/driver-runs/TIME/` (`--out DIR`); a passed test's sandbox is
deleted, a failed one's is kept and named. Delete old run folders and kept sandboxes yourself, one literal path each.
The session's game cap: `DRIVE_GAME_CAP=N` (a start only while fewer than N games run; default 3).

## Writing a test

A file `test_*.py` of plain functions `test_*(game)`, run in file order, a game each (tests must not depend on each
other). A module may set `START = {...}` (`Game.start`'s options: `env`, `args`, `size`, ...) and `SHARE = True`
(one game for its tests while they pass). A function with no parameter gets no game. Python 3, standard library
only (`python3 -I`): nothing is installed.

- **Find**: `game.find(id=)`, or `game.find(role=, label=, label_has=, under=)`; shorthands `row button slot field
  dialog page` (label first) and `rows buttons slots fields`, `game.all(...)` for several (`.count`, `.nodes()`).
  A locator is lazy: each use waits for exactly one match that is not `disabled`. Ids are for tests that should
  outlive a rewording; role and label for tests that mean the words. Never a position.
- **Act**: `.press()` is the pad's path (the D-pad toward the node by the tree's focus, then A); `.click()` the
  pointer's (the middle of its rect); `.type(text)`; `.set(value)` (a setting row stepped until it shows VALUE).
  Lower: `game.pad(n).press/hold/release('a', 'ddown' ...)`, `.stick_up/down/left/right(amount)`, `.trigger`,
  `.plug(type)`, `.unplug()`; `game.key('Escape')`, `game.text(s)`, `game.mouse.move/click/wheel`; a press held:
  `.click(hold=N)`, `game.mouse.hold(x, y, N)`, `game.mouse.down(x, y)` ... `up()` (a hold counts real seconds:
  `START['pictures'] = 'fail'`, a step's picture makes its frame ~350 ms). All of it enters
  where a real device's input does (below): nothing sets focus or calls a page's function.
- **Wait**: `game.wait(page=, node=, gone=, state=('race.lap', '>=', 2), still=N, frames=)`, several meaning all.
  A `page=` wait holds once that page can take a press: the pad's owner (`game.pad_owner()`, the flow line's "pad ...":
  `app_padowner.c`) is said (a start's first flow line comes at frame 119, the frame the tree first says page `main`)
  and is not the start's preparing screen (`Game.PAD_NOT_A_PAGE`), which holds the pad about 1.4 s after that; one
  rule in the one wait, so no test presses into it (a build with no `flow` in its state is not waited for).
- **Check**: `expect(loc).focused() .visible() .gone() .value(v) .state('checked') .count(n)` wait before failing;
  `game.tree()` (`.outline()`), `game.state()` (`.scene.kind`, `.race`, `.perf`), `game.report()['updates']`,
  `game.settings()` (the sandbox's settings.json, the player's key taken out), `game.shot(name)`. A plain `assert`
  reads once.

Rules:
- Never count presses or frames to reach something, and never sleep. Find it, act, wait on state.
- Assert the player's view (the tree, the state, the report, the files a player's start writes), not a log line
  that only a test prints.
- A test that needs a switch a player cannot set is a finding: add it to "Test-only decisions"
  (`port/native/driver/README.md`). Every test switch, its class and what replaces it: `port/native/driver/SWITCHES.md`.
- House rules hold as in every test game: hidden, muted, a sandbox, under three minutes, the cap.

## Reading a failure

Every failure is written for a reader who has only that message and the trace: an unknown locator gives the nearest
five ids and labels and the page's tree; several matches are each listed; a wait that ran out says each false
condition and what was there instead; a stuck focus says where it is and where the target is; a game that ended,
crashed or stopped answering gives the exit code, the crash's line, the dump, the log's last lines and its end by
PID; a failed start the cap's count, the port, or "it does not know --driver".

The trace is one folder a test (`RUN/test_file/test_name/`): `steps.jsonl` (each request with the test's file and
line, frames before and after, wall time, the reply, the log's slice), `tree-NNNN.json`, `shot-NNNN.png`, `game.log`
(the game's whole output), `report.json`, `result.json`. `drive trace DIR` prints the timeline, the failing step
marked `>>` with its message, tree, log and picture; `--trees` adds every step's tree; `--html` writes one
self-contained page. Pictures (`--pictures`): `step` (default: one 480 wide a step and a full one at a failure),
`fail`, `off`. A picture is the next shown frame, and without one the step lets one frame pass all the same, so a
test sees the same frames whatever `--pictures` says (`tests/real/test_pictures_frames.py`).

## The start and the end of a test's game

The start is a player's start (`entry_cpu.c` `app_start_is_player` stays 1) with only these added:

| Word or variable | Why |
|---|---|
| `--driver PORT`, `PICONET_DRIVER_KEY` (environment, never a word) | the driver |
| `PICONET_DRIVER_OUT` = sandbox `out\` | where `shot` may write |
| `PICONET_DOCUMENTS`, `PICONET_LOCALAPPDATA` = sandbox `docs\`, `local\` | the sandbox (house rule) |
| `RECOMP_NO_SHOW=1`, `AURORA_HIDDEN_WINDOW=1` (Windows; Linux: shown in its own Xvfb) | hidden (house rule) |
| `--mute`, `SDL_AUDIODRIVER=dummy` | muted (house rule) |
| `SDL_JOYSTICK_HIDAPI_GAMECUBE=0` | never the owner's GameCube adapter (house rule) |
| `--log` | the verbose log: the traces' log slices |
| `settings.json` `{"discPath": ...}` in the sandbox | a player who chose the disc |
| the warm Aurora cache copied into the sandbox (Linux: `drive warm-linux`'s, once whole) | no cold compile per test |
| `settings=` / `START = {'settings': {...}}`: merged into that settings.json (never `playerKey`, `discPath`) | a player's own choices |
| `user_files=` (text under recomp-user: Config/GCPadNew.ini ...), `doc_files=` (bytes under the documents root: a saved record a game before wrote) | a player's own controllers and saves |
| `local_files=` (bytes under the local data root: Piconet/Cache/emblems/emblems.slots ...; not with `--owner-data`) | a player's own caches (read at the start, before a test's first line) |
| `--size`: testsize-rt-1's DLLs and `AURORA_TEST_SIZE=2560x1440` | CHECK RULES; its cache is cold |
| `--owner-data`: `--data` = a copy of `r070-owner-data` | CHECK RULES |

What such a hidden start decides differently from a player's shown start (updates, Discord status, the official
server, real pads, the disc screen ...) is listed with file and line in `port/native/driver/README.md` "Test-only
decisions". `APP_TEST_START_AS_PLAYER=1` makes those decisions a player's while the window stays hidden.

- **Before EVERY game** (`start.start_checks`, after the game lock, so a run of 18 games checks 18 times): the owner
  check, render1's `owner-once.sh` in the client (`start.owner_playing`: files only, no process looked up; a
  `last-run.txt` of an owner try under `D:\FZero` (`OWNER_TRIES`: `*-owner-try*`, `menu-dev`, `ctrack1-try*` ...)
  changed in the last 90 s), then the cap check's one `tasklist.exe` line. The owner playing, or 8 or more games on
  the PC (`GAMES_MAX`, whatever `DRIVE_GAME_CAP` says), is `StartRefused` AT ONCE: never a wait, never a retry, no
  game started; the run starts no later test, prints `REFUSED  FILE::TEST` and `drive: stopped, exit N`, and `drive`
  exits 3 (the owner) or 4 (8 games). `DRIVE_OWNER_ROOT` stands in for `D:\FZero` in the selftest only
  (`selftest/test_ending.py`: the refusals, every `Game.start` checked, the run stopped); never point it elsewhere.
- **Before the start**: `DRIVE_GAME_LOCK=FILE` (an exclusive flock a game: one slot shared by agents), the live
  cap check (`tasklist.exe`, 2 processes a game; under 8 games asked every 10 s, 300 s at most), testgame.sh's game slot and run
  gate (each wait said and bounded; the 90 s to dial run from the program's exec), 10 GB free on D:.
- **Staging**: the program is staged once a run and never written (a game that writes into it fails its test);
  each test gets its own sandbox. A test takes 5-11 s on Windows beside its own frames; Linux (lavapipe) 2-3 times.
- **The port**: `piconet_driver/ports.py` picks from 20000-40999, outside Windows' excluded and listened ports.
- **The end**, always, in every exit path (a pass, a failed assert, an exception, a timeout, a hang, Ctrl+C or
  SIGTERM to the runner, the runner's own crash): `quit`, 10 s, then the end by the exact PID this client started,
  the Windows PID checked gone (`Stop-Process -Id N` when it still runs from this run's folder). A runner killed
  with SIGKILL: the game ends itself when its connection drops (about 1 s). Never a kill by name.
- **Sandboxes** are deleted only when the test passed, the game is gone and the folder is this run's; else kept, named.
- **Linux** (`--linux --exe OUT`): the program with build-G's Aurora and fonts in a WSL sandbox, under xwrap91.sh:
  its own Xvfb on a free display, the window shown there to nobody, HOME, XDG_* and TMPDIR in the sandbox.

## The tree

The game says what each page drew, beside the draw (`menu/menu_tree.h`): `mt_push(KEY, ROLE, LABEL, HIT, IS) ...
mt_pop()` around a container, `mt_node(KEY, ROLE, LABEL, HIT, IS, VALUE)` for a leaf, then `mt_rect` /
`m2_tree_rect` / `mui_tree_rect` (the space the draw uses), `mt_list(COUNT, FIRST)`, `mt_value`, `mt_is`,
`mt_claim(HIT)`, `mt_hush(1) ... mt_hush(0)` (the calls between say nothing: a part drawn folded away, as the
Garage's closed paint picker and emblem view). Every call is a macro that tests `menu_tree_on` first: with no driver a call site is one branch and
none of its arguments is evaluated. The tree only observes: no page decides or draws differently with a driver.

**A new page, row or button gets its node in the same commit.** A hit region no call names shows as a node of role
`unnamed`, and the tree tests fail on any. The shared elements (setting rows, lists, fields and the keyboard, the
question, hints, the scroll bar) say their own nodes: a page built from them needs its container and its keys.

A node: `id`, `role` (`page dialog panel tab list item row button switch choice stepper slider range field slot pip
card text image meter hud`), `label` and `value` (the words as drawn), `rect` (0..1 of the picture), `is`, `hit`.
States: `focused`; `selected` the open tab or chosen item; `checked` a switch on, the player's own seat, a locked
lobby; `disabled` a row that cannot be used now, a free seat; `open`; `editing` a field being typed; `busy`. A list
says `count` (all its rows) and `first` and holds only the drawn rows. `page` is the page shown (the one being gone
to while `changing`).

Ids (`options/game/reduced_motion`): the container's id, `/`, the KEY. A key is lower case `[a-z0-9_.-]` and never a
label a player reads:

| What | Its key |
|---|---|
| a page | `menu.c` `s_page_key` (`main options online quick lobby custom garage ...`); `title` |
| a page's rows | `menu.c` `row_key` (`practice online garage create replays options exit`, `quick_play` ...) |
| an Options row | its `MENU_OPT_*` name lower case (`vrr`, `reduced_motion`, `server_address`); About's `mab_key` |
| an Options tab | `options/tabs/display` ... `about`, `prev`, `next` |
| a hint button | its button (`menu_hint_key`: `a b x y start lr social` ...) under `PAGE/hints` |
| a seat, a vote card; a pip | its number from 1 (`lobby/roster/7`, `lobby/vote/3`); from 0 (`lobby/status/pips/0`) |
| a chat line | its sequence number (`chat/history/41`); chat is a root container (`chat/field` ...); a name's menu `chat/menu/reply mute view hide report`; the corner mark `chat/mark`; while scrolled up the jump to the latest `chat/latest`, the scroll bar while shown `chat/scroll` |
| a hint's key | the hint node's value: the glyph drawn (`keyboard_space`, `mouse_left`, `xbox_button_color_a`: menu_glyph.h `menu_glyph_said`; mo_hint_row's and the questions') |
| a Quick Play row, a custom lobby | the server's lobby id, lower case, other bytes `_` (`mt_kid`) |
| the custom editor's rows | the rule's name (`custom_rules.h` `RowId`; `mo_rule_row.key`) |
| a mode in the modes list | `file_` + its file (the player's), else the server's name for it |
| the on-screen keyboard | `keyboard/kROW_COL` |
| a list's scroll bar | `scroll` (a slider, 0..100) |
| a mode's row (Practice) | the parameter's own name in the mode's file (`menu.h` `menu_mode_param.key`); `cpu_racers`, `machine_setting`, `laps`, `cpu_level`; Practice's own `course`, `machine`, `start`, `stats` |
| a pause menu row | its enum name (`pause/continue`, `retry`, `rewind`, `music` (a switch, On / Off), `quit`; a lobby race's LEAVE RACE is `quit`) |
| the C-stick rewind's parts | `rewind/timeline`, `rewind/controls/a l r cstick_up cstick_down`, `rewind/hints/cstick_left cstick_up cstick_down dpad` |
| a replay (REPLAYS) | its file's name without `.fzrp`, as `mt_kid` makes it (`replays/list/20261121-035804-solo-ba64111d`); a date group `groupN` (its order); a result in its details by its place from 1 |
| the replay bar's racer | its seat from 1 (`replay/order/6`); the bar `replay/bar` (its value the time played), `replay/play` (checked while it plays) |
| a mod (MODS) | its id, the manifest's (its folder's name); a tree row `ID.NODE` (`chooser.NODE` in the chooser); a waiting file `wait_` + its name; chips and buttons by their act (`add_folder add_file show stop`, `remove sure keep pack import cancel`) |
| a stat pack (BALANCE) | its file (a player's, `drivertest.fzstats`), else its name (`gx_unleashed`, `stock`) |
| our parts over a race | under the root `race` (role `hud`): `map`, `frame_rate`, `inputs`, `now_playing`, `chat`, `lobby`, `results_clock` |
| a notice | at the root: `preparing` (a meter), `screenshot_saved`, `music_told` ("Music off" / "Music on"), `banner`, `told`, `motd`, `pad_note`, `pad_missing` |
| the Garage's places | `garage/rooms/showroom workshop`, `garage/stations/paint emblem setting shop` (each `open` while its panel is) |
| a machine (Garage, a page's sheet) | `machine_N` (its number), `custom_N` (its place in `garage-builds.json`), `new` (+ NEW) under `machines/grid`; shelves `machines/shelves/custom mods stock` (the count as value); a page's sheet is `PAGE/machines` (`practice/machines`, `lobby/machines`) |
| a part, a pilot | `part_N` by part id (0-24 bodies, 25-49 cockpits, 50-74 boosters) under `parts/grid`; kinds `parts/kinds/body cockpit booster pilot`; pilots `parts/pilots/grid/machine_N` |
| a colour | `colour/swatches/1`..`4`, `yours`; `colour/hue richness brightness hex` |
| an emblem | MY EMBLEMS' by file (`shelf/file_NAME`), the disc's by place from 0 (`sample_N`, `pilot_N`); `shelves/mine samples pilots`; the machine's `slots/1`..`4`; an import's `files/file_NAME` |
| a course card | `course_N` (its number), `shuffle`, under `cards`: Course & Music is the root `course_music`, a page's picker `PAGE/courses` |
| a music row | `own all fav new search shuffle repeat`, `list_ID`, `track_FILE`, a course's `course_N`, a playlist's `entry_N` |
| a preset | `PAGE/presets/list/default`, `preset_NAME` (the store's name for it); `done`, `save`, the name field `list/name` |

A second node with an id already said in the frame, or a key that is not lower case, becomes a node of role `error`
(logged once).

Covered: every page a player reaches (`test_every_page.py`, `test_every_page_online.py`), with their sheets, pickers,
the pause menu, the rewind, the replay bar, our parts over a race and the notices. Not reachable, not covered: the
hidden Solo pages (`MAIN_SOLO` 0), the old Garage rows (`PAGE_PARTS`); not covered: the disc screen, "Restart to update".

## State and the start report

`game.state()`: frames, the scene (menu, race, replay, practice; the course; loading), `race` (on, online, demo,
lap, laps, laps_done, seat, machine, custom, pilot (the race block's: what the seat races), place, racers, speed, pos,
finished, out, attack (spin, side: the attacks under way), paused; mines_off, mines_back with the mine rule's
block; record: the racer's control record of the last step run, 12 hex digits, byte 4 the accelerator, 5 the brake,
`app_step_seat_row`; controls: the controller options port 0's record is made by, as the race's game holds them now,
each in hex: `bindings` (button settings, 0x54 bytes), `calibration` (the stick's gate, 16), `dead_zones` (2),
`app_core_pad_options`; followed in a live race watched) in a race, a practice, a replay, an online race and the menu's demo,
`game_options` (state, sub, game_2d: only during a visit to the game's own controller options), `chat` (the chat box's
frames: belonged on the screen, drawn, missing; menu_social.c `ms_frame_said`; its scroll, `ms_scroll_said`: `kept` the
lines it scrolls through (128 at most), `back` the view's foot lines back from the newest (0 the latest), `lines` the
lines drawn, `latest` the jump to the latest shown, `bar` the scroll bar shown), `tags` (the name tags, app/app_tags.c
`app_tags_said`: `frame`, `views`, `efb` (the view's viewport), `shown` [{seat, view, name, mode, x, y (EFB pixels), size,
alpha, distance, depth, zdepth (the depth its pixels are tested at), through (a mode's: at the nearest depth)}], `test`,
`probe_px`, `between` {frame, fractions, tags [{seat, x0, y0, z0, x[], y[], z[], x1, y1, z1}]}: the last request's places and
depths of each tag in its pictures between, x1/y1/z1 its in the next true frame, `requests`; `APP_TEST_TAGS=0` none, `all`
every seat but the followed one, CPUs too, `probe` as all drawn as the walls' probes (bx, by, bz, bn), `cover` one square over
the whole picture where the tags are drawn), `perf` (frame times since the last read), `sound` (the sound path's own numbers,
app_sound.c `app_sound_said`: Music On / Off, the music's gains and the effects', the level handed to the device, the
game's music voice's advance, stalls, jumps and track word; `host_track` the host deck's track heard), `mem` (host_mb, commit_mb, images of
images_pool). Read from the program's own state (`app_core_race_facts_of`, one read-only accessor), never by address;
the seat is the player's own (a replay's: the followed racer; the demo's: the menu camera's); nothing is said while
`scene.loading`. A member the program cannot say is left out; a wait on it fails at once (`no-state`).

Classic (`--original-game`): the game's reply says only our menu's race, so the client adds the original game's own
mode from the lines every `--log` run prints (`piconet_driver/classic.py`: the mode change line, the 60-frame line's
phase, intro and race clock): `state()['classic']` {mode, sub, phase, intro, clock, at, race_on}, `race.on` = MD_GAME
(2) in phase 0x29, `race.source` "classic"; `game.classic()`; a `wait` on `race.*` / `classic.*` is judged by the
client every 30 frames (state conditions only; the phase is up to 60 frames late).

The start report (`app/app_report.c/.h`): every unit says what it decided at the start and why, where it decides,
with the values it used: one row a unit and one log line `start: UNIT: DECIDED: WHY` in EVERY run, driver or not.
Units: `run window sound pads disc paths layout updates discord lobby mods driver`. Each "off" names what said so
(the variable, word, setting or rule). A row never holds a secret or a whole settings value. A unit that decides
calls `app_report(unit, decided, why...)` at the place it decides: never a second copy of the decision.
`game.report()['pads']` is a unit's last row. Proof: `tests/real/test_start_report.py`.

## The game side

| Part | Where |
|---|---|
| `--driver PORT` and the key, the dial, the handshake, the socket's thread, the requests run at `app_driver_frame`, the held clock, `state`, `shot`, the events | `app/app_driver.c/.h`; the key read once at the entry and taken out of the environment: `entry_cpu.c` |
| The protocol's reader and writer, pure functions over bytes (the unit test and the fuzzer call them) | `app/app_driver_proto.c/.h` |
| Virtual pads; keys, text, pointer, focus and close into the window's own queue | `app/app_input.c`; `app/app_window.c` (Windows), `app/app_window_sdl.c` (Linux); `app/app_driver_keys.h` |
| The tree | `menu/menu_tree.c/.h` and the pages' calls |
| The start report | `app/app_report.c/.h` |

- The game never listens: with `--driver PORT` it dials 127.0.0.1:PORT once, before the first frame, and proves the
  key (HMAC both ways); anything wrong: it says why and ends (exit 78). The link ending ends the game. Without the
  word there is no socket, no thread, and the tree's hooks are off.
- Requests run on the game's thread at `app_driver_frame`, before the frame's input is read.
- The clock: `held` in a lockstep run (`AURORA_TEST_LOCKSTEP=1`: only `advance`, `wait`, `shot` and `pad.plug` let
  frames pass; the same test, the same frames, trees and pictures on any load); otherwise `free`, waits on state.
  Byte-equal pictures also need a fixed demo course and wincheck `--exact`'s switches (`tests/tree/test_held.py`).
- Pads are SDL virtual gamepads on the player's path (port set-up, mapping, replays); keys, text and the pointer
  enter the window's own queue. Never OS input, never focus or the real mouse.

## The driver's own tests (rerun what your change touches)

```
port/native/driver/drive selftest                       # the client, no game: 70 tests
port/native/app/tools/driver-test.sh                    # the protocol and the tree's reader: "PASS (203 checks ..."
port/native/app/tools/driver-fuzz.sh 600                # the fuzzer, 10 minutes: "0 found"
D=port/native/driver; $D/drive run $D/selftest/real $D/tests/real $D/tests/tree --exe OUT     # the real program
EXACT_PAR=1 EXACT_WITH="python3 -I $PWD/port/native/app/tools/driver-raw.py --requests R --cap 165 --" \
  port/native/app/tools/exact-gate.sh EXE               # the exact gate with a driver attached (R: "@sleep 400")
```

- `selftest/`: against `piconet_driver/fake_game.py` (the whole protocol): the handshake, the key, refusals, hangs,
  dropped links, every locator and wait message, the port rule, the sandbox guards, the end by PID in every exit
  path, the cap, the trace; the smoke test's client (settings, `--repeat`, the table, health, Linux staging, the lock).
- `selftest/real/`, `tests/real/`: the real program's start, input, quit, crash, hang, a killed runner, a build
  without the game side, the same frames whatever the pictures, the start report, the start as a player
  (`test_gate_as_player.py`: land.sh's gate `start-report`, `app/tools/start-report-gate.sh`).
- `tests/tree/`: each page's walk (Options, Practice, the pause menu, Replays and the bar, Create, Mods, Balance, the
  Garage, Course & Music, the lobby on a local server ...), each read back from what the program saved;
  `test_every_page.py` (every page a player reaches, one line a page); `test_rows_fit.py` (the row pages' rows inside
  the picture, clear of Now playing and the hints, at window shapes a player has: one test a shape; a window's size is
  set as a player's Windowed window, `settings` displayMode and windowPlace: `--size` / AURORA_TEST_SIZE does nothing
  once the program has its own window); `test_game_options.py` (the game's own controller
  options with a virtual GameCube-type pad: drawn, worked, a button setting and a calibration saved into the record).
- `tests/migrated/`: old scripted tests moved onto the driver (`APP_PAUSE_SCRIPT`, seam-online.sh, start-check.sh's walk).
- `tests/perf/` (measurements, not gates): `test_idle_threads.py` and `test_idle_online.py` put the game in a state and
  read every thread's CPU, wakes and waits there (`app/tools/threadcpu.exe`; handbook/app.md "How a thread waits").
- The exact gate with a driver attached stays byte-equal (silent; held with one `advance`). `app/tools/testgame.sh`
  and `testgame-lib.sh`: the staging, owner check, game slot, run gate and house locks wincheck and the driver share.

## The smoke test

```
D=port/native/driver
$D/drive smoke --exe OUT                  # the land set (smoke/parts.py LAND): boot and lap, about 100 s
$D/drive smoke --exe OUT --full           # every part, 553-604 s
$D/drive smoke --part lap --repeat 5      # one part, five times: min / median / max, N of M passed
  # also --size 2560x1440, --owner-data, --linux, --keep, --out DIR, --pictures (default fail)
port/native/app/tools/smoke-gate.sh EXE   # land.sh's gate `smoke`: the land set at every landing
SMOKE_FULL=1 port/native/app/tools/smoke-gate.sh EXE   # BEFORE A RELEASE: every part, on the build to be released
```

What it tests is the build named, whole: a program whose folder holds its DLLs (a release's stage, a landing's build
folder) runs with that folder's renderer and seed (`testgame.sh stage`; `RT=` names another runtime on purpose); a
program alone in its folder (build-fast.sh's output) takes menu-dev's newest runtime. Every game says which in its
staging line ("runtime ..."). The online parts (pages-online, online) start a lobby server of this PC's own from ONE
place, `TREE_SERVICE` (`piconet_driver/lobby.py`; also tests/tree's lobby walks and tests/perf): a piconet-service
checkout with `dotnet build` done (Online.Server's and Online.Bots' bin/Debug) and its protocol's stat pack
(`external/protocol/protocol/packs/gx-unleashed.fzstats`, the pack the server ships with); default the server
candidate the release ships with, `~/projects/rel-server-out/service`. A missing server or pack fails the part and
says so (a server of 0.7.0 refuses a pack with no version line, as the old default's was). Racers of the server's
own: `lobby.Bots` (Online.Bots from the same checkout, naming the game's build: `build_of`; the server started with
`extra=['--allow-ai-inputs']`), as `tests/tree/test_lobby_spectate.py` does. Ports: `SMOKE_LOBBY_PORT`
(47970) for online, `TREE_PORT` (47962) for pages-online, each with the next one for the relay. A Windows game's
relay UDP reaches the WSL server through `lobby.UdpBridge`: one socket towards the server for each socket of the
game's (a game's next race opens a new relay socket, and the server keys a relay seat by its address), Windows'
UDP reset report off. `LocalServer(laps=None, course=None)` leaves those words out: a Quick Play rotation of the
test's own (`extra=['--quick-play', FOLDER]`) says them, as `tests/tree/test_tv_race.py` does (Piconet TV over a lap
race, Knockout joined late, Death Race with `--tv-map game --tv-tags on`, Crown, a player's game: ports
`TV_RACE_PORT` 47880 and its relay, the feed `TV_RACE_FEED_PORT` 47890; read through `curl.exe` on Windows;
`TV_RACE_RECORD=DIR` keeps the feed's text and every state file seen).

One game a test, one after another (the session's slot: `DRIVE_GAME_LOCK=FILE` takes an exclusive flock a game).
Around every game the health hooks (`piconet_driver/health.py`): at the start, once its first page stands still,
the memory; at the end the memory held to bounds (commit, working set, growth in the test, a free image slot), the
frame times of the whole test (every `state` read summed: `game.perf_seen`), the log free of crash, hang, assert and
"no image slot left" words, then `quit`, exit 0, the process checked gone (10 s; Linux 90 s, Known open).

Measured 2026-11-21 (`--full --repeat 5`, WSL load 0.6-13, median 4; 2767 s): every part 5 of 5 but one lap whose
game never started (WSL's interop, "UtilAcceptVsock: accept4 failed 110": the PC's, not the program's). Also passed:
`--full --size 2560x1440` and `--owner-data` (courses again after their fixes), `--full --linux` (lap and courses
are `NOT_ON_LINUX`). The land set is boot and lap (2026-11-21: landings happen many times a day, and online needs
the piconet-service build, which is outside the repo); online, the pages and the courses run before a release. Medians:

| Part | Tests (games) | Proves | Windows, median |
|---|---|---|---|
| boot | `smoke/test_boot.py` (1) | a player's start: the start report's every unit, the main page, nothing unnamed | 10.5 s |
| pages | `tests/tree/test_every_page.py` (3) | every page a player reaches, no copy of the walk | 95.3 s |
| pages-online | `tests/tree/test_every_page_online.py` (1) | ONLINE, QUICK PLAY, CUSTOM LOBBIES on a local server | 16.1 s |
| courses | `smoke/test_courses.py` (3) | each of the 30 courses chosen in Course & Music, the demo switched to it and racing, no long-frame storm (one line a course) | 278.1 s (8-10 s a course) |
| lap | `smoke/test_lap.py` (1) | Sonic Oval's lap driven through the pad (lockstep), `race.lap` rising, the place against REPLAYS' results, the recording played to the same lap and place | 80.3 s |
| online | `smoke/test_online.py` (1) | a lobby race on a local server (CPUs fill it), its lap driven, its place against the recording's results, the lobby again | 82.3 s |

The pad's pilot (`smoke/pilot.py`): A held, the stick toward a point of the course's line ahead of the machine (pure
pursuit on `race.pos`), the stick's sense measured at the start; the line is the demo machine's path on Sonic Oval
(`smoke/line-36.json`; `SMOKE_SAMPLE_LINE=1` samples it again). Long frames fail a game or a course only when it is
slow throughout (health: over 60 + 15% of its frames; a course: over half of its switch's): bursts come from the
PC's other users (CPU and GPU) and are said (NOTE), not failed.

Reading a failure: the table names each failing test's trace folder (`drive trace DIR`); a health failure prints
every number and its bound. A bug of the program is said as a NOTE (the Linux end), never retried away. Adding a
part: a test file (or an existing walk, listed as it is), a row in `smoke/parts.py` PARTS (NOT_ON_LINUX when a Linux
game cannot hold it), LAND only when measured and it proves what the other gates do not. Each test its own game;
waits on the tree and `state` only.

## Known open

- Not covered: the "Restart to update" notice (no Velopack layout staged: `handbook/app.md` "Updates") and the disc
  screen: a hidden start ends there with its reason (`app_setup.c:1853`), and its loop (`app_setup_disc`) never runs
  `app_driver_frame` and draws without `menu_gx`. `race/map` has no rect (the core draws it). EXIT in a hidden run
  does not close the program (`app_menu.c`): a test quits with `quit`. A program that starts itself again (CLASSIC,
  an update's restart) is not followed: the new process has no key.
- PRACTICE's Back is two steps from its settings column, a picker or not (verified 2026-11-21: a row pressed, B: the
  focus to `practice/modes/race`; B again leaves): the page's own rule (`menu_practice.c` `prk_update`, its header's
  "B goes back to the modes, B again leaves"), not a picker's lost B. The owner keeps the two steps
  (2026-11-21); `test_every_page.py` walks them.
- A locator's focus without A (`press` plays a replay row; `click` too): `tests/tree/test_replays.py` steps the D-pad.
- Linux (lavapipe): while "Preparing graphics" runs the Garage's stand and the grid draw no pictures
  (`test_garage.py::test_emblem_sample_placed` fails there). No warm cache exists: making one under lavapipe needs
  more than a test game's 3 minutes (three runs: 11%, 30%, 6%; `drive warm-linux` keeps what a run made), and no
  longer game is run for it: the owner is setting up a real Linux PC with a GPU, which removes lavapipe's limit (the
  smoke test's lap and courses, `NOT_ON_LINUX`, wait for it too).
- Linux: after `quit` the program draws every picture its presenter still holds before it ends ("catch-up: ... frames
  waiting behind it", each pipeline compiled first): 12-16 s measured. A program finding; the smoke test's health
  says it (NOTE) and allows 90 s there. The smoke test's lap and courses do not fit a Linux game (`NOT_ON_LINUX`).
- Linux: a crash leaves no dump and a shown start's crash box keeps the process until the client ends it by PID; its
  pads row says "real controllers" (shown in its Xvfb). The cap check counts Windows games only.
- The `hang` event's `dump` is null (the event is sent before the dump is written); the client finds it in Logs.
- The main page's "Course" hint is in the tree in some frames and not in others.
