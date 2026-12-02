#pragma once
// THE BACKEND's PIPELINES (render1-vk7, from vk.cpp's first piece; lib/vk's own, not an interface for others): what each pipeline
// told by its id (vk.hpp tell_pipeline) is, its TEXT and its fixed state in Vulkan's terms, set per draw as data (every state
// dynamic); and the pipelines made from them, per (text, target formats), as graphics pipeline libraries + an LTO link on a few
// threads. Two layouts: the route's texts are drawn with Dev::layout; a text with its OWN bindings (the engine's batch forms) with
// the layout read from its text (sets.hpp layout_of).
#include "device.hpp"
#include "sets.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace aurora::vk::pipes {
struct Att {
  VkBool32 blend = VK_FALSE;
  VkColorBlendEquationEXT eq{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD};
  VkColorComponentFlags mask = 0xF;
};
struct Recipe {
  uint64_t text = 0;
  VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkCullModeFlags cull = VK_CULL_MODE_NONE;
  VkFrontFace front = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  bool depth = false, depthWrite = false, stencilMark = false;
  VkCompareOp compare = VK_COMPARE_OP_ALWAYS;
  float bias = 0, slope = 0, clamp = 0;
  uint32_t count = 0;
  Att att[4];
  // (render1-vk52, fzr form_key.hpp (7)) the targets of a draw that writes NO depth (the masks of the normal, object id and motion
  // targets follow the depth write: told beside att, which are the key's neutral z's, a depth written); `zMasks`: they differ
  Att attNoZ[4];
  bool zMasks = false;
  // (render1-vk10) the vertex input of a text that takes it (buffer 0 of its descriptor: stride and attributes; set per draw by
  // vkCmdSetVertexInputEXT); vtxAttrs 0: none (the texts that read their vertices from storage)
  struct VertexAttr {
    uint32_t location = 0, offset = 0;
    VkFormat format = VK_FORMAT_UNDEFINED;
  };
  uint32_t vtxStride = 0, vtxAttrs = 0;
  VertexAttr va[8];
  // (render1-vk13) the target formats it was told for (its target layout's) and whether it has a fragment stage (none: a
  // depth-only target's form: not made here; the owner 11-26: no real shadows)
  Formats f;
  bool fragment = true;
  // (render1-vk54) its fragment stage may discard (an alpha test: the text's `discard`): early depth is not the driver's to take
  bool discards = false;
};
// the recipe's vertex input set on `cb` (none: no bindings, no attributes)
void set_vertex_input(VkCommandBuffer cb, const Recipe& r) noexcept;
const Recipe* recipe(const void* id) noexcept;  // (null: never told; kept for the process)
// (render1-vk110) THE HDR HUD's TWIN's STATE (fzr imm_forms.hpp; what-made-it-run.md 10.L): the draw's recipe `r` with the twin's
// state, as data set per draw: the scene colour (attachment 0) blended MIN on its colour (the factors unread), its alpha kept (not
// written); every other target masked, unblended; no depth write, no stencil mark. Its text is r's: THE SAME PIPELINE. Kept for the
// process, one a recipe
const Recipe* twin_of(const Recipe& r) noexcept;
uint64_t formats_key(const Formats& f) noexcept;
struct Made {
  VkPipeline pipeline = VK_NULL_HANDLE;
  const sets::Layout* layout = nullptr;  // (its own layout; null: Dev::layout)
  bool tried = false;                     // (made or failed: not made again)
};
// (render1-vk13) THE MAKING. begin(): at the device's start, the disk caches read (<cachePath>/vk_spirv.bin, vk_pipeline_cache.bin),
// the VkPipelineCache made from them, the makers started (half the CPU's threads, 2-8, below normal). Every
// form the preparation tells (vk.hpp make_ahead) is made by them as (text, its told target formats, layout kind): its stages'
// libraries (one a distinct stage, shared) + the target's output library + an LTO link; the cover holds while any is queued or
// being made (vk.hpp making_ahead). Both caches are written once the queue is empty.
void begin(const Dev& d) noexcept;
void ahead(const void* id, bool own) noexcept;
bool making() noexcept;
// (the render worker) every recipe of `recipes` not made yet for `f` made NOW on this thread (a queued one taken from the queue),
// or waited for where a maker is on it: a draw's pipeline in play, counted ("made by a draw"); `own`: the layout read from its text
// (amd-3) `blend` (0: none): at safe level 2 the pipeline made with that static blend (blend_key)
void make(const std::vector<const Recipe*>& recipes, const Formats& f, bool own, uint32_t& made, uint32_t& failed, uint64_t blend = 0) noexcept;
Made made(const Recipe& r, const Formats& f, bool own, uint64_t blend = 0) noexcept;  // (empty: not made yet, or failed: then tried)
// (amd-3) SAFE LEVEL 2 (Dev::blendDyn false): a blend state of `count` colour targets as a key (never 0), kept for the process; the
// pipeline of (text, targets, kind, blend) is made with it static
uint64_t blend_key(const Att* att, uint32_t count) noexcept;
std::string line() noexcept;  // the making's counts
// (render1-vk25) THE EFB CLEAR's PIPELINE (vk.cpp draw_clear: a full-target triangle, the colour a push constant of 16 bytes for
// the fragment stage, every state dynamic): our own small text, one a target's formats, TOLD AHEAD with every target formats a
// recipe is told for (ahead()) and made by the makers as the rest (its stages through the SPIR-V cache, libraries shared, the
// LTO link in the VkPipelineCache). clear(): the made one, else made now on this thread or waited for ("made by a draw")
struct Clear {
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
};
Clear clear(const Formats& f, uint64_t blend = 0) noexcept;  // ((amd-3) blend: level 2's static blend)
// (render1-vk101) A PIPELINE ITS OWNER MAKES (the EFB copies': gx/copy_vk.cpp): `id` is the owner's name for it (its tag in the
// high bits: no told text hashes to it), `fn` makes it for target formats `f` on any thread, no lock held. ahead_by(): queued
// with the told forms and counted as they are (told ahead, made, failed; the cover holds while it is queued or being made). by():
// the made one; else made NOW on this thread or waited for, counted "made by a draw" (`now`: how many, for the caller's own
// "made in play" count, vk.cpp's way); null: it failed (not tried again)
using MakeBy = VkPipeline (*)(const Dev& d, uint64_t id, const Formats& f);
void ahead_by(uint64_t id, const Formats& f, MakeBy fn) noexcept;
VkPipeline by(uint64_t id, const Formats& f, MakeBy fn, uint32_t& now) noexcept;
// (render1-vk25) THE CACHES ONCE, AT THE END OF MAKING: under a cover (fzr's start cover, the layout cover) a drain of the queue
// writes nothing; the cover's lift asks settled() once nothing else holds it: false while the queue is not empty, a pipeline is
// being made, or the caches are still to be written (that write asked of a maker then, under the cover) or being written; true once
// they are on disk (or nothing new was made). Without a cover each drain writes, as before.
bool settled() noexcept;
// the recipe's state set on `cb` (a pass's draw): cull, topology, depth, stencil mark, blend, write masks
void set_draw_state(VkCommandBuffer cb, const Recipe& r, uint32_t count, bool depthTarget, bool stencilTarget) noexcept;
// (render1-vk52) THE DRAW's OWN DEPTH AND CULL after set_draw_state (fzr form_key.hpp (7) z_word: bit 0 present, 1 tested, 2 written,
// 4-7 the compare as gpu::CompareFunction, 8-9 the cull 0 none 1 front 2 back 3 both; 0: the recipe's as told, nothing set), and the
// targets' masks of a draw that writes no depth (Recipe::attNoZ)
void set_draw_z(VkCommandBuffer cb, const Recipe& r, uint32_t z, uint32_t count, bool depthTarget) noexcept;
// (render1-vk56) the draw's EFFECTIVE depth and targets as set_draw_state + set_draw_z set them (the recipe's, or its z word's;
// the depth target's presence aside): for vk/hidden.hpp's classes
struct DrawZ {
  bool depth = false, depthWrite = false;
  VkCompareOp compare = VK_COMPARE_OP_ALWAYS;
  const Att* att = nullptr;
};
DrawZ draw_z(const Recipe& r, uint32_t z) noexcept;
// (render1-vk61) the blend `a` an identity where the source's alpha is proven 1 (a draw drawn with blending off: pipelines.cpp)
bool identity_blend(const Att& a, bool own) noexcept;
}  // namespace aurora::vk::pipes
