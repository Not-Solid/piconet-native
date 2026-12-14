/* app_menu.c: the start menu (port/native/menu) over the demo race in the joined program (menu/README.md, "Joining
 * it into native/app").
 *
 *   --menu FONTDIR         the menu over the demo race (needs --demo): FONTDIR holds the two Saira fonts
 *   --menu-script FILE     the buttons from a script, never real keys (tests): lines "FRAME KEYS", from that frame of
 *                          the menu on KEYS are held (u d a b, - none; P a Ctrl+V), gfxrun's form; the clock 1/60 s a frame.
 *                          The mouse too (app_window_test_mouse: messages posted to the program's own window, never
 *                          the real mouse): KEYS@X,Y puts the pointer at X,Y of the picture (0..1 across, down) with
 *                          m (left), n (right) or o (middle) in KEYS held there, w or v a wheel notch up or down at that frame;
 *                          a line without @ lets the buttons go where the pointer is. ?N in KEYS: from then on a
 *                          click every N frames at a random place (some dragged), ?0 none (the click-everything run)
 *   --no-title, --title    the main page first, or the title view first (the demo under the game's TV camera, the
 *                          logo, PRESS START: menu/README.md "The title screen"), whatever Options' Skip title screen
 *                          says; without either, as it says (settings.json "skipTitle", on by default: the main page)
 *
 * The menu starts at the demo's gate (step 0: the race stands, seat 0 is followed and driven by its CPU); from then
 * on each frame of the mode machine gives it its buttons and its clock. Without a script the buttons are the input
 * module's (app_input.c): every controller port as the player mapped it, and the keys of the program's window (--show,
 * app_window.c), the same pads the game's own PAD reads get.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "app_core.h"
#include "app_hud.h"
#include "app_mirror.h"
#include "app_input_touch.h"
#include "app_boot.h"
#include "app_card.h"
#include "app_paths.h"
#include "app_disc.h"
#include "disc_check.h"   /* (disc_pins_game.game_id: the disc the program takes, the custom textures' game ID) */
#include "app_rt.h"
#include "entry_cpu.h"   /* (app_start_veil_making_cap_ms: APP_VEIL_MAKING_CAP latched at the start) */
#include "gfx.h"
#include "menu.h"
#include "app_sceneload.h"
#include "menu_camplan.h"
#include "menu_gx.h"
#include "menu_garage.h"
#include "menu_progress.h"
#include "menu_timeattack.h"
#include "menu_grandprix.h"
#include "app_races.h"
#include "app_views.h"
#include "app_solo.h"
#include "app_solo_machine.h"
#include "menu_emblem.h"
#include "menu_emblem_store.h"
#include "menu_emblem_import.h"
#include "menu_tune.h"
#include "menu_ui.h"
#include "menu_online.h"
#include "menu_about.h"
#include "app_version.h"
#include "sim_demo.h"
int menu_gx_layer_ready(void);
void menu_gx_layer_keep(int scale);   /* menu_gx.c (menu_internal.h): the live fade's layer copied */
void menu_gx_view_keep(int v, int scale);   /* ... a view's (app_races.h "Views") */
#include "sim_image.h"
#include "../net/net_lobby.h"
#include "sim_demo.h"
#include "app_input.h"
#include "app_music.h"   /* Music On / Off: app_music_set */
#include "app_flow.h"
#include "app_padowner.h"
#include "menu_ctl.h"
#include "app_prepgfx.h"
#include "app_modes.h"
#include "app_presets.h"
#include "menu_presets.h"
#include "app_balance.h"
void app_create_start(void);   /* app_create.c */
void app_create_frame(void);
#include "app_open.h"
#include "app_presence.h"
#include "app_update.h"
#include "app_version.h"
#include "app_tv.h"
#include "app_sound_render.h"   /* Console sound: app_sound_set_character */
#include "app_sound_acou.h"     /* Acoustics: app_sound_set_acoustics */


const char *app_menu_fonts;    /* --menu */
const char *app_menu_script;   /* --menu-script */
static int s_random_clicks;     /* a script's ?N line in force (script_mouse): its clicks never close the program */
int app_menu_title = -1;       /* -1 as Options' Skip title screen says (settings.json "skipTitle", on by default: the
                                * main page first); --no-title 0: the main page first; --title 1: the title view first */
/* the menu's first page, once: --title / --no-title, else Options' Skip title screen (settings.json "skipTitle", on by
 * default, the default too with no settings); 1 the title view. app_main.c asks it right after the settings are read */
int app_menu_title_choose(void)
{
    static int chosen = -1;
    if (chosen >= 0)
        return chosen;
    const char *why = app_menu_title > 0 ? "--title" : "--no-title";
    if (app_menu_title < 0) {
        app_settings s;
        app_settings_get(&s);   /* (no settings: the defaults, Skip title screen on) */
        chosen = !s.skip_title;
        why = chosen ? "Options' Skip title screen off" : "Options' Skip title screen on";
    } else
        chosen = app_menu_title != 0;
    app_say("menu: %s first (%s)", chosen ? "the title screen" : "the main page", why);
    return chosen;
}
static int s_on;
static uint32_t s_frame;
static double s_last;
static double s_menu_step = 1001.0 / 60000.0;   /* the menu's last step, for the pictures between (app_menu_view_between) */
static menu_state s_said = {-1, -1, -1};

#define SCRIPT_PASTE 0x80000000u   /* a script's P: Ctrl+V (the emblem imports' paste), not a button */
static uint32_t s_steps[2048], s_keys[2048];   /* (a script of up to 2048 lines) */
static struct script_mouse {
    float x, y;        /* the pointer's place (x < 0: the line has none) */
    int buttons, wheel, every;   /* the buttons held (1 left, 2 right), the wheel's notches, ?N (-1: the line has none) */
} s_mouse[2048];
static int s_n;
/* A script's text and pointer lines (the online pieces' test page, menu_ui.h), each at its frame once:
 *   FRAME type TEXT...      the rest of the line typed (UTF-8), as the window's characters
 *   FRAME key NAME [shift] [ctrl]   an editing key: left right home end bksp del enter esc all copy cut paste tab
 *                                   pgup pgdn
 *   FRAME paste TEXT...     the clipboard holds TEXT (the script's own, never the PC's) and Ctrl+V pastes it
 *   FRAME compose TEXT...   an IME's composition (an empty TEXT ends it)
 *   FRAME ptr X Y HELD      the pointer from here on at X Y (EFB pixels), its left button held 0 or 1
 *   FRAME wheel TURNS       the wheel (+ up)
 *   FRAME pad HEX [SX SY CX CY]   port 1's pad from here on (the GameCube's bits, the sticks 0..255, 128 the middle;
 *                           "pad off" none): the station's raw reads (menu.h menu_pad_raw) see it, and the menu's buttons
 *                           get what app_input_menu_sources makes of it (the D-pad and the stick as arrows ...), held
 *                           with the line's own keys
 *   FRAME wkey NAME [shift] [ctrl]   a real key as the player's keyboard sends it: the system's key messages (Windows:
 *                           WM_KEYDOWN, WM_KEYUP, the pump's TranslateMessage making its WM_CHAR; Linux: SDL's KEY_DOWN,
 *                           TEXT_INPUT, KEY_UP) posted to the program's own window, read at its next pump
 *                           (app_window_test_key): NAME a letter or digit, space, - . , or one of `key`'s names (and up,
 *                           down); shift and ctrl only on Linux
 *   FRAME wtype TEXT...     each character of TEXT as wkey's (letters lower case on Windows)
 *   FRAME keys NAMES...     the keyboard's own keys (menu.h MENU_KEY_*) held from here on, with the line's buttons:
 *                           shift ctrl alt del f left right up down 1 2 3 4 6 7 8 plus minus home help ("keys" alone: none).
 *                           A script's Ctrl+Z is `keys ctrl` then a `z` line (the letters are the menu's buttons) */
enum { EV_TYPE, EV_KEY, EV_PASTE, EV_COMPOSE, EV_PTR, EV_WHEEL, EV_PAD, EV_WKEY, EV_WTYPE, EV_KEYS };
static uint32_t s_skeys;   /* a script's `keys` (menu.h MENU_KEY_*) */
static uint32_t script_key_bits(const char *names)
{
    static const struct { const char *n; uint32_t b; } k[] = {
        {"shift", MENU_KEY_SHIFT}, {"ctrl", MENU_KEY_CTRL}, {"alt", MENU_KEY_ALT}, {"del", MENU_KEY_DELETE}, {"f", MENU_KEY_F},
        {"left", MENU_KEY_LEFT}, {"right", MENU_KEY_RIGHT}, {"up", MENU_KEY_UP}, {"down", MENU_KEY_DOWN}, {"1", MENU_KEY_1},
        {"2", MENU_KEY_2}, {"3", MENU_KEY_3}, {"4", MENU_KEY_4}, {"6", MENU_KEY_6}, {"7", MENU_KEY_7}, {"8", MENU_KEY_8},
        {"plus", MENU_KEY_PLUS}, {"minus", MENU_KEY_MINUS}, {"home", MENU_KEY_HOME}, {"help", MENU_KEY_HELP}};
    uint32_t b = 0;
    char w[32];
    int used = 0;
    while (sscanf(names, "%31s%n", w, &used) == 1) {
        names += used;
        for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
            if (!strcmp(w, k[i].n))
                b |= k[i].b;
    }
    return b;
}
/* the window's own keys as MENU_KEY_* (app_window.c's keys by their DirectInput codes: the scan codes, so the digits and
 * F stand where they are on any layout; while a field is typed in the window keeps none of them) */
int app_window_key(int dik);
static uint32_t window_menu_keys(void)
{
    static const struct { int dik[2]; uint32_t b; } k[] = {
        {{0x2A, 0x36}, MENU_KEY_SHIFT}, {{0x1D, 0x9D}, MENU_KEY_CTRL}, {{0x38, 0xB8}, MENU_KEY_ALT}, {{0xD3, 0}, MENU_KEY_DELETE},
        {{0x21, 0}, MENU_KEY_F}, {{0xCB, 0}, MENU_KEY_LEFT}, {{0xCD, 0}, MENU_KEY_RIGHT}, {{0xC8, 0}, MENU_KEY_UP},
        {{0xD0, 0}, MENU_KEY_DOWN}, {{0x02, 0x4F}, MENU_KEY_1}, {{0x03, 0x50}, MENU_KEY_2}, {{0x04, 0x51}, MENU_KEY_3},
        {{0x05, 0x4B}, MENU_KEY_4}, {{0x07, 0x4D}, MENU_KEY_6}, {{0x08, 0x47}, MENU_KEY_7}, {{0x09, 0x48}, MENU_KEY_8},
        {{0x0D, 0x4E}, MENU_KEY_PLUS}, {{0x0C, 0x4A}, MENU_KEY_MINUS}, {{0xC7, 0}, MENU_KEY_HOME}, {{0x35, 0xB5}, MENU_KEY_HELP}};
    uint32_t b = 0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (app_window_key(k[i].dik[0]) || (k[i].dik[1] && app_window_key(k[i].dik[1])))
            b |= k[i].b;
    return b;
}
static struct script_ev {
    uint32_t at;
    int kind, key, mods, held;
    float x, y, turns;
    char text[480];
} *s_ev;
static int s_nev, s_ev_cap;
static char s_clip[480];
static struct { float x, y, wheel; int valid, held, on; } s_sptr;
static struct { int on; struct menu_pad_view v; } s_spad;   /* a script's pad (its `pad` lines): port 1's raw view */
/* app_window.c / app_window_sdl.c: a key as the player's keyboard sends it, posted to the program's own window (`code`
 * app_window_test_key_code's; `ch` the character it types, 0 the key's own; Linux only: Windows' pump makes it) */
int app_window_test_key_code(const char *name);
void app_window_test_key(int code, int mods, int ch);
/* the menu's buttons a script's pad gives (app_input_menu_sources' map: the D-pad and the stick as the arrows, the
 * C-stick across, A OK, START its own ...); the sticks past half way */
static uint32_t script_pad_buttons(void)
{
    if (!s_spad.on)
        return 0;
    const struct menu_pad_view *p = &s_spad.v;
    uint32_t b = 0;
    b |= (p->button & APP_PAD_UP) || p->stick_y > 128 + 40 ? MENU_BTN_UP : 0;
    b |= (p->button & APP_PAD_DOWN) || p->stick_y < 128 - 40 ? MENU_BTN_DOWN : 0;
    b |= (p->button & APP_PAD_LEFT) || p->stick_x < 128 - 40 ? MENU_BTN_LEFT : 0;
    b |= (p->button & APP_PAD_RIGHT) || p->stick_x > 128 + 40 ? MENU_BTN_RIGHT : 0;
    b |= (p->button & APP_PAD_LEFT ? MENU_BTN_DLEFT : 0) | (p->button & APP_PAD_RIGHT ? MENU_BTN_DRIGHT : 0);   /* (the D-pad alone) */
    b |= p->button & APP_PAD_A ? MENU_BTN_OK : 0;
    b |= p->button & APP_PAD_START ? MENU_BTN_START : 0;
    b |= p->button & APP_PAD_B ? MENU_BTN_BACK : 0;
    b |= p->button & APP_PAD_X ? MENU_BTN_X : 0;
    b |= p->button & APP_PAD_Y ? MENU_BTN_Y : 0;
    b |= p->button & APP_PAD_Z ? MENU_BTN_Z | MENU_BTN_SOCIAL : 0;
    b |= p->button & APP_PAD_L ? MENU_BTN_L : 0;
    b |= p->button & APP_PAD_R ? MENU_BTN_R : 0;
    b |= p->substick_x < 128 - 40 ? MENU_BTN_CLEFT : p->substick_x > 128 + 40 ? MENU_BTN_CRIGHT : 0;
    return b;
}
static char *SIM_PROGCALL script_clip(void) { return strdup(s_clip); }   /* (mui_clipboard_get's: SIM_PROGCALL) */
static int k_ctrl(int key) { return key == MUI_KEY_A || key == MUI_KEY_C || key == MUI_KEY_X || key == MUI_KEY_V; }

static int read_script(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char keys[64];
        unsigned at;
        int used = 0;
        if (sscanf(line, "%u %63s %n", &at, keys, &used) < 2)
            continue;
        const char *rest = line + used;
        static const char *const kinds[] = {"type", "key", "paste", "compose", "ptr", "wheel", "pad", "wkey", "wtype", "keys"};
        int kind = -1;
        for (int k = 0; k < 10; k++)
            if (!strcmp(keys, kinds[k]))
                kind = k;
        if (kind >= 0) {
            if (s_nev == s_ev_cap) {
                s_ev_cap = s_ev_cap ? 2 * s_ev_cap : 64;
                s_ev = (struct script_ev *)realloc(s_ev, (size_t)s_ev_cap * sizeof *s_ev);
            }
            struct script_ev *e = &s_ev[s_nev++];
            memset(e, 0, sizeof *e);
            e->at = at, e->kind = kind;
            snprintf(e->text, sizeof e->text, "%s", rest);
            if (kind == EV_KEY) {
                static const char *const names[] = {"left", "right", "home", "end", "bksp", "del", "enter", "esc", "all", "copy", "cut",
                                                    "paste", "tab", "pgup", "pgdn"};
                static const int codes[] = {MUI_KEY_LEFT, MUI_KEY_RIGHT, MUI_KEY_HOME, MUI_KEY_END, MUI_KEY_BACKSPACE, MUI_KEY_DELETE,
                                            MUI_KEY_ENTER, MUI_KEY_ESCAPE, MUI_KEY_A, MUI_KEY_C, MUI_KEY_X, MUI_KEY_V, MUI_KEY_TAB,
                                            MUI_KEY_PAGE_UP, MUI_KEY_PAGE_DOWN};
                char name[32] = "";
                sscanf(rest, "%31s", name);
                for (int k = 0; k < 15; k++)
                    if (!strcmp(name, names[k]))
                        e->key = codes[k];
                e->mods = (strstr(rest, " shift") ? MUI_MOD_SHIFT : 0) | (strstr(rest, " ctrl") || k_ctrl(e->key) ? MUI_MOD_CTRL : 0);
            } else if (kind == EV_PTR)
                sscanf(rest, "%f %f %d", &e->x, &e->y, &e->held);
            else if (kind == EV_WHEEL)
                sscanf(rest, "%f", &e->turns);
            else if (kind == EV_PAD) {
                unsigned bits = 0, sx = 128, sy = 128, cx = 128, cy = 128;
                e->held = strncmp(rest, "off", 3) != 0;   /* (held: the pad there) */
                sscanf(rest, "%x %u %u %u %u", &bits, &sx, &sy, &cx, &cy);
                e->key = (int)bits, e->mods = (int)(sx | sy << 8 | cx << 16 | cy << 24);
            } else if (kind == EV_WKEY) {
                char name[32] = "";
                sscanf(rest, "%31s", name);
                e->key = app_window_test_key_code(name);
                e->mods = (strstr(rest, " shift") ? MUI_MOD_SHIFT : 0) | (strstr(rest, " ctrl") ? MUI_MOD_CTRL : 0);
                if (!e->key)
                    app_say("menu: the script's wkey %s is not a key it knows", name);
            }
            continue;
        }
        if (s_n >= 2048)
            continue;
        struct script_mouse *mo = &s_mouse[s_n];   /* the window's mouse (KEYS@X,Y, m n w v, ?N) */
        mo->x = mo->y = -1, mo->buttons = mo->wheel = 0, mo->every = -1;
        char *place = strchr(keys, '@');
        if (place) {
            *place = 0;
            if (sscanf(place + 1, "%f,%f", &mo->x, &mo->y) != 2)
                mo->x = mo->y = -1;
        }
        char *q = strchr(keys, '?');
        if (q)
            mo->every = atoi(q + 1), *q = 0;
        for (const char *k = keys; *k; k++)
            mo->buttons |= *k == 'm' ? 1 : *k == 'n' ? 2 : *k == 'o' ? 4 : 0, mo->wheel += *k == 'w' ? 1 : *k == 'v' ? -1 : 0;
        uint32_t b = 0;
        for (const char *k = keys; *k; k++)
            b |= *k == 'u' ? MENU_BTN_UP : *k == 'd' ? MENU_BTN_DOWN : *k == 'a' ? MENU_BTN_OK : *k == 'b' ? MENU_BTN_BACK
                 : *k == 'l' ? MENU_BTN_LEFT : *k == 'r' ? MENU_BTN_RIGHT : *k == 'q' ? MENU_BTN_L : *k == 'e' ? MENU_BTN_R
                 : *k == 'x' ? MENU_BTN_X : *k == 'y' ? MENU_BTN_Y : *k == 'z' ? MENU_BTN_Z
                 : *k == '[' ? MENU_BTN_CLEFT : *k == ']' ? MENU_BTN_CRIGHT
                 : *k == 's' ? MENU_BTN_START : *k == 'k' ? (MENU_BTN_ENTER | MENU_BTN_OK)
                 : *k == 't' ? MENU_BTN_SOCIAL : *k == 'P' ? SCRIPT_PASTE : 0;
        s_steps[s_n] = at, s_keys[s_n++] = b;
    }
    fclose(f);
    if (s_nev) {
        mui_clipboard_get = script_clip, mui_clipboard_set = NULL;   /* a script's paste never reads the PC's clipboard */
        app_say("menu: the script has %d text and pointer lines", s_nev);
    }
    return 0;
}

/* this frame's text and pointer lines (a script's) */
static void script_events(uint32_t frame)
{
    for (int i = 0; i < s_nev; i++) {
        const struct script_ev *e = &s_ev[i];
        if (e->at != frame)
            continue;
        switch (e->kind) {
        case EV_TYPE: menu_text_input(e->text); break;
        case EV_KEY: menu_text_key(e->key, e->mods); break;
        case EV_PASTE: snprintf(s_clip, sizeof s_clip, "%s", e->text), menu_text_key(MUI_KEY_V, MUI_MOD_CTRL); break;
        case EV_COMPOSE: menu_text_compose(e->text, (int)strlen(e->text)); break;
        case EV_PTR: s_sptr.on = s_sptr.valid = 1, s_sptr.x = e->x, s_sptr.y = e->y, s_sptr.held = e->held; break;
        case EV_WHEEL: s_sptr.wheel += e->turns; break;
        case EV_PAD: {
            const uint32_t m = (uint32_t)e->mods;
            s_spad.on = e->held;
            s_spad.v.button = (uint16_t)e->key;
            s_spad.v.stick_x = (uint8_t)m, s_spad.v.stick_y = (uint8_t)(m >> 8);
            s_spad.v.substick_x = (uint8_t)(m >> 16), s_spad.v.substick_y = (uint8_t)(m >> 24);
            s_spad.v.trigger_l = (e->key & APP_PAD_L) ? 0xFF : 0, s_spad.v.trigger_r = (e->key & APP_PAD_R) ? 0xFF : 0;
            menu_set_pad_raw(s_spad.on ? &s_spad.v : NULL);
            break;
        }
        case EV_WKEY: app_window_test_key(e->key, e->mods, 0); break;
        case EV_KEYS: s_skeys = script_key_bits(e->text); break;
        case EV_WTYPE:
            for (const char *c = e->text; *c; c++)
                if (*c >= 0x20 && *c < 0x7F)
                    app_window_test_key(app_window_test_key_code((char[2]){*c, 0}), 0, (unsigned char)*c);
            break;
        }
    }
}

static uint32_t script_held(uint32_t frame)
{
    uint32_t b = 0;
    for (int i = 0; i < s_n; i++)
        if (s_steps[i] <= frame) {
            b = s_keys[i];
            if ((b & SCRIPT_PASTE) && s_steps[i] == frame)
                eimp_paste_key();   /* P: Ctrl+V at that frame (EMBLEM_TEST_CLIPBOARD gives the clipboard's file) */
        }
    return b & ~SCRIPT_PASTE;
}

/* the script's mouse at this frame (app_window_test_mouse), when it has one: the last line's place and buttons, the
 * wheel at its own frame only; ?N's clicks every N frames at a random place, held 3 frames, every third dragged */
void app_window_test_mouse(float fx, float fy, int buttons, int wheel);   /* app_window.c */
static void script_mouse(uint32_t frame)
{
    static int used;
    static float x = 0.5f, y = 0.5f;
    int line = -1, every = 0;
    for (int i = 0; i < s_n; i++)
        if (s_steps[i] <= frame) {
            line = i;
            if (s_mouse[i].every >= 0)
                every = s_mouse[i].every;
        }
    s_random_clicks = every > 0;
    if (line < 0)
        return;
    const struct script_mouse *mo = &s_mouse[line];
    used |= mo->x >= 0 || every > 0;
    if (!used)
        return;
    int buttons = 0, wheel = s_steps[line] == frame ? mo->wheel : 0;
    if (mo->x >= 0)
        x = mo->x, y = mo->y, buttons = mo->buttons;
    if (every > 0) {
        static uint32_t seed = 2026u, from;
        static float tx, ty;
        const uint32_t k = (frame - s_steps[line]) % (uint32_t)every;
        if (k == 0) {
            seed = seed * 1664525u + 1013904223u, x = (float)(seed >> 8 & 0xFFFF) / 65535.0f;
            seed = seed * 1664525u + 1013904223u, y = (float)(seed >> 8 & 0xFFFF) / 65535.0f;
            seed = seed * 1664525u + 1013904223u;
            from = seed >> 8;
            tx = (seed >> 8 & 0xFF) / 255.0f, ty = (seed >> 16 & 0xFF) / 255.0f;
        }
        if (k < 3) {
            buttons |= 1;
            if (from % 3 == 0 && k > 0)   /* a drag: the pointer moves while held */
                x += (tx - x) * 0.5f, y += (ty - y) * 0.5f;
        }
    }
    app_window_test_mouse(x, y, buttons, wheel);
}

static void veil_show(void);   /* (the start's veil, below app_menu_start) */
static const char *s_veil_at = "the menu came on over the demo race";   /* (the veil's lines: what asked it to show) */
static double now_s(void)
{
#ifdef _WIN32
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}
/* the screenshot key's notice (menu.h menu_screenshot_age): the seconds since app_window.c's count of written
 * screenshots last rose, as this is asked (each drawn frame, menus and races) */
