/* gfx_aurora.c: Aurora draws the stream: aurora-present, the library the recomp's Aurora switch loads (recompcore
 * GXRuntime/include/gxruntime/aurora_present.h), loaded the same way, at run time. It reads display lists, vertex
 * arrays, textures and TLUTs in main memory by their addresses: the arena's main memory is the console's, so the
 * library is given it as the recomp gives it its guest RAM.
 *
 * The library is linked with -Bsymbolic and exports Aurora's own GX API; this program defines the decomp's GX
 * functions of the same names. Opened RTLD_LOCAL, neither sees the other's.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
/* Windows: the DLL by its full path, its own dependencies (Dawn, SDL3, the compilers) from its folder; a DLL binds
 * its imports to named DLLs, and this program exports nothing, so neither side can reach the other's names */
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#define RTLD_NOW 0
#define RTLD_LOCAL 0
static void *dlopen(const char *path, int flags)
{
    (void)flags;
    /* the altered search (the DLL's own folder for its dependencies) needs a path with backslashes */
    char p[1024];
    size_t n = 0;
    for (; path[n] && n < sizeof p - 1; n++)
        p[n] = path[n] == '/' ? '\\' : path[n];
    p[n] = 0;
    return (void *)LoadLibraryExA(p, 0, LOAD_WITH_ALTERED_SEARCH_PATH);
}
static void *dlsym(void *lib, const char *name) { return (void *)GetProcAddress((HMODULE)lib, name); }
static const char *dlerror(void)
{
    static char text[64];
    snprintf(text, sizeof text, "Windows error %lu", (unsigned long)GetLastError());
    return text;
}
static int setenv(const char *name, const char *value, int overwrite)
{
    (void)overwrite;
    return SetEnvironmentVariableA(name, value) && _putenv_s(name, value) == 0 ? 0 : -1;
}
#else
#include <dlfcn.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gxruntime/aurora_present.h"
#ifndef AURORA_FEATURE_TEXTURE_PACKS   /* (an older header: aurora/texpack's aurora_present.h has these; looked up by name) */
#define AURORA_FEATURE_TEXTURE_PACKS 16777216u
typedef struct AuroraTexturePacks {
    const char *root, *game_id, *dump_dir;
} AuroraTexturePacks;
typedef struct AuroraTexturePackState {
    uint32_t state, files, folders, reserved;
    uint64_t resident, resident_bytes, pending, prefetches, dumped;
} AuroraTexturePackState;
#endif
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_os.h"
#include "gfx.h"
#include "gfx_internal.h"
volatile uint64_t *gfx_given_held;   /* (render1-vk138: gfx_internal.h) */

#define GFX_AURORA_FEATURE_DECODED 32768u   /* aurora_present.h AURORA_FEATURE_DECODED: aurora_present_decoded (gfx_retire) */
static char s_unmet[400];   /* (render1-vk96) what the renderer requires and the GPU lacked (gfx_aurora_unmet) */
static int s_veil_asked;   /* gfx_veil(1) asked before Aurora's start */
static struct {
    void *lib;
    int (SIM_HOSTCALL *start)(const AuroraPresentConfig *);
    void *(SIM_HOSTCALL *list_alloc)(uint32_t, uint32_t *);   /* (nogxC2 B2p: the typed frame list is the only way) */
    void (SIM_HOSTCALL *list_put)(void *, uint32_t, uint32_t);
    void (SIM_HOSTCALL *frame)(uint64_t);
    int (SIM_HOSTCALL *take)(AuroraPresentPicture *);
    void (SIM_HOSTCALL *stats)(AuroraPresentStats *);
    void (SIM_HOSTCALL *stop)(void);
    uint64_t (SIM_HOSTCALL *decoded)(void);    /* aurora_present_decoded (the retire queue's fence) */
    uint32_t (SIM_HOSTCALL *features)(void);   /* optional (an Aurora without it has none of the features) */
    uint32_t (SIM_HOSTCALL *fzr_parts)(void);  /* optional: fzr's parts on (gfx_fzr.c) */
    void (SIM_HOSTCALL *ahead)(const char *);   /* optional: aurora_present_pipelines_ahead */
    int (SIM_HOSTCALL *render_size)(uint32_t *);   /* optional: aurora_present_render_size */
    int (SIM_HOSTCALL *veil)(int);   /* optional: aurora_present_veil (gfx.h gfx_veil) */
    uint64_t (SIM_HOSTCALL *shown)(void);   /* optional: aurora_present_shown (gfx.h gfx_presents_shown; any thread) */
    int (SIM_HOSTCALL *idle_frame)(void);        /* optional: aurora_present_idle_frame (gfx.h gfx_idle_frame) */
    int (SIM_HOSTCALL *prepare_waiting)(void);   /* optional: aurora_present_prepare_waiting */
    const char *(SIM_HOSTCALL *pipes_refused)(void);   /* optional: aurora_present_pipelines_refused (amd-072) */
    const char *(SIM_HOSTCALL *device_failed)(int *);   /* optional: aurora_present_device_failed (lost-1) */
    uint64_t frames;
    /* high refresh (optional exports) */
    void (SIM_HOSTCALL *frame_at)(uint64_t);
    void (SIM_HOSTCALL *frame_request)(uint64_t, uint64_t);   /* optional: aurora_present_frame_request (row 16) */
    void (SIM_HOSTCALL *redraw)(const AuroraRedrawRequest *);
    void (SIM_HOSTCALL *redraw_view)(const float *);
    void (SIM_HOSTCALL *redraw_host)(const float *, uint32_t, uint32_t);   /* optional: aurora_present_redraw_host */
    void (SIM_HOSTCALL *redraw_objects)(const float *, uint32_t, uint32_t);   /* optional: aurora_present_redraw_objects */
    uint32_t (SIM_HOSTCALL *redraw_object_slots)(void);                       /* optional: aurora_present_redraw_object_slots */
    void (SIM_HOSTCALL *redraw_flat)(const float *, uint32_t, uint32_t);      /* optional: aurora_present_redraw_flat */
    void (SIM_HOSTCALL *redraw_layer)(const gfx_redraw_layer *);           /* optional: aurora_present_redraw_layer */
    void (SIM_HOSTCALL *redraw_views)(const gfx_redraw_views *);           /* optional: aurora_present_redraw_views */
    void (SIM_HOSTCALL *settings)(const void *);   /* optional: aurora_present_settings */
    void (SIM_HOSTCALL *motion_blur)(int);         /* optional: aurora_present_motion_blur */
    void (SIM_HOSTCALL *ppl)(int);                 /* optional: aurora_present_per_pixel_lighting */
    void (SIM_HOSTCALL *shape)(float);             /* optional: aurora_present_picture_shape */
    int (SIM_HOSTCALL *rays)(void);                /* optional: aurora_present_rays */
    int (SIM_HOSTCALL *hdr)(void);                 /* optional: aurora_present_hdr */
    int (SIM_HOSTCALL *vrr)(gfx_vrr *);            /* optional: aurora_present_vrr */
    int (SIM_HOSTCALL *crt)(gfx_crt *);            /* optional: aurora_present_crt */
    void (SIM_HOSTCALL *picture_rate)(float);      /* optional: aurora_present_picture_rate */
    uint64_t (SIM_HOSTCALL *screenshot)(const char *);   /* optional: aurora_present_screenshot (gfx_screenshot) */
    uint64_t (SIM_HOSTCALL *screenshot_done)(int *);     /* optional: aurora_present_screenshot_done */
    void (SIM_HOSTCALL *texture_packs)(const AuroraTexturePacks *);           /* optional: aurora_present_texture_packs */
    void (SIM_HOSTCALL *disc_reader)(const AuroraDiscReader *);               /* (gpu-1 piece 6) aurora_present_disc_reader */
    void (SIM_HOSTCALL *texture_pack_state)(AuroraTexturePackState *);        /* optional: aurora_present_texture_pack_state */
    int (SIM_HOSTCALL *sl_extent)(float *, float *);   /* optional: aurora_present_scene_load_extent (the scene load's v4) */
    int rays_wanted;      /* the model files go to Aurora (the rays asked on): from the start's switches, then the settings' */
    int rays_shown;       /* Aurora's rays in the picture, as last told to gfx_aurora_rays_shown */
    uint64_t written, copy_position;
    /* row 16 (CUTOUT E): the requests sent (their serial = s.redraw calls, as Aurora counts them) and their places, paired
     * with a copy here at the pipe's reader, where a copy's place is exact; Aurora pairs by the serials it is told */
    uint64_t req_sent, req_paired, req_at[8], req_late;
    int redraw_on;
    void (*pump)(void);   /* gfx_config.pump: the window's messages taken in the waits below */
} s;
static void real_handed(void);   /* (render1-vk151: the fences' count of the game's frames, gfx_fence below) */

