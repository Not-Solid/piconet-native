// AURORA_STAGE_CPU (stagecpu.hpp): the CPU of a frame by stage and by thread
#include "stagecpu.hpp"
#include "../thread.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <intrin.h>
#elif defined(__x86_64__)
#include <x86intrin.h>
#endif

namespace {
// the time stamp counter, or AArch64's virtual counter (L-ARM.5: a measuring clock only)
inline std::uint64_t tsc_now() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
  return __rdtsc();
#elif defined(__aarch64__)
  std::uint64_t v;
  __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
  return v;
#else
#error "stagecpu.cpp: no counter for this host"
#endif
}
}  // namespace

namespace aurora::fzr::stagecpu {
namespace {
constexpr std::size_t kRows = 96, kThreads = 32;
struct Row {
  std::atomic<const char*> what{nullptr};
  std::atomic<std::uint64_t> cpu[2]{}, wall[2]{}, n[2]{}, bytes[2]{};  // ([1]: in the blocks with the subject off, AURORA_STAGE_CPU_SUBJECT)
  std::atomic<std::uint64_t> longest{0};  // the longest single entry's wall cycles since the last table (both sides; the printer zeroes it)
  std::atomic<std::uint64_t> longestCpu{0};  // (nogxZ) that entry's own CPU cycles when it was clocked whole (a Scope), else 0
  std::uint64_t cur = 0, curN = 0, curMax = 0;  // (nogxZ, the STALL line; the thread's own) wall, entries, longest since its frame turn
  std::uint64_t cpuSaid[2] = {}, wallSaid[2] = {}, nSaid[2] = {}, bytesSaid[2] = {};  // (the printer's)
};
struct Table {
  Row rows[kRows];
  std::atomic<std::size_t> count{0};
  char name[48] = "?";
#ifdef _WIN32
  HANDLE thread = nullptr;
#endif
  std::uint64_t whole = 0;               // (the printer's) the thread's whole cycles at the last block's edge
  std::uint64_t wholeOn = 0, wholeOff = 0;  // ... summed over the blocks on and off since the last table
};
Table* s_tables[kThreads] = {};
std::atomic<std::size_t> s_tableCount{0};
std::mutex s_lock;
thread_local Table* t_table = nullptr;

std::uint64_t s_every = 0, s_block = 0, s_frame = 0, s_from = 0;
std::uint64_t s_framesOn = 0, s_framesOff = 0, s_procOn = 0, s_procOff = 0, s_proc = 0;
std::uint64_t s_edge = 0;  // the frame of the last block's edge
constexpr bool s_subject = false;  // (render1-vk76: AURORA_STAGE_CPU_SUBJECT's block A / B of a change is gone: the clocks' own blocks only)
// (nogxZ) AURORA_STAGE_CPU_EVERY / _STALL / _STALL_AT (stagecpu.hpp): the threshold in cycles (0: no STALL lines) and the stages watched
std::uint64_t s_stallCycles = 0;  // (set at the first entry after the clock's rate is known; s_everyOn: the mode is on)
bool s_everyOn = false;
double s_stallUs = 0;
std::string s_stallAt = ",drain,";
std::uint64_t s_stalls = 0;

Table* table() noexcept {
  if (t_table != nullptr)
    return t_table;
  auto* t = new Table;
#ifdef _WIN32
  DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &t->thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
  PWSTR wide = nullptr;
  if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &wide)) && wide != nullptr) {
    if (wide[0] != 0)
      WideCharToMultiByte(CP_UTF8, 0, wide, -1, t->name, sizeof t->name, nullptr, nullptr);
    LocalFree(wide);
  }
  if (t->name[0] == '?')
    std::snprintf(t->name, sizeof t->name, "thread %lu", static_cast<unsigned long>(GetCurrentThreadId()));
