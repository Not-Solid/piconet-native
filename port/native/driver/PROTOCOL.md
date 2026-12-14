# The driver's wire protocol, version 1

The contract between the game (`port/native/app/app_driver*.c`) and a client (`port/native/driver/piconet_driver`).
How to use the driver: `handbook/driver.md`. Change this file, the game and the client in the same commit, and raise
`proto` for any change an older peer would misread.

## Connection

- The game never listens. Started with `--driver PORT` it dials `127.0.0.1:PORT` once, at the start, before the first
  frame. The address is not a word: only the port is, so the peer is always this PC.
- The key is `PICONET_DRIVER_KEY` in the game's environment: 64 hex digits (32 random bytes) the client made for this
  one start. The game reads it once at its entry and removes it from its live environment, so no child inherits it.
  `--driver` without a well-formed key, or a key without `--driver`: the game says so and ends (exit code 78).
- No listener, a refused dial, a failed handshake, or a handshake not done in 10 s: the game says why and ends
  (exit 78). It never runs undriven when it was asked to be driven.
- One connection per process. When it ends for any reason after the handshake (the client closed, died, or sent
  what the framing cannot recover from) the game ends itself through its ordinary end (`app_exit`), saying
  `driver: the connection ended: WHY`. A driven game never outlives its driver.
