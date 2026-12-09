// The scene load on Vulkan (sload_vk.hpp): its look, its measure and the HUD's share in GLSL, their pipelines and own images.
#include "../vk/frame.hpp"  // (render1-vk13: vk::retire)
#include "sload_vk.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <tuple>

namespace aurora::gx::sload_vk {
namespace {
using namespace vkpost;
using vkpost::Device;

// The look's and the measure's one head: the bindings, the numbers and the pixel as the clock reads it (sload.cpp kShader)
const char* const kHead = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2D colour;
layout(set = 0, binding = 1) uniform DEPTH_T depth;
layout(set = 0, binding = 2, std430) readonly buffer ParamsBlock {
  vec4 vp; vec4 pxy; vec4 pz;
  vec4 body0; vec4 body1; vec4 body2;
  vec4 world0; vec4 world1; vec4 world2;
  vec4 anchorAt; vec4 floorAt;
  vec4 time; vec4 steps; vec4 misc;
  vec4 toneVoid; vec4 toneViolet; vec4 toneBlue;
  vec4 travel;
  vec4 sky;
} P;
float hash3(vec3 p) {
  vec3 q = fract(p * vec3(0.1031, 0.1030, 0.0973));
  q += dot(q, q.yxz + 33.33);
  return fract((q.x + q.y) * q.z);
}
// (WGSL's smoothstep, its formula as written: an edge pair given high to low reads the other way)
float sstep(float lo, float hi, float x) {
  float t = clamp((x - lo) / (hi - lo), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}
ivec2 inside(ivec2 px) { return clamp(px, ivec2(0), DEPTH_SIZE - 1); }  // (a neighbour beyond the edge: the edge's)
// the depth as the target has it to 1 / distance's own measure (a plane's is linear across the screen), 0: nothing drawn (the sky)
float nearness(ivec2 px) { return (texelFetch(depth, inside(px), 0).r - P.pz.z) * P.pz.w; }
float distance_of(float n) { return -P.pz.y / max(n - P.pz.x, 1e-9); }
vec3 view_at(vec2 p, float dist) {
  vec2 ndc = vec2((p.x - P.vp.x) * P.vp.z * 2.0 - 1.0, 1.0 - (p.y - P.vp.y) * P.vp.w * 2.0);
  return vec3((ndc.x + P.pxy.y) * P.pxy.x * dist, (ndc.y + P.pxy.w) * P.pxy.z * dist, -dist);
}
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
// (render1-vk121: the anchor machine is not in this picture: its own draws come after the pass, real; every pixel here is the world's)
struct Pixel { float n; bool sky; vec3 v; vec3 b; float d; };
Pixel pixel_at(vec2 p) {
  ivec2 px = ivec2(p);
  Pixel q;
  q.n = nearness(px);
  q.sky = q.n <= 1e-7;
  q.v = view_at(p, distance_of(q.n));
  q.b = vec3(dot(P.body0, vec4(q.v, 1.0)), dot(P.body1, vec4(q.v, 1.0)), dot(P.body2, vec4(q.v, 1.0)));
  q.d = length(q.v - P.anchorAt.xyz);
  return q;
}
)";

const char* const kLook = R"(
layout(location = 0) out vec4 o_colour;
void main() {
  vec2 p = gl_FragCoord.xy;
  vec2 uv = (p - P.vp.xy) * P.vp.zw;
  if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) { discard; }
  ivec2 px = ivec2(p);
  Pixel q = pixel_at(p);
  float n = q.n; bool sky = q.sky; vec3 v = q.v; vec3 b = q.b;
  vec4 real = texelFetch(colour, min(px, textureSize(colour, 0) - 1), 0);  // (amd-6: each fetch inside its image)
  vec3 w3 = vec3(dot(P.world0, vec4(v, 1.0)), dot(P.world1, vec4(v, 1.0)), dot(P.world2, vec4(v, 1.0)));
  // the void's floor: where this pixel's ray meets the anchor's own ground plane, in its own frame
  vec3 eye = vec3(P.body0.w, P.body1.w, P.body2.w);
  vec3 ray = b - eye;
  float ft = (P.floorAt.y - eye.y) / (abs(ray.y) < 1e-6 ? -1e-6 : ray.y);
  vec3 fh = eye + ray * ft;
  vec2 fl = (fh.xz + P.travel.xy) / P.travel.z;
  vec2 fw = fwidth(fl);

