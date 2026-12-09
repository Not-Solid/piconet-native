// The motion blur on Vulkan (mblur_vk.hpp): its three passes in GLSL, their pipelines and own images.
#include "../vk/frame.hpp"  // (render1-vk13: vk::retire)
#include "mblur_vk.hpp"
#include "../dolphin/vi/vi_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <tuple>

namespace aurora::gx::mblur_vk {
namespace {
using namespace vkpost;
using vkpost::Device;

const char* const kParams = R"(
layout(push_constant) uniform Params {
  float scale; float most; uint tile; uint frame;
  vec4 rect;
  uvec2 size; uint taps; uint show;
} P;
)";

// ---- 1: each pixel's blur (its half length, the motion times the shutter's share, at most a tile) and depth; each 8 x 8 block's
// largest by the unclamped speed (the blocks keep the speed beyond the clamp in .z)
const char* const kPrep = R"(
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform MOTION_T motion;
layout(set = 0, binding = 1) uniform DEPTH_T depth;
layout(set = 0, binding = 2, rgba16f) uniform writeonly image2D vd_out;
layout(set = 0, binding = 3, rgba16f) uniform writeonly image2D blocks_out;
shared vec3 best[64];
void main() {
  uvec2 gid = gl_GlobalInvocationID.xy;
  uint li = gl_LocalInvocationIndex;
  vec2 v = vec2(0.0);
  float speed = 0.0;
  if (gid.x < P.size.x && gid.y < P.size.y) {
    ivec2 p = ivec2(gid);
    vec2 m = texelFetch(motion, p, 0).xy;
    uvec2 bits = floatBitsToUint(m) & uvec2(0x7F800000u);
    if (any(equal(bits, uvec2(0x7F800000u)))) { m = vec2(0.0); }  // (no number: none)
    if (abs(m.x) > 30000.0) { m = vec2(0.0); }  // (the scene load's mark, sload.hpp, where the target keeps no infinity: still)
    float z = texelFetch(depth, p, 0).r;
    vec2 c = vec2(gid) + 0.5;
    if (all(greaterThanEqual(c, P.rect.xy)) && all(lessThan(c, P.rect.zw))) {
      v = m * P.scale;
      float l = length(v);
      speed = min(l, 60000.0);
      if (l > P.most) { v = v * (P.most / l); }
    }
    imageStore(vd_out, p, vec4(v, z, 0.0));
  }
  best[li] = vec3(v, speed);
  barrier();
  for (uint s = 32u; s > 0u; s = s >> 1u) {
    if (li < s) {
      vec3 a = best[li];
      vec3 b = best[li + s];
      if (b.z > a.z) { best[li] = b; }
    }
    barrier();
  }
  if (li == 0u) { imageStore(blocks_out, ivec2(gl_WorkGroupID.xy), vec4(best[0].xy, max(best[0].z - P.most, 0.0), 0.0)); }
}
)";

// ---- 2: each tile's neighbourhood's largest (3 x 3 tiles of blocks), by length + the speed beyond the clamp
const char* const kTiles = R"(
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler2D blocks_in;
layout(set = 0, binding = 1, rgba16f) uniform writeonly image2D most_out;
void main() {
  uvec2 gid = gl_GlobalInvocationID.xy;
  uvec2 count = (P.size + uvec2(P.tile - 1u)) / P.tile;
  if (gid.x >= count.x || gid.y >= count.y) { return; }
  int k = int(P.tile / 8u);
  ivec2 have = textureSize(blocks_in, 0);
  ivec2 lo = ivec2(gid) * k - ivec2(k);
  vec2 b = vec2(0.0);
  float bk = 0.0;
  for (int y = 0; y < 3 * k; y++) {
    for (int x = 0; x < 3 * k; x++) {
      ivec2 at = lo + ivec2(x, y);
      if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, have))) { continue; }
      vec4 t = texelFetch(blocks_in, at, 0);
      float tk = length(t.xy) + t.z;
      if (tk > bk) { b = t.xy; bk = tk; }
    }
  }
  imageStore(most_out, ivec2(gid), vec4(b, 0.0, 0.0));
}
)";

