// app_kdiag.cpp: where the process's time goes, in one player's log (app_kdiag.h says what each line holds; handbook
// app.md "Where kernel time goes"). A host unit (Windows' convention throughout: its functions are called from the
// program's C units like app_dialog.cpp's). Log lines only: nothing of the race or the menu reads any of it.
//
// Why (diag-1, 2026-12-02): a player's 4070 PC ran the menu at 20 fps, then 10, with the process's kernel time about
// one core for the whole run (175 s of 219 s), and nothing in the log said which thread spent it or on what. These
// lines say it: which thread, how long one protection fault takes on that PC, what else is loaded into the process.
// Cost: a thread at the lowest priority that sleeps 10 s between two reads of the held threads' times (their own handles,
// no thread list; a walk of this process's threads only at 10 s, 30 s and when the others' kernel time is high; the
// line says its own cost); at
// the start ~1,000 faults on a scratch page (a few ms here); each frame two system calls for the long frame line.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "app_kdiag.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <dirent.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <unistd.h>
#endif

#include "page_guard.h"  // (port/core: the undo log's guard's counts)
#include "sim_os.h"      // (sim_os_kd_counts: the sim's reporter and its protection calls)

extern "C" {
extern app_kd_handler app_kd_worker;  // app_worker.cpp
extern app_kd_handler app_kd_lanes;   // app_partial.cpp
}

namespace
{
using u64 = std::uint64_t;
namespace guard = fzgx::net::guard;

constexpr int PERIOD_S = 10;
constexpr int MODULES_AGAIN_S = 30;
constexpr int FAULTS_AT_START = 1000;

// the lines and the tables below are the 10 s thread's and the end's, under the lock; the lock and its wake made once
// and never destroyed (the 10 s thread may still let go of it as the process ends)
struct Sync
{
  std::mutex lock;
  std::condition_variable wake;
};
Sync* s_sync = nullptr;
bool s_started = false, s_ended = false;

void Say(const std::string& line)
{
  std::fprintf(stderr, "kdiag: %s\n", line.c_str());
  std::fflush(stderr);
}

std::string Fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string Fmt(const char* f, ...)
{
  char b[1024];
  va_list a;
  va_start(a, f);
  std::vsnprintf(b, sizeof b, f, a);
  va_end(a);
  return b;
}

// app_kd_now's ticks a second
double TickRate()
{
#if defined(_WIN32)
  static const double r = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return static_cast<double>(f.QuadPart);
  }();
  return r;
#else
  return 1e9;
#endif
}
double TicksMs(u64 t) { return static_cast<double>(t) * 1e3 / TickRate(); }
double TicksUs(u64 t) { return static_cast<double>(t) * 1e6 / TickRate(); }

// ---- the machine ----
#if defined(__x86_64__) || defined(_M_X64)
void Cpuid(unsigned leaf, unsigned r[4])
{
  asm volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0u));
}
std::string Printable(const char* s, std::size_t n)
{
  std::string o;
  for (std::size_t i = 0; i < n && s[i]; ++i)
    o += s[i] >= 0x20 && s[i] < 0x7F ? s[i] : '?';
  while (!o.empty() && o.front() == ' ')
    o.erase(o.begin());
  while (!o.empty() && o.back() == ' ')
    o.pop_back();
  return o;
}
#endif

std::string ProcessorText()
{
  std::string o;
#if defined(__x86_64__) || defined(_M_X64)
  unsigned r[4];
  Cpuid(0x80000000u, r);
  if (r[0] >= 0x80000004u)
  {
    char b[49] = {};
    for (unsigned i = 0; i < 3; ++i)
    {
      Cpuid(0x80000002u + i, r);
      std::memcpy(b + 16 * i, r, 16);
    }
    o = "the processor " + Printable(b, 48);
  }
  else
    o = "the processor (no brand string)";
  Cpuid(1, r);
  if ((r[2] >> 31) & 1)
  {
    Cpuid(0x40000000u, r);
    char v[13] = {};
    std::memcpy(v, &r[1], 4), std::memcpy(v + 4, &r[2], 4), std::memcpy(v + 8, &r[3], 4);
    const unsigned most = r[0];
    const std::string vendor = Printable(v, 12);
    o += Fmt("; a hypervisor: yes, \"%s\" (leaves to 0x%X)", vendor.c_str(), most);
    if (vendor == "Microsoft Hv" && most >= 0x40000003u)
    {
      Cpuid(0x40000003u, r);  // EBX bit 0, CreatePartitions: the root partition (Hyper-V or VBS on in this Windows)
      o += (r[1] & 1) ? ": this system is its root partition (Hyper-V or virtualization-based security on)"
                      : ": this system is a guest (a virtual machine)";
    }
  }
  else
    o += "; a hypervisor: none (CPUID 1 ECX bit 31 clear)";
#else
  o = "the processor (not x86-64: no CPUID)";
#endif
  o += Fmt("; %u hardware threads", std::thread::hardware_concurrency());
  return o;
}

#if defined(_WIN32)
std::string Utf8(const wchar_t* w)
{
  if (w == nullptr || *w == 0)
    return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string o(n > 0 ? static_cast<std::size_t>(n) : 0, '\0');
  if (n > 0)
    WideCharToMultiByte(CP_UTF8, 0, w, -1, o.data(), n, nullptr, nullptr);
  if (!o.empty() && o.back() == '\0')
    o.pop_back();
  return o;
}
std::string Lower(std::string s)
{
  for (char& c : s)
    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  return s;
}
// a path for the log: the user's name never in it (the component after \Users\, and the name itself anywhere)
std::string Masked(std::string p)
{
  std::string l = Lower(p);
  const std::string key = "\\users\\";
  for (std::size_t at = l.find(key); at != std::string::npos; at = l.find(key, at + 1))
  {
    const std::size_t from = at + key.size(), to = l.find('\\', from);
    const std::size_t end = to == std::string::npos ? l.size() : to;
    if (end > from && l.compare(from, end - from, "public") != 0)
    {
      p.replace(from, end - from, "<user>");
      l.replace(from, end - from, "<user>");
    }
  }
  wchar_t name[256];
  const DWORD n = GetEnvironmentVariableW(L"USERNAME", name, 256);
  const std::string u = n > 0 && n < 256 ? Lower(Utf8(name)) : std::string();
  if (u.size() >= 3)
    for (std::size_t at = l.find(u); at != std::string::npos; at = l.find(u, at + 6))
    {
      p.replace(at, u.size(), "<user>");
      l.replace(at, u.size(), "<user>");
    }
  return p;
}