- Without `--driver` none of this exists: no socket is made, no thread is started, the tree hooks stay off.
- The client's port. A Windows game started from WSL (NAT networking) reaches a WSL listener only through WSL's
  localhost relay. The relay cannot take a port in Windows' excluded ranges (`netsh int ipv4 show excludedportrange
  protocol=tcp`), and a port a Windows program already listens on is that program's, not the relay's (seen: a tablet
  driver on 23130 took a game's dial; the game heard no client and ended 78). So for a Windows game the client picks
  its port in 20000-40999, outside every excluded range and every port `netstat.exe -ano -p TCP` shows LISTENING.
  One function does it for the client and for `driver-raw.py` (`piconet_driver/ports.py`).
- After a `fatal`, or when the client closed the link, the game sends no `ending` event; its exit code is its
  ordinary end's (0).

## Framing

- UTF-8 JSON, one object per line, ended by `\n`. No line breaks inside an object.
- Limits: 64 KiB a line to the game, 4 MiB a line to the client. A longer line to the game, bytes that are not UTF-8,
  or a NUL: the game sends `{"fatal":{"code":"framing","message":...}}` and closes. A line that is not a JSON object,
  or an object it cannot use, costs only that line: an error reply (with `"id":null` when no id could be read).
- Numbers are JSON numbers; frames and ids are integers. Unknown members of a request are an error
  (`unknown-member`), never ignored: a typo must not pass as a default.

## Handshake

All MACs are HMAC-SHA1 over ASCII text with the key's 32 bytes, written as 40 lower-case hex digits.

1. client: `{"driver":"piconet","proto":1,"nonce":"<32 hex>"}`
2. game: `{"hello":{"proto":1,"build":"<the build line>","commit":"<12 hex>[+changes]","pid":N,
   "platform":"windows"|"linux","nonce":"<32 hex>","mac":HMAC("game\n<client nonce>\n<game nonce>\n<pid>\n<proto>")}}`
   or `{"refused":{"code":"proto","speaks":[1],"build":"...","commit":"...","message":...}}` and it closes and
   ends (the client's message names both versions and the game's commit: use the client from that commit).
3. client checks the MAC, then: `{"auth":{"mac":HMAC("client\n<game nonce>\n<client nonce>")}}`
4. game checks it (constant time), then: `{"ready":{"frame":F,"clock":"held"|"free","lockstep":true|false}}`
   or `{"refused":{"code":"key","message":...}}` and it closes and ends.

The client accepts exactly one game per listener and closes the listener after the handshake.

What the key is for, and what it is not. It keeps a wrong peer out: another run's game or client, a stranger that
happens to hold the port, a process of another user. Before any proof the game sends only what step 2 holds, and
only to a peer that already spoke step 1's line: a stranger that does not speak the protocol gets nothing at all
(the tablet driver above got no byte). A stranger that does speak step 1 gets one MAC over both nonces, the PID and
the version. It is of no use to it: the key is for this one start, the game accepts only the `client` MAC over its
own fresh nonce, and the real client accepts only a `game` MAC over the nonce it chose itself. The words `game` and
`client` keep one side's MAC from being played back as the other's. The key is no guard against a process of the
same user: that one can read the game's environment at its start, and could relay both sides. Nothing here tries to
stop it; such a process can already do all the driver can.

## Requests, replies, events

- Request: `{"id":N,"cmd":"NAME", ...}`. `id` is any integer from 0 the client chooses; the reply carries it back
  and the client checks it. One request at a time: a request sent before the reply to the one before is answered
  `busy` and not run.
- Reply: `{"id":N,"ok":true,"frame":F, ...}` or
  `{"id":N,"ok":false,"frame":F,"error":{"code":"CODE","message":"plain words", ...}}`.
  `frame` is the game's shown-frame count (`app_frame`'s) when the reply was made.
- Events, sent by the game between replies: `{"event":"ending","why":"...","exit":N}` (its end has begun),
  `{"event":"crash","line":"...","dump":"PATH or null"}` (sent from the crash's hook when it can be),
  `{"event":"hang","ms":N,"why":"...","dump":"PATH or null"}`. `dump` is null when the dump is not written yet: the
  client then looks for the newest `.dmp` in the sandbox's Logs folder.
- `{"event":"alive","presents":N,"frame":F}` about every 500 ms from the hang watch's thread (app_driver.c, render1-a3r15):
  N the presents that reached the window since the start, any kind (the start cover's ring frames included; Aurora's
  `aurora_present_shown`), F the frame at the game's last pump. None when the renderer counts no presents (headless).
  The client (conn.py) waits past a request's bound while N rises (a start held under the cover answers nothing while
  every pipeline is made, its ring presenting), and ends the wait on no new present for 2 s, the frame unmoved for
  120 s, a `hang` event, or the game's wall-clock cap. Alive events are kept as state, not in the event list or trace.
- Requests are taken and run on the game's thread at one place in the frame (`app_driver_frame`, before the frame's
  input is read). The socket's thread only reads and writes lines.

## The clock

- `free`: the game runs on as a player's does. A request takes effect at the next frame.
- `held`: the game stands at `app_driver_frame` whenever no request needs frames, pumping its window and telling the
  hang watch it waits on its driver. Only `advance` and `wait` let frames pass. So a test is a function of its
  requests alone: the same requests give the same frames, pictures and recordings.
- `held` is the start's clock when the run is lockstep (not `app_frames_on_clock`: no pace, no sound device, no
  lobby); otherwise `free`, and `clock` to `held` is refused (`not-lockstep`).

## Commands

| cmd | members | reply (beside id, ok, frame) |
|---|---|---|
| `ping` | | |
| `clock` | `mode`: `"held"`\|`"free"` | `clock` |
| `advance` | `frames`: 1..36000 (either clock: the reply comes when that many frames have passed) | `frame` after them |
| `pad.plug` | `pad`: 1..4, `type`: `"xbox"`\|`"playstation"`\|`"switch"`\|`"gamecube"`\|`"steam"` (default xbox) | `name`, `frames`: how many passed until the input module had opened it (120 at most, then `no-pad`) |
| `pad.unplug` | `pad` | |
| `pad` | `pad`, and any of `buttons`: [names] (all held ones; others released), `lx ly rx ry`: -1..1, `lt rt`: 0..1 | |
| `key` | `key`: a key name, `down`: bool | |
| `text` | `text`: what a keyboard would type (up to 256 code points) | |
| `mouse` | any of `x y`: 0..1 of the picture (across, down), `buttons`: [`left` `right` `middle`], `wheel`: notches; `leave`: true takes the pointer out | |
| `tree` | `under`: an id (optional; an id the tree has not: `no-node`) | `tree` (below) |
| `wait` | `until`: COND, `frames`: 1..36000 | `waited`: frames |
| `state` | | `state` (below) |
| `report` | | `report`: the start report's rows |
| `shot` | `file`: a plain name (`[A-Za-z0-9._-]`, ending `.png`, 128 at most), written into the folder the start named (`PICONET_DRIVER_OUT`); `width`: 64..3840 or absent for full (never scaled up) | `file`, `width`, `height` |
| `quit` | | then `ending`; the window's own close path |

- A pad is an SDL virtual gamepad the game attaches (`pad.plug`) and sets (`pad`): SDL lists it, the input module
  opens it and the player's own port set-up and mapping decide what the game reads, as for a pad plugged into USB.
  Button names are SDL's: `a b x y back guide start ls rs lb rb dup ddown dleft dright`.
- `key`, `text` and `mouse` go into the window's own queue: on Windows the queue `window_proc` fills, on Linux SDL's
  event queue. Never OS input. Key names are the window's (`Enter Escape Space Tab Backspace Up Down Left Right F1..F12
  A..Z 0..9 Shift Ctrl Alt` ...; the full list is `app_driver_keys.h`).
- Sticks and triggers are SDL's: `lx rx` right is positive, `ly ry` DOWN is positive, `lt rt` 0..1.
- An input request replies at once (`held`) or at the next frame (`free`); it never waits for an effect. Waiting is
  `wait`'s job. The one exception is `pad.plug`: a pad is of no use until the input module has opened it, so its
  reply waits for that. `key`, `text` and `mouse` before the window exists: `no-window`.
- `shot` is the next shown picture: exactly one frame passes, under either clock (the reply's `frame` is the
  picture's). So that a test's frames do not depend on whether pictures are kept, the client lets one frame pass
  (`advance` 1) wherever it would have taken a step's picture and takes none.

## The tree

`{"frame":F,"page":"ID","changing":bool,"nodes":[NODE...]}`, the tree of the last finished frame, in draw order.
`page` is null when the menu drew nothing that frame (a race, a load); while a page changes it is the page being
gone to, and `changing` is true. `"full":true` when the frame said more nodes than the tree holds (2048; the rest
are left out). With `under`: `"under":"ID"` and only the nodes below that one.

NODE: `{"id":"options/display/vrr","role":"switch","label":"VRR","rect":[x0,y0,x1,y1],"is":["focused","checked"],
"value":"On","parent":"options/display","hit":1234,"count":N,"first":N}`

- `id`: stable, path-shaped, lower case, never from a label a player reads. Unique in a frame.
- `role`: `page dialog panel tab list item row button switch choice stepper slider range field slot pip card text
  image meter hud`, and `error`: a node said with an id already said in the frame (its id the first's plus `#dupN`)
  or with a key that is not lower case `[a-z0-9_.-]`; the log says which, once. A test that finds one fails.
