# The program's test switches, and which the driver replaces

Every environment variable the program reads in `port/native/app`, `menu`, `net` and `gfx` (not their `tools/`,
`tests/`, `third_party/`), and every word of its command line, gathered by `switches.py` beside this file (standard
library, `python3 -I`): `switches.py` prints the table's skeleton (name, where it is read, who uses it, the comment at
the read); `switches.py --check` fails when the tree reads a name with no row here, a row names nothing the tree reads,
or an environment read takes a computed name the script does not know (its `INDIRECT` table); `--count` gives the
numbers. Counted 2026-11-21 on native/driver-main with native/dev merged (3c8d1869): **364 environment names (187 `APP_*`)
in 502 reads, and 58 command-line words**; outside `app/entry_cpu.c` (the start's latch) 356 names in 487 reads
(native/dev gained 16 names and 19 reads in the nine hours between the first count and the gate: the lanes, the
matrix library, the native renderer's parts). (The review's "258 getenv
calls, 318 names, 218 `APP_*`" was counted another way, by hand; these come from the script and repeat.)

A row's "what it does" is read from its use (the read and its comment); "unverified" says a driver path was not tried.
Users: the first scripts and handbook lines that name it (`switches.py` finds them; "-" none: a switch no committed
script or page uses).

## Classes

| Class | What it is | The driver |
|---|---|---|
| `input` | feeds input by a script or a timeline | replaces it: `game.pad(n)` (press, hold, stick, trigger, plug, unplug), `game.key`, `game.text`, `game.mouse`, `find(...).press()/click()/set()/type()` |
| `route` | jumps to a page, a race or a state a player reaches by pressing | replaces it by walking there (`find(...).press()`, `wait(page=)`), or by the Options row a player sets |
| `observe` | prints or dumps something a test reads | replaces it where `tree`, `state`, `report`, `shot` or the trace say the same (named in the row); an engine dump stays |
| `measure` | times or counts performance | `state()['perf']` in part (frame times); a profiler stays |
| `tune` | sets a number or a choice over the default or the player's setting | where an Options row exists, `set()` on it; else it stays |
| `decide` | changes what a unit decides: the review's bug class (the way before for comparisons, determinism, a test-only branch) | never; each is a test-only decision (README "Test-only decisions" row named where it has one) |
| `redirect` | points the program at another place (a folder, a feed, a server, a pipe) | never: how a test stays in its sandbox |
| `fault` | makes a fault on purpose (crash, hang, a slow frame, a check made fatal) | never |
| `platform` | the system's own variable (HOME, PATH, XDG_*, DISPLAY ...), read as any program reads it | not a test switch |
| `player` | a word a player's start or the start file gives | not a test switch; the driver passes it |
| `other` | a tool's run, the program's own child, the driver itself | said in the row |

## The table

| Name | Read at (file function) | What it does | Users | Class | The driver |
|---|---|---|---|---|---|
| `--aurora` | app/app_main.c start | Aurora's DLL | app/tools/film.sh:20, app/tools/land.sh:25, app/tools/seam-check.sh:299 | redirect | never |
| `--aurora-data` | app/app_main.c start | Aurora's cache folder | app/tools/seam-check.sh:299, app/tools/seam-online.sh:78, app/tools/wincheck.sh:202 | redirect | never |
| `--ax-record` | app/app_main.c start | the AX mixer's every input and output, list by list, to a file (licence clean-up test recordings) | - | observe | never |
| `--bundle` | app/app_main.c start | the bundle folder (menu art) | app/tools/hold-gate.sh:205, app/tools/presence-test.sh:51, app/tools/seam-check.sh:88 | redirect | never |
| `--config` | app/app_main.c start | a launch file: a race (or replay) started at once, no menu | app/tools/exact-gate.sh:96, app/tools/hold-gate.sh:205, app/tools/seam-check.sh:132 | route | walk PRACTICE/REPLAYS by press() (the menu's race; a launch file's own path: never) |
| `--controllers` | app/app_main.c start | the controllers listed, then the end (a tool's run) | handbook/app.md:720 | other | never |
| `--crash-dump` | app/app_crash.c app_crash_dump_main | the crash writer's child process (the program's own) | app/tools/land-lib.sh:82, app/tools/owner.sh:14, app/tools/testgame-lib.sh:148 | other | never |
| `--data` | app/app_main.c start | the user data folder | app/tools/exact-gate.sh:76, app/tools/presence-test.sh:50, app/tools/seam-check.sh:83 | redirect | never |
| `--demo` | app/app_main.c start | the demo race (with --race-from) | app/tools/exact-gate.sh:91, app/tools/exact-gate.tsv:5, app/tools/hold-gate.sh:17 | route | never (the start file's) |
| `--demo-course` | app/app_main.c start | every demo race on course N | app/tools/wincheck.sh:15 | tune | never |
| `--demo-courses` | app/app_main.c start | the demo's courses (quickplay or game) | - | tune | never |
| `--demo-every-course` | app/app_main.c start | the demo through every course | - | tune | never |
| `--demo-frames` | app/app_main.c start | the demo's course switch every N frames | app/tools/seam-check.sh:30, app/tools/start-check.sh:38, handbook/app.md:738 | tune | never (tests/migrated/test_start_check_walk.py keeps it) |
| `--demo-grid` | app/app_main.c start | the demo's grid | - | tune | never |
| `--demo-seed` | app/app_main.c start | the demo's seed fixed (determinism) | app/tools/exact-gate.sh:91, app/tools/exact-gate.tsv:5, app/tools/presence-test.sh:51 | decide | never; README "Test-only decisions" |
| `--disc` | app/app_main.c start | the disc image | app/tools/exact-gate.sh:76, app/tools/hold-gate.sh:204, app/tools/presence-test.sh:50 | redirect | never (the client writes discPath, a player's choice) |
| `--disc-default` | app/app_main.c start | the disc when neither --disc nor settings.json names one | handbook/app.md:70 | redirect | never (the client writes discPath) |
| `--disc-probe` | app/app_main.c start | the disc probed, then the end (a tool's run) | handbook/app.md:459 | other | never |
| `--driver` | app/app_driver.c app_driver_start; app/app_main.c start | the driver's connection | app/tools/driver-raw.py:6, app/tools/exact-gate.sh:47, driver/PROTOCOL.md:9 | other | the driver itself |
| `--dump` | app/app_main.c start | memory dumps (a tool's run) | tools/README.md:15, tools/ramdiff.py:6, gfx/tools/ramcmp.py:6 | observe | never |
| `--frames` | app/app_main.c start | the run ends at frame N | app/tools/appimage-run.sh:39, app/tools/exact-gate.sh:6, app/tools/film.sh:20 | route | game.close() (quit) |
| `--fzgx-log` | app/app_main.c start | the game's own log lines | handbook/app.md:74 | observe | never |
| `--game` | app/app_main.c start | the same as --disc (the launcher's word) | handbook/app.md:23 | redirect | never |
| `--hfr` | app/app_main.c start | high refresh on | handbook/app.md:22, handbook/menu.md:510 | tune | Options' high refresh by set() (unverified) |
| `--import-emblem` | app/app_main.c start | an emblem imported from a file at the start | tools/emblem_gci.py:3 | input | GARAGE EMBLEM import by press() (test_garage.py) |
| `--import-gci` | app/app_main.c start | a GCI imported at the start | - | input | GARAGE EMBLEM import (unverified) |
| `--last-resort-box` | app/app_start.c box_child | the last resort's message box child | handbook/app.md:98 | other | never |
| `--lobby` | app/app_driver.c app_driver_start; app/app_main.c start | the server to link to (a player's word) | app/tools/hold-gate.sh:17, app/tools/seam-online.sh:9, app/tools/start-check.sh:57 | player | the driver's start passes it (127.0.0.1 only) |
| `--lobby-chat` | app/app_main.c start | a chat line said once in the lobby | - | input | chat/field type() and Enter (test_lobby.py) |
| `--lobby-name` | app/app_main.c start | the racer's name for the lobby | app/tools/hold-gate.sh:206, app/tools/seam-online.sh:96 | route | Options > Online racer name by type() (test_options.py) |
| `--tv` | app/app_tv.c app_tv_words | Piconet TV: the server the TV watches from (the broadcaster seat; app/app_tv.h) | - | player | the TV's own start: the driver starts one only as test_tv_notice.py's second game, on its local test server (start.py local_only checks --tv) |
| `--tv-director` | app/app_tv.c app_tv_words | Piconet TV: auto or leader, the watched races' camera director (match.director) | - | tune | stays (the TV's) |
| `--tv-feed-port` | app/app_tv.c app_tv_words | Piconet TV: the live feed's loopback port (http://127.0.0.1:N/feed; default 47920, 0 none; net/tv_feed.h) | driver/tests/tree/test_tv_race.py | redirect | stays (the TV's; tests use 47890-47899) |
| `--tv-key-file` | app/app_tv.c app_tv_words | Piconet TV: the broadcast key's file (else PICONET_TV_KEY) | - | redirect | never |
| `--tv-map` | app/app_tv.c app_tv_words | Piconet TV: off (default) or game: our course map top right over a watched race (the owner's choice; the clean picture has none) | driver/tests/tree/test_tv_race.py | tune | stays (the owner's choice) |
| `--tv-music-test-seconds` | app/app_tv.c app_tv_words | Piconet TV, a test's: each track of the TV's music between races cut to S seconds (app_music.c "Piconet TV's music"), so a test hears a whole pass of the bag | driver/tests/tree/test_tv_music.py | tune | stays (a test's TV) |
| `--tv-names` | app/app_tv.c app_tv_words | Piconet TV: on or off, no racer's name on the stream (the picture and the results' rows) | - | tune | stays (the TV's) |
| `--tv-restart-hours` | app/app_tv.c app_tv_words | Piconet TV: the restart point's running time in hours (default 12; 0 off): the program ends at a quiet point with exit code 75 | - | tune | stays (the TV's) |
| `--tv-restart-mib` | app/app_tv.c app_tv_words | Piconet TV: the restart point's memory in MiB (default 3072; 0 off): the program ends at a quiet point with exit code 75 | - | tune | stays (the TV's) |
| `--tv-state` | app/app_tv.c app_tv_words | Piconet TV: the overlay's state.json (default tv-state.json beside settings.json) | - | redirect | never |
| `--tv-tags` | app/app_tv.c app_tv_words | Piconet TV: off (default) or on: the name and mode tags over the machines in a watched race (the owner's choice) | driver/tests/tree/test_tv_race.py | tune | stays (the owner's choice) |
| `--lobby-official` | app/app_main.c start | the official server | - | route | never (house rule) |
| `--lobby-queue` | app/app_main.c start | the link queued at once (no menu press) | app/tools/seam-online.sh:69 | route | ONLINE > QUICK PLAY > JOIN by press() (tests/migrated/test_lobby_race.py) |
| `--lobby-script` | app/app_main.c start | the lobby link driven by acts from FILE with no menu | handbook/app.md:731 | input | the lobby's pages by press()/set()/type(): tests/migrated/test_lobby_race.py, test_lobby.py |
| `--log` | app/app_main.c start | the verbose log | app/tools/driver-raw.py:29, app/tools/exact-gate.sh:76, app/tools/presence-test.sh:50 | observe | the driver passes it (traces' log slices) |
| `--menu` | app/app_main.c start | the menu over the demo (the start file's) | app/tools/presence-test.sh:51, app/tools/seam-check.sh:88, app/tools/seam-online.sh:69 | route | the driver's start (a player's start) |
| `--menu-script` | app/app_main.c start | the menu's buttons from a FRAME KEYS script, the clock 1/60 s | app/tools/presence-test.sh:110, app/tools/seam-check.sh:88, app/tools/seam-online.sh:69 | input | game.pad()/key/mouse and find().press(): tests/migrated/*; README "Test-only decisions" app_menu.c |
| `--mode-file` | app/app_main.c start | a mode file for the race (a tool's) | tools/fastbuild.py:284 | route | Practice's modes list by press() (a player's mode file: MODS) |
| `--module` | app/app_main.c start | the compiled module | - | redirect | never |
| `--mute` | app/app_main.c start | no sound (a player's word and the house rule) | app/tools/appimage-run.sh:4, app/tools/exact-gate.sh:76, app/tools/hold-gate.sh:204 | player | the driver passes it |
| `--sound-check` | app/app_main.c start | `records`: a second exact mixer fed only by the sound's records (app_sound_records.c) is compared with the game's list by list; `control`: the game's mixer is the control step and the sound heard is the records' mixer's; totals in the log ("sound: check") | - | test | sound-3's proof of the records and the control step |
| `--sound-fx-check` | app/app_main.c start | the game's aux effects (their callbacks on the game's CPU, the exact mixer's way) compared list by list with the renderer's effect code at 32 kHz; totals in the log ("sound: fx check") every 4000 lists and at the end | - | test | sound-4's proof of the effects |
| `--sound-character` | app/app_main.c start | `console`: the voices in the console's character (linear interpolation onto the AI's 32 kHz timeline); `clean`: the band-limited conversion; over Options' "Console sound" (settings.json "consoleSound") | - | test | a start file forcing either (sound-4: the owner's listening) |
| `--sound-device-rate` | app/app_main.c start | HZ (22050..192000): the renderer's stream opened at HZ whatever the device's own rate (SDL converts if the device keeps its own) | - | test | sound-4's hidden runs at the owner's 192 kHz on SDL's dummy device |
| `--sound-spatial-audio` | app/app_main.c start | `stereo`: plain stereo, nothing placed (as before); `headphones`: around, binaural on 2 channels (head-related filters per source); `5.1`, `7.1`: around, over 6 or 8 speakers (a device with fewer channels plays the nearest it can); `headphones-noair`: headphones without the air's loss by distance (the air's default: NAX_RND_AIR in audio/include/nax/render.h); over Options' "Spatial audio" (settings.json "spatialAudio") | - | test | a start file forcing it (surround-1, surround-2: the owner's listening) |
| `--sound-acoustics` | app/app_main.c start | the course's baked acoustics (acoustics-1, combo-1, bake-1; handbook/app.md "Acoustics"): `on`: the course the game loads (any course, a custom one too: the files the game reads) is baked (Embree, background priority) from its course file's first read, kept in the cache folder one file a course (acoustics-courseNN.bin, baked anew when any file it came from or the bake's version differs); the placed sounds get the place's six early reflections (each placed by the renderer's own placement on headphones and speakers, in the camera's frame) and its tail, a rival's engine heard through the course duller and quieter; plain sound until the bake is ready (an offline race's start waits for it under the load's cover, at most 20 s; a race of the lobby's never waits); off while the menu is up, on while the player drives the menu's race; `full`: as `on`, at the level the bake's record asks (the send at the voices' power, read through the renderer's carry bank and fractional delay: render_acou.h "Two levels"); `no-blocking`: `on` without the blocked rivals; `no-game-reverb`: `on` with the game's own aux returns (its reverb) muted while ours plays; `no-open-tail`: `on` with no tail where the bake's probe rays find the place open; `off`: nothing, the sound sample for sample as without it. Over Options' "Acoustics" (settings.json "acoustics": On is `on`; default Off, APP_ACOUSTICS_DEFAULT in app/app_core.h) for the run: the row then moves nothing | - | test | the owner's listening (bake-1's start files); the levels and ways no row has (`full`, `no-*`) |
| `--sound-acoustics-speed` | app/app_main.c start | N from 1 to 16 (default 4, APP_SOUND_ACOUSTICS_SPEED_DEFAULT in app/app_sound_acou.h: the owner's choice by ear, 2026-12-08; 1: the real times, sample for sample as without the factor): every time the acoustics add divided by N, as if sound went N times faster (each reflection's delay, the tail's pre-delay and its decay times); applied in the renderer (render_acou.c, nax_rnd_acou.speed); the bake, the kept files and every level unchanged; the direct sound untouched (handbook/app.md "Acoustics") | - | test | the bench's N=1 proof (render without the factor); a listening comparison at the real times |
| `--sound-device-channels` | app/app_main.c start | N (1..8): the device taken as N channels (Spatial audio's 5.1 and 7.1 open the stream with 6 or 8 channels when it has them, and Options greys the ones it has not; SDL converts to the device's own) | - | test | the hidden runs at 6 and 8 channels on SDL's dummy device (surround-1; spatial-1's Options tests) |
| `--sound-click-test` | app/app_main.c start | a 1 ms click on each D-pad press on port 1, in the list a sound asked for on that step lands in; the log says each one (the sound's delay measured with a microphone: handbook/app.md "The sound's queue") | - | test | the owner's measurement (sound-2) |
| `--sound-crackle-trace` | app/app_main.c start | each discontinuity at the renderer's output (counted always: the end's "sound: the renderer's output: N discontinuities") also said as a log line "sound: crackle trace: ..." with where, how large, and what the renderer did in the 10 ms before it (voices started, joined, stopped, their gains, streams moved, records applied, stalls, the compressor) | - | test | crackle-1: finding the owner's crackle with Music off |
| `--sound-headroom-trace` | app/app_main.c start | each moment the renderer's mix went over full scale at some stage (counted always: the end's "sound: the mix's headroom ...") also said as a log line "sound: headroom: ..." with where, how long, each stage's largest sample and frames over full scale (the game's mix, with the acoustics, after the console's compressor, with spatial audio's placed sources), the compressor's gain, the voices and sources heard | - | test | fidelity-1: where the mix's peaks come from |
| `--sound-headroom-off` | app/app_main.c start | the output's levels as before fidelity-1: no headroom (the renderer otherwise puts the sound 3.5 dB lower before its limiter wherever the output is not the console's own mix: Console sound off, Spatial audio Headphones or speakers, Acoustics on; 4.3 dB while the acoustics run on Stereo) | - | decide | fidelity-1: before and after in one build |
| `--no-mods` | app/app_main.c start | no mods loaded | - | decide | never (unverified) |
| `--no-mute-city-ground-fix` | app/app_main.c start | the Mute City ground fix off | - | decide | never |
| `--no-pace` | app/app_driver.c app_driver_start; app/app_main.c start | no pacing (as fast as it goes) | handbook/app.md:164 | decide | never |
| `--no-title` | app/app_main.c start | the main page first | handbook/menu.md:507 | player | the driver's start (Skip title screen) |
| `--no-true-widescreen` | app/app_main.c start | no true widescreen | - | decide | never |
| `--original-game` | app/app_main.c start | the original game started (CLASSIC) | app/tools/start-check.sh:261, handbook/app.md:78, handbook/gfx.md:84 | route | after: the driver follows a restarted program |
| `--rivals-log` | app/app_main.c start | FILE: the rivals' smoothing's binary record (each confirmed step's machines, each drawn frame's race and drawn places) for the offline measure | - | observe | never (the measure's own) |
| `--pace-every-frame` | app/app_main.c start | the pace every frame | - | tune | never |
| `--race-from` | app/app_main.c start | the demo race's window file | app/tools/exact-gate.sh:91, app/tools/exact-gate.tsv:5, app/tools/hold-gate.sh:204 | redirect | never |
| `--rows` | app/app_main.c start | the generator's rows (a tool's run) | tools/README.md:32, handbook/app.md:23 | observe | never |
| `--screen-normal` | app/app_main.c start | the Normal screen (4:3) | - | decide | never |
| `--setup-script` | app/app_main.c start | the disc screen driven by a script | handbook/app.md:71 | input | after: the disc screen driven (Known open: its own loop runs no driver frame) |
| `--shots` | app/app_main.c start | the renderer's pictures by copy number | app/tools/film.sh:20, app/tools/seam-online.sh:79, app/tools/wincheck.py:4 | observe | shot(name) |
| `--show` | app/app_main.c start; app/entry_cpu.c app_start_no_box | the window shown (a player's start) | app/tools/seam-check.sh:298, app/tools/seam-online.sh:78, app/tools/wincheck.sh:23 | player | never (house rule: hidden) |
| `--stream` | app/app_main.c start | the GX stream to a file | handbook/gfx.md:815 | observe | never |
| `--title` | app/app_main.c start | the title view first | app/tools/release.sh:407, driver/tests/tree/test_every_page.py:7, handbook/menu.md:358 | player | the driver's start (test_every_page.py) |
| `--trace` | app/app_main.c start | the core's trace and states to a file | app/tools/exact-gate.sh:77, app/tools/hold-gate.sh:21, app/tools/seam-check.sh:11 | observe | never (exactness proofs) |
| `--user-dir` | app/app_main.c start | the user folder (launch files) | app/tools/hold-gate.sh:205, app/tools/seam-online.sh:96 | redirect | never |
| `--version` | app/app_main.c start; app/app_start.c app_start_begin | the version printed, the end | app/tools/package-linux.sh:13, app/tools/package.sh:14, app/tools/release.sh:263 | player | never |
| `--vk-try` | app/app_main.c start | WORDS: the renderer's try words (AURORA_VK_TRY's) for this start, added to the environment's and to `vk-try.txt` beside settings.json (amd-5: a player's test start that cannot fail silently; the log's top says the words in force, "none" when none) | - | decide | never (a player's test of a driver's fault) |
| `--wav` | app/app_main.c start | the sound to a WAV | - | observe | never |
| `APPDIR` | app/app_install.c app_install_of; app/app_paths.c portable_here | an AppImage's own folder (the runtime sets it): where an AppImage install lives | app/tools/package-linux.sh:29, handbook/app.md:437 | platform | - |
| `APPIMAGE` | app/app_install.c app_install_of; app/app_paths.c appimage_home_env; app/app_paths.c portable_here | the AppImage's path (the runtime sets it): the install's kind and portable home | app/tools/appimage-run.sh:2, app/tools/package-linux.sh:29, handbook/app.md:437 | platform | - |
| `APP_ATTENTION_TEST` | app/app_menu.c attention_test | at given frames the lobby's attention moments (vote, machine stage, notices) with no server: their sounds and Silent notices | - | route | a local server's lobby reaching those moments (tests/migrated/test_lobby_race.py reaches the machine stage) |
| `APP_CAMCHECK_LOG` | app/app_sceneload.c ho_frame | THE HAND-OVER CHECK's camera as drawn, one `camck:` line a true frame, in the log (render1-vk136-out/tools/camck.py reads it) | - | observe | never |
| `APP_CARD_LOG` | app/app_card.c logging; app/app_gameopts.c app_gameopts_frame | the memory card's calls in the log (seam-check `end`: no card call after the results) | app/tools/seam-check.sh:40 | observe | trace's log slice; a card state member would be needed (after: a `state.card` member) |
| `APP_COPIES` | app/app_step.c mtx_start | a measuring build (`-DAPP_MTX_AB`): which copy of the tracked units a step runs (second ...), when `APP_MTX` says nothing | handbook/sim.md | measure | never |
| `APP_CORE_RUNNER_LOG` | app/app_core.cpp DiscRead | each runner thread's first entry into the core, named | - | observe | never (an engine fact, no player view) |
| `APP_CORE_WINDOW` | app/app_core.cpp app_core_start | dumps the core's window (race block, seats, image) to FILE after Init, against a recomp dump | - | observe | never |
| `APP_CORE_WINDOW_RACE` | app/app_core.cpp DumpWindowRace (OnlineBegin, app_core_race_begin) | the same dump at each race from the menu (PREFIX-N.win) | - | observe | never |
| `APP_COURSE_INTRO` | app/app_direct.c app_intro_setting | skip or show the course intro over the setting's choice | - | decide | the driver sets the player's setting (Options), if one exists (unverified) |
| `APP_CURSOR_DPI` | app/app_window.c window_dpi; app/app_window_sdl.c window_dpi | the pointer's DPI for its size, over the window's | - | tune | never |
| `APP_CURSOR_LOG` | app/app_window.c look_apply; app/app_window_sdl.c look_apply | the pointer's look changes in the log | handbook/app.md:758 | observe | tree (none: the pointer is not a node) |
| `APP_DEMO_STRICT` | app/app_step.c app_step_site | the demo's watchdog fails the program (app_fail) when the demo race is not what it should be | - | fault | never (a check that turns a log line into a stop) |
| `APP_DRIVE_LOG` | app/app_step.c app_step_site; app/app_step.c camera_log | the drive's (Practice's) steps and camera in the log | - | observe | state (scene, race) in part |
| `APP_FIELD_CPU` | app/app_main.c field_cpu_end | each field's CPU time written to FILE | - | measure | state.perf in part (frame times, not CPU per field) |
| `APP_FLAT_PARTS` | app/app_flat.c app_flat_on | 0: no flat parts (the picture before them), for comparisons | handbook/gfx.md:683 | decide | never |
| `APP_FRAME_RATE_LOG` | app/app_main.c app_frame | the frame rate in the log | - | observe | state.perf; tree `race/frame_rate` |
| `APP_FRAME_STATS` | app/app_prepgfx.c app_prepgfx_frame | the menu's frame times every 10 s (app_prepgfx.c) | - | measure | state.perf |
| `APP_FRAME_TIMES` | app/app_main.c frame_times_end; app/app_main.c getenv_frame_times_on; app/app_step.c split_on | every frame's time and its split, written at the end; with it (render1-vk41) the game thread's frame split by phase appended to each line (app_main.c split_take: pre / site / mid / frame (its world part to DrawOrdSys's end) / the overlay's FIFO catch-up and its own drawing / post, the host turn's field, sound, cri and driver, the walk's sim tasks by group and the checksum (sim_frame.c), our counted rows, the undo log's guard faults; time stamp counter marks, none a draw) | app/tools/presence-test.sh:16, driver/tests/perf/test_idle_threads.py:5, handbook/app.md:162 | measure | state.perf (mean, max, long frames) |
| `APP_FRESH` | app/app_fresh.c off | off: a race in this process starts from what the last left, not a fresh boot's state (the way before) | - | decide | never |
| `APP_GARAGE_INST` | app/app_races.c app_garage_boot | 0: no Garage instance of its own (the Garage in the demo's) | - | decide | never |
| `APP_GATE_DUMP` | app/app_step.c app_step_site | dumps the arena at each race's gate (step 0) | - | observe | never |
| `APP_GLYPHS_TEST` | app/app_input.c touch_frame | the hint glyphs forced to a pad kind (gamecube ...) without that pad | - | route | pad.plug(type) gives the glyphs by the player's path |
| `APP_GP_LOG` | app/app_grandprix.c gp_racing; app/app_grandprix.c race_log; app/app_grandprix.c save_log | Grand Prix's races, results and saves in the log | - | observe | never (Grand Prix not reachable: hidden Solo pages) |
| `APP_GP_TEST` | app/app_grandprix.c test_words | Grand Prix driven by words (a cup, races) with no menu | handbook/app.md:354 | route | after: the Solo pages reachable (MAIN_SOLO 0 now) |
| `APP_HERO` | app/app_views.c hero_switches | 0: no hero card view (Quick Play's live card off) | handbook/app.md:279 | decide | never |
| `APP_HERO_EVERY` | app/app_views.c hero_switches | the hero card's view drawn every N frames | - | tune | never |
| `APP_HERO_MATCH` | app/app_views.c hero_switches | the hero card's match from FILE, not the server's | handbook/app.md:284 | redirect | a local server's match (test server) |
| `APP_HERO_MODE` | app/app_views.c hero_switches | drawn: the hero view drawn live, not still | - | tune | never |
| `APP_HERO_RELAY` | app/app_views.c hero_switches | the hero card's relay from this address | - | redirect | a local server |
| `APP_HFR_HELD` | app/app_menu.c app_menu_held | 0: no held frames in high refresh (the way before, comparisons) | - | decide | never |
| `APP_HFR_PICTURE_LOG` | app/app_menu.c app_hfr_picture_log | each high-refresh picture's path in the log | handbook/menu.md:510 | observe | never |
| `APP_HFR_VIEW_LOG` | app/app_menu.c app_menu_view_between | the high-refresh views between steps in the log | - | observe | never |
| `APP_IMG_ENABLED` | app/app_direct.c image_slot | writes the image slot's enabled word (the core's race image) | - | decide | never |
| `APP_IMG_UNIFORM` | app/app_direct.c image_slot | writes the image's uniform word (every seat on the human rules) | - | decide | never |
| `APP_INPUTS_WINDOW_DUMP` | app/app_inputs_window.c dump | the Inputs window's pixels to FILE once a second | - | observe | shot (when the window is in the tree: not now) |
| `APP_INPUTS_WINDOW_TEST` | app/app_inputs_window.c app_inputs_window_frame; app/app_menu.c hud_frame | 1: the Inputs window may open in a hidden run (never otherwise) | driver/README.md:85 | decide | never; README "Test-only decisions" row app_inputs_window.c:241 |
| `APP_INPUT_FAKE_ADAPTER` | app/app_input_adapter.c fake_on | a made-up GameCube adapter's pads from a timeline | - | input | pad.plug('gamecube') (an SDL pad, not the adapter: after: a virtual adapter) |
| `APP_INPUT_FAKE_ADAPTER_STATE` | app/app_input_adapter.c fake_state | the made-up adapter's plugged state by field | - | input | pad.plug / pad.unplug |
| `APP_INPUT_OPTIONS_TEST` | app/app_input.c options_test_start | Options' controller page driven from FILE's lines | - | input | find(...).press()/set() on Options > CONTROLLERS |
| `APP_INPUT_POINTER_LOG` | app/app_menu.c app_menu_frame; app/app_menu.c menu_pointer_look | the menu's pointer in the log | - | observe | tree (hover) in part |
| `APP_INPUT_VIRTUAL` | app/app_input.c app_input_poll; app/app_input.c tests_virtual | a virtual test pad fed by a frame-indexed timeline | driver/README.md:23, handbook/app.md:398 | input | game.pad(1) press/hold/stick |
| `APP_INPUT_VIRTUAL2` | app/app_input.c tests_virtual | a second virtual test pad's timeline | - | input | game.pad(2) |
| `APP_INPUT_VIRTUAL2_PLUG` | app/app_input.c tests_virtual | the second pad unplugged and plugged again at fields | - | input | game.pad(2).unplug()/plug() |
| `APP_INPUT_VIRTUAL2_TYPE` | app/app_input.c tests_virtual | the second pad's kind | - | input | game.pad(2).plug(type) |
| `APP_INPUT_VIRTUAL_PLUG` | app/app_input.c tests_virtual | the test pad unplugged and plugged again at fields | - | input | game.pad(1).unplug()/plug() |
| `APP_INPUT_VIRTUAL_TYPE` | app/app_input.c tests_virtual | the test pad's kind (xbox, gamecube ...) | - | input | game.pad(1).plug(type) |
| `APP_INST_STRICT` | app/app_races.c app_inst_refused | 1: a game resource used through the wrong race stops the program | app/tools/seam-check.sh:78, app/tools/seam-online.sh:93, app/tools/start-check.sh:32 | fault | never (a check made fatal) |
| `APP_LANES` | app/app_partial.cpp LanesCount | how many lanes a per-machine rollback's jobs may run on (8 by default, the usable cores at most) | handbook/sim.md | tune | never |
| `APP_LANES_BUDGET_US` | app/app_partial.cpp LanesBudget | the frame's budget for the lanes' work in us, in place of the period less the margin | - | tune | never |
| `APP_LANES_CHECK_EVERY` | app/app_partial.cpp app_partial_task | in the lanes' check mode, every Nth batch is run serially too and compared (1 by default) | - | measure | never |
| `APP_LANES_HOLD` | app/app_partial.cpp LanesFor | a frame that needed lanes keeps them for the next N frames (0 by default) | - | tune | never |
| `APP_LANES_MARGIN_US` | app/app_partial.cpp LanesBudget | the margin taken off the frame's period for the lanes' budget (2500 us by default) | - | tune | never |
| `APP_LANES_MODE` | app/app_partial.cpp LanesMode | the lanes' mode (off by default; on, auto, check): per-machine rollback's jobs on several threads | handbook/sim.md | decide | never |
| `APP_LANES_TOUCH` | app/app_partial.cpp RunLanes | 0: the machines' records' pages are not written once before the lanes run (the way before) | - | decide | never |
| `APP_LANE_AUDIT` | app/app_lanes.cpp AuditOn | every access of main memory and the data window by a lane's job checked against its own machine's (an audit) | handbook/sim.md | observe | never |
| `APP_LAYER_LOG` | app/app_core.cpp Redraw | the redraw layer's work in the log | - | observe | never |
| `APP_LIVE_FADE` | app/app_races.c live_on | 0: no live fade at a course switch (the way before) | - | decide | never |
| `APP_MENU_ART_LOG` | app/app_menu.c app_menu_frame | the menu's art loads in the log | - | observe | never |
| `APP_MENU_HOST_CLOCK` | app/app_menu.c app_menu_frame | 1: a --menu-script run on the host's clock (else 1/60 s a frame) | - | decide | goes with --menu-script |
| `APP_MENU_IMAGES_LOG` | app/app_menu.c app_menu_frame | the menu's image slots in the log | handbook/menu.md:138 | observe | state.mem (images: not said yet) |
| `APP_MENU_RESIZE_TEST` | app/app_menu.c app_menu_frame; app/app_menu.c picture_across | the picture's width swept FROM:TO over FRAMES, as a window resized | - | tune | after: a driver window resize call |
| `APP_MMCSS` | app/app_window.c app_window_open | 0/1: the MMCSS thread class over the default | handbook/app.md:175 | tune | never |
| `APP_MOMENT_DUMP` | app/app_step.c app_step_site | the arena after a frame's steps at given steps | - | observe | never |
| `APP_MOMENT_DUMP_DRAWN` | app/app_step.c app_step_site | the arena before the steps with the frame before drawn | - | observe | never |
| `APP_MTX` | app/app_step.c mtx_start | check: every matrix library call runs both ways (the old code and the fast path) and the differing ones are counted at the end; ab, old: a measuring build's | handbook/sim.md:421 | measure | never |
| `APP_MUSIC_LOG` | app/app_music.c app_music_log_frame; app/app_sound.c app_sound_music_levels; app/app_sound.c music_log_on | each start and stop of the music players in the log | app/tools/seam-online.sh:62, handbook/menu.md:82 | observe | tree `race/now_playing`, `now_playing` in part |
| `APP_MUSIC_TEST_COURSE` | app/app_music.c app_music_open | course N's music choice for this run (a launch file's run reads no settings) | handbook/menu.md:84 | route | Course & Music picker (`course_music/...`) and the settings file |
| `APP_MUSIC_TEST_DEMO` | app/app_music.c test_demo | the demo's music choice at given frames, as the MUSIC tab's choice | handbook/menu.md:83 | route | Course & Music's MUSIC tab by find().press() |
| `APP_NO_IMAGE` | app/app_direct.c app_mode_hook | no race image installed (app_mode_hook) | - | decide | never |
| `APP_NO_SPECTATE` | app/app_step.c app_step_site | no spectator cameras after the player's seat is out | handbook/race-map.md:117 | decide | never |
| `APP_NO_WORKERS` | app/app_os.c app_os_run_workers | no worker threads run (the race must not read their writes) | handbook/app.md:198 | decide | never |
| `APP_OBJECT_LOG` | app/app_objects.c app_objects_slot | the object slots in the log | handbook/gfx.md:463 | observe | never |
| `APP_OBJECT_SLOTS` | app/app_objects.c app_objects_on | 0: no object slots (the picture before them) | handbook/gfx.md:462 | decide | never |
| `APP_OLD_SHADOWS` | app/app_races.c app_races_cut | 1: the outgoing race's shadows drawn again in the fade (the way before) | - | decide | never |
| `APP_ONLINE_NO_RECORD` | app/app_core.cpp NoRecordAsked (OnlineBegin, app_core_race_begin) | no recording of a race even with Record practice on | - | decide | the driver sets Options > REPLAYS' row (the player's own switch) |
| `APP_ORIGINAL_SPAWN` | app/app_original.c spawns_left | the original game's start chain run N times in a hidden run (start-check's round trip) | app/tools/start-check.sh:266 | route | after: the driver follows a program that starts itself again (Known open) |
| `APP_ORIG_CPU` | app/app_original.c app_original_frame | the game's CPU drives seat 0 in every race of the original game | - | input | game.pad() drives (a whole cup by pad: long); after: a CPU-seat rule |
| `APP_ORIG_GP_RACE` | app/app_original.c app_original_frame | the original game's Grand Prix: race 1 taken as the cup's Nth (6: its last), so a ceremony fits one short test run | - | route | never (Classic's cup by play is five races: about 55000 frames) |
| `APP_ORIG_WIN` | app/app_original.c app_original_frame | the original game's races: the others held back to half seat 0's speed (app_solo.c app_solo_hold_back_others), so seat 0 wins and a cup's podium and interview fit one short test run (render1 step 7) | - | route | never (a GP win by play: the walk's CPU on seat 0 came 2nd-13th in six tries) |
| `APP_ORIG_SEED` | app/app_original.c app_original_frame | the original game's save seeded with a difficulty and chapter | - | decide | never |
| `APP_OVERLAY_PARTS` | gfx/gfx_frame.c overlay_call; menu/menu.c op_start | the overlay's parts timed, a table at exit | handbook/gfx.md:767 | measure | state.perf in part |
| `APP_PACE_JITTER_MS` | app/app_window.c app_window_frame | random jitter of N ms put in the pace (a loaded PC) | - | fault | never |
| `APP_PAD_LOG` | app/app_pad.c PADClamp | PADClamp's pads in the log | - | observe | never |
| `APP_PARTIAL_NO_MOVES` | app/app_partial.cpp BeginRun | 1: per-machine rollback without its moves (comparisons) | - | decide | never |
| `APP_PARTIAL_PHASES` | app/app_partial.cpp app_partial_stop | the partial rollback's phase times at the stop | - | measure | never |
| `APP_PARTIAL_PLAIN_AT` | app/app_partial.cpp PlainAt | the job count at which a re-run is plain (0 always, above 30 never) | handbook/sim.md:169 | decide | never |
| `APP_PARTIAL_RECORD` | app/app_partial.cpp Decide | the record always or never, over the measure's decision | handbook/sim.md:169 | decide | never |
| `APP_PARTIAL_RUN_ALSO` | app/app_partial.cpp RunAlso | the named machines run in every run again whatever the choice finds (a test of the put-back guard) | - | decide | never |
| `APP_PAUSE_HIDDEN` | menu/menu_pause.c draw_now | 1: the pause menu draws nothing (a rewound picture against a straight one) | - | decide | never |
| `APP_PAUSE_SCRIPT` | app/app_pause.c script_word | the pause menu's words at the unit's frames (start, back:N, here, save, load, retry, quit, row:N); focus and timeline set by function | handbook/driver.md:264 | input | pad press('start'), find('pause/...').press(), pad.trigger, pad.press('dright'/'dleft'): tests/migrated/test_pause_menu.py |
| `APP_PIP` | app/app_views.c read_switches | 1: the picture-in-picture view on | - | decide | never |
| `APP_PIP_EVERY` | app/app_views.c read_switches | the PiP drawn every N frames | - | tune | never |
| `APP_PIP_MODE` | app/app_views.c read_switches | drawn: the PiP drawn live | - | tune | never |
| `APP_PIP_REPLAY` | app/app_views.c read_switches | the PiP's replay from FILE | - | redirect | never |
| `APP_PRACTICE_OLD_PAUSE` | app/app_core.cpp AsideDone | 1: the core's pause of before (memory put back each paused frame) | - | decide | never |
| `APP_PRELOAD` | app/app_menu.c preload_on | 0: no race prepared before START | app/tools/seam-check.sh:31, handbook/app.md:256 | decide | never |
| `APP_PREPGFX_EXIT` | app/app_prepgfx.c app_prepgfx_decide | 1: the program ends once the start's cover has lifted and the cache's stamp is written (start-check's fill of a cache) | app/tools/start-check.sh:342, handbook/app.md:741 | other | never (a tool's use) |
| `APP_PRIORITY` | app/app_window.c app_window_open | 0/1: the process priority over the default | driver/tests/perf/test_idle_threads.py:22, handbook/app.md:175 | tune | never |
| `APP_RACES_LOG` | app/app_races.c live_frame; app/app_races.c races_frame; app/app_races.c warm_ready; gfx/gfx_dev.c gfx_move_ram; gfx/gfx_dev.c gfx_role_take; gfx/gfx_dev.c lay2_keep_shadow; gfx/gfx_dev.c lay_lists_forget | the races behind the demo (slices, warm-ups, cuts) in the log | handbook/app.md:179 | observe | state.scene (course, loading) in part |
| `APP_RACES_OVER_MS` | app/app_races.c races_frame | the background race's slice budget's over-run threshold | handbook/app.md:179 | tune | never |
| `APP_RACE_AUTOPILOT` | app/app_core.cpp OnlineBegin; app/app_core.cpp app_core_race_begin | the game's AI drives the player's seat in a race from the menu | app/tools/seam-check.sh:38 | input | game.pad() hold/stick (no steering logic in the client: after: a driver "AI seat" call or a rule) |
| `APP_RACE_HANDBACK_AT` | app/app_step.c app_step_site | the race from the menu handed back to the menu at step N | app/tools/presence-test.sh:110, app/tools/seam-check.sh:155 | route | pause > QUIT by find('pause/quit').press() |
| `APP_RACE_LAPS` | app/app_menu.c race_spec_now; app/app_menu.c race_start | the race from the menu's laps over the RACE page's | app/tools/presence-test.sh:110, app/tools/seam-check.sh:187 | route | find('practice/settings/laps').set(N) |
| `APP_RACE_LAUNCH_OUT` | app/app_core.cpp OnlineBegin; app/app_core.cpp app_core_race_begin; app/app_core.cpp app_core_replay_begin | each race from the menu written as a launch file PREFIX-N.json | app/tools/seam-check.sh:10 | observe | never (seam-check's twin; no player view) |
| `APP_RACE_PRIORITY` | app/app_window.c app_window_thread_place | 0: the race thread's place left as it is | - | tune | never |
| `APP_RACE_SEED` | app/app_menu.c race_seed | the race's seeds fixed, not from the clock | app/tools/presence-test.sh:110, app/tools/seam-check.sh:187, driver/README.md:108 | decide | never (determinism; README "Test-only decisions" APP_RACE_SEED in the proofs) |
| `APP_RACE_STATS` | app/app_core.cpp app_core_race_begin | a stat pack on the race from the menu, as a match start carries | - | route | BALANCE page's pack by find().press() (unverified for the menu's race) |
| `APP_RACE_THREAD` | app/app_races.c race_thread_mode | 0/garage/serial: where the races run, over the default | handbook/app.md:175 | decide | never |
| `APP_RAYS` | app/app_core.cpp app_rays_available | 1: ray tracing allowed (off until its rework) | handbook/gfx.md:279 | decide | never |
| `APP_REPLAYS_SCRIPT` | app/app_replays.c script_word | the replay scrubber's keys at the replay's frames (keys:BITS, back, key:VK) | app/tools/seam-check.sh:25, handbook/app.md:294 | input | find('replay/play').click(), game.key(...), pad: tests/tree/test_replays_bar.py |
| `APP_REPLAY_BUFFER_STEPS` | app/app_core.cpp app_core_replay_begin | the scrubber's steps checked ahead (1..64) | handbook/app.md:497 | tune | never |
| `APP_REPLAY_END_QUITS` | app/app_core.cpp app_core_replay_begin | the replay's end hands back and the core stops (the check's playback) | app/tools/seam-check.sh:24, handbook/app.md:497 | route | wait on state scene.kind and the page after (the driver waits; the check's "0 differed" line stays the log's) |
| `APP_REPLAY_FRONT` | app/app_worker.cpp OfferFront | off: no replay front worker | handbook/app.md:487 | decide | never |
| `APP_REPLAY_FRONT_FAIL_AT` | app/app_worker.cpp app_worker_hook | the replay front gives up at its N-th hook | - | fault | never |
| `APP_REPLAY_OPEN` | app/app_replays.c app_replays_at_go | playing: a replay opens playing, not paused at its GO | handbook/app.md:295 | decide | find('replay/play').click() |
| `APP_REPLAY_SCRIPT` | app/app_core.cpp app_core_replay_begin | the scrubber's replayScript (the core's check) | handbook/app.md:497 | input | game.key / pad on the replay bar |
| `APP_RERUN_AUDIT` | app/app_audit.c audit_on | the re-run audit: every page a re-run touches, to FILE | app/tools/stepaudit.py:4 | observe | never |
| `APP_RERUN_AUDIT_EVERY` | app/app_audit.c audit_on | the audit on every access (slow) | app/tools/stepaudit.py:5, handbook/sim.md:204 | observe | never |
| `APP_RERUN_AUDIT_MOST` | app/app_audit.c audit_on | only the first N re-run steps audited | - | tune | never |
| `APP_RERUN_AUDIT_OPEN` | app/app_audit.c audit_on | host ranges left open in the audit | - | tune | never |
| `APP_RERUN_AUDIT_SKIP` | app/app_audit.c audit_on | the first N audited steps skipped | app/tools/stepaudit.py:111 | tune | never |
| `APP_RERUN_AUDIT_WORKER` | app/app_audit.c audit_on | only the worker's own loop audited | app/tools/stepaudit.py:4, handbook/app.md:492 | tune | never |
| `APP_SAMPLE` | app/app_main.c samples_start | the game thread sampled every 0.5 ms to FILE (Linux: its own timer's signal; Windows: a thread that suspends it): pc, frame, race clock, step and place, up to 30 return addresses read from its stack (a call just before each), the modules; resolved off the machine (render1-vk62) | - | measure | never |
| `APP_SAMPLE_FRAMES` | app/app_main.c app_frame | APP_SAMPLE's samples written at frame N (not at exit) | - | measure | never |
| `APP_SCENE_LOAD_COUNT_LOG` | app/app_sceneload.c source | the scene load's counts in the log | - | observe | never |
| `APP_SCENE_LOAD_DEMO_AT` | app/app_sceneload.c app_sceneload_start | the scene load's demo step | - | tune | never |
| `APP_SCENE_LOAD_EXTENT_TEST` | app/app_sceneload.c app_sceneload_start | an extent standing in for Aurora's measure | - | tune | never |
| `APP_SCENE_LOAD_GLOW` | app/app_sceneload.c app_sceneload_start | 0: the world's glows left as before | - | decide | never |
| `APP_SCENE_LOAD_HOLD` | app/app_sceneload.c app_sceneload_start | holds of the scene load's phases | - | tune | never |
| `APP_SCENE_LOAD_LOG` | app/app_sceneload.c app_sceneload_start | the scene load in the log | - | observe | state.scene.loading |
| `APP_SCENE_LOAD_MOTION_LOG` | app/app_sceneload.c app_sceneload_start | the scene load's motion in the log | - | observe | never |
| `APP_SCENE_LOAD_NUMBERS` | app/app_sceneload.c numbers_read | the scene load's numbers from a text | - | tune | never |
| `APP_SCENE_LOAD_OUT` | app/app_sceneload.c out_way | sweep/dim: another way out of the scene load | - | decide | never |
| `APP_SCENE_LOAD_STREAM_TEST` | gfx/gfx_frame.c gfx_scene_load_on | 1: the scene load's stream path without Aurora's feature | - | decide | never |
| `APP_SEAMLESS` | app/app_races.c app_races_on | 0: no seamless races behind the demo | handbook/app.md:228 | decide | never |
| `APP_SEAT_DEBUG` | app/app_step.c app_step_site | seat 0's machine every 120 steps in the log | - | observe | state.race (online and replays only now) |
| `APP_SETTLE_LOG` | app/app_races.c app_races_bg_settled | a demo race behind the menu: its machine's settle, step by step, in the log (render1-vk145) | - | observe | never |
| `APP_SHADOWS_PER_FRAME` | app/app_races.c shown_shadows_again | shadows drawn again per frame | - | tune | never |
| `APP_SHOW_FRAME_RATE` | app/app_menu.c hud_frame | the frame rate shown, over the setting | - | route | Options > DISPLAY `show_frame_rate`.set('On') (tests/tree/test_practice.py) |
| `APP_SHOW_INPUTS` | app/app_menu.c hud_frame | the inputs shown, over the setting | - | route | Options' inputs row by set() |
| `APP_SHOW_LOG` | app/app_step.c app_step_site | each frame's moment and copy in the log | - | observe | never |
| `APP_SOUND_DEVICE_WAV` | app/app_sound.c capture_open; app/app_sound.c capture_wanted | the sound device's output captured to a WAV | - | observe | never (no sound in the driver) |
| `APP_SOUND_LOG` | app/app_sound.c sound_log | the sound in the log (a line a second: the device's period, late pulls, the renderer's last hand-off) | - | observe | never |
| `APP_SOUND_OPEN_MUTED` | app/app_sound.c open_muted | 1: the device opened muted | handbook/app.md:770 | decide | never |
| `APP_START_GATE` | app/entry_cpu.c latch | 0: the game not held under the preparing screen at the start (app_main.c start_gate, as before) | handbook/gfx.md:1210 | decide | never |
| `APP_STEP_TIME` | app/app_step.c step_once | each step's time, a report at exit | - | measure | state.perf in part |
| `APP_TA_AI_DRIVES` | app/app_grandprix.c test_words; app/app_timeattack.c ta_racing | Time Attack's (and GP's) seat driven by the AI | handbook/app.md:350 | input | game.pad() (after: Solo pages reachable and an AI seat) |
| `APP_TA_LOG` | app/app_timeattack.c ta_racing | Time Attack in the log | - | observe | never |
| `APP_TEST_2D` | gfx/gfx_fzr_hud.c gfx_fzr_hud_start | 1: the 2D draws counted by tag and said in the log (the native renderer's HUD part) | - | observe | never |
| `APP_TEST_2D_EVERY` | gfx/gfx_fzr_hud.c gfx_fzr_hud_start | `APP_TEST_2D`'s count said every N shown copies (120 by default) | - | observe | never |
| `APP_TEST_ADAPTER_SCAN` | app/entry_cpu.c latch | vvvv:pppp (hex, hidden runs only; 057e:0337 refused): the GameCube adapter's presence scan runs in a hidden run against that VID:PID, enumeration only, never an open (app_input_adapter.c test_scan) | - | test | stays (no driver call scans USB) |
| `APP_TEST_CLOCK_FIELDS` | app/app_os.c app_time_advance | the OS clock advanced in whole fields (two runs read the same clock) | - | decide | never (determinism) |
| `APP_TEST_CRASH` | app/app_crash.c app_crash_begin | a crash on purpose (end, gone ...) | driver/README.md:67, driver/selftest/real/test_crash.py:1, handbook/app.md:108 | fault | never; README "Test-only decisions" |
| `APP_TEST_DROP` | app/app_window.c test_drop | a file dropped on the window at a frame | - | input | after: a driver drop call |
| `APP_TEST_FLAT_AHEAD` | app/app_flat.c flat_hook | the flat parts checked ahead (a check) | handbook/gfx.md:679 | observe | never |
| `APP_TEST_FLAT_LOG` | app/app_flat.c flat_hook | the flat parts in the log | handbook/gfx.md:683 | observe | never |
| `APP_TEST_FRAME_HOLD` | app/app_window.c app_window_frame | frames A-B held MS each (a slow frame on purpose) | app/tools/film.sh:5 | fault | never |
| `APP_TEST_HANG` | app/app_hang.c app_hang_frame | a hang on purpose | driver/README.md:67, driver/selftest/real/test_hang.py:1, handbook/app.md:135 | fault | never; README "Test-only decisions" |
| `APP_TEST_NO_ARMV8` | app/entry_cpu.c check | (arm64 builds) the start behaves as on a processor without ARMv8 FP/ASIMD: the log line, rc 75 | handbook/app.md:159 | fault | never |
| `APP_TEST_NO_AVX2` | app/entry_cpu.c app_cpu_entry; app/entry_cpu.c check | the start behaves as on a CPU without AVX2 | handbook/app.md:139 | fault | never |
| `APP_TEST_ONLINE_CHIP` | app/app_menu.c app_menu_frame; app/app_pause.c app_pause_frame | an offline race taken as online here (the online chip, no pause) | - | decide | after: the online chip read from an online race on a local server (smoke/test_online.py reaches one) |
| `APP_TEST_PASS_LATE_MS` | app/app_races.c test_pass_late | the hand-over to a new race's thread made late by N ms | handbook/gfx.md:801 | fault | never |
| `APP_TEST_RACES_WHOLE` | app/app_races.c garage_job_slice; app/app_races.c races_frame | a background race's or the Garage's loads run whole in one frame (exact runs) | app/tools/wincheck.sh:30, driver/README.md:66, driver/tests/real/test_pictures_frames.py:12 | decide | never; README "Test-only decisions" (determinism) |
| `APP_TEST_SCREEN_HZ` | app/entry_cpu.c latch | the screen the window is on said to run at N Hz (app_window*.c app_window_screen_hz: high refresh and VRR follow it): a test of the rate on a screen this PC has not | driver/tests/tree/test_tv_race.py | test | stays (a test's screen) |
| `APP_TEST_VIEW` | app/entry_cpu.c latch | (world-s3) one more view of the held course in every frame of the shown race: `x,y,w[,deg]`, a rectangle at x, y (shares of the picture from its top left) w wide and as tall a share (the picture's shape and lens), drawn after the sorted pass with its own culling, level of detail (as for its height) and region mask (the renderer's, from the main view's region inputs); its camera the game's turned deg degrees about the up axis through the followed machine (gfx/gfx_fzr_world.c test_view) | - | measure | never (the cost of a second view by its pixels; the list of views' looks) |
| `APP_TEST_TAGS` | app/entry_cpu.c latch | the name tags (app/app_tags.h): `0` none, `names` a CPU's seat counts as a player's with a made-up name under every rule of a players' race (the tags in motion in an offline race), `all` a tag over every seat but the followed one, CPUs too (made-up names), any distance, no limit and no overlap rule (the cost of thirty tags against none, at the owner's settings); `probe` as all, each drawn as the walls' probes (squares tested at the anchor's depth, under the machine at a name's and a mode tag's depth), `cover` one square over the whole picture where the tags are drawn (what the HUD draws after them) | - | measure | never (a cost's A/B, the tags' tests) |
| `APP_TEST_SCREENSHOT_AT` | app/app_window.c screenshot_frame | a screenshot at frame N (a comma list: each in turn) | handbook/app.md:445 | observe | shot(name) |
| `APP_TEST_START_AS_PLAYER` | app/entry_cpu.c latch | a hidden start decides as a player's shown one | app/tools/start-report-gate.sh:3, driver/README.md:67, driver/tests/real/test_gate_as_player.py:2 | decide | never; README "Test-only decisions" (the as-player tests) |
| `APP_TEST_START_LOG` | app/entry_cpu.c latch | the start's latch in the log | handbook/app.md:47 | observe | report() |
| `APP_TEST_TAKEOVER_HOLD_MS` | app/app_setup.c app_setup_take_files | the files' takeover held N ms (a second program at the same time) | handbook/app.md:64 | fault | never |
| `APP_TEST_WINDOW_CLOSE` | app/app_window.c test_close_ask | the window's close asked at frame N | handbook/app.md:182 | input | game.close() / key; after: a driver close call (the protocol has `close` events: unverified) |
| `APP_TEST_WINDOW_MODAL` | app/app_window.c test_modal_ask | a modal loop on the window at a frame | handbook/app.md:182 | input | never |
| `APP_TEST_WINDOW_TOGGLE` | app/app_window.c test_toggle; app/app_window_sdl.c test_toggle | the window mode toggled at frames | handbook/app.md:412 | input | Options > DISPLAY window mode by set(); after: a driver Alt+Enter key (unverified) |
| `APP_TITLE_DUMP` | app/app_direct.c app_mode_hook | the arena at each title request | - | observe | never |
| `APP_TRACE_RACES` | app/app_step.c trace_files | one trace file per race | - | observe | never |
| `APP_VEIL` | app/app_menu.c app_menu_veil_start | 0: no veil at the start | handbook/gfx.md:265 | decide | never |
| `APP_VEIL_MAKING_CAP` | app/entry_cpu.c latch | seconds: the veil's cap while pipelines are made (app_menu.c veil_frame; 600 by default) | handbook/gfx.md:1168 | tune | never |
| `APP_VIEWS_LOG` | app/app_views.c app_views_frame; app/app_views.c hero_frame | the views in the log | - | observe | never |
| `APP_VIEW_THREAD` | app/app_races.c view_thread_mode | 0/serial: where views run | handbook/app.md:310 | decide | never |
| `APP_VIEW_THREAD_PRIORITY` | app/app_races.c runner_start | below: the views' thread below the game's | - | tune | never |
| `APP_WATCH` | app/app_hang.c app_hang_linux_start; app/app_watch.c app_watch_start | 0: no hang watch thread (Linux) | - | decide | never |
| `APP_WATCH_MS` | app/app_watch.c app_watch_start | the hang watch's report interval | - | tune | never |
| `APP_WINDOW_DISPLAY` | app/app_window.c app_window_open | the window on display N over the setting | driver/tests/perf/test_idle_threads.py:22 | route | Options > DISPLAY's display row by set() (unverified hidden) |
| `APP_WINDOW_LOG` | app/app_window_sdl.c window_log | the window's events in the log | handbook/app.md:758 | observe | never |
| `APP_WINDOW_MODE` | app/app_window.c app_window_open; app/app_window_sdl.c app_window_open | 0 Borderless, 1 Windowed, over the setting | handbook/app.md:412 | route | Options > DISPLAY window mode by set() |
| `APP_WINDOW_THREAD` | app/app_window.c app_window_open | 0: the window on the game's thread (the way before) | handbook/app.md:182 | decide | never |
| `AURORA_ANISO` | app/app_core.cpp app_settings_picture | Aurora's anisotropy, over the setting | - | tune | Options > GRAPHICS by set() |
| `AURORA_ANISO_ALL` | app/app_core.cpp app_settings_picture | anisotropy on every texture | - | tune | never |
| `AURORA_ANISO_GX` | app/app_core.cpp app_settings_open; app/app_core.cpp app_settings_picture | anisotropy on the GX path | - | tune | never |
| `AURORA_COLOURBLIND` | app/app_core.cpp app_settings_picture | Aurora's colour-blind filter, over the setting | - | tune | Options' colour-blind row by set() |
| `AURORA_CRT` | app/app_core.cpp app_settings_open | the CRT beam simulation, over the setting | handbook/gfx.md:541 | tune | Options > DISPLAY by set() |
| `AURORA_DRAWS_BLOCKING` | gfx/gfx_aurora.c gfx_aurora_wait_drawn; gfx/gfx_frame.c gfx_draws_blocking | draws wait for their pipelines (repeatable pictures) | app/tools/wincheck.sh:28, driver/README.md:66, driver/tests/real/test_pictures_frames.py:11 | decide | never; README "Test-only decisions" (determinism) |
| `AURORA_FZR_DISC` | app/app_main.c start | 0: the renderer's disc walk (lib/fzr/disc_walk.cpp) is told no disc (the walk off: the measuring runs' "no walk"); unset or anything else: the walk reads this start's disc through the host's disc layer, the mods' files laid over (gpu-1 piece 6) | - | measure | never |
| `AURORA_HDR` | app/app_core.cpp app_settings_open | HDR, over the setting | handbook/gfx.md:286 | tune | Options > GRAPHICS HDR by set() |
| `AURORA_HIDDEN_WINDOW` | app/app_main.c start; app/app_presence.c decide; app/app_update.c decide; app/entry_cpu.c latch | Aurora's window hidden (the start's hidden latch with RECOMP_NO_SHOW) | app/tools/exact-gate.sh:74, app/tools/seam-check.sh:78, app/tools/seam-online.sh:93 | redirect | never (house rule); README "Test-only decisions" (hidden) |
| `AURORA_MBLUR` | gfx/gfx_aurora.c look_switches; gfx/gfx_frame.c gfx_motion_target, gfx_motion_blur_forced | 0: no motion blur pipeline; 1: Motion Blur ON whatever the settings say (tests and references; the default is off) | handbook/gfx.md:310 | tune | Options' Motion Blur by set() (the pipeline: never) |
| `AURORA_MBLUR_TARGET` | gfx/gfx_aurora.c look_switches | the motion target | - | tune | never |
| `AURORA_MSAA` | app/app_core.cpp app_settings_picture | MSAA samples, over the setting | - | tune | Options > GRAPHICS by set() |
| `AURORA_PRESENT_FIFO` | app/app_core.cpp app_settings_open; app/app_core.cpp app_settings_picture | FIFO present, over Vertical sync | - | tune | Options' vertical sync by set() |
| `AURORA_REDRAW` | gfx/gfx_aurora.c gfx_aurora_start | 1: Aurora's redraw layer on | handbook/gfx.md:268 | decide | never |
| `AURORA_REDRAW_IDLE` | app/app_core.cpp app_settings_open | the redraw while idle | - | tune | never |
| `AURORA_RT` | app/app_core.cpp app_rays_available; gfx/gfx_aurora.c gfx_aurora_start | ray tracing asked (dropped: off until its rework) | handbook/gfx.md:282 | decide | never |
| `AURORA_RT_SHOWN` | app/app_core.cpp app_settings_open; gfx/gfx_aurora.c gfx_aurora_start | the ray-traced look shown | handbook/gfx.md:281 | tune | never |
| `AURORA_RUNAHEAD_AFTER` | app/app_core.cpp StartRunAhead | 0: a step ahead (the recomp's: left at 1) | handbook/app.md:169 | tune | never |
| `AURORA_TEST_LOCKSTEP` | app/app_driver.c app_driver_start; app/app_main.c app_frames_on_clock; gfx/gfx_aurora.c gfx_aurora_wait_drawn | the game waits for Aurora each frame: the driver's held clock | app/tools/wincheck.sh:18, driver/README.md:65, driver/piconet_driver/game.py:644 | decide | never; README "Test-only decisions" (held clock) |
| `AURORA_VK_TRY` | app/entry_cpu.c latch | Aurora's own switch (the renderer reads it: lib/vk/pipelines.cpp try_words): latched at the start only to say the words in force at the log's top and to add `--vk-try` / `vk-try.txt` to them (amd-5) | - | decide | never (a player's test of a driver's fault) |
| `AURORA_VRR` | app/app_core.cpp app_settings_open | VRR, over the setting | handbook/app.md:409, handbook/gfx.md:499 | tune | Options > DISPLAY `vrr` by set() |
| `CREATE_TEST_MOD` | app/app_create.c app_create_frame | a mod added from PATH as CREATE > MODS's add does | handbook/app.md:718 | input | find('mods/.../add_file').press() and the file dialog: after: a driver file-choice call |
| `CREATE_TEST_PACK` | app/app_create.c app_create_frame | a stat pack added from PATH | handbook/app.md:718 | input | after: a driver file-choice call |
| `DEMO_RACE_SOUNDS` | menu/menu.c race_sounds_frame | the demo race driven from A s to B s of the menu's time (its race sounds while the player drives it) | - | input | game.pad() on the main page's drive (unverified) |
| `DISC_ISO_MAP` | app/app_disc.c map_wanted | the disc image mapped whole, not read by place (a measuring switch) | - | measure | never |
| `DISC_KEEP` | app/app_disc.c kept_of | 0: the disc's read pieces not kept | - | decide | never |
| `DISPLAY` | app/app_window_sdl.c app_window_open; app/entry_cpu.c app_start_no_box; app/entry_cpu.c app_start_wsl_desktop | X11's display (Linux; WSL's desktop check) | handbook/app.md:403, handbook/gfx.md:492, handbook/menu.md:276 | platform | - |
| `EMBLEM_PROJECT_NOWAIT` | menu/menu_emblem.c menu_emblems_depth_wait | the emblem projection does not block draws | handbook/menu.md:246 | decide | never |
| `EMBLEM_TEST_BROWSE` | app/app_import.c browse | the emblem import's file browser answered with PATH | - | input | after: a driver file-choice call |
| `EMBLEM_TEST_CLIPBOARD` | app/app_import.c clipboard | the clipboard's picture from FILE | - | input | after: a driver clipboard call |
| `EMBLEM_TEST_GCI` | menu/menu_emblem.c test_seats | seats given an emblem from a GCI file (seam-check, seam-online) | app/tools/seam-check.sh:21, app/tools/seam-online.sh:69 | route | the GARAGE's EMBLEM import by find().press() (test_garage.py) for the player's own seat; other seats: a server's players |
| `EMBLEM_TEST_OWN` | menu/menu_emblem.c test_seats | the player's own emblem slot | - | route | GARAGE EMBLEM by find().press() |
| `EMBLEM_TEST_SEATS` | menu/menu_emblem.c test_seats | which seats get the test emblem | app/tools/seam-check.sh:223, app/tools/seam-online.sh:69 | route | never (other players' emblems come from the server) |
| `EMBLEM_TEST_SLOTS` | menu/menu_emblem.c test_seats | how many slots the test emblem uses | - | route | GARAGE EMBLEM PLACE by press() |
| `EMBLEM_TRACE` | menu/menu_emblem.c menu_emblems_task; menu/menu_garage_emblem.c trace | the emblems' work in the log | handbook/menu.md:261 | observe | tree (garage/emblem ...) in part |
| `ESTORE_FILE` | menu/menu_emblem_store.c estore_path | the emblem store's file | - | redirect | never (the sandbox) |
| `FZGX_AXLOG` | app/app_sound.c DSPInit | the AX sound commands to FILE | - | observe | never |
| `FZGX_PAD` | app/app_input.c tests_start | port 1's game pad from a frame timeline (or neutral) | app/tools/seam-check.sh:39, app/tools/start-check.sh:263, handbook/app.md:419 | input | game.pad(1) |
| `FZGX_PAD2` | app/app_input.c tests_start | port 2's pad from a timeline | - | input | game.pad(2) |
| `FZGX_PAD3` | app/app_input.c tests_start | port 3's pad from a timeline | - | input | game.pad(3) |
| `FZGX_PAD4` | app/app_input.c tests_start | port 4's pad from a timeline | - | input | game.pad(4) |
| `FZGX_TEST_NO_ROLLING_LINES` | app/entry_cpu.c latch | 1: the game acts as one without the rolling start on the racing lines (its hello says nothing, its practice and replays roll from the grid spots): the mixed-version tests, the exact gate's old start | handbook/sim.md:494 | decide | never; a test-only decision |
| `FZGX_TEST_ROLL_NO_RUNUP` | app/entry_cpu.c latch | 1: the rolling start on the racing lines placed at the grid spots with no run-up (the race word 2, core mode.cpp RollLines): a survey's comparison only | - | decide | never; a test-only decision |
| `GAMESCOPE_WAYLAND_DISPLAY` | app/app_setup.c in_gamescope | Gamescope's display (Steam Deck's game mode) | - | platform | - |
| `GARAGE_BAND_X` | menu/menu_garage.c garage_backdrop_host | the Garage backdrop's band scrolled N times as far (seen by a check) | - | tune | never |
| `GARAGE_BUILDS` | menu/menu_emblem_store.c estore_path; menu/menu_garage.c builds_path_made | the Garage's builds file (and the emblem store beside it) | app/tools/film.sh:21 | redirect | never (the sandbox) |
| `GARAGE_GRID_AHEAD` | menu/menu_garage.c garage_grid_prepare | 0: the grid's pictures only at CHOOSE's ask | - | decide | never |
| `GARAGE_GRID_FILL` | menu/menu_mpick.c mpick_draw | every grid's fill | handbook/menu.md:509 | tune | never |
| `GARAGE_GRID_FIT_LOG` | menu/menu_garage.c grid_fit; menu/menu_garage.c grid_points_keep | the grid's fit in the log | handbook/menu.md:206 | observe | tree (garage/machines/grid rects) |
| `GARAGE_GRID_KEEP` | menu/menu_mpick.c mpick_draw | 0: every grid cell live (the way before) | handbook/menu.md:509 | decide | never |
| `GARAGE_GRID_KEEP_LOG` | menu/menu_mpick.c mpick_draw | the grid's kept cells in the log | - | observe | never |
| `GARAGE_GRID_TURN_X` | menu/menu_garage.c garage_grid_host | the grid's pictures turned N times as far | - | tune | never |
| `GARAGE_HALO_LOG` | menu/menu_garage.c halo_log | the stand's halo in the log | handbook/menu.md:220 | observe | never |
| `GARAGE_HALO_OLD` | menu/menu_garage.c stand_emblems_draw | 1: the projection not put back (the way before) | handbook/menu.md:221 | decide | never |
| `GARAGE_OUTLINE` | menu/menu_gx.c outline_params | the outline's three parameters | - | tune | never |
| `GARAGE_OUTLINE_LOG` | menu/menu_gx.c lay_back_log | the outline in the log | handbook/menu.md:211 | observe | never |
| `GARAGE_PICK_LOG` | menu/menu_garage.c pick_end | the Garage's picks in the log | - | observe | tree |
| `GARAGE_SWAP` | menu/menu_garage.c garage_swap | 0: no live swap of the followed seat's machine | - | decide | never |
| `GARAGE_SWAP_CHECK` | menu/menu_garage.c swap_now | main memory compared before and after the swap's creations | - | observe | never |
| `GARAGE_SWAP_MASK` | menu/menu_garage.c transplant | each byte the swap writes to FILE | - | observe | never |
| `GARAGE_SWAP_SAME` | menu/menu_garage.c race_build_of | 1: a build the seat races already swapped again | - | decide | never |
| `GARAGE_TEST` | menu/menu.c room_amount | the Garage's room at this much on any page | handbook/menu.md:509 | route | find('main/garage').press() |
| `GARAGE_TEST_BUILD` | menu/menu_garage.c test_build | the edited build at the Garage's opening (custom/stock/saved N) | - | route | GARAGE by find(machine_N / part_N).press() (test_garage.py) |
| `GARAGE_TEST_LIST` | menu/menu_garage.c test_build | the saved builds' labels in the log | - | observe | tree garage/machines/shelves/custom and the builds file |
| `GARAGE_TEST_STATS` | menu/menu_garage.c garage_begin | every stock machine's and part's stats in the log | - | observe | tree (garage/build, parts/grid) in part |
| `GARAGE_VIEW_LOG` | menu/menu_garage.c garage_parts_measure; menu/menu_garage_ui.c view_update | the Garage's views in the log | handbook/menu.md:199 | observe | never |
| `GFX_AURORA_LOG` | gfx/gfx_aurora.c gfx_aurora_start | Aurora's line a frame (waits, stages) to FILE | handbook/gfx.md:770 | measure | state.perf in part |
| `GFX_AURORA_STATS` | gfx/gfx_aurora.c gfx_aurora_frame; gfx/gfx_aurora.c gfx_aurora_stop | Aurora's frames in and drawn every 100 frames (start-check's 95% rule) | app/tools/seam-check.sh:298, app/tools/seam-online.sh:78, app/tools/start-check.sh:140 | measure | state.perf in part (drawn frames: after: an Aurora member in state) |
| `GFX_AURORA_WAIT_DRAWN` | gfx/gfx_aurora.c gfx_aurora_frame; gfx/gfx_aurora.c gfx_aurora_wait_drawn | the game waits until Aurora decoded the frame (exact runs) | app/tools/wincheck.sh:41, driver/README.md:66, driver/tests/real/test_pictures_frames.py:11 | decide | never; README "Test-only decisions" (determinism) |
| `GFX_DEV_DEBUG` | gfx/gfx_dev.c debug_level | the GX device's debug level | handbook/gfx.md:65 | observe | never |
| `GFX_DRAW_TIMES` | gfx/gfx_frame.c gfx_draw_frame | each draw's times | handbook/gfx.md:768 | measure | state.perf in part |
| `GFX_LAYERS` | gfx/gfx_dev.c gfx_layer_on | 0: no layers | handbook/gfx.md:219 | decide | never |
| `GFX_LAYERS_NO_AURORA` | gfx/gfx_dev.c layers_without_aurora | 1: layers without Aurora | - | decide | never |
| `GFX_LAYER_DEBUG` | app/app_races.c fade_layers; gfx/gfx_dev.c gfx_dev_open; gfx/gfx_dev.c lay_emit | the layers' work in the log | handbook/gfx.md:766 | observe | never |
| `GFX_NEXT_TEXTURES` | gfx/gfx_dev.c gfx_next_textures_on | 0: no next-texture path | handbook/gfx.md:223 | decide | never |
| `GFX_PACE_LOG` | gfx/gfx_aurora.c pace_log | the pace in the log | handbook/gfx.md:770 | observe | state.perf |
| `GFX_ROW_TSC` | gfx/gfx_fzr_imm.c gfx_fzr_imm_start | 1: lane B's rows' own time counted (sim_rules_geom.c sim_b5_cyc, the counter's own pair taken off; decision 35's measure); (render1-vk63) and the packets' own clock pairs (gfx.h gfx_pk_timed: splice, model, mesh, IMM; off, no clock is read there and the end's lines say "not timed") | - | measure | never |
| `GFX_TEST_CLEAR` | gfx/gfx.c display_state | the EFB cleared with this RGBA (the picture's way back) | - | tune | never |
| `GFX_TEX_WATCH` | gfx/gfx_dev.c tw_watch_arm | texture writes watched (ranges) | handbook/gfx.md:765 | observe | never |
| `GFX_TEX_WRITES` | gfx/gfx_dev.c gpu_read_body | 0/2: the texture-writes path | handbook/gfx.md:197 | decide | never |
| `GFX_WT_LOG` | gfx/gfx_dev.c wt_log | the texture writes in the log | handbook/gfx.md:766 | observe | never |
| `HOME` | app/app_install.c app_classes_xdg; app/app_paths.c app_paths_init; app/app_setup.c dolphin_ini; app/app_setup.c dolphin_users | the user's home (Linux folders; Dolphin's ini) | app/tools/appimage-run.sh:5, app/tools/build-aurora-linux.sh:22, app/tools/film.sh:19 | platform | - |
| `MENU_COPY_LOG` | menu/menu_gx.c copy_log_on | the menu's picture copies (sizes, who drew them) and the backing's masks in the log, every 60 pictures | - | observe | never |
| `MENU_CREATE_TEST` | menu/menu_create.c test_hooks | CREATE's MODS and BALANCE with a made-up list (eight named mods, packs) | handbook/menu.md:333 | route | a sandbox with real mods and packs, walked by find().press() (tests/tree: Mods, Balance) |
| `MENU_DEBUG` | menu/menu.c menu_debug_env; menu/menu_gx.c menu_gx_fade_keep | the menu's debug drawing and lines | - | observe | tree |
| `MENU_FLIGHT_LOG` | menu/menu.c camera_make | the menu camera's flights in the log | - | observe | never |
| `MENU_GAME_CAMERA_OFF` | menu/menu.c menu_step_camera | the drawn view alone (no game camera, as before 2026-11-15) | - | decide | never |
| `MENU_GCAM_LOG` | menu/menu.c menu_game_camera_restore | the game camera restores in the log | - | observe | never |
| `MENU_GROUPS_LOG` | menu/menu.c menu_view_groups | the menu's groups in the log | - | observe | tree |
| `MENU_GX_FONTS` | menu/menu_gx_test.c menu_gx_test_draw | the fonts' folder for the menu_gx test page | - | redirect | never |
| `MENU_GX_IMAGES` | menu/menu_gx.c pool | the image pool's size | handbook/menu.md:138 | tune | never |
| `MENU_GX_TEST` | menu/menu_gx_test.c menu_gx_test_draw | a page of every menu_gx primitive (no player reaches it) | handbook/menu.md:508 | route | never (not a player's page) |
| `MENU_HALO` | menu/menu.c overlay_frame | the backing's strength | - | tune | never |
| `MENU_INPUTS_OVER_MENU` | menu/menu_options.c opt_hud_draw | the inputs drawn over the menu too (a shot) | - | decide | never |
| `MENU_MEM_LOG` | menu/menu_pres.c mem_log | the menu's memory in the log | handbook/menu.md:179 | observe | state.mem in part |
| `MENU_PRESETS_TEST` | menu/menu_presets.c mps_test_source | the PRESET row and sheet with a made-up list | handbook/menu.md:508 | route | the presets sheet by find('practice/presets/...') (test_pickers_practice.py) |
| `MENU_REPEAT_LOG` | menu/menu.c menu_update | the held buttons' repeat in the log | - | observe | never |
| `MENU_REPLAYS_FOCUS` | menu/menu_replays.c refresh | REPLAYS' row of this file chosen | - | route | find(id='replays/list/NAME') and the D-pad (test_replays.py) |
| `MENU_REPLAYS_TIME` | menu/menu_replays.c mr_draw | REPLAYS' draw time | - | measure | state.perf in part |
| `MENU_SOCIAL_TEST` | menu/menu_social_test.c ms_test_install | a made-up lobby (PILOT-1..6) with emblems from DIR, no server | handbook/menu.md:509 | redirect | a local test server (test_lobby.py) |
| `MENU_SOCIAL_TEST_CHOICE` | menu/menu_social_test.c ms_test_install | the made-up lobby at its choice | - | route | a local server's lobby at its choice |
| `MENU_SOCIAL_TEST_DRIP` | menu/menu_social_test.c ms_test_install | made-up chat lines from line N | - | tune | chat by type() and a server (test_lobby.py) |
| `MENU_SOCIAL_TEST_DRIP_EVERY` | menu/menu_social_test.c ms_test_install | a line every N | - | tune | same |
| `MENU_SOCIAL_TEST_DRIP_LOOP` | menu/menu_social_test.c ms_test_install | the lines looped | - | tune | same |
| `MENU_SOCIAL_TEST_NOLOBBY` | menu/menu_social_test.c ms_test_install | the made-up social panel with no lobby | - | route | never |
| `MENU_TEST_FILL` | menu/menu_gx.c menu_gx_begin | a solid colour behind the menu (legibility) | - | tune | never |
| `MENU_TEST_HOST_GUARD` | menu/menu_pres.c host_guard | 1: the presentation memory's host guard (a check) | - | fault | never |
| `MENU_TEXT_TEST` | menu/menu_ui_test.c start | a page with fields, the keyboard and a long chat (no player reaches it) | handbook/menu.md:508 | route | Options > Online's fields and chat by type() (test_options.py, test_lobby.py) |
| `MENU_TEXT_TEST_LINES` | menu/menu_ui_test.c start | the test page's chat lines | - | tune | test_lobby.py's long chat |
| `MENU_TRACKMAP_TIME` | menu/menu_trackmap.c trackmap_draw | the track map's draw time | - | measure | never |
| `MENU_TUNE` | menu/menu_tune.c menu_tune_start | the menu's tune file (live values) | - | redirect | never |
| `MENU_TUNE_PANEL` | menu/menu_tune.c menu_tune_set_panel | the tune panel open from the start | - | route | never (a developer's panel) |
| `MENU_TUNE_WRITE` | menu/menu_tune.c menu_tune_start | every tune value into FILE | - | observe | never |
| `MENU_VIEW_AT_CHECK` | menu/menu.c menu_view | menu_view_at checked against the view (continuity) | - | observe | never |
| `PATH` | app/app_dialog.cpp OnPath; app/app_install.c on_path; app/entry_cpu.c helper | the program search path (helpers, dialogs) | app/tools/land-lib.sh:63, app/tools/testgame-lib.sh:145, driver/PROTOCOL.md:72 | platform | - |
| `PICONET_AURORA_HIDDEN_OWN` | app/entry_cpu.c latch | Aurora's hidden window does not make the start hidden | handbook/app.md:45 | redirect | never |
| `PICONET_CA_BUNDLE` | net/net_lobby.cpp app_lobby_start_with | the lobby link's CA bundle | net/tests/ws_edges.py:13 | redirect | a local HTTPS server (after) |
| `PICONET_DISCORD_GAP_MS` | app/app_presence.c decide | the Discord status' gap | app/tools/presence-test.sh:137, handbook/app.md:556 | tune | never |
| `PICONET_DISCORD_PIPE` | app/app_presence.c decide | Discord's pipe at a sandbox endpoint | app/tools/presence-test.sh:110, driver/README.md:64, driver/piconet_driver/start.py:635 | redirect | never (how a test stays in its sandbox); README "Test-only decisions" (Linux) |
| `PICONET_DOCUMENTS` | app/app_install.c app_classes_xdg; app/app_install.c app_install_start; app/app_paths.c app_paths_init | the player's files' root (the sandbox) | app/tools/appimage-run.sh:5, app/tools/film.sh:9, app/tools/hold-gate.sh:16 | redirect | never (house rule) |
| `PICONET_DOLPHIN_USER` | app/app_setup.c dolphin_ini; app/app_setup.c dolphin_users | Dolphin's user folder (or none) | driver/README.md:80 | redirect | never; README "Test-only decisions" app_setup.c:272 |
| `PICONET_DRIVER_KEY` | app/entry_cpu.c secrets_take | the driver's one-time key (read once, wiped) | app/tools/driver-raw.py:7, driver/PROTOCOL.md:11, driver/piconet_driver/doctor.py:23 | other | the driver itself |
| `PICONET_TV_KEY` | app/entry_cpu.c secrets_take | Piconet TV's broadcast key, when no --tv-key-file (read once, wiped) | - | other | the TV's secret: never a test's |
| `PICONET_DRIVER_OUT` | app/app_driver.c app_driver_start | where the driver's shots may write | driver/PROTOCOL.md:104, driver/piconet_driver/fake_game.py:22, driver/piconet_driver/game.py:92 | redirect | the driver itself |
| `PICONET_DUMP_TEXTURES` | app/app_menu.c custom_textures_apply | custom textures dumped | handbook/gfx.md:716 | observe | never |
| `PICONET_LOCALAPPDATA` | app/app_install.c app_classes_xdg; app/app_install.c app_install_start; app/app_paths.c app_paths_init; app/app_setup.c dolphin_users | the program's local data root (the sandbox) | app/tools/appimage-run.sh:36, app/tools/film.sh:9, app/tools/hold-gate.sh:17 | redirect | never (house rule) |
| `PICONET_NO_LOBBY` | app/app_main.c official_lobby | 1: no official lobby even in a package's player start | app/tools/appimage-run.sh:6, app/tools/start-check.sh:57, handbook/app.md:757 | decide | never (hidden runs take none already) |
| `PICONET_OFFICIAL_SERVER` | app/app_main.c official_lobby | the official server's address | - | redirect | never (local server by --lobby) |
| `PICONET_SERVER` | app/app_driver.c app_driver_start | the driver's server (the clock free with a lobby) | driver/piconet_driver/start.py:111, driver/selftest/test_ending.py:289, handbook/app.md:29 | redirect | the driver itself |
| `PICONET_TEST_AVATAR` | menu/menu_emblem_store.c emblem_avatar_frame; net/net_lobby.cpp TestAvatar | the test's avatar stands; the setting is not told | - | route | Options' racer avatar by set() (unverified) |
| `PICONET_TEST_CLASSES` | app/app_install.c app_install_hook; app/app_install.c app_install_start; app/app_install.c app_install_types_claim; app/app_install.c app_install_types_state | the file-type classes' store (a test's registry) | handbook/app.md:622 | redirect | never |
| `PICONET_TEST_EMBLEM_NO_ASK` | net/net_lobby.cpp EmblemKey | the server never asked for a picture | - | decide | never |
| `PICONET_TEST_PLAYER_KEY` | app/app_core.cpp app_settings_player_key | the player key when settings.json has none | - | redirect | never |
| `PICONET_UPDATE_AFTER_PLAY_S` | app/app_update.c decide | the update check after play | handbook/app.md:662 | tune | never |
| `PICONET_UPDATE_APPLY` | app/app_update.c hand_over | run: the apply runs for a test's feed (else only logged) | handbook/app.md:661 | decide | never; README "Test-only decisions" app_update.c |
| `PICONET_UPDATE_EVERY_S` | app/app_update.c decide | the update check's interval | handbook/app.md:662 | tune | never |
| `PICONET_UPDATE_FEED` | app/app_update.c decide | the update feed's address | app/tools/appimage-run.sh:7, handbook/app.md:50 | redirect | never (a local feed) |
| `PICONET_WSLG` | app/entry_cpu.c app_start_wsl_desktop | 1: a window on WSLg's desktop | handbook/app.md:755 | platform | - |
| `PROGRESS_TEST_BROWSE` | app/app_menu.c import_save_ask | the save import's file browser answered with PATH | - | input | after: a driver file-choice call |
| `PROGRESS_TEST_TICKETS` | menu/menu_progress.c progress_start | the record given N tickets (the shop) | - | route | after: a progression a test can reach (races to win) |
| `RECOMP_NO_SHOW` | app/entry_cpu.c latch | the window never shown (the hidden latch) | app/tools/exact-gate.sh:74, app/tools/seam-check.sh:78, app/tools/seam-online.sh:93 | redirect | never (house rule); README "Test-only decisions" (hidden) |
| `SDL_AUDIODRIVER` | app/app_sound.c capture_wanted | SDL's audio driver (dummy: muted) | app/tools/appimage-run.sh:16, app/tools/exact-gate.sh:74, app/tools/hold-gate.sh:203 | platform | never (house rule) |
| `SDL_JOYSTICK_HIDAPI_GAMECUBE` | app/app_input.c app_input_poll | 0: SDL's GameCube driver and the adapter off | app/tools/appimage-run.sh:36, app/tools/exact-gate.sh:5, app/tools/hold-gate.sh:16 | redirect | never (house rule); README "Test-only decisions" app_input.c |
| `SDL_VIDEO_DRIVER` | app/app_window_sdl.c app_window_open | SDL's video driver (Linux) | - | platform | - |
| `SOUND_PB_LOG` | app/app_sound.c DSPInit | the sound's playback in the log | - | observe | never |
| `TEMP` | app/app_presence.c link_open | the temp folder (Discord's socket search, Linux) | handbook/app.md:550 | platform | - |
| `TIMEATTACK_TEST_EXPORT` | app/app_menu.c timeattack_export | Time Attack's export folder | handbook/app.md:351 | redirect | never |
| `TMP` | app/app_presence.c link_open | the temp folder (Discord's socket search) | handbook/app.md:550 | platform | - |
| `TMPDIR` | app/app_presence.c link_open | the temp folder (Discord's socket search) | app/tools/appimage-run.sh:5, tools/fastbuild.py:12, driver/piconet_driver/start.py:603 | platform | - |
| `WAYLAND_DISPLAY` | app/entry_cpu.c app_start_no_box; app/entry_cpu.c app_start_wsl_desktop | Wayland's display (WSL's desktop check) | handbook/app.md:754 | platform | - |
| `WSL_DISTRO_NAME` | app/app_install.c app_install_start; app/entry_cpu.c app_start_wsl_desktop | WSL's distribution (a WSL start's folders) | handbook/app.md:754 | platform | - |
| `XDG_CACHE_HOME` | app/app_paths.c app_paths_init | XDG cache folder | app/tools/appimage-run.sh:37, driver/piconet_driver/start.py:631 | platform | - |
| `XDG_CONFIG_HOME` | app/app_install.c app_classes_xdg; app/app_paths.c app_paths_init | XDG config folder | app/tools/appimage-run.sh:37, driver/piconet_driver/start.py:631 | platform | - |
| `XDG_CURRENT_DESKTOP` | app/app_setup.c in_gamescope | the desktop (gamescope) | - | platform | - |
| `XDG_DATA_HOME` | app/app_install.c app_classes_xdg; app/app_paths.c app_paths_init; app/app_setup.c dolphin_users | XDG data folder | app/tools/appimage-run.sh:5, driver/piconet_driver/start.py:630, handbook/app.md:54 | platform | - |
| `XDG_RUNTIME_DIR` | app/app_presence.c link_open | the runtime folder (Discord's socket) | app/tools/appimage-run.sh:13, handbook/app.md:550 | platform | - |
| `XDG_STATE_HOME` | app/app_paths.c app_paths_init | XDG state folder | driver/piconet_driver/start.py:632 | platform | - |

## Totals

| Class | Environment | Words | All |
|---|---|---|---|
| `observe` | 80 | 8 | 88 |
| `decide` | 82 | 6 | 88 |
| `tune` | 63 | 7 | 70 |
| `route` | 32 | 9 | 41 |
| `input` | 30 | 6 | 36 |
| `redirect` | 25 | 10 | 35 |
| `platform` | 20 | 0 | 20 |
| `measure` | 18 | 0 | 18 |
| `fault` | 12 | 0 | 12 |
| `other` | 2 | 6 | 8 |
| `player` | 0 | 6 | 6 |
| all | 364 | 58 | 422 |

## Aurora's switches named here (read by the Aurora DLL, not by this tree: outside the table, its check and its count)

| Name | Read at (file function) | What it does | Users | Class | The driver |
|---|---|---|---|---|---|
| `AURORA_GX_READS` (+ `AURORA_GX_READS_EVERY`) | Aurora lib/gx/gx_reads.cpp start | GONE with the GX path (nogxC2 B2: lib/gx/gx_reads.cpp deleted; the GONE build's compile net replaced the census): read by nothing; tools that still pass it (trace.sh) pass a name nobody reads | - | measure | never |

## What the driver replaces

**Today** (the call is in the row; `tests/migrated/` proves the first four):
- input: `APP_PAUSE_SCRIPT`, `--menu-script`, `--lobby-script`, `APP_INPUT_VIRTUAL` (and `_TYPE`, `_PLUG`, `2`, `2_TYPE`,
  `2_PLUG`: the driver's pads are the same SDL virtual pads), `FZGX_PAD` .. `FZGX_PAD4`, `APP_REPLAYS_SCRIPT`,
  `APP_REPLAY_SCRIPT`, `APP_INPUT_OPTIONS_TEST`, `--lobby-chat`, `--import-emblem`.
- route: `APP_RACE_HANDBACK_AT`, `APP_RACE_LAPS`, `APP_SHOW_FRAME_RATE`, `APP_SHOW_INPUTS`, `APP_WINDOW_MODE`,
  `APP_GLYPHS_TEST`, `APP_MUSIC_TEST_DEMO`, `APP_MUSIC_TEST_COURSE`, `APP_ATTENTION_TEST`, `MENU_REPLAYS_FOCUS`,
  `MENU_PRESETS_TEST`, `MENU_TEXT_TEST`, `MENU_CREATE_TEST`, `GARAGE_TEST`, `GARAGE_TEST_BUILD`, `EMBLEM_TEST_OWN`,
  `EMBLEM_TEST_SLOTS`, `--lobby-queue`, `--lobby-name`, `--frames`.
- observe and measure, where the program's own view says it: `APP_TEST_SCREENSHOT_AT` and `--shots` (`shot`),
  `APP_TEST_START_LOG` (`report`), `APP_FRAME_TIMES`, `APP_FRAME_RATE_LOG`, `GFX_PACE_LOG` (`state.perf`),
  `APP_SCENE_LOAD_LOG` (`state.scene.loading`), `GARAGE_TEST_LIST`, `MENU_DEBUG`, `MENU_GROUPS_LOG` (`tree`).

**After one more piece of work** (the piece named):
- the online race's playback and gate ordering read by the driver (the race itself is read now: `state` answers
  online through `app_core_race_facts_of`, and `piconet_driver/lobby.py` bridges the relay's UDP for a Windows game):
  `APP_TEST_ONLINE_CHIP`, `MENU_SOCIAL_TEST*`, `APP_HERO_MATCH`, `APP_HERO_RELAY`, and seam-online.sh's whole flow;
- a seat the game's AI drives, as a player's option or a driver call: `APP_RACE_AUTOPILOT`,
  `APP_TA_AI_DRIVES`, `APP_ORIG_CPU`;
- a driver call that answers a file choice, a drop or the clipboard: `CREATE_TEST_MOD`, `CREATE_TEST_PACK`,
  `EMBLEM_TEST_BROWSE`, `EMBLEM_TEST_CLIPBOARD`, `PROGRESS_TEST_BROWSE`, `APP_TEST_DROP`;
- the window's own calls (close, resize, Alt+Enter): `APP_TEST_WINDOW_CLOSE`, `APP_MENU_RESIZE_TEST`,
  `APP_TEST_WINDOW_TOGGLE`;
- `state` members: the memory card's calls (`APP_CARD_LOG`), Aurora's frames drawn (`GFX_AURORA_STATS`, the start
  check's 95% rule), an offline race's lap and place (`APP_SEAT_DEBUG`);
- a program that starts itself again followed by the client: `APP_ORIGINAL_SPAWN`, `--original-game`;
- the disc screen run with `app_driver_frame`: `--setup-script`;
- the hidden Solo pages reachable: `APP_GP_TEST`; a shop the record reaches by play: `PROGRESS_TEST_TICKETS`.

**Never** (how a test stays in its sandbox, or what no player input reaches): every `redirect` (35), `fault` (12),
`decide` (84: the comparisons with the way before, the determinism switches, the hidden start's branches) and
`platform` (20); the engine's dumps and audits (`APP_MOMENT_DUMP*`, `APP_GATE_DUMP`, `APP_TITLE_DUMP`,
`APP_CORE_WINDOW*`, `APP_RERUN_AUDIT*`, `GARAGE_SWAP_CHECK`, `GARAGE_SWAP_MASK`, `--trace`, `--dump`, `--stream`),
the profilers (`APP_SAMPLE*`, `APP_STEP_TIME`, `APP_PARTIAL_PHASES`), and the developers' pages no
player reaches (`MENU_GX_TEST`, `MENU_TUNE*`).

## Proposal: the order to retire them (words only; nothing is removed in this work)

1. **`APP_PAUSE_SCRIPT`**: no committed script uses it; `tests/migrated/test_pause_menu.py` proves the same rows by
   the pad. Retire with menu/README.md's two lines. `APP_PAUSE_HIDDEN` stays (a picture comparison).
2. **`APP_INPUT_VIRTUAL*`**: the driver attaches the same SDL virtual pads; no script uses them (driver README and
   app.md only). Retire with app.md's line; `FZGX_PAD2..4` with them (no user).
3. **`--lobby-script`**: no committed user; `tests/migrated/test_lobby_race.py` and `tests/tree/test_lobby.py` walk
   the lobby. Retire after the online piece above, with net/README.md's "test hook" section.
4. **`--menu-script` and `FZGX_PAD`**, with their scripts' walks: start-check.sh's check-garage.txt
   (`tests/migrated/test_start_check_walk.py`), presence-test.sh's three scripts, seam-check.sh's seven cases, and
   `APP_MENU_HOST_CLOCK` (only meaningful with a script). The scripts' own log rules (the start check's Aurora 95%,
   the memo checks, the swap-cut ordering; seam-check's twin traces) stay: each script becomes a driver test that
   walks, plus its log rules. Precondition: seam-check runs headless with no Aurora; the driver there is unverified.
5. **`APP_REPLAYS_SCRIPT`, `APP_REPLAY_SCRIPT`, `APP_REPLAY_OPEN`, `MENU_REPLAYS_FOCUS`** with seam-check's
   `replays` case (the replay bar by `tests/tree/test_replays_bar.py`'s calls). `APP_REPLAY_END_QUITS` stays as long
   as the case reads the playback's "0 differed" line (a `state` member for it would retire it too).
6. **The `route` switches that stand for an Options row or a page** (`APP_SHOW_FRAME_RATE`, `APP_SHOW_INPUTS`,
   `APP_WINDOW_MODE`, `APP_RACE_LAPS`, `APP_RACE_HANDBACK_AT`, `GARAGE_TEST*`, `MENU_PRESETS_TEST`, `MENU_TEXT_TEST`,
   `MENU_CREATE_TEST`, `APP_GLYPHS_TEST`, `APP_MUSIC_TEST_*`, `EMBLEM_TEST_OWN`, `EMBLEM_TEST_SLOTS`), each when its
   last user moves.
7. After their pieces: the AI seat (`APP_RACE_AUTOPILOT` ... with seam-check `end`), the file choice
   (`*_TEST_BROWSE`, `CREATE_TEST_*`), the window calls, `APP_ORIGINAL_SPAWN` with start-check's Classic round trip.

**The ratchet, land.sh's gate `switches`** (land-gates.txt: `python3 -I port/native/driver/switches.py --gate`; the
review's "no new getenv outside the start file"; today there is no start plan, so it counts the reads outside
`app/entry_cpu.c`, the start's latch): `--check`, and the reads may not be more than `switches-reads.max` says. The
number may only go down: a branch that retires a read lowers it in the same commit (the gate says so when the count
is under it). By hand:

```
python3 -I port/native/driver/switches.py --check \
  && n=$(python3 -I port/native/driver/switches.py --count | sed -n 's/.*outside app\/entry_cpu.c: [0-9]* names, \([0-9]*\) reads$/\1/p') \
  && [ -n "$n" ] && [ "$n" -le 487 ] || { echo "a new getenv outside app/entry_cpu.c ($n reads > 487): read it in the start, or retire one"; exit 1; }
```

Today: 487 reads (356 names) outside `app/entry_cpu.c`; `--check` exits 0. Each retirement lowers the number in the
same commit.
