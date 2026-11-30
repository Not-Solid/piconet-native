#include "resources.hpp"
#include "render_worker.hpp"
#include "stall.hpp"
#include "recording.hpp"

#include "../internal.hpp"
#include "../screen/screen.hpp"
#include "texture.hpp"
#include "../vk/vk.hpp"        // (render1-vk5: AURORA_BACKEND=vk)
#include "../vk/textures.hpp"  // (the textures' Vulkan images)
#include "texture_convert.hpp"

#include <chrono>
#include "../gx/gx_fmt.hpp"
#include "../fzr/fzr.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <string>
#include <cstdint>
#include <memory>
#include <utility>

#include <fmt/format.h>
#include <aurora/gpu.hpp>

namespace aurora {
std::atomic<uint64_t> g_invalidGx{0};
void invalid_gx_value(const char* what, unsigned value, const char* clampedTo) noexcept {
  const uint64_t n = g_invalidGx.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 16 || n % 1000 == 0)
    std::fprintf(stderr, "[aurora] INVALID GX VALUE (an error; clamped, drawing goes on) %llu so far: %s %u, drawn as %s\n",
                 static_cast<unsigned long long>(n), what, value, clampedTo);
}
}  // namespace aurora

namespace aurora::gfx {

namespace {
constexpr Module Log{"aurora::gfx"};

gpu::Extent3D physical_size(gpu::Extent3D size, TextureFormatInfo info) {
  const uint32_t width = ((size.width + info.blockWidth - 1) / info.blockWidth) * info.blockWidth;
  const uint32_t height = ((size.height + info.blockHeight - 1) / info.blockHeight) * info.blockHeight;
  return {.width = width, .height = height, .depthOrArrayLayers = size.depthOrArrayLayers};
}

// I4 / I8 (step 8b's narrow form, convert_static_texture) and the R8 pack format read their one channel as rgba; IA4 / IA8 and
// the RG8 pack format as rgb = R, a = G. Only on a one- or two-channel texture: an RGBA8 one (no swizzle offered, the GX
// path's copies) is read as it is
bool setup_swizzle(gpu::TextureComponentSwizzleDescriptor& swizzle, gpu::TextureFormat format, u32 gxFormat) noexcept {
  if (!screen::g_textureComponentSwizzleSupported) {
    return false;
  }

  if (format == gpu::TextureFormat::R8Unorm &&
      (gxFormat == GX_TF_R8_PC || gxFormat == GX_TF_I4 || gxFormat == GX_TF_I8)) {
    swizzle.swizzle.r = gpu::ComponentSwizzle::R;
    swizzle.swizzle.g = gpu::ComponentSwizzle::R;
    swizzle.swizzle.b = gpu::ComponentSwizzle::R;
    swizzle.swizzle.a = gpu::ComponentSwizzle::R;
    return true;
  }
  if (format == gpu::TextureFormat::RG8Unorm &&
      (gxFormat == GX_TF_RG8_PC || gxFormat == GX_TF_IA4 || gxFormat == GX_TF_IA8)) {
    swizzle.swizzle.r = gpu::ComponentSwizzle::R;
    swizzle.swizzle.g = gpu::ComponentSwizzle::R;
    swizzle.swizzle.b = gpu::ComponentSwizzle::R;
    swizzle.swizzle.a = gpu::ComponentSwizzle::G;
    return true;
  }
  return false;
}

// static_texture_line's rows: GX formats 0-14 by their number, 15 the rest (the pack formats)
struct Live {
  std::atomic<int64_t> n{0}, bytes{0}, rgba8{0};
};
std::array<Live, 16> g_live;

gpu::AddressMode wgpu_address_mode(GXTexWrapMode mode) {
  switch (mode) {
  default:
    invalid_gx_value("texture wrap mode", static_cast<unsigned>(underlying(mode)), "clamp");
    return gpu::AddressMode::ClampToEdge;
  case GX_CLAMP:
    return gpu::AddressMode::ClampToEdge;
  case GX_REPEAT:
    return gpu::AddressMode::Repeat;
  case GX_MIRROR:
    return gpu::AddressMode::MirrorRepeat;
  }
}

std::pair<gpu::FilterMode, gpu::MipmapFilterMode> wgpu_filter_mode(GXTexFilter filter) {
  switch (filter) {
    DEFAULT_INVALID_GX("texture filter", filter, "NEAR");
  case GX_NEAR:
    return {gpu::FilterMode::Nearest, gpu::MipmapFilterMode::Undefined};
  case GX_LINEAR:
    return {gpu::FilterMode::Linear, gpu::MipmapFilterMode::Undefined};
  case GX_NEAR_MIP_NEAR:
    return {gpu::FilterMode::Nearest, gpu::MipmapFilterMode::Nearest};
  case GX_LIN_MIP_NEAR:
    return {gpu::FilterMode::Linear, gpu::MipmapFilterMode::Nearest};
  case GX_NEAR_MIP_LIN:
    return {gpu::FilterMode::Nearest, gpu::MipmapFilterMode::Linear};
  case GX_LIN_MIP_LIN:
    return {gpu::FilterMode::Linear, gpu::MipmapFilterMode::Linear};
  }
}

// The game's own maximum (2x, 4x), as the hardware and Dolphin at its default; AURORA_ANISO_GX=0 scales it to the
// config's maximum (Aurora's enhancement: 8x, 16x). Read at the first use; set_anisotropy changes both while running.
std::atomic<int> g_anisoAsGx{-1}, g_anisoAll{-1};
bool aniso_as_gx() noexcept {
  int v = g_anisoAsGx.load(std::memory_order_relaxed);
  if (v < 0) {
    const char* e = std::getenv("AURORA_ANISO_GX");
    v = e == nullptr || e[0] != '0';
    int unset = -1;
    g_anisoAsGx.compare_exchange_strong(unset, v);
    v = g_anisoAsGx.load(std::memory_order_relaxed);
  }
  return v != 0;
}

bool aniso_all() noexcept {
  int v = g_anisoAll.load(std::memory_order_relaxed);
  if (v < 0) {
    const char* e = std::getenv("AURORA_ANISO_ALL");
    v = e != nullptr && e[0] == '1';
    int unset = -1;
    g_anisoAll.compare_exchange_strong(unset, v);
    v = g_anisoAll.load(std::memory_order_relaxed);
  }
  return v != 0;
}

u16 wgpu_aniso(GXAnisotropy aniso) {
  switch (aniso) {
    DEFAULT_INVALID_GX("anisotropy", aniso, "1");
  case GX_ANISO_1:
  case GX_MAX_ANISOTROPY:
    // AURORA_ANISO_GX=0 alone leaves what the game asks 1x at 1x, which is most of a course's surfaces:
    // AURORA_ANISO_ALL=1 gives every texture with mips the config's maximum
    return aniso_all() ? std::max<u16>(screen::g_graphicsConfig.textureAnisotropy, 1) : 1;
  case GX_ANISO_2:
    return aniso_as_gx() ? 2 : std::max<u16>(screen::g_graphicsConfig.textureAnisotropy / 2, 1);
  case GX_ANISO_4:
    return aniso_as_gx() ? 4 : std::max<u16>(screen::g_graphicsConfig.textureAnisotropy, 1);
  }
}
} // namespace

// a 2D texture of this format (new_static_texture_2d: its converted form's; new_dynamic_texture_2d: to_wgpu's) and its view
TextureHandle make_texture_2d(uint32_t width, uint32_t height, uint32_t mips, u32 gxFormat, gpu::TextureFormat wgpuFormat,
                              const char* label) noexcept;

bool view_swizzle(gpu::TextureComponentSwizzleDescriptor& swizzle, gpu::TextureFormat format, u32 gxFormat) noexcept {
  return setup_swizzle(swizzle, format, gxFormat);
}

TextureRef::~TextureRef() {
  if (texture)
    vk::tex::gone(texture.Get());  // (render1-vk5: its Vulkan image let go)
  if (countedAs < g_live.size()) {
    auto& l = g_live[countedAs];
    l.n.fetch_sub(1, std::memory_order_relaxed);
    l.bytes.fetch_sub(static_cast<int64_t>(calc_texture_size(format, size.width, size.height, mipCount)), std::memory_order_relaxed);
    l.rgba8.fetch_sub(static_cast<int64_t>(calc_texture_size(gpu::TextureFormat::RGBA8Unorm, size.width, size.height, mipCount)),
                      std::memory_order_relaxed);
  }
}

void static_texture_line() noexcept {
  static constexpr const char* Names[16] = {"I4", "I8", "IA4", "IA8", "RGB565", "RGB5A3", "RGBA8", "7", "C4", "C8", "C14X2",
                                            "11", "12", "13", "CMPR", "other"};
  std::string rows;
  int64_t n = 0, bytes = 0, rgba8 = 0;
  for (size_t i = 0; i < g_live.size(); ++i) {
    const int64_t ln = g_live[i].n.load(std::memory_order_relaxed);
    if (ln == 0)
      continue;
    const int64_t lb = g_live[i].bytes.load(std::memory_order_relaxed), lr = g_live[i].rgba8.load(std::memory_order_relaxed);
    rows += fmt::format("{}{} {} {:.2f} MiB (RGBA8 {:.2f})", rows.empty() ? "" : ", ", Names[i], ln, lb / 1048576.0, lr / 1048576.0);
    n += ln, bytes += lb, rgba8 += lr;
  }
  std::fprintf(stderr,
               "[textures] static, alive: %s; all %lld, %.2f MiB (as RGBA8 %.2f MiB); narrow forms %s (the swizzle %s), BC1 %s (BC %s; "
               "CMPR kept RGBA8 for a used transparent entry: %llu)\n",
               rows.c_str(), static_cast<long long>(n), bytes / 1048576.0, rgba8 / 1048576.0, narrow_forms_on() ? "on" : "off",
               screen::g_textureComponentSwizzleSupported ? "offered" : "NOT offered", bc1_on() ? "on" : "off",
               screen::g_bcTexturesSupported ? "offered" : "NOT offered", static_cast<unsigned long long>(cmpr_kept_rgba8()));
}

void set_anisotropy(u16 most, bool as_gx, bool all) noexcept {
  screen::g_graphicsConfig.textureAnisotropy = most != 0 ? most : 16;  // (0: Aurora's default, aurora.cpp)
  g_anisoAsGx.store(as_gx ? 1 : 0, std::memory_order_relaxed);
  g_anisoAll.store(all ? 1 : 0, std::memory_order_relaxed);
}

u16 raster_anisotropy(const GXTexObj_& obj) noexcept {
  return wgpu_filter_mode(obj.min_filter()).second == gpu::MipmapFilterMode::Undefined ? 1 : wgpu_aniso(obj.max_aniso());
}

MadeClock g_made;
const MadeClock& made_clock() noexcept { return g_made; }
namespace {
uint64_t ns_since(std::chrono::steady_clock::time_point t) noexcept {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t).count());
}
} // namespace

