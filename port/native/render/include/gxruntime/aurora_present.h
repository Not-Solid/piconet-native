// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// aurora_present: Aurora as a presenter beside an emulator that keeps running the game's GPU (Dolphin's video
// thread). A shared library with a C interface, loaded by the emulator at run time, so that the emulator's own
// build never links Dawn or Aurora.
//
// The emulator's GPU thread hands over the retail command stream as it reads it (aurora_present_write, every burst
// in order, display lists by their guest addresses) and marks each copy to the XFB (aurora_present_frame). The
// library copies the bytes and returns at once: its own thread decodes them with GXRuntime's live Aurora path,
// resolving display lists, arrays and textures in the guest's RAM (read, never written), presents each frame and
// reads its display copy back. The emulator takes the newest finished picture when it presents
// (aurora_present_take). Nothing here waits on the emulator, and the emulator never waits on Aurora: a frame Aurora
// has not finished is simply not shown yet, and if Aurora falls too far behind it stops (aurora_present_stats says
// so) and the emulator shows its own picture again.
//
// The seam for a later Aurora with external present targets: the picture's way back (take/the readback) is the only
// part that changes; write, frame and the thread stay.
#ifndef GXRUNTIME_AURORA_PRESENT_H
#define GXRUNTIME_AURORA_PRESENT_H

#include <stdint.h>

#ifdef _WIN32
#define AURORA_PRESENT_API __declspec(dllexport)
#else
#define AURORA_PRESENT_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define AURORA_PRESENT_ABI 5

typedef struct AuroraPresentConfig {
  uint32_t abi;            // AURORA_PRESENT_ABI
  const uint8_t* ram;      // the guest's main RAM (big-endian, as the console has it), read by Aurora's thread
  uint32_t ram_size;       // its bytes
  const char* data_dir;    // Aurora's own folder (pipeline and Dawn caches), made by the caller first; UTF-8
  const char* shot_prefix; // test pictures: <prefix>-aurora-<copy>.png for each copy in `shots` (NULL: none)
  const uint64_t* shots;   // XFB copy numbers (1 the first)
  uint32_t shot_count;
  const char* log_path;    // a CSV line a frame: copy, times (NULL: none)
  uint32_t width, height;  // the hidden window's size (Aurora's EFB is the game's own 640x528 whatever it is)
  uint32_t most_behind;    // frames that may wait while Aurora starts (0: 4); once up the game is held at 6 true frames waiting
  uint32_t scale;          // the render scale: the game's 640x528 EFB drawn at this many times its size (0: 1)
  void* window;            // the host's window, when the emulator draws nothing: Aurora presents straight into it and
                           // no picture comes back (Windows: its HWND; NULL: the hidden window and the readback)
} AuroraPresentConfig;

typedef struct AuroraPresentPicture {
  const uint8_t* rgba;  // tightly packed RGBA8 rows, top-left first; valid until the next take
  uint32_t width, height;  // the display copy's size
  uint64_t copy;           // the XFB copy it shows
} AuroraPresentPicture;

typedef struct AuroraPresentStats {
  uint64_t frames_in;       // frames handed over
  uint64_t frames_drawn;    // frames Aurora decoded and presented
  uint64_t pictures;        // pictures read back and offered
  uint64_t pictures_taken;  // ... taken by the emulator
  uint64_t bytes_in;        // command bytes handed over
  uint64_t most_behind;     // the most frames ever waiting
  uint32_t stopped;         // 1: Aurora fell behind or failed and stopped for the run
  uint32_t failed;          // 1: Aurora could not start
  double feed_ms_median, present_ms_median, readback_ms_median;  // Aurora's thread, per frame
  uint64_t overflow_drops;  // draws left out because a frame's buffer was full
  uint32_t fatal;           // 1: a fatal error of Aurora's stopped it (the thread is parked; the game goes on)
  uint32_t scale;           // the render scale in use
  uint64_t pictures_between;  // pictures drawn between true frames from their draws (AURORA_REDRAW) and presented (ABI 5)
} AuroraPresentStats;