#endif
  std::lock_guard g{s_lock};
  const std::size_t i = s_tableCount.load(std::memory_order_relaxed);
  if (i < kThreads) {
    s_tables[i] = t;
    s_tableCount.store(i + 1, std::memory_order_release);
  }
  return t_table = t;
}
// (nogxZ) ONE watched entry over the threshold: what this thread's stages took since its frame turn (its own entry among them)
void stall(Row* r, std::uint64_t wall, std::uint64_t cpu) noexcept {
  const char* what = r->what.load(std::memory_order_relaxed);
  std::string key = std::string(",") + what + ",";
  if (s_stallAt.find(key) == std::string::npos)
    return;
  const double perNs = thread::cpu_cycles_per_ns();
  if (perNs <= 0)
    return;
  ++s_stalls;
  Table* t = table();
  std::string out;
  char b[256];
  std::snprintf(b, sizeof b, "[stage-cpu] STALL %llu: %s ONE entry %.1f us wall, own CPU %.1f us, at stream frame %llu (thread %s%s); inside, since the thread's frame turn:",
                (unsigned long long)s_stalls, what, static_cast<double>(wall) / perNs / 1e3, cpu != wall ? static_cast<double>(cpu) / perNs / 1e3 : -1.0,
                (unsigned long long)s_frame + 1, t->name,
                !s_subject ? "" : (g_side.load(std::memory_order_relaxed) & 1) != 0 ? ", the subject off" : ", the subject on");
  out += b;
  const std::size_t rows = t->count.load(std::memory_order_relaxed);
  for (std::size_t k = 0; k < rows; ++k) {
    const Row& x = t->rows[k];
    if (x.curN == 0 || &x == r || x.cur < static_cast<std::uint64_t>(50.0 * 1e3 * perNs))
      continue;  // (stages under 50 us in all left out)
    std::snprintf(b, sizeof b, " %s %.1f us (%llu, longest %.1f);", x.what.load(std::memory_order_relaxed), static_cast<double>(x.cur) / perNs / 1e3,
                  (unsigned long long)x.curN, static_cast<double>(x.curMax) / perNs / 1e3);
    out += b;
  }
  out += '\n';
  std::fwrite(out.data(), 1, out.size(), stderr);
}
Row* row_of(Table* t, const char* what) noexcept {
  const std::size_t n = t->count.load(std::memory_order_relaxed);
  for (std::size_t i = 0; i < n; ++i)
    if (t->rows[i].what.load(std::memory_order_relaxed) == what)
      return &t->rows[i];
  for (std::size_t i = 0; i < n; ++i)
    if (std::strcmp(t->rows[i].what.load(std::memory_order_relaxed), what) == 0)
      return &t->rows[i];
  if (n == kRows)
    return nullptr;
  t->rows[n].what.store(what, std::memory_order_relaxed);
  t->count.store(n + 1, std::memory_order_release);
  return &t->rows[n];
}
std::uint64_t whole_of(const Table* t) noexcept {
#ifdef _WIN32
  ULONG64 c = 0;
  if (t->thread != nullptr)
    QueryThreadCycleTime(t->thread, &c);
  return c;
#else
  (void)t;
  return 0;
#endif
}
std::uint64_t process_cycles() noexcept {
#ifdef _WIN32
  ULONG64 c = 0;
  QueryProcessCycleTime(GetCurrentProcess(), &c);
  return c;
#else
  return 0;
#endif
}
// a block's edge: every thread's whole cycles and the process's since the edge before go to the block's side
void edge(bool wasOn) noexcept {
  const std::uint64_t frames = s_frame - s_edge;
  s_edge = s_frame;
  const std::uint64_t p = process_cycles();
  (wasOn ? s_procOn : s_procOff) += p - s_proc;
  (wasOn ? s_framesOn : s_framesOff) += frames;
  s_proc = p;
  const std::size_t n = s_tableCount.load(std::memory_order_acquire);
  for (std::size_t i = 0; i < n; ++i) {
    Table* t = s_tables[i];
    const std::uint64_t w = whole_of(t);
    if (t->whole != 0)
      (wasOn ? t->wholeOn : t->wholeOff) += w - t->whole;
    t->whole = w;
  }
}
void say() noexcept {
  const double perNs = thread::cpu_cycles_per_ns();
  if (perNs <= 0 || s_framesOn == 0)
    return;
  const auto us = [&](std::uint64_t c, std::uint64_t frames) { return frames != 0 ? static_cast<double>(c) / perNs / 1e3 / static_cast<double>(frames) : 0.0; };
  std::string out;
  char b[320];
  std::snprintf(b, sizeof b, "[stage-cpu] stream frames %llu-%llu (%llu with the clocks on): us a stream frame; a stage: its own CPU | its wait | entries a frame | bytes a frame | LONGEST single entry us (wall)\n",
                (unsigned long long)s_from + 1, (unsigned long long)s_frame, (unsigned long long)s_framesOn);
  out += b;
  const std::size_t n = s_tableCount.load(std::memory_order_acquire);
  for (std::size_t i = 0; i < n; ++i) {
    Table* t = s_tables[i];
    const std::size_t rows = t->count.load(std::memory_order_acquire);
    bool any = false;
    for (std::size_t k = 0; k < rows && !any; ++k)
      any = t->rows[k].n[0].load(std::memory_order_relaxed) != t->rows[k].nSaid[0];
    if (!any && us(t->wholeOn, s_framesOn) < 20.0)
      continue;
    std::snprintf(b, sizeof b, "[stage-cpu] THREAD %-28s whole %8.1f\n", t->name, us(t->wholeOn, s_framesOn));
    out += b;
    for (std::size_t k = 0; k < rows; ++k) {
      Row& r = t->rows[k];
      const std::uint64_t cpu = r.cpu[0].load(std::memory_order_relaxed), wall = r.wall[0].load(std::memory_order_relaxed),
                          cnt = r.n[0].load(std::memory_order_relaxed), bytes = r.bytes[0].load(std::memory_order_relaxed);
      const std::uint64_t cpu1 = r.cpu[1].load(std::memory_order_relaxed), cnt1 = r.n[1].load(std::memory_order_relaxed);
      if (cnt == r.nSaid[0] && bytes == r.bytesSaid[0] && cnt1 == r.nSaid[1])
        continue;
      const std::uint64_t dc = cpu - r.cpuSaid[0], dw = wall - r.wallSaid[0];
      std::snprintf(b, sizeof b, "[stage-cpu]   %-26s %8.1f | %8.1f | %8.2f | %10.0f", r.what.load(std::memory_order_relaxed), us(dc, s_framesOn),
                    us(dw > dc ? dw - dc : 0, s_framesOn), static_cast<double>(cnt - r.nSaid[0]) / static_cast<double>(s_framesOn),
                    static_cast<double>(bytes - r.bytesSaid[0]) / static_cast<double>(s_framesOn));
      out += b;
      if (const std::uint64_t one = r.longest.exchange(0, std::memory_order_relaxed); one != 0) {
        std::snprintf(b, sizeof b, " | max %9.1f", static_cast<double>(one) / perNs / 1e3);
        out += b;
        if (const std::uint64_t oc = r.longestCpu.exchange(0, std::memory_order_relaxed); oc != 0 && s_everyOn) {
          std::snprintf(b, sizeof b, " (own CPU %.1f)", static_cast<double>(oc) / perNs / 1e3);  // (nogxZ: the longest entry's own CPU: under EVERY only)
          out += b;
        }
      } else {
        out += " | max         -";
      }
      if (s_subject && s_framesOff != 0) {  // (the same stage in the blocks with the subject off: its CPU and entries a frame)
        std::snprintf(b, sizeof b, " | off %8.1f | %8.2f", us(cpu1 - r.cpuSaid[1], s_framesOff), static_cast<double>(cnt1 - r.nSaid[1]) / static_cast<double>(s_framesOff));
        out += b;
      }
      out += '\n';
      r.cpuSaid[0] = cpu, r.wallSaid[0] = wall, r.nSaid[0] = cnt, r.bytesSaid[0] = bytes, r.cpuSaid[1] = cpu1, r.nSaid[1] = cnt1;
    }
  }
  if (s_block != 0 && s_framesOff != 0) {
    std::snprintf(b, sizeof b, "[stage-cpu] %s (blocks of %llu frames, %llu frames on, %llu off), whole CPU us a frame, %s on / off: the process %.1f / %.1f (%+.1f)",
                  s_subject ? "THE SUBJECT" : "THE INSTRUMENT'S OWN COST", (unsigned long long)s_block, (unsigned long long)s_framesOn, (unsigned long long)s_framesOff, s_subject ? "the subject" : "clocks", us(s_procOn, s_framesOn), us(s_procOff, s_framesOff),
                  us(s_procOn, s_framesOn) - us(s_procOff, s_framesOff));
    out += b;
    for (std::size_t i = 0; i < n; ++i) {
      const Table* t = s_tables[i];
      if (us(t->wholeOn, s_framesOn) < 100.0)
        continue;
      std::snprintf(b, sizeof b, "; %s %.1f / %.1f", t->name, us(t->wholeOn, s_framesOn), us(t->wholeOff, s_framesOff));
      out += b;
    }
    out += '\n';
  } else {
    std::snprintf(b, sizeof b, "[stage-cpu] the process's whole CPU: %.1f us a stream frame\n", us(s_procOn, s_framesOn));
    out += b;
  }
  std::fwrite(out.data(), 1, out.size(), stderr);
  for (std::size_t i = 0; i < n; ++i)
    s_tables[i]->wholeOn = s_tables[i]->wholeOff = 0;
  s_framesOn = s_framesOff = s_procOn = s_procOff = 0;
  s_from = s_frame;
}
bool start_once() noexcept {
  const char* v = std::getenv("AURORA_STAGE_CPU");
  s_every = v != nullptr ? std::strtoull(v, nullptr, 10) : 0;
  if (s_every == 0) {
    g_state.store(0, std::memory_order_relaxed);
    return false;
  }
  if (const char* b = std::getenv("AURORA_STAGE_CPU_AB"); b != nullptr)
    s_block = std::strtoull(b, nullptr, 10);
  // (nogxZ) EVERY entry clocked, and the STALL lines
  // AURORA_STAGE_CPU_STALL=US without EVERY: the STALL lines only, for the stages clocked at every entry anyway (Scope: the drain,
  // au_present...), the sampled ones still 1 in 61 (EVERY's per-command clocks double the drain's own CPU: Z-M2, 12 ms a frame)
  const char* every = std::getenv("AURORA_STAGE_CPU_EVERY");
  const bool everyAll = every != nullptr && every[0] == '1';
  if (everyAll || std::getenv("AURORA_STAGE_CPU_STALL") != nullptr) {
    if (everyAll)
      g_stride = 1;
    const char* st = std::getenv("AURORA_STAGE_CPU_STALL");
    const double us = st != nullptr ? std::strtod(st, nullptr) : 4000.0;
    s_everyOn = true, s_stallUs = us;  // (the threshold in cycles at the first entry: the clock's rate is not known yet here)
    if (const char* at = std::getenv("AURORA_STAGE_CPU_STALL_AT"); at != nullptr && at[0] != '\0')
      s_stallAt = std::string(",") + at + ",";
    std::fprintf(stderr, "[stage-cpu] %s; STALL lines for one entry of %s over %.0f us\n",
                 everyAll ? "EVERY entry clocked (stride 1: a measure, not a result's run)" : "the sampled stages 1 in 61 (no EVERY)", s_stallAt.c_str(), us);
  }
  (void)thread::thread_cpu_cycles();  // (the anchor of cycles to time, now)
  std::uint64_t oc = ~0ull, ot = ~0ull;
  for (int i = 0; i < 256; ++i) {
    const std::uint64_t c0 = thread::thread_cpu_cycles(), c1 = thread::thread_cpu_cycles(), t0 = tsc_now(), t1 = tsc_now();
    oc = c1 - c0 < oc ? c1 - c0 : oc, ot = t1 - t0 < ot ? t1 - t0 : ot;
  }
  g_overCycles = oc, g_overTsc = ot;
  s_proc = process_cycles();
  g_state.store(1, std::memory_order_relaxed);
  std::fprintf(stderr, "[stage-cpu] on: a table every %llu stream frames%s; two clock reads with nothing between: the thread's own count %llu cycles, the time stamp counter %llu (taken off every stage)\n",
               (unsigned long long)s_every, s_block != 0 ? "; its own cost by blocks with the clocks on and off" : "", (unsigned long long)oc, (unsigned long long)ot);
  return true;
}
}  // namespace

