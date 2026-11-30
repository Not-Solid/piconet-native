#pragma once
// The scene load on Vulkan (render1-vk4; sload.hpp is the Dawn one and says what the look is). The same passes and the same numbers:
//  - load(): the look, one full-screen draw over the target: the picture so far (its own copy; MSAA: resolved) and its depth;
//  - measure(): the farthest drawn thing inside the horizon (one compute pass after a load's draw, into word `k` of a small ring
//    the host reads once that frame's submit is done: measured(k));
//  - keep() / lay(): the HUD's share (the picture at the world's place kept, then laid back over by 1 - the share).
// It takes images and writes one; each input is given back in the caller's layout.
#include "post_vk.hpp"

namespace aurora::gx::sload_vk {
constexpr uint32_t Machines = 30;
// The numbers (sload.cpp Params, the same words)
struct Params {
  float vp[4];        // left, top, 1 / width, 1 / height
  float pxy[4];       // 1 / p0, p1, 1 / p2, p3
  float pz[4];        // p4, p5, the depth range's least, 1 / its span
  float body[3][4];   // view -> the anchor's body frame
  float world[3][4];  // view -> world
  float anchorAt[4];  // the anchor's place in the view; w: 1 / reach
  float floorAt[4];   // y: the void's floor under the anchor, its body frame (render1-vk121: the host's box[1]; no box is kept real)
  float time[4];      // clock, sweep, power, the edge's grain (seconds)
  float steps[4];     // violet, blue, colour, dim
  float misc[4];      // the void's light, the void's points, 0, a seed
  float toneVoid[4], toneViolet[4], toneBlue[4];
  float travel[4];
  float sky[4];
};

struct Inputs {
  vkpost::Use target;   // written (COLOR_ATTACHMENT and TRANSFER_SRC usage)
  vkpost::Use depth;
  vkpost::Use resolve;  // (optional) an MSAA target's resolved picture, made again by the draw
};
// The look; its numbers in slot `slot` of the ring (the caller's count: a slot a picture, 64 in all)
bool load(const vkpost::Device& d, VkCommandBuffer cb, const Inputs& in, const Params& p, uint32_t slot) noexcept;
// After load() in the same command buffer, with its slot: the farthest drawn thing into word k (0..3); read once that submit is
// done (a float >= 0; -1 none)
constexpr uint32_t Reads = 4;
bool measure(const vkpost::Device& d, VkCommandBuffer cb, const Inputs& in, uint32_t slot, uint32_t k) noexcept;
float measured(uint32_t k) noexcept;
// (render1-vk135) THE MACHINE's OWN LOAD: after keep() took the picture without the machine and the machine's own draws were drawn,
// every pixel they changed is shaded by the same look on the machine's clock (its distance from the machine's centre), its void
// being the kept picture: the machine dissolves into what is behind it. One full-screen draw; its numbers in slot `slot`
bool machine(const vkpost::Device& d, VkCommandBuffer cb, const Inputs& in, const Params& p, uint32_t slot) noexcept;
// (render1-vk135) the depth as it is now (sample 0) kept for machine(): a pixel whose depth its draws did not change is see-through
// over something else (its shadow and glow on the road, its glass): faded, not built
bool keep_depth(const vkpost::Device& d, VkCommandBuffer cb, const Inputs& in) noexcept;
// The picture as it is now kept (keep), and laid back over the target by 1 - share (lay)
bool keep(const vkpost::Device& d, VkCommandBuffer cb, const vkpost::Use& target) noexcept;
bool lay(const vkpost::Device& d, VkCommandBuffer cb, const vkpost::Use& target, float share, const vkpost::Use* resolve = nullptr) noexcept;
// (render1-vk22) AHEAD: every pipeline of the pass (the look, the machine's look, the measure, the lay) made now for the EFB as it is (its samples, its
// format), so a load never makes one; nothing made when they are there already. The number made
// (0: none needed; -1: failed)
int prepare(const vkpost::Device& d, VkSampleCountFlagBits samples, VkFormat format) noexcept;
uint32_t pipelines_made() noexcept;  // (since the start, every remake counted)
void shutdown(const vkpost::Device& d) noexcept;  // (the device idle)
} // namespace aurora::gx::sload_vk