  // the pixel's clock: the anchor's, late by the front's time to its distance
  float far = clamp(q.d * P.anchorAt.w, 0.0, 1.0);
  if (sky) { far = 1.0; }
  float farClock = far >= 1.0 ? P.sky.x : far;
  float grain = hash3(floor(w3 * vec3(1.7, 5.1, 1.7)) + vec3(P.misc.w)) - 0.5;
  float s = P.time.x - P.time.y * pow(farClock, P.time.z) + grain * P.time.w * (sky ? 0.0 : 1.0);
  float violet = P.steps.x; float blue = P.steps.y; float col = P.steps.z;

  // the void: true black; a host's own tone flat, by its level
  vec3 voidc = P.toneVoid.rgb * P.misc.x;

  vec3 o = voidc;
  float tc = sstep(0.0, 1.0, clamp((s - violet - blue) / max(col, 1e-4), 0.0, 1.0));
  if (sky) {
    o = mix(voidc, real.rgb, tc);
  } else if (s > 0.0) {
    // the surface from the depth alone: its facing and its edges
    float nl = nearness(px + ivec2(-1, 0)); float nr = nearness(px + ivec2(1, 0));
    float nu = nearness(px + ivec2(0, -1)); float nd = nearness(px + ivec2(0, 1));
    float wc = max(n - P.pz.x, 1e-9);
    float lap = abs(nl + nr - 2.0 * n) + abs(nu + nd - 2.0 * n);
    float edge = clamp(lap / wc * 260.0 - 0.12, 0.0, 1.0);
    vec3 ax = abs(nl - n) < abs(nr - n) ? v - view_at(p - vec2(1.0, 0.0), distance_of(nl)) : view_at(p + vec2(1.0, 0.0), distance_of(nr)) - v;
    vec3 ay = abs(nu - n) < abs(nd - n) ? v - view_at(p - vec2(0.0, 1.0), distance_of(nu)) : view_at(p + vec2(0.0, 1.0), distance_of(nd)) - v;
    vec3 nrm = normalize(cross(ax, ay) + vec3(0.0, 0.0, 1e-12));
    float facing = abs(dot(nrm, normalize(v)));
    float rim = pow(1.0 - facing, 2.0);
    float y = luma(real.rgb);
    float top = max(real.r, max(real.g, real.b));

    // violet: a flat glow, paler at the silhouettes and creases, brightest as it arrives
    float tv = clamp(s / max(violet, 1e-4), 0.0, 1.0);
    vec3 pale = mix(P.toneViolet.rgb, vec3(1.0), 0.50);
    vec3 vio = P.toneViolet.rgb * mix(1.0, 0.55, tv) * (0.84 + 0.24 * facing) * (0.92 + 0.16 * y);
    vio += pale * (edge * 0.55 + rim * 0.30) * mix(1.0, 0.6, tv);
    vio += pale * exp(-s * 16.0) * 0.32;
    // blue: see-through, lighter edges, the real picture's lights coming on
    float tb = sstep(0.0, 1.0, clamp((s - violet) / max(blue, 1e-4), 0.0, 1.0));
    vec3 edgec = mix(P.toneBlue.rgb, vec3(0.42, 0.62, 1.0), 0.85);
    vec3 blu = P.toneBlue.rgb * (0.75 + 0.5 * facing) + vec3(0.02, 0.06, 0.50) * pow(y, 1.6) * 0.80;
    blu += vec3(0.08, 0.14, 0.70) * pow(1.0 - facing, 2.5) * 0.40;
    blu += edgec * (edge * 0.80 + rim * 0.25);
    blu += mix(real.rgb, edgec, 0.25) * sstep(0.80, 1.0, top) * 0.65;
    vec3 holo = mix(vio, blu, tb);
    // far off the hologram thins into the void
    holo = mix(holo, voidc, far * far * 0.55 * (1.0 - tb * 0.5));
    o = mix(holo, real.rgb, tc);
    // its arrival out of the void
    o = mix(voidc, o, sstep(0.0, 0.035, s));
  }
  if ((sky || s <= 0.035) && P.travel.w > 0.0 && ft > 0.0) {
    // the void's floor points: a sparse lattice of violet points on the anchor's own ground plane
    vec2 cell = floor(fl);
    vec2 f = fract(fl) - vec2(0.5);
    float h = hash3(vec3(cell, 7.0));
    float rad = max(0.028, length(fw) * 0.9);
    float away = length(fh - eye);
    float dot_ = sstep(rad, rad * 0.35, length(f)) * step(0.30, h) * (0.5 + 0.5 * h);
    float thin = min(1.0, 0.028 / rad * 2.5);  // (far off a point is smaller than a pixel: its light spread over it)
    float k = dot_ * thin * exp(-away / 320.0) * P.travel.w * (sky ? 1.0 - tc : 1.0 - sstep(0.0, 0.035, s));
    o += mix(P.toneViolet.rgb, vec3(1.0), 0.25) * k * 2.4;
  }
  // the whole world dimmed toward the void (the movie's way out)
  o = mix(o, voidc, P.steps.w);
  if (tc >= 1.0 && P.steps.w <= 0.0) { discard; }  // (the real picture: its samples kept)
  o_colour = vec4(o, real.a);
}
)";

