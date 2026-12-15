// league.cpp: a new game, a league's rivals and a season's calendar.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>
#include <numeric>

#include "manager/manager.h"
#include "names.h"
#include "rng.h"

namespace manager
{
namespace
{
// 0 to n - 1 in a drawn order
std::vector<int> Shuffled(int n, Rng* rng)
{
  std::vector<int> v(n);
  std::iota(v.begin(), v.end(), 0);
  for (int i = n - 1; i > 0; --i)
    std::swap(v[i], v[rng->Below(i + 1)]);
  return v;
}

std::string TagOf(const std::string& name)
{
  std::string tag;
  for (char c : name)
  {
    if (c >= 'a' && c <= 'z')
      c = static_cast<char>(c - 'a' + 'A');
    if (((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) && tag.size() < 6)
      tag += c;
  }
  return tag.empty() ? "TEAM" : tag;
}
}  // namespace

// Fourteen rivals for the league the save is in: names, machines and home tracks drawn with no repeats (the player's
// machine may be met again, its home track not), in five classes of strength (balance.h kRivalClasses).
void DrawRivals(Save* s)
{
  Rng rng(s->seed, kDrawRivals, s->season, s->league);
  const std::vector<int> names = Shuffled(RivalNameCount(), &rng);
  const std::vector<int> machines = Shuffled(MachineCount(), &rng);
  std::vector<int> homes = Shuffled(CourseCount(), &rng);
  homes.erase(std::remove(homes.begin(), homes.end(), s->teams[0].home), homes.end());
  const int floor = std::max(0, balance::kLevelCap[s->league] - 5);
  s->teams.resize(kTeams);
  for (int t = 1; t < kTeams; ++t)
  {
    Team& team = s->teams[t];
    team = Team{};
    team.name = RivalName(names[t - 1]);
    team.tag = TagOf(team.name);
    team.machine = machines[t - 1];
    team.home = homes[t - 1];
    const int cls = (t - 1) * balance::kRivalClasses / (kTeams - 1);   // 0 to 4, three teams a class (the last two)
    for (int a = 0; a < kAreas; ++a)
      team.level[a] = std::clamp(floor + cls + rng.Between(-1, 1), floor, balance::kLevelCap[s->league]);
  }
}

// The season's five race days: the player's home track and four rivals' (every season visits the player's), in a
// drawn order.
void DrawCalendar(Save* s)
{
  Rng rng(s->seed, kDrawCalendar, s->season, s->league);
  std::vector<int> rivals = Shuffled(kTeams - 1, &rng);
  std::vector<int> hosts = {0};
  for (int i = 0; i < kRaces - 1; ++i)
    hosts.push_back(rivals[i] + 1);
  const std::vector<int> order = Shuffled(kRaces, &rng);
  for (int i = 0; i < kRaces; ++i)
  {
    const int host = hosts[order[i]];
    s->calendar[i] = {s->teams[host].home, host};
  }
}

bool NewGame(uint64_t seed, const std::string& name, const std::string& tag, int machine, int home, Save* out,
             std::string* why)
{
  auto refuse = [&](const std::string& what) {
    if (why)
      *why = what;
    return false;
  };
  if (!ValidName(name))
    return refuse("A team's name is 1 to 24 plain characters, with no quote, backslash or space at an end.");
  if (!ValidTag(tag))
    return refuse("A team's tag is 1 to 10 of A-Z and 0-9: it floats over your machines in a race.");
  if (machine < 0 || machine >= MachineCount())
    return refuse("That is no machine of the game (piconet-manager machines lists them).");
  if (home < 0 || home >= CourseCount())
    return refuse("That is no cup course (piconet-manager courses lists them).");
  Save s;
  s.seed = seed;
  s.teams.resize(kTeams);
  s.teams[0].name = name;
  s.teams[0].tag = tag;
  s.teams[0].machine = machine;
  s.teams[0].home = home;
  DrawRivals(&s);
  DrawCalendar(&s);
  Book(&s, balance::kTicketsAtStart, "A new team's first tickets");
  *out = s;
  return true;
}
}  // namespace manager
