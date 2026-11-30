# NETRACE.md: the first online race in the native program (branch native/netrace, 2026-11-14)

Goal: two native programs join a Quick Play lobby on a local piconet-service, get the match start, race each other
over the local relay through the core's relay session, finish, and report. Done means equal results on both sides
and no desync. Start: native/netlink 82380478 (the lobby link) with native/dev 4cb2490a merged (clean).

## How a race runs (what was built)

The race is M0's in-process lifecycle (app/M0.md) with the match start in place of the Solo page:

1. **Match start held** (net/net_lobby.cpp). The lobby session's `StartRace` effect (the checked `MatchStart`,
   encoded again as `ControlProtocol.Encode` writes it, and `RelayHost(start.relay)`) waits for the game:
   `app_lobby_race_match()`. A second start while one is held or raced is refused with RaceOver, as the launcher's
   "a game of this launcher was already running". A spectator's start is held and taken the same way, as a
   watched race ("spectate": app/README.md "Watching a running race").
2. **The demo hands back** (app/app_direct.c `online_ask`, once a frame from `app_mode_hook`): with a start waiting
   and the demo's race past its gate, the demo's race hands back (`sim_demo_end`), as a Solo race's request does.
3. **The launch text at the title request** (app/app_core.cpp `app_core_online_begin`): what the launcher writes for
   the race, `GameLaunchFile.Race` over `MatchFile.Build`:
   - the start's own keys (its `--config` file, or the flags' keys), as M0's race text;
   - `"bundle"` (`--bundle`), `"board"` (a status board file made as `AppState.WindowWithBoard` makes it: `View::Make`);
   - `"match"`: `{"match": <the MatchStart>, "relayHost", "delay" 0 (no added delay: native has no Input delay, 2026-11-15),
     "overclock": 6, "otherSounds": "quieter", "record": <USER/native-race/replays/yyyyMMdd-HHmmss-MATCH.fzrp>}`
     (Settings.RecordReplays on by default; `RecompLaunch.ReplayFileName`). APP_ONLINE_NO_RECORD=1 leaves it out.
   - read by the core's own reader (`ParseLaunchFile`), then M0's `EnterCore` (Shutdown + Init). Refused: the demo goes
     on and the lobby is told RaceOver.
4. **The race** runs through the core's relay session exactly where the recomp runs it: `app_core_session()` now also
   says yes for a match with a relay (`boot::GetRelay()`), so app_step.c's `core_session` (frame_entry.py `g_wait` at
   the start gate, `call1` before the first step, `extra_sync` before each of K further steps) calls `NetSync`:
   join, ready, go, inputs, official rows, prediction, rollbacks, catch-ups and holds, checksums, the race's end.
   Nothing of this is new code: it is the core's session.cpp/frame.cpp/schedule.cpp/relay_wire.cpp/udp.cpp, linked
   since M0. Host-side additions only:
   - **frames on the clock with `--lobby`** (app_main.c): a race over the relay follows real time (schedule.cpp), so a
     headless program with `--lobby` paces its frames at 59.94 like a shown window (loads stay unpaced, as before);
   - **the gate's wait** (app_step.c): a time limit of 150 s instead of 100000 calls (the relay waits up to 120 s for a
     slow game; a Joining session does not sleep), and the lobby served every 64 calls (`app_lobby_frame`: pings
     answered, frames read), as the launcher's link runs beside the game;
   - **the press of A** (app_step.c): frame_entry.py's entry press (control +0xA34 -> .bss 0x9F8 and 0xA00 |= 0x100,
     then 0) had no native port. The core's `PassTheFirstResultsPageInTime` / `LeaveTheResultsInTime` press A through
     it to pass a racer's results; without it a race's results would stand for ever.
5. **Reports** (net_lobby.cpp `ReportRace`): app_core.cpp maps the race's status board (`board::Mapping`) and hands its
   snapshot over field by field (`app_lobby_snapshot`: the lobby's C++ is C++17, the board's header C++20). The lobby
   makes it a `RaceSnapshot` as `BoardSnapshots.ToRace` does and calls `LobbySession::Report` on a new snapshot at
   most every 100 ms (`AppState.StartRace`). Every 10 s the log says the local racer ("report: step ..").
6. **The end**: the core's stop when the results are left (session.cpp LeaveTheResults -> RequestStop) is M0's
   hand-back to the title; at the title request `app_core_race_end` runs `Shutdown` first (the replay closed), reads
   the exit code (`EXIT_LEFT_RACING` -> RaceOver rejoinable, `AppState.KeepsTheRace`), sends RaceOver with the last
   snapshot (`app_lobby_race_over`), then enters the core with the start's plain options; the demo comes back.
   `raceDesynced` hands the race back the same way (`app_lobby_race_stop`), as the launcher stops its game.

**No change in port/core** (nor port/image, nor any generated row): the recomp is unchanged by construction. Every
change is in port/native/app (app_core.cpp, app_core.h, app_direct.c, app_main.c, app_step.c) and port/native/net
(net_lobby.cpp/.h). Starts without `--lobby` are unchanged by construction (the online paths are behind a waiting
start or `app_lobby_on()`), but for the gate's wait, whose limit is now a time (a playback's gate takes the go at
once: checked by the native playback below).

