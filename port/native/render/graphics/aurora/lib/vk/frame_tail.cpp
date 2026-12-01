// render1-vk3: the frame's tail on AURORA_BACKEND=vk (frame_tail.hpp says what and why).
#include "frame_tail.hpp"
#include "frame.hpp"
#include "gpu_passes.hpp"
#include "pace.hpp"
#include "present.hpp"
#include "ring.hpp"

#include "../fzr/gen.hpp"
#include "../fzr/geom.hpp"  // (render1-vk61: the baked vertices' formats)
#include "vk.hpp"  // (amd-072: vk_try)
#include "../gfx/crt.hpp"
#include "../gx/overlay_vk.hpp"
#include "../gfx/frame.hpp"
#include "../gfx/png_io.hpp"
#include "../screen/screen.hpp"
#include "../screen/hdr.hpp"
#include "../screen/vrr.hpp"
#include "../window.hpp"

#include <aurora/gfx.hpp>
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace aurora::screen {
bool vsync_enabled() noexcept;  // (gpu.cpp: the host's vsync setting)
}
namespace aurora::vk::tail {
namespace {
constexpr int InFlight = 2;  // (frames recorded ahead of the GPU: each its Commands; the swap chain's 3 images cover them)
Commands g_cmds[InFlight];
bool g_used[InFlight]{};
gpu_passes::Stamps* g_stamps[InFlight]{};  // (render1-vk24: AURORA_GPU_PASSES=1, the tail's GPU time; else none)
bool g_stampsMade = false;
int g_slot = 0;
bool g_started = false, g_failed = false;
DrawOver g_drawOver = nullptr;
void* g_drawUser = nullptr;
uint64_t g_presented = 0, g_blank = 0, g_unshown = 0;  // (pictures presented, black frames presented (no picture yet), not shown)
uint32_t g_width = 0, g_height = 0;  // (the window's pixels the swap chain was asked for)

// THE COLOUR FILTER (render1-vk4's overlay_vk::filter, the host's AURORA_COLOURBLIND), where Dawn's output applies it (aurora.cpp:
// the present and everything over it into the filter's own picture, then its pass into the output's target, before the HDR pass)
Img g_filterImg{};
VkFormat g_filterFormat = VK_FORMAT_UNDEFINED;
VkExtent2D g_filterExtent{};
output::Target filter_target(const Dev& d, const output::Target& t) {
  if (g_filterImg.i == VK_NULL_HANDLE || g_filterFormat != t.format || g_filterExtent.width != t.extent.width ||
      g_filterExtent.height != t.extent.height) {
    if (g_filterImg.i != VK_NULL_HANDLE) {
      // (a resize or HDR's change, rare: the device's work on it done; nothing is kept by its view: every pass's inputs are pushed)
      device_wait_idle(d);
      destroy(d, g_filterImg);
    }
    g_filterImg = image(d, t.format, t.extent.width, t.extent.height, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT);
    g_filterFormat = t.format, g_filterExtent = t.extent;
  }
  return {g_filterImg.i, g_filterImg.v, g_filterFormat, g_filterExtent};
}
vkpost::Use use_of(const output::Target& t) {
  vkpost::Use u;
  u.image = t.image, u.view = t.view, u.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, u.format = t.format;
  u.width = t.extent.width, u.height = t.extent.height;
  return u;
}

swapchain::Want want_now() {
  swapchain::Want w;
  // (the host's settings as gpu.cpp and hdr.cpp hold them today: vsync_enabled, hdr::on (the host's HDR with the display in HDR
  // mode; its pick reads the window's surface): they move here with Dawn's deletion)
  w.vsync = screen::vsync_enabled();
  w.vrr = screen::vrr::in_use();
  w.vrrFifo = screen::vrr::fifo();
  w.crt = gfx::crt::wanted();
  w.hdr = screen::hdr::on();
  return w;
}
bool same(const swapchain::Want& a, const swapchain::Want& b) {
  return a.vsync == b.vsync && a.vrr == b.vrr && a.vrrFifo == b.vrrFifo && a.crt == b.crt && a.hdr == b.hdr;
}
swapchain::Want g_last;

// (render1-vk8, vk6's ask: picture_rect) the last presented picture's place in the window's target, any thread: a sequence count
// odd while written (the reader tries again), the numbers apart
std::atomic<uint32_t> g_rectSeq{0};
std::atomic<int32_t> g_rect[4]{};
std::atomic<uint32_t> g_rectSurface[2]{};
void store_rect(const VkRect2D& r, VkExtent2D surface) {
  g_rectSeq.fetch_add(1, std::memory_order_acq_rel);  // (odd: being written)
  g_rect[0].store(r.offset.x, std::memory_order_relaxed), g_rect[1].store(r.offset.y, std::memory_order_relaxed);
  g_rect[2].store(static_cast<int32_t>(r.extent.width), std::memory_order_relaxed);
  g_rect[3].store(static_cast<int32_t>(r.extent.height), std::memory_order_relaxed);
  g_rectSurface[0].store(surface.width, std::memory_order_relaxed), g_rectSurface[1].store(surface.height, std::memory_order_relaxed);
  g_rectSeq.fetch_add(1, std::memory_order_release);  // (even: whole)
}

// AURORA_TAIL_SHOT=<file.png>@<N> (a test, render1-vk39: the preparing ring's pictures before and after its pass changed): the
// window's target at the N-th frame that reaches the swap chain, with everything drawn over the picture (the cover's ring and its
// words), written as a PNG once. An 8-bit target with no colour filter only; that frame waits on its GPU work. (The driver's shots
// are the display copy, taken before the tail: they never hold what is drawn over it)
struct TailShot {
  std::string path;
  uint64_t at = 0;
};
const TailShot& tail_shot() {
  static const TailShot shot = [] {
    TailShot t;
    const char* v = std::getenv("AURORA_TAIL_SHOT");
    const char* at = v != nullptr ? std::strrchr(v, '@') : nullptr;
    if (at != nullptr && at != v) {
      t.path.assign(v, at);
      t.at = std::strtoull(at + 1, nullptr, 10);
    }
    return t;
  }();
  return shot;
}
uint64_t g_acquired = 0;  // (frames that reached the swap chain)

// screen::calculate_present_viewport's fit (the picture's aspect kept, centred), here: it goes with Dawn
VkRect2D fit(VkExtent2D surface, VkExtent2D content) {
  if (surface.width == 0 || surface.height == 0 || content.width == 0 || content.height == 0)
    return {{0, 0}, surface};
  uint32_t w = surface.width;
  uint32_t h = std::min<uint32_t>(surface.height, std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(
                                                           static_cast<double>(w) * content.height / content.width))));
  if (h == surface.height)
    w = std::min<uint32_t>(surface.width, std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(
                                                       static_cast<double>(h) * content.width / content.height))));
  return {{static_cast<int32_t>((surface.width - w) / 2), static_cast<int32_t>((surface.height - h) / 2)}, {w, h}};
}

