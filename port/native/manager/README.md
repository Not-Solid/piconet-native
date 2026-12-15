# port/native/manager: the team manager

A small game beside the racing: you run a racing team of two machines, the CPU drives them, and you spend what they
earn. Fifteen teams race a season of five races in one of four leagues; the top three go up, the bottom three down.
Between races you develop the machines, repair them and build out the stands and buildings at your home track. The
money is **tickets**, the game's own currency, and the same account is paid by your online races and takes small tips
on your own online result.

This folder is a **base**: the rules work and are tested, the numbers are first proposals, everything is local to one
computer, and nothing here was run in the real game yet ("What is not verified" below). The idea and the choices behind
it are in [KONZEPT.md](KONZEPT.md) (German). Proposed ID: `G-MANAGER`.

It changes **no file of the game**. The game side is a mode file the manager writes for each race; the game's Practice
page lists it like any other mode.

## Try it

Linux or WSL with cmake, a C++20 compiler and liblzma's headers (`liblzma-dev`); the protocol submodule
(`git submodule update --init external/protocol`).

    cmake -S port/native/manager -B build/manager -DCMAKE_BUILD_TYPE=Release
    cmake --build build/manager -j
    m() { build/manager/piconet-manager --dir /tmp/team "$@"; }

    m new --name "My Team" --tag MYTEAM      # a team in the Novice league, 15 tickets
    m status                                 # the team, the next race, the account
    m develop drive                          # spend tickets
    m race                                   # writes /tmp/team/Modes/Team Manager.fzmode
    m simulate                               # no game at hand: the stand-in races it
    m table
    m play                                   # all of it as a menu

`--dir` is Piconet's user files folder (the one that holds `Modes` and `Replays`); without it the installed copy's
`Documents/Piconet`. The save is `DIR/Manager/save.json`. `piconet-manager help` lists every command.

