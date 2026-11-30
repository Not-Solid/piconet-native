#include "stagelog.hpp"
#include "../thread.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace aurora::gfx::stagelog {
namespace {
using Clock = std::chrono::steady_clock;
std::uint64_t us_of(Clock::time_point t) {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count());
}
std::mutex s_lock;
std::vector<char> s_lines;
std::vector<unsigned long> s_newIds;
FILE* s_file = nullptr;

#ifdef _WIN32
using QueryThread = LONG(WINAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
struct SysThread {  // SYSTEM_THREAD_INFORMATION
  LARGE_INTEGER kernel, user, create;
  ULONG waitTime;
  PVOID start;
  HANDLE pid, tid;
  LONG priority, basePriority;
  ULONG switches, state, waitReason;
};
struct Watched {
  HANDLE handle = nullptr;
  int index = 0;
  ULONG64 cycles = 0;
  bool active = false;
  HANDLE pcHandle = nullptr;  // AURORA_STAGELOG_PC: the thread whose code addresses are sampled
};

// AURORA_STAGELOG_PC=<thread name, _ for a space> (with AURORA_STAGELOG; a measuring tool, off by default): at each sample the named thread is
// stopped for a moment and where it is (its instruction and up to five callers, unwound from the modules' own tables) written as a
// P row: P,<us>,<module>+<offset>;<module>+<offset>;... Which code a stretch's time is in (Dawn, the driver, Aurora), without a profiler.
const char* pc_thread() noexcept {
  static const char* v = std::getenv("AURORA_STAGELOG_PC");
  return v != nullptr && v[0] != '\0' ? v : nullptr;
}
void where(char* out, std::size_t room, DWORD64 at) {
  HMODULE m = nullptr;
  char module[MAX_PATH] = "?";
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<const char*>(at), &m))
    GetModuleFileNameA(m, module, sizeof module);
  const char* base = std::strrchr(module, '\\');
  std::snprintf(out, room, "%s+%llx", base != nullptr ? base + 1 : module, static_cast<unsigned long long>(at - reinterpret_cast<DWORD64>(m)));
}
void sample_pc(HANDLE thread, std::string& out) {
  if (SuspendThread(thread) == static_cast<DWORD>(-1))
    return;
  CONTEXT c{};
  c.ContextFlags = CONTEXT_FULL;
  const bool got = GetThreadContext(thread, &c) != 0;
  // the callers: unwound while the thread stands (its stack is not ours to read once it runs again)
  // (AURORA_STAGELOG_PC_DEPTH=<n>: up to n frames, 6 by default, 24 at most: deep enough to reach Aurora's own frame from the driver)
  static const int depth = [] {
    const char* v = std::getenv("AURORA_STAGELOG_PC_DEPTH");
    return v != nullptr ? std::clamp(std::atoi(v), 1, 24) : 6;
  }();
  DWORD64 frames[24] = {};
  int n = 0;
  if (got) {
    frames[n++] = c.Rip;
    for (; n < depth; ++n) {
      DWORD64 imageBase = 0;
      PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &imageBase, nullptr);
      if (fn == nullptr) {  // a leaf: the return address is at the stack's top
        if (c.Rsp == 0)
          break;
        c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp);
        c.Rsp += 8;
      } else {
        void* handlerData = nullptr;
        DWORD64 establisher = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, c.Rip, fn, &c, &handlerData, &establisher, nullptr);
      }
      if (c.Rip == 0)
        break;
      frames[n] = c.Rip;
    }
  }
  ResumeThread(thread);
  if (!got)
    return;
  char b[96];
  std::snprintf(b, sizeof b, "P,%llu", static_cast<unsigned long long>(us_of(Clock::now())));
  out += b;
  for (int k = 0; k < n; ++k) {
    where(b, sizeof b, frames[k]);
    out += k == 0 ? ',' : ';';
    out += b;
  }
  out += '\n';
}

void flush_lines() {
  std::vector<char> take;
  {
    std::lock_guard g{s_lock};
    take.swap(s_lines);
  }
  if (!take.empty()) {
    std::fwrite(take.data(), 1, take.size(), s_file);
    std::fflush(s_file);
  }
}

void lister() {
  SetThreadDescription(GetCurrentThread(), L"Stage sampler list");
  const DWORD process = GetCurrentProcessId();
  for (;;) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap != INVALID_HANDLE_VALUE) {
      THREADENTRY32 te{};
      te.dwSize = sizeof te;
      std::vector<DWORD> ids;
      for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == process)
          ids.push_back(te.th32ThreadID);
      CloseHandle(snap);
      std::lock_guard g{s_lock};
      s_newIds = std::move(ids);
    }
    Sleep(2000);
  }
}

