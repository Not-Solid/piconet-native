/* gfx.h: the native renderer's interface (handbook/gfx.md). The frame below is the test program's (tools/gfxrun.c); the
 * native program runs the game's own frame, with app-sites.tsv rows calling the hooks (gfx_run_*) in their places.
 *
 * The renderer is the decomp's own drawing code (the presentation closure of port/native/portable, compiled plain)
 * over the same arena as the sim: it writes the console's GX command stream, and Aurora (aurora-present, the
 * library the recomp's Aurora switch uses) draws it. A frame of the game, as _prolog's loop and fn_1_37AA8 run it:
 *
 *     gfx_frame_begin()          _prolog's loop before the input layer: the draw-done wait, the frame's draw lists
 *     ... input, the mode machine's frame, the system manager (3a) ...
 *     sim_step() for each step   with gfx_presentation_task as the step's presentation hook (stage 2), so the
 *                                camera, the effects, the burners and the HUD timers run in their places
 *     gfx_draw_frame()           after the frame's last step (before the frame's tail: the frame counters): the
 *                                draw manager per viewport, the HUD, the ordered draws, the 2D layers, the copy to
 *                                the display
 *     gfx_take_picture()         the newest picture Aurora finished (never waits)
 *
 * Every call runs on the arena's sim stack in the race's float mode, as the step does. Single thread: call them from
 * the thread that runs the step.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef GFX_H
#define GFX_H
#include <stdint.h>
#include "sim_arena.h"
#include "sim_os.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct gfx_config {
    const char *aurora_library;   /* aurora-present's shared library (NULL: no picture, the command stream only) */
    const char *aurora_data_dir;  /* Aurora's caches; made by the caller */
    uint32_t width, height;       /* Aurora's hidden window (0: 640x480) */
    void *window;                 /* the program's own window (Windows: its HWND): Aurora presents into it and no
                                     picture comes back (no test pictures); NULL: the hidden window */
    uint32_t scale;               /* a windowless run's frame buffer scale over the game's 640x448 (0: 2; gfx_aurora.c says
                                     why not 1); with a window (or AURORA_TEST_SIZE) the frame buffer is the window's own
                                     pixels at Options' Render scale instead (aurora-present's follow_window) */
    const char *pipelines_first;  /* a set of Aurora's pipeline seed compiled first from Aurora's start ("course N": the
                                     first course, named before the game has drawn it); NULL: none */
    void (*before_start)(void);   /* (render1-a3r4) called once the renderer library is loaded, before it starts (the
                                     input's SDL gamepads, app_input_start); NULL: none */
    float picture_shape;          /* the picture's width over height, the game's screen option (16/9 or 4/3); with a
                                     window of another shape the bars are black. 0: Aurora's default (16/9) */
    const char *shot_prefix;      /* test pictures: <prefix>-aurora-<copy>.png for the copies in `shots` (NULL: none) */
    const uint64_t *shots;
    uint32_t shot_count;
    const char *stream_path;      /* the command stream the GPU read, written as it goes (NULL: none; tests) */
    int from_dump;                /* the arena is a recomp dump taken at a step: the draw-done its frame asked for
                                     before the dump is met at gfx_init (the recomp's GPU met it) */
    void (*pump)(void);           /* the program's window answers its messages (app_window_pump), called in the waits
                                     for Aurora (its start, the pictures drawn); NULL: no window */
} gfx_config;

/* After the arena holds a race (a snapshot, or the loader): the device pages, the FIFO's registers from the SDK's
 * own FIFO objects, Aurora's start. 0 on success. */
int gfx_init(sim_arena *a, const gfx_config *c);

/* The front half of a frame: _prolog's loop from its top to the input layer (GXClearGPMetric, fn_8006FD1C the
 * draw-done wait and the FIFO swap, the frame's 2D and draw lists). */
void gfx_frame_begin(void);

/* One presentation task of the simulation manager, in its place in the walk (a step's task the native step does not
 * run as sim: port/native/sim sim_frame.c SKIP and EFFECTS). Returns 1 if it ran, 0 if it is not one of ours. */
int gfx_presentation_task(uint32_t fn, uint32_t arg);

/* The back half of a frame, after its last step: fn_1_37AA8 from the draw manager on, then _prolog's loop after
 * the mode machine up to and with the frame end fn_8006FEFC (the copy to the display, which ends Aurora's picture). */
void gfx_draw_frame(void);

/* The drawn view, per viewport and per frame, apart from the game's camera (the menu demo's swing, as the high
 * refresh pictures do): gfx_draw_frame calls the hook for viewport i right after the game set that viewport's view
 * (fn_1_5948: the camera state, the view matrix, the viewport) with after = 0, before any of its draws, and again
 * with after = 1 once its draws are done (fn_1_627C). With after = 0 the hook may rewrite the arena's view words
 * the draws read; with after = 1 it must put back what it changed, so the game's camera (the sim's, and the next
 * frame's) never sees the swing. It runs on the arena's stack, on the drawing's thread. NULL: no hook. */
typedef void (*gfx_view_fn)(void *user, uint32_t viewport, int after);
void gfx_set_view_hook(gfx_view_fn fn, void *user);
/* `after` = GFX_VIEW_BEFORE: the hook is also called before fn_1_5948 sets viewport i's view, where the camera's own
 * record (the chase camera's: eye, target, view matrices, fov) can be rewritten so that fn_1_5948 builds the view,
 * the projection and the culling from it (the menu demo's camera, port/native/menu). */
#define GFX_VIEW_BEFORE 2

/* What is drawn after the game's own drawing, into the same picture: gfx_draw_frame calls it after the frame's last
 * draw (after fn_1_9E1D0, the lens flare's depth peeks) and before the frame end fn_8006FEFC; the copy to the display
 * is the next frame's start (fn_8006FD1C), so what it draws is in this frame's picture. On the arena's stack, on the
 * drawing's thread, with the GX library's own functions (port/native/menu). NULL: none. */
typedef void (*gfx_overlay_fn)(void *user);
void gfx_set_overlay_hook(gfx_overlay_fn fn, void *user);
/* A second view hook that only reads: called after the hook above at each of its calls (the high refresh pictures'
 * view watch of a tool; nothing in the program sets one now). */
void gfx_set_view_watch(gfx_view_fn fn);

/* High refresh (the core's runahead.cpp through app_core.cpp): pictures between two steps, drawn by Aurora from the true frame's own draws with the camera's
 * and each machine's correction (aurora_present.h AuroraRedrawRequest, the same layout; AURORA_REDRAW). */
#define GFX_REDRAW_MACHINES 30
#define GFX_REDRAW_MOST 7
typedef struct gfx_redraw_picture {
    float fraction;          /* of a field after the true picture */
    float camera[16];        /* row-major, column vectors, last row 0 0 0 1 */
    float machine[GFX_REDRAW_MACHINES][16];
} gfx_redraw_picture;
typedef struct gfx_redraw {
    uint64_t position;       /* the true picture's copy's place (gfx_written_position at the tick: gfx_copy_position's) */
    uint32_t machines;       /* a bit for each machine with a place */
    float at[GFX_REDRAW_MACHINES][3];   /* its place in the true picture's view */
    uint32_t pictures;
    gfx_redraw_picture picture[GFX_REDRAW_MOST];
} gfx_redraw;
/* 1 when the library draws pictures between (AURORA_REDRAW on and its exports there). */
int gfx_redraw_on(void);
/* 1 when Aurora's library draws (gfx_aurora_start loaded it). */
int gfx_aurora_on(void);
/* (render1-vk96) after gfx_init failed: what the renderer requires and the GPU or its driver lacks, with the GPU's name (NULL: not
 * that) */
const char *gfx_aurora_unmet(void);
/* the pictures Aurora has presented so far: its true frames and the pictures between (high refresh); 0 without Aurora */
uint64_t gfx_aurora_pictures(void);
/* Aurora's frames handed over and drawn so far (0 and 0 without Aurora): in - drawn is the frames not drawn to catch up
 * plus those still waiting (APP_FRAME_TIMES's columns, a measuring tool) */
void gfx_aurora_frames(uint64_t *in, uint64_t *drawn);
/* frames handed over that Aurora has not decoded yet: its backlog now (0 with no Aurora); the long frames' line */
uint64_t gfx_aurora_behind(void);
/* The picture's settings while the program runs (Options), as aurora_present.h's AuroraPictureSettings (its layout, `size` first):
 * Aurora takes them between two frames, nothing waiting (MSAA once its pipelines are compiled, see there). 0, or -1 when this
 * Aurora has no aurora_present_settings (an older one: the start's switches stay). */
