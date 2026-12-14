// SPDX-License-Identifier: MPL-2.0 AND MIT
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// THE RENDERER's WINDOW (window.hpp says what it is; render1-vk43, in place of Aurora's window.cpp)
#include "window.hpp"

#include "logging.hpp"
#include "dolphin/vi/vi_internal.hpp"
#include "screen/screen.hpp"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace aurora::window {
namespace {
constexpr Module Log{"aurora::window"};

SDL_Window* g_window = nullptr;
float g_frameBufferScale = 0.f;
// set_host_size: drawing into a host's window, whose size only the host knows (this window stays hidden and unused)
int g_hostWidth = 0, g_hostHeight = 0;
int g_frameBufferFixedWidth = 0, g_frameBufferFixedHeight = 0;
bool g_frameBufferAspectFit = false;
Size g_size;  // (the size the targets were last made at)
std::atomic<bool> g_resizeAsked{false}, g_refreshAsked{false};

// the pump's events by class, said once at the stop: what reached Aurora's thread (nothing here reads input: the host reads its pads
// itself, SDL's gamepad subsystem polled; the window's keys reach it through its event watch)
struct EventCount {
  unsigned long long keys = 0, text = 0, mouse = 0, touch = 0, padButtons = 0, padAxes = 0, padPlugs = 0, joystick = 0, window = 0,
                     other = 0;
} g_eventCount;
void count_event(const SDL_Event& e) noexcept {
  auto& n = g_eventCount;
  if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP)
    ++n.keys;
  else if (e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_TEXT_EDITING)
    ++n.text;
  else if (e.type >= SDL_EVENT_MOUSE_MOTION && e.type < SDL_EVENT_JOYSTICK_AXIS_MOTION)
    ++n.mouse;
  else if (e.type >= SDL_EVENT_FINGER_DOWN && e.type < SDL_EVENT_CLIPBOARD_UPDATE)
    ++n.touch;
  else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP)
    ++n.padButtons;
  else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION)
    ++n.padAxes;
  else if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED || e.type == SDL_EVENT_GAMEPAD_REMAPPED)
    ++n.padPlugs;
  else if (e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type < SDL_EVENT_GAMEPAD_AXIS_MOTION)
    ++n.joystick;
  else if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST)
    ++n.window;
  else
    ++n.other;
}

bool operator==(const Size& a, const Size& b) noexcept {
  return a.width == b.width && a.height == b.height && a.fb_width == b.fb_width && a.fb_height == b.fb_height &&
         a.native_fb_width == b.native_fb_width && a.native_fb_height == b.native_fb_height && a.scale == b.scale;
}

// the game's frame buffer at `scale`, widened or heightened to the window's shape
void scale_to_aspect(int& w, int& h, float scale, float aspect) noexcept {
  if (w <= 0 || h <= 0 || scale <= 0.f || aspect <= 0.f) {
    w = std::max(w, 1), h = std::max(h, 1);
    return;
  }
  const int baseW = std::max(1, static_cast<int>(std::lround(static_cast<float>(w) * scale)));
  const int baseH = std::max(1, static_cast<int>(std::lround(static_cast<float>(h) * scale)));
  if (aspect >= static_cast<float>(w) / static_cast<float>(h))
    w = std::max(1, static_cast<int>(std::lround(static_cast<float>(baseH) * aspect))), h = baseH;
  else
    w = baseW, h = std::max(1, static_cast<int>(std::lround(static_cast<float>(baseW) / aspect)));
}

// the largest frame buffer of the game's shape inside w x h
void fit_to_aspect(int& w, int& h, float aspect) noexcept {
  if (w <= 0 || h <= 0 || aspect <= 0.f) {
    w = std::max(w, 1), h = std::max(h, 1);
    return;
  }
  if (static_cast<float>(w) / static_cast<float>(h) > aspect)
    w = std::max(1, static_cast<int>(std::lround(static_cast<float>(h) * aspect)));
  else
    h = std::max(1, static_cast<int>(std::lround(static_cast<float>(w) / aspect)));
}

