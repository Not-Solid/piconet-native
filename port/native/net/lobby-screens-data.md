# Where the redesigned online screens' facts come from (2026-11-19)

For the four stills in ~/projects/qp-mockups/out: R-B2-quick-play, R-C-lobby-racing, R-D2-vote-race and
R-D2-vote-knockout. Each fact drawn there gets one row: where the client has it today, or what is missing and where the
server holds it.

Paths:
- Client: `port/native/menu/menu_online.h` (the view) and `port/native/net/net_lobby.cpp` (`Host::View` fills it).
- Protocol: `~/projects/packver/protocol-07/net/src/Online.Protocol`, abbreviated `P/`. It is the native's pin; the
  generated C++ is in `external/protocol/protocol/generated/lobby_messages.g.h`.
- Server: `~/projects/packver/service/net/src/Online.Server`, abbreviated `S/`. This is the 0.7 integration server.
  fzgx-multiplayer's server is older: its LobbyState has no emblems.

The `/api/status` reader is generated. It skips members it does not know (`// a member it does not know`), so a new
optional member in the status or in a message does not affect an old client. A server from before sends nothing, and
the screen must then show a blank.

Words used in the table:
- "have": the client has the fact today.
- "compute": the client can work it out from data it already gets.
- "missing": the server must send something new.
- "wrong in the still": the mockup draws something the real rules do not say.

## Quick Play (R-B2)

