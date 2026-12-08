/* menu_replaybar.c: what is drawn over a replay of the Replays page while it plays (menu_replays.h mrb_*; README.md
 * "Replays"): the scrubber's bar, and the observer's parts the core's spectator controls tell (fzgx/host.h
 * SpectatorShow: the race order, the racer followed, the camera kind). The numbers are the core's (app/app_replays.c
 * hands them over each frame); nothing here reads the game.
 *
 * Direction D (Theme.axaml), the pause menu's timeline's look (menu_pause.c): the race stays whole, no veil; the words
 * get the main page's dark backing hugging each glyph (menu.c menu_overlay draws this twice, the first time as the
 * backing's mask). Along the foot the bar: the recording a white track at 28%, what can be shown at once a little
 * brighter, the race up to the moment shown in the green, the moment a white knob with its race time over it, the laps'
 * marks; the track grows from 6 to 10 while the replay stands. Top left the race order (the racer followed on the green
 * leaning plate), over the bar the racer followed (name, machine, lap, speed), top right the course and the camera.
 * What the spectator controls' Z chooses: Observer all of it, the game's HUD the bar alone, Clean nothing.
 *
 * The pointer (the menu's pointer layer, menu.c menu_pointer_at / menu_hover / menu_click / menu_pointer, as the pause
 * menu's): each part is a hit region of the frame's drawing. The bar is pressed or dragged to the step under the
 * pointer (the core's scrub: the picture follows it while held), a row of the race order follows that racer, the camera's
 * name takes the next kind, the play mark and the picture itself pause or play, the hints' Play, Racer, Camera and
 * Back do what their buttons do.
 *
 * The hints are the viewer's controls on the device last touched (menu_glyph.h): a pad's A pauses or plays, its stick
 * (or L and R held) scrubs, the D-pad's sides take the racer and its up and down the camera, X the leader, Y the
 * closest battle, Z what is drawn over the picture, START the music on or off, B goes back; the keyboard's Space, arrows
 * (five seconds), comma and full stop (a frame), brackets (the racer), up and down (the camera), Home and End, M (the
 * music, as everywhere: app/app_menu.c), Esc. The part under a pointer that shows is toned; the pointer hides at rest as over a race
 * (no screen takes it). What was asked waits in mrb_asked for the program (app/app_replays.c), which hands it to the
 * core's own controls (Host::ReplayKeys, ReplayScrub, SpectatorClicks): nothing here acts on the replay itself.
 * Over a live race watched (mrb_view.live: no bar) the pointer has the race order, the camera's name and their hints.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_glyph.h"
#include "menu_lobby.h"
#include "menu_replays.h"
#include "menu_tree.h"
#include "gfx.h"

/* (app/app_hud.h: the game's HUD's opacity, the scene load's word; none: whole) the bar on a replay's way out (B, Back: the
 * view's leaving) goes with the old world as the game's HUD does, as the pause menu kept through a way out does (menu_pause.c
 * P.keep); at a replay's start it shows at once by its own state (render1-vk144, main's call) */
__attribute__((weak)) float app_hud_opacity(void);

#define T_IN 0.20f
#define TOWER_ROWS 10
static const char *const s_kind[10] = {"CHASE 1", "CHASE 2", "CHASE 3", "TV", "AUTO",
                                       "FIXED 1", "FIXED 2", "FIXED 3", "FIXED 4", "FIRST PERSON"};

/* the pointer's items (menu/README.md "Pointer item ranges": 0x4900-0x49FF) */
enum { IT_BAR = 0x4900, IT_PLAY, IT_CAMERA, IT_PICTURE, IT_HINT_PLAY, IT_HINT_RACER, IT_HINT_CAMERA,
       IT_HINT_BACK, IT_HINT_NONE /* a hint with no click of its own: the plain pointer, a click does nothing */,
       IT_HINT_MUSIC /* Music On / Off (app/app_music.h; the pad's START, the keyboard's M) */,
       IT_ROW0 = 0x4920 /* + the seat, 30 */, IT_END = 0x49FF };
#define NONE 0xFFFFFFFFu