// ---- 3: the gather (a pixel whose neighbourhood barely moves keeps its samples). The taps, their places, their weights and the
// order they are added in are the one-tap loop's (mblur.cpp kDraw), fetched `Pairs` pairs at a time (mblur.cpp fast_loop)
constexpr uint32_t Pairs = 4;
const char* const kGatherHead = R"(
layout(set = 0, binding = 0) uniform sampler2D colour;  // (linear, clamped)
layout(set = 0, binding = 1) uniform sampler2D vdt;
layout(set = 0, binding = 2) uniform sampler2D mostt;
layout(location = 0) out vec4 o_colour;
// interleaved gradient noise (Jimenez 2014)
float noise(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
bool outside(vec2 q) { return any(lessThan(q, P.rect.xy)) || any(greaterThanEqual(q, P.rect.zw)); }
// (a tap's record; a tap outside the picture is fetched at its edge and counts for nothing)
vec4 vd_at(vec2 q) { return texelFetch(vdt, clamp(ivec2(q), ivec2(0), ivec2(P.size) - 1), 0); }
// a tap's weight
float tap_w(vec4 vd, float ts, float tw, float zp, float lbg, float lmax) {
  float lv0 = length(vd.xy);
  // nearer than the pixel (reversed depth: distance goes as 1 / z), by 5% of its distance for the whole share
  float fg = clamp((1.0 - zp / max(vd.z, 1e-7)) * 20.0, 0.0, 1.0);
  // (at least half a pixel: a still foreground, a held machine's edge, would give 0 / 0)
  float lv = max(mix(lbg, lv0, fg), 0.5);
  return clamp(lv - lmax * abs(ts), 0.0, 1.0) / lv * (1.2 - tw);
}
void main() {
  vec2 p = gl_FragCoord.xy;
  if (outside(p)) { discard; }
  if (P.show == 1u) {  // (AURORA_MBLUR_SHOW=1, a test's: each pixel's blur, a tile's length white)
    vec2 v = texelFetch(vdt, min(ivec2(p), textureSize(vdt, 0) - 1), 0).xy;
    o_colour = vec4(abs(v.x) / P.most, abs(v.y) / P.most, length(v) / P.most, 1.0);
    return;
  }
  vec2 vmax = texelFetch(mostt, min(ivec2(p) / int(P.tile), textureSize(mostt, 0) - 1), 0).xy;  // (amd-6: each fetch inside)
  float lmax = length(vmax);
  if (lmax < 0.5) { discard; }
  vec4 cp = texelFetch(colour, min(ivec2(p), textureSize(colour, 0) - 1), 0);
  vec4 vdp = texelFetch(vdt, min(ivec2(p), textureSize(vdt, 0) - 1), 0);
  float lvp = max(length(vdp.xy), 0.5);
  float zp = vdp.z;
  // the pixel's own direction as the second, at the neighbourhood's length, unless it barely moves against it
  vec2 valt = (lvp * 2.0 > lmax) ? vdp.xy * (lmax / lvp) : vmax;
  float sc = max(floor(min(float(P.taps), lmax * 0.5)), 1.0);
  float dt = 1.0 / sc;
  float toffs = (noise(p + float(P.frame & 63u) * 5.588238) - 0.5) * dt;
  vec2 inv = 1.0 / vec2(P.size);
  float t = 1.0 - dt * 0.5;
  uint n = 0u;
  float lbg = max(lvp, 1.0);  // a sample behind the pixel counts at the pixel's own blur (Unity's l_v_bg)
  vec4 acc = vec4(0.0);
)";
const char* const kGatherTail = R"(
  acc += vec4(cp.rgb, 1.0) * (1.2 / (lbg * sc * 2.0));
  o_colour = vec4(acc.rgb / acc.a, cp.a);
}
)";

