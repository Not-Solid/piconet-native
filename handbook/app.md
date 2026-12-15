# App: the native program around the game

Current truth for `port/native/app` (plus `port/native/disc` and `port/native/net`). The dated history is
`port/native/app/README.md`: open a section there only when this page points at it. Rules: `handbook/README.md`.
Drawing: `gfx.md`. Menu: `menu.md`. Step, rollback and proofs: `sim.md`.

## What it is

`piconet-native` is the game's own boot and main loop, compiled from the decomp, running on the player's disc.
`app_main.c` `main` parses the words, loads the arena from the disc (`app_boot.c`), then `game_main` runs main.dol's
init `fn_80005660` and main.rel's `_prolog`, which never returns. The app layer is the console's SDK answered natively
(OS, DVD, VI, PAD/SI, CARD, AR/ARQ, AI), the recomp's core (`port/core`) as the race's host, and the program's own parts
(window, input, paths, music, replays, the menu's hooks).

Build: `port/native/build-fast.sh linux|win|both [--to DIR]` under the house locks (its header; README "Fast build").
The unit lists live once in `app/build.sh` (`APP_SRC`, `GFX_SRC`, `MENU_SRC`); `build-win.sh` reads them. The C++ host
units (`app_core.cpp`, `app_modes.cpp`, `app_balance.cpp`, `app_mods.cpp`, `app_partial.cpp`, `app_worker.cpp`,
`app_dialog.cpp`) are compiled in `build.sh` with the core's sources.

## The start

- A player's start: no words (a double-click) or only player words (`--lobby --log --mute --frames --hfr` ...), none of
  the test words (`entry_cpu.c` `app_start_is_player`: `--disc --game --demo --menu --race-from --config --bundle --rows
  --trace --dump --show ...`). `app_main.c` makes it the menu over the demo race, shown, no frame limit (unless
  `--frames`), fonts in `<program dir>/fonts`, `aurora-present.dll` beside the program, the installed paths, the disc
  from settings.json `discPath`. No race.win, no bundle: the demo race is the program's own (`app_core_demo_blocks`, a
  replay header read by the core's `MatchOfHeader`; states equal the exact gate's demo), so is the image
  (`Host::OwnImage`, the 72 slot bytes; a launch text without `"bundle"` takes it). A server only from `--lobby` /
  `PICONET_SERVER`. README "A player's start".
- `--driver PORT` (a player's word; `PICONET_DRIVER_KEY` latched and removed at the entry beside the hidden switches,
  `entry_cpu.c`): `app_driver_start`, right after `app_crash_begin`, dials 127.0.0.1:PORT and does the handshake, or
  says why and ends with exit 78. Without the word and the key nothing of the driver exists (no socket, no thread, the
  tree off). handbook/driver.md, port/native/driver/PROTOCOL.md.
- The start report (`app_report.c/.h`): every unit says what it decided and why, where it decides, as one row
  (`app_report(unit, decided, why_fmt, ...)`; C++ units `app_report_text`, sysv_abi on Windows) and one log line
  `start: UNIT: DECIDED: WHY` in every run: run, paths, layout, driver, window, disc, mods, lobby (`app_main.c` and the
  units' own files), discord and updates (their `decide`), pads (the first poll), sound (the device's open). A fixed
  table of 48 rows, safe from any thread, nothing allocated; rows said before the log has its place
  (`app_start_output`) are written by `app_report_log_ready`. A row never holds a secret or a whole settings value. The
  driver's `report` reads it as JSON. handbook/driver.md "The start report".
- Hidden or a player's start is the START's: `entry_cpu.c` reads `RECOMP_NO_SHOW` and `AURORA_HIDDEN_WINDOW` once, at
  the process's entry (before the C library), and answers from then on (`app_start_hidden_env`; the window's own rule
  `app_start_no_show_env`). Never the live environment: `gfx_aurora.c` sets `AURORA_HIDDEN_WINDOW=1` in every run at
  GXInit for Aurora's own window, and a later read took every player's start for a hidden one (no updates, no Discord
  status: native/r070-fix-a; the controllers: 0ba97c07). With it `gfx_aurora.c` sets `PICONET_AURORA_HIDDEN_OWN=1`
  when the start had no `AURORA_HIDDEN_WINDOW`, so a child that inherits the environment (Update.exe's restart into the
  new version) takes the variable as Aurora's switch, not a hidden run's. Tests: `APP_TEST_START_LOG=1` says the latch
  and each decision (updates, Discord status) in the log; `APP_TEST_START_AS_PLAYER=1` (with `RECOMP_NO_SHOW=1` only)
  makes the decisions a player's start's while the window stays hidden: no real controller, no box, never the real
  update feed (it needs `PICONET_UPDATE_FEED`), Discord status never linked (README "The start's hidden switches").
- The first start (`app_setup.c`/`.h`, `disc/disc_accept.c`; README "The first start"). A launcher player
  (`app_setup_take_launcher`, before settings.json is read): installed layout (or Velopack's portable zip), no
  take-over marker of ours (`launcher-taken.txt` beside settings.json), and a 0.6.x launcher's data folder
  (`app_paths_launcher_data`: `%LOCALAPPDATA%\fzgx-launcher`, Linux `XDG_DATA_HOME` or `~/.local/share`; under
  `PICONET_LOCALAPPDATA` in a test) with a settings.json: before the window, its settings.json (when we have none:
  name, racer, picture, sound, `discPath`), `recomp-user/Config` Dolphin.ini and GCPadNew.ini, the card's ghosts and
  game replays; the card's newest save and emblem are imported only when the native program has no record
  (`Saves/8P-GFZE-f_zero.dat.gci`) and no emblem (`Emblems/emblem.gci`) of its own; after the window is up and the
  start's Mods list is read, `replays` and the Mods library on a thread of their own (`app_setup_take_files`). All by
  `app_copy_now` (compared, never over a file, links left out); the launcher's folder is only read. `launcher-taking.txt`
  is written first (what it takes: the Mods library only when we had no `mods.json` then), `launcher-taken.txt` last,
  when every file is in: until then every start takes over again where it stopped, and nothing in is copied twice;
  deleting settings.json takes nothing over again. A Mods library taken over is the Mods page's from the next start.
  Test: `APP_TEST_TAKEOVER_HOLD_MS=N` (the thread waits after the replays: an end in the middle). The launcher kept no
  Modes folder. Its saved custom machines stay in settings.json (`racer.customs`); the Garage brings them into
  garage-builds.json once, under a marker of their own (`launcher-customs-taken.txt`): menu.md "The Garage". The disc (`app_setup_disc`, before the
  game boots and before Aurora): `discPath` when `app_disc_probe` still reads it, else the disc screen, a software
  picture the program draws into its own window (GDI), shown at once: the automatic look (the Disc folder, the
  launcher's, Dolphin's game folders) on a thread of its own from the first picture, never before it (README "The
  disc look behind the screen"), its line saying where it looks; the disc found, CHOOSE
  FILE (`app_dialog.cpp`), a path typed or pasted, a file dropped; the whole check on a thread (`disc_job_*`), a
  refusal with its reason; accepted: `discPath` written and the boot goes on in the same process. A kept disc that is
  gone leads to the same screen. A start with `--disc` or `--disc-default` never sees any of it. Not asked: a hidden
  window with no `--setup-script`, and Linux (its window draws no such picture yet: script only): those end with the
  last resort's "no F-Zero GX disc is chosen yet".
- Windows: a GUI program (`/subsystem:windows /entry:app_cpu_entry`): no console window. Given output (a redirect, a
  pipe, `--fzgx-log`) is kept; a console parent with nothing redirected is attached; with nowhere to write (a
  double-click, `>NUL`) the log is `APP_PATH_LOGS/piconet.log`, 19 before it kept (`app_start.c` `app_start_output`, the
  core's `LogFileToWrite` via `app_launch.c`). No folders (a hidden run without `PICONET_DOCUMENTS`/`_LOCALAPPDATA`):
  no log.
- The original game (`app_original.c`; README "The original game"): `--original-game`, a player word, boots F-Zero GX as
  it shipped (no demo, no menu, MODE and session words 0, no stat pack, ground fix off; high refresh, picture settings,
  controllers, volume kept). It is Classic: the main page's CLASSIC ends this program and starts it again with the
  word (and the start's environment, `keep_env`); the game's reset (X+B+START, Esc as the Reset button, or B at the
  title screen, Classic's one change) ends it and starts Piconet again. `app_original.h` `app_original_on`: 1 in
  Classic's process; anything of ours that changes the game stays out when it is 1, but the player's mods: Classic lays
  the offline set of the mods that are on (every data file, the cards' "Single player" ones among them; code never),
  Piconet's own process the guarded set (`app_mods.h`; "Known open"). The CLASSIC row waits for the Mods list's last
  write (`app_mods_settle`) and Classic reads the list at its own start. Every module it loads is generated, the
  Sofdec movies (5 and 12, README "The movies") among them; one with no native code would tell the player and go back
  to Piconet. Its save is menu_progress's record; garage data and emblems are files beside it. Its start has the
  start cover of every start (classic-1; `app_main.c` `start_cover`): held from Aurora's first picture; at the original
  game's first frame with its heaps (`app_original_frame` -> `app_menu_start`: the settings start, then the no-menu
  branch's start hold and the cover's show) the start gate holds the game two frames later until every pipeline is made,
  and the cover lifts at the first frame drawn whole (the lift line and THE LIFT CHECK, as everywhere; the preparing
  screen's words in `<program dir>/fonts`' font). Before, Classic had no cover and no gate: the lift line said NOT LIFTED
  YET all run and a pipeline made by a draw counted as under the cover.
- Every log's first line is the build line; `--version` prints it and the commit: `Piconet 0.7.0 (build 39d8434c6b26,
  Windows x86-64-v3)`. `app_version.h`: `APP_NAME`, `APP_VERSION`, `APP_LINE`, `APP_ENGINE`; the commit stamped by
  `tools/fastbuild.py` `build_stamp` into `gen/app_build.g.h` (`+changes` for an edited tree).
- The renderer's try words (amd-5; handbook/gfx.md "A pipeline the driver refused"): `--vk-try WORDS` on the command line,
  a file `vk-try.txt` beside settings.json and AURORA_VK_TRY at the start, joined by `vk_try_start` (`app_main.c`, right
  after `app_open_start`) and set as AURORA_VK_TRY for Aurora; near the log's top `start: try words: WORDS|none: ...` with
  where each came from. For a player's test, the file is the way that cannot fail silently: the line says what was read.
- Last resort: `app_last_resort` (`app_start.c`), one short message a run for main's refusals, `app_fail`'s stops and a
  crash (`app_start_why` sets the words, e.g. "Piconet can't start: no F-Zero GX disc is chosen yet."; a crash:
  "Piconet stopped because of an error.") and where the log is. A box only when `app_start_no_box` (`entry_cpu.c`) gives
  no reason: not hidden or headless (`RECOMP_NO_SHOW`, `AURORA_HIDDEN_WINDOW` at the start, neither `--show` nor a player's start,
  Linux with no display), not WSL's desktop display (`app_start_wsl_desktop`, the window's own guard). Else only the
  log: `last resort: "..." (no message box: REASON)`. The box: Windows `MessageBoxW`; Linux SDL's simple message box in
  a process of its own (the program again with `--last-resort-box LIBRARY TEXT`: SDL's box on a second thread races
  Aurora's event pump), before aurora-present is loaded the desktop's zenity, kdialog or xmessage (on PATH, never
  installed; none: the log).
- A crash (`app_crash.c`): the fault reporter (`sim/sim_os_win.c`, `sim_os_posix.c`) writes its line (what, pc,
  address, stack), then calls `sim_os_crash_hook`: `crash: the program stopped on the fault above, on the game's thread
  | on thread N (not the game's), frame F`; Windows a minidump beside the log (dbghelp `MiniDumpWriteDump`,
  `APP_PATH_LOGS/piconet-crash YYYY-MM-DD HH.MM.SS.dmp`, 0.3-2.5 MB, newest five kept: `crash: the dump is PATH (N
  bytes, written by the writer made at the start in T ms)`), written by the program started again: at the start,
  suspended, in a job that ends it with the program (`--crash-dump PID ASK`, `writer_start`; the tools' process
  listings leave it out), resumed at the crash with the ask filled, so the crash allocates nothing (a crash inside the
  heap still gets its dump: `APP_TEST_CRASH=F,heaplock`); without it, started at the crash (`--crash-dump PID TID EP
  FILE`). `app_crash_dump_main` is main's first call; the writer gets 20 s, the crashed thread waits 25 s; then the last resort.
  The end is TerminateProcess (`sim_os_exit`), never ExitProcess, so no other thread or DLL detach keeps the process
  alive. A crash whose own thread is gone (an exit that ended it) waits for neither the dump nor the box (`crash: no
  dump and no box: the crash's thread is gone`); the waits on it end with the thread too. Exit codes stay the
  reporter's (70; 73 a Windows division trap). The hook takes no
  lock and allocates nothing (words made in `app_crash_begin`); the dump's start and the box run on the crash's own
  thread. Until 2026-11-19 the dump was written in-process: the writer suspended every thread and then waited on a
  lock one held (0-byte dump, the process alive to its cap: 3 of 8 faults of a test, native/crash-path).
  The sim's own stops (sim_arena.c `sim_missing` "MISSING", `sim_mem_fault` "MEMORY RULE BROKEN": exit 71, 72) call the
  same hook before their exit, so they end as a fault does (line, dump, message); before fix-2 (0.7.53) they ended silently.
  Faults handled in front of the reporter (worker and replay front `OnFault`, page guards, app_partial.cpp) never reach
  it. Test: `APP_TEST_CRASH=FRAME[,game|thread|trap|nested|heaplock]`, `APP_TEST_CRASH=end[,gone]` (at the program's
  end, after its handlers; `gone`: the crash's thread ended first) (logged). README "A crash, and the last resort on Linux".
- A hang (`app_hang.c`): 5 s without a pump (no frame), outside a crash, the last resort, the program's end and work
  that names itself (`app_watch_doing`): `piconet-hang YYYY-MM-DD HH.MM.SS.dmp` beside the crash dumps, by the same
  writer, asked from the crash's unit's own hang thread (every thread's stack, the handles, a comment; ~1.7 MB; newest
  five kept), once a hang: `hang: the dump is PATH (...)`; the pumps back: `hang: the game's thread runs again after N
  ms without a frame`. Linux: the line, no dump. A close (Windows WM_CLOSE: the window's thread's timer; Linux
  WM_DELETE_WINDOW, peeked off the program's X connection by the watch) not taken by the game's thread in 2 s, or asked
  during a hang: the dump if none, `hang: the program ends now: WHY`, TerminateProcess (`sim_os_exit(0)`; Linux
  `_exit`), exit code 0 and nothing shown. The clean end (`app_hang_ending`, at "the program ends") gets 5 s without a pump
  (30 s in all), then the same; a close taken whose end has not begun in 15 s too. A healthy close is unchanged.
- Linux signals (`app_window_sdl.c` `app_window_signals`, set at the start of every run): SIGTERM (a logout, a
  shutdown, `kill`), SIGINT and SIGHUP are a close: the handler notes the signal and tells the hang's clock, the
  game's thread closes at its next `app_window_pump` / `app_window_frame` (`window: frame N: closed (SIGTERM: ...)`,
  a hidden run's too), then the same clean end and exit 0. SDL installs no handlers (`SDL_NO_SIGNAL_HANDLERS`: its own
  made the signal SDL's quit, which stopped only Aurora's drawing while the game ran on). The same signal a second
  time is the system's own end, at once; a signal ignored at the start (nohup, a background job) stays ignored.
  Check: `tools/signal-check-linux.sh PROGDIR` (each of TERM, INT, HUP to a started game's own PID: exit 0, its lines).
  Every end of ours (the window's close, EXIT, a frame limit, a stop, `app_fail`, main's return) is `app_exit`
  (`app_launch.h`): exit's handlers run (the updates' apply, the sound, the drawing, the core's session), then the
  last of them (`app_launch_exit_code_at_end`, the first registered) ends the process at once, TerminateProcess /
  `_exit` with the core's exit code or the status (`app: the end: every handler has run; the process ends now (exit
  code N)`): no DLL detach and no C++ static's teardown after our handlers (until native/r070-fix-a ExitProcess ran
  them with every other thread killed, unbounded: a windowless process that never ended, Update.exe waiting on its PID). Test:
  `APP_TEST_HANG=FRAME|Ns|end[,MS]` (logged). README "A hang: its dump, and the close that always closes".
- The processor: `entry_cpu.c` is compiled for plain x86-64 and runs before any x86-64-v3 instruction (Windows: the
  entry point, then `mainCRTStartup`; Linux: `.preinit_array`). Without x86-64-v3 it says "Piconet can't run on this
  PC: its processor doesn't have AVX2." and exits 75 (the box by the rule above; on Linux only the helpers:
  aurora-present is v3 code). `APP_TEST_NO_AVX2=1` forces it (logged).
- Recordings name the program: engine `decomp 0.7.0 COMMIT12`, `module_sha1` the program file's SHA-1; with no bundle
  `mod_sha1` f5e1d70c (the own image), `mod_commit` the build's commit.

## The frame loop

- The game's loop ends each frame in `VIWaitForRetrace` (`fn_8006FEFC`): the host's turn, `app_frame` (`app_main.c`).
- `app_frame` for the shown race, in order: frame times, `s_frames++`, `app_frame_unshown` (no new XFB copy: a load),
  `app_core_field`, `app_lobby_frame`, `race_field`, the start hold, `app_races_cut`, `app_races_frame(races_budget())`
  (a background race in the spare time), the driver's requests (`app_driver_frame`, one branch without a driver: the
  held clock stands here, pumping the window, its time left out of the frame times), `app_window_frame` (messages,
  then the 59.94 pace: Windows a high-resolution timer to 1 ms before the field, then Sleep(0) to it; Linux one
  nanosleep; `app_pace.h` says why, its end line `window: the pace: ...` how late and how much spun), then the frame limit / the driver's link ended /
  window closed exit (`app_hang_ending`: 5 s without a pump from here, 30 s in all; sound end, `app_step_finish`, `app_gfx_end`, `exit(0)`).
- `race_field` (both races): CRI's main server (`app_cri_wait`), the game's one-shot workers (`app_os_run_workers`),
  `app_os_frame`, card callbacks, `app_vi_retrace`, the virtual clock (`app_time_advance`), CRI field servers, the AI
  DMA ticks (`app_sound_field`). A background race's field: only `app_core_screen_field`, `race_field`,
  `app_races_field_end`.
- Long frames (`app_main.c` "Long frames", 2026-11-20): a shown frame over 50 ms from the one before gets one line,
  at most 4 a second: `app: a long frame: N ms since the frame before (frame F at T ms of the process): the game's frame
  (its steps, its draw, our overlay), the host's turn (a background race's slice), the pace; in it: PARTS; the disc;
  the course switch: PHASE; the scene load: PHASE; Aurora: K frames waiting` (handed over, not yet decoded). PARTS are `app_seam_part`'s (app_seam.h:
  the cut, the new race's first words and shadows, the old race's fading field, the old race freed, the Garage's job,
  the next race's textures, our locks' waits); the times are APP_FRAME_TIMES's measures, now taken always. Aurora's own
  threads (compiles, presents) are not in it: a picture-side stutter shows as Aurora's catch-up and slow-picture lines.
- Paced or not: `app_frames_on_clock` (window, sound or lobby, and not `--no-pace` or `AURORA_TEST_LOCKSTEP=1`);
  `app_window_frame` has its own copy of that test (Known open).
- The race step is inside the game's frame: `app_step_site` at `fn_1_37AA8`'s call of the simulation manager
  (app-sites.tsv): the session words as the core writes them, the input ring, then stage 2's step (`sim_frame_site`).
- High refresh is the core's run-ahead with no step ahead (`app_core.cpp` "high refresh", `app_core_hfr_site`);
  `AURORA_RUNAHEAD_AFTER=0` is refused. The picture side: `gfx.md`.

## Threads

| Thread | Made in | Runs |
|---|---|---|
| game thread | `main` | all of the game's code; the shown race, the background race and the Garage are contexts (`sim_ctx`) on their own sim stacks, switched on this thread (`app_races.c`); with `APP_RACE_THREAD=1`, after a course switch's cut the shown race's role is a race thread's (below) and this thread runs the old race there. A shown window: the process above normal priority and this thread in MMCSS's "Games" task (`app_window.c`); a hidden run (agents' tests) normal priority, no MMCSS, unless `APP_PRIORITY=1` (cost measurements); `APP_PRIORITY=0` / `APP_MMCSS=0` off |
| race threads | `app_races.c` "Race threads" (`rt_start`; off by default: `APP_RACE_THREAD=1`, or `garage`: the Garage's alone; at 240 Hz the cut drops frames, README) | the Garage's instance (its requests waited for), and the menu's course-switch race from its boot to its free: it loads beside the shown frame in goes of 0.25 s, and at the cut the shown race's role (the shown stream, the game thread's words, the watchdog) passes to its thread (`rt_pass`). One thread shows the race at a time; instances never move between threads. README "The course switch's race on a thread of its own" |
| rollback workers W, W2 | `app_worker.cpp` `StartThreaded` (`std::thread ThreadMain`) | a deep rollback's steps in an arena of their own (S2 "on", "async-check"); `sim_on_worker` is 1 there |
| replay front edge | `app_worker.cpp` "The replay's front edge" | a replay's steps ahead of the picture, its own arena (Replays) |
| races' I/O thread | `app_races.c` `io_start` | a background race's host work (disc reads, the boot's hash and decode) via `app_races_off`; its long host copies (a disc read's bytes, ARAM DMA) go in 256 KiB parts with the thread given back between (`app_races_copy`). `APP_RACES_LOG=1` + `APP_RACES_OVER_MS=N`: slices N ms past their budget, with their fields and I/O wait |
| music reads | `app_music.c` `job_ask` (detached, one per read) | a track's bytes through `app_disc_read` |
| network | `net/net_thread.cpp` | curl WebSocket to the coordinator, relay UDP; lock-free queues to the frame thread |
| the window's (Windows) | `app_window.c` `window_thread` (`APP_WINDOW_THREAD=0`: none, the game thread's as before) | makes the program's window and takes its messages (GetMessage: Windows' drag/resize loop runs here, the game goes on); answers what Windows needs at once (cursor look, capture, min size, DPI frame, IME context and strings, drop paths, close, erase) and queues the rest with the modifier keys as they stood, handled on the game thread at `app_window_pump` (`handle_msg`). It never waits for the game; the game asks it for the cursor's look and the IME's state by posted messages. `APP_TEST_WINDOW_MODAL=F:MS`, `APP_TEST_WINDOW_CLOSE=F` (tests) |
| watchdog (Windows) | `app_watch.c` | logs the game thread's stack when the window's messages wait > 1 s; each 200 ms runs `app_hang_watch` (the hang's dump at 5 s, the close's 2 s and the end's 5 s bounds) |
| the hang's watch (Linux, shown) | `app_hang.c` `app_hang_linux_start` | the same watch every 200 ms; peeks the program's X connection for a WM_DELETE_WINDOW the game's thread has not taken |
| the crash's thread | `app_crash.c` `app_crash_begin` (Windows: a Logs folder or a box; Linux: a box) | waits from the start; at a crash writes the dump, shows the box (Linux: starts its process) |
| the hang dump's thread (Windows) | `app_crash.c` `hang_thread` (with a Logs folder) | waits from the start; writes a hang's dump through the crash's writer when asked (`app_crash_hang_dump`) |
| model re-reads | `app_dvd.c` `app_dvd_models_again` | the disc's model files read again (detached) |
| graphics prep | `app_prepgfx.c` `app_prepgfx_begin` | feeds Aurora's pipeline planner while the menu runs |
| updates | `app_update.c` `thread_start` (one; below normal priority on Windows) | Velopack's library (`net/net_update.cpp`: loaded here, its look, download, patch and checksum) over our fetch (`net/net_feed.cpp` on libcurl); the game thread only reads the race state and logs its lines under a lock it tries ("Updates and the package") |
| the driver's socket (only with `--driver`) | `app_driver.c` `reader_thread` (Linux name `piconet-driver`) | reads the client's lines into a ring of 256 under a lock; never runs a request (the game thread does, at `app_driver_frame`) and never writes but the line framing's end |
| Discord status | `app_presence.c` `link_start` (below normal priority on Windows) | the local IPC to Discord; the game thread hands it a card under a lock it tries and wakes it (`link_wake`); it sleeps until a card, Discord's bytes (Windows: an overlapped read of the pipe; Linux: poll), the stop or its next try |
| the session's end aside | `app_core.cpp` `ArenaHost::Aside` (core host.h `Host::Aside`; one at a time, joined at the next `EnterCore` and in `app_core_shutdown`) | the replay made compact (core replay.cpp `CompactReplay`, an xz of the recording: ~0.2 s for 30 seats), off the hand-back |
| small detached jobs | `app_core.cpp` (swatches), `app_minimap.inc`, `app_replays_list.inc` (`Work`), `app_modes.cpp` (`s_worker`), `app_paths_move.c`, `app_input_helper.c`, `app_pipebuild.c`, `menu_trackmap.c`, `menu_emblem_import.c` | file reads, compiles, pictures; results handed back by atomics |
| the time lines (`Piconet kdiag`) | `app_kdiag.cpp` `app_kdiag_start` (detached; the lowest priority: Windows LOWEST, Linux nice 19) | sleeps 10 s on a condition variable, then the threads' times and the faults' lines ("Where kernel time goes") |
| Aurora's own | aurora-present | the GPU stream and present (`gfx.md`) |
| SDL's video thread (Linux, shown) | Aurora's present thread | SDL's event pump at each present; `app_window_sdl.c`'s calls through `SDL_RunOnMainThread` and its event watch, which queues the window's events for the game thread |

- The game's own threads (`OSCreateThread`) are recorded and never run (`app_os.c`), except the one-shot worker
  `fn_1_106CAC` (the countdown monitors' JPEG), run to its end in `app_os_run_workers` (`APP_NO_WORKERS=1`: off).
- Interrupts: one game thread, nothing comes between; disable/restore only keep the word (`app_os.c`).
- A thread other than the game's that reads the disc uses `app_disc_read_here` or `_aside` (`app_disc.h`), never
  `app_disc_read` (it goes through `app_disc_work`, which hands work to the races' switcher).

### How a thread waits (the rule for every thread, new ones too)

- A thread with no work sleeps on what its producer signals: an event, a condition variable, a socket or pipe with a
  wake handle beside it (Discord's link: `app_presence.c` `link_wake`). No poll loop with a sleep, no spin. A timed
  wait only for a moment of its own (a retry, a limit), never to look again. A precise moment: a high-resolution
  waitable timer (Windows `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`, Linux `clock_nanosleep`/`nanosleep`) and a final
  spin only as long as this PC's measured timer lateness needs (the pace: `app_pace.h`, 1 ms, why there).
- Measured (2026-11-21, app/README.md "Threads that sleep when they have no work"): `app/tools/threadcpu.exe PID SECONDS` (Windows: each
  thread's CPU by cycles, wakes, state and wait reason every 25 ms, the PC's load) and `app/tools/threadcpu-linux.py`
  (/proc); the driver tests `driver/tests/perf/test_idle_threads.py` and `test_idle_online.py` put the game in each
  state. Name every thread (`SetThreadDescription`, `pthread_setname_np`): unnamed ones show only as a start address.
- Left as they are, with the reason: the pace's ~0.7 ms spin a field (the timer's p99.9); the watchdog's 200 ms check
  (`app_watch.c`, its period is its job); the race threads' 0.5 ms spin before a blocking wait and run_sync's spin to
  25 ms (measured in `app_races.c`); the updates thread's 200 ms look for an ask (`app_update.c` `run`: a player's
  installed copy only, not testable hidden; Known open).

### Where kernel time goes (`kdiag:` lines, app_kdiag.cpp/.h)

Every start's log answers "which thread spends the time, and is it in the kernel" (diag-1, 2026-12-02: a player's menu
at 20 fps with a core of kernel time and nothing named). At the start: the processor (CPUID brand), the hypervisor
(CPUID 1 ECX 31, leaf 0x40000000's vendor; Hyper-V's root or a guest), Windows' build (RtlGetVersion, UBR,
DisplayVersion), memory, a debugger, the performance counter's rate and a read's cost, the timer's resolution, and a
protection fault's round trip (1,000 writes to a read-only scratch page, our vectored handler first: mean, median,
p99, worst in us; the owner's PC, 2026-12-02, 5800X3D, Windows 25H2, Hyper-V root: mean 3.7-4.3, median 3.4-3.5 us; the
re-protect call median ~1 us). The modules that are not ours, not Windows' own (in the Windows
folder and Microsoft's) and not the driver's (DriverStore), with folder (user name masked) and company: at the start
and at 30 s (with the round trip again, on the time thread). Every 10 s and at the end: each named thread's user+kernel
ms, read from the threads it HOLDS (GetThreadTimes on their own handles; Linux /proc/self/task/TID): ours register
themselves when they name themselves (`app_kdiag_name_thread`, the game's thread at `app_kdiag_start`), Aurora's and the
window's and the network's are held from a walk; all others (the process less the named ones), the process (and its
kernel share of one core, page faults) and kdiag's own cost (this line by the clock, its thread's ticks over the period,
its cycles on Windows, its exact CPU on Linux). The walk of this process's threads (NtGetNextThread: no system-wide
snapshot; Linux /proc/self/task) runs at 10 s (Aurora's threads held), at 30 s, and when all others spent over 20% of
one core in the kernel in a period (at most once a minute); only then the 5 busiest others are named (by description,
else the module of the start address) over the time since the walk before. Then the faults our handlers heard
(the undo log's guard, the rollback worker's, the lanes', the sim's reporter: calls, handled, time) and the page
protection calls with their time. The long frame line carries the game thread's own CPU (cycles, exact) and
kernel/user (the system's counts, in 15.6 ms steps even with the timer at 0.5 ms). Its parts always name `the input's poll` (the game
thread's time in `app_input_poll`, two clock reads a frame), and the input's end says the run's polls: `input: the game
thread's polls: N, ... ms in all (a mean of ...), the longest ... (field ...)`. Unnamed std::thread threads show
as "a thread of ucrtbase.dll" (their start address is the C runtime's). The time thread's own cost is in its line (kdiag's own; not in the end's, which the ending thread says): on the
owner's PC (2026-12-02, the menu) 0.10-0.14 ms of work a 10 s period (0.35-0.54 M cycles), 0.5 ms with a walk of the
78 threads; the period after 30 s carries the modules' list and the fault round trip (112 M cycles). Names: `Piconet main`, `window`, `rollback worker`, `replay front`, `network`, `kdiag`. Linux: no modules
line; the round trip at the start only (the signal action is the process's).

## Races and instances

- Up to three instances (`app_races.c` `s_r[SLOTS]`): two race slots (the shown race and the next course's) and the
  Garage's. Each has an arena (`sim_arena`), its host state while not running (`sim_inst.h` SIM_INST section), a
  context, an id never reused, and an epoch moved on at each reset in place.
- Seamless course switch: when the shown demo race ends (`app_races_want_next`), a background race boots from the
  host-state template (`app_races_template`), sets the next course up, loads it in the shown race's spare time, waits
  at its gate, and `app_races_cut` makes it the shown race. The old race is freed by `free_dying` the frame after: its host
  state at once, its arena once Aurora has decoded past its last frame (`free_race`, gfx.h `gfx_retire`).
  `APP_SEAMLESS=0` turns it off (`app_races_on`).
- A race of the menu's loads behind the demo (Solo, Practice, a race of the lobby, a replay; `app_direct.c` "A race of
  the menu's behind the demo", `app_races_want_race`): the ask boots a background race (or takes the one waiting at its
  title request), which at its title request enters the core itself with the race's launch text (`race_enter`), is set
  up there from its own fresh boot's state, loads in slices and waits at its first picture (`race_field_end`); the
  shown demo asks for the cut each frame (`race_behind_frame`), and at the cut the race is the shown one
  (`app_direct_race_cut`) and the demo is freed. No field shows nothing. The old way stays as the fallback (no second
  race possible, or the last cut's race still being let go): the demo hands back and `next_race` sets the race up in
  its arena.
- The way back from a race of the menu's (`app_direct.c` "The way back loads the demo behind the race's fade",
  `app_races_want_back`): at the race's hand-back (`app_step.c`) the demo's next race boots as a background race
  (`FOR_BACK`: the window main() left for the demo, its course drawn at its own title request), loads in the fading
  race's spare time and waits at its gate. At the race's title request the core's race is ended, the menu told, and
  the cut asked (`app_races_back_cut`); until the demo's race is ready the request stands and the race's frames are
  held black (`app_mode_hold`: the mode machine's entry returns at once, an app-sites row; with no mode and no request
  it would call through its table's entry -1). No field shows nothing. A warm-up is taken only if its frame went
  while the race still drew. After 240 held fields, or with no second race possible: the old way, the demo set up in
  the race's arena (`next_race`).
- A race prepared before START (`app_direct.c` "A race prepared before START"; `app_menu.c` `race_ask`): while a page
  that starts a race stands at rest (`menu_race_peek`, `menu_practice_peek`: the RACE page, the Practice page, the
  choices after a race with RETRY or NEXT COURSE under the cursor; no transition, no picker, 21 frames with the same rows) its race is asked
  with `app_race_prepare`: set up and loaded behind the demo as any race of the menu's, its seeds drawn then, warmed
  as soon as it waits at its first picture (`app_races_race_warm`), its cut not asked. START (`app_race_go`) asks the
  cut: it comes at that frame's end. A row changed, a picker opened, the page left, the lobby's race or an opened
  replay file lets it go (`app_race_unprepare`): one not yet set up is freed at once; one set up ends its core itself
  in its own arena at its next field's end (`app_races_race_drop`, `race_leave_here`, `app_core_race_drop`: it took
  its go behind the demo, so a recording of its first steps is removed there) and is freed the frame after; no race can be asked meanwhile (`app_race_prepared` 2: START waits those frames). While one
  stands `app_menu_racing` is 1 and the demo's own course switch is off. Not the lobby's race (its seeds come with
  the match start). `APP_PRELOAD=0` turns it off.
- A replay of the Replays page waits at its GO (`app_direct_race_to_go`, `app_races.c` `race_field_end`): its
  background race does not stop at its first picture but races on through its course intro and countdown in the
  demo's spare time, its frames not drawn (`app_races_bg_unseen`: the core's present sites and the game's worker, as
  under the old cover; drawn on a course whose drawing feeds the step), until the core says its GO has come
  (`app_direct_race_at_go`: the replay's board has left LOADING); its next whole frame is the warm-up's and it waits
  there. The demo stays shown and moving, the Replays page over it. The menu's camera is never put into a race of the
  menu's still behind the demo (`app_step.c` `presentation_task`). The hold is general: any race `app_direct_race_to_go`
  names (a race of the lobby started straight at its GO would be one more).
- A race of the lobby waits for the relay's go behind the demo (`app_direct_race_to_gate`; README "A race of the lobby
  waits for its go behind the demo"): it runs its (cut) intro in the background, says ready at its gate, and the
  gate's loop (`app_step.c` `core_session`) gives the thread back each turn (`app_races_gate_wait`: one relay call a
  frame's slice). It says ready to the relay only once warm (`app_races_gate_warm`: textures sent, warm-up done, or
  its cap), so at the go (`app_races_gate_went`) `app_races_frame` cuts in that same frame; its first step and the
  countdown are its first frame shown. The lobby's page takes no leave once its race has started (but for a race the
  player left with the pause menu's LEAVE RACE: REJOIN is offered meanwhile, app/README.md "Leaving a running race and
  rejoining it"; a rejoin catches up behind the demo as a watcher does, s_gate 3/4).
- A race of the lobby that runs already (a watcher's start of a running race) catches up behind the demo
  (README "Watching a running race"): at its go the core still holds LOADING (`app_core_catching_up`), so
  `app_races_gate_went` leaves it running in the background (s_gate 3), its frames not drawn (`app_races_bg_unseen`),
  the thread given back between its catch-up steps once the slice is used (`app_races_catch_up_step`); when the core
  says it has caught up, its next whole frame is cut to as at a go. A race of the lobby the lobby lets go before its cut
  (`app_lobby_race_stop`) is dropped as a prepared race, the lobby told (`app_core_race_drop` -> OnlineOver).
- The live lobby view (APP_HERO=1, off by default; app/README-views.md "The live lobby view"): view 1 watches another
  lobby's running race as the core's spectator for the Quick Play page's hero card (`app_core_view_watch_begin`,
  `app_views.c` `app_hero_*`, menu `menu_hero_frame`), hurried unseen through its catch-up on its runner, never waiting
  for the relay inside the core (`Host::WaitsForTheRelay`). Its start is the server's preview (PreviewRace /
  PreviewStart, net_lobby.h `app_lobby_preview*`; net/lobby-preview-proposal.md), refusals never said, a silent relay
  let go to the course's still; APP_HERO_MATCH plays a file instead (a test). JOIN calls `app_hero_handover`: the
  scene load's hook.
- A replay opens paused on its first step and fades in (`app_replays.c` "The replay's start", `menu.c` "A replay's
  start"). At its GO the scrubber is asked to stand on the race's first step (`app_replays_at_go`: KeyPause |
  KeyFirst), so the frame it waits on is the picture it opens with. While it readies itself the page says so
  (`MR_START_READYING`: `menu_replays.c` `starting`), and Back lets it go as a prepared race is let go
  (`MR_CANCEL`, `app_replay_cancel`). Once it waits, warmed (`app_races_race_warmed`), the menu keeps the picture on
  the screen and lays it whole (`MR_START_HELD`, `app_replays_cut_ok`); then the cut, and the kept picture blends
  away over the standing replay and its bar (`rs_end`, RS_BLEND). Reduced motion: no picture kept, a plain cut. A
  replay set up in the demo's place (no second race possible) is covered by the kept picture from PLAY, its frames
  unseen, and opens the same way. Tests press play themselves (`APP_REPLAYS_SCRIPT=F:keys:1`);
  `APP_REPLAY_OPEN=playing` opens a replay playing, as before.
- Emblems of a race whose cars are made in the background (that replay, a race of the lobby): the
  set-up's words are kept (`menu_emblems_setup`) and it runs in the race's first frame as the shown one
  (`menu_emblems_shown`, from the mode hook).
- The core beside the demo (`app_core.cpp` "A race prepared beside the shown game"; `fzgx/core.h` `Beside`): from the
  background race's entry to its cut the core's race is that instance's (`s_owner`); `run()` tells the core at every
  switch whose calls come next (`app_core_inst_runs`). The owner's calls are the race's (frame tick, the session's
  hook, over its own arena); every other instance's are a plain game's, so the shown demo keeps its screen words and
  high refresh. A core call made in a background race never gives the thread back (`ReadsHere`: its disc reads on the
  game thread), or the shown race's core calls would run inside it.
- Views run on threads of their own (runners, `app_races.c` "Runners"; README-views.md "Threads"): one view's
  instance a runner from boot to free (never moved: TLS addresses stay in registers across a yield). Every
  `app_core_*` entry and the program's hooks into the core take one recursive lock (`APP_CORE_ENTRY`) and put the
  thread's own side back; never wait for a runner inside the core (`app_core_unlock_all`). A shared counter a
  background race only reads must never be written by it (`gfx_shown_written += !gfx_background` lost the game thread's
  adds: high refresh stopped). `APP_VIEW_THREAD=0|serial` for checks; serial (the game thread waits for each field:
  in step) is the default in a run not paced on the clock (lockstep, `--exact`, `--no-pace`): a view's thread is free only
  in paced play.
- The demo's stat pack (`app_direct.c` `app_demo_pack`): the main page's Stats is every offline race's. A race of the
  menu's carries it in its match start (`app_race_ask`'s `stats_json`: the mode's own pack, else the setting's). The
  demo race is no match's: at its set-up, and in the shown demo's frames after
  the setting changed, the car data is put back to the disc's (`app_fresh_put_cars`) and the core lays the pack as a
  plain game's (`app_core_plain_pack`, `fzgx/core.h` `LayPlainPack`: the car data's values and every seat's constants
  record, as a race whose seats all race one pack has them). Each instance remembers its own lay.
- The demo's mines come back (the owner, 2026-12-01): its race block carries the lobby's default rule, 200 ms
  (`sim_demo.c` `sim_demo_race_block`, +308 = 12 steps), so the menu's race, the drive and the lobby's wait (the same
  race) have it. The attract start has no phase 0x27, so the countdowns' block is taken at the race start's phase
  instead (`sim_rules_mines.c` `sim_rule_mines_preload_demo`, from `app_step.c` for the demo before its go);
  `sim_demo_begin` clears the block's word for each demo race. Races of the menu's and the lobby's write their own word
  (the core's `race_rules::IntoRace`, 0 unless the mode or lobby says), Time Attack and Grand Prix run with the mode
  word 0 (no rule). Driver state `race.mines_off` / `mines_back`; proof `tests/tree/test_demo_mines.py` (Multiplex).
- A real race runs alone (`app_alone.h`; the owner's rule, 2026-11-17): every race from the menu becomes the shown
  race in ONE place, `app_direct.c` `race_shown` (the cut to it, or the old way in the demo's place), which ends
  everything else (`app_alone_begin`): the menu off, its music (the Garage's Feather, the engine's decks and preview)
  silent in a quarter of a second and the decks' tracks given back, the engine's source and reads ended; other races
  are dropped where the race is asked; a Garage job still out is held from the ask until the menu is back
  (`app_races_alone`) and the Garage's instance stays parked (its memory is not freed). Never end something for a race
  page by page: add it to `app_alone_begin` and to the census. The census (`app_alone_frame`) says once a race, past
  its GO, `alone: WHAT: at its GO nothing else runs (...)`, and `alone: BROKEN: ...` for anything alive that may not
  be. The one exception: from the race's hand-back the demo's next race loads behind its end fade, with the menu's
  music. `race_over` is the race's one end.
- `app_demo_on` is each race's own word (`SIM_INST`): the race behind the demo has 0, the demo beside it 1.
- While a background race runs `app_race_background` (and `gfx_background`) is 1: it draws nothing, plays nothing,
  reads no pads, never reaches the core or the menu (`app_races.h`).
- An online race (a match with a relay: racers, watchers, a game started again) starts at the countdown: the core cuts
  its course intro short as the game's own skip does (`port/core/src/core.cpp` `FrameTick`, `CutTheIntro`: the intro's
  countdown put at its last 30 fields once the game would take START). The intro is before the race's first step (the
  gate is its last frame), so the race and its recording are unchanged; `tools/seam-online.sh` checks the cut, that the
  intro ends in the shown race (its cars' emblems are set up there) and that the recording plays equal in a program
  that runs the intro whole. Since native/race-start (2026-11-19) every race of the menu's skips it too, by the game's own skip as a site row (app-sites.tsv fn_1_391F0, `app_intro_skip`; Options' Skip course intro, settings.json `skipCourseIntro`, on) and waits behind the demo at its gate (`app_races_bg_countdown`): the cut shows the countdown (menu/README.md "The race start"). The original game keeps it.
- **Late inputs kept** (0.7.5, worker keep-1): the game says `Takes` (seat rows) before every Join and Ready; a relay from
  0.7.5 on whose race heard it from every game keeps a seat's input that comes after its frame's deadline, up to its
  cap (`--keep-late-frames`, 6), for that frame, while that game says it runs ahead (`Takes` `Ahead`, every 250 ms in its race under rollback:
  `relay_wire.cpp` `SayAhead`; in lockstep, the countdown and the results, it is not waited for). Each seat's frames become final on their own; a whole official frame waits for every
  seat, and the other seats' final records come first as `SeatRows` (`relay_wire.cpp` `TakeSeatRows`,
  `Session::seat_rows`): the prediction takes them (`step.cpp` `RowFor`), the check compares them (`frame.cpp`
  `CheckPredictions`), and the run-ahead limit counts from the relay's deadline frontier (`RunAheadFront`), so a late
  seat holds no game. A game is never told a seat's record for a frame its own input is not final for. Everything that
  needs whole frames (checksums, replays, results, watchers, rejoin) still takes only them. An older relay drops
  `Takes` and sends no seat rows: the race runs as before. Tests: `debug.upHolds` (upstream spikes),
  `debug.autopilotSwing` (an autopilot whose input changes) and `debug.poseLog` (each machine drawn against final); the relay's log says kept and dropped per seat.
- Solo's TIME ATTACK is the game's own Time Attack as a plain game (`app_timeattack.c`; README "Time Attack"): the old
  way (the demo hands back), the boot's state, the window with the image's MODE and session words at 0, the player's
  save loaded by the game's card task at the title request (held by `app_mode_hold`), sel.rel's set-up for type 2,
  then the race, its pause, results and save are the game's. Quit or Select Course: the demo again (next_race) and the
  menu on the TIME ATTACK page. No core, no session, no image routines. The GHOST row's choice is loaded as the
  course select loads it (fn_1_EB330/EB4BC, fn_1_F1ED0, fn_1_EC910); the game's replay files are .gci files in the
  Saves folder (app_card.c). Ghosts are a store (`app_card.h`, README "Landing 4: the ghost store"): the Ghosts folder,
  each ghost the exact .gci the game writes (an export is the file), the card showing the game only a view (the
  raced course's ghosts at the set-up, at most 8, else none: a save always has room); a finished run faster than the
  course's stored ghosts is saved by the game's own Save Ghost with its card screens passed over and the write run as
  the game's quiet automatic save, into `Ghosts/Best` (one per course, the earlier removed); Save Ghost's files and
  dropped-in files are never touched. Test switches APP_TA_AI_DRIVES=1 (the CPU drives seat 0 to a finish),
  TIMEATTACK_TEST_EXPORT=FOLDER (EXPORT GHOST writes there, no dialog). The ghost list is a polled step of the
  mode's set-up. The visit is shared (`app_solo.c/.h`: a mode struct of set-up, racing, ending and page; the opt-in
  to the game's results save, the hand-back's wait for a card task, the test switch APP_TA_AI_DRIVES=1 /
  APP_GP_TEST=drive `app_solo_cpu_drives`); Solo's GRAND PRIX is the second user (`app_grandprix.c`; README "Grand
  Prix"): type 1, the game's intros, setting screen, results and standings. Each race of the cup runs in a race
  instance of its own (README "Landing 4"): set up behind the demo, or behind the results of the race before, up to
  MD_GAME's start, waiting at the phase machine's site (`app_phase_site`, an app-sites row in fn_1_36B10) and cut to
  in the frame the game's own flow would start the next race (0x2A -> 0x25); the cup's state goes across as data in
  the game's layout (`gp_carry`: the race block's cup fields and 30 seat records, the game data and its card image,
  the generators and frame count; the console's clock runs on, `app_time_set`). The visit's state is each
  instance's own (SIM_INST), what is asked is the process's. Then, in the last race's instance,
  the game's own mode 14, the cup's ceremony (fze.winning.rel, module 15, a default module of the generator): the
  visit's `ending` returns APP_SOLO_RUN, the game's mode machine loads and runs it (state OWN), and at its exit the
  next request is the mode's again. A cup not won: the ceremony's reward messages add the tickets and items and its
  autosave writes them. A won cup: the ceremony asks for mode 16, the winner's interview (fze.interview.rel, module
  17, run the same way): its questions, the reward messages (tickets, part, the Diamond / Master banners) and its
  autosave, then the title. For Master the interview asks for the ending movie (mode 8), not in the program: ONE
  marked stand-in in gp_ending writes the state the movie leaves and the interview runs again, the game's own.
  README "Landing 3" lists every reward a cup gives, its writer and save field.
  The Garage's build races as itself in both (`app_solo_machine.c`): a custom's garage record in port 0's profile
  as sel.rel's machine select leaves it (parts, colours, pilot, emblems), the entry's machine 50 + port.
- A race in this process starts as a fresh boot's (`app_fresh.c`; README "A race in this process starts as a fresh
  boot's"). Races from the menu go through `app_direct.c` (the image's direct.py in C, at the mode hook `fn_1_ECC`) and
  the core (`app_core_race_begin`, `app_core_online_begin`, `app_core_replay_begin`).
- A seat's stock colour (the match's `stockColor` 1-3) is the game's own colour bit (.bss 0x523C, `app_seats_list` at
  fn_1_3181C via `app_core_seat_stock`): a human seat's `1 << N`, a CPU seat's `0x10 << N`, the group of the set its
  model loads. The game then loads the colour's machine texture itself (fn_1_818BC), keeps the colour in the car
  (+0x3B8), and the pilot follows as on the console: `<pilot>_100_cvN.tpl` (fn_1_A744C) and the face boxes'
  `<pilot>_face_cvN.tpl` (fn_1_D123C; colour 0's face is `chara/face_tpl.arc`'s, so a loose `<pilot>_face.tpl` is never
  read, on the console either). The core's paint (paint.cpp) then finds the colour's file already loaded; own paint
  stays its recolour of colour 0. The game's "%s_cv%d.tpl" calls (fn_1_818BC, fn_1_81164, fn_1_81408) get their number
  from app-sites rows (the decomp drops it). Test: driver tests/bugs/test_face_follows_colour.py.
