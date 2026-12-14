/* menu.h: the start menu over the demo race, natively (README.md). The owner's specification: the menu stands in 3D
 * beside the followed machine (Direction D: leaning Saira words, one green leaning plate under the hovered word), the
 * camera follows that machine from the menu's angle and orbits to the next page's, the race behind drawn as the game
 * draws it, the words with a dark backing hugging each glyph. Everything is drawn with the decomp's GX library
 * into the game's own picture (gfx's overlay hook), so the renderer (Aurora, any build) needs nothing new.
 *
 * A frame, in the program's loop (gfx's or the joined program's):
 *
 *     menu_input(buttons)             the held buttons (MENU_BTN_*), from the input module (app/app_input.c) or a test's script
 *     menu_update(seconds)            the motion: hover, press, fold, the camera's orbit
 *     gfx_draw_frame()                with menu_view as gfx's view hook (the camera) and menu_overlay as its overlay
 *                                     hook (the backing and the menu, after the game's drawing)
 *
 * All calls from the drawing's thread; menu_view and menu_overlay run on the arena's stack (gfx calls them there).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_H
#define MENU_H
#include <stddef.h>
#include <stdint.h>
#include "sim_arena.h"
#ifdef __cplusplus
extern "C" {
#endif

#define MENU_BTN_UP 0x1u
#define MENU_BTN_DOWN 0x2u
#define MENU_BTN_OK 0x4u      /* A, Enter */
#define MENU_BTN_BACK 0x8u    /* B, Esc */
#define MENU_BTN_LEFT 0x10u   /* a value's step down (the Garage) */
#define MENU_BTN_RIGHT 0x20u  /* ... and up */
/* the Garage's own (README "The Garage's stations"): L and R a station's shelves or tabs (Q, E), X, Y and Z a station's
 * extras, START races the machine (the pad's Start gives MENU_BTN_START alone, never MENU_BTN_OK); the C-stick's left and right
 * (a flick; keys [ and ]) swing between the stations */
#define MENU_BTN_L 0x40u
#define MENU_BTN_R 0x80u
#define MENU_BTN_X 0x100u
#define MENU_BTN_Y 0x200u
#define MENU_BTN_Z 0x400u
#define MENU_BTN_START 0x800u
#define MENU_BTN_CLEFT 0x1000u
#define MENU_BTN_CRIGHT 0x2000u
/* a glyph alone, never a held button (menu_glyph.h): the main stick across (the replay viewer's scrub) */
#define MENU_GLYPH_STICK 0x10000u
/* a glyph alone: the C-stick's left as the race reads it (the drive's rewind: the pad the game gets, a keyboard by its
 * keyboard pad's mapped key, not the menu's [ ) */
#define MENU_GLYPH_RACE_CLEFT 0x20000u
/* the race's A, L and R as the game's pad has them (the C-stick rewind's resume and frame steps: the keyboard pad's
 * mapped keys, not the menu's Enter) */
#define MENU_GLYPH_RACE_A 0x40000u
#define MENU_GLYPH_RACE_L 0x80000u
#define MENU_GLYPH_RACE_R 0x100000u
/* the C-stick's up and down as the race reads them (the C-stick's save and load: the keyboard pad's mapped keys) */
#define MENU_GLYPH_RACE_CUP 0x800000u
#define MENU_GLYPH_RACE_CDOWN 0x1000000u
/* the D-pad's left and right alone (a pad's, never the stick's nor a key's), held with MENU_BTN_LEFT / MENU_BTN_RIGHT:
 * the main page and the drive step the demo's course with them (menu.c "The D-pad's course"); every other page reads
 * MENU_BTN_LEFT / MENU_BTN_RIGHT as before */
#define MENU_BTN_DLEFT 0x200000u
#define MENU_BTN_DRIGHT 0x400000u
/* the keyboard's Enter (with MENU_BTN_OK): it also opens the chat sidebar where there is chat (menu_online.c) */
#define MENU_BTN_ENTER 0x4000u
/* Social (menu_social.c): the window's Tab, a pad's Z (never the keyboard's: Z there is a key like any other) */
#define MENU_BTN_SOCIAL 0x8000u
/* 1 while the C-stick's left and right are the menu's buttons (the Garage): the analog cursor stays off then */
int menu_cstick_buttons(void);

typedef struct menu_config {
    const char *font_dir;     /* the folder with SairaCondensed-ExtraBold.ttf and SairaSemiCondensed-SemiBold.ttf */
    uint32_t seat;            /* the followed (marked) machine: 0, the player's own */
    uint32_t picture_width;   /* the picture's width on the screen in pixels, for the text's edges (0: the EFB's
                                 at render scale 2) */
    int title;                /* 1: the title view first (README.md "The title screen": the game's TV camera, the logo,
                                 PRESS START; Back on the main page returns to it); 0: the main page first, as before */
    uint32_t demo_course;     /* the demo picker's course as kept (settings.json "demoCourse"), 0 Shuffle */
    const char *demo_music;   /* ... and its track by its file's name ("demoMusic": "mutecity"), NULL or "" the course's own */
} menu_config;

/* After the arena holds a race (a snapshot, or the loader's) and before the first frame drawn with the hooks: the
 * fonts' distance fields baked into a block of program (host) memory (menu_gx_init: host_take; Aurora reads it by host
 * address). 0 on success; on failure the menu stays off and the hooks draw nothing. */
int menu_init(sim_arena *a, const menu_config *c);

/* The buttons held this frame (MENU_BTN_*): a press is a button held now and not in the frame before. */
void menu_input(uint32_t held);

/* The motion's clock: the seconds since the last update (tests: 1/60 a frame, deterministic). */
void menu_update(double seconds);

/* gfx's view hook (gfx_set_view_hook(menu_view, 0)): GFX_VIEW_BEFORE puts the menu's camera into viewport 0's camera
 * record (the game's own fn_1_5948 then builds the view, projection and culling from it), after = 0 adds the lens
 * shift to the projection, and the camera record is put back by the overlay hook (the frame's last drawing). */
void menu_view(void *user, uint32_t viewport, int after);

/* The camera for a picture between two true pictures (high refresh, hfrparity), from the camera's state as the last
 * true view (menu_view) left it; it changes nothing of the menu's (the state is stepped on a copy, by the same code as
 * a true view, so the next true step's inputs at the real time to the next view give exactly that view).
 *   machine_pose: the followed machine's body matrix at the picture (body +0x14C's form: 3x4, row-major), blended;
 *   road: the followed machine's road words at the picture, blended as its pose (points lerped, directions lerped and
 *         normalised, the reach the later step's); NULL holds the last true view's (the ground point moved with the
 *         machine: close, not exact);
 *   seconds: since the last true view.
 * Out: the view (world to camera, 3x4 row-major, as the camera record's +0xDC) and the lens shift at that moment, and
 * `proj`: the picture's own lens (its field of view in a title flight, its lens shift in a page change) against the
 * true picture's projection, as a view-space correction ahead of the view (3x4 row-major: x' = a x + b z, y' = a y):
 * the picture is drawn with the true projection times proj times view.
 * 0: no picture between (the drawn camera is not the menu's, no view yet, or the follow started afresh: a course
 * switch, a respawn). */
