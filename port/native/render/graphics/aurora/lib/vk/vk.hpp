#pragma once
// THE RENDERER's VULKAN BACKEND (render1-vk2; the owner's 11-25 direction "drop Dawn; draw through Vulkan directly"; the only
// backend since render1-vk17: Dawn deleted). Our own logic (the frame packet, the draw
// kinds, the seed, the generator) talks to Vulkan here, with no layer kept for Dawn.
// FIRST PIECE: the device (lib/vk/vk_core.inl, vk_bench's) and ONE offscreen scene pass replayed on Vulkan from the frame packet
// being encoded: its route draws (fzr imm) drawn with the generator's own GLSL texts (fzr/gen_source.cpp), each made as
// graphics pipeline libraries + an LTO link, every state set per draw as data; the picture saved as a PNG.
//   AURORA_VK_REPLAY_FRAME=N   at the first packet frame at or after N, one census line a pass ("[vk] census"), and the pass
//                              with the most route draws (2 or more, a colour target 1280 or more wide) replayed (default 600)
//   AURORA_VK_REPLAY_OUT=path  its picture (default vk-replay.png in the working folder)
#include <cstdint>
#include <functional>
#include <string>

typedef struct VkCommandBuffer_T* VkCommandBuffer;  // (as vulkan_core.h: this header stays free of the Vulkan headers)
namespace gpu {
struct RenderPipelineDescriptor;
struct FragmentState;
}
namespace aurora::gfx::detail {
struct FramePacket;
struct RenderPass;
}  // namespace aurora::gfx::detail

namespace aurora::vk {
// (fzr/gen_pipeline.cpp build_pipeline, any maker thread) a text pipeline made: its text and its fixed state, kept by the pipeline;
// `noDepthWrite` (render1-vk52; null: d's): the colour targets of a draw of it that writes no depth (its z word, pipelines.hpp)
void tell_pipeline(const void* pipeline, const std::string& text, const gpu::RenderPipelineDescriptor& d,
                   const gpu::FragmentState* noDepthWrite = nullptr) noexcept;
// (render1-vk13; fzr's makers, any thread) the told pipeline `id` made AHEAD on the backend's makers, for the target formats it was
// told for (pipelines.hpp); `own`: a text with its own bindings (the engine's batch forms), else the route's (Dev::layout)
void make_ahead(const void* id, bool own) noexcept;
// (render1-vk104, the render worker's walk) the frame's storage buffer as a set's content (sets.hpp: binding 0 the whole buffer): the
// immediate rows' vertex bytes, where their run's copy holds them (0: no storage yet)
uint64_t storage_set() noexcept;
// (fzr's cover) whether a pipeline told ahead is still queued or being made: the cover holds while it is
bool making_ahead() noexcept;
// (render1-vk25; fzr's cover, once nothing else holds it) the pipeline caches written once at the end of making: false while they
// are still to be written (the write asked now, on a maker, under the cover) or a pipeline is queued or being made (pipelines.hpp)
bool caches_settled() noexcept;
// (render1-vk21; fzr's cover at its lift) the makers' counts as one line: told ahead, made, made by a draw, queued, being made
std::string pipelines_line() noexcept;
// (amd-072) the first pipeline of the game's the driver refused, in words (core.hpp pipelines_refused); null: none
const char* pipelines_refused() noexcept;
// (amd-072) AURORA_VK_TRY=WORD[,WORD...]: EXPERIMENTS for a GPU whose driver refuses the game's pipelines (AMD's Windows driver on
// an RX 6650 XT, 2026-11-30), OFF by default, so one build can try each on such a card; never a player's default. The words:
// dropmod (a stage library's shader module destroyed as soon as its library is made, before the LTO link: the way before 0.7.2;
// by default the module is kept for the process, as its library is: pipelines.cpp g_keptModules), nolto (links without
// link-time optimisation: the libraries' own code), nocache (the game's libraries and links made with no VkPipelineCache, as the
// EFB copies' are), serial (one game library or link made at a time), keepdup (a stage library two makers made: the twin kept, not
// destroyed), nowave (the texts without the wave's record), nonu (the texture arrays' index without nonuniformEXT), linkfmt (the
// target's VkPipelineRenderingCreateInfo chained into the link too), stagefmt (the stage libraries made with the target's formats,
// a library a stage and target, instead of the default 1 colour + depth).
// (amd-0731, the black screen on the same cards) asamd (the device answers as those Radeons for every answer the code branches on:
// EDS2 logicOp 0, present id + wait 0, swapchain maintenance 1 0: this PC then runs their path), nolib (every pipeline of the game's
// and the passes' made whole, no libraries and no link: vk_core.inl monolithic), fifo (plain FIFO present, no mode switched at a
// present), sdrsafe (the instance without VK_EXT_swapchain_colorspace, so the surface lists sRGB formats only, and an SDR swap chain
// whatever HDR asks), bgra (the SDR swap chain B8G8R8A8_UNORM where listed: AMD lists R8G8B8A8_UNORM first). One line at the first
// ask names the words taken
bool vk_try(const char* word) noexcept;
// (amd-3, whole.cpp) the black-screen probe's answer for the picture handed to the present, at the cover's lift (`lift`) and 5 s
// later: both black -> the next safe level remembered for this GPU and driver from the next start (and said)
void safe_probe(bool lift, bool pictureBlack) noexcept;
int safe_level_now() noexcept;  // (amd-3) the made device's safe level (0 before it is made)
// (gfx/frame.cpp register_draw_type) a custom draw type's label, for the pass census
void tell_draw_type(uint64_t id, const char* label) noexcept;
// (the walk, the render worker) a render pass of the frame being walked: the census at the replay frame
void replay_pass(const gfx::detail::FramePacket& frame, const gfx::detail::RenderPass& pass, uint32_t index) noexcept;
// (render1-vk7; gfx/frame.cpp's end-frame task on the render worker, after fzr's core upload and pool copies) the frame's Vulkan
// work: what replay_pass noted is recorded and submitted here, when the frame's data is all written. `uniforms` (render1-vk17, a
// picture between: gfx/frame.cpp redraw_held walks the held frame again): its patched copy of the frame's uniforms, read in their
// place (the frame's own size); nullptr: the frame's own. (render1-vk53) A true frame (nullptr) is recorded once, in pieces (vk.cpp
// "THE RECORDED FRAME"); a picture between of it (non-null) runs those recorded commands again with only its data written anew
void frame_end(gfx::detail::FramePacket& frame, const uint8_t* uniforms = nullptr) noexcept;
// (render1-vk71) AURORA_MEM_STATS=1: the memory by owner, one `[vk-mem]` line set (VMA by heap and type, the upload chunks kept,
// the retire lists, the frames' host blocks); off: nothing (one flag read)
bool mem_stats_on() noexcept;
void mem_line(const char* when) noexcept;
// (render1-vk77, E5; the render worker) work recorded at the NEXT true frame's head, in its own command buffer, after the textures'
// uploads up to it (fzr pool copies): no submit or wait of its own
void head_work(std::function<void(VkCommandBuffer)> fn) noexcept;
}  // namespace aurora::vk
