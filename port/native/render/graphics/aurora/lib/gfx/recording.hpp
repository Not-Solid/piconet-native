#pragma once

#include "types.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace aurora::gfx::detail {

struct FramePacket;

struct RecordedFrame {
  FramePacket* packet;
  size_t frameSlot;
};

void begin_recording(FramePacket& packet, size_t frameSlot);
RecordedFrame end_recording();
// (nogx5, GONE) a frame begun before the stream gave any record holds its start (clear, viewport, scissor); the record reader
// calls this at each recorder packet: the start is read from the records once they are there (no record read before)
void frame_start_resolve() noexcept;
void shutdown_recording();
void increment_merged_draw_count() noexcept;
void draw_stats_repeats(uint64_t& draws, uint64_t& strict, uint64_t& loose) noexcept;  // (AURORA_DRAW_STATS)
uint32_t current_pass_index() noexcept;

// A copy of the depth made inside an offscreen pass (start_offscreen) binds a view of the depth aspect alone, at any depth
// format (OffscreenCacheEntry::depthRead): a part may give depth pictures their own target (fzr part_copies.cpp)
#define AURORA_GFX_OFFSCREEN_DEPTH_READ 1

namespace testing {
struct OffscreenCacheStats {
  uint64_t bytes;
  size_t entries;
};
void suppress_render_worker(bool suppress) noexcept;
void seed_offscreen_cache(uint32_t width, uint32_t height, gpu::TextureFormat colorFormat,
                          gpu::TextureFormat depthFormat);
OffscreenCacheStats offscreen_cache_stats() noexcept;
bool is_offscreen_cached(uint32_t width, uint32_t height, gpu::TextureFormat colorFormat,
                         gpu::TextureFormat depthFormat);
} // namespace testing

} // namespace aurora::gfx::detail