// the loop with `pairs` pairs of taps fetched before they are weighed (pair k's taps go along valt when k is odd)
std::string gather_loop(uint32_t pairs) {
  std::string o = "  for (;;) {\n    if (t <= dt * 0.25) { break; }\n";
  const char* L = "abcdefgh";
  for (uint32_t i = 0; i < pairs; ++i) {
    const std::string a(1, L[i]);
    if (i == 0)
      o += "    float ta = t;\n";
    else
      o += "    float t" + a + " = t" + std::string(1, L[i - 1]) + " - dt;\n    bool h" + a + " = !(t" + a + " <= dt * 0.25);\n";
  }
  o += "    t = t" + std::string(1, L[pairs - 1]) + " - dt;\n";
  for (uint32_t i = 0; i < pairs; ++i)
    o += "    vec2 v" + std::string(1, L[i]) + " = ((n + " + std::to_string(i) + "u) & 1u) != 0u ? valt : vmax;\n";
  o += "    n = n + " + std::to_string(pairs) + "u;\n";
  for (uint32_t i = 0; i < pairs; ++i) {
    const std::string a(1, L[i]), j0 = std::to_string(2 * i), j1 = std::to_string(2 * i + 1);
    o += "    float s" + j0 + " = t" + a + " + toffs;\n    float s" + j1 + " = -t" + a + " + toffs;\n";
    o += "    vec2 q" + j0 + " = p + v" + a + " * s" + j0 + ";\n    vec2 q" + j1 + " = p + v" + a + " * s" + j1 + ";\n";
  }
  for (uint32_t j = 0; j < 2 * pairs; ++j)
    o += "    vec3 c" + std::to_string(j) + " = textureLod(colour, q" + std::to_string(j) + " * inv, 0.0).rgb;\n";
  for (uint32_t j = 0; j < 2 * pairs; ++j)
    o += "    vec4 d" + std::to_string(j) + " = vd_at(q" + std::to_string(j) + ");\n";
  std::string close;
  for (uint32_t i = 0; i < pairs; ++i) {
    const std::string a(1, L[i]), ind(4 + 2 * i, ' ');
    if (i > 0)
      o += std::string(4 + 2 * (i - 1), ' ') + "if (h" + a + ") {\n", close = std::string(4 + 2 * (i - 1), ' ') + "}\n" + close;
    for (uint32_t k = 0; k < 2; ++k) {
      const std::string j = std::to_string(2 * i + k);
      o += ind + "if (!outside(q" + j + ")) { acc += vec4(c" + j + ", 1.0) * tap_w(d" + j + ", s" + j + ", t" + a + ", zp, lbg, lmax); }\n";
    }
  }
  return o + close + "  }\n";
}

std::string replace_all(std::string s, const std::string& what, const std::string& with) {
  for (std::size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + with.size()))
    s.replace(at, what.size(), with);
  return s;
}

struct Own {  // an image of the pass's own, at the target's size
  vk::Img img{};
  uint32_t width = 0, height = 0;
  VkFormat format = VK_FORMAT_UNDEFINED;
};
struct State {
  bool failed = false;
  VkSampler nearest = VK_NULL_HANDLE, linear = VK_NULL_HANDLE;
  VkDescriptorSetLayout prepSet = VK_NULL_HANDLE, tileSet = VK_NULL_HANDLE, drawSet = VK_NULL_HANDLE;
  VkPipelineLayout prepLayout = VK_NULL_HANDLE, tileLayout = VK_NULL_HANDLE, drawLayout = VK_NULL_HANDLE;
  // made for the inputs' samples (prep) and the target's format and samples (the gather)
  VkSampleCountFlagBits prepSamples = VkSampleCountFlagBits(0);
  VkFormat drawFormat = VK_FORMAT_UNDEFINED;
  VkSampleCountFlagBits drawSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipeline prep = VK_NULL_HANDLE, tiles = VK_NULL_HANDLE, draw = VK_NULL_HANDLE;
  Own vd, blocks, most, copy;
  bool fresh = false;  // (the own images not yet in GENERAL)
};
State s;

