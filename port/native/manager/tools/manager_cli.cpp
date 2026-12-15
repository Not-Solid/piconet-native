// piconet-manager: the team manager at a command line (README.md). It keeps the save, writes each race as a mode file
// into Piconet's Modes folder (the game's Practice page lists it), takes the race's result from the replay the game
// recorded, and books the player's online races from their replays. With no game at hand, `simulate` races the
// stand-in instead.
//
//   piconet-manager [--dir DIR] COMMAND ...      DIR: Piconet's user files (the folder that holds Modes and Replays)
//   piconet-manager help
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "fzmode.h"
#include "manager/manager.h"

namespace fs = std::filesystem;
using namespace manager;

namespace
{
const char* kModeFile = "Team Manager.fzmode";

std::string Tickets(int n) { return std::to_string(n) + (n == 1 ? " ticket" : " tickets"); }

// Piconet's user files: --dir, PICONET_MANAGER_DIR, or where an installed copy keeps them (app/app_paths.h:
// Documents\Piconet; on Linux XDG_DOCUMENTS_DIR or ~/Documents).
fs::path DefaultDir()
{
  if (const char* d = std::getenv("PICONET_MANAGER_DIR"); d && *d)
    return d;
  if (const char* d = std::getenv("PICONET_DOCUMENTS"); d && *d)
    return fs::path(d) / "Piconet";
#ifdef _WIN32
  if (const char* d = std::getenv("USERPROFILE"); d && *d)
    return fs::path(d) / "Documents" / "Piconet";
#else
  if (const char* d = std::getenv("XDG_DOCUMENTS_DIR"); d && *d)
    return fs::path(d) / "Piconet";
  if (const char* d = std::getenv("HOME"); d && *d)
    return fs::path(d) / "Documents" / "Piconet";
#endif
  return "Piconet";
}

struct Session
{
  fs::path dir;
  Save save;
  bool loaded = false;
  fs::path SavePath() const { return dir / "Manager" / "save.json"; }
  fs::path Modes() const { return dir / "Modes"; }
  fs::path Replays() const
  {
    std::error_code ec;
    return fs::is_directory(dir / "Replays", ec) || !fs::is_directory(dir / "replays", ec) ? dir / "Replays"
                                                                                             : dir / "replays";
  }
  bool Need()
  {
    if (loaded)
      return true;
    std::string why;
    if (!Load(SavePath().string(), &save, &why))
    {
      std::printf("%s\nStart a team first: piconet-manager new --name \"NAME\" --tag TAG\n", why.c_str());
      return false;
    }
    loaded = true;
    return true;
  }
  bool Keep()
  {
    std::string why;
    if (Store(SavePath().string(), save, &why))
      return true;
    std::printf("NOT SAVED: %s\n", why.c_str());
    return false;
  }
};

// every replay of the folder, the newest name last (the game names a replay by its time)
std::vector<fs::path> ReplayFiles(const fs::path& folder)
{
  std::vector<fs::path> files;
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file(ec) && it->path().extension() == ".fzrp")
      files.push_back(it->path());
  std::sort(files.begin(), files.end());
  return files;
}

// the mode's text compiled by the game's own compiler: its hash, or the compiler's first error
bool Compile(const std::string& text, std::string* hash, long long* budget, std::string* error)
{
  fzmode_result* r = fzmode_compile(text.data(), text.size(), nullptr, nullptr);
  const bool ok = fzmode_ok(r) != 0;
  if (ok)
  {
    *hash = fzmode_hash(r);
    if (budget)
      *budget = fzmode_budget(r);
  }
  else
  {
    int line = 0;
    const char* e = fzmode_error_count(r) > 0 ? fzmode_error(r, 0, &line, nullptr) : "it does not compile";
    *error = e ? e : "it does not compile";
  }
  fzmode_free(r);
  return ok;
}

void PrintTable(const Save& s)
{
  std::printf("%s league, season %d, after %d of %d races\n", LeagueName(s.league), s.season, s.race, kRaces);
  const std::vector<int> order = Table(s);
  for (size_t i = 0; i < order.size(); ++i)
  {
    const Team& t = s.teams[order[i]];
    const char* mark = i < static_cast<size_t>(balance::kMoves) && s.league < kLeagues - 1 ? "^"
                       : i >= order.size() - balance::kMoves && s.league > 0 ? "v" : " ";
    std::printf("%s %2zu  %-24s %-16s %3d pts%s\n", mark, i + 1, t.name.c_str(), MachineName(t.machine), t.points,
                order[i] == 0 ? "   <- you" : "");
  }
}

