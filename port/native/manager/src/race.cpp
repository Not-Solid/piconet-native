// race.cpp: a race planned from the save, written as a mode file, raced by a stand-in where no game is at hand, and
// its result booked.
//
// The plan is the one place a team's levels become numbers of the race: a counted level (held to the league's cap,
// thinned by the machine's wear) gives each stat's factor (balance.h), which the mode file writes over the machine's
// own stat at the start. The stand-in reads the same plan, so what helps in the game helps there too; how much it
// helps in the game is not measured (README.md "Not verified").
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>
#include <cstdio>
#include <numeric>

#include "manager/manager.h"
#include "names.h"
#include "rng.h"

namespace manager
{
namespace
{
// how much of the stand-in's strength a level of each area is, in thousandths
constexpr std::array<int, kAreas> kAreaWeight = {1000, 800, 800, 400};

std::string Fixed(double v)
{
  char text[32];
  std::snprintf(text, sizeof text, "%.4f", v);
  return text;
}
std::string Tickets(int n) { return std::to_string(n) + (n == 1 ? " ticket" : " tickets"); }
std::string Ordinal(int n)
{
  const int t = n % 100;
  const char* end = t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
  return std::to_string(n) + end;
}

// what there is to pay, taken as far as the account goes: a team is never refused its race over a fee
int Charge(Save* s, int amount, const std::string& reason)
{
  const int taken = std::min(amount, s->tickets);
  if (taken > 0)
    Book(s, -taken, taken < amount ? reason + " (the account was empty: the rest is let go)" : reason);
  return taken;
}
}  // namespace

std::array<int, kSeats> DrawForm(const Save& s)
{
  Rng rng(s.seed, kDrawForm, s.season, s.race);
  const int most = static_cast<int>(balance::kForm * 10000 + 0.5);
  std::array<int, kSeats> form{};
  for (int& f : form)
    f = rng.Between(-most, most);
  return form;
}

RacePlan Plan(const Save& s, const std::array<int, kSeats>& form)
{
  RacePlan p;
  p.season = s.season;
  p.race = s.race;
  p.league = s.league;
  p.course = s.calendar[s.race].course;
  p.host = s.calendar[s.race].host;
  p.pit_energy = p.host == 0 ? balance::kPitEnergyPerLevel * s.buildings[kPits] : 0;
  for (int seat = 0; seat < kSeats; ++seat)
  {
    SeatPlan& sp = p.seat[seat];
    sp.team = seat / kCars;
    sp.car = seat % kCars;
    const Team& t = s.teams[sp.team];
    sp.machine = t.machine;
    // the levels that count, in thousandths: held to the cap (the player's wind tunnel raises it), thinned by wear
    const int cap = sp.team == 0 ? LevelCap(s) : balance::kLevelCap[s.league];
    const int share = static_cast<int>(balance::kWornShare * 100 + 0.5);   // percent kept at condition 0
    const int kept = share + (100 - share) * t.condition[sp.car] / 100;    // percent kept now
    std::array<int, kAreas> e{};
    for (int a = 0; a < kAreas; ++a)
    {
      e[a] = std::min(t.level[a], cap) * 1000 * kept / 100;
      sp.strength += e[a] * kAreaWeight[a] / 1000;
    }
    const double day = 1.0 + form[seat] / 10000.0;
    sp.speed = (1.0 + balance::kSpeedPerLevel * e[kDrive] / 1000.0) * day;
    sp.accel = (1.0 + balance::kAccelPerLevel * e[kDrive] / 1000.0) * day;
    sp.boost_strength = 1.0 + balance::kBoostStrengthPerLevel * e[kBooster] / 1000.0;
    sp.boost_length = 1.0 + balance::kBoostLengthPerLevel * e[kBooster] / 1000.0;
    sp.grip = 1.0 + balance::kGripPerLevel * e[kChassis] / 1000.0;
    sp.turn = 1.0 + balance::kTurnPerLevel * e[kChassis] / 1000.0;
    sp.body = std::max(0.2, 1.0 - balance::kBodyPerLevel * e[kBody] / 1000.0);
    sp.energy = 100 + balance::kEnergyPerLevel * e[kBody] / 1000;
    // the day's form as the levels of Drive it is worth
    sp.strength += static_cast<int>(form[seat] / 10000.0 / balance::kSpeedPerLevel * 1000.0);
    sp.wreck_percent = std::max(1, 6 - e[kBody] / 4000);
  }
  return p;
}

std::string ModeText(const Save& s, const RacePlan& p)
{
  const Team& mine = s.teams[0];
  std::string t;
  t += "mode \"Team Manager\" {\n  api 0.7.60;\n  badge \"MANAGER\";\n";
  t += "  about \"" + std::string(LeagueName(p.league)) + " league, season " + std::to_string(p.season) + ", race " +
       std::to_string(p.race + 1) + " of " + std::to_string(kRaces) + ". The CPU races " + mine.name +
       "'s two machines: start it with 29 CPU racers and watch.\";\n}\n\n";
  t += "// Written by piconet-manager for this one race (port/native/manager). Do not edit it: the manager knows the\n"
       "// race's replay by this file's hash, and a changed file is another race.\n\n";
  t += "racers 30;\ncpus always;\ncpu_level " + std::to_string(p.league) + ";\nlaps " + std::to_string(balance::kLaps) +
       ";\ncourse \"" + CourseName(p.course) + "\";\nrestore on;\ncustoms off;\n";
  // Team t races seats 2t and 2t + 1, the player's team the first two.
  t += "machine by seat [";
  for (int seat = 0; seat < kSeats; ++seat)
    t += std::string(seat ? ", " : "") + "\"" + MachineName(p.seat[seat].machine) + "\"";
  t += "];\n\n";
  t += "seat real k_speed;\nseat real k_accel;\nseat real k_boost;\nseat real k_length;\nseat real k_grip;\n"
       "seat real k_turn;\nseat real k_body;\nseat real k_energy;\n\n";
  // Each seat's factors: its team's levels, its wear and its form of the day (the manager's numbers, written out).
  t += "rule \"Engines\" {\n  event game_start;\n  do {\n    for each seat {\n";
  for (int seat = 0; seat < kSeats; ++seat)
  {
    const SeatPlan& sp = p.seat[seat];
    t += "      if (seat.index == " + std::to_string(seat) + ") { seat.k_speed = " + Fixed(sp.speed) +
         "; seat.k_accel = " + Fixed(sp.accel) + "; seat.k_boost = " + Fixed(sp.boost_strength) +
         "; seat.k_length = " + Fixed(sp.boost_length) + "; seat.k_grip = " + Fixed(sp.grip) + "; seat.k_turn = " +
         Fixed(sp.turn) + "; seat.k_body = " + Fixed(sp.body) + "; seat.k_energy = " + std::to_string(sp.energy) +
         ".0; }\n";
  }
  t += "    }\n    for each seat {\n"
       "      seat.stat.max_speed = seat.stat.base.max_speed * seat.k_speed;\n"
       "      seat.stat.accel = seat.stat.base.accel * seat.k_accel;\n"
       "      seat.stat.boost_strength = seat.stat.base.boost_strength * seat.k_boost;\n"
       "      seat.stat.boost_length = seat.stat.base.boost_length * seat.k_length;\n"
       "      seat.max_energy = seat.k_energy;\n"
       "      seat.energy = seat.k_energy;\n"
       "    }\n"
       "    for each seat where index < " + std::to_string(kCars) + " {\n"
       "      tag seat, \"" + mine.tag + "\";\n"
       "      map_mark seat, 0xFFD040;\n"
       "    }\n  }\n}\n\n";
  // The rest of the factors a step later (a step takes 256 actions at the most), and the player's seat to the CPU.
  t += "rule \"Handling\" {\n  event countdown;\n  do {\n    for each seat {\n"
       "      seat.stat.grip = seat.stat.base.grip * seat.k_grip;\n"
       "      seat.stat.turn = seat.stat.base.turn * seat.k_turn;\n"
       "      seat.stat.body = seat.stat.base.body * seat.k_body;\n"
       "    }\n"
       "    for each seat where is_human {\n      hand_to_cpu seat;\n    }\n"
       "    say \"Team Manager: the CPU races your two machines.\";\n  }\n}\n\n";
  t += "rule \"Go\" {\n  event race_start;\n  do {\n    say off;\n  }\n}\n";
  if (p.pit_energy > 0)
  {
    // The home track's pits (the building's level): the player's machines take energy at each lap's line.
    t += "\nrule \"Home pit crew\" {\n  event lap(s);\n  when s.index < " + std::to_string(kCars) + ";\n  do {\n"
         "    s.energy = min(s.energy + " + std::to_string(p.pit_energy) + ".0, s.max_energy);\n  }\n}\n";
  }
  return t;
}

namespace
{
// each seat's score in the stand-in: its strength and a draw; a bad race now and then
std::array<int, kSeats> Scores(const Save& s, const RacePlan& p)
{
  Rng rng(s.seed, kDrawStandIn, p.season, p.race);
  std::array<int, kSeats> score{};
  for (int seat = 0; seat < kSeats; ++seat)
  {
    int noise = 0;                                  // three draws of -2000 to 2000: -6 to 6 levels, 2 the usual
    for (int i = 0; i < 3; ++i)
      noise += rng.Between(-2000, 2000);
    score[seat] = p.seat[seat].strength + noise;
    if (rng.Percent(p.seat[seat].wreck_percent))
      score[seat] -= 8000;                          // a wreck and its restore
  }
  return score;
}
std::vector<int> ByScore(const std::array<int, kSeats>& score)
{
  std::vector<int> order(kSeats);
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return score[a] > score[b]; });
  return order;
}
}  // namespace

