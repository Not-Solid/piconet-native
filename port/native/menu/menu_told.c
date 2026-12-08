/* menu_told.c: what the player is told (menu_told.h; README.md "Told" and "Notices").
 *
 * Three pieces, stacked at the top's middle under the program's own small plates (Preparing graphics, Now playing:
 * their WELL plate at 0.86, round 8), each a plate with a coloured bar down its left edge:
 *   BANNER  the server's notice (menu_online.h `banner`; the launcher's NoticesViewModel banner): its label "SYSTEM ·
 *           WARNING" in its tier's colour (the launcher's NoticeCard: info green, notice light green, warning the warn
 *           colour, urgent the danger colour) over its text. Notice: 10 s. Warning and urgent: until the player closes
 *           it, which opening Social does (the bell's place: notices are Social's chat lines). On every
 *           menu page but the title view and the drive; over a race its first 10 s.
 *   TOLD    the link's reason line (menu_online.h `told`), in the launcher's words ("Desync detected", "Connection too
 *           slow for this race · watching", "Lost the connection to the server", ...). The launcher said these where
 *           its last problem stood and the requeue only as the session's status, which the next lobby state replaced
 *           before it was seen. Here it stands until the link takes it down: the player acts or their next race
 *           starts. The warn colour's bar, no label: the words are the line. On the online pages, over the online race
 *           it came in.
 *   MOTD    the server's message of the day (GET /api/status's motd, while it stands; the launcher's Home well):
 *           "MESSAGE OF THE DAY" in the accent over its text, on the Online page.
 * A new piece comes down from the top edge (Emphasis 320 ms, D's EaseOut; reduced motion: a plain fade) and leaves
 * over 200 ms. Over a race the pieces sit centred under the race HUD's parts at the top, where those stand now (the
 * game's place number, the laps, the energy, the times, a mode's text: the core's hud_move ClearTop through menu.h
 * menu_hud_clear, so the widescreen HUD and a mode's or the layout's moves are followed), and fade in there. Host
 * memory only; nothing of the game's is written.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "menu.h"
#include "menu_2d.h"
#include "menu_internal.h"
#include "menu_online.h"
#include "menu_social.h"
#include "menu_told.h"
#include "menu_tune.h"
#include "menu_tree.h"

#define T_IN 0.32f          /* Emphasis: it comes down */
#define T_OUT 0.20f         /* Standard: it leaves */
#define TOP 24.0f           /* the top plates' line (menu_nowplaying.c, menu.c draw_prepare) */
#define GAP 10.0f           /* between two pieces */
#define WELL 0x171917FFu
#define WARN 0xFF9F1AFFu    /* Theme WarnColor (SpicyBrush): menu_online.c's lobby notice */
#define SIZE 26.0f
#define LINE 34.0f
#define LABEL 18.0f         /* the label's size */
#define WIDE 860.0f         /* the words' widest line */
#define LINES 5
#define BANNER_RACE_MS 10000   /* a banner over a race: its first 10 s (no closing it there) */

/* Theme.axaml's tiers (TierInfoBrush .. TierUrgentBrush) */
static const uint32_t TIER[4] = {0x3DFF6AFFu, 0x7AFF96FFu, 0xFF9F1AFFu, 0xFF4D4DFFu};
static const char *const TIER_WORD[4] = {"INFO", "NOTICE", "WARNING", "URGENT"};

enum { P_BANNER, P_TOLD, P_MOTD, PIECES };
static struct piece {
    char text[832];         /* the words shown (kept while it leaves) */
    char label[48];         /* "" none */
    uint32_t bar, ink;      /* the bar's and the label's colour */
    uint32_t id;
    float pres;             /* 0..1 there */
    float box[4];           /* its plate as last drawn (1080ths) */
} P[PIECES];
static double s_last = -1;
static menu_online_view s_race;   /* the view over a race (the menu's update may not run there) */
static double s_race_at = -1;
static uint32_t s_closed_id;      /* the banner the player closed (asked once) */

static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static float ease(float x)
{
    x = clampf(x, 0, 1);
    return 1 - powf(1 - x, 3);
}
static uint32_t al(uint32_t rgba, float a)
{
    const float k = clampf(a, 0, 1) * (float)(rgba & 0xFFu);
    return (rgba & 0xFFFFFF00u) | (uint32_t)(k + 0.5f);
}

