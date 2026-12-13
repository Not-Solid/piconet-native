// app_partial.cpp: per-machine rollback in the native program: the recomp adapter's lanes_partial*.cpp
// (port/moderngekko/src/lanes_partial.h has the rules) as the native host's. A step run again after a rollback runs
// only the machines a late input can change. The machines' task (fn_1_83858, a call for each machine in a step) is
// handed to this file by the native task walk (sim_frame.c, sim_machines_task) at its first call of a step: the
// batch of its calls in a row, every job run or put back at once, as the adapter does at the task runner's first call
// (lanes_partial_call.cpp PartialCall); the walk's later calls of the batch find their job done. A machine runs if
//   - its input row (or the step before's) differs from the step's last run, or any byte of its records differs
//     (block, progress record, the four track records, segment, driver block, car object, countdown word, a game
//     mode's records: LayOut), or
//   - a locked-cache byte it read last time (before writing it) holds another value now, or
//   - its call is the batch's last (racer 0's: the stand-in routine does the frame's own work there), or
//   - its last run did what a put-back cannot give back (a block copy out of the locked cache, an access of the cache
//     the record did not see, a word of the guard written), or the course objects' flags it starts from differ from
//     its last run's (the guard: from then on every later job of the batch runs), or
//   - an earlier job of the batch wrote into its records before its turn (a hit, a computer driver: the records differ
//     from the batch's start at its turn; not the adapter's rule, a native addition of 2026-11-21).
// Every other machine is put back as the step's last run left it: its records, and the locked-cache bytes it wrote.
//
// The locked cache's record (the adapter's lane cache and Track, lanes_hooks.cpp). In the recomp the module records
// every access of its second window itself (DOLRECOMP_MEM2_TRACK). Natively the cache is plain memory in the arena
// (guest 0xE0000000) reached through pointers like any other, so for a batch its first 16 KiB become a buffer of this
// file's (the lane) and the arena's cache pages are made inaccessible: the memory rule's accessors in the units named
// by sim/lc-tracked.tsv (SIM_LC_TRACKED, sim_mem.h) test every access for the cache and are served from the lane, the
// bytes recorded as the adapter's Track records them (read before written, with the value; written); any other access
// of the cache in a batch faults, the fault gives the arena its cache back from the lane, and the batch's jobs from
// that one on are not recorded: they run in every later run of their step (the adapter's rule for what a put-back
// cannot give back). A test at every access of every unit made the steps three times as slow, so only the units a
// batch reaches the cache through are tested (the faults' log, APP_PARTIAL_FAULTS, names the others).
//
// Where native differs from the adapter otherwise, and why:
//   - Registers, cycles, the condition register, the floating-point status and the task runner's return slot: the
//     adapter's jobs are PowerPC code on a lane and a put-back gives their registers back; natively a job is a C call
//     that returns, the race runs in one fixed float mode (FPSCR[NI], round to nearest: sim_step.c) with no status
//     bits a step reads, and no guest stack is written. Nothing of these exists to give back or compare.
//   - An instruction left to the interpreter (the adapter's HandOff): native code has none.
//   - "writes" (the tracer of every word a job writes outside its records): not ported; "check" is.
// It runs in a race of the core's session (a relay's, a playback's, a practice's), never in a background race or the
// menu's demo (they have no rollback, and two races share this process: app_races.h).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include <atomic>
#include "host_cpu.h"  // host_fpmode_get/set, host_uc_call (L-ARM.5)

#if defined(_WIN32)
#include <windows.h>
#else
#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <ucontext.h>
#endif

#include "fzgx/core.h"
#include "fzgx/guest.h"
#include "internal.h"  // (TheOptions)

#include "app_core.h"
#include "app_kdiag.h"
#include "app_lanes.h"
#include "sim_lanes.h"  // (SIM_LANE_*: the serial points)
#include "sim_lc.h"  // (sim_lc_rec_t: the record the tracked units' inline path reads, sim_mem.h)

#if defined(_WIN32)
#define APP_PROGRAM_ABI __attribute__((sysv_abi))
#else
#define APP_PROGRAM_ABI
#endif

extern "C" {
app_kd_handler app_kd_lanes;  // (app_kdiag.h: FaultHandler's counts and Protect's, read by app_kdiag.cpp)
APP_PROGRAM_ABI uint32_t sim_inst_size(void);
APP_PROGRAM_ABI void sim_inst_save(uint8_t* to);
APP_PROGRAM_ABI void sim_inst_load(const uint8_t* from);
extern __thread uint8_t* ppc_mem_bias;
extern __thread uint8_t* sim_lc_from;  // sim_mem.h: the batch's cache (the lane's record), and the record's function
extern void*(APP_PROGRAM_ABI* sim_lc_hook)(const void* p, unsigned size, int write);
extern int(APP_PROGRAM_ABI* sim_lc_move_hook)(uint32_t dst, uint32_t src, const uint8_t* idx, unsigned n, uint32_t canon);
APP_PROGRAM_ABI uint32_t sim_lc_canon(uint32_t bits);  // ppc_mem.c: ppc_canon_bits, the matrix library's copies' rule
extern __thread sim_lc_rec_t* sim_lc_rec;  // ppc_mem.c: the running thread's lane's buffer and bits (sim_mem.h's inline path)
// sim_lanes.h: a lane's serial points, and its own seat setting
extern __thread void(APP_PROGRAM_ABI* sim_lane_hook)(int why);
extern __thread void(APP_PROGRAM_ABI* sim_lane_copy_hook)(const void* dst, uint32_t n);  // ppc_mem.c
extern __thread int sim_lane_setting_used;
APP_PROGRAM_ABI void sim_rule_lane_setting_put(void);
// sim_arena.h and sim_inst.h's, with the program's convention (as app_worker.cpp declares them)
struct sim_arena;
struct sim_ctx
{
  void* sp;
  void *stack_lo, *stack_hi;
};
APP_PROGRAM_ABI void sim_ctx_make(sim_ctx* c, void* lo, void* hi, void(APP_PROGRAM_ABI* entry)(void*), void* arg);
APP_PROGRAM_ABI void sim_ctx_switch(sim_ctx* from, sim_ctx* to);
APP_PROGRAM_ABI void app_os_worker_state(uint64_t* time, uint32_t* irq);  // app_os.c
APP_PROGRAM_ABI void app_frame_for_lanes(double* out);  // app_main.c: the frame's times, for the lanes' rule
APP_PROGRAM_ABI void app_os_worker_begin(uint64_t time, uint32_t irq);
extern __thread sim_arena* app_arena;
extern __thread int app_race_background;
extern __thread int sim_on_worker;  // sim_arena.h: this thread runs the rollback worker's steps (app_worker.cpp)
APP_PROGRAM_ABI void* sim_fn_host(uint32_t retail);
extern __thread uint64_t app_lc_stores;  // app_os.c (per thread): LCStoreBlocks' copies out of the locked cache, counted
}