// The EFB's render target size and the logical frame buffer it stands for, as the last frame began: out = render width,
// height, logical width, height. A copy of x..x+w (logical pixels) reads the render pixels floor(x * sx) .. ceil((x + w) * sx)
// into a texture lround(w * sx) wide, sx = (float)render width / (float)logical width (each in float; y the same): a host that
// picks its rectangle where those agree gets a copy 1:1. 0: no frame yet.
AURORA_PRESENT_API int aurora_present_render_size(uint32_t out[4]);
// The picture's shape, width over height (the game's screen option), kept whatever the window's: with a window of
// another shape the bars are black. 0: it fills the window.
AURORA_PRESENT_API void aurora_present_picture_shape(float width_over_height);
// The picture's settings while the program runs (the host's Options; at the start they are the environment's switches
// AURORA_MSAA, AURORA_ANISO, AURORA_ANISO_GX, AURORA_ANISO_ALL, AURORA_COLOURBLIND, AURORA_PRESENT_FIFO and the render scale).
// Copied; any thread; taken by Aurora's thread between two frames, the pictures never waiting for one:
//   anisotropy, aniso_gx, aniso_all, colourblind, vsync, render_scale: from the next frame
//   msaa: once the scene's pipelines drawn of late have their form at the new count (compiled on the compile threads while the
//         picture goes on as it was), at a frame's start; a frame held for pictures between is let go at that change
//   pictures_between: 0 (the host asks for none: high refresh off) leaves the redraw's bundles unprepared
//   rays: with AURORA_RT=1 and its set in the environment at the start (made ready whether shown or not; AURORA_RT_SHOWN=0 starts them
//         off), 1 turns the ray tracing on: the course's ray scene made in the background (PARKED, render1-vk25: no scene is fed
//         now; lib/gx/rt_parked.hpp), the look's pipelines drawn of late made ahead, the live pass's shaders ready; then,
//         at a frame's start, the rays and their look are in the picture (aurora_present_rays 2). 0 turns them off at the next frame:
//         the plain picture and its pipelines, the scene let go. A settings struct without the member (an older host's, `size` short
//         of it) leaves the rays as the start had them.
//   hdr: with AURORA_HDR=0 or 1 in the environment at the start (the host's own HDR setting: AURORA_FEATURE_HDR), 1 shows the picture
//         in HDR while the window's display is in HDR mode: the scene's pipelines drawn of late made ahead for a float scene (the
//         picture going on as it was), then at a frame's start the surface in scRGB and the scene float. 0, or the
//         display leaving HDR mode: back to the 8-bit picture the same way. A struct without the member leaves it as the start had it.
//   vrr: with AURORA_VRR=0 or 1 in the environment at the start (the host's own VRR setting: AURORA_FEATURE_VRR). 1: while the
//         window's display can do it (aurora_present_vrr), the surface has the present mode a variable refresh follows (presents that
//         do not wait for the refresh; the host keeps its pictures a second at or under AuroraVrrState.cap_hz), unless the host's
//         pictures fill the screen's refresh (aurora_present_picture_rate) or the CRT beam simulator is wanted. A struct without
//         the member leaves it as the start had it.
//   unused_bfi: 0 (black frame insertion's word until 2026-11-17, removed; the place kept so that an Aurora of before reads 0).
//   crt: with AURORA_CRT=0 or 1 in the environment at the start (the host's own setting: AURORA_FEATURE_CRT). 1: the CRT beam
//         simulator (lib/gfx/crt.hpp, aurora_present_crt) while the window's screen refreshes at 120 Hz or more and no pictures
//         between are asked (the host's pictures a second at the game's own 60); meanwhile HDR is set aside, VRR is not in use and
//         every refresh is presented with VSync. A struct without the member leaves it as the start had it.
// Optional (looked up by name).
typedef struct AuroraPictureSettings {
  uint32_t size;              // sizeof(AuroraPictureSettings)
  uint32_t msaa;              // 1 or 4
  uint32_t anisotropy;        // the most (AURORA_ANISO); 0: 16, Aurora's default
  uint32_t aniso_gx;          // 1: the game's own 2x and 4x (AURORA_ANISO_GX's default); 0: scaled to `anisotropy`
  uint32_t aniso_all;         // 1: every texture with mips at `anisotropy` (AURORA_ANISO_ALL)
  uint32_t colourblind;       // 0 off, 1 deuteranopia, 2 protanopia, 3 tritanopia (AURORA_COLOURBLIND)
  uint32_t vsync;             // 1: presents queue to the refreshes (AURORA_PRESENT_FIFO)
  uint32_t render_scale;      // Render scale: the picture drawn at this percent of the window's picture (50-100), then scaled to it
                              // in the present's blit; 0 or 100 the window's own pixels. AURORA_TEST_RENDER_SCALE=N (a test) wins
  uint32_t pictures_between;  // 0: none asked for now
  uint32_t rays;              // 1 the ray tracing on, 0 off (above); only with `size` taking it in
  uint32_t hdr;               // 1 the HDR picture asked for, 0 not (above); only with `size` taking it in
  uint32_t vrr;               // 1 VRR asked for, 0 not (above); only with `size` taking it in
  uint32_t unused_bfi;        // 0 (above)
  uint32_t crt;               // 1 the CRT beam simulator asked for, 0 not (above); only with `size` taking it in
} AuroraPictureSettings;
#define AURORA_PICTURE_SETTINGS_SIZE_NO_RAYS 36u  /* (an older host's struct: up to pictures_between) */
// The host's HDR now (AURORA_FEATURE_HDR; AURORA_HDR=0|1 in the environment at the start). 2 the picture is HDR, 1 asked for and
// being readied (its pipelines), 0 off and it could be on; -1 the window's display is not in HDR mode (Windows's HDR is off for it, or
// it has none), -2 the surface has no float format (or this is not Windows), -3 not the host's to say (no AURORA_HDR at the start).
// For the host's row: greyed with the reason below 0. Any thread, cheap. Optional (looked up by name).
AURORA_PRESENT_API int aurora_present_hdr(void);
// The host's VRR now (AURORA_FEATURE_VRR; AURORA_VRR=0|1 in the environment at the start), for its row
// and its pace. Any thread, cheap. Optional (looked up by name). Returns 1 with `out` filled (out->size = what the caller has room for).
//   vrr: 1 in use (the surface has the VRR present mode), 0 off and it could be in use, 2 on but not in use because the host's
//        pictures fill the screen's refresh (aurora_present_picture_rate: 240 on a 240 Hz screen, presented as with it off); -1 the window's display reports no VRR range,
//        -2 tearing presents are not allowed here (Windows, the driver or the surface), -3 not the host's to say (no AURORA_VRR at
//        the start), -4 the window does not cover its screen, -5 the window's display was not found (or this is not Windows).
//   active: whether the driver's and the monitor's VRR is on cannot be read from Windows, so it is measured while in use: 1 the
//        screen's refreshes follow the presents, 0 the screen keeps its own rate (VRR is off in the driver or on the monitor, or
//        something is over the window), -1 not known (not in use, or no steady presents yet).
//        vrr is 0 while the CRT beam simulator is wanted (aurora_present_crt: it holds VRR off).
//   unused0, unused1, unused2: 0 (black frame insertion's until 2026-11-17, removed; their places kept).
//   min_hz, max_hz: the display's VRR range (max: the mode's rate now); cap_hz: the most presents a second that keep every present
//        inside the range (max - max*max/3600); refreshes, presents: the last half second's measure.
typedef struct AuroraVrrState {
  uint32_t size;
  int32_t vrr;
  int32_t active;
  int32_t unused0;
  uint32_t unused1;
  float min_hz, max_hz, cap_hz, unused2;
  float refreshes, presents;
} AuroraVrrState;
AURORA_PRESENT_API int aurora_present_vrr(AuroraVrrState* out);
// The host's CRT beam simulator now (AURORA_FEATURE_CRT; AURORA_CRT=0|1 in the environment at the start; lib/gfx/crt.hpp), for its
// row. Any thread, cheap. Optional (looked up by name). Returns 1 with `out` filled (out->size = what the caller has room for).
//   state: 2 running, 1 asked for and readying (the VSync present mode), 0 off and it could run; -1 the window's
//        screen refreshes under 120 Hz, -2 the host gives the screen more than the game's 60 pictures a second (high refresh) or
//        asks for pictures between, -3 the device cannot present from a second thread, -4 not the host's to say (no AURORA_CRT or
//        AURORA_VRR at the start), -5 the window's screen was not found.
//   screen_hz: the screen's refresh; frames_per_hz: the shader's FRAMES_PER_HZ there (screen / 59.94); gain: its GAIN_VS_BLUR (1 in
//   HDR). hdr: 1 the pass runs in HDR (the host's HDR on: scRGB, a refresh's light up to the screen's peak), 2 HDR set aside while it
//   runs (the HDR scan missed a tenth of the refreshes 5 seconds in a row, from 10 s in: SDR meanwhile), 0 SDR (0 before
//   2026-11-17's HDR pass: the place was padding).
//   refreshes: the refreshes the beam has counted since it started (it moves on every refresh while it runs).
typedef struct AuroraCrtState {
  uint32_t size;
  int32_t state;
  float screen_hz, frames_per_hz, gain;
  uint32_t hdr;
  uint64_t refreshes;
} AuroraCrtState;
AURORA_PRESENT_API int aurora_present_crt(AuroraCrtState* out);
// The pictures a second the host gives the screen now (its high refresh's rate, 60 without pictures between; 0 not said). VRR is put in use only while they are under the screen's refresh: at the refresh (within 2%) the surface and
// the pace stay as with VRR off, so a 240 Hz screen keeps its real 240 (lib/screen/vrr.hpp at_top). Any thread, cheap; told again
// whenever it may have changed (the same value again does nothing). Above the game's 60 the CRT beam simulator does not run.
// Optional (looked up by name; AURORA_FEATURE_VRR).
AURORA_PRESENT_API void aurora_present_picture_rate(float hz);
// The rays now: -1 none can be shown (no ray set at the start, no DXR 1.1 or not Direct3D 12), 0 off, 1 asked for and being readied
// (the scene, the pipelines, the shaders), 2 in the picture. Any thread. Optional (looked up by name).
AURORA_PRESENT_API int aurora_present_rays(void);
AURORA_PRESENT_API void aurora_present_settings(const AuroraPictureSettings* settings);
// The host's Motion Blur while running (AURORA_FEATURE_MBLUR, below): 1 on, 0 off. Off, the scene's passes have no motion
// attachment and a picture costs what it does without the blur; on, they keep each pixel's motion for GX_AURORA_POST. Taken as
// a change of MSAA is: the scene's pipelines drawn of late made ahead for the other targets (each shader's source is the same:
// the GX shaders are the same either way), then switched at a frame's start. Never told: as the start has it (on, or off with
// AURORA_MBLUR_TARGET=0 in the environment). Any thread; never waits. Optional (looked up by name).
AURORA_PRESENT_API void aurora_present_motion_blur(int on);
// The host's Per-pixel lighting while running (AURORA_FEATURE_PPL): 1 on, 0 off. On, a draw whose colour channels are lit (the
// game's lights) evaluates their lighting for each pixel from the interpolated view-space position and normal, with the same
// lights, attenuation, diffuse function, material and ambient colours, in place of the vertex's result interpolated across the
// triangle (Dolphin's "per-pixel lighting" enhancement); every other draw is as with it off, and off every key and shader is as
// before the switch existed. Taken as a change of HDR is: the lit pipelines drawn of late made ahead in the other form, then
// switched between two frames. Never told: as the start has it (AURORA_PPL=1 on; anything else off). Any thread; never waits.
// Optional (looked up by name).
AURORA_PRESENT_API void aurora_present_per_pixel_lighting(int on);

