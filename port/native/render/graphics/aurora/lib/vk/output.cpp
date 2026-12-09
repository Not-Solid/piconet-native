// render1-vk3: the output pass on Vulkan (output.hpp says what and why).
#include "output.hpp"
#include "present_fns.hpp"

#include "../gx/post_vk.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>


namespace aurora::vk::output {
namespace {
using swapchain::fns;

constexpr float ScrgbWhiteNits = 80.f;  // (hdr.cpp's numbers: the same picture)

// The full-screen triangle; uv 0..1 over the viewport (the rect)
constexpr const char* VertexSource = R"(#version 460
layout(location = 0) out vec2 uv;
void main() {
  vec2 q = vec2(float(gl_VertexIndex & 1) * 2.0, float(gl_VertexIndex >> 1) * 2.0);
  uv = q;
  gl_Position = vec4(q * 2.0 - 1.0, 0.0, 1.0);
}
)";
// the present blit: the picture's values as they are
constexpr const char* PictureSource = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2D src;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;
void main() { colour = vec4(texture(src, uv).rgb, 1.0); }
)";
// THE PQ ENCODE PASS (webgpu/hdr.cpp fs_pq, the same numbers): n = (scale, room, paper / 10000, 0)
constexpr const char* PqSource = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform Numbers { vec4 n; } p;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;
vec3 linear_of(vec3 c) { return mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, lessThanEqual(c, vec3(0.04045))); }
void main() {
  vec3 c = linear_of(max(texelFetch(src, min(ivec2(gl_FragCoord.xy), textureSize(src, 0) - 1), 0).rgb, vec3(0.0)));  // (amd-6: inside)
  float m = max(c.r, max(c.g, c.b));
  if (m > 1.0) {
    float over = p.n.y - 1.0;
    c *= (1.0 + over * (1.0 - exp(-(m - 1.0) / over))) / m;
  }
  vec3 wide = vec3(dot(c, vec3(0.6274040, 0.3292820, 0.0433136)), dot(c, vec3(0.0690970, 0.9195400, 0.0113612)),
                   dot(c, vec3(0.0163916, 0.0880132, 0.8955950)));
  vec3 y = pow(clamp(wide * p.n.z, vec3(0.0), vec3(1.0)), vec3(0.1593017578125));
  colour = vec4(pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375)), 1.0);
}
)";

VkDevice g_device = VK_NULL_HANDLE;
VkShaderModule g_vs = VK_NULL_HANDLE, g_fsPicture = VK_NULL_HANDLE, g_fsPq = VK_NULL_HANDLE;
VkDescriptorSetLayout g_setLayout = VK_NULL_HANDLE;
VkPipelineLayout g_layout = VK_NULL_HANDLE;
VkSampler g_linear = VK_NULL_HANDLE, g_nearest = VK_NULL_HANDLE;
struct Pipe {
  bool pq;
  VkFormat format;
  VkPipeline pipeline;
};
std::vector<Pipe> g_pipes;
Img g_float{};  // HDR10's float picture (the swap chain's size)
VkExtent2D g_floatExtent{};
constexpr VkFormat FloatFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

VkShaderModule shader(const char* glsl, bool vertex, const char* name) {
  std::string error;
  const std::vector<uint32_t> words = spirv_of(glsl, vertex ? Stage::Vertex : Stage::Fragment, error);
  if (words.empty()) {
    std::fprintf(stderr, "[vk-output] %s: GLSL not compiled: %s\n", name, error.c_str());
    return VK_NULL_HANDLE;
  }
  return module_of(swapchain::device(), words);
}

VkPipeline pipeline_for(bool pq, VkFormat format) {
  for (const auto& p : g_pipes)
    if (p.pq == pq && p.format == format)
      return p.pipeline;
  const VkPipelineShaderStageCreateInfo stages[2] = {
      {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, g_vs, "main", nullptr},
      {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, pq ? g_fsPq : g_fsPicture, "main", nullptr}};
  const VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1, vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL, rs.cullMode = VK_CULL_MODE_NONE, rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, rs.lineWidth = 1.f;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;  // (no sample mask: all ones; no coverage)
  // (amd-0731, THE STATIC STATE RULE of vk_core.inl States) blend off with ONE/ZERO/ADD, every colour written, logic op off and COPY
  VkPipelineColorBlendAttachmentState att{};
  att.blendEnable = VK_FALSE;
  att.srcColorBlendFactor = VK_BLEND_FACTOR_ONE, att.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO, att.colorBlendOp = VK_BLEND_OP_ADD;
  att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, att.alphaBlendOp = VK_BLEND_OP_ADD;
  att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cb.logicOpEnable = VK_FALSE, cb.logicOp = VK_LOGIC_OP_COPY;
  cb.attachmentCount = 1, cb.pAttachments = &att;
  const VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  ds.dynamicStateCount = 2, ds.pDynamicStates = dyn;
  VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
  ri.colorAttachmentCount = 1, ri.pColorAttachmentFormats = &format;
  VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri};
  info.stageCount = 2, info.pStages = stages, info.pVertexInputState = &vi, info.pInputAssemblyState = &ia;
  info.pViewportState = &vp, info.pRasterizationState = &rs, info.pMultisampleState = &ms, info.pColorBlendState = &cb;
  info.pDynamicState = &ds, info.layout = g_layout;
  VkPipeline p = VK_NULL_HANDLE;
  const VkResult r = vkCreateGraphicsPipelines(g_device, VK_NULL_HANDLE, 1, &info, nullptr, &p);
  if (r != VK_SUCCESS)
    std::fprintf(stderr, "[vk-output] the %s pipeline could not be made: %d\n", pq ? "PQ encode" : "present blit", static_cast<int>(r));
  g_pipes.push_back({pq, format, p});
  return p;
}