static const menu_online_view *view(int where, double now)
{
    if (where == MTD_RACE) {                         /* (asked four times a second: a whole view is no small copy) */
        if (!menu_online_get)
            return 0;
        if (s_race_at < 0 || now < s_race_at || now - s_race_at >= 0.25)
            menu_online_get(&s_race), s_race_at = now;
        return &s_race;
    }
    s_race_at = -1;
    return mo_view();
}

/* what each piece says there now: its text ("" none), label, colours, id */
typedef struct { const char *text; char label[48]; uint32_t bar, ink, id; } want;
static void wanted(const menu_online_view *v, int where, int banner_on, want *w)
{
    memset(w, 0, sizeof(want) * PIECES);
    for (int i = 0; i < PIECES; i++)
        w[i].text = "";
    if (!v)
        return;
    if (v->banner[0] && banner_on && (where != MTD_RACE || v->banner_ms < BANNER_RACE_MS)) {
        const int t = v->banner_tier < 0 ? 0 : v->banner_tier > 3 ? 3 : v->banner_tier;
        w[P_BANNER].text = v->banner, w[P_BANNER].bar = w[P_BANNER].ink = TIER[t], w[P_BANNER].id = v->banner_id;
        snprintf(w[P_BANNER].label, sizeof w[P_BANNER].label, "SYSTEM \xC2\xB7 %s", TIER_WORD[t]);
    }
    if (v->told[0] && where != MTD_NONE && (where != MTD_RACE || v->told_race))
        w[P_TOLD].text = v->told, w[P_TOLD].bar = WARN, w[P_TOLD].id = v->told_id;
    if (v->motd[0] && where == MTD_ONLINE) {
        w[P_MOTD].text = v->motd, w[P_MOTD].bar = w[P_MOTD].ink = TC(MENU_ACCENT), w[P_MOTD].id = 1;
        snprintf(w[P_MOTD].label, sizeof w[P_MOTD].label, "MESSAGE OF THE DAY");
    }
}

int mtd_wanted(double now, int where)
{
    if (menu_tv)
        return 0;   /* (Piconet TV: nothing told to a player on the stream's picture; the overlay's offline page covers a
                     * lost server) */
    want w[PIECES];
    wanted(view(where, now), where, 1, w);
    for (int i = 0; i < PIECES; i++)
        if (P[i].pres > 0.002f || w[i].text[0])
            return 1;
    return 0;
}

/* the words cut into lines of WIDE at most, at spaces; returns the lines */
static int lines_of(const char *s, char out[LINES][160])
{
    int n = 0;
    while (*s && n < LINES) {
        while (*s == ' ')
            s++;
        size_t best = 0, i = 0;
        char t[160];
        for (;;) {
            size_t j = i;
            while (s[j] && s[j] != ' ')
                j++;
            if (j >= sizeof t)
                break;
            memcpy(t, s, j), t[j] = 0;
            if (best && m2_tw(MENU_UI, t, SIZE) > WIDE)
                break;
            best = j;
            if (!s[j])
                break;
            i = j + 1;
        }
        if (!best)
            best = strlen(s) < sizeof t - 1 ? strlen(s) : sizeof t - 1;   /* (one word wider than the line) */
        snprintf(out[n++], 160, "%.*s", (int)best, s);
        s += best;
    }
    return n;
}

/* a piece's plate: its width and height, its lines (out) */
static int plate_of(const struct piece *p, char ln[LINES][160], float *bw, float *bh)
{
    const int n = lines_of(p->text, ln);
    float tw = p->label[0] ? m2_tw(MENU_UI, p->label, LABEL) : 0;
    for (int i = 0; i < n; i++)
        tw = fmaxf(tw, m2_tw(MENU_UI, ln[i], SIZE));
    *bw = 28 + tw + 24, *bh = 16 + (p->label[0] ? 26.0f : 0) + LINE * (float)n + 12;
    return n;
}