Result StandIn(const Save& s, const RacePlan& p)
{
  Result r;
  r.stand_in = true;
  const std::vector<int> order = ByScore(Scores(s, p));
  for (int i = 0; i < kSeats; ++i)
    r.place[order[i]] = i + 1;
  return r;
}

bool StandInRound(const Save& s, const RacePlan& p, int place_a, int place_b, Result* out, std::string* why)
{
  if (place_a < 1 || place_a > kSeats || place_b < 1 || place_b > kSeats || place_a == place_b)
  {
    if (why)
      *why = "Two different places from 1 to 30: your first machine's, then your second's.";
    return false;
  }
  Result r;
  r.stand_in = true;
  r.place[0] = place_a;
  r.place[1] = place_b;
  int next = 1;
  for (int seat : ByScore(Scores(s, p)))
  {
    if (seat < kCars)
      continue;
    while (next == place_a || next == place_b)
      ++next;
    r.place[seat] = next++;
  }
  *out = r;
  return true;
}

namespace
{
// A team in a rival's place: from the league below (weak) or from the league above (strong).
void Newcomer(Save* s, int team, bool from_above, Rng* rng, std::vector<bool>* names_used)
{
  Team& t = s->teams[team];
  int name = rng->Below(RivalNameCount());
  while ((*names_used)[name])
    name = (name + 1) % RivalNameCount();
  (*names_used)[name] = true;
  const int home = t.home;                       // the home track stays: the calendar's courses stay apart
  t = Team{};
  t.name = RivalName(name);
  t.tag = "RIVAL";
  t.machine = rng->Below(MachineCount());
  t.home = home;
  const int cap = balance::kLevelCap[s->league], floor = std::max(0, cap - 5);
  for (int a = 0; a < kAreas; ++a)
    t.level[a] = from_above ? cap - rng->Below(3) : floor + rng->Below(2);
}

void EndSeason(Save* s, Report* r)
{
  const std::vector<int> table = Table(*s);
  const int place = TablePlace(*s, 0);
  r->season_over = true;
  r->final_place = place;
  r->lines.push_back("The season is over: " + s->teams[0].name + " finished " + Ordinal(place) + " of " +
                     std::to_string(kTeams) + " in the " + LeagueName(s->league) + " league.");
  if (place == 1)
  {
    r->bonus = balance::kChampionBonus[s->league];
    ++s->seasons_won;
    Book(s, r->bonus, std::string("Champion of the ") + LeagueName(s->league) + " league");
    r->lines.push_back("Champions! The league pays " + Tickets(r->bonus) + ".");
  }
  else if (place <= balance::kMoves && balance::kPromotionBonus[s->league] > 0)
  {
    r->bonus = balance::kPromotionBonus[s->league];
    Book(s, r->bonus, std::string("Promotion from the ") + LeagueName(s->league) + " league");
    r->lines.push_back("A promotion place: the league pays " + Tickets(r->bonus) + ".");
  }
  if (place <= balance::kMoves && s->league < kLeagues - 1)
    r->moved = 1;
  else if (place > kTeams - balance::kMoves && s->league > 0)
    r->moved = -1;

  const int old_league = s->league;
  s->league += r->moved;
  r->new_league = s->league;
  s->promotions += r->moved > 0;
  s->relegations += r->moved < 0;
  ++s->season;
  s->race = 0;
  for (Team& t : s->teams)
  {
    t.points = 0;
    t.best = 0;
  }
  if (r->moved != 0)
  {
    DrawRivals(s);   // another league: other rivals
    r->lines.push_back(r->moved > 0 ? std::string("Promoted to the ") + LeagueName(s->league) + " league."
                                    : std::string("Relegated to the ") + LeagueName(s->league) +
                                          " league. The levels stay, and count to that league's cap.");
  }
  else
  {
    // the same league: the rivals that went up are replaced by teams from above, those that went down by teams from
    // below (the Master league sends nobody up, the Novice league nobody down)
    Rng rng(s->seed, kDrawNewcomer, s->season, s->league);
    std::vector<bool> used(RivalNameCount(), false);
    for (int t = 1; t < kTeams; ++t)
      for (int n = 0; n < RivalNameCount(); ++n)
        if (s->teams[t].name == RivalName(n))
          used[n] = true;
    for (int i = 0; i < kTeams; ++i)
    {
      const int team = table[i];
      if (team == 0)
        continue;
      if (i < balance::kMoves && old_league < kLeagues - 1)
        Newcomer(s, team, true, &rng, &used);
      else if (i >= kTeams - balance::kMoves && old_league > 0)
        Newcomer(s, team, false, &rng, &used);
    }
    r->lines.push_back(std::string("Another season in the ") + LeagueName(s->league) + " league.");
  }
  DrawCalendar(s);
}
}  // namespace

