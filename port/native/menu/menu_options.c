/* menu_options.c: Options, the launcher's Settings on flat pages over the demo race (app/OPTIONS.md has the
 * inventory: every setting, its key, how it applies). menu.c's PAGE_OPTIONS is this module's, as PAGE_GARAGE is the
 * stations' (menu_garage_ui.c): menu.c opens and leaves it, this draws it in the picture's 1080ths (menu_2d.h) and
 * takes its buttons, its pointer and its typing; the values are the program's (menu.h menu_option_*).
 *
 * Direction D (Theme.axaml): tabs along the top, the active one on the green leaning plate with black words; under
 * them one panel of the Well tone (corners 14) with the rows, 64 px each (the 8 px grid), the chosen row a Raised slab
 * with a green tick; the rows' switches, choices and sliders are the setting rows every page uses (menu_setrow.h: their
 * look and what the buttons and the pointer do); the chosen row's plain line at the panel's foot; the control line (A,
 * B, L R) under it, as the Garage's.
 * Nothing smaller than 28 px at 1080 lines. Motion: 120 ms for the slab and the scroll, 200 ms for a tab, the EaseOut
 * curve; none with reduced motion.
 *
 * Over the race (menu on or off): the frame rate counter at the top right and the input display at the bottom left
 * (Show frame rate; Show inputs "In the picture": m-overlay's skin, menu_inputs.c), drawn by opt_hud_draw.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_ui.h"
#include "menu_glyph.h"
#include "menu_setrow.h"
#include "menu_storage.h"
#include "menu_confirm.h"
#include "menu_ctl.h"
#include "menu_about.h"
#include "menu_emblem.h"
#include "menu_emblem_shelf.h"
#include "menu_emblem_store.h"
#include "gfx.h"
#include "menu_tree.h"

int (*menu_option_look)(int item, int port, menu_opt_look *out);
void (*menu_option_step)(int item, int port, int step);
void (*menu_option_amount)(int item, int port, float amount);
void (*menu_option_text)(int item, const char *text);
int (*menu_option_capturing)(void);

/* ---- the pages: the launcher's headings (SettingsView.axaml), its labels; a plain line where one helps ---- */
#define ROW_PORT (-2)      /* the CONTROLLER page's port (the menu's own choice: which port the rows below set) */
#define ROW_HEAD (-3)      /* a heading in the list (not chosen) */
typedef struct {
    int item;
    const char *label, *line;
} opt_row;
static const opt_row s_display[] = {
    {MENU_OPT_MONITOR, "Monitor", "The screen the game opens on. From the next start."},
    {MENU_OPT_DISPLAY_MODE, "Display mode",
     "Borderless: the game fills the screen. Windowed: a window you can move and resize. Alt+Enter switches between them."},
    {MENU_OPT_RESOLUTION, "Resolution", "The window's size, one of the screen's own resolutions."},
    {MENU_OPT_WIDESCREEN, "Aspect ratio",
     "16:9: the game's own widescreen, a little cut from the top and bottom. 16:9 (whole picture): all of the 4:3 picture, wider at the sides. 4:3: the original shape."},
    {MENU_OPT_VERTICAL_SYNC, "Vertical sync", "Pictures wait for the screen: no tearing, a little more delay."},
    {MENU_OPT_HIGH_REFRESH, "High refresh",
     "Pictures between the game's own steps, for a screen above 60 Hz. No added input delay."},
    {MENU_OPT_VRR, "VRR (G-Sync / FreeSync)",
     "Below the screen's full rate, it refreshes when a picture is ready: even motion, no tearing. At the full rate (240 on 240 Hz) nothing changes."},
    /* (MENU_OPT_CRT "CRT simulation (motion clarity)" is on no page for now: owner 2026-11-29, "just remove it from options for
     * now instead of greying it out". Its setting never acts meanwhile: app_core.cpp SettingsOf) */
    {MENU_OPT_SHOW_FRAME_RATE, "Show frame rate", "Pictures a second, at the top right."},
    {-1, 0, 0}};
static const opt_row s_graphics[] = {
    {MENU_OPT_RENDER_SCALE, "Render scale",
     "The share of the resolution the game draws, then scales up to it. Lower: faster, a softer picture."},
    {MENU_OPT_ANTI_ALIASING, "Anti-aliasing", "Smooth edges."},
    {MENU_OPT_ANISOTROPIC, "Anisotropic filtering", "Sharper textures on the road ahead."},
    {MENU_OPT_PER_PIXEL_LIGHTING, "Per-pixel lighting",
     "Light and shine worked out at every pixel, not only at the corners of each shape: smoother highlights on the machines and the track."},
    {MENU_OPT_CUSTOM_TEXTURES, "Load custom textures", 0},
    {MENU_OPT_MOTION_BLUR, "Motion blur", "Fast moves blur, as on a camera. Off: every picture stays sharp."},
    {MENU_OPT_MOTION_BLUR_SHUTTER, "Motion blur shutter", "How long each picture takes in motion. Longer: more blur."},
    {MENU_OPT_RAY_TRACING, "Ray tracing", "Experimental."},
    {MENU_OPT_HDR, "HDR", "For an HDR screen: brighter boosts, engines, sparks and sky. The HUD and the menus stay as they are."},
    {MENU_OPT_COLOURBLIND, "Colourblind filter", 0},
    {-1, 0, 0}};
static const opt_row s_sound[] = {
    {MENU_OPT_VOLUME, "Master volume", "Everything the game plays."},
    {MENU_OPT_MUSIC, "Music", "Off: no music anywhere; the sound effects stay. The M key turns it on or off anywhere."},
    {MENU_OPT_MUSIC_VOLUME, "Music volume", "The music of the menus and the races."},
    {MENU_OPT_EFFECTS_VOLUME, "Sound effects volume", "Engines, hits, the announcer and the menus' sounds."},
    {MENU_OPT_LOBBY_VOLUME, "Lobby sounds volume", 0},
    {MENU_OPT_OTHER_SOUNDS, "Other racers' sounds", "The other machines' engines and hits in online races."},
    {MENU_OPT_CONSOLE_SOUND, "Console sound",
     "On: the sounds as the console played them, softer at the top. Off: clean, every sound at its full clarity."},
    /* the group the owner named (12-08): Spatial audio first, the rows of the placed sound under it (Acoustics, Doppler
     * later); a heading as STORAGE's */
    {ROW_HEAD, "SPATIAL AUDIO", 0},
    {MENU_OPT_SPATIAL_AUDIO, "Spatial audio", "Hear where each sound comes from, behind you too."},
    {MENU_OPT_ACOUSTICS, "Acoustics", "Echoes and reverb from the place around you in a race."},
    {-1, 0, 0}};
static const char *const s_control_names[MENU_OPT_CONTROLS] = {
    "A", "B", "X", "Y", "Z", "Start", "L", "R", "Stick up", "Stick down", "Stick left", "Stick right", "C-Stick up",
    "C-Stick down", "C-Stick left", "C-Stick right", "D-Pad up", "D-Pad down", "D-Pad left", "D-Pad right"};
static opt_row s_controller[8 + MENU_OPT_CONTROLS + 4] = {
    {MENU_OPT_SHOW_INPUTS, "Show inputs",
     "Your controller as the game reads it: at the race's bottom left, or in a window of its own beside the game."},
    {ROW_PORT, "Port", "The controller port the rows below set."},
    {MENU_OPT_PORT_INPUT, "Input", 0},
    {MENU_OPT_PORT_DEVICE, "Device", 0},
    {MENU_OPT_GAME_CONTROLLER, "Set up in the game", "The game's own controller settings."},
    {MENU_OPT_RUMBLE_TEST, "Test rumble", 0},
    {MENU_OPT_STICK_DEAD_ZONE, "Stick dead zone", 0},
    {MENU_OPT_CSTICK_DEAD_ZONE, "C-Stick dead zone", 0},
    /* (the controls and Reset follow: opt_tables) */
};
static const opt_row s_online[] = {
    {MENU_OPT_NAME, "Racer name", "Shown to the other racers. Letters, numbers, space, . - and &."},
    {MENU_OPT_AVATAR, "Avatar", 0},   /* (its picture and name as the value; A: the emblem shelf under it, avatar_*) */
    {MENU_OPT_SHOW_EMBLEMS, "Show other players' emblems", "Off: only your own emblem shows on the machines."},
    {MENU_OPT_HIDE_SWEAR_WORDS, "Hide swear words", "Swear words in the chat show as ****."},
    {MENU_OPT_RACE_CHAT, "Chat in races", "The chat's newest lines over a race, above the course map. Lobby: your lobby's only."},
    {MENU_OPT_DISCORD, "Discord status", "What you are doing in the game, shown on your Discord profile."},
    {MENU_OPT_NOTICES_SILENT, "Silent notices", 0},
    {MENU_OPT_SERVER, "Server", 0},
    {MENU_OPT_SERVER_ADDRESS, "Server address", 0},
    {-1, 0, 0}};
static const opt_row s_replays[] = {
    {MENU_OPT_RECORD_RACES, "Record races", "Each online race is kept as a replay."},
    {MENU_OPT_RECORD_PRACTICE, "Record practice", "Races of your own are kept as replays too."},
    {MENU_OPT_REPLAY_FOLDER, "Folder", "Where replays are kept. A opens it."},
    {-1, 0, 0}};
static const opt_row s_game[] = {
    {MENU_OPT_FOLLOW_PROGRESSION, "Follow the game's progression",
     "On: the Garage has what your save has unlocked, and the Shop. Off: everything is unlocked."},
    {MENU_OPT_IMPORT_SAVE, "Import save", "Your F-Zero GX save from a GameCube memory card or Dolphin (.gci)."},
    {MENU_OPT_REDUCED_MOTION, "Reduced motion", "The menu's animations off."},
    {MENU_OPT_SKIP_TITLE, "Skip title screen",
     "On: the game opens on the main menu. Off: the title screen and PRESS START first. From the next start."},
    {MENU_OPT_SKIP_COURSE_INTRO, "Skip course intro",
     "On: races start at the countdown. Off: the view of the course first, as in the original game. Online races always skip it."},
    {MENU_OPT_MIRROR_MODE, "Mirror mode",
     "Every course left and right swapped, as in a mirror: you see it and steer it mirrored. Online you race anyone, mirrored or not."},
    {MENU_OPT_TOUCH_PAD, "Touch pad",
     "Buttons and a stick on the screen. The stick is where your left thumb goes down; L and R along the top."},
    {MENU_OPT_TILT_STEERING, "Tilt steering",
     "Tilt the device to steer. Straight is how you hold it when you turn this on."},
    {MENU_OPT_AUTO_UPDATE, "Update automatically",
     "New versions download while you play and install when you close the game."},
    {MENU_OPT_UPDATE_CHECK, "Check for updates", 0},
    {MENU_OPT_UPDATE_RESTART, "Restart to update", "Closes the game, installs the new version and opens it again."},
    {-1, 0, 0}};