namespace
{
using namespace fzgx;

constexpr u32 CARS = 30, MOST_JOBS = 32, KEEP = 32, NONE = 0xFFFFFFFF, ROW = 6;
constexpr u32 TASK = game::REL_TEXT_AT + 0x83858;
constexpr u32 NODE_FUNCTION = 0, NODE_ARGUMENT = 4, NODE_NEXT = 8, NODE_FLAGS = 20, MANAGER_NODE = 8;
constexpr u32 SCRATCH = 0x4000;  // the locked cache as far as the game uses it
constexpr u32 CAR_MANAGER = game::MACHINES_AT - 0x18;    // .bss 0x6D820; +0xD4: a countdown word a machine
constexpr u32 CAR_PRESENTATION = 0x3BA, CAR_PRESENTATION_SIZE = 2;
constexpr u32 GUARD_WORDS = 8;

u8* Ram()
{
  return ppc_mem_bias + layout::RAM;
}
bool InRam(u32 address, u32 size)
{
  return address >= layout::RAM && address - layout::RAM <= layout::RETAIL_RAM_SIZE - size;
}
u32 Big(const u8* p, u32 size)
{
  u32 v = 0;
  for (u32 i = 0; i < size; ++i)
    v = v << 8 | p[i];
  return v;
}
// main memory's words, and the data window's (in the arena natively: the window is part of it)
u32 Read32(u32 address)
{
  return Big(ppc_mem_bias + address, 4);
}
void Write32(u32 address, u32 v)
{
  u8* p = ppc_mem_bias + address;
  p[0] = static_cast<u8>(v >> 24), p[1] = static_cast<u8>(v >> 16), p[2] = static_cast<u8>(v >> 8), p[3] = static_cast<u8>(v);
}
u8* Cache()
{
  return ppc_mem_bias + game::LOCKED_CACHE;
}

// ---- the lane: the batch's locked cache and its record (lanes_internal.h Track, Record; lanes_hooks.cpp) ----
constexpr u32 CACHE_PART = 0x40000;  // the arena's committed cache part (sim_arena.h): made inaccessible in a batch
constexpr u32 LANE_WORDS = SCRATCH / 4;
struct Word
{
  u16 word = 0;
  u8 mask = 0;  // bit i: the word's byte i, the most significant first
  u32 value = 0;
};
u32 ByteMask(u32 mask)
{
  return ((mask & 1) ? 0xFF000000u : 0) | ((mask & 2) ? 0x00FF0000u : 0) | ((mask & 4) ? 0x0000FF00u : 0) |
         ((mask & 8) ? 0x000000FFu : 0);
}
u32 WordAt(const u8* cache, u32 word)
{
  return Big(cache + word * 4, 4);
}
// A word the job left holding a word's value from its start, moved there by the matrix library's copies alone (the
// matrix stack's push and pop, mtxA = mtxB: ppc_mtx.c copy12 and copy9 through sim_lc_move): `from` is that word,
// `canon` whether a copy on the way canonicalised it (ppc_canon_bits; once is as many times). The job never read that
// value otherwise, so it depends on nothing of it: a put-back writes the word as the move gives it from what `from`
// holds now, not the last run's value, and the read is no live-in.
struct Carried
{
  u16 word = 0, from = 0;
  bool canon = false;
};
// what a job did to the cache: the bytes it read before it wrote them (its live-ins, with their values) and those it
// wrote (their values at its end), and the words it moved there from its start (Carried)
struct Record
{
  std::vector<Word> reads, outputs;
  std::vector<Carried> carried;
};
constexpr u8 MOVED_FROM = 0x10;  // in a word's written bits, above its nibble (LaneMove)
struct Lane
{
  // the buffer and the bits sim_mem.h's inline path reads (sim_lc_access: an access that adds nothing to the lists is
  // served there, and only the others reach LaneAt)
  sim_lc_rec_t rec = {};
  u8 (&cache)[SCRATCH] = rec.lane;
  u8 (&written)[LANE_WORDS] = rec.written;  // a nibble a word: bit i its byte i
  u8 (&read)[LANE_WORDS] = rec.read;
  u32 value[LANE_WORDS] = {};                     // the live-in bytes' values as read
  u16 touched[LANE_WORDS] = {};              // the words with a bit of either, in the order first met
  u16 read_order[LANE_WORDS] = {};           // the words read, in the order first read
  u32 touched_n = 0, read_n = 0;
  // the moves (sim_lc_move): a word holding a start value moved there (`origin`, 0: none; its read and written
  // bits stay clear, so every access but a move reaches LaneAt), whether a copy canonicalised it, and the start values
  // of the words moved from (their value when first moved, before any write); a start value read through a word it
  // was moved into is a live-in of its own word (`uses`, with that value)
  u16 origin[LANE_WORDS] = {};  // (the word's index plus one: 0 is none)
  u8 origin_canon[LANE_WORDS] = {};
  u8 listed[LANE_WORDS] = {};  // in `touched`
  u8 moved_from[LANE_WORDS] = {}, used[LANE_WORDS] = {};
  u32 start_value[LANE_WORDS] = {};
  std::vector<Word> uses;
  u8* arena = nullptr;  // the arena's cache while a batch holds it (nullptr: none)
  bool lost = false;    // the arena's own cache was reached in this batch (a fault): no record from that job on
  u64 accesses = 0, faults = 0;
};
Lane s_lane;  // the game's thread's: a batch's record, and on lanes the cache their results are taken into
// The record the running thread's accesses go to (LaneAt, LaneMove, Close): the game's thread's own, or a lane's
// (handbook/sim.md "Lanes")
__thread Lane* t_lane = &s_lane;
__thread bool t_in_lane_job = false;  // a lane's job runs on this thread (its context: a fault there stops the job)
APP_PROGRAM_ABI void LaneFaulted();
// a lane's access of the arena's own cache in a batch (the record did not see it): the job stops (a serial point)
bool LaneCacheFault(std::uintptr_t address)
{
  const std::uintptr_t arena = reinterpret_cast<std::uintptr_t>(s_lane.arena);
  return t_in_lane_job && arena != 0 && address - arena < CACHE_PART;
}
// ns, [0] first runs and [1] runs again: choose, begin, the task, end, remember, put-backs, the run (APP_PARTIAL_PHASES=1)
u64 s_phase[2][7];
u32 s_ph = 0;  // (the batch's kind: 1 a run again)
u64 s_by_ran[CARS + 3][2];  // ns and batches: runs again by machines run (0..CARS), first runs (CARS + 1), runs again
// whole and plain (CARS + 2)
u64 Now();
// The cache the batch's jobs see now: the lane's, or the arena's once an access the record did not see gave it back
u8* BatchCache()
{
  return s_lane.lost || s_lane.arena == nullptr ? Cache() : s_lane.cache;
}

void List(u32 w)
{
  Lane& l = *t_lane;
  if (l.listed[w] == 0)
  {
    l.listed[w] = 1;
    l.touched[l.touched_n++] = static_cast<u16>(w);
  }
}
// the start value of word o, moved somewhere, is read there (or what holds it is partly written): a live-in of o
void Use(u32 o)
{
  Lane& l = *t_lane;
  if (std::exchange(l.used[o], u8{1}) == 0)
    l.uses.push_back({static_cast<u16>(o), 0xF, l.start_value[o]});
}

// sim_mem.h's sim_lc_at, for the batch's cache: the bytes recorded a word at a time, the lane's place given back
APP_PROGRAM_ABI void* LaneAt(const void* p, unsigned size, int write)
{
  Lane& l = *t_lane;
  u8* from = sim_lc_from;
  const std::uintptr_t off = static_cast<std::uintptr_t>(static_cast<const u8*>(p) - from);
  if (from == nullptr || off >= SCRATCH || off + size > SCRATCH)
    return const_cast<void*>(p);  // (another arena's cache, or past the scratch: the arena's own, which faults in a batch)
  ++l.accesses;
  const u32 e = static_cast<u32>(off) + size;
  for (u32 b = static_cast<u32>(off); b < e;)
  {
    const u32 w = b / 4, base = w * 4;
    const u32 hi = e - base >= 4 ? 4 : e - base;
    const u8 m = static_cast<u8>(((1u << hi) - 1) & ~((1u << (b - base)) - 1));
    b = base + 4;
    u8& wr = l.written[w];
    u8& rd = l.read[w];
    if (l.origin[w] != 0)
    {
      // a word holding a moved start value: a whole word written replaces it; any other access uses it (the word is
      // the job's own value from here, in the lane)
      if (!(write && m == 0xF))
        Use(l.origin[w] - 1u);
      l.origin[w] = 0;
      wr = 0xF;
    }
    if (write)
    {
      List(w);
      wr |= m;
      continue;
    }
    const u8 fresh = static_cast<u8>(m & ~wr & ~rd);
    if (fresh == 0)
      continue;
    List(w);
    if (rd == 0)
      l.read_order[l.read_n++] = static_cast<u16>(w);
    rd |= fresh;
    l.value[w] |= WordAt(l.cache, w) & ByteMask(fresh);
  }
  return l.cache + off;
}

// a word of the lane, big-endian, at once
u32 Load(const u8* cache, u32 word)
{
  u32 v;
  std::memcpy(&v, cache + word * 4, 4);
  return __builtin_bswap32(v);
}
void Store(u8* cache, u32 word, u32 v)
{
  v = __builtin_bswap32(v);
  std::memcpy(cache + word * 4, &v, 4);
}
void PutWord(u8* cache, u32 word, u32 v)
{
  u8* p = cache + word * 4;
  p[0] = static_cast<u8>(v >> 24), p[1] = static_cast<u8>(v >> 16), p[2] = static_cast<u8>(v >> 8), p[3] = static_cast<u8>(v);
}

// ppc_mem.c's sim_lc_move (ppc_mtx.c declares it), for the batch's cache: n whole words from the scratch's word src + idx[i] to dst + idx[i]
// (word offsets), all read and then all written, word i canonicalised when bit i of `canon` is set, as the matrix
// library's copy12 and copy9 do. A word moved that the job has not touched carries its start value (Carried); one that
// already holds a moved start value carries it on; any other is read through the record as LaneAt reads it. A start
// value lands only in a word with no live-in bits (their reads are served inline: in such a word it is used now).
APP_PROGRAM_ABI int LaneMove(uint32_t dst, uint32_t src, const uint8_t* idx, unsigned n, uint32_t canon)
{
  Lane& l = *t_lane;
  if (n > 12 || l.lost)
    return 0;
  ++l.accesses;
  u32 value[12];
  u16 from[12];
  u8 canon_from[12];
  for (u32 i = 0; i < n; ++i)
  {
    const u32 w = src / 4 + idx[i];
    from[i] = l.origin[w], canon_from[i] = l.origin_canon[w];
    if (from[i] == 0 && ((l.written[w] & 0xF) | l.read[w]) == 0)
    {
      from[i] = static_cast<u16>(w + 1), canon_from[i] = 0;
      if (std::exchange(l.moved_from[w], u8{1}) == 0)
        l.start_value[w] = Load(l.cache, w);
      // MOVED_FROM: no byte of it read or written, but "seen" for the inline path's writes (sim_mem.h: a write of a
      // word seen is marked there), which then go on as they did before the moves; a read still reaches LaneAt
      l.written[w] |= MOVED_FROM;
      List(w);
    }
    else if (from[i] == 0 && (l.written[w] & 0xF) != 0xF)
      LaneAt(l.cache + w * 4, 4, 0);  // (its unread bytes become live-ins, as any read of them)
    value[i] = Load(l.cache, w);
  }
  for (u32 i = 0; i < n; ++i)
  {
    const u32 w = dst / 4 + idx[i];
    const bool c = (canon >> i & 1) != 0;
    const u32 e = value[i] & 0x7F800000u;  // (ppc_canon_bits changes only a word of exponent 0 or 0xFF)
    Store(l.cache, w, c && (e == 0 || e == 0x7F800000u) ? sim_lc_canon(value[i]) : value[i]);
    List(w);
    if (from[i] != 0 && l.read[w] != 0)
    {
      Use(from[i] - 1u);
      from[i] = 0;
    }
    l.origin[w] = from[i];
    l.origin_canon[w] = from[i] != 0 && (canon_from[i] != 0 || c) ? 1 : 0;
    l.written[w] = from[i] != 0 ? 0 : 0xF;
  }
  return 1;
}

// a job's end: its record taken, the bits cleared for the next
void Close(Record* r)
{
  Lane& l = *t_lane;
  r->reads.clear();
  r->outputs.clear();
  r->carried.clear();
  for (u32 n = 0; n < l.read_n; ++n)
  {
    const u16 w = l.read_order[n];
    r->reads.push_back({w, l.read[w], l.value[w]});
  }
  r->reads.insert(r->reads.end(), l.uses.begin(), l.uses.end());
  l.uses.clear();
  for (u32 n = 0; n < l.touched_n; ++n)
  {
    const u16 w = l.touched[n];
    if ((l.written[w] & 0xF) != 0)
      r->outputs.push_back({w, static_cast<u8>(l.written[w] & 0xF), WordAt(l.cache, w)});
    else if (l.origin[w] != 0)
      r->carried.push_back({w, static_cast<u16>(l.origin[w] - 1u), l.origin_canon[w] != 0});
    l.written[w] = l.read[w] = 0;
    l.value[w] = 0;
    l.origin[w] = 0;
    l.origin_canon[w] = l.listed[w] = l.moved_from[w] = l.used[w] = 0;
  }
  l.touched_n = l.read_n = 0;
}

bool Protect(bool none)
{
  const u64 t0 = app_kd_now();
#if defined(_WIN32)
  DWORD old = 0;
  const bool ok = VirtualProtect(Cache(), CACHE_PART, none ? PAGE_NOACCESS : PAGE_READWRITE, &old) != 0;
#else
  const bool ok = mprotect(Cache(), CACHE_PART, none ? PROT_NONE : PROT_READ | PROT_WRITE) == 0;
#endif
  app_kd_add(&app_kd_lanes.protects, 1);
  app_kd_add(&app_kd_lanes.protect_ticks, app_kd_now() - t0);
  return ok;
}

// The faults' handler: an access of the arena's cache in a batch that the record did not see. The arena takes the
// lane's cache back and the access goes on; the batch's record ends there (Lane::lost). The pc is kept for the log.
constexpr u32 MOST_PCS = 32;
std::uintptr_t s_fault_pc[MOST_PCS];
u64 s_fault_n[MOST_PCS];
bool Caught(std::uintptr_t address, std::uintptr_t pc)
{
  Lane& l = s_lane;
  u8* arena = l.arena;
  if (arena == nullptr || l.lost || address < reinterpret_cast<std::uintptr_t>(arena) ||
      address - reinterpret_cast<std::uintptr_t>(arena) >= CACHE_PART)
    return false;
  if (!Protect(false))
    return false;
  std::memcpy(arena, l.cache, SCRATCH);
  sim_lc_from = nullptr;
  l.lost = true;
  ++l.faults;
  for (u32 i = 0; i < MOST_PCS; ++i)
    if (s_fault_pc[i] == pc || s_fault_pc[i] == 0)
    {
      s_fault_pc[i] = pc;
      ++s_fault_n[i];
      break;
    }
  return true;
}

#if defined(_WIN32)
LONG FaultHandlerAsked(PEXCEPTION_POINTERS pointers);
// (every exception that reaches it counted, with its time: app_kdiag.h)
LONG NTAPI FaultHandler(PEXCEPTION_POINTERS pointers)
{
  const u64 t0 = app_kd_now();
  const LONG r = FaultHandlerAsked(pointers);
  app_kd_add(&app_kd_lanes.calls, 1);
  app_kd_add(&app_kd_lanes.handled, r == EXCEPTION_CONTINUE_EXECUTION);
  app_kd_add(&app_kd_lanes.ticks, app_kd_now() - t0);
  return r;
}
LONG FaultHandlerAsked(PEXCEPTION_POINTERS pointers)
{
  const EXCEPTION_RECORD* record = pointers->ExceptionRecord;
  if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record->NumberParameters < 2)
    return EXCEPTION_CONTINUE_SEARCH;
  if (LaneCacheFault(static_cast<std::uintptr_t>(record->ExceptionInformation[1])))
  {
    CONTEXT* c = pointers->ContextRecord;
    c->Rsp = ((c->Rsp - 512) & ~static_cast<DWORD64>(15)) - 8;  // (as after a call; past any red zone)
    c->Rip = reinterpret_cast<DWORD64>(&LaneFaulted);
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  return Caught(static_cast<std::uintptr_t>(record->ExceptionInformation[1]),
                static_cast<std::uintptr_t>(pointers->ContextRecord->Rip))
             ? EXCEPTION_CONTINUE_EXECUTION
             : EXCEPTION_CONTINUE_SEARCH;
}
bool InstallFaults()
{
  static PVOID handler = AddVectoredExceptionHandler(1, FaultHandler);
  return handler != nullptr;
}
#else
struct sigaction s_fault_before{};
void FaultHandler(int sig, siginfo_t* info, void* context)
{
  app_kd_add(&app_kd_lanes.calls, 1);  // (its time: Windows' alone, the chain here hands on)
  std::uintptr_t pc = 0;
#if defined(__x86_64__)
  pc = static_cast<std::uintptr_t>(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RIP]);
  // (a fault inside a shared library, the C library's memcpy at the game's own copy: its caller is the program's pc
  // the log names, the return address on top of the stack in a leaf copy)
  const std::uintptr_t at = info != nullptr ? reinterpret_cast<std::uintptr_t>(info->si_addr) : 0;
  const std::uintptr_t arena = reinterpret_cast<std::uintptr_t>(s_lane.arena);
  if (pc >= 0x7F0000000000u && arena != 0 && at - arena < CACHE_PART)
    if (const auto* sp = reinterpret_cast<const std::uintptr_t*>(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RSP]))
      if (sp[0] < 0x7F0000000000u)
        pc = sp[0];
#elif defined(__aarch64__)
  pc = static_cast<std::uintptr_t>(HOST_UC_PC(static_cast<ucontext_t*>(context)));
#endif
  if (info != nullptr && info->si_code == SEGV_ACCERR && LaneCacheFault(reinterpret_cast<std::uintptr_t>(info->si_addr)))
  {
    auto* uc = static_cast<ucontext_t*>(context);
    host_uc_call(uc, &LaneFaulted);
    app_kd_add(&app_kd_lanes.handled, 1);
    return;
  }
  if (info != nullptr && info->si_code == SEGV_ACCERR && Caught(reinterpret_cast<std::uintptr_t>(info->si_addr), pc))
  {
    app_kd_add(&app_kd_lanes.handled, 1);
    return;
  }
  if (info != nullptr && info->si_code <= 0)
    return;  // (sent, not a fault: see port/core page_guard.cpp)
  if ((s_fault_before.sa_flags & SA_SIGINFO) != 0 && s_fault_before.sa_sigaction != nullptr)
    return s_fault_before.sa_sigaction(sig, info, context);
  if (s_fault_before.sa_handler != SIG_DFL && s_fault_before.sa_handler != SIG_IGN && s_fault_before.sa_handler != nullptr)
    return s_fault_before.sa_handler(sig);
  struct sigaction fallback{};
  fallback.sa_handler = SIG_DFL;
  sigemptyset(&fallback.sa_mask);
  sigaction(sig, &fallback, nullptr);
}
// once, in front of the handlers in place (sim_os's reporter, the undo log's guard: each hands on what is not its own)
bool InstallFaults()
{
  static bool done = false;
  if (done)
    return true;
  struct sigaction mine{};
  mine.sa_sigaction = FaultHandler;
  mine.sa_flags = SA_SIGINFO;
  sigemptyset(&mine.sa_mask);
  if (sigaction(SIGSEGV, &mine, &s_fault_before) != 0)
    return false;
  done = true;
  return true;
}
#endif

// The batch takes the arena's cache into the lane (recorded), or leaves it (plain: "check"'s whole run)
void BeginRun(bool plain)
{
  Lane& l = s_lane;
  l.lost = false;
  l.arena = nullptr;
  if (plain)
    return;
  std::memcpy(l.cache, Cache(), SCRATCH);
  if (!InstallFaults() || !Protect(true))
  {
    l.lost = true;  // (no record: the jobs run in every later run of the step)
    return;
  }
  l.arena = Cache();
  sim_lc_hook = LaneAt;
  // (APP_PARTIAL_NO_MOVES=1, tests: the copies read and write through the record as before the moves, for comparisons)
  static const bool no_moves = std::getenv("APP_PARTIAL_NO_MOVES") != nullptr;
  sim_lc_move_hook = no_moves ? nullptr : LaneMove;
  sim_lc_rec = &l.rec;
  sim_lc_from = Cache();
}