// (render1-vk135) THE MACHINE's OWN LOAD: the pixels the machine's draws changed (the picture now against the kept one: its body,
// its burners, its trail, its emblems), shaded on the machine's clock; gone, the kept picture (what is behind it); whole, untouched.
// A pixel whose depth is the machine's own surface (within its reach of its centre) takes its clock from its distance; a pixel the
// machine changed without depth (its burners, glows, trail over the world behind) takes the middle ring's
const char* const kMachine = R"(
layout(set = 0, binding = 3) uniform sampler2D kept;
layout(set = 0, binding = 4, r32f) uniform readonly image2D keptDepth;  // (the depth before the machine's draws: keep_depth)
layout(location = 0) out vec4 o_colour;
void main() {
  vec2 p = gl_FragCoord.xy;
  vec2 uv = (p - P.vp.xy) * P.vp.zw;
  if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) { discard; }
  ivec2 px = ivec2(p);
  vec4 real = texelFetch(colour, min(px, textureSize(colour, 0) - 1), 0);  // (amd-6: each fetch inside its image)
  vec4 back = texelFetch(kept, min(px, textureSize(kept, 0) - 1), 0);
  if (real == back) { discard; }  // (not the machine's: untouched)
  Pixel q = pixel_at(p);
  float n = q.n; vec3 v = q.v;
  float rel = q.d * P.anchorAt.w;
  bool own = !q.sky && rel <= 1.25;
  float far = own ? clamp(rel, 0.0, 1.0) : 0.6;
  vec3 w3 = vec3(dot(P.world0, vec4(v, 1.0)), dot(P.world1, vec4(v, 1.0)), dot(P.world2, vec4(v, 1.0)));
  float grain = hash3(floor(w3 * vec3(3.4, 6.8, 3.4)) + vec3(P.misc.w)) - 0.5;
  float s = P.time.x - P.time.y * pow(far, P.time.z) + grain * P.time.w;
  float violet = P.steps.x; float blue = P.steps.y; float col = P.steps.z;
  float whole = violet + blue + col;
  if (s >= whole) { discard; }  // (real: its samples kept)
  if (s <= 0.0) { o_colour = vec4(back.rgb, real.a); return; }  // (gone: what is behind it)
  // (not on its own surface: a see-through effect over something far (its haze, a burst, its trail): no surface of its own to
  // build, it fades over the whole change)
  // (nor where its draws wrote no depth: see-through over something else, its shadow and glow on the road, its glass, its
  // burners' light: the depth there is what was before them)
  bool wrote = texelFetch(depth, inside(px), 0).r != imageLoad(keptDepth, min(px, imageSize(keptDepth) - 1)).r;
  if (!own || !wrote) { o_colour = vec4(mix(back.rgb, real.rgb, sstep(0.0, whole, s)), real.a); return; }
  float facing = 1.0, edge = 0.0;
  if (own) {
    float nl = nearness(px + ivec2(-1, 0)); float nr = nearness(px + ivec2(1, 0));
    float nu = nearness(px + ivec2(0, -1)); float nd = nearness(px + ivec2(0, 1));
    float wc = max(n - P.pz.x, 1e-9);
    float lap = abs(nl + nr - 2.0 * n) + abs(nu + nd - 2.0 * n);
    edge = clamp(lap / wc * 260.0 - 0.12, 0.0, 1.0);
    vec3 ax = abs(nl - n) < abs(nr - n) ? v - view_at(p - vec2(1.0, 0.0), distance_of(nl)) : view_at(p + vec2(1.0, 0.0), distance_of(nr)) - v;
    vec3 ay = abs(nu - n) < abs(nd - n) ? v - view_at(p - vec2(0.0, 1.0), distance_of(nu)) : view_at(p + vec2(0.0, 1.0), distance_of(nd)) - v;
    vec3 nrm = normalize(cross(ax, ay) + vec3(0.0, 0.0, 1e-12));
    facing = abs(dot(nrm, normalize(v)));
  }
  float rim = pow(1.0 - facing, 2.0);
  float y = luma(real.rgb);
  float top = max(real.r, max(real.g, real.b));
  // violet: a glow, paler at the silhouettes and creases, brightest as it arrives (over what is behind it, mostly covering)
  float tv = clamp(s / max(violet, 1e-4), 0.0, 1.0);
  vec3 pale = mix(P.toneViolet.rgb, vec3(1.0), 0.50);
  vec3 vio = P.toneViolet.rgb * mix(1.0, 0.55, tv) * (0.84 + 0.24 * facing) * (0.92 + 0.16 * y);
  vio += pale * (edge * 0.55 + rim * 0.30) * mix(1.0, 0.6, tv);
  vio += pale * exp(-s * 40.0) * 0.32;
  vec3 v1 = mix(back.rgb, vio, 0.85);
  // blue: see-through (what is behind it shows), lighter edges, the machine's own lights coming on
  float tb = sstep(0.0, 1.0, clamp((s - violet) / max(blue, 1e-4), 0.0, 1.0));
  vec3 edgec = mix(P.toneBlue.rgb, vec3(0.42, 0.62, 1.0), 0.85);
  vec3 blu = P.toneBlue.rgb * (0.75 + 0.5 * facing) + vec3(0.02, 0.06, 0.50) * pow(y, 1.6) * 0.80;
  blu += vec3(0.08, 0.14, 0.70) * pow(1.0 - facing, 2.5) * 0.40;
  blu += edgec * (edge * 0.80 + rim * 0.25);
  blu += mix(real.rgb, edgec, 0.25) * sstep(0.80, 1.0, top) * 0.65;
  vec3 b1 = back.rgb * (0.45 - 0.35 * edge) + blu;
  vec3 holo = mix(v1, b1, tb);
  float tc = sstep(0.0, 1.0, clamp((s - violet - blue) / max(col, 1e-4), 0.0, 1.0));
  vec3 o = mix(holo, real.rgb, tc);
  // its arrival out of what is behind it
  o = mix(back.rgb, o, sstep(0.0, min(0.035, 0.5 * violet), s));
  o_colour = vec4(o, real.a);
}
)";

