// (amd-3) THE SAFE LEVEL: how cautiously this GPU's pipelines are made (Dev::level), and THE WAY OUT for a driver that draws the
// game black (AMD's Windows driver on RX 6000 cards, 0.7.0 to 0.7.31: every call succeeds, the game's picture is black; AMD's own
// open driver, AMDVLK, draws our whole pipelines right: amd-3 STATE).
//   level 0: four graphics pipeline libraries a pipeline and a link-time-optimised link (the normal way)
//   level 1: every pipeline made WHOLE (no library, no link; the libraries' extensions not enabled)
//   level 2: whole, and the colour blend's enable and equation (with them dual-source blending) STATIC in every pipeline, a
//            pipeline a (text, targets, blend): the yuzu precedent (EDS3 blend enable / equation on AMD's driver) and XGL's rule
//            (dual-source blending decided at the pipeline's making from the static blend); the write mask stays dynamic
//   (kTop: the highest level built; a higher one asked is taken as kTop)
// The level of a start, in this order:
//   1. the start word AURORA_VK_LEVEL=N (forced; at least 1 on a device without libraries);
//   2. AURORA_VK_PIPELINES=whole (1) or =libraries (0, where the device has libraries); AURORA_VK_TRY's nolib (1);
//   3. else the BASE: 1 on a device without libraries (VK_EXT_graphics_pipeline_library); 1 on AMD's proprietary driver (THE
//      VENDOR RULE, main's call 2026-12-02: every Radeon on Windows that reported was black with libraries; the libraries' link is
//      where 0.7.0/0.7.1 crashed in amdvlk64.dll; AURORA_VK_TRY=asamd takes this rule too); else 0; raised to the level REMEMBERED
//      for this GPU and driver version (the renderer's data folder's vk_safe_level.txt: "vendor:device driverVersion LEVEL name").
// THE CLIMB (frame_tail.cpp's black-screen probe at the cover's lift and 5 s later, safe_probe): both pictures ALL BLACK -> the
// level one higher than this start's is remembered (never lowered by itself) and said; at kTop it is said and nothing changes.
// AURORA_TEST_PROBE_BLACK=1 (a test): the two probes taken as black.
#include "device.hpp"
#include "vk.hpp"

#include "../core.hpp"
#include "../io.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace aurora::vk {
namespace {
constexpr int kTop = 2;  // (amd-3) the highest level built
std::filesystem::path level_file() {
  const char* dir = core::config().dataDir;
  if (dir == nullptr || *dir == 0)
    return {};
  return io::fs_path_from_string(dir) / "vk_safe_level.txt";
}
std::string gpu_id(uint32_t vendor, uint32_t device, uint32_t driver) {
  char b[64];
  std::snprintf(b, sizeof b, "%04x:%04x %u", vendor, device, driver);
  return b;
}
// the remembered level of `id` (-1: none), at most kTop
int remembered(const std::string& id) {
  const std::filesystem::path f = level_file();
  if (f.empty())
    return -1;
  std::ifstream in(f);
  int level = -1;
  for (std::string l; std::getline(in, l);)
    if (l.rfind(id, 0) == 0 && l.size() > id.size() && l[id.size()] == ' ')
      level = std::max(level, std::atoi(l.c_str() + id.size() + 1));
  return std::min(level, kTop);
}
std::mutex g_lock;
std::string g_id, g_name;
int g_level = 0;
bool g_liftBlack = false, g_done = false;
}  // namespace

int safe_level(const VkPhysicalDeviceProperties& p, VkDriverId driver, bool hasLibraries, std::string* why) noexcept {
  const auto say = [why](const std::string& s) {
    if (why != nullptr)
      *why = s;
  };
  const std::string id = gpu_id(p.vendorID, p.deviceID, p.driverVersion);
  const int least = hasLibraries ? 0 : 1;
  int level = 0;
  const char* forced = std::getenv("AURORA_VK_LEVEL");
  const char* w = std::getenv("AURORA_VK_PIPELINES");
  if (forced != nullptr && *forced != 0) {
    level = std::clamp(std::atoi(forced), least, kTop);
    say("the start word AURORA_VK_LEVEL=" + std::string(forced) +
        (std::atoi(forced) != level ? " (taken as " + std::to_string(level) + ")" : ""));
  } else if (w != nullptr && std::strcmp(w, "whole") == 0) {
    level = 1, say("the start word AURORA_VK_PIPELINES=whole");
  } else if (w != nullptr && std::strcmp(w, "libraries") == 0) {
    level = least, say(least == 0 ? "the start word AURORA_VK_PIPELINES=libraries" : "the device has no graphics pipeline libraries");
  } else if (vk_try("nolib")) {
    level = 1, say("AURORA_VK_TRY nolib");
  } else {
    std::string base = "the normal way";
    if (!hasLibraries) {
      level = 1, base = "the device has no graphics pipeline libraries";
    } else if (driver == VK_DRIVER_ID_AMD_PROPRIETARY || vk_try("asamd")) {
      level = 1;
      base = std::string("THE VENDOR RULE: AMD's proprietary driver") + (driver != VK_DRIVER_ID_AMD_PROPRIETARY ? " (AURORA_VK_TRY asamd)" : "");
    }
    const int r = remembered(id);
    if (r > level) {
      level = r;
      say("REMEMBERED for this GPU and driver (" + id + " level " + std::to_string(r) + " in " + level_file().string() +
          "): a start one level lower showed a black picture");
    } else {
      say(base + (r >= 0 ? " (remembered level " + std::to_string(r) + ")" : ""));
    }
  }
  if (why != nullptr) {  // (the device made: kept for safe_probe)
    std::lock_guard lock{g_lock};
    g_id = id, g_name = p.deviceName, g_level = level;
  }
  return level;
}

int safe_level_now() noexcept {
  std::lock_guard lock{g_lock};
  return g_level;
}

void safe_probe(bool lift, bool pictureBlack) noexcept {
  static const bool testBlack = std::getenv("AURORA_TEST_PROBE_BLACK") != nullptr && std::getenv("AURORA_TEST_PROBE_BLACK")[0] == '1';
  pictureBlack = pictureBlack || testBlack;
  std::lock_guard lock{g_lock};
  if (g_done)
    return;
  if (lift) {
    g_liftBlack = pictureBlack;
    return;
  }
  g_done = true;  // (the 5 s probe: decided once)
  if (!g_liftBlack || !pictureBlack)
    return;
  if (g_level >= kTop) {
    std::fprintf(stderr, "[vk-probe] THE PICTURE IS BLACK at the cover's lift and 5 s later AT THE TOP SAFE LEVEL %d (%s, %s): no "
                 "safer way is built; nothing changed\n", g_level, g_name.c_str(), g_id.c_str());
    return;
  }
  const int next = g_level + 1;
  const std::filesystem::path f = level_file();
  std::string what = f.empty() ? "NOT remembered (no data folder)" : "already remembered";
  if (!f.empty() && remembered(g_id) < next) {
    std::ofstream out(f, std::ios::app);
    out << g_id << " " << next << " " << g_name << "\n";
    if (out)
      what = "level " + std::to_string(next) + " remembered in " + f.string();
    else
      what = "NOT remembered (" + f.string() + " not written)";
  }
  std::fprintf(stderr, "[vk-probe] THE PICTURE IS BLACK at the cover's lift and 5 s later at safe level %d (%s, %s): %s; the next start "
               "takes safe level %d (start the game again)\n", g_level, g_name.c_str(), g_id.c_str(), what.c_str(), next);
}
}  // namespace aurora::vk