const Debug& D()
{
  return TheOptions().debug;
}
bool Mode(const char* mode)
{
  return D().partial_mode == mode;
}
bool Logging()
{
  return !D().partial_log.empty();
}
void Line(const std::string& text)
{
  PartialLine(text);
}

// ---- the records as spans (lanes_partial.cpp LayOut, Gather, Scatter) ----
enum Kind : u8 { BLOCK, PROGRESS, TRACK0, TRACK1, TRACK2, TRACK3, SEGMENT, DRIVER, CAR, COUNTDOWN, MODE, KINDS };
constexpr const char* KIND_NAMES[KINDS] = {"block", "progress", "track0", "track1", "track2",
                                          "track3", "segment", "driver", "car", "countdown", "mode"};
struct Span
{
  u32 address = 0, size = 0;
  u8 kind = 0;
  u32 offset = 0;
};
struct Machine
{
  std::vector<Span> spans;
  u32 bytes = 0;
};
using Layout = std::array<Machine, CARS>;
using Row = std::array<u8, ROW>;

void LayOut(u32 count, Layout* layout)
{
  const u32 blocks = Read32(game::MACHINES_AT), cars = Read32(game::CARS_AT);
  for (u32 i = 0; i < CARS; ++i)
  {
    Machine& m = (*layout)[i];
    m.spans.clear();
    m.bytes = 0;
    const u32 block = blocks + i * game::MACHINE_SIZE;
    if (i >= count || !InRam(block, game::MACHINE_SIZE))
      continue;
    const auto add = [&](u32 address, u32 size, u8 kind, u32 offset = 0) {
      if (address != 0 && InRam(address, size))
      {
        m.spans.push_back({address, size, kind, offset});
        m.bytes += size;
      }
    };
    add(block, game::MACHINE_SIZE, BLOCK);
    add(Read32(block + game::MACHINE_PROGRESS), game::PROGRESS_SIZE, PROGRESS);
    for (u32 k = 0; k < 4; ++k)
      add(Read32(block + game::MACHINE_WALL_QUERY + 4 * k), 0xC0, static_cast<u8>(TRACK0 + k));
    add(Read32(block + game::MACHINE_PATH), 0x194, SEGMENT);
    add(Read32(block + game::MACHINE_CPU), 0x88, DRIVER);
    const u32 car = cars + i * game::CAR_SIZE, after = CAR_PRESENTATION + CAR_PRESENTATION_SIZE;
    add(car, CAR_PRESENTATION, CAR);
    add(car + after, game::CAR_SIZE - after, CAR, after);
    add(CAR_MANAGER + 0xD4 + 4 * i, 4, COUNTDOWN);
    add(ModeRecord(i), 16, MODE);
    add(ModeMove(i), 16, MODE);
    add(ModeRollSave(i), 8, MODE);
    add(ModeStat(i), 0x60, MODE);
  }
}

void Gather(const Machine& m, std::vector<u8>* to)
{
  to->resize(m.bytes);
  u32 at = 0;
  for (const Span& s : m.spans)
  {
    std::memcpy(to->data() + at, Ram() + (s.address - layout::RAM), s.size);
    at += s.size;
  }
}

void Scatter(const Machine& m, const std::vector<u8>& from)
{
  u32 at = 0;
  for (const Span& s : m.spans)
  {
    if (at + s.size <= from.size())
      std::memcpy(Ram() + (s.address - layout::RAM), from.data() + at, s.size);
    at += s.size;
  }
}

// the machine's records now, span by span, against a gathered copy (Gather's order): the same bytes
bool Same(const Machine& m, const std::vector<u8>& with)
{
  if (with.size() != m.bytes)
    return false;
  u32 at = 0;
  for (const Span& s : m.spans)
  {
    if (std::memcmp(with.data() + at, Ram() + (s.address - layout::RAM), s.size) != 0)
      return false;
    at += s.size;
  }
  return true;
}

// the machine's records now, gathered (Gather's order)
std::vector<u8> Gathered(const Machine& m)
{
  std::vector<u8> v;
  Gather(m, &v);
  return v;
}

std::string FirstDifference(const Machine& m, const std::vector<u8>& x, const std::vector<u8>& y)
{
  std::string why = "R";
  u32 at = 0;
  for (const Span& s : m.spans)
  {
    u32 bytes = 0, first = 0, last = 0;
    for (u32 i = 0; i < s.size && at + i < x.size() && at + i < y.size(); ++i)
    {
      if (x[at + i] == y[at + i])
        continue;
      first = bytes++ == 0 ? i : first;
      last = i;
    }
    if (bytes != 0)
    {
      char text[64];
      std::snprintf(text, sizeof(text), ",%s:%u:0x%X-0x%X", KIND_NAMES[s.kind], bytes, s.offset + first, s.offset + last);
      why += text;
    }
    at += s.size;
  }
  return why == "R" ? "R,?" : why;
}

// ---- the guard (lanes_partial_guard.cpp; port/facts/rollback-state.tsv, the rows partial-guard-*) ----
struct GuardWord
{
  const char* name;
  u32 address;
  u32 size;
  bool pointer;
  u32 offset;
};
constexpr GuardWord WORDS[GUARD_WORDS] = {
    {"effects-serial", game::REL_BSS_AT + 0x6C850, 2, false, 0},
    {"effects-generator", game::REL_DATA_AT + 0x1D628, 4, false, 0},
    {"executable-generator", game::DOL_RNG, 4, false, 0},
    {"cpu-generator", game::REL_DATA_AT + 0x3D230, 4, false, 0},
    {"sim-generator", layout::SIM_GENERATOR, 4, false, 0},  // (the data window's: in the arena natively)
    {"sound-queue-next", game::SOUND_QUEUE, 1, true, 0x443},
    {"mute-dropped", layout::CONTROL + 32, 4, false, 0},
    {"mute-commands", layout::CONTROL + 36, 4, false, 0},
};
constexpr u32 COURSE_HEADER = game::REL_BSS_AT + 0x3BE0, OBJECT_END = 0x48, OBJECT_FIRST = 0x50, OBJECTS = 0x54;
constexpr u32 OBJECT_SIZE = 0x40, MOST_OBJECTS = 4096;

struct Guard
{
  std::array<u32, GUARD_WORDS> words{};
  std::vector<u32> objects;
};

bool InWindow(u32 address, u32 size)
{
  return address >= layout::WINDOW && address - layout::WINDOW <= layout::WINDOW_END - layout::WINDOW - size;
}

struct Mines
{
  u32 header = 0, first = 0, end = 0, at = 0, count = 0;
};
Mines s_mines;

u32 MinesFrom(u32 header, u32 first, u32 end, u32 at)
{
  Mines& m = s_mines;
  if (m.header == header && m.first == first && m.end == end && m.at == at)
    return m.count;
  m = {header, first, end, at, 0};
  for (u32 i = first; i < end; ++i, ++m.count)
  {
    const u32 record = at + i * OBJECT_SIZE;
    const u32 collider_at = Read32(record + 8);
    if (!InRam(collider_at, 0x10))
      break;
    const u32 collider = Read32(collider_at + 0xC);
    if (collider == 0 || !InRam(collider, 4) || (Read32(collider) & 0x4000) == 0)
      break;
  }
  return m.count;
}

void ReadGuard(Guard* g)
{
  for (u32 i = 0; i < GUARD_WORDS; ++i)
  {
    const GuardWord& w = WORDS[i];
    u32 address = w.address;
    if (w.pointer)
      address = InRam(address, 4) ? Read32(address) + w.offset : 0;
    g->words[i] = InRam(address, w.size) || InWindow(address, w.size) ? Big(ppc_mem_bias + address, w.size) : 0;
  }
  g->objects.clear();
  const u32 header = Read32(COURSE_HEADER);
  if (!InRam(header, OBJECTS + 4))
    return;
  const u32 end = Read32(header + OBJECT_END), first = Read32(header + OBJECT_FIRST), at = Read32(header + OBJECTS);
  if (first >= end || end > MOST_OBJECTS || !InRam(at, end * OBJECT_SIZE))
    return;
  const u32 count = MinesFrom(header, first, end, at);
  g->objects.resize(count);
  const u8* p = Ram() + (at - layout::RAM) + first * OBJECT_SIZE;
  for (u32 i = 0; i < count; ++i)
    std::memcpy(&g->objects[i], p + i * OBJECT_SIZE, 4);
}

std::string GuardDifference(const Guard& a, const Guard& b)
{
  std::string text;
  char part[96];
  for (u32 i = 0; i < GUARD_WORDS; ++i)
  {
    if (a.words[i] == b.words[i])
      continue;
    std::snprintf(part, sizeof(part), "%s%s:%X->%X", text.empty() ? "" : ",", WORDS[i].name, a.words[i], b.words[i]);
    text += part;
  }
  if (a.objects != b.objects)
  {
    u32 n = 0;
    for (std::size_t i = 0; i < std::min(a.objects.size(), b.objects.size()); ++i)
      n += a.objects[i] != b.objects[i] ? 1 : 0;
    std::snprintf(part, sizeof(part), "%sobjects:%u of %zu", text.empty() ? "" : ",", n, a.objects.size());
    text += part;
  }
  return text;
}

// ---- the batch (lanes_partial.h Kept and Batch) ----
struct Job
{
  u32 machine = 0, node = 0;
};
struct Kept
{
  u32 step = NONE, jobs = 0, moment = 0;
  std::array<u32, MOST_JOBS> index{};
  std::array<Row, CARS> rows{}, prev_rows{};
  std::array<std::vector<u8>, CARS> start, end;
  std::array<Record, MOST_JOBS> rec;
  std::array<bool, MOST_JOBS> whole{};
  std::array<Guard, MOST_JOBS> guard_in;
};
struct Batch
{
  bool said = false;
  u32 max_step = 0, moment = 0;
  u32 manager = 0, jobs = 0, returned = 0;
  bool open = false;
  bool passing = false;  // a batch the rule runs plain: the walk's own calls of its jobs pass
  std::array<Job, MOST_JOBS> job;
  std::array<u32, MOST_JOBS> index{};
  std::array<bool, MOST_JOBS> whole{};
  std::array<bool, CARS> run{};
  std::array<bool, MOST_JOBS> put{};  // this run's jobs put back (their kept record stands)
  Layout layout;
  std::vector<Kept> kept = std::vector<Kept>(KEEP);
  std::array<Row, CARS> rows, prev_rows;
  std::array<std::vector<u8>, CARS> starts;
  std::array<Record, MOST_JOBS> rec;  // each job's record in this run
  std::array<Guard, MOST_JOBS> guard_in;
  Guard guard;
  // counted since the game began
  u64 batches = 0, again = 0, ran = 0, live_in_failed = 0, cache_failed = 0, guard_written = 0, guard_diverged = 0;
  u64 checked = 0, differing = 0, stores = 0, lost = 0;
  u64 written_into = 0;  // machines run, not put back, because an earlier job of the batch wrote into their records
  u64 plain = 0;  // runs again run whole and plain (PlainAt)
  u64 ns_first = 0, ns_again = 0;  // the batches' time, first runs and runs again
  // runs of a step run before at this moment that found no last run: forgotten (a worker's adoption), or another
  // step's in the ring (more than KEEP steps back)
  u64 again_forgotten = 0, again_ring = 0;
};
Batch s_b;

u32 Step()
{
  return Read32(layout::STEP_AT);
}

// the walk's nodes from `node` on, as far as they are the machines' task the filter lets run: the batch's jobs
bool Collect(u32 manager, u32 node, u32 arg, u32 filter)
{
  Batch& b = s_b;
  const auto in_ram = [](u32 address) { return InRam(address, 0x40) && (address & 3) == 0; };
  if (!in_ram(node) || !in_ram(manager) || Read32(manager + MANAGER_NODE) != node || Read32(node + NODE_ARGUMENT) != arg)
    return false;
  b.manager = manager;
  b.jobs = 0;
  for (; node != 0 && b.jobs < MOST_JOBS; node = Read32(node + NODE_NEXT))
  {
    if (!in_ram(node) || Read32(node + NODE_FUNCTION) != TASK || !in_ram(Read32(node + NODE_ARGUMENT)))
      break;
    if (filter != 0 && (filter & Read32(node + NODE_FLAGS) & 0xFFu) == 0)
      break;
    b.job[b.jobs].node = node;
    b.job[b.jobs].machine = Read32(node + NODE_ARGUMENT);
    ++b.jobs;
  }
  return b.jobs != 0;
}

bool CollectIndexes()
{
  const u32 blocks = Read32(game::MACHINES_AT);
  for (u32 k = 0; k < s_b.jobs; ++k)
  {
    const u32 machine = s_b.job[k].machine;
    const u32 i = (machine - blocks) / game::MACHINE_SIZE;
    if (machine < blocks || i >= CARS || (machine - blocks) % game::MACHINE_SIZE != 0)
      return false;
    s_b.index[k] = i;
  }
  return true;
}

