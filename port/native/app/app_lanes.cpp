// app_lanes.cpp: the lanes' audit (app_lanes.h): what a batch's jobs share in game memory.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "app_lanes.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
#endif

#if defined(_WIN32)
#define APP_PROGRAM_ABI __attribute__((sysv_abi))
#else
#define APP_PROGRAM_ABI
#endif

extern "C" {
extern __thread uint8_t* ppc_mem_bias;
extern void(APP_PROGRAM_ABI* sim_audit_hook)(const void* p, unsigned n, int w, const void* pc);
}

namespace lanes
{
namespace
{
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

// ---- the audit ----
constexpr u32 LO = 0x80000000u, HI = 0x81860000u;  // main memory and the data window
constexpr u32 BYTES = HI - LO, WORDS = BYTES / 4;
enum Kind : u8 { RAW, WAR, WAW, OUTSIDE, CROSS, INTO_LATER, INTO_EARLIER, READ_LATER, READ_EARLIER, KINDS };
constexpr const char* KIND_NAMES[KINDS] = {"read after an earlier job's write", "write after an earlier job's read",
                                       "write after an earlier job's write", "a write outside the job's own records",
                                       "a read of another machine's records",
                                       // (the last four: another machine's records by where its job is in the batch)
                                       "a write into a later job's machine", "a write into an earlier job's machine",
                                       "a read of a later job's machine", "a read of an earlier job's machine"};
struct Pair
{
  u64 count = 0, batches = 0;
  u32 last_batch = 0;
  u32 first_j = 0, first_k = 0;  // the first time: the two jobs' machines (the one job's for OUTSIDE and CROSS)
};
struct Audit
{
  bool on = false;
  std::vector<u16> writer;    // a byte's last writer in this batch: (stamp & 0x7FF) << 5 | job + 1
  std::vector<u16> rst;       // the batch a word's readers are of
  std::vector<u32> readers;   // a bit a job
  std::vector<u8> rmask;      // the bytes they read
  std::vector<u32> wpc, rpc;  // the last write's place, the batch's first read's
  std::vector<u8> owner;      // machine + 1 whose records hold the word (the batch's layout), 0 none
  std::vector<u32> owned;     // the words owner marks (cleared at the next batch)
  u16 stamp = 0;
  u32 batch_no = 0, jobs = 0, node_word = 0;
  u32 machine[32] = {};
  int at[32] = {};  // a machine's job in this batch (-1: none)
  u64 kinds[KINDS] = {};
  u32 written_into = 0;  // machines (a bit each) an earlier job of this batch wrote into
  u64 put_back = 0, put_back_written = 0;
  int job = -1;
  u64 batches = 0, job_runs = 0, accesses = 0, node_reads = 0, wide = 0;
  std::map<std::tuple<u8, u32, u32, u32>, Pair> pairs;  // (kind, word, earlier pc, later pc)
  u64 dropped = 0;
};
Audit s_audit;
// the job this thread runs (-1: none): only the game's thread sets it, so the rollback worker's threads, whose steps
// reach the same hook in a measuring build, count nothing (their accesses at once with a batch's corrupted the pairs)
thread_local int t_job = -1;

u32 Pc(const void* pc)
{
  const auto v = reinterpret_cast<std::uintptr_t>(pc);
  return v > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<u32>(v);
}

void Note(u8 kind, u32 w, u32 earlier_job, u32 pc1, u32 pc2)
{
  Audit& a = s_audit;
  const auto key = std::make_tuple(kind, LO + w * 4, pc1, pc2);
  auto it = a.pairs.find(key);
  if (it == a.pairs.end())
  {
    if (a.pairs.size() >= 200000)
    {
      ++a.dropped;
      return;
    }
    it = a.pairs.emplace(key, Pair{}).first;
    it->second.first_j = a.machine[earlier_job & 31];
    it->second.first_k = a.machine[a.job & 31];
  }
  Pair& p = it->second;
  ++p.count;
  if (p.last_batch != a.batch_no)
  {
    p.last_batch = a.batch_no;
    ++p.batches;
  }
}

APP_PROGRAM_ABI void Hook(const void* p, unsigned n, int write, const void* pc)
{
  Audit& a = s_audit;
  if (t_job < 0 || n == 0)
    return;
  const std::uintptr_t off = reinterpret_cast<std::uintptr_t>(p) - reinterpret_cast<std::uintptr_t>(ppc_mem_bias);
  if (off >= 0x100000000ull)
    return;
  const u32 g = static_cast<u32>(off);
  if (g < LO || g >= HI)
    return;
  ++a.accesses;
  if (n > 64)
    ++a.wide;
  const u32 k = static_cast<u32>(a.job), bit = 1u << k, me = a.machine[k] + 1;
  const u16 mine = static_cast<u16>((a.stamp & 0x7FFu) << 5 | (k + 1));
  const u32 at = Pc(pc);
  const u32 end = static_cast<u32>(std::min<u64>(static_cast<u64>(g) + n, HI));
  if (!write && a.node_word >= g && a.node_word < end)
    ++a.node_reads;
  for (u32 b = g; b < end;)
  {
    const u32 w = (b - LO) / 4, base = LO + w * 4;
    const u32 hi = std::min<u32>(end, base + 4);
    u8 m = 0;
    u32 other = 0;  // a byte of it another job of this batch wrote (job + 1)
    for (u32 x = b; x < hi; ++x)
    {
      m |= static_cast<u8>(1u << (x - base));
      const u16 v = a.writer[x - LO];
      if ((v >> 5) == (a.stamp & 0x7FFu) && v != mine && (v & 31) != 0)
        other = v & 31;
    }
    b = hi;
    const u8 own = a.owner[w];
    if (!write)
    {
      if (other != 0)
        Note(RAW, w, other - 1, a.wpc[w], at);
      if (own != 0 && own != me)
      {
        Note(CROSS, w, k, 0, at);
        const int j = a.at[(own - 1) & 31];
        if (j >= 0)
        {
          const u8 kind = j > static_cast<int>(k) ? READ_LATER : READ_EARLIER;
          ++a.kinds[kind];
          Note(kind, w, static_cast<u32>(j), 0, at);
        }
      }
      if (a.rst[w] != a.stamp)
      {
        a.rst[w] = a.stamp;
        a.readers[w] = 0;
        a.rmask[w] = 0;
        a.rpc[w] = at;
      }
      a.readers[w] |= bit;
      a.rmask[w] |= m;
      continue;
    }
    if (other != 0)
      Note(WAW, w, other - 1, a.wpc[w], at);
    if (a.rst[w] == a.stamp && (a.readers[w] & ~bit) != 0 && (a.rmask[w] & m) != 0)
      Note(WAR, w, static_cast<u32>(__builtin_ctz(a.readers[w] & ~bit)), a.rpc[w], at);
    if (own != me)
      Note(OUTSIDE, w, k, 0, at);
    if (own != 0 && own != me)
    {
      const int j = a.at[(own - 1) & 31];
      if (j >= 0)
      {
        const u8 kind = j > static_cast<int>(k) ? INTO_LATER : INTO_EARLIER;
        ++a.kinds[kind];
        if (kind == INTO_LATER)
          a.written_into |= 1u << ((own - 1) & 31);
        Note(kind, w, static_cast<u32>(j), 0, at);
      }
    }
    for (u32 x = base; x < base + 4; ++x)
      if (m >> (x - base) & 1)
        a.writer[x - LO] = mine;
    a.wpc[w] = at;
  }
}
}  // namespace

bool AuditOn()
{
  static const int on = [] {
    if (std::getenv("APP_LANE_AUDIT") == nullptr)
      return 0;
    // (the hook is told only by a build whose tree, ppc/ and sim/ have SIM_MEM_AUDIT: an ordinary build counts none)
    Audit& a = s_audit;
    a.writer.assign(BYTES, 0);
    a.rst.assign(WORDS, 0);
    a.readers.assign(WORDS, 0);
    a.rmask.assign(WORDS, 0);
    a.wpc.assign(WORDS, 0);
    a.rpc.assign(WORDS, 0);
    a.owner.assign(WORDS, 0);
    a.on = true;
    sim_audit_hook = Hook;
    std::fprintf(stderr, "fzgx: lanes: the audit is on (APP_LANE_AUDIT): every access of main memory and the data window "
                         "by a batch's jobs, word by word\n");
    return 1;
  }();
  return on != 0;
}

void AuditBatch(uint32_t jobs, const uint32_t* machine, uint32_t node_word, const Owned* owned, uint32_t owned_n)
{
  Audit& a = s_audit;
  if (!a.on)
    return;
  ++a.stamp;
  if ((a.stamp & 0x7FFu) == 0)  // (the bytes' writers hold 11 bits of it)
  {
    std::fill(a.writer.begin(), a.writer.end(), 0);
    ++a.stamp;
  }
  if (a.stamp == 0)
  {
    std::fill(a.rst.begin(), a.rst.end(), 0);
    a.stamp = 1;
  }
  ++a.batch_no;
  ++a.batches;
  a.jobs = std::min<u32>(jobs, 32);
  for (int& j : a.at)
    j = -1;
  a.written_into = 0;
  for (u32 k = 0; k < a.jobs; ++k)
  {
    a.machine[k] = machine[k];
    a.at[machine[k] & 31] = static_cast<int>(k);
  }
  a.node_word = node_word;
  a.job = -1;
  for (u32 w : a.owned)
    a.owner[w] = 0;
  a.owned.clear();
  for (u32 i = 0; i < owned_n; ++i)
  {
    const Owned& o = owned[i];
    if (o.address < LO || o.address >= HI)
      continue;
    for (u32 w = (o.address - LO) / 4; w <= (std::min<u32>(o.address + o.size, HI) - 1 - LO) / 4; ++w)
    {
      a.owner[w] = static_cast<u8>(o.machine + 1);
      a.owned.push_back(w);
    }
  }
}

void AuditJob(int k)
{
  Audit& a = s_audit;
  if (!a.on)
    return;
  a.job = k < 32 ? k : -1;
  t_job = a.job;
  if (k >= 0)
    ++a.job_runs;
}

void AuditPutBack(int k)
{
  Audit& a = s_audit;
  if (!a.on || k < 0 || k >= 32)
    return;
  ++a.put_back;
  if (a.written_into >> (a.machine[k] & 31) & 1)
    ++a.put_back_written;
}

void AuditReport(const std::function<std::string(uint32_t)>& name)
{
  Audit& a = s_audit;
  if (!a.on || a.batches == 0)
    return;
  std::fprintf(stderr, "fzgx: lanes audit: %llu batch runs, %llu jobs, %llu accesses of main memory and the window "
                       "(%llu wider than 64 bytes); the manager's node word read %llu times; %zu pairs of places%s\n",
               static_cast<unsigned long long>(a.batches), static_cast<unsigned long long>(a.job_runs),
               static_cast<unsigned long long>(a.accesses), static_cast<unsigned long long>(a.wide),
               static_cast<unsigned long long>(a.node_reads), a.pairs.size(), a.dropped ? " (some dropped: over 200000)" : "");
  std::fprintf(stderr, "fzgx: lanes audit: jobs put back %llu, of them after an earlier job's write into their machine %llu\n",
               static_cast<unsigned long long>(a.put_back), static_cast<unsigned long long>(a.put_back_written));
  for (int kind = INTO_LATER; kind < KINDS; ++kind)
    std::fprintf(stderr, "fzgx: lanes audit: accesses that are %s: %llu\n", KIND_NAMES[kind],
                 static_cast<unsigned long long>(a.kinds[kind]));
  std::vector<std::pair<std::tuple<u8, u32, u32, u32>, Pair>> v(a.pairs.begin(), a.pairs.end());
  std::sort(v.begin(), v.end(), [](const auto& x, const auto& y) { return x.second.count > y.second.count; });
  for (const auto& [key, p] : v)
  {
    const auto [kind, word, pc1, pc2] = key;
    std::fprintf(stderr, "fzgx: lanes audit: %s: %08X (%s), places %08X then %08X, %llu times in %llu batches (first: "
                         "machine %u then %u)\n",
                 KIND_NAMES[kind], word, name(word).c_str(), pc1, pc2, static_cast<unsigned long long>(p.count),
                 static_cast<unsigned long long>(p.batches), p.first_j, p.first_k);
  }
}

// ---- the threads ----
namespace
{
u64 Ns()
{
  return static_cast<u64>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
// Made once and never freed: a helper may still be asleep on it while the process ends (statics are destroyed before
// the threads are stopped).
struct Pool
{
  std::mutex m;
  std::condition_variable go, done;
  u64 generation = 0;  // a run's number: a helper whose last run is older works
  unsigned n = 0;      // the lanes of the run
  void (*work)(unsigned, void*) = nullptr;
  void* arg = nullptr;
  unsigned left = 0;  // helpers still working on the run
  u64 woke_at = 0;    // the run's start (Ns)
  unsigned made = 0;  // helpers made: lanes 1..made
  std::atomic<u64> runs{0}, wake_ns{0}, busy_ns{0}, wait_ns{0};
};
Pool& P()
{
  static Pool* const p = new Pool;
  return *p;
}

void Helper(unsigned lane)
{
  Pool& p = P();
  u64 seen = 0;
  std::unique_lock lock(p.m);
  for (;;)
  {
    p.go.wait(lock, [&] { return p.generation != seen && lane < p.n; });
    seen = p.generation;
    void (*const work)(unsigned, void*) = p.work;
    void* const arg = p.arg;
    const u64 woke = p.woke_at;
    lock.unlock();
    const u64 t0 = Ns();
    p.wake_ns += t0 - woke;
    work(lane, arg);
    p.busy_ns += Ns() - t0;
    lock.lock();
    if (--p.left == 0)
      p.done.notify_one();
  }
}
}  // namespace

void Run(unsigned n, void (*work)(unsigned lane, void* arg), void* arg)
{
  Pool& p = P();
  n = std::min(std::max(n, 1u), MOST);
  {
    std::lock_guard lock(p.m);
    for (; p.made + 1 < n; ++p.made)
      std::thread(&Helper, p.made + 1).detach();  // (kept for the process: asleep between runs)
    p.n = n;
    p.work = work;
    p.arg = arg;
    p.left = n - 1;
    p.woke_at = Ns();
    ++p.generation;
  }
  if (n > 1)
    p.go.notify_all();
  work(0, arg);
  const u64 t0 = Ns();
  {
    std::unique_lock lock(p.m);
    p.done.wait(lock, [&] { return p.left == 0; });
  }
  p.wait_ns += Ns() - t0;
  ++p.runs;
}

unsigned Usable()
{
  unsigned threads = std::thread::hardware_concurrency();
#if defined(_WIN32)
  DWORD_PTR process = 0, system = 0;
  if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) != 0 && process != 0)
  {
    const unsigned mask = static_cast<unsigned>(std::popcount(static_cast<unsigned long long>(process)));
    threads = threads == 0 ? mask : std::min(threads, mask);
  }
#endif
  return threads == 0 ? 1 : threads;
}

Times Took()
{
  const Pool& p = P();
  return {p.runs.load(), p.wake_ns.load(), p.busy_ns.load(), p.wait_ns.load()};
}
}  // namespace lanes
