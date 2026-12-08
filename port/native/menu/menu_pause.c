/* menu_pause.c: our pause menu over a standing race (menu_pause.h; README.md "The pause menu"). Over a race of the
 * lobby (mpz_view.live) the race does not stand: two rows, CONTINUE and LEAVE RACE, the same look, no timeline.
 *
 * Direction D (Theme.axaml): the race is the picture and stays whole (owner 2026-11-15: no veil, no shades): the words
 * get the main page's dark backing hugging each glyph (menu.c menu_overlay draws this twice, the first time as the
 * backing's mask: menu_gx_halo_begin/end, MT.halo), the timeline's track none. The four choices stand on the left as the main
 * page's rows do: the chosen one black and whole on the green leaning plate, the others pure white and smaller; the
 * plate glides between them (120 ms, EaseOut). The rewind's timeline runs along the bottom: a track of the reach (white
 * at 28%), the race up to the moment shown in the green, the moment a white knob with its race time over it, the save a
 * gold mark (gold is D's mark only). On REWIND the track grows from 6 to 12 and the knob from 14 to 20 (120 ms): the
 * row and the bar are one piece. The pieces open from the left (200 ms) and shut the same way (150 ms); none moves with
 * reduced motion. After CONTINUE the core's second of countdown stands as a figure in the middle (3, 2, 1).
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
#include "menu_pause.h"
#include "menu_ctl.h"
#include "menu_tree.h"

/* the pointer's items (0x4800.., clear of the pages' 0x100.., the Garage's 0x2000.., Options' 0x3000.., the question's
 * 0x4000..): the rows, the bar, the hints, and OFF for anywhere else while open */
enum { IT_ROW0 = 0x4800, IT_BAR = 0x4810, IT_HINT_A, IT_HINT_START,
       IT_DRIVE_BAR = 0x48F0, IT_DRIVE_RESUME, IT_DRIVE_BACK, IT_DRIVE_ON, IT_OFF = 0x48FF };
/* the rows (menu_pause.h MPZ_ROW_*): their ids; a race of the lobby shows three of them (s_live_rows), QUIT as LEAVE RACE.
 * MUSIC is a switch (Music On / Off, the setting everywhere: app/app_music.h): A flips it, Left Off, Right On, and the
 * menu stays */
enum { ROW_CONTINUE = MPZ_ROW_CONTINUE, ROW_RETRY = MPZ_ROW_RETRY, ROW_REWIND = MPZ_ROW_REWIND, ROW_MUSIC = MPZ_ROW_MUSIC,
       ROW_QUIT = MPZ_ROW_QUIT, ROWS };
static const char *const s_words[ROWS] = {"CONTINUE", "RETRY", "REWIND", "MUSIC", "QUIT"};
static const int s_live_rows[3] = {ROW_CONTINUE, ROW_MUSIC, ROW_QUIT};   /* (a race of the lobby: mpz_view.live) */

#define T_OPEN 0.200f       /* Standard */
#define T_SHUT 0.150f
#define T_SLIDE 0.120f      /* Quick: the plate's glide, the bar's growth */
#define IDLE 0.80f          /* a row not chosen, its size against the chosen one's */
#define GOLD 0xFFC21AFFu    /* D's gold: the save's mark */
#define STEPS_A_SECOND 60.0
/* the C-stick timeline's right end, the drive's and Practice's: short of the course map's spot, kept for the map in every
 * race view (app/app_minimap.inc Place: at any picture wider than 1.15 to 1 its square is x W - 329 .. W - 81, y 643 ..
 * 891 in 1080ths), so neither the bar, its knob's time nor the present's time ever runs under the map */
#define DRIVE_BAR_X1(W) ((W) - 360)

static struct {
    int open;
    double opened_at, closed_at, now;
    int chosen, from;       /* the plate's glide: from row `from` at from_y ... (places shown: row_id names them) */
    float from_y;
    double slid_at;
    double rewind_at;       /* REWIND took or left the focus (the bar's growth) */
    int rewind_on;
    double pos;             /* the moment asked for (steps, fractional: slow scrubs move by parts of a step) */
    uint32_t held;
    double dir_since;       /* LEFT or RIGHT held on REWIND since */
    int click;
    uint32_t click_btn;
    int hover_ask;
    int drag;               /* the bar held by the pointer */
    float drag_x;
    int drag_moved;
    float bar_x0, bar_x1;   /* the bar's ends at the last drawing (EFB pixels) */
    float row_y[ROWS];      /* the rows' middles (1080ths) */
    mpz_view v;
    int v_ok;
    double count_at;        /* the countdown's figure last changed */
    mui_repeat rep;         /* Up/Down held: the rows go on (menu_ui.h, the menu's one repeat) */
    double refused_at;      /* A on a RETRY that cannot be taken (mpz_view.retry_off): its line shown brighter since */
    uint32_t figure;
    int keep;               /* kept up after QUIT (mpz_keep): drawn, nothing taken, until mpz_close */
} P = {.closed_at = -1e9, .click = -1, .hover_ask = -1, .refused_at = -1e9};   /* (never opened: no closing fade, whatever the clock reads) */

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)  /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d) */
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
static uint32_t mix(uint32_t a, uint32_t b, float t)
{
    uint32_t o = 0;
    for (int s = 0; s < 32; s += 8) {
        const float x = (float)((a >> s) & 0xFF), y = (float)((b >> s) & 0xFF);
        o |= (uint32_t)(x + (y - x) * t + 0.5f) << s;
    }
    return o;
}
static uint32_t alpha(uint32_t rgba, float a) { return (rgba & 0xFFFFFF00u) | (uint32_t)((float)(rgba & 0xFF) * clamp01(a) + 0.5f); }

/* the rows shown: five, or a race of the lobby's three; the row shown at place i, its id; its word */
static int rows(void) { return P.v_ok && P.v.live ? 3 : ROWS; }
static int row_id(int i) { return P.v_ok && P.v.live ? s_live_rows[i >= 0 && i < 3 ? i : 0] : i; }
static int row_at(int id)
{
    for (int i = 0; i < rows(); i++)
        if (row_id(i) == id)
            return i;
    return -1;
}
static const char *word(int i) { return P.v_ok && P.v.live && row_id(i) == ROW_QUIT ? "LEAVE RACE" : s_words[row_id(i)]; }
/* MUSIC's value as drawn (the standard On / Off) */
static const char *music_word(void) { return P.v.music ? "On" : "Off"; }

