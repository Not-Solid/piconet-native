/* menu_vote.c: the lobby's course vote (README.md "The lobby page C and the course vote D2", its part "The vote, the
 * cards of 2026-11-28"). The owner's approved mock-up B (fzgx-docs agent_docs/online-flow/vote-cards-mock-b.png; "Your
 * lobby vote mockup looks good. Do it.") with the owner's words on it: no laps on the cards ("I don't think that tracks
 * should show the number of laps right on there"), the spicy cards' flags ("I like the Overdrive flag"), the course's
 * name on the card ("the track name MUST be on the card itself"), no square box ("the square looks kinda ugly").
 *
 * Up to twelve cards in two rows of six over the race's side, under the Now playing line. A card is a course's TILE,
 * the course pick's own (menu_coursepick.h cpk_tile_draw: the leaning frame with the course's track in 3D, Random's
 * "?"), and under it, outside any box, the course's name in the display face (made smaller only when it would not fit
 * its column) and one small line, its venue. The card looked at: its tile's ring bright and its name on the green
 * leaning plate in dark letters (the course pick's and the main menu's highlight). The votes: a leaning green tick a
 * vote along the tile's foot, the player's own white; more than fit: the ticks and the count. A spicy card (one not of
 * the lobby's normal mode: VoteCard.badge) has its mode's flag on its tile's top edge. Behind the grid no panel: a soft
 * dark fade, just enough for white words over a bright course. Under the grid ONE slim leaning line for the card looked
 * at (the owner, 2026-11-28, on vote-details-line-mock.png: "It shouldn't show who's voting, just ticks"): a plain
 * card's laps and the player's best on the course (its fastest stored ghost); a spicy card's flag, its mode's one
 * sentence (VoteCard.about) and its laps when it has a lap count; Random what it draws from. Gone during the draw.
 * The draw (the owner's rule of 2026-10-14: "the roll happens on the cards, the winner widens, no separate strip"): the
 * highlight hops along the cards as the draw's pointer runs and slows (menu_online.c's CourseDraw run, 2.8 s), lands on
 * the drawn card, whose tile and name then grow while the others fade (320 ms); a Random card shows its course then.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "menu.h"
#include "menu_internal.h"
#include "menu_online.h"
#include "menu_social.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_coursepick.h"
#include "menu_timeattack.h"
#include "menu_tree.h"
#include "menu_lobby.h"

#define HIT_CARD 0x9A80          /* + an option */
/* the places, 1080ths */
#define PER_ROW 6                /* a card is always a sixth of the grid, whatever the hand */
#define REST_LINE 560.0f         /* the line's foot: above the chat box's zone (menu_social.h MS_RACE_TOP 455 .. 627) */
#define GRID_Y0 (ML_NP_Y1 + 28.0f)   /* the first row's tiles: under Now playing, room for a top row's mode flag */
#define COL_GAP 16.0f
#define TILE_H 108.0f            /* the course pick's card: 106 */
#define NAME_DY 23.0f            /* the name's middle under the tile's foot */
#define VENUE_DY 51.0f           /* the venue's */
#define LABEL_H 64.0f
#define ROW_GAP 18.0f
#define ROW_PITCH (TILE_H + LABEL_H + ROW_GAP)
#define LINE_H 36.0f             /* the line under the grid */
#define LINE_Y (GRID_Y0 + 2 * ROW_PITCH - ROW_GAP + 6 + LINE_H / 2)
#define NAME_SIZE ML_EM(32)
#define VENUE_SIZE ML_EM(21)
#define TICK_W 8.0f              /* a vote's tick (a leaning bar) */
#define TICK_H 18.0f
#define TICK_PITCH 14.0f
#define FLAG_H 26.0f             /* a spicy card's flag */
#define FLAG_SIZE ML_EM(21)
#define EASE_FOCUS 0.12          /* the menu's short ease: the highlight, the line */
#define EASE_LAND 0.32           /* the drawn card's growth (Emphasis) */