void sampler() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  SetThreadDescription(GetCurrentThread(), L"Stage sampler");
  const auto query = reinterpret_cast<QueryThread>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread"));
  HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  std::unordered_map<DWORD, Watched> threads;
  int nextIndex = 0, tick = 0;
  ULONGLONG lastIdle = 0, lastAll = 0, lastOwn = 0;
  const DWORD me = GetCurrentThreadId();
  std::string out;
  for (;;) {
    if (tick % 250 == 0) {  // every half second: new threads (the list comes from its own thread: a snapshot of the whole PC takes 150 ms)
      std::vector<DWORD> ids;
      {
        std::lock_guard g{s_lock};
        ids.swap(s_newIds);
      }
      for (const DWORD tid : ids) {
        if (tid == me || threads.contains(tid))
          continue;
        Watched w;
        w.handle = OpenThread(THREAD_QUERY_INFORMATION, FALSE, tid);
        if (w.handle == nullptr)
          continue;
        w.index = nextIndex++;
        PWSTR desc = nullptr;
        char name[128] = "";
        if (SUCCEEDED(GetThreadDescription(w.handle, &desc)) && desc != nullptr) {
          WideCharToMultiByte(CP_UTF8, 0, desc, -1, name, sizeof name, nullptr, nullptr);
          LocalFree(desc);
        }
        void* start = nullptr;
        query(w.handle, 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof start, nullptr);
        char module[MAX_PATH] = "";
        HMODULE m = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<const char*>(start), &m))
          GetModuleFileNameA(m, module, sizeof module);
        const char* base = std::strrchr(module, '\\');
        std::fprintf(s_file, "N,%d,%lu,%s,%s+%llx\n", w.index, tid, name, base != nullptr ? base + 1 : module,
                     static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(start) - reinterpret_cast<std::uintptr_t>(m)));
        std::string plain = name;  // (an underscore in the switch stands for a space of the name)
        std::replace(plain.begin(), plain.end(), ' ', '_');
        if (pc_thread() != nullptr && (plain == pc_thread() || std::strcmp(name, pc_thread()) == 0))
          w.pcHandle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
        threads.emplace(tid, w);
      }
      // a thread counts when it has run at all since the last look
      for (auto& [id, w] : threads) {
        ULONG64 c = 0;
        QueryThreadCycleTime(w.handle, &c);
        w.active = c != w.cycles;
        w.cycles = c;
      }
    }
    if (tick % 50 == 0) {  // the whole PC, every 100 ms
      FILETIME idle, kernel, user;
      GetSystemTimes(&idle, &kernel, &user);
      const auto v = [](FILETIME f) { return (ULONGLONG(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
      const ULONGLONG i = v(idle), all = v(kernel) + v(user);
      FILETIME pc, pe, pk, pu;
      GetProcessTimes(GetCurrentProcess(), &pc, &pe, &pk, &pu);
      const ULONGLONG own = v(pk) + v(pu);
      if (lastAll != 0 && all != lastAll) {
        char b[64];
        // busy % of the whole PC, and this process's % of the whole PC
        std::snprintf(b, sizeof b, "L,%llu,%.0f,%.1f\n", static_cast<unsigned long long>(us_of(Clock::now())), 100.0 - 100.0 * double(i - lastIdle) / double(all - lastAll), 100.0 * double(own - lastOwn) / double(all - lastAll));
        out += b;
      }
      lastIdle = i, lastAll = all, lastOwn = own;
    }
    char head[32];
    std::snprintf(head, sizeof head, "Z,%llu", static_cast<unsigned long long>(us_of(Clock::now())));
    out += head;
    for (auto& [id, w] : threads) {
      if (!w.active)
        continue;
      SysThread t{};
      if (query(w.handle, 40 /* ThreadSystemThreadInformation */, &t, sizeof t, nullptr) != 0)
        continue;
      char b[32];
      std::snprintf(b, sizeof b, ",%d:%lu.%lu", w.index, t.state, t.waitReason);
      out += b;
    }
    out += '\n';
    for (auto& [id, w] : threads)
      if (w.pcHandle != nullptr)
        sample_pc(w.pcHandle, out);
    if (++tick % 100 == 0) {
      std::fwrite(out.data(), 1, out.size(), s_file);
      out.clear();
      flush_lines();
    }
    LARGE_INTEGER due;
    due.QuadPart = -20000;  // 2 ms
    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
    WaitForSingleObject(timer, 50);
  }
}
#endif

bool start() {
  const char* path = std::getenv("AURORA_STAGELOG");
  if (path == nullptr || path[0] == '\0')
    return false;
  s_file = std::fopen(path, "wb");
  if (s_file == nullptr)
    return false;
#ifdef _WIN32
  std::thread(lister).detach();
  std::thread(sampler).detach();
#else
  // Elsewhere only the stretches (no thread sampler): written out every 50 ms, as the Windows lister does
  std::thread([] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      std::vector<char> take;
      {
        std::lock_guard g{s_lock};
        take.swap(s_lines);
      }
      if (!take.empty()) {
        std::fwrite(take.data(), 1, take.size(), s_file);
        std::fflush(s_file);
      }
    }
  }).detach();