- `label`: the words drawn, as drawn. `value`: the value drawn (a row's choice, a field's text, a meter's number).
- `rect`: 0..1 of the picture. A node not on screen (a list's row scrolled out) is not in the tree; its list says
  `count` (all rows) and `first` (the first drawn).
- `is`: any of `focused selected checked disabled open editing busy`.
- `hit`: the pointer id of its hit region, when it has one. `{"role":"unnamed","hit":N,"rect":[...]}` nodes are hit
  regions no tree call named: a page not yet covered. The smoke test fails on them. They come after the named nodes
  and have no id; only a locator of the role alone (`{"role":"unnamed"}`) matches them.
- A container (a page, panel, list) with nothing under it, no words and no region of its own is not in the tree (it
  drew nothing). A list given its place is there with `count` 0 when empty.

## Conditions (`wait`'s `until`)

- `{"page":"ID"}`: that page shows and no change is under way.
- `{"node":LOCATOR}`: one node matches. With `"is":[...]`, `"not":[...]`, `"value":"..."`: and it is so.
- `{"gone":LOCATOR}`: none matches.
- `{"count":LOCATOR,"op":OP,"n":N}`: how many match.
- `{"state":"race.lap","op":OP,"value":V}`: a member of `state`, by dotted path. OP: `== != < <= > >=`.
- `{"still":N}`: the tree was equal for N frames (the `frame` member aside).
- `{"all":[COND...]}`, `{"any":[COND...]}`, `{"not":COND}`. `not` is the negation only when it is the object's one
  member; beside `node` it is the list of states the node must not be in.

LOCATOR: `{"id":"..."}`, or any of `"role"`, `"label"` (equal, case kept), `"label_has"`, `"under":"ID"`, together.
`under`: the node has that id among its ancestors (the node with that id is not itself a match).
A locator that matches several nodes where one is asked for is an error (`ambiguous`, with the matches), never the
first.

What a false tree leaf says it found instead: `page`: `{"page","changing"}`; `node` with no match: `{"page",
"changing","nodes":N,"nearest":[up to 5 nodes, by id and label]}` (and `"under_missing":true` when no node has the
`under` id); `node` matched but not so: `{"id","is","value"}`; `gone`: `{"matches":N,"nodes":[up to 5]}`; `count`:
`{"count":N,"page"}`; `still`: `{"still":N}`. An `ambiguous` error's `matches` lists up to 20.

`wait` that runs out: `{"ok":false,"error":{"code":"timeout","message":...,"until":COND,"failed":[the leaf
conditions that were false, each `{"cond":LEAF,"instead":what was there}`],"waited":N,"tree":TREE}}`.

## State

`{"frame":F,"frames":{"shown":F,"steps":S},"scene":{"kind":"menu"|"race"|"replay"|"practice"|"load",
"course":N,"loading":bool},"race":{"on":bool,"online":bool,"demo":bool,"lap":N,"laps":N,"laps_done":N,"seat":N,"machine":N,"custom":bool,
"pilot":N,"place":N,"racers":N,"speed":KMH,"pos":[x,y,z],"finished":bool,"out":bool,"attack":{"spin":bool,"side":bool},"boost":{"seat":bool,"seats":MASK,"lap_one":MASK},"seats_now":{"speed":[KMH,..],"finished":MASK,"out":MASK,"handed":MASK},"paused":bool,"mines_off":N,"mines_back":N,
"followed":N,"points_page":[{"seat":N,"place":N,"gain":N,"total":N,"award":N},..]},"flow":{"where":TEXT},"chat":{"frames":N,"drawn":N,"missed":N},"game_options":{"state":TEXT,"sub":N,"game_2d":bool},"perf":{"frame_ms_mean":..,
"frame_ms_max":..,"long_frames":N,"since":F},"sound":{"music":bool,"music_gain":G,"host_music_gain":G,"effects_gain":G,
"level":L,"music_voices":N,"music_track":N,"music_played":N,"music_lists":N,"music_stalls":N,"music_jumps":N,"deck_s":S,"game_level":L,
"game_out":G,"game_held":bool,"frames_out":N,"host_track":T},
"mem":{"host_mb":..,"commit_mb":..,"images":N,"images_pool":N}}`

Read from the program's own state (the core's race view, the frame times `app_frame` keeps), never from the game's
memory by address. `perf` counts since the last `state` request. A member the program cannot say now is left out
(never a made-up 0), and a `wait` on it fails at once saying so (`no-state`).

- The race's facts (`seat place racers laps_done finished out speed pos`) come from ONE read-only accessor,
  `app_core_race_facts_of` (`app/app_core.cpp`: the core's racer reader `net::ReadRacer`, the game's own verdict of
  a racer out `out_test::Out`, the facts table's speed, position and progress), said in a race, a practice, a replay
  and the menu's demo, never while `scene.loading`. Its seat: a race's or a practice's the player's own (the seat
  the game's seat routines use); a replay's the racer the picture follows; the demo's the machine the menu's camera
  follows (`race.demo` true). `lap` = `laps_done` + 1, at most `laps`; `place` is the racer's rank + 1 (an online
  race's place is the core's rank too, not the lobby board's, which is 0 unless a mode places).
- `machine`, `custom`, `pilot`: what the seat races, from the race's own block (the image's 'FZRC', which the match
  start or the menu's set-up wrote): `machine` the seat's machine byte (a stock machine 0-40, or 50 for a custom build),
  `custom` true when that seat's custom entry is used, then `pilot` the stock machine whose pilot drives it.
- `attack`: the racer's attacks under way (`spin`, `side`): the attack routine's own counters (fn_1_287E8; the facts'
  `MACHINE_SPIN_LEFT`, a spin's rotation left, and `MACHINE_SIDE_COUNT`, a side attack's countdown above 1), which an
  attack refused (`sim_rules_mode.c attack_off`) never starts. Proof: `tests/bugs/test_attack_refused.py`.
- `boost`: energy boosts under way, the machines' own countdown of an energy boost (+0x18B; a dash plate's is +0x18A):
  `seat` the racer's, `seats` every racer's (bit k: seat k, CPUs included); `lap_one` the racers with no lap completed
  yet (progress laps 0). With the lap-1 rule (fn_1_331EC, rule flag 0x10 clear) no seat is in both. Proof:
  `tests/bugs/test_create_page_modes.py`.
- `seats_now`: every racer now, read only: `speed` its km/h (a tenth; -1 none), `finished` the racers finished (flag
  0x10000), `out` the racers out by the game's own verdict, `handed` the racers the mode gives to the CPU (the seat's mode record HAND that the stand-in reads,
  sim_seat.c: `hand_to_cpu`, or every racer still racing when the mode ends the race, api 0.7.60), a bit a seat. Proof:
  `tests/bugs/test_end_hands_to_cpu.py`.
- `lap_times` (`sim_rules_results.c sim_img_lap_times`), in thousandths: `best` every racer's best lap as the game
  times it (the progress record's, the line's crossing taken within the step; 0 no lap), `given` the mode's results
  time (`seat.result_time`, api 0.7.60; -1 none), `column` the results list's time (the seat's results record; -1 none
  written), `list` the player's own lap list (1 to 8 laps ago, as the top right shows them), `shown` the HUD's SCORE as
  a time (`show_time`; -1 none), `row` each racer's results state (the record's +0xE: its place from 0, 255 RUNNING,
  254 DISQUALIFIED: the game's times list draws the word in place of a time), `order` the standing's seats row by row
  (R+0xE, the order the end holds). Read only. Proof: `tests/bugs/test_create_page_modes.py`.
