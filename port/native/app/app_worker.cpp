// app_worker.cpp: the rollback worker's CPU context in the native program (fzgx/rollback_worker.h), the recomp's
// adapter (port/moderngekko rollback_worker.cpp) on the native host. A job's steps run in a memory of their own, W: an
// arena of its own (sim_arena_open, a slot's), whose main memory and locked cache the core's W is (rollback_worker.h
// SetMemory), the game's code reaching it through the running thread's memory base (ppc_mem_bias, app_arena: per
// thread) on the arena's own sim stack (a context of its own, sim_ctx). The steps are the frame routine's as app_step.c
// runs them (app_step_worker); the network hook is the core's rw::Hook, the mode point rw::ModePoint, with the data
// window copied around each as InWindow copies the game's (the core keeps W's window in its own ModData). What a step
// reaches of the program outside the arena is the worker's own or none (sim_arena.h sim_on_worker: the clock and the
// interrupts' word, app_os.c; the drawing's pipe, the GPU and the texture writes, gfx_dev.c; the machines' task run
// whole, app_partial.cpp; the presentation's tasks without the menu's camera, app_step.c), as app_audit.c found it.
// Anything else gives the job up: a host entry the steps must not reach (the HUD's moves), a fault on W (its
// presentation part and hardware page are inaccessible: the recomp's W gives up on hardware), the race's end cutting
// the steps. A job given up runs sync on the game's thread, as in the recomp.
//   S1 ("compare", "check"): the context runs at once on the game's thread, after the network hook.
//   S2 ("on", "async-check"): a worker's thread per slot (W, the second worker W2) runs it while the game goes on.
// The replay's front edge (fzgx/replay_front.h; port/core/src/scrub_front.cpp) is a third context of the same kind,
// "The replay's front edge" below: an arena, a context and a thread of its own, running the same steps from a
// replay's first race step to its end while the game's thread plays and draws.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <xmmintrin.h>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#endif

#include "app_kdiag.h"
#include "fzgx/guest.h"
#include "fzgx/replay_front.h"
#include "fzgx/rollback_worker.h"

// app_launch.c: one of our handlers for the program's end (app_launch.h app_at_end: atexit's and at_quick_exit's; Windows as before)
#if defined(_WIN32)
#define APP_AT_END std::atexit
#else
extern "C" void app_at_end(void (*fn)(void));
#define APP_AT_END app_at_end
#endif

#if defined(_WIN32)
#define APP_PROGRAM_ABI __attribute__((sysv_abi))
#else
#define APP_PROGRAM_ABI
#endif

extern "C" {
// sim_arena.h's, declared here with the program's convention (its own C functions take SysV's on Windows too)
struct sim_arena
{
  uint8_t* bias;
  uint32_t module;
};
struct sim_ctx
{
  void* sp;
  void *stack_lo, *stack_hi;
};
APP_PROGRAM_ABI int sim_arena_open(sim_arena* a);
APP_PROGRAM_ABI int sim_os_no_access(void* p, uint64_t size);
APP_PROGRAM_ABI void sim_ctx_make(sim_ctx* c, void* lo, void* hi, void (APP_PROGRAM_ABI* entry)(void*), void* arg);
APP_PROGRAM_ABI void sim_ctx_switch(sim_ctx* from, sim_ctx* to);
APP_PROGRAM_ABI void app_step_worker(void);                          // app_step.c: the job's steps
APP_PROGRAM_ABI void app_os_worker_state(uint64_t* time, uint32_t* irq);  // app_os.c
APP_PROGRAM_ABI void app_os_worker_begin(uint64_t time, uint32_t irq);
APP_PROGRAM_ABI void app_os_mapping_into(uint8_t* bias);
APP_PROGRAM_ABI uint32_t app_dvd_cwd(void);                 // app_dvd.c: the race's current directory (the game's thread)
APP_PROGRAM_ABI void app_dvd_worker_begin(uint32_t cwd);    // ... a worker's own, from it; its read buffer let go
APP_PROGRAM_ABI void app_dvd_worker_end(void);
APP_PROGRAM_ABI void sim_arena_inst_into(uint8_t* bias);  // sim_arena.h: the game's arena's instance page into W's
APP_PROGRAM_ABI int menu_game_camera_held(void);                     // menu.c
// app_audit.c (tests): the program's writable data closed around a job's steps on the game's thread (S1), open in here
APP_PROGRAM_ABI void app_audit_begin(void);
APP_PROGRAM_ABI void app_audit_end(void);
void app_partial_forget(uint32_t step);  // app_partial.cpp (C++: this file's convention)
extern __thread uint8_t* ppc_mem_bias;
extern __thread sim_arena* app_arena;
extern __thread int sim_on_worker;
extern __thread uint64_t gfx_worker_dropped;
extern __thread uint8_t* app_aram;  // app_sound.c: the console's ARAM (the race's on the game's thread)
app_kd_handler app_kd_worker;  // (app_kdiag.h: OnFault's counts, read by app_kdiag.cpp)
}