| Fact | Client today | Missing: where the server has it | Smallest way |
|---|---|---|---|
| Header: "6 lobbies · 108 racing" | have: `nlobby`, and `mo_lobby.racing` summed (from LobbyView.Racing). | `MO_LOBBIES` is 8, so lobbies past 8 drop out of the count. | compute: count `served.lobbies` before the cap, or raise the cap. |
| Lobby number (1, 2, 5...) | have: the status list's order (`lobby_number`). | | The still sorts rows by soonest race; the number stays the list's. |
| Course venue and track; course art | have: `mo_lobby.course`, `course_name` (RaceView.CourseName). | Known only while the lobby races. A forming lobby's course is not drawn yet. | Show a blank (or "Vote") before the draw. |
| Mode and its badge ("Race · 3 laps", KNOCKOUT) | missing. Laps are known (`mo_lobby.laps`); the mode is not. | S/Matchmaking/Coordinator.Match.cs ~490-505: `mode` (Package.Name, Package.Badge) when the race is built; RaceView (line 504) leaves it out. | Add RaceView.Mode and RaceView.Badge (null for none). |
| Stat pack per lobby ("GX Unleashed") | partial: ServiceStatus.StatPack is the server's pack (not read into the view today). A member gets LobbyState.StatPack. | A Quick Play mode may name its own pack (`stats` in the .fzmode). The race's pack is `pack` in Coordinator.Match.cs ~490. | Add RaceView.Pack (name). Until then show ServiceStatus.StatPack only while every rotation mode states the same pack, else a blank. |
| Rules line ("Mines respawn · Restore on") | missing for a lobby the player is not in. LobbyList.QuickPlay (P/CustomLobbies.cs) carries Quick Play's normal mode, terms and values, but only while browsing custom lobbies (`session->QuickPlayRules()`). | The race's mode: its terms are ModeTerms.Rules() (P/QuickPlayRotation.cs `Named()`). | Send LobbyList.QuickPlay once after the welcome. The client words the normal mode's rules from it; a spicy race's rules come with RaceView.Mode (above). |
| Relay region ("US East") | partial: RaceView.Region exists for a racing lobby and is not read into the view. | A forming lobby has no relay until its players are measured. The relay is chosen during the vote (S/Coordinator.RaceEnd.cs: FormingMatchView "picking a relay"). | compute for a racing lobby: copy RaceView.Region, with a client table mapping region code to words. Forming: a blank. |
| The player's ping to that relay ("· 43 ms", PING column) | missing. LobbyPings are members' pings in the player's own lobby only. | RelayView has Address (managed relays only) and no port. RaceView.Relay names the relay id. | Add RelayView.Port, and Host for unmanaged relays. The client times the relay's keyless measure packet (as for MeasureRelays) to each racing lobby's relay. Forming lobbies: a blank (their relay depends on who is in them). |
| Vote state and seconds left ("Open · 0:09 left") | missing. FormingMatchView has a match id and a stage but no lobby id and no time. LobbyView.VotingOpen is the start vote, not the course vote. | S/Coordinator.RaceEnd.cs 323-327 (`_matches`, `_revealing`, `_choosing`, `_waiting`); deadlines from CourseVoteMs, CourseRevealMs, MachineChoiceMs (S/ServerOptions.cs 274-290). | Add FormingMatchView.LobbyId and EndsInMs. |
| Leader's name and time ("Leader Okafor", "Leader 1'02") | compute: RaceView.Live.Racers gives place, TotalMs and seat. RaceView.Players is in seat order (players get seats in `m.Players` order, Coordinator.Match.cs 497), and a seat at or past Players.Count is a CPU. | Only while a racer's game reports (`Live`, which needs ReportLive). | compute in `Host::View`. Blank without Live. |
| Lap ("LAP 2/3", "FINAL LAP") | have: `mo_lobby.lap` and `laps` (LeaderLap from Live). | | |
| Progress finer than the lap (the bar inside a lap) | missing as a number. RacerLive.Distance (progress record +0xF8) and LapMs come; the lap's length does not. | | compute (unverified): the course's lap length from its COLI checkpoints, which menu_trackmap already reads, then (Distance mod lap) / lap. One check is needed that +0xF8 is in the same units. Else lap bars only. |
| "4 knocked out" | compute: count RacerLive.State == "out" in RaceView.Live. Own lobby: `kos` (have). | Needs Live. | Blank without it. |
| WAITING "3 of 4 racers" | partial: players count (have); the voting minimum of another lobby is missing. | `Opt(l).VotingMinimum` (S/Coordinator.RaceEnd.cs 318). | Add LobbyView.VotingMinimum. |
| "Starts at 4 racers" | missing: the same voting minimum. | as above | as above. |
| Start countdown of another lobby (part of YOU RACE IN) | missing. LobbyState.StartsInMs reaches members only. | `lobby.StartsAt` (S/Coordinator.Lobby.cs SendLobby). | Add LobbyView.StartsInMs. |
| YOU RACE IN m:ss (hero and table) | missing. See "The estimate" below. | | |
| FULL / "A to watch" | have: players and capacity; spectating is offered by the server (Welcome.Spectators). | | |
| VERSION 0.7.1 "Restart Piconet to update" | partial: `mo_lobby.line` is the release line ("0.7"), not a version. | LobbyView.Build (a short hash), with ServiceStatus.LineBuilds and Together giving labels. | Show the line ("Version 0.7"). The exact "0.7.1" only when a LineBuilds label names that lobby's build. |
| RACERS 19/30 and their emblems (hero card) | count: have. Emblems: missing from the status. RacerView has no emblem. | Players' EmblemSlots (S/Coordinator.Emblems.cs TakeEmblems; sent in PlayerInfo to members). | Add RacerView.Emblem (the first slot's picture name, 64 hex). The client asks pictures by name (AskEmblems), as for members. About 2 KB of status per full lobby. |
| LIVE picture of the soonest lobby's race | missing. | | Cannot be a live picture without watching that race (a relay stream). Show the course's art or the course-select model (trackmap_models_draw). |
| "SOONEST RACE FOR YOU" (which lobby) | compute: the smallest estimate among joinable lobbies. | Needs the estimate. | |
| NOW PLAYING | have (menu_nowplaying). | | |

## In the lobby while its race runs (R-C), and the left panel of R-D2