/* STORAGE (menu_storage.h): the game disc, your files' folder and the replays'; Advanced shows every other folder (each
 * kind's own, the graphics cache, the program's folder: menu_storage.c hides them while it is off) */
/* (no rows yet for the kinds nothing reads or writes: Ghosts +1, Courses +6. Each gets its row back with its feature; a
 * folder already chosen for one still applies: app_paths.h. Screenshots +7 came back with the F12 key) */
static const opt_row s_storage[] = {
    {MENU_OPT_ST_DISC, "Game disc", 0},
    {MENU_OPT_ST_LAYOUT, "Layout", 0},
    {MENU_OPT_ST_USER, "Your files", 0},
    {MENU_OPT_ST_KIND0 + 0, "Replays", 0},
    {MENU_OPT_ST_FILE_TYPES, "File types", 0},
    {MENU_OPT_ST_ADVANCED, "Advanced", "On: each kind of file's own folder, the graphics cache, settings and logs."},
    {ROW_HEAD, "EACH KIND'S OWN FOLDER", 0},
    {MENU_OPT_ST_KIND0 + 2, "Emblems", 0},
    {MENU_OPT_ST_KIND0 + 3, "Machines", 0},
    {MENU_OPT_ST_KIND0 + 4, "Modes", 0},
    {MENU_OPT_ST_KIND0 + 12, "Presets", 0},
    {MENU_OPT_ST_KIND0 + 5, "Mods", 0},
    {MENU_OPT_ST_KIND0 + 7, "Screenshots", 0},
    {MENU_OPT_ST_KIND0 + 10, "Balance", 0},
    {MENU_OPT_ST_KIND0 + 11, "Textures", 0},
    {MENU_OPT_ST_KIND0 + 8, "Import", 0},
    {MENU_OPT_ST_KIND0 + 9, "Saves", 0},
    {ROW_HEAD, "THE PROGRAM", 0},
    {MENU_OPT_ST_CACHE, "Graphics cache", 0},
    {MENU_OPT_ST_PROGRAM, "Settings and logs", 0},
    {-1, 0, 0}};
/* ABOUT (menu_about.h): the version, the credits, the libraries' notices; filled once by opt_tables */
static opt_row s_about[MENU_ABOUT_ITEMS + 1];
#define TABS 9
static const char *const s_tab_word[TABS] = {"DISPLAY", "GRAPHICS", "SOUND", "CONTROLLERS", "ONLINE", "REPLAYS", "GAME", "STORAGE", "ABOUT"};
#define TAB_CTL 3   /* CONTROLLERS: menu_ctl.c's pages, not rows */
/* the driver's tree (menu_tree.h): a tab's key and a row's (the item's enum name, never its words): options/display/vrr */
static const char *const s_tab_key[TABS] = {"display", "graphics", "sound", "controllers", "online", "replays", "game",
                                            "storage", "about"};
const char *opt_item_key(int item)
{
    static const char *const keys[MENU_OPTS] = {
        [MENU_OPT_WIDESCREEN] = "widescreen",
        [MENU_OPT_VERTICAL_SYNC] = "vertical_sync",
        [MENU_OPT_HIGH_REFRESH] = "high_refresh",
        [MENU_OPT_SHOW_FRAME_RATE] = "show_frame_rate",
        [MENU_OPT_RESOLUTION] = "resolution",
        [MENU_OPT_ANTI_ALIASING] = "anti_aliasing",
        [MENU_OPT_ANISOTROPIC] = "anisotropic",
        [MENU_OPT_RAY_TRACING] = "ray_tracing",
        [MENU_OPT_COLOURBLIND] = "colourblind",
        [MENU_OPT_VOLUME] = "volume",
        [MENU_OPT_OTHER_SOUNDS] = "other_sounds",
        [MENU_OPT_SHOW_INPUTS] = "show_inputs",
        [MENU_OPT_PORT_INPUT] = "port_input",
        [MENU_OPT_PORT_DEVICE] = "port_device",
        [MENU_OPT_GAME_CONTROLLER] = "game_controller",
        [MENU_OPT_RUMBLE_TEST] = "rumble_test",
        [MENU_OPT_STICK_DEAD_ZONE] = "stick_dead_zone",
        [MENU_OPT_CSTICK_DEAD_ZONE] = "cstick_dead_zone",
        [MENU_OPT_STICK_OUTER] = "stick_outer",
        [MENU_OPT_STICK_CURVE] = "stick_curve",
        [MENU_OPT_SLIDE_AT] = "slide_at",
        [MENU_OPT_ACCEL_CURVE] = "accel_curve",
        [MENU_OPT_PORT_RUMBLE] = "port_rumble",
        [MENU_OPT_RUMBLE_STRENGTH] = "rumble_strength",
        [MENU_OPT_TUNE_RESET] = "tune_reset",
        [MENU_OPT_PORT_RESET] = "port_reset",
        [MENU_OPT_NAME] = "name",
        [MENU_OPT_RECORD_RACES] = "record_races",
        [MENU_OPT_RECORD_PRACTICE] = "record_practice",
        [MENU_OPT_REPLAY_FOLDER] = "replay_folder",
        [MENU_OPT_FOLLOW_PROGRESSION] = "follow_progression",
        [MENU_OPT_REDUCED_MOTION] = "reduced_motion",
        [MENU_OPT_SHOW_EMBLEMS] = "show_emblems",
        [MENU_OPT_HIDE_SWEAR_WORDS] = "hide_swear_words",
        [MENU_OPT_MOTION_BLUR] = "motion_blur",
        [MENU_OPT_MOTION_BLUR_SHUTTER] = "motion_blur_shutter",
        [MENU_OPT_MUSIC] = "music",
        [MENU_OPT_MUSIC_VOLUME] = "music_volume",
        [MENU_OPT_EFFECTS_VOLUME] = "effects_volume",
        [MENU_OPT_SKIP_TITLE] = "skip_title",
        [MENU_OPT_SKIP_COURSE_INTRO] = "skip_course_intro",
        [MENU_OPT_ST_ADVANCED] = "st_advanced",
        [MENU_OPT_ST_USER] = "st_user",
        [MENU_OPT_ST_DISC] = "st_disc",
        [MENU_OPT_ST_CACHE] = "st_cache",
        [MENU_OPT_ST_PROGRAM] = "st_program",
        [MENU_OPT_HDR] = "hdr",
        [MENU_OPT_VRR] = "vrr",
        [MENU_OPT_CRT] = "crt",
        [MENU_OPT_IMPORT_SAVE] = "import_save",
        [MENU_OPT_DISCORD] = "discord",
        [MENU_OPT_AUTO_UPDATE] = "auto_update",
        [MENU_OPT_UPDATE_CHECK] = "update_check",
        [MENU_OPT_UPDATE_RESTART] = "update_restart",
        [MENU_OPT_CUSTOM_TEXTURES] = "custom_textures",
        [MENU_OPT_PER_PIXEL_LIGHTING] = "per_pixel_lighting",
        [MENU_OPT_MONITOR] = "monitor",
        [MENU_OPT_DISPLAY_MODE] = "display_mode",
        [MENU_OPT_RACE_CHAT] = "race_chat",
        [MENU_OPT_LOBBY_VOLUME] = "lobby_volume",
        [MENU_OPT_SERVER] = "server",
        [MENU_OPT_SERVER_ADDRESS] = "server_address",
        [MENU_OPT_NOTICES_SILENT] = "notices_silent",
        [MENU_OPT_AVATAR] = "avatar",
        [MENU_OPT_ST_LAYOUT] = "st_layout",
        [MENU_OPT_ST_FILE_TYPES] = "st_file_types",
        [MENU_OPT_RENDER_SCALE] = "render_scale",
        [MENU_OPT_CONSOLE_SOUND] = "console_sound",
        [MENU_OPT_SPATIAL_AUDIO] = "spatial_audio",
        [MENU_OPT_ACOUSTICS] = "acoustics",
        [MENU_OPT_MIRROR_MODE] = "mirror_mode",
        [MENU_OPT_TOUCH_PAD] = "touch_pad",
        [MENU_OPT_TILT_STEERING] = "tilt_steering",
    };
    static char k[MENU_OPTS][24];
    if (item >= MENU_OPT_CONTROL0 && item < MENU_OPT_CONTROL0 + MENU_OPT_CONTROLS)
        return snprintf(k[item], sizeof k[item], "control%d", item - MENU_OPT_CONTROL0), k[item];
    if (item >= MENU_OPT_ST_KIND0 && item < MENU_OPT_ST_DISC)
        return snprintf(k[item], sizeof k[item], "st_kind%d", item - MENU_OPT_ST_KIND0), k[item];
    if (mab_is_item(item))
        return mab_key(item);
    return item >= 0 && item < MENU_OPTS && keys[item] ? keys[item] : "unknown";
}
static const opt_row *s_tab_rows[TABS] = {s_display, s_graphics, s_sound, s_controller, s_online, s_replays, s_game, s_storage, s_about};
/* a row's look: the STORAGE page's from menu_storage.c, ABOUT's from menu_about.c, the others' from the program */
static int item_look(int item, int port, menu_opt_look *lk)
{
    if (mst_is_item(item))
        return mst_look(item, lk);
    if (mab_is_item(item))
        return mab_look(item, lk);
    return menu_option_look ? menu_option_look(item, port, lk) : 1;
}
static void opt_tables(void)
{
    if (!s_about[0].label) {
        mab_row r[MENU_ABOUT_ITEMS];
        const int k = mab_rows(r, MENU_ABOUT_ITEMS);
        for (int i = 0; i < k; i++)
            s_about[i] = (opt_row){r[i].item, r[i].label, r[i].line};
        s_about[k] = (opt_row){-1, 0, 0};
    }
    int n = 9;
    if (s_controller[n].label)
        return;
    for (int i = 0; i < MENU_OPT_CONTROLS; i++)
        s_controller[n++] = (opt_row){MENU_OPT_CONTROL0 + i, s_control_names[i], 0};
    s_controller[n++] = (opt_row){MENU_OPT_PORT_RESET, "Reset", "This port back to the standard layout."};
    s_controller[n] = (opt_row){-1, 0, 0};
}
const char *menu_options_control_name(int i) { return i >= 0 && i < MENU_OPT_CONTROLS ? s_control_names[i] : ""; }