void RunJob(u32 k, bool plain)
{
  Batch& b = s_b;
  const Job& job = b.job[k];
  const bool lost = s_lane.lost;
  Write32(b.manager + MANAGER_NODE, job.node);
  const u64 stores = app_lc_stores;
  using Task = void(APP_PROGRAM_ABI*)(void*);
  const u64 t0 = Now();
  lanes::AuditJob(static_cast<int>(k));
  reinterpret_cast<Task>(sim_fn_host(TASK))(ppc_mem_bias + job.machine);
  lanes::AuditJob(-1);
  s_phase[s_ph][2] += Now() - t0;
  // a block copy out of the cache into main memory: no put-back gives it back (the adapter's lane.copies)
  if (app_lc_stores != stores)
  {
    b.whole[k] = true;
    b.stores += app_lc_stores - stores;
  }
  if (plain)
    return;
  Close(&b.rec[k]);
  // an access of the cache the record did not see (in this job, or before it): no record, no put-back
  if (s_lane.lost)
  {
    b.whole[k] = true;
    b.lost += lost ? 0 : 1;
  }
}

void EndRun(bool plain)
{
  Write32(s_b.manager + MANAGER_NODE, s_b.job[0].node);
  Lane& l = s_lane;
  if (plain || l.arena == nullptr)
    return;
  sim_lc_from = nullptr;
  u8* const arena = std::exchange(l.arena, nullptr);  // (from here a fault on it is not the batch's)
  if (!l.lost)
  {
    Protect(false);
    std::memcpy(arena, l.cache, SCRATCH);
  }
}

// APP_PARTIAL_RUN_ALSO=<machine>,<machine>..: those machines run in every run again whatever Choose finds (tests: a
// machine that runs with an unchanged start does again what it did, so any write of its into a later machine's records
// makes that machine's turn find its records changed, the guard against a put-back over another job's write; running
// is always exact, so the key changes speed only)
u32 RunAlso()
{
  static const u32 mask = [] {
    u32 m = 0;
    const char* v = std::getenv("APP_PARTIAL_RUN_ALSO");
    for (const char* p = v; p != nullptr && *p != 0;)
    {
      char* end = nullptr;
      const unsigned long i = std::strtoul(p, &end, 10);
      if (end == p)
        break;
      if (i < CARS)
        m |= 1u << i;
      p = *end == ',' ? end + 1 : end;
    }
    if (m != 0)
      std::fprintf(stderr, "fzgx: partial rollback: APP_PARTIAL_RUN_ALSO: machines %08X run in every run again\n", m);
    return m;
  }();
  return mask;
}

u32 Choose(u32 step, const Kept* old)
{
  Batch& b = s_b;
  const bool log = Logging() && old != nullptr;
  u32 count = 0;
  for (u32 i = 0; i < CARS; ++i)
  {
    // (gathered, then compared: one copy and one long compare cost less than a compare in place span by span)
    Gather(b.layout[i], &b.starts[i]);
    const bool start_same = old != nullptr && b.starts[i] == old->start[i];
    std::memcpy(b.rows[i].data(), ppc_mem_bias + layout::INPUTS + ((step & 1023) * 30 + i) * 8, ROW);
    std::memcpy(b.prev_rows[i].data(), ppc_mem_bias + layout::INPUTS + (((step - 1) & 1023) * 30 + i) * 8, ROW);
    const bool run = old == nullptr || b.rows[i] != old->rows[i] || b.prev_rows[i] != old->prev_rows[i] || !start_same;
    const bool last = b.jobs != 0 && i == b.index[b.jobs - 1];
    b.run[i] = run || last || (RunAlso() >> i & 1) != 0;
    count += run ? 1 : 0;
    if (!log || !b.run[i])
      continue;
    std::string why = b.rows[i] != old->rows[i] ? "I" : "";
    if (b.prev_rows[i] != old->prev_rows[i])
      why += why.empty() ? "P" : ",P";
    if (!start_same)
      why += (why.empty() ? "" : ",") + FirstDifference(b.layout[i], b.starts[i], old->start[i]);
    Line("S," + std::to_string(step) + "," + std::to_string(i) + "," + (why.empty() ? "F" : why));
  }
  return count;
}

// Job k not run: as the step's last run left it. Its locked-cache live-ins are checked first: the words that hold
// another value now (0: put back), and with a log, where they are in `first` (lanes_partial.cpp PutBack).
u32 PutBack(u32 k, const Kept& old, std::string* first)
{
  Batch& b = s_b;
  const Record& r = old.rec[k];
  u8* const cache = BatchCache();
  const bool log = first != nullptr;
  u32 failed = 0;
  for (const Word& w : r.reads)
  {
    if (((WordAt(cache, w.word) ^ w.value) & ByteMask(w.mask)) == 0)
      continue;
    if (log && failed < 6)
    {
      char text[96];
      std::snprintf(text, sizeof(text), "+0x%04X read %08X now %08X;", w.word * 4, w.value, WordAt(cache, w.word));
      *first += text;
    }
    ++failed;
    if (!log)
      break;
  }
  if (failed != 0)
  {
    ++b.cache_failed;
    if (!(Mode("check") && D().partial_widen))
      return failed;
  }
  // the moved start values from what their words hold now (before any output is written: a start word may be one)
  u32 moved[64];
  const std::size_t carried = r.carried.size();
  std::vector<u32> more(carried > 64 ? carried : 0);
  u32* const value = carried > 64 ? more.data() : moved;
  for (std::size_t i = 0; i < carried; ++i)
  {
    const u32 v = WordAt(cache, r.carried[i].from);
    value[i] = r.carried[i].canon ? sim_lc_canon(v) : v;
  }
  for (const Word& o : r.outputs)
  {
    u8* p = cache + o.word * 4;
    for (u32 i = 0; i < 4; ++i)
      if ((o.mask >> i & 1) != 0)
        p[i] = static_cast<u8>(o.value >> (24 - 8 * i));
  }
  for (std::size_t i = 0; i < carried; ++i)
    PutWord(cache, r.carried[i].word, value[i]);
  Write32(b.manager + MANAGER_NODE, b.job[k].node);
  Scatter(b.layout[old.index[k]], old.end[old.index[k]]);
  lanes::AuditPutBack(static_cast<int>(k));
  b.put[k] = true;  // (its record is the kept one: Remember leaves it, rather than a copy there and back)
  b.whole[k] = false;
  return failed;
}

bool GuardOn()
{
  return D().partial_guard;
}

// a batch's run starts, for the lanes' audit (app_lanes.h; a measuring build)
void AuditBatch()
{
  if (!lanes::AuditOn())
    return;
  u32 machine[MOST_JOBS];
  for (u32 k = 0; k < s_b.jobs; ++k)
    machine[k] = s_b.index[k];
  std::vector<lanes::Owned> owned;
  for (u32 i = 0; i < CARS; ++i)
    for (const Span& sp : s_b.layout[i].spans)
      owned.push_back({sp.address, sp.size, i});
  lanes::AuditBatch(s_b.jobs, machine, s_b.manager + MANAGER_NODE, owned.data(), static_cast<u32>(owned.size()));
}

// a guest address by what holds it, for the audit's report: a machine's record and offset (the last batch's layout),
// main.rel's section and offset, the data window's offset
std::string AddressName(u32 a)
{
  const Batch& b = s_b;
  char text[96];
  for (u32 i = 0; i < CARS; ++i)
    for (const Span& sp : b.layout[i].spans)
      if (a >= sp.address && a - sp.address < sp.size)
      {
        std::snprintf(text, sizeof(text), "machine %u %s +0x%X", i, KIND_NAMES[sp.kind], sp.offset + (a - sp.address));
        return text;
      }
  static const char* const SECTIONS[] = {"0", ".text", "2", "3", ".rodata", ".data", ".bss"};
  const u32* sec = reinterpret_cast<const u32*>(ppc_mem_bias + 0x90200000u);
  u32 best = 0, at = 0;
  for (u32 k = 1; k <= 6; ++k)
    if (sec[k] != 0 && a >= sec[k] && sec[k] >= at)
      best = k, at = sec[k];
  if (a >= layout::WINDOW && a < layout::WINDOW_END)
    std::snprintf(text, sizeof(text), "window +0x%X", a - layout::WINDOW);
  else if (best != 0 && a - at < 0x200000)
    std::snprintf(text, sizeof(text), "main.rel %s +0x%X", SECTIONS[best], a - at);
  else
    std::snprintf(text, sizeof(text), "main memory");
  return text;
}

// The chosen machines run, the others put back (a put-back whose check fails runs); the count that ran so.
u32 RunChosen(u32 step, const Kept* old)
{
  Batch& b = s_b;
  const bool log = Logging();
  const bool guard = GuardOn();
  u32 failed = 0;
  bool diverged = false;
  bool ran_before = false;  // a job of this batch ran (the guard against a put-back over another job's write)
  const u64 t0 = Now();
  BeginRun(false);
  s_phase[s_ph][1] += Now() - t0;
  AuditBatch();
  if (guard)
    ReadGuard(&b.guard);
  for (u32 k = 0; k < b.jobs; ++k)
  {
    const u32 i = b.index[k];
    b.whole[k] = false;
    b.put[k] = false;
    if (guard)
      b.guard_in[k] = b.guard;
    bool same_job = old != nullptr && k < old->jobs && old->index[k] == i && !old->whole[k];
    if (guard && same_job && !diverged && b.guard.objects != old->guard_in[k].objects)
    {
      diverged = true;
      ++b.guard_diverged;
      if (log)
        Line("U," + std::to_string(step) + "," + std::to_string(i) + ",objects," + GuardDifference(old->guard_in[k], b.guard));
    }
    if (diverged && !b.run[i])
    {
      same_job = false;
      b.run[i] = true;
    }
    // Another machine's job of this batch wrote into this one's records before its turn (a hit, a computer driver: an
    // earlier job's write is the start this job runs from, and the last run's end was made from another start). Then
    // no put-back can give its end back: it runs, from the records as they are now. (Choose compared the starts
    // before any job ran: b.starts is that gather.)
    // (only once a job of the batch ran: a put-back writes only its own records)
    if (!b.run[i] && same_job && ran_before && !Same(b.layout[i], b.starts[i]))
    {
      ++b.written_into;
      if (log)
        Line("W," + std::to_string(step) + "," + std::to_string(i) + "," + FirstDifference(b.layout[i], b.starts[i], Gathered(b.layout[i])));
      b.run[i] = true;
    }
    std::string first;
    if (!b.run[i] && same_job)
    {
      const u64 tp = Now();
      const u32 bad = PutBack(k, *old, log ? &first : nullptr);
      s_phase[s_ph][5] += Now() - tp;
      if (bad == 0)
        continue;
      if (Mode("check") && D().partial_widen)
      {
        ++failed;
        Line("L," + std::to_string(step) + "," + std::to_string(i) + "," + first + ",put back all the same");
        continue;
      }
    }
    const bool live_in = !b.run[i];
    if (live_in)
    {
      ++failed;
      b.run[i] = true;
    }
    RunJob(k, false);
    ran_before = true;
    if (guard)
    {
      Guard after;
      ReadGuard(&after);
      if (after.words != b.guard.words || after.objects != b.guard.objects)
      {
        b.whole[k] = true;
        ++b.guard_written;
        if (log)
          Line("U," + std::to_string(step) + "," + std::to_string(i) + ",wrote," + GuardDifference(b.guard, after));
        b.guard = std::move(after);
      }
    }
    if (live_in && log)
      Line("L," + std::to_string(step) + "," + std::to_string(i) + "," + (same_job ? first : std::string("not the same job")));
  }
  const u64 te = Now();
  EndRun(false);
  s_phase[s_ph][3] += Now() - te;
  return failed;
}

// The machines this run again must run whatever the locked cache holds: those Choose chose (and racer 0's), and every
// job its kept run cannot give back (another job at its place, or run whole then)
u32 Expected(const Kept& old)
{
  const Batch& b = s_b;
  u32 n = 0;
  for (u32 k = 0; k < b.jobs; ++k)
  {
    const u32 i = b.index[k];
    n += b.run[i] || k >= old.jobs || old.index[k] != i || old.whole[k] ? 1 : 0;
  }
  return n;
}

// ---- the rule: when the record pays (2026-11-21, README-rollback.md "When per-machine rollback records") ----
// Costs in machines run plain (a whole batch run plain is J of them, J the batch's jobs), measured on Linux (30
// seats, Emperor's Trial, the late case; README-rollback.md): a run again that puts back costs FIXED plus TRACKED a
// machine it runs (the record's inline tests, its lists, the put-backs, the lane's copies); a first run with the record
// costs TRACKED a machine plus FIRST_FIXED; Choose alone CHOOSE. Counts decide, never times: the same race makes the same
// choices on every PC (with the worker off; its adoptions come when its threads finish). Which run is recorded decides
// speed only (the put-backs check what they read).
constexpr double FIXED = 9.5, TRACKED = 2.1, FIRST_FIXED = 10.0, CHOOSE = 1.5;
struct Rule
{
  // the rows each step last ran with (a ring as the kept runs'), in either mode: the estimate of the machines a run
  // again must run (those whose rows changed at this step or an earlier one of the same run of steps)
  std::array<std::array<Row, CARS>, KEEP> rows{}, prev_rows{};
  std::array<u32, KEEP> step{}, moment{};
  u32 last = NONE;            // the step the batch before ran
  std::array<bool, CARS> changed{};
  // averages (1/64 a batch): the estimate, what Choose and the kept run add to it (machines chosen for their start
  // alone: bumped by another, or reading what another wrote), the runs again a step gets on the game's thread
  double estimate = 0, extra = 2, again = 0;
  u32 since = 0;              // runs again since the last new step
  bool record = false;        // record new steps (and runs again with no kept run): from the first runs again on
  u64 recorded = 0, plain = 0, turns = 0;
};
Rule s_rule;

