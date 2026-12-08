// Rollback as its user sees it (rollback.h): the facade over the undo log (undo_log.cpp) and the state checksum
// (checksum.cpp).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "rollback.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <iterator>
#include <map>
#include <cstddef>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "undo_log.h"

namespace fzgx::net
{
namespace
{
// The mod's words a rollback's user reaches through Rollback (netframe.py, standin.py).
constexpr u32 RESIMULATING = CONTROL + 12;  // 1 while those run
constexpr u32 CHECKSUMS = layout::CHECKSUMS;
constexpr u32 INPUTS = layout::INPUTS;
constexpr int RECORD = 6;

// The tracked memory's shadow (Tracking::shadow, 18 MiB): the game's log is made again with each race's session, and its
// shadow was a fresh block of the C library's every time, freed at the session's end; glibc kept such blocks in its
// arenas (a freed big block also raises its threshold, so every later big block went there too), and the process grew
// for several races (mem-1: 150 -> 188 MiB over five lobby races on one course). One shadow's storage is kept for the process instead: a log given up gives it here,
// the next log's start takes it (the same size: its resize allocates nothing and zeroes it as a new one's). Never
// deleted (as the freer's); the lock is the moments' kind of namespace static.
std::mutex s_spare_mutex;
std::vector<u8>* s_spare_shadow = nullptr;

void TakeSpareShadow(std::vector<u8>& shadow)
{
  if (shadow.capacity() != 0)
    return;
  const std::lock_guard lock(s_spare_mutex);
  if (s_spare_shadow != nullptr)
    shadow.swap(*s_spare_shadow);
}
void GiveSpareShadow(std::vector<u8>& shadow)
{
  if (shadow.capacity() == 0)
    return;
  const std::lock_guard lock(s_spare_mutex);
  if (s_spare_shadow == nullptr)
    s_spare_shadow = new std::vector<u8>;
  if (s_spare_shadow->capacity() < shadow.capacity())
  {
    shadow.clear();
    s_spare_shadow->swap(shadow);  // (a smaller spare, if any, goes with the log)
  }
}

// Rollback::Moments per memory: every change of a memory to another moment than RestoreTo's, by any log. A few
// memories at most (the game's, the worker's, a test's); the worker's thread (S2) counts its own memory's.
std::mutex s_moments_mutex;
std::vector<std::pair<const Host*, u32>> s_moments;

u32& MomentsOf(const Host* memory)
{
  for (auto& [host, count] : s_moments)
  {
    if (host == memory)
      return count;
  }
  return s_moments.emplace_back(memory, 0).second;
}

// What a stopped log held (its entries, keys and packed units), moved out of it whole.
struct LetGoLog
{
  std::map<u32, Undo> undo;
  std::vector<Undo> letting_go;
  std::vector<Blocks> spare;
  std::map<u32, Key> keys;
  std::map<u32, PackedUnit> units;
  u64 bytes = 0;
};

// The process's freer: what stopped logs held, freed one log after the other on a thread of its own, so that no log's
// owner ever waits for it (a practice's log is ~0.5 GiB a lap; freeing 1.5 GiB of it on the game's thread held the
// frame at a practice's end 580 ms, 2026-11-19, and the menu's drive joining that free when its rewind was dropped
// held the course switch up to 2.2 s, 2026-11-20). A LetGoLog holds plain containers only (no pointer into its log), so
// it outlives its log and the next log of the same memory starts at once.
// - Memory: what waits to be freed is counted (`pending`); a log is queued beside others only while the sum stays
//   under FREEING_MOST, else its Stop waits for the queue to come under it first (said in the log). A log alone is
//   always queued: two big logs at once need a second big log built while the first is freed (0.4-0.7 s a GiB), and a
//   log grows ~8 MiB a second (the menu drive's 30 machines), so the bound is the biggest log plus a little.
// - Shutdown: the freer and its thread are never destroyed (a namespace pointer, made at the first big Stop); what
//   is still queued at the process's end is left to the system, which takes the memory back whole. No exit-time code
//   reads it.
constexpr u64 FREEING_MOST = 2ull << 30;
struct Freer
{
  std::mutex mutex;
  std::condition_variable wake, freed;
  std::deque<std::unique_ptr<LetGoLog>> queue;
  u64 pending = 0;  // the bytes queued and being freed
  // its thread did not start (StartApart false; tests: Rollback::TestThreadless): a stopped log is freed where it
  // stops, as before the freer (a frame held), never queued for a thread that is not there
  std::atomic<bool> threadless{false};

