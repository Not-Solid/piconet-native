// SPDX-License-Identifier: MPL-2.0 AND MIT
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
// THE RENDERER's WINDOW (render1-vk43, step 2d of the Aurora removal: ours, in place of Aurora's window.cpp). One SDL window that is
// NEVER SHOWN: the Vulkan surface's when the host gives no window of its own (a test's hidden run, AURORA_TEST_SIZE), else only the
// display it stands on (the pace's refresh, HDR's and VRR's questions) while the host's window is the surface (screen::host_window).
// And SDL's EVENT PUMP, on Aurora's thread, between two frames (poll): the host loads SDL through this library and reads its pads
// and keys itself, through SDL's event watch, and on Linux its window's events reach it ONLY because this pump runs. Asked
// resizes and surface refreshes (any thread) are taken at the next poll, never in the middle of a frame.
#include <cstdint>

struct SDL_Window;

namespace aurora::window {
struct Size {
  uint32_t width = 0, height = 0;                      // the window in points (the host's window's pixels once it gave them)
  uint32_t fb_width = 0, fb_height = 0;                // the content frame buffer: the render scale's, the host's, or fitted
  uint32_t native_fb_width = 0, native_fb_height = 0;  // the surface's pixels: the swap chain's size
  float scale = 0.f;                                   // the display's scale
};

// SDL's video and events, the hidden window of this size (at least 640 x 480) and title (nobody sees it: the screen saver's inhibit
// name too); false (said) when SDL or the window could not be made
bool start(const char* title, uint32_t width, uint32_t height) noexcept;
// Aurora's thread, between two frames: every event SDL has pumped (the host's included), the asked resizes and surface refreshes
// taken; true once a close was asked (SDL's quit, or a close of this window)
bool poll() noexcept;
// the pump's events by class said, the window and SDL gone
void stop() noexcept;

SDL_Window* get_sdl_window() noexcept;
Size get_window_size() noexcept;
bool is_presentable() noexcept;  // a window to present to
// (any thread) taken at the next poll
void request_frame_buffer_resize() noexcept;
void request_surface_refresh() noexcept;  // screen::refresh_surface: MSAA, HDR, the motion target, the scene's format
void set_frame_buffer_scale(float scale) noexcept;
void set_frame_buffer_aspect_fit(bool fit) noexcept;
// The host's window and the content frame buffer in it (aurora_present's follow_window)
void set_host_size(int width, int height, int frame_buffer_width, int frame_buffer_height) noexcept;
} // namespace aurora::window
