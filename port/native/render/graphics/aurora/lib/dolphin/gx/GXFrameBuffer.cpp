#include "gx.hpp"
#include <cstdlib>
#include <cstring>
#include "copy_rec.hpp"
#include "../../gx/gbuffer.hpp"
#include "../../gx/rt_parked.hpp"  // (ray tracing parked: was rt_capture.hpp)

#include "../../gfx/texture.hpp"
#include "../../gfx/recording.hpp"
#include "../../window.hpp"
#include "../../screen/screen.hpp"
#include "../../screen/hdr.hpp"
#include "../../gx/texture.hpp"
#include "../vi/vi_internal.hpp"

#include "../../gfx/tex_copy_conv.hpp"
#include "../../fzr/rec.hpp"
#include "../../fzr/fzr.hpp"  // (render1-vk77: partstats_on)

#include <absl/container/flat_hash_map.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>

// ---- (worker copy1, fzr2/CUTOUT.md M4) THE COPY COMMAND FROM THE RECORD (the only way: nogxC2 B6). Each copy (to a texture, to the display) and its clear is made from the COPY / CLEAR record the pipe's reader made
// from the copy command's own registers (rec::copy_now, fzr/rec.hpp), by one rule for every copy: no per-copy or per-screen table.
// The record is in the stream only with the ids in it (AURORA_FZR_REC_WIDE / _CHECK / _VERIFY / _DRAW); a copy with no record
// (none of those on, or a copy inside a list called by number) is made from the GX path's state as before, counted.
// AURORA_GX_STATE_GONE (a compile definition: nogx0's probe, and the GX path deleted at F): the GX path's state has no name
// here, so ONLY the record exists; every read of the GX path's state in this file sits in the blocks under !AURORA_GX_STATE_GONE.
namespace aurora::gx::copyrec {
namespace {
struct Tally {
  uint64_t copies = 0, toDisplay = 0, fromRecord = 0, noRecord[4] = {};
} g_t;
uint64_t g_taken = 0;  // the newest record a copy was made from (its serial: a record is taken by one copy only)
// the copy targets the records made, by the host's name of each (the copy command's `dest`, its physical address in the record)
absl::flat_hash_map<const void*, uint32_t> g_named;
}  // namespace
void no_record(unsigned site) noexcept {
  g_t.noRecord[site < 4 ? site : 3]++;
  aurora::fzr::rec::fallback("GXFrameBuffer.cpp copy", aurora::fzr::rec::kNoRecord);  // (nogx4: the fallbacks' one count)
}
void line() noexcept {
  std::fprintf(stderr,
               "[fzr-copy] copies from the record (copy1): %llu copies (%llu to the display), %llu made from the record; no record: "
               "copies %llu, the copies' targets %llu, the frame %llu, copy target asks %llu\n",
               (unsigned long long)g_t.copies, (unsigned long long)g_t.toDisplay, (unsigned long long)g_t.fromRecord,
               (unsigned long long)g_t.noRecord[0], (unsigned long long)g_t.noRecord[1], (unsigned long long)g_t.noRecord[2],
               (unsigned long long)g_t.noRecord[3]);
  g_t = {};
}
// THE CLEAR RECORD (the newest copy's: its rectangle, updates, colour and depth); false: none yet
bool clear_of_record(Clear& o) noexcept {
  const fzr::rec::CopyRecord* c = fzr::rec::copy_newest();
  if (c == nullptr)
    return false;
  o.src = {c->src[0], c->src[1], c->src[2], c->src[3]};
  o.colorUpdate = c->colorUpdate, o.alphaUpdate = c->alphaUpdate, o.depthUpdate = c->depthUpdate;
  o.pixelFmt = static_cast<GXPixelFmt>(c->pixelFmt);
  o.clearColor = {c->clearRGBA[0], c->clearRGBA[1], c->clearRGBA[2], c->clearRGBA[3]};
  o.clearZ = c->clearZ;
  return true;
}
float clear_depth(u32 z) noexcept {  // (gx.hpp clear_depth_value's arithmetic, of a record's word)
  const float normalizedDepth = static_cast<float>(z) / 16777215.f;
  return UseReversedZ ? (1.f - normalizedDepth) : normalizedDepth;
}
// IS THIS (the host's name of a texture) A COPY TARGET, from the records: a copy command whose record wrote there
bool target_named(const void* data) noexcept {
  const auto it = g_named.find(data);
  return it != g_named.end() && fzr::rec::copy_at(it->second) != nullptr;
}
}  // namespace aurora::gx::copyrec

