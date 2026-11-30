#include "vrr.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <SDL3/SDL.h>
#include "../window.hpp"
#endif

namespace aurora::screen {
void* host_window() noexcept;  // dawn/BackendBinding.cpp: the host's own window (aurora_present's), the surface's
}
namespace aurora::screen::vrr {
namespace {
using Clock = std::chrono::steady_clock;

bool g_host = false;
bool g_immediate = false;      // the surface offers Immediate
bool g_fifo = false;           // AURORA_VRR_PRESENT=fifo
bool g_assumeActive = false;   // AURORA_VRR_ASSUME_ACTIVE=1
bool g_testRange = false;      // AURORA_VRR_TEST_RANGE
double g_testMin = 0, g_testMax = 0;
std::atomic<bool> g_asked{false};
std::atomic<bool> g_usedLast{false};  // in_use() as the surface last had it (changed())
void* g_hwnd = nullptr;

std::mutex g_displayLock;
Display g_display;  // (g_displayLock)
std::atomic<int> g_why{NoDisplay};
std::atomic<double> g_modeHz{0};       // the display's mode rate (at_top)
std::atomic<double> g_pictureHz{0};    // set_picture_rate: the host's pictures a second (0 not said)
std::atomic<bool> g_heldOff{false};  // hold_off: the CRT beam simulator wanted

std::atomic<std::uint64_t> g_presents{0};
std::atomic<int> g_active{-1};
std::atomic<double> g_refreshesMeasured{0}, g_presentsMeasured{0};

// (on the heap, deleted only after its threads are joined: a process that ends without shutdown() runs no destructor of a running thread)
struct Threads {
  std::thread watch, measure;
  std::mutex lock;
  std::condition_variable wake;
  bool end = false;  // (lock)
  std::atomic<bool> quit{false};
};
Threads* g_threads = nullptr;
// The measure thread sleeps here while VRR is not in use; every setter of what in_use() reads wakes it when that changed
// (the handbook's rule: a thread with no work sleeps on what its producer signals; was a 100 ms poll)
std::mutex g_measureLock;
std::condition_variable g_measureWake;
void wake_measure() noexcept {
  { std::lock_guard l{g_measureLock}; }
  g_measureWake.notify_all();
}

// ---- the display's range, from its EDID --------------------------------------------------------------------------------------
struct Range {
  double min = 0, max = 0;
  const char* source = "";
  char monitor[16] = "";
};
// The base block's range limits (descriptor 0xFD) and name (0xFC); every CTA-861 extension's vendor blocks: AMD's FreeSync range
// (OUI 00-00-1A: version, flags, min, max), the HDMI Forum's VRR range (OUI C4-5D-D8: VRRmin 6 bits, VRRmax 10 bits).
Range edid_range(const std::uint8_t* e, std::size_t size) {
  Range out;
  static const std::uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
  if (size < 128 || std::memcmp(e, header, 8) != 0)
    return out;
  const bool edid14 = e[18] == 1 && e[19] >= 4;
  const bool continuous = edid14 && (e[24] & 1) != 0;
  double limitsMin = 0, limitsMax = 0;
  for (int d = 54; d + 18 <= 126; d += 18) {
    if (e[d] != 0 || e[d + 1] != 0 || e[d + 2] != 0)
      continue;
    if (e[d + 3] == 0xFD) {
      limitsMin = e[d + 5] + ((e[d + 4] & 1) != 0 ? 255 : 0);
      limitsMax = e[d + 6] + ((e[d + 4] & 2) != 0 ? 255 : 0);
    } else if (e[d + 3] == 0xFC) {
      int n = 0;
      for (int i = 5; i < 18 && e[d + i] != 0x0A && n < 15; ++i)
        out.monitor[n++] = e[d + i] >= 32 && e[d + i] < 127 ? static_cast<char>(e[d + i]) : '?';
      while (n > 0 && out.monitor[n - 1] == ' ')
        --n;
      out.monitor[n] = 0;
    }
  }
  double amdMin = 0, amdMax = 0, hdmiMin = 0, hdmiMax = 0;
  for (std::size_t block = 128; block + 128 <= size; block += 128) {
    const std::uint8_t* x = e + block;
    if (x[0] != 0x02)
      continue;  // (not CTA-861)
    const int end = std::min<int>(x[2] == 0 ? 127 : x[2], 127);
    for (int i = 4; i < end;) {
      const int tag = x[i] >> 5, len = x[i] & 31;
      if (i + 1 + len > end)
        break;
      if (tag == 3 && len >= 7 && x[i + 1] == 0x1A && x[i + 2] == 0x00 && x[i + 3] == 0x00) {
        amdMin = x[i + 6];
        amdMax = x[i + 7];
      } else if (tag == 3 && len >= 10 && x[i + 1] == 0xD8 && x[i + 2] == 0x5D && x[i + 3] == 0xC4) {
        hdmiMin = x[i + 9] & 0x3F;
        hdmiMax = ((x[i + 9] & 0xC0) << 2) | x[i + 10];
      }
      i += 1 + len;
    }
  }
  if (amdMax > amdMin && amdMin > 0)
    out.min = amdMin, out.max = amdMax, out.source = "EDID FreeSync range";
  else if (hdmiMax > hdmiMin && hdmiMin > 0)
    out.min = hdmiMin, out.max = hdmiMax, out.source = "EDID HDMI VRR range";
  else if (continuous && limitsMin > 0 && limitsMax >= 2 * limitsMin)
    out.min = limitsMin, out.max = limitsMax, out.source = "EDID range limits (continuous)";
  return out;
}

#ifdef _WIN32
// The EDID Windows keeps for the monitor on this GDI display: the monitor's device interface name is its registry key's path
// (\\?\DISPLAY#<id>#<instance>#{guid} -> HKLM\SYSTEM\CurrentControlSet\Enum\DISPLAY\<id>\<instance>\Device Parameters, value EDID)
std::vector<std::uint8_t> edid_of(const wchar_t* gdiName) {
  std::vector<std::uint8_t> out;
  DISPLAY_DEVICEW monitor{};
  monitor.cb = sizeof monitor;
  if (!EnumDisplayDevicesW(gdiName, 0, &monitor, EDD_GET_DEVICE_INTERFACE_NAME))
    return out;
  std::wstring id = monitor.DeviceID;
  if (id.rfind(L"\\\\?\\", 0) != 0)
    return out;
  id.erase(0, 4);
  const std::size_t guid = id.rfind(L"#{");
  if (guid == std::wstring::npos)
    return out;
  id.erase(guid);
  std::replace(id.begin(), id.end(), L'#', L'\\');
  const std::wstring key = L"SYSTEM\\CurrentControlSet\\Enum\\" + id + L"\\Device Parameters";
  DWORD size = 0;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"EDID", RRF_RT_REG_BINARY, nullptr, nullptr, &size) != ERROR_SUCCESS || size < 128 || size > 4096)
    return out;
  out.resize(size);
  if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"EDID", RRF_RT_REG_BINARY, nullptr, out.data(), &size) != ERROR_SUCCESS)
    out.clear();
  else
    out.resize(size);
  return out;
}