void gfx_stream_use_aurora(int on);
static void texture_packs_started(void);   /* (custom textures: gfx_texture_packs, below) */
static void disc_reader_tell(void);       /* (gpu-1 piece 6: gfx_disc_reader_set, below) */

extern void (*sim_draw_mark)(uint32_t tag);   /* sim_rules_picture.c: the game's draw marks */
extern void (*sim_draw_ident)(uint32_t material, uint32_t object);   /* sim_rules_ident.c: the draws' identities */
#ifndef AURORA_FEATURE_DRAW_IDENT
#define AURORA_FEATURE_DRAW_IDENT 8u   /* (an older header: the bit as aurora/rtid's aurora_present.h has it) */
#endif
/* The look: Aurora's switches a game's start sets */
static void look_switches(void)
{
    /* Aurora's window stays hidden for its whole life and still draws: without this switch a hidden window counts as
     * paused (Aurora's window.cpp is_paused), no frame begins, and every picture is black (Linux: SDL's hidden X11
     * window). Never shown, never focused: the renderer draws offscreen. */
    setenv("AURORA_HIDDEN_WINDOW", "1", 1);
    /* (said to be Aurora's switch, not a hidden run's word, to a child that inherits this environment: Update.exe's
     * restart after "Restart to update" starts the new version with it. This process latched its own start before:
     * entry_cpu.h app_start_hidden_env) */
    {
        int app_start_aurora_hidden_at_start(void);   /* entry_cpu.c */
        if (!app_start_aurora_hidden_at_start())
            setenv("PICONET_AURORA_HIDDEN_OWN", "1", 1);
    }
    /* ... and can take no focus nor have a taskbar button even shown by mistake (SDL_WINDOW_NOT_FOCUSABLE |
     * SDL_WINDOW_UTILITY, Aurora's window.cpp): the program's own window is the player's */
    setenv("AURORA_WINDOW_NEVER_ACTIVE", "1", 1);
    /* Into the program's window the game is drawn at the window's own pixels (the screen's resolution: 2560x1440 on a
     * 1440p monitor) times Options' Render scale (50-100%, aurora-present's follow_window, at each change of the window's
     * client size or the setting); the present's blit scales it to the window. The game's 640x448 frame buffer stays the
     * logical one; viewports, scissors and copies map from it. The renderer draws by fzr alone in every mode, the original
     * game's among them (nogxN: the same parts; the parts only read). */
    /* The motion blur (Aurora's lib/gx/mblur.hpp, AURORA_FEATURE_MBLUR): its shaders at every start, Motion Blur on or
     * off, so a start's pipelines are the same either way; AURORA_MBLUR=0 in the environment leaves it out
     * (a comparison). The motion target itself only while Motion Blur is on (gfx_set_motion_blur: the program's settings
     * are read before Aurora starts, app_step.c app_gx_ready): off at the start, Aurora makes no pipeline for it. */
    (void)gfx_motion_blur_forced();   /* (the player's AURORA_MBLUR=1, read before the line below sets it for Aurora) */
    if (!getenv("AURORA_MBLUR"))
        setenv("AURORA_MBLUR", "1", 1);
    if (!getenv("AURORA_MBLUR_TARGET"))
        setenv("AURORA_MBLUR_TARGET", gfx_motion_blur() ? "1" : "0", 1);
    /* Per-pixel lighting (Aurora's lib/gx/look_keys.hpp, AURORA_FEATURE_PPL) as the program's settings have it at the start
     * (gfx_set_per_pixel_lighting before gfx_init: app_step.c), so the start's pipelines are its form */
    setenv("AURORA_PPL", gfx_per_pixel_lighting() ? "1" : "0", 1);
    /* High refresh's switches (AURORA_REDRAW, its bundles and pacing: the core's aurora_switches.cpp HIGH_REFRESH_SET) are
     * the core's, set before Aurora loads (app_core.cpp: app_core_config from the launch file, app_core_defaults from
     * the program's flags) */
}