- A race's host buffers go at its free (`app_races_free_state`, its state loaded, on the thread that frees it): its ARAM
  (`app_sound.c`), the fresh boot's kept state (`app_fresh.c`), the DVD's read buffer (`app_dvd.c`) and its graphics
  packet queue (`gfx_fzr_race_free`: handbook/gfx.md "A freed race's packet queue"; before mem-1 it stayed, about 15 MiB
  a race on Windows). The big ones are whole pages of the system's (`sim_os_pages`: the ARAM 16 MiB, the kept state
  15.75 MiB, the DVD's buffer as large as the largest file read), never the C library's heap: glibc kept a freed big
  block in its arenas and raised its threshold, so later big blocks went there too (Linux, headless, online, one course,
  the process at each background boot: 0.7.2 150 176 176 176 188 MiB, with pages 158 158 159 156 160). The core's undo
  shadow (18 MiB) is one buffer kept for the process (`port/core/src/rollback.cpp` `TakeSpareShadow`), not one a race.
  The check: the program's memory (`state.mem`; `/proc` on Linux) at the same point after each of N races in one process
  (mem-1, 2026-12-01).
- A race ends where its results are left (the core's stop: `app_step.c`, the results' state 8) and hands back to the
  title; the game's own next step, its save after the results (state 9, `fn_1_14C9A0`), waits there
  (`app_card_save_held`, a row of app-sites.tsv): a race's game data is the save's defaults, not the player's save,
  and the game's save task refuses it with its card message. `app_card_race_saves(1)` lets it run for a race whose
  set-up loaded the player's save through the game's card code (none does yet: `app_card.c` "The game's save after a
  race's results").
- Handles with owners: the menu keeps guest addresses as `inst_ref` (`menu/menu_inst.h`); one used through the wrong
  instance is refused and logged; `APP_INST_STRICT=1` stops the program (the start check sets it).

## Input and the adapter

- One input module, `app_input.c`; the game's PAD reads (`app_pad.c`) and the menu both read it. Ports:
  `Config/Dolphin.ini` `[Core] SIDevice0..3` (0 none, 6 a mapped controller, 12 the adapter; no file gives the
  launcher's first-start layout). Mapping: `Config/GCPadNew.ini [GCPadN]` (the file's format is kept for players'
  settings), read by `app_input_map.c`: its expressions (`app_input_expr.c`, the operators SPEC-input.md lists; a text
  it cannot read is one input's name, logged), the stick maths (`app_input_stick.c`: gate, calibration, dead zone,
  outer, notches, modifier, curve; triggers; the accelerator), the input names (`app_input_names.c`, also the "press
  to set" capture of the Controllers page and the helper) and the motors; Piconet's analog accelerator:
  `Piconet/Accelerator`. The serial words and the origin are `app_pad_words.c` (pure; `app_pad.c` calls it).
  Written fresh in licence-clean A7 (clean-input-1) from SPEC-input.md and the measured vectors: the check is
  `port/native/app/vectors/input/check.sh` (every row of the 27 files; CI's "input vectors" step), constants the data
  pins are commented "from the vectors".
- The adapter (`app_input_adapter.c`, 057e:0337) over SDL's hidapi; its USB layout (start byte 0x13, the 37-byte 0x21
  report, 9 bytes a channel, rumble 0x11 + 4 bytes, no rumble to a wireless pad) is SDL's
  `src/joystick/hidapi/SDL_hidapi_gamecube.c` (zlib; commit c8a9c6d5). Its read is counted (for reports of input
  delay): while it is open the log says every 10 s `input: the GameCube adapter, the last 10 s: ...`, and the close
  line the same totals since the open: reports a second, the game's polls (one a field) by the new reports each found
  (none, exactly one, two, more than two), the longest run of polls with none, reports refused as malformed, and the
  driver it was opened through (from the device path SDL gives: Windows' own HID driver, the generic USB driver
  WinUSB/libusb a player installed for other programs, or unknown). How to read it: 125 reports a second is the
  adapter's normal rate, so most polls find two; a poll with no new report hands the game the previous report again,
  so the stick position on screen is older than the frame (many such polls, or long runs of them, are real delay; a
  rate well under 125 points at the adapter, its driver or its USB port). Counted with no clock read, wait or thread
  of its own (host test: `vectors/input/check.sh`, "the adapter's read counted"). Its USB work that can take time is THE ADAPTER'S OWN
  THREAD's (nogxF, 2026-11-22; log line `input: the GameCube adapter's USB work ... on a thread of its own`): the scan's open
  every 0.5 s while a port wants it and it is closed (two whole HID enumerations when it is not there: 45-57 ms of the game's
  frame twice a second before), the start byte, every rumble write (a transfer that is waited for: a motor changing frame
  after frame against a wall) and the close with its stop of the motors. The game thread asks (wanted, the latest four motor
  bytes, a close) and takes the open device; it still READS the device itself, non-blocking as before (`hid_read_timeout`
  with 0): the pad's input is the same payload in the same frame. The thread sleeps on a condition when nothing is to do.
  NOT PROVEN BY AN AGENT (no test may touch the adapter): the owner's live check. Agents' runs set
  `SDL_JOYSTICK_HIDAPI_GAMECUBE=0` (the adapter forbidden: no thread is made).
- The first start's presence check. SDL's start makes ONE HID enumeration on the game thread at a first start (no
  controller settings), as 0.7.32 did (`app_input_adapter_start_scan`): SDL's own GameCube driver is turned off before
  SDL opens anything when the adapter is there, port 1 is the adapter from the first frame, and the answer seeds the
  adapter's thread. Every later check (`app_input_adapter_present`: `first_choice`, which `first_start` runs EVERY FRAME
  of a first start, and the Controllers page's first-start port) only READS what the thread last found (adapter-scan;
  0.7.32 made a whole enumeration on the game thread at each call: 20-50 ms of every frame of a new player's run). Each
  call keeps the thread's scan on for one more second: one enumeration each half second on the thread (the open
  attempts' own enumeration counts as one; the same pace as "a port is set to the adapter and it is not there"), asleep
  otherwise. Open polish: a slower pace for the first-start-only case. The log's end: `input: the GameCube adapter's
  presence scans (HID enumerations): the start's 1 (... ms); the game's thread after the start 0; the adapter's thread
  N (... ms in all, the longest ..., N over 5 ms)`, and a `[pad-time] the adapter's thread` line says a scan over 5 ms
  (the first, then one each 10 s at most). Test: `APP_TEST_ADAPTER_SCAN=vvvv:pppp`
  (hex, hidden runs only, latched in `entry_cpu.c`; the adapter's own 057e:0337 refused): the presence check runs in a
  hidden run against that VID:PID (one that does not exist): enumeration only, never an open (the adapter stays forbidden).
- SDL is aurora-present's, called through `SIM_HOSTCALL` pointers (`app_input_int.h`). Rumble: the core's
  `RumbleAllowed` (`app_core_rumble_allowed`).
- The shown window's keys and pointer: Windows `app_window.c` (`window_proc` on the window's thread queues, `handle_msg` on the game thread handles), Linux `app_window_sdl.c` (SDL's events on
  the program's own X window, the same handlers: menu keys, DirectInput codes via `app_window_key`, typed text
  `menu_text_input`, F1, F12, the replay keys in VK codes, Ctrl+V); with it shown `sdl_menu_keys` reads nothing.
- The driver's inputs (with `--driver` only): pads are SDL virtual gamepads ("Piconet Driver Pad N", `app_input.c`
  `driver_pads_frame` in `app_input_poll`, beside `APP_INPUT_VIRTUAL`'s, which is unchanged): listed, opened and
  mapped as a USB pad. Keys, text, pointer, focus and close go straight into the queue the window's thread fills
  (Windows `window_queue`, Linux the event watch's queue), taken at the next pump: never OS input. A hidden window
  reads keys: the key reads are gated on the foreground window OR the focus its messages gave (`WM_SETFOCUS` /
  `WM_KILLFOCUS`), and a driver gives the window `WM_SETFOCUS` once it is up.
- Display mode (Options > DISPLAY, settings.json `displayMode`, Alt+Enter): Borderless (`WS_POPUP` over the screen, the
  default) or Windowed (`WS_OVERLAPPEDWINDOW` at `windowPlace`, else 2/3 of the screen centred). `app_window_set_mode`
  switches at once (style + SetWindowPos); Aurora follows the client area at its next frame (`follow_window`). Alt+Enter
  goes through `app_menu.c` `app_display_mode_toggle` (setting written, `apply_now`). `WM_SIZE` keeps
  `app_window_width/height` (the pointer, the menu's picture width via `app_window_size_serial`); the place is written
  at `WM_EXITSIZEMOVE`, a maximise, the switch and the close, and sets `display` (Monitor follows the window). Windowed
  turns VRR and CRT simulation off in Aurora's settings (`app_settings_picture`, `AURORA_VRR/CRT` at the start), the
  rows say "Only in Borderless display mode". A drag or resize runs Windows' modal loop on the window's own thread
  (below): the game goes on meanwhile. Linux: `_NET_WM_STATE_FULLSCREEN` by EWMH message + Motif decorations + move/resize
  (unverified: the test Xvfb has no window manager). Tests: `APP_WINDOW_MODE=0|1` at the start, `APP_TEST_WINDOW_TOGGLE=F1,F2`.
- Options > CONTROLLERS is `app_input_ctl.inc` (in `app_input.c`); the game's own controller screen `app_gameopts.c` (the game's `fze.option.rel`, linked by `app_module.c`).
  Its menus are the game's 2D (the font queue fn_1_4FD64), drawn only while the HUD's one answer shows (`app_hud.c`):
  a frame no race draws asks it at its first 2D span (`gfx_frame.c` `gfx_hud_layer_begin`), why APP_HUD_SCREEN. Before
  (render1-vk144 to 0.7.3) only a race's drawing asked, the menu's "hidden" stayed and the screen was the backdrop alone.
  Customize's "Save changes?" is drawn by fn_4_63D4 off a byte the input step fn_4_6720 writes (option .bss 0x11E):
  the drawing's name for it (`fzgx_pool_dirty`) needs its row in `portable/global-places.tsv`; without it the drawing
  read a host zero, the question was never drawn and the screen said "Please wait a moment..." over nothing.
  Test: `driver/tests/tree/test_game_options.py` (state `game_options`: the visit's state, the sub-mode, `game_2d`).
- Which pads work the menus: offline, any pad (and the keyboard). Online (`menu_on_online`: an online page or the
  custom lobby, or `app_core_online_shown`: an online race or watch), only the ports' pads
  (`app_input_menu_ports_only`, set by app_menu.c each frame): another pad's press is left out (one log line a press,
  "is no port's pad"), so its Start opens no live pause menu. The pointer's glyph touches follow the same rule.
- Port 1 with no controller (`port1_absent`, app_input_ctl.inc: off, an adapter port with no controller, or a mapped
  port whose named device is not plugged in, even when its mapping says Always Connected; never under `FZGX_PAD`): in Solo and Practice the first pad's press, or
  the keyboard's Enter or Space, takes port 1 (`app_input_take_port1`), with the same drawn chip
  ("input: port 1 had no controller: ... it takes port 1").
- Racing reads the layout, everything else the standard buttons (`app_pad.c` `race_state`: MD_GAME, the countdown or
  race phase, not paused, not a playback; the menu's race driven counts). The one answer "is this port racing now" is
  `app_pad_racing(port)` (its last game read was the race's): the race's PADRead, and the menu side's controls of a
  racing port (the drive's START and D-pad course, the live pause menu's START: `app_input_menu_sources`) read the same
  layout, so a layout's race control on the pad's Start or D-pad is never a menu press too.
- A pause never changes the race (padfix-1): the controls held as the race comes back from its pause (our pause menu,
  `app_pad_route.paused` = R_PAUSE; or the game's own pause, `RACE_STOOD`) are the race's from its first step
  (`RESUME_HELD`: A B X Y Z L R; START and the D-pad keep "a new press only"); before 0.7.34 A pressed on CONTINUE and held
  was unread until let go. Log: `input: port N: the race comes back from its pause with buttons ... held`. Test:
  `driver/tests/bugs/test_pause_resume_held.py`.
- The controls held at GO are the race's (2026-12-13, the same rule as a pause's end): `app_pad.c` sees the
  countdown's phase 0x28, then the first racing read in 0x29, and takes the buttons held then as the race's from its
  first step (`RESUME_HELD`). The owner: "if I hold A before the race begins there is no acceleration". Log: `input:
  port N: GO with buttons ... down`. Every race of the program; not behind a switch, and the exactness gate was not
  run with it.
- The menu side's hand-overs (fix-2): a key or button held as the pad's owner changes (the drive to the menu, a race to
  our pause menu, a field or the chat closing, the preparing screen aside) is no press for the new owner until let go
  once. `app_padowner.c` `po_share` follows each hold on everything held (`app_input_menu_sources` `down[]`: the pads'
  buttons with the keyboard port's that a covered page leaves out, the window's keys before the page's mask), and a
  held bit a frame does not let through (a covered page's mask, a field's letters, the drive's keys but Esc) is spent
  until let go. A press after the hand-over acts in its own frame. Before, the drive's and a field's keys were cut
  before the owner saw them, so Space held through the drive was the main page's A at its Esc (PRACTICE opened by
  itself, 0.7.53). Test: `driver/tests/bugs/test_held_across_handover.py`. Within one owner a page's presses are
  menu.c's edges (`menu_input`), so a held key never presses again there; a hold that fills on `held` alone (the
  lobby's B held to leave, `mo_leave_hold`) still counts a B carried over from a closed sheet (Known open).
- The game's own controller options (button settings, stick calibration, dead zones, saved in the game's record) reach
  a race of the core's by `boot.cpp WriteControllerOptions` and the menu's race driven by `DriveControllerOptions`
  (app_step.c, from X on, the save read again at each X; log `fzgx: controller options for the menu's race driven`).
  Test: `driver/tests/bugs/test_drive_game_controls.py` (and Piconet's own layout in the drive).

## Paths

- Every user or program path goes through `app_paths.h`: `app_path(kind)`, `app_path_make(kind)`,
  `app_path_file(kind, name, make, out, n)`. Kinds: user `APP_PATH_REPLAYS, GHOSTS, EMBLEMS, MACHINES, MODES, MODS,
  COURSES, SCREENSHOTS, IMPORT, SAVES, BALANCE, TEXTURES, PRESETS` (never build a user path yourself; Presets: a folder a
  page, `Lobby` and `Practice`, of `NAME.fzpreset` files, app_presets.h); program `APP_PATH_PROGRAM` (settings.json), `APP_PATH_INPUT` (recomp-user),
  `APP_PATH_CACHE`, `APP_PATH_AURORA`, `APP_PATH_LOGS`.
- The layout, once in `app_paths_init`: `--data DIR` > portable > installed (a shown, not hidden window:
  Documents\Piconet and %LOCALAPPDATA%\Piconet; XDG on Linux) > none. Hidden or headless runs get no folders unless
  `PICONET_DOCUMENTS` and `PICONET_LOCALAPPDATA` point at throwaway roots. Portable (`app_paths_portable`, any window,
  hidden too: everything by the usual names in the copy's own folder, settings.json, Cache, Logs, recomp-user there):
  `portable.txt` beside the program (its folder; never updated); Velopack's portable zip, the program in `current`
  with `.portable` beside it (the zip's folder, beside `current`, which every update replaces; updated as installed;
  a 0.6.x portable launcher's `data` there is `app_paths_launcher_data`, taken over at the first start); Linux, an
  AppImage with the runtime's `NAME.AppImage.home` folder beside it (`$APPIMAGE`, the program inside `$APPDIR`): that
  folder, with XDG_CONFIG/CACHE/DATA/STATE_HOME pointed inside it for the other libraries (the runtime sets HOME there
  when it mounts; not in extract-and-run). Options > Storage and About show the layout (Layout: Installed, Portable,
  Data folder).
- Paths are in the system's narrow encoding: `app_path_from_utf8` in, `app_path_to_utf8` out (Aurora's screenshot). On
  Windows that encoding is UTF-8 (the manifest `app/piconet-native.manifest`, `activeCodePage`, Windows 10 1903+), so
  non-ASCII user names stay whole (README "A player's start").
- Screenshots: F12 on the shown window writes `Piconet YYYY-MM-DD HH.MM.SS.png` (`" (2)"` in the same second) through
  `gfx_screenshot` (`gfx.md` "Captures"); never hidden, where tests use `APP_TEST_SCREENSHOT_AT=FRAME`. Log:
  `screenshot N: F12 at frame F: PATH`, `screenshot N: saved PATH`; `app_screenshot_saved` for the menu. An Aurora
  without `AURORA_FEATURE_SCREENSHOT`: the key does nothing, one line.
- The lobby link's files (named in app_main.c, handed to the link: `app_lobby_set_emblem_files`): the emblems' disk
  cache `CACHE/emblems/emblems.slots` (one file of 1024 slots) and the hide list `PROGRAM/hidden-emblems.txt`; settings.json `playerKey`
  (the player's key for the server's tag, `app_settings_player_key`).
- Moving a folder: `app_paths_move.c` (`app_move_start`, `app_move_now`): copy, read back, compare, remove; links never
  entered, copied or removed. `app_copy_now`: the same copy with nothing removed (the first start's take-over).
  Refusals (`app_move_check`, asked by `job_make` and by a menu before it writes a choice), each by `app_path_lies_in`
  (text, or resolved: a link, junction, subst drive, share or 8.3 name of a folder is that folder): the folders inside
  each other, a source holding the program or settings, a destination inside the program's own folder (Velopack's
  `current`; an installed copy's whole Velopack root, which the uninstall removes; none for portable.txt or `--data`).
  The words are the owner's (2026-12-10), the folder printed as `program_home` gives it: the portable zip's
  "Updates replace everything in CURRENT. Choose a folder outside it.", an installed copy's "Uninstalling removes
  everything in ROOT. Choose a folder outside it."; an old file that is the new one under another name "FILE is already
  in the new folder. Nothing was removed." Options > STORAGE says the check's line before its question
  (menu_storage.c `refused`).
  An old file goes only when its new one is another file (`same_file`: volume serial + file index, device + inode),
  asked when a file is found there, at the check and at the remove. Test `tools/paths_move_test.c` (both platforms).
- Replacing a file: written whole beside its place, then `app_file_replace(finished, path)` (`app_paths.c`: Windows
  `MoveFileExA` REPLACE_EXISTING | WRITE_THROUGH, POSIX `rename`; on failure the old file stays and the finished one
  goes). Never `remove(path)` then `rename`: a rename that then fails (a scanner holding the new file) lost both. Test
  `tools/file_replace_test.c` (`-DOLD_WAY` shows the old form losing the file).

## Disc

- `app_disc_open` takes an ISO/GCM read in place or an extracted folder (DIR/sys, DIR/files), including a 0.6.5
  launcher's prepared folder read back as the stock disc (`disc/disc_prepared.c`). Nothing is written.
- `port/native/disc` is the launcher's disc checks in C (`disc_check.c`, `disc_image.c`, `disc_table.c`,
  `disc_folder.c`, `disc_record.cpp`, `disc_sha256.c`, pins in `DiscPins.json`). `--disc-probe P`: "usable" or why not.
- main.dol and main.rel are checked by SHA-1 (`app_boot.c`, `app_sha1.c`); main.rel comes from
  `files/enemy_line/line__.bin`, decoded and linked at its pinned place. DVD reads complete before the call returns
  (`app_dvd.c`); the disc's files stay open. Disc choice: `--disc` > settings.json `discPath` > `--disc-default`.

## Replays

- Recording is the core's (`match.record`); online races record by default, practice with settings
  `recordPractice`. Names: `ReplayFileName` (the launcher's `RecompLaunch.ReplayFileName`). Folder: `APP_PATH_REPLAYS`. List: `app_replays_list.inc` (off the game
  thread, index CACHE/replay-index-native.json; a row from the core's `ReplayInfo`, which reads a compact file's parts and
  header only, never unpacking its steps: `replay::ReadCompact`). PLAY: `app_direct.c` `app_replay_ask`, `app_core_replay_begin`.
- Playback controls are the core's scrubber and spectator: `app_replays.c` hands the bar to `menu_replaybar.c` and its
  asks back (`app_core_replay_keys`, `_click`, `_scrub`). Pad (`app_pad.c`): A pause/play, the stick scrub, L/R four
  times, D-pad racer and camera. Keys (Space, arrows, Home, End, comma, full stop, brackets) via `app_replays_key`. B,
  Esc or the right button hand back. A `.fzrp` opened with the program: `app_replays_open_file`. The log says each
  racer followed and each pointer ask.
- Buffering is the core's scrubber (`port/core/src/scrub.cpp`: the race simulated ahead and kept, packed undo log, a
  key every 128 steps, 512 MiB). The front edge runs on its own thread in its own arena (`scrub_front.cpp`,
  `fzgx/replay_front.h`; host side `app_worker.cpp` "The replay's front edge"), so a whole replay is buffered seconds
  after its first picture.
  - Only the front's thread touches its arena, log and keys. A frame copies what it published only if the copy's lock
    is free; a jump asks the thread aside between two steps (3 ms, else next frame).
  - The lock order (`scrub_front.cpp` "The lock order"): the game's thread calls the core holding the core lock
    (`app_core.cpp` CoreEntry), so the front's thread never waits for a host lock: it calls only TheHostAnyThread's
    log, page hash and packer, and what its steps' reading would ask of the host is asked at the start on the game's
    thread (the timeline's set-up, a CPU's swatch: `TimelineSetup`). The game's thread only tries the copy's lock (3
    ms at most at rest). Before 2026-11-20 a replay with CPU seats hung at its start (app/README.md "A replay with
    CPUs hung at its start").
  - Below the game's priority (Windows BELOW_NORMAL, Linux nice 5), from 4 hardware threads; below that and with
    `APP_REPLAY_FRONT=off` it runs in the game's frames (`scrub_budget.cpp`'s rule, the game thread's waits from
    `Host::ThreadClocks`).
  - Each log has its own page guard (`page_guard.h`: the game's memory's, the front arena's).
  - What a front step reaches outside its arena is a worker's (sim/README.md "A step's host data"): its own clock,
    disc directory and read buffer, the race's ARAM read only, no pad motor, no thread record. Audit:
    `APP_REPLAY_FRONT=sync` with `APP_RERUN_AUDIT_WORKER=1`.
  - A give-up (a fault in the front's arena, a game-thread host entry) ends the scrubber: the replay plays on without
    the bar, and the log says why.
  - Log: "replays: buffering: ..." once a second, "the whole replay is buffered", the core's "the front edge stands at
    step N ...". Measures: menu/README.md "Replays".
- Tests: `APP_REPLAYS_SCRIPT`, the core's `APP_REPLAY_END_QUITS`, `APP_REPLAY_SCRIPT`, `APP_REPLAY_BUFFER_STEPS`.
  Replays from every earlier build must play; the format is the core's (`sim.md`).

## Rollback worker and per-machine rollback (host side)

- `app_worker.cpp` is the core's `fzgx/rollback_worker.h` on the native host: a job's steps in an arena of their own
  (W, W2) through the thread's `ppc_mem_bias`, on that arena's sim stack. S1 ("compare", "check") on the game thread;
  S2 ("on", "async-check") on a worker thread per slot.
- What a step reaches outside the arena is the worker's own or never reached there (`sim_on_worker`); `app_audit.c`
  finds such places (Linux). A fault on W gives the job up (`OnFault` resumes at `FaultExit`); it runs on the game
  thread instead. Never a crash: it never reaches the fault reporter.
- `app_partial.cpp`: per-machine rollback (only machines a late input can change re-run), the recomp's `lanes_partial*`.
- The stop path reads only namespace statics (README-rollback.md). Rules and proofs: `sim.md`.

## The site table (app-sites.tsv)

- The program's few places in the game's code, in stage 0's `site-overrides.tsv` format (decomp commit, file,
  occurrence, find, replace, why), checked by `port/native/portable/sites.py`. `gen_tree.sh` appends gfx-sites.tsv's new
  rows and app-sites.tsv to a copy of the portable table, then runs `sim/gen_tree.sh --presentation`, printing the app
  row count.
- Kinds: host hooks (`app_mode_hook` in `fn_1_ECC`, `app_step_site` in `fn_1_37AA8`, `app_gx_ready` after `GXInit`,
  music, views) and fixes for what the generator gets wrong (arity, returns, `%s` arguments, va_list, switch indexes).
  A change to what the game does is a row here, in site-overrides.tsv or simset.py, with its why.

## ABI rules (Windows)

- `tools/winabi.py` rewrites every program unit's Windows IR so the program's functions, direct calls and calls through
  pointers use SysV (`x86_64_sysvcc`), as on Linux. Windows' convention stays for main, variadic definitions, functions
  handed to the host (atexit, exception handlers), memcpy/ldexp-style names, host functions, and pointers marked
  `SIM_HOSTCALL` (`sim/sim_os.h`, `__vectorcall` as a mark). `README-windows.md` "Calls".
- Never hand our function to a C library callback (qsort, bsearch): the call can reach the CRT's, which calls the
  comparator with Windows' convention (it crashed every Windows run once). Write the loop.
- A C++ host unit (outside winabi) keeps Windows' convention: never store its function's address in a hook pointer of
  a program unit; wrap it in a C function. Host units call program functions through `APP_PROGRAM_ABI` /
  `APP_PATHS_ABI` (`sysv_abi`). A Windows-only program function stored in a hook: `SIM_PROGCALL` on it and the pointer.
- A unit's statics are keyed by (unit, name), never by name alone (the build's rule, render1-vk146): `winabi.py table`
  holds only external functions; each unit's `patch` takes its statics' rows and conventions from its own signatures
  (`local_rows`: Windows' when variadic or handed to code outside the program, else SysV's). Two units may each have a
  `static say(...)` and a `static void say(void)`; neither touches the other. Keyed by name (before), the first unit's
  static was every unit's: app_padowner.c's `static void said(void)` gave app_races.c's variadic `said(...)` SysV's
  convention, its va_list was read the wrong way and every race crashed in vsnprintf ~90 frames in, with nothing failing
  at build time. External names stay keyed by name (one function a name in the link: the first in the table's order,
  the stand-ins last); if two units define one external name, one variadic and one not, `winabi.py table` FAILS THE
  BUILD naming both definitions.
- An OS callback (window procedure, thread procedure) keeps Windows' convention only where winabi sees its address
  handed out (`app_window.c` `window_proc`, `CALLBACK`; `CreateThread`'s `WINAPI`). Check it on Windows.
- `entry_cpu.c` is named outside the `app_*.c` glob on purpose: winabi takes every `app_*.c` function as SysV, and the
  entry unit is not rewritten (it crashed on Windows as `app_cpu.c`).
- Linking: `lld-link /force:multiple` (stand-ins last), fixed base 0x400000, non-PIE (`build-win.sh` header). The tree
  compiles for `x86_64-pc-windows-itanium` (arguments left to right, as Linux); host units windows-msvc.

## Discord status

- Options (ONLINE) "Discord status" is `showOnDiscord` (`app_settings` `show_on_discord`): `app_presence_setting`
  (from `apply_now`) clears the card at once when it goes off (an empty card: the link sends the activity cleared and
  stays connected) and starts the link when the start had it off. A race from the menu: Practice "Practising", a
  Solo race "Racing solo" + the course (`app_direct_race_is_practice`).
- `app_presence.c/.h`: the launcher's presence (Presence.cs, DiscordPresence.cs, DiscordLink.cs) in C, read only:
  `app_core_menu_race`/`_replay`, the board's snapshot (`app_lobby_board_reader`, `SIM_HOSTCALL`), `app_lobby_view`, the
  race block's course. `app_presence_frame` after `app_lobby_frame`; every 250 ms the card is made, handed to the link
  when changed. Words are PresenceWords' word for word.
- The link (own thread): Discord's local RPC as Lachee's library speaks it on `\\.\pipe\discord-ipc-0..9` or the
  `discord-ipc-N` socket (XDG_RUNTIME_DIR, TMPDIR, TMP, TEMP, /tmp, their Flatpak and Snap folders). One card per 5 s at
  most; retries 1 s .. 15 s; cleared at exit (atexit, 0.5 s). The log says each connection change; the player is told
  nothing.
- On only for a player's start (shown, not hidden by the start's switches: `app_start_hidden_env`) with settings.json
  `showOnDiscord` (true by default). Off in hidden
  or headless runs unless `PICONET_DISCORD_PIPE=NAME` names a test endpoint (a `discord-ipc-` name is refused);
  `PICONET_DISCORD_GAP_MS` the gap. Tests: `tools/presence-test.sh BUILD OUT` against `tools/presence_fake.c` (also built for Windows: `winfake`).

## Piconet TV

The program as the stream's unattended watcher (the owner's 11-10 design, `mode-notes/piconet-tv.md`): an OBS scene
captures its window and the overlay pages (`f-zero-tv/overlay`) read its state file. A player's start (shown window,
sound, the menu's parts) with the menu's pages never shown (`app_tv.c/.h`):

```
piconet-native --data TVDIR --tv wss://SERVER/ws --tv-key-file KEYFILE --tv-state STATE.json [--tv-names off] [--tv-director leader]
               [--tv-map off|game] [--tv-tags off|on] [--tv-feed-port N]
```

- `--tv URL`: the server; the link (`net_lobby.cpp`, `lobby_session.cpp`) says hello with `broadcast` = the key and takes
  the server's broadcaster seat (`broadcastSeat`: outside every lobby's members, Quick Play only; piconet-service
  `Coordinator.Broadcast.cs`). The key: `--tv-key-file` (its first line), else `PICONET_TV_KEY` (latched at the
  process's entry and taken out of its environment, as `PICONET_DRIVER_KEY`: `entry_cpu.c secrets_take`). Never logged,
  never in the state file. No key: no start.
- `--data TVDIR`: the TV's own folder (settings.json with `discPath`, logs, caches; no `--disc` or `--disc-default`:
  a word that says what a start runs makes it a test's, with no window), so that a player's copy on the same machine is not
  the one program per data folder (`app_open.h`) and updates are off (`--data`; the TV turns them off itself too).
- Every Quick Play race of the seat's lobby is watched: the server's `watchStart` (one per race, a catch-up when the
  race runs already) is held for the game at the demo's next title request (`app_direct.c online_ask`); the launch
  text carries `match.director` (`auto` by default: `fzgx/spectator.h Director`), and the observer's parts are drawn
  over it (`app_replays.c`, `app_core_watch`). The race's end is the game's (the owner's 12-02 words: no result
  screen on the TV): at the moment the race ends by its mode's own rule (`layout::END_OVER`, the game's race-over test;
  the moment the game would show its result screens) the feed says `status` "over", the state file is written at once
  with `intermission`, `next.stage` "results" and the results (`intermission` for 20 s even when the lobby went
  with the race), and the game hands back that frame (`watchOver`, `app_lobby_race_stop` 2): the demo race behind
  the overlay's results page, no result screen of the game's ever drawn. The sound (the owner, 12-03: "Piconet TV
  should mute the game audio when the results screen shows up. Crossfade works."): from that frame (and from the frame
  a watched race is left or lost) the race's whole sound, engines, effects, voices and the results music its player
  starts there, goes out over `TV_END_S` (1.5 s) through the program's output level and is held out under every page
  (`app_sound.c app_sound_fade_hold`: the way back's and the demo's fades asked meanwhile only noted), while the bag's
  next track comes in on a host deck over the same 1.5 s (`app_music.c` "Piconet TV's race's end"). The next race
  shown ends the hold: its sound in over `TV_RACE_IN_S` (0.5 s) as the bag falls (0.25 s, a race alone). The driver's
  state shows it (`sound.game_out`, `game_level`, `game_held`; a test opens the device at gain 0, `APP_SOUND_OPEN_MUTED`,
  or the levels are the silent control step's: `driver/PROTOCOL.md`). The fade steps with the game's lists, so it lasts
  1.5 s of the game's frames: a long frame of the hand-back makes it longer on the clock (1.8 s measured, rel-075). The
  log's "the game's sound is out (level 0)" line names the frame. A race whose end the game never sees
  (joined too late) still goes back when its relay says over, 8 s later at most. A race the game left while the lobby
  still races it is started again 2, 4, 8 s later (three times a race); one that ended in the game never is.
- The state file (`net/tv_state.h`): the overlay's `state.json` version 1, `writtenAt` Unix ms, phases `starting`
  (the picture not ready), `waiting` (no lobby), `intermission` (a lobby between races: `next` the vote, the draw, the
  machines, the start), `race` (a race shown), `offline` (the program's end); `music` {title, kind} the TV's own track
  heard between races (none over a race). `race` also has the mode's `badge` and `about` (its vote card), `progress`
  and `lengthMs` (the server's view of the race, `RaceView.progress`; "laps" from the game when the server has none),
  `lives` (the lives a racer starts with) and `live` (the feed's "field", every row's name and machine). The results
  of a race the game saw end are the game's at that moment (`net_lobby.cpp TvEnd`): its order, the mode's columns
  (`heads`, row `cells`), `followed`; a lap race's racers still racing are `running` and `results.final` false, their
  finishes taken from the server's live report until the lobby's race is over (then final; the rest `dnf`). A race the
  game did not see end: its last live snapshot. `--tv-names off`: machine names only; CPU seats never named. Written
  whole (`.tmp` and a rename) at once at any change but the live numbers, else once a second; a refused rename is
  tried again next frame, never waited on.
- The clean picture (the owner's 12-02 words: the race's numbers are the overlay's): over a watched race the game draws
  no HUD of its own (`app_hud.c` APP_HUD_TV, `h.shown` 0: timer, lap, speed, energy, place, faces, banners, the mode's
  HUD parts) and none of the observer's (`spectator_frame.cpp`: the spectator view Clean: no standings tower, racer
  card, camera label, music chip; `Host::TvPicture`), no course map (`minimap_frame.cpp`), no name or mode tag over the
  machines and no place icons over them (`clean_picture.cpp`). Two words bring parts back for the owner's choice:
  `--tv-map game` our course map, top right (`app_minimap.inc` Place: 300 px at 1080, 24 px from the edges);
  `--tv-tags on` the tags over the machines (the place icons, our name and mode tags: `app/app_tags.h`). Neither changes a step: the race stays exact.
- 60 pictures a second, always (the owner's 12-02 question, "it's not trying to run spectator at 240 fps right?"): the
  stream is 60, so a TV's settings read high refresh Off whatever `auroraHighRefresh` says (`app_core.cpp`
  SettingsOf, the one place the setting is read) and its window readies no high refresh (`s_hfr_ready`): no run ahead,
  no redraw, no pictures between, whatever the screen's rate. Log: `Piconet TV: 60 pictures a second`. Test:
  `test_tv_race.py::test_crown_sixty` (settings "Up to 240", `APP_TEST_SCREEN_HZ=240`: the presents' `[vk-pace]` lines
  600 a 10 s, 0 between).
- The live feed (`net/tv_feed.h/.cpp`; the overlay's README "The live feed"): server-sent events on
  `http://127.0.0.1:PORT/feed` (`--tv-feed-port`, default 47920, 0 none; loopback only, 16 pages at most), `car` (the
  followed racer) every displayed frame of a watched race, `field` (everyone) 10 a second and at once when the order,
  a lap, a racer's state, the followed racer or the status changes, a `: idle` comment every 3 s otherwise. The race's
  numbers are the core's (`port/core/src/tv_show.cpp TvFrame`, `Host::ShowTv`), mode-neutral, from the mode's package:
  places (`places` false where RANK is hidden), the board's seat lines as `heads`/`cells` (show_score or the distance
  first, Points where the mode awards), its global lines as `figures`, the TIMER part's clock and its board label, the
  finish limit after the winner, `racersIn` (a race with no laps), lives (show_number), WARNING and DISTANCE for the
  followed racer, the tag as row `mark`. The feed's thread (`piconet-tvfeed`) sleeps on its sockets with nobody
  connected; the game's thread only copies the numbers and, with a page connected, queues a message with a try-lock;
  a page that does not read is dropped at 512 KiB waiting. Only a TV's start opens the socket. Log: `tv feed: ...`,
  `fzgx: tv: ...` (the first numbers told, the race's end with its order).
- The music (the owner's 12-02 words; `app_music.c` "Piconet TV's music"): while no race is shown (starting, waiting,
  intermission, and from a watched race's hand-back on: `app_alone() == 3`) the music engine's source is `@tv`, never
  the demo's choice: a shuffle bag of the catalogue's course themes (the 2 classics with them), pilots' themes and
  story tracks, less the themes' final-lap parts (`app_music_is_part2`: the game's own fn_1_A2210 table), never
  `MM_MENUS` (60 tracks: 14, 41, 5). A pass plays every track once in a drawn order (`shuffle_names`, the playlist
  Shuffle's); the next pass's first is never the last played. A track counts as played when it starts on a deck (one
  a race cuts short is not heard again that pass). Each plays its loop `TV_LOOPS` (2) times, then crossfades over
  `CROSS_S` (4 s); the bag fades in over `TV_IN_S` (2 s) at the start and after a race. The demo races leave their
  music out (`sim_demo_music_pick`) and the game's music voices are out of the mix under the bag, the menu's race's whole
  sound out from the bag's first start (`app_sound_fade_hold`, as after a watched race; decksrc-1); `menu.c` runs the
  demo's hand-over (`sim_demo_music_switch`) for the TV, which has no page. A race shown plays its own music (the
  game's: the intro's course_view, the course's theme, its final lap, the results' goal): at its first frame
  (`app_music_race_alone`) the decks fall over 0.25 s. The pass and its place are written at each track's start to
  `tv-music-bag.txt` in the TV's folder and read at the next start, so the planned restart goes on with the same pass
  (a file of another list or version: a new pass, said). Log: `music: Piconet TV: pass N ...` (the order, ten a
  line), `... NAME (TITLE, GROUP) is track K of N of pass P`; state file `music` {title, kind}; driver state
  `sound.host_track`. `--tv-music-test-seconds S` (a test's) cuts each track to S seconds. Test:
  `driver/tests/tree/test_tv_music.py` (a whole pass in the waiting phase; a bot's race and the bag after it).
- Between races nothing is drawn (the owner's 12-03 words, "don't start a demo race in the background": decksrc-1): while
  no race of the lobby is shown (`app_core.cpp` TvBetweenRaces, app_core_online_shown's rule) the menu's race runs on as
  ever (its sound lists, course switches, world changes and hand-overs) but each frame is a DRAW_SKIP frame's
  (`app_present_draw` / `app_present_skip`: the draw half, DrawOrdSys, the screen effects, sprites and depth read-back
  left out) with its copy to the display kept (an empty picture: black), so every frame is shown, paced and heard and
  the window presents at 60 for OBS; no motion blur post (`gfx_frame_blank`). A watched race draws from its first
  shown frame (its first post a cut). Log: `Piconet TV: no race watched: the menu's race runs undrawn ...` / `... a
  race watched: drawn`.
- Nothing waits on a person: no title, no pages, no update (`app_update.c`), no Discord status (`app_presence.c`); a
  focus loss only drops held keys. The link reconnects by itself (`lobby_session.cpp`'s backoff).
- What the stream never shows (`menu_tv`, `app_tv_on`): no told line or notice banner (`menu_told.c`: "Lost the
  connection to the server" is the overlay's offline page's to say), no chat (`menu_social.c`), no pad note
  (`menu_ctl.c`), no "Screenshot saved", no results clock (A), no pointer (`app_window*.c`: hidden while the TV runs),
  no result screen, no Now Playing chip in any phase (`menu_nowplaying.c`, the owner's 12-02 rule: not over a race,
  the demo race, a load or a track's change; the track's name is the state file's `music`), and no HUD at all (`app_hud.c` APP_HUD_TV: between races none of the demo's racer, over a watched
  race the clean picture above). `--tv-names off` takes every player seat's name out of the watched race's match start
  (`app_core.cpp` TvNamesOut; CPU seats keep "CPU") and out of the feed and the state file. The names are the data
  window's, which no step reads (`port/core/src/clean_picture.h`): the race stays exact.
- The restart point (a long run's memory, until the game's per-race growth is fixed): `--tv-restart-mib N` (default
  3072; Windows the private commit, Linux the resident set, as the races' lines say "the process holds") and
  `--tv-restart-hours H` (default 12), 0 off. Past either, the program ends at the next quiet point
  (`net_lobby.h app_lobby_tv_quiet`: no race in the game, held or due again, and none about to start: no lobby, a lobby
  gathering with no countdown, or a course vote with 10 s or more left; never a race or its results; back-to-back races
  with quick votes leave none, so once a whole race has been watched since it came due, any moment between two races,
  the TV then joining the next race running) with exit code 75
  (`APP_TV_RESTART_EXIT`, which wins over a watched race's core code), its reason and point in the log ("RESTART NOW"),
  the state file's last write `starting` (not `offline`). The start script (the Linux PC's `tv-start.sh`) starts it
  again at once on 75, with no pause. Why those defaults: a fresh TV holds about 0.65 GiB and grows about 25 MiB a race,
  so 3 GiB is about 100 races (5 hours of back-to-back Quick Play), far under the test PC's 14 GiB with OBS beside it;
  12 hours is one restart a day's stream at most, in a quiet moment.
- The players' notice (a player's game; the owner's 12-01 decisions): the server's welcome names the channel
  (`broadcast`, "twitch.tv/piconet_fz": `menu_online_view.broadcast_channel`). While the server says the TV watches
  the player's lobby (its state's `broadcast`; a Quick Play lobby only, never a custom one: `broadcast_live`), the
  lobby's plate carries a red dot breathing over 1.8 s and LIVE ON PICONET TV at its head line's right, beside the
  clock (`menu_lobby.c` ml_live_light; tree id `lobby/status/live`). It takes no press in this version. Quick Play
  itself says nothing (a line under its hero card was removed the same day: the owner found it awkward and
  unnecessary). Test:
  `driver/tests/tree/test_tv_notice.py` (a test server with the test broadcaster key, a second game as the TV).
- The racers' names (the owner's 12-05 stream: "showing CPUs with player names"): a seat's name is the one its race's
  start gives it (a seat with a `playerId`), nothing else; a CPU's seat has none in the feed's rows, the state file's
  `race.live` and `results` rows and the data window (no name tag). Each race's are set at its start
  (`net_lobby.cpp` TvSeatRow, `tv_feed_begin`/`tv_feed_name`; the core's names from the race's own match,
  `files_match.cpp`). A seat whose player left mid-race (the relay's "AI drives") keeps the player's name on the rows,
  today's rule. The fault was the overlay's: its race page (one load for the whole stream with `?auto=1`) kept every
  id's last name across races, so a seat that was a player's and is a CPU's in a later race showed that player's name;
  the page now names a racer by the row it draws alone (f-zero-tv `fix/tv-names`). Test:
  `driver/tests/tree/test_tv_names.py` (two races, four players then two, one leaving mid-race; every name the TV
  gives a seat against the server's record; with `TV_NAMES_OVERLAY` and `TV_NAMES_CHROME`, the overlay's race page fed
  the recording in one load: f-zero-tv `overlay/tools/replay.mjs`).

## Updates and the package

- The package: `tools/package.sh BUILD OUT` (Velopack's `vpk "[win]" pack`; `Piconet.exe`, the `DLLS`, Velopack's
  library, fonts, the two seeds, LICENSE and notices; pdbs beside, never in; Setup.exe, the full package and the
  portable zip `PACKID-CHANNEL-Portable.zip` (`.portable`, Update.exe and the stub `Piconet.exe` beside `current`;
  checked: the portable layout app_paths.c knows); throwaway pack id `Piconet.Test` and channel `test-native` unless
  named; the icon `app/piconet.ico` unless `--icon`; no upload step). The real ones are the launcher's `Piconet.Launcher` / `beta`, so an installed 0.6.x launcher
  updates into the program (its first jump is the delta from 0.6.5 that release.sh's `--from` makes, 99.6% of the full
  package: the launcher's Velopack takes a delta whenever its own full package is in `ROOT\packages` and the deltas
  sum to no more than the full package; README "The rehearsal"). `--from DIR` (the version before: an earlier OUT or
  a release's feed folder) makes the delta package from that version too, lists both versions in the feed file, and
  stops if no delta came out; it says the delta's size beside the full package's (a one-landing change: 1.4 MB
  against 88.8 MB). A release uploads the feed file, the full package and the delta.
- Before a release, on the build to be released: the whole smoke test, `SMOKE_FULL=1 tools/smoke-gate.sh EXE` (every
  page, every course, a lap, and a race of a lobby on a local server; 9-11 minutes), EXE the stage's program
  (`OUT/build/piconet-native.exe`): its games run that folder's own renderer and seed; its server is `TREE_SERVICE`'s
  (default the release's server candidate: `handbook/driver.md` "The smoke test"). A landing's gate runs only its boot
  and lap parts.
- The release's files are made ONE way, `tools/release-stage.sh build win|linux DIR` (release.sh `--build`, and
  `--linux build`): from the clean tree at its HEAD, the program (build-fast.sh) AND the renderer
  (`render/build-win.sh`; `tools/build-aurora-linux.sh`, in a build folder of the worktree's own beside it,
  `release-render-WT/`; one CMake configured for another tree is refused), the seed the tree's
  (`render/backends/aurora/seed/fzr_imm_seed.bin`), and from `--runtime` (menu-dev's newest build by default) ONLY the
  third-party libraries (SDL, libpng, zlib, the Visual C++ ones), Velopack's from its own folder, the fonts; the
  protocol's headers from `PROTOCOL_GENERATED`, else the tree's own `external/protocol`, else native-dev/runner's, each
  only at the commit's pin (else refused: set `PROTOCOL_GENERATED` to a checkout at the pin); then
  `DIR/STAGED_FROM`: the commit and every file's MD5, "built" or "runtime". `release-stage.sh check SYSTEM DIR COMMIT`
  refuses a folder whose manifest is missing or names another commit, a file whose MD5 is not the manifest's (another
  build's renderer dropped in), a renderer, seed or program listed as a runtime file, a program stamp that is not the
  commit's with no "+changes", a seed that is not the commit's (git show). The renderer carries no stamp of its own;
  the manifest written by the step that built it is its stamp.
- The release: `tools/release.sh VERSION` (its header is the full rule): build (`--build`; or `--build-dir DIR`, a stage
  release-stage.sh made: a menu-dev build folder has no manifest and is refused), package (package.sh with
  `Piconet.Launcher` / `beta`, `--from` the earlier feed folder; the stage checked before it is packaged and the
  package's files checked against the stage's manifest, kept as `OUT/staged-from-win.txt`, in every later run), then
  three publish steps, each only with its own flag: `--upload-feed` (`gh release create --draft` with the files named:
  a draft release vVERSION on piconet-live/piconet-native, the home, the repository `UPDATE_FEED` reads; with
  `--linux` the Linux files in the same release), `--github-release` (gh: the draft made the latest release, text
  `--notes FILE`), `--update-site` (`--site DIR`: src/data/release.json and the notes page written, not committed or
  deployed). Without a flag it is a dry run that prints every command and file (size, SHA-256, destination). Linux
  (`--linux DIR`, a Linux stage release-stage.sh made, or `--linux build`; `--linux-from` the earlier Linux feed or
  `--linux-first-release`): package-linux.sh into OUT/pkg-linux with the same pack id, the Linux channel
  `CHANNEL-linux` (beta-linux: a feed file is one channel's, and one channel would give both systems' full packages
  one name) and the download name `Piconet-linux-x86_64.AppImage`; uploaded: that AppImage,
  `Piconet.Launcher-VERSION-beta-linux-full.nupkg` (and the delta), `releases.beta-linux.json`. An installed AppImage
  reads `UPDATE_FEED/releases.beta-linux.json` (its channel is in its sq.version). The dry run lists both feeds and
  refuses two files of one name. THE CHECKS are one function for the dry run and the publish: what is released
  (`--from` or `--first-release`, `--linux-from` or `--linux-first-release`, a version not newer than the earlier
  feeds', the files' stamps, the notes' placeholders) is refused in every run, the dry run before anything is built;
  the publish's own (a changed tree, a HEAD that is not `--commit`, an APP_VERSION that is not VERSION, no package,
  the package's notes not this publish's, `--github-release` without `--notes`, `--update-site` without `--site`) is
  refused by a publish step before any network call, and a dry run says each one ("a publish now would refuse").
  Then the live feed (the home's: "not found" taken for 0.7.0 alone, its first). The notes: the text the script makes
  (`OUT/notes.md`: the package's notes, the GitHub text, the site's page; the owner's file is never edited) has
  `build ?` filled with the commit's 7-character stamp and `date ?` with the run's date ("## Version 0.7.0 · build
  f23bb74 (29 November 2026)", as 0.6.5's heading); any other lone `?` is refused; a publish on another day than its
  package's is refused (package again into a new `--out`, `--build-dir` the old stage). Every network call is its
  `net()`, the repository its argument (`RELEASE_FAKE_NET=1` prints instead; `RELEASE_FAKE_FEEDS=DIR` gives the
  fake's live feeds); the token is read there from `~/.config/fzgx/github-token-classic`. Unsigned. Its test:
  `tools/release-test.sh DIR` (a new folder; a clean tree): the plans and refusals through the fake network only.
  The 0.6.5 -> 0.7.0 delta made by `--from` the 0.6.5 feed is 99.5% of the full package (launcher and program share
  nothing).
- **The bridge** (the owner, 2026-11-29: "Yes, we will be doing a bridge. And releasing this as piconet-native."). The
  home of every release is piconet-live/piconet-native (`UPDATE_FEED`, the site's links, the live-feed check). The
  0.6.5 launcher looks only at piconet-live/piconet-launcher's latest release (built into every 0.6.x copy), so
  `release.sh 0.7.0 --from <the 0.6.5 feed> --bridge-launcher` ALSO puts v0.7.0 there, marked latest: the Windows
  feed's files alone (releases.beta.json, the full package, the delta from 0.6.5), the home's text with the first line
  "Piconet has moved to github.com/piconet-live/piconet-native"; never Setup, the zip or a Linux file (Linux had no
  0.6.x). The order: the home's draft, the bridge's draft, the home published, its address read back (it must list
  0.7.0, else the bridge waits and the command is said), the bridge published. Refused: without `--from` (unless
  `--bridge-without-delta`: every 0.6.5 player then downloads the full package), a version not newer than `--from`'s or
  piconet-launcher's newest (or `--from`'s newest not piconet-launcher's), any version but 0.7.0 (one-time: unless
  `--bridge-again`). Pack id `Piconet.Launcher` and channel `beta` stay (a 0.6.5 copy knows its update by them). By
  hand, the owner's: create and push piconet-native; add the Discord release hook to it; publish (the order above);
  the 0.6.5 entry in the server's refused.lines; archive piconet-launcher (and piconet-runner) a few days later (an
  archived repository takes no release). Until piconet-native has a release a 0.7.0 copy's look is answered 404:
  `updates: the look found no answer (...404...); tried again later`, Options "Couldn't check", no box, the next look
  in 2 hours (or after a race, 30 minutes on).
- Velopack's C library: `velopack_libc.dll` beside the program (velopack_libc 1.2.161 as released, in
  `~/projects/velopack-libc/1.2.161`: its README has the source and SHA-256; `VELOPACK_LIBC` in tools/fastbuild.py
  and land-lib.sh). The program links its import library with a delay-loaded import: nothing of it loads at the
  start, the updates' thread loads it by its full path, and a folder without it runs with its updates off. Landings,
  wincheck's run folders and package.sh take the DLL from that folder, never from a runtime folder (the header the
  program compiled against and the DLL are one version). Linux: `lib/velopack_libc_linux_x64_gnu.so` of the same
  release, shipped as `usr/bin/velopack_libc.so` by package-linux.sh, opened by dlopen on the updates' thread.
- The program's libraries: `tools/imports-check.sh DIR` reads every .exe/.dll import table of a program folder: each
  name must be a file of the folder or part of Windows 10+ (API sets and its list of system libraries); the Visual
  C++ runtime's libraries count as neither and must be in the folder. land.sh runs it on every staged build,
  package.sh on what it packs (a failure stops both). The runtime's libraries shipped: the four in land-lib.sh `DLLS`
  and `VC_DLLS` (`MSVCP140_2.dll`, which aurora-present.dll imports), each taken at a landing from the runtime folder
  or else from Microsoft's redistributable folder on this PC (`VC_REDIST`, the folder the four came from; never
  System32). The package names NO prerequisite (no `vpk --framework vcredist143-x64` since 2026-11-20): the program
  loads the runtime only from beside itself, and a declared prerequisite makes Setup and every `Update.exe apply`
  check for the installed runtime and install it when missing (administrator rights; the program's apply is
  `--silent`). imports-check.sh is what keeps this safe. Libraries loaded by name while running (Dawn: d3d12,
  d3d11, d3dcompiler_47, vulkan-1; SDL's probes) are Windows' or optional and not in any table.
- The kind of copy (`app_install.c` `app_install_of`): installed = Velopack's layout (`current\<program>`,
  `..\Update.exe`, `current\sq.version` with id, version, channel); `.portable` above = Velopack's portable zip;
  Linux: AppImage = Velopack's AppImage as its Linux locator reads it (the program in `$APPDIR/usr/bin` with `UpdateNix`
  and `sq.version` beside it, `$APPIMAGE` the file; packages in `/var/tmp/velopack/ID/packages`; a file named
  `*.AppImage` is one too; an AppDir run without its runtime is dev); portable.txt = a portable copy; else dev.
  Velopack's places (`current`, `update_exe`, `packages`, `manifest`) are app_install's, the updater only reads them;
  `app_install_launch` is what the desktop starts (an AppImage copy's AppImage file).
- Velopack's hooks: `app_install_hook`, main's first call: `--veloapp-install/-updated/-obsolete/-uninstall V` answered
  with no window, log or folder, exit 0. A portable copy's hooks register nothing (only Options > Storage > File
  types, `app_install_types_claim`, the player's word). Install and updated register `.fzrp` (`Piconet.Replay`, the launcher's) and
  `.fzmode` (`Piconet.Mode`) in HKCU\Software\Classes with ReplayFileType.cs's values and ownership rule; updated
  removes nothing (the 0.6.x launcher's stub is `ROOT\Piconet Launcher.exe`, vpk's name after the pack's title, and
  stays: "Known open"; the removal of a `ROOT\Launcher.App.exe` no install ever had was dead code, deleted in
  native/r070-fix-a); uninstall releases this program's. The store is one
  interface, two forms of values (the registry's; Linux's XDG form), three bodies (the registry, the player's XDG
  folders, a table); `PICONET_TEST_CLASSES=FILE` makes it a file (tests never write the registry or the XDG folders).
  Unit test: `tools/install_types_test.c` (both forms, the AppImage kind, the XDG body in its own profile folder).
- Linux's file types (the XDG form): `data/applications/piconet.desktop` (Exec the AppImage file `%f`, Icon piconet, the
  two MIME types), `data/mime/packages/piconet.xml` (`application/x-piconet-replay` *.fzrp "Piconet replay",
  `application/x-piconet-mode` *.fzmode "Piconet game mode"), `config/mimeapps.list` [Default Applications] lines (only
  ours touched), the icon `data/icons/hicolor/256x256/apps/piconet.png` with the .desktop file; then
  `update-mime-database` and `update-desktop-database` of those folders (on PATH, never installed; a thread of their
  own at a start). One registration for both types (one .desktop file): its Exec is the owner; the same ownership rule
  (an AppImage as an installed copy). Velopack runs no hooks for an AppImage, so `app_install_start` (main, after the
  paths) claims them at an AppImage copy's start: a player's start, or a test's profile (then into
  `PICONET_LOCALAPPDATA/data` and `/config`); never under WSL outside a test (its desktop puts .desktop files on Windows'
  Start menu). A program path with `"` `` ` `` `$` `\` `%` or a control character is not written (said).
- The updater: `app_update.c` (one call in `app_frame`, after `app_presence_frame`): on only in a Velopack layout (its
  portable zip too; an AppImage on Linux, with its portable home too) in a player's start (not hidden by the start's
  switches, `app_start_hidden_env`: until native/r070-fix-a the live `AURORA_HIDDEN_WINDOW`, Aurora's own, turned it
  off in every Windows start), never `--data`, portable.txt (also one put inside Velopack's `current`: until modeloss-1,
  2026-12-10, that copy was updated and every file of the player's, kept in `current`, went with each apply) or a dev
  copy, never while a folder of the player's (the user files' root, any kind's, the Disc folder, settings.json's, the
  controllers') or the settings' `discPath` is inside `current`, which Velopack replaces whole (`app_update.c`
  `players_files_in` over `app_paths_kept_in`: asked at the decision and again in `hand_over` before every apply, as
  Options > Storage may name such a folder later). "Inside" is `app_path_lies_in`: as text (absolute, Windows' letter
  case and either separator, a whole name: `current2` is not `current`) or as the system resolves both (a junction, a
  link, an 8.3 short name; the nearest folder that exists, resolved, and the rest after it); either counts. The caches
  and the logs are not asked (made again). Tests `tools/paths_portable_test.c`, `tools/paths_inside_test.c` (both
  platforms; build lines at their tops), never without
  Velopack's library beside the program (`velopack_libc.dll`; Linux `velopack_libc.so`, loaded by dlopen, its calls by
  name: `net_update.cpp` `Load`). Linux: the apply is the library's `UpdateNix apply` (it replaces the AppImage file).
  Feed: `UPDATE_FEED` (piconet-native's GitHub releases/latest/download: "The bridge" above), `releases.CHANNEL.json`. Looks with
  `autoUpdate` on (app_settings `auto_update`, default on): at the start, every 2 h (+ up to 5 min), after a
  race/practice/replay/lobby if the last look is over 30 min old; never while one runs (`app_core_menu_race`, a
  lobby), and a download is held then (inside the library's download call, in our fetch) and goes on from its part
  after. Velopack's library (`net/net_update.cpp`, plain C calls for app_update.c) decides and does the rest: the
  newest version; the DELTA packages from this copy's version when the feed lists them and this copy's own full
  package is in `ROOT\packages` (Setup and every update leave it there), else the full package; the new full package
  built from the deltas by `ROOT\Update.exe patch` (its files equal the feed's full package's; the archive is zipped
  again, so its own sum differs); a damaged delta falls back to the full package; a full package is checked against
  the feed's SHA-256; the package waiting from an earlier run. The files come through `net/net_feed.cpp` (libcurl,
  Schannel; a custom source of the library, whose own HTTP client is not used): only plain package names, a part
  resumed by range, a refused part removed so the next look starts clean. At the player's end (`app_window_closed`)
  with `autoUpdate` on the library hands the package to `Update.exe` (`apply --waitPid`, silent, no restart; atexit),
  unless another program runs from `current` (the crash writer alone not counted, by its PID `app_crash_writer_pid`:
  before 2026-11-20 it was, and no update was ever applied at the end; every other child counts), and never when the
  main page's CLASSIC ended it (`app_original_asked`: Classic starts from `current` as this program ends, and the
  apply would end it; the package is kept for a later end). A portable zip starts Update.exe itself with `--log` into its
  Logs (`portable_apply`). `vpkc_app_run` is NOT called (its start hooks and apply-at-start are
  not ours: app_install.h answers the hooks, main's start does not grow), so the library logs nothing: its errors
  come through `vpkc_get_last_error` into our one line a look. Quiet offline.
- Tests: `PICONET_UPDATE_FEED=folder|http://127.0.0.1:PORT` (anything else refused) turns it on in hidden runs (still
  only in a Velopack layout) and only logs the apply's command (`PICONET_UPDATE_APPLY=run` runs it: the rehearsal
  only); `PICONET_UPDATE_EVERY_S`, `PICONET_UPDATE_AFTER_PLAY_S`. Never a Setup.exe, never `Update.exe apply` (it
  runs the hooks, which write the owner's file types) except in a portable zip's throwaway copy (`.portable` beside
  `current`: Velopack writes no uninstall key or shortcuts for it, the hooks write no file types) with every user
  folder pointed into the throwaway root and `PICONET_TEST_CLASSES` set (README "Portable copies"), never anything of Velopack's against the owner's installs,
  never a real feed: hand-made layouts under a throwaway root with the package's own Squirrel.exe as `Update.exe`
  (the library starts it for `patch` alone, which reads two packages and writes one in `packages`), the run's
  LOCALAPPDATA/APPDATA/USERPROFILE/TEMP/TMP pointed into the throwaway root (USERPROFILE too: `Update.exe patch` started by
  the program logs into `%USERPROFILE%\AppData\Local\velopack`, the GPU driver its DXCache) (README "Delta updates", which has the tools; "The
  package and the updater" has the rehearsal plan for the 0.6.5 -> native jump).
- Options (GAME; `app_menu.c` `option_look`/`option_step`): "Update automatically" (`autoUpdate`, written by
  `app_settings_put`), "Check for updates" (`app_update_check_now`; its value is `app_update_state`'s stage: Checking,
  Up to date, Downloading V N%, V is ready, Couldn't check), "Restart to update" (a row only while one is ready;
  greyed "After the race." while one runs; `app_update_restart_now`, then the program closes as EXIT does). In a copy
  that does not update itself (not installed, not an AppImage) the rows are greyed and say so.
- The Linux package: `tools/package-linux.sh BUILD OUT` (standalone; release.sh --linux runs it with the release's
  pack id, channel beta-linux and `--appimage-name Piconet-linux-x86_64.AppImage`; BUILD:
  `build-fast.sh linux`'s program, `tools/build-aurora-linux.sh`'s aurora-present.so and seeds, the fonts): the
  AppDir made by hand (`AppRun`, `piconet.desktop`, `piconet.png`/`.DirIcon`; `usr/bin`: the program,
  `libaurora-present.so`, `velopack_libc.so`, the seeds, fonts; `usr/share`: the icon, the MIME package, LICENSE and
  notices), checked by `tools/imports-check-linux.sh` (every NEEDED library in usr/bin or on every desktop Linux: glibc,
  libstdc++/libgcc, libX11, zlib, xz; the floor said: glibc 2.38, GLIBCXX_3.4.32; the libraries SDL and Dawn load by
  name, libpulse, libpipewire, libasound, libvulkan, D-Bus, udev, never shipped), then Velopack's own Linux pack
  (`vpk pack`, no OS directive: a `.AppDir` taken as it is, `usr/bin/sq.version` and `UpdateNix` added, the system's
  mksquashfs, vpk's own type2 AppImage runtime: nothing fetched): `PACKID-CHANNEL.AppImage`, the full package (it holds
  the AppImage) and `releases.CHANNEL.json`; `--from` makes the delta (0.7.0 -> 0.7.1: 10 KB). Throwaway defaults
  `Piconet.Test` / `test-native-linux` (a channel of its own: the feed file is one channel's).

## Private names in shipped files (names-1, 2026-12-08)

THE RULE: nothing that leaves this PC holds the build machine's user names (the WSL user, the Windows profile, the
owner's real name) or its home path: packages, test and try builds handed on, logs or dumps sent on, files given to
anyone. Up to 0.7.50 (the first upload) every release did: Windows `Piconet.exe` and `aurora-present.dll` once each
(the linker's pdb path), Linux `piconet-native` 17-163 times (mbed TLS's `__FILE__`, include folders and strings in
the debug data) and `libaurora-present.so` ~870 times (its `-g1` debug data). 0.7.50 was replaced by a clean build on
2026-12-08. Never write such a name into the repository, a note, a commit or a test: tests plant made-up names.

- One command before a folder or file leaves this PC: `port/native/app/tools/names-scan.py PATH...` (exit 0: none;
  3: REFUSED lines, one per file: the file, the kind of name, the count; 2: a usage error). A folder for someone else
  made from a stage: `port/native/app/tools/player-folder.sh STAGE NEW` (copies the stage without its symbol files,
  manifest and logs, scans NEW whole; clean: `NEW/NAMES-CHECKED.txt`, exit 0; a hit: `NEW/NOT-FOR-PLAYERS.txt`, exit
  1). `release-stage.sh build` prints that command at its end; `trymake.sh` says its try folder (pdbs, race.win) is for
  this PC only. A log or dump sent on: scan it too (Windows logs and minidumps hold the player's own paths).
- What it looks for: the names of the user who runs it, from the environment, never from the repository: `$USER`,
  `$HOME`'s last part, the Windows profile's `%USERNAME%` and `%USERPROFILE%` (cmd.exe under WSL), git's global
  `user.name` (here the owner's real name), the lines of a list kept OUTSIDE the repository (`$PICONET_PRIVATE_NAMES`,
  else `~/.config/piconet/private-names`; one inside the repository is refused, exit 2), and the home paths ($HOME,
  `C:\Users\N`, `C:/Users/N`, and the same under WSL's `/mnt/c`). Each as UTF-8 and UTF-16LE, ASCII letters in any case. Packed files
  are opened, nested: zip/nupkg, a zip appended to a program (Setup.exe's package), an AppImage's squashfs
  (unsquashfs), gzip, xz. A delta package's patches cannot be read alone (compressed against the version before):
  listed "not opened"; applied they give the full package's files, which are scanned. It never prints a name: paths
  are printed with the home folder as `~` and any name replaced by its kind. `--where` adds each hit's place (a
  program's section: the pdb path, a source file path, debug data, a run path), `--context` the words around it
  (names masked), `--leave-out-symbols` skips `*.pdb` and `*.debug`.
- Where a release runs it (no switch skips it): `release-stage.sh check` over the stage, `pkg/pack` and the AppDir's
  `usr/bin` (symbol files left out), and `release.sh` over every file that leaves the PC (Setup, the portable zip, the
  full and delta packages, the feed files, the AppImage and the Linux packages), the dry run too: a hit is REFUSED.
- How the build keeps them out. The program's compiles (`tools/fastbuild.py` `$pfx`): `-ffile-prefix-map=$HOME=home`
  FIRST, then the worktree's `=runner` and the build folder's `=fastbuild` (clang 20 takes the LAST map that matches,
  tested). The Windows link: `/pdbaltpath:%_PDB%` (the exe names `piconet-native.pdb` alone). The renderer
  (`render/build-win.sh`, `tools/build-aurora-linux.sh`): the same maps (home, `render`, the build folder) and the
  DLL's `/PDBALTPATH:%_PDB%`. CMake keeps a build folder's first options: both scripts keep the options' digest in
  `BUILD/piconet-configure.sha256` and configure the folder again (said in their output) when it is missing or another.
  Linux ships no debug data: `release-stage.sh build linux` strips the program and the renderer (`llvm-objcopy
  --strip-debug`: code, `.symtab`, `.dynsym`, `.eh_frame` unchanged, so the fault reporter's dladdr and unwinding and
  a crash line's offsets are as before) and keeps them whole as `NAME.debug` (why: the debug data is where a build's
  absolute paths live; a library built outside these maps cannot reach a player through it).
- The kept symbol files (never uploaded, never in a package; they still hold the home path: object and library paths,
  the linker's command line): Windows `piconet-native.pdb` and `aurora-present.pdb` in the stage and in a release's
  `OUT/pkg/symbols`; Linux `piconet-native.debug` and `libaurora-present.so.debug` in the stage (`OUT/build-linux`)
  and `OUT/pkg-linux/symbols`. A Windows crash address: `cdb.exe -z EXE -y SYMBOLDIR -c "ln ADDR; q"` (cdb finds the
  pdb by its name and GUID in SYMBOLDIR; checked: `ln 0x497c13` -> `app_crash_begin+0x23` with exe and pdb in separate
  folders). A Linux one (the crash line's pc, or a `lib+` offset for the renderer):
  `llvm-addr2line -f -e piconet-native.debug ADDR` (checked: app_crash_begin+0x23 -> app_crash.c:676).
- Tests: `tools/names-scan-test.py [CLEAN...]` (made-up names planted in every kind of file it opens, the output's
  masking, `player-folder.sh`, `release-stage.sh check` on a fake stage clean and planted; each CLEAN folder scanned
  with the user's own names must pass) and `tools/release-test.sh`'s rows `refuse-names-pack`, `refuse-names-feed`,
  `names-clean-pass`.

## The sound's queue

**Not used by the program since the cut-over (sound-4, 12-06): the renderer is the one sound path ("The sound
renderer" below). The library stays in audio/ with its own tests; what follows is how the program used it.**

`audio/src/queue.c`, `nax/queue.h` (our own, written fresh by clean-fifo-1 on 2026-12-06; it replaced a port of
an emulator's queue). The way from the game's mixer to the speakers: `sound_out` (the game thread) pushes each
command list's frames (160 stereo frames at the AI's 32028.47 Hz, three or four lists at each field's end) and never
waits; SDL's stream callback (`app_sound_pull`, the device thread) pulls what the device asks for at the stream's
32000 Hz (SDL converts that to the device's own rate). One producer, one consumer, no lock. The input rate and the
push size are parameters of `nax_queue_init` (a 48 kHz mode can push 48 kHz frames).

- **Rate and latency.** The queue converts the pushed rate to the pulled one with our band-limited converter
  (`nax/resample.h`), its step trimmed by at most 0.3 % (`NAX_QUEUE_TRIM_PPM`) to hold the time from a push to the
  device's hand-off at `NAX_FIFO_BUFFER_MS` (40 ms, below; the converter's own 1.8 ms counted inside it). The depth
  is smoothed over 0.25 s; full trim at a quarter of the target off. A clock difference d leaves about d / 0.012 of the
  target off (300 ppm: 2 ms).
- **Too short / too long.** A queue under target - 1/4 target (smoothed; or a pull's under target - 1/2 target) gets
  a piece repeated; over target + 3/8 target (both) a piece cut; over 3 x the target one cut straight to the target. A
  piece is 20 ms, at most half the target.
  With the trim past half its range (the clocks may differ by more than it follows: SDL's dummy device on Windows pulls
  1.3-1.5 % under 32 kHz) the pieces start at three quarters of a piece off the target, so a piece lands a quarter
  piece short of it and never on the other mark.
  Every change of place is a 5 ms raised-cosine crossfade at the best-matching point within +-5 ms (normalized
  cross-correlation), so the two waveforms join in phase.
- **Gaps.** Within 5 ms of the newest frame while the game runs, the last piece is repeated (a gap counted). New
  frames since the last repeat: the game is slow, repeats go on at full level (a time stretch). None: it stalled, the
  later repeats fade out over two pieces, then silence; back from silence once a target's worth is queued, with a
  5 ms fade in at the newest frames less the target (latency at the target at once, stale sound skipped).
- **Not running** (`nax_queue_set_running(0)`: a frame that shows nothing, the end): a 5 ms fade out, exact silence,
  the queue let go. **No room** (the device stopped asking for over a second): the push is dropped and counted, and
  the break is crossfaded over. The device starts (`s_dev_resumed`) once the target is queued.
- **In the log.** `APP_SOUND_LOG=1`: a line a second, `sound: queue N ms (least..most), trim +P ppm, gaps G (M ms
  filled), repeats R, cuts C, seams S, silent M ms, drops D` (counts since the last line). `APP_SOUND_DEVICE_WAV=FILE`:
  the device's feed, FILE.csv a line a pull (`ms,frames,queue_ms,trim_ppm,gaps,filled,repeats,cuts,seams,silent,
  dropped,qstate,state`: counts since the start, filled and silent in frames) and FILE.push.csv a line a push.
- **Test.** `audio/tests/test_queue.c` (CTest `nax_queue`; `--quick`: shorter runs; `--replay`: above), simulated clocks in one thread:
  two clocks 300 ppm apart for 5 minutes, 1 % apart, stalls of 40, 120 and 300 ms with and without the game
  catching up, a 30-minute run with 4 ms of jitter, a 2 s stop, an empty start, a 50 fps spell, a device that stops
  asking for 2 s, 48 kHz in and out. Each checks every output step against what a crossfade can give (1.05 x the
  input's largest step + pi x peak / 160 + 4) and the mean latency (2026-12-06, at 40 ms: 39.7 to 41.0 ms in steady
  runs; 49 ms against a device 1.4 % slow, as SDL's dummy driver is; about 20 s in all). `--table [SECONDS]` prints
  what each target costs (below).
- **The target per device (sound-2, 2026-12-06): one field + one device period** (`app_sound.c sound_target_ms`;
  the device's period is SDL's sample frames at its rate, read at the open): 27 ms on a 10 ms WASAPI device (the
  owner's: 441 frames at 44,100 Hz; WASAPI's shared engine period is 10 ms on most devices), 40 ms on SDL's dummy
  device (1024 frames at 44,100 Hz: the hidden tests unchanged), `NAX_FIFO_BUFFER_MS` (40) when the period is not
  known. Why: the game makes a field's 3-4 lists at once at the field's end (16.7 ms of sound in one burst), and the
  device takes a period at a time; the queue must hold both between two bursts. Checked by replaying a real run's
  pushes (`nax_test_queue --replay FILE.push.csv [PULL_FRAMES [LATE_MS [PPM]]]`: the game's push times from
  `APP_SOUND_DEVICE_WAV`'s push CSV against a device on a true clock): on a 10 ms device, steady play (a run with two
  long stalls only) gives the same gaps, repeats and cuts from 24 ms up as at 40 (2 gaps, the stalls'), 22 ms 7 gaps,
  20 ms 45; pulls late by up to 3 ms, clocks 200 ppm apart and 15 ms periods hold at 27; a run on a busy PC (30 game
  hitches over 10 ms in 43 s) fills 17 gaps at 27 ms against 11 at 40. On WASAPI the open asks for the device's
  shortest shared period (`SDL_AUDIO_DEVICE_SAMPLE_FRAMES` 128 for that open only; SDL rounds it to the engine's
  fundamental period and clamps it); pulls later than two periods are counted ("late pulls" in the log lines), and a
  shortened period late 3 times within 10 s is given up once (the stream reopened at the default period).
- **The delay at the speaker** (`--sound-click-test`, a test word): each D-pad press on port 1 that the game itself
  reads (in a race: the menu holds the pad at rest for the game) puts a 1 ms click (half a ms up, half down, both
  channels) into the second list made after that read, the list a sound the game asks for on that step lands in. The
  log says, per click, the field, the time from the read to the list's push and the queue's depth. With a phone's
  microphone between the controller and the speaker, the time from the pad's own tap to the click is press to speaker
  (the wait for the field's pad read included, as on the console).
- **The default target, `NAX_FIFO_BUFFER_MS` = 40** (a build constant, no player setting): the time from a push to the
  device's hand-off. Measured black box on 2026-12-06 (clean-fifo-1's out folder, `latency.py`: the game's `--wav`
  lists against the device's feed `APP_SOUND_DEVICE_WAV`, cross-correlated; each matched 32 ms window's pull time less
  its list's push time; steady play of the menu's demo on SDL's dummy device): the removed queue, built with 80 here,
  measured 51.2 ms on average (5-95 %: 34-71 ms); this queue with 80 measured 90.7 ms. Its number is the latency
  itself, so the default went to 40. SDL's dummy device runs a few ms over the mark (its clock is 1.4 % slow); a
  device with a true clock about at it (simulated).
- **What a lower target costs** (`nax_test_queue --table`, 10 simulated minutes each: clocks 200 ppm apart, pulls late
  by up to 4 ms, a 16 ms and a 33 ms hitch of the game's thread in turn every 3 s, caught up; per minute):

  | target | pulls | gaps | ms filled | repeats | cuts | latency mean |
  |---|---|---|---|---|---|---|
  | 20 ms | 10 ms | 149 | 990 | 47 | 193 | 22.9 ms |
  | 30 ms | 10 ms | 6.0 | 32 | 19 | 25 | 30.5 ms |
  | 40 ms | 10 ms | 0.1 | 1 | 14 | 14 | 40.8 ms |
  | 50 ms | 10 ms | 0 | 0 | 11 | 11 | 50.9 ms |
  | 60 ms | 10 ms | 0 | 0 | 10 | 10 | 61.1 ms |
  | 80 ms | 10 ms | 0 | 0 | 1.1 | 1.0 | 81.4 ms |
  | 30 ms | 23 ms (dummy) | 12 | 102 | 12 | 26 | 30.3 ms |
  | 40 ms | 23 ms (dummy) | 0.8 | 4 | 11 | 12 | 40.7 ms |
  | 50 ms | 23 ms (dummy) | 0 | 0 | 7.1 | 7.1 | 50.9 ms |

  Every case stays under the step bound (largest 609 against 852). A repeat or a cut is a 5 ms crossfade; a gap is a
  repeat while dry. Most repeats and cuts at 40-60 ms come from the 33 ms hitches (a repeat as the queue dips, a cut
  when the game catches up).
  Real devices other than SDL's dummy driver on Windows are not tested by it; Linux is not tested.

## The control step and the sound's records (sound-3, 2026-12-06)

The way to a sound made on the device's clock (fzgx-docs agent_docs/sound-2/DESIGN.md, built in agent_docs/sound-3):
the game thread keeps the game's sound library, driver, ticks and CRI servers as they are, and two things let a sound
be made elsewhere without changing what the game sees.

- **The control step** (`nax_set_control`, audio/src/ax_*.c): the mixer moving each voice exactly as it does in every
  word the game's AX library reads back (state 7, the envelope's 50, the current address 61-62: the sync fn_800224EC)
  and in the words that decide them (fraction 85, ADPCM predictor 80, loop counter 103, the volumes by mixerCtrl, the
  ITD shifts), decoding and mixing nothing. Its depop words are 0 (the game's command 0 then clears the buses) and the
  decoder's history (81-82, 86-89) stays as the PB had it; the list hands the CPU silence (aux sends, surround and
  output buffers zero). The address rule is one function for the decoder and the control step (`accel_advance`).
  Proof (`tools/nax_bench FILE --control`, `--chain`: the step alone over a whole recording, fed only its own write-back
  and the words the game changed): 192,271 of 192,271 corpus lists exact. Bench time per list: 3-13 us against the
  exact mixer's 30-74 us. The game's DSP under the renderer (below) and `--sound-check control`; otherwise the exact mixer.
- **The records** (`app_sound_records.c/.h`, `snd_record`): per command list, each voice's PB words the CPU wrote since
  the DSP's write-back (the sync's flags, read at the AI tick's start before the AX frame, and changed values for
  fn_80022BF4's direct writes; a flagged write of an equal value is still a write: a voice started again on the same
  address), the voices whose depop words the CPU took (fn_80022450), the list's words, the aux effects' callbacks and
  contexts, the AI tick's time, and the ARAM log's position. The ARAM log is a ring of the main-memory-to-ARAM writes
  (ARQ) in order, so a reader's ARAM is the game's as each list was sent (a stream buffer's refill never early or
  late); a write too long for the ring is taken from the race's ARAM when read (counted), a full ring drops the entry
  (counted: the reader takes the whole ARAM again). Per race (SIM_INST), freed with the race's sound. Off unless
  `--sound-check` (nothing runs).
- **`--sound-check records|control`** (a test word): a second exact mixer with its own PBs, depop accumulators,
  command-0 triples (fn_80022028's rule) and ARAM (from the log alone) runs each list after the game's DSP.
  `records`: the game's DSP is the exact mixer and the second must equal it in every PB word it reads, the triples,
  every word written back, the output frame and the buffers for the CPU. `control`: the game's DSP is the control
  step, the sound heard is the second mixer's, and the control step's words must equal its write-back. Log: `sound:
  check (MODE): lists N, exact M; inputs differing ...` every 2000 lists and at the end, the first differences each
  with list, voice, word and both values.

## The sound renderer (sound-4, 2026-12-06)

The program's one sound path since the cut-over (12-06; before it, Options' "Low-delay sound" chose between it and the
exact mixer's lists through the sound's queue): the game's sound is made at the device's pull, not on the game's
thread. The exact mixer stays where a mix of the game's own is wanted: a live fade's outgoing race (its lists into the
fade's ring) and the test tools that compare with it (`--sound-check records`, `--sound-fx-check`, `--ax-record`);
everywhere else the game's DSP is the control step. Its regression net offline: `audio/tools/nax_render_bench.c
corpus` against the recordings' output (the exact mixer's own, byte for byte).

- **The game's thread**: the game's DSP is the control step (above: every word read back exact, nothing mixed); the
  records are made for each list and `app_sound_render.c` turns each into the renderer's record (`nax_rnd_list`: each
  running or written voice's PB as the DSP reads it, the words the CPU wrote, its gain from `race_sounds_gain`, the aux
  effects' settings read from the game's AXFX structs). At each AI tick's end the voices' sync flags and their PB
  images (AXVPB +0x1C, +0x138, as fn_800224EC copies them) join this list's record, so a sound asked on a step is in
  its field's first list (the console's own one-list wait cut); the next record leaves out what was given early.
  A voice given early takes its mix gain there too (the player's Music and Sound Effects, Music Off, the menus' gate):
  the renderer starts a voice at its record's gain at once, and until 12-08 a voice started in the tick was given
  32768, so under the menus' gate every start was heard one list at full level (crackle-1: the owner's crackle with
  Music off, 5-15 ms bursts in the menu's silence). Each race's own copies of the mix's levels (app_sound.c
  race_sounds_list: the music's, the effects', the gate's) take their targets at the race's first list (until 12-08
  they began at full and ramped: the course's music heard 40-50 ms at every race's start with Music off).
  Records and the ARAM writes go through a lock-free link (`nax_rnd_link`: a 512-record ring, an 8 MB ARAM log, two
  whole-ARAM copies): the game's thread never waits; no room drops a record (counted) and the next is whole.
- **The device's thread**: `nax_rnd_pull` (audio/src/render.c, nax/render.h) mixes at a fixed 48 kHz and converts
  once to the device's rate (nax/resample.h, Kaiser 80 dB): decoding by the exact mixer's `ax_accel_read`, a
  Kaiser-windowed sinc pitch conversion, levels slew-limited (no clicks), the main and aux buses in float, the four
  aux effects as host code from the decompilation (render_fx.c: high-quality and standard reverb, delay, chorus), the
  game's compressor, a soft limiter. A field's first record is applied at the first pull that has it, the rest one
  list (5 ms) apart.
- **The level: the game's compressor**. Every list F-Zero GX sends the DSP command 18 (threshold 32768 = full scale,
  release 10, its ramp table at 0x80124800). The exact mixer (the old path, the one the owner approved) runs it as the
  console does (audio/src/ax_list.c cmd_compressor): when a main-bus sample reaches full scale the output's gain falls
  to -4 dB over that list (5 ms), then climbs back +0.4 dB a list (50 ms to unity). Until 12-06 the renderer did not
  run it: on loud passages it was up to +1.8 dBFS hotter than the old path before its soft limiter (m283 at 192 kHz:
  1844 limited samples). The renderer now runs the same rule on its 48 kHz mix (it starts the fall at the peak, the
  console at the list's start: the limiter, linear to 0.9, takes that first peak), so its level is the old path's:
  in the recordings the compressor acts 7 times in m283's 72 s (0.30 s under it), 2 times in practice-finish's 200 s,
  never in menus; the level against the recorded output by band (mean, dB): -0.06 / -0.11 / +0.3..+0.5 /
  +0.4..+1.0 (below 250 Hz / to 2 kHz / to 8 kHz / to 15 kHz); limited samples 93-101 in m283 at every rate.
- **The output's headroom** (fidelity-1, 2026-12-08; render.c HEAD_DB). The game's own mix goes over full scale a few
  moments an ordinary race (1-20 frames each, up to +1.7 dB before the compressor) and nearly all the time in a dense
  30-racer online race (the exact gate's sx2: up to +4.3 dB, the compressor falling 485 times in 100 s), in either
  character; the console's compressor catches the peaks with its one list of look-ahead, ours starts at the peak (no
  delay) and the limiter took the first peak. Headphones' placement adds up to +1.0 dB at the peaks, Acoustics on Stereo
  (their reflections panned on the main pair and the tail) +0.6..+0.8 dB; the conversion to the device's rate clipped
  the limiter's overshoot (sx2 at 192 kHz: 67 frames), the host's music added nothing over full scale. Wherever the
  output is not the console's own mix (Console sound off, Spatial audio Headphones or speakers, Acoustics on) the same
  sound is put 3.5 dB lower after the compressor's measure (its falls unchanged) and before the limiter, 4.3 dB while
  the acoustics run on Stereo: at the owner's settings the limiter's input reached 1.18 in ordinary races and 1.37-1.48
  in sx2. A change glides over 50 ms. With Console sound on, Stereo and Acoustics off the output is the same bit for
  bit. `--sound-headroom-off` (a test word): the levels before it. The bench leaves it off (`--headroom on` takes it).
  Numbers: fzgx-docs agent_docs/fidelity-1/STATE.md.
- **Music streams**: the game refills a stream's ring (the music's: 4096 samples at 44.1 kHz) a half at a time, 7-25
  ms after its place entered the other half, so the data ahead of its place is written only 21 ms ahead at the least.
  The renderer plays a stream 8 ms behind the game's place and holds back a write landing between its place and the
  game's (the next lap's) until it has passed (render.c stream_hold). Until 12-06 it played 32 ms ahead: half the
  refills landed where it had read already, a break each time (the owner's crackle under the menus).
- **The voices' character** (Options' SOUND "Console sound", settings.json `consoleSound`, default
  `APP_CONSOLE_SOUND_DEFAULT` in app_core.h; the test word `--sound-character console|clean` over it). Console: each
  voice linearly interpolated onto the console's 32028.47 Hz timeline (render.c c32_make: the triangle's response,
  sinc^2 of f over the source's rate, and its fold-back near 16 kHz) and mixed there, as the console's DSP mixes,
  then the mix carried to the 48 kHz mix once by a bank of its own (cutoff 0.985 x 16 kHz, 40 zero crossings a side,
  82 taps: flat to 15 kHz within 0.1 dB). (Until 12-06 each voice was carried on its own: the same sound, 2.5 times
  the time; bench m283 322.7 -> 127.7 us a list side by side, quiet: no.) Clean: the voices' sinc straight from the
  source into the 48 kHz buses. The 32 kHz timeline always runs, so a change is a 10 ms crossfade; the delay, the
  control step, the records and the race are the same either way. With Console the aux effects run on the 32 kHz
  timeline too (below). Measured against the exact mixer (black box: its output only) by spectrum on m283: within
  about 0.2 dB in every 500 Hz bin to 15 kHz (the bench's `sweep` and `corpus --class`; the per-rate biquads of the
  bench's first band table weigh a 32 kHz and a 48 kHz signal's top band differently, so its 8-15 kHz numbers are not
  comparable across rates). The bench's spectrum takes blocks of a tenth of a second ending on the seconds at both
  rates and also says the whole run's level per band ("whole run"); until 12-06 its blocks were 4096 samples at
  either rate, and where sound starts and stops (the menus) the per-second means leaned 0.3-0.5 dB (2 dB for the menu
  effects alone) toward the exact side: that was the "menus' level fault", not the renderer.
- **The aux effects' return** comes two lists (10 ms, 480 frames at 48 kHz) after the send, as on the console (the
  game's callback works on a list's send while the DSP runs the next; its return is mixed in the list after that).
  Measured with `--sound-fx-check` (12-06, stage11): the game's delay effect against ours -18.2 dB at two lists,
  +3.5 / +3.3 dB at none / one. Until 12-06 the renderer returned them at once, 10 ms early.
- **Where the effects run**: Console sound: on the 32 kHz timeline, as the console's DSP and the game's callbacks do
  (render.c: each voice's 32 kHz samples are sent into 32 kHz aux buses as they are made, each effect runs there at the
  game's own line lengths, its return 320 samples (two lists) later, carried to the mix by the carry's bank). Clean:
  at the mix's 48 kHz, the lines scaled to it. Both run always (a few multiply-adds a sample each); the 32 kHz ones are
  fed in both characters, the 48 kHz ones only while Clean is heard, so a change to Console keeps the effects' tails
  and a change to Clean starts the 48 kHz effects from silence (the echo and reverb tails of that moment are cut). The high-quality reverb at 48 kHz with scaled lines differs in
  waveform from the same reverb at 32 kHz by about -12.5 dB (the same level; out-folder tool fxrate).
- **The high-quality reverb's lines**: fn_80023D00 runs the struct's lines at 0xB4 as the three combs per channel
  (their coefficients at 0x16C fed back) and the lines at 0 as the all-passes (the coefficient at 0x168);
  fn_80023684's decompiled C names them the other way round. Until 12-06 app_sound_render.c read them by those names:
  the renderer's reverb had the all-passes' short lines as combs and the combs' long lines as all-passes (with the
  game's all-pass coefficient 0 a plain delay of about 190 ms): the same level, another reverb.
  The game sets the reverb and the delay up again at each course (the same struct and settings, the lines cleared);
  app_sound_render.c fx_follow sees the reverb's first comb line's write place (160 samples a list otherwise) or the
  delay's frame index (one a list) jump and gives the settings a new serial, so ours start from silence with the
  game's. The fx check drive on stage15 (the reverb followed, 14 courses): the reverb's return against ours at two
  lists -32.5 dB (-32.6 / -31.6 / -33.7 below 500 Hz / to 4 kHz / above), the same level within 0.1 dB.
- **Logs**: "sound: the game's sound is made ..." at each open; with `--sound-click-test` "sound: click test (the
  renderer): ..." per press (read -> hand-over -> hand-off to the device); at the end "sound: the renderer over the run"
  and "the renderer's time on the device's thread", and (crackle-1, 2026-12-08) "sound: the renderer's output: N
  discontinuities ...": at the mix's output (48 kHz, after the limiter, the front pair or the ears) each sample whose
  second difference passes 8 times its RMS around it (10 ms before and after, judged 10 ms later; the sound is not
  held) and 0.004 of full scale, those within 5 ms one
  (render.c ck_run; NAX_RND_CK_RATIO, NAX_RND_CK_FLOOR in nax/render.h), with how many a minute and the largest. A
  sound's own sharp attack out of silence counts too, so it is a measure, not a fault count. `--sound-crackle-trace`
  says each one as it comes ("sound: crackle trace: ...": where, its size, and what the renderer did in the 10 ms
  before it: S a voice the game started (its gain), J one joined, G a record's gain change, X a stop, A a stream moved,
  L a record applied, H a stall, C the compressor's fall). (fidelity-1) "sound: the mix's headroom ...": at each stage of the mix (the game's
  mix, with the acoustics, after the console's compressor, with spatial audio's placed sources, the conversion to the
  device's rate before its clip) the largest sample, the frames over full scale in moments 100 ms apart, the frames
  over the limiter's 0.9; "sound: the host's music over the game's sound ...": its largest sum and the samples it
  clipped. `--sound-headroom-trace` says each moment over full scale ("sound: headroom: ...": each stage's peak in it).
- **Offline**: `audio/tools/nax_render_bench.c` (`corpus FILE`, `synth`: the click bounds and the conversion's purity,
  `timeline`, `sweep`, `fxsync`: an effect's return in both characters, its lag and level; `corpus --voice N` one
  voice alone against the exact mixer with it alone; `NAX_RB_MC=1` the voices' routing census).
- **The live fade** (a cut's outgoing race): mixed by the exact mixer into its ring as before and resampled to the
  device's rate on the device's thread (app_sound.c lf_mix_dev). When it has fallen to nothing the log says "sound: the
  live fade: the outgoing race's own sound (... lists, ... frames, their level, peak) fell to nothing; the device's
  thread ... mixed N frames of it". Not reached while Aurora draws the scene load (it always says it can): the demo's
  course switch is then a world change, its cut a plain one in the void's middle (app_races.c app_races_want_cut,
  app_sceneload.c app_world_change), and the old race is freed at the cut; only where no scene load is drawn does a
  switch fall through to the menu's fade, and that fade is live only with Aurora's layers. A drive of three D-pad
  course switches on stage16 (12-06) gave three plain cuts and no fade; sound-4's stage10 drive was the same.
  `--wav` in this mode writes what a renderer of its own
  makes (its own ARAM view), at 48 kHz.
- **Tests**: `--sound-device-rate HZ` opens the renderer's stream at HZ (SDL's dummy keeps 44.1 kHz otherwise);
  `--sound-fx-check` compares the game's own aux effects with the renderer's list by list (the renderer off: the
  game's callbacks run on its CPU); "sound: the aux effects now" says the sound driver's choice at each change.

## Spatial audio (surround-1, 2026-12-06; the positional sound rebuilt by surround-2, 2026-12-07; the setting's name, group and values spatial-1, 2026-12-08)

- **What it is**: the game's placed sounds put where the game says they are, for their true direction (all the way
  round and up and down) and distance. Only the race must be console-exact; the placement is ours (the owner, 12-06:
  "Not for everything is staying identical to the console the correct method"). The game works out each placed sound's
  direction from its camera and keeps a stereo pan (behind mirrored to the front); site rows keep the direction
  (`app_sound_dir.c`, rows "surround" in app-sites.tsv: the listener pass fn_1_A3D5C, the slot one-shots fn_1_A3BD8,
  the positioned one-shots fn_1_A5594, the engine pass fn_1_739C's end, the driver's queues fn_80067344, fn_80067898,
  fn_80067974 and the note start fn_8005DCEC). They write only that file's state (SIM_INST, per race and thread;
  nothing on a worker or a lane); the race reads none of it. Each list `snd_dir_fill` joins every AX voice to its
  source: an engine by its driver track = slot (slot table .bss 0x6F1E4, +1 the machine), a placed one-shot by the
  effect channel's pan scope it was queued in; every placed voice carries its direction (az, el: + up, the game's
  pitch in view space), its distance (metres) and a source key (`src`: 1 + the machine, or 0x100 + a serial for a
  place of fn_1_A5594). A machine's own one-shots follow the machine (its newest direction), where the console keeps
  the pan they started with. The trace: fzgx-docs agent_docs/sound-surround/STATE.md; the research and the choice:
  STATE2.md. The owner listened on headphones (12-07, the new way against the first build's and without the
  air): "It sounds good"; the first build's way (virtual speakers behind) was removed then.
- **Placeless** (the main pair, the console's pan, dry, as before): music, menus, notes with their own pan, the
  followed machine's layers and ride loops (tracks 4..7), a one-shot queued outside its sender's pan scope (counted "at
  another sender's pan"), and every voice while more than one view is drawn (split screen stays plain stereo).
- **The sources** (`audio/src/render.c`, nax/render.h "surround"): the voices with one key are one source
  (NAX_RND_SOURCES = 12 at once; a voice beyond them stays plain stereo, counted "left plain"). A placed voice's own
  stereo leaves the main pair (the compressor still measures the console's stereo, its one gain on every channel) and
  its power, sqrt(L^2 + R^2) of its main-bus levels (the game's level and distance fade; the game's pan is replaced),
  goes to its source, on the console's 32 kHz timeline in Console sound (each source's ring carried once) or at the
  mix's rate in Clean. A source's direction glides to the game's newest (8 ms), and its distance gives the air's
  loss (a one-pole low-pass losing at 4 kHz the 22.9 dB a km of ISO 9613-1: -6.4 dB at 4 kHz and -12 dB at 8 kHz at
  300 m, the game's hearing range).
- **Headphones** (2 channels): each source through the KU100's head-related filters (`render_hrtf.h`, made by
  `audio/tools/hrtf_grid.py` from SADIE II: 1,082 directions, rings every 10-15 degrees up, 72 azimuths each;
  diffuse-field equalised; minimum phase; 64 taps), bilinear between the four nearest directions, and each ear's
  delay (the between-ears time difference measured for those directions, -30 dB onsets below 3 kHz, symmetric,
  smoothed) as a per-sample fractional delay (12-tap windowed sinc) that glides every sub-block (32 frames,
  0.67 ms). The filters are made again after a move of 1 degree and crossfaded over one sub-block (switching 4.1
  degrees was the least heard, Hoffmann and Moller 2008). Added delay: 6 frames (0.125 ms) for the placed sounds only. Bench against the
  measured head (the same directions, filters and measures): level difference within 0.2-0.4 dB on average, time
  difference within 11-30 us on average; the front/back measure (the ears' spectral distance between a direction and
  its mirror across the ears' axis) 2.26 dB against the head's own 2.41 (the plain stereo: 0).
- **Speakers** (4, 6, 8 channels): each source panned by its true azimuth between the two nearest speakers of the
  layout (VBAP), centre included, as three directions 15 degrees apart (MDAP spread), toward overhead or below spread
  to every speaker. Layouts (degrees, + right): 4 FL FR BL BR -45 45 -135 135; 6 FL FR FC LFE BL BR -30 30 0 - -110 110;
  8 FL FR FC LFE BL BR SL SR -30 30 0 - -145 145 -100 100. The LFE silent; the soft limiter linked (one gain).
- **The device** (`app_sound.c` device_open, `spatial_choice`): Options' SOUND "Spatial audio", the first row under the
  heading SPATIAL AUDIO (settings.json `spatialAudio`: "stereo", "headphones", "5.1", "7.1"; the default
  APP_SPATIAL_AUDIO_DEFAULT in app_core.h, Stereo). Stereo and Headphones: a stereo stream. 5.1 and 7.1: the stream
  with 6 or 8 channels, the speakers' way. A speaker choice the device cannot play (5.1 needs 6 channels, 7.1 needs 8,
  from the device's own channels at the opening: `app_sound_device_hw`, `app_sound_spatial_fits`) is shown greyed in
  Options and cannot be chosen (setting rows' `shut`, handbook menu.md); its help line says "Your sound device has N
  channels.". A saved choice the device no longer fits is kept and the nearest plays: 7.1 on 6 or 7 channels as 5.1,
  5.1 or 7.1 on 4 or 5 channels on the four speakers (quad, the renderer's 4-channel layout), on fewer plain stereo.
  No device opened yet: nothing greyed. One line at each open: "sound: the device: N channels (layout), the game's
  stream M (layout): spatial audio WAY: why". A change between Stereo and Headphones on stereo is at once (2 ms); one
  that changes the stream's channels opens the device again. The host's music, a live fade's outgoing race and the
  end's fade go to the front pair; the capture (APP_SOUND_DEVICE_WAV) holds every channel of the stream it started
  with. The renderer's own word for the placement stays "surround" (audio/: `nax_rnd_set_surround`, `NAX_SUR_*`,
  `nax_render_bench surround`; the site rows "surround" in app-sites.tsv, named after the trace sound-surround): a
  technical name inside the renderer, never a setting's.
- **Tests**: `--sound-spatial-audio stereo|headphones|5.1|7.1|headphones-noair` over the setting (`headphones-noair`: no air
  loss; the air's default for every way is one line, `NAX_RND_AIR` in `audio/include/nax/render.h`),
  `--sound-device-channels N` takes the device as N channels
  (SDL's dummy device opens with them). APP_SOUND_LOG adds "sound: spatial audio now: ..." once a second. At the end:
  "sound: spatial audio's directions: ..." and "sound: spatial audio over the run: ..." (sources given a place, the most at
  once, voices left plain, filter moves).
- **Offline**: `nax_render_bench surround [--sweep-out FILE]` (a noise source around the head at four elevations: the
  ears' level and time difference, the front/back measure; a 200 Hz sine turned at 90-1440 degrees a second: the
  largest step and the power above 2 kHz; the air by distance; the speakers' levels and Gerzon's energy vector against
  the direction; the way changed live); `nax_render_bench corpus FILE --surround off|speakers|headphones|headphones-noair
  --channels N --place none|behind|side|around` (a recording's lists with a synthetic direction for every voice, six
  sources, beside the plain renderer). With Off (or nothing placed) the output is the plain stereo's bytes.

## Acoustics (acoustics-1, combo-1, bake-1, 2026-12-07/08; Options' row spatial-1, 2026-12-08: off by default)

- **What it is**: the place around the listener on the placed sounds: six early reflections (the track's right, left,
  up, down, ahead, behind), a late tail with the place's decay times, a rival's engine heard through the course duller
  and quieter. Presentation only: the race reads nothing of it (the exact gate passes with it on). Doppler (doppler-1)
  is NOT part of it. `--sound-acoustics on|full|off` (SWITCHES.md: also `no-blocking`, `no-game-reverb`,
  `no-open-tail`) over the setting for the run. The setting: Options' SOUND "Acoustics" (On / Off), the second row under
  SPATIAL AUDIO (settings.json `acoustics`, default Off: APP_ACOUSTICS_DEFAULT in app_core.h, the one line; On is
  `on`'s level). With it off nothing below runs and every sample is the release line's (the bench's corpus, byte for
  byte). It works with any Spatial audio value (on Stereo the reflections are left/right pans); it does not depend on
  the group's first row.
- **Live** (`app_sound_set_acoustics`, from Options' row): on, the race heard (the menu's drive, the next race) has its
  course baked or read from the cache at its next list, the sound plain until it is ready, then the place glides in
  (about 50 ms); a later load of a course starts its bake at the file's read as always. Off, the reflections' and the
  tail's levels glide to nothing over about 50 ms (the tail's own decay carries on as its input stops: no click) and
  nothing runs once it is quiet; a bake under way goes on and is kept. The menu has no row in a race (the pause menu
  has none): while Options is up the acoustics are off anyway (off while the menu is up), so a change is heard in
  the next race or drive, with no restart. Log: "sound: acoustics: turned on|off (Options' Acoustics)". Design and sources: fzgx-docs agent_docs/acoustics-1/STATE.md;
  any course, the camera's frame: combo-1/STATE.md; this line: bake-1/STATE.md.
- **The bake** (`app_acou.cpp`, `audio/acoustics/acou_scene.cpp`, `acou_bake.cpp`): the course's scene by rule from
  the files the game reads (its COLI_COURSEnn file, its stNN models, the venue's bg models, race.gma: a mod's file
  laid over one is the one read, so a custom course bakes by the same rule), a listening point every 10 m of the lap,
  1024 rays x 8 bounces a point, traced by Embree 4.4.1 (Apache-2.0, THIRD-PARTY-NOTICES.md;
  `audio/third_party/embree/README.md`). It starts at the course file's first read (`app_dvd.c` -> `snd_acou_opened`):
  a Practice or RACE page's race prepared before START loads its course there, and a lobby's drawn course moves the
  menu's race to it, so the bake runs while the player is still on the page. All of it at a background priority
  (Windows THREAD_PRIORITY_LOWEST, Linux nice): the files and the scene and the tracer's build on its own thread (the
  build on that thread alone: Embree's own threads would run at the usual priority), the trace on half the
  processor's threads (2 to 8). A course whose tracer would pass 512 MB is not baked (the log says so).
- **The cache**: one file a course, `acoustics-courseNN.bin` in the cache folder (APP_PATH_CACHE: a portable copy's
  own `Cache` beside the program; installed: `%LOCALAPPDATA%\Piconet\Cache`), about 0.5 MB a course (all 37 courses
  19.0 MB). Its key: FNV-1a 64 over the bake's version (BAKE_VERSION), its settings, Embree's version and every input
  file's name, length and bytes; a file whose key or points differ is refused and the course baked anew (the file
  written over). The scene is not kept (the race's tracer needs the triangles: all courses' would be about 296 MB), so
  a cached load still reads the files and builds the scene and the tracer.
- **The start**: until the bake is ready the sound is plain and the acoustics come in when it is (their levels glide in
  over about 50 ms). A race of the lobby's never waits for it (`app_direct.c start_frame`: `app_kind_lobby`). An
  offline race's start (Practice, Solo, a replay, a retry past the reach) waits for its course's bake under the world
  change's void, at most 20 s (then it plays without acoustics; the bake goes on and is kept for the next load).
- **The game's thread** (`app_sound_acou.c snd_acou_fill`, after `snd_dir_fill`): reads the race read-only (the course
  word, the listener machine's drawn place, up and lap distance, the camera's record, the rivals' engine voices), looks
  up the two nearest points (within 60 m of the lap distance), turns the reflections into the camera's frame, and casts
  one ray a rival machine a list (blocked or not). Writes only the list's `acou` record and each voice's `block`.
- **The renderer** (`audio/src/render_acou.c`, hooks in render.c): a send from each placed voice on the 32 kHz timeline
  (farther voices send more, 1 to 4 times against 6 m), the reflections a tapped line, each a source of the renderer's
  own on headphones and speakers (src_render, as a machine) or a pan on plain stereo, the tail an 8-line feedback delay
  network on the main pair. The direct sound gets no delay. Two levels (nax_rnd_acou.level): `on` as acoustics-1
  built it (the send at the mean of a voice's two main gains, linear reads), `full` the level the record asks (the
  send at the voice's power as a source takes it, read through the carry's bank and the ears' fractional delay). The
  bench (`nax_render_bench acoustics`): the reflection against a voice placed at its direction, the record asking
  -1.58 dB: Console sound `full` -1.18 to -1.62 dB, `on` -5.30 to -5.67; Clean `full` -3.17 to -3.72 (the send is the
  32 kHz timeline's, whose linear interpolation the clean direct sound does not have), `on` -7.22 to -8.14.
- **The speed factor** (`--sound-acoustics-speed N`, 1 to 16, default 4: APP_SOUND_ACOUSTICS_SPEED_DEFAULT in
  app_sound_acou.h). The acoustics' times are a quarter of the real ones: the owner's choice by ear on 2026-12-08 ("I
  listened to it at 4x and it sounds excellent"), because the machines travel at about the speed of sound and the real
  echoes lag behind them. N=1 is the real timing (a test word). Every
  time the acoustics add is divided by N, as if sound went N times faster: each reflection's delay, the tail's
  pre-delay (40 ms) and its decay times (each band's T60, and the 50 ms floor under them). Applied in the renderer
  (`render_acou.c`, from the list's `nax_rnd_acou.speed`, which `app_sound_acou.c` fills); the bake and the kept files
  are the same at any N, and no level is changed by it. Not divided: the direct sound (untouched), the tail's 8 lines
  (29.7 to 73.1 ms: the reverberator's own structure, so the tail's first sound comes 10 + 29.7 ms after the dry at
  N=4, not 40 + 29.7). Bench (`nax_render_bench acoustics-speed`, 48 kHz, one 30 ms burst): N=1 the same bytes as the
  renderer without the factor; N=4 a reflection asked at 30 ms lands at 7.50 ms (x0.250), the tail's measured decay
  x0.250 (T60 0.5 s) and x0.249 (2 s); the reflection's power unchanged (-7.45 / -7.46 dB). The tail is quieter at
  N=4 (-4.75 dB for a baked T60 of 2 s, -14.78 dB for 0.5 s), left as it is: the renderer's tail is quieter for a
  shorter decay at any N (a T60 of 2 s at N=4 measures the same -9.71 dB as a T60 of 0.5 s at N=1).
- **Which sounds go in**: the voices the renderer places (`placed`): the engines on driver tracks 0..3 (the engine
  pass's slots 0..3: the player's own machine's main engine as well as the rivals'), and the placed one-shots queued
  inside a sender's pan scope (the listener pass fn_1_A3D5C, the slot one-shots fn_1_A3BD8, the positioned one-shots
  fn_1_A5594: impacts, boosts and the like of a placed machine). Not sent: music, the menus, notes with their own pan,
  tracks 4..7 (the followed machine's layers and ride loops), one-shots queued outside a scope (e.g. another machine's
  boost fn_1_A31E4), every voice in split screen. The game's own aux reverb still plays (`no-game-reverb` mutes it).
- **Logs**: "sound: acoustics: ..." (the bake's start, its times and memory, the kept file, the start's wait, a line a
  250 m of lap, the totals every 4000 lists and at the end).
- **Not tested on Linux** (it builds there).

## The course map's turn (2026-12-13)

The course map turns so that the way the followed machine moves is up (`app_minimap.inc` `Draw`: the road's quad and
every dot turned about the square's middle, at 0.86 of the size, eased over 0.2 s; held while the dot stands, never
taken from a jump across the map). The owner: "the minimap should turn with the way driven, up always ahead". Every
race of the program; drawing only, no step reads it.

## Mirror mode (mirror-1, 2026-12-13; a mode's effect alone since 2026-12-15)

- **What it is**: a course left and right swapped as the player sees and steers it, while a game mode says so: Party
  mode's "Mirror world" (below). No option and no setting (the fork's owner, 2026-12-15: it "should exist only in Party
  mode, as an effect"): the Options row "Mirror mode", settings.json `mirrorMode` (a file that still has it keeps the
  member, unread, as every member no row sets) and the menu's mirrored course cards left with it. The race is the game's own and untouched: no
  site row, no word a step reads. `app_mirror.c/.h` holds its one answer, `app_mirror_on` (the mode's word, with an
  Aurora that has `AURORA_FEATURE_MIRROR`; without one nothing is mirrored).
- **The picture**: gfx's view hook tells `app_mirror.c` each of the shown race's views (their viewports' widths); at the
  shown frame's post point gfx asks the columns (0 none, 1 the whole picture, 2 two views side by side) and the race's
  GX_AURORA_POST carries them (handbook/gfx.md "Mirror mode"). The Garage's own post never does.
- **The steering**: `app_pad.c` `app_pad_status`, a driven race only (`RACE_DRIVEN`, the layout's read): stick X negated
  (-128 as 127), L and R swapped, buttons and triggers. The record the race, replays and online inputs carry is the
  unmirrored course's steering: mirrored and unmirrored racers race together, replays play anywhere. Menus, pauses
  and a replay's controls read the pad as it is.
- **What follows it**: the name tags' anchors (`app_tags.c` `to_screen`: x about the view's middle; walls still hide
  them, Aurora mirrors the depth buffer with the picture), the course map (`app_minimap.inc`: the road read from its right
  edge, the dots across), the placed sounds (`app_sound_dir.c` `mirror_voice`: az negated, the record's main and aux
  L/R pairs, their enable bits and written bits swapped; the game's PBs untouched; in split screen, where nothing is
  placed, `mirror_pair` swaps the pairs alone).
- **The mode's word** (party-1): while the viewed racer's TEXT part reads exactly `MIRROR` (a mode's
  `show_text seat, "MIRROR"`: the mode HUD pass's window word `SIM_IMG_MODE_HUD_TEXT`, the address of one of the window's
  texts), `app_mirror_on` answers 1. It is read once a shown frame at the post point (`columns`,
  `mode_says_mirror`) and is 0 on a frame with no race view, so nothing a mode said stays into the menus. The text is the
  mode block's (SIM: the same in every game of the race and in its replay, put back by a rollback); only the picture and
  the pad's reading follow it, so a game without the hook shows the word and races the same race. The fork's Party
  mode (below) uses it.
- **Not mirrored**: the TV screen (`app_tv_on`: `app_mirror_on` answers 0 there), the Garage, menus, pauses.
- **Logs**: `mirror: the game mode's mirror on|off`, `mirror: the first mirrored picture:
  N views, C columns`, at the end `mirror: N pictures mirrored`; Aurora's `aurora: mirror: drawn N times ...`.

## Party mode (party-1, 2026-12-13)

`app/modes/party.fzmode`, the fork's own mode (not in the protocol's Quick Play set): a timed race for distance, scored
as Overdrive (the metres made from GO on DISTANCE, the places by them, the whole kilometres as points; `laps unlimited`,
the rule "Time" ends it at the parameter `length`, 4 min by default), and every interval (a parameter, 30 s by default)
one random effect for every racer, drawn 5 s before it starts and named then by `say`, once: the plate reads
`NEXT: ICE RINK` until the start and `ICE RINK` after, the mode telling the program which by the hidden OBJECTS words
(`show_objects seat, 0, 98`; a mode holds 32 texts, and a second line a name did not fit 18 effects); the time to
the next start on the TIMER clock, the round's seconds left where the race time stood (`show_score`, TIME LEFT), and the timed race's beep (`stock_banner seat, TICK`) each of the last 5 seconds (a
parameter). The native program shows a mode's `say` line as a plate over the bottom's middle, large, in the display
face (over the CHECK sign's row; the band `menu_hud_clear` gives at the top is where a mode's TIMER clock stands; menu.c
`draw_mode_say`, through `menu_mode_say`, app_menu.c's `mode_say` over `app_core_mode_say`: a hook's pointer takes the
program's convention on Windows and app_core.cpp's functions are the host's, so the hook is a function of app_menu.c, as
every hook; the core's `mode_say` board; before 2026-12-13 no part of the native program drew it, so no mode's message
was seen). An effect's end undoes only what that effect set: a step may queue 256 actions on the game, and every word
set back for 30 racers plus the next effect's start in one step ended the race with a mode error ("the step queued more
actions than the api's") at the second draw. A line's change sounds a short tone over the race (menu.h `menu_mode_cue`,
app_sound.c `app_sound_cue`, at Options' Lobby sounds volume): a line that names what is to come a heads-up, then at
its start one that begins `(+)` good news and `(-)` bad (the mark is the program's, not shown on the plate), any other a bell; the mode's own
beeps run through the round's last 10 seconds too. The settings are few rows (a switch for each effect was a list too
long to read): the race's length, the CPUs, the effects' pace and beeps, and a switch for each kind of effect: speed
(free boost, overdrive, hyperdrive, double distance, warp speed), chaos (ghosts, ice rink, bumper cars, jump, inverted
controls), vision (mirror world, blink, tunnel vision, blind flight, first person), energy (1 HP, full heal, speed
bomb). Effects: 1 HP (energy back at its end), free
boosts (`boost_energy` 0), ghosts (no contact, ghost look; solid again only with no machine within 20 m), ice rink (grip
and drift friction 40%), bumper cars (machines and walls: `race.knockback` and `race.wall_bounce` 700%, both damages
10%; Pinball's walls were an effect of their own until 2026-12-13), overdrive (a boost 8 times as strong, held to the stat's most, and twice as long),
hyperdrive (top speed, acceleration and boost strength 200%), mirror world, full heal (every racer's energy full, once,
at its start), blink, speed bomb (the story's `danger_zone`: under 700 km/h for 5 s and the machine explodes, armed at
800), blind flight (the HUD's parts hidden), tunnel vision, double distance (each step's metres count twice: the score
adds the steps' metres, it is no longer the distance less the start's), jump (a fresh press of the brake pushes a
machine on the ground along its up, 150 km/h; a CPU hops now and then), first person, inverted controls, warp speed
(speed lines by the racer's speed). Seven are the program's, by words of the TEXT part it reads for the viewed racer
(app_mirror.c): `MIRROR` (above); `INVERT`, the steering alone swapped as the pad is read (`app_mirror_steer`,
app_pad.c); `BLINK` for 24 steps every 3 s and `TUNNEL`, the race overlay's eyelids and its black round the picture's
middle (menu.c `draw_mode_look`, through `menu_mode_look`); `FPV`, the game's view 0 held by its own setter and the
player's view given back after (app_step.c, fn_1_715C); and warp speed's lines by `show_objects seat, n, 99`
(`menu_mode_rush`). The mode moves the TEXT part off the screen (`hud_move`), where the game drew the word over the
clock's digits. Wrecks (every machine is restored): 1 HP and full heal write no energy into a wreck or a machine
being restored, and 1 HP takes a restored machine's energy when it drives again (`respawned`); the speed bomb is off a
wreck and is put on again, not yet armed, when the machine drives (left on, it kept its count through the restore and
the machine, set down at rest, blew up a second time); a hop is for a machine that drives; the metres stand still from
the wreck to the restore's end and a step adds 60 m at most. The start holds (the owner, 2026-12-13): the guide is said as the 3-2-1 begins and every machine is frozen
until 7 s after GO (`HOLD`), the mode's clock, pace and metres counting from the hold's end (`pause` would make the
mode a one-player one); defaults 5 min and an effect every 20 s; the CPUs' two rows stand last, written as Quick
Play's modes write them. Tunnel vision is a gun barrel seen from inside: a round opening in a rifled wall of eight
spiral lands that closes as an iris (menu.c `draw_mode_look`). The place and the six faces are off the HUD (the owner, 2026-12-13). In their place the program draws a board at the
left (menu.c `draw_mode_board`, `menu_mode_board`; app_core.cpp `app_core_mode_board` reads every seat's
`show_distance` metres from the display page's story records, as the TV's board does): the racers by their metres, ten
rows, the first three larger, the followed racer's row marked; none while that racer's DISTANCE part is hidden (blind
flight). The clock is moved up to the picture's top edge and the effect's plate stands near its foot, the CHECK sign
moved off the screen for it. Overdrive holds a machine whose driver accelerates at 1500 km/h from its start, rising
to 2000 km/h in 1.5 s (`seat.speed`, written every step). A name's text carries one or two short
lines after a `|` each, drawn small under the name while the effect runs (menu.c `draw_mode_say`). The hidden OBJECTS
words are a sum over 92: 1 the speed for the lines, 2 the name is still to come, 4 the seat's speed bomb counts down
(the mode follows the bomb's arming and count itself); at that last sign's start the program plays Blood Falcon's
laugh, the first 3.4 s of his interview answer `snd/ahx/blood_16.ahx`, on the game's second ADX player with CRI's AHX
decoder attached as the interview does (app_step.c; picked by the answer's subtitle, empty for those seconds: not
heard by anyone yet). The round's seconds left are the SCORE part's number under TIME LEFT, which the program reads
(`menu_mode_left`): at 30 a notice and the heads-up cue, through the last 10 the seconds large with a red rim and at
10 an alarm (app_sound.c cue 4); blind flight moves that part off the screen instead of turning it off. No effect starts at the round's last step (the `when` of
the rule "Draw" would not fire again for the end's undoing), and none is named in its last 5 s. The draw is a bag: every effect of a kind switched on once before any
again, the last one never straight after a refill. `restore on` and `boost_start on`. Everything is the mode language's
own: no protocol word is new. Not built, for want of a word: an effect that places a machine elsewhere on the course
(back to the start, or racers swapping places): the language writes a seat's speed and motion, never its place, and the
game's own placing is the grid's (image/sites_grid.py), before the race.
`gen_modes.py` adds every `app/modes/*.fzmode` after Quick Play's built-ins (Practice's list); online, a host races
it as their own mode file. Unverified in the real program (no disc here): the effects' feel, whether a stat pack holds
`boost_energy` above 0, the service taking the host's file.

**Second round, 2026-12-13 (the owner's play): what replaced the above.**

- **The start**: the mode pauses the race 6 steps into the countdown (`pause`, `wait 20s`, `resume`), so Party is raced
  by one player and CPUs (the language refuses a pausing mode with two players); the hold after GO is gone. Its guide
  is a `say` line that begins `(=20)`: the program never draws such a line as the plate but as the wait's screen (menu.c
  `mode_hold_frame`, `draw_mode_hold`): the words very large at the middle, the seconds counting down on the overlay's
  clock, a tick each second (cues 5 and 6, higher through the last five) and a chord at the end (cue 7).
- **Speed bomb**: the mode's own fuse, not `danger_zone` (that one arms only at 800 km/h, so a machine that stood
  never blew up, and its end only removed the machine). On every driving machine from the effect's start; the fuse burns
  under 700 km/h and is new above it; at 5 s `break_down` and a `push` along the machine's up. A machine wrecked under
  the effect, by the bomb or not, carries none for the rest of it. The sign 4 now carries the fuse's seconds as `n`
  (0: the blast): the program draws the digit, the flash, a low thud (cue 8) and Blood Falcon's picture from the disc
  (`bmp_e/bmp_cha_blood.tpl.lz`, picture 0, through `title_art_picture`) for 1.9 s. The story's SPEED_GAUGE part is
  shown while the bomb is on.
- **The laugh**: from the film before story chapter 6, `movie/story06A.sfd` (its ADX audio stream demuxed and decoded
  by app_sound.c `app_sound_laugh` on a thread, 55.55 to 58.95 s, the place measured from the sound's level and not
  heard by its writer), mixed by the host's mix; `blood_16.ahx` was the wrong laugh.
- **Raw flight** (was blind flight): the word `RAW` on the TEXT part; the program leaves out its own course map, frame
  rate and Now playing while it reads (`menu_mode_raw`), and draws them again the frame it is gone.
- **Overdrive** holds every machine at the speed, whatever its pedals; **free boost** brings a machine under a quarter
  of its energy to that quarter; a **jump** pushes 520 km/h and the brake held keeps the speed of the press (the
  language has no word to unbind a pedal).
- **The rule "Sweep"** puts one seat a step back to neutral for everything the running effect does not own (stats,
  look, words, HUD parts, bomb, 1 HP), so an effect's end reaches a machine that was a wreck or being restored then; the
  first person view is given back again for 240 frames after its word goes (app_step.c).
- **Points** are the metres (`award s, floor(s.score)`), not whole kilometres. The board stands at the top left,
  narrower, in km with one decimal, and is gone once the followed racer's race is over. The plate's descriptions are one
  line or none (`ICE`, `MIRROR WORLD` say it all). Tunnel vision is plain black round a round opening with one white
  ring; warp speed's lines are many more, coloured, with rings and glowing edges.
- **Not driven by its writer**: none of this round was seen in a race; it compiles and the gates switches, race-sites
  and fzmode pass.

**Third round, 2026-12-13.**

- **The start's wait** is 10 s (`(=10)`); the display face has capitals and figures alone, so the wait's words are
  drawn in capitals.
- **The boost** is held off for the round's first 45 s (`BOOST_AT`): the SCORE label reads `BOOST IN` with the seconds
  until then, and while it does app_step.c sets every seat's bit of the core's `boost s off` word in the mode block
  each step (`app_core_mode_boost_word`) and clears the word the step the label is gone; the language can take a boost
  and has no word that gives it back. The overlay says `BOOST IN n` through the last five and `BOOST READY` after.
- **Speed bomb**: once lit the fuse burns to the end, whatever the speed after. **Overdrive** rises evenly from 1500 to
  2000 km/h over the whole effect. **Every effect** has one line under its name.
- **Raw flight**: the frame rate stays; the running effect's own plate is not drawn (the next one's name is).
- **Warp speed**: thin white streaks that leave the middle clear and a dimmed rim, a zoom's look; the game's picture
  itself is not scaled (the overlay cannot).
- **The course map turns** so that the way the followed machine moves is up (app_minimap.inc `Draw`: the road's quad
  and every dot turned about the square's middle, at 0.86 of the size, eased over 0.2 s): in every race, not Party's
  alone.
- **Not driven by its writer.**

**Fourth round, 2026-12-13 (the owner's, after the third build; nothing of it driven by its writer):**

- **Points.** `award` gives the metres driven in tens (`floor(score / 10)`), under the title DISTANCE IN TEN METRES:
  the game's points page holds 65535 at the most and metres ran over it for every racer (seen: every row
  "+99 > 65535 PTS"). The page's "+" column is the game's own two digits and reads +99 for any race over 990 m;
  no word of the mode language changes it (a patch of the page's drawer would).
- **Names.** 1 HP is CRITICAL STATE, FULL HEAL is FULL RECHARGE, WARP SPEED is G-FORCE.
- **G-force.** The speed lines are gone: a red-out by the racer's speed (none under RUSH_FROM, whole at RUSH_FULL),
  red closing in from the rim and tinting the picture, beating (`menu.c draw_mode_look`).
- **A wreck: black and silent.** The hidden OBJECTS signs start at 84 now (`of = 84 + bits`), with a fourth bit, 8:
  the seat is a wreck until it drives again (restoring, broken, fallen or destroyed, while racing). The program lays
  black over the race (`menu_mode_dead`, in over 0.3 s, out over 0.5 s; the `say` plate and the bomb's picture stay
  over it) and mutes the device's whole output (`app_sound_mode_mute`, from `app_step.c`; never longer than 20 s in a
  row, and off whenever no race is shown). Party alone gives the sign.
- **The speed gauge at half its size.** `hud_move.cpp Frame`: a game mode's SPEED_GAUGE packets are drawn at 0.5 of
  their size about the part's centre (`Move::scale`; positions and the packets' own scale). The story's own gauge is
  untouched (no mode block). No word of the mode language asks for it: the fork's alone.
- **The tunnel's white ring is gone.**
- **The laugh.** 55.55 to 58.95 s of `story06A.sfd` was "a wholly different sound". Its writer cannot hear: the clip
  is now 31.60 to 34.70 s (after "Come on out, Blood Falcon!"), a guess, and the candidates lie as WAV files in the
  play folder's `laugh` for the owner to pick from.

**Fifth round, 2026-12-13 (the owner's, after the fourth build; nothing of it driven by its writer):**

- **The boost's start.** The mode says no `boost_start`, and a race of ours has the game's first-lap boost rule (the
  rule word's bit 0x10) from its start all the same (seen: the rule word 0c144050 at the hold's first step), so the
  game showed YOU GOT BOOST POWER and the coloured bar at GO. The mode shows its BOOST IN label from the countdown
  on; while it reads the program clears the bit every step and holds the seats' boost off, and from the step it
  goes it sets the bit every step (`app_core_boost_from_start`, `app_step.c`). At BOOST_AT the mode raises the
  game's own banner (`stock_banner seat, BOOST_POWER`); until then the banners are moved off the screen, since a
  lap line before the 45 seconds raises the game's own (its rule for lap 2; the boost bar's colour then cannot be
  held back). The overlay's BOOST READY note and cue are gone.
- **Critical state heals nobody.** The rule "Distance" takes any energy over 1 again each step (a pit strip's too).
  The mode's budget stands at 65441 of 65536 operations: a new rule needs room made first.
- **A wreck's black and silence are gone** (the fourth round's; the owner: "remove it completely"): the sign 8, the
  overlay's black and `app_sound_mode_mute` are removed, and the hidden signs start at 92 again.
- **The start's wait is gone** (the rule "Wait" and its `(=N)` text; the overlay's wait screen stays for a mode that
  says one).
- **The laugh** is 53.20 to 54.60 s of `story06A.sfd`: the owner picked 53.2 to 55.6 by ear and asked for a second
  less; the second is taken from its end.
- **Blood Falcon's picture** is his head's own (`chara/blood_face.tpl`, picture 0, 128 x 128), drawn see-through (0.42)
  and growing towards the viewer for T_FACE. The disc holds no picture of him smiling outside its films.

**Sixth round, 2026-12-13 (the owner's, after the fifth build; nothing of it driven by its writer):**

- **The boost before BOOST_AT, the whole of it.** The game raises its own YOU GOT BOOST POWER in two places: at GO
  under the first-lap rule (the rule word's bit 0x10, which a race of ours has), and at the first lap line when the
  rule is clear (`fn_1_327F8`: laps 1). And it draws the bar's boost fill (image 0x9416) from lap 2 or under the
  rule. So while the mode's BOOST IN label reads (from the first picture: the rule "Clock on") the program each step
  clears the rule's bit, sets port 0's HUD entry bit 1 (with which the banner's registration `fn_1_15E540` refuses
  a second one in a race) and writes the seats' boost-off word with bit 30 (`app_core_boost_from_start`,
  `app_step.c`); the core's HUD pass draws no boost fill while that bit stands (`hud_move.cpp Flush`). At BOOST_AT
  the mode raises the game's own banner (`stock_banner seat, BOOST_POWER`, which clears the HUD entry's bit first)
  and the program sets the rule's bit every step from then. The overlay's BOOST READY note is gone. The owner:
  "the 45 seconds' announcement works well".
- **A wreck: a cut to black, silence and a notice** (back, after the fifth round took the fade away). The hidden signs
  start at 84 again, bit 8 a wreck until it drives again (`seat.wreck`, found by the rule "Distance"). The overlay
  cuts to black at once with TECHNICAL DIFFICULTIES. / WILL BE BACK SHORTLY! (`menu_mode_dead`, `draw_mode_look`),
  and the device's whole output is cut within 4 ms (`app_sound_mode_mute`; never longer than 20 s in a row).
- **The effects' lines** say roughly what is up, no figures ("Slow down and you blow up", "Way too fast").
- **The budget** stands at 65404 of 65536 operations a step.

**Seventh round, 2026-12-13 (the owner's; the program alone changed, nothing of it driven by its writer):**

- **Blood Falcon's picture** stands behind the fuse's digit while it burns (see-through 0.40, 16 % nearer over the
  five seconds), no longer at the blast.
- **G-force** is drawn in 72 faint steps, eased, in place of 14 broad ones ("less step-like, smoother").
- **The wreck's screen** shows the program's symbol (the executable's icon 1, `app_menu.c app_icon_rgba` through
  `menu_app_icon`; Windows alone, elsewhere the words without it), PICONET, TECHNICAL DIFFICULTIES. and, blinking,
  REPLACING DRIVER...
- **Later the same day.** The seventh round's edit had cut the lids, the tunnel, the round's last seconds, the 30
  seconds' notice and the BOOST IN note out of `draw_mode_look` by mistake (the owner: "blink no longer works"); they
  are back as they were. G-force's red now runs to the picture's very middle and falls off as a square (48 steps),
  so it ends at nothing instead of at an edge. Blood Falcon's picture is small (380 across) and stands for one
  second from the fuse's start (`T_FACE`, `s_mlook.lit`).

**Eighth round, 2026-12-13 (the owner's; nothing of it driven by its writer):**

- **No free boost before the boost is given.** Effect 2 is out of the first bag (`bag2 = 1` in the rule "Clock on")
  and back at `BOOST_AT - WARN` (the rule "Clock"), the first draw whose effect starts with the boost given. A test in
  `allowed()` or a second `pick_next` cost more than the budget had (65836 and 66212 of 65536); it stands at 65472.
- **The controls held at GO are the race's** (`app_pad.c`: the countdown's phase 0x28 seen, then the first racing read
  in 0x29, taken as a pause's end is: RESUME_HELD). The owner: "if I hold A before the race begins there is no
  acceleration". A line "GO with buttons ... down" says what was held, what was the race's already, and the route's
  buttons. Not Party's alone: every race of the program.
- **The own machine's alarm in critical state** is a tick of the program's, four a second, while the own machine
  drives at 1.5 energy or less in a race whose TIME LEFT or BOOST IN label reads (`app_step.c`). The game's own
  alarm (`fn_1_A3C78`, called from each car's effects under 25 energy) plays only for the car a sound channel holds
  as a player's; why the own one was silent is not found. The tick was "the wrong sound" (the owner): it is now the
  game's own alarm, sound 0xA9090F00 through the game's player `fn_1_A2D84` every 15 steps, and only where no
  channel holds the own machine; a line "the own machine's alarm" says what the channels held.
- **G-force** starts at 1100 km/h and is whole at 1800 (`RUSH_FROM`, `RUSH_FULL`; were 400 and 1600).
- **The speed bomb's speed** is 1000 km/h (`BOMB_BELOW`; was 700).
- **The DISTANCE part** stands 14 right and 5 down of the game's place, in this mode alone: the program sets bit 31 of
  the block's BOOST_OFF_SEATS (no seat's) while the mode's labels read, and `hud_move.cpp Flush` moves the part's
  packets by it.

**Ninth round, 2026-12-15 (party-3; the owner's eight new effects; the mode, and for the energy drain's beam the
program; none of it driven in the game by its writer):**

- **Room first.** The mode stood at 65472 of 65536 operations a step, so three parts were made cheaper:
  the draw (the bag and the kinds were a global and a sub's question for each effect, a fifth of the budget; they are
  numbers of binary places now, an effect `i` the place `2^(i-1)`: `ENERGY_SET`, `SPEED_SET`, `CHAOS_SET`,
  `VISION_SET`, `bag`, the subs `switched_on`, `open_count`, `draw`); the race's end (one rule with two `wait`s, which
  the compiler counts twice, is the rules "Time" and "Results", the second counting the steps since the first
  itself: the same steps, a tenth of the budget less); and a wreck's test (the rule "Wrecks", first in the file, sets
  `seat.wreck` once a step for every rule after it, in place of four machine reads at each asking). A ghost's "no
  machine near" is 20 m along the course now (`gap_to`), no longer in a straight line. With 26 effects the mode
  stands at 64963.
- **19 Speed lock** (speed): every driving machine keeps the speed it had in the effect's first step (`seat.lock`,
  `seat.speed` written each step by the rule "Speeds"), 200 km/h at the least (`LOCK_LEAST`); a machine wrecked under
  it is free for the rest.
- **20 Magnet** (chaos): the driving machines in the order of their metres round the lap, each with the next and the
  last with the first (the rule "Neighbours"; every pair of 30 is past the budget). Two neighbours within 200 m are
  each pushed towards the other, 8 km/h a step at the most and less by the distance, nothing under 12 m (`MAGNET`,
  `MAGNET_FAR`, `MAGNET_NEAR`).
- **21 Hot potato** (energy): the leader carries a bomb (`carrier`, a red machine and a red dot on the course map; no
  word over it, the mode's eight texts are taken) and hands it to the first machine it touches, never sooner than 1 s
  after it took it; the carrier at the effect's end loses half its energy. Its own sign is the speed bomb's (the fuse's
  digit, the laugh, the blast): the seconds left for a second when the bomb comes and through the last five.
- **22 Tailwind** (speed): in the same order of neighbours, a machine less than 150 m behind the next has 150 % of its
  top speed and 200 % of its acceleration (`TAIL_FAR`, `TAIL_SPEED`, `TAIL_ACCEL`), written each step.
- **23 Energy drain** (energy): of two machines that begin to touch, the one that side-attacks or spins, else the
  faster, draws 0.1 energy a step from the other for 5 s (`DRAIN`, `DRAIN_TIME`), never under 1 and never over its
  own full energy; a drawing machine is green. One new contact a step is looked at (`seat.hits` against `seat.seen`).
  The beam, its animation and its sound are the program's: "The drain's beam" below.
- **24 Autopilot** (chaos): every player's seat is the CPU's for the effect (`hand_to_cpu`, `pads_back` at its end;
  the CPU's level is the mode's, Master unless the settings say otherwise) and every machine is held at 2000 km/h.
- **25 Rubber band** (speed): top speed and acceleration 3 % more for each place behind the first, by the metres'
  places (`BAND`; the 30th has 187 %), written each step.
- **26 Chain reaction** (chaos): a machine whose boost begins fires the game's own boost (`boost s`, by the game's
  rules and at its price) of every driving machine within 80 m along the course (`CHAIN_FAR`); a boost fired so fires
  on in the next step. One spark a step (the rule "Spark", `event boost`).
- **The test** is `port/native/app/modes/tests/party_sim.sh`: the mode on the core's own interpreter over a fake race
  of 30 machines (`party_sim.cpp`, after `port/core/tests/mode_bench.cpp`), twelve races of 5 and 10 minutes with every
  kind, each kind alone and none. It checks the draw, each new effect's writes against what the positions and
  contacts ask for, that nothing is held, pushed, boosted or given energy outside its effect, and that no step runs
  into a mode error; it says nothing of how an effect feels in the game.
- **The drain's beam** (the owner: "a visible thin beam of energy between the one who bumps and the one bumped ... with
  animation and sound"; the program's part, compiled and its geometry tested, **never seen or heard in the game by its
  writer**).
  - *The sign.* The mode tells the program who draws from whom by the hidden OBJECTS words (the rule "Signs"): a
    drawing seat's `of` is 16 less than the other signs' (68 to 83 for 84 + bits) and its `n` is the seat drawn from
    + 1. The signs that read `n` (the speed lines, a fuse) belong to other effects and do not stand with it;
    `app_mirror.c mode_signs` reads the lower range too, so NEXT and a wreck's screen stay right for a drawer. The sign
    costs 450 operations a step: the mode stands at **65413 of 65536**, 123 to spare.
  - *The beam.* `app_tags.c view_beams`, at each view's end as the name tags: every seat's story record is read from
    the mode's block (the window holds the viewed racer's alone), so every view of every game, a watcher's and a
    replay's too, shows every beam. From 0.6 m over one machine's drawn place to that over the other's, cut 1 m before
    the camera and at the view's own edges, in 8 pieces, each tested against the scene at its own depth (a wall, a
    hill or a machine in front hides that piece). `menu_tags.c beams` draws each piece as a soft green line under a
    thin bright one, 9 cm thick in the world (1.6 to 7 of the picture's 1080ths), with three points of light running
    from the machine drawn from to the drawer every 36 steps of the race; in over 8 frames, out over 12. Every number
    is `BEAM_*` in `app_tags.h`. Under the tags, in the HUD's piece (so under the game's HUD and ours).
  - *The sound.* `menu.h menu_mode_drain` (`app_tags.c app_beams_own`): as a beam takes hold of the followed racer a
    quick run of four notes, up when it draws (cue 9) and down when it is drawn from (10), then a soft low note every
    second while it holds (11, half as loud, left out while another tone still sounds: one tone sounds at a time).
    Tones of the lobby sounds' kind (`app_sound.c`), at their volume and silent with them.
  - *The tests.* `party_sim.sh` reads the sign as the program does (only under the drain, a real other seat, every
    drained machine named). `port/native/app/modes/tests/beam_check.sh` builds `app_tags.c` itself over a made-up race
    (an empty arena with the machines, the view and the mode's block written in) and checks who gets a beam, its ends
    against the projection, the pieces, both cuts, a split screen's two views, Mirror mode, the fade and the followed
    racer's word.
  - *Known open.* The pictures between (high refresh) show a beam where the true picture had it (a beam has no flat
    slot, so it may trail a fast machine by a part of a frame there). The look and the tones are chosen blind: thickness,
    colours, the points' pace and the notes are the first numbers to move once someone sees and hears them.

## Menu and app boundary

The menu is `port/native/menu`; `app_menu.c` joins it to the demo race (`--menu FONTDIR`, `--menu-script`) and sets
the menu's hooks (modes, replays, races). Details and the hook list: `menu.md`.

## What is where

| File | What |
|---|---|
| `app_main.c` | `main`, the words, a player's start, `game_main`, `app_frame`, fault/trap hooks, `--dump` |
| `app_start.c/.h` | a start's output, the own log, the build line, `app_last_resort` and its box |
| `app_mirror.c/.h` | a game mode's mirror and its other words: the views seen and the columns given to gfx ("Mirror mode") |
| `app_crash.c/.h` | a crash: the reporter's last call, the thread's line, the minidump (Windows), the last resort, `APP_TEST_CRASH` |
| `entry_cpu.c/.h` | before any x86-64-v3 code: the processor check, `app_start_is_player`, the box's rule (`app_start_no_box`, `app_start_wsl_desktop`), the build's commit, the box (Linux: the desktop's helpers) |
| `app_version.h`, `piconet-native.manifest`, `piconet-native.rc`, `piconet.ico` | the name "Piconet", the version, the engine word; the Windows manifest; the program's icon (the launcher's app.ico, icon group 1, llvm-rc's .res in both Windows links) |
| `app_boot.c/.h` | main.dol and main.rel into the arena (SHA-1 checked, line__.bin decoded, linked) |
| `app_os.c`, `app_rt.h` | the OS (virtual clock, arena words, threads recorded, the one-shot worker, interrupts, the machine table's mapping, `app_fail`); what the SDK layer shares (guest address arguments, `app_g`) |
| `app_dvd.c`, `app_disc.c/.h` | DVD over the disc, model re-reads; the disc (reads `_here`/`_aside`, `app_disc_work`, a mod's overlay `app_disc_overlay`, `app_disc_read_stock`) |
| `app_hw.c`, `app_pad.c`, `app_card.c/.h` | VI (the frame hook), devices; SI and PAD; the memory card (slot A the player's save; replays, the garage data and emblems as .gci beside it in the Saves folder) and the ghost store over it |
| `app_sound_records.c/.h` | the sound's records per command list (what the CPU wrote in each voice, depop events, the list, the effects' callbacks, the ARAM write log) and `--sound-check` ("The control step and the sound's records" above) |
| `app_sound_render.c/.h` | the sound renderer's place: the records to the renderer, the device's pull ("The sound renderer" above) |
| `app_sound_acou.c/.h`, `app_acou.cpp/.h` | the acoustics (a test word): the list's record from the race read-only, the course file's read that starts a bake, the start's wait; the bake, its cache and the lookup over `audio/acoustics` and Embree ("Acoustics" above) |
| `app_sound.c`, `app_music.c/.h` | ARAM, AR/ARQ, AI DMA, the CRI servers, two music decks; the player's music and its reads; Music On / Off's gain (`app_sound_set_music`) and the sound path's numbers for the driver's state (`app_sound_said`). The host's music (decks, Feather, the lobby's tones: `host_mix`) is mixed at the device's pull on its own clock (32000 Hz) whenever a device is open and no `--wav` file is written, so it keeps its speed whatever the game's frame rate (decksrc-1); muted and `--wav` runs mix it into the game's lists. A deck's track (44,100 Hz) goes to the mix's rate through a band-limited converter (`audio/src/resample.c`, nax/resample.h: 160-tap Kaiser sinc, flat to 14.5 kHz, aliases 80 dB down; test `audio/tests/test_resample.c`, `nax_test_resample`), not the game's AX linear step, which the game's own voices keep. The game's own sound is made per game frame and goes to the device through the sound's queue (`audio/src/queue.c`, nax/queue.h: "The sound's queue" above) |
| `audio/src/ax_list.c`, `ax_voice.c`, `ax_accel.c`, `ax_src.c`, `ax_mix.c`, `ax_internal.h` (nax/nax.h) | The AX mixer: the DSP's half of the game's sound, one command list (5 ms, 160 stereo samples at 32 kHz) per mail pair that `app_sound.c` forwards (`DSPSendMailToDSP`). One file per stage: the list, buses, aux buses to the CPU's effects and back, compressor and output (`ax_list.c`); one voice's control and write-back, independent of sample format and rate (`ax_voice.c`); ARAM addresses, end, loop and decoding of ADPCM / PCM16 / PCM8 (`ax_accel.c`); the pitch conversion (`ax_src.c`); the envelope and the per-bus volumes, ramps and depop words (`ax_mix.c`). Written 2026-12 in a clean room (licence-clean ax-1, no emulator code read) from a description of the ucode the game uploads (fzgx-docs `agent_docs/licence-clean/ax/SPEC-ax.md`), the game's AX library in the decompilation, the public GameCube DSP manual (GFDL), and recordings of the mixer before it; each function's comment says which ("ucode", "game library", "manual", "recordings"). The rule is that today's sound does not change: every list of the recorded corpus (menus, m283, practice-finish, demo10: 192,271 lists) gives the recorded output, aux sends and every written-back PB word exactly. The recordings decided where the ucode reading alone could not: the linear converter interpolates between the two OLDEST of the four newest inputs (floor), ADPCM rounds by +1024 and saturates symmetrically at ±32767, a frame's header is taken as soon as the address reaches it, a one-shot that ends reads silence for the rest of its millisecond. Check a change: `tools/nax_bench FILE.axr` (a recording from `--ax-record FILE`; `--show N`, `--dump`, `--census`), `tools/nax_corpus.sh BENCH FOLDER` (the corpus, outside the repository), CMake test `nax_synth_mix` (a synthetic recording, made-up samples: the hash of what the mixer makes). Features the game never uses (polyphase conversion, PCM8, the ITD, per-ms updates, commands 1, 6, 8, 9, 16, 17, 19) say `sound: the mixer: unsupported: ...` once in the run log and count in `nax_stats.unsupported`. The game sends no surround: no voice of the corpus feeds an S bus and command 7's input was always zero |
| `app_module.c`, `app_libc.c`, `app_sha1.c` | the SDK's `.rel` linker; the wrapped sprintf (a `%s` copied by its own `put_text`, never the host's snprintf: the game formats every machine's file names onto themselves, `sprintf(buf, "%s_0%d.gma", buf, i)`, and glibc's snprintf empties the destination first; test `tools/libc-test.sh`, run on Linux); SHA-1 |
| `app_step.c` | `app_step_site`, extra steps, `app_step_worker`, `--rows`, `--trace`, step timing |
| `app_direct.c`, `app_fresh.c` | the race block's race instead of the menus (direct.py in C), menu races and replays; a fresh boot's state |
| `app_alone.c/.h`, `app_seam.c/.h` | a real race runs alone (`alone:` lines); a race start measured (`start:` lines) |
| `app_races.c/.h` | instances, the background race, the cut, the I/O thread, `app_inst_*` |
| `app_core.cpp/.h` (+ `app_minimap.inc`, `app_replays_list.inc`) | the core as host: launch file, settings.json, races, replays, practice, minimap, high refresh; the course map; the Replays list |
| `app_replays.c`, `app_pause.c`, `app_gameopts.c` | the Replays page's program side; the practice pause menu; the game's controller screen |
| `app_solo.c/.h`, `app_timeattack.c`, `app_grandprix.c`, `app_solo_machine.c` | the visit of a Solo mode of the game's own (save loaded, set-up, the demo again after); Solo's TIME ATTACK; Solo's GRAND PRIX (its set-up, modes 14 and 16 let run, the Master ending movie's stand-in, each race in an instance of its own with the cup's state carried (gp_carry), the test switch APP_GP_TEST: drive, out, over, race, laps, win, cleared, inplace, late); the Garage build laid as the machine select does (app_solo_machine) |
| `app_modes.cpp/.h`, `gen_modes.py` | Practice's modes (built-in and `.fzmode`, compiled by `port/native/fzmode` on a worker; a mode's stat pack from `app_balance.h`'s list, the main page's Stats when its file states none: `follow`); the built-ins' header `gen/app_modes.g.h` (Quick Play's set, then the fork's `app/modes/*.fzmode`) |
| `app_balance.cpp/.h` | THE list of stat packs (Create's Balance: GX Unleashed first, Stock, `.fzstats` of `APP_PATH_BALANCE`, read by the core's `fzgx/stat_pack_text.h` on a worker; a view's texts stay for the program's life) |
| `app_mods.cpp/.h`, `app_create.c` | the player's mods over `port/native/mods` (the launcher's Mods folder, manifests, `mods.json`; list, order, import on one worker; the start's overlay: Classic's offline set, else the guarded set, `restart` when the list differs; `app_mods_machine` for the Garage's MODS shelf); Create's C side (the Add dialogs, the disc as the import reads it `app_create_disc_*`, `app_create_boot`; tests `CREATE_TEST_MOD`, `CREATE_TEST_PACK`) |
| `app_partial.cpp`, `app_worker.cpp`, `app_audit.c` | per-machine rollback; the rollback worker's host; the re-run audit |
| `app_input.c/.h`, `app_input_int.h`, `app_input_map.c`, `app_input_adapter.c`, `app_input_ctl.inc`, `app_input_helper.c`, `app_inputs_window.c` | the input module; mapping; the adapter; CONTROLLERS; `--controllers USER_FOLDER` (the launcher's helper); the Inputs window |
| `app_cursor.c/.h`, `cursors/`, `tools/mkcursors.py` | the cursor set as C data |
| `app_window.c`, `app_window_sdl.c`, `app_watch.c` | the window, pump, pace, F12 (`screenshot_take`; Windows); Linux's window (own X window, SDL's events, cursor, clipboard, pace); the "Not responding" watchdog |
| `app_paths.c/.h`, `app_paths_move.c`, `app_dialog.cpp` | the one path API, folder moves; SDL's file dialogs (a host unit) |
| `app_import.c`, `app_open.c/.h`, `app_launch.c/.h` | emblem imports; files opened with the program, hand-over to one already running; the launcher's words (`--fzgx-log`) |
| `app_menu.c`, `app_presence.c/.h`, `app_prepgfx.c/.h` | the menu joined to the demo; Discord status; the stamp written when the start's cover has made every pipeline |
| `app_install.c/.h` | the kind of copy, Velopack's hooks, the .fzrp/.fzmode file types and their store ("Updates and the package") |
| `app_update.c/.h`, `net/net_update.cpp/.h`, `net/net_feed.cpp/.h` | the updates: when to look, the thread, the apply; Velopack's library behind plain C calls (look, deltas, download, apply); the fetch of the feed's files on libcurl |
| `app-sites.tsv`, `gen_tree.sh`, `mkapp.py`, `build.sh`, `build-win.sh` | the site rows and the tree; the link; the builds |
| `tools/` | `land.sh` (+ `land-lib.sh`, `land-gates.txt`, `start-check.sh`, `exact-gate.sh/.tsv`, `land-tree-failed.tsv`, `owner.sh`), `wincheck.sh/.py`, `film.sh/.py`, `publish-dev.sh` (`--check`), `menu-dev/`, `bootcheck.c`, `asmcheck.py`, `mkart.py`, `mkpads.py` |
| `OPTIONS.md`, `M0.md`, `M1.md`, `README-*.md` | settings keys; milestone notes; Windows, instances, rollback history |
| `port/native/disc/`, `port/native/net/` | the disc checks (above); the online link: `net_thread.cpp`, `net_lobby.cpp`, `lobby_session.cpp`, `custom_rules.cpp`, `host_mode_file.cpp` (a host's own .fzmode: MO_ACT_RULE_MODE_FILE; presets' body: menu_online_preset, MO_ACT_PRESET_LOAD), `lobby_checks.cpp`, `chat_mask.cpp`; `net/README.md`, `--lobby-script FILE` |
| `port/native/tools/` | `winabi.py`, `wincc.sh`, `wincc-lib.sh`, `win-toolchain.sh`, `fastbuild.py`, `buildcache.py`, `simcompare.py`, `replay_rows.py`, `simmode.cpp` ... |

## How to test and prove

- Picture or start on Windows: `tools/wincheck.sh EXE [--frames N] [--shots ...] [--exact]` from a worktree on the
  current native/dev (hidden, muted, no GC HIDAPI, locks, 170 s cap); `--compare A B`. Never trust lavapipe pictures.
- The start check: `tools/land.sh --check DIR` (the main page, Garage twice, ~14 course switches with `--demo-frames
  250`, a Solo race, `APP_INST_STRICT=1`); lands nothing. Landing: `handbook/README.md` "How to land".
- A new runtime's cache from the start check is prepared for Per-pixel lighting too: after the pass, start-check.sh's `fill_ppl`
  runs the start file again with `"perPixelLighting": true` and `APP_PREPGFX_EXIT=1` (app_prepgfx.c: the program ends when
  the walk is done and `pipelines-plain-ppl.stamp` is written), 170 s at most, its log CHECK-fill-last-run.txt; not done whole
  is said, never a failure (`LAND_FILL_PPL=0` leaves it out).
- menu-dev's run.cmd keeps the logs of the three starts before: last-run-prev.txt, -prev2, -prev3.
- Exactness (`--rows`, `--trace`, `simcompare.py`): `sim.md`. Net: `net/tests/run.sh`. Instances: `APP_INST_STRICT=1`.
- A menu race's set-up: `tools/seam-check.sh BUILD` (Solo twice, Practice with a mode, the landing's replays, each equal
  to its launch text in a fresh process; `end`: raced to the results with no card call) and `tools/seam-online.sh
  BUILD` (a local server's lobby with a stat pack against its recording; `GARAGE=1`). Both want every race alone.
- A race start's cost: `app: start: WHAT: the first picture N ms after the ask; F fields showed nothing; the longest
  picture gap G ms; to GO ...; the game thread waited W ms in our locks` (`app_seam.h`; a lock the game thread takes
  is timed through `app_seam_waited`, host units' `GameLock`). The machines' colours (`app_core_machine_swatches`)
  are all made at the start on their own thread (`app_core_swatches_begin`); the game thread copies them without a
  lock.
- Under WSL no window and no box on WSLg's display (WSL_DISTRO_NAME with DISPLAY `:0` or WAYLAND_DISPLAY; the log says
  so; `PICONET_WSLG=1` allows it, never in a test). An AppImage's player start: `tools/appimage-run.sh NAME APPIMAGE FRAMES` (README "The Linux package":
  extract-and-run in the run's folder, every XDG folder, HOME and TMPDIR throwaway, a tmpfs over /var/tmp,
  `PICONET_NO_LOBBY=1`, `PICONET_UPDATE_FEED` a local folder, `SOUND=wslg|none|dummy`). Linux shown only in the rootless xwrap's own Xvfb (lavapipe,
  `AURORA_CPU_ADAPTER=1`, muted, X events into that server only, `APP_WINDOW_LOG=1`, `APP_CURSOR_LOG=1`; lavapipe
  draws from frame ~1000-2000 cold): README "The Linux window".
- Linux sound: SDL in the Linux aurora-present.so has the PipeWire, PulseAudio and ALSA drivers (each library loaded by
  name at the audio start, never shipped; `tools/build-aurora-linux.sh RECOMPCORE BUILD` builds it from an Aurora
  worktree, aurora/live's tip for a release, against the PC's -dev packages, nothing fetched). What a player's PC
  needs for sound: the desktop's sound server for the user, PipeWire (SDL tries it first: `$XDG_RUNTIME_DIR/pipewire-0`
  and libpipewire-0.3.so.0) or PulseAudio (or PipeWire's pulse server: `$XDG_RUNTIME_DIR/pulse/native` or
  `PULSE_SERVER`, and libpulse.so.0), else ALSA (libasound.so.2 and a free device); every desktop distribution starts
  one of them in the session. Without any the game runs silent and logs `sound: no audio device (ALSA: Couldn't open
  audio device ...)`. In a test under xwrap88 (which unsets PULSE_SERVER and gives the run a new XDG_RUNTIME_DIR) that
  is what a run with no `PULSE_SERVER` gets; `tools/appimage-run.sh` sets WSLg's (`PULSE_SERVER=unix:/mnt/wslg/PulseServer`)
  by default and says so in its first line (README "The Linux package"). Every open logs `sound: SDL's audio driver D opened "DEVICE": FORMAT, N channels, RATE Hz, F-frame
  buffers ...; SDL's audio drivers here: ...`, a failed one the error and the list. `APP_SOUND_OPEN_MUTED=1` (a test
  switch) makes `--mute` open the device at gain 0, so a hidden run proves the open (README "The Linux package").
- A hang: `APP_TEST_HANG=FRAME|Ns|end[,MS]` hidden with `--show` (the program's own hidden window) and `--data` a
  throwaway folder; a close by `tools/wmclose.exe PID` (WM_CLOSE to that PID's own window); the dump opens in cdb.exe.
- A crash: `APP_TEST_CRASH=FRAME[,KIND]` hidden (the lines, the dump in the throwaway Logs folder, the exit code;
  Windows dumps open in cdb.exe of the PC's Debugging Tools). A box only in the private Xvfb (SDL's box has no WM_NAME
  there: find it by size; close it by WM_DELETE_WINDOW).

## Known open

- Mirror mode (a mode's effect alone; unverified on the real program: written without a disc or GPU; the C compiles,
  the shader compiles, the input vectors and race gates pass): the game's own HUD parts placed at a machine's or a place's screen point (if
  any) are not mirrored; the acoustics' reflections keep the course's own directions; the course-switch fades' held
  pictures are unmirrored; text in the world (signs, liveries) reads backwards; with two views side by side the columns
  assume equal widths of the display copy; the depth's mirror is one copy region a pixel column (cost unmeasured).
- The lobby's B held to leave (menu_online.c `mo_leave_hold`) fills on B held whatever began it: B that closes a
  sheet over the lobby and stays held would fill it (not tried; the lobby pages are another worker's: fix-2, 2026-12-09).
- presence-test.sh: its tour, option and away cases fail on native/dev dd5f29ed (and alike with the link's waits of
  2026-11-21); cards and limit pass. Cause not looked into.
- Threads: the updates thread looks for an ask every 200 ms and the race threads' goes spin before they block (the
  rule's exceptions above); Aurora's VRR measure thread looks every 100 ms while VRR is not in use and its presenter
  waits in 250 us steps for a picture's request (aurora_present.cpp `timed_wait`): app/README.md "Threads that sleep".
- Discord: a Solo race's card says "Practising" as a Practice's does; telling them apart needs a reader of the race
  asked (app_direct.c keeps it: `s_race.mode_json` set = a Practice, as its "solo-"/"practice-" race ids say).
- Mods: Piconet's own process lays the guarded set, Classic's the offline set (the log: `mods: Classic: the offline
  set laid: N files, K of them single player only: ...`, `mods: N code files ... left out`). The overlay is the
  start's (a switch is from the next start: "Restart to apply"). Not built: the parts tree, lobby and Quick Play lists
  reading Balance.
- Mods: the Garage's MODS shelf shows a modded machine as it races (`garage_thumb_ask_raced`: `NAME_p.arc`, its own
  texture set), but its STOCK cell and the stand draw the select's set (`vehicle_sel.arc`, `NAME_e.arc` with the `sv`
  textures), which a skin mod such as AM Tron's Golden Fox leaves stock. A mod that changes only `vehicle_sel.arc`
  names no machine (not on MODS).
- Colours (face-2): the Garage's stand draws no pilot at all (its car object is loaded as customize.rel's
  `fn_1_80CC4(id, 1, 0, car)`, which loads none; pictures in agent_docs/face-2). The pilot the Garage's racer shows is
  the followed seat's in the menu's race, and it wears the stock colour's texture: the live swap (`swap_model`) and
  the demo's paint of the seat (`seat_paint`) call the game's `fn_1_A75DC(car, N)` (`pilot_texture`, as stcoli.c
  fn_1_38CF4 does between races) and tell the pilot's texture to Aurora. Own paint and custom machines: colour 0's
  pilot, as a race gives them. Not seen in a picture: `seat_paint`'s path (a colour change from a machine picker
  outside the Garage, a new demo race); after a swap in the same race `seat_paint` stays off (`W.on`), machine and
  pilot alike, until the next race. Test: driver tests/bugs/test_garage_pilot_colour.py.
- Mods: a texture mod ran slower in hidden lockstep runs on its course (Luminous City's 4 files on Aeropolis, 700
  frames: 8.3 s off, 21.1 s on); not the disc reads (86 ms). Cause not found (guess: textures converted every frame).

From the 11-16 reviews (`/tmp/scratch/fable-review-1116.md`, 4/4 and 1/4):

- Race starts behind the demo, what is left (README "A race of the menu's loads behind the demo" and the sections
  after it): the cut to a race
  is plain (no fade; the sound changes at once); a replay's first two drawn frames, at its GO in the background, are
  a race's first drawing in one slice (13 and 23 ms in a paced run: one late picture of the demo just before the
  cut); a match the server ends before its go leaves the lobby's race waiting behind the demo until the gate's 150 s
  stop; the emblem set-up of a race whose cars were made in the background loads its shells in the cut's first frame
  (the game thread, not measured with 30 seats); the Replays page stays live while a replay readies itself (about
  two seconds: nothing says "starting", and Back leaves the page under it).
- No race saves through the game: Time Attack's records and a Grand Prix's or the Story's progression need the
  player's save loaded into the race first, then `app_card_race_saves(1)`, and a hand-back that waits for the card
  task's end (`app_card.c` "The game's save after a race's results").
- Music reads (`app_music.c` `job_run`) call `app_disc_read`, which goes through `app_disc_work` = `app_races_off`,
  keyed on the global `app_race_background`: during a background slice the music thread can run the race switcher.
  Rare crash near course switches. Fix: `app_disc_read_here` there (assigned: exacthaz).
- `app_main.c` `on_trap` is stored in `sim_os_trap_hook` (line ~695); its calling convention is likely wrong
  (unverified; assigned: exacthaz). A Windows trap run on 2026-11-17 printed its line and exited 73.
- No single frame decision: `app_frame` mixes pace, unshown, cut and background; the pace predicate is written twice
  (`app_frames_on_clock`, the `app_window_frame` call), the second omits `AURORA_TEST_LOCKSTEP`.
- Waits on counts, not frame ids: `app_frame_unshown` from XFB copy counts (race arenas: Aurora's decoded count; the
  menu's and Garage's frees: phase 2).
- `app_worker.cpp` gives a job up on any access violation on W without checking the address.
- `app_fail`'s 46 stops (exit 70, not crashes) write no minidump. Not caught as crashes: `abort()` / std::terminate
  (Windows the CRT's, Linux SIGABRT) and Linux SIGILL. A second fault on another thread while a crash's box is up ends
  the process (Windows after the reporter's 3 s, Linux at once). Windows' `app_last_resort` box (not a crash's) runs on
  the game thread, whose window messages its modal loop dispatches. 13 `atexit` registrations in app/gfx/menu run in
  reverse order of registration.
- `app_step.c` `step_time_report` calls `qsort` with `step_time_cmp`: the pattern the ABI rule bans (a timing report;
  whether it reaches the CRT's qsort on Windows is unverified).
- A first start (no controller settings) keeps the adapter's thread enumerating HID devices each half second for the
  whole run (off the game thread; its time is said at the end).
- Win32 code inline across many units (no platform module); ARM gaps (`sim_ctx_switch` has no AArch64 version, per the
  review; unverified).
- land.sh's inputs and reference traces live in `~/projects/mode-notes/land/`, wincheck's output in
  `~/projects/mode-notes/wincheck/`. Outside `app_paths.h`: `menu-tune.txt` beside the program, the pipeline build's
  `<user-dir>/Logs`, the start file's last-run.txt.
- Linux's window: its input arrives at Aurora's presents (SDL's pump is on Aurora's thread), so it stalls while that
  thread does (a pipeline compile); X11 only (Wayland via XWayland); high refresh and the screen's rate unverified
  (Xvfb says 0 Hz); sound opens through PulseAudio (WSLg's server, gain 0) but heard output and PipeWire's own server
  are unverified; the `shot_writer` exit hang after an F12 and crt.cpp's Linux compile are fixed in aurora/live
  since f060005.
- Discord status: `showOnDiscord` has no Options row; a lobby choosing while its race waits for the relay says
  "choosing machines" where the launcher said "starting" (the view does not carry the lobby's `waiting`); no Join/Spectate buttons until accounts.
- Updates on Linux: `UpdateNix apply` (the AppImage file replaced; Velopack's library is read to copy UpdateNix out of
  the AppImage first: unverified), "Restart to update" there, a delta applied, an AppImage in a folder the player
  cannot write (Velopack then asks through pkexec) were never run; `IsPortable` for an AppImage is a reading of
  Velopack's Linux locator (unverified). The Linux channel's feed on GitHub (gh's upload of the Linux files to
  the home's draft, and `releases/latest/download/releases.beta-linux.json` read by an installed AppImage) was never run
  (only RELEASE_FAKE_NET's plan and a local feed). The live-feed check of a publish reads the Windows feed only. The bridge (`--bridge-launcher`) and the gh upload that
  replaced vpk's were run only through the fake network (`tools/release-test.sh`); that GitHub answers 404 for
  `releases/latest/download/FILE` of a repository with no release, or none at all, is read, not seen.
- Updates (README "The rehearsal: 0.6.5 -> native", 2026-11-20). Seen: 0.6.5's own Update.exe builds 0.7.0's full
  package from the 0.6.5 -> 0.7.0 delta (entries equal the feed's); a 0.7.0 copy downloads two deltas (0.7.1, 0.7.2)
  and Velopack builds 0.7.2 (entries equal); the take-over of a 0.6.5 launcher's data. Never run: `Update.exe apply`
  (from the 0.6.5 launcher or from native) and so the swap, the hooks under Velopack, the shortcuts and the stub:
  apply writes HKCU's Uninstall key (and removes the old app id's), renames and re-targets Desktop and Start menu
  shortcuts found by the shell's known folders, may install the prerequisite, and runs the hooks (the native
  `--veloapp-updated` writes HKCU\Software\Classes unless `PICONET_TEST_CLASSES` reaches it; the 0.6.5 launcher's
  `--veloapp-obsolete` writes `velopack\velopack_ID.log` in the known LocalAppData folder): it needs a separate Windows
  account (the README's plan). Open from it: the 0.6.x stub `ROOT\Piconet Launcher.exe` (vpk's title name) stays
  where it is (`app_install_hook` removes no stub); whether apply re-targets the old "Piconet Launcher" shortcuts is
  unverified (no Velopack Rust source on this PC; the portable rehearsal saw the old stub still start 0.7). Its
  removal waits on purpose for that rehearsal (the TODO in `app_install_hook` has the evidence). The VC++
  prerequisite is no longer declared (2026-11-20), so apply's prerequisite check has nothing to ask for; a package
  made before that day still declares `vcredist143-x64`.
  The HTTPS feed (GitHub): not rehearsed (a local HTTPS feed needs a certificate trusted by the account). A download cut by the program's end starts again at the next start unless its part is
  still there. Velopack patches right after the last delta arrives: a race started in those seconds runs beside
  `Update.exe patch` (about 5 s of one core). Options' update rows were
  never seen in an installed copy (no test installs one): greyed in every other copy.
- First start on Linux (native/deck-linux, 2026-11-20; README "The Linux first start and the Steam Deck"): the disc
  screen is drawn into the window by XPutImage on the program's own X connection and reads its keys, pointer, paste
  (CLIPBOARD) and drops (XDND, read there always) until SDL takes the window; the game's Disc folder (APP_PATH_DISC,
  Documents/Piconet/Disc) is looked in each second; the dialog before Aurora is SDL's (portal, else zenity) with SDL's
  pump run by the screen, then kdialog; none under gamescope. Proven in the private Xvfb at 1280x800 with a test client
  of its own (~/projects/deck-linux-work/tools/xdeck.c) and stand-in zenity/kdialog; never on a real desktop, a real
  portal or a real pad (the Deck test sheet asks for those);
  the real file dialog and a real pad on the disc screen were never run by a test (a window on the owner's desktop);
  native/setup's save and name steps over the demo race (`menu_setup.c`, Dolphin's save found and brought over) are
  not ported; the take-over copies the replays at the start, before the window (a large folder takes its time, once).
- THIRD-PARTY-NOTICES.md names every shipped part (and, since notices-1, the code derived from Dolphin and what is left
  of GXRuntime's, each derived file saying so in its header; the 49 Rust crates of Velopack's Update.exe and Setup.exe
  with their licences and copyright lines; the Visual C++ files' redistribution list). notices-1's second round
  (2026-12-09; fzgx-docs agent_docs/notices-1/TABLE.md has every shipped file, its licence and what is missing):
  SPIRV-Tools is not shipped (glslang ENABLE_OPT off), glslang's own SPIR-V header copies are named; dxcompiler.dll and
  dxil.dll shipped only in 0.6.0/0.6.5 (none in 0.7.x); the Rust standard library's third-party parts are named; the
  Linux AppImage's runtime (type2-runtime: libfuse LGPL-2.1 static, musl, squashfuse, zstd, zlib) and UpdateNix's 77
  further crates are named with their licences and copyright lines (harfrust and mina_core carry no licence file);
  the runtime's, musl's (version 1.2.5 inferred, not stated in the runtime) and squashfuse's texts and the Visual C++
  runtime's licence terms are in. The Build Tools' terms hold no "Distributable Code" section (they supplement a
  Visual Studio licence), so they are described, not repeated. Still missing, marked "[NOT YET HERE" in the file: the
  "Distributable Code" section of the Visual Studio 2026 product licence the builder holds, and where libusb's
  (SDL3.dll) and libfuse's (the AppImage runtime) sources are offered (LGPL section 6: the owner's decision). `tools/names-scan.py --notices` (release.sh's check of the files that leave the
  PC) refuses a shipped file that `tools/notices-files.tsv` does not map to a notices part.
- The old README's "What is where" lists `app_hfr.c` (does not exist) and misses most units; use the table above.
