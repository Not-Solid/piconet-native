// SPDX-License-Identifier: MPL-2.0 AND MIT
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// THE RENDERER's CORE (core.hpp says what it is; render1-vk43, in place of Aurora's aurora.cpp)
#include "core.hpp"

#include "fzr/batch.hpp"  // (the preparing screen's ring: prepare_whole)
#include "fzr/geom.hpp"
#include "fzr/kit.hpp"
#include "gfx/texture.hpp"
#include "gx/recomp.hpp"
#include "fzr/stagecpu.hpp"
#include "gfx/efb_readback.hpp"
#include "gfx/frame.hpp"
#include "gfx/pipeline_cache.hpp"  // (ms_since_process_start)
#include "gfx/recording.hpp"
#include "gfx/render_worker.hpp"
#include "gfx/stagelog.hpp"
#include "gfx/stall.hpp"
#include "gx/fifo.hpp"
#include "gx/redraw.hpp"
#include "gx/sload.hpp"
#include "gx/texture.hpp"
#include "logging.hpp"
#include "screen/screen.hpp"
#include "thread.hpp"
#include "vk/ring.hpp"
#include "vk/vk.hpp"  // (amd-072: pipelines_refused)
#include "window.hpp"

#include <aurora/gfx.hpp>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace aurora::vk::tail {  // (lib/vk/frame_tail.hpp: declared here, aurora_core has no Vulkan headers)
bool present_frame(bool between);
void shutdown() noexcept;
}  // namespace aurora::vk::tail
namespace aurora::gx::mblur_vk {  // (lib/gx/mblur_vk.hpp: the motion blur on the vk frame's WorldDrawn hook)
void attach() noexcept;
void detach() noexcept;
}  // namespace aurora::gx::mblur_vk