int gfx_aurora_start(const void *config)
{
    const gfx_config *c = (const gfx_config *)config;
    s.lib = dlopen(c->aurora_library, RTLD_NOW | RTLD_LOCAL);
    if (!s.lib) {
        fprintf(stderr, "gfx: cannot load %s: %s\n", c->aurora_library, dlerror());
        return -1;
    }
#define SYM(field, name)                                                         \
    do {                                                                        \
        *(void **)&s.field = dlsym(s.lib, name);                                \
        if (!s.field) {                                                         \
            fprintf(stderr, "gfx: %s has no %s\n", c->aurora_library, name);   \
            return -1;                                                          \
        }                                                                       \
    } while (0)
    SYM(start, "aurora_present_start");
    SYM(list_alloc, "aurora_present_list_alloc");
    SYM(list_put, "aurora_present_list_put");
    SYM(frame, "aurora_present_frame");
    SYM(take, "aurora_present_take");
    SYM(stats, "aurora_present_stats");
    SYM(stop, "aurora_present_stop");
    SYM(decoded, "aurora_present_decoded");   /* (required: memory is freed by Aurora's own count, gfx_retire) */
    SYM(disc_reader, "aurora_present_disc_reader");   /* (gpu-1 piece 6: the walk reads through the host's disc layer) */
    *(void **)&s.features = dlsym(s.lib, "aurora_present_features");
    *(void **)&s.fzr_parts = dlsym(s.lib, "aurora_present_fzr_parts");
    if (!s.features || !(s.features() & GFX_AURORA_FEATURE_DECODED)) {
        fprintf(stderr, "gfx: %s does not report the frames it has decoded (AURORA_FEATURE_DECODED): this program frees a "
                "frame's memory by that report; an Aurora from aurora/live with it is needed\n", c->aurora_library);
        return -1;
    }
    *(void **)&s.ahead = dlsym(s.lib, "aurora_present_pipelines_ahead");
    {   /* (render1-vk138, no-late-reads.md "THE RECEIPTS") what the renderer holds of what it was given (gfx_fzr_given.c reads it) */
        volatile uint64_t *(SIM_HOSTCALL *held)(void) = 0;
        *(void **)&held = dlsym(s.lib, "aurora_present_given_held");
        gfx_given_held = held ? held() : 0;
    }
    look_switches();
    s.pump = c->pump;
    *(void **)&s.render_size = dlsym(s.lib, "aurora_present_render_size");
    *(void **)&s.veil = dlsym(s.lib, "aurora_present_veil");
    __atomic_store_n((void **)&s.shown, dlsym(s.lib, "aurora_present_shown"), __ATOMIC_RELEASE);   /* (read by the hang watch's thread) */
    *(void **)&s.idle_frame = dlsym(s.lib, "aurora_present_idle_frame");
    *(void **)&s.prepare_waiting = dlsym(s.lib, "aurora_present_prepare_waiting");
    *(void **)&s.pipes_refused = dlsym(s.lib, "aurora_present_pipelines_refused");
    *(void **)&s.device_failed = dlsym(s.lib, "aurora_present_device_failed");
    *(void **)&s.sl_extent = dlsym(s.lib, "aurora_present_scene_load_extent");
    if (s_veil_asked && s.veil)
        s.veil(1);   /* (gfx_veil(1) before the start: held from Aurora's first picture) */
    AuroraPresentConfig a;
    memset(&a, 0, sizeof a);
    a.abi = AURORA_PRESENT_ABI;
    a.ram = ppc_mem_bias + 0x80000000u;
    /* main memory and the arena's presentation part above it (sim_arena.h SIM_ARENA_PRES: the menu's and the Garage's
     * models and textures): one range from 0x80000000, physical 0 up; Aurora reads only what the stream addresses, so
     * the window's part between them (0x81800000..) and the gap after it are never read */
    a.ram_size = SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE - SIM_ARENA_RAM;
    a.data_dir = c->aurora_data_dir;
    a.shot_prefix = c->shot_prefix;
    a.shots = c->shots;
    a.shot_count = c->shot_count;
    a.width = c->width ? c->width : 640;
    a.height = c->height ? c->height : 480;
    a.most_behind = 1800;          /* a test's frames may queue: never stop for falling behind */
    /* render scale 2 by default: at 1 (Aurora's NATIVE viewport policy, no window) every picture of this Aurora build
     * reads back black on Linux (lavapipe; not looked into further); at 2 (STRETCH) the pictures are the game's */
    a.scale = c->scale ? c->scale : 2;
    a.window = c->window;
    /* GFX_AURORA_LOG=FILE (a measuring tool): Aurora's line a frame (copy, its waits and stages in microseconds) */
    a.log_path = getenv("GFX_AURORA_LOG");
    *(void **)&s.frame_at = dlsym(s.lib, "aurora_present_frame_at");
    *(void **)&s.frame_request = dlsym(s.lib, "aurora_present_frame_request");
    *(void **)&s.redraw = dlsym(s.lib, "aurora_present_redraw");
    *(void **)&s.redraw_view = dlsym(s.lib, "aurora_present_redraw_view");
    *(void **)&s.redraw_host = dlsym(s.lib, "aurora_present_redraw_host");
    *(void **)&s.redraw_objects = dlsym(s.lib, "aurora_present_redraw_objects");
    *(void **)&s.redraw_object_slots = dlsym(s.lib, "aurora_present_redraw_object_slots");
    *(void **)&s.redraw_flat = dlsym(s.lib, "aurora_present_redraw_flat");
    *(void **)&s.redraw_layer = dlsym(s.lib, "aurora_present_redraw_layer");
    *(void **)&s.redraw_views = dlsym(s.lib, "aurora_present_redraw_views");
    {
        const char *r = getenv("AURORA_REDRAW");
        s.redraw_on = s.frame_at && s.redraw && s.redraw_view && r && r[0] == '1';
    }
    /* the picture's shape (optional in the library: an older one keeps its 16:9) */
    *(void **)&s.shape = dlsym(s.lib, "aurora_present_picture_shape");
    if (s.shape && c->picture_shape > 0)
        s.shape(c->picture_shape);
    /* the picture's settings while running (optional: an older library keeps the start's switches) */
    *(void **)&s.settings = dlsym(s.lib, "aurora_present_settings");
    *(void **)&s.motion_blur = dlsym(s.lib, "aurora_present_motion_blur");   /* (Motion Blur while running: gfx_aurora_motion_blur) */
    *(void **)&s.ppl = dlsym(s.lib, "aurora_present_per_pixel_lighting");   /* (Per-pixel lighting while running) */
    *(void **)&s.hdr = dlsym(s.lib, "aurora_present_hdr");   /* (Options' HDR row: gfx_aurora_hdr) */
    *(void **)&s.vrr = dlsym(s.lib, "aurora_present_vrr");   /* (Options' VRR row: gfx_aurora_vrr) */
    *(void **)&s.crt = dlsym(s.lib, "aurora_present_crt");   /* (Options' CRT simulation row: gfx_aurora_crt) */
    *(void **)&s.picture_rate = dlsym(s.lib, "aurora_present_picture_rate");   /* (gfx_aurora_picture_rate) */
    *(void **)&s.screenshot = dlsym(s.lib, "aurora_present_screenshot");   /* (the screenshot key: gfx_screenshot) */
    *(void **)&s.screenshot_done = dlsym(s.lib, "aurora_present_screenshot_done");
    /* the rays as the start has them (AURORA_RT 1 or 2, the Ray tracing option's set, and AURORA_RT_SHOWN not 0), then the settings'
     * rays word (gfx_aurora_settings); an Aurora without aurora_present_rays keeps the start's */
    *(void **)&s.rays = dlsym(s.lib, "aurora_present_rays");
    {
        const char *e = getenv("AURORA_RT"), *shown = getenv("AURORA_RT_SHOWN");
        s.rays_wanted = e && (e[0] == '1' || e[0] == '2') && !(shown && shown[0] == '0');
        s.rays_shown = s.rays_wanted;
    }
    disc_reader_tell();
    if (c->before_start)   /* (render1-a3r4, G1) the input's SDL gamepads: the library and SDL3 are loaded, no picture yet */
        c->before_start();
    if (!s.start(&a)) {
        fprintf(stderr, "gfx: aurora_present_start refused (its ABI is not %d)\n", AURORA_PRESENT_ABI);
        return -1;
    }
    /* the first course's pipelines first, from the start of Aurora's compiles (before its own start is waited for) */
    if (s.ahead && c->pipelines_first)
        s.ahead(c->pipelines_first);
    texture_packs_started();
    gfx_stream_use_aurora(1);
    /* Aurora's own start (its window, its device, its caches) is waited for before the game goes on, on every platform. With the
     * game's thread feeding it at full speed from the first frame, that start never finished on Windows (runs a2..a4: 300 frames
     * in, none drawn in 165 s); with the game held for it, it takes under a second with warm caches. An empty frame (copy 0: never
     * a shot) is drawn once Aurora is up. (render1-vk98) Linux waits too: a start that FAILED is known below, so the player is
     * told why (the requirements' message, app_step.c app_gx_ready: app_start_why + app_fail's last resort) where the game went
     * on with no picture before. */
    s.frame(0);
    s.frames++;
    real_handed();
    for (int ms = 0; ms < 30000; ms += 10) {
        AuroraPresentStats st;
        memset(&st, 0, sizeof st);
        s.stats(&st);
        if (st.frames_drawn >= 1 || st.failed || st.stopped || st.fatal)
            break;
        /* the program's window answers its messages meanwhile (its swap chain is made from Aurora's thread) */
        if (s.pump)
            s.pump();
#if defined(_WIN32)
        Sleep(10);
#else
        struct timespec ts = {0, 10 * 1000 * 1000};
        nanosleep(&ts, 0);
#endif
    }
    {   /* (render1-vk96) a GPU or driver without what the renderer requires (its one list: the library's lib/vk/vk_core.inl): the
         * start fails with the missing one named (gfx_aurora_unmet, the start's message to the player), not a broken picture */
        const char *(SIM_HOSTCALL *unmet)(void) = 0;
        *(void **)&unmet = dlsym(s.lib, "aurora_present_unmet");
        AuroraPresentStats st;
        memset(&st, 0, sizeof st);
        s.stats(&st);
        const char *why = st.failed && unmet ? unmet() : NULL;
        if (why) {
            snprintf(s_unmet, sizeof s_unmet, "%s", why);
            fprintf(stderr, "gfx: Aurora could not start: the GPU or its driver lacks %s\n", s_unmet);
            return -1;
        }
    }
    sim_draw_mark = gfx_game_mark;   /* the game's draw marks (sim_rules_picture.c) reach Aurora's stream */
    { void gfx_fzr_copies_start(void); gfx_fzr_copies_start(); }   /* gfx_fzr_copies.c: the render-to-texture corners' targets, part on */
    { void gfx_fzr_hud_start(void); gfx_fzr_hud_start(); }   /* gfx_fzr_hud.c: the game's 2D (APP_TEST_2D: its measure) */
    { void gfx_fzr_geom_start(void); gfx_fzr_geom_start(); }   /* gfx_fzr_geom.c: the model files' loads and frees told, the module on */
    { void gfx_fzr_imm_start(void); gfx_fzr_imm_start(); }   /* gfx_fzr_imm.c: (render1-vk102, stage 2) the immediate row at every GXBegin */
    /* the draws' identities, only to an Aurora that reads them and wants them (its G-buffer or rays on), and with a ray set made
     * ready only while the rays are asked for (gfx_aurora_settings) */
    if ((gfx_aurora_features() & AURORA_FEATURE_DRAW_IDENT) && (s.rays_wanted || !getenv("AURORA_RT_SHOWN")))
        sim_draw_ident = gfx_draw_ident;
    return 0;
}

