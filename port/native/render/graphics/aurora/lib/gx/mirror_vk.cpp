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
  float w = (P.rect.z - P.rect.x) / float(max(P.columns, 1u));
  float k = min(floor((c.x - P.rect.x) / w), float(max(P.columns, 1u) - 1u));
  float x0 = P.rect.x + k * w;
  // (the pixel's centre mirrored about its column's middle: x0 + (x0 + w) - c.x, a pixel's own centre again)
  float sx = 2.0 * x0 + w - c.x;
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
    if (s.draw)
      destroy_pipeline(d, s.draw);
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
  if (s.layout)
    vk::vkDestroyPipelineLayout(d.dev, s.layout, nullptr);
  if (s.set)
    vk::vkDestroyDescriptorSetLayout(d.dev, s.set, nullptr);
  if (s.nearest)
    vk::vkDestroySampler(d.dev, s.nearest, nullptr);
  s = State{};
}
}  // namespace aurora::gx::mirror