/* one piece at y (its top), at its share; returns its foot */
static float draw_piece(struct piece *p, float W, float y, int reduced, int going)
{
    char ln[LINES][160];
    float bw, bh;
    const int n = plate_of(p, ln, &bw, &bh);
    const float lh = p->label[0] ? 26.0f : 0;
    const float a = going ? p->pres * p->pres : ease(p->pres);
    const float y0 = y + (reduced || going ? 0 : -(bh + y) * (1 - a));
    const float x0 = (W - bw) / 2;
    m2_group(0, 1, a);
    m2_rrect(x0, y0, x0 + bw, y0 + bh, 8, al(WELL, 0.86f));
    m2_rrect(x0 + 10, y0 + 12, x0 + 15, y0 + bh - 12, 2.5f, p->bar);
    if (p->label[0])
        m2_tx(x0 + 28, y0 + 16 + lh / 2, MENU_UI, p->label, LABEL, 0, p->ink);
    for (int i = 0; i < n; i++)
        m2_tx(x0 + 28, y0 + 16 + lh + LINE * ((float)i + 0.5f), MENU_UI, ln[i], SIZE, 0, TC(MENU_WHITE));
    m2_group(0, 1, 1);
    p->box[0] = x0, p->box[1] = y0, p->box[2] = x0 + bw, p->box[3] = y0 + bh;
    return y0 + bh * a;
}

void mtd_draw(double now, float aspect, uint32_t picture_width, float top, int where, int banner_on)
{
    if (menu_tv)
        return;   /* (Piconet TV: mtd_wanted) */
    const double dt = s_last < 0 || now < s_last ? 0 : fmin(now - s_last, 0.1);
    s_last = now;
    const menu_online_view *v = view(where, now);
    want w[PIECES];
    wanted(v, where, banner_on, w);
    /* the banner closed: Social opened over a page (the bell's place) */
    if (w[P_BANNER].text[0] && where != MTD_RACE && ms_typing() && s_closed_id != w[P_BANNER].id) {
        s_closed_id = w[P_BANNER].id;
        fprintf(stderr, "menu: the banner closed (Social opened)\n");
        mo_act(MO_ACT_NOTICE_DISMISS, "");
    }
    const int reduced = opt_reduced();
    int any = 0;
    for (int i = 0; i < PIECES; i++) {
        struct piece *p = &P[i];
        if (w[i].text[0] && (w[i].id != p->id || strcmp(w[i].text, p->text))) {
            if (w[i].id != p->id) {
                p->pres = 0;
                fprintf(stderr, "menu: %s: %s%s%s\n", i == P_BANNER ? "banner" : i == P_TOLD ? "told" : "message of the day",
                        w[i].label, w[i].label[0] ? ": " : "", w[i].text);
            }
            snprintf(p->text, sizeof p->text, "%s", w[i].text);
            snprintf(p->label, sizeof p->label, "%s", w[i].label);
            p->bar = w[i].bar, p->ink = w[i].ink, p->id = w[i].id;
        }
        const float to = w[i].text[0] ? 1.0f : 0.0f, step = (float)dt / (w[i].text[0] ? T_IN : T_OUT);
        p->pres = p->pres < to ? fminf(to, p->pres + step) : fmaxf(to, p->pres - step);
        any |= p->pres > 0.002f && p->text[0];
    }
    if (!any)
        return;
    const float W = m2_frame(aspect, picture_width);
    float y = top > 0 ? top + GAP : TOP;
    if (where == MTD_RACE && menu_hud_clear) {
        /* over a race: centred, under the race HUD's parts at the top where they stand now (the game's place number
         * and the rest: menu.h menu_hud_clear), the stack whole as it stands; it fades in there */
        float wide = 0, high = -GAP;
        for (int i = 0; i < PIECES; i++)
            if (P[i].pres > 0.002f && P[i].text[0]) {
                char ln[LINES][160];
                float bw, bh;
                plate_of(&P[i], ln, &bw, &bh);
                wide = fmaxf(wide, bw), high += bh + GAP;
            }
        y = menu_hud_clear(wide / 2 / W, high, TOP);
    }
    for (int i = 0; i < PIECES; i++) {
        struct piece *p = &P[i];
        if (!(p->pres > 0.002f) || !p->text[0]) {
            p->box[2] = p->box[0];
            continue;
        }
        y = draw_piece(p, W, y, reduced || where == MTD_RACE, !w[i].text[0]) + GAP;
        if (MT_ON) {   /* (the driver's tree: each piece a root notice by its kind, its label and words as drawn) */
            mt_node_(i == P_BANNER ? "banner" : i == P_TOLD ? "told" : "motd", MT_TEXT, p->label[0] ? p->label : NULL, 0, 0,
                     p->text);
            m2_tree_rect(p->box[0], p->box[1], p->box[2], p->box[3]);
        }
    }
}