TextureHandle new_static_texture_2d(uint32_t width, uint32_t height, uint32_t mips, u32 format, ArrayRef<uint8_t> data,
                                    bool tlut, const char* label) noexcept {
  const auto t0 = std::chrono::steady_clock::now();
  ConvertedTexture converted;
  gpu::TextureFormat wgpuFormat = to_wgpu(format);
  if (format != InvalidTextureFormat) {
    if (tlut) {
      CHECK(height == 1, "new_static_texture_2d[{}]: expected tlut height 1, got {}", label, height);
      CHECK(mips == 1, "new_static_texture_2d[{}]: expected tlut mipCount 1, got {}", label, mips);
      converted = convert_tlut(format, width, data);
    } else if (!is_pc_texture_format(format)) {
      converted = convert_static_texture(format, width, height, mips, data);  // (its smallest exact form: step 8b)
      wgpuFormat = converted.format;
    } else {
      converted = convert_texture(format, width, height, mips, data);
    }
  }
  g_made.convertNs += ns_since(t0);
  const auto t1 = std::chrono::steady_clock::now();
  auto handle = make_texture_2d(width, height, mips, format, wgpuFormat, label);
  auto& ref = *handle;
  ref.isStatic = true;
  if (!converted.data.empty()) {
    data = converted.data;
    ref.hasArbitraryMips = converted.hasArbitraryMips;
  }
  if (!tlut && format != InvalidTextureFormat) {
    ref.countedAs = static_cast<uint8_t>(format <= GX_TF_CMPR ? format : 15);
    auto& l = g_live[ref.countedAs];
    l.n.fetch_add(1, std::memory_order_relaxed);
    l.bytes.fetch_add(static_cast<int64_t>(calc_texture_size(ref.format, width, height, mips)), std::memory_order_relaxed);
    l.rgba8.fetch_add(static_cast<int64_t>(calc_texture_size(gpu::TextureFormat::RGBA8Unorm, width, height, mips)),
                      std::memory_order_relaxed);
  }

  // (read at the first upload: the switches as the stats and the sorted runs read them, command_processor.cpp proof_on)
  // (render1-vk61: always: the opaque proof reads it, models.cpp route_list; one pass over an RGBA8 texture's alpha at its upload)
  static const bool scanAlpha = true;
  if (scanAlpha && !tlut && ref.format == gpu::TextureFormat::RGBA8Unorm && data.size() >= 4 && data.size() != UINT32_MAX) {
    uint8_t lo = 255, hi = 0;
    for (std::size_t i = 3; i < data.size(); i += 4)
      lo = std::min(lo, data[i]), hi = std::max(hi, data[i]);
    ref.alphaLo = lo, ref.alphaHi = hi;
  }

  g_made.imageNs += ns_since(t1);  // (the image, its view, the counts and the alpha scan)
  const auto t2 = std::chrono::steady_clock::now();
  uint32_t offset = 0;
  for (uint32_t mip = 0; mip < mips; ++mip) {
    const gpu::Extent3D mipSize{
        .width = std::max(ref.size.width >> mip, 1u),
        .height = std::max(ref.size.height >> mip, 1u),
        .depthOrArrayLayers = ref.size.depthOrArrayLayers,
    };
    const auto info = format_info(ref.format);
    const auto physicalSize = physical_size(mipSize, info);
    const uint32_t widthBlocks = physicalSize.width / info.blockWidth;
    const uint32_t heightBlocks = physicalSize.height / info.blockHeight;
    const uint32_t bytesPerRow = widthBlocks * info.blockSize;
    const uint32_t dataSize = bytesPerRow * heightBlocks * mipSize.depthOrArrayLayers;
    CHECK(offset + dataSize <= data.size(), "new_static_texture_2d[{}]: expected at least {} bytes, got {}", label,
          offset + dataSize, data.size());
    const gpu::TexelCopyTextureInfo dstView{
        .texture = ref.texture,
        .mipLevel = mip,
    };
    queue_texture_upload_data(data.data() + offset, bytesPerRow, heightBlocks, std::move(dstView), physicalSize);
    offset += dataSize;
  }
  if (data.size() != UINT32_MAX && offset < data.size()) {
    Log.warn("new_static_texture_2d[{}]: texture used {} bytes, but given {} bytes", label, offset, data.size());
  }
  g_made.uploadNs += ns_since(t2);
  ++g_made.n, g_made.bytes += offset;
  return handle;
}

