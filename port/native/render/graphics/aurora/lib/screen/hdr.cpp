#include "../gx/rt_parked.hpp"  // (ray tracing parked: was rt_rays.hpp)
#include "hdr.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "screen.hpp"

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
void* host_window() noexcept;  // (gpu.cpp) the host's own window (aurora_present's)
}
namespace aurora::screen::hdr {
namespace {
constexpr float ScrgbWhiteNits = 80.f;  // scRGB's definition
// Used only if the display doesn't report them: tuned, not measured
constexpr float PaperNitsIfUnknown = 200.f;
constexpr float PeakNitsIfUnknown = 1000.f;


std::atomic<bool> g_on{false};

// The host's own setting (AURORA_HDR at the start): the window's display as it is now, watched while running
bool g_host = false;
bool g_askedAtStart = false;
bool g_canFloat = false;
bool g_fixedDisplay = false;  // a test's display (AURORA_HDR_TEST_SDR, AURORA_HDR_TEST_ON) or the ray set's own choice: not watched
std::atomic<bool> g_displayHdr{false};
std::atomic<float> g_displayPeak{0.f}, g_displayWhite{0.f};
// (on the heap, deleted only after its thread is joined: a process that ends without shutdown() runs no destructor of a running thread)
struct Watch {
  std::thread thread;
  std::mutex lock;
  std::condition_variable wake;
  bool end = false;  // (lock)
};
Watch* g_watch = nullptr;
void* g_hwnd = nullptr;   // the window's, read once on Aurora's thread (choose)

bool env_on(const char* name) {
  const char* v = std::getenv(name);
  return v != nullptr && v[0] == '1';
}
float env_float(const char* name, float otherwise) {
  const char* v = std::getenv(name);
  const float f = v != nullptr ? static_cast<float>(std::atof(v)) : 0.f;
  return f > 0.f ? f : otherwise;
}

struct Display {
  bool found = false;
  bool hdr = false;
  float peakNits = 0.f;
  float sdrWhiteNits = 0.f;
};

#ifdef _WIN32
// Windows's own "SDR content brightness" for this display, the level the desktop's white has
float sdr_white_nits(const wchar_t* gdiName) {
  UINT32 pathCount = 0, modeCount = 0;
  if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
    return 0.f;
  std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
  std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
  if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
    return 0.f;
  for (const auto& path : paths) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
    name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof name, path.sourceInfo.adapterId, path.sourceInfo.id};
    if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS || wcscmp(name.viewGdiDeviceName, gdiName) != 0)
      continue;
    DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
    white.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof white, path.targetInfo.adapterId, path.targetInfo.id};
    if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS)
      return static_cast<float>(white.SDRWhiteLevel) * ScrgbWhiteNits / 1000.f;
  }
  return 0.f;
}

// The window's display (every display printed with `say`: the start's lines)
Display window_display(bool say) {
  Display out;
  using Microsoft::WRL::ComPtr;
  ComPtr<IDXGIFactory1> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    return out;
  const HWND hwnd = static_cast<HWND>(g_hwnd);
  const HMONITOR monitor = hwnd != nullptr ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY) : nullptr;
  ComPtr<IDXGIAdapter1> adapter;
  for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
    ComPtr<IDXGIOutput> output;
    for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
      ComPtr<IDXGIOutput6> output6;
      DXGI_OUTPUT_DESC1 desc{};
      if (FAILED(output.As(&output6)) || FAILED(output6->GetDesc1(&desc)))
        continue;
      const bool hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
      const float white = sdr_white_nits(desc.DeviceName);
      const bool mine = desc.Monitor == monitor;
      if (say)
        std::fprintf(stderr, "[hdr] display %ls: HDR %s, peak %.0f nits, full frame %.0f nits, Windows SDR white %.0f nits%s\n", desc.DeviceName,
                     hdr ? "on" : "off", desc.MaxLuminance, desc.MaxFullFrameLuminance, white, mine ? " (the window's)" : "");
      if (mine)
        out = {true, hdr, desc.MaxLuminance, white};
    }
  }
  return out;
}
#else
// (no display query here: a surface that lists an HDR colour space is taken as a display in HDR mode, as gamescope's with HDR on;
// its peak and paper white are the fallbacks unless the environment says)
Display window_display(bool) { return {}; }
#endif

void take_display(const Display& d) {
  g_displayHdr.store(d.found && d.hdr, std::memory_order_relaxed);
  g_displayPeak.store(d.peakNits, std::memory_order_relaxed);
  g_displayWhite.store(d.sdrWhiteNits, std::memory_order_relaxed);
}
// The window's display asked again every 2 s (Windows's HDR switch, its SDR brightness, the window on another display); its own
// thread, since the question costs a DXGI factory and the presents never wait for one. Says each change.
void watch(Watch* w) {
  std::unique_lock lock{w->lock};
  while (!w->wake.wait_for(lock, std::chrono::seconds(2), [w] { return w->end; })) {
    lock.unlock();
    const Display d = window_display(false);
    if (d.found) {
      const bool was = g_displayHdr.load(std::memory_order_relaxed);
      const float white = g_displayWhite.load(std::memory_order_relaxed), peak = g_displayPeak.load(std::memory_order_relaxed);
      if (was != d.hdr || white != d.sdrWhiteNits || peak != d.peakNits)
        std::fprintf(stderr, "[hdr] the window's display now: HDR %s, peak %.0f nits, Windows SDR white %.0f nits\n", d.hdr ? "on" : "off",
                     d.peakNits, d.sdrWhiteNits);
      take_display(d);
    }
    lock.lock();
  }
}
// The paper white and the peak now: the environment's, else the display's, else the fallbacks
float paper_nits() {
  const float white = g_displayWhite.load(std::memory_order_relaxed);
  return env_float("AURORA_HDR_PAPER_NITS", white > 0.f ? white : PaperNitsIfUnknown);
}
float peak_nits() {
  const float peak = g_displayPeak.load(std::memory_order_relaxed);
  return env_float("AURORA_HDR_PEAK_NITS", peak > 0.f ? peak : PeakNitsIfUnknown);
}
const char* on_name() {
  return "HDR10 (the Vulkan swap chain's, where the surface offers it)";
}

} // namespace

