// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// aurora_present (gxruntime/aurora_present.h): Aurora on a thread of its own, fed the retail command stream by an
// emulator that keeps running the game's GPU, its pictures read back for the emulator to show.

#include "../../graphics/aurora/lib/fzr/fzr.hpp"
#include <cstdlib>
#include <cstring>
#include "../../graphics/aurora/lib/fzr/rec.hpp"
#include "../../graphics/aurora/lib/fzr/batch.hpp"  // (nogx11: the cover, the layout ahead)
#include "../../graphics/aurora/lib/fzr/disc_walk.hpp"  // (gpu-1 piece 6: the host's disc layer for the walk)
#include "../../graphics/aurora/lib/fzr/tlist.hpp"
#include "../../graphics/aurora/lib/fzr/kit.hpp"   // (render1-vk138: THE RECEIPTS, aurora_present_given_held)
#include "../../graphics/aurora/lib/fzr/stagecpu.hpp"  // (nogxW, P5: THE TYPED FRAME LIST)
#include "../../graphics/aurora/lib/gfx/stagelog.hpp"
#include "../../graphics/aurora/lib/gfx/texture_replacement.hpp"
#include <aurora/gfx.hpp>
#include "gx/rt_parked.hpp"  // (ray tracing parked: was rt_capture.hpp)
#include "gx/rt_parked.hpp"  // (ray tracing parked: was rt_scene.hpp)
#include "gx/look_keys.hpp"
#include "gx/redraw.hpp"
#include "gx/gbuffer.hpp"
#include "gx/sload.hpp"
#include "gx/command_processor.hpp"
#include "gx/gx.hpp"
#include "gfx/render_worker.hpp"
#include "gfx/pipeline_cache.hpp"
#include "gfx/frame.hpp"
#include "gfx/efb_readback.hpp"
#include "gfx/recording.hpp"
#include "gfx/texture.hpp"
#include "gfx/png_io.hpp"
#include "screen/screen.hpp"
#include "screen/hdr.hpp"
#include "screen/vrr.hpp"
#include "gfx/crt.hpp"
#include "gfx/stall.hpp"
#include "../../graphics/aurora/lib/thread.hpp"
#include "gxruntime/aurora_present.h"

#include "aurora_overlay.h"
#include <SDL3/SDL_hints.h>
#include "gx/fifo.hpp"
#include "gx/recomp.hpp"  // (render1-vk39, 2b: the one view of the game's main memory)
#include "core.hpp"       // (render1-vk43, 2d: the renderer's start, frame end and stop, in place of Aurora's)
#include "logging.hpp"
#include "window.hpp"

#include <aurora/gfx.h>
#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>
#include <dolphin/vi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
#include <chrono>
#include <csignal>
#include <exception>
#include <filesystem>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <deque>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <dxgi.h>
#pragma comment(lib, "dbghelp.lib")
#endif

// (the thread sampler below reads x86-64's RIP from the signal's context and glibc's backtrace: Linux on x86-64 only)
#if defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
#define AURORA_TSAMPLE 1
#else
#define AURORA_TSAMPLE 0
#endif
#if defined(__linux__)
#include <cerrno>
#include <dlfcn.h>
#include <csignal>
#include <ctime>
#if AURORA_TSAMPLE
#include <execinfo.h>
#endif
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#endif

#if defined(AURORA_PRESENT_X11)
#include <SDL3/SDL_video.h>
#include <X11/Xlib.h>
#undef None
#undef Status
#undef Bool
#undef Always
#undef Success
#endif

#include <xxhash.h>
namespace aurora::gx::texture {  // (render1-a3s28, decision 51's S2: lib/gx/texture.hpp)
volatile uint32_t* live_pages() noexcept;
void live_line() noexcept;
}  // namespace aurora::gx::texture


namespace aurora::screen {
void set_host_window(void* window) noexcept;  // webgpu/gpu.cpp
}
namespace aurora::gx::fifo {
void set_drawing_off(bool off) noexcept;  // gx/command_processor.cpp
void drain();                             // gx/pipe.cpp (render1-a3s17: the pipelined decode's walk of a frame's pieces as they come)
void set_cover_pending() noexcept;        // (GX_AURORA_COVER: the same)
void set_keep_lift(bool on) noexcept;     // (GX_AURORA_KEEP: the same; render1-a4q)
bool cover_pending() noexcept;
void cover_missed() noexcept;
}
namespace {
// (render1-a4s) the exe's set of host ids it sends (aurora_present.h, no GXAurora.h there) is GXAurora.h's, id for id
static_assert([] {
  for (unsigned sub = 0x60; sub <= 0x67; ++sub)
    if (static_cast<bool>(AURORA_HOST_TAKEN(sub)) != static_cast<bool>(GX_AURORA_HOST_TAKEN(sub)))
      return false;
  return true;
}(), "AURORA_HOST_TAKEN (aurora_present.h) differs from GX_AURORA_HOST_TAKEN (GXAurora.h)");
// (nogxW, P5) a typed list's frame: the host's flag for a COVER, by the frame's flag or a piece's. (render1-vk111: the search of
// every byte entry for the command is gone: COVER and KEEP come as flagged packets, a layer's replayed frame carries its flags from
// the host's lay_emit, and no other put of stream bytes holds either. The KEEP's ask passes its own frame flag and reads the pieces' COVER bit,
// as before)
bool frame_has_cover(const std::vector<aurora::fzr::tlist::Piece>& lists, bool flagged) noexcept {
  if (flagged)
    return true;
  for (const auto& pc : lists)
    if ((pc.flags & AURORA_LIST_COVER) != 0)
      return true;
  return false;
}
} // namespace

namespace {
using Clock = std::chrono::steady_clock;

// --- the test pictures' PNG (RGBA8, stored: the writer's thread keeps up with a film), libpng's (gfx/png_io) ---
bool write_png(const std::string& path, const std::uint8_t* rgba, std::uint32_t w, std::uint32_t h) {
  return aurora::gfx::png::write_png_file(path, rgba, w, h, false, 0);
}


// AURORA_HDR_CAPTURE=1 (gfxfound Step 2): a float picture's capture. The display copy holds the game's own (gamma-encoded) values,
// above 1 where AURORA_LOOK_RAW=1 lets them; written linear (the sRGB curve, continued above 1) in OpenEXR half RGB, 1.0 = paper white,
// no compression (a reader of any EXR library opens it). Beside it a preview for an SDR screen: the picture as it is up to a knee, the
// range above paper rolled into the top (AURORA_HDR_PAPER_NITS / AURORA_HDR_PEAK_NITS, 203 and 1000 by default: the trailer's).
float half_to_float(std::uint16_t h) {
  const std::uint32_t e = (h >> 10) & 31u, m = h & 1023u;
  const float v = e == 0 ? static_cast<float>(m) / (1024.f * 16384.f)
                 : e == 31 ? 65504.f
                           : (1.f + static_cast<float>(m) / 1024.f) * std::ldexp(1.f, static_cast<int>(e) - 15);
  return (h & 0x8000u) != 0 ? -v : v;
}
std::uint16_t float_to_half(float f) {
  if (!(f > 0.f))
    return 0;  // (negatives and NaN: black; the capture has none of either in range)
  if (f >= 65504.f)
    return 0x7BFF;
  int e = 0;
  const float m = std::frexp(f, &e);  // f = m * 2^e, m in [0.5, 1)
  int he = e - 1 + 15;
  if (he <= 0) {
    const float sub = f * 16777216.f;  // 2^24: subnormal halves are m * 2^-24
    return static_cast<std::uint16_t>(std::lround(sub));
  }
  std::uint32_t mant = static_cast<std::uint32_t>(std::lround((m * 2.f - 1.f) * 1024.f));
  if (mant == 1024u)
    mant = 0, ++he;
  return he >= 31 ? 0x7BFF : static_cast<std::uint16_t>((he << 10) | mant);
}
float to_linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
std::uint8_t to_srgb8(float l) {
  l = std::clamp(l, 0.f, 1.f);
  const float c = l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.f / 2.4f) - 0.055f;
  return static_cast<std::uint8_t>(c * 255.f + 0.5f);
}
float env_nits(const char* name, float otherwise) {
  const char* v = std::getenv(name);
  const float f = v != nullptr ? static_cast<float>(std::atof(v)) : 0.f;
  return f > 0.f ? f : otherwise;
}
bool write_hdr_capture(const std::string& base, const std::uint16_t* halves, std::uint32_t w, std::uint32_t h) {
  std::vector<float> lin(static_cast<std::size_t>(w) * h * 3u);
  for (std::size_t i = 0, n = static_cast<std::size_t>(w) * h; i < n; ++i)
    for (int c = 0; c < 3; ++c)
      lin[i * 3 + c] = to_linear(std::max(half_to_float(halves[i * 4 + c]), 0.f));
  // OpenEXR 2.0, scanline, NO_COMPRESSION, channels B G R (the format's alphabetical order), HALF
  std::vector<std::uint8_t> out{0x76, 0x2f, 0x31, 0x01, 2, 0, 0, 0};
  const auto u32le = [&](std::uint32_t v) { for (int k = 0; k < 4; ++k) out.push_back(static_cast<std::uint8_t>(v >> (8 * k))); };
  const auto u64le = [&](std::uint64_t v) { for (int k = 0; k < 8; ++k) out.push_back(static_cast<std::uint8_t>(v >> (8 * k))); };
  const auto f32le = [&](float f) { std::uint32_t v; std::memcpy(&v, &f, 4); u32le(v); };
  const auto attr = [&](const char* name, const char* type, std::uint32_t size) {
    out.insert(out.end(), name, name + std::strlen(name) + 1);
    out.insert(out.end(), type, type + std::strlen(type) + 1);
    u32le(size);
  };
  attr("channels", "chlist", 3 * (2 + 16) + 1);
  for (const char* ch : {"B", "G", "R"}) {
    out.push_back(static_cast<std::uint8_t>(ch[0])), out.push_back(0);
    u32le(1);  // HALF
    out.push_back(0), out.push_back(0), out.push_back(0), out.push_back(0);  // pLinear, reserved
    u32le(1), u32le(1);  // sampling
  }
  out.push_back(0);
  attr("compression", "compression", 1), out.push_back(0);
  attr("dataWindow", "box2i", 16), u32le(0), u32le(0), u32le(w - 1), u32le(h - 1);
  attr("displayWindow", "box2i", 16), u32le(0), u32le(0), u32le(w - 1), u32le(h - 1);
  attr("lineOrder", "lineOrder", 1), out.push_back(0);
  attr("pixelAspectRatio", "float", 4), f32le(1.f);
  attr("screenWindowCenter", "v2f", 8), f32le(0.f), f32le(0.f);
  attr("screenWindowWidth", "float", 4), f32le(1.f);
  out.push_back(0);
  const std::uint64_t lineBytes = static_cast<std::uint64_t>(w) * 3u * 2u;
  const std::uint64_t first = out.size() + static_cast<std::uint64_t>(h) * 8u;
  for (std::uint32_t y = 0; y < h; ++y)
    u64le(first + y * (8u + lineBytes));
  for (std::uint32_t y = 0; y < h; ++y) {
    u32le(y), u32le(static_cast<std::uint32_t>(lineBytes));
    for (int c : {2, 1, 0})
      for (std::uint32_t x = 0; x < w; ++x) {
        const std::uint16_t v = float_to_half(lin[(static_cast<std::size_t>(y) * w + x) * 3 + c]);
        out.push_back(static_cast<std::uint8_t>(v)), out.push_back(static_cast<std::uint8_t>(v >> 8));
      }
  }
  std::ofstream file(base + ".exr", std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
  // the preview: as it is below the knee, the range from there to peak/paper rolled into the top (by the brightest channel)
  const float most = std::max(env_nits("AURORA_HDR_PEAK_NITS", 1000.f) / env_nits("AURORA_HDR_PAPER_NITS", 203.f), 1.01f);
  constexpr float knee = 0.7f;
  const float range = (most - knee) / (1.f - knee);
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * h * 4u);
  for (std::size_t i = 0, n = static_cast<std::size_t>(w) * h; i < n; ++i) {
    float r = lin[i * 3], g = lin[i * 3 + 1], b = lin[i * 3 + 2];
    const float m = std::max(r, std::max(g, b));
    if (m > knee) {
      const float e = (m - knee) / (1.f - knee);
      const float rolled = knee + (1.f - knee) * (e * (1.f + e / (range * range)) / (1.f + e));
      const float k = std::min(rolled, 1.f) / m;
      r *= k, g *= k, b *= k;
    }
    rgba[i * 4] = to_srgb8(r), rgba[i * 4 + 1] = to_srgb8(g), rgba[i * 4 + 2] = to_srgb8(b), rgba[i * 4 + 3] = 255;
  }
  return static_cast<bool>(file) && write_png(base + "-preview.png", rgba.data(), w, h);
}

// Test pictures (--shots, the debug launch key auroraShots) are written by a thread of their own. The PNG (a 14.7 MB copy at
// 2560x1440 and its Adler and CRC sums byte by byte) cost the presenter 60-100 ms a shot on its own thread: 4-8 true frames
// queued behind it and 3-5 of them were decoded and never drawn (the catch-ups every paced wincheck showed after each of its
// shots, nativepace 2026-11-15). No player path takes shots. The presenter (and the render worker, for a picture between's)
// hands over a copy of the pixels; aurora_present_stop waits until every picture is written.
namespace shot_writer {
// (on the heap and never destroyed: the writer's thread is detached and waits on `wake` for good; at a Linux exit() glibc's
// pthread_cond_destroy of a static condition variable waits for its waiters, so the process never ended after a shot)
std::mutex& lock = *new std::mutex;
std::condition_variable &wake = *new std::condition_variable, &idle = *new std::condition_variable;
std::deque<std::function<void()>>& jobs = *new std::deque<std::function<void()>>;
bool busy = false, started = false;
constexpr std::size_t most_pending = 8;  // (each holds a picture: 15 MB at 1440p; past that a shot waits for room)
void run() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock g{lock};
      wake.wait(g, [] { return !jobs.empty(); });
      job = std::move(jobs.front());
      jobs.pop_front();
      busy = true;
    }
    job();
    {
      std::lock_guard g{lock};
      busy = false;
    }
    idle.notify_all();
  }
}
void post(std::function<void()> job) {
  std::unique_lock g{lock};
  if (!started) {
    started = true;
    std::thread(run).detach();
  }
  idle.wait(g, [] { return jobs.size() < most_pending; });
  jobs.push_back(std::move(job));
  wake.notify_one();
}
void drain() {
  std::unique_lock g{lock};
  idle.wait(g, [] { return jobs.empty() && !busy; });
}
void png(std::string path, const std::uint8_t* rgba, std::uint32_t w, std::uint32_t h) {
  auto pixels = std::make_shared<std::vector<std::uint8_t>>(rgba, rgba + static_cast<std::size_t>(w) * h * 4u);
  post([path = std::move(path), pixels, w, h] { write_png(path, pixels->data(), w, h); });
}
} // namespace shot_writer

// The player's screenshot (aurora_present_screenshot): asked on any thread, taken by the presenter at the first true frame it
// draws after the ask, read back with nothing waited for it (render1-vk130, efb_readback request_async: the test shots' readback
// waited for the GPU and made the picture 8-bit on the render worker, a 60-70 ms frame at 1440p HDR), and written by the shot
// writer's thread as an opaque PNG. One at a time: a second ask while one is on its way is refused. Presentation only.
namespace player_shot {
std::mutex lock;
std::string asked_path;   // UTF-8, asked and not taken yet ("" none)
std::uint64_t asked = 0;  // the newest ask's number (1 the first)
std::uint64_t taking = 0;  // taken by the presenter, not written yet (0 none)
std::atomic<std::uint64_t> done{0};
std::atomic<int> done_ok{0};
// the presenter, at the frame it shoots: the ask becomes this frame's
bool take(std::string& path, std::uint64_t& number) {
  std::lock_guard g{lock};
  if (asked_path.empty())
    return false;
  path = std::move(asked_path);
  asked_path.clear();
  number = taking = asked;
  return true;
}
void finish(std::uint64_t number, bool ok, const char* why) {
  {
    std::lock_guard g{lock};
    if (taking == number)
      taking = 0;
  }
  done_ok.store(ok ? 1 : 0, std::memory_order_relaxed);
  done.store(number, std::memory_order_release);
  if (!ok)
    std::fprintf(stderr, "[aurora-present] screenshot %llu not written: %s\n", static_cast<unsigned long long>(number), why);
}
// (render1-vk130, render1-vk156) the picture's bytes where they will lie (efb_readback request_async: its host buffer): waited for on
// the shot writer's thread (never a frame's: the copy's fence, at most kReadyMs; past that the shot is dropped with a line), made
// 8-bit and written as a PNG there, the buffer let go as soon as its rows are copied out
constexpr std::uint32_t kReadyMs = 2000;
void write(std::string path_utf8, std::uint64_t number, std::uint64_t copy, aurora::gfx::efb_readback::Mapped m) {
  shot_writer::post([path_utf8 = std::move(path_utf8), number, copy, m = std::move(m)] {
    const auto asked = std::chrono::steady_clock::now();
    if (!m.ready(kReadyMs)) {
      m.release();
      std::fprintf(stderr, "[aurora-present] screenshot %llu (copy %llu): the GPU had not copied the picture %u ms after its frame's "
                   "end: dropped, never waited for\n", static_cast<unsigned long long>(number), static_cast<unsigned long long>(copy),
                   kReadyMs);
      finish(number, false, "its picture's copy was not done in time");
      return;
    }
    const double waited = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - asked).count();
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(m.width) * m.height * 4u);
    aurora::gfx::efb_readback::to_rgba8(m, rgba.data());
    m.release();
    const std::filesystem::path path{std::u8string(path_utf8.begin(), path_utf8.end())};
    const bool ok = aurora::gfx::png::write_png_file(path, rgba.data(), m.width, m.height, true, 6);
    if (ok)
      std::fprintf(stderr, "[aurora-present] screenshot %llu: copy %llu, %ux%u%s written to %s (its copy waited %.1f ms on the writer)\n",
                   static_cast<unsigned long long>(number), static_cast<unsigned long long>(copy), m.width, m.height,
                   m.halves ? " (an HDR picture, cut at white)" : "", path_utf8.c_str(), waited);
    finish(number, ok, "the file could not be written");
  });
}
} // namespace player_shot

struct Frame {
  std::uint64_t copy = 0;
  // THE TYPED FRAME LIST's pieces (aurora_present_list_put), in their order (nogxW, P5; the only way since nogxC2 B2p: the stream's
  // bytes and aurora_present_write are gone)
  std::vector<aurora::fzr::tlist::Piece> lists;
  std::size_t listBytes = 0;
  bool listCover = false;  // (a GX_AURORA_COVER command among the typed entries: the host's flag at the put)
  bool listKeep = false;   // (render1-a4o: the host's "KEEP" (gfx_keep_frame): a picture made once from the screen)
  std::size_t size() const noexcept { return listBytes; }
  Clock::time_point in;
  std::uint64_t position = 0;  // the stream's read position at its XFB copy (aurora_present_frame_at)
  std::uint64_t request = 0, newest = 0;  // its FRAME END record's request serials (aurora_present_frame_request; row 16)
  std::uint64_t handed = 0;  // its place among the frames handed over (frames_in after it came: aurora_present_decoded)
  // (render1-a3s17, THE PIPELINED DECODE) Aurora's thread began it before its copy: its settings, window and drawing state set
  // then, the pieces put meanwhile walked as they came; `lists` holds only the rest (its tail), and it is always drawn
  bool begun = false;
};
constexpr double kFieldMs = 1000.0 * 1001.0 / 60000.0;
constexpr std::uint64_t kRedrawMostBurstsAfterCopy = 4096;  // a request belongs to the copy just before it: tuned, 128 KB of stream
// A waiting request against the frame held (row 16, CUTOUT E): 0 a frame's before it (old), 1 the held frame's, 2 a later frame's
// (far: it waits). By the stream's byte position (a request belongs to the copy just before it, within the slack) or, with
// AURORA_REDRAW_SERIAL=1, by the held frame's FRAME END record: `own` the serial of its request (0 none), `newest` the newest
// request paired with it or a frame before (the host pairs them at its pipe's reader, where a copy's place is exact).
int redraw_pair_position(std::uint64_t at, std::uint64_t framePosition) noexcept {
  if (at + kRedrawMostBurstsAfterCopy < framePosition)
    return 0;
  return at > framePosition + kRedrawMostBurstsAfterCopy ? 2 : 1;
}
int redraw_pair_serial(std::uint64_t serial, std::uint64_t own, std::uint64_t newest) noexcept {
  if (own != 0 && serial == own)
    return 1;
  return serial <= newest ? 0 : 2;
}

// Step-stamped event lines, so that a player's log places a moment the picture may have stumbled (the m39 hunt, glitch-2min.md):
// a frame decoded and not drawn to catch up, a picture between slower than a refresh at 240, a true frame late on the GPU, a true
// frame held for the late pictures before it (AURORA_PACE_EVEN). Each kind at most kEventLinesPerMinute lines a minute (so a moment late
// in a race still gets its line: one cap for the whole run was used up in the first minute, m39 after run); all counted for the stop's line.
enum EventKind { EvCatchUp, EvSlowPicture, EvLateTrue, EvEvenHold, EvDrought, EvKeep, EvKinds };
constexpr std::uint64_t kEventLinesPerMinute = 10;
constexpr double kSlowPictureMs = 8.0;  // a picture between slower than this on the render worker (1269 over a refresh in the m39 run)
std::atomic<std::uint64_t> g_events[EvKinds]{}, g_events_this_minute[EvKinds]{};
std::atomic<long long> g_events_minute[EvKinds]{};
bool event_line(EventKind kind) {
  g_events[kind].fetch_add(1, std::memory_order_relaxed);
  const long long minute = std::chrono::duration_cast<std::chrono::minutes>(Clock::now().time_since_epoch()).count();
  if (g_events_minute[kind].exchange(minute, std::memory_order_relaxed) != minute)
    g_events_this_minute[kind].store(0, std::memory_order_relaxed);
  return g_events_this_minute[kind].fetch_add(1, std::memory_order_relaxed) < kEventLinesPerMinute;
}
struct StepText {
  char text[16] = "?";
  explicit StepText(std::uint32_t step) {
    if (step != 0xFFFFFFFFu)
      std::snprintf(text, sizeof text, "%u", step);
  }
};

// A wait to a moment: a high-resolution timer's sleep to a margin before it, then a short spin (yield) to it. The margin follows the
// timer's own lateness as measured (its most of late, decaying, + 50 us; 100-600 us): it was a fixed 600 us before (the pace hold's
// 500-700), so every wait spun that long. `stop` (may be null): watched in steps of at most 500 us, true at once when it is set.
// Returns whether it was stopped. The spin's time is counted (g_spin_ns, the end line "pace").
std::atomic<long long> g_timer_late_ns{600000};  // the margin's basis: the timer's most of late, decaying
std::atomic<std::uint64_t> g_spin_ns{0}, g_spins{0};
bool sleep_then_spin(Clock::time_point due, const std::atomic<bool>* stop = nullptr) {
#if defined(_WIN32)
  static thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
#endif
  for (;;) {
    if (stop != nullptr && stop->load(std::memory_order_relaxed))
      return true;
    const auto now = Clock::now();
    const auto left = due - now;
    if (left <= Clock::duration::zero())
      return false;
    const auto margin = std::chrono::nanoseconds(std::clamp<long long>(g_timer_late_ns.load(std::memory_order_relaxed) + 50000, 100000, 600000));
#if defined(_WIN32)
    if (timer != nullptr && left > margin + std::chrono::microseconds(50)) {
      auto step = left - margin;
      if (stop != nullptr)
        step = std::min<Clock::duration>(step, std::chrono::microseconds(500));  // (to see `stop` in time)
      LARGE_INTEGER when;
      when.QuadPart = -std::max<long long>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(step).count() / 100);
      if (SetWaitableTimer(timer, &when, 0, nullptr, nullptr, FALSE)) {
        WaitForSingleObject(timer, 100);
        // how late the timer woke: its most, decaying by 1/64 a wait
        const long long late = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - (now + step)).count();
        const long long was = g_timer_late_ns.load(std::memory_order_relaxed);
        g_timer_late_ns.store(std::max(std::max<long long>(late, 0), was - was / 64), std::memory_order_relaxed);
        continue;
      }
    }
#endif
    const auto spun = Clock::now();
    while (Clock::now() < due) {
      if (stop != nullptr && stop->load(std::memory_order_relaxed))
        break;
      std::this_thread::yield();
    }
    g_spin_ns.fetch_add(static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - spun).count()),
                        std::memory_order_relaxed);
    g_spins.fetch_add(1, std::memory_order_relaxed);
    return stop != nullptr && stop->load(std::memory_order_relaxed) && Clock::now() < due;
  }
}
void wait_until(Clock::time_point due) { sleep_then_spin(due); }

// AURORA_PRESENT_SLOTS=<bits> (with AURORA_PRESENT_OVERLAP=1; 0 by default = today's): the pictures between asked on time.
// 1: a picture is asked at its moment and not ~1 ms after: the presenter's and the carry's timed waits end on a high-resolution timer
//    (a condition variable's timed wait is whole milliseconds on the 1 ms tick: measured 0.64 / 0.89 ms late on average, p90 1.1 / 1.8)
//    and at once when the true frame's present is made or the render worker becomes idle (both were polled: ~1 ms each); the first
//    picture of a held frame has a cost of its own (it records the frame's bundles: 3.05 against 2.4 ms a picture, c37).
// (Tried and dropped, phase 10: a picture due within 1.5 ms asked at the next frame's drain end instead of cut: 633 more slot-3
// pictures but the true frames' ends waited, 203 against 220 presents/s, more frames with none.)
// Presentation only: which pictures between are drawn and when; nothing the race reads.
int g_slots = 0;
bool slots_on(int bit) { return (g_slots & bit) != 0; }
#if defined(_WIN32)
// A timed wait of the presenter or the carry that ends at its moment, or at once when woken (an event, auto-reset: a wake while nobody
// waits makes the next wait return at once, and the caller looks again)
struct Waker {
  HANDLE event = nullptr, timer = nullptr;
  void init() {
    event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  }
  void wake() {
    if (event != nullptr)
      SetEvent(event);
  }
  // (the lock held on entry and on return)
  void wait_until(std::unique_lock<std::mutex>& g, Clock::time_point due) {
    const long long left = std::chrono::duration_cast<std::chrono::nanoseconds>(due - Clock::now()).count();
    if (left <= 0)
      return;
    LARGE_INTEGER when;
    when.QuadPart = -std::max<long long>(1, left / 100);
    const bool timed = timer != nullptr && SetWaitableTimer(timer, &when, 0, nullptr, nullptr, FALSE);
    g.unlock();
    if (timed) {
      const HANDLE both[2] = {event, timer};
      WaitForMultipleObjects(2, both, FALSE, 100);
    } else {
      WaitForSingleObject(event, static_cast<DWORD>(std::max<long long>(1, left / 1000000)));
    }
    g.lock();
  }
};
Waker g_presenterWaker, g_carryWaker;
void wake_waiters() {
  g_presenterWaker.wake();
  g_carryWaker.wake();
}
// a timed wait: AURORA_PRESENT_SLOTS bit 1's, or the condition variable's (today's)
void timed_wait(std::condition_variable& cv, Waker& w, std::unique_lock<std::mutex>& g, Clock::time_point due) {
  if (slots_on(1) && w.event != nullptr)
    w.wait_until(g, due);
  else
    cv.wait_until(g, due);
}
#else
struct Waker {
  void wake() {}
};
Waker g_presenterWaker, g_carryWaker;
void wake_waiters() {}
void timed_wait(std::condition_variable& cv, Waker&, std::unique_lock<std::mutex>& g, Clock::time_point due) { cv.wait_until(g, due); }
#endif

