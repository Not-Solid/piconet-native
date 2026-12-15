// online.cpp: an online race's tickets, and a tip on it, booked from the race's replay.
//
// The player's own machine keeps the account (README.md "What is local"): the replay says who raced and how they
// placed, the manager works the tickets out and books them, once a race. Nothing here is proof against a changed
// save file; a server that kept the account would call the same two functions of balance.h and Book.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>

#include "manager/manager.h"

namespace manager
{
namespace
{
std::string Tickets(int n) { return std::to_string(n) + (n == 1 ? " ticket" : " tickets"); }
std::string Ordinal(int n)
{
  const int t = n % 100;
  const char* end = t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
  return std::to_string(n) + end;
}
}  // namespace

OnlineReport BookOnline(Save* s, const ReplayFacts& f)
{
  OnlineReport r;
  if (f.practice)
  {
    r.text = "A practice: not an online race.";
    return r;
  }
  if (!f.results)
  {
    r.text = "No results in the replay: the race was left before its end.";
    return r;
  }
  if (!f.human[f.recorder] || f.rank[f.recorder] < 0)
  {
    r.text = "The replay was not recorded from a racer's seat.";
    return r;
  }
  for (int seat = 0; seat < kSeats; ++seat)
    r.humans += f.human[seat] && f.rank[seat] >= 0;
  if (r.humans < 2)
  {
    r.text = "Raced with no other player: nothing to earn.";
    return r;
  }
  const std::string key = f.match + "@" + f.recorded;
  if (std::find(s->booked.begin(), s->booked.end(), key) != s->booked.end())
  {
    r.text = "Already booked.";
    return r;
  }
  r.place = 1;
  for (int seat = 0; seat < kSeats; ++seat)
    r.place += f.human[seat] && f.rank[seat] >= 0 && f.rank[seat] < f.rank[f.recorder];
  r.tickets = balance::OnlinePayout(r.humans, r.place);
  r.counted = true;
  s->booked.push_back(key);
  const std::string what = Ordinal(r.place) + " of " + std::to_string(r.humans) + " players";
  if (r.tickets > 0)
    Book(s, r.tickets, "Online race: " + what);
  r.text = "Online race " + f.match + ": " + what + ", " + Tickets(r.tickets) + ".";

  if (s->tip.open)
  {
    const int tip = s->tip.tip, stake = s->tip.stake;
    const int covered = balance::TipPlaces(tip, r.humans);
    s->tip = OpenTip{};
    r.tip_settled = true;
    if (covered == 0)
    {
      r.tip_return = stake;
      Book(s, stake, std::string("Tip given back: ") + TipName(tip) + " cannot be made among " +
                         std::to_string(r.humans) + " players");
      r.text += std::string(" Your tip (") + TipName(tip) + ") cannot be made in so small a field: the stake is back.";
    }
    else if (r.place <= covered)
    {
      r.tip_won = true;
      r.tip_return = balance::TipReturn(tip, r.humans, stake);
      Book(s, r.tip_return, std::string("Tip won: ") + TipName(tip) + ", stake " + std::to_string(stake) + ", " + what);
      r.text += std::string(" Your tip (") + TipName(tip) + ", stake " + std::to_string(stake) + ") came in: " +
                Tickets(r.tip_return) + " back.";
    }
    else
      r.text += std::string(" Your tip (") + TipName(tip) + ", stake " + std::to_string(stake) + ") did not come in.";
  }
  return r;
}

Answer PlaceTip(Save* s, int tip, int stake)
{
  if (tip < 0 || tip >= balance::kTips)
    return {false, "There is no such tip: win, podium or half."};
  if (stake < balance::kStakeLeast || stake > balance::kStakeMost)
    return {false, "A stake is " + std::to_string(balance::kStakeLeast) + " to " + std::to_string(balance::kStakeMost) +
                       " tickets."};
  if (s->tip.open)
    return {false, std::string("A tip is open already (") + TipName(s->tip.tip) + ", stake " +
                       std::to_string(s->tip.stake) + "): it is settled on your next online race."};
  if (!Book(s, -stake, std::string("Tip placed: ") + TipName(tip)))
    return {false, "The team has " + Tickets(s->tickets) + ": not enough for that stake."};
  s->tip = {true, tip, stake};
  return {true, std::string("Tip placed on your next online race: ") + TipName(tip) + ", stake " + Tickets(stake) +
                    ". It pays the stake times the players, over the places it covers."};
}

Answer CancelTip(Save* s)
{
  if (!s->tip.open)
    return {false, "No tip is open."};
  const int stake = s->tip.stake;
  Book(s, stake, std::string("Tip taken back: ") + TipName(s->tip.tip));
  s->tip = OpenTip{};
  return {true, "The tip is taken back: " + Tickets(stake) + " returned."};
}
}  // namespace manager
