// mode_sim: a race's mode file, as the manager writes it, run on the game's own mode interpreter (port/core/src/mode.cpp)
// over a fake race of 30 machines. No game and no disc. After port/core/tests/mode_bench.cpp: the fake game is memory
// the interpreter reads and writes, a countdown of four seconds, then a race in which every machine crosses the line
// three times. It is not the game: it says that the file means what the manager's plan says, and nothing of how the
// race drives.
//
//   manager_mode_sim            (tests/mode_sim.sh builds and runs it)
//
// What is checked, for each of the races below (a line "FAIL: ..." each, the first twelve; the exit code 1):
//   - the game's compiler takes the file and the interpreter reads its match start;
//   - no mode error at any step of the race, and the most operations a step;
//   - after the start, every seat's seven stats are the machine's own times the plan's factor (to the four decimals
//     the file holds), the three the manager leaves alone (weight, strafe, drag) are untouched, and they stay so;
//   - every seat's full energy and energy are the plan's;
//   - the player's seat is the CPU's from the countdown to the end (hand_to_cpu), and no other seat is handed;
//   - the countdown's line is said and gone at the start;
//   - at a lap's line the player's two machines take the home pits' energy up to their full energy, in a home race
//     alone, and no other machine's energy is written.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "fzgx/guest.h"
#include "fzgx/host.h"
#include "mode.h"
#include "picojson.h"
#include "rollback.h"

#include "fzmode.h"
#include "manager/balance.h"
#include "manager/manager.h"

using namespace fzgx;

