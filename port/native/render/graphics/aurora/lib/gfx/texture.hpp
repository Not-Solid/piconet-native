#pragma once
#include <dolphin/gx.h>

#include <utility>

#include "types.hpp"

namespace aurora::gfx {
void queue_texture_upload_data(const uint8_t* data, uint32_t bytesPerRow, uint32_t rowsPerImage,
                               gpu::TexelCopyTextureInfo tex, gpu::Extent3D size);

struct TextureFormatInfo {
  uint8_t blockWidth;
  uint8_t blockHeight;
  uint8_t blockSize;
  bool compressed;
};
TextureFormatInfo format_info(gpu::TextureFormat format) noexcept;
// the swizzle a texture of this format and GX format is sampled with (its views'); false: none (fzr pool.hpp's array views)
bool view_swizzle(gpu::TextureComponentSwizzleDescriptor& swizzle, gpu::TextureFormat format, u32 gxFormat) noexcept;
// the static textures alive by GX format (count, bytes, their RGBA8 bytes) and the forms on, as one line (fzr pool's line)
void static_texture_line() noexcept;
uint64_t calc_texture_size(gpu::TextureFormat format, uint32_t width, uint32_t height, uint32_t mips) noexcept;
bool is_block_aligned(gpu::TextureFormat format, uint32_t width, uint32_t height) noexcept;

constexpr u32 InvalidTextureFormat = -1;
struct TextureRef {
  gpu::Texture texture;
  gpu::TextureView sampleTextureView;
  gpu::TextureView attachmentTextureView;
  gpu::Extent3D size;
  gpu::TextureFormat format;
  uint32_t mipCount;
  u32 gxFormat;
  bool hasArbitraryMips = false;
  bool isReplacement = false;
  bool isStatic = false;  // new_static_texture_2d's: never written after its upload (fzr pool.hpp copies it)
  // its texels' alpha, least and most, as uploaded (RGBA8 uploads while the alpha proof is on: AURORA_PART_STATS, the sorted runs;
  // else unknown: 0..255)
  uint8_t alphaLo = 0, alphaHi = 255;
  uint8_t countedAs = 0xFF;  // (static_texture_line: its GX format's row while it lives)

  TextureRef(gpu::Texture texture, gpu::TextureView sampleTextureView, gpu::TextureView attachmentTextureView,
             gpu::Extent3D size, gpu::TextureFormat format, uint32_t mipCount, u32 gxFormat)
  : texture(std::move(texture))
  , sampleTextureView(std::move(sampleTextureView))
  , attachmentTextureView(std::move(attachmentTextureView))
  , size(size)
  , format(format)
  , mipCount(mipCount)
  , gxFormat(gxFormat) {}
  TextureRef(const TextureRef&) = delete;
  TextureRef& operator=(const TextureRef&) = delete;
  ~TextureRef();
};

TextureHandle new_static_texture_2d(uint32_t width, uint32_t height, uint32_t mips, u32 gxFormat,
                                    ArrayRef<uint8_t> data, bool tlut, const char* label) noexcept;
// (render1-vk167) THE TEXTURES MADE, timed (the cut's line, core.cpp): every static texture new_static_texture_2d makes, its
// conversion, its image and view, its upload queued; summed from the start, on the thread that makes them (the stream's)
struct MadeClock {
  uint64_t n = 0, bytes = 0, convertNs = 0, imageNs = 0, uploadNs = 0;
};
const MadeClock& made_clock() noexcept;
TextureHandle new_dynamic_texture_2d(uint32_t width, uint32_t height, uint32_t mips, u32 gxFormat,
                                     const char* label) noexcept;
// format: left out, the surface's; extraUsage: more usages than a binding, a copy's destination and an attachment (e.g. CopySrc
// for a texture read back)
TextureHandle new_render_texture(uint32_t width, uint32_t height, u32 gxFormat, const char* label,
                                 gpu::TextureFormat format = gpu::TextureFormat::Undefined,
                                 gpu::TextureUsage extraUsage = gpu::TextureUsage::None) noexcept;
// format: left out, to_wgpu(gxFormat)'s (render1-vk99: a float picture's colour copy, texture::copy_format's RGBA16Float)
TextureHandle new_conv_texture(uint32_t width, uint32_t height, u32 gxFormat, const char* label,
                               gpu::TextureFormat format = gpu::TextureFormat::Undefined) noexcept;
void write_texture(TextureRef& ref, ArrayRef<uint8_t> data) noexcept;
}; // namespace aurora::gfx

struct GXTexObj_ {
  u32 mode0 = 0;
  u32 mode1 = 0;
  u32 image0 = UINT32_MAX;
  u32 image3 = 0;
  const void* userData = nullptr;
  const void* data = nullptr;
  u32 mWidth = 0;
  u32 mHeight = 0;
  u32 mFormat = aurora::gfx::InvalidTextureFormat;
  GXTlut tlut = GX_TLUT0;
  u32 texObjId = 0;
  u32 texDataVersion = 0;
  u8 flags = 0;

  static constexpr u32 get_bits(u32 reg, u32 size, u32 shift) noexcept { return (reg >> shift) & ((1u << size) - 1); }