typedef struct menu_road_words {
    float reach;            /* the ground query's M+0x1C8: > 0 with the road in its reach */
    float ground_at[3];     /* M+0x1D4: the road's point under the machine */
    float ground_up[3];     /* M+0x1BC: the road's normal there */
    float course_fwd[3];    /* [M+0x49C] + 0x50: the course's forward at the machine's place */
} menu_road_words;
int menu_view_at(const float machine_pose[12], const menu_road_words *road, double seconds, float view[12],
                 float *lens_shift, float proj[12]);
/* At a request's start (DRAW_ASK = 1: the next true step has run): the game's own camera as that step left it, so that a
 * title flight's pictures between blend the game's camera toward it (menu_view_blend) instead of holding the last one */
void menu_game_camera_next(void);
/* The camera shown is the game's camera (README.md): the app calls restore before each of the game's own camera tasks
 * (fn_1_90E0, fn_1_EE44: the game's camera advanced from its own state) and apply after it (the camera the menu shows
 * put into the game's record, so that the step's and the drawing's culling, detail, billboards, sound and fog follow it) */
int menu_game_camera_restore(void);   /* (1: a camera of ours was in the record and went out) */
/* (render1-vk164) THE ONE BETWEEN's far end (app_menu.c app_menu_view_between): this step's camera as the next true view will
 * draw it (world to camera, the field's half tangent, the lens shift): 2 a camera of ours, 0 the game's own, -1 none */
int menu_step_view(float view[12], double *tanv, float *shift);
/* (hfr-flip) the field (degrees) of the camera record the game projects screen 0 from, as it is now (menu_step_view's
 * record: the chase's +8, a TV camera's +0x58); 0 none */
int menu_record_field(float *fovy);
int menu_game_camera_held(void);
void menu_game_camera_own(int on);   /* the core's tick: the game's own camera in its record (1), the shown back (0) */
void menu_game_camera_apply(void);
/* The core's view blend (app_core.h app_hfr_blend_view), set by the program; NULL: the game's camera of the last true
 * view, carried along with the machine */
extern void (*menu_view_blend)(const float a[12], const float b[12], double t, float out[12]);

/* Tests (APP_HFR_PICTURE_LOG): the camera the last true view drew, its vertical field (degrees), lens shift and the
 * menu's clock then; 1 the menu's camera, 2 the game's own (the title view), 0 none. menu_move_name: the move under
 * way ("main", "START", "BACK-cut", "main>solo", ...) */
int menu_drawn_camera(float view[12], float *fovy, float *shift, double *at);
void menu_move_name(char *out, int n);

/* High refresh: the menu's own drawing in a picture between, `seconds` after the last true view (menu_view_at's).
 * The menu draws its pages in its camera's frame (the machine's, Blender units) and the Garage's room in the game's
 * units, both from the camera's place and look point of the orbit (camera_now), which moves on in a picture between
 * as the race's view does. Each kind's correction is that picture's view times the true picture's inverse (4x4,
 * row-major, column vectors; aurora_present.h aurora_present_redraw_host), for the draws the menu marks with that
 * kind (gfx_draw_mark(MENU_MARK(kind + 1))): 0 the pages, 1 the room, 2 its stand (turning), 3 the machine on the
 * stand (turning the other way), 4 and 5 CHOOSE's focused machine and the one turning back (an Aurora with fewer kinds
 * leaves them as the true picture has them). What is fixed to the view (the anchor word, the 2D) is marked MENU_MARK(0) and
 * stays. A draw's mark is told by the call that loads its matrix and nowhere else: the pages' by menu_gx_load_in (menu.c
 * load), no frame by menu_gx_load_mtx and menu_gx_2d (menu_internal.h); the Garage's by its frame_* calls, which load the
 * game's matrices (menu_garage.c). So a draw cannot be drawn with one camera and moved by another's correction; Aurora's
 * redraw check (the run's "redraw check" line) counts any draw a picture between moved otherwise than the next true
 * picture had it. Kinds 6 and 7, the Garage's backdrop (the game's own, drawn with a camera and lens of its own): its
 * rings' scroll and its side frames', each band moved on along that camera's view by the game's law for it
 * (menu_garage.h garage_backdrop_host). From MENU_HOST_OWN_LENS on a kind is drawn with a lens that is not the menu
 * camera's: the lens of a picture between (menu_view_at's proj) is not put ahead of its correction (app_menu.c).
 * Returns 0 with no true view of the menu's (no corrections). */
#define MENU_HOST_KINDS 8   /* 4, 5: CHOOSE's live grid, its focused machine and the one turning back (menu_garage.h) */
#define MENU_HOST_OWN_LENS 6
#define MENU_MARK(kind) ((3u << 8) | (uint32_t)(kind))   /* AURORA_TAG_VIEW, sub-kind */
int menu_host_at(double seconds, float host[MENU_HOST_KINDS][16]);
/* the live fade's outgoing race (menu.c): its view hook (gfx.h gfx_set_layer_view_hook) and its layer's flags (GXAurora.h:
 * its followed machine; its pictures between are its own request's, app_races.c) */
void menu_layer_view(void *user, uint32_t viewport, int after);
uint32_t menu_layer_flags(void);

/* The blend of two poses (3x4 row-major, the axes in the columns, the place in the fourth) by t, rotation by the
 * shorter arc and place in a straight line: the page's mix of the rigid and the smoothed frame (follow_frame) uses it,
 * so that the menu's camera blends as the core's high refresh blends the machines. The program sets the core's
 * (app_core.h app_hfr_blend_pose) before menu_init; NULL (a tool without the core): the menu's own slerp and lerp. */
extern void (*menu_pose_blend)(const float a[12], const float b[12], double t, float out[12]);

/* gfx's overlay hook (gfx_set_overlay_hook(menu_overlay, 0)): the words' dark backing and the
 * menu over the game's picture; then the camera record and the HUD switches back, and the game's GX cache invalidated (its own
 * fn_80072808, as its screen effects do after drawing with GX directly). */
void menu_overlay(void *user);

/* 1 while the menu shows (the demo's camera and the HUD switch are on) */
int menu_active(void);

/* A race from the menu (M0): Solo -> RACE's START, taken once by the program (1: the course and the player's build,
 * the Garage's); menu_hide for the race, menu_show at the demo's next gate (the main page, input held until released).
 * menu_course_name: the game's own name of a course (its table, English). */
struct garage_build;
int menu_race_take(uint32_t *course, struct garage_build *b);
/* the race START would ask for now, while the RACE page stands at rest with no picker over it and nothing asked (1; 0
 * otherwise): the program may set that race up ahead (app_menu.c, the preload) */
