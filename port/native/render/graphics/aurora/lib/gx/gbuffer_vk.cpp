// The G-buffer's debug view on Vulkan (gbuffer_vk.hpp): its shader in GLSL (gbuffer.cpp kViewShader), its pipeline and sets.
#include "gbuffer_vk.hpp"

#include <cstdio>
#include <map>
#include <tuple>

namespace aurora::gx::gbuffer_vk {
namespace {
using namespace vkpost;
using vkpost::Device;

const char* const kView = R"(#version 460
layout(set = 0, binding = 0) uniform usampler2D ids;
layout(set = 0, binding = 1) uniform sampler2D motion;
layout(push_constant) uniform Params { uint mode; } params;
layout(location = 0) out vec4 o_colour;
vec3 hue(float h) {
  vec3 k = vec3(0.0, 2.0 / 3.0, 1.0 / 3.0);
  return clamp(abs(fract(vec3(h) + k) * 6.0 - 3.0) - 1.0, vec3(0.0), vec3(1.0));
}
float hash01(uint v) {
  uint x = v * 747796405u + 2891336453u;
  x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
  return float((x >> 22u) ^ x) / 4294967295.0;
}
// a kind's colour (aurora_present.h AURORA_TAG_*): 1 body (its machine's hue), 2 burner, 3 the menu, 4 the course, 5 scenery,
// 6 effects, 7 shadows, 8 the HUD; 0 not marked: grey. The material shades it.
vec3 kind_colour(uint id) {
  uint machine = id & 0xFFu;
  uint kind = (id >> 8u) & 0xFFu;
  vec3 c = vec3(0.22);
  switch (kind) {
    case 1u: c = hue(float(machine) * 0.137); break;
    case 2u: c = vec3(1.0, 0.45, 0.0); break;
    case 3u: c = vec3(1.0, 1.0, 1.0); break;
    case 4u: c = vec3(0.25, 0.45, 0.85); break;
    case 5u: c = vec3(0.15, 0.75, 0.25); break;
    case 6u: c = vec3(1.0, 0.1, 0.8); break;
    case 7u: c = vec3(0.35, 0.1, 0.45); break;
    case 8u: c = vec3(1.0, 0.9, 0.1); break;
    default: break;
  }
  return c * (0.55 + 0.45 * hash01(id >> 16u));
}
vec3 strip_colour(uint s) {
  switch (s) {
    case 17u: return vec3(0.2, 1.0, 0.2);
    case 19u: case 4u: return vec3(1.0, 1.0, 0.0);
    case 20u: case 5u: return vec3(1.0, 0.5, 0.0);
    case 2u: return vec3(0.2, 1.0, 0.2);
    case 6u: return vec3(0.65, 1.0, 1.0);
    case 7u: return vec3(0.6, 0.4, 0.2);
    case 8u: return vec3(1.0, 0.0, 0.0);
    default: return vec3(1.0);
  }
}
vec3 object_colour(uint id, uint object, vec2 p) {
  uint kind = object & 0x1Fu;
  uint strip = (object >> 5u) & 0x1Fu;
  vec3 c = kind_colour(id);
  switch (kind) {
    case 1u: c = vec3(0.25, 0.45, 1.0); break;
    case 2u: c = vec3(0.0, 0.85, 0.85); break;
    case 3u: c = vec3(0.12, 0.16, 0.45); break;
    case 4u: c = vec3(0.5, 0.3, 0.12); break;
    case 5u: c = vec3(0.15, 0.7, 0.25); break;
    case 6u: c = vec3(0.8, 0.9, 1.0); break;
    case 7u: c = vec3(0.35, 0.35, 0.7); break;
    case 18u: c = mix(kind_colour(id), vec3(1.0), 0.55); break;
    case 19u: c = kind_colour(id) * 0.4; break;
    default: break;
  }
  if (strip != 0u && fract((p.x + p.y) / 16.0) < 0.5) { c = strip_colour(strip); }
  return c;
}
vec3 material_colour(uint m) {
  if ((m & 0x80000000u) == 0u) { return vec3(0.06); }
  bool additive = ((m >> 19u) & 7u) == 1u;
  bool unlit = (m & 4u) != 0u;
  if ((m & 0x400u) != 0u) { return vec3(0.6, 0.2, 1.0); }
  if ((m & 8u) != 0u) { return vec3(0.55, 0.6, 0.7) + vec3(0.45, 0.4, 0.3) * float((m >> 22u) & 0xFFu) / 255.0; }
  if ((m & 0x20u) != 0u) { return vec3(1.0, 0.8, 0.15); }
  if (unlit && (additive || (m & 0x100u) != 0u)) { return vec3(1.0, 0.4, 0.0); }
  if (additive || (m & 0x100u) != 0u) { return vec3(0.95, 0.25, 0.35); }
  if (unlit) { return vec3(0.6, 0.35, 0.1); }
  if ((m & 0x40000040u) != 0u) { return vec3(0.3, 0.38, 0.55); }
  return vec3(0.4);
}
vec3 motion_colour(vec2 m) {
  float len = length(m);
  if (len < 0.05) { return vec3(0.0); }
  float angle = atan(m.y, m.x) / 6.2831853 + 0.5;
  return hue(angle) * clamp(0.15 + len / 24.0, 0.0, 1.0);
}
void main() {
  vec2 p = gl_FragCoord.xy;
  ivec2 at = ivec2(p);
  uvec4 id = texelFetch(ids, min(at, textureSize(ids, 0) - 1), 0);  // (amd-6: inside, always)
  vec4 mv = texelFetch(motion, min(at, textureSize(motion, 0) - 1), 0);
  vec3 c = vec3(0.0);
  switch (params.mode) {
    case 1u: if (id.x != 0u || id.w != 0u) { c = object_colour(id.x, id.w, p); } break;
    case 2u: if (id.x != 0u) { c = motion_colour(mv.xy); } break;
    case 3u: if (id.y != 0u) { c = kind_colour(id.y); } break;
    case 4u: if (id.y != 0u) { c = motion_colour(mv.zw); } break;
    case 5u: if (id.x != 0u || id.z != 0u) { c = material_colour(id.z); } break;
    default: break;
  }
  o_colour = vec4(c, 1.0);
}
)";

struct State {
  bool failed = false;
  VkSampler nearest = VK_NULL_HANDLE;
  VkDescriptorSetLayout set = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
};
State s;

bool make(const Device& d, VkFormat format) {
  if (s.layout == VK_NULL_HANDLE) {
    s.nearest = vk::make_sampler(d, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    s.set = push_layout(d, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}, VK_SHADER_STAGE_FRAGMENT_BIT);
    s.layout = pipeline_layout(d, {s.set}, 4, VK_SHADER_STAGE_FRAGMENT_BIT);
  }
  if (s.format != format) {
    destroy_pipeline(d, s.pipeline);
    s.pipeline = fullscreen(d, "G-buffer view", kView, s.layout, format);
    s.format = format;
  }
  return s.nearest && s.set && s.layout && s.pipeline;
}

} // namespace

