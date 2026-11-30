#pragma once
// render1-vk3: THE FRAME's TAIL on AURORA_BACKEND=vk (main 11-25: vk3 owns it). What aurora.cpp's Dawn tail does after the frame's
// passes, here on Vulkan: the swap chain's image acquired; the frame's finished picture (lib/vk/frame.hpp, vk2 / vk5's) put on it
// by the present blit (fitted as screen::calculate_present_viewport fits it), everything over it drawn (draw_over: the preparing ring, lib/vk/ring.cpp), HDR10's
// PQ encode pass, the submit (vk::submit), gfx::g_beforePresent, the present, and the counts a present makes (gfx::after_present,
// gfx::note_presented, vrr::note_present). Presentation only: nothing the game reads.
//
// The window: the device is made with the window's surface (make_window_device, at the backend's device's first use). Before the
// backend's first finished picture the window is presented black (the UI over it). EVERY FRAME runs every per-frame present hook
// once, shown or not (no window, a GPU that cannot present to it, a minimised window, a refused present): g_beforePresent,
// after_present, note_shown, note_presented, vrr::note_present (main 11-25, the menu stall of vk5's v5h).
#include "device.hpp"
#include "output.hpp"

struct SDL_Window;

namespace aurora::vk::tail {
// The backend's device with the window's surface (open_loader done by the caller): make_instance with the surface's extensions,
// the surface from `window` (the host's own window `hostWindow` when there is one), make_device(gpu, instance, surface).
// No window: a headless device (Dev::swapchain false).
Dev make_window_device(int gpu, SDL_Window* window, void* hostWindow);

// The one draw over the picture (render1-vk39's ring.cpp installs it: the preparing ring; once vk4's imgui_vk, main 11-25): recorded into
// the frame's command buffer between the present blit and the HDR pass, into `target`
// (COLOR_ATTACHMENT_OPTIMAL, the window's pixels; its own rendering pass, loadOp LOAD).
using DrawOver = void (*)(VkCommandBuffer cmd, const output::Target& target, void* user);
void set_draw_over(DrawOver draw, void* user) noexcept;

// (render1-vk8, vk6's ask for aurora_present_picture_in_window; any thread) the last presented frame's picture in the window's target:
// `rect` x, y, width, height in that target's pixels (the present blit's fit: the picture's aspect kept, centred), `surface` the
// target's width and height. False before the first picture. No Vulkan types: aurora_overlay.cpp declares it as it is
bool picture_rect(int32_t rect[4], uint32_t surface[2]) noexcept;

// The render worker, at the frame's end (in place of Dawn's tail): `between` a picture between (high refresh's redraw) or a true
// frame. Returns whether a frame reached the window's present (its hooks run either way).
// (render1-vk8) high refresh (lib/vk/pace.hpp): g_beforePresent before every present (the host's hold of a picture between to its
// refresh), in a VSync mode the present before waited on the screen first (present wait), the frame's GPU-done times for the host.
bool present_frame(bool between);

// (the window's pixels, vsync, VRR, the CRT's FIFO and HDR are read at each frame: window::get_window_size, gpu.cpp
// vsync_enabled, vrr::in_use, crt::wanted, hdr::on with its paper white and peak)
void shutdown() noexcept;
} // namespace aurora::vk::tail