static struct {
    int on;
    mrb_view v;
    double now, on_at, big_at, small_at;
    int stood;
    int big;                /* the bar's track grown: the replay stands, or the pointer is on the bar */
    int hover;              /* the item under a pointer that shows (0 none) */
    int drag;               /* the bar held by the pointer */
    float bar_x0, bar_x1;   /* the bar's ends at the last drawing (EFB pixels) */
    mrb_ask ask;            /* what the pointer asked since the program last took it */
} B;

int opt_reduced(void);
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static uint32_t with_a(uint32_t c, float a) { return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f); }
static float out3(float x) { x = clamp01(x); return 1 - (1 - x) * (1 - x) * (1 - x); }

static void ask_clear(void)
{
    memset(&B.ask, 0, sizeof B.ask);
    B.ask.kind = -1, B.ask.follow = B.ask.scrub = NONE;
}
void mrb_set(const mrb_view *v, double now)
{
    B.now = now;
    if (!v) {
        B.on = 0, B.hover = 0, B.drag = 0;
        ask_clear();
        return;
    }
    if (!B.on) {
        B.on_at = now, B.big = v->standing, B.big_at = B.small_at = now - 1, B.hover = 0, B.drag = 0;
        ask_clear();
    }
    B.stood = v->standing;
    const int big = v->standing || B.drag || B.hover == IT_BAR;
    if (big != B.big)
        (big ? (B.big_at = now) : (B.small_at = now)), B.big = big;
    B.on = 1;
    B.v = *v;
}
int mrb_shown(void) { return B.on && B.v.view != 2; }

/* ---- the pointer ---- */
int mrb_owns(int item) { return item >= IT_BAR && item <= IT_END; }
int mrb_pointer_at(float x, float y, int valid, int *look)
{
    *look = 0;
    if (!mrb_shown() || !valid || B.v.leaving)
        return -1;
    if (B.drag) {
        *look = MENU_LOOK_SCRUBBING;                       /* a timeline (menu.h enum menu_look) */
        return IT_BAR;
    }
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (id == IT_BAR) {
        *look = MENU_LOOK_SCRUB;                           /* a press starts the drag (app_menu.c) */
        return id;
    }
    if (id == IT_HINT_NONE)
        return id;                                         /* (the plain pointer; no pause under a word of the line) */
    if (mrb_owns(id)) {
        *look = 1;
        return id;
    }
    if (B.v.live)
        return -1;                                         /* (a live race watched: nothing to pause) */
    return IT_PICTURE;                                     /* the picture itself: a click pauses or plays */
}
void mrb_hover(int item, int shown) { B.hover = mrb_shown() && shown && mrb_owns(item) && item != IT_PICTURE ? item : 0; }
/* the racer `by` places after the one followed in the race order, round, the ones that may not be followed passed over
 * (as the D-pad's right and left: the core's spectator::ByRank); NONE: no other */
