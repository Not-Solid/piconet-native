#pragma once
#include <functional>
// THE GAME's TEXTURES ON THE VULKAN BACKEND (render1-vk5, group G; AURORA_BACKEND=vk). Every texture the renderer makes
// (gfx/texture.cpp: static, dynamic, render and conversion targets) has a Vulkan image beside it, named by its Dawn texture; every
// sampler (gfx sampler_ref) a VkSampler; every texture group (gfx bind_group_ref: 8 x (view, sampler)) is kept as what it binds.
// Uploads (gfx/recording.cpp) are copied at once into a staging buffer, tagged with the packet's frame, and recorded at that frame's
// encode in order (flush), so a draw sees the texels its frame uploaded. One mechanism for every texture of the GX path and the
// route; the engine's pool arrays (fzr/pool.cpp) and the GPU-written targets (EFB copies, group I) come next.
// Off (no AURORA_BACKEND=vk): the callers do not call in.
#include "device.hpp"

#include <cstdint>

namespace gpu {
struct SamplerDescriptor;
struct BindGroupDescriptor;
}

namespace aurora::vk {
// (any thread) the Vulkan format of a WebGPU one (gpu::TextureFormat's value); UNDEFINED where the backend has none
VkFormat format_of_wgpu(uint32_t wgpuFormat) noexcept;
bool has_stencil(VkFormat f) noexcept;
}  // namespace aurora::vk

namespace aurora::vk::tex {
// The block of a format, as gfx::format_info gives it: texels a block across and down, bytes a block
struct Block {
  uint8_t w = 1, h = 1, bytes = 4;
};
// (any thread) a texture made: `texture` its Dawn texture (the name), `view` its sample view; `swizzle` 0 none, 1 R as RGBA (I4, I8,
// R8), 2 R as RGB and G as A (IA4, IA8, RG8): gfx/texture.cpp setup_swizzle's; `target`: drawn into (render / conversion targets)
void made(const void* texture, const void* view, uint32_t wgpuFormat, Block block, uint32_t w, uint32_t h, uint32_t mips,
          uint8_t swizzle, bool target) noexcept;
void gone(const void* texture) noexcept;  // (~TextureRef: its image let go at the next flush)
// (any thread) a sampler made (gfx sampler_ref, its descriptor)
void sampler(const void* sampler, const gpu::SamplerDescriptor& d) noexcept;
// (any thread) a bind group made (gfx bind_group_ref): kept when it is a texture group (8 entries: binding = the GX map, its view and sampler)
void group(uint64_t id, const gpu::BindGroupDescriptor& d) noexcept;
// (any thread) texels for `texture`'s `mip` at (x, y), w x h texels (whole blocks), from `data` (`pitch` bytes a row of blocks,
// `rows` rows of blocks), for the packet frame `frame`: copied now
void upload(uint64_t frame, const void* texture, uint32_t mip, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t* data,
            uint32_t pitch, uint32_t rows) noexcept;
// (the render worker) every upload of frames <= `frame` recorded into `cb` in order, each image left SHADER_READ_ONLY_OPTIMAL; the
// images of gone textures let go (call before cb's first draw; the caller submits cb)
void flush(uint64_t frame, VkCommandBuffer cb) noexcept;
// (render1-vk13) right after flush(): what the flushed uploads' staging and the gone textures hold, taken out; the returned fn lets
// them go (run once cb's frame is done: vk::retire)
std::function<void()> flushed_later() noexcept;
bool waiting(uint64_t frame) noexcept;  // (an upload of a frame <= `frame` not flushed yet, or an image to let go)
// (the render worker; render1-vk4's group I) a target texture's image for a draw into it: `drawView` its identity view of mip 0,
// `layout` the layout it is in now (every mip). False: not a texture made as a target, or none the backend has
struct TargetImage {
  VkImage image = VK_NULL_HANDLE;
  VkImageView drawView = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  uint32_t w = 0, h = 0;
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
};
bool target_of(const void* texture, TargetImage& out) noexcept;
// (the render worker) `texture` was drawn into and is left in `now` (every mip): sampled from then on (maps gives its view once
// `now` is SHADER_READ_ONLY_OPTIMAL)
void written(const void* texture, VkImageLayout now) noexcept;
// (render1-vk7) (any thread) the VkSampler of a sampler descriptor, made at its first ask and kept by its content (our own
// handle: no Dawn object named); null: no device
VkSampler sampler_for(const gpu::SamplerDescriptor& d) noexcept;
// (render1-vk7) (any thread) the view mapping a texture's image was made with (its GX swizzle); identity when unknown
VkComponentMapping mapping_of(const void* texture) noexcept;
// (render1-vk7) (the render worker) every mip of `texture`'s image copied into layer `layer` of `dst` (in TRANSFER_DST_OPTIMAL);
// the source left SHADER_READ_ONLY_OPTIMAL. False: no image (not drawn: the layer keeps what it had)
bool copy_layer(VkCommandBuffer cb, const void* texture, VkImage dst, uint32_t layer) noexcept;
// (render1-vk10) (any thread) the image view of the texture whose Dawn SAMPLE view is `sampleView`, once it holds texels and is
// sampled (a sets.hpp handle); 0 before (the stand-in)
uint64_t view_of(const void* sampleView) noexcept;
// (render1-vk10, the render worker) a frame's TextureCopy op: a w x h region of `src`'s mip at (sx, sy) into `dst`'s at (dx, dy); both
// left sampled. False: either not in the mirror, or the source holds no texels yet
bool copy_region(VkCommandBuffer cb, const void* src, uint32_t srcMip, int32_t sx, int32_t sy, const void* dst, uint32_t dstMip, int32_t dx,
                 int32_t dy, uint32_t w, uint32_t h) noexcept;
// counts for the replay's line
struct Counts {
  uint64_t textures = 0, ready = 0, samplers = 0, groups = 0, uploads = 0, uploadBytes = 0, skipped = 0;
};
Counts counts() noexcept;
// (lost-1) the counters alone (`ready` 0: not walked), cheap enough for every frame: what a frame made, at a failed submit
Counts totals() noexcept;
}  // namespace aurora::vk::tex