// (render1-vk135) The depth as it is before the machine's own draws (sample 0, as the look reads it), kept beside the picture
const char* const kKeepDepth = R"(#version 460
layout(local_size_x = 16, local_size_y = 16) in;
layout(set = 0, binding = 0) uniform DEPTH_T depth;
layout(set = 0, binding = 1, r32f) uniform writeonly image2D keptDepth;
void main() {
  ivec2 px = ivec2(gl_GlobalInvocationID.xy);
  if (all(lessThan(px, DEPTH_SIZE))) { imageStore(keptDepth, px, vec4(texelFetch(depth, px, 0).r)); }
}
)";

// The measure (v4's extent): the farthest drawn thing's distance from the anchor inside the horizon, over every pixel the pass
// covers; each group's most, then the whole's (a distance >= 0: a float's bits are in its order)
const char* const kMeasure = R"(
layout(local_size_x = 16, local_size_y = 16) in;
layout(set = 1, binding = 0, std430) buffer Most { uint most; } M;
shared uint groupMost;
void main() {
  uint li = gl_LocalInvocationIndex;
  uvec2 id = gl_GlobalInvocationID.xy;
  if (li == 0u) { groupMost = 0u; }
  barrier();
  vec2 p = vec2(id) + vec2(0.5);
  vec2 uv = (p - P.vp.xy) * P.vp.zw;
  if (all(lessThan(id, uvec2(DEPTH_SIZE))) && all(greaterThanEqual(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)))) {
    Pixel q = pixel_at(p);
    if (!q.sky && q.d >= 0.0 && q.d * P.anchorAt.w < 1.0) { atomicMax(groupMost, floatBitsToUint(q.d)); }
  }
  barrier();
  if (li == 0u) { atomicMax(M.most, groupMost); }
}
)";

// The HUD's share: the kept picture laid back over what was drawn since (the blend's constant: 1 - the share)
const char* const kLay = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2D kept;
layout(location = 0) out vec4 o_colour;
void main() { o_colour = texelFetch(kept, min(ivec2(gl_FragCoord.xy), textureSize(kept, 0) - 1), 0); }  // (amd-6: inside)
)";

constexpr uint32_t Ring = 64, SlotBytes = 1024, WordBytes = 256;
static_assert(sizeof(Params) <= SlotBytes);