uint32_t mrb_racer_by(int by)
{
    if (!B.on)
        return NONE;
    const mrb_view *v = &B.v;
    int at = -1;
    for (uint32_t i = 0; i < v->count; i++)
        if (v->rows[i].seat == v->follow)
            at = (int)i;
    const int n = (int)v->count;
    for (int k = 0; at >= 0 && k < n - 1; k++) {
        at = ((at + by) % n + n) % n;
        if (v->rows[at].pickable)
            return v->rows[at].seat;
    }
    return NONE;
}
/* the camera kind `by` after the one shown among those the course allows, round (as the D-pad's down and up); -1 none */
int mrb_kind_by(int by)
{
    if (!B.on)
        return -1;
    const mrb_view *v = &B.v;
    for (uint32_t k = v->kind, n = 0; n < 10; n++) {
        k = (k + 10u + (uint32_t)by) % 10u;
        if (v->kinds >> k & 1u)
            return k == v->kind ? -1 : (int)k;
    }
    return -1;
}
void mrb_click(int item, uint32_t button)
{
    if (!mrb_shown() || !mrb_owns(item) || B.v.leaving)
        return;
    /* the wheel (app_menu.c: a notch is LEFT or RIGHT): over the race order the racer before or after, over the
     * camera's name the kind before or after; nothing elsewhere */
    if (button == MENU_BTN_LEFT || button == MENU_BTN_RIGHT) {
        const int by = button == MENU_BTN_RIGHT ? 1 : -1;
        if (item >= IT_ROW0 && item < IT_ROW0 + 30)
            B.ask.follow = mrb_racer_by(by);
        else if (item == IT_CAMERA)
            B.ask.kind = mrb_kind_by(by);
        return;
    }
    if (button != MENU_BTN_OK)
        return;
    if (B.v.live && item != IT_CAMERA && item != IT_HINT_CAMERA && item != IT_HINT_RACER && item < IT_ROW0)
        return;                                            /* (a live race watched: the racer and the camera alone) */
    if (item == IT_BAR)
        B.drag = 1;                                        /* (mrb_pointer, this frame: the step under the pointer) */
    else if (item == IT_PLAY || item == IT_HINT_PLAY || item == IT_PICTURE)
        B.ask.pause = 1;
    else if (item == IT_CAMERA || item == IT_HINT_CAMERA)
        B.ask.kind = mrb_kind_by(1);
    else if (item == IT_HINT_RACER)
        B.ask.follow = mrb_racer_by(1);
    else if (item == IT_HINT_BACK)
        B.ask.leave = 1;
    else if (item == IT_HINT_MUSIC)
        B.ask.music = 1;
    else if (item >= IT_ROW0 && item < IT_ROW0 + 30)
        B.ask.follow = (uint32_t)(item - IT_ROW0);
}
void mrb_pointer(float x, float y, int valid, int held)
{
    (void)y;
    if (!B.drag)
        return;
    if (!(held & 1) || !valid || !mrb_shown()) {
        B.drag = 0;
        return;
    }
    const float span = B.bar_x1 - B.bar_x0;
    if (!(span > 1))
        return;
    const uint32_t first = B.v.first, last = B.v.last > B.v.first ? B.v.last : B.v.first + 1;
    const double f = clamp01((x - B.bar_x0) / span);
    B.ask.scrub = (uint32_t)floor(first + f * (double)(last - first) + 0.5);
}
int mrb_asked(mrb_ask *out)
{
    if (!B.on)
        ask_clear();                                       /* (no bar: nothing was asked) */
    *out = B.ask;
    ask_clear();
    return out->pause || out->leave || out->kind >= 0 || out->follow != NONE || out->scrub != NONE || out->music;
}
/* the tone of the part under the pointer (menu.c draw_tone's: white at 60 of 255, D's 6 corners) */
static void tone(int item, float x0, float y0, float x1, float y1, float a)
{
    if (B.hover == item)
        m2_rrect(x0, y0, x1, y1, 6, with_a(0xFFFFFF3Cu, a));
}

/* a race time as the series writes it: 1'45"300 (tenths of a second dropped for the knob: 1'45"3) */
static void race_time(char *out, size_t n, uint32_t steps, int long_form)
{
    const uint32_t ms = (uint32_t)((double)steps * 1000.0 / 60.0);
    if (long_form)
        snprintf(out, n, "%u'%02u\"%03u", ms / 60000, ms / 1000 % 60, ms % 1000);
    else
        snprintf(out, n, "%u'%02u\"%u", ms / 60000, ms / 1000 % 60, ms / 100 % 10);
}
static void gap_text(const mrb_racer *r, char *out, size_t n)
{
    switch (r->gap_kind) {
    case 2: snprintf(out, n, "+%u.%03u", r->gap_ms / 1000, r->gap_ms % 1000); break;
    case 3: snprintf(out, n, "+%u LAP%s", r->gap_laps, r->gap_laps == 1 ? "" : "S"); break;
    case 4: snprintf(out, n, "KO"); break;
    case 5: snprintf(out, n, r->gap_ms ? "+%u.%03u" : "FINISH", r->gap_ms / 1000, r->gap_ms % 1000); break;
    default: out[0] = 0; break;
    }
}