// Starts Aurora's thread. Returns 1, or 0 when the ABI differs (nothing started). Aurora's own start (the window,
// Dawn) happens on its thread; a failure there shows in the stats.
AURORA_PRESENT_API int aurora_present_start(const AuroraPresentConfig* config);
// (nogxW, P5) THE TYPED FRAME LIST (AURORA_FEATURE_TYPED_LIST; since nogxC2 B2p the only way: aurora_present_write and the stream's
// bytes are gone; a trace records the entries' bytes, aurora_trace.c). The GPU thread writes the shown stream as ENTRIES
// (lib/fzr/tlist.hpp: an 8-byte head, then a command's original bytes and what follows it, or a run of stream bytes) into a buffer
// of the library's (alloc: at least `bytes`, its room in *got; free: one never put), and hands it over whole with put (`used`
// bytes; the library owns it from there; AURORA_LIST_COVER in `flags`: a GX_AURORA_COVER command is among its entries). Puts and
// the frame's end are in the stream's order (aurora_present_frame ends the frame of every piece put before it). The GPU thread.
#define AURORA_LIST_COVER 1u
// (2, AURORA_LIST_BYTES, runs of stream bytes searched for a cover, went with render1-vk111: the flags say it)
#define AURORA_LIST_KEEP 4u   // (render1-a4o/a4q: a GX_AURORA_KEEP command with GX_AURORA_KEEP_WORD among its entries)
// (render1-a4s) THE HOST IDS OF 0x60-0x67 THE PRESENT READS (GX_AURORA_COVER 0x62, GX_AURORA_KEEP 0x64): the exe sends these and
// drops the rest of that range as dead (gfx_dev.c nogx_dead_host). The same set as GXAurora.h's GX_AURORA_HOST_TAKEN, which
// the exe cannot include (aurora_present.cpp checks the two are equal when it builds)
#define AURORA_HOST_TAKEN(sub) ((sub) == 0x0062u || (sub) == 0x0064u)
AURORA_PRESENT_API void* aurora_present_list_alloc(uint32_t bytes, uint32_t* got);
AURORA_PRESENT_API void aurora_present_list_free(void* buffer);
AURORA_PRESENT_API void aurora_present_list_put(void* buffer, uint32_t used, uint32_t flags);
// The GPU thread: the stream so far ends frame `copy` (its XFB copy, numbered from 1). Never blocks.
AURORA_PRESENT_API void aurora_present_frame(uint64_t copy);
// (nogxD2, THE START GATE: the owner 2026-11-23, "I would prefer if the race didn't start until all the graphics were prepared")
// A frame with nothing of the game's (no list, copy 0: never a shot), handed by the game's thread while it holds the game under the
// preparing screen: the renderer draws its own picture on it (the cover and its ring). The lists the game put since its last copy
// stay for its next frame. Never blocks. 1 handed over; 0 not (the renderer has 2 frames still to draw, or is not up).
AURORA_PRESENT_API int aurora_present_idle_frame(void);
// 1 while the up-front preparation still has work under the start's cover (the drawers' hand-overs not both in, a job queued or
// being made, the other Options layouts not all asked and made); 0 once all of it is made, or with no up-front preparation, or
// once the cover lifted. Any thread; cheap (one lock).
AURORA_PRESENT_API int aurora_present_prepare_waiting(void);
// AURORA_REDRAW=1: the pictures between a true picture and the next, drawn from the true frame's own draws with corrected matrices. The
// game's thread, after the step ahead. `position`: the command stream's written position then; aurora_present_frame_at gives each
// frame's. Matrices: row-major, column vectors, last row 0 0 0 1. Copied; never blocks; the newest replaces the one before.
#define AURORA_REDRAW_MACHINES 30
#define AURORA_REDRAW_MOST 7
typedef struct AuroraRedrawPicture {
  float fraction;  // of a field after the true picture
  float camera[16];
  float machine[AURORA_REDRAW_MACHINES][16];
} AuroraRedrawPicture;
typedef struct AuroraRedrawRequest {
  uint64_t position;
  uint32_t machines;  // a bit for each machine with a place
  float at[AURORA_REDRAW_MACHINES][3];  // its place in the true picture's view
  uint32_t pictures;
  AuroraRedrawPicture picture[AURORA_REDRAW_MOST];
} AuroraRedrawRequest;
AURORA_PRESENT_API void aurora_present_redraw(const AuroraRedrawRequest* request);
// The true picture's view for the next aurora_present_redraw: the game's 3x4 view matrix, 12 floats row-major (the one the places in
// `at` are in), told just before it on the same thread. The game's draws carry the view in their matrices; with it the library reads
// a draw's own place in the world, and what stands still there stays with the world though a machine is near (the course itself, drawn
// from the world's origin: without the view a machine crossing that origin takes the whole course along in the pictures between).
// Optional: a host without it gets the classes by nearness alone.
AURORA_PRESENT_API void aurora_present_redraw_view(const float* view);
// The host's own corrections for the next aurora_present_redraw, told just before it on the same thread: for each of its pictures (up to
// `pictures`, in order) `kinds` 4x4s (row-major, column vectors; corrections[16 * (picture * kinds + j)]), the j-th applied after the
// modelview of the perspective draws marked AURORA_TAG_VIEW with sub-kind j + 1 (AURORA_TAG_VIEW_FRAME and on: the host's drawing that
// stands in its own camera's frame, the native menu's pages and its garage room while its camera orbits): P' = P * H, as a world draw's
// camera correction. At most AURORA_REDRAW_HOST_KINDS kinds (8 since 2026-11-15, 4 before: the native Garage's live machine grid
// turns its focused machine with kinds 5 and 6 while the menu's pages, room, stand and stand's machine hold 1-4; a library with fewer
// leaves the kinds past its own as the identity). Optional: untold (or for pictures past `pictures`, kinds past `kinds`) it
// is the identity, and such draws stay where the true picture has them, as the rest of AURORA_TAG_VIEW.
#define AURORA_REDRAW_HOST_KINDS 8
AURORA_PRESENT_API void aurora_present_redraw_host(const float* corrections, uint32_t pictures, uint32_t kinds);
// Object slots (AURORA_FEATURE_OBJECT_SLOTS): things of the race that move by themselves in the world and whose next pose the host
// knows as it knows a machine's (a course's meteors, its moving scenery). The host marks their draws AURORA_TAG_OBJECT with the slot
// in bits 0-7 (slot + 1) and tells, for the next aurora_present_redraw just before it on the same thread, one 4x4 per slot per
// picture (row-major, column vectors; corrections[16 * (picture * slots + j)]): the whole correction applied after the modelview
// of slot j's perspective draws, P' = P * C, as a machine's (the camera's correction times the object's own move, in the true
// picture's view). The marks alone class these draws. A slot not told (a request without the call, pictures past `pictures`,
// slots past `slots`) is drawn by its data's class, as before the mark existed. At most AURORA_REDRAW_OBJECT_SLOTS slots: all the
// mark's eight bits can name (128 until aurora/objslots: a course's meteors with its moving scenery took 109 in one frame).
// aurora_present_redraw_object_slots says how many this library holds (a library without the call: 128), so a host hands out no
// slot the library would leave to its data's class.
#define AURORA_REDRAW_OBJECT_SLOTS 255
AURORA_PRESENT_API void aurora_present_redraw_objects(const float* corrections, uint32_t pictures, uint32_t slots);
AURORA_PRESENT_API uint32_t aurora_present_redraw_object_slots(void);
// Flat slots (AURORA_FEATURE_FLAT_SLOTS): the game's own 2D that moves by itself from one true picture to the next (a banner
// flying in, a title sliding), whose place in the next true picture the host knows. The host marks such a part's draws
// AURORA_TAG_FLAT with the slot + 1 and tells, for the next aurora_present_redraw request, each slot's whole correction at each
// picture as the object slots' (16 floats each, pictures * slots of them; the picture's projection is multiplied by it on the
// right: P' = P * C, in the space the 2D's vertices are sent in). A flat draw is moved by nothing else. A request without them, or
// a slot past `slots`, leaves the draw where the true picture has it, as before the mark existed. At most AURORA_REDRAW_FLAT_SLOTS.
#define AURORA_REDRAW_FLAT_SLOTS 64
AURORA_PRESENT_API void aurora_present_redraw_flat(const float* corrections, uint32_t pictures, uint32_t slots);
// Layer 1's own pictures between (GX_AURORA_LAYER: another race drawn into the shown race's frame, the native program's live course
// fade), for the next aurora_present_redraw, told just before it on the same thread: that race's true view (its draws' matrices carry
// it), its machines' places in that view, and for each picture its camera's and each machine's correction, as a request's own (its
// pictures are the request's, in order; past `pictures` none). Layer 1's perspective draws are then classed by these as the shown
// race's are by the request (a machine's by nearness, the rest its camera's; its view's own draws the world's) and corrected so; a
// request without one leaves them as drawn. AURORA_FEATURE_REDRAW_LAYER.
typedef struct AuroraRedrawLayer {
  uint32_t machines;
  float at[AURORA_REDRAW_MACHINES][3];
  float view[12];
  uint32_t pictures;
  struct {
    float camera[16];
    float machine[AURORA_REDRAW_MACHINES][16];
  } picture[AURORA_REDRAW_MOST];
} AuroraRedrawLayer;
AURORA_PRESENT_API void aurora_present_redraw_layer(const AuroraRedrawLayer* layer);
// Versus's split screen (render1 decision 47): the further screens' own pictures between for the next aurora_present_redraw, told
// just before it on the same thread. The request's own fields are screen 0's (the first viewport of the frame, by top then left);
// screen v (1 to views - 1) in screen[v - 1], laid out as a layer's: its true view, its machines' places in that view, and for
// each of the request's pictures its camera's and each machine's correction. A perspective draw of the shown race is classed and
// corrected by the screen its viewport is. A request without the call (or views 1) is one screen, as before the call existed.
#define AURORA_REDRAW_SCREENS 4
typedef struct AuroraRedrawViews {
  uint32_t views;  // 1 to AURORA_REDRAW_SCREENS
  AuroraRedrawLayer screen[AURORA_REDRAW_SCREENS - 1];
} AuroraRedrawViews;
AURORA_PRESENT_API void aurora_present_redraw_views(const AuroraRedrawViews* views);
// The game's draw marks: the emulator's feed puts GX_AURORA_SET_DRAW_TAG commands (GXAurora.h) into the stream at the places the
// game's own draw sites name (the runner's host calls): every draw after one carries its tag (the rays' DrawRec, the redraw's notes),
// until the next. A tag: bits 0-7 1 + the machine (racer index), 0 none; bits 8-15 the kind; bits 16-23, a burner's: which burner of
// the machine, 1 + its Burner record's slot in the game's pool (one record a nozzle of the machine's .fmi), 0 none.
#define AURORA_TAG_BODY 1    /* CarDisp: the machine's body, pilot and parts */
#define AURORA_TAG_BURNER 2  /* the burner's draw: one engine's flames */
#define AURORA_TAG_VIEW 3    /* the host's own drawing fixed to the view (a menu over the race, drawn with its own camera):
                                in a picture between (AURORA_REDRAW) it stays where the true picture has it, no correction */
