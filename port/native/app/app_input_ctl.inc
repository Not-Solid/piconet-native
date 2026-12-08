/* app_input_ctl.inc (part of app_input.c, included at its end: it uses the module's ports, its page's files and its
 * glyph pictures): Options > CONTROLLERS, the program's side of menu/menu_ctl.h (README.md "Input", "Options >
 * CONTROLLERS"). What a port has (its device kind: app_input.c device_kind, the one function), its layout (Default, Alternative,
 * Custom: all three kept in GCPadNew.ini as every mapping is), each of the game's actions as the player's save sets it
 * (the GameCube control) and the input the port's mapping gives that control (the pad's part, its glyph), the parts
 * held now (the live test), the capture of an action's input with a swap when another action had it, and a device
 * that takes a port by a press.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "../menu/menu_ctl.h"

int app_core_saved_bindings(int port, uint8_t out[0x54]);   /* app_core.cpp: the save's button settings */

int app_input_port_device_kind(int port)
{
    const int p = port & 3;
    if (s_ports[p].kind == APP_PORT_ADAPTER)
        return MCTL_GAMECUBE;
    if (s_ports[p].kind != APP_PORT_CONTROLLER)
        return MCTL_NONE;
    page_load();
    const app_input_device *d = s_page[p].device[0] ? app_input_device_find(s_page[p].device) : NULL;
    return device_kind(d);
}

/* ---- the GameCube's controls and their keys ---- */
enum { GC_A, GC_B, GC_X, GC_Y, GC_Z, GC_START, GC_L, GC_R, GC_STICK, GC_CSTICK, GC_DPAD, GC_CONTROLS };
static const char *const s_gc_keys[GC_CONTROLS][4] = {
    {"Buttons/A"}, {"Buttons/B"}, {"Buttons/X"}, {"Buttons/Y"}, {"Buttons/Z"}, {"Buttons/Start"},
    {"Triggers/L", "Triggers/L-Analog"}, {"Triggers/R", "Triggers/R-Analog"},
    {"Main Stick/Up", "Main Stick/Down", "Main Stick/Left", "Main Stick/Right"},
    {"C-Stick/Up", "C-Stick/Down", "C-Stick/Left", "C-Stick/Right"},
    {"D-Pad/Up", "D-Pad/Down", "D-Pad/Left", "D-Pad/Right"}};
static const char s_gc_letter[GC_CONTROLS] = {'A', 'B', 'X', 'Y', 'Z', 'S', 'L', 'R', 'M', 'C', 'D'};
#define ACCEL_KEY "Piconet/Accelerator"

/* the game's stock button settings (main.rel .rodata 0x108, the standard controller's set): the actions' bindings when
 * the save has none */
static const uint8_t s_stock_bindings[0x1C] = {0x00, 0x10, 0x01, 0x00, 0x00, 0x20, 0x00, 0x02, 0x00, 0x00, 0x01, 0x00,
                                               0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x10,
                                               0x00, 0x00, 0x08, 0x00};

/* an action's GameCube control from its binding (fn_1_1DF0's word: the buttons 0..12, the analog halves 12..23; the
 * u16 axis words of fn_1_1FE8 and button_direction: the digital pairs 0..3 (.rodata 0xC4: D-pad left/right, down/up,
 * B/A, Y/X), the stick's x 4 and y 5, the C-stick's 6 and 7, L and R 8). side: -1 the axis's minus half, +1 plus. */