// the targets made again at the window's (or the host's) size, when it changed
void resize() noexcept {
  const Size size = get_window_size();
  if (size == g_size)
    return;
  if (size.scale != g_size.scale && g_size.scale > 0.f)
    Log.info("Display scale changed to {}", size.scale);
  g_size = size;
  const auto began = std::chrono::steady_clock::now();
  screen::resize_swapchain(size.fb_width, size.fb_height, size.native_fb_width, size.native_fb_height);
  if (g_hostWidth > 0) {
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - began;
    std::fprintf(stderr, "[aurora-present] window %ux%u, frame buffer %ux%u, %.1f ms to remake them\n", size.native_fb_width,
                 size.native_fb_height, size.fb_width, size.fb_height, took.count());
  }
}

bool ours(const SDL_Event& event) noexcept {
  const SDL_Window* w = SDL_GetWindowFromEvent(&event);
  return w == nullptr || w == g_window;
}
} // namespace

bool start(const char* title, uint32_t width, uint32_t height) noexcept {
  // (input's subsystems are the host's: opened here, their device-added events would be lost to this pump)
#if !defined(_WIN32) && !defined(__APPLE__)
  SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
#endif
  // (SDL's hints are the process's: the host's windows and pads take them too)
  SDL_SetHint(SDL_HINT_SCREENSAVER_INHIBIT_ACTIVITY_NAME, title);
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_GAMECUBE_RUMBLE_BRAKE, "1");
#ifdef __ANDROID__
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");  // (L-ANDROID.4: a tap is the left button, the menus' pointer)
#else
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");  // (touch and mouse as separate sources)
#endif
  SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
  if (!SDL_InitSubSystem(SDL_INIT_EVENTS | SDL_INIT_VIDEO)) {
    Log.error("Error initializing SDL: {}", SDL_GetError());
    return false;
  }
  if (!SDL_DisableScreenSaver())
    Log.error("Error disabling screensaver: {}", SDL_GetError());

  SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE;
  // The host sets this hint (gfx_aurora.c look_switches): even shown by mistake the window could take no focus and have no taskbar
  // button (WS_EX_NOACTIVATE, WS_EX_TOOLWINDOW)
  if (SDL_GetHintBoolean("AURORA_WINDOW_NEVER_ACTIVE", false))
    flags |= SDL_WINDOW_NOT_FOCUSABLE | SDL_WINDOW_UTILITY;
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
  // (at 0, 0: on the first display, whose refresh the pace and VRR read while the host gives no window)
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, 0);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, 0);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, std::max<uint32_t>(width, 640));
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, std::max<uint32_t>(height, 480));
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, flags);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_EXTERNAL_GRAPHICS_CONTEXT_BOOLEAN, true);  // (Vulkan's surface, no GL)
  g_window = SDL_CreateWindowWithProperties(props);
  SDL_DestroyProperties(props);
  if (g_window == nullptr) {
    Log.error("Failed to create window: {}", SDL_GetError());
    return false;
  }
  SDL_SetWindowMinimumSize(g_window, 640, 480);
  return true;
}

bool poll() noexcept {
  // A pad plugged in or out must never stall the picture (decision 41): one line at each add or remove with what SDL_PollEvent
  // (its pump: SDL's joystick update) and handling the event cost on this thread (the present thread), the longest
  // SDL_PollEvent of the last 2 s beside it. Two clock reads a call.
  static double pollMax2s = 0.0;
  static auto pollMaxAt = std::chrono::steady_clock::now();
  double pollMax = 0.0, handled = 0.0, gave = 0.0;
  int added = 0, gone = 0;
  bool quit = false;
  SDL_Event event;
  for (;;) {
    const auto t0 = std::chrono::steady_clock::now();
    const bool has = SDL_PollEvent(&event);
    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    pollMax = std::max(pollMax, ms);
    if (ms >= pollMax2s || t1 - pollMaxAt > std::chrono::seconds(2))
      pollMax2s = ms, pollMaxAt = t1;
    if (!has)
      break;
    count_event(event);
    switch (event.type) {
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      if (ours(event))
        resize();
      break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      quit |= ours(event);
      break;
    case SDL_EVENT_QUIT:
      quit = true;
      break;
    default:
      break;
    }
    const bool plug = event.type == SDL_EVENT_JOYSTICK_ADDED || event.type == SDL_EVENT_GAMEPAD_ADDED;
    const bool unplug = event.type == SDL_EVENT_JOYSTICK_REMOVED || event.type == SDL_EVENT_GAMEPAD_REMOVED;
    if (plug || unplug) {
      added += plug, gone += unplug;
      gave = std::max(gave, ms);
      handled += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
    }
  }
  if (added || gone)
    std::fprintf(stderr,
                 "[pad-time] present thread: %d pad event(s) added, %d removed (joystick and gamepad events each): the "
                 "SDL_PollEvent that gave one %.2f ms, the longest of this poll %.2f ms (of the last 2 s %.2f ms), "
                 "handling them %.2f ms\n",
                 added, gone, gave, pollMax, pollMax2s, handled);
  if (g_resizeAsked.exchange(false, std::memory_order_acq_rel))
    resize();
  if (g_refreshAsked.exchange(false, std::memory_order_acq_rel))
    screen::refresh_surface(false);
  return quit;
}