namespace
{
namespace rw = fzgx::rollback_worker;
namespace rf = fzgx::replay_front;
using fzgx::u32;
using fzgx::u64;
using fzgx::u8;

// sim_arena.h's parts
constexpr u32 ARENA_RAM = 0x80000000u, ARENA_RAM_SIZE = 0x01800000u;
constexpr u32 ARENA_LC = 0xE0000000u, ARENA_LC_SIZE = 0x00040000u;
constexpr u32 ARENA_STACK = 0x90000000u, ARENA_STACK_SIZE = 0x00100000u;
constexpr u32 ARENA_PRES = 0x81A00000u, ARENA_PRES_SIZE = 0x02600000u;
constexpr u32 ARENA_HWREGS = 0xCC000000u, ARENA_HWREGS_SIZE = 0x00010000u;
constexpr u32 WINDOW = fzgx::layout::WINDOW, WINDOW_SIZE = fzgx::layout::WINDOW_END - fzgx::layout::WINDOW;
static_assert(fzgx::layout::WINDOW == 0x81800000u && WINDOW_SIZE <= 0x00060000u, "sim_arena.h's window holds the core's");
constexpr int SLOTS = 2;

// A slot's context: its arena, its job's context on the arena's stack and the thread's own, its thread.
struct Slot
{
  sim_arena arena{};
  bool opened = false;
  sim_ctx home{}, job{};
  std::string gave_up;
  std::atomic<bool> stop{false};  // the core's context stop (OffLimits on W): the job leaves at its next hook
  std::string stop_why;
  u64 time = 0;  // the game's clock and interrupts' word at the job's start (app_os.c)
  u32 irq = 1;
  u32 cwd = 0;   // the race's current directory on the disc at the job's start (app_dvd.c)
  bool running = false;
  // the slot's thread (S2)
  std::thread thread;
  std::mutex m;
  std::condition_variable cv;
  bool go = false, quit = false;
  unsigned mxcsr = 0;
  // the run's counts
  u64 jobs = 0, hooks = 0, modes = 0, faults = 0, dropped = 0, us_running = 0;
  // the replay's front edge's context (s_front): its job is the whole race; `left`, it has left its context for good
  // (its last step, a give-up, a fault); by turns on the game's thread (tests), the hooks left in the turn; the
  // console's ARAM as the game's thread had it at the start (the race's own: read only by the front's steps)
  bool front = false, left = true, sync = false, begun = false;
  u32 turn_left = 0;
  const uint8_t* aram = nullptr;
};
Slot s_s[SLOTS];
Slot s_front;
// the slot whose job this thread runs now (nullptr: none)
thread_local Slot* t_s = nullptr;

// rollback_worker.h SetMemory: the slot's arena (opened at its first job), its main memory and locked cache. Its
// presentation part (shared by every arena: the menu's drawing data) and its hardware page are made inaccessible: a
// step that reaches either faults and its job gives up (the recomp's W gives up on any hardware access).
bool Memory(int slot, u32 ram_size, u32 cache_size, u8** ram, u8** cache)
{
  if (slot < 0 || slot >= SLOTS || ram_size > ARENA_RAM_SIZE || cache_size > ARENA_LC_SIZE)
    return false;
  Slot& x = s_s[slot];
  if (!x.opened)
  {
    if (sim_arena_open(&x.arena) != 0)
    {
      std::fprintf(stderr, "piconet-native: rollback worker: slot %d's arena could not be opened: its jobs run on W's own memory, which the program's code cannot reach\n", slot);
      return false;
    }
    if (sim_os_no_access(x.arena.bias + ARENA_PRES, ARENA_PRES_SIZE) != 0 ||
        sim_os_no_access(x.arena.bias + ARENA_HWREGS, ARENA_HWREGS_SIZE) != 0)
      std::fprintf(stderr, "piconet-native: rollback worker: slot %d's presentation part or hardware page stays accessible\n", slot);
    x.opened = true;
  }
  *ram = x.arena.bias + ARENA_RAM;
  *cache = x.arena.bias + ARENA_LC;
  return true;
}

// The job leaves its context for the thread's own; it never returns.
[[noreturn]] void Leave(Slot& x)
{
  x.left = true;
  sim_ctx_switch(&x.job, &x.home);
  __builtin_unreachable();
}

// The job's context: the steps, then back
APP_PROGRAM_ABI void JobEntry(void* arg)
{
  app_step_worker();
  Leave(*static_cast<Slot*>(arg));
}

// The data window: the core's copy of W's (rw::Window) into W's arena and back, around a core call (the same bytes as
// whole copies, only the blocks that differ written: app_core.cpp InWindow)
void WindowIn(Slot& x)
{
  rw::Window().CopyFromChanged(x.arena.bias + WINDOW, WINDOW, WINDOW_SIZE);
}
void WindowOut(Slot& x)
{
  rw::Window().CopyToChanged(WINDOW, x.arena.bias + WINDOW, WINDOW_SIZE);
}

// A job on the calling thread: the memory base and the arena W's, the worker's clock, the job's window (Begin's or
// TakeBase's) into W's arena, the steps on W's stack; then the thread's own back.
void RunJob(Slot& x)
{
  uint8_t* const bias = ppc_mem_bias;
  sim_arena* const arena = app_arena;
  ppc_mem_bias = x.arena.bias;
  app_arena = &x.arena;
  sim_on_worker = 1;
  t_s = &x;
  x.gave_up.clear();
  x.stop = false;
  x.running = true;
  const u64 dropped = gfx_worker_dropped;
  app_os_worker_begin(x.time, x.irq);
  app_dvd_worker_begin(x.cwd);
  WindowIn(x);
  const auto start = std::chrono::steady_clock::now();
  sim_ctx_make(&x.job, x.arena.bias + ARENA_STACK, x.arena.bias + ARENA_STACK + ARENA_STACK_SIZE - 64, &JobEntry, &x);
  sim_ctx_switch(&x.home, &x.job);
  app_audit_end();  // (however the job left: its last step, a give-up, a fault)
  x.us_running += static_cast<u64>(
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
  x.dropped += gfx_worker_dropped - dropped;
  x.running = false;
  t_s = nullptr;
  sim_on_worker = 0;
  app_arena = arena;
  ppc_mem_bias = bias;
  if (!x.gave_up.empty())
    rw::GiveUp(x.gave_up);
}

// ---- a fault on W: the job gives up (its context left), never the program ----
[[noreturn]] APP_PROGRAM_ABI void FaultExit()
{
  Slot& x = *t_s;
  ++x.faults;
  if (x.gave_up.empty())
    x.gave_up = "a fault in W's steps (its arena's presentation part or hardware page, or a stray address)";
  Leave(x);
}

#if defined(_WIN32)
LONG OnFaultAsked(EXCEPTION_POINTERS* e);
// (every exception that reaches it counted, with its time: app_kdiag.h)
LONG CALLBACK OnFault(EXCEPTION_POINTERS* e)
{
  const u64 t0 = app_kd_now();
  const LONG r = OnFaultAsked(e);
  app_kd_add(&app_kd_worker.calls, 1);
  app_kd_add(&app_kd_worker.handled, r == EXCEPTION_CONTINUE_EXECUTION);
  app_kd_add(&app_kd_worker.ticks, app_kd_now() - t0);
  return r;
}
LONG OnFaultAsked(EXCEPTION_POINTERS* e)
{
  if (!sim_on_worker || t_s == nullptr || e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION)
    return EXCEPTION_CONTINUE_SEARCH;
  // (the front edge's undo log guards its arena's pages: a first write to one is the guard's, noted and let go on)
  if (t_s->front && e->ExceptionRecord->NumberParameters >= 2 && e->ExceptionRecord->ExceptionInformation[0] == 1 &&
      rf::OwnFault(reinterpret_cast<const void*>(e->ExceptionRecord->ExceptionInformation[1])))
    return EXCEPTION_CONTINUE_EXECUTION;
  CONTEXT* c = e->ContextRecord;
  c->Rsp = ((c->Rsp - 512) & ~static_cast<DWORD64>(15)) - 8;  // (as after a call; past any red zone)
  c->Rip = reinterpret_cast<DWORD64>(&FaultExit);
  return EXCEPTION_CONTINUE_EXECUTION;
}
void InstallFaults()
{
  static bool done = false;
  if (!std::exchange(done, true))
    AddVectoredExceptionHandler(1, OnFault);
}
#else
struct sigaction s_before{};
void OnFault(int sig, siginfo_t* info, void* context)
{
  app_kd_add(&app_kd_worker.calls, 1);  // (its time: Windows' alone, the chain here hands on)
  if (sim_on_worker && t_s != nullptr && info != nullptr && info->si_code > 0)
  {
    app_kd_add(&app_kd_worker.handled, 1);
    // (the front edge's undo log guards its arena's pages: a first write to one is the guard's, noted and let go on)
    if (t_s->front && info->si_code == SEGV_ACCERR && rf::OwnFault(info->si_addr))
      return;
    auto* uc = static_cast<ucontext_t*>(context);
    uc->uc_mcontext.gregs[REG_RSP] = ((uc->uc_mcontext.gregs[REG_RSP] - 512) & ~static_cast<greg_t>(15)) - 8;
    uc->uc_mcontext.gregs[REG_RIP] = reinterpret_cast<greg_t>(&FaultExit);
    return;
  }
  if ((s_before.sa_flags & SA_SIGINFO) != 0 && s_before.sa_sigaction != nullptr)
    return s_before.sa_sigaction(sig, info, context);
  if (s_before.sa_handler != SIG_DFL && s_before.sa_handler != SIG_IGN && s_before.sa_handler != nullptr)
    return s_before.sa_handler(sig);
  struct sigaction fallback{};
  fallback.sa_handler = SIG_DFL;
  sigemptyset(&fallback.sa_mask);
  sigaction(sig, &fallback, nullptr);
}
// once, in front of the handlers in place (sim_os's reporter, the per-machine record's, the undo log's guard: each
// hands on what is not its own, and the guard puts itself in front again at its starts, handing on to this one)
void InstallFaults()
{
  static bool done = false;
  if (std::exchange(done, true))
    return;
  struct sigaction mine{};
  mine.sa_sigaction = OnFault;
  mine.sa_flags = SA_SIGINFO;
  sigemptyset(&mine.sa_mask);
  sigaction(SIGSEGV, &mine, &s_before);
}
#endif

// ---- S2: a slot's thread ----
void ContextStop(const std::string& why)
{
  if (t_s != nullptr && !t_s->stop.exchange(true))
    t_s->stop_why = why;
}

void ThreadMain(int slot)
{
  app_kdiag_name_thread("Piconet rollback worker");
  Slot& x = s_s[slot];
  rw::ThreadStarts(slot);
  std::unique_lock lock(x.m);
  for (;;)
  {
    x.cv.wait(lock, [&] { return x.go || x.quit; });
    if (x.quit)
      return;
    x.go = false;
    lock.unlock();
    _mm_setcsr(x.mxcsr);  // (rounding and flush-to-zero: the game's thread's)
    if (rw::TakeBase(slot))
      RunJob(x);
    rw::Left(slot);
    lock.lock();
  }
}

// A job's start for a slot's thread (the game's thread, at the hook): the game's clock, the machine table's view, the
// floating-point control; then the thread is woken
void StartThreaded(int slot)
{
  Slot& x = s_s[slot];
  app_os_worker_state(&x.time, &x.irq);
  x.cwd = app_dvd_cwd();
  app_os_mapping_into(x.arena.bias);
  sim_arena_inst_into(x.arena.bias);
  {
    const std::lock_guard lock(x.m);
    x.mxcsr = _mm_getcsr();
    x.go = true;
  }
  if (!x.thread.joinable())
    x.thread = std::thread(&ThreadMain, slot);
  x.cv.notify_all();
}

// the hardware threads this process may use (the recomp adapter's UsableThreads)
unsigned UsableThreads();

// ---- The replay's front edge (fzgx/replay_front.h) ----
// One context, s_front: its arena opened at the first replay and kept, its presentation part and hardware page
// inaccessible as a worker's. The core makes the arena's main memory, locked cache and data window the game's of the
// race's first frame (the window is the arena's own bytes: no copies around the core's calls); FrontStart adds what
// is the program's own of a context (the rest of the locked cache's window, the clock and the interrupts' word, the
// machine table's view, the instance page) and starts the thread.
//
// The thread: ONE, at a priority below the game's (Windows THREAD_PRIORITY_BELOW_NORMAL, Linux nice 5 for the thread),
// so wherever the PC has fewer free cores than threads that want one, the game's thread, the renderer's and the
// sound's run first and the front edge takes what is left: buffering slows, the picture's pace does not. It never
// holds a lock the game's frames wait for (scrub_front.cpp: a frame only tries the small lock; a move's wait for it
// to stand aside is bounded). Only from 4 usable hardware threads (the game's, the renderer's, the sound's, and this
// one); below, and with APP_REPLAY_FRONT=off (tests: the reference), the front edge runs in the game's frames as
// before. APP_REPLAY_FRONT=sync (tests): the same context by turns on the game's thread, for the audit of what a
// step reaches (app_audit.c). APP_REPLAY_FRONT_FAIL_AT=N (tests): a give-up at the N-th hook.
bool FrontMemory(u32 ram_size, u32 cache_size, u32 window_size, u8** ram, u8** cache, u8** window)
{
  Slot& x = s_front;
  if (ram_size > ARENA_RAM_SIZE || cache_size > ARENA_LC_SIZE || window_size != WINDOW_SIZE)
    return false;
  if (!x.opened)
  {
    if (sim_arena_open(&x.arena) != 0)
    {
      std::fprintf(stderr, "piconet-native: replays: the front edge's arena could not be opened: its steps run in the game's frames\n");
      return false;
    }
    if (sim_os_no_access(x.arena.bias + ARENA_PRES, ARENA_PRES_SIZE) != 0 ||
        sim_os_no_access(x.arena.bias + ARENA_HWREGS, ARENA_HWREGS_SIZE) != 0)
      std::fprintf(stderr, "piconet-native: replays: the front edge's presentation part or hardware page stays accessible\n");
    x.opened = true;
    x.front = true;
  }
  *ram = x.arena.bias + ARENA_RAM;
  *cache = x.arena.bias + ARENA_LC;
  *window = x.arena.bias + WINDOW;
  return true;
}

// One go at the front's context on the calling thread: the memory base and the arena the front's, until the context
// leaves for good (its last step, a give-up, a fault) or, by turns, has used its turn.
void RunFront(Slot& x)
{
  uint8_t* const bias = ppc_mem_bias;
  sim_arena* const arena = app_arena;
  ppc_mem_bias = x.arena.bias;
  app_arena = &x.arena;
  sim_on_worker = 1;
  t_s = &x;
  x.running = true;
  const u64 dropped = gfx_worker_dropped;
  if (!std::exchange(x.begun, true))
  {
    app_os_worker_begin(x.time, x.irq);
    app_dvd_worker_begin(x.cwd);
  }
  const auto start = std::chrono::steady_clock::now();
  sim_ctx_switch(&x.home, &x.job);
  app_audit_end();  // (however the context came back: a turn's end, its last step, a give-up, a fault)
  x.us_running += static_cast<u64>(
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
  x.dropped += gfx_worker_dropped - dropped;
  x.running = false;
  t_s = nullptr;
  sim_on_worker = 0;
  app_arena = arena;
  ppc_mem_bias = bias;
  if (x.left)
    app_dvd_worker_end();
  if (x.left && !x.gave_up.empty())
    rf::GiveUp(x.gave_up.c_str());
}

void FrontThread()
{
  app_kdiag_name_thread("Piconet replay front");
  Slot& x = s_front;
#if defined(_WIN32)
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
  setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 5);
#endif
  _mm_setcsr(x.mxcsr);  // (rounding and flush-to-zero: the game's thread's)
  rf::ThreadStarts();
  RunFront(x);
  rf::ThreadEnds();
}

bool FrontStart()
{
  Slot& x = s_front;
  if (!x.opened || menu_game_camera_held() != 0)  // (the menu's camera held in the game's record: as a worker's job)
    return false;
  if (x.thread.joinable())
    x.thread.join();  // (the playback before's, ended)
  InstallFaults();
  // what the core's copy leaves: the locked cache's whole window, the game's clock, the machine table's view, the
  // instance page; the floating-point control and the console's ARAM as the game's thread has them
  std::memcpy(x.arena.bias + ARENA_LC, ppc_mem_bias + ARENA_LC, ARENA_LC_SIZE);
  app_os_worker_state(&x.time, &x.irq);
  x.cwd = app_dvd_cwd();
  app_os_mapping_into(x.arena.bias);
  sim_arena_inst_into(x.arena.bias);
  x.mxcsr = _mm_getcsr();
  x.aram = app_aram;
  x.gave_up.clear();
  x.stop = false;
  x.left = false;
  x.begun = false;
  ++x.jobs;
  sim_ctx_make(&x.job, x.arena.bias + ARENA_STACK, x.arena.bias + ARENA_STACK + ARENA_STACK_SIZE - 64, &JobEntry, &x);
  if (!x.sync)
    x.thread = std::thread(&FrontThread);
  return true;
}

// (tests, by turns on the game's thread: `steps` hooks more, then back)
void FrontTurn(u32 steps)
{
  Slot& x = s_front;
  if (x.left || steps == 0)
    return;
  x.turn_left = steps;
  rf::ThreadStarts();
  RunFront(x);
  rf::ThreadEnds();
}

void FrontJoin()
{
  Slot& x = s_front;
  if (x.thread.joinable())
    x.thread.join();
  x.left = true;  // (by turns: the context is let go where it stands)
  if (x.hooks != 0)
    std::fprintf(stderr, "piconet-native: replays: the front edge's context: %llu hooks, %llu mode points, %llu faults given up, "
                         "%llu pipe bytes dropped, %.2f s running%s\n",
                 static_cast<unsigned long long>(x.hooks), static_cast<unsigned long long>(x.modes),
                 static_cast<unsigned long long>(x.faults), static_cast<unsigned long long>(x.dropped),
                 static_cast<double>(x.us_running) / 1e6, x.sync ? " (by turns on the game's thread, a test)" : " on its own thread");
  x.hooks = x.modes = x.faults = x.dropped = x.us_running = 0;
}

// The core's start: the front's context offered (never below 4 usable hardware threads, nor with APP_REPLAY_FRONT=off)
void OfferFront()
{
  const char* way = std::getenv("APP_REPLAY_FRONT");
  const std::string asked = way != nullptr ? way : "";
  if (asked == "off" || UsableThreads() < 4)
  {
    std::fprintf(stderr, "piconet-native: replays: the front edge runs in the game's frames (%s)\n",
                 asked == "off" ? "APP_REPLAY_FRONT=off, a test" : "fewer than 4 hardware threads");
    return;
  }
  s_front.sync = asked == "sync";
  rf::Context c;
  c.memory = &FrontMemory;
  c.start = &FrontStart;
  c.join = &FrontJoin;
  c.sync = s_front.sync;
  c.turn = &FrontTurn;
  rf::SetContext(c);
}

unsigned UsableThreads()
{
  unsigned threads = std::thread::hardware_concurrency();
#ifdef _WIN32
  DWORD_PTR process = 0, system = 0;
  if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) != 0 && process != 0)
  {
    const unsigned mask = static_cast<unsigned>(std::popcount(static_cast<unsigned long long>(process)));
    threads = threads == 0 ? mask : std::min(threads, mask);
  }
#endif
  return threads;
}