int menu_race_peek(uint32_t *course, struct garage_build *b);
/* The modes (the mode picker, menu_modepick.h, README.md "The mode picker"; its first page Solo -> PRACTICE): the modes
 * the program lists (app/app_modes.h: the race with no mode, Quick Play's set, the player's own .fzmode files), each a
 * row; the chosen one's rows (its parameters, the machine setting's range, the CPU racers) with their values in words.
 * Practice's START is taken once by the program (1: the mode's place in the program's list and the course; the machine
 * is the Garage's build, as Solo -> RACE's). The hooks are the program's (app_menu.c); NULL: no modes. */
enum { MENU_MODE_NONE = 0, MENU_MODE_BUILT_IN = 1, MENU_MODE_YOURS = 2 };
typedef struct menu_mode_row {
    const char *name, *about;      /* (the about: the compiler's error for a file that does not compile) */
    const char *badge;             /* "KNOCKOUT" (a spicy mode's), "" none */
    int group;                     /* MENU_MODE_* */
    int bad;                       /* the file does not compile: it cannot start */
    int params;
    const char *pack;              /* the stat pack its file states itself, as shown ("GX Unleashed v5", "Stock" the disc's); NULL: it
                                    * races the main page's Stats (menu_stats_value) */
    const char *file;              /* YOURS: the file's name in the Modes folder ("tick-tally.fzmode"); "" otherwise */
    const char *path;              /* YOURS: the file's whole path (a host's own mode: MO_ACT_RULE_MODE_FILE); "" otherwise */
    const char *hash;              /* the compiled mode's hash (fzmode_hash, as a preset keeps it); "" none or bad */
} menu_mode_row;
enum { MENU_PARAM_STEPPER, MENU_PARAM_SWITCH, MENU_PARAM_CHOICE, MENU_PARAM_RANGE };   /* (app_modes.h APP_PARAM_*) */
typedef struct menu_mode_param {
    int kind;                      /* MENU_PARAM_*: the setting row it is drawn as (menu_setrow.h) */
    char label[64], value[64];
    int toggle, on;                /* a switch, and its state */
    int first, last;               /* at its range's ends */
    int count, chosen;             /* a choice of 2 to 6 drawn as segments (0: one value between arrows) */
    const char *names[6];
    float lo, hi;                  /* a range's ends, 0..1 */
    char key[32];                  /* the row's own name (app_modes.h app_mode_param_view.key): its key in the driver's tree */
} menu_mode_param;
extern int (*menu_modes_count)(void);
extern int (*menu_modes_row)(int i, menu_mode_row *out);
extern int (*menu_modes_param)(int i, int k, menu_mode_param *out);
extern void (*menu_modes_param_step)(int i, int k, int end, int step);   /* -1, +1; 0: a switch flips; end: a range's */
extern void (*menu_modes_param_amount)(int i, int k, int end, float amount);   /* a range's end dragged (0..1) */
extern int (*menu_modes_courses)(int i, uint32_t *out, int max); /* the mode's courses; 0 any */
extern void (*menu_modes_scan)(void);                            /* read the Modes folder again (the program's worker) */
extern int (*menu_modes_take_added)(void);                       /* a file just opened: its place in the list, once; -1 */
/* the program's list changed (a scan done): the page reads it again */
void menu_modes_changed(void);
int menu_practice_take(int *mode, uint32_t *course);
/* the practice START would ask for now: the Practice page at rest, or the choices after a practice with RETRY or NEXT
 * COURSE under the cursor (as menu_race_peek for the RACE page's race); rows moves on with every change of a row */
int menu_practice_peek(int *mode, uint32_t *course, uint32_t *rows);
/* EXIT on the main page, asked and chosen: 1 once, taken by the program, which closes as from the window's close
 * button (app_menu.c: app_window_closed) */
int menu_exit_take(void);
/* Options (menu_options.c, app/OPTIONS.md): the launcher's Settings on flat pages (tabs DISPLAY .. GAME), each row an
 * item the program answers for (app_menu.c over app_core.cpp's settings and app_input.h's ports). An item of the
 * CONTROLLER page's port rows takes the port shown (0..3); the others take 0. */
