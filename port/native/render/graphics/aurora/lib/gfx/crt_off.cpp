// gfx/crt_off.cpp: CRT simulation OFF on every OS (render1-b8b, 2026-11-24). The CRT beam simulator (gfx/crt.cpp, its shader inside
// it) presents through its own Direct3D 12 queue and swap chain; the renderer runs on Vulkan only (the owner, 2026-11-24), so crt.cpp
// is out of the build, its source kept until CRT simulation on Vulkan reuses its beam logic and shader. Every call of crt.hpp answers
// "off" here: state() NotOnVulkan (the native program's Options row is greyed: "CRT simulation is not available here"), never wanted
// nor running, no window taken, no source texture. One line says why, the first time the host's setting asks for it.
#include "crt.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace aurora::gfx::crt {
namespace {
std::atomic<bool> g_asked{false};
bool g_host = false;
} // namespace

void ask(bool on) noexcept { g_asked.store(on, std::memory_order_relaxed); }
bool asked() noexcept { return g_asked.load(std::memory_order_relaxed); }
bool host() noexcept { return g_host; }
int state() noexcept { return NotOnVulkan; }
bool wanted() noexcept { return false; }
bool running() noexcept { return false; }
double screen_hz() noexcept { return 0.0; }
double frames_per_hz() noexcept { return 0.0; }
double gain() noexcept { return 0.0; }
bool in_hdr() noexcept { return false; }
bool hdr_set_aside() noexcept { return false; }
std::uint64_t refreshes() noexcept { return 0; }
bool window_taken() noexcept { return false; }

bool update(bool) noexcept {
  static bool read = false;
  if (!read) {
    read = true;
    const char* word = std::getenv("AURORA_CRT");
    g_host = word != nullptr && word[0] != '\0';
    if (g_host)
      g_asked.store(word[0] == '1', std::memory_order_relaxed);
  }
  static bool said = false;
  if (!said && g_host && asked()) {
    said = true;
    std::fprintf(stderr, "[crt] CRT simulation asked, stays off: the Vulkan renderer has no CRT pass yet (the owner 11-26: \"not necessary "
                         "yet\"; gfx/crt.cpp's Direct3D 12 beam parked out of the build): the window presented without it\n");
  }
  return false;
}

gpu::Texture source(std::uint32_t, std::uint32_t, gpu::TextureFormat) noexcept { return {}; }
void published() noexcept {}
bool take_window(std::uint32_t, std::uint32_t, gpu::TextureFormat) noexcept { return false; }
void give_back_window() noexcept {}
void shutdown() noexcept {}
} // namespace aurora::gfx::crt
