// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// quick_when.cpp's own cases (no vectors): YOU RACE IN with the status's timers, a negative or absent one never a
// number in a sum (the test server's stragglerWaitMs -1000: "until the last racer is back"), and which lobbies this
// game joins (its line; else its build, as the server keeps lobbies: Coordinator.KeyOf).
//   test_quick_when
#include <cstdio>
#include <cstring>

#include "custom_rules.h"
#include "quick_when.h"

namespace lobby = fzgx::net::lobby;
namespace quick = fzgx::net::quick;
namespace rules = fzgx::net::rules;

namespace
{
int failed = 0, passed = 0;

void Expect(bool ok, const char* what)
{
  if (ok)
    ++passed;
  else
    ++failed, std::printf("test_quick_when: FAILED: %s\n", what);
}

lobby::StatusTimers Timers(std::int32_t vote, std::int32_t reveal, std::int32_t choose, std::int32_t straggler)
{
  lobby::StatusTimers t;
  t.voteMs = vote, t.revealMs = reveal, t.chooseMs = choose, t.stragglerWaitMs = straggler, t.startCountdownMs = 60000;
  return t;
}

mo_lobby Fresh(int players)
{
  mo_lobby o;
  std::memset(&o, 0, sizeof o);
  o.players = players;
  return o;
}

// a racing lobby whose leader is on lap 2 of 3, 50 s raced, 10 s into this lap (QuickPageWhen's mean: 20 s; 10 s left)
void Racing(lobby::LobbyView& l, lobby::RaceView& r)
{
  l.id = "l1", l.stage = "racing", l.raceId = "m1";
  r.id = "m1", r.laps = 3;
  r.live.emplace();
  lobby::RacerLive x;
  x.state = "racing", x.place = 1, x.lap = 2, x.totalMs = 50000, x.lapMs = 10000;
  r.live->racers.push_back(x);
}
}  // namespace