// From how many machines to run a run again is cheaper whole and plain (no record, nothing put back)
u32 PlainAt(u32 jobs)
{
  static const char* const v = std::getenv("APP_PARTIAL_PLAIN_AT");  // (tests: 0 always, above 30 never)
  if (v != nullptr)
    return static_cast<u32>(std::strtoul(v, nullptr, 10));
  const double n = (jobs + CHOOSE - FIXED) / TRACKED;
  return n <= 0 ? 0 : static_cast<u32>(std::ceil(n));
}

// The estimate for this batch (its rows against the step's last run's), kept up to date in either mode
u32 Estimate(u32 step, u32 moment, u32 count, bool again)
{
  Rule& r = s_rule;
  if (step != r.last + 1)
    r.changed.fill(false);
  r.last = step;
  const u32 slot = step % KEEP;
  const bool have = r.step[slot] == step && r.moment[slot] == moment;
  u32 n = 0;
  for (u32 i = 0; i < CARS; ++i)
  {
    Row row, prev;
    std::memcpy(row.data(), ppc_mem_bias + layout::INPUTS + ((step & 1023) * 30 + i) * 8, ROW);
    std::memcpy(prev.data(), ppc_mem_bias + layout::INPUTS + (((step - 1) & 1023) * 30 + i) * 8, ROW);
    if (again && i < count && (!have || row != r.rows[slot][i] || prev != r.prev_rows[slot][i]))
      r.changed[i] = true;
    r.rows[slot][i] = row;
    r.prev_rows[slot][i] = prev;
    n += r.changed[i] ? 1 : 0;
  }
  r.step[slot] = step;
  r.moment[slot] = moment;
  return n;
}

// At a new step: whether recording it pays, from the averages (a margin either way, so the choice does not flap):
// the runs again it will get times what each saves against a whole plain run, against the record's price
void Decide(u32 jobs)
{
  Rule& r = s_rule;
  r.again += (r.since - r.again) / 64.0;
  r.since = 0;
  static const char* const v = std::getenv("APP_PARTIAL_RECORD");  // (tests: "always", "never")
  if (v != nullptr)
  {
    r.record = std::strcmp(v, "never") != 0;
    return;
  }
  const double n = r.estimate + r.extra;
  const double saving = jobs - std::min(jobs + CHOOSE, FIXED + TRACKED * n);
  const double price = jobs * (TRACKED - 1) + FIRST_FIXED;
  const bool record = r.again * saving > price * (r.record ? 0.9 : 1.1);
  r.turns += record != r.record ? 1 : 0;
  r.record = record;
}

// The batch whole and plain, as the path off runs it: no record, nothing remembered, so the step's kept run (an
// earlier run of the same step at this moment) stands for its next run
void PlainTook(u64 ns);
void RunWhole()
{
  Batch& b = s_b;
  const u64 t0 = Now();
  BeginRun(true);
  AuditBatch();
  for (u32 k = 0; k < b.jobs; ++k)
    RunJob(k, true);
  EndRun(true);
  b.run.fill(false);
  for (u32 k = 0; k < b.jobs; ++k)
    b.run[b.index[k]] = true;
  PlainTook(Now() - t0);
}

void Remember(u32 step)
{
  Batch& b = s_b;
  Kept& k = b.kept[step % KEEP];
  // (a job put back is of the last run kept in this same slot: its record stands)
  std::array<bool, CARS> put{};
  for (u32 j = 0; j < b.jobs; ++j)
    put[b.index[j]] = b.put[j];
  k.step = step;
  k.moment = b.moment;
  k.jobs = b.jobs;
  k.rows = b.rows;
  k.prev_rows = b.prev_rows;
  for (u32 i = 0; i < CARS; ++i)
  {
    k.start[i].swap(b.starts[i]);
    // (a machine put back holds its kept end unless a later job of the batch wrote its records: compared, not copied)
    if (!put[i] || !Same(b.layout[i], k.end[i]))
      Gather(b.layout[i], &k.end[i]);
  }
  for (u32 j = 0; j < b.jobs; ++j)
  {
    if (!b.put[j])
      k.rec[j] = b.rec[j];
    if (GuardOn())
      k.guard_in[j] = b.guard_in[j];
    k.index[j] = b.index[j];
    k.whole[j] = b.whole[j];
  }
}

// ---- "check" (lanes_partial_check.cpp CheckBatch): the batch run whole and partly from the same memory ----
struct Copy
{
  std::vector<u8> ram, cache, window, inst;  // (inst: the tree's host data, sim_inst.h: its static locals and the like)
  void Take()
  {
    inst.resize(sim_inst_size());
    sim_inst_save(inst.data());
    ram.assign(Ram(), Ram() + layout::RETAIL_RAM_SIZE);
    cache.assign(Cache(), Cache() + SCRATCH);
    window.assign(ppc_mem_bias + layout::WINDOW, ppc_mem_bias + layout::WINDOW_END);
  }
  void Give() const
  {
    std::memcpy(Ram(), ram.data(), ram.size());
    std::memcpy(Cache(), cache.data(), cache.size());
    std::memcpy(ppc_mem_bias + layout::WINDOW, window.data(), window.size());
    sim_inst_load(inst.data());
  }
};
Copy s_before, s_whole;
// "check"'s times of the same batch from the same memory (ns, summed): run whole as with the path off (no record), run
// whole with the record (a first run's), and run partly (a run again's): the per-machine saving measured in one process
u64 s_check_ns[3];

u32 CountWords(const u8* a, const u8* b, u32 size, u32* first)
{
  u32 n = 0;
  for (u32 w = 0; w + 4 <= size; w += 4)
    if (std::memcmp(a + w, b + w, 4) != 0)
      *first = n++ == 0 ? w : *first;
  return n;
}

void CheckBatch(u32 step, const Kept* old)
{
  Batch& b = s_b;
  s_before.Take();
  // the batch whole as the path off runs it: the walk's own calls, no record (memory given back after)
  {
    const u64 t0 = Now();
    AuditBatch();
    for (u32 k = 0; k < b.jobs; ++k)
      RunJob(k, true);
    EndRun(true);
    s_check_ns[0] += Now() - t0;
    s_before.Give();
  }
  const u32 chosen = Choose(step, old);
  // the whole run through the same calls as the partial one: the generated code's locals are on the host's stack
  // (sim/README.md), and a job leaves a local's address in the cache (m283's +0x24B0), so a run from another depth
  // of the host's calls leaves another value there
  const auto chose = b.run;
  b.run.fill(true);
  const u64 t1 = Now();
  RunChosen(step, nullptr);
  s_check_ns[1] += Now() - t1;
  b.run = chose;
  s_whole.Take();
  s_before.Give();
  const u64 t2 = Now();
  const u32 failed = RunChosen(step, old);
  s_check_ns[2] += Now() - t2;
  u32 at_ram = 0, at_cache = 0, at_window = 0;
  const u32 words = CountWords(Ram(), s_whole.ram.data(), layout::RETAIL_RAM_SIZE, &at_ram);
  const u32 cache = CountWords(Cache(), s_whole.cache.data(), SCRATCH, &at_cache);
  const u32 window = CountWords(ppc_mem_bias + layout::WINDOW, s_whole.window.data(), layout::WINDOW_END - layout::WINDOW, &at_window);
  ++b.checked;
  b.differing += words + cache + window != 0 ? 1 : 0;
  b.live_in_failed += failed;
  if (Logging() || words + cache + window != 0)
  {
    char text[200];
    std::snprintf(text, sizeof(text), "C,%u,%u chosen,%u failed,%u words (first %08X),%u cache (+0x%X),%u window (%08X)", step,
                  chosen, failed, words, layout::RAM + at_ram, cache, at_cache, window, layout::WINDOW + at_window);
    Line(text);
    if (words + cache + window != 0)
    {
      std::fprintf(stderr, "fzgx: partial rollback: check: step %u differs: %s\n", step, text);
      if (cache != 0)
      {
        const u32 w = at_cache / 4;
        std::fprintf(stderr, "fzgx: partial rollback: check: +0x%X whole %08X partly %08X before %08X;", at_cache,
                     WordAt(s_whole.cache.data(), w), WordAt(Cache(), w), WordAt(s_before.cache.data(), w));
        for (u32 k = 0; k < b.jobs; ++k)
        {
          std::string seen;
          for (const Word& x : old->rec[k].reads)
            if (x.word == w)
              seen += " read " + std::to_string(x.mask) + "=" + std::to_string(x.value);
          for (const Word& x : old->rec[k].outputs)
            if (x.word == w)
              seen += " wrote " + std::to_string(x.mask) + "=" + std::to_string(x.value);
          std::fprintf(stderr, " job %u (machine %u, %s%s)%s;", k, b.index[k], b.run[b.index[k]] ? "ran" : "put back",
                       old->whole[k] ? ", whole before" : "", seen.c_str());
        }
        std::fprintf(stderr, "\n");
      }
    }
  }
  Remember(step);
}

// ---- Lanes (handbook/sim.md "Lanes"; sim/sim_lanes.h): a batch whose jobs all run, on several threads at once ----
// Every job but the batch's last runs on a lane: a thread over the same arena, on a stack of its own in the sim's stack
// (its lowest 512 KiB, LANE_STACK a lane), with a record of its own over its own copy of the batch's starting scratch
// (the per-machine record: its live-ins with their values, its outputs). The lanes take the jobs in game order, one at
// a time (lane 0 is the game's thread). Then the game's thread takes each job's result in game order, as a put-back
// takes a kept run's: the job's live-ins must hold the values it read (else it and every later job run again), and
// its outputs and moved words are written into the batch's cache; its records are already in place (a job writes
// only its own machine's records: the lanes' audit). The first job that stopped at a serial point (sim_lanes.h), and
// every job after it, run again on the game's thread in their turn, from their records' starts (put back first), as
// the serial path runs them; the batch's last job always does (the stand-in's work of the frame). So the batch ends
// with the serial run's memory: the lanes' check (APP_LANES_MODE=check) runs both from the same memory and compares.
constexpr u32 LANE_STACK = 0x10000, LANE_STACK_TOP = 0xF000;  // (the top 4 KiB of each a gap: the next lane's canary)
constexpr u32 LANES_STACK = LANE_STACK * lanes::MOST;          // below the game thread's stack in SIM_ARENA_STACK
constexpr u32 SIM_STACK = 0x90000000u, SIM_STACK_SIZE = 0x00100000u;  // sim_arena.h SIM_ARENA_STACK, _SIZE
constexpr u32 CANARY = 0x100;
constexpr u8 CANARY_BYTE = 0xA5;
enum LaneStatus : u8 { L_NONE, L_DONE, L_SERIAL };
struct LaneSlot
{
  Lane lane;
  sim_ctx sched{}, job{};
  u32 k = 0;
  u8 status = L_NONE;
  int why = 0;
};
constexpr u32 LANE_WHYS = 40;
struct Lanes
{
  std::array<LaneSlot*, lanes::MOST> slot{};
  u32 n = 0;
  std::atomic<u32> next{0}, first_serial{MOST_JOBS};
  std::array<u8, MOST_JOBS> status{}, why{}, setting{};
  // the game's thread's, for the lanes' threads
  u8* bias = nullptr;
  sim_arena* arena = nullptr;
  u64 time = 0;
  u32 irq = 0;
  unsigned mxcsr = 0;
  u8* from = nullptr;
  bool stacks_ready = false, broken = false;
  std::string broken_why;
  // the rule (LanesFor): a step's time on this PC (us, averages: the steps whose batch ran on one core, and on lanes),
  // the frame's work after its last batch with the tail (us, an average), the last batch's start and choice
  double step_us = 600, step_lanes_us = 0, after_us = 5000;
  u64 frame = ~0ull;
  double last_e_us = 0, last_predicted = 0;
  bool last_lanes = false, frame_lanes = false;
  u64 frames = 0, frames_lanes = 0, off_busy = 0, held_to = 0;  // (off_busy: batches that needed lanes on a PC with no idle thread)
  double cpu_at = 0, cpu_at_frame = -1;  // the process's CPU time (s) at the race's first batch, and that frame
  // what a whole batch costs here (us, averages, for the stop line): on one core plain (RunWhole), on lanes (RunLanes)
  double plain_us = 0, lanes_us = 0;
  u64 last_start = 0;
  u32 last_step = NONE;
  // counted since the game began
  u64 batches = 0, jobs = 0, merged = 0, serial = 0, live_in = 0, guard_back = 0, stack_bad = 0;
  u64 by_why[LANE_WHYS] = {};
  u64 batches_first = 0, batches_again = 0, ns = 0, ns_lanes = 0, ns_merge = 0, ns_serial = 0;
  u64 off_steps = 0;  // batches the rule left on one core
  u64 checked = 0, differing = 0;
};
Lanes s_ln;
__thread LaneSlot* t_slot = nullptr;

// sim_lane_hook: the job stops here, before its write (its context is left: what it wrote is put back)
APP_PROGRAM_ABI void LaneSerial(int why)
{
  LaneSlot& s = *t_slot;
  s.status = L_SERIAL;
  s.why = why;
  sim_ctx_switch(&s.job, &s.sched);
  __builtin_unreachable();
}
APP_PROGRAM_ABI void LaneFaulted()
{
  LaneSerial(SIM_LANE_FAULT);
}
// sim_lane_copy_hook: a copy out of the batch's scratch into main memory, inside the job's own records or a stop
APP_PROGRAM_ABI void LaneCopy(const void* dst, uint32_t n)
{
  const u32 a = static_cast<u32>(reinterpret_cast<std::uintptr_t>(dst));
  for (const Span& sp : s_b.layout[s_b.index[t_slot->k]].spans)
    if (a >= sp.address && a - sp.address <= sp.size && n <= sp.size - (a - sp.address))
      return;
  LaneSerial(SIM_LANE_COPY);
}
APP_PROGRAM_ABI void LaneEntry(void* p)
{
  LaneSlot& s = *static_cast<LaneSlot*>(p);
  using Task = void(APP_PROGRAM_ABI*)(void*);
  reinterpret_cast<Task>(sim_fn_host(TASK))(ppc_mem_bias + s_b.job[s.k].machine);
  s.status = L_DONE;
  sim_ctx_switch(&s.job, &s.sched);
  __builtin_unreachable();
}