static int gc_of_word(uint32_t w, char *word, size_t size, char *dir)
{
    *dir = 0;
    if (w >> 31) {
        snprintf(word, size, "-");
        return -1;
    }
    static const struct { uint32_t bit; int gc; const char *w; char dir; } t[] = {
        {0x100, GC_A, "A", 0}, {0x200, GC_B, "B", 0}, {0x400, GC_X, "X", 0}, {0x800, GC_Y, "Y", 0}, {0x10, GC_Z, "Z", 0},
        {0x1000, GC_START, "START", 0}, {0x40, GC_L, "L", 0}, {0x20, GC_R, "R", 0},
        {0x1, GC_DPAD, "D-Pad left", 'l'}, {0x2, GC_DPAD, "D-Pad right", 'r'},
        {0x4, GC_DPAD, "D-Pad down", 'd'}, {0x8, GC_DPAD, "D-Pad up", 'u'},
        {0x100000, GC_L, "L", 0}, {0x200000, GC_R, "R", 0},
        {0x3000, GC_STICK, "Stick", 'h'}, {0xC000, GC_STICK, "Stick", 'v'},
        {0x30000, GC_CSTICK, "C-Stick", 'h'}, {0xC0000, GC_CSTICK, "C-Stick", 'v'}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (w & t[i].bit) {
            snprintf(word, size, "%s", t[i].w);
            *dir = t[i].dir;
            return t[i].gc;
        }
    snprintf(word, size, "-");
    return -1;
}
static int gc_of_axis(uint16_t w, int side, char *word, size_t size, char *dir)
{
    *dir = 0;
    if (w >> 15) {
        snprintf(word, size, "-");
        return -1;
    }
    static const struct { uint16_t bit; int gc; const char *w, *minus, *plus; char dir; } t[] = {
        {0x100, GC_L, "L R", "L", "R", 0},
        {0x10, GC_STICK, "Stick", "Stick left", "Stick right", 'h'},
        {0x20, GC_STICK, "Stick", "Stick down", "Stick up", 'v'},
        {0x40, GC_CSTICK, "C-Stick", "C-Stick left", "C-Stick right", 'h'},
        {0x80, GC_CSTICK, "C-Stick", "C-Stick down", "C-Stick up", 'v'},
        {0x1, GC_DPAD, "D-Pad left/right", "D-Pad left", "D-Pad right", 'h'},
        {0x2, GC_DPAD, "D-Pad up/down", "D-Pad down", "D-Pad up", 'v'},
        {0x4, GC_B, "B A", "B", "A", 0}, {0x8, GC_Y, "Y X", "Y", "X", 0}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (w & t[i].bit) {
            int gc = t[i].gc;
            if (side > 0 && gc == GC_L)
                gc = GC_R;
            if (side > 0 && gc == GC_B)
                gc = GC_A;
            if (side > 0 && gc == GC_Y)
                gc = GC_X;
            snprintf(word, size, "%s", side < 0 ? t[i].minus : side > 0 ? t[i].plus : t[i].w);
            *dir = side < 0 ? (t[i].dir == 'h' ? 'l' : t[i].dir == 'v' ? 'd' : 0)
                   : side > 0 ? (t[i].dir == 'h' ? 'r' : t[i].dir == 'v' ? 'u' : 0) : t[i].dir;
            return gc;
        }
    snprintf(word, size, "-");
    return -1;
}

/* the actions' GameCube controls on a port, from the save's standard-controller set (the stock one without a save) */
static void ctl_actions_gc(int p, int gc[MA_ACTIONS], char words[MA_ACTIONS][24], char dirs[MA_ACTIONS])
{
    uint8_t all[0x54];
    const uint8_t *b = app_core_saved_bindings(p, all) ? all : s_stock_bindings;
#define U16(o) ((uint16_t)(b[o] << 8 | b[(o) + 1]))
#define U32(o) ((uint32_t)b[o] << 24 | (uint32_t)b[(o) + 1] << 16 | (uint32_t)b[(o) + 2] << 8 | b[(o) + 3])
    gc[MA_ACCEL] = gc_of_word(U32(0x8), words[MA_ACCEL], 24, &dirs[MA_ACCEL]);
    gc[MA_BRAKE] = gc_of_word(U32(0xC), words[MA_BRAKE], 24, &dirs[MA_BRAKE]);
    gc[MA_SIDE] = gc_of_word(U32(0x10), words[MA_SIDE], 24, &dirs[MA_SIDE]);
    gc[MA_SPIN] = gc_of_word(U32(0x14), words[MA_SPIN], 24, &dirs[MA_SPIN]);
    gc[MA_BOOST] = gc_of_word(U32(0x18), words[MA_BOOST], 24, &dirs[MA_BOOST]);
    gc[MA_SLIDE_L] = gc_of_axis(U16(0x2), -1, words[MA_SLIDE_L], 24, &dirs[MA_SLIDE_L]);
    gc[MA_SLIDE_R] = gc_of_axis(U16(0x2), 1, words[MA_SLIDE_R], 24, &dirs[MA_SLIDE_R]);
    gc[MA_STEER] = gc_of_axis(U16(0x0), 0, words[MA_STEER], 24, &dirs[MA_STEER]);
    gc[MA_CAMERA] = gc_of_axis(U16(0x6), 0, words[MA_CAMERA], 24, &dirs[MA_CAMERA]);
    if (gc[MA_STEER] == GC_STICK)
        snprintf(words[MA_STEER], 24, "Stick"), dirs[MA_STEER] = 0;
    gc[MA_PAUSE] = GC_START, snprintf(words[MA_PAUSE], 24, "START"), dirs[MA_PAUSE] = 0;
#undef U16
#undef U32
}

/* an expression's first input name ("`Trigger R` > 0.97" -> Trigger R) */
static void first_name(const char *expr, char *out, size_t size)
{
    out[0] = 0;
    const char *q = strchr(expr, '`');
    if (q) {
        const char *e = strchr(q + 1, '`');
        snprintf(out, size, "%.*s", e ? (int)(e - q - 1) : 0, q + 1);
    } else {
        size_t n = 0;
        while (expr[n] && expr[n] != ' ' && n + 1 < size)
            out[n] = expr[n], n++;
        out[n] = 0;
    }
}

/* the part an SDL input name is on (sdl_place's places) */
static int part_of_name(const char *n)
{
    int button = 0;
    char dir = 0;
    switch (sdl_place(n, &button, &dir)) {
    case G_FACE:
        return button == SDL_GAMEPAD_BUTTON_SOUTH ? MP_SOUTH : button == SDL_GAMEPAD_BUTTON_EAST ? MP_EAST
               : button == SDL_GAMEPAD_BUTTON_WEST ? MP_WEST : MP_NORTH;
    case G_LSHOULDER: return MP_LB;
    case G_RSHOULDER: return MP_RB;
    case G_LTRIGGER: return MP_LT;
    case G_RTRIGGER: return MP_RT;
    case G_START: return MP_START;
    case G_BACK: return MP_BACK;
    case G_DPAD: return MP_DPAD;
    case G_LSTICK: case G_LTHUMB: return MP_LS;
    case G_RSTICK: case G_RTHUMB: return MP_RS;
    default: return -1;
    }
}
/* a GameCube controller's parts (the adapter's: no mapping of ours) */
static const int s_gc_part[GC_CONTROLS] = {MP_SOUTH, MP_WEST, MP_EAST, MP_NORTH, MP_RB, MP_START, MP_LT, MP_RT, MP_LS,
                                           MP_RS, MP_DPAD};

/* the input a port's mapping gives a GameCube control (for the analog accelerator its own key first) */
static const char *ctl_input_of(const page_port *ps, int gc, char *out, size_t size)
{
    out[0] = 0;
    if (gc < 0)
        return out;
    if (gc == GC_A && ps->map[page_key(ACCEL_KEY)][0])
        first_name(ps->map[page_key(ACCEL_KEY)], out, size);
    else {
        /* a stick or the D-pad: its first key that says something */
        for (int i = 0; i < 4 && s_gc_keys[gc][i] && !out[0]; i++)
            first_name(ps->map[page_key(s_gc_keys[gc][i])], out, size);
    }
    return out;
}

/* ---- the layouts: Default (the device's standard layout, as before), Alternative (owner 2026-11-16: RT an analog
 * accelerator, LT the air brake, LB and RB the slides at 100 %, A boost, B spin attack, X side attack; RT pulled to the
 * end is the GameCube's A for the game's own menus), Custom (anything else). All three are GCPadNew.ini mappings. ---- */
static const char *const s_alt_lines[][2] = {
    {"Buttons/A", "`Trigger R` > 0.97"}, {"Buttons/B", "`Trigger L`"}, {"Buttons/X", "`Button X`"},
    {"Buttons/Y", "`Button A`"}, {"Buttons/Z", "`Button B`"}, {"Triggers/L", "`Shoulder L`"},
    {"Triggers/R", "`Shoulder R`"}, {"Triggers/L-Analog", "`Shoulder L`"}, {"Triggers/R-Analog", "`Shoulder R`"},
    {ACCEL_KEY, "`Trigger R`"}};
static int ctl_layout_of(const page_port *ps, const page_dev *o, int which, page_port *out)
{
    if (!page_standard(o))
        return -1;
    *out = *ps;
    page_layout(out, page_standard(o));
    snprintf(out->map[PAGE_RUMBLE], sizeof out->map[0], "%s", ps->map[PAGE_RUMBLE]);   /* (the port's own) */
    if (which == MCTL_LAYOUT_ALTERNATIVE)
        for (size_t i = 0; i < sizeof s_alt_lines / sizeof s_alt_lines[0]; i++)
            snprintf(out->map[page_key(s_alt_lines[i][0])], sizeof out->map[0], "%s", s_alt_lines[i][1]);
    return 0;
}
static int ctl_same_map(const page_port *a, const page_port *b)
{
    for (int k = 0; k < PAGE_KEYS; k++) {
        if (k == PAGE_RUMBLE)
            continue;
        char x[256], y[256];
        ini_trim(a->map[k], strlen(a->map[k]), x, sizeof x);
        ini_trim(b->map[k], strlen(b->map[k]), y, sizeof y);
        if (strcmp(x, y))
            return 0;
    }
    return 1;
}
/* the port's layout: MCTL_LAYOUT_*, -1 none (not a gamepad of ours, not plugged in) */
static int ctl_layout(int p)
{
    const page_port *ps = &s_page[p];
    page_dev o;
    if (ps->number != APP_PORT_CONTROLLER || !page_plugged(ps->device, &o) || o.keyboard || !page_standard(&o))
        return -1;
    page_port l;
    for (int which = MCTL_LAYOUT_DEFAULT; which <= MCTL_LAYOUT_ALTERNATIVE; which++)
        if (ctl_layout_of(ps, &o, which, &l) == 0 && ctl_same_map(ps, &l))
            return which;
    return MCTL_LAYOUT_CUSTOM;
}
static int ctl_set_layout(int port, int which)
{
    const int p = port & 3;
    app_input_poll();
    page_load();
    page_dev o;
    page_port ps;
    if (which < MCTL_LAYOUT_DEFAULT || which > MCTL_LAYOUT_ALTERNATIVE || s_page[p].number != APP_PORT_CONTROLLER ||
        !page_plugged(s_page[p].device, &o) || ctl_layout_of(&s_page[p], &o, which, &ps) != 0)
        return -1;
    return page_write(p, &ps, which ? " has the Alternative layout" : " has the Default layout");
}

/* ---- the parts held now (the live test) ---- */
static uint32_t ctl_lit(int p, int *throttle)
{
    uint32_t lit = 0;
    *throttle = -1;
    if (s_ports[p].kind == APP_PORT_ADAPTER) {
        const app_gcpad *g = &s_ports[p].pad;
        static const uint16_t bit[8] = {APP_PAD_A, APP_PAD_B, APP_PAD_X, APP_PAD_Y, APP_PAD_Z, APP_PAD_START, APP_PAD_L, APP_PAD_R};
        for (int i = 0; i < 8; i++)
            if (g->button & bit[i])
                lit |= 1u << s_gc_part[i];
        if (g->trigger_l > 100)
            lit |= 1u << MP_LT;
        if (g->trigger_r > 100)
            lit |= 1u << MP_RT;
        if (g->button & (APP_PAD_UP | APP_PAD_DOWN | APP_PAD_LEFT | APP_PAD_RIGHT))
            lit |= 1u << MP_DPAD;
        if (abs(g->stick_x - 128) > 40 || abs(g->stick_y - 128) > 40)
            lit |= 1u << MP_LS;
        if (abs(g->substick_x - 128) > 40 || abs(g->substick_y - 128) > 40)
            lit |= 1u << MP_RS;
        return lit;
    }
    const app_input_device *d = port_device(p);
    if (!d || !d->pad || !app_input_sdl_on)
        return 0;
    const app_input_sdl *f = &app_input_sdl_fns;
    static const struct { SDL_GamepadButton b; int part; } t[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, MP_SOUTH}, {SDL_GAMEPAD_BUTTON_EAST, MP_EAST}, {SDL_GAMEPAD_BUTTON_WEST, MP_WEST},
        {SDL_GAMEPAD_BUTTON_NORTH, MP_NORTH}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, MP_LB},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, MP_RB}, {SDL_GAMEPAD_BUTTON_START, MP_START}, {SDL_GAMEPAD_BUTTON_BACK, MP_BACK},
        {SDL_GAMEPAD_BUTTON_DPAD_UP, MP_DPAD}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, MP_DPAD},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, MP_DPAD}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, MP_DPAD},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, MP_LS}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, MP_RS}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (f->GetGamepadButton(d->pad, t[i].b))
            lit |= 1u << t[i].part;
    if (f->GetGamepadAxis(d->pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000)
        lit |= 1u << MP_LT;
    if (f->GetGamepadAxis(d->pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000)
        lit |= 1u << MP_RT;
    if (abs(f->GetGamepadAxis(d->pad, SDL_GAMEPAD_AXIS_LEFTX)) > 10000 || abs(f->GetGamepadAxis(d->pad, SDL_GAMEPAD_AXIS_LEFTY)) > 10000)
        lit |= 1u << MP_LS;
    if (abs(f->GetGamepadAxis(d->pad, SDL_GAMEPAD_AXIS_RIGHTX)) > 10000 || abs(f->GetGamepadAxis(d->pad, SDL_GAMEPAD_AXIS_RIGHTY)) > 10000)
        lit |= 1u << MP_RS;
    if (s_ports[p].pad.has_throttle)
        *throttle = s_ports[p].pad.throttle;
    return lit;
}

/* ---- the view ---- */
static int ctl_port_of(int port, menu_ctl_port *out)
{
    const int p = port & 3;
    memset(out, 0, sizeof *out);
    app_input_poll();
    page_load();
    const page_port *ps = &s_page[p];
    out->setting = ps->number == APP_PORT_NONE ? 0 : ps->number == APP_PORT_CONTROLLER ? 1 : ps->number == APP_PORT_ADAPTER ? 2 : 3;
    out->kind = app_input_port_device_kind(p);
    out->connected = app_input_port_connected(p);
    out->layout = -1;
    out->throttle = -1;
    out->chan = ps->number == APP_PORT_ADAPTER ? ps->chan : -1;
    if (out->setting == 2) {
        snprintf(out->device, sizeof out->device, "GameCube Controller");
        char t[96], v[160];   /* the adapter's state, app_input_adapter_line's words */
        const int r = app_input_adapter_line(p, t, sizeof t, v, sizeof v);
        out->adapter_state = r > 0 ? MCTL_AD_OPEN : !strncmp(t, "No driver", 9) ? MCTL_AD_NO_DRIVER
                             : !strncmp(t, "In use", 6) ? MCTL_AD_IN_USE : MCTL_AD_NOT_FOUND;
        for (int c = 0; c < 4 && r > 0; c++)
            out->adapter_pips |= app_input_adapter_connected(c) ? 1u << c : 0;
    }
    else if (out->setting == 1 && ps->device[0]) {
        char name[160];
        page_device_name(ps->device, name, sizeof name);
        snprintf(out->device, sizeof out->device, "%s", !strcmp(name, "the keyboard") ? "Keyboard" : name);
        out->layout = ctl_layout(p);
        page_dev o;
        if (out->layout < 0 && page_plugged(ps->device, &o) && o.keyboard)   /* the keyboard: Default or Custom */
            out->layout = page_is_standard(ps, &o) ? MCTL_LAYOUT_DEFAULT : MCTL_LAYOUT_CUSTOM;
    }
    out->lit = ctl_lit(p, &out->throttle);
    int gc[MA_ACTIONS];
    char words[MA_ACTIONS][24], dirs[MA_ACTIONS];
    ctl_actions_gc(p, gc, words, dirs);
    const app_input_device *d = out->setting == 1 ? port_device(p) : NULL;
    const int set = set_of_port(p);
    for (int a = 0; a < MA_ACTIONS; a++) {
        menu_ctl_action *x = &out->act[a];
        snprintf(x->gc, sizeof x->gc, "%s", words[a]);
        x->part = -1;
        if (gc[a] < 0)
            continue;
        if (out->setting == 2 || (out->kind == MCTL_GAMECUBE && (!d || !d->pad))) {   /* the adapter: 1:1 */
            x->part = s_gc_part[gc[a]];
            gc_art(&x->glyph, s_gc_letter[gc[a]], dirs[a]);
            continue;
        }
        if (out->setting != 1 || !d)
            continue;
        char n[96];
        ctl_input_of(ps, gc[a], n, sizeof n);
        /* a slide on L / R: the side's own control */
        x->part = n[0] ? part_of_name(n) : -1;
        if (x->part < 0 || !d->pad)
            continue;
        int button = 0;
        char d2 = 0;
        const int place = sdl_place(n, &button, &d2);
        if (gc[a] == GC_STICK || gc[a] == GC_CSTICK || gc[a] == GC_DPAD)
            d2 = dirs[a] == 'u' || dirs[a] == 'd' || dirs[a] == 'l' || dirs[a] == 'r' ? d2 : 0;
        const int label = place == G_FACE && app_input_sdl_fns.GetGamepadButtonLabel
                              ? (int)app_input_sdl_fns.GetGamepadButtonLabel(d->pad, (SDL_GamepadButton)button) : 0;
        if (set == GLYPHS_GAMECUBE) {
            const char b = gc_of_place(place, label);
            if (b)
                gc_art(&x->glyph, b, d2);
        } else
            pad_art(&x->glyph, set, place, label, place == G_LSTICK || place == G_RSTICK ? 0 : d2);
        for (int i = 0; i < x->glyph.n; i++) {   /* (pad_art's built names share one buffer: keep this one now) */
            const menu_art *art = x->glyph.art[i] ? menu_art_find(x->glyph.art[i]) : NULL;
            x->glyph.art[i] = art ? art->name : NULL;
        }
    }
    /* each part's own glyph (the callouts) */
    static const struct { int place, button; } of_part[MP_PARTS] = {
        {G_FACE, SDL_GAMEPAD_BUTTON_SOUTH}, {G_FACE, SDL_GAMEPAD_BUTTON_EAST}, {G_FACE, SDL_GAMEPAD_BUTTON_WEST},
        {G_FACE, SDL_GAMEPAD_BUTTON_NORTH}, {G_LSHOULDER, 0}, {G_RSHOULDER, 0}, {G_LTRIGGER, 0}, {G_RTRIGGER, 0},
        {G_LSTICK, 0}, {G_RSTICK, 0}, {G_DPAD, 0}, {G_START, 0}, {G_BACK, 0}};
    static const char gc_part_letter[MP_PARTS] = {'A', 'X', 'B', 'Y', 0, 'Z', 'L', 'R', 'M', 'C', 'D', 'S', 0};
    for (int k = 0; k < MP_PARTS; k++) {
        menu_glyph_look *g = &out->part_glyph[k];
        if (out->kind == MCTL_GAMECUBE) {   /* the adapter's, and an SDL GameCube-type pad's (PowerA's): the picture is the
                                              * GameCube controller's, its parts the m-overlay glyphs (pad audit 2026-11-20:
                                              * an SDL one had Xbox's LT, RB, RT and coloured A B X Y) */
            if (gc_part_letter[k])
                gc_art(g, gc_part_letter[k], 0);
            continue;
        }
        if (out->setting != 1 || !d || !d->pad)
            continue;
        const int label = of_part[k].place == G_FACE && app_input_sdl_fns.GetGamepadButtonLabel
                              ? (int)app_input_sdl_fns.GetGamepadButtonLabel(d->pad, (SDL_GamepadButton)of_part[k].button) : 0;
        pad_art(g, set, of_part[k].place, label, 0);
        if (g->n && g->art[0]) {   /* (pad_art's built names share one buffer: keep this one now) */
            const menu_art *art = menu_art_find(g->art[0]);
            g->art[0] = art ? art->name : NULL, g->n = art ? 1 : 0;
        }
    }
    /* the glyphs' names as the art table's own strings (pad_art builds some in a shared buffer) */
    for (int a = 0; a < MA_ACTIONS; a++) {
        menu_glyph_look *g = &out->act[a].glyph;
        int k = 0;
        for (int i = 0; i < g->n; i++) {
            const menu_art *art = g->art[i] ? menu_art_find(g->art[i]) : NULL;
            if (art)
                g->art[k] = art->name, g->rgb[k] = g->rgb[i], k++;
        }
        g->n = k;
    }
    return 0;
}

/* ---- the capture: the next input of the port's device for an action's GameCube control. A control another action of
 * the same kind had (a button, a trigger; a stick or the D-pad) gives that action this one's old input (a swap). The
 * device's east button (B) tapped is taken like any other; held for 0.6 s it cancels. ---- */
static struct {
    int on, port, action, gc, swapped;
    int krow, kslot;   /* the keyboard page's row and key (0 primary, 1 second) being set, -1 an action's (a pad's) */
    uint64_t t0, east_at;
    char got[96];
} s_ctl_cap = {.swapped = -1, .krow = -1};

static int ctl_capture(int port, int action)
{
    const int p = port & 3;
    int gc[MA_ACTIONS];
    char words[MA_ACTIONS][24], dirs[MA_ACTIONS];
    ctl_actions_gc(p, gc, words, dirs);
    if (action < 0 || action >= MA_ACTIONS || gc[action] < 0 || app_input_capture_start_port(p) != 0)
        return -1;
    s_ctl_cap.on = 1, s_ctl_cap.port = p, s_ctl_cap.action = action, s_ctl_cap.gc = gc[action], s_ctl_cap.krow = -1;
    s_ctl_cap.swapped = -1, s_ctl_cap.t0 = frame_now(), s_ctl_cap.east_at = 0, s_ctl_cap.got[0] = 0;
    return 0;
}
static void ctl_capture_stop(void)
{
    s_ctl_cap.on = 0;
    s_cap.on = 0;
}
/* the expression a key of control gc gets for input name n (the analog accelerator's A: pulled to the end) */
static void ctl_expr(const char *key, const char *n, int analog, char *out, size_t size)
{
    if (analog && !strcmp(key, "Buttons/A"))
        snprintf(out, size, "`%s` > 0.97", n);
    else
        snprintf(out, size, "`%s`", n);
}
/* a family of four keys for a stick or the D-pad from an input of it: its four names */
static int ctl_family(const char *n, const char *four[4])
{
    static const char *const fam[3][4] = {{"Left Y+", "Left Y-", "Left X-", "Left X+"},
                                          {"Right Y+", "Right Y-", "Right X-", "Right X+"},
                                          {"Pad N", "Pad S", "Pad W", "Pad E"}};
    for (int f = 0; f < 3; f++)
        for (int i = 0; i < 4; i++)
            if (!strcmp(n, fam[f][i])) {
                for (int k = 0; k < 4; k++)
                    four[k] = fam[f][k];
                return f;
            }
    return -1;
}
static int ctl_bind(int p, int gc, const char *n)
{
    page_port ps = s_page[p];
    char old[96];
    ctl_input_of(&ps, gc, old, sizeof old);
    const int accel = page_key(ACCEL_KEY);
    const int sticky = gc == GC_STICK || gc == GC_CSTICK || gc == GC_DPAD;
    const char *four[4];
    if (sticky != (ctl_family(n, four) >= 0))
        return -2;   /* a stick or the D-pad takes a stick or the D-pad, a button a button */
    /* who has it now: the same kind of control whose input is n (or of n's family) */
    int other = -1;
    for (int g = 0; g < GC_CONTROLS && other < 0; g++) {
        if (g == gc || (g == GC_STICK || g == GC_CSTICK || g == GC_DPAD) != sticky)
            continue;
        char x[96];
        ctl_input_of(&ps, g, x, sizeof x);
        const char *f4[4];
        if (sticky ? ctl_family(x, f4) == ctl_family(n, four) && x[0] : !strcmp(x, n))
            other = g;
    }
    char e[160];
    if (sticky) {
        const char *of4[4];
        const int had = ctl_family(old, of4);
        for (int i = 0; i < 4; i++)
            snprintf(ps.map[page_key(s_gc_keys[gc][i])], sizeof ps.map[0], "`%s`", four[i]);
        if (other >= 0)
            for (int i = 0; i < 4; i++) {
                if (had >= 0)
                    snprintf(ps.map[page_key(s_gc_keys[other][i])], sizeof ps.map[0], "`%s`", of4[i]);
                else
                    ps.map[page_key(s_gc_keys[other][i])][0] = 0;
            }
    } else {
        /* the accelerator: an analog input (a trigger) keeps it analog, a button makes it a button */
        const int analog = gc == GC_A && (!strcmp(n, "Trigger L") || !strcmp(n, "Trigger R")) && ps.map[accel][0];
        if (gc == GC_A && !analog)
            ps.map[accel][0] = 0;
        if (analog)
            snprintf(ps.map[accel], sizeof ps.map[0], "`%s`", n);
        for (int i = 0; i < 4 && s_gc_keys[gc][i]; i++) {
            ctl_expr(s_gc_keys[gc][i], n, analog, e, sizeof e);
            snprintf(ps.map[page_key(s_gc_keys[gc][i])], sizeof ps.map[0], "%s", e);
        }
        if (other >= 0) {
            const int other_analog = other == GC_A && ps.map[accel][0];
            if (other_analog && old[0] && strcmp(old, "Trigger L") && strcmp(old, "Trigger R"))
                ps.map[accel][0] = 0;   /* (a button given to the analog accelerator: a button) */
            else if (other_analog)
                snprintf(ps.map[accel], sizeof ps.map[0], "`%s`", old);
            for (int i = 0; i < 4 && s_gc_keys[other][i]; i++) {
                if (old[0])
                    ctl_expr(s_gc_keys[other][i], old, other == GC_A && ps.map[accel][0], e, sizeof e);
                else
                    e[0] = 0;
                snprintf(ps.map[page_key(s_gc_keys[other][i])], sizeof ps.map[0], "%s", e);
            }
        }
    }
    char what[200];
    snprintf(what, sizeof what, "'s %s is now %s%s%s", s_gc_keys[gc][0], n, other >= 0 ? ", swapped with " : "",
             other >= 0 ? s_gc_keys[other][0] : "");
    if (page_write(p, &ps, what) != 0)
        return -1;
    return other;
}
static int ctl_capture_poll(float *left, int *swapped)
{
    *swapped = -1;
    if (!s_ctl_cap.on)
        return -1;
    const uint64_t now = frame_now();
    if (s_ctl_cap.got[0]) {   /* the east button: a tap is taken, a hold cancels */
        const app_input_device *d = app_input_device_find(s_cap.device);
        const int held = d && d->pad && app_input_sdl_fns.GetGamepadButton(d->pad, SDL_GAMEPAD_BUTTON_EAST);
        if (held && now - s_ctl_cap.east_at >= 36) {
            s_ctl_cap.on = 0;
            app_say("input: port %d's capture cancelled (B held)", s_ctl_cap.port + 1);
            return -1;
        }
        if (held) {
            *left = 0;
            return 0;
        }
    } else {
        char expr[128];
        const int r = app_input_capture_poll(expr, sizeof expr);
        *left = (float)(CAPTURE_FIELDS - (double)(now - s_ctl_cap.t0)) / 60.0f;
        if (*left < 0)
            *left = 0;
        if (r < 0) {
            s_ctl_cap.on = 0;
            return -1;
        }
        if (r == 0)
            return 0;
        first_name(expr, s_ctl_cap.got, sizeof s_ctl_cap.got);
        if (s_ctl_cap.krow >= 0) {   /* the keyboard page's key: set (Esc cancelled it: the capture's -1 above) */
            s_ctl_cap.on = 0;
            return ctl_key_set(s_ctl_cap.port, s_ctl_cap.krow, s_ctl_cap.kslot, s_ctl_cap.got, swapped) == 0 ? 1 : -1;
        }
        if (!strcmp(s_ctl_cap.got, "Button E") || !strcmp(s_ctl_cap.got, "Button B")) {
            s_ctl_cap.east_at = now;
            *left = 0;
            return 0;
        }
    }
    s_ctl_cap.on = 0;
    int gc = s_ctl_cap.gc;
    const int other = ctl_bind(s_ctl_cap.port, gc, s_ctl_cap.got);
    if (other == -2) {
        app_say("input: port %d: %s is not a %s: nothing set", s_ctl_cap.port + 1, s_ctl_cap.got,
                gc == GC_STICK || gc == GC_CSTICK || gc == GC_DPAD ? "stick or D-pad" : "button");
        return -1;
    }
    if (other == -1 && s_page[s_ctl_cap.port].number != APP_PORT_CONTROLLER)
        return -1;
    if (other >= 0) {   /* the action that had it */
        int g[MA_ACTIONS];
        char w[MA_ACTIONS][24], dd[MA_ACTIONS];
        ctl_actions_gc(s_ctl_cap.port, g, w, dd);
        for (int a = 0; a < MA_ACTIONS && *swapped < 0; a++)
            if (g[a] == other)
                *swapped = a;
    }
    return 1;
}


/* ---- the keyboard page (menu_ctl.h menu_ctl_keys): a row a key of the GameCube's, each with a primary and a second
 * key ("`X` | `SPACE`"); a key set that another row has swaps, as on a pad ---- */
#define ARROW_L "left"   /* (the menu's fonts have no arrows) */
#define ARROW_U "up"
#define ARROW_R "right"
#define ARROW_D "down"
typedef struct { char action[24], gc[24]; const char *key; } ctl_krow;
static int ctl_key_rows(int p, ctl_krow rows[MCTL_KEY_ROWS])
{
    static const char *const word[MA_ACTIONS] = {"Accelerate", "Air brake", "Boost", "Side attack", "Spin attack",
                                                 "Slide left", "Slide right", "Steer and tilt", "Camera", "Pause"};
    int gc[MA_ACTIONS], n = 0;
    char words[MA_ACTIONS][24], dirs[MA_ACTIONS];
    ctl_actions_gc(p, gc, words, dirs);
#define KROW(a, g, k) do { if (n < MCTL_KEY_ROWS) { snprintf(rows[n].action, 24, "%s", a); snprintf(rows[n].gc, 24, "%s", g); rows[n].key = (k); n++; } } while (0)
    for (int a = 0; a < MA_ACTIONS; a++) {
        const int g = gc[a];
        if (g < 0)
            continue;
        const int four = g == GC_STICK || g == GC_CSTICK || g == GC_DPAD;
        const char *name = g == GC_STICK ? "Stick" : g == GC_CSTICK ? "C-Stick" : "D-Pad";
        char t[24], w[24];
        if (four && a == MA_STEER) {   /* the stick: each way its own row (up tips the nose down, as the game has it) */
            static const struct { const char *w; int k; const char *arrow; } st[4] = {
                {"Steer left", 2, ARROW_L}, {"Steer right", 3, ARROW_R}, {"Nose down", 0, ARROW_U}, {"Nose up", 1, ARROW_D}};
            for (int i = 0; i < 4; i++) {
                snprintf(t, sizeof t, "%s %s", name, st[i].arrow);
                KROW(st[i].w, t, s_gc_keys[g][st[i].k]);
            }
        } else if (four) {   /* an axis: its two ways (the D-pad's up and down for the camera) */
            const char d = dirs[a];
            static const struct { char d; const char *w; int k; const char *arrow; } ways[] = {
                {'v', "up", 0, ARROW_U}, {'v', "down", 1, ARROW_D}, {'h', "left", 2, ARROW_L}, {'h', "right", 3, ARROW_R},
                {'u', "", 0, ARROW_U}, {'d', "", 1, ARROW_D}, {'l', "", 2, ARROW_L}, {'r', "", 3, ARROW_R}};
            for (size_t i = 0; i < sizeof ways / sizeof ways[0]; i++)
                if (ways[i].d == (d ? d : 'v')) {
                    snprintf(t, sizeof t, "%s %s", name, ways[i].arrow);
                    snprintf(w, sizeof w, "%s%s%s", word[a], ways[i].w[0] ? " " : "", ways[i].w);
                    KROW(w, t, s_gc_keys[g][ways[i].k]);
                }
        } else
            KROW(word[a], words[a], s_gc_keys[g][0]);
    }
    KROW("Half steer", "Stick 50%", "Main Stick/Modifier");
#undef KROW
    return n;
}
/* an expression as plain keys (one or two names joined by |): 1, else 0 with the expression in k[0] */
static int ctl_plain_keys(const char *expr, char k[2][24])
{
    char t[256];
    ini_trim(expr, strlen(expr), t, sizeof t);
    k[0][0] = k[1][0] = 0;
    int n = 0;
    for (const char *c = t; *c;) {
        while (*c == ' ')
            c++;
        const char *e = *c == '`' ? strchr(c + 1, '`') : NULL;
        if (!e || n >= 2)
            break;
        snprintf(k[n++], 24, "%.*s", (int)(e - c - 1), c + 1);
        c = e + 1;
        while (*c == ' ')
            c++;
        if (!*c)
            return 1;
        if (*c++ != '|')
            break;
    }
    if (!t[0])
        return 1;
    snprintf(k[0], 24, "%s", t), k[1][0] = 0;
    return 0;
}
static void ctl_keys_expr(char k[2][24], char *out, size_t size)
{
    if (!k[0][0] && k[1][0])   /* (a second key alone is the primary) */
        snprintf(k[0], 24, "%s", k[1]), k[1][0] = 0;
    if (k[0][0] && k[1][0])
        snprintf(out, size, "`%s` | `%s`", k[0], k[1]);
    else if (k[0][0])
        snprintf(out, size, "`%s`", k[0]);
    else
        out[0] = 0;
}
static int ctl_is_keyboard(int p)
{
    page_dev o;
    return s_page[p].number == APP_PORT_CONTROLLER && page_plugged(s_page[p].device, &o) && o.keyboard;
}
/* row's key `slot` set to the key `name` ("" clears it); *swapped the row that had it and took this one's old key */
static int ctl_key_set(int p, int row, int slot, const char *name, int *swapped)
{
    app_input_poll();
    page_load();
    *swapped = -1;
    ctl_krow rows[MCTL_KEY_ROWS];
    const int n = ctl_key_rows(p, rows);
    if (!ctl_is_keyboard(p) || row < 0 || row >= n || slot < 0 || slot > 1)
        return -1;
    page_port ps = s_page[p];
    char k[MCTL_KEY_ROWS][2][24];
    int plain[MCTL_KEY_ROWS];
    for (int i = 0; i < n; i++)
        plain[i] = ctl_plain_keys(ps.map[page_key(rows[i].key)], k[i]);
    if (!plain[row])
        k[row][0][0] = k[row][1][0] = 0;   /* (an expression of its own: replaced) */
    char old[24];
    snprintf(old, sizeof old, "%s", k[row][slot]);
    int oi = -1, oj = -1;
    for (int i = 0; i < n && oi < 0 && name[0]; i++)
        for (int j = 0; j < 2 && oi < 0; j++)
            if ((i != row || j != slot) && plain[i] && !strcmp(k[i][j], name))
                oi = i, oj = j;
    snprintf(k[row][slot], 24, "%s", name);
    if (oi >= 0)
        snprintf(k[oi][oj], 24, "%s", old);
    char e[256];
    if (oi >= 0 && oi != row) {
        ctl_keys_expr(k[oi], e, sizeof e);
        snprintf(ps.map[page_key(rows[oi].key)], sizeof ps.map[0], "%s", e);
        *swapped = oi;
    }
    ctl_keys_expr(k[row], e, sizeof e);
    snprintf(ps.map[page_key(rows[row].key)], sizeof ps.map[0], "%s", e);
    char what[200];
    snprintf(what, sizeof what, "'s %s (%s) is now %s%s%s", rows[row].key, rows[row].action, e[0] ? e : "not set",
             oi >= 0 && oi != row ? ", swapped with " : "", oi >= 0 && oi != row ? rows[oi].action : "");
    return page_write(p, &ps, what);
}
static int ctl_keys_of(int port, menu_ctl_keys *out)
{
    const int p = port & 3;
    memset(out, 0, sizeof *out);
    app_input_poll();
    page_load();
    if (!ctl_is_keyboard(p))
        return -1;
    ctl_krow rows[MCTL_KEY_ROWS];
    out->n = ctl_key_rows(p, rows);
    for (int i = 0; i < out->n; i++) {
        menu_ctl_key_row *r = &out->row[i];
        snprintf(r->action, sizeof r->action, "%s", rows[i].action);
        snprintf(r->gc, sizeof r->gc, "%s", rows[i].gc);
        const int plain = ctl_plain_keys(s_page[p].map[page_key(rows[i].key)], r->key);
        for (int j = 0; j < 2 && plain; j++) {
            if (!r->key[j][0])
                continue;
            const char *a = key_art(r->key[j]);
            const menu_art *art = a ? menu_art_find(a) : NULL;
            if (art)
                art1(&r->glyph[j], art->name, 0xFFFFFF);
            else
                snprintf(r->glyph[j].text, sizeof r->glyph[j].text, "%s", r->key[j]);
            r->held |= app_input_named_state(s_page[p].device, r->key[j]) > 0.5;
        }
    }
    return 0;
}
static int ctl_key_capture(int port, int row, int slot)
{
    const int p = port & 3;
    ctl_krow rows[MCTL_KEY_ROWS];
    app_input_poll();
    page_load();
    if (!ctl_is_keyboard(p) || row < 0 || row >= ctl_key_rows(p, rows) || slot < 0 || slot > 1 ||
        app_input_capture_start_port(p) != 0)
        return -1;
    s_ctl_cap.on = 1, s_ctl_cap.port = p, s_ctl_cap.action = -1, s_ctl_cap.gc = -1, s_ctl_cap.krow = row,
    s_ctl_cap.kslot = slot, s_ctl_cap.swapped = -1, s_ctl_cap.t0 = frame_now(), s_ctl_cap.east_at = 0, s_ctl_cap.got[0] = 0;
    return 0;
}
static int ctl_key_clear(int port, int row, int slot)
{
    int swapped;
    return ctl_key_set(port & 3, row, slot, "", &swapped);
}
static int ctl_key_held(const char *name)
{
    for (int i = 0; i < app_input_device_count; i++)
        if (app_input_devices[i].keyboard)
            return app_input_named_state(app_input_devices[i].id, name) > 0.5;
    return 0;
}
/* the test script's view of the keyboard page (APP_INPUT_OPTIONS_TEST "say") */
static void ctl_keys_say(int p)
{
    menu_ctl_keys k;
    if (ctl_keys_of(p, &k) != 0)
        return;
    char line[1200] = "";
    for (int i = 0; i < k.n; i++)
        snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s [%s] %s%s%s", i ? ", " : "", k.row[i].action,
                 k.row[i].gc, k.row[i].key[0][0] ? k.row[i].key[0] : "-", k.row[i].key[1][0] ? " / " : "", k.row[i].key[1]);
    app_say("input: page: port %d's keyboard rows: %s", p + 1, line);
}