static int retry_off(void) { return P.v_ok && !P.v.live && P.v.retry_off && P.v.retry_off[0]; }
static float slide_now(double now) { return opt_reduced() ? 1.0f : ease((float)((now - P.slid_at) / T_SLIDE)); }
static float plate_y(double now) { return P.from_y + (P.row_y[P.chosen] - P.from_y) * slide_now(now); }
static void choose(int k, double now)
{
    if (k == P.chosen || k < 0 || k >= rows())
        return;
    P.from_y = plate_y(now);
    P.from = P.chosen, P.chosen = k, P.slid_at = now;
    fprintf(stderr, "menu: pause: %s chosen\n", word(k));
}
/* the bar's growth on REWIND: 0 .. 1 */
static float rewind_amount(double now)
{
    const float t = opt_reduced() ? 1.0f : ease((float)((now - P.rewind_at) / T_SLIDE));
    return P.rewind_on ? t : 1 - t;
}

void mpz_open(double now, const mpz_view *v, uint32_t held)
{
    P.open = 1, P.opened_at = P.now = now, P.closed_at = -1e9;
    P.chosen = P.from = ROW_CONTINUE, P.slid_at = -1e9;
    P.from_y = P.row_y[0];
    P.rewind_on = 0, P.rewind_at = -1e9;
    P.pos = v ? v->shown : 0;
    P.held = held, P.dir_since = -1;
    memset(&P.rep, 0, sizeof P.rep);                       /* (a direction held as it opens repeats only once pressed again) */
    P.click = -1, P.hover_ask = -1, P.drag = 0;
    if (v)
        P.v = *v, P.v_ok = 1;
    if (v && v->live)   /* (a race of the lobby has no rewind: no step or reach to say) */
        fprintf(stderr, "menu: pause: open over a race of the lobby (no rewind: it goes on)\n");
    else
        fprintf(stderr, "menu: pause: open at step %u (the reach %u to %u)\n", v ? v->shown : 0, v ? v->first : 0, v ? v->front : 0);
}
void mpz_close(double now)
{
    if (P.open)
        P.closed_at = now;
    P.open = 0, P.drag = 0, P.click = -1, P.keep = 0;
}
__attribute__((weak)) float app_hud_opacity(void);   /* (app/app_hud.h: the game's HUD's opacity; none: whole) */
/* QUIT taken and the way back is a scene load (app_pause.c, app/app_direct.c "The way back as a scene load"): the menu
 * stays up as QUIT left it (that row chosen, whole), taking nothing, while the race stands for the demo behind it; the way
 * out then takes it with the race's HUD (drawn at the HUD's opacity, the scene load's hud word, over its first 0.25 s) and
 * mpz_close ends it */
void mpz_keep(double now)
{
    if (!P.open)
        P.open = 1, P.opened_at = now - 1.0, P.closed_at = -1e9;
    P.keep = 1, P.drag = 0, P.click = -1, P.hover_ask = -1;
}
int mpz_open_now(void) { return P.open; }
double mpz_now(void) { return P.now; }

static float appear(double now)
{
    if (P.open)
        return opt_reduced() ? 1.0f : ease((float)((now - P.opened_at) / T_OPEN));
    if (opt_reduced())
        return 0;
    const float t = (float)((now - P.closed_at) / T_SHUT);
    return t >= 1 ? 0 : 1 - ease(t);
}
int mpz_shown(double now) { return appear(now) > 0.002f || (P.v_ok && P.v.figure > 0); }

static void set_pos(double x)
{
    const double lo = P.v.first, hi = P.v.front;
    P.pos = x < lo ? lo : x > hi ? hi : x;
}
/* LEFT or RIGHT held on REWIND, for `held_s`: steps a frame. A press moves one step; held, from the race's own speed
 * (a quarter second in) to eight times it over the next second: a frame step, then a scrub (the stick's curve, practice.h) */
static double scrub_speed(double held_s)
{
    if (held_s < 0.25)
        return 0;
    const double u = held_s - 0.25 > 1.0 ? 1.0 : held_s - 0.25;
    return pow(8.0, u);
}

