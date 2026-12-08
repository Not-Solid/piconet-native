// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The Quick Play page's facts from the server's status that are worked out, not copied (menu_quick.c; net_lobby.cpp
// fills the page's lobbies with them): YOU RACE IN and the vote's seconds (When), and whether this game can join a
// lobby (Joinable). Apart from net_lobby.cpp so its tests (tests/test_quick_when.cpp) reach them without the link.
#pragma once

#include <cstdint>
#include <map>
#include <vector>
#include <optional>
#include <string>

#include "lobby_messages.g.h"
#include "../menu/menu_online.h"

namespace fzgx::net::quick
{
namespace lobby = fzgx::net::lobby;

// A timer of the status (StatusTimers) as a duration: -1 when it is not one. A negative value is never a time (the
// straggler wait's -1 s is "until the last racer is back": no upper bound) and an absent one is not known; neither is
// ever added into a sum.
std::int64_t Known(const lobby::StatusTimers& t, std::int32_t value, std::uint32_t bit);

// YOU RACE IN (when_ms, when_kind, starts_at), the vote's seconds (vote_ms) and the machine choice's (choose_ms) of lobby `l` into `o`, from the status
// `s` taken `age` ms ago, and `r` its race (null: none). A number only with every part of it known; the straggler wait
// is never part of one.
// A race's end (RaceView.endsInMs, the server's estimate: 0 nobody still racing) is used whenever it is said: about
// that, then the clocks to the next race. Absent, `endsSaid` says whether this server sends the race's end where it knows
// it (a server of the lobby screens' last facts, its welcome's `avatars`): then the race's end is not honestly known
// and there is no figure (the page's words, "after this race"); a server from before: the leader's laps as before.
// The race's end aged into o.race_ends_ms (-1 not said).
// A race this game has seen over (`overForMs` >= 0: ms since it first saw it so, the lobby's LobbyRace.over or the
// status's endsInMs 0, nobody still racing): its racers' results last at most kResultsMostMs from then, so the figure
// counts down from that bound, then the next match's clocks as above; at most (REPORT B2: it stood still before).
void When(mo_lobby& o, const lobby::LobbyView& l, const lobby::ServiceStatus& s, const lobby::RaceView* r, std::int64_t age,
          bool endsSaid = false, std::int64_t overForMs = -1);

// The longest the racers' two results pages hold an online race's lobby: port/core/src/net_internal.h
// RESULTS_FIRST_PAGE 15 s + RESULTS_LEAVE 30 s + RESULTS_LEAVE_GRACE 3 s (kept equal by hand: the core's internals
// are not this library's).
constexpr std::int64_t kResultsMostMs = 15000 + 30000 + 3000;

// A race's progress as its mode says it (RaceView.progress: the server's, from the race's live report) into `o`:
// o.progress and its kind's values. None, or a kind this game does not know: MO_PROGRESS_LAPS (the leader's lap of the
// laps, as before). The clock's time left aged by `age` (ms since the status's time); a score leader by name from the
// race's players by seat, a CPU's seat by its machine (RaceView.cpuMachines, the seats after the players').
void Progress(mo_lobby& o, const lobby::RaceView& r, std::int64_t age);

// The Quick Play page's per-lobby ping (LobbyView.relay joined to LobbyList.relays by id; the relay protocol's keyless
// Ping 1, net_thread.cpp's measure: five pings, their median). Each relay's round trip as shown: the median of its last
// kKept answered measures; a measure with no answer at all, or none for kForgetMs, and it is none again.
class RelayPings
{
public:
  static constexpr std::size_t kKept = 3;
  static constexpr std::int64_t kForgetMs = 30000;
  void Took(const std::string& id, std::optional<double> ms, std::int64_t now);
  int Ms(const std::string& id, std::int64_t now) const;   // whole ms, -1 none
  void Clear() { kept_.clear(); }

private:
  struct Kept
  {
    std::vector<double> ms;   // oldest first
    std::int64_t at = 0;
  };
  std::map<std::string, Kept> kept_;
};

// A build as the server names it in the status (Coordinator.ShortBuild, BuildsTogether.Brief): each of its parts cut to
// its first 8 characters.
std::string Brief(const std::string& build);

// Whether this game can join (and preview) lobby `l`: the server keeps a lobby under a release line, or under a build
// when its players name none (Coordinator.KeyOf), so a game of line `line` joins only a lobby of that line, and a game
// that names no line only a lobby of no line whose build is its own (`build`, whole; compared as Brief).
bool Joinable(const lobby::LobbyView& l, const std::string& line, const std::optional<std::string>& build);
}  // namespace fzgx::net::quick