void PrintStatus(const Save& s)
{
  const Team& t = s.teams[0];
  std::printf("%s [%s]   %s   home: %s\n", t.name.c_str(), t.tag.c_str(), MachineName(t.machine), CourseName(t.home));
  std::printf("%s league, season %d, race %d of %d   table: %d of %d with %d points   %s\n", LeagueName(s.league),
              s.season, s.race + 1, kRaces, TablePlace(s, 0), kTeams, t.points, Tickets(s.tickets).c_str());
  std::printf("\nDevelopment (the league's cap: level %d)\n", LevelCap(s));
  for (int a = 0; a < kAreas; ++a)
  {
    const int cost = DevelopCost(s, a);
    std::printf("  %-8s level %2d   %s\n", AreaName(a), t.level[a],
                cost < 0 ? "at the cap" : ("next: " + Tickets(cost)).c_str());
  }
  std::printf("Machines\n");
  for (int c = 0; c < kCars; ++c)
  {
    const int cost = RepairCost(s, c);
    std::printf("  machine %d  condition %3d%%   %s\n", c + 1, t.condition[c],
                cost == 0 ? "as new" : ("repair: " + Tickets(cost)).c_str());
  }
  std::printf("Home track: %d places", Places(s));
  for (int k = 0; k < kStands; ++k)
    if (s.stands[k] > 0)
      std::printf(", %d x %s", s.stands[k], StandName(k));
  std::printf("\n  buildings:");
  for (int b = 0; b < kBuildings; ++b)
    std::printf(" %s %d/%d%s", BuildingName(b), s.buildings[b], balance::kBuildingLevels[b], b + 1 < kBuildings ? "," : "");
  const RaceDay& day = s.calendar[s.race];
  std::printf("\n\nNext race: %s%s, entry fee %s\n", CourseName(day.course), day.host == 0 ? " (your home track)" : "",
              Tickets(balance::kEntryFee[s.league]).c_str());
  if (s.pending.open)
    std::printf("  The race is written (Modes/%s) and waits for its result: piconet-manager result\n", s.pending.file.c_str());
  if (s.tip.open)
    std::printf("Open tip on your next online race: %s, stake %s\n", TipName(s.tip.tip), Tickets(s.tip.stake).c_str());
  if (s.last.any)
    std::printf("Last race (season %d, race %d, %s): machine 1 placed %d, machine 2 placed %d%s\n", s.last.season,
                s.last.race + 1, CourseName(s.last.course), s.last.place[0], s.last.place[1],
                s.last.stand_in ? " [stand-in]" : "");
}

void PrintBalance()
{
  using namespace balance;
  std::printf("Season: %d teams of %d machines, %d races of %d laps, the top and bottom %d move\n", kTeams, kCars, kRaces,
              kLaps, kMoves);
  std::printf("%-10s %5s %5s %8s %9s %9s %10s\n", "League", "cap", "fee", "sponsors", "win prize", "champion", "promotion");
  for (int l = 0; l < kLeagues; ++l)
    std::printf("%-10s %5d %5d %8d %9d %9d %10d\n", LeagueName(l), kLevelCap[l], kEntryFee[l], kSponsor[l],
                kPrizeForWin[l], kChampionBonus[l], kPromotionBonus[l]);
  std::printf("Prize by place (Novice): ");
  for (int p : {1, 2, 3, 5, 10, 15, 20, 30})
    std::printf("%d:%d ", p, Prize(0, p));
  std::printf("\nLevel cost (from level n): ");
  for (int n : {0, 1, 2, 4, 9, 14, 19})
    std::printf("%d:%d ", n, LevelCost(n));
  std::printf("\nA level gives: speed +%.1f%%, accel +%.1f%% (Drive); boost +%.1f%% strength, +%.1f%% length (Booster);\n"
              "  grip +%.1f%%, turn +%.1f%% (Chassis); damage taken -%.1f%%, energy +%d (Body)\n",
              kSpeedPerLevel * 100, kAccelPerLevel * 100, kBoostStrengthPerLevel * 100, kBoostLengthPerLevel * 100,
              kGripPerLevel * 100, kTurnPerLevel * 100, kBodyPerLevel * 100, kEnergyPerLevel);
  std::printf("Wear a race: %d to %d points; a repair: 1 ticket per %d points\n", kWearLeast, kWearMost, kRepairPointsPerTicket);
  std::printf("%-10s %5s %7s %7s %s\n", "Stand", "cost", "income", "upkeep", "from league");
  for (int k = 0; k < kStands; ++k)
    std::printf("%-10s %5d %7d %7d %s\n", StandName(k), kStandCost[k], kStandIncome[k], kStandUpkeep[k],
                LeagueName(kStandLeague[k]));
  std::printf("Online race, tickets for a win among n players: ");
  for (int n : {2, 4, 8, 16, 30})
    std::printf("%d:%d ", n, OnlinePayout(n, 1));
  std::printf("\nTip odds among 16 players: Win x%d, Podium x%.2f, Top half x%.2f; stake %d to %d\n", 16, 16 / 3.0, 2.0,
              kStakeLeast, kStakeMost);
}

