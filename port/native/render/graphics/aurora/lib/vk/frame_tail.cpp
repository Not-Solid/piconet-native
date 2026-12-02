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
#include "../gx/copy_vk.hpp"  // (amd-0731: the probe's display copies)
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
#include <mutex>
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
  w.hdr = screen::hdr::on() && !vk_try("sdrsafe");  // (amd-0731: AURORA_VK_TRY's sdrsafe: an SDR swap chain whatever is asked)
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

// (amd-0731) THE BLACK-SCREEN PROBE: what reached the screen, in one line a player's log carries. Asked at the cover's lift
// (fzr batch.cpp: probe_ask), again 5 s later by itself, and once at 90 s after the first frame when no lift came. At the next
// presented frame with a picture, 8 x 8 single pixels of the picture handed to the present (the display copy / EFB: what the game
// drew) and 8 x 8 of the window's image after everything is drawn over it (the swap chain image, or HDR10's float picture) are
// copied into a small host buffer in the tail's own command buffer: 128 one-pixel copies and four layout changes, no wait. They
// are read when that frame's slot comes round again (its fence already waited) and said as `[vk-probe] WHY: the picture ...: ALL
// BLACK | NOT BLACK (...)`, with the last true frame's walk (draw commands, passes, copies) and the display copies so far.
constexpr uint32_t kProbeSide = 8, kProbePoints = kProbeSide * kProbeSide, kProbeMaxBytes = 8;
struct ProbeShot {
  bool taken = false;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkExtent2D extent{};
  VkRect2D area{};
  uint32_t bpp = 0, at = 0;  // (bytes a point; its first point's offset in the buffer)
  std::string skipped;       // (not read: why)
};
struct Probe {
  bool pending = false;
  std::string why, walk;
  uint64_t frameId = 0;
  Buf buf{};
  ProbeShot pic, win;
};
Probe g_probe[InFlight];
std::mutex g_probeLock;
std::string g_probeAsked;  // (g_probeLock) an ask not yet taken
uint64_t g_probeLaterNs = 0, g_firstFrameNs = 0;
bool g_probeLifted = false, g_probeLate = false;

