// vk_present_test (render1-vk3; tests/vk_present/CMakeLists.txt says what and why). A TEST PROGRAM ONLY.
// A hidden window (never shown, never focused, no audio), the window's swap chain through lib/vk/present.cpp, and a moving test
// pattern drawn into a float picture of the game's size (640x480) and put on the swap chain by lib/vk/output.cpp, phase by phase:
//   fifo relaxed mailbox immediate   that present mode (AURORA_VK_PRESENT_MODE), where the surface offers it
//   vsync novsync                    the game's own choice from the vsync setting (swapchain::Want)
//   resize                           the window made 1920x1080 then back, the swap chain made again
//   hdr                              HDR10 asked (A2B10G10R10 in ST.2084 where offered; the pattern's patches up to 4x paper white)
// Each phase: its frames, wall time, presents a second, and the gaps between presents (p50 / p99 / max, ms; "shown" from
// VK_KHR_present_wait where the device has it: when each picture reached the screen). The display's own rate is printed first.
// Usage: vk_present_test [--seconds S] [--phases a,b,c] [--gpu N] [--width W --height H]
#include "vk/output.hpp"
#include "vk/present.hpp"
#include "vk/present_fns.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace aurora::vk;

namespace {
double now_ms() { return static_cast<double>(SDL_GetTicksNS()) / 1e6; }

struct Stats {
  std::vector<double> gaps, shownGaps;
  double began = 0, ended = 0;
  int frames = 0, skipped = 0;
};
double pct(std::vector<double> v, double p) {
  if (v.empty())
    return 0;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, static_cast<size_t>(p * static_cast<double>(v.size() - 1) + 0.5))];
}

// the moving pattern into the float picture (one rendering pass of clears): a grey field, colour patches, a white bar running
// across once a second (its motion shows a dropped or doubled picture), and in HDR patches at 1, 2 and 4x paper white
void draw_pattern(VkCommandBuffer cmd, const Img& pic, VkExtent2D extent, double t, bool hdr) {
  const auto vkCmdClearAttachments = swapchain::fns().vkCmdClearAttachments;
  VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  att.imageView = pic.v;
  att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  att.clearValue.color = {{0.18f, 0.18f, 0.2f, 1.f}};
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, extent};
  ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &att;
  vkCmdBeginRendering(cmd, &ri);
  const uint32_t w = extent.width, h = extent.height;
  const auto rect = [&](int x, int y, int rw, int rh, float r, float g, float b) {
    VkClearAttachment c{VK_IMAGE_ASPECT_COLOR_BIT, 0, {}};
    c.clearValue.color = {{r, g, b, 1.f}};
    const VkClearRect cr{{{x, y}, {static_cast<uint32_t>(rw), static_cast<uint32_t>(rh)}}, 0, 1};
    vkCmdClearAttachments(cmd, 1, &c, 1, &cr);
  };
  const float cols[6][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}};
  for (int i = 0; i < 6; ++i)
    rect(32 + i * 96, 40, 80, 80, cols[i][0], cols[i][1], cols[i][2]);
  // (in the float picture the values are the 8-bit surface's: above 1.0 is above paper white, HDR only)
  const float lv[3] = {1.f, 2.f, 4.f};
  for (int i = 0; i < 3; ++i)
    rect(32 + i * 192, 300, 160, 120, hdr ? lv[i] : 1.f, hdr ? lv[i] : 1.f, hdr ? lv[i] : 1.f);
  const double phase = std::fmod(t / 1000.0, 1.0);
  rect(static_cast<int>(phase * (w - 24)), 150, 24, 130, 1.f, 1.f, 1.f);
  (void)h;
  vkCmdEndRendering(cmd);
}
} // namespace

