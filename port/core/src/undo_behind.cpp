// Packing behind (Rollback::PackBehind): the undo log's older units packed on a thread of the process's own, the
// packer, so that a log's memory grows by its packed size and not by its plain one past a window of recent steps,
// and unpacked there again ahead of a rewind that goes back past that window. The log's own thread (the game's) does
// no packing and waits for nothing: what it sends and takes goes by try_lock, and a lock it does not get is tried
// again at the next step.
//
// - The pack: once a unit of UNIT steps lies wholly below the window (Tracking::behind_window steps below the step
//   saved last) and one unit more, its entries are moved out of the log's map (no copy) into a job, packed there as
//   the replay scrubber packs its units (undo_pack.cpp PackEntries: each step XORed with the step before, then zstd
//   with the step before's bytes as its prefix, the host's packer) and their lists freed there. The packed unit comes
//   back and joins Tracking::units. While with the packer the unit is a Flight.
// - The way back: every packed unit inside the window is unpacked there again (the refill, one at a time, the
//   nearest to the window's top first: a rewind going back finds the units below it unpacked before it reaches
//   them), and a move asks for the units it needs (Rollback::Fetch, ahead of the refill). The entries come back into
//   the map as they were, block for block (lossless: the scrubber's format, tests in test_rollback.cpp).
// - What a jump or the final steps drop (BehindCut, BehindFinal) goes to the packer to be freed, a few units at a
//   time between its other jobs; a unit with the packer is forgotten (its ticket dropped), and its result, when it
//   comes, is let go there too. A unit cut by a jump keeps its steps below the cut (PackedUnit::end, Flight::end).
// - The safety net: a restore through a unit that is not back (no Fetch asked first, or not waited for) unpacks it
//   on the log's thread, or waits for the packer, and says so ("unpacked on the game's thread"). The practice never
//   takes it: its moves ask first and show the moment they are at until the entries are there.
// - A unit that would not unpack (never seen: the bytes are lossless): the log no longer reaches below its end, and
//   holds nothing below it (LoseBelow, as a Final); a restore asked for below it goes to the oldest step the log holds
//   whole and says so (Rollback::RestoreTo false), never to a part of the moment asked for.
// - Lifetimes: the packer and its thread are never destroyed (a namespace pointer: what is queued at the process's end
//   is left to the system, as the freer's, rollback.cpp). A log's line (BehindLine) is shared by the log and its jobs:
//   a log gone (~Rollback, BehindClose) closes it, and the packer frees its jobs' bytes without packing them. The
//   host's packer is called under the packer's host lock, which the process's end takes once to turn the packer off
//   (PackerOn, fzgx::ProcessEnd; on again at fzgx::Init): no call into the host after the host has stopped (its host
//   object may go at the process's end). A unit sent meanwhile comes back as it went. A core's Shutdown leaves it on:
//   the host goes on (port/native's menu drive after a race of the menu's).
// - Nothing here touches the guest's memory, the page guard or the put-back ranges: only entries the log moved out and
//   bytes it handed over.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "undo_log.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "internal.h"