// AURORA_PACE=1 (off by default): each picture between is presented in a refresh of its own, at a fixed place in it, not as
// soon as it is drawn. Measured before (c37, 30 racers, DISPLAY1 240 Hz, ETW): of 217.5 presents/s 26.7/s fell in a refresh
// another one had (the compositor shows one a refresh), and the screen got 191. The true frame is never held. A picture
// between whose refresh already has a present waits for the next refresh's start; one whose refresh is free goes at once
// (the render worker has little room in a field: the true frame and three pictures fill most of it, so holding each to a
// fixed refresh after its true frame lost about one picture a field, measured). Held only on the render worker, just before
// its Present (its GPU work already submitted), at most one refresh, let go at once when a true frame comes to the worker.
// Paced pictures are drawn as soon as the worker is free, timed from the true frame's present as the worker made it (about
// 8 ms after Aurora's thread handed it over, c37 rays off). Nothing the race reads changes: only when pictures reach the screen.
// The refreshes: IDXGIOutput::WaitForVBlank on a thread of its own, for the monitor the window is on; without it, the
// measured refresh (240) from the true frame's present. g_phase_ms (0.3): how far into its refresh a
// held picture is presented. AURORA_PACE=2: the refreshes are timed and logged (stage log pace_vblank), nothing held.
namespace pace {
int g_mode = 0;
constexpr double g_phase_ms = 0.3, g_fallback_period_ms = 1000.0 / 240.0;
std::atomic<long long> g_vblank_ns{0};    // the last refresh seen (steady_clock ns)
std::atomic<long long> g_period_ns{0};    // its measured period
std::atomic<long long> g_vblank_count{0}; // refreshes seen (AURORA_PRESENT_OVERLAP: slots counted from the start, not from the last one)
bool g_absolute = false;
std::atomic<bool> g_true_coming{false};   // a true frame is on its way to the render worker
std::atomic<bool> g_quit{false};
// the true frame's present as the worker made it, for Aurora's thread to time the pictures after it by: how many true frames
// were handed to the worker and presented, and the last one's time and refresh
std::atomic<std::uint64_t> g_true_sent{0}, g_true_presented{0};
std::atomic<long long> g_true_ns{0};
// the render worker's own
float g_picture_fraction = 0;  // >0: the present coming is a picture between, this fraction of a field after its true frame
// the presents coming are a test's shot of a picture between (AURORA_REDRAW_SHOTS: the still, the picture, the checks): neither held nor
// a true frame (they were taken for true frames: each shot moved the true presents' count ahead of the true frames sent, and with
// AURORA_PRESENT_OVERLAP every picture after was timed from the true present before and passed)
bool g_shot_picture = false;
// AURORA_PACE_EVEN=1 (with AURORA_PRESENT_OVERLAP=1; off by default): a true frame whose GPU work comes late (the m39 frame at 1:58, rays
// 11 ms on the GPU at 240) shows as one picture held a refresh longer, its pictures between after it at their even spacing, never as
// pictures stacked behind it and then passed or cut (a jump). Its pictures are timed from when its work was done (even_from), and the
// next true frame's end waits on Aurora's thread for the late pictures still to come (the debt, at most 3/4 of a field), which each true
// frame after repays by g_even_repay_ms (0.25): the added latency goes as one picture's step about half a second later.
// g_even_least_ms (4.17, a refresh at 240): a true frame later than its usual GPU lag by less is on time (2 ms held 1219 frames for
// 275 late ones on a busy PC, most of them 2-5 ms late: m39 after run). Presentation only.
bool g_even = false;
constexpr double g_even_least_ms = kFieldMs / 4, g_even_repay_ms = 0.25;
constexpr double kLateLineMs = 2.0;  // a true frame this late or more gets its "late true frame" line (the hold's mark above is apart)
std::atomic<std::uint64_t> g_true_seq{0};  // the true frame presented last: its submit's number (aurora_timing_true_submit_seq)
long long g_true_slot = 0, g_last_slot = 0;
Clock::time_point g_true_at{};
bool g_have_true = false;
std::uint64_t g_held = 0, g_let_go = 0, g_on_time = 0, g_shifted = 0;
double g_held_ms = 0;
double g_last_hold_ms = 0;  // the last picture's hold: not part of what drawing it cost

long long now_ns() { return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count(); }

#if defined(_WIN32)
using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
void vblank_thread(HWND window) {
  SetThreadDescription(GetCurrentThread(), L"Aurora pace vblank");
  HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
  auto create = dxgi ? reinterpret_cast<CreateFactory>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
  IDXGIFactory1* factory = nullptr;
  if (create == nullptr || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
    std::fprintf(stderr, "[aurora-present] pace: no DXGI factory, refresh %.3f ms from the true frame\n", g_fallback_period_ms);
    return;
  }
  IDXGIOutput* output = nullptr;
  HMONITOR on = nullptr;
  const auto find = [&] {
    HMONITOR want = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    if (output != nullptr && want == on)
      return;
    if (output)
      output->Release(), output = nullptr;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; output == nullptr && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
      IDXGIOutput* o = nullptr;
      for (UINT i = 0; adapter->EnumOutputs(i, &o) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_OUTPUT_DESC d{};
        o->GetDesc(&d);
        if (d.Monitor == want) {
          output = o;
          std::fprintf(stderr, "[aurora-present] pace: refreshes of %ls\n", d.DeviceName);
          break;
        }
        o->Release();
      }
      adapter->Release();
    }
    on = want;
  };
  long long last = 0;
  std::vector<long long> first;
  for (std::uint64_t n = 0; !g_quit.load(std::memory_order_relaxed); ++n) {
    if (n % 512 == 0)
      find();
    if (output == nullptr || FAILED(output->WaitForVBlank())) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      continue;
    }
    const long long t = now_ns();
    if (aurora::gfx::stagelog::on())
      aurora::gfx::stagelog::note("pace_vblank", Clock::now());
    if (last != 0) {
      const long long d = t - last;
      const long long p = g_period_ns.load(std::memory_order_relaxed);
      if (p == 0) {
        first.push_back(d);
        if (first.size() == 31) {
          std::nth_element(first.begin(), first.begin() + 15, first.end());
          g_period_ns.store(first[15], std::memory_order_relaxed);
          std::fprintf(stderr, "[aurora-present] pace: refresh %.3f ms\n", first[15] / 1e6);
        }
      } else if (d > p / 2 && d < p + p / 2) {
        g_period_ns.store(p + (d - p) / 64, std::memory_order_relaxed);  // (a missed wait's double gap left out)
      }
    }
    last = t;
    g_vblank_count.fetch_add(1, std::memory_order_acq_rel);
    g_vblank_ns.store(t, std::memory_order_release);
    g_vblank_count.fetch_add(1, std::memory_order_acq_rel);
  }
  if (output)
    output->Release();
  factory->Release();
}
#endif

// the refresh a time is in, counted from a refresh seen (its boundary g_phase_ms after the vblank), and the time one begins
// (today's slots count from the last refresh seen, which moves; AURORA_PRESENT_OVERLAP counts them from the first, so that a slot kept
// from one present compares with the next present's)
struct Grid {
  long long origin = 0, period = 0, base = 0;
  long long slot(long long t) const { return base + ((t - origin) >= 0 ? (t - origin) / period : -((origin - t + period - 1) / period)); }
  long long start(long long k) const { return origin + (k - base) * period; }
};
Grid grid() {
  Grid g;
  g.period = g_period_ns.load(std::memory_order_relaxed);
  long long v = g_vblank_ns.load(std::memory_order_relaxed);
  if (g_absolute) {
    for (int tries = 0; tries < 8; ++tries) {
      const long long c1 = g_vblank_count.load(std::memory_order_acquire);
      v = g_vblank_ns.load(std::memory_order_acquire);
      const long long c2 = g_vblank_count.load(std::memory_order_acquire);
      if (c1 == c2 && (c1 & 1) == 0) {
        g.base = c1 / 2;
        break;
      }
    }
  }
#if !defined(_WIN32)
  // (render1-vk8) no refresh thread of its own here (DXGI's is Windows'): under AURORA_BACKEND=vk, the Vulkan present's shown clock
  // (VK_KHR_present_wait: the refresh a present reached the screen in), once it knows the refresh
  if (g.period <= 0 || v == 0) {
    std::uint64_t ns = 0, index = 0, period = 0;
    aurora_timing_shown(&ns, &index, &period);
    if (period > 0 && ns != 0) {
      g.period = static_cast<long long>(period);
      g.origin = static_cast<long long>(ns) + static_cast<long long>(g_phase_ms * 1e6);
      g.base = g_absolute ? static_cast<long long>(index) : 0;
      return g;
    }
  }
#endif
  if (g.period > 0 && v != 0) {
    g.origin = v + static_cast<long long>(g_phase_ms * 1e6);
  } else {
    g.period = static_cast<long long>(g_fallback_period_ms * 1e6);
    g.origin = std::chrono::duration_cast<std::chrono::nanoseconds>(g_true_at.time_since_epoch()).count();
  }
  return g;
}

// VRR in use (screen/vrr.hpp): the screen refreshes when a present comes, so a picture between goes out at its own moment after its
// true frame's present (not in a refresh of the screen's fixed grid, which is no longer there), and no present goes out sooner after
// the one before than the screen's shortest refresh and a little: a sooner one would tear. A true frame is held for that alone.
// (Never while the CRT beam simulator is wanted: VRR is held off then, gfx/crt.hpp.)
Clock::time_point g_vrr_last{};
std::uint64_t g_vrr_presents = 0, g_vrr_held = 0, g_vrr_gap_held = 0;
double g_vrr_held_ms = 0;
// the presents' spacing as made (ms between one and the next within a field: mean, spread, least, most)
std::uint64_t g_vrr_gaps = 0;
double g_vrr_gap_sum = 0, g_vrr_gap_squares = 0, g_vrr_gap_least = 1e9, g_vrr_gap_most = 0;
bool even_from(Clock::time_point now, Clock::time_point& from, double& late_ms);
void vrr_hold(float fraction) {
  const auto now = Clock::now();
  Clock::time_point target = now;
  if (fraction > 0 && g_have_true) {
    Clock::time_point from;
    double late_ms = 0;
    even_from(now, from, late_ms);
    target = std::max(target, std::min(from + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(fraction * kFieldMs)),
                                       now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(kFieldMs / 2))));
  }
  const double max_hz = aurora::screen::vrr::display().max_hz;
  if (max_hz > 0 && g_vrr_last != Clock::time_point{} && now - g_vrr_last < std::chrono::milliseconds(17)) {
    const auto soonest = g_vrr_last + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(1000.0 / max_hz * 1.02));
    if (soonest > target) {
      target = soonest;
      ++g_vrr_gap_held;
    }
  }
  if (target > now) {
    wait_until(target);
    const double held = std::chrono::duration<double, std::milli>(Clock::now() - now).count();
    ++g_vrr_held;
    g_vrr_held_ms += held;
    if (fraction > 0)
      g_last_hold_ms = held;  // (not part of what drawing the picture cost)
  }
  ++g_vrr_presents;
  const auto made = Clock::now();
  if (g_vrr_last != Clock::time_point{} && made - g_vrr_last < std::chrono::milliseconds(17)) {
    const double gap = std::chrono::duration<double, std::milli>(made - g_vrr_last).count();
    ++g_vrr_gaps, g_vrr_gap_sum += gap, g_vrr_gap_squares += gap * gap;
    g_vrr_gap_least = std::min(g_vrr_gap_least, gap), g_vrr_gap_most = std::max(g_vrr_gap_most, gap);
  }
  g_vrr_last = made;
}

void before_present() {
  if (g_shot_picture)
    return;
  const float fraction = g_picture_fraction;
  const bool vrr = aurora::screen::vrr::in_use();
  if (vrr)
    vrr_hold(fraction);
  const auto now = Clock::now();
  const long long t = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
  if (fraction <= 0) {
    // a true frame (or anything not a picture between): never held
    g_true_at = now;
    g_have_true = true;
    g_true_coming.store(false, std::memory_order_relaxed);
    const Grid g = grid();
    g_true_slot = g_last_slot = g.slot(t);
    g_true_ns.store(t, std::memory_order_relaxed);
    g_true_seq.store(aurora_timing_true_submit_seq(), std::memory_order_relaxed);
    g_true_presented.fetch_add(1, std::memory_order_release);
    if (slots_on(1))
      wake_waiters();  // (the pictures after it are timed from it)
    return;
  }
  if (!g_have_true || g_mode != 1 || vrr)
    return;
  // the refresh it is in, if no present has it yet; else the next one's start (the render worker has little room in a field:
  // a hold only when the picture would share a refresh, and never past the next one)
  const Grid g = grid();
  const long long period = g.period;
  const long long after = 1;
  const long long here = g.slot(t);
  if (here > g_last_slot) {
    ++g_on_time;
    g_last_slot = here;
    return;
  }
  const long long want = g_last_slot + 1;
  const long long begin = g.start(want);
  const long long until = std::min(begin, t + period);
  const auto due = now + std::chrono::nanoseconds(until - t);
  // (let go at once for a true frame coming)
  const bool let_go = sleep_then_spin(due, &g_true_coming);
  const auto end = Clock::now();
  ++g_held;
  g_let_go += let_go ? 1 : 0;
  g_shifted += let_go ? 0 : 1;  // held to the next refresh's start
  g_last_hold_ms = std::chrono::duration<double, std::milli>(end - now).count();
  g_held_ms += g_last_hold_ms;
  g_last_slot = std::max(want, g.slot(std::chrono::duration_cast<std::chrono::nanoseconds>(end.time_since_epoch()).count()));
  if (aurora::gfx::stagelog::on())
    aurora::gfx::stagelog::note("pace_hold", now, static_cast<std::uint64_t>(after));
}

Clock::time_point true_at() { return Clock::time_point(std::chrono::nanoseconds(g_true_ns.load(std::memory_order_relaxed))); }

// AURORA_PRESENT_OVERLAP's pictures are timed from the true frame's present as the worker made it
Clock::time_point overlap_from() { return true_at(); }

// The moment the pictures between of the true frame presented last are timed from (overlap_from), and how late its GPU work came
// past the usual lag (`late_ms`, 0 when on time or not known yet). AURORA_PACE_EVEN: `from` moves by that, and false while the frame
// is already late and not done (the caller looks again shortly). Without it the moment is today's and `late_ms` only for the log.
bool even_from(Clock::time_point now, Clock::time_point& from, double& late_ms) {
  from = overlap_from();
  late_ms = 0;
  const std::uint64_t seq = g_true_seq.load(std::memory_order_relaxed);
  if (seq == 0)
    return true;
  if (aurora_timing_true_done_seq() >= seq) {
    const double excess = static_cast<double>(aurora_timing_true_excess_ns()) / 1e6;  // (the newest done's: this one)
    if (excess >= kLateLineMs)
      late_ms = excess;
    if (g_even && excess >= g_even_least_ms)
      from += std::chrono::nanoseconds(static_cast<long long>(excess * 1e6));
    return true;
  }
  if (!g_even)
    return true;
  const double usual = static_cast<double>(aurora_timing_true_gpu_lag_ns()) / 1e6;
  return std::chrono::duration<double, std::milli>(now - true_at()).count() < usual + g_even_least_ms;
}

void start(void* window, bool overlap) {
  const char* v = std::getenv("AURORA_PACE");
  g_mode = v != nullptr ? std::atoi(v) : 0;
  if (const char* e = std::getenv("AURORA_PACE_EVEN"); e != nullptr && e[0] == '1' && overlap) {
    g_even = true;
    std::fprintf(stderr, "[aurora-present] pace: even (AURORA_PACE_EVEN=1): a true frame late on the GPU by %.2f ms or more has its pictures "
                 "between timed from its end; the late pictures go before the next true frame, %.2f ms of that repaid a field\n",
                 g_even_least_ms, g_even_repay_ms);
  }
  if (overlap) {
    g_absolute = true;
    std::fprintf(stderr, "[aurora-present] overlap: pictures between go on while the next frame decodes, timed from the true present\n");
  }
  if (g_mode != 1 && g_mode != 2) {
    g_mode = 0;
    if (overlap)
      aurora::gfx::g_beforePresent = before_present;  // (the true frame's present time, nothing held)
    return;
  }
  aurora::gfx::g_beforePresent = before_present;
#if defined(_WIN32)
  std::thread(vblank_thread, static_cast<HWND>(window)).detach();
#endif
  std::fprintf(stderr, "[aurora-present] pace: AURORA_PACE=%d, a held picture at %.2f ms into its refresh\n", g_mode, g_phase_ms);
}
} // namespace pace

struct Picture {
  std::vector<std::uint8_t> rgba;
  std::uint32_t width = 0, height = 0;
  std::uint64_t copy = 0;
};

struct State {
  // settings (fixed after start)
  // (the game's main memory: gx::recomp's view, set at the start; GX_AURORA_RAM_BASE moves it, on the stream's thread)
  std::string data_dir, shot_prefix, log_path;
  std::vector<std::uint64_t> shots;
  std::uint32_t width = 640, height = 528, most_behind = 4, scale = 1;
  // (render1-pace2, main 2026-11-25) THE HOLD's BOUND once Aurora is up: TRUE frames waiting (pictures between not counted,
  // so 240 has the same reach as 60), the same with a window and without. 6 = the catch-up's reach (most_waiting_to_draw,
  // 3) + 1 (the catch-up counts the frames behind the one it took) + 2 (the frames a PC that only just keeps up at 60 is
  // handed during one drawn frame, < 33 ms). So the picture is never more than ~6 frames behind the game; a held game
  // means the PC cannot keep up even leaving out every other frame (p-w2, the Vega at 30 in view: 15 drawn + 15 left out
  // a second, ~67 ms a pair). Before that bound the old ones held at 178-303 frames (3-5 s) behind with no window, and
  // at 1 GB with one. AURORA_MOST_BEHIND=<n> (tests) sets it. most_behind above is the bound while Aurora starts.
  std::uint32_t hold_true_frames = 6;
  void* window = nullptr;
  std::atomic<bool> fatal{false};  // a fatal error of Aurora's: its thread is parked, never joined, Aurora never shut down
  // the bytes waiting at most: the bound on what falling behind costs. A race frame is about 2.4 MB with its lists in
  // place (course 37, 30 racers). Into the host's window a stop leaves the player without a picture, so it holds more:
  // about 7 s of a thread of Aurora's stuck, against about 2 s.
  static constexpr std::size_t most_bytes_behind = 256u << 20;
  static constexpr std::size_t most_bytes_behind_window = 1024u << 20;
  std::size_t bytes_waiting = 0;  // (under lock)
  std::uint64_t next_position = 0;  // the GPU thread's: aurora_present_frame_at's
  std::uint64_t next_request = 0, next_newest = 0;  // the GPU thread's: aurora_present_frame_request's
  // AURORA_REDRAW: the requests not yet taken, oldest first, each with the stream's position when it came (under lock), and
  // what became of them. More than one: a request is made at its step's start, before that step's list is drawn, and a true
  // frame is shown about 20 ms after its tick, past the next step's request (c37, 30 racers, 240); one slot lost the older.
  struct RedrawWaiting {
    std::shared_ptr<aurora::gx::redraw::Request> request;
    std::uint64_t position = 0;
    std::uint64_t serial = 0;  // aurora_present_redraw's calls, counted from 1 (the host counts the same calls)
  };
  std::deque<RedrawWaiting> redraw_requests;
  static constexpr std::size_t kRedrawMostWaiting = 4;
  std::atomic<std::uint64_t> redraw_generation{0};
  std::atomic<std::uint64_t> redraw_drawn{0}, redraw_stale{0};
  // AURORA_PRESENT_OVERLAP=1: the held frame's pictures between go on while the next frame decodes, asked by a thread of their own (the
  // carry: the request, its next picture, the true frame it is of), until that frame's stream is decoded (under lock)
  struct Carry {
    std::shared_ptr<aurora::gx::redraw::Request> request;
    std::size_t next = 0;
    std::uint64_t copy = 0, held = 0, sent = 0;
    Clock::time_point taken{}, last_true{};
    bool asked = false;  // a picture of it was asked (AURORA_PRESENT_SLOTS: the next is not the held frame's first)
  } carry;
  bool carry_on = false, carry_stop = false;
  std::condition_variable carry_wake;
  std::uint64_t overlap_carried = 0, overlap_asked = 0, overlap_passed = 0, overlap_busy = 0, overlap_cut = 0;  // (under lock)
  std::uint64_t drain_asked = 0;  // (under lock) of overlap_asked, those asked at the next frame's drain
  FILE* picture_log = nullptr;    // (the presenter's test log, the pictures' rows: read by the drain's asks too)
  std::atomic<std::uint64_t> overlap_stale{0};
  std::uint64_t redraw_asked = 0, redraw_busy = 0, redraw_passed = 0, redraw_no_request = 0, redraw_far = 0, redraw_old = 0;
  // row 16 (CUTOUT E): AURORA_REDRAW_SERIAL=1 pairs a request with its frame by the FRAME END record's serial, not the stream's
  // byte position; the check (under lock): pairings decided, and those the byte position would have decided otherwise
  bool redraw_serial = false;
  std::uint64_t redraw_serial_pairs = 0, redraw_serial_differ = 0, redraw_serial_frames = 0, redraw_serial_own = 0;
  // what a picture between costs on the render worker, lately (learnt from the pictures drawn: draw_between; estimates_back)
  static constexpr double kCostStartMs = 2.0, kCostFirstStartMs = 2.6;
  std::atomic<double> redraw_cost_ms{kCostStartMs};
  std::atomic<double> redraw_cost_first_ms{kCostFirstStartMs};  // AURORA_PRESENT_SLOTS: a held frame's first picture (it records the bundles)
  std::uint64_t redraw_last_held = 0;  // (the render worker's) the held frame its last picture was of
  double redraw_cost_sum = 0, redraw_cost_most = 0;
  double redraw_queue_wait_sum = 0;  // (the render worker's) the pictures' waits for the present before on the screen
  std::vector<std::uint64_t> redraw_cpu;  // (the render worker's) each picture between's own CPU, thread::thread_cpu_cycles' units
  Clock::time_point t0;

  // the GPU thread's frame being built (moved into the queue at each copy). (render1-a3s17) UNDER `lock`: Aurora's thread takes
  // the pieces put so far to walk them before the copy when no frame waits (open_begun), the pipelined decode
  std::vector<aurora::fzr::tlist::Piece> buildingLists;  // (nogxW, P5: the typed list's pieces put so far and not yet taken)
  std::size_t buildingListBytes = 0;
  bool buildingListCover = false;
  bool buildingListKeep = false;
  bool open_begun = false;   // (under lock) Aurora's thread began the frame being built: some of its pieces taken and walked
  bool walker_idle = false;  // (under lock) Aurora's thread waits with no frame queued: a put wakes it
  std::uint64_t last_copy = 0;  // (under lock) the copy of the last frame handed over (the open frame's is the next)
  std::uint64_t early_frames = 0, early_pieces = 0, early_bytes = 0, early_rest = 0;  // (Aurora's thread) frames begun early, what was walked early, their tails' pieces

  std::mutex lock;  // the queue, the pictures, the counters below it
  std::condition_variable wake;
  std::deque<Frame> queue;
  bool quit = false;
  Picture ready, front;
  bool fresh = false;
  AuroraPresentStats stats{};
  std::thread thread;
  std::atomic<bool> running{false};
  std::atomic<bool> stopped{false};
  bool up = false;  // (under lock) Aurora took its first frame: the tight bound over the WHOLE queue from then on
  // (render1-pace3) the first drain: from the first take until the whole queue is down to hold_true_frames true frames
  Clock::time_point first_take_at{};
  std::size_t first_take_queue = 0, first_take_true = 0;
  std::uint64_t first_take_held_ns = 0;
  bool first_drained = false;
  Clock::time_point held_since{};  // (under lock) the game's open wait over the bound began here; {} when none is open
  std::vector<double> feed_ms, present_ms, readback_ms;
  std::uint64_t frames_kept_whole = 0;  // (render1-a4o/a4q) true frames left out that keep a picture: their kept tiles drawn
  std::uint64_t keep_copy = 0, last_not_drawn_copy = 0;  // (the last such kept frame; the last true frame left out)
  int keep_watch = 0;  // true frames after a kept one still told (drawn or left out): the neighbours
  std::uint64_t frames_not_drawn = 0;  // (Aurora's thread) into the host's window: decoded, not drawn, to catch up
  // aurora_present_decoded: the frames handed over whose reading of main memory is over (stored by Aurora's thread after a
  // frame's drain; a catch-up's with the next frame drawn)
  std::atomic<std::uint64_t> decoded{0};
  // (under lock) the handed place of the last frame Aurora's thread took from the queue: until `decoded` reaches it, that
  // thread may still read main memory for it, stopped or not (render1-pace: aurora_present_decoded)
  std::uint64_t taken_handed = 0;
  // (render1-pace) the bound's hold: frames taken from the queue (under lock), told by taken_cv; the game's waits at the
  // bound (under lock): their count and their time, all and in the second being counted (aurora_present_frame's line)
  std::uint64_t taken_count = 0;
  std::condition_variable taken_cv;
  std::uint64_t held_waits = 0, held_ns = 0, held_most_ns = 0;
  // the frame Aurora's thread decodes now (its own: the drain's hold says which)
  std::uint64_t feeding_copy = 0;
  // the late true frames seen by the pictures' timing (under lock): the last one's submit number and lateness, and the counts
  std::uint64_t late_seq = 0, late_true = 0;
  double late_ms = 0, late_most_ms = 0;
  // AURORA_PACE_EVEN: the debt (ms) the late pictures put on the next true frames' ends, and the holds it made (under lock)
  double even_debt_ms = 0, even_hold_ms = 0;
  std::uint64_t even_debt_seq = 0, even_holds = 0;
  std::condition_variable drain_wake;  // (nobody notifies it: the hold's short timed waits)
};
State* s = nullptr;

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }
double us_since(Clock::time_point t) { return std::chrono::duration<double, std::micro>(t - s->t0).count(); }

// A true frame its pictures' timing found late on the GPU (pace::even_from's late_ms): counted once, a line for the first ones (under lock)
void note_late_true(double late_ms, std::uint64_t copy) {
  if (late_ms <= 0)
    return;
  const std::uint64_t seq = pace::g_true_seq.load(std::memory_order_relaxed);
  if (seq == s->late_seq)
    return;
  s->late_seq = seq;
  s->late_ms = late_ms;
  ++s->late_true;
  s->late_most_ms = std::max(s->late_most_ms, late_ms);
  if (event_line(EvLateTrue))
    std::fprintf(stderr, "[aurora-present] late true frame: step %s (copy %llu): its GPU work done %.2f ms past the usual %.2f ms%s\n",
                 StepText(aurora::gx::rt::step_of(copy)).text, static_cast<unsigned long long>(copy), late_ms,
                 static_cast<double>(aurora_timing_true_gpu_lag_ns()) / 1e6, pace::g_even ? "; its pictures between timed from then" : "");
}

#if AURORA_TSAMPLE
// (render1-vk18) AURORA_THREAD_SAMPLE=<file> (a measuring tool, off by default; Linux only, where perf is not open to a user):
// Aurora's thread sampled by a wall-clock timer of its own (every AURORA_THREAD_SAMPLE_US, default 1000 us), from the frame taken
// AURORA_THREAD_SAMPLE_FROM (default copy 1200) for AURORA_THREAD_SAMPLE_N samples (default 20000). Each sample: the part it is in
// (the last stall mark passed: gfx/stall.hpp's order) and its instruction with up to 15 callers, unwound from the modules' own
// tables. Written once full, with /proc/self/maps, as S,<mark>,<pc>;<caller>;... rows (resolved off the machine).
namespace tsample {
struct Sample {
  std::uint8_t part = 0, n = 0;
  std::uintptr_t pc[16]{};
};
Sample* g_buf = nullptr;
std::atomic<std::uint32_t> g_n{0};
std::uint32_t g_cap = 0;
timer_t g_timer{};
bool g_armed = false, g_done = false;
void on_sample(int, siginfo_t*, void* ctx) {
  const int saved = errno;
  const std::uint32_t i = g_n.fetch_add(1, std::memory_order_relaxed);
  if (i < g_cap) {
    namespace st = aurora::gfx::stall;
    Sample& o = g_buf[i];
    int part = 0;
    for (int m = 1; m < st::Count; ++m)
      if (st::g_at[m] > st::g_at[part])
        part = m;
    o.part = static_cast<std::uint8_t>(part);
    const auto rip = static_cast<std::uintptr_t>(static_cast<ucontext_t*>(ctx)->uc_mcontext.gregs[REG_RIP]);
    void* frames[24];
    const int k = backtrace(frames, 24);
    int from = 2;  // (this handler, the signal's return frame, then the interrupted code)
    for (int j = 0; j < k; ++j)
      if (reinterpret_cast<std::uintptr_t>(frames[j]) == rip) {
        from = j + 1;
        break;
      }
    o.pc[0] = rip;
    int n = 1;
    for (int j = from; j < k && n < 16; ++j)
      o.pc[n++] = reinterpret_cast<std::uintptr_t>(frames[j]);
    o.n = static_cast<std::uint8_t>(n);
  }
  errno = saved;
}
const char* path() noexcept {
  static const char* v = std::getenv("AURORA_THREAD_SAMPLE");
  return v != nullptr && v[0] != '\0' ? v : nullptr;
}
std::uint64_t env_or(const char* name, std::uint64_t fallback) {
  const char* v = std::getenv(name);
  return v != nullptr && v[0] != '\0' ? std::strtoull(v, nullptr, 10) : fallback;
}
// Aurora's thread, at each frame taken
void at_take(std::uint64_t copy) {
  if (g_done || path() == nullptr)
    return;
  if (!g_armed) {
    if (copy < env_or("AURORA_THREAD_SAMPLE_FROM", 1200))
      return;
    g_cap = static_cast<std::uint32_t>(env_or("AURORA_THREAD_SAMPLE_N", 20000));
    g_buf = new Sample[g_cap];
    void* warm[4];
    (void)backtrace(warm, 4);  // (the unwinder loaded before the first signal)
    struct sigaction sa{};
    sa.sa_sigaction = on_sample;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPROF, &sa, nullptr);
    struct sigevent ev{};
    ev.sigev_notify = SIGEV_THREAD_ID;
    ev.sigev_signo = SIGPROF;
    ev._sigev_un._tid = static_cast<pid_t>(syscall(SYS_gettid));
    const long us = static_cast<long>(env_or("AURORA_THREAD_SAMPLE_US", 1000));
    struct itimerspec it{};
    it.it_interval.tv_sec = us / 1000000, it.it_interval.tv_nsec = (us % 1000000) * 1000;
    it.it_value = it.it_interval;
    if (timer_create(CLOCK_MONOTONIC, &ev, &g_timer) != 0 || timer_settime(g_timer, 0, &it, nullptr) != 0) {
      std::fprintf(stderr, "[tsample] the timer was not made (errno %d): no samples\n", errno);
      g_done = true;
      return;
    }
    g_armed = true;
    std::fprintf(stderr, "[tsample] Aurora's thread sampled every %ld us from copy %llu, %u samples\n", us,
                 static_cast<unsigned long long>(copy), g_cap);
    return;
  }
  if (g_n.load(std::memory_order_relaxed) < g_cap)
    return;
  timer_delete(g_timer);
  g_done = true;
  FILE* f = std::fopen(path(), "wb");
  if (f == nullptr)
    return;
  std::fprintf(f, "# Aurora's thread samples, to copy %llu\n", static_cast<unsigned long long>(copy));
  for (std::uint32_t i = 0; i < g_cap; ++i) {
    std::fprintf(f, "S,%u,", g_buf[i].part);
    for (int j = 0; j < g_buf[i].n; ++j)
      std::fprintf(f, j ? ";%llx" : "%llx", static_cast<unsigned long long>(g_buf[i].pc[j]));
    std::fprintf(f, "\n");
  }
  if (FILE* m = std::fopen("/proc/self/maps", "rb")) {
    char line[1024];
    while (std::fgets(line, sizeof line, m) != nullptr)
      std::fprintf(f, "M,%s", line);
    std::fclose(m);
  }
  std::fclose(f);
  std::fprintf(stderr, "[tsample] %u samples written to %s at copy %llu\n", g_cap, path(), static_cast<unsigned long long>(copy));
}
} // namespace tsample
#endif