/* fzr's parts on in this Aurora (gfx_fzr.c; 0: none, or an Aurora without them) */
uint32_t gfx_aurora_fzr_parts(void) { return s.lib && s.fzr_parts ? s.fzr_parts() : 0u; }
/* a function of the library's that gfx_dev.c's reader looks up once by name (the stage clocks, the stream's host command
 * lengths; the recorder's are gone, render1-vk30): NULL with no library or an Aurora without it */
void *gfx_aurora_rec_sym(const char *name) { return s.lib ? dlsym(s.lib, name) : NULL; }

/* (kept once asked: the library's features are its start's; each call made three getenvs in Aurora, several times a
 * frame: waste-audit AUDIT.md #11) */
unsigned gfx_aurora_features(void)
{
    static unsigned have, features;
    if (!s.lib || !s.features)
        return 0u;
    if (!have)
        features = s.features(), have = 1;
    return features;
}
#ifndef AURORA_FEATURE_RAM_BASE
#define AURORA_FEATURE_RAM_BASE 16u   /* GX_AURORA_RAM_BASE (aurora/live's aurora_present.h, course-switch) */
#endif
int gfx_aurora_can_move_ram(void) { return (gfx_aurora_features() & AURORA_FEATURE_RAM_BASE) != 0; }

uint64_t gfx_aurora_pictures(void)
{
    if (!s.lib || !s.stats)
        return 0;
    AuroraPresentStats st;
    memset(&st, 0, sizeof st);
    s.stats(&st);
    return st.frames_drawn + st.pictures_between;
}

void gfx_aurora_frames(uint64_t *in, uint64_t *drawn)
{
    *in = *drawn = 0;
    if (!s.lib || !s.stats)
        return;
    AuroraPresentStats st;
    memset(&st, 0, sizeof st);
    s.stats(&st);
    *in = st.frames_in, *drawn = st.frames_drawn;
}

int gfx_aurora_on(void) { return s.lib != 0; }
const char *gfx_aurora_unmet(void) { return s_unmet[0] ? s_unmet : NULL; }
/* the scene load's measure (gfx.h): -1 this Aurora has none (no aurora_present_scene_load_extent: the contract's v3), 0 none
 * made yet, 1 the newest (the farthest drawn thing's distance from the anchor, world units, and its frame's clock) */
int gfx_aurora_scene_load_extent(float *extent, float *clock)
{
    if (!s.lib || !s.sl_extent)
        return -1;
    float e = 0, c = 0;
    if (!s.sl_extent(&e, &c))
        return 0;
    if (extent)
        *extent = e;
    if (clock)
        *clock = c;
    return 1;
}

/* ---- (gpu-1 piece 6) the walk's disc (gfx.h gfx_disc_reader_set): kept, told once before Aurora's start ---- */
static gfx_disc_reader s_disc;
static int s_disc_set, s_disc_told;
static char s_disc_build[256];
static void disc_reader_tell(void)
{
    if (!s.lib || !s.disc_reader || !s_disc_set || s_disc_told)
        return;
    const AuroraDiscReader r = {s_disc.user, s_disc.count, s_disc_build, s_disc.entry, s_disc.read, s_disc.source};
    s.disc_reader(&r);
    s_disc_told = 1;
}
void gfx_disc_reader_set(const gfx_disc_reader *reader)
{
    if (!reader || s_disc_set)
        return;
    s_disc = *reader;
    snprintf(s_disc_build, sizeof s_disc_build, "%s", reader->build ? reader->build : "");
    s_disc.build = s_disc_build;
    s_disc_set = 1;
    disc_reader_tell();
}