With the game: after `race`, start Practice, pick the mode "Team Manager", set **CPU racers to 29** and start. The CPU
drives your seat and its team mate (seats 1 and 2, tagged with your team's tag). Watch to the results page, leave, then
`piconet-manager result` takes the result from the replay the game recorded. If no replay fits,
`result --places A,B` takes your two machines' places as the results page showed them.

## How a race goes round

    save.json ──Plan──> RacePlan ──ModeText──> Modes/Team Manager.fzmode ──(the game, Practice)──> Replays/*.fzrp
        ^                                                                                              │
        └──────────────Apply <── Result <── ResultOf (the replay's results, by the mode's hash) <──────┘
                                     ^
                                     └── StandIn (no game: the same plan, raced by a sum)

1. `Plan` (src/race.cpp) turns the save into what each of the 30 seats gets: its machine and seven stat factors from
   its team's four development levels, the league's level cap, the machine's wear and a small drawn form. Seat
   `2 * team + car`; the player's team is team 0, so seats 0 and 1.
2. `ModeText` writes that as a `.fzmode` file (api 0.7.60): `racers 30; cpus always; cpu_level <league>; laps 3;
   course ...; machine by seat [...]`, the factors as `seat.stat.X = seat.stat.base.X * k`, full energy,
   `hand_to_cpu` for the player's seat, a tag and a map mark on the player's two machines, and at a home race the
   pits' energy at each lap's line. One file per race; the manager remembers its hash.
3. The game races it. A replay's header names the mode's hash and its end holds every seat's rank
   (`external/protocol` formats.md, "Replay files"). `ReadReplay` and `ResultOf` (src/replay.cpp) take a replay only
   if it is of this very file, on this course, and ranks all 30 seats.
4. `Apply` books the race: points for every team, prize money by place, the sponsors' money, the entry fee, the home
   gate and the stands' upkeep, wear, the rivals' development; after the fifth race the season's end (champion's
   bonus, promotion, relegation, new rivals).

`StandIn` is the race without the game: each seat's strength from the same plan plus drawn luck, sorted. It exists so
the manager can be played, tested and balanced with no game, and it is the fallback while the game route is unproven.
It is not a model of the game's CPU drivers.

## The parts

| File | What it holds |
|---|---|
| `include/manager/balance.h` | **Every number**: prices, level effects, prizes, sponsors, stands, wear, the online payout, the tips. Change the game's feel here and nowhere else. |
| `include/manager/manager.h` | The library's whole interface, with the save's fields. |
| `src/save.cpp` | The save as JSON, written beside and moved over; the reader refuses anything incomplete. |
| `src/team.cpp` | The account (`Book`), development, repair, stands, buildings, the table. |
| `src/league.cpp` | A new game, the 14 rivals in five strength classes, the calendar. |
| `src/race.cpp` | `Plan`, `ModeText`, `StandIn`, `Apply`, the season's end. |
| `src/replay.cpp` | A replay's facts with the protocol's own readers (plain and compact). |
| `src/online.cpp` | Tickets for online races, the tips. |
| `src/trial.cpp` | Many seasons played by a simple player, for balancing (`piconet-manager trial`). |
| `src/names.cpp`, `src/rng.h` | Courses, machines, invented team names; the drawn numbers (SplitMix64 by seed and purpose, so a save replays the same). |
| `tools/manager_cli.cpp` | `piconet-manager`. All of the interface there is; it holds no rule. |
| `tests/` | `run.sh` (the rules, about a minute) and `mode_sim.sh` (a race's file on the game's interpreter). |

## Tickets

One account, in the save. Every change goes through `Book` (src/team.cpp) with a reason and lands in the ledger
(`piconet-manager ledger`); a booking that would overdraw is refused, the account stops at the game's 99999.

Into it: prize money and sponsors per race, the home gate, season bonuses, online races, won tips. Out of it:
development, repairs, stands, buildings, entry fees, upkeep, tip stakes.

**Online races** (`piconet-manager online`): each of your online replays in `Replays` pays once, by your place among
the *human* players and their number:

    tickets = round(12 × (players − place) / 29)          a win pays at least 1

so a win pays 1 of 2 players, 3 of 8, 6 of 16 and 12 of 30, and the last place nothing. A race is known by its match
id and time and never paid twice. A new team leaves the replays from before its founding out (`new --with-history`
counts them).

**Tips** (`piconet-manager tip win|podium|half STAKE`): one open tip on your *own* next online race, stake 1 to 10,
paid `stake × players / places covered` when it holds; the stake comes back if the field was too small for the tip.
There is no tip on other players and no pot between players, on purpose: see KONZEPT.md for why (a shared pot needs
the online service, and tipping on a race you drive in invites throwing it).

## What is local, and where a server would go

The save is a file on the player's computer. Anyone can edit it, and no other player ever sees it. That is fine for a
single-player game and useless for anything shared. For a real, shared account the seams are:

- **`Book`** is the one place the balance changes. Put a server's account behind it (or the game's own ticket
  counter, `port/native/menu/menu_progress.h` `progress_tickets` and the Shop's debit) and the rest of the rules do
  not notice. The ledger's entries are what a server would have to authorise.
- **`BookOnline`** trusts a replay file the player hands it. A server knows the race's real result and should pay
  from that; the formula is `balance::OnlinePayout`.
- **`PlaceTip`** takes the stake before the race and `BookOnline` settles it after. A server has to hold the stake
  from before the race starts. Here nothing ties the tip to the race's start: a player can take a tip back
  (`tip cancel`) after a lost race and before booking it, or place it after a won one.
- **`ResultOf`** trusts a practice replay. The mode's hash stops a different file passing as the race, not a player
  who races the same file ten times and keeps the best replay.

The online service and the protocol are upstream's and were not touched or asked.

## Where a menu page would go

`piconet-manager` is a command line because a page in the game's own menu could not be built or seen here (no disc,
no GPU). The library is made to sit behind one: every screen of `play` is a function call or two (`Table`,
`DevelopCost`/`Develop`, `BuildStand`, `Plan`+`ModeText`, `Apply`). A page would be a new unit in `port/native/menu`
beside the Garage, the save a new kind in `port/native/app/app_paths.h`, and "start the race" the same call the
Practice page makes for a mode with 29 CPU racers; "back from the race" has the results in hand and needs no replay.

## Balancing

All numbers are in `balance.h`; `piconet-manager balance` prints them as tables. `piconet-manager trial SEASONS SEEDS`
plays that many seasons for that many new teams with a simple player (cheapest development first, then stands) against
the stand-in, and says where the teams end and what they hold. With the numbers as they are (300 seeds):

| Seasons | Where the teams are |
|---|---|
| 4 | 91 % in Standard; the first promotion after 2.7 seasons on average |
| 8 | 72 % in Expert, 28 % in Standard |
| 16 | 82 % in Master |
| 30 | 98 % in Master, with about 3900 tickets unspent |

Known weak spots: late in the game tickets pile up with nothing to buy (no sink after the last building); the
stand-in makes development decide almost everything (in the Novice league a new team's machines place 25th on
average, the same team at level 5 in every area 3rd), which the real game will not; rivals do not buy stands or go
broke.

## Checks

    port/native/manager/tests/run.sh         # the rules: 7093 checks, then a season at the command line
    port/native/manager/tests/mode_sim.sh    # a race's file on port/core's mode interpreter, 4 races

`run.sh` covers the numbers' tables, a new game, the save's round trip, the ledger, development and building, the
plan, the mode file on all 26 courses with the game's compiler (no error, no warning, at most 30126 of 65536
operations a step by the compiler's count), the stand-in, a season's booking with promotion and relegation, replays
written with the protocol's own writers (plain and compact) and read back, online payouts and tips, and the trial.

`mode_sim.sh` runs four generated files on the interpreter the game itself runs (`port/core/src/mode.cpp`) over a
fake race of 30 machines: every seat's seven stats are the machine's own times the plan's factor, full energy and
energy are the plan's, the player's seat and no other is handed to the CPU from the countdown on, the pits give their
energy at the player's lap lines in a home race only, and no step ends in a mode error.

Both run in CI on this branch (`.github/workflows/ci.yml`, step "team manager").

Beyond that, by hand on 2026-12-15: the online booking against 140 real replay files (117 online races paid 68
tickets, a second run paid nothing).

## What is not verified

- **Nothing was run in the real game.** No disc and no GPU where this was built. The mode file compiles and the
  interpreter does what the plan says; nobody has watched a race of it.
- **The way back from Practice.** The core takes the results into a practice recording once the race is over
  (`port/core/src/practice_session.cpp`), but no practice replay with results was at hand to read. If the replay holds
  none, `result` says so; `result --places` and `simulate` are the fallbacks.
- **A whole race with the player's seat handed to the CPU** (`hand_to_cpu` from the countdown to the end, with
  `cpus always` and 29 CPU racers), and CPU drivers on machines given by `machine by seat`.
- **What the factors do to a race.** +0.5 % top speed a level is a guess; whether 20 levels make a visible, fair
  difference at each CPU level is for someone with the game to find out. The same for wear and the pits' energy.
- **The tag and the map mark** on the player's machines: written by the file, checked by nothing.
- Windows: the code is plain C++20 with `std::filesystem` and was built on Linux only.

## Rules of the house

- Tickets are earned by playing and spent in the game. They are never bought, sold, cashed out or sent to another
  player; that line keeps the tips a game and not gambling. Keep it.
- The teams are invented names. No brand names in what the player sees.
- A number goes into `balance.h`, a drawn number through `Rng` with a purpose of its own, a ticket through `Book`.