// The mode's refresh rate now, exact (the path's target rate)
double mode_hz(const wchar_t* gdiName) {
  UINT32 pathCount = 0, modeCount = 0;
  if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) == ERROR_SUCCESS) {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) == ERROR_SUCCESS) {
      for (UINT32 i = 0; i < pathCount; ++i) {
        const auto& path = paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof name, path.sourceInfo.adapterId, path.sourceInfo.id};
        if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS || wcscmp(name.viewGdiDeviceName, gdiName) != 0)
          continue;
        const auto& r = path.targetInfo.refreshRate;
        if (r.Denominator != 0 && r.Numerator != 0)
          return static_cast<double>(r.Numerator) / r.Denominator;
      }
    }
  }
  DEVMODEW dm{};
  dm.dmSize = sizeof dm;
  return EnumDisplaySettingsW(gdiName, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 0.0;
}

bool tearing_allowed() {
  using Microsoft::WRL::ComPtr;
  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIFactory5> factory5;
  BOOL allowed = FALSE;
  return SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory.As(&factory5)) &&
         SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowed, sizeof allowed)) && allowed;
}

// The window's display now. `say`: every display's line (the start's).
Display window_display(bool say) {
  Display out;
  const HWND hwnd = static_cast<HWND>(g_hwnd);
  const HMONITOR mine = hwnd != nullptr ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY) : nullptr;
  const bool tearing = tearing_allowed();
  struct Pass {
    HMONITOR mine;
    HWND hwnd;
    bool say, tearing;
    Display* out;
  } pass{mine, hwnd, say, tearing, &out};
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR monitor, HDC, LPRECT, LPARAM param) -> BOOL {
        auto& p = *reinterpret_cast<Pass*>(param);
        MONITORINFOEXW info{};
        info.cbSize = sizeof info;
        if (!GetMonitorInfoW(monitor, &info))
          return TRUE;
        Display d;
        d.found = true;
        d.tearing = p.tearing;
        d.mode_hz = mode_hz(info.szDevice);
        const std::vector<std::uint8_t> edid = edid_of(info.szDevice);
        const Range r = edid_range(edid.data(), edid.size());
        d.min_hz = r.min;
        d.max_hz = r.max > 0 && d.mode_hz > 0 ? std::min(r.max, d.mode_hz) : r.max;
        if (d.max_hz <= d.min_hz)
          d.min_hz = d.max_hz = 0;
        std::snprintf(d.name, sizeof d.name, "%ls", info.szDevice);
        std::snprintf(d.monitor, sizeof d.monitor, "%s", r.monitor);
        std::snprintf(d.source, sizeof d.source, "%s", r.source);
        if (monitor == p.mine && p.hwnd != nullptr) {
          RECT w{};
          d.whole = GetWindowRect(p.hwnd, &w) && IsWindowVisible(p.hwnd) && w.left <= info.rcMonitor.left && w.top <= info.rcMonitor.top &&
                    w.right >= info.rcMonitor.right && w.bottom >= info.rcMonitor.bottom;
        }
        if (p.say) {
          if (d.max_hz > 0)
            std::fprintf(stderr, "[vrr] display %s (%s) at %.3f Hz: VRR range %.0f-%.0f Hz (%s)%s\n", d.name, d.monitor, d.mode_hz, d.min_hz, d.max_hz,
                         d.source, monitor == p.mine ? " (the window's)" : "");
          else
            std::fprintf(stderr, "[vrr] display %s (%s) at %.3f Hz: no VRR range reported (EDID %zu bytes)%s\n", d.name, d.monitor, d.mode_hz,
                         edid.size(), monitor == p.mine ? " (the window's)" : "");
        }
        if (monitor == p.mine)
          *p.out = d;
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&pass));
  return out;
}
#else
Display window_display(bool) { return {}; }
#endif

