// The replay scrubber's front edge on a thread of its own (fzgx/replay_front.h; scrub.cpp says what the front edge
// is, and runs it in the game's frames where the host has no second context).
//
// The front edge's steps run in a memory of their own, a second context of the host's (the native program: an
// arena, as the rollback worker's), on a thread that does nothing else: step after step at the step's own speed,
// while the game's thread only plays and draws. One memory holds one moment now: the game's the play position's,
// the front's the front edge's. Nothing is exchanged.
//
//   The start (the game's thread, at the race's first frame, Fork): the front's memory becomes the game's of that
//   moment, whole (main memory, the locked cache, the data window), with the first step's words; the front's log
//   starts on it, with a guard of its own (page_guard.h: its first writes are caught as the game's are), and the
//   thread starts.
//
//   A step (the front's thread): the frame routine's step as the rollback worker runs it, every one a step before
//   its frame's last (the presentation's task lists left out) and silent; then Hook, between two steps, takes it:
//   the step's undo entry (packed), its checksum against the recording's, a key every KEY_EVERY steps, the racers
//   and the timeline, the budget (the units and keys farthest from the play position dropped), and the next step's
//   words. Only then is the step published: the front edge, the laps, the racers' ends, in one piece (Shown).
//
//   The hand-over. The front's thread alone touches the front's memory, its log and its keys, but for two doors,
//   both between two whole steps:
//     - what the game's frames show (the front edge for the bar, where the racers finished, the timeline) is a
//       copy the front's thread fills after each step under a small lock, which the game's thread takes once a
//       frame only if it is free at that instant (else it shows the frame before's: it never waits there). Inside a
//       hold and at the stop the copy is at rest and the lock is tried for SHOWN_WAIT at most; at the start the
//       wait for the first step only tries it: the game's thread never waits for that lock (TryFor);
//     - a move of the play position that needs the front's log, a key or the front's memory itself (a jump, a
//       drag, scrub_move.cpp) asks the front's thread to stand aside: it parks at its next hook, the game's
//       thread does the move, and lets it go. The wait is one step's time (0.2 to 1.5 ms) and is bounded
//       (HOLD_WAIT): a front's thread that the system would not run in that time costs the move one frame (the
//       picture stands, the move is taken at the next), never the frame its pace.
//   So no step's state is ever read half-written: the game's thread reads the front's only while the front's
//   thread stands between two steps, or once it has ended.
//
//   The lock order. The game's thread calls the core holding the host's own locks (the native program: its core
//   lock, app_core.cpp CoreEntry, for the whole of a frame's core call); the front's thread must never wait for one
//   of them, above all while it holds the small lock. So the front's thread calls nothing of the host's but what any
//   thread may (TheHostAnyThread: the log, the page hash, the packer), and what a front step's reading would ask of
//   the host is asked on the game's thread before the thread starts: the timeline's set-up (the seats' colours, a
//   CPU's from Host::MachineSwatch: TimelineSetup in FrontStart). Before 2026-11-20 the first front step read the
//   set-up itself, under the small lock: its swatch call waited for the core lock the game's thread held, while the
//   game's thread, at the start's wait for that first step, waited for the small lock. Every replay with a CPU seat
//   named by its machine (a race with CPUs since 2026-11-16) hung there for good at its start.
//
//   What a front step takes from outside its own memory: the recording's rows and checksums and the match (never
//   written while a race plays); nothing of the game thread's host state (the host's context: its own clock, its
//   own tables, the drawing's bytes dropped). The data window is the front's own from the start: the words the
//   game's thread writes there for its own frames (the racer watched, the finish banner's, the HUD's moves) are
//   not the front's, and the HUD moves' word is cleared in it (the moves are the drawing's, and the host's).
//
//   The end: the step that makes the race look over (the frame routine cuts there: RaceOver), or the recording's
//   last step; the thread ends. The session's stop (ScrubStop, Shutdown) ends it at its next hook and joins it.
//   A give-up (a fault in the front's memory, a host entry that is the game thread's) leaves the front's memory
//   part way through a step: the game's thread ends the scrubber and the replay plays on plainly, as on a course
//   whose drawing feeds the step.
//
// The thread's priority and count are the host's (the native program: one thread, below the game's priority, so
// that the game's and the renderer's threads always run first; app_worker.cpp).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net_internal.h"