struct Own {
  vk::Img img{};
  uint32_t width = 0, height = 0;
  VkFormat format = VK_FORMAT_UNDEFINED;
};
struct State {
  bool failed = false;
  VkSampler nearest = VK_NULL_HANDLE;
  vk::Buf params{}, words{};
  // the look's and the measure's: made for the inputs' samples
  VkSampleCountFlagBits samples = VkSampleCountFlagBits(0);
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkDescriptorSetLayout set0 = VK_NULL_HANDLE, set1 = VK_NULL_HANDLE, laySet = VK_NULL_HANDLE, machineSet = VK_NULL_HANDLE,
                        depthSet = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE, layLayout = VK_NULL_HANDLE, machineLayout = VK_NULL_HANDLE, depthLayout = VK_NULL_HANDLE;
  // (machine, keepDepth: render1-vk135)
  VkPipeline look = VK_NULL_HANDLE, measure = VK_NULL_HANDLE, lay = VK_NULL_HANDLE, machine = VK_NULL_HANDLE, keepDepth = VK_NULL_HANDLE;
  VkFormat layFormat = VK_FORMAT_UNDEFINED;
  VkSampleCountFlagBits laySamples = VK_SAMPLE_COUNT_1_BIT;  // (gpu-1 piece 1: the lay's pipeline is made for its target's samples)
  uint32_t made = 0;  // (render1-vk22: pipelines made since the start)
  VkDescriptorPool pool = VK_NULL_HANDLE;  // (the measure's word set alone: the passes' inputs are pushed, post_vk push_set)
  VkDescriptorSet wordSet = VK_NULL_HANDLE;
  Own copy, kept, keptDepth;
};
State s;

std::string replace_all(std::string t, const std::string& what, const std::string& with) {
  for (std::size_t at = 0; (at = t.find(what, at)) != std::string::npos; at += with.size())
    t.replace(at, what.size(), with);
  return t;
}

bool make_common(const Device& d) {
  if (s.pool != VK_NULL_HANDLE)
    return true;
  s.nearest = vk::make_sampler(d, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
  s.params = vk::host_buffer(d, Ring * SlotBytes);
  s.words = vk::host_buffer(d, Reads * WordBytes);
  std::memset(s.words.p, 0xFF, Reads * WordBytes);  // (none yet)
  s.set1 = set_layout(d, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC}, VK_SHADER_STAGE_COMPUTE_BIT);
  s.laySet = push_layout(d, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}, VK_SHADER_STAGE_FRAGMENT_BIT);
  s.layLayout = pipeline_layout(d, {s.laySet}, 0, 0);
  const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1};
  VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pc.maxSets = 1, pc.poolSizeCount = 1, pc.pPoolSizes = &size;
  vk::vkCreateDescriptorPool(d.dev, &pc, nullptr, &s.pool);
  return s.nearest && s.set1 && s.laySet && s.layLayout && s.pool;
}

// The measure's word set (made once: a buffer of its own, read at a dynamic offset)
bool word_set(const Device& d) {
  if (s.wordSet != VK_NULL_HANDLE)
    return true;
  VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  ai.descriptorPool = s.pool, ai.descriptorSetCount = 1, ai.pSetLayouts = &s.set1;
  if (vk::vkAllocateDescriptorSets(d.dev, &ai, &s.wordSet) != VK_SUCCESS)
    return false;
  const VkDescriptorBufferInfo bi{s.words.b, 0, 4};
  VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = s.wordSet, w.dstBinding = 0, w.descriptorCount = 1, w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
  w.pBufferInfo = &bi;
  vk::vkUpdateDescriptorSets(d.dev, 1, &w, 0, nullptr);
  return true;
}