/* ---- custom textures (gfx.h gfx_texture_packs): the words kept, told at Aurora's start and at each change ---- */
static struct {
    int set, told;
    char root[1040], game_id[16], dump[1040];
} tp;
static void texture_packs_tell(void)
{
    if (!s.lib || !s.texture_packs || !tp.set || tp.told)
        return;
    const AuroraTexturePacks p = {tp.root, tp.game_id, tp.dump};
    s.texture_packs(&p);
    tp.told = 1;
    fprintf(stderr, "gfx: custom textures %s%s%s%s%s\n", tp.root[0] ? "from " : "off", tp.root, tp.root[0] ? " for " : "",
            tp.root[0] ? tp.game_id : "", tp.dump[0] ? " (dumping textures)" : "");
}
static void texture_packs_started(void)
{
    if (gfx_aurora_features() & AURORA_FEATURE_TEXTURE_PACKS) {
        *(void **)&s.texture_packs = dlsym(s.lib, "aurora_present_texture_packs");
        *(void **)&s.texture_pack_state = dlsym(s.lib, "aurora_present_texture_pack_state");
    }
    texture_packs_tell();
}
void gfx_texture_packs(const char *root_utf8, const char *game_id, const char *dump_utf8)
{
    const char *r = root_utf8 ? root_utf8 : "", *g = game_id ? game_id : "", *d = dump_utf8 ? dump_utf8 : "";
    if (tp.set && !strcmp(tp.root, r) && !strcmp(tp.game_id, g) && !strcmp(tp.dump, d))
        return;
    snprintf(tp.root, sizeof tp.root, "%s", r);
    snprintf(tp.game_id, sizeof tp.game_id, "%s", g);
    snprintf(tp.dump, sizeof tp.dump, "%s", d);
    tp.set = 1, tp.told = 0;
    texture_packs_tell();
}
void gfx_texture_pack_state_get(gfx_texture_pack_state *out)
{
    memset(out, 0, sizeof *out);
    out->state = -1;
    if (!s.lib || !s.texture_pack_state)
        return;
    AuroraTexturePackState a;
    memset(&a, 0, sizeof a);
    s.texture_pack_state(&a);
    out->state = (int)a.state;
    out->files = a.files, out->folders = a.folders;
    out->resident = a.resident, out->resident_bytes = a.resident_bytes, out->pending = a.pending;
    out->prefetches = a.prefetches, out->dumped = a.dumped;
}
void (*gfx_aurora_rays_shown)(int shown);
int gfx_aurora_rays(void) { return s.lib && s.rays ? s.rays() : -1; }
#define GFX_AURORA_FEATURE_HDR 262144u   /* aurora_present.h AURORA_FEATURE_HDR: the host's own HDR setting */
int gfx_aurora_hdr(void)
{
    return s.lib && s.hdr && (gfx_aurora_features() & GFX_AURORA_FEATURE_HDR) ? s.hdr() : GFX_HDR_NONE;
}
#define GFX_AURORA_FEATURE_SCREENSHOT 1048576u   /* aurora_present.h AURORA_FEATURE_SCREENSHOT: the player's screenshot */
int gfx_screenshots(void)
{
    return s.lib && s.screenshot && s.screenshot_done && (gfx_aurora_features() & GFX_AURORA_FEATURE_SCREENSHOT);
}
int64_t gfx_screenshot(const char *path_utf8)
{
    return gfx_screenshots() ? (int64_t)s.screenshot(path_utf8) : GFX_SHOT_NONE;
}
uint64_t gfx_screenshot_done(int *ok)
{
    *ok = 0;
    return gfx_screenshots() ? s.screenshot_done(ok) : 0;
}
#define GFX_AURORA_FEATURE_VRR 2097152u   /* aurora_present.h AURORA_FEATURE_VRR: the host's VRR */
#define GFX_AURORA_FEATURE_CRT 4194304u   /* aurora_present.h AURORA_FEATURE_CRT: the host's CRT beam simulator */
int gfx_aurora_crt(gfx_crt *out)
{
    memset(out, 0, sizeof *out);
    out->size = (uint32_t)sizeof *out;   /* (aurora_present.h AuroraCrtState: the same members) */
    return s.lib && s.crt && (gfx_aurora_features() & GFX_AURORA_FEATURE_CRT) ? s.crt(out) : 0;
}
int gfx_aurora_vrr(gfx_vrr *out)
{
    memset(out, 0, sizeof *out);
    out->size = (uint32_t)sizeof *out;   /* (aurora_present.h AuroraVrrState: the same members) */
    return s.lib && s.vrr && (gfx_aurora_features() & GFX_AURORA_FEATURE_VRR) ? s.vrr(out) : 0;
}
void gfx_aurora_picture_rate(double hz)
{
    if (s.lib && s.picture_rate && (gfx_aurora_features() & GFX_AURORA_FEATURE_VRR))
        s.picture_rate((float)hz);
}
double gfx_aurora_picture_hz(double screen_hz)
{
    gfx_vrr v;
    if (!gfx_aurora_vrr(&v))
        return screen_hz;
    return v.vrr == 1 && v.cap_hz > 0 && (double)v.cap_hz < screen_hz ? (double)v.cap_hz : screen_hz;
}
/* (passes-1) the picture's settings told with a change in them: their count (gfx.h gfx_aurora_settings_serial) */
static uint64_t s_settings_serial;
static gfx_picture_settings s_settings_last;
uint64_t gfx_aurora_settings_serial(void) { return __atomic_load_n(&s_settings_serial, __ATOMIC_RELAXED); }
int gfx_aurora_settings(gfx_picture_settings *settings)
{
    if (memcmp(settings, &s_settings_last, sizeof *settings) != 0)
        s_settings_last = *settings, __atomic_add_fetch(&s_settings_serial, 1, __ATOMIC_RELAXED);
    if (!s.lib || !s.settings)
        return -1;
    const int told = settings->rays != GFX_RAYS_AS_STARTED && s.rays;
    /* HDR's word comes after the rays' in the struct: to an Aurora with the HDR setting the struct goes whole, the rays as
     * they are now when the program has no word of its own for them (no window: their set is the start's) */
    const int hdr = (gfx_aurora_features() & GFX_AURORA_FEATURE_HDR) != 0;
    if (!told && hdr)
        settings->rays = s.rays && s.rays() >= 1;
    /* VRR's and CRT simulation's words come last: only to an Aurora that has VRR (an older one checks nothing past its own
     * struct, but is told its own size; one with VRR and no CRT simulation copies what its struct holds and reads 0 in the place
     * black frame insertion had) */
    const int vrr = (gfx_aurora_features() & GFX_AURORA_FEATURE_VRR) != 0;
    settings->size = vrr ? (uint32_t)sizeof *settings
                   : told || hdr ? (uint32_t)offsetof(gfx_picture_settings, vrr) : (uint32_t)offsetof(gfx_picture_settings, rays);
    if (told) {
        /* the files and the draws' identities from now on (the files opened before told again: app_dvd.c, on the turn on) */
        const int want = settings->rays != 0;
        __atomic_store_n(&s.rays_wanted, want, __ATOMIC_RELAXED);
        if (gfx_aurora_features() & AURORA_FEATURE_DRAW_IDENT)
            sim_draw_ident = want ? gfx_draw_ident : NULL;
    }
    s.settings(settings);
    return 0;
}
void gfx_aurora_motion_blur(int on)
{
    static int told = -1;
    if (!s.lib || !s.motion_blur || told == (on != 0))
        return;   /* (before Aurora's start: look_switches reads gfx_motion_blur(); the same word again: nothing) */
    told = on != 0;
    s.motion_blur(told);
}
void gfx_aurora_per_pixel_lighting(int on)
{
    static int told = -1;
    if (!s.lib || !s.ppl || told == (on != 0))
        return;   /* (before Aurora's start: look_switches reads gfx_per_pixel_lighting(); the same word again: nothing) */
    told = on != 0;
    s.ppl(told);
}
int gfx_aurora_has_per_pixel_lighting(void) { return s.lib && s.ppl; }
void gfx_aurora_picture_shape(float width_over_height)
{
    if (s.lib && s.shape)
        s.shape(width_over_height);
}
/* the veil (gfx.h gfx_veil, Aurora's aurora_present_veil) */
int gfx_aurora_veil(int ask)
{
    if (!s.lib) {   /* (before Aurora's start: kept, asked of it once it is up) */
        if (ask == 1 || ask == 0 || ask == -1)
            s_veil_asked = ask == 1;
        return s_veil_asked ? 1 : -1;
    }
    return s.veil ? s.veil(ask) : -1;
}
/* the presents that reached the window (gfx.h gfx_presents_shown): any thread; -1 none known (no Aurora, or one without it) */
long long gfx_aurora_presents_shown(void)
{
    uint64_t (SIM_HOSTCALL *shown)(void) = (uint64_t (SIM_HOSTCALL *)(void))__atomic_load_n((void **)&s.shown, __ATOMIC_ACQUIRE);
    return shown ? (long long)shown() : -1;
}
void gfx_aurora_pipelines_ahead(const char *set)
{
    if (s.lib && s.ahead)
        s.ahead(set);
}

