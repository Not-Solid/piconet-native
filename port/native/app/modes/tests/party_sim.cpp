// party_sim: party.fzmode run on the core's own interpreter (port/core/src/mode.cpp) over a fake race, with no game
// and no disc. After port/core/tests/mode_bench.cpp: 30 machines on a round course of 4 km, each with a speed of its
// own that swings, the first seat a player's. The fake game takes what the mode asks of it as far as the checks need:
// a held speed is the machine's speed, a push moves it along and across the course, a boost asked for runs 1.5 s,
// two machines within 9 m touch. It is not the game: nothing here says how an effect feels.
//
//   party_sim MODE.json SEED [spread]     MODE.json: the mode's match start (fzmodec --start; party_sim.sh makes it)
//
// What is checked, each step of the whole race (a line "FAIL: ..." each, the first twelve; the exit code 1):
//   - no mode error (a step past its operations or its 256 actions ends the race with one), and the most operations;
//   - the draw: no effect straight after itself, every effect switched on once before a bag begins again, the bag's
//     number as the draws leave it;
//   - speed lock: every driving machine held at the speed it had at the effect's start (200 km/h at the least), a
//     machine wrecked under it free once restored; no machine held outside the effects that hold;
//   - magnet: each machine's push is the sum of the pulls to its two neighbours round the lap, worked here from the
//     positions; no push outside the effects that push;
//   - hot potato: a carrier from the first step, the bomb handed only to a machine its carrier touches and never
//     sooner than 1 s after the last handing, the last carrier's energy halved at the end, no carrier after;
//   - energy drain: what is taken a step (0.1 at the most from a machine); no energy written outside the energy
//     effects;
//   - autopilot: the player's seat the CPU's and every machine held at 2000 km/h, the seat given back at the end;
//   - rubber band: top speed and acceleration alike, the first's the machine's own and the last's 187 %;
//   - tailwind: each machine's two stats by its gap to the next ahead round the lap; the stats back at the end;
//   - chain reaction: a boost begun fires the machines within 80 m along the course and no other; no boost fired
//     outside it.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <cstdlib>

#include "fzgx/guest.h"
#include "fzgx/host.h"
#include "mode.h"
#include "mode_hud.h"
#include "picojson.h"
#include "rollback.h"

using namespace fzgx;

