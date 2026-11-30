#pragma once
// AURORA_STAGE_CPU=N (nogxT; off by default; CORE: it knows stages by the names handed in, nothing of a game): the CPU of a
// frame BY STAGE AND BY THREAD, cheap enough for a paced run. Every thread that enters a stage gets its own table (no lock on
// the path: a row's sums are the thread's own, read by the printer as they are); a `[stage-cpu]` table every N stream frames:
// for each thread its WHOLE CPU a frame (the system's own count for the thread, stages or not) and for each stage its own CPU,
// its wait (the stage's wall time less its CPU: blocked, or ready and not given a CPU), how many a frame and its bytes a frame.
// CLOCKS PER STAGE OR PER PASS ONLY: a stage entered once a draw is a Sampled one (clocked once in kStride entries, counted
// always: no clock a draw). Stages nest as the code nests them (a stage's CPU holds the stages inside it).
// AURORA_STAGE_CPU_AB=B (with it): THE INSTRUMENT'S OWN COST, in the run: blocks of B stream frames in turn with every clock
// read on and off; the table's last line gives the process's and each thread's whole CPU a frame over the blocks on and off.
#include <atomic>
#include <cstdint>

namespace aurora::fzr::stagecpu {
inline std::atomic<int> g_state{-1};  // -1 not read yet, 0 off, 1 on, 2 on but this block's clocks are off
inline std::atomic<int> g_side{0};    // (always 0: the subject's block A / B is gone)
bool start() noexcept;
inline bool on() noexcept {
  int v = g_state.load(std::memory_order_relaxed);
  if (v < 0)
    v = start() ? 1 : 0;
  return v == 1;
}
inline bool wanted() noexcept {  // (on, in a block on or off: for counts with no clock)
  int v = g_state.load(std::memory_order_relaxed);
  if (v < 0)
    v = start() ? 1 : 0;
  return v != 0;
}
std::uint64_t cycles() noexcept;  // this thread's own CPU cycles (the system's count)
std::uint64_t tsc() noexcept;     // the time stamp counter (the same unit: a stage's wall time)
// what two clock reads one after the other show with nothing between them (measured at the start; taken off every stage)
inline std::uint64_t g_overCycles = 0, g_overTsc = 0;
// this thread's row `what` (a string that lives as long as the program): CPU cycles, wall cycles, entries, bytes; `one`: the wall
// cycles of the ONE entry clocked here (the table prints each stage's longest single entry beside its sums, so one stall in a
// sampled entry, scaled by kStride, cannot pass for a per-call cost); kNoOne: a sum of several, no single entry
constexpr std::uint64_t kNoOne = ~0ull;
void add(const char* what, std::uint64_t cpu, std::uint64_t wall, std::uint64_t n, std::uint64_t bytes = 0, std::uint64_t one = kNoOne) noexcept;
struct Scope {
  const char* what;
  bool live;
  std::uint64_t c0 = 0, t0 = 0, bytes = 0;
  explicit Scope(const char* w) noexcept : what(w), live(on()) {
    if (live)
      c0 = cycles(), t0 = tsc();
  }
  ~Scope() {
    if (live) {
      const std::uint64_t c = cycles() - c0, t = tsc() - t0;
      add(what, c > g_overCycles ? c - g_overCycles : 0, t, 1, bytes, t);
    }
  }
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;
};
// A stage entered once a draw: one entry in kStride is clocked and stands for kStride (a prime: no beat with a frame's order).
// Its clock is the time stamp counter (a few cycles a read; the thread's own count costs a system call, as long as such a
// stage itself): wall time, which is the stage's CPU unless the thread lost its CPU inside that one entry
constexpr std::uint32_t kStride = 61;
// (nogxZ) AURORA_STAGE_CPU_EVERY=1 (with AURORA_STAGE_CPU; a MEASURE only, never in a result's run): every entry of a sampled
// stage is clocked (stride 1), so each row's `max` is the longest of ALL its entries, not of the one in 61 clocked: a single
// stall cannot hide in an unclocked entry. With it AURORA_STAGE_CPU_STALL=US (default 4000): any ONE entry of a stage clocked
// whole (a Scope: the drain, the present, ...) longer than US prints a `[stage-cpu] STALL` line with what this thread's
// stages took inside it (since the thread's last frame turn): which stage, how many entries, the longest
inline std::uint32_t g_stride = kStride;
struct Sampled {
  const char* what;
  bool live;
  std::uint64_t c0 = 0;
  Sampled(const char* w, std::uint32_t& counter) noexcept : what(w), live(false) {
    if (++counter >= g_stride) {
      counter = 0;
      if ((live = on()))
        c0 = tsc();
    }
  }
  ~Sampled() {
    if (live) {
      std::uint64_t c = tsc() - c0;
      c = c > g_overTsc ? c - g_overTsc : 0;
      add(what, c * g_stride, c * g_stride, g_stride, 0, c);
    }
  }
  Sampled(const Sampled&) = delete;
  Sampled& operator=(const Sampled&) = delete;
};
// The same for the parts of one such stage: lap(name) gives the time since the entry or the lap before to `name` (in the
// clocked entry only; an early return drops its last part)
struct Laps {
  bool live;
  std::uint64_t t = 0;
  const char* tail = nullptr;  // (nogxZ) a name for the time from the last lap to the scope's end (an early return's part), if set
  explicit Laps(std::uint32_t& counter) noexcept : live(false) {
    if (++counter >= g_stride) {
      counter = 0;
      if ((live = on()))
        t = tsc();
    }
  }
  void lap(const char* what) noexcept {
    if (live) {
      std::uint64_t c = tsc() - t;
      c = c > g_overTsc ? c - g_overTsc : 0;
      add(what, c * g_stride, c * g_stride, g_stride, 0, c);
      t = tsc();
    }
  }
  ~Laps() {
    if (live && tail != nullptr)
      lap(tail);
  }
  Laps(const Laps&) = delete;
  Laps& operator=(const Laps&) = delete;
};
#define FZR_STAGE_LAPS(var)                             \
  static thread_local std::uint32_t var##Counter_ = 0;  \
  ::aurora::fzr::stagecpu::Laps var { var##Counter_ }
#define FZR_STAGE_SAMPLED(name)                         \
  static thread_local std::uint32_t fzrStageCounter_ = 0; \
  ::aurora::fzr::stagecpu::Sampled fzrStageSampled_ { name, fzrStageCounter_ }
// (the present thread, once a stream frame, after its drain) the blocks' turn; the table every N
void frame_end() noexcept;
}  // namespace aurora::fzr::stagecpu