/* High refresh: each copy's place in the command stream (aurora_present_frame_at), which a request names to belong to it.
 * Counted as the recomp counts it (recompcore VideoCommon/FrameRedraw.cpp, AuroraPresent.cpp OnXFBCopy): in the
 * write-gather pipe's bursts, the ones the CPU has written (a request's place, taken at the frame tick) against the
 * ones the GPU has read (a copy's place, when the command processor reads the copy). The game fills each frame's FIFO
 * while the GPU reads the one before (unlinked, handed over at the next frame's start: gfx_dev.c gfx_gpu_run), and the
 * GPU reads every burst once, in order, so a burst read and a burst written count the same place. At the tick of frame
 * N the CPU has written frame N-1's list to its end; its copy (the true picture the request's machines and camera are
 * of) comes when the GPU reads that end, at the same count, and Aurora takes it then. The bytes handed
 * to Aurora were counted before (2026-11-15, hfrghost): at the tick the GPU had read only frame N-2's list, so every
 * request went with the copy before its own, a step older than its view and its machines (the rivals one step back
 * against the request's places, by a step of the menu camera's turn: World, left standing in the pictures between).
 *
 * In bytes (32 a burst), not the recomp's bursts: Aurora takes a request with a copy up to kRedrawMostBurstsAfterCopy
 * (4096) either side of it, the recomp's slack for Dolphin's read position, which moves by whole passes of the FIFO.
 * Here a copy's place is exact: the request's, or one burst past it (the copy's command still in the pipe's last,
 * part-filled burst at the tick). The request comes ~15 ms before its copy (the GPU reads frame N-1's list at frame
 * N+1's start), while Aurora shows the copy before it; the menu's frames are 3400-4500 bursts (a race's ~8000), so
 * in bursts that copy, one step older, was within the slack too: a presenter idle when the request came could take
 * it with that copy (hidden test runs never did, their presenter still busy; the frame sizes measured 2026-11-15 in
 * the menu's flights). In bytes the slack is 128 bursts against a frame's 108 KB and more. */
static uint64_t bursts_read(void) { return gfx_shown_read; }   /* (the shown race's: gfx_internal.h) */
#define GFX_REDRAW_SLACK 4096u   /* bytes either side of a copy's place: Aurora's kRedrawMostBurstsAfterCopy (row 16's pairing) */
int gfx_redraw_on(void) { return s.lib && s.redraw_on; }
uint64_t gfx_copy_position(void) { return s.copy_position; }
uint64_t gfx_written_position(void) { return 32u * gfx_shown_written; }
void gfx_redraw_send(const gfx_redraw *q, const float view[12])
{
    if (!gfx_redraw_on())
        return;
    _Static_assert(GFX_REDRAW_MACHINES == AURORA_REDRAW_MACHINES && GFX_REDRAW_MOST == AURORA_REDRAW_MOST, "the layouts");
    _Static_assert(sizeof(gfx_redraw) == sizeof(AuroraRedrawRequest), "the layouts");
    s.redraw_view(view);
    /* (row 16) its serial and place; a place the last copy read already holds came after its copy (counted: the check) */
    s.req_sent++;
    s.req_at[s.req_sent & 7u] = q->position;
    if (s.frames && q->position + GFX_REDRAW_SLACK >= s.copy_position && q->position <= s.copy_position + GFX_REDRAW_SLACK)
        s.req_late++;
    s.redraw((const AuroraRedrawRequest *)q);
}
void gfx_redraw_host(const float *corrections, uint32_t pictures, uint32_t kinds)
{
    if (gfx_redraw_on() && s.redraw_host)
        s.redraw_host(corrections, pictures, kinds);
}
#define GFX_AURORA_FEATURE_OBJECT_SLOTS 131072u   /* aurora_present.h AURORA_FEATURE_OBJECT_SLOTS */
int gfx_object_slots(void)
{
    if (!s.lib || !s.redraw_objects || !(gfx_aurora_features() & GFX_AURORA_FEATURE_OBJECT_SLOTS))
        return 0;
    return s.redraw_object_slots ? (int)s.redraw_object_slots() : 128;   /* (a library from before the call holds 128) */
}
void gfx_redraw_objects(const float *corrections, uint32_t pictures, uint32_t slots)
{
    if (gfx_redraw_on() && gfx_object_slots())
        s.redraw_objects(corrections, pictures, slots);
}
#define GFX_AURORA_FEATURE_FLAT_SLOTS 524288u   /* aurora_present.h AURORA_FEATURE_FLAT_SLOTS */
int gfx_flat_slots(void)
{
    return s.lib && s.redraw_flat && (gfx_aurora_features() & GFX_AURORA_FEATURE_FLAT_SLOTS) != 0;
}
void gfx_redraw_flat(const float *corrections, uint32_t pictures, uint32_t slots)
{
    if (gfx_redraw_on() && gfx_flat_slots())
        s.redraw_flat(corrections, pictures, slots);
}
void gfx_redraw_layer_send(const gfx_redraw_layer *layer)
{
#ifdef AURORA_FEATURE_REDRAW_LAYER
    _Static_assert(sizeof(gfx_redraw_layer) == sizeof(AuroraRedrawLayer), "the layouts");
#endif
    if (gfx_redraw_on() && s.redraw_layer)
        s.redraw_layer(layer);
}
void gfx_redraw_views_send(const gfx_redraw_views *views)
{
#ifdef AURORA_REDRAW_SCREENS
    _Static_assert(GFX_REDRAW_SCREENS == AURORA_REDRAW_SCREENS && sizeof(gfx_redraw_views) == sizeof(AuroraRedrawViews), "the layouts");
#endif
    if (gfx_redraw_on() && s.redraw_views)
        s.redraw_views(views);
}

static long long now_us(void)
{
#if defined(_WIN32)
    static LARGE_INTEGER fq;
    LARGE_INTEGER c;
    if (!fq.QuadPart)
        QueryPerformanceFrequency(&fq);
    QueryPerformanceCounter(&c);
    return (long long)(c.QuadPart / fq.QuadPart) * 1000000 + (long long)(c.QuadPart % fq.QuadPart) * 1000000 / fq.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
#endif
}

/* GFX_PACE_LOG=<file> (a measuring tool): a line a copy, "copy,microseconds", the host's monotonic clock when the copy
 * is handed to Aurora: how evenly the true frames reach the presenter (the recomp's come on the console's VI moments) */
static void pace_log(uint64_t copy)
{
    static FILE *f;
    static int read;
    if (!read) {
        read = 1;
        const char *p = getenv("GFX_PACE_LOG");
        f = p ? fopen(p, "wb") : NULL;
    }
    if (!f)
        return;
    long long us = now_us();
    fprintf(f, "%llu,%lld\n", (unsigned long long)copy, us);
}

/* The pictures shown a second, said whenever it changes (owner 2026-11-15: "something set it back to 60" with High
 * refresh at 240, and no line in the log said so). Aurora's true frames and pictures between counted over each second
 * of the host's clock; a rate is said when two seconds in a row are off the one said last by more than 15% (a load's
 * or a hitch's lone second is not a change), with the game's own frames among them. */