static void caps(char *out, size_t n, const char *s);
static void draw_bar(float W, float a)
{
    const mrb_view *v = &B.v;
    const float x0 = 120, x1 = W - 120, y = 990;
    const float grow = opt_reduced() ? (B.big ? 1.0f : 0.0f)
                     : B.big ? out3((float)((B.now - B.big_at) / 0.12)) : 1 - out3((float)((B.now - B.small_at) / 0.12));
    const float th = 6 + 4 * grow, kr = 12 + 4 * grow;
    const uint32_t first = v->first, last = v->last > v->first ? v->last : v->first + 1;
    const float span = (float)(last - first);
#define AT(s) (x0 + (x1 - x0) * clamp01(((float)(s) - (float)first) / span))
    m2_group(0, 1, a);
    m2_rrect(x0, y - th / 2, x1, y + th / 2, th / 2, with_a(0xFFFFFF47u, a));
    const float xb = AT(v->buffered), xp = AT(v->played);
    if (xb > x0 + 1)
        m2_rrect(x0, y - th / 2, xb, y + th / 2, th / 2, with_a(0xFFFFFF70u, a));
    if (xp > x0 + 1)
        m2_rrect(x0, y - th / 2, xp, y + th / 2, th / 2, with_a(TC(MENU_ACCENT), a));
    for (uint32_t i = 0; i < v->laps && i < 16; i++) {   /* the leader's laps */
        const float lx = AT(v->lap_at[i]);
        m2_line(lx, y - th / 2 - 6, lx, y + th / 2 + 6, 2, with_a(TC(MENU_WHITE), 0.8f * a));
    }
    m2_disc(xp, y, kr, with_a(TC(MENU_WHITE), a));
    m2_hit(IT_BAR, x0 - 12, y - 34, x1 + 12, y + 34);
    B.bar_x0 = m2_x_efb(x0), B.bar_x1 = m2_x_efb(x1);
    char t[32];
    const uint32_t at = v->go != 0xFFFFFFFFu && v->played > v->go ? v->played - v->go : 0;
    race_time(t, sizeof t, at, 1);
    float tx = xp;
    const float tw = m2_tw(MENU_UI, t, 30);
    tx = tx - tw / 2 < x0 ? x0 + tw / 2 : tx + tw / 2 > x1 ? x1 - tw / 2 : tx;
    m2_tx(tx, y - 38, MENU_UI, t, 30, 2, TC(MENU_WHITE));
    /* the driver's tree: the scrubber a slider, its value the time played as drawn; the end's time; the play mark,
     * checked while it plays (the triangle; standing it shows the two bars) */
    mt_push("bar", MT_SLIDER, NULL, IT_BAR, MT_IF(B.drag, MT_BUSY));
    mt_value(t);
    if (v->end_known && v->go != 0xFFFFFFFFu && last > v->go) {
        race_time(t, sizeof t, last - v->go, 0);
        m2_tx(x1 + 18, y, MENU_UI, t, 24, 0, TC(MENU_DIM));
        mt_node("end", MT_TEXT, NULL, 0, 0, t);
    }
    mt_pop();
    mt_node("play", MT_BUTTON, NULL, IT_PLAY, MT_IF(!B.stood, MT_CHECKED), NULL);
    /* paused: two bars at the track's start (the scrubber stands) */
    tone(IT_PLAY, x0 - 68, y - 24, x0 - 20, y + 24, a);
    m2_hit(IT_PLAY, x0 - 68, y - 24, x0 - 20, y + 24);
    if (B.stood) {
        const float px = x0 - 44;
        m2_rrect(px - 9, y - 13, px - 3, y + 13, 2, with_a(TC(MENU_WHITE), a));
        m2_rrect(px + 3, y - 13, px + 9, y + 13, 2, with_a(TC(MENU_WHITE), a));
    } else {
        const float px = x0 - 44, tri[3][2] = {{px - 8, y - 13}, {px + 12, y}, {px - 8, y + 13}};
        m2_poly(tri, 3, with_a(TC(MENU_WHITE), a));
    }
#undef AT
}

/* ---- the lobby page C over a watched race (menu_lobby.c; README.md "The lobby page C over a watched race") ---- */
static int s_column;                                       /* 0 none, 1 the column shows, 2 its Full view */
void mrb_column(int on) { s_column = on; }
int mrb_live(void) { return B.on && B.v.live; }
void mrb_ask_follow(uint32_t seat) { B.ask.follow = seat; }

