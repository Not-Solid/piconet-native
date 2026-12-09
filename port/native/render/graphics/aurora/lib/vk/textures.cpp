// THE GAME's TEXTURES ON THE VULKAN BACKEND (textures.hpp says what and why; render1-vk5, group G)
#include "textures.hpp"

#include "frame.hpp"
#include "../screen/screen.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace aurora::vk {
VkFormat format_of_wgpu(uint32_t wgpuFormat) noexcept {
  switch (static_cast<gpu::TextureFormat>(wgpuFormat)) {
  case gpu::TextureFormat::BGRA8Unorm: return VK_FORMAT_B8G8R8A8_UNORM;
  case gpu::TextureFormat::RGBA8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
  case gpu::TextureFormat::RGBA16Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
  case gpu::TextureFormat::RG16Float: return VK_FORMAT_R16G16_SFLOAT;
  case gpu::TextureFormat::R16Float: return VK_FORMAT_R16_SFLOAT;
  case gpu::TextureFormat::R16Sint: return VK_FORMAT_R16_SINT;
  case gpu::TextureFormat::R32Float: return VK_FORMAT_R32_SFLOAT;
  case gpu::TextureFormat::RG32Float: return VK_FORMAT_R32G32_SFLOAT;
  case gpu::TextureFormat::RGBA32Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
  case gpu::TextureFormat::R32Uint: return VK_FORMAT_R32_UINT;
  case gpu::TextureFormat::RG32Uint: return VK_FORMAT_R32G32_UINT;
  case gpu::TextureFormat::RG16Uint: return VK_FORMAT_R16G16_UINT;
  case gpu::TextureFormat::RGBA16Uint: return VK_FORMAT_R16G16B16A16_UINT;
  case gpu::TextureFormat::RGB10A2Unorm: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
  case gpu::TextureFormat::R8Unorm: return VK_FORMAT_R8_UNORM;
  case gpu::TextureFormat::RG8Unorm: return VK_FORMAT_R8G8_UNORM;
  case gpu::TextureFormat::BC1RGBAUnorm: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
  case gpu::TextureFormat::BC3RGBAUnorm: return VK_FORMAT_BC3_UNORM_BLOCK;
  case gpu::TextureFormat::BC5RGUnorm: return VK_FORMAT_BC5_UNORM_BLOCK;
  case gpu::TextureFormat::BC7RGBAUnorm: return VK_FORMAT_BC7_UNORM_BLOCK;
  case gpu::TextureFormat::Depth32Float: return VK_FORMAT_D32_SFLOAT;
  case gpu::TextureFormat::Depth24Plus:
  case gpu::TextureFormat::Depth24PlusStencil8:
  case gpu::TextureFormat::Depth32FloatStencil8: return VK_FORMAT_D32_SFLOAT_S8_UINT;
  case gpu::TextureFormat::Depth16Unorm: return VK_FORMAT_D16_UNORM;
  default: return VK_FORMAT_UNDEFINED;
  }
}
bool has_stencil(VkFormat f) noexcept { return f == VK_FORMAT_D32_SFLOAT_S8_UINT || f == VK_FORMAT_D24_UNORM_S8_UINT; }
}  // namespace aurora::vk