bool make_pipelines(const Device& d, VkSampleCountFlagBits samples, VkFormat format) {
  if (s.look && s.samples == samples && s.format == format)
    return true;
  if (s.look || s.measure || s.machine || s.keepDepth) {
    // (render1-vk13: a frame in flight may use them: let go with the retire list)
    vk::retire([dp = &d, look = s.look, measure = s.measure, machine = s.machine, keepDepth = s.keepDepth, layout = s.layout,
                set0 = s.set0, mlayout = s.machineLayout, mset = s.machineSet, dlayout = s.depthLayout, dset = s.depthSet] {
      for (VkPipeline p : {look, measure, machine, keepDepth})
        if (p)
          destroy_pipeline(*dp, p);
      for (VkPipelineLayout l : {layout, mlayout, dlayout})
        if (l)
          vk::vkDestroyPipelineLayout(dp->dev, l, nullptr);
      for (VkDescriptorSetLayout l : {set0, mset, dset})
        if (l)
          vk::vkDestroyDescriptorSetLayout(dp->dev, l, nullptr);
    });
  }
  const bool ms = samples != VK_SAMPLE_COUNT_1_BIT;
  constexpr auto CIS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  const auto both = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
  // (pushed at each draw and dispatch: the picture so far, the depth, the frame's numbers at their slot)
  s.set0 = push_layout(d, {CIS, CIS, SB}, both);
  s.layout = pipeline_layout(d, {s.set0, s.set1}, 0, 0);
  std::string head = replace_all(kHead, "DEPTH_T", ms ? "sampler2DMS" : "sampler2D");
  head = replace_all(head, "DEPTH_SIZE", ms ? "textureSize(depth)" : "textureSize(depth, 0)");
  const std::string measureText = replace_all(head + kMeasure, "DEPTH_SIZE", ms ? "textureSize(depth)" : "textureSize(depth, 0)");
  s.look = fullscreen(d, "scene load", head + kLook, s.layout, format, nullptr, samples);
  s.measure = compute(d, "scene load: measure", measureText, s.layout);
  // (render1-vk135) the machine's own load: the look's inputs, the picture and the depth kept before the machine's draws
  constexpr auto SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  s.machineSet = push_layout(d, {CIS, CIS, SB, CIS, SI}, VK_SHADER_STAGE_FRAGMENT_BIT);
  s.machineLayout = pipeline_layout(d, {s.machineSet}, 0, 0);
  s.machine = fullscreen(d, "scene load: machine", head + kMachine, s.machineLayout, format, nullptr, samples);
  s.depthSet = push_layout(d, {CIS, SI}, VK_SHADER_STAGE_COMPUTE_BIT);
  s.depthLayout = pipeline_layout(d, {s.depthSet}, 0, 0);
  std::string depthText = replace_all(kKeepDepth, "DEPTH_T", ms ? "sampler2DMS" : "sampler2D");
  depthText = replace_all(depthText, "DEPTH_SIZE", ms ? "textureSize(depth)" : "textureSize(depth, 0)");
  s.keepDepth = compute(d, "scene load: the machine's depth kept", depthText, s.depthLayout);
  s.samples = samples, s.format = format;
  s.made += 4;
  std::fprintf(stderr, "aurora: vk scene load: its pass made (MSAA %d; the look, the machine's, its depth kept, the measure)\n",
               static_cast<int>(samples));
  return s.look && s.measure && s.machine && s.keepDepth;
}

void remake(const Device& d, Own& o, VkFormat f, uint32_t w, uint32_t h) {
  if (o.img.i != VK_NULL_HANDLE && o.width == w && o.height == h && o.format == f)
    return;
  if (o.img.i != VK_NULL_HANDLE) {
    vk::retire([dp = &d, img = o.img]() mutable { vk::destroy(*dp, img); });  // (render1-vk13: a frame in flight may read it)
  }
  o.img = vk::image(d, f, w, h, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  o.width = w, o.height = h, o.format = f;
}

// the look's and the measure's inputs, pushed as set 0 of s.layout for `point`; the frame's numbers at `slot`
bool push_inputs(const Device& d, VkCommandBuffer cb, VkPipelineBindPoint point, const Inputs& in, uint32_t slot) {
  const Bind numbers = storage_buffer(s.params.b, static_cast<VkDeviceSize>(slot % Ring) * SlotBytes, sizeof(Params));
  return push_set(d, cb, point, s.layout, 0, s.set0, {sampled(s.copy.img.v, s.nearest), sampled(in.depth.view, s.nearest), numbers});
}
} // namespace

bool load(const Device& d, VkCommandBuffer cb, const Inputs& in, const Params& p, uint32_t slot) noexcept {
  if (s.failed)
    return false;
  if (!make_common(d) || !make_pipelines(d, in.target.samples, in.target.format)) {
    s.failed = true;
    std::fprintf(stderr, "aurora: vk scene load: its pipelines NOT made: off\n");
    return false;
  }
  remake(d, s.copy, in.target.format, in.target.width, in.target.height);
  slot %= Ring;
  std::memcpy(static_cast<char*>(s.params.p) + static_cast<size_t>(slot) * SlotBytes, &p, sizeof p);
  take(cb, in.target, s.copy.img.i);  // the picture so far, one sample a pixel
  to_read(cb, in.depth, false);
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, in.target.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  if (in.resolve.image != VK_NULL_HANDLE && in.resolve.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.resolve.image, VK_IMAGE_ASPECT_COLOR_BIT, in.resolve.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  begin_draw(d, cb, in.target, s.look, in.resolve.view != VK_NULL_HANDLE ? &in.resolve : nullptr);
  if (push_inputs(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, in, slot))
    vk::vkCmdDraw(cb, 3, 1, 0, 0);
  end_draw(cb);
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, in.target.layout);
  if (in.resolve.image != VK_NULL_HANDLE && in.resolve.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.resolve.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, in.resolve.layout);
  to_read(cb, in.depth, true);
  return true;
}