void Join()
{
  for (Slot& x : s_s)
  {
    {
      const std::lock_guard lock(x.m);
      x.quit = true;
    }
    x.cv.notify_all();
    if (x.thread.joinable())
      x.thread.join();
    x.quit = false;
  }
}

void AtExit()
{
  rw::Close();
  Join();
}
}  // namespace

// The core's start (app_core_start): the host's second contexts for the worker
void app_worker_start()
{
  static const bool once = (rw::SetMemory(&Memory), rw::SetForget(&app_partial_forget),
                            rw::SetUsableThreads(&UsableThreads), rw::SetPipePerThread(true),
                            rw::SetContextStop(&ContextStop), OfferFront(), APP_AT_END(&AtExit), true);
  (void)once;
}

// After the game's network hook, inside its window's call (app_core.cpp app_core_net): a job prepared there runs now,
// for each slot (S1's on this thread, slot 0's only), and the game goes on as ever
void app_worker_after_hook()
{
  for (int slot = 0; slot < SLOTS; ++slot)
  {
    Slot& x = s_s[slot];
    rw::Memory memory;
    if (!rw::Begin(slot, &memory))
      continue;
    ++x.jobs;
    InstallFaults();
    // the menu's camera held in the game's record (the demo's, never a session's race): W would run the cameras'
    // tasks on it, where the game's thread puts the game's record back around them (app_step.c presentation_task)
    const bool camera = menu_game_camera_held() != 0;
    if (!x.opened || memory.ram != x.arena.bias + ARENA_RAM || camera)
    {
      rw::GiveUp(camera ? "the menu's camera is held in the game's record" : "W's memory is not its arena's", slot);
      if (memory.threaded)
        rw::Left(slot);
      continue;
    }
    if (memory.threaded)
    {
      StartThreaded(slot);
      continue;
    }
    if (slot != 0)
      continue;  // (S1's jobs are slot 0's)
    app_os_worker_state(&x.time, &x.irq);
    x.cwd = app_dvd_cwd();
    app_os_mapping_into(x.arena.bias);
    sim_arena_inst_into(x.arena.bias);
    RunJob(x);
  }
}