namespace aurora::core {
namespace {
constexpr Module Log{"aurora"};

Config g_config;
std::string g_name, g_dataDir;  // (g_config's texts)
bool g_up = false, g_frameOpen = false, g_closed = false;
window::Size g_frameSize{};  // (the window as the frame began: the preparing ring's)

// AURORA_START_TIMES=1 (a measuring switch): the process's milliseconds at each part of the start
void mark(const char* what) noexcept {
  static const bool on = [] { const char* v = std::getenv("AURORA_START_TIMES"); return v != nullptr && v[0] == '1'; }();
  if (on)
    std::fprintf(stderr, "[aurora] start: %s, %.0f ms after the process started\n", what, gfx::ms_since_process_start());
}

bool begin_frame() noexcept {
  if (!window::is_presentable())
    return false;
  g_frameSize = window::get_window_size();
  return gfx::begin_frame();
}

// THE PREPARING SCREEN (nogx10, the owner 2026-11-22: every shader prepared up front behind ONE preparing screen; the UI speaks in
// drawn states, no words): while the start's cover holds (gfx::veiled_now) under fzr's up-front preparation (always), one
// thin ring at the picture's centre: its track faint, its arc the pipelines made of those asked so far, clockwise from the top.
// Made here as a look (vk::ring::Look) and drawn over the frame's picture by the ring's own pass (lib/vk/ring.cpp, render1-vk39);
// nothing else is added to the cover.
// (nogxD2, THE FADE-IN: the owner 2026-11-23, "the start is a bit abrupt, maybe an extremely quick fade in?") at the lift the cover
// does not cut to the picture: for kFadeMs the cover's black and its ring are drawn over the picture and fade out, ease-out on the
// design language's curve cubic-bezier(.2,.8,.2,1). The first picture after the lift is the cover itself at full (no blank frame
// in between), the last the picture alone.
constexpr float kFadeMs = 180.f;
float ease_out(float x) noexcept {  // cubic-bezier(.2,.8,.2,1): y at x (t found by a few Newton steps on the x polynomial)
  constexpr float x1 = .2f, y1 = .8f, x2 = .2f, y2 = 1.f;
  const auto bx = [&](float t) { return 3 * (1 - t) * (1 - t) * t * x1 + 3 * (1 - t) * t * t * x2 + t * t * t; };
  const auto dbx = [&](float t) { return 3 * (1 - t) * (1 - t) * x1 + 6 * (1 - t) * t * (x2 - x1) + 3 * t * t * (1 - x2); };
  x = std::clamp(x, 0.f, 1.f);
  float t = x;
  for (int i = 0; i < 8; ++i) {
    const float d = dbx(t);
    if (std::fabs(d) < 1e-5f)
      break;
    t = std::clamp(t - (bx(t) - x) / d, 0.f, 1.f);
  }
  return 3 * (1 - t) * (1 - t) * t * y1 + 3 * (1 - t) * t * t * y2 + t * t * t;
}
vk::ring::Look preparing_ring() noexcept {
  vk::ring::Look look;
  using Clock = std::chrono::steady_clock;
  static bool covered = false, fadeSaid = false;
  static Clock::time_point lift{};
  static float shown = 0.f;  // (nogxD2, ONE BAR: the fill drawn, never back; from 0 again at a new cover: render1 step 3 P5 part 2)
  static float said = -1.f;
  constexpr float fadeMs = kFadeMs;
  float alpha = 1.f;
  if (gfx::veiled_now()) {
    if (!covered)  // (a new cover: THE LAYOUT COVER of an Options change, fzr batch.hpp; the start's begins at 0 anyway)
      shown = 0.f, said = -1.f;
    covered = true, lift = {};
  } else {
    if (!covered)
      return look;
    const auto now = Clock::now();
    if (lift == Clock::time_point{}) {
      lift = now;
      std::fprintf(stderr, "[fzr-core] THE FADE-IN: the cover lifted: its picture fades out over %.0f ms, %.0f ms after the process started\n",
                   fadeMs, gfx::ms_since_process_start());
    }
    const float ms = std::chrono::duration<float, std::milli>(now - lift).count();
    if (ms >= fadeMs) {
      covered = false;
      if (!fadeSaid)
        fadeSaid = true, std::fprintf(stderr, "[fzr-core] THE FADE-IN: over, %.0f ms after the lift\n", ms);
      return look;
    }
    alpha = 1.f - ease_out(ms / fadeMs);
    if (gfx::stagelog::on() || std::getenv("AURORA_PREPARE_FADE_LOG") != nullptr)
      std::fprintf(stderr, "[fzr-core] THE FADE-IN: a picture %.1f ms after the lift, the cover at %.3f\n", ms, alpha);
  }
  if (std::min(g_frameSize.width, g_frameSize.height) == 0)  // (no window to draw into)
    return look;
  // (nogxD2, ONE BAR) the whole first start in one fill: made of the whole (fzr::prepare_whole: the layouts still to come counted),
  // drawn monotone and eased toward it, full once nothing is left
  uint64_t made = 0, whole = 0;
  fzr::prepare_whole(made, whole);
  const float target = whole != 0 ? std::min(1.f, static_cast<float>(made) / static_cast<float>(whole)) : 0.f;
  if (alpha < 1.f || target >= 1.f)
    shown = 1.f;
  else if (target > shown)
    shown = std::min(target, shown + std::max(0.002f, (target - shown) * 0.2f));
  // AURORA_RING_FILL=F (a test, render1-vk39, 0 to 1): the fill drawn while the cover holds, whatever is made (the ring's pictures
  // before and after a change compared at one fill: vk/frame_tail.cpp AURORA_TAIL_SHOT)
  static const float testFill = [] {
    const char* v = std::getenv("AURORA_RING_FILL");
    return v != nullptr && v[0] != '\0' ? std::clamp(static_cast<float>(std::atof(v)), 0.f, 1.f) : -1.f;
  }();
  if (testFill >= 0.f && alpha >= 1.f)
    shown = testFill;
  if (shown >= said + 0.1f || (shown >= 1.f && said < 1.f))
    said = shown, std::fprintf(stderr, "[fzr-core] ONE BAR: the ring at %.0f%% (%llu made of %llu, the whole estimated), %.0f ms after the process "
                                       "started\n", shown * 100.f, (unsigned long long)made, (unsigned long long)whole, gfx::ms_since_process_start());
  // the ring as the window stood when the frame began: its track faint, its fill, the cover's black over the picture while it
  // fades, (nogxG, the owner 2026-11-23: "just a 'Preparing graphics' text on top of the ring") the words in the menu's font
  // centred under it; this screen alone has words (lib/vk/ring.cpp draws them)
  look.on = true;
  look.width = static_cast<float>(g_frameSize.width), look.height = static_cast<float>(g_frameSize.height);
  look.scaleX = g_frameSize.width > 0 ? static_cast<float>(g_frameSize.native_fb_width) / static_cast<float>(g_frameSize.width) : 1.0f;
  look.scaleY = g_frameSize.height > 0 ? static_cast<float>(g_frameSize.native_fb_height) / static_cast<float>(g_frameSize.height) : 1.0f;
  look.alpha = alpha, look.fill = shown;
  return look;
}

// (render1-vk167, what-made-it-run.md 15) THE CUT CHECK, at each cut (GX_AURORA_RAM_BASE: gx recomp ram_moves), one line over the cut's
// frame of this thread and the two after it: the textures converted in them (target 0: the coming race's were made while it waited,
// its model files told behind, app_races.c / sim_rules_geom.c), the model files decoded in them, what was made ahead since the last
// cut, and Aurora's longest frame across the cut (the cut's three frames before and its three; its drain/decode part). FAILURE: more
// than kCutTextures textures or kCutBytes converted in the cut's frames. And A LONG FRAME (its drain/decode over 8 ms) in its parts,
// wherever it is: the textures made (converted, their images, their uploads queued), the texels hashed, the model files decoded
// (parsed; their kits: programs, texture binds, bakes, the meshes' uploads gathered) and the kits' rebinds (200 lines a run at most)
constexpr uint64_t kCutTextures = 8, kCutBytes = 1u << 20;
void cut_line(double drainMs) noexcept {
  struct Was {
    gfx::MadeClock made;
    gx::texture::HashClock hash;
    double loadMs = 0, rebindMs = 0, parseMs = 0, kitMs = 0;
    uint64_t loads = 0;
    fzr::kit::MakeClock make;
  };
  static Was was;
  static uint64_t frame = 0, moves = 0, said = 0, cutAt = 0;
  static auto last = std::chrono::steady_clock::now();
  static double recent[3][2] = {};  // (the last three frames: their period, their drain)
  struct Window {
    uint64_t textures = 0, bytes = 0, files = 0;
    double decodeMs = 0, longest = 0, longestDrain = 0;
  };
  static Window ahead, cut;
  const auto t = std::chrono::steady_clock::now();
  const double period = std::chrono::duration<double, std::milli>(t - last).count();
  last = t;
  ++frame;
  const fzr::geom::Stats gs = fzr::geom::stats();
  const Was now{gfx::made_clock(), gx::texture::hash_clock(), gs.loadMs, fzr::kit::rebind_ms(), gs.parseMs, gs.kitMs, gs.loads,
                fzr::kit::make_clock()};
  const uint64_t madeN = now.made.n - was.made.n, madeBytes = now.made.bytes - was.made.bytes, files = now.loads - was.loads;
  const double decodeMs = now.loadMs - was.loadMs;
  if (const uint64_t m = gx::recomp::ram_moves(); m != moves) {
    moves = m, cutAt = frame, cut = Window{};
    for (const auto& r : recent)
      cut.longest = std::max(cut.longest, r[0]), cut.longestDrain = std::max(cut.longestDrain, r[1]);
  }
  Window& w = cutAt != 0 && frame - cutAt < 3 ? cut : ahead;
  w.textures += madeN, w.bytes += madeBytes, w.files += files, w.decodeMs += decodeMs;
  w.longest = std::max(w.longest, period), w.longestDrain = std::max(w.longestDrain, drainMs);
  if (cutAt != 0 && frame - cutAt >= 3 && frame - cutAt < 6)
    cut.longest = std::max(cut.longest, period), cut.longestDrain = std::max(cut.longestDrain, drainMs);
  if (cutAt != 0 && frame - cutAt == 5) {
    const bool fail = cut.textures > kCutTextures || cut.bytes > kCutBytes;
    std::fprintf(stderr, "[cut] (render1-vk167) THE CUT CHECK %s: the cut at this thread's frame %llu: in its frame and the two after it "
                 "textures converted %llu (%.1f MiB; the bound %llu or %.1f MiB), model files decoded %llu in %.1f ms; made ahead since the last "
                 "cut: textures %llu (%.1f MiB), model files %llu in %.1f ms (its longest frame %.1f ms); Aurora's longest frame across the cut "
                 "%.1f ms (its drain/decode %.1f ms)\n",
                 fail ? "FAILURE" : "PASS", static_cast<unsigned long long>(cutAt), static_cast<unsigned long long>(cut.textures),
                 cut.bytes / 1048576.0, static_cast<unsigned long long>(kCutTextures), kCutBytes / 1048576.0,
                 static_cast<unsigned long long>(cut.files), cut.decodeMs, static_cast<unsigned long long>(ahead.textures),
                 ahead.bytes / 1048576.0, static_cast<unsigned long long>(ahead.files), ahead.decodeMs, ahead.longest, cut.longest,
                 cut.longestDrain);
    ahead = Window{};
  }
  for (int i = 2; i > 0; --i)
    recent[i][0] = recent[i - 1][0], recent[i][1] = recent[i - 1][1];
  recent[0][0] = period, recent[0][1] = drainMs;
  if (drainMs > 8.0 && said < 200) {
    ++said;
    const double ms = 1e-6;
    std::fprintf(stderr, "[cut] (render1-vk167) a long frame of this thread, %llu: drain/decode %.1f ms; textures made %llu (%.1f MiB) in "
                 "%.1f ms (converted %.1f, images %.1f, uploads queued %.1f); texels hashed %llu (%.1f MiB) in %.1f ms; model files decoded "
                 "%llu in %.1f ms (parsed %.1f; kits %.1f: programs %.1f, texture binds %.1f, bakes %.1f, mesh uploads %.1f); kit rebinds "
                 "%.1f ms\n",
                 static_cast<unsigned long long>(frame), drainMs, static_cast<unsigned long long>(madeN), madeBytes / 1048576.0,
                 (now.made.convertNs - was.made.convertNs + now.made.imageNs - was.made.imageNs + now.made.uploadNs - was.made.uploadNs) * ms,
                 (now.made.convertNs - was.made.convertNs) * ms, (now.made.imageNs - was.made.imageNs) * ms,
                 (now.made.uploadNs - was.made.uploadNs) * ms, static_cast<unsigned long long>(now.hash.n - was.hash.n),
                 (now.hash.bytes - was.hash.bytes) / 1048576.0, (now.hash.ns - was.hash.ns) * ms, static_cast<unsigned long long>(files),
                 decodeMs, now.parseMs - was.parseMs, now.kitMs - was.kitMs, now.make.programMs - was.make.programMs,
                 now.make.texMs - was.make.texMs, now.make.bakeMs - was.make.bakeMs, now.make.meshMs - was.make.meshMs,
                 now.rebindMs - was.rebindMs);
  }
  was = now;
}

// THE FRAME's END: the stream drained, the frame finished, its tail handed to the render worker (lib/vk/frame_tail.cpp: the picture,
// the draw over, the colour filter, HDR, the submit, g_beforePresent, the present and the counts a present makes)
void end_frame() noexcept {
  const auto drain0 = std::chrono::steady_clock::now();
  { gfx::stagelog::Scope t{"drain"}; gx::fifo::drain(); }
  cut_line(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - drain0).count());
  gfx::stall::mark(gfx::stall::Drained);
  if (gfx::g_afterDrain != nullptr)
    gfx::g_afterDrain();
  gx::fifo::end_frame();
  gx::texture::end_frame();
  { gfx::stagelog::Scope t{"finish"}; gfx::finish(); }
  gfx::stall::mark(gfx::stall::Finished);
  fzr::stagecpu::frame_end();  // (nogxT, AURORA_STAGE_CPU: the blocks' turn and the table)
  const vk::ring::Look ring = preparing_ring();
  gfx::end_frame([ring](std::vector<gfx::AfterSubmitCallback> afterSubmitCallbacks) {
    const bool between = gfx::g_drawingBetween;
    {
      gfx::stagelog::Scope readbackTime{"ef_readback"};
      gfx::efb_readback::after_submit();
    }
    vk::ring::set(ring);  // (the tail's one draw over draws it)
    vk::tail::present_frame(between);
    vk::ring::set({});
    for (auto& callback : afterSubmitCallbacks)
      if (callback)
        callback();
    if (!between)
      gfx::stall::g_workerFrame.fetch_add(1, std::memory_order_relaxed);  // (the stall line: true frames the worker has ended)
  });
  gfx::stall::mark(gfx::stall::Handed);
}
} // namespace