static int voting(const menu_online_view *v) { return mo_panel_now() == 1 && v->drawn < 0 && v->vote_ms > 0; }

/* the hand's rows: six or fewer in one row; more in two, the first the longer (7: 4 and 3, 11: 6 and 5). Cards keep
 * one size and sit from the left; Random, the server's last option, ends the hand */
static int row_len(int n, int r) { return n <= PER_ROW ? (r == 0 ? n : 0) : r == 0 ? (n + 1) / 2 : n / 2; }
static float col_w(float W) { return (W - 36 - (ML_COL_X1 + 36) - COL_GAP * (PER_ROW - 1)) / PER_ROW; }
/* a card's column: its left x (the tile's foot's left end, the name's start), its top */
static void card_at(float W, int n, int i, float *x, float *y)
{
    const int first = row_len(n, 0), r = i < first ? 0 : 1, c = r ? i - first : i;
    *x = ML_COL_X1 + 36 + (float)c * (col_w(W) + COL_GAP);
    *y = GRID_Y0 + (float)r * ROW_PITCH;
}
static int card_row(int n, int i) { return i < row_len(n, 0) ? 0 : 1; }
static int card_col(int n, int i) { return card_row(n, i) ? i - row_len(n, 0) : i; }

/* ---- the motion: each card's highlight eased to where it goes (ease-out over 120 ms; at once with reduced motion) */
static struct {
    char match[24];
    float lit[MO_OPTIONS];       /* 0..1 the highlight's progress (linear; eased when drawn) */
    int was_random[MO_OPTIONS];  /* the option was Random when the vote came (it turns up its course at the landing) */
    char random_words[MO_OPTIONS][48];   /* its track words then ("Any venue"): the drawn course's name replaces them at
                                          * CourseChosen, before the run has landed */
    int line_for;                /* the card the line shows (-1 none) */
    double line_at, last;        /* when it last changed; the last frame's clock */
} M = {.line_for = -1};

static float ease_out(float p) { p = p < 0 ? 0 : p > 1 ? 1 : p; return 1 - (1 - p) * (1 - p) * (1 - p); }

/* the pad: left / right in reading order (a row's end goes on to the next row), up / down to the other row's card
 * nearest the column, A votes. Returns the buttons it took */
uint32_t mv_update(uint32_t pressed)
{
    const menu_online_view *v = mo_view();
    if (!v || mo_panel_now() != 1)
        return 0;
    const uint32_t mine = MENU_BTN_OK | MENU_BTN_LEFT | MENU_BTN_RIGHT;
    if (!voting(v) || v->nopt <= 0)
        return pressed & mine;                         /* (the vote is over: the draw shows; A, left, right do nothing) */
    const int n = v->nopt;
    int f = mo_vote_focus();
    f = f < 0 || f >= n ? 0 : f;
    if ((pressed & MENU_BTN_LEFT) && f > 0)
        mo_vote_focus_set(f - 1);
    else if ((pressed & MENU_BTN_RIGHT) && f < n - 1)
        mo_vote_focus_set(f + 1);
    else if (pressed & (MENU_BTN_UP | MENU_BTN_DOWN)) {
        const int r = card_row(n, f), to = (pressed & MENU_BTN_UP) ? r - 1 : r + 1;
        if (to < 0 || to > 1 || row_len(n, to) == 0)
            return pressed & mine;                     /* (past the grid's edge: the column's rows take it) */
        const int c = card_col(n, f), len = row_len(n, to);
        mo_vote_focus_set((to ? row_len(n, 0) : 0) + (c < len ? c : len - 1));
        return pressed & (mine | MENU_BTN_UP | MENU_BTN_DOWN);
    } else if (pressed & MENU_BTN_OK) {
        char a[8];
        snprintf(a, sizeof a, "%d", f);
        mo_act(MO_ACT_VOTE, a);
    }
    return pressed & mine;
}
int mv_owns(int id)
{
    const menu_online_view *v = mo_view();
    return v && id >= HIT_CARD && id < HIT_CARD + v->nopt && voting(v);
}
void mv_hover(int id)
{
    if (mv_owns(id))
        mo_vote_focus_set(id - HIT_CARD);
}
void mv_click(int id)
{
    if (!mv_owns(id))
        return;
    char a[8];
    snprintf(a, sizeof a, "%d", id - HIT_CARD);
    mo_vote_focus_set(id - HIT_CARD);
    mo_act(MO_ACT_VOTE, a);
}