// FAULT 6's STALL LINE (gfx/stall.hpp; render1 plan 2.1 fault 6, main 01:26: always on). Aurora's thread, at each frame taken: a gap
// over 100 ms since the take before gets ONE line with the frame before's parts, by its marks (a part whose mark the frame did
// not reach, as a frame decoded and not drawn: "-"); the render worker's longest acquire and present in the gap; the frame now,
// the frames waiting behind it, and how far the worker's ended true frames are behind those handed. 40 lines a run at most; the
// run's end says the count and the worst with the part that held it.
struct StallTotals {
  std::uint64_t count = 0, said = 0;
  double worst_ms = 0;
  std::uint64_t worst_copy = 0;
  const char* worst_part = "";
  double worst_part_ms = 0;
} g_stall;
constexpr double kStallMs = 100.0;
constexpr std::uint64_t kStallLines = 40;
// (render1-vk15) AURORA_THREAD_PARTS=1: Aurora's thread's parts a frame, one line every AURORA_THREAD_PARTS_N frames taken (default
// 600). (render1-vk33) The line also says the thread's own CPU a frame (Linux: its CPU clock; elsewhere -1), the part of "then to
// the next take" spent walking the next frame early (the pipelined decode), and the frames taken with frames waiting behind them
// (behind) and taken begun (decoded ahead): "drain/decode" alone is only the part of a frame's decode done after its take.
bool parts_on() noexcept {
  static const bool on = [] {
    const char* v = std::getenv("AURORA_THREAD_PARTS");
    return v != nullptr && v[0] == '1';
  }();
  return on;
}
double g_partsEarlyMs = 0;                       // (Aurora's thread only) the early walks' wall ms since the last line
std::uint64_t g_partsBehind = 0, g_partsBegun = 0;  // frames taken with frames waiting behind / begun, since the last line
double thread_cpu_ms() noexcept {
#if defined(__linux__)
  timespec t{};
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) == 0)
    return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) / 1e6;
#endif
  return -1.0;
}
void stall_line(std::uint64_t copy, std::size_t waiting, Clock::time_point now) {
  namespace st = aurora::gfx::stall;
  const Clock::time_point took = st::g_at[st::Take];
#if AURORA_TSAMPLE
  tsample::at_take(copy);
#endif
  const auto acquire = st::g_acquireNs.exchange(0, std::memory_order_relaxed);
  const auto present = st::g_presentNs.exchange(0, std::memory_order_relaxed);
  st::g_at[st::Take] = now;
  if (took == Clock::time_point{})
    return;
  const double gap = ms(now - took);
  // (render1-vk15) AURORA_THREAD_PARTS=1: every frame's parts summed (parts_on above; Aurora's thread: where a slow machine's frame
  // goes; the stall lines below see only frames over 100 ms)
  const bool partsOn = parts_on();
  if (partsOn)
    g_partsBehind += waiting != 0 ? 1u : 0u;
  if (gap <= kStallMs && !partsOn)
    return;
  // the frame before's parts in its order; a mark older than its take was not reached by it
  static constexpr const char* kName[st::Count] = {"take", "feed", "drain/decode", "finish", "hand to the worker", "events",
                                                   "wait on the worker (the next frame's slot)", "begin", "after the present"};
  double part[st::Count] = {};
  bool reached[st::Count] = {};
  Clock::time_point from = took;
  for (int m = st::Fed; m < st::Count; ++m) {
    reached[m] = st::g_at[m] >= took && st::g_at[m] <= now;
    if (!reached[m])
      continue;
    part[m] = ms(st::g_at[m] - from);
    from = st::g_at[m];
  }
  const double tail = ms(now - from);  // (the loop's top, or the last mark reached, to this take: the wait for a frame and the redraw)
  if (partsOn) {
    static double sum[st::Count + 1] = {}, total = 0;
    static std::uint64_t frames = 0;
    for (int m = st::Fed; m < st::Count; ++m)
      sum[m] += part[m];
    sum[st::Count] += tail, total += gap, ++frames;
    static const std::uint64_t window = [] {
      const char* v = std::getenv("AURORA_THREAD_PARTS_N");
      const long n = v != nullptr ? std::strtol(v, nullptr, 10) : 600;
      return static_cast<std::uint64_t>(n > 0 ? n : 600);
    }();
    static double cpu0 = thread_cpu_ms();
    if (frames == window) {
      char line[512];
      int n = 0;
      for (int m = st::Fed; m < st::Count && n < static_cast<int>(sizeof line); ++m)
        n += std::snprintf(line + n, sizeof line - n, "%s %.2f, ", kName[m], sum[m] / frames);
      const double cpu = thread_cpu_ms();
      std::fprintf(stderr, "[parts] Aurora's thread, the last %llu frames taken (to copy %llu): %.2f ms a frame: %sthen to the next take %.2f "
                   "(of it walking the next frame early %.2f); the thread's CPU %.2f ms a frame; taken behind %llu, taken begun %llu\n",
                   static_cast<unsigned long long>(frames), static_cast<unsigned long long>(copy), total / frames, line,
                   sum[st::Count] / frames, g_partsEarlyMs / frames, cpu >= 0 ? (cpu - cpu0) / frames : -1.0,
                   static_cast<unsigned long long>(g_partsBehind), static_cast<unsigned long long>(g_partsBegun));
      cpu0 = cpu;
      g_partsEarlyMs = 0, g_partsBehind = 0, g_partsBegun = 0;
      std::fill(std::begin(sum), std::end(sum), 0.0), total = 0, frames = 0;
    }
  }
  if (gap <= kStallMs)
    return;
  int most = -1;
  for (int m = st::Fed; m < st::Count; ++m)
    if (reached[m] && (most < 0 || part[m] > part[most]))
      most = m;
  const bool tailMost = most < 0 || tail > part[most];
  const char* held = tailMost ? "the wait for the next frame (and the redraw's pictures between)" : kName[most];
  const double heldMs = tailMost ? tail : part[most];
  ++g_stall.count;
  if (gap > g_stall.worst_ms)
    g_stall.worst_ms = gap, g_stall.worst_copy = copy, g_stall.worst_part = held, g_stall.worst_part_ms = heldMs;
  if (g_stall.said >= kStallLines)
    return;
  ++g_stall.said;
  char parts[768];
  int n = 0;
  for (int m = st::Fed; m < st::Count && n < static_cast<int>(sizeof parts); ++m) {
    if (reached[m] && m == st::Begun)  // (its two waits: the frame slot the worker gives back, the staging buffer the GPU's map gives)
      n += std::snprintf(parts + n, sizeof parts - n, "%s %.1f (the frame slot %.1f, the staging buffer's map %.1f), ", kName[m], part[m],
                         ms(st::g_slotWait), ms(st::g_stagingWait));
    else if (reached[m])
      n += std::snprintf(parts + n, sizeof parts - n, "%s %.1f, ", kName[m], part[m]);
    else
      n += std::snprintf(parts + n, sizeof parts - n, "%s -, ", kName[m]);
  }
  const std::uint64_t handed = aurora::gfx::frames_ended(), ended = st::g_workerFrame.load(std::memory_order_relaxed);
  std::fprintf(stderr, "[stall] at copy %llu: %.1f ms since the frame before was taken (held by %s, %.1f ms); its parts ms: %sthen to this "
               "take %.1f; the render worker's longest acquire %.2f, present %.2f ms; %zu frames waiting behind this one; the worker has ended "
               "%llu of %llu true frames handed\n", static_cast<unsigned long long>(copy), gap, held, heldMs, parts, tail,
               static_cast<double>(acquire) / 1e6, static_cast<double>(present) / 1e6, waiting, static_cast<unsigned long long>(ended),
               static_cast<unsigned long long>(handed));
}

// ONE LINE A SECOND, NEVER CAPPED (nogxF, main 2026-11-23: the owner's "the game suddenly dropped in FPS" could not be placed in
// time: the event lines are capped at 10 a minute). Aurora's thread, at each frame it takes: every second the frames taken, the
// true pictures and the pictures between shown, the frames not drawn (catch-ups), the true frames late on the GPU, and the
// longest wait between two frames taken (a stall of the game or of this thread). AURORA_PRESENT_SECONDS=0: none
void second_line(std::uint64_t copy, Clock::time_point now) {
  static const bool on = [] {
    const char* v = std::getenv("AURORA_PRESENT_SECONDS");
    return !(v != nullptr && v[0] == '0');
  }();
  static Clock::time_point from{}, last{};
  static double worst = 0;
  static std::uint64_t n = 0, frames = 0, drawn0 = 0, not0 = 0, late0 = 0, presTrue0 = 0, presBetween0 = 0;
  if (!on)
    return;
  if (last != Clock::time_point{})
    worst = std::max(worst, ms(now - last));
  last = now;
  ++frames;
  if (from != Clock::time_point{} && now - from < std::chrono::seconds(1))
    return;
  std::uint64_t drawn, late;
  {
    std::lock_guard g{s->lock};
    drawn = s->stats.frames_drawn, late = s->late_true;
  }
  const std::uint64_t presTrue = aurora::gfx::presented(false), presBetween = aurora::gfx::presented(true);
  if (from != Clock::time_point{})
    // (render1-b8b: "presented" is what the surface took, gfx::presented: the pictures between are the redraw's, drawn on the render
    // worker; "the host's between" counts only frames the host handed as pictures between, which the redraw route never hands)
    std::fprintf(stderr, "[aurora-present] second %llu (copy %llu, %.2f s): %llu frames taken, drawn %llu true, presented %llu true + %llu "
                 "between, the host's between %llu, not drawn %llu, late true frames %llu, the longest wait for a frame %.1f ms\n",
                 static_cast<unsigned long long>(++n), static_cast<unsigned long long>(copy), ms(now - from) / 1000.0,
                 static_cast<unsigned long long>(frames), static_cast<unsigned long long>(drawn - drawn0),
                 static_cast<unsigned long long>(presTrue - presTrue0), static_cast<unsigned long long>(presBetween - presBetween0),
                 0ull, static_cast<unsigned long long>(s->frames_not_drawn - not0),
                 static_cast<unsigned long long>(late - late0), worst);
  if (from != Clock::time_point{} && n % 10 == 0)
    aurora::thread::times_line(("at second " + std::to_string(n)).c_str());  // (AURORA_THREAD_TIMES=1: each 10 s's CPU by thread)
  from = now, worst = 0, frames = 0, drawn0 = drawn, not0 = s->frames_not_drawn, late0 = late;
  presTrue0 = presTrue, presBetween0 = presBetween;
}

// AURORA_STAGELOG: what the presenter chose about the pictures between (pk_* rows: a moment, a length in us, a number), for
// tool/slots.py to say why a picture slot stayed empty. Reads and writes nothing else.
void pk(const char* what, Clock::time_point at, double dur_us, std::uint64_t value) {
  if (!aurora::gfx::stagelog::on())
    return;
  const auto us = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(at.time_since_epoch()).count());
  aurora::gfx::stagelog::row(what, us, dur_us > 0 ? static_cast<std::uint64_t>(dur_us) : 0, value);
}
// a request's pictures in one number: count * 1000000 + each of the first three fractions in hundredths
std::uint64_t pk_request(const aurora::gx::redraw::Request& r) {
  std::uint64_t v = r.pictures.size() * 1000000ull;
  for (std::size_t i = 0; i < r.pictures.size() && i < 3; ++i)
    v += static_cast<std::uint64_t>(std::lround(std::clamp(r.pictures[i].fraction, 0.0f, 0.99f) * 100.0f)) * (i == 0 ? 10000 : i == 1 ? 100 : 1);
  return v;
}

// The recent times the medians are of, not all of them: the stats are read every frame into the host's window, and a
// session lasts for hours.
void keep_time(std::vector<double>& times, double value) {
  constexpr std::size_t most = 8192;
  if (times.size() >= most)
    times.erase(times.begin(), times.begin() + most / 2);
  times.push_back(value);
}

double median(std::vector<double> v) {
  if (v.empty())
    return 0;
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  return v[v.size() / 2];
}

// The guest's RAM as Aurora's seam asks for it: an address in any of RAM's segments, the bytes there and how many
// follow. Read only.
#ifdef _WIN32
DWORD s_aurora_thread_id = 0;
#endif
#ifdef _WIN32
// AURORA_CRASH_TRACE=1 (a test): the stack of an abort, a terminate or an access violation, as symbols, on stderr
void print_stack(const char* what) {
  std::fprintf(stderr, "[aurora-present] %s, thread %lu:\n", what, GetCurrentThreadId());
  HANDLE process = GetCurrentProcess();
  SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
  SymInitialize(process, nullptr, TRUE);
  void* frames[48];
  const USHORT n = CaptureStackBackTrace(1, 48, frames, nullptr);
  for (USHORT i = 0; i < n; ++i) {
    char buffer[sizeof(SYMBOL_INFO) + 256] = {};
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buffer);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    DWORD64 off = 0;
    IMAGEHLP_LINE64 line{};
    line.SizeOfStruct = sizeof(line);
    DWORD loff = 0;
    const bool has = SymFromAddr(process, reinterpret_cast<DWORD64>(frames[i]), &off, sym);
    const bool hasl = SymGetLineFromAddr64(process, reinterpret_cast<DWORD64>(frames[i]), &loff, &line);
    std::fprintf(stderr, "  %p %s+0x%llx %s:%lu\n", frames[i], has ? sym->Name : "?", static_cast<unsigned long long>(off),
                 hasl ? line.FileName : "", hasl ? line.LineNumber : 0ul);
  }
  std::fflush(stderr);
}
void install_crash_trace() {
  const char* v = std::getenv("AURORA_CRASH_TRACE");
  if (v == nullptr || v[0] != '1')
    return;
  std::signal(SIGABRT, [](int) { print_stack("abort"); });
  std::set_terminate([] { print_stack("terminate"); std::_Exit(3); });
  AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* e) -> LONG {
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code == 0xE06D7363) {
      // (a C++ throw, at the throw with its whole stack: one that leaves a noexcept function ends the process in terminate)
      static std::atomic<int> throws{0};
      if (throws.fetch_add(1) < 4)
        print_stack("C++ throw");
      return EXCEPTION_CONTINUE_SEARCH;
    }
    if (code == EXCEPTION_ACCESS_VIOLATION || code == 0xC0000409 || code == EXCEPTION_STACK_OVERFLOW) {
      // (the game's own code faults on purpose only on Dolphin's threads with fastmem: this reports the first few)
      static std::atomic<int> reports{0};
      if (GetCurrentThreadId() == s_aurora_thread_id && reports.fetch_add(1) < 3)
        print_stack("exception on Aurora's thread");
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
}
#else
void install_crash_trace() {}
#endif

// AURORA_REDRAW_SHOTS=a,b,c (a test, in order): a picture between from each of those copies on, to a file; each at the first picture
// from that copy on (the render worker's)
const std::vector<std::uint64_t>& redraw_shots() {
  static const std::vector<std::uint64_t> shots = [] {
    std::vector<std::uint64_t> out;
    if (const char* v = std::getenv("AURORA_REDRAW_SHOTS"))
      for (const char* at = v; *at != 0;) {
        char* end = nullptr;
        out.push_back(std::strtoull(at, &end, 10));
        at = *end != 0 ? end + 1 : end;
      }
    return out;
  }();
  return shots;
}
std::atomic<std::size_t> g_redraw_shots_taken{0};
// AURORA_REDRAW_SHOTS_ALL=1 (a test): every picture between of each shot's copy (its own still before each), not only the first
std::atomic<std::uint64_t> g_redraw_shot_copy{0};
bool redraw_shots_all() {
  static const bool all = [] {
    const char* v = std::getenv("AURORA_REDRAW_SHOTS_ALL");
    return v != nullptr && v[0] == '1';
  }();
  return all;
}
// AURORA_SLOAD_TEST_SHOTS=N (a test, render1-vk165: the pictures across a world change's cut, every one, true and between): once the
// K-th world change has begun in the stream (AURORA_SLOAD_TEST_SHOTS_CHANGE=K, default 1), the N true copies from AT copies after the
// one being fed then (AURORA_SLOAD_TEST_SHOTS_AT, default 70: a race start's cut ~85-90 frames after its change's begin) and their
// pictures between to files (with --shots PREFIX:0 for the prefix); the window named ahead, so each of its frames is read back
std::atomic<std::uint64_t> g_shotWindowFrom{0};
std::uint64_t g_shotWindowN = 0;
bool in_shot_window(std::uint64_t copy) {
  const std::uint64_t from = g_shotWindowFrom.load(std::memory_order_relaxed);
  return from != 0 && copy >= from && copy < from + g_shotWindowN;
}
void shot_window_watch(std::uint64_t feeding) {
  const auto word = [](const char* name, std::uint64_t otherwise) {
    const char* v = std::getenv(name);
    return v != nullptr && *v != 0 ? std::strtoull(v, nullptr, 10) : otherwise;
  };
  static const std::uint64_t n = word("AURORA_SLOAD_TEST_SHOTS", 0), change = word("AURORA_SLOAD_TEST_SHOTS_CHANGE", 1),
                             at = word("AURORA_SLOAD_TEST_SHOTS_AT", 70);
  if (n == 0 || g_shotWindowFrom.load(std::memory_order_relaxed) != 0 || aurora::gx::sload::changes_begun() < change)
    return;
  g_shotWindowN = n;
  g_shotWindowFrom.store(feeding + at, std::memory_order_relaxed);
  std::fprintf(stderr, "[aurora-present] AURORA_SLOAD_TEST_SHOTS: the world change %llu begun while copy %llu was fed: copies %llu-%llu "
               "shot, every picture\n", static_cast<unsigned long long>(change), static_cast<unsigned long long>(feeding),
               static_cast<unsigned long long>(feeding + at), static_cast<unsigned long long>(feeding + at + n - 1));
}
bool redraw_shot_due(std::uint64_t copy) {
  const auto& shots = redraw_shots();
  if (s != nullptr && !s->shot_prefix.empty() && in_shot_window(copy))
    return true;
  const std::size_t taken = g_redraw_shots_taken.load();
  if (s == nullptr || s->shot_prefix.empty())
    return false;
  if (redraw_shots_all() && copy != 0 && copy == g_redraw_shot_copy.load())
    return true;
  return taken < shots.size() && copy >= shots[taken];
}

bool is_shot(std::uint64_t copy) {
  return in_shot_window(copy) || std::find(s->shots.begin(), s->shots.end(), copy) != s->shots.end();
}

#ifdef _WIN32
// Into the host's window there is no other picture to go back to: the race goes on under a still picture, so the player
// is told. A window of its own, over the host's, on a thread of its own (Aurora's may be parked for good), which never
// takes the focus. It goes with the process.
void show_stopped_notice(HWND host) {
  std::thread([host] {
    RECT r{};
    if (!GetClientRect(host, &r))
      return;
    POINT at{(r.right - r.left) / 2, (r.bottom - r.top) / 2};
    ClientToScreen(host, &at);
    constexpr int w = 620, h = 76;
    HWND notice = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC",
                                  // (the same words for every kind of game: a race, offline play, a replay's playback;
                                  // this library is not told which, and a playback has no race to rejoin)
                                  L"The picture has stopped, but the game is still running.\r\n"
                                  L"Close the game. An online race can be rejoined from the launcher.",
                                  WS_POPUP | WS_BORDER | SS_CENTER, at.x - w / 2, at.y - h / 2, w, h, host, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    if (notice == nullptr)
      return;
    LOGFONTW font{};
    font.lfHeight = -20;
    wcscpy_s(font.lfFaceName, L"Segoe UI");
    SendMessageW(notice, WM_SETFONT, reinterpret_cast<WPARAM>(CreateFontIndirectW(&font)), TRUE);
    ShowWindow(notice, SW_SHOWNOACTIVATE);
    std::fprintf(stderr, "[aurora-present] the player is told the picture has stopped\n");
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
      DispatchMessageW(&m);
  }).detach();
}
#endif

// AURORA_FATAL_EXIT=<code, 1..255>: the process ends here with that code, after Aurora's stop for the run was written
// (a game nobody sits at, Piconet TV's: without Aurora's picture it is of no use, and what started it sees it end and
// starts the next). Without it the game goes on with the emulator's own picture. For a fatal error, a start that
// failed and a stop for being too far behind; not for Aurora's own window closed.
void leave_if_asked() {
  const char* const exit_text = std::getenv("AURORA_FATAL_EXIT");
  if (const long code = exit_text != nullptr ? std::strtol(exit_text, nullptr, 10) : 0; code > 0 && code < 256) {
    std::fprintf(stderr, "[aurora-present] the game ends with exit code %ld (AURORA_FATAL_EXIT)\n", code);
    std::fflush(nullptr);
    std::_Exit(static_cast<int>(code));
  }
}

void stop_for_run(const char* why, bool tell_the_player = true) {
  if (!s->stopped.exchange(true)) {
    std::fprintf(stderr, "[aurora-present] stopped for the run: %s\n", why);
#ifdef _WIN32
    if (s->window != nullptr && tell_the_player)
      show_stopped_notice(static_cast<HWND>(s->window));
#else
    (void)tell_the_player;
#endif
  }
  s->stats.stopped = 1;
}

// In place of Aurora's abort, on whichever thread of Aurora's it happened: an abort would end the game and its race,
// and nothing of the race depends on Aurora. The thread never returns (Aurora's state is not to be trusted from here),
// Aurora is stopped for the run and the emulator's own picture comes back.
[[noreturn]] void on_fatal(const char* message) {
  std::fprintf(stderr, "[aurora-present] fatal error, Aurora stopped for the run: %s\n", message);
  std::fflush(stderr);
  s->fatal = true;
  // (lost-1) a failed Vulkan call (lib/vk/lost.hpp: a lost device above all): the host ends the program at its frame's end with
  // its own message, so no "the game is still running" notice over it
  if (aurora::core::device_failure(nullptr) != nullptr)
    stop_for_run("the graphics device failed (lib/vk/lost.cpp; the host ends the program with its message)", false);
  else
    stop_for_run("a fatal error");
  leave_if_asked();
#if defined(__GLIBC__)
  // The process's end after this: exit() would run this library's destructors, which wait for what this parked thread
  // holds (seen on Linux: the main thread stayed in a lock of Aurora's for good). The process leaves before them, with
  // the status it was ending with. (On Windows the process's end stops the other threads first.)
  static std::atomic<bool> s_leave{false};
  if (!s_leave.exchange(true))
    on_exit([](int status, void*) { std::fflush(nullptr); std::_Exit(status); }, nullptr);
#endif
  for (;;)
    std::this_thread::sleep_for(std::chrono::hours(24));
}

// The process's end after a fatal error of Aurora's. ExitProcess (exit, _Exit, main's return) first ends every other
// thread, then runs each library's detach: its static objects' destructors (Aurora's and Dawn's devices, buffers,
// pipelines). After a fatal error on another thread than Aurora's own (the render worker's, a compile thread's) one of
// aurora-present's static objects, released at its detach, waits inside Dawn on a condition variable for work of a
// thread ExitProcess has already ended, and waits for ever (seen with cdb in run af-c1: ExitProcess, LdrShutdownProcess,
// aurora_present dllmain_crt_process_detach, execute_onexit_table, webgpu_dawn, Cnd_wait): the process's exit code is
// set but its last thread never ends (HasExited, one thread waiting, its memory and files kept). So once Aurora had a fatal error
// the process ends with TerminateProcess, which runs no library's detach, keeping the exit code ExitProcess was given.
// Everything of the race (the replay, the logs) is closed before ExitProcess is called, so nothing is lost.
#ifdef _WIN32
// `say`: a line and the C runtime's buffers flushed first; never inside ExitProcess, where a thread it ended may hold
// the C runtime's stream lock.
void end_process_after_fatal(UINT code, bool say) {
  if (say) {
    std::fprintf(stderr, "[aurora-present] the process ends without its libraries' detach (Aurora had a fatal error)\n");
    std::fflush(nullptr);
  }
  TerminateProcess(GetCurrentProcess(), code);
}
#endif