/* ---- the Advanced page's live look ---- */
static int ctl_live_of(int port, menu_ctl_live *out)
{
    const int p = port & 3;
    memset(out, 0, sizeof *out);
    app_input_live l;
    const int rc = app_input_tune_live(p, &l);
    if (rc == 0) {
        memcpy(out->stick_raw, l.stick_raw, sizeof out->stick_raw), memcpy(out->stick, l.stick, sizeof out->stick);
        out->stick_raw_dist = l.stick_raw_dist, out->stick_dist = l.stick_dist;
        memcpy(out->trigger, l.trigger, sizeof out->trigger), memcpy(out->trigger_on, l.trigger_on, sizeof out->trigger_on);
        out->threshold = l.threshold, out->accel_raw = l.accel_raw, out->accel = l.accel;
    }
    out->inner = app_input_tune(p, APP_TUNE_INNER), out->outer = app_input_tune(p, APP_TUNE_OUTER);
    out->curve = app_input_tune(p, APP_TUNE_CURVE), out->accel_curve = app_input_tune(p, APP_TUNE_ACCEL_CURVE);
    out->rumble = app_input_tune(p, APP_TUNE_RUMBLE), out->strength = app_input_tune(p, APP_TUNE_RUMBLE_STRENGTH);
    if (out->threshold <= 0)
        out->threshold = app_input_tune(p, APP_TUNE_SLIDE_AT) / 100.0f;
    return rc;
}

