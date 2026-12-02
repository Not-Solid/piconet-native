// The post / scene passes' shared Vulkan part (post_vk.hpp), on render1-vk2's API.
#include "post_vk.hpp"
#include "../vk/vk.hpp"  // (amd-0731: vk_try's nolib)

#include <array>
#include <cstdio>
#include <map>
#include <mutex>

namespace aurora::vkpost {
namespace {
VkPipelineCache s_cache = VK_NULL_HANDLE;
std::mutex s_libsLock;
std::map<VkPipeline, std::array<VkPipeline, 4>> s_libs;  // (each full-screen pipeline's libraries)
}

void destroy_pipeline(const Device& d, VkPipeline p) noexcept {
  if (p == VK_NULL_HANDLE)
    return;
  vk::vkDestroyPipeline(d.dev, p, nullptr);
  const std::lock_guard lock{s_libsLock};
  if (const auto it = s_libs.find(p); it != s_libs.end()) {
    for (VkPipeline l : it->second)
      vk::vkDestroyPipeline(d.dev, l, nullptr);
    s_libs.erase(it);
  }
}

void set_pipeline_cache(VkPipelineCache cache) noexcept { s_cache = cache; }

const char* const FullscreenVS = R"(#version 460
void main() {
  gl_Position = vec4(float(gl_VertexIndex & 1) * 4.0 - 1.0, float(gl_VertexIndex >> 1) * 4.0 - 1.0, 0.0, 1.0);
}
)";

VkPipeline graphics(const Device& d, const char* name, const std::string& vertex, const std::string& fragment, VkPipelineLayout layout,
                    VkFormat format, const VkPipelineColorBlendAttachmentState* blend) noexcept {
  std::string error;
  const auto vsWords = vk::spirv_of(vertex, vk::Stage::Vertex, error);
  if (vsWords.empty()) {
    std::fprintf(stderr, "aurora: vk post: %s: its vertex stage not compiled:\n%s\n", name, error.c_str());
    return VK_NULL_HANDLE;
  }
  const auto fsWords = vk::spirv_of(fragment, vk::Stage::Fragment, error);
  if (fsWords.empty()) {
    std::fprintf(stderr, "aurora: vk post: %s: GLSL not compiled:\n%s\n", name, error.c_str());
    return VK_NULL_HANDLE;
  }
  const VkShaderModule vs = vk::module_of(d, vsWords), fs = vk::module_of(d, fsWords);
  vk::Formats formats;
  formats.count = 1, formats.color[0] = format, formats.depth = VK_FORMAT_UNDEFINED;
  if (d.whole) {  // (amd-0731 nolib; amd-3 Dev::whole: one whole pipeline, no libraries)
    const VkPipeline whole = vk::monolithic(d, s_cache, vs, fs, layout, formats, nullptr, d.blendDyn ? nullptr : blend);
    vk::vkDestroyShaderModule(d.dev, vs, nullptr);
    vk::vkDestroyShaderModule(d.dev, fs, nullptr);
    return whole;
  }
  const VkPipeline libs[4] = {
      vk::library(d, s_cache, VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true, formats, layout),
      vk::library(d, s_cache, VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, vs, true, formats, layout),
      vk::library(d, s_cache, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, fs, true, formats, layout),
      vk::library(d, s_cache, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true, formats, layout)};
  const VkPipeline out = vk::link(d, s_cache, libs, true, layout);
  {
    // (a linked pipeline needs its libraries for its whole life: they go with it, destroy_pipeline)
    const std::lock_guard lock{s_libsLock};
    s_libs[out] = {libs[0], libs[1], libs[2], libs[3]};
  }
  vk::vkDestroyShaderModule(d.dev, vs, nullptr);
  vk::vkDestroyShaderModule(d.dev, fs, nullptr);
  return out;
}

VkPipeline fullscreen(const Device& d, const char* name, const std::string& fragment, VkPipelineLayout layout, VkFormat format,
                      const VkPipelineColorBlendAttachmentState* blend) noexcept {
  return graphics(d, name, FullscreenVS, fragment, layout, format, blend);
}

VkPipeline compute(const Device& d, const char* name, const std::string& glsl, VkPipelineLayout layout) noexcept {
  std::string error;
  const auto words = vk::spirv_of(glsl, vk::Stage::Compute, error);
  if (words.empty()) {
    std::fprintf(stderr, "aurora: vk post: %s: GLSL not compiled:\n%s\n", name, error.c_str());
    return VK_NULL_HANDLE;
  }
  const VkShaderModule m = vk::module_of(d, words);
  const VkPipeline p = vk::compute_pipeline(d, s_cache, m, layout);
  vk::vkDestroyShaderModule(d.dev, m, nullptr);
  return p;
}