enum {
    MENU_OPT_WIDESCREEN, MENU_OPT_VERTICAL_SYNC, MENU_OPT_HIGH_REFRESH, MENU_OPT_SHOW_FRAME_RATE,
    MENU_OPT_RESOLUTION /* DISPLAY: the screen's modes (Windowed's size; Borderless the screen's) */, MENU_OPT_ANTI_ALIASING, MENU_OPT_ANISOTROPIC, MENU_OPT_RAY_TRACING, MENU_OPT_COLOURBLIND,
    MENU_OPT_VOLUME, MENU_OPT_OTHER_SOUNDS,
    MENU_OPT_SHOW_INPUTS,
    MENU_OPT_PORT_INPUT, MENU_OPT_PORT_DEVICE, MENU_OPT_GAME_CONTROLLER, MENU_OPT_RUMBLE_TEST, MENU_OPT_STICK_DEAD_ZONE,
    MENU_OPT_CSTICK_DEAD_ZONE,
    /* a port's own (app_input.h app_input_tune; the Advanced page, the GameCube page's Rumble): Outer dead zone, Response
     * curve, Slide at, Accelerator curve, Rumble, Rumble strength; their Reset to default (an action) */
    MENU_OPT_STICK_OUTER, MENU_OPT_STICK_CURVE, MENU_OPT_SLIDE_AT, MENU_OPT_ACCEL_CURVE, MENU_OPT_PORT_RUMBLE,
    MENU_OPT_RUMBLE_STRENGTH, MENU_OPT_TUNE_RESET,
    MENU_OPT_CONTROL0, MENU_OPT_PORT_RESET = MENU_OPT_CONTROL0 + 20,
    MENU_OPT_NAME,
    MENU_OPT_RECORD_RACES, MENU_OPT_RECORD_PRACTICE, MENU_OPT_REPLAY_FOLDER,
    MENU_OPT_FOLLOW_PROGRESSION, MENU_OPT_REDUCED_MOTION, MENU_OPT_SHOW_EMBLEMS, MENU_OPT_HIDE_SWEAR_WORDS,
    MENU_OPT_MOTION_BLUR, MENU_OPT_MOTION_BLUR_SHUTTER, MENU_OPT_MUSIC_VOLUME, MENU_OPT_EFFECTS_VOLUME,
    MENU_OPT_SKIP_TITLE,        /* GAME: Skip title screen (the main page first, from the next start) */
    MENU_OPT_SKIP_COURSE_INTRO, /* GAME: Skip course intro (a race starts at its countdown; app_direct.c app_intro_skip) */
    MENU_OPT_ST_ADVANCED,       /* STORAGE: Advanced (every other folder's row shown; menu_storage.h) */
    /* STORAGE (menu_storage.c over app/app_paths.h): your files' folder, each kind's (app_paths.h's order), the game disc,
     * the graphics cache, the program's own folder */
    MENU_OPT_ST_USER, MENU_OPT_ST_KIND0, MENU_OPT_ST_DISC = MENU_OPT_ST_KIND0 + 13 /* (APP_PATH_USER_KINDS: app_menu.c asserts it) */, MENU_OPT_ST_CACHE,
    MENU_OPT_ST_PROGRAM,
    MENU_OPT_HDR,               /* GRAPHICS: HDR (the picture on an HDR screen; greyed with its reason on another) */
    MENU_OPT_VRR,               /* DISPLAY: VRR (G-Sync / FreeSync); greyed with its reason on a screen without it */
    MENU_OPT_CRT,               /* CRT simulation (motion clarity): on no page for now (owner 2026-11-29; menu_options.c s_display) */
    MENU_OPT_IMPORT_SAVE,       /* GAME: Import save (a GameCube save of the game, .gci; only with the progression followed) */
    MENU_OPT_DISCORD,           /* ONLINE: Discord status (what you are doing, shown on Discord) */
    /* GAME: the program's updates (app/app_update.h): Update automatically, Check for updates (its value says where the
     * update stands), Restart to update (only while one is ready) */
    MENU_OPT_AUTO_UPDATE, MENU_OPT_UPDATE_CHECK, MENU_OPT_UPDATE_RESTART,
    MENU_OPT_CUSTOM_TEXTURES,   /* GRAPHICS: Load custom textures (texture packs in Dolphin's format, gfx.h gfx_texture_packs) */
    MENU_OPT_PER_PIXEL_LIGHTING,   /* GRAPHICS: Per-pixel lighting (the game's lights for each pixel; hidden with an Aurora without it) */
    MENU_OPT_MONITOR,           /* DISPLAY: Monitor (the screen the window opens on, from the next start; no row with one screen) */
    MENU_OPT_DISPLAY_MODE,      /* DISPLAY: Display mode (Borderless / Windowed, at once; Alt+Enter too) */
    MENU_OPT_RACE_CHAT,         /* ONLINE: Chat in races (Off / Lobby / All: the race's feed, menu_social.h) */
    MENU_OPT_LOBBY_VOLUME,      /* SOUND: Lobby sounds volume (the lobby's tones: soundVolume, soundMuted; at once) */
    MENU_OPT_SERVER,            /* ONLINE: Server (Official / Custom / None: server, noServer; from the next start) */
    MENU_OPT_SERVER_ADDRESS,    /* ONLINE: Server address (a text row, shown with Custom; its whole address in look's path) */
    MENU_OPT_NOTICES_SILENT,    /* ONLINE: Silent notices (a server's notices neither flash the window nor sound; at once) */
    MENU_OPT_AVATAR,            /* ONLINE: Avatar (the emblem shown beside the name: "avatar"; menu_emblem_store.h emblem_avatar;
                                 * text: the value kept, "" Machine emblem, "none", or a picture's 64-hex name) */
    MENU_OPT_ST_LAYOUT,         /* STORAGE: Layout (Installed / Portable / Data folder: app_paths.h, shown only) */
    MENU_OPT_ST_FILE_TYPES,     /* STORAGE: File types (a portable copy's .fzrp and .fzmode: A makes them this copy's) */
    MENU_OPT_RENDER_SCALE,      /* GRAPHICS: Render scale (50-100%: the share of the resolution drawn, scaled up to it) */
    MENU_OPT_MUSIC,             /* SOUND: Music (On / Off: every music silent, Music volume kept; app/app_music.h app_music_set) */
    MENU_OPT_CONSOLE_SOUND,     /* SOUND: Console sound (On / Off: the voices' character; app/app_sound_render.h) */
    MENU_OPT_ACOUSTICS,         /* SOUND: Acoustics (On / Off: the course's baked acoustics; app/app_sound_acou.h) */
    MENU_OPT_SPATIAL_AUDIO,     /* SOUND: Spatial audio (Stereo / Headphones / 5.1 / 7.1: the sounds placed around;
                                 * app/app_sound.c) */
    MENU_OPT_MIRROR_MODE,       /* GAME: Mirror mode (every course left and right swapped, picture and steering: app/app_mirror.h;
                                 * no row with an Aurora without it) */
    MENU_OPT_TOUCH_PAD,         /* GAME: Touch pad (the on-screen pad: app/app_input_touch.h; no row without a touch screen) */
    MENU_OPT_TILT_STEERING,     /* GAME: Tilt steering (the device's tilt steers: app/app_input_touch.h; no row without an
                                 * accelerometer) */
    MENU_OPTS
};
#define MENU_OPT_CONTROLS 20
/* a row's kind: no row (the item does not apply here: a control of a GameCube adapter's port, a feature not there) */
enum { MENU_OPT_HIDE, MENU_OPT_CHOICE, MENU_OPT_TOGGLE, MENU_OPT_SLIDER, MENU_OPT_ACTION, MENU_OPT_TEXT,
       MENU_OPT_PATH /* a folder or file: A types it (path, below), X Browse..., Y the default (menu_storage.h) */ };
typedef struct menu_opt_look {
    int kind;               /* MENU_OPT_* kind */
    int on;                 /* a toggle's state */
    float amount;           /* a slider's place, 0..1 */
    int first, last;        /* a choice at its first, its last value (its arrow dimmed) */
    int busy;               /* an action under way (a control waiting for its input): the row's value pulses */
    int count, chosen;      /* a choice drawn as its segments, all in view (count 2..6; 0: one value between arrows) */
    const char *names[6];   /* ... their words */
    char value[64];         /* the value in words ("" none) */
    char line[256];         /* the plain line under the page while the row is chosen ("" the menu's own) */
    char path[520];         /* a PATH row's whole path in use (what typing starts from) */
    int fixed;              /* a PATH row the start names (no Type, Browse or Default) */
    int off;                /* the row cannot be changed now (HDR on a screen not in HDR mode): drawn greyed, its steps do
                             * nothing; `line` says why */
    unsigned shut;          /* a choice's values that cannot be chosen now (bit k: names[k]; Spatial audio's 5.1 on a stereo
                             * device): drawn greyed, a click on one does nothing, the program's steps pass over them and
                             * first/last count only the others; `line` says why */
} menu_opt_look;
/* The main page's Stats (owner 2026-11-17: the stat pack every offline race runs on, set on the main page itself; the
 * program's: app_menu.c): its value's words now (NULL hook, NULL or "": no control), and a step to the next (+1) or the
 * one before (-1). L and R step it on the main page, a click the next (the right button the one before). */
extern const char *(*menu_stats_value)(void);
extern void (*menu_stats_step)(int dir);
/* the list read again (the Balance folder on the program's worker: a file the player put there shows) as the main page
 * is entered; NULL none */