int why_of(const Display& d) {
  if (!g_host)
    return NotHost;
  if (!d.found)
    return NoDisplay;
  if (d.max_hz <= 0)
    return NoRange;
  if (!d.tearing || (!g_immediate && !g_fifo))
    return NoTearing;
  if (!d.whole)
    return NotWholeScreen;
  return Usable;
}

void take_display(Display d) {
  if (g_testRange) {
    d.found = true, d.tearing = true, d.whole = true;
    d.min_hz = g_testMin, d.max_hz = d.mode_hz = g_testMax;
    std::snprintf(d.source, sizeof d.source, "AURORA_VRR_TEST_RANGE");
  }
  const int why = why_of(d);
  {
    std::lock_guard lock{g_displayLock};
    g_display = d;
  }
  const double modeWas = g_modeHz.exchange(d.mode_hz, std::memory_order_relaxed);
  const int whyWas = g_why.exchange(why, std::memory_order_relaxed);
  if (modeWas != d.mode_hz || whyWas != why)
    wake_measure();
}

const char* why_text(int why) {
  switch (why) {
  case Usable: return "can be used";
  case NoRange: return "the window's display reports no VRR range";
  case NoTearing: return "tearing presents are not allowed here (Windows, the driver or the surface)";
  case NotHost: return "no AURORA_VRR at the start";
  case NotWholeScreen: return "the window does not cover its screen";
  default: return "the window's display not found";
  }
}

// The window's display asked again every 2 s (the window on another display, another mode, the window shown): its own thread
void watch(Threads* t) {
  std::unique_lock lock{t->lock};
  while (!t->wake.wait_for(lock, std::chrono::seconds(2), [t] { return t->end; })) {
    lock.unlock();
    const Display was = display();
    const int whyWas = g_why.load(std::memory_order_relaxed);
    take_display(window_display(false));
    const Display d = display();
    const int why = g_why.load(std::memory_order_relaxed);
    if (why != whyWas || d.min_hz != was.min_hz || d.max_hz != was.max_hz || std::strcmp(d.name, was.name) != 0)
      std::fprintf(stderr, "[vrr] the window's display now: %s (%s) at %.3f Hz, VRR range %.0f-%.0f Hz: %s\n", d.name, d.monitor, d.mode_hz, d.min_hz,
                   d.max_hz, why_text(why));
    lock.lock();
  }
}