void stop() noexcept {
  const auto& n = g_eventCount;
  std::fprintf(stderr,
               "[aurora] the window pump's events, the run's: %llu key, %llu text, %llu mouse, %llu touch, %llu pad button, %llu pad "
               "axis, %llu pad plug, %llu joystick, %llu window, %llu other (none read for input: the host reads its own)\n",
               n.keys, n.text, n.mouse, n.touch, n.padButtons, n.padAxes, n.padPlugs, n.joystick, n.window, n.other);
  if (g_window != nullptr)
    SDL_DestroyWindow(g_window), g_window = nullptr;
  SDL_EnableScreenSaver();
  SDL_Quit();
}

SDL_Window* get_sdl_window() noexcept { return g_window; }
bool is_presentable() noexcept { return g_window != nullptr; }

Size get_window_size() noexcept {
  int width = 0, height = 0, nativeW = 0, nativeH = 0;
  if (!SDL_GetWindowSize(g_window, &width, &height) || !SDL_GetWindowSizeInPixels(g_window, &nativeW, &nativeH))
    Log.fatal("Failed to get window size: {}", SDL_GetError());
  if (g_hostWidth > 0 && g_hostHeight > 0)
    nativeW = width = g_hostWidth, nativeH = height = g_hostHeight;
  int fbW = nativeW, fbH = nativeH;
  if (g_frameBufferScale > 0.f) {
    const auto [baseW, baseH] = vi::configured_fb_size();
    const float aspect = static_cast<float>(fbW) / static_cast<float>(fbH);
    fbW = static_cast<int>(baseW), fbH = static_cast<int>(baseH);
    scale_to_aspect(fbW, fbH, g_frameBufferScale, aspect);
  }
  if (g_frameBufferFixedWidth > 0 && g_frameBufferFixedHeight > 0)
    fbW = g_frameBufferFixedWidth, fbH = g_frameBufferFixedHeight;
  if (g_frameBufferAspectFit) {
    const auto [baseW, baseH] = vi::configured_fb_size();
    if (baseW > 0 && baseH > 0)
      fit_to_aspect(fbW, fbH, static_cast<float>(baseW) / static_cast<float>(baseH));
  }
  return {
      .width = static_cast<uint32_t>(width),
      .height = static_cast<uint32_t>(height),
      .fb_width = static_cast<uint32_t>(fbW),
      .fb_height = static_cast<uint32_t>(fbH),
      .native_fb_width = static_cast<uint32_t>(nativeW),
      .native_fb_height = static_cast<uint32_t>(nativeH),
      .scale = SDL_GetWindowDisplayScale(g_window),
  };
}

void request_frame_buffer_resize() noexcept {
  if (g_window != nullptr)
    g_resizeAsked.store(true, std::memory_order_release);
}
void request_surface_refresh() noexcept { g_refreshAsked.store(true, std::memory_order_release); }

void set_frame_buffer_scale(float scale) noexcept {
  scale = std::max(scale, 0.f);
  if (g_frameBufferScale == scale)
    return;
  g_frameBufferScale = scale;
  request_frame_buffer_resize();
}

void set_frame_buffer_aspect_fit(bool fit) noexcept {
  if (g_frameBufferAspectFit == fit)
    return;
  g_frameBufferAspectFit = fit;
  request_frame_buffer_resize();
}

void set_host_size(int width, int height, int frame_buffer_width, int frame_buffer_height) noexcept {
  g_hostWidth = width, g_hostHeight = height;
  g_frameBufferFixedWidth = frame_buffer_width, g_frameBufferFixedHeight = frame_buffer_height;
  request_frame_buffer_resize();
}
} // namespace aurora::window
