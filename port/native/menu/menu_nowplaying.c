/* menu_nowplaying.c: Now playing (menu_nowplaying.h; README.md "Now playing"; the owner, 2026-11-17: "a little 'Now
 * Playing' widget somewhere which shows the track that's currently being played. In races this is hidden").
 *
 * Where: one fixed box at the top left, the same on every screen and in every race (mnp_box below), in the plate
 * Preparing graphics and the frame rate use (WELL at 0.86).
 * What: the four level bars (Course & Music's, moving with the music) and the track's name by the catalogue
 * (menu_music.h), from the one function the picker's strip reads (menu_picker.h mpk_playing). In the Garage the
 * Garage's own track.
 * On every screen (the owner, 2026-11-19: "on all screens constantly showing"): the pages, the title view, the drive
 * (menu.c overlay_frame) and Course & Music, where it stays a chip at rest beside the picker's own strip (a preview or a
 * pick changes its name, never opens it: the strip says the rest); and in races, Practice and replays (the owner,
 * 2026-11-19), as the chip alone: the bars and the track's name, no course and no source, never opened; a new track's
 * name fades in in place (T_WORDS).
 * How: a new track (held 0.3 s, so a hand-over's in-between words are never shown) opens it: it comes down from the
 * top edge (Emphasis 320 ms, D's EaseOut), the name in the display face, over it "NOW PLAYING" and where the music
 * comes from (the course, a playlist). After HOLD_S it shrinks (320 ms) to its rest: the bars and the name, small. It
 * rests rather than leaves: the piece is there to be looked at whenever the player wonders what plays, and on the main
 * page it is the pointer's way to the music. Reduced motion: no slide and no change of size, plain fades (the bars
 * stand still: mpk_bars).
 * Never in Piconet TV (menu_tv; the owner, 2026-12-02: "the now playing widget should never show").
 * Host memory only; nothing of the game's is written.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_2d.h"
#include "menu_tree.h"
#include "menu_music.h"
#include "menu_picker.h"
#include "menu_nowplaying.h"

#define T_IN 0.32f          /* Emphasis: it comes down, it shrinks */
#define T_OUT 0.20f         /* Standard: it leaves */
#define T_TONE 0.12f        /* Quick: the pointer's tone */
#define T_WORDS 0.20f       /* a new name fading in on a piece that shows */
#define HOLD_S 4.0          /* open this long after a new track */
#define SETTLE_S 0.3        /* a change must hold this long to be said */
#define TOP 24.0f           /* the top plates' line (menu.c draw_prepare, menu_options.c opt_hud_draw) */
#define WELL 0x171917FFu
#define RAISED 0x2F332FFFu  /* one tone up: the pointer over it */

static struct {
    char key[96], name[64], from[96];
    char pend[96];
    double pend_t;
    double said_t;            /* the last new track's time (it opens until HOLD_S after it) */
    double name_t;            /* the last new name's time (its words fade in) */
    double last;              /* the last picture's time (-1 none) */
    float pres, open, tone;   /* shares, linear in time: there, open, the pointer's tone */
    /* a scene load (mnp_hold): the piece out from its start until the new world's HUD or page, then back only with a track
     * that is not the old world's (or the same one still playing after STALE_S) */
    int hold;
    char stale[96];
    double back_t;
} S = {.last = -1, .said_t = -1e9, .name_t = -1e9};
#define STALE_S 1.0         /* after a load: the old world's track named again only if it still plays this long after */