static void draw_tower(float a)
{
    const mrb_view *v = &B.v;
    if (!v->spec_on || v->count == 0)
        return;
    const float x0 = 56, y0 = 70, rh = 38, w = 330;
    /* the first rows, and the racer followed in the last place when it is further down */
    int follow_row = -1;
    for (uint32_t i = 0; i < v->count; i++)
        if (v->rows[i].seat == v->follow)
            follow_row = (int)i;
    const int shown = (int)v->count < TOWER_ROWS ? (int)v->count : TOWER_ROWS;
    m2_group(0, 1, a);
    /* the driver's tree: the order a list, a racer's row by its seat from 1 (replay/order/7), its place its label's
     * number, its gap its value */
    mt_push("order", MT_LIST, NULL, 0, 0);
    mt_list((int)v->count, 0);
    if (v->race_laps) {
        char l[32];
        snprintf(l, sizeof l, "LAP %u/%u", v->lap ? v->lap : 1, v->race_laps);
        m2_tx(x0, y0 - 8, MENU_DISPLAY, l, 30, 0, TC(MENU_WHITE));
        mt_node("lap", MT_TEXT, NULL, 0, 0, l);
    }
    for (int k = 0; k < shown; k++) {
        const int i = follow_row >= shown && k == shown - 1 ? follow_row : k;
        const mrb_racer *r = &v->rows[i];
        const float y = y0 + 34 + rh * (k + 0.5f);
        const int on = i == follow_row;
        if (on)
            m2_plate(x0 - 8, y, w + 16, rh - 4, TC(MENU_ACCENT));
        else if (r->pickable && r->seat < 30)              /* a click follows this racer */
            tone(IT_ROW0 + r->seat, x0 - 8, y - rh / 2 + 2, x0 + w + 8, y + rh / 2 - 2, a);
        if (r->seat < 30 && (on || r->pickable))           /* (the followed racer's row too: a click there is the row's,
                                                            *  not the picture's pause) */
            m2_hit(IT_ROW0 + r->seat, x0 - 8, y - rh / 2, x0 + w + 8, y + rh / 2);
        const uint32_t tc = on ? TC(MENU_BLACK) : r->out ? TC(MENU_FAINT) : TC(MENU_WHITE);
        char p[8], g[24];
        snprintf(p, sizeof p, "%u", (unsigned)i + 1);
        m2_tx(x0 + 30, y, MENU_DISPLAY, p, 26, 1, tc);
        m2_rrect(x0 + 40, y - 11, x0 + 45, y + 11, 2, with_a((r->colour << 8) | 0xFFu, a));
        char name[20];
        snprintf(name, sizeof name, "%s", r->name);
        m2_tx(x0 + 56, y, MENU_UI, name, 26, 0, tc);
        gap_text(r, g, sizeof g);
        m2_tx(x0 + w, y, MENU_UI, g, 22, 1, on ? TC(MENU_BLACK) : r->gap_kind == 4 ? 0xFF4D4DFFu : TC(MENU_DIM));
        if (MT_ON) {
            mt_node_(mt_k("%u", (unsigned)r->seat + 1), MT_ROW, mt_k("%s %s", p, name),
                     r->seat < 30 && (on || r->pickable) ? IT_ROW0 + r->seat : 0,
                     MT_IF(on, MT_SELECTED) | MT_IF(r->out, MT_DISABLED), g[0] ? g : NULL);
            m2_tree_rect(x0 - 8, y - rh / 2, x0 + w + 8, y + rh / 2);
        }
    }
    mt_pop();
}