#ifdef _WIN32
bool on_auroras_thread() {
  if (GetCurrentThreadId() == s_aurora_thread_id)
    return true;
  PWSTR name = nullptr;
  if (FAILED(GetThreadDescription(GetCurrentThread(), &name)) || name == nullptr)
    return false;
  const bool ours = std::wcsncmp(name, L"Aurora", 6) == 0;
  LocalFree(name);
  return ours;
}
// An access violation on a thread of Aurora's goes the way of its fatal errors: nothing of the race depends on Aurora,
// so Aurora stops for the run and the game goes on. No other thread is touched (Dolphin's own faults, fastmem above
// all, pass through). A wild write that faults nothing is not seen here.
// Where it was is said first, so that one seen once can be placed (two went unplaced, 2026-11-16: the log had only the
// line above): the address read or written, the instruction's module and offset (aurora-present.dll+0x... reads in its
// .pdb), the thread's name and the copy being decoded, and the return addresses on the thread's stack the same way.
void say_fault(const EXCEPTION_POINTERS* e) {
  const auto where = [](const void* address, char* out, std::size_t size) {
    HMODULE module = nullptr;
    char path[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(address), &module) && module != nullptr &&
        GetModuleFileNameA(module, path, sizeof path) != 0) {
      const char* name = std::strrchr(path, '\\');
      std::snprintf(out, size, "%s+0x%llx", name != nullptr ? name + 1 : path,
                    static_cast<unsigned long long>(static_cast<const char*>(address) - reinterpret_cast<const char*>(module)));
    } else {
      std::snprintf(out, size, "%p", address);
    }
  };
  const EXCEPTION_RECORD& r = *e->ExceptionRecord;
  char at[320], thread[64] = "?";
  where(r.ExceptionAddress, at, sizeof at);
  PWSTR name = nullptr;
  if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &name)) && name != nullptr) {
    std::snprintf(thread, sizeof thread, "%ls", name);
    LocalFree(name);
  }
  std::fprintf(stderr, "[aurora-present] access violation: %s address %p, at %s, thread %lu \"%s\", copy %llu being decoded\n",
               r.NumberParameters >= 2 ? (r.ExceptionInformation[0] == 1 ? "writing" : r.ExceptionInformation[0] == 8 ? "running" : "reading")
                                       : "at",
               r.NumberParameters >= 2 ? reinterpret_cast<void*>(r.ExceptionInformation[1]) : nullptr, at, GetCurrentThreadId(), thread,
               s != nullptr ? static_cast<unsigned long long>(s->feeding_copy) : 0ull);
  void* frames[32];
  const USHORT n = CaptureStackBackTrace(0, 32, frames, nullptr);
  std::fprintf(stderr, "[aurora-present] access violation: the stack (the handler's own frames first):");
  for (USHORT i = 0; i < n; ++i) {
    where(frames[i], at, sizeof at);
    std::fprintf(stderr, " %s", at);
  }
  std::fprintf(stderr, "\n");
  std::fflush(stderr);
}
void install_fault_stop() {
  AddVectoredExceptionHandler(0, [](EXCEPTION_POINTERS* e) -> LONG {
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && s != nullptr && on_auroras_thread()) {
      say_fault(e);
      on_fatal("an access violation on a thread of Aurora's");
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
}
#else
void install_fault_stop() {}
#endif

// ---- the picture follows the host's window -----------------------------------------------------------------------
// The picture's shape, width over height (aurora_present_picture_shape: the game's screen option); 0 fills the window.
std::atomic<float> s_picture_shape{16.0f / 9.0f};

// Not remade oftener than this while a window is being dragged: it costs a wait for the GPU and new targets. In between
// the swap chain's old pictures are stretched to the window by the system.
constexpr auto FOLLOW_AT_MOST_EVERY = std::chrono::milliseconds(100);
// The smallest frame buffer's picture lines: the window may be smaller, the game's copies and its 2D stay whole.
constexpr int FOLLOW_LEAST_LINES = 90;

struct FollowedWindow {
  int width = 0, height = 0;
  float shape = 0;
  bool on = false;
  std::uint32_t render_scale = 100;  // Options' Render scale: the picture drawn at this percent of the window's picture (50-100)
  std::uint32_t test_scale = 0;      // AURORA_TEST_RENDER_SCALE=N (a test): this render scale whatever the host asks (0: none)
  int test_width = 0, test_height = 0;  // AURORA_TEST_SIZE (run): no window, a window of this client size stood in
  std::chrono::steady_clock::time_point last{};
};
FollowedWindow s_followed;

// The host window's size in pixels; false while it has none (minimised, going) or where there is no way to ask.
// Windows: the client area. Linux: the X window's geometry, asked on SDL's connection (Aurora's thread, as SDL's calls).
bool host_window_size(void* window, int* width, int* height) {
#if defined(_WIN32)
  RECT client{};
  if (!GetClientRect(static_cast<HWND>(window), &client) || client.right <= 0 || client.bottom <= 0)
    return false;
  *width = client.right;
  *height = client.bottom;
  return true;
#elif defined(AURORA_PRESENT_X11)
  SDL_Window* own = aurora::window::get_sdl_window();
  auto* display = own == nullptr ? nullptr : static_cast<Display*>(SDL_GetPointerProperty(
      SDL_GetWindowProperties(own), SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr));
  if (display == nullptr)
    return false;
  Window root = 0;
  int x = 0, y = 0;
  unsigned w = 0, h = 0, border = 0, depth = 0;
  if (!XGetGeometry(display, static_cast<Window>(reinterpret_cast<std::uintptr_t>(window)), &root, &x, &y, &w, &h, &border, &depth) ||
      w == 0 || h == 0)
    return false;
  *width = static_cast<int>(w);
  *height = static_cast<int>(h);
  return true;
#else
  (void)window, (void)width, (void)height;
  return false;
#endif
}

// Every frame, between frames, on Aurora's thread. The system's question takes no message and never waits for the host.
// (nogxJ; render1-b8 2026-11-24: the switch back AURORA_EFB_LINES=528 deleted) the logical frame buffer's lines are the 448 the
// game shows, so the scene's targets are the picture's own rows (2560x1440 for a 1440 display; with all 528 of the hardware's lines
// they were 2560x1697, the last 257 rows cleared, resolved and carried through every pass and never shown). The game still draws
// below line 448 (the top six portraits, lines 352-480): a copy target keeps the hardware's lines (host_view.cpp
// map_logical_scissor_hardware). Against 528 lines: the rows' scale is 3.2143, was 3.2140 (0.7% of the pixels beyond 1/255), and
// the blur gathers nothing from below the picture (its last 16 rows).
constexpr unsigned EfbLines = 448;
void follow_window(std::uint64_t copy) {
#if defined(_WIN32) || defined(AURORA_PRESENT_X11)
  if (!s_followed.on)
    return;
  int width = s_followed.test_width, height = s_followed.test_height;
  // (minimised, or going: the last size stays)
  if (width == 0 && !host_window_size(s->window, &width, &height))
    return;
  const float shape = s_picture_shape.load(std::memory_order_relaxed);
  if (width == s_followed.width && height == s_followed.height && shape == s_followed.shape)
    return;
  const auto now = std::chrono::steady_clock::now();
  if (now - s_followed.last < FOLLOW_AT_MOST_EVERY)
    return;
  s_followed.width = width;
  s_followed.height = height;
  s_followed.shape = shape;
  s_followed.last = now;
  // The largest picture of the game's shape in the window
  int picture_width = width, picture_height = height;
  if (shape > 0) {
    if (static_cast<float>(width) / static_cast<float>(height) > shape)
      picture_width = std::max(1, static_cast<int>(std::lround(static_cast<float>(height) * shape)));
    else
      picture_height = std::max(1, static_cast<int>(std::lround(static_cast<float>(width) / shape)));
  }
  // Render scale: the frame buffer that share of the picture's pixels each way; the present's blit scales it to the window (its
  // bilinear sample is the resample: no pass of its own, screen::resample_present_source)
  if (s_followed.render_scale < 100) {
    picture_width = std::max(1, static_cast<int>(std::lround(static_cast<float>(picture_width) * static_cast<float>(s_followed.render_scale) / 100.0f)));
    picture_height = std::max(1, static_cast<int>(std::lround(static_cast<float>(picture_height) * static_cast<float>(s_followed.render_scale) / 100.0f)));
  }
  if (picture_height < FOLLOW_LEAST_LINES) {
    const float wide = static_cast<float>(picture_width) / static_cast<float>(picture_height);
    picture_height = FOLLOW_LEAST_LINES;
    picture_width = static_cast<int>(std::lround(static_cast<float>(picture_height) * wide));
  }
  std::fprintf(stderr, "[aurora-present] at copy %llu the window is %dx%d: the picture drawn at %dx%d (Render scale %u%%)\n",
               static_cast<unsigned long long>(copy), width, height, picture_width, picture_height, s_followed.render_scale);
  // The game's display copy is the frame buffer's 448 lines, the whole of it, and the present letterboxes by the copy's size
  aurora::window::set_host_size(width, height, picture_width, picture_height);
#endif
}

// ---- the picture's settings while running (aurora_present_settings: the host's Options) ------------------------------------
// Asked from any thread, taken by Aurora's thread between two frames (apply_settings, beside follow_window). None of them waits
// for anything: the anisotropy, the colour filter, the presents' wait for the refresh, the render scale and the redraw's bundles
// from the next frame; MSAA once the scene's pipelines drawn of late have their form at the new count (compiled meanwhile on the
// compile threads, the picture going on as it is), then at the next frame's start.
std::mutex s_settings_lock;
AuroraPictureSettings s_settings_asked{};  // (s_settings_lock)
bool s_settings_new = false;               // (s_settings_lock)
AuroraPictureSettings s_settings_now{};    // Aurora's thread: what is in use (msaa: what is asked, while it is made ahead)
bool s_settings_known = false;
struct MsaaChange {
  bool on = false;
  std::uint32_t to = 0;
  bool motion = false;  // (the motion blur's motion target with it: the host's Motion Blur, made ahead and switched the same way)
  std::chrono::steady_clock::time_point began{};
} s_msaa_change;
std::atomic<int> s_motion_blur_word{-1};  // aurora_present_motion_blur: 1 on, 0 off, -1 never told (the start's)
// The pipelines drawn this many frames back are made ahead of a change of MSAA (the menu's pages, the demo's course and its cars);
// a change waits at most this long for them, then goes on with what is ready (a draw whose pipeline is not, left out until it is)
constexpr std::uint32_t MSAA_DRAWN_FRAMES = 600;
constexpr auto MSAA_WAIT_AT_MOST = std::chrono::seconds(20);
// (nogxF, main 2026-11-22: "a picture setting takes effect only once the new layout's forms are made. Bounded and loud") where fzr
// alone draws, a change of the scene's target layout waits for fzr's forms made for it (fzr batch.hpp "A LAYOUT
// AHEAD": every one, a few thousand pipelines on the background makers, the driver's part only where the shaders are the same),
// this long at most; past it the change is made with what is ready, said with three exclamation marks
constexpr auto FZR_LAYOUT_WAIT_AT_MOST = std::chrono::seconds(90);
// AURORA_TEST_PICTURE_AT="COPY:MSAA:MOTION[,COPY:MSAA:MOTION...]" (a test, off by default): from each copy on, the MSAA and the
// motion blur's motion target asked are these, as if Options had changed them then (the proof of a layout's change in a run)
struct PictureAt {
  std::uint64_t copy;
  std::uint32_t msaa;
  bool motion;
};
const std::vector<PictureAt>& picture_at() {
  static const std::vector<PictureAt> list = [] {
    std::vector<PictureAt> v;
    const char* t = std::getenv("AURORA_TEST_PICTURE_AT");
    while (t != nullptr && *t != '\0') {
      unsigned long long copy = 0;
      unsigned msaa = 1, motion = 0;
      if (std::sscanf(t, "%llu:%u:%u", &copy, &msaa, &motion) == 3)
        v.push_back({copy, msaa >= 1 ? msaa : 1, motion != 0});
      t = std::strchr(t, ',');
      t = t != nullptr ? t + 1 : nullptr;
    }
    if (!v.empty())
      std::fprintf(stderr, "[aurora-present] AURORA_TEST_PICTURE_AT: %zu changes of MSAA / the motion target by copy (a test)\n", v.size());
    return v;
  }();
  return list;
}
// The rays turned on while running (AuroraPictureSettings.rays): readied, then shown at a frame's start. The same 600 frames of pipelines
// made ahead in the rays' look, and the same most to wait for them, the course's scene and the live pass's shaders
std::atomic<bool> s_rays_word{false};  // the host's settings carry the rays
struct RaysChange {
  bool on = false;
  std::chrono::steady_clock::time_point began{};
  bool told_none = false;
} s_rays_change;
std::atomic<int> s_rays_state{-2};  // aurora_present_rays: -2 not worked out yet
// The host's HDR (AuroraPictureSettings.hdr; AURORA_HDR at the start): made ahead as the rays' look is when the scene's format changes
// with it (the plain look's pipelines drawn of late, at the float format or back at the 8 bits), then switched at the surface's refresh
std::atomic<bool> s_hdr_word{false};  // the host's settings carry it
struct HdrChange {
  bool on = false, to = false;
  std::chrono::steady_clock::time_point began{};
} s_hdr_change;
std::atomic<int> s_hdr_state{-4};  // aurora_present_hdr: -4 not worked out yet
std::atomic<bool> s_vrr_word{false};  // the host's settings carry VRR
std::atomic<bool> s_crt_word{false};  // the host's settings carry the CRT beam simulator
// The host's Per-pixel lighting (aurora_present_per_pixel_lighting; AURORA_PPL at the start; gx/look_keys.hpp): made ahead as HDR's
// change is (the pipelines drawn of late, each lit one in the other form), then switched between two frames
std::atomic<int> s_ppl_word{-1};  // 1 on, 0 off, -1 never told (the start's)
struct PplChange {
  bool on = false, to = false;
  std::chrono::steady_clock::time_point began{};
} s_ppl_change;

void tell_rays_state() {
  namespace rt = aurora::gx::rt;
  s_rays_state.store(rt::live_state() < 0 ? -1 : rt::rays_shown() ? 2 : rt::rays_wanted() ? 1 : 0, std::memory_order_relaxed);
}

void apply_rays(std::uint64_t copy, std::chrono::steady_clock::time_point now) {
  namespace rt = aurora::gx::rt;
  const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
  const bool want = s_settings_now.rays != 0;
  if (!s_rays_word.load(std::memory_order_relaxed))
    return;
  if (rt::live_state() < 0) {
    if (want && !s_rays_change.told_none)
      std::fprintf(stderr, "[aurora-present] at copy %llu the rays asked on: none can be shown (no ray set at the start, or the GPU has no DXR 1.1): the picture stays plain\n",
                   static_cast<unsigned long long>(copy));
    s_rays_change.told_none = s_rays_change.told_none || want;
    tell_rays_state();
    return;
  }
  if (want == rt::rays_shown() && want == rt::rays_wanted()) {
    s_rays_change.on = false;
    return;
  }
  if (!want) {
    // off at once: this frame is the plain picture's, the targets plain from the next refresh, the scene let go
    const bool wasShown = rt::rays_shown();
    rt::g_rays.wanted.store(false, std::memory_order_relaxed);
    rt::set_shown(false);
    rt::scene::clear();
    rt::let_go_live();
    aurora::screen::request_scene_format();
    std::fprintf(stderr, "[aurora-present] at copy %llu the rays off%s\n", static_cast<unsigned long long>(copy),
                 wasShown ? "" : s_rays_change.on ? (", asked back " + std::to_string(static_cast<long long>(ms(now - s_rays_change.began))) + " ms after being asked on").c_str() : "");
    s_rays_change.on = false;
    tell_rays_state();
    return;
  }
  if (!s_rays_change.on && (s_hdr_change.on || aurora::screen::hdr_pending() || s_ppl_change.on))
    return;  // (HDR's or Per-pixel lighting's change first: its pipelines are being made ahead in the same list)
  if (!s_rays_change.on) {
    // the course's files are kept from now on (the host tells them again) and its scene made on the scene's thread; the look's pipelines
    // drawn of late made ahead on the compile threads, the picture going on plain meanwhile
    s_rays_change = {.on = true, .began = now, .told_none = s_rays_change.told_none};
    rt::g_rays.wanted.store(true, std::memory_order_relaxed);
    std::fprintf(stderr, "[aurora-present] at copy %llu the rays asked on: readied in the background\n", static_cast<unsigned long long>(copy));
    tell_rays_state();
  }
  const std::size_t waiting = std::size_t{0}  /* (render1-vk19: no GX pipelines made ahead: Dawn deleted) */;
  const bool shaders = rt::live_state() > 0;
  const bool scene = !rt::scene::on() || rt::scene::current() != nullptr;
  const bool late = now - s_rays_change.began >= MSAA_WAIT_AT_MOST;
  if ((waiting != 0 || !shaders || !scene) && !late)
    return;
  // what the first frame with the rays makes on the render worker (their targets, the composite, the track's structures on the GPU) made
  // ahead on a thread of its own, the picture going on plain
  const int warm = shaders ? rt::warm_live() : 2;
  if (warm != 2 && !late)
    return;
  rt::set_shown(true);
  if (!(aurora::gx::look::current() == aurora::gx::look::rays()))  // (what was made ahead in look::rays is what is drawn now)
    std::fprintf(stderr, "[aurora-present] the rays' look drawn differs from the one made ahead (look_keys.hpp look::rays): the pipelines made ahead miss\n");
  aurora::thread::raise_picture_threads_from_env();  // (AURORA_THREADS_UP, the first time the rays are shown)
  aurora::screen::request_scene_format();
  std::fprintf(stderr, "[aurora-present] at copy %llu the rays on, %.0f ms after they were asked%s%s%s%s\n", static_cast<unsigned long long>(copy),
               ms(now - s_rays_change.began), waiting != 0 ? (", " + std::to_string(waiting) + " pipelines still compiling").c_str() : "",
               shaders ? "" : ", the live pass's shaders not ready", scene ? "" : ", the course's scene not made yet", warm == 2 ? "" : ", its first frame's making not done");
  s_rays_change.on = false;
  tell_rays_state();
}

// THE LAYOUT COVER (render1 step 3 P5 part 2; main's decision 26: "a layout change in Options shows the cover and prepares the new
// layout before the picture returns, as modern games do"; fzr batch.hpp). Where fzr alone draws, a change of the scene's target
// layout after the start's cover lifted (MSAA, the motion target, HDR) holds the picture under the start's own cover: its black and
// its ring (the veil held, aurora.cpp draw_preparing_ring), the game going on under it, while the new layout's forms are made; at the
// switch the veil is asked to show, and it lifts on the first true frame drawn whole on the new layout (fzr's say: nothing left out,
// nothing on the makers). A change asked back before it was made lifts it too. Hang guard: shown anyway (loudly) 30 s after the
// switch. Under the start's cover a change needs none (the start's cover is up)
constexpr auto LAYOUT_COVER_SHOWN_AT_MOST = std::chrono::seconds(30);
constexpr std::uint64_t LAYOUT_COVER_SAID_AFTER = 300;  // (true frames after its lift: the line of what was made after it)
struct LayoutCover {
  bool up = false, switched = false;
  std::uint64_t next = 0, lifted_at = 0;  // (the copy at its lift: 0 none to say)
  std::chrono::steady_clock::time_point at{};
} s_layout_cover;
void layout_cover_begin(std::uint64_t copy, const aurora::gfx::RenderTargetLayout& from, const aurora::gfx::RenderTargetLayout& next) {
  if (aurora::fzr::cover_holding() || from.key == next.key)
    return;
  if (s_layout_cover.up && s_layout_cover.next == next.key)
    return;  // (the same change asked again while it is up: the switch asked and the scene's count not changed yet, a frame later)
  if (!s_layout_cover.up && aurora::gfx::veil(2) != 0)
    return;  // (the picture held already by someone else's veil: not ours to lift)
  aurora::fzr::layout_cover_up(next.key, from.key);
  (void)aurora_present_veil(1);
  s_layout_cover = {.up = true, .switched = false, .next = next.key, .lifted_at = 0, .at = std::chrono::steady_clock::now()};
  std::fprintf(stderr, "[aurora-present] THE LAYOUT COVER: cover up for layout %016llx (from %016llx) at copy %llu\n",
               static_cast<unsigned long long>(next.key), static_cast<unsigned long long>(from.key), static_cast<unsigned long long>(copy));
}
void layout_cover_switch(std::uint64_t copy, const char* why) {
  if (!s_layout_cover.up || s_layout_cover.switched)
    return;
  aurora::fzr::layout_cover_switched();
  (void)aurora_present_veil(0);
  s_layout_cover.switched = true, s_layout_cover.at = std::chrono::steady_clock::now();
  std::fprintf(stderr, "[aurora-present] THE LAYOUT COVER: %s at copy %llu: shown from the first frame drawn whole after it\n", why,
               static_cast<unsigned long long>(copy));
}
void layout_cover_tick(std::uint64_t copy) {
  if (!s_layout_cover.up) {
    if (s_layout_cover.lifted_at != 0 && copy >= s_layout_cover.lifted_at + LAYOUT_COVER_SAID_AFTER) {
      s_layout_cover.lifted_at = 0;
      std::fprintf(stderr, "[aurora-present] %llu frames after its lift (copy %llu): %s\n", static_cast<unsigned long long>(LAYOUT_COVER_SAID_AFTER),
                   static_cast<unsigned long long>(copy), aurora::fzr::layout_cover_line().c_str());
    }
    return;
  }
  if (!aurora::fzr::layout_cover_holding()) {  // (lifted: fzr's line says what was made under it; ours what came after, below)
    s_layout_cover.up = false, s_layout_cover.lifted_at = copy;
    return;
  }
  if (s_layout_cover.switched && std::chrono::steady_clock::now() - s_layout_cover.at >= LAYOUT_COVER_SHOWN_AT_MOST) {
    std::fprintf(stderr, "[aurora-present] !!! THE LAYOUT COVER: no frame drawn whole %lld s after the switch (copy %llu): shown anyway !!!\n",
                 static_cast<long long>(LAYOUT_COVER_SHOWN_AT_MOST.count()), static_cast<unsigned long long>(copy));
    (void)aurora::gfx::veil(-1);
    s_layout_cover.up = false, s_layout_cover.lifted_at = copy;
  }
}

aurora::gfx::RenderTargetLayout layout_in_format(aurora::gfx::RenderTargetLayout l, gpu::TextureFormat from, gpu::TextureFormat to);
// The host's HDR: asked and possible (the window's display in HDR mode: watched, webgpu/hdr.cpp) against what the picture is
void apply_hdr(std::uint64_t copy, std::chrono::steady_clock::time_point now) {
  namespace hdr = aurora::screen::hdr;
  if (!hdr::host())
    return;
  // (the CRT beam simulator runs in either: in HDR its pass works in scRGB, gfx/crt.hpp; set aside while it runs when its HDR scan
  // could not keep the refreshes, crt::hdr_set_aside)
  const bool asked = (s_hdr_word.load(std::memory_order_relaxed) && s_settings_known ? s_settings_now.hdr != 0 : hdr::asked_at_start()) &&
                     !(aurora::gfx::crt::wanted() && aurora::gfx::crt::hdr_set_aside());
  const int why = hdr::why_not();
  const bool want = asked && why == 0;
  s_hdr_state.store(why < 0 ? why : hdr::on() ? 2 : want ? 1 : 0, std::memory_order_relaxed);
  if (want == hdr::on()) {
    if (s_hdr_change.on)
      layout_cover_switch(copy, "HDR asked back before it was made");
    s_hdr_change.on = false;
    return;
  }
  // one change of the scene's targets at a time (the rays' and MSAA's make their pipelines ahead in the same lists)
  if (aurora::screen::hdr_pending() || s_rays_change.on || s_msaa_change.on || s_ppl_change.on)
    return;
  const auto next = aurora::screen::scene_format_with_hdr(want);
  const bool scene = next != aurora::screen::scene_format();
  // (nogxG) where fzr alone draws, the scene's other format is another target layout for every form of fzr's: asked ahead and
  // waited for as MSAA's and the motion target's are (below). The owner's run of nogxF-owner-try1: HDR on took effect "0 ms after
  // it was asked" and 8,360 draws were left out while the forms were made for ab17e5ff5fb0ac5b and a66b7b8de3e639fa
  const bool fzrAlone = scene;
  if (!s_hdr_change.on || s_hdr_change.to != want) {
    s_hdr_change = {.on = true, .to = want, .began = now};
    if (fzrAlone) {
      const auto from = aurora::gfx::scene_render_target_layout();
      const auto to = layout_in_format(from, aurora::screen::scene_format(), next);
      layout_cover_begin(copy, from, to);  // (render1 step 3 P5 part 2: before the ask, so the ring counts its jobs)
      aurora::fzr::layout_ahead(from, to);
    }
    std::fprintf(stderr, "[aurora-present] at copy %llu HDR asked %s%s\n", static_cast<unsigned long long>(copy), want ? "on" : "off",
                 scene ? ": the scene's pipelines made ahead in the background" : "");
  }
  const std::size_t fzrWaiting = fzrAlone ? aurora::fzr::layout_ahead_waiting() : 0;
  const std::size_t waiting = fzrWaiting;
  const bool late = now - s_hdr_change.began >= (fzrAlone ? FZR_LAYOUT_WAIT_AT_MOST : MSAA_WAIT_AT_MOST);
  if (waiting != 0 && !late)
    return;
  if (fzrAlone)
    std::fprintf(stderr, "[aurora-present] %sA LAYOUT AHEAD: HDR %s: fzr's forms %s after %.0f ms (%zu still to make)%s\n", fzrWaiting != 0 ? "!!! " : "",
                 want ? "on" : "off", fzrWaiting != 0 ? "NOT all made: the change is made anyway" : "made",
                 std::chrono::duration<double, std::milli>(now - s_hdr_change.began).count(), fzrWaiting, fzrWaiting != 0 ? " !!!" : "");
  aurora::screen::request_hdr(want);
  layout_cover_switch(copy, want ? "HDR on" : "HDR off");
  std::fprintf(stderr, "[aurora-present] at copy %llu HDR %s, %.0f ms after it was asked%s\n", static_cast<unsigned long long>(copy), want ? "on" : "off",
               std::chrono::duration<double, std::milli>(now - s_hdr_change.began).count(),
               waiting != 0 ? (", " + std::to_string(waiting) + " pipelines still compiling").c_str() : "");
  s_hdr_change.on = false;
}

// The host's CRT beam simulator (gfx/crt.hpp): what is asked against the window's screen and the pictures a second, every frame
// (before HDR and VRR, which it sets aside while wanted); the surface's present mode chosen again when it is wanted or no longer
void apply_crt(std::uint64_t copy) {
  namespace crt = aurora::gfx::crt;
  if (s_crt_word.load(std::memory_order_relaxed) && s_settings_known)
    crt::ask(s_settings_now.crt != 0);
  if (crt::update(s_settings_known && s_settings_now.pictures_between != 0)) {
    std::fprintf(stderr, "[aurora-present] at copy %llu the CRT beam simulator %s\n", static_cast<unsigned long long>(copy),
                 crt::wanted() ? "wanted: the surface's VSync present mode" : "no longer wanted: the surface's own present mode");
  }
}

// The host's VRR (screen/vrr.hpp): what is asked against what the window's display can do, every frame: the surface's present mode
// when VRR comes into use or leaves it
void apply_vrr(std::uint64_t copy) {
  namespace vrr = aurora::screen::vrr;
  if (!vrr::host())
    return;
  if (s_vrr_word.load(std::memory_order_relaxed) && s_settings_known)
    vrr::ask(s_settings_now.vrr != 0);
  if (vrr::changed()) {
    std::fprintf(stderr, "[aurora-present] at copy %llu VRR %s\n", static_cast<unsigned long long>(copy),
                 vrr::in_use() ? "in use: the surface's VRR present mode" : "not in use: the surface's own present mode");
  }
}

// The host's Per-pixel lighting: the lit pipelines drawn in the last MSAA_DRAWN_FRAMES made ahead in the other form on the compile
// threads (the picture going on as it was meanwhile), then the draws' keys switched between two frames (the keys of the next
// frame on: gx.cpp set_ppl). Waits at most MSAA_WAIT_AT_MOST; one look's change at a time (the same list as the rays' and HDR's)
void apply_ppl(std::uint64_t copy, std::chrono::steady_clock::time_point now) {
  // AURORA_TEST_PPL_AT=N[,M...] (a test of the change while running): the switch turned over at copies N, M (as the host's word)
  static const std::vector<std::uint64_t> s_test_at = [] {
    std::vector<std::uint64_t> at;
    if (const char* v = std::getenv("AURORA_TEST_PPL_AT"))
      for (const char* p = v; *p != 0;) {
        char* end = nullptr;
        at.push_back(std::strtoull(p, &end, 10));
        p = *end == ',' ? end + 1 : end;
        if (end == p && *p != 0)
          break;
      }
    return at;
  }();
  if (std::find(s_test_at.begin(), s_test_at.end(), copy) != s_test_at.end()) {
    const int was = s_ppl_word.load(std::memory_order_relaxed);
    s_ppl_word.store((was < 0 ? aurora::gx::ppl_on() : was != 0) ? 0 : 1, std::memory_order_relaxed);
  }
  const int word = s_ppl_word.load(std::memory_order_relaxed);
  if (word < 0)
    return;
  const bool want = word != 0;
  if (want == aurora::gx::ppl_on()) {
    s_ppl_change.on = false;
    return;
  }
  if (!s_ppl_change.on && (s_rays_change.on || s_hdr_change.on || s_msaa_change.on || aurora::screen::hdr_pending()))
    return;
  if (!s_ppl_change.on || s_ppl_change.to != want) {
    s_ppl_change = {.on = true, .to = want, .began = now};
    auto next = aurora::gx::look::current();
    next.ppl = want;
    std::fprintf(stderr, "[aurora-present] at copy %llu per-pixel lighting asked %s: its pipelines made ahead in the background\n",
                 static_cast<unsigned long long>(copy), want ? "on" : "off");
  }
  const std::size_t waiting = std::size_t{0}  /* (render1-vk19: no GX pipelines made ahead: Dawn deleted) */;
  const bool late = now - s_ppl_change.began >= MSAA_WAIT_AT_MOST;
  if (waiting != 0 && !late)
    return;
  aurora::gx::set_ppl(want);
  std::fprintf(stderr, "[aurora-present] at copy %llu per-pixel lighting %s, %.0f ms after it was asked%s\n", static_cast<unsigned long long>(copy),
               want ? "on" : "off", std::chrono::duration<double, std::milli>(now - s_ppl_change.began).count(),
               waiting != 0 ? (", " + std::to_string(waiting) + " pipelines still compiling").c_str() : "");
  s_ppl_change.on = false;
}

// ONLY THE ACTIVE OPTIONS LAYOUT AT START (render1 step 3 P5, main's decision 26: ~4x fewer pipelines under the start's cover). The
// start's cover makes fzr's forms for the scene's own target layout alone (fzr::pipeline_register queues that layout); another
// layout's forms are made when the Options change to it (apply_vrr / apply_hdr: fzr::layout_ahead, under the cover). The one
// fan-out to every other Options layout at start (nogxG's other_layouts) is deleted. What stays here: the cover holds (fzr::
// cover_more) until every drawer has handed its forms over (the disc walk's too) and the makers are idle. Dawn's monolithic
// pipeline cache is stored at the exit only (render1 S2, main 2026-11-25: its store before the lift held Dawn's device lock for
// ~183 ms under the cover, a present gap; screen::shutdown, bounded)
aurora::gfx::RenderTargetLayout layout_in_format(aurora::gfx::RenderTargetLayout l, gpu::TextureFormat from, gpu::TextureFormat to) {
  if (from == to)
    return l;
  for (std::uint32_t i = 0; i < l.colorAttachmentCount; ++i)
    if (l.colorAttachments[i].semantic == aurora::gfx::ColorAttachmentSemantic::SceneColor && l.colorAttachments[i].format == from)
      l.colorAttachments[i].format = to;
  aurora::gfx::detail::finalize_render_target_layout(l);
  return l;
}
void store_before_lift() {
  static bool held = false, done = false;
  if (done)
    return;
  if (!aurora::fzr::cover_holding()) {  // (lifted, or no cover)
    done = true;
    return;
  }
  if (!held)
    aurora::fzr::cover_more(true), held = true;  // (the cover waits for the forms handed over and the makers idle)
  if (!aurora::fzr::prepare_handed_over() || aurora::fzr::layout_ahead_waiting() != 0)
    return;
  done = true;
  aurora::fzr::cover_more(false);
  std::fprintf(stderr, "[aurora-present] THE START's LAYOUT ALONE: the scene's target layout %016llx made under the cover, %.0f ms after the "
               "process started (no other Options layout asked)\n", static_cast<unsigned long long>(aurora::gfx::scene_render_target_layout().key),
               aurora::gfx::ms_since_process_start());
}

void apply_settings(std::uint64_t copy) {
  AuroraPictureSettings a{};
  bool fresh = false;
  {
    std::lock_guard g{s_settings_lock};
    if (s_settings_new) {
      a = s_settings_asked;
      s_settings_new = false;
      fresh = true;
    }
  }
  if (fresh) {
    const AuroraPictureSettings was = s_settings_now;
    const bool known = s_settings_known;
    s_settings_known = true;
    s_settings_now = a;
    const bool any = !known || std::memcmp(&was, &a, sizeof a) != 0;
    if (!known || was.anisotropy != a.anisotropy || was.aniso_gx != a.aniso_gx || was.aniso_all != a.aniso_all)
      aurora::gfx::set_anisotropy(static_cast<u16>(a.anisotropy), a.aniso_gx != 0, a.aniso_all != 0);
    if (!known || was.colourblind != a.colourblind)
      aurora_overlay_colour_filter(static_cast<int>(a.colourblind));
    if ((a.vsync != 0) != aurora::screen::vsync_enabled())
      aurora::screen::request_vsync(a.vsync != 0);
    aurora::gfx::set_pictures_between(a.pictures_between != 0);
    const std::uint32_t scale = s_followed.test_scale != 0 ? s_followed.test_scale : a.render_scale >= 50 && a.render_scale <= 100 ? a.render_scale : 100;
    if (s_followed.on && s_followed.render_scale != scale) {
      s_followed.render_scale = scale;
      s_followed.width = s_followed.height = 0;    // (followed again at once, below)
      s_followed.last = {};
    }
    if (any)
      std::fprintf(stderr, "[aurora-present] at copy %llu the picture's settings: MSAA %u, anisotropy %u (game's %u, all %u), colour filter %u, vsync %u, "
                   "render scale %u%%, pictures between %u, rays %s, HDR %s, VRR %s, CRT simulation %s\n", static_cast<unsigned long long>(copy), a.msaa, a.anisotropy, a.aniso_gx, a.aniso_all,
                   a.colourblind, a.vsync, s_followed.render_scale, a.pictures_between, !s_rays_word.load() ? "as at the start" : a.rays != 0 ? "on" : "off",
                   !s_hdr_word.load() ? "as at the start" : a.hdr != 0 ? "on" : "off", !s_vrr_word.load() ? "as at the start" : a.vrr != 0 ? "on" : "off",
                   !s_crt_word.load() ? "as at the start" : a.crt != 0 ? "on" : "off");
  }
  // (render1-vk77, E3) THE FRAME's WORD, ONCE AT ITS FIRST PIECE: it draws pictures between (the setting asks them: High refresh
  // above the game's rate) or not (60: the pipelined decode, nothing noted or held). A switch in Options takes effect at the next
  // frame's first piece: from then its draws are noted and its end held (the pictures between follow its present), or none are
  aurora::gx::redraw::g_live = aurora::gx::redraw::g_on && aurora::gfx::pictures_between_asked();
  layout_cover_tick(copy);
  apply_crt(copy);
  apply_hdr(copy, std::chrono::steady_clock::now());
  apply_vrr(copy);
  apply_ppl(copy, std::chrono::steady_clock::now());
  const int motionWord = s_motion_blur_word.load(std::memory_order_relaxed);
  if (!s_settings_known && motionWord < 0)
    return;
  if (s_settings_known)
    apply_rays(copy, std::chrono::steady_clock::now());
  // MSAA and the motion blur's motion target (the host's Motion Blur: aurora_present_motion_blur): made ahead, then switched at
  // a frame's start (the targets made again on Aurora's thread at the surface's refresh). The motion target as the scene would
  // have it (none with the G-buffer's own, without AURORA_MBLUR=1 or the device's core features: then the word changes nothing)
  const std::uint32_t have = aurora::gfx::sample_count();
  std::uint32_t want = !s_settings_known ? have : s_settings_now.msaa >= 1 ? s_settings_now.msaa : 1;
  bool motionAsked = motionWord < 0 ? aurora::screen::motion_asked() : motionWord != 0;
  for (const PictureAt& t : picture_at())  // (AURORA_TEST_PICTURE_AT)
    if (copy >= t.copy)
      want = t.msaa, motionAsked = t.motion;
  const bool wantMotion = aurora::screen::scene_motion_at(want, motionAsked);
  const bool haveMotion = aurora::screen::g_graphicsConfig.motion && !aurora::screen::g_graphicsConfig.gbuffer;
  const auto now = std::chrono::steady_clock::now();
  if (want == have && wantMotion == haveMotion) {
    store_before_lift();  // (render1 step 3 P5: the start's cover makes the active layout alone)
    if (s_msaa_change.on) {
      std::fprintf(stderr, "[aurora-present] MSAA %u, motion target %u: asked back before it was made: stays %u, %u\n", s_msaa_change.to,
                   s_msaa_change.motion ? 1u : 0u, have, haveMotion ? 1u : 0u);
      layout_cover_switch(copy, "MSAA / the motion target asked back before it was made");
    }
    s_msaa_change.on = false;
    return;
  }
  if (!s_msaa_change.on || s_msaa_change.to != want || s_msaa_change.motion != wantMotion) {
    s_msaa_change = {.on = true, .to = want, .motion = wantMotion, .began = now};
    // (nogxF: fzr's forms for the new layout, before the switch)
    const auto from = aurora::gfx::scene_render_target_layout();
    const auto to = aurora::gfx::scene_render_target_layout_at(want);  // (gpu-1 piece 4: the motion is no target of the scene's layout)
    layout_cover_begin(copy, from, to);  // (render1 step 3 P5 part 2: before the ask, so the ring counts its jobs)
    aurora::fzr::layout_ahead(from, to);
  }
  const std::size_t fzrWaiting = aurora::fzr::layout_ahead_waiting();
  const std::size_t waiting = fzrWaiting;
  const bool late = now - s_msaa_change.began >= FZR_LAYOUT_WAIT_AT_MOST;
  if (waiting != 0 && !late)
    return;
  std::fprintf(stderr, "[aurora-present] %sA LAYOUT AHEAD: MSAA %u, motion target %s: fzr's forms %s after %.0f ms (%zu still to make)%s\n",
               fzrWaiting != 0 ? "!!! " : "", want, wantMotion ? "on" : "off", fzrWaiting != 0 ? "NOT all made: the change is made anyway" : "made",
               std::chrono::duration<double, std::milli>(now - s_msaa_change.began).count(), fzrWaiting, fzrWaiting != 0 ? " !!!" : "");
  std::fprintf(stderr, "[aurora-present] at copy %llu MSAA %u -> %u, the motion blur's motion target %s -> %s, %.0f ms after it was asked%s\n",
               static_cast<unsigned long long>(copy), have, want, haveMotion ? "on" : "off", wantMotion ? "on" : "off",
               std::chrono::duration<double, std::milli>(now - s_msaa_change.began).count(),
               late && waiting != 0 ? (", " + std::to_string(waiting) + " pipelines still compiling").c_str() : "");
  s_msaa_change.on = false;
  if (wantMotion != haveMotion)
    aurora::screen::request_motion(motionAsked);

  if (want == have) {
    layout_cover_switch(copy, "the motion target switched");
    return;  // (the motion target alone: the same shaders for other targets, about 2 ms a pipeline; no word to the compile threads)
  }
  // the new count's other known pipelines are then compiled ahead in the background (pipeline_cache.cpp begin_pipeline_frame: a
  // layout's change), some 5,000 of them: on two compile threads, so the game's and Aurora's own keep their pace (with eight,
  // late frames and catch-ups for the 20 s they took, flip2 2026-11-15); a draw's own pipeline still goes first, on any thread
  aurora::screen::request_msaa(want);
  layout_cover_switch(copy, "the MSAA switch asked");  // (the veil counts the frames handed after it: drawn at the new count)
}

// The pictures-between drought: true frames in a row whose request asked for pictures between and that got none drawn (a run at 240 fallen
// to 60 shows here, where "passed by the clock" alone does not say whether the passes were spread or all in one stretch: pacestuck
// 2026-11-16, one picture of 179 ms at copy 552 and then none drawn for the 140 frames after). Counted on the render worker, by a note
// queued behind each true frame drawn (aurora_next_frame: its decoding's end has cut the carry, so every picture asked of the frame
// before is queued ahead of the note, and none of this frame's yet). A frame with no request (paused, pictures between off) neither
// lengthens nor ends a run; a frame decoded and not drawn has no note. Counts only.
constexpr std::uint64_t kDroughtLineFrames = 8;  // a run this long gets its event line (and one when pictures come back)
struct Drought {
  std::uint64_t drawn_since = 0;          // (the render worker's) pictures between drawn since the last note
  std::uint64_t run = 0, run_from = 0;    // (the render worker's) the run now: its length and its first copy
  std::atomic<std::uint64_t> longest{0}, longest_from{0}, longest_to{0}, runs{0};  // runs: those of kDroughtLineFrames or more
  std::atomic<std::uint64_t> lowered{0};  // the cost estimates lowered after a frame's pictures were all passed (estimates_back)
} g_drought;
// (the render worker) `owed`: the frame held before this true frame (`copy`) had a request with pictures; `next`: the true frame now
void drought_note(bool owed, std::uint64_t copy, std::uint64_t next) {
  auto& d = g_drought;
  const std::uint64_t drawn = std::exchange(d.drawn_since, 0);
  if (!owed)
    return;
  if (drawn != 0) {
    if (d.run >= kDroughtLineFrames && event_line(EvDrought))
      std::fprintf(stderr, "[aurora-present] pictures between drawn again after copy %llu, %llu true frames after the last (none drawn from copy %llu)\n",
                   static_cast<unsigned long long>(copy), static_cast<unsigned long long>(d.run), static_cast<unsigned long long>(d.run_from));
    d.run = 0;
    return;
  }
  if (d.run++ == 0)
    d.run_from = copy;
  if (d.run > d.longest.load(std::memory_order_relaxed)) {
    d.longest.store(d.run, std::memory_order_relaxed);
    d.longest_from.store(d.run_from, std::memory_order_relaxed);
    d.longest_to.store(copy, std::memory_order_relaxed);
  }
  if (d.run == kDroughtLineFrames) {
    d.runs.fetch_add(1, std::memory_order_relaxed);
    if (event_line(EvDrought))
      std::fprintf(stderr, "[aurora-present] pictures between: none drawn for %llu true frames in a row, each asked for (from copy %llu; true frame now %llu)\n",
                   static_cast<unsigned long long>(d.run), static_cast<unsigned long long>(d.run_from), static_cast<unsigned long long>(next));
  }
}

// AURORA_TEST_SLOW_PICTURE=<copy>:<ms>[,<copy>:<ms>...] (a test, off by default): the first picture between drawn of each copy named, or of
// the first copy after it that has one drawn (a busy GPU can leave a copy without), takes that much longer on the render worker (a sleep
// before it is drawn), the way one hitch of the worker shows (pacestuck: 179 ms at copy 552).
// Presentation only.
struct TestSlowPicture {
  std::uint64_t copy = 0;
  unsigned ms = 0;
  bool done = false;  // (the render worker's)
};
std::vector<TestSlowPicture>& test_slow_pictures() {
  static std::vector<TestSlowPicture> list = [] {
    std::vector<TestSlowPicture> v;
    if (const char* e = std::getenv("AURORA_TEST_SLOW_PICTURE"))
      for (const char* at = e; *at != 0;) {
        char* end = nullptr;
        TestSlowPicture t;
        t.copy = std::strtoull(at, &end, 10);
        if (end == at)
          break;
        if (*end == ':')
          t.ms = static_cast<unsigned>(std::strtoul(end + 1, &end, 10));
        v.push_back(t);
        std::fprintf(stderr, "[aurora-present] AURORA_TEST_SLOW_PICTURE: the first picture between of copy %llu (or the next with one) %u ms slower\n",
                     static_cast<unsigned long long>(t.copy), t.ms);
        while (*end != 0 && *end != ',')
          ++end;
        at = *end == ',' ? end + 1 : end;
      }
    return v;
  }();
  return list;
}

// A held frame's pictures between all passed by the clock, none asked (under lock): the cost estimates go half way back to their start.
// They are learnt only from pictures drawn, and an estimate past what a field holds passes every picture of every frame after, so that
// no picture is drawn again to bring it down (pacestuck 2026-11-16: one picture of 179 ms at copy 552 put the first picture's estimate
// at 20.6 ms, over the field's 16.7, and no picture between was drawn for the 140 frames after: 240 fell to 60 for the rest of the run).
// Halved, the next frame asks one, and what it costs is measured again. Presentation only.
void estimates_back() {
  for (auto [cost, start] : {std::pair{&s->redraw_cost_ms, State::kCostStartMs}, std::pair{&s->redraw_cost_first_ms, State::kCostFirstStartMs}}) {
    const double was = cost->load(std::memory_order_relaxed);
    if (was > start)
      cost->store(start + (was - start) * 0.5, std::memory_order_relaxed);
  }
  g_drought.lowered.fetch_add(1, std::memory_order_relaxed);
}

// One picture between of a request, on the render worker (AURORA_REDRAW). Stale (not drawn) when a true frame was taken since it was asked
// (generation) or, with AURORA_PRESENT_OVERLAP (held != 0), when the frame held is no longer the one it is of.
void draw_between(const std::shared_ptr<aurora::gx::redraw::Request>& request, std::size_t index, std::uint64_t generation, std::uint64_t copy,
                  FILE* log, Clock::time_point t_due, std::uint64_t held) {
  // (the CRT beam simulator shows the game's own pictures only: gfx/crt.hpp; it runs only with none asked)
  if (aurora::gfx::crt::running()) {
    s->redraw_stale.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (generation != s->redraw_generation.load(std::memory_order_relaxed)) {
    s->redraw_stale.fetch_add(1, std::memory_order_relaxed);
    pk("pk_stale", Clock::now(), 0, index);
    return;
  }
  // AURORA_PRESENT_OVERLAP: the frame this picture is of must still be the one held (the next frame's end swaps it)
  if (held != 0 && aurora::gfx::frame_held() != held) {
    s->redraw_stale.fetch_add(1, std::memory_order_relaxed);
    s->overlap_stale.fetch_add(1, std::memory_order_relaxed);
    pk("pk_stale", Clock::now(), 0, 100 + index);
    return;
  }
  const auto began = Clock::now();
  const std::uint64_t cpu_began = aurora::thread::thread_cpu_cycles();
  pk("pk_draw", began, 0, index);
  for (auto& t : test_slow_pictures())
    if (!t.done && copy >= t.copy) {
      t.done = true;
      std::fprintf(stderr, "[aurora-present] AURORA_TEST_SLOW_PICTURE: copy %llu's picture %zu %u ms slower\n", static_cast<unsigned long long>(copy),
                   index + 1, t.ms);
      std::this_thread::sleep_for(std::chrono::milliseconds(t.ms));
    }
  const bool shoot = redraw_shot_due(copy);
  if (shoot && g_redraw_shot_copy.exchange(copy) != copy)
    ++g_redraw_shots_taken;
  struct ShotPresents {
    bool on;
    explicit ShotPresents(bool shot) : on(shot) { pace::g_shot_picture = on; }
    ~ShotPresents() { pace::g_shot_picture = false; }
  } shot_presents{shoot};
  const auto save_shot = [&](const char* kind) {
    const std::uint8_t* rgba = nullptr;
    u32 w = 0, h = 0;
    for (int attempt = 0; attempt < 8000 && !aurora_take_framebuffer_readback(&rgba, &w, &h); ++attempt)
      std::this_thread::sleep_for(std::chrono::microseconds(250));
    if (rgba != nullptr) {
      char path[64];
      std::snprintf(path, sizeof path, "-%s-%06llu-%zu.png", kind, static_cast<unsigned long long>(copy), index);
      shot_writer::png(s->shot_prefix + path, rgba, w, h);
    }
  };
  if (shoot) {
    // the frame again with no correction first: this picture against its own true frame, by the same way
    aurora::gx::redraw::Request still = *request;
    auto& p = still.pictures[index];
    static constexpr aurora::gx::redraw::Matrix one{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    p.camera = one;
    p.machine.fill(one);
    p.host.fill(one);
    char table[64];
    std::snprintf(table, sizeof table, "-draws-%06llu.csv", static_cast<unsigned long long>(copy));
    aurora::gx::redraw::table_next(s->shot_prefix + table);
    aurora_request_framebuffer_readback();
    aurora::gx::redraw::draw_picture(still, index);
    save_shot("still");
    aurora_request_framebuffer_readback();
  }
  pace::g_picture_fraction = shoot ? 0.0f : request->pictures[index].fraction;  // (a test's shot is never held)
  pace::g_last_hold_ms = 0;
  const bool drew = aurora::gx::redraw::draw_picture(*request, index);
  pace::g_picture_fraction = 0;
  if (!drew)
    return;
  const auto done = Clock::now();
  // its wait for the present before on the screen (vk::pace's latency wait, on this thread inside its present): its place in the queue
  // to the screen, not what drawing it costs (below)
  const double queue_wait_ms = static_cast<double>(aurora_timing_last_present_wait_ns()) / 1e6;
  if (shoot) {
    save_shot("between");
    // AURORA_REDRAW_TEST_TEXTURES=hex,hex (a test): the picture again with the draws of each first texture uncorrected (1: no
    // vertex moved), each to a file of its own
    if (const char* v = std::getenv("AURORA_REDRAW_TEST_TEXTURES"))
      for (const char* at = v; *at != 0;) {
        char* end = nullptr;
        const auto texture = static_cast<u32>(std::strtoul(at, &end, 16));
        at = *end != 0 ? end + 1 : end;
        aurora::gx::redraw::test_uncorrected(texture);
        aurora_request_framebuffer_readback();
        aurora::gx::redraw::draw_picture(*request, index);
        char kind[32];
        std::snprintf(kind, sizeof kind, "test%08X", texture);
        save_shot(kind);
      }
    aurora::gx::redraw::test_uncorrected(0);
  }
  const double took = ms(done - began) - pace::g_last_hold_ms;
  if (!shoot && took > kSlowPictureMs && event_line(EvSlowPicture))
    std::fprintf(stderr, "[aurora-present] slow picture between: step %s (copy %llu), picture %zu of %zu: %.2f ms on the render worker\n",
                 StepText(aurora::gx::rt::step_of(copy)).text, static_cast<unsigned long long>(copy), index + 1, request->pictures.size(), took);
  const bool first = aurora::gfx::frame_held() != s->redraw_last_held;
  s->redraw_last_held = aurora::gfx::frame_held();
  auto& cost = slots_on(1) && first ? s->redraw_cost_first_ms : s->redraw_cost_ms;
  // (a test's shot waits for its read-backs: not a picture's cost.) A picture slower than a field (a stall of the worker: 179 ms once,
  // pacestuck) counts as a field: one stall says little of the next picture's cost, and as it was it moved the estimate by 18 ms.
  // (render1-vk103) the estimate is of the picture's own work: its wait for the present before on the screen left out. Counted in, a
  // picture asked earlier waited longer, the estimate grew and the next was asked earlier still: the wait locked at ~2.5-2.9 ms a
  // picture with ~0.25 ms of work (vk103 sa1; vk100's sh1 / rh1 / os2 flip into it and stay), the worker blocked in it most of a field
  if (!shoot)
    cost.store(cost.load(std::memory_order_relaxed) * 0.9 + std::min(std::max(0.0, took - queue_wait_ms), kFieldMs) * 0.1, std::memory_order_relaxed);
  s->redraw_cost_sum += took;
  s->redraw_queue_wait_sum += queue_wait_ms;
  if (!shoot) {
    const auto cycles = aurora::thread::thread_cpu_cycles() - cpu_began;
    s->redraw_cpu.push_back(cycles);
  }
  s->redraw_cost_most = std::max(s->redraw_cost_most, took);
  s->redraw_drawn.fetch_add(1, std::memory_order_relaxed);
  ++g_drought.drawn_since;
  if (log)
    std::fprintf(log, "%llu,%.0f,%.0f,%.0f,%.0f,-1,0,0,%.3f\n", static_cast<unsigned long long>(copy), us_since(t_due), us_since(began),
                 us_since(began), us_since(done), request->pictures[index].fraction);
}

// The renderer's log lines (lib/logging.hpp), to this program's output: a fatal one stops the renderer for the run (on_fatal parks
// this thread), never the process. The renderer itself is lib/core.hpp's: started below, its frame ended at each true frame, stopped.
void aurora_log(aurora::LogLevel level, const char* module, const char* message, unsigned int) {
  std::fprintf(level >= aurora::LogLevel::Error ? stderr : stdout, "[aurora:%s:%s] %s\n", aurora::log_level_name(level),
               module ? module : "core", message ? message : "");
  if (level == aurora::LogLevel::Fatal) {
    // Embedded in a game: its race must not end with Aurora (on_fatal parks this thread and stops for the run)
    on_fatal(message ? message : "");
  }
}

void run() {
  aurora::screen::set_host_window(s->window);
  install_fault_stop();
  // Owner's picture switches, read once. AURORA_MSAA=<samples>; AURORA_ANISO=<max>, with texture.cpp's AURORA_ANISO_GX=0;
  // Into the host's window (or AURORA_TEST_SIZE's) the content frame buffer is the window's own pixels at the render scale
  // (follow_window).
  const auto env_number = [](const char* name) -> unsigned {
    const char* v = std::getenv(name);
    return v != nullptr ? static_cast<unsigned>(std::strtoul(v, nullptr, 10)) : 0u;
  };
  // AURORA_TEST_SIZE=<width>x<height> (a test, e.g. 2560x1440; ignored with a host window): a hidden run's picture made as
  // follow_window makes it for a host window of that client size, the owner's own path: the same frame buffer (the EFB),
  // display copy, viewports and stretch, at the window's own pixels times the render scale, the host's Render scale taken
  // while running as with a window. Nothing else of a window's: the swap chain is the hidden SDL window's surface at
  // that size, and HDR, VRR and the pace have no screen of the host's. Unset: the render scale over the copy, as before.
  int test_width = 0, test_height = 0;
  if (const char* v = std::getenv("AURORA_TEST_SIZE"); v != nullptr && v[0] != '\0' && s->window == nullptr) {
    if (std::sscanf(v, "%dx%d", &test_width, &test_height) != 2 || test_width <= 0 || test_height <= 0) {
      std::fprintf(stderr, "[aurora-present] AURORA_TEST_SIZE=%s not read (WIDTHxHEIGHT, e.g. 2560x1440): the render scale\n", v);
      test_width = test_height = 0;
    } else {
      std::fprintf(stderr, "[aurora-present] AURORA_TEST_SIZE: no window, the picture made as for a window of %dx%d\n", test_width, test_height);
    }
  }
  const bool test_size = test_width > 0;
  // AURORA_TEST_RENDER_SCALE=N (a test, 50-100): the render scale N% from the first frame, whatever the host's settings say
  std::uint32_t test_scale = env_number("AURORA_TEST_RENDER_SCALE");
  if (test_scale != 0 && (test_scale < 50 || test_scale > 100)) {
    std::fprintf(stderr, "[aurora-present] AURORA_TEST_RENDER_SCALE=%u not taken (50 to 100)\n", test_scale);
    test_scale = 0;
  }
  aurora::core::Config config;
  config.width = s->width != 0 ? s->width : 1280;
  config.height = s->height != 0 ? s->height : 960;
  // AURORA_PRESENT_FIFO=1 (a test, off by default): presents queue to the refreshes (Fifo) instead of the newest taking the screen
  config.fifo = env_number("AURORA_PRESENT_FIFO") != 0;
  config.msaa = env_number("AURORA_MSAA");
  config.anisotropy = static_cast<std::uint16_t>(env_number("AURORA_ANISO"));
  // (AURORA_INFO_LOG=1, a test: the renderer's own start-up lines)
  aurora::set_log(aurora_log, env_number("AURORA_INFO_LOG") != 0 ? aurora::LogLevel::Info : aurora::LogLevel::Error);
  // The pipeline caches' folder: the host's data folder, else DOL_AURORA_DATA_DIR, else SDL's per-user one
  if (const char* dir = std::getenv("DOL_AURORA_DATA_DIR"); dir != nullptr && dir[0] != '\0')
    config.dataDir = dir;
  if (!s->data_dir.empty())
    config.dataDir = s->data_dir.c_str();
#ifdef _WIN32
  s_aurora_thread_id = GetCurrentThreadId();
#endif
  install_crash_trace();
  if (!aurora::core::start(config)) {
    std::lock_guard g{s->lock};
    s->stats.failed = 1;
    stop_for_run("Aurora could not start");
    leave_if_asked();
    s->queue.clear();
    return;
  }
  std::fprintf(stderr, "[aurora-present] Aurora up (window, device, caches) %.0f ms after the process started\n", aurora::gfx::ms_since_process_start());

  // (render1-vk35: the SDK's GXInit / GXFlush / AuroraSetDrawsBlocking that stood here wrote a command buffer nothing reads;
  // AURORA_DRAWS_BLOCKING is read where draws are made, lib/fzr/batch.cpp)
  if (s->window != nullptr || test_size || s->scale > 1) {
    // The render scale, as Aurora's own games ask for it: the game's EFB (640x528) is the logical frame buffer, and
    // viewports, scissors and copies map from it to a larger content frame buffer. The (hidden) SDL window keeps its size.
    static GXRenderModeObj mode = GXNtsc480IntDf;
    mode.fbWidth = 640;
    mode.efbHeight = static_cast<u16>(EfbLines);
    mode.xfbHeight = static_cast<u16>(EfbLines);
    VIConfigure(&mode);
    if (s->window != nullptr || test_size) {
      s_followed.on = true;
      s_followed.test_width = test_width, s_followed.test_height = test_height;
      s_followed.test_scale = test_scale;
      s_followed.render_scale = test_scale != 0 ? test_scale : 100;
      follow_window(0);
    } else {
      VISetFrameBufferScale(static_cast<float>(s->scale));
    }
    aurora::gx::set_viewport_policy(AURORA_VIEWPORT_STRETCH);
  } else {
    aurora::gx::set_viewport_policy(AURORA_VIEWPORT_NATIVE);  // the game's own viewport, unscaled
  }
  aurora_overlay_start();
  // AURORA_TEST_FATAL=<copy> (a test): a fatal error at this copy, the way any of Aurora's goes
  const char* test_fatal_text = std::getenv("AURORA_TEST_FATAL");
  const std::uint64_t test_fatal = test_fatal_text != nullptr ? std::strtoull(test_fatal_text, nullptr, 10) : 0;
  // AURORA_TEST_FAULT=<copy> (a test): an access violation at this copy. (AURORA_TEST_BAD_XF and AURORA_TEST_DUMP_BAD, which wrote
  // into and dumped the stream's bytes, went with them: nogxC2 B2p.)
  const auto test_copy = [](const char* name) -> std::uint64_t {
    const char* v = std::getenv(name);
    return v != nullptr ? std::strtoull(v, nullptr, 10) : 0;
  };
  const std::uint64_t test_fault = test_copy("AURORA_TEST_FAULT");
  // AURORA_TEST_STALL=<copy>:<ms> (a test): Aurora's thread stops for that long once at this copy.
  // AURORA_TEST_SLOW=<ms> (a test): every frame drawn takes at least that long, as a GPU too slow for the game.
  std::uint64_t test_stall_copy = 0;
  unsigned test_stall_ms = 0;
  if (const char* v = std::getenv("AURORA_TEST_STALL")) {
    char* end = nullptr;
    test_stall_copy = std::strtoull(v, &end, 10);
    if (end != nullptr && *end == ':')
      test_stall_ms = static_cast<unsigned>(std::strtoul(end + 1, nullptr, 10));
  }
  const unsigned test_slow_ms = env_number("AURORA_TEST_SLOW");

  // Speed tests (stage 8), one at a time. AURORA_NO_READBACK=1: Aurora draws and presents into its hidden window and
  // no picture comes back (the emulator's own stays on screen), a stand-in for the later PresentTarget design.
  // AURORA_DISCARD=1: frames are copied to this thread and thrown away, nothing drawn: what the copying costs alone.
  const auto env_on = [](const char* name) {
    const char* v = std::getenv(name);
    return v != nullptr && v[0] == '1';
  };
  const bool no_readback = env_on("AURORA_NO_READBACK") || s->window != nullptr;
  const bool discard = env_on("AURORA_DISCARD");

  // AURORA_PRESENT_OVERLAP=1 (with AURORA_REDRAW=1; off by default): the held frame's pictures between are still asked while the next
  // frame decodes (the presenter blocks in it ~8 ms with rays), by a thread of their own, until that frame's stream is decoded; each is
  // drawn only while its frame is still the worker's held one. Paced pictures are asked at their moment less their cost (not drawn at
  // once and held on the worker). The ray tracing keeps the held frame's own state for them. Presentation only.
  const bool overlap = aurora::gx::redraw::g_on && env_on("AURORA_PRESENT_OVERLAP");
  // (row 16, CUTOUT E; the only way since nogxC2 B6): requests paired with their frames by the FRAME END record's serials
  // (aurora_present_frame_request) instead of the stream's byte position; the line "[aurora-present] redraw serial" checks it
  {
    std::lock_guard g{s->lock};
    s->redraw_serial = aurora::gx::redraw::g_on;  // (nogxC2 B6: AURORA_REDRAW_SERIAL is gone: on)
  }
  aurora::gfx::g_overlap = overlap;
  if (overlap) {
    if (const char* v = std::getenv("AURORA_PRESENT_SLOTS"))
      g_slots = std::atoi(v);
    if (g_slots != 0) {
#if defined(_WIN32)
      g_presenterWaker.init();
      g_carryWaker.init();
#endif
      if (slots_on(1))
        aurora::gfx::render_worker::g_onIdle = wake_waiters;
      std::fprintf(stderr, "[aurora-present] slots: AURORA_PRESENT_SLOTS=%d (1: pictures between asked on time)\n", g_slots);
    }
  }
  pace::start(s->window, overlap);
  FILE* log = s->log_path.empty() ? nullptr : std::fopen(s->log_path.c_str(), "w");
  s->picture_log = log;
  if (log)
    std::fprintf(log, "copy,in_us,start_us,fed_us,presented_us,picture_us,waiting,bytes,between\n");
  std::uint64_t redraw_held_seq = 0;  // AURORA_PRESENT_OVERLAP: the frame the worker holds after the last true present (frames_ended)
  std::thread carry_thread;
  if (overlap) {
    aurora::gfx::g_afterDrain = [] {
      // the next frame's stream is decoded: its end goes to the worker now, and a picture of the held frame asked from here would
      // only delay it (and be stale behind it); a held picture is let go
      {
        std::unique_lock g{s->lock};
        if (pace::g_even) {
          // AURORA_PACE_EVEN: the held frame came late on the GPU: its pictures still to come go first (they are timed from its end),
          // for as long as its lateness, less what the true frames since repaid; never while another frame waits behind this one
          s->even_debt_ms = std::max(0.0, s->even_debt_ms - pace::g_even_repay_ms);
          if (s->late_seq != 0 && s->late_seq != s->even_debt_seq && s->late_seq == pace::g_true_seq.load(std::memory_order_relaxed)) {
            s->even_debt_seq = s->late_seq;
            if (s->late_ms >= pace::g_even_least_ms)  // (late frames under the mark are only logged)
              s->even_debt_ms = std::max(s->even_debt_ms, s->late_ms);
          }
          const auto began = Clock::now();
          const auto until = began + std::chrono::microseconds(static_cast<long long>(std::min(s->even_debt_ms, kFieldMs * 0.75) * 1000.0));
          bool held = false;
          while (s->carry_on && s->carry.request && s->carry.next < s->carry.request->pictures.size() && s->queue.empty() &&
                 Clock::now() < until) {
            held = true;
            s->drain_wake.wait_until(g, std::min(until, Clock::now() + std::chrono::microseconds(250)));
          }
          if (held) {
            const double took = ms(Clock::now() - began);
            ++s->even_holds;
            s->even_hold_ms += took;
            if (event_line(EvEvenHold))
              std::fprintf(stderr, "[aurora-present] even: the true frame of step %s (copy %llu) waited %.2f ms for the late pictures before it "
                           "(debt %.2f ms)\n", "?", static_cast<unsigned long long>(s->feeding_copy), took,
                           s->even_debt_ms);
          }
        }
        // (render1-vk103) THE HELD FRAME's PICTURES STILL TO COME ARE ASKED HERE, ahead of the next frame's end on the worker, not cut:
        // each is held to a refresh of its own by its present (vk::pace's wait for the present before on the screen; the VRR hold to its
        // moment) and the true frame follows them, so the true frames keep their four refreshes. Cut only while catching up: a frame
        // waiting behind this one, or the held frame's own present not yet made (the worker a field behind). Before, every picture not
        // yet asked was cut here, and with a picture between at ~0.25 ms the third was asked after the next frame's drain in ~30% of
        // frames (vk103 sb1: 1,738 third pictures cut in 6,108 frames; that true frame then came a refresh early, the next one late).
        if (s->carry_on && s->carry.request) {
          auto& c = s->carry;
          const auto& pictures = c.request->pictures;
          const auto now = Clock::now();
          Clock::time_point from = now;
          double late_ms = 0;
          // (render1-vk105) a test's shots (AURORA_REDRAW_SHOTS_ALL): every picture of the shot's copy is asked here, none passed or cut:
          // the first one's readback outlasts the others' moments, so they were passed and no second or third picture was ever shot
          const bool shot = redraw_shot_due(c.copy);
          if (shot || (pace::g_true_presented.load(std::memory_order_acquire) >= c.sent && s->queue.empty() && pace::even_from(now, from, late_ms))) {
            const double cost = (slots_on(1) && !c.asked ? s->redraw_cost_first_ms : s->redraw_cost_ms).load(std::memory_order_relaxed);
            const double slack = kFieldMs / (pictures.size() + 1), since = ms(now - from);
            for (; !shot && c.next < pictures.size() && pictures[c.next].fraction * kFieldMs < since + cost - slack; ++c.next)
              ++s->overlap_passed;  // (its moment is gone: passed by the clock, as the carry passes it)
            const std::uint64_t generation = s->redraw_generation.load(std::memory_order_relaxed);
            for (; c.next < pictures.size(); ++c.next) {
              ++s->overlap_asked, ++s->drain_asked;
              pk("pk_ask", now, 0, 500 + c.next);
              aurora::gfx::render_worker::enqueue_work([request = c.request, index = c.next, generation, copy = c.copy, log = s->picture_log,
                                                        t_due = c.last_true, held = c.held] {
                draw_between(request, index, generation, copy, log, t_due, held);
              });
            }
          } else if (c.next < pictures.size()) {
            ++s->overlap_cut;
            pk("pk_cut", now, 0, c.next + 10 * pictures.size());
          }
        }
        s->carry_on = false;
        s->carry.request.reset();
      }
      pace::g_true_coming.store(true, std::memory_order_relaxed);
      if (aurora::gfx::stagelog::on())
        aurora::gfx::stagelog::note("ov_drained", Clock::now());
    };
    carry_thread = std::thread([log] {
#if defined(_WIN32)
      SetThreadDescription(GetCurrentThread(), L"Aurora picture carry");
#endif
      std::unique_lock g{s->lock};
      unsigned busy_n = 0;  // (AURORA_STAGELOG rows) the worker found busy for this picture
      while (!s->quit && !s->carry_stop) {
        if (!s->carry_on) {
          busy_n = 0;
          s->carry_wake.wait(g);
          continue;
        }
        auto& c = s->carry;
        const auto now = Clock::now();
        // the moments are after the true frame's present as the worker made it: that present first
        if (pace::g_true_presented.load(std::memory_order_acquire) < c.sent) {
          if (ms(now - c.taken) > kFieldMs) {
            s->carry_on = false;
            c.request.reset();
            continue;
          }
          timed_wait(s->carry_wake, g_carryWaker, g, now + std::chrono::microseconds(250));
          continue;
        }
        const double cost = (slots_on(1) && !c.asked ? s->redraw_cost_first_ms : s->redraw_cost_ms).load(std::memory_order_relaxed);
        const auto& pictures = c.request->pictures;
        Clock::time_point from;
        double late_ms = 0;
        if (!pace::even_from(now, from, late_ms)) {
          // (AURORA_PACE_EVEN: its true frame is late on the GPU and not done yet: its pictures wait for its end)
          if (ms(now - c.taken) > kFieldMs) {
            s->carry_on = false;
            c.request.reset();
            continue;
          }
          timed_wait(s->carry_wake, g_carryWaker, g, now + std::chrono::microseconds(250));
          continue;
        }
        note_late_true(late_ms, c.copy);
        const auto moment = [&](std::size_t i) { return pictures[i].fraction * kFieldMs; };
        const double slack = kFieldMs / (pictures.size() + 1);
        const double since = ms(now - from);
        while (!redraw_shot_due(c.copy) && c.next < pictures.size() && moment(c.next) < since + cost - slack) {
          ++s->overlap_passed;
          pk("pk_pass", now, (since - moment(c.next) + cost) * 1000.0, 100 + c.next);
          ++c.next;
          busy_n = 0;
        }
        if (c.next >= pictures.size()) {
          if (!c.asked)
            estimates_back();
          s->carry_on = false;
          c.request.reset();
          continue;
        }
        const double at = moment(c.next) - cost;
        if (since < at) {
          timed_wait(s->carry_wake, g_carryWaker, g, from + std::chrono::microseconds(static_cast<long long>(at * 1000.0)));
          continue;
        }
        if (!aurora::gfx::render_worker::is_idle()) {
          ++s->overlap_busy;
          ++busy_n;
          // (AURORA_PRESENT_SLOTS: woken when the worker is idle; the 100 us is the longest a missed wake costs)
          timed_wait(s->carry_wake, g_carryWaker, g, now + std::chrono::microseconds(slots_on(1) ? 1000 : 100));
          continue;
        }
        const std::size_t index = c.next++;
        c.asked = true;
        const std::uint64_t generation = s->redraw_generation.load(std::memory_order_relaxed);
        ++s->overlap_asked;
        pk("pk_ask", now, (since - at) * 1000.0, 100 + index + 1000 * std::min(busy_n, 99u));
        busy_n = 0;
        aurora::gfx::render_worker::enqueue_work([request = c.request, index, generation, copy = c.copy, log, t_due = c.last_true, held = c.held] {
          draw_between(request, index, generation, copy, log, t_due, held);
        });
      }
    });
  }

  Clock::time_point last_true{};
  bool redraw_frame = false;  // a true frame was just presented: pictures between may follow it
  std::uint64_t redraw_frame_position = 0, redraw_copy = 0;
  std::uint64_t redraw_frame_request = 0, redraw_frame_newest = 0;  // the held frame's FRAME END record (row 16)
  // (under lock) the front request against the held frame: by the switch's key; with it on, the byte position's answer checked
  const auto front_pair = [&]() -> int {
    const State::RedrawWaiting& w = s->redraw_requests.front();
    const int byPosition = redraw_pair_position(w.position, redraw_frame_position);
    if (!s->redraw_serial)
      return byPosition;
    const int bySerial = redraw_pair_serial(w.serial, redraw_frame_request, redraw_frame_newest);
    ++s->redraw_serial_pairs;
    s->redraw_serial_differ += bySerial != byPosition ? 1 : 0;
    return bySerial;
  };
  std::shared_ptr<aurora::gx::redraw::Request> redraw_for;
  std::size_t redraw_next = 0;
  Picture back;
  // A readback asked for and not yet taken, and the frame it is of. Aurora never waits for its pixels while a frame
  // waits behind it: a slow GPU copy (100+ ms seen with a busy GPU) would run it into the stop for being behind.
  bool asked = false;
  std::uint64_t asked_copy = 0;
  // Nothing is drawn late: with this many frames waiting behind one, it is decoded for its state and not drawn (its copy
  // targets and copies into textures still are: decision 42), so a slow PC shows fewer pictures and never older ones (and
  // the RAM a draw reads belongs to a frame no more than this far back). No effect on the race: nothing of it depends on
  // Aurora. In every run, a window of the host's or not (render1-pace: a hidden Linux run has no window of ours, and
  // without the catch-up a slow PC's backlog grew to the byte bound and stopped Aurora for good). THE FLOOR (main,
  // 2026-11-25): never two true frames left out in a row, so at least every other one is drawn and the picture stays live:
  // where the decode alone is slower than the game's frames (the Vega at 30 machines in view: ~28-30 ms a frame), leaving
  // out more gained nothing and left the window with no picture for seconds; past the floor the bound's wait holds the
  // game instead (aurora_present_frame).
  constexpr std::size_t most_waiting_to_draw = 3;
  bool true_left_out = false;  // the last true frame was left out by the catch-up (the floor)
  const auto frame_waits = [] {
    std::lock_guard g{s->lock};
    return !s->queue.empty();
  };
  unsigned busy_n = 0;  // (AURORA_STAGELOG rows) the worker found busy for this picture
  bool redraw_owed = false;  // a request with pictures was taken for the frame held now (the drought's note)
  bool redraw_asked_any = false;  // a picture of redraw_for was asked (AURORA_PRESENT_SLOTS: the next is not the held frame's first)
  Clock::time_point tp_wait{};  // (AURORA_STAGELOG rows) since when the true present is waited for
  // (render1-a3s17, THE PIPELINED DECODE; main 2026-11-25: approved) while NO frame waits, the frame being built is begun before its
  // copy: its pieces are walked here as the game puts them (this thread alone: Aurora's GX and stream state, the list memo, lists.cpp
  // stay single-threaded), so its copy finds only the tail. A frame with frames waiting before it keeps the whole path at its take
  // (not drawn, the floor, the bound: unchanged; decision 42's kept copies untouched). THE COVER: a frame after a covered one waits
  // for its cover's piece (the host's flag) before it begins, then is covered from its start as at the take; else the cover is set
  // before the piece that holds it (what was walked before it was drawn: the same picture, its cost only). The wait wakes on a put
  // (walker_idle) or the queue: no poll. Off with pictures between (AURORA_REDRAW: their worker reads the held frame), AURORA_DISCARD
  // and AURORA_DUMP_COPY. (render1-vk77, E3: off only while pictures between are ASKED (the setting above 60), read at each frame's
  // begin; a frame begun by it is a 60 frame to its end, redraw.hpp g_live)
  const bool early_allowed = !discard && std::getenv("AURORA_DUMP_COPY") == nullptr;
  const auto early_on = [&] { return early_allowed && !(aurora::gx::redraw::g_on && aurora::gfx::pictures_between_asked()); };
  bool prev_covered = false;   // the last frame taken was covered
  bool early_covered = false;  // the begun frame's cover was set
  std::vector<aurora::fzr::tlist::Piece> early_batch;
  // (render1-vk21) NEVER UNDER THE START's COVER (the up-front preparation's veil): the start gate hands frames of its own
  // (aurora_present_idle_frame), refused while a frame is begun, and the begun frame's copy comes only after the gate opens: the
  // Vega's cold race.win --demo start stood 9 minutes so (0 frames queued, a frame begun, this thread at its top)
  const auto start_covered = [] { return aurora::gfx::veiled_now(); };
  const auto walkable = [&] {  // (under s->lock)
    return early_allowed && !s->buildingLists.empty() &&
           (s->open_begun || (early_on() && (!prev_covered || s->buildingListCover) && !start_covered()));
  };
  const auto early_walk = [&](bool first, std::uint64_t copy) {
    if (first) {
      apply_settings(copy);
      aurora::gx::redraw::g_live = false;  // (render1-vk77: a frame begun early is a 60 frame: nothing of it noted)
      follow_window(copy);
      aurora::gx::rt::begin_copy(copy);
      s->feeding_copy = copy;
      aurora::gx::redraw::note_feed(copy);
      aurora::gx::fifo::set_drawing_off(false);
      aurora::gx::fifo::set_keep_lift(false);  // (render1-a4t: a begun frame is never left out, so no kept tile is lifted in it)
      early_covered = false;
      ++s->early_frames;
    }
    if (!early_covered && frame_has_cover(early_batch, false)) {
      aurora::gx::fifo::set_cover_pending();  // (from this piece: the frame is covered from its start when it is the first)
      early_covered = true;
    }
    aurora::fzr::stagecpu::Scope stage{"au_early"};  // (render1-a3s17: pieces walked before their frame's copy)
    for (auto& pc : early_batch) {
      stage.bytes += pc.n;
      s->early_bytes += pc.n;
      ++s->early_pieces;
      aurora::fzr::tlist::feed(std::move(pc));
    }
    early_batch.clear();
    aurora::gx::fifo::drain();
  };
  for (;;) {
    aurora::gfx::stall::mark(aurora::gfx::stall::Top);
    Frame f;
    std::size_t waiting = 0;
    {
      std::unique_lock g{s->lock};
      while (!s->quit && s->queue.empty()) {
        if (walkable()) {
          early_batch = std::move(s->buildingLists);
          s->buildingLists.clear();
          const bool first = !s->open_begun;
          s->open_begun = true;
          const std::uint64_t copy = s->last_copy + 1;
          g.unlock();
          if (parts_on()) {  // (render1-vk33: the early walks' time, for the parts line)
            const auto t0 = Clock::now();
            early_walk(first, copy);
            g_partsEarlyMs += ms(Clock::now() - t0);
          } else {
            early_walk(first, copy);
          }
          g.lock();
          continue;
        }
        if (!aurora::gx::redraw::g_on || !redraw_frame) {
          s->walker_idle = true;
          s->wake.wait(g, [&] { return s->quit || !s->queue.empty() || (aurora::gx::redraw::g_on && redraw_frame) || walkable(); });
          s->walker_idle = false;
          continue;
        }
        // A picture between when its moment comes; the next true frame always comes first.
        const auto now = Clock::now();
        if (!redraw_for) {
          // (the read position moves by whole passes of the FIFO, so a frame's can be a little past what was written at the tick)
          while (!s->redraw_requests.empty() && front_pair() == 0) {
            s->redraw_requests.pop_front();  // a frame's before this one
            ++s->redraw_old;
          }
          if (!s->redraw_requests.empty()) {
            if (front_pair() == 2) {
              // made after a list whose copy is still on its way: it waits for that frame
              ++s->redraw_far;
              pk("pk_far", now, 0, s->redraw_requests.front().position - redraw_frame_position);
              redraw_frame = false;
              continue;
            }
            redraw_for = std::move(s->redraw_requests.front().request);
            s->redraw_requests.pop_front();
            redraw_next = 0;
            redraw_asked_any = false;
            redraw_owed = redraw_owed || !redraw_for->pictures.empty();
            busy_n = 0;
            ++s->redraw_asked;
            pk("pk_req", now, ms(now - last_true) * 1000.0, pk_request(*redraw_for));
          } else {
            if (ms(now - last_true) > kFieldMs) {
              ++s->redraw_no_request;
              pk("pk_noreq", now, 0, 1);
              redraw_frame = false;
              continue;
            }
            // (no request yet: its push wakes this; else the field's end, where the check above gives up. The handbook's rule:
            // a timed wait only for a moment of its own)
            timed_wait(s->wake, g_presenterWaker, g,
                       last_true + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(kFieldMs)) +
                           std::chrono::microseconds(50));
            continue;
          }
        }
        // the first picture whose moment is still ahead by what a picture takes
        const double cost = (slots_on(1) && !redraw_asked_any ? s->redraw_cost_first_ms : s->redraw_cost_ms).load(std::memory_order_relaxed);
        const auto& pictures = redraw_for->pictures;
        // AURORA_PACE=1: the moments are the refreshes after the true frame's present as the worker made it (it comes some
        // ms after it was handed over), not after the hand-over
        const bool paced = pace::g_mode == 1 && !redraw_shot_due(redraw_copy);
        if ((paced || (overlap && !redraw_shot_due(redraw_copy))) && pace::g_true_presented.load(std::memory_order_acquire) < pace::g_true_sent.load(std::memory_order_relaxed)) {
          if (ms(now - last_true) > kFieldMs) {
            ++s->redraw_no_request;
            pk("pk_noreq", now, 0, 2);
            redraw_frame = false;
            redraw_for.reset();
            continue;
          }
          if (tp_wait == Clock::time_point{})
            tp_wait = now;
          timed_wait(s->wake, g_presenterWaker, g, now + std::chrono::microseconds(slots_on(1) ? 1000 : 250));
          continue;
        }
        if (tp_wait != Clock::time_point{}) {
          // how long the true present was waited for, and how long after it was made this saw it
          pk("pk_tpw", tp_wait, ms(now - tp_wait) * 1000.0, static_cast<std::uint64_t>(std::max(0.0, ms(now - pace::true_at()) * 1000.0)));
          tp_wait = {};
        }
        Clock::time_point from = paced ? pace::true_at() : last_true;
        if (overlap) {
          double late_ms = 0;
          if (!pace::even_from(now, from, late_ms)) {
            // (AURORA_PACE_EVEN: the true frame is late on the GPU and not done yet: its pictures wait for its end)
            if (ms(now - last_true) > kFieldMs) {
              ++s->redraw_no_request;
              pk("pk_noreq", now, 0, 3);
              redraw_frame = false;
              redraw_for.reset();
              continue;
            }
            timed_wait(s->wake, g_presenterWaker, g, now + std::chrono::microseconds(250));
            continue;
          }
          note_late_true(late_ms, redraw_copy);
        }
        const auto moment = [&](std::size_t i) { return pictures[i].fraction * kFieldMs; };
        const double slack = kFieldMs / (pictures.size() + 1);
        const double since = ms(now - from);
        // (a test's shot due: its picture is drawn late rather than passed)
        while (!redraw_shot_due(redraw_copy) && redraw_next < pictures.size() && moment(redraw_next) < since + cost - slack) {
          ++s->redraw_passed;
          pk("pk_pass", now, (since - moment(redraw_next) + cost) * 1000.0, redraw_next);
          ++redraw_next;
          busy_n = 0;
        }
        if (redraw_next >= pictures.size()) {
          if (!redraw_asked_any && !pictures.empty())
            estimates_back();
          redraw_frame = false;
          redraw_for.reset();
          continue;
        }
        // (paced: drawn as soon as the worker is free, and held there to its refresh, so that a later picture is not caught
        // by the next true frame before it was drawn)
        const double at = paced && !overlap ? 0.0 : moment(redraw_next) - cost;
        if (since < at) {
          timed_wait(s->wake, g_presenterWaker, g, from + std::chrono::microseconds(static_cast<long long>(at * 1000.0)));
          continue;
        }
        if (!aurora::gfx::render_worker::is_idle()) {
          ++s->redraw_busy;
          ++busy_n;
          timed_wait(s->wake, g_presenterWaker, g, now + std::chrono::microseconds(slots_on(1) ? 1000 : 100));
          continue;
        }
        const std::size_t index = redraw_next++;
        redraw_asked_any = true;
        const std::uint64_t generation = s->redraw_generation.load(std::memory_order_relaxed);
        pk("pk_ask", now, (since - at) * 1000.0, index + 1000 * std::min(busy_n, 99u));
        busy_n = 0;
        aurora::gfx::render_worker::enqueue_work([request = redraw_for, index, generation, copy = redraw_copy, log, t_due = last_true, held = overlap ? redraw_held_seq : 0] {
          draw_between(request, index, generation, copy, log, t_due, held);
        });
      }
      if (s->quit)
        break;
      if (overlap) {
        // a true frame: the held one's pictures go on while it decodes (the carry), not made stale here
        if (!redraw_for && redraw_frame) {
          while (!s->redraw_requests.empty() && front_pair() == 0) {
            s->redraw_requests.pop_front();
            ++s->redraw_old;
          }
          if (!s->redraw_requests.empty() && front_pair() == 1) {
            redraw_for = std::move(s->redraw_requests.front().request);
            s->redraw_requests.pop_front();
            redraw_next = 0;
            redraw_asked_any = false;
            redraw_owed = redraw_owed || !redraw_for->pictures.empty();
            ++s->redraw_asked;
            pk("pk_req", Clock::now(), ms(Clock::now() - last_true) * 1000.0, 100000000ull + pk_request(*redraw_for));
          }
        }
        pk("pk_take", Clock::now(), 0, redraw_for ? redraw_next + 10 * redraw_for->pictures.size() : 99);
        if (redraw_for && redraw_next < redraw_for->pictures.size()) {
          s->carry.request = std::move(redraw_for);
          s->carry.next = redraw_next;
          s->carry.copy = redraw_copy;
          s->carry.held = redraw_held_seq;
          s->carry.sent = pace::g_true_sent.load(std::memory_order_relaxed);
          s->carry.taken = Clock::now();
          s->carry.last_true = last_true;
          s->carry.asked = redraw_asked_any;
          s->carry_on = true;
          ++s->overlap_carried;
          s->carry_wake.notify_one();
          g_carryWaker.wake();
        }
      } else {
        if (overlap) {
          s->carry_on = false;
          s->carry.request.reset();
        }
        s->redraw_generation.fetch_add(1, std::memory_order_relaxed);
      }
      redraw_frame = false;
      redraw_for.reset();
      f = std::move(s->queue.front());
      s->queue.pop_front();
      s->bytes_waiting -= f.size();
      s->taken_handed = f.handed;
      ++s->taken_count;
      s->taken_cv.notify_all();
      waiting = s->queue.size();
      const std::size_t true_waiting = waiting;  // (every frame handed is a true one)
      // THE BOUND FROM AURORA's FIRST TAKEN FRAME (render1-pace3, main 2026-11-25; decision 41): the 6-true-frame hold
      // covers the WHOLE queue from here, the boot's backlog included: the game waits while Aurora takes and presents the
      // backlog, so the picture moves and the lag falls to the bound. (It was set at the queue's first drain to 0: a PC
      // whose Aurora never catches up from the boot, the Vega 11, never got it and rested on the 256 MB backstop, 3-6 s
      // behind. The old stop for being behind, course 37's, is gone: over the bound the game waits, never a stop.)
      if (!s->up) {
        s->up = true;
        s->first_take_at = Clock::now();
        s->first_take_queue = waiting + 1;
        s->first_take_true = true_waiting + 1;
        s->first_take_held_ns = s->held_ns;
      }
      if (!s->first_drained && true_waiting <= s->hold_true_frames) {
        s->first_drained = true;
        // the game's wait still open now counts too (it is added to held_ns only when it ends, after this line)
        const auto drained_at = Clock::now();
        const std::uint64_t open_ns = s->held_since == Clock::time_point{} ? 0
            : static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(drained_at - std::max(s->held_since, s->first_take_at)).count());
        std::fprintf(stderr, "[aurora-present] the hold's first drain: at the first take %zu frames waited (%zu true); down to %zu true "
                     "(the bound %u) after %.1f ms, the game held %.1f ms in it (copy %llu)\n", s->first_take_queue, s->first_take_true,
                     true_waiting, s->hold_true_frames, std::chrono::duration<double, std::milli>(drained_at - s->first_take_at).count(),
                     static_cast<double>(s->held_ns - s->first_take_held_ns + open_ns) / 1e6, static_cast<unsigned long long>(f.copy));
      }
    }
    const auto start = Clock::now();
    stall_line(f.copy, waiting, start);
    g_partsBegun += f.begun && parts_on() ? 1u : 0u;
    if (!f.begun)  // (a frame begun before its copy had its settings and window then: never between its pieces)
      apply_settings(f.copy);
    second_line(f.copy, start);
    if (!f.begun)
      follow_window(f.copy);
    aurora::gfx::veil_frame_handed(f.handed);   // (the veil counts a true frame by its place: gfx/frame.hpp)
    if (discard) {
      std::lock_guard g{s->lock};
      ++s->stats.frames_drawn;
      s->decoded.store(f.handed, std::memory_order_release);  // (nothing of it read)
      continue;
    }
    if (test_fatal != 0 && f.copy == test_fatal) {
      on_fatal("AURORA_TEST_FATAL");
    }
    if (test_fault != 0 && f.copy == test_fault) {
      *static_cast<volatile int*>(nullptr) = 1;
    }
    if (test_stall_copy != 0 && f.copy == test_stall_copy) {
      std::this_thread::sleep_for(std::chrono::milliseconds(test_stall_ms));
    }
    if (!f.begun) {
      aurora::gx::rt::begin_copy(f.copy);
    }
    s->feeding_copy = f.copy;
    aurora::gx::redraw::note_feed(f.copy);
    const bool not_drawn = !f.begun && !true_left_out && waiting >= most_waiting_to_draw && !is_shot(f.copy);
    true_left_out = not_drawn;
    // (render1-a4o, render1-a4q) A true frame that makes a picture once from the screen and keeps it (GX_AURORA_KEEP: the Garage's
    // stills, CHOOSE's cells at rest): left out whole, its copy would keep what a left-out frame draws (nothing), for good. It
    // stays left out (the catch-up holds), and only its kept tiles are decoded with drawing on (stream.cpp: TILE to KEEP), so
    // the picture kept is a drawn frame's. The host marks only such made-once pictures, never a copy made every frame.
    const bool keep_lift = not_drawn && frame_has_cover(f.lists, f.listKeep);
    if (keep_lift) {
      ++s->frames_kept_whole;
      if (event_line(EvKeep) || s->frames_kept_whole <= 32)
        std::fprintf(stderr, "[aurora-present] keep: copy %llu makes a picture kept from the screen: left out to catch up, its kept "
                     "tiles drawn (%zu frames waiting behind it; the last true frame left out: copy %llu; %llu not drawn in the run)\n",
                     static_cast<unsigned long long>(f.copy), waiting, static_cast<unsigned long long>(s->last_not_drawn_copy),
                     static_cast<unsigned long long>(s->frames_not_drawn));
      s->keep_copy = f.copy, s->keep_watch = 3;
    } else if (s->keep_watch > 0) {
      --s->keep_watch;
      if (event_line(EvKeep) || s->frames_kept_whole <= 32)
        std::fprintf(stderr, "[aurora-present] keep: copy %llu (after the kept copy %llu): %s\n", static_cast<unsigned long long>(f.copy),
                     static_cast<unsigned long long>(s->keep_copy), not_drawn ? "left out" : "drawn");
    }
    if (not_drawn)
      s->last_not_drawn_copy = f.copy;
    aurora::gx::fifo::set_keep_lift(keep_lift);  // (a begun frame is never left out: keep_lift false)
    if (!f.begun) {  // (begun: the drawing state is what its walk left, the cover's included)
      aurora::gx::fifo::set_drawing_off(not_drawn);
      aurora::gx::fifo::set_drawing_off(not_drawn);
    }
    // GX_AURORA_COVER: a frame the host covers whole from some point on is decoded with drawing off up to it (its state kept)
    bool covered = f.begun ? early_covered : !not_drawn && frame_has_cover(f.lists, f.listCover);
    if (f.begun && !covered && frame_has_cover(f.lists, f.listCover)) {
      aurora::gx::fifo::set_cover_pending();  // (the cover's piece in the tail)
      covered = true;
    } else if (covered && !f.begun)
      aurora::gx::fifo::set_cover_pending();
    prev_covered = covered;
    early_covered = false;
    if (f.begun)
      s->early_rest += f.lists.size();
    {
      aurora::fzr::stagecpu::Scope stage{"au_feed"};  // (nogxT: the frame's bytes into the pipe)
      stage.bytes = f.size();
      // (nogxW, P5) THE TYPED FRAME LIST: its pieces handed to the pipe's drain whole (no copy; read at the next drain, in order)
      for (auto& pc : f.lists)
        aurora::fzr::tlist::feed(std::move(pc));
      f.lists.clear();
    }
    aurora::gfx::stall::mark(aurora::gfx::stall::Fed);
    shot_window_watch(f.copy);  // (AURORA_SLOAD_TEST_SHOTS, a test)
    if (covered && aurora::gx::fifo::cover_pending()) {
      // (found but never decoded as a command: the frame was left out whole; drawing back on from the next)
      aurora::gx::fifo::cover_missed();
      std::fprintf(stderr, "[aurora-present] cover: copy %llu had the cover's bytes but no cover command: its picture lacks what it drew\n",
                   static_cast<unsigned long long>(f.copy));
    }
    if (not_drawn) {
      ++s->frames_not_drawn;
      if (event_line(EvCatchUp))  // (render1-vk47: the game's step is no longer told, its field dropped; wincheck.py reads the line)
        std::fprintf(stderr, "[aurora-present] catch-up: copy %llu decoded and not drawn, %zu frames waiting behind it\n",
                     static_cast<unsigned long long>(f.copy), waiting);
      continue;
    }
    const auto fed = Clock::now();
    last_true = fed;
    if (test_slow_ms != 0)
      std::this_thread::sleep_for(std::chrono::milliseconds(test_slow_ms));
    // a picture when this is the newest frame (none waits behind it) or a test picture is wanted of it (which must be
    // of that frame: one still on its way comes first)
    // AURORA_TEST_PICTURE_SUMS=<file> (tests only, off by default): every frame's picture read back and its hash written
    // (copy,hash): two runs compared frame for frame with no files of pictures (the display-list cache's check); with
    // AURORA_TEST_LOCKSTEP=1 each picture is its copy's
    static FILE* const pictureSums = [] {
      const char* v = std::getenv("AURORA_TEST_PICTURE_SUMS");
      return v != nullptr && v[0] != '\0' ? std::fopen(v, "wb") : nullptr;
    }();
    // the player's screenshot asked (aurora_present_screenshot): this frame's picture, when it is a true one that is drawn
    std::string player_path;
    std::uint64_t player_number = 0;
    const bool player = !not_drawn && player_shot::take(player_path, player_number);
    if (player && !aurora::gfx::efb_readback::request_async(f.copy, [path = std::move(player_path), number = player_number, copy = f.copy](
                                                                         aurora::gfx::efb_readback::Mapped* m, const char* why) mutable {
          if (m == nullptr)
            player_shot::finish(number, false, why);
          else
            player_shot::write(std::move(path), number, copy, std::move(*m));
        }))
      player_shot::finish(player_number, false, "one still on its way");
    const bool shot = is_shot(f.copy) || pictureSums != nullptr;
    if (shot && asked) {
      const std::uint8_t* old = nullptr;
      u32 oldw = 0, oldh = 0;
      for (int attempt = 0; attempt < 8000 && !aurora_take_framebuffer_readback(&old, &oldw, &oldh); ++attempt)
        std::this_thread::sleep_for(std::chrono::microseconds(250));
      asked = false;
    }
    if (!asked && (waiting == 0 || shot) && (!no_readback || shot)) {
      // (this true frame's own: a picture between of the frame before, still carried while this one decodes, never takes it; nor
      // an earlier true frame's submit still to come on the worker: the readback is armed for this copy, efb_readback request_copy)
      aurora::gfx::efb_readback::request_copy(f.copy);
      asked = true;
      asked_copy = f.copy;
    }
    // the worker learns which true frame it submits (in order with the frame's end), so the readback is that frame's and says so
    if (asked || player)
      aurora::gfx::render_worker::enqueue_work([copy = f.copy] { aurora::gfx::efb_readback::note_copy(copy); });
    if (!overlap)  // (overlap: when its stream is decoded, g_afterDrain)
      pace::g_true_coming.store(true, std::memory_order_relaxed);
    pace::g_true_sent.fetch_add(1, std::memory_order_relaxed);
    {
      aurora::fzr::stagecpu::Scope stage{"au_present"};  // (nogxT: the frame's end: it holds drain, finish and the hand-over to the worker)
      aurora::core::next_frame();
    }
    aurora::gfx::stall::mark(aurora::gfx::stall::Presented);
    s->decoded.store(f.handed, std::memory_order_release);  // (its drain is over: this frame's bytes and every one's before)
    if (overlap)
      redraw_held_seq = aurora::gfx::frames_ended();
    if (aurora::gx::redraw::g_live) {  // (render1-vk77, E3: only a frame that draws pictures between is followed by them)
      aurora::gfx::render_worker::enqueue_work([owed = redraw_owed, held = redraw_copy, copy = f.copy] { drought_note(owed, held, copy); });
      redraw_owed = false;
      last_true = Clock::now();
      redraw_frame = true;
      redraw_frame_position = f.position;
      redraw_frame_request = f.request, redraw_frame_newest = f.newest;
      if (s->redraw_serial) {
        std::lock_guard g{s->lock};
        ++s->redraw_serial_frames;
        s->redraw_serial_own += f.request != 0 ? 1 : 0;
      }
      redraw_copy = f.copy;
    } else {
      redraw_frame = false;  // (render1-vk77, E3: a 60 frame: nothing held, no picture between follows it)
    }
    const auto presented = Clock::now();
    if (aurora::gfx::stagelog::on()) {
      aurora::gfx::stagelog::note("copy_queue", f.in, f.copy);
      aurora::gfx::stagelog::note("copy_feed", start, f.copy);
      aurora::gfx::stagelog::note("copy_present", fed, f.copy);
    }
    auto pictured = presented;
    bool got = false;
    if (asked) {
      const std::uint8_t* rgba = nullptr;
      u32 w = 0, h = 0;
      for (int attempt = 0; attempt < 8000; ++attempt) {  // (2 s at most)
        if (aurora_take_framebuffer_readback(&rgba, &w, &h)) {
          got = true;
          break;
        }
        if (!shot && frame_waits())
          break;
        std::this_thread::sleep_for(std::chrono::microseconds(250));
      }
      pictured = Clock::now();
      if (got) {
        back.rgba.assign(rgba, rgba + static_cast<std::size_t>(w) * h * 4u);
        back.width = w;
        back.height = h;
        // (the copy the pixels are of, when the readback knows it: a lone shot once came back with the copy before's picture,
        // labelled as asked: fzr batch 4a, demo)
        const std::uint64_t taken = aurora::gfx::efb_readback::taken_copy();
        back.copy = taken != 0 ? taken : asked_copy;
        asked = false;
        if (pictureSums != nullptr) {
          std::fprintf(pictureSums, "%llu,%016llx\n", static_cast<unsigned long long>(back.copy),
                       static_cast<unsigned long long>(XXH3_64bits(back.rgba.data(), back.rgba.size())));
          std::fflush(pictureSums);
        }
        if (!s->shot_prefix.empty() && is_shot(back.copy)) {
          char path[64];
          std::snprintf(path, sizeof path, "-aurora-%06llu.png", static_cast<unsigned long long>(back.copy));
          shot_writer::png(s->shot_prefix + path, back.rgba.data(), w, h);
          const std::uint16_t* halves = nullptr;
          if (aurora_framebuffer_readback_halves(&halves) && halves != nullptr) {
            std::snprintf(path, sizeof path, "-aurora-%06llu-hdr", static_cast<unsigned long long>(back.copy));
            auto copy = std::make_shared<std::vector<std::uint16_t>>(halves, halves + static_cast<std::size_t>(w) * h * 4u);
            shot_writer::post([base = s->shot_prefix + path, copy, w, h] { write_hdr_capture(base, copy->data(), w, h); });
          }
        }
      }
    }
    if (log)
      std::fprintf(log, "%llu,%.0f,%.0f,%.0f,%.0f,%.0f,%zu,%zu,%.3f\n", static_cast<unsigned long long>(f.copy),
                   us_since(f.in), us_since(start), us_since(fed), us_since(presented),
                   got ? us_since(pictured) : -1.0, waiting, f.size(), 0.0);
    {
      std::lock_guard g{s->lock};
      ++s->stats.frames_drawn;
      keep_time(s->feed_ms, ms(fed - start));
      keep_time(s->present_ms, ms(presented - fed));
      if (got) {
        keep_time(s->readback_ms, ms(pictured - presented));
        std::swap(back, s->ready);
        s->fresh = true;
        ++s->stats.pictures;
      }
    }
    if (aurora::core::closed()) {
      std::lock_guard g{s->lock};
      stop_for_run("Aurora's window was closed", false);
      s->queue.clear();
      break;
    }
  }
  if (carry_thread.joinable()) {
    {
      std::lock_guard g{s->lock};
      s->carry_stop = true;
      s->carry_on = false;
      s->carry.request.reset();
    }
    s->carry_wake.notify_all();
    g_carryWaker.wake();
    carry_thread.join();
    aurora::gfx::g_afterDrain = nullptr;
  }
  if (g_slots != 0)
    std::fprintf(stderr, "[aurora-present] slots: first picture cost %.2f ms, others %.2f ms\n", s->redraw_cost_first_ms.load(),
                 s->redraw_cost_ms.load());
  if (overlap)
    std::fprintf(stderr, "[aurora-present] overlap: requests carried into the next frame's decoding %llu, pictures asked from them %llu, passed by the clock %llu, "
                 "worker busy waits %llu, cut by the next frame's end %llu, stale (held frame swapped) %llu; asked at the next frame's drain %llu\n",
                 (unsigned long long)s->overlap_carried, (unsigned long long)s->overlap_asked, (unsigned long long)s->overlap_passed,
                 (unsigned long long)s->overlap_busy, (unsigned long long)s->overlap_cut, (unsigned long long)s->overlap_stale.load(),
                 (unsigned long long)s->drain_asked);
  if (log)
    std::fclose(log);
  if (pace::g_vrr_presents != 0)
    std::fprintf(stderr, "[aurora-present] pace: VRR: %llu presents timed for the screen's variable refresh, %llu held (%.2f ms on average), %llu of them "
                 "for the screen's shortest refresh after the present before; a present to the next within a field: %.3f ms on average, spread %.3f, "
                 "least %.3f, most %.3f (%llu)\n", static_cast<unsigned long long>(pace::g_vrr_presents),
                 static_cast<unsigned long long>(pace::g_vrr_held), pace::g_vrr_held ? pace::g_vrr_held_ms / static_cast<double>(pace::g_vrr_held) : 0.0,
                 static_cast<unsigned long long>(pace::g_vrr_gap_held), pace::g_vrr_gaps ? pace::g_vrr_gap_sum / pace::g_vrr_gaps : 0.0,
                 pace::g_vrr_gaps > 1 ? std::sqrt(std::max(0.0, pace::g_vrr_gap_squares / pace::g_vrr_gaps - (pace::g_vrr_gap_sum / pace::g_vrr_gaps) * (pace::g_vrr_gap_sum / pace::g_vrr_gaps))) : 0.0,
                 pace::g_vrr_gaps ? pace::g_vrr_gap_least : 0.0, pace::g_vrr_gap_most, static_cast<unsigned long long>(pace::g_vrr_gaps));
  if (pace::g_mode != 0)
    std::fprintf(stderr, "[aurora-present] pace: pictures between held %llu (%.2f ms on average, %llu let go for a true frame), its refresh free %llu, held to the next refresh %llu; waits' spins %.1f ms in all (%llu, the timer's margin now %.0f us)\n",
                 static_cast<unsigned long long>(pace::g_held), pace::g_held ? pace::g_held_ms / static_cast<double>(pace::g_held) : 0.0,
                 static_cast<unsigned long long>(pace::g_let_go), static_cast<unsigned long long>(pace::g_on_time),
                 static_cast<unsigned long long>(pace::g_shifted), static_cast<double>(g_spin_ns.load()) / 1e6,
                 static_cast<unsigned long long>(g_spins.load()),
                 std::clamp<long long>(g_timer_late_ns.load() + 50000, 100000, 600000) / 1000.0);
  if (s->frames_not_drawn != 0)
    std::fprintf(stderr, "[aurora-present] %llu frames not drawn, to catch up\n",
                 static_cast<unsigned long long>(s->frames_not_drawn));
  if (s->frames_kept_whole != 0)
    std::fprintf(stderr, "[aurora-present] %llu true frames left out that made a picture kept from the screen: their kept tiles drawn (keep)\n",
                 static_cast<unsigned long long>(s->frames_kept_whole));
  std::fprintf(stderr, "[aurora-present] the bound held the game %llu times, %.1f ms in all, the longest %.1f ms (DECISION 41: each a problem)\n",
               static_cast<unsigned long long>(s->held_waits), static_cast<double>(s->held_ns) / 1e6,
               static_cast<double>(s->held_most_ns) / 1e6);
  std::fprintf(stderr, "[aurora-present] the pipelined decode (render1-a3s17): %llu frames begun before their copy, %llu pieces (%.1f MB) "
               "walked before it, %llu pieces left to their copies' tails\n",
               static_cast<unsigned long long>(s->early_frames), static_cast<unsigned long long>(s->early_pieces),
               static_cast<double>(s->early_bytes) / 1048576.0, static_cast<unsigned long long>(s->early_rest));
  {
    const auto n = [](EventKind k) { return static_cast<unsigned long long>(g_events[k].load(std::memory_order_relaxed)); };
    std::string holds;
    if (pace::g_even) {
      char text[128];
      std::snprintf(text, sizeof text, ", true frames held for late pictures %llu (%.2f ms on average)", static_cast<unsigned long long>(s->even_holds),
                    s->even_holds ? s->even_hold_ms / static_cast<double>(s->even_holds) : 0.0);
      holds = text;
    }
    if (overlap || n(EvCatchUp) != 0 || n(EvSlowPicture) != 0)
      std::fprintf(stderr, "[aurora-present] events: catch-ups %llu, slow pictures between (over 8 ms) %llu, late true frames %llu (most %.2f ms past "
                   "the usual)%s; at most %llu lines of a kind a minute\n", n(EvCatchUp), n(EvSlowPicture), static_cast<unsigned long long>(s->late_true),
                   s->late_most_ms, holds.c_str(), static_cast<unsigned long long>(kEventLinesPerMinute));
  }
  if (aurora::gx::redraw::g_on) {
    aurora::gfx::render_worker::synchronize();
    const auto c = aurora::gx::redraw::counts();
    const auto drawn = s->redraw_drawn.load();
    // The render worker's own CPU (not the time it waited for a CPU or the GPU): each picture between's, and its items' by kind
    if (const double per_ns = aurora::thread::cpu_cycles_per_ns(); per_ns > 0 && !s->redraw_cpu.empty()) {
      auto v = s->redraw_cpu;
      std::sort(v.begin(), v.end());
      const auto at = [&](double q) { return static_cast<double>(v[std::min(v.size() - 1, static_cast<std::size_t>(q * v.size()))]) / per_ns / 1e6; };
      double sum = 0;
      for (const auto x : v)
        sum += static_cast<double>(x);
      std::uint64_t cyc[5], items[5];
      aurora::gfx::render_worker::cpu_by_kind(cyc, items);
      const auto mean = [&](int k) { return items[k] ? static_cast<double>(cyc[k]) / static_cast<double>(items[k]) / per_ns / 1e6 : 0.0; };
      std::fprintf(stderr, "[aurora-present] redraw CPU: a picture between's own CPU on the render worker mean %.3f ms, p50 %.3f, p90 %.3f, p99 %.3f "
                   "(%zu pictures); the worker's items: encode pass %.3f ms (%llu), end frame %.3f ms (%llu), other %.3f ms (%llu)\n",
                   sum / static_cast<double>(v.size()) / per_ns / 1e6, at(0.5), at(0.9), at(0.99), v.size(), mean(1),
                   static_cast<unsigned long long>(items[1]), mean(2), static_cast<unsigned long long>(items[2]), mean(3),
                   static_cast<unsigned long long>(items[3]));
    }
    std::fprintf(stderr, "[aurora-present] redraw: requests taken %llu, pictures drawn %llu (cost mean %.2f ms, most %.2f on the render worker), passed by the clock %llu, worker busy waits %llu, stale %llu, frames without a request %llu, request ahead of its frame %llu, older than its frame %llu; classes per frame: world %.0f, machine %.0f, whole %.0f, icon %.0f, flat %.0f, offscreen %.0f; uniform bytes %llu; draws with a split matrix %llu; view-space draws moved vertex by vertex %.0f a frame (%.0f vertices moved a picture, %.0f bytes written), with no float positions %.0f; flat draws over a machine (name tags) %.0f a frame; near a machine but standing in the world %.1f a frame\n",
                 (unsigned long long)s->redraw_asked, (unsigned long long)drawn, drawn ? s->redraw_cost_sum / drawn : 0.0, s->redraw_cost_most,
                 (unsigned long long)s->redraw_passed, (unsigned long long)s->redraw_busy, (unsigned long long)s->redraw_stale.load(),
                 (unsigned long long)s->redraw_no_request, (unsigned long long)s->redraw_far, (unsigned long long)s->redraw_old, c.frames ? double(c.world) / c.frames : 0.0,
                 c.frames ? double(c.machine) / c.frames : 0.0, c.frames ? double(c.whole) / c.frames : 0.0, c.frames ? double(c.icon) / c.frames : 0.0,
                 c.frames ? double(c.flat) / c.frames : 0.0, c.frames ? double(c.offscreen) / c.frames : 0.0, (unsigned long long)c.uniformBytes, (unsigned long long)c.splits,
                 c.frames ? double(c.byVertex) / c.frames : 0.0, c.pictures ? double(c.moved) / c.pictures : 0.0,
                 c.pictures ? double(c.written) / c.pictures : 0.0, c.frames ? double(c.unreadable) / c.frames : 0.0,
                 c.frames ? double(c.over) / c.frames : 0.0, c.frames ? double(c.stood) / c.frames : 0.0);
    // (render1-vk103) the pictures' waits for the present before on the screen, inside their present on the render worker: their place
    // in the queue to the screen, in the cost mean above, left out of the estimate the asks are timed by
    std::fprintf(stderr, "[aurora-present] pictures between's wait for the present before on the screen: %.3f ms a picture (in the cost mean, "
                 "not in the asks' estimate %.2f ms)\n", drawn ? s->redraw_queue_wait_sum / drawn : 0.0, s->redraw_cost_ms.load());
    if (s->redraw_serial)
      std::fprintf(stderr, "[aurora-present] redraw serial: true frames %llu (with a request of their own %llu), pairings %llu, by the byte position "
                   "otherwise %llu\n", (unsigned long long)s->redraw_serial_frames, (unsigned long long)s->redraw_serial_own,
                   (unsigned long long)s->redraw_serial_pairs, (unsigned long long)s->redraw_serial_differ);
    // fault 6's stall line (stall_line): the run's count and its worst
    std::fprintf(stderr, "[stall] the run: %llu gaps over %.0f ms between two frames taken%s", static_cast<unsigned long long>(g_stall.count),
                 kStallMs, g_stall.count == 0 ? "\n" : "");
    if (g_stall.count != 0)
      std::fprintf(stderr, "; the worst %.1f ms at copy %llu, held by %s (%.1f ms)\n", g_stall.worst_ms,
                   static_cast<unsigned long long>(g_stall.worst_copy), g_stall.worst_part, g_stall.worst_part_ms);
    // the pictures-between drought (drought_note): 0 or 1 in a run at the screen's rate; a long one is 240 fallen to 60
    std::fprintf(stderr, "[aurora-present] redraw drought: the longest run of true frames asked for pictures between with none drawn %llu (copies %llu to %llu), "
                 "runs of %llu or more %llu; cost estimates lowered after a frame's pictures were all passed %llu\n",
                 (unsigned long long)g_drought.longest.load(), (unsigned long long)g_drought.longest_from.load(),
                 (unsigned long long)g_drought.longest_to.load(), (unsigned long long)kDroughtLineFrames, (unsigned long long)g_drought.runs.load(),
                 (unsigned long long)g_drought.lowered.load());
    // the game's marks (aurora_present.h) against the classes: a machine's body draws, and how many the class moved with that machine
    std::fprintf(stderr, "[aurora-present] redraw marks: body draws marked %.1f a frame; their class: that machine %llu, another %llu, none %llu\n",
                 c.frames ? double(c.tagged) / c.frames : 0.0, (unsigned long long)c.tagSame, (unsigned long long)c.tagOther,
                 (unsigned long long)c.tagNone);
    std::fprintf(stderr, "[aurora-present] redraw host drawing: %.1f draws a frame, not marked as the host's %llu in all\n",
                 c.frames ? double(c.host) / c.frames : 0.0, (unsigned long long)c.hostUnmarked);
    if (c.objects != 0)
      std::fprintf(stderr, "[aurora-present] redraw objects: %.1f draws a frame by their slot (AURORA_TAG_OBJECT)\n",
                   c.frames ? double(c.objects) / c.frames : 0.0);
    if (c.flats != 0)
      std::fprintf(stderr, "[aurora-present] redraw flat parts: %llu draws by their slot (AURORA_TAG_FLAT)\n", (unsigned long long)c.flats);
  }
  aurora::core::stop();
}
}  // namespace

extern "C" {

void aurora_present_settings(const AuroraPictureSettings* settings) {
  if (settings == nullptr || settings->size < AURORA_PICTURE_SETTINGS_SIZE_NO_RAYS)
    return;
  const bool rays = settings->size >= offsetof(AuroraPictureSettings, rays) + sizeof(settings->rays);
  std::lock_guard g{s_settings_lock};
  s_settings_asked = {};
  std::memcpy(&s_settings_asked, settings, std::min<std::size_t>(settings->size, sizeof(AuroraPictureSettings)));
  s_settings_asked.size = sizeof(AuroraPictureSettings);
  if (rays)
    s_rays_word.store(true, std::memory_order_relaxed);
  else
    s_settings_asked.rays = aurora::gx::rt::rays_wanted() ? 1u : 0u;
  if (settings->size >= offsetof(AuroraPictureSettings, hdr) + sizeof(settings->hdr))
    s_hdr_word.store(true, std::memory_order_relaxed);
  if (settings->size >= offsetof(AuroraPictureSettings, vrr) + sizeof(settings->vrr))
    s_vrr_word.store(true, std::memory_order_relaxed);
  if (settings->size >= offsetof(AuroraPictureSettings, crt) + sizeof(settings->crt))
    s_crt_word.store(true, std::memory_order_relaxed);
  s_settings_new = true;
}

void aurora_present_motion_blur(int on) { s_motion_blur_word.store(on != 0 ? 1 : 0, std::memory_order_relaxed); }
void aurora_present_per_pixel_lighting(int on) { s_ppl_word.store(on != 0 ? 1 : 0, std::memory_order_relaxed); }
// (an ask to show counts from the frames handed over by then: Aurora may still be behind, drawing the boot's black ones)
int aurora_present_veil(int ask) {
  std::uint64_t handed = 0;
  if (ask == 0 && s != nullptr) {
    std::lock_guard g{s->lock};
    handed = s->stats.frames_in;
  }
  return aurora::gfx::veil(ask, handed);
}

int aurora_present_rays(void) {
  const int state = s_rays_state.load(std::memory_order_relaxed);
  if (state != -2)
    return state;
  namespace rt = aurora::gx::rt;
  return rt::live_state() < 0 ? -1 : rt::rays_shown() ? 2 : rt::rays_wanted() ? 1 : 0;
}

int aurora_present_hdr(void) {
  namespace hdr = aurora::screen::hdr;
  const int state = s_hdr_state.load(std::memory_order_relaxed);
  if (state != -4)
    return state;
  const int why = hdr::why_not();  // (before the first frame: as the start chose)
  return why < 0 ? why : hdr::on() ? 2 : 0;
}

int aurora_present_vrr(AuroraVrrState* out) {
  namespace vrr = aurora::screen::vrr;
  if (out == nullptr || out->size < sizeof(AuroraVrrState))
    return 0;
  const int why = vrr::why_not();
  const vrr::Display d = vrr::display();
  *out = {};
  out->size = sizeof(AuroraVrrState);
  out->vrr = why < 0 ? why : vrr::in_use() ? 1 : vrr::asked() && vrr::at_top() ? 2 : 0;
  out->active = vrr::active();
  out->min_hz = static_cast<float>(d.min_hz), out->max_hz = static_cast<float>(d.max_hz);
  out->cap_hz = static_cast<float>(vrr::cap_hz());
  out->refreshes = static_cast<float>(vrr::measured_refreshes());
  out->presents = static_cast<float>(vrr::measured_presents());
  return 1;
}

int aurora_present_crt(AuroraCrtState* out) {
  namespace crt = aurora::gfx::crt;
  if (out == nullptr || out->size < sizeof(AuroraCrtState))
    return 0;
  *out = {};
  out->size = sizeof(AuroraCrtState);
  out->state = crt::state();
  out->screen_hz = static_cast<float>(crt::screen_hz());
  out->frames_per_hz = static_cast<float>(crt::frames_per_hz());
  out->gain = static_cast<float>(crt::gain());
  out->hdr = crt::in_hdr() ? 1u : crt::hdr_set_aside() ? 2u : 0u;
  out->refreshes = crt::refreshes();
  return 1;
}

void aurora_present_picture_rate(float hz) { aurora::screen::vrr::set_picture_rate(hz > 0 ? static_cast<double>(hz) : 0.0); }

int aurora_present_render_size(uint32_t out[4]) {
  return out != nullptr && aurora::gfx::render_size(out) ? 1 : 0;
}

void aurora_present_picture_shape(float width_over_height) {
  s_picture_shape.store(width_over_height, std::memory_order_relaxed);
}

int aurora_present_start(const AuroraPresentConfig* config) {
  if (s != nullptr || config == nullptr || config->abi != AURORA_PRESENT_ABI || config->ram == nullptr)
    return 0;
  s = new State();
  s->t0 = Clock::now();
  std::fprintf(stderr, "[aurora-present] start asked %.0f ms after the process started\n", aurora::gfx::ms_since_process_start());
  aurora::gx::recomp::set_ram(config->ram, config->ram_size);
  s->data_dir = config->data_dir ? config->data_dir : "";
  s->shot_prefix = config->shot_prefix ? config->shot_prefix : "";
  s->log_path = config->log_path ? config->log_path : "";
  if (config->shots)
    s->shots.assign(config->shots, config->shots + config->shot_count);
  if (config->width)
    s->width = config->width;
  if (config->height)
    s->height = config->height;
  if (config->most_behind)
    s->most_behind = config->most_behind;
  s->window = config->window;
  s->scale = std::clamp<std::uint32_t>(config->scale, 1u, 8u);
  // AURORA_TEST_SIZE=<w>x<h> (tests): the picture's size, whatever the window's
  if (const char* v = std::getenv("AURORA_TEST_SIZE")) {
    unsigned w = 0, h = 0;
    if (std::sscanf(v, "%ux%u", &w, &h) == 2 && w > 0 && h > 0)
      s->width = w, s->height = h;
  }
  if (const char* v = std::getenv("AURORA_MOST_BEHIND"); v != nullptr && std::atoi(v) > 0)  // (tests) the hold's bound, true frames
    s->hold_true_frames = static_cast<std::uint32_t>(std::atoi(v));
  s->running = true;
  aurora::thread::raise_picture_threads_from_env();
  s->thread = std::thread(run);
  return 1;
}

// (nogxW, P5) THE TYPED FRAME LIST (tlist.hpp): the host's buffers are the library's (no free across the two runtimes' heaps)
void* aurora_present_list_alloc(uint32_t bytes, uint32_t* got) { return aurora::fzr::tlist::alloc(bytes, got); }
void aurora_present_list_free(void* buffer) { aurora::fzr::tlist::give(static_cast<std::uint8_t*>(buffer)); }
void aurora_present_list_put(void* buffer, uint32_t used, uint32_t flags) {
  if (buffer == nullptr)
    return;
  if (s == nullptr || s->stopped.load(std::memory_order_relaxed) || used == 0) {
    aurora::fzr::tlist::give(static_cast<std::uint8_t*>(buffer));
    return;
  }
  FZR_STAGE_SAMPLED("gt_list_put");  // (the game's thread: a piece handed over, no copy)
  bool wake = false;
  {
    std::lock_guard g{s->lock};
    s->buildingLists.emplace_back(static_cast<std::uint8_t*>(buffer), used, flags);
    s->buildingListBytes += used;
    s->buildingListCover = s->buildingListCover || (flags & AURORA_LIST_COVER) != 0;
    s->buildingListKeep = s->buildingListKeep || (flags & AURORA_LIST_KEEP) != 0;
    wake = s->walker_idle;
  }
  if (wake)
    s->wake.notify_one();  // (render1-a3s17: Aurora's thread, idle, may walk it now: the pipelined decode)
}

void aurora_present_frame_at(uint64_t position) {
  if (s != nullptr)
    s->next_position = position;
}

void aurora_present_frame_request(uint64_t request, uint64_t newest) {
  if (s != nullptr)
    s->next_request = request, s->next_newest = newest;
}

namespace {
// aurora_present_redraw's calls (the game's thread alone): each request's serial (row 16)
std::uint64_t g_redrawCalls = 0;
// aurora_present_redraw_view's, for the next request (the game's thread alone)
std::array<float, 12> g_redrawView{};
bool g_redrawViewTold = false;
// aurora_present_redraw_host's, for the next request (the game's thread alone): its pictures' host corrections
static_assert(AURORA_REDRAW_HOST_KINDS == aurora::gx::redraw::HostKinds, "a picture holds every host kind");
std::array<std::array<aurora::gx::redraw::Matrix, AURORA_REDRAW_HOST_KINDS>, AURORA_REDRAW_MOST> g_redrawHost{};
std::uint32_t g_redrawHostTold = 0, g_redrawHostKinds = 0;
// aurora_present_redraw_objects', for the next request (the game's thread alone): its pictures' object slots
static_assert(AURORA_REDRAW_OBJECT_SLOTS == aurora::gx::redraw::ObjectSlots, "a picture holds every object slot");
std::array<std::array<aurora::gx::redraw::Matrix, AURORA_REDRAW_OBJECT_SLOTS>, AURORA_REDRAW_MOST> g_redrawObject{};
std::uint32_t g_redrawObjectTold = 0, g_redrawObjectSlots = 0;
// aurora_present_redraw_flat's, for the next request (the game's thread alone): its pictures' flat slots
static_assert(AURORA_REDRAW_FLAT_SLOTS == aurora::gx::redraw::FlatSlots, "a picture holds every flat slot");
std::array<std::array<aurora::gx::redraw::Matrix, AURORA_REDRAW_FLAT_SLOTS>, AURORA_REDRAW_MOST> g_redrawFlat{};
std::uint32_t g_redrawFlatTold = 0, g_redrawFlatSlots = 0;
} // namespace

uint32_t aurora_present_redraw_object_slots(void) { return AURORA_REDRAW_OBJECT_SLOTS; }
void aurora_present_redraw_flat(const float* corrections, uint32_t pictures, uint32_t slots) {
  g_redrawFlatTold = corrections != nullptr && slots != 0 ? std::min<uint32_t>(pictures, AURORA_REDRAW_MOST) : 0;
  g_redrawFlatSlots = std::min<uint32_t>(slots, AURORA_REDRAW_FLAT_SLOTS);
  for (std::uint32_t k = 0; k < g_redrawFlatTold; ++k)
    for (std::uint32_t j = 0; j < g_redrawFlatSlots; ++j)
      std::memcpy(g_redrawFlat[k][j].data(), corrections + 16 * (k * slots + j), sizeof g_redrawFlat[k][j]);
}

void aurora_present_redraw_objects(const float* corrections, uint32_t pictures, uint32_t slots) {
  g_redrawObjectTold = corrections != nullptr && slots != 0 ? std::min<uint32_t>(pictures, AURORA_REDRAW_MOST) : 0;
  g_redrawObjectSlots = std::min<uint32_t>(slots, AURORA_REDRAW_OBJECT_SLOTS);
  for (std::uint32_t k = 0; k < g_redrawObjectTold; ++k)
    for (std::uint32_t j = 0; j < g_redrawObjectSlots; ++j)
      std::memcpy(g_redrawObject[k][j].data(), corrections + 16 * (k * slots + j), sizeof g_redrawObject[k][j]);
}

void aurora_present_redraw_host(const float* corrections, uint32_t pictures, uint32_t kinds) {
  g_redrawHostTold = corrections != nullptr && kinds != 0 ? std::min<uint32_t>(pictures, AURORA_REDRAW_MOST) : 0;
  g_redrawHostKinds = std::min<uint32_t>(kinds, AURORA_REDRAW_HOST_KINDS);
  for (std::uint32_t k = 0; k < g_redrawHostTold; ++k)
    for (std::uint32_t j = 0; j < g_redrawHostKinds; ++j)
      std::memcpy(g_redrawHost[k][j].data(), corrections + 16 * (k * kinds + j), sizeof g_redrawHost[k][j]);
}

namespace {
// aurora_present_redraw_layer's, for the next request (the game's thread alone)
AuroraRedrawLayer g_redrawLayer{};
bool g_redrawLayerTold = false;
bool finite_all(const float* f, std::size_t n) {
  return std::all_of(f, f + n, [](float x) { return std::fabs(x) < 1e7f; });
}
} // namespace

void aurora_present_redraw_layer(const AuroraRedrawLayer* layer) {
  g_redrawLayerTold = layer != nullptr;
  if (layer != nullptr)
    g_redrawLayer = *layer;
}

namespace {
// aurora_present_redraw_views', for the next request (the game's thread alone): Versus's further screens
AuroraRedrawViews g_redrawViews{};
bool g_redrawViewsTold = false;
} // namespace

void aurora_present_redraw_views(const AuroraRedrawViews* views) {
  g_redrawViewsTold = views != nullptr && views->views > 1;
  if (g_redrawViewsTold)
    g_redrawViews = *views;
}

void aurora_present_redraw_view(const float* view) {
  g_redrawViewTold = view != nullptr;
  if (view != nullptr)
    std::memcpy(g_redrawView.data(), view, sizeof g_redrawView);
}

void aurora_present_redraw(const AuroraRedrawRequest* request) {
  const std::uint64_t serial = ++g_redrawCalls;  // (every call, as the host counts its calls: row 16's pairing)
  const bool viewTold = std::exchange(g_redrawViewTold, false);
  const std::uint32_t hostTold = std::exchange(g_redrawHostTold, 0u);
  const std::uint32_t objectTold = std::exchange(g_redrawObjectTold, 0u);
  const std::uint32_t flatTold = std::exchange(g_redrawFlatTold, 0u);
  const bool layerTold = std::exchange(g_redrawLayerTold, false);
  const bool viewsTold = std::exchange(g_redrawViewsTold, false);
  if (s == nullptr || request == nullptr || !aurora::gx::redraw::g_on || !aurora::gfx::pictures_between_asked() ||
      s->stopped.load(std::memory_order_relaxed))
    return;
  auto q = std::make_shared<aurora::gx::redraw::Request>();
  q->machines = request->machines;
  q->view = g_redrawView;
  q->hasView = viewTold && std::all_of(q->view.begin(), q->view.end(), [](float f) { return std::fabs(f) < 1e7f; });
  std::memcpy(q->at.data(), request->at, sizeof request->at);
  // a seat with no machine (its place not a number, or out past any course) has no place: nothing is near it
  for (std::uint32_t i = 0; i < AURORA_REDRAW_MACHINES; ++i) {
    const auto& at = q->at[i];
    if (!(std::fabs(at[0]) < 1e5f && std::fabs(at[1]) < 1e5f && std::fabs(at[2]) < 1e5f))
      q->machines &= ~(1u << i);
  }
  q->pictures.resize(std::min<uint32_t>(request->pictures, AURORA_REDRAW_MOST));
  for (std::size_t k = 0; k < q->pictures.size(); ++k) {
    auto& to = q->pictures[k];
    const auto& from = request->picture[k];
    to.fraction = from.fraction;
    std::memcpy(to.camera.data(), from.camera, sizeof from.camera);
    std::memcpy(to.machine.data(), from.machine, sizeof from.machine);
    for (std::uint32_t j = 0; k < hostTold && j < g_redrawHostKinds; ++j)
      if (std::all_of(g_redrawHost[k][j].begin(), g_redrawHost[k][j].end(), [](float f) { return std::fabs(f) < 1e7f; }))
        to.host[j] = g_redrawHost[k][j];
  }
  // the object slots (aurora_present_redraw_objects): told for every picture of the request and all finite, or none of them
  // (a slot's draws then go by their data's class, the camera's correction: never a picture with the identity for an object)
  if (objectTold >= q->pictures.size() && !q->pictures.empty()) {
    bool fine = true;
    for (std::size_t k = 0; fine && k < q->pictures.size(); ++k)
      for (std::uint32_t j = 0; fine && j < g_redrawObjectSlots; ++j)
        fine = std::all_of(g_redrawObject[k][j].begin(), g_redrawObject[k][j].end(), [](float f) { return std::fabs(f) < 1e7f; });
    if (fine) {
      q->objects = g_redrawObjectSlots;
      for (std::size_t k = 0; k < q->pictures.size(); ++k)
        std::copy_n(g_redrawObject[k].begin(), g_redrawObjectSlots, q->pictures[k].object.begin());
    }
  }
  // the flat slots (aurora_present_redraw_flat): told for every picture of the request and all finite, or none of them
  if (flatTold >= q->pictures.size() && !q->pictures.empty()) {
    bool fine = true;
    for (std::size_t k = 0; fine && k < q->pictures.size(); ++k)
      for (std::uint32_t j = 0; fine && j < g_redrawFlatSlots; ++j)
        fine = std::all_of(g_redrawFlat[k][j].begin(), g_redrawFlat[k][j].end(), [](float f) { return std::fabs(f) < 1e7f; });
    if (fine) {
      q->flats = g_redrawFlatSlots;
      for (std::size_t k = 0; k < q->pictures.size(); ++k)
        std::copy_n(g_redrawFlat[k].begin(), g_redrawFlatSlots, q->pictures[k].flat.begin());
    }
  }
  // layer 1's own (aurora_present_redraw_layer): its view, its machines' places, each picture's corrections (all of them or none)
  const AuroraRedrawLayer& l = g_redrawLayer;
  if (layerTold && l.pictures >= q->pictures.size() && finite_all(l.view, 12)) {
    bool good = true;
    for (std::size_t k = 0; k < q->pictures.size() && good; ++k)
      good = finite_all(l.picture[k].camera, 16) && finite_all(&l.picture[k].machine[0][0], 16 * AURORA_REDRAW_MACHINES);
    if (good) {
      q->layer.on = true;
      q->layer.machines = l.machines;
      std::memcpy(q->layer.view.data(), l.view, sizeof l.view);
      std::memcpy(q->layer.at.data(), l.at, sizeof l.at);
      for (std::uint32_t i = 0; i < AURORA_REDRAW_MACHINES; ++i)
        if (!(std::fabs(l.at[i][0]) < 1e5f && std::fabs(l.at[i][1]) < 1e5f && std::fabs(l.at[i][2]) < 1e5f))
          q->layer.machines &= ~(1u << i);
      for (std::size_t k = 0; k < q->pictures.size(); ++k) {
        std::memcpy(q->pictures[k].layerCamera.data(), l.picture[k].camera, sizeof l.picture[k].camera);
        std::memcpy(q->pictures[k].layerMachine.data(), l.picture[k].machine, sizeof l.picture[k].machine);
      }
    }
  }
  // Versus's further screens (aurora_present_redraw_views): each screen's view, places and corrections, every screen's all finite
  // for every picture or none (every draw then takes screen 0's, as one screen)
  if (viewsTold && !q->pictures.empty()) {
    const std::uint32_t screens = std::min<std::uint32_t>(g_redrawViews.views, AURORA_REDRAW_SCREENS);
    bool good = true;
    for (std::uint32_t v = 1; v < screens && good; ++v) {
      const AuroraRedrawLayer& w = g_redrawViews.screen[v - 1];
      good = w.pictures >= q->pictures.size() && finite_all(w.view, 12);
      for (std::size_t k = 0; k < q->pictures.size() && good; ++k)
        good = finite_all(w.picture[k].camera, 16) && finite_all(&w.picture[k].machine[0][0], 16 * AURORA_REDRAW_MACHINES);
    }
    if (good) {
      q->screens = screens;
      for (std::uint32_t v = 1; v < screens; ++v) {
        const AuroraRedrawLayer& w = g_redrawViews.screen[v - 1];
        auto& to = q->screen[v - 1];
        to.machines = q->machines;  // (the seats with a place, as screen 0's)
        std::memcpy(to.view.data(), w.view, sizeof w.view);
        std::memcpy(to.at.data(), w.at, sizeof w.at);
        for (std::size_t k = 0; k < q->pictures.size(); ++k) {
          std::memcpy(q->pictures[k].screenCamera[v - 1].data(), w.picture[k].camera, sizeof w.picture[k].camera);
          std::memcpy(q->pictures[k].screenMachine[v - 1].data(), w.picture[k].machine, sizeof w.picture[k].machine);
        }
      }
    }
  }
  {
    std::lock_guard g{s->lock};
    if (s->redraw_requests.size() >= State::kRedrawMostWaiting) {
      s->redraw_requests.pop_front();
      ++s->redraw_old;
    }
    s->redraw_requests.push_back({std::move(q), request->position, serial});
  }
  s->wake.notify_all();
  g_presenterWaker.wake();
}

void aurora_present_frame(uint64_t copy) {
  if (s == nullptr || s->stopped.load(std::memory_order_relaxed))
    return;
  aurora::fzr::stagecpu::Scope stage{"gt_frame"};  // (nogxT: the game's thread hands the frame over)
  Frame f;
  f.copy = copy;
  f.in = Clock::now();
  f.position = s->next_position;
  f.request = std::exchange(s->next_request, 0), f.newest = s->next_newest;
  {
    std::unique_lock g{s->lock};
    f.lists = std::move(s->buildingLists), s->buildingLists.clear();
    f.listBytes = std::exchange(s->buildingListBytes, 0), f.listCover = std::exchange(s->buildingListCover, false);
    f.listKeep = std::exchange(s->buildingListKeep, false);
    f.begun = std::exchange(s->open_begun, false);
    s->last_copy = copy;
    ++s->stats.frames_in;
    f.handed = s->stats.frames_in;
    s->stats.bytes_in += f.size();
    // THE BOUND (render1-pace2): once Aurora is up, hold_true_frames TRUE frames waiting, window or not (the picture
    // never more than that behind the game); while Aurora itself starts (half a second) the boot's frames wait, up to
    // most_behind (1800 from gfx_aurora.c). The byte bound below stays as memory's backstop only.
    const std::size_t most = s->up ? s->hold_true_frames : s->most_behind;
    const auto true_waiting_reach = [&] {  // the true frames waiting (every frame handed is one), counted up to the bound
      return std::min(s->queue.size(), most);
    };
    // AURORA_MOST_MB_BEHIND=<MB> (tests only: further behind, the guest's RAM may hold a later frame's lists); AURORA_QUEUE_LOG=<file>: a line a frame, copy, bytes, frames and bytes waiting
    static const std::size_t mostMb = [] {
      const char* v = std::getenv("AURORA_MOST_MB_BEHIND");
      return v != nullptr ? static_cast<std::size_t>(std::atoll(v)) : std::size_t{0};
    }();
    static FILE* queueLog = [] {
      const char* v = std::getenv("AURORA_QUEUE_LOG");
      return v != nullptr ? std::fopen(v, "wb") : nullptr;
    }();
    if (queueLog != nullptr)
      std::fprintf(queueLog, "%llu,%zu,%zu,%zu\n", static_cast<unsigned long long>(copy), f.size(), s->queue.size(), s->bytes_waiting);
    const std::size_t most_bytes = mostMb != 0 ? mostMb << 20 : s->window != nullptr ? State::most_bytes_behind_window : State::most_bytes_behind;
    // (render1-pace, main 2026-11-25) OVER THE BOUND: the LAST resort, behind the catch-up and its floor: the game's thread
    // waits here until Aurora has taken enough frames (memory stays bounded, the picture stays current, the game slows as an
    // overloaded console would); never a stop for being behind. Every wait is counted and its time said a second (a
    // decision 41 problem: it slows the race itself). Only a renderer that takes NO frame for 10 s (hung, not slow) is
    // stopped for the run, as before.
    const auto over = [&] {
      return (s->up ? true_waiting_reach() >= most : s->queue.size() >= most) || s->bytes_waiting + f.size() > most_bytes;
    };
    if (over()) {
      const auto began = Clock::now();
      s->held_since = began;
      auto last_take = began;
      std::uint64_t taken = s->taken_count;
      bool hung = false;
      while (over() && !s->stopped.load(std::memory_order_relaxed) && !s->quit) {
        s->taken_cv.wait_for(g, std::chrono::milliseconds(100));
        const auto now = Clock::now();
        if (s->taken_count != taken)
          taken = s->taken_count, last_take = now;
        else if (now - last_take >= std::chrono::seconds(10)) {
          hung = true;
          break;
        }
      }
      const auto held = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - began).count());
      s->held_since = Clock::time_point{};
      ++s->held_waits;
      s->held_ns += held;
      s->held_most_ns = std::max(s->held_most_ns, held);
      if (hung) {
        stop_for_run("Aurora's thread took no frame for 10 s");
        leave_if_asked();
        s->queue.clear();
        s->bytes_waiting = 0;
        return;
      }
      if (s->stopped.load(std::memory_order_relaxed))
        return;
    }
    {  // the hold's line, a second at most while it holds: what the bound cost the game
      static Clock::time_point line_at{};
      static std::uint64_t waits0 = 0, ns0 = 0;
      const auto now = Clock::now();
      if (s->held_waits != waits0 && now - line_at >= std::chrono::seconds(1)) {
        std::fprintf(stderr, "[aurora-present] held the game %.1f ms (%llu waits) since the last such line: Aurora over its bound "
                             "(%zu frames, %zu of them true, %.1f MB waiting); the longest wait %.1f ms, %llu waits in all\n",
                     static_cast<double>(s->held_ns - ns0) / 1e6, static_cast<unsigned long long>(s->held_waits - waits0),
                     s->queue.size(), s->queue.size(),
                     static_cast<double>(s->bytes_waiting) / 1048576.0, static_cast<double>(s->held_most_ns) / 1e6,
                     static_cast<unsigned long long>(s->held_waits));
        line_at = now, waits0 = s->held_waits, ns0 = s->held_ns;
      }
    }
    s->bytes_waiting += f.size();
    s->queue.push_back(std::move(f));
    s->stats.most_behind = std::max<uint64_t>(s->stats.most_behind, s->queue.size());
  }
  s->wake.notify_one();
  g_presenterWaker.wake();
  // AURORA_TEST_LOCKSTEP=1 (tests only, off by default): the game waits here until Aurora has taken every frame before this one, so none
  // waits behind another and none is left undrawn: every true frame is drawn and traced, in order, whatever else the PC runs. Two runs of
  // one race then give the rays the same frames and the same history, and a test picture at a copy is the same moment (the look check).
  // (render1-a3s18) AURORA_TEST_LOCKSTEP_PRESENTED=1 beside AURORA_TEST_LOCKSTEP=1 (tests only): the game waits until Aurora has also
  // PRESENTED every frame before this one (decoded), so Aurora's thread is idle when the next frame's pieces come: the pipelined
  // decode begins nearly every frame early (the early path's proof with picture sums). (render1-a3s20) A switch of its own, not
  // LOCKSTEP=2: every other reader of AURORA_TEST_LOCKSTEP (mblur, redraw, batch's draws_wait_for_pipelines, the exe's clock and
  // driver) takes only '1', so =2 drew with no wait for pipelines (Loop Cross rows 4, 11-14, 63, 77 differed: a3s20-E1)
  static const int lockstepMode = [] {
    const char* v = std::getenv("AURORA_TEST_LOCKSTEP");
    const char* p = std::getenv("AURORA_TEST_LOCKSTEP_PRESENTED");
    return v != nullptr && v[0] == '1' ? (p != nullptr && p[0] == '1' ? 2 : 1) : 0;
  }();
  const bool lockstep = lockstepMode != 0;
  // AURORA_TEST_LOCKSTEP_WAIT_S (30; 0: no bound): the longest this wait lasts. Past it the game goes on (the frame stays queued,
  // as without lockstep) and ONE line says what it waited on: the frames still queued and their copies, whether Aurora's thread
  // runs, its decoded / drawn counts (frame traces 2026-11-22: an AURORA_FZR=0 replay of a 0x19F stream sat here unbounded with
  // no line after copy 202)
  static const long long lockstepWaitMs = [] {
    const char* v = std::getenv("AURORA_TEST_LOCKSTEP_WAIT_S");
    return v != nullptr ? std::atoll(v) * 1000ll : 30000ll;
  }();
  if (lockstep) {
    const auto began = std::chrono::steady_clock::now();
    for (;;) {
      {
        std::lock_guard g{s->lock};
        if ((s->queue.empty() && (lockstepMode != 2 || s->decoded.load(std::memory_order_acquire) >= s->stats.frames_in)) ||
            s->stopped.load(std::memory_order_relaxed))
          break;
        if (lockstepWaitMs > 0 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count() >= lockstepWaitMs) {
          std::fprintf(stderr,
                       "[aurora-present] lockstep: copy %llu waited %lld s for Aurora's thread to take the frames before it; it goes on. "
                       "Waiting on: %zu frames queued (copies %llu..%llu, %zu bytes), Aurora's thread %s, decoded %llu, frames in %llu, "
                       "drawn %llu, pictures %llu, fatal %d\n",
                       static_cast<unsigned long long>(copy), lockstepWaitMs / 1000, s->queue.size(),
                       static_cast<unsigned long long>(s->queue.front().copy), static_cast<unsigned long long>(s->queue.back().copy),
                       s->bytes_waiting, s->running.load(std::memory_order_relaxed) ? "running" : "NOT running",
                       static_cast<unsigned long long>(s->decoded.load(std::memory_order_relaxed)),
                       static_cast<unsigned long long>(s->stats.frames_in), static_cast<unsigned long long>(s->stats.frames_drawn),
                       static_cast<unsigned long long>(s->stats.pictures), s->fatal.load(std::memory_order_relaxed) ? 1 : 0);
          std::fflush(stderr);
          break;
        }
      }
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  }
}

// (render1-a3r15; aurora_present.h) the presents that reached the surface, any kind (gfx/frame.hpp shown_count)
uint64_t aurora_present_shown() { return aurora::gfx::shown_count(); }

// (nogxD2, THE START GATE; aurora_present.h) a frame with nothing of the game's: the cover's own picture (its ring) drawn on it
int aurora_present_idle_frame() {
  if (s == nullptr || s->stopped.load(std::memory_order_relaxed))
    return 0;
  Frame f;
  f.copy = 0;
  f.in = Clock::now();
  f.position = s->next_position;
  f.newest = s->next_newest;
  {
    std::lock_guard g{s->lock};
    if (s->queue.size() >= 2 || s->open_begun) {
      // (render1-vk21) why the gate's frame is not handed, every 300th refusal: the queue, a begun frame, and the last mark Aurora's
      // thread passed (gfx/stall.hpp; read from this thread: a log number only) with its age
      static std::uint32_t s_refused = 0;
      if (s_refused++ % 300 == 0) {
        namespace st = aurora::gfx::stall;
        int last = 0;
        for (int m = 1; m < st::Count; ++m)
          if (st::g_at[m] > st::g_at[last])
            last = m;
        std::fprintf(stderr, "[aurora-present] (render1-vk21) the start gate's frame not handed (%u times): %zu frames queued, a frame "
                     "begun %d, decoded %llu of %llu handed; Aurora's thread's last mark %d, %.0f ms ago; the render worker's last "
                     "frame %llu\n", s_refused, s->queue.size(), s->open_begun ? 1 : 0,
                     static_cast<unsigned long long>(s->decoded.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(s->stats.frames_in), last,
                     std::chrono::duration<double, std::milli>(st::Clock::now() - st::g_at[last]).count(),
                     static_cast<unsigned long long>(st::g_workerFrame.load(std::memory_order_relaxed)));
      }
      return 0;  // (the renderer still has frames to draw, or one begun before its copy: nothing more queued; the gate's pace asks again)
    }
    ++s->stats.frames_in;
    f.handed = s->stats.frames_in;
    s->queue.push_back(std::move(f));
  }
  s->wake.notify_one();
  g_presenterWaker.wake();
  return 1;
}
int aurora_present_prepare_waiting() { return aurora::fzr::prepare_waiting() ? 1 : 0; }

int aurora_present_take(AuroraPresentPicture* out) {
  if (s == nullptr || out == nullptr)
    return 0;
  if (s->stopped.load(std::memory_order_relaxed))
    return -1;
  std::lock_guard g{s->lock};
  if (!s->fresh)
    return 0;
  std::swap(s->front, s->ready);
  s->fresh = false;
  ++s->stats.pictures_taken;
  out->rgba = s->front.rgba.data();
  out->width = s->front.width;
  out->height = s->front.height;
  out->copy = s->front.copy;
  return 1;
}

uint64_t aurora_present_decoded(void) {
  if (s == nullptr)
    return UINT64_MAX;
  {
    // Stopped (or a fatal error, a failed start): "all decoded" only once Aurora's thread reads main memory no more: no
    // frame waits and the last one it took is decoded. A stop came while that thread still drained the frame in hand, and
    // "all" at once let gfx_retire free a race's arena under its texture read (render1-a3r6's c1 on the test PC: an access
    // violation in texel_hash_now, fence 2072 freed against "all"). Until then the true count: a frame it took and never
    // drains (a fatal error parked on that thread, a catch-up frame with no drawn frame after it) keeps what it may read.
    std::lock_guard g{s->lock};
    const std::uint64_t decoded = s->decoded.load(std::memory_order_acquire);
    if ((s->stopped || s->fatal || s->stats.failed != 0) && s->queue.empty() && decoded >= s->taken_handed)
      return UINT64_MAX;
    return decoded;
  }
}

uint64_t aurora_present_screenshot(const char* path_utf8) {
  if (s == nullptr || path_utf8 == nullptr || path_utf8[0] == '\0')
    return 0;
  {
    std::lock_guard g{s->lock};
    if (s->stopped || s->fatal)
      return 0;
  }
  std::lock_guard g{player_shot::lock};
  if (!player_shot::asked_path.empty() || player_shot::taking != 0)
    return 0;
  player_shot::asked_path = path_utf8;
  return ++player_shot::asked;
}

uint64_t aurora_present_screenshot_done(int* ok) {
  const std::uint64_t number = player_shot::done.load(std::memory_order_acquire);
  if (ok != nullptr)
    *ok = player_shot::done_ok.load(std::memory_order_relaxed);
  return number;
}

// (gpu-1 piece 6) the walk's disc: the host's reader, with this library's own file (path, size, time written) beside the host's build
// in the kept result's key (lib/fzr/disc_walk.cpp kept_key: a rebuilt library walks again)
void aurora_present_disc_reader(const AuroraDiscReader* reader) {
  if (reader == nullptr || reader->entry == nullptr || reader->read == nullptr)
    return;
  aurora::fzr::disc_walk::Reader r;
  r.user = reader->user, r.count = reader->count, r.entry = reader->entry, r.read = reader->read, r.source = reader->source;
  r.build = reader->build != nullptr ? reader->build : "";
  std::string self;
#ifdef _WIN32
  HMODULE module = nullptr;
  wchar_t path[1024] = L"";
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&aurora_present_disc_reader), &module) &&
      module != nullptr && GetModuleFileNameW(module, path, 1024) != 0) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (GetFileAttributesExW(path, GetFileExInfoStandard, &a))
      self = std::to_string(static_cast<uint64_t>(a.nFileSizeHigh) << 32 | a.nFileSizeLow) + " " +
             std::to_string(static_cast<uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime);
    char narrow[3072];
    if (WideCharToMultiByte(CP_UTF8, 0, path, -1, narrow, sizeof narrow, nullptr, nullptr) > 0)
      self = std::string(narrow) + " " + self;
  }