bool machine(const Device& d, VkCommandBuffer cb, const Inputs& in, const Params& p, uint32_t slot) noexcept {
  if (s.failed || s.kept.img.i == VK_NULL_HANDLE || s.keptDepth.img.i == VK_NULL_HANDLE || s.keptDepth.width != in.target.width ||
      s.keptDepth.height != in.target.height)
    return false;
  if (!make_common(d) || !make_pipelines(d, in.target.samples, in.target.format)) {
    s.failed = true;
    std::fprintf(stderr, "aurora: vk scene load: its pipelines NOT made: off\n");
    return false;
  }
  remake(d, s.copy, in.target.format, in.target.width, in.target.height);
  slot %= Ring;
  std::memcpy(static_cast<char*>(s.params.p) + static_cast<size_t>(slot) * SlotBytes, &p, sizeof p);
  take(cb, in.target, s.copy.img.i);  // the picture now, the machine drawn
  to_read(cb, in.depth, false);
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, in.target.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  begin_draw(d, cb, in.target, s.machine);
  const Bind numbers = storage_buffer(s.params.b, static_cast<VkDeviceSize>(slot) * SlotBytes, sizeof(Params));
  if (push_set(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.machineLayout, 0, s.machineSet,
               {sampled(s.copy.img.v, s.nearest), sampled(in.depth.view, s.nearest), numbers, sampled(s.kept.img.v, s.nearest),
                storage_image(s.keptDepth.img.v)}))
    vk::vkCmdDraw(cb, 3, 1, 0, 0);
  end_draw(cb);
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, in.target.layout);
  to_read(cb, in.depth, true);
  return true;
}

bool measure(const Device& d, VkCommandBuffer cb, const Inputs& in, uint32_t slot, uint32_t k) noexcept {
  if (s.failed || !s.measure || k >= Reads || !word_set(d) || s.copy.img.i == VK_NULL_HANDLE)
    return false;
  to_read(cb, in.depth, false);
  vk::vkCmdFillBuffer(cb, s.words.b, k * WordBytes, 4, 0);
  VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
  b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
  b.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, b.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
  VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  di.memoryBarrierCount = 1, di.pMemoryBarriers = &b;
  vk::vkCmdPipelineBarrier2(cb, &di);
  const uint32_t wordAt = k * WordBytes;
  vk::vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.measure);
  vk::vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.layout, 1, 1, &s.wordSet, 1, &wordAt);
  if (push_inputs(d, cb, VK_PIPELINE_BIND_POINT_COMPUTE, in, slot))
    vk::vkCmdDispatch(cb, (in.target.width + 15) / 16, (in.target.height + 15) / 16, 1);
  // (the word read by the host after the submit's fence)
  b.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, b.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
  b.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, b.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
  vk::vkCmdPipelineBarrier2(cb, &di);
  to_read(cb, in.depth, true);
  return true;
}

float measured(uint32_t k) noexcept {
  if (s.words.p == nullptr || k >= Reads)
    return -1.f;
  uint32_t bits;
  std::memcpy(&bits, static_cast<const char*>(s.words.p) + k * WordBytes, 4);
  float v;
  std::memcpy(&v, &bits, 4);
  return bits == 0xFFFFFFFFu ? -1.f : v;
}

bool keep_depth(const Device& d, VkCommandBuffer cb, const Inputs& in) noexcept {
  if (s.failed || !make_common(d) || !make_pipelines(d, in.target.samples, in.target.format))
    return false;
  Own& o = s.keptDepth;
  if (o.img.i == VK_NULL_HANDLE || o.width != in.target.width || o.height != in.target.height) {
    if (o.img.i != VK_NULL_HANDLE)
      vk::retire([dp = &d, img = o.img]() mutable { vk::destroy(*dp, img); });  // (a frame in flight may read it)
    o.img = vk::image(d, VK_FORMAT_R32_SFLOAT, in.target.width, in.target.height, VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    o.width = in.target.width, o.height = in.target.height, o.format = VK_FORMAT_R32_SFLOAT;
  }
  vk::barrier(cb, o.img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);  // (all written anew)
  to_read(cb, in.depth, false);
  vk::vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.keepDepth);
  if (push_set(d, cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.depthLayout, 0, s.depthSet,
               {sampled(in.depth.view, s.nearest), storage_image(o.img.v)}))
    vk::vkCmdDispatch(cb, (in.target.width + 15) / 16, (in.target.height + 15) / 16, 1);
  shader_barrier(cb);  // (written here, read by the machine's look)
  to_read(cb, in.depth, true);
  return true;
}

