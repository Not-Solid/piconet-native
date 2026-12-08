/* menu_ctl.c: Options > CONTROLLERS (menu_ctl.h; README.md "Options > CONTROLLERS"), from the mockups the owner
 * approved on 2026-11-16 (Forza Motorsport's controls page as the model):
 *   PORTS     a card a port (its controller's shape, its name, its layout; an empty port: the kinds it takes and A
 *             pulsing, the device whose A is held takes it; an adapter port: the adapter's state) and GENERAL (Show inputs)
 *   A PAD     Xbox, PlayStation, Steam and other pads: Kenney's whole-controller shape in a dark dialog, a line from each
 *             part's hole (or its place, for parts the shape has no hole for) to its glyph and its action ("Not used"
 *             dim); the ACTIONS list beside it (Layout Default / Alternative / Custom, Reset to default, each action with
 *             its GameCube control and the pad's button); anything pressed lights its part and its words green (the
 *             live test); A on an action captures its input (a countdown, a swap with the action that had it)
 *   GAMECUBE  the same picture of a GameCube controller (the adapter's, or an SDL GameCube-type pad), the game's own
 *             controls: no remapping, "Set up in the game" (the game's own Options)
 *   KEYBOARD  the keyboard's port: the keyboard in Kenney's keys, each action's GameCube control, primary and secondary
 *             key, A captures a key (a key another row has swaps), X clears, the test strip
 *   GENERAL   Show inputs and its picture; ADVANCED a pad's own settings (dead zones, response curve, Slide at, the
 *             accelerator's curve, its Rumble and strength) beside the LIVE pictures; the GameCube page's Rumble too
 * Drawn in the flat 1080ths (menu_2d.h); the rows are the setting rows (menu_setrow.h); the glyphs menu_glyph.h's.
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
#include "menu_art.h"
#include "menu_glyph.h"
#include "menu_setrow.h"
#include "menu_tree.h"
const char *opt_item_key(int item);   /* menu_options.c: an item's key in the driver's tree */
#include "menu_ctl.h"

int (*menu_ctl_port_of)(int port, menu_ctl_port *out);
int (*menu_ctl_set_layout)(int port, int layout);
int (*menu_ctl_reset)(int port);
int (*menu_ctl_free)(int port);
int (*menu_ctl_capture)(int port, int action);
int (*menu_ctl_capture_poll)(float *left, int *swapped);
void (*menu_ctl_capture_stop)(void);
int (*menu_ctl_claim)(int port, float *hold, int *kind);
int (*menu_ctl_adapter)(int port);
int (*menu_ctl_live_of)(int port, menu_ctl_live *out);
int (*menu_ctl_keys_of)(int port, menu_ctl_keys *out);
int (*menu_ctl_key_capture)(int port, int row, int slot);
int (*menu_ctl_key_clear)(int port, int row, int slot);
int (*menu_ctl_key_held)(const char *name);

/* ---- the pictures (app/tools/mkpads.py) ---- */
typedef struct { int part; float x, y; const char *art; } mpad_part;
typedef struct { const char *kind, *art; int unit; float box[4]; const mpad_part *parts; int n; } mpad_kind;
#include "menu_pads.inc"

static const mpad_kind *pad_of(int kind)
{
    const char *k = kind == MCTL_PLAYSTATION ? "ps" : kind == MCTL_GAMECUBE ? "gc" : kind == MCTL_STEAM ? "steam"
                    : kind == MCTL_STEAM2026 ? "steam2026" : "xbox";
    for (size_t i = 0; i < sizeof s_pad_kinds / sizeof s_pad_kinds[0]; i++)
        if (!strcmp(s_pad_kinds[i].kind, k))
            return &s_pad_kinds[i];
    return &s_pad_kinds[0];
}

static const char *const s_action_word[MA_ACTIONS] = {"Accelerate", "Air brake", "Boost", "Side attack", "Spin attack",
                                                      "Slide left", "Slide right", "Steer and tilt", "Camera", "Pause"};

#define BODY 0xD2D6D2FFu
#define LIT 0x3DFF6AFFu
#define LINE 0xC9CEC9FFu
#define DIMT 0x6F756FFFu
#define DIALOG 0x000000FFu
#define WELL 0x0B0C0BFFu
#define RAISED 0x232623FFu
#define CHIP 0x2F332FFFu
#define WARN 0xFF9F1AFFu   /* Theme WarnColor (menu_told.c's) */

enum { P_PORTS, P_PAD, P_GC, P_GENERAL, P_ADVANCED, P_KEYS };
/* hit ids (menu_options.c adds its base; all below 0x200, its range): HT_GROW the rows pages' GROWS rows of MSR_HITS,
 * HT_KEY the keyboard page's keys (two a row), HT_LAYOUT the pad page's Layout row's parts (MSR_HITS: until
 * 2026-11-19 they were HT_ROW's, so its arrows read as the rows under it) */
enum { HT_CARD = 0, HT_ROW = 0x10, HT_GROW = 0x40, HT_KEY = 0x180, HT_LAYOUT = 0x1A0 };
#define PAD_ROWS (2 + MA_ACTIONS)

static struct {
    int page, port, card, focus, back_card;
    double now;
    menu_ctl_port v;
    int capturing, cap_action;
    int kslot;                    /* the keyboard page: the key chosen (0 primary, 1 second) */
    menu_ctl_keys keys;           /* ... its rows now */
    float cap_left;
    int swap[2];                  /* the last swap's two actions (their rows say so), -1 none */
    int end;
    float W;
    int hit_base;
    float hold;                   /* the ports page: a held press on the focused empty card (0..1), its device's kind */
    int hold_kind;
} C = {.swap = {-1, -1}};

/* ---- the rows of GENERAL, ADVANCED and the GameCube page: Options' own items (menu.h menu_option_*), each with its
 * section's head (the first row of one shown). A row whose item says
 * "no row" here (no accelerator mapped, no motor) is not shown. ---- */
typedef struct { int item; const char *word, *head; } grow;
static const grow s_general[] = {
    {MENU_OPT_SHOW_INPUTS, "Show inputs", NULL}};
static const grow s_adv[] = {
    {MENU_OPT_STICK_DEAD_ZONE, "Inner dead zone", "STICK"},
    {MENU_OPT_STICK_OUTER, "Outer dead zone", NULL},
    {MENU_OPT_STICK_CURVE, "Response curve", NULL},
    {MENU_OPT_CSTICK_DEAD_ZONE, "C-Stick dead zone", NULL},
    {MENU_OPT_SLIDE_AT, "Slide at", "TRIGGERS"},
    {MENU_OPT_ACCEL_CURVE, "Accelerator curve", "ACCELERATOR"},
    {MENU_OPT_PORT_RUMBLE, "Rumble", "RUMBLE"},
    {MENU_OPT_RUMBLE_STRENGTH, "Rumble strength", NULL},
    {MENU_OPT_RUMBLE_TEST, "Test rumble", NULL}};
static const grow s_gcrows[] = {
    {MENU_OPT_GAME_CONTROLLER, "Set up in the game", NULL},
    {MENU_OPT_PORT_RUMBLE, "Rumble", NULL},
    {MENU_OPT_RUMBLE_TEST, "Test rumble", NULL}};
#define GROWS 12
static int g_port(void) { return C.page == P_GENERAL ? 0 : C.port; }
/* the page's rows shown: their entries in order (n) */
static int grows(const grow **shown)
{
    const grow *all = C.page == P_GENERAL ? s_general : C.page == P_GC ? s_gcrows : s_adv;
    const int n = C.page == P_GENERAL ? 1 : C.page == P_GC ? 3 : (int)(sizeof s_adv / sizeof s_adv[0]);
    int k = 0;
    for (int i = 0; i < n && k < GROWS; i++) {
        menu_opt_look o;
        memset(&o, 0, sizeof o);
        if (menu_option_look && menu_option_look(all[i].item, g_port(), &o) == 0)
            shown[k++] = &all[i];
    }
    return k;
}
static int g_look(int i, menu_opt_look *o)
{
    const grow *sh[GROWS];
    const int n = grows(sh);
    memset(o, 0, sizeof *o);
    if (i < 0 || i >= n || !menu_option_look)
        return 0;
    return menu_option_look(sh[i]->item, g_port(), o) == 0;
}
static int g_item(int i)
{
    const grow *sh[GROWS];
    return i >= 0 && i < grows(sh) ? sh[i]->item : -1;
}
static void as_msr(const menu_opt_look *o, msr_look *r)
{
    memset(r, 0, sizeof *r);
    r->kind = o->kind == MENU_OPT_CHOICE ? MSR_CHOICE : o->kind == MENU_OPT_TOGGLE ? MSR_SWITCH
            : o->kind == MENU_OPT_SLIDER ? MSR_SLIDER : MSR_NONE;
    snprintf(r->value, sizeof r->value, "%s", o->value);
    r->on = o->on, r->amount = o->amount, r->first = o->first, r->last = o->last;
    r->count = o->count, r->chosen = o->chosen;
    for (int k = 0; k < 6; k++)
        r->names[k] = o->names[k];
}
static int src_look(void *u, int i, msr_look *out)
{
    (void)u;
    menu_opt_look o;
    if (!g_look(i, &o))
        return 0;
    as_msr(&o, out);
    return 1;
}
static void src_step(void *u, int i, int end, int step)
{
    (void)u, (void)end;
    const int it = g_item(i);
    if (it >= 0 && menu_option_step)
        menu_option_step(it, g_port(), step);
}
static void src_amount(void *u, int i, int end, float amount)
{
    (void)u, (void)end;
    const int it = g_item(i);
    if (it >= 0 && menu_option_amount)
        menu_option_amount(it, g_port(), amount);
}
static const msr_source s_src = {NULL, src_look, src_step, src_amount};

/* ---- the layout row (a setting row: a choice of three segments; Custom is shown, never chosen: a change makes it) ---- */
static const char *const s_layout_word[3] = {"Default", "Alternative", "Custom"};
static void layout_look(msr_look *r)
{
    memset(r, 0, sizeof *r);
    r->kind = MSR_CHOICE, r->count = 3;
    for (int k = 0; k < 3; k++)
        r->names[k] = s_layout_word[k];
    r->chosen = C.v.layout < 0 ? 0 : C.v.layout;
    r->first = r->chosen == 0, r->last = r->chosen >= 1;
    snprintf(r->value, sizeof r->value, "%s", s_layout_word[r->chosen]);
}
static void layout_to(int l)
{
    if (l < 0 || l > 1 || !menu_ctl_set_layout)
        return;
    menu_ctl_set_layout(C.port, l);
    C.swap[0] = C.swap[1] = -1;
}

void mctl_enter(void)
{
    if (C.capturing && menu_ctl_capture_stop)
        menu_ctl_capture_stop();
    C.page = P_PORTS, C.capturing = 0, C.swap[0] = C.swap[1] = -1;
}
int mctl_deep(void) { return C.page != P_PORTS; }
int mctl_capturing(void) { return C.capturing; }

static void open_port(int p)
{
    menu_ctl_port v;
    if (!menu_ctl_port_of || menu_ctl_port_of(p, &v) != 0)
        return;
    if (v.setting == 0 || (v.setting == 1 && !v.device[0]))
        return;   /* nothing there: the card waits for a press */
    C.port = p, C.v = v, C.focus = 0, C.swap[0] = C.swap[1] = -1;
    C.page = v.setting == 2 || v.kind == MCTL_GAMECUBE ? P_GC : v.kind == MCTL_KEYBOARD ? P_KEYS : P_PAD;
    C.focus = C.page == P_PAD && v.layout < 0 ? 2 : 0;
    C.kslot = 0;
    if (C.page == P_KEYS && menu_ctl_keys_of)
        menu_ctl_keys_of(p, &C.keys);
}
void mctl_return(void)
{
    open_port(C.port);
}
static void capture_begin(int action)
{
    if (!menu_ctl_capture || menu_ctl_capture(C.port, action) != 0)
        return;
    C.capturing = 1, C.cap_action = action, C.cap_left = 5;
}