void PlainTook(u64 ns)
{
  double& p = s_ln.plain_us;
  p += (ns / 1e3 - p) / (p == 0 ? 1.0 : 16.0);
}

void SerialFrom(u32 k)
{
  u32 f = s_ln.first_serial.load();
  while (k < f && !s_ln.first_serial.compare_exchange_weak(f, k))
  {
  }
}

// a lane's work (lanes::Run): jobs in game order, one at a time, until none is left before the first serial point
void LaneWork(unsigned lane, void*)
{
  Lanes& L = s_ln;
  LaneSlot& s = *L.slot[lane];
  u8* const bias = ppc_mem_bias;
  sim_arena* const arena = app_arena;
  sim_lc_rec_t* const rec = sim_lc_rec;
  u8* const from = sim_lc_from;
  const int worker = sim_on_worker;
  if (lane != 0)
  {
    ppc_mem_bias = L.bias;
    app_arena = L.arena;
    sim_on_worker = 1;  // (the console's clock and interrupts' word: a thread's own, from the game's at the batch)
    app_os_worker_begin(L.time, L.irq);
    host_fpmode_set(L.mxcsr);  // (rounding and flush-to-zero: the game's thread's)
  }
  t_lane = &s.lane;
  t_slot = &s;
  sim_lc_rec = &s.lane.rec;
  sim_lc_from = L.from;
  std::memcpy(s.lane.cache, s_lane.cache, SCRATCH);  // (the batch's start: the game's lane holds it until the merge)
  u8* const lo = L.bias + SIM_STACK + lane * LANE_STACK;
  for (;;)
  {
    const u32 k = L.next.fetch_add(1);
    if (k + 1 >= s_b.jobs || k >= L.first_serial.load())
      break;
    s.k = k;
    s.status = L_NONE;
    s.why = 0;
    sim_lane_setting_used = 0;
    sim_lane_hook = &LaneSerial;
    sim_lane_copy_hook = &LaneCopy;
    t_in_lane_job = true;
    sim_ctx_make(&s.job, lo, lo + LANE_STACK_TOP, &LaneEntry, &s);
    sim_ctx_switch(&s.sched, &s.job);
    t_in_lane_job = false;
    sim_lane_hook = nullptr;
    sim_lane_copy_hook = nullptr;
    Close(&s_b.rec[k]);  // (a stopped job's too: its bits cleared)
    L.status[k] = s.status;
    L.why[k] = static_cast<u8>(s.why);
    L.setting[k] = static_cast<u8>(sim_lane_setting_used);
    if (s.status != L_DONE)
      SerialFrom(k);
  }
  t_lane = &s_lane;
  t_slot = nullptr;
  sim_lc_rec = rec;
  sim_lc_from = from;
  if (lane != 0)
  {
    sim_on_worker = worker;
    app_arena = arena;
    ppc_mem_bias = bias;
  }
}

// Each lane's stack below the game thread's in the sim's stack, its lowest bytes and its gap filled with the canary
// once (a lane that ran past its stack, or the game's thread past the lanes' top, is seen: StacksSound)
bool StacksReady()
{
  Lanes& L = s_ln;
  if (L.stacks_ready)
    return true;
  u8 here = 0;
  const std::uintptr_t sp = reinterpret_cast<std::uintptr_t>(&here), base = reinterpret_cast<std::uintptr_t>(ppc_mem_bias + SIM_STACK);
  if (sp < base + LANES_STACK + 0x10000 || sp >= base + SIM_STACK_SIZE)
  {
    L.broken = true;
    L.broken_why = "the game's thread is not on the sim's stack's top half";
    return false;
  }
  std::memset(ppc_mem_bias + SIM_STACK, CANARY_BYTE, LANES_STACK);
  L.stacks_ready = true;
  return true;
}
bool StacksSound()
{
  const u8* const base = ppc_mem_bias + SIM_STACK;
  for (u32 i = 0; i < lanes::MOST; ++i)
    for (const u32 at : {i * LANE_STACK, i * LANE_STACK + LANE_STACK_TOP})
      for (u32 j = 0; j < CANARY; ++j)
        if (base[at + j] != CANARY_BYTE)
          return false;
  return true;
}
// the deepest a lane's stack was used (bytes), from the canary left above its bottom
u32 StackDeepest()
{
  const u8* const base = ppc_mem_bias + SIM_STACK;
  u32 deepest = 0;
  for (u32 i = 0; i < lanes::MOST; ++i)
  {
    u32 j = CANARY;
    while (j < LANE_STACK_TOP && base[i * LANE_STACK + j] == CANARY_BYTE)
      ++j;
    deepest = std::max(deepest, LANE_STACK_TOP - j);
  }
  return deepest;
}

void WriteGuard(const Guard& g)
{
  for (u32 i = 0; i < GUARD_WORDS; ++i)
  {
    const GuardWord& w = WORDS[i];
    u32 address = w.address;
    if (w.pointer)
      address = InRam(address, 4) ? Read32(address) + w.offset : 0;
    if (InRam(address, w.size) || InWindow(address, w.size))
      for (u32 b = 0; b < w.size; ++b)
        ppc_mem_bias[address + b] = static_cast<u8>(g.words[i] >> (8 * (w.size - 1 - b)));
  }
  const u32 header = Read32(COURSE_HEADER);
  if (g.objects.empty() || !InRam(header, OBJECTS + 4))
    return;
  const u32 first = Read32(header + OBJECT_FIRST), at = Read32(header + OBJECTS);
  u8* p = Ram() + (at - layout::RAM) + first * OBJECT_SIZE;
  for (std::size_t i = 0; i < g.objects.size(); ++i)
    std::memcpy(p + i * OBJECT_SIZE, &g.objects[i], 4);
}

// job k's result taken into the batch's cache in its turn: 0 when its live-ins hold the values it read
bool Merge(u32 k)
{
  Batch& b = s_b;
  const Record& r = b.rec[k];
  u8* const cache = BatchCache();
  for (const Word& w : r.reads)
    if (((WordAt(cache, w.word) ^ w.value) & ByteMask(w.mask)) != 0)
      return false;
  u32 moved[64];
  const std::size_t carried = r.carried.size();
  std::vector<u32> more(carried > 64 ? carried : 0);
  u32* const value = carried > 64 ? more.data() : moved;
  for (std::size_t i = 0; i < carried; ++i)
  {
    const u32 v = WordAt(cache, r.carried[i].from);
    value[i] = r.carried[i].canon ? sim_lc_canon(v) : v;
  }
  for (const Word& o : r.outputs)
  {
    u8* p = cache + o.word * 4;
    for (u32 i = 0; i < 4; ++i)
      if ((o.mask >> i & 1) != 0)
        p[i] = static_cast<u8>(o.value >> (24 - 8 * i));
  }
  for (std::size_t i = 0; i < carried; ++i)
    PutWord(cache, r.carried[i].word, value[i]);
  if (s_ln.setting[k] != 0)
    sim_rule_lane_setting_put();  // (the seat setting's word as the job's end left it: sim_lanes.h)
  return true;
}

// The batch on `n` lanes, all its jobs run (as RunChosen with every machine chosen): b.run, b.rec, b.whole as it leaves
// them, for Remember
void RunLanes(u32 n)
{
  Batch& b = s_b;
  Lanes& L = s_ln;
  const u64 t0 = Now();
  BeginRun(false);
  const bool guard = GuardOn();
  Guard start;
  ReadGuard(&start);
  b.guard = start;
  for (u32 i = 0; i < CARS; ++i)
    b.run[i] = true;
  for (u32 k = 0; k < b.jobs; ++k)
  {
    b.whole[k] = b.put[k] = false;
    b.guard_in[k] = start;
    L.status[k] = L_NONE;
    L.setting[k] = 0;
  }
  for (u32 i = 0; i < n; ++i)
    if (L.slot[i] == nullptr)
      L.slot[i] = new LaneSlot;
  L.n = n;
  L.next = 0;
  L.first_serial = b.jobs - 1;
  L.bias = ppc_mem_bias;
  L.arena = app_arena;
  app_os_worker_state(&L.time, &L.irq);
  L.mxcsr = host_fpmode_get();
  L.from = sim_lc_from;
  // The machines' records' pages written once here, each byte as it is (APP_LANES_TOUCH=0: not): the undo log's guard
  // takes a page's first write in a step as a fault and opens the page (mprotect), which on lanes running at once costs
  // every other lane's core a TLB flush; done here, on one thread, before them. Its shadow compare sees nothing changed.
  static const bool touch = std::getenv("APP_LANES_TOUCH") == nullptr || std::strcmp(std::getenv("APP_LANES_TOUCH"), "0") != 0;
  if (touch)
    for (u32 k = 0; k + 1 < b.jobs; ++k)
      for (const Span& sp : b.layout[b.index[k]].spans)
        for (u32 a = sp.address & ~0xFFFu; a < sp.address + sp.size; a += 0x1000)
        {
          volatile u8* const q = Ram() + (std::max(a, sp.address) - layout::RAM);
          *q = *q;
        }
  const u64 t1 = Now();
  if (!s_lane.lost)  // (a batch whose cache BeginRun could not take: every job on the game's thread)
    lanes::Run(n, &LaneWork, nullptr);
  else
    L.first_serial = 0;
  const u64 t2 = Now();
  u32 fs = std::min<u32>(L.first_serial.load(), b.jobs - 1);
  if (!StacksSound())
  {
    ++L.stack_bad;
    L.broken = true;
    L.broken_why = "a stack ran past its end";
    fs = 0;
  }
  Guard after;
  ReadGuard(&after);
  if (after.words != start.words || after.objects != start.objects)
  {
    ++L.guard_back;  // (a write of a lane the serial points did not stop: taken back, the batch run on one thread)
    WriteGuard(start);
    fs = 0;
  }
  for (u32 k = 0; k < fs; ++k)
  {
    if (!Merge(k))
    {
      ++L.live_in;
      fs = k;
      break;
    }
    ++L.merged;
  }
  for (u32 k = 0; k < b.jobs; ++k)
    if (L.status[k] == L_SERIAL && L.why[k] < LANE_WHYS)
      ++L.by_why[L.why[k]];  // (every stop, the first's and those after it)
  // the jobs from the first serial point on: their records as they started (a lane may have run them), then each in
  // its turn on the game's thread
  for (u32 k = fs; k < b.jobs; ++k)
    if (L.status[k] != L_NONE)
      Scatter(b.layout[b.index[k]], b.starts[b.index[k]]);
  const u64 t3 = Now();
  for (u32 k = fs; k < b.jobs; ++k)
  {
    if (guard)
      b.guard_in[k] = b.guard;
    RunJob(k, false);
    ++L.serial;
    if (guard)
    {
      Guard g;
      ReadGuard(&g);
      if (g.words != b.guard.words || g.objects != b.guard.objects)
      {
        b.whole[k] = true;
        ++b.guard_written;
        b.guard = std::move(g);
      }
    }
  }
  EndRun(false);
  const u64 t4 = Now();
  ++L.batches;
  L.jobs += b.jobs;
  L.ns += t4 - t0;
  L.lanes_us += ((t4 - t0) / 1e3 - L.lanes_us) / (L.lanes_us == 0 ? 1.0 : 16.0);
  L.ns_lanes += t2 - t1;
  L.ns_merge += t3 - t2;
  L.ns_serial += t4 - t3;
}

// The lanes' mode and count: APP_LANES_MODE off (the default) | auto (the rule below) | on | check, APP_LANES=<lanes>
// (2..8; the default 8, at most the hardware threads less one). Off by default (measured 2026-11-21, handbook/sim.md
// "Lanes"): on Windows auto woke lanes in at most 6 of 5058 frames of a light race, but in the owner's case it gained only with the rollback
// worker off and the PC half busy (frames over the budget about halved, +4-9% CPU), nothing with the worker on (the
// player's default) or the PC busy; Linux was measured only under WSL, where lanes lose, and no real Linux PC was
// reachable.
const char* LanesMode()
{
  static const char* const v = std::getenv("APP_LANES_MODE");
  return v != nullptr ? v : "off";
}
u32 LanesCount()
{
  static const u32 n = [] {
    const char* v = std::getenv("APP_LANES");
    const u32 usable = lanes::Usable();
    u32 c = v != nullptr ? static_cast<u32>(std::strtoul(v, nullptr, 10)) : 8u;
    c = std::min<u32>(c, lanes::MOST);
    return usable > 1 ? std::min(c, usable - (v != nullptr ? 0u : 1u)) : 1u;
  }();
  return n;
}
// the frame's budget for its work (us): its period (the game's 59.94 a second, app_frame_for_lanes) less a margin
// (APP_LANES_MARGIN_US, 2500 the default: the pace's own margin and a step's spread); APP_LANES_BUDGET_US: another
double LanesBudget(double period_us)
{
  static const double fixed = [] {
    const char* e = std::getenv("APP_LANES_BUDGET_US");
    return e != nullptr ? std::strtod(e, nullptr) : 0.0;
  }();
  static const double margin = [] {
    const char* e = std::getenv("APP_LANES_MARGIN_US");
    return e != nullptr ? std::strtod(e, nullptr) : 2500.0;
  }();
  return fixed > 0 ? fixed : period_us - margin;
}