#define AURORA_TAG_VIEW_FRAME 1  /* AURORA_TAG_VIEW's bits 0-7 (no machine there): 1 to AURORA_REDRAW_HOST_KINDS the host's drawing
                                    standing in its own camera's frame, which the host's correction of that kind moves
                                    (aurora_present_redraw_host); 0 fixed to the view */
#define AURORA_TAG_VIEW_OWN 255  /* AURORA_TAG_VIEW's bits 0-7: the host's drawing that moves by itself from one true picture to
                                    the next and that no correction is told for (an animation the host only plays): drawn as
                                    the true picture has it, as 0, and said so: the redraw's check of the pictures between
                                    (the run's "redraw check" line) counts these apart instead of as draws moved otherwise */
/* The kinds the native program marks too (port/native gfx_marks.c, from the game's own draw sites): identities only, nothing
   draws otherwise for them (AURORA_GBUF's buffers carry them, lib/gx/gbuffer.hpp) */
#define AURORA_TAG_COURSE 4  /* BackGroundDisp: the course's placed models (road, rails, props, backdrop) */
#define AURORA_TAG_SCENERY 5 /* the course's static objects and its moving objects (StageDisp, PhysObjDisp) */
#define AURORA_TAG_EFFECT 6  /* the effects: sparks, boost, smoke, debris, particles, trails */
#define AURORA_TAG_SHADOW 7  /* the machines' drop shadows: their pictures and the shadow on the road */
#define AURORA_TAG_HUD 8     /* the game's HUD and 2D, its portraits and markers */
#define AURORA_TAG_OBJECT 9  /* a thing of the race with a slot of its own (bits 0-7: slot + 1, no machine there):
                                aurora_present_redraw_objects, AURORA_FEATURE_OBJECT_SLOTS */
#define AURORA_TAG_FLAT 10   /* the game's HUD and 2D as AURORA_TAG_HUD, a part of it with a slot of its own (bits 0-7: slot + 1,
                                no machine there): aurora_present_redraw_flat, AURORA_FEATURE_FLAT_SLOTS */
