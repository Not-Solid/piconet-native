#pragma once

#include "texture.hpp"
#include "../screen/screen.hpp"

namespace aurora::gfx {
inline bool is_pc_texture_format(u32 gxFormat) noexcept {
  return (gxFormat & _GX_TF_PC) != 0;
}

inline bool uses_direct_texture_upload(u32 gxFormat) noexcept {
  switch (gxFormat) {
  case GX_TF_R8_PC:
  case GX_TF_RG8_PC:
    return screen::g_textureComponentSwizzleSupported;
  case GX_TF_RGBA8_PC:
    return true;
  case GX_TF_BC1_PC:
    return screen::g_bcTexturesSupported;
  default:
    return false;
  }
}

inline gpu::TextureFormat to_wgpu(u32 gxFormat) noexcept {
  switch (gxFormat) {
  case GX_TF_R8_PC:
    return uses_direct_texture_upload(gxFormat) ? gpu::TextureFormat::R8Unorm : gpu::TextureFormat::RGBA8Unorm;
  case GX_TF_RG8_PC:
    return uses_direct_texture_upload(gxFormat) ? gpu::TextureFormat::RG8Unorm : gpu::TextureFormat::RGBA8Unorm;
  case GX_TF_C4:
  case GX_TF_C8:
  case GX_TF_C14X2:
    return gpu::TextureFormat::R16Sint;
  case GX_TF_BC1_PC:
    return uses_direct_texture_upload(gxFormat) ? gpu::TextureFormat::BC1RGBAUnorm : gpu::TextureFormat::RGBA8Unorm;
  default:
    return gpu::TextureFormat::RGBA8Unorm;
  }
}

struct ConvertedTexture {
  gpu::TextureFormat format;
  uint32_t width;
  uint32_t height;
  uint32_t mips = 1;
  ByteBuffer data;
  bool hasArbitraryMips = false;
};

// Returns converted bytes when Aurora must transform the source layout before upload.
// Empty data means callers should upload the original bytes directly using to_wgpu(format).
// hasArbitraryMips is only meaningful for decoded RGBA8 GC formats; PC formats skip that check.
ConvertedTexture convert_texture(u32 format, uint32_t width, uint32_t height, uint32_t mips, ArrayRef<uint8_t> data);
ConvertedTexture convert_texture_palette(u32 textureFormat, uint32_t width, uint32_t height, uint32_t mips,
                                         ArrayRef<uint8_t> textureData, GXTlutFmt tlutFormat, uint16_t tlutEntries,
                                         ArrayRef<uint8_t> tlutData);
ConvertedTexture convert_tlut(u32 format, uint32_t width, ArrayRef<uint8_t> data);
// A static GX texture in its smallest exact form (render1 step 8b; new_static_texture_2d): I4 / I8 as one 8-bit channel
// (R8Unorm), IA4 / IA8 as two (RG8Unorm), read back as the GameCube reads them by the view's component swizzle (I: rgba =
// I; IA: rgb = I, a = A; setup_swizzle), where the device offers the swizzle; CMPR as BC1 (the same blocks reordered) behind
// AURORA_TEST_BC1=1 where the device has BC, unless a 3-colour block uses its 4th entry (BC1's is black, the GameCube's the
// midway colour: a cut-out's edge would darken under filtering). Every other format, and where a form is not offered: as
// convert_texture (RGBA8). .format is the texture's format; empty .data: the bytes as given.
ConvertedTexture convert_static_texture(u32 format, uint32_t width, uint32_t height, uint32_t mips, ArrayRef<uint8_t> data);
// the forms' switches (read once): the narrow forms on (the swizzle offered), BC1 asked (AURORA_TEST_BC1=1) and offered
bool narrow_forms_on() noexcept;
bool bc1_on() noexcept;
// CMPR textures kept RGBA8 under BC1 for a used transparent entry, so far
uint64_t cmpr_kept_rgba8() noexcept;
GXTexFmt tlut_texture_format(GXTlutFmt format) noexcept;
} // namespace aurora::gfx