namespace aurora::vk::tex {
namespace {
bool is_depth(VkFormat f) { return f == VK_FORMAT_D32_SFLOAT || f == VK_FORMAT_D16_UNORM || has_stencil(f); }

struct Mirror {
  Img img{};
  VkFormat format = VK_FORMAT_UNDEFINED;
  Block block;
  uint32_t w = 0, h = 0, mips = 1;
  uint64_t gen = 0;      // (the name's generation: a Dawn texture's address can come back for a new texture)
  bool ready = false;    // (texels uploaded or drawn: sampled as itself; else white)
  bool target = false;   // (made with COLOR_ATTACHMENT usage: target_of gives it)
  uint8_t swizzle = 0;
  VkImageView draw = VK_NULL_HANDLE;  // (a target's identity view of mip 0, made at its first target_of)
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;  // (the render worker's: every mip in it)
};
struct Pending {
  uint64_t frame, gen;
  const void* texture;
  uint32_t mip, x, y, w, h, rowTexels, heightTexels;
  Buf staging;
};
struct Dead {  // (a gone texture's image and its draw view)
  Img img;
  VkImageView draw;
};
struct Group {
  std::array<const void*, 8> views{}, samplers{};
};

std::mutex g_lock;
std::unordered_map<const void*, Mirror> g_textures;      // by Dawn texture
std::unordered_map<const void*, const void*> g_views;    // a sample view -> its Dawn texture
std::unordered_map<const void*, VkSampler> g_samplers;   // by Dawn sampler
std::unordered_map<uint64_t, Group> g_groups;            // by bind group id
std::deque<Pending> g_pending;                           // in the order queued
std::vector<Dead> g_dead;                                // gone textures' images, let go at the next flush's end
std::vector<Buf> g_doneStaging;                          // the flushed uploads' staging, let go at flushed()
std::vector<Dead> g_doneDead;
uint64_t g_gen = 0;
Counts g_counts;
// (render1-vk10) the process's end: textures let go by static destructors after these maps went (tex::gone at exit read a freed
// map: the driven run's last fault) find the mirror closed; declared after the maps, so it is destroyed first
bool g_open = true;
struct Closer {
  ~Closer() { g_open = false; }
} g_closer;

VkComponentMapping mapping(uint8_t swizzle) {
  constexpr auto R = VK_COMPONENT_SWIZZLE_R, G = VK_COMPONENT_SWIZZLE_G, I = VK_COMPONENT_SWIZZLE_IDENTITY;
  if (swizzle == 1)
    return {R, R, R, R};
  if (swizzle == 2)
    return {R, R, R, G};
  return {I, I, I, I};
}
VkSamplerAddressMode address(gpu::AddressMode m) {
  switch (m) {
  case gpu::AddressMode::Repeat: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
  case gpu::AddressMode::MirrorRepeat: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
  default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  }
}
VkFilter filter(gpu::FilterMode m) { return m == gpu::FilterMode::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; }
void to_layout(VkCommandBuffer cb, Mirror& m, VkImageLayout to) {
  if (m.layout == to)
    return;
  barrier(cb, m.img.i, VK_IMAGE_ASPECT_COLOR_BIT, m.layout, to);
  m.layout = to;
}
}  // namespace

void made(const void* texture, const void* view, uint32_t wgpuFormat, Block block, uint32_t w, uint32_t h, uint32_t mips,
          uint8_t swizzle, bool target) noexcept {
  const Dev& d = device();
  const VkFormat f = format_of_wgpu(wgpuFormat);
  if (d.dev == VK_NULL_HANDLE || f == VK_FORMAT_UNDEFINED || is_depth(f) || w == 0 || h == 0) {
    std::lock_guard lock{g_lock};
    ++g_counts.skipped;
    return;
  }
  Mirror m;
  m.img = texture_image(d, f, w, h, mips, mapping(swizzle), target ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0);
  m.format = f, m.block = block, m.w = w, m.h = h, m.mips = std::max(mips, 1u), m.target = target, m.swizzle = swizzle;
  std::lock_guard lock{g_lock};
  m.gen = ++g_gen;
  if (auto it = g_textures.find(texture); it != g_textures.end())
    g_dead.push_back({it->second.img, it->second.draw});  // (an address back before its gone: the old image goes)
  g_textures[texture] = m;
  if (view != nullptr)
    g_views[view] = texture;
  ++g_counts.textures;
}

void gone(const void* texture) noexcept {
  if (!g_open)
    return;
  std::lock_guard lock{g_lock};
  const auto it = g_textures.find(texture);
  if (it == g_textures.end())
    return;
  g_dead.push_back({it->second.img, it->second.draw});
  g_textures.erase(it);
  std::erase_if(g_views, [texture](const auto& v) { return v.second == texture; });
}

namespace {
VkSampler make_of(const Dev& d, const gpu::SamplerDescriptor& sd) {
  VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sc.magFilter = filter(sd.magFilter), sc.minFilter = filter(sd.minFilter);
  sc.mipmapMode = sd.mipmapFilter == gpu::MipmapFilterMode::Linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
  sc.addressModeU = address(sd.addressModeU), sc.addressModeV = address(sd.addressModeV), sc.addressModeW = address(sd.addressModeW);
  sc.minLod = sd.lodMinClamp, sc.maxLod = sd.lodMaxClamp;
  if (sd.mipmapFilter == gpu::MipmapFilterMode::Undefined)
    sc.maxLod = 0.25f;  // (no mips asked: the first level only, as WebGPU's)
  sc.anisotropyEnable = sd.maxAnisotropy > 1 ? VK_TRUE : VK_FALSE;
  sc.maxAnisotropy = std::min<float>(sd.maxAnisotropy, d.props.limits.maxSamplerAnisotropy);
  if (sd.compare != gpu::CompareFunction::Undefined)
    sc.compareEnable = VK_TRUE, sc.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;  // (no game sampler compares today)
  VkSampler v = VK_NULL_HANDLE;
  if (vkCreateSampler(d.dev, &sc, nullptr, &v) != VK_SUCCESS)
    return VK_NULL_HANDLE;
  return v;
}
struct SamplerKey {
  uint32_t w[12];
  bool operator<(const SamplerKey& o) const { return std::memcmp(w, o.w, sizeof w) < 0; }
};
std::map<SamplerKey, VkSampler> g_byContent;
}  // namespace

VkSampler sampler_for(const gpu::SamplerDescriptor& sd) noexcept {
  const Dev& d = device();
  if (d.dev == VK_NULL_HANDLE)
    return VK_NULL_HANDLE;
  SamplerKey k{{static_cast<uint32_t>(sd.addressModeU), static_cast<uint32_t>(sd.addressModeV), static_cast<uint32_t>(sd.addressModeW),
                static_cast<uint32_t>(sd.magFilter), static_cast<uint32_t>(sd.minFilter), static_cast<uint32_t>(sd.mipmapFilter), 0, 0,
                static_cast<uint32_t>(sd.compare), static_cast<uint32_t>(sd.maxAnisotropy), 0, 0}};
  std::memcpy(&k.w[6], &sd.lodMinClamp, 4), std::memcpy(&k.w[7], &sd.lodMaxClamp, 4);
  {
    std::lock_guard lock{g_lock};
    if (const auto it = g_byContent.find(k); it != g_byContent.end())
      return it->second;
  }
  const VkSampler v = make_of(d, sd);
  std::lock_guard lock{g_lock};
  const auto [it, fresh] = g_byContent.try_emplace(k, v);
  if (!fresh && v != VK_NULL_HANDLE)
    vkDestroySampler(d.dev, v, nullptr);  // (another thread made it first)
  return it->second;
}

VkComponentMapping mapping_of(const void* texture) noexcept {
  std::lock_guard lock{g_lock};
  const auto it = g_textures.find(texture);
  return mapping(it != g_textures.end() ? it->second.swizzle : 0);
}

bool copy_layer(VkCommandBuffer cb, const void* texture, VkImage dst, uint32_t layer) noexcept {
  std::lock_guard lock{g_lock};
  const auto it = g_textures.find(texture);
  if (it == g_textures.end() || !it->second.ready)
    return false;
  Mirror& m = it->second;
  to_layout(cb, m, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  std::vector<VkImageCopy> cs(m.mips);
  for (uint32_t mip = 0; mip < m.mips; ++mip) {
    VkImageCopy& c = cs[mip];
    c = VkImageCopy{};
    c.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1};
    c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1};
    c.extent = {std::max(m.w >> mip, 1u), std::max(m.h >> mip, 1u), 1};
  }
  vkCmdCopyImage(cb, m.img.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, m.mips, cs.data());
  to_layout(cb, m, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  return true;
}

void sampler(const void* s, const gpu::SamplerDescriptor& sd) noexcept {
  const Dev& d = device();
  if (d.dev == VK_NULL_HANDLE)
    return;
  const VkSampler v = make_of(d, sd);
  if (v == VK_NULL_HANDLE)
    return;
  std::lock_guard lock{g_lock};
  if (auto [it, fresh] = g_samplers.try_emplace(s, v); !fresh)
    it->second = v;  // (an address back for a new sampler: the old VkSampler stays alive, a few bytes)
  ++g_counts.samplers;
}

void group(uint64_t id, const gpu::BindGroupDescriptor& d) noexcept {
  // (render1-vk19: a texture group is 8 entries, entry `binding` = the GX map, each with its view and its sampler; the Dawn layout's
  // 16 alternating entries went with Dawn)
  if (d.entryCount != 8)
    return;
  Group gr;
  for (size_t i = 0; i < 8; ++i) {
    const auto& e = d.entries[i];
    if (e.binding >= 8)
      return;
    gr.views[e.binding] = e.textureView.Get();
    gr.samplers[e.binding] = e.sampler.Get();
  }
  std::lock_guard lock{g_lock};
  g_groups[id] = gr;
  ++g_counts.groups;
}

void upload(uint64_t frame, const void* texture, uint32_t mip, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t* data,
            uint32_t pitch, uint32_t rows) noexcept {
  Block block;
  uint64_t gen = 0;
  {
    std::lock_guard lock{g_lock};
    const auto it = g_textures.find(texture);
    if (it == g_textures.end()) {
      ++g_counts.skipped;
      return;
    }
    block = it->second.block, gen = it->second.gen;
  }
  const Dev& d = device();
  const size_t n = static_cast<size_t>(pitch) * rows;
  Buf b = staging_buffer(d, n);
  std::memcpy(b.p, data, n);
  Pending p{frame, gen, texture, mip, x, y, w, h, pitch / block.bytes * block.w, rows * block.h, b};
  std::lock_guard lock{g_lock};
  g_pending.push_back(p);
  ++g_counts.uploads, g_counts.uploadBytes += n;
}

void flush(uint64_t frame, VkCommandBuffer cb) noexcept {
  std::lock_guard lock{g_lock};
  while (!g_pending.empty() && g_pending.front().frame <= frame) {
    Pending p = g_pending.front();
    g_pending.pop_front();
    g_doneStaging.push_back(p.staging);
    const auto it = g_textures.find(p.texture);
    if (it == g_textures.end() || it->second.gen != p.gen) {
      ++g_counts.skipped;
      continue;
    }
    Mirror& m = it->second;
    if (p.mip >= m.mips)
      continue;
    to_layout(cb, m, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy c{};
    c.bufferRowLength = p.rowTexels, c.bufferImageHeight = p.heightTexels;
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, p.mip, 0, 1};
    c.imageOffset = {static_cast<int32_t>(p.x), static_cast<int32_t>(p.y), 0};
    // (Dawn's copy is of whole blocks; Vulkan's extent is clipped to the mip's own size for a block-compressed one)
    const uint32_t mw = std::max(m.w >> p.mip, 1u), mh = std::max(m.h >> p.mip, 1u);
    c.imageExtent = {std::min(p.w, mw - std::min(mw, p.x)), std::min(p.h, mh - std::min(mh, p.y)), 1};
    vkCmdCopyBufferToImage(cb, p.staging.b, m.img.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    m.ready = true;
  }
  for (auto& [t, m] : g_textures)
    if (m.layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
      to_layout(cb, m, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  g_doneDead.insert(g_doneDead.end(), g_dead.begin(), g_dead.end());
  g_dead.clear();
}

bool waiting(uint64_t frame) noexcept {
  std::lock_guard lock{g_lock};
  return (!g_pending.empty() && g_pending.front().frame <= frame) || !g_dead.empty();
}

std::function<void()> flushed_later() noexcept {
  std::vector<Buf> staging;
  std::vector<Dead> dead;
  {
    std::lock_guard lock{g_lock};
    staging.swap(g_doneStaging);
    dead.swap(g_doneDead);
  }
  return [staging = std::move(staging), dead = std::move(dead)]() mutable {
    const Dev& d = device();
    for (Buf& b : staging)
      destroy(d, b);
    for (Dead& x : dead) {
      if (x.draw != VK_NULL_HANDLE)
        vkDestroyImageView(d.dev, x.draw, nullptr);
      destroy(d, x.img);
    }
  };
}

bool target_of(const void* texture, TargetImage& out) noexcept {
  const Dev& d = device();
  std::lock_guard lock{g_lock};
  const auto it = g_textures.find(texture);
  if (it == g_textures.end() || !it->second.target || d.dev == VK_NULL_HANDLE)
    return false;
  Mirror& m = it->second;
  if (m.draw == VK_NULL_HANDLE) {
    VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    v.image = m.img.i, v.viewType = VK_IMAGE_VIEW_TYPE_2D, v.format = m.format;
    v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(d.dev, &v, nullptr, &m.draw) != VK_SUCCESS) {
      m.draw = VK_NULL_HANDLE;
      return false;
    }
  }
  out = {m.img.i, m.draw, m.format, m.w, m.h, m.layout};
  return true;
}

void written(const void* texture, VkImageLayout now) noexcept {
  std::lock_guard lock{g_lock};
  const auto it = g_textures.find(texture);
  if (it == g_textures.end())
    return;
  it->second.layout = now;
  it->second.ready = true;
}

uint64_t view_of(const void* sampleView) noexcept {
  std::lock_guard lock{g_lock};
  const auto v = g_views.find(sampleView);
  if (v == g_views.end())
    return 0;
  const auto t = g_textures.find(v->second);
  return t != g_textures.end() && t->second.ready && t->second.layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
             ? reinterpret_cast<uint64_t>(t->second.img.v)
             : 0;
}

bool copy_region(VkCommandBuffer cb, const void* src, uint32_t srcMip, int32_t sx, int32_t sy, const void* dst, uint32_t dstMip, int32_t dx,
                 int32_t dy, uint32_t w, uint32_t h) noexcept {
  std::lock_guard lock{g_lock};
  const auto a = g_textures.find(src), b = g_textures.find(dst);
  if (a == g_textures.end() || b == g_textures.end() || a == b || !a->second.ready || srcMip >= a->second.mips || dstMip >= b->second.mips)
    return false;
  Mirror &ms = a->second, &md = b->second;
  to_layout(cb, ms, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  to_layout(cb, md, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  VkImageCopy c{};
  c.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, srcMip, 0, 1}, c.srcOffset = {sx, sy, 0};
  c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, dstMip, 0, 1}, c.dstOffset = {dx, dy, 0};
  c.extent = {w, h, 1};
  vkCmdCopyImage(cb, ms.img.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, md.img.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
  to_layout(cb, ms, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  to_layout(cb, md, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  md.ready = true;
  return true;
}

Counts totals() noexcept {  // (lost-1: the counters alone, no walk over the textures)
  std::lock_guard lock{g_lock};
  return g_counts;
}
Counts counts() noexcept {
  std::lock_guard lock{g_lock};
  Counts c = g_counts;
  c.ready = 0;
  for (const auto& [t, m] : g_textures)
    c.ready += m.ready;
  return c;
}
}  // namespace aurora::vk::tex