// (render1-vk14) the picture pushed at each draw through post_vk's one mechanism for a pass's inputs (vkpost::push_set: push
// descriptors, or without them a set written afresh from post_vk's pools): nothing kept by a view's handle
void bind_source(VkCommandBuffer cmd, VkImageView src, VkSampler sampler) {
  (void)vkpost::push_set(swapchain::device(), cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, g_setLayout,
                         {vkpost::sampled(src, sampler, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)});
}

void begin_rendering(VkCommandBuffer cmd, VkImageView view, VkExtent2D extent, bool clear) {
  VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  att.imageView = view;
  att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  att.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  att.clearValue.color = {{0.f, 0.f, 0.f, 1.f}};
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, extent};
  ri.layerCount = 1;
  ri.colorAttachmentCount = 1;
  ri.pColorAttachments = &att;
  vkCmdBeginRendering(cmd, &ri);
}
} // namespace


VkImageMemoryBarrier2 image_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 srcStage,
                                    VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
  VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
  b.srcStageMask = srcStage, b.srcAccessMask = srcAccess, b.dstStageMask = dstStage, b.dstAccessMask = dstAccess;
  b.oldLayout = from, b.newLayout = to;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  return b;
}
void barriers(VkCommandBuffer cmd, std::initializer_list<const VkImageMemoryBarrier2*> list) {
  VkImageMemoryBarrier2 b[4];
  uint32_t n = 0;
  for (const VkImageMemoryBarrier2* x : list)
    if (x != nullptr && n < 4)
      b[n++] = *x;
  if (n == 0)
    return;
  VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  d.imageMemoryBarrierCount = n, d.pImageMemoryBarriers = b;
  vkCmdPipelineBarrier2(cmd, &d);
}
void barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 srcStage,
             VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
  const VkImageMemoryBarrier2 b = image_barrier(image, from, to, srcStage, srcAccess, dstStage, dstAccess);
  barriers(cmd, {&b});
}