// the window's display's refresh (SDL's mode: every OS), the shown clock's prior (pace.hpp)
void read_display_hz() {
  SDL_Window* w = window::get_sdl_window();
  const SDL_DisplayMode* m = w != nullptr ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(w)) : nullptr;
  pace::display_hz(m != nullptr ? static_cast<double>(m->refresh_rate) : 0.0);
}

bool start() {
  const Dev& d = device();
  if (!d.swapchain) {
    std::fprintf(stderr, "[vk-tail] the backend's device has no swap chain (no window, or headless): frames drawn and counted, none shown\n");
    return false;
  }
  const auto size = window::get_window_size();
  g_last = want_now();
  g_width = size.native_fb_width, g_height = size.native_fb_height;
  if (!swapchain::start(d, g_width, g_height, g_last) || !output::start())
    return false;
  for (auto& c : g_cmds)
    c = make_commands(d);
  read_display_hz();
  return true;
}
} // namespace

namespace {
Dev made_device(int gpu, SDL_Window* window, void* hostWindow) {
  if (window == nullptr && hostWindow == nullptr)
    return make_device(gpu);
  const Instance inst = make_instance(swapchain::instance_extensions());
  const VkSurfaceKHR surface = swapchain::make_surface(inst, window, hostWindow);
  if (surface == VK_NULL_HANDLE)
    return make_device(gpu, inst.inst);  // (said by make_surface: no window to present to)
  return make_device(gpu, inst.inst, surface);
}
}  // namespace
Dev make_window_device(int gpu, SDL_Window* window, void* hostWindow) {
  Dev d = made_device(gpu, window, hostWindow);
  // (render1-vk38) THE ONE SWITCH AT THE DEVICE's START: the generated texts' forms (fzr/gen.hpp TextForms), before any text
  // (amd-072: AURORA_VK_TRY's nowave / nonu, experiments for a driver that refuses the game's pipelines: vk.hpp vk_try)
  const bool wave = d.waveFragment && !vk_try("nowave"), nonUniform = d.arrayNonUniform && !vk_try("nonu");
  fzr::gen::set_text_forms({.wave = wave, .nonUniform = nonUniform});
  std::fprintf(stderr, "[vk] text forms: the wave's record %d, non-uniform array index %d (sampled image arrays: dynamic indexing %d)\n",
               wave ? 1 : 0, nonUniform ? 1 : 0, d.arrayDynamic ? 1 : 0);
  // (render1-vk61) THE BAKED VERTICES' INTEGER INPUTS (fzr geom.hpp): fetched as SCALED where the device takes those formats for
  // vertex input (the value as a float, exactly), else baked as the f32 of the value (the same float), before any bake
  bool scaled = d.phys != VK_NULL_HANDLE;
  for (const VkFormat f : {VK_FORMAT_R8G8B8A8_USCALED, VK_FORMAT_R8G8B8A8_SSCALED, VK_FORMAT_R16G16_USCALED, VK_FORMAT_R16G16_SSCALED,
                           VK_FORMAT_R16G16B16A16_USCALED, VK_FORMAT_R16G16B16A16_SSCALED})
    if (scaled) {
      VkFormatProperties fp{};
      vkGetPhysicalDeviceFormatProperties(d.phys, f, &fp);
      scaled = (fp.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) != 0;
    }
  fzr::geom::set_scaled(scaled);
  std::fprintf(stderr, "[vk] baked vertices: integer components fetched as SCALED %d (else baked as floats)\n", scaled ? 1 : 0);
  return d;
}

