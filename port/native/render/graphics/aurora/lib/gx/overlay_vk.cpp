// The colour filter on Vulkan (overlay_vk.hpp).
#include "overlay_vk.hpp"

#include "../vk/frame.hpp"

#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

namespace aurora::gx::overlay_vk {
namespace {
using namespace vkpost;
using vkpost::Device;

// (aurora_overlay.cpp make_filter_pipeline: the rows dotted with the colour in linear light; above white kept on a float target)
const char* const kFilter = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2D source;
layout(push_constant) uniform Rows { vec4 r0, r1, r2; } m;
layout(location = 0) out vec4 o_colour;
vec3 to_linear(vec3 c) { return mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, lessThanEqual(c, vec3(0.04045))); }
vec3 to_srgb(vec3 c) { return mix(1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, c * 12.92, lessThanEqual(c, vec3(0.0031308))); }
void main() {
  vec3 c = to_linear(max(texelFetch(source, min(ivec2(gl_FragCoord.xy), textureSize(source, 0) - 1), 0).rgb, vec3(0.0)));  // (amd-6)
  vec3 r = max(vec3(dot(m.r0.xyz, c), dot(m.r1.xyz, c), dot(m.r2.xyz, c)), vec3(0.0));
  o_colour = vec4(to_srgb(r), 1.0);
}
)";

struct State {
  bool filterFailed = false;
  VkSampler nearest = VK_NULL_HANDLE;
  // (render1-vk6) one pipeline a target format, kept until shutdown: the window's target changes format with HDR10 (the float
  // picture) while frames drawn with the other are in flight; `filterPipeline` is the current target's
  std::map<VkFormat, VkPipeline> filterPipelines;
  VkDescriptorSetLayout filterSet = VK_NULL_HANDLE;
  VkPipelineLayout filterLayout = VK_NULL_HANDLE;
  VkPipeline filterPipeline = VK_NULL_HANDLE;
  VkFormat filterFormat = VK_FORMAT_UNDEFINED;
};
State s;

std::mutex s_filterLock;
bool s_filterOn = false;
float s_filterRows[12]{};
} // namespace

bool colour_filter(const Device& d, VkCommandBuffer cb, const Use& source, const Use& target, const float rows[12]) noexcept {
  if (s.filterFailed)
    return false;
  if (s.filterLayout == VK_NULL_HANDLE) {
    s.nearest = vk::make_sampler(d, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    s.filterSet = push_layout(d, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}, VK_SHADER_STAGE_FRAGMENT_BIT);
    s.filterLayout = pipeline_layout(d, {s.filterSet}, 48, VK_SHADER_STAGE_FRAGMENT_BIT);
  }
  if (s.filterFormat != target.format) {
    auto [it, fresh] = s.filterPipelines.try_emplace(target.format, VK_NULL_HANDLE);
    if (fresh)
      it->second = fullscreen(d, "colour filter", kFilter, s.filterLayout, target.format);
    s.filterPipeline = it->second;
    s.filterFormat = target.format;
  }
  if (!s.nearest || !s.filterSet || !s.filterLayout || !s.filterPipeline) {
    s.filterFailed = true;
    std::fprintf(stderr, "aurora: vk colour filter: its pipeline NOT made: off\n");
    return false;
  }
  to_read(cb, source, false);
  begin_draw(d, cb, target, s.filterPipeline);
  const bool bound = push_set(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.filterLayout, 0, s.filterSet, {sampled(source.view, s.nearest)});
  if (bound) {
    vk::vkCmdPushConstants(cb, s.filterLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 48, rows);
    vk::vkCmdDraw(cb, 3, 1, 0, 0);
  }
  end_draw(cb);
  to_read(cb, source, true);
  return bound;
}

void set_filter(const float* rows) noexcept {
  const std::lock_guard lock{s_filterLock};
  s_filterOn = rows != nullptr;
  if (rows != nullptr)
    std::memcpy(s_filterRows, rows, sizeof s_filterRows);
}

bool filter_on() noexcept {
  const std::lock_guard lock{s_filterLock};
  return s_filterOn;
}

bool filter(const Device& d, VkCommandBuffer cb, const Use& source, const Use& target) noexcept {
  float rows[12];
  {
    const std::lock_guard lock{s_filterLock};
    if (!s_filterOn)
      return false;
    std::memcpy(rows, s_filterRows, sizeof rows);
  }
  return colour_filter(d, cb, source, target, rows);
}

void shutdown(const Device& d) noexcept {
  for (auto& [f, p] : s.filterPipelines)
    destroy_pipeline(d, p);
  if (s.filterSet != VK_NULL_HANDLE)
    vk::vkDestroyDescriptorSetLayout(d.dev, s.filterSet, nullptr);
  if (s.filterLayout != VK_NULL_HANDLE)
    vk::vkDestroyPipelineLayout(d.dev, s.filterLayout, nullptr);
  if (s.nearest != VK_NULL_HANDLE)
    vk::vkDestroySampler(d.dev, s.nearest, nullptr);
  s = State{};
}
} // namespace aurora::gx::overlay_vk
