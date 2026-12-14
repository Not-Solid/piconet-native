#include "thread.hpp"

#include "gx/rt_parked.hpp"  // (ray tracing parked: was rt_rays.hpp)

#include <SDL3/SDL_thread.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <intrin.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sched.h>
#include <dirent.h>
#include <unistd.h>
#endif

namespace aurora::thread {
namespace {
// THE SHARED CACHE (render1-vk49, ours; Affinity::SharedCache: Aurora's thread and the render worker): the CPUs that share the
// largest cache with the CPU the FIRST asking thread runs on (Zen's CCX / CCD: the frame's hand-over between the two stays in one
// L3), within the process's allowed CPUs; worked out once, every later asker joins the same set. Nothing where it is not found.
#if defined(_WIN32)
using CpuSet = GROUP_AFFINITY;
bool find_shared(CpuSet& set) noexcept {
  PROCESSOR_NUMBER at{};
  GetCurrentProcessorNumberEx(&at);
  DWORD bytes = 0;
  GetLogicalProcessorInformationEx(RelationCache, nullptr, &bytes);
  if (bytes == 0)
    return false;
  std::vector<unsigned char> info(bytes);
  if (!GetLogicalProcessorInformationEx(RelationCache, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(info.data()), &bytes))
    return false;
  GROUP_AFFINITY allowed{};
  const bool known = GetThreadGroupAffinity(GetCurrentThread(), &allowed) != 0;
  int level = 0;
  for (DWORD at_byte = 0; at_byte < bytes;) {
    const auto* e = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(info.data() + at_byte);
    if (e->Size == 0)
      break;
    at_byte += e->Size;
    const CACHE_RELATIONSHIP& c = e->Cache;
    if ((c.Type != CacheUnified && c.Type != CacheData) || c.Level <= level || c.GroupMask.Group != at.Group ||
        (c.GroupMask.Mask & (KAFFINITY{1} << at.Number)) == 0)
      continue;
    KAFFINITY mask = c.GroupMask.Mask;
    if (known && allowed.Group == at.Group)
      mask &= allowed.Mask;
    if (mask == 0)
      continue;
    set = GROUP_AFFINITY{};
    set.Group = at.Group, set.Mask = mask, level = c.Level;
  }
  return level != 0;
}
bool join_set(const CpuSet& set) noexcept { return SetThreadGroupAffinity(GetCurrentThread(), &set, nullptr) != 0; }
#elif defined(__linux__)
using CpuSet = cpu_set_t;
bool find_shared(CpuSet& set) noexcept {
  const int cpu = sched_getcpu();
  cpu_set_t allowed;
  CPU_ZERO(&allowed);
#ifdef __ANDROID__
  if (cpu < 0 || sched_getaffinity(0, sizeof allowed, &allowed) != 0)  // (bionic has no pthread_getaffinity_np; 0: this thread)
#else
  if (cpu < 0 || pthread_getaffinity_np(pthread_self(), sizeof allowed, &allowed) != 0)
#endif
    return false;
  int best = 0;
  for (int i = 0; i < 16; ++i) {
    const std::string dir = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/cache/index" + std::to_string(i) + "/";
    std::ifstream fl{dir + "level"}, ft{dir + "type"}, fs{dir + "shared_cpu_list"};
    int level = 0;
    std::string type, list;
    if (!(fl >> level) || !(ft >> type) || !(fs >> list) || level <= best || (type != "Unified" && type != "Data"))
      continue;
    // (the list: "0-5,12-17": ranges and single CPUs)
    cpu_set_t s;
    CPU_ZERO(&s);
    for (const char* p = list.c_str(); *p != 0;) {
      char* q = nullptr;
      const long a = std::strtol(p, &q, 10);
      if (q == p)
        break;
      long b = a;
      if (*q == '-') {
        p = q + 1, b = std::strtol(p, &q, 10);
        if (q == p)
          break;
      }
      for (long c = std::max(a, 0L); c <= b && c < CPU_SETSIZE; ++c)
        if (CPU_ISSET(c, &allowed))
          CPU_SET(c, &s);
      if (*q != ',')
        break;
      p = q + 1;
    }
    if (CPU_ISSET(cpu, &s))
      set = s, best = level;
  }
  return best != 0;
}
#ifdef __ANDROID__
bool join_set(const CpuSet& set) noexcept { return sched_setaffinity(0, sizeof set, &set) == 0; }
#else
bool join_set(const CpuSet& set) noexcept { return pthread_setaffinity_np(pthread_self(), sizeof set, &set) == 0; }
#endif
#else
struct CpuSet {};
bool find_shared(CpuSet&) noexcept { return false; }
bool join_set(const CpuSet&) noexcept { return false; }
#endif

void join_shared_cache() noexcept {
  static std::once_flag once;
  static CpuSet set{};
  static bool found = false;
  std::call_once(once, [] { found = find_shared(set); });
  if (found)
    join_set(set);
}

void set_thread_name(const std::string& name) noexcept {
#if defined(_WIN32)
  std::wstring wide(name.size(), L'\0');
  const int n = MultiByteToWideChar(CP_UTF8, 0, name.data(), static_cast<int>(name.size()), wide.data(), static_cast<int>(wide.size()));
  if (n > 0) {
    wide.resize(static_cast<size_t>(n));
    SetThreadDescription(GetCurrentThread(), wide.c_str());
  }
#elif defined(__linux__)
  pthread_setname_np(pthread_self(), name.substr(0, 15).c_str());  // (Linux keeps 15 bytes and the end)
#else
  (void)name;
#endif
}
} // namespace

void set_current(const Options& options) noexcept {
  if (!options.name.empty())
    set_thread_name(options.name);
  SDL_SetCurrentThreadPriority(options.priority == Priority::Low ? SDL_THREAD_PRIORITY_LOW : SDL_THREAD_PRIORITY_NORMAL);
  if (options.affinity == Affinity::SharedCache)
    join_shared_cache();
}

void set_background(bool background) noexcept {
#if defined(_WIN32)
  SetThreadPriority(GetCurrentThread(), background ? THREAD_PRIORITY_LOWEST : THREAD_PRIORITY_NORMAL);
#else
  (void)background;
#endif
}

void* own_handle() noexcept {
#if defined(_WIN32)
  return OpenThread(THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
#else
  return nullptr;
#endif
}
void set_below_normal(void* handle, bool below) noexcept {
#if defined(_WIN32)
  if (handle != nullptr)
    SetThreadPriority(static_cast<HANDLE>(handle), below ? THREAD_PRIORITY_BELOW_NORMAL : THREAD_PRIORITY_NORMAL);
#else
  (void)handle, (void)below;
#endif
}

const char* join_mmcss_games(int priority) noexcept {
#if defined(_WIN32)
  HMODULE avrt = LoadLibraryW(L"avrt.dll");
  if (avrt == nullptr)
    return "not there";
  using SetTask = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
  using SetPriority = BOOL(WINAPI*)(HANDLE, int);
  const auto setTask = reinterpret_cast<SetTask>(reinterpret_cast<void*>(GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW")));
  const auto setPriority = reinterpret_cast<SetPriority>(reinterpret_cast<void*>(GetProcAddress(avrt, "AvSetMmThreadPriority")));
  DWORD index = 0;
  HANDLE handle = setTask != nullptr ? setTask(L"Games", &index) : nullptr;
  if (handle == nullptr)
    return "refused";
  if (priority == 0 || setPriority == nullptr || !setPriority(handle, priority))
    return "Games";
  static const char* const said[] = {"Games, very low", "Games, low", "Games", "Games, high", "Games, critical"};
  return said[std::clamp(priority, -2, 2) + 2];
#else
  (void)priority;
  return "no MMCSS here";
#endif
}

namespace {
#if defined(_WIN32)
struct TscAnchor {
  unsigned long long tsc = __rdtsc();
  std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now();
};
const TscAnchor& tsc_anchor() noexcept {
  static const TscAnchor a;
  return a;
}
#endif
} // namespace

uint64_t thread_cpu_cycles() noexcept {
#if defined(_WIN32)
  (void)tsc_anchor();
  ULONG64 c = 0;
  QueryThreadCycleTime(GetCurrentThread(), &c);
  return c;
#elif defined(__linux__)
  timespec t{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return static_cast<uint64_t>(t.tv_sec) * 1000000000ull + static_cast<uint64_t>(t.tv_nsec);
#else
  return 0;
#endif
}

double cpu_cycles_per_ns() noexcept {
#if defined(_WIN32)
  const auto& a = tsc_anchor();
  const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a.at).count();
  return ns > 1e6 ? static_cast<double>(__rdtsc() - a.tsc) / ns : 0.0;
#else
  return 1.0;
#endif
}

void raise_picture_threads_from_env() noexcept {
#if defined(_WIN32)
  // one of the ray set's switches (gx/rt_rays.hpp): with a host that says when, raised once, the first time the rays are shown
  // (here at the start, or at their turning on: aurora_present.cpp); never lowered again
  const char* v = std::getenv("AURORA_THREADS_UP");
  if (!gx::rt::with_rays(v != nullptr && v[0] == '1'))
    return;
#endif
  raise_picture_threads();
}

void raise_picture_threads() noexcept {
#if defined(_WIN32)
  static std::atomic<bool> raised{false};
  if (raised.exchange(true))
    return;
  std::thread([] {
    static const wchar_t* const names[] = {L"CPU thread", L"Video thread", L"Aurora FIFO processor", L"Aurora render worker", L"Aurora RT", L"Main thread"};
    const DWORD process = GetCurrentProcessId();
    std::vector<DWORD> done;
    // threads start over the first seconds (the ray workers with the first ray frame): looked for again a while
    for (int round = 0; round < 40; ++round) {
      HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
      if (snap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 te{};
        te.dwSize = sizeof te;
        for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te)) {
          if (te.th32OwnerProcessID != process || std::find(done.begin(), done.end(), te.th32ThreadID) != done.end())
            continue;
          HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
          if (h == nullptr)
            continue;
          PWSTR desc = nullptr;
          if (SUCCEEDED(GetThreadDescription(h, &desc)) && desc != nullptr) {
            for (const wchar_t* n : names)
              if (std::wcscmp(desc, n) == 0) {
                SetThreadPriority(h, THREAD_PRIORITY_ABOVE_NORMAL);
                done.push_back(te.th32ThreadID);
                std::fprintf(stderr, "[threads] %ls %lu above normal\n", desc, te.th32ThreadID);
                break;
              }
            LocalFree(desc);
          }
          CloseHandle(h);
        }
        CloseHandle(snap);
      }
      Sleep(round < 10 ? 1000 : 3000);
    }
  }).detach();
#endif
}

} // namespace aurora::thread

namespace aurora::thread {
void times_line(const char* when) noexcept {
#if defined(__linux__)
  static const bool on = [] {
    const char* v = std::getenv("AURORA_THREAD_TIMES");
    return v != nullptr && v[0] == '1';
  }();
  if (!on)
    return;
  static std::mutex lock;
  static std::vector<std::pair<std::string, double>> before;  // (by thread id: "tid name", seconds)
  const std::lock_guard g{lock};
  const double tick = 1.0 / static_cast<double>(sysconf(_SC_CLK_TCK));
  std::vector<std::pair<std::string, double>> now;
  if (DIR* d = opendir("/proc/self/task")) {
    while (const dirent* e = readdir(d)) {
      if (e->d_name[0] == '.')
        continue;
      std::ifstream st{std::string("/proc/self/task/") + e->d_name + "/stat"};
      std::string line;
      if (!std::getline(st, line))
        continue;
      // (pid (comm) state ...: the name between the first '(' and the last ')'; utime and stime the 14th and 15th fields)
      const size_t a = line.find('('), b = line.rfind(')');
      if (a == std::string::npos || b == std::string::npos || b < a)
        continue;
      unsigned long long ut = 0, stt = 0;
      if (std::sscanf(line.c_str() + b + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &stt) != 2)
        continue;
      // (the CPU it last ran on: field 39, the 37th after the name)
      int cpu = -1;
      {
        const char* q = line.c_str() + b + 2;
        for (int f = 0; f < 36 && q != nullptr; ++f)
          q = std::strchr(q, ' '), q = q != nullptr ? q + 1 : nullptr;
        if (q != nullptr)
          cpu = std::atoi(q);
      }
      now.emplace_back(std::string(e->d_name) + " " + line.substr(a + 1, b - a - 1) + "@" + std::to_string(cpu),
                       static_cast<double>(ut + stt) * tick);
    }
    closedir(d);
  }
  // by name: the CPU since the line before (a thread gone since is left out; a new one counts from 0)
  std::vector<std::pair<std::string, double>> byName;
  double all = 0;
  for (const auto& [id, sec] : now) {
    double was = 0;
    const std::string key = id.substr(0, id.rfind('@'));
    for (const auto& [bid, bsec] : before)
      if (bid.substr(0, bid.rfind('@')) == key)
        was = bsec;
    // (a thread that used a second or more since the line before is named with its id and its last CPU: where the busy ones ran)
    const std::string name = sec - was >= 1.0 ? id : key.substr(key.find(' ') + 1);
    auto it = std::find_if(byName.begin(), byName.end(), [&](const auto& x) { return x.first == name; });
    if (it == byName.end())
      byName.emplace_back(name, 0.0), it = byName.end() - 1;
    it->second += sec - was, all += sec - was;
  }
  std::sort(byName.begin(), byName.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
  std::string out;
  for (size_t i = 0; i < byName.size() && i < 14; ++i)
    out += (i != 0 ? ", " : "") + byName[i].first + " " + std::to_string(byName[i].second).substr(0, 6);
  std::fprintf(stderr, "[threads] CPU s by thread name %s (since the line before): all %.2f; %s\n", when, all, out.c_str());
  before = std::move(now);
#else
  (void)when;
#endif
}
} // namespace aurora::thread