// The game stops (before the core's Shutdown): the open jobs stopped, the threads idle and joined, the run's counts
void app_worker_stop()
{
  rw::Quiesce();
  Join();
  u64 jobs = 0, hooks = 0, modes = 0, faults = 0, dropped = 0, running = 0;
  for (Slot& x : s_s)
  {
    jobs += std::exchange(x.jobs, 0);
    hooks += std::exchange(x.hooks, 0);
    modes += std::exchange(x.modes, 0);
    faults += std::exchange(x.faults, 0);
    dropped += std::exchange(x.dropped, 0);
    running += std::exchange(x.us_running, 0);
  }
  if (jobs != 0)
  {
    rw::Count("native: jobs begun", jobs);
    rw::Count("native: hooks", hooks);
    rw::Count("native: mode points", modes);
    rw::Count("native: faults given up", faults);
    rw::Count("native: pipe bytes dropped", dropped);
    rw::Count("native: us running", running);
  }
  rw::Stop();
}

// ---- on W ----
extern "C" APP_PROGRAM_ABI void app_worker_give_up(const char* why);
// The network hook (app_step.c app_step_worker): the core's, over the window. 0: the job's steps are run.
extern "C" APP_PROGRAM_ABI int app_worker_hook(void)
{
  app_audit_end();
  Slot& x = *t_s;
  if (x.front)
  {
    // the replay's front edge: the core's hook on the arena's own window; by turns, back to the game's thread's own
    // context when the turn's hooks are used (and on from here at the next turn)
    ++x.hooks;
    // (tests: APP_REPLAY_FRONT_FAIL_AT=N, the context gives up at its N-th hook, as at a fault: the replay plays on)
    static const u64 fail_at = std::getenv("APP_REPLAY_FRONT_FAIL_AT") ? std::strtoull(std::getenv("APP_REPLAY_FRONT_FAIL_AT"), nullptr, 0) : 0;
    if (fail_at != 0 && x.hooks == fail_at)
      app_worker_give_up("a test's give-up (APP_REPLAY_FRONT_FAIL_AT)");
    if (!rf::Hook())
      return 0;
    if (x.sync && --x.turn_left == 0)
      sim_ctx_switch(&x.job, &x.home);
    app_audit_begin();
    return 1;
  }
  if (x.stop)
  {
    x.gave_up = x.stop_why;
    Leave(x);
  }
  WindowOut(x);
  const bool go = rw::Hook();
  WindowIn(x);
  ++x.hooks;
  if (x.stop)
  {
    x.gave_up = x.stop_why;
    Leave(x);
  }
  if (go)
    app_audit_begin();
  return go ? 1 : 0;
}