/* the card's words: the course's name big (RANDOM for Random), its venue small (Random: what it draws from, the
 * card's own words as they came with the vote) */
static void names(const mo_option *o, int i, int random, char *big, int bn, char *small, int sn)
{
    if (random || o->course < 0)
        snprintf(big, (size_t)bn, "RANDOM"), ml_caps(M.random_words[i][0] ? M.random_words[i] : o->track, small, sn);
    else if (o->venue[0])
        ml_caps(o->track, big, bn), ml_caps(o->venue, small, sn);
    else
        ml_caps(o->track, big, bn), small[0] = 0;
}

/* a leaning flag (the mode's): the warning colour, its word dark in the display face; x its left at mid-height, y its
 * middle; its width */
static float flag(float x, float y, const char *word, float h, float size, float a)
{
    const float w = mui_text_width(MENU_DISPLAY, word, size) + h * 0.8f;
    mui_plate(x, y - h / 2, x + w, y + h / 2, ml_alpha(ML_WARN, a));
    mui_text(x + h * 0.4f, y, MENU_DISPLAY, word, size, ml_alpha(TC(MENU_BLACK), a));
    return w;
}

/* the soft dark fade behind the grid: dark inside the box, to nothing over `feather` outside it (no edge, no box) */
static void shade(float x0, float y0, float x1, float y1, float feather, uint32_t rgba)
{
    if (menu_gx_mask_pass || !(rgba & 0xFF))
        return;
    const float X[4] = {x0 - feather, x0, x1, x1 + feather}, Y[4] = {y0 - feather, y0, y1, y1 + feather};
    menu_gx_vert v[36];
    int n = 0;
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            const int ci[4] = {i, i + 1, i + 1, i}, cj[4] = {j, j, j + 1, j + 1};
            for (int k = 0; k < 4; k++) {
                const int in = ci[k] >= 1 && ci[k] <= 2 && cj[k] >= 1 && cj[k] <= 2;
                v[n++] = (menu_gx_vert){mui_efb_x(X[ci[k]]), mui_efb_y(Y[cj[k]]), -0.5f, in ? rgba : rgba & 0xFFFFFF00u, 0, 0};
            }
        }
    menu_gx_draw(MENU_GX_QUADS, v, n, 0);
}

/* the votes along the tile's foot: a green tick a vote, the player's own white and first; past what fits, ticks and
 * the count */
static void ticks(float x, float y1, float w, int votes, int mine, float a)
{
    if (votes <= 0)
        return;
    const float ty = y1 - 9 - TICK_H / 2;
    const int fit = (int)((w * 0.62f) / TICK_PITCH);
    const int shown = votes <= fit ? votes : fit - 2 > 1 ? fit - 2 : 1;
    float tx = x + 10 + (y1 - ty) * MT.plate_lean;     /* (inside the leaning edge) */
    for (int k = 0; k < shown; k++, tx += TICK_PITCH)
        mui_plate(tx, ty - TICK_H / 2, tx + TICK_W, ty + TICK_H / 2, ml_alpha(mine && k == 0 ? TC(MENU_WHITE) : TC(MENU_ACCENT), a));
    if (shown < votes) {
        char t[16];
        snprintf(t, sizeof t, "%d", votes);
        mui_text(tx + 4, ty, MENU_DISPLAY, t, ML_EM(24), ml_alpha(TC(MENU_ACCENT), a));
    }
}