#include "fzgx/replay_front.h"
#include "mode.h"
#include "page_guard.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace fzgx::net
{
namespace
{
using Steady = std::chrono::steady_clock;
constexpr u32 SOUNDS_FROM = CONTROL + 492;  // the image's mute word (mute.py): a step below it is silent
constexpr u32 SILENT = 0xFFFFFFFF;
constexpr u32 FRONT_EXTRA = 0x40000000;     // the frame routine's further steps, kept high: no step is a frame's last
constexpr int FRONT_GUARD = 1;              // page_guard.h: the front's memory's guard
constexpr u32 HUD_MOVES = layout::MODE_HUD + 0x300;  // memmap.MODE_HUD_MOVE (hud_move.cpp): not 0, the HUD's sites call the host
constexpr auto HOLD_WAIT = std::chrono::milliseconds(3);    // the most a move waits for the front's thread to park
constexpr auto FIRST_WAIT = std::chrono::milliseconds(500);  // the most the race's first frame waits for a first step
constexpr auto SHOWN_WAIT = std::chrono::milliseconds(3);    // the most the game's thread tries the copy's lock at rest

double Ms(Steady::duration d)
{
  return std::chrono::duration<double, std::milli>(d).count();
}

// The game's thread's way into a lock the front's thread takes: tried, again and again for `most` at most, never
// waited for (the file's head, "The lock order"). True: taken.
bool TryFor(std::unique_lock<std::mutex>& lock, Steady::duration most)
{
  if (lock.try_lock())
    return true;
  const auto until = Steady::now() + most;
  while (Steady::now() < until)
  {
    std::this_thread::yield();
    if (lock.try_lock())
      return true;
  }
  return false;
}

// The front's memory as a host that does nothing but hold it (the rollback worker's WorkerMemory, over the host's
// bytes): the logs' and the checks' accesses go to it.
class FrontMemory final : public Host
{
public:
  FrontMemory(u8* ram, u32 ram_size, u8* cache, u32 scratch) : m_ram(ram), m_ram_size(ram_size), m_cache(cache), m_scratch(scratch) {}
  u8* Ram() override { return m_ram; }
  u32 RamSize() override { return m_ram_size; }
  u8* Scratch() override { return m_scratch == 0 ? nullptr : m_cache; }
  u32 ScratchSize() override { return m_scratch; }
  void RequestStop() override {}
  float EmulationSpeed() override { return 1; }
  float CpuClock() override { return 1; }
  void SetPace(float, float) override {}
  void Log(LogLevel level, const std::string& text) override { TheHostAnyThread().Log(level, text); }
  bool ReadGameFile(const std::string&, std::vector<u8>*) override { return false; }
  u64 PageHash(const u8* data, std::size_t size) override { return TheHostAnyThread().PageHash(data, size); }
  // (the host's packer, on the front's thread alone while it runs: the game's thread unpacks only inside a hold)
  bool Pack(const u8* data, std::size_t size, const u8* prefix, std::size_t prefix_size, std::vector<u8>* out) override
  {
    return TheHostAnyThread().Pack(data, size, prefix, prefix_size, out);
  }
  bool Unpack(const u8* data, std::size_t size, const u8* prefix, std::size_t prefix_size, u8* out,
              std::size_t out_size) override
  {
    return TheHostAnyThread().Unpack(data, size, prefix, prefix_size, out, out_size);
  }
  // (the context's memory is the host's one mapping of it, written by its thread's code alone: the host says so by
  // giving it)
  bool RamGuardable(std::string*) override { return true; }

private:
  u8* m_ram;
  u32 m_ram_size;
  u8* m_cache;
  u32 m_scratch;
};

// What the game's frames show of the front edge: one piece, filled after each whole step.
struct Shown
{
  u32 front = 0;            // every step below it is buffered
  bool done = false;        // the front edge stands for good,
  u32 end = NONE_STEP;      // and the replay's end
  u32 verified = 0;         // steps compared with the recording so far (Session::verified)
  u32 total = 0;            // front steps in all
  LapMarks laps;
  RacerEnds ends;
  std::vector<u32> differed;  // steps whose checksum differed from the recording's
  std::size_t front_bytes = 0, key_bytes = 0, most = 0;
  u32 over_budget = 0;
  double step_ms = 0, log_us = 0, took_s = 0;
};

struct Front
{
  replay_front::Context context;
  // the game's thread's
  bool on = false;          // this playback's front edge runs in the context
  bool sync = false;        // ... by turns on the game's thread (tests)
  bool stopped = false;     // the session ended it
  bool shown_missed = false;  // the copy's lock was not free at rest once (said once a playback)
  u32 differed_taken = 0;   // the front's differing steps already counted into Session::desyncs
  u32 holds = 0, holds_missed = 0;
  double hold_ms = 0, hold_most_ms = 0;
  // set at the start, the front's thread's own while it runs
  std::unique_ptr<FrontMemory> memory;
  std::unique_ptr<ModData> window;
  std::unique_ptr<Guest> g;
  Session* s = nullptr;
  u32 at = 0;                  // the step about to run
  std::vector<u32> stood;      // a race that can stand: the stood steps below each step, from the recording's rows
  Steady::time_point began{}, left{};
  double run_ms = 0, sum_us = 0, log_us = 0, pack_us = 0, rest_us = 0;  // a step's parts, summed (its own thread's)
  // the hand-over (the file's head)
  std::mutex m;
  std::condition_variable cv;
  u32 wants = 0;               // the game's thread wants the front's to stand aside (under m; the flag beside it
  std::atomic<bool> wanted{false};  // is what a hook reads without the lock)
  std::atomic<bool> quit{false};
  bool parked = false, ended = true;  // under m
  std::string failed;                 // under m: a give-up's reason
  std::mutex shown_m;
  Shown shown;                 // under shown_m
  std::atomic<u32> play_step{0};      // the play position, for the budget
  std::atomic<u64> play_bytes{0};     // what the game's thread holds of the replay's memory
};
// At namespace scope: the stop's path reads it (a function's static would be gone before an exit handler runs).
Front s_f;
thread_local bool t_front = false;

Front& F()
{
  return s_f;
}

// The front's own bytes of the replay's memory: its log, its packed units, its keys.
std::size_t OwnBytes(const Session& s)
{
  return s.front.LogBytes() + s.front.PackedUnits().bytes + s.front.KeyBytes();
}

// The words of the step about to run, `t` (scrub.cpp's Rows and the hook's words, into the front's own window): the
// rows of the step and of the one before, the further steps kept high, and, in a race that can stand, the stood
// steps below it.
void Words(Front& f, u32 t)
{
  Session& s = *f.s;
  Guest& g = *f.g;
  if (t > 0 && t - 1 < s.official.size())
    Rollback::WriteInputs(g, t - 1, s.seats, s.official[t - 1].data());
  if (t < s.official.size())
    Rollback::WriteInputs(g, t, s.seats, s.official[t].data());
  g.Write32(layout::EXTRA_STEPS_AT, FRONT_EXTRA);
  if (!f.stood.empty())
    g.Write32(layout::STOOD_STEPS, f.stood[std::min<std::size_t>(t, f.stood.size() - 1)]);
}

// Over the budget, what lies farthest from the play position goes (scrub.cpp KeepToBudget, on the front's thread
// while it runs: the log is its own).
void Budget(Front& f)
{
  Session& s = *f.s;
  const std::size_t budget = std::size_t{TheOptions().debug.replay_memory} << 20;
  const u32 near = TheOptions().debug.replay_near;
  const u32 play = f.play_step.load(std::memory_order_relaxed);
  std::size_t bytes = OwnBytes(s) + static_cast<std::size_t>(f.play_bytes.load(std::memory_order_relaxed));
  while (bytes > budget)
  {
    std::size_t freed = s.front.DropFarthest(play, near);
    if (freed == 0)
      freed = s.front.DropFarKey(play, near, s.scrub.first, KEY_KEPT);
    if (freed == 0)
      break;
    bytes -= std::min(bytes, freed);
  }
  const std::lock_guard lock(f.shown_m);
  f.shown.most = std::max(f.shown.most, bytes);
  f.shown.over_budget += bytes > budget ? 1 : 0;
}

// The step before `t` has run: the front's log takes it, its checksum is compared with the recording's, and it is
// published (scrub.cpp TookFrontStep).
void Took(Front& f, u32 t, double ms)
{
  Session& s = *f.s;
  Guest& g = *f.g;
  const auto now = Steady::now();
  s.front.SaveStep(g, t, true);
  const double log_us = s.front.TakeWork().track_us;
  const auto logged = Steady::now();
  if (t % KEY_EVERY == 0)
    s.front.KeepKey(g, t, s.scrub.base);
  if (t > 0)
    s.front.PackStep(g, t - 1);
  const auto packed = Steady::now();
  bool compared = false, differs = false;
  u32 value = 0;
  if (t > 0 && t - 1 < s.replay_checksums.size())
  {
    compared = true;
    value = Rollback::KeptChecksum(g, t - 1);
    differs = !RecordedChecksumMatches(s.replay_checksums, s.replay_compact, t - 1, value);
  }
  {
    const std::lock_guard lock(f.shown_m);
    Shown& a = f.shown;
    if (t > 0)
    {
      ReadRacers(g, a.laps, a.ends, t);
      TimelineStep(g, s, t - 1);  // (the racer timeline: what the step just run changed, read only)
    }
    a.front = t;
    ++a.total;
    if (compared)
      a.verified = std::max(a.verified, t);
    if (differs)
      a.differed.push_back(t - 1);
    a.front_bytes = std::max(a.front_bytes, s.front.LogBytes());
    a.key_bytes = s.front.KeyBytes();
    a.step_ms = a.step_ms == 0 ? ms : a.step_ms * 0.8 + ms * 0.2;
    a.log_us += log_us;
    differs = differs && a.differed.size() <= 20;
  }
  if (differs)
    Warn("fzgx: scrubber: step {} at the front edge differs from the recording ({:08x}, recorded {:08x})", t - 1,
         value, s.replay_checksums[t - 1]);
  f.at = t;
  Budget(f);
  f.run_ms += ms;
  f.log_us += Ms(logged - now) * 1000;
  f.pack_us += Ms(packed - logged) * 1000;
  f.rest_us += Ms(Steady::now() - packed) * 1000;
}

// The front edge stands for good before step `t`: the replay's end is the step before.
void Stand(Front& f, u32 t, bool settled)
{
  const double took = Ms(Steady::now() - f.began) / 1000;
  u32 total = 0;
  {
    const std::lock_guard lock(f.shown_m);
    f.shown.end = t - 1;
    f.shown.done = true;
    f.shown.took_s = took;
    total = f.shown.total;
  }
  if (settled)
    Notice("fzgx: scrubber: the front edge stands at step {}: the race is over after step {}, which is the replay's "
           "end and is never run for a picture; buffered in {:.2f} s on its own thread ({} steps, {:.0f} a second)",
           t, t - 1, took, total, took > 0 ? total / took : 0.0);
  else
    Notice("fzgx: scrubber: the front edge stands at step {}, the recording's end: the race did not settle in it; "
           "the replay ends before step {} (buffered in {:.2f} s on its own thread, {} steps)", t, t - 1, took, total);
}

// Between two steps: the front's thread stands aside while the game's thread wants it to. False: the session ends it.
bool Aside(Front& f)
{
  if (f.quit.load(std::memory_order_acquire))
    return false;
  if (!f.wanted.load(std::memory_order_acquire))
    return true;
  std::unique_lock lock(f.m);
  f.parked = true;
  f.cv.notify_all();
  f.cv.wait(lock, [&f] { return f.wants == 0 || f.quit.load(std::memory_order_acquire); });
  f.parked = false;
  return !f.quit.load(std::memory_order_acquire);
}

// What the game's frames show, from the front's thread's copy. `wait`: inside a hold or after the stop (the copy is
// at rest: its lock tried for SHOWN_WAIT at most); else only if the copy's lock is free at this instant.
void TakeShown(Session& s, bool wait)
{
  Front& f = F();
  ScrubState& a = s.scrub;
  std::unique_lock lock(f.shown_m, std::defer_lock);
  if (!TryFor(lock, wait ? Steady::duration(SHOWN_WAIT) : Steady::duration::zero()))
  {
    if (wait && !std::exchange(f.shown_missed, true))
      Error("fzgx: scrubber: the front edge's copy was not free in {} ms with its thread standing aside or ended: "
            "the frame goes on with the copy before (the front's thread holds its lock where it never should)",
            static_cast<int>(SHOWN_WAIT.count()));
    return;
  }
  const Shown& n = f.shown;
  a.front = n.front;
  a.end = n.end;
  a.front_done = n.done;
  a.laps = n.laps;
  a.ends = n.ends;
  a.front_total = n.total;
  a.front_bytes = n.front_bytes;
  a.key_bytes = n.key_bytes;
  a.replay_most = std::max(a.replay_most, n.most);
  a.over_budget = n.over_budget;
  a.step_ms = n.step_ms;
  a.log_us = n.log_us;
  s.verified = std::max(s.verified, n.verified);
  if (n.differed.size() != a.front_differed.size())
    a.front_differed = n.differed;
  s.desyncs += static_cast<u32>(n.differed.size()) - std::exchange(f.differed_taken, static_cast<u32>(n.differed.size()));
  TimelineSend(s);  // (the timeline is the front's thread's under the same lock)
}
}  // namespace

bool FrontOn()
{
  return F().on;
}

Guest& FrontGuest()
{
  return *F().g;
}

Host* FrontOwnHost()
{
  return F().memory.get();
}

bool FrontStart(Guest& g, Session& s, u32 step)
{
  Front& f = F();
  ScrubState& a = s.scrub;
  const replay_front::Context& c = f.context;
  if (c.memory == nullptr || c.start == nullptr || c.join == nullptr || (c.sync && c.turn == nullptr))
    return false;
  const u32 ram_size = g.GetHost().RamSize(), scratch = g.GetHost().ScratchSize();
  const u32 window_size = layout::WINDOW_END - layout::WINDOW;
  u8 *ram = nullptr, *cache = nullptr, *window = nullptr;
  if (g.GetHost().Scratch() == nullptr || !c.memory(ram_size, scratch, window_size, &ram, &cache, &window) ||
      ram == nullptr || cache == nullptr || window == nullptr)
  {
    Notice("fzgx: scrubber: the host gives the front edge no memory of its own: its steps run in the game's frames");
    return false;
  }
  {
    // (no front thread runs here: the playback before's has ended and been joined, so the copy's lock is free unless
    // that thread left it held; then this playback's front edge runs in the game's frames, never a wait)
    std::unique_lock lock(f.shown_m, std::try_to_lock);
    if (!lock.owns_lock())
    {
      Error("fzgx: scrubber: the front edge's copy is still held by the thread before: its steps run in the game's "
            "frames");
      return false;
    }
  }
  const auto began = Steady::now();
  // the front's memory is the game's of this moment, whole
  f.memory = std::make_unique<FrontMemory>(ram, ram_size, cache, scratch);
  f.window = std::make_unique<ModData>(window);
  f.g = std::make_unique<Guest>(*f.memory, *f.window);
  std::memcpy(ram, g.GetHost().Ram(), ram_size);
  std::memcpy(cache, g.GetHost().Scratch(), scratch);
  f.window->Restore(g.Data().Snapshot());
  Guest& gf = *f.g;
  f.s = &s;
  f.at = step;
  f.stood.clear();
  if (Rollback::StandsOn(g))
  {
    // the stood steps below each step, as the game's thread's ledger counts them from the same rows (rollback.h)
    f.stood.assign(s.official.size() + 1, 0);
    for (std::size_t t = 0; t < s.official.size(); ++t)
    {
      bool stands = false;
      for (std::size_t j = 0; j < s.seats.size(); ++j)
        stands = stands || Rollback::StandRow(s.official[t].data() + j * RECORD);
      f.stood[t + 1] = f.stood[t] + (stands ? 1 : 0);
    }
  }
  // the first step's words, as a front step's in the game's frames (scrub.cpp EnterFront); the HUD's moves are the
  // drawing's and the game thread's host's: none at the front
  gf.Write32(STEP, step);
  gf.Write32(SOUNDS_FROM, SILENT);
  gf.Write32(END_OFFICIAL, Have(s));  // (as every frame of the race writes it: the whole recording is official)
  gf.Write32(HUD_MOVES, 0);
  Words(f, step);
  // the front's log, on its own memory with its own guard; the keys' base is the game's moment (the same bytes)
  s.front.OwnMemory(FRONT_GUARD);
  s.front.Start(gf);
  s.front.KeepWatching();
  s.front.KeepKey(gf, step, a.base);
  {
    const std::lock_guard lock(f.shown_m);
    f.shown = Shown{};
    f.shown.front = step;
  }
  f.differed_taken = 0;
  f.shown_missed = false;
  f.run_ms = f.sum_us = f.log_us = f.pack_us = f.rest_us = 0;
  f.holds = f.holds_missed = 0;
  f.hold_ms = f.hold_most_ms = 0;
  f.play_step.store(step, std::memory_order_relaxed);
  f.play_bytes.store(0, std::memory_order_relaxed);
  f.quit.store(false, std::memory_order_release);
  f.wanted.store(false, std::memory_order_release);
  {
    const std::lock_guard lock(f.m);
    f.wants = 0;
    f.parked = false;
    f.ended = c.sync;  // (by turns: no thread to wait for)
    f.failed.clear();
  }
  f.sync = c.sync;
  f.stopped = false;
  // what a front step's reading would ask of the host, asked here on the game's thread (the file's head, "The lock
  // order"): the timeline's set-up
  TimelineSetup(s);
  f.began = f.left = Steady::now();
  f.on = true;
  if (!c.start())
  {
    f.on = false;
    s.front.Stop();
    {
      const std::lock_guard lock(f.m);
      f.ended = true;
    }
    Notice("fzgx: scrubber: the host could not start the front edge's thread: its steps run in the game's frames");
    return false;
  }
  Notice("fzgx: scrubber: the front edge runs {} from step {}, in a memory of its own ({:.1f} ms to make it the "
         "game's of this moment); {} machines race, {} steps recorded",
         c.sync ? "by turns on the game's thread (a test)" : "on a thread of its own", step, Ms(Steady::now() - began),
         g.Read8(g.Read32(MODULE_POINTER) + MACHINE_COUNT), s.official.size());
  if (!f.sync)
  {
    // the first picture is the first step's: the front edge is past it first (it is, within a step's time). The
    // copy's lock is only tried (the file's head, "The lock order"), FIRST_WAIT at most in all
    const auto until = Steady::now() + FIRST_WAIT;
    for (bool past = false; !past;)
    {
      {
        std::unique_lock lock(f.shown_m, std::try_to_lock);
        past = lock.owns_lock() && (f.shown.front > step || f.shown.done);
      }
      if (past)
        break;
      if (Steady::now() >= until)
      {
        Warn("fzgx: scrubber: the front edge was not past its first step in {} ms: the first picture goes on without "
             "it", static_cast<int>(FIRST_WAIT.count()));
        break;
      }
      std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
  }
  return true;
}

void FrontFrame(Session& s)
{
  Front& f = F();
  if (!f.on)
    return;
  ScrubState& a = s.scrub;
  f.play_step.store(a.play_step, std::memory_order_relaxed);
  f.play_bytes.store(s.rollback.LogBytes() + s.rollback.TrackedBytes() + s.front.TrackedBytes() + a.base.ram.size() +
                         a.base.scratch.size() + f.memory->RamSize() + f.memory->ScratchSize(),
                     std::memory_order_relaxed);
  if (f.sync && !a.front_done && f.failed.empty())
  {
    const u32 steps = TheOptions().debug.buffer_steps != 0 ? TheOptions().debug.buffer_steps : 8;
    f.context.turn(steps);
  }
  TakeShown(s, f.sync);
}

std::string FrontFailed()
{
  Front& f = F();
  if (!f.on)
    return {};
  const std::lock_guard lock(f.m);
  return f.failed;
}

bool FrontEnded()
{
  Front& f = F();
  if (!f.on)
    return true;
  const std::lock_guard lock(f.m);
  return f.ended;
}

bool FrontHold(Session& s)
{
  Front& f = F();
  if (!f.on)
    return true;
  const auto began = Steady::now();
  {
    std::unique_lock lock(f.m);
    ++f.wants;
    f.wanted.store(true, std::memory_order_release);
    if (!f.cv.wait_for(lock, HOLD_WAIT, [&f] { return f.parked || f.ended; }))
    {
      if (--f.wants == 0)
        f.wanted.store(false, std::memory_order_release);
      lock.unlock();
      f.cv.notify_all();
      ++f.holds_missed;
      return false;
    }
    if (!f.failed.empty())
    {
      // (a give-up: the front's memory is part way through a step; the next frame ends the scrubber)
      if (--f.wants == 0)
        f.wanted.store(false, std::memory_order_release);
      lock.unlock();
      f.cv.notify_all();
      return false;
    }
  }
  const double ms = Ms(Steady::now() - began);
  ++f.holds;
  f.hold_ms += ms;
  f.hold_most_ms = std::max(f.hold_most_ms, ms);
  TakeShown(s, true);
  return true;
}

void FrontRelease(Session& s)
{
  Front& f = F();
  if (!f.on)
    return;
  f.play_step.store(s.scrub.play_step, std::memory_order_relaxed);
  {
    const std::lock_guard lock(f.m);
    if (f.wants != 0 && --f.wants == 0)
      f.wanted.store(false, std::memory_order_release);
  }
  f.cv.notify_all();
}

void FrontStop(Session& s)
{
  Front& f = F();
  if (!f.on || std::exchange(f.stopped, true))
    return;
  f.quit.store(true, std::memory_order_release);
  {
    std::unique_lock lock(f.m);
    f.cv.notify_all();
    f.cv.wait(lock, [&f] { return f.ended; });
  }
  f.context.join();
  TakeShown(s, true);
  const double n = std::max<u32>(s.scrub.front_total, 1);
  Notice("fzgx: scrubber: the front edge's thread: {} front steps; on average a step ran {:.3f} ms, its checksum "
         "{:.0f} us, its undo entry {:.0f} us, its key and packing {:.0f} us, the racers, the timeline and the budget "
         "{:.0f} us; the game's thread asked it aside {} times ({:.2f} ms waited on average, {:.2f} ms at most; {} "
         "times it did not stand aside in {} ms and the move waited a frame)",
         s.scrub.front_total, f.run_ms / n, f.sum_us / n, f.log_us / n, f.pack_us / n, f.rest_us / n, f.holds,
         f.holds ? f.hold_ms / f.holds : 0.0, f.hold_most_ms, f.holds_missed, static_cast<int>(HOLD_WAIT.count()));
}

void FrontOff()
{
  Front& f = F();
  f.on = false;
  f.s = nullptr;
}
}  // namespace fzgx::net

namespace fzgx::replay_front
{
using net::F;
using net::Front;

void SetContext(const Context& context)
{
  F().context = context;
}

bool OnFront()
{
  return net::t_front;
}

void ThreadStarts()
{
  net::t_front = true;
  F().left = net::Steady::now();
}

void ThreadEnds()
{
  Front& f = F();
  net::t_front = false;
  if (f.sync)
    return;
  {
    const std::lock_guard lock(f.m);
    f.ended = true;
  }
  f.cv.notify_all();
}

bool Hook()
{
  Front& f = F();
  Guest& g = *f.g;
  const u32 t = g.Read32(net::STEP);
  if (t != f.at + 1)
  {
    GiveUp("the steps went another way (the step word did not move by one)");
    return false;
  }
  // the checksum of the step just run, as the game's hook keeps it (ChecksumPrevious)
  const auto ran = net::Steady::now();
  net::Rollback::KeepChecksum(g, t - 1, net::Rollback::Checksum(g));
  f.sum_us += net::Ms(net::Steady::now() - ran) * 1000;
  net::Took(f, t, net::Ms(ran - f.left));
  if (t >= f.s->official.size())
  {
    net::Stand(f, t, false);
    return false;
  }
  if (!net::Aside(f))
    return false;
  net::Words(f, t);
  f.left = net::Steady::now();
  return true;
}

void ModePoint()
{
  // (mode.cpp keeps a race's state in the guest's block; a run that is not the game's own picture says nothing)
  mode::Step(*F().g, true);
}

void RaceOver()
{
  Front& f = F();
  Guest& g = *f.g;
  const u32 t = g.Read32(net::STEP);
  if (t != f.at + 1)
    return GiveUp("the steps went another way at the race's end");
  const auto ran = net::Steady::now();
  net::Rollback::KeepChecksum(g, t - 1, net::Rollback::Checksum(g));
  net::Took(f, t, net::Ms(ran - f.left));
  net::Stand(f, t, true);
}

void GiveUp(const char* why)
{
  Front& f = F();
  {
    const std::lock_guard lock(f.m);
    if (f.failed.empty())
      f.failed = why != nullptr && why[0] != 0 ? why : "no reason given";
  }
  Error("fzgx: scrubber: the front edge's thread gave up after step {}: {}", f.at, why != nullptr ? why : "");
}

bool OwnFault(const void* address)
{
  return net::guard::OwnFault(address);
}
}  // namespace fzgx::replay_front