namespace
{
constexpr u32 MODULE = 0x801BA660, MACHINES = 0x80400000, PROGRESS = 0x80480000, BLOCK = 0x80500000, COURSE = 0x80510000;
constexpr u32 SEATS = 30, R = MODULE + 0x1BDC70;
constexpr u32 M_MAX_ENERGY = 0x5DA;
constexpr u32 COUNTDOWN = 240, LAP = 1500, LAPS = 3;
// seat.stat.*'s order (mode.h STAT_FIELDS): the seven the manager writes, and the three it leaves
constexpr u32 WEIGHT = 0, ACCEL = 1, MAX_SPEED = 2, GRIP = 3, TURN = 4, STRAFE = 5, DRAG = 6, BOOST = 7, LENGTH = 8, BODY = 9;

class SimHost final : public Host
{
public:
  SimHost() : ram(layout::RETAIL_RAM_SIZE, 0) {}
  u8* Ram() override { return ram.data(); }
  u32 RamSize() override { return static_cast<u32>(ram.size()); }
  u8* Scratch() override { return nullptr; }
  u32 ScratchSize() override { return 0; }
  void RequestStop() override {}
  float EmulationSpeed() override { return 1; }
  float CpuClock() override { return 1; }
  void SetPace(float, float) override {}
  void Log(LogLevel, const std::string& t) override { std::printf("LOG %s\n", t.c_str()); }
  bool ReadGameFile(const std::string&, std::vector<u8>*) override { return false; }
  void CodeChanged(u32, u32) override {}
  void Recorder(std::string*, std::string*) override {}
  std::string CardFolder() override { return {}; }
  u32 PictureIntervals(u32*, u32) override { return 0; }
  std::string UserFolder() override { return {}; }
  std::vector<u8> ram;
};

u32 Bits(float f) { return std::bit_cast<u32>(f); }
float Real(u32 v) { return std::bit_cast<float>(v); }
u32 MachineAt(u32 s) { return MACHINES + s * game::MACHINE_SIZE; }
u32 ProgressAt(u32 s) { return PROGRESS + s * game::PROGRESS_SIZE; }
// a fake machine's own stat: another value for every seat and stat, none of them 0
float Own(u32 seat, u32 stat) { return stat == WEIGHT ? 1000.0f + 20.0f * seat : 0.3f + 0.011f * seat + 0.07f * stat; }

int g_fails = 0;
void Fail(const char* race, const char* what, u32 step, u32 seat, double got, double wanted)
{
  if (g_fails < 12)
    std::printf("FAIL: %s: %s: step %u seat %u: %f, wanted %f\n", race, what, step, seat, got, wanted);
  ++g_fails;
}

// the factor as the file holds it: four decimals, then the game's binary32
float InFile(double factor) { return static_cast<float>(std::round(factor * 10000.0) / 10000.0); }

bool Race(const char* name, const manager::Save& s)
{
  const int before = g_fails;
  const manager::RacePlan plan = manager::Plan(s, manager::DrawForm(s));
  const std::string text = manager::ModeText(s, plan);
  fzmode_result* r = fzmode_compile(text.data(), text.size(), nullptr, nullptr);
  const char* start = fzmode_ok(r) ? fzmode_start_json(r, nullptr, -1, nullptr, -1) : nullptr;
  if (start == nullptr)
  {
    std::printf("FAIL: %s: the mode file is refused: %s\n", name, fzmode_ok(r) ? fzmode_refusal(r) : fzmode_error(r, 0, nullptr, nullptr));
    fzmode_free(r);
    ++g_fails;
    return false;
  }
  picojson::value json;
  const std::string parse = picojson::parse(json, std::string(start));
  fzmode_free(r);
  std::string why;
  std::optional<mode::Package> p = parse.empty() ? mode::Read(json, &why) : std::nullopt;
  if (!p)
  {
    std::printf("FAIL: %s: the interpreter refuses the match start: %s%s\n", name, parse.c_str(), why.c_str());
    ++g_fails;
    return false;
  }
  p->players = 0x1;   // the first seat is the player's, the 29 others the CPU's, as in Practice with 29 CPU racers
  p->seed = {static_cast<u32>(s.seed), 2, 3, 4};

  SimHost host;
  ModData data;
  Guest g{host, data};
  g.Write32(net::MODULE_POINTER, MODULE);
  g.Write32(MODULE + net::MACHINES, MACHINES);
  g.Write8(MODULE + net::MACHINE_COUNT, SEATS);
  g.Write16(MODULE + game::PHASE, game::PHASE_RACE - 1);
  g.Write32(MODULE + 0x1BDC20, COURSE);
  g.Write32(COURSE + 0x24, COURSE + 0x100);
  g.Write32(COURSE + 0x100, Bits(-100.0f));
  for (u32 seat = 0; seat < SEATS; ++seat)
  {
    const u32 m = MachineAt(seat);
    g.Write32(m + game::MACHINE_PROGRESS, ProgressAt(seat));
    g.Write32(m + game::MACHINE_ENERGY, Bits(100.0f));
    g.Write16(m + M_MAX_ENERGY, 100);
    g.Write8(R + 0xE + seat, static_cast<u8>(seat));
    g.Write32(ProgressAt(seat) + game::PROGRESS_LAP_LENGTH, Bits(4000.0f));
    for (u32 stat = 0; stat <= BODY; ++stat)
      g.Write32(m + mode::STAT_FIELDS[stat], Bits(Own(seat, stat)));
  }
  const auto energy = [&](u32 seat) { return Real(g.Read32(MachineAt(seat) + game::MACHINE_ENERGY)); };
  const auto full = [&](u32 seat) { return static_cast<int>(g.Read16(MachineAt(seat) + M_MAX_ENERGY)); };
  const auto stats = [&](u32 step) {
    for (u32 seat = 0; seat < SEATS; ++seat)
    {
      const manager::SeatPlan& sp = plan.seat[seat];
      const u32 set = g.Read32(BLOCK + mode::STATS + seat * mode::STAT);
      const double factor[10] = {0, sp.accel, sp.speed, sp.grip, sp.turn, 0, 0, sp.boost_strength, sp.boost_length, sp.body};
      for (u32 stat = 0; stat <= BODY; ++stat)
      {
        const bool written = set >> stat & 1;
        if (stat == WEIGHT || stat == STRAFE || stat == DRAG)
        {
          if (written)
            Fail(name, "a stat the manager leaves alone is written", step, seat, stat, -1);
          continue;
        }
        const float got = written ? Real(g.Read32(BLOCK + mode::StatValueAt(seat, stat))) : Own(seat, stat);
        const float wanted = Own(seat, stat) * InFile(factor[stat]);
        if (std::fabs(got - wanted) > 1e-6f * wanted)
          Fail(name, "stat", step, seat, got, wanted);
      }
    }
  };

  u32 most_ops = 0, most_at = 0, laps_seen = 0, pit_checks = 0, pit_fills = 0;
  const u32 steps = COUNTDOWN + LAP * LAPS + 600;
  for (u32 step = 0; step < steps; ++step)
  {
    const bool racing = step >= COUNTDOWN;
    g.Write32(MODULE + game::RACE_CLOCK, racing ? step - COUNTDOWN : 0);
    if (step == COUNTDOWN)
      g.Write16(MODULE + game::PHASE, game::PHASE_RACE);
    // a lap's line: seat k crosses it 11 k steps after the first of that lap; the player's first machine comes to it
    // with little energy, its second one short of full (the pits never give past full)
    u32 crossing = 0;
    float was[SEATS];
    for (u32 seat = 0; seat < SEATS; ++seat)
    {
      const u32 since = racing ? step - COUNTDOWN : 0;
      if (racing && since >= LAP + 11 * seat && (since - 11 * seat) % LAP == 0 && (since - 11 * seat) / LAP <= LAPS)
      {
        crossing |= 1u << seat;
        g.Write32(ProgressAt(seat) + game::PROGRESS_LAPS, (since - 11 * seat) / LAP);
        if (seat < 2)
          g.Write32(MachineAt(seat) + game::MACHINE_ENERGY, Bits(seat == 0 ? 37.5f : static_cast<float>(full(seat)) - 3.0f));
        ++laps_seen;
      }
      was[seat] = energy(seat);
    }
    mode::Run(g, *p, BLOCK, MODULE);
    const u32 ops = g.Read32(BLOCK + mode::OPS);
    if (ops > most_ops)
    {
      most_ops = ops;
      most_at = step;
    }
    if (g.Read32(BLOCK + mode::END) == 1)
    {
      std::printf("FAIL: %s: mode error at step %u: fault %u\n", name, step, g.Read32(BLOCK + mode::FAULT));
      ++g_fails;
      break;
    }
    if (g.Read32(BLOCK + mode::HANDED) != 1)
      Fail(name, "the seats handed to the CPU", step, 0, g.Read32(BLOCK + mode::HANDED), 1);
    const bool said = g.Read32(BLOCK + mode::SAY) != 0;
    if (said != !racing)
      Fail(name, "the countdown's line", step, 0, said, !racing);
    if (step == 0)
      for (u32 seat = 0; seat < SEATS; ++seat)
      {
        if (full(seat) != plan.seat[seat].energy)
          Fail(name, "full energy", step, seat, full(seat), plan.seat[seat].energy);
        if (energy(seat) != static_cast<float>(plan.seat[seat].energy))
          Fail(name, "energy at the start", step, seat, energy(seat), plan.seat[seat].energy);
      }
    else
      for (u32 seat = 0; seat < SEATS; ++seat)
      {
        float wanted = was[seat];
        if (seat < 2 && (crossing >> seat & 1) && plan.pit_energy > 0)
        {
          wanted = std::min(was[seat] + static_cast<float>(plan.pit_energy), static_cast<float>(full(seat)));
          ++pit_checks;
          if (wanted > was[seat])
            ++pit_fills;
        }
        if (energy(seat) != wanted)
          Fail(name, "energy", step, seat, energy(seat), wanted);
      }
    if (step == 0 || step == COUNTDOWN || step % 500 == 0 || step + 1 == steps)
      stats(step);
  }
  if (laps_seen != SEATS * LAPS)
    Fail(name, "the laps the fake race drove", steps, 0, laps_seen, SEATS * LAPS);
  if ((plan.pit_energy > 0) != (pit_checks == 2 * LAPS) || (plan.pit_energy > 0 && pit_fills != pit_checks))
    Fail(name, "the home pits' lines", steps, 0, pit_checks, plan.pit_energy > 0 ? 2 * LAPS : 0);
  const manager::SeatPlan& own = plan.seat[0];
  std::printf("%s: %s, league %d, %s; the player's machine: top speed x%.4f, grip x%.4f, body x%.4f, energy %d; pits +%d a lap; "
              "most operations a step %u (step %u) of 65536; %d failed checks\n",
              name, manager::CourseName(plan.course), plan.league, plan.host == 0 ? "home race" : "away race", own.speed, own.grip,
              own.body, own.energy, plan.pit_energy, most_ops, most_at, g_fails - before);
  return g_fails == before;
}

manager::Save Fresh(uint64_t seed)
{
  manager::Save s;
  std::string why;
  if (!manager::NewGame(seed, "Test Team", "TEST", 0, 0, &s, &why))
  {
    std::printf("FAIL: no new game: %s\n", why.c_str());
    std::exit(1);
  }
  return s;
}
}  // namespace

