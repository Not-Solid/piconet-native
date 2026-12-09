#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include "efb_readback.hpp"

#include <aurora/gfx.hpp>

#include "../internal.hpp"
#include "../vk/frame.hpp"
#include "../vk/vk.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

namespace aurora::gfx::efb_readback {
namespace {
Module Log("aurora::gfx::efb_readback");

std::mutex g_mutex;
std::atomic_bool g_requested{false};
// the request is for the next true frame only (request(true)): a picture between's submit leaves it armed
std::atomic_bool g_trueOnly{false};
// request_copy: the true frame's copy wanted (0: the next submit's, as request()); note_copy: the worker's true frame now; the copy
// of the readback in flight, of the one ready and of the one taken last (under g_mutex)
std::atomic<std::uint64_t> g_wantCopy{0};
std::atomic<std::uint64_t> g_frameCopy{0};
std::uint64_t g_flightCopy = 0, g_readyCopy = 0, g_takenCopy = 0;
bool g_ready = false;
uint32_t g_copyWidth = 0;
uint32_t g_copyHeight = 0;
// Completed result: tightly packed RGBA8.
std::vector<uint8_t> g_pixels;
// The float picture's own halves (RGBA16Float present source: AURORA_LOOK_RAW with a float display copy), tightly packed; none else
std::vector<uint16_t> g_halves;
uint32_t g_readyWidth = 0;
uint32_t g_readyHeight = 0;

// The picture's 8-bit rows from `mapped` (w x h, `bytesPerRow` a row; `out` w * h * 4 bytes): RGBA8 rows as they are, BGRA8
// swapped, float halves shown as the display would, cut at white (`peak`: their range, when asked)
struct Peak {
  float peak = 0.f, least = 0.f;
  uint64_t over1 = 0, over2 = 0, over4 = 0;
};
void rows_8bit(const uint8_t* mapped, uint32_t bytesPerRow, uint32_t w, uint32_t h, bool bgra, bool halves, uint8_t* out, Peak* pk) {
  if (halves) {
    const auto half = [](uint16_t v16) {
      const uint32_t e = (v16 >> 10) & 31, m = v16 & 1023;
      const float v = e == 0 ? static_cast<float>(m) / (1024.f * 16384.f) : e == 31 ? 65535.f : (1.f + static_cast<float>(m) / 1024.f) * static_cast<float>(1u << e) / 32768.f;
      return (v16 & 0x8000) != 0 ? -v : v;
    };
    Peak p;
    for (uint32_t y = 0; y < h; ++y) {
      const auto* srcRow = reinterpret_cast<const uint16_t*>(mapped + static_cast<size_t>(y) * bytesPerRow);
      uint8_t* dstRow = out + static_cast<size_t>(y) * w * 4u;
      for (uint32_t x = 0; x < w; ++x) {
        float most = 0.f;
        for (uint32_t c = 0; c < 4u; ++c) {
          const float v = half(srcRow[x * 4u + c]);
          if (c < 3u)
            most = std::max(most, v), p.least = std::min(p.least, v);
          dstRow[x * 4u + c] = static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f);
        }
        p.peak = std::max(p.peak, most);
        p.over1 += most > 1.01f, p.over2 += most > 2.f, p.over4 += most > 4.f;
      }
    }
    if (pk != nullptr)
      *pk = p;
    return;
  }
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* srcRow = mapped + static_cast<size_t>(y) * bytesPerRow;
    uint8_t* dstRow = out + static_cast<size_t>(y) * w * 4u;
    if (!bgra) {
      std::memcpy(dstRow, srcRow, static_cast<size_t>(w) * 4u);
    } else {
      for (uint32_t x = 0; x < w; ++x) {
        dstRow[x * 4u + 0u] = srcRow[x * 4u + 2u];
        dstRow[x * 4u + 1u] = srcRow[x * 4u + 1u];
        dstRow[x * 4u + 2u] = srcRow[x * 4u + 0u];
        dstRow[x * 4u + 3u] = srcRow[x * 4u + 3u];
      }
    }
  }
}