typedef struct gfx_picture_settings {
    uint32_t size;               /* sizeof (gfx_aurora_settings sets it) */
    uint32_t msaa;               /* 1 or 4 (AURORA_MSAA) */
    uint32_t anisotropy;         /* the most (AURORA_ANISO), 0 Aurora's default */
    uint32_t aniso_gx;           /* 1: the game's own 2x and 4x (AURORA_ANISO_GX's default) */
    uint32_t aniso_all;          /* AURORA_ANISO_ALL */
    uint32_t colourblind;        /* 0 off, 1 deuteranopia, 2 protanopia, 3 tritanopia */
    uint32_t vsync;              /* presents wait for the refresh (AURORA_PRESENT_FIFO) */
    uint32_t render_scale;       /* Render scale: the picture drawn at this percent of the window's (50-100; 0 100) */
    uint32_t pictures_between;   /* 0: high refresh off */
    uint32_t rays;               /* 1 the ray tracing on, 0 off (Aurora readies them, then shows them; off at once);
                                  * GFX_RAYS_AS_STARTED: not told (the struct handed without it, the start's rays stay) */
    uint32_t hdr;                /* 1 the HDR picture asked for, 0 not (Options' HDR; told only to an Aurora with its own
                                  * HDR setting, gfx_aurora_hdr) */
    uint32_t vrr;                /* 1 VRR asked for, 0 not (Options' VRR; told only to an Aurora with the VRR setting,
                                  * gfx_aurora_vrr) */
    uint32_t unused_bfi;         /* 0 (black frame insertion's word until 2026-11-17: its place kept for an Aurora of before) */
    uint32_t crt;                /* 1 CRT simulation asked for, 0 not (Options'; told only to an Aurora with it, gfx_aurora_crt) */
} gfx_picture_settings;
#define GFX_RAYS_AS_STARTED 0xFFFFFFFFu
int gfx_aurora_settings(gfx_picture_settings *settings);
/* (passes-1) how many times the picture's settings were told changed (gfx_aurora_settings with other values than the last): a
 * drawing kept from picture to picture (menu_gx.c's backing) is made again after a change */
uint64_t gfx_aurora_settings_serial(void);
/* Motion Blur told to Aurora (aurora_present_motion_blur; gfx_set_motion_blur calls it): on, the scene's passes keep each
 * pixel's motion for the blur; off, they have no motion target and a picture costs what it does without the blur. Before
 * Aurora's start it is the start's switch (AURORA_MBLUR_TARGET=0: off from the first frame, no pipeline made twice); while
 * running Aurora makes the scene's pipelines ahead and switches at a frame's start, as a change of Anti-aliasing. An
 * Aurora without the call keeps the start's. */
void gfx_aurora_motion_blur(int on);
/* Per-pixel lighting told to Aurora (aurora_present_per_pixel_lighting; gfx_set_per_pixel_lighting calls it). Before Aurora's
 * start it is the start's switch (AURORA_PPL); while running Aurora makes the lit pipelines drawn of late ahead and switches
 * between two frames. gfx_aurora_has_per_pixel_lighting: 1 when this Aurora has it (Options shows the row only then). */
void gfx_aurora_per_pixel_lighting(int on);
int gfx_aurora_has_per_pixel_lighting(void);
/* The rays (aurora_present_rays): -1 none can be shown (no ray set at the start, no DXR 1.1, an older Aurora), 0 off, 1 being
 * readied, 2 in the picture. gfx_aurora_rays_shown: called from gfx_aurora_frame when Aurora's rays come into the picture or
 * leave it (the core's drop shadow follows them: app_core.cpp). */
int gfx_aurora_rays(void);
/* HDR now (Options' HDR row; Aurora's aurora_present_hdr, its lib/webgpu/hdr.hpp): 2 the picture is HDR, 1 asked for and being
 * readied, 0 off and it could be on; GFX_HDR_NO_DISPLAY the window's screen is not in HDR mode (Windows's HDR is off for it, or
 * it has none), GFX_HDR_NO_SURFACE the picture cannot be HDR here, GFX_HDR_NONE this Aurora has no HDR setting of the host's
 * (an older one, or no Aurora). Aurora watches the screen: the answer follows Windows's switch within about two seconds. */
#define GFX_HDR_NO_DISPLAY (-1)
#define GFX_HDR_NO_SURFACE (-2)
#define GFX_HDR_NONE (-3)
int gfx_aurora_hdr(void);
/* VRR (G-Sync / FreeSync) now (Options' row; Aurora's aurora_present_vrr, its lib/webgpu/vrr.hpp, AURORA_FEATURE_VRR). 0: this
 * Aurora has none (an older one, or no Aurora); else 1 and `out`:
 *   vrr: 1 in use, 0 off and it could be, GFX_VRR_AT_TOP on but not in use: the pictures fill the screen's refresh (240 on a
 *        240 Hz screen: presented as with it off, gfx_aurora_picture_rate); GFX_VRR_NO_RANGE the window's screen reports no VRR range, GFX_VRR_NO_TEARING Windows
 *        or the driver allows no tearing presents, GFX_VRR_NOT_WHOLE the window does not cover its screen, another value
 *        below 0: not here. 0 while CRT simulation is wanted (it holds VRR off: gfx_aurora_crt).
 *   active: Windows cannot say whether the driver's and the monitor's VRR is on, so Aurora measures it while in use: 1 the
 *        screen's refreshes follow the presents, 0 the screen keeps its own rate, -1 not known (yet).
 *   min_hz, max_hz: the screen's VRR range; cap_hz: the most pictures a second that stay inside it. */
#define GFX_VRR_AT_TOP 2
#define GFX_VRR_NO_RANGE (-1)
#define GFX_VRR_NO_TEARING (-2)
#define GFX_VRR_NOT_WHOLE (-4)
typedef struct gfx_vrr {
    uint32_t size;
    int32_t vrr, active, unused0;   /* (unused0, unused1, unused2: black frame insertion's places until 2026-11-17) */
    uint32_t unused1;
    float min_hz, max_hz, cap_hz, unused2;
    float refreshes, presents;   /* the last half second's measure */
} gfx_vrr;
int gfx_aurora_vrr(gfx_vrr *out);
/* CRT simulation now (Options' row; Aurora's aurora_present_crt, its lib/gfx/crt.hpp: the Blur Busters CRT beam simulator,
 * AURORA_FEATURE_CRT). 0: this Aurora has none (an older one, or no Aurora); else 1 and `out`:
 *   state: 2 running, 1 asked for and readying (the VSync present mode), 0 off and it could run;
 *        GFX_CRT_LOW_REFRESH the screen refreshes under 120 Hz, GFX_CRT_HIGH_REFRESH high refresh gives the screen more than
 *        the game's 60 pictures a second, another value below 0: not here.
 *   screen_hz: the screen's refresh; frames_per_hz: refreshes a simulated CRT refresh (screen / 59.94); gain: the shader's
 *        brightness against motion blur (1 in HDR); hdr: 1 its pass runs in HDR (HDR on: scRGB, a refresh's light up to the
 *        screen's peak, as bright as without it), 2 HDR set aside while it runs (its HDR scan missed a tenth of the refreshes
 *        3 seconds in a row), 0 SDR (and with an Aurora before its HDR pass); refreshes: counted since it
 *        started (they move on every refresh while it runs). */
#define GFX_CRT_LOW_REFRESH (-1)
#define GFX_CRT_HIGH_REFRESH (-2)
typedef struct gfx_crt {
    uint32_t size;
    int32_t state;
    float screen_hz, frames_per_hz, gain;
    uint32_t hdr;
    uint64_t refreshes;
} gfx_crt;
int gfx_aurora_crt(gfx_crt *out);
/* The most pictures a second the screen can be given now, from its own rate `screen_hz` (the run ahead's screen, app_core.cpp
 * TheScreen): with VRR in use (under the screen's refresh) at most its cap (each present inside the range: 189 of 200, so
 * high refresh gives 180 there). Else `screen_hz` (VRR at the screen's top, GFX_VRR_AT_TOP: 240 on 240 Hz as with it off). */