extern void (*menu_stats_scan)(void);
/* the row's look now (0: as `out` says; nonzero: no row). NULL (a tool without the program): no rows. */
extern int (*menu_option_look)(int item, int port, menu_opt_look *out);
/* a step: -1 or +1 a choice's or slider's step down or up (a toggle: off, on); 0 OK (a toggle flips, an action runs,
 * an action under way stops) */
extern void (*menu_option_step)(int item, int port, int step);
/* a slider dragged to `amount` (0..1) */
extern void (*menu_option_amount)(int item, int port, float amount);
/* a text row's new words (MENU_OPT_NAME, MENU_OPT_SERVER_ADDRESS), as typed; the program keeps them as it shows them
 * (look's value) */
extern void (*menu_option_text)(int item, const char *text);
/* 1 while an action of Options takes the controllers (a control being captured): the menu takes no buttons then */
extern int (*menu_option_capturing)(void);
/* A file of the player's disc whole (malloc'd; a ".lz" file LZ-decoded, as the game's loader reads it), or NULL when
 * the disc has none: the title view's art (menu_titleart.c, the game's logo and PRESS START). The program sets it
 * before menu_init; NULL (a tool without a disc): the title view shows no art. */
extern uint8_t *(*menu_game_file)(const char *path, uint32_t *size);
/* The SDK's OSLink for a module read into guest memory at `module`, its .bss at `bss` (presentation memory): 1 when
 * linked. The title module, for the logo's fire (menu_titleart.c). NULL: the logo is drawn without it. */
extern int (*menu_link_module)(uint32_t module, uint32_t bss);
/* back from the game's own controller options (app_gameopts.c): the menu on Options' CONTROLLER tab, on its Set up in
 * the game row */
void menu_show_controller(void);
/* back from a replay of the Replays page (app/app_replays.c): the menu on Replays, the replay's row chosen */
void menu_show_replays(void);
/* 1 while a page of Options is shown (the program may then read the pad for a capture) */
int menu_on_controller(void);
/* the CONTROLLER page's port shown (0..3) */
int menu_options_port(void);
/* A text row being typed in (the name): a field of menu_ui.h (menu_text_active, menu_text_input ...: the window's keys
 * give its characters and none of the menu's buttons; the pads type with the on-screen keyboard). */
/* Reduced motion (the launcher's: animations off): the pages change at once, the plates jump */
void menu_set_reduced_motion(int on);
/* Over the race (the menu off too): the frame rate counter (pictures a second; < 0 hidden) at the top right and the
 * input display of the player's pad (NULL hidden: Show inputs not "In the picture") at the bottom left, each frame from
 * the program */
struct menu_pad_view {
    uint16_t button;                 /* the GameCube's bits (PAD_BUTTON_*: app_input.h APP_PAD_*) */
    uint8_t stick_x, stick_y, substick_x, substick_y, trigger_l, trigger_r;   /* as the serial device has them (0x80 the
                                                                               * centre), before the SDK's PADClamp */
};
void menu_set_frame_rate(float pictures_a_second);
/* port 1's pad as it is now, every frame (NULL: none connected), for pages that read the sticks themselves (the
 * Garage's EMBLEM placing); menu_pad_raw: 1 and *out when there is one */
void menu_set_pad_raw(const struct menu_pad_view *pad);
int menu_pad_raw(struct menu_pad_view *out);
void menu_set_pad_view(const struct menu_pad_view *pad);
/* the touch pad over the race (app/app_input_touch.h): its controls as discs in window fractions (x of the width, y and
 * r of the height), each lit while held; the stick's ring and knob while a finger holds it. NULL: not shown. */
struct menu_touch_view {
    int n;
    float disc[8][3];
    int held[8];
    int stick;
    float stick_at[4];   /* where the finger went down, where it is */
    float stick_r;
};
void menu_set_touch_view(const struct menu_touch_view *t);
/* The input display (menu_inputs.c: m-overlay's default skin, 2 wide to 1 high). Into the picture, between
 * menu_gx_begin and menu_gx_end in 2D: the pad (NULL at rest), its top left and width in EFB pixels. Into a picture of
 * the program's own (the Inputs window, app_inputs_window.c): w x h pixels of B G R A, top row first, the skin fitted
 * inside `margin` pixels over the ground colour (0xRRGGBB). */
void menu_inputs_draw(const struct menu_pad_view *pad, float x0, float y0, float x1, float y1, float screen_width, float alpha);
void menu_inputs_raster(const struct menu_pad_view *pad, int w, int h, int margin, uint32_t ground, uint8_t *bgra);
/* Show inputs in the Options' words: the choice's names (0 Off, 1 In the picture, 2 Separate window) */
enum { MENU_INPUTS_OFF, MENU_INPUTS_PICTURE, MENU_INPUTS_WINDOW };

/* the RACE page's laps (1..99) and the CPUs' level (0 Novice .. 3 Master), for the race taken */
void menu_race_rules(uint32_t *laps, uint32_t *cpu_level);
void menu_hide(void);
/* Piconet TV (app/app_tv.h; set before menu_init): 1 for the stream's unattended watcher. Over a watched race the
 * observer's parts only: the lobby's column never (its Full view from the start), no control line, no pad's act */
extern int menu_tv;
/* The keyboard and the mouse on the pages the pointer covers (menu.c menu_keys_off: main, ONLINE, QUICK PLAY, the lobby
 * with its vote and machine choice, the chat, a question over them; every other page keeps its keys until its own audit):
 * the pointer's. No key moves or acts there but Esc (back), Enter (the chat's line) and Tab (the chat); the keyboard
 * port's keys are read by no menu there. The keyboard's Enter is the chat's wherever the box shows and never a menu's
 * confirm anywhere (Space is the keyboard's confirm on the pages the pointer does not cover); W A S D and Backspace (the
 * arrows' and Esc's twins) act nowhere. A pad is unchanged. README.md "The chat box", "Keys".
 * menu_keys_off: 1 on a covered page now, 0 elsewhere; menu_keys_mask: the window's menu keys it lets through */
int menu_keys_off(void);
uint32_t menu_keys_mask(void);
/* a hint's glyph: on keyboard and mouse where menu_keys_off, a key that no longer acts shows the mouse's click instead
 * (MENU_GLYPH_CLICK); every other action its own */
#define MENU_GLYPH_CLICK 0x2000000u
unsigned menu_hint_glyph(unsigned action);
/* The demo's race sounds: 1 while the player drives the menu's demo race (they fade in), 0 when the drive ends (they
 * fade out). Under the menu the demo race plays its music alone; a race the menu hides for has all its sounds. */
void menu_race_sounds(int on);
void menu_show(void);
const char *menu_course_name(uint32_t course, char *out, size_t n);