#ifdef _WIN32
// The screen's refreshes against the presents made, while VRR is in use: half-second counts, two alike in a row to change the answer
void measure(Threads* t) {
  SetThreadDescription(GetCurrentThread(), L"Aurora VRR measure");
  using Microsoft::WRL::ComPtr;
  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIOutput> output;
  std::string on;
  Clock::time_point from{};
  std::uint64_t refreshes = 0, presentsFrom = 0;
  int pending = -2, said = -2;
  const auto reset = [&] {
    from = Clock::now();
    refreshes = 0;
    presentsFrom = g_presents.load(std::memory_order_relaxed);
  };
  while (!t->quit.load(std::memory_order_relaxed)) {
    if (!in_use()) {
      g_active.store(-1, std::memory_order_relaxed);
      pending = -2;
      output.Reset();
      std::unique_lock l{g_measureLock};
      g_measureWake.wait(l, [t] { return t->quit.load(std::memory_order_relaxed) || in_use(); });
      continue;
    }
    const Display d = display();
    if (!output || on != d.name) {
      output.Reset();
      on = d.name;
      if (!factory || !factory->IsCurrent()) {
        factory.Reset();
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
          std::this_thread::sleep_for(std::chrono::milliseconds(500));
          continue;
        }
      }
      ComPtr<IDXGIAdapter1> adapter;
      for (UINT a = 0; !output && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        ComPtr<IDXGIOutput> o;
        for (UINT i = 0; adapter->EnumOutputs(i, &o) != DXGI_ERROR_NOT_FOUND; ++i) {
          DXGI_OUTPUT_DESC desc{};
          char name[32];
          if (SUCCEEDED(o->GetDesc(&desc)) && std::snprintf(name, sizeof name, "%ls", desc.DeviceName) > 0 && on == name) {
            output = o;
            break;
          }
        }
      }
      reset();
      if (!output) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        continue;
      }
    }
    if (FAILED(output->WaitForVBlank())) {
      output.Reset();
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      continue;
    }
    ++refreshes;
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - from).count();
    if (seconds < 0.5)
      continue;
    const double screen = refreshes / seconds;
    const double presents = (g_presents.load(std::memory_order_relaxed) - presentsFrom) / seconds;
    reset();
    g_refreshesMeasured.store(screen, std::memory_order_relaxed);
    g_presentsMeasured.store(presents, std::memory_order_relaxed);
    // presents between the range's bottom and 3% under the mode's rate say it: the refreshes follow them, or keep the mode's rate
    int now_active = -1;
    if (presents >= d.min_hz * 1.02 && presents <= d.mode_hz * 0.97) {
      if (std::fabs(screen - presents) <= presents * 0.03)
        now_active = 1;
      else if (std::fabs(screen - d.mode_hz) <= d.mode_hz * 0.03)
        now_active = 0;
    }
    if (now_active < 0) {
      pending = -2;
      continue;
    }
    if (now_active != pending) {
      pending = now_active;
      continue;
    }
    g_active.store(now_active, std::memory_order_relaxed);
    if (now_active != said) {
      said = now_active;
      std::fprintf(stderr, "[vrr] measured on %s: %.1f refreshes/s for %.1f presents/s (mode %.3f Hz): VRR %s\n", d.name, screen, presents, d.mode_hz,
                   now_active == 1 ? "seen active" : "NOT active (the screen keeps its own rate: the driver's or the monitor's VRR is off, or something is over the window)");
    }
  }
}
#endif
} // namespace

