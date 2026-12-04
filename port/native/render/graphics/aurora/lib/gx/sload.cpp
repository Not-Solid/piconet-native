// The scene load's CPU side on the Vulkan frame walk (sload.hpp; render1-vk22, the behaviour of the Dawn build's sload.cpp at
// 338199a): GX_AURORA_SCENE_LOAD's numbers and its encoder tasks; the passes themselves are sload_vk's.
#include "sload.hpp"

#include "fifo.hpp"
#include "redraw.hpp"
#include "sload_numbers.hpp"
#include "sload_vk.hpp"
#include "../fzr/models.hpp"
#include "../fzr/order.hpp"
#include "../gfx/pipeline_cache.hpp"
#include "../gfx/recording.hpp"
#include "../vk/frame.hpp"

#include <aurora/gfx.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace aurora::gx::sload {
namespace {
using namespace numbers;
constexpr u32 FrameRing = 32;
std::array<Frame, FrameRing> s_frames;
u32 s_frameNext = 0;
enum : u32 { Load = 0, Keep = 1, Lay = 2, MachineKeep = 3, MachineLook = 4 };  // (3, 4: render1-vk135, the machine's own load)
struct Payload {
  u32 slot = 0;
  u32 kind = Load;
  float share = 1;  // (Lay: the HUD's)
};

// ---- the stream's thread
std::atomic<gfx::EncoderTaskId> s_task{gfx::InvalidEncoderTask};
bool s_loadBefore = false;  // the frame before had the command
bool s_commandNow = false;
float s_lastP[6]{};
bool s_haveP = false;
float s_clockBefore = 0;
float s_anchorWorld[3]{}, s_travel[2]{};
bool s_anchorKnown = false;
bool s_clockKnown = false;  // the frame before had the command too
float s_hudNow = 1;          // this frame's command's HUD share (1: none, nothing kept)
bool s_posted = false, s_kept = false;
bool s_measureNow = false, s_measureBefore = false;
// (the end lines': 0 frames with the command, 1 pictures drawn, 2 of them between, 3 the anchor's late markers not put, 5 frames that
// asked for the measure, 6 measures read back, 7 tasks not pushed, 8 keeps drawn, 9 lays drawn; render1-vk135, the machine's own
// load: 10 frames with it, 11 its pictures drawn, 12 of them between, 4 its keeps not drawn)
std::atomic<u64> s_count[14]{};  // (13: keeps not laid, render1-vk144)
float s_machineClockBefore = 0;
bool s_machineKnown = false, s_machineNow = false;

// ---- THE LOAD's COVER CHECK (render1-vk165; the host's v6 words): from a world change's BEGIN (its first command, its number) to its
// END (the host's `ended` word) every picture presented is drawn under that change's command. The stream's thread knows the change
// running and marks each frame at its end (the change, whether a command of the change's came in it, the most built it may be); the
// render worker's display-copy hook judges each picture (true and between): a picture of a change the look did not draw in (the
// world whole in it), or one whose clock at the anchor is past what the change allows (more built than it should be), is a FAILURE
u32 s_change = 0;            // the change running, as its commands say (0 none)
u32 s_cmdChange = 0;         // this frame's command's change (0: none of a change's this frame)
float s_cmdAllow = 0;        // ... and its `allow`
// THE CHANGE's PLACE (flick-1): the world's render viewport, depth range and perspective as the host's own command of a change had
// them at its post point (where the world is drawn). THE COVER draws there, never at the place in force at the display copy: a frame
// drawn behind that ends with the machines' shadow pictures (a 128x128 logical place at the top left) had the look drawn in that
// corner only, the new world whole around it (the owner's replay PLAY, 0.7.33)
struct Place {
  float p[6]{};
  float vp[4]{};
  float depth[2]{};
  bool ok = false;
};
Place s_place;  // (the stream's thread: the newest world command's own, from the host)
struct Mark {
  u64 frame = ~0ull, copy = 0;  // (copy: the host's copy to the display it ends with)
  u32 change = 0;
  float allow = 0;
  bool covered = false;
  float place[4]{};  // (the change's place: the world's viewport the look must cover; placeOk false: none known yet)
  bool placeOk = false;
  bool byCover = false;  // (the frame came with no command of its own: drawn under THE COVER)
};
constexpr u32 MarkRing = 64;
std::array<Mark, MarkRing> s_marks;  // (the stream thread writes a frame's at its end, before the worker walks it)
std::mutex s_marksLock;
// (the counts: 0 changes begun, 1 changes ended, 2 frames of a change, 3 of them with no command of its own, 4 pictures of a change,
// 5 of them between, 6 FAILURES no command, 7 FAILURES past the allowed, 8 frames drawn under the change's newest command; flick-1:
// 9 FAILURES a part (the look drawn over less than the change's place: the rest whole), 10 pictures whose frame's mark was gone (not
// judged), 11 of the part FAILURES between)
std::atomic<u64> s_ck[12]{};
// (the render worker's: what the look drew in the picture being drawn now, and where)
struct Picture {
  bool loaded = false;
  float clock = 0;
  float vp[4]{};
} s_pic;
bool s_coverCall = false;  // (the stream's thread: command() called by THE COVER, not by the host)
bool cover_old_place() noexcept {  // (a test, flick-1: AURORA_SLOAD_COVER_PLACE=0, THE COVER at the place in force at the copy: 0.7.33's)
  static const bool old = [] {
    const char* v = std::getenv("AURORA_SLOAD_COVER_PLACE");
    return v != nullptr && v[0] == '0';
  }();
  return old;
}
// THE COVER (render1-vk165): the change's newest command, for a frame of the change's that reaches its display copy with none of its own
std::array<u8, sizeof(Host)> s_newest{};
bool s_newestOk = false;
bool s_movedSince = false;  // main memory moved (a cut) since the newest: a frame with none of its own is of the world the change goes to
bool s_coveredNow = false;  // this frame's command is THE COVER's (none of its own came)
void cover_line(const char* why) noexcept;
void change_words(const Host& h, u32 size) noexcept {
  if (size < ChangeBytes)
    return;
  if (h.ended != 0 && h.ended == s_change) {
    s_change = 0, s_newestOk = false;
    s_ck[1].fetch_add(1, std::memory_order_relaxed);
    cover_line("a change over");
  }
  if (h.change != 0 && h.change != s_change) {
    if (s_change != 0)
      s_ck[1].fetch_add(1, std::memory_order_relaxed);  // (taken over: a new change's first command ends the one before)
    s_change = h.change, s_newestOk = false;
    s_ck[0].fetch_add(1, std::memory_order_relaxed);
  }
}
void say(const char* why) noexcept {
  std::fprintf(stderr, "aurora: scene load (%s): %llu frames with the command, %llu pictures drawn (%llu between); the HUD's share kept "
               "%llu, laid %llu, keeps not laid %llu%s; measures asked %llu, read back %llu; tasks not pushed %llu, the anchor's late markers "
               "not put %llu; pipelines made %u\n",
               why, (unsigned long long)s_count[0].load(), (unsigned long long)s_count[1].load(), (unsigned long long)s_count[2].load(),
               (unsigned long long)s_count[8].load(), (unsigned long long)s_count[9].load(), (unsigned long long)s_count[13].load(),
               s_count[13].load() != 0 ? " (THE HUD CHECK FAILURE: kept at the post, no HUD's end)" : "",
               (unsigned long long)s_count[5].load(), (unsigned long long)s_count[6].load(), (unsigned long long)s_count[7].load(),
               (unsigned long long)s_count[3].load(), sload_vk::pipelines_made());
  if (s_count[10].load() != 0)
    std::fprintf(stderr, "aurora: scene load (%s): THE MACHINE's OWN LOAD: %llu frames with it, %llu pictures drawn (%llu between), "
                 "its keeps not drawn %llu\n", why, (unsigned long long)s_count[10].load(), (unsigned long long)s_count[11].load(),
                 (unsigned long long)s_count[12].load(), (unsigned long long)s_count[4].load());
}

// ---- the render worker
const redraw::Picture* s_between = nullptr;
u32 s_betweenMachines = 0;
u32 s_next = 0;  // the numbers' ring slot (sload_vk)
u32 s_seed = 0;
// the measure's words (sload_vk Reads): free (0) or written by a frame on the GPU (1), read once that frame is done (vk::retire)
struct Measure {
  std::array<int, sload_vk::Reads> state{};
  std::array<float, sload_vk::Reads> clock{};
  std::array<u64, sload_vk::Reads> number{};
  u32 next = 0;
  u64 asked = 0;
};
Measure s_measure;  // (the render worker's: the retire list runs there too)
std::atomic<u64> s_extentNow{0}, s_extentNumber{0};
// the preparation: what the pass's pipelines were made for
struct Prepared {
  VkSampleCountFlagBits samples = VkSampleCountFlagBits(0);
  VkFormat format = VK_FORMAT_UNDEFINED;
  bool done = false;
} s_prepared;

vkpost::Use use_of(const vk::Img& i, VkFormat f, VkImageLayout layout, VkImageAspectFlags aspect, const vk::EfbView& e) {
  vkpost::Use u;
  u.image = i.i, u.view = i.v, u.layout = layout, u.aspect = aspect, u.format = f, u.width = e.extent.width, u.height = e.extent.height;
  u.samples = static_cast<VkSampleCountFlagBits>(e.samples == 0 ? 1u : e.samples);
  return u;
}
VkImageAspectFlags depth_aspect(VkFormat f) {
  const bool stencil = f == VK_FORMAT_D32_SFLOAT_S8_UINT || f == VK_FORMAT_D24_UNORM_S8_UINT;
  return VK_IMAGE_ASPECT_DEPTH_BIT | (stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u);  // (the barriers' aspects: the image's whole)
}

// The measure read back (the retire list: its frame done on the GPU): the newest published; an older one come back after it dropped
void publish(u32 k) noexcept {
  auto& m = s_measure;
  const float v = sload_vk::measured(k);
  m.state[k] = 0;
  if (v < 0.f || m.number[k] <= s_extentNumber.load(std::memory_order_relaxed))
    return;
  s_extentNow.store(static_cast<u64>(std::bit_cast<u32>(v)) << 32 | std::bit_cast<u32>(m.clock[k]), std::memory_order_relaxed);
  s_extentNumber.store(m.number[k], std::memory_order_release);
  s_count[6].fetch_add(1, std::memory_order_relaxed);
}

// THE TASK (the backend's walk, at the task's place; again in every picture between)
void run(void*, VkCommandBuffer cb, vk::EfbView& efb, const void* data, uint32_t size, uint64_t) {
  if (size < sizeof(Payload) || efb.color.i == VK_NULL_HANDLE)
    return;
  Payload p;
  std::memcpy(&p, data, sizeof p);
  const vk::Dev& d = vk::device();
  const vkpost::Use target = use_of(efb.color, efb.colorFormat, efb.colorLayout, VK_IMAGE_ASPECT_COLOR_BIT, efb);
  if (p.kind == Keep) {
    if (sload_vk::keep(d, cb, target))
      s_count[8].fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (p.kind == MachineKeep) {  // (render1-vk135) the picture and the depth without the machine: what it dissolves into
    sload_vk::Inputs in;
    in.target = target;
    if (efb.depth.i != VK_NULL_HANDLE)
      in.depth = use_of(efb.depth, efb.depthFormat, efb.depthLayout, depth_aspect(efb.depthFormat), efb);
    if (!sload_vk::keep(d, cb, target) || efb.depth.i == VK_NULL_HANDLE || !sload_vk::keep_depth(d, cb, in))
      s_count[4].fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (p.kind == Lay) {
    if (sload_vk::lay(d, cb, target, p.share))
      s_count[9].fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (efb.depth.i == VK_NULL_HANDLE)
    return;
  const Frame& now = s_frames[p.slot % FrameRing];
  sload_vk::Inputs in;
  in.target = target;
  in.depth = use_of(efb.depth, efb.depthFormat, efb.depthLayout, depth_aspect(efb.depthFormat), efb);
  if (p.kind == MachineLook) {  // (render1-vk135) after the machine's own draws (the late marker's): the machine's look
    const u32 mslot = s_next++;
    if (sload_vk::machine(d, cb, in, machine_params_of(now, gfx::g_drawingBetween ? s_between : nullptr, s_betweenMachines, s_seed), mslot)) {
      s_count[11].fetch_add(1, std::memory_order_relaxed);
      if (gfx::g_drawingBetween)
        s_count[12].fetch_add(1, std::memory_order_relaxed);
    }
    return;
  }
  if (!gfx::g_drawingBetween)
    ++s_seed;
  const u32 slot = s_next++;
  const sload_vk::Params q = params_of(now, gfx::g_drawingBetween ? s_between : nullptr, s_betweenMachines, s_seed);
  if (!sload_vk::load(d, cb, in, q, slot))
    return;
  s_pic.loaded = true, s_pic.clock = q.time[0];  // (THE LOAD's COVER CHECK: this picture's look, judged at its display copy)
  std::memcpy(s_pic.vp, now.vp, sizeof s_pic.vp);  // (... and where it was drawn: the look discards every pixel outside it)
  // the farthest drawn thing, while the host waits for it (a true frame's: a picture between's depth is the true frame's moved)
  if (now.measure && !gfx::g_drawingBetween) {
    auto& m = s_measure;
    for (u32 i = 0; i < sload_vk::Reads; ++i) {
      const u32 k = (m.next + i) % sload_vk::Reads;
      if (m.state[k] != 0)
        continue;
      if (sload_vk::measure(d, cb, in, slot, k)) {
        m.next = (k + 1) % sload_vk::Reads;
        m.state[k] = 1, m.clock[k] = now.host.clock, m.number[k] = ++m.asked;
        vk::retire([k] { publish(k); });
      }
      break;
    }
  }
  const u64 drawn = s_count[1].fetch_add(1, std::memory_order_relaxed) + 1;
  if (gfx::g_drawingBetween)
    s_count[2].fetch_add(1, std::memory_order_relaxed);
  if (drawn == 1)
    std::fprintf(stderr, "aurora: scene load: its first picture drawn (MSAA %u; the anchor's own draws after it, real)\n", efb.samples);
  else if (drawn % 600 == 0)
    say("every 600 pictures");
}

// THE PREPARATION (WorldDrawn, every frame drawn: a compare; the pipelines made at the first, under the boot's cover, and again only
// when the EFB's samples or format change)
void prepare_hook(void*, VkCommandBuffer, vk::EfbView& efb, uint64_t frameId) {
  const auto samples = static_cast<VkSampleCountFlagBits>(efb.samples == 0 ? 1u : efb.samples);
  Prepared& pr = s_prepared;
  if (pr.done && pr.samples == samples && pr.format == efb.colorFormat)
    return;
  const bool first = !pr.done;
  pr = Prepared{samples, efb.colorFormat, true};
  const double t0 = gfx::ms_since_process_start();
  const int made = sload_vk::prepare(vk::device(), samples, efb.colorFormat);
  std::fprintf(stderr, "aurora: scene load: its pipelines %s at frame %llu: %d made in %.1f ms (MSAA %d, format %d; %u made since the start)\n",
               first ? "made ahead" : "made again for the EFB's change", (unsigned long long)frameId, made,
               gfx::ms_since_process_start() - t0, static_cast<int>(samples), static_cast<int>(efb.colorFormat), sload_vk::pipelines_made());
}

// THE LOAD's COVER CHECK's judge (BeforeDisplayCopy, every picture presented: true and between), render worker
void cover_hook(void*, VkCommandBuffer, vk::EfbView&, uint64_t frameId) {
  const Picture pic = s_pic;
  s_pic = Picture{};
  Mark m;
  {
    std::lock_guard g{s_marksLock};
    m = s_marks[frameId % MarkRing];
  }
  if (m.frame != frameId) {
    if (pic.loaded && s_ck[10].fetch_add(1, std::memory_order_relaxed) < 4)  // (a look drawn, so a change ran: not judged, said)
      std::fprintf(stderr, "aurora: THE LOAD's COVER CHECK: frame %llu presented with a look and its frame's mark gone (the ring's %llu): "
                   "not judged\n", static_cast<unsigned long long>(frameId), static_cast<unsigned long long>(m.frame));
    return;
  }
  if (m.change == 0)
    return;
  const bool between = gfx::g_drawingBetween;
  const float share = between && s_between != nullptr ? s_between->fraction : 0.f;
  const u64 n = s_ck[4].fetch_add(1, std::memory_order_relaxed) + 1;
  if (between)
    s_ck[5].fetch_add(1, std::memory_order_relaxed);
  constexpr float Eps = 1e-3f;
  if (!pic.loaded) {
    if (s_ck[6].fetch_add(1, std::memory_order_relaxed) < 16)
      std::fprintf(stderr, "aurora: THE LOAD's COVER CHECK FAILURE: change %u, frame %llu (copy %llu, %s, picture %llu of the changes'): drawn "
                   "with NO command of the change's: the world in it whole%s\n", m.change, static_cast<unsigned long long>(frameId),
                   static_cast<unsigned long long>(m.copy),
                   between ? "a picture between" : "a true picture", static_cast<unsigned long long>(n),
                   m.covered ? " (its frame had one: the look not drawn)" : " (its frame came with none)");
  } else if (pic.clock > m.allow + Eps) {
    if (s_ck[7].fetch_add(1, std::memory_order_relaxed) < 16)
      std::fprintf(stderr, "aurora: THE LOAD's COVER CHECK FAILURE: change %u, frame %llu (copy %llu, %s at %.2f): its clock at the anchor "
                   "%.4f PAST the change's %.4f: the world more built than it should be\n", m.change, static_cast<unsigned long long>(frameId),
                   static_cast<unsigned long long>(m.copy),
                   between ? "a picture between" : "a true picture", share, pic.clock, m.allow);
  }
  // (flick-1) WHERE: the look covers the change's place (the world's viewport at the host's post point), else what lies outside its
  // viewport is the world whole
  constexpr float Px = 0.5f;
  if (pic.loaded && m.placeOk &&
      (pic.vp[0] > m.place[0] + Px || pic.vp[1] > m.place[1] + Px || pic.vp[0] + pic.vp[2] < m.place[0] + m.place[2] - Px ||
       pic.vp[1] + pic.vp[3] < m.place[1] + m.place[3] - Px)) {
    if (between)
      s_ck[11].fetch_add(1, std::memory_order_relaxed);
    if (s_ck[9].fetch_add(1, std::memory_order_relaxed) < 16)
      std::fprintf(stderr, "aurora: THE LOAD's COVER CHECK FAILURE: change %u, frame %llu (copy %llu, %s at %.2f, picture %llu of the "
                   "changes'): its look drawn over %.0f,%.0f %.0fx%.0f, only a PART of the change's place %.0f,%.0f %.0fx%.0f: the world "
                   "whole around it%s\n", m.change, static_cast<unsigned long long>(frameId), static_cast<unsigned long long>(m.copy),
                   between ? "a picture between" : "a true picture", share, static_cast<unsigned long long>(n), pic.vp[0], pic.vp[1],
                   pic.vp[2], pic.vp[3], m.place[0], m.place[1], m.place[2], m.place[3],
                   m.byCover ? " (its frame came with no command of its own: THE COVER's)" : "");
  }
}

bool push_task(const Payload& p) noexcept {
  gfx::EncoderTaskId t = s_task.load(std::memory_order_acquire);
  if (t == gfx::InvalidEncoderTask) {
    t = gfx::register_encoder_task_type({.label = "Scene load", .again = true});
    vk::set_task_run(t, &run, nullptr);
    s_task.store(t, std::memory_order_release);
  }
  const fifo::HoldDrain hold;  // (from inside the stream: no drain of it)
  const bool ok = gfx::push_encoder_task(t, &p, sizeof p);
  if (!ok)
    s_count[7].fetch_add(1, std::memory_order_relaxed);
  return ok;
}

} // namespace

void command(const u8* bytes, u32 size, bool drawingOff) noexcept {
  Host h;
  std::memcpy(&h, bytes, std::min<std::size_t>(size, sizeof h));
  change_words(h, size);  // (render1-vk165: the change's life, before anything is left out)
  // the world's load (FlagOn) and the machine's own (v5 FlagMachine, render1-vk135): either, or both (a machine changing while the
  // world loads: its look after the world's, over the world's picture)
  const bool world = (h.flags & FlagOn) != 0, machine = size >= MachineBytes && (h.flags & FlagMachine) != 0 && h.machineMark != 0;
  if (size < 520 || (!world && !machine) || drawingOff)
    return;
  // the world's perspective and viewport as the stream has them here (the host sends this where the world is drawn; a flat
  // projection there: the last perspective seen; rows: m[4 * row + column])
  fzr::order::Now at;
  fzr::order::now(at, true);
  const float* pm = at.proj;
  // (flick-1) THE COVER's call: the state in force at the display copy is not the world's (the shadow pictures' place, their
  // projection): the change's own place is taken below, and nothing here is learnt from it
  const bool placed = s_coverCall && s_place.ok && !cover_old_place();
  if (!placed && pm[14] != 0.f && pm[0] != 0.f && pm[5] != 0.f) {
    s_lastP[0] = pm[0], s_lastP[1] = pm[2], s_lastP[2] = pm[5], s_lastP[3] = pm[6], s_lastP[4] = pm[10], s_lastP[5] = pm[11];
    s_haveP = true;
  }
  static bool told = false;
  if (!told) {
    told = true;
    const auto& r = at.render;
    std::fprintf(stderr,
                 "aurora: scene load: the host's first command (%u bytes): anchor %d, clock %.3f, sweep %.3f to %.0f, hud %.2f; the projection "
                 "there %s (p %.4f %.4f %.4f %.4f %.6f %.4f), drawn %.1f,%.1f %.1fx%.1f depth %.3f..%.3f\n",
                 size, h.anchor, h.clock, h.sweep, h.reach, size >= 576 ? h.hud : 1.f, pm[14] != 0.f ? "a perspective" : "flat: the last perspective's",
                 s_lastP[0], s_lastP[1], s_lastP[2], s_lastP[3], s_lastP[4], s_lastP[5], r.left, r.top, r.width, r.height, r.znear, r.zfar);
  }
  if (!s_haveP)
    return;
  const u32 slot = s_frameNext++ % FrameRing;
  Frame& f = s_frames[slot];
  f.host = h;
  std::memcpy(f.p, s_lastP, sizeof f.p);
  const auto& r = at.render;
  f.vp[0] = r.left, f.vp[1] = r.top, f.vp[2] = r.width, f.vp[3] = r.height;
  f.depth[0] = UseReversedZ ? 1.f - r.zfar : r.znear;  // (reversed: the near end the larger)
  f.depth[1] = r.zfar - r.znear;
  if (placed) {  // (THE COVER: the change's place, as the host's own command had it at its post point)
    std::memcpy(f.p, s_place.p, sizeof f.p);
    std::memcpy(f.vp, s_place.vp, sizeof f.vp);
    std::memcpy(f.depth, s_place.depth, sizeof f.depth);
  } else if (!s_coverCall && world) {  // (the host's own, at the post point: the world's place)
    std::memcpy(s_place.p, f.p, sizeof f.p);
    std::memcpy(s_place.vp, f.vp, sizeof f.vp);
    std::memcpy(s_place.depth, f.depth, sizeof f.depth);
    s_place.ok = true;
  }
  if (s_coverCall && s_ck[8].load(std::memory_order_relaxed) <= 8)
    std::fprintf(stderr, "aurora: scene load: THE COVER's place: in force at the copy %.0f,%.0f %.0fx%.0f (the projection there %s), "
                 "drawn at %.0f,%.0f %.0fx%.0f%s\n", r.left, r.top, r.width, r.height, pm[14] != 0.f ? "a perspective" : "flat", f.vp[0],
                 f.vp[1], f.vp[2], f.vp[3], placed ? " (the change's own, from the host's post point)" : " (the place in force: the old way)");
  // (the host's clock is the true frame's: the pictures between go on by its last step, a field's)
  f.rate = s_clockKnown && std::fabs(h.clock - s_clockBefore) < 0.05f ? h.clock - s_clockBefore : 0.f;
  s_clockBefore = h.clock;
  f.machineRate = machine && s_machineKnown && std::fabs(h.machineClock - s_machineClockBefore) < 0.05f ? h.machineClock - s_machineClockBefore : 0.f;
  s_machineClockBefore = h.machineClock, s_machineNow = machine;
  if (machine)
    s_count[10].fetch_add(1, std::memory_order_relaxed);
  if (!world) {  // (the machine's alone: nothing of the world's: no HUD kept, no measure, the world's clock not carried)
    f.measure = false, f.extent = 0.f;
    if (push_task(Payload{.slot = slot, .kind = MachineKeep}) && !fzr::models::put_late(h.machineMark))
      s_count[3].fetch_add(1, std::memory_order_relaxed);
    (void)push_task(Payload{.slot = slot, .kind = MachineLook});
    return;
  }
  {
    // the anchor's way since the frame before along its own x and z (v2's `world`; a jump: another scene, no way)
    M34 world, frame;
    std::memcpy(world.data(), h.world, sizeof world);
    std::memcpy(frame.data(), h.frame, sizeof frame);
    const float here[3] = {frame[3], frame[7], frame[11]};
    float now[3];
    apply(world, here, now);
    f.step[0] = f.step[1] = 0.f;
    if (s_anchorKnown && s_clockKnown && size >= 572) {
      const float dd[3] = {now[0] - s_anchorWorld[0], now[1] - s_anchorWorld[1], now[2] - s_anchorWorld[2]};
      if (dd[0] * dd[0] + dd[1] * dd[1] + dd[2] * dd[2] < 60.f * 60.f) {
        const M34 wf = mul(world, frame);  // body -> world: its columns the anchor's axes there
        f.step[0] = dd[0] * wf[0] + dd[1] * wf[4] + dd[2] * wf[8];
        f.step[1] = dd[0] * wf[2] + dd[1] * wf[6] + dd[2] * wf[10];
      }
    }
    for (int k = 0; k < 2; ++k) {
      s_travel[k] = std::fmod(s_travel[k] + f.step[k], 3.f * 4096.f);
      f.travel[k] = s_travel[k];
    }
    std::memcpy(s_anchorWorld, now, sizeof now);
    s_anchorKnown = true;
  }
  s_commandNow = true;
  if (size >= ChangeBytes && h.change != 0 && h.change == s_change) {
    s_cmdChange = h.change, s_cmdAllow = h.allow;
    std::memcpy(s_newest.data(), bytes, sizeof(Host));  // (the change's newest: THE COVER's)
    s_newestOk = true, s_movedSince = false;
  }
  s_count[0].fetch_add(1, std::memory_order_relaxed);
  s_hudNow = size >= 576 ? std::clamp(h.hud, 0.f, 1.f) : 1.f;
  // v4: the farthest drawn thing measured while the host still needs it: the new scene shown with its HUD held back, the host's
  // extent not yet sent (from the cut: in the void's last frames too, whose clock is below 0)
  const float hostExtent = size >= 580 && h.extent > 0.f ? h.extent : 0.f;
  f.measure = s_hudNow < 1.f && hostExtent == 0.f;
  f.extent = hostExtent;
  if (f.measure) {
    s_measureNow = true;
    s_count[5].fetch_add(1, std::memory_order_relaxed);
  }
  static const float testHud = env_float("AURORA_SLOAD_TEST_HUD", -1.f);  // (a test: the HUD's share whatever the host says)
  if (testHud >= 0.f)
    s_hudNow = std::min(testHud, 1.f);
  // THE ONE REAL THING (render1-vk121): the anchor's own draws come right after the look, real (fzr models' late marker): the look reads
  // the world's depth without them
  // (render1-vk135) the machine's own load too: the picture after the world's look kept, the machine's draws (the late marker), its look
  const bool pushed = push_task(Payload{.slot = slot});
  if (pushed && machine)
    (void)push_task(Payload{.slot = slot, .kind = MachineKeep});
  const u32 late = machine ? h.machineMark : h.anchor >= 0 ? static_cast<u32>(h.anchor) + 1u : 0u;
  if (pushed && late != 0 && !fzr::models::put_late(late))
    s_count[3].fetch_add(1, std::memory_order_relaxed);
  if (pushed && machine)
    (void)push_task(Payload{.slot = slot, .kind = MachineLook});
}

// THE COVER (the stream's display copy of the shown stream, drawing on): a change runs and this frame brought no command of its own (a
// frame drawn behind, its tail read into the shown stream at the cut: the new race's first picture): it is drawn under the change's
// newest command here, right before the copy (its look, the anchor's late marker after it), never whole
void display_copy() noexcept {
  if (s_change == 0 || !s_newestOk || s_cmdChange == s_change)
    return;
  Host h;
  std::memcpy(&h, s_newest.data(), sizeof h);
  const s32 was = h.anchor;
  if (s_movedSince && h.anchorTo >= 0)
    h.anchor = h.anchorTo;  // (a frame of the world the change goes to: its anchor is the real one)
  if (s_ck[8].fetch_add(1, std::memory_order_relaxed) < 8)
    std::fprintf(stderr, "aurora: scene load: change %u: a frame at its display copy with no command of its own (drawn behind, shown at "
                 "a cut%s): drawn under the change's newest (clock %.3f, anchor %d%s)\n", s_change, s_movedSince ? ", main memory moved" : "",
                 h.clock, h.anchor, h.anchor != was ? ", the coming world's" : "");
  u8 bytes[sizeof(Host)];
  std::memcpy(bytes, &h, sizeof h);
  s_coverCall = true;
  command(bytes, ChangeBytes, false);
  s_coverCall = false;
  s_coveredNow = true;
}

void world_moved() noexcept { s_movedSince = true; }

void posted() noexcept {
  s_posted = true;
  if (s_commandNow && s_hudNow < 1.f)
    s_kept = push_task(Payload{.kind = Keep});
}

void hud_end() noexcept {
  if (!s_kept)
    return;
  s_kept = false;
  (void)push_task(Payload{.kind = Lay, .share = s_hudNow});
}

void frame_end(u64 frameId) noexcept {
  {  // THE LOAD's COVER CHECK: this frame's mark (the change running at its end, whether a command of the change's came in it)
    Mark m;
    m.frame = frameId, m.copy = redraw::feed_copy(), m.change = s_change, m.allow = s_cmdAllow, m.covered = s_change != 0 && s_cmdChange == s_change;
    m.byCover = s_coveredNow;
    std::memcpy(m.place, s_place.vp, sizeof m.place);
    m.placeOk = s_place.ok;
    if (m.change != 0) {
      s_ck[2].fetch_add(1, std::memory_order_relaxed);
      if (!m.covered || s_coveredNow)
        s_ck[3].fetch_add(1, std::memory_order_relaxed);  // (none of its own: shown under THE COVER, or never shown)
    }
    std::lock_guard g{s_marksLock};
    s_marks[frameId % MarkRing] = m;
  }
  s_cmdChange = 0, s_coveredNow = false;
  s_machineKnown = s_machineNow, s_machineNow = false;  // (render1-vk135: the machine's clock carried to the next frame's rate)
  if (!s_commandNow && !s_loadBefore)
    return;  // (no load now or in the frame before: nothing to carry)
  const bool over = !s_commandNow && s_loadBefore;  // (the frame before was the load's last)
  s_loadBefore = s_commandNow;
  s_clockKnown = s_commandNow;
  if (s_kept)
    s_count[13].fetch_add(1, std::memory_order_relaxed);  // (a keep its frame never laid back: no HUD's end after the post)
  s_hudNow = 1.f, s_posted = s_kept = false;
  if (over)
    say("the load is over");
  if (s_measureBefore && !s_measureNow) {
    // (the measures' end: the host has its extent, the HUD is up or the load is over)
    float e = 0, c = 0;
    const bool have = extent(e, c);
    std::fprintf(stderr, "aurora: scene load: the farthest drawn thing asked in %llu frames so far, %llu measures read back, the newest %.1f units (clock %.3f)\n",
                 (unsigned long long)s_count[5].load(), (unsigned long long)s_count[6].load(), have ? e : 0.f, have ? c : 0.f);
  }
  s_measureBefore = s_measureNow, s_measureNow = false;
  s_commandNow = false;
}

void note_between(const redraw::Picture* picture, u32 machines) noexcept { s_between = picture, s_betweenMachines = machines; }

void attach() noexcept {
  static std::once_flag once;
  std::call_once(once, [] {
    (void)vk::add_frame_hook(vk::FramePoint::WorldDrawn, &prepare_hook, nullptr);
    (void)vk::add_frame_hook(vk::FramePoint::BeforeDisplayCopy, &cover_hook, nullptr);  // (THE LOAD's COVER CHECK)
  });
}

void say_end() noexcept { cover_line("the run's end"); }
u64 changes_begun() noexcept { return s_ck[0].load(std::memory_order_relaxed); }
namespace {
void cover_line(const char* why) noexcept {
  const auto c = [](int k) { return static_cast<unsigned long long>(s_ck[k].load()); };
  std::fprintf(stderr, "aurora: THE LOAD's COVER CHECK (%s): changes %llu (%llu ended), frames of a change %llu (%llu came with no command of "
               "its own, %llu drawn under the change's newest), pictures %llu (%llu between), FAILURES %llu (no command %llu, past the "
               "allowed %llu, a part of the place %llu (%llu between)); pictures with a look not judged %llu\n", why, c(0), c(1), c(2), c(3),
               c(8), c(4), c(5), c(6) + c(7) + c(9), c(6), c(7), c(9), c(11), c(10));
}
} // namespace

bool extent(float& e, float& clock) noexcept {
  if (s_extentNumber.load(std::memory_order_acquire) == 0)
    return false;
  const u64 now = s_extentNow.load(std::memory_order_relaxed);
  e = std::bit_cast<float>(static_cast<u32>(now >> 32)), clock = std::bit_cast<float>(static_cast<u32>(now));
  return true;
}
} // namespace aurora::gx::sload