namespace aurora::gfx {
struct ColorPassDescriptor {
  const char* label = nullptr;
  gpu::TextureView colorView;
  gpu::TextureView resolveView;
  gpu::TextureFormat colorFormat = gpu::TextureFormat::Undefined;
  gpu::TextureView depthStencilView;
  gpu::TextureFormat depthStencilFormat = gpu::TextureFormat::Undefined;
  gpu::Extent3D targetSize;
  uint32_t sampleCount = 1;
  gpu::LoadOp colorLoadOp = gpu::LoadOp::Clear;
  gpu::StoreOp colorStoreOp = gpu::StoreOp::Store;
  gpu::Color clearColor{0.f, 0.f, 0.f, 0.f};
  bool hasDepth = false;
  gpu::LoadOp depthLoadOp = gpu::LoadOp::Undefined;
  gpu::StoreOp depthStoreOp = gpu::StoreOp::Undefined;
  float depthClearValue = 0.f;
  bool hasStencil = false;
  gpu::LoadOp stencilLoadOp = gpu::LoadOp::Undefined;
  gpu::StoreOp stencilStoreOp = gpu::StoreOp::Undefined;
  uint32_t stencilClearValue = 0;
};

void finish();
void begin_color_pass(const ColorPassDescriptor& desc);
void end_color_pass();
void queue_texture_copy(gpu::TexelCopyTextureInfo src, gpu::TexelCopyTextureInfo dst, gpu::Extent3D size);
// samples > 1: a multisampled target (colour + depth), resolved at each pass end into the colour a copy inside it reads
void begin_offscreen(uint32_t width, uint32_t height, uint32_t samples = 1);
void end_offscreen();
// (render1-vk74) THE LAYOUT AN OFFSCREEN PASS DRAWS ON beside the scene layout `scene` (begin_offscreen's: the scene's colour
// attachment alone, its depth format, `samples`): with the scene's other attachments (the motion blur's motion target, the
// normals) it is another layout; else the scene's own. What is made ahead for a scene layout is made for this one too (fzr
// copies_layout, batch.hpp)
RenderTargetLayout offscreen_target_layout(const RenderTargetLayout& scene, uint32_t samples) noexcept;
// (render1 step 6, THE ONE COPY SYSTEM) in an offscreen pass: its colour format, and a rectangle of its colour (render pixels)
// copied 1:1 into `dst` (made in that format) when the pass ends, after its resolve: no conversion, no pass break; a `dst`
// smaller than the rectangle (made in the surface's format): a bilinear blit instead (at 2:1 the 2x2 box filter)
// (frame_packet.hpp RenderPass::cellCopies). False / Undefined: no offscreen pass open.
gpu::TextureFormat offscreen_color_format() noexcept;
bool add_cell_copy(TextureHandle dst, ClipRect rect) noexcept;
// A clear of `rect` (render pixels) in the current pass, as resolve_pass_into's partial clear (the clear draw; the pass's viewport
// and scissor given back after it): for a copy made in a target of its own, the EFB rectangle the game's copy cleared
void push_clear_rect(ClipRect rect, bool color, bool alpha, bool depth, Vec4<float> value, float depthValue) noexcept;
// (render1-b6l) A whole-colour clear of a rectangle NOTHING HAS DRAWN INTO since the open offscreen pass began (the caller's
// promise: the portraits' atlas cells are disjoint), held by the pass's own load clear instead of a clear draw: true when the
// pass clears colour and depth at its load, the depth asked (if) is the pass's clear depth, and the colour is the pass's clear
// colour, which is SET to `value` while the pass has drawn nothing yet. False: push_clear_rect as before
bool offscreen_load_clear(Vec4<float> value, bool depth, float depthValue) noexcept;
bool has_normal_attachment() noexcept;
RenderTargetLayout get_render_target_layout() noexcept;
namespace tex_palette_conv {
struct ConvRequest;
}
void queue_palette_conv(tex_palette_conv::ConvRequest req);

Range push_verts(const uint8_t* data, size_t length, size_t alignment);
template <typename T>
Range push_verts(ArrayRef<T> data, size_t alignment) {
  return push_verts(reinterpret_cast<const uint8_t*>(data.data()), data.size() * sizeof(T), alignment);
}
Range push_indices(const uint8_t* data, size_t length, size_t alignment);
template <typename T>
Range push_indices(ArrayRef<T> data, size_t alignment) {
  return push_indices(reinterpret_cast<const uint8_t*>(data.data()), data.size() * sizeof(T), alignment);
}
Range push_uniform(const uint8_t* data, size_t length);
template <typename T>
Range push_uniform(const T& data) {
  return push_uniform(reinterpret_cast<const uint8_t*>(&data), sizeof(T));
}
Range push_storage(const uint8_t* data, size_t length);
// (render1-vk104) the bytes of a range pushed into the frame being recorded (push_storage's), to be written in place before the frame
// is handed on; null: no frame recording, or the range is not inside it
uint8_t* storage_bytes(Range r) noexcept;
template <typename T>
Range push_storage(ArrayRef<T> data) {
  return push_storage(reinterpret_cast<const uint8_t*>(data.data()), data.size() * sizeof(T));
}
template <typename T>
Range push_storage(const T& data) {
  return push_storage(reinterpret_cast<const uint8_t*>(&data), sizeof(T));
}

template <typename DrawData>
void push_draw_command(DrawData data);
template <typename DrawData>
DrawData* get_last_draw_command();
template <typename PipelineConfig>
PipelineRef pipeline_ref(const PipelineConfig& config);
// THE RENDERER'S "DRAWS BLOCKING" (engine10b, M11: was gx::g_gxState.drawsBlocking at pipeline_ref): the host's setting
// (GX_AURORA_SET_DRAWS_BLOCKING, told by the stream's reader at that command) that a pipeline not ready is waited for, not skipped.
// A host setting the renderer keeps itself (one for the run, as the host sends it), not a GX register
void set_draws_blocking(bool on) noexcept;
bool draws_blocking() noexcept;

void resolve_pass_into(TextureHandle texture, ClipRect rect, bool clearColor, bool clearAlpha, bool clearDepth,
                       Vec4<float> clearColorValue, float clearDepthValue, GXTexFmt resolveFormat,
                       GXPixelFmt sourceFormat, const std::array<float, 8>* xfbParams = nullptr);
// The EFB's render target size and the logical frame buffer it stands for (width, height, width, height) as the last frame
// began: a copy of x..x+w maps to its pixels floor(x * tw / lw) .. ceil((x + w) * tw / lw) and its texture is lround(w * tw / lw)
// wide (all in float). False before a frame.
bool render_size(uint32_t out[4]) noexcept;
// The alpha marks (gx/pipeline.hpp alpha_mark). alpha_marks_gx_draw: told before each GX draw is pushed, with what the draw
// is to the marks (alpha_mark_bits) and its fixed alpha: the fill is pushed first when the draw needs it, and a marking
// draw's alpha becomes the pass's pending one. Every other draw pushed on a pass with marks pending has them filled first
// (a clear, a custom draw), and so has the pass's end. alpha_marks_fill: the fill now, if marks are pending in the current
// pass. alpha_mark_counts: fills pushed and marking draws so far.
void alpha_marks_gx_draw(uint8_t bits, uint32_t alpha) noexcept;
// Sorted runs (fzr 1c): the command just pushed is order-free (its picture is the same in any order among its neighbours so
// marked: a replace with depth tested and written, gx command_processor.cpp sort_kinds); consecutive marked commands of a pass are
// put in `key` order (stable) before the pass is sealed. sort_unmark_last: the last one is not order-free after all (a draw merged
// into it). sort_counts: runs, commands in them, runs reordered, since the start.
void sort_mark(uint64_t key) noexcept;
void sort_unmark_last() noexcept;
void sort_counts(uint64_t out[3]) noexcept;
void alpha_marks_fill() noexcept;
// fzr: the next custom draw was told to the marks already (alpha_marks_gx_draw for each GX draw it stands for, as a GX draw is)
void alpha_marks_told() noexcept;
void alpha_mark_counts(uint64_t out[2]) noexcept;
// A render pass is being recorded (commands go somewhere)
bool in_render_pass() noexcept;
uint32_t align_uniform(uint32_t value);
Vec2<uint32_t> get_render_target_size() noexcept;
// Patch 19: is there room in this frame's buffers for a draw of these sizes (false: it was counted; leave it out)
bool draw_fits(size_t vertexBytes, size_t indexBytes) noexcept;
// The bytes the frame being recorded holds so far: vertices, indices, uniforms, storage (AURORA_BUFSTATS)
void frame_buffer_bytes(size_t out[4]) noexcept;
uint64_t overflow_drops() noexcept;
// (stream thread; geom's ask, batch 4b) the frame being recorded: `bytes` of its staged vertices at `at` (a fzr GxDraw's
// vtxAt), nullptr when the range is not inside them. Valid until the frame ends or more vertices are staged.
const uint8_t* staged_verts(uint32_t at, uint32_t bytes) noexcept;
void set_viewport(const Viewport& viewport) noexcept;
void set_scissor(const ClipRect& scissor) noexcept;
void push_debug_group(std::string label);
void insert_debug_marker(std::string label);
} // namespace aurora::gfx