/* ---- the layout, 1080ths ---- */
#define PX0 64.0f             /* the panel */
#define PX1 s_px1
/* tuned (menu-tune.txt options.panel, the F1 panel): the panel's width at most, the share of the picture's width it
 * ends before at most (the menu camera's machine starts at about 0.63 of it at any shape), the labels' column */
static float s_panel[3] = {940.0f, 0.55f, 360.0f};
static float s_px1 = PX0 + 940.0f, s_val0 = PX0 + 360.0f;
#define PY0 214.0f
#define ROW_H 64.0f
#define ROWS_SHOWN 10
#define LIST_Y0 (PY0 + 16.0f)
#define PY1 (LIST_Y0 + ROW_H * ROWS_SHOWN + 124.0f)  /* the line's place (two lines at most) under the rows */
#define LABEL_X (PX0 + 40.0f)
#define VAL_X0 s_val0
#define VAL_X1 (PX1 - 48.0f)
#define TAB_Y 160.0f
#define T_QUICK 0.12f
#define T_STANDARD 0.20f
#define WELL 0x171917FFu
#define RAISED 0x232623FFu

/* hit regions: menu.c's rows are 0x100.., the Garage's 0x2000..0x2500 */
enum {
    HT_TAB = 0x3000,      /* + tab */
    HT_LR = 0x3010,       /* + 0 L, 1 R */
    HT_HINT = 0x3020,     /* + slot */
    HT_ROW = 0x3100,      /* + list index * MSR_HITS + the row's part (menu_setrow.h MSR_HIT_*: the row, an arrow, a
                             segment, a slider's bar) */
    HT_PANEL = 0x3900,    /* the panel itself (the wheel scrolls it) */
    HT_PICK = 0x3940,     /* + the Avatar picker's shelf (menu_emblem_shelf.h ESHELF_HITS of them) */
    HT_PICK_SHEET = HT_PICK + ESHELF_HITS,   /* the picker's sheet itself (a click there keeps it open) */
    HT_CTL = 0x3A00,      /* + menu_ctl.c's own (its cards, rows) */
    HT_END = 0x3C00
};

#define LIST_MAX 64
#define HINTS 6                     /* the control line's parts the pointer takes */
static struct {
    int tab, focus, port;
    double now, t_tab, t_focus, t_scroll;
    int tab_from;
    float focus_from, focus_to;     /* the slab's list place, gliding */
    float top_from, top_to;         /* the list's first row shown, gliding */
    int n;                          /* the rows of this tab shown */
    int item[LIST_MAX];             /* their items (ROW_PORT, ROW_HEAD) */
    const opt_row *row[LIST_MAX];
    menu_opt_look look[LIST_MAX];
    /* typing the name: a field of menu_ui.h, the keyboard's, and the pads' on-screen keyboard */
    int editing, edit_item;         /* the row typed in (MENU_OPT_NAME, a STORAGE path) */
    char text_was[MUI_FIELD_BYTES];
    mui_field name;
    mui_osk osk;
    int pwas;
    /* the pointer */
    int click, drag;                /* the item clicked (HT_*), the slider dragged (its list index + 1; 0 none) */
    uint32_t click_btn;
    float px, py;
    int pvalid, pheld;
    msr_drawn drawn[LIST_MAX];      /* each row's bar, EFB pixels (drawn) */
    int end;                        /* a range's end being set (menu_setrow.h; Options has none yet) */
    uint32_t hint_btn[HINTS];
    int reduced;
    float appear;
    mui_bar bar;                    /* the list's scroll bar (menu_ui.h) */
    /* ONLINE's Avatar: the emblem shelf (menu_emblem_shelf.h, the EMBLEM station's) open under its row; its two lead
     * cells Machine emblem and None */
    int picking;
    eshelf_view sv;
} O = {.focus_to = 0};

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)   /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d) */
{
    x = clamp01(x);
    const float *p = MT.ease_d;
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = 0.5f * (lo + hi);
        const float u = 1 - t, bx = 3 * u * u * t * p[0] + 3 * u * t * t * p[2] + t * t * t;
        if (bx < x)
            lo = t;
        else
            hi = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * p[1] + 3 * u * t * t * p[3] + t * t * t;
}
static float glide(float from, float to, double t0, float len)
{
    if (O.reduced)
        return to;
    return from + (to - from) * ease((float)((O.now - t0) / len));
}
static uint32_t with_a(uint32_t c, float a)
{
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f);
}

/* ---- the rows shown: the tab's, without those the program hides ---- */
static void port_look(menu_opt_look *lk);
static void rows_build(void)
{
    opt_tables();
    const opt_row *r = s_tab_rows[O.tab];
    O.n = 0;
    for (; r->label && O.n < LIST_MAX; r++) {
        menu_opt_look lk;
        memset(&lk, 0, sizeof lk);
        if (r->item == ROW_PORT)
            port_look(&lk);
        else if (r->item >= 0) {
            if (item_look(r->item, O.port, &lk) != 0 || lk.kind == MENU_OPT_HIDE)
                continue;
        } else
            lk.kind = MENU_OPT_HIDE;
        O.item[O.n] = r->item, O.row[O.n] = r, O.look[O.n] = lk;
        O.n++;
    }
    {   /* a heading with no row shown under it (STORAGE's while Advanced is off) is not shown either */
        int k = 0;
        for (int i = 0; i < O.n; i++) {
            if (O.item[i] == ROW_HEAD && (i + 1 == O.n || O.item[i + 1] == ROW_HEAD))
                continue;
            O.item[k] = O.item[i], O.row[k] = O.row[i], O.look[k] = O.look[i];
            k++;
        }
        O.n = k;
    }
    if (O.focus >= O.n)
        O.focus = O.n ? O.n - 1 : 0;
}
static int find_row(int item)
{
    for (int i = 0; i < O.n; i++)
        if (O.item[i] == item)
            return i;
    return -1;
}
static float top_now(void) { return glide(O.top_from, O.top_to, O.t_scroll, T_QUICK); }
static void scroll_to(float top)
{
    const float most = O.n > ROWS_SHOWN ? (float)(O.n - ROWS_SHOWN) : 0;
    top = top < 0 ? 0 : top > most ? most : top;
    if (top == O.top_to)
        return;
    O.top_from = top_now(), O.top_to = top, O.t_scroll = O.now;
}
/* the scroll bar's asks (menu_ui.h mui_bar, in rows): a drag there at once, a page as the list's glide, the wheel's
 * turns a row a notch (as click's) */
static void bar_take(void)
{
    float at, turns;
    const int a = mui_bar_take(&O.bar, &at, &turns);
    const float most = O.n > ROWS_SHOWN ? (float)(O.n - ROWS_SHOWN) : 0;
    if (a & MUI_BAR_DRAG)
        O.top_from = O.top_to = at < 0 ? 0 : at > most ? most : at, O.t_scroll = O.now;
    else if (a & MUI_BAR_PAGE)
        scroll_to(at);
    if (a & MUI_BAR_WHEEL)
        scroll_to(O.top_to - turns);
}
static void focus_set(int i)
{
    if (O.n == 0)
        return;
    i = i < 0 ? 0 : i >= O.n ? O.n - 1 : i;
    {   /* a heading is never chosen: the next row in the way it went (or back, at the list's end) */
        const int dir = i < O.focus ? -1 : 1;
        int j = i;
        while (j >= 0 && j < O.n && O.item[j] == ROW_HEAD)
            j += dir;
        if (j < 0 || j >= O.n)
            for (j = i; j >= 0 && j < O.n && O.item[j] == ROW_HEAD; j -= dir)
                ;
        if (j < 0 || j >= O.n)
            return;
        i = j;
    }
    if (i != O.focus || O.focus_to != (float)i) {
        O.focus_from = glide(O.focus_from, O.focus_to, O.t_focus, T_QUICK);
        O.focus = i, O.focus_to = (float)i, O.t_focus = O.now;
    }
    if ((float)i < O.top_to)
        scroll_to((float)i);
    else if ((float)i > O.top_to + ROWS_SHOWN - 1)
        scroll_to((float)i - (ROWS_SHOWN - 1));
}
static void tab_set(int t)
{
    t = (t + TABS) % TABS;
    if (t == O.tab)
        return;
    O.tab_from = O.tab, O.tab = t, O.t_tab = O.now;
    O.focus = 0, O.focus_from = O.focus_to = 0, O.t_focus = O.now;
    O.top_from = O.top_to = 0, O.t_scroll = O.now;
    O.drag = 0, O.picking = 0;
    mab_close();
    if (t == TAB_CTL)
        mctl_enter();
    rows_build();
    if (O.n && O.item[0] == ROW_HEAD)
        O.focus = -1, focus_set(1), O.focus_from = O.focus_to, O.t_focus = O.now - 1, O.top_from = O.top_to = 0;
}

/* ---- typing the name (menu_ui.h): the keyboard types into the field at once (the IME, paste, the editing keys);
 * a pad's A opens the on-screen keyboard (START or SEND done). Enter done, Esc as it was; a click off the field done.
 * The name is the field's MUI_FIELD_NAME: PlayerNames' characters in capitals, 16 at most, no double spaces. ---- */
/* a row typed in whole text, wider than its value shows: a STORAGE path, the server's address (its field is shown over
 * the pads' keyboard, which may cover the row) */