int mpz_update(double now, uint32_t held, const mpz_view *v, double *seek)
{
    *seek = -1;
    P.now = now;
    if (v) {
        if (v->figure != P.figure)
            P.figure = v->figure, P.count_at = now;
        P.v = *v, P.v_ok = 1;
    }
    const uint32_t pressed = held & ~P.held;
    P.held = held;
    const uint32_t rep = mui_repeat_update(&P.rep, held, pressed, now) & (MENU_BTN_UP | MENU_BTN_DOWN);
    if (!P.open)
        return MPZ_NONE;
    if (P.keep) {   /* (kept up after QUIT: nothing taken) */
        P.click = -1, P.hover_ask = -1, P.drag = 0;
        return MPZ_NONE;
    }
    const double was = P.pos;
    const int hv = P.hover_ask;
    P.hover_ask = -1;
    const int live = P.v_ok && P.v.live, nrows = rows();
    if (hv >= IT_ROW0 && hv < IT_ROW0 + nrows)
        choose(hv - IT_ROW0, now);
    const int click = P.click;
    const uint32_t btn = P.click_btn;
    P.click = -1;
    int act = -1;                                          /* (a row's id) */
    if (click >= 0 && btn == MENU_BTN_OK) {
        if (click >= IT_ROW0 && click < IT_ROW0 + nrows)
            choose(click - IT_ROW0, now), act = row_id(click - IT_ROW0);
        else if (click == IT_BAR && !live)
            P.drag = 1, P.drag_moved = 0, choose(row_at(ROW_REWIND), now);
        else if (click == IT_HINT_A)
            act = row_id(P.chosen);
        else if (click == IT_HINT_START)
            act = ROW_CONTINUE;
    }
    if (pressed & (MENU_BTN_START | MENU_BTN_BACK))
        act = ROW_CONTINUE;                                /* Start or B: back to the race, as the game's pause */
    else if (act < 0 && (pressed & MENU_BTN_OK))
        act = row_id(P.chosen);
    else if ((pressed | rep) & MENU_BTN_UP)
        choose(P.chosen > 0 ? P.chosen - 1 : 0, now);
    else if ((pressed | rep) & MENU_BTN_DOWN)
        choose(P.chosen < nrows - 1 ? P.chosen + 1 : nrows - 1, now);
    /* MUSIC (a switch, as Options' On / Off rows: A flips it, Left Off, Right On): answered, the menu stays up */
    if (row_id(P.chosen) == ROW_MUSIC && act < 0) {
        if ((pressed & MENU_BTN_LEFT) && P.v.music)
            act = ROW_MUSIC;
        else if ((pressed & MENU_BTN_RIGHT) && !P.v.music)
            act = ROW_MUSIC;
    }
    if (act == ROW_MUSIC) {
        fprintf(stderr, "menu: pause: MUSIC %s asked\n", P.v.music ? "Off" : "On");
        return P.v.music ? MPZ_MUSIC_OFF : MPZ_MUSIC_ON;
    }
    if (live) {                                            /* (no timeline: the race goes on beneath) */
        if (act < 0)
            return MPZ_NONE;
        fprintf(stderr, "menu: pause: %s (a race of the lobby: it went on)\n", act == ROW_QUIT ? "LEAVE RACE" : s_words[act]);
        mpz_close(now);
        return act == ROW_CONTINUE ? MPZ_CONTINUE : MPZ_QUIT;
    }
    /* REWIND: left and right scrub; L and R jump five seconds on any row */
    const int on_rewind = row_id(P.chosen) == ROW_REWIND;
    if (on_rewind != P.rewind_on)
        P.rewind_on = on_rewind, P.rewind_at = now;
    const uint32_t dir = held & (MENU_BTN_LEFT | MENU_BTN_RIGHT);
    if (on_rewind && dir && dir != (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {
        const double sign = dir == MENU_BTN_LEFT ? -1 : 1;
        if (pressed & dir)
            P.dir_since = now, set_pos(floor(P.pos + 0.5) + sign);
        else if (P.dir_since >= 0)
            set_pos(P.pos + sign * scrub_speed(now - P.dir_since));
    } else
        P.dir_since = -1;
    if (pressed & MENU_BTN_L)
        set_pos(P.pos - 5 * STEPS_A_SECOND);
    if (pressed & MENU_BTN_R)
        set_pos(P.pos + 5 * STEPS_A_SECOND);
    if (P.pos != was || P.drag_moved) {
        *seek = floor(P.pos + 0.5);
        P.drag_moved = 0;
    }
    if (act == ROW_REWIND)                                 /* A on REWIND: the race goes on from the moment shown */
        act = ROW_CONTINUE;
    if (act == ROW_RETRY && retry_off()) {                 /* (it cannot be taken: the menu stays, its line says why) */
        fprintf(stderr, "menu: pause: RETRY refused at step %u: %s\n", P.v.shown, P.v.retry_off);
        P.refused_at = now;
        act = -1;
    }
    if (act < 0)
        return MPZ_NONE;
    fprintf(stderr, "menu: pause: %s at step %u\n", s_words[act], P.v.shown);
    mpz_close(now);
    return act == ROW_CONTINUE ? MPZ_CONTINUE : act == ROW_RETRY ? MPZ_RETRY : MPZ_QUIT;
}

void mpz_set_pos(double step)
{
    set_pos(step);
    P.drag_moved = 1;
}
void mpz_choose_row(int row) { choose(row_at(row), P.now); }

int mpz_owns(int item) { return item >= IT_ROW0 && item <= IT_OFF; }
int mpz_focusable(int item) { return item >= IT_ROW0 && item < IT_ROW0 + rows(); }
void mpz_hover(int item)
{
    if (P.open && mpz_focusable(item))
        P.hover_ask = item;
}
void mpz_click(int item, uint32_t button)
{
    if (P.open && mpz_owns(item))
        P.click = item, P.click_btn = button;
}
int mpz_pointer_at(float x, float y, int valid, int *look)
{
    *look = 0;
    if (!P.open || !valid)
        return -1;
    if (P.drag) {
        *look = MENU_LOOK_SCRUBBING;                       /* a timeline (menu.h enum menu_look) */
        return IT_BAR;
    }
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (id == IT_BAR) {
        *look = MENU_LOOK_SCRUB;                           /* a press starts the drag (app_menu.c) */
        return id;
    }
    if (mpz_owns(id) && id != IT_OFF) {
        *look = 1;
        return id;
    }
    return -1;
}
void mpz_pointer(float x, float y, int valid, int held)
{
    (void)y;
    if (!P.drag)
        return;
    if (!(held & 1) || !valid) {
        P.drag = 0;
        return;
    }
    const float span = P.bar_x1 - P.bar_x0;
    if (!(span > 1))
        return;
    const double f = clamp01((x - P.bar_x0) / span);
    const double at = floor(P.v.first + f * (double)(P.v.front - P.v.first) + 0.5);
    if (at != P.pos || !P.drag_moved) {
        set_pos(at);
        P.drag_moved = 1;
    }
}

/* the race clock as the HUD writes it: 1'45"300 */
static void race_time(char *out, size_t n, float s)
{
    if (s < 0)
        s = 0;
    const unsigned ms = (unsigned)(s * 1000.0f + 0.5f);
    snprintf(out, n, "%u'%02u\"%03u", ms / 60000u, ms / 1000u % 60u, ms % 1000u);
}

static void hint(float *x, unsigned action, const char *word, int item, float a)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
    const float h = 52, y = 1030, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float x0 = *x - (kw + gap + ww);
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, alpha(TC(MENU_WHITE), a));
    m2_hit(item, x0 - 6, y - h / 2 - 6, x0 + kw + gap + ww + 6, y + h / 2 + 6);
    mt_node(menu_hint_key(action), MT_BUTTON, word, item, 0, NULL);
    *x = x0 - 34;
}