unsigned app_screenshot_saved(char *path, size_t n);
int app_screenshot_on_way(void);
static double screenshot_age(int *on_way)
{
    static unsigned seen;
    static double at = -1;
    const unsigned n = app_screenshot_saved(NULL, 0);
    if (n != seen)
        seen = n, at = now_s();
    *on_way = app_screenshot_on_way();
    return at < 0 ? -1 : now_s() - at;
}

/* the core's pose blend through a function of this unit: app_hfr_blend_pose is C++ (app_core.cpp, the Windows
 * convention on Windows) and winabi converts only direct calls, so menu.c's call through menu_pose_blend lands here */
static void pose_blend(const float a[12], const float b[12], double t, float out[12]) { app_hfr_blend_pose(a, b, t, out); }
static void view_blend(const float a[12], const float b[12], double t, float out[12]) { app_hfr_blend_view(a, b, t, out); }

/* ---- a race from the menu (M0.md): Solo -> RACE's START into app_direct.c's ask; the menu off for the race, on again
 * at the demo's next gate ---- */
static int s_resume;
static void (*s_solo_page)(void);   /* the page of the Solo mode of the game's that came back (s_resume 6) */
struct app_mode_race;
int app_race_ask(uint32_t course, const char *seat_json, const uint32_t cpu_machine[29], uint32_t laps, uint32_t cpu_level,
                 uint32_t seed, const struct app_mode_race *mode, const char *stats_json);
/* app_direct.c "A race prepared before START" */
int app_race_prepare(uint32_t course, const char *seat_json, const uint32_t cpu_machine[29], uint32_t laps, uint32_t cpu_level,
                     uint32_t seed, const struct app_mode_race *mode, const char *stats_json);

/* ---- the main page's Stats (owner 2026-11-17; menu.h menu_stats_value): the stat pack every offline race runs on, kept
 * by its name (settings.json "statPack", GX Unleashed by default: what is played online) and looked up in the one list
 * of packs at each use (app_balance.h: GX Unleashed, F-Zero GX+, Stock, the player's own files; a name the list no
 * longer has: the default). The demo race (app_direct.c app_demo_pack), Solo's RACE, Practice's races whose mode states
 * no pack of its own (app_modes.h). Online, a lobby's race has its lobby's. ---- */
static char s_stat_pack[48];    /* the setting ("" not read yet) */
static char s_race_pack[48];    /* the pack of the race last asked from the menu, by its name (the pause menu's line) */
static int stats_at(void)
{
    if (!s_stat_pack[0]) {
        static app_settings st;
        if (app_settings_on())
            app_settings_get(&st);
        snprintf(s_stat_pack, sizeof s_stat_pack, "%s", st.stat_pack[0] ? st.stat_pack : APP_STAT_PACK_DEFAULT);
    }
    const int at = app_balance_find(s_stat_pack);
    return at >= 0 ? at : app_balance_find(APP_STAT_PACK_DEFAULT);
}
const char *app_stats_name(void)
{
    app_balance_view v;
    return app_balance_get(stats_at(), &v) ? v.name : "Stock";
}
const char *app_stats_json(void)   /* as a match start carries it (the list's text, kept for the program's life); NULL the disc's */
{
    app_balance_view v;
    return app_balance_get(stats_at(), &v) ? v.stats_json : NULL;
}
const char *app_race_pack_name(void) { return s_race_pack; }
static const char *stats_value(void) { return app_balance_label(app_stats_name()); }   /* shown: "GX Unleashed v5" */
static void stats_scan(void) { app_balance_scan(); }
static void stats_step(int dir)
{
    const int n = app_balance_count();
    app_balance_view v;
    if (n < 1 || !app_balance_get(((stats_at() + dir) % n + n) % n, &v))
        return;
    snprintf(s_stat_pack, sizeof s_stat_pack, "%s", v.name);
    if (app_settings_put_stat_pack(v.name) != 0)
        app_say("menu: Stats: %s (not kept: settings.json could not be written)", v.name);
    else
        app_say("menu: Stats: %s", v.name);
}
int app_race_prepared(void);
int app_race_go(void);
void app_race_unprepare(void);
/* the game's own controller options (app_gameopts.c): the menu hidden in them, back on CONTROLLER after them */
void app_menu_gameopts_shown(int in)
{
    if (!s_on)
        return;
    if (in)
        menu_hide(), s_resume = 0;
    else
        s_resume = 2;
}

/* app_direct.c, just before a race from the menu starts from the boot's state (app_fresh_put_game): the Garage gives
 * its models back while the game's archive table still holds them (menu_garage.h garage_drop) */
void app_menu_race_fresh(void)
{
    if (s_on && garage_ready())
        garage_drop();
}

/* app_races.c, just before a course switch's cut, the old race still the one running (app_races_leaving): the loans
 * to that race end there (the Garage's live swap: menu_garage.c). The Garage's models are its own instance's (without
 * one, given back here), and what the menu made inside the race (the emblems' shells, the swap's pilot) is in the
 * race's lease of presentation memory and its own tables, freed whole with it (README-instances.md) */
static void app_menu_races_leaving(void)
{
    if (s_on && garage_ready())
        garage_races_leaving();
    menu_emblems_forget();
}

void app_menu_race_shown(int racing)
{
    if (!s_on)
        return;
    if (racing)
        menu_hide(), s_resume = 0;
    else
        s_resume = app_lobby_in_lobby() ? 3 : 1;   /* back from a race of the lobby: the lobby's page */
    if (app_tv_on()) {   /* Piconet TV (app_tv.h): no page ever, the demo race between races */
        s_resume = 0;
        return;
    }
    int app_pause_take_retry(void);   /* app_pause.c: RETRY on the pause menu past the rewind's reach */
    if (!racing && app_pause_take_retry())
        s_resume = 4;                 /* the page after the race, its RETRY taken at once */
    int app_replays_back(void);       /* app_replays.c: the race was a replay of the Replays page */
    if (!racing && app_replays_back())
        s_resume = 5;                 /* back on the Replays page, the replay's row chosen */
    const app_solo_mode *solo = racing ? NULL : app_solo_back();   /* app_solo.c: the race was a Solo mode of the game's */
    if (solo)
        s_resume = 6, s_solo_page = solo->page;   /* back on its page (TIME ATTACK, GRAND PRIX) */
}

/* a Solo mode's machine (app_solo_machine.h) from the Garage's build: a stock machine and its colour (its own paint is
 * the program's, not the game's: its first colour), or a parts machine with the colour words a garage record holds;
 * its setting and the emblems it wears */
static void solo_build_of(const garage_build *b, app_solo_build *out)
{
    memset(out, 0, sizeof *out);
    out->custom = b->custom != 0;
    out->machine = (uint32_t)(b->custom ? b->pilot : b->machine);
    out->colour = (uint32_t)(!b->custom && b->stock_colour >= 0 ? b->stock_colour : 0);
    if (b->custom) {
        for (int k = 0; k < 3; k++)
            out->part[k] = (uint8_t)b->part[k];
        garage_record_words(b, out->word);
        out->pilot = (uint32_t)b->pilot;
    }
    out->setting = (uint32_t)b->setting;
    emblem_build_set(b, &out->emblems);
}

/* Solo -> TIME ATTACK's START (menu_timeattack.h): the game's own Time Attack (app_timeattack.c) on the course, with the
 * build as itself (a custom's parts, colours and emblems in the port's profile, as the game's machine select lays it) */
static int timeattack_start(uint32_t course, const garage_build *b, int ghost, const char *file)
{
    int app_timeattack_ask(uint32_t course, const app_solo_build *build, int ghost, const char *file);
    static app_solo_build sb;   /* (host memory; the visit keeps its own copy) */
    solo_build_of(b, &sb);
    if (app_timeattack_ask(course, &sb, ghost, file) != 0) {
        app_say("menu: the Time Attack cannot be asked for now (a race asked for, or the demo not running)");
        return -1;
    }
    emblem_race_clear();   /* (the next race's seats carry none of the menu's: the game draws the player's own) */
    return 0;
}

/* Solo -> GRAND PRIX's START (menu_grandprix.h): the game's own Grand Prix (app_grandprix.c) on the cup at the class,
 * with the build as itself (as TIME ATTACK's: a custom's parts, colours and emblems in the port's profile) */
static int grandprix_start(uint32_t cup, uint32_t cls, const garage_build *b)
{
    int app_grandprix_ask(uint32_t cup, uint32_t cls, const app_solo_build *build);
    static app_solo_build sb;   /* (host memory; the visit keeps its own copy) */
    solo_build_of(b, &sb);
    if (app_grandprix_ask(cup, cls, &sb) != 0) {
        app_say("menu: the Grand Prix cannot be asked for now (a race asked for, or the demo not running)");
        return -1;
    }
    emblem_race_clear();   /* (the next race's seats carry none of the menu's: the game draws the player's own) */
    return 0;
}

/* the TIME ATTACK page's GHOST row (menu_timeattack.h): the course's ghosts in the store (app_card.h, the Ghosts folder
 * read on its own thread) and whether the disc has the course's staff ghost (the file the game's race set-up reads) */
static int timeattack_ghosts(uint32_t course, mta_ghost *out, int max, int *staff_disc, int again)
{
    extern app_disc app_the_disc;
    char name[48];
    snprintf(name, sizeof name, "/staff_ghost/ghost%u.dat", course);
    *staff_disc = app_disc_entry_of(&app_the_disc, name) >= 0;
    static app_card_ghost g[MTA_GHOSTS_MAX];
    const int n = app_card_ghosts(course, g, max < MTA_GHOSTS_MAX ? max : MTA_GHOSTS_MAX, again);
    for (int i = 0; i < n; i++) {
        out[i].time = g[i].time, out[i].automatic = g[i].automatic;
        snprintf(out[i].file, sizeof out[i].file, "%s", g[i].file);
    }
    return n;
}

/* the TIME ATTACK page's EXPORT GHOST (menu_timeattack.h): the stored ghost written as it is (app_card_ghost_export) to
 * where the player chooses in the system's save dialog (app_dialog.cpp), the name offered the page's words made a file
 * name. Only a player's press opens the dialog (it takes the focus): TIMEATTACK_TEST_EXPORT=FOLDER writes there under
 * the offered name instead (tests), and a hidden run without it opens nothing. */
int app_window_shown(void);
int app_dialog_open(int folder, const char *start);   /* app_dialog.cpp */
int app_dialog_take(char *out, size_t n);
static char s_export_file[260], s_export_test[1040];
static int s_export_open;
static int timeattack_export(const char *file, const char *name)
{
    if (s_export_open)
        return -1;
    char safe[160];
    size_t k = 0;
    for (; name[k] && k + 5 < sizeof safe; k++) {
        const unsigned char c = (unsigned char)name[k];
        safe[k] = c == '"' ? '.' : c < 0x20 || strchr("\\/:*?<>|", c) ? '-' : (char)c;
    }
    snprintf(safe + k, sizeof safe - k, ".gci");
    snprintf(s_export_file, sizeof s_export_file, "%s", file);
    const char *t = getenv("TIMEATTACK_TEST_EXPORT");
    if (t && *t)
        snprintf(s_export_test, sizeof s_export_test, "%s%s%s", t, t[strlen(t) - 1] == '/' ? "" : "/", safe);
    else if (!app_window_shown()) {
        app_say("menu: EXPORT GHOST: no dialog in a hidden run");
        return -1;
    } else {
        char start[1100];
        if (app_path_file(APP_PATH_GHOSTS, safe, 1, start, sizeof start) != 0)   /* (the Ghosts folder, made) */
            snprintf(start, sizeof start, "%s", safe);
        if (app_dialog_open(6, start) != 0) {
            mta_export_said("This system has no file dialog.");
            return -1;
        }
    }
    s_export_open = 1;
    mta_export_said("");
    return 0;
}
/* The copy itself (app_card_ghost_export: a read of the stored file and a write where the player chose) on a thread of
 * its own, as every file job of the menu's (the UI never waits on the disk); the page says "Saving" meanwhile and the
 * result once the thread has handed it back (s_export_done, set last with release order). One at a time: EXPORT GHOST
 * is refused while one is on its way (s_export_open stays 1 until its result is taken). */
static char s_export_path[1040], s_export_said[64];
static int s_export_done, s_export_busy;
#if defined(_WIN32)
static DWORD WINAPI export_thread(LPVOID arg)
#else
static void *export_thread(void *arg)
#endif
{
    (void)arg;
    char why[120];
    if (app_card_ghost_export(s_export_file, s_export_path, why, sizeof why) != 0)
        snprintf(s_export_said, sizeof s_export_said, "Not exported. %s", why);
    else {
        const char *base = s_export_path + strlen(s_export_path);
        while (base > s_export_path && base[-1] != '/' && base[-1] != '\\')
            base--;
        snprintf(s_export_said, sizeof s_export_said, "Saved %s", base);
    }
    __atomic_store_n(&s_export_done, 1, __ATOMIC_RELEASE);
    return 0;
}
static void timeattack_export_frame(void)
{
    if (!s_export_open)
        return;
    if (s_export_busy) {                           /* (the copy on its thread: its result, once there) */
        if (!__atomic_load_n(&s_export_done, __ATOMIC_ACQUIRE))
            return;
        s_export_busy = 0, s_export_open = 0;
        mta_export_said(s_export_said);
        app_say("menu: EXPORT GHOST: %s to %s: %s", s_export_file, s_export_path, s_export_said);
        return;
    }
    int r = 1;
    if (s_export_test[0])
        snprintf(s_export_path, sizeof s_export_path, "%s", s_export_test), s_export_test[0] = 0;
    else
        r = app_dialog_take(s_export_path, sizeof s_export_path);
    if (r == 0)
        return;                                    /* (the dialog still open) */
    if (r < 0) {
        s_export_open = 0;
        return;                                    /* (closed with nothing) */
    }
    s_export_done = 0, s_export_said[0] = 0;
#if defined(_WIN32)
    HANDLE h = CreateThread(NULL, 256 * 1024, export_thread, NULL, 0, NULL);
    const int started = h != NULL;
    if (h)
        CloseHandle(h);
#else
    pthread_t t;
    const int started = pthread_create(&t, NULL, export_thread, NULL) == 0;
    if (started)
        pthread_detach(t);
#endif
    if (!started) {
        s_export_open = 0;
        mta_export_said("Not exported. The copy could not start.");
        return;
    }
    s_export_busy = 1;
    mta_export_said("Saving");
}

/* ---- the online pages (menu_online.h) over the lobby link (port/native/net/net_lobby.h, C++: these are its calls as
 * a host's, through this unit's functions as menu.c's pointers land here) ---- */
static int others_emblems(void);
static void online_get(menu_online_view *out)
{
    app_lobby_view(out);
    if (!others_emblems())
        for (int i = 0; i < out->nplayer; i++)
            if (!out->player[i].me)
                out->player[i].emblem = 0;
}
static int online_chat(int channel, uint32_t index, mo_chat_line *out) { return app_lobby_chat_line(channel, index, out); }
static int online_custom_lobby(int i, mo_custom_lobby *out) { return app_lobby_custom_lobby(i, out); }
static int online_rule(int list, int row, mo_rule_row *out) { return app_lobby_rule(list, row, out); }
static int online_preset(char *out, int bytes) { return app_lobby_preset(out, bytes); }
/* the racer kept in settings.json "racer" (the Garage's), as the lobby link takes it */
static int racer_machine(app_lobby_machine *m)
{
    app_core_build b;
    if (app_settings_racer_get(&b) < 0)
        return -1;
    memset(m, 0, sizeof *m);
    m->machine = b.machine, m->stock_colour = b.stock_colour, m->rgb = b.stock_rgb, m->setting = b.setting;
    m->custom = b.custom, m->pilot = b.pilot, m->trail = b.trail;
    for (int i = 0; i < 3; i++)
        m->part[i] = b.part[i], m->word[i] = b.word[i];
    return 0;
}
/* the racer's machine's emblems to the lobby link (net_lobby.h app_lobby_set_emblems): what the player's seat wears in
 * a race (menu_emblem_store.h emblem_racer_set), so the others see the same machine. Before the racer itself is told
 * (app_lobby_set_racer may send the machine choice at once) */
void app_lobby_racer_emblems(void)
{
    static emblem_set set;
    app_lobby_emblem_slot slots[EMBLEM_SLOTS];
    int n = 0;
    if (emblem_racer_set(&set))
        for (int i = 0; i < EMBLEM_SLOTS; i++) {
            const emblem_slot *s = &set.slot[i];
            if (!s->used)
                continue;
            slots[n].part = s->part, slots[n].tilt = s->tilt, slots[n].turn = s->turn, slots[n].flip = s->flip;
            slots[n].x = s->x, slots[n].y = s->y, slots[n].size = s->size, slots[n].pic = s->pic;
            n++;
        }
    app_lobby_set_emblems(slots, n);
}
static void online_act(int act, const char *arg)
{
    app_lobby_machine m;
    if (act == MO_ACT_RACER) {
        app_lobby_racer_emblems();
        if (racer_machine(&m) == 0)
            app_lobby_set_racer(&m);
        return;
    }
    if (act == MO_ACT_RACER_KEPT) {
        app_lobby_racer_emblems();
        if (racer_machine(&m) == 0)
            app_lobby_keep_racer(&m);
        return;
    }
    app_lobby_act(act, arg);
}
/* an emblem key's picture: one of a machine's four emblems' (the link holds the picture itself), else the single picture
 * a game from before sent with its seat (the lobby link's base64, menu_emblem.c's decode); the others' only with
 * Options' "Show other players' emblems" on, as in a race (online_get drops their keys) */
static int online_emblem(uint32_t key, uint8_t *pic)
{
    static char text[EMBLEM_TEXT + 1];
    if (app_lobby_emblem_pixels(key, pic))
        return 1;
    const int n = app_lobby_emblem(key, text, (int)sizeof text);
    return n > 0 && emblem_b64_decode(text, (size_t)n, pic) == 0;
}
/* Options' "Hide swear words" (on by default): the chat's lines masked as the launcher's ChatMask masks them */
static int online_mask(char *text, int bytes)
{
    int on = 1;
    if (app_settings_on()) {
        app_settings s;
        app_settings_get(&s);
        on = s.hide_swear_words;
    }
    if (on && text)
        app_chat_mask(text, bytes);
    return on;
}
static int others_emblems(void)
{
    if (!app_settings_on())
        return 1;
    app_settings s;
    app_settings_get(&s);
    return s.show_other_emblems;
}
/* the lobby's course behind the lobby's page: the course its vote chose once the draw shown lands on it (the owner,
 * 2026-11-15: the lobby shows the course about to be raced), else the machine choice's, through the player's own race:
 * menu_online.h menu_online_lobby_course, the one rule. Asked of the demo (app_step.c app_demo_switch_course: switched to
 * at once, the seamless switch when it can; the demo after a race of the lobby starts on it, app_direct.c) while the
 * player is in the lobby, once for each course, and only a course the native program runs. At every other moment
 * (render1-vk137; the owner, 2026-11-29: "before the course is drawn it could be anything") nothing is asked: the course
 * is the player's, the menu's D-pad and its picker as on the main page (a race running without the player included) */
extern int app_demo_switch_course;
extern int app_demo_course_next;   /* app_direct.c: the next demo race's course, -1 drawn (the picker's switch sets it) */
static void lobby_course(void)
{
    static int asked = -1;
    static menu_online_view v;
    if (!app_lobby_on())
        return;
    app_lobby_view(&v);
    if (!v.in_lobby) {                                     /* (out of the lobby: the demo's own courses again) */
        if (app_demo_switch_course >= 0)
            app_say("menu: out of the lobby: the demo draws its courses again");
        app_demo_switch_course = -1, asked = -1;
        return;
    }
    if (!menu_online_in_lobby())
        return;                                            /* (a race of the lobby: its course stays asked) */
    const int drawn = menu_online_drawn_course();
    const int course = menu_online_lobby_course();
    if (course < 0) {                                      /* (not drawn, or not the player's race: the player's course) */
        if (app_demo_switch_course >= 0)
            app_say("menu: the lobby holds no course now (%s): the menu's race is the player's again, the D-pad's course on",
                    v.stage == MO_RACING ? "its race runs without the player, or the player's is over" : "no course drawn yet");
        app_demo_switch_course = -1, asked = -1;
        return;
    }
    if (course == asked)
        return;
    asked = course;
    if (!sim_demo_attract_course_ready((uint32_t)course)) {
        app_say("menu: the lobby races course %d, which the native demo cannot run yet: the demo stays", course);
        return;
    }
    app_demo_switch_course = course;
    app_say("menu: the lobby %s course %d: the demo %s", drawn >= 0 ? "voted for" : "races", course,
            (uint32_t)course == sim_img_race(SIM_IMG_RACE_COURSE) ? "is on it" : "moves there");
}

/* The demo picker's choice (menu.h menu_demo_chosen; menu/README.md "The demo picker"): the course kept for every demo
 * race (app_direct.c app_demo_course_pick, 0 Shuffle: the title's draw) and, when it changed, the switch at once by the
 * seamless switch (app_step.c app_demo_switch_now: to the course picked, or to the draw's next for Shuffle); the track is
 * the menu's own (sim_demo_music_pick). Both kept in settings.json ("demoCourse", "demoMusic") */
extern uint32_t app_demo_course_pick;   /* app_direct.c */
extern int app_demo_switch_now;         /* app_step.c */
int app_menu_racing(void);              /* app_direct.c: a race from the menu or the lobby asked for or racing */
static void demo_chosen(uint32_t course, const char *music, int switch_now)
{
    app_demo_course_pick = course;
    if (switch_now && !app_menu_racing()) {
        app_demo_course_next = course ? (int)course : -1;
        app_demo_switch_now = 1;
    }
    const int kept = app_settings_on() ? app_settings_put_demo((int)course, music) : -1;
    app_say("menu: the demo picker: course %u%s, music %s%s%s", course, course ? "" : " (Shuffle)", music && music[0] ? music : "the course's own",
            switch_now ? "; the demo switches now" : "", kept == 0 ? "; kept in settings.json" : "");
}

/* EXIT chosen on the main page: the program closes as from the window's close button (WM_CLOSE: app_window_closed,
 * the end of the frame in app_main.c, the settings and the save written on the way out). A test never closes but by
 * its script: not a hidden run without one, nor a script's random clicks (?N) */
extern int app_window_closed;   /* app_window.c */
int app_window_shown(void);     /* app_window.c: the program's window shown (--show, not RECOMP_NO_SHOW) */
static void exit_ask(void)
{
    if (!menu_exit_take())
        return;
    /* a test's run: the program's own window never shown. Not Aurora's AURORA_HIDDEN_WINDOW: gfx_aurora.c sets it in
     * every run (Aurora's SDL window always stays hidden), and with it EXIT never closed for the player (2026-11-15) */
    const int hidden = !app_window_shown();
    app_say("menu: EXIT: the window %s, %s", hidden ? "hidden" : "shown",
            !app_menu_script ? "no script" : s_random_clicks ? "a script's random click" : "a script");
    if ((hidden && !app_menu_script) || (app_menu_script && s_random_clicks)) {
        app_say("menu: EXIT chosen in a test (%s): the program keeps running", s_random_clicks ? "a random click" : "hidden, no script");
        return;
    }
    app_say("menu: EXIT chosen: the program closes, as from the window's close button");
    app_window_closed = 1;
}

/* ---- driving the demo (menu/README.md "Driving the demo"): X on the main page hands seat 0 to the player's pad, START
 * gives it back (app_step.c writes the seat's records, app_direct.c gives the game the pad) ---- */
int app_step_demo_running(void);   /* app_step.c: the demo's race past its gate */
int app_menu_racing(void);         /* app_direct.c: a race from the menu or the lobby asked for or racing */
int app_gameopts_pad(void);        /* app_gameopts.c: no visit to the game's controller options under way */
int app_demo_switch_asked(void);   /* app_step.c: a course switch the player asked for, not made yet */
static int drive_ok(void) { return app_step_demo_running() && !sim_demo_ending() && !app_menu_racing() && app_gameopts_pad(); }
int app_menu_driving(void) { return s_on && menu_driving(); }
/* the flight from X has landed: the seat is the pad's from the next step (app_step.c), the CPU's until then */
int app_menu_drive_seated(void) { return s_on && menu_drive_seated(); }
/* driving through a load (menu.c): the seat the AI's while a course switch's scene load runs under the drive, to its hand-back at the build's whole */
int app_menu_drive_ai(void) { return s_on && menu_drive_ai(); }
uint32_t app_window_keys(void);   /* app_window.c: the window's menu keys (MENU_BTN_*) */
/* The race's sound effects while driving: the owner (2026-11-15) has them muted in the menu's demo until the player
 * drives; menu_race_sounds (menu.h, menu/README.md "The race's sounds under the menus") fades them in and out */