static int edit_long(int item) { return mst_is_item(item) || item == MENU_OPT_SERVER_ADDRESS; }
static void edit_begin(int i, int pad)
{
    const int path = O.look[i].kind == MENU_OPT_PATH;
    if (path && O.look[i].fixed)
        return;
    O.editing = 1, O.edit_item = O.item[i];
    if (path) {   /* a folder or the disc: any text, the whole path (the default's shown as the start) */
        mui_field_init(&O.name, MUI_FIELD_PLAIN, 500, NULL);
        mui_field_set(&O.name, O.look[i].path);   /* (the folder in use, whole) */
    } else if (O.item[i] == MENU_OPT_SERVER_ADDRESS) {   /* any text, 512 at most (SettingsCheck.MostServer) */
        mui_field_init(&O.name, MUI_FIELD_PLAIN, 512, NULL);
        mui_field_set(&O.name, O.look[i].path);   /* (the address whole) */
    } else {
        mui_field_init(&O.name, MUI_FIELD_NAME, MUI_NAME_MAX, NULL);
        mui_field_set(&O.name, O.look[i].value);
    }
    snprintf(O.text_was, sizeof O.text_was, "%s", mui_field_text(&O.name));
    mui_focus(&O.name);
    if (pad)
        mui_osk_open(&O.osk, O.now);
}
static void edit_end(int keep)
{
    O.editing = 0;
    mui_osk_close(&O.osk);
    if (mui_focused() == &O.name)
        mui_focus(NULL);
    char t[MUI_FIELD_BYTES];
    mui_field_trimmed(&O.name, t);             /* (the end's spaces left out: the launcher trims) */
    if (keep && strcmp(t, O.text_was)) {
        if (mst_is_item(O.edit_item))
            mst_text(O.edit_item, t);
        else if (menu_option_text)
            menu_option_text(O.edit_item, t);   /* (the name, the server's address) */
    }
}

/* ---- the program's side of a row: the setting rows' source (menu_setrow.h) ---- */
static int is_setting(int kind) { return kind == MENU_OPT_CHOICE || kind == MENU_OPT_TOGGLE || kind == MENU_OPT_SLIDER; }
static void as_row(const menu_opt_look *o, msr_look *r)
{
    memset(r, 0, sizeof *r);
    r->kind = o->kind == MENU_OPT_CHOICE ? MSR_CHOICE : o->kind == MENU_OPT_TOGGLE ? MSR_SWITCH
            : o->kind == MENU_OPT_SLIDER ? MSR_SLIDER : MSR_NONE;
    snprintf(r->value, sizeof r->value, "%s", o->value);
    r->on = o->on, r->amount = o->amount, r->first = o->first, r->last = o->last;
    r->count = o->count, r->chosen = o->chosen, r->shut = o->shut;
    for (int k = 0; k < 6; k++)
        r->names[k] = o->names[k];
}
static void port_look(menu_opt_look *lk)
{
    static const char *const ports[4] = {"1", "2", "3", "4"};
    lk->kind = MENU_OPT_CHOICE, lk->count = 4, lk->chosen = O.port;
    for (int i = 0; i < 4; i++)
        lk->names[i] = ports[i];
    snprintf(lk->value, sizeof lk->value, "%s", ports[O.port]);
    lk->first = O.port == 0, lk->last = O.port == 3;
}
static int src_look(void *u, int i, msr_look *out)
{
    (void)u;
    if (i < 0 || i >= O.n)
        return 0;
    const int item = O.item[i];
    if (item == ROW_PORT)
        port_look(&O.look[i]);
    else if (item >= 0)
        item_look(item, O.port, &O.look[i]);
    as_row(&O.look[i], out);
    return 1;
}
static void src_step(void *u, int i, int end, int step)
{
    (void)u, (void)end;
    const int item = O.item[i];
    if (item == ROW_PORT) {
        const int p = O.port + (step ? step : 1);
        O.port = step ? (p < 0 ? 0 : p > 3 ? 3 : p) : (O.port + 1) % 4;
        O.drag = 0;
        port_look(&O.look[i]);
        return;
    }
    if (item >= 0 && menu_option_step)
        menu_option_step(item, O.port, step);
}
static void src_amount(void *u, int i, int end, float amount)
{
    (void)u, (void)end;
    if (O.item[i] >= 0 && menu_option_amount)
        menu_option_amount(O.item[i], O.port, amount);
}
static const msr_source s_src = {NULL, src_look, src_step, src_amount};
static void row_do(int i, const msr_act *a)
{
    msr_do(&s_src, i, a);
    if (O.item[i] == ROW_PORT)
        rows_build();   /* (the port's rows read again) */
}
/* ---- ONLINE's Avatar (menu_emblem_store.h emblem_avatar): the value is its picture and its name; A opens the EMBLEM
 * station's shelf (menu_emblem_shelf.h, the one widget) under the row, Machine emblem and None its first two cells, the
 * value kept ringed green; A on a cell keeps it and closes, B closes as it was. L and R step the shelves meanwhile. ---- */
enum { AV_MACHINE, AV_NONE, AV_LEAD };
static const char *const s_av_word[AV_LEAD] = {"Machine emblem", "None"};
/* the raced build's first emblem (Machine emblem's picture), NULL none */
static const uint8_t *machine_pic(void)
{
    static emblem_set set;
    if (!emblem_racer_set(&set))
        return NULL;
    for (int k = 0; k < EMBLEM_SLOTS; k++)
        if (set.slot[k].used)
            return set.slot[k].pic;
    return NULL;
}
/* the cell of the value kept on the shelf shown; -1 not on it */
static int avatar_chosen_cell(void)
{
    const char *v = emblem_avatar_setting();
    int sh, i;
    if (!strcmp(v, "none"))
        return O.sv.shelf == ESHELF_MINE ? AV_NONE : -1;
    if (v[0] && eshelf_find_name(v, &sh, &i) == 0)
        return sh == O.sv.shelf ? eshelf_view_cell(&O.sv, sh, i) : -1;
    return O.sv.shelf == ESHELF_MINE ? AV_MACHINE : -1;
}
static void avatar_open(void)
{
    eshelf_refresh();                    /* (MY EMBLEMS read again: made or brought since) */
    O.sv.lead = AV_LEAD, O.sv.hit_base = HT_PICK;
    const char *v = emblem_avatar_setting();
    int sh, i;
    if (v[0] && strcmp(v, "none") && eshelf_find_name(v, &sh, &i) == 0)
        eshelf_view_to(&O.sv, sh), O.sv.pick = eshelf_view_cell(&O.sv, sh, i);
    else
        eshelf_view_to(&O.sv, ESHELF_MINE), O.sv.pick = !strcmp(v, "none") ? AV_NONE : AV_MACHINE;
    eshelf_view_follow(&O.sv);
    O.picking = 1;
}
static void avatar_take(void)
{
    const int at = eshelf_view_index(&O.sv, O.sv.pick);
    if (at < 0)
        emblem_avatar_choose(O.sv.pick == AV_NONE ? "none" : "");
    else {
        char hex[65];
        const uint8_t *p = eshelf_pic(O.sv.shelf, at);
        if (!p || eshelf_locked(O.sv.shelf, at) || eshelf_pic_name(p, hex) != 0)
            return;                      /* (a pilot's not unlocked yet: nothing) */
        emblem_avatar_choose(hex);
    }
    O.picking = 0;
}
static void avatar_input(uint32_t pr, uint32_t repeat)
{
    if (pr & MENU_BTN_BACK)
        O.picking = 0;
    else if (pr & (MENU_BTN_L | MENU_BTN_R))
        eshelf_view_step(&O.sv, (pr & MENU_BTN_R) ? 1 : -1);
    else if (pr & MENU_BTN_OK)
        avatar_take();
    else
        eshelf_view_move(&O.sv, pr | repeat);   /* (an Up on the first row stays: the sheet is the page while open) */
}
/* a click while the picker is open: a shelf's word shows it, a cell takes the focus (the focused one: kept), the wheel
 * scrolls; the sheet itself nothing; anywhere else closes it */
static void avatar_click(int it, uint32_t btn)
{
    const int k = it - HT_PICK, wheel = (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) != 0;
    if (it == HT_PICK_SHEET)
        return;
    if (k < 0 || k >= ESHELF_HITS) {
        if (!wheel)
            O.picking = 0;
        return;
    }
    const int sh = eshelf_view_shelf_at(&O.sv, k), c = eshelf_view_cell_at(&O.sv, k);
    if (wheel) {
        if (eshelf_view_is_cell(k))
            eshelf_view_wheel(&O.sv, (btn & MENU_BTN_RIGHT) != 0);
        else if (sh >= 0)
            eshelf_view_step(&O.sv, (btn & MENU_BTN_RIGHT) ? -1 : 1);
    } else if (sh >= 0 && sh != O.sv.shelf)
        eshelf_view_to(&O.sv, sh);
    else if (c >= 0 && c == O.sv.pick)
        avatar_take();
    else if (c >= 0)
        O.sv.pick = c;
}
static void avatar_lead(int i, float x0, float y0, float x1, float y1, float a)
{
    if (i == AV_NONE) {
        m2_tx((x0 + x1) / 2, (y0 + y1) / 2, MENU_DISPLAY, "NONE", 30, 2, TC(MENU_WHITE));
        return;
    }
    m2_tx((x0 + x1) / 2, y0 + 24, MENU_DISPLAY, "MACHINE", 28, 2, TC(MENU_WHITE));
    const uint8_t *p = machine_pic();
    if (p)
        eshelf_picture(eshelf_image_of(p), x0 + 22, y0 + 42, x1 - 22, y1 - 8, a, 0);
}

/* an action row's A, click: it runs (or stops) */
static void action_run(int i)
{
    if (O.item[i] == MENU_OPT_AVATAR) {
        avatar_open();
        return;
    }
    if (mst_is_item(O.item[i])) {
        mst_open(O.item[i]);
        return;
    }
    if (mab_is_item(O.item[i])) {
        mab_open(O.item[i]);   /* (its text over the panel) */
        return;
    }
    if (O.item[i] >= 0 && menu_option_step)
        menu_option_step(O.item[i], O.port, 0);
}

void opt_enter(double now)
{
    O.now = now;
    if (O.editing)
        edit_end(0);
    O.drag = 0, O.click = 0, O.picking = 0;
    mab_close();
    O.focus = 0, O.focus_from = O.focus_to = 0, O.t_focus = now;
    O.top_from = O.top_to = 0, O.t_scroll = now;
    O.t_tab = now - 1, O.tab_from = O.tab;
    mctl_enter();
    mctl_set_hit_base(HT_CTL);
    rows_build();
}
void opt_focus_item(int item)
{
    if (item == MENU_OPT_GAME_CONTROLLER) {   /* back from the game's own controller options: the port's page again */
        O.tab = O.tab_from = TAB_CTL;
        mctl_return();
        return;
    }
    const int i = find_row(item);
    if (i >= 0)
        focus_set(i);
}
int menu_options_port(void) { return O.port; }
void menu_set_reduced_motion(int on) { O.reduced = on; }
int opt_reduced(void) { return O.reduced; }
void opt_tune(void)
{
    menu_tune_float("options.panel", s_panel, 3, 0, 0,
                    "Options' panel: width at most (1080ths), the share of the picture's width it ends before, the labels' column");
}