static void draw_card(float W, float a)
{
    const mrb_view *v = &B.v;
    if (!v->spec_on)
        return;
    const mrb_racer *r = NULL;
    uint32_t place = 0;
    for (uint32_t i = 0; i < v->count; i++)
        if (v->rows[i].seat == v->follow)
            r = &v->rows[i], place = i + 1;
    if (!r)
        return;
    /* Beside the lobby's column (README.md "Over a watched race") the card stands on its own black band, as the hint
     * row's, above that row (its band from y 1016: menu_online.c mo_hint_row at 1046) and under the vote's panel (to
     * 955), and ends before the chat's corner (ML_CHAT_X0, any aspect from 16:9 up): the machine and speed smaller, or
     * left out, when the name is long */
    const int col = s_column == 1;
    const float x = col ? 626 : 120, y = col ? 982 : 916;
    char p[16], s[64], name[20];
    snprintf(p, sizeof p, "%u", place);
    caps(name, sizeof name, r->name);
    /* (a racer named by its machine, a seat with no name (Piconet TV's names off): the machine once) */
    char mc[sizeof name];
    caps(mc, sizeof mc, v->machine);
    const int named_by_machine = name[0] && strncmp(name, mc, sizeof r->name - 1) == 0;
    if (named_by_machine)
        snprintf(s, sizeof s, "%d km/h", (int)(v->speed + 0.5f));
    else
        snprintf(s, sizeof s, "%s \xC2\xB7 %d km/h", v->machine, (int)(v->speed + 0.5f));
    const float nx = x + m2_tw(MENU_DISPLAY, p, 54) + 22, sx = nx + 18 + m2_tw(MENU_DISPLAY, name, 40) + 20;
    float ssz = 26;
    m2_group(0, 1, a);
    if (col) {
        const float room = ML_CHAT_X0(W) - 24 - sx, sw = m2_tw(MENU_UI, s, 26);
        ssz = sw <= room ? 26 : room >= sw * 18 / 26 ? 26 * room / sw : 0;
        const float end = ssz > 0 ? sx + m2_tw(MENU_UI, s, ssz) : sx - 20;
        m2_rrect(x - 20, y - 26, end + 20, y + 26, 26, with_a(0x000000E6u, a));
    }
    m2_tx(x, y, MENU_DISPLAY, p, 54, 0, TC(MENU_WHITE));
    m2_rrect(nx, y - 18, nx + 6, y + 18, 2, with_a((r->colour << 8) | 0xFFu, a));
    m2_tx(nx + 18, y - 6, MENU_DISPLAY, name, 40, 0, TC(MENU_WHITE));
    if (ssz > 0)
        m2_tx(sx, y - 4, MENU_UI, s, ssz, 0, TC(MENU_DIM));
    if (MT_ON) {   /* (the driver's tree: the racer followed, its place and name as drawn, its machine and speed) */
        mt_node_("card", MT_CARD, mt_k("%s %s", p, name), 0, 0, ssz > 0 ? s : NULL);
        m2_tree_rect(x - 20, y - 30, sx + (ssz > 0 ? m2_tw(MENU_UI, s, ssz) : 0) + 20, y + 30);
    }
}

/* the display face's words: capitals only (as the tabs' and the pause menu's) */
static void caps(char *out, size_t n, const char *s)
{
    size_t k = 0;
    for (; s[k] && k + 1 < n; k++)
        out[k] = s[k] >= 'a' && s[k] <= 'z' ? (char)(s[k] - 32) : s[k];
    out[k] = 0;
}

static void hint(float *x, unsigned action, const char *word, float a, int item)
{
    const float cap = menu_label_cap(MENU_UI, 24), gap = menu_button_glyph_gap(cap);
    const float kw = menu_button_glyph_width(action, cap), y = 1046, ww = m2_tw(MENU_UI, word, 24);
    if (item) {                                            /* a click does what the button does */
        tone(item, *x - 8, y - 20, *x + kw + gap + ww + 8, y + 20, a);
    }
    m2_hit(item ? item : IT_HINT_NONE, *x - 8, y - 20, *x + kw + gap + ww + 8, y + 20);   /* (no item: a click there is no pause) */
    /* the lobby's Leave (B held over its watch, menu_lobby.c): the accent's plate fills it from the left as it is held,
     * as the column's hint row's (menu_online.c mo_hint_row) */
    const float hold = action == MENU_BTN_BACK && s_column ? mo_leave_amount() : 0;
    if (action == MENU_BTN_BACK && s_column && !menu_gx_mask_pass) {   /* a hold: the ring round the key, as the hint row's */
        const float r = fminf(19, fmaxf(kw, cap * 1.3f) * 0.5f + 5);
        ml_ring(*x + kw / 2, y, r, 3.5f, 0, 1, with_a(hold > 0.001f ? TC(MENU_WHITE) : 0x3C413CFFu, a));
        ml_ring(*x + kw / 2, y, r, 3.5f, 0, hold, with_a(TC(MENU_ACCENT), a));
    }
    menu_button_glyph(action, *x, y, cap, a);
    m2_tx(*x + kw + gap, y, MENU_UI, word, 24, 0, TC(MENU_WHITE));
    if (MT_ON) {   /* (its key the button's; a hint with no click of its own stands for no region) */
        mt_node_(menu_hint_key(action), MT_BUTTON, word, item, MT_IF(hold > 0.001f, MT_BUSY), NULL);
        m2_tree_rect(*x - 8, y - 20, *x + kw + gap + ww + 8, y + 20);
    }
    *x += kw + gap + ww + 28;
}

