#pragma once
#include <cstdlib>
// AURORA_STAGELOG=<file> (off by default, a measuring tool): where a picture's time goes. Named stretches of the render
// threads with their time, and a sampler that reads every thread's scheduler state (running, ready and not given a CPU,
// waiting and why) a few hundred times a second. Reads nothing the race reads and writes nothing it reads.
#include <atomic>
#include <chrono>
#include <cstdint>

#include "../fzr/stagecpu.hpp"  // (nogxT: AURORA_STAGE_CPU: every stretch here is a stage of its thread there too)

namespace aurora::gfx::stagelog {
// AURORA_REDRAW_COST=N (a measuring tool, off by default): where a picture between's own CPU goes on the render worker, in
// thread CPU cycles (not wall time: right on a loaded PC). Every rd_* stretch (the Scopes below) and the stretches added in the
// pass encoder (rd_e_*: bundle runs executed, GX draws drawn directly, custom draws, fzr batch draws, tasks by their label,
// copies) are summed while a picture between is drawn; a `[redraw-cost]` table every N pictures between: us a picture and
// how many a picture, stretches inside one another as the code nests them (rd_picture the whole; rd_tail holds rd_t_*;
// rd_encode holds rd_e_*; Dawn records the picture's commands into Direct3D 12 inside rd_t_submit).
// AURORA_REDRAW_LEAVE=MASK[,MASK...] (with it; the pictures are WRONG, a measure only): the pictures between are drawn in
// turn whole, without the first mask's commands, without the second's, ... (up to 8 masks). A mask leaves out
// 1 the GX bundle runs (fzr batch draws recorded into them too), 2 GX draws drawn directly, 4 custom draws (not batches),
// 8 batch draws drawn directly and those recorded into GX runs (such a run is executed from a second bundle recorded without
// them: encoding.cpp BundleRun::without), 16 tasks that run again (AURORA_REDRAW_LEAVE_TASK=TEXT: only those whose label holds TEXT),
// 32 the between task, 64 texture copies, 128 a render pass of no draw, 256 a render pass that ends in a copy of the EFB
// into a texture (each left out whole: begin, end, resolve and copy: the floor's passes). The table then has a column a mask: whole pictures minus those without the mask,
// that is what the left-out commands cost (rd_picture's row: their encoding and Dawn's recording at the submit together).
namespace cost {
inline std::atomic<int> g_on{-1};  // -1 not read yet, else 0/1
bool start() noexcept;
inline bool on() noexcept {
  int v = g_on.load(std::memory_order_relaxed);
  if (v < 0)
    g_on.store(v = start() ? 1 : 0, std::memory_order_relaxed);
  return v != 0;
}
std::uint64_t cycles() noexcept;  // this thread's own CPU cycles
bool in_picture() noexcept;       // (render worker) between picture_begin and picture_end
void add(const char* what, std::uint64_t cycles, std::uint64_t count = 1) noexcept;  // (counted only in a picture, on its thread)
void picture_begin() noexcept;    // (render worker) a picture between begins: what it leaves out is decided
void picture_end() noexcept;      // ... and ends: the table every N
std::uint32_t leave() noexcept;   // the categories this picture leaves out (0: none, or not in a picture)
bool leave_task(const char* label) noexcept;  // this picture leaves that again-task out
struct Scope {
  const char* what;
  bool live;
  std::uint64_t c0 = 0;
  explicit Scope(const char* w) noexcept : what(w), live(in_picture()) {
    if (live)
      c0 = cycles();
  }
  ~Scope() {
    if (live)
      add(what, cycles() - c0);
  }
};
}  // namespace cost
bool on() noexcept;
void note(const char* what, std::chrono::steady_clock::time_point start, std::uint64_t copy = 0) noexcept;
// A row of a time taken elsewhere (the GPU's, put on this clock: AURORA_RT_GPU_ROWS), in microseconds of steady_clock; kept whatever its length
void row(const char* what, std::uint64_t start_us, std::uint64_t dur_us, std::uint64_t copy) noexcept;
struct Scope {
  const char* what;
  std::uint64_t copy;
  bool live;
  bool costLive;  // (AURORA_REDRAW_COST: an rd_* stretch inside a picture between, its CPU cycles summed)
  bool cpuLive;   // (nogxT, AURORA_STAGE_CPU: the stretch as a stage of its thread, fzr/stagecpu.hpp)
  std::uint64_t c0 = 0, sc0 = 0, st0 = 0;
  std::chrono::steady_clock::time_point start;
  explicit Scope(const char* w, std::uint64_t c = 0) noexcept
  : what(w), copy(c), live(on()), costLive(cost::on() && w[0] == 'r' && w[1] == 'd' && w[2] == '_' && cost::in_picture()), cpuLive(fzr::stagecpu::on()) {
    if (live)
      start = std::chrono::steady_clock::now();
    if (costLive)
      c0 = cost::cycles();
    if (cpuLive)
      sc0 = fzr::stagecpu::cycles(), st0 = fzr::stagecpu::tsc();
  }
  ~Scope() {
    if (cpuLive)
      { const std::uint64_t t = fzr::stagecpu::tsc() - st0; fzr::stagecpu::add(what, fzr::stagecpu::cycles() - sc0, t, 1, 0, t); }
    if (costLive)
      cost::add(what, cost::cycles() - c0);
    if (live)
      note(what, start, copy);
  }
};
// Many short stretches of one thread summed (each far under the 100 us a row of its own needs): one row a frame,
// S,<start_us>,<summed_us>,<what>,<count>, written by sum_row (the summing thread's own, or after it is synchronised with)
struct Sum {
  std::uint64_t ns = 0;
  std::uint32_t n = 0;
};
void sum_row(const char* what, Sum& sum) noexcept;  // writes the row and clears the sum
void sum_row_any(const char* what, Sum& sum) noexcept;  // the same with AURORA_STAGELOG alone (a few stretches a frame)
// The per-draw sums cost the stream thread several ms a frame: only with AURORA_STAGELOG_STREAM=1 (as well as AURORA_STAGELOG)
// (read at the first use, as before: the host may set Aurora's switches after the library's load; but kept in a plain
// relaxed atomic, constant-initialised, not a function's static: ~10 scopes a draw each tested that static's guard,
// ~0.15-0.25 ms of the stream thread a frame with the instrument off; waste-audit AUDIT.md #7)
inline std::atomic<int> g_streamOn{-1};  // -1 not read yet, else 0/1
inline bool stream_on() noexcept {
  int v = g_streamOn.load(std::memory_order_relaxed);
  if (v < 0)
    g_streamOn.store(v = std::getenv("AURORA_STAGELOG_STREAM") != nullptr, std::memory_order_relaxed);
  return v != 0;
}
struct SumScope {
  Sum* sum;
  bool live;
  std::chrono::steady_clock::time_point start;
  explicit SumScope(Sum& s) noexcept : sum(&s), live(stream_on() && on()) {
    if (live)
      start = std::chrono::steady_clock::now();
  }
  ~SumScope() {
    if (live) {
      sum->ns += static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
      ++sum->n;
    }
  }
};
} // namespace aurora::gfx::stagelog