/* L / R on a port's page: the next port that has a controller */
static void next_port(uint32_t pr)
{
    for (int k = 1; k < 4; k++) {
        const int p = (C.port + ((pr & MENU_BTN_R) ? k : 4 - k)) % 4;
        const int was = C.page;
        open_port(p);
        if (C.port == p)
            break;
        C.page = was;
    }
}
/* the rows pages' buttons (GENERAL, ADVANCED, the GameCube page's) */
static void rows_keys(uint32_t pr, uint32_t repeat)
{
    const grow *sh[GROWS];
    const int n = grows(sh);
    if (C.focus >= n)
        C.focus = n ? n - 1 : 0;
    if (pr & MENU_BTN_UP)
        C.focus = C.focus > 0 ? C.focus - 1 : 0;
    else if (pr & MENU_BTN_DOWN)
        C.focus = C.focus < n - 1 ? C.focus + 1 : n - 1;
    else {
        menu_opt_look o;
        if (!g_look(C.focus, &o))
            return;
        if (o.kind == MENU_OPT_ACTION) {
            if ((pr & MENU_BTN_OK) && menu_option_step)
                menu_option_step(sh[C.focus]->item, g_port(), 0);
        } else {
            msr_look r;
            msr_act act;
            as_msr(&o, &r);
            if (msr_keys(&r, &C.end, pr, repeat, &act))
                msr_do(&s_src, C.focus, &act);
        }
    }
}

int mctl_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    (void)held;
    C.now = now;
    if (C.page != P_PORTS && C.page != P_GENERAL && menu_ctl_port_of)
        menu_ctl_port_of(C.port, &C.v);
    if (C.page == P_KEYS && menu_ctl_keys_of)
        menu_ctl_keys_of(C.port, &C.keys);
    if (C.capturing) {
        int swapped = -1;
        const int r = menu_ctl_capture_poll ? menu_ctl_capture_poll(&C.cap_left, &swapped) : -1;
        if (r != 0) {
            C.capturing = 0;
            if (r > 0) {
                C.swap[0] = swapped >= 0 ? C.cap_action : -1, C.swap[1] = swapped;
                if (menu_ctl_port_of)
                    menu_ctl_port_of(C.port, &C.v);
                if (C.page == P_KEYS && menu_ctl_keys_of)
                    menu_ctl_keys_of(C.port, &C.keys);
            }
        }
        return 1;
    }
    switch (C.page) {
    case P_PORTS: {
        C.hold = 0, C.hold_kind = MCTL_NONE;
        if (menu_ctl_claim && C.card < 4) {
            const int to = menu_ctl_claim(C.card, &C.hold, &C.hold_kind);
            if (to >= 0 && to < 4)
                C.card = to;
        }
        if (pr & MENU_BTN_LEFT)
            C.card = C.card > 0 ? C.card - 1 : 0;
        else if (pr & MENU_BTN_RIGHT)
            C.card = C.card < 4 ? C.card + 1 : 4;
        else if (pr & MENU_BTN_OK) {
            if (C.card == 4)
                C.page = P_GENERAL, C.focus = 0;
            else
                open_port(C.card);
        } else if ((pr & MENU_BTN_X) && C.card < 4 && menu_ctl_free)
            menu_ctl_free(C.card);
        else if ((pr & MENU_BTN_Y) && C.card < 4 && menu_ctl_adapter)
            menu_ctl_adapter(C.card);
        else if (pr & MENU_BTN_BACK)
            return 2;
        else
            return 0;   /* (L and R: Options' tabs) */
        return 1;
    }
    case P_PAD: {
        if (pr & MENU_BTN_BACK) {
            C.page = P_PORTS, C.card = C.port;
            return 1;
        }
        if (pr & (MENU_BTN_L | MENU_BTN_R)) {
            next_port(pr);
            return 1;
        }
        if (pr & MENU_BTN_Y) {
            C.page = P_ADVANCED, C.focus = 0;
            return 1;
        }
        const int first = C.v.layout < 0 ? 2 : 0;
        if (pr & MENU_BTN_UP)
            C.focus = C.focus > first ? C.focus - 1 : first;
        else if (pr & MENU_BTN_DOWN)
            C.focus = C.focus < PAD_ROWS - 1 ? C.focus + 1 : PAD_ROWS - 1;
        else if (C.focus == 0) {
            msr_look r;
            msr_act act;
            layout_look(&r);
            if (msr_keys(&r, &C.end, pr, repeat, &act)) {
                if (act.what == MSR_DO_STEP)
                    layout_to(r.chosen + act.step > 1 ? 1 : r.chosen + act.step < 0 ? 0 : r.chosen + act.step);
                else if (act.what == MSR_DO_NEXT)
                    layout_to(r.chosen >= 1 ? 0 : r.chosen + 1);
                else if (act.what == MSR_DO_SET)
                    layout_to(act.value);
            }
        } else if (pr & MENU_BTN_OK) {
            if (C.focus == 1) {
                if (menu_ctl_reset)
                    menu_ctl_reset(C.port);
                C.swap[0] = C.swap[1] = -1;
            } else
                capture_begin(C.focus - 2);
        } else if ((pr & MENU_BTN_X) && menu_ctl_reset) {
            menu_ctl_reset(C.port);
            C.swap[0] = C.swap[1] = -1;
        }
        return 1;
    }
    case P_KEYS: {
        if (pr & MENU_BTN_BACK) {
            C.page = P_PORTS, C.card = C.port;
            return 1;
        }
        if (pr & (MENU_BTN_L | MENU_BTN_R)) {
            next_port(pr);
            return 1;
        }
        const int n = C.keys.n;
        if (pr & MENU_BTN_UP)
            C.focus = C.focus > 0 ? C.focus - 1 : 0;
        else if (pr & MENU_BTN_DOWN)
            C.focus = C.focus < n - 1 ? C.focus + 1 : (n ? n - 1 : 0);
        else if (pr & MENU_BTN_LEFT)
            C.kslot = 0;
        else if (pr & MENU_BTN_RIGHT)
            C.kslot = 1;
        else if ((pr & MENU_BTN_OK) && menu_ctl_key_capture && menu_ctl_key_capture(C.port, C.focus, C.kslot) == 0)
            C.capturing = 1, C.cap_action = C.focus, C.cap_left = 5, C.swap[0] = C.swap[1] = -1;
        else if ((pr & MENU_BTN_X) && menu_ctl_key_clear) {
            menu_ctl_key_clear(C.port, C.focus, C.kslot);
            C.swap[0] = C.swap[1] = -1;
        } else if ((pr & MENU_BTN_Y) && menu_ctl_reset) {
            menu_ctl_reset(C.port);
            C.swap[0] = C.swap[1] = -1;
        }
        if (menu_ctl_keys_of)
            menu_ctl_keys_of(C.port, &C.keys);
        return 1;
    }
    case P_GC:
        if (pr & MENU_BTN_BACK)
            C.page = P_PORTS, C.card = C.port;
        else if (pr & (MENU_BTN_L | MENU_BTN_R))
            next_port(pr);
        else
            rows_keys(pr, repeat);
        return 1;
    case P_GENERAL: case P_ADVANCED: {
        if (pr & MENU_BTN_BACK) {
            C.page = C.page == P_GENERAL ? P_PORTS : P_PAD, C.focus = C.page == P_PAD ? 2 : 0;
            if (C.page == P_PORTS)
                C.card = 4;
            return 1;
        }
        if (C.page == P_ADVANCED && (pr & MENU_BTN_X) && menu_option_step) {
            menu_option_step(MENU_OPT_TUNE_RESET, C.port, 0);
            return 1;
        }
        rows_keys(pr, repeat);
        return 1;
    }
    }
    return 0;
}

int mctl_hints(unsigned *btn, const char **word, int n)
{
    int k = 0;
#define H(b, w) do { if (k < n) btn[k] = (b), word[k] = (w), k++; } while (0)
    if (C.capturing) {
        H(MENU_BTN_BACK, C.page == P_KEYS ? "Cancel" : "Hold to cancel");
        return k;
    }
    switch (C.page) {
    case P_PORTS:
        H(MENU_BTN_OK, "Open");
        if (C.card < 4) {
            menu_ctl_port v;
            const int ad = menu_ctl_port_of && menu_ctl_port_of(C.card, &v) == 0 && v.setting == 2;
            H(MENU_BTN_X, "Free the port");
            H(MENU_BTN_Y, ad ? "Next adapter port" : "GameCube adapter");
        }
        H(MENU_BTN_L | MENU_BTN_R, "Page");
        H(MENU_BTN_BACK, "Back");
        break;
    case P_PAD:
        H(MENU_BTN_OK, C.focus == 0 ? "Next" : C.focus == 1 ? "Reset" : "Change");
        if (C.v.layout == MCTL_LAYOUT_CUSTOM)
            H(MENU_BTN_X, "Reset to default");
        H(MENU_BTN_Y, "Advanced");
        H(MENU_BTN_L | MENU_BTN_R, "Port");
        H(MENU_BTN_BACK, "Back");
        break;
    case P_KEYS:
        H(MENU_BTN_OK, "Change");
        H(MENU_BTN_X, "Clear");
        if (C.v.layout == MCTL_LAYOUT_CUSTOM)
            H(MENU_BTN_Y, "Reset to default");
        H(MENU_BTN_L | MENU_BTN_R, "Port");
        H(MENU_BTN_BACK, "Back");
        break;
    default: {
        menu_opt_look o;
        if (g_look(C.focus, &o)) {
            msr_look r;
            as_msr(&o, &r);
            const char *aw = o.kind == MENU_OPT_ACTION ? (g_item(C.focus) == MENU_OPT_RUMBLE_TEST ? "Test" : "Open") : msr_ok_word(&r);
            if (aw)
                H(MENU_BTN_OK, aw);
        }
        if (C.page == P_ADVANCED)
            H(MENU_BTN_X, "Reset to default");
        if (C.page == P_GC)
            H(MENU_BTN_L | MENU_BTN_R, "Port");
        H(MENU_BTN_BACK, "Back");
        break;
    }
    }
#undef H
    return k;
}

/* ---- drawing ---- */
static uint32_t with_a(uint32_t c, float a)
{
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return (c & ~0xFFu) | (uint32_t)((float)(c & 0xFF) * a + 0.5f);
}
/* a picture of menu_art at its box in 1080ths (x0 y0 its whole picture's top left, k 1080ths a picture pixel) */
static void art_at(const char *name, float x0, float y0, float k, uint32_t rgba)
{
    const menu_art *a = menu_art_find(name);
    if (!a || menu_gx_mask_pass)
        return;
    const float bx0 = x0 + (float)a->x * k, by0 = y0 + (float)a->y * k;
    const float bx1 = bx0 + (float)a->bw * k, by1 = by0 + (float)a->bh * k;
    const float px = mui_screen_px();
    int w = (int)((bx1 - bx0) * px + 0.5f), h = (int)((by1 - by0) * px + 0.5f);
    w = w < 1 ? 1 : w > 1024 ? 1024 : w, h = h < 1 ? 1 : h > 1024 ? 1024 : h;
    const menu_gx_image im = menu_art_image(a, (float)a->x, (float)a->y, (float)(a->x + a->bw), (float)(a->y + a->bh), w, h);
    if (im)
        menu_gx_image_rect(mui_efb_x(bx0), mui_efb_y(by0), mui_efb_x(bx1), mui_efb_y(by1), im, NULL, menu_art_tint(a, rgba));
}
/* a device's silhouette (Kenney's whole-controller shape, the keyboard's for MCTL_KEYBOARD) fitted into the box w x h
 * centred on (cx, cy) */