int main()
{
  using namespace manager;
  // a new team's first race, as the calendar drew it
  Save fresh = Fresh(7);
  Race("first race", fresh);
  // an away race: no pit crew, whatever the pits' level
  Save away = Fresh(11);
  away.buildings[kPits] = 3;
  away.calendar[0] = {away.teams[3].home, 3};
  Race("away race", away);
  // a developed team with worn machines at home, its pits built: the Expert league
  Save home = Fresh(21);
  home.league = 2;
  home.teams[0].level = {9, 12, 7, 11};
  home.teams[0].condition = {64, 88};
  home.buildings[kPits] = 2;
  home.calendar[0] = {home.teams[0].home, 0};
  Race("home race", home);
  // everything at its most: the Master league's cap with the wind tunnel, the pits' last level
  Save most = Fresh(33);
  most.league = kLeagues - 1;
  most.buildings = {balance::kBuildingLevels[kPits], balance::kBuildingLevels[kWorkshop], balance::kBuildingLevels[kWindTunnel]};
  for (Team& t : most.teams)
    t.level.fill(LevelCap(most));
  most.calendar[0] = {most.teams[0].home, 0};
  Race("the most", most);
  std::printf(g_fails == 0 ? "mode_sim: PASS\n" : "mode_sim: FAIL (%d checks)\n", g_fails);
  return g_fails == 0 ? 0 : 1;
}