void set_draw_over(DrawOver draw, void* user) noexcept { g_drawOver = draw, g_drawUser = user; }

bool picture_rect(int32_t rect[4], uint32_t surface[2]) noexcept {
  for (int tries = 0; tries < 64; ++tries) {
    const uint32_t a = g_rectSeq.load(std::memory_order_acquire);
    if (a == 0)
      return false;  // (no picture presented yet)
    if ((a & 1) != 0)
      continue;
    for (int i = 0; i < 4; ++i)
      rect[i] = g_rect[i].load(std::memory_order_relaxed);
    surface[0] = g_rectSurface[0].load(std::memory_order_relaxed), surface[1] = g_rectSurface[1].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (g_rectSeq.load(std::memory_order_relaxed) == a)
      return true;
  }
  return false;
}

// Every frame's present hooks, once, shown or not (main 11-25: a hidden or minimised window, or no picture yet, still runs every
// per-frame hook the Dawn tail's present ran: the pace's hold and its true / between counts, the pictures a second, VRR's
// presents, the driver's alive event (note_shown -> aurora_present_shown). v5h: none of them ran while the backend had no picture
// yet, and the menu stood ("0 pictures presented, 709 drawn and not shown"))
// (render1-vk8) g_beforePresent before EVERY present, a picture between's too, as Dawn's tail called it: the host's pace holds a
// picture between there to its own refresh (AURORA_PACE=1, high refresh's set) and takes a true frame's present time
void before_present(bool) {
  if (gfx::g_beforePresent != nullptr)
    gfx::g_beforePresent();
}
void after_present(bool between) {
  gfx::after_present();
  gfx::note_shown();
  gfx::note_presented(between);
  screen::vrr::note_present();
}