bool start() noexcept {
  static const bool v = start_once();
  return v;
}
std::uint64_t cycles() noexcept { return thread::thread_cpu_cycles(); }
std::uint64_t tsc() noexcept { return tsc_now(); }
void add(const char* what, std::uint64_t cpu, std::uint64_t wall, std::uint64_t n, std::uint64_t bytes, std::uint64_t one) noexcept {
  if (Row* r = row_of(table(), what)) {
    // (the thread's own sums: a plain load and store each, no locked add; the printer reads them as they are)
    const int side = g_side.load(std::memory_order_relaxed) & 1;
    r->cpu[side].store(r->cpu[side].load(std::memory_order_relaxed) + cpu, std::memory_order_relaxed);
    r->wall[side].store(r->wall[side].load(std::memory_order_relaxed) + wall, std::memory_order_relaxed);
    r->n[side].store(r->n[side].load(std::memory_order_relaxed) + n, std::memory_order_relaxed);
    if (bytes != 0)
      r->bytes[side].store(r->bytes[side].load(std::memory_order_relaxed) + bytes, std::memory_order_relaxed);
    if (one != kNoOne && one > r->longest.load(std::memory_order_relaxed)) {
      r->longest.store(one, std::memory_order_relaxed);  // (a zeroing by the printer between may be lost: a window's longest, not exact)
      if (s_everyOn)
        r->longestCpu.store(n == 1 && cpu != wall ? cpu : 0, std::memory_order_relaxed);
    }
    if (s_everyOn) {
      if (s_stallCycles == 0) {
        const double perNs = thread::cpu_cycles_per_ns();
        if (perNs > 0)
          s_stallCycles = static_cast<std::uint64_t>(s_stallUs * 1e3 * perNs);
      }
      r->cur += wall, r->curN += n;
      if (one != kNoOne && one > r->curMax)
        r->curMax = one;
      if (s_stallCycles != 0 && n == 1 && one != kNoOne && one > s_stallCycles)
        stall(r, one, cpu);
    }
  }
}
void frame_end() noexcept {
  const int state = g_state.load(std::memory_order_relaxed);
  if (state <= 0)
    return;
  ++s_frame;
  if (s_everyOn) {  // (nogxZ) the calling thread's STALL buckets begin again
    Table* t = table();
    const std::size_t rows = t->count.load(std::memory_order_relaxed);
    for (std::size_t k = 0; k < rows; ++k)
      t->rows[k].cur = t->rows[k].curN = t->rows[k].curMax = 0;
  }
  const bool wasOn = s_subject ? g_side.load(std::memory_order_relaxed) == 0 : state == 1;
  if (s_block != 0 && s_frame % s_block == 0) {
    edge(wasOn);
    if (s_subject)
      g_side.store(wasOn ? 1 : 0, std::memory_order_relaxed);
    else
      g_state.store(wasOn ? 2 : 1, std::memory_order_relaxed);
  }
  if (s_frame % s_every == 0) {
    if (s_edge != s_frame)
      edge(wasOn);
    say();
  }
}
}  // namespace aurora::fzr::stagecpu
