#pragma once
// render1-vk3: THE WINDOW AND ITS PRESENT on Vulkan directly (AURORA_BACKEND=vk; owner 11-25 "drop Dawn"). What webgpu/gpu.cpp's
// surface, configure_surface, select_present_mode and refresh_surface do on Dawn, and the HDR10 swap chain our patched Dawn made
// with its toggle (webgpu/hdr.cpp pick): here a VkSurfaceKHR and a VkSwapchainKHR of our own.
//
// Who owns what: the device (instance, physical device, queue, the submits and their lock) is render1-vk2's; this part takes its
// Dev (lib/vk/device.hpp) and puts a picture on the window. The frame's own submit waits on Frame::acquired and signals
// Frame::rendered; present() waits on that.
//
// The order at the start (the queue must be able to present to the window, so the surface comes before the device), on
// render1-vk2's device API (lib/vk/device.hpp):
//   1. vk::open_loader(); vk::make_instance(swapchain::instance_extensions());
//   2. swapchain::make_surface() from the window (the host's own window when there is one, as dawn/BackendBinding.cpp: else SDL's);
//   3. vk::make_device(gpu, instance, surface): a queue that presents to it, the swap chain's extensions where listed;
//   4. swapchain::start(), then each frame acquire() ... the frame's submit (vk::submit: waits Frame::acquired, signals
//      Frame::rendered) ... present() (vk::present: the one queue lock).
//
// The present mode (pick_mode, the same choice as gpu.cpp select_present_mode): the CRT beam simulator's FIFO; VRR in use:
// IMMEDIATE (FIFO with AURORA_VRR_PRESENT=fifo); vsync: FIFO_RELAXED where offered, else FIFO; no vsync: MAILBOX, else
// IMMEDIATE, else FIFO. AURORA_VK_PRESENT_MODE=fifo|relaxed|mailbox|immediate (a test) forces one where offered. A change of
// mode is made at the next present with no re-creation where swapchain maintenance 1 allows it, else the swap chain is made again.
// HDR: HDR10 (A2B10G10R10 in HDR10_ST2084, VK_EXT_hdr_metadata) where the surface offers it, SDR (B8G8R8A8 / R8G8B8A8 UNORM in
// SRGB_NONLINEAR) otherwise. The swap chain's image count: 3, within the surface's range.
#include <cstdint>
#include <vector>

#include "device.hpp"

struct SDL_Window;

namespace aurora::vk::swapchain {
// (1) the surface's instance extensions this platform has, of those the loader lists (win32; xlib and wayland): make_instance's
// `wanted` (it adds the colour-space and surface-capability ones itself)
std::vector<const char*> instance_extensions();
// (2) the window's surface: `hostWindow` (an HWND, or an X window's id on SDL's display connection) when the host has its own,
// else the SDL window's. VK_NULL_HANDLE: none could be made (said on stderr).
VkSurfaceKHR make_surface(const Instance& instance, SDL_Window* window, void* hostWindow);

// What the host wants of the present (any thread; taken at the next acquire)
struct Want {
  bool vsync = true;
  bool vrr = false;      // VRR in use (screen/vrr.hpp in_use: asked, usable, under the screen's top)
  bool vrrFifo = false;  // AURORA_VRR_PRESENT=fifo
  bool crt = false;      // the CRT beam simulator wants every refresh in turn: FIFO whatever vsync says
  bool hdr = false;      // HDR10 where offered (the host's HDR setting, the display in HDR mode)
};
// (4) the swap chain made at this size (the window's pixels) on vk2's device (made with this surface); false: the surface could
// not be had (said)
bool start(const Dev& device, uint32_t width, uint32_t height, const Want& want);
void want(const Want& want);
void resize(uint32_t width, uint32_t height);  // the window's new pixels: the swap chain made again at the next acquire

struct Frame {
  VkImage image = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkColorSpaceKHR space = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
  VkExtent2D extent{};
  uint32_t index = 0;
  VkSemaphore acquired = VK_NULL_HANDLE;  // the frame's submit waits on it (COLOR_ATTACHMENT_OUTPUT | ALL_TRANSFER)
  VkSemaphore rendered = VK_NULL_HANDLE;  // the frame's submit signals it; present() waits on it (one per swap chain image)
  bool hdr10 = false;  // the image is HDR10 (the output pass encodes PQ)
  bool readable = false;  // (amd-0731) made with TRANSFER_SRC (the surface offers it): the black-screen probe may read it
  uint64_t presentId = 0;  // (VK_KHR_present_id) this present's number, for wait_shown
  // the image's layout is UNDEFINED at acquire (its old contents are not kept); the frame leaves it PRESENT_SRC_KHR
};
// The next image to draw. False: none now (a zero-sized or minimised window, the surface lost): draw nothing to the window.
bool acquire(Frame& frame);
// Presents the frame's image. OUT_OF_DATE / SUBOPTIMAL make the swap chain again at the next acquire (nothing is lost here).
VkResult present(Frame& frame);
// VK_KHR_present_wait: waits until present `id` is on the screen (or timeoutNs). False: no present wait, or timed out.
bool wait_shown(uint64_t id, uint64_t timeoutNs);

// What it is now
const Dev& device() noexcept;  // (the device start() was given)
VkPresentModeKHR mode() noexcept;
const char* mode_name(VkPresentModeKHR mode) noexcept;
bool hdr10_offered() noexcept;
bool hdr10_on() noexcept;
VkExtent2D extent() noexcept;
uint64_t made_count() noexcept;  // swap chains made (the first one and every re-creation)
// HDR10's metadata (Rec. 2020, D65, the peak, MaxCLL = the peak, MaxFALL = the paper white): given to the swap chain now and
// after each re-creation, when VK_EXT_hdr_metadata is on and the swap chain is HDR10
void hdr_metadata(float peakNits, float paperNits);

// The swap chain, its semaphores and the surface let go (the device's work done first)
void stop();
} // namespace aurora::vk::swapchain