static void drive_sounds(int on)
{
    app_say("menu: driving %s: the race's sound effects %s", on ? "starts" : "ends", on ? "on" : "off");
    menu_race_sounds(on);
}
static void drive_frame(void)
{
    static int was, was_seated;
    const int now = app_menu_driving();
    if (now != was)
        drive_sounds(now);
    was = now;
    const int seated = app_menu_drive_seated();
    if (seated != was_seated) {
        extern uint64_t app_frame_number(void);
        app_say("menu: frame %llu: %s", (unsigned long long)app_frame_number(),
                seated ? "the drive's flight has landed on the race camera: the seat is the pad's from the next step"
                       : "the drive is over: the seat is the CPU's");
    }
    was_seated = seated;
}

/* ---- Solo -> PRACTICE (menu_practice.c; app_modes.h): the modes the page lists, and its START as a race from the
 * menu (app_direct.c app_race_ask) with the mode's match start, its CPUs and the rules it states; the practice's
 * rewind and save over it (the core's practice session: a mode's state is in the undo log with the race's) ---- */
static int modes_row(int i, menu_mode_row *out)
{
    app_mode_view v;
    if (!app_modes_get(i, &v))
        return 0;
    out->name = v.name, out->about = v.about, out->badge = v.badge, out->group = v.group, out->bad = v.bad, out->params = v.params;
    out->pack = v.pack ? app_balance_label(v.pack) : NULL;   /* its own stat pack, as shown ("GX Unleashed v5"); NULL: it races the main page's Stats */
    out->file = v.group == MENU_MODE_YOURS ? v.file : "";
    out->path = v.group == MENU_MODE_YOURS ? v.path : "", out->hash = v.hash;
    return 1;
}
static int modes_param(int i, int k, menu_mode_param *out)
{
    app_mode_param_view v;
    if (!app_modes_param(i, k, &v))
        return 0;
    memcpy(out->label, v.label, sizeof out->label), memcpy(out->value, v.value, sizeof out->value);
    memcpy(out->key, v.key, sizeof out->key);
    out->kind = v.kind, out->lo = v.lo, out->hi = v.hi;
    out->toggle = v.toggle, out->on = v.on, out->first = v.first, out->last = v.last;
    out->count = v.count, out->chosen = v.chosen;
    for (int c = 0; c < 6; c++)
        out->names[c] = v.names[c];
    return 1;
}
/* (app_modes.cpp is a host unit, Windows' convention on Windows; a call through a pointer is the program's own, SysV:
 * the hooks are these C functions, never app_modes_*'s addresses: README-windows.md "Calls") */
static int modes_count(void) { return app_modes_count(); }
static void modes_param_step(int i, int k, int end, int step) { app_modes_param_step(i, k, end, step); }
static void modes_param_amount(int i, int k, int end, float amount) { app_modes_param_amount(i, k, end, amount); }
static int modes_courses(int i, uint32_t *out, int max) { return app_modes_courses(i, out, max); }
static void modes_scan(void) { app_modes_scan(); }
static int modes_take_added(void) { return app_modes_take_added(); }
static void modes_hooks(void)
{
    menu_modes_count = modes_count, menu_modes_row = modes_row, menu_modes_param = modes_param;
    menu_modes_param_step = modes_param_step, menu_modes_param_amount = modes_param_amount, menu_modes_courses = modes_courses;
    menu_modes_scan = modes_scan, menu_modes_take_added = modes_take_added;
}
/* Presets (menu_presets.h "the presets' store and the pages' bodies"): the store (app_presets.h), Practice's bodies
 * (app_modes.h), a lobby's Default (net_lobby.h) */
_Static_assert(MENU_PRESETS_LOBBY == APP_PRESETS_LOBBY && MENU_PRESETS_PRACTICE == APP_PRESETS_PRACTICE &&
               MENU_PRESET_BODY_MAX == APP_PRESET_BODY_MAX && MPS_MAX - 1 == APP_PRESETS_MOST &&
               MPS_NAME_MAX == APP_PRESET_NAME_UNITS, "menu_presets.h and app_presets.h");
_Static_assert(MENU_OPT_ST_DISC == MENU_OPT_ST_KIND0 + APP_PATH_USER_KINDS, "menu.h's STORAGE rows: a row a user kind (app_paths.h)");
static void presets_scan(int page) { app_presets_scan(page); }
static uint32_t presets_rev(int page) { return app_presets_rev(page); }
static int presets_count(int page) { return app_presets_count(page); }
static int presets_get(int page, int i, menu_preset *out)
{
    app_preset_view v;
    if (!out || !app_presets_get(page, i, &v))
        return 0;
    snprintf(out->name, sizeof out->name, "%s", v.name);
    snprintf(out->mode, sizeof out->mode, "%s", v.mode);
    snprintf(out->mode_file, sizeof out->mode_file, "%s", v.mode_file);
    snprintf(out->mode_hash, sizeof out->mode_hash, "%s", v.mode_hash);
    out->body = v.body;
    return 1;
}
static int presets_save(int page, const char *name, const char *body) { return app_presets_save(page, name, body); }
static void presets_remove(int page, int i) { app_presets_remove(page, i); }
static int practice_preset(int mode, uint32_t course, char *out, int bytes) { return app_modes_preset(mode, course, out, bytes); }
static int practice_preset_default(uint32_t course, char *out, int bytes) { return app_modes_preset_default(course, out, bytes); }
static int practice_preset_apply(const char *body, int *mode, uint32_t *course) { return app_modes_preset_apply(body, mode, course); }
static int practice_preset_gone(const char *mode) { return app_modes_preset_gone(mode); }
static int online_preset_default(char *out, int bytes) { return app_lobby_preset_default(out, bytes); }
static void presets_hooks(void)
{
    menu_presets_scan = presets_scan, menu_presets_rev = presets_rev, menu_presets_count = presets_count;
    menu_presets_get = presets_get, menu_presets_save = presets_save, menu_presets_remove = presets_remove;
    menu_practice_preset = practice_preset, menu_practice_preset_default = practice_preset_default;
    menu_practice_preset_apply = practice_preset_apply, menu_practice_preset_gone = practice_preset_gone;
    if (app_lobby_on())
        menu_online_preset_default = online_preset_default;
}
/* The menu's race: what START asks for, and the same race prepared before START.
 * While a page that starts a race stands at rest (menu_race_peek, menu_practice_peek: the RACE page, the Practice page,
 * and the choices after a race with RETRY or NEXT COURSE under the cursor) its race is set up and loaded behind the
 * demo ahead of START (app_direct.c "A race prepared before START"): its rows unchanged for PRELOAD_SETTLE frames, the
 * race is prepared with its seeds drawn then; a row changed, a picker opened, another row hovered or the page left lets
 * it go, and the next rows at rest are prepared in turn. START then asks the race prepared when it is the one asked
 * (the cut comes at once), else lets it go and asks the race the usual way once it is gone. A practice's mode is read
 * when it is prepared (app_modes_race: the rows as they stand; the count menu_practice_peek gives moves on with every
 * change of one). APP_PRELOAD=0: nothing is prepared (START as before). */
typedef struct race_spec {
    uint32_t course, laps, level, seed;
    garage_build b;
    const char *stats;   /* the main page's Stats' pack (app_stats_json: the list's own text, or NULL the disc's) */
    char pack[48];       /* its name */
    int practice;       /* Practice's: its mode's place in the list and the rows' count */
    int mode;
    uint32_t rows;
} race_spec;
enum { PRELOAD_SETTLE = 21 };   /* frames (0.35 s) */
static struct {
    int state;          /* 0 none, 1 the page's race seen (its rows settling), 2 prepared, 3 not for these rows (refused,
                         * no second race possible, or let go for another race) */
    race_spec spec;
    uint32_t since;     /* the menu's frame the rows last changed */
    int go;             /* START came: the race is asked once it can be */
    race_spec go_spec;
} s_pre;
static uint32_t race_seed(void)
{
    /* the seeds from the host clock, as a lobby draws them (APP_RACE_SEED=N for tests) */
    const char *fixed = getenv("APP_RACE_SEED");
    return fixed ? (uint32_t)strtoul(fixed, NULL, 0) : (uint32_t)time(NULL) ^ (uint32_t)(now_s() * 1e6);
}
static void race_spec_now(uint32_t course, const garage_build *b, race_spec *out)
{
    memset(out, 0, sizeof *out);
    out->course = course, out->b = *b;
    out->stats = app_stats_json();
    snprintf(out->pack, sizeof out->pack, "%s", app_stats_name());
    /* the RACE page's laps and CPU level (APP_RACE_LAPS=N, tests: the laps over the page's) */
    menu_race_rules(&out->laps, &out->level);
    const char *test_laps = getenv("APP_RACE_LAPS");
    if (test_laps)
        out->laps = (uint32_t)strtoul(test_laps, NULL, 0);
}
/* Practice's: the mode on the course, the machine the Garage's build (begun at Solo -> PRACTICE), as RACE's; its laps,
 * CPUs and rules are the mode's, read when the race is started */
static void practice_spec_now(int mode, uint32_t course, uint32_t rows, race_spec *out)
{
    memset(out, 0, sizeof *out);
    out->practice = 1, out->mode = mode, out->rows = rows, out->course = course;
    out->stats = app_stats_json();   /* (the pack a mode follows when its file states none: read at the start, by its name) */
    snprintf(out->pack, sizeof out->pack, "%s", app_stats_name());
    garage_get(&out->b);
}
static int race_spec_same(const race_spec *x, const race_spec *y)
{
    return x->practice == y->practice && x->mode == y->mode && x->rows == y->rows && x->course == y->course &&
           x->laps == y->laps && x->level == y->level && x->stats == y->stats && !memcmp(&x->b, &y->b, sizeof x->b);
}
static int race_start(const race_spec *r, int wait)
{
    char seat[420];
    garage_race_seat(&r->b, seat, sizeof seat);
    /* the 29 CPUs: the machines 0..40 in the game's order, the player's own left out (a custom's pilot's machine) */
    uint32_t cpu[29];
    const int mine = r->b.custom ? r->b.pilot : r->b.machine;
    for (int m = 0, k = 0; m <= 40 && k < 29; m++)
        if (m != mine)
            cpu[k++] = (uint32_t)m;
    if (r->practice) {
        static app_mode_race mr;   /* (its match start is big: not on the stack) */
        if (app_modes_race(r->mode, r->course, r->pack, &mr) != 0) {
            if (!wait)
                app_say("menu: Practice: the mode cannot start: %s", mr.why);
            return -2;
        }
        const char *test_laps = getenv("APP_RACE_LAPS");
        if (test_laps)
            mr.laps = (uint32_t)strtoul(test_laps, NULL, 0);
        app_say("menu: Practice: %s on course %u: %u laps, %u CPUs at level %u, stats %s%s%s", mr.name, r->course, mr.laps,
                mr.cpus, mr.cpu_level, mr.pack, mr.mode_json[0] ? "" : " (no mode: the RACE page's race)",
                wait ? " (prepared before START)" : "");
        const int asked = wait ? app_race_prepare(r->course, seat, cpu, mr.laps, mr.cpu_level, r->seed, &mr, mr.stats_json)
                               : app_race_ask(r->course, seat, cpu, mr.laps, mr.cpu_level, r->seed, &mr, mr.stats_json);
        if (asked == 0)
            snprintf(s_race_pack, sizeof s_race_pack, "%s", mr.pack);   /* (the pause menu's STATS line) */
        return asked;
    }
    const int asked = wait ? app_race_prepare(r->course, seat, cpu, r->laps, r->level, r->seed, NULL, r->stats)
                           : app_race_ask(r->course, seat, cpu, r->laps, r->level, r->seed, NULL, r->stats);
    if (asked == 0) {
        snprintf(s_race_pack, sizeof s_race_pack, "%s", r->pack);
        app_say("menu: RACE: course %u, %u laps, CPUs at level %u, stats %s%s", r->course, r->laps, r->level, r->pack,
                wait ? " (prepared before START)" : "");
    }
    return asked;
}
static int preload_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("APP_PRELOAD");
        on = !(e && e[0] == '0');
    }
    return on;
}
static void race_ask(void)
{
    uint32_t course, rows;
    int mode;
    garage_build b;
    if (menu_race_take(&course, &b)) {
        race_spec_now(course, &b, &s_pre.go_spec);
        s_pre.go = 1;
    } else if (menu_practice_take(&mode, &course)) {
        /* (the rows' count: the prepared race's when it is this mode on this course, as nothing changed a row since
         * its peek without letting it go; else none, and the race is asked the usual way) */
        practice_spec_now(mode, course, s_pre.spec.practice ? s_pre.spec.rows : 0, &s_pre.go_spec);
        s_pre.go = 1;
    }
    const int stands = app_race_prepared();   /* 0 none, 1 a prepared race stands, 2 it is being let go */
    if (s_pre.go) {
        if (stands == 1 && s_pre.state == 2 && race_spec_same(&s_pre.spec, &s_pre.go_spec)) {
            app_race_go();
        } else if (stands == 1) {
            app_race_unprepare();   /* (another race than the page's: let go, the page's asked once it is gone) */
            return;
        } else if (stands == 2) {
            return;
        } else {
            s_pre.go_spec.seed = race_seed();
            const int r = race_start(&s_pre.go_spec, 0);
            if (r == -1)
                app_say("menu: the race cannot be asked for now (no --bundle, or a race already asked)");
        }
        s_pre.go = 0, s_pre.state = 0;
        return;
    }
    if (!preload_on())
        return;
    race_spec now;
    if (menu_race_peek(&course, &b))
        race_spec_now(course, &b, &now);
    else if (menu_practice_peek(&mode, &course, &rows))
        practice_spec_now(mode, course, rows, &now);
    else {
        if (stands == 1)
            app_race_unprepare();
        s_pre.state = 0;
        return;
    }
    if (s_pre.state == 0 || !race_spec_same(&now, &s_pre.spec)) {
        if (stands == 1)
            app_race_unprepare();
        s_pre.spec = now, s_pre.state = 1, s_pre.since = s_frame;
    } else if (s_pre.state == 1 && stands == 0 && s_frame - s_pre.since >= PRELOAD_SETTLE) {
        s_pre.spec.seed = race_seed();
        s_pre.state = race_start(&s_pre.spec, 1) == 0 ? 2 : 3;
    } else if (s_pre.state == 2 && stands == 0) {
        s_pre.state = 3;   /* (refused by the core, or let go for the lobby's race: not prepared again for these rows) */
    }
}

/* ---- Options (menu.h MENU_OPT_*; app/OPTIONS.md the inventory): the rows over the player's settings (app_core.h
 * app_settings, settings.json in the launcher's form) and the four ports (app_input.h), the launcher's words
 * (SettingsView.axaml, SettingsViewModel.cs's choices). At once: the picture's rows (apply_now: app_settings_picture and
 * Aurora's gfx_aurora_settings; Anti-aliasing once its pipelines are compiled, Ray tracing once the course's ray scene and
 * its pipelines are made in the background, off at once), Motion Blur and its shutter, Show frame rate, Show inputs, the three volumes, Reduced motion,
 * Follow the game's progression, every port's row, Lobby sounds volume and Silent notices (read at each tone). With the next
 * start: Server and its address (app_main.c official_lobby). With the next race: Rumble, the racer name, other racers' sounds, the
 * recording rows. ---- */
void app_sound_set_volume(int volume);
void app_sound_set_mix(int music, int effects);
/* SOUND's three sliders: Master Volume (the launcher's "gameVolume": the stream's gain), Music Volume and Sound Effects
 * Volume (app_sound.c app_sound_set_mix: the music's voices and the host's players, every other voice), at once */
static int volume_item(int item)
{
    return item == MENU_OPT_VOLUME || item == MENU_OPT_MUSIC_VOLUME || item == MENU_OPT_EFFECTS_VOLUME;
}
static int *volume_of(app_settings *s, int item)
{
    return item == MENU_OPT_MUSIC_VOLUME ? &s->music_volume : item == MENU_OPT_EFFECTS_VOLUME ? &s->effects_volume : &s->volume;
}
static void volume_apply(const app_settings *s)
{
    app_sound_set_volume(s->volume);
    app_sound_set_mix(s->music_volume, s->effects_volume);
}
/* the game's own controller menu (gameopts: fze.option.rel), set by its module when it is there: the CONTROLLER page's
 * "Set up in the game" row (hidden while NULL). The game's menu sets every port itself (its Calibration and Customize
 * ask for the port), so the port shown is not passed on. */
static void game_controller(int port)
{
    int app_gameopts_ask(void);
    (void)port;
    if (app_gameopts_ask() != 0)
        app_say("menu: the game's controller options cannot open now (a race asked for, or the demo not running)");
}
void (*app_options_game_controller)(int port) = game_controller;
static const char *const s_control_keys[MENU_OPT_CONTROLS] = {
    "Buttons/A", "Buttons/B", "Buttons/X", "Buttons/Y", "Buttons/Z", "Buttons/Start", "Triggers/L", "Triggers/R",
    "Main Stick/Up", "Main Stick/Down", "Main Stick/Left", "Main Stick/Right", "C-Stick/Up", "C-Stick/Down",
    "C-Stick/Left", "C-Stick/Right", "D-Pad/Up", "D-Pad/Down", "D-Pad/Left", "D-Pad/Right"};
static int s_cap_port = -1, s_cap_control = -1;   /* the control being captured (one at a time) */

/* GAME's Import save (owner 2026-11-13: "import a GCI containing a save file"): the system's file dialog (app_dialog.cpp,
 * a .gci filter), its answer taken at the menu's frame and handed to menu_progress.c, which checks the file as the game's
 * own load does and takes it over as the player's progression; the row's line says what came of it. Only a player's
 * press opens the dialog (it takes the focus): PROGRESS_TEST_BROWSE=FILE answers FILE instead (tests), and a hidden
 * run without it opens nothing. */
int app_dialog_open(int folder, const char *start);   /* app_dialog.cpp */
int app_dialog_take(char *out, size_t n);
static int s_import_open;
static const char *s_import_test;
static char s_import_said[256];
static void import_save_ask(void)
{
    if (s_import_open)
        return;
    const char *t = getenv("PROGRESS_TEST_BROWSE");
    if (t && *t)
        s_import_test = t, s_import_open = 1;
    else if (!app_window_shown())
        app_say("menu: Import save: no dialog in a hidden run");
    else if (app_dialog_open(3, NULL) == 0)
        s_import_open = 1;
    else
        snprintf(s_import_said, sizeof s_import_said, "This system has no file dialog.");
}
static void import_save_frame(void)
{
    if (!s_import_open)
        return;
    char path[1040];
    int r = 1;
    if (s_import_test)
        snprintf(path, sizeof path, "%s", s_import_test), s_import_test = NULL;
    else
        r = app_dialog_take(path, sizeof path);
    if (r == 0)
        return;                                    /* (the dialog still open) */
    s_import_open = 0;
    if (r < 0)
        return;                                    /* (closed with nothing: the line as it was) */
    char why[200];
    if (progress_import(path, why, sizeof why) != 0)
        snprintf(s_import_said, sizeof s_import_said, "Not imported. %s", why);
    else
        snprintf(s_import_said, sizeof s_import_said, "Save imported: %u tickets.", (unsigned)progress_tickets());
    app_say("menu: Import save: %s: %s", path, s_import_said);
}

/* Options' Monitor: the screens as the window's code lists them (app_window.c), read once, at the first look (asking
 * Windows each frame would cost the menu its frames; a screen plugged in later shows at the next start) */
int app_window_displays(int *number, char (*words)[48], int max);
static int s_ndisplay = -1, s_display_number[8];
static char s_display_words[8][48];
static int display_at(int number)
{
    if (s_ndisplay < 0)
        s_ndisplay = app_window_displays(s_display_number, s_display_words, 8);
    for (int i = 0; i < s_ndisplay; i++)
        if (s_display_number[i] == number)
            return i;
    return 0;   /* (a screen no longer there: the window opens on the main one) */
}
static void choice(menu_opt_look *o, int chosen, int count, const char *const *names)
{
    o->kind = MENU_OPT_CHOICE, o->count = count, o->chosen = chosen;
    for (int i = 0; i < count && i < 6; i++)
        o->names[i] = names[i];
    o->first = chosen <= 0, o->last = chosen >= count - 1;
    if (chosen >= 0 && chosen < count)
        snprintf(o->value, sizeof o->value, "%s", names[chosen]);
}
/* Spatial audio's value (APP_SPATIAL_*; one off the list reads as the default) */
static int spatial_now(const app_settings *s)
{
    return s->spatial_audio < 0 || s->spatial_audio >= APP_SPATIAL_VALUES ? APP_SPATIAL_AUDIO_DEFAULT : s->spatial_audio;
}
static void toggle(menu_opt_look *o, int on)
{
    o->kind = MENU_OPT_TOGGLE, o->on = on != 0;
    snprintf(o->value, sizeof o->value, "%s", on ? "On" : "Off");
}
static int index_of(const int *list, int n, int v)
{
    for (int i = 0; i < n; i++)
        if (list[i] == v)
            return i;
    return -1;
}
static const int k_shutters[GFX_MOTION_BLUR_SHUTTER_COUNT] = GFX_MOTION_BLUR_SHUTTERS;
/* Motion Blur Shutter's place in its list (its bar), the default's for any other */
static int shutter_index(int ms)
{
    const int i = index_of(k_shutters, GFX_MOTION_BLUR_SHUTTER_COUNT, ms);
    return i >= 0 ? i : index_of(k_shutters, GFX_MOTION_BLUR_SHUTTER_COUNT, GFX_MOTION_BLUR_SHUTTER_DEFAULT);
}
static const int k_hfr[] = {0, 120, 240}, k_edges[] = {1, 4}, k_tex[] = {1, 4, 8, 16};
/* Options' Resolution (owner 2026-11-23: "as other PC games"): the screen's own display modes (app_window.c / app_window_sdl.c
 * app_window_modes, largest first). Windowed: the window's client area, one of them (app_window_set_client_size; the window
 * keeps its place in settings.json as any of Windowed's). Borderless: the screen's size, locked. Exclusive fullscreen is not
 * built (render1 plan: report only). No window (a hidden run): no row. */