Report Apply(Save* s, const RacePlan& p, const Result& result)
{
  Report r;
  r.season = p.season;
  r.race = p.race;
  r.league = p.league;
  r.course = p.course;
  r.home = p.host == 0;
  const std::string where = std::string(LeagueName(p.league)) + ", season " + std::to_string(p.season) + ", race " +
                            std::to_string(p.race + 1);
  r.lines.push_back("Race " + std::to_string(p.race + 1) + " of " + std::to_string(kRaces) + ": " +
                    CourseName(p.course) + (r.home ? " (your home track)" : "") +
                    (result.stand_in ? " [stand-in result]" : ""));
  const int place_before = TablePlace(*s, 0);

  // the points, every team's
  for (int seat = 0; seat < kSeats; ++seat)
  {
    Team& t = s->teams[seat / kCars];
    const int place = result.place[seat];
    t.points += balance::kPoints[place - 1];
    t.best = t.best == 0 ? place : std::min(t.best, place);
  }
  // the player's prizes, the fee, a home race's takings
  for (int car = 0; car < kCars; ++car)
  {
    r.place[car] = result.place[car];
    r.prize[car] = balance::Prize(p.league, r.place[car]);
    r.points += balance::kPoints[r.place[car] - 1];
    if (r.prize[car] > 0)
      Book(s, r.prize[car], "Prize: machine " + std::to_string(car + 1) + ", " + Ordinal(r.place[car]) + " (" + where + ")");
    r.lines.push_back("Machine " + std::to_string(car + 1) + ": " + Ordinal(r.place[car]) + ", " +
                      std::to_string(balance::kPoints[r.place[car] - 1]) + " points, prize " + Tickets(r.prize[car]) + ".");
  }
  r.sponsor = balance::kSponsor[p.league];
  Book(s, r.sponsor, "Sponsors (" + where + ")");
  r.fee = Charge(s, balance::kEntryFee[p.league], "Entry fee (" + where + ")");
  r.lines.push_back("Sponsors: " + Tickets(r.sponsor) + ". Entry fee: " + Tickets(r.fee) + ".");
  if (r.home)
  {
    r.attendance = balance::Attendance(p.league, place_before);
    int full = 0, upkeep = 0;
    for (int k = 0; k < kStands; ++k)
    {
      full += s->stands[k] * balance::kStandIncome[k];
      upkeep += s->stands[k] * balance::kStandUpkeep[k];
    }
    r.gate = (full * r.attendance + 50) / 100;
    if (r.gate > 0)
      Book(s, r.gate, "Home race takings, " + std::to_string(r.attendance) + "% sold (" + where + ")");
    r.upkeep = Charge(s, upkeep, "Stands' upkeep (" + where + ")");
    if (Places(*s) > 0)
      r.lines.push_back("Home race: " + std::to_string(r.attendance) + "% of " + std::to_string(Places(*s)) +
                        " places sold, takings " + Tickets(r.gate) + ", upkeep " + Tickets(r.upkeep) + ".");
    else
      r.lines.push_back("Home race: no stands yet, so no takings.");
  }
  // wear
  Rng wear(s->seed, kDrawWear, p.season, p.race);
  for (int car = 0; car < kCars; ++car)
  {
    const int raw = wear.Between(balance::kWearLeast, balance::kWearMost);
    r.wear[car] = std::max(1, raw * (100 - balance::kWorkshopWearPercent * s->buildings[kWorkshop]) / 100);
    int& c = s->teams[0].condition[car];
    c = std::max(balance::kConditionFloor, c - r.wear[car]);
  }
  r.lines.push_back("Condition: machine 1 " + std::to_string(s->teams[0].condition[0]) + "%, machine 2 " +
                    std::to_string(s->teams[0].condition[1]) + "%.");
  // the rivals develop
  Rng growth(s->seed, kDrawGrowth, p.season, p.race);
  for (int t = 1; t < kTeams; ++t)
  {
    const int area = growth.Below(kAreas);
    if (growth.Percent(balance::kRivalGrowthPercent) && s->teams[t].level[area] < balance::kLevelCap[p.league])
      ++s->teams[t].level[area];
  }

  s->last.any = true;
  s->last.season = p.season;
  s->last.race = p.race;
  s->last.course = p.course;
  s->last.place = result.place;
  s->last.stand_in = result.stand_in;
  s->pending = Pending{};
  r.table_place = TablePlace(*s, 0);
  r.lines.push_back("Table: " + Ordinal(r.table_place) + " with " + std::to_string(s->teams[0].points) + " points.");

  if (p.race + 1 >= kRaces)
    EndSeason(s, &r);
  else
    s->race = p.race + 1;
  r.new_league = s->league;
  return r;
}
}  // namespace manager