const std::string kProbeLift = "at the cover's lift", kProbeLater = "5 s after the cover's lift";  // (amd-3: the asks' words)
uint32_t probe_bpp(VkFormat f) {
  switch (f) {
  case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB: case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB:
  case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
    return 4;
  case VK_FORMAT_R16G16B16A16_SFLOAT:
    return 8;
  default:
    return 0;
  }
}
float half_to_float(uint16_t h) {
  const uint32_t e = h >> 10 & 31u, m = h & 1023u;
  const float v = e == 0 ? std::ldexp(static_cast<float>(m), -24) : e == 31 ? 65504.f : std::ldexp(static_cast<float>(m | 1024u), static_cast<int>(e) - 25);
  return (h & 0x8000u) != 0 ? -v : v;
}
// a point's brightest colour channel in 0-255 units (alpha not read; above white counts as 255)
uint32_t probe_value(VkFormat f, const uint8_t* p) {
  float most = 0;
  switch (f) {
  case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB: case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB:
    most = std::max({p[0], p[1], p[2]});
    break;
  case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_A2R10G10B10_UNORM_PACK32: {
    uint32_t w;
    std::memcpy(&w, p, 4);
    most = std::max({w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u}) * 255.f / 1023.f;
    break;
  }
  case VK_FORMAT_R16G16B16A16_SFLOAT: {
    uint16_t h[3];
    std::memcpy(h, p, 6);
    most = std::max({half_to_float(h[0]), half_to_float(h[1]), half_to_float(h[2]), 0.f}) * 255.f;
    break;
  }
  default:
    break;
  }
  return static_cast<uint32_t>(std::lround(std::min(most, 255.f)));
}
// the 8 x 8 points of `area` copied from `img` (in `layout`, a colour image made with TRANSFER_SRC), left in `layout` again
void probe_copy(VkCommandBuffer cmd, VkImage img, VkImageLayout layout, ProbeShot& s, VkBuffer into) {
  VkBufferImageCopy r[kProbePoints]{};
  for (uint32_t i = 0; i < kProbePoints; ++i) {
    const uint32_t x = s.area.extent.width * (2 * (i % kProbeSide) + 1) / (2 * kProbeSide);
    const uint32_t y = s.area.extent.height * (2 * (i / kProbeSide) + 1) / (2 * kProbeSide);
    r[i].bufferOffset = s.at + i * s.bpp;
    r[i].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r[i].imageOffset = {s.area.offset.x + static_cast<int32_t>(x), s.area.offset.y + static_cast<int32_t>(y), 0};
    r[i].imageExtent = {1, 1, 1};
  }
  barrier(cmd, img, VK_IMAGE_ASPECT_COLOR_BIT, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  vkCmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, into, kProbePoints, r);
  barrier(cmd, img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout);
  s.taken = true;
}
// (amd-3) every point of a taken shot black
bool probe_black(const ProbeShot& s, const Probe& p) {
  if (!s.taken)
    return false;
  for (uint32_t i = 0; i < kProbePoints; ++i)
    if (probe_value(s.format, static_cast<const uint8_t*>(p.buf.p) + s.at + i * s.bpp) > 2)
      return false;
  return true;
}
std::string probe_words(const ProbeShot& s, const Probe& p, const char* what) {
  char b[320];
  if (!s.taken) {
    std::snprintf(b, sizeof b, "%s: not read (%s)", what, s.skipped.empty() ? "no image" : s.skipped.c_str());
    return b;
  }
  uint32_t black = 0, most = 0;
  for (uint32_t i = 0; i < kProbePoints; ++i) {
    const uint32_t v = probe_value(s.format, static_cast<const uint8_t*>(p.buf.p) + s.at + i * s.bpp);
    black += v <= 2, most = std::max(most, v);
  }
  std::snprintf(b, sizeof b, "%s (%ux%u, format %d, %u points in %ux%u at %d,%d): %s (%u of %u points black, the brightest %u/255)", what,
                s.extent.width, s.extent.height, static_cast<int>(s.format), kProbePoints, s.area.extent.width, s.area.extent.height,
                s.area.offset.x, s.area.offset.y, black == kProbePoints ? "ALL BLACK" : "NOT BLACK", black, kProbePoints, most);
  return b;
}
// (the slot's fence waited) its probe said, its buffer let go
void probe_read(const Dev& d, Probe& p) {
  if (!p.pending)
    return;
  p.pending = false;
  uint64_t copies = 0, identities = 0;
  gx::copy_vk::display_copies(copies, identities);
  std::fprintf(stderr, "[vk-probe] %s: %s | %s | the last true frame walked: %s; display copies since the start %llu (identities, the EFB "
               "shown: %llu); pictures presented %llu, black frames %llu\n", p.why.c_str(), probe_words(p.pic, p, "the picture handed to the present").c_str(),
               probe_words(p.win, p, "the window's image").c_str(), p.walk.c_str(), static_cast<unsigned long long>(copies),
               static_cast<unsigned long long>(identities), static_cast<unsigned long long>(g_presented), static_cast<unsigned long long>(g_blank));
  // (amd-3) the lift's and the 5 s probe's picture: the safe way out's evidence (whole.cpp)
  if (p.why == kProbeLift || p.why == kProbeLater)
    safe_probe(p.why == kProbeLift, probe_black(p.pic, p));
  if (p.buf.p != nullptr)
    destroy(d, p.buf);
  p.buf = {};
}
// (a presented frame's start) the ask to take now, if any: the lift's, 5 s after it, 90 s with no lift
std::string probe_due() {
  const uint64_t now = SDL_GetTicksNS();
  if (g_firstFrameNs == 0)
    g_firstFrameNs = now;
  std::lock_guard lock{g_probeLock};
  if (!g_probeAsked.empty()) {
    std::string why = std::move(g_probeAsked);
    g_probeAsked.clear();
    if (!g_probeLifted)
      g_probeLifted = true, g_probeLaterNs = now + 5'000'000'000ull;
    return why;
  }
  if (g_probeLaterNs != 0 && now >= g_probeLaterNs) {
    g_probeLaterNs = 0;
    return "5 s after the cover's lift";
  }
  if (!g_probeLifted && !g_probeLate && now - g_firstFrameNs >= 90'000'000'000ull) {
    g_probeLate = true;
    return "90 s after the first frame, the cover not lifted";
  }
  return {};
}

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
  const Instance inst = make_instance(swapchain::instance_extensions(), !vk_try("sdrsafe"));  // (amd-0731: sdrsafe, sRGB only)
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
  probe_read(d, g_probe[g_slot]);  // (amd-0731: that frame's probe, if it took one, read now its GPU work is done)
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
  // (amd-0731) THE BLACK-SCREEN PROBE, when one is due: the picture's points now, before the tail reads it
  Probe& probe = g_probe[g_slot];
  bool probing = false;
  if (const std::string due = probe_due(); !due.empty()) {
    if (!picture) {
      std::fprintf(stderr, "[vk-probe] %s: no picture handed to the present yet (%llu pictures presented, %llu black frames); the last "
                   "true frame walked: %s\n", due.c_str(), static_cast<unsigned long long>(g_presented),
                   static_cast<unsigned long long>(g_blank), last_walk_words().c_str());
    } else {
      probe = Probe{};
      probe.why = due, probe.walk = last_walk_words(), probe.frameId = pic.frameId;
      probe.buf = host_buffer(d, 2 * kProbePoints * kProbeMaxBytes, true);
      probing = true;
      ProbeShot& s = probe.pic;
      s.format = pic.format, s.extent = pic.extent, s.area = {{0, 0}, pic.extent}, s.bpp = probe_bpp(pic.format), s.at = 0;
      if (s.bpp == 0)
        s.skipped = "a format the probe does not read";
      else if (pic.layout == VK_IMAGE_LAYOUT_UNDEFINED)
        s.skipped = "its layout undefined";
      else
        probe_copy(cmd, pic.img.i, pic.layout, s, probe.buf.b);
    }
  }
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
  if (probing) {  // (amd-0731) the window's image's points: everything drawn over the picture, before the present's barrier
    ProbeShot& s = probe.win;
    s.format = out.format, s.extent = out.extent, s.area = rect, s.bpp = probe_bpp(out.format), s.at = kProbePoints * kProbeMaxBytes;
    if (pqDirect)
      s.skipped = "HDR10 from the picture directly: the picture above is what is encoded";
    else if (filtered)
      s.skipped = "the colour filter on";
    else if (!f.hdr10 && !f.readable)
      s.skipped = "the surface offers no TRANSFER_SRC";
    else if (s.bpp == 0)
      s.skipped = "a format the probe does not read";
    else if (rect.extent.width == 0 || rect.extent.height == 0)
      s.skipped = "an empty place";
    else
      probe_copy(cmd, out.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, s, probe.buf.b);
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cmd, &di);
    probe.pending = true;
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
  for (Probe& p : g_probe)  // (amd-0731: a probe taken in the last frames, read now)
    probe_read(device(), p);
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

namespace aurora::vk {
void probe_ask(const char* why) noexcept {
  std::lock_guard lock{tail::g_probeLock};
  tail::g_probeAsked = why != nullptr ? why : "asked";
}
}  // namespace aurora::vk