static void silhouette(int kind, float cx, float cy, float w, float h, uint32_t rgba)
{
    const char *art = kind == MCTL_KEYBOARD ? "pads/keyboard" : pad_of(kind)->art;
    const menu_art *pa = menu_art_find(art);
    if (!pa || pa->bw <= 0 || pa->bh <= 0)
        return;
    const float kw = w / (float)pa->bw, kh = h / (float)pa->bh, k = kw < kh ? kw : kh;
    const float bw = (float)pa->bw * k, bh = (float)pa->bh * k;
    art_at(art, cx - bw / 2 - (float)pa->x * k, cy - bh / 2 - (float)pa->y * k, k, rgba);
}
void mctl_silhouette(int kind, float cx, float cy, float w, float h, uint32_t rgba) { silhouette(kind, cx, cy, w, h, rgba); }
/* a circle's outline */
static void circle_ring(float cx, float cy, float r, float w, uint32_t rgba)
{
    for (int k = 0; k < 40; k++) {
        const float a0 = (float)k / 40 * 6.2831853f, a1 = (float)(k + 1) / 40 * 6.2831853f;
        m2_line(cx + r * cosf(a0), cy + r * sinf(a0), cx + r * cosf(a1), cy + r * sinf(a1), w, rgba);
    }
}
/* an arc of the circle (cx, cy, r) from the top, clockwise, the part f (0..1) of it */
static void arc(float cx, float cy, float r, float w, float f, uint32_t rgba)
{
    const int segs = 64, n = (int)ceilf(f * (float)segs);
    for (int k = 0; k < n; k++) {
        const float t0 = (float)k / segs, t1 = fminf((float)(k + 1) / segs, f);
        const float a0 = -1.5707963f + t0 * 6.2831853f, a1 = -1.5707963f + t1 * 6.2831853f;
        m2_line(cx + r * cosf(a0), cy + r * sinf(a0), cx + r * cosf(a1), cy + r * sinf(a1), w, rgba);
    }
}

/* a look tinted (lit green, dim) */
static float glyph_at(const menu_glyph_look *g, float x, float y, float cap, uint32_t tint, float a)
{
    if (!g || (!g->n && !g->text[0]))
        return 0;
    menu_glyph_look t = *g;
    if (tint)
        for (int i = 0; i < t.n; i++)
            t.rgb[i] = tint >> 8;
    return menu_glyph_look_draw(&t, x, y, cap, a);
}

/* the actions a part carries, in words ("" none) */
static void part_words(int part, char *out, size_t size)
{
    out[0] = 0;
    for (int a = 0; a < MA_ACTIONS; a++) {
        if (C.v.act[a].part != part)
            continue;
        const char *w = s_action_word[a];
        if (C.page == P_PAD && a == MA_ACCEL && C.v.throttle >= 0 && part == MP_RT && C.v.throttle > 0) {
            static char t[40];
            snprintf(t, sizeof t, "Accelerate  %d%%", C.v.throttle);
            w = t;
        }
        /* a slide pair on one part (a GameCube controller's L R): one word */
        if (out[0] && strstr(out, w))
            continue;
        snprintf(out + strlen(out), size - strlen(out), "%s%s", out[0] ? " / " : "", w);
    }
}
static int focus_part(void)
{
    return C.page == P_PAD && C.focus >= 2 ? C.v.act[C.focus - 2].part : -1;
}

/* the picture: the shape at (cx, by) (the 64-unit box's middle across and its top), u 1080ths a unit; the callouts out
 * to columns at its sides; returns the shape's bottom */
static float picture(float cx, float by, float u, float fs, float gap, float a)
{
    const mpad_kind *k = pad_of(C.v.kind);
    const float bx = cx - 32 * u, kpx = u / (float)k->unit;
    m2_group(0, 1, a);
    art_at(k->art, bx, by, kpx, with_a(BODY, a));
    char hole[48];
    for (int i = 0; i < k->n; i++) {
        const mpad_part *p = &k->parts[i];
        if (p->art[0] && (C.v.lit >> p->part & 1)) {
            snprintf(hole, sizeof hole, "%s", p->art);
            art_at(hole, bx, by, kpx, with_a(LIT, a));
        }
    }
    /* the callouts: left and right columns by the parts' side, each sorted by height and spread to `gap`, kept level
     * with its part where it can be; the pause button's above */
    const float lx = bx + k->box[0] * u - 42, rx = bx + k->box[2] * u + 42, bottom = by + k->box[3] * u;
    int side[2][MP_PARTS], ns[2] = {0, 0}, top = -1;
    for (int i = 0; i < k->n; i++) {
        if (k->parts[i].part == MP_START) {
            top = i;
            continue;
        }
        const int s = k->parts[i].x >= 32 ? 1 : 0;
        side[s][ns[s]++] = i;
    }
    const float cap = menu_label_cap(MENU_UI, fs);
    const int fp = focus_part();
    for (int s = 0; s < 2; s++) {
        int *ids = side[s];
        const int n = ns[s];
        for (int i = 1; i < n; i++)   /* by height */
            for (int j = i; j > 0 && k->parts[ids[j]].y < k->parts[ids[j - 1]].y; j--) {
                const int t = ids[j];
                ids[j] = ids[j - 1], ids[j - 1] = t;
            }
        float ys[MP_PARTS];
        for (int i = 0; i < n; i++)
            ys[i] = by + k->parts[ids[i]].y * u;
        for (int i = 1; i < n; i++)
            ys[i] = ys[i] > ys[i - 1] + gap ? ys[i] : ys[i - 1] + gap;
        if (n && ys[n - 1] > bottom - 20) {
            ys[n - 1] = bottom - 20;
            for (int i = n - 2; i >= 0; i--)
                ys[i] = ys[i] < ys[i + 1] - gap ? ys[i] : ys[i + 1] - gap;
        }
        for (int i = 0; i < n; i++) {
            const mpad_part *p = &k->parts[ids[i]];
            const float x0 = bx + p->x * u, y0 = by + p->y * u, ex = s ? rx - 9 : lx + 9, ey = ys[i];
            const int lit = C.v.lit >> p->part & 1;
            char w[64];
            part_words(p->part, w, sizeof w);
            const uint32_t lc = lit ? LIT : LINE;
            const float kx = s ? ex - 18 : ex + 18;
            m2_line(x0, y0, kx, ey, 3.5f, with_a(0x00000099u, a));
            m2_line(kx, ey, ex, ey, 3.5f, with_a(0x00000099u, a));
            m2_line(x0, y0, kx, ey, 1.5f, with_a(lc, a));
            m2_line(kx, ey, ex, ey, 1.5f, with_a(lc, a));
            m2_disc(x0, y0, 6.0f, with_a(0x000000FFu, a));
            m2_disc(x0, y0, 4.0f, with_a(lc, a));
            const uint32_t tc = lit ? LIT : w[0] ? 0xFFFFFFFFu : DIMT;
            const char *word = w[0] ? w : "Not used";
            const float gw = menu_glyph_look_width(&C.v.part_glyph[p->part], cap), tw = m2_tw(MENU_UI, word, fs);
            const float g0 = s ? rx : lx - gw, t0 = s ? rx + gw + 10 : lx - gw - 10 - tw;
            if (p->part == fp && fp >= 0)
                m2_ring((s ? g0 : t0) - 8, ey - fs * 0.8f, (s ? t0 + tw : g0 + gw) + 8, ey + fs * 0.8f, 6, 3, with_a(LIT, a));
            glyph_at(&C.v.part_glyph[p->part], g0, ey, cap, lit ? LIT : w[0] ? 0 : DIMT, a);
            m2_tx(t0, ey, MENU_UI, word, fs, 0, with_a(tc, a));
        }
    }
    if (top >= 0) {
        const mpad_part *p = &k->parts[top];
        const float x0 = bx + p->x * u, y0 = by + p->y * u, ty = by + 6;
        const int lit = C.v.lit >> p->part & 1;
        char w[64];
        part_words(p->part, w, sizeof w);
        const uint32_t lc = lit ? LIT : LINE;
        m2_line(x0, y0, x0, ty + 22, 3.5f, with_a(0x00000099u, a));
        m2_line(x0, y0, x0, ty + 22, 1.5f, with_a(lc, a));
        m2_disc(x0, y0, 6.0f, with_a(0x000000FFu, a));
        m2_disc(x0, y0, 4.0f, with_a(lc, a));
        const char *word = w[0] ? w : "Not used";
        const float gw = menu_glyph_look_width(&C.v.part_glyph[p->part], cap), tw = m2_tw(MENU_UI, word, fs);
        const float g0 = x0 - (gw + 10 + tw) / 2;
        glyph_at(&C.v.part_glyph[p->part], g0, ty, cap, lit ? LIT : w[0] ? 0 : DIMT, a);
        m2_tx(g0 + gw + 10, ty, MENU_UI, word, fs, 0, with_a(lit ? LIT : w[0] ? 0xFFFFFFFFu : DIMT, a));
    }
    return bottom;
}