std::string SystemText()
{
  std::string o;
  using GetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
  OSVERSIONINFOW v{};
  v.dwOSVersionInfoSize = sizeof v;
  const auto rtl = reinterpret_cast<GetVersion>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")));
  if (rtl != nullptr && rtl(&v) == 0)
    o = Fmt("Windows %lu.%lu build %lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
  else
    o = "Windows (RtlGetVersion gave nothing)";
  DWORD ubr = 0, size = sizeof ubr;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR", RRF_RT_REG_DWORD,
                   nullptr, &ubr, &size) == ERROR_SUCCESS)
    o += Fmt(".%lu", ubr);
  wchar_t dv[64] = {};
  size = sizeof dv;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion",
                   RRF_RT_REG_SZ, nullptr, dv, &size) == ERROR_SUCCESS)
    o += " (" + Utf8(dv) + ")";
  MEMORYSTATUSEX m{};
  m.dwLength = sizeof m;
  if (GlobalMemoryStatusEx(&m))
    o += Fmt("; memory %.1f GB, %.1f GB available (%lu%% in use)", m.ullTotalPhys / 1073741824.0,
             m.ullAvailPhys / 1073741824.0, m.dwMemoryLoad);
  BOOL remote = FALSE;
  CheckRemoteDebuggerPresent(GetCurrentProcess(), &remote);
  o += IsDebuggerPresent() || remote ? "; A DEBUGGER IS ATTACHED (every exception goes to it first)" : "; no debugger";
  // the clock: the performance counter's rate and one read's cost (a counter that is not the TSC costs a system call
  // a read), the system's timer resolution now (another program may have set it), one GetThreadTimes' cost
  LARGE_INTEGER f, a, b, t;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&a);
  for (int i = 0; i < 1000; ++i)
    QueryPerformanceCounter(&t);
  QueryPerformanceCounter(&b);
  o += Fmt("; the performance counter %.3f MHz, a read %.0f ns", f.QuadPart / 1e6,
           (b.QuadPart - a.QuadPart) * 1e9 / f.QuadPart / 1000.0);
  using TimerRes = LONG(WINAPI*)(ULONG*, ULONG*, ULONG*);
  const auto res = reinterpret_cast<TimerRes>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryTimerResolution")));
  ULONG lo = 0, hi = 0, now = 0;
  if (res != nullptr && res(&lo, &hi, &now) == 0)
    o += Fmt("; the timer %.3f ms now (%.3f to %.3f)", now / 1e4, hi / 1e4, lo / 1e4);
  FILETIME c, e, k, u;
  QueryPerformanceCounter(&a);
  for (int i = 0; i < 100; ++i)
    GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u);
  QueryPerformanceCounter(&b);
  o += Fmt("; a GetThreadTimes %.0f ns", (b.QuadPart - a.QuadPart) * 1e9 / f.QuadPart / 100.0);
  return o;
}
#else
std::string SystemText()
{
  std::string o;
  struct utsname u{};
  if (uname(&u) == 0)
    o = Fmt("%s %s (%s)", u.sysname, u.release, u.version);
  struct sysinfo s{};
  if (sysinfo(&s) == 0)
    o += Fmt("; memory %.1f GB, %.1f GB free", static_cast<double>(s.totalram) * s.mem_unit / 1073741824.0,
             static_cast<double>(s.freeram) * s.mem_unit / 1073741824.0);
  struct timespec r{}, a{}, b{}, t{};
  clock_getres(CLOCK_MONOTONIC, &r);
  clock_gettime(CLOCK_MONOTONIC, &a);
  for (int i = 0; i < 1000; ++i)
    clock_gettime(CLOCK_MONOTONIC, &t);
  clock_gettime(CLOCK_MONOTONIC, &b);
  o += Fmt("; the monotonic clock's resolution %ld ns, a read %.0f ns", r.tv_nsec,
           ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 1000.0);
  return o;
}
#endif

// ---- one protection fault's round trip: a scratch page made read only, written, our handler (first in line) making
// it writable and the write going on; the page read only again before the next write ----
std::atomic<std::uintptr_t> s_rt_page{0};
#if defined(_WIN32)
LONG CALLBACK RoundTripHandler(EXCEPTION_POINTERS* e)
{
  const EXCEPTION_RECORD* r = e->ExceptionRecord;
  const std::uintptr_t p = s_rt_page.load(std::memory_order_acquire);
  if (p != 0 && r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2 &&
      static_cast<std::uintptr_t>(r->ExceptionInformation[1]) - p < 4096)
  {
    DWORD old = 0;
    if (VirtualProtect(reinterpret_cast<void*>(p), 4096, PAGE_READWRITE, &old))
      return EXCEPTION_CONTINUE_EXECUTION;
  }
  return EXCEPTION_CONTINUE_SEARCH;
}
#else
struct sigaction s_rt_before{};
void RoundTripSignal(int, siginfo_t* info, void*)
{
  const std::uintptr_t p = s_rt_page.load(std::memory_order_acquire);
  if (p != 0 && info != nullptr && reinterpret_cast<std::uintptr_t>(info->si_addr) - p < 4096 &&
      mprotect(reinterpret_cast<void*>(p), 4096, PROT_READ | PROT_WRITE) == 0)
    return;
  sigaction(SIGSEGV, &s_rt_before, nullptr);  // (not ours: the action before takes it as the instruction faults again)
}
#endif