VkDescriptorSetLayout set_layout(const Device& d, std::initializer_list<VkDescriptorType> types, VkShaderStageFlags stages) noexcept {
  std::vector<VkDescriptorSetLayoutBinding> b;
  for (VkDescriptorType t : types)
    b.push_back({static_cast<uint32_t>(b.size()), t, 1, stages, nullptr});
  VkDescriptorSetLayoutCreateInfo c{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  c.bindingCount = static_cast<uint32_t>(b.size()), c.pBindings = b.data();
  VkDescriptorSetLayout l = VK_NULL_HANDLE;
  vk::vkCreateDescriptorSetLayout(d.dev, &c, nullptr, &l);
  return l;
}
VkPipelineLayout pipeline_layout(const Device& d, std::initializer_list<VkDescriptorSetLayout> sets, uint32_t push,
                                 VkShaderStageFlags stages) noexcept {
  const std::vector<VkDescriptorSetLayout> s(sets);
  const VkPushConstantRange pc{stages, 0, push};
  VkPipelineLayoutCreateInfo c{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  c.setLayoutCount = static_cast<uint32_t>(s.size()), c.pSetLayouts = s.data();
  c.pushConstantRangeCount = push > 0 ? 1 : 0, c.pPushConstantRanges = &pc;
  VkPipelineLayout l = VK_NULL_HANDLE;
  vk::vkCreatePipelineLayout(d.dev, &c, nullptr, &l);
  return l;
}

void to_read(VkCommandBuffer cb, const Use& u, bool back) noexcept {
  if (u.image == VK_NULL_HANDLE || u.layout == VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL)
    return;
  if (back)
    vk::barrier(cb, u.image, u.aspect, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL, u.layout);
  else
    vk::barrier(cb, u.image, u.aspect, u.layout, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
}

void shader_barrier(VkCommandBuffer cb) noexcept {
  VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
  b.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
  b.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT;
  b.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
  b.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
  VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  di.memoryBarrierCount = 1, di.pMemoryBarriers = &b;
  vk::vkCmdPipelineBarrier2(cb, &di);
}

void begin_draw(const Device& d, VkCommandBuffer cb, const Use& target, VkPipeline pipeline, const Use* resolve) noexcept {
  VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  a.imageView = target.view, a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  if (resolve != nullptr && resolve->view != VK_NULL_HANDLE && target.samples != VK_SAMPLE_COUNT_1_BIT) {
    a.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
    a.resolveImageView = resolve->view, a.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  }
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, {target.width, target.height}}, ri.layerCount = 1;
  ri.colorAttachmentCount = 1, ri.pColorAttachments = &a;
  vk::vkCmdBeginRendering(cb, &ri);
  vk::set_state(d, cb, target.width, target.height);
  if (target.samples != VK_SAMPLE_COUNT_1_BIT && d.eds3.extendedDynamicState3RasterizationSamples)
    vk::vkCmdSetRasterizationSamplesEXT(cb, target.samples);  // ((amd-0731) the sample mask is static: all ones)
  vk::vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
}

void set_blend(const Device& d, VkCommandBuffer cb, VkBlendFactor src, VkBlendFactor dst, const float constant[4]) noexcept {
  const VkBool32 on = VK_TRUE;
  if (d.blendDyn && d.eds3.extendedDynamicState3ColorBlendEnable)  // ((amd-3) level 2: the pipeline's own: graphics' `blend`)
    vk::vkCmdSetColorBlendEnableEXT(cb, 0, 1, &on);
  if (d.blendDyn && d.eds3.extendedDynamicState3ColorBlendEquation) {
    const VkColorBlendEquationEXT eq{src, dst, VK_BLEND_OP_ADD, src, dst, VK_BLEND_OP_ADD};
    vk::vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
  }
  vk::vkCmdSetBlendConstants(cb, constant);
}

void end_draw(VkCommandBuffer cb) noexcept { vk::vkCmdEndRendering(cb); }

void take(VkCommandBuffer cb, const Use& from, VkImage to) noexcept {
  // (render1-vk79, D5: each side's two changes in one barrier)
  const vk::Move in[2] = {{from.image, VK_IMAGE_ASPECT_COLOR_BIT, from.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL},
                          {to, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL}};
  vk::barriers(cb, in, 2);
  if (from.samples != VK_SAMPLE_COUNT_1_BIT) {
    VkImageResolve r{};
    r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.extent = {from.width, from.height, 1};
    vk::vkCmdResolveImage(cb, from.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
  } else {
    VkImageCopy r{};
    r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.extent = {from.width, from.height, 1};
    vk::vkCmdCopyImage(cb, from.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
  }
  const vk::Move out[2] = {{to, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL},
                           {from.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, from.layout}};
  vk::barriers(cb, out, 2);
}
void to_read(VkCommandBuffer cb, std::initializer_list<const Use*> uses, bool back) noexcept {
  vk::Move m[4];
  uint32_t n = 0;
  for (const Use* u : uses)
    if (u != nullptr && u->image != VK_NULL_HANDLE && u->layout != VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL && n < 4)
      m[n++] = back ? vk::Move{u->image, u->aspect, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL, u->layout}
                    : vk::Move{u->image, u->aspect, u->layout, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
  vk::barriers(cb, m, n);
}

VkDescriptorSetLayout push_layout(const Device& d, std::initializer_list<VkDescriptorType> types, VkShaderStageFlags stages) noexcept {
  std::vector<VkDescriptorSetLayoutBinding> b;
  for (VkDescriptorType t : types)
    b.push_back({static_cast<uint32_t>(b.size()), t, 1, stages, nullptr});
  VkDescriptorSetLayoutCreateInfo c{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  c.flags = d.pushDescriptor ? VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR : 0;
  c.bindingCount = static_cast<uint32_t>(b.size()), c.pBindings = b.data();
  VkDescriptorSetLayout l = VK_NULL_HANDLE;
  vk::vkCreateDescriptorSetLayout(d.dev, &c, nullptr, &l);
  return l;
}

namespace {
// (no VK_KHR_push_descriptor) the fallback's two pools, taken in turn
struct Fallback {
  VkDescriptorPool pools[2]{};
  uint32_t at = 0;
};
Fallback s_fallback;
constexpr uint32_t FallbackSets = 1024, FallbackEach = 4096;

VkDescriptorSet fallback_set(const Device& d, VkDescriptorSetLayout setLayout) {
  Fallback& f = s_fallback;
  if (f.pools[0] == VK_NULL_HANDLE) {
    constexpr VkDescriptorType types[5] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                                           VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER};
    VkDescriptorPoolSize sizes[5];
    for (int i = 0; i < 5; ++i)
      sizes[i] = {types[i], FallbackEach};
    VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pc.maxSets = FallbackSets, pc.poolSizeCount = 5, pc.pPoolSizes = sizes;
    for (VkDescriptorPool& p : f.pools)
      vk::vkCreateDescriptorPool(d.dev, &pc, nullptr, &p);
    std::fprintf(stderr, "aurora: vk passes: no push descriptors on this device: each pass's inputs written into sets of their own\n");
  }
  for (int attempt = 0; attempt < 2; ++attempt) {
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = f.pools[f.at], ai.descriptorSetCount = 1, ai.pSetLayouts = &setLayout;
    if (ai.descriptorPool != VK_NULL_HANDLE && vk::vkAllocateDescriptorSets(d.dev, &ai, &set) == VK_SUCCESS)
      return set;
    // full: the other pool's sets were in command buffers already submitted; done once the device is idle
    vk::device_wait_idle(d);
    f.at ^= 1u;
    if (f.pools[f.at] != VK_NULL_HANDLE)
      vk::vkResetDescriptorPool(d.dev, f.pools[f.at], 0);
  }
  return VK_NULL_HANDLE;
}
}  // namespace

bool push_set(const Device& d, VkCommandBuffer cb, VkPipelineBindPoint point, VkPipelineLayout layout, uint32_t set,
              VkDescriptorSetLayout setLayout, std::initializer_list<Bind> binds) noexcept {
  constexpr size_t Most = 8;
  if (binds.size() > Most)
    return false;
  VkDescriptorImageInfo ii[Most];
  VkDescriptorBufferInfo bi[Most];
  VkWriteDescriptorSet w[Most];
  uint32_t n = 0;
  for (const Bind& b : binds) {
    w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w[n].dstBinding = n, w[n].descriptorCount = 1, w[n].descriptorType = b.type;
    if (b.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || b.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
      bi[n] = {b.buffer, b.offset, b.range};
      w[n].pBufferInfo = &bi[n];
    } else {
      ii[n] = {b.sampler, b.view, b.layout};
      w[n].pImageInfo = &ii[n];
    }
    ++n;
  }
  if (d.pushDescriptor) {
    vk::vkCmdPushDescriptorSetKHR(cb, point, layout, set, n, w);
    return true;
  }
  const VkDescriptorSet s = fallback_set(d, setLayout);
  if (s == VK_NULL_HANDLE)
    return false;
  for (uint32_t i = 0; i < n; ++i)
    w[i].dstSet = s;
  vk::vkUpdateDescriptorSets(d.dev, n, w, 0, nullptr);
  vk::vkCmdBindDescriptorSets(cb, point, layout, set, 1, &s, 0, nullptr);
  return true;
}
} // namespace aurora::vkpost