void Help()
{
  std::puts(
      "piconet-manager [--dir DIR] COMMAND      DIR: Piconet's user files (it holds Modes and Replays)\n"
      "\n"
      "  new --name \"NAME\" --tag TAG [--machine \"Blue Falcon\"] [--home \"Mute City: Twist Road\"] [--seed N]\n"
      "                          a new team in the Novice league (--with-history: old online replays count too)\n"
      "  status                  the team, the next race, the account (the default)\n"
      "  table | calendar | ledger [N]\n"
      "  develop drive|booster|chassis|body\n"
      "  repair 1|2|all\n"
      "  build standing|seats|roofed|lounges [BLOCKS]\n"
      "  upgrade pits|workshop|windtunnel\n"
      "  race                    write the next race into Modes: start it in the game's Practice, 29 CPU racers\n"
      "  result [REPLAY]         take the race's result from its replay (the newest that fits, or the file given)\n"
      "  result --places A,B     ... or from your two machines' places as the game's results page showed them\n"
      "  simulate                race the stand-in instead of the game (no game needed)\n"
      "  online [REPLAY...]      book the tickets of your online races from their replays\n"
      "  tip win|podium|half STAKE | tip cancel     a tip on your own next online race\n"
      "  play                    all of it as a menu\n"
      "  mode                    print the next race's mode file\n"
      "  balance | trial [SEASONS] [SEEDS] | courses | machines\n");
}

int Lookup(const std::string& word, const std::vector<const char*>& names)
{
  for (size_t i = 0; i < names.size(); ++i)
    if (word == names[i])
      return static_cast<int>(i);
  return -1;
}

// ---- the commands ------------------------------------------------------------------------------------------------
int CmdNew(Session& se, const std::vector<std::string>& a)
{
  std::string name, tag, machine = "Blue Falcon", home = "Mute City: Twist Road";
  uint64_t seed = static_cast<uint64_t>(std::time(nullptr));
  bool history = false, force = false;
  for (size_t i = 0; i < a.size(); ++i)
  {
    auto value = [&]() { return i + 1 < a.size() ? a[++i] : std::string(); };
    if (a[i] == "--name") name = value();
    else if (a[i] == "--tag") tag = value();
    else if (a[i] == "--machine") machine = value();
    else if (a[i] == "--home") home = value();
    else if (a[i] == "--seed") seed = std::strtoull(value().c_str(), nullptr, 10);
    else if (a[i] == "--with-history") history = true;
    else if (a[i] == "--force") force = true;
    else { std::printf("new: what is %s?\n", a[i].c_str()); return 2; }
  }
  std::error_code ec;
  if (fs::exists(se.SavePath(), ec) && !force)
  {
    std::printf("There is a team already (%s). --force starts over and throws it away.\n", se.SavePath().string().c_str());
    return 1;
  }
  std::string why;
  if (!NewGame(seed, name, tag, MachineByName(machine), CourseByName(home), &se.save, &why))
  {
    std::printf("%s\n", why.c_str());
    return 1;
  }
  if (!history)
  {
    // the online races raced before the team was there do not pay: their replays are taken as booked
    int old = 0;
    for (const fs::path& file : ReplayFiles(se.Replays()))
    {
      ReplayFacts f;
      if (ReadReplay(file.string(), &f, nullptr) && !f.practice && f.results)
      {
        se.save.booked.push_back(f.match + "@" + f.recorded);
        ++old;
      }
    }
    if (old > 0)
      std::printf("%d online races from before the team are left out (new --with-history counts them).\n", old);
  }
  se.loaded = true;
  if (!se.Keep())
    return 1;
  std::printf("%s is founded, with %s.\n\n", name.c_str(), Tickets(se.save.tickets).c_str());
  PrintStatus(se.save);
  return 0;
}