/* ---- the ports page (README.md "Options > CONTROLLERS", "The ports page never moves a pad by accident"): an empty
 * card takes a device only on a held A (Enter or Space on the keyboard), about half a second, drawn as a ring filling
 * round that device's silhouette on the card; a card with a device never takes one; X frees, Y the adapter. Port 1 is
 * never left empty while a higher port has something: the lowest such port moves up (the game's player 1 is port 1:
 * a pad on port 2 alone left the Solo race's machine standing, the audit of 2026-11-20). ---- */
#define CLAIM_HOLD 30   /* fields held: about half a second */
/* nothing there: off, or a controller port naming no device */
static int port_empty(int p) { return s_page[p].number == APP_PORT_NONE || (s_page[p].number == APP_PORT_CONTROLLER && !s_page[p].device[0]); }
/* port 1 empty while a higher port has something: that port moves up to port 1 (its settings whole), it goes off; the
 * port that moved, or -1 */
static int ports_lift(void)
{
    page_load();
    if (!port_empty(0))
        return -1;
    for (int q = 1; q < 4; q++) {
        if (port_empty(q))
            continue;
        page_port up = s_page[q], off = s_page[q];
        off.number = APP_PORT_NONE;
        char what[96];
        if (page_write(q, &off, " is now Off (it moves up to port 1: port 1 is never left empty)") != 0)
            return -1;
        page_load();
        snprintf(what, sizeof what, " has what port %d had (port 1 is never left empty)", q + 1);
        page_write(0, &up, what);
        page_load();
        return q;
    }
    return -1;
}
static int ctl_free(int port)
{
    const int rc = app_input_set_port_kind(port & 3, APP_PORT_NONE);
    ports_lift();
    return rc;
}
static int ctl_adapter(int port)
{
    const int rc = app_input_next_port_adapter(port);
    ports_lift();
    return rc;
}
/* device d takes game port p, its old port off */
static void port_take(int p, const app_input_device *d)
{
    for (int q = 0; q < 4; q++)
        if (q != p && s_page[q].number == APP_PORT_CONTROLLER && !strcmp(s_page[q].device, d->id))
            app_input_set_port_kind(q, APP_PORT_NONE), page_load();
    if (s_page[p].number != APP_PORT_CONTROLLER)
        app_input_set_port_kind(p, APP_PORT_CONTROLLER), page_load();
    if (s_page[p].number == APP_PORT_CONTROLLER && strcmp(s_page[p].device, d->id))
        app_input_set_port_device(p, d->id), page_load();
}
/* the held presses: a device's (index into app_input_devices, while the devices stay as they were), then the adapter's
 * four controllers. state 0 up, 1 held since `since` (counting), 2 held but not counted (it was down already, or the
 * card was not one that takes it) */