double gfx_aurora_picture_hz(double screen_hz);
/* Tells Aurora the pictures a second the screen is given now (high refresh's rate, 60 without pictures between): VRR goes in use
 * only under the screen's refresh, so a 240 Hz screen keeps its real 240 at its own refresh, and CRT simulation runs only at 60
 * (app_core.cpp TellPictureRate). Nothing with an older Aurora. */
void gfx_aurora_picture_rate(double hz);
/* The player's screenshot (Aurora's aurora_present_screenshot, AURORA_FEATURE_SCREENSHOT): the next true picture Aurora draws
 * is read back as the test shots are (HUD and menus as shown, at the render size; an HDR picture cut at white) and written to
 * `path_utf8` (UTF-8, its folder made by the caller) as a PNG on Aurora's writer thread. The shot's number (1 the first); 0
 * Aurora refused it (one still on its way, Aurora stopped); GFX_SHOT_NONE this Aurora has none (an older one, or no Aurora).
 * gfx_screenshot_done: the newest finished one's number (0 none) and in *ok 1 written, 0 not. gfx_screenshots: 1 when this
 * Aurora has them. Any thread, cheap. */
#define GFX_SHOT_NONE (-1)
int gfx_screenshots(void);
int64_t gfx_screenshot(const char *path_utf8);
uint64_t gfx_screenshot_done(int *ok);
/* Custom textures (Options' "Load custom textures"): texture packs in Dolphin's format, drawn by Aurora
 * (aurora_present_texture_packs, AURORA_FEATURE_TEXTURE_PACKS: the folders Dolphin reads for the game ID, its names and
 * hashes, read and decoded on Aurora's texture workers, the game's own texture drawn until a replacement is in; only
 * textures the game reads from memory, never EFB copies). root_utf8: the packs' folder (Dolphin's Load/Textures: the one
 * that holds GFZE01\), "" off; game_id: the disc's; dump_utf8: Dump Textures' folder (Dolphin's Dump/Textures/GFZE01), ""
 * none. Kept, and told to Aurora now or at its start; the same words again do nothing. */
void gfx_texture_packs(const char *root_utf8, const char *game_id, const char *dump_utf8);
/* (gpu-1 piece 6) THE DISC THE RENDERER's PREPARATION WALK READS: the host's own disc layer (app_disc.c: the mods' files laid over
 * the disc's), told to Aurora before its start (aurora_present.h AuroraDiscReader, the same members); none told: no walk. Before
 * gfx's start (kept, told at it). The callbacks are called on the walk's thread, by the renderer: their definitions are marked
 * SIM_HOSTCALL (sim_os.h: a convention named, so tools/winabi.py leaves them Windows'; aurora_present.h AURORA_DISC_CALL). */
typedef struct gfx_disc_reader {
    void *user;
    uint32_t count;
    const char *build;
    int (SIM_HOSTCALL *entry)(void *user, uint32_t n, char *path, uint32_t size, uint32_t *length, int *dir);
    int64_t (SIM_HOSTCALL *read)(void *user, uint32_t n, uint64_t offset, void *buf, uint32_t len);
    int (SIM_HOSTCALL *source)(void *user, uint32_t n, char *id, uint32_t size);
} gfx_disc_reader;
void gfx_disc_reader_set(const gfx_disc_reader *reader);
typedef struct gfx_texture_pack_state {
    int state;                 /* -1 this Aurora has none, 0 off, 1 looking for the files, 2 on */
    unsigned files, folders;   /* replacement files found, the pack folders read */
    uint64_t resident, resident_bytes, pending, prefetches, dumped;   /* aurora_present.h AuroraTexturePackState */
} gfx_texture_pack_state;
void gfx_texture_pack_state_get(gfx_texture_pack_state *out);
extern void (*gfx_aurora_rays_shown)(int shown);
/* The picture's shape (width over height: the game's screen option) from the next present; nothing without Aurora */
void gfx_aurora_picture_shape(float width_over_height);
/* Aurora's draw mark (GX_AURORA SET_DRAW_TAG, aurora_present.h AURORA_TAG_*): every draw after it carries `tag`, until the
 * next; 0 none. The host's own drawing calls it (the menu's MENU_MARK); nothing without Aurora. The game's own draw sites
 * (sim_rules_picture.c, sites_marks.py) tell theirs through gfx_game_mark. Inside the overlay (gfx_run_overlay_hook) the
 * host's mark is also the one under the game's marks (sim_rule_mark_host): a span of the game's code the host calls
 * (a machine's model, DrawOrdSys's flush fn_1_545B8) ends back on the host's mark, and the deferred draws it queues keep
 * it, instead of none (README.md "The host's marks under the game's") */
void gfx_draw_mark(uint32_t tag);
/* (render1-b5d) the host words as last told in this thread's stream: the draw mark, the ident's material and object, the host scope
 * (GX_AURORA 0x0060, 0x0061, 0x0063); the immediate packet carries them (gfx_fzr_imm.c) */
void gfx_host_told(uint32_t w[4]);
/* (render1-b5d) the last layer switch's words (layer, flags) as told (gfx_dev.c layer_cmd); 0: none told yet */
int gfx_layer_told(uint32_t w[2]);
/* (render1-b5d) gfx_host_texture's words for map `map`, kept for the immediate rows' textures (gfx_fzr_imm.c; 10.J rule 5) */
void gfx_fzr_imm_host_texture(uint32_t map, const void *texels, uint32_t w, uint32_t h, uint32_t gx_format, uint32_t id, uint32_t version);
void gfx_game_mark(uint32_t tag);
/* fzr, our own renderer taking the game's drawing over part by part (gfx_fzr.c; Aurora lib/fzr/fzr.hpp): a part's packet
 * (its op and bytes, the part's own layout) put in the stream here, at the game's own drawing of it, in the layer being
 * drawn; sent only while Aurora says the part is on (fzr_parts: every part, in every mode). A part's host side is
 * its own file, gfx/fzr_NAME.c (GFX_SRC in app/build.sh and gfx/build.sh). */
enum { GFX_FZR_HUD = 4, GFX_FZR_COPIES = 8, GFX_FZR_GEOM = 9 };   /* (render1-vk92: 0 course, 3 machines, 7 scene gone with the baked
                                                                * models' engines; render1-vk111: 1, 2, 5, 6 never on; the models: 10) */
uint32_t gfx_fzr_parts(void);
void gfx_fzr_put(unsigned part, unsigned op, const void *data, uint32_t size);
/* (render1-vk133, gfx_fzr.c) a part's op as a head and a body read where they are; a part's op in a buffer of gfx_tl_buffer behind
 * GFX_RUN_HEAD bytes of room (1: the queue owns it) */
int gfx_fzr_put_pair(unsigned part, unsigned op, const void *head, uint32_t nh, const void *body, uint32_t nb);   /* 1: put */
int gfx_fzr_put_ref(unsigned part, unsigned op, uint8_t *buf, uint32_t n);
/* (render1-vk133) WHAT THE RENDERER IS GIVEN (gfx_fzr_given.c) */
void *gfx_given_file_copy(uint32_t gma, uint32_t *size);
void gfx_given_copy_free(void *copy);
int gfx_given_put_load(void *copy, uint64_t bias, uint32_t gma);
uint32_t gfx_given_map(uint32_t mode0, uint32_t mode1, uint32_t image0, uint32_t image3);
void gfx_given_written(uint32_t lo, uint32_t hi);
void gfx_given_frame(void);
void gfx_given_drawn(uint32_t model);   /* (render1-vk151: a model of a file drawn on this thread: gfx_fzr_given.c) */
void gfx_given_gone(uint64_t bias);
void gfx_given_file_gone(uint64_t bias, uint32_t gma);   /* (render1-vk138: a file freed: its objects leave the watch) */
void gfx_given_range_gone(uint64_t bias, uint32_t lo, uint32_t hi);   /* (render1-vk138: a heap made over a range: what was given of it dies) */
void gfx_given_stream_broke(void);   /* (render1-vk138, gfx_fzr.c: a loss in this race's stream: a new epoch) */
int gfx_given_landed(const uint8_t *w, uint32_t z, int layer, uint64_t no);   /* (render1-vk158, gfx_dev.c: a layer race's packet
                                                                              * landed in its layer's frame `no`; render1-vk163: 1 it is
                                                                              * one of the given store's, texels or an object's words) */