static float ease_out(float x)   /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d), as the other pieces' */
{
    x = x < 0 ? 0 : x > 1 ? 1 : x;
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
static uint32_t al(uint32_t c, float a)
{
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFF) * a + 0.5f);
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
static float toward(float v, float to, float step) { return to > v ? fminf(to, v + step) : fmaxf(to, v - step); }
static void caps(const char *s, char *o, size_t n)
{
    size_t i = 0;
    for (; s[i] && i + 1 < n; i++)
        o[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    o[i] = 0;
}

/* what plays now: the Garage's own track in the Garage, else the menus' (menu_picker.c) */
static int playing(float garage, char *key, size_t kn, char *name, size_t nn, char *from, size_t fn)
{
    if (garage > 0.5f) {
        const menu_music_track *t = menu_music_find("customize");
        snprintf(key, kn, "customize"), snprintf(name, nn, "%s", t ? t->name : "Garage"), from[0] = 0;
        return 1;
    }
    return mpk_playing(key, kn, name, nn, from, fn);
}

/* one layout drawn at alpha a: big 1 the open one, 0 the rest; (cx, y0) its top's middle; returns its box */
typedef struct { float w, h; } box;
static box measure(int big, const char *name_caps, const char *line, const char *name)
{
    box b;
    if (big) {
        const float tw = fmaxf(m2_tw(MENU_DISPLAY, name_caps, 40), m2_tw(MENU_UI, line, 20));
        b.w = 24 + 46 + 18 + tw + 30, b.h = 88;
    } else
        b.w = 16 + 26 + 12 + m2_tw(MENU_UI, name, 24) + 20, b.h = 44;
    return b;
}
static void words(int big, float x0, float y0, const char *name_caps, const char *line, const char *name, float a)
{
    if (!(a > 0.004f))
        return;
    if (big) {
        m2_tx(x0 + 24 + 46 + 18, y0 + 27, MENU_UI, line, 20, 0, al(TC(MENU_DIM), a));
        m2_tx(x0 + 24 + 46 + 18, y0 + 58, MENU_DISPLAY, name_caps, 40, 0, al(TC(MENU_WHITE), a));
    } else
        m2_tx(x0 + 16 + 26 + 12, y0 + 22, MENU_UI, name, 24, 0, al(TC(MENU_WHITE), a));
}

/* The one fixed spot (the owner, 2026-11-19: "the music at a spot at the top as well that doesn't change. Game mode
 * designers must design around this"): the same box on every screen, the menu's pages, the title view, the drive,
 * races, Practice and replays. It is the top band's room between the faces' column and RANK in the game's race HUD (its
 * 640 x 480 boxes, port/core/src/hud_move.cpp HOME: FACES 0..102, RANK from 275, x scaled to the picture's width),
 * left of the Preparing graphics plate in the top's middle (at most ~350 wide: W/2 - 206 keeps 31 clear). At 16:9 (W
 * 1920) x 354..754, y 24..112: 400 x 88 in 1080ths, which the open piece fills at most and the chip at rest (44 high)
 * stands in the top half of. In the game's units (hud_move's 640 x 480 at 16:9) x 118..251, y 10.7..49.8. The mode's
 * reserved zone of the same name (hud_move.cpp RESERVED) is this box; MODE-REFERENCE.md tells mode designers. */
void mnp_box(float W, float *x0, float *y0, float *x1, float *y1)
{
    *x0 = 102.0f * W / 640.0f + 48.0f, *x1 = fminf(*x0 + 400.0f, W / 2 - 206.0f);
    *y0 = TOP, *y1 = TOP + 88.0f;
}
/* s cut to fit maxw at size (a last character at a time, "..." after it) */
static void fit(int font, const char *s, float size, float maxw, char *o, size_t n)
{
    snprintf(o, n, "%s", s);
    size_t len = strlen(o);
    if (!(m2_tw(font, o, size) > maxw))
        return;
    char t[160];
    while (len > 0) {
        do
            len--;
        while (len > 0 && ((unsigned char)o[len] & 0xC0) == 0x80);   /* (a whole UTF-8 character) */
        while (len > 0 && o[len - 1] == ' ')
            len--;
        snprintf(t, sizeof t, "%.*s...", (int)len, o);
        if (!(m2_tw(font, t, size) > maxw))
            break;
    }
    snprintf(o, n, "%s", len > 0 ? t : "");
}

static float s_bottom;   /* the piece's foot as last drawn (1080ths; 0 not drawn): what stands under it (mnp_bottom) */
/* what plays: a change is said once it has held SETTLE_S (1: one under way) */
static int track(double now, int want, float garage)
{
    int changing = 0;
    {
        char key[96], name[64], from[96];
        if (!playing(garage, key, sizeof key, name, sizeof name, from, sizeof from))
            key[0] = 0;
        if (strcmp(key, S.key)) {
            changing = 1;
            if (strcmp(key, S.pend))
                snprintf(S.pend, sizeof S.pend, "%s", key), S.pend_t = now;
            else if (now - S.pend_t >= SETTLE_S) {
                snprintf(S.key, sizeof S.key, "%s", key);
                snprintf(S.name, sizeof S.name, "%s", name), snprintf(S.from, sizeof S.from, "%s", from);
                S.name_t = now;
                S.pend[0] = 0, changing = 0;
                if (key[0]) {
                    if (want == 1)   /* (2 and 3: said in the chip at rest, never opened) */
                        S.said_t = now;
                    fprintf(stderr, "menu: now playing: %s%s%s (%s)\n", name, from[0] ? ", " : "", from, key);
                }
            }
        } else {   /* the same stream: its words follow (a source changed under a track that went on), nothing opens */
            S.pend[0] = 0;
            snprintf(S.name, sizeof S.name, "%s", name), snprintf(S.from, sizeof S.from, "%s", from);
        }
    }
    return changing;
}
/* A scene load (menu.c np_frame; the coordinator, 2026-11-19: the piece never names a track that is not the one playing
 * for the world on screen, and never pops): on, the piece goes out (T_OUT, with the pages and the HUD) and its track is
 * still followed while it is away (mnp_track); off (the new world's HUD or page), it comes back with T_IN once the track
 * playing is not the old world's, or after STALE_S if the same one goes on (a playlist, a retry's same course) */
void mnp_hold(double now, int on)
{
    if (on && !S.hold)
        S.hold = 1, snprintf(S.stale, sizeof S.stale, "%s", S.key);
    else if (!on && S.hold)
        S.hold = 0, S.back_t = now;
}
void mnp_track(double now) { track(now, 0, 0); }
void mnp_draw(double now, float aspect, uint32_t picture_width, int want, float garage, int hit, int over)
{
    const double dt = S.last < 0 || now < S.last ? 0 : fmin(now - S.last, 0.1);
    S.last = now;
    if (menu_tv) {   /* (Piconet TV, the stream's rule (menu_tv: what the stream never shows): the owner, 2026-12-02: "the
                      * now playing widget should never show": not over a race, the demo race, a load or a track's
                      * change; nothing drawn, no tree node. The track's name is the state file's `music`) */
        S.pres = S.open = 0, s_bottom = 0;
        return;
    }
    const int reduced = opt_reduced();
    if (S.hold)
        want = 0;
    const int changing = want || S.hold ? track(now, want, garage) : 0;
    /* the one box (mnp_box); the words cut to it. In a race (want 3) the chip alone: the bars and the track's name */
    const float W = m2_frame(aspect, picture_width);
    float bx0, by0, bx1, by1;
    mnp_box(W, &bx0, &by0, &bx1, &by1);
    char name_caps[64], line[128], name[64], text[160];
    caps(S.name, text, sizeof text);
    fit(MENU_DISPLAY, text, 40, bx1 - bx0 - (24 + 46 + 18 + 30), name_caps, sizeof name_caps);
    snprintf(text, sizeof text, "NOW PLAYING%s%s", S.from[0] && want != 3 ? " \xC2\xB7 " : "", want != 3 ? S.from : "");
    fit(MENU_UI, text, 20, bx1 - bx0 - (24 + 46 + 18 + 30), line, sizeof line);
    fit(MENU_UI, S.name, 24, bx1 - bx0 - (16 + 26 + 12 + 20), name, sizeof name);
    const box big = measure(1, name_caps, line, name), rest = measure(0, name_caps, line, name);
    const float x_left = bx0;
    /* there: a track known; a piece that is away waits for a change to settle, so it comes in with the new name and
     * never with the old */
    int there = want && S.key[0] && !(changing && !(S.pres > 0));
    if (there && S.stale[0] && !(S.pres > 0) && !strcmp(S.key, S.stale) && now - S.back_t < STALE_S)
        there = 0;   /* (after a load: the old world's track, not said again yet) */
    if (there)
        S.stale[0] = 0;
    const int open = there && want == 1 && now - S.said_t < HOLD_S;
    S.pres = toward(S.pres, there ? 1.0f : 0.0f, (float)dt / (there ? (reduced ? T_OUT : T_IN) : T_OUT));
    S.open = S.pres > 0 ? toward(S.open, open ? 1.0f : 0.0f, (float)dt / T_IN) : (open ? 1.0f : 0.0f);
    S.tone = toward(S.tone, over && hit ? 1.0f : 0.0f, reduced ? 1.0f : (float)dt / T_TONE);
    s_bottom = 0;
    if (!(S.pres > 0.002f))
        return;
    mpk_meter(now);
    const float a = there ? ease_out(S.pres) : S.pres * S.pres;
    const float k = open ? ease_out(S.open) : 1 - ease_out(1 - S.open);
    const float fresh = ease_out((float)(now - S.name_t) / T_WORDS);   /* a new name on a piece that shows */
    const float y0 = by0 + (reduced ? 0 : -(big.h + by0) * (1 - a));
    const uint32_t ground = mix(WELL, RAISED, S.tone), green = TC(MENU_ACCENT);
    m2_group(0, 1, a);
    float hx0, hx1, hy1;
    if (reduced) {
        /* no change of size: the two layouts fade through each other */
        const float lay[2] = {1 - k, k};
        const box *b[2] = {&rest, &big};
        for (int i = 0; i < 2; i++) {
            if (!(lay[i] > 0.004f))
                continue;
            const float x0 = x_left;
            m2_rrect(x0, y0, x0 + b[i]->w, y0 + b[i]->h, 8, al(ground, 0.86f * lay[i]));
            mpk_bars(x0 + (i ? 24.0f : 16.0f), y0 + b[i]->h / 2, i ? 46.0f : 24.0f, i ? 11.5f : 6.5f, al(green, lay[i]));
            words(i, x0, y0, name_caps, line, name, lay[i] * fresh);
        }
        const box *h = k > 0.5f ? &big : &rest;
        hx0 = x_left, hx1 = hx0 + h->w, hy1 = y0 + h->h;
    } else {
        const float w = rest.w + (big.w - rest.w) * k, h = rest.h + (big.h - rest.h) * k,
                    x0 = x_left;
        m2_rrect(x0, y0, x0 + w, y0 + h, 8, al(ground, 0.86f));
        mpk_bars(x0 + 16 + 8 * k, y0 + h / 2, 24 + 22 * k, 6.5f + 5 * k, green);
        /* the words: the rest's leave in the change's first half, the open one's come in its second */
        words(0, x0, y0 + (h - rest.h) / 2, name_caps, line, name, (1 - fminf(1.0f, k * 2)) * fresh);
        words(1, x0, y0 + (h - big.h) / 2, name_caps, line, name, fmaxf(0.0f, k * 2 - 1) * fresh);
        hx0 = x0, hx1 = x0 + w, hy1 = y0 + h;
    }
    if (hit && a > 0.5f)
        m2_hit(MNP_HIT, hx0, y0, hx1, hy1);
    /* the driver's tree: one box over every screen (a root node, under no page), the track's name its value */
    mt_node("now_playing", hit ? MT_BUTTON : MT_TEXT, NULL, hit ? MNP_HIT : 0, MT_IF(k > 0.5f, MT_OPEN), S.name);
    m2_tree_rect(hx0, y0, hx1, hy1);
    m2_group(0, 1, 1);
    s_bottom = hy1 > 0 ? hy1 * a : 0;
}
float mnp_bottom(void) { return s_bottom; }