bool Protect(void* p, bool writable)
{
#if defined(_WIN32)
  DWORD old = 0;
  return VirtualProtect(p, 4096, writable ? PAGE_READWRITE : PAGE_READONLY, &old) != 0;
#else
  return mprotect(p, 4096, writable ? PROT_READ | PROT_WRITE : PROT_READ) == 0;
#endif
}

std::string Spread(std::vector<u64> v)
{
  if (v.empty())
    return "none";
  u64 sum = 0;
  for (u64 x : v)
    sum += x;
  std::sort(v.begin(), v.end());
  return Fmt("mean %.2f, median %.2f, p99 %.2f, worst %.2f us", TicksUs(sum) / static_cast<double>(v.size()),
             TicksUs(v[v.size() / 2]), TicksUs(v[v.size() * 99 / 100]), TicksUs(v.back()));
}

void FaultRoundTrip(int n, const char* when)
{
#if defined(_WIN32)
  void* page = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (page == nullptr)
    return Say(Fmt("a protection fault's round trip %s: no scratch page", when));
  static_cast<volatile std::uint8_t*>(page)[0] = 1;
  s_rt_page.store(reinterpret_cast<std::uintptr_t>(page), std::memory_order_release);
  PVOID h = AddVectoredExceptionHandler(1, RoundTripHandler);
  if (h == nullptr)
  {
    s_rt_page.store(0);
    VirtualFree(page, 0, MEM_RELEASE);
    return Say(Fmt("a protection fault's round trip %s: the handler was refused", when));
  }
#else
  void* page = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (page == MAP_FAILED)
    return Say(Fmt("a protection fault's round trip %s: no scratch page", when));
  static_cast<volatile std::uint8_t*>(page)[0] = 1;
  s_rt_page.store(reinterpret_cast<std::uintptr_t>(page), std::memory_order_release);
  struct sigaction mine{};
  mine.sa_sigaction = RoundTripSignal;
  mine.sa_flags = SA_SIGINFO;
  sigemptyset(&mine.sa_mask);
  sigaction(SIGSEGV, &mine, &s_rt_before);
#endif
  std::vector<u64> fault, protect;
  fault.reserve(static_cast<std::size_t>(n)), protect.reserve(static_cast<std::size_t>(n));
  const u64 began = app_kd_now();
  for (int i = 0; i < n; ++i)
  {
    const u64 t0 = app_kd_now();
    if (!Protect(page, false))
      break;
    const u64 t1 = app_kd_now();
    static_cast<volatile std::uint8_t*>(page)[(i * 64) % 4096] = static_cast<std::uint8_t>(i);  // (the fault)
    const u64 t2 = app_kd_now();
    protect.push_back(t1 - t0), fault.push_back(t2 - t1);
  }
  const u64 ended = app_kd_now();
#if defined(_WIN32)
  RemoveVectoredExceptionHandler(h);
  s_rt_page.store(0, std::memory_order_release);
  VirtualFree(page, 0, MEM_RELEASE);
#else
  sigaction(SIGSEGV, &s_rt_before, nullptr);
  s_rt_page.store(0, std::memory_order_release);
  munmap(page, 4096);
#endif
  Say(Fmt("a protection fault's round trip %s (%zu writes to a read-only scratch page; our handler first in line makes it "
          "writable and the write goes on; %.1f ms in all): the fault %s; the page made read only again (the call alone) %s",
          when, fault.size(), TicksMs(ended - began), Spread(fault).c_str(), Spread(protect).c_str()));
}

// ---- the modules in the process (Windows) ----
#if defined(_WIN32)
std::string CompanyOf(const std::wstring& path)
{
  using SizeFn = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
  using InfoFn = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
  using QueryFn = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
  static SizeFn size_of = nullptr;
  static InfoFn info_of = nullptr;
  static QueryFn query = nullptr;
  static bool looked = false;
  if (!looked)
  {
    looked = true;
    wchar_t sys[MAX_PATH];
    const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 16)
    {
      std::wcscat(sys, L"\\version.dll");  // (by its whole path: never a version.dll beside the program)
      if (HMODULE v = LoadLibraryW(sys))
      {
        size_of = reinterpret_cast<SizeFn>(reinterpret_cast<void*>(GetProcAddress(v, "GetFileVersionInfoSizeW")));
        info_of = reinterpret_cast<InfoFn>(reinterpret_cast<void*>(GetProcAddress(v, "GetFileVersionInfoW")));
        query = reinterpret_cast<QueryFn>(reinterpret_cast<void*>(GetProcAddress(v, "VerQueryValueW")));
      }
    }
  }
  if (size_of == nullptr || info_of == nullptr || query == nullptr)
    return {};
  DWORD unused = 0;
  const DWORD n = size_of(path.c_str(), &unused);
  if (n == 0 || n > (1u << 22))
    return {};
  std::vector<std::uint8_t> b(n);
  if (!info_of(path.c_str(), 0, n, b.data()))
    return {};
  struct Lang
  {
    WORD lang, page;
  }* langs = nullptr;
  UINT len = 0;
  std::vector<std::wstring> keys;
  if (query(b.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&langs), &len) && len >= sizeof(Lang))
  {
    wchar_t k[64];
    std::swprintf(k, 64, L"\\StringFileInfo\\%04x%04x\\CompanyName", langs[0].lang, langs[0].page);
    keys.push_back(k);
  }
  keys.push_back(L"\\StringFileInfo\\040904b0\\CompanyName");
  keys.push_back(L"\\StringFileInfo\\040904e4\\CompanyName");
  for (const auto& k : keys)
  {
    wchar_t* s = nullptr;
    if (query(b.data(), k.c_str(), reinterpret_cast<LPVOID*>(&s), &len) && s != nullptr && len > 0)
      return Utf8(s);
  }
  return {};
}