/* ---- the line under the grid: the card looked at, in one slim leaning strip with the green mark at its left; no
 * headings. A plain card: its laps, the player's best on the course (none: nothing); a spicy card: its flag, its
 * mode's sentence (made shorter with three dots before anything else gives way), its laps when it has a lap count;
 * Random: what it draws from (its card's track words). Never who voted. The data the old panel showed stays on mo_option
 * (mode, laps, about, rules, line[], quick_play) and the view (votes, voted / voters) ---- */
static void time_words(char *out, size_t n, uint32_t t)
{
    snprintf(out, n, "%u'%02u\"%03u", t >> 20 & 0xFFu, t >> 12 & 0xFFu, t & 0xFFFu);
}
static void detail_line(const menu_online_view *v, int f, int random, float W, float a)
{
    const mo_option *o = &v->opt[f];
    const float x0 = ML_COL_X1 + 36, x1 = W - 36, y = LINE_Y, h = LINE_H;
    char laps[24] = "", best[24] = "", badge[32] = "";
    if (o->laps > 0)
        snprintf(laps, sizeof laps, "%d LAP%s", o->laps, o->laps == 1 ? "" : "S");
    const int spicy = o->badge[0] != 0;
    if (spicy)
        ml_caps(o->badge, badge, sizeof badge);
    /* the best: the player's own fastest stored ghost of the course (the ghost store, menu_timeattack.h: what TIME
     * ATTACK's GHOST calls Best; the save's record table would show the game's made-up records of a new save). It
     * knows no stats pack and no mode, so it is the plain course's best: a spicy card shows none */
    if (!spicy && !random && o->course >= 0 && menu_timeattack_ghosts) {
        mta_ghost g;
        int disc = 0;
        if (menu_timeattack_ghosts((uint32_t)o->course, &g, 1, &disc, 0) > 0 && g.time)
            time_words(best, sizeof best, g.time);
    }
    /* (Random: what it draws from, its card's own words as sent, "Any venue"; its about is the lobby mode's sentence,
     * which says nothing of the draw) */
    const char *about = spicy ? o->about : random ? (M.random_words[f][0] ? M.random_words[f] : o->track) : "";
    if (!laps[0] && !best[0] && !badge[0] && !about[0])
        return;
    mui_plate(x0, y - h / 2, x1, y + h / 2, ml_alpha(0x0B0D0BC8u, a));
    mui_plate(x0 + 10, y - h / 2 + 5, x0 + 16, y + h / 2 - 5, ml_alpha(TC(MENU_ACCENT), a));
    const float big = ML_EM(26), ui = ML_EM(25), dot = 22;
    float x = x0 + 36;
    /* the right side's parts first: what the sentence leaves them */
    float rest = 0;
    if (laps[0])
        rest += dot + mui_text_width(MENU_DISPLAY, laps, big);
    if (best[0])
        rest += dot + mui_text_width(MENU_UI, "YOUR BEST", ui) + 10 + mui_text_width(MENU_DISPLAY, best, big);
    int first = 1;
    if (badge[0]) {
        x += flag(x, y, badge, FLAG_H, FLAG_SIZE, a) + 14;
        first = 0;
    }
    if (about[0]) {
        char cut[200];
        const float room = x1 - 30 - x - rest;
        const float s = ml_fit_cut(MENU_UI, about, ui, ui, room, cut, sizeof cut);
        x += mui_text(x, y, MENU_UI, cut, s, ml_alpha(TC(MENU_WHITE), a));
        first = 0;
    }
    const uint32_t dim = ml_alpha(TC(MENU_DIM), a);
    if (laps[0]) {
        if (!first)
            mui_text_align(x + dot / 2, y, MENU_UI, "\xC2\xB7", ui, 2, dim), x += dot;
        x += mui_text(x, y, MENU_DISPLAY, laps, big, ml_alpha(TC(MENU_WHITE), a));
        first = 0;
    }
    if (best[0]) {
        if (!first)
            mui_text_align(x + dot / 2, y, MENU_UI, "\xC2\xB7", ui, 2, dim), x += dot;
        x += mui_text(x, y, MENU_UI, "YOUR BEST", ui, dim) + 10;
        mui_text(x, y, MENU_DISPLAY, best, big, ml_alpha(TC(MENU_WHITE), a));
    }
}