#define RES_MODES 48
int app_window_modes(int (*out)[2], int max, int windowed);
int app_window_set_client_size(int w, int h);
int app_window_windowed(void);
extern int app_window_width, app_window_height;
/* the mode of `w` x `h` in the list (-1 none: a size the player dragged the window to) */
static int res_at(int (*m)[2], int n, int w, int h)
{
    for (int i = 0; i < n; i++)
        if (m[i][0] == w && m[i][1] == h)
            return i;
    return -1;
}
/* the next mode up (step > 0: more pixels) or down from w x h; -1 none */
static int res_next(int (*m)[2], int n, int w, int h, int step)
{
    const long long now = (long long)w * h;
    int best = -1;
    for (int i = 0; i < n; i++) {   /* (largest first: up takes the last one above, down the first one below) */
        const long long px = (long long)m[i][0] * m[i][1];
        if (step > 0 && px > now)
            best = i;
        if (step < 0 && px < now && best < 0)
            best = i;
    }
    return best;
}
/* Options' Render scale: 50 to 100 percent in steps of 5 (app_core.cpp RenderScaleOf: 100 when out of range) */
static int render_scale_of(const app_settings *s) { return s->render_scale < 50 || s->render_scale > 100 ? 100 : s->render_scale / 5 * 5; }
/* Aspect ratio's values in the row's order: the game's 16:9 (widescreen 1), true widescreen (2), 4:3 (0) */
static const int k_aspect[] = {1, 2, 0};
static const int k_kinds[] = {APP_PORT_NONE, APP_PORT_CONTROLLER, APP_PORT_ADAPTER};
static int device_index(int port)
{
    const char *d = app_input_port_device(port);
    char id[160];
    for (int i = 0; app_input_offered_device(i, id, sizeof id, NULL, 0, NULL, NULL); i++)
        if (d && !strcmp(id, d))
            return i;
    return -1;
}
static int device_count(void)
{
    int n = 0;
    while (app_input_offered_device(n, NULL, 0, NULL, 0, NULL, NULL))
        n++;
    return n;
}
static int clampi(int v, int lo, int hi);
/* a port's own settings (app_input_tune) as Options' items: which, and each slider's range (its steps of 5) */
static int tune_of_item(int item, int *lo, int *hi)
{
    *lo = 0, *hi = 0;
    switch (item) {
    case MENU_OPT_STICK_DEAD_ZONE: *hi = 50; return APP_TUNE_INNER;
    case MENU_OPT_CSTICK_DEAD_ZONE: *hi = 50; return APP_TUNE_CSTICK_INNER;
    case MENU_OPT_STICK_OUTER: *lo = 50, *hi = 100; return APP_TUNE_OUTER;
    case MENU_OPT_STICK_CURVE: return APP_TUNE_CURVE;
    case MENU_OPT_SLIDE_AT: *lo = 5, *hi = 100; return APP_TUNE_SLIDE_AT;
    case MENU_OPT_ACCEL_CURVE: return APP_TUNE_ACCEL_CURVE;
    case MENU_OPT_PORT_RUMBLE: return APP_TUNE_RUMBLE;
    case MENU_OPT_RUMBLE_STRENGTH: *lo = 10, *hi = 100; return APP_TUNE_RUMBLE_STRENGTH;
    default: return -1;
    }
}
static int tune_look(int item, int port, menu_opt_look *o)
{
    int lo, hi;
    const int t = tune_of_item(item, &lo, &hi);
    const int v = app_input_tune(port, t);
    if (v < 0)
        return 1;
    static const char *const curves[] = {"Linear", "Smooth", "Sharp"};
    if (t == APP_TUNE_CURVE || t == APP_TUNE_ACCEL_CURVE)
        choice(o, v, 3, curves);
    else if (t == APP_TUNE_RUMBLE)
        toggle(o, v);
    else {
        o->kind = MENU_OPT_SLIDER, o->amount = (float)(v - lo) / (float)(hi - lo);
        snprintf(o->value, sizeof o->value, "%d%%", v);
    }
    return 0;
}
static void tune_step(int item, int port, int step)
{
    int lo, hi;
    const int t = tune_of_item(item, &lo, &hi);
    const int v = app_input_tune(port, t);
    if (v < 0)
        return;
    int to;
    if (t == APP_TUNE_CURVE || t == APP_TUNE_ACCEL_CURVE)
        to = step == 0 ? (v + 1) % 3 : clampi(v + step, 0, 2);
    else if (t == APP_TUNE_RUMBLE)
        to = step == 0 ? !v : step > 0;
    else
        to = clampi(step == 0 ? v : (v + 5 * step) / 5 * 5, lo, hi);
    if (to != v && app_input_set_tune(port, t, to) != 0)
        app_say("menu: port %d's setting not written", port + 1);
}
static int port_look(int item, int port, menu_opt_look *o)
{
    const int kind = app_input_port_setting(port);
    const int ctl = kind == APP_PORT_CONTROLLER, adapter = kind == APP_PORT_ADAPTER;
    if (item == MENU_OPT_PORT_INPUT) {
        static const char *const names[] = {"Off", "Controller", "GameCube adapter"};
        choice(o, index_of(k_kinds, 3, kind), 3, names);
        if (o->chosen < 0)
            snprintf(o->value, sizeof o->value, "Other");
        if (adapter) {   /* the adapter's state (the launcher's AdapterText) and the owner's rule: the game's own settings */
            char t[96] = "", v[160] = "";
            const int r = app_input_adapter_line(port, t, sizeof t, v, sizeof v);
            /* the adapter's state in a player's words (the launcher's AdapterText; its detail only when it helps) */
            const char *say = "GameCube adapter not found.";
            char ready[96];
            if (r > 0) {
                snprintf(ready, sizeof ready, "Adapter ready. %s.", v);
                say = ready;
            } else if (!strncmp(t, "Looking", 7))
                say = "Looking for the GameCube adapter...";
            else if (!strncmp(t, "No driver", 9))
                say = "The GameCube adapter needs the WinUSB driver (Zadig installs it).";
            else if (!strncmp(t, "In use", 6))
                say = "The GameCube adapter is in use by another program.";
            else if (!strncmp(t, "No GameCube adapter", 19))
                say = "GameCube adapter not found. A Wii U adapter's switch goes to Wii U.";
            snprintf(o->line, sizeof o->line, "%s GameCube controllers use the game's own controller settings.", say);
        } else if (ctl)
            snprintf(o->line, sizeof o->line, "A pad or the keyboard, set up here. A GameCube controller goes on a GameCube adapter port.");
        else
            snprintf(o->line, sizeof o->line, "Nothing on this port.");
        return 0;
    }
    if (item == MENU_OPT_GAME_CONTROLLER) {
        if (!app_options_game_controller || kind == APP_PORT_NONE)
            return 1;
        o->kind = MENU_OPT_ACTION;
        return 0;
    }
    if (item == MENU_OPT_RUMBLE_TEST) {
        if (!app_input_can_rumble(port))
            return 1;
        o->kind = MENU_OPT_ACTION;
        return 0;
    }
    {
        int lo, hi;
        if (tune_of_item(item, &lo, &hi) >= 0)
            return tune_look(item, port, o);
    }
    if (item == MENU_OPT_TUNE_RESET) {
        if (app_input_tune(port, APP_TUNE_RUMBLE) < 0 && app_input_tune(port, APP_TUNE_INNER) < 0)
            return 1;
        o->kind = MENU_OPT_ACTION;
        return 0;
    }
    if (!ctl)
        return 1;        /* (no mapping of ours on an adapter's port: the game reads the controller 1:1) */
    if (item == MENU_OPT_PORT_DEVICE) {
        char label[128];
        o->kind = MENU_OPT_CHOICE, o->count = 0;
        const int i = device_index(port), n = device_count();
        o->first = i <= 0, o->last = i < 0 || i >= n - 1;
        app_input_port_device_label(port, label, sizeof label);
        snprintf(o->value, sizeof o->value, "%s", label[0] ? label : "None");
        const char *lay = app_input_port_layout(port);
        if (lay && lay[0])
            snprintf(o->line, sizeof o->line, "%s.", lay);
        return 0;
    }
    if (item >= MENU_OPT_CONTROL0 && item < MENU_OPT_CONTROL0 + MENU_OPT_CONTROLS) {
        const int c = item - MENU_OPT_CONTROL0;
        o->kind = MENU_OPT_ACTION;
        o->busy = s_cap_port == port && s_cap_control == c;
        if (o->busy)
            snprintf(o->value, sizeof o->value, "Press an input...");
        else {
            app_input_control_text(port, s_control_keys[c], o->value, sizeof o->value);
            if (!o->value[0])
                snprintf(o->value, sizeof o->value, "Not set");
        }
        const char *d = app_input_port_device(port);
        snprintf(o->line, sizeof o->line, "%s", o->busy ? "Press the input for it. Nothing for 5 seconds, or Esc: kept as it was."
                                                 : d && d[0] ? "A, then the input for it." : "Choose a device first.");
        return 0;
    }
    if (item == MENU_OPT_PORT_RESET) {
        o->kind = MENU_OPT_ACTION;
        const char *lay = app_input_port_layout(port);
        snprintf(o->value, sizeof o->value, "%s", lay ? lay : "");
        return 0;
    }
    return 1;
}
/* ONLINE's Server (the launcher's Server box, Launcher.Core ServerChoice.cs, as a choice): Official (no "server", no
 * "noServer"), Custom (a "server" of the player's: the Server address row), None ("noServer"). Custom chosen with no
 * address yet changes nothing in the file until an address is typed (s_server_custom: the row shows Custom meanwhile);
 * the last address of the run is kept for a return to Custom (s_server_kept). Read at the start (app_main.c
 * official_lobby): a change applies from the next start, never to a running link. */
static int s_server_custom;          /* Custom chosen, no address set yet */
static char s_server_kept[520];      /* the player's last address this run ("" none) */
static int s_server_refused;         /* the last address typed was no ws:// or wss:// address (the row's line says so) */
enum { SERVER_OFFICIAL, SERVER_CUSTOM, SERVER_NONE };
static int server_mode(const app_settings *s)
{
    if (s->server[0])
        return SERVER_CUSTOM;
    if (s_server_custom)
        return SERVER_CUSTOM;
    return s->no_server ? SERVER_NONE : SERVER_OFFICIAL;
}
/* the Server row stepped to `mode`: the settings' "server" and "noServer" as the launcher's buttons set them; 1 changed */
static int server_set(app_settings *s, int mode)
{
    const app_settings was = *s;
    if (s->server[0])
        snprintf(s_server_kept, sizeof s_server_kept, "%s", s->server);
    s_server_custom = 0, s_server_refused = 0;
    if (mode == SERVER_CUSTOM) {
        if (s_server_kept[0])
            snprintf(s->server, sizeof s->server, "%s", s_server_kept), s->no_server = 0;
        else
            s_server_custom = 1;   /* (nothing to set until an address is typed: the file keeps what it has) */
    } else
        s->server[0] = 0, s->no_server = mode == SERVER_NONE;
    return strcmp(was.server, s->server) != 0 || was.no_server != s->no_server;
}
/* CRT simulation wanted or running (gfx.h gfx_aurora_crt): HDR and VRR are set aside meanwhile, their rows say so */
static int crt_wanted(void)
{
    gfx_crt c;
    return gfx_aurora_crt(&c) && c.state >= 1;
}
static int option_look(int item, int port, menu_opt_look *o)
{
    if (item >= MENU_OPT_PORT_INPUT && item <= MENU_OPT_PORT_RESET)
        return port_look(item, port, o);
    if (!app_settings_on())
        return 1;        /* (no --data: nothing to keep a setting in) */
    app_settings s;
    app_settings_get(&s);
    static const char *const off_on[] = {"Off", "On"};
    switch (item) {
    case MENU_OPT_WIDESCREEN: {   /* Aspect ratio: shown in k_aspect's order over the stored widescreen (0 4:3, 1 the game's 16:9, 2 true) */
        static const char *const n[] = {"16:9", "16:9 (whole picture)", "4:3"};
        const int i = index_of(k_aspect, 3, s.widescreen);
        choice(o, i < 0 ? 0 : i, 3, n);
        break;
    }
    case MENU_OPT_DISPLAY_MODE: {   /* (app_window.c: switched at once; Alt+Enter flips it too, the row follows) */
        static const char *const n[] = {"Borderless", "Windowed"};
        choice(o, s.window_mode != 0, 2, n);
        break;
    }
    case MENU_OPT_VERTICAL_SYNC: choice(o, s.vertical_sync != 0, 2, off_on); break;
    case MENU_OPT_HIGH_REFRESH: {
        static const char *const n[] = {"Off", "Up to 120", "Up to 240"};
        const int i = index_of(k_hfr, 3, (int)s.high_refresh);
        choice(o, i < 0 ? 2 : i, 3, n);
        /* (gfx.h gfx_aurora_vrr: what VRR makes of it, said while it does. VRR's rule: at the screen's full refresh (240 on 240 Hz)
         * as with VRR off; under it, VRR, at most its cap: 180 on 200 Hz. CRT simulation is the other choice: option_step turns it
         * Off when this goes on, and it sets this Off) */
        gfx_vrr v;
        gfx_crt c;
        o->line[0] = 0;
        if (s.crt && s.high_refresh == 0 && !s.window_mode && gfx_aurora_crt(&c) && c.state >= 0)   /* (said only where it can run: its row not greyed) */
            snprintf(o->line, sizeof o->line, "Off while CRT simulation is on. Choosing Up to 120 or Up to 240 turns CRT simulation Off.");
        else if (gfx_aurora_vrr(&v) && s.high_refresh != 0) {
            if (v.vrr == GFX_VRR_AT_TOP)
                snprintf(o->line, sizeof o->line, "With VRR on: this screen's full %.0f a second, as with VRR off. VRR is used only below a screen's full rate.",
                         (double)v.max_hz);
            else if (v.vrr == 1 && v.cap_hz > 0 && v.cap_hz < (float)s.high_refresh) {
                const int most = (int)(v.cap_hz / 59.94f) * 60;
                if (most > 60)
                    snprintf(o->line, sizeof o->line, "With VRR on: up to %d on this %.0f Hz screen, and the screen refreshes with each picture.", most,
                             (double)v.max_hz);
                else
                    snprintf(o->line, sizeof o->line, "With VRR on, this screen's range has no room for pictures between.");
            }
        }
        break;
    }
    case MENU_OPT_VRR: {   /* gfx.h gfx_aurora_vrr: the setting as kept, greyed with the reason where the screen has none */
        gfx_vrr v;
        const int why = gfx_aurora_vrr(&v) ? v.vrr : -100;
        /* (Windowed: Aurora is not asked for it, app_core.cpp app_settings_picture; a screen with none says that first) */
        const int windowed = s.window_mode && why != GFX_VRR_NO_RANGE && why != GFX_VRR_NO_TEARING && why != -100;
        toggle(o, s.vrr && why >= 0 && !windowed);
        o->off = why < 0 || windowed;
        o->line[0] = 0;   /* (the row's own line unless one below) */
        if (windowed)
            snprintf(o->line, sizeof o->line, "Only in Borderless display mode: VRR needs the game over the whole screen.");
        else if (why == GFX_VRR_NO_RANGE)
            snprintf(o->line, sizeof o->line, "This screen reports no VRR (G-Sync / FreeSync).");
        else if (why == GFX_VRR_NO_TEARING)
            snprintf(o->line, sizeof o->line, "Windows or the graphics driver does not allow VRR here.");
        else if (why == GFX_VRR_NOT_WHOLE)
            snprintf(o->line, sizeof o->line, "VRR needs the picture over the whole screen.");
        else if (why < 0)
            snprintf(o->line, sizeof o->line, "VRR is not available here.");
        else if (s.vrr && s.crt && crt_wanted())
            snprintf(o->line, sizeof o->line, "Off while CRT simulation runs: it needs the screen's own fixed refresh. On again when it stops.");
        else if (s.vrr && why == GFX_VRR_AT_TOP)
            snprintf(o->line, sizeof o->line, "On. High refresh fills this screen's full %.0f Hz, so it runs as with VRR off. VRR is used below that: "
                     "High refresh Off or Up to 120.", (double)v.max_hz);
        else if (s.vrr && v.active == 0)
            snprintf(o->line, sizeof o->line, "On, but the screen is not following. Turn on G-SYNC or FreeSync in the graphics driver's settings and on the monitor.");
        else if (s.vrr && v.active == 1)
            snprintf(o->line, sizeof o->line, "Active: the screen follows the game. This screen's range is %.0f to %.0f Hz.", (double)v.min_hz, (double)v.max_hz);
        else if (s.vrr)
            snprintf(o->line, sizeof o->line, "On. This screen's range is %.0f to %.0f Hz. Windows cannot say whether the driver's G-SYNC or FreeSync is on: checking.",
                     (double)v.min_hz, (double)v.max_hz);
        break;
    }
    case MENU_OPT_CRT: {   /* gfx.h gfx_aurora_crt: the setting as kept, greyed with the reason where the screen cannot run it */
        gfx_crt c;
        const int state = gfx_aurora_crt(&c) ? c.state : -100;
        const int can = state >= 0 || state == GFX_CRT_HIGH_REFRESH;   /* (High refresh on: turning it on sets High refresh Off) */
        /* (Windowed: Aurora is not asked for it, app_core.cpp app_settings_picture; the setting kept for Borderless) */
        const int windowed = s.window_mode && can;
        toggle(o, s.crt && can && !windowed);
        o->off = !can || windowed;
        o->line[0] = 0;   /* (the row's own line unless one below) */
        if (windowed)
            snprintf(o->line, sizeof o->line, "Only in Borderless display mode: it needs the whole screen at its own refresh rate.");
        else if (state == GFX_CRT_LOW_REFRESH)
            snprintf(o->line, sizeof o->line, "Needs a screen of 120 Hz or more. This one refreshes at %.0f Hz.", (double)c.screen_hz);
        else if (!can)
            snprintf(o->line, sizeof o->line, "CRT simulation is not available here.");
        else if (!s.crt && s.high_refresh != 0)
            snprintf(o->line, sizeof o->line, "Turning this on sets High refresh to Off: it shows the game's own 60 pictures a second.");
        else if (s.crt && state == 1)
            snprintf(o->line, sizeof o->line, "Turning on. High refresh is Off with it.");
        else if (s.crt && state == 2 && c.hdr == 2)
            snprintf(o->line, sizeof o->line, "On, in SDR: the HDR scan could not keep up with every refresh here, so HDR is set aside while it runs.");
        else if (s.crt && state == 2 && c.hdr == 1)
            snprintf(o->line, sizeof o->line, "On in HDR: each picture scanned over %.2f refreshes of this %.0f Hz screen, up to its peak, as bright "
                     "as without it. VRR is set aside meanwhile. A screen with local dimming may still react to the scan.",
                     (double)c.frames_per_hz, (double)c.screen_hz);
        else if (s.crt && state == 2 && gfx_aurora_hdr() >= 0)
            /* (Windows's HDR on for the screen but the game's HDR off: the screen itself stays in HDR mode, and the SDR scan is dimmer
             * and may band; the game's HDR gives the scan the screen's headroom) */
            snprintf(o->line, sizeof o->line, "On, in SDR on an HDR screen: turn on HDR (above) for the full brightness, or Windows's HDR off.");
        else if (s.crt && state == 2)
            snprintf(o->line, sizeof o->line, "On: each picture scanned over %.2f refreshes of this %.0f Hz screen. VRR is set aside meanwhile.",
                     (double)c.frames_per_hz, (double)c.screen_hz);
        break;
    }
    case MENU_OPT_SHOW_FRAME_RATE: toggle(o, s.show_frame_rate); break;
    case MENU_OPT_RESOLUTION: {
        if (app_window_width <= 0 || app_window_height <= 0) {
            o->kind = MENU_OPT_HIDE;
            break;
        }
        o->kind = MENU_OPT_CHOICE;
        snprintf(o->value, sizeof o->value, "%d x %d", app_window_width, app_window_height);
        if (!app_window_windowed()) {
            o->off = 1, o->first = o->last = 1;
            snprintf(o->line, sizeof o->line, "Borderless uses the screen's own resolution. Windowed (Display mode) has the others.");
            break;
        }
        int m[RES_MODES][2];
        const int n = app_window_modes(m, RES_MODES, 1);
        o->first = res_next(m, n, app_window_width, app_window_height, -1) < 0;
        o->last = res_next(m, n, app_window_width, app_window_height, 1) < 0;
        if (n > 0 && res_at(m, n, app_window_width, app_window_height) < 0)
            snprintf(o->line, sizeof o->line, "The window's own size. The arrows choose one of the screen's resolutions.");
        break;
    }
    case MENU_OPT_RENDER_SCALE: {   /* a bar of 50 to 100 in steps of 5 (Aurora: aurora_present.h render_scale) */
        const int v = render_scale_of(&s);
        o->kind = MENU_OPT_SLIDER, o->amount = (float)(v - 50) / 50.0f;
        snprintf(o->value, sizeof o->value, "%d%%", v);
        uint32_t r[4];
        if (v < 100 && gfx_render_size(r) && r[0] && r[1])
            snprintf(o->line, sizeof o->line, "The game draws %u x %u, then scales it up to the resolution. Lower: faster, softer.", r[0], r[1]);
        break;
    }
    case MENU_OPT_ANTI_ALIASING: {
        static const char *const n[] = {"Off", "4x MSAA"};
        choice(o, s.edges == 4, 2, n);
        break;
    }
    case MENU_OPT_ANISOTROPIC: {
        static const char *const n[] = {"Off", "4x", "8x", "16x"};
        const int i = index_of(k_tex, 4, s.textures);
        choice(o, i < 0 ? 0 : i, 4, n);
        break;
    }
    case MENU_OPT_RAY_TRACING:   /* (no row while ray tracing is off until its rework with bloom: app_core.h app_rays_available) */
        if (!app_rays_available())
            return 1;
        toggle(o, s.ray_tracing);
        break;
    case MENU_OPT_HDR: {   /* gfx.h gfx_aurora_hdr: the setting as kept, greyed with the reason while the screen cannot show it */
        const int hdr = gfx_aurora_hdr();
        toggle(o, s.hdr && hdr >= 0);
        o->off = hdr < 0;
        o->line[0] = 0;   /* (the row's own line unless one below) */
        if (hdr == GFX_HDR_NO_DISPLAY)
            snprintf(o->line, sizeof o->line, "%s", s.hdr ? "This screen is not in HDR mode. HDR comes back on when Windows's HDR is on for it."
                                                           : "This screen is not in HDR mode. Turn on HDR in Windows's display settings first.");
        else if (hdr < 0)
            snprintf(o->line, sizeof o->line, "HDR is not available here.");
        else if (s.hdr && hdr == 1)
            snprintf(o->line, sizeof o->line, "Turning on.");
        break;
    }
    case MENU_OPT_MOTION_BLUR: toggle(o, s.motion_blur); break;
    case MENU_OPT_CUSTOM_TEXTURES: {   /* gfx.h gfx_texture_packs: where packs go, and what was found */
        gfx_texture_pack_state t;
        gfx_texture_pack_state_get(&t);
        if (t.state < 0) {   /* (no row with an Aurora without it) */
            o->kind = MENU_OPT_HIDE;
            break;
        }
        toggle(o, s.custom_textures);
        const char *folder = app_path(APP_PATH_TEXTURES);
        if (!*folder)
            snprintf(o->line, sizeof o->line, "Texture packs made for Dolphin. This copy keeps no files, so none are read.");
        else if (!s.custom_textures)
            snprintf(o->line, sizeof o->line, "Texture packs made for Dolphin, from %s%c%s. Off: the game's own textures.", folder,
#if defined(_WIN32)
                     '\\',
#else
                     '/',
#endif
                     disc_pins_game.game_id);
        else if (t.state == 2 && t.files > 0)
            snprintf(o->line, sizeof o->line, "%u custom textures from %s.", t.files, folder);
        else if (t.state == 1)
            snprintf(o->line, sizeof o->line, "Reading the texture packs in %s.", folder);
        else
            snprintf(o->line, sizeof o->line, "Texture packs made for Dolphin: put one in %s%c%s.", folder,
#if defined(_WIN32)
                     '\\',
#else
                     '/',
#endif
                     disc_pins_game.game_id);
        break;
    }
    case MENU_OPT_PER_PIXEL_LIGHTING:   /* (no row with an Aurora without it) */
        if (!gfx_aurora_has_per_pixel_lighting())
            o->kind = MENU_OPT_HIDE;
        else
            toggle(o, s.per_pixel_lighting);
        break;
    case MENU_OPT_MOTION_BLUR_SHUTTER:   /* gfx.h GFX_MOTION_BLUR_SHUTTERS, a bar of their steps */
        o->kind = MENU_OPT_SLIDER, o->amount = (float)shutter_index(s.motion_blur_shutter) / (float)(GFX_MOTION_BLUR_SHUTTER_COUNT - 1);
        snprintf(o->value, sizeof o->value, "%d ms", s.motion_blur_shutter);
        if (!s.motion_blur)
            snprintf(o->line, sizeof o->line, "How long each picture takes in motion. Motion Blur is Off: nothing blurs.");
        break;
    case MENU_OPT_COLOURBLIND: {
        static const char *const n[] = {"Off", "Deuteranopia", "Protanopia", "Tritanopia"};
        choice(o, s.colourblind & 3, 4, n);
        break;
    }
    case MENU_OPT_VOLUME:
    case MENU_OPT_MUSIC_VOLUME:
    case MENU_OPT_EFFECTS_VOLUME: {
        const int v = *volume_of(&s, item);
        o->kind = MENU_OPT_SLIDER, o->amount = (float)v / 100.0f;
        snprintf(o->value, sizeof o->value, "%d", v);
        break;
    }
    case MENU_OPT_OTHER_SOUNDS: {
        static const char *const n[] = {"Full", "Quieter", "Off"};
        choice(o, s.other_sounds < 0 || s.other_sounds > 2 ? 1 : s.other_sounds, 3, n);
        break;
    }
    case MENU_OPT_LOBBY_VOLUME: {   /* (the launcher's Sounds and Mute as one bar: muted shows 0) */
        const int v = s.sound_muted ? 0 : s.sound_volume;
        o->kind = MENU_OPT_SLIDER, o->amount = (float)v / 100.0f;
        snprintf(o->value, sizeof o->value, "%d", v);
        break;
    }
    case MENU_OPT_NOTICES_SILENT: toggle(o, s.notices_silent); break;
    case MENU_OPT_MUSIC: toggle(o, s.music_on); break;
    case MENU_OPT_CONSOLE_SOUND: toggle(o, s.console_sound); break;
    case MENU_OPT_ACOUSTICS: toggle(o, s.acoustics); break;
    case MENU_OPT_SPATIAL_AUDIO: {   /* (a speaker layout the open device cannot play: shown greyed, never stepped to) */
        static const char *const n[APP_SPATIAL_VALUES] = {"Stereo", "Headphones", "5.1", "7.1"};
        const int v = spatial_now(&s);
        choice(o, v, APP_SPATIAL_VALUES, n);
        const int hw = app_sound_device_hw();
        int lo = -1, hi = -1;
        o->shut = 0, o->line[0] = 0;   /* (the look is the row's last one again: menu_options.c src_look) */
        for (int k = 0; k < APP_SPATIAL_VALUES; k++) {
            if (hw && !app_sound_spatial_fits(k, hw))
                o->shut |= 1u << k;
            else
                hi = k, lo = lo < 0 ? k : lo;
        }
        o->first = v <= lo, o->last = v >= hi;
        if (o->shut) {
            if (o->shut & (1u << v))   /* (the saved choice no longer fits: kept, the nearest plays: app_sound.c) */
                snprintf(o->line, sizeof o->line, "Your sound device has %d channel%s: %s.", hw, hw == 1 ? "" : "s",
                         hw >= 6 ? "5.1 plays" : hw >= 4 ? "it plays on 4 speakers" : "Stereo plays");
            else
                snprintf(o->line, sizeof o->line, "Your sound device has %d channel%s.", hw, hw == 1 ? "" : "s");
        }
        break;
    }
    case MENU_OPT_AVATAR:   /* (an action row: the menu draws its picture and name, menu_options.c; the words for the log) */
        o->kind = MENU_OPT_ACTION;
        snprintf(o->value, sizeof o->value, "%.16s", !s.avatar[0] ? "Machine emblem" : !strcmp(s.avatar, "none") ? "None" : s.avatar);
        break;
    case MENU_OPT_SERVER: {
        static const char *const n[] = {"Official", "Custom", "None"};
        choice(o, server_mode(&s), 3, n);
        break;
    }
    case MENU_OPT_SERVER_ADDRESS:   /* (only with Custom; the whole address in path, what typing starts from) */
        if (server_mode(&s) != SERVER_CUSTOM)
            return 1;
        o->kind = MENU_OPT_TEXT;
        snprintf(o->path, sizeof o->path, "%s", s.server[0] ? s.server : s_server_kept);
        snprintf(o->value, sizeof o->value, "%.63s", o->path);
        if (s_server_refused)
            snprintf(o->line, sizeof o->line, "Not a server address.");
        break;
    case MENU_OPT_SHOW_INPUTS: {   /* (the launcher's switch opened its window: on is "Separate window") */
        static const char *const n[] = {"Off", "In the picture", "Separate window"};
        choice(o, !s.show_inputs ? MENU_INPUTS_OFF : s.inputs_in_picture ? MENU_INPUTS_PICTURE : MENU_INPUTS_WINDOW, 3, n);
        break;
    }
    case MENU_OPT_NAME:
        o->kind = MENU_OPT_TEXT;
        snprintf(o->value, sizeof o->value, "%s", s.name);
        break;
    case MENU_OPT_RECORD_RACES: toggle(o, s.record_replays); break;
    case MENU_OPT_RECORD_PRACTICE: toggle(o, s.record_practice); break;
    case MENU_OPT_REPLAY_FOLDER:
        o->kind = MENU_OPT_ACTION;
        snprintf(o->value, sizeof o->value, "%s", app_settings_replay_folder());
        snprintf(o->line, sizeof o->line, "%.150s", app_settings_replay_folder());
        break;
    case MENU_OPT_FOLLOW_PROGRESSION: toggle(o, s.follow_progression); break;
    case MENU_OPT_IMPORT_SAVE:   /* (the save is the followed progression's: no row while everything is unlocked) */
        if (!s.follow_progression || !progress_ready())
            return 1;
        o->kind = MENU_OPT_ACTION, o->busy = s_import_open;
        snprintf(o->value, sizeof o->value, "%u tickets", (unsigned)progress_tickets());
        snprintf(o->line, sizeof o->line, "%s", s_import_said);
        break;
    case MENU_OPT_REDUCED_MOTION: toggle(o, s.reduced_motion); break;
    case MENU_OPT_SKIP_TITLE: toggle(o, s.skip_title); break;
    case MENU_OPT_SKIP_COURSE_INTRO: toggle(o, s.skip_course_intro); break;
    case MENU_OPT_MIRROR_MODE:   /* (no row with an Aurora without it: app_mirror.h) */
        if (!app_mirror_available())
            o->kind = MENU_OPT_HIDE;
        else
            toggle(o, s.mirror_mode);
        break;
    case MENU_OPT_TOUCH_PAD:   /* (no row without a touch screen: app_input_touch.h) */
        if (!app_input_touch_available())
            o->kind = MENU_OPT_HIDE;
        else
            toggle(o, s.touch_pad);
        break;
    case MENU_OPT_TILT_STEERING:   /* (no row without an accelerometer) */
        if (!app_input_tilt_available())
            o->kind = MENU_OPT_HIDE;
        else
            toggle(o, s.tilt_steering);
        break;
    case MENU_OPT_MONITOR: {   /* (one value between arrows: the screens' words are long) */
        const int at = display_at(s.display);
        if (s_ndisplay < 2)
            return 1;   /* (one screen: no row) */
        o->kind = MENU_OPT_CHOICE, o->count = 0, o->chosen = at;
        o->first = at <= 0, o->last = at >= s_ndisplay - 1;
        snprintf(o->value, sizeof o->value, "%s", s_display_words[at]);
        break;
    }
    case MENU_OPT_DISCORD: toggle(o, s.show_on_discord); break;
    case MENU_OPT_AUTO_UPDATE:
    case MENU_OPT_UPDATE_CHECK:
    case MENU_OPT_UPDATE_RESTART: {   /* app_update.h: where the update stands, read only */
        app_update_info u;
        app_update_state(&u);
        const int none = u.stage == APP_UPDATE_OFF;   /* (not an installed copy: greyed, saying so) */
        if (item == MENU_OPT_UPDATE_RESTART) {
            if (u.stage != APP_UPDATE_READY)
                return 1;   /* (no row until an update is ready) */
            o->kind = MENU_OPT_ACTION, o->off = !u.can_restart;
            snprintf(o->value, sizeof o->value, "%.60s", u.version);
            if (!u.can_restart)
                snprintf(o->line, sizeof o->line, "After the race.");
            break;
        }
        if (item == MENU_OPT_AUTO_UPDATE)
            toggle(o, s.auto_update);
        else {
            o->kind = MENU_OPT_ACTION;
            o->busy = u.stage == APP_UPDATE_CHECKING || u.stage == APP_UPDATE_DOWNLOADING;
            if (u.stage == APP_UPDATE_CHECKING)
                snprintf(o->value, sizeof o->value, "Checking");
            else if (u.stage == APP_UPDATE_UP_TO_DATE)
                snprintf(o->value, sizeof o->value, "Up to date");
            else if (u.stage == APP_UPDATE_DOWNLOADING)
                snprintf(o->value, sizeof o->value, "Downloading %.20s  %d%%", u.version, u.percent);
            else if (u.stage == APP_UPDATE_READY)
                snprintf(o->value, sizeof o->value, "%.40s is ready", u.version);
            else if (u.stage == APP_UPDATE_FAILED)
                snprintf(o->value, sizeof o->value, "Couldn't check");
            if (u.stage == APP_UPDATE_READY)
                snprintf(o->line, sizeof o->line, "It installs when you close the game.");
            else if (u.stage == APP_UPDATE_FAILED)
                snprintf(o->line, sizeof o->line, "No answer. It tries again later.");
            else
                snprintf(o->line, sizeof o->line, "This is %s.", APP_NAME " " APP_VERSION);
        }
        if (none) {
            o->off = 1;
            snprintf(o->line, sizeof o->line, "This copy doesn't update itself. This is %s.", APP_NAME " " APP_VERSION);
        }
        break;
    }
    case MENU_OPT_ST_ADVANCED: toggle(o, s.storage_advanced); break;
    case MENU_OPT_SHOW_EMBLEMS: toggle(o, s.show_other_emblems); break;
    case MENU_OPT_HIDE_SWEAR_WORDS: toggle(o, s.hide_swear_words); break;
    case MENU_OPT_RACE_CHAT: {
        static const char *const n[] = {"Off", "Lobby", "All"};
        choice(o, s.race_chat < 0 || s.race_chat > 2 ? 1 : s.race_chat, 3, n);
        break;
    }
    default: return 1;
    }
    /* Ray tracing turned on: its line says so while the course's scene and pictures are made, the race going on meanwhile */
    if (item == MENU_OPT_RAY_TRACING && s.ray_tracing && gfx_aurora_rays() == 1)
        snprintf(o->line, sizeof o->line, "Turning on.");
    return 0;
}
static int step_in(const int *list, int n, int now, int step)
{
    int at = index_of(list, n, now);
    at = (at < 0 ? 0 : at) + step;
    return list[at < 0 ? 0 : at >= n ? n - 1 : at];
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void open_folder(const char *dir)
{
#ifdef _WIN32
    CreateDirectoryA(dir, NULL);       /* (the data folder's replays/ is made on the first replay; open it before) */
    if (!app_window_shown()) {   /* a hidden run (an agent's, or no --show): no window of Explorer's on the PC's desktop */
        app_say("menu: the replay folder %s (not opened: a hidden run)", dir);
        return;
    }
    char cmd[700];
    snprintf(cmd, sizeof cmd, "explorer.exe \"%s\"", dir);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si), si.cb = sizeof si;
    if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    else
        app_say("menu: the replay folder %s cannot be opened", dir);
#else
    app_say("menu: the replay folder is %s", dir);
#endif
}
/* the system's file browser on a folder (Options' STORAGE page; not in a hidden run) */
void app_menu_open_folder(const char *dir) { open_folder(dir); }
static void port_step(int item, int port, int step)
{
    const int kind = app_input_port_setting(port);
    switch (item) {
    case MENU_OPT_PORT_INPUT: {
        int i = index_of(k_kinds, 3, kind);
        i = step == 0 ? (i + 1) % 3 : clampi((i < 0 ? 0 : i) + step, 0, 2);
        if (app_input_set_port_kind(port, k_kinds[i]) != 0)
            app_say("menu: port %d's input not written", port + 1);
        break;
    }
    case MENU_OPT_PORT_DEVICE: {
        const int n = device_count();
        if (n == 0)
            break;
        const int i = device_index(port), to = clampi(i < 0 ? 0 : i + (step ? step : 1), 0, n - 1);
        char id[160];
        if (app_input_offered_device(to, id, sizeof id, NULL, 0, NULL, NULL) && app_input_set_port_device(port, id) != 0)
            app_say("menu: port %d's device not written", port + 1);
        break;
    }
    case MENU_OPT_GAME_CONTROLLER:
        if (step == 0 && app_options_game_controller)
            app_options_game_controller(port);
        break;
    case MENU_OPT_RUMBLE_TEST:
        if (step == 0)
            app_input_rumble_test(port);
        break;
    case MENU_OPT_STICK_DEAD_ZONE: case MENU_OPT_CSTICK_DEAD_ZONE: case MENU_OPT_STICK_OUTER: case MENU_OPT_STICK_CURVE:
    case MENU_OPT_SLIDE_AT: case MENU_OPT_ACCEL_CURVE: case MENU_OPT_PORT_RUMBLE: case MENU_OPT_RUMBLE_STRENGTH:
        tune_step(item, port, step);
        break;
    case MENU_OPT_TUNE_RESET:
        if (step == 0 && app_input_reset_tune(port) != 0)
            app_say("menu: port %d's Advanced settings cannot be reset", port + 1);
        break;
    case MENU_OPT_PORT_RESET:
        if (step == 0 && app_input_reset_port(port) != 0)
            app_say("menu: port %d cannot be reset (no device plugged in with a standard layout)", port + 1);
        break;
    default:
        if (item >= MENU_OPT_CONTROL0 && item < MENU_OPT_CONTROL0 + MENU_OPT_CONTROLS && step == 0) {
            const int c = item - MENU_OPT_CONTROL0;
            if (s_cap_control >= 0) {   /* a second A: the capture stopped, the control kept */
                s_cap_port = s_cap_control = -1;
                break;
            }
            const char *d = app_input_port_device(port);
            if (!d || !d[0] || app_input_capture_start_port(port) != 0) {   /* (the launcher's rule: a device first) */
                app_say("menu: port %d's %s cannot be set now (no device plugged in)", port + 1, s_control_keys[c]);
                break;
            }
            s_cap_port = port, s_cap_control = c;
        }
        break;
    }
}
static void put(const app_settings *s, int item)
{
    const int ok = app_settings_put(s) == 0;
    menu_opt_look lk;
    memset(&lk, 0, sizeof lk);
    option_look(item, 0, &lk);
    app_say("menu: option %d is now \"%s\"%s", item, lk.value, ok ? "" : " (settings.json not written)");
}
/* Alt+Enter (app_window.c): Display mode flipped, kept in settings.json and applied as its row does (the row follows);
 * without settings (no --data) only the window; before the menu's start (the first start's disc screen) the window and
 * the setting, the rest of the picture's settings at app_menu_start's apply */