struct Modules
{
  int all = 0, ours = 0, windows = 0, driver = 0;
  std::vector<std::string> others;  // "name (folder; company)"
};
std::vector<std::string> s_others_at_start;

Modules ListModules()
{
  Modules m;
  HMODULE mods[1024];
  DWORD need = 0;
  if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need))
    return m;
  wchar_t w[MAX_PATH];
  std::string exe_dir, win_dir, store;
  if (GetModuleFileNameW(nullptr, w, MAX_PATH))
  {
    exe_dir = Lower(Utf8(w));
    exe_dir.erase(exe_dir.rfind('\\') + 1);
  }
  if (GetWindowsDirectoryW(w, MAX_PATH))
  {
    win_dir = Lower(Utf8(w)) + "\\";
    store = win_dir + "system32\\driverstore\\";
  }
  const DWORD n = std::min<DWORD>(need / sizeof(HMODULE), 1024);
  for (DWORD i = 0; i < n; ++i)
  {
    if (!GetModuleFileNameW(mods[i], w, MAX_PATH))
      continue;
    ++m.all;
    const std::wstring wide = w;
    const std::string path = Utf8(w), low = Lower(path);
    const std::size_t cut = path.rfind('\\');
    const std::string dir = cut == std::string::npos ? std::string() : low.substr(0, cut + 1);
    if (!exe_dir.empty() && dir == exe_dir)
    {
      ++m.ours;
      continue;
    }
    if (!store.empty() && low.compare(0, store.size(), store) == 0)
    {
      ++m.driver;
      continue;
    }
    const std::string company = CompanyOf(wide);
    if (!win_dir.empty() && low.compare(0, win_dir.size(), win_dir) == 0 && Lower(company).find("microsoft") != std::string::npos)
    {
      ++m.windows;
      continue;
    }
    std::string folder = cut == std::string::npos ? std::string() : Masked(path.substr(0, cut));
    m.others.push_back(path.substr(cut + 1) + " (" + folder + (company.empty() ? "" : "; " + company) + ")");
  }
  std::sort(m.others.begin(), m.others.end());
  return m;
}

void SayModules(const char* when, bool compare)
{
  const Modules m = ListModules();
  std::string o = Fmt("the modules in the process %s: %d (ours %d, Windows' own %d, the graphics driver's %d); the others "
                      "(%zu):", when, m.all, m.ours, m.windows, m.driver, m.others.size());
  for (std::size_t i = 0; i < m.others.size(); ++i)
    o += (i ? ", " : " ") + m.others[i];
  if (m.others.empty())
    o += " none";
  if (compare)
  {
    std::string fresh;
    for (const auto& x : m.others)
      if (std::find(s_others_at_start.begin(), s_others_at_start.end(), x) == s_others_at_start.end())
        fresh += (fresh.empty() ? "" : ", ") + x.substr(0, x.find(" ("));
    o += "; new since the start: " + (fresh.empty() ? std::string("none") : fresh);
  }
  else
    s_others_at_start = m.others;
  // (one line; a long list cut at 3,000 bytes, said so)
  if (o.size() > 3000)
    o = o.substr(0, 3000) + " ... (cut)";
  std::fprintf(stderr, "kdiag: %s\n", o.c_str());
  std::fflush(stderr);
}
#endif

// ---- the threads' times ----
// The 10 s line reads only the threads it HOLDS: each named thread of ours registers itself once (app_kdiag_name_thread;
// the game's at app_kdiag_start), and a walk of this process's threads adds the named ones it finds (Aurora's). "All
// others" is the process's time less theirs. The walk (NtGetNextThread on Windows: this process's threads only, no
// system-wide snapshot; /proc/self/task on Linux) runs at 10 s (to hold Aurora's threads), at 30 s and when "all
// others" spent over 20% of one core in the kernel in a period (at most once a minute); only then the busiest others
// are named, over the time since the walk before.
struct Times
{
  u64 user = 0, kernel = 0;  // 100 ns (Windows) or ns (Linux)
};
struct Held
{
  u64 tid = 0, born = 0;  // born: its creation (Windows) or start time (Linux): a thread id used again is another thread
  std::string name;
#if defined(_WIN32)
  HANDLE h = nullptr;
#endif
  Times was;
  bool based = false;
};
std::vector<Held> s_held;  // (under the lock)
struct Walked
{
  u64 born = 0;
  std::string name;
  Times was;
};
std::map<u64, Walked> s_walked;  // the last walk's threads (the busiest others' base)
Times s_process_was;
u64 s_faults_was = 0, s_period_at = 0, s_walk_at = 0, s_own_cycles_was = 0;
Times s_own_was;
u64 s_game_tid = 0;
constexpr double TIME_MS =
#if defined(_WIN32)
    1e-4;  // 100 ns units
#else
    1e-6;  // ns
#endif
constexpr double WALK_KERNEL_SHARE = 0.20;  // "all others" in the kernel over this share of one core: a walk
constexpr int WALK_GAP_S = 60;              // at most one such walk a minute

// "Aurora texture worker 3" and "Aurora texture worker 4" are one group
std::string GroupOf(std::string n)
{
  while (!n.empty() && ((n.back() >= '0' && n.back() <= '9') || n.back() == ' ' || n.back() == '#'))
    n.pop_back();
  return n.empty() ? "(no name)" : n;
}

