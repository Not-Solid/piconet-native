#pragma once
// The motion blur (AURORA_MBLUR=1 at the start: the motion attachment, gbuffer.hpp; the host's GX_AURORA_POST and
// GX_AURORA_MOTION_STILL, GXAurora.h; aurora_present.h AURORA_FEATURE_MBLUR). Presentation only: nothing the game reads.
//
// What it costs when it is off: the motion attachment is in the scene's passes only while the host's Motion Blur is on
// (AuroraPictureSettings.motion_blur -> webgpu request_motion; gbuffer::kept()). Off, the passes are the ones a library
// without the blur draws (one colour target, dual-source blending where the game's destination alpha asks for it), and no
// motion is worked out. The GX shaders keep the motion's lines either way (gbuffer::on(): one source for each shader), written to
// a place no target takes.
//
// Every scene pass keeps each pixel's motion since the picture shown before (the surface's: the redraw's per-draw projection
// of that picture, gbuffer.hpp Block; MSAA or not). Where the host says the world is drawn (GX_AURORA_POST, before its HUD
// and 2D), an encoder task blurs the EFB's picture so far along that motion, as a camera's shutter open for the host's time:
// the blur is the motion times shutter / (the time since the picture before), so 60 and 240 pictures a second look the same.
// The task runs again in every picture between drawn from the frame (EncoderTaskDescriptor::again), with that picture's own
// motion and time. The filter: McGuire et al. 2012's reconstruction (tiles of the largest motion and their neighbours', a
// per-pixel gather along it, foreground and background told apart by depth), sampled as Unity's post stack v2 (Jimenez 2014's
// alternating directions and triangular window): 8 x 8 blocks' largest motion, one tile pass over 3 x 3 tiles of them, then
// up to 2 x Taps jittered taps a pixel, none outside the picture the display copy takes (no edge streaks). A pixel whose
// neighbourhood moves less than a pixel keeps its samples (MSAA's edges) untouched.
//
// No motion: the first frame, a cut the host says (GX_AURORA_POST_CUT: the core's camera cut, the host's own), and a camera
// that turned more than 30 degrees in one picture (a cut no one said).
#include "gx.hpp"

namespace aurora::gx::mblur {
constexpr float CutCosine = 0.8660254f;  // cos 30 degrees
constexpr double FieldSeconds = 1001.0 / 60000.0;

// The stream's thread: the held machine (GX_AURORA_MOTION_STILL, 1 + the machine, 0 none); true when it changed
bool set_still(u32 machine) noexcept;
// The stream's thread, as a draw's uniform is built: its flags (gbuffer.hpp Block id[3]; bit 0: no motion)
u32 draw_flags(u32 tag) noexcept;
// The same from the words handed in (any thread; nothing held read): the draw's tag and the held machine's word
// (GX_AURORA_MOTION_STILL's, 1 + the machine, 0 none): the recorder's (rec4's ask, REQUESTS.md 04:46)
u32 draw_flags(u32 tag, u32 still) noexcept;
// The stream's thread: GX_AURORA_POST
void post(u32 flags, float shutter) noexcept;
// (render1-vk5, the Vulkan backend's packet walk, any thread) a packet's encoder task read as this post: its shutter (seconds) and
// GX_AURORA_POST_* flags; false: another task
bool post_of(uint64_t type, const void* payload, uint32_t size, float& shutter, u32& flags) noexcept;

// The render worker. A true frame's motion: the fields it spans (from the picture shown last) and whether the camera cut
// (redraw.cpp motion_true_frame)
void note_true_frame(float fields, bool cut) noexcept;
// A picture between's: the fields since the picture before it (redraw.cpp draw_picture, before it is drawn)
void note_between(float fields) noexcept;
// (the Vulkan backend's walk, vk.cpp post_of) the fields the picture drawn now spans: a picture between's or the true frame's, and
// whether the true frame's camera cut
float fields(bool between) noexcept;
bool true_cut() noexcept;
} // namespace aurora::gx::mblur