static void apply_now(const app_settings *s);
static int s_applied;   /* app_menu_start applied the settings */
void app_display_mode_toggle(const char *why)
{
    int app_window_windowed(void), app_window_set_mode(int windowed);
    const int to = !app_window_windowed();
    app_say("window: %s: Display mode to %s", why, to ? "Windowed" : "Borderless");
    if (!app_settings_on()) {
        app_window_set_mode(to);
        return;
    }
    app_settings s;
    app_settings_get(&s);
    s.window_mode = to;
    put(&s, MENU_OPT_DISPLAY_MODE);
    if (s_applied)
        apply_now(&s);
    else
        app_window_set_mode(to);
}
/* Music On / Off (app_music.h): the one place the setting changes outside Options' row (the pause menu's MUSIC, the
 * replay viewer's Music, the M key), kept in settings.json as the row keeps it, the mixer told at once. told: the
 * notice "Music off" / "Music on" at the bottom's middle (menu.h menu_music_told), for the places that show no row */
static double s_music_told_at = -1;
static int s_music_told_on;
int app_music_on(void)
{
    if (!app_settings_on())
        return app_sound_music_on();
    app_settings s;
    app_settings_get(&s);
    return s.music_on != 0;
}
void app_music_set(int on, int told, const char *from)
{
    on = on != 0;
    app_say("menu: Music %s (%s)", on ? "on" : "off", from);
    if (told)
        s_music_told_at = now_s(), s_music_told_on = on;
    if (!app_settings_on()) {
        app_sound_set_music(on);
        return;
    }
    app_settings s;
    app_settings_get(&s);
    if ((s.music_on != 0) == on) {
        app_sound_set_music(on);
        return;
    }
    s.music_on = on;
    put(&s, MENU_OPT_MUSIC);
    app_sound_set_music(on);
}
/* the notice's age (menu.h menu_music_told): seconds since the last told change, -1 none; *on its word */
static double music_told(int *on)
{
    *on = s_music_told_on;
    return s_music_told_at < 0 ? -1 : now_s() - s_music_told_at;
}
/* The M key (app_window.c, app_window_sdl.c: app_window_music_asked, never while a field or the chat takes the keys, nor
 * with Ctrl or Alt): Music flipped anywhere, menus, races, replays. Not while a control is being set (the key is the
 * capture's), nor when a keyboard port has M as one of its controls (the player's own key then: the game's) */
extern int app_window_music_asked;   /* app_window.c / app_window_sdl.c */
static int m_is_a_control(void)
{
    for (int port = 0; port < 4; port++) {
        if (!app_input_port_keyboard(port))
            continue;
        for (int i = 0; i < MENU_OPT_CONTROLS; i++) {
            char t[64];
            const char *k = app_input_control_text(port, s_control_keys[i], t, sizeof t);
            if (k && (!strcmp(k, "M") || !strcmp(k, "m")))
                return 1;
        }
    }
    return 0;
}
static void music_key_frame(void)
{
    if (!app_window_music_asked)
        return;
    app_window_music_asked = 0;
    int mctl_capturing(void), app_menu_capturing(void);
    if (app_menu_capturing() || mctl_capturing()) {
        app_say("menu: the M key: a control is being set: no Music change");
        return;
    }
    if (m_is_a_control()) {
        app_say("menu: the M key is one of a keyboard port's controls: no Music change");
        return;
    }
    app_music_set(!app_music_on(), 1, "the M key");
}
/* the picture's width on the screen: the window's, at the game's shape (the bars left out); 0 without a window */
static uint32_t picture_across(void)
{
    extern int app_window_width, app_window_height;
    float app_picture_shape(void);
    static int sweep = -1;
    static unsigned from, to, frames;   /* APP_MENU_RESIZE_TEST=FROM:TO:FRAMES (tests): the width swept FROM to TO and
                                         * back, FRAMES each way, as a window resized every frame */
    if (sweep < 0) {
        const char *t = getenv("APP_MENU_RESIZE_TEST");
        sweep = t && sscanf(t, "%u:%u:%u", &from, &to, &frames) == 3 && frames > 0;
    }
    if (sweep) {
        const unsigned k = s_frame % (2 * frames), f = k < frames ? k : 2 * frames - k;
        return from + (uint32_t)((double)((int)to - (int)from) * f / frames);
    }
    if (app_window_width <= 0 || app_window_height <= 0)
        return 0;
    const float wide = (float)app_window_height * app_picture_shape();
    return (uint32_t)((float)app_window_width < wide ? (float)app_window_width : wide + 0.5f);
}
/* our course map over a race (menu.h menu_race_overlay): the core's host draws it (app_core.h app_core_minimap; a C
 * function of the program, so the menu's pointer keeps the program's convention) */
static int race_overlay(int draw) { return app_core_minimap(draw); }
/* the chat's key (menu.h menu_chat_key): the keyboard's Enter, given by the window to the chat while its line may open
 * (in a race Esc then does Enter's job on the keyboard's pad: Start, the race's menu; app_window.c) */
extern int app_window_chat_ready, app_window_chat_asked;   /* app_window.c */
static int chat_key(int ready)
{
    app_window_chat_ready = ready;
    const int asked = app_window_chat_asked;
    app_window_chat_asked = 0;
    return asked && ready;
}
/* the race shown is after its go (menu.h menu_race_go): the game's phase, read only (sim_image.h: 0x28 the countdown,
 * 0x29 the race) */
static int race_go(void) { return app_r16(SIM_PHASE) >= 0x29; }
/* a game mode's `say` line (menu.h menu_mode_say): the core's (app_core.h app_core_mode_say), through a function of this
 * unit: the menu calls its hooks through pointers, which take the program's own convention on Windows (tools/winabi.py),
 * and app_core.cpp's functions are the host's: handed over as the pointer itself its arguments arrive in the wrong
 * registers (2026-12-13: the line was never read) */
static int mode_say(char *buf, int cap) { return app_core_mode_say(buf, cap); }
/* a distance mode's board (menu.h menu_mode_board): the core's rows, a player's name the image's (the name tags' room,
 * app_tags.c: 32 bytes a seat, none in an offline race), else the machine's; the followed racer with neither is YOU */
static int mode_board(menu_board_row *rows, int cap)
{
    app_core_board_row r[30];
    const int n = app_core_mode_board(r, cap < 30 ? cap : 30);
    for (int i = 0; i < n; i++) {
        menu_board_row *const o = &rows[i];
        memset(o, 0, sizeof *o);
        o->seat = r[i].seat, o->out = r[i].out, o->own = r[i].own, o->metres = r[i].metres;
        const uint32_t at = SIM_IMG_NAMES + (uint32_t)r[i].seat * 32u;
        uint32_t b = 0;
        for (; b + 1 < sizeof o->name; b++) {
            const uint8_t c = sim_g8(at + b);
            if (c < 0x20 || c > 0x7E)
                break;
            o->name[b] = (char)c;
        }
        o->name[b] = 0;
        if (!o->name[0])
            snprintf(o->name, sizeof o->name, "%s", r[i].name[0] ? r[i].name : o->own ? "YOU" : "RACER");
    }
    return n;
}
/* where a plate of ours over a race sits clear of the game's race HUD (menu.h menu_hud_clear): the core's HudClearTop
 * (app_core.h app_core_hud_clear), in the game's 640 x 480 screen, which the race's picture spans */
static float hud_clear(float half_across, float height, float from)
{
    return app_core_hud_clear(half_across * 640.0f, height * (480.0f / 1080.0f), from * (480.0f / 1080.0f)) * (1080.0f / 480.0f);
}
/* Load custom textures (gfx.h gfx_texture_packs): the Textures folder of your files (app_paths.h APP_PATH_TEXTURES, made
 * so a player finds where packs go; none in a run with no folders) while the setting is on. Dump Textures, Dolphin's, for
 * pack makers: PICONET_DUMP_TEXTURES=1 writes every texture drawn to Textures\Dump\GFZE01 (Dolphin's Dump/Textures/GFZE01;
 * never read as a pack: Dolphin's folders are Textures\GFZE01 and those a GFZE01.txt names), =FOLDER into that folder. */