const Config& config() noexcept { return g_config; }
bool closed() noexcept { return g_closed; }

const char* unmet_requirement() noexcept { return vk::unmet_requirement(); }
const char* pipelines_refused() noexcept { return vk::pipelines_refused(); }
const char* device_failure(int* lost) noexcept { return vk::device_failure(lost); }  // (lost-1)

bool start(const Config& config) noexcept {
  g_config = config;
  g_name = config.name != nullptr ? config.name : "Piconet Aurora";
  if (config.dataDir != nullptr && config.dataDir[0] != '\0') {
    g_dataDir = config.dataDir;
  } else if (char* pref = SDL_GetPrefPath(nullptr, g_name.c_str()); pref != nullptr) {
    g_dataDir = pref;
    SDL_free(pref);
  }
  g_config.name = g_name.c_str(), g_config.dataDir = g_dataDir.c_str();
  g_config.msaa = std::max<uint32_t>(g_config.msaa, 1);
  if (g_config.anisotropy == 0)
    g_config.anisotropy = 16;
  mark("begun");
#ifdef _WIN32
  // (render1-b8, Vulkan on Windows) AMD's old switchable-graphics Vulkan layer (VK_LAYER_AMD_switchable_graphics, older
  // Adrenalin drivers on AMD iGPU + NVIDIA laptops) breaks the device list (vkEnumeratePhysicalDevices INCOMPLETE): a 0.5.4
  // player's every game closed at its start (2026-11-03). Off for this process before anything loads the Vulkan loader,
  // unless the player set it themselves.
  if (std::getenv("DISABLE_LAYER_AMD_SWITCHABLE_GRAPHICS_1") == nullptr)
    _putenv_s("DISABLE_LAYER_AMD_SWITCHABLE_GRAPHICS_1", "1");
#endif
  if (!window::start(g_config.name, g_config.width, g_config.height))
    return false;
  mark("SDL's video up");
  // (the Vulkan device is made at its first use, with the window's surface: lib/vk/vk.cpp start)
  if (!screen::initialize()) {
    Log.error("Error initializing the renderer's targets");
    return false;  // (SDL left up: it is the host's too)
  }
  mark("the window and the renderer's targets made");
  // (this thread's name, read by the thread tools and thread.cpp raise_picture_threads; on the cores that share a cache)
  thread::set_current({.name = "Main thread", .affinity = thread::Affinity::SharedCache});
  gfx::initialize();
  mark("gfx up");
  gx::redraw::start();
  const auto size = window::get_window_size();
  Log.info("Using framebuffer size {}x{} scale {}", size.fb_width, size.fb_height, size.scale);
  // (render1-vk96) the backend's device, made here at its first use: one the GPU or driver cannot make (a requirement it lacks,
  // vk::unmet_requirement()) fails the start, its reason handed on (unmet_requirement below, the host's message)
  if (!vk::ring::device_made()) {
    Log.error("The renderer's device was not made: {}", vk::unmet_requirement() != nullptr ? vk::unmet_requirement() : "(no reason)");
    return false;
  }
  vk::ring::start();       // (render1-vk39: the preparing ring's pass, its pipelines made before anything else is)
  gx::mblur_vk::attach();  // (render1-vk4: the frame's WorldDrawn hook)
  gx::sload::attach();     // (render1-vk22: the scene load's task run and its pipelines made ahead)
  g_up = true;
  g_closed = window::poll();
  g_frameOpen = !g_closed && begin_frame();
  return true;
}