namespace fzgx::net
{
namespace
{
using Clock = std::chrono::steady_clock;
constexpr u32 FREE_EACH = 8;  // packed units a free job lets go before the packer looks at its other jobs again
constexpr u64 PIN_TICKS = 600;  // a unit a move asked for stays plain this many steps saved (10 s of a picture standing)

double Us(Clock::time_point since)
{
  return std::chrono::duration<double, std::micro>(Clock::now() - since).count();
}

// What the packer is given: a unit to pack (its entries) or to unpack (its bytes), or memory to let go.
struct Job
{
  enum class Kind
  {
    Pack,
    Unpack,
    Free,
  };
  Kind kind = Kind::Free;
  std::shared_ptr<BehindLine> line;
  Host* host = nullptr;
  u64 ticket = 0;
  u32 unit = 0;
  bool asked = false;                         // an Unpack a move waits for: ahead of the rest
  std::vector<std::pair<u32, Undo>> entries;  // Pack's; a Free's entries
  PackedUnit packed;                          // Unpack's
  std::map<u32, PackedUnit> units;            // a Free's packed units
};

// What comes back: the unit packed (its entries freed there), or its entries made again (its bytes freed there).
struct Result
{
  u64 ticket = 0;
  u32 unit = 0;
  bool unpacked = false;
  bool ok = false;   // false: the packer was off, or the unit would not unpack
  bool off = false;  // the packer was off (the process ends): the job's own bytes given back
  PackedUnit packed;
  std::vector<std::pair<u32, Undo>> entries;  // an unpack's, or a pack's given back unpacked (not ok)
  double us = 0;
};
}  // namespace

// A log's line: its results (the packer's to write, the log's to take) and, the log's thread's alone, the jobs a
// try_lock has not yet handed over.
struct BehindLine
{
  std::mutex mutex;
  std::condition_variable done_now;  // (the safety net's wait)
  std::deque<Result> done;
  std::atomic<bool> closed{false};
  std::deque<Job> unsent;  // the log's thread's
};

namespace
{
struct Packer
{
  std::mutex mutex;
  std::condition_variable wake, idle;
  std::deque<Job> asked, work, frees;  // in that order: what a move waits for, the pack and the refill, the frees
  u32 busy = 0;
  std::mutex host_mutex;  // around every call into a host; PackerOn takes it to turn the packer off and on
  bool off = false;       // (under host_mutex)
  // its thread did not start (StartApart false; tests: Rollback::TestThreadless): the packer is off for good and each
  // job is done where it is sent (Send), so a log's entries stay plain, its frees are made there and nothing waits
  std::atomic<bool> threadless{false};

  bool Empty() const { return asked.empty() && work.empty() && frees.empty() && busy == 0; }

  void Run()
  {
    std::unique_lock lock(mutex);
    for (;;)
    {
      wake.wait(lock, [this] { return !asked.empty() || !work.empty() || !frees.empty(); });
      std::deque<Job>& from = !asked.empty() ? asked : !work.empty() ? work : frees;
      Job job = std::move(from.front());
      from.pop_front();
      ++busy;
      lock.unlock();
      const bool again = Do(job);
      lock.lock();
      if (again)
        frees.push_front(std::move(job));  // (the rest of a big free, after whatever came meanwhile)
      --busy;
      if (Empty())
        idle.notify_all();
      if (!again)
      {
        lock.unlock();
        job = Job{};  // (what it still held let go outside the lock)
        lock.lock();
      }
    }
  }