// the threads the line names, by their name's first 15 bytes (Linux keeps 15)
struct Named
{
  const char* key;
  const char* what;
};
constexpr Named NAMED[] = {{"Piconet main", "the game"},
                           {"Main thread", "Aurora's thread"},
                           {"Aurora render worker", "the render worker"},
                           {"Piconet window", "the window"},
                           {"Piconet rollback worker", "the rollback worker"},
                           {"Piconet replay front", "the replay front"},
                           {"Piconet network", "the network"},
                           {"Piconet kdiag", "kdiag"}};
const Named* NamedOf(const std::string& name)
{
  for (const Named& n : NAMED)
    if (name.compare(0, 15, std::string(n.key).substr(0, 15)) == 0)
      return &n;
  return nullptr;
}

#if defined(_WIN32)
u64 Ft(const FILETIME& f) { return (static_cast<u64>(f.dwHighDateTime) << 32) | f.dwLowDateTime; }

std::string NameOf(HANDLE h, DWORD tid)
{
  if (tid == s_game_tid)
    return "Piconet main";
  using Describe = HRESULT(WINAPI*)(HANDLE, PWSTR*);
  static const auto describe = reinterpret_cast<Describe>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
  if (describe != nullptr)
  {
    PWSTR d = nullptr;
    if (SUCCEEDED(describe(h, &d)) && d != nullptr)
    {
      std::string s = Utf8(d);
      LocalFree(d);
      if (!s.empty())
        return s;
    }
  }
  // no name: the module its start address is in
  using QueryThread = LONG(WINAPI*)(HANDLE, int, PVOID, ULONG, PULONG);
  static const auto query = reinterpret_cast<QueryThread>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
  void* start = nullptr;
  HMODULE mod = nullptr;
  wchar_t w[MAX_PATH];
  if (query != nullptr && query(h, 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof start, nullptr) == 0 &&
      GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         static_cast<LPCWSTR>(start), &mod) &&
      GetModuleFileNameW(mod, w, MAX_PATH))
  {
    const std::string p = Utf8(w);
    return "a thread of " + p.substr(p.rfind('\\') + 1);
  }
  return "a thread of no module known";
}

bool TimesOf(HANDLE h, Times& t, u64* born, bool* alive)
{
  FILETIME c, e, k, u;
  if (!GetThreadTimes(h, &c, &e, &k, &u))
    return false;
  t = Times{Ft(u), Ft(k)};
  if (born != nullptr)
    *born = Ft(c);
  if (alive != nullptr)
  {
    DWORD code = 0;
    *alive = GetExitCodeThread(h, &code) && code == STILL_ACTIVE;
  }
  return true;
}

// (under the lock) THIS thread held under NAME: its own handle, kept
void HoldMe(const std::string& name)
{
  HANDLE h = nullptr;
  if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h,
                       THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0))
    return;
  Held r;
  r.tid = GetCurrentThreadId(), r.name = name, r.h = h;
  Times t;
  TimesOf(h, t, &r.born, nullptr);
  for (const Held& o : s_held)
    if (o.tid == r.tid && o.born == r.born)
    {
      CloseHandle(h);
      return;
    }
  s_held.push_back(r);
}

struct Seen
{
  u64 tid, born;
  Times now;
  std::string name;
};
// (under the lock) this process's threads: NtGetNextThread, no system-wide snapshot. The named ones not held yet are
// held from here on (their handle kept)
std::vector<Seen> Walk()
{
  std::vector<Seen> out;
  using NextThread = LONG(WINAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
  static const auto next = reinterpret_cast<NextThread>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread")));
  if (next == nullptr)
    return out;
  HANDLE t = nullptr, n = nullptr;
  while (next(GetCurrentProcess(), t, THREAD_QUERY_INFORMATION, 0, 0, &n) == 0)
  {
    if (t != nullptr)
      CloseHandle(t);
    t = n;
    Times now;
    u64 born = 0;
    if (!TimesOf(t, now, &born, nullptr))
      continue;
    const u64 tid = GetThreadId(t);
    auto it = s_walked.find(tid);
    std::string name = it != s_walked.end() && it->second.born == born ? it->second.name : NameOf(t, static_cast<DWORD>(tid));
    out.push_back(Seen{tid, born, now, name});
    if (NamedOf(name) == nullptr)
      continue;
    bool held = false;
    for (const Held& o : s_held)
      held = held || (o.tid == tid && o.born == born);
    HANDLE keep = nullptr;
    if (!held && DuplicateHandle(GetCurrentProcess(), t, GetCurrentProcess(), &keep, THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0))
    {
      Held r;
      r.tid = tid, r.born = born, r.name = name, r.h = keep;
      s_held.push_back(r);
    }
  }
  if (t != nullptr)
    CloseHandle(t);
  return out;
}
Times ProcessTimes()
{
  FILETIME c, e, k, u;
  GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
  return Times{Ft(u), Ft(k)};
}
u64 ProcessFaults()
{
  PROCESS_MEMORY_COUNTERS pm{};
  return K32GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm) ? pm.PageFaultCount : 0;
}
// this thread's own: its ticks and its cycles (exact)
Times OwnTimes(u64* cycles)
{
  Times t;
  TimesOf(GetCurrentThread(), t, nullptr, nullptr);
  ULONG64 c = 0;
  QueryThreadCycleTime(GetCurrentThread(), &c);
  *cycles = c;
  return t;
}
void Release(Held& r) { CloseHandle(r.h); }
bool HeldTimes(Held& r, Times& t, bool* alive) { return TimesOf(r.h, t, nullptr, alive); }
#else
// /proc/self/task/TID/stat: its times and its start; NAME its comm (when asked)
bool StatOf(u64 tid, Times& t, u64* born, std::string* name)
{
  static const double tick_ns = 1e9 / static_cast<double>(sysconf(_SC_CLK_TCK));
  char path[96], b[1024];
  std::snprintf(path, sizeof path, "/proc/self/task/%llu/stat", static_cast<unsigned long long>(tid));
  FILE* f = std::fopen(path, "r");
  if (f == nullptr)
    return false;
  const std::size_t n = std::fread(b, 1, sizeof b - 1, f);
  std::fclose(f);
  b[n] = 0;
  const char* open = std::strchr(b, '(');
  const char* close = std::strrchr(b, ')');
  if (open == nullptr || close == nullptr || close < open)
    return false;
  // after ") ": the state (3), then fields 4..; utime 14, stime 15, starttime 22
  unsigned long long field[24] = {};
  const char* p = close + 2;
  for (int i = 3; i <= 22 && *p; ++i)
  {
    field[i] = std::strtoull(p, nullptr, 10);
    p = std::strchr(p, ' ');
    if (p == nullptr)
      break;
    ++p;
  }
  t = Times{static_cast<u64>(field[14] * tick_ns), static_cast<u64>(field[15] * tick_ns)};
  if (born != nullptr)
    *born = field[22];
  if (name != nullptr)
    *name = std::string(open + 1, close);
  return true;
}