float paper() noexcept { return paper_nits(); }
float peak() noexcept { return peak_nits(); }

bool hdr10() noexcept { return true; }

void choose() {
  g_on = false;
  const char* word = std::getenv("AURORA_HDR");
  g_host = word != nullptr && word[0] != '\0';
  g_askedAtStart = g_host && word[0] == '1';
  // Without the host's word: one of the ray set's switches (gx/rt_rays.hpp), chosen at the start with the rays shown then, and kept for
  // the run; the rays turned on later draw to the 8-bit surface as the plain picture does
  if (!g_host && !gx::rt::with_rays(env_on("AURORA_LOOK_HDR")))
    return;
  g_canFloat = true;  // (the Vulkan swap chain shows HDR10 where the surface offers it, else SDR: lib/vk/present.cpp)
#ifdef _WIN32
  // the window the surface presents to: the host's own when there is one (Aurora's SDL window is then a hidden one of its own on
  // the primary display, so its display is not the one the player sees: vrr.cpp the same), else the SDL window
  g_hwnd = host_window();
  if (g_hwnd == nullptr)
    if (SDL_Window* window = window::get_sdl_window())
      g_hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#endif
  Display display = window_display(true);
  const char* no = nullptr;
  if (env_on("AURORA_HDR_TEST_SDR")) {
    no = "a test (AURORA_HDR_TEST_SDR=1) says the display is not in HDR mode";
    display = {.found = true, .hdr = false};
    g_fixedDisplay = true;
  } else if (env_on("AURORA_HDR_TEST_ON")) {
    std::fprintf(stderr, "[hdr] a test (AURORA_HDR_TEST_ON=1): the display taken as one in HDR mode\n");
    display = {.found = true, .hdr = true, .peakNits = PeakNitsIfUnknown, .sdrWhiteNits = PaperNitsIfUnknown};
    g_fixedDisplay = true;
  } else if (!display.found)
    no = "the window's display not found";
  else if (!display.hdr)
    no = "the window's display is not in HDR mode";
  if (!g_canFloat)
    no = "the surface lists no HDR colour space (the pick: SDR)";  // (first: whatever the display, the picture cannot be HDR here)
  take_display(display);
  if (g_host) {
    // watched from here on: the picture goes HDR and back as the display and the host's setting say (aurora_present.cpp apply_hdr)
    if (!g_fixedDisplay && g_canFloat && g_watch == nullptr) {
      g_watch = new Watch;
      g_watch->thread = std::thread(watch, g_watch);
    }
    if (!g_askedAtStart) {
      std::fprintf(stderr, "[hdr] the host's HDR setting is off (AURORA_HDR=0): the picture is SDR%s%s\n", no != nullptr ? "; it could not be HDR now: " : "",
                   no != nullptr ? no : "");
      return;
    }
  } else {
    g_fixedDisplay = true;
  }
  if (no != nullptr) {
    std::fprintf(stderr, "[hdr] %s asked, picture stays SDR: %s\n", g_host ? "AURORA_HDR=1" : "AURORA_LOOK_HDR=1", no);
    return;
  }
  g_on = true;
  std::fprintf(stderr, "[hdr] on: %s, paper white %.0f nits, highlights to %.0f nits%s\n", on_name(), paper_nits(), peak_nits(),
               g_host || raw_picture() ? "" : "; no AURORA_LOOK_RAW=1, so only the blends' range above white to show");
}

bool on() noexcept { return g_on.load(std::memory_order_relaxed); }
bool host() noexcept { return g_host; }
bool asked_at_start() noexcept { return g_askedAtStart; }
int why_not() noexcept {
  if (!g_host)
    return -3;
  if (!g_canFloat)
    return -2;
  return g_displayHdr.load(std::memory_order_relaxed) ? 0 : -1;
}
void set(bool on) noexcept {
  if (!g_host || on == g_on.load(std::memory_order_relaxed))
    return;
  g_on = on;
  if (on)
    std::fprintf(stderr, "[hdr] on: %s, paper white %.0f nits, highlights to %.0f nits\n", on_name(), paper_nits(), peak_nits());
  else
    std::fprintf(stderr, "[hdr] off: the 8-bit surface\n");
}
bool capture() noexcept {
  static const bool on = env_on("AURORA_HDR_CAPTURE");
  return on && float_picture();
}
bool float_copy() noexcept { return on() || (float_picture() && (std::getenv("AURORA_LOOK_PEAKLOG") != nullptr || capture())); }

void shutdown() noexcept {
  if (g_watch != nullptr) {
    {
      std::lock_guard lock{g_watch->lock};
      g_watch->end = true;
    }
    g_watch->wake.notify_all();
    g_watch->thread.join();
    delete g_watch;
    g_watch = nullptr;
  }
}
} // namespace aurora::screen::hdr