int Say(Session& se, const Answer& a)
{
  std::printf("%s\n", a.text.c_str());
  if (a.ok && !se.Keep())
    return 1;
  return a.ok ? 0 : 1;
}

int CmdRace(Session& se)
{
  Save& s = se.save;
  const std::array<int, kSeats> form = s.pending.open ? s.pending.form : DrawForm(s);
  const RacePlan plan = Plan(s, form);
  const std::string text = ModeText(s, plan);
  std::string hash, error;
  long long budget = 0;
  if (!Compile(text, &hash, &budget, &error))
  {
    std::printf("The race's mode file does not compile (a fault of the manager's): %s\n", error.c_str());
    return 1;
  }
  std::error_code ec;
  fs::create_directories(se.Modes(), ec);
  const fs::path file = se.Modes() / kModeFile;
  {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out)
    {
      std::printf("Cannot write %s\n", file.string().c_str());
      return 1;
    }
  }
  s.pending.open = true;
  s.pending.hash = hash;
  s.pending.file = kModeFile;
  s.pending.form = form;
  if (!se.Keep())
    return 1;
  std::printf("Race %d of %d, %s league: %s%s\n", plan.race + 1, kRaces, LeagueName(plan.league), CourseName(plan.course),
              plan.host == 0 ? " (your home track)" : "");
  std::printf("Written: %s\n\n", file.string().c_str());
  std::printf("In Piconet: Practice, the mode \"Team Manager\" (under your own modes), CPU racers 29, start.\n"
              "The CPU drives your machine and its team mate (seats 1 and 2, tagged %s). Watch to the results page,\n"
              "then come back:  piconet-manager result\n"
              "With no game at hand:  piconet-manager simulate\n",
              s.teams[0].tag.c_str());
  return 0;
}

int Finish(Session& se, const RacePlan& plan, const Result& result)
{
  const Report r = Apply(&se.save, plan, result);
  for (const std::string& line : r.lines)
    std::printf("%s\n", line.c_str());
  std::printf("Account: %s\n", Tickets(se.save.tickets).c_str());
  return se.Keep() ? 0 : 1;
}

int CmdResult(Session& se, const std::vector<std::string>& a)
{
  Save& s = se.save;
  if (!s.pending.open)
  {
    std::printf("No race is waiting for its result: piconet-manager race writes the next one.\n");
    return 1;
  }
  const RacePlan plan = Plan(s, s.pending.form);
  Result result;
  std::string why;
  if (!a.empty() && a[0] == "--places")
  {
    int pa = 0, pb = 0;
    if (a.size() < 2 || std::sscanf(a[1].c_str(), "%d,%d", &pa, &pb) != 2 || !StandInRound(s, plan, pa, pb, &result, &why))
    {
      std::printf("%s\n", why.empty() ? "result --places A,B: your two machines' places, as 3,11" : why.c_str());
      return 1;
    }
    std::printf("Your places as typed; the rivals' order round them is drawn by the stand-in.\n");
    return Finish(se, plan, result);
  }
  if (!a.empty())
  {
    ReplayFacts f;
    if (!ReadReplay(a[0], &f, &why) || !ResultOf(s, f, &result, &why))
    {
      std::printf("%s\n", why.c_str());
      return 1;
    }
    return Finish(se, plan, result);
  }
  std::vector<fs::path> files = ReplayFiles(se.Replays());
  std::string last_why = "No replay of this race in " + se.Replays().string() + ".";
  for (auto it = files.rbegin(); it != files.rend(); ++it)
  {
    ReplayFacts f;
    if (!ReadReplay(it->string(), &f, nullptr) || f.mode_hash != s.pending.hash)
      continue;
    if (ResultOf(s, f, &result, &why))
    {
      std::printf("Result from %s\n", it->filename().string().c_str());
      return Finish(se, plan, result);
    }
    last_why = it->filename().string() + ": " + why;
  }
  std::printf("%s\nRace it to the results page, give the replay (result FILE), or type your places (result --places A,B).\n",
              last_why.c_str());
  return 1;
}

