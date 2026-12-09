#pragma once
// THE DRAWS' DESCRIPTOR SETS AND PIPELINE LAYOUTS ON THE VULKAN BACKEND (render1-vk7, groups E / F). ONE mechanism for every
// pipeline whose text declares its own bindings (the engine's batch forms): its layout is READ FROM ITS TEXT (the GLSL the
// generator's GLSL declares: each `layout(set = S, binding = B)` and what it declares), one VkDescriptorSetLayout a distinct set
// shape, one VkPipelineLayout a distinct text shape; a uniform buffer of set 0 is a DYNAMIC uniform (the core's camera record,
// offset record * kRecordBytes). What a set binds is DATA held by our own ids: a CONTENT (binding n's handle: a VkSampler, a
// VkImageView or a whole VkBuffer), interned by its handles, made where the engine makes its resources (no Dawn object named).
// (render1-vk77, C2) A draw's set is made from (its pipeline's set layout, the content id) ONCE and KEPT across frames: a content
// lives until one of its handles is let go (device.cpp destroy calls forget: the content is dead from then, a new content of the
// same handle values is a new id); the dead contents' sets are let go at the next true frame's frame_begin, through the retire
// list (after every frame that may bind them). Asked of a dead content: no set (the draw is not drawn, counted "no set").
// Threads: content ids, forget: any thread (g_contentLock). Layouts: any thread (the pipeline makers). Sets: the render worker
// alone makes, keeps, reads and lets go of them (no lock): a draw's set is an index by its content id and a compare a layout.
#include "device.hpp"

#include <cstdint>
#include <string>

namespace aurora::vk::sets {
constexpr uint32_t kMost = 16;  // bindings a set
struct Content {
  uint64_t h[kMost]{};         // binding n's handle (VkSampler / VkImageView / VkBuffer as its 64 bits); 0: the backend's stand-in.
                               // (render1-vk38) an ARRAY binding b of N elements takes h[b .. b + N - 1], element i at h[b + i]
  uint64_t uniformRange = 0;   // a uniform buffer's range (its dynamic offset moves it)
};
uint64_t id_of(const Content& c) noexcept;  // (one id a content, never 0)
const Content* content(uint64_t id) noexcept;

// A pipeline layout read from a text's two stages (GLSL); `sets` its set count, `dynamic` the dynamic offsets set 0 takes
struct Layout {
  VkPipelineLayout layout = VK_NULL_HANDLE;
  uint32_t sets = 0, dynamic = 0;
  VkDescriptorSetLayout set[4]{};
  uint64_t shape[4]{};             // (a set's shape key; 0: the set is empty, nothing bound there)
  VkDescriptorType type[4][kMost]{};
  uint32_t used[4]{};              // (bit n: binding n declared)
  uint32_t arrays[4]{};            // (bit n: binding n is a 2D ARRAY image: its stand-in is the array one)
  uint8_t count[4][kMost]{};       // (render1-vk38: binding n's descriptor count: an array binding's N, else 1)
  // (render1-vk93) bit s: set s is THE TEXTURE TABLE (table.hpp: binding 0, a 2D array of tableCount views past kMost): its set
  // is the table's own version, never a content's
  uint32_t table = 0, tableCount[4]{};
};
const Layout* layout_of(const Dev& d, const std::string& vert, const std::string& frag) noexcept;

// (the render worker) the stand-ins of a content's empty handles, by descriptor type
struct StandIns {
  VkImageView image = VK_NULL_HANDLE, imageArray = VK_NULL_HANDLE;
  VkSampler sampler = VK_NULL_HANDLE;
  VkBuffer buffer = VK_NULL_HANDLE;
};
// (the render worker, a walk's start) the stand-ins; the sets of the contents dead since the last call let go (retire)
void frame_begin(const Dev& d, const StandIns& s) noexcept;
const StandIns& stand_ins() noexcept;  // (the render worker's: the last frame_begin's)
// set `s` of `l` holding content `id` (made at its first ask, kept); null: `s` is empty in `l`, or the content is dead
VkDescriptorSet set_for(const Dev& d, const Layout& l, uint32_t s, uint64_t id) noexcept;
// (render1-vk77) the route's sets, kept the same way: a texture group's (binding 0: 8 images h[0..7], binding 1: 8 samplers
// h[8..15]) and a set of `n` storage buffers (binding b: h[b])
VkDescriptorSet group_set(const Dev& d, VkDescriptorSetLayout l, uint64_t id) noexcept;
VkDescriptorSet buffers_set(const Dev& d, VkDescriptorSetLayout l, uint64_t id, uint32_t n) noexcept;
// (any thread) `handle` (a VkImageView, VkSampler or VkBuffer as 64 bits) is let go: every content holding it is dead
void forget(uint64_t handle) noexcept;
struct Counts {
  uint64_t layouts = 0, setLayouts = 0, contents = 0, setsMade = 0;
  uint64_t setsKept = 0, setsLetGo = 0, deadContents = 0, deadAsked = 0;  // (render1-vk77)
  double makeMs = 0;  // (amd-5: ms in making kept sets: vkAllocateDescriptorSets (and pools made) and their writes)
};
Counts counts() noexcept;
}  // namespace aurora::vk::sets