bool keep(const Device& d, VkCommandBuffer cb, const Use& target) noexcept {
  if (s.failed || !make_common(d))
    return false;
  remake(d, s.kept, target.format, target.width, target.height);
  take(cb, target, s.kept.img.i);
  return true;
}

namespace {
bool make_lay(const Device& d, VkFormat format, VkSampleCountFlagBits samples) {
  if (s.lay && s.layFormat == format && s.laySamples == samples)
    return true;
  if (s.lay)
    vk::retire([dp = &d, p = s.lay] { destroy_pipeline(*dp, p); });  // (a frame in flight may use it)
  // ((amd-3; gpu-1 piece 1 on every card) lay()'s blend, static: the constant's share of the picture over the target)
  VkPipelineColorBlendAttachmentState blend{};
  blend.blendEnable = VK_TRUE, blend.colorWriteMask = 0xF, blend.colorBlendOp = blend.alphaBlendOp = VK_BLEND_OP_ADD;
  blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_CONSTANT_COLOR;
  blend.dstColorBlendFactor = blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
  s.lay = fullscreen(d, "scene load: lay", kLay, s.layLayout, format, &blend, samples);
  s.layFormat = format, s.laySamples = samples;
  s.made += s.lay != VK_NULL_HANDLE;
  return s.lay != VK_NULL_HANDLE;
}
} // namespace

int prepare(const Device& d, VkSampleCountFlagBits samples, VkFormat format) noexcept {
  if (s.failed)
    return -1;
  const uint32_t before = s.made;
  if (!make_common(d) || !make_pipelines(d, samples, format) || !make_lay(d, format, samples)) {
    s.failed = true;
    std::fprintf(stderr, "aurora: vk scene load: its pipelines NOT made: off\n");
    return -1;
  }
  return static_cast<int>(s.made - before);
}
uint32_t pipelines_made() noexcept { return s.made; }

bool lay(const Device& d, VkCommandBuffer cb, const Use& target, float share, const Use* resolve) noexcept {
  if (s.failed || s.kept.img.i == VK_NULL_HANDLE || !make_common(d) || !make_lay(d, target.format, target.samples))
    return false;
  if (target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, target.image, VK_IMAGE_ASPECT_COLOR_BIT, target.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  begin_draw(d, cb, target, s.lay, resolve);
  const float k = 1.f - std::min(std::max(share, 0.f), 1.f);
  const float constant[4] = {k, k, k, k};
  set_blend_constant(cb, constant);  // (its blend: the pipeline's own, make_lay)
  if (push_set(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layLayout, 0, s.laySet, {sampled(s.kept.img.v, s.nearest)}))
    vk::vkCmdDraw(cb, 3, 1, 0, 0);
  end_draw(cb);
  if (target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, target.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, target.layout);
  return true;
}

void shutdown(const Device& d) noexcept {
  for (VkPipeline p : {s.look, s.measure, s.lay, s.machine, s.keepDepth})
    if (p)
      destroy_pipeline(d, p);
  for (Own* o : {&s.copy, &s.kept, &s.keptDepth})
    if (o->img.i != VK_NULL_HANDLE)
      vk::destroy(d, o->img);
  for (VkPipelineLayout l : {s.layout, s.layLayout, s.machineLayout, s.depthLayout})
    if (l)
      vk::vkDestroyPipelineLayout(d.dev, l, nullptr);
  for (VkDescriptorSetLayout l : {s.set0, s.set1, s.laySet, s.machineSet, s.depthSet})
    if (l)
      vk::vkDestroyDescriptorSetLayout(d.dev, l, nullptr);
  if (s.pool)
    vk::vkDestroyDescriptorPool(d.dev, s.pool, nullptr);
  if (s.nearest)
    vk::vkDestroySampler(d.dev, s.nearest, nullptr);
  if (s.params.b)
    vk::destroy(d, s.params);
  if (s.words.b)
    vk::destroy(d, s.words);
  s = State{};
}
} // namespace aurora::gx::sload_vk