bool start() {
  g_device = swapchain::device().dev;
  g_vs = shader(VertexSource, true, "output vertex");
  g_fsPicture = shader(PictureSource, false, "present blit");
  g_fsPq = shader(PqSource, false, "PQ encode");
  if (g_vs == VK_NULL_HANDLE || g_fsPicture == VK_NULL_HANDLE || g_fsPq == VK_NULL_HANDLE)
    return false;
  g_setLayout = vkpost::push_layout(swapchain::device(), {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}, VK_SHADER_STAGE_FRAGMENT_BIT);
  const VkPushConstantRange pc{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
  VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pl.setLayoutCount = 1, pl.pSetLayouts = &g_setLayout, pl.pushConstantRangeCount = 1, pl.pPushConstantRanges = &pc;
  vkCreatePipelineLayout(g_device, &pl, nullptr, &g_layout);
  for (const bool lin : {true, false}) {
    VkSamplerCreateInfo sc{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sc.magFilter = sc.minFilter = lin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(g_device, &sc, nullptr, lin ? &g_linear : &g_nearest);
  }
  return true;
}

Target begin(VkCommandBuffer cmd, const swapchain::Frame& frame, const VkImageMemoryBarrier2* also) {
  Target t;
  if (frame.hdr10) {
    if (g_float.i == VK_NULL_HANDLE || g_floatExtent.width != frame.extent.width || g_floatExtent.height != frame.extent.height) {
      // (a new size comes only after the swap chain's re-creation, which waited for the device)
      if (g_float.i != VK_NULL_HANDLE)
        destroy(swapchain::device(), g_float);
      g_float = image(swapchain::device(), FloatFormat, frame.extent.width, frame.extent.height,
                      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                      VK_IMAGE_ASPECT_COLOR_BIT);
      g_floatExtent = frame.extent;
    }
    t = {g_float.i, g_float.v, FloatFormat, g_floatExtent};
    // (last frame's PQ pass read it: that read done before it is drawn again)
    const VkImageMemoryBarrier2 b = image_barrier(t.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                                  VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                                  VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    barriers(cmd, {&b, also});
  } else {
    t = {frame.image, frame.view, frame.format, frame.extent};
    // (the acquire's semaphore is waited at COLOR_ATTACHMENT_OUTPUT: the layout change after it)
    const VkImageMemoryBarrier2 b = image_barrier(t.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                                  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                                                  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    barriers(cmd, {&b, also});
  }
  return t;
}

void draw_picture(VkCommandBuffer cmd, const Target& t, VkImageView src, VkRect2D rect, bool linear) {
  const bool whole = rect.offset.x == 0 && rect.offset.y == 0 && rect.extent.width == t.extent.width && rect.extent.height == t.extent.height;
  begin_rendering(cmd, t.view, t.extent, !whole);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_for(false, t.format));
  bind_source(cmd, src, linear ? g_linear : g_nearest);
  const VkViewport vp{static_cast<float>(rect.offset.x), static_cast<float>(rect.offset.y), static_cast<float>(rect.extent.width),
                      static_cast<float>(rect.extent.height), 0.f, 1.f};
  fns().vkCmdSetViewport(cmd, 0, 1, &vp);
  fns().vkCmdSetScissor(cmd, 0, 1, &rect);
  vkCmdDraw(cmd, 3, 1, 0, 0);
  vkCmdEndRendering(cmd);
}

void clear(VkCommandBuffer cmd, const Target& t) {
  begin_rendering(cmd, t.view, t.extent, true);
  vkCmdEndRendering(cmd);
}

void finish(VkCommandBuffer cmd, const swapchain::Frame& frame, float paperNits, float peakNits, VkImageView direct,
            const VkImageMemoryBarrier2* before, const VkImageMemoryBarrier2* after) {
  if (frame.hdr10) {
    // (render1-vk79, D5: the float picture's (none when direct), the swap chain image's and the caller's changes in one barrier)
    const VkImageMemoryBarrier2 f = image_barrier(g_float.i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                                  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                                  VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    const VkImageMemoryBarrier2 sw = image_barrier(frame.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    barriers(cmd, {direct == VK_NULL_HANDLE ? &f : nullptr, &sw, before});
    begin_rendering(cmd, frame.view, frame.extent, false);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_for(true, frame.format));
    bind_source(cmd, direct != VK_NULL_HANDLE ? direct : g_float.v, g_nearest);
    const float numbers[4] = {paperNits / ScrgbWhiteNits, std::max(peakNits / paperNits, 1.001f), paperNits / 10000.f, 0.f};
    vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof numbers, numbers);
    const VkViewport vp{0.f, 0.f, static_cast<float>(frame.extent.width), static_cast<float>(frame.extent.height), 0.f, 1.f};
    const VkRect2D all{{0, 0}, frame.extent};
    fns().vkCmdSetViewport(cmd, 0, 1, &vp);
    fns().vkCmdSetScissor(cmd, 0, 1, &all);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRendering(cmd);
  } else if (before != nullptr) {
    barriers(cmd, {before});
  }
  const VkImageMemoryBarrier2 p = image_barrier(frame.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                                VK_PIPELINE_STAGE_2_NONE, 0);
  barriers(cmd, {&p, after});
}

void stop() {
  for (auto& p : g_pipes)
    if (p.pipeline != VK_NULL_HANDLE)
      vkDestroyPipeline(g_device, p.pipeline, nullptr);
  g_pipes.clear();
  if (g_float.i != VK_NULL_HANDLE)
    destroy(swapchain::device(), g_float);
  g_float = {};
  for (VkShaderModule* m : {&g_vs, &g_fsPicture, &g_fsPq})
    if (*m != VK_NULL_HANDLE)
      vkDestroyShaderModule(g_device, *m, nullptr), *m = VK_NULL_HANDLE;
  if (g_layout != VK_NULL_HANDLE)
    vkDestroyPipelineLayout(g_device, g_layout, nullptr), g_layout = VK_NULL_HANDLE;
  if (g_setLayout != VK_NULL_HANDLE)
    vkDestroyDescriptorSetLayout(g_device, g_setLayout, nullptr), g_setLayout = VK_NULL_HANDLE;
  for (VkSampler* s : {&g_linear, &g_nearest})
    if (*s != VK_NULL_HANDLE)
      vkDestroySampler(g_device, *s, nullptr), *s = VK_NULL_HANDLE;
}
} // namespace aurora::vk::output