// How many lanes this batch takes (0: one core). The rule (constraint 2 of the brief): lanes only when the frame needs
// them. At each batch, the frame's work if it went on on one core: its work so far (from its pace's end), the steps it
// still runs (a run again's: from this step to the newest and the new one; a new step's: itself) times a step's time
// on one core here, and its work after its last batch (the drawing, the host's turn before the next pace); lanes when
// that passes the frame's budget (its period less a margin) and lanes beat one core here. Every time is measured on
// this PC: a step's (from one batch to the next of the run of steps after a rollback), the work after (from the frame's
// own work, an average). It decides speed only, never a result (lanes end with the serial run's memory), so a time may
// decide it. Offline (a step a frame) and online without a deep rollback the batch stays on one core; a frame that
// falls behind takes lanes for its steps that are left.
// the process's CPU time so far (s, every thread's)
void ProcessCpu(double* user, double* sys)
{
#if defined(_WIN32)
  FILETIME c{}, e{}, k{}, u{};
  if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u))
    *user = ((static_cast<u64>(u.dwHighDateTime) << 32) | u.dwLowDateTime) / 1e7,
    *sys = ((static_cast<u64>(k.dwHighDateTime) << 32) | k.dwLowDateTime) / 1e7;
#else
  struct rusage r{};
  if (getrusage(RUSAGE_SELF, &r) == 0)
    *user = r.ru_utime.tv_sec + r.ru_utime.tv_usec / 1e6, *sys = r.ru_stime.tv_sec + r.ru_stime.tv_usec / 1e6;
#endif
}

// The PC's idle hardware threads now (Windows: GetSystemTimes' idle time over the last quarter second at least, our
// own helpers' work counted as idle, since it is theirs to take again): a lane needs a thread nobody else is using.
// Measured 2026-11-21: with the PC 84-89% busy (16 threads) lanes took a third to a half of the frames for +10-44%
// CPU and no gain (frames over the budget as off's or more). Elsewhere: no measure (64).
double IdleThreads()
{
#if defined(_WIN32)
  static u64 at = 0, idle_at = 0, busy_at = 0;
  static double v = 64;
  const u64 now = Now();
  if (at != 0 && now - at < 250000000ull)
    return v;
  FILETIME i{}, k{}, u{};
  if (!GetSystemTimes(&i, &k, &u))
    return v;
  const u64 idle = ((static_cast<u64>(i.dwHighDateTime) << 32) | i.dwLowDateTime) * 100;  // (100 ns units)
  const u64 busy = lanes::Took().busy_ns;
  if (at != 0 && now - at < 2000000000ull)  // (a sample over more than 2 s says nothing of now: a new start)
    v = static_cast<double>(idle - idle_at + (busy - busy_at)) / static_cast<double>(now - at);
  at = now, idle_at = idle, busy_at = busy;
  return v;
#else
  return 64;
#endif
}

u32 LanesFor(u32 step, bool again)
{
  Lanes& L = s_ln;
  const u64 now = Now();
  if (L.cpu_at_frame < 0)
  {
    // (the stop line's CPU a frame: from the race's first batch, whatever the mode)
    double user = 0, sys = 0, f[5];
    ProcessCpu(&user, &sys);
    app_frame_for_lanes(f);
    L.cpu_at = user + sys;
    L.cpu_at_frame = f[3];
  }
  const bool before_lanes = L.last_lanes;  // (the batch before ran on lanes: RunLanes's caller says it)
  L.last_lanes = false;
  if (again && step == L.last_step + 1 && L.last_start != 0)  // (a step: at most 20 ms, a load's pause is none)
  {
    double& avg = before_lanes ? L.step_lanes_us : L.step_us;
    const double took = std::min(static_cast<double>(now - L.last_start) / 1e3, 20000.0);
    avg += (took - avg) / (avg == 0 ? 1.0 : 16.0);
  }
  L.last_start = now;
  L.last_step = step;
  const char* mode = LanesMode();
  if (std::strcmp(mode, "off") == 0 || LanesCount() < 2 || L.broken)
    return 0;
  double f[5];
  app_frame_for_lanes(f);
  const double e_us = f[0] * 1e6;
  const u64 frame = static_cast<u64>(f[3]);
  if (frame != L.frame)
  {
    // the frame before's work after its last batch: its work less where its last batch began and that step, with
    // the host's turn after it (at most 20 ms: a load's pause is none)
    if (L.frame != ~0ull && frame == L.frame + 1 && f[1] > 0)
    {
      const double last_step = before_lanes && L.step_lanes_us > 0 ? L.step_lanes_us : L.step_us;
      const double after = std::clamp(f[1] * 1e6 - L.last_e_us - last_step + f[2] * 1e6, 0.0, 20000.0);
      L.after_us += (after - L.after_us) / 16.0;
    }
    L.frame = frame;
    ++L.frames;
    L.frame_lanes = false;
  }
  L.last_e_us = e_us;
  const double left = again ? static_cast<double>(s_b.max_step - step + 2) : 1.0;
  L.last_predicted = e_us + left * L.step_us + L.after_us;
  // (no test of whether lanes beat one core here: the batches a rule could compare are of other kinds (a run again run
  // whole against first runs, recorded on lanes) and from other frames (lanes run in the slow ones), so the test
  // measured 2026-11-21 left lanes off in most frames that needed them; where lanes lose, the default is off)
  if (std::strcmp(mode, "auto") == 0)
  {
    // the frame needs them; then as many lanes as the PC has idle threads (the game's thread is lane 0, so one idle
    // thread is left over for the rest: the drawing's threads, the system)
    const u32 idle = static_cast<u32>(std::max(0.0, IdleThreads()));
    const u32 n = std::min(LanesCount(), idle);
    // (APP_LANES_HOLD=N: a frame that needed them keeps them for the next N frames, every batch; 0 the default:
    // measured 2026-11-21, a hold of 30 cost +20% CPU in the owner's case for no clear gain)
    static const u64 hold = [] {
      const char* e = std::getenv("APP_LANES_HOLD");
      return e != nullptr ? std::strtoull(e, nullptr, 10) : 0ull;
    }();
    const bool needed = L.last_predicted > LanesBudget(f[4] * 1e6);
    if (needed)
      L.held_to = frame + hold;
    if ((!needed && frame > L.held_to) || n < 2)
    {
      ++(n < 2 && needed ? L.off_busy : L.off_steps);
      return 0;
    }
    return StacksReady() ? n : 0;
  }
  return StacksReady() ? LanesCount() : 0;
}
// a batch ran on lanes (the rule's measures: the step's time on lanes, the frames that used them)
void LanesUsed()
{
  Lanes& L = s_ln;
  L.last_lanes = true;
  if (L.frame_lanes)
    return;
  L.frame_lanes = true;
  ++L.frames_lanes;
}

// "check" (APP_LANES_MODE=check): the batch on lanes, then serially from the same memory (as the path off), compared
// word by word (main memory, the scratch, the data window, the tree's host data); the serial run's memory goes on
Copy s_lanes_after;
void LanesCheck(u32 step, u32 n)
{
  s_before.Take();
  RunLanes(n);
  s_lanes_after.Take();
  const bool serial_in_lanes = s_ln.first_serial.load() == 0;
  s_before.Give();
  RunWhole();
  s_whole.Take();
  u32 first = 0;
  const u32 ram = CountWords(s_whole.ram.data(), s_lanes_after.ram.data(), static_cast<u32>(s_whole.ram.size()), &first);
  u32 first_cache = 0, first_window = 0;
  const u32 cache = CountWords(s_whole.cache.data(), s_lanes_after.cache.data(), SCRATCH, &first_cache);
  const u32 window = CountWords(s_whole.window.data(), s_lanes_after.window.data(),
                                static_cast<u32>(s_whole.window.size()), &first_window);
  const bool inst = s_whole.inst != s_lanes_after.inst;
  ++s_ln.checked;
  const u32 differing = ram + cache + window + (inst ? 1 : 0);
  s_ln.differing += differing;
  if (differing != 0 || Logging())
  {
    char text[256];
    std::snprintf(text, sizeof(text), "fzgx: lanes check: step %u, %u lanes%s: %u words differ (main memory %u, first "
                  "+0x%X %s; scratch %u, first +0x%X; window %u, first +0x%X; host data %s)", step, n,
                  serial_in_lanes ? " (all serial)" : "", differing, ram, first, ram ? AddressName(layout::RAM + first).c_str() : "-",
                  cache, first_cache, window, first_window, inst ? "differs" : "same");
    std::fprintf(stderr, "%s\n", text);
    Line(std::string("X,") + text);
  }
}

u64 Now()
{
  return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                              std::chrono::steady_clock::now().time_since_epoch()).count());
}

void Say()
{
  if (std::exchange(s_b.said, true))
    return;
  const std::string text = std::string("on") + (D().partial_mode.empty() ? "" : ": " + D().partial_mode) +
                           ", the native host's (the locked cache recorded whole: app_partial.cpp)";
  std::fprintf(stderr, "fzgx: partial rollback: %s\n", text.c_str());
  Line("X," + text);
}
}  // namespace

// The native task walk's call of the machines' task (sim_frame.c run_task): 1, this file ran it (or put it back) with
// the batch it starts; 0, the walk calls the task itself (the path off, or not a race of the core's session).
extern "C" APP_PROGRAM_ABI int app_partial_task(uint32_t manager, uint32_t node, uint32_t arg, uint32_t filter)
{
  // (the rollback worker's steps run the task whole, as the recomp's W runs it: port/moderngekko rollback_worker.cpp)
  if (sim_on_worker || Mode("off") || app_race_background || !app_core_session())
    return 0;
  Batch& b = s_b;
  const u32 step = Step();
  if (b.open)
  {
    if (b.returned < b.jobs && node == b.job[b.returned].node && arg == b.job[b.returned].machine)
    {
      if (++b.returned == b.jobs)
        b.open = false;
      return 1;
    }
    Line("X,a call of the task that the open batch does not hold, step " + std::to_string(step));
    b.open = false;
  }
  if (b.passing)
  {
    // (a batch the rule runs plain: the walk calls the task itself, as with the path off)
    if (b.returned < b.jobs && node == b.job[b.returned].node && arg == b.job[b.returned].machine)
    {
      if (++b.returned == b.jobs)
        b.passing = false;
      return 0;
    }
    b.passing = false;
  }
  if (!Collect(manager, node, arg, filter) || !CollectIndexes())
    return 0;
  Say();
  const u64 began = Now();
  // a step's last run counts while the memory is the same moment (a race's start or end, a scrubber's jump or a
  // practice's key forget them all: Rollback::Moments)
  const u32 moment = RollbackMoments();
  if (moment != b.moment)
  {
    b.moment = moment;
    b.max_step = 0;
  }
  const Kept& last = b.kept[step % KEEP];
  const bool again_step = step != 0 && step <= b.max_step;
  const Kept* old = again_step && last.step == step && last.moment == moment ? &last : nullptr;
  b.max_step = std::max(b.max_step, step);
  // the rule (PlainAt, Decide): its estimate in either mode, its choice at each new step
  Rule& rule = s_rule;
  const u32 estimate = Estimate(step, moment, std::min<u32>(Ram()[game::MACHINE_COUNT_AT - layout::RAM], CARS), again_step);
  if (again_step)
  {
    ++rule.since;
    rule.estimate += (estimate - rule.estimate) / 64.0;
  }
  else
    Decide(b.jobs);
  // the lanes' rule (LanesFor): a batch whose jobs all run takes lanes when the frame needs them
  const u32 lanes_n = LanesFor(step, again_step);
  const bool lanes_check = lanes_n > 1 && std::strcmp(LanesMode(), "check") == 0;
  if (old == nullptr && !rule.record && lanes_n < 2)
  {
    // (the rule: the record does not pay now; the step runs as the path off runs it, the walk's own calls, and
    // nothing is kept)
    ++rule.plain;
    ++b.batches;
    b.passing = b.jobs > 1;
    b.returned = 1;
    return 0;
  }
  LayOut(std::min<u32>(Ram()[game::MACHINE_COUNT_AT - layout::RAM], CARS), &b.layout);
  if (old == nullptr && again_step)
    ++(last.step == NONE ? b.again_forgotten : b.again_ring);
  ++b.batches;
  b.again += old != nullptr ? 1 : 0;
  const bool in_range = D().partial_to == 0 || (step >= D().partial_from && step <= D().partial_to);
  bool whole = false;  // (the batch run whole and plain: its kept last run stands)
  u32 chosen_n = 0;
  const auto expected = [&] {
    chosen_n = Choose(step, old);
    const u32 n = Expected(*old);
    rule.extra += (static_cast<double>(n) - estimate - rule.extra) / 64.0;
    return n;
  };
  if (Mode("check") && in_range && old != nullptr && expected() >= PlainAt(b.jobs))
  {
    // (check: a run again the rule runs whole is not checked; the next run's put-backs from the kept run are)
    whole = true;
    RunWhole();
    ++b.plain;
  }
  else if (Mode("check") && in_range && old != nullptr)
    CheckBatch(step, old);
  else
  {
    const u64 t0 = Now();
    s_ph = old != nullptr ? 1 : 0;
    const u32 chosen = old != nullptr ? (expected(), chosen_n) : Choose(step, old);
    const u64 t1 = Now();
    whole = old != nullptr && Expected(*old) >= PlainAt(b.jobs);
    // (lanes: a first run, or a run again the rule runs whole; recorded either way, so its run again can put back)
    const bool on_lanes = lanes_n > 1 && (old == nullptr || whole);
    rule.recorded += old == nullptr && !again_step && rule.record ? 1 : 0;
    const u32 failed = whole || on_lanes ? 0 : RunChosen(step, old);
    if (on_lanes)
    {
      LanesUsed();
      ++(old != nullptr ? s_ln.batches_again : s_ln.batches_first);
      // (check: every APP_LANES_CHECK_EVERY-th such batch, 1 the default; the serial run's memory goes on, nothing
      // remembered; the others run on lanes as "on")
      static const u32 every = std::max(1ul, std::strtoul(std::getenv("APP_LANES_CHECK_EVERY") ? std::getenv("APP_LANES_CHECK_EVERY") : "1", nullptr, 10));
      const bool check_this = lanes_check && (s_ln.batches_first + s_ln.batches_again - 1) % every == 0;
      if (check_this)
        LanesCheck(step, lanes_n);
      else
        RunLanes(lanes_n);
      // (remembered only where the serial path would: a first run the rule records; a first run it runs plain and a
      // run again run whole leave the kept run as it was, so the runs again choose as they would without lanes)
      whole = check_this || old != nullptr || !rule.record;
    }
    else if (whole)
    {
      RunWhole();
      ++b.plain;
    }
    const u64 t2 = Now();
    if (!whole)
      Remember(step);
    s_phase[s_ph][0] += t1 - t0;
    s_phase[s_ph][6] += t2 - t1;
    s_phase[s_ph][4] += Now() - t2;
    b.live_in_failed += failed;
    if (Logging() && old != nullptr)
    {
      u32 ran = 0;
      for (u32 i = 0; i < CARS; ++i)
        ran += b.run[i] ? 1 : 0;
      Line("B," + std::to_string(step) + "," + std::to_string(chosen) + " chosen," + std::to_string(ran) + " ran," +
           std::to_string(failed) + " failed");
    }
  }
  u32 ran = 0;
  for (u32 i = 0; i < CARS; ++i)
    ran += b.run[i] ? 1 : 0;
  if (old != nullptr)
    b.ran += ran;
  const u64 took = Now() - began;
  (old != nullptr ? b.ns_again : b.ns_first) += took;
  // (APP_PARTIAL_PHASES: a run again's time by the machines it ran)
  const u32 bucket = old == nullptr ? CARS + 1 : whole ? CARS + 2 : ran;
  s_by_ran[bucket][0] += took;
  ++s_by_ran[bucket][1];
  b.open = b.jobs > 1;
  b.returned = 1;
  return 1;
}