static struct { int state; uint64_t since; } s_hold[APP_INPUT_DEVICES + 4];
static unsigned s_hold_gen;
static int s_hold_card = -1;
/* one held press: 1 when it has been held long enough on this card */
static int hold_step(int k, int down, int takes, uint64_t now, float *amount)
{
    if (!down) {
        s_hold[k].state = 0;
        return 0;
    }
    if (s_hold[k].state == 0)
        s_hold[k].state = takes ? 1 : 2, s_hold[k].since = now;
    else if (s_hold[k].state == 1 && !takes)
        s_hold[k].state = 2;
    if (s_hold[k].state != 1)
        return 0;
    const float f = (float)(now - s_hold[k].since) / (float)CLAIM_HOLD;
    *amount = f > *amount ? (f < 1 ? f : 1) : *amount;
    if (now - s_hold[k].since < CLAIM_HOLD)
        return 0;
    s_hold[k].state = 2;
    return 1;
}
static int ctl_claim(int port, float *hold, int *kind)
{
    const int p = port & 3;
    *hold = 0, *kind = MCTL_NONE;
    app_input_poll();
    page_load();
    const uint64_t now = frame_now();
    s_claim_frame = now;   /* (the adapter is read while the page waits: app_input_poll) */
    int landed = ports_lift() >= 0 ? 0 : -1;
    if (s_hold_gen != app_input_device_gen || s_hold_card != p) {   /* a new card or new devices: a fresh press counts */
        for (int k = 0; k < APP_INPUT_DEVICES + 4; k++)
            s_hold[k].state = s_hold[k].state ? 2 : 0;
        s_hold_gen = app_input_device_gen, s_hold_card = p;
    }
    const int empty = port_empty(p);
    /* a GameCube controller on the adapter: its A held takes the port as the adapter's port it is on */
    for (int c = 0; c < 4; c++) {
        const int takes = empty && !(s_page[p].number == APP_PORT_ADAPTER && s_page[p].chan == c);
        float f = 0;
        const int done = hold_step(APP_INPUT_DEVICES + c, (app_input_adapter_buttons(c) & APP_PAD_A) != 0, takes, now, &f);
        if (f > *hold)
            *hold = f, *kind = MCTL_GAMECUBE;
        if (!done || landed >= 0)
            continue;
        const int to = port_empty(0) ? 0 : p;
        if (app_input_set_port_adapter(to, c) == 0)
            app_say("input: a GameCube controller on the adapter's port %d held A: it takes port %d", c + 1, to + 1);
        page_load();
        ports_lift();
        landed = to;
    }
    for (int i = 0; i < app_input_device_count && i < APP_INPUT_DEVICES; i++) {
        const app_input_device *d = &app_input_devices[i];
        int down = 0;
        if (d->keyboard)
            down = app_input_key(0x1C) || app_input_key(0x39);   /* Enter, Space */
        else if (d->pad && app_input_sdl_on)
            down = (dev_std_buttons(d->id) & APP_PAD_A) != 0;    /* (its standard A, as the menus read it) */
        page_dev o;
        page_dev_of(d, &o);
        /* a device on port 1 that would only come back to it (no port between holds anything) does not take a higher one */
        int back = s_page[0].number == APP_PORT_CONTROLLER && !strcmp(s_page[0].device, d->id) && p > 0;
        for (int q = 1; q < p && back; q++)
            back = port_empty(q);
        const int takes = empty && o.offered && !back;
        float f = 0;
        const int done = hold_step(i, down, takes, now, &f);
        if (f > *hold)
            *hold = f, *kind = device_kind(d);
        if (!done || landed >= 0)
            continue;
        port_take(p, d);
        ports_lift();
        landed = -1;
        for (int q = 0; q < 4 && landed < 0; q++)
            if (s_page[q].number == APP_PORT_CONTROLLER && !strcmp(s_page[q].device, d->id))
                landed = q;
        app_say("input: %s held: it takes port %d", d->id, landed + 1);
    }
    if (landed >= 0)
        *hold = 0;
    return landed;
}

