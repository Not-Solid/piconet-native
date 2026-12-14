# port/native/net: the lobby client

The native program's link to a coordinator: the launcher's player-facing C# (piconet-launcher 0.6.5,
`net/src/Launcher.Core`) ported to C++17, held to that C# by vectors that the C# itself records, over a WebSocket
that one network thread owns. This is milestone M4's first part (the online lobby): the program reaches a Quick Play
lobby and logs it. No screens and no races yet.

| File | What it is | Ported from |
|---|---|---|
| `lobby_checks.h/.cpp` | Checks every message from a coordinator before anything of it is kept or shown. A message is made whole where that loses nothing and dropped where it cannot be made whole. `Shown` cuts text in UTF-16 units, as C# does. | `Inbound/ServerMessages.cs` |
| `lobby_session.h/.cpp` | One Quick Play visit: the hello, the welcome, the lobby, the votes, the machine choice, the race start, its end, rejoining, watching, chat and notices, and the drop texts. The host passes in text frames and the player's acts. It gets back `Effect`s: a frame to send, relays to measure, a race to start, words for the player. | `QuickPlaySession*.cs`; the link's own part from `Inbound/CoordinatorClient*.cs` |
| `net_thread.h/.cpp` | The network thread: it owns curl (the WebSocket) and the relays' UDP round trips. Lock-free queues of text frames both ways and a wake-up; the frame thread never calls curl or waits. | `CoordinatorClient` (ClientWebSocket), `RelayMeasure.cs`, `RelayPing.cs` |
| `net_lobby.h/.cpp` | The host in the native program (`--lobby URL`): a `LobbySession` for each link, the lobby's changes in the log once a frame. C, for `app_main.c`. | `QuickPlaySession`'s host (the view models) |
| `net_feed.h/.cpp` | The program's updates, the bytes: a Velopack feed's files (the feed file, a package) fetched with curl or from a folder; a fetch stops while a race runs and goes on from its part. Not the lobby's; here for curl. C for `net_update.cpp`. | (the launcher left this to Velopack's .NET library) |
| `net_update.h/.cpp` | The program's updates, the deciding: Velopack's own C library (velopack_libc: look, deltas or full, patch, checksum, apply) behind plain C calls for `app/app_update.c`, with `net_feed` as its source of files. Windows only; elsewhere it says so. handbook/app.md "Updates and the package". | `Launcher.App/Updates.cs` (UpdateManager) |
| `third_party/` | `curl-config.sh` and its output `curl-linux/curl_config.h`: curl's configure step for Linux, done once | |
| `tests/` | The C# recorder, the vectors, the C++ tests (below); `lobby_probe.cpp` (the link without the game) and `ws_edges.py` (the transport's edges). | |

## The link (`--lobby`)

```
piconet-native --disc DIR --race-from RACE.win --demo --mute --frames 30000 \
               --lobby ws://HOST:47810/ws [--lobby-name NAME] [--lobby-chat TEXT]
```

The program connects, says hello and joins Quick Play. It writes each change to stderr: the status, the lobby
(players, votes), the course vote, the course drawn, the machine choice, the lobby's pings, chat lines, notices,
relay measurements and the match start. With `--demo` and `--bundle`, a match start is raced: the demo hands back,
the core is entered again with the launch text the launcher writes for the match, the race runs through the core's
relay session, its board's snapshots go to the coordinator and its end as RaceOver, and the demo comes back
(NETRACE.md: how, the proof against a second native program and the recomp, what is missing).

- **Hello.** Name `--lobby-name` (default `NATIVE`), line `0.7`, mode words api 2 (the core's mode files are 0.6.5's).
  The build is the program file's SHA-1 three times (`image/module/runner`, as a launcher names a build): the
  native program is all three. The server puts one build in a lobby, so simulated players join with
  `Online.Bots --build` set to that text. *Open (M8)*: what the native build identity should be once the stack
  accepts line 0.7.
- **One session for each link.** When a link drops, the session ends with its Dropped words. The thread connects
  again (1 s, then doubled to 30 s, a fifth either way, starting over after a link that held 30 s). The next link
  gets a new session and a new hello. A session's Close or SentHome closes the link for good.