static void custom_textures_apply(const app_settings *s)
{
    const char *game = disc_pins_game.game_id;
    char root[1040] = "", dump[1040] = "", sys[1040] = "";
    if (s->custom_textures) {
        const char *t = app_path_make(APP_PATH_TEXTURES);
        if (*t && app_path_to_utf8(t, root, sizeof root) != 0)
            root[0] = 0;
    }
    const char *d = getenv("PICONET_DUMP_TEXTURES");
    if (d && *d && strcmp(d, "0") != 0) {
        char name[64];
#if defined(_WIN32)
        snprintf(name, sizeof name, "Dump\\%s", game);
#else
        snprintf(name, sizeof name, "Dump/%s", game);
#endif
        if (strcmp(d, "1") != 0)
            snprintf(sys, sizeof sys, "%s", d);
        else if (app_path_file(APP_PATH_TEXTURES, name, 1, sys, sizeof sys) != 0)
            sys[0] = 0;
        if (sys[0] && app_path_to_utf8(sys, dump, sizeof dump) != 0)
            dump[0] = 0;
    }
    gfx_texture_packs(root, game, dump);
}
/* the settings' effects at once (also at the start: app_menu_start) */
static void apply_now(const app_settings *s)
{
    int app_window_set_mode(int windowed);
    app_window_set_mode(s->window_mode);   /* Display mode: the window's style and place at once (app_window.c) */
    custom_textures_apply(s);
    menu_set_reduced_motion(s->reduced_motion);
    app_sound_set_music(s->music_on);   /* Music On / Off: the music's gains at once, 50 ms ramp (app_sound.c) */
    app_sound_set_character(s->console_sound);    /* Console sound: a 10 ms crossfade, nothing else moves (app_sound_render.h) */
    app_sound_set_acoustics(s->acoustics);   /* Acoustics: live (app_sound_acou.h) */
    app_sound_set_spatial_audio(s->spatial_audio);   /* Spatial audio: at once (2 ms), or the device opened again for its channels (app_sound.c) */
    gfx_set_motion_blur(s->motion_blur);          /* Motion Blur, game-wide (gfx.h): from the next picture */
    gfx_set_motion_blur_shutter_ms(s->motion_blur_shutter);   /* (and its shutter, the same way) */
    gfx_set_per_pixel_lighting(s->per_pixel_lighting);   /* Per-pixel lighting (gfx.h): once its pipelines are made */
    app_mirror_set(s->mirror_mode);   /* Mirror mode (app_mirror.h): the picture, the steering, the tags, map and sound at once */
    app_input_touch_set(s->touch_pad, s->tilt_steering, s->tilt_range, s->tilt_dead);   /* Touch pad, Tilt steering: at once */
    progress_set_follow(s->follow_progression);
    emblem_show_others(s->show_other_emblems);   /* from the next race's set-up (menu_emblem.h) */
    app_presence_setting(s->show_on_discord);    /* Discord status: the card shown or cleared at once (app_presence.h) */
    /* the picture: the core's part (the game's screen option, high refresh) and Aurora's switches, each from the next frame
     * (MSAA once its pipelines are ready); the picture's shape follows the screen option (app_main.c app_picture_shape) */
    app_picture p;
    app_settings_picture(s, &p);
    extern int app_screen_normal;
    float app_picture_shape(void);
    app_screen_normal = !p.widescreen;
    gfx_aurora_picture_shape(app_picture_shape());
    menu_set_picture_width(picture_across());
    gfx_picture_settings g;
    memset(&g, 0, sizeof g);
    g.msaa = p.msaa, g.anisotropy = p.anisotropy, g.aniso_gx = p.aniso_gx, g.aniso_all = p.aniso_all;
    g.colourblind = p.colourblind, g.vsync = p.vsync, g.render_scale = p.render_scale, g.pictures_between = p.pictures_between;
    g.rays = p.rays < 0 ? GFX_RAYS_AS_STARTED : (uint32_t)p.rays;
    g.hdr = p.hdr != 0;   /* (Aurora shows it while the screen is in HDR mode, and again when it comes back to it) */
    g.vrr = p.vrr != 0;   /* (in use while the screen can do it and CRT simulation is not wanted: gfx.h gfx_aurora_vrr) */
    g.crt = p.crt != 0;   /* (runs on a screen of 120 Hz or more at the game's own 60: gfx.h gfx_aurora_crt) */
    if (gfx_aurora_on() && gfx_aurora_settings(&g) != 0)
        app_say("menu: this Aurora takes no picture settings while running: they apply at the next start");
}
static void option_step(int item, int port, int step)
{
    if (item >= MENU_OPT_PORT_INPUT && item <= MENU_OPT_PORT_RESET) {
        port_step(item, port, step);
        return;
    }
    if (!app_settings_on())
        return;
    if (item == MENU_OPT_REPLAY_FOLDER) {
        if (step == 0)
            open_folder(app_settings_replay_folder());
        return;
    }
    if (item == MENU_OPT_IMPORT_SAVE) {
        if (step == 0)
            import_save_ask();
        return;
    }
    if (item == MENU_OPT_UPDATE_CHECK) {
        if (step == 0)
            app_say("menu: Check for updates: %s", app_update_check_now() ? "asked" : "not asked now");
        return;
    }
    if (item == MENU_OPT_UPDATE_RESTART) {   /* the ready package handed to the updater, then the program closes as EXIT does */
        if (step == 0 && app_update_restart_now()) {
            app_say("menu: Restart to update: the program closes for it");
            app_window_closed = 1;
        }
        return;
    }
    app_settings s;
    app_settings_get(&s);
    /* a toggle: OK flips it, left off, right on */
    int *flag = NULL;
    switch (item) {
    case MENU_OPT_SHOW_FRAME_RATE: flag = &s.show_frame_rate; break;
    case MENU_OPT_RAY_TRACING:
        if (!app_rays_available())
            return;   /* (no row: the setting kept as it is in settings.json) */
        flag = &s.ray_tracing;
        break;
    case MENU_OPT_HDR:
        if (gfx_aurora_hdr() < 0)
            return;   /* (greyed: the screen is not in HDR mode; the setting kept as it is) */
        flag = &s.hdr;
        break;
    case MENU_OPT_VRR: {
        gfx_vrr v;
        if (!gfx_aurora_vrr(&v) || v.vrr < 0 || s.window_mode)
            return;   /* (greyed: not on this screen, or Windowed; the setting kept as it is) */
        flag = &s.vrr;
        break;
    }
    case MENU_OPT_CRT: {   /* (High refresh and CRT simulation are one choice: turning it on sets High refresh Off, below) */
        gfx_crt c;
        if (!gfx_aurora_crt(&c) || (c.state < 0 && c.state != GFX_CRT_HIGH_REFRESH) || s.window_mode)
            return;   /* (greyed: a screen under 120 Hz, or Windowed; the setting kept as it is) */
        flag = &s.crt;
        break;
    }
    case MENU_OPT_MOTION_BLUR: flag = &s.motion_blur; break;
    case MENU_OPT_CUSTOM_TEXTURES: {   /* (apply_now tells gfx: the packs read, or let go, from the next frames) */
        gfx_texture_pack_state t;
        gfx_texture_pack_state_get(&t);
        if (t.state < 0)
            return;   /* (hidden: this Aurora has no custom textures; the setting kept as it is) */
        flag = &s.custom_textures;
        break;
    }
    case MENU_OPT_PER_PIXEL_LIGHTING: flag = &s.per_pixel_lighting; break;
    case MENU_OPT_RECORD_RACES: flag = &s.record_replays; break;
    case MENU_OPT_RECORD_PRACTICE: flag = &s.record_practice; break;
    case MENU_OPT_FOLLOW_PROGRESSION: flag = &s.follow_progression; break;
    case MENU_OPT_REDUCED_MOTION: flag = &s.reduced_motion; break;
    case MENU_OPT_SKIP_TITLE: flag = &s.skip_title; break;   /* (read at the start: the next start's first page) */
    case MENU_OPT_MIRROR_MODE:   /* (apply_now: app_mirror_set, at once) */
        if (!app_mirror_available())
            return;   /* (hidden: this Aurora has no mirror; the setting kept as it is) */
        flag = &s.mirror_mode;
        break;
    case MENU_OPT_TOUCH_PAD:
        if (!app_input_touch_available())
            return;
        flag = &s.touch_pad;
        break;
    case MENU_OPT_TILT_STEERING:   /* (turned on: straight is the tilt then, app_input_touch_set) */
        if (!app_input_tilt_available())
            return;
        flag = &s.tilt_steering;
        break;
    case MENU_OPT_SKIP_COURSE_INTRO: flag = &s.skip_course_intro; break;   /* (read at each race's entry: app_direct.c) */
    case MENU_OPT_DISCORD: flag = &s.show_on_discord; break;   /* (apply_now tells app_presence.c) */
    case MENU_OPT_AUTO_UPDATE: {   /* (app_update.c reads the setting at each look) */
        app_update_info u;
        app_update_state(&u);
        if (u.stage == APP_UPDATE_OFF)
            return;   /* (greyed: not an installed copy; the setting kept as it is) */
        flag = &s.auto_update;
        break;
    }
    case MENU_OPT_ST_ADVANCED: flag = &s.storage_advanced; break;   /* (STORAGE's rows follow it: menu_storage.c) */
    case MENU_OPT_SHOW_EMBLEMS: flag = &s.show_other_emblems; break;
    case MENU_OPT_HIDE_SWEAR_WORDS: flag = &s.hide_swear_words; break;
    case MENU_OPT_NOTICES_SILENT: flag = &s.notices_silent; break;   /* (app_sound.c reads it at each notice) */
    case MENU_OPT_MUSIC: flag = &s.music_on; break;   /* (apply_now tells the mixer: app_sound_set_music) */
    case MENU_OPT_CONSOLE_SOUND: flag = &s.console_sound; break;   /* (apply_now: app_sound_set_character) */
    case MENU_OPT_ACOUSTICS: flag = &s.acoustics; break;   /* (apply_now: app_sound_set_acoustics, live) */
    default: break;
    }
    if (flag) {
        const int was = *flag != 0;
        *flag = step == 0 ? !was : step > 0;
        if (*flag == was)
            return;
        if (item == MENU_OPT_CRT && s.crt)
            s.high_refresh = 0;   /* (it is for the game's own 60: High refresh Off with it, saved, its row showing Off) */
        apply_now(&s);
        put(&s, item);
        return;
    }
    if (step == 0)
        step = 1;
    static const int three[] = {0, 1, 2}, four[] = {0, 1, 2, 3}, two[] = {0, 1};
    const app_settings was = s;
    switch (item) {
    case MENU_OPT_WIDESCREEN: s.widescreen = step_in(k_aspect, 3, s.widescreen, step); break;
    case MENU_OPT_DISPLAY_MODE: s.window_mode = step_in(two, 2, s.window_mode != 0, step); break;   /* (apply_now: the window) */
    case MENU_OPT_VERTICAL_SYNC: s.vertical_sync = step_in(two, 2, s.vertical_sync != 0, step); break;
    case MENU_OPT_RACE_CHAT: s.race_chat = step_in(three, 3, s.race_chat, step); break;
    case MENU_OPT_SPATIAL_AUDIO: {   /* (apply_now: app_sound_set_spatial_audio; a value the device cannot play is passed
                                      * over, and none past the last it can play: the value stays) */
        const int hw = app_sound_device_hw();
        int to = spatial_now(&s) + (step > 0 ? 1 : -1);
        while (to >= 0 && to < APP_SPATIAL_VALUES && hw && !app_sound_spatial_fits(to, hw))
            to += step > 0 ? 1 : -1;
        if (to >= 0 && to < APP_SPATIAL_VALUES)
            s.spatial_audio = to;
        break;
    }
    case MENU_OPT_HIGH_REFRESH:   /* (on: CRT simulation Off, saved; Off never turns it on again by itself) */
        s.high_refresh = (uint32_t)step_in(k_hfr, 3, (int)s.high_refresh, step);
        if (s.high_refresh != 0)
            s.crt = 0;
        break;
    case MENU_OPT_RESOLUTION: {   /* (the window's own: no setting of ours; Windowed only, the row is locked in Borderless) */
        int m[RES_MODES][2];
        const int n = app_window_windowed() ? app_window_modes(m, RES_MODES, 1) : 0;
        const int to = res_next(m, n, app_window_width, app_window_height, step);
        if (to >= 0 && app_window_set_client_size(m[to][0], m[to][1]))
            app_say("menu: option %d is now \"%d x %d\"", item, m[to][0], m[to][1]);
        return;
    }
    case MENU_OPT_RENDER_SCALE: s.render_scale = clampi(render_scale_of(&s) + 5 * step, 50, 100); break;
    case MENU_OPT_ANTI_ALIASING: s.edges = step_in(k_edges, 2, s.edges, step); break;
    case MENU_OPT_ANISOTROPIC: s.textures = step_in(k_tex, 4, s.textures, step); break;
    case MENU_OPT_COLOURBLIND: s.colourblind = step_in(four, 4, s.colourblind & 3, step); break;
    case MENU_OPT_MONITOR: {   /* (read at the start: app_window.c opens the window on it) */
        const int at = clampi(display_at(s.display) + step, 0, s_ndisplay > 0 ? s_ndisplay - 1 : 0);
        s.display = s_ndisplay > 0 ? s_display_number[at] : 0;
        break;
    }
    case MENU_OPT_VOLUME:   /* the launcher's slider in steps of 5 (Music and Sound Effects Volume the same) */
    case MENU_OPT_MUSIC_VOLUME:
    case MENU_OPT_EFFECTS_VOLUME: {
        int *v = volume_of(&s, item);
        *v = clampi((*v + 5 * step) / 5 * 5, 0, 100);
        volume_apply(&s);
        break;
    }
    case MENU_OPT_MOTION_BLUR_SHUTTER:   /* (the list's next or last; only the blur's own number, not the picture's set) */
        s.motion_blur_shutter = gfx_motion_blur_shutter_step(s.motion_blur_shutter, step);
        if (s.motion_blur_shutter == was.motion_blur_shutter)
            return;
        gfx_set_motion_blur_shutter_ms(s.motion_blur_shutter);
        put(&s, item);
        return;
    case MENU_OPT_OTHER_SOUNDS: s.other_sounds = step_in(three, 3, s.other_sounds, step); break;
    case MENU_OPT_LOBBY_VOLUME:   /* (steps of 5 from what the bar shows; any change unmutes: app_sound.c reads it at each tone) */
        s.sound_volume = clampi(((s.sound_muted ? 0 : s.sound_volume) + 5 * step) / 5 * 5, 0, 100), s.sound_muted = 0;
        break;
    case MENU_OPT_SERVER: {
        const int to = step_in(three, 3, server_mode(&s), step);
        if (to == server_mode(&s))
            return;
        if (!server_set(&s, to)) {   /* (Custom with no address yet, or back from it to what the file has) */
            static const char *const n[] = {"Official", "Custom", "None"};
            app_say("menu: option %d is now \"%s\" (settings.json's server as it was)", item, n[to]);
            return;
        }
        break;
    }
    case MENU_OPT_SHOW_INPUTS: {
        const int i = step_in(three, 3, !s.show_inputs ? MENU_INPUTS_OFF : s.inputs_in_picture ? MENU_INPUTS_PICTURE : MENU_INPUTS_WINDOW, step);
        s.show_inputs = i != MENU_INPUTS_OFF, s.inputs_in_picture = i == MENU_INPUTS_PICTURE;
        break;
    }
    default: return;
    }
    if (!memcmp(&was, &s, sizeof s))
        return;
    put(&s, item);
    apply_now(&s);
}
static void option_amount(int item, int port, float amount)
{
    const int v5 = (int)(amount * 20.0f + 0.5f) * 5;   /* (the bars' steps of 5) */
    {
        int lo, hi;
        const int t = tune_of_item(item, &lo, &hi);
        if (t >= 0) {
            if (hi > lo) {   /* a slider: its steps of 5 */
                const int v = clampi(lo + (int)(amount * (float)(hi - lo) / 5.0f + 0.5f) * 5, lo, hi);
                if (v != app_input_tune(port, t))
                    app_input_set_tune(port, t, v);
            }
            return;
        }
    }
    if ((!volume_item(item) && item != MENU_OPT_MOTION_BLUR_SHUTTER && item != MENU_OPT_LOBBY_VOLUME && item != MENU_OPT_RENDER_SCALE) ||
        !app_settings_on())
        return;
    app_settings s;
    app_settings_get(&s);
    if (item == MENU_OPT_RENDER_SCALE) {   /* (the bar's steps of 5 from 50) */
        const int v = clampi(50 + (int)(amount * 10.0f + 0.5f) * 5, 50, 100);
        if (v == render_scale_of(&s))
            return;
        s.render_scale = v;
        put(&s, item);
        apply_now(&s);
        return;
    }
    if (item == MENU_OPT_LOBBY_VOLUME) {   /* (the bar's steps of 5; a change unmutes, as the steps) */
        const int v = clampi(v5, 0, 100);
        if (v == (s.sound_muted ? 0 : s.sound_volume))
            return;
        s.sound_volume = v, s.sound_muted = 0;
        put(&s, item);
        return;
    }
    if (item == MENU_OPT_MOTION_BLUR_SHUTTER) {   /* (the bar's steps: the list's) */
        const int v = k_shutters[clampi((int)(amount * (float)(GFX_MOTION_BLUR_SHUTTER_COUNT - 1) + 0.5f), 0, GFX_MOTION_BLUR_SHUTTER_COUNT - 1)];
        if (v == s.motion_blur_shutter)
            return;
        s.motion_blur_shutter = v;
        gfx_set_motion_blur_shutter_ms(v);
        put(&s, item);
        return;
    }
    int *v = volume_of(&s, item);
    if (clampi(v5, 0, 100) == *v)
        return;
    *v = clampi(v5, 0, 100);
    volume_apply(&s);
    put(&s, item);
}
static void option_text(int item, const char *text)
{
    if ((item != MENU_OPT_NAME && item != MENU_OPT_SERVER_ADDRESS && item != MENU_OPT_AVATAR) || !app_settings_on())
        return;
    app_settings s;
    app_settings_get(&s);
    if (item == MENU_OPT_AVATAR) {   /* "" Machine emblem, "none", or a picture's 64-hex name (app_core.h app_settings.avatar) */
        const size_t k = text ? strlen(text) : 0;
        const int hex = k == 64 && strspn(text, "0123456789abcdef") == 64;
        if ((k && !hex && strcmp(text, "none")) || !strcmp(s.avatar, text ? text : ""))
            return;
        snprintf(s.avatar, sizeof s.avatar, "%s", text ? text : "");
        put(&s, item);
        return;
    }
    if (item == MENU_OPT_SERVER_ADDRESS) {   /* ServerChoice.After(Commit): half an address, or none, keeps what is set */
        if (!text || !text[0])
            return;
        if (!app_server_address(text)) {
            s_server_refused = 1;
            app_say("menu: Server address: no ws:// or wss:// address: kept as it was");
            return;
        }
        s_server_refused = 0;
        if (app_server_official(text)) {   /* (an address that stands for the official server: Official, as read) */
            server_set(&s, SERVER_OFFICIAL);
            put(&s, MENU_OPT_SERVER);
            return;
        }
        snprintf(s.server, sizeof s.server, "%s", text);
        snprintf(s_server_kept, sizeof s_server_kept, "%s", text);
        s.no_server = 0, s_server_custom = 0;
        put(&s, item);
        return;
    }
    char shown[48];
    app_settings_name_shown(text, shown, sizeof shown);
    if (!shown[0] || !strcmp(shown, s.name))
        return;         /* (an empty name keeps the one there) */
    snprintf(s.name, sizeof s.name, "%s", shown);
    put(&s, item);
}
static int option_capturing(void) { return s_cap_control >= 0; }
/* a control being set (Options > CONTROLLERS): the pad is its (app_padowner.c: the owner a control being set) */
int app_menu_capturing(void) { return s_cap_control >= 0; }
/* each frame while a control is captured: 1 (the menu takes no buttons) */
static int capture_frame(void)
{
    if (s_cap_control < 0)
        return 0;
    char expr[96];
    const int r = app_input_capture_poll(expr, sizeof expr);
    if (r == 0)
        return 1;
    const char *key = s_control_keys[s_cap_control];
    if (r > 0 && app_input_bind_port(s_cap_port, key, expr) != 0)
        app_say("menu: port %d's %s could not be written", s_cap_port + 1, key);
    if (r < 0)
        app_say("menu: port %d's %s kept (nothing pressed)", s_cap_port + 1, key);
    s_cap_port = s_cap_control = -1;
    return 1;
}

/* menu.h menu_game_file: a file of the player's disc whole, through the program's disc (app_disc.h), a ".lz" file
 * decoded as the game's loader decodes it (app_boot.h); NULL when the disc has no such file */
static uint8_t *game_file(const char *path, uint32_t *size)
{
    extern app_disc app_the_disc;
    const int32_t n = app_disc_entry_of(&app_the_disc, path);
    if (n < 0 || app_the_disc.e[n].dir || app_the_disc.e[n].length == 0)
        return NULL;
    const uint32_t len = app_the_disc.e[n].length;
    uint8_t *raw = (uint8_t *)malloc(len);
    if (!raw || app_disc_read(&app_the_disc, (uint32_t)n, 0, raw, len) != (int64_t)len) {
        free(raw);
        return NULL;
    }
    const size_t k = strlen(path);
    if (k < 3 || strcmp(path + k - 3, ".lz") != 0) {
        *size = len;
        return raw;
    }
    uint8_t *plain = app_boot_lz_decode(raw, len, size);
    free(raw);
    return plain;
}

/* menu.h menu_link_module: the SDK's OSLink natively (app_module.c) for a module the menu read into guest memory (the
 * title module, for its logo's fire: port/native/menu/README.md "The title screen") */
int32_t OSLink(uintptr_t module, uintptr_t bss);
static int link_module(uint32_t module, uint32_t bss) { return OSLink((uintptr_t)module, (uintptr_t)bss) != 0; }

/* ---- over the race: the frame rate (pictures a second, Aurora's count; the frames' without it) and the inputs ---- */
static void hud_frame(double t)
{
    app_settings s;
    int fps_on = 0, inputs_on = 0, window_on = 0;
    if (app_settings_on()) {
        app_settings_get(&s);
        fps_on = s.show_frame_rate;
        inputs_on = s.show_inputs && s.inputs_in_picture;   /* Show inputs: In the picture */
        window_on = s.show_inputs && !s.inputs_in_picture;  /* ... Separate window (app_inputs_window.c) */
    }
    static int env_fps = -1, env_inputs, env_window;   /* (tests' switches, read once) */
    if (env_fps < 0) {
        env_fps = getenv("APP_SHOW_FRAME_RATE") != NULL;
        env_inputs = getenv("APP_SHOW_INPUTS") != NULL;
        env_window = getenv("APP_INPUTS_WINDOW_TEST") != NULL;   /* (a test allowed to show the window: app_inputs_window.c) */
    }
    fps_on |= env_fps, inputs_on |= env_inputs, window_on |= env_window;
    static double t0;
    static uint64_t p0;
    static uint32_t f0;
    static float fps = -1;
    /* Aurora's count only when the readout shows and at its turns (twice a second): its stats call made three medians of
     * up to 8192 kept times each (copied) under the presenter's lock every frame, readout or not (waste-audit AUDIT.md #10). A
     * readout turned on starts again (more than 2 s since t0) */
    if (fps_on && (t0 == 0 || t - t0 > 2.0 || t - t0 >= 0.5)) {
        const uint64_t pics = gfx_aurora_pictures();
        if (t0 == 0 || t - t0 > 2.0)
            t0 = t, p0 = pics, f0 = s_frame;
        else {   /* twice a second, as the recomp's strip */
            fps = pics > p0 ? (float)((double)(pics - p0) / (t - t0)) : (float)((double)(s_frame - f0) / (t - t0));
            t0 = t, p0 = pics, f0 = s_frame;
        }
    } else if (!fps_on)
        t0 = 0, fps = -1;   /* (turned on again: it starts as at the program's start, never with a stale number) */
    menu_set_frame_rate(fps_on ? (fps < 0 ? 0 : fps) : -1.0f);
    app_gcpad pad;
    app_input_pad(0, &pad);   /* port 1's: the player's own, as the game reads it */
    const struct menu_pad_view v = {pad.button, pad.stick_x, pad.stick_y, pad.substick_x, pad.substick_y, pad.trigger_l,
                                    pad.trigger_r};
    menu_set_pad_view(inputs_on && pad.connected ? &v : NULL);
    {   /* the touch pad's look (app_input_touch.h): its discs over the race */
        app_touch_layout l;
        uint32_t held;
        int stick;
        float st[4];
        if (app_input_touch_overlay(&l, &held, &stick, st)) {
            const float aspect = app_window_width > 0 && app_window_height > 0
                                     ? (float)app_window_width / (float)app_window_height : 16.0f / 9.0f;
            struct menu_touch_view tv = {0};
            const app_touch_zone *z[5] = {&l.a, &l.b, &l.x, &l.y, &l.z};
            static const unsigned bit[5] = {APP_TOUCH_BTN_SOUTH, APP_TOUCH_BTN_EAST, APP_TOUCH_BTN_WEST, APP_TOUCH_BTN_NORTH,
                                            APP_TOUCH_BTN_RSHOULDER};
            for (int i = 0; i < 5; i++) {   /* (x measured from the right edge, in heights) */
                tv.disc[tv.n][0] = (aspect - z[i]->x) / aspect, tv.disc[tv.n][1] = z[i]->y, tv.disc[tv.n][2] = z[i]->r;
                tv.held[tv.n++] = (held >> bit[i] & 1) != 0;
            }
            tv.disc[tv.n][0] = 0.5f + l.start.x / aspect, tv.disc[tv.n][1] = l.start.y, tv.disc[tv.n][2] = l.start.r;
            tv.held[tv.n++] = (held >> APP_TOUCH_BTN_START & 1) != 0;
            tv.stick = stick, tv.stick_r = l.stick_radius;
            for (int i = 0; i < 4; i++)
                tv.stick_at[i] = st[i];
            menu_set_touch_view(&tv);
        } else
            menu_set_touch_view(NULL);
    }
    if (!(app_menu_script && s_spad.on))   /* (a script's pad: its own, script_events) */
        menu_set_pad_raw(pad.connected ? &v : NULL);
    /* the window: live while a race reads the pad (the menu off, or the player driving the demo), at rest otherwise, as
     * the launcher's window had the pad only from its board's race */
    const int racing = !menu_active() || menu_drive_seated();
    void app_inputs_window_frame(int wanted, const struct menu_pad_view *pad);
    app_inputs_window_frame(window_on, racing && pad.connected ? &v : NULL);
}