/* the picture's width on the screen changed (menu_config's picture_width: Options' Aspect ratio while running) */
void menu_set_picture_width(uint32_t picture_width);

/* For tests and reports: the page shown (0 main, 1 Solo, 2 a placeholder page), the hovered row, 1 while moving */
typedef struct menu_state {
    int page, hover, moving;
} menu_state;
void menu_get_state(menu_state *out);
/* 1 while Solo or one of its pages shows (Solo, RACE, the page after a race, PRACTICE, TIME ATTACK): app_input.h
 * app_input_take_port1's place */
int menu_on_solo(void);
/* 1 while an Online page shows (Online, Quick Play, the lobby, the custom lobbies): app_input.h
 * app_input_menu_ports_only's place, with a race of the lobby (app_core_online_shown) */
int menu_on_online(void);

/* The row under the pointer (x, y in EFB pixels, app_input_pointer's; valid 0: not on the picture) on the page shown,
 * from the last frame's drawing (each row's word and description a hit region, menu_gx_hit): its index, -1 over none,
 * while a page change is under way, or with the menu off. *keep (may be NULL): 1 on a page that keeps the pointer
 * shown at rest (the Garage's), 0 over the menus above the demo race (the pointer hides at rest there). */
int menu_pointer_at(float x, float y, int valid, int *keep);
/* a pointer's click on a row of the page shown (menu_pointer_at's row): the next update hovers it and takes `button`
 * on it (MENU_BTN_OK for a click; MENU_BTN_LEFT/RIGHT for the wheel over a row with a value). app_menu.c clicks at
 * the left button's release over the item it was pressed on (the usual rule: a press carried off does nothing), and at
 * the press on an item that takes the press (menu_look_takes_press: a slider's rail, the colour ring, a timeline, ...) */
void menu_click(int row, uint32_t button);
/* the page after a race with its RETRY taken at once (app_menu.c: RETRY on the pause menu past the rewind's reach) */
void menu_after_retry(void);
/* The pointer's hover (README.md "The pointer's hover"), each frame after menu_pointer_at with its item: hover is the
 * pad's own focus, as in games played with a pad and a mouse alike. `moved` 1 when the pointer moved since the last
 * frame: the next update gives the item under it the page's focus (the green plate goes to the row, the card's ring to
 * the card), so a pointer at rest never takes the focus back from the pad. An item with no focus of its own (a control
 * line's hint, a tab, a station's name, L and R) is toned instead: its box one tone up (white over it), eased in 120 ms,
 * while `shown` (the pointer not hidden at rest). */
void menu_hover(int item, int moved, int shown);
/* the pointer each frame (EFB pixels, valid as menu_pointer_at's; held: bit 0 the left button): the Garage drags with it
 * (the colour ring, the bars, the setting's rail) */
void menu_pointer(float x, float y, int valid, int held);
/* The pointer's look the menu asks for under it now (enum menu_look). A look says WHAT the item under the pointer is,
 * and app_menu.c's one table (menu_pointer_look's looks[]) says which cursor shows for it; a screen never names a
 * cursor. Every look from MENU_LOOK_SLIDE on also MEANS "this item takes the press" (menu_look_takes_press: a drag
 * or a click at the press, not at the release). A drag says its KIND, over it and while held (menu_look_drag):
 * - SLIDE: a control that moves along its own line or ring (every slider's rail and knob and its end arrows, the
 *   Garage's colour ring and bars, the setting's rail, a picker's wheel): pointer_active, over it and held;
 * - SCRUB: a timeline (the replay's bar, the pause menu's timeline, the rewind's): scrub, over it and held;
 * - GRAB: a thing picked up and moved freely (the emblem's square in PLACE, the machine turned on its stand, the
 *   imported picture's square, the canvas under the move tool; later the editors' objects): pointer_active for now,
 *   over it and held (owner 11-28: the claw dropped; its own drawing swaps in at the table's two lines later).
 * Then the editors' own looks (each shown as app_input.h's cursor of that name; each takes the press too). */
enum menu_look {
    MENU_LOOK_PLAIN = 0, MENU_LOOK_ACTIVE,            /* the plain pointer; pointer_active over a row, an item */
    MENU_LOOK_SLIDE, MENU_LOOK_SLIDING,               /* (from here on: the item takes the press) */
    MENU_LOOK_SCRUB, MENU_LOOK_SCRUBBING,
    MENU_LOOK_GRAB, MENU_LOOK_GRABBING,
    MENU_LOOK_CROSS, MENU_LOOK_EYEDROPPER, MENU_LOOK_ROTATE, MENU_LOOK_SCALE_EW, MENU_LOOK_SCALE_NWSE,
    MENU_LOOK_SCALE_NESW, MENU_LOOK_ORBIT, MENU_LOOKS
};
static inline int menu_look_takes_press(int look) { return look >= MENU_LOOK_SLIDE && look < MENU_LOOKS; }
/* a drag's look: its kind (MENU_LOOK_SLIDE, _SCRUB, _GRAB), the held form while `held` */
static inline int menu_look_drag(int kind, int held) { return held ? kind + 1 : kind; }
int menu_pointer_kind(void);
/* the wheel over no item: 1 when a list's scroll bar under the pointer took it (menu_ui.h mui_bar; EFB pixels) */
int menu_pointer_wheel(float x, float y, float turns);
/* the wheel first to the chat box (menu_social.h ms_wheel): 1 when the pointer is over it and it took the turns (the
 * page, its rows, its lists and bars then have none of them) */
int menu_chat_wheel(float x, float y, float turns);
/* 1 when the item under the pointer (EFB pixels) takes the right button itself (the EMBLEM station's 3D view: a right
 * drag orbits it, a right click there is still Back, at its release); else app_menu.c's rule: a right press is Back */
int menu_pointer_owns_right(float x, float y);

/* The keyboard's own keys past the menu's buttons (MENU_KEY_*, held now), for the editors' shortcuts (the EMBLEM
 * station: Shift snaps, Ctrl+Z / Ctrl+Y, Delete, F, the views' digits). From the program each frame (app_menu.c: the
 * window's keys by their codes, none while a field is typed in; a script's `keys` lines). The letters a shortcut
 * pairs with Ctrl come as the menu's own buttons (Z MENU_BTN_Z, Y MENU_BTN_Y, D MENU_BTN_RIGHT: the layout's keys) */