void gfx_given_line(void);
void *gfx_given_load_true(uint64_t bias, uint32_t gma, void *copy);   /* (render1-vk148: the copy true at its LOAD's telling) */
/* (render1-vk84) the models' run so far put as its one packet (gfx_fzr_geom.c): pk_put calls it before anything else is put */
void gfx_fzr_rows_flush(void);
/* (render1-vk111, the run copied once: gfx_fzr.c gfx_fzr_put_run) the run's buffer holds this much room for its wire head before
 * the run's bytes; put, the buffer is the queue's */
#define GFX_RUN_HEAD 20u
int gfx_fzr_put_run(uint8_t *buf, uint32_t n);
/* (render1 step 2) THE PACKETS (gfx_fzr.c "THE PACKETS' TRANSPORT"; Aurora lib/fzr/packet.hpp): a packet is the head and the
 * body, queued in the race's own memory and placed in the stream by a 7-byte mark (never its bytes in the game's FIFO) */
int gfx_fzr_packets_on(void);
void gfx_fzr_packet(const void *head, uint32_t nh, const void *body, uint32_t nb);
/* (render1-s10e, step 10 (a)(i)) a host command (0x50, its sub, its words: `len` <= 16 bytes) and its following bytes: as a packet of
 * kind GFX_FZR_PK_HOST (Aurora packet.hpp kHost) AND, behind its mark, into the FIFO as before (gfx_fzr.c "A HOST COMMAND RIDES") */
#define GFX_FZR_PK_HOST 4u
void gfx_fzr_host(const uint8_t *cmd, uint32_t len, const void *follow, uint32_t nf);
extern unsigned long long gfx_pk_host[4];   /* (gfx_fzr.c) put; copies not passed on; copies passed on; a copy not its packet's */
const uint8_t *gfx_fzr_packet_take(uint32_t seq, uint32_t *size);   /* (gfx_dev.c, at the mark) */
void gfx_fzr_packet_ref(void);   /* (render1-s10j (a)(ii): the packet just taken is handed to the drain as a reference) */
/* (render1-s10j (a)(ii), gfx_dev.c) the packet queue's buffers: the library's pool (malloc when no typed list), given back here or,
 * after a reference into one was handed over, by the drain at the next piece (tlist kPacketGive) */
uint8_t *gfx_tl_buffer(uint32_t want, uint32_t *got);
void gfx_tl_buffer_free(uint8_t *b);
void gfx_tl_give_later(uint8_t *b);
extern unsigned long long gfx_pk_counts[8];
/* (render1-b5m3, P1b: gfx_fzr.c "A LOSS NEVER LEAVES A STALE SHADOW") the drop sites' counts (gfx_dev.c: 0 a FIFO lap, 1 a GXInit with
 * bytes unread, 2 no room in the queue, 3 the test word's marks) */
extern unsigned long long gfx_pk_drop_sites[4];
void gfx_fzr_packet_drop_site(unsigned site);
/* (render1-vk40, handles.md) this race's packet losses so far (each drop's start: no room at a put, a mark found lost at a take): the
 * material mirror (gfx_fzr_geom.c) starts again when it moved. (render1-vk111: no frame packet is poisoned any more: none is
 * sent, and Aurora's reader of them went) */
uint32_t gfx_fzr_packet_losses(void);
/* (check 3: the packets' own cost on the game thread) the time stamp counter's ticks in the rows' packets [0] and at the marks [1];
 * gfx_pk_tsc() the counter (0 off x86), gfx_pk_line() the end's line */
extern unsigned long long gfx_pk_cyc[2];
unsigned long long gfx_pk_tsc(void);
void gfx_pk_line(unsigned long long frames);
/* (render1-vk63) THE PACKETS' OWN CLOCK IS A MEASURE: the counter is read around a packet, a splice, an IMM and a model only
 * under GFX_ROW_TSC=1 (gfx_fzr_imm.c gfx_fzr_imm_start sets gfx_pk_timed); off, no clock is read on these paths (the pairs were
 * ~10-20k reads a frame: ~0.1-0.2 ms on the 2400GE, what-made-it-run.md 7.3) and the lines say "not timed". The counter's rate
 * for the end's line is taken from one read at the start (gfx_pk_clock_start) */
extern int gfx_pk_timed;
void gfx_pk_clock_start(void);
static inline unsigned long long gfx_pk_t0(void) { return __builtin_expect(gfx_pk_timed, 0) ? gfx_pk_tsc() : 0ull; }
#define GFX_PK_ADD(acc, t0) do { if (__builtin_expect(gfx_pk_timed, 0)) (acc) += gfx_pk_tsc() - (t0); } while (0)
/* (render1-vk111) the frame's marks, no packet (gfx_fzr.c gfx_fzr_frame_mark): the draw half's start, the overlay hook's, a view's set-up */
enum { GFX_FRAME_START = 1, GFX_FRAME_END = 2, GFX_FRAME_VIEW = 3 };
void gfx_fzr_frame_mark(int what);
/* (render1-vk41) APP_FRAME_TIMES's game split (app_main.c; a measure): while gfx_split_on, the time stamp counter (sim_step.h
 * sim_split_tsc) at the shown race's FRAME [0], FRAME_END [1], the overlay's end [2], the end of the overlay's FIFO catch-up
 * [3] and the post point after DrawOrdSys [4] (gfx_frame.c; five reads a frame), and our counted rows' ticks so far
 * (gfx_split_ours_now: gfx_pk_cyc, the IMM's, lane B's) at FRAME [0], FRAME_END [1], the overlay's end [2], the post point [3] */
extern int gfx_split_on;
extern unsigned long long gfx_split_at[5], gfx_split_ours[4];
unsigned long long gfx_split_ours_now(void);
/* The game's draw identities (sim_rules_ident.c; Aurora's GX_AURORA SET_DRAW_IDENT, aurora_present.h AURORA_IDENT_*):
 * the material and the object of every draw after it, until the next; set as the mark is, only to an Aurora with
 * AURORA_FEATURE_DRAW_IDENT. */
void gfx_draw_ident(uint32_t material, uint32_t object);
/* A full cover (draw only what is seen): the picture drawn so far in this frame is put aside by the copy with clear
 * that follows (its clear covering the whole picture) and is neither shown again nor read in this frame. Aurora
 * (AURORA_FEATURE_COVER, GX_AURORA COVER) then leaves what came before out of the true frame and its pictures between:
 * the game's drawing still runs, the step is the same. Aurora checks every such frame by its redraw cut's rule and leaves
 * nothing out for the rest of the run after a failed check. Only menu_gx_scene_begin calls it (any full-cover view goes
 * through there: menu/README.md); nothing without such an Aurora. */
void gfx_cover(void);
/* (render1-a4o) This frame makes a picture ONCE from the screen and keeps it (an EFB copy into a texture the menu draws in
 * later frames: the Garage's stills, CHOOSE's cells at rest). The present never leaves such a true frame out to catch up
 * (its drawing is the copy's source: a left-out frame's copy keeps nothing). Never for a copy made every frame (a view, a
 * race's pictures): those are made again by the next frame drawn, and a frame-by-frame mark would stop the catch-up. */
void gfx_keep_frame(void);
/* (render1-a4q) a tile of the EFB begins (1) / ends (0) (menu_gx_tile_begin / _end): in a true frame the present leaves out
 * to catch up, the tile that a gfx_keep_frame keeps is the only drawing decoded with drawing on (GXAurora.h GX_AURORA_KEEP) */
void gfx_keep_tile(int begin);
/* Draws that wait for their pipelines (Aurora's GX_AURORA_SET_DRAWS_BLOCKING, upstream's AuroraSetDrawsBlocking), from
 * here in the stream: 1 on; 0 Aurora's own way again (a draw whose pipeline still compiles is left out of its frame,
 * unless the run's AURORA_DRAWS_BLOCKING=1 makes every draw wait). For a drawing whose result is copied once and read
 * every frame after (the emblem projectors' depth pictures, menu_emblem.c): left out, it stays wrong. Nothing without
 * Aurora. */
void gfx_draws_blocking(int on);
/* The request for the pictures after the true picture whose copy was at `q->position`; `view`: that picture's 3x4 view. */
void gfx_redraw_send(const gfx_redraw *q, const float view[12]);
/* The host's own corrections for the next gfx_redraw_send (aurora_present.h aurora_present_redraw_host): for each of its
 * first `pictures` pictures `kinds` 4x4s, the j-th for the draws marked AURORA_TAG_VIEW with sub-kind j + 1 (the menu's
 * pages and Garage room, menu.h menu_host_at). Nothing with an Aurora without it. */
