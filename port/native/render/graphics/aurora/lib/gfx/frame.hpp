#pragma once

#include "resources.hpp"
#include "frame_packet.hpp"

#include <optional>
#include <string>

namespace aurora::gfx::detail {

inline constexpr size_t FrameSlotCount = 2;

// (nogxU) THE FRAME'S BUFFERS: a frame's data in host memory of its own (frame.cpp HostBlock: the vertices, the uniforms, the
// indices, the storage, the texture uploads, in that order), read by the Vulkan backend's walk (vk.cpp write_frame_data). The
// uniforms and the storage start at UniformBufferSize / StorageBufferSize (AURORA_TEST_FRAME_BUFFERS=<bytes>, a test: both start
// that small) and double at a frame's start when the frame before used over half or had no room (frame_buffers_end); growths
// counted and said (`[frame-buffers] grown`), a race's count must be 0. The vertices and indices stay fixed: a frame out of their
// room is said loud and counted, never silent
enum class FrameBuffer : uint8_t { Vertices, Indices, Uniforms, Storage, Other };
inline constexpr size_t FrameBufferCount = 5;
inline const char* frame_buffer_name(FrameBuffer b) noexcept {
  constexpr const char* names[FrameBufferCount] = {"vertices", "indices", "uniforms", "storage", "texture uploads or another"};
  return names[static_cast<size_t>(b)];
}
// the frame's end (recording.cpp end_recording): its peaks and its drops by buffer, said loud, and the next frame's sizes
void frame_buffers_end(const FramePacket& frame, const uint64_t (&dropsBy)[FrameBufferCount]) noexcept;
void frame_buffers_run_end() noexcept;  // (the run's line)
// (render1-vk71, AURORA_MEM_STATS) the frames' host blocks (frame.cpp take_host): made and alive (the kept ones included), kept free
struct HostBlocks {
  uint64_t liveN = 0, liveBytes = 0, freeN = 0, freeBytes = 0;
};
HostBlocks host_blocks() noexcept;

// whether a custom draw type / an encoder task type is registered now (recording.cpp: a push of an unknown one is refused)
bool draw_type_known(DrawTypeId id);
bool encoder_task_known(EncoderTaskId id);

} // namespace aurora::gfx::detail

namespace aurora::gfx {
void initialize();
void shutdown();
bool begin_frame();
void end_frame(EndFrameCallback callback);
// The veil (aurora_present_veil): the presented picture held black while the host asks, so a start never shows a frame with
// draws left out (their pipelines still compiling). ask 1: held from now; 0: shown from the first true frame drawn whole (every
// draw's pipeline made, some draws) after this ask; -1: shown from the next true frame, whole or not (the host's cap); 2: only
// the state. Returns 0 shown, 1 held, 2 held until a whole frame. Any thread.
int veil(int ask, uint64_t handed = 0) noexcept;   // (handed: the frames handed over at an ask to show; only later ones count)
// the stream thread, before it decodes a frame: that frame's place among the frames handed over (aurora_present.cpp Frame.handed)
void veil_frame_handed(uint64_t handed) noexcept;
// the picture the render worker presents now is held black (the present's blit: the surface cleared, nothing copied)
bool veiled_now() noexcept;
// (lib/core.cpp) the presents that reached the surface, any kind: counted by the render worker at each, read from any thread
void note_shown() noexcept;
unsigned long long shown_count() noexcept;
// (nogx6v, main's (a): the pipelines a screen needs made BEFORE it shows) a renderer beside the GX path (fzr) has its say in "a
// frame drawn whole": `ready(0)` at each true frame's end under the veil: 1 when nothing of its own was left out or drawn by a
// stand-in since the last ask and nothing is being made, 0 to hold (veil(2) then returns 3: held for its pipelines, so the
// host's cap may wait longer); `ready(1)` once when the veil lifts (it counts from there). The render worker; nullptr: none
void set_veil_ready(int (*ready)(int phase)) noexcept;
// AURORA_REDRAW: the render worker, one more picture of the frame last ended: a copy of its uniforms given to `patch`, the held
// frame walked again on Vulkan with them (vk::frame_end), presented by its end callback as a true frame is. False when no frame is
// held (or it was made on targets since remade).
bool redraw_held(const std::function<void(uint8_t* uniforms, size_t bytes)>& patch);
// the held frame's pass `pass` is offscreen (another size than the picture's, or ending in a copy smaller than half of it)
bool redraw_pass_offscreen(uint32_t pass) noexcept;
// AURORA_REDRAW: bytes into the held frame's vertices at `at` (both whole words), before a picture between is drawn
void redraw_write_vertices(uint32_t at, const uint8_t* data, size_t bytes);
// AURORA_RETAIN: the bytes past VertexBufferSize / IndexBufferSize in the GPU buffers kept for retained display lists at the start
// (render1-vk171: grown when full, vk/gx_buffers.hpp reserve), and a
// write into them (the stream thread's, once a list; never a region a frame in flight reads)
uint64_t retained_bytes(bool indices) noexcept;
void retained_write(bool indices, uint32_t at, const uint8_t* data, size_t bytes);
// (render1-a3r9) THE RETAINED PLACES' LIFETIME BY THE WORKER's OWN COUNT: the id of the frame the stream thread records now (begin_frame's;
// stream thread), and the id of the last frame whose end task ran on the render worker (any thread). A frame's draws are read only by
// its own submit and, while it is the held frame, by the pictures between, which end once the next frame's end task has run; every
// write into the retained regions is a queue write (retained_write: the buffers have no MapWrite usage), ordered after earlier submits
uint64_t frame_recording_id() noexcept;
uint64_t frame_done_id() noexcept;
uint32_t current_frame() noexcept;
// The host asks for pictures between now (aurora_present_settings; true from the start): with none (high refresh off) the held
// frame's bundles are not prepared after each present (a picture between asked later records them itself)
void set_pictures_between(bool asked) noexcept;
bool pictures_between_asked() noexcept;
void gpu_synchronize();
void after_present() noexcept;
// (render1-b8b) the pictures the surface really presented (Present succeeded), true frames and pictures between apart, since the
// start: aurora_present.cpp's second line says them a second (the pictures between are the redraw's, drawn on the render worker)
void note_presented(bool between) noexcept;
std::uint64_t presented(bool between) noexcept;
float calculate_fps() noexcept;
} // namespace aurora::gfx
