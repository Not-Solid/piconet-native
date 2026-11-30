#pragma once

#include <cstdint>

#include <aurora/gpu.hpp>

// The picture to an HDR display in scRGB (16-bit float surface, 1.0 = 80 nits), range above white kept.
// The surface only: nothing the game reads changes. Off, or on a display not in HDR mode, nothing here is used.
//
// Who says when:
//   AURORA_HDR=0|1 in the environment at the start: the host's own HDR setting (the native program's Options > GRAPHICS > HDR). On or
//     off while running (AuroraPictureSettings.hdr, aurora_present.h), whatever the ray tracing does; on, the scene is float (the game's
//     own stage clamps kept: what is above white comes from the blends alone, or from the rays' look while they are shown) and (render1-vk94:
//     the HUD's limit, gx/hdr_hud*, deleted). The window's display is watched (a thread, every 2 s): HDR is on only while it is in HDR mode, and
//     the paper white follows Windows's "SDR content brightness".
//   AURORA_LOOK_HDR=1 without it (a host that says nothing: the recomp's runner): one of the ray set's switches, chosen at the start with
//     the rays shown then and kept for the run, as before.
// Tests: AURORA_HDR_TEST_SDR=1 the display taken as not in HDR mode; AURORA_HDR_TEST_ON=1 taken as in HDR mode (paper 200, peak 1000 nits
// unless AURORA_HDR_PAPER_NITS / AURORA_HDR_PEAK_NITS say), so a run on any display draws the HDR picture and its captures hold it.
namespace aurora::screen::hdr {
// What HDR the window shows is the Vulkan swap chain's (lib/vk/present.hpp: HDR10 where the surface offers it): here the host's
// setting, the display's numbers and whether the picture is HDR now.
bool hdr10() noexcept;  // the picture is HDR10 when on (the Vulkan output pass encodes PQ)
// Before the first frame: asks the window's display, says what it found on stderr, decides.
void choose();
bool on() noexcept;
// The paper white and the highlights' peak the picture is made for now, nits (the environment's, else the display's, else the fallbacks)
float paper() noexcept;
float peak() noexcept;
// The host's own setting (AURORA_HDR in the environment at the start)
bool host() noexcept;
bool asked_at_start() noexcept;
// Whether the picture can be HDR now, for the host's row: 0 it can (the surface has a float format and the window's display is in
// HDR mode), -1 the window's display is not in HDR mode, -2 the surface has no float format (or this is not Windows), -3 not the
// host's to say (no AURORA_HDR at the start). Any thread.
int why_not() noexcept;
// On or off while running. Aurora's thread, between two frames with the GPU's work done (gpu.cpp refresh_surface): the surface is
// configured again and everything drawn into present_format() made again by the caller.
void set(bool on) noexcept;
// The display copy keeps its float range: HDR on, or a range log (AURORA_LOOK_PEAKLOG) of the raw picture.
bool float_copy() noexcept;
// AURORA_HDR_CAPTURE=1 with AURORA_LOOK_RAW=1 or 2: the display copy kept float with no HDR display, so the renderer's captures hold the
// float picture (aurora_framebuffer_readback_halves; the host writes it as OpenEXR beside its PNG)
bool capture() noexcept;
void shutdown() noexcept;
} // namespace aurora::screen::hdr
