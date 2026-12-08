// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// quick_when.h: the Quick Play page's worked-out facts.
#include "quick_when.h"

#include <algorithm>
#include <climits>
#include <cstdio>

namespace fzgx::net::quick
{
std::int64_t Known(const lobby::StatusTimers& t, std::int32_t value, std::uint32_t bit)
{
  return (t.wire_absent & bit) || value < 0 ? -1 : value;
}

// YOU RACE IN, from the status's timing facts (lobby-screens-data.md "The estimate"; Online.Protocol StatusTimers):
// a number only with its source, aged by the status's age. A lobby counting down to its start, or on its way to a
// race (the vote, the draw shown, the machine choice): the server's clocks left, at most (an upper bound: a vote or a
// choice ends sooner; the games' load after is not counted, the server says no time for it). A race: the leader's
// laps left at its mean lap so far, then the clocks to the next race, about (only with live data and a lap done). The
// straggler wait is in no figure: its value may be "no bound" (negative), and a race's own end is not timed by it.
// A lobby below its voting minimum: "Starts at n racers", no number. A timer not known (absent, negative): no figure.
void When(mo_lobby& o, const lobby::LobbyView& l, const lobby::ServiceStatus& s, const lobby::RaceView* r, std::int64_t age,
          bool endsSaid, std::int64_t overForMs)
{
  o.when_ms = o.vote_ms = o.choose_ms = o.race_ends_ms = -1, o.when_kind = o.starts_at = 0;
  if (r && r->endsInMs && *r->endsInMs >= 0)
    o.race_ends_ms = static_cast<std::int32_t>(std::max<std::int64_t>(0, std::min<std::int64_t>(*r->endsInMs - age, INT_MAX)));
  const lobby::FormingMatchView* f = nullptr;
  for (const auto& m : s.starting)
    if (m.lobbyId && *m.lobbyId == l.id)
      f = &m;
  if (f && f->stage == "vote" && f->endsInMs && *f->endsInMs >= 0)
    o.vote_ms = static_cast<std::int32_t>(std::max<std::int64_t>(0, *f->endsInMs - age));
  else if (f && f->lobbyId)
    o.vote_ms = -2;   // (no vote now: none in its match, or its draw shown or later)
  if (f && f->stage == "choosing machines" && f->endsInMs && *f->endsInMs >= 0)
    o.choose_ms = static_cast<std::int32_t>(std::max<std::int64_t>(0, *f->endsInMs - age));
  const bool below = l.stage == "forming" && l.votingMinimum && *l.votingMinimum > 0 && o.players < *l.votingMinimum;
  if (!s.timers)
  {
    if (below)
      o.starts_at = *l.votingMinimum;
    return;
  }
  const auto& t = *s.timers;
  using B = lobby::StatusTimers::Bit;
  const std::int64_t vote = Known(t, t.voteMs, B::voteMs), reveal = Known(t, t.revealMs, B::revealMs),
                     choose = Known(t, t.chooseMs, B::chooseMs);
  // the sum of durations, -1 when one of them is not known
  const auto sum = [](std::initializer_list<std::int64_t> parts) {
    std::int64_t total = 0;
    for (const std::int64_t p : parts)
    {
      if (p < 0)
        return std::int64_t{-1};
      total += p;
    }
    return total;
  };
  const std::int64_t ends = f && f->endsInMs ? *f->endsInMs : -1;
  std::int64_t at = -1;
  int kind = MO_WHEN_AT_MOST;
  if (l.stage == "forming" && l.startsInMs)
    at = sum({*l.startsInMs, vote, reveal, choose});
  else if (below)
    o.starts_at = *l.votingMinimum;
  else if (f && f->endsInMs)
    at = f->stage == "vote" ? sum({ends, reveal, choose})
       : f->stage == "vote's end" ? sum({ends, choose})
       : f->stage == "choosing machines" ? sum({ends}) : -1;
  else if (overForMs >= 0 && l.stage == "racing")
  {
    // the race over (seen so overForMs ago): the racers' results at most, counted from that moment (not from the
    // status's time: `age` added back for the aging below), then the next match's clocks; at most
    at = sum({std::max<std::int64_t>(0, kResultsMostMs - overForMs), vote, reveal, choose});
    if (at >= 0)
      at += age;
  }
  else if (r && r->endsInMs && *r->endsInMs >= 0)
  {
    // the server's estimate of the race's end (from the status's time: aged below with the rest), then the next match's
    // clocks; about (an estimate), the straggler wait in no sum
    at = sum({*r->endsInMs, vote, reveal, choose});
    kind = MO_WHEN_ABOUT;
  }
  else if (r && !endsSaid && r->live && r->laps > 0)
  {
    const lobby::RacerLive* lead = nullptr;   // (LeaderLap's leader)
    for (const auto& x : r->live->racers)
      if (x.state != "out" && (!lead || (x.place > 0 && (lead->place <= 0 || x.place < lead->place))))
        lead = &x;
    if (lead && lead->state == "racing" && lead->lap >= 1 && lead->lap < r->laps && lead->totalMs >= lead->lapMs &&
        lead->lapMs >= 0)
    {
      const std::int64_t done = lead->totalMs - lead->lapMs, mean = done / lead->lap;
      at = sum({std::max<std::int64_t>(0, mean * (r->laps - lead->lap) - lead->lapMs), vote, reveal, choose});
      kind = MO_WHEN_ABOUT;
    }
  }
  if (at >= 0)
    o.when_ms = static_cast<std::int32_t>(std::max<std::int64_t>(0, std::min<std::int64_t>(at - age, INT_MAX))), o.when_kind = kind;
}

void RelayPings::Took(const std::string& id, std::optional<double> ms, std::int64_t now)
{
  if (!ms || *ms < 0)
  {
    kept_.erase(id);   // (no answer at all: none, until one comes)
    return;
  }
  Kept& k = kept_[id];
  k.ms.push_back(*ms), k.at = now;
  if (k.ms.size() > kKept)
    k.ms.erase(k.ms.begin());
}

int RelayPings::Ms(const std::string& id, std::int64_t now) const
{
  const auto it = kept_.find(id);
  if (it == kept_.end() || it->second.ms.empty() || now - it->second.at > kForgetMs)
    return -1;
  std::vector<double> v = it->second.ms;
  std::sort(v.begin(), v.end());
  const double m = v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2;
  return static_cast<int>(std::min(m + 0.5, 99999.0));
}

void Progress(mo_lobby& o, const lobby::RaceView& r, std::int64_t age)
{
  o.progress = MO_PROGRESS_LAPS;
  o.left_ms = o.length_ms = o.left = o.out = o.score_machine = -1;
  o.score_leader[0] = o.score_label[0] = 0, o.score = 0, o.score_metres = 0;
  if (!r.progress)
    return;
  const auto& p = *r.progress;
  const auto cut = [](std::int64_t v) { return static_cast<std::int32_t>(std::max<std::int64_t>(0, std::min<std::int64_t>(v, INT_MAX))); };
  if (p.kind == "time_left" && p.leftMs && p.lengthMs && *p.lengthMs > 0)
  {
    o.progress = MO_PROGRESS_TIME;
    o.left_ms = cut(static_cast<std::int64_t>(*p.leftMs) - age), o.length_ms = *p.lengthMs;
  }
  else if (p.kind == "players_left" && p.left && p.out && *p.left >= 0 && *p.out >= 0)
  {
    o.progress = MO_PROGRESS_PLAYERS;
    o.left = *p.left, o.out = *p.out;
  }
  else if (p.kind == "score_leader" && p.leaderSeat && p.score && *p.leaderSeat >= 0)
  {
    // the seats: the race's players, then its CPUs. A player's name is the progress's own (the public status lists no
    // race's players: StatusPage.Public); a CPU (no name) by its machine, its place among the CPUs the seats less the
    // players (their count: the list where it is there, else the live report's seats less the CPUs)
    const std::size_t seat = static_cast<std::size_t>(*p.leaderSeat);
    int seats = 0;
    for (const auto& x : r.live ? r.live->racers : std::vector<lobby::RacerLive>{})
      seats = std::max(seats, x.seat + 1);
    const std::size_t players = !r.players.empty() ? r.players.size() : static_cast<std::size_t>(std::max(seats - r.cpuRacers, 0));
    if (p.leader)
      std::snprintf(o.score_leader, sizeof o.score_leader, "%s", p.leader->c_str());
    else if (seat < r.players.size())
      std::snprintf(o.score_leader, sizeof o.score_leader, "%s", r.players[seat].name.c_str());
    else if (seat >= players && r.cpuMachines && seat - players < r.cpuMachines->size())
      o.score_machine = (*r.cpuMachines)[seat - players];
    else
      return;   // (a seat the status names no racer for: no leader to say)
    o.progress = MO_PROGRESS_SCORE;
    o.score = *p.score, o.score_metres = p.scoreKind.value_or("") == "metres";
    std::snprintf(o.score_label, sizeof o.score_label, "%s", p.scoreLabel.value_or("").c_str());
  }
}

std::string Brief(const std::string& build)
{
  std::string out;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t slash = build.find('/', at);
    const std::string part = build.substr(at, slash == std::string::npos ? std::string::npos : slash - at);
    out += part.substr(0, 8);
    if (slash == std::string::npos)
      return out;
    out += '/';
    at = slash + 1;
  }
}

bool Joinable(const lobby::LobbyView& l, const std::string& line, const std::optional<std::string>& build)
{
  if (!line.empty())
    return l.line && *l.line == line;
  return !l.line && l.build && build && *l.build == Brief(*build);
}
}  // namespace fzgx::net::quick