#else
  Dl_info info{};
  if (dladdr(reinterpret_cast<const void*>(&aurora_present_disc_reader), &info) != 0 && info.dli_fname != nullptr) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(info.dli_fname, ec);
    const auto when = std::filesystem::last_write_time(info.dli_fname, ec);
    self = std::string(info.dli_fname) + " " + std::to_string(size) + " " + std::to_string(static_cast<long long>(when.time_since_epoch().count()));
  }
#endif
  r.build += " | renderer " + (self.empty() ? std::string("(its file unknown)") : self);
  aurora::fzr::disc_walk::set_reader(r);
}

void aurora_present_texture_packs(const AuroraTexturePacks* packs) {
  const auto text = [](const char* v) { return std::string_view{v != nullptr ? v : ""}; };
  if (packs == nullptr) {
    aurora::gfx::texture_replacement::set_texture_packs({}, {}, {});
    return;
  }
  aurora::gfx::texture_replacement::set_texture_packs(text(packs->root), text(packs->game_id), text(packs->dump_dir));
}

void aurora_present_texture_pack_state(AuroraTexturePackState* out) {
  if (out == nullptr)
    return;
  const auto p = aurora::gfx::texture_replacement::pack_state();
  *out = {};
  out->state = p.state;
  out->files = p.files;
  out->folders = p.folders;
  out->resident = p.resident;
  out->resident_bytes = p.residentBytes;
  out->pending = p.pending;
  out->prefetches = p.prefetches;
  out->dumped = p.dumped;
}