#endif
  return true;
}
} // namespace

bool on() noexcept {
  static const bool v = start();
  return v;
}

// AURORA_REDRAW_COST (stagelog.hpp)
namespace cost {
namespace {
constexpr int kKinds = 9;  // (0 whole pictures, 1.. one per AURORA_REDRAW_LEAVE mask)
struct Row {
  const char* what = nullptr;
  std::uint64_t cyc[kKinds]{}, n[kKinds]{};
};
constexpr std::size_t kRows = 96;
Row s_rows[kRows];
std::size_t s_rowCount = 0;
std::uint64_t s_every = 0, s_pictures[kKinds]{}, s_all = 0, s_from = 0;
std::uint32_t s_masks[kKinds]{}, s_leaveNow = 0;
int s_kinds = 1, s_kind = 0;
const char* s_taskText = nullptr;
thread_local bool t_in = false;
Row* row_of(const char* what) noexcept {
  for (std::size_t i = 0; i < s_rowCount; ++i)
    if (s_rows[i].what == what)
      return &s_rows[i];
  for (std::size_t i = 0; i < s_rowCount; ++i)
    if (std::strcmp(s_rows[i].what, what) == 0)
      return &s_rows[i];
  if (s_rowCount == kRows)
    return nullptr;
  s_rows[s_rowCount].what = what;
  return &s_rows[s_rowCount++];
}
void say() noexcept {
  const double perNs = thread::cpu_cycles_per_ns();
  if (perNs <= 0)
    return;
  const auto us = [&](std::uint64_t c, std::uint64_t pictures) {
    return pictures != 0 ? static_cast<double>(c) / perNs / 1e3 / static_cast<double>(pictures) : 0.0;
  };
  const auto per = [](std::uint64_t n, std::uint64_t pictures) { return pictures != 0 ? static_cast<double>(n) / static_cast<double>(pictures) : 0.0; };
  std::string out;
  char b[256];
  std::snprintf(b, sizeof b, "[redraw-cost] pictures between %llu-%llu: us of the render worker's own CPU a picture, %llu whole pictures",
                (unsigned long long)s_from + 1, (unsigned long long)s_all, (unsigned long long)s_pictures[0]);
  out += b;
  for (int k = 1; k < s_kinds; ++k) {
    std::snprintf(b, sizeof b, " | whole - without 0x%x (%llu)", s_masks[k], (unsigned long long)s_pictures[k]);
    out += b;
  }
  out += " | how many a whole picture\n";
  for (std::size_t i = 0; i < s_rowCount; ++i) {
    const Row& r = s_rows[i];
    std::snprintf(b, sizeof b, "[redraw-cost]   %-34s %8.1f", r.what, us(r.cyc[0], s_pictures[0]));
    out += b;
    for (int k = 1; k < s_kinds; ++k) {
      std::snprintf(b, sizeof b, " | %+8.1f", us(r.cyc[0], s_pictures[0]) - us(r.cyc[k], s_pictures[k]));
      out += b;
    }
    std::snprintf(b, sizeof b, " | n %8.2f\n", per(r.n[0], s_pictures[0]));
    out += b;
  }
  std::fwrite(out.data(), 1, out.size(), stderr);
  for (std::size_t i = 0; i < s_rowCount; ++i)
    for (int k = 0; k < kKinds; ++k)
      s_rows[i].cyc[k] = s_rows[i].n[k] = 0;
  for (int k = 0; k < kKinds; ++k)
    s_pictures[k] = 0;
  s_from = s_all;
}
}  // namespace
namespace {
bool start_once() noexcept {
  const char* v = std::getenv("AURORA_REDRAW_COST");
  if (v == nullptr || v[0] == '\0')
    return false;
  s_every = std::strtoull(v, nullptr, 10);
  if (s_every == 0)
    return false;
  // AURORA_REDRAW_LEAVE=M1,M2,...: pictures between in turn whole, without M1, without M2, ... (up to 8 masks)
  if (const char* m = std::getenv("AURORA_REDRAW_LEAVE"); m != nullptr && m[0] != '\0') {
    char* end = nullptr;
    for (const char* at = m; *at != '\0' && s_kinds < kKinds;) {
      const auto mask = static_cast<std::uint32_t>(std::strtoul(at, &end, 0));
      if (end == at)
        break;
      if (mask != 0)
        s_masks[s_kinds++] = mask;
      at = *end == ',' ? end + 1 : end;
    }
  }
  if (const char* t = std::getenv("AURORA_REDRAW_LEAVE_TASK"); t != nullptr && t[0] != '\0')
    s_taskText = t;
  std::fprintf(stderr, "[redraw-cost] on: a table every %llu pictures between%s\n", (unsigned long long)s_every,
               s_kinds > 1 ? "; pictures in turn whole and without each mask's commands (WRONG pictures: a measure only)" : "");
  return true;
}
}  // namespace
// (any thread may ask first: the switches are read once, under the function static's own lock)
bool start() noexcept {
  static const bool on = start_once();
  return on;
}
std::uint64_t cycles() noexcept { return thread::thread_cpu_cycles(); }
bool in_picture() noexcept { return t_in; }
void add(const char* what, std::uint64_t cycles, std::uint64_t count) noexcept {
  if (!t_in)
    return;
  if (Row* r = row_of(what)) {
    r->cyc[s_kind] += cycles;
    r->n[s_kind] += count;
  }
}
void picture_begin() noexcept {
  if (!on())
    return;
  t_in = true;
  s_kind = static_cast<int>(s_all % static_cast<std::uint64_t>(s_kinds));
  s_leaveNow = s_masks[s_kind];
}
void picture_end() noexcept {
  if (!t_in)
    return;
  t_in = false;
  ++s_pictures[s_kind];
  s_leaveNow = 0;
  if (++s_all % s_every == 0)
    say();
}
std::uint32_t leave() noexcept { return t_in ? s_leaveNow : 0; }
bool leave_task(const char* label) noexcept {
  if (!t_in || (s_leaveNow & 16u) == 0)
    return false;
  return s_taskText == nullptr || (label != nullptr && std::strstr(label, s_taskText) != nullptr);
}
}  // namespace cost