static void place_words(const char *port_word, float a)
{
    m2_group(0, 1, a);
    m2_tx(GUI_ANCHOR_X, 52, MENU_DISPLAY, "CONTROLLERS", 34, 0, with_a(TC(MENU_DIM), a));
    m2_tx(GUI_ANCHOR_X, 104, MENU_DISPLAY, port_word, GUI_ANCHOR_SIZE, 0, with_a(TC(MENU_WHITE), a));
}
static void device_title(const char *title, const char *sub, float a)
{
    const float fx = opt_fps_clear(C.W);   /* the title clear of the frame rate's box when it shows (it stood over it) */
    m2_tx(fx < C.W - 72 ? fx : C.W - 72, 74, MENU_DISPLAY, title, 72, 1, with_a(TC(MENU_WHITE), a));
    m2_tx(C.W - 72, 128, MENU_UI, sub, 32, 1, with_a(TC(MENU_DIM), a));
}
static void upper(const char *s, char *out, size_t size)
{
    size_t i = 0;
    for (; s[i] && i + 1 < size; i++)
        out[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    out[i] = 0;
}
static const char *title_of(const menu_ctl_port *v, char *buf, size_t size)
{
    switch (v->kind) {
    case MCTL_XBOX: return "XBOX CONTROLLER";
    case MCTL_PLAYSTATION: return "PLAYSTATION CONTROLLER";
    case MCTL_GAMECUBE: return "GAMECUBE CONTROLLER";
    case MCTL_STEAM: case MCTL_STEAM2026: return "STEAM CONTROLLER";
    case MCTL_KEYBOARD: return "KEYBOARD";
    default: upper(v->device[0] ? v->device : "CONTROLLER", buf, size); return buf;
    }
}
static const char *layout_line(const menu_ctl_port *v)
{
    if (v->setting == 2 || v->kind == MCTL_GAMECUBE)
        return "The game's own controls";
    return v->layout == MCTL_LAYOUT_DEFAULT ? "Default layout" : v->layout == MCTL_LAYOUT_ALTERNATIVE ? "Alternative layout"
           : v->layout == MCTL_LAYOUT_CUSTOM ? "Custom layout" : "";
}

/* the slab under a focused row and its green tick (Options' look) */
static void focus_slab(float x0, float x1, float y, float h, float a)
{
    m2_rrect(x0, y - h / 2 + 3, x1, y + h / 2 - 3, 6, with_a(RAISED, a));
    m2_plate(x0, y, 10, h * 0.56f, with_a(TC(MENU_ACCENT), a));
}

static void draw_pad_page(float a)
{
    const int compact = C.W < 1700;
    char port_word[16], tb[96], sub[64];
    snprintf(port_word, sizeof port_word, "PORT %d", C.port + 1);
    place_words(port_word, a);
    snprintf(sub, sizeof sub, "%s", layout_line(&C.v));
    if (C.v.device[0] && C.v.kind != MCTL_GENERIC)
        snprintf(sub + strlen(sub), sizeof sub - strlen(sub), "%s%s", sub[0] ? "  \xc2\xb7  " : "", C.v.device);
    device_title(title_of(&C.v, tb, sizeof tb), sub, a);
    /* the dialog and the picture */
    const float dx1 = compact ? 72 + 660 : 952, cx = compact ? 390 : 512, u = compact ? 6.45f : 8.625f;
    const float fs = compact ? 25 : 29, gap = compact ? 39 : 46;
    m2_rrect(56, 152, dx1, 780, 14, with_a(DIALOG, a));
    const float bottom = picture(cx, 196, u, fs, gap, a);
    const float ty = bottom + 44;
    (void)ty;   /* (the live test is the picture itself: no words; owner rule 2026-11-20, the UI speaks) */
    /* the ACTIONS list */
    const float px0 = compact ? 757 : 975, px1 = C.W - 72, py0 = 152;
    m2_rrect(px0, py0, px1, 960, 14, with_a(WELL, a));
    const float lab = px0 + 40, rh = 52;
    float y = py0 + 50;
    {
        const msr_place pl = {px0 + 16, px1 - 16, y, lab, px0 + (compact ? 230 : 320), px1 - 30, "layout"};
        msr_look r;
        layout_look(&r);
        if (C.v.layout >= 0) {
            if (C.focus == 0)
                focus_slab(px0 + 16, px1 - 16, y, 64, a);
            msr_draw(&pl, "Layout", &r, C.focus == 0, 0, C.hit_base + HT_LAYOUT, a, NULL);
        } else
            m2_tx(lab, y, MENU_UI, "Layout", MSR_LABEL, 0, with_a(DIMT, a));
    }
    y += 62;
    if (C.focus == 1)
        focus_slab(px0 + 16, px1 - 16, y, 64, a);
    m2_tx(lab, y, MENU_UI, "Reset to default", MSR_LABEL, 0, with_a(C.v.layout < 0 ? DIMT : TC(MENU_WHITE), a));
    m2_tx(px1 - 36, y, MENU_UI, ">", 34, 1, with_a(TC(MENU_DIM), a));
    m2_hit(C.hit_base + HT_ROW + 1, px0 + 16, y - 30, px1 - 16, y + 30);
    mt_node("reset", MT_BUTTON, "Reset to default", C.hit_base + HT_ROW + 1, MT_IF(C.focus == 1, MT_FOCUSED) | MT_IF(C.v.layout < 0, MT_DISABLED), NULL);
    y += 46;
    m2_line(px0 + 30, y, px1 - 30, y, 2, with_a(0x2A2E2AFFu, a));
    y += 30;
    const float gcx = px0 + (compact ? 300 : 420);
    m2_tx(lab, y, MENU_UI, "ACTION", 26, 0, with_a(DIMT, a));
    m2_tx(gcx, y, MENU_UI, "GAMECUBE", 26, 0, with_a(DIMT, a));
    m2_tx(px1 - 40, y, MENU_UI, "BUTTON", 26, 1, with_a(DIMT, a));
    y += 40;
    const float cap = menu_label_cap(MENU_UI, 34);
    for (int i = 0; i < MA_ACTIONS; i++, y += rh + 2) {
        const menu_ctl_action *x = &C.v.act[i];
        const int foc = C.focus == i + 2, lit = x->part >= 0 && (C.v.lit >> x->part & 1);
        if (C.swap[1] >= 0 && (i == C.swap[0] || i == C.swap[1]))
            m2_rrect(px0 + 16, y - rh / 2 + 2, px1 - 16, y + rh / 2 - 2, 6, with_a(0x3DFF6A24u, a));
        if (foc)
            focus_slab(px0 + 16, px1 - 16, y, rh + 4, a);
        m2_tx(lab, y, MENU_UI, s_action_word[i], 38, 0, with_a(lit ? LIT : TC(MENU_WHITE), a));
        const float cw = m2_tw(MENU_UI, x->gc, 26) + 22;
        m2_rrect(gcx, y - 19, gcx + cw, y + 19, 4, with_a(CHIP, a));
        m2_tx(gcx + 11, y, MENU_UI, x->gc, 26, 0, with_a(TC(MENU_WHITE), a));
        float gx = px1 - 40;
        if (x->glyph.n || x->glyph.text[0]) {
            const float gw = menu_glyph_look_width(&x->glyph, cap);
            gx -= gw;
            glyph_at(&x->glyph, gx, y, cap, lit ? LIT : 0, a);
        } else
            m2_tx(gx, y, MENU_UI, "-", 30, 1, with_a(DIMT, a)), gx -= 20;
        if (C.swap[1] >= 0 && (i == C.swap[0] || i == C.swap[1])) {
            char t[64];
            snprintf(t, sizeof t, "Swapped with %s", s_action_word[i == C.swap[0] ? C.swap[1] : C.swap[0]]);
            m2_tx(gx - 14, y, MENU_UI, t, 26, 1, with_a(TC(MENU_ACCENT), a));
        }
        m2_hit(C.hit_base + HT_ROW + 2 + i, px0 + 16, y - rh / 2, px1 - 16, y + rh / 2);
        mt_node(mt_k("action%d", i), MT_ROW, s_action_word[i], C.hit_base + HT_ROW + 2 + i, MT_IF(foc, MT_FOCUSED), x->gc);
    }
}

static float rows_at(float x0, float x1, float y, float a);
static void draw_gc_page(float a)
{
    const int compact = C.W < 1700;
    char port_word[16];
    snprintf(port_word, sizeof port_word, "PORT %d", C.port + 1);
    place_words(port_word, a);
    char on[64];
    snprintf(on, sizeof on, "On the GameCube adapter, port %d", C.v.chan + 1);
    device_title("GAMECUBE CONTROLLER", C.v.setting == 2 ? on : C.v.device, a);
    const float dx1 = compact ? 72 + 660 : 952, cx = compact ? 390 : 512, u = compact ? 6.7f : 9.0f;
    m2_rrect(56, 152, dx1, 800, 14, with_a(DIALOG, a));
    const float bottom = picture(cx, 168, u, compact ? 25 : 29, compact ? 39 : 46, a);
    (void)bottom;   /* (the live test is the picture itself: no words) */
    const float px0 = compact ? 757 : 1095, px1 = C.W - 72, py0 = 226;
    m2_rrect(px0, py0, px1, py0 + 360, 14, with_a(WELL, a));   /* the chip and up to three rows */
    const char *chip = "THE GAME'S OWN CONTROLS";
    const float cw = m2_tw(MENU_DISPLAY, chip, 34) + 36;
    m2_plate(px0 + 30, py0 + 46, cw, 46, with_a(0xFFFFFFFFu, a));
    m2_tx(px0 + 48, py0 + 46, MENU_DISPLAY, chip, 34, 0, with_a(0x000000FFu, a));
    /* its rows: Set up in the game, Rumble (this port's own), Test rumble */
    rows_at(px0, px1, py0 + 130, a);
}

/* the rows of a rows page (shown ones, their heads) in the panel x0..x1 from y (no line of words under them: labels
 * and values only). The rows' bottom */
static float rows_at(float x0, float x1, float y, float a)
{
    const grow *sh[GROWS];
    const int n = grows(sh);
    float fy = y;
    for (int i = 0; i < n; i++) {
        menu_opt_look o;
        if (!g_look(i, &o))
            continue;
        if (sh[i]->head) {
            y += i ? 4 : 0;
            m2_tx(x0 + 48, y, MENU_UI, sh[i]->head, 24, 0, with_a(DIMT, a));
            y += 42;
        }
        if (C.focus == i)
            focus_slab(x0 + 16, x1 - 16, y, 58, a), fy = y;
        const msr_place pl = {x0 + 16, x1 - 16, y, x0 + 48, x0 + 360, x1 - 40, MT_ON ? opt_item_key(sh[i]->item) : NULL};
        if (o.kind == MENU_OPT_ACTION) {
            m2_tx(x0 + 48, y, MENU_UI, sh[i]->word, MSR_LABEL, 0, with_a(TC(MENU_WHITE), a));
            m2_tx(x1 - 40, y, MENU_UI, o.value[0] ? o.value : ">", 30, 1, with_a(TC(MENU_DIM), a));
            m2_hit(C.hit_base + HT_GROW + i * MSR_HITS, x0 + 16, y - 30, x1 - 16, y + 30);
            mt_node(pl.key, MT_BUTTON, sh[i]->word, C.hit_base + HT_GROW + i * MSR_HITS, MT_IF(C.focus == i, MT_FOCUSED), o.value[0] ? o.value : NULL);
        } else {
            msr_look r;
            as_msr(&o, &r);
            msr_draw(&pl, sh[i]->word, &r, C.focus == i, C.end, C.hit_base + HT_GROW + i * MSR_HITS, a, NULL);
        }
        y += 60;
    }
    (void)fy;
    return y;
}

/* ---- the Advanced page's live pictures ---- */
static void circle(float cx, float cy, float r, float w, int dashed, uint32_t c)
{
    const int segs = 72;
    for (int k = 0; k < segs; k++) {
        if (dashed && (k & 1))
            continue;
        const float a0 = (float)k / segs * 6.2831853f, a1 = (float)(k + 1) / segs * 6.2831853f;
        m2_line(cx + r * cosf(a0), cy + r * sinf(a0), cx + r * cosf(a1), cy + r * sinf(a1), w, c);
    }
}
/* what the game gets for the stick read `d` (0..1 of its whole) by the page's settings */
static float response(const menu_ctl_live *l, float d)
{
    const float in = (float)l->inner / 100.0f, out = l->outer > 0 && l->outer < 100 ? (float)l->outer / 100.0f : 1.0f;
    float v = d <= in ? 0 : (d - in) / (out - in);
    v = v > 1 ? 1 : v;
    return l->curve == 1 ? v * v : l->curve == 2 ? v * (2 - v) : v;
}
static void draw_live(const menu_ctl_live *l, float x0, float y0, float x1, float y1, float a)
{
    m2_rrect(x0, y0, x1, y1, 14, with_a(DIALOG, a));
    m2_tx(x0 + 30, y0 + 44, MENU_DISPLAY, "LIVE", 32, 0, with_a(TC(MENU_WHITE), a));
    const float w = x1 - x0, R = w * 0.2f, cx = x0 + w * 0.29f, cy = y0 + 110 + R + 20;
    char t[96];
    if (l->inner >= 0) {   /* the stick: its whole, the dead zones, the stick read (a ring) and what the game gets (a dot) */
        circle(cx, cy, R, 2, 0, with_a(0x8A8F8AFFu, a));
        m2_line(cx - R, cy, cx + R, cy, 1, with_a(0x3A3F3AFFu, a));
        m2_line(cx, cy - R, cx, cy + R, 1, with_a(0x3A3F3AFFu, a));
        if (l->inner > 0)
            m2_disc(cx, cy, R * (float)l->inner / 100.0f, with_a(0x2F332FFFu, a)), circle(cx, cy, R * (float)l->inner / 100.0f, 2, 0, with_a(0x6F756FFFu, a));
        if (l->outer > 0 && l->outer < 100)
            circle(cx, cy, R * (float)l->outer / 100.0f, 2, 1, with_a(0xC9CEC9FFu, a));
        m2_disc(cx + l->stick[0] * R, cy - l->stick[1] * R, 11, with_a(TC(MENU_ACCENT), a));
        circle(cx + l->stick_raw[0] * R, cy - l->stick_raw[1] * R, 12, 3, 0, with_a(0xFFFFFFFFu, a));
        const float ly = cy + R + 50;
        circle(x0 + 40, ly, 8, 2.5f, 0, with_a(0xFFFFFFFFu, a));
        m2_tx(x0 + 56, ly, MENU_UI, "the stick", 26, 0, with_a(TC(MENU_WHITE), a));
        const float gx = x0 + 70 + m2_tw(MENU_UI, "the stick", 26) + 22;
        m2_disc(gx, ly, 8, with_a(TC(MENU_ACCENT), a));
        m2_tx(gx + 16, ly, MENU_UI, "the game gets", 26, 0, with_a(TC(MENU_WHITE), a));
        if (l->outer > 0 && l->outer < 100)
            snprintf(t, sizeof t, "%d%% gives %d%%   inner %d%% \xC2\xB7 full past %d%%", (int)(l->stick_raw_dist * 100 + 0.5f),
                     (int)(l->stick_dist * 100 + 0.5f), l->inner, l->outer);
        else
            snprintf(t, sizeof t, "%d%% gives %d%%   inner %d%%", (int)(l->stick_raw_dist * 100 + 0.5f),
                     (int)(l->stick_dist * 100 + 0.5f), l->inner);
        m2_tx(x0 + 30, ly + 40, MENU_UI, t, 26, 0, with_a(TC(MENU_DIM), a));
        /* the response: the stick read along, what the game gets up */
        const float gx0 = x0 + w * 0.58f, gx1 = x1 - 40, gy0 = y0 + 110, gy1 = gy0 + (gx1 - gx0) * 0.72f;
        m2_rrect(gx0, gy0, gx1, gy1, 4, with_a(0x0B0C0BFFu, a));
        m2_ring(gx0, gy0, gx1, gy1, 4, 1.5f, with_a(0x3A3F3AFFu, a));
        for (int k = 0; k < 20; k += 2)
            m2_line(gx0 + (gx1 - gx0) * k / 20.0f, gy1 - (gy1 - gy0) * k / 20.0f, gx0 + (gx1 - gx0) * (k + 1) / 20.0f,
                    gy1 - (gy1 - gy0) * (k + 1) / 20.0f, 1.5f, with_a(0x6F756FFFu, a));
        float px = gx0, py = gy1;
        for (int k = 1; k <= 48; k++) {
            const float d = (float)k / 48.0f, nx = gx0 + (gx1 - gx0) * d, ny = gy1 - (gy1 - gy0) * response(l, d);
            m2_line(px, py, nx, ny, 3, with_a(TC(MENU_ACCENT), a));
            px = nx, py = ny;
        }
        const float rd = l->stick_raw_dist > 1 ? 1 : l->stick_raw_dist;
        m2_disc(gx0 + (gx1 - gx0) * rd, gy1 - (gy1 - gy0) * response(l, rd), 8, with_a(TC(MENU_ACCENT), a));
        static const char *const cw[3] = {"Linear", "Smooth", "Sharp"};
        snprintf(t, sizeof t, "RESPONSE \xC2\xB7 %s", cw[l->curve >= 0 && l->curve < 3 ? l->curve : 0]);
        m2_tx(gx0, gy1 + 30, MENU_UI, t, 24, 0, with_a(TC(MENU_DIM), a));
        /* the triggers: how far each is pulled, the white line Slide at, "Slide" past it */
        float by = gy1 + 100;
        for (int i = 0; i < 2; i++, by += 56) {
            const float bx0 = gx0 + 50, bx1 = gx1 - 70;
            m2_tx(gx0, by, MENU_UI, i ? "R" : "L", 28, 0, with_a(TC(MENU_WHITE), a));   /* (the GameCube's L and R, on any layout) */
            m2_rrect(bx0, by - 15, bx1, by + 15, 5, with_a(0x2A2E2AFFu, a));
            const float f = l->trigger[i] < 0 ? 0 : l->trigger[i] > 1 ? 1 : l->trigger[i];
            if (f > 0.01f)
                m2_rrect(bx0, by - 15, bx0 + (bx1 - bx0) * f, by + 15, 5, with_a(l->trigger_on[i] ? TC(MENU_ACCENT) : 0x8A8F8AFFu, a));
            const float tx = bx0 + (bx1 - bx0) * (l->threshold > 1 ? 1 : l->threshold);
            m2_line(tx, by - 22, tx, by + 22, 3, with_a(0xFFFFFFFFu, a));
            if (l->trigger_on[i])
                m2_tx(bx1 + 14, by, MENU_UI, "Slide", 26, 0, with_a(TC(MENU_ACCENT), a));
            else {
                snprintf(t, sizeof t, "%d%%", (int)(f * 100 + 0.5f));
                m2_tx(bx1 + 14, by, MENU_UI, t, 26, 0, with_a(TC(MENU_WHITE), a));
            }
        }
        by += 20;
        if (l->accel_raw >= 0) {   /* the analog accelerator: the pull and what the game gets */
            snprintf(t, sizeof t, "Accelerator %d%% gives %d%%", (int)(l->accel_raw * 100 + 0.5f), (int)(l->accel * 100 + 0.5f));
            m2_tx(gx0, by, MENU_UI, t, 26, 0, with_a(TC(MENU_WHITE), a));
            by += 50;
        }
        if (l->rumble >= 0) {   /* the rumble: its bars by the strength */
            const int on = l->rumble > 0, st = l->strength >= 0 ? l->strength : 100;
            for (int k = 0; k < 5; k++) {
                const float h = 14 + 10 * (float)((k == 2) ? 2 : (k == 1 || k == 3) ? 1 : 0);
                const int lit = on && st >= 20 * k + 10;
                m2_rrect(gx0 + k * 15, by - h / 2, gx0 + k * 15 + 9, by + h / 2, 2, with_a(lit ? TC(MENU_ACCENT) : 0x3A3F3AFFu, a));
            }
            if (on && l->strength >= 0)
                snprintf(t, sizeof t, "Rumble %d%%", st);
            else
                snprintf(t, sizeof t, "Rumble %s", on ? "on" : "off");
            m2_tx(gx0 + 90, by, MENU_UI, t, 28, 0, with_a(on ? TC(MENU_WHITE) : DIMT, a));
        }
    }
}

static void draw_rows_page(float a)
{
    const int compact = C.W < 1700;
    if (C.page == P_GENERAL) {
        place_words("GENERAL", a);
        const float x0 = 72, x1 = compact ? C.W - 72 : x0 + 960, y0 = 230;
        m2_rrect(x0, y0, x1, y0 + 220, 14, with_a(WELL, a));
        rows_at(x0, x1, y0 + 56, a);
        /* Show inputs as it would be: In the picture, the skin with this frame's pad of port 1 */
        menu_opt_look o;
        if (!g_look(0, &o) || o.chosen <= 0)
            return;
        const float pw = compact ? 360 : 400, px1 = C.W - 72, px0 = px1 - pw, py1 = 1000, py0 = py1 - pw * 0.5f - 40;
        m2_tx(px0, py0 - 34, MENU_DISPLAY, o.chosen == 1 ? "IN THE PICTURE" : "IN ITS OWN WINDOW", 34, 0, with_a(TC(MENU_WHITE), a));
        m2_rrect(px0, py0, px1, py1, 12, with_a(o.chosen == 1 ? DIALOG : 0x101210F0u, a));
        if (o.chosen == 2)
            m2_ring(px0, py0, px1, py1, 12, 2, with_a(0x6F756FFFu, a));
        struct menu_pad_view pad;
        if (!menu_pad_raw(&pad))
            memset(&pad, 0, sizeof pad), pad.stick_x = pad.stick_y = pad.substick_x = pad.substick_y = 0x80;
        m2_group(0, 1, a);
        menu_inputs_draw(&pad, m2_x_efb(px0 + 20), m2_y_efb(py0 + 20), m2_x_efb(px1 - 20), m2_y_efb(py0 + 20 + (pw - 40) * 0.5f),
                         (pw - 40) * mui_screen_px(), a);
        return;
    }
    char t[64], tb[96];
    snprintf(t, sizeof t, "PORT %d  \xc2\xb7  %s", C.port + 1, title_of(&C.v, tb, sizeof tb));
    m2_tx(GUI_ANCHOR_X, 52, MENU_DISPLAY, t, 34, 0, with_a(TC(MENU_DIM), a));
    m2_tx(GUI_ANCHOR_X, 104, MENU_DISPLAY, "ADVANCED", GUI_ANCHOR_SIZE, 0, with_a(TC(MENU_WHITE), a));
    const float rx0 = compact ? 72 + 640 : 1040, rx1 = C.W - 72, y0 = 186;
    menu_ctl_live l;
    memset(&l, 0, sizeof l);
    l.inner = -1;
    if (menu_ctl_live_of)
        menu_ctl_live_of(C.port, &l);
    draw_live(&l, 72, y0, rx0 - 24, 1004, a);
    m2_rrect(rx0, y0, rx1, 1004, 14, with_a(WELL, a));
    rows_at(rx0, rx1, y0 + 40, a);
}

/* ---- the keyboard page: the keyboard's picture of Kenney's keys (lit: in use; white: the key being set, or held),
 * the rows' list (each action, its GameCube control, its primary and second key) and the test strip ---- */
typedef struct { const char *name, *art; } kkey;   /* DInput's name, Kenney's picture (keyboard_<art>) */
static const kkey s_kb_row0[] = {{"ESCAPE", "escape"}, {"1", "1"}, {"2", "2"}, {"3", "3"}, {"4", "4"}, {"5", "5"},
    {"6", "6"}, {"7", "7"}, {"8", "8"}, {"9", "9"}, {"0", "0"}, {"MINUS", "minus"}, {"EQUALS", "equals"}, {"BACK", "backspace"}};
static const kkey s_kb_row1[] = {{"TAB", "tab"}, {"Q", "q"}, {"W", "w"}, {"E", "e"}, {"R", "r"}, {"T", "t"}, {"Y", "y"},
    {"U", "u"}, {"I", "i"}, {"O", "o"}, {"P", "p"}, {"LBRACKET", "bracket_open"}, {"RBRACKET", "bracket_close"},
    {"BACKSLASH", "slash_back"}};
static const kkey s_kb_row2[] = {{"CAPITAL", "capslock"}, {"A", "a"}, {"S", "s"}, {"D", "d"}, {"F", "f"}, {"G", "g"},
    {"H", "h"}, {"J", "j"}, {"K", "k"}, {"L", "l"}, {"SEMICOLON", "semicolon"}, {"APOSTROPHE", "apostrophe"},
    {"RETURN", "enter"}};
static const kkey s_kb_row3[] = {{"LSHIFT", "shift"}, {"Z", "z"}, {"X", "x"}, {"C", "c"}, {"V", "v"}, {"B", "b"},
    {"N", "n"}, {"M", "m"}, {"COMMA", "comma"}, {"PERIOD", "period"}, {"SLASH", "slash_forward"}, {"RSHIFT", "shift"}};
static const kkey s_kb_row4[] = {{"LCONTROL", "ctrl"}, {"LWIN", "win"}, {"LMENU", "alt"}, {"SPACE", "space"},
    {"RMENU", "alt"}, {"RCONTROL", "ctrl"}};
static const struct { const kkey *k; int n; } s_kb_rows[5] = {
    {s_kb_row0, sizeof s_kb_row0 / sizeof s_kb_row0[0]}, {s_kb_row1, sizeof s_kb_row1 / sizeof s_kb_row1[0]},
    {s_kb_row2, sizeof s_kb_row2 / sizeof s_kb_row2[0]}, {s_kb_row3, sizeof s_kb_row3 / sizeof s_kb_row3[0]},
    {s_kb_row4, sizeof s_kb_row4 / sizeof s_kb_row4[0]}};
static const kkey s_kb_arrows[4] = {{"UP", "arrow_up"}, {"LEFT", "arrow_left"}, {"DOWN", "arrow_down"}, {"RIGHT", "arrow_right"}};
/* a picture key's name matches a row's key (Shift is either Shift, Ctrl and Alt the same) */
static int key_is(const char *pic, const char *row)
{
    if (!strcmp(pic, row))
        return 1;
    static const char *const both[3][3] = {{"Shift", "LSHIFT", "RSHIFT"}, {"Ctrl", "LCONTROL", "RCONTROL"}, {"Alt", "LMENU", "RMENU"}};
    for (int i = 0; i < 3; i++)
        if (!strcmp(row, both[i][0]) && (!strcmp(pic, both[i][1]) || !strcmp(pic, both[i][2])))
            return 1;
    return 0;
}
/* the picture key's state: 2 the key being set (the chosen row's chosen key) or held, 1 in use, 0 neither */
static int key_state(const char *name)
{
    if (menu_ctl_key_held && menu_ctl_key_held(name))
        return 2;
    int used = 0;
    for (int i = 0; i < C.keys.n; i++)
        for (int j = 0; j < 2; j++)
            if (C.keys.row[i].key[j][0] && key_is(name, C.keys.row[i].key[j])) {
                if (i == C.focus && j == C.kslot)
                    return 2;
                used = 1;
            }
    return used;
}
static float kb_key(const kkey *k, float x, float y, float cap, float a)
{
    char art[48];
    snprintf(art, sizeof art, "kenney/keyboard_%s", k->art);
    menu_glyph_look g;
    memset(&g, 0, sizeof g);
    const menu_art *ma = menu_art_find(art);
    if (ma)
        g.art[0] = ma->name, g.rgb[0] = 0xFFFFFF, g.n = 1;
    else
        snprintf(g.text, sizeof g.text, "%s", k->name);
    const int st = key_state(k->name);
    return glyph_at(&g, x, y, cap, st == 2 ? 0xFFFFFFFFu : st ? LIT : 0x8A8F8AFFu, a);
}
static void draw_keys_page(float a)
{
    const int compact = C.W < 1700;
    char port_word[16];
    snprintf(port_word, sizeof port_word, "PORT %d", C.port + 1);
    place_words(port_word, a);
    device_title("KEYBOARD", layout_line(&C.v), a);
    /* the picture */
    const float dx0 = 56, dx1 = compact ? 72 + 620 : 1000, dy0 = 260, dy1 = 700;
    m2_rrect(dx0, dy0, dx1, dy1, 14, with_a(DIALOG, a));
    const float cap = compact ? 15.0f : 21.5f, gap = compact ? 3 : 5, rowh = cap * 2.04f + gap * 2;
    float y = dy0 + 30 + rowh / 2, right = 0;
    for (int r = 0; r < 5; r++, y += rowh) {
        float x = dx0 + 30 + (r == 4 ? cap * 2.2f : 0);
        for (int i = 0; i < s_kb_rows[r].n; i++)
            x += kb_key(&s_kb_rows[r].k[i], x, y, cap, a) + gap;
        right = x > right ? x : right;
    }
    /* the arrows at the right of the bottom rows */
    {
        const float kw = cap * 2.04f + gap, ax = dx1 - 30 - 3 * kw;
        kb_key(&s_kb_arrows[0], ax + kw, dy0 + 30 + rowh * 3.5f, cap, a);
        for (int i = 1; i < 4; i++)
            kb_key(&s_kb_arrows[i], ax + (float)(i - 1) * kw, dy0 + 30 + rowh * 4.5f, cap, a);
    }
    /* the test strip: the actions whose keys are held now */
    const float ty0 = 830, ty1 = 960;
    m2_rrect(dx0, ty0, dx1, ty1, 14, with_a(DIALOG, a));
    m2_tx(dx0 + 30, ty0 + 40, MENU_DISPLAY, "TEST", 30, 0, with_a(TC(MENU_WHITE), a));
    float tx = dx0 + (compact ? 200 : 240);
    const float tcap = menu_label_cap(MENU_UI, 30);
    int shown = 0;
    for (int i = 0; i < C.keys.n && tx < dx1 - 120; i++) {
        if (!C.keys.row[i].held)
            continue;
        const menu_ctl_key_row *k = &C.keys.row[i];
        const int j = k->key[0][0] && menu_ctl_key_held && menu_ctl_key_held(k->key[0]) ? 0 : 1;
        tx += glyph_at(&k->glyph[j], tx, ty0 + 65, tcap, LIT, a) + 10;
        m2_tx(tx, ty0 + 65, MENU_UI, k->action, 30, 0, with_a(LIT, a));
        tx += m2_tw(MENU_UI, k->action, 30) + 28;
        shown++;
    }
    if (!shown)
        m2_tx(tx, ty0 + 65, MENU_UI, "Nothing held", 28, 0, with_a(DIMT, a));
    /* the list */
    const float px0 = compact ? 712 : 1040, px1 = C.W - 72, py0 = 186, rh = compact ? 47 : 49;
    m2_rrect(px0, py0, px1, py0 + 66 + rh * (float)C.keys.n, 14, with_a(WELL, a));
    const float lab = px0 + 40, gcx = px0 + (px1 - px0) * 0.47f, k1 = px0 + (px1 - px0) * 0.70f, k2 = px1 - (px1 - px0) * 0.12f;
    y = py0 + 36;
    m2_tx(lab, y, MENU_UI, "ACTION", 24, 0, with_a(DIMT, a));
    m2_tx(gcx, y, MENU_UI, "GAMECUBE", 24, 0, with_a(DIMT, a));
    m2_tx(k1, y, MENU_UI, "PRIMARY", 24, 2, with_a(DIMT, a));
    m2_tx(k2, y, MENU_UI, "SECONDARY", 24, 2, with_a(DIMT, a));
    y += 30 + rh / 2;
    const float kcap = menu_label_cap(MENU_UI, compact ? 26 : 30);
    for (int i = 0; i < C.keys.n; i++, y += rh) {
        const menu_ctl_key_row *k = &C.keys.row[i];
        const int foc = C.focus == i;
        mt_push(mt_k("key%d", i), MT_ROW, k->action, 0, MT_IF(foc, MT_FOCUSED));   /* (its two keys its buttons) */
        if (C.swap[1] >= 0 && (i == C.swap[0] || i == C.swap[1]))
            m2_rrect(px0 + 16, y - rh / 2 + 2, px1 - 16, y + rh / 2 - 2, 6, with_a(0x3DFF6A24u, a));
        if (foc)
            focus_slab(px0 + 16, px1 - 16, y, rh + 2, a);
        m2_tx(lab, y, MENU_UI, k->action, compact ? 30 : 34, 0, with_a(k->held ? LIT : TC(MENU_WHITE), a));
        const float cw = m2_tw(MENU_UI, k->gc, 22) + 20;
        m2_rrect(gcx, y - 17, gcx + cw, y + 17, 4, with_a(CHIP, a));
        m2_tx(gcx + 10, y, MENU_UI, k->gc, 22, 0, with_a(TC(MENU_WHITE), a));
        for (int j = 0; j < 2; j++) {
            const float cx = j ? k2 : k1;
            if (k->glyph[j].n || k->glyph[j].text[0]) {
                const float gw = menu_glyph_look_width(&k->glyph[j], kcap);
                glyph_at(&k->glyph[j], cx - gw / 2, y, kcap, 0, a);
            } else
                m2_tx(cx, y, MENU_UI, "\xE2\x80\x94", 26, 2, with_a(DIMT, a));
            if (foc && j == C.kslot)
                m2_ring(cx - 54, y - rh / 2 + 4, cx + 54, y + rh / 2 - 4, 8, 3, with_a(TC(MENU_ACCENT), a));
            m2_hit(C.hit_base + HT_KEY + i * 2 + j, cx - 60, y - rh / 2, cx + 60, y + rh / 2);
            mt_node(j ? "secondary" : "primary", MT_BUTTON, j ? "SECONDARY" : "PRIMARY", C.hit_base + HT_KEY + i * 2 + j,
                    MT_IF(foc && j == C.kslot, MT_FOCUSED), k->key[j][0] ? k->key[j] : NULL);
        }
        mt_pop();
    }
}

/* the ports page: a card a port and GENERAL */
static void draw_ports(float a)
{
    const float x0 = 72, y = 230, ch = 560, gap = 24, avail = C.W - 144;
    const float cw = (avail - 4 * gap) / 4.6f, gw = avail - 4 * (cw + gap);
    for (int p = 0; p < 4; p++) {
        menu_ctl_port v;
        memset(&v, 0, sizeof v);
        if (menu_ctl_port_of)
            menu_ctl_port_of(p, &v);
        const float cx0 = x0 + (float)p * (cw + gap), cx1 = cx0 + cw;
        const int empty = v.setting == 0 || (v.setting == 1 && !v.device[0]);
        m2_rrect(cx0, y, cx1, y + ch, 14, with_a(DIALOG, a));
        if (C.card == p)
            m2_ring(cx0 - 9, y - 9, cx1 + 9, y + ch + 9, 18, 4, with_a(TC(MENU_ACCENT), a));
        char pw[16];
        snprintf(pw, sizeof pw, "PORT %d", p + 1);
        const float chip_w = m2_tw(MENU_DISPLAY, pw, 28) + 26;
        m2_plate(cx0 + 18, y + 34, chip_w, 38, with_a(empty ? 0xFFFFFF29u : 0xFFFFFFFFu, a));
        m2_tx(cx0 + 31, y + 34, MENU_DISPLAY, pw, 28, 0, with_a(empty ? 0xFFFFFFFFu : 0x000000FFu, a));
        if (v.setting == 2) {   /* the adapter's port it reads */
            char ad[24];
            snprintf(ad, sizeof ad, "ADAPTER PORT %d", v.chan + 1);
            const float aw = m2_tw(MENU_UI, ad, 22) + 20;
            m2_rrect(cx1 - 18 - aw, y + 19, cx1 - 18, y + 49, 4, with_a(CHIP, a));
            m2_tx(cx1 - 28, y + 34, MENU_UI, ad, 22, 1, with_a(TC(MENU_WHITE), a));
        }
        if (empty && C.card == p && C.hold > 0 && !menu_gx_mask_pass) {
            /* a held press: that device's silhouette, a ring filling round it until it takes the port */
            const float mx = (cx0 + cx1) / 2, my = y + 250, r = (cw - 60) / 2 < 170 ? (cw - 60) / 2 : 170;
            m2_ring(cx0 + 22, y + 90, cx1 - 22, y + ch - 150, 10, 3, with_a(0xFFFFFF59u, a));
            silhouette(C.hold_kind, mx, my, r * 1.25f, r * 1.0f, with_a(0xFFFFFFFFu, a * (0.55f + 0.45f * C.hold)));
            arc(mx, my, r, 8, 1, with_a(0x2F332FFFu, a));
            arc(mx, my, r, 8, C.hold, with_a(TC(MENU_ACCENT), a));
        } else if (empty) {
            m2_ring(cx0 + 22, y + 90, cx1 - 22, y + ch - 150, 10, 3, with_a(0xFFFFFF59u, a));
            const float mx = (cx0 + cx1) / 2;
            /* the kinds it takes, two by two (an Xbox, a PlayStation and a GameCube pad, the keyboard), and A (Enter)
             * pulsing: held, it takes the port (no words: the owner's rule, the UI speaks) */
            static const int kinds[4] = {MCTL_XBOX, MCTL_PLAYSTATION, MCTL_GAMECUBE, MCTL_KEYBOARD};
            const float iw = (cw - 100) / 2.0f;
            for (int k = 0; k < 4 && !menu_gx_mask_pass; k++)
                silhouette(kinds[k], mx + (k & 1 ? 1 : -1) * (iw / 2 + 6), y + 165 + 100 * (float)(k >> 1), iw - 16, 80,
                           with_a(0xFFFFFF8Cu, a));
            const float pulse = 0.5f + 0.5f * sinf((float)C.now * 4.4f), cap = menu_label_cap(MENU_UI, 34 + 6 * pulse);
            const float gw = menu_button_glyph_width(MENU_BTN_OK, cap);
            menu_button_glyph(MENU_BTN_OK, mx - gw / 2, y + 362, cap, a * (0.55f + 0.45f * pulse));
        } else if (v.setting == 2) {
            /* the GameCube adapter's port: the controller's shape by the adapter's state (app_input_adapter_line):
             * not found a dim outline; no driver a driver's chip crossed out; in use a lock; open the adapter's four
             * ports as pips, lit where a controller sits, this card's ringed */
            const float mx = (cx0 + cx1) / 2, my = y + 100 + (ch - 330) / 2, sw = cw - 70, sh = ch - 330;
            const int st = v.adapter_state;
            if (!menu_gx_mask_pass) {
                if (st == MCTL_AD_OPEN)
                    silhouette(MCTL_GAMECUBE, mx, my, sw, sh, with_a(v.connected ? 0xFFFFFFFFu : 0xFFFFFF59u, a));
                else {   /* an outline: the shape dim, moved round a small circle, its inside the card's black again */
                    const uint32_t oc = with_a(0x8A8F8AFFu, a * (st == MCTL_AD_NOT_FOUND ? 0.8f : 0.5f));
                    for (int k = 0; k < 12; k++)
                        silhouette(MCTL_GAMECUBE, mx + 4 * cosf((float)k * 0.5235988f), my + 4 * sinf((float)k * 0.5235988f), sw,
                                   sh, oc);
                    silhouette(MCTL_GAMECUBE, mx, my, sw, sh, with_a(DIALOG, a));
                }
                if (st == MCTL_AD_NO_DRIVER)
                    mctl_glyph_driver_missing(mx, my, 96, with_a(0xFFFFFFFFu, a));
                else if (st == MCTL_AD_IN_USE)
                    mctl_glyph_lock(mx, my, 96, with_a(0xFFFFFFFFu, a));
            }
            m2_tx(cx0 + 24, y + ch - 136, MENU_UI, "GameCube adapter", 36, 0, with_a(st == MCTL_AD_OPEN ? TC(MENU_WHITE) : DIMT, a));
            if (st == MCTL_AD_OPEN) {
                for (int c = 0; c < 4; c++) {
                    const float px = cx0 + 36 + 46 * (float)c, py = y + ch - 80;
                    if (!menu_gx_mask_pass) {
                        m2_disc(px, py, 11, with_a(v.adapter_pips >> c & 1 ? TC(MENU_ACCENT) : 0x3A3F3AFFu, a));
                        if (c == v.chan)
                            circle_ring(px, py, 19, 3, with_a(0xFFFFFFFFu, a));
                    }
                }
            } else if (st != MCTL_AD_NOT_FOUND)
                m2_tx(cx0 + 24, y + ch - 80, MENU_UI, st == MCTL_AD_NO_DRIVER ? "No driver" : "In use", 30, 0, with_a(TC(MENU_DIM), a));
        } else {
            /* the shape, white, in the card's middle */
            const char *art = v.kind == MCTL_KEYBOARD ? "pads/keyboard" : pad_of(v.kind)->art;
            const menu_art *pa = menu_art_find(art);
            if (pa) {
                const float room = cw - 70, k = room / (float)pa->bw;
                const float h = (float)pa->bh * k, top = y + 100 + (ch - 330 - h) / 2;
                art_at(art, (cx0 + cx1) / 2 - room / 2 - (float)pa->x * k, top - (float)pa->y * k, k, with_a(0xFFFFFFFFu, a));
            }
            char nm[40];
            snprintf(nm, sizeof nm, "%s", v.device);
            while (strlen(nm) > 4 && m2_tw(MENU_UI, nm, 36) > cw - 50)
                strcpy(nm + strlen(nm) - 4, "...");
            m2_tx(cx0 + 24, y + ch - 136, MENU_UI, nm, 36, 0, with_a(TC(MENU_WHITE), a));
            m2_tx(cx0 + 24, y + ch - 92, MENU_UI, layout_line(&v), 28, 0,
                  with_a(v.connected ? TC(MENU_DIM) : DIMT, a));
            if (!v.connected)
                m2_tx(cx0 + 24, y + ch - 56, MENU_UI, "Not plugged in", 26, 0, with_a(DIMT, a));
        }
        m2_hit(C.hit_base + HT_CARD + p, cx0, y, cx1, y + ch);
        mt_node(mt_k("port%d", p + 1), MT_CARD, pw, C.hit_base + HT_CARD + p,
                MT_IF(C.card == p, MT_FOCUSED) | MT_IF(v.connected, MT_CHECKED), empty ? NULL : v.setting == 2 ? "GameCube adapter" : v.device);
        m2_tree_rect(cx0, y, cx1, y + ch);
    }
    /* GENERAL */
    const float gx0 = x0 + 4 * (cw + gap), gx1 = gx0 + gw;
    m2_rrect(gx0, y, gx1, y + 320, 14, with_a(DIALOG, a));
    if (C.card == 4)
        m2_ring(gx0 - 9, y - 9, gx1 + 9, y + 329, 18, 4, with_a(TC(MENU_ACCENT), a));
    m2_tx(gx0 + 22, y + 34, MENU_DISPLAY, "GENERAL", 30, 0, with_a(TC(MENU_WHITE), a));
    for (int i = 0; i < 1; i++) {
        menu_opt_look o;
        memset(&o, 0, sizeof o);
        if (menu_option_look)
            menu_option_look(s_general[i].item, 0, &o);
        const char *val = o.kind == MENU_OPT_TOGGLE ? (o.on ? "On" : "Off") : o.value[0] ? o.value
                          : o.count > 0 && o.chosen >= 0 && o.chosen < o.count && o.names[o.chosen] ? o.names[o.chosen] : "";
        m2_tx(gx0 + 22, y + 100 + i * 100, MENU_UI, s_general[i].word, 26, 0, with_a(TC(MENU_DIM), a));
        m2_tx(gx0 + 22, y + 138 + i * 100, MENU_UI, val, 34, 0, with_a(TC(MENU_WHITE), a));
    }
    m2_hit(C.hit_base + HT_CARD + 4, gx0, y, gx1, y + 320);
    mt_node("general", MT_CARD, "GENERAL", C.hit_base + HT_CARD + 4, MT_IF(C.card == 4, MT_FOCUSED), NULL);
    m2_tree_rect(gx0, y, gx1, y + 320);
}

/* the capture: menu_confirm's look (a veil, a black leaning slab), the question, a countdown ring, how to cancel */
static void draw_capture(float a)
{
    m2_rrect(0, 0, C.W, 1080, 0, with_a(0x00000080u, a));
    const float sw = 960, sh = 352, x0 = (C.W - sw) / 2, y0 = 540 - sh / 2 - 16, lean = sh * 0.14f;
    const float q[4][2] = {{x0 + lean, y0}, {x0 + sw + lean, y0}, {x0 + sw - lean, y0 + sh}, {x0 - lean, y0 + sh}};
    m2_poly(q, 4, with_a(0x000000EEu, a));
    char t[64];
    const int keys = C.page == P_KEYS;
    const char *aw = keys ? (C.cap_action >= 0 && C.cap_action < C.keys.n ? C.keys.row[C.cap_action].action : "")
                          : s_action_word[C.cap_action];
    upper(aw, t, sizeof t);
    char head[96];
    snprintf(head, sizeof head, "PRESS A %s FOR %s", keys ? "KEY" : "BUTTON", t);
    m2_tx(C.W / 2, y0 + 78, MENU_DISPLAY, head, 62, 2, with_a(TC(MENU_WHITE), a));
    /* the ring: the time left of five seconds */
    const float rx = C.W / 2 - 230, ry = y0 + 214, r = 48;
    const float f = C.cap_left / 5.0f;
    for (int k = 0; k < 48; k++) {
        const float t0 = (float)k / 48.0f, t1 = (float)(k + 1) / 48.0f;
        const float a0 = -1.5707963f + t0 * 6.2831853f, a1 = -1.5707963f + t1 * 6.2831853f;
        m2_line(rx + r * cosf(a0), ry + r * sinf(a0), rx + r * cosf(a1), ry + r * sinf(a1), 9,
                with_a(t0 < f ? TC(MENU_ACCENT) : 0x2F332FFFu, a));
    }
    char n[8];
    snprintf(n, sizeof n, "%d", (int)ceilf(C.cap_left));
    m2_tx(rx, ry, MENU_DISPLAY, n, 48, 2, with_a(TC(MENU_WHITE), a));
    const float cap = menu_label_cap(MENU_UI, 32);
    float x = rx + 80;
    if (keys) {   /* the key it has now (the one being set), Esc to cancel */
        const menu_glyph_look *g = C.cap_action >= 0 && C.cap_action < C.keys.n ? &C.keys.row[C.cap_action].glyph[C.kslot] : NULL;
        snprintf(t, sizeof t, "%s is on", aw);
        m2_tx(x, ry - 26, MENU_UI, g && (g->n || g->text[0]) ? t : "Not set now", 32, 0, with_a(TC(MENU_WHITE), a));
        x += m2_tw(MENU_UI, g && (g->n || g->text[0]) ? t : "Not set now", 32) + 12;
        if (g && (g->n || g->text[0]))
            x += glyph_at(g, x, ry - 26, cap, 0, a) + 12, m2_tx(x, ry - 26, MENU_UI, "now", 32, 0, with_a(TC(MENU_WHITE), a));
        x = rx + 80;
        menu_glyph_look esc;
        memset(&esc, 0, sizeof esc);
        const menu_art *ea = menu_art_find("kenney/keyboard_escape");
        if (ea)
            esc.art[0] = ea->name, esc.rgb[0] = 0xFFFFFF, esc.n = 1;
        x += glyph_at(&esc, x, ry + 26, menu_label_cap(MENU_UI, 26), 0, a) + 10;
        m2_tx(x, ry + 26, MENU_UI, "to cancel", 26, 0, with_a(TC(MENU_DIM), a));
        return;
    }
    snprintf(t, sizeof t, "%s is on", s_action_word[C.cap_action]);
    m2_tx(x, ry - 26, MENU_UI, t, 32, 0, with_a(TC(MENU_WHITE), a));
    x += m2_tw(MENU_UI, t, 32) + 12;
    x += glyph_at(&C.v.act[C.cap_action].glyph, x, ry - 26, cap, 0, a) + 12;
    m2_tx(x, ry - 26, MENU_UI, "now", 32, 0, with_a(TC(MENU_WHITE), a));
    x = rx + 80;
    m2_tx(x, ry + 26, MENU_UI, "Hold", 26, 0, with_a(TC(MENU_DIM), a));
    x += m2_tw(MENU_UI, "Hold", 26) + 10;
    x += menu_button_glyph(MENU_BTN_BACK, x, ry + 26, menu_label_cap(MENU_UI, 26), a) + 10;
    m2_tx(x, ry + 26, MENU_UI, "to cancel", 26, 0, with_a(TC(MENU_DIM), a));
}

void mctl_draw(double now, float a, float w)
{
    C.now = now, C.W = w;
    if (C.page != P_PORTS && C.page != P_GENERAL && menu_ctl_port_of)
        menu_ctl_port_of(C.port, &C.v);
    m2_group(0, 1, a);
    switch (C.page) {
    case P_PORTS: draw_ports(a); break;
    case P_PAD: draw_pad_page(a); break;
    case P_GC: draw_gc_page(a); break;
    case P_KEYS:
        if (menu_ctl_keys_of)
            menu_ctl_keys_of(C.port, &C.keys);
        draw_keys_page(a);
        break;
    default: draw_rows_page(a); break;
    }
    if (C.capturing)
        draw_capture(a);
}

/* the pointer: menu_options.c gives its clicks on our regions (id less its base) */
void mctl_set_hit_base(int base) { C.hit_base = base; }
/* the pointer over one of its items (menu.h menu_hover, through menu_options.c opt_hover): a port's card, a row or a
 * key takes the focus, as Up and Down (and left and right on the keys) give it, as a click does without its press; 1
 * an item with a focus of its own (no tone), 0 none */
int mctl_hover(int id, int apply)
{
    if (C.capturing)
        return 1;                                          /* (a control being set: nothing moves) */
    if (C.page == P_PORTS && id >= HT_CARD && id < HT_CARD + 5) {
        if (apply)
            C.card = id - HT_CARD;
        return 1;
    }
    if (C.page == P_PAD && ((id >= HT_ROW + 1 && id < HT_ROW + PAD_ROWS) || (id >= HT_LAYOUT && id < HT_LAYOUT + MSR_HITS))) {
        if (apply)
            C.focus = id >= HT_LAYOUT ? 0 : id - HT_ROW;
        return 1;
    }
    if (C.page == P_KEYS && id >= HT_KEY && id < HT_KEY + 2 * MCTL_KEY_ROWS) {
        if (apply)
            C.focus = (id - HT_KEY) / 2, C.kslot = (id - HT_KEY) % 2;
        return 1;
    }
    if ((C.page == P_GENERAL || C.page == P_ADVANCED || C.page == P_GC) && id >= HT_GROW && id < HT_KEY) {
        const int i = (id - HT_GROW) / MSR_HITS;
        menu_opt_look o;
        if (!g_look(i, &o))
            return 0;
        if (apply)
            C.focus = i;
        return 1;
    }
    return 0;
}
void mctl_click(int id)
{
    if (C.capturing)
        return;
    if (C.page == P_PORTS && id >= HT_CARD && id < HT_CARD + 5) {
        if (C.card == id - HT_CARD)
            mctl_update(C.now, MENU_BTN_OK, 0, 0);
        else
            C.card = id - HT_CARD;
    } else if (C.page == P_PAD && ((id >= HT_ROW && id < HT_ROW + PAD_ROWS) || (id >= HT_LAYOUT && id < HT_LAYOUT + MSR_HITS))) {
        const int row = id >= HT_LAYOUT ? 0 : id - HT_ROW;
        if (row >= 2 || row == 1) {
            const int was = C.focus == row;
            C.focus = row;
            if (was)
                mctl_update(C.now, MENU_BTN_OK, 0, 0);
        } else {
            C.focus = 0;
            mctl_update(C.now, MENU_BTN_OK, 0, 0);
        }
    } else if (C.page == P_KEYS && id >= HT_KEY && id < HT_KEY + 2 * MCTL_KEY_ROWS) {
        const int row = (id - HT_KEY) / 2, slot = (id - HT_KEY) % 2, was = C.focus == row && C.kslot == slot;
        C.focus = row, C.kslot = slot;
        if (was)
            mctl_update(C.now, MENU_BTN_OK, 0, 0);
    } else if ((C.page == P_GENERAL || C.page == P_ADVANCED || C.page == P_GC) && id >= HT_GROW && id < HT_KEY) {
        const int i = (id - HT_GROW) / MSR_HITS, part = (id - HT_GROW) % MSR_HITS, was = C.focus == i;
        C.focus = i;
        menu_opt_look o;
        if (!g_look(i, &o))
            return;
        msr_look r;
        msr_act act;
        int drag = 0;
        as_msr(&o, &r);
        if (o.kind == MENU_OPT_ACTION)
            mctl_update(C.now, MENU_BTN_OK, 0, 0);
        else if (msr_click(&r, part, was, &C.end, &drag, &act))
            msr_do(&s_src, i, &act);
    }
}

/* ---- the notes (menu_ctl.h mctl_note_*): one plate at the top's middle, its own clock (the frames' times passed) ---- */
#define NOTE_S 2.6f
static struct { int on, kind, port; float age; double last; int out_port, out_kind; } N = {.last = -1, .out_port = -1};
void mctl_note_missing(int port, int kind) { N.out_port = port, N.out_kind = kind; }
void mctl_note_took(int port, int kind)
{
    N.on = 1, N.kind = kind, N.port = port, N.age = 0, N.last = -1;
    fprintf(stderr, "menu: controllers: port %d taken (kind %d): its chip\n", port + 1, kind);
}
int mctl_note_wanted(void) { return !menu_tv && (N.on || N.out_port >= 0); }   /* (Piconet TV: no pad note on the stream) */
/* the missing pad's chip (online, over the player's own race): the port's chip, the pad's silhouette struck through */
static void note_missing(float aspect, uint32_t picture_width)
{
    const float W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    const float pw = 260, ph = 92, x0 = W / 2 - pw / 2;
    const float y0 = menu_hud_clear ? menu_hud_clear(pw / 2 / W, ph, 24) : 24;
    m2_group(0, 1, 1);
    m2_rrect(x0, y0, x0 + pw, y0 + ph, 8, 0x171917DBu);
    char word[8];
    snprintf(word, sizeof word, "P%d", N.out_port + 1);
    const float cw = m2_tw(MENU_DISPLAY, word, 30) + 26;
    m2_plate(x0 + 20, y0 + ph / 2, cw, 40, WARN);
    m2_tx(x0 + 33, y0 + ph / 2, MENU_DISPLAY, word, 30, 0, 0x000000FFu);
    if (MT_ON) {   /* (the driver's tree: the pad that dropped, a root notice: its port's word) */
        mt_node_("pad_missing", MT_TEXT, word, 0, MT_DISABLED, NULL);
        m2_tree_rect(x0, y0, x0 + pw, y0 + ph);
    }
    if (menu_gx_mask_pass)
        return;
    const float sx = x0 + 20 + cw + (pw - 20 - cw) / 2, sw = pw - cw - 64, sh = ph - 26;
    silhouette(N.out_kind, sx, y0 + ph / 2, sw, sh, 0xFFFFFF80u);
    m2_line(sx - sw * 0.42f, y0 + ph - 14, sx + sw * 0.42f, y0 + 14, 9, 0x000000C0u);
    m2_line(sx - sw * 0.42f, y0 + ph - 14, sx + sw * 0.42f, y0 + 14, 5, WARN);
}
static uint32_t mix_rgba(uint32_t a, uint32_t b, float t)
{
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    uint32_t o = 0;
    for (int k = 0; k < 32; k += 8) {
        const float x = (float)(a >> k & 255), y = (float)(b >> k & 255);
        o |= (uint32_t)(x + (y - x) * t + 0.5f) << k;
    }
    return o;
}
void mctl_note_draw(double now, float aspect, uint32_t picture_width, int race)
{
    if (race && N.out_port >= 0) {   /* (the missing pad's chip stands while it is missing; the other note waits) */
        note_missing(aspect, picture_width);
        return;
    }
    if (!N.on)
        return;
    if (!menu_gx_mask_pass) {   /* (drawn twice a frame, the backing's mask first: the clock moves once) */
        const double dt = N.last < 0 || now < N.last ? 0 : fmin(now - N.last, 0.1);
        N.last = now, N.age += (float)dt;
    }
    if (N.age > NOTE_S) {
        N.on = 0;
        return;
    }
    const float W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    const float a = N.age < 0.2f ? N.age / 0.2f : N.age > NOTE_S - 0.4f ? (NOTE_S - N.age) / 0.4f : 1.0f;
    const float lit = (N.age - 0.15f) / 0.5f;
    const float pw = 300, ph = 100, x0 = W / 2 - pw / 2;
    const float y0 = race && menu_hud_clear ? menu_hud_clear(pw / 2 / W, ph, 24) : 24 + 64;
    m2_group(0, 1, a);
    m2_rrect(x0, y0, x0 + pw, y0 + ph, 8, with_a(0x171917DBu, a));
    char pw_word[16];
    snprintf(pw_word, sizeof pw_word, "PORT %d", N.port + 1);
    const float cw = m2_tw(MENU_DISPLAY, pw_word, 28) + 26;
    m2_plate(x0 + 22, y0 + ph / 2, cw, 38, with_a(0xFFFFFFFFu, a));
    m2_tx(x0 + 35, y0 + ph / 2, MENU_DISPLAY, pw_word, 28, 0, with_a(0x000000FFu, a));
    if (MT_ON) {   /* (the driver's tree: the note a root notice, its port's word) */
        mt_node_("pad_note", MT_TEXT, pw_word, 0, 0, NULL);
        m2_tree_rect(x0, y0, x0 + pw, y0 + ph);
    }
    if (!menu_gx_mask_pass)
        silhouette(N.kind, x0 + 22 + cw + (pw - 22 - cw) / 2, y0 + ph / 2, pw - cw - 70, ph - 24,
                   with_a(mix_rgba(DIMT, TC(MENU_ACCENT), lit), a));
}

/* ---- the state glyphs (menu_ctl.h mctl_glyph_*): drawn, no picture; each in a box of `s` 1080ths round (cx, cy) ---- */
/* a plug pulled out of its socket: the cable and the plug at the left, a gap, the socket at the right */
void mctl_glyph_unplugged(float cx, float cy, float s, uint32_t rgba)
{
    if (menu_gx_mask_pass)
        return;
    const float u = s / 10, w = u * 0.9f;
    m2_line(cx - 5 * u, cy + 2.2f * u, cx - 3.6f * u, cy + 2.2f * u, w, rgba);          /* the cable, bent up */
    m2_line(cx - 3.6f * u, cy + 2.2f * u, cx - 3.6f * u, cy, w, rgba);
    m2_rrect(cx - 3.8f * u, cy - 1.6f * u, cx - 1.2f * u, cy + 1.6f * u, u * 0.5f, rgba);  /* the plug */
    m2_line(cx - 1.2f * u, cy - 0.8f * u, cx + 0.2f * u, cy - 0.8f * u, w, rgba);       /* its prongs */
    m2_line(cx - 1.2f * u, cy + 0.8f * u, cx + 0.2f * u, cy + 0.8f * u, w, rgba);
    m2_ring(cx + 1.8f * u, cy - 2.2f * u, cx + 5 * u, cy + 2.2f * u, u * 0.6f, w, rgba); /* the socket */
    m2_disc(cx + 3.4f * u, cy - 0.8f * u, u * 0.45f, rgba);
    m2_disc(cx + 3.4f * u, cy + 0.8f * u, u * 0.45f, rgba);
}
/* a padlock: the shackle's arch over the body */
void mctl_glyph_lock(float cx, float cy, float s, uint32_t rgba)
{
    if (menu_gx_mask_pass)
        return;
    const float u = s / 10, r = 2.4f * u, sy = cy - 0.6f * u;
    for (int k = 0; k < 16; k++) {   /* the arch: the circle's upper half */
        const float a0 = 3.1415927f + 3.1415927f * (float)k / 16, a1 = 3.1415927f + 3.1415927f * (float)(k + 1) / 16;
        m2_line(cx + r * cosf(a0), sy + r * sinf(a0), cx + r * cosf(a1), sy + r * sinf(a1), u * 1.0f, rgba);
    }
    m2_line(cx - r, sy, cx - r, cy + 0.4f * u, u, rgba);
    m2_line(cx + r, sy, cx + r, cy + 0.4f * u, u, rgba);
    m2_rrect(cx - 3.6f * u, cy - 0.2f * u, cx + 3.6f * u, cy + 4.6f * u, u * 0.6f, rgba);
    m2_disc(cx, cy + 2.0f * u, u * 0.7f, 0x000000FFu);
}
/* a driver's chip (a square with pins each side) crossed out */
void mctl_glyph_driver_missing(float cx, float cy, float s, uint32_t rgba)
{
    if (menu_gx_mask_pass)
        return;
    const float u = s / 10, h = 3.2f * u;
    m2_rrect(cx - h, cy - h, cx + h, cy + h, u * 0.5f, rgba);
    for (int i = -1; i <= 1; i++) {
        const float y = cy + (float)i * 1.9f * u;
        m2_line(cx - h - 1.6f * u, y, cx - h, y, u * 0.7f, rgba);
        m2_line(cx + h, y, cx + h + 1.6f * u, y, u * 0.7f, rgba);
    }
    m2_line(cx - 4.8f * u, cy - 4.8f * u, cx + 4.8f * u, cy + 4.8f * u, u * 1.1f, WARN);
    m2_line(cx - 4.8f * u, cy + 4.8f * u, cx + 4.8f * u, cy - 4.8f * u, u * 1.1f, WARN);
}