/* The figure, one look wherever it counts (the coordinator, 2026-11-19: "OBVIOUS"): the resume's countdown after
 * CONTINUE and the drive's rewind's resume (3, 2, 1; the drive's load's hand-back had them and GO until 2026-11-20). In the middle, pure white in the display face, landing from a little larger over 0.2 s at full strength
 * from its first frame (it was 35% then), and drawn in the halo's mask pass as well as the picture's, so the dark backing
 * hugs it as it hugs the pages' words: readable over any picture (Cosmo Terminal's lights, Mute City's). age: seconds
 * since it changed */
static void draw_figure(float W, uint32_t figure, double age)
{
    if (figure == 0 || figure > 9)
        return;
    const float t = opt_reduced() ? 1.0f : ease((float)(age / 0.20));
    char f[4];
    snprintf(f, sizeof f, "%u", figure);
    m2_group(0, 1, 1);
    m2_tx(W / 2, 470, MENU_DISPLAY, f, 230 * (1.25f - 0.25f * t), 2, TC(MENU_WHITE));
    if (MT_ON) {
        mt_node_("countdown", MT_TEXT, NULL, 0, 0, f);
        m2_tree_rect(W / 2 - 120, 470 - 140, W / 2 + 120, 470 + 140);
    }
}
/* the resume's countdown: the core's figure (3, 2, 1) */
static void draw_countdown(double now, float W)
{
    if (P.v_ok)
        draw_figure(W, P.v.figure, now - P.count_at);
}

/* the rewind's timeline from bx0 to bx1 on the line by: the reach, the race up to the moment shown (pos), the moment with
 * its race time over it, the save; g: REWIND's growth (0..1); hit: the bar takes the pointer (the pause menu's);
 * tree_hit: the pointer's region its node in the driver's tree stands for (0 none) */
static void draw_timeline(const mpz_view *v, double pos, float bx0, float bx1, float by, float g, int hit, int tree_hit)
{
    const float th = 6 + 6 * g, kr = 14 + 6 * g;
    const uint32_t first = v->first, front = v->front > v->first ? v->front : v->first + 1;
    const float f = clamp01((float)((pos - first) / (double)(front - first)));
    const float kx = bx0 + (bx1 - bx0) * f;
    if (!menu_gx_mask_pass) {   /* (the track as it is: no backing under it, only under the words) */
        m2_rrect(bx0, by - th / 2, bx1, by + th / 2, th / 2, alpha(0xFFFFFFFFu, 0.28f));
        if (kx > bx0 + 1)
            m2_rrect(bx0, by - th / 2, kx, by + th / 2, th / 2, TC(MENU_ACCENT));
        if (v->save_on) {
            const float sx = bx0 + (bx1 - bx0) * clamp01(v->save_along);
            m2_line(sx - 3, by - 16 - th / 2, sx + 3, by + 16 + th / 2, 4, GOLD);   /* (a leaning mark, as D's plates lean) */
        }
        m2_disc(kx, by, kr + 3, alpha(0x000000FFu, 0.55f));
        m2_disc(kx, by, kr, TC(MENU_WHITE));
    }
    if (hit) {
        m2_hit(IT_BAR, bx0 - 12, by - 34, bx1 + 12, by + 34);
        P.bar_x0 = m2_x_efb(bx0), P.bar_x1 = m2_x_efb(bx1);
    }
    char t[32];
    const float shown_s = v->shown_s + (float)((pos - v->shown) / STEPS_A_SECOND);
    race_time(t, sizeof t, shown_s);
    float tx = kx, tw = m2_tw(MENU_UI, t, 38) / 2;
    tx = tx < bx0 + tw ? bx0 + tw : tx > bx1 - tw ? bx1 - tw : tx;
    m2_tx(tx, by - 50 - 4 * g, MENU_UI, t, 38, 2, TC(MENU_WHITE));
    /* the driver's tree: the timeline a slider, its value the moment's time as drawn; the save's mark, the two ends */
    if (MT_ON) {
        mt_push_("timeline", MT_SLIDER, NULL, tree_hit, 0);
        m2_tree_rect(bx0 - 12, by - 34, bx1 + 12, by + 34);
    }
    mt_value(t);
    if (MT_ON && v->save_on) {
        const float sx = bx0 + (bx1 - bx0) * clamp01(v->save_along);
        mt_node_("save", MT_PIP, NULL, 0, MT_CHECKED, NULL);
        m2_tree_rect(sx - 6, by - 16 - th / 2, sx + 6, by + 16 + th / 2);
    }
    /* the present's time at the bar's end, the reach's at its start, both quieter (smaller; pure white, the house's text) */
    race_time(t, sizeof t, shown_s + (float)((front - pos) / STEPS_A_SECOND));
    m2_tx(bx1, by + 42, MENU_UI, t, 28, 1, TC(MENU_WHITE));
    mt_node("front", MT_TEXT, NULL, 0, 0, t);
    race_time(t, sizeof t, shown_s - (float)((pos - first) / STEPS_A_SECOND));
    m2_tx(bx0, by + 42, MENU_UI, t, 28, 0, TC(MENU_WHITE));
    mt_node("first", MT_TEXT, NULL, 0, 0, t);
    mt_pop();
}