const char* aurora_present_unmet(void) { return aurora::core::unmet_requirement(); }
const char* aurora_present_pipelines_refused(void) { return aurora::core::pipelines_refused(); }
const char* aurora_present_device_failed(int* lost) { return aurora::core::device_failure(lost); }  // (lost-1)

void aurora_present_stats(AuroraPresentStats* out) {
  if (out == nullptr)
    return;
  *out = {};
  if (s == nullptr)
    return;
  std::lock_guard g{s->lock};
  *out = s->stats;
  out->stopped = s->stopped ? 1 : 0;
  out->feed_ms_median = median(s->feed_ms);
  out->present_ms_median = median(s->present_ms);
  out->readback_ms_median = median(s->readback_ms);
  out->overflow_drops = aurora_overflow_drops();
  out->fatal = s->fatal ? 1 : 0;
  out->scale = s_followed.on ? 0 : s->scale;
  out->pictures_between = s->redraw_drawn.load(std::memory_order_relaxed);
}

#ifdef _WIN32
// This library's detach at the process's end (reserved != null: ExitProcess, not FreeLibrary), before its static objects'
// destructors run (the C runtime calls DllMain first): after a fatal error the process ends here, as
// aurora_present_end_if_fatal ends it, for a host that did not call that
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
  if (reason == DLL_PROCESS_DETACH && reserved != nullptr && s != nullptr && s->fatal) {
    DWORD code = 0;
    if (!GetExitCodeProcess(GetCurrentProcess(), &code) || code == STILL_ACTIVE)
      code = 0;
    end_process_after_fatal(static_cast<UINT>(code), false);
  }
  return TRUE;
}
#endif

