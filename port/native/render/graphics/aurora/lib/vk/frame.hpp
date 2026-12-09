#pragma once
// THE FRAME's FINISHED PICTURE (render1-vk2 owns it; vk3's frame tail, lib/vk/frame_tail.cpp, reads it): on AURORA_BACKEND=vk the
// render worker's frame ends in one colour image; vk3 blits / HDR-passes it into the swapchain image, calls vk4's "draw over" and
// presents. FIRST PIECE: the picture is the replayed scene pass's colour target 0 (vk.cpp), kept until the next one replaces it.
#include "device.hpp"

#include <functional>
#include <source_location>

namespace aurora::vk {
struct FramePicture {
  Img img{};                                       // (img.i null: no picture yet)
  VkExtent2D extent{0, 0};
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;  // (its layout when handed over; the tail moves it and leaves it so)
  uint64_t frameId = 0;                            // (the packet's frame it was drawn for)
};
// (amd-0731, any thread) the last TRUE frame's walk in words: its frame, passes (drawn), draw commands recorded (batch items, EFB
// clears), copies (done): the black-screen probe's (frame_tail.cpp)
std::string last_walk_words() noexcept;
// (amd-0731; fzr's cover at its lift, any thread) THE BLACK-SCREEN PROBE asked: at the tail's next presented frame (and once more
// 5 s later) a few pixels of the picture handed to the present and of the window's image read back, one `[vk-probe]` line each
void probe_ask(const char* why) noexcept;
// (the render worker's thread, the frame tail's) the last finished picture; the device it lives on is device()
const FramePicture& finished_picture() noexcept;
const Dev& device() noexcept;  // (the backend's one device: made at its first use; vk3 makes it with its surface first in a later step)
// (render1-vk13) FRAMES IN FLIGHT: the render worker does not wait for the GPU at a frame's end; a frame's slot is waited only
// when it comes round again (kInFlight frames later). THE RETIRE LIST: `fn` (any thread) runs on the render worker once every
// frame submitted so far, and the one being recorded now, is done on the GPU: what a frame's command buffer may still reference
// (an image, a buffer, a view, a pipeline, a descriptor pool) is let go there instead of after an idle wait. Before the backend's
// device is up, `fn` runs at once.
constexpr uint32_t kInFlight = 2;
// (amd-6) `at`: who told it (AURORA_VK_TRY lifecheck names it at every let-go, lifecheck.hpp)
void retire(std::function<void()> fn, std::source_location at = std::source_location::current()) noexcept;
// (render1-vk53) A TRUE FRAME's RECORDED COMMANDS ARE REUSED by its pictures between (vk.cpp frame_end), so what is told to retire()
// while pictures between are drawn is held until the next TRUE frame's submit and goes with it. retire_frame: what ONLY the
// commands of the frame being recorded now reference (its staging: upload.cpp's chunks) goes with that frame, true or between.
void retire_frame(std::function<void()> fn, std::source_location at = std::source_location::current()) noexcept;

// ---- (render1-vk5) FRAME HOOKS: callbacks at named points of the backend's frame (vk3's frame tail, vk4's post passes) ----
// Each is called on the render worker with the frame's command buffer, recording (no render pass open), and the EFB.
//   WorldDrawn         where the GX_AURORA_POST encoder tasks run on Dawn today: the world drawn, before the HUD (motion blur,
//                      the HDR HUD steps)
//   BeforeDisplayCopy  the frame drawn, just before the display (XFB) copy takes the EFB
// (render1-vk10, the whole-frame walk) WorldDrawn runs at the frame's GX_AURORA_POST encoder task; a frame with none (the motion
// target off) runs it just before BeforeDisplayCopy. BeforeDisplayCopy runs after the XFB pass's rendering, before its copies.
enum class FramePoint : uint32_t { WorldDrawn = 0, BeforeDisplayCopy = 1, Count = 2 };
// THE FRAME's POST NUMBERS, from the backend's walk of the frame's packet (filled before WorldDrawn; hooks read them, nothing of the
// packet): the host's GX_AURORA_POST (its shutter and flags, the cut), the motion's fields, the display copy's rectangle
struct FramePost {
  bool posted = false;    // the host's GX_AURORA_POST came in this frame (false: no post: Motion Blur off or no motion target)
  float shutter = 0;      // seconds (0: no blur)
  uint32_t flags = 0;     // GX_AURORA_POST_*
  bool cut = true;        // no motion to blur: the host's cut (GX_AURORA_POST_CUT) or no frame before
  float fields = 1;       // the fields this picture's motion spans (1: a true frame after a true frame; pictures between later)
  bool between = false;   // a picture between (high refresh's redraw): none yet on the backend
  bool rectKnown = false;  // the display copy's rectangle in the EFB's pixels (x, y, width, height), when the frame has the copy
  int32_t rect[4]{0, 0, 0, 0};
};
struct EfbView {
  Img color{};                                      // the EFB's colour (img.i null: none this frame)
  Img depth{};                                      // its depth; depth.v is a DEPTH-ONLY view, for sampling (depth.i null: none)
  Img motion{};                                     // the frame's motion target (motion.i null: none: Motion Blur off)
  VkExtent2D extent{0, 0};
  uint32_t samples = 1;                             // the EFB's sample count (colour, depth and motion alike)
  VkFormat colorFormat = VK_FORMAT_UNDEFINED, depthFormat = VK_FORMAT_UNDEFINED, motionFormat = VK_FORMAT_UNDEFINED;
  // IN: the layouts they are in when the hook is called. OUT: the hook sets them to the layouts it leaves them in.
  VkImageLayout colorLayout = VK_IMAGE_LAYOUT_UNDEFINED, depthLayout = VK_IMAGE_LAYOUT_UNDEFINED, motionLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  FramePost post;                                   // this frame's post numbers (read only)
  // (render1-vk10, vk8's ask (A)) a FRESH single-sample resolve of the EFB's colour: an MSAA EFB's resolve made at the end of its
  // last pass, with nothing drawn into the EFB since (Dawn's efb_resolved_fresh); resolved.i null otherwise (single-sampled, or
  // stale). IN / OUT as the layouts above. (render1-vk79, D2) A pass resolves only where its end is read: its copies, the post
  // just after it (WorldDrawn's hooks there), the display copy (BeforeDisplayCopy's): the hooks read this one, none of their own
  Img resolved{};
  VkImageLayout resolvedLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  // (render1-vk79, D2) OUT: a hook sets it when it drew into the colour: the resolve is stale from there (the hooks after it see
  // resolved null; at the display copy the walk resolves the EFB again, so the picture shown has what the hooks drew)
  bool colorDrawn = false;
};
using FrameHook = void (*)(void* user, VkCommandBuffer cb, EfbView& efb, uint64_t frameId);
// (any thread) a hook added at `at`, run in the order added; the id removes it. Hooks never add or remove hooks themselves
uint32_t add_frame_hook(FramePoint at, FrameHook fn, void* user) noexcept;
void remove_frame_hook(uint32_t id) noexcept;

// ---- (render1-vk22) ENCODER TASKS DRAWN BY THE BACKEND: an encoder task type (gfx register_encoder_task_type) whose drawing is a
// pass's: `fn` runs at the task's own place in the walk (between the EFB pass it sealed and its continuation; again in every
// picture between, gfx::g_drawingBetween), on the render worker, with the frame's command buffer (no render pass open), the EFB as
// the hooks see it (IN / OUT layouts as theirs) and the task's payload. One run a type (null fn: none)
using TaskRun = void (*)(void* user, VkCommandBuffer cb, EfbView& efb, const void* payload, uint32_t size, uint64_t frameId);
void set_task_run(uint64_t type, TaskRun fn, void* user) noexcept;
}  // namespace aurora::vk