int main(int argc, char** argv) {
  double seconds = 2.0;
  std::string phases = "vsync,fifo,relaxed,mailbox,immediate,novsync,resize,hdr";
  int gpu = -1;
  int winW = 0, winH = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--seconds" && i + 1 < argc)
      seconds = std::atof(argv[++i]);
    else if (a == "--phases" && i + 1 < argc)
      phases = argv[++i];
    else if (a == "--gpu" && i + 1 < argc)
      gpu = std::atoi(argv[++i]);
    else if (a == "--width" && i + 1 < argc)
      winW = std::atoi(argv[++i]);
    else if (a == "--height" && i + 1 < argc)
      winH = std::atoi(argv[++i]);
  }
  // THE WINDOW: hidden for its whole life (never shown, so never focused or on top), no audio or input subsystems
  SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "vk_present_test: SDL_Init: %s\n", SDL_GetError());
    return 2;
  }
  const SDL_DisplayID display = SDL_GetPrimaryDisplay();
  const SDL_DisplayMode* dm = SDL_GetCurrentDisplayMode(display);
  const double displayHz = dm != nullptr ? dm->refresh_rate : 0.0;
  if (winW <= 0 || winH <= 0)
    winW = dm != nullptr ? dm->w : 1280, winH = dm != nullptr ? dm->h : 720;
  std::printf("vk_present_test: video %s, display %u: %dx%d at %.3f Hz; window %dx%d (hidden)\n", SDL_GetCurrentVideoDriver(), display,
              dm != nullptr ? dm->w : 0, dm != nullptr ? dm->h : 0, displayHz, winW, winH);
  SDL_Window* window = SDL_CreateWindow("vk_present_test (hidden)", winW, winH, SDL_WINDOW_HIDDEN);
  if (window == nullptr) {
    std::fprintf(stderr, "vk_present_test: SDL_CreateWindow: %s\n", SDL_GetError());
    return 2;
  }
  // THE DEVICE: render1-vk2's (lib/vk/device.hpp), in the order present.hpp gives
  if (!open_loader()) {
    std::fprintf(stderr, "vk_present_test: no Vulkan loader\n");
    return 2;
  }
  const std::vector<const char*> iexts = swapchain::instance_extensions();
  const Instance inst = make_instance(iexts);
  std::string il;
  for (auto e : iexts)
    il += std::string(il.empty() ? "" : " ") + e;
  std::printf("vk_present_test: instance: %s; colour spaces %d, surface caps 2 %d, surface maintenance 1 %d\n", il.c_str(),
              inst.colorspace, inst.surfaceCaps2, inst.surfaceMaintenance1);
  const VkSurfaceKHR surface = swapchain::make_surface(inst, window, nullptr);
  if (surface == VK_NULL_HANDLE)
    return 4;
  const Dev dev = make_device(gpu, inst.inst, surface);
  std::printf("vk_present_test: device %s: swapchain %d hdr metadata %d present id %d wait %d maintenance 1 %d\n", dev.props.deviceName,
              dev.swapchain, dev.hdrMetadata, dev.presentId, dev.presentWait, dev.swapchainMaintenance1);
  int pw = 0, ph = 0;
  SDL_GetWindowSizeInPixels(window, &pw, &ph);
  swapchain::Want want;
  // NOT SHOWN (a window the GPU cannot present to: Xvfb has no DRI3): every frame drawn as for the window into images of the
  // swap chain's formats (B8G8R8A8 SDR, A2B10G10R10 for HDR10's PQ pass), timed by its fence, nothing presented
  const bool shown = swapchain::start(dev, static_cast<uint32_t>(pw), static_cast<uint32_t>(ph), want);
  Img unshownSdr{}, unshownHdr{};
  const VkExtent2D unshownSize{static_cast<uint32_t>(pw), static_cast<uint32_t>(ph)};
  if (!shown) {
    std::printf("vk_present_test: NOT SHOWN: no swap chain on this window; the frames are drawn into images of its size\n");
    unshownSdr = image(dev, VK_FORMAT_B8G8R8A8_UNORM, unshownSize.width, unshownSize.height, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                       VK_IMAGE_ASPECT_COLOR_BIT);
    unshownHdr = image(dev, VK_FORMAT_A2B10G10R10_UNORM_PACK32, unshownSize.width, unshownSize.height,
                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  }
  bool unshownHdrOn = false;
  if (!output::start())
    return 7;

  // two frames in flight, each its Commands (pool + fence); the game's picture: 640x480 float, its values as an 8-bit surface
  // holds them (one a frame in flight)
  constexpr int InFlight = 2;
  Commands cmds[InFlight];
  Img pics[InFlight];
  const VkExtent2D picSize{640, 480};
  for (int i = 0; i < InFlight; ++i) {
    cmds[i] = make_commands(dev);
    pics[i] = image(dev, VK_FORMAT_R16G16B16A16_SFLOAT, picSize.width, picSize.height,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  }
  bool used[InFlight]{};

  int slot = 0;
  uint64_t shownWaitFor = 0;
  double lastShown = 0;
  const auto run_phase = [&](const char* name, double secs, bool hdr) {
    Stats s;
    s.began = now_ms();
    double last = 0;
    lastShown = 0;
    while (now_ms() - s.began < secs * 1000.0) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) {
      }
      if (used[slot])
        fence_wait(dev, cmds[slot]);
      swapchain::Frame f;
      if (!shown) {
        unshownHdrOn = want.hdr;
        const Img& u = want.hdr ? unshownHdr : unshownSdr;
        f.image = u.i, f.view = u.v, f.extent = unshownSize, f.hdr10 = want.hdr;
        f.format = want.hdr ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_B8G8R8A8_UNORM;
      } else if (!swapchain::acquire(f)) {
        ++s.skipped;
        SDL_Delay(1);
        continue;
      }
      VkCommandBuffer cmd = begin(dev, cmds[slot]);
      output::barrier(cmd, pics[slot].i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
      draw_pattern(cmd, pics[slot], picSize, now_ms(), hdr && f.hdr10);
      output::barrier(cmd, pics[slot].i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
      const output::Target t = output::begin(cmd, f);
      // (4:3 in the middle, as calculate_present_viewport fits the game's picture)
      uint32_t rw = t.extent.width, rh = t.extent.width * 3 / 4;
      if (rh > t.extent.height)
        rh = t.extent.height, rw = t.extent.height * 4 / 3;
      const VkRect2D r{{static_cast<int32_t>((t.extent.width - rw) / 2), static_cast<int32_t>((t.extent.height - rh) / 2)}, {rw, rh}};
      output::draw_picture(cmd, t, pics[slot].v, r, true);
      output::finish(cmd, f, 200.f, 1000.f);
      VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
      wait.semaphore = f.acquired, wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
      VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
      signal.semaphore = f.rendered, signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
      if (!shown) {
        submit(dev, cmds[slot], cmd, {}, {}, true);  // (waited: the frame's GPU time is the gap)
        used[slot] = true;
        const double t1 = now_ms();
        if (last != 0)
          s.gaps.push_back(t1 - last);
        last = t1;
        ++s.frames;
        slot = (slot + 1) % InFlight;
        continue;
      }
      submit(dev, cmds[slot], cmd, {wait}, {signal}, false);
      used[slot] = true;
      const VkResult pr = swapchain::present(f);
      if (pr != VK_SUCCESS && pr != VK_SUBOPTIMAL_KHR && pr != VK_ERROR_OUT_OF_DATE_KHR)
        std::fprintf(stderr, "vk_present_test: present %d\n", static_cast<int>(pr));
      const double t1 = now_ms();
      if (last != 0)
        s.gaps.push_back(t1 - last);
      last = t1;
      // when each picture reached the screen: the one two presents back waited for (two stay queued)
      if (shownWaitFor != 0 && swapchain::wait_shown(shownWaitFor, 100'000'000ull)) {
        const double ts = now_ms();
        if (lastShown != 0)
          s.shownGaps.push_back(ts - lastShown);
        lastShown = ts;
      }
      shownWaitFor = f.presentId > 1 ? f.presentId - 1 : 0;
      ++s.frames;
      slot = (slot + 1) % InFlight;
    }
    s.ended = now_ms();
    const double wall = (s.ended - s.began) / 1000.0;
    std::printf("vk_present_test: PHASE %-9s %s %ux%u %s%s: %d frames in %.2f s = %.1f a second; gaps p50 %.3f p99 %.3f max %.3f ms",
                name, shown ? swapchain::mode_name(swapchain::mode()) : "NOT-SHOWN", shown ? swapchain::extent().width : unshownSize.width,
                shown ? swapchain::extent().height : unshownSize.height, (shown ? swapchain::hdr10_on() : unshownHdrOn) ? "HDR10" : "SDR", "", s.frames, wall, s.frames / wall, pct(s.gaps, 0.5), pct(s.gaps, 0.99),
                pct(s.gaps, 1.0));
    if (!s.shownGaps.empty())
      std::printf("; shown p50 %.3f p99 %.3f max %.3f ms (%.1f a second)", pct(s.shownGaps, 0.5), pct(s.shownGaps, 0.99),
                  pct(s.shownGaps, 1.0), 1000.0 / pct(s.shownGaps, 0.5));
    if (s.skipped != 0)
      std::printf("; %d acquires gave nothing", s.skipped);
    std::printf("; swap chains made %llu\n", static_cast<unsigned long long>(swapchain::made_count()));
    std::fflush(stdout);
  };
  const auto set_mode = [&](const char* m, bool vsync, bool hdr) {
    SDL_setenv_unsafe("AURORA_VK_PRESENT_MODE", m, 1);
    want.vsync = vsync, want.hdr = hdr;
    swapchain::want(want);
  };
  size_t at = 0;
  while (at <= phases.size()) {
    const size_t comma = phases.find(',', at);
    const std::string p = phases.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
    at = comma == std::string::npos ? phases.size() + 1 : comma + 1;
    if (p.empty())
      continue;
    if (p == "vsync" || p == "novsync")
      set_mode("", p == "vsync", false), run_phase(p.c_str(), seconds, false);
    else if (p == "fifo" || p == "relaxed" || p == "mailbox" || p == "immediate")
      set_mode(p.c_str(), true, false), run_phase(p.c_str(), seconds, false);
    else if (p == "resize") {
      set_mode("", true, false);
      SDL_SetWindowSize(window, 1920, 1080);
      SDL_SyncWindow(window);
      SDL_GetWindowSizeInPixels(window, &pw, &ph);
      swapchain::resize(static_cast<uint32_t>(pw), static_cast<uint32_t>(ph));
      run_phase("resize-a", seconds / 2, false);
      SDL_SetWindowSize(window, winW, winH);
      SDL_SyncWindow(window);
      SDL_GetWindowSizeInPixels(window, &pw, &ph);
      swapchain::resize(static_cast<uint32_t>(pw), static_cast<uint32_t>(ph));
      run_phase("resize-b", seconds / 2, false);
    } else if (p == "hdr") {
      if (!swapchain::hdr10_offered())
        std::printf("vk_present_test: PHASE hdr: the surface offers no HDR10: the swap chain stays SDR\n");
      swapchain::hdr_metadata(1000.f, 200.f);
      set_mode("", true, true), run_phase("hdr", seconds, true);
      set_mode("", true, false), run_phase("hdr-off", seconds / 2, false);
    } else
      std::printf("vk_present_test: unknown phase %s\n", p.c_str());
  }
  device_wait_idle(dev);
  for (auto& p : pics)
    destroy(dev, p);
  output::stop();
  if (!shown) {
    destroy(dev, unshownSdr);
    destroy(dev, unshownHdr);
  }
  swapchain::stop();
  SDL_DestroyWindow(window);
  SDL_Quit();
  std::printf("vk_present_test: done\n");
  return 0;
}