void HoldMe(const std::string& name)
{
  Held r;
  r.tid = static_cast<u64>(syscall(SYS_gettid)), r.name = name;
  Times t;
  if (!StatOf(r.tid, t, &r.born, nullptr))
    return;
  for (const Held& o : s_held)
    if (o.tid == r.tid && o.born == r.born)
      return;
  s_held.push_back(r);
}

struct Seen
{
  u64 tid, born;
  Times now;
  std::string name;
};
std::vector<Seen> Walk()
{
  std::vector<Seen> out;
  DIR* d = opendir("/proc/self/task");
  if (d == nullptr)
    return out;
  while (dirent* e = readdir(d))
  {
    if (e->d_name[0] < '0' || e->d_name[0] > '9')
      continue;
    Seen s{std::strtoull(e->d_name, nullptr, 10), 0, {}, {}};
    if (!StatOf(s.tid, s.now, &s.born, &s.name))
      continue;
    if (s.tid == s_game_tid)
      s.name = "Piconet main";
    out.push_back(s);
    if (NamedOf(s.name) == nullptr)
      continue;
    bool held = false;
    for (const Held& o : s_held)
      held = held || (o.tid == s.tid && o.born == s.born);
    if (!held)
    {
      Held r;
      r.tid = s.tid, r.born = s.born, r.name = s.name;
      s_held.push_back(r);
    }
  }
  closedir(d);
  return out;
}
Times ProcessTimes()
{
  struct rusage r{};
  getrusage(RUSAGE_SELF, &r);
  return Times{static_cast<u64>(r.ru_utime.tv_sec) * 1000000000ull + static_cast<u64>(r.ru_utime.tv_usec) * 1000ull,
               static_cast<u64>(r.ru_stime.tv_sec) * 1000000000ull + static_cast<u64>(r.ru_stime.tv_usec) * 1000ull};
}
u64 ProcessFaults()
{
  struct rusage r{};
  getrusage(RUSAGE_SELF, &r);
  return static_cast<u64>(r.ru_minflt + r.ru_majflt);
}
Times OwnTimes(u64* cycles)
{
  struct rusage r{};
  getrusage(RUSAGE_THREAD, &r);
  timespec c{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c);
  *cycles = static_cast<u64>(c.tv_sec) * 1000000000ull + static_cast<u64>(c.tv_nsec);  // (ns here: exact)
  return Times{static_cast<u64>(r.ru_utime.tv_sec) * 1000000000ull + static_cast<u64>(r.ru_utime.tv_usec) * 1000ull,
               static_cast<u64>(r.ru_stime.tv_sec) * 1000000000ull + static_cast<u64>(r.ru_stime.tv_usec) * 1000ull};
}
void Release(Held&) {}
bool HeldTimes(Held& r, Times& t, bool* alive)
{
  u64 born = 0;
  const bool ok = StatOf(r.tid, t, &born, nullptr) && born == r.born;
  *alive = ok;
  if (!ok)
    t = r.was;  // (gone: its last times stand)
  return true;
}
#endif

struct Group
{
  std::string name;
  double user = 0, kernel = 0;  // ms
  int threads = 0;
};

// (under the lock) the busiest others since the walk before: the threads the line does not name, by group
std::string Busiest(const std::vector<Seen>& seen, double* since_s)
{
  const u64 now = app_kd_now();
  *since_s = s_walk_at ? TicksMs(now - s_walk_at) / 1e3 : 0;
  s_walk_at = now;
  std::map<std::string, Group> groups;
  std::map<u64, Walked> next;
  for (const Seen& s : seen)
  {
    auto it = s_walked.find(s.tid);
    const Times was = it != s_walked.end() && it->second.born == s.born ? it->second.was : Times{};
    next[s.tid] = Walked{s.born, s.name, s.now};
    if (NamedOf(s.name) != nullptr)
      continue;
    Group& g = groups[GroupOf(s.name)];
    g.name = GroupOf(s.name);
    g.user += (s.now.user - std::min(s.now.user, was.user)) * TIME_MS;
    g.kernel += (s.now.kernel - std::min(s.now.kernel, was.kernel)) * TIME_MS;
    ++g.threads;
  }
  s_walked.swap(next);
  std::vector<Group> rest;
  for (auto& [name, g] : groups)
    rest.push_back(g);
  std::sort(rest.begin(), rest.end(), [](const Group& a, const Group& b) { return a.user + a.kernel > b.user + b.kernel; });
  std::string o;
  for (std::size_t i = 0; i < rest.size() && i < 5; ++i)
    if (rest[i].user + rest[i].kernel >= 1.0)
      o += Fmt("%s %s %.0f+%.0f%s", o.empty() ? "" : ",", rest[i].name.c_str(), rest[i].user, rest[i].kernel,
               rest[i].threads > 1 ? Fmt(" (%d)", rest[i].threads).c_str() : "");
  return o.empty() ? std::string(" none over 1 ms") : o;
}