TextureHandle new_dynamic_texture_2d(uint32_t width, uint32_t height, uint32_t mips, u32 gxFormat,
                                     const char* label) noexcept {
  return make_texture_2d(width, height, mips, gxFormat, to_wgpu(gxFormat), label);
}

TextureHandle make_texture_2d(uint32_t width, uint32_t height, uint32_t mips, u32 gxFormat, gpu::TextureFormat wgpuFormat,
                              const char* label) noexcept {
  const gpu::Extent3D size{
      .width = width,
      .height = height,
      .depthOrArrayLayers = 1,
  };
  const gpu::TextureDescriptor textureDescriptor{
      .label = label,
      // (CopySrc: fzr pool.hpp copies static textures into its arrays)
      .usage = gpu::TextureUsage::TextureBinding | gpu::TextureUsage::CopyDst | gpu::TextureUsage::CopySrc,
      .dimension = gpu::TextureDimension::e2D,
      .size = size,
      .format = wgpuFormat,
      .mipLevelCount = mips,
      .sampleCount = 1,
  };
  auto texture = gpu::make_texture(textureDescriptor);
  stall::note_texture(size.width, size.height);
  const auto viewLabel = fmt::format("{} view", label);
  gpu::TextureViewDescriptor textureViewDescriptor{
      .label = viewLabel.c_str(),
      .format = wgpuFormat,
      .dimension = gpu::TextureViewDimension::e2D,
      .mipLevelCount = mips,
  };
  gpu::TextureComponentSwizzleDescriptor swizzle;
  const bool swizzled = setup_swizzle(swizzle, wgpuFormat, gxFormat);
  if (swizzled) {
    textureViewDescriptor.swizzle = swizzle.swizzle;
  }
  auto textureView = texture.CreateView(&textureViewDescriptor);
  {  // (render1-vk5: its Vulkan image, with the same swizzle)
    const auto info = format_info(wgpuFormat);
    const uint8_t sw = !swizzled ? 0 : wgpuFormat == gpu::TextureFormat::R8Unorm ? 1 : 2;
    vk::tex::made(texture.Get(), textureView.Get(), static_cast<uint32_t>(wgpuFormat), {info.blockWidth, info.blockHeight, info.blockSize},
                  width, height, mips, sw, false);
  }
  return std::make_shared<TextureRef>(std::move(texture), std::move(textureView), gpu::TextureView{}, size, wgpuFormat,
                                      mips, gxFormat);
}