void note(const char* what, Clock::time_point start, std::uint64_t copy) noexcept {
  const auto end = Clock::now();
  const auto us = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
  if (us < 100 && std::strncmp(what, "rd_", 3) != 0)  // (a picture between's stretches all kept: they are summed)
    return;
  char b[96];
  const int n = std::snprintf(b, sizeof b, "S,%llu,%lld,%s,%llu\n", static_cast<unsigned long long>(us_of(start)), static_cast<long long>(us), what, static_cast<unsigned long long>(copy));
  std::lock_guard g{s_lock};
  s_lines.insert(s_lines.end(), b, b + n);
}

void row(const char* what, std::uint64_t start_us, std::uint64_t dur_us, std::uint64_t copy) noexcept {
  if (!on())
    return;
  char b[96];
  const int n = std::snprintf(b, sizeof b, "S,%llu,%llu,%s,%llu\n", static_cast<unsigned long long>(start_us), static_cast<unsigned long long>(dur_us), what, static_cast<unsigned long long>(copy));
  std::lock_guard g{s_lock};
  s_lines.insert(s_lines.end(), b, b + n);
}

void sum_row(const char* what, Sum& sum) noexcept {
  if (!stream_on())
    return;
  sum_row_any(what, sum);
}

void sum_row_any(const char* what, Sum& sum) noexcept {
  if (!on())
    return;
  const auto us = sum.ns / 1000;
  char b[96];
  const int n = std::snprintf(b, sizeof b, "S,%llu,%llu,%s,%u\n", static_cast<unsigned long long>(us_of(Clock::now()) - us), static_cast<unsigned long long>(us), what, sum.n);
  sum = {};
  std::lock_guard g{s_lock};
  s_lines.insert(s_lines.end(), b, b + n);
}
} // namespace aurora::gfx::stagelog
