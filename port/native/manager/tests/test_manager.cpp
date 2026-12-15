// test_manager: the team manager's rules, checked with no game (tests/run.sh builds and runs it). Each race's mode
// file is compiled by the game's own mode compiler (port/native/fzmode); replays are built with the protocol's own
// writers (external/protocol's generated replay_file.g.h) and read back through the manager's reader.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>
#include <cstdio>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "fzmode.h"
#include "manager/manager.h"
#include "names.h"
#include "replay_compact.g.h"
#include "replay_file.g.h"

using namespace manager;

namespace
{
int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                                                       \
  do                                                                                                                   \
  {                                                                                                                    \
    ++g_checks;                                                                                                        \
    if (!(c))                                                                                                          \
    {                                                                                                                  \
      ++g_failed;                                                                                                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                                         \
    }                                                                                                                  \
  } while (0)

Save Fresh(uint64_t seed = 11)
{
  Save s;
  std::string why;
  if (!NewGame(seed, "Test Team", "TEST", MachineByName("Blue Falcon"), CourseByName("Mute City: Twist Road"), &s, &why))
    std::printf("FAIL: NewGame: %s\n", why.c_str());
  return s;
}

bool Compiles(const std::string& text, std::string* hash, long long* budget, std::string* error)
{
  fzmode_result* r = fzmode_compile(text.data(), text.size(), nullptr, nullptr);
  const bool ok = fzmode_ok(r) != 0;
  if (ok)
  {
    *hash = fzmode_hash(r);
    *budget = fzmode_budget(r);
    if (fzmode_warning_count(r) != 0)
      *error = std::string("warning: ") + fzmode_warning(r, 0, nullptr, nullptr);
  }
  else
  {
    int line = 0;
    *error = fzmode_error_count(r) ? fzmode_error(r, 0, &line, nullptr) : "?";
  }
  fzmode_free(r);
  return ok;
}

bool Permutation(const std::array<int, kSeats>& place)
{
  std::array<bool, kSeats + 1> seen{};
  for (int p : place)
  {
    if (p < 1 || p > kSeats || seen[p])
      return false;
    seen[p] = true;
  }
  return true;
}

// a result with the player's machines at two places and the rivals after them in seat order
Result Places(int a, int b)
{
  Result r;
  r.place[0] = a;
  r.place[1] = b;
  int next = 1;
  for (int seat = kCars; seat < kSeats; ++seat)
  {
    while (next == a || next == b)
      ++next;
    r.place[seat] = next++;
  }
  return r;
}

// A replay file as the game writes one: the header, the frames' part, the lineup, some steps, the results.
std::vector<uint8_t> Replay(const std::string& match, const std::string& hash, int course, uint32_t mask, uint32_t recorder,
                            const std::vector<int>& rank_by_seat, bool practice, bool compact, bool with_results = true)
{
  namespace rp = fzgx::replay;
  std::string seats;
  for (size_t i = 0; i < rank_by_seat.size(); ++i)
    seats += std::string(i ? "," : "") + "{\"seat\":" + std::to_string(i) + ",\"machine\":6}";
  std::string header = "{\"match\":{\"matchId\":\"" + match + "\",\"setup\":{\"course\":" + std::to_string(course) +
                       ",\"laps\":3,\"mode\":{\"api\":3,\"hash\":\"" + hash + "\"},\"seats\":[" + seats + "]}}," +
                       (practice ? "\"practice\":true," : "") + "\"recorded\":\"2026-12-15T08:00:00+00:00\",\"seat\":" +
                       std::to_string(recorder) + "}";
  std::vector<uint8_t> file = rp::EncodeStart(header, mask, recorder);
  const std::vector<uint8_t> lineup = rp::EncodeLineup(rp::Lineup{});
  file.insert(file.end(), lineup.begin(), lineup.end());
  const std::vector<uint8_t> row(static_cast<size_t>(std::popcount(mask)) * rp::RECORD_SIZE, 0);
  for (uint32_t step = 0; step < 120; ++step)
    rp::EncodeStep(file, row.data(), row.size(), 0x1000 + step);
  if (with_results)
  {
    std::vector<rp::Result> results;
    for (size_t seat = 0; seat < rank_by_seat.size(); ++seat)
      results.push_back({static_cast<uint32_t>(seat), static_cast<uint32_t>(rank_by_seat[seat]), true, false, 3,
                         100000u + 1000u * static_cast<uint32_t>(rank_by_seat[seat]), 30000});
    const std::vector<uint8_t> tail = rp::EncodeResults(rp::ResultsJson(results));
    file.insert(file.end(), tail.begin(), tail.end());
  }
  if (!compact)
    return file;
  std::vector<uint8_t> small;
  std::string why;
  if (!rp::Compact(file.data(), file.size(), &small, &why))
    std::printf("FAIL: Compact: %s\n", why.c_str());
  return small;
}

// ---- the numbers ---------------------------------------------------------------------------------------------------
void TestBalance()
{
  using namespace balance;
  // a win: 1 ticket in a duel, 3 among 8, 6 among 16, 12 among 30
  CHECK(OnlinePayout(2, 1) == 1 && OnlinePayout(2, 2) == 0);
  CHECK(OnlinePayout(8, 1) == 3 && OnlinePayout(16, 1) == 6 && OnlinePayout(30, 1) == 12 && OnlinePayout(30, 30) == 0);
  CHECK(OnlinePayout(1, 1) == 0 && OnlinePayout(5, 0) == 0 && OnlinePayout(5, 6) == 0);
  for (int n = 2; n <= kSeats; ++n)
    for (int p = 1; p <= n; ++p)
    {
      CHECK(OnlinePayout(n, p) >= 0 && OnlinePayout(n, p) <= kOnlineWinOfThirty);
      if (p > 1)
        CHECK(OnlinePayout(n, p) <= OnlinePayout(n, p - 1));          // a better place never pays less
      if (n > 2 && p < n)
        CHECK(OnlinePayout(n, p) >= OnlinePayout(n - 1, p));          // nor a larger field
    }
  for (int l = 0; l < kLeagues; ++l)
  {
    CHECK(Prize(l, 1) == kPrizeForWin[l] && Prize(l, kSeats) == 0);
    for (int p = 2; p <= kSeats; ++p)
      CHECK(Prize(l, p) <= Prize(l, p - 1));
  }
  CHECK(TipPlaces(kTipWin, 2) == 1 && TipPlaces(kTipPodium, 3) == 0 && TipPlaces(kTipPodium, 4) == 3);
  CHECK(TipPlaces(kTipTopHalf, 2) == 1 && TipPlaces(kTipTopHalf, 9) == 4 && TipPlaces(kTipWin, 1) == 0);
  CHECK(TipReturn(kTipWin, 16, 5) == 80 && TipReturn(kTipPodium, 16, 3) == 16 && TipReturn(kTipTopHalf, 16, 4) == 8);
  CHECK(TipReturn(kTipPodium, 3, 7) == 7);   // a tip that cannot be made: the stake back
  CHECK(Attendance(0, kTeams) == 40 && Attendance(3, 1) == 97 && Attendance(0, 1) > Attendance(0, 8));
}

void TestNewGame()
{
  Save s;
  std::string why;
  CHECK(!NewGame(1, "", "TEST", 6, 0, &s, &why) && !why.empty());
  CHECK(!NewGame(1, "Bad \"name\"", "TEST", 6, 0, &s, &why));
  CHECK(!NewGame(1, "Test Team", "lower", 6, 0, &s, &why));
  CHECK(!NewGame(1, "Test Team", "TOOLONGTAG11", 6, 0, &s, &why));
  CHECK(!NewGame(1, "Test Team", "TEST", -1, 0, &s, &why));
  CHECK(!NewGame(1, "Test Team", "TEST", 6, CourseCount(), &s, &why));
  CHECK(MachineCount() == 41 && CourseCount() == 26 && MachineByName("Blue Falcon") == 6 && CourseByName("nowhere") == -1);
  for (uint64_t seed = 1; seed <= 50; ++seed)
  {
    s = Fresh(seed);
    CHECK(s.teams.size() == static_cast<size_t>(kTeams) && s.tickets == balance::kTicketsAtStart && s.ledger.size() == 1);
    std::set<int> homes;
    std::set<std::string> names;
    for (const Team& t : s.teams)
    {
      homes.insert(t.home);
      names.insert(t.name);
      CHECK(ValidName(t.name) && ValidTag(t.tag));
      for (int level : t.level)
        CHECK(level >= 0 && level <= balance::kLevelCap[0]);
    }
    CHECK(homes.size() == static_cast<size_t>(kTeams) && names.size() == static_cast<size_t>(kTeams));
    std::set<int> hosts, courses;
    int mine = 0;
    for (const RaceDay& d : s.calendar)
    {
      hosts.insert(d.host);
      courses.insert(d.course);
      mine += d.host == 0;
      CHECK(d.course == s.teams[d.host].home);
    }
    CHECK(hosts.size() == static_cast<size_t>(kRaces) && courses.size() == static_cast<size_t>(kRaces) && mine == 1);
  }
  CHECK(Write(Fresh(5)) == Write(Fresh(5)) && Write(Fresh(5)) != Write(Fresh(6)));   // the seed alone decides
}

void TestSave()
{
  Save s = Fresh();
  Develop(&s, kDrive);
  BuildStand(&s, kStanding, 1);
  PlaceTip(&s, kTipPodium, 2);
  const RacePlan plan = Plan(s, DrawForm(s));
  Apply(&s, plan, StandIn(s, plan));
  s.pending = {true, std::string(64, 'a'), "Team Manager.fzmode", DrawForm(s)};
  s.booked = {"m1@2026-12-15T08:00:00+00:00", "m2@x"};
  const std::string text = Write(s);
  Save back;
  std::string why;
  CHECK(Read(text, &back, &why));
  CHECK(Write(back) == text);
  CHECK(back.tickets == s.tickets && back.teams[3].name == s.teams[3].name && back.pending.hash == s.pending.hash &&
        back.tip.open && back.last.any && back.booked.size() == 2 && back.seed == s.seed);
  // not a save: each is refused with a reason, and `back` is left as it was
  const Save before = back;
  for (const std::string& bad :
       {std::string(""), std::string("[]"), std::string("{\"format\":2}"), text.substr(0, text.size() / 2),
        std::string(text).replace(text.find("\"tickets\""), 9, "\"tockets\""),
        std::string(text).replace(text.find("\"league\": "), 11, "\"league\": 9")})
  {
    why.clear();
    CHECK(!Read(bad, &back, &why) && !why.empty());
    CHECK(Write(back) == Write(before));
  }
}

void TestLedger()
{
  Save s = Fresh();
  CHECK(!Book(&s, -s.tickets - 1, "too much") && s.ledger.size() == 1);
  CHECK(Book(&s, -s.tickets, "all of it") && s.tickets == 0);
  CHECK(Book(&s, balance::kTicketsMost + 500, "a fortune") && s.tickets == balance::kTicketsMost);
  for (int i = 0; i < 500; ++i)
    Book(&s, -1, "one");
  CHECK(s.ledger.size() == static_cast<size_t>(balance::kLedgerKept));
  CHECK(s.ledger.back().balance == s.tickets && s.tickets == balance::kTicketsMost - 500);
  for (size_t i = 1; i < s.ledger.size(); ++i)
    CHECK(s.ledger[i].balance == s.ledger[i - 1].balance + s.ledger[i].amount);
}

void TestTeam()
{
  Save s = Fresh();
  const int before = s.tickets;
  CHECK(DevelopCost(s, kDrive) == balance::LevelCost(0) && LevelCap(s) == 5);
  CHECK(Develop(&s, kDrive).ok && s.teams[0].level[kDrive] == 1 && s.tickets == before - balance::LevelCost(0));
  CHECK(!Develop(&s, 7).ok && !Develop(&s, -1).ok);
  s.tickets = 0;
  CHECK(!Develop(&s, kBody).ok && s.teams[0].level[kBody] == 0);
  s.tickets = 1000;
  for (int i = 0; i < 20; ++i)
    Develop(&s, kBooster);
  CHECK(s.teams[0].level[kBooster] == 5 && DevelopCost(s, kBooster) == -1);   // the Novice league's cap
  // the wind tunnel is the Expert league's, and raises the cap
  CHECK(!Upgrade(&s, kWindTunnel).ok && UpgradeCost(s, kWindTunnel) == -1);
  s.league = 2;
  CHECK(Upgrade(&s, kWindTunnel).ok && LevelCap(s) == 16);
  s.league = 0;
  // repairs
  CHECK(RepairCost(s, 0) == 0 && !Repair(&s, 0).ok);
  s.teams[0].condition = {59, 100};
  CHECK(RepairCost(s, 0) == 3 && Repair(&s, 0).ok && s.teams[0].condition[0] == 100 && !Repair(&s, 2).ok);
  // stands: a kind's league, the most blocks
  CHECK(!BuildStand(&s, kLounge, 1).ok && !BuildStand(&s, kRoofed, 1).ok && !BuildStand(&s, kStanding, 0).ok);
  CHECK(BuildStand(&s, kStanding, 10).ok && !BuildStand(&s, kStanding, 1).ok && manager::Places(s) == 10000);
  CHECK(Upgrade(&s, kPits).ok && Upgrade(&s, kPits).ok && Upgrade(&s, kPits).ok && !Upgrade(&s, kPits).ok);
  // nothing is bought while a race is written and waits
  s.pending.open = true;
  CHECK(!Develop(&s, kChassis).ok && !Repair(&s, 0).ok);
}

void TestPlan()
{
  Save s = Fresh();
  std::array<int, kSeats> flat{};
  RacePlan p = Plan(s, flat);
  for (int seat = 0; seat < kSeats; ++seat)
  {
    CHECK(p.seat[seat].team == seat / 2 && p.seat[seat].car == seat % 2 && p.seat[seat].machine == s.teams[seat / 2].machine);
    CHECK(p.seat[seat].speed >= 1.0 && p.seat[seat].body <= 1.0 && p.seat[seat].energy >= 100);
  }
  CHECK(p.seat[0].speed == 1.0 && p.seat[0].accel == 1.0 && p.seat[0].grip == 1.0 && p.seat[0].energy == 100);
  // a level counts: every factor of its area moves, the others stay
  s.teams[0].level = {4, 0, 0, 0};
  RacePlan q = Plan(s, flat);
  CHECK(q.seat[0].speed > 1.0 && q.seat[0].accel > q.seat[0].speed && q.seat[0].grip == 1.0 && q.seat[0].boost_strength == 1.0);
  CHECK(q.seat[0].strength == 4000 && q.seat[1].strength == 4000);
  s.teams[0].level = {4, 3, 2, 5};
  q = Plan(s, flat);
  CHECK(q.seat[0].boost_strength > 1.0 && q.seat[0].boost_length > 1.0 && q.seat[0].turn > 1.0 && q.seat[0].body < 1.0 &&
        q.seat[0].energy == 110);
  // wear thins the levels, down to half of them
  const double fresh = q.seat[0].speed;
  s.teams[0].condition = {40, 100};
  q = Plan(s, flat);
  CHECK(q.seat[0].speed < fresh && q.seat[1].speed == fresh && q.seat[0].strength < q.seat[1].strength);
  s.teams[0].condition = {100, 100};
  // a level above the league's cap does not count (a relegated team keeps its levels)
  s.teams[0].level = {9, 9, 9, 9};
  q = Plan(s, flat);
  s.teams[0].level = {5, 5, 5, 5};
  CHECK(Plan(s, flat).seat[0].speed == q.seat[0].speed && Plan(s, flat).seat[0].strength == q.seat[0].strength);
  // the day's form: within its bound, the same for the same race, another the next race
  const std::array<int, kSeats> form = DrawForm(s);
  for (int f : form)
    CHECK(f >= -40 && f <= 40);
  CHECK(form == DrawForm(s));
  Save next = s;
  next.race = 1;
  CHECK(form != DrawForm(next));
  // the home pits only at the home race
  s.buildings[kPits] = 2;
  for (int race = 0; race < kRaces; ++race)
  {
    s.race = race;
    CHECK(Plan(s, flat).pit_energy == (s.calendar[race].host == 0 ? 16 : 0));
  }
}

void TestMode()
{
  // every course, every league, with and without the home pits: the game's compiler takes the file with no warning,
  // well inside a step's operations
  Save s = Fresh();
  s.teams[0].level = {3, 2, 4, 1};
  s.teams[0].condition = {83, 71};
  s.buildings[kPits] = 3;
  std::set<std::string> hashes;
  long long most = 0;
  for (int course = 0; course < CourseCount(); ++course)
  {
    s.league = course % kLeagues;
    s.calendar[0] = {course, course % 2};
    const RacePlan plan = Plan(s, DrawForm(s));
    const std::string text = ModeText(s, plan);
    std::string hash, error;
    long long budget = 0;
    const bool ok = Compiles(text, &hash, &budget, &error);
    CHECK(ok && error.empty());
    if (!ok || !error.empty())
      std::printf("  %s: %s\n", CourseName(course), error.c_str());
    CHECK(budget > 0 && budget < 65536 && text.size() < 65536);
    CHECK(text.find(std::string("course \"") + CourseName(course) + "\";") != std::string::npos);
    CHECK(text.find("cpu_level " + std::to_string(s.league) + ";") != std::string::npos);
    CHECK((text.find("Home pit crew") != std::string::npos) == (course % 2 == 0));
    CHECK(text == ModeText(s, plan));
    hashes.insert(hash);
    most = std::max(most, budget);
  }
  CHECK(hashes.size() == static_cast<size_t>(CourseCount()));   // another race is another file
  std::printf("mode files: %d compiled, the most operations a step %lld of 65536\n", CourseCount(), most);
}

void TestStandIn()
{
  Save s = Fresh();
  const RacePlan plan = Plan(s, DrawForm(s));
  const Result r = StandIn(s, plan);
  CHECK(r.stand_in && Permutation(r.place) && r.place == StandIn(s, plan).place);
  Result round;
  std::string why;
  CHECK(StandInRound(s, plan, 4, 17, &round, &why) && round.place[0] == 4 && round.place[1] == 17 && Permutation(round.place));
  CHECK(!StandInRound(s, plan, 4, 4, &round, &why) && !StandInRound(s, plan, 0, 5, &round, &why) &&
        !StandInRound(s, plan, 5, 31, &round, &why));
  // the stronger team places better: over many seasons' draws, a developed team against the same team undeveloped
  long long weak = 0, strong = 0;
  for (uint64_t seed = 1; seed <= 300; ++seed)
  {
    Save a = Fresh(seed);
    Save b = a;
    b.teams[0].level = {5, 5, 5, 5};
    const RacePlan pa = Plan(a, DrawForm(a)), pb = Plan(b, DrawForm(b));
    const Result ra = StandIn(a, pa), rb = StandIn(b, pb);
    weak += ra.place[0] + ra.place[1];
    strong += rb.place[0] + rb.place[1];
  }
  CHECK(strong < weak);
  std::printf("stand-in: a level 0 team's machines place %.1f on average, a level 5 team's %.1f\n", weak / 600.0, strong / 600.0);
  CHECK(weak / 600.0 > 20 && strong / 600.0 < 8);
}

void TestApply()
{
  // a race's money is what its report says, and every team's points are the places' points
  Save s = Fresh();
  s.stands = {2, 1, 0, 0};
  for (int race = 0; race < kRaces - 1; ++race)
  {
    const int before = s.tickets;
    const RacePlan plan = Plan(s, DrawForm(s));
    const Result r = StandIn(s, plan);
    const Report rep = Apply(&s, plan, r);
    CHECK(s.tickets == before + rep.prize[0] + rep.prize[1] + rep.sponsor - rep.fee + rep.gate - rep.upkeep);
    CHECK(rep.home == (plan.host == 0) && (rep.home || (rep.gate == 0 && rep.upkeep == 0)));
    CHECK(!rep.season_over && s.race == race + 1 && !s.pending.open && s.last.any && s.last.place == r.place);
    CHECK(s.teams[0].condition[0] < 100 && s.teams[0].condition[0] >= balance::kConditionFloor);
    int points = 0;
    for (const Team& t : s.teams)
      points += t.points;
    CHECK(points == (race + 1) * std::accumulate(balance::kPoints.begin(), balance::kPoints.end(), 0));
  }
  // a home race with stands pays: 40% and more of the places
  {
    Save h = Fresh();
    h.stands = {10, 10, 0, 0};
    while (h.calendar[h.race].host != 0)
    {
      const RacePlan plan = Plan(h, DrawForm(h));
      Apply(&h, plan, StandIn(h, plan));
    }
    const RacePlan plan = Plan(h, DrawForm(h));
    const Report rep = Apply(&h, plan, Places(1, 2));
    CHECK(rep.home && rep.attendance >= 40 && rep.attendance <= 100 && rep.gate == (100 * rep.attendance + 50) / 100 &&
          rep.upkeep == 20);
  }
  // first and second in every race: champions, promoted, a new season with other rivals
  {
    Save p = Fresh();
    const std::string rival = p.teams[5].name;
    Report rep;
    for (int race = 0; race < kRaces; ++race)
      rep = Apply(&p, Plan(p, DrawForm(p)), Places(1, 2));
    CHECK(rep.season_over && rep.final_place == 1 && rep.moved == 1 && rep.bonus == balance::kChampionBonus[0]);
    CHECK(p.league == 1 && p.season == 2 && p.race == 0 && p.promotions == 1 && p.seasons_won == 1);
    CHECK(p.teams[0].points == 0 && p.teams[5].name != rival && p.teams[5].level[0] >= 5);
    // and last in every race of the Standard league: down again, the levels kept
    p.teams[0].level = {7, 7, 7, 7};
    for (int race = 0; race < kRaces; ++race)
      rep = Apply(&p, Plan(p, DrawForm(p)), Places(29, 30));
    CHECK(rep.season_over && rep.final_place == kTeams && rep.moved == -1 && p.league == 0 && p.relegations == 1);
    CHECK(p.teams[0].level[0] == 7 && DevelopCost(p, kDrive) == -1);
  }
  // nobody goes down from Novice, nobody up from Master; a season in the same league replaces six rivals
  {
    Save n = Fresh();
    Report rep;
    for (int race = 0; race < kRaces; ++race)
      rep = Apply(&n, Plan(n, DrawForm(n)), Places(29, 30));
    CHECK(rep.season_over && rep.moved == 0 && n.league == 0 && n.season == 2);
    Save m = Fresh();
    m.league = 3;
    std::vector<std::string> names;
    for (const Team& t : m.teams)
      names.push_back(t.name);
    for (int race = 0; race < kRaces; ++race)
      rep = Apply(&m, Plan(m, DrawForm(m)), Places(1, 2));
    CHECK(rep.season_over && rep.moved == 0 && m.league == 3 && rep.bonus == balance::kChampionBonus[3]);
    int changed = 0;
    std::set<std::string> now;
    for (int t = 0; t < kTeams; ++t)
    {
      changed += m.teams[t].name != names[t];
      now.insert(m.teams[t].name);
    }
    CHECK(changed == balance::kMoves && now.size() == static_cast<size_t>(kTeams));   // Master: the last three alone
  }
  // an empty account is never a reason for no race: the fee is let go
  {
    Save e = Fresh();
    e.tickets = 0;
    const Report rep = Apply(&e, Plan(e, DrawForm(e)), Places(29, 30));
    CHECK(e.tickets >= 0 && rep.fee <= balance::kEntryFee[0]);
  }
}

void TestReplay()
{
  Save s = Fresh();
  const RacePlan plan = Plan(s, DrawForm(s));
  std::string hash, error;
  long long budget = 0;
  CHECK(Compiles(ModeText(s, plan), &hash, &budget, &error));
  std::vector<int> rank(kSeats);
  for (int seat = 0; seat < kSeats; ++seat)
    rank[seat] = (seat + 7) % kSeats;               // seat 0 placed 8th, seat 1 9th, ...
  const int course = CourseNumber(s.calendar[0].course);
  for (bool compact : {false, true})
  {
    const std::vector<uint8_t> file = Replay("practice-1", hash, course, 0x1, 0, rank, true, compact);
    ReplayFacts f;
    std::string why;
    CHECK(ReadReplayBytes(file, &f, &why));
    CHECK(f.practice && f.match == "practice-1" && f.mode_hash == hash && f.course == course && f.recorder == 0 &&
          f.seats == kSeats && f.results && f.human[0] && !f.human[1] && f.rank[0] == 7 && f.finished[5]);
    // the pending race's result from it
    Result r;
    s.pending = {};
    CHECK(!ResultOf(s, f, &r, &why));                                   // no race waits
    s.pending = {true, hash, "Team Manager.fzmode", DrawForm(s)};
    CHECK(ResultOf(s, f, &r, &why) && r.place[0] == 8 && r.place[1] == 9 && Permutation(r.place) && !r.stand_in);
    s.pending.hash = std::string(64, '0');
    CHECK(!ResultOf(s, f, &r, &why) && why.find("another race") != std::string::npos);
    s.pending.hash = hash;
    ReplayFacts other;
    CHECK(ReadReplayBytes(Replay("practice-1", hash, course + 1, 0x1, 0, rank, true, compact), &other, &why));
    CHECK(!ResultOf(s, other, &r, &why) && why.find("course") != std::string::npos);
    CHECK(ReadReplayBytes(Replay("practice-1", hash, course, 0x1, 0, rank, true, compact, false), &other, &why));
    CHECK(!other.results && !ResultOf(s, other, &r, &why) && why.find("no results") != std::string::npos);
    std::vector<int> few(rank.begin(), rank.begin() + 4);
    few = {0, 1, 2, 3};
    CHECK(ReadReplayBytes(Replay("practice-1", hash, course, 0x1, 0, few, true, compact), &other, &why));
    CHECK(!ResultOf(s, other, &r, &why) && why.find("29 CPU racers") != std::string::npos);
    // a file cut short, and bytes that are no replay
    std::vector<uint8_t> cut(file.begin(), file.begin() + 20);
    CHECK(!ReadReplayBytes(cut, &other, &why) && !ReadReplayBytes({1, 2, 3}, &other, &why) && !ReadReplayBytes({}, &other, &why));
  }
  // the whole way: the race written, its replay taken, the result booked
  s.pending = {true, hash, "Team Manager.fzmode", DrawForm(s)};
  ReplayFacts f;
  Result r;
  std::string why;
  CHECK(ReadReplayBytes(Replay("practice-2", hash, course, 0x1, 0, rank, true, true), &f, &why) && ResultOf(s, f, &r, &why));
  const Report rep = Apply(&s, Plan(s, s.pending.form), r);
  CHECK(rep.place[0] == 8 && rep.place[1] == 9 && !s.pending.open && s.race == 1 && !s.last.stand_in);
}

void TestOnline()
{
  Save s = Fresh();
  const int start = s.tickets;
  std::string why;
  ReplayFacts f;
  // five players in seats 0 to 4 and 25 CPUs; the recorder (seat 2) third among the players, CPUs ahead of all of them
  std::vector<int> rank(kSeats);
  for (int seat = 0; seat < kSeats; ++seat)
    rank[seat] = seat < 5 ? 10 + (seat + 3) % 5 : (seat - 5 < 10 ? seat - 5 : seat);   // players at ranks 10 to 14
  CHECK(ReadReplayBytes(Replay("m100", "", 7, 0x1F, 2, rank, false, true), &f, &why));
  OnlineReport r = BookOnline(&s, f);
  CHECK(r.counted && r.humans == 5 && r.place == 1 && r.tickets == balance::OnlinePayout(5, 1));   // rank 10: the best player
  CHECK(s.tickets == start + r.tickets && s.booked.size() == 1);
  r = BookOnline(&s, f);
  CHECK(!r.counted && s.tickets == start + balance::OnlinePayout(5, 1) && s.booked.size() == 1);   // once a race
  // not counted: a practice, a race alone, a race left before its end
  CHECK(ReadReplayBytes(Replay("practice-9", "", 7, 0x1, 0, rank, true, false), &f, &why) && !BookOnline(&s, f).counted);
  CHECK(ReadReplayBytes(Replay("m101", "", 7, 0x1, 0, rank, false, false), &f, &why) && !BookOnline(&s, f).counted);
  CHECK(ReadReplayBytes(Replay("m102", "", 7, 0x1F, 2, rank, false, false, false), &f, &why) && !BookOnline(&s, f).counted);
  CHECK(s.booked.size() == 1);

  // tips: the stake leaves at once; one at a time; settled on the next online race
  const int before = s.tickets;
  CHECK(!PlaceTip(&s, 5, 3).ok && !PlaceTip(&s, kTipWin, 0).ok && !PlaceTip(&s, kTipWin, 11).ok);
  CHECK(PlaceTip(&s, kTipWin, 4).ok && s.tickets == before - 4 && s.tip.open && !PlaceTip(&s, kTipPodium, 1).ok);
  CHECK(CancelTip(&s).ok && s.tickets == before && !s.tip.open && !CancelTip(&s).ok);
  // won: eight players, the recorder first
  std::vector<int> eight(8);
  std::iota(eight.begin(), eight.end(), 0);
  PlaceTip(&s, kTipPodium, 3);
  int held = s.tickets;
  CHECK(ReadReplayBytes(Replay("m103", "", 7, 0xFF, 0, eight, false, true), &f, &why));
  r = BookOnline(&s, f);
  CHECK(r.counted && r.place == 1 && r.tip_settled && r.tip_won && r.tip_return == 3 * 8 / 3 && !s.tip.open);
  CHECK(s.tickets == held + balance::OnlinePayout(8, 1) + 8);
  // lost: the recorder last of eight
  PlaceTip(&s, kTipTopHalf, 5);
  held = s.tickets;
  CHECK(ReadReplayBytes(Replay("m104", "", 7, 0xFF, 7, eight, false, false), &f, &why));
  r = BookOnline(&s, f);
  CHECK(r.counted && r.place == 8 && r.tickets == 0 && r.tip_settled && !r.tip_won && s.tickets == held && !s.tip.open);
  // a field too small for the tip: the stake back
  PlaceTip(&s, kTipPodium, 6);
  held = s.tickets;
  CHECK(ReadReplayBytes(Replay("m105", "", 7, 0x3, 1, {0, 1}, false, false), &f, &why));
  r = BookOnline(&s, f);
  CHECK(r.counted && r.place == 2 && r.tip_settled && !r.tip_won && r.tip_return == 6 && s.tickets == held + 6);
  // a tip the account cannot cover
  s.tickets = 2;
  CHECK(!PlaceTip(&s, kTipWin, 3).ok && s.tickets == 2 && !s.tip.open);
}

void TestTrial()
{
  int promoted = 0;
  const int seeds = 100;
  for (uint64_t seed = 1; seed <= static_cast<uint64_t>(seeds); ++seed)
  {
    const Trial t = PlayTrial(seed, 8);
    CHECK(t.seasons == 8 && t.final_places.size() == 8 && t.tickets_least >= 0 && t.tickets_at_end <= balance::kTicketsMost);
    for (int place : t.final_places)
      CHECK(place >= 1 && place <= kTeams);
    promoted += t.first_promotion > 0;
  }
  // balance.h's numbers against the stand-in: a team that keeps developing leaves the Novice league
  CHECK(promoted >= seeds * 8 / 10);
  std::printf("trial: %d of %d teams promoted within 8 seasons\n", promoted, seeds);
}
}  // namespace

int main()
{
  TestBalance();
  TestNewGame();
  TestSave();
  TestLedger();
  TestTeam();
  TestPlan();
  TestMode();
  TestStandIn();
  TestApply();
  TestReplay();
  TestOnline();
  TestTrial();
  std::printf("manager tests: %d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
