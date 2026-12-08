#pragma once
// The post / scene passes on Vulkan (render1-vk4, owner 11-25 "drop Dawn; draw through Vulkan directly"; AURORA_BACKEND=vk): the
// part every such pass shares, on render1-vk2's device and core resource API (lib/vk/device.hpp). A pass takes images and writes
// an image, recorded into a command buffer it is given; it owns only its own images (its in-between pictures), its numbers'
// buffers and its pipelines. Nothing here reads Dawn.
//
//  - fullscreen(): a full-screen triangle's pipeline as the renderer makes every pipeline: whole (gpu-1 piece 3: no libraries),
//    on the pass's own pipeline layout. Its blend, write mask and sample count are its own, static (gpu-1 piece 1); the core states
//    are data at the draw: begin_draw sets them (no depth); a pass that blends by a constant sets the constant after
//    (set_blend_constant).
//  - Use: an input or output image as the caller has it (its layout before and after the pass: the pass moves it to what it
//    needs and back).
#include "../vk/device.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace aurora::vkpost {
using Device = vk::Dev;

// The pipeline cache the passes' pipelines go through (null: none)
void set_pipeline_cache(VkPipelineCache cache) noexcept;

// The full-screen triangle's vertex stage (every pass's): 3 vertices, no input; gl_FragCoord is the target's pixel
extern const char* const FullscreenVS;
// (amd-3, gpu-1 piece 1) `blend`: the pass's blend, static (null: off, every colour written); `samples`: the target's, static
VkPipeline fullscreen(const Device& d, const char* name, const std::string& fragment, VkPipelineLayout layout, VkFormat format,
                      const VkPipelineColorBlendAttachmentState* blend = nullptr, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT) noexcept;
// The same with a vertex stage of its own (GLSL; no vertex input: a stage reads its vertices from a buffer)
VkPipeline graphics(const Device& d, const char* name, const std::string& vertex, const std::string& fragment, VkPipelineLayout layout,
                    VkFormat format, const VkPipelineColorBlendAttachmentState* blend = nullptr,
                    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT) noexcept;
// A pass's pipeline destroyed, the device done with it
void destroy_pipeline(const Device& d, VkPipeline p) noexcept;
VkPipeline compute(const Device& d, const char* name, const std::string& glsl, VkPipelineLayout layout) noexcept;
// A set layout of `types` at bindings 0, 1, ... for `stages`, and a pipeline layout of `sets` with `push` bytes of push constants
VkDescriptorSetLayout set_layout(const Device& d, std::initializer_list<VkDescriptorType> types, VkShaderStageFlags stages) noexcept;
VkPipelineLayout pipeline_layout(const Device& d, std::initializer_list<VkDescriptorSetLayout> sets, uint32_t push,
                                 VkShaderStageFlags stages) noexcept;

struct Use {
  VkImage image = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;  // (a depth image's: its depth aspect alone)
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;  // as the caller has it, before and after the pass
  VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
  VkFormat format = VK_FORMAT_UNDEFINED;
  uint32_t width = 0, height = 0;
  VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
};
// An input to READ_ONLY_OPTIMAL for a pass's shaders, and back (`back`) to the caller's layout after
void to_read(VkCommandBuffer cb, const Use& u, bool back) noexcept;
// (render1-vk79, D5) several at once, in one barrier (null or image-less ones left out; at most 4)
void to_read(VkCommandBuffer cb, std::initializer_list<const Use*> uses, bool back) noexcept;
// Every shader write so far seen by every later shader read and write (a pass's own steps)
void shader_barrier(VkCommandBuffer cb) noexcept;
// A pass's draw into `target` (in COLOR_ATTACHMENT_OPTIMAL; its contents loaded and kept): begin, every state (the whole as
// viewport and scissor), the pipeline (made for the target's samples). `resolve` (optional): an MSAA target's single-sampled picture,
// made again from it at the end (in COLOR_ATTACHMENT_OPTIMAL too)
void begin_draw(const Device& d, VkCommandBuffer cb, const Use& target, VkPipeline pipeline, const Use* resolve = nullptr) noexcept;
// The draw's blend constant, after begin_draw (gpu-1 piece 1: its blend is its pipeline's, static: fullscreen's `blend`)
void set_blend_constant(VkCommandBuffer cb, const float constant[4]) noexcept;
void end_draw(VkCommandBuffer cb) noexcept;
// A copy of `from` (an MSAA one resolved) into `to` (single-sampled, the same size and format), left in READ_ONLY_OPTIMAL; `from`
// back in its own layout
void take(VkCommandBuffer cb, const Use& from, VkImage to) noexcept;

// ---- (render1-vk11) A PASS's INPUTS ARE PUSHED AT EACH DRAW OR DISPATCH: one mechanism for every pass (copies, motion blur,
// scene load, G-buffer view, overlay pictures, colour filter). Nothing is kept by a view's handle, so a view let go and made
// again with the same handle never meets an old set. With VK_KHR_push_descriptor (Dev::pushDescriptor): vkCmdPushDescriptorSetKHR,
// nothing allocated. Without it: a set written afresh at each call from post_vk's own pools (two, taken in turn: when one is full
// the device is waited for and the other started again; TEMPORARY until the frame has a retire list).
struct Bind {
  VkDescriptorType type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  VkSampler sampler = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkImageLayout layout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceSize offset = 0, range = VK_WHOLE_SIZE;
};
// a sampled image with its sampler; an image alone (SAMPLED_IMAGE); a storage image (in GENERAL); a storage buffer's range
inline Bind sampled(VkImageView v, VkSampler s, VkImageLayout l = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL) noexcept {
  return {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, s, v, l};
}
inline Bind image(VkImageView v, VkImageLayout l = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL) noexcept {
  return {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_NULL_HANDLE, v, l};
}
inline Bind storage_image(VkImageView v) noexcept { return {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_NULL_HANDLE, v, VK_IMAGE_LAYOUT_GENERAL}; }
inline Bind storage_buffer(VkBuffer b, VkDeviceSize offset, VkDeviceSize range) noexcept {
  return {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED, b, offset, range};
}
// A set layout of `types` at bindings 0, 1, ... whose contents push_set gives (no dynamic buffers; one such set a pipeline layout)
VkDescriptorSetLayout push_layout(const Device& d, std::initializer_list<VkDescriptorType> types, VkShaderStageFlags stages) noexcept;
// `binds` (binding i = binds[i], of the layout's types) as set `set` of `layout` for the pipelines bound at `point`. `setLayout`:
// push_layout's. The render worker. False: nothing bound (no room in the fallback's pool)
bool push_set(const Device& d, VkCommandBuffer cb, VkPipelineBindPoint point, VkPipelineLayout layout, uint32_t set,
              VkDescriptorSetLayout setLayout, std::initializer_list<Bind> binds) noexcept;
} // namespace aurora::vkpost