int main()
{
  // the test server's timers: the straggler wait -1 s ("no upper bound"); every other clock known
  lobby::ServiceStatus s;
  s.timers = Timers(10000, 4000, 40000, -1000);
  {
    lobby::LobbyView l;
    lobby::RaceView r;
    Racing(l, r);
    mo_lobby o = Fresh(4);
    quick::When(o, l, s, &r, 0);
    Expect(o.when_kind == MO_WHEN_ABOUT && o.when_ms == 10000 + 10000 + 4000 + 40000,
           "a racing lobby with a negative straggler wait: about, the straggler wait in no sum");
    // without live data: no figure at all (never an "at most" from the straggler wait)
    r.live.reset();
    o = Fresh(4);
    quick::When(o, l, s, &r, 0);
    Expect(o.when_ms == -1 && o.when_kind == 0, "a racing lobby without live data: blank");
  }
  {
    // a negative or absent clock that is part of a sum: no figure
    lobby::LobbyView l;
    lobby::RaceView r;
    Racing(l, r);
    lobby::ServiceStatus bad;
    bad.timers = Timers(10000, -1, 40000, 8000);
    mo_lobby o = Fresh(4);
    quick::When(o, l, bad, &r, 0);
    Expect(o.when_ms == -1, "a race whose reveal clock is negative: blank");
    bad.timers = Timers(10000, 4000, 40000, 8000);
    bad.timers->wire_absent |= lobby::StatusTimers::Bit::chooseMs;
    o = Fresh(4);
    quick::When(o, l, bad, &r, 0);
    Expect(o.when_ms == -1, "a race whose choice clock is absent: blank");
    lobby::LobbyView forming;
    forming.id = "l2", forming.stage = "forming", forming.startsInMs = 20000;
    o = Fresh(4);
    quick::When(o, forming, bad, nullptr, 0);
    Expect(o.when_ms == -1, "a countdown with the choice clock absent: blank");
    o = Fresh(4);
    quick::When(o, forming, s, nullptr, 1000);
    Expect(o.when_kind == MO_WHEN_AT_MOST && o.when_ms == 20000 + 10000 + 4000 + 40000 - 1000,
           "a countdown with every clock known (the straggler wait negative): at most, aged");
    Expect(quick::Known(*s.timers, s.timers->stragglerWaitMs, lobby::StatusTimers::Bit::stragglerWaitMs) == -1,
           "the straggler wait -1000 is not a time");
  }
  {
    // a match's vote: its seconds, and at most to the race
    lobby::LobbyView l;
    l.id = "l3", l.stage = "starting";
    lobby::FormingMatchView f;
    f.lobbyId = "l3", f.stage = "vote", f.endsInMs = 7000;
    lobby::ServiceStatus m = s;
    m.starting.push_back(f);
    mo_lobby o = Fresh(4);
    quick::When(o, l, m, nullptr, 0);
    Expect(o.vote_ms == 7000 && o.when_ms == 7000 + 4000 + 40000, "a vote: its seconds, at most to the race");
    m.starting[0].endsInMs = -5;
    o = Fresh(4);
    quick::When(o, l, m, nullptr, 0);
    Expect(o.vote_ms < 0 && o.when_ms == -1, "a vote whose end is negative: no seconds, blank");
    m.starting[0].stage = "choosing machines", m.starting[0].endsInMs = 9000;
    o = Fresh(4);
    quick::When(o, l, m, nullptr, 2000);
    Expect(o.choose_ms == 7000 && o.vote_ms == -2, "the machine choice: its seconds, aged; no vote");
    m.starting[0].endsInMs.reset();
    o = Fresh(4);
    quick::When(o, l, m, nullptr, 0);
    Expect(o.choose_ms == -1, "a machine choice with no end said: no seconds");
  }
  {
    // which lobbies this game joins
    lobby::LobbyView l;
    l.id = "l4";
    const std::optional<std::string> mine = std::string(40, 'a') + "/" + std::string(40, 'b') + "/" + std::string(40, 'c');
    Expect(quick::Brief(*mine) == "aaaaaaaa/bbbbbbbb/cccccccc", "a build's brief: each part's first 8");
    l.line = "0.7";
    Expect(quick::Joinable(l, "0.7", mine), "a lobby of this game's line");
    l.line = "0.6";
    Expect(!quick::Joinable(l, "0.7", mine), "a lobby of another line");
    l.line.reset(), l.build = "ffff/ffff/ffff";
    Expect(!quick::Joinable(l, "0.7", mine), "a lobby of no line and another build");
    l.build = "aaaaaaaa/bbbbbbbb/cccccccc";
    Expect(!quick::Joinable(l, "0.7", mine), "a lobby of no line, to a game of a line (the server keeps it apart)");
    Expect(quick::Joinable(l, "", mine), "a lobby of no line and this game's build, to a game of no line");
    l.build.reset();
    Expect(!quick::Joinable(l, "", mine), "a lobby of no line and no build named");
  }
  {
    // the race's end (RaceView.endsInMs): about, the end then the next match's clocks, aged; never the straggler wait
    lobby::LobbyView l;
    lobby::RaceView r;
    Racing(l, r);
    r.endsInMs = 30000;
    mo_lobby o = Fresh(4);
    quick::When(o, l, s, &r, 2000, true);
    Expect(o.when_kind == MO_WHEN_ABOUT && o.when_ms == 30000 + 10000 + 4000 + 40000 - 2000 && o.race_ends_ms == 28000,
           "a race whose end is said: about, its end and the clocks, aged");
    r.endsInMs = 0;
    o = Fresh(4);
    quick::When(o, l, s, &r, 0, true);
    Expect(o.when_ms == 10000 + 4000 + 40000 && o.race_ends_ms == 0, "a race with nobody still racing: the clocks alone");
    // absent: a server of the last facts does not know it (no figure); a server from before: the leader's laps
    r.endsInMs.reset();
    o = Fresh(4);
    quick::When(o, l, s, &r, 0, true);
    Expect(o.when_ms == -1 && o.when_kind == 0 && o.race_ends_ms == -1, "a race's end absent from a server that says it: blank");
    o = Fresh(4);
    quick::When(o, l, s, &r, 0, false);
    Expect(o.when_kind == MO_WHEN_ABOUT && o.when_ms == 10000 + 10000 + 4000 + 40000,
           "a race's end absent from a server from before: the leader's laps, as before");
    // said, with a clock of the sum not known: no figure, the end still said
    lobby::ServiceStatus bad;
    bad.timers = Timers(10000, -1, 40000, -1000);
    r.endsInMs = 30000;
    o = Fresh(4);
    quick::When(o, l, bad, &r, 0, true);
    Expect(o.when_ms == -1 && o.race_ends_ms == 30000, "a race's end with the reveal clock negative: no figure, the end kept");
    // a negative end is never a time
    r.endsInMs = -5;
    o = Fresh(4);
    quick::When(o, l, s, &r, 0, true);
    Expect(o.when_ms == -1 && o.race_ends_ms == -1, "a negative race's end: blank");
  }
  {
    // the per-lobby ping: the median of the last three answered measures; no answer, or none for 30 s: none
    quick::RelayPings p;
    Expect(p.Ms("r1", 0) == -1, "a relay never timed: none");
    p.Took("r1", 20.4, 0);
    Expect(p.Ms("r1", 0) == 20, "one measure: its ms");
    p.Took("r1", 90.0, 5000), p.Took("r1", 24.0, 10000);
    Expect(p.Ms("r1", 10000) == 24, "three measures: their median (a spike passed over)");
    p.Took("r1", 26.0, 15000);
    Expect(p.Ms("r1", 15000) == 26, "the oldest dropped past three");
    Expect(p.Ms("r1", 15000 + quick::RelayPings::kForgetMs + 1) == -1, "none for 30 s: none");
    p.Took("r1", std::nullopt, 20000);
    Expect(p.Ms("r1", 20000) == -1, "a measure with no answer: none");
  }
  {
    // a race's rules as lines: the essentials always, the rest only when moved
    lobby::VoteCard plain;
    plain.mode = "Grand Prix";
    plain.pack = "";
    plain.terms = lobby::Map{{"laps", 3}, {"racers", 30}, {"cpu-fill", 0}, {"mine-regen", 200}, {"boost-start", 0}};
    plain.moved = std::vector<std::string>{};
    auto lines = rules::Lines(rules::SetOf(plain));
    auto said = [](const std::vector<rules::RuleLine>& v) {
      std::string t;
      for (const auto& x : v)
        t += (t.empty() ? "" : " | ") + x.label + ": " + x.value + (x.moved ? " *" : "");
      return t;
    };
    Expect(said(lines) == "Stats: Stock | Mode: Grand Prix | Laps: 3 | Racers: 30 | CPU racers: Vote",
           ("a plain Quick Play card: the essentials only: " + said(lines)).c_str());
    lobby::VoteCard ko;
    ko.mode = "Knockout", ko.badge = "KNOCKOUT";
    ko.pack = "GX Unleashed";
    ko.terms = lobby::Map{{"laps", 0}, {"racers", 30}, {"cpu-fill", 1}, {"mine-regen", 0}, {"boost-start", 1},
                          {"finish-limit", 90}, {"cpu-level", 3}};
    ko.moved = std::vector<std::string>{"laps", "cpu-fill", "mine-regen", "boost-start", "stat-pack"};
    lines = rules::Lines(rules::SetOf(ko));
    Expect(said(lines) == "Stats: GX Unleashed * | Mode: Knockout | Laps: Unlimited * | Racers: 30 | CPU racers: Always * | "
                          "Boost from the start: On * | Mines respawn: Off *",
           ("a Knockout card: the essentials, then what moved: " + said(lines)).c_str());
    ko.moved.reset();
    lines = rules::Lines(rules::SetOf(ko));
    Expect(lines.size() == 5, "moved absent (a server from before): the essentials only");
    lobby::VoteCard old;   // (a server from before: mode and laps only)
    old.mode = "Grand Prix", old.laps = 3;
    lines = rules::Lines(rules::SetOf(old));
    Expect(said(lines) == "Mode: Grand Prix | Laps: 3", ("a card of a server from before: " + said(lines)).c_str());
    plain.terms->push_back({"laps", -1});   // (Random: laps by course; the last of a key read)
    lines = rules::Lines(rules::SetOf(plain));
    Expect(lines.size() == 5 && lines[2].value == "By course", "Random's laps by course");
    // Quick Play's own rules: its mode's terms over its values, nothing moved
    lobby::LobbyRules qp;
    qp.values = lobby::Map{{"racers", 30}, {"cpu-fill", 0}, {"mine-regen", 200}};
    qp.mode.emplace();
    qp.mode->name = "Grand Prix";
    qp.mode->terms = lobby::Map{{"laps", -1}, {"mine-regen", 300}};
    lines = rules::Lines(rules::SetOf(qp));
    Expect(said(lines) == "Stats: Stock | Mode: Grand Prix | Laps: By course | Racers: 30 | CPU racers: Vote",
           ("Quick Play's rules: the essentials only: " + said(lines)).c_str());
  }
  {
    // a race's progress as its mode says it (RaceView.progress): none, or a kind not known, is the laps; the clock's
    // time left aged by the status's age, never below 0; the racers in and out; a score leader by name, a CPU by its
    // machine (the seats after the players'), a seat the status names no racer for none
    lobby::RaceView r;
    r.players.resize(2);
    r.players[0].name = "ANA", r.players[1].name = "BEN";
    mo_lobby o = Fresh(2);
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_LAPS && o.left_ms == -1 && o.score_machine == -1, "no progress: the laps");
    r.progress.emplace();
    r.progress->kind = "later's own kind", r.progress->leftMs = 5000, r.progress->lengthMs = 60000;
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_LAPS, "a kind this game does not know: the laps");
    r.progress->kind = "time_left";
    quick::Progress(o, r, 2000);
    Expect(o.progress == MO_PROGRESS_TIME && o.left_ms == 3000 && o.length_ms == 60000, "the clock's time left, aged");
    quick::Progress(o, r, 9000);
    Expect(o.left_ms == 0, "the clock never below 0");
    r.progress->lengthMs.reset();
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_LAPS, "a clock without its length: the laps");
    r.progress.emplace();
    r.progress->kind = "players_left", r.progress->left = 8, r.progress->out = 4;
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_PLAYERS && o.left == 8 && o.out == 4, "the racers in and out");
    r.progress.emplace();
    r.progress->kind = "score_leader", r.progress->leaderSeat = 1, r.progress->leader = "BEN", r.progress->score = 23;
    r.progress->scoreKind = "points", r.progress->scoreLabel = "POINTS";
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_SCORE && std::strcmp(o.score_leader, "BEN") == 0 && o.score == 23 && !o.score_metres &&
               std::strcmp(o.score_label, "POINTS") == 0 && o.score_machine == -1, "a player leads on points");
    r.progress->leaderSeat = 3, r.progress->leader.reset(), r.progress->scoreKind = "metres";
    r.cpuMachines = std::vector<std::int32_t>{11, 29};
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_SCORE && o.score_leader[0] == 0 && o.score_machine == 29 && o.score_metres,
           "a CPU leads: its machine");
    r.progress->leaderSeat = 4;
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_LAPS, "a seat with no racer: the laps");
    // the public status (no race's players listed: StatusPage.Public): a player by the progress's name, a CPU by the
    // live report's seats less the CPUs (5 seats, 2 CPUs: seats 3 and 4)
    r.players.clear();
    r.cpuRacers = 2;
    r.live.emplace();
    r.live->racers.resize(5);
    for (int i = 0; i < 5; i++)
      r.live->racers[static_cast<std::size_t>(i)].seat = i;
    r.progress->leaderSeat = 4, r.progress->leader.reset(), r.progress->scoreKind = "points";
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_SCORE && o.score_leader[0] == 0 && o.score_machine == 29, "public: a CPU leads, its machine");
    r.progress->leaderSeat = 1, r.progress->leader = "BEN";
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_SCORE && std::strcmp(o.score_leader, "BEN") == 0 && o.score_machine == -1,
           "public: a player leads, the progress's name");
    r.progress->leader.reset();
    quick::Progress(o, r, 0);
    Expect(o.progress == MO_PROGRESS_LAPS, "public: a player's seat with no name: the laps");
  }
  {
    // a race seen over (REPORT B2: "race in about 54 s unchanged for 48 s"): the results' most counted down from the
    // moment it was seen over, then the next match's clocks; at most; the status's age changes nothing (the count is
    // this game's own); the straggler wait in no sum
    lobby::LobbyView l;
    lobby::RaceView r;
    Racing(l, r);
    r.endsInMs = 0;
    const std::int64_t next = 10000 + 4000 + 40000;
    mo_lobby o = Fresh(4);
    quick::When(o, l, s, &r, 0, true, 0);
    Expect(o.when_kind == MO_WHEN_AT_MOST && o.when_ms == quick::kResultsMostMs + next,
           "seen over just now: at most the results' 48 s and the next match's clocks");
    o = Fresh(4);
    quick::When(o, l, s, &r, 3000, true, 20000);
    Expect(o.when_kind == MO_WHEN_AT_MOST && o.when_ms == quick::kResultsMostMs - 20000 + next,
           "20 s after: 20 s less, whatever the status's age (3 s)");
    o = Fresh(4);
    quick::When(o, l, s, &r, 0, true, 21000);
    Expect(o.when_ms == quick::kResultsMostMs - 21000 + next, "a second later: a second less (it counts down)");
    o = Fresh(4);
    quick::When(o, l, s, &r, 0, true, 60000);
    Expect(o.when_kind == MO_WHEN_AT_MOST && o.when_ms == next, "past the results' most: the next match's clocks alone");
    Expect(quick::kResultsMostMs == 48000, "the results' most: 15 s + 30 s + 3 s");
    // over by the lobby's word with no race in the status: the same figure (the own lobby: LobbyRace.over)
    o = Fresh(4);
    quick::When(o, l, s, nullptr, 0, true, 8000);
    Expect(o.when_kind == MO_WHEN_AT_MOST && o.when_ms == quick::kResultsMostMs - 8000 + next, "over with no race view: the same");
    // a clock not known: no figure
    lobby::ServiceStatus bad;
    bad.timers = Timers(10000, -1, 40000, -1000);
    o = Fresh(4);
    quick::When(o, l, bad, &r, 0, true, 0);
    Expect(o.when_ms == -1 && o.when_kind == 0, "over, a clock of the next match not known: blank");
    // not seen over (-1): as before (endsInMs 0: the clocks alone, about)
    o = Fresh(4);
    quick::When(o, l, s, &r, 0, true, -1);
    Expect(o.when_kind == MO_WHEN_ABOUT && o.when_ms == next, "not seen over: as before");
    // a lobby that formed again: its forming clocks, never the results' (overForMs is for a racing lobby only)
    lobby::LobbyView f;
    f.id = "l1", f.stage = "forming", f.startsInMs = 5000;
    o = Fresh(4);
    quick::When(o, f, s, nullptr, 0, true, 30000);
    Expect(o.when_kind == MO_WHEN_AT_MOST && o.when_ms == 5000 + next, "forming again: the start's countdown, not the results'");
  }
  std::printf("test_quick_when: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