static void click(int it, uint32_t btn);
int opt_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    (void)held;
    O.now = now;
    mst_update(now);   /* (STORAGE: the dialog's answer, the move's question and progress) */
    rows_build();
    if (mcf_asking() >= 0)
        return GUI_STAY;              /* a question over the page (menu_confirm.h: menu.c gives it the buttons) */
    if (menu_option_capturing && menu_option_capturing()) {
        O.click = 0;
        return GUI_STAY;              /* a control waits for its input: the buttons are the control's */
    }
    if (mab_viewing()) {   /* ABOUT's text open: it takes the buttons; the wheel scrolls it, a hint is its button */
        if (O.click) {
            const int it = O.click;
            const uint32_t b = O.click_btn;
            O.click = 0;
            if (b & (MENU_BTN_LEFT | MENU_BTN_RIGHT))
                mab_wheel((b & MENU_BTN_RIGHT) ? 1.0f : -1.0f);
            else if (it >= HT_HINT && it < HT_HINT + HINTS)
                pr |= O.hint_btn[it - HT_HINT];
        }
        mab_update(now, pr, held);
        return GUI_STAY;
    }
    if (O.tab == TAB_CTL && !O.click) {   /* CONTROLLERS: its pages take the buttons (L and R on the ports: the tabs) */
        const int r = mctl_update(now, pr, held, repeat);
        if (r == 2)
            return GUI_LEAVE;
        if (r == 1 || mctl_deep())
            return GUI_STAY;
        if (pr & MENU_BTN_L)
            tab_set(O.tab - 1);
        else if (pr & MENU_BTN_R)
            tab_set(O.tab + 1);
        return GUI_STAY;
    }
    if (O.picking) {   /* the Avatar's shelf open: it takes the buttons and the pointer */
        if (O.click) {
            const int it = O.click;
            const uint32_t b = O.click_btn;
            O.click = 0;
            if (it >= HT_HINT && it < HT_HINT + HINTS)
                pr |= O.hint_btn[it - HT_HINT];
            else
                avatar_click(it, b);
        }
        if (O.picking)
            avatar_input(pr, repeat);
        return GUI_STAY;
    }
    if (O.editing) {
        /* the pointer: the keyboard's keys, the caret in the field */
        const float px = mui_from_efb_x(O.px), py = mui_from_efb_y(O.py);
        const int pressed = O.pvalid && O.pheld && !O.pwas;
        int over = 0;
        if (O.pvalid) {
            over = mui_osk_pointer(&O.osk, &O.name, px, py, pressed, now);
            over |= mui_field_pointer(&O.name, px, py, pressed, O.pheld, now);
        }
        O.pwas = O.pheld;
        if (O.osk.open)
            mui_osk_input(&O.osk, &O.name, held, pr, now);
        else if (pr & MENU_BTN_OK)
            mui_osk_open(&O.osk, now);
        else if (pr & MENU_BTN_BACK)
            O.name.event = MUI_CANCEL;
        const int e = mui_field_take(&O.name);
        if (e == MUI_SENT)
            edit_end(1);
        else if (e == MUI_CANCEL)
            edit_end(0);
        else if (O.click && !over) {   /* a click off the field and the keyboard: done */
            const int i = find_row(O.edit_item);
            if (O.click != HT_ROW + i)
                edit_end(1);
        }
        O.click = 0;
        return GUI_STAY;
    }
    O.pwas = O.pheld;
    if (O.click) {
        const int it = O.click;
        const uint32_t b = O.click_btn;
        O.click = 0;
        click(it, b);
        return GUI_STAY;
    }
    if (pr & MENU_BTN_BACK)
        return GUI_LEAVE;
    if (pr & MENU_BTN_L)
        tab_set(O.tab - 1);
    else if (pr & MENU_BTN_R)
        tab_set(O.tab + 1);
    else if (pr & MENU_BTN_UP)
        focus_set(O.focus - 1);
    else if (pr & MENU_BTN_DOWN)
        focus_set(O.focus + 1);
    else if (O.n && is_setting(O.look[O.focus].kind)) {   /* a setting row's buttons (menu_setrow.h) */
        msr_look r;
        msr_act act;
        as_row(&O.look[O.focus], &r);
        if (msr_keys(&r, &O.end, pr, repeat, &act))
            row_do(O.focus, &act);
    } else if (O.n && O.look[O.focus].kind == MENU_OPT_PATH && !O.look[O.focus].fixed && (pr & (MENU_BTN_X | MENU_BTN_Y))) {
        if (pr & MENU_BTN_X)
            mst_browse(O.item[O.focus]);   /* Browse... (the system's dialog) */
        else
            mst_default(O.item[O.focus]);  /* the default folder */
    } else if (O.n && (pr & MENU_BTN_OK)) {
        if (O.look[O.focus].kind == MENU_OPT_TEXT || O.look[O.focus].kind == MENU_OPT_PATH)
            edit_begin(O.focus, 1);
        else if (O.look[O.focus].kind == MENU_OPT_ACTION)
            action_run(O.focus);
    }
    return GUI_STAY;
}