static void draw_now(double now, float aspect, uint32_t picture_width);
void mpz_draw(double now, float aspect, uint32_t picture_width)
{
    /* the driver's tree: the pause menu a root dialog (its rows by their enum names: pause/continue ... pause/quit) */
    mt_push("pause", MT_DIALOG, NULL, 0, MT_IF(P.open, MT_OPEN));
    draw_now(now, aspect, picture_width);
    mt_pop();
}
static void draw_now(double now, float aspect, uint32_t picture_width)
{
    P.now = now;
    static int hidden = -1;   /* tests: APP_PAUSE_HIDDEN=1, nothing drawn (a rewound moment's picture against a straight one's) */
    if (hidden < 0)
        hidden = getenv("APP_PAUSE_HIDDEN") != NULL;
    if (hidden)
        return;
    /* kept up through a way out (QUIT, RETRY: mpz_keep) it goes with the old world as the race's HUD does: its appear times the
     * HUD's opacity (the scene load's word, app/app_hud.h; the host's overlay is never under the scene load's hold): its
     * alpha only, k is its rows' scale too (times the opacity they shrank: walk mb's RETRY against fbbdfea's, render1-vk144) */
    const float k = appear(now), fade = P.keep && app_hud_opacity ? app_hud_opacity() : 1.0f;
    const float W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    if (!P.open)
        draw_countdown(now, W);                            /* (the resume's figure, from the closing's first frame) */
    if (!(k * fade > 0.002f))
        return;
    const float a = clamp01(k * 1.5f) * fade;
    /* the rows, from the left */
    const float x0 = 360, cs = 66, ph = 88, gap = 100, top = 330;   /* (right of the face board: the racers' portraits down the left) */
    const int nrows = rows(), live = P.v_ok && P.v.live;
    float widest = 0;
    const float vs = 0.6f;                                 /* (MUSIC's value: the UI face at this share of its row's size) */
    for (int i = 0; i < nrows; i++) {
        const float w = m2_tw(MENU_DISPLAY, word(i), cs) + (row_id(i) == ROW_MUSIC ? 22 + m2_tw(MENU_UI, "Off", cs * vs) : 0);
        widest = w > widest ? w : widest;
        P.row_y[i] = top + gap * (float)i;
    }
    const float pw = widest + 2 * 40;
    m2_group(x0 - 60, k, a);
    const float s = slide_now(now);
    m2_plate(x0 - 40, plate_y(now), pw, ph, TC(MENU_ACCENT));
    for (int i = 0; i < nrows; i++) {
        const float amt = i == P.chosen ? s : i == P.from && P.from != P.chosen ? 1 - s : 0;
        const int id = row_id(i);
        const uint32_t white = id == ROW_RETRY && !live && retry_off() ? TC(MENU_DIM) : TC(MENU_WHITE);
        const uint32_t ink = mix(white, TC(MENU_BLACK), amt);
        const float size = cs * (IDLE + (1 - IDLE) * amt);
        m2_tx(x0, P.row_y[i], MENU_DISPLAY, word(i), size, 0, ink);
        if (id == ROW_MUSIC)                               /* its value after the word, as the STATS line's */
            m2_tx(x0 + m2_tw(MENU_DISPLAY, word(i), size) + 22 * size / cs, P.row_y[i], MENU_UI, music_word(), size * vs, 0, ink);
        m2_hit(IT_ROW0 + i, x0 - 48, P.row_y[i] - gap / 2, x0 - 40 + pw + 12, P.row_y[i] + gap / 2);
        /* (a row's key its enum name: a lobby race's LEAVE RACE is QUIT's, MPZ_QUIT; MUSIC a switch, its value On / Off) */
        static const char *const keys[ROWS] = {"continue", "retry", "rewind", "music", "quit"};
        mt_node(keys[id], id == ROW_MUSIC ? MT_SWITCH : MT_ROW, word(i), IT_ROW0 + i,
                MT_IF(i == P.chosen, MT_FOCUSED) | MT_IF(id == ROW_RETRY && !live && retry_off(), MT_DISABLED) |
                    MT_IF(id == ROW_MUSIC && P.v.music, MT_CHECKED),
                id == ROW_MUSIC ? music_word() : NULL);
    }
    /* a RETRY that cannot be taken: why, under the rows while it has the focus (brighter for a second after an A) */
    if (!live && retry_off() && row_id(P.chosen) == ROW_RETRY) {
        const float lit = now - P.refused_at < 1.0 ? 1.0f : 0.0f;
        m2_tx(x0, top + gap * (float)nrows - 20, MENU_UI, P.v.retry_off, 32, 0, mix(TC(MENU_DIM), TC(MENU_WHITE), lit));
        if (MT_ON) {
            mt_node_("retry_off", MT_TEXT, P.v.retry_off, 0, 0, NULL);
            m2_tree_rect(x0, top + gap * (float)nrows - 40, x0 + m2_tw(MENU_UI, P.v.retry_off, 32), top + gap * (float)nrows);
        }
    }
    /* the pad that dropped (app_pause.c): its port's chip and silhouette under the rows, dimmed with an unplugged-cable
     * glyph while it is missing, lit again when it is back */
    if (!live && P.v_ok && P.v.pad_shown) {
        const float py = top + gap * (float)nrows + (retry_off() ? 70 : 30), sw = 150, sh = 96;
        char pw_word[16];
        snprintf(pw_word, sizeof pw_word, "PORT %d", P.v.pad_port + 1);
        const float cw = m2_tw(MENU_DISPLAY, pw_word, 28) + 26;
        m2_plate(x0 - 40, py, cw, 38, P.v.pad_out ? alpha(0xFFFFFFFFu, 0.16f) : TC(MENU_WHITE));
        m2_tx(x0 - 27, py, MENU_DISPLAY, pw_word, 28, 0, P.v.pad_out ? TC(MENU_WHITE) : TC(MENU_BLACK));
        if (MT_ON) {   /* (the pad that dropped: out, dim) */
            mt_node_("pad", MT_IMAGE, pw_word, 0, MT_IF(P.v.pad_out, MT_DISABLED), NULL);
            m2_tree_rect(x0 - 40, py - sh / 2, x0 - 40 + cw + 30 + sw + 60, py + sh / 2);
        }
        if (!menu_gx_mask_pass) {
            const float sx = x0 - 40 + cw + 30 + sw / 2;
            mctl_silhouette(P.v.pad_kind, sx, py, sw, sh, P.v.pad_out ? alpha(0xFFFFFFFFu, 0.32f * a) : alpha(TC(MENU_ACCENT), a));
            if (P.v.pad_out)
                mctl_glyph_unplugged(sx + sw / 2 + 60, py, 76, alpha(TC(MENU_WHITE), a));
        }
    }
    /* the race's stat pack over the rows: a plain value, as the main page's Stats says it */
    if (P.v.stats && P.v.stats[0]) {
        const float sy = top - 104;
        m2_tx(x0, sy, MENU_DISPLAY, "STATS", 30, 0, TC(MENU_WHITE));
        m2_tx(x0 + m2_tw(MENU_DISPLAY, "STATS", 30) + 18, sy, MENU_UI, P.v.stats, 32, 0, TC(MENU_WHITE));
        if (MT_ON) {
            mt_node_("stats", MT_TEXT, "STATS", 0, 0, P.v.stats);
            m2_tree_rect(x0, sy - 20, x0 + m2_tw(MENU_DISPLAY, "STATS", 30) + 18 + m2_tw(MENU_UI, P.v.stats, 32), sy + 20);
        }
    }
    m2_group(0, 1, a);
    if (live) {                                            /* a race of the lobby: no timeline, the control line only */
        float hx = W - 52;
        mt_push("hints", MT_LIST, NULL, 0, 0);
        hint(&hx, MENU_BTN_START, "Continue", IT_HINT_START, a);
        hint(&hx, MENU_BTN_OK, "Choose", IT_HINT_A, a);
        mt_pop();
        return;
    }
    /* the timeline: the reach, the race up to the moment shown, the moment, the save */
    draw_timeline(&P.v, P.pos, x0, W - 150, 900, rewind_amount(now), 1, IT_BAR);
    /* the control line */
    float hx = W - 52;
    mt_push("hints", MT_LIST, NULL, 0, 0);
    hint(&hx, MENU_BTN_START, "Continue", IT_HINT_START, a);
    hint(&hx, MENU_BTN_OK, "Choose", IT_HINT_A, a);
    hint(&hx, MENU_BTN_L | MENU_BTN_R, "5 s", IT_OFF, a);   /* (L and R jump on every row: mpz_update) */
    mt_pop();
}