// (under the lock) the line of the held threads' times over the period since the last; WALK: also walk this process's
// threads (k: the period's number, 0 the base)
void SayThreads(const char* when, int k)
{
  const u64 began = app_kd_now();
  const double secs = s_period_at ? TicksMs(began - s_period_at) / 1e3 : 0;
  s_period_at = began;
  std::map<std::string, Group> groups;  // by the named thread's words
  double lu = 0, lk = 0;
  for (std::size_t i = 0; i < s_held.size();)
  {
    Held& r = s_held[i];
    Times t;
    bool alive = true;
    if (HeldTimes(r, t, &alive) && r.based)
    {
      const double u = (t.user - std::min(t.user, r.was.user)) * TIME_MS, kk = (t.kernel - std::min(t.kernel, r.was.kernel)) * TIME_MS;
      const Named* n = NamedOf(r.name);
      Group& g = groups[n != nullptr ? n->what : r.name];
      g.user += u, g.kernel += kk, ++g.threads;
      lu += u, lk += kk;
    }
    r.was = t, r.based = true;
    if (!alive)
    {
      Release(r);
      s_held.erase(s_held.begin() + static_cast<std::ptrdiff_t>(i));
    }
    else
      ++i;
  }
  const Times p = ProcessTimes();
  const double pu = (p.user - std::min(p.user, s_process_was.user)) * TIME_MS,
               pk = (p.kernel - std::min(p.kernel, s_process_was.kernel)) * TIME_MS;
  s_process_was = p;
  const u64 faults = ProcessFaults(), df = faults - std::min(faults, s_faults_was);
  s_faults_was = faults;
  const double ou = std::max(0.0, pu - lu), ok = std::max(0.0, pk - lk);
  const bool hot = secs > 0 && ok > WALK_KERNEL_SHARE * secs * 1e3 &&
                   (s_walk_at == 0 || TicksMs(began - s_walk_at) >= WALK_GAP_S * 1e3);
  const bool walk = k == 1 || k * PERIOD_S == MODULES_AGAIN_S || hot;
  std::string walked;
  if (walk)
  {
    const u64 w0 = app_kd_now();
    const std::vector<Seen> seen = Walk();
    double since = 0;
    const std::string busiest = Busiest(seen, &since);
    walked = Fmt("; a walk of the process's %zu threads (%s) in %.2f ms: the busiest others since %s:%s", seen.size(),
                 hot ? "all others over 20% of a core in the kernel" : k == 1 ? "at 10 s: Aurora's threads held" : "at 30 s",
                 TicksMs(app_kd_now() - w0), since > 0 ? Fmt("the walk %.0f s before", since).c_str() : "their start",
                 busiest.c_str());
  }
  if (secs == 0)  // (the base; kdiag's own base is its thread's: Watch)
    return;
  std::string o = Fmt("threads %s, the last %.1f s, ms user+kernel:", when, secs);
  bool first = true;
  for (const Named& n : NAMED)
  {
    auto it = groups.find(n.what);
    if (it == groups.end())
      continue;
    o += Fmt("%s %s %.0f+%.0f%s", first ? "" : ",", n.what, it->second.user, it->second.kernel,
             it->second.threads > 1 ? Fmt(" (%d threads)", it->second.threads).c_str() : "");
    first = false;
  }
  o += Fmt("; all others %.0f+%.0f; the process %.0f+%.0f (%.0f%% of one core in the kernel), page faults %llu", ou, ok, pu, pk,
           pk / (secs * 10.0), static_cast<unsigned long long>(df));
  o += walked;
  if (k < 0)  // (the end's line is the ending thread's, not kdiag's: no own cost)
  {
    Say(o);
    return;
  }
  u64 cycles = 0;
  const Times own = OwnTimes(&cycles);
  o += Fmt("; kdiag's own: this line %.2f ms by the clock, the thread over the period %.0f+%.0f ms (the system's ticks), %s",
           TicksMs(app_kd_now() - began), (own.user - std::min(own.user, s_own_was.user)) * TIME_MS,
           (own.kernel - std::min(own.kernel, s_own_was.kernel)) * TIME_MS,
#if defined(_WIN32)
           Fmt("%.2f M cycles", static_cast<double>(cycles - s_own_cycles_was) / 1e6).c_str()
#else
           Fmt("%.2f ms of CPU exactly", static_cast<double>(cycles - s_own_cycles_was) / 1e6).c_str()
#endif
  );
  s_own_was = own, s_own_cycles_was = cycles;
  Say(o);
}