#define AURORA_TAG_HELPER 11 /* a draw the picture never shows, that writes depth only (no colour): the countdown's starter's box
                                (StarterDisp fn_1_1050D0: the far faces with Z ALWAYS, so the starter is never cut by the world).
                                A scene load leaves it undrawn in its frames: its depth is not a surface (lib/gx/sload.hpp) */
#define AURORA_TAG_GLOW 12   /* a world glow (a light, not a surface: Port Town's beacons, additive sprites that write depth over
                                their square), told in a mark's bits 24-31 (AURORA_TAG_EXTRA_SHIFT) over its own kind and slot (the
                                redraw reads those): a scene load draws it after its pass in its frames, so its square's depth is
                                never shaded as a surface; the host gives it its strength (sload.hpp) */
#define AURORA_TAG_QUEUE2D 13 /* the game's 2D packet queue drawn (fn_1_4FD64, both its calls: the HUD's and flat parts' queued
                                packets; its FLAT marks inside keep their slots): the 2D part's (fzr Part::Hud) to claim */
#define AURORA_TAG_SCREEN 14  /* a screen of the original game's own (bits 0-7 which: 1 the menus' backdrop fn_1_133E04, 2 a select
                                screen's models drawn into an EFB copy fn_1_8D3F8, 3 the between-races task fn_1_132488, 4 the load
                                plate fn_1_13C1A0; 3 and 4 nest 1; 5 fn_1_8D3F8's / fn_1_8D210's content while the game's mode is
                                Customize: the original game's Garage room, the shop's and the emblem editor's pictures; 6 the movie
                                module's frame fn_5_2E00; 7 the game's clear quad fn_80008204 drawn under no other mark): fzr2 P1's
                                marks and the classic worker's (native/fzr3-classic: a machine's or pilot's model drawn outside
                                CarDisp under a SCREEN mark is BODY with machine 0; in Piconet's Garage a machine's model draw
                                carries the host's VIEW mark with bit 16 set) */
#define AURORA_TAG_EXTRA_SHIFT 24

