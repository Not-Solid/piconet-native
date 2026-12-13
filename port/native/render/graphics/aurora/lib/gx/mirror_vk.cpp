// MIRROR MODE's picture on Vulkan (mirror_vk.hpp): the frame's encoder task and its one pass.
#include "mirror_vk.hpp"

#include "fifo.hpp"
#include "post_vk.hpp"
#include "../vk/frame.hpp"

#include <aurora/gfx.hpp>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

namespace aurora::gx::mirror {
namespace {
using namespace vkpost;

struct Payload {
  uint32_t columns = 0;
};
// the pass's numbers (push constants): the rectangle (x0, y0, x1, y1, render pixels) and its columns
struct Params {
  float rect[4]{};
  uint32_t columns = 1;
  uint32_t pad[3]{};
};
static_assert(sizeof(Params) == 32);

const char* const kFragment = R"(#version 460
layout(push_constant) uniform Params { vec4 rect; uint columns; uint p0; uint p1; uint p2; } P;
layout(set = 0, binding = 0) uniform sampler2D colour;
layout(location = 0) out vec4 o_colour;
void main() {
  vec2 c = gl_FragCoord.xy;
  if (any(lessThan(c, P.rect.xy)) || any(greaterThanEqual(c, P.rect.zw))) { discard; }
  // (the columns as columns_of() cuts them for the depth: whole pixels, the last one taking what is left)
  float n = float(max(P.columns, 1u));
  float w = floor((P.rect.z - P.rect.x) / n);
  float k = min(floor((c.x - P.rect.x) / w), n - 1.0);
  float x0 = P.rect.x + k * w;
  float x1 = k == n - 1.0 ? P.rect.z : x0 + w;
  // (the pixel's centre mirrored about its column's middle: x0 + x1 - c.x, a pixel's own centre again)
  float sx = x0 + x1 - c.x;
  ivec2 at = clamp(ivec2(int(floor(sx)), int(c.y)), ivec2(0), textureSize(colour, 0) - 1);
  o_colour = texelFetch(colour, at, 0);
}
)";

struct State {
  bool failed = false;
  VkSampler nearest = VK_NULL_HANDLE;
  VkDescriptorSetLayout set = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkPipeline draw = VK_NULL_HANDLE;
  VkFormat drawFormat = VK_FORMAT_UNDEFINED;
  VkSampleCountFlagBits drawSamples = VK_SAMPLE_COUNT_1_BIT;
  vk::Img copy{};
  uint32_t width = 0, height = 0;
  VkFormat copyFormat = VK_FORMAT_UNDEFINED;
  vk::Img depth{};  // the depth's copy (the EFB's format and samples)
  uint32_t depthWidth = 0, depthHeight = 0, depthSamples = 0;
  VkFormat depthFormat = VK_FORMAT_UNDEFINED;
  std::vector<VkImageCopy> columns;  // (the depth's copy back: one region a pixel column)
};
State s;
std::atomic<gfx::EncoderTaskId> s_task{gfx::InvalidEncoderTask};
std::atomic<uint64_t> s_pushed{0}, s_drawn{0};

bool make(const vk::Dev& d, VkFormat format, VkSampleCountFlagBits samples) {
  if (s.layout == VK_NULL_HANDLE) {
    s.nearest = vk::make_sampler(d, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    s.set = push_layout(d, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}, VK_SHADER_STAGE_FRAGMENT_BIT);
    s.layout = pipeline_layout(d, {s.set}, sizeof(Params), VK_SHADER_STAGE_FRAGMENT_BIT);
  }
  if (!s.nearest || !s.set || !s.layout)
    return false;
  if (s.draw == VK_NULL_HANDLE || s.drawFormat != format || s.drawSamples != samples) {
    if (s.draw)  // (a format or MSAA change: a frame in flight may still use the old one)
      vk::retire([dp = &d, old = s.draw] { destroy_pipeline(*dp, old); });
    s.draw = fullscreen(d, "mirror", kFragment, s.layout, format, nullptr, samples);
    s.drawFormat = format, s.drawSamples = samples;
  }
  return s.draw != VK_NULL_HANDLE;
}

void make_copy(const vk::Dev& d, VkFormat format, uint32_t w, uint32_t h) {
  if (s.copy.i != VK_NULL_HANDLE && s.width == w && s.height == h && s.copyFormat == format)
    return;
  if (s.copy.i != VK_NULL_HANDLE)  // (a frame in flight may read it: let go with the retire list)
    vk::retire([dp = &d, img = s.copy]() mutable { vk::destroy(*dp, img); });
  s.copy = vk::image(d, format, w, h, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  s.width = w, s.height = h, s.copyFormat = format;
}

bool has_stencil(VkFormat f) { return f == VK_FORMAT_D32_SFLOAT_S8_UINT || f == VK_FORMAT_D24_UNORM_S8_UINT; }

// THE DEPTH, MIRRORED as the colour is (what is drawn after the world and tests its depth, the name tags first, meets the world
// where it is shown): a copy of the depth aspect, then copied back one pixel column at a time, each to its mirrored place
// (vkCmdCopyImage: depth and MSAA alike, the same format and samples; no shader writes depth). The stencil is left as drawn.
void mirror_depth(const vk::Dev& d, VkCommandBuffer cb, vk::EfbView& efb, const Params& n, uint32_t w, uint32_t h, uint32_t samples) {
  // (no depth, or one never drawn: nothing to mirror, and UNDEFINED is no layout to give it back in)
  if (efb.depth.i == VK_NULL_HANDLE || efb.depthFormat == VK_FORMAT_UNDEFINED || efb.depthLayout == VK_IMAGE_LAYOUT_UNDEFINED)
    return;
  const VkImageAspectFlags whole = VK_IMAGE_ASPECT_DEPTH_BIT | (has_stencil(efb.depthFormat) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u);
  if (s.depth.i == VK_NULL_HANDLE || s.depthWidth != w || s.depthHeight != h || s.depthSamples != samples || s.depthFormat != efb.depthFormat) {
    if (s.depth.i != VK_NULL_HANDLE)
      vk::retire([dp = &d, img = s.depth]() mutable { vk::destroy(*dp, img); });
    s.depth = vk::image(d, efb.depthFormat, w, h, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_DEPTH_BIT, static_cast<VkSampleCountFlagBits>(samples));
    s.depthWidth = w, s.depthHeight = h, s.depthSamples = samples, s.depthFormat = efb.depthFormat;
  }
  const vk::Move in[2] = {{efb.depth.i, whole, efb.depthLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL},
                          {s.depth.i, whole, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL}};
  vk::barriers(cb, in, 2);
  VkImageCopy all{};
  all.srcSubresource = all.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
  all.extent = {w, h, 1};
  vk::vkCmdCopyImage(cb, efb.depth.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.depth.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &all);
  const vk::Move swap[2] = {{s.depth.i, whole, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL},
                            {efb.depth.i, whole, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL}};
  vk::barriers(cb, swap, 2);
  const int32_t x0 = static_cast<int32_t>(n.rect[0]), x1 = static_cast<int32_t>(n.rect[2]);
  const int32_t y0 = static_cast<int32_t>(n.rect[1]), y1 = static_cast<int32_t>(n.rect[3]);
  const int32_t cols = static_cast<int32_t>(std::max(n.columns, 1u)), cw = (x1 - x0) / cols;
  s.columns.clear();
  for (int32_t k = 0; k < cols && cw > 0 && y1 > y0; ++k) {
    const int32_t a = x0 + k * cw, b = k == cols - 1 ? x1 : a + cw;
    for (int32_t x = a; x < b; ++x) {
      VkImageCopy r{};
      r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
      r.srcOffset = {a + b - 1 - x, y0, 0}, r.dstOffset = {x, y0, 0};
      r.extent = {1, static_cast<uint32_t>(y1 - y0), 1};
      s.columns.push_back(r);
    }
  }
  if (!s.columns.empty())
    vk::vkCmdCopyImage(cb, s.depth.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, efb.depth.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       static_cast<uint32_t>(s.columns.size()), s.columns.data());
  vk::barrier(cb, efb.depth.i, whole, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, efb.depthLayout);
}

// THE TASK (the backend's walk, at the task's place; again in every picture between)
void run(void*, VkCommandBuffer cb, vk::EfbView& efb, const void* data, uint32_t size, uint64_t frameId) {
  if (s.failed || size < sizeof(Payload) || efb.color.i == VK_NULL_HANDLE)
    return;
  Payload p;
  std::memcpy(&p, data, sizeof p);
  const uint32_t w = efb.extent.width, h = efb.extent.height;
  if (p.columns == 0 || w == 0 || h == 0)
    return;
  const vk::Dev& d = vk::device();
  const auto samples = static_cast<VkSampleCountFlagBits>(efb.samples == 0 ? 1u : efb.samples);
  if (!make(d, efb.colorFormat, samples)) {
    s.failed = true;
    std::fprintf(stderr, "aurora: mirror: its pipeline NOT made: the picture stays as drawn\n");
    return;
  }
  make_copy(d, efb.colorFormat, w, h);
  Params n;
  n.columns = std::min<uint32_t>(p.columns, 2u);
  const vk::FramePost& post = efb.post;
  if (post.rectKnown && post.rect[2] > 0 && post.rect[3] > 0) {
    n.rect[0] = static_cast<float>(std::max(post.rect[0], 0));
    n.rect[1] = static_cast<float>(std::max(post.rect[1], 0));
    n.rect[2] = static_cast<float>(std::min<int>(post.rect[0] + post.rect[2], static_cast<int>(w)));
    n.rect[3] = static_cast<float>(std::min<int>(post.rect[1] + post.rect[3], static_cast<int>(h)));
  } else {
    n.rect[2] = static_cast<float>(w), n.rect[3] = static_cast<float>(h);
  }
  Use target;
  target.image = efb.color.i, target.view = efb.color.v, target.layout = efb.colorLayout, target.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
  target.format = efb.colorFormat, target.width = w, target.height = h, target.samples = samples;
  take(cb, target, s.copy.i);  // (the picture read: a copy of the EFB's colour, MSAA resolved; left in READ_ONLY_OPTIMAL)
  if (target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, target.image, VK_IMAGE_ASPECT_COLOR_BIT, target.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  begin_draw(d, cb, target, s.draw);
  push_set(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, s.set, {sampled(s.copy.v, s.nearest)});
  vk::vkCmdPushConstants(cb, s.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof n, &n);
  vk::vkCmdDraw(cb, 3, 1, 0, 0);
  end_draw(cb);
  if (target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    vk::barrier(cb, target.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, target.layout);
  efb.colorDrawn = true;  // (the EFB drawn into: its resolve stale from here)
  mirror_depth(d, cb, efb, n, w, h, static_cast<uint32_t>(samples));
  const uint64_t drawn = s_drawn.fetch_add(1, std::memory_order_relaxed) + 1;
  if (drawn <= 2 || drawn % 3600 == 0)
    std::fprintf(stderr, "aurora: mirror: drawn %llu times (frame %llu: %u column%s, %.0f,%.0f to %.0f,%.0f of %ux%u)\n",
                 static_cast<unsigned long long>(drawn), static_cast<unsigned long long>(frameId), n.columns, n.columns == 1 ? "" : "s",
                 n.rect[0], n.rect[1], n.rect[2], n.rect[3], w, h);
}
}  // namespace

void post(uint32_t columns) noexcept {
  if (columns == 0)
    return;
  gfx::EncoderTaskId t = s_task.load(std::memory_order_acquire);
  if (t == gfx::InvalidEncoderTask) {
    t = gfx::register_encoder_task_type({.label = "Mirror", .again = true});
    vk::set_task_run(t, &run, nullptr);
    s_task.store(t, std::memory_order_release);
  }
  const Payload p{.columns = columns};
  const fifo::HoldDrain hold;  // (from inside the stream: no drain of it)
  if (gfx::push_encoder_task(t, &p, sizeof p) && s_pushed.fetch_add(1, std::memory_order_relaxed) == 0)
    std::fprintf(stderr, "aurora: mirror: the host's first mirrored frame (%u column%s)\n", columns, columns == 1 ? "" : "s");
}

void shutdown() noexcept {
  const vk::Dev& d = vk::device();
  if (s.draw)
    destroy_pipeline(d, s.draw);
  if (s.copy.i != VK_NULL_HANDLE)
    vk::destroy(d, s.copy);
  if (s.depth.i != VK_NULL_HANDLE)
    vk::destroy(d, s.depth);
  if (s.layout)
    vk::vkDestroyPipelineLayout(d.dev, s.layout, nullptr);
  if (s.set)
    vk::vkDestroyDescriptorSetLayout(d.dev, s.set, nullptr);
  if (s.nearest)
    vk::vkDestroySampler(d.dev, s.nearest, nullptr);
  s = State{};
}
}  // namespace aurora::gx::mirror