// A host entry W must not reach, or a step that went another way: the job ends here
extern "C" APP_PROGRAM_ABI void app_worker_give_up(const char* why)
{
  app_audit_end();
  Slot& x = *t_s;
  if (x.gave_up.empty())
    x.gave_up = why;
  Leave(x);
}

// The mode point (app_core.cpp HostMode on W): the core's, over W's window
void app_worker_mode()
{
  app_audit_end();
  Slot& x = *t_s;
  if (x.front)
  {
    rf::ModePoint();
    ++x.modes;
    app_audit_begin();
    return;
  }
  WindowOut(x);
  rw::ModePoint();
  WindowIn(x);
  ++x.modes;
  if (x.stop)
  {
    x.gave_up = x.stop_why;
    Leave(x);
  }
  app_audit_begin();
}

// ---- on the replay's front edge's context (app_step.c, app_sound.c) ----
// 1: the calling thread runs the front edge's steps (not a rollback worker's job)
extern "C" APP_PROGRAM_ABI int app_worker_front(void)
{
  return t_s != nullptr && t_s->front ? 1 : 0;
}

// The race's end cut the front's steps (app_step.c app_step_worker): the step that made the race look over is taken
// and the context ends; never returns
extern "C" APP_PROGRAM_ABI void app_worker_front_over(void)
{
  app_audit_end();
  Slot& x = *t_s;
  rf::RaceOver();
  Leave(x);
}

// The console's ARAM for the front's steps: the race's, as the game's thread had it at the front's start
extern "C" APP_PROGRAM_ABI const uint8_t* app_worker_front_aram(void)
{
  return t_s != nullptr ? t_s->aram : nullptr;
}
