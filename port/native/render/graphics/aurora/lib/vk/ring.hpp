#pragma once
// render1-vk39: THE PREPARING RING's PASS. The one thing Dear ImGui still drew (aurora.cpp draw_preparing_ring: the cover's ring, its
// fill, the words "Preparing graphics" and the fade-in's black) is drawn here by a pass of our own, into the frame tail's target
// (vk::tail::set_draw_over), with ImGui gone from the renderer. IT LOOKS THE SAME AS IT DID: the same triangles (ImGui 1.91.9b's
// anti-aliased thick stroke: a core and a one-pixel fringe to nothing, the circle of 96 points at r - 0.5, the arc of max(4, 96 x
// fill) segments, the rectangle of the fade), the same glyphs (the menu's font rasterized by FreeType at 64 pixels with the flags
// ImGui's FreeType builder used, drawn as quads scaled to the size asked, sampled linearly), the same vertex layout, shaders,
// blend, viewport and scissor as ImGui's Vulkan renderer had. Its pipelines are made at start for every format the tail hands
// (the two 8-bit window formats and HDR10's float picture), before anything else is made, since the ring shows while the rest is.
// No Vulkan types here (aurora_core's core.cpp includes it).
#include <cstdint>

namespace aurora::vk::ring {
// What one frame shows: made by Aurora's thread at the frame's end (core.cpp), drawn by the render worker. `on` false: nothing.
struct Look {
  bool on = false;
  float width = 0.f, height = 0.f;  // the window in points as the frame began (window::Size width / height)
  float scaleX = 1.f, scaleY = 1.f;  // the window's pixels a point (native_fb_width / width, native_fb_height / height)
  float alpha = 1.f;                 // the cover's: 1 while it holds, falling to 0 over the fade-in after the lift
  float fill = 0.f;                  // the arc: the share of the turn drawn, 0 to 1
};
// Aurora's thread at the start, once gfx is up (the backend's device made): the words' glyphs from AURORA_PREPARE_FONT (the
// host's menu font; none or unreadable: the ring without words), the atlas uploaded, the pipelines made, the tail's draw over set
void start() noexcept;
// (render1-vk96, for core.cpp's start, which sees no Vulkan types) whether the backend's device is made (made here at its first use);
// not made: what the renderer requires and the GPU or its driver lacked is vk::unmet_requirement() (device.hpp's, below)
bool device_made() noexcept;
// Whether the words have a font (start's): said by the cover's first line
bool has_words() noexcept;
// The render worker, around vk::tail::present_frame: the look this frame's draw over draws
void set(const Look& look) noexcept;
// (render1-vk79) whether the tail's draw over draws this frame (the look set: on, with its pass made): the tail's HDR10 picture
// is PQ-encoded straight from the picture when nothing is drawn over it
bool showing() noexcept;
// Aurora's thread at the end, the device's work done: the draw over removed, everything freed
void stop() noexcept;
} // namespace aurora::vk::ring
namespace aurora::vk {
const char* unmet_requirement() noexcept;  // (device.hpp's, render1-vk96: without its Vulkan types)
}  // namespace aurora::vk
