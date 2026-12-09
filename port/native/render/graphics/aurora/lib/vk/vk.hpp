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
// (gpu-1 piece 4) THE MOTION TWIN of told pipeline `id` (fzr/gen_pipeline.cpp tell_motion_twin): its id (a name no told text takes),
// and the twin told beside it (`twin`, after its own tell_pipeline): made ahead with it (make_ahead), drawn by the motion pass
const void* motion_twin_id(const void* id) noexcept;
void tell_motion(const void* id, const void* twin) noexcept;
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
// (lost-1) the first failed Vulkan call after the start in words, null before (core.hpp device_failure; lost.hpp failure_words)
const char* device_failure(int* lost) noexcept;
// (amd-072) AURORA_VK_TRY=WORD[,WORD...]: EXPERIMENTS for a GPU whose driver refuses or misdraws the game's pipelines, OFF by
// default, so one build can try each on such a card; never a player's default. The words: nocache (the game's pipelines made with
// no VkPipelineCache, as the EFB copies' are), serial (one game pipeline made at a time), nowave (the texts without the wave's
// record), nonu (the texture arrays' index without nonuniformEXT); (amd-0731) asamd (the device answers as the reports' Radeons
// for the answers the code branches on: present id + wait 0, swapchain maintenance 1 0), fifo (plain FIFO present, no mode
// switched at a present), sdrsafe (the instance without VK_EXT_swapchain_colorspace, so the surface lists sRGB formats only, and
// an SDR swap chain whatever HDR asks), bgra (the SDR swap chain B8G8R8A8_UNORM where listed: AMD lists R8G8B8A8_UNORM first).
// (gpu-1 piece 3: the library words dropmod, nolto, keepdup, linkfmt, stagefmt and nolib went with the libraries.) One line at
// the first ask names the words taken
bool vk_try(const char* word) noexcept;
// (lost-1) a word's number (WORD=N; 0: none given or the word not taken). lost / lost=N: a true frame's submit answers
// VK_ERROR_DEVICE_LOST (the word alone: the third after the cover's lift; N: frame N's), the proof of the lost device's end (lost.hpp);
// robust: robust buffer and image access enabled where the device has them (a lost device that goes away with it was an
// out-of-bounds read)
uint64_t vk_try_value(const char* word) noexcept;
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