  u32 width() const noexcept { return mWidth != 0 ? mWidth : image0 == UINT32_MAX ? 0 : get_bits(image0, 10, 0) + 1; }
  u32 height() const noexcept {
    return mHeight != 0 ? mHeight : image0 == UINT32_MAX ? 0 : get_bits(image0, 10, 10) + 1;
  }
  u32 raw_format() const noexcept { return get_bits(image0, 4, 20); }
  u32 format() const noexcept { return mFormat != aurora::gfx::InvalidTextureFormat ? mFormat : raw_format(); }
  GXTexWrapMode wrap_s() const noexcept { return static_cast<GXTexWrapMode>(get_bits(mode0, 2, 0)); }
  GXTexWrapMode wrap_t() const noexcept { return static_cast<GXTexWrapMode>(get_bits(mode0, 2, 2)); }
  GXTexFilter min_filter() const noexcept {
    constexpr GXTexFilter kHwToGxFilter[8] = {
        GX_NEAR, GX_NEAR_MIP_NEAR, GX_NEAR_MIP_LIN, GX_NEAR, GX_LINEAR, GX_LIN_MIP_NEAR, GX_LIN_MIP_LIN, GX_NEAR,
    };
    return kHwToGxFilter[get_bits(mode0, 3, 5)];
  }
  GXTexFilter mag_filter() const noexcept { return get_bits(mode0, 1, 4) != 0 ? GX_LINEAR : GX_NEAR; }
  GXBool has_mips() const noexcept { return (flags & 1u) != 0 ? GX_TRUE : GX_FALSE; }
  u32 mip_count() const noexcept { return has_mips() ? std::max<u32>(static_cast<u32>(max_lod()) + 1, 1u) : 1; }
  GXBool do_edge_lod() const noexcept { return get_bits(mode0, 1, 8) == 0 ? GX_TRUE : GX_FALSE; }
  float lod_bias() const noexcept { return static_cast<float>(static_cast<int8_t>(get_bits(mode0, 8, 9))) / 32.0f; }
  GXAnisotropy max_aniso() const noexcept { return static_cast<GXAnisotropy>(get_bits(mode0, 2, 19)); }
  GXBool bias_clamp() const noexcept { return get_bits(mode0, 1, 21) != 0 ? GX_TRUE : GX_FALSE; }
  float min_lod() const noexcept { return static_cast<float>(get_bits(mode1, 8, 0)) / 16.0f; }
  float max_lod() const noexcept { return static_cast<float>(get_bits(mode1, 8, 8)) / 16.0f; }

  // Custom flag for texture caching
  bool no_cache() const noexcept { return (flags & 0x80) != 0; }
  void set_no_cache(bool value) noexcept { flags = value ? flags | 0x80 : flags & ~0x80; }

  // Hacky workaround for an instances where incremental IDs are used for GXCopyTex, but the copy tex was invalidated
  // and the texture reference is still present.
  bool has_data() const noexcept { return reinterpret_cast<uintptr_t>(data) >= 0x10000; }
};
static_assert(sizeof(GXTexObj_) <= sizeof(GXTexObj), "GXTexObj too small!");
struct GXTlutObj_ {
  u32 tlut = 0;
  u32 loadTlut0 = 0;
  u16 numEntries = 0;
  const void* data = nullptr;
  GXTlutFmt format = GX_TL_IA8;
  u32 tlutObjId = 0;
  u32 tlutDataVersion = 0;
  u8 flags = 0;

  // Custom flag for texture caching
  bool no_cache() const noexcept { return (flags & 0x80) != 0; }
  void set_no_cache(bool value) noexcept { flags = value ? flags | 0x80 : flags & ~0x80; }
};
static_assert(sizeof(GXTlutObj_) <= sizeof(GXTlutObj), "GXTlutObj too small!");
namespace aurora::gfx {
// The anisotropy the raster's sampler gives this texture (TextureBind::get_descriptor), 1 where it has no mips: for the rays to read it at the raster's level
u16 raster_anisotropy(const GXTexObj_& obj) noexcept;
// The samplers' anisotropy from the next texture bound (aurora_present_settings, Aurora's thread between frames): the most
// (0: 16), the game's own 2x and 4x kept (AURORA_ANISO_GX's default) or scaled to the most, every texture with mips at the most
// (AURORA_ANISO_ALL). A sampler is looked up by its descriptor, so a new one is made once for each new form.
void set_anisotropy(u16 most, bool as_gx, bool all) noexcept;
} // namespace aurora::gfx

namespace aurora::gfx {
struct TextureBind {
  TextureHandle ref;
  GXTexObj_ texObj;
  uint64_t generation = 0;

  TextureBind() noexcept = default;
  TextureBind(const GXTexObj_& obj, TextureHandle handle, uint64_t bindGeneration = 0) noexcept
  : ref(std::move(handle)), texObj(obj), generation(bindGeneration) {}
  void reset() noexcept { ref.reset(); }
  [[nodiscard]] gpu::SamplerDescriptor get_descriptor() const noexcept;
  operator bool() const noexcept { return ref.operator bool(); }
};
} // namespace aurora::gfx