- **The thread.** curl in CONNECT_ONLY mode: `curl_easy_perform` does the connection and the handshake (10 s at most,
  given up at once when the program stops; open only on the handshake's 101 answer: a test that reached a local
  program's HTTPS port, not a coordinator, had perform say OK and the first receive fail, 2026-11-17). Then `curl_ws_recv`/`curl_ws_send` without blocking, the thread waiting
  in `poll` on curl's socket, a UDP wake-up on the loopback and the relays' sockets (one pass a second when idle).
  - Frames that come in parts (`CURLE_AGAIN`, `bytesleft`) and fragmented messages are put together. A message is
    cut one byte past 1 MiB; the session then closes the link.
  - Sends in parts are given again from where they stopped.
  - A ping goes after 20 s with nothing sent (`kKeepAliveSeconds`). A link with nothing heard and nothing sent for
    60 s is taken as gone.
  - Pings and pongs go only between whole frames. curl's own answer to a ping is off (`CURLWS_NOAUTOPONG`): it sent
    a pong from inside `curl_ws_recv`, also into a text half sent.
  - Relay measurement is `RelayPing` in C++: five pings of the relay protocol, each waited for half a second, all
    relays at once, the median of the ones answered.
  - When the program ends (its `atexit`), the link is closed with a close frame and the thread is joined.
- **TLS.** `wss://` uses Schannel on Windows (the system's certificates; a revocation server out of reach is not a
  refusal). On Linux it uses mbedTLS, with the CA bundle that curl's configure step found (`/etc/ssl/certs/...` on
  this PC). `PICONET_CA_BUNDLE=FILE` names another bundle (tests: a server's own certificate).

### The libraries (build: `tools/fastbuild.py`, `net_units`)

curl and mbedTLS are compiled from their release sources, statically, into the program and into `lobby_probe`. Each
release is downloaded once into a new folder of its own, `~/projects/native-dev/third_party-src/NAME-VERSION/` (the
archive, its checksum or signature, and `src/`, the archive unpacked), and is only ever read: nothing of curl's or
mbedTLS's own build scripts runs (`NET_CURL`, `NET_MBEDTLS` name other unpacked trees).

| Library | Version | From | Checked |
|---|---|---|---|
| curl | 8.23.0 (2026-10-14) | https://curl.se/download/curl-8.23.0.tar.gz | SHA-256 `e3de77cfa6367083c776a26647fc9f633b538c06c3baa73d931a252ac8f72b49` (curl.se/info); `curl-8.23.0.tar.gz.asc`: a good signature by Daniel Stenberg's key `27ED EAF2 2F3A BCEB 50DB 9A12 5CC9 08FD B71E 12C2` (https://daniel.haxx.se/mykey.asc, the key curl.se's download page names) |
| mbedTLS | 3.6.7 LTS (2026-07-07) | https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.7/mbedtls-3.6.7.tar.bz2 | SHA-256 `a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6` (the release's `mbedtls-3.6.7-sha256sum.txt` and its notes; mbedTLS publishes no signature) |

- curl, HTTP only, without cookies, AWS signing or the header API (`NET_CURL_OFF`).
  - Windows: Schannel and SSPI (the system's TLS and certificate store, kept current by Windows Update), with
    `third_party/curl-win/curl_config.h`: curl's own `lib/config-win32.h` with its guard for MSVC 2010-2013 taken out
    (curl-config.py `--win`). Since 8.17 HTTP_ONLY is CMake's alone, so the other protocols are turned off by name
    (`NET_CURL_HTTP_ONLY`, the same set as the Linux header's). Extra system libraries: advapi32, crypt32, secur32,
    bcrypt, iphlpapi.
  - Linux: mbedTLS 3.6.7, with `third_party/curl-linux/curl_config.h`. `third_party/curl-config.py` fills curl's
    `lib/curl_config-cmake.h.in` as CMake's configure_file does, from the values CMake probed here for 8.15.0-DEV (the
    header before) and five names new since then, read in curl's CMakeLists.txt and decided by hand: HAVE_FCHMOD,
    HAVE_LOCALTIME_R, HAVE_NETINET_IP_H, HAVE_THREADS_POSIX and USE_RESOLV_THREADED (the threaded resolver, as 8.15's
    USE_THREADS_POSIX gave). The other 18 new names stay undefined (NTLM now opt-in, Apple, GSS, c-ares, HTTP/3
    proxies, memset_s/memset_explicit, which this glibc lacks). Checked: over 8.15's template and header the script
    gives that header again, byte for byte.
  - Again after a new curl: `python3 -I third_party/curl-config.py NEW/lib/curl_config-cmake.h.in
    curl-linux/curl_config.h OUT [--define NAME=VALUE]` (the names it calls new are to be read and decided), and
    `curl-config.py --win NEW/lib/config-win32.h curl-win/curl_config.h`.
- mbedTLS 3.6.7 with its default configuration (`include/mbedtls/mbedtls_config.h`): TLS 1.2 and 1.3. The disc
  checks' SHA-256 on Linux (`disc/disc_sha256.c`) is the same library (one mbedTLS in the program).
- **Licences** (for [[gpl-source-on-command]]: the runner's source archives ship these trees as they were downloaded):
  - curl: the curl licence (MIT/X-style; `COPYING`): keep its copyright notice and permission notice with the program
    (a line in the shipped notices).
  - mbedTLS: Apache-2.0 OR GPL-2.0-or-later, the user's choice (`LICENSE`). Taken under Apache-2.0: its `LICENSE` and
    any `NOTICE` go with the program; the program's own files are MPL-2.0, which may be combined with it (MPL-2.0
    section 3.3, a Larger Work).
  - Neither asks for more than the notices; the source archive should carry the two release archives (or `src/`) and
    these lines.
- Before (to 2026-11-15): Dolphin's Externals, curl 8.15.0-DEV (in the range of CVE-2025-10148, the WebSocket masking
  fixed in 8.16.0) and mbedTLS 2.28.0 (past its end of life).
- **The game's C library names.** The game's tree defines `qsort` (dol/qsort.o, guest code over guest addresses),
  `floor`, `ldexp`, `fwide` and `sqrt` as its own functions. In this static link, a call from curl to one of them
  would reach the game's. curl's only `qsort` callers (cookies, AWS, the header API's nextheader cache) are compiled out. A check edge
  (`net/libc-check.stamp`) refuses any net object that names one of them.
- **Windows calls.** The program's own C units are winabi's (the SysV convention). The net code is plain Windows
  C++: it calls none of them. It has its own `net_sha1_hex`, which is `app_sha1.c` built again. `app_main.c` calls
  it as a host function.
- **Size.** Text of the objects: curl 0.58 MB, mbedTLS 0.79 MB (8.15/2.28: 0.48 and 0.63), the lobby's C++ 0.57 MB
  (mostly the generated codec). Against the build before (native/land 39b3bda5): the stripped Linux program +0.25 MB,
  the Windows one -0.09 MB (the protocols turned off by name).

### Limits

- curl's Schannel send waits inside curl until a TLS record (16 KiB at most) is written whole. On a stalled link it
  stops the network thread there, not the frame thread. Lobby messages are a few KiB, so this happens only when the
  link is already dead.
- The relays' names are looked up with a blocking `getaddrinfo` on the network thread. A relay is an address or a
  name that resolves at once.

### Testing the link

```
# the edges, with no server: fragments with a ping between them, a 300 KiB text in pieces, the cut past 1 MiB, a
# 12 MiB send in parts, the keep-alive, two drops and the doubled wait; exit status = failures
python3 -I port/native/net/tests/ws_edges.py 47940 OUT/linux/lobby_probe --raw ws://127.0.0.1:47940/ws 16 2
# over TLS: a certificate of its own (openssl req -x509 ... -addext subjectAltName=DNS:localhost,...)
WS_EDGES_CERT=cert.pem WS_EDGES_KEY=key.pem PICONET_CA_BUNDLE=cert.pem python3 -I ... wss://localhost:47940/ws 16 2
# Windows: lobby_probe.exe to WSL's own address (WS_EDGES_BIND=that address; the localhost forwarding stalls), the
# environment through WSLENV=PICONET_CA_BUNDLE/w (/w: WSL to Windows; /u is the other way)
```

Against a local server (never the live one or the Fly test stack): a built `Online.Server.dll` from a
piconet-service checkout. Start it from a small folder with `--control-port P --relay-port P+1 --no-announce`.
Then start the program or `lobby_probe URL NAME SECONDS [CHAT]`, and `Online.Bots.dll --server ws://127.0.0.1:P/ws
--count 9 --build BUILD --line 0.7 --start-voters 9 --expect 10`. BUILD is the program file's SHA-1 three times,
joined by `/`. Ten players open the vote, and a match start comes after the machine choice (about 57 s). A Windows
program reaches a WSL server at WSL's own address, which also carries the relay's UDP.

## The menus' link (lobbyui, 2026-11-15)

With `--menu`, `--lobby URL` starts the menus' link (`app_lobby_start_with(url, name, 1)`): the session is idle
(`SessionConfig.idle`: no queue at the welcome; the player picks on the Online pages) and asks for the players' list
(`playersList`: Hello.players). `--lobby-queue` keeps the old behaviour (into Quick Play at the welcome).
- `LobbySession::EnterQueue()` (ANY LOBBY) and `JoinLobby(id)` (a Quick Play lobby by id, the racer as the queue's:
  machine, look, setting, custom, emblem). A join refused (no_such_lobby, lobby_full, lobby_closed,
  machine_not_allowed, stat_pack_refused) is kept for the screens (the launcher's ChosenLobbyRefused words). Leave
  while idle goes back to "Online".
- `CheckedPlayers` (this program's own rule, 5000 at most) and `CheckedStatus` (a port of Checked(ServiceStatus)).
  `Checked` still drops the players' list, so test_checks keeps its parity.
- `StatusFeed` (net_lobby.cpp): GET /api/status on its own thread (curl easy, 5 s apart, 4 s timeout, 1 MiB at most),
  only while an online page shows; ws -> http, wss -> https.
- The Host fills `menu_online_view` (menu/menu_online.h): the status's lobbies, the player's lobby (roster: NEXT
  RACE, then the race's seats in live places), the chat lines into two rings for the sidebar, the start vote (READY:
  yes by default, sent once per gathering while voting is open), emblem keys (FNV-1a of the base64).
- No server or protocol change: the 0.6.5 server (and feat/emblems) already has status, JoinLobby by Quick Play id,
  the players' list and global chat.
- Tests: run.sh passed then (6310 checks, 11 sessions, 7668 chat masks); with custom lobbies (2026-11-17): 6310
  checks, 13 sessions, 7668 masks, 831 rules cases, 0 differences; with a host's own mode (2026-11-20): 927 rules cases.
- `app_lobby_set_racer` (the machine kept in settings.json "racer"): the hello's racer at the start, and a Garage
  visit from the lobby to LobbySession::SetRacer, told at the next machine choice (MachineChoice), as the launcher.
  A custom's machine on the link is its pilot's (`PutMachine`), not the stock machine settings.json keeps beside the
  custom: the lobby's sheet sends the pilot's machine for a custom, and MO_ACT_MACHINE keeps the custom only when the
  machine sent is the racer's (0.7.33's "a custom chosen races the pilot's machine", custom-1).
- **The lobby's votes** (lobbyvote, 2026-11-15): the Host fills the view's course vote from the session's
  CourseVote (the options, their VoteCards: laps, a spicy card's badge and line), CourseVotes (the counts and who has
  voted; Hello.voteCounts was already asked) and CourseChosen (the option drawn; "Random course" turns into the course
  it drew, with the result's card), the course names from protocol/courses.toml (`course_names.g.h`, as CourseNames.Name);
  the CPU vote (Quick Play's cpu-fill is the vote unless the rules or the lobby say otherwise, the launcher's
  LobbyViewModel.CpuFill; "n of m" with m the start's majority, StartVotesNeeded); the machine choice (ChoiceOpen:
  the machines, the start machine, the one sent). Acts: MO_ACT_VOTE (VoteCourse), MO_ACT_CPU (VoteCpuFill: kept as
  the player set it, no by default, sent while the lobby gathers as READY is, since the server takes it only then and
  clears it at each race's end), MO_ACT_MACHINE (MachineChoice: another machine than the Garage's custom build races
  that machine stock, as the launcher's Garage pick). A Garage visit that ends while the choice is open sends the
  Garage's machine at once.

## LAN (removed 2026-11-17)

LAN play (Online > LAN: the servers heard on UDP 47800, a join by address, the link re-pointed at a LAN server and
back) was removed on 2026-11-17 by the owner's decision; a separate LAN server program is the later way. The last
tree with it is native/dev at 4ab59999 (it came in with native/lanplay, 0c1a7ebd).

## Custom lobbies (customlobbies, 2026-11-17)

The launcher 0.6.5's custom lobbies, on the menus' one idle link (Quick Play and custom lobbies share it; the launcher
makes a visit per page, `QuickPlaySession.Custom`, and the only difference is the status in no lobby:
`SessionConfig.idleText`, "Online" here, "Custom lobbies" in the recorded custom scenarios).
- **The session** (`lobby_session.h`, QuickPlaySession.Custom.cs whole and its branches in .Received.cs/.cs):
  `Browse` (BrowseLobbies; asked again at a welcome while on), the list (`Lobbies`, `QuickPlayRules`,
  `OfficialModes`: LobbyList's, the last two kept when a list leaves them out), `CreateLobby` and `JoinCustomLobby`
  (the racer as RacerToSend), `SetLobbyRules`, `Kick`, `ChooseTeam`, `StartLobbyRace`, `LeaveLobby` (back to the
  browser, the link kept), `LeftReason` (kicked, closed), `LobbyRefusal` (CustomLobbyRefusals' codes),
  `CustomName`/`CustomLocked`/`InCustomLobby`/`IsHost`, `HostPack`, and `MachineSetting` (a custom lobby's raced
  range). `Leave` stays Quick Play's (LeaveQuickPlay); the Host calls `LeaveLobby` in a custom lobby. The server
  treats both alike (OnLeave).
- **The rules** (`custom_rules.h/.cpp`, namespace `rules`): CustomRules (Summary, AllRules, Said, ValueText,
  ParamsLine, CoursesLine, MachinesLine, CustomsLine, Range), RuleRows as one `Row` type with its kind,
  ModeParamRow, HostRuleRows (ForLobby, Write), LobbyRulesEditor as `Editor` (no UI), CustomLobbiesViewModel's texts
  (RowOf, StageText, RefusalText, LeftText, DefaultName). The host rules table is the protocol generator's
  (`generated/host_rules.g.h` from rules.toml), not a copy. Left out: a host's own stats file (Choose file...): the
  native program has no file picker for it. Its row stays, so it can be added.
- **A host's own mode** (presets-own-mode, 2026-11-20): Launcher.Core HostModeFile as `host_mode_file.h/.cpp`
  (`ReadModeFile`, `ModeFileOf`: the size rules and the three refusals word for word, "That file can't be read.",
  "That file is too big for a mode.", "Not a mode: " and the compiler's first error), compiled with port/native/fzmode
  (the server's compiler, by hash; its C API gained `fzmode_source`, `fzmode_param_type/rule`, `fzmode_terms_racers`,
  `fzmode_terms_course_list` for this). GameModeRule's File, Take, FileChosen, ServedChosen and the editor's FileChosen
  branches (its parameters on their defaults, the rules it owns, its racers and courses, Rules with `modeFile` and
  `modeValues`, the Summary led by the file's name) are `rules::Editor::Take`/`File`/`FileChosen`. No file picker: the
  path is a mode of the player's own Modes folder (menu_mode_row.path) or a script's `modefile=`. Since native/dev's
  719314ca the native fzmode's tables are the pin's (64f7c59), so it takes 64f7c59's `progress` words, which the 0.6.5
  launcher's compiler refuses ("Not a mode: line 31: 'progress' is not a word of api 0.6.5"): the recorded rules cases
  take their mode files from protocol 13875ef (`MODES_PROTO=.../protocol-13875ef/protocol run.sh record-rules OUT`),
  which has none of them.
- **The view and acts** (`menu/menu_online.h`, filled by net_lobby.cpp's Host): the Online page's line
  (`custom_line`: the last list's count), the browser (rows by `menu_online_custom_lobby`, `custom_empty`,
  `custom_notice`, `custom_status`), the editor (rows by `menu_online_rule(MO_RULES_EDITOR, ...)`, stepped or set by
  `MO_ACT_RULE_*`), the lobby's bar (`custom`, `custom_name`, `host_name`, `is_host`, `host_can_edit`,
  `rules_summary`, All rules by `menu_online_rule(MO_RULES_LOBBY, ...)`, `lobby_notice`, `teams`, per member `host`,
  `kickable`, `team`, `team_changes`), and `cpu_fill` (LobbyViewModel.CpuFill: `cpu_vote` follows it). Acts:
  MO_ACT_BROWSE, MO_ACT_CUSTOM_JOIN, MO_ACT_EDITOR_NEW/EDIT/CANCEL, MO_ACT_CREATE, MO_ACT_SAVE (SaveRulesAsync's
  rules), MO_ACT_RULE_STEP/SET/TEXT/COURSE/PICKER, MO_ACT_START_RACE, MO_ACT_KICK, MO_ACT_NEXT_TEAM; MO_ACT_LEAVE in a
  custom lobby is LeaveLobby. A custom lobby's race starts as Quick Play's (the match start path is unchanged).
- **The test hook** `--lobby-script FILE` (app_main.c; `app_lobby_script`): the menus' link with no menu, and the
  file's lines played one at a time through the same acts. Lines: `wait connected|listed|lobby|gathering|racing|raced|out|rejoinable|offered
  [SECONDS]` (default 120), `after SECONDS`, `browse 1|0`, `create KEY=VALUE ...` (the create face, the keys on its
  rows, CREATE), `edit KEY=VALUE ...` (Edit rules, Save), `join ID [PASSWORD]`, `join-named NAME [PASSWORD]` (a listed lobby by its name), `start`, `leave`, `kick ID`,
  `team ID`, `cpu 1|0`, `ready 1|0`, `queue`, `say TEXT`; and (2026-11-20) `editor new|edit` (the editor opened, nothing
  sent), `set KEY=VALUE ...` (keys on the open editor), `send` (its CREATE or Save), `preset-save FILE` (menu_online_preset's
  body into FILE), `preset-load FILE [MODEFILE]` (as the page: MO_ACT_RULE_MODE_FILE of MODEFILE first, then
  MO_ACT_PRESET_LOAD of FILE's body; the log says whether the rules sent are those of its preset-save). Keys: `name=`,
  `password=`, `locked=0|1`, `mode=NAME` (an official mode), `modefile=PATH` (a host's own .fzmode:
  MO_ACT_RULE_MODE_FILE; the script waits for the file read apart, `ModeFileWait`, as `preset-load` does), `fixed=COURSE`, `param:NAME=VALUE` (the mode's parameter by name or label), `rule:NAME=VALUE` (a
  host rule). A value is a number, a choice's word, a name ("Off", "By course", "Unlimited"), on/off, or LOW-HIGH.
  Words with spaces go in quotes. The log says each line (`lobby N.NNN: script: line N: ...`), the editor's summary
  and what it sends, the list, and the lobby as the server states it (its rules echoed).
- **A host's own mode on the link** (2026-11-20): MO_ACT_RULE_MODE_FILE (arg the path) reads and compiles the file
  (ReadModeFile) on a thread of its own (`ModeFile`; a thread that does not start: read where it is asked) and the next
  frame after it is done Takes it (`ModeFileFrame`, logged with "(N ms apart)"; measured 0.4 to 1.1 ms for the shipped
  modes, 1.9 ms for 60000 characters). Meanwhile the view's `editor_mode_reading` is set, a preset loaded waits for it
  (`presetAfterFile`), and closing or opening the editor or another mode drops the reading. A refusal goes to the view's `editor_mode_note` in HostModeFile's words and the choice
  stays. `editor_mode_file` (the file's name while it is the choice), `editor_mode_served` (the lobby's own mode as the
  server holds it is the choice: Edit rules on a host-mode lobby keeps it and sends it again by its hash, no file). The
  server's refusal of a create or a save that is the mode's (bad_mode: ModeChecked's words, e.g. "too many mode files at
  once; wait a little and try again", "this server has as many lobbies racing a host's own mode as it takes; try later";
  bad_rules for the host's pack file or fixed course against the mode) lands there too as "LABEL: the server's words"
  ("Mode not taken: ...", "Rules not taken: ..."). The note goes with the next choice of a mode. The log writes a
  modeFile as its size and first line, and says the file's hash beside what the editor sends.
- **Presets' link side** (2026-11-20; the menu stores the files): `menu_online_preset` (app_lobby_preset) writes the open
  editor as one line of JSON: `{"mode":NAME,"modeFile":FILE,"modeHash":HASH,"values":{PARAM:CELL,...},"rules":{RULE:VALUE,
  ...},"statPack":CHOICE}` ("modeFile" only for a host's file, its name never its text; "modeHash" left out for no mode;
  "values" by parameter name, a real's bits; "rules" Rules().values, those that differ from Quick Play's; "statPack" the
  stats choice's word when the mode has one; never the name or the password). MO_ACT_PRESET_LOAD applies one: the mode
  by name among the official ones (or the lobby's own, or "Quick Play rules" on a server with none); a body with
  "modeFile" keeps the file the page took first (the editor's file must be that name); the values by parameter name (a
  name gone dropped, a value brought into range: `Editor::SetParamValue`), the rules by name (`Editor::SetRules`: each
  row as ForLobby makes it, the rest Quick Play's). A mode not offered leaves the editor as it was: "Mode not taken: NAME".
  The members are written in a fixed order (mode, modeFile, modeHash, values in the mode's order, rules sorted by name,
  statPack), so that equal settings are equal strings. `menu_online_preset_default` (app_lobby_preset_default) writes a
  new lobby's editor on this server the same way (the create face's: its first official mode on its defaults, Quick
  Play's rules); 0 until a lobby list came (the server's modes and Quick Play rules arrive with it). The store of the
  files is app/app_presets.cpp (app/README.md "Presets"). Script: `preset-default FILE` writes that body into FILE (and
  keeps a fresh editor's rules for `preset-load FILE`'s check); `preset-load` also says whether the editor's body after
  the load is the file's ("its body again: same").
- **Proved end to end** (2026-11-20, a local server; the small logs are in ~/projects/presets-own-mode/evidence):
  the host (a copy of the owner's data plus Modes/tick-tally.fzmode) created a lobby with that file and a value off its
  default; a joiner with no such file joined by `join-named`. Server: "match m6: mode Tick Tally (558b84960324), 1 laps,
  CPUs always", no desync. Both clients' replays (version 9) carry the mode's package, its sha256 the hash, the values
  [1,3,2]; both clients' last results are equal. The joiner's recording played in a fresh process on its own folders
  (no mode file; a launch file's `replay` with `"scrubber": false`): "the replay ended at step 4906; 0 steps differed",
  results the recording's. Not shown: the same recording played from the menu's Replays (the scrubber on,
  APP_REPLAY_END_QUITS=1) in a hidden wincheck run: twice its log went quiet after "undo log: guard on" and the
  170 s cap ended it (not looked into; lockstep and --free alike).
- Server side: a custom lobby's official modes need the server's `--quick-play FOLDER` (protocol/quickplay:
  `lobby_modes`); competitive needs its stat pack (`--stat-pack`). CPUs come from the mode's `cpus` word: with
  `cpu_racers` Always the race's seats are the lobby's racers (CpusFill), with no vote. The host alone can start
  (OnStartLobbyRace: the host, the lobby forming, one member present).

## Told (native/onlinesay, 2026-11-17)

What the player is told when the link ends or changes something without their doing: before this, the reasons went
to stderr only. The Host keeps one line (`Told`, `Tell`/`Untell` in net_lobby.cpp) and the view carries it
(menu_online.h `told`, `told_id`, `told_ms`, `told_race`, `told_home`); menu/menu_told.c draws it.
- **The words are the launcher's** (lobby_session.cpp's texts, QuickPlaySession's): "Desync detected" (Desynced);
  RequeuedText for each cause, "Connection too slow for this race · watching", "No race server · the lobby tries
  again", "Race server not started · back in the lobby" (the session's own `Effect::Kind::Requeued`, the native
  host's: the C# set it only as the status, which the next lobby state replaced before anyone read it, so the test
  vectors leave it out); RemovedText for QuickPlayEnded ("Servers at capacity", a retired server's own text); the
  Dropped words ("Lost the connection to the server", "Disconnected by the server · ..."), only while the player was
  in a lobby, the queue or a race (an idle link's drop says nothing: it connects again by itself); a `bad_version`
  error's own message.
- **Kept** as the launcher's AppState.Problem: until the player acts (the queue, a join, a custom join or create, a
  leave) or their next race starts (`app_lobby_race_taken`). The same words while they stand stay the same
  line. `home`: it ended the lobby or the queue (sent home, a drop, bad version): the Quick Play lobby's page goes back
  to Quick Play. After SentHome the session is stopped first, so the link's close is no drop over the server's words.
- **The race's relay gone** (native/netwait, `app_lobby_race_link`, kind `race link`): "Lost the connection to the race ·
  trying to get back · N" over the race while the core's count runs (the server's own words as its base when the
  link dropped too), changed in place each second (the same id), its base kept as the reason once the race is left,
  taken down when the relay is heard again (app/README.md "A race whose relay is gone never stops the picture").
  **A race's normal end is no loss** (native/lobby-faults, 2026-11-19): the server ends a match and its relay goes
  silent by design (a seat asking again is answered "over"); the core only learns that by asking again after a second
  of silence, so before this every online end told the line (a racer for a frame before "over" came back; a watcher,
  whose game is stopped once the lobby moves on, kept it as the standing reason through the next vote). Now, once the
  lobby has moved on from the race (`WatchFrame`: its race is another match or none, and this player is not still
  racing in it: the server's straggler rule lets a late racer run on while the lobby forms again, and a real loss there
  is still told), the relay's silence is not told (`raceDone`) and a standing `race link` line is taken down.
- Kicked and lobby closed stay the custom browser's notice (`custom_notice`, CustomLobbiesViewModel's LeftText).
- **A watched race** (`app_lobby_race_taken` with a spectator's start): told nothing of its own since the lobby
  redesign (2026-11-19): the lobby page's plate says NEXT RACE, after this race (menu_lobby.c), and the old line
  ("Watching this race · you race the next one", kind `watching`) stood over the middle of the watched picture and its
  results (the tour's fault). A requeue's reason standing at that start ("Connection too slow for this race ·
  watching") is still kept and stands over the watch.
- **The run that shows it** (2026-11-17, local servers, online30's server-bin integration/0.7; ~/projects/online6a
  tools/arun.sh and wrun.sh): Linux headless with the menu: `--role coordinator` gave `told (requeued): No race server
  · the lobby tries again`, kept through the lobby's next states; `--allow-debug --on-desync disconnect` with the
  native's `debug.alterStep 400` gave `told (desynced): Desync detected`, the game stopped, the lobby's page saying
  it; `--retired TEXT` gave the server's text at the hello; the server stopped during a race and in the lobby gave
  `Lost the connection to the server` (over the race; in the lobby: `menu online: out of the lobby`, Quick Play's
  page). A hidden Windows run (wincheck, paced, shots 2100 and 3000) showed the strip on the lobby's page and on
  Quick Play after the drop.

## Notices and the message of the day (native/onlinenotices, 2026-11-17)

The server's notices as Launcher.App's NoticesViewModel treats them (deploy/fly/OPERATIONS.md "Notices to players").
The Host's `Banner` (HearNotice, HearReplayed, MO_ACT_NOTICE_DISMISS) fills the view's `banner`, `banner_tier`,
`banner_id`, `banner_ms`, `banner_stays`; menu/menu_told.c draws it.
- **info**: a chat line only (Social's chat, the notice colour; the corner mark's dot).
- **notice**: also the banner for 10 s (BannerTime). **warning**: the banner until the player closes it, and the
  window's flash (`notice_flash` counts it). **urgent**: also its own tone (`notice_tone`). Both through Attention
  (below). A banner is replaced only by a tier as high or higher, as the launcher's.
- **Closing**: opening Social (the bell's place: the notices are its chat lines) closes the banner; its id is kept for
  the program's run, so a replay of it never shows it again (NoticeLog.Dismiss, but in memory: no notice list is kept
  across starts yet).
- **Replayed** (RecentNotices at a welcome, the server's last hour): the newest warning or urgent one not closed is the
  banner, with no flash or tone; never a chat line.
- **Where**: the banner on every menu page but the title view and the drive, and over a race for its first 10 s (no
  closing it there).
- **The message of the day**: CheckedStatus keeps `motd` as ServerMessages.Motd checks it (an id, a text that shows,
  a tier of the four), and the view's `motd` shows it on the Online page under "MESSAGE OF THE DAY" while the status
  feed has it (the launcher's Home well). The server also sends it as a notice chat line at the welcome.
- **The run that shows it** (2026-11-17, ~/projects/online6a b1, w2; a local server with FZGX_ADMIN_KEY, the service's
  admin.sh `--server --key-file`): a warning sent before the program connected came back replayed as the banner; info
  a chat line only; a notice under a standing warning no banner; Social opened closed the warning (`banner closed`);
  a later notice a 10 s banner; urgent a banner with the tone counted. A hidden Windows run showed the warning banner
  and the message of the day on the Online page, and the banner on the lobby's page.

## The official server (native/onlinerest, 2026-11-17)

Online's address when the start line names none: the launcher's `Settings.QuickPlayServer` (the player's `server`,
else the official one; none with `noServer`), app_main.c `official_lobby`. The official address is built in:
`APP_OFFICIAL_SERVER` (app_core.h), wss://play.piconet.live/ws.
- **`--lobby URL` always wins**, as before; the menu-dev start file keeps its `--lobby` (the test stack). When the
  owner's build starts using the official server is the owner's decision: nothing here changes a start file.
- **The rule: a package's player start only.** The mechanism is in force when the start has none of the words that
  say what a start runs (entry_cpu.c `app_start_is_player`), is not hidden (`app_start_hidden_env`: RECOMP_NO_SHOW,
  AURORA_HIDDEN_WINDOW), the copy is Velopack's (app_install.h `velopack`: Setup's install or Velopack's portable zip)
  and PICONET_NO_LOBBY is not 1. Why this and not "installed" alone or a word alone: every test, tool, gate, hidden or
  headless run and the menu-dev start file either says what it runs (--disc, --demo, --menu, --race-from, --config
  ...) or is hidden or is no package, so none of them can reach the real server by this change, while a player who
  installed the program gets Online with no start line at all, as the launcher's players did.
- **The test word `--lobby-official`** runs the same choice in any copy, but there the built-in address is never one:
  the official server is `PICONET_OFFICIAL_SERVER` (a ws:// or wss:// address: a local server) or the settings'
  `server`, else no server. `PICONET_OFFICIAL_SERVER` stands for the built-in address in a player's start too.
- **Settings** (read as SettingsCheck.Sound and SettingsFile.Load): `noServer` true, or a `server` that is no ws:// or
  wss:// address (SettingsCheck.IsServer: `app_server_address`), is no server at all, never the official one in its
  place; a blank `server`, or one a launcher stored for the official server (the two former Fly coordinators and
  the official address: `app_server_official`), is the official server. Options' ONLINE "Server" (Official / Custom /
  None) and "Server address" write them (app/OPTIONS.md); read here once, so a change applies from the next start. Not ported: a settings file that cannot be read meaning no server
  (the native's reader starts from the defaults).
- **Said in the log**: `app: lobby: the official server ... (a package's player start)`, `the player's server ...`,
  `no server (...)`; with nothing in force, nothing is said and no network thread starts.
- **The runs that show it** (~/projects/online6c runs/e1, e2, e3; Linux headless): e1 without `--lobby` and without
  the word: no `lobby` line and no network thread (`menu online: lobby none`); e2 `--lobby-official` with
  PICONET_OFFICIAL_SERVER at a local server: `the official server ws://127.0.0.1:48210/ws (--lobby-official;
  PICONET_OFFICIAL_SERVER for the built-in ...)`, connected, queued; e3 `--lobby-official` alone: `no server` and no
  address in the log. Not shown by a run: an installed player start (it would reach the real server), and the
  settings' `server` (the same branch, one line).

## Attention: the lobby's tones and the window's flash (native/onlinerest, 2026-11-17)

The launcher's Attention (Launcher.App Attention.cs, MainWindow OnMoment and OnNotice; Launcher.Core LobbyTones.cs).
- **When** (net_lobby.cpp `Host::Attention`, `Notice`; each said in the log, `lobby T: attention: ...`): the course vote
  of a new match (LobbyViewModel.ShowVote's moment), the machine stage of a new match (its Machines moment): a tone and
  the flash; a server's warning notice: the flash; an urgent one: the flash and its own tone. Replayed notices: none.
  The 0.6.5 launcher raises no race-start moment; nor does this.
- **How**: the hook `app_lobby_attention` (net_lobby.h; app_main.c points it at app_sound.c `app_sound_attention`,
  which says what it did: `app: attention: ...`). The tone is LobbyTones' notes and shape (a sine with a soft second
  partial, a 6 ms rise, Peak 0.32 x soundVolume), made at the game's rate when asked and mixed by app_sound.c over the
  game's sound, the music decks and Feather (`tone_mix` in `sound_out`); the player's Master Volume is the stream's
  gain over all of it. The launcher's first choice for the two moments, the game's own menu sounds from the disc, is
  not played: native has no interface sounds yet, so its own tones (the launcher's fallback) are what sounds. A muted
  run (`--mute`) opens no device: nothing is heard. The flash: Windows FlashWindowEx (FLASHW_TRAY |
  FLASHW_TIMERNOFG: the taskbar's button until the window is in front), Linux SDL_FlashWindow
  (SDL_FLASH_UNTIL_FOCUSED); never the focus or a raise, and nothing while the window is in front or not shown (hidden
  runs).
- **Settings** (the launcher's keys; Options' SOUND "Lobby sounds volume" and ONLINE "Silent notices", read at each
  moment, so a change applies at once): `soundVolume` (50 by default), `soundMuted` (the row shows it as 0; any change
  unmutes), `noticesSilent` (notices neither flash nor sound; the lobby's moments still do, as the launcher's). Tests:
  `APP_ATTENTION_TEST=FRAME=MOMENT[,...]` (app_menu.c) calls `app_sound_attention` at that program frame with no server;
  its line says the volume ("a tone at volume 35").
- **The run that shows it** (~/projects/online6c runs/d2, Linux headless, a local server, admin.sh notices): a warning
  notice "no tone, no flash", an urgent one "a tone", the course vote and the machine stage "a tone" (no sound device:
  muted; no flash: no window). Not shown by a run: the flash on a real window (a test window must never be shown or
  take the focus) and the tone heard.

## The stat pack judged (native/onlinerest, 2026-11-17)

QuickPlaySession's `StatPack.FromWire` (OnMatchStart, and the served pack of `StatPackValues`): a pack the game would
refuse is never handed to it.
- **The judge is the race's own reader**, not a second port: `SessionConfig.packJudge` (none: every pack taken, as
  the net tests' recorded sessions run), set by net_lobby.cpp from `app_lobby_pack_judge`, which app_main.c points at
  app_core.cpp `app_core_pack_refusal`: port/core files_stats.cpp `PackOfStatsText`, the same rules as FromWire
  (canonical base64, whole entries in order, every word and constant in the ranges of protocol/stats.toml, the
  fingerprint the values' own; port/core/tests/test_stats.cpp holds them). Its reasons are the core's sentences, first
  letter made capital.
- **A refused match start**: no game is started, the server is sent `raceOver` for it (the seat is the game's AI's), the
  status is "Stat pack not taken · REASON" (`LobbySession::kStatPackNotTaken`) until a race starts or the lobby changes
  pack, and the host tells it (`Effect::Kind::PackRefused`: the told line, kind "stat pack", the player kept in the
  lobby). A served pack refused is not kept (`served_`; nothing reads it yet: the Garage shows no server pack).
- **Tests**: tests/test_session.cpp `PackJudged` (the session's part, with a judge that refuses one name: the recorded
  C# sessions carry no pack). The log says each judgement (`lobby: the stat pack NAME (FINGERPR) is taken`).
- **The run that shows it** (~/projects/online6c runs/c1, a local server): the served GX Unleashed and the match start's
  judged taken, the race raced on it. A refusal needs a pack the server's own rules take and the game's do not, which
  one build of both cannot make: it is shown by the test only.

## Hide swear words (chat_mask.cpp, lobbyui 2026-11-15)

A port of Online.Protocol's TextFold and WordList (0.6.5) behind Launcher.Core's ChatMask: the swear words and the
always-blocked words (ChatWords.Masked) masked as written. WordList's one .NET regex is here a node list per term run
by a backtracking matcher that tries what the regex tries in its order (greedy runs longest first, the lazy WordStart
shortest first, the spaced-out alternative second, the terms in the list's order at each place, the next match from
the last one's end), so the masked span is the regex's. A run past 20 million steps masks the whole line, as .NET's
250 ms timeout does (no list line comes near it).
- `chat_tables.inc` is written by `tests/record` (`Record chattables`) from the launcher's runtime and Online.Protocol
  itself: TextFold of every code point it changes (the folds and the dropped ranges), the regex classes \p{L}, \p{N},
  \s and char.IsWhiteSpace of every UTF-16 unit, and the two lists' text (MIT, dsojevic/profanity-list, licence in
  the file). Nothing of Unicode is computed here, so the fold is the launcher's exactly.
- Held to ChatMask.Of: `tests/test_mask.cpp` over `vectors/masks.tsv.xz` (7668 texts from make_masks.py: the
  launcher's ChatMaskTests cases, the server's ChatWordsTests texts, every term written each way WordList finds and
  some it must not, 4500 seeded random texts; 2180 of them masked), 0 differences, plus the 7 ChatMaskTests cases.
  About 0.1 ms a line.
- `app_chat_mask(text, bytes)`: in place for the C side (app_menu.c, Options' "Hide swear words").

## Emblems (four slots)

The racer's machine's emblems go out with the racer (`Racer.emblems`: the queue, a lobby's create and join, the
machine choice) as placements and pictures' names (SHA-256); the pictures move once, by name, outside the session:
net_lobby.cpp's Host takes the server's two emblem messages itself (`EmblemMessage`: `emblemsWanted`, `emblemPicture`)
before the session sees a frame, because the session is held to 0.6.5's launcher, which knows none. The checks of a
lobby's players' and a race's seats' emblems are lobby_checks.cpp's own (`EmblemSlots`, as Online.Protocol
Emblems.Checked), beside the C#-held ones: the vectors carry no emblems, so tests/run.sh stays at 0 differences.
The whole of it: port/native/menu/README.md "Emblems online, four slots".

### The Quick Play page's worked-out facts
- `quick_when.cpp` (`quick::When`): YOU RACE IN and the vote's seconds of a lobby from the status (port/native/menu/
  README.md "The Quick Play page"); a negative or absent timer is never a number in a sum, the straggler wait in none.
  `quick::Joinable`: whether this game joins (and previews) a lobby: its line; or no line on both sides and its build
  (`quick::Brief`, the status's short form). Its own cases: tests/test_quick_when.cpp (in run.sh).
- `lobby_numbers.cpp` (`LobbyNumbers`): the number a lobby is shown by (mo_lobby.number, the view's lobby_number: the
  Quick Play page's rows and hero, "QUICK PLAY 3", the lobby page's "LOBBY 3"). The server's when it says one
  (`LobbyView.number` in the status, `LobbyState.number` for the player's own lobby; piconet-protocol 185c1c0,
  service-protocol.md "A lobby's number"): given by the server at the lobby's opening, the lowest no other open lobby
  of its kind holds, kept for the lobby's life, the same for every player, so players can say "lobby 3" to each
  other. A server from before says none: this game's own number then (`Shown` falls back to `Of`), the first given
  to a lobby id, the lowest free, kept while the status lists it (or it is the player's own), so stable for this
  player but not the same between players. Its own cases: tests/test_lobby_numbers.cpp (in run.sh).
- `quick::Progress` (native/quick-b3, 2026-11-20): a race's progress as its mode declares it (the mode file's
  `progress` word, piconet-protocol MODE-REFERENCE.md "Progress"; the status's `RaceView.progress`, worked out by the
  server from the race's latest live report and left out where that cannot give it) into `mo_lobby.progress` and its
  figures: `MO_PROGRESS_TIME` (`left_ms` aged by the status's age, never below 0, and `length_ms`),
  `MO_PROGRESS_PLAYERS` (`left`, `out`), `MO_PROGRESS_SCORE` (the leader's name, or a CPU leader's machine from
  `RaceView.cpuMachines`, its score, metres or points, and the label). Anything missing, or a kind this game does
  not know: `MO_PROGRESS_LAPS`, the page's laps as before. The racers (`mo_lobby.racer`) now end with the race's CPU
  seats (`cpu_machine`: the page names them by their pilot), and `me` marks the player (their tag and name).
- The laps "of N" (modeprop-2, 2026-12-09): a mode may change the race's laps during it (`race.laps`, api 0.7.60).
  The game's race report says the laps now (`RaceSnapshot.laps`, from the core's `board::RaceLaps()`, which the board
  keeps at each race read: mode::Laps), and the Quick Play page, the lobby view (`LiveLaps`) and the server's status
  (`Coordinator.LapsNow`) take it over the setup's laps when it is 1..99. An older game's report has none: the
  setup's laps, as before.

### Emblems: hide, report, the disk cache
- `emblem_files.cpp` (`EmblemFiles`): the disk cache (ONE file, CACHE/emblems/emblems.slots: 1024 fixed 8 KiB slots
  behind a table of name, last use and valid; checked by its hash on read, a damaged slot dropped and asked again;
  a new picture takes the slot used longest ago; bytes written before the table entry; the files of before,
  `<sha256>.rgb5a3`, taken in once at start, each checked by its hash, and only those taken removed) and the hide list (PROGRAM/hidden-emblems.txt, `TAG NAME` lines) on one
  worker thread; the program names both folders (app_main.c `app_lobby_set_emblem_files`, through app_paths.h), so
  the link still calls none of the program's functions.
- The player's key (`app_lobby_set_key`, settings.json `playerKey`): Hello.Key, so the server's tag for the player is
  the same at every visit to one server.
- `EmblemsFrame`: the cache's answers taken, the disk asked before the server (`PICONET_TEST_EMBLEM_NO_ASK=1`: the
  server never asked, a test's), the race's hidden seats worked out (`app_lobby_seat_emblems_hidden`).
- Acts `MO_ACT_EMBLEMS_HIDE` ("ID 1"/"ID 0") and `MO_ACT_EMBLEMS_REPORT` (ID). A report goes only to a server whose
  welcome says `emblemReports` (LobbySession `EmblemReports()`); its answer `emblemReported` is taken in
  `EmblemMessage` and worded into the view's `emblem_note`.
- Service side (piconet-service feat/emblems-report): the server names the reported pictures itself (the racer's
  emblems now, and of the reporter's names only those this racer named on its connection), keeps a copy of their
  bytes with the report, writes the incident "emblem report" (the dashboard's Incidents and the log: `incident: emblem
  report race m12, seats NAME #TAG: by NAME #TAG; ban tag #TAG; 4 pictures (...); kept 7 days in the dashboard's
  Logs`), lists the reports on the dashboard's Logs page with the pictures (GET /admin/api/emblem/{name}, a 256 x 256
  PNG, behind the key), and answers taken / too_many (5 reports an hour per reporter, by their key's own tag) /
  no_player. Kept in memory as the audit and the bans: the latest 200, 7 days, gone at a restart. No punishment.

## A lobby's race previewed (native/lobby-hero, 2026-11-19)

The Quick Play page's live card (app/README-views.md "The live lobby view") asks the server for a lobby's race from
outside it: `app_lobby_preview(id, yes)` sends PreviewRace (only to a server whose welcome says `previews`, and never
for a player in a lobby); `app_lobby_preview_start(id, ...)` hands over the PreviewStart held for that lobby (checked
as a match start: lobby_checks.cpp) as a match start's text and relay host, or -1 with the server's refusal. The
session never starts a game for it and never says a refusal that answers an ask (no_such_lobby, no_spectators,
rate_limited, in_lobby, stat_pack_refused: lobby_session.cpp). The messages are piconet-protocol `feat/lobby-preview`
(this branch's external/protocol), the server's side piconet-service `feat/lobby-preview` (lobby-preview-proposal.md).
The session's vectors (tests/) are recorded from the launcher's C#, which has no preview: none covers it.

## The lobby screens' last facts (native/lobby-facts, 2026-11-20)

The server's facts for the Quick Play page, the lobby and the vote (piconet-protocol 8f31c29, service-protocol.md
"The lobby screens' last facts"; lobby-screens-data.md "Proposal"). Every one is optional on the wire: absent, the
page leaves its place blank.

- **The per-lobby ping** (mo_lobby.ping_ms). The relays come in every lobby list (`lobbyList.relays`, kept by the
  session: `LobbySession::Relays`, an empty host the coordinator's); each status lobby may name its relay
  (`LobbyView.relay`). Host::PingFrame times the relays the listed lobbies name with the match's own measure
  (net_thread.cpp: five keyless Ping 1s a relay, half a second each at most, their median), under its own tag
  (`lobby-pings`, never handed to the session). One measure at a time, the next 5 s after the last ended (as often as
  the status is asked; five small packets a relay each time), only while an Online page shows (MO_ACT_WATCH), the
  player is in no lobby, no race runs and the session is welcomed. Shown: the median of a relay's last three answered
  measures (`quick::RelayPings`: one spike passed over); a measure with no answer, or none for 30 s: none (-1). A
  waiting lobby's region (mo_lobby.region) is its relay's (the status's relays) until a race says it. Log: `lobby
  pings (relays timed for the Quick Play page): ID=N ms ...` when the figures change.
- **Quick Play's rules** (view qp_rules, qp_line). The session keeps `lobbyList.quickPlay` (as before; a list without
  `modes` keeps the modes it has); the view words it as rule lines, nothing moved: the essentials only.
- **The running race's end** (`RaceView.endsInMs`; mo_lobby.race_ends_ms, the view's race_ends_ms, next_ms,
  next_kind). `quick::When`: said (0 or more), YOU RACE IN / NEXT is about the end, aged by the status's age, plus the
  vote, the draw shown and the machine choice (each known, else no figure); the straggler wait in no sum. Absent: a
  server of these facts (its welcome says `avatars`) does not honestly know it: no figure; a server from before: the
  leader's laps as before. tests/test_quick_when.cpp.
- **A vote card's rules** (mo_option.line, nline, quick_play). `rules::Lines(rules::SetOf(card))` (custom_rules.h):
  the essentials always, in order (Stats, Mode, Laps, Racers, CPU racers; each only when the card says it), then each
  other rule only when its key is in `moved`, worded by ValueText (label and value: "Mines respawn" "Off"). `moved`
  absent: the essentials only. The same helper words Quick Play's rules (`SetOf(LobbyRules)`). A card's `about` is now
  copied for every card (the vote page still shows it only beside a badge). Checks (lobby_checks.cpp `Card`, this
  program's own): pack a name of 40 at most, terms and moved 32 at most.
- **Avatars.** `menu_online_avatar_set(hex64, pic)` (menu_online.h) keeps the choice and the picture's bytes in
  menu_online.c and hands them to the link as `MO_ACT_AVATAR` ("NAME PICTURE", base64) once the program has set
  `menu_online_act`. net_lobby.cpp keeps the name (`g_avatar`, any time, link or not) and the picture only when its
  bytes give its name; the hello says it (`Hello.avatar`), a change while connected is the `avatar` message only to a
  welcome that says `avatars` (`LobbySession::SetAvatar`); the server's `emblemsWanted` for that name is answered with
  `emblemPicture` as the machine's emblems are. Others' avatars (`PlayerInfo.avatar`, `RacerView.avatar`; checked as
  an emblem's name) are fetched by EmblemsFrame through the same disk cache and asks (`want`), none for a player whose
  emblems are hidden (the hide list by tag); the view gives each player and status racer a key and MO_AVATAR_* (the key
  draws as an emblem key: mo_emblem_image), and menu_online.c hides the others' with Options' "Show other players'
  emblems" off. Log: `avatars: N of M shown have their picture here`, `avatar: told the server`, `avatar: the server
  asked for its picture`. `PICONET_TEST_AVATAR=1` (a test's): a made-up picture declared at the link's start, as the
  avatar picker would hand one over.
- **The log of what was read** (`facts:` lines, when they change): Quick Play's rules as lines and as sent, each vote
  card's terms, moved and lines, each listed lobby's stage, relay, avatars, race's endsInMs and YOU RACE IN, the
  lobby's avatars' states.
- **Runs (2026-11-20, local server-facts, service 821a9c5).** With 4 bots racing (the game on the Quick Play page,
  then joined): relays kept (`lan`, the coordinator's host), `lobby pings ... lan=0 ms` (WSL from Windows: under half a
  millisecond), the hello's avatar, the server's ask for its picture answered, the player's own avatar shown in the
  roster and named in the status's racers. Alone (VMIN 1): Quick Play's rules (`Stats GX Unleashed | Mode Quick Play |
  Laps 6 | Racers 6 | CPU racers Vote`: the normal mode's own terms, laps 6 and cpu-fill 0, over the server's options
  of 3 laps and CPUs always), the twelve cards' terms and moved (an Overdrive card: `Laps Unlimited (moved) | Finish
  limit Off (moved)`; the eleven others `moved []`), a race's endsInMs once its racer had a lap (`endsInMs 113961, race
  in about 137 s`, counting down with the status). Bots send no live data (their races' endsInMs absent), no modes and
  no avatars: others' avatars fetched by name and a hidden avatar are unit-free and unproven by a run.

## The protocol

The protocol is defined once, in `external/protocol/protocol/messages.toml`. Its generator writes
`generated/lobby_messages.g.h`: the structs and the encode/decode functions for every lobby-link message. The protocol
repository's `check.sh` holds them to Online.Protocol's System.Text.Json bytes. The details are in that repository's
`formats.md` §10 and `cxx/json_wire.h`.

## Tests

```
flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/net/tests/run.sh OUT
flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock port/native/net/tests/run.sh record OUT
```

The first command builds the tests and runs them over the committed vectors. The second records the vectors again
first, which needs a launcher built for release (`LauncherBin`, 0.6.5's by default). The recording is deterministic:
two recordings give the same bytes.

**`tests/record/` (C#).** The recorder references the release launcher's built assemblies read-only, plus the local
NuGet folder. Nothing is restored from the network and nothing is built in the launcher's tree.

- `Record checks` runs `ServerMessages.Checked` over two sets of inputs:
  - the protocol's server vectors;
  - `make_checks.py`'s messages: a fully filled message of each kind a coordinator sends, then each of its parts
    nulled, removed, out of range, too long, given control or bidi characters, or given too many items, one part at a
    time and a few at once.

  The output is `vectors/checks.tsv.xz`.
- `Record sessions` drives the real `QuickPlaySession` through `sessions.script` (from `make_sessions.py`, 13
  scenarios; a `visit custom` line makes a custom visit, `QuickPlaySession{Custom = true}`, which the C++ plays as
  the idle link with idleText "Custom lobbies", and adds the custom fields to the state line). The output is `vectors/sessions.tsv`: after each step, the frames sent, the session's events, `Status`
  and a state line.
  - The session runs over a stand-in `ICoordinatorConnection` (`Link`). Link plays `CoordinatorClient`'s own rules as
    its source states them: each text checked first, a ping answered at once, a relay measurement holding what comes
    meanwhile until its answer is sent, sends on an ended link dropped, and the hello as `ConnectAsync` writes it.
    These rules are a re-statement of the real client, not the client itself. Its WebSocket is `ClientWebSocket` and
    cannot be stood in for without a network.

**`test_checks` (C++).** 6,310 server lines:

- 6,290 are byte for byte, including the 3,089 that are dropped as C# drops them.
- 20 differ only by the codec's one known difference: a null item in a list, which C# keeps and C++ drops.
- 0 differences.

- `Record rules` runs Launcher.App's custom lobbies' rules code (CustomRules, ModeParamRow, HostRuleRows,
  LobbyRulesEditor, CustomLobbiesViewModel; `record/Rules.cs`) over `rules.cases` (from `make_rules.py`: 927 cases,
  synthetic modes with the real competitive parameters, random rules, editor scenarios step by step). The output is
  `vectors/rules.tsv.xz`; `test_rules` holds custom_rules.cpp to it (0 differences). Since 2026-11-20 also
  HostModeFile.Of (`modefile` cases: the protocol's mode files given as `make_rules.py`'s argument, and a few made
  there: too long by length and by package, a preset, a bad api, `laps 100`, non-ASCII) and editors that take files
  (`file=K` steps), host_mode_file.cpp and fzmode against the launcher's own C# compiler. `run.sh record-rules OUT`
  records the rules alone: `run.sh record` re-records the checks too, and a protocol checkout newer than the one they
  were recorded with gives other server vectors (7 differences on 64f7c59), so it is not for a newer checkout.

**`test_session` (C++).** 13 scenarios, 240 steps, 526 lines compared, 0 differences. The scenarios cover:

- Quick Play end to end: the votes, the course draw, the machine choice, two measurements in a row with pings and
  messages held behind them, the race with live reports, its end with the last snapshot, chat, and server notices
  (repeats dropped, the level word taken off the text).
- The nearest allowed machine, a look's colour, and the setting brought into range.
- A Garage visit in the lobby, after which the choice is sent unasked. Also customs off, a machine the mode sets, and
  a custom machine dropped.
- Refused match starts, errors that are ignored and errors that are shown, requeues, Quick Play ended, and the
  newer-build hint.
- Rejoining after a crash, a no-rejoin mode, a spectator seat, a desync, the server's last word before it closes, a
  drop during a race, and other builds as the lobby text says them.
- Custom lobbies, as a host: the browser asked before the welcome, the list, a refused create, a create with a pack
  file and a password, a refusal that is not the lobby's, the rules changed (refused, then renamed with a new
  password), teams, a kick, the race started, raced and over, out of the lobby. As a joiner: a locked lobby with the
  wrong then the right password, a full refusal, the host handed over, the lobby closed, a list without the server's
  rules, joined again and kicked, a lobby gone.

## Not ported yet

The left-out parts are named in the headers' comments.

- **The race over the relay**: built (NETRACE.md), watching a running race too (app/README.md "Watching a running
  race") and rejoining a race left while racing (app/README.md "Leaving a running race and rejoining it": the lobby's
  REJOIN, `MO_ACT_REJOIN`, `LobbySession::CanRejoin`); not rejoining after the program itself ended.
- **A message over 1 MiB.** The session asks the host to close (`Effect::Kind::Close`). C# also holds that end behind a
  running measurement. No scenario sends one, because the line would be over a megabyte.
- **Renames** (`.Name.cs`), the **chat's refusal labels and own-line notes** (`.Chat.cs`), and the **seat pack choice** (`.Packs.cs`). Watching a race left for good (`WatchLeftRaceAsync`) is `WatchLeftRace`; nothing offers it yet.
- **The match file and the replay path** (`Prepare`, `MatchFile.Build`, `RaceOptions`) are app_core.cpp's
  `app_core_online_begin` (NETRACE.md), as launch text in memory, not files.
- **Timing.** The host's clock is passed in (`nowMs`): countdowns and vote ends are kept as times, as C# keeps them.
  Nothing else is timed.