bool make_layouts(const Device& d) {
  if (s.drawLayout != VK_NULL_HANDLE)
    return true;
  constexpr auto CIS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  s.nearest = vk::make_sampler(d, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
  s.linear = vk::make_sampler(d, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
  s.prepSet = push_layout(d, {CIS, CIS, SI, SI}, VK_SHADER_STAGE_COMPUTE_BIT);  // (each step's inputs pushed at it)
  s.tileSet = push_layout(d, {CIS, SI}, VK_SHADER_STAGE_COMPUTE_BIT);
  s.drawSet = push_layout(d, {CIS, CIS, CIS}, VK_SHADER_STAGE_FRAGMENT_BIT);
  s.prepLayout = pipeline_layout(d, {s.prepSet}, sizeof(Params), VK_SHADER_STAGE_COMPUTE_BIT);
  s.tileLayout = pipeline_layout(d, {s.tileSet}, sizeof(Params), VK_SHADER_STAGE_COMPUTE_BIT);
  s.drawLayout = pipeline_layout(d, {s.drawSet}, sizeof(Params), VK_SHADER_STAGE_FRAGMENT_BIT);
  return s.nearest && s.linear && s.prepSet && s.tileSet && s.drawSet && s.prepLayout && s.tileLayout && s.drawLayout;
}

std::string with_head(const char* body) { return std::string("#version 460\n") + kParams + body; }

bool make_pipelines(const Device& d, VkSampleCountFlagBits samples, VkFormat format) {
  if (s.prepSamples != samples) {
    if (s.prep)
      destroy_pipeline(d, s.prep);
    const bool ms = samples != VK_SAMPLE_COUNT_1_BIT;
    std::string code = replace_all(with_head(kPrep), "MOTION_T", ms ? "sampler2DMS" : "sampler2D");
    code = replace_all(code, "DEPTH_T", ms ? "sampler2DMS" : "sampler2D");
    s.prep = compute(d, "motion blur: pixels", code, s.prepLayout);
    s.prepSamples = samples;
  }
  if (!s.tiles)
    s.tiles = compute(d, "motion blur: tiles", with_head(kTiles), s.tileLayout);
  if (s.drawFormat != format || s.drawSamples != samples) {  // (gpu-1 piece 1: the gather's sample count is its pipeline's own)
    if (s.draw)
      destroy_pipeline(d, s.draw);
    s.draw = fullscreen(d, "motion blur: gather", with_head(kGatherHead) + gather_loop(Pairs) + kGatherTail, s.drawLayout, format,
                        nullptr, samples);
    s.drawFormat = format, s.drawSamples = samples;
  }
  return s.prep && s.tiles && s.draw;
}

void remake(const Device& d, Own& o, VkFormat f, uint32_t w, uint32_t h, VkImageUsageFlags usage) {
  if (o.img.i != VK_NULL_HANDLE)  // (render1-vk13: a frame in flight may read it: let go with the retire list)
    vk::retire([dp = &d, img = o.img]() mutable { vk::destroy(*dp, img); });
  o.img = vk::image(d, f, w, h, usage, VK_IMAGE_ASPECT_COLOR_BIT);
  o.width = w, o.height = h, o.format = f;
}

void make_images(const Device& d, const Inputs& in, uint32_t tile) {
  const uint32_t w = in.target.width, h = in.target.height;
  const bool wantCopy = in.source.view == VK_NULL_HANDLE;
  if (s.vd.width == w && s.vd.height == h && s.most.width == (w + tile - 1) / tile &&
      (!wantCopy || (s.copy.img.i != VK_NULL_HANDLE && s.copy.format == in.target.format)))
    return;
  // (render1-vk13: no idle wait; the old images go with the retire list, remake)
  const auto storage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  remake(d, s.vd, VK_FORMAT_R16G16B16A16_SFLOAT, w, h, storage);
  remake(d, s.blocks, VK_FORMAT_R16G16B16A16_SFLOAT, (w + 7) / 8, (h + 7) / 8, storage);
  remake(d, s.most, VK_FORMAT_R16G16B16A16_SFLOAT, (w + tile - 1) / tile, (h + tile - 1) / tile, storage);
  if (wantCopy)
    remake(d, s.copy, in.target.format, w, h, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
  s.fresh = true;
}

} // namespace

uint32_t tile_for(uint32_t height, int lines) noexcept {
  const uint32_t tall = lines > 0 && lines < 528 ? static_cast<uint32_t>(std::lround(static_cast<double>(height) * 528.0 / lines)) : height;
  return 8u * std::clamp<uint32_t>((tall + 128u) / 256u, 2u, 10u);
}

bool record(const Device& d, VkCommandBuffer cb, const Inputs& in, const Params& p) noexcept {
  if (s.failed)
    return false;
  const bool hasSource = in.source.view != VK_NULL_HANDLE;
  if (!make_layouts(d) || !make_pipelines(d, in.target.samples, in.target.format) || p.tile == 0) {
    s.failed = true;
    std::fprintf(stderr, "aurora: vk motion blur: its pipelines NOT made: off\n");
    return false;
  }
  make_images(d, in, p.tile);
  const VkImageView colour = hasSource ? in.source.view : s.copy.img.v;
  const uint32_t w = in.target.width, h = in.target.height;
  if (s.fresh) {
    for (const Own* o : {&s.vd, &s.blocks, &s.most})
      vk::barrier(cb, o->img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    s.fresh = false;
  }
  to_read(cb, {&in.motion, &in.depth, &in.source}, false);  // (render1-vk79, D5: one barrier)
  if (!hasSource)
    take(cb, in.target, s.copy.img.i);  // (the picture read: a copy of the target, which the gather writes; MSAA: resolved)
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, in.target.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  shader_barrier(cb);  // (the last picture's gather read the own images this one writes)
  vk::vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.prep);
  push_set(d, cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.prepLayout, 0, s.prepSet,
           {sampled(in.motion.view, s.nearest), sampled(in.depth.view, s.nearest), storage_image(s.vd.img.v), storage_image(s.blocks.img.v)});
  vk::vkCmdPushConstants(cb, s.prepLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p);
  vk::vkCmdDispatch(cb, (w + 7) / 8, (h + 7) / 8, 1);
  shader_barrier(cb);
  const uint32_t tx = (w + p.tile - 1) / p.tile, ty = (h + p.tile - 1) / p.tile;
  vk::vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.tiles);
  push_set(d, cb, VK_PIPELINE_BIND_POINT_COMPUTE, s.tileLayout, 0, s.tileSet,
           {sampled(s.blocks.img.v, s.nearest, VK_IMAGE_LAYOUT_GENERAL), storage_image(s.most.img.v)});
  vk::vkCmdPushConstants(cb, s.tileLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p);
  vk::vkCmdDispatch(cb, (tx + 7) / 8, (ty + 7) / 8, 1);
  shader_barrier(cb);
  begin_draw(d, cb, in.target, s.draw);
  push_set(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.drawLayout, 0, s.drawSet,
           {sampled(colour, s.linear), sampled(s.vd.img.v, s.nearest, VK_IMAGE_LAYOUT_GENERAL),
            sampled(s.most.img.v, s.nearest, VK_IMAGE_LAYOUT_GENERAL)});
  vk::vkCmdPushConstants(cb, s.drawLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof p, &p);
  vk::vkCmdDraw(cb, 3, 1, 0, 0);
  end_draw(cb);
  if (in.target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, in.target.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, in.target.layout);
  to_read(cb, {&in.motion, &in.depth, &in.source}, true);
  return true;
}

void shutdown(const Device& d) noexcept {
  for (VkPipeline p : {s.prep, s.tiles, s.draw})
    if (p)
      destroy_pipeline(d, p);
  for (Own* o : {&s.vd, &s.blocks, &s.most, &s.copy})
    if (o->img.i != VK_NULL_HANDLE)
      vk::destroy(d, o->img);
  for (VkPipelineLayout l : {s.prepLayout, s.tileLayout, s.drawLayout})
    if (l)
      vk::vkDestroyPipelineLayout(d.dev, l, nullptr);
  for (VkDescriptorSetLayout l : {s.prepSet, s.tileSet, s.drawSet})
    if (l)
      vk::vkDestroyDescriptorSetLayout(d.dev, l, nullptr);
  for (VkSampler x : {s.nearest, s.linear})
    if (x)
      vk::vkDestroySampler(d.dev, x, nullptr);
  s = State{};
}

// ---- the frame's hook ----
namespace {
std::mutex s_hookLock;
uint32_t s_hook = 0;
bool s_hooked = false;
uint32_t s_frame = 0;

uint64_t s_runs = 0, s_blurred = 0;
void hook(void*, VkCommandBuffer cb, vk::EfbView& efb, uint64_t frameId) {
  const bool blurred = on_world_drawn(vk::device(), cb, efb);
  efb.colorDrawn |= blurred;  // (render1-vk79, D2: the gather wrote the EFB: its resolve stale from here)
  s_blurred += blurred, ++s_runs;
  if (s_runs <= 3 || s_runs % 600 == 0)  // (the hook's proof in the log: the first runs, then now and then)
    std::fprintf(stderr, "aurora: vk motion blur: the WorldDrawn hook ran %llu times, blurred %llu (frame %llu: posted %d cut %d shutter %.4f, "
                 "motion target %s)\n", (unsigned long long)s_runs, (unsigned long long)s_blurred, (unsigned long long)frameId,
                 efb.post.posted ? 1 : 0, efb.post.cut ? 1 : 0, efb.post.shutter, efb.motion.i != VK_NULL_HANDLE ? "yes" : "none");
}
} // namespace

void attach() noexcept {
  const std::lock_guard lock{s_hookLock};
  if (s_hooked)
    return;
  s_hook = vk::add_frame_hook(vk::FramePoint::WorldDrawn, hook, nullptr);
  s_hooked = true;
}

void detach() noexcept {
  const std::lock_guard lock{s_hookLock};
  if (!s_hooked)
    return;
  vk::remove_frame_hook(s_hook);
  s_hooked = false;
}

bool on_world_drawn(const Device& d, VkCommandBuffer cb, const vk::EfbView& efb, int lines) noexcept {
  const vk::FramePost& n = efb.post;
  const uint32_t w = efb.extent.width, h = efb.extent.height;
  // (mblur.cpp write_params: none for a cut, no shutter or no time)
  if (!n.posted || n.cut || !(n.shutter > 0) || !(n.fields > 0) || efb.color.i == VK_NULL_HANDLE || efb.depth.i == VK_NULL_HANDLE ||
      efb.motion.i == VK_NULL_HANDLE || w == 0 || h == 0)
    return false;
  if (lines <= 0)
    lines = static_cast<int>(vi::configured_fb_size().y);
  static const bool show = [] {
    const char* v = std::getenv("AURORA_MBLUR_SHOW");
    return v != nullptr && v[0] == '1';
  }();
  Params p;
  p.scale = static_cast<float>(0.5 * std::min(n.shutter, 0.1f) / (std::min(n.fields, 8.f) * (1001.0 / 60000.0)));
  p.tile = tile_for(h, lines);
  p.most = static_cast<float>(p.tile);
  p.frame = s_frame++;
  if (n.rectKnown && n.rect[2] > 0 && n.rect[3] > 0) {
    p.rect[0] = static_cast<float>(std::max(n.rect[0], 0));
    p.rect[1] = static_cast<float>(std::max(n.rect[1], 0));
    p.rect[2] = static_cast<float>(std::min<int>(n.rect[0] + n.rect[2], static_cast<int>(w)));
    p.rect[3] = static_cast<float>(std::min<int>(n.rect[1] + n.rect[3], static_cast<int>(h)));
  } else {
    p.rect[2] = static_cast<float>(w), p.rect[3] = static_cast<float>(h);
  }
  p.size[0] = w, p.size[1] = h;
  p.show = show ? 1u : 0u;
  const auto samples = static_cast<VkSampleCountFlagBits>(efb.samples == 0 ? 1u : efb.samples);
  const auto use = [&](const vk::Img& i, VkFormat f, VkImageLayout layout, VkImageAspectFlags aspect) {
    vkpost::Use u;
    u.image = i.i, u.view = i.v, u.layout = layout, u.aspect = aspect, u.format = f, u.width = w, u.height = h, u.samples = samples;
    return u;
  };
  Inputs in;
  in.target = use(efb.color, efb.colorFormat, efb.colorLayout, VK_IMAGE_ASPECT_COLOR_BIT);
  in.depth = use(efb.depth, efb.depthFormat, efb.depthLayout, VK_IMAGE_ASPECT_DEPTH_BIT);
  in.motion = use(efb.motion, efb.motionFormat, efb.motionLayout, VK_IMAGE_ASPECT_COLOR_BIT);
  // (render1-vk79, D2 + D3) MSAA: the gather reads the pass's own end resolve (EfbView::resolved, fresh), not a resolve of its own
  // (8-bit and RGBA16F alike: held-clock pairs at SDR and at HDR, the same pictures as the blur's own resolve)
  if (efb.resolved.i != VK_NULL_HANDLE && samples != VK_SAMPLE_COUNT_1_BIT) {
    in.source = use(efb.resolved, efb.colorFormat, efb.resolvedLayout, VK_IMAGE_ASPECT_COLOR_BIT);
    in.source.samples = VK_SAMPLE_COUNT_1_BIT;
  }
  return record(d, cb, in, p);  // (each image given back in its layout: the EfbView's layouts stay as they came)
}
} // namespace aurora::gx::mblur_vk