int CmdSimulate(Session& se)
{
  Save& s = se.save;
  const RacePlan plan = Plan(s, s.pending.open ? s.pending.form : DrawForm(s));
  return Finish(se, plan, StandIn(s, plan));
}

int CmdOnline(Session& se, const std::vector<std::string>& a)
{
  std::vector<fs::path> files;
  for (const std::string& f : a)
    files.push_back(f);
  if (files.empty())
    files = ReplayFiles(se.Replays());
  int counted = 0, tickets = 0;
  for (const fs::path& file : files)
  {
    ReplayFacts f;
    std::string why;
    if (!ReadReplay(file.string(), &f, &why))
    {
      if (!a.empty())
        std::printf("%s: %s\n", file.filename().string().c_str(), why.c_str());
      continue;
    }
    const OnlineReport r = BookOnline(&se.save, f);
    if (r.counted || !a.empty())
      std::printf("%s\n", r.text.c_str());
    counted += r.counted;
    tickets += r.tickets + (r.tip_settled ? r.tip_return : 0);
  }
  if (counted == 0)
    std::printf("No new online race to book (%zu replays looked at in %s).\n", files.size(),
                a.empty() ? se.Replays().string().c_str() : "the files given");
  else
    std::printf("%d online %s booked, %s in all. Account: %s\n", counted, counted == 1 ? "race" : "races",
                Tickets(tickets).c_str(), Tickets(se.save.tickets).c_str());
  return counted > 0 && !se.Keep() ? 1 : 0;
}

int CmdTrial(const std::vector<std::string>& a)
{
  const int seasons = a.size() > 0 ? std::max(1, std::atoi(a[0].c_str())) : 12;
  const int seeds = a.size() > 1 ? std::max(1, std::atoi(a[1].c_str())) : 200;
  std::array<int, kLeagues> end{};
  long long first = 0, promoted = 0, tickets = 0, least = 1 << 30, levels = 0;
  for (int seed = 1; seed <= seeds; ++seed)
  {
    const Trial t = PlayTrial(static_cast<uint64_t>(seed), seasons);
    ++end[t.league_at_end];
    if (t.first_promotion > 0)
    {
      ++promoted;
      first += t.first_promotion;
    }
    tickets += t.tickets_at_end;
    levels += t.levels_at_end;
    least = std::min<long long>(least, t.tickets_least);
  }
  std::printf("%d teams played %d seasons each against the stand-in (a player who buys the cheapest level it can):\n", seeds, seasons);
  for (int l = 0; l < kLeagues; ++l)
    std::printf("  ended in %-8s %5.1f%%\n", LeagueName(l), 100.0 * end[l] / seeds);
  std::printf("  promoted at least once: %.1f%%, the first time after season %.1f on average\n", 100.0 * promoted / seeds,
              promoted ? static_cast<double>(first) / promoted : 0.0);
  std::printf("  tickets at the end %.0f on average, the lowest balance of any team %lld; levels at the end %.1f of 80\n",
              static_cast<double>(tickets) / seeds, least, static_cast<double>(levels) / seeds);
  return 0;
}

int Run(Session& se, const std::string& cmd, const std::vector<std::string>& a);

int CmdPlay(Session& se)
{
  std::puts("Team Manager. A line, then Enter. `help` lists everything, `quit` leaves.");
  for (;;)
  {
    std::puts("");
    if (se.Need())
      PrintStatus(se.save);
    std::printf("\n[develop AREA | repair N | build STAND | upgrade BUILDING | race | result | simulate | online | tip ... | table | ledger | quit]\n> ");
    std::fflush(stdout);
    std::string line;
    if (!std::getline(std::cin, line))
      return 0;
    std::vector<std::string> words;
    std::string word;
    bool quoted = false;
    for (char c : line + " ")
    {
      if (c == '"')
        quoted = !quoted;
      else if (c == ' ' && !quoted)
      {
        if (!word.empty())
          words.push_back(word);
        word.clear();
      }
      else
        word += c;
    }
    if (words.empty())
      continue;
    if (words[0] == "quit" || words[0] == "exit" || words[0] == "q")
      return 0;
    if (words[0] == "play")
      continue;
    std::puts("");
    Run(se, words[0], {words.begin() + 1, words.end()});
  }
}

