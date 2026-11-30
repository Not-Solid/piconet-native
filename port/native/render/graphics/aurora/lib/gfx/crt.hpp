#pragma once

#include <cstdint>

#include <aurora/gpu.hpp>

// PARKED (render1-b8b, 2026-11-24): the renderer runs on Vulkan only (the owner), and the beam simulator below presents through its
// own Direct3D 12 queue and swap chain, so crt.cpp is left out of the build, its source (and its shader, inside it) kept until CRT
// simulation on Vulkan reuses them. gfx/crt_off.cpp answers every call below as "off" meanwhile (state() NotOnVulkan).
//
// The CRT beam simulator (Blur Busters CRT Beam Simulator, Mark Rejhon & Timothy Lottes, MIT: crt.cpp has the notice; the upstream
// is github.com/blurbusters/crt-beam-simulator 734786a, crt-simulator.glsl): the motion clarity of a CRT on a fast sample-and-hold
// screen. Each of the game's pictures (59.94 a second) is drawn once; every refresh of the screen is then presented, at the screen's
// own fixed rate with VSync (Fifo), each one the shader's pass over the last pictures: a rolling scan from the top with the
// phosphor's fade, the brightness of a bright pixel spread over more refreshes (gamma-corrected, so no bands on an SDR screen at
// gamma 2.4). For the game's own 60 a second on a screen of 120 Hz or more; less motion blur the more refreshes a picture
// (240 Hz: 4, 200 Hz: 3.34), a dimmer picture.
// Presentation only: which pictures reach the screen and when. The stream, the step and the game's camera are the same either way.
//
// Who says when: AURORA_CRT=0|1 in the environment at the start is the host's own setting (the native program's Options > DISPLAY
// > CRT simulation); on or off while running (AuroraPictureSettings.crt). Without AURORA_CRT nothing here is used. It needs
// screen/vrr.hpp's reading of the window's display (AURORA_VRR at the start: the screen's mode rate and its name).
//
// SDR or HDR, as the host's HDR is: in SDR the upstream's own math (the picture sRGB-encoded 8-bit, decoded and encoded with the sRGB
// curve, GAIN_VS_BLUR below 1: dimmer); in HDR (screen/hdr.hpp's picture, scRGB float, made by its final pass into source()) the
// same scan in linear light with no gamma math, a refresh's whole light the screen's peak and the gain 1, so the picture is as
// bright as without it, the headroom carrying the boost (crt.cpp light_for). While it runs (state() 2): VRR is not in use (vrr::hold_off: a variable refresh would follow the presents, and the beam needs the
// screen's fixed one), its presents wait for the refresh (VSync) whatever Vertical sync says, and no pictures between are drawn.
// It runs only with no pictures between asked and the host's pictures a second at the game's own 60 (vrr::picture_rate):
// high refresh's real frames above 60 turn it off (it is for 60 fps play), and on a screen under 120 Hz it cannot run.
//
// How:
//   - The true frame's tail (aurora.cpp) draws its picture into source() instead of the surface's texture, in the same one command
//     buffer as always, and says published() after its submit: a picture is whole on the GPU's queue from then on (one submit).
//   - A thread of its own ("Aurora CRT beam", time-critical) waits for each refresh of the window's screen (IDXGIOutput::
//     WaitForVBlank, no lock held), then presents one picture: the newest published one whose work the GPU has done copied into a
//     ring of four when it is new, the shader's pass into the window's back buffer, Present: one a refresh, right after it. A
//     refresh the thread missed moves the beam on by the refreshes that went by: the beam runs on the screen's clock (its mode's
//     rate, kept in step by the waits), not the presents'.
//   - Its GPU work never waits behind the game's (Direct3D 12 only): the pass runs on a queue of its own (high priority) on Dawn's
//     device and presents through a swap chain of its own on the window (three buffers, VSync), Dawn's surface let go while it
//     runs (take_window, from webgpu/gpu.cpp's configure of the surface: an unconfigured Dawn surface keeps its DXGI swap chain on
//     the window, so the surface is released whole and made again; the window then takes the beam's swap chain some 30-60 ms later,
//     once Windows has let Dawn's go: the beam's thread tries at each refresh). The true frame's pictures are textures shared with
//     Dawn (three, in turn); a picture is taken only once Dawn's fence says its work is done, so no copy waits on the GPU. The
//     thread makes no Dawn call (no device lock to wait for). The screen's own count (the swap chain's frame statistics) says the
//     refreshes it showed no new picture.
//   - The beam: a phase in refreshes (0 to FRAMES_PER_HZ = the screen's rate / 59.94: 4.004 at 240 Hz, 3.337 at 200 Hz), one more
//     each refresh; at FRAMES_PER_HZ the next scan begins. The picture a scan shows is taken at the scan's last refresh (the one that
//     already paints the next scan's top: the shader's "current" frame), the newest there is then; none newer: the scan shows the
//     picture before again, as a console on a CRT did with a late frame (one picture held a scan longer, never black, never a band).
//     The beam stays locked to the game's pictures: each picture's arrival is compared with its aim (half a scan before the
//     refresh it is taken at: the middle of the refreshes it can be taken in, as much room early as late) and the phase is nudged
//     by at most 0.02 of a refresh a scan, so the two never drift apart.
//   - The shader's own window (its three trailing frames, "older than 3 frames returns black") never shows black here: its three
//     frames are always real pictures (the one before last, the one scanned, the next or the scanned one again).
//
// AURORA_CRT_GAIN=<0.1-1> (a test): the shader's GAIN_VS_BLUR (brightness against motion blur; default 0.7 at 240 Hz and above,
// 0.5 at 120 Hz, in a line between). AURORA_CRT_AHEAD=<0-2>: pictures kept queued ahead of the screen (0). AURORA_CRT_SELFCHECK=1:
// the pass's own check once, 5 s in. AURORA_CRT_TEST_TOGGLE=<s>: asked off and on every s seconds (the window given back and taken
// again). AURORA_CRT_TEST_HDR_ASIDE=<s>: HDR set aside s seconds in (HDR's change while it runs). AURORA_CRT_MARGIN=<r>:
// the aim at r refreshes instead (0-4).
namespace aurora::gfx::crt {
enum Why : int {
  CanRun = 0,
  LowRefresh = -1,     // the window's screen refreshes under 120 Hz (119.5)
  HighRefresh = -2,    // the host gives the screen more than the game's 60 pictures a second (high refresh), or pictures between
  NoDeviceLock = -3,   // (no longer used: the beam's thread makes no Dawn call)
  NotHost = -4,        // no AURORA_CRT at the start (or no AURORA_VRR: the display is not read)
  NoDisplay = -5,      // the window's screen was not found (or this is not Windows)
  NoD3D12 = -6,        // not Direct3D 12, or its own queue, swap chain or shader could not be made (said once)
  NotOnVulkan = -7,    // parked: the beam simulator is Direct3D 12's and the renderer runs on Vulkan (crt_off.cpp, said once)
};
// The host's setting (any thread)
void ask(bool on) noexcept;
bool asked() noexcept;
bool host() noexcept;
// For the host's row: 2 running, 1 asked and readying (HDR going off, the VSync present mode), 0 off and it could run; below 0 why not
int state() noexcept;
// Asked and able: VRR held off and the present mode Fifo from here (any thread)
bool wanted() noexcept;
// The true frame's picture goes into source() and the beam's thread presents (any thread)
bool running() noexcept;
// The screen's rate, the shader's FRAMES_PER_HZ and GAIN_VS_BLUR as it runs here or would (0 when not known)
double screen_hz() noexcept;
double frames_per_hz() noexcept;
double gain() noexcept;
// The beam's pass in HDR now (the pictures scRGB: a refresh's light up to the screen's peak, the gain 1)
bool in_hdr() noexcept;
// HDR set aside while it runs: the HDR scan missed a tenth of the refreshes or more 5 seconds in a row (from 10 s in) (aurora_present.cpp
// apply_hdr then asks HDR off; tried again at the next start)
bool hdr_set_aside() noexcept;
// The refreshes the beam has counted since it started (any thread: the host's check that it advances)
std::uint64_t refreshes() noexcept;
// Aurora's thread, between two frames: what is asked against the screen and the host's pictures a second; true when wanted()
// changed (the surface's present mode is to be chosen again)
bool update(bool picturesBetweenAsked) noexcept;
// The render worker: the texture a true frame's picture is drawn into while running (the surface's size and format)
gpu::Texture source(std::uint32_t width, std::uint32_t height, gpu::TextureFormat format) noexcept;
// The render worker, right after the true frame's submit
void published() noexcept;
// webgpu/gpu.cpp's configure of the surface (its lock held, the render worker idle), while wanted(): the window held for the beam's
// own swap chain at this size and format (Dawn's surface already let go by the caller), made now or at a refresh soon after. False:
// it cannot (state() NoD3D12)
bool take_window(std::uint32_t width, std::uint32_t height, gpu::TextureFormat format) noexcept;
// the same, no longer wanted: the beam's swap chain let go (its GPU work done), so that Dawn's surface can be configured again
void give_back_window() noexcept;
// the window is held for the beam's swap chain (Dawn's surface is not configured): the render worker presents nothing of its own
bool window_taken() noexcept;
void shutdown() noexcept;
} // namespace aurora::gfx::crt