bool record(const Device& d, VkCommandBuffer cb, const Inputs& in, uint32_t mode) noexcept {
  if (s.failed)
    return false;
  if (!make(d, in.target.format)) {
    s.failed = true;
    std::fprintf(stderr, "aurora: vk G-buffer view: its pipeline NOT made: off\n");
    return false;
  }
  to_read(cb, in.ids, false);
  to_read(cb, in.motion, false);
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, in.target.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  begin_draw(d, cb, in.target, s.pipeline);
  push_set(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, s.set, {sampled(in.ids.view, s.nearest), sampled(in.motion.view, s.nearest)});
  vk::vkCmdPushConstants(cb, s.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &mode);
  vk::vkCmdDraw(cb, 3, 1, 0, 0);
  end_draw(cb);
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, in.target.layout);
  to_read(cb, in.ids, true);
  to_read(cb, in.motion, true);
  return true;
}

void shutdown(const Device& d) noexcept {
  destroy_pipeline(d, s.pipeline);
  if (s.layout)
    vk::vkDestroyPipelineLayout(d.dev, s.layout, nullptr);
  if (s.set)
    vk::vkDestroyDescriptorSetLayout(d.dev, s.set, nullptr);
  if (s.nearest)
    vk::vkDestroySampler(d.dev, s.nearest, nullptr);
  s = State{};
}
} // namespace aurora::gx::gbuffer_vk