/* The drive's rewind (menu.c overlay_frame, the demo driven; README.md "Rewinding the drive"): Practice's own pieces
 * with no rows, so it reads as Practice. At rest the hint "C-Stick ◀ Rewind" at the bottom left (the pad the race reads:
 * MENU_GLYPH_RACE_CLEFT; above the inputs when they show); while the picture stands at an earlier moment the timeline
 * at its grown REWIND size, clear of the speed at the bottom right; over the resume's second the figure (3, 2, 1). */
static struct {
    uint32_t figure;
    double count_at, stood_at, ran_at;
    int standing;
    int hits;               /* the pointer's parts drawn last frame: the picture stands, no countdown */
    int hover, drag;        /* the part under a pointer that shows; the timeline held */
    float bar_x0, bar_x1;   /* the timeline's ends at the last drawing (EFB pixels) */
    mpz_view v;             /* the rewind as last drawn */
    double ask_seek;        /* asked since the last mpz_drive_asked: the place under the dragged pointer (-1 none) */
    int ask_resume, ask_step;
    int save_was;           /* a save was set at the last drawing, at this place: a new one lights its word (saved_at) */
    uint32_t save_at_was;
    double saved_at;
} D = {.stood_at = -1e9, .ran_at = -1e9, .ask_seek = -1, .saved_at = -1e9};

/* the C-stick's save and load (README.md "Save states in the drive"): "Save" lit in the save's gold as one is made,
 * back to white over SAVED_GLOW_S; "Load" at LOAD_IDLE of its strength while no save is set (a load would do nothing) */
#define SAVED_GLOW_S 0.8
#define LOAD_IDLE 0.4f
/* one of the C-stick's hints in the rewind's own look: the C-stick's glyph as the race reads it, its way (a triangle the
 * cap's height: there is no such glyph in the faces; dir 0 left, 1 up, 2 down) and the word, from x0 on the line y;
 * returns where it ends */
static float cstick_hint(unsigned glyph, int dir, const char *word, float x0, float y, float a, uint32_t word_rgba)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
    const float kw = menu_button_glyph(glyph, x0, y, cap, a);
    const float tx = x0 + kw + gap, th = cap * 1.1f, tw = th * 0.9f;
    if (!menu_gx_mask_pass) {
        const float left[3][2] = {{tx, y}, {tx + tw, y - th / 2}, {tx + tw, y + th / 2}};
        const float up[3][2] = {{tx + tw / 2, y - th * 0.4f}, {tx + tw, y + th * 0.4f}, {tx, y + th * 0.4f}};
        const float down[3][2] = {{tx, y - th * 0.4f}, {tx + tw, y - th * 0.4f}, {tx + tw / 2, y + th * 0.4f}};
        m2_poly(dir == 1 ? up : dir == 2 ? down : left, 3, alpha(TC(MENU_WHITE), a));
    }
    const float rx = tx + tw + gap * 0.6f;
    m2_tx(rx, y, MENU_UI, word, 30, 0, alpha(word_rgba, a));
    return rx + m2_tw(MENU_UI, word, 30);
}

/* The pointer over the C-stick's rewind while it stands, as over a replay's bar (menu_replaybar.c): the timeline is
 * pressed or dragged to the moment under the pointer (the picture follows; let go, it stays paused), "A Resume" clicked
 * resumes, the L and R glyphs step a frame, the wheel over the timeline too. */