// what the library has whatever the start's switches (the host's textures and copies), then the rest (features_switched)
static uint32_t features_switched(void);
// (AURORA_FEATURE_MBLUR: the library has the motion blur; its motion attachment is the start's AURORA_MBLUR=1)
uint32_t aurora_present_features(void) {
  return AURORA_FEATURE_HOST_COPIES | AURORA_FEATURE_MBLUR | AURORA_FEATURE_OBJECT_SLOTS | AURORA_FEATURE_HDR | AURORA_FEATURE_FLAT_SLOTS |
         AURORA_FEATURE_SCREENSHOT | AURORA_FEATURE_VRR | AURORA_FEATURE_CRT | AURORA_FEATURE_PPL | AURORA_FEATURE_TEXTURE_PACKS | AURORA_FEATURE_VEIL |
         AURORA_FEATURE_SCENE_LOAD | AURORA_FEATURE_MIRROR | features_switched();  // (render1-vk22: the scene load on Vulkan, lib/gx/sload.hpp)
}
static uint32_t features_switched(void) {
  // (AURORA_GBUF asked: the device takes it at its start, with no MSAA; aurora_present_motion does nothing without it)
  const char* gbuf = std::getenv("AURORA_GBUF");
  const char* rt = std::getenv("AURORA_RT");
  const char* ident = std::getenv("AURORA_IDENT");
  const bool g = gbuf != nullptr && gbuf[0] == '1';
  const bool idents = g || (rt != nullptr && rt[0] == '1') || (ident != nullptr && ident[0] == '1');
  // (AURORA_FEATURE_NO_GX: STEP F's assertion, nogxC2 B6: always: the host passes no GX draw byte)
  return AURORA_FEATURE_NO_GX | (aurora::fzr::tlist::on() ? AURORA_FEATURE_TYPED_LIST : 0u) | AURORA_FEATURE_PREPARED_UP_FRONT | AURORA_FEATURE_TEX_WRITES | AURORA_FEATURE_RAM_BASE | AURORA_FEATURE_PREPARE_TEXTURE | AURORA_FEATURE_LAYER | AURORA_FEATURE_VIEW_LAYERS | AURORA_FEATURE_DECODED | AURORA_FEATURE_FZR | AURORA_FEATURE_COVER | AURORA_FEATURE_REDRAW_LAYER | AURORA_FEATURE_HOST_SCOPE | (g ? AURORA_FEATURE_GBUF : 0u) |
         (idents ? AURORA_FEATURE_DRAW_IDENT : 0u);
}