// The GPU thread, before aurora_present_frame: the read position its XFB copy was at.
AURORA_PRESENT_API void aurora_present_frame_at(uint64_t position);
// The GPU thread, before aurora_present_frame: its FRAME END record's request serials (optional export; CUTOUT row 16). `request`:
// the aurora_present_redraw call (counted from 1, every call) whose true picture this copy is, 0 none; `newest`: the newest call
// paired with this copy or one before. The host pairs them at its pipe's reader; with AURORA_REDRAW_SERIAL=1 a request goes
// with its frame by these instead of by the byte positions (aurora_present_frame_at, AuroraRedrawRequest::position).
AURORA_PRESENT_API void aurora_present_frame_request(uint64_t request, uint64_t newest);
// Any one thread: the newest picture finished since the last take (1), none (0), or -1 once Aurora has stopped for
// the run (show the emulator's own pictures from then on). Cheap: no wait, one lock.
AURORA_PRESENT_API int aurora_present_take(AuroraPresentPicture* out);
AURORA_PRESENT_API void aurora_present_stats(AuroraPresentStats* out);
// (render1-vk96) once stats say `failed`: what the renderer requires and the GPU or its driver lacks, named with the GPU ("multi-draw
// indirect (multiDrawIndirect) on <GPU>"), for the host's start message; NULL when the start failed for another reason
AURORA_PRESENT_API const char* aurora_present_unmet(void);
// (amd-072) Any thread, cheap: NULL until the GPU's driver refused one of the game's graphics pipelines (a library or a link of
// the preparation's); then that first refusal in words ("vkCreateGraphicsPipelines returned -3, VK_ERROR_INITIALIZATION_FAILED, for
// a link on <GPU>"), for the host's start message. An optional export: a host looks it up by name
AURORA_PRESENT_API const char* aurora_present_pipelines_refused(void);
// (lost-1) Any thread, cheap: NULL until a Vulkan call of the renderer failed after its start (above all a lost device,
// VK_ERROR_DEVICE_LOST); then that first failure in words ("vkQueueSubmit2 returned VK_ERROR_DEVICE_LOST (-4) on <GPU>, frame N,
// M ms after the cover's lift"), and *lost (may be NULL) 1 for a lost device. The renderer has then stopped for the run (stats
// `fatal`): the host ends the program with its player's message. An optional export: a host looks it up by name
AURORA_PRESENT_API const char* aurora_present_device_failed(int* lost);
// How many frames handed over (aurora_present_frame calls, counted as frames_in counts them) Aurora has finished reading
// main memory for, every earlier one too; UINT64_MAX once it reads no more (stopped, failed, a fatal error, or not
// started). Aurora reads main memory only while it decodes a frame's stream (the command processor and the FIFO
// processor), and both are past a frame's bytes when its drain ends: a frame drawn counts then; a frame decoded and not
// drawn (a catch-up) counts with the next frame drawn, whose drain processes its bytes too (at most 3 frames later).
// Memory a frame may name (another race's arena, host buffers in the stream) is freed by the host once this has passed
// that frame (AURORA_FEATURE_DECODED). Any thread, cheap (one lock).
AURORA_PRESENT_API uint64_t aurora_present_decoded(void);
// The player's screenshot (AURORA_FEATURE_SCREENSHOT; optional exports). The first true picture drawn after this call is read
// back as the test shots are (the display copy: everything the game and the host draw, HUD and menus, at the render size, before
// the colour filter and the window's scaling) and written to `path_utf8` (UTF-8; its folder made by the caller) as an opaque PNG,
// on the test shots' writer thread. An HDR picture is written cut at white: what the stage clamps would give an SDR picture
// (the range above white is lost). Returns the shot's number (1 the first), or 0: Aurora not running, no path, or one still on
// its way. Any thread, cheap (one lock); the presenter waits for that one picture's readback (a frame's hitch at most).
AURORA_PRESENT_API uint64_t aurora_present_screenshot(const char* path_utf8);
// The newest screenshot finished: its number (0 none yet), and in *ok 1 written, 0 not (no picture came back, or the file could
// not be written; the log says which). Any thread.
AURORA_PRESENT_API uint64_t aurora_present_screenshot_done(int* ok);
// Custom textures: Dolphin's texture packs and its Dump Textures (AURORA_FEATURE_TEXTURE_PACKS; optional exports).
// root: the packs' folder, as Dolphin's Load/Textures (UTF-8; NULL or "" turns the packs off and lets every replacement go);
// game_id: the disc's (e.g. "GFZE01"). The folders read are Dolphin's (HiresTextures.cpp GetTextureDirectoriesWithGameId):
// ROOT/GAMEID, else ROOT/ its first three letters, and the top folder under ROOT of every GAMEID.txt, GFZ.txt or all.txt
// below it; in them every tex1_*.png and .dds, each named as Dolphin names a texture (tex1_WxH[_m]_TEXHASH[_TLUTHASH|_$]_FMT
// [_arb], TEXHASH "$" too; mips as NAME_mipN files or in the DDS), the first file of a name kept. A texture of the game
// whose name a file has is drawn with that file's picture, read and decoded on Aurora's texture workers (never on its
// thread, never waited for: the game's own texture is drawn until the replacement is in GPU memory; a DDS's smallest mips
// show first). Textures made ahead (GX_AURORA_PREPARE_TEXTURE) start their replacement's read at once. Only textures the
// game reads from memory are replaced: never EFB copies, render targets or the host's own. Textures are hashed for their
// names only while a pack has files or the dump is on (otherwise nothing is done that was not before).
// dump_dir: Dump Textures (Dolphin's Dump/Textures/GAMEID: the folder itself, made here; NULL or "" none): every texture
// drawn that no file replaces is written there once, as Dolphin names and writes it (NAME.png, its mips NAME_mipN.png),
// on a thread of its own. Any thread, copied; the folders are walked on a thread of their own (a newer call replaces an
// older one not yet done).
typedef struct AuroraTexturePacks {
  const char* root;      // UTF-8
  const char* game_id;
  const char* dump_dir;  // UTF-8
} AuroraTexturePacks;
AURORA_PRESENT_API void aurora_present_texture_packs(const AuroraTexturePacks* packs);
typedef struct AuroraTexturePackState {
  uint32_t state;           // 0 off, 1 looking for the files, 2 on
  uint32_t files;           // replacement files found
  uint32_t folders;         // pack folders read
  uint32_t reserved;
  uint64_t resident;        // replacements in GPU memory now
  uint64_t resident_bytes;
  uint64_t pending;         // replacements being read and decoded now
  uint64_t prefetches;      // replacements read ahead of their first draw
  uint64_t dumped;          // textures dumped
} AuroraTexturePackState;
AURORA_PRESENT_API void aurora_present_texture_pack_state(AuroraTexturePackState* out);
// (gpu-1 piece 6) THE DISC THE PREPARATION WALK READS (lib/fzr/disc_walk.cpp): the host's own disc layer, the mods' files laid
// over the disc's, so a mod's models are walked and their forms made before the cover lifts like the disc's. Told once, before
// aurora_present_start; none told: no walk. The callbacks are called on the walk's own thread; `user` is passed back.
// `build`: the host's build (a part of the walk's kept result's key, with this library's own file: lib/fzr/disc_walk.cpp).
// The callbacks take __vectorcall on Windows x64 (AURORA_DISC_CALL): the host program's own functions take SysV's convention there
// (its tools/winabi.py) unless their definition names one, and for these integer and pointer arguments __vectorcall's registers
// are Windows' own (RCX, RDX, R8, R9, then the stack); the host marks its definitions SIM_HOSTCALL (sim_os.h), the same word
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#define AURORA_DISC_CALL __vectorcall
#else
#define AURORA_DISC_CALL
#endif
typedef struct AuroraDiscReader {
  void* user;
  uint32_t count;     // the disc table's entries (entry 0 the root)
  const char* build;  // UTF-8, copied
  // entry n: its path under files/ as the table spells it ('/' between) into path (size bytes), its length (a mod's file's where
  // one is laid over it), and 1 in *dir for a directory. 0, or -1 (no such entry)
  int (AURORA_DISC_CALL* entry)(void* user, uint32_t n, char* path, uint32_t size, uint32_t* length, int* dir);
  // len bytes at offset of entry n (a mod's file where one is laid over it) into buf: the bytes read (short only at the end), or -1
  int64_t (AURORA_DISC_CALL* read)(void* user, uint32_t n, uint64_t offset, void* buf, uint32_t len);
  // what entry n's bytes are read from, as one line (UTF-8) into id (size bytes): "mod <host path> <size> <time written>" for a
  // mod's file, "file <host path> <size> <time written>" for a game folder's file, "image <path> <size> <time written>" for a
  // disc image. 0, or -1 (unknown: the walk keeps no result)
  int (AURORA_DISC_CALL* source)(void* user, uint32_t n, char* id, uint32_t size);
} AuroraDiscReader;
AURORA_PRESENT_API void aurora_present_disc_reader(const AuroraDiscReader* reader);
// Ends Aurora's thread (it finishes the frame it is on, drops the rest) and shuts Aurora down.
AURORA_PRESENT_API void aurora_present_stop(void);
// (render1-vk138, no-late-reads.md "THE RECEIPTS") WHAT THE RENDERER HOLDS of what the host gave it (lib/fzr/kit.cpp's store), written
// by Aurora's stream thread as it takes each TEXELS, file copy and object packet, read by the host's game threads (gfx_fzr_given.c),
// which give again what the renderer does not hold. [id & (TEX - 1)]: texels, id << 32 | the generation held; [slot of its key]: an
// object, aurora_given_obj_receipt of what it holds. A slot another id took reads "not held" (given again), never the reverse.
#define AURORA_GIVEN_HELD_TEX 131072u
#define AURORA_GIVEN_HELD_OBJ 16384u
static inline uint32_t aurora_given_obj_slot(uint64_t key) {
  return AURORA_GIVEN_HELD_TEX + (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 50);
}
static inline uint64_t aurora_given_obj_receipt(uint64_t key, const uint32_t w[4], uint32_t id) {
  uint64_t h = key ^ 0x6A09E667F3BCC909ull;
  const uint32_t v[5] = {w[0], w[1], w[2], w[3], id};
  for (int i = 0; i < 5; i++)
    h = (h ^ v[i]) * 0x100000001B3ull, h ^= h >> 29;
  return h | 1u;
}
AURORA_PRESENT_API volatile uint64_t* aurora_present_given_held(void);
// What this library has beyond its ABI number (optional export: a library without it has none of these)
// (STEP F's assertion, CUTOUT F, always) the host's reader passes NO GX draw byte
// to this library (a draw command and its vertices are not handed over; the recorder's records are fzr's), and the instrument
// (AURORA_GX_READS=1) asserts zero GX reads and decoded bytes (`[gx-reads] NO_GX ...: PASS` or `FAILURE`)
#define AURORA_FEATURE_NO_GX 536870912u
/* (nogx11) the renderer prepares every pipeline up front behind the start's preparing screen (always): the host warms nothing
 * later (gfx_prepared_up_front) */