enum {
    MENU_KEY_SHIFT = 1u << 0, MENU_KEY_CTRL = 1u << 1, MENU_KEY_ALT = 1u << 2, MENU_KEY_DELETE = 1u << 3,
    MENU_KEY_F = 1u << 4, MENU_KEY_LEFT = 1u << 5, MENU_KEY_RIGHT = 1u << 6, MENU_KEY_UP = 1u << 7,
    MENU_KEY_DOWN = 1u << 8,                  /* the arrow keys themselves (not WASD, not a pad) */
    MENU_KEY_1 = 1u << 9, MENU_KEY_2 = 1u << 10, MENU_KEY_3 = 1u << 11, MENU_KEY_4 = 1u << 12, MENU_KEY_6 = 1u << 13,
    MENU_KEY_7 = 1u << 14, MENU_KEY_8 = 1u << 15,   /* the top row's or the number pad's */
    MENU_KEY_PLUS = 1u << 16, MENU_KEY_MINUS = 1u << 17, MENU_KEY_HOME = 1u << 18,
    MENU_KEY_HELP = 1u << 19                  /* ? (the / key, either): the shortcuts' card (F1 is the tune panel) */
};
void menu_set_keys(uint32_t held);
uint32_t menu_keys(void);

/* Driving the demo (README.md "Driving the demo"): X on the main page hands the followed seat to the player, the menu
 * folds away and the game's race camera and HUD show; START hands it back and the main page returns. menu_drive_ok,
 * set by the program: 1 when the seat can be driven now (NULL: never; no hint drawn). menu_driving: 1 from X to START. */
extern int (*menu_drive_ok)(void);
/* menu_drive_later, set by the program: 1 while a course switch the player asked for (the picker's, the lobby's) is not
 * made yet (NULL: none). X then waits for its cut and the switch's blend to end, and drives the race that stays */
extern int (*menu_drive_later)(void);
int menu_driving(void);
/* ONE OWNER OF THE PAD (app/app_padowner.c, render1-vk139; fzgx-docs agent_docs/render1/pad-owner.md): the owners, the
 * drive's facts it reads (their one source: menu.c), and what the menu asks of it (weak: a menu without the program has
 * no owner; every owner then takes what it is given) */
enum {
    PO_NOBODY, PO_GAME, PO_SPECTATOR, PO_REWIND, PO_MENU, PO_DRIVE, PO_SHEET, PO_WATCH, PO_REPLAY, PO_PAUSE, PO_TEXT,
    PO_CHAT, PO_CAPTURE, PO_PREPARING, PO_SETUP, PO_OWNERS
};
typedef struct {
    int driving;     /* the drive (X .. START, its flights): menu_driving */
    int lobby;       /* ... taken from the lobby's column */
    int sheet;       /* the lobby's sheet over it: the course vote (its draw too) or the machine choice's picker */
    int sheet_seen;  /* ... drawn (not held out by the drawn course's load) */
    int race_asked;  /* the lobby's race asked (its match start): the AI drives, START refused */
    int load;        /* driving through a load (a course switch's scene load under the drive): the AI drives */
    int course;      /* the D-pad's course is the drive's now (menu.c "The D-pad's course": dc_drive_ok) */
} menu_drive_fact;
void menu_drive_facts(menu_drive_fact *f);
#ifndef APP_PADOWNER_UNIT   /* (the unit itself defines them: not weak there) */
__attribute__((weak)) uint32_t app_pad_owner_takes(int owner);            /* the MENU_BTN_* the owner takes this frame */
__attribute__((weak)) uint32_t app_pad_owner_hint(int owner, uint32_t bits);   /* a hint drawn: the bits its owner takes */
__attribute__((weak)) uint32_t app_pad_owner_keys_of(int owner);         /* the window's keys among them */
static inline uint32_t menu_pad_takes(int owner) { return app_pad_owner_takes ? app_pad_owner_takes(owner) : ~0u; }
static inline uint32_t menu_pad_hint(int owner, uint32_t bits) { return app_pad_owner_hint ? app_pad_owner_hint(owner, bits) : bits; }
#else
uint32_t app_pad_owner_takes(int owner);
uint32_t app_pad_owner_hint(int owner, uint32_t bits);
uint32_t app_pad_owner_keys_of(int owner);
#endif
int menu_hud_over(void);   /* the menu's pages or title view over the race: no race HUD (app/app_hud.h) */
int menu_hud_column(void); /* the lobby's column over a watched race: the game's HUD off, our map kept (app/app_hud.h) */
/* the picture in picture (app_views.c; README-views.md): 1 while the menu would show view 0's tile now (the main page at
 * rest), and the picture divisor its view is drawn at (`scale`); menu_pip_racing: the program has its view racing */
int menu_pip_wanted(int *scale);
void menu_pip_racing(int on);

/* The demo picker (README.md "The demo picker"): Y on the main page opens it over the race (the course and the track
 * the demo plays). The program sets menu_demo_chosen before menu_init: the player chose `course` (the game's number,
 * 0 Shuffle) and the track `music` (its file's name, "" the course's own); `switch_now` 1 when the course changed (the
 * demo moves there now, by the seamless switch; Shuffle: to the next of the draw). The program keeps the choice
 * (settings.json). NULL: no picker. The track is the menu's to play (sim_demo_music_pick). */
extern void (*menu_demo_chosen)(uint32_t course, const char *music, int switch_now);
/* The screenshot key's notice (the program's app_window.c, F12): the seconds since the newest screenshot was written (-1:
 * none yet), and *on_way 1 while one is asked and not yet written. The menu says "Screenshot saved" for a moment at
 * the bottom's middle, over menus and races alike; never while one is on its way, so no screenshot holds the notice of
 * the one before. NULL: never. */
extern double (*menu_screenshot_age)(int *on_way);
/* Music On / Off told (app_menu.c app_music_set, the M key and the replay viewer's Music): the seconds since it was told
 * (-1: never) and *on its word. The menu says "Music off" or "Music on" for a moment in the screenshot notice's plate and
 * place, over menus and races alike (the newer of the two when both would show). NULL: never. */
extern double (*menu_music_told)(int *on);
/* The race's own overlay the program draws over a race (app_menu.c: our course map, app/app_minimap.inc): `draw` 0
 * asks whether it draws this frame, 1 draws it, inside the race overlay's menu_gx_begin .. _end with the 2D space loaded
 * (it may load another); 1 when it draws. Drawn under the pause menu and the frame rate, in the view mark 0 (fixed to
 * the view: every picture between at high refresh shows it as the true one). NULL: none. */
extern int (*menu_race_overlay)(int draw);
/* Mirror mode (app/app_mirror.h app_mirror_on): 1 while courses are raced mirrored; the course cards' tracks are drawn mirrored
 * too (menu_trackmap.c). Null: never */
extern int (*menu_mirrored)(void);
/* The chat's key (menu_social.h): the keyboard's Enter taken for the chat's line. `ready` 1 while the race's typing line
 * may open (the window then gives the Enter key to the chat, never to the keyboard's pad; Esc does Enter's job on the
 * pad: Start, the race's menu); 2 while the box's line may open (Enter alone, never a menu's; Esc stays the menu's Back).
 * Returns 1 when the key was pressed for it since the last call (app_menu.c, app_window.c). NULL: never. */
extern int (*menu_chat_key)(int ready);
/* the race shown: 0 none or before the go (the intro, the countdown), 1 the race clock runs (after GO) (app_menu.c:
 * the game's phase, read only). NULL: always 1. */