static void shown_rate(void)
{
    static long long t0 = -1;
    static uint64_t p0, f0;
    static double said = -1, held = -1;
    if (!s.stats)
        return;
    const long long us = now_us();
    if (t0 >= 0 && us - t0 < 1000000)
        return;
    AuroraPresentStats st;
    memset(&st, 0, sizeof st);
    s.stats(&st);
    const uint64_t p = st.frames_drawn + st.pictures_between, f = st.frames_drawn;
    if (t0 < 0 || p < p0 || f < f0) {
        t0 = us, p0 = p, f0 = f;
        return;
    }
    const double secs = (double)(us - t0) / 1e6, rate = (double)(p - p0) / secs, own = (double)(f - f0) / secs;
    t0 = us, p0 = p, f0 = f;
    const int off = said < 0 || fabs(rate - said) > 0.15 * said;
    if (!off) {
        held = -1;
        return;
    }
    if (held < 0 || fabs(rate - held) > 0.15 * held) {   /* the first second off it: wait for the next */
        held = rate;
        return;
    }
    if (said < 0)
        fprintf(stderr, "gfx: pictures shown: %.0f a second (%.0f of them the game's own frames)\n", rate, own);
    else
        fprintf(stderr, "gfx: pictures shown: %.0f a second, was %.0f (%.0f of them the game's own frames)\n", rate, said, own);
    said = rate, held = -1;
}

/* The wait for the decoding, for the log at the end */
static struct {
    uint64_t waits, waited_us, gave_up;
} wd;

/* Until Aurora has decoded every frame handed over (aurora_present_decoded: its reading of main memory is over; or it
 * stopped), so that a test that must see each frame drawn from memory as the frame left it waits here
 * (GFX_AURORA_WAIT_DRAWN; the start movie's worker waited here in 2373d141 and 4cb2490a: that cost true frames at the
 * countdown, gfx_dev.c "Worker textures held at their frame" took its place). A catch-up frame counts with the next
 * frame drawn, and the last frame handed is never a catch-up (one needs 3 waiting behind it), so the count reaches the
 * frames handed. Bounded all the same: 1 s, 30 s in the tests that compare pictures (AURORA_TEST_LOCKSTEP,
 * AURORA_DRAWS_BLOCKING, GFX_AURORA_WAIT_DRAWN: blocking pipeline compiles), then it says so and goes on. */
void gfx_aurora_wait_drawn(void)
{
    if (!s.lib)
        return;
    static long long most_us = -1;
    if (most_us < 0)
        most_us = getenv("AURORA_TEST_LOCKSTEP") || getenv("AURORA_DRAWS_BLOCKING") || getenv("GFX_AURORA_WAIT_DRAWN") ? 30000000 : 1000000;
    const long long t0 = now_us();
    wd.waits++;
    for (;;) {
        const uint64_t decoded = s.decoded();
        if (decoded >= s.frames)
            break;
        if (s.pump)   /* (the window answers meanwhile: a wait can last a second, 30 s in tests) */
            s.pump();
        const long long t = now_us();
        if (t - t0 >= most_us) {
            if (++wd.gave_up <= 5)
                fprintf(stderr, "gfx: the wait for the decoding gave up after %lld ms: frame %llu handed over, %llu decoded\n",
                        (t - t0) / 1000, (unsigned long long)s.frames, (unsigned long long)decoded);
            break;
        }
#if defined(_WIN32)
        Sleep(t - t0 < 2000 ? 0 : 1);
#else
        struct timespec ts = {0, 200 * 1000};
        nanosleep(&ts, 0);
#endif
    }
    wd.waited_us += (uint64_t)(now_us() - t0);
}

/* frames handed over that Aurora has not decoded yet (gfx_internal.h; 0 with no Aurora or once it reads no more) */
uint64_t gfx_aurora_behind(void)
{
    if (!s.lib)
        return 0;
    const uint64_t decoded = s.decoded();
    return decoded >= s.frames ? 0 : s.frames - decoded;
}

void gfx_aurora_frame(uint64_t copy)
{
    /* Aurora's rays come into the picture or leave it (a frame's start on its thread): told on (one atomic load a frame) */
    if (s.rays) {
        const int shown = s.rays() == 2;
        if (shown != s.rays_shown) {
            s.rays_shown = shown;
            if (gfx_aurora_rays_shown)
                gfx_aurora_rays_shown(shown);
        }
    }
    pace_log(copy);
    s.copy_position = 32u * bursts_read();
    if (s.frame_at)
        s.frame_at(s.copy_position);
    if (s.frame_request) {   /* (row 16) this copy's request: the oldest unpaired one at its place; older ones passed theirs */
        uint64_t own = 0;
        if (s.req_sent - s.req_paired > 4u)
            s.req_paired = s.req_sent - 4u;   /* (Aurora's queue keeps 4: kRedrawMostWaiting; the oldest are gone) */
        while (s.req_paired < s.req_sent) {
            const uint64_t at = s.req_at[(s.req_paired + 1u) & 7u];
            if (at > s.copy_position + GFX_REDRAW_SLACK)
                break;   /* a later copy's */
            s.req_paired++;
            if (at + GFX_REDRAW_SLACK >= s.copy_position) {
                own = s.req_paired;
                break;
            }
        }
        s.frame_request(own, s.req_paired);
    }
    s.frames++;
    s.frame(copy);
    real_handed();
    shown_rate();
    /* GFX_AURORA_WAIT_DRAWN=1 (tests): the game goes on only when Aurora has drawn this frame, so Aurora never reads
     * main memory the game has written for a later frame (AURORA_TEST_LOCKSTEP=1 waits only until Aurora takes it):
     * every texture Aurora reads is as the frame left it */
    static int wait_drawn = -1;
    if (wait_drawn < 0)
        wait_drawn = getenv("GFX_AURORA_WAIT_DRAWN") != NULL;
    if (wait_drawn)
        gfx_aurora_wait_drawn();
    /* GFX_AURORA_STATS=1: Aurora's counts every 100 frames as well as at the end */
    static int every = -1;
    if (every < 0)
        every = getenv("GFX_AURORA_STATS") ? 100 : 0;
    if (every && s.frames % (uint64_t)every == 0 && s.stats) {
        AuroraPresentStats st;
        memset(&st, 0, sizeof st);
        s.stats(&st);
        fprintf(stderr, "gfx: Aurora at frame %llu: %llu in, %llu drawn, %llu pictures, failed %u stopped %u fatal %u\n",
                (unsigned long long)s.frames, (unsigned long long)st.frames_in, (unsigned long long)st.frames_drawn,
                (unsigned long long)st.pictures, st.failed, st.stopped, st.fatal);
    }
}

int gfx_aurora_take(const uint8_t **rgba, uint32_t *w, uint32_t *h, uint64_t *copy)
{
    if (!s.lib)
        return 0;
    AuroraPresentPicture p;
    if (s.take(&p) != 1)
        return 0;
    *rgba = p.rgba, *w = p.width, *h = p.height, *copy = p.copy;
    return 1;
}

