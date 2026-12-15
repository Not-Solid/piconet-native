// trial.cpp: seasons the manager plays by itself against the stand-in race, to look at balance.h's numbers: how long
// a promotion takes, whether the account runs dry, where a team ends. Not a statement about the real game.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>

#include "manager/manager.h"

namespace manager
{
Trial PlayTrial(uint64_t seed, int seasons)
{
  Trial t;
  Save s;
  std::string why;
  if (!NewGame(seed, "Trial Team", "TRIAL", 6, 0, &s, &why))
    return t;
  t.tickets_least = s.tickets;
  while (s.season <= seasons)
  {
    // the cheapest level while the next race's fee stays in the account; a worn machine repaired first
    for (int car = 0; car < kCars; ++car)
      if (s.teams[0].condition[car] < 60 && RepairCost(s, car) + balance::kEntryFee[s.league] <= s.tickets)
        Repair(&s, car);
    for (;;)
    {
      int best = -1;
      for (int a = 0; a < kAreas; ++a)
        if (DevelopCost(s, a) >= 0 && (best < 0 || DevelopCost(s, a) < DevelopCost(s, best)))
          best = a;
      if (best < 0 || DevelopCost(s, best) + balance::kEntryFee[s.league] > s.tickets)
        break;
      Develop(&s, best);
    }
    if (s.tickets > 40)
      for (int k = kStands - 1; k >= 0; --k)
        if (BuildStand(&s, k, 1).ok)
          break;
    const RacePlan plan = Plan(s, DrawForm(s));
    const Report r = Apply(&s, plan, StandIn(s, plan));
    t.tickets_least = std::min(t.tickets_least, s.tickets);
    if (r.season_over)
    {
      t.final_places.push_back(r.final_place);
      ++t.seasons;
      t.highest_league = std::max(t.highest_league, s.league);
      if (r.moved > 0 && t.first_promotion == 0)
        t.first_promotion = r.season;
    }
  }
  t.league_at_end = s.league;
  t.tickets_at_end = s.tickets;
  for (int level : s.teams[0].level)
    t.levels_at_end += level;
  return t;
}
}  // namespace manager
