// The host's renderer state (fzr9-move1, CUTOUT PART 1's second table: "renderer state in a decode unit: MOVES out with the
// builders", main 09:3x CONFIRMED): the viewport policy the host asks, the render target sizes a copy maps to, the PPL switch
// and the look switches (look::current / look::rays) the pipelines' keys are made with, moved here unchanged from lib/gx/gx.cpp
// (declared where they were: gx.hpp / look_keys.hpp). lib/gfx, not lib/fzr: this is the renderer's host state that lib/gfx,
// the backends and the GX shims read, not a part's or the generator's code. It reads no GX state (g_copyTargetMap, rec8's
// record-carried copy map, is read where gx.cpp defines it).
#include "../gx/gx.hpp"
#include "../fzr/fzr.hpp"
#include "../fzr/rec.hpp"
#include "../fzr/stream.hpp"   // (render1-vk172: the layer check reads fzr::layer_now)
#include "../gx/look_keys.hpp"
#include "../gx/rt_parked.hpp"  // (ray tracing parked: was rt_capture.hpp)
#include "../gx/rt_parked.hpp"  // (ray tracing parked: was soft_cards.hpp)
#include "../dolphin/vi/vi_internal.hpp"
#include "../screen/screen.hpp"
#include "../window.hpp"
#include "recording.hpp"
#include "frame.hpp"
#include "../../../../include/gxruntime/aurora_present.h"   // (render1-vk172: AURORA_LAYER_SIDE)

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace aurora::gx {
std::atomic<int> sPendingViewportPolicy{-1};

void set_viewport_policy(AuroraViewportPolicy policy) noexcept {
  sPendingViewportPolicy.store(policy, std::memory_order_release);
}

namespace {
// THE LAYER'S PICTURE DIVISOR (GX_AURORA_LAYER's scale: a view drawn at half size, 2): the GX path's g_layerScale; STEP F
// (AURORA_GX_STATE_GONE, nogx3): the draw's own record's (fzr::draw_host, the TAG slot 10 the reader wrote), the one rule
// every host-group reader uses; no record / no row: 1
inline u32 layer_scale() noexcept {
  return std::max<u32>(1u, fzr::draw_host().layerScale);
}
// (render1-vk172) THE LAYER'S PICTURE (aurora_present.h AURORA_LAYER_SIDE): a layer at divisor s is mapped WHOLE into the
// logical in = AURORA_LAYER_SIDE(side, s) of each side, the rectangle the host keeps and clears (the shown race: in = side).
// A logical v is v * target * in / (side * side) render pixels, the division last: whole where the exact value is whole, so
// the layer's edge is never a float's hair past the host's copy of in logical pixels. The shown race (s 1) keeps its
// arithmetic as it was, in floats (v * (target / side)): its pictures unchanged; THE LAYER CHECK holds the two together
inline double layer_map(double v, u32 target, u32 side, u32 s) noexcept {
  if (s <= 1u)
    return static_cast<double>(static_cast<float>(v) * (static_cast<float>(target) / static_cast<float>(side)));
  const u32 in = AURORA_LAYER_SIDE(side, s);
  return v * static_cast<double>(target) * static_cast<double>(in == 0 ? side : in) / (static_cast<double>(side) * static_cast<double>(side));
}
}  // namespace
// (nogx2, STEP F) the logical -> render mapping of a viewport / scissor, moved here unchanged out of lib/gx/gx.cpp (a decode
// unit): a function of the host's state only (the policy, the render target and the copy target's map, the layer's scale)
gfx::Viewport map_logical_viewport(const gfx::Viewport& logicalViewport) noexcept {
  if (g_viewportPolicy == AURORA_VIEWPORT_NATIVE) {
    return logicalViewport;
  }

  const auto [logicalFbWidth, logicalFbHeight] = logical_fb_size();
  const auto [targetWidth, targetHeight] = copy_scale_render_size();
  if (logicalFbWidth == 0 || logicalFbHeight == 0 || targetWidth == 0 || targetHeight == 0) {
    return logicalViewport;
  }

  const float scaleX = static_cast<float>(layer_map(1.0, targetWidth, logicalFbWidth, layer_scale()));
  const float scaleY = static_cast<float>(layer_map(1.0, targetHeight, logicalFbHeight, layer_scale()));
  const float moveX = g_copyTargetMap.on ? static_cast<float>(g_copyTargetMap.originX) : 0.f;
  const float moveY = g_copyTargetMap.on ? static_cast<float>(g_copyTargetMap.originY) : 0.f;
  return {
      .left = logicalViewport.left * scaleX - moveX,
      .top = logicalViewport.top * scaleY - moveY,
      .width = logicalViewport.width * scaleX,
      .height = logicalViewport.height * scaleY,
      .znear = logicalViewport.znear,
      .zfar = logicalViewport.zfar,
  };
}

// (nogxJ, for a frame buffer of fewer lines than the hardware's 528, as always now: a rectangle that becomes a copy
// target of its own, and every scissor inside one, is cut at the hardware's last line, not at the frame buffer's: the game
// draws the top six portraits in lines 352-480. At 528 lines it is the frame buffer's own height: nothing changes)
namespace {
bool g_hardwareRows = false;
int32_t hardware_rows(uint32_t targetHeight, uint32_t logicalHeight) noexcept {
  return logicalHeight > 0 && logicalHeight < 528 ? static_cast<int32_t>(std::lround(static_cast<double>(targetHeight) * 528.0 / logicalHeight))
                                                   : static_cast<int32_t>(targetHeight);
}
}  // namespace
gfx::ClipRect map_logical_scissor_hardware(const gfx::ClipRect& logicalScissor) noexcept {
  g_hardwareRows = true;
  const auto out = map_logical_scissor(logicalScissor);
  g_hardwareRows = false;
  return out;
}
namespace {
gfx::ClipRect map_scissor_at(const gfx::ClipRect& logicalScissor, u32 s) noexcept {
  if (g_viewportPolicy == AURORA_VIEWPORT_NATIVE) {
    return logicalScissor;
  }

  const auto [logicalFbWidth, logicalFbHeight] = logical_fb_size();
  const auto [targetWidth, targetHeight] = copy_scale_render_size();
  if (logicalFbWidth == 0 || logicalFbHeight == 0 || targetWidth == 0 || targetHeight == 0) {
    return logicalScissor;
  }

  const double left = layer_map(logicalScissor.x, targetWidth, logicalFbWidth, s);
  const double top = layer_map(logicalScissor.y, targetHeight, logicalFbHeight, s);
  const double right = layer_map(logicalScissor.x + logicalScissor.width, targetWidth, logicalFbWidth, s);
  const double bottom = layer_map(logicalScissor.y + logicalScissor.height, targetHeight, logicalFbHeight, s);

  const auto mappedLeft = std::clamp(static_cast<int32_t>(std::floor(left)), 0, static_cast<int32_t>(targetWidth));
  const int32_t rows = g_copyTargetMap.on || g_hardwareRows ? hardware_rows(targetHeight, logicalFbHeight) : static_cast<int32_t>(targetHeight);
  const auto mappedTop = std::clamp(static_cast<int32_t>(std::floor(top)), 0, rows);
  const auto mappedRight =
      std::clamp(static_cast<int32_t>(std::ceil(right)), mappedLeft, static_cast<int32_t>(targetWidth));
  const auto mappedBottom = std::clamp(static_cast<int32_t>(std::ceil(bottom)), mappedTop, rows);

  if (g_copyTargetMap.on) {
    // (in the copy target: the EFB's pixels moved by the target's origin, cut to the target)
    const auto [w, h] = gfx::get_render_target_size();
    const auto l = std::clamp(mappedLeft - g_copyTargetMap.originX, 0, static_cast<int32_t>(w));
    const auto t = std::clamp(mappedTop - g_copyTargetMap.originY, 0, static_cast<int32_t>(h));
    const auto r = std::clamp(mappedRight - g_copyTargetMap.originX, l, static_cast<int32_t>(w));
    const auto b = std::clamp(mappedBottom - g_copyTargetMap.originY, t, static_cast<int32_t>(h));
    return {.x = l, .y = t, .width = r - l, .height = b - t};
  }
  return {
      .x = mappedLeft,
      .y = mappedTop,
      .width = mappedRight - mappedLeft,
      .height = mappedBottom - mappedTop,
  };
}
}  // namespace
gfx::ClipRect map_logical_scissor(const gfx::ClipRect& logicalScissor) noexcept {
  return map_scissor_at(logicalScissor, layer_scale());
}

// THE LAYER CHECK (render1-vk172, picture-leaks.md; in every build): a layer drawn into the shown race's picture (a view, the
// fade's outgoing race) is taken out of it WHOLE before anything else: the next copy on layer 0 is the host's keep and its
// clear covers everything the layer could draw (the whole logical picture mapped at the layer's divisor), and no second
// layer nor a copy to the display comes while one is still in the picture. The stream's thread (stream.cpp's switch, the
// copies); a few compares per layer drawn
namespace layer_check {
namespace {
struct {
  u32 layer = 0, s = 0;  // the layer in the picture now (s 0: none)
  uint64_t drawn = 0, whole = 0, failures = 0;
} g_lc;
void failure(const char* what, const gfx::ClipRect& reach, const gfx::ClipRect* rect) noexcept {
  if (++g_lc.failures <= 5) {
    std::fprintf(stderr, "[layer] THE LAYER CHECK FAILURE: layer %u drawn at 1/%u reaches %dx%d render pixels; %s", g_lc.layer, g_lc.s,
                 reach.width, reach.height, what);
    if (rect != nullptr)
      std::fprintf(stderr, " (it cleared %d,%d %dx%d)", rect->x, rect->y, rect->width, rect->height);
    std::fprintf(stderr, "\n");
  }
}
gfx::ClipRect reach() noexcept {
  const auto [w, h] = logical_fb_size();
  return map_scissor_at({.x = 0, .y = 0, .width = static_cast<int32_t>(w), .height = static_cast<int32_t>(h)}, g_lc.s);
}
}  // namespace
void drawn(u32 layer, u32 flags) noexcept {
  if (flags == GX_AURORA_LAYER_FORK)
    return;  // (the host's state take, gfx_dev.c gfx_layer_fork: a switch and back with nothing drawn)
  if (g_lc.s != 0 && layer != 0)
    failure("another layer drawn over it before it was kept", reach(), nullptr);
  if (layer != 0) {
    g_lc.layer = layer, g_lc.s = std::max<u32>(1u, flags >> 16 & 0xFu), g_lc.drawn++;
  }
}
void copied(const gfx::ClipRect& rect, bool cleared) noexcept {
  if (g_lc.s == 0 || fzr::stream::layer_now() != 0)
    return;
  const gfx::ClipRect r = reach();
  if (!cleared || rect.x > 0 || rect.y > 0 || rect.x + rect.width < r.width || rect.y + rect.height < r.height)
    failure(cleared ? "its keep's clear leaves part of it in the picture" : "the copy after it clears nothing", r, &rect);
  else
    g_lc.whole++;
  g_lc.s = 0;
}
void shown() noexcept {
  if (g_lc.s != 0)
    failure("a copy to the display while it is still in the picture", reach(), nullptr);
  g_lc.s = 0;
}
void line() noexcept {
  std::fprintf(stderr, "[layer] THE LAYER CHECK: %llu layers drawn into the picture, %llu taken out whole, FAILURES %llu\n",
               static_cast<unsigned long long>(g_lc.drawn), static_cast<unsigned long long>(g_lc.whole),
               static_cast<unsigned long long>(g_lc.failures));
}
}  // namespace layer_check

// (nogx2, STEP F) the policy in force and update(), moved here out of lib/gx/gx.cpp (a decode unit): it was GXState's
// viewportPolicy, but it is the host's setting, one for every layer (a layer's saved GX state no longer carries a copy of it)
AuroraViewportPolicy g_viewportPolicy = AURORA_VIEWPORT_FIT;
void update() noexcept {
  if (const int pending = sPendingViewportPolicy.exchange(-1, std::memory_order_acq_rel); pending != -1) {
    const auto policy = static_cast<AuroraViewportPolicy>(pending);
    g_viewportPolicy = policy;
    window::set_frame_buffer_aspect_fit(policy == AURORA_VIEWPORT_FIT);
  }
}

Vec2<uint32_t> copy_scale_render_size() noexcept {
  return g_copyTargetMap.on ? g_copyTargetMap.render : gfx::get_render_target_size();
}

Vec2<uint32_t> logical_fb_size() noexcept {
  if (g_copyTargetMap.on)
    return g_copyTargetMap.logical;
  return gfx::is_offscreen() ? gfx::get_render_target_size() : vi::configured_fb_size();
}

// AURORA_RT_CARDS=1 (off by default; with AURORA_LOOK_RAW=1, the float picture with no stage clamps): the game's effect cards (lava haze, fire,
// clouds, sparks, smoke) look soft only because they fade to clear by their alpha. GX hands the blender a colour and an alpha in 0..1 (the TEV's
// output is clamped to 8 bits, whatever its stages did); the raw picture kept both unclamped, so a card whose stages scale its alpha or colour
// up (x2, x4, a bias) blended with an alpha above 1 and a colour above white across its whole body: its fade was squeezed into the outermost
// texels, and the glow then turned that body white, a hard square. With this every draw's alpha leaves the shader in 0..1, as the blender has
// it, and a blended draw's colour too: a card's body is at most white, and its light adds above white only as the game's own blending stacks it
// (cards over cards, over a bright surface), scaled by its alpha. Opaque draws keep their range (a lava floor, a lamp still glows). From the
// draw's own blend state alone: any course, any card.
// (asked: the switch with the raw picture asked; on: while the rays are shown, rt_rays.hpp)
static bool cards_asked() noexcept {
  static const bool on = [] {
    const char* v = std::getenv("AURORA_RT_CARDS");
    return v != nullptr && v[0] != '0' && v[0] != '\0' && screen::raw_picture_asked();
  }();
  return on;
}
bool cards_on() noexcept { return cards_asked() && rt::rays_shown(); }

// (-1 until first asked: the host sets AURORA_PPL after it loads the library and before it starts it, gfx_aurora.c)
std::atomic<int> s_ppl{-1};  // (set_ppl in gx.cpp writes it)
bool ppl_on() noexcept {
  int on = s_ppl.load(std::memory_order_relaxed);
  if (on < 0) UNLIKELY {
    const char* v = std::getenv("AURORA_PPL");
    int unset = -1;
    s_ppl.compare_exchange_strong(unset, v != nullptr && v[0] == '1' ? 1 : 0, std::memory_order_relaxed);
    on = s_ppl.load(std::memory_order_relaxed);
  }
  return on != 0;
}
// RENDERER HOST STATE out of the decode units (rec9b's ruling, main 10:2x: renderer state, not record content; readers unchanged):
// g_dirtyEpoch (engine10b decides its reader), g_layerKeepCopies (handed over between host packets), g_copyTargetMap (only
// part_copies writes it). viewportPolicy came here with move1 (set_viewport_policy).
u64 g_dirtyEpoch = 0;
bool g_layerKeepCopies = false;
CopyTargetMap g_copyTargetMap;
// set_ppl (STEP F, the deletion; main 10:1x: "set_ppl (mark_dirty) also goes with your decode deletion"): moved here out of gx.cpp
// without its mark_dirty: the GX state it marked (the draw cache's key) is gone with the decode units
void set_ppl(bool on) noexcept { s_ppl.store(on ? 1 : 0, std::memory_order_relaxed); }

look::Look look::current() noexcept {
  const char* v = std::getenv("AURORA_RT_CARDS");
  return Look{.neutral = rt::g_neutral, .gameLightOff = rt::g_gameLightOff, .soft = soft::on(), .cards = cards_on(),
              .cardLevel = v != nullptr ? std::atoi(v) : 0, .ppl = ppl_on()};
}
look::Look look::rays() noexcept {
  const char* v = std::getenv("AURORA_RT_CARDS");
  const char* rt = std::getenv("AURORA_RT");
  const char* lookSet = std::getenv("AURORA_RT_LOOK");
  const char* light = std::getenv("AURORA_RT_GAME_LIGHT");
  // as rt_capture.cpp start() reads them: AURORA_RT=1/2 the reflection stages neutral unless AURORA_RT_LOOK=2
  const bool neutral = rt != nullptr && (rt[0] == '1' || rt[0] == '2') && !(lookSet != nullptr && lookSet[0] == '2');
  return Look{.neutral = neutral, .gameLightOff = light != nullptr && light[0] == '0', .soft = soft::asked(), .cards = cards_asked(),
              .cardLevel = v != nullptr ? std::atoi(v) : 0, .ppl = ppl_on()};
}
} // namespace aurora::gx