/* port 1 has no controller to read: off, an adapter port with no controller, or a controller port whose device is not
 * here (unplugged: its pad reads as connected all the same when its mapping says Always Connected, and the keyboard
 * player whose port 1 named that pad stood still in Solo, review 2026-11-20 item 12). A test's FZGX_PAD drives port 1. */
static int port1_absent(void)
{
    if (s_fzgx)
        return 0;
    if (s_ports[0].kind == APP_PORT_CONTROLLER && s_ports[0].map)
        return port_device(0) == NULL;
    return !s_ports[0].pad.connected;
}
/* port 1 taken by device d (Solo's and Practice's rule): its kind (MCTL_*), or -1 when it did not land */
static int take_port1_by(const app_input_device *d)
{
    page_dev o;
    page_dev_of(d, &o);
    if (!o.offered)
        return -1;
    page_load();
    port_take(0, d);
    page_load();
    if (s_page[0].number != APP_PORT_CONTROLLER || strcmp(s_page[0].device, d->id))
        return -1;
    app_say("input: port 1 had no controller: %s pressed: it takes port 1", d->id);
    return device_kind(d);
}
/* Solo and Practice (app_menu.c, each frame while one shows or its race runs; never online or the lobby, whose ports keep
 * their rules): port 1 with no controller to read (port1_absent), the first press of another SDL gamepad (A, B, X, Y or
 * START, its standard buttons) or of the keyboard (Enter or Space, as the ports page's held press) takes port 1, its
 * old port off. The press still works the menu it was made in. The device's kind (MCTL_*) when one took it, else -1. */