// (under g_mutex) the ready picture from `mapped` (g_copyWidth x g_copyHeight, `bytesPerRow` a row): its 8-bit rows (rows_8bit),
// and a float picture's own halves (its range reported to AURORA_LOOK_PEAKLOG)
void fill_ready(const uint8_t* mapped, uint32_t bytesPerRow, bool bgra, bool halves) {
  g_pixels.resize(static_cast<size_t>(g_copyWidth) * g_copyHeight * 4u);
  Peak p;
  rows_8bit(mapped, bytesPerRow, g_copyWidth, g_copyHeight, bgra, halves, g_pixels.data(), &p);
  if (halves) {
    g_halves.resize(static_cast<size_t>(g_copyWidth) * g_copyHeight * 4u);
    for (uint32_t y = 0; y < g_copyHeight; ++y)
      std::memcpy(g_halves.data() + static_cast<size_t>(y) * g_copyWidth * 4u, mapped + static_cast<size_t>(y) * bytesPerRow,
                  static_cast<size_t>(g_copyWidth) * 8u);
    if (const char* path = std::getenv("AURORA_LOOK_PEAKLOG"))
      if (FILE* f = std::fopen(path, "ab")) {
        const double all = static_cast<double>(g_copyWidth) * g_copyHeight / 100.0;
        std::fprintf(f, "peak %.2f least %.2f, share over 1: %.2f%%, over 2: %.2f%%, over 4: %.2f%%\n", p.peak, p.least, p.over1 / all,
                     p.over2 / all, p.over4 / all);
        std::fclose(f);
      }
  } else {
    g_halves.clear();
  }
  g_readyWidth = g_copyWidth;
  g_readyHeight = g_copyHeight;
  g_readyCopy = g_flightCopy;
  g_ready = true;
}