// The rollback worker's adoption forgets a step's kept run (fzgx/rollback_worker.h SetForget)
extern "C" void app_partial_forget(uint32_t step)
{
  s_b.kept[step % KEEP].step = NONE;
}

// The game's end (the core's Shutdown): the run's line (lanes_partial_call.cpp PartialStop)
extern "C" void app_partial_stop(void)
{
  Batch& b = s_b;
  if (b.batches != 0)
  {
    char text[640];
    std::snprintf(text, sizeof(text),
                  "fzgx: partial rollback%s%s: %llu batches, %llu run again (machines run in them: %llu; failed "
                  "locked-cache checks %llu; run by the guard: %llu for a word written, %llu batches from the objects "
                  "on; run for an earlier job's write into their records: %llu), %llu block copies out of the cache, %llu checked, %llu differing; batches %.1f us first, %.1f "
                  "us again (mean)",
                  D().partial_mode.empty() ? "" : " ", D().partial_mode.c_str(), static_cast<unsigned long long>(b.batches),
                  static_cast<unsigned long long>(b.again), static_cast<unsigned long long>(b.ran),
                  static_cast<unsigned long long>(b.live_in_failed), static_cast<unsigned long long>(b.guard_written),
                  static_cast<unsigned long long>(b.guard_diverged), static_cast<unsigned long long>(b.written_into),
                  static_cast<unsigned long long>(b.stores),
                  static_cast<unsigned long long>(b.checked), static_cast<unsigned long long>(b.differing),
                  b.batches > b.again ? b.ns_first / 1e3 / static_cast<double>(b.batches - b.again) : 0.0,
                  b.again != 0 ? b.ns_again / 1e3 / static_cast<double>(b.again) : 0.0);
    std::fprintf(stderr, "%s\n", text);
    Line(std::string("X,") + text);
    std::snprintf(text, sizeof(text), "fzgx: partial rollback: runs again with no last run (run whole): %llu forgotten at "
                  "a worker's adoption, %llu older than the %u steps kept", static_cast<unsigned long long>(b.again_forgotten),
                  static_cast<unsigned long long>(b.again_ring), KEEP);
    std::fprintf(stderr, "%s\n", text);
    Line(std::string("X,") + text);
    const Rule& r = s_rule;
    std::snprintf(text, sizeof(text), "fzgx: partial rollback: the rule: runs again run whole and plain %llu (from %u "
                  "machines of 30 to run); steps recorded %llu, run plain %llu, %llu turns; estimate %.1f machines + %.1f, "
                  "%.1f runs again a step", static_cast<unsigned long long>(b.plain), PlainAt(CARS),
                  static_cast<unsigned long long>(r.recorded), static_cast<unsigned long long>(r.plain),
                  static_cast<unsigned long long>(r.turns), r.estimate, r.extra, r.again);
    std::fprintf(stderr, "%s\n", text);
    Line(std::string("X,") + text);
    std::snprintf(text, sizeof(text), "fzgx: partial rollback: the locked cache: %llu accesses added to the record (the rest served inline), %llu batches "
                  "whose record a direct access ended (%llu faults)", static_cast<unsigned long long>(s_lane.accesses),
                  static_cast<unsigned long long>(b.lost), static_cast<unsigned long long>(s_lane.faults));
    std::fprintf(stderr, "%s\n", text);
    Line(std::string("X,") + text);
    if (b.checked != 0)
      std::fprintf(stderr, "fzgx: partial rollback check: the same batches from the same memory, mean: whole without the record "
                   "%.1f us, whole with it %.1f us, partly (as run again) %.1f us\n", s_check_ns[0] / 1e3 / b.checked,
                   s_check_ns[1] / 1e3 / b.checked, s_check_ns[2] / 1e3 / b.checked);
    if (std::getenv("APP_PARTIAL_PHASES") != nullptr)
      for (u32 a = 0; a < 2; ++a)
      {
        const double n = static_cast<double>(a ? b.again : b.batches - b.again) * 1e3;
        if (n != 0)
          std::fprintf(stderr, "fzgx: partial rollback: phases of %s (us a batch): choose %.1f, run %.1f (begin %.1f, the "
                       "task %.1f, put-backs %.1f, end %.1f), remember %.1f\n", a ? "runs again" : "first runs",
                       s_phase[a][0] / n, s_phase[a][6] / n, s_phase[a][1] / n, s_phase[a][2] / n, s_phase[a][5] / n,
                       s_phase[a][3] / n, s_phase[a][4] / n);
      }
    if (std::getenv("APP_PARTIAL_PHASES") != nullptr)
    {
      std::string text;
      for (u32 n = 0; n <= CARS + 2; ++n)
        if (s_by_ran[n][1] != 0)
          text += (n == CARS + 1 ? std::string(" first") : n == CARS + 2 ? std::string(" plain") : " " + std::to_string(n)) + ":" + std::to_string(s_by_ran[n][1]) +
                  ":" + std::to_string(s_by_ran[n][0] / 1000 / s_by_ran[n][1]);
      std::fprintf(stderr, "fzgx: partial rollback: batches by machines run (machines:batches:us a batch):%s\n", text.c_str());
    }
    for (u32 i = 0; i < MOST_PCS && s_fault_pc[i] != 0; ++i)
      std::fprintf(stderr, "fzgx: partial rollback: a direct access of the cache from pc %llx, %llu times\n",
                   static_cast<unsigned long long>(s_fault_pc[i]), static_cast<unsigned long long>(s_fault_n[i]));
  }
  if (s_ln.batches != 0 || s_ln.off_steps != 0)
  {
    const Lanes& L = s_ln;
    const lanes::Times t = lanes::Took();
    const double nb = L.batches != 0 ? static_cast<double>(L.batches) : 1.0;
    char text[1400];
    std::snprintf(text, sizeof(text), "fzgx: lanes: %s, %u lanes; %llu batches on lanes (%llu with no kept run, %llu runs again "
                  "whole), %llu left on one core by the rule (%llu more that needed lanes, with no idle thread); frames that used lanes %llu of %llu (a frame's budget %.0f "
                  "us; a step %.0f us here on one core, %.0f on lanes; a frame's work after its last batch %.0f us; a "
                  "whole batch %.0f us on lanes, %.0f plain); jobs %llu: %llu taken "
                  "from lanes, %llu on the game's thread (live-ins that differed %llu, guard written on a lane %llu, "
                  "stacks past their end %llu, the deepest %u bytes); a batch %.1f us: lanes %.1f, merge %.1f, serial "
                  "%.1f; helpers: woken in %.1f us, working %.1f us a batch, the game's thread waited %.1f us%s%s",
                  LanesMode(), LanesCount(), static_cast<unsigned long long>(L.batches),
                  static_cast<unsigned long long>(L.batches_first), static_cast<unsigned long long>(L.batches_again),
                  static_cast<unsigned long long>(L.off_steps), static_cast<unsigned long long>(L.off_busy),
                  static_cast<unsigned long long>(L.frames_lanes),
                  static_cast<unsigned long long>(L.frames), LanesBudget(1001.0 / 60000.0 * 1e6), L.step_us,
                  L.step_lanes_us, L.after_us, L.lanes_us, L.plain_us,
                  static_cast<unsigned long long>(L.jobs), static_cast<unsigned long long>(L.merged),
                  static_cast<unsigned long long>(L.serial), static_cast<unsigned long long>(L.live_in),
                  static_cast<unsigned long long>(L.guard_back), static_cast<unsigned long long>(L.stack_bad),
                  L.stacks_ready ? StackDeepest() : 0u, L.ns / 1e3 / nb, L.ns_lanes / 1e3 / nb, L.ns_merge / 1e3 / nb,
                  L.ns_serial / 1e3 / nb, t.runs ? t.wake_ns / 1e3 / t.runs : 0.0, t.runs ? t.busy_ns / 1e3 / t.runs : 0.0,
                  t.runs ? t.wait_ns / 1e3 / t.runs : 0.0, L.broken ? "; off: " : "", L.broken ? L.broken_why.c_str() : "");
    std::fprintf(stderr, "%s\n", text);
    Line(std::string("X,") + text);
    static const char* const WHY[LANE_WHYS] = {"?", "a mine's hit", "the rumble", "sound", "effects", "the hand-over",
                                               "the CPU target", "a copy out of the cache", "a copy out of the cache",
                                               "an access the record missed", "interrupts on"};
    std::string whys;
    for (u32 w = 0; w < LANE_WHYS; ++w)
      if (L.by_why[w] != 0)
        whys += " " + std::to_string(w) + (w <= SIM_LANE_IRQ && WHY[w] ? std::string(" (") + WHY[w] + ")" : std::string()) + ":" +
                std::to_string(L.by_why[w]);
    std::fprintf(stderr, "fzgx: lanes: jobs stopped at a serial point, by place (sim_lanes.h, rule-sites-lanes.tsv):%s\n",
                 whys.empty() ? " none" : whys.c_str());
    if (L.checked != 0)
      std::fprintf(stderr, "fzgx: lanes check: %llu batches run on lanes and serially from the same memory, %llu words "
                   "differing\n", static_cast<unsigned long long>(L.checked), static_cast<unsigned long long>(L.differing));
  }
  {
    // the process's CPU time (every thread's), for the CPU a frame lanes cost: so far, and since the race's first batch
    // over the frames since
    double user = 0, sys = 0;
    ProcessCpu(&user, &sys);
    const Lanes& L = s_ln;
    double f[5] = {};
    app_frame_for_lanes(f);
    const double frames = L.cpu_at_frame >= 0 ? f[3] - L.cpu_at_frame : 0;
    std::fprintf(stderr, "fzgx: lanes: the process's CPU time so far %.2f s (user %.2f, system %.2f); since the race's "
                 "first batch %.2f s over %.0f frames, %.0f us a frame; mode %s\n", user + sys, user, sys,
                 L.cpu_at_frame >= 0 ? user + sys - L.cpu_at : 0.0, frames,
                 frames > 0 ? (user + sys - L.cpu_at) * 1e6 / frames : 0.0, LanesMode());
  }
  {
    // a new race starts the counts again; the lanes' threads and records are kept
    Lanes& L = s_ln;
    L.batches = L.jobs = L.merged = L.serial = L.live_in = L.guard_back = L.stack_bad = 0;
    std::fill(std::begin(L.by_why), std::end(L.by_why), 0);
    L.batches_first = L.batches_again = L.ns = L.ns_lanes = L.ns_merge = L.ns_serial = L.off_steps = 0;
    L.checked = L.differing = 0;
    L.frames = L.frames_lanes = L.off_busy = L.held_to = 0;
    L.cpu_at_frame = -1;
    L.frame = ~0ull;
    L.last_lanes = L.frame_lanes = false;
    L.stacks_ready = false;  // (another race's arena next)
    L.last_start = 0;
    L.last_step = NONE;
  }
  lanes::AuditReport(AddressName);
  PartialFlush();
  // a new race's batches start from nothing (the core is entered again for each race in this process)
  b = Batch{};
  s_rule = Rule{};
  std::fill(std::begin(s_check_ns), std::end(s_check_ns), 0);
  std::memset(s_phase, 0, sizeof s_phase);
  std::memset(s_by_ran, 0, sizeof s_by_ran);
  s_lane.accesses = s_lane.faults = 0;
  std::fill(std::begin(s_fault_pc), std::end(s_fault_pc), 0);
  std::fill(std::begin(s_fault_n), std::end(s_fault_n), 0);
}