/* at the demo's gate (app_step.c): the race stands and its machines are in the arena */
void app_menu_settings_start(void)
{
    /* the game's progression (menu_progress.h): the player's save read (or a new save's made), once the game runs */
    if (!progress_ready()) {
        app_settings st;
        app_settings_get(&st);   /* (the defaults in a run with no settings) */
        if (app_settings_on())
            apply_now(&st);
        else
            custom_textures_apply(&st);
        s_applied = 1;   /* (a test's Dump Textures, PICONET_DUMP_TEXTURES: a run with no folders too) */
        if (progress_start() != 0)
            app_say("menu: the game's progression is not kept (no presentation memory)");
    }
}
/* (also the original game's first frame, app_original.c: the player's settings and save, no menu) */
/* The program's own symbol for the menu (menu.h menu_app_icon): the executable's icon (piconet-native.rc: icon 1,
 * piconet.ico) at size x size, as straight R G B A rows in a block the caller frees. Windows alone: elsewhere the
 * program carries no icon in itself, and the menu shows its words without the symbol. */
static uint8_t *app_icon_rgba(int size)
{
#ifdef _WIN32
    if (size <= 0 || size > 512)
        return 0;
    HICON ic = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
    ICONINFO ii;
    if (!ic || !GetIconInfo(ic, &ii)) {
        if (ic)
            DestroyIcon(ic);
        return 0;
    }
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = size, bi.bmiHeader.biHeight = -size;   /* (top row first) */
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
    uint8_t *px = malloc((size_t)size * (size_t)size * 4);
    HDC dc = GetDC(NULL);
    const int ok = px && dc && ii.hbmColor && GetDIBits(dc, ii.hbmColor, 0, (UINT)size, px, &bi, DIB_RGB_COLORS) == size;
    if (dc)
        ReleaseDC(NULL, dc);
    if (ii.hbmColor)
        DeleteObject(ii.hbmColor);
    if (ii.hbmMask)
        DeleteObject(ii.hbmMask);
    DestroyIcon(ic);
    if (!ok) {
        free(px);
        return 0;
    }
    for (size_t i = 0, n = (size_t)size * (size_t)size; i < n; i++) {   /* B G R A to R G B A */
        const uint8_t b = px[4 * i];
        px[4 * i] = px[4 * i + 2], px[4 * i + 2] = b;
    }
    return px;
#else
    (void)size;
    return 0;
#endif
}

void app_menu_start(void)
{
    app_menu_settings_start();
    if (s_on && s_resume && app_menu_fonts) {
        const int controller = s_resume == 2;   /* back from the game's controller options: on CONTROLLER */
        const int lobby = s_resume == 3, again = s_resume == 4;
        if (s_resume == 6) {
            s_resume = 0;
            if (s_solo_page)
                s_solo_page();
            app_say("menu: on again over the demo race, on the Solo mode's page after its race");
            return;
        }
        if (s_resume == 5) {
            s_resume = 0;
            menu_show_replays();
            app_say("menu: on again over the demo race, on the Replays page after its replay");
            return;
        }
        if (lobby)
            menu_show_lobby();
        s_resume = 0;
        if (lobby) {
            app_say("menu: on again over the demo race, on the lobby's page after its race");
            return;
        }
        const int retry = again;                /* RETRY on the pause menu past the rewind's reach (app_pause.c) */
        if (controller)
            menu_show_controller();
        else
            menu_show();
        if (retry)
            menu_after_retry();
        app_say("menu: on again over the demo race, after %s%s", controller ? "the game's controller options" : "the race from the menu",
                retry ? "; its RETRY taken (the pause menu's)" : "");
        return;
    }
    if (!s_on && !app_menu_fonts) {
        /* (render1-vk21) a demo race with no menu (a test's --race-from --demo): no menu, but the start is the menu's all the
         * same at its first go: the start hold and its gate (app_main.c: the game held until every pipeline told ahead is made)
         * and the veil asked to show from the next whole frame. (classic-1) Classic's start the same way (app_original.c: at
         * the original game's first frame with its heaps made, the player's settings and save, then this; its cover held from
         * Aurora's first picture, app_main.c start_cover): one cover, gate and lift for every start. Before, Classic had none:
         * its pictures were shown from Aurora's first one while the preparation ran behind them, and the renderer's cover never
         * lifted (no lift line, no lift check; anything made by a draw counted under the cover) */
        static int started;
        if (!started++) {
            extern int app_start_hold;
            extern int app_original_on;
            s_veil_at = app_original_on ? "Classic's start (the original game's settings and save read)" : "the demo race's first go (no menu)";
            app_start_hold = 1;
            veil_show();
        }
        return;
    }
    if (s_on)
        return;
    if (app_menu_script && read_script(app_menu_script) != 0)
        app_fail("the menu script %s cannot be read", app_menu_script);
    static app_settings kept;   /* (the demo picker's choice as kept: its track's name is read by menu_init) */
    if (app_settings_on())
        app_settings_get(&kept);
    const menu_config c = {.font_dir = app_menu_fonts, .seat = 0, .picture_width = picture_across(), .title = app_menu_title_choose(),
                           .demo_course = app_demo_course_pick, .demo_music = kept.demo_music};
    menu_demo_chosen = demo_chosen;         /* Y on the main page: the demo's course and track (menu.h) */
    menu_pose_blend = pose_blend;           /* the page's frame blend is the core's (menu.h) */
    menu_view_blend = view_blend;           /* ... and a title flight's game camera between two true views */
    menu_option_look = option_look, menu_option_step = option_step;   /* Options' rows (menu.h) */
    modes_hooks();                          /* Practice's modes (app_modes.h) */
    presets_hooks();                        /* presets: the store, the pages' bodies (menu_presets.h) */
    menu_about_build = app_build_short;   /* Options > ABOUT: the build (app_version.h) */
    menu_stats_value = stats_value, menu_stats_step = stats_step;   /* the main page's Stats (above) */
    menu_stats_scan = stats_scan;
    app_input_glyphs_on();                  /* the button glyphs follow the device last touched (menu_glyph.h) */
    app_input_ctl_on();                     /* Options > CONTROLLERS' answers (menu_ctl.h) */
    menu_option_amount = option_amount, menu_option_text = option_text, menu_option_capturing = option_capturing;
    menu_game_file = game_file;             /* the title view's art from the disc (menu.h) */
    menu_link_module = link_module;         /* and the title module, for the logo's fire */
    if (app_lobby_on())                     /* the Online pages' link (menu_online.h); none: no server */
        menu_online_get = online_get, menu_online_chat = online_chat, menu_online_act = online_act,
        menu_online_emblem = online_emblem, menu_online_mask = online_mask,
        menu_online_custom_lobby = online_custom_lobby, menu_online_rule = online_rule, menu_online_preset = online_preset;
    menu_drive_ok = drive_ok;               /* X on the main page drives the demo's seat (menu.h) */
    menu_timeattack_start = timeattack_start;   /* Solo -> TIME ATTACK's START (menu_timeattack.h) */
    menu_grandprix_start = grandprix_start;     /* Solo -> GRAND PRIX's START (menu_grandprix.h) */
    menu_timeattack_ghosts = timeattack_ghosts;
    menu_timeattack_export = timeattack_export;
    void app_replays_start(void);           /* the Replays page's list and acts (app_replays.c, menu_replays.h) */
    app_replays_start();
    app_create_start();                     /* Create's pages: the mods' and the stat packs' lists and acts (app_create.c) */
    menu_drive_later = app_demo_switch_asked;   /* ... after a course switch the player asked for (app_step.c) */
    menu_screenshot_age = screenshot_age;       /* "Screenshot saved" (menu.h; app_window.c's count) */
    menu_music_told = music_told;               /* "Music off" / "Music on" (menu.h; app_music_set) */
    menu_chat_key = chat_key, menu_race_go = race_go;   /* the race's chat (menu.h; menu_social.c) */
        menu_race_overlay = race_overlay;       /* our course map over a race (menu.h; app_minimap.inc) */
    menu_hud_clear = hud_clear;             /* the told line's place over a race (menu.h) */
    menu_mode_say = mode_say;               /* a game mode's `say` line over a race (menu.h) */
    menu_mode_look = app_mirror_mode_look;  /* a game mode's blink and tunnel over a race (menu.h) */
    menu_mode_rush = app_mirror_mode_rush;  /* a game mode's speed lines over a race (menu.h) */
    menu_mode_next = app_mirror_mode_next;  /* a game mode's line names what is to come (menu.h) */
    menu_mode_left = app_mirror_mode_left;  /* a timed mode's seconds left (menu.h) */
    menu_mode_board = mode_board;           /* a distance mode's board at the left (menu.h) */
    menu_mode_bomb = app_mirror_mode_bomb;  /* a mode's speed bomb: its fuse's seconds, its blast (menu.h) */
    menu_app_icon = app_icon_rgba;             /* the program's symbol (the wreck's screen) */
    menu_mode_dead = app_mirror_mode_dead;     /* a mode's wreck: black and a notice over the race (menu.h) */
    menu_mode_boost = app_mirror_mode_boost;   /* the seconds until a mode gives the boost (menu.h) */
    menu_mode_raw = app_mirror_mode_raw;    /* a mode's raw flight: no map, frame rate or Now playing (menu.h) */
    {
        void app_sound_cue(int cue);        /* app_sound.c */
        menu_mode_cue = app_sound_cue;      /* a game mode's cue as its `say` line changes (menu.h) */
    }
    menu_tv = app_tv_on();                  /* Piconet TV: the observer's parts only (menu.h) */
    fprintf(stderr, "menu chat: the keyboard's Enter opens the chat's line wherever the box shows and confirms nothing; "
                    "on keyboard and mouse the main page, ONLINE, QUICK PLAY and the lobby are the pointer's (Esc, Enter, Tab)\n");
    if (menu_init(app_arena, &c) != 0)
        app_fail("the menu does not start (menu_init, fonts in %s)", app_menu_fonts);
    extern int app_start_hold;   /* app_main.c: the program's first race picture waits for Aurora once */
    app_start_hold = 1;
    menu_tune_set_panel(menu_tune_panel());   /* the F1 panel (menu_tune_panel.cpp) */
    gfx_set_view_hook(menu_view, 0);
    gfx_set_overlay_hook(menu_overlay, 0);
    app_hud_start();                        /* the game's HUD: one answer a frame (app_hud.h) */
    app_mirror_start();                     /* Mirror mode's views and columns (app_mirror.h) */
    menu_mirrored = app_mirror_setting_on;  /* (and the course cards' tracks, menu_trackmap.c: the setting, never a mode's) */
    s_on = 1, s_frame = 0, s_last = now_s();
    if (app_tv_on()) {   /* Piconet TV (app_tv.h): the menu's parts over races (the observer's, the HUD's), no page */
        menu_hide();
        app_say("menu: Piconet TV: no page shown, the demo race between the lobby's races");
    }
    /* the course switch behind the menu: the menu's circle and blend (app_races.h) */
    app_races_show_start = menu_course_switch_start, app_races_show_kept = menu_course_switch_kept;
    app_races_show_cut = menu_course_switch_cut, app_races_show_cancel = menu_course_switch_cancel;
    app_races_leaving = app_menu_races_leaving;
    /* the live fade (app_races.h): the outgoing race's layer copied and its camera, the menu's */
    app_races_layer_kept = menu_gx_layer_keep, app_races_layer_flags = menu_layer_flags;
    app_races_view_kept = menu_gx_view_keep;   /* (a view's picture to its key: app_races.h "Views") */
    app_races_layer_ready = menu_gx_layer_ready;
    gfx_set_layer_view_hook(menu_layer_view);
    app_say("menu: on over the demo race (%s input)", app_menu_script ? "scripted" : "the controllers' (app_input.c)");
    veil_show();   /* (the start's veil: shown from the first frame drawn whole, below) */
    {
        void app_dvd_mark(const char *what);
        app_dvd_mark("the menu is on");
    }
}

/* the pointer over the menu (app_input.h; menu.h menu_hover, menu_click): its look, pointer_active over an item, the
 * plain pointer elsewhere (the Garage's pages keep it shown at rest, the menus over the demo race do not); the item it
 * moves onto takes the focus (never while it rests: a pad's focus stays); a click at the left button's release over
 * the item it went down on (on an item that drags, at the press) */
static void menu_pointer_look(void)
{
    app_pointer pt;
    app_input_pointer(&pt);
    int keep = 0;
    const int row = menu_pointer_at(pt.x, pt.y, pt.valid, &keep);
    const int look = menu_pointer_kind();
    static int plog = -1;   /* (tests, APP_INPUT_POINTER_LOG: the clicks and the look asked; read once) */
    if (plog < 0)
        plog = getenv("APP_INPUT_POINTER_LOG") != NULL;
    static float lx, ly;
    static int lvalid, down = -1, down_page = -1;
    static uint32_t moved_at;
    /* moved: a new place since the last frame (not the first sample: a pointer resting over the window at the start
     * takes nothing) */
    const int moved = pt.valid && lvalid && (fabsf(pt.x - lx) >= 0.5f || fabsf(pt.y - ly) >= 0.5f);
    lx = pt.x, ly = pt.y, lvalid = pt.valid;
    if (moved)
        moved_at = s_frame + 1;
    menu_hover(row, moved, keep || (moved_at && s_frame + 1 - moved_at < 120));   /* (shown: app_window.c's rest rule, 2 s) */
    menu_state m;
    menu_get_state(&m);
    if (pt.pressed & 1) {
        if (row >= 0 && menu_look_takes_press(look))
            menu_click(row, MENU_BTN_OK), down = -1;       /* a drag starts at the press */
        else
            down = row, down_page = m.page;
    }
    if (pt.released & 1) {
        if (down >= 0 && row == down && m.page == down_page) {
            menu_click(row, MENU_BTN_OK);
            if (plog)
                app_say("menu: frame %u: a click on item %d of page %d (at its release)", s_frame, row, m.page);
        }
        down = -1;
    }
    if (pt.valid && pt.wheel != 0 && menu_chat_wheel(pt.x, pt.y, pt.wheel))
        pt.wheel = 0;                /* the wheel over the chat box scrolls it alone (menu_social.c: WoW's chat frame) */
    if (row >= 0 && pt.wheel != 0)   /* the wheel over a row steps its value (left, right) */
        menu_click(row, pt.wheel > 0 ? MENU_BTN_RIGHT : MENU_BTN_LEFT);
    int bar_wheel = 0;
    if (row < 0 && pt.valid && pt.wheel != 0)   /* over a list's scroll bar: the list scrolls (and nothing else) */
        bar_wheel = menu_pointer_wheel(pt.x, pt.y, pt.wheel);
    menu_pointer(pt.x, pt.y, pt.valid, pt.held);   /* the Garage's drags (the ring, the bars, the rail) */
    if (s_sptr.on)                                 /* the online pieces' lists and fields: a script's pointer, else this */
        menu_ui_pointer(s_sptr.x, s_sptr.y, s_sptr.valid, s_sptr.held, s_sptr.wheel), s_sptr.wheel = 0;
    else
        menu_ui_pointer(pt.x, pt.y, pt.valid, pt.held, bar_wheel ? 0 : pt.wheel);
    app_input_pointer_wanted(keep ? APP_CURSOR_POINTER : APP_CURSOR_NONE);
    /* the one table from what the item is (menu.h enum menu_look) to the cursor shown (owner 11-28): a slider's control
     * is pointer_active over it and held, a timeline is scrub, and a thing moved freely is pointer_active too for now
     * ("make it a normal pointer": a later drawing swaps in at its two lines; the claw's grab / grabbing art stays in
     * cursors/set/, unreferenced by the menu) */
    static const int looks[MENU_LOOKS] = {
        [MENU_LOOK_PLAIN] = APP_CURSOR_POINTER,     [MENU_LOOK_ACTIVE] = APP_CURSOR_ACTIVE,
        [MENU_LOOK_SLIDE] = APP_CURSOR_ACTIVE,      [MENU_LOOK_SLIDING] = APP_CURSOR_ACTIVE,
        [MENU_LOOK_SCRUB] = APP_CURSOR_SCRUB,       [MENU_LOOK_SCRUBBING] = APP_CURSOR_SCRUB,
        [MENU_LOOK_GRAB] = APP_CURSOR_ACTIVE,       [MENU_LOOK_GRABBING] = APP_CURSOR_ACTIVE,
        [MENU_LOOK_CROSS] = APP_CURSOR_CROSS,       [MENU_LOOK_EYEDROPPER] = APP_CURSOR_EYEDROPPER,
        [MENU_LOOK_ROTATE] = APP_CURSOR_ROTATE,     [MENU_LOOK_SCALE_EW] = APP_CURSOR_SCALE_EW,
        [MENU_LOOK_SCALE_NWSE] = APP_CURSOR_SCALE_NWSE, [MENU_LOOK_SCALE_NESW] = APP_CURSOR_SCALE_NESW,
        [MENU_LOOK_ORBIT] = APP_CURSOR_ORBIT};
    const int kind = looks[look >= 0 && look < MENU_LOOKS ? look : 0];
    app_input_pointer_kind(kind);
    static int said = -1;   /* (the look asked, at each change of the look) */
    if (look != said && plog) {
        const char *app_cursor_name(int kind);
        app_say("menu: frame %u: the pointer's look %d asked: cursor %s (item %d%s)", s_frame, look, app_cursor_name(kind), row,
                menu_look_takes_press(look) ? ", takes the press" : "");
    }
    said = look;
}

/* while the name is typed: the pads' buttons only, of the ports whose device is no keyboard (the keys are letters) */

/* APP_HFR_PICTURE_LOG=1 (a test): every picture's camera, for the smoothness of the menu's camera moves at high refresh
 * (README.md "High refresh: every picture on its path"). At the frame tick, the camera the last true picture drew (a T
 * row); the pictures between it and the next come in app_core.cpp's request (B rows), none when the core made none */
int app_hfr_picture_log(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("APP_HFR_PICTURE_LOG") != NULL;
    return on;
}
static void picture_log_true(void)
{
    if (!app_hfr_picture_log())
        return;
    float v[12], fovy, shift;
    double at;
    const int k = menu_drawn_camera(v, &fovy, &shift, &at);
    if (!k)
        return;
    char move[32];
    menu_move_name(move, sizeof move);
    uint64_t app_frame_number(void);
    /* the eye -R^T t and the look direction -z */
    const float e[3] = {-(v[0] * v[3] + v[4] * v[7] + v[8] * v[11]), -(v[1] * v[3] + v[5] * v[7] + v[9] * v[11]),
                        -(v[2] * v[3] + v[6] * v[7] + v[10] * v[11])};
    fprintf(stderr, "hfrpic T %llu %.6f %d %s %.5f %.5f %.5f %.6f %.6f %.6f %.6f %.6f %.6f %.4f %.5f\n",
            (unsigned long long)app_frame_number(), at, k, move, e[0], e[1], e[2], -v[8], -v[9], -v[10], v[4], v[5], v[6],
            fovy, shift);
}

/* ---- The start's veil (gfx.h gfx_veil; Aurora's aurora_present_veil) ----
 * The owner, 2026-11-19, the first start of a new build: "I saw a half rendered version of the track and then the main
 * menu popped up". A cache not prepared for the player's look (Per-pixel lighting's lit pipelines, a new Aurora, a new PC)
 * leaves draws out of the first frames while their pipelines compile (~coldstart/README.md: 1297 of 1361 draws left out of
 * the demo's first picture, whole only 2 s later). So the start's picture is held black (the boot's own: its frames before
 * the race are black, the demo's first pictures the game's fade from black) from Aurora's first one, every frame still drawn
 * underneath so each draw's pipeline is asked for at once (as the course switch's warm-up asks its coming race's: Aurora counts
 * the draws left out, app_races.c warm_ready), and shown at the first frame Aurora draws whole once the menu is on over the
 * demo race: Aurora decides that frame itself, at its present, so no frame with a draw left out gets through between the
 * host's word and the picture, and only from the frames handed to it after the word (at a start Aurora can be 100+ frames
 * behind: the boot's black ones, each "whole", came first and showed the race's next frames, draws left out, 2026-11-19 r4). Bounded: VEIL_CAP_S after the menu came on it is shown whole or not; with a warm cache the
 * menu's first frame is whole and nothing is held. APP_VEIL=0: no veil (as before). */
#define VEIL_CAP_S 5.0
/* (nogx6v, main's (a): the pipelines a screen needs made BEFORE it shows) while Aurora says the veil is held for its own
 * renderer's pipelines (gfx_veil 3: fzr's makers still at the screen's forms, or its draws left out), the cap is
 * VEIL_MAKING_CAP_S instead: frames keep coming under it (the window and the game thread never wait), the picture shows when
 * they are made; the hold's time is in Aurora's "[veil] shown" line. APP_VEIL_MAKING_CAP=S: another cap (seconds) */
/* (nogx11, main's decision 1: NO CAP. The owner chose "prepare all up front": the preparing screen holds until EVERY job is made,
 * cold and warm. The cap is only a HANG GUARD (10 minutes); if it ever fires it is said loudly) */
#define VEIL_MAKING_CAP_S 600.0
static double s_veil_t0;
static int s_veil_making_said;
static int s_veil;   /* 1 held, 2 asked to show, 0 shown or none */

void app_menu_veil_start(void)
{
    const char *off = getenv("APP_VEIL");
    if ((off && off[0] == '0') || gfx_veil(1) < 0)
        return;
    s_veil = 1;
}

/* (nogxG, the owner 2026-11-23: "While the ring is on nothing should be playing in the background") the preparing screen is on:
 * the start's veil still holds and the renderer prepares every pipeline up front (its ring and words are the picture). While it
 * is, no sound goes to the device (app_main.c) and the menu takes no button */
int app_menu_preparing(void) { return s_veil != 0 && gfx_prepared_up_front(); }

/* (render1-vk149) the veil is asked to show only once the boot's demo race rests (app_races.c app_races_boot_unseen): its
 * settling steps are drawn under the cover, every draw's form asked there, and the first picture shown is the menu's over
 * the machine at rest. Before, those frames were not drawn at all (render1-vk145), so the start gate found nothing left to
 * make, its lift came with no scene drawn, and the scene's first drawn frame made a form after the lift (bg_big.gma's, in
 * every walk). The cover lifts when the first scene has been drawn */
static int s_veil_asked;   /* the menu came on: the veil to show once the boot's demo is seen */
static void veil_show(void)
{
    if (s_veil != 1)
        return;
    if (app_races_boot_unseen()) {
        s_veil_asked = 1;
        return;
    }
    s_veil_asked = 0;
    s_veil = gfx_veil(0) > 0 ? 2 : 0;
    s_veil_t0 = now_s();
}

/* the start's veil still holds (THE HAND-OVER CHECK judges no frame under it: app_sceneload.c ho_frame) */
int app_menu_veiled(void) { return s_veil != 0 || s_veil_asked; }

static void veil_frame(void)
{
    if (s_veil_asked)
        veil_show();
    if (s_veil != 2)
        return;
    const double t = now_s() - s_veil_t0;
    int state = gfx_veil(2);
    double cap = VEIL_CAP_S;
    if (state == 3) {
        const int cap_ms = app_start_veil_making_cap_ms();   /* (APP_VEIL_MAKING_CAP, latched at the start: entry_cpu.c) */
        cap = cap_ms > 0 ? cap_ms / 1000.0 : VEIL_MAKING_CAP_S;
        if (!s_veil_making_said && t >= VEIL_CAP_S) {
            s_veil_making_said = 1;
            app_say("start: the veil held past %.0f s for the renderer's pipelines (no cap: until every one is made; hang guard %.0f min): "
                    "frames go on under it", VEIL_CAP_S, cap / 60.0);
        }
    }
    if (state > 0 && t >= cap) {
        if (state == 3)   /* (nogx11: the preparation's hang guard: never in a sound start) */
            app_say("start: !!! THE PREPARATION'S HANG GUARD FIRED: the renderer's pipelines were still being made %.1f minutes after "
                    "%s: the picture shown, NOT whole (a hang or a fault: report it) !!!", t / 60.0, s_veil_at);
        state = gfx_veil(-1), app_say("start: the veil's cap: the picture shown %.0f ms after %s, whole or not", t * 1e3, s_veil_at);
    }
    else if (state == 0)
        app_say("start: the picture shown %.0f ms after %s (held black until a frame was drawn whole)", t * 1e3, s_veil_at);
    if (state <= 0)
        s_veil = 0;
}