// (render1-vk6) the frame's finished picture (lib/vk/frame.hpp: the display copy, else the replay's target) copied
// into a host buffer and read at once: its own submit, waited (a stall of the render worker for the readbacks asked: the test
// shots). Its submit goes after the frame's own work on the one queue. false: no picture yet (the request stays armed)
bool after_submit_vk() {
  const vk::FramePicture& pic = vk::finished_picture();
  const vk::Dev& d = vk::device();
  if (pic.img.i == VK_NULL_HANDLE || d.dev == VK_NULL_HANDLE)
    return false;
  const bool bgra = pic.format == VK_FORMAT_B8G8R8A8_UNORM || pic.format == VK_FORMAT_B8G8R8A8_SRGB;
  const bool halves = pic.format == VK_FORMAT_R16G16B16A16_SFLOAT;
  if (!bgra && !halves && pic.format != VK_FORMAT_R8G8B8A8_UNORM && pic.format != VK_FORMAT_R8G8B8A8_SRGB) {
    static bool warned = false;
    if (!warned) {
      warned = true;
      Log.warn("EFB readback: unsupported present source format (vk {})", static_cast<int>(pic.format));
    }
    g_requested.store(false, std::memory_order_release);
    return true;
  }
  const uint32_t w = pic.extent.width, h = pic.extent.height, bytesPerRow = w * (halves ? 8u : 4u);
  static vk::Commands commands = vk::make_commands(d, "an EFB readback (waited)");  // (the render worker's)
  vk::Buf buf = vk::host_buffer(d, static_cast<VkDeviceSize>(bytesPerRow) * h, true);
  VkCommandBuffer cb = vk::begin(d, commands);
  vk::barrier(cb, pic.img.i, VK_IMAGE_ASPECT_COLOR_BIT, pic.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  VkBufferImageCopy c{};
  c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, c.imageExtent = {w, h, 1};
  vk::vkCmdCopyImageToBuffer(cb, pic.img.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf.b, 1, &c);
  vk::barrier(cb, pic.img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pic.layout);
  vk::submit_wait(d, commands, cb);
  {
    std::lock_guard lock{g_mutex};
    const std::uint64_t want = g_wantCopy.load(std::memory_order_relaxed);
    g_copyWidth = w, g_copyHeight = h;
    g_flightCopy = want != 0 ? g_frameCopy.load(std::memory_order_relaxed) : 0;
    fill_ready(static_cast<const uint8_t*>(buf.p), bytesPerRow, bgra, halves);
  }
  vk::destroy(d, buf);
  g_requested.store(false, std::memory_order_release);
  return true;
}

// (render1-vk130, render1-vk156) THE PLAYER'S SCREENSHOT, NEVER WAITED BY A FRAME (request_async): the asked true frame's own end
// records the picture's copy into a host buffer and submits it (its fence never waited there) and hands the buffer to the asker AT
// ONCE, with `ready`: the asker's own thread (the shot writer's) waits on the copy's fence, bounded. render1-vk130 asked the fence
// with a zero wait at each LATER frame's end instead, so a shot finished only when another true frame came: a driver's shot (the
// game stands until the file is written) froze the picture for its 20 s at every screen with no pictures between (the Garage, a
// replay's bar, a race start). A copy the GPU has not finished within the asker's bound is dropped (a line, never waited for); its
// buffer is let go at a frame's end once the GPU is past it. Render worker (async_step) and any thread (request_async), under
// g_asyncLock
std::mutex g_asyncLock;
struct Async {
  std::uint64_t want = 0;  // the true frame's copy asked (0: none on its way)
  Handover give;
  vk::Buf buf{};
  bool handed = false;  // (its copy submitted and its bytes handed to the asker)
  std::chrono::steady_clock::time_point asked{};
};
Async g_async;
std::vector<vk::Buf> g_asyncFree;  // (buffers let go since the worker's last frame end: destroyed at its next)
// the handed bytes: 0 being read, 1 read and let go, 2 dropped by the asker before the GPU was past them (let go once it is)
std::atomic<int> g_asyncState{0};
std::atomic_bool g_asyncPast{false};
constexpr auto kAsyncUnsubmittedMs = 2000;  // (an ask no true frame's end took in this long is dropped: a line)
void async_step() {
  std::unique_lock lock{g_asyncLock};
  const vk::Dev& d = vk::device();
  for (vk::Buf& b : g_asyncFree)
    vk::destroy(d, b);
  g_asyncFree.clear();
  Async& a = g_async;
  if (a.want == 0)
    return;
  static vk::Commands commands = vk::make_commands(d, "an asynchronous EFB readback");  // (its own: never waited by a frame, so never the test shots')
  if (a.handed) {  // (the asker done with the bytes: the buffer let go)
    const int state = g_asyncState.load(std::memory_order_acquire);
    if (state == 1 || (state == 2 && vk::vkWaitForFences(d.dev, 1, &commands.fence, VK_TRUE, 0) == VK_SUCCESS)) {
      vk::destroy(d, a.buf);
      a = Async{};
    }
    return;
  }
  if (gfx::g_drawingBetween)
    return;
  const auto drop = [&](const char* why) {
    Handover give = std::move(a.give);
    a = Async{};
    lock.unlock();
    give(nullptr, why);
  };
  if (g_frameCopy.load(std::memory_order_relaxed) < a.want) {  // (an earlier true frame's end: the asked one's note_copy comes first)
    if (std::chrono::steady_clock::now() - a.asked > std::chrono::milliseconds(kAsyncUnsubmittedMs))
      drop("no true frame's end took it in 2 s");
    return;
  }
  const vk::FramePicture& pic = vk::finished_picture();
  if (pic.img.i == VK_NULL_HANDLE || d.dev == VK_NULL_HANDLE)
    return drop("no picture to read back");
  const bool bgra = pic.format == VK_FORMAT_B8G8R8A8_UNORM || pic.format == VK_FORMAT_B8G8R8A8_SRGB;
  const bool halves = pic.format == VK_FORMAT_R16G16B16A16_SFLOAT;
  if (!bgra && !halves && pic.format != VK_FORMAT_R8G8B8A8_UNORM && pic.format != VK_FORMAT_R8G8B8A8_SRGB)
    return drop("the picture's format has no readback");
  const uint32_t w = pic.extent.width, h = pic.extent.height, bytesPerRow = w * (halves ? 8u : 4u);
  a.buf = vk::host_buffer(d, static_cast<VkDeviceSize>(bytesPerRow) * h, true);
  VkCommandBuffer cb = vk::begin(d, commands);
  vk::barrier(cb, pic.img.i, VK_IMAGE_ASPECT_COLOR_BIT, pic.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  VkBufferImageCopy c{};
  c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, c.imageExtent = {w, h, 1};
  vk::vkCmdCopyImageToBuffer(cb, pic.img.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, a.buf.b, 1, &c);
  vk::barrier(cb, pic.img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pic.layout);
  vk::submit(d, commands, cb, {}, {}, false);
  a.handed = true;
  g_asyncState.store(0, std::memory_order_relaxed);
  g_asyncPast.store(false, std::memory_order_relaxed);
  Mapped m{static_cast<const std::uint8_t*>(a.buf.p), w, h, bytesPerRow, bgra, halves};
  m.ready = [dev = d.dev, fence = commands.fence](std::uint32_t ms) {
    const bool past = vk::vkWaitForFences(dev, 1, &fence, VK_TRUE, static_cast<std::uint64_t>(ms) * 1000000u) == VK_SUCCESS;
    g_asyncPast.store(past, std::memory_order_release);
    return past;
  };
  m.release = [] { g_asyncState.store(g_asyncPast.load(std::memory_order_acquire) ? 1 : 2, std::memory_order_release); };
  Handover give = std::move(a.give);
  lock.unlock();
  give(&m, nullptr);
}
} // namespace

void request(bool true_only) noexcept {
  g_wantCopy.store(0, std::memory_order_relaxed);
  g_trueOnly.store(true_only, std::memory_order_relaxed);
  g_requested.store(true, std::memory_order_release);
}

void request_copy(std::uint64_t copy) noexcept {
  g_wantCopy.store(copy, std::memory_order_relaxed);
  g_trueOnly.store(true, std::memory_order_relaxed);
  g_requested.store(true, std::memory_order_release);
}

void note_copy(std::uint64_t copy) noexcept { g_frameCopy.store(copy, std::memory_order_relaxed); }

std::uint64_t taken_copy() noexcept {
  std::lock_guard lock{g_mutex};
  return g_takenCopy;
}

bool request_async(std::uint64_t copy, Handover give) noexcept {
  std::lock_guard lock{g_asyncLock};
  if (copy == 0)
    return false;
  if (g_async.want != 0) {  // (the one before: only when its bytes were read and let go; its buffer goes at the worker's next frame end)
    if (!g_async.handed || g_asyncState.load(std::memory_order_acquire) != 1)
      return false;
    g_asyncFree.push_back(g_async.buf);
    g_async = Async{};
  }
  g_async.want = copy, g_async.give = std::move(give), g_async.asked = std::chrono::steady_clock::now();
  return true;
}

void to_rgba8(const Mapped& m, std::uint8_t* out) noexcept { rows_8bit(m.p, m.bytesPerRow, m.width, m.height, m.bgra, m.halves, out, nullptr); }

void after_submit() noexcept {
  async_step();
  if (!g_requested.load(std::memory_order_acquire)) {
    return;
  }
  if (gfx::g_drawingBetween && g_trueOnly.load(std::memory_order_relaxed)) {
    return;
  }
  // (request_copy: a true frame before the one wanted leaves it armed; the wanted copy's, or a later one's, takes it)
  const std::uint64_t want = g_wantCopy.load(std::memory_order_relaxed);
  const std::uint64_t now = g_frameCopy.load(std::memory_order_relaxed);
  if (want != 0 && now != 0 && now < want) {
    return;
  }
  (void)after_submit_vk();
}

bool halves(const std::uint16_t** rgba16f) noexcept {
  std::lock_guard lock{g_mutex};
  if (rgba16f != nullptr)
    *rgba16f = g_halves.empty() ? nullptr : g_halves.data();
  return !g_halves.empty();
}

bool take(const std::uint8_t** rgba, std::uint32_t* width,
          std::uint32_t* height) noexcept {
  std::lock_guard lock{g_mutex};
  if (!g_ready) {
    return false;
  }
  if (rgba != nullptr) {
    *rgba = g_pixels.data();
  }
  if (width != nullptr) {
    *width = g_readyWidth;
  }
  if (height != nullptr) {
    *height = g_readyHeight;
  }
  g_takenCopy = g_readyCopy;
  g_ready = false;
  return true;
}

} // namespace aurora::gfx::efb_readback