int mpz_drive_hits(void) { return D.hits; }
int mpz_drive_owns(int item) { return item >= IT_DRIVE_BAR && item <= IT_DRIVE_ON; }
int mpz_drive_pointer_at(float x, float y, int valid, int *look)
{
    *look = 0;
    if (!D.hits || !valid)
        return -1;
    if (D.drag) {
        *look = MENU_LOOK_SCRUBBING;                       /* a timeline (menu.h enum menu_look) */
        return IT_DRIVE_BAR;
    }
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (!mpz_drive_owns(id))
        return -1;
    *look = id == IT_DRIVE_BAR ? MENU_LOOK_SCRUB : 1;      /* the timeline (a press starts the drag) */
    return id;
}
void mpz_drive_hover(int item, int shown) { D.hover = D.hits && shown && mpz_drive_owns(item) ? item : 0; }
void mpz_drive_click(int item, uint32_t button)
{
    if (!D.hits || !mpz_drive_owns(item))
        return;
    if (button == MENU_BTN_LEFT || button == MENU_BTN_RIGHT) {   /* a wheel's notch: a frame */
        D.ask_step = button == MENU_BTN_RIGHT ? 1 : -1;
        return;
    }
    if (button != MENU_BTN_OK)
        return;
    if (item == IT_DRIVE_BAR)
        D.drag = 1;                                        /* (mpz_drive_pointer, this frame: the place under it) */
    else if (item == IT_DRIVE_RESUME)
        D.ask_resume = 1;
    else
        D.ask_step = item == IT_DRIVE_ON ? 1 : -1;
}
void mpz_drive_pointer(float x, float y, int valid, int held)
{
    (void)y;
    if (!D.drag)
        return;
    if (!(held & 1) || !valid || !D.hits) {
        D.drag = 0;                                        /* (let go: the picture stays where it is, paused) */
        return;
    }
    const float span = D.bar_x1 - D.bar_x0;
    if (!(span > 1))
        return;
    const uint32_t first = D.v.first, front = D.v.front > D.v.first ? D.v.front : D.v.first + 1;
    D.ask_seek = floor(first + clamp01((x - D.bar_x0) / span) * (double)(front - first) + 0.5);
}
int mpz_drive_asked(double *seek, int *resume, int *step)
{
    *seek = D.hits ? D.ask_seek : -1, *resume = D.hits && D.ask_resume, *step = D.hits ? D.ask_step : 0;
    D.ask_seek = -1, D.ask_resume = 0, D.ask_step = 0;
    return *seek >= 0 || *resume || *step != 0;
}
/* a part's tone under the pointer (as the replay's bar's: white at 60 of 255, D's 6 corners) */
static void drive_tone(int item, float x0, float y0, float x1, float y1, float a)
{
    if (D.hover == item && !menu_gx_mask_pass)
        m2_rrect(x0, y0, x1, y1, 6, alpha(0xFFFFFFFFu, a * 60.0f / 255.0f));
}
static void draw_drive_now(double now, float aspect, uint32_t picture_width, const mpz_view *v, int standing,
                           float hint_a, int course, const char *back, float back_a);