void next_frame() noexcept {
  if (!g_up)
    return;
  if (g_frameOpen) {
    end_frame();
    g_frameOpen = false;
  }
  g_closed |= window::poll();
  gfx::stall::mark(gfx::stall::Polled);
  if (!g_closed) {
    g_frameOpen = begin_frame();
    gfx::stall::mark(gfx::stall::Begun);
  }
}

void stop() noexcept {
  if (!g_up)
    return;
  if (g_frameOpen) {
    end_frame();
    g_frameOpen = false;
  }
  // Each part's time goes to the log in one line: a stop that takes long says where (2026-11-04: 9-11 s after a long practice).
  using Clock = std::chrono::steady_clock;
  auto at = Clock::now();
  const auto lap = [&at] {
    const auto now = Clock::now();
    const double ms = std::chrono::duration<double, std::milli>(now - at).count();
    at = now;
    return ms;
  };
  gx::fifo::shutdown();
  const double stream = lap();
  gfx::render_worker::synchronize();
  const double worker = lap();
  vk::ring::stop();
  const double overlays = lap();
  gfx::shutdown();
  const double drawing = lap();
  gx::mblur_vk::detach();
  vk::tail::shutdown();  // (the window's swap chain, before the devices go)
  screen::shutdown();
  const double device = lap();
  window::stop();
  const double window_ms = lap();
  std::fprintf(stderr, "[aurora] shutdown: %.0f ms: stream %.0f, render worker %.0f, overlays %.0f, drawing %.0f, device %.0f, window %.0f\n",
               stream + worker + overlays + drawing + device + window_ms, stream, worker, overlays, drawing, device, window_ms);
  g_up = false;
}
} // namespace aurora::core

// The presents that reached the surface, any kind (lib/gfx/frame.hpp; aurora_present_shown: the driver's alive event)
namespace aurora::gfx {
namespace {
std::atomic<unsigned long long> g_shownCount{0};
}  // namespace
void note_shown() noexcept { g_shownCount.fetch_add(1, std::memory_order_relaxed); }
unsigned long long shown_count() noexcept { return g_shownCount.load(std::memory_order_relaxed); }
}  // namespace aurora::gfx
