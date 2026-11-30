#pragma once

#include <cstdint>
#include <functional>

// One-shot CPU readback of the frame's present source (the EFB, or the XFB copy), for offline pixel comparison
// (GXRuntime's dolgx_replay --pixels). Upstream's aurora::gfx::readback serves EFB peeks and GX copies, not the
// presented picture.
namespace aurora::gfx::efb_readback {

// Arm a readback of the next submitted frame (true_only: the next true frame's; a picture between leaves it armed). Any thread.
void request(bool true_only = false) noexcept;
// A true frame's readback labelled by its copy (the test shots, aurora_present.cpp): armed until the true frame of `copy` (told by
// note_copy) is submitted; an earlier true frame's submit leaves it armed, a later one's takes it (labelled with its own copy).
// Any thread.
void request_copy(std::uint64_t copy) noexcept;
// The render worker, before a true frame's submit (a task queued ahead of its end): the copy of the true frame it draws
void note_copy(std::uint64_t copy) noexcept;
// The copy of the picture take() handed last (0: not known: a readback not asked by request_copy, or no note_copy). Any thread.
std::uint64_t taken_copy() noexcept;

// (render1-vk130, render1-vk156) THE PLAYER'S SCREENSHOT: the true frame of `copy` (told by note_copy) read back with NOTHING WAITED
// BY A FRAME: at that frame's end on the render worker its picture's copy is submitted and `give` is called at once with the bytes
// where they will lie (a host buffer's map): the asker calls `ready(ms)` on its own thread (true: the GPU is past the copy within
// that bound, the bytes are there) and then `release` once (any thread; after a false ready the buffer is let go once the GPU is
// past it). `give` with null and a reason: none can be read (no picture, a format with no readback, no true frame's end in 2 s).
// false: one is still on its way (or copy 0). Any thread.
struct Mapped {
  const std::uint8_t* p = nullptr;
  std::uint32_t width = 0, height = 0, bytesPerRow = 0;
  bool bgra = false, halves = false;  // (halves: the float picture, its 8-bit rows cut at white)
  std::function<bool(std::uint32_t ms)> ready;
  std::function<void()> release;
};
using Handover = std::function<void(Mapped* m, const char* why)>;
bool request_async(std::uint64_t copy, Handover give) noexcept;
// Mapped's 8-bit RGBA rows, tightly packed into `out` (width * height * 4 bytes): as take() gives them. Any thread.
void to_rgba8(const Mapped& m, std::uint8_t* out) noexcept;

// Copy the frame's present source into a readback buffer and start the map.
// Render worker only, after the frame's queue submit.
void after_submit() noexcept;

// True once a readback completed; returns tightly packed RGBA8 rows
// (top-left origin). Consumes the result; the pointer stays valid until the
// next readback completes. Any thread.
bool take(const std::uint8_t** rgba, std::uint32_t* width,
          std::uint32_t* height) noexcept;

// The last taken picture's float halves (RGBA16Float, the same size), when its source was float; false (and null) else
bool halves(const std::uint16_t** rgba16f) noexcept;
} // namespace aurora::gfx::efb_readback