void gfx_redraw_host(const float *corrections, uint32_t pictures, uint32_t kinds);
/* Object slots (aurora_present.h aurora_present_redraw_objects, AURORA_FEATURE_OBJECT_SLOTS; app/app_objects.c): for the
 * next gfx_redraw_send, for each of its first `pictures` pictures `slots` 4x4s, the j-th the whole correction of the draws
 * marked AURORA_TAG_OBJECT with slot j + 1. gfx_object_slots: how many slots the Aurora holds (255, 128 before
 * aurora/objslots; 0 without them: the marks are told only with them) */
#define GFX_TAG_OBJECT 9u   /* AURORA_TAG_OBJECT */
int gfx_object_slots(void);
void gfx_redraw_objects(const float *corrections, uint32_t pictures, uint32_t slots);
/* Flat slots (aurora_present.h aurora_present_redraw_flat, AURORA_FEATURE_FLAT_SLOTS; app/app_flat.c): the same for the
 * game's own 2D, the j-th 4x4 the whole correction of the flat draws marked AURORA_TAG_FLAT with slot j + 1, in the space
 * their vertices are sent in. gfx_flat_slots: 1 with an Aurora that has them (the marks are told only then) */
#define GFX_TAG_FLAT 10u   /* AURORA_TAG_FLAT */
int gfx_flat_slots(void);
void gfx_redraw_flat(const float *corrections, uint32_t pictures, uint32_t slots);
/* Layer 1's own pictures between for the next gfx_redraw_send (aurora_present.h AuroraRedrawLayer, the same layout:
 * aurora_present_redraw_layer, AURORA_FEATURE_REDRAW_LAYER): the outgoing race of a live course fade, drawn as layer 1, its
 * true view, its machines' places in it and each picture's corrections (the core's runahead.h LayerFor). Nothing with an
 * Aurora without it (its draws then stay as the true picture has them). */
typedef struct gfx_redraw_layer_picture {
    float camera[16];
    float machine[GFX_REDRAW_MACHINES][16];
} gfx_redraw_layer_picture;
typedef struct gfx_redraw_layer {
    uint32_t machines;
    float at[GFX_REDRAW_MACHINES][3];
    float view[12];
    uint32_t pictures;
    gfx_redraw_layer_picture picture[GFX_REDRAW_MOST];
} gfx_redraw_layer;
void gfx_redraw_layer_send(const gfx_redraw_layer *layer);
/* Versus's split screen (aurora_present.h AuroraRedrawViews, the same layout: aurora_present_redraw_views): for the next
 * gfx_redraw_send, screens 1 to views - 1, each laid out as a layer (its true view, its machines' places and each picture's
 * corrections); the request's own fields are screen 0's. Sent only with views > 1; nothing with an Aurora without it (every
 * screen then takes screen 0's corrections, as before). */
#define GFX_REDRAW_SCREENS 4
typedef struct gfx_redraw_views {
    uint32_t views;
    gfx_redraw_layer screen[GFX_REDRAW_SCREENS - 1];
} gfx_redraw_views;
void gfx_redraw_views_send(const gfx_redraw_views *views);
/* (world-s3) THE OTHER VIEWS of the held course (gfx_fzr_world.c; handbook/gfx.md "The held course", "Other views"): this frame's,
 * set by a host on the game thread before the frame's drawing ends (presentation only, copied; at most 4; set again each frame).
 * Each is drawn from the held course after the sorted pass of the shown race's frame: its camera the last held view's times `move`
 * (world -> world, 3x4 rows: the view sees move x the world), its region mask worked out by the renderer from `region`
 * (gfx_fzr_world.h WRegion: all, or the place, the groups held, the track node), its picture `rect` (flags 1: logical EFB
 * units, cleared first; the main view's lens), its detail as for a picture 1 / lod as tall. `view` names it, from 1 */
typedef struct gfx_world_more_view {
    uint32_t view, flags;
    float move[12];
    struct { int32_t index; float pos[3]; uint32_t mode, group; } region;
    float rect[4], lod;
} gfx_world_more_view;
void gfx_world_more(const gfx_world_more_view *v, uint32_t n);
/* (world-s3) THE GAME's REGION INPUTS, where fn_1_9C724 uses them (its site, app-sites.tsv): the place it tests the trigger
 * volumes at (`pos`: the game's own bytes), its group and stored totals, the mask before them (0x80000000 alone: every group).
 * gfx_world_region_more: groups the native program adds to the mask after it (menu.c menu_view_groups) */
void gfx_world_region_seen(const void *pos, uint32_t group, uint32_t stored, uint32_t mask);
void gfx_world_region_more(uint32_t groups);
/* The command stream's place at the last copy to the display handed to Aurora: the write-gather bursts the GPU had read
 * when it read the copy, in bytes (the recomp's FrameRedraw::ReadPosition at the XFB copy x 32; gfx_aurora.c). */
uint64_t gfx_copy_position(void);
/* The bursts the CPU has written so far, in bytes (the recomp's FrameRedraw::WrittenPosition x 32): a high-refresh
 * request's place, taken at the frame tick; the copy closing the list written by then has that place (or a burst more)
 * once the GPU reads it. */
uint64_t gfx_written_position(void);

/* the hooks called from the game's own frame (the joined program's app-sites.tsv rows): when is GFX_VIEW_BEFORE, 0 or 1 */
void gfx_run_view_hook(uint32_t viewport, int when);
void gfx_run_overlay_hook(void);
/* The GPU's FIFO read ahead (gfx_frame.c): the game's commands written so far read by the GPU now, in order, when more
 * than `over` bytes wait and the GPU has read the frame before; 1 when nothing written is left unread */
int gfx_fifo_catch_up(uint32_t over);
/* The race HUD (fn_1_C7224) left out of the frame while hidden (the menu demo: no HUD behind the menu). A switch of the
 * drawing's own, never a word of the game's: the game's HUD byte (G+0x10) and the words beside it are the race's state
 * the step reads (fn_1_3EF14 copies the race info only while G+0x12 is set; zeroed, the sound's fn_1_A24CC read a
 * null seat at the go), and the step runs between the view hooks (fn_1_407C). The joined program's app-sites.tsv
 * row asks gfx_hud_hidden() beside the game's own test.
 * THE WORD HAS ONE OWNER (render1-vk144; app/app_hud.h): `owner` is asked once EVERY shown frame, at the shown race's drawing's
 * start (gfx_run_frame_layers, draw_body) or, in a frame no race draws (the game's own Options, app_gameopts.c), at the
 * frame's first 2D span (gfx_hud_layer_begin), and its answer (1 hidden) is the word until the next; there is no setter. The outgoing
 * race of a live fade (a background race's layer 1) never draws the HUD. */
void gfx_set_hud_owner(int (*owner)(void));
int gfx_hud_hidden(void);
/* THE HUD's PASS (render1-vk144: the scene load's hold is the game's HUD's only, main's call 2026-11-29): from this frame's
 * post point (GX_AURORA_POST) to the overlay's start the game's HUD is drawn, and only it; there gfx sends GX_AURORA_HUD_END
 * (gfx_hud_end: Aurora lays the picture kept at the post back by the HUD's share), so the host's overlay is never under the
 * hold; a part of ours that belongs to the HUD (the course map) takes the HUD's opacity itself (app/app_hud.h). With no
 * overlay the end is sent at the frame's end; a post made inside the overlay (the Garage's room) ends its pass at once.
 * THE CHECK: a host row (inside the overlay, or marked as the host's view: AURORA_TAG_VIEW) drawn while the pass is open
 * (gfx_hud_row, from the row writer), and a pass never ended by its frame's end, are counted (gfx_hud_check_counts;
 * app_hud.c's end line: FAILURE). */
void gfx_hud_end(void);
void gfx_hud_row(void);
/* THE HUD's OWN HOST PIECE (tags-2): `piece` draws once a frame right after the shown race's post point (gfx_run_post_point: the
 * world, its motion blur and the scene load done), FIRST in the HUD's pass: under the game's HUD (its 2D, drawn after) and under
 * the host's overlay, inside the scene load's hold (the HUD's share fades it as the HUD). The host's scope and view mark around it,
 * its draws straight to the GPU as the overlay's; the game's marks told again after it; its rows are the HUD's own for THE CHECK.
 * One user: the name tags (menu/menu.c menu_hud_piece, app/app_tags.h) */
