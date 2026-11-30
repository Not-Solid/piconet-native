# Proposal: a lobby's race previewed by a player in no lobby

**Approved as written (2026-11-19, with the CatchUpPackets change) and built**: piconet-protocol `feat/lobby-preview`
(the messages, `welcome.previews`), piconet-service `feat/lobby-preview` (Coordinator.Preview.cs, PreviewTests, the
relay's `--watcher-catch-up-packets` 40, the bots' `--preview`), this branch's client (net_lobby.h `app_lobby_preview*`,
app_views.c `hero_preview`). Error codes as built: `in_lobby` for a member's ask; a locked lobby, one of another line or
build, or one with no members are `no_such_lobby` (the server has no "unlisted" custom lobby). Not deployed. Results:
app/README-views.md "The live lobby view".

Written 2026-11-19 on native/lobby-hero for the Quick Play page's hero card (port/native/app/README-views.md "The live
lobby view"). Read against the service of ~/projects/packver/service (integration/0.7 + stat pack versions) and
~/projects/fzero-stageeditor/fzgx-multiplayer (main), both read only. No server, protocol or deployment was changed.

## What the server gives today

- **The relay already does everything a preview needs.** A spectator's token (`RaceSession.Watchers.cs`): joins a running
  race (Joined `Spectator | Returning`), is sent the race from frame 0 (`TickWatchers`: from its acknowledgement, up to
  `CatchUpPackets` = 10 packets each 50 ms, then each frame as it closes), sends no input, never counts for the go, the
  barrier, the end or the vote. At most `MostWatchers` = 32 a race. The native core's spectator plays it (the lobby's
  watcher, app/README.md "Watching a running race").
- **The coordinator hands a spectator's token only to a lobby member.** `Coordinator.Watch.cs` `OnWatch`: `WatchRace`
  from a player with no lobby is refused `not_in_lobby`; a member who watches is in the roster (`PlayerInfo.watching`),
  counted in the lobby's players, and gets `WatchStart` for each of its races. `/api/status` lists the lobbies (id,
  stage, course, lap) but no way into a race.
- So an idle player on the Quick Play page **cannot** get a race's start data or its relay stream without joining the
  lobby (and showing up in its roster). Missing: one request and one answer.

## The change proposed (smallest)

Two messages in `protocol/messages.toml` (generated for C# and C++ as every other):

```
[[record]] name = "PreviewRace"  root = "client" type = "preview"
  members: lobbyId: string, yes: bool            # yes false: the preview stops (no more starts sent)
[[record]] name = "PreviewStart" root = "server" type = "previewStart"
  members: lobbyId: string, matchId: string, relay: RelayEndpoint, token: string, seat: int, setup: RaceSetup
           # WatchStart's fields plus the lobby; the client plays it exactly as a WatchStart
```

Coordinator (`Coordinator.Watch.cs` beside `OnWatch`, about 60 lines):
- **Who may ask**: a welcomed player in **no** lobby (on the Quick Play page; a member already has WatchRace), for a Quick
  Play lobby, or a custom lobby that is listed and has no password. The lobby's build line and mode level must be the
  player's (as `Watch` checks `p.Modes < mode.Api`). Else `ErrorMessage` `no_such_lobby`, `not_racing`, `no_spectators`.
- **What it does**: keeps `p.Previewing = lobbyId`. If that lobby races (`Stage == Racing`, race not over) the player is
  sent `PreviewStart` at once; else at the lobby's next race start (`WatchersOf` sends to previewers too), until
  `PreviewRace{yes:false}`, the player enters any lobby or the queue, or leaves.
- **Not a member**: never in `Lobby.Members`, the roster, the player counts, the votes, the start grid, chat or the
  status page's numbers. The relay sees one more spectator.
- **Tokens**: one per (player, match), given again on a repeat ask (as `_watchTokens`: security audit 030 S1, one link
  holding many places). A new lobby asked replaces the old preview (its token lapses with the relay's silence rule).

## Cost on the relay

- Catch-up: at most 10 packets of 1.2 KB each 50 ms: ~240 KB/s down while it catches up. Measured on this PC (local
  server, 29 player seats + 1 CPU, race 120 s in): 7570 frames in 6.1 s, ~1230 frames/s, which is that ceiling
  (10 packets x 6 frames / 50 ms at 29 seats). A race 2 minutes in costs the relay ~1.5 MB per preview.
- Live: a racer's downstream, ~60 frames/s x seats x 6 B (~11 KB/s at 30 seats), and pings.
- Up: one input packet a frame (its acknowledgements) and its checksum reports, which the relay holds against the
  racers' vote and only logs (`WatcherReport`), as for any spectator.

## Abuse limits

- One preview per player at a time; `PreviewRace` at most once a second per player (the rate limiter's chat bucket or
  its own), more is `rate_limited`.
- Previews share `MostWatchers` (32) with the lobby's own watchers: reserve room for members, e.g. previews at most 16 a
  race (`PreviewersMost`); over it `no_spectators` (the client then shows the course's still).
- The relay's own guards stand: a spectator's packets need its cookie (S5), one that goes silent is sent nothing more,
  a spectator's inputs are dropped.

## Optional, for a faster first picture

`CatchUpPackets` for spectators only from 10 to 40 (`RaceSession.Watchers.cs` `TickWatchers` window): the catch-up of
a 2-minute, 30-seat race from ~6 s to about 1.5-2 s (then the PC's simulation bounds it: not measured past the relay's
ceiling). Cost: ~1 MB/s for those seconds per joining spectator; a racer's own catch-up (`RaceSession.Frames.cs`) left as
it is.

## The client when it lands

`net_lobby.cpp`: `LobbySession::Preview(lobbyId, yes)` sends it; `PreviewStart` is held per lobby id as a WatchStart is
held (its text as `Encode(MatchStart)`, its relay host by `RelayHost`). `app_views.c` `hero_source()` returns that text
and host instead of APP_HERO_MATCH's file; nothing else of the view changes.