void mpz_draw_drive(double now, float aspect, uint32_t picture_width, const mpz_view *v, int standing, float hint_a, int course,
                    const char *back, float back_a)
{
    /* the driver's tree: the C-stick's rewind a root panel (rewind/timeline, rewind/controls/a ..., rewind/hints/...) */
    mt_push("rewind", MT_PANEL, NULL, 0, MT_IF(standing, MT_OPEN));
    draw_drive_now(now, aspect, picture_width, v, standing, hint_a, course, back, back_a);
    mt_pop();
}
static void draw_drive_now(double now, float aspect, uint32_t picture_width, const mpz_view *v, int standing,
                           float hint_a, int course, const char *back, float back_a)
{
    const float W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    if (standing != D.standing)
        (standing ? (D.stood_at = now) : (D.ran_at = now)), D.standing = standing;
    if (v && v->figure != D.figure)
        D.figure = v->figure, D.count_at = now;
    const int reduced = opt_reduced();
    /* the timeline: in over T_OPEN as the picture stands, out over T_SHUT once the race runs (the countdown keeps it) */
    const float in = standing ? (reduced ? 1.0f : ease((float)((now - D.stood_at) / T_OPEN)))
                              : (reduced ? 0.0f : 1.0f - clamp01((float)((now - D.ran_at) / T_SHUT)));
    D.hits = v && standing && !(v->figure > 0) && in > 0.5f;
    if (v)
        D.v = *v;
    if (!D.hits)
        D.hover = 0, D.drag = 0;
    /* a new save: its word lit (the drawn pass only: the mask pass draws the same frame first) */
    const int save_now = v && v->can_save && v->save_on;
    if (!menu_gx_mask_pass) {
        if (save_now && (!D.save_was || v->save_at != D.save_at_was))
            D.saved_at = now;
        D.save_was = save_now, D.save_at_was = save_now ? v->save_at : 0;
    }
    const float glow = reduced ? 0.0f : 1.0f - clamp01((float)((now - D.saved_at) / SAVED_GLOW_S));
    const uint32_t save_rgba = mix(TC(MENU_WHITE), GOLD, glow);
    const float load_a = save_now ? 1.0f : LOAD_IDLE;
    if (v && in > 0.002f) {
        m2_group(0, 1, in);
        draw_timeline(v, v->shown, 360, DRIVE_BAR_X1(W), 870, 1, 0, D.hits ? IT_DRIVE_BAR : 0);
        m2_group(0, 1, 1);
        if (D.hits) {   /* (the pause menu's own bar keeps IT_BAR: this one is the C-stick's) */
            m2_hit(IT_DRIVE_BAR, 360 - 12, 870 - 34, DRIVE_BAR_X1(W) + 12, 870 + 34);
            D.bar_x0 = m2_x_efb(360), D.bar_x1 = m2_x_efb(DRIVE_BAR_X1(W));
        }
    }
    if (v && D.figure > 0)
        draw_figure(W, D.figure, now - D.count_at);   /* (the one figure; in the mask pass too: its backing) */
    /* standing: "A Resume" and "L R Frame" under the timeline's left end (the owner, 2026-11-19: A resumes; L and R a
     * frame), in the hint's style */
    if (v && in > 0.002f && !(D.figure > 0)) {
        const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap), y = 950;
        const float h = 52, aw = menu_button_glyph_width(MENU_GLYPH_RACE_A, cap), rw = m2_tw(MENU_UI, "Resume", 30);
        const float lw = menu_button_glyph_width(MENU_GLYPH_RACE_L, cap), gw = menu_button_glyph_width(MENU_GLYPH_RACE_R, cap);
        const float x0 = 360, x1 = x0 + aw + gap + rw + gap * 3, x2 = x1 + lw + gap * 0.5f;
        drive_tone(IT_DRIVE_RESUME, x0 - 6, y - h / 2 - 6, x0 + aw + gap + rw + 6, y + h / 2 + 6, in);
        drive_tone(IT_DRIVE_BACK, x1 - 6, y - h / 2 - 6, x1 + lw + 3, y + h / 2 + 6, in);
        drive_tone(IT_DRIVE_ON, x2 - 3, y - h / 2 - 6, x2 + gw + 6, y + h / 2 + 6, in);
        menu_button_glyph(MENU_GLYPH_RACE_A, x0, y, cap, in);
        m2_tx(x0 + aw + gap, y, MENU_UI, "Resume", 30, 0, alpha(TC(MENU_WHITE), in));
        menu_button_glyph(MENU_GLYPH_RACE_L, x1, y, cap, in);
        menu_button_glyph(MENU_GLYPH_RACE_R, x2, y, cap, in);
        const float fx1 = x2 + gw + gap + m2_tw(MENU_UI, "Frame", 30);
        m2_tx(x2 + gw + gap, y, MENU_UI, "Frame", 30, 0, alpha(TC(MENU_WHITE), in));
        if (v->can_save) {   /* the C-stick's save and load, as at rest (the moment shown is the one saved) */
            const float sx = cstick_hint(MENU_GLYPH_RACE_CUP, 1, "Save", fx1 + gap * 3, y, in, save_rgba);
            cstick_hint(MENU_GLYPH_RACE_CDOWN, 2, "Load", sx + gap * 3, y, in * load_a, TC(MENU_WHITE));
        }
        if (D.hits) {
            m2_hit(IT_DRIVE_RESUME, x0 - 6, y - h / 2 - 6, x0 + aw + gap + rw + 6, y + h / 2 + 6);
            m2_hit(IT_DRIVE_BACK, x1 - 6, y - h / 2 - 6, x1 + lw + 3, y + h / 2 + 6);
            m2_hit(IT_DRIVE_ON, x2 - 3, y - h / 2 - 6, x2 + gw + 6, y + h / 2 + 6);
        }
        if (MT_ON) {   /* (the driver's tree: the controls while it stands; a node's hit only while it takes the pointer) */
            mt_push_("controls", MT_LIST, NULL, 0, 0);
            mt_node_("a", MT_BUTTON, "Resume", D.hits ? IT_DRIVE_RESUME : 0, 0, NULL);
            m2_tree_rect(x0 - 6, y - h / 2 - 6, x0 + aw + gap + rw + 6, y + h / 2 + 6);
            mt_node_("l", MT_BUTTON, NULL, D.hits ? IT_DRIVE_BACK : 0, 0, NULL);
            m2_tree_rect(x1 - 6, y - h / 2 - 6, x1 + lw + 3, y + h / 2 + 6);
            mt_node_("r", MT_BUTTON, "Frame", D.hits ? IT_DRIVE_ON : 0, 0, NULL);
            m2_tree_rect(x2 - 3, y - h / 2 - 6, fx1 + 6, y + h / 2 + 6);
            if (v->can_save) {
                mt_node_("cstick_up", MT_BUTTON, "Save", 0, MT_IF(glow > 0, MT_SELECTED), NULL);
                mt_node_("cstick_down", MT_BUTTON, "Load", 0, MT_IF(!save_now, MT_DISABLED), NULL);
            }
            mt_pop_();
        }
    }
    /* the hint, while the race runs (the timeline says the rest while it stands) */
    const float ha = hint_a * (1 - in);
    /* START, the drive's way back (render1-vk173, flow-map.md session 3): EVERY drive's, drawn here whatever the player
     * came from, worded by where it goes back to (menu.c drive_back); offered while START is the drive's
     * (app_padowner.c), the AI's seat and a sheet over the drive included */
    const float ba = back && back[0] ? back_a * (1 - in) : 0.0f;
    if (ha > 0.002f || ba > 0.002f) {
        const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
        const float y = opt_inputs_shown() ? 889 - 40 : 1030, x0 = 52;
        mt_push("hints", MT_LIST, NULL, 0, 0);   /* (the driver's tree: each by its control, its words as drawn) */
        float end = x0 - 34;   /* (the row's end so far: nothing yet) */
        if (ha > 0.002f) {
            /* the C-stick: ◀ Rewind, then ▲ Save and ▼ Load where it saves, the main page's gap between */
            end = cstick_hint(MENU_GLYPH_RACE_CLEFT, 0, "Rewind", x0, y, ha, TC(MENU_WHITE));
            if (MT_ON) {
                mt_node_("cstick_left", MT_BUTTON, "Rewind", 0, 0, NULL);
                m2_tree_rect(x0, y - 26, end, y + 26);
            }
            if (v && v->can_save) {
                float at = end + 34;
                end = cstick_hint(MENU_GLYPH_RACE_CUP, 1, "Save", at, y, ha, save_rgba);
                if (MT_ON) {
                    mt_node_("cstick_up", MT_BUTTON, "Save", 0, MT_IF(glow > 0, MT_SELECTED), NULL);
                    m2_tree_rect(at, y - 26, end, y + 26);
                }
                at = end + 34;
                end = cstick_hint(MENU_GLYPH_RACE_CDOWN, 2, "Load", at, y, ha * load_a, TC(MENU_WHITE));
                if (MT_ON) {
                    mt_node_("cstick_down", MT_BUTTON, "Load", 0, MT_IF(!save_now, MT_DISABLED), NULL);
                    m2_tree_rect(at, y - 26, end, y + 26);
                }
            }
            if (course) {   /* then the D-pad's "◀ ▶ Course" (menu.c section "The D-pad's course"), the main page's gap */
                const float cx = end + 34;
                const float cw = menu_button_glyph(MENU_BTN_LEFT | MENU_BTN_RIGHT, cx, y, cap, ha);
                m2_tx(cx + cw + gap, y, MENU_UI, "Course", 30, 0, alpha(TC(MENU_WHITE), ha));
                end = cx + cw + gap + m2_tw(MENU_UI, "Course", 30);
                if (MT_ON) {
                    mt_node_("dpad", MT_BUTTON, "Course", 0, 0, NULL);
                    m2_tree_rect(cx, y - 26, end, y + 26);
                }
            }
        }
        if (ba > 0.002f) {   /* then START and where it goes back to, the main page's gap */
            const float sx = end + 34;
            const float sw = menu_button_glyph(MENU_BTN_START, sx, y, cap, ba);
            m2_tx(sx + sw + gap, y, MENU_UI, back, 30, 0, alpha(TC(MENU_WHITE), ba));
            if (MT_ON) {
                mt_node_("start", MT_BUTTON, back, 0, 0, NULL);
                m2_tree_rect(sx, y - 26, sx + sw + gap + m2_tw(MENU_UI, back, 30), y + 26);
            }
        }
        mt_pop();
    }
}