uint32_t aurora_present_fzr_parts(void) { return aurora::fzr::parts(); }


void aurora_present_pipelines_ahead(const char* set) { aurora::gfx::pipelines_ahead(set); }

int aurora_present_scene_load_extent(float* extent, float* clock) {
  float e = 0.f, c = 0.f;
  if (!aurora::gx::sload::extent(e, c))
    return 0;  // (none measured yet)
  if (extent != nullptr)
    *extent = e;
  if (clock != nullptr)
    *clock = c;
  return 1;
}

volatile uint64_t* aurora_present_given_held(void) { return aurora::fzr::kit::given_held(); }  // (render1-vk138: THE RECEIPTS)
void aurora_present_stop(void) {
  aurora::thread::times_line("at the stop");  // (AURORA_THREAD_TIMES=1)
  // The runner's process ends right after this: Aurora's pipelines and device are left to its end, not released one by
  // one (9-11 s of a frozen window after a long session).
  aurora::screen::g_processEnding.store(true, std::memory_order_relaxed);
  // The stop (Aurora's thread told to quit and joined) on a thread of its own, waited
  // for here until it is done or Aurora has a fatal error: a thread a fatal error parked (before the stop or during it, on
  // any of Aurora's threads, the render worker's and the compile threads' among them) is never joined, so the stop never
  // waits for ever, in any order of close. Without a fatal error this is the stop as before, in the same order.
  auto joined = std::make_shared<std::atomic<bool>>(false);
  std::thread([joined] {
    pace::g_quit.store(true, std::memory_order_relaxed);
    if (s != nullptr) {
      {
        std::lock_guard g{s->lock};
        s->quit = true;
      }
      s->wake.notify_one();
      s->carry_wake.notify_all();
      wake_waiters();
      if (s->thread.joinable() && !s->fatal)
        s->thread.join();
    }
    std::fprintf(stderr, "%s\n", aurora::fzr::lift_line("the run's end").c_str());  // (render1-a3r6: made after the lift, by kind)
    aurora::gx::sload::say_end();  // (render1-vk165: THE LOAD's COVER CHECK, the run's end)
    shot_writer::drain();  // (the test pictures still being written)
    joined->store(true);
  }).detach();
  while (!joined->load()) {
    if (s != nullptr && s->fatal) {
      std::fprintf(stderr, "[aurora-present] stop: Aurora had a fatal error, its threads are left (the process ends without them)\n");
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  // (s is kept: a picture taken before the stop may still be read; the process ends soon after)
}


}