void gfx_set_hud_piece(void (*piece)(void));
void gfx_hud_check_counts(unsigned long long *rows, unsigned long long *open);
/* Motion Blur (Options' GRAPHICS row, settings.json "motionBlur", OFF by default since 2026-11-22; app/OPTIONS.md): the program's one motion
 * blur, game-wide: the menu's flights, the Garage, the drive and races all get the same one. Aurora's (aurora/mblur
 * lib/gx/mblur.hpp, AURORA_FEATURE_MBLUR): every shown picture (true frames and pictures between) blurred along each
 * pixel's own motion since the picture before, as a camera's shutter open for gfx_motion_blur_shutter_ms(), so 60 and
 * 240 pictures a second look the same; after the world and before the HUD and the menu's 2D (gfx_post_point). Set at the
 * start and at once on a change (app_menu.c apply_now); presentation only. */
void gfx_set_motion_blur(int on);
int gfx_motion_blur(void);
int gfx_motion_blur_forced(void);   /* AURORA_MBLUR=1 in the environment: Motion Blur on whatever the settings say */
/* Per-pixel lighting (Options' GRAPHICS row, settings.json "perPixelLighting", off by default; app/OPTIONS.md): the game's
 * lights (the colour channels' lighting: same lights, attenuation, diffuse, material and ambient colours) worked out for each
 * pixel from the interpolated position and normal instead of at the vertices (Dolphin's per-pixel lighting); draws without
 * lighting are as before. A deviation from the console's look, so a switch. Set at the start and at once on a change
 * (app_menu.c apply_now); presentation only. */
void gfx_set_per_pixel_lighting(int on);
int gfx_per_pixel_lighting(void);
/* Motion Blur Shutter (the row under Motion Blur, settings.json "motionBlurShutter", native's own): the shutter time in
 * milliseconds, one of GFX_MOTION_BLUR_SHUTTERS, GFX_MOTION_BLUR_SHUTTER_DEFAULT the row's (subtle) default: both in
 * gfx_motion_blur.h, the one place the default is written. */
#include "gfx_motion_blur.h"
void gfx_set_motion_blur_shutter_ms(int ms);   /* (the nearest of the list) */
int gfx_motion_blur_shutter_ms(void);
int gfx_motion_blur_shutter_step(int ms, int step);   /* the list's next (step 1) or last (-1) from ms, held at its ends */
/* Where the world is drawn and the HUD and 2D come next: the motion blur here (GX_AURORA_POST), once a frame. The frame's
 * own place is after the ordered draws (gfx_run_post_point: app-sites.tsv after _prolog's fn_1_545B8, gfx_frame.c draw_body
 * the same), unless the overlay says it draws a world of its own (gfx_set_post_owner: the Garage's room); then the overlay
 * calls it after that world. */
void gfx_post_point(void);
void gfx_run_post_point(void);
void gfx_set_post_owner(int (*overlay_posts)(void));
/* Mirror mode (app/app_mirror.h; Aurora's lib/gx/mirror_vk.hpp): `seen` is told each of the shown race's views as it is set up
 * (gfx_run_view_hook's 0), `columns` is asked once a shown frame at its post point (0 none, 1 the whole picture, 2 its halves apart:
 * views side by side) and the race's post carries the answer (GX_AURORA_POST's flags): the world drawn left and right swapped, after
 * the motion blur and before the HUD. Nothing is sent to an Aurora without it (gfx_aurora_has_mirror). Picture only. */
void gfx_set_mirror(void (*seen)(uint32_t viewport), uint32_t (*columns)(void));
int gfx_aurora_has_mirror(void);
/* The scene load (Aurora's lib/gx/sload.cpp; app/app_sceneload.c, ~/projects/scene-load/README.md section 3 "The contract"):
 * `source` is asked once a frame at the post point of the shown race (never a background race's) for the frame's numbers
 * (the bytes and their size, NULL: none this frame); gfx_post_point puts them in the stream right before GX_AURORA_POST
 * (GX_AURORA_SCENE_LOAD 0x007A: 0x50, u16, u32 size, the bytes in the host's order) when gfx_scene_load_on(). Asked
 * whatever the Aurora, so the host can log what it would send. */
void gfx_set_scene_load(const void *(*source)(uint32_t *size));
int gfx_scene_load_on(void);   /* the running Aurora draws it (AURORA_FEATURE_SCENE_LOAD), or APP_SCENE_LOAD_STREAM_TEST=1 with none */
void gfx_scene_load_sent_counts(uint64_t *asked, uint64_t *sent);          /* frames the source gave numbers, frames sent */
void gfx_scene_load_read_counts(uint64_t *commands, uint64_t *bytes);      /* the device's reading of them (gfx_dev.c) */
/* Aurora's measure for the scene load (aurora_present_scene_load_extent, the contract's v4): -1 none in this Aurora (send v3's
 * bytes), 0 none made yet, 1 the newest: the farthest drawn thing's distance from the anchor (world units) in the newest
 * measured true frame that had the command, and that frame's command's clock */
int gfx_aurora_scene_load_extent(float *extent, float *clock);
/* The camera cut since the frame before (a course switch, the host's own): this frame's picture gets no motion. Also asked:
 * the core's cuts (gfx_set_cut_count: a count the core raises at each cut it judges) */
void gfx_motion_cut(void);
void gfx_set_cut_count(uint64_t (*cuts)(void));
/* The machine the motion blur holds sharp (its body has no motion; the burners' flames keep theirs): 1 + the racer index, 0 none (the menu's
 * flights: the world smeared, the followed machine sharp). Told in the next frame's stream, kept until changed. */
void gfx_motion_still(uint32_t machine);
/* More of the game's HUD runs as draw tasks and layers that also move their own state and start sounds, so they still
 * run whole: the face board fn_1_D27B8 (the portraits), the viewport banners fn_1_15C36C (draw tasks in fn_1_407C),
 * the message layer fn_1_C6F8C (the rivals' rings, the time HUD) and the font queue's drawing fn_1_4FD64 (the 2D
 * packets: the rings' black discs, the banners' texts). gfx-sites.tsv rows open a span over each (begin at its entry,
 * end on every return: a cleanup variable), and while the switch is set the span turns the colour and alpha writes
 * off (the GX library's GXSetColorUpdate/GXSetAlphaUpdate, put back at its end): the draws made and the depth
 * written as the game's, nothing seen. The switch holds for the whole frame (the HUD's one answer, gfx_set_hud_owner). */
int gfx_hud_layer_begin(void);       /* 1: this span turned the writes off */
void gfx_hud_layer_end(int *began);

typedef struct gfx_picture {
    const uint8_t *rgba;          /* top-left first, tightly packed; valid until the next take */
    uint32_t width, height;
    uint64_t copy;                /* the display copy it shows (1 the first since gfx_init) */
} gfx_picture;
/* The newest picture Aurora finished, if one came since the last take. 1 if one was taken. */
int gfx_take_picture(gfx_picture *out);
/* Waits up to `ms` for every frame handed over to be drawn (tests). 1 when all are. */
int gfx_wait_pictures(uint32_t ms);
/* A worker thread of the game's runs (1, app_os_run_workers) or has ended (0): the main-memory ranges it stores for the
 * GPU meanwhile (gfx_mem_written) are drawn, in each frame, from a copy made as that frame was drawn (gfx_dev.c,
 * "Worker textures held at their frame"), since Aurora reads textures when it decodes a frame, after its hand-over */
void gfx_worker_writes(int on);
/* [addr, addr + size) (main memory or presentation memory) drawn the same way from here on: a texture the game's own
 * thread writes again in the frame after it is drawn, before Aurora has read it (the title logo's fire, menu_titleart.c:
 * the title module's step writes its seed rows into the buffer the frame before drew; the console's GPU had read that
 * frame before the next one ran) */
void gfx_tex_hold(uint32_t addr, uint32_t size);
/* a range held by gfx_tex_hold let go (app_module.c: its module unlinked); held again later, it takes its places back */
void gfx_tex_unhold(uint32_t addr, uint32_t size);
/* an image-3 word (a texture's image base >> 5, BP 0x94..0x97 / 0xB4..0xB7's 24 bits) as the stream sends it: inside a held
 * range (gfx_tex_hold, a worker's), the range's copy as this draw finds it (made now if the range was written since the last), else
 * the word itself.
 * The immediate draw's map words (gfx_fzr_geom.c, VALUES) go through it, so the packet names the texels the stream draws */