namespace {
// What a copy command reads, ONE form for both sources (the record's members, or the GX path's state)
struct CopyCmd {
  aurora::gfx::ClipRect src{};     // the source rectangle in the game's own (logical) EFB
  u32 dstWidth = 0, dstHeight = 0; // a texture copy: the destination's size (logical)
  GXTexFmt format = GX_TF_RGBA8;   // a texture copy: its format
  GXPixelFmt pixelFmt = GX_PF_RGB8_Z24;
  bool colorUpdate = false, alphaUpdate = false, depthUpdate = false;
  aurora::Vec4<float> clearColor{};
  u32 clearZ = 0;                  // 24 bits
  u32 yScale = 0;                  // BP 0x4E
  u32 filter0 = 0, filter1 = 0;    // BP 0x53, 0x54
  bool fromRecord = false;
};
void from_record(const aurora::fzr::rec::CopyRecord& c, CopyCmd& o) noexcept {
  o.src = {c.src[0], c.src[1], c.src[2], c.src[3]};
  o.dstWidth = c.width, o.dstHeight = c.height;
  o.format = static_cast<GXTexFmt>(c.format);
  o.pixelFmt = static_cast<GXPixelFmt>(c.pixelFmt);
  o.colorUpdate = c.colorUpdate, o.alphaUpdate = c.alphaUpdate, o.depthUpdate = c.depthUpdate;
  o.clearColor = {c.clearRGBA[0], c.clearRGBA[1], c.clearRGBA[2], c.clearRGBA[3]};
  o.clearZ = c.clearZ;
  o.yScale = c.raw.yScale;
  o.filter0 = c.raw.filter[4], o.filter1 = c.raw.filter[5];
  o.fromRecord = true;
}
// the viewport policy is the host's setting (lib/gfx/host_view.cpp, nogx2), the same with or without the GX path
bool viewport_native() noexcept { return aurora::gx::g_viewportPolicy == AURORA_VIEWPORT_NATIVE; }
// THE COPY COMMAND's input: from the record when the switch is on and the reader put one in front of this copy
CopyCmd copy_cmd(bool toDisplay, u32 control) noexcept {
  CopyCmd o;
  const aurora::fzr::rec::CopyRecord* c = aurora::fzr::rec::copy_now();
  if (c != nullptr && (c->raw.serial == aurora::gx::copyrec::g_taken || c->toDisplay != toDisplay))
    c = nullptr;
  if (c != nullptr)
    aurora::gx::copyrec::g_taken = c->raw.serial;
  if (c == nullptr) {
    aurora::gx::copyrec::no_record(0);
    return o;  // (no record, no GX path: nothing to copy from; fromRecord false)
  }
  from_record(*c, o);
  return o;
}

aurora::Vec2<uint32_t> scale_copy_dst(u32 logicalWidth, u32 logicalHeight) {
  if (viewport_native()) {
    return {logicalWidth, logicalHeight};
  }

  const auto [logicalFbWidth, logicalFbHeight] = aurora::gx::logical_fb_size();
  const auto [targetWidth, targetHeight] = aurora::gx::copy_scale_render_size();  // (the EFB's in an fzr copy target)
  if (logicalFbWidth == 0 || logicalFbHeight == 0 || targetWidth == 0 || targetHeight == 0) {
    return {logicalWidth, logicalHeight};
  }

  const float scaleX = static_cast<float>(targetWidth) / static_cast<float>(logicalFbWidth);
  const float scaleY = static_cast<float>(targetHeight) / static_cast<float>(logicalFbHeight);
  const auto scaledWidth = std::max<u32>(static_cast<u32>(std::lround(static_cast<float>(logicalWidth) * scaleX)), 1);
  const auto scaledHeight = std::max<u32>(static_cast<u32>(std::lround(static_cast<float>(logicalHeight) * scaleY)), 1);
  return {scaledWidth, scaledHeight};
}
} // namespace

