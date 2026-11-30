#pragma once

#include <array>
#include <string>
#include <cstddef>
#include <cstdint>

#include <aurora/gpu.hpp>

namespace aurora::gfx {

inline constexpr size_t InlineDrawPayloadSize = 128;
inline constexpr size_t MaxColorAttachments = 8;
inline constexpr uint32_t SceneColorAttachmentIndex = 0;

enum class ColorAttachmentSemantic : uint8_t {
  SceneColor,
  Normal,
  Auxiliary,
  ObjectId,  // AURORA_GBUF=1 (lib/gx/gbuffer.hpp): each pixel's draw identity, RG32Uint (.r the surface, .g the top draw)
  Motion,    // AURORA_GBUF=1: where each pixel was in the picture shown before, RGBA16Float (.xy the surface, .zw the top draw);
             // AURORA_MBLUR=1 without the G-buffer: the surface's alone, RG16Float, at the scene's sample count (gx/mblur.hpp)
};
// The attachments a pass clears with its depth, as the normal buffer (the G-buffer's)
inline constexpr bool clears_with_depth(ColorAttachmentSemantic s) {
  return s == ColorAttachmentSemantic::Normal || s == ColorAttachmentSemantic::ObjectId || s == ColorAttachmentSemantic::Motion;
}

struct ColorAttachmentLayout {
  ColorAttachmentSemantic semantic = ColorAttachmentSemantic::Auxiliary;
  gpu::TextureFormat format = gpu::TextureFormat::Undefined;
  uint32_t width = 0;
  uint32_t height = 0;
};

struct RenderTargetLayout {
  uint64_t key = 0;
  uint32_t colorAttachmentCount = 0;
  std::array<ColorAttachmentLayout, MaxColorAttachments> colorAttachments{};
  gpu::TextureFormat depthStencilFormat = gpu::TextureFormat::Undefined;
  uint32_t sampleCount = 1;
};

/// Generational handle: 0 is never valid, and IDs are not reused after unregister_draw_type.
using DrawTypeId = uint64_t;
inline constexpr DrawTypeId InvalidDrawType = 0;

struct Range {
  uint32_t offset = 0;
  uint32_t size = 0;

  bool operator==(const Range& rhs) const { return offset == rhs.offset && size == rhs.size; }
  bool operator!=(const Range& rhs) const { return !(*this == rhs); }
};

// A custom draw type (fzr's draws): its payload is read by its own module where the Vulkan backend walks the frame
// (lib/vk/vk.cpp: fzr::packet_draw::draw_view, fzr::batch_view)
struct DrawTypeDescriptor {
  const char* label = nullptr;
};

gpu::TextureFormat color_format() noexcept;
gpu::TextureFormat depth_format() noexcept;
uint32_t sample_count() noexcept;
RenderTargetLayout scene_render_target_layout() noexcept;
// The scene target's layout at another sample count (a change of MSAA made ahead: its pipelines compiled first), and with
// the motion blur's motion attachment or without (the host's Motion Blur turned on or off, made ahead the same way)
RenderTargetLayout scene_render_target_layout_at(uint32_t samples) noexcept;
RenderTargetLayout scene_render_target_layout_at(uint32_t samples, bool motion) noexcept;
bool uses_reversed_z() noexcept;

DrawTypeId register_draw_type(const DrawTypeDescriptor& desc);
void unregister_draw_type(DrawTypeId type) noexcept;
/// Records an inline custom draw into the currently open render pass at the
/// current position in the command stream. Payload (<= InlineDrawPayloadSize)
/// is copied. Returns false (with a warning) outside an active render pass.
bool push_custom_draw(DrawTypeId type, const void* payload, size_t payloadSize);

/// Generational handle: 0 is never valid, and IDs are not reused after unregister_encoder_task_type.
using EncoderTaskId = uint64_t;
inline constexpr EncoderTaskId InvalidEncoderTask = 0;

// Around the frame's queue submit, on the render worker: a pass that cut the frame in two runs here
extern void (*g_beforeFrameSubmit)();
extern void (*g_afterFrameSubmit)();
// Just before a picture's Present, on the render worker, outside the surface lock (AURORA_PACE: a picture between held to its refresh)
extern void (*g_beforePresent)();
// AURORA_PRESENT_OVERLAP=1: pictures between of the held frame go on while the next frame records (its passes encoded on the render
// worker between them). g_overlap: the switch (set once at start). g_drawingBetween: the render worker is inside a picture between
// (redraw_held). g_afterDrain: on Aurora's thread, when a frame's stream is decoded, before its end is handed to the worker.
extern bool g_overlap;
extern bool g_drawingBetween;
extern void (*g_afterDrain)();
// AURORA_RT_GPU_SPLIT=1 (a measuring tool, with AURORA_RT_GPU_ROWS): a GPU timestamp mark on the queue (the ray tracing's), a gm_* stage row
extern void (*g_gpuMark)(const char* what, uint64_t copy);
// the frames ended (Aurora's thread counts them as it hands each end to the worker) and the one held for pictures between (the worker's)
uint64_t frames_ended() noexcept;
uint64_t frame_held() noexcept;
struct EncoderTaskDescriptor {
  const char* label = nullptr;
  // AURORA_REDRAW: the task runs again, with the same payload, in each picture between drawn from its frame
  bool again = false;
};

EncoderTaskId register_encoder_task_type(const EncoderTaskDescriptor& desc);
void unregister_encoder_task_type(EncoderTaskId type) noexcept;
/// Seals the current EFB pass, records an encoder task to execute on the frame
/// encoder at this point, and resumes rendering on a pass that loads the
/// existing contents. Payload semantics match push_custom_draw. Returns false
/// (with a warning) outside an active render pass or while an offscreen pass
/// is open.
bool push_encoder_task(EncoderTaskId type, const void* payload, size_t payloadSize);

/// Append transient data to the shared per-frame streaming buffers. Returned
/// ranges are valid for the current frame only. Returns an empty Range (with a
/// warning) outside an active recording frame.
Range push_verts(const uint8_t* data, size_t length, size_t alignment);
Range push_indices(const uint8_t* data, size_t length, size_t alignment);
Range push_uniform(const uint8_t* data, size_t length);
Range push_storage(const uint8_t* data, size_t length);

/// Opens an offscreen render pass (GXCreateFrameBuffer semantics): cleared
/// single-sample color+depth at (width, height) with full-target
/// viewport/scissor. Subsequent draws target it until the pass ends. Nesting is unsupported: returns false (with a warning) outside an
/// active render pass or while any offscreen pass is already open.
bool create_pass(uint32_t width, uint32_t height);

/// True while an offscreen pass (create_pass or GXCreateFrameBuffer) is open.
bool is_offscreen() noexcept;

/// Increments at each frame's end (lib/core.cpp).
uint32_t current_frame() noexcept;

/// Blocks until the render worker has drained its queue. After this returns,
/// no draw callback is executing or queued to execute; used before unloading
/// code that registered draw types. Callable from the game thread only.
void synchronize();

} // namespace aurora::gfx
