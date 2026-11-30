#pragma once
// The motion blur on Vulkan (render1-vk4; mblur.hpp is the Dawn one and says what the blur is). The same three passes and the same
// numbers: (1) each pixel's blur and depth, each 8 x 8 block's largest (compute), (2) each tile's 3 x 3 neighbourhood's largest
// (compute), (3) the gather, a full-screen triangle into the target. The forms the Dawn file keeps behind switches are the
// defaults here and the only ones: the tie by the unclamped speed (AURORA_MBLUR_TIE's default) and the gather's taps eight at a
// time (AURORA_MBLUR_FAST's default; the same pictures as the one-tap loop). AURORA_MBLUR_SHOW (a test's) is Params::show.
//
// It takes images and writes one: the picture so far (`target`, loaded and written), its motion (RG16Float or RGBA16Float, .xy the
// surface's) and depth (reversed: nearer is larger), each in the layout the caller has it in and given back in it. The colour it
// reads is `source` when the caller has one (MSAA: the resolved picture), else its own copy of the target (single-sampled only).
#include "post_vk.hpp"
#include "../vk/frame.hpp"

namespace aurora::gx::mblur_vk {
// The numbers (mblur.cpp Params, the same words): push constants
struct Params {
  float scale = 0;  // a pixel's motion to its blur's half length: 0.5 x shutter / its motion's time (0: none)
  float most = 0;   // the half length at most (render pixels): the tile's side
  uint32_t tile = 0;
  uint32_t frame = 0;  // the taps' jitter
  float rect[4]{};     // where the picture is (x0, y0, x1, y1, render pixels): the display copy's
  uint32_t size[2]{};
  uint32_t taps = 10;  // taps a side (mblur.cpp TapsASide)
  uint32_t show = 0;   // 1: each pixel's blur drawn in place of the picture (AURORA_MBLUR_SHOW=1)
};
static_assert(sizeof(Params) == 48);

// The tile for a target `height` pixels tall whose frame buffer has `lines` of the hardware's 528 (mblur.cpp make_targets)
uint32_t tile_for(uint32_t height, int lines) noexcept;

struct Inputs {
  vkpost::Use target;  // written (COLOR_ATTACHMENT usage; TRANSFER_SRC too when there is no source)
  vkpost::Use motion, depth;
  vkpost::Use source;  // (optional) a single-sampled picture of the target to read
};
// The pipelines and own images for this target; then the passes. false: nothing recorded (the log says why, once)
bool record(const vkpost::Device& d, VkCommandBuffer cb, const Inputs& in, const Params& p) noexcept;
void shutdown(const vkpost::Device& d) noexcept;  // (the device idle)

// ---- In the backend's frame: the blur hung on vk::FramePoint::WorldDrawn (lib/vk/frame.hpp), where GX_AURORA_POST ran on Dawn ----
// The EFB's colour, depth (its depth-only view) and motion, its samples, and the frame's post numbers (EfbView::post, vk5's
// packet walk: the host's shutter and cut, the fields, the display copy's rectangle) as mblur.cpp write_params takes them. No
// post, no shutter, a cut or no motion target: nothing drawn. The frame buffer's lines are vi::configured_fb_size()'s;
// AURORA_MBLUR_SHOW=1 draws each pixel's blur (as on Dawn).
// The hook added at WorldDrawn (on the backend's device, vk::device()) / removed; attach twice adds it once
void attach() noexcept;
void detach() noexcept;
// The hook's work (a test calls it directly, `lines` its frame buffer's lines; 0: vi's): the EFB's layouts given back as they came
bool on_world_drawn(const vkpost::Device& d, VkCommandBuffer cb, const vk::EfbView& efb, int lines = 0) noexcept;
} // namespace aurora::gx::mblur_vk