/* a hint whose glyph is one or two keys' own pictures (keys the menu has no action for) */
static void hint_keys(float *x, const char *key1, const char *key2, const char *word, float a, int item, const char *tree_key)
{
    const float cap = menu_label_cap(MENU_UI, 24), gap = menu_button_glyph_gap(cap), y = 1046, ww = m2_tw(MENU_UI, word, 24);
    menu_glyph_look g1 = {.n = 1, .art = {key1}, .rgb = {0xFFFFFF}}, g2 = {.n = 1, .art = {key2}, .rgb = {0xFFFFFF}};
    const float w1 = menu_glyph_look_width(&g1, cap), w2 = key2 ? 4 + menu_glyph_look_width(&g2, cap) : 0, kw = w1 + w2;
    if (item) {
        tone(item, *x - 8, y - 20, *x + kw + gap + ww + 8, y + 20, a);
    }
    m2_hit(item ? item : IT_HINT_NONE, *x - 8, y - 20, *x + kw + gap + ww + 8, y + 20);   /* (no item: a click there is no pause) */
    menu_glyph_look_draw(&g1, *x, y, cap, a);
    if (key2)
        menu_glyph_look_draw(&g2, *x + w1 + 4, y, cap, a);
    m2_tx(*x + kw + gap, y, MENU_UI, word, 24, 0, TC(MENU_WHITE));
    if (MT_ON) {   /* (its key the keys' own names: space, comma_period, home_end) */
        mt_node_(tree_key, MT_BUTTON, word, item, 0, NULL);
        m2_tree_rect(*x - 8, y - 20, *x + kw + gap + ww + 8, y + 20);
    }
    *x += kw + gap + ww + 28;
}