extern int (*menu_race_go)(void);
/* Where a plate of ours over a race sits clear of the game's race HUD (app_menu.c; the core's HudClearTop): the top, in
 * 1080ths of the picture's height, of a band centred across the picture, `half_across` of the picture's width each side
 * of the middle and `height` 1080ths high, at `from` or below, under the HUD's parts that stand on the screen where the
 * widescreen HUD, the race's mode and the HUD layout put them; no clear place: `from`. NULL: `from` (menu_told.c). */
extern float (*menu_hud_clear)(float half_across, float height, float from);
/* A game mode's message (`say "TEXT";`): copies the line the shown race's mode says now into buf, 1; 0 when it says
 * none (app_menu.c: mode_say over app_core_mode_say). Shown as a plate at the bottom's middle of the race's picture
 * (menu.c draw_mode_say), until the mode's next `say` or `say off`. NULL: never shown. */
extern int (*menu_mode_say)(char *buf, int cap);
/* A game mode's cue: a short tone as the mode's `say` line changes (menu.c mode_say_frame; app_sound.c app_sound_cue).
 * The line's own words pick it, a convention of this program's (the fork's party.fzmode writes it): a line that begins
 * "(+)" is good news (2) and one that begins "(-)" bad (3), the mark itself not shown on the plate; any other line 1.
 * While menu_mode_next says the line names what is still to come (app_mirror.h app_mirror_mode_next), the plate reads
 * NEXT: before the words and the cue is the heads-up (0); when that ends with the line unchanged, the line's own cue
 * sounds: the thing named has begun. NULL: no tone; never to come. */
extern void (*menu_mode_cue)(int cue);
extern int (*menu_mode_next)(void);
/* The line may carry one or two short lines more after a `|` each ("ICE RINK|Hardly any grip"): what the thing named
 * does, drawn small under the name once it has begun (not while it is still to come).
 * A timed mode's seconds left (app_mirror.h app_mirror_mode_left; -1 none, NULL never): at 30 a short notice
 * ("30 SECONDS LEFT") with the heads-up cue; through the last 10 the seconds large at the picture's upper middle, a
 * red rim round the picture beating each second, and at 10 the alarm (cue 4). */
extern int (*menu_mode_left)(void);
/* A distance mode's board (the owner, 2026-12-13: "a scoreboard at the left with the players and their distance, the
 * farthest first, the top 3 larger"): the racers whose metres the mode gives (`show_distance`), most first; the rows
 * written, at most `cap`. The race overlay lists the first BOARD_ROWS at the picture's left, the first three larger,
 * the followed racer's row marked and, when it is further down, shown in the last row with its own place. NULL or 0
 * rows: no board (a mode without `show_distance`, or one that hid its HUD: app_core.h app_core_mode_board). */
/* A game mode's speed bomb for the racer the picture follows (app_mirror.h app_mirror_mode_bomb): its fuse's seconds
 * left (1 to 9: a large red digit at the picture's middle, a tick as each comes), 0 its blast (a flash over the
 * picture and a low thud), -1 none. And a mode's raw flight (app_mirror_mode_raw): 1 while the program's own course
 * map, frame rate and inputs, and Now playing are not drawn over the race; back the frame it reads 0 again.
 * A `say` line that begins "(=N)" is a mode's wait before the start (party.fzmode: the race stands paused for N
 * seconds): the overlay draws the line's name and words large over a dimmed picture with the seconds counting down
 * from N on its own clock, a tick each second (higher through the last five) and a chord at the end; such a line is
 * never the plate's. */
/* The seconds until a mode gives the boost (app_mirror.h app_mirror_mode_boost), -1 none: through the last five the
 * overlay says BOOST IN n at the top's middle, and BOOST READY with the good cue as it ends. */
extern int (*menu_mode_boost)(void);
/* 1 while the followed racer is a wreck in a mode that says so (app_mirror.h app_mirror_mode_dead): the overlay cuts
 * to black at once, with the program's symbol, PICONET and the notice TECHNICAL DIFFICULTIES. REPLACING DRIVER...,
 * until the machine drives again
 * (the mode's `say` plate and a bomb's picture stay over it). */
extern int (*menu_mode_dead)(void);
/* The program's own symbol (its icon), size x size texels as straight R G B A rows in a block the caller frees; NULL
 * when the host has none to give. The wreck's screen shows it over the title PICONET. */
extern uint8_t *(*menu_app_icon)(int size);
extern int (*menu_mode_bomb)(void);
extern int (*menu_mode_raw)(void);
typedef struct menu_board_row {
    int seat, out, own;
    float metres;
    char name[24];
} menu_board_row;
extern int (*menu_mode_board)(menu_board_row *rows, int cap);
/* A game mode's look over the race's picture and its HUD, by a word of the mode's (app_mirror.h app_mirror_mode_look:
 * the fork's party.fzmode): 1 the viewed racer's eyes shut (two eyelids shut while it holds and open after), 2 a
 * tunnel (only the picture's middle seen, the rest black, opening again after); 0 none. NULL: never. And its speed
 * lines (app_mirror_mode_rush): 0 to 99, how fast the viewed racer is by the mode's own word (20 km/h a point); -1 none.
 * Bright streaks run from the picture's middle to its edges, more, longer and faster with the number (menu.c
 * mode_look_frame, draw_mode_look). */
extern int (*menu_mode_look)(void);
extern int (*menu_mode_rush)(void);
/* 1 once the flight from X has landed on the game's race camera, until START (the owner, 2026-11-15: the CPU drives on
 * until the camera is in place; the seat is the pad's only from then) */
int menu_drive_seated(void);
/* driving through a load (menu.c "Driving through a load"): the demo seat is the AI's while a course switch's scene load runs
 * under the drive, until the moment after its hand-back's "1" (app_step.c); app_sceneload.c's: a switch's sequence begins
 * (1: under the drive at rest, a drive's load), the HUD kept out past the build's whole */
int menu_drive_ai(void);
int menu_drive_load_begin(void);
int menu_drive_load_hold(void);

/* The course switch behind the menu (app_races.h; menu.c): start: the next race is loaded, the menu plays the switch
 * (1: the camera circles the followed machine, the old picture is kept at the blend; 0: the menu cannot, a plain cut).
 * kept: 1 once the old race's picture is kept (the cut comes at that frame's end). cut: the new race is shown (its
 * pictures come up from under the kept one). cancel: no cut after all (the player took the machine). */
int menu_course_switch_start(void);
int menu_course_switch_kept(void);
void menu_course_switch_cut(void);
void menu_course_switch_cancel(void);

/* 1 while the race is shown through the game's own camera (the title view): the pictures between are the core's own
 * (app_menu_view_between answers -1), not the menu's */
int menu_game_camera(void);

#ifdef __cplusplus
}
#endif
#endif