/* ---- the pointer ---- */
static void click(int it, uint32_t btn)
{
    if (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {   /* the wheel: the list scrolls (up: RIGHT) */
        scroll_to(O.top_to + ((btn & MENU_BTN_RIGHT) ? -1.0f : 1.0f));
        return;
    }
    if (it >= HT_CTL && it < HT_END) {
        mctl_click(it - HT_CTL);
        return;
    }
    if (O.tab == TAB_CTL && it >= HT_HINT && it < HT_HINT + HINTS) {   /* a hint: as its button */
        const uint32_t b = O.hint_btn[it - HT_HINT];
        if (mctl_update(O.now, b, 0, 0) == 2)
            O.click = -1;
        return;
    }
    if (it >= HT_TAB && it < HT_TAB + TABS)
        tab_set(it - HT_TAB);
    else if (it == HT_LR || it == HT_LR + 1)
        tab_set(O.tab + (it == HT_LR ? -1 : 1));
    else if (it >= HT_HINT && it < HT_HINT + HINTS) {
        const uint32_t b = O.hint_btn[it - HT_HINT];
        if ((b & (MENU_BTN_X | MENU_BTN_Y)) && O.n && O.look[O.focus].kind == MENU_OPT_PATH) {
            if (b & MENU_BTN_X)
                mst_browse(O.item[O.focus]);
            else
                mst_default(O.item[O.focus]);
        } else if (b & MENU_BTN_BACK)
            O.click = -1;             /* (menu.c reads opt_leave_asked) */
        else if (b & MENU_BTN_R)
            tab_set(O.tab + 1);
        else if ((b & MENU_BTN_OK) && O.n) {
            const int k = O.look[O.focus].kind;
            if (k == MENU_OPT_TEXT || k == MENU_OPT_PATH)
                edit_begin(O.focus, 0);
            else if (k == MENU_OPT_ACTION)
                action_run(O.focus);
            else if (is_setting(k)) {   /* (A's word on the control line: as the button) */
                msr_look r;
                msr_act act;
                as_row(&O.look[O.focus], &r);
                if (msr_keys(&r, &O.end, MENU_BTN_OK, 0, &act))
                    row_do(O.focus, &act);
            }
        }
    } else if (it >= HT_ROW && it < HT_ROW + LIST_MAX * MSR_HITS) {
        const int i = (it - HT_ROW) / MSR_HITS, part = (it - HT_ROW) % MSR_HITS;
        if (i >= O.n)
            return;
        const int was = O.focus == i;
        focus_set(i);
        const menu_opt_look *lk = &O.look[i];
        if (lk->kind == MENU_OPT_TEXT || (lk->kind == MENU_OPT_PATH && was))
            edit_begin(i, 0);
        else if (lk->kind == MENU_OPT_ACTION)
            action_run(i);
        else if (is_setting(lk->kind)) {   /* a setting row's part (menu_setrow.h) */
            msr_look r;
            msr_act act;
            int drag = 0;
            as_row(lk, &r);
            if (msr_click(&r, part, was, &O.end, &drag, &act))
                row_do(i, &act);
            if (drag)
                O.drag = i + 1;       /* the bar follows the pointer while held (opt_pointer) */
        }
    }
}
int opt_leave_asked(void)
{
    if (O.click != -1)
        return 0;
    O.click = 0;
    return 1;
}
int opt_pointer_at(float x, float y, int *look)
{
    *look = 0;
    float u, v;
    const int id = menu_gx_hit(x, y, &u, &v);
    if (O.drag)
        return *look = MENU_LOOK_SLIDING, HT_ROW + (O.drag - 1) * MSR_HITS + MSR_HIT_RAIL;
    if (id < HT_TAB || id >= HT_END)
        return -1;
    if (id == HT_PANEL || id == HT_PICK_SHEET)
        return id;                    /* (the plain pointer: the wheel only) */
    if (id >= HT_PICK && id < HT_PICK_SHEET)
        return *look = eshelf_view_cell_at(&O.sv, id - HT_PICK) >= 0 || eshelf_view_shelf_at(&O.sv, id - HT_PICK) >= 0, id;
    if (id >= HT_CTL)
        return *look = 1, id;
    const int part = (id - HT_ROW) % MSR_HITS;
    *look = id >= HT_ROW && id < HT_PANEL && (part == MSR_HIT_RAIL || part == MSR_HIT_LO || part == MSR_HIT_HI) ? MENU_LOOK_SLIDE : 1;
    return id;
}
/* the pointer over an item (menu.h menu_hover): a row's own regions (its box, a segment, an arrow, a bar) give that row
 * the focus, as Up and Down would, and CONTROLLERS' cards and rows theirs (menu_ctl.c mctl_hover); the chosen tab
 * shows its plate (1: no tone); the other tabs, L R and the hints have none (menu.c tones them) */
int opt_hover(int it, int apply)
{
    if (O.picking) {   /* the Avatar's shelf: a cell takes the focus, as the arrows would; the rows under it none */
        const int c = it >= HT_PICK && it < HT_PICK_SHEET ? eshelf_view_cell_at(&O.sv, it - HT_PICK) : -1;
        if (c >= 0 && apply)
            O.sv.pick = c;
        return c >= 0 || (it >= HT_PICK && it < HT_PICK_SHEET && eshelf_view_shelf_at(&O.sv, it - HT_PICK) >= 0) ||
               (it >= HT_HINT && it < HT_HINT + HINTS);
    }
    if (it == HT_TAB + O.tab)
        return 1;
    if (it >= HT_CTL && it < HT_END)
        return O.tab == TAB_CTL && mctl_hover(it - HT_CTL, apply && !O.editing);
    const int i = it >= HT_ROW && it < HT_ROW + LIST_MAX * MSR_HITS ? (it - HT_ROW) / MSR_HITS : -1;
    if (i < 0 || i >= O.n)
        return 0;
    if (apply && i != O.focus && !O.drag && !O.editing)   /* (a field being typed in keeps the focus) */
        focus_set(i);
    return 1;
}
void opt_click(int item, uint32_t button)
{
    if (item >= HT_TAB && item < HT_END)
        O.click = item, O.click_btn = button;
}
void opt_pointer(float x, float y, int valid, int held)
{
    O.px = x, O.py = y, O.pvalid = valid;
    O.pheld = held & 1;
    if (mab_viewing()) {   /* ABOUT's text: a drag scrolls it */
        mab_pointer(mui_from_efb_y(y), valid, O.pheld, O.now);
        return;
    }
    if (!O.drag)
        return;
    if (!O.pheld) {
        O.drag = 0;
        return;
    }
    const int i = O.drag - 1;
    if (!valid || i >= O.n)
        return;
    msr_look r;
    msr_act act;
    as_row(&O.look[i], &r);
    if (msr_drag(&r, &O.drawn[i], &O.end, x, &act))
        row_do(i, &act);
}

/* ---- drawing ---- */
static float s_W;
/* L and R as their glyphs (menu_glyph.h), centred on x, at the tabs' alpha */
static void lr_disc(float x, float y, int r, int id, float a)
{
    const unsigned act = r ? MENU_BTN_R : MENU_BTN_L;
    const float cap = menu_label_cap(MENU_DISPLAY, 34);   /* (the tabs' words: menu_glyph.h's rule) */
    menu_button_glyph(act, x - menu_button_glyph_width(act, cap) / 2, y, cap, a);
    m2_hit(id, x - 30, y - 30, x + 30, y + 30);
    mt_node(r ? "next" : "prev", MT_BUTTON, r ? "R" : "L", id, 0, NULL);
    m2_tree_rect(x - 30, y - 30, x + 30, y + 30);
}
static void draw_tabs(float a)
{
    float size = 34, pad = 16, gap = 6;
    float w = 0;
    for (int t = 0; t < TABS; t++)
        w += m2_tw(MENU_DISPLAY, s_tab_word[t], size) + 2 * pad + (t ? gap : 0);
    {   /* the tabs and R within the picture (a narrow one, 4:3): the words smaller, 28 at the least */
        const float room = s_W - 40 - (PX0 + 56) - 60;
        if (w > room && w > 0) {
            const float k = room / w < 28.0f / 34.0f ? 28.0f / 34.0f : room / w;
            size *= k, pad *= k, gap *= k;
        }
    }
    float x = PX0 + 56;
    mt_push("tabs", MT_LIST, NULL, 0, 0);
    lr_disc(PX0 + 22, TAB_Y, 0, HT_LR, a);
    const float k = glide(0, 1, O.t_tab, T_STANDARD);
    /* the plate glides from the last tab to this one */
    float px[TABS], pw[TABS];
    for (int t = 0; t < TABS; t++) {
        pw[t] = m2_tw(MENU_DISPLAY, s_tab_word[t], size) + 2 * pad;
        px[t] = x, x += pw[t] + gap;
    }
    const float plx = px[O.tab_from] + (px[O.tab] - px[O.tab_from]) * k;
    const float plw = pw[O.tab_from] + (pw[O.tab] - pw[O.tab_from]) * k;
    m2_group(0, 1, a);
    m2_plate(plx, TAB_Y, plw, 54, TC(MENU_ACCENT));
    for (int t = 0; t < TABS; t++) {
        const int on = t == O.tab;
        m2_tx(px[t] + pw[t] / 2, TAB_Y, MENU_DISPLAY, s_tab_word[t], size, 2, on ? TC(MENU_BLACK) : TC(MENU_WHITE));
        m2_hit(HT_TAB + t, px[t] - gap / 2, TAB_Y - 30, px[t] + pw[t] + gap / 2, TAB_Y + 30);
        m2_hit_look_plate(HT_TAB + t, px[t], TAB_Y, pw[t], 54);   /* (the tone: the plate's shape where it would stand) */
        mt_node(s_tab_key[t], MT_TAB, s_tab_word[t], HT_TAB + t, MT_IF(on, MT_SELECTED), NULL);
        m2_tree_rect(px[t] - gap / 2, TAB_Y - 30, px[t] + pw[t] + gap / 2, TAB_Y + 30);
    }
    lr_disc(x + 22, TAB_Y, 1, HT_LR + 1, a);
    mt_pop();
    (void)w;
}
static void draw_text_row(int i, float y, const menu_opt_look *lk, int focused)
{
    const float x0 = VAL_X0, x1 = VAL_X1, h = 52;
    if (!O.editing || O.edit_item != O.item[i] || (O.osk.open && edit_long(O.edit_item))) {
        if (lk->kind == MENU_OPT_PATH) {   /* a path: its end kept when it is wider than the room (the start cut) */
            char v[96];
            snprintf(v, sizeof v, "%s", lk->value);
            const char *shown = v;
            char cut[100];
            while (strlen(shown) > 6 && m2_tw(MENU_UI, shown, 30) > x1 - x0) {
                shown += 4;
                snprintf(cut, sizeof cut, "...%s", shown);
                if (m2_tw(MENU_UI, cut, 30) <= x1 - x0) {
                    shown = cut;
                    break;
                }
            }
            uint32_t c = lk->busy ? TC(MENU_ACCENT) : focused ? TC(MENU_WHITE) : TC(MENU_DIM);
            if (lk->busy && !O.reduced)
                c = with_a(c, 0.55f + 0.45f * cosf((float)fmod(O.now * 5.0, 6.2831853)));
            m2_tx(x1, y, MENU_UI, shown, 30, 1, c);
            mt_value(shown);
            return;
        }
        char v[64];   /* (a value wider than the room: its end cut, "...") */
        snprintf(v, sizeof v, "%s", lk->value);
        while (strlen(v) > 4 && m2_tw(MENU_UI, v, 32) > x1 - x0)
            strcpy(v + strlen(v) - 4, "...");
        m2_tx(x1, y, MENU_UI, v, 32, 1, TC(MENU_WHITE));
        mt_value(v);
        return;
    }
    mt_value(mui_field_text(&O.name));
    mui_field_draw(&O.name, x0, y - h / 2, x1, y + h / 2, 32, 1, O.now);   /* (menu_ui.h: the caret, the selection, the IME) */
}
static void draw_row(int i, float y, float a)
{
    const menu_opt_look *lk = &O.look[i];
    const int focused = i == O.focus;
    m2_group(0, 1, a);
    if (O.item[i] == ROW_HEAD) {
        m2_tx(LABEL_X, y + 8, MENU_DISPLAY, O.row[i]->label, 30, 0, TC(MENU_DIM));
        mt_node(mt_k("head%d", (int)(O.row[i] - s_tab_rows[O.tab])), MT_TEXT, O.row[i]->label, 0, 0, NULL);
        m2_tree_rect(LABEL_X, y - 16, PX1 - 30, y + 24);
        return;
    }
    /* the label and a setting row's value (menu_setrow.h: the row's box for the pointer is the chosen row's slab whole,
     * label and value, its height the row's so the list has no gaps; the value's parts over it) */
    const float lab_end = LABEL_X + m2_tw(MENU_UI, O.row[i]->label, MSR_LABEL) + 28;
    s_val0 = PX0 + s_panel[2] > lab_end || lk->kind == MENU_OPT_TOGGLE ? PX0 + s_panel[2] : lab_end;
    const msr_place place = {PX0 + 16, PX1 - 30, y, LABEL_X, PX0 + s_panel[2], VAL_X1,
                             MT_ON ? (O.item[i] == ROW_PORT ? "port" : opt_item_key(O.item[i])) : NULL};
    msr_look r;
    as_row(lk, &r);
    /* (a row that cannot be changed now is greyed whole: menu.h menu_opt_look off) */
    msr_draw(&place, O.row[i]->label, &r, focused, O.end, HT_ROW + i * MSR_HITS, lk->off ? a * 0.4f : a, &O.drawn[i]);
    if (MT_ON) {   /* (the row's node, said by msr_draw: what this page adds to it) */
        mt_is(MT_IF(lk->off, MT_DISABLED) | MT_IF(lk->busy, MT_BUSY));
        if (lk->kind == MENU_OPT_TEXT || lk->kind == MENU_OPT_PATH)
            mt_is(MT_IF(O.editing && O.edit_item == O.item[i], MT_EDITING));
    }
    switch (lk->kind) {
    case MENU_OPT_TEXT: case MENU_OPT_PATH:
        draw_text_row(i, y, lk, focused);
        if (O.editing && O.edit_item == O.item[i])   /* (the row's value while typing: the field's, wherever it is drawn) */
            mt_value(mui_field_text(&O.name));
        break;
    case MENU_OPT_ACTION: {
        if (O.item[i] == MENU_OPT_AVATAR) {   /* its picture at the value's end (the station's look) and its name */
            char hex[65], name[64];
            static uint8_t pic[EMBLEM_BYTES];
            const int kind = emblem_avatar(hex, pic, name, sizeof name);
            const char *word = kind == EMBLEM_AVATAR_PICTURE && name[0] ? name : s_av_word[kind == EMBLEM_AVATAR_NONE];
            float x1 = VAL_X1;
            if (hex[0]) {
                const float s = 52;
                m2_rrect(x1 - s, y - s / 2, x1, y + s / 2, 6, 0x141614F0u);
                eshelf_picture(eshelf_image_of(pic), x1 - s + 4, y - s / 2 + 4, x1 - 4, y + s / 2 - 4, a, 0);
                x1 -= s + 16;
            }
            m2_tx(x1, y, MENU_UI, word, 32, 1, TC(MENU_WHITE));
            mt_value(word);
            break;
        }
        char v[64];
        snprintf(v, sizeof v, "%s", lk->value);
        const float room = VAL_X1 - VAL_X0;
        while (strlen(v) > 4 && m2_tw(MENU_UI, v, 30) > room)
            strcpy(v + strlen(v) - 4, "...");
        mt_value(v);
        uint32_t c = lk->busy ? TC(MENU_ACCENT) : focused ? TC(MENU_WHITE) : TC(MENU_DIM);
        if (lk->busy && !O.reduced)
            c = with_a(c, 0.55f + 0.45f * cosf((float)fmod(O.now * 5.0, 6.2831853)));
        m2_tx(VAL_X1, y, MENU_UI, v, 30, 1, c);
        break;
    }
    default: break;
    }
}
/* a control's hint: the button's glyph for the device last touched (menu_glyph.h), then its word */
static void hint(float *x, int right, unsigned action, const char *word, uint32_t btn, int slot, float a)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);   /* (menu_glyph.h's rule) */
    const float h = 52, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float total = kw + gap + ww, x0 = right ? *x - total : *x, y = 1030;
    m2_group(0, 1, a);
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    O.hint_btn[slot] = btn;
    m2_hit(HT_HINT + slot, x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    mt_node(menu_hint_key(action), MT_BUTTON, word, HT_HINT + slot, 0, NULL);
    m2_tree_rect(x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    *x = right ? x0 - 34 : x0 + total + 34;
}
static void draw_controls_now(float a);
static void draw_controls(float a)
{
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_controls_now(a);
    mt_pop();
}
static void draw_controls_now(float a)
{
    float x = 56;
    if (O.tab == TAB_CTL) {   /* CONTROLLERS: its page's words */
        unsigned b[HINTS];
        const char *w[HINTS];
        const int n = mctl_hints(b, w, HINTS);
        memset(O.hint_btn, 0, sizeof O.hint_btn);
        if (mcf_asking() >= 0)
            return;
        for (int i = 0; i < n; i++)
            hint(&x, 0, b[i], w[i], b[i], i, a);
        return;
    }
    if (mab_viewing()) {   /* ABOUT's text open */
        memset(O.hint_btn, 0, sizeof O.hint_btn);
        hint(&x, 0, MENU_BTN_BACK, "Back", MENU_BTN_BACK, 1, a);
        float xr = s_W - 52;
        hint(&xr, 1, MENU_BTN_L | MENU_BTN_R, "Page", MENU_BTN_R, 3, a);
        hint(&xr, 1, MENU_BTN_UP | MENU_BTN_DOWN, "Scroll", 0, 2, a);
        return;
    }
    if (O.picking) {   /* the Avatar's shelf open */
        memset(O.hint_btn, 0, sizeof O.hint_btn);
        hint(&x, 0, MENU_BTN_OK, "Choose", MENU_BTN_OK, 0, a);
        hint(&x, 0, MENU_BTN_L | MENU_BTN_R, "Shelf", MENU_BTN_R, 3, a);
        hint(&x, 0, MENU_BTN_BACK, "Back", MENU_BTN_BACK, 1, a);
        return;
    }
    const menu_opt_look *lk = O.n ? &O.look[O.focus] : NULL;
    const char *aw = 0;
    if (O.editing)
        aw = O.osk.open ? "Type" : "Keyboard";
    else if (lk)
        switch (lk->kind) {
        case MENU_OPT_CHOICE: case MENU_OPT_TOGGLE: case MENU_OPT_SLIDER: {
            msr_look r;
            as_row(lk, &r);
            aw = msr_ok_word(&r);
            break;
        }
        case MENU_OPT_TEXT: aw = "Type"; break;
        case MENU_OPT_PATH: aw = lk->fixed ? NULL : "Type"; break;
        case MENU_OPT_ACTION: aw = mab_is_item(O.item[O.focus]) ? mab_ok_word(O.item[O.focus]) : mst_is_item(O.item[O.focus]) ? mst_ok_word(O.item[O.focus]) : lk->busy ? "Stop" : O.item[O.focus] >= MENU_OPT_CONTROL0 && O.item[O.focus] < MENU_OPT_CONTROL0 + MENU_OPT_CONTROLS ? "Set" : O.item[O.focus] == MENU_OPT_IMPORT_SAVE ? "Browse..." : "Choose"; break;
        default: break;
        }
    memset(O.hint_btn, 0, sizeof O.hint_btn);
    if (mcf_asking() >= 0)
        return;   /* (a question over the page draws its own: menu_confirm.h) */
    if (aw)
        hint(&x, 0, MENU_BTN_OK, aw, MENU_BTN_OK, 0, a);
    if (!O.editing && lk && lk->kind == MENU_OPT_PATH && !lk->fixed) {
        hint(&x, 0, MENU_BTN_X, "Browse...", MENU_BTN_X, 4, a);
        hint(&x, 0, MENU_BTN_Y, "Default", MENU_BTN_Y, 5, a);
    }
    if (!O.osk.open || !O.editing)
        hint(&x, 0, MENU_BTN_BACK, O.editing ? "Cancel" : "Back", MENU_BTN_BACK, 1, a);
    float xr = s_W - 52;
    if (O.editing && O.osk.open)
        hint(&xr, 1, MENU_BTN_START, "Done", 0, 2, a);
    else if (lk && is_setting(lk->kind)) {
        msr_look r;
        as_row(lk, &r);
        if (msr_changes(&r))
            hint(&xr, 1, MENU_BTN_LEFT | MENU_BTN_RIGHT, "Change", 0, 2, a);
    }
    hint(&xr, 1, MENU_BTN_L | MENU_BTN_R, "Page", MENU_BTN_R, 3, a);
}

void opt_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    O.now = now;
    O.appear = appear;
    if (appear <= 0.002f)
        return;
    s_W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);                  /* (the same 1080ths for the name's field: menu_ui.h) */
    {   /* the panel's right edge: its width, clear of the machine (a share of the picture's width), 640 at least */
        float r = PX0 + s_panel[0];
        if (r > s_panel[1] * s_W)
            r = s_panel[1] * s_W;
        s_px1 = r < PX0 + 640 ? PX0 + 640 : r;
    }
    const float a = clamp01(appear * 1.5f);
    if (O.tab == TAB_CTL) {   /* CONTROLLERS: the ports' cards under the tabs, or a port's own page over the whole picture */
        const float f = O.reduced ? 1 : ease(appear);
        if (!mctl_deep()) {
            m2_group(0, 1, word_at_rest && appear >= 0.999f ? 1 : 0);
            m2_tx(GUI_ANCHOR_X, GUI_ANCHOR_Y, MENU_DISPLAY, "OPTIONS", GUI_ANCHOR_SIZE, 0, TC(MENU_WHITE));
            if (word_at_rest && appear >= 0.999f)
                mt_node("heading", MT_TEXT, "OPTIONS", 0, 0, NULL);
            m2_group(PX0, f, a);
            draw_tabs(a);
        }
        m2_group(PX0, f, a);
        mt_push(s_tab_key[TAB_CTL], MT_PANEL, s_tab_word[TAB_CTL], 0, 0);
        mctl_draw(now, a, s_W);
        mt_pop();
        draw_controls(a);
        return;
    }
    /* the anchor word at rest only: during a change menu.c glides the main page's OPTIONS here (and back), so this
     * one would stand still beside the gliding one (the panel is open at 0.4 s, the glide lands at 0.6 s) */
    m2_group(0, 1, word_at_rest && appear >= 0.999f ? 1 : 0);
    m2_tx(GUI_ANCHOR_X, GUI_ANCHOR_Y, MENU_DISPLAY, "OPTIONS", GUI_ANCHOR_SIZE, 0, TC(MENU_WHITE));
    if (word_at_rest && appear >= 0.999f)
        mt_node("heading", MT_TEXT, "OPTIONS", 0, 0, NULL);
    /* the panel opens from its left edge */
    const float f = O.reduced ? 1 : ease(appear);
    m2_group(PX0, f, a);
    m2_rrect(PX0, PY0, PX1, PY1, 14, WELL);
    m2_hit(HT_PANEL, PX0, PY0, PX1, PY1);
    draw_tabs(a);
    m2_group(PX0, f, a);
    /* the tab's page in the driver's tree: options/display, its rows options/display/vrr (the panel's region its own) */
    mt_push(s_tab_key[O.tab], MT_PANEL, s_tab_word[O.tab], HT_PANEL, 0);
    m2_tree_rect(PX0, PY0, PX1, PY1);
    if (mab_viewing()) {   /* ABOUT's text over the rows and the line */
        mab_draw(PX0, LIST_Y0, PX1, PY1 - 20, a, now);
        mt_pop();
        draw_controls(a);
        m2_group(0, 1, 1);
        return;
    }
    /* the rows in view, scrolled; the slab under the chosen one */
    bar_take();
    const float top = top_now(), fr = glide(O.focus_from, O.focus_to, O.t_focus, T_QUICK);
    const float tab_in = glide(0, 1, O.t_tab, T_STANDARD);
    const float fy = LIST_Y0 + ROW_H * (fr - top + 0.5f);
    if (O.n && fy > LIST_Y0 - ROW_H / 2 && fy < LIST_Y0 + ROW_H * ROWS_SHOWN + ROW_H / 2) {
        const float y0 = fy - ROW_H / 2 + 4, y1 = fy + ROW_H / 2 - 4;
        m2_rrect(PX0 + 16, y0 < LIST_Y0 ? LIST_Y0 : y0, PX1 - 30, y1 > LIST_Y0 + ROW_H * ROWS_SHOWN ? LIST_Y0 + ROW_H * ROWS_SHOWN : y1,
                 6, with_a(RAISED, tab_in));
        const float ty = fy < LIST_Y0 + 20 ? LIST_Y0 + 20 : fy;
        m2_plate(PX0 + 16, ty, 10, 36, with_a(TC(MENU_ACCENT), tab_in));
    }
    if (MT_ON) {   /* (the rows in view: the first drawn and all of them) */
        int first = -1;
        for (int i = 0; i < O.n && first < 0; i++)
            if ((float)i - top >= -0.5f)
                first = i;
        mt_list(O.n, first < 0 ? 0 : first);
    }
    for (int i = 0; i < O.n; i++) {
        const float r = (float)i - top;
        if (r < -0.5f || r > ROWS_SHOWN - 0.5f)
            continue;
        /* the rows' fade at the list's ends while scrolling, and their stagger as a tab comes (20 ms a row) */
        const float edge = r < 0 ? 1 + 2 * r : r > ROWS_SHOWN - 1 ? 1 - 2 * (r - (ROWS_SHOWN - 1)) : 1;
        const float st = O.reduced ? 1 : ease((float)((now - O.t_tab - 0.02 * (r < 0 ? 0 : r)) / T_STANDARD));
        draw_row(i, LIST_Y0 + ROW_H * (r + 0.5f), a * clamp01(edge) * st);
    }
    m2_group(PX0, f, a);
    if (O.picking) {   /* the Avatar's shelf under its row, the slab's width (MORE's sheet's look: the station's) */
        const int i = find_row(MENU_OPT_AVATAR);
        const float x0 = PX0 + 16, x1 = PX1 - 30, y0 = LIST_Y0 + ROW_H * ((float)i - top + 1) + 4;
        const float cw = (x1 - x0 - 48 - 12 * (ESHELF_COLS - 1)) / ESHELF_COLS;
        const float y1 = y0 + 44 + ESHELF_GRID_DY + ESHELF_ROWS * (cw + 12) + 20 + 44;
        m2_rrect(x0, y0, x1, y1, 10, 0x0B0C0BFFu);
        m2_ring(x0, y0, x1, y1, 10, 2, 0x3A3C3AFFu);
        m2_hit(HT_PICK_SHEET, x0, y0, x1, y1);
        const eshelf_draw look = {1, avatar_chosen_cell(), NULL, NULL, avatar_lead};
        const float ny = eshelf_view_draw(&O.sv, x0, y0 + 44, x1, a, &look);
        const int at = eshelf_view_index(&O.sv, O.sv.pick), n = eshelf_view_count(&O.sv);
        char name[64], of[32];
        if (at < 0)
            snprintf(name, sizeof name, "%s", s_av_word[O.sv.pick == AV_NONE]);
        else
            eshelf_name(O.sv.shelf, at, name, sizeof name);
        snprintf(of, sizeof of, "%d of %d", O.sv.pick + 1, n);
        m2_tx(x0 + 24, ny, MENU_UI, name, 30, 0, TC(MENU_WHITE));
        m2_tx(x0 + 40 + m2_tw(MENU_UI, name, 30), ny, MENU_UI, of, 28, 0, TC(MENU_DIM));
    }
    /* the scroll bar: only with more rows than the panel shows (menu_ui.h) */
    mui_bar_draw(&O.bar, PX1 - 14, LIST_Y0, LIST_Y0 + ROW_H * ROWS_SHOWN, (float)O.n, ROWS_SHOWN, top, 1, m2_rrect);
    /* the chosen row's line (a hairline over it: the one stroke inside a surface) */
    const float ly = LIST_Y0 + ROW_H * ROWS_SHOWN + 48;
    m2_line(PX0 + 24, ly - 40, PX1 - 24, ly - 40, 2, 0x2A2E2AFFu);
    if (O.n) {
        const menu_opt_look *lk = &O.look[O.focus];
        const char *line = lk->line[0] ? lk->line : O.row[O.focus]->line ? O.row[O.focus]->line : "";
        if (O.editing)
            line = O.osk.open ? "Type with the keyboard. START when done."
                   : mst_is_item(O.edit_item) ? "Type the folder's path. Enter when done; A for the on-screen keyboard."
                   : O.edit_item == MENU_OPT_NAME ? "Type the name. Enter when done; A for the on-screen keyboard." : "";
        /* one line, or two broken at a space when it is wider than the panel */
        const float room = PX1 - 40 - LABEL_X;
        char a[260], b[260] = "";
        snprintf(a, sizeof a, "%s", line);
        if (m2_tw(MENU_UI, a, 30) > room) {
            char *cut = NULL;
            for (char *q = strchr(a, ' '); q; q = strchr(q + 1, ' ')) {
                *q = 0;
                const int fits = m2_tw(MENU_UI, a, 30) <= room;
                *q = ' ';
                if (!fits)
                    break;
                cut = q;
            }
            if (cut)
                *cut = 0, snprintf(b, sizeof b, "%s", cut + 1);
        }
        m2_tx(LABEL_X, b[0] ? ly - 4 : ly, MENU_UI, a, 30, 0, TC(MENU_DIM));
        if (b[0])
            m2_tx(LABEL_X, ly + 34, MENU_UI, b, 30, 0, TC(MENU_DIM));
        mt_node("line", MT_TEXT, line, 0, 0, NULL);   /* (the words whole: two drawn lines are one text) */
        m2_tree_rect(LABEL_X, ly - 24, PX1 - 40, b[0] ? ly + 54 : ly + 20);
    }
    mt_pop();
    draw_controls(a);
    m2_group(0, 1, 1);
    if (O.editing && O.osk.open) {   /* the pads' keyboard in the panel, at the rows' foot (menu_ui.h) */
        const float w = PX1 - PX0 - 48, h = mui_osk_height(&O.osk, &O.name, w);
        mui_rrect(PX0 + 12, LIST_Y0 + ROW_H * ROWS_SHOWN - h - 20, PX1 - 12, LIST_Y0 + ROW_H * ROWS_SHOWN + 4, 10, with_a(WELL, 0.97f));
        mui_osk_draw(&O.osk, &O.name, PX0 + 24, LIST_Y0 + ROW_H * ROWS_SHOWN - h - 8, w, now);
        if (edit_long(O.edit_item)) {   /* a path's or the address's row may be under the keyboard: its field shown just over it */
            const float fy1 = LIST_Y0 + ROW_H * ROWS_SHOWN - h - 28, fy0 = fy1 - 60;
            const int i = find_row(O.edit_item);
            mui_rrect(PX0 + 12, fy0 - 6, PX1 - 12, fy1 + 2, 10, with_a(RAISED, 0.98f));
            if (i >= 0)
                m2_tx(LABEL_X, (fy0 + fy1) / 2, MENU_UI, O.row[i]->label, 30, 0, TC(MENU_DIM));
            mui_field_draw(&O.name, VAL_X0, fy0 + 4, VAL_X1, fy1 - 4, 30, 1, now);
        }
    }
}

