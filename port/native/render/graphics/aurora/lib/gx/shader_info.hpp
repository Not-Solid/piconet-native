#pragma once

#include "gx.hpp"

#include <span>

namespace aurora::gx {
// genForm (the generated form only, gx.hpp GenForm; the GX path never passes it): a colour channel a texgen reads (GX_TG_COLOR0 /
// COLOR1) counts as sampled although no TEV stage reads its rasterized colour, so the form declares and computes it and its
// registers are in the block (the sweep's fault F1: the GX path's own source names an undeclared `out.cc0` there)
// (nogx6u) `tooLarge` non-null: a block past MaxUniformSize sets it and returns (no fatal): the hybrid's uber classes ask it
ShaderInfo build_shader_info(const ShaderConfig& config, bool genForm = false, bool* tooLarge = nullptr) noexcept;
gfx::Range build_uniform(const ShaderInfo& info) noexcept;
// (the generated form's record, gx.hpp GenForm) the WHOLE block of `info` from the GX state now into `dst` (MaxUniformSize
// bytes of room): build_uniform's own fill, with no push and no change to its memo or to the GX path's state; the bytes written
u32 uniform_block(const ShaderInfo& info, u8* dst) noexcept;
// the bytes build_uniform made last (AURORA_DRAW_STATS, a measure)
std::span<const u8> last_uniform_bytes() noexcept;
// a texture's size bias as its uniform holds it (width, height, LOD bias, 0)
Vec4<float> size_bias_of(const gfx::TextureBind& tex) noexcept;
// AURORA_UNI_MEMO's lines: =check's every 600 stream frames (a gate reads it), and the AURORA_PART_STATS line
void uniform_memo_check_line() noexcept;
void uniform_memo_line(double frames) noexcept;
// Where parts of a uniform block of this info sit, in bytes from its start (UINT32_MAX: none): proj (4x4), kcolor0, texture
// map 0's size bias, AURORA_GBUF's block (gbuffer.hpp Block), the texture coordinates' scales. fzr parts read GX blocks in their own draws (fzr.hpp GxDraw).
struct UniformOffsets {
  u32 proj = 0, kcolor0 = UINT32_MAX, texBias0 = UINT32_MAX, gbuffer = UINT32_MAX;
  u32 texScale = 0;  // the texture coordinates' scales (texcoord_scale: MaxTexCoord vec4s)
  // position matrix i at pnPos0 + 48 i, texture matrix i at texMtx0 + 48 i, normal matrix i at pnNrm0 + 48 i (each 3x4 rows)
  u32 pnPos0 = 0, texMtx0 = 0, pnNrm0 = 0;
};
UniformOffsets uniform_offsets(const ShaderInfo& info) noexcept;
u8 color_channel(GXChannelID id) noexcept;
}; // namespace aurora::gx