void start(bool immediateOffered) noexcept {
  const char* word = std::getenv("AURORA_VRR");
  g_host = word != nullptr && word[0] != '\0';
  if (!g_host)
    return;
  g_asked.store(word[0] == '1', std::memory_order_relaxed);
  g_immediate = immediateOffered;
  if (const char* p = std::getenv("AURORA_VRR_PRESENT"))
    g_fifo = std::strcmp(p, "fifo") == 0;
  if (const char* a = std::getenv("AURORA_VRR_ASSUME_ACTIVE"))
    g_assumeActive = a[0] == '1';
  if (const char* r = std::getenv("AURORA_VRR_TEST_RANGE")) {
    if (std::sscanf(r, "%lf-%lf", &g_testMin, &g_testMax) == 2 && g_testMin > 0 && g_testMax > g_testMin)
      g_testRange = true;
  }
#ifdef _WIN32
  // the window the surface presents to: the host's own when there is one (aurora_present: Aurora's SDL window is then a hidden
  // one of its own, always on the primary display and never visible, so neither its display nor "covers its screen" is the
  // player's), else the SDL window
  g_hwnd = host_window();
  if (g_hwnd == nullptr)
    if (SDL_Window* window = window::get_sdl_window())
      g_hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#endif
  take_display(window_display(true));
  const Display d = display();
  const int why = g_why.load(std::memory_order_relaxed);
  std::fprintf(stderr, "[vrr] the host's VRR setting is %s; tearing presents %s, Immediate present mode %s; the window's display %s: %s%s\n",
               asked() ? "on" : "off", d.tearing ? "allowed" : "NOT allowed", g_immediate ? "offered" : "NOT offered", d.found ? d.name : "(none)",
               why_text(why), g_fifo ? "; AURORA_VRR_PRESENT=fifo" : "");
  if (why == Usable)
    std::fprintf(stderr, "[vrr] range %.0f-%.0f Hz, presents capped at %.1f a second; whether the driver's VRR is on cannot be read: it is measured%s\n",
                 d.min_hz, d.max_hz, cap_hz(), g_assumeActive ? " (AURORA_VRR_ASSUME_ACTIVE=1: taken as active, not measured)" : "");
  g_usedLast.store(in_use(), std::memory_order_relaxed);  // (the surface's first present mode is chosen with it)
  if (g_threads == nullptr) {
    g_threads = new Threads;
    if (!g_testRange)
      g_threads->watch = std::thread(watch, g_threads);
#ifdef _WIN32
    if (!g_assumeActive)
      g_threads->measure = std::thread(measure, g_threads);
#endif
  }
}

void shutdown() noexcept {
  if (g_threads == nullptr)
    return;
  {
    std::lock_guard lock{g_threads->lock};
    g_threads->end = true;
  }
  g_threads->quit.store(true, std::memory_order_relaxed);
  g_threads->wake.notify_all();
  wake_measure();
  if (g_threads->watch.joinable())
    g_threads->watch.join();
  if (g_threads->measure.joinable())
    g_threads->measure.join();
  delete g_threads;
  g_threads = nullptr;
}

bool host() noexcept { return g_host; }
void ask(bool on) noexcept {
  if (g_asked.exchange(on, std::memory_order_relaxed) != on)
    wake_measure();
}
bool asked() noexcept { return g_asked.load(std::memory_order_relaxed); }
int why_not() noexcept { return g_why.load(std::memory_order_relaxed); }
void set_picture_rate(double hz) noexcept {
  const double was = g_pictureHz.exchange(hz, std::memory_order_relaxed);
  if (was != hz)
    wake_measure();
  if (g_host && was != hz)
    std::fprintf(stderr, "[vrr] the host gives the screen %.0f pictures a second (the mode %.3f Hz): %s\n", hz, g_modeHz.load(std::memory_order_relaxed),
                 at_top() ? "at its refresh: presented as without VRR" : "under its refresh: VRR's presents when asked");
}
double picture_rate() noexcept { return g_pictureHz.load(std::memory_order_relaxed); }
bool at_top() noexcept {
  const double rate = g_pictureHz.load(std::memory_order_relaxed), mode = g_modeHz.load(std::memory_order_relaxed);
  return rate > 0 && mode > 0 && rate * (1 + TopTolerance) >= mode;
}
void hold_off(bool on) noexcept {
  if (g_heldOff.exchange(on, std::memory_order_relaxed) != on)
    wake_measure();
}
bool in_use() noexcept { return g_host && asked() && why_not() == Usable && !at_top() && !g_heldOff.load(std::memory_order_relaxed); }
bool fifo() noexcept { return g_fifo; }
Display display() noexcept {
  std::lock_guard lock{g_displayLock};
  return g_display;
}
double cap_hz() noexcept {
  const Display d = display();
  return d.max_hz > 0 ? d.max_hz - d.max_hz * d.max_hz / 3600.0 : 0.0;
}
int active() noexcept {
  if (!in_use())
    return -1;
  return g_assumeActive ? 1 : g_active.load(std::memory_order_relaxed);
}
double measured_refreshes() noexcept { return g_refreshesMeasured.load(std::memory_order_relaxed); }
double measured_presents() noexcept { return g_presentsMeasured.load(std::memory_order_relaxed); }
void note_present() noexcept { g_presents.fetch_add(1, std::memory_order_relaxed); }
bool changed() noexcept {
  const bool now = in_use();
  return g_usedLast.exchange(now, std::memory_order_relaxed) != now;
}
} // namespace aurora::screen::vrr