// ---- the faults our handlers heard, and the page protection calls ----
struct FaultSums
{
  guard::Counts g{};
  app_kd_handler w{}, l{};
  sim_os_kd s{};
};
FaultSums s_sums_was, s_sums_start;
FaultSums TakeSums()
{
  FaultSums f;
  f.g = guard::GetCounts();
  f.w = app_kd_worker, f.l = app_kd_lanes, f.s = sim_os_kd_counts;
  return f;
}
std::string HandlerText(const char* who, u64 calls, u64 handled, double ms, const char* handled_word)
{
  return Fmt("%s %llu (%s %llu, %.1f ms in it%s)", who, static_cast<unsigned long long>(calls), handled_word,
             static_cast<unsigned long long>(handled), ms,
             calls ? Fmt(", mean %.2f us", ms * 1e3 / static_cast<double>(calls)).c_str() : "");
}
void SayFaults(const char* when, const FaultSums& a, const FaultSums& b)
{
  const double guard_ms = (b.g.ns - a.g.ns) / 1e6, guard_pms = (b.g.protect_ns - a.g.protect_ns) / 1e6;
  const u64 calls = (b.g.calls - a.g.calls) + (b.w.calls - a.w.calls) + (b.l.calls - a.l.calls) + (b.s.calls - a.s.calls);
  const u64 prot = (b.g.protects - a.g.protects) + (b.l.protects - a.l.protects) + (b.s.protects - a.s.protects);
  std::string o = Fmt("faults %s: ", when);
  if (calls == 0)
    o += "none reached our handlers";
  else
    o += HandlerText("the undo log's guard", b.g.calls - a.g.calls, b.g.caught - a.g.caught, guard_ms, "caught") + ", " +
         HandlerText("the rollback worker's", b.w.calls - a.w.calls, b.w.handled - a.w.handled, TicksMs(b.w.ticks - a.w.ticks),
                     "handled") + ", " +
         HandlerText("the lanes'", b.l.calls - a.l.calls, b.l.handled - a.l.handled, TicksMs(b.l.ticks - a.l.ticks), "handled") +
         ", " + Fmt("the sim's reporter %llu (%.1f ms in it)", static_cast<unsigned long long>(b.s.calls - a.s.calls),
                    TicksMs(b.s.ticks - a.s.ticks));
  o += "; page protection calls: ";
  if (prot == 0)
    o += "none";
  else
    o += Fmt("the guard's %llu (%.1f ms), the lanes' %llu (%.1f ms), the sim's %llu (%.1f ms)",
             static_cast<unsigned long long>(b.g.protects - a.g.protects), guard_pms,
             static_cast<unsigned long long>(b.l.protects - a.l.protects), TicksMs(b.l.protect_ticks - a.l.protect_ticks),
             static_cast<unsigned long long>(b.s.protects - a.s.protects), TicksMs(b.s.protect_ticks - a.s.protect_ticks));
  Say(o);
}

void Period(const char* when, int k)
{
  SayThreads(when, k);
  const FaultSums now = TakeSums();
  SayFaults(when, s_sums_was, now);
  s_sums_was = now;
}

void Watch()
{
  app_kdiag_name_thread("Piconet kdiag");  // (and held: its own time is in its line)
#if defined(_WIN32)
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#else
  setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 19);
#endif
  std::unique_lock l(s_sync->lock);
  {
    u64 c = 0;
    s_own_was = OwnTimes(&c), s_own_cycles_was = c;  // (this thread's base)
  }
#if defined(_WIN32)
  SayModules("at the start", false);
#endif
  for (int k = 1; !s_ended; ++k)
  {
    if (s_sync->wake.wait_for(l, std::chrono::seconds(PERIOD_S), [] { return s_ended; }))
      break;
    Period("every 10 s", k);
#if defined(_WIN32)
    if (k * PERIOD_S == MODULES_AGAIN_S)
    {
      SayModules("at 30 s", true);
      FaultRoundTrip(FAULTS_AT_START, "at 30 s (this thread's)");
    }
#endif
  }
}
}  // namespace

extern "C" void app_kdiag_name_thread(const char* name)
{
#if defined(_WIN32)
  wchar_t w[64];
  if (MultiByteToWideChar(CP_UTF8, 0, name, -1, w, 64) <= 0)
    return;
  using SetDesc = HRESULT(WINAPI*)(HANDLE, PCWSTR);
  static const auto set = reinterpret_cast<SetDesc>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription")));
  if (set != nullptr)
    set(GetCurrentThread(), w);
#else
  if (static_cast<pid_t>(syscall(SYS_gettid)) == getpid())
    return;  // (main's name is the process's: tools find it by it)
  char b[16];
  std::snprintf(b, sizeof b, "%s", name);
  pthread_setname_np(pthread_self(), b);
#endif
  if (s_sync != nullptr)  // (held for the 10 s line: its times read by its own handle, no walk)
  {
    std::lock_guard g(s_sync->lock);
    HoldMe(name);
  }
}

extern "C" void app_kdiag_thread_times(double* user_s, double* kernel_s)
{
#if defined(_WIN32)
  FILETIME c, e, k, u;
  if (!GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u))
  {
    *user_s = *kernel_s = 0;
    return;
  }
  *user_s = static_cast<double>(Ft(u)) * 1e-7, *kernel_s = static_cast<double>(Ft(k)) * 1e-7;
#else
  struct rusage r{};
  getrusage(RUSAGE_THREAD, &r);
  *user_s = static_cast<double>(r.ru_utime.tv_sec) + r.ru_utime.tv_usec * 1e-6;
  *kernel_s = static_cast<double>(r.ru_stime.tv_sec) + r.ru_stime.tv_usec * 1e-6;
#endif
}

extern "C" void app_kdiag_start(void)
{
  if (s_sync != nullptr)
    return;
  s_sync = new Sync;
  {
    std::lock_guard g(s_sync->lock);
    s_started = true;
#if defined(_WIN32)
    s_game_tid = GetCurrentThreadId();
#else
    s_game_tid = static_cast<u64>(getpid());
#endif
    Say(ProcessorText());
    Say(SystemText());
    // (on the game's thread, before the other threads: a Linux signal action is the process's, swapped only here)
    FaultRoundTrip(FAULTS_AT_START, "at the start (the game's thread)");
    s_sums_start = s_sums_was = TakeSums();
    HoldMe("Piconet main");  // (the game's thread: held from here)
    SayThreads("", 0);        // (the base)
  }
  std::thread(Watch).detach();
}

extern "C" void app_kdiag_end(void)
{
  if (s_sync == nullptr)
    return;
  std::lock_guard g(s_sync->lock);
  if (!s_started || s_ended)
    return;
  s_ended = true;
  s_sync->wake.notify_all();
  Period("at the end", -1);
  SayFaults("since the start", s_sums_start, TakeSums());
}