  void Run()
  {
    std::unique_lock lock(mutex);
    for (;;)
    {
      wake.wait(lock, [this] { return !queue.empty(); });
      std::unique_ptr<LetGoLog> held = std::move(queue.front());
      queue.pop_front();
      const u64 bytes = held->bytes;
      lock.unlock();
      held.reset();
      lock.lock();
      pending -= bytes;
      freed.notify_all();
    }
  }
};
std::mutex s_freer_mutex;
Freer* s_freer = nullptr;  // never deleted (above)

Freer& TheFreer()
{
  const std::lock_guard lock(s_freer_mutex);
  if (s_freer == nullptr)
  {
    s_freer = new Freer;
    if (!StartApart([f = s_freer] { f->Run(); }))
    {
      s_freer->threadless = true;
      Warn("fzgx: undo log: the freer's thread did not start: a stopped log is freed where it stops");
    }
  }
  return *s_freer;
}

// `held` freed apart, when it is big enough to cost a frame (FREE_APART); a small one here
void LetGo(std::unique_ptr<LetGoLog> held)
{
  constexpr u64 FREE_APART = 64ull << 20;
  if (held->bytes < FREE_APART)
    return;
  Freer& f = TheFreer();
  if (f.threadless)
    return;  // (freed here, as a small one)
  std::unique_lock lock(f.mutex);
  if (f.pending > 0 && f.pending + held->bytes > FREEING_MOST)
  {
    const auto began = std::chrono::steady_clock::now();
    const u64 before = f.pending;
    f.freed.wait(lock, [&] { return f.pending == 0 || f.pending + held->bytes <= FREEING_MOST; });
    Notice("fzgx: undo log: a stopped log of {:.0f} MiB waited {:.0f} ms for the freer ({:.0f} MiB were being freed)",
           static_cast<double>(held->bytes) / (1 << 20),
           std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(),
           static_cast<double>(before) / (1 << 20));
  }
  f.pending += held->bytes;
  f.queue.push_back(std::move(held));
  f.wake.notify_one();
}
}  // namespace

std::size_t Rollback::Freeing()
{
  const std::lock_guard lock(s_freer_mutex);
  if (s_freer == nullptr)
    return 0;
  const std::lock_guard freer_lock(s_freer->mutex);
  return static_cast<std::size_t>(s_freer->pending);
}

void Rollback::WaitFreed()
{
  Freer* f = nullptr;
  {
    const std::lock_guard lock(s_freer_mutex);
    f = s_freer;
  }
  if (f == nullptr)
    return;
  std::unique_lock lock(f->mutex);
  f->freed.wait(lock, [f] { return f->pending == 0; });
}

struct Rollback::Impl : Tracking
{
  // What the log holds, moved out whole for the freer (Stop, ~Rollback): O(1) here, the counts left to the caller
  std::unique_ptr<LetGoLog> TakeHeld()
  {
    auto held = std::make_unique<LetGoLog>();
    held->bytes = undo_bytes + letting_go_bytes + spare_bytes + key_bytes + packed_bytes;
    held->undo.swap(undo);
    held->letting_go.swap(letting_go);
    held->spare.swap(spare);
    held->keys.swap(keys);
    held->units.swap(units);
    return held;
  }
  // the memory `g` became another moment: this log's count when it is its own, and the memory's
  void Moved(const Guest& g)
  {
    if (&g.GetHost() == home)
      ++moments;
    const std::lock_guard lock(s_moments_mutex);
    ++MomentsOf(&g.GetHost());
  }
};

u32 Rollback::Moments() const
{
  return m->moments;
}

u32 Rollback::Moments(const Host& memory)
{
  const std::lock_guard lock(s_moments_mutex);
  return MomentsOf(&memory);
}


Rollback::Rollback(bool tells) : m(std::make_unique<Impl>())
{
  m->tells = tells;
}
Rollback::~Rollback()
{
  // (never waits for the freer: what this log handed it is its own; what the log still holds, a log dropped while
  // active, goes there too)
  TakeOffGuard(*m);
  ForgetPutBack(m.get());
  BehindClose(*m);
  LetGo(m->TakeHeld());
  GiveSpareShadow(m->shadow);
}

void Rollback::OwnMemory(int guard)
{
  m->tells = false;
  m->guard_id = guard;
  m->learn_steps = 0;
  m->scan_threads = 1;
}

bool Rollback::Active() const
{
  return m->tracking;
}

void Rollback::Start(Guest& g)
{
  m->home = &g.GetHost();
  m->Moved(g);
  ++m->starts;
  BehindStop(*m);
  TakeSpareShadow(m->shadow);
  StartTracking(g, *m);
}

u32 Rollback::Starts() const
{
  return m->starts;
}

void Rollback::Stop()
{
  if (m->home != nullptr)
  {
    ++m->moments;
    const std::lock_guard lock(s_moments_mutex);
    ++MomentsOf(m->home);
  }
  if (m->tracking)
    ReportWatched(*m);
  TakeOffGuard(*m);
  m->tracking = false;
  BehindStop(*m);  // (the units with the packer forgotten: their results are let go there)
  // what the log held goes to the process's freer whole (its containers moved out; nothing else reads them)
  LetGo(m->TakeHeld());
  DropAfter(*m, 0);
  m->letting_go_bytes = 0;
  m->spare_bytes = 0;
  ForgetPutBack(m.get());
  m->undo_bytes = 0;
  m->key_bytes = 0;
  m->hot.clear();
  m->packed_bytes = m->packed_content = 0;
  m->last_plain = Undo{};
  m->last_plain_step = 0xFFFFFFFE;
}

std::size_t Rollback::TrackedBytes() const
{
  return m->tracking ? m->shadow.size() + m->scratch_shadow.size() : 0;
}

void Rollback::SaveStep(Guest& g, u32 t, bool frame_step)
{
  PreStep(g, *m, t, frame_step);
  BehindStep(g.GetHost(), *m, t);
}

void Rollback::PackBehind(u32 window)
{
  BehindOn(*m, window);
}

bool Rollback::Fetch(Guest& g, u32 from, u32 to)
{
  return BehindReady(g.GetHost(), *m, from, to, true);
}

Rollback::Behind Rollback::BehindCounts() const
{
  const Tracking& s = *m;
  Behind b;
  b.packed = static_cast<std::size_t>(s.packed_bytes);
  b.flying = static_cast<std::size_t>(s.flight_bytes);
  b.units = static_cast<u32>(s.units.size());
  b.flights = static_cast<u32>(s.flights.size());
  b.packs = s.behind_packs, b.unpacks = s.behind_unpacks, b.asked = s.behind_asked, b.let_go = s.behind_let_go;
  b.not_ready = s.behind_not_ready, b.sync_unpacks = s.behind_sync_unpacks, b.waits = s.behind_waits;
  b.wait_ms = s.behind_wait_ms, b.pack_ms = s.behind_pack_us / 1000, b.unpack_ms = s.behind_unpack_us / 1000;
  return b;
}

void Rollback::SettleBehind()
{
  BehindSettle(*m);
}

void Rollback::Packers(bool on)
{
  PackerOn(on);
}

void Rollback::TestThreadless(bool on)
{
  PackerThreadless(on);
  TheFreer().threadless = on;
}

void Rollback::SaveAgain(u32 t)
{
  m->save_again = t;
}

void Rollback::Final(u32 step)
{
  FZGX_TIME(Final);
  for (auto it = m->undo.begin(); it != m->undo.end() && it->first < step;)
    it = EraseEntry(*m, it);
  DropAfter(*m, 0xFFFFFFFF, step);
  m->final_below = std::max(m->final_below, step);
  BehindFinal(*m, step);
}

u32 Rollback::Oldest() const
{
  return std::max(m->first_step, m->final_below);
}

std::size_t Rollback::LogBytes() const
{
  return static_cast<std::size_t>(m->undo_bytes + m->letting_go_bytes) + m->spare_bytes;
}

void Rollback::Keep(const Guest& g, Moment* moment) const
{
  moment->ram.resize(m->shadow.size());
  g.CopyFrom(moment->ram.data(), m->region, moment->ram.size());
  moment->scratch.clear();
  if (const u8* scratch = m->scratch_shadow.empty() ? nullptr : g.GetHost().Scratch(); scratch != nullptr)
    moment->scratch.assign(scratch, scratch + m->scratch_shadow.size());
  g.CopyFrom(moment->rng, DOL_RNG, 4);
}

void Rollback::Exchange(Guest& g, const Rollback& other, Moment* moment, bool copy)
{
  m->Moved(g);
  m->all_dirty = true;
  ExchangeMoment(g, *m, *other.m, *moment, copy);
}

void Rollback::TakePresent(Guest& g, const Rollback& other, const Guest& theirs)
{
  m->Moved(g);
  m->all_dirty = true;
  CopyPresent(g, *m, *other.m, theirs);
}

void Rollback::Apply(Guest& g, u32 from, u32 t) const
{
  m->Moved(g);
  if (&g.GetHost() == m->home)
    m->all_dirty = true;
  ApplyEntries(g, *m, from, t);
}

void Rollback::Adopt(Guest& g, const Rollback& other, u32 step, const std::vector<u32>* also)
{
  m->Moved(g);
  AdoptMemory(g, *m, other.m->watched, step, also);
}

std::shared_ptr<const Rollback::Taken> Rollback::Take(u32 from, u32 t) const
{
  auto taken = std::make_shared<Taken>();
  taken->home = m->home;
  taken->region = m->region;
  taken->size = m->shadow.size();
  taken->scratch = !m->scratch_shadow.empty();
  taken->kept = m->kept;
  taken->log = m.get();
  for (u32 k = from; k-- > t;)
  {
    if (const auto it = m->undo.find(k); it != m->undo.end())
    {
      taken->entries.push_back(&it->second);
      taken->ids.emplace_back(k, it->second.serial);
    }
  }
  taken->watched = m->watched;
  return taken;
}

bool Rollback::Stands(const Taken& taken)
{
  // every entry taken is still in its log, the same node, not written since (the log's thread only)
  for (std::size_t k = 0; k < taken.ids.size(); ++k)
  {
    const auto it = taken.log->undo.find(taken.ids[k].first);
    if (it == taken.log->undo.end() || &it->second != taken.entries[k] || it->second.serial != taken.ids[k].second)
      return false;
  }
  return true;
}

void Rollback::Apply(Guest& g, const Taken& taken)
{
  if (&g.GetHost() == taken.home)
    return;  // (onto another memory only: the log's own would need its dirty pages named, as Apply does)
  {
    const std::lock_guard lock(s_moments_mutex);  // (as Moved: the memory's moments)
    ++MomentsOf(&g.GetHost());
  }
  ApplyTaken(g, taken);
}

void Rollback::Adopt(Guest& g, const Taken& other, u32 step, const std::vector<u32>* also)
{
  m->Moved(g);
  AdoptMemory(g, *m, other.watched, step, also);
}

void Rollback::KeepAfter(bool keep)
{
  m->keep_after = keep;
  if (!keep)
    DropAfter(*m, 0);
}

bool Rollback::Forward(Guest& g, u32 from, u32 to, std::vector<u32>* pages) const
{
  if (pages != nullptr)
    pages->clear();
  if (!ForwardAfter(g, *m, from, to, pages))
    return false;
  m->Moved(g);
  if (&g.GetHost() == m->home)
    m->all_dirty = true;
  return true;
}

void Rollback::KeepWatching()
{
  m->keep_watching = true;
}

void Rollback::Discard(Guest& g)
{
  m->Moved(g);
  m->all_dirty = true;
  DiscardChanges(g, *m);
}

Rollback::Held Rollback::Holds() const
{
  Held held;
  for (const auto& [step, entry] : m->undo)
  {
    const std::size_t blocks = entry.blocks.size() + entry.scratch.size();
    ++held.steps;
    held.blocks += blocks;
    held.content += blocks * 32;
    // (a map's node: three pointers and a colour beside the key and the entry; an allocation's own header, 16)
    held.allocated += EntryBytes(entry) + sizeof(entry) + 48 + 32;
  }
  return held;
}

void Rollback::PackStep(Guest& g, u32 step)
{
  fzgx::net::PackStep(g.GetHost(), *m, step);
}

bool Rollback::Ready(Guest& g, u32 from, u32 to)
{
  return EnsureEntries(g.GetHost(), *m, from, to);
}

std::size_t Rollback::DropFarthest(u32 step, u32 near)
{
  return DropFarthestUnit(*m, step, near);
}

std::size_t Rollback::DropFarKey(u32 step, u32 near, u32 first, u32 keep_every)
{
  return DropFarthestKey(*m, step, near, first, keep_every);
}

Rollback::Packed Rollback::PackedUnits() const
{
  Packed p;
  p.bytes = static_cast<std::size_t>(m->packed_bytes);
  p.content = static_cast<std::size_t>(m->packed_content);
  for (const auto& [first, unit] : m->units)
    p.units += unit.dropped ? 0 : 1;
  p.hot = static_cast<u32>(m->hot.size());
  p.dropped = m->dropped;
  p.keys_dropped = m->keys_dropped;
  p.packs = m->packs;
  p.unpacks = m->unpacks;
  p.pack_us = m->pack_us;
  p.unpack_us = m->unpack_us;
  return p;
}

u32 Rollback::KeyBelow(u32 step) const
{
  auto it = m->keys.upper_bound(step);
  return it == m->keys.begin() ? 0xFFFFFFFF : (--it)->first;
}

void Rollback::KeepKey(const Guest& g, u32 step, const Moment& base)
{
  KeepAKey(g, *m, step, base);
}

u32 Rollback::KeyAbove(u32 step) const
{
  const auto it = m->keys.lower_bound(step);
  return it == m->keys.end() ? 0xFFFFFFFF : it->first;
}

void Rollback::TakeKey(Guest& g, const Rollback& other, u32 key, const Moment& base) const
{
  m->Moved(g);
  m->all_dirty = true;
  if (const auto it = m->keys.find(key); it != m->keys.end())
    TakeAKey(g, *m, *other.m, it->second, base);
}

void Rollback::Rebase(Guest& g, u32 step, bool keep_below)
{
  m->Moved(g);
  m->all_dirty = true;
  RebaseMemory(g, *m, step, keep_below);
  BehindCut(*m, step, keep_below);
}

void Rollback::DropKey(u32 step)
{
  DropAKey(*m, step);
}

std::size_t Rollback::KeyBytes() const
{
  return static_cast<std::size_t>(m->key_bytes);
}

bool Rollback::RestoreTo(Guest& g, u32 from, u32 t)
{
  // (packing behind: the entries back first; nothing for any other log) a packed unit that would not unpack: the log
  // no longer reaches t, and the memory goes back to the oldest step it holds whole, never to a part of t
  const bool reached = BehindMustHave(g.GetHost(), *m, from, t);
  const u32 to = reached ? t : std::min(from, Oldest());
  if (!reached)
    Warn("fzgx: undo log: a restore to step {} from {}: the log holds steps from {} on: the memory goes back to step {}",
         t, from, Oldest(), to);
  Restore(g, *m, from, to);
  g.Write32(STEP, to);
  return reached;
}

namespace
{
// The stood steps' ledger (Rollback::StandRow): a byte a step, 1 when the row last written for it stands it, and the
// count of stood steps before each step, made again from the lowest step changed. One race at a time: a row of step
// 0 starts it again (every race's first row).
struct StandLedger
{
  std::vector<u8> stood;
  std::vector<u32> before{0};  // before[t]: the stood steps below t, valid up to `valid`
  u32 valid = 0;
  void Note(u32 t, bool stands)
  {
    if (t == 0)
      stood.clear(), valid = 0;
    if (t >= stood.size())
      stood.resize(static_cast<std::size_t>(t) + 1, 0);
    if (stood[t] != (stands ? 1 : 0))
    {
      stood[t] = stands ? 1 : 0;
      valid = std::min(valid, t);
    }
  }
  u32 Before(u32 t)
  {
    const u32 n = static_cast<u32>(stood.size());
    const u32 upto = std::min(t, n);
    if (before.size() < static_cast<std::size_t>(n) + 1)
      before.resize(static_cast<std::size_t>(n) + 1, 0);
    for (; valid < upto; ++valid)
      before[valid + 1] = before[valid] + stood[valid];
    return before[upto];  // (steps past the ledger's end stood none)
  }
};
StandLedger s_stand;
}  // namespace

void Rollback::WriteInputs(Guest& g, u32 t, const std::vector<int>& seats, const u8* records)
{
  for (std::size_t j = 0; j < seats.size(); ++j)
    g.CopyTo(INPUTS + ((t & 1023) * 30 + static_cast<u32>(seats[j])) * 8, records + j * RECORD, RECORD);
}

void Rollback::UseInputs(Guest& g, u32 t, const std::vector<int>& seats, const u8* records)
{
  bool stands = false;
  for (std::size_t j = 0; j < seats.size(); ++j)
  {
    g.CopyTo(INPUTS + ((t & 1023) * 30 + static_cast<u32>(seats[j])) * 8, records + j * RECORD, RECORD);
    stands = stands || StandRow(records + j * RECORD);
  }
  if (StandsOn(g))
    s_stand.Note(t, stands);
}

bool Rollback::RowStands(const std::vector<int>& seats, const u8* records)
{
  for (std::size_t j = 0; j < seats.size(); ++j)
    if (StandRow(records + j * RECORD))
      return true;
  return false;
}

void Rollback::NoteRow(const Guest& g, u32 t, const std::vector<int>& seats, const u8* records)
{
  if (StandsOn(g))
    s_stand.Note(t, RowStands(seats, records));
}

bool Rollback::StandsOn(const Guest& g)
{
  return g.Read32(layout::RACE + layout::RACE_STANDS) != 0;
}

u32 Rollback::StoodBefore(u32 t)
{
  return s_stand.Before(t);
}

void Rollback::WriteStood(Guest& g)
{
  if (StandsOn(g))
    g.Write32(layout::STOOD_STEPS, s_stand.Before(g.Read32(STEP)));
}

void Rollback::UsedInputs(const Guest& g, u32 t, const std::vector<int>& seats, u8* records)
{
  for (std::size_t j = 0; j < seats.size(); ++j)
    g.CopyFrom(records + j * RECORD, INPUTS + ((t & 1023) * 30 + static_cast<u32>(seats[j])) * 8, RECORD);
}

void Rollback::Resimulate(Guest& g, u32 steps)
{
  g.Write32(layout::EXTRA_STEPS_AT, steps);  // (the facts table's: steps the frame routine runs after the first)
}

bool Rollback::Resimulating(const Guest& g)
{
  return g.Read32(RESIMULATING) != 0;
}

u32 Rollback::Step(const Guest& g)
{
  return g.Read32(STEP);
}

u32 Rollback::Checksum(Guest& g)
{
  return StateChecksum(g, g.Read32(MODULE_POINTER));
}

void Rollback::KeepChecksum(Guest& g, u32 step, u32 value)
{
  g.Write32(CHECKSUMS + (step & 1023) * 4, value);
}

u32 Rollback::KeptChecksum(const Guest& g, u32 step)
{
  return g.Read32(CHECKSUMS + (step & 1023) * 4);
}

void Rollback::TakeOver(Guest& g, Rollback& worker, const Guest& gw, u32 from, u32 to, const std::vector<u32>* keep)
{
  TakeOverMoment(g, *m, *worker.m, gw, from, to, keep);
  // the checksums and the rows the worker's steps ran with (at most the rings' 1024 steps)
  for (u32 k = std::max(from, to > 1024 ? to - 1024 : 0); k < to; ++k)
  {
    u8 bytes[30 * 8];
    gw.CopyFrom(bytes, CHECKSUMS + (k & 1023) * 4, 4);
    g.CopyTo(CHECKSUMS + (k & 1023) * 4, bytes, 4);
    gw.CopyFrom(bytes, INPUTS + (k & 1023) * 30 * 8, sizeof(bytes));
    g.CopyTo(INPUTS + (k & 1023) * 30 * 8, bytes, sizeof(bytes));
  }
}

std::vector<u32> Rollback::TakeDirty()
{
  std::vector<u32> pages;
  const Tracking& s = *m;
  for (u32 page = 0; page < s.dirty.size(); ++page)
  {
    if (s.all_dirty || s.dirty[page] || s.untracked[page] || s.exact[page])
      pages.push_back(page * PAGE);
  }
  std::fill(m->dirty.begin(), m->dirty.end(), u8{0});
  m->all_dirty = false;
  return pages;
}

u32 Rollback::Region() const
{
  return m->tracking ? m->region : 0;
}

// A word (its offset in the region) in one of the kept parts a restore leaves as they are.
static bool InKept(const std::vector<std::pair<u32, u32>>& kept, u32 off)
{
  for (const auto& [at, len] : kept)
    if (off + 4 > at && off < at + len)
      return true;
  return false;
}

u32 Rollback::Compare(const Guest& g, const Guest& other, std::vector<u32>* words, std::size_t most,
                      const std::vector<u32>* ignore) const
{
  const auto ignored = [ignore](u32 address) {
    return ignore != nullptr && std::binary_search(ignore->begin(), ignore->end(), address);
  };
  const Tracking& s = *m;
  if (!s.tracking)
    return 0;
  u32 count = 0;
  const auto note = [&](u32 address) {
    if (words != nullptr && words->size() < most)
      words->push_back(address);
    ++count;
  };
  const u8* a = g.Ram(s.region, s.shadow.size());
  const u8* b = other.Ram(s.region, s.shadow.size());
  for (u32 page = 0; a != nullptr && b != nullptr && page < s.shadow.size() / PAGE; ++page)
  {
    const u32 off = page * PAGE;
    if (s.untracked[page] || std::memcmp(a + off, b + off, PAGE) == 0)
      continue;
    for (u32 w = off; w < off + PAGE; w += 4)
    {
      if (std::memcmp(a + w, b + w, 4) != 0 && !InKept(s.kept, w) && !ignored(s.region + w))
        note(s.region + w);
    }
  }
  const u8* ca = s.scratch_shadow.empty() ? nullptr : g.GetHost().Scratch();
  const u8* cb = s.scratch_shadow.empty() ? nullptr : other.GetHost().Scratch();
  for (u32 w = 0; ca != nullptr && cb != nullptr && w + 4 <= s.scratch_shadow.size(); w += 4)
  {
    if ((w < SCRATCH_KEPT || w >= SCRATCH_KEPT_END) && std::memcmp(ca + w, cb + w, 4) != 0 && !ignored(0xE0000000u + w))
      note(0xE0000000u + w);
  }
  if (g.Read32(DOL_RNG) != other.Read32(DOL_RNG))
    note(DOL_RNG);
  return count;
}

u32 Rollback::CompareMoments(const Guest& g, const Rollback& other, const Guest& other_memory, u32 from, u32 to,
                             const std::vector<u32>* ignore, std::vector<std::string>* where) const
{
  const Tracking &x = *m, &y = *other.m;
  const u8* mx = g.Ram(x.region, x.shadow.size());
  const u8* my = other_memory.Ram(x.region, x.shadow.size());
  const u8* cx = x.scratch_shadow.empty() ? nullptr : g.GetHost().Scratch();
  const u8* cy = y.scratch_shadow.empty() ? nullptr : other_memory.GetHost().Scratch();
  if (mx == nullptr || my == nullptr || x.region != y.region)
    return to;
  // every block either log names in those steps (memory and locked cache apart), with its content in each now
  std::map<u32, std::pair<std::array<u8, 32>, std::array<u8, 32>>> blocks, cache;
  for (const Tracking* t : {&x, &y})
  {
    for (u32 k = from; k < to; ++k)
    {
      const auto it = t->undo.find(k);
      if (it == t->undo.end())
        continue;
      for (const auto& block : it->second.blocks)
        blocks.try_emplace(block.first);
      for (const auto& block : it->second.scratch)
        cache.try_emplace(block.first);
    }
  }
  for (auto& [off, pair] : blocks)
  {
    std::memcpy(pair.first.data(), mx + off, 32);
    std::memcpy(pair.second.data(), my + off, 32);
  }
  for (auto& [off, pair] : cache)
  {
    if (cx != nullptr)
      std::memcpy(pair.first.data(), cx + off, 32);
    if (cy != nullptr)
      std::memcpy(pair.second.data(), cy + off, 32);
  }
  // what a restore leaves: untracked pages and the kept parts
  for (auto it = blocks.begin(); it != blocks.end();)
    it = x.untracked[it->first / PAGE] ? blocks.erase(it) : std::next(it);
  u32 rx = g.Read32(DOL_RNG), ry = other_memory.Read32(DOL_RNG);
  // (with `where`, every difference is named, up to 8 words)
  const auto same = [&]() {
    bool all = true;
    const auto differ = [&](std::string text) {
      all = false;
      if (where != nullptr && where->size() < 10)
        where->push_back(std::move(text));
      return where == nullptr;
    };
    for (const auto& [off, pair] : blocks)
    {
      if (pair.first == pair.second)
        continue;
      for (u32 w = 0; w < 32; w += 4)
      {
        if (std::memcmp(pair.first.data() + w, pair.second.data() + w, 4) != 0 && !InKept(x.kept, off + w) &&
            !(ignore != nullptr && std::binary_search(ignore->begin(), ignore->end(), x.region + off + w)) &&
            differ(std::format("{:08x} ({:02x}{:02x}{:02x}{:02x} here, {:02x}{:02x}{:02x}{:02x} there)", x.region + off + w,
                               pair.first[w], pair.first[w + 1], pair.first[w + 2], pair.first[w + 3], pair.second[w],
                               pair.second[w + 1], pair.second[w + 2], pair.second[w + 3])))
          return false;
      }
    }
    for (const auto& [off, pair] : cache)
    {
      if (off >= SCRATCH_KEPT && off < SCRATCH_KEPT_END)
        continue;
      for (u32 w = 0; w < 32 && pair.first != pair.second; w += 4)
      {
        if (std::memcmp(pair.first.data() + w, pair.second.data() + w, 4) != 0 &&
            !(ignore != nullptr && std::binary_search(ignore->begin(), ignore->end(), 0xE0000000u + off + w)) &&
            differ(std::format("the locked cache +{:x}", off + w)))
          return false;
      }
    }
    if (rx != ry && differ(std::format("the generator word ({:08x} here, {:08x} there)", rx, ry)))
      return false;
    return all;
  };
  // a step's entry onto the copies, as a restore goes through it: from its last block to its first
  const auto back = [&](const Tracking& t, u32 k, bool first) {
    const auto it = t.undo.find(k);
    if (it == t.undo.end())
      return;
    for (auto b = it->second.blocks.rbegin(); b != it->second.blocks.rend(); ++b)
    {
      if (x.untracked[b->first / PAGE])
        continue;
      auto& pair = blocks[b->first];
      (first ? pair.first : pair.second) = b->second;
    }
    for (auto b = it->second.scratch.rbegin(); b != it->second.scratch.rend(); ++b)
    {
      auto& pair = cache[b->first];
      (first ? pair.first : pair.second) = b->second;
    }
    if (it->second.has_rng)
    {
      u32 v = 0;
      for (u8 byte : it->second.rng)
        v = v << 8 | byte;
      (first ? rx : ry) = v;
    }
  };
  if (!same())
    return to;
  u32 highest = 0xFFFFFFFF, lowest = 0xFFFFFFFF, moments = 0;
  for (u32 k = to; k-- > from;)
  {
    back(x, k, true);
    back(y, k, false);
    std::vector<std::string>* named = where;
    if (where != nullptr && highest != 0xFFFFFFFF)
      where = nullptr;  // (only the highest's words are named)
    const bool equal = same();
    where = named;
    if (!equal)
    {
      if (where == nullptr)
        return k;
      if (highest == 0xFFFFFFFF)
        highest = k;
      lowest = k;
      ++moments;
    }
  }
  if (where != nullptr && highest != 0xFFFFFFFF)
    where->push_back(std::format("(moments differing: {}, the lowest before step {})", moments, lowest));
  return highest;
}

u32 Rollback::LatePages() const
{
  return m->late_pages;
}

u32 Rollback::WatchedPages() const
{
  return static_cast<u32>(m->watched_list.size());
}

Work Rollback::TakeWork()
{
  Work work;
  work.track_us = m->track_us;
  work.restore_us = m->restore_us;
  work.blocks = m->blocks_logged;
  work.watched_pages = static_cast<u32>(m->watched_list.size());
  work.late_pages = m->late_pages;
  m->track_us = m->restore_us = 0;
  m->blocks_logged = 0;
  return work;
}
}  // namespace fzgx::net