bool present_frame(bool between) {
  if (!g_started && !g_failed) {
    g_started = start();
    g_failed = !g_started;
  }
  const auto unshown = [between] {
    // (nothing to draw to: told and counted as a present is, so the pace, the pictures between and the driver go on)
    before_present(between);
    after_present(between);
    ++g_unshown;
    return false;
  };
  if (!g_started || !window::is_presentable())
    return unshown();
  if (const auto size = window::get_window_size(); size.native_fb_width != g_width || size.native_fb_height != g_height) {
    g_width = size.native_fb_width, g_height = size.native_fb_height;
    swapchain::resize(g_width, g_height);  // (the window's pixels changed: made again at this acquire)
    read_display_hz();  // (a move to another display comes with its own size change, mostly)
  }
  if (const swapchain::Want w = want_now(); !same(w, g_last)) {
    g_last = w;
    swapchain::want(w);  // (the present mode or the swap chain's colour space: made at this acquire)
  }
  const Dev& d = device();
  Commands& c = g_cmds[g_slot];
  if (g_used[g_slot])
    fence_wait(d, c);
  // (high refresh: in a VSync mode, the present before on the screen first, so this one shows at the next refresh: pace.hpp)
  pace::before_acquire(swapchain::mode());
  swapchain::Frame f;
  if (!swapchain::acquire(f))
    return unshown();  // (a minimised window, the surface lost: nothing to draw to)
  ++g_acquired;
  // (no finished picture yet, before the backend's first: the window black, the UI over it, presented as any frame)
  const FramePicture& pic = finished_picture();
  const bool picture = pic.img.i != VK_NULL_HANDLE;
  VkCommandBuffer cmd = begin(d, c);
  if (gpu_passes::on() && !g_stampsMade) {
    g_stampsMade = true;
    for (auto& st : g_stamps)
      st = gpu_passes::make(d, false);
  }
  gpu_passes::Stamps* st = g_stamps[g_slot];
  gpu_passes::begin(d, st, cmd);
  // (render1-vk79, D5) the picture's change to be read, and back after, each in one call with the output's own barrier
  const VkImageMemoryBarrier2 toRead = output::image_barrier(pic.img.i, pic.layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                                             VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                                                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
  const VkImageMemoryBarrier2 back = output::image_barrier(pic.img.i, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, pic.layout,
                                                           VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                                           VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
  // (the colour filter on: everything drawn into its own picture first, then filtered into the output's target)
  const bool filtered = gx::overlay_vk::filter_on();
  // (render1-vk79, D1) HDR10 with nothing drawn over the picture (no ring, no colour filter) and the picture the swap chain's size:
  // the PQ pass reads the picture itself (no float picture drawn first: one full-screen pass from the EFB to the screen)
  const bool pqDirect = f.hdr10 && picture && !filtered && !(g_drawOver != nullptr && ring::showing()) &&
                        pic.extent.width == f.extent.width && pic.extent.height == f.extent.height;
  const output::Target out = pqDirect ? output::Target{} : output::begin(cmd, f, picture ? &toRead : nullptr);
  output::Target t = out;
  if (pqDirect) {
    t.extent = f.extent;
  } else if (filtered) {
    t = filter_target(d, out);
    output::barrier(cmd, t.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
  }
  VkRect2D rect{};
  if (pqDirect)
    rect = {{0, 0}, f.extent};
  else if (picture)
    rect = fit(t.extent, pic.extent), output::draw_picture(cmd, t, pic.img.v, rect, true);
  else
    output::clear(cmd, t);
  if (!pqDirect)
    gpu_passes::mark(st, cmd, "tail", "the picture into the output");
  if (g_drawOver != nullptr && !pqDirect) {
    g_drawOver(cmd, t, g_drawUser);
    gpu_passes::mark(st, cmd, "tail", "the ring (the draw over)");
  }
  const TailShot& shot = tail_shot();
  Buf shotBuf{};
  const bool shoot = shot.at != 0 && g_acquired == shot.at && !filtered &&
                     (t.format == VK_FORMAT_B8G8R8A8_UNORM || t.format == VK_FORMAT_R8G8B8A8_UNORM);
  if (shoot) {
    shotBuf = host_buffer(d, static_cast<VkDeviceSize>(t.extent.width) * t.extent.height * 4);
    output::barrier(cmd, t.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy r{};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, r.imageExtent = {t.extent.width, t.extent.height, 1};
    vkCmdCopyImageToBuffer(cmd, t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shotBuf.b, 1, &r);
    output::barrier(cmd, t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
  } else if (shot.at != 0 && g_acquired == shot.at) {
    std::fprintf(stderr, "[vk-tail] AURORA_TAIL_SHOT: frame %llu not taken (format %d%s)\n", static_cast<unsigned long long>(g_acquired),
                 static_cast<int>(t.format), filtered ? ", the colour filter on" : "");
  }
  if (filtered && !gx::overlay_vk::filter(d, cmd, use_of(t), use_of(out))) {
    // (the filter's pipeline not made, or off since asked: the picture as it is)
    output::barrier(cmd, t.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    output::draw_picture(cmd, out, t.view, {{0, 0}, out.extent}, false);
  }
  const float paper = screen::hdr::paper(), peak = screen::hdr::peak();  // (the display's, watched: hdr.cpp)
  if (f.hdr10)
    swapchain::hdr_metadata(peak, paper);  // (given again only when either changed)
  output::finish(cmd, f, paper, peak, pqDirect ? pic.img.v : VK_NULL_HANDLE, pqDirect ? &toRead : nullptr, picture ? &back : nullptr);
  gpu_passes::mark(st, cmd, "tail", pqDirect ? "the output's end (PQ from the picture)" : filtered ? "colour filter + the output's end" : "the output's end");
  // (the picture left in the layout it was handed over in, with the present's barrier: the frame that made it may hand it again)
  VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
  wait.semaphore = f.acquired, wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
  signal.semaphore = f.rendered, signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
  submit(d, c, cmd, {wait}, {signal}, false);
  if (shoot) {
    fence_wait(d, c);
    const uint32_t w = t.extent.width, h = t.extent.height;
    std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
    std::memcpy(px.data(), shotBuf.p, px.size());
    if (t.format == VK_FORMAT_B8G8R8A8_UNORM)
      for (size_t i = 0; i < px.size(); i += 4)
        std::swap(px[i], px[i + 2]);
    destroy(d, shotBuf);
    const bool ok = gfx::png::write_png_file(shot.path, px.data(), w, h, true, 6);
    std::fprintf(stderr, "[vk-tail] AURORA_TAIL_SHOT: frame %llu (%ux%u, everything over the picture drawn) %s %s\n",
                 static_cast<unsigned long long>(g_acquired), w, h, ok ? "written to" : "NOT written to", shot.path.c_str());
  }
  pace::submitted(d, between);  // (its GPU work done, watched: the host's aurora_timing_*)
  g_used[g_slot] = true;
  g_slot = (g_slot + 1) % InFlight;
  before_present(between);
  const VkResult r = swapchain::present(f);
  after_present(between);
  pace::presented(r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR ? f.presentId : 0, between);  // (a present the surface refused too: the swap chain made again at the next acquire)
  if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
    if (picture) {
      store_rect(rect, t.extent);
      // (the place read back through picture_rect, said when it changes: a resize, HDR, the picture's size; 8 lines a run at most)
      static int32_t said[6]{};
      static int lines = 0;
      int32_t pr[4];
      uint32_t ps[2];
      if (lines < 8 && picture_rect(pr, ps) &&
          (pr[0] != said[0] || pr[1] != said[1] || pr[2] != said[2] || pr[3] != said[3] || static_cast<int32_t>(ps[0]) != said[4] ||
           static_cast<int32_t>(ps[1]) != said[5])) {
        ++lines;
        said[0] = pr[0], said[1] = pr[1], said[2] = pr[2], said[3] = pr[3];
        said[4] = static_cast<int32_t>(ps[0]), said[5] = static_cast<int32_t>(ps[1]);
        std::fprintf(stderr, "[vk-tail] picture_rect: the picture at %d,%d %dx%d in the %ux%u target (the picture %ux%u)\n", pr[0], pr[1],
                     pr[2], pr[3], ps[0], ps[1], pic.extent.width, pic.extent.height);
      }
    }
    ++(picture ? g_presented : g_blank);
    return true;
  }
  if (r != VK_ERROR_OUT_OF_DATE_KHR)
    std::fprintf(stderr, "[vk-tail] present failed: %d\n", static_cast<int>(r));
  ++g_unshown;
  return false;
}

void shutdown() noexcept {
  if (!g_started)
    return;
  device_wait_idle(device());
  pace::shutdown(device());
  gx::overlay_vk::shutdown(device());  // (the colour filter's: render1-vk39, once imgui_vk's shutdown's)
  if (g_filterImg.i != VK_NULL_HANDLE)
    destroy(device(), g_filterImg);
  g_filterImg = {}, g_filterFormat = VK_FORMAT_UNDEFINED;
  output::stop();
  swapchain::stop();
  std::fprintf(stderr, "[vk-tail] %llu pictures presented, %llu black frames presented (no picture yet), %llu not shown (no window "
               "to draw to)\n", static_cast<unsigned long long>(g_presented), static_cast<unsigned long long>(g_blank),
               static_cast<unsigned long long>(g_unshown));
  g_started = false;
}
} // namespace aurora::vk::tail