#define AURORA_FEATURE_PREPARED_UP_FRONT 1073741824u
// (1u, AURORA_FEATURE_DL_CACHE: the display-list cache went, render1-vk111; the bit is free)
#define AURORA_FEATURE_TEX_WRITES 2u  // main memory's writes told: GX_AURORA_TEX_WRITES and _MEM_WRITTEN (GXAurora.h)
#define AURORA_FEATURE_RAM_BASE 16u  // main memory moves in the stream: GX_AURORA_RAM_BASE (GXAurora.h; a second race's cut)
#define AURORA_FEATURE_PREPARE_TEXTURE 512u  // textures made ahead from given texels: GX_AURORA_PREPARE_TEXTURE (GXAurora.h)
#define AURORA_FEATURE_DECODED 32768u  // aurora_present_decoded: the frames whose reading of main memory is over
#define AURORA_FEATURE_LAYER 1024u  // other races drawn in a frame: GX_AURORA_LAYER (GXAurora.h; a course switch's fade)
// THE LAYER'S PICTURE (render1-vk172, fzgx-docs render1/picture-leaks.md): a layer drawn at divisor s > 1 (GX_AURORA_LAYER's flags
// bits 16..19) is drawn WHOLE into the EFB's top-left AURORA_LAYER_SIDE(W, s) x AURORA_LAYER_SIDE(H, s) logical pixels (W x H the
// EFB's logical size): ONE rectangle, the one the host copies the layer out of and clears, so nothing of the layer is left in the
// shown picture. (Was W / s by H / s of the render target, 853.3 x 480 at 1/3 of 2560 x 1440, while the host kept and cleared
// 212 x 148 logical = 848 x 476: the 6- and 4-pixel strips left behind were the card's lines over the menu's backdrop.)
#define AURORA_LAYER_SIDE(side, s) ((s) <= 1u ? (side) : ((side) / (s)) & ~1u)
// GX_AURORA_COVER (GXAurora.h): a frame's picture so far covered whole by the host (a full-cover view: the Garage's room); what
// was drawn before it is left out of that true frame and of its pictures between (AURORA_COVER=0: drawn, the check kept)
#define AURORA_FEATURE_COVER 2048u
// layers 3 .. GX_AURORA_LAYERS - 1 (views: another instance's race in a tile) and GX_AURORA_LAYER_STILL (GXAurora.h)
#define AURORA_FEATURE_VIEW_LAYERS 33554432u
// fzr's scene packets: GX_AURORA_FZR (GXAurora.h, lib/fzr/fzr.hpp) are read; aurora_present_fzr_parts says which parts are on
#define AURORA_FEATURE_FZR 67108864u
#define AURORA_FEATURE_REDRAW_LAYER 8192u  // layer 1's own pictures between: aurora_present_redraw_layer
#define AURORA_FEATURE_GBUF 4u  // AURORA_GBUF=1 is asked: the draws' identities and motion (lib/gx/gbuffer.hpp)
// The motion blur (lib/gx/mblur.hpp): with AURORA_MBLUR=1 in the environment at the start, every scene pass keeps each pixel's
// motion since the picture shown before (MSAA or not), and GX_AURORA_POST and GX_AURORA_MOTION_STILL (GXAurora.h) are read: the
// picture blurred by a shutter time, after the world and before the host's HUD, on every picture shown. A host sends neither
// to an Aurora without this bit. The motion is kept only while the host's Motion Blur is on (aurora_present_motion_blur;
// at the start on, or off with AURORA_MBLUR_TARGET=0): off, the scene's passes have no motion attachment and the pictures cost
// what they do without the blur. The GX shaders are the same either way (the motion's lines are in each, an output no target
// takes): a change makes the scene's pipelines again, ahead, as a change of MSAA (the shader's source and its parse are shared; its
// form for the GPU is made once for each set of targets, and the shipped blobs hold both: backends/aurora/seed/README.md).
#define AURORA_FEATURE_MBLUR 65536u
// Mirror mode (lib/gx/mirror_vk.hpp): GX_AURORA_POST's flags carry GX_AURORA_POST_MIRROR (GXAurora.h), the world's columns drawn
// left and right swapped after the motion blur and before the HUD. A host neither sends the bits nor mirrors its steering without it.
#define AURORA_FEATURE_MIRROR 32u
// GX_AURORA_SET_DRAW_IDENT is read and wanted: AURORA_GBUF=1, the rays on (AURORA_RT=1) or AURORA_IDENT=1 (a host sends none
// without it, so with all of them off the stream is the one before)
#define AURORA_FEATURE_DRAW_IDENT 8u
// The host's own drawing data in host memory (GXAurora.h): a texture's texels by host address (GX_AURORA_LOAD_TEXOBJ after
// the map's BP registers, read as a raw stream's textures are) and EFB copies named by host keys (GX_AURORA_COPY_DEST_HOST,
// drawn by GX_AURORA_LOAD_TEXOBJ number 0 at the key), so none of it needs a place in main memory.
#define AURORA_FEATURE_HOST_COPIES 4096u
// GX_AURORA_HOST_SCOPE (GXAurora.h): the host's own drawing told as a scope; its draws never take the race's corrections
#define AURORA_FEATURE_HOST_SCOPE 16384u
// aurora_present_redraw_objects and AURORA_TAG_OBJECT: object slots in the pictures between
#define AURORA_FEATURE_OBJECT_SLOTS 131072u
// The host's own HDR setting: AURORA_HDR=0|1 in the environment at the start, AuroraPictureSettings.hdr while running,
// aurora_present_hdr for its state (lib/screen/hdr.hpp). Without AURORA_HDR at the start HDR stays one of the
// ray set's switches (AURORA_LOOK_HDR), as before.
#define AURORA_FEATURE_HDR 262144u
// aurora_present_redraw_flat and AURORA_TAG_FLAT: flat slots in the pictures between
#define AURORA_FEATURE_FLAT_SLOTS 524288u
// aurora_present_screenshot and aurora_present_screenshot_done: the player's screenshot of the picture shown
#define AURORA_FEATURE_SCREENSHOT 1048576u
// The host's own VRR setting: AURORA_VRR=0|1 in the environment at the start, AuroraPictureSettings.vrr while running,
// aurora_present_vrr for its state (lib/screen/vrr.hpp)
#define AURORA_FEATURE_VRR 2097152u
// The host's own CRT beam simulator setting: AURORA_CRT=0|1 in the environment at the start, AuroraPictureSettings.crt while
// running, aurora_present_crt for its state (lib/gfx/crt.hpp)
#define AURORA_FEATURE_CRT 4194304u
// The host's own Per-pixel lighting setting: AURORA_PPL=1 in the environment at the start, aurora_present_per_pixel_lighting while
// running (lib/gx/look_keys.hpp per_pixel_applies)
#define AURORA_FEATURE_PPL 8388608u
// aurora_present_texture_packs and aurora_present_texture_pack_state: Dolphin's texture packs and Dump Textures
#define AURORA_FEATURE_TEXTURE_PACKS 16777216u
// aurora_present_veil: the presented picture held black until a frame is drawn whole (the host's start)
#define AURORA_FEATURE_VEIL 134217728u
// GX_AURORA_SCENE_LOAD (GXAurora.h; lib/gx/sload.hpp): a new scene loads around one machine: the world the void, a violet
// glow, a see-through blue, then the real picture, by each pixel's distance from it; that machine's body stays real
#define AURORA_FEATURE_SCENE_LOAD 268435456u
// (nogxW, P5) the typed frame list is in use (aurora_present_list_alloc / _free / _put above; AURORA_FZR_TRANSPORT=1)
#define AURORA_FEATURE_TYPED_LIST 256u
// The scene load's farthest drawn thing inside the horizon (optional export, look it up by name; any thread): its distance from the
// anchor machine in world units (the measure the pixels' clocks read; the sky, what lies at or beyond `reach` and the anchor's own
// body not counted) and the `clock` of the command of the frame it was measured in, the newest measure's; returns 1 with both
// filled, 0 when there is none yet. Measured in the true frames whose command has hud < 1 and no `extent` (whatever its clock: the void's frames after the cut too); the host
// sends it back as the command's `extent` (v4, 580 bytes), and the sky and all at or beyond `reach` then come up with that thing
// instead of at the horizon's distance
AURORA_PRESENT_API int aurora_present_scene_load_extent(float* extent, float* clock);
// (the identity words' bits: GXAurora.h AURORA_IDENT_*)
AURORA_PRESENT_API uint32_t aurora_present_features(void);
// fzr's parts that are on (AURORA_FZR=MASK, bit = fzr::Part, unset: none; read at the first call): the host
// sends a part's packets (GX_AURORA_FZR) only while its bit is set. Optional export (AURORA_FEATURE_FZR).
AURORA_PRESENT_API uint32_t aurora_present_fzr_parts(void);
// The preparation's start (gfx/pipeline_cache.cpp pipelines_ahead): the first call, with any non-null `set`, lets the
// engine's sink be told once, which starts fzr's preparation (the immediate forms' seed, fzr_imm_seed.bin, told whole; the
// route's lists). The name itself is no longer read (render1-vk25: Dawn's initial_pipeline_cache.db and its sets are gone).
// Optional (looked up by name); any thread, before or after the start.
AURORA_PRESENT_API void aurora_present_pipelines_ahead(const char* set);
// The veil (AURORA_FEATURE_VEIL; optional export, look it up by name): the picture presented held black, every true frame still
// decoded and drawn (each draw's pipeline asked for as always), so a start never shows a frame with draws left out while their
// pipelines compile. ask 1: held from now (before the first frame: nothing of the start shown); 0: shown from the first true
// frame drawn whole after this ask (some draws, every one's pipeline made: lib/gfx/pipeline_cache.cpp take_frame_draws), its
// pictures between with it; -1: shown from the next true frame, whole or not (the host's cap); 2: only asks the state. Returns
// 0 shown, 1 held, 2 held until a whole frame. Each change is one "[veil]" line in the log (AURORA_VEIL_LOG=1: each held frame's
// draws left out too). The test shots read the display copy, not the window: they show the frame under the veil. Any thread.
AURORA_PRESENT_API int aurora_present_veil(int ask);
// The presents that reached the window's surface since the start, any kind (true frames, pictures between, the start cover's ring
// frames; not the CRT beam simulator's own presents). Optional export, look it up by name. Any thread. The game's driver reads it
// (app_driver.c's alive event): a start held under the cover still presents, so its wait is not a hang.
AURORA_PRESENT_API uint64_t aurora_present_shown(void);

#ifdef __cplusplus
}
#endif

#endif