| Fact | Client today | Missing: where the server has it | Smallest way |
|---|---|---|---|
| MUTE CITY, Twist Road, 3 laps, GX Unleashed, 26/30 | have: `course`, `course_name`, `laps`, `pack`, `nplayer`, `capacity`. | | |
| NEXT RACE m:ss "after this race" | missing. See "The estimate". | | Show "after this race" alone until the estimate is honest. |
| LAP 2/3, FINAL LAP | have: `lap` and `laps` (LiveRace). | | |
| Leader's name | compute: the place-1 racer of `session->Live()`, its seat's name from LobbyRace.Seats (as the RACING rows already do). | | Add `leader[48]` to the view. |
| Race progress inside the lap | as Quick Play's row (Distance and the lap length). | | |
| READY "you join the start" | have: `my_vote`. | | |
| CPU RACERS "off · 0 of 3 want them" | have: `cpu_votes`, `cpu_needed`, `my_cpu`, `cpu_fill`. `cpu_vote` is 1 only while gathering. | | Outside gathering show the counts from LobbyState.CpuFillVotes, sent in every stage; the player's own vote is the client's last sent. |
| RULES line (Quick Play lobby) | partial: a custom lobby has `rules_summary`; a Quick Play lobby has nothing until LobbyList.QuickPlay is browsed. | as above | Send LobbyList.QuickPlay after the welcome (or LobbyState.Rules for Quick Play lobbies too). |
| NEXT RACE n, RACING n, + n more | have: `player[]` with `next_race`, `racing_count`, `kos`. | | |
| Each member's ping | have: `mo_player.ping` (LobbyPings: to the coordinator, then to the match's relay). | | |
| Each member's emblem, joiners included | have: `mo_player.emblem` from PlayerInfo.Emblems. The 0.7 server sends EmblemSlots for every member (S/Coordinator.Lobby.cs 425-427). | The comment on `mo_player.emblem` ("a joiner shows none until it has raced") is out of date for that server. fzgx-multiplayer's older server sends none. | Fix the comment. Nothing to bring. |
| WATCHING (the racer followed), live places 1 2 3 4 | have: `place`, the watch follows. | | |
| Chat lines | have. | | |

## The course vote (R-D2 race and knockout)