  // One job. True: a free with more to let go (it goes back to the front of the frees).
  bool Do(Job& job)
  {
    if (job.kind == Job::Kind::Free)
    {
      for (u32 n = 0; n < FREE_EACH && !job.units.empty(); ++n)
        job.units.erase(job.units.begin());
      job.entries.clear();
      return !job.units.empty();
    }
    if (job.line->closed.load(std::memory_order_acquire))
      return false;  // (the log is gone: its bytes go with the job)
    Result r;
    r.ticket = job.ticket;
    r.unit = job.unit;
    r.unpacked = job.kind == Job::Kind::Unpack;
    const auto began = Clock::now();
    {
      const std::lock_guard host(host_mutex);
      r.off = off;
      if (off)
        ;
      else if (job.kind == Job::Kind::Pack)
      {
        PackEntries(*job.host, job.entries, &r.packed);
        r.ok = true;
      }
      else
        r.ok = UnpackEntries(*job.host, job.packed, &r.entries);
    }
    r.us = Us(began);
    if (r.off)
    {
      r.entries = std::move(job.entries);  // (given back as they were)
      r.packed = std::move(job.packed);
    }
    else
    {
      job.entries.clear();  // (the lists freed here, on the packer's thread)
      job.entries.shrink_to_fit();
      job.packed = PackedUnit{};
    }
    {
      const std::lock_guard l(job.line->mutex);
      job.line->done.push_back(std::move(r));
    }
    job.line->done_now.notify_all();
    return false;
  }
};

std::mutex s_packer_mutex;
Packer* s_packer = nullptr;  // never deleted (above)

Packer& ThePacker()
{
  const std::lock_guard lock(s_packer_mutex);
  if (s_packer == nullptr)
  {
    s_packer = new Packer;
    if (!StartApart([p = s_packer] { p->Run(); }))
    {
      {
        const std::lock_guard host(s_packer->host_mutex);
        s_packer->off = true;
      }
      s_packer->threadless = true;
      Warn("fzgx: undo log: the packer's thread did not start: nothing is packed behind (the logs keep their entries "
           "plain)");
    }
  }
  return *s_packer;
}

// The jobs not yet handed over go to the packer, when its lock is free (`wait`: the safety net and tests, always).
void Send(Tracking& s, bool wait = false)
{
  BehindLine& line = *s.behind;
  if (line.unsent.empty())
    return;
  Packer& p = ThePacker();
  if (p.threadless)
  {
    // (no packer's thread: each job done here, the packer off: a unit comes back as it went, a free is made here)
    while (!line.unsent.empty())
    {
      Job job = std::move(line.unsent.front());
      line.unsent.pop_front();
      while (p.Do(job))
      {
      }
    }
    return;
  }
  std::unique_lock lock(p.mutex, std::defer_lock);
  if (wait)
    lock.lock();
  else if (!lock.try_lock())
    return;
  while (!line.unsent.empty())
  {
    Job& job = line.unsent.front();
    (job.kind == Job::Kind::Free ? p.frees : job.asked ? p.asked : p.work).push_back(std::move(job));
    line.unsent.pop_front();
  }
  lock.unlock();
  p.wake.notify_one();
}

void Queue(Tracking& s, Job job)
{
  job.line = s.behind;
  s.behind->unsent.push_back(std::move(job));
}

// Memory to let go on the packer's thread.
void FreeApart(Tracking& s, std::map<u32, PackedUnit> units, std::vector<std::pair<u32, Undo>> entries = {})
{
  if (units.empty() && entries.empty())
    return;
  Job job;
  job.kind = Job::Kind::Free;
  job.units = std::move(units);
  job.entries = std::move(entries);
  Queue(s, std::move(job));
}

u32 UnitOf(u32 step)
{
  return step - step % UNIT;
}

// A unit's entries back into the map: those below `end` and from the log's oldest step on that it has not already;
// the rest let go apart.
void PutBackEntries(Tracking& s, std::vector<std::pair<u32, Undo>>& entries, u32 end)
{
  const u32 oldest = std::max(s.first_step, s.final_below);
  std::vector<std::pair<u32, Undo>> rest;
  for (auto& [step, entry] : entries)
  {
    if (step >= end || step < oldest || s.undo.count(step) != 0)
    {
      rest.emplace_back(step, std::move(entry));
      continue;
    }
    Undo& kept = s.undo[step];
    kept = std::move(entry);
    kept.serial = ++s.serials;
    s.undo_bytes += EntryBytes(kept);
  }
  FreeApart(s, {}, std::move(rest));
}

// A packed unit that would not unpack (never seen: lossless bytes): the log no longer reaches below `step` (the unit's
// end). What it held below goes, as a Final drops it (the entries, the after-images, the packed units), so that no
// restore puts back a part of a moment: Rollback::Oldest() says the lowest step it still holds whole.
void LoseBelow(Tracking& s, u32 step)
{
  s.final_below = std::max(s.final_below, step);
  for (auto it = s.undo.begin(); it != s.undo.end() && it->first < s.final_below;)
    it = EraseEntry(s, it);
  DropAfter(s, 0xFFFFFFFF, s.final_below);
  BehindFinal(s, s.final_below);
}

// One result taken: the unit it was sent as still with the packer (the same ticket), else let go.
void TakeResult(Tracking& s, Result& r)
{
  const auto it = s.flights.find(r.unit);
  if (it == s.flights.end() || it->second.ticket != r.ticket)
  {
    ++s.behind_let_go;
    std::map<u32, PackedUnit> units;
    if (!r.packed.bytes.empty())
      units.emplace(r.unit, std::move(r.packed));
    FreeApart(s, std::move(units), std::move(r.entries));
    return;
  }
  const Flight f = it->second;
  s.flights.erase(it);
  s.flight_bytes -= f.bytes;
  if (r.off && r.unpacked)
  {
    PackedUnit& p = s.units[r.unit];  // (the packer is off: the unit stays packed)
    p = std::move(r.packed);
    p.end = f.end;
    s.packed_bytes += p.bytes.capacity();
    s.packed_content += p.content;
    return;
  }
  if (!r.unpacked)
  {
    s.behind_pack_us += r.us;
    if (!r.ok)
    {
      s.behind_refused = true;  // (the packer is off: the entries stay plain, and no more go until the next Start)
      return PutBackEntries(s, r.entries, f.end);
    }
    PackedUnit& p = s.units[r.unit];
    p = std::move(r.packed);
    p.end = f.end;
    s.packed_bytes += p.bytes.capacity();
    s.packed_content += p.content;
    ++s.packs;
    return;
  }
  s.behind_unpack_us += r.us;
  if (!r.ok)
  {
    // (never seen: lossless bytes that would not unpack) the log no longer reaches below the unit's end
    LoseBelow(s, std::min(f.end, r.unit + UNIT));
    Warn("fzgx: undo log: the packed unit of steps {} to {} would not unpack: the log now holds steps from {} on",
         r.unit, r.unit + UNIT - 1, std::max(s.first_step, s.final_below));
    return;
  }
  ++s.unpacks;
  if (f.asked)
    s.behind_pins[r.unit] = s.behind_ticks + PIN_TICKS;
  PutBackEntries(s, r.entries, f.end);
}

// The results the packer has written, when its lock is free (`wait`: always).
void TakeResults(Tracking& s, bool wait = false)
{
  BehindLine& line = *s.behind;
  std::deque<Result> done;
  {
    std::unique_lock lock(line.mutex, std::defer_lock);
    if (wait)
      lock.lock();
    else if (!lock.try_lock())
      return;
    done.swap(line.done);
  }
  for (Result& r : done)
    TakeResult(s, r);
}

// The unit `unit` (packed, not with the packer) sent to be unpacked; `asked`: by a move, ahead of the refill.
void SendUnpack(Host& host, Tracking& s, u32 unit, bool asked)
{
  const auto it = s.units.find(unit);
  Job job;
  job.kind = Job::Kind::Unpack;
  job.host = &host;
  job.ticket = ++s.tickets;
  job.unit = unit;
  job.asked = asked;
  job.packed = std::move(it->second);
  Flight f;
  f.ticket = job.ticket;
  f.unpacking = true;
  f.asked = asked;
  f.end = job.packed.end;
  f.bytes = job.packed.bytes.capacity();
  s.packed_bytes -= f.bytes;
  s.packed_content -= job.packed.content;
  s.units.erase(it);
  s.flights[unit] = f;
  s.flight_bytes += f.bytes;
  ++s.behind_unpacks;
  s.behind_asked += asked ? 1 : 0;
  Queue(s, std::move(job));
}

// The lowest unit wholly below the window and one unit more whose entries are all plain in the map (none with the
// packer, no packed part of it kept: a unit a jump cut keeps its new steps plain), sent to be packed. One a step.
void PackOld(Host& host, Tracking& s, u32 t)
{
  if (t < s.behind_window + 2 * UNIT)
    return;
  const u32 below = t - s.behind_window - UNIT;  // units wholly below this
  auto it = s.undo.begin();
  for (u32 looked = 0; it != s.undo.end() && looked < 64; ++looked)
  {
    const u32 unit = UnitOf(it->first);
    if (unit + UNIT > below)
      return;
    auto pin = s.behind_pins.find(unit);
    if (pin != s.behind_pins.end() && pin->second <= s.behind_ticks)
      pin = s.behind_pins.erase(pin), s.behind_pins.end();
    if (pin != s.behind_pins.end() || s.flights.count(unit) != 0 || s.units.count(unit) != 0)
    {
      it = s.undo.lower_bound(unit + UNIT);
      continue;
    }
    Job job;
    job.kind = Job::Kind::Pack;
    job.host = &host;
    job.ticket = ++s.tickets;
    job.unit = unit;
    Flight f;
    f.ticket = job.ticket;
    while (it != s.undo.end() && it->first < unit + UNIT)
    {
      const u64 bytes = EntryBytes(it->second);
      s.undo_bytes -= bytes;
      f.bytes += bytes;
      job.entries.emplace_back(it->first, std::move(it->second));
      it = s.undo.erase(it);
    }
    s.flights[unit] = f;
    s.flight_bytes += f.bytes;
    ++s.behind_packs;
    Queue(s, std::move(job));
    return;
  }
}

// The packed unit inside the window nearest its top sent to be unpacked, when no refill is with the packer already.
void Refill(Host& host, Tracking& s, u32 t)
{
  for (const auto& [unit, f] : s.flights)
  {
    if (f.unpacking && !f.asked)
      return;
  }
  const u32 low = t > s.behind_window ? t - s.behind_window : 0;
  for (auto it = s.units.lower_bound(t); it != s.units.begin();)
  {
    --it;
    if (it->first + UNIT <= low)
      return;
    if (std::min(it->second.end, it->first + UNIT) <= std::max(low, std::max(s.first_step, s.final_below)))
      continue;  // (nothing of it the log holds inside the window)
    return SendUnpack(host, s, it->first, false);
  }
}
}  // namespace

void BehindOn(Tracking& s, u32 window)
{
  s.behind_window = window;
  if (window != 0 && !s.behind)
    s.behind = std::make_shared<BehindLine>();
}

void BehindStep(Host& host, Tracking& s, u32 t)
{
  if (!s.behind)
    return;
  s.behind_at = t;
  ++s.behind_ticks;
  TakeResults(s);
  if (s.behind_window != 0 && s.tracking && !s.behind_refused)
  {
    PackOld(host, s, t);
    Refill(host, s, t);
  }
  Send(s);
}

bool BehindReady(Host& host, Tracking& s, u32 from, u32 to, bool ask)
{
  if (!s.behind || from <= to)
    return true;
  TakeResults(s);
  bool ready = true;
  for (u32 unit = UnitOf(to); unit < from; unit += UNIT)
  {
    if (const auto f = s.flights.find(unit); f != s.flights.end())
    {
      ready = false;
      if (ask && f->second.unpacking && !f->second.asked)
        f->second.asked = true;  // (a refill already sent: the move waits for it)
      continue;
    }
    const auto it = s.units.find(unit);
    if (it == s.units.end() || std::min(it->second.end, unit + UNIT) <= std::max(unit, to))
      continue;  // (none of its steps in the range is packed)
    ready = false;
    if (ask)
      SendUnpack(host, s, unit, true);
  }
  if (!ready)
    ++s.behind_not_ready;
  Send(s);
  return ready;
}

namespace
{
// The packed unit `unit` (in the map, not with the packer) unpacked on the log's thread and its entries put back. False:
// it would not unpack, and the log no longer reaches below its end (LoseBelow).
bool UnpackHere(Host& host, Tracking& s, u32 unit)
{
  const auto it = s.units.find(unit);
  std::vector<std::pair<u32, Undo>> entries;
  const u32 end = it->second.end;
  const bool whole = UnpackEntries(host, it->second, &entries);
  s.packed_bytes -= it->second.bytes.capacity();
  s.packed_content -= it->second.content;
  std::map<u32, PackedUnit> gone;
  gone.insert(s.units.extract(it));
  FreeApart(s, std::move(gone));
  if (!whole)
  {
    FreeApart(s, {}, std::move(entries));
    LoseBelow(s, std::min(end, unit + UNIT));
    Warn("fzgx: undo log: the packed unit of steps {} to {} would not unpack: the log now holds steps from {} on", unit,
         unit + UNIT - 1, std::max(s.first_step, s.final_below));
    return false;
  }
  PutBackEntries(s, entries, end);
  return true;
}
}  // namespace

bool BehindMustHave(Host& host, Tracking& s, u32 from, u32 to)
{
  if (!s.behind)
    return true;
  const auto reaches = [&] { return std::max(s.first_step, s.final_below) <= to; };
  if (BehindReady(host, s, from, to, false))
    return reaches();
  // the safety net: what is packed unpacked here, what is with the packer waited for
  const auto began = Clock::now();
  u32 here = 0, waits = 0;
  for (u32 unit = UnitOf(to); unit < from; unit += UNIT)
  {
    if (s.units.count(unit) == 0 || s.flights.count(unit) != 0)
      continue;
    here += UnpackHere(host, s, unit) ? 1 : 0;
  }
  for (;;)
  {
    bool flying = false;
    for (u32 unit = UnitOf(to); unit < from && !flying; unit += UNIT)
      flying = s.flights.count(unit) != 0;
    if (!flying)
      break;
    ++waits;
    Send(s, true);
    std::unique_lock lock(s.behind->mutex);
    s.behind->done_now.wait_for(lock, std::chrono::milliseconds(50), [&] { return !s.behind->done.empty(); });
    lock.unlock();
    TakeResults(s, true);
    // (a unit packed meanwhile is packed now: unpacked here at the next turn)
    for (u32 unit = UnitOf(to); unit < from; unit += UNIT)
    {
      if (s.units.count(unit) == 0 || s.flights.count(unit) != 0)
        continue;
      here += UnpackHere(host, s, unit) ? 1 : 0;
    }
  }
  Send(s);
  const double ms = Us(began) / 1000;
  s.behind_sync_unpacks += here;
  s.behind_waits += waits;
  s.behind_wait_ms += ms;
  Notice("fzgx: undo log: a restore to step {} needed packed steps: {} units unpacked on the game's thread, {} waits "
         "for the packer, {:.1f} ms",
         to, here, waits, ms);
  return reaches();
}

void BehindCut(Tracking& s, u32 step, bool keep_below)
{
  if (!s.behind)
    return;
  std::map<u32, PackedUnit> gone;
  for (auto it = keep_below ? s.units.lower_bound(UnitOf(step)) : s.units.begin(); it != s.units.end();)
  {
    if (keep_below && it->first < step)
    {
      it->second.end = std::min(it->second.end, step);  // (the unit the cut is in keeps its steps below it)
      ++it;
      continue;
    }
    s.packed_bytes -= it->second.bytes.capacity();
    s.packed_content -= it->second.content;
    auto next = std::next(it);
    gone.insert(s.units.extract(it));
    it = next;
  }
  for (auto it = keep_below ? s.flights.lower_bound(UnitOf(step)) : s.flights.begin(); it != s.flights.end();)
  {
    if (keep_below && it->first < step)
    {
      it->second.end = std::min(it->second.end, step);
      ++it;
      continue;
    }
    s.flight_bytes -= it->second.bytes;
    it = s.flights.erase(it);  // (its result, when it comes, is let go)
  }
  FreeApart(s, std::move(gone));
}

void BehindFinal(Tracking& s, u32 step)
{
  if (!s.behind)
    return;
  std::map<u32, PackedUnit> gone;
  while (!s.units.empty() && s.units.begin()->first + UNIT <= step)
  {
    s.packed_bytes -= s.units.begin()->second.bytes.capacity();
    s.packed_content -= s.units.begin()->second.content;
    gone.insert(s.units.extract(s.units.begin()));
  }
  while (!s.flights.empty() && s.flights.begin()->first + UNIT <= step)
  {
    s.flight_bytes -= s.flights.begin()->second.bytes;
    s.flights.erase(s.flights.begin());
  }
  FreeApart(s, std::move(gone));
}

void BehindStop(Tracking& s)
{
  s.behind_refused = false;
  s.behind_pins.clear();
  s.flights.clear();
  s.flight_bytes = 0;
}

void BehindClose(Tracking& s)
{
  if (!s.behind)
    return;
  s.behind->closed.store(true, std::memory_order_release);
  // what it had not handed over goes to the packer to be let go (a job holds the line: left here they would hold
  // each other); the packer's lock is held only to move jobs in and out of its queues
  Send(s, true);
}

void BehindSettle(Tracking& s)
{
  if (!s.behind)
    return;
  for (int round = 0; round < 4; ++round)
  {
    Send(s, true);
    Packer& p = ThePacker();
    {
      std::unique_lock lock(p.mutex);
      p.idle.wait(lock, [&] { return p.Empty(); });
    }
    TakeResults(s, true);
  }
}

// The process's end (fzgx::ProcessEnd): the packer calls no host from here on; a core's next start (fzgx::Init): it does
// again.
void PackerOn(bool on)
{
  Packer& p = ThePacker();
  const std::lock_guard host(p.host_mutex);
  p.off = !on || p.threadless;
}

// Tests: the packer as if its thread had not started (on), or back to its thread (off; the packer on).
void PackerThreadless(bool on)
{
  Packer& p = ThePacker();
  const std::lock_guard host(p.host_mutex);
  p.threadless = on;
  p.off = on;
}
}  // namespace fzgx::net