uint32_t gfx_tex_held(uint32_t image3);
/* (render1-vk42) the writes told over held ranges so far: gfx_tex_held's copy is the range as its draw finds it (gfx_dev.c "TWO
 * CLOCKS"), so a caller that keeps the words it looked up looks them up again when this moves */
uint64_t gfx_tex_held_writes(void);

typedef struct gfx_counts {
    uint64_t frames, bursts, draws, xfb_copies, draw_done, tokens, unlinked_bursts, gp_bursts, unknown_opcodes,
        no_handler;
    uint64_t stream_bytes;
} gfx_counts;
void gfx_get_counts(gfx_counts *out);

/* The pipelines of what is about to be drawn first: `set` names a set of Aurora's shipped pipeline seed ("course N").
 * Aurora compiles every pipeline its seed knows ahead from its start; this puts that set's at the front. Nothing without
 * Aurora or with one that lacks it. */
void gfx_pipelines_ahead(const char *set);
/* The start's veil (Aurora's aurora_present_veil, AURORA_FEATURE_VEIL): the picture shown held black while every frame is still
 * drawn (each draw's pipeline asked for), so the program's first pictures never show a frame with draws left out while their
 * pipelines compile (the owner's "half rendered version of the track" at a first start, 2026-11-19). ask 1: held (before
 * Aurora's start: from its first picture); 0: shown from the first frame Aurora draws whole after the ask; -1: shown now, whole or
 * not (the cap); 2: the state only. Returns 0 shown, 1 held, 2 held until a whole frame, 3 held for fzr's pipelines (nogx6v: its
 * makers still at the screen's forms; the host's cap waits longer), -1 an Aurora without it (nothing held).
 * app_menu.c "The start's veil" decides when. */
int gfx_veil(int ask);
/* (render1-a3r15) the presents that reached the window since the start, any kind (the start cover's ring frames included):
 * any thread; -1 when not known (no Aurora, or one without aurora_present_shown). app_driver.c's alive event reads it */
long long gfx_presents_shown(void);
/* (nogx11) whether the renderer prepares every pipeline up front, behind the start's preparing screen (Aurora's
 * AURORA_FEATURE_PREPARED_UP_FRONT, always on): then nothing is warmed later (app_races.c: the live fade's warm-up
 * sends no hidden frame and waits for nothing). 0 not, or an Aurora without it */
int gfx_prepared_up_front(void);
/* (nogxD2) THE START GATE (the owner 2026-11-23: "I would prefer if the race didn't start until all the graphics were prepared"):
 * gfx_prepare_waiting 1 while the up-front preparation still has work under the start's cover (0 done, none, or lifted);
 * gfx_idle_frame hands the renderer a frame with nothing of the game's (its cover and ring drawn on it): 1 handed, 0 not (the
 * renderer has frames still to draw, or none). app_main.c holds the game on them while the first is 1 */
int gfx_prepare_waiting(void);
int gfx_idle_frame(void);
/* (amd-072) NULL until the GPU's driver refused one of the game's pipelines (Aurora's aurora_present_pipelines_refused, any thread);
 * then the first refusal in words ("vkCreateGraphicsPipelines returned -3, VK_ERROR_INITIALIZATION_FAILED, for a link on <GPU>").
 * app_main.c start_gate stops the start with the player's message on it */
const char *gfx_pipelines_refused(void);
/* (lost-1) NULL until a Vulkan call of the renderer failed after its start (Aurora's aurora_present_device_failed, any thread; above
 * all a lost device, VK_ERROR_DEVICE_LOST: the renderer has stopped for the run); then that failure in words, and *lost (may be
 * NULL) 1 for a lost device. app_main.c ends the program at the frame's end with the player's message on it */
const char *gfx_device_failed(int *lost);

/* The EFB's render target size and the logical frame buffer it stands for (render width, height, logical width,
 * height) as Aurora's last frame began (aurora_present_render_size): 0 when unknown (no frame yet, or an Aurora without
 * it). A copy of x..x+w reads render pixels floor(x sx) .. ceil((x + w) sx) into a texture lround(w sx) wide, sx = render
 * width / logical width in float (menu_gx.c menu_gx_rect_exact picks rectangles where they agree: copies 1:1) */
int gfx_render_size(uint32_t out[4]);

void gfx_shutdown(void);

/* Main memory [addr, addr + size) was written where the console's GPU would read it next (the game's cache stores
 * before the GPU reads, a DMA into main memory): Aurora hashes the textures there again (gfx_dev.c, GFX_TEX_WRITES).
 * Guest addresses; main memory and the presentation part (sim_arena.h SIM_ARENA_PRES) are told, anything else is
 * no texture's. Every writer of main memory that the game's own
 * flushes do not cover (a host copy into it, a restore of memory) calls this, or the whole of it. */
void gfx_mem_written(uint32_t addr, uint32_t size);

/* The host's own drawing data in host memory (the menu's: port/native/menu README.md "The menu's drawing data in program
 * memory"), told in the stream where the drawing is (the game's thread, while it draws; each a few bytes into the
 * write-gather pipe), so none of it needs a place in the guest's memory:
 *   gfx_host_list     a display list in host memory called: read when the GPU side reads the call (gfx_dev.c, as a
 *                     list in main memory: by number through the list cache, or in place), never passed on. Its bytes
 *                     stay as they are until the frame is read (a host_give's wait covers it).
 *   gfx_host_texture  texture map `map`'s texels at a host address (GX_AURORA_LOAD_TEXOBJ, after the map's BP registers
 *                     the SDK's GXLoadTexObj wrote): Aurora keeps it by (`id`, `version`) and reads the texels when that
 *                     pair is first drawn; id 0: read at each draw, or the copy named by that address (below)
 *   gfx_host_copy_key EFB copies to a texture at BP 0x4B address `physical` (one of the host's own, which no texture of
 *                     main memory's is read at) named by a host key from here on (GX_AURORA_COPY_DEST_HOST), in place
 *                     of the address's place in main memory; only with gfx_host_copies()
 *   gfx_host_forget_copy a copy's key let go in Aurora (before the memory is anyone else's)
 * gfx_host_copies: 1 when Aurora takes copies named by host keys (aurora_present_features AURORA_FEATURE_HOST_COPIES) */
void gfx_host_list(const void *list, uint32_t size);
void gfx_host_texture(uint32_t map, const void *texels, uint32_t w, uint32_t h, uint32_t gx_format, uint32_t id,
                      uint32_t version);
void gfx_host_copy_key(uint32_t physical, const void *key);
void gfx_host_forget_copy(const void *key);
int gfx_host_copies(void);

/* The vertices our drawing draws, told (the Garage's grid measures each machine's real drawn bounds with it, once:
 * menu_garage.c grid_measure). Between _begin and _end the command processor's side (gfx_dev.c) tells fn each vertex
 * position of every draw in a display list called, as the console's transform would place it: decoded by the vertex
 * descriptor and format in force and through the position matrix the vertex names (its own index, or the current one),
 * as loaded inside the span. So the game's own draw of a model says where every part of it lands, with nothing of the
 * model's format known here. The bytes go on to the renderer as ever. _begin: 1 when it can tell (our drawing goes
 * straight to the GPU, gfx_dev_direct: read as written), else 0 and nothing is told. _end: what was told and what
 * was not (`unread`: draws outside a list, with an indexed position or under a matrix not loaded in the span).
 * The tap is the calling thread's: only that thread's drawing is told (another race reading its stream on its own
 * thread meanwhile never sees it). */
typedef struct {
    uint32_t draws, vertices, unread;
} gfx_vertex_tap_stats;
int gfx_vertex_tap_begin(void (*fn)(void *user, const float at[3]), void *user);
void gfx_vertex_tap_end(gfx_vertex_tap_stats *st);
/* after a _begin that answered 1: `prim` is told each draw's kind (GX's primitive, the opcode's top five bits: 0x80
 * quads, 0x90 triangles, 0x98 a strip, 0xA0 a fan, 0xA8.. lines and points) and its vertex count before its vertices,
 * so the taps make faces (the EMBLEM station's "from this face": menu_garage.c garage_stand_pick). A draw whose
 * vertices stop part way (a matrix not loaded in the span) tells fewer than `count`. Off again at _end */