TextureHandle new_render_texture(uint32_t width, uint32_t height, u32 gxFormat, const char* label,
                                 gpu::TextureFormat format, gpu::TextureUsage extraUsage) noexcept {

  const auto wgpuFormat = format != gpu::TextureFormat::Undefined ? format : screen::g_graphicsConfig.surfaceConfiguration.format;
  const gpu::Extent3D size{
      .width = width,
      .height = height,
      .depthOrArrayLayers = 1,
  };
  const gpu::TextureDescriptor textureDescriptor{
      .label = label,
      .usage = gpu::TextureUsage::TextureBinding | gpu::TextureUsage::CopyDst | gpu::TextureUsage::RenderAttachment | extraUsage,
      .dimension = gpu::TextureDimension::e2D,
      .size = size,
      .format = wgpuFormat,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  auto texture = gpu::make_texture(textureDescriptor);
  stall::note_texture(size.width, size.height);

  // Create texture view for color attachments
  const auto viewLabel = fmt::format("{} view", label);
  gpu::TextureViewDescriptor textureViewDescriptor{
      .label = viewLabel.c_str(),
      .format = wgpuFormat,
      .dimension = gpu::TextureViewDimension::e2D,
  };
  auto attachmentTextureView = texture.CreateView(&textureViewDescriptor);
  gpu::TextureView sampleTextureView = attachmentTextureView;
  // (render1-vk5: its Vulkan image, a target: drawn into by group I's copies)
  vk::tex::made(texture.Get(), sampleTextureView.Get(), static_cast<uint32_t>(wgpuFormat), {1, 1, 4}, width, height, 1, 0, true);
  return std::make_shared<TextureRef>(std::move(texture), std::move(sampleTextureView),
                                      std::move(attachmentTextureView), size, wgpuFormat, 1, gxFormat);
}

TextureHandle new_conv_texture(uint32_t width, uint32_t height, u32 gxFormat, const char* label, gpu::TextureFormat format) noexcept {

  const auto wgpuFormat = format != gpu::TextureFormat::Undefined ? format : to_wgpu(gxFormat);
  const gpu::Extent3D size{
      .width = width,
      .height = height,
      .depthOrArrayLayers = 1,
  };
  const gpu::TextureDescriptor textureDescriptor{
      .label = label,
      .usage = gpu::TextureUsage::TextureBinding | gpu::TextureUsage::RenderAttachment,
      .dimension = gpu::TextureDimension::e2D,
      .size = size,
      .format = wgpuFormat,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  auto texture = gpu::make_texture(textureDescriptor);
  stall::note_texture(size.width, size.height);

  // Create texture view for color attachments
  const auto viewLabel = fmt::format("{} view", label);
  gpu::TextureViewDescriptor textureViewDescriptor{
      .label = viewLabel.c_str(),
      .format = wgpuFormat,
      .dimension = gpu::TextureViewDimension::e2D,
  };
  auto attachmentTextureView = texture.CreateView(&textureViewDescriptor);
  gpu::TextureView sampleTextureView = attachmentTextureView;
  // (render1-vk5: its Vulkan image, a target: drawn into by the palette conversion, group I)
  vk::tex::made(texture.Get(), sampleTextureView.Get(), static_cast<uint32_t>(wgpuFormat), {1, 1, 4}, width, height, 1, 0, true);
  return std::make_shared<TextureRef>(std::move(texture), std::move(sampleTextureView),
                                      std::move(attachmentTextureView), size, wgpuFormat, 1, gxFormat);
}

namespace {
// (render1-a3s18) a texture's mips from its converted texels, on the queue (the frame's staging upload: frames already
// submitted keep their bytes): write_texture's
void upload_texels(TextureRef& ref, ArrayRef<uint8_t> data) noexcept {
  uint32_t offset = 0;
  for (uint32_t mip = 0; mip < ref.mipCount; ++mip) {
    const gpu::Extent3D mipSize{
        .width = std::max(ref.size.width >> mip, 1u),
        .height = std::max(ref.size.height >> mip, 1u),
        .depthOrArrayLayers = ref.size.depthOrArrayLayers,
    };
    const auto info = format_info(ref.format);
    const auto physicalSize = physical_size(mipSize, info);
    const uint32_t widthBlocks = physicalSize.width / info.blockWidth;
    const uint32_t heightBlocks = physicalSize.height / info.blockHeight;
    const uint32_t bytesPerRow = widthBlocks * info.blockSize;
    const uint32_t dataSize = bytesPerRow * heightBlocks * mipSize.depthOrArrayLayers;
    CHECK(offset + dataSize <= data.size(), "write_texture: expected at least {} bytes, got {}", offset + dataSize,
          data.size());
    const gpu::TexelCopyTextureInfo dstView{
        .texture = ref.texture,
        .mipLevel = mip,
    };
    queue_texture_upload_data(data.data() + offset, bytesPerRow, heightBlocks, std::move(dstView), physicalSize);
    offset += dataSize;
  }
  if (data.size() != UINT32_MAX && offset < data.size()) {
    Log.warn("write_texture: texture used {} bytes, but given {} bytes", offset, data.size());
  }
}
}  // namespace

void write_texture(TextureRef& ref, ArrayRef<uint8_t> data) noexcept {

  ConvertedTexture converted;
  if (ref.gxFormat != InvalidTextureFormat) {
    converted = convert_texture(ref.gxFormat, ref.size.width, ref.size.height, ref.mipCount, data);
    ref.hasArbitraryMips = converted.hasArbitraryMips;
    if (!converted.data.empty()) {
      data = converted.data;
    }
  }
  upload_texels(ref, data);
}

gpu::SamplerDescriptor TextureBind::get_descriptor() const noexcept {
  auto [minFilter, mipFilter] = wgpu_filter_mode(texObj.min_filter());
  auto [magFilter, _] = wgpu_filter_mode(texObj.mag_filter());
  const bool mipsEnabled = mipFilter != gpu::MipmapFilterMode::Undefined;
  float minLod = texObj.min_lod();
  float maxLod = texObj.max_lod();
  u16 maxAnisotropy = wgpu_aniso(texObj.max_aniso());
  if (ref && ref->isReplacement) {
    minLod = 0.f;
    maxLod = 1000.f;
    if (!mipsEnabled) {
      mipFilter = gpu::MipmapFilterMode::Nearest;
    }
  } else if (mipFilter == gpu::MipmapFilterMode::Undefined) {
    minLod = 0.f;
    maxLod = 0.f;
  }
  if ((ref && ref->hasArbitraryMips) || !mipsEnabled) {
    maxAnisotropy = 1;
  } else if (maxAnisotropy > 1) {
    magFilter = gpu::FilterMode::Linear;
    minFilter = gpu::FilterMode::Linear;
    mipFilter = gpu::MipmapFilterMode::Linear;
  }
  return {
      .label = "Generated Filtering Sampler",
      .addressModeU = wgpu_address_mode(texObj.wrap_s()),
      .addressModeV = wgpu_address_mode(texObj.wrap_t()),
      .addressModeW = gpu::AddressMode::Repeat,
      .magFilter = magFilter,
      .minFilter = minFilter,
      .mipmapFilter = mipFilter,
      .lodMinClamp = minLod,
      .lodMaxClamp = maxLod,
      .maxAnisotropy = maxAnisotropy,
  };
}
} // namespace aurora::gfx