int app_input_take_port1(void)
{
    app_input_poll();
    int took = -1;
    const int open = port1_absent() && !s_helper && !s_ctl_cap.on;
    const uint16_t keys = APP_PAD_A | APP_PAD_B | APP_PAD_X | APP_PAD_Y | APP_PAD_START;
    for (int i = 0; i < s_dstd_n; i++) {
        struct dev_std *s = &s_dstd[i];
        const uint16_t now = s->pad.connected ? s->pad.button & keys : 0, pressed = now & (uint16_t)~s->take_was;
        s->take_was = now;
        if (!pressed || took >= 0 || !open)
            continue;
        const app_input_device *d = app_input_device_find(s->id);
        if (d)
            took = take_port1_by(d);
    }
    static int key_was;   /* (the keyboard's Enter or Space last frame) */
    const int key = app_input_key(0x1C) || app_input_key(0x39);
    if (key && !key_was && took < 0 && open && app_input_device_count > 0 && app_input_devices[0].keyboard)
        took = take_port1_by(&app_input_devices[0]);
    key_was = key;
    return took;
}

void app_input_ctl_on(void)
{
    menu_ctl_port_of = ctl_port_of;
    menu_ctl_set_layout = ctl_set_layout;
    menu_ctl_reset = app_input_reset_port;
    menu_ctl_free = ctl_free;
    menu_ctl_capture = ctl_capture;
    menu_ctl_capture_poll = ctl_capture_poll;
    menu_ctl_capture_stop = ctl_capture_stop;
    menu_ctl_claim = ctl_claim;
    menu_ctl_adapter = ctl_adapter;
    menu_ctl_live_of = ctl_live_of;
    menu_ctl_keys_of = ctl_keys_of;
    menu_ctl_key_capture = ctl_key_capture;
    menu_ctl_key_clear = ctl_key_clear;
    menu_ctl_key_held = ctl_key_held;
}
