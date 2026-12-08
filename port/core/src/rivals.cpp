// The rivals drawn smoothly through rollbacks, the session's side: rivals.h.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "rivals.h"

#include "game_facts.h"
#include "net_internal.h"
#include "rivals_smooth.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace fzgx::net
{
extern std::unique_ptr<Session> s_session;

namespace
{
constexpr u32 SEATS = 30, RING = 128;
constexpr u32 BLOCK = game::MACHINE_SIZE;
// in a machine's block (the machine-state map, port/facts/machine-state.csv): its place, its place at the start of
// the step before, its drawn matrix, its up vector, its contact point, the frames since its start or restore, its
// speed, its second flags
constexpr u32 POS = game::MACHINE_POSITION_X, PREV = 0x88, DRAWN = 0x14C, UP = game::MACHINE_UP_X, CONTACT = 0x1D4,
              SINCE = game::MACHINE_SINCE, SPEED = game::MACHINE_SPEED, FLAGS2 = game::MACHINE_FLAGS2;
// the cameras (hfr.cpp, spectate.cpp WatchedPlaces): .bss 0xF68 the camera object (+0x48 its kind: 9 and 10 the TV
// cameras, whose record at .bss 0xF70 follows the racer at +8), .bss 0xF6C the chase cameras' records (+2 the racer)
constexpr u32 CAMERA_OBJECT = game::REL_BSS_AT + 0xF68, CAMERA_RECORDS = game::REL_BSS_AT + 0xF6C,
              TV_CAMERA = game::REL_BSS_AT + 0xF70;

// A machine as a step left it (the log's truth).
struct Seen
{
  bool valid = false;
  float pos[3]{}, prev[3]{}, drawn[12]{}, up[3]{}, contact[3]{};
  u32 flags = 0, flags2 = 0, since = 0;
  float speed = 0;
};
struct Entry
{
  u32 step = NEVER;
  u32 count = 0;
  std::array<Seen, SEATS> seat{};
};
using Ring = std::array<Entry, RING>;
// Every machine's place (its drawn translation) as a step began: the end of the step before, kept for the smoothing's
// corrections (the step last drawn, as a rollback's re-run or the worker's adopted run left it). Kept always in a race.
struct Places
{
  u32 step = NEVER;
  u32 count = 0;
  float p[SEATS][3]{};
};
using PlaceRing = std::array<Places, RING>;
constexpr u32 PLACE[3] = {0x158, 0x168, 0x178};

struct State
{
  std::string log_path;
  std::unique_ptr<File> log;
  bool log_failed = false, race_frame = false;
  std::unique_ptr<Ring> ring;  // (only with a log)
  std::array<std::unique_ptr<Ring>, 2> worker;
  PlaceRing places;                        // the game's own steps
  std::array<PlaceRing, 2> worker_places;  // the rollback worker's, per slot, copied over at an adoption
  u32 adoptions = 0;  // the worker's runs adopted (each a correction of the race)
  u32 logged_to = 0;
  u64 frames = 0, put_back = 0, left = 0;
} s_rivals;

float AsF(u32 w) { return std::bit_cast<float>(w); }
u32 Be(const u8* p) { return static_cast<u32>(p[0]) << 24 | static_cast<u32>(p[1]) << 16 | static_cast<u32>(p[2]) << 8 | p[3]; }
float BeF(const u8* p) { return AsF(Be(p)); }

void Capture(const Guest& g, Entry& e, u32 step)
{
  e.step = NEVER;
  const u32 machines = g.Read32(game::MACHINES_AT);
  const u32 count = std::min<u32>(g.Read8(game::MACHINE_COUNT_AT), SEATS);
  if (machines == 0 || count == 0 || g.Ram(machines, count * BLOCK) == nullptr)
    return;
  for (u32 i = 0; i < count; ++i)
  {
    const u8* b = g.Ram(machines + i * BLOCK, BLOCK);
    Seen& s = e.seat[i];
    for (int k = 0; k < 3; ++k)
    {
      s.pos[k] = BeF(b + POS + 4 * k);
      s.prev[k] = BeF(b + PREV + 4 * k);
      s.up[k] = BeF(b + UP + 4 * k);
      s.contact[k] = BeF(b + CONTACT + 4 * k);
    }
    for (int k = 0; k < 12; ++k)
      s.drawn[k] = BeF(b + DRAWN + 4 * k);
    s.flags = Be(b + game::MACHINE_FLAGS);
    s.flags2 = Be(b + FLAGS2);
    s.since = Be(b + SINCE);
    s.speed = BeF(b + SPEED);
    s.valid = true;
  }
  e.count = count;
  e.step = step;
}

void KeepPlaces(const Guest& g, Places& e, u32 step)
{
  e.step = NEVER;
  const u32 machines = g.Read32(game::MACHINES_AT);
  const u32 count = std::min<u32>(g.Read8(game::MACHINE_COUNT_AT), SEATS);
  if (machines == 0 || count == 0 || g.Ram(machines, count * BLOCK) == nullptr)
    return;
  for (u32 i = 0; i < count; ++i)
  {
    const u8* b = g.Ram(machines + i * BLOCK, BLOCK);
    for (int k = 0; k < 3; ++k)
      e.p[i][k] = BeF(b + PLACE[k]);
  }
  e.count = count;
  e.step = step;
}

bool Racing(const Guest& g)
{
  const u32 module = g.Read32(MODULE_POINTER);
  return module != 0 && g.Read16(module + PHASE) == 0x29;
}

// The racer the game's camera follows (SEATS: none found).
u32 Followed(const Guest& g)
{
  const u32 object = g.Read32(CAMERA_OBJECT);
  if (object != 0 && g.Ram(object + 0x48, 1) != nullptr)
  {
    const u8 kind = g.Read8(object + 0x48);
    const u32 tv = g.Read32(TV_CAMERA);
    if ((kind == 9 || kind == 10) && tv != 0 && g.Ram(tv + 8, 2) != nullptr)
      return g.Read16(tv + 8);
  }
  const u32 record = g.Read32(CAMERA_RECORDS);
  if (record == 0 || g.Ram(record + 2, 2) == nullptr)
    return SEATS;
  return g.Read16(record + 2);
}

File* Log()
{
  State& st = s_rivals;
  if (st.log_path.empty() || st.log_failed)
    return nullptr;
  if (!st.log)
  {
    st.log = std::make_unique<File>(st.log_path, "wb");
    if (!st.log->IsOpen())
    {
      Notice("fzgx: rivals' smoothing: the log {} could not be opened", st.log_path);
      st.log.reset();
      st.log_failed = true;
      return nullptr;
    }
    const u32 head[2] = {0x56525A46, 3};  // "FZRV", version
    st.log->WriteBytes(head, sizeof(head));
  }
  return st.log.get();
}

void Words(std::vector<u32>& out, const float* f, int n)
{
  for (int i = 0; i < n; ++i)
    out.push_back(std::bit_cast<u32>(f[i]));
}

void LogConfirmed(File& f, u32 confirmed)
{
  State& st = s_rivals;
  if (confirmed + 1 < st.logged_to)
    st.logged_to = 0;  // (a new race)
  std::vector<u32> w;
  for (u32 t = std::max(st.logged_to, confirmed >= RING ? confirmed - RING + 1 : 0); t <= confirmed; ++t)
  {
    const Entry& e = (*st.ring)[t % RING];
    if (e.step != t)
      continue;
    w.assign({0x43, t, e.count});
    for (u32 i = 0; i < e.count; ++i)
    {
      const Seen& s = e.seat[i];
      w.push_back(s.valid ? 1 : 0);
      Words(w, s.pos, 3), Words(w, s.prev, 3), Words(w, s.drawn, 12), Words(w, s.up, 3), Words(w, s.contact, 3);
      w.push_back(s.flags), w.push_back(s.flags2), w.push_back(s.since), w.push_back(std::bit_cast<u32>(s.speed));
      w.push_back(0);
    }
    f.WriteBytes(w.data(), w.size() * 4);
  }
  st.logged_to = confirmed + 1;
}

bool Logging() { return !s_rivals.log_path.empty() && !s_rivals.log_failed; }

void EnsureRings()
{
  State& st = s_rivals;
  if (st.ring)
    return;
  st.ring = std::make_unique<Ring>();
  st.worker = {std::make_unique<Ring>(), std::make_unique<Ring>()};
}
}  // namespace

void RivalsKeep(const Guest& g)
{
  if (!Racing(g))
    return;
  const u32 step = g.Read32(STEP);
  KeepPlaces(g, s_rivals.places[step % RING], step);
  if (!Logging())
    return;
  EnsureRings();
  Capture(g, (*s_rivals.ring)[step % RING], step);
}

void RivalsKeepOnWorker(const Guest& gw, int slot)
{
  State& st = s_rivals;
  if (slot < 0 || slot > 1 || !Racing(gw))
    return;
  const u32 step = gw.Read32(STEP);
  KeepPlaces(gw, st.worker_places[slot][step % RING], step);
  if (Logging() && st.ring)
    Capture(gw, (*st.worker[slot])[step % RING], step);
}

void RivalsAdopted(int slot, u32 from, u32 to)
{
  State& st = s_rivals;
  ++st.adoptions;
  if (slot < 0 || slot > 1)
    return;
  for (u32 t = to >= RING && from + RING <= to ? to - RING + 1 : from; t <= to; ++t)
  {
    const Places& p = st.worker_places[slot][t % RING];
    if (p.step == t)
      st.places[t % RING] = p;
    if (!Logging() || !st.ring)
      continue;
    const Entry& e = (*st.worker[slot])[t % RING];
    if (e.step == t)
      (*st.ring)[t % RING] = e;
  }
}

void RivalsSet(const std::string& log)
{
  s_rivals.log_path = log;
}

void RivalsFrame(bool race)
{
  s_rivals.race_frame = race;
}

void RivalsRestore(Guest& g)
{
  State& st = s_rivals;
  st.race_frame = false;
  const SmoothRestored r = SmoothRestore(g);
  st.put_back += r.put_back;
  st.left += r.left;
}

void RivalsDraw(Guest& g)
{
  State& st = s_rivals;
  SmoothFrame f;
  f.race = st.race_frame && s_session && g.Read32(RUNNING) != 0 && Racing(g);
  // the step last drawn, and its end as the race has it now (kept before the next step ran): the corrections
  const u32 last = g.Read32(layout::SMOOTH + SMOOTH_GLOBALS + SMOOTH_LAST_STEP);
  const Places* after = last + 1 != 0 ? &st.places[(last + 1) % RING] : nullptr;
  if (after != nullptr && after->step == last + 1)
  {
    f.after = after->p;
    f.after_count = after->count;
  }
  // (the log: each machine's place drawn from last frame and its history, before the draw writes this frame's)
  std::array<std::array<float, 3>, SEATS> before{};
  std::array<u8, SEATS> history{};
  if (f.race && Logging())
    for (u32 i = 0; i < SEATS; ++i)
    {
      const u32 entry = layout::SMOOTH + i * SMOOTH_ENTRY_SIZE;
      for (int k = 0; k < 3; ++k)
        before[i][k] = AsF(g.Read32(entry + SMOOTH_RACE + 4 * k));
      history[i] = g.Read8(entry + SMOOTH_HISTORY);
    }
  if (f.race)
  {
    const Session& s = *s_session;
    f.step = g.Read32(STEP);
    f.corrections = static_cast<u32>(s.rollbacks) + st.adoptions;
    f.logs = g.Read32(IMAGE_LOGS) != 0;
    f.local = g.Read32(SEAT_SLOT + 4);
    f.followed = Followed(g);
    ++st.frames;
  }
  SmoothDraw(g, f);
  File* log = f.race ? Log() : nullptr;
  if (log == nullptr)
    return;
  EnsureRings();
  const Session& s = *s_session;
  const u32 step = f.step;  // (the step running: its word counts on after its walk)
  const u32 confirmed = std::min(s.checked, step + 1);
  LogConfirmed(*log, confirmed);
  const u32 machines = g.Read32(game::MACHINES_AT);
  const u32 count = std::min<u32>(g.Read8(game::MACHINE_COUNT_AT), SEATS);
  if (machines == 0 || count == 0 || g.Ram(machines, count * BLOCK) == nullptr)
    return;
  const u32 ran = step - last;  // (the frame's steps: 0 = the after place is the machine's own now)
  std::vector<u32> w = {0x46, static_cast<u32>(st.frames), step, confirmed, f.corrections, f.local, f.followed, count};
  for (u32 i = 0; i < count; ++i)
  {
    const u32 m = machines + i * BLOCK, entry = layout::SMOOTH + i * SMOOTH_ENTRY_SIZE;
    const bool drawn = g.Read8(entry + SMOOTH_WRITTEN) != 0;
    float race[3], now[3], move[3], up[3];
    for (int k = 0; k < 3; ++k)
    {
      now[k] = AsF(g.Read32(m + DRAWN + 12 + 16 * k));
      race[k] = drawn ? AsF(g.Read32(entry + SMOOTH_RACE + 4 * k)) : now[k];
      move[k] = AsF(g.Read32(m + POS + 4 * k)) - AsF(g.Read32(m + PREV + 4 * k));
      up[k] = AsF(g.Read32(m + UP + 4 * k));
    }
    w.push_back(drawn ? 1 : 0);
    w.push_back(g.Read32(m + game::MACHINE_FLAGS));
    Words(w, race, 3), Words(w, now, 3), Words(w, move, 3), Words(w, up, 3);
    // version 3: whether the place after is known (1) and the seat had a frame before (2); the place drawn from, the
    // place after (the step last drawn, as the race has it now)
    const bool known = ran == 0 || (f.after != nullptr && i < f.after_count);
    const float* a = ran == 0 ? race : known ? f.after[i] : race;
    w.push_back((known ? 1u : 0u) | (history[i] != 0 ? 2u : 0u));
    Words(w, before[i].data(), 3), Words(w, a, 3);
  }
  log->WriteBytes(w.data(), w.size() * 4);
}

void RivalsSummary()
{
  State& st = s_rivals;
  if (st.frames == 0)
    return;
  Notice("fzgx: rivals' smoothing: {} race frames drawn, the race's places put back {}, left (memory moved on) {}, "
         "the worker's runs adopted {}",
         st.frames, st.put_back, st.left, st.adoptions);
  if (st.log)
    st.log->Flush();
  st.frames = st.put_back = st.left = 0;
}
}  // namespace fzgx::net