void gfx_vertex_tap_prims(void (*prim)(void *user, unsigned op, unsigned count));

/* Two races at once (port/native/app/README.md, "Two races at once"). gfx_background: 1 while a background race runs:
 * its GX stream is read by the devices as ever (the draw-done and token interrupts its frames wait for) and handed to no
 * sink, its texture writes are told in its own memory (render1-vk96: GX_AURORA_MEM_WRITTEN_IN), and the view and overlay hooks (the menu) are not called for it.
 * gfx_init_background: a background race's GXInit (its devices in its own arena; Aurora is the process's).
 * gfx_move_ram: the cut, after the old race's last frame: from here on in the stream Aurora reads main memory at `ram`
 * (GX_AURORA_RAM_BASE: every hash memo of the old memory void; the new race's writes behind told in its own memory, render1-vk96). gfx_aurora_can_move_ram: the
 * running Aurora takes that command (an Aurora without it: no second race). */
extern __thread int gfx_background;
/* Layers (gfx_dev.c; Aurora's GX_AURORA_LAYER, AURORA_FEATURE_LAYER): a background race drawn in the shown race's frame.
 * gfx_layer, set by app_races.c while a background race runs: 0 its stream goes nowhere (as before), 1 it is the
 * outgoing race of a fade (its frames kept, its GX state none of the next cut's), 2 the coming race (its frames kept,
 * the last whole one replayed by gfx_layer_send as the warm-up). gfx_layer_send (the shown race's drawing's start):
 * that race's last whole frame into the stream as layer `layer` over its main memory `ram`, the shown race's after it;
 * `flags` GXAurora.h's (render scale, host kind, followed machine); 1 sent, 0 none (no frame kept, no Aurora with it).
 * gfx_layer_fork (just before gfx_move_ram at a fade's start): layer 1's state taken from the race shown until now.
 * gfx_layer_frames: whole frames kept for the layer so far. */
/* Views (GXAurora.h layers 3 .. GFX_LAYERS - 1; app_views.c): an instance's race drawn into the shown frame each frame as a
 * kept layer, as the fade's layer 1 is (its frames whole and in order), with no view hook (its own
 * camera), copied by the menu to the view's key and laid where the menu wants. GFX_LAYER_STILL in gfx_layer_send's flags:
 * drawn in true frames only (Aurora leaves its passes out of the pictures between; its copy stands).
 * gfx_view_layers_on: the running Aurora takes them (AURORA_FEATURE_VIEW_LAYERS). gfx_layer_sends: a layer's sends, and
 * those that sent the same whole frame again. A view's layer goes in at once, after every byte the shown race wrote so
 * far, the command processor made to read them first (the shown frame's copy to the display among them); where it cannot
 * (the GPU has not read the frame before), by its place in the stream as the fade's layers: gfx_view_puts counts both,
 * and the sends where the read and written counts were not even with all read (0 when the byte counts are right). */
#define GFX_LAYERS 11
#define GFX_VIEW_LAYER 3
#define GFX_VIEWS_MOST (GFX_LAYERS - GFX_VIEW_LAYER)
#define GFX_LAYER_STILL (1u << 20)
int gfx_view_layers_on(void);
void gfx_layer_sends(int layer, uint64_t *sent, uint64_t *again);
void gfx_view_puts(uint64_t *caught_up, uint64_t *by_place, uint64_t *uneven);
extern __thread int gfx_layer;
int gfx_layer_on(void);
int gfx_layer_send(int layer, uint8_t *ram, uint32_t flags);
/* (render1-vk172) a layer's picture at divisor `scale`: the EFB's top-left gfx_layer_side(W, scale) x gfx_layer_side(H,
 * scale) logical pixels, the rectangle Aurora draws the whole layer into and the menu keeps and clears (aurora_present.h
 * AURORA_LAYER_SIDE: one rule, so nothing of the layer is left in the shown picture) */
uint32_t gfx_layer_side(uint32_t side, int scale);
void gfx_layer_fork(uint8_t *old_ram);
void gfx_layer_forget(int layer);
void gfx_layer_hand_over(int layer);   /* (render1-vk163) a cut to the race behind: its frame being filled's given packets into the shown stream */
uint64_t gfx_layer_frames(int layer);
/* (render1-vk148) the layer frames laid into the shown stream: the newest laid frame's number << 32 | a mask of the 32 before it (bit k:
 * that number - k was laid); a race behind's flights by it (gfx_fzr_given.c bg_resolve) */
uint64_t gfx_layer_laid(int layer);
int gfx_layer_drawn(int layer);   /* 1: the layer's last whole frame has draws (layer 1 is sent only then) */
/* the shown race's drawing's start: fn sends the layers (app_races.c); the outgoing race's view hook (menu.c), called
 * as gfx_set_view_hook's is, for a background race drawn as layer 1 */
void gfx_set_frame_layers(void (*fn)(void));
void gfx_run_frame_layers(void);
void gfx_layer_drop(uint8_t *ram);
void gfx_copy_waits_off(void);   /* the shown race's next shadow pictures not waited for (a live cut's first drawing) */   /* a race that faded live is freed: Aurora's copies kept at its keys go */   /* (the joined program: app-sites.tsv, the draw half's start) */
void gfx_set_layer_view_hook(gfx_view_fn fn);
int gfx_init_background(void);
void gfx_move_ram(uint8_t *ram);
/* The shown race's role handed from one thread to another at a cut to a race of another thread (app_races.c "Race
 * threads"): gfx_role_give on the thread that showed it (its shown counts kept for the taker), gfx_role_take on the
 * thread that shows the new race from here (those counts its own, and the new race's lists still to read, which its
 * own thread counted, the shown ones: gfx_move_ram's part) */
void gfx_role_give(void);
void gfx_role_take(void);
/* The next race's textures made ahead (gfx_dev.c): the ones the background race's stream loads are kept; from
 * gfx_next_textures_go (at its gate: `ram` its main memory, as gfx_move_ram's) gfx_next_textures_step sends a share of
 * them a frame, about budget_bytes of texels, into the shown race's stream, and is 1 once all are sent (1 at once with an
 * Aurora that has no GX_AURORA_PREPARE_TEXTURE, gfx_next_textures_on 0). The cut ends it. */
int gfx_next_textures_on(void);
void gfx_next_textures_go(uint8_t *ram);
int gfx_next_textures_step(uint32_t budget_bytes);
int gfx_aurora_can_move_ram(void);
/* The retire queue (gfx_aurora.c): memory a frame's drawing may read (another race's arena, host buffers named in the
 * stream) is freed only once Aurora itself reports that it has decoded every frame that may name it
 * (aurora_present_decoded: the frames handed over whose reading of main memory is over).
 * gfx_fence(): the count of frames handed over that covers everything put into the stream so far: the frames handed + 2
 * (the GP reads a frame's list at the next frame's start, and a layer waits in the stream for that read to reach it:
 * gfx_layer_send); gfx_fence_passed(f): Aurora has decoded that far, or reads no more (stopped, or no Aurora).
 * gfx_retire(fn, arg, what): fn(arg) runs on the game thread once the fence taken now has passed (gfx_retire_tick, once a
 * frame from the frame loop); `what` names it in the log. Never waits. */
uint64_t gfx_fence(void);
int gfx_fence_passed(uint64_t fence);
void gfx_retire(void (*fn)(void *), void *arg, const char *what);
/* (render1-vk96, gfx_dev.c) a race let go: its writes behind not told yet (GX_AURORA_MEM_WRITTEN_IN) are dropped before its arena
 * is retired (`ram`: its main memory, physical 0) */
void gfx_race_memory_gone(uint8_t *ram);
void gfx_retire_tick(void);
/* (mem-1, gfx_fzr.c) a race freed: gfx_fzr_race_free, with its state loaded (app_races_free_state, any thread), gives back its
 * packet queue's buffers, the runs its entries not taken point to and the run it was building (gfx_geom_race_free); the buffers
 * the drain holds references into wait for gfx_fzr_race_buffers_retire (the game thread, at the race's arena's retirement) */
void gfx_fzr_race_free(void);
void gfx_fzr_race_buffers_retire(void);
void gfx_geom_race_free(void);

#ifdef __cplusplus
}
#endif
#endif