| Fact | Client today | Missing: where the server has it | Smallest way |
|---|---|---|---|
| COURSE VOTE 0:09 | have: `vote_ms`. | | |
| "you race in 0:16" | missing: the reveal (CourseRevealMs, 4 s) and the machine choice (MachineChoiceMs, 40 s, ending early when everyone chose) are not sent before they start. | S/ServerOptions.cs 285, 290. | Add the timers (see the proposal). Then vote left + reveal + choice + the race's load, honest only as "at most". |
| Card: course, venue, track; Random | have: `opt[].venue`, `track`. The client says "Any venue" for Random; the still says "Any course". | | |
| Card: badge (KNOCKOUT) | have: `opt[].badge`, spicy cards only. | | |
| Odds % per card | compute, exactly: the server draws with one ticket per vote (S/Matchmaking/CourseDraw.cs `WeightedDraw`, line 105). Odds are votes_i / total, every option 1/n when nobody voted. `opt[].votes` comes from CourseVotes. | | compute. A card with no votes is 0% once anyone has voted (Random too). The still's 8% for Random fits one vote of 13. |
| "6 votes" | have: `opt[].votes`. | | |
| Who voted for each card (the voters' emblems) | missing: CourseVotes gives the counts and who has voted, not for which card. | `m.CourseVotes` (player id to option) in S/Matchmaking/Coordinator.Match.cs `SendVotes` (line 26). | Add CourseVotes.ByOption: per option, the voters' ids. The client maps ids to members' emblems. I found no decision to keep votes secret in the code or the owner's notes; the counts are already public ("visible to everyone during the vote", P/Messages.cs CourseVotes). Ask the owner before showing names. |
| Normal card: mode name ("RACE") | on the wire (VoteCard.Mode), not copied: `mo_option` has no field. | | Add `mode[32]` to `mo_option`, filled in `PutOption`. |
| Normal card: the mode's sentence | missing: VoteCard.About is sent for spicy cards only (P/QuickPlayRotation.cs `Card`, line 42). | The normal mode's own about is "Quick Play's rules: laps by course, GX Unleashed stats, three lives." | Send About on every card. The still's "Three laps of the course; first across the line wins." is not the mode's text. |
| LAPS 3 (normal), LAPS 5 (knockout) | have: `opt[].laps`. Knockout's real laps are unlimited (0): its file says `laps unlimited`. | | "LAPS 5" on knockout is wrong in the still. Show "Unlimited", or its race length (param `length`, 7 min). |
| STATS | partial: the lobby's `pack`. A spicy mode may state its own (`stats` word). | ModeTerms.Pack (the card's mode). | With per-card terms (below). |
| MINES "Respawn after 20 s" | missing for a normal card (no rule lines). A spicy card's line reads "Mines respawn 200 ms" (ModeRuleLines). | competitive.fzmode `mine_regen mines_back` (default 200 ms). | Per-card terms. "20 s" is wrong in the still: it is 200 ms. |
| RESTORE On / Off | missing for a normal card. | competitive.fzmode has no `restore` word: the game's own way (RaceRules.Restore defaults false). | Per-card terms. "On" in the still is unverified, probably wrong. |
| CPU RACERS None | missing for a normal card. A spicy card says "CPU racers Off" or "Always" when its mode states it. | ModeTerms.CpuFill. | Per-card terms. |
| Label and value pairs instead of free lines | missing: the rule lines are finished English strings (P/Modes/ModeRuleLines.cs `Line`). | ModeTerms.Rules() (keys and values, as LobbyMode carries for custom lobbies). | Send the card's terms as key/value pairs; the client words them with custom_rules (the same words as the lobby editor). |
| Knockout's OUT line "cuts ≤ 45 s, then ≤ 30 s" | missing. The card has only the about line ("The racer in last place is out at every cut. A point for every cut you survive."). | knockout.fzmode: params `first_cut` (45 s), `keep` (1), `length` (7 min); the 30 s cap and 10 s floor are rule code (line 44). | Per-card param values (Package.Params plus values, as LobbyMode has). That gives "first cut 0:45, race 7:00, until 1 left". "Then ≤ 30 s" is not a parameter; showing it means the mode states it (a new header word) or a client hard-code, which is not honest. "Out each lap" is wrong in the still: cuts are timed, not by lap. |

## The estimate (YOU RACE IN, NEXT RACE)

What decides when the player's next race starts, in order:

1. **The running race's end.** The game ends the race `finish_limit` after the winner finishes (competitive: 90 s), or
   when every racer has finished or is out. Knockout ends at its `length` (7 min) or one racer left.
2. **The lobby moving on.** Once half the racers are back, the lobby waits StragglerWaitMs (60 s) for the rest, or until
   all are back.
3. **The start.** The start countdown (StartCountdownSeconds; 0 means the vote alone starts it) or the start vote (more
   than half of those present, at least VotingMinimum). The vote is people, not a timer.
4. **The match.** The relay measure (MeasureTimeoutMs, 3 s, alongside the vote), the course vote (CourseVoteMs,
   10 s), the reveal (CourseRevealMs, 4 s), the machine choice (MachineChoiceMs, 40 s, ending early when everyone has
   chosen), the race server's start if needed, then the games' load to the gate (about 30 s, StartTimeoutMs).

Parts 2 to 4 are server settings and server clocks. Part 1 comes from live data: lap times so far times laps left,
plus up to the finish limit. Part 3 depends on players voting.

Recommendation: the server sends its timer settings once (in the status) and each lobby's current stage deadline
(StartsInMs, FormingMatchView.EndsInMs). The client adds the race's remaining time from Live, which it already has for
its own lobby and, through the status, for others.