int gfx_aurora_wait(uint32_t ms)
{
    if (!s.lib)
        return 1;
    /* (by Aurora's decoded count: a frame its catch-up decoded and did not draw counts too, where the drawn count never
     * counted it and the wait went on until that count stood still) */
    for (uint32_t t = 0; t <= ms; t += 10) {
        if (s.pump)   /* (the window answers meanwhile) */
            s.pump();
        AuroraPresentStats st;
        memset(&st, 0, sizeof st);
        s.stats(&st);
        if (st.failed || st.stopped || st.fatal) {
            fprintf(stderr, "gfx: Aurora %s\n", st.failed ? "could not start" : st.fatal ? "had a fatal error" : "stopped");
            return 0;
        }
        if (s.decoded() >= s.frames)
            return 1;
#if defined(_WIN32)
        Sleep(10);
#else
        struct timespec ts = {0, 10 * 1000 * 1000};
        nanosleep(&ts, 0);
#endif
    }
    return 0;
}

/* ---- The retire queue (gfx.h): each entry runs once Aurora's own count of frames decoded (aurora_present_decoded) has
 * reached the fence taken when it was queued. Aurora reads main memory only while it decodes a frame's stream, so an
 * entry's memory is read by no frame handed after the fence's: gfx_fence covers what is in the stream and what still
 * waits to go into it (the GP's read of this frame's list at the next frame's start; a layer pending, gfx_layer_send).
 * Replaces the drawn-count waits and their give-up caps for what it holds: the drawn count left out every catch-up (146 of
 * 4254 in a start check), so a wait on it ran into its cap and freed whatever the cap said (an arena Aurora then read:
 * an access violation in texel_hash, 2026-11-16). ---- */
typedef struct {
    void (*fn)(void *);
    void *arg;
    const char *what;
    uint64_t fence;
    uint64_t queued;      /* the frames handed when it was queued (the log's wait in frames) */
} retire_entry;
static struct {
    retire_entry *e;
    unsigned n, cap;
    uint64_t done, most_frames;
} rq;

/* (render1-vk151) THE FENCE NAMES THE GAME's FRAMES, not a count of every frame handed over: the start gate's own frames
 * (gfx_idle_frame: the cover's picture, handed while the game's next frame waits for the up-front preparation) are handed and
 * decoded BETWEEN the game's frames, so "the frames handed + 2" passed while the game's frame that carries the stream read so far
 * (the GP reads a frame's list at the next frame's start) still waited: a packet put at the owner's first menu frame (the emblems'
 * four textures, ids 801-804 on the owner's data) was counted GIVEN AND NEVER RECEIVED one frame later and given again, and the
 * retire queue could free memory before the renderer had decoded the stream that names it. A fence is now the number of the game's
 * frame (s.frame's count + 2), and it has passed once Aurora has decoded as far as that frame's place among all frames handed */
enum { FENCE_RING = 4096 };
static uint64_t s_real;                       /* the game's frames handed (s.frame's: the start's empty frame among them) */
static uint64_t s_handed_at[FENCE_RING];      /* each one's place among every frame handed (s.frames after it) */
static void real_handed(void)
{
    const uint64_t n = s_real + 1;
    s_handed_at[n % FENCE_RING] = s.frames;
    __atomic_store_n(&s_real, n, __ATOMIC_RELEASE);
}
uint64_t gfx_fence(void) { return __atomic_load_n(&s_real, __ATOMIC_ACQUIRE) + 2; }
int gfx_fence_passed(uint64_t fence)
{
    if (!s.lib)
        return 1;
    const uint64_t real = __atomic_load_n(&s_real, __ATOMIC_ACQUIRE);
    if (fence > real)
        return 0;   /* (that frame not handed yet) */
    const uint64_t oldest = real >= FENCE_RING ? real - FENCE_RING + 1 : 0;
    return s.decoded() >= s_handed_at[(fence < oldest ? oldest : fence) % FENCE_RING];
}

void gfx_retire(void (*fn)(void *), void *arg, const char *what)
{
    if (rq.n == rq.cap) {
        unsigned cap = rq.cap ? rq.cap * 2 : 16;
        retire_entry *e = (retire_entry *)realloc(rq.e, cap * sizeof *e);
        if (!e) {
            fprintf(stderr, "gfx: retire: no memory for the queue: %s kept for the run\n", what);
            return;
        }
        rq.e = e, rq.cap = cap;
    }
    retire_entry *x = &rq.e[rq.n++];
    x->fn = fn, x->arg = arg, x->what = what, x->fence = gfx_fence(), x->queued = s.frames;
}

void gfx_retire_tick(void)
{
    if (!rq.n)
        return;
    const uint64_t decoded = s.lib ? s.decoded() : ~0ull;
    unsigned kept = 0;
    for (unsigned i = 0; i < rq.n; i++) {   /* (in order: fences only grow) */
        retire_entry x = rq.e[i];
        if (!gfx_fence_passed(x.fence)) {
            rq.e[kept++] = x;
            continue;
        }
        const uint64_t frames = s.frames - x.queued;
        if (frames > rq.most_frames)
            rq.most_frames = frames;
        rq.done++;
        fprintf(stderr, "gfx: retire: %s freed, %llu frames after it was let go (Aurora decoded %s%llu, its fence %llu)\n",
                x.what, (unsigned long long)frames, decoded == ~0ull ? "all: " : "", (unsigned long long)(decoded == ~0ull ? s.frames : decoded),
                (unsigned long long)x.fence);
        x.fn(x.arg);
    }
    rq.n = kept;
}

void gfx_aurora_stop(void)
{
    if (s.lib && s.stats && getenv("GFX_AURORA_STATS")) {
        AuroraPresentStats st;
        memset(&st, 0, sizeof st);
        s.stats(&st);
        fprintf(stderr, "gfx: Aurora: %llu frames in, %llu drawn, %llu pictures (%llu taken), %llu bytes, %llu draws left out, "
                "stopped %u failed %u fatal %u\n", (unsigned long long)st.frames_in, (unsigned long long)st.frames_drawn,
                (unsigned long long)st.pictures, (unsigned long long)st.pictures_taken, (unsigned long long)st.bytes_in,
                (unsigned long long)st.overflow_drops, st.stopped, st.failed, st.fatal);
    }
    if (wd.waits)
        fprintf(stderr, "gfx: the wait for the decoding (GFX_AURORA_WAIT_DRAWN): %llu waits, %.1f ms in all, %llu gave up\n",
                (unsigned long long)wd.waits, wd.waited_us / 1000.0, (unsigned long long)wd.gave_up);
    if (s.lib && s.stop)
        s.stop();
    /* (what still waits is left to the process's end: its owners may be gone) */
    fprintf(stderr, "gfx: retire: %llu freed once Aurora had decoded past them (the longest after %llu frames), %u still waiting at the stop\n",
            (unsigned long long)rq.done, (unsigned long long)rq.most_frames, rq.n);
}

/* THE START GATE (gfx.h gfx_idle_frame, gfx_prepare_waiting) */
int gfx_idle_frame(void)
{
    if (!s.lib || !s.idle_frame || !s.idle_frame())
        return 0;
    s.frames++;   /* (a frame handed over: gfx_aurora_wait's count) */
    return 1;
}
int gfx_prepare_waiting(void) { return s.lib && s.prepare_waiting ? s.prepare_waiting() : 0; }
const char *gfx_pipelines_refused(void) { return s.lib && s.pipes_refused ? s.pipes_refused() : NULL; }
const char *gfx_device_failed(int *lost) { return s.lib && s.device_failed ? s.device_failed(lost) : NULL; }
int gfx_render_size(uint32_t out[4]) { return s.render_size && s.render_size(out) ? 1 : 0; }