## Setup (local only; never play.piconet.live or the Fly stacks)

Scripts in the scratchpad `netrace/`: `server.sh`, `native.sh` (Linux), `nativew.sh` (Windows, D:\FZero\netrace-runs),
`race2l.sh` (two Linux), `racelw.sh` (Linux + Windows), `rc.sh` (the recomp's playback), `tools/stepcmp.py`,
`tools/statecmp.py`, `tools/boardread.cpp`.

- Server: integ-061's prebuilt Online.Server.dll (live's code 1f90567), `--control-port 47930 --relay-port 47931
  --no-announce --laps 2 --course 1 --vote-seconds 5 --choose-seconds 5 --allow-ai-inputs --builds-together
  netrace.builds`, started from a small folder, stopped by its PID.
  - `--allow-ai-inputs` is needed: live's relay refuses the "AI drives" record (debug.autopilot's, the bots' --ai) and
    stands the seat's latest input in, so every machine stood (the first run, r1: 8962 steps in sync, nobody moved).
  - `--builds-together`: the Linux and the Windows program are two builds (each is its file's SHA-1 three times); the
    file names both, so one lobby holds them.
- Natives: `--race-from race.win --demo --mute --bundle bundle-v065b --config base.json --user-dir DIR --lobby URL
  --lobby-name NAME --frames 10500` (175 s), base.json `{"widescreen": true, "debug": {"autopilot": true, "trace":
  ..., "traceStates": [0, 9000]}}`. Windows: no Aurora (no window), WSLENV with /w, at WSL's address.
- Bots: Online.Bots `--count 8 --build LINUX_BUILD --line 0.7 --start-voters 8 --expect 10 --no-checksums --ai
  --frames 9000`. 10 player seats, no CPUs (the lobby's CPU vote not taken).

## Proof

| Run | What | Steps both | Checksums differ | States differ | Results | Desync lines | Rollbacks |
|---|---|---|---|---|---|---|---|
| r2 | two Linux, 1 lap, bots --ai-steady | 5400 | 0 | - | equal (10 finish times) | 0 | 0 / 0 |
| r3 | Linux + Windows, 2 laps, bots --ai | 6805 | 0 | 0 of 6805 | equal | 0 | 0 / 0 |
| r4 | Linux + Windows, 2 laps, bots --ai, debug.testLagMs 60 on both | 6953 | 0 | 0 of 6953 | equal | 0 | 191 (depth 12 avg, 24 most) / 169 (5 avg, 24 most) |

- "Checksums": the core's `debug.trace` (step, kind, checksum, race clock), each step's last run (the official one),
  compared over every step both games ran. "States": `traceStates` (the machines' blocks and progress records),
  each step's last record, byte for byte. "Results": RaceOver's last snapshot, every racer's state, rank and time
  (r3/r4: seat 6 first in 46648 ms ... seat 7 last in 53808 ms; both sides the same bytes).
- r4's re-runs: Linux 9607 runs for 6953 steps (2654 re-simulated: 244 F + 2443 M), Windows 8837 (1883). The server
  counted 815 late inputs (the 60 ms test lag; 729 of them in the countdown), no desync.
- **The recomp check** (0.6.5 parts v065b, rollback-rc's runner and module): the replay each race recorded plays back
  in the recomp runner with every step equal to the recording:
  - r3 Windows' replay: 6809 of 6809 steps compared, 0 differed; the recomp's trace equals both natives' (0 of 6809
    and 0 of 6805 differ);
  - r4 Windows' replay: 6954 of 6954, 0 differed; r4 Linux's replay: 6953 of 6953, 0 differed; both recomp traces
    equal the Linux race's trace over its 6953 steps (0 differ).
- **The native playback** of r4 Linux's replay (Linux, a launch file's `replay`): 6953 of 6953 steps, 0 differed, its
  trace equal to the race's.
- **The flow** (r3, Linux side, the log's clock): link 0.26 s, lobby 0.54 s, 10 players 4.3 s, machines 4.3 s,
  match start 9.4 s, the core entered 9.9 s, joined 10.8 s, go 24.8 s (load + the course intro: the game's own), the
  finish at about step 4070, results passed by the core's A presses (15 s and 30 s), RaceOver 138.9 s, back in the
  lobby (status Watching: the bots' race still runs), the demo again.

## Performance (headless, both programs and the bots on this PC)

- Frame pacing: 59.94 a second on the clock (`--lobby`). r3, no rollbacks: race 61.9 s, fps 60 at worst (Linux and
  Windows), the longest frame 20.7/20.8 ms, 3 slow frames each; countdown fps 42-49 at worst (its first frames: the
  machines' paint, the undo log's start), the longest 311 ms (Windows).
- Rollbacks run sync (rollback_worker::SetNoContext) and whole (no per-machine lanes). r4 (60 ms test lag): Linux race
  fps 28 at worst, longest frame 837 ms, 227 slow frames, 53 catch-ups, 19 holds; Windows 36 at worst, 418 ms, 166
  slow, 3 catch-ups, 9 holds. Deep rollbacks (24 steps re-simulated whole, on the game's thread) are the stalls: fine
  for a small local race, not for 30 players at 60 fps (the rollback worker and per-machine rollback are owed).
- The undo log has no guard natively ("every page is compared before a frame's own step and the one after"): 1.0-1.5
  ms a displayed frame.
- The race's round trip reads 17 ms on the loopback: the session drains once a frame, as in the recomp.

## Missing (not built here)

- **Screens**: no lobby or race UI (the log only); the menu is hidden during the race.
- **Rejoin**: built (app/README.md "Leaving a running race and rejoining it"): the pause menu's LEAVE RACE over a race
  of the lobby keeps it (RaceOver rejoinable), the lobby's page offers REJOIN, and the launch text's `"rejoin"` takes
  the seat back through the core's catch-up. Not after the program itself ended (no race kept in a new process).
- **Spectating**: built (app/README.md "Watching a running race"): the lobby's running race is watched by a player in
  the lobby who does not race it, through the core's spectator; the watcher's pace behind live (Host::SetPace) is not.
- **The rollback worker** (a second context) and **per-machine rollback** (lanes): README-rollback.md.
- **The build identity**: the hello's build is the program file's SHA-1 three times (net_lobby.cpp OwnBuild); a
  Linux and a Windows program of one tree are two builds, raced together here only by the server's
  `--builds-together`. The replay header names no engine or module (Host::Recorder not answered natively). Line 0.7
  on the stack is M8's.
- **The live relay refuses "AI drives"**: tests need `--allow-ai-inputs` (a player's real pad needs nothing).
- The stat pack's values are not judged before a race (`StatPack.FromWire`), the start limit of 150 s
  (`AppState.WatchStartAsync`) is the gate's own limit only, and the "Stat pack not taken" / "Race did not start"
  words are not shown.

## Known desync: the demo before the race (found 2026-11-15, nativeland; fixed in native/fresh)

A native program's online race depends on the demo races it ran before the match start. After some demo courses,
every machine's block holds left-over words at +0x65c and +0x660 (traceStates' machine records, stride 0x81c):
`42a0001d 42700000` where a fresh start (and the recomp, which starts a new process for each race) has `00000000
00000000`. The race checksum then differs from step 0 on. The server logs `desync, checksums differ at frame 59` once a
second (the relay's default `--on-desync observe`: nobody is told), yet the finish results came out equal. Two natives
with different demo histories, or a native and a recomp player, are in that state.

- The proofs above passed only because both sides drew the same demo course (the title's draw).
- **Repro** (two Linux natives, local server, as netrace's set-up): scratchpad `nativeland/netrun2l.sh NAME LINUX_A
  LINUX_B 60` with `DEMO_A=1 DEMO_B=3 FRAMES=9600` (each native gets `--demo-course N`; the rest as `netrun.sh`),
  then `netrace/tools/stepcmp.py runs/NAME/A/core-trace.csv runs/NAME/B/core-trace.csv`: every step differs
  (d2: 6946 of 6946 on native/land 84af1168; d3: 7088 of 7088 on rbperf b7, so it was there before the landing).
  The same two programs with `DEMO=1` on both sides (netrun.sh r5, Linux + Windows): 0 of 7086 differ, states 0,
  no desync line, results equal, both replays equal in the recomp.
- Where to look: what the online start (app_core.cpp `app_core_online_begin`, the core entered again at the title
  request) leaves of the demo's race in main memory that the game's own race set-up does not write again; a fresh
  boot's race comes from race.win's block. M0's Solo races may share it (check one after `--demo-course 3`).
- **Fixed** (native/fresh, 2026-11-15; app/README.md, "A race in this process starts as a fresh boot's"). The cause:
  the course-spline workspace in the locked cache, which fn_1_8A1B4 copies into every progress record. A race of the
  lobby and a Solo race from the menu now start from the boot's main.rel .data/.bss, locked cache and heap 1. The
  repro (two Linux natives, DEMO_A=1 DEMO_B=3, FRAMES=9600) gives 0 of 6946 steps differing, states 0, and no desync
  line. A Linux native after demo 3 and a Windows native after demo 1 (netrun.sh with a per-side --demo-course) give
  0 of 6912 differing, states 0, and no desync line.

## Known desync: a race with a stat pack (found 2026-11-16, Replays; fixed in native/packfresh)

A race of the lobby with a stat pack raced most machines on the disc's stats: the racers are made in the frame the
core is entered for the race, before the core laid the pack (the frame's tick had been the demo's), and the pack
then stayed over the car data after the race. Two natives agreed with each other (both wrong), but not with the
recomp or a standalone playback of their own recording. Fixed: the race's frame tick once after the core is entered,
and the car data put back with the boot's state (app/README.md, "A race in this process starts on its stat pack").
Local server with `--stat-pack gx-unleashed.fzstats`, two Linux natives after demo 3 and demo 1: 6719 steps, 0
differ, states 0, no desync line; each recording plays standalone with 0 differing, and side A's in the recomp too.