What to show:
- In the course vote: "at most m:ss" (vote left + reveal + choice + load).
- During a race: "after this race, about m:ss" only when Live is present and the leader has finished at least one lap.
- A lobby waiting on its start vote: no number; "Starts at n racers".

Computing it on the server alone would mean the server guessing race lengths. The client can show where its number
comes from.

## Proposal: server and protocol additions, by how much the screens lose without them

Every item is optional members. An old client skips them (the generated reader drops unknown members; System.Text.Json
does the same), and an old server sends none. Without an item the screen shows the shorter line named, never a number.

1. **Per-lobby timing and size in `/api/status`.** Add LobbyView.StartsInMs, LobbyView.VotingMinimum,
   FormingMatchView.LobbyId, FormingMatchView.EndsInMs, and one `Timers` member on ServiceStatus (vote, reveal, choose,
   straggler wait, start countdown, in ms).
   - Size: about 25 lines in S/Matchmaking/Coordinator.RaceEnd.cs `Status()` and P/ServiceStatus.cs. No message.
   - Meanwhile: YOU RACE IN is blank, "Starts at n racers" is blank, VOTE says "Open" with no seconds.
2. **The race's mode in `/api/status`.** Add RaceView.Mode, RaceView.Badge and RaceView.Pack.
   - Size: about 6 lines (Coordinator.Match.cs ~504, ServiceStatus.cs). No message.
   - Meanwhile: no badge or mode in the row; MODE says "n laps"; STATS is the server's pack or a blank.
3. **Per-card terms on the vote.** Every VoteCard carries About, and its mode's terms as key/value pairs (ModeTerms.Rules()
   and the param values, as LobbyMode carries them).
   - Size: about 10 lines (P/QuickPlayRotation.cs `Card`, VoteCard's record) plus the client's wording (custom_rules
     already words these keys). One message: CourseVote.
   - Meanwhile: a normal card shows its mode name and laps only; a spicy card its about line and the present free rule
     lines.
4. **Quick Play's rules at the welcome.** Send LobbyList.QuickPlay (it exists) once after the welcome, or set
   LobbyState.Rules for Quick Play lobbies.
   - Size: 3-5 lines in the coordinator; no new type.
   - Meanwhile: the RULES line is blank in a Quick Play lobby.
5. **Who voted for which card.** Add CourseVotes.ByOption (the voters' ids per option).
   - Size: about 5 lines (Coordinator.Match.cs `SendVotes`, P/Messages.cs). One message.
   - Meanwhile: counts and odds only, no faces on the cards. The owner should decide; nothing in the code says votes
     are secret.
6. **Racers' emblems in `/api/status`.** Add RacerView.Emblem (first slot's picture name).
   - Size: about 3 lines.
   - Meanwhile: the hero card shows "19/30" with no faces.
7. **Relay endpoints for the per-lobby ping.** Add RelayView.Port, and Host for unmanaged relays.
   - Size: about 4 lines server-side, plus a client measure loop.
   - Meanwhile: the PING column is blank. Show the coordinator ping once, in the header, if a number is wanted.

Client-only work, no server change:
- Odds %.
- Leader name and time.
- "n knocked out".
- Region words for a racing lobby (RaceView.Region).
- `mo_option.mode`.
- The full lobby count past 8.
- CPU counts outside gathering.
- The version line.
- Progress inside a lap, after one unit check of RacerLive.Distance.

## Cannot be shown honestly

- A live picture of another lobby's race, short of watching it.
- A relay or ping for a lobby that has not chosen its relay yet.
- A start time for a lobby that waits on its players' start vote.
- Knockout "out each lap", "LAPS 5", "then ≤ 30 s": not the mode's rules, or not stated by the mode.
- "Mines: respawn after 20 s": the mode says 200 ms.
- "Restore On" for Quick Play: the mode states none, so it is the game's own way.
- The normal card's sentence "Three laps of the course; first across the line wins.": not the mode's text.