/* each frame of the mode machine (app_direct.c's hook): the buttons and the clock */
/* tests: APP_ATTENTION_TEST=FRAME=MOMENT[,FRAME=MOMENT...] calls app_sound.c app_sound_attention(MOMENT) at that program
 * frame, as the lobby's moments do (net_lobby.h: 0 the course vote, 1 the machine stage, 2 a warning notice, 3 an urgent
 * one), so a run with no server shows what Lobby sounds volume and Silent notices do (its log line: "attention: ...") */
static void attention_test(void)
{
    void app_sound_attention(int moment);
    uint64_t app_frame_number(void);
    static const char *at;
    static int read;
    if (!read++)
        at = getenv("APP_ATTENTION_TEST");
    while (at && *at) {
        const unsigned long long f = strtoull(at, NULL, 10);
        const char *eq = strchr(at, '=');
        if (!eq || app_frame_number() < f)
            return;
        const int moment = atoi(eq + 1);
        const char *end = strchr(eq + 1, ',');
        at = end ? end + 1 : NULL;
        app_say("attention: test: frame %llu: moment %d (APP_ATTENTION_TEST)", (unsigned long long)app_frame_number(), moment);
        app_sound_attention(moment);
    }
}

void app_menu_frame(void)
{
    if (!s_on) {
        veil_frame();   /* (render1-vk21: a demo start with no menu has the start's veil too: app_menu_start) */
        return;
    }
    emblem_avatar_frame();   /* (the avatar told to the link at the first frame and at each change: menu_emblem_store.h) */
    veil_frame();
    attention_test();
    app_prepgfx_frame();   /* (APP_FRAME_STATS=1: the frame times, app_prepgfx.c) */
    picture_log_true();
    const double t = now_s();
    /* ONE OWNER OF THE PAD (app_padowner.c): the menu's buttons are the share of the menu side's owners this frame (a
     * menu page, the drive, the sheet over it, the spectate column, the replay bar, the pause menu, a field, the race's
     * chat), each press its owner's for its whole hold; the preparing screen, a control being set and the game's own get
     * none of them. A script's buttons are the pads', routed alike */
    uint32_t script = 0;
    if (app_menu_script)
        script = script_held(s_frame), script_events(s_frame), script_mouse(s_frame), script |= script_pad_buttons();
    uint32_t held = app_pad_owner_menu_frame(app_menu_script != NULL, script);
    app_flow_frame();   /* (where the player is: the line at each change, THE FLOW CHECK: app_flow.c) */
    /* (a control being set: its press read by the capture itself, app_input_capture_poll, after the owner took the frame
     * as the capture's: the press that sets it is never the menu's, its hold nobody's until let go) */
    capture_frame();
    /* the keyboard's own keys (the editors' shortcuts: menu.h MENU_KEY_*): a script's, else the window's while the keys
     * are a menu owner's and not a field's letters */
    menu_set_keys(app_menu_script ? s_skeys : app_pad_owner_menu_keys(window_menu_keys()));
    music_key_frame();   /* the M key: Music On / Off anywhere (app_music_set) */
    static int pointer_log = -1;   /* (a test's switch, read once) */
    if (pointer_log < 0)
        pointer_log = getenv("APP_INPUT_POINTER_LOG") != NULL;
    if (pointer_log) {   /* a test's view of the pointer (app_input.h), when it changes */
        static app_pointer was;
        app_pointer pt;
        app_input_pointer(&pt);
        if (pt.valid != was.valid || pt.source != was.source || (int)pt.x != (int)was.x || (int)pt.y != (int)was.y ||
            pt.held != was.held || pt.pressed || pt.released || pt.wheel != 0)
            app_say("input: pointer at menu frame %u: %s, %s %.0f %.0f, held %d pressed %d released %d wheel %.1f", s_frame,
                    pt.source ? "the analog cursor" : "the mouse", pt.valid ? "at" : "not on the picture, last", pt.x, pt.y,
                    pt.held, pt.pressed, pt.released, pt.wheel);
        was = pt;
    }
    /* Solo and Practice (their pages, their races; never online or the lobby): port 1 with no controller, the first
     * press of another pad takes it, drawn as the small port-1 chip (menu_ctl.h mctl_note_took) */
    {
        app_core_practice_view pv;
        const int practice = app_core_practice(&pv) && !app_core_online_shown();
        if (menu_on_solo() || practice) {
            const int kind = app_input_take_port1();
            if (kind >= 0)
                mctl_note_took(0, kind);
        }
    }
    /* online, over the player's own race: port 1 set and its pad missing, a chip on the HUD while it is (menu_ctl.h
     * mctl_note_missing; never the race's own: nothing stands, the race goes on) */
    {
        static int kind = MCTL_XBOX, kb, was_online, as_online = -1;
        if (as_online < 0)   /* tests: APP_TEST_ONLINE_CHIP=1, an offline race as online here (app_pause.c: no pause) */
            as_online = getenv("APP_TEST_ONLINE_CHIP") != NULL;
        const int online = app_core_online_shown() || as_online;
        if (online && !was_online)   /* the race's start: the keyboard is the player's own when port 1 has it now */
            kb = app_input_port_keyboard(0);
        was_online = online;
        /* the player's: port 1 connected, not through the keyboard a first start falls back to (no controller settings:
         * port 1 follows the devices) when the player drove with a pad */
        const int live = app_input_port_connected(0) && (!app_input_port_keyboard(0) || kb);
        if (live)
            kind = app_input_port_device_kind(0);
        mctl_note_missing(online && app_input_port_setting(0) != APP_PORT_NONE && !live ? 0 : -1, kind);
    }
    /* our pause menu over a practice or a race of the lobby (app_pause.c, menu_pause.c), and a replay's bar (app_replays.c):
     * each its own owner's share (app_padowner.c) */
    {
        int app_frames_on_clock(void);
        void app_pause_frame(uint32_t held, double dt);
        app_pause_frame(held & app_pad_owner_takes(PO_PAUSE), app_menu_script ? 1.0 / 60.0 : !app_frames_on_clock() ? 1001.0 / 60000.0 : t - s_last);
        void app_replays_frame(uint32_t held, double dt);   /* app_replays.c: a replay of the Replays page that plays */
        app_replays_frame(held & app_pad_owner_takes(PO_REPLAY), app_menu_script ? 1.0 / 60.0 : !app_frames_on_clock() ? 1001.0 / 60000.0 : t - s_last);
    }
    {
        unsigned app_window_size_serial(void);
        static unsigned size_seen;   /* the window resized (Windowed, a switch of Display mode): the menu's picture width */
        static int resize_test = -1;   /* (a test's switch, read once) */
        if (resize_test < 0)
            resize_test = getenv("APP_MENU_RESIZE_TEST") != NULL;
        if (resize_test || app_window_size_serial() != size_seen) {
            size_seen = app_window_size_serial();
            menu_set_picture_width(picture_across());   /* (or the test's width this frame) */
        }
    }
    import_save_frame();                   /* Options' Import save: the file dialog's answer */
    timeattack_export_frame();             /* TIME ATTACK's EXPORT GHOST: the save dialog's answer */
    menu_tune_frame(app_menu_script ? 1.0 / 60.0 : t - s_last);   /* menu-tune.txt read again, the F1 panel */
    app_open_frame();                      /* files opened (the command line, or handed over: app_open.h) */
    if (app_modes_frame())                 /* a scan of the modes done (its worker): the page reads the list again */
        menu_modes_changed();
    app_presets_frame();                   /* the presets' scans taken (their worker): menu_presets_rev moves on */
    app_create_frame();                    /* Create: the mods' and the stat packs' workers, a dialog's answer (app_create.c) */
    menu_input(held);
    race_ask();   /* (the RACE page's race and Practice's: asked, or prepared before START) */
    lobby_course();
    exit_ask();
    /* the menu's clock: the host's for a player; a field a frame for a script or a run not paced on the clock (a test's
     * lockstep, --no-pace: app_frames_on_clock), so that two runs alike give alike pictures */
    int app_frames_on_clock(void);
    static int host_clock = -1;   /* APP_MENU_HOST_CLOCK=1 (a test): a script's run on the host's clock all the same */
    if (host_clock < 0)
        host_clock = getenv("APP_MENU_HOST_CLOCK") != NULL;
    const double dt = app_menu_script && !host_clock ? 1.0 / 60.0 : !app_frames_on_clock() ? 1001.0 / 60000.0 : t - s_last;
    menu_update(dt);
    app_views_frame();   /* the views (app_views.h): booted, shown, let go, looped, by what the menu now wants */
    /* the menu's next step for the pictures between (app_menu_view_between): its last, within half a field to a field
     * and a half of the console's (a stall's long step is not the next one's) */
    s_menu_step = dt < 0.5 * (1001.0 / 60000.0) ? 0.5 * (1001.0 / 60000.0) : dt > 1.5 * (1001.0 / 60000.0) ? 1.5 * (1001.0 / 60000.0) : dt;
    s_last = t;
    menu_state m;
    menu_get_state(&m);
    if (m.page != s_said.page || m.hover != s_said.hover || m.moving != s_said.moving)
        app_say("menu: frame %u: page %d hover %d%s (held %X)", s_frame, m.page, m.hover, m.moving ? " moving" : "", held);
    {   /* the health line: the image service's counts (menu_gx.h). Pictures made (menu_art.c's resampled and uploaded on
         * this thread): a page, or a page of Options, makes its own on its first frame and an animation on a few (its
         * sizes on menu_art.c's ladder); a page that makes them on many frames drops the game's frames (2026-11-16: 50 of
         * 60). Failures (no slot, no memory) and the caches' images given back for another owner are said with each
         * owner's slots in use. APP_MENU_ART_LOG=1 (tests): every frame's count, when not 0; APP_MENU_IMAGES_LOG=1: the
         * slots each 60 frames */
        static unsigned made, with, frames, failed, evicted, of[MENU_GX_OWNERS];
        static int each = -1, slots = -1;
        if (each < 0)
            each = getenv("APP_MENU_ART_LOG") != NULL, slots = getenv("APP_MENU_IMAGES_LOG") != NULL;
        menu_gx_image_count c;
        menu_gx_image_counts(&c, 1);
        unsigned n = 0;
        for (int o = 0; o < MENU_GX_OWNERS; o++)
            n += c.made[o], of[o] += c.made[o], failed += c.failed[o], evicted += c.evicted[o];
        if (each && n)
            app_say("menu: frame %u: %u pictures made (page %d%s)", s_frame, n, m.page, m.moving ? ", moving" : "");
        made += n, with += n != 0;
        if (++frames >= 60) {
            char by[256] = "", in_use[320] = "";
            for (int o = 0, k = 0, u = 0; o < MENU_GX_OWNERS; o++) {
                if (of[o] && k < (int)sizeof by)
                    k += snprintf(by + k, sizeof by - (size_t)k, "%s%s %u", k ? ", " : "", menu_gx_owner_word(o), of[o]);
                if (c.used[o] && u < (int)sizeof in_use)
                    u += c.budget[o] ? snprintf(in_use + u, sizeof in_use - (size_t)u, "%s%s %d/%d", u ? ", " : "", menu_gx_owner_word(o), c.used[o], c.budget[o])
                                     : snprintf(in_use + u, sizeof in_use - (size_t)u, "%s%s %d", u ? ", " : "", menu_gx_owner_word(o), c.used[o]);
            }
            if (with >= 10)
                app_say("menu: %u pictures made on %u of the last 60 frames (page %d; %s): each one on the main thread, "
                        "frame after frame (menu_art.c)", made, with, m.page, by);
            if (failed || evicted || slots)
                app_say("menu: images: %u failed, %u given back by the caches, in the last 60 frames; slots %d of %d (%s)", failed,
                        evicted, c.in_use, c.pool, in_use);
            made = with = frames = failed = evicted = 0;
            memset(of, 0, sizeof of);
        }
    }
    s_said = m;
    menu_pointer_look();
    hud_frame(t);
    drive_frame();   /* (after the menu's clock: a flight that lands in this frame is said in it, before its steps) */
    s_frame++;
}

/* ---- high refresh: THE ONE BETWEEN (render1-vk164; fzgx-docs agent_docs/render1/camera-handover.md "Session 7") ----
 * The core's run ahead asks the host for the camera of each picture between the last true picture and the next
 * (runahead.h SetHostCamera, at DRAW_ASK = 1: this frame's steps have run). Every such picture, whoever's camera it is, is
 * answered by one rule: the picture's moment between THE CAMERA DRAWN at the last true frame (the view watch:
 * app_sceneload.c app_view_drawn) and THIS STEP's CAMERA AS THE NEXT TRUE FRAME WILL DRAW IT (menu.c menu_step_view: the
 * owner's declared next view, else the camera the step put into the game's record, ours, else the game's own record), the
 * eye straight, the turn by its rotation, the field and the lens shift straight (cp_carry: the core's own blend of the
 * game's camera, runahead.cpp BlendView, is the same rule). So a picture between lies on the way between its two true
 * frames by construction, whatever clock each camera runs on and however many steps a watched race took in the frame. A cut
 * is said by its owner (a world change's cut: app_sceneload_cut_pending): the pictures hold the true view. Where neither
 * end is a camera of ours (the game's own both ways) the core answers with its own blend and its own cuts (-1). Before it,
 * seven functions answered (app_menu.c's menu path on the menu's clock; menu.c menu_change_between, menu_flight_press_between,
 * menu_into_ours_between, dl_view_at; the readers' own between branches), each with its own clock: the way back off a
 * watch drifted 0.1-3.6 units off its way, the owner's LEAVE RACE turned 0.6 / 1.2 / 1.8 degrees off (try 12) */
/* the menu's own corrections for the pictures of the request being made (menu.h menu_host_at), in the order the core
 * asks for their views: app_core.cpp hands them to Aurora with the request */
enum { HOST_KINDS = MENU_HOST_KINDS };
static float s_menu_host[7][HOST_KINDS][16];
static int s_menu_host_n;
static float s_pic_A[7][12], s_pic_shift[7];   /* each picture's lens as told (APP_HFR_PICTURE_LOG) */

/* APP_HFR_PICTURE_LOG: the k-th picture's lens (proj, menu.h) and lens shift as told; 0 none (the game's camera) */
int app_menu_picture_lens(uint32_t k, float A[12], float *shift)
{
    if ((int)k >= s_menu_host_n)
        return 0;
    memcpy(A, s_pic_A[k], sizeof s_pic_A[k]);
    *shift = s_pic_shift[k];
    return 1;
}
int app_menu_host(const float **corrections, uint32_t *kinds)
{
    *corrections = &s_menu_host[0][0][0], *kinds = HOST_KINDS;
    return s_menu_host_n;
}

/* held pictures (the core's runahead.h SetHostHeld): a frame the race has no pictures between for (a course switch's cut,
 * a camera cut) while the menu is up. The race's picture is held; the menu's own drawing is moved by its corrections at
 * each picture's moment, with the true picture's lens (the identity: no lens of a picture between) */
int app_menu_held(void)
{
    static int off = -1;   /* APP_HFR_HELD=0: none (the way before, for comparisons) */
    if (off < 0) {
        const char *e = getenv("APP_HFR_HELD");
        off = e && e[0] == '0';
    }
    return !off && s_on && menu_active();
}

int app_menu_host_held(const float *fractions, uint32_t pictures, const float **corrections, uint32_t *kinds)
{
    s_menu_host_n = 0;
    for (uint32_t k = 0; k < pictures && k < 7; k++) {
        float h[MENU_HOST_KINDS][16];
        if (!menu_host_at(fractions[k] * s_menu_step, h))
            for (int j = 0; j < MENU_HOST_KINDS; j++)
                for (int i = 0; i < 16; i++)
                    h[j][i] = i % 5 == 0 ? 1.0f : 0.0f;
        memcpy(s_menu_host[k], h, sizeof h);
        for (int i = 0; i < 12; i++)
            s_pic_A[k][i] = i % 5 == 0 ? 1.0f : 0.0f;
        s_pic_shift[k] = 0;
        s_menu_host_n++;
    }
    return app_menu_host(corrections, kinds);
}

uint64_t app_frame_number(void);
static struct {
    int on, held, ours0, ours1;
    cp_local c0, c1;           /* (the two ends in the world: cp_local of the identity) */
    float shift0, shift1;      /* (the lens shift as the projection's P02) */
    float aspect;
    char who[96];
} s_btw;
static const float BTW_WORLD[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
const char *app_menu_between_who(void) { return s_btw.on ? s_btw.who : "the core's blend of the game's camera"; }
int app_menu_between_held(void) { return s_btw.on && s_btw.held; }
/* (hfr-flip) THE FAR END's FIELD, checked: each new request's drawn field (the near end, from the projection drawn) against
 * the far end the request before carried its pictures between to (the next true view's, as projected). Off by more than
 * FAR_FIELD_OFF of the tangent is a FAILURE: the pictures between went to another field than the next true picture's, and
 * the picture jumps back at each true one (High refresh's sawtooth: 2026-12-02, every picture between of the menu's pages
 * in the game's own Wide Screen, the near end cut by 0.8660254 and the far end not, a 14% zoom at 60 Hz) */
#define FAR_FIELD_OFF 0.002
#define FAR_DEGREES 57.29577951308232   /* (degrees a radian) */
static struct {
    int have;            /* the request before's far end is kept */
    uint64_t frame;      /* the frame drawn at that request */
    double tan;          /* its far end's field (the half tangent, as projected) */
    unsigned judged, failures;
    double worst;
    uint64_t worst_f;
} s_far;
/* the request's two ends: 1 the host answers */
static int between_ends(void)
{
    uint64_t f;
    float v0[12], p0[7], v1[12], sh1, field0;
    double tan1;
    int kind0;
    s_btw.on = 0;
    if (!s_on || gfx_background || !app_view_drawn(&f, v0, p0, &kind0, &field0) || !(p0[3] > 0) || !(p0[1] > 0)) {
        s_far.have = 0;
        return 0;
    }
    /* the far end's check: this frame's drawn field is the next true view the last request's pictures went to */
    if (s_far.have && f == s_far.frame + 1) {
        const double off = fabs(s_far.tan * p0[3] - 1.0);
        s_far.judged++;
        if (off > s_far.worst)
            s_far.worst = off, s_far.worst_f = f;
        if (off > FAR_FIELD_OFF && s_far.failures++ < 8)
            fprintf(stderr, "[camera] FAILURE: the one between's far end: frame %llu drew a field of %.3f deg, its pictures between "
                    "went to %.3f deg (%.2f%% off: they jump back at each true picture)\n", (unsigned long long)f,
                    2.0 * atan(1.0 / p0[3]) * FAR_DEGREES, 2.0 * atan(s_far.tan) * FAR_DEGREES, 100.0 * off);
    }
    s_far.have = 0;
    const int kind1 = menu_step_view(v1, &tan1, &sh1);
    if (kind1 < 0 || (kind0 == 0 && kind1 == 0))
        return 0;   /* (the game's own camera both ways: the core's blend and its own cuts) */
    /* the near end is the projection drawn, the far end a camera record's field (menu_step_view: ours, or the game's): the far
     * end goes through the game's own rule from a record's field to its projection, as measured at the near end (the field
     * drawn over the record's it was made from: 0.8660254 in the game's Wide Screen, 1 in true widescreen or Normal). Without
     * it every picture between went toward the uncut field and the true picture came back to the cut one */
    const double drawn = 2.0 * atan(1.0 / p0[3]) * FAR_DEGREES, cut = field0 > 0 ? drawn / field0 : 1.0;
    if (cut > 0.5 && cut < 1.5 && tan1 > 0)
        tan1 = tan(cut * atan(tan1));
    if (!cp_local_of(BTW_WORLD, v0, 1.0 / p0[3], &s_btw.c0) || !cp_local_of(BTW_WORLD, v1, tan1, &s_btw.c1))
        return 0;
    s_btw.shift0 = p0[2], s_btw.shift1 = 2.0f * sh1, s_btw.aspect = p0[3] / p0[1];
    s_btw.ours0 = kind0 != 0, s_btw.ours1 = kind1 != 0;
    s_btw.held = app_sceneload_cut_pending() != 0 || app_menu_veiled();   /* (a world change's cut; the start's veil: nothing seen) */
    snprintf(s_btw.who, sizeof s_btw.who, "the one between (%s to %s%s)", kind0 == 2 ? "ours in the record" : kind0 == 1 ? "the menu's" : "the game's",
             kind1 == 2 ? "ours" : "the game's", s_btw.held ? "; held: a cut or the veil" : "");
    s_btw.on = 1;
    if (!s_btw.held)   /* (held: the pictures stay at the true view, no far end to judge) */
        s_far.have = 1, s_far.frame = f, s_far.tan = s_btw.c1.tan;
    return 1;
}
/* the run's end (app_step.c): the far end's check */
void app_menu_between_say(void)
{
    if (s_far.judged)
        fprintf(stderr, "[camera] the one between's far end: %u requests judged against the next true picture's field, %u FAILURES "
                "(over %.1f%% of the field's tangent), the largest off %.3f%% (frame %llu)\n", s_far.judged, s_far.failures,
                100.0 * FAR_FIELD_OFF, 100.0 * s_far.worst, (unsigned long long)s_far.worst_f);
}
int app_menu_view_between(double t, const float poses[30][12], float view[12])
{
    (void)poses;
    if (t == 0) {
        s_menu_host_n = 0;   /* (a new request: its true view is asked first) */
        between_ends();
    }
    if (!s_btw.on)
        return -1;
    const double x = s_btw.held || !(t > 0) ? 0 : t < 1 ? t : 1;
    cp_local o;
    float rigid[12], eye[3];
    cp_carry(&s_btw.c0, &s_btw.c1, x, &o);
    if (!cp_view_of(BTW_WORLD, &o, rigid, eye))
        return 0;
    /* the picture's own lens folded in against the true picture's (its field and lens shift: x' = a x + b z, y' = a y) */
    const double tan0 = s_btw.c0.tan;
    const float a = o.tan > 0 ? (float)(tan0 / o.tan) : 1.0f,
                b = (float)((s_btw.shift1 - s_btw.shift0) * x * tan0 * s_btw.aspect);
    float A[12] = {a, 0, b, 0, 0, a, 0, 0, 0, 0, 1, 0};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            view[4 * i + j] = A[4 * i] * rigid[j] + A[4 * i + 1] * rigid[4 + j] + A[4 * i + 2] * rigid[8 + j];
    /* the menu's own drawing (its pages, the Garage's room) at the picture's moment: one entry per picture, in order; the
     * identity with no menu drawn */
    if (t > 0 && s_menu_host_n < 7) {   /* (each picture's lens told too: app_core.cpp takes it off for the check) */
        float h[MENU_HOST_KINDS][16];
        if (!menu_active() || !menu_host_at(t * s_menu_step, h))
            for (int j = 0; j < MENU_HOST_KINDS; j++)
                for (int k = 0; k < 16; k++)
                    h[j][k] = k % 5 == 0 ? 1.0f : 0.0f;
        for (int j = 0; j < MENU_HOST_KINDS; j++)
            for (int i = 0; i < 4; i++)
                for (int k = 0; k < 4; k++)
                    s_menu_host[s_menu_host_n][j][4 * i + k] =
                        i == 3 || j >= MENU_HOST_OWN_LENS ? h[j][4 * i + k]
                               : A[4 * i] * h[j][k] + A[4 * i + 1] * h[j][4 + k] + A[4 * i + 2] * h[j][8 + k] + A[4 * i + 3] * h[j][12 + k];
        memcpy(s_pic_A[s_menu_host_n], A, sizeof A);
        s_pic_shift[s_menu_host_n] = (s_btw.shift0 + (s_btw.shift1 - s_btw.shift0) * (float)x) / 2;
        s_menu_host_n++;
    }
    /* APP_HFR_VIEW_LOG=1 (a test): each view asked */
    static int log = -1;
    if (log < 0)
        log = getenv("APP_HFR_VIEW_LOG") != NULL;
    if (log) {
        fprintf(stderr, "hfrview: %llu %.4f %s", (unsigned long long)app_frame_number(), t, s_btw.who);
        for (int i = 0; i < 12; i++)
            fprintf(stderr, " %.6g", view[i]);
        fprintf(stderr, "\n");
    }
    return 1;
}