void mv_draw(float a, float aspect, uint32_t picture_width)
{
    const menu_online_view *v = mo_view();
    if (!v || v->nopt <= 0)
        return;
    const float W = mui_width();
    const int n = v->nopt > MO_OPTIONS ? MO_OPTIONS : v->nopt, vote = voting(v);
    const double now = mo_now();
    const float dt = M.last > 0 && now > M.last && now - M.last < 0.25 ? (float)(now - M.last) : 0;
    M.last = now;
    if (strcmp(M.match, v->vote_match)) {              /* a new vote: Random's cards noted while they are Random */
        snprintf(M.match, sizeof M.match, "%s", v->vote_match);
        for (int i = 0; i < MO_OPTIONS; i++)
            M.was_random[i] = i < n && v->opt[i].course < 0, M.lit[i] = 0,
            snprintf(M.random_words[i], sizeof M.random_words[i], "%s", M.was_random[i] ? v->opt[i].track : "");
        M.line_for = -1;
    }
    /* the draw: the card its pointer stands on while it runs, then the drawn one, landed (0..1 over 320 ms) */
    const int drawn = v->drawn >= 0 && mo_vote_drawn_shown() ? v->drawn : -1, run = drawn >= 0 ? mo_vote_draw_lit() : -1;
    const float landed = drawn >= 0 && run < 0 ? mo_vote_draw_landed() : 0;
    int f = drawn >= 0 ? (run >= 0 ? run : drawn) : mo_vote_focus();
    f = f < 0 || f >= n ? 0 : f;
    const int reduced = opt_reduced();
    for (int i = 0; i < n; i++) {
        const float to = i == f ? 1.0f : 0.0f;
        const float step = reduced ? 1.0f : dt / (float)EASE_FOCUS;
        M.lit[i] = M.lit[i] < to ? fminf(to, M.lit[i] + step) : fmaxf(to, M.lit[i] - step);
    }
    const float cw = col_w(W), d = TILE_H * MT.plate_lean, tw = cw - d;
    const float gx0 = ML_COL_X1 + 36, gx1 = W - 36;
    const int rows = row_len(n, 1) ? 2 : 1;
    const float foot = GRID_Y0 + (float)rows * ROW_PITCH - ROW_GAP + (drawn < 0 ? 6 + LINE_H : 0);
    shade(gx0 + 24, GRID_Y0 + 8, gx1 - 24, foot - 16, 72, ml_alpha(0x0000006Cu, a));
    /* the tiles: the course pick's (its own flat frame, menu_2d.h); over a watched race the ground alone (the race's
     * overlay draws no track: as before) */
    m2_frame(aspect, picture_width);
    const cpk_band band = {gx0 - 40, GRID_Y0 - 40, gx1 + 40, foot + 40, a, 0, 1, 1};
    for (int i = 0; i < n; i++) {
        const mo_option *o = &v->opt[i];
        float x, y;
        card_at(W, n, i, &x, &y);
        const int random = o->course < 0 || (M.was_random[i] && !(i == drawn && landed > 0));
        const float grow = i == drawn ? 0.12f * ease_out(landed) : 0, fade = drawn >= 0 && i != drawn ? 0.62f * ease_out(landed) : 0;
        const float cx = x + cw / 2, cy = y + TILE_H / 2, s = 1 + grow;
        const cpk_tile t = {random || menu_gx_mask_pass || ml_watching() ? CPK_TILE_NONE : (uint32_t)o->course,
                            cx - (cw / 2) * s, cy - (TILE_H / 2) * s, cy + (TILE_H / 2) * s, tw * s, a * (1 - fade),
                            vote || drawn >= 0 ? ease_out(M.lit[i]) : 0, 0.22f, random ? "?" : NULL, ML_EM(60)};
        cpk_tile_draw(&t, &band, now);
    }
    mui_frame(aspect, picture_width);
    /* the words, the flags, the ticks; the pointer's regions and the driver's tree */
    mt_push("vote", MT_LIST, NULL, 0, MT_IF(vote, MT_OPEN));
    mt_list(n, 0);
    for (int i = 0; i < n; i++) {
        const mo_option *o = &v->opt[i];
        float x, y;
        card_at(W, n, i, &x, &y);
        const int random = o->course < 0 || (M.was_random[i] && !(i == drawn && landed > 0));
        const float grow = i == drawn ? 0.12f * ease_out(landed) : 0, fade = drawn >= 0 && i != drawn ? 0.62f * ease_out(landed) : 0;
        const float ca = a * (1 - fade), s = 1 + grow, lit = ease_out(M.lit[i]);
        const float ty0 = y + TILE_H / 2 - (TILE_H / 2) * s, ty1 = y + TILE_H / 2 + (TILE_H / 2) * s, tx = x + cw / 2 - (cw / 2) * s;
        const int mine = v->vote_mine == i;
        ticks(tx, ty1, tw * s, o->votes, mine, ca);
        if (o->badge[0]) {                             /* the mode's flag on the tile's top edge */
            char b[32];
            ml_caps(o->badge, b, sizeof b);
            flag(tx + d * s + 8, ty0, b, FLAG_H, ml_fit(MENU_DISPLAY, b, FLAG_SIZE, tw * s - 24), ca);
        }
        char big[64], small[48];
        names(o, i, random, big, sizeof big, small, sizeof small);
        const float ns = ml_fit(MENU_DISPLAY, big, NAME_SIZE * (1 + grow * 1.25f), cw * s - 12);
        const float ny = ty1 + NAME_DY, nw = mui_text_width(MENU_DISPLAY, big, ns);
        if (lit > 0.004f && (vote || drawn >= 0))      /* the highlight: the name on the green plate, dark */
            mui_plate(tx - 4, ny - 19, tx + nw + 14, ny + 19, ml_alpha(TC(MENU_ACCENT), ca * lit));
        if (lit < 0.996f || !(vote || drawn >= 0))
            mui_text(tx + 4, ny, MENU_DISPLAY, big, ns, ml_alpha(TC(MENU_WHITE), ca * (vote || drawn >= 0 ? 1 - lit : 1)));
        if (lit > 0.004f && (vote || drawn >= 0))
            mui_text(tx + 4, ny, MENU_DISPLAY, big, ns, ml_alpha(TC(MENU_BLACK), ca * lit));
        if (small[0])
            mui_text(tx + 4, ty1 + VENUE_DY, MENU_UI, small, ml_fit(MENU_UI, small, VENUE_SIZE, cw * s - 12), ml_alpha(TC(MENU_DIM), ca));
        if (vote)
            mui_hit(HIT_CARD + i, x - 4, y - 8, x + cw + 4, y + TILE_H + LABEL_H);
        /* the driver's tree: a card by its place in the vote; its course's name the label, its venue the value */
        mt_node(mt_k("%d", i + 1), MT_CARD, big, vote ? HIT_CARD + i : 0,
                MT_IF(vote && i == f, MT_FOCUSED) | MT_IF(mine, MT_CHECKED) | MT_IF(i == drawn, MT_SELECTED)
                    | MT_IF(!vote, MT_DISABLED), small);
        mui_tree_rect(x, y, x + cw, y + TILE_H + LABEL_H);
    }
    mt_pop();
    /* the line: the card looked at, eased in as the focus moves to it; none during the draw */
    if (drawn < 0) {
        if (M.line_for != f)
            M.line_for = f, M.line_at = now;
        const float la = reduced ? 1 : ease_out((float)((now - M.line_at) / EASE_FOCUS));
        detail_line(v, f, M.was_random[f] || v->opt[f].course < 0, W, a * la);
    }
}