namespace aurora::gx {
void copy_tex(const void* dest, GXBool clear) noexcept {
  // (the record's control: the copy's own word; the GX path's caller passes `clear` from the same word)
  const fzr::rec::CopyRecord* now = fzr::rec::copy_now();
  const CopyCmd cmd = copy_cmd(false, now != nullptr ? now->raw.control : 0);
  if (!cmd.fromRecord)
    return;
  copyrec::g_t.copies++;
  if (cmd.fromRecord) {
    copyrec::g_t.fromRecord++;
    if (now != nullptr && dest != nullptr)
      copyrec::g_named[dest] = now->destPhys;  // (IS THIS A COPY TARGET, by the host's name: copyrec::target_named)
  }
  const auto rect = map_logical_scissor(cmd.src);
  layer_check::copied(rect, clear && cmd.colorUpdate && cmd.depthUpdate);  // (render1-vk172: THE LAYER CHECK)
  if (fzr::copies_take({.dest = dest, .src = cmd.src, .dstWidth = cmd.dstWidth, .dstHeight = cmd.dstHeight, .format = static_cast<uint32_t>(cmd.format),
                        .clearColor = clear && cmd.colorUpdate, .clearAlpha = clear && cmd.alphaUpdate && efb_has_alpha(cmd.pixelFmt),
                        .clearDepth = clear && cmd.depthUpdate, .clearValue = cmd.clearColor,
                        .clearDepthValue = copyrec::clear_depth(cmd.clearZ)})) {
    return;  // (a picture target's cell: no conversion, no pass break)
  }
  const auto [dstWidth, dstHeight] = scale_copy_dst(cmd.dstWidth, cmd.dstHeight);
  const auto texCopyFmt = cmd.format;
  const auto copy = texture::resolve_copy_texture({
      .dest = dest,
      .width = dstWidth,
      .height = dstHeight,
      .format = texCopyFmt,
  });

  const auto clearColor = clear && cmd.colorUpdate;
  const auto clearAlpha = clear && cmd.alphaUpdate && efb_has_alpha(cmd.pixelFmt);
  const auto clearDepth = clear && cmd.depthUpdate;
  gfx::resolve_pass_into(copy.handle, rect, clearColor, clearAlpha, clearDepth, cmd.clearColor,
                         copyrec::clear_depth(cmd.clearZ), texCopyFmt, cmd.pixelFmt);
}
// The display copy's texture: released with the copy textures (size change, shutdown), never by a static destructor
static gfx::TextureHandle g_xfbCopy;
void release_xfb_copy() noexcept { g_xfbCopy.reset(); }

void copy_xfb(u32 copyValue) noexcept {
  rt::frame_end();
  layer_check::shown();  // (render1-vk172: THE LAYER CHECK)
  // Bits of BP 0x52 (Dolphin's UPE_Copy): 0 clamp top, 1 clamp bottom, 7-8 gamma, 10 y-scale invert, 11 clear
  // The vertical (deflicker) filter as the hardware applies it: AURORA_XFB_FILTER=1. By default the coefficients are
  // summed into the middle row, as Dolphin's default "Disable Copy Filter" (brightness kept, no blur).
  static const bool hwFilter = [] {
    const char* v = std::getenv("AURORA_XFB_FILTER");
    return v != nullptr && v[0] == '1';
  }();
  const CopyCmd cmd = copy_cmd(true, copyValue);
  {  // (nogx4) THE FALLBACKS' ONE COUNT's table every 300 copies to the display (the exit's line may not come)
    static uint64_t shown = 0;
    if (aurora::fzr::partstats_on() && ++shown % 300 == 0) {  // (render1-vk77, E9: the stats switch)
      char w[64];
      std::snprintf(w, sizeof w, "copies to the display %llu-%llu", static_cast<unsigned long long>(shown - 299), static_cast<unsigned long long>(shown));
      aurora::fzr::rec::fallback_line(w);
    }
  }
  copyrec::g_t.copies++, copyrec::g_t.toDisplay++;
  if (cmd.fromRecord)
    copyrec::g_t.fromRecord++;
  if (copyrec::g_t.toDisplay >= 300)
    copyrec::line(), layer_check::line();  // (the check lines: every 300 copies to the display)
  if (!cmd.fromRecord)
    return;
  const bool clear = (copyValue >> 11 & 1) != 0;
  const auto rect = map_logical_scissor(cmd.src);
  const u32 yScaleReg = cmd.yScale & 0x1FF;
  float yScale = 1.f;
  if (yScaleReg != 0) {
    yScale = (copyValue >> 10 & 1) != 0 ? 256.f / static_cast<float>(yScaleReg) : static_cast<float>(yScaleReg) / 256.f;
  }
  // As the hardware: 1 + (height - 1) * scale lines
  const u32 lines = std::max<u32>(
      static_cast<u32>(1.f + static_cast<float>(rect.height - 1) * yScale), 1);
  const u32 width = static_cast<u32>(std::max(rect.width, 1));
  static constexpr float GammaRcp[4] = {1.f, 1.f / 1.7f, 1.f / 2.2f, 1.f / 2.2f};
  const u32 c0 = cmd.filter0, c1 = cmd.filter1;
  // Seven 6-bit coefficients (0x53: 0-3, 0x54: 4-6), summed into rows above, at and below (Dolphin's RAM sums)
  const auto k = [&](u32 i) { return static_cast<float>((i < 4 ? c0 >> (6 * i) : c1 >> (6 * (i - 4))) & 0x3F); };
  const bool clampTop = (copyValue & 1) != 0, clampBottom = (copyValue >> 1 & 1) != 0;
  const auto [efbW, efbH] = gfx::get_render_target_size();
  const float above = k(0) + k(1), middle = k(2) + k(3) + k(4), below = k(5) + k(6);
  const std::array<float, 8> params{
      hwFilter ? above : 0.f,
      hwFilter ? middle : above + middle + below,
      hwFilter ? below : 0.f,
      GammaRcp[copyValue >> 7 & 3],
      static_cast<float>(clampTop ? rect.y : 0),
      static_cast<float>((clampBottom ? rect.y + rect.height : static_cast<int32_t>(efbH)) - 1),
      0.f,
      0.f,
  };
  const auto clearColor = clear && cmd.colorUpdate;
  const auto clearAlpha = clear && cmd.alphaUpdate && efb_has_alpha(cmd.pixelFmt);
  const auto clearDepth = clear && cmd.depthUpdate;
  auto& s_xfb = g_xfbCopy;
  // (float or not as the picture is now: the host's HDR turns on and off while running)
  const bool floatCopy = screen::hdr::float_copy();
  if (!s_xfb || s_xfb->size.width != width || s_xfb->size.height != lines ||
      (s_xfb->format == gpu::TextureFormat::RGBA16Float) != floatCopy) {
    // (CopySrc: the picture's readback, efb_readback, copies out of the present source, this copy: picture sums, screenshots)
    s_xfb = gfx::new_render_texture(width, lines, GX_TF_RGBA8, "XFB copy",
                                    floatCopy ? gpu::TextureFormat::RGBA16Float : gpu::TextureFormat::Undefined,
                                    gpu::TextureUsage::CopySrc);
  }
  gfx::resolve_pass_into(s_xfb, rect, clearColor, clearAlpha, clearDepth, cmd.clearColor, copyrec::clear_depth(cmd.clearZ),
                         gfx::tex_copy_conv::XfbCopyFormat, cmd.pixelFmt, &params);
}
} // namespace aurora::gx

extern "C" {
GXRenderModeObj GXNtsc480IntDf = {
    VI_TVMODE_NTSC_INT,
    640,
    480,
    480,
    40,
    0,
    640,
    480,
    VI_XFBMODE_DF,
    0,
    0,
    {6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6},
    {8, 8, 10, 12, 10, 8, 8},
};
}