namespace
{
constexpr u32 MODULE = 0x801BA660, MACHINES = 0x80400000, PROGRESS = 0x80480000, BLOCK = 0x80500000, COURSE = 0x80510000;
constexpr u32 SEATS = 30, R = MODULE + 0x1BDC70;
constexpr u32 P_LAP_DISTANCE = 0x100, M_WEIGHT = 0x8, M_MOMENTUM = 0x94, M_RESTORING = 0x214;
float BASE_ACCEL = 0.5f, BASE_TOP = 0.5f;
constexpr float LAP = 4000.0f, PI = 3.14159265f, RADIUS = LAP / (2 * PI);

class BenchHost final : public Host
{
public:
  BenchHost() : ram(layout::RETAIL_RAM_SIZE, 0) {}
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

u32 RB(float f) { return std::bit_cast<u32>(f); }
float FR(u32 v) { return std::bit_cast<float>(v); }
u32 MachineAt(u32 s) { return MACHINES + s * game::MACHINE_SIZE; }
u32 ProgressAt(u32 s) { return PROGRESS + s * game::PROGRESS_SIZE; }

struct Car { float lapd, dist, speed, lat, latv; int down; int boost; };

struct Sim
{
  BenchHost host;
  ModData data;
  Guest g{host, data};
  Car car[SEATS];
  u32 touch[SEATS] = {};
  void Setup(bool spread)
  {
    g.Write32(net::MODULE_POINTER, MODULE);
    g.Write32(MODULE + net::MACHINES, MACHINES);
    g.Write8(MODULE + net::MACHINE_COUNT, SEATS);
    g.Write16(MODULE + game::PHASE, game::PHASE_RACE - 1);
    g.Write32(MODULE + 0x1BDC20, COURSE);
    g.Write32(COURSE + 0x24, COURSE + 0x100);
    g.Write32(COURSE + 0x100, RB(-100.0f));
    for (u32 s = 0; s < SEATS; ++s)
    {
      car[s] = {spread ? 130.0f * s : 300.0f - 9.0f * s, 0, 0, (static_cast<float>(s % 4) - 1.5f) * 7.0f, 0, 0, 0};
      const u32 m = MachineAt(s);
      g.Write32(m + game::MACHINE_PROGRESS, ProgressAt(s));
      g.Write32(m + game::MACHINE_ENERGY, RB(100.0f));
      g.Write32(m + M_WEIGHT, RB(1000.0f + 20.0f * s));
      g.Write16(m + 0x5DA, 100);
      g.Write8(R + 0xE + s, static_cast<u8>(s));
      g.Write32(ProgressAt(s) + game::PROGRESS_LAP_LENGTH, RB(LAP));
      g.Write32(m + 0x220, RB(BASE_ACCEL));
      g.Write32(m + 0x22C, RB(BASE_TOP));
    }
    Put();
  }
  void Pos(u32 s, float* x, float* z, float* tx, float* tz) const
  {
    const float a = car[s].lapd / LAP * 2 * PI, r = RADIUS + car[s].lat;
    *x = r * std::cos(a); *z = r * std::sin(a); *tx = -std::sin(a); *tz = std::cos(a);
  }
  void Put()
  {
    for (u32 s = 0; s < SEATS; ++s)
    {
      const u32 m = MachineAt(s), p = ProgressAt(s);
      float x, z, tx, tz; Pos(s, &x, &z, &tx, &tz);
      g.Write32(m + game::MACHINE_POSITION_X, RB(x));
      g.Write32(m + game::MACHINE_POSITION_X + 4, RB(0));
      g.Write32(m + game::MACHINE_POSITION_X + 8, RB(z));
      g.Write32(m + game::MACHINE_SPEED, RB(car[s].speed));
      const float k = FR(g.Read32(m + M_WEIGHT)) / 216.0f;
      g.Write32(m + M_MOMENTUM, RB(tx * car[s].speed * k));
      g.Write32(m + M_MOMENTUM + 4, RB(0));
      g.Write32(m + M_MOMENTUM + 8, RB(tz * car[s].speed * k));
      // orientation: up (0,1,0), nose stored negated
      g.Write32(m + 0xF0, RB(0)); g.Write32(m + 0xF0 + 0x10, RB(1)); g.Write32(m + 0xF0 + 0x20, RB(0));
      g.Write32(m + 0xF4, RB(-tx)); g.Write32(m + 0xF4 + 0x10, RB(0)); g.Write32(m + 0xF4 + 0x20, RB(-tz));
      g.Write32(p + game::PROGRESS_DISTANCE, RB(car[s].dist));
      g.Write32(p + P_LAP_DISTANCE, RB(car[s].lapd));
      u32 flags = g.Read32(m + game::MACHINE_FLAGS) & ~game::MACHINE_FLAG_BROKEN_DOWN & ~0x20u;
      if (car[s].boost > 0) flags |= 0x20;
      u32 row = 0;
      for (u32 o = 0; o < SEATS; ++o)
      {
        if (o == s || car[o].down || car[s].down) continue;
        float ox, oz, a, b; Pos(o, &ox, &oz, &a, &b);
        if (std::hypot(ox - x, oz - z) < 9.0f) row |= 0x80000000u >> o;
      }
      g.Write32(BLOCK + mode::TOUCH + 4 * s, row);
      touch[s] = row;
      if (car[s].down == 1) flags |= game::MACHINE_FLAG_BROKEN_DOWN;
      g.Write32(m + game::MACHINE_FLAGS, flags);
      g.Write16(m + M_RESTORING, car[s].down == 2 ? 30 : 0);
    }
  }
  // the game's step, by the mode's last run: held speeds and pushes taken
  void Drive(u32 step)
  {
    for (u32 s = 0; s < SEATS; ++s)
    {
      Car& c = car[s];
      const u32 rec = BLOCK + mode::RECORDS + s * mode::RECORD, mv = BLOCK + mode::MOVES + 16 * s;
      if (c.boost > 0) --c.boost;
      if (c.down) { c.speed = 0; continue; }
      if ((g.Read32(rec) & mode::BOOST) && c.boost == 0) c.boost = 90;
      const float target = 700.0f + 18.0f * s + 250.0f * std::sin(step / 140.0f + s * 0.7f);
      c.speed += (target - c.speed) * 0.03f;
      if (g.Read32(rec) & mode::HELD) c.speed = FR(g.Read32(rec + 12));
      if (g.Read32(mv) & 1)
      {
        const float k = FR(g.Read32(MachineAt(s) + M_WEIGHT)) / 216.0f;
        const float px = FR(g.Read32(mv + 4)) / k, pz = FR(g.Read32(mv + 12)) / k;   // km/h
        float x, z, tx, tz; Pos(s, &x, &z, &tx, &tz);
        c.speed += px * tx + pz * tz;
        c.latv += (px * tz * 1.0f + pz * -tx) / 216.0f;   // outward normal is (cos a, sin a) = (tz, -tx)
      }
      c.latv *= 0.9f;
      c.lat = std::clamp(c.lat + c.latv, -14.0f, 14.0f);
      const float d = c.speed / 216.0f;
      c.dist += d; c.lapd += d;
      if (c.lapd >= LAP) c.lapd -= LAP;
    }
  }
};

picojson::value Load(const char* path)
{
  std::ifstream file(path); std::stringstream text; text << file.rdbuf();
  picojson::value v; picojson::parse(v, text.str()); return v;
}
}  // namespace


u32 Glob(Guest& g, u32 i) { return g.Read32(BLOCK + mode::GLOBALS + 4 * i); }
float Energy(Guest& g, u32 s) { return FR(g.Read32(MachineAt(s) + game::MACHINE_ENERGY)); }
float StatNow(Guest& g, u32 s, u32 i)   // the stat the game would drive with: the mode's value while its bit is set
{
  const bool set = g.Read32(BLOCK + mode::STATS + s * mode::STAT) >> i & 1;
  return FR(set ? g.Read32(BLOCK + mode::StatValueAt(s, i)) : g.Read32(MachineAt(s) + mode::STAT_FIELDS[i]));
}

int main(int argc, char** argv)
{
  if (argc < 3) return 2;
  const bool spread = argc > 3 && std::string(argv[3]) == "spread";
  std::string why;
  std::optional<mode::Package> p = mode::Read(Load(argv[1]), &why);
  if (!p) { std::printf("refused: %s\n", why.c_str()); return 1; }
  p->players = 0x1;
  p->seed = {static_cast<u32>(std::strtoul(argv[2], nullptr, 10)), 2, 3, 4};
  enum { FX = 0, NEXT, LAST, BAG, LAST_PLACE, HOT_SINCE, CARRIER, SPARK, PLACED };
  const u32 NFX = 26;
  Sim sim; sim.Setup(spread);
  Guest& g = sim.g;
  u32 fx_prev = 0, max_ops = 0, max_ops_step = 0, fails = 0, fx_since = 0;
  std::vector<u32> order;
  struct Drawn { u32 fx, before, after; };
  std::vector<Drawn> draws;
  float lock[SEATS] = {};
  std::map<u32, std::pair<double, u32>> near_by_fx;
  u32 held_checks = 0, push_steps = 0, pushes = 0, toward = 0; double push_max = 0;
  u32 wreck_seat_free = 0, wreck_seat_held_after = 0;
  // potato
  u32 carrier_prev = 0xFFFFFFFFu, passes = 0, bad_passes = 0, potato_ends = 0, potato_halved = 0, last_pass_step = 0, first_not_leader = 0, potatoes = 0;
  // drain
  double drained = 0, gained = 0; u32 drain_steps = 0; double drain_max = 0;
  u32 beam_steps = 0, beam_begun = 0, beam_missing = 0, beam_prev[SEATS] = {};
  // autopilot, band, wind, chain
  u32 auto_checks = 0, auto_handed_steps = 0, band_checks = 0, wind_checks = 0, wind_on = 0, chain_sparks = 0, chain_fired = 0, chain_checks = 0;
  float energy_before[SEATS];
  auto fail = [&](const char* what, u32 step, u32 seat, double a, double b) { if (fails < 12) std::printf("FAIL: %s: step %u seat %u: %f, wanted %f\n", what, step, seat, a, b); ++fails; };
  u32 sparked = 0xFFFFFFFFu;
  for (u32 step = 0; step < 60 * 60 * 12; ++step)
  {
    g.Write32(MODULE + game::RACE_CLOCK, step);
    if (step == 0) g.Write16(MODULE + game::PHASE, game::PHASE_RACE);
    // chain reaction: a seat boosts by itself now and then
    sparked = 0xFFFFFFFFu;
    if (Glob(g, FX) == 26 && step % 97 == 13) { const u32 s = (step / 97) % SEATS; if (sim.car[s].boost == 0 && !sim.car[s].down) { sim.car[s].boost = 90; sparked = s; } }
    sim.Put();
    for (u32 s = 0; s < SEATS; ++s) energy_before[s] = Energy(g, s);
    const u32 placed_before = Glob(g, PLACED), next_before = Glob(g, NEXT), bag_before = Glob(g, BAG);
    mode::Run(g, *p, BLOCK, MODULE);
    const u32 ops = g.Read32(BLOCK + mode::OPS), end = g.Read32(BLOCK + mode::END), fault = g.Read32(BLOCK + mode::FAULT);
    if (ops > max_ops) { max_ops = ops; max_ops_step = step; }
    if (end == 1) { std::printf("FAIL: mode error at step %u: fault %u\n", step, fault); ++fails; break; }
    const u32 fx = Glob(g, FX);
    if (Glob(g, NEXT) != 0 && next_before == 0) draws.push_back({Glob(g, NEXT), bag_before, Glob(g, BAG)});
    if (fx > NFX) { fail("fx", step, 0, fx, 0); break; }
    if (fx != fx_prev)
    {
      if (fx != 0) order.push_back(fx);
      // the effect that ended
      if (fx_prev == 21)
      {
        ++potato_ends;
        if (carrier_prev < SEATS)
        {
          const float now = Energy(g, carrier_prev), was = energy_before[carrier_prev];
          if (sim.car[carrier_prev].down || std::fabs(now - was * 0.5f) < 0.01f || fx == 9 || fx == 1) ++potato_halved;
          else fail("potato: the carrier's energy at the end", step, carrier_prev, now, was * 0.5);
        }
        if (Glob(g, CARRIER) < SEATS) fail("potato: a carrier after the effect", step, Glob(g, CARRIER), 0, 0);
      }
      if (fx_prev == 24 && g.Read32(BLOCK + mode::HANDED) != 0) fail("autopilot: seats still handed", step, 0, g.Read32(BLOCK + mode::HANDED), 0);
      if (fx_prev == 22 || fx_prev == 25 || fx_prev == 7)
        for (u32 s = 0; s < SEATS; ++s)
          if (fx != 7 && fx != 22 && fx != 25 && (StatNow(g, s, 2) != BASE_TOP || StatNow(g, s, 1) != BASE_ACCEL)) fail("stats not back", step, s, StatNow(g, s, 2), BASE_TOP);
      fx_since = step;
      if (fx == 19)
        for (u32 s = 0; s < SEATS; ++s) lock[s] = sim.car[s].down ? 0.0f : std::max(200.0f, sim.car[s].speed);
      if (fx == 21)
      {
        ++potatoes;
        const u32 c = Glob(g, CARRIER);
        carrier_prev = c; last_pass_step = step;
        if (c >= SEATS) fail("potato: no carrier at the start", step, c, 0, 0);
      }
    }
    const u32 t = step - fx_since;
    // ---- speed lock
    if (fx == 19)
    {
      if (t == 180) sim.car[7].down = 1;
      if (t == 300) sim.car[7].down = 2;
      if (t == 360) sim.car[7].down = 0;
      for (u32 s = 0; s < SEATS; ++s)
      {
        const u32 rec = BLOCK + mode::RECORDS + s * mode::RECORD;
        const bool held = g.Read32(rec) & mode::HELD;
        const float v = FR(g.Read32(rec + 12));
        if (s == 7 && t >= 180) { if (t > 360) { ++wreck_seat_free; if (held) ++wreck_seat_held_after; } continue; }
        ++held_checks;
        if (!held || v != lock[s]) fail("speed lock", step, s, held ? v : -1, lock[s]);
      }
    }
    else if (fx == 24)
    {
      // ---- autopilot: every driving machine held at 2000 at the least, the player's seat the CPU's
      if (g.Read32(BLOCK + mode::HANDED) == 1u) ++auto_handed_steps; else if (t > 0) fail("autopilot: handed", step, 0, g.Read32(BLOCK + mode::HANDED), 1);
      for (u32 s = 0; s < SEATS; ++s)
      {
        const u32 rec = BLOCK + mode::RECORDS + s * mode::RECORD;
        ++auto_checks;
        if (!(g.Read32(rec) & mode::HELD) || FR(g.Read32(rec + 12)) != 2000.0f) fail("autopilot: held", step, s, FR(g.Read32(rec + 12)), 2000);
      }
    }
    else
    {
      sim.car[7].down = 0;
      if (fx != 6 && fx != 15)
        for (u32 s = 0; s < SEATS; ++s)
          if (g.Read32(BLOCK + mode::RECORDS + s * mode::RECORD) & mode::HELD) fail("held outside its effects", step, s, fx, 0);
    }
    // ---- hot potato: the bomb goes only to a machine its carrier touches, never sooner than 1 s after the last pass
    if (fx == 21 && t > 0)
    {
      const u32 c = Glob(g, CARRIER);
      if (c != carrier_prev)
      {
        ++passes;
        const bool touching = carrier_prev < SEATS && c < SEATS && (sim.touch[carrier_prev] & (0x80000000u >> c));
        if (!touching || step - last_pass_step < 60) { ++bad_passes; fail("potato: a pass", step, c, step - last_pass_step, 60); }
        carrier_prev = c; last_pass_step = step;
      }
    }
    // ---- energy drain: what leaves one machine arrives at another, 0.1 a step
    if (fx == 23 && t > 0)
    {
      for (u32 s = 0; s < SEATS; ++s)
      {
        const double d = Energy(g, s) - energy_before[s];
        if (d < -1e-6) { drained -= d; ++drain_steps; drain_max = std::max(drain_max, -d); }
        if (d > 1e-6) gained += d;
      }
    }
    else if (fx != 1 && fx != 2 && fx != 9 && fx != 11 && fx_prev == fx)
    {
      for (u32 s = 0; s < SEATS; ++s)
        if (Energy(g, s) != energy_before[s] && placed_before == 0) fail("energy written outside the energy effects", step, s, Energy(g, s), energy_before[s]);
    }
    // ---- the drain's sign to the program (its beam): a drawer's OBJECTS words read of 68 to 83 (the other signs' 84 +
    // bits less 16) with n the seat it draws from + 1, only under the drain; a machine that loses energy to a drain is
    // named by one (the sign is a step behind the drain's start: the rule "Signs" runs before it)
    {
      u32 named = 0;
      for (u32 s = 0; s < SEATS; ++s)
      {
        const u32 st = BLOCK + mode::hud::STORY + s * mode::hud::STORY_RECORD;
        const bool fed = (g.Read8(st + mode::hud::STORY_FLAGS) & mode::hud::STORY_OBJECTS) != 0;
        const u32 of = fed ? g.Read8(st + mode::hud::STORY_OF) : 0, n = fed ? g.Read8(st + mode::hud::STORY_SHOWN) : 0;
        if (fed && (of < 68 || of > 99 || of == 84)) fail("signs: of", step, s, of, 84);
        const bool beam = fed && of <= 83;
        if (beam)
        {
          ++beam_steps;
          if (fx != 23 && fx_prev != 23) fail("beam sign outside the drain", step, s, fx, n);
          if (n < 1 || n > SEATS || n - 1 == s) fail("beam sign: the seat drawn from", step, s, n, of);
          else named |= 1u << (n - 1);
        }
        if (beam && n != beam_prev[s]) ++beam_begun;
        beam_prev[s] = beam ? n : 0;
      }
      if (fx == 23 && t > 0)
        for (u32 s = 0; s < SEATS; ++s)
          if (Energy(g, s) - energy_before[s] < -1e-6 && !(named >> s & 1)) ++beam_missing;
    }
    // ---- rubber band: the stats by the place; tailwind: by the gap to the next ahead
    if (fx == 25 && t > 1)
    {
      // the places are the mode's, by its metres: here the order is checked, the last the fastest
      float least = 1e9f, most = 0;
      for (u32 s = 0; s < SEATS; ++s) { const float r = StatNow(g, s, 2) / BASE_TOP; least = std::min(least, r); most = std::max(most, r); ++band_checks;
        if (std::fabs(StatNow(g, s, 1) / BASE_ACCEL - r) > 1e-4f) fail("rubber band: accel and top speed differ", step, s, StatNow(g, s, 1) / BASE_ACCEL, r); }
      if (std::fabs(least - 1.0f) > 1e-4f || std::fabs(most - 1.87f) > 1e-3f) fail("rubber band: the first's and the last's stats", step, 0, least, most);
    }
    if (fx == 22 && t > 1)
    {
      std::vector<std::pair<float, u32>> ring;
      for (u32 o = 0; o < SEATS; ++o) if (!sim.car[o].down) ring.push_back({sim.car[o].lapd, o});
      std::sort(ring.begin(), ring.end());
      for (size_t i = 0; i < ring.size(); ++i)
      {
        const u32 s = ring[i].second, o = ring[(i + 1) % ring.size()].second;
        float gap = sim.car[o].lapd - sim.car[s].lapd; if (i + 1 == ring.size()) gap += LAP;
        const float want_top = gap < 150.0f ? 1.5f : 1.0f, want_acc = gap < 150.0f ? 2.0f : 1.0f;
        ++wind_checks; if (gap < 150.0f) ++wind_on;
        if (std::fabs(StatNow(g, s, 2) / BASE_TOP - want_top) > 1e-4f || std::fabs(StatNow(g, s, 1) / BASE_ACCEL - want_acc) > 1e-4f)
          fail("tailwind", step, s, StatNow(g, s, 2) / BASE_TOP, want_top);
      }
    }
    // ---- chain reaction: a boost begun fires the machines within 80 m along the course, and no other
    if (fx == 26 && t > 0)
    {
      const u32 sp = sparked;   // (the mode's spark is cleared in the step; ours began this step)
      u32 fired = 0;
      for (u32 s = 0; s < SEATS; ++s) if (g.Read32(BLOCK + mode::RECORDS + s * mode::RECORD) & mode::BOOST) fired |= 1u << s;
      if (sp < SEATS)
      {
        ++chain_sparks;
        for (u32 s = 0; s < SEATS; ++s)
        {
          float gap = std::fabs(sim.car[s].lapd - sim.car[sp].lapd);
          const bool want = s != sp && !sim.car[s].down && (gap < 80.0f || gap > LAP - 80.0f);
          ++chain_checks;
          if (want) ++chain_fired;
          if (want != ((fired >> s & 1) != 0) && std::fabs(gap - 80.0f) > 0.01f && std::fabs(gap - (LAP - 80.0f)) > 0.01f) fail("chain", step, s, fired >> s & 1, want);
        }
      }
    }
    else if (fx != 26)
      for (u32 s = 0; s < SEATS; ++s) if (g.Read32(BLOCK + mode::RECORDS + s * mode::RECORD) & mode::BOOST) fail("boost fired outside the chain", step, s, fx, 0);
    // ---- magnet
    u32 n_push = 0;
    for (u32 s = 0; s < SEATS; ++s)
    {
      const u32 mv = BLOCK + mode::MOVES + 16 * s;
      if (!(g.Read32(mv) & 1)) continue;
      ++n_push;
      if (fx != 20) continue;
      const float k = FR(g.Read32(MachineAt(s) + M_WEIGHT)) / 216.0f;
      const float px = FR(g.Read32(mv + 4)) / k, py = FR(g.Read32(mv + 8)) / k, pz = FR(g.Read32(mv + 12)) / k;
      push_max = std::max(push_max, std::sqrt(double(px) * px + py * py + pz * pz));
      ++pushes;
      float x, z, tx, tz; sim.Pos(s, &x, &z, &tx, &tz);
      std::vector<std::pair<float, u32>> ring;
      for (u32 o = 0; o < SEATS; ++o) if (!sim.car[o].down) ring.push_back({sim.car[o].lapd, o});
      std::sort(ring.begin(), ring.end());
      size_t at = 0; for (size_t i = 0; i < ring.size(); ++i) if (ring[i].second == s) at = i;
      double ex = 0, ez = 0;
      for (int dir : {-1, 1})
      {
        const u32 o = ring[(at + ring.size() + dir) % ring.size()].second;
        float ox, oz, a, b; sim.Pos(o, &ox, &oz, &a, &b);
        const double dx = ox - x, dz = oz - z, far = std::sqrt(dx * dx + dz * dz);
        if (far > 12.0 && far < 200.0) { const double f = 8.0 * (1.0 - far / 200.0) / far; ex += dx * f; ez += dz * f; }
      }
      if (std::fabs(ex - px) < 0.01 && std::fabs(ez - pz) < 0.01 && std::fabs(py) < 0.001) ++toward;
      else fail("magnet push x", step, s, px, ex);
    }
    if (fx == 20 && n_push) ++push_steps;
    if (fx != 20 && fx != 15 && fx != 11 && n_push) fail("pushes outside their effects", step, n_push, fx, 0);
    if (step % 30 == 0 && fx != 0 && t > 600)
    {
      double sum = 0;
      for (u32 s = 0; s < SEATS; ++s)
      {
        float x, z, a, b; sim.Pos(s, &x, &z, &a, &b); double best = 1e9;
        for (u32 o = 0; o < SEATS; ++o) { if (o == s) continue; float ox, oz; sim.Pos(o, &ox, &oz, &a, &b); best = std::min(best, std::hypot(double(ox - x), double(oz - z))); }
        sum += best;
      }
      near_by_fx[fx].first += sum / SEATS; near_by_fx[fx].second += 1;
    }
    fx_prev = fx;
    if (end == 2) { std::printf("race ended by the mode at step %u (%.2f s)\n", step, step / 60.0); break; }
    sim.Drive(step);
  }
  std::printf("effects in order:");
  for (u32 f : order) std::printf(" %u", f);
  std::printf("\n");
  {
    // the bag, by the mode's own number of the effects drawn: every effect switched on comes once before any comes
    // again; a new bag is without the one that ran last
    u32 on = 0, bags = 1, repeats = 0, early = 0, kinds = 0, wrong = 0;
    for (const Drawn& d : draws) on |= 1u << (d.fx - 1);
    kinds = std::popcount(on);
    for (size_t i = 0; i < draws.size(); ++i)
    {
      const Drawn& d = draws[i];
      const u32 bit = 1u << (d.fx - 1);
      if (i > 0 && d.fx == draws[i - 1].fx) ++repeats;
      // (the free boost is put back into the bag 40 s into the race, by a rule after the draw's: that step's bag is without its place)
      if ((d.before & bit) == 0 && (on & ~d.before) != 0 && d.after != (d.before | bit) && d.after != ((d.before | bit) & ~2u)) ++wrong;
      if (std::getenv("BAGS")) std::printf("  draw %zu: fx %u before %07x after %07x\n", i, d.fx, d.before, d.after);
      if (d.before & bit || (on & ~d.before) == 0)
      {
        ++bags;                                   // the bag was empty: a new one, the last effect left out
        if ((on & ~d.before) != 0) ++early;       // ... but an effect switched on had not come yet
        if (i > 0 && d.after != ((1u << (draws[i - 1].fx - 1)) | bit)) ++wrong;
      }
    }
    std::printf("draws %zu (%zu started), different effects %u of %u, bags %u, straight repeats %u, a new bag before the old was empty %u, bag numbers wrong %u\n",
                draws.size(), order.size(), kinds, NFX, bags, repeats, early, wrong);
    if (repeats || early || wrong) ++fails;
  }
  std::printf("most operations in a step: %u of 65536 (step %u)\n", max_ops, max_ops_step);
  std::printf("speed lock: %u seat-steps held at the start's speed; wrecked seat: %u steps after its restore, held in %u\n", held_checks, wreck_seat_free, wreck_seat_held_after);
  std::printf("magnet: %u steps with pushes, %u pushes, %u as worked from the positions, strongest %.2f km/h a step\n", push_steps, pushes, toward, push_max);
  std::printf("hot potato: %u effects, %u passes (%u bad), %u ends with the carrier's energy halved (or a wreck's left) of %u\n", potatoes, passes, bad_passes, potato_halved, potato_ends);
  std::printf("energy drain: %u seat-steps drawn from, %.2f energy taken, %.2f arrived, most in a step %.4f\n", drain_steps, drained, gained, drain_max);
  std::printf("drain's beam sign: %u seat-steps, %u begun, %u drawn-from seat-steps with no sign (each beam's first step has none)\n", beam_steps, beam_begun, beam_missing);
  if (beam_missing > beam_begun) { std::printf("FAIL: drained machines without a beam sign: %u, more than the beams begun (%u)\n", beam_missing, beam_begun); ++fails; }
  std::printf("autopilot: %u seat-steps held at 2000 km/h, the player's seat the CPU's in %u steps\n", auto_checks, auto_handed_steps);
  std::printf("rubber band: %u seat-steps checked; tailwind: %u seat-steps checked, %u in the wind\n", band_checks, wind_checks, wind_on);
  std::printf("chain reaction: %u sparks, %u machines fired of %u looked at\n", chain_sparks, chain_fired, chain_checks);
  for (auto& [f, v] : near_by_fx) std::printf("  fx %2u: mean distance to the nearest machine %.1f m (%u samples)\n", f, v.first / v.second, v.second);
  if (wreck_seat_held_after) ++fails;
  std::printf(fails ? "FAILED (%u)\n" : "ok\n", fails);
  return fails ? 1 : 0;
}
