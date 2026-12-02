#pragma once
// THE EFB's COPIES ON VULKAN (render1-vk4, group I; gfx/tex_copy_conv.cpp is the Dawn one and says what each copy is): a GX copy
// into a texture (GXCopyTex: every GX texture and copy format, colour and depth) and the display (XFB) copy, as full-screen draws
// into the copy's target. The same shaders in GLSL, the same numbers (tex_copy_conv::Uniforms / XfbUniform, the bytes the
// recorder pushed: push constants here).
// The draws are draw_moved() (below); pass_end moves the images around them, the copies of a pass in one batch.
#include "post_vk.hpp"
#include "../vk/frame.hpp"

#include <cstddef>

#include <dolphin/gx/GXEnum.h>

namespace aurora::gfx::detail {
struct RenderPass;
}

namespace aurora::gx::copy_vk {
// (not a GX format: the display copy's, tex_copy_conv::XfbCopyFormat)
constexpr GXTexFmt XfbCopyFormat = static_cast<GXTexFmt>(0x7D);

struct Request {
  GXTexFmt fmt = GX_TF_RGBA8;
  GXPixelFmt srcFmt = GX_PF_RGB8_Z24;
  vkpost::Use src;  // the EFB's colour (single-sampled; blit_ms: multisampled) or, for a depth format, its depth
  vkpost::Use dst;  // the copy's target, written whole
  VkImageLayout dstAfter = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  const void* uniforms = nullptr;  // tex_copy_conv::Uniforms (32 bytes) or, for the XFB copy, XfbUniform (48)
  bool linear = false;             // the source sampled smoothly (the target's size not the rectangle's)
};

bool needs_conversion(GXTexFmt fmt) noexcept;
// (render1-vk99, what-made-it-run.md 10.M) WHETHER A COPY IN `fmt` CAN KEEP A FLOAT PICTURE's RANGE: it carries the picture's colour
// as numbers (a blit, a channel taken, the intensity's weighted sum: every colour format at 8 bits a channel, as these copies make
// them; RGB565 and RGB5A3 are not stepped here). Not: a depth copy (its numbers are the depth's bytes), a conversion that steps its
// values to sixteenths of white (the 4-bit formats' quantize4: nothing above white, and white itself at 16 / 15 unless the target
// caps it). texture::copy_format makes the target float by it
bool keeps_range(GXTexFmt fmt) noexcept;
// THE DRAW, with NO barrier of its own (render1-vk24): the caller (pass_end's batch) has the source in r.src.layout (a layout
// shaders read: READ_ONLY_OPTIMAL or GENERAL) and the target in COLOR_ATTACHMENT_OPTIMAL, and moves them after (the target stays
// in COLOR_ATTACHMENT_OPTIMAL). Op: Convert (a format that needs its conversion, needs_conversion; the XFB copy included, its
// float form when the target is RGBA16F; a depth format reads the EFB's depth, MSAA: each texel's sample 0), Blit (the picture as
// it is: a scale, an opaque alpha, another format), BlitMS (a rectangle 1:1 from the MULTISAMPLED colour, each texel the mean)
enum class Op : uint8_t { Convert, Blit, BlitMS };
bool draw_moved(const vkpost::Device& d, VkCommandBuffer cb, const Request& r, Op op) noexcept;
// (render1-vk101) THE COPIES' PIPELINES MADE UP FRONT: told to the backend's makers (vk/pipelines.hpp ahead_by) at the device's
// start, with every form, so they are made under the cover and counted in "told ahead = made": each conversion the code has a body
// for (colour; depth from a single-sampled and a multisampled depth), the two blits and the display copy's two forms, each into
// the target texture::copy_format gives it for the window's 8-bit picture and for the float one. A copy in play then only finds
// its pipeline; one not told is made at the copy and counted (pipelines_made_now: vk.cpp counts it in play as any other)
void tell_ahead(const vkpost::Device& d) noexcept;
uint64_t pipelines_made_now() noexcept;  // (the render worker's: pipelines made or waited for at a copy so far)

// THE PASS END ON VULKAN (encoding.cpp's decision after a pass's rendering, render1-vk6): what the pass's picture is copied into.
// vk5's walk calls it once at each pass end, the rendering ended, with the pass's own images as they are now:
struct PassImages {
  vkpost::Use color;    // colour target 0 as copies read it, single-sampled (an MSAA pass: its resolve; null: the pass did not
                        // resolve, see rect_copy)
  vkpost::Use colorMS;  // an MSAA pass's multisampled colour target 0 (null: single-sampled)
  vkpost::Use depth;    // the depth, a DEPTH-ONLY view (null: none); MSAA: multisampled
};
// Whether this pass's copy is the MSAA RECTANGLE copy (nogxN; AURORA_COPY_RECT=1, off by default): the pass must then NOT resolve
// colour target 0 (asked before the rendering begins); its copy reads the rectangle's own samples (blit_ms)
bool rect_copy(const gfx::detail::RenderPass& pass, uint32_t samples) noexcept;
// (render1-vk79, D2) whether the pass's end reads its single-sampled colour (PassImages::color): a colour copy (the display copy
// included) or its picture's cells; a depth copy alone reads the depth
bool reads_colour(const gfx::detail::RenderPass& pass) noexcept;
// The pass's copies recorded into `cb` (no rendering open): the GX copy into its texture (a conversion, a scaled or reformatted
// blit, the rectangle's MSAA blit, a plain image copy), its picture's cells (frame_packet.hpp CellCopy), and the display (XFB) copy,
// kept as the frame's picture (display_copy). `uniforms`: the frame's uniform bytes (frame.uniforms), the copy's numbers at the
// pass's resolveUniformRange. Each target is told written (tex::written); `io`'s images are left in their own layouts.
// false: the pass has a copy that was left out (its target not on the backend yet, a format without a pipeline)
bool pass_end(const vkpost::Device& d, VkCommandBuffer cb, const gfx::detail::RenderPass& pass, const uint8_t* uniforms,
              size_t uniformsSize, const PassImages& io, uint64_t frameId) noexcept;
// The last display copy's picture (frame.hpp FramePicture: its image belongs to the texture mirror, never destroyed by the reader;
// its layout the mirror's); false: none yet, or its texture let go. The render worker
bool display_copy(vk::FramePicture& out) noexcept;
// (amd-0731, the render worker's) the display copies since the start, and of them the identities (no copy made: the EFB shown)
void display_copies(uint64_t& made, uint64_t& identities) noexcept;
struct PassCounts {
  uint64_t passes = 0, converted = 0, blits = 0, rectBlits = 0, plain = 0, cells = 0, display = 0, leftOut = 0, noTarget = 0;
  uint64_t cellsScaled = 0;  // (render1-vk24: of the cells, the scaled ones: blits; the others plain copies)
  uint64_t direct = 0;       // (render1-vk79: display copies that are identities: not made, the EFB is the picture)
  uint64_t bytes = 0, floatBytes = 0;  // (render1-vk99: the bytes the copies wrote; of them into float targets, 8 a texel)
};
PassCounts pass_counts() noexcept;

} // namespace aurora::gx::copy_vk