static void draw_now(float aspect, uint32_t picture_width);
static void draw_hints(float x, float a);
void mrb_draw(float aspect, uint32_t picture_width)
{
    /* the driver's tree: the bar and its parts a root panel (replay/bar, replay/play, replay/order/7, replay/hints/a) */
    mt_push("replay", MT_PANEL, NULL, 0, MT_IF(B.v.live, MT_SELECTED));
    draw_now(aspect, picture_width);
    mt_pop();
}
static void draw_now(float aspect, uint32_t picture_width)
{
    if (!B.on || B.v.view == 2)
        return;
    const float W = m2_frame(aspect, picture_width);
    const float a = (opt_reduced() ? 1 : out3((float)((B.now - B.on_at) / T_IN))) *
                    (B.v.leaving && app_hud_opacity ? app_hud_opacity() : 1.0f);
    if (!B.v.live)
        draw_bar(W, a);
    if (B.v.view == 0) {
        if (s_column != 1)                                 /* (the lobby page's column has the order: menu_lobby.c) */
            draw_tower(a);
        draw_card(W, a);
        const mrb_view *v = &B.v;
        m2_group(0, 1, a);
        char course[64];
        caps(course, sizeof course, B.v.course);
        const float fx = opt_fps_clear(W);   /* the course clear of the frame rate's box when it shows (it stood over it) */
        if (course[0]) {
            m2_tx(fx < W - 56 ? fx : W - 56, 62, MENU_DISPLAY, course, 34, 1, TC(MENU_WHITE));
            mt_node("course", MT_TEXT, NULL, 0, 0, course);
        }
        if (v->spec_on && v->kind < 10) {
            const float kw = m2_tw(MENU_UI, s_kind[v->kind], 26);
            if (v->kinds & (v->kinds - 1)) {               /* (more than one kind allowed: a click takes the next) */
                tone(IT_CAMERA, W - 56 - kw - 12, 108 - 20, W - 56 + 12, 108 + 20, a);
                m2_hit(IT_CAMERA, W - 56 - kw - 12, 108 - 20, W - 56 + 12, 108 + 20);
            }
            m2_tx(W - 56, 108, MENU_UI, s_kind[v->kind], 26, 1, TC(B.hover == IT_CAMERA ? MENU_WHITE : MENU_DIM));
            if (MT_ON) {   /* (the camera's name; a click takes the next where the course allows more than one) */
                mt_node_("camera", MT_BUTTON, NULL, (v->kinds & (v->kinds - 1)) ? IT_CAMERA : 0, 0, s_kind[v->kind]);
                m2_tree_rect(W - 56 - kw - 12, 108 - 20, W - 56 + 12, 108 + 20);
            }
        }
    }
    m2_group(0, 1, a);
    float x = 120;
    /* the control line whole, under the bar's region (to 1024) to the picture's foot: passive (a click between or on
     * the words is no pause); the hints that act are drawn after it and take their own clicks */
    m2_hit(IT_HINT_NONE, 0, 1024, W, 1080);
    if ((B.v.live && s_column == 1) || menu_tv)
        return;   /* (the lobby page's column draws its own: menu_lobby.c; Piconet TV: no control line, nobody at the pad) */
    /* (the control line's passive region is its list's; its hints after it, their own) */
    mt_push("hints", MT_LIST, NULL, IT_HINT_NONE, 0);
    draw_hints(x, a);
    mt_pop();
}
static void draw_hints(float x, float a)
{
    if (B.v.live) {   /* a racer who watches: the racer, the camera, the leader, the battle, the view; never scrub */
        hint(&x, MENU_BTN_LEFT | MENU_BTN_RIGHT, "Racer", a, B.v.view == 0 ? IT_HINT_RACER : 0);
        hint(&x, MENU_BTN_UP | MENU_BTN_DOWN, "Camera", a, B.v.view == 0 ? IT_HINT_CAMERA : 0);
        hint(&x, MENU_BTN_X, s_column == 2 ? "Lobby" : "Leader", a, 0);   /* (a lobby's Full view: X the column back) */
        hint(&x, MENU_BTN_Y, "Battle", a, 0);
        hint(&x, MENU_BTN_Z, "View", a, 0);
        if (s_column == 2)                                 /* (a lobby's Full view: B held leaves the lobby) */
            hint(&x, MENU_BTN_BACK, "Leave", a, 0);
        return;
    }
    if (menu_glyphs_keyboard()) {   /* the keyboard's own keys (app/app_replays.c app_replays_key) */
        hint_keys(&x, "kenney/keyboard_space", NULL, B.stood ? "Play" : "Pause", a, IT_HINT_PLAY, "space");
        hint(&x, MENU_BTN_LEFT | MENU_BTN_RIGHT, "5 seconds", a, 0);
        hint_keys(&x, "kenney/keyboard_comma", "kenney/keyboard_period", "Frame", a, 0, "comma_period");
        hint(&x, MENU_BTN_CLEFT | MENU_BTN_CRIGHT, "Racer", a, B.v.view == 0 ? IT_HINT_RACER : 0);
        hint(&x, MENU_BTN_UP | MENU_BTN_DOWN, "Camera", a, B.v.view == 0 ? IT_HINT_CAMERA : 0);
        hint_keys(&x, "kenney/keyboard_home", "kenney/keyboard_end", "Start, end", a, 0, "home_end");
        hint_keys(&x, "kenney/keyboard_m", NULL, "Music", a, IT_HINT_MUSIC, "m");   /* (the M key: everywhere, app_menu.c) */
        hint(&x, MENU_BTN_BACK, "Back", a, IT_HINT_BACK);
        return;
    }
    hint(&x, MENU_BTN_OK, B.stood ? "Play" : "Pause", a, IT_HINT_PLAY);
    x += menu_button_glyph(MENU_GLYPH_STICK, x, 1046, menu_label_cap(MENU_UI, 24), a) + 6;   /* (the stick, then L and R: one hint) */
    hint(&x, MENU_BTN_L | MENU_BTN_R, "Scrub", a, 0);
    hint(&x, MENU_BTN_LEFT | MENU_BTN_RIGHT, "Racer", a, B.v.view == 0 ? IT_HINT_RACER : 0);
    hint(&x, MENU_BTN_UP | MENU_BTN_DOWN, "Camera", a, B.v.view == 0 ? IT_HINT_CAMERA : 0);
    hint(&x, MENU_BTN_X, "Leader", a, 0);
    hint(&x, MENU_BTN_Y, "Battle", a, 0);
    hint(&x, MENU_BTN_Z, "View", a, 0);
    hint(&x, MENU_BTN_START, "Music", a, IT_HINT_MUSIC);   /* (START: Music On / Off, app/app_replays.c) */
    hint(&x, MENU_BTN_BACK, "Back", a, IT_HINT_BACK);
}