- `mines_off`, `mines_back`: the race's mines that went off and came back (`sim_rules_mines.c sim_img_mines_counts`:
  the mine rule's countdowns' block); left out with no block (the rule off). `followed`: in a live race watched (a
  lobby's race spectated, a racer out or finished who watches) the seat the picture follows (`app_core_watch`); `seat`
  stays the player's own.
- `points_page`: while the results' points page (a mode's: `award`, `results_title`, `points_table`) is open, every
  racer's row as the page draws it, in its order, the rows it has not scrolled to included (`sim_rules_results.c
  sim_img_points_row`: the page's order, the record's place, its +N (the seat's points from award, 0 to 999 as the drawer's Grand Prix pages hold theirs; -1 none drawn) and total), with
  `award` the mode's own points of that row's seat. Left out while the page is not open. Proof:
  `tests/bugs/test_points_page_rows.py`.
- `sound` (app_sound.c `app_sound_said`, published from the heard output, never a background race's): `music` Music On /
  Off as the mixer has it; the gains now, 0..1 (`music_gain` the game's music voices': Music volume, On / Off and the
  course music's hand-over; `host_music_gain` the host's players'; `effects_gain` every other voice's); `level` the RMS
  of what goes to the device over the last quarter second, of full scale, before Master volume (a muted run says it
  too); the game's first music voice: `music_voices` in the last list, `music_track` the track word its player started
  last, `music_played` its advance since the start (jumps left out), `music_lists` the lists measured, `music_stalls`
  and `music_jumps` the lists it stood or jumped; `deck_s` the seconds played of a host deck that plays (only then), `host_track` its track's file name ("" none: the game's own music or nothing; app_music.h app_music_host_track).
  `game_level` the game's own part of what is heard (the shown race's sound after the output level, before the host's
  decks: RMS of full scale over the last quarter second), `game_out` that output level then (app_sound_fade, 0..1),
  `game_held` Piconet TV's hold on it (app_sound_fade_hold: from a watched race's end until the next race is shown),
  `frames_out` the sound frames heard since the start (a `--wav` file's frames). The renderer makes what is heard, at
  the device's pull, and the game's own DSP is its control step, which mixes nothing: with `--mute` and no device the
  levels (`level`, `game_level`) are of silent lists, so a test that listens opens the device at gain 0 on SDL's dummy
  driver (`APP_SOUND_OPEN_MUTED=1`; the driver's games run on that driver); `frames_out` then counts the device's
  frames, which go on through a long frame of the game. The shown race's own numbers (`music_gain`, `effects_gain`,
  the music voice's) are read on the game's thread, list by list.
- `chat`: the chat box's frames since the start (menu/menu_social.c `ms_frame_said`): `frames` it belonged on the
  screen (online, on one of its pages or over the lobby's race), `drawn` in, `missed` from (a frame it belonged on with
  no drawing of it: a load, a hand-over). Always said.
- `flow.where`: where the player is, as the game's own line says it at each change (`[flow] where at frame F: top ... |
  world ... | lobby ... | pad ...`, app/app_flow.c): the page or what is over the race, the world shown (the menu's race,
  driven, a lobby's race raced or spectated, a load's phase), the lobby's stage as the server tells it, the pad's owner.
- `game_options` (only while a visit to the game's own controller options is under way, app/app_gameopts.c
  `app_gameopts_said`): `state` the visit's state as its log line names it (`asked options loading opening open
  leaving`), `sub` the game's sub-mode now (0x4D its controller menu, 0x50 Calibration, 0x52 Customize, 0x4C its save
  screen; -1 between two), `game_2d` the game's 2D (its menus' every item and text) drawn this frame: the HUD's one
  answer, `gfx_hud_hidden` (app/app_hud.c).
- `mem.host_mb` the working set, `mem.commit_mb` the commit (Windows' private bytes; Linux's data pages), `mem.images`
  the menu's image slots in use of `mem.images_pool`.

## The start report

`{"report":[{"unit":"updates","decided":"off","why":"no update feed in a hidden start","at":"start"|"first frame"}...]}`
Units: `run window sound pads disc paths layout updates discord lobby mods driver`. Every unit says one row at the
moment it decides; the same row is one log line, `start: UNIT: DECIDED: WHY`, in every run.

## Error codes

`busy unknown-cmd unknown-member bad-value bad-json not-lockstep no-pad no-window no-node no-state ambiguous
timeout bad-path shot-failed ending`