/* ---- over the race: the frame rate and the input display ---- */
static float s_fps = -1;
static int s_pad_on;
static struct menu_pad_view s_pad;
void menu_set_frame_rate(float f) { s_fps = f; }
void menu_set_pad_view(const struct menu_pad_view *p)
{
    s_pad_on = p != NULL;
    if (p)
        s_pad = *p;
}
static struct menu_pad_view s_raw;
static int s_raw_on;
void menu_set_pad_raw(const struct menu_pad_view *p)
{
    s_raw_on = p != NULL;
    if (p)
        s_raw = *p;
}
int menu_pad_raw(struct menu_pad_view *out)
{
    if (s_raw_on)
        *out = s_raw;
    return s_raw_on;
}
static struct menu_touch_view s_touch;
static int s_touch_on;
void menu_set_touch_view(const struct menu_touch_view *t)
{
    s_touch_on = t != NULL;
    if (t)
        s_touch = *t;
}
int opt_hud_wanted(void) { return s_fps >= 0 || s_pad_on || s_touch_on; }
/* the left edge of the frame rate's box at the top right, less a gap (W when it is not shown): words standing at the
 * top right keep clear of it. The widest the box gets (three digits), so they stand still as the number changes */
float opt_fps_clear(float W)
{
    return s_fps < 0 ? W : W - 40 - m2_tw(MENU_UI, "000 FPS", 30) - 32 - 24;
}
int opt_inputs_shown(void) { return s_pad_on; }
void opt_hud_draw(float aspect, uint32_t picture_width, int menu_shown)
{
    if (!opt_hud_wanted())
        return;
    const float W = m2_frame(aspect, picture_width);
    if (s_fps >= 0) {
        char t[24];
        snprintf(t, sizeof t, "%.0f FPS", s_fps);
        const float w = m2_tw(MENU_UI, t, 30);
        m2_rrect(W - 40 - w - 32, 24, W - 40, 76, 6, with_a(WELL, 0.86f));
        m2_tx(W - 56, 50, MENU_UI, t, 30, 1, TC(MENU_WHITE));
        if (MT_ON) {   /* (the driver's tree: over a race race/frame_rate, over the menu at the root) */
            mt_node_("frame_rate", MT_HUD, NULL, 0, 0, t);
            m2_tree_rect(W - 40 - w - 32, 24, W - 40, 76);
        }
    }
    static int over_menu = -1;          /* tests: MENU_INPUTS_OVER_MENU=1 draws them over the menu too (a shot) */
    if (over_menu < 0)
        over_menu = getenv("MENU_INPUTS_OVER_MENU") != NULL;
    if (s_pad_on && (!menu_shown || over_menu)) {
        /* m-overlay's skin (menu_inputs.c) at the bottom left, at the recomp's size: its width 0.28 of the picture's
         * height (inputs_overlay.cpp WIDTH_OF_HEIGHT), no plate of its own (the skin's own outlines over the race) */
        const float w = 0.28f * 1080.0f, x0 = 40, y1 = 1040;
        const float across = picture_width ? (float)picture_width : (float)menu_gx_efb_width() * 2.0f;
        m2_group(0, 1, 1);
        menu_inputs_draw(&s_pad, m2_x_efb(x0), m2_y_efb(y1 - w * 0.5f), m2_x_efb(x0 + w), m2_y_efb(y1), w * across / W, 1);
    }
    if (s_touch_on && !menu_shown) {   /* the touch pad (app/app_input_touch.h): window fractions to 1080ths */
        m2_group(0, 1, 1);
        for (int i = 0; i < s_touch.n && i < 8; i++)
            m2_disc(s_touch.disc[i][0] * W, s_touch.disc[i][1] * 1080.0f, s_touch.disc[i][2] * 1080.0f,
                    s_touch.held[i] ? with_a(TC(MENU_WHITE), 0.55f) : with_a(WELL, 0.45f));
        if (s_touch.stick) {
            const float r = s_touch.stick_r * 1080.0f;
            m2_disc(s_touch.stick_at[0] * W, s_touch.stick_at[1] * 1080.0f, r, with_a(WELL, 0.30f));
            m2_disc(s_touch.stick_at[2] * W, s_touch.stick_at[3] * 1080.0f, r * 0.45f, with_a(TC(MENU_WHITE), 0.55f));
        }
    }
    m2_group(0, 1, 1);
}
