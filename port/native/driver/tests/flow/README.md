# THE FLOW WALK (tests/flow): every state a player can be in, every event that can arrive there

`test_flow.py` drives the real game through the driver on a lobby server of its own and judges, after EVERY cell, the
same general invariants. It is the online flow's proof: a change to the menus' online pages, the lobby, the watch, the
world change or the one join runs its routes before it lands. Map and findings: fzgx-docs
`agent_docs/online-flow/flow-map.md`.

## Run

    ROUTE=mid FLOW_PORT=51700 FLOW_OUT=~/my-out FLOW_QUICKPLAY=<a Quick Play folder> \
      SWEEP_EXE=<the stage's piconet-native.exe> S10_DIR=<the stage folder> S10B_AURORA=<its aurora-present.dll, Windows path> \
      SWEEP_AURDATA=<a cache folder, Windows path> port/native/driver/drive run port/native/driver/tests/flow/test_flow.py --keep --out <dir>

- `ROUTE`: one route, `a,b`, or `all` (each route its own game, one after another). Under the house rules (one game
  start a command, the owner check alone before each) run one route a command.
- `FLOW_PORT` (and the next port, the relay): never 48300 / 48301 (the owner's test server), never 49152-49251.
- The server: `LOBBY_SERVER_DLL` (default `~/projects/owner-online-test/server-30s/Online.Server.dll`, only run);
  bots: `FLOW_BOTS_DLL` (Online.Bots). Words: `LAPS VOTE_S CHOOSE_S COUNTDOWN VOTE_MIN STRAGGLER_S BOT_COUNT BOT_VOTERS`.
- `FLOW_IDS=1`: every cell prints the tree's ids (for writing a new row).
- Routes and what they need: `mid` (bots race, the player joins mid-race; LAPS=3), `own` (alone with CPUs), `ko` (a
  Knockout rotation in FLOW_QUICKPLAY, BOT_VOTERS=0: the player cut first while the bots race on), `owner` (the
  owner's own sequence, 11-29), `ends` (the relay held short and past the lost-link line, the operator's end, the close,
  the server gone for good), `close` (the lobby closed under the vote sheet, the machine sheet, the Garage, the pause
  menu), `custom` (a bot's custom lobby: its host leaving, the player host next, the rules, the operator's kick),
  `relay` (THE RELAY TEST: a member watches then leaves, the card plays that token: needs APP_HERO_MATCH and
  FLOW_HANDOFF, see the table's comment; not in `all`).

## A row

`(state, event, action, rest, bound in frames[, F_LOAD])` in `ROUTES`: the state the game is in (a name for the
line), the event, the action that fires it (a pad press or hold, a node pressed, a wait, an event from outside: the
operator's end / close / kick, the relay held by SIGSTOP of the walk's own server PID, a bot hosting or leaving), the
REST the map names for the answer (a predicate on the state: `at_page`, `column`, `spectating`, `watching_own` (the watch
over the player's own race after a cut or a finish: flow "the lobby's race, raced" under the watch), `racing`, `paused`,
`sheet`, `has` / `gone` an id, `told`, combined by `all_` / `any_`), and its bound. `F_LOAD`: the answer is a load
(its frames are under a cover). A new state or event is a new row, never new code per cell; a new kind of event is
one small action function beside the others.

## The invariants (each cell; the line `FLOW ... CELL route/n state | event | PASS|FAIL inv(...)`)

- `rest`: the game reached the named rest within the bound and stayed there (no limbo).
- `out`: at rest, the hints offer a way OUT (Back, Leave, Lobby, Quit), outside a race.
- `pad`: the pad has an owner at rest (the `[pad]` owner line is never "nothing reads the pad" outside a load).
- `world`: no change of the world went around the one world change (the game's own hand-back counted by name).
- `stage`: what is shown agrees with the lobby's stage (a racing lobby's column says so); one launch a cell.
- `checks`: no FAILURE line of `[pad]`, `[hud]`, THE SEAT / ONE JOIN / STAND / LIFT / LOAD's COVER CHECK, `[flow]`,
  `[fzr-nogx]`, no FAULT. `[camera]` hand-over failures and FAILED binds are COUNTED per cell for their owners.
- `frames`: no frame over 50 ms outside a load's cover.
The end: `MATRIX` lines (each cell, PASS or the invariants failed) and `MATRIX cells N, failed M; by invariant`.