int Run(Session& se, const std::string& cmd, const std::vector<std::string>& a)
{
  if (cmd == "help" || cmd == "--help" || cmd == "-h") { Help(); return 0; }
  if (cmd == "balance") { PrintBalance(); return 0; }
  if (cmd == "trial") return CmdTrial(a);
  if (cmd == "courses") { for (int i = 0; i < CourseCount(); ++i) std::puts(CourseName(i)); return 0; }
  if (cmd == "machines") { for (int i = 0; i < MachineCount(); ++i) std::puts(MachineName(i)); return 0; }
  if (cmd == "new") return CmdNew(se, a);
  if (cmd == "play") return CmdPlay(se);
  if (!se.Need())
    return 1;
  Save& s = se.save;
  if (cmd == "status") { PrintStatus(s); return 0; }
  if (cmd == "table") { PrintTable(s); return 0; }
  if (cmd == "calendar")
  {
    for (int i = 0; i < kRaces; ++i)
      std::printf("%s race %d  %-32s host: %s\n", i < s.race ? "done" : i == s.race ? "next" : "    ", i + 1,
                  CourseName(s.calendar[i].course), s.teams[s.calendar[i].host].name.c_str());
    return 0;
  }
  if (cmd == "ledger")
  {
    const size_t n = a.empty() ? 15 : static_cast<size_t>(std::max(1, std::atoi(a[0].c_str())));
    for (size_t i = s.ledger.size() > n ? s.ledger.size() - n : 0; i < s.ledger.size(); ++i)
      std::printf("S%d R%d  %+5d  = %5d  %s\n", s.ledger[i].season, s.ledger[i].race + 1, s.ledger[i].amount,
                  s.ledger[i].balance, s.ledger[i].reason.c_str());
    return 0;
  }
  if (cmd == "develop")
    return Say(se, Develop(&s, a.empty() ? -1 : Lookup(a[0], {"drive", "booster", "chassis", "body"})));
  if (cmd == "repair")
  {
    if (!a.empty() && a[0] == "all")
    {
      int rc = 0;
      for (int car = 0; car < kCars; ++car)
        if (RepairCost(s, car) > 0)
          rc |= Say(se, Repair(&s, car));
      return rc;
    }
    return Say(se, Repair(&s, a.empty() ? -1 : std::atoi(a[0].c_str()) - 1));
  }
  if (cmd == "build")
    return Say(se, BuildStand(&s, a.empty() ? -1 : Lookup(a[0], {"standing", "seats", "roofed", "lounges"}),
                              a.size() > 1 ? std::atoi(a[1].c_str()) : 1));
  if (cmd == "upgrade")
    return Say(se, Upgrade(&s, a.empty() ? -1 : Lookup(a[0], {"pits", "workshop", "windtunnel"})));
  if (cmd == "race") return CmdRace(se);
  if (cmd == "result") return CmdResult(se, a);
  if (cmd == "simulate") return CmdSimulate(se);
  if (cmd == "online") return CmdOnline(se, a);
  if (cmd == "tip")
  {
    if (!a.empty() && a[0] == "cancel")
      return Say(se, CancelTip(&s));
    return Say(se, PlaceTip(&s, a.empty() ? -1 : Lookup(a[0], {"win", "podium", "half"}),
                            a.size() > 1 ? std::atoi(a[1].c_str()) : 0));
  }
  if (cmd == "mode")
  {
    const RacePlan plan = Plan(s, s.pending.open ? s.pending.form : DrawForm(s));
    std::fputs(ModeText(s, plan).c_str(), stdout);
    return 0;
  }
  std::printf("What is %s? piconet-manager help\n", cmd.c_str());
  return 2;
}
}  // namespace

int main(int argc, char** argv)
{
  Session se;
  se.dir = DefaultDir();
  std::vector<std::string> args(argv + 1, argv + argc);
  while (args.size() >= 2 && args[0] == "--dir")
  {
    se.dir = args[1];
    args.erase(args.begin(), args.begin() + 2);
  }
  const std::string cmd = args.empty() ? "status" : args[0];
  if (!args.empty())
    args.erase(args.begin());
  return Run(se, cmd, args);
}
