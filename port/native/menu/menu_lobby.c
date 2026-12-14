/* menu_lobby.c: the lobby page C (README.md "The lobby page C and the course vote D2"; the owner's stills
 * qp-mockups R-C-lobby-racing.png). Flat on menu_ui in 1080ths, Direction D: pure white words, true black, one green
 * plate a screen. A short title top left (it ends before Now playing); one column on the left: the course, the status
 * plate, the lap and the leader, the rows READY, CPU RACERS, RULES (a custom lobby's host: EDIT RULES, START RACE),
 * then the roster NEXT RACE and RACING on a scrolling list. The race stays clear on the right; the course vote's strip
 * (menu_vote.c) and the lobby's rules (RULES) are drawn there, clear of Now playing and the chat box's corner.
 * Only the server's data is shown: where it sends nothing the place stays blank.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menu.h"
#include "menu_glyph.h"
#include "menu_internal.h"
#include "menu_online.h"
#include "menu_social.h"
#include "menu_custom.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_lobby.h"
#include "menu_lobby_words.h"
#include "menu_tree.h"
#include "menu_replays.h"
#include "sim_image.h"
#include "gfx.h"

/* the page's pointer regions (menu.c's hit ids, 0x9A00-0x9AFF: menu_online.c's are 0x9700.., the vote's 0x9A80..) */
#define HIT_ROW 0x9A00           /* + a column row */
#define HIT_ROSTER 0x9A10        /* + a roster row (its place in the list) */
#define HIT_ROSTER_END 0x9A70
#define HIT_KICK 0x9AF0          /* the focused member's Kick (a custom lobby's host) */
#define HIT_TEAM 0x9AF1          /* the focused member's team, the next */
#define HIT_PLATE 0x9AF2         /* the status plate when it is an act (REJOIN) */
#define HIT_RULES_BOX 0x9AF3     /* the rules' panel (its scroll) */

enum { R_READY = 1, R_CPU, R_RULES, R_EDIT, R_START, R_WATCH };
#define RH 36.0f                 /* a column row (48 px at 1440) */
#define LH 34.5f                 /* a roster row (46 px) */
#define HEAD_H 31.5f             /* NEXT RACE n, RACING n */

static struct {
    int focus;                   /* 0..nk-1 the rows, nk.. the roster; -1 none yet */
    int rules_open;
    mui_scroll roster, rules;
    int inited;
    int kinds[6], nk;
    int list[MO_PLAYERS], nlist, nnext;
    int rows_most;               /* the roster's rows that fit the column at the page's foot (as last laid out) */
    float rh;                    /* the roster's height as drawn: eased to its rows' (the list grows and shrinks smoothly) */
    double rh_at;                /* ... the clock it was eased at (mo_now) */
    float rv0, rv1;              /* the roster's view (y), as last drawn */
    float bx0, by0, bx1, by1;    /* the rules' panel, as last drawn (0 none) */
    int drag;                    /* the pointer drags: 1 the roster, 2 the rules */
    int ptr_was;
    int col_pad;                 /* over the course vote: the column's rows have the pad (up or down past the cards'
                                  * grid; left or right gives it back), so A is the focused row's, not a card's vote */
    double now;
} L = {.focus = -1, .rows_most = 15};

/* ==== shared pieces ==== */
static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
uint32_t ml_alpha(uint32_t rgba, float a)
{
    const float k = clampf(a, 0, 1) * (float)(rgba & 0xFFu);
    return (rgba & 0xFFFFFF00u) | (uint32_t)(k + 0.5f);
}
float ml_fit(int face, const char *s, float size, float w)
{
    const float t = mui_text_width(face, s, size);
    return t > w && t > 0 ? size * w / t : size;
}
void ml_caps(const char *s, char *o, int n)
{
    int i = 0;
    for (; s[i] && i < n - 1; i++)
        o[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    o[i] = 0;
}
/* a word to fit w: its size made smaller down to `least` (the stills' smallest for the place), then cut with an
 * ellipsis at that size: never run over its neighbour, never smaller than the still. Its size; the words in out */
float ml_fit_cut(int face, const char *s, float size, float least, float w, char *out, int n)
{
    snprintf(out, (size_t)n, "%s", s);
    const float f = ml_fit(face, s, size, w);
    if (f >= least || w <= 0)
        return f >= least ? f : least;
    int len = (int)strlen(out);
    while (len > 0) {
        do
            len--;
        while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80);   /* (a whole UTF-8 letter at a time) */
        while (len > 0 && out[len - 1] == ' ')
            len--;
        char t[96];
        snprintf(t, sizeof t, "%.*s...", len, out);   /* (the menu's glyphs have no U+2026) */
        if (mui_text_width(face, t, least) <= w || len == 0) {
            snprintf(out, (size_t)n, "%s", t);
            return least;
        }
    }
    return least;
}

void ml_chip(float x, float y, float h, const char *word, float size, uint32_t body, uint32_t ink, float a)
{
    const float w = mui_text_width(MENU_UI, word, size) + h * 0.5f;
    mui_rrect(x, y, x + w, y + h, 3, ml_alpha(body, a));
    mui_text(x + h * 0.25f, y + h / 2, MENU_UI, word, size, ml_alpha(ink, a));
}
void ml_emblem(uint32_t key, float x, float y, float s, float a)
{
    const menu_gx_image im = mo_emblem_image(key);
    if (im && !menu_gx_mask_pass)
        menu_gx_image_rect(mui_efb_x(x), mui_efb_y(y), mui_efb_x(x + s), mui_efb_y(y + s), im, NULL,
                           ml_alpha(0xFFFFFFFFu, a));
}
float ml_name_row(float x, float cy, float x1, float emb, uint32_t pic, const char *name, float em, int me, uint32_t ink,
                  float a, float *nx, char *drawn, int n)
{
    if (pic)
        ml_emblem(pic, x, cy - emb / 2, emb, a);
    const float n0 = x + emb + 7.5f;
    char own[96], *cut = drawn && n > 0 ? drawn : own;
    const float s = ml_fit_cut(MENU_UI, name, ML_EM(em), ML_EM(em) * 0.8f, x1 - n0, cut, drawn && n > 0 ? n : (int)sizeof own);
    const float nw = cut[0] ? mui_text_width(MENU_UI, cut, s) : 0;
    if (me)                                       /* the player's mark: the gold bar under their name */
        mui_rect(n0, cy + em * 0.3f, n0 + nw, cy + em * 0.3f + 2.25f, ml_alpha(ML_GOLD, a));
    mui_text(n0, cy, MENU_UI, cut, s, ink);
    if (nx)
        *nx = n0;
    return nw;
}
/* THE FACE OF A PLAYER (render1-vk140: one rule for every list: the lobby column, the watch's, the Quick Play card, Social):
 * their avatar where the server shows avatars (only one SHOWN draws: none, hidden or on its way is no face), else their
 * machine's emblem (a server from before avatars); 0 none (each list draws "none" its own way: an empty place, Social a
 * letter) */
uint32_t ml_face(const menu_online_view *v, uint32_t avatar, int avatar_state, uint32_t emblem)
{
    if (v && v->avatars)
        return avatar_state == MO_AVATAR_SHOWN ? avatar : 0;
    return emblem;
}

/* the lists' scroll bar and pointer (the roster's, the rules'): the shared bar (menu_ui.h "a scroll bar", native/
 * scrollbars) drawn by mui_scroll_draw_bar; its drag and paging reach the list through mui_scroll_update. Here only
 * what the bar leaves: the wheel over the list and a drag of the list itself */
void ml_scroll_bar(mui_scroll *s, int input, float x0, float y0, float x1, float y1, float px, float py, int press,
                   int held, float wheel, double now, float a)
{
    if (!input) {
        mui_scroll_draw_bar(s, x1 - 9, y0, y1, a);
        return;
    }
    const int over = px >= x0 && px < x1 - 9 - MUI_BAR_HIT_W / 2 && py >= y0 && py < y1;   /* (the bar's own: its) */
    if (wheel != 0 && over)
        mui_scroll_wheel(s, wheel);
    if (press && over && s->content > s->view)
        mui_scroll_pointer(s, py, 1, 1, now);
    else if (s->dragging)
        mui_scroll_pointer(s, py, 0, held, now);
}

/* ==== the drawn states (menu_lobby.h) ==== */
void ml_ring(float cx, float cy, float r, float w, float from, float to, uint32_t rgba)
{
    if (to - from <= 0.0005f || r <= 0)
        return;
    const int n = (int)ceilf(56 * (to - from)) + 1;
    const float over = w * 0.04f / r;                  /* (each piece a hair past its ends: no notch at the joins) */
    for (int i = 0; i < n; i++) {
        const float t0 = (from + (to - from) * (float)i / (float)n) * 6.2831853f - (i ? over : 0);
        const float t1 = (from + (to - from) * (float)(i + 1) / (float)n) * 6.2831853f + (i + 1 < n ? over : 0);
        mui_line(cx + r * sinf(t0), cy - r * cosf(t0), cx + r * sinf(t1), cy - r * cosf(t1), w, rgba);
    }
}
void ml_timer(float cx, float cy, float r, float w, float left, int parts, uint32_t track, uint32_t ink)
{
    left = clampf(left, 0, 1);
    if (parts <= 0) {
        ml_ring(cx, cy, r, w, 0, 1, track);
        ml_ring(cx, cy, r, w, 1 - left, 1, ink);
        return;
    }
    for (int i = 0; i < parts; i++) {                  /* an estimate: dashes, those left in ink */
        const float a0 = ((float)i + 0.14f) / (float)parts, a1 = ((float)i + 0.86f) / (float)parts;
        ml_ring(cx, cy, r, w, a0, a1, a0 >= 1 - left - 0.0001f ? ink : track);
    }
}
void ml_pip(float x, float cy, float s, int on, uint32_t ink, uint32_t empty, float k)
{
    if (on)
        mui_rrect(x, cy - s / 2, x + s, cy + s / 2, s / 2, ink);
    else {
        const float w = fmaxf(2.0f, s * 0.14f);
        ml_ring(x + s / 2, cy, s / 2 - w / 2, w, 0, 1, ml_alpha(empty, k));
    }
}
float ml_seats(float x, float cy, float s, float gap, int filled, int total, double now, uint32_t ink, uint32_t empty, float a)
{
    /* the driver's tree: a list of pips (under the caller's node: READY's, the vote's, the seats the lobby waits for),
     * each by its place, checked when filled */
    mt_push("pips", MT_LIST, NULL, 0, 0);
    mt_list(total, 0);
    for (int i = 0; i < total; i++) {
        const float x0 = x + (float)i * (s + gap);
        mt_node(mt_k("%d", i), MT_PIP, NULL, 0, MT_IF(i < filled, MT_CHECKED), NULL);
        mui_tree_rect(x0, cy - s / 2, x0 + s, cy + s / 2);
        const int next = i == filled && now >= 0;      /* the seat the lobby waits for: it breathes */
        const float beat = next ? 0.5f + 0.5f * sinf((float)fmod(now, 1.6) / 1.6f * 6.2831853f) : 0;
        ml_pip(x0, cy, s, i < filled, ml_alpha(ink, a), ml_alpha(next ? ink : empty, a), next ? 0.45f + 0.55f * beat : 1);
        if (next)
            mui_rrect(x0 + s * (0.5f - 0.13f * beat), cy - s * 0.13f * beat, x0 + s * (0.5f + 0.13f * beat), cy + s * 0.13f * beat,
                      s * 0.13f * beat, ml_alpha(ink, a * beat));
    }
    mt_pop();
    return total > 0 ? (float)total * (s + gap) - gap : 0;
}
void ml_results_clock(int left_ms, int total_ms, float aspect, uint32_t picture_width)
{
    const float W = mui_frame(aspect, picture_width);
    const float cap = menu_label_cap(MENU_UI, 34), gw = menu_button_glyph_width(MENU_BTN_OK, cap);
    const float r = fminf(34, fmaxf(gw, cap * 1.3f) * 0.5f + 13), cx = W - 54 - r, cy = 1080 - 54 - r;
    mui_rrect(cx - r - 12, cy - r - 12, cx + r + 12, cy + r + 12, r + 12, 0x000000E6u);   /* (true black, as the hint row's band) */
    ml_timer(cx, cy, r, 6, total_ms > 0 ? (float)left_ms / (float)total_ms : 0, 0, ML_OUTLINE, TC(MENU_WHITE));
    menu_button_glyph(MENU_BTN_OK, cx - gw / 2, cy, cap, 1);
}

/* the lobby's world changes by the one world change (app/app_sceneload.h app_world_change), never by a transition of the
 * page's own */

/* ==== the page's state ==== */
static void init(void)
{
    if (L.inited)
        return;
    mui_scroll_init(&L.roster, LH, 0);
    mui_scroll_init(&L.rules, 34.5f, 0);
    L.inited = 1;
}
static int s_leaving;   /* B held filled over the watch: the race hands back (app_replays_quit), then the page leaves */
static int s_leave_after;   /* ... for the page, once it is back (menu.c menu_show_lobby: ml_watch_leave_take) */
static int s_left;          /* a SPECTATED race set aside by watch_left (START or B held): no more presses over it */
void ml_enter(void)
{
    init();
    s_leaving = 0, s_leave_after = 0;              /* (a leave asked from a watch is taken before: menu_show_lobby) */
    L.focus = -1, L.rules_open = 0, L.drag = 0, L.col_pad = 0;
    L.roster.offset = L.roster.target = 0;
}

/* ==== over a watched race (README.md "The lobby page C over a watched race"): the menu is off, the game's spectator
 * watches the lobby's race; the column is drawn over it (menu.c's race overlay) and takes the pad's rows, A, L R, X and
 * START, the spectator's controls the rest (one arrangement: app_padowner.c R_WATCH), X its Full view ==== */
static int s_watch, s_full;
static int watching(void) { return s_watch; }
/* the racer the column marks followed: the view's (the one answer, sim_image.h sim_seat_view) while the lobby's race is
 * the one shown (a watch); none over the menu's race (render1-vk142: the lobby's own follow went into the menu's camera
 * there, which then followed an unrelated machine of the menu's race) */
static int followed_seat(void) { return watching() ? sim_seat_view() : -1; }
int ml_followed_seat(void) { return followed_seat(); }
/* A (or L R: racer_step, the chat's VIEW) on a racer: the spectator follows it while the lobby's race is watched (its own follow, the
 * one writer of the view's racer); over the menu's race the lobby's race is not shown: nothing follows */
void ml_follow_racer(int seat)
{
    if (watching() && seat >= 0)
        mrb_ask_follow((uint32_t)seat);
}
static void follow_set(int seat) { ml_follow_racer(seat); }

static int row_kinds(const menu_online_view *v, int *k)
{
    int n = 0;
    /* SPECTATE (the owner, 2026-11-28: a lobby joined mid-race lands on its column over the menu's race; 2026-11-29: "Why
     * is watch the race a checkbox?", "why is it simply not called Spectate?"): an action row, first while the lobby's
     * race runs without the player, on the column over the menu's race only. A: the race spectated. The way back is
     * START on the spectating column ("START Lobby", as from the drive), or B held out of the lobby */
    if ((v->can_watch || v->watch_race) && !ml_watching())
        k[n++] = R_WATCH;
    k[n++] = R_READY;
    if (v->cpu_any)
        k[n++] = R_CPU;
    k[n++] = R_RULES;
    if (v->custom && v->host_can_edit)
        k[n++] = R_EDIT, k[n++] = R_START;
    return n;
}
/* The roster: the lobby's players by name, in the area of the lobby's seats (the owner, 2026-11-20: "Every player is a
 * slot in those 30 ... CPUs don't count"; then, 2026-11-29, on try copy 9: "Anywhere where the game shows the seat #. I
 * would prefer we remove it. The box as well around empty slots": no number and no empty box; the heads' counts say how
 * many). A row a member, each player once: the race's racers first, in live places (a racer who also races the next
 * race is that one row), then the members who race the next race (joined since the match began). A CPU takes no row.
 * Two columns of half the lobby's room each, filled down the first, then the second (ml_name_row draws each name). */
#define SLOT_H 27.0f
static int roster_list(const menu_online_view *v, int *list, int *nnext)
{
    int n = 0, nx = 0;
    for (int i = 0; i < v->nplayer && n < MO_PLAYERS; i++)
        if (v->player[i].racing && v->player[i].id[0])
            list[n++] = i;
    const int nr = n;
    for (int i = 0; i < v->nplayer && n < MO_PLAYERS; i++) {
        if (!v->player[i].next_race || !v->player[i].id[0])
            continue;
        nx++;
        int seen = 0;
        for (int k = 0; k < nr && !seen; k++)
            seen = !strcmp(v->player[list[k]].id, v->player[i].id);
        if (!seen)
            list[n++] = i;
    }
    *nnext = nx;
    return n;
}
/* the rows a column: one column while the names fit it at the page's foot; past that two balanced columns (30: 15 +
 * 15, 19: 10 + 9), filled down the first then the second (more than two columns' worth: the list scrolls) */
static int roster_per_col(void)
{
    const int most = L.rows_most > 0 ? L.rows_most : 1;
    const int n = L.nlist <= most ? L.nlist : (L.nlist + 1) / 2;
    return n > 0 ? n : 1;
}
/* a slot's top in the list's content, and the content's height */
static float roster_top(int k) { return HEAD_H + (float)(k % roster_per_col()) * SLOT_H; }
static float roster_content(void) { return HEAD_H + (float)roster_per_col() * SLOT_H; }

static void refresh(const menu_online_view *v)
{
    L.nk = row_kinds(v, L.kinds);
    L.nlist = roster_list(v, L.list, &L.nnext);
}
static int followed_index(const menu_online_view *v)
{
    const int seat = followed_seat();
    for (int k = 0; k < L.nlist; k++)
        if (seat >= 0 && v->player[L.list[k]].racing && v->player[L.list[k]].seat == seat)
            return k;
    return -1;
}
/* L R (the column's, and its Full view's: ml_watch_update): the racer `by` places before or after the one followed. While
 * the lobby's race is watched, every racer the spectator may follow, in the race's order, CPUs too: the same step as the
 * D-pad's right and left (menu_replaybar.c mrb_racer_by, the core's spectator::ByRank), the focus on that racer's row
 * when it has one. (lobby-0731: L R stepped the roster's rows alone, and a CPU takes no row: with one player racing
 * among CPUs they followed nobody new.) Over the menu's race (nothing is followed there) or before the watched race's
 * order is known: the roster's racers, the focus moved */
static void racer_step(const menu_online_view *v, int by)
{
    const uint32_t seat = watching() ? mrb_racer_by(by) : 0xFFFFFFFFu;
    if (seat != 0xFFFFFFFFu) {
        follow_set((int)seat);
        for (int k = 0; k < L.nlist; k++)
            if (v->player[L.list[k]].racing && v->player[L.list[k]].seat == (int)seat)
                L.focus = L.nk + k;
        return;
    }
    const int f = followed_index(v);
    int k = f >= 0 ? f : L.focus >= L.nk ? L.focus - L.nk : by > 0 ? -1 : L.nlist;
    do
        k += by;
    while (k >= 0 && k < L.nlist && !(v->player[L.list[k]].racing && v->player[L.list[k]].seat >= 0));
    if (k >= 0 && k < L.nlist)
        L.focus = L.nk + k, follow_set(v->player[L.list[k]].seat);
}
static void roster_show(int k)                     /* the pad's focus kept in the view */
{
    const float t = roster_top(k), view = L.rv1 - L.rv0;
    if (view <= 0)
        return;
    const float head = k % roster_per_col() == 0 ? HEAD_H : 0;
    if (t - head < L.roster.target)
        L.roster.target = t - head;
    else if (t + SLOT_H > L.roster.target + view)
        L.roster.target = t + SLOT_H - view;
}

static void row_act(const menu_online_view *v, int kind)
{
    switch (kind) {
    case R_READY: mo_act(MO_ACT_READY, v->my_vote ? "0" : "1"); break;
    case R_CPU: mo_act(MO_ACT_CPU, v->my_cpu ? "0" : "1"); break;
    case R_RULES:
        L.rules_open = !L.rules_open;
        L.rules.offset = L.rules.target = 0;
        break;
    case R_EDIT: mcl_edit_open(L.now); break;
    case R_START: mo_act(MO_ACT_START_RACE, 0); break;
    case R_WATCH:
        fprintf(stderr, "menu lobby: SPECTATE: the lobby's race watched%s\n", v->watch_race ? " (asked already)" : "");
        mo_act(MO_ACT_WATCH_RACE, "1");
        break;
    }
}
static void roster_act(const menu_online_view *v, int k)
{
    const mo_player *p = &v->player[L.list[k]];
    if (v->custom && v->teams > 0 && p->team_changes) {
        fprintf(stderr, "menu lobby: %s's team: the next (was %s)\n", p->name, p->team_word);
        mo_act(MO_ACT_NEXT_TEAM, p->id);
    } else if (p->racing && p->seat >= 0)
        follow_set(p->seat);
    else if (p->me)
        follow_set(-1);
}

/* ==== the update ==== */
int ml_update(double now, uint32_t pressed, uint32_t held, double dt)
{
    init();
    L.now = now;
    (void)held;                                        /* (B held: menu_online.c's) */
    const menu_online_view *v = mo_view();
    if (!v || !v->in_lobby)
        return MO_STAY;
    refresh(v);
    const int pn = mo_panel_now();
    {   /* the pointer's share: the lists' wheel and drag (hover and clicks come through menu.c's regions) */
        float px, py, wheel;
        int valid, ph;
        mo_pointer_peek(&px, &py, &valid, &ph, &wheel);
        const int press = valid && (ph & 1) && !(L.ptr_was & 1);
        L.ptr_was = valid ? ph : 0;
        if (!valid)
            px = py = -1e6f, wheel = 0;
        ml_scroll_bar(&L.roster, 1, ML_COL_X0, L.rv0, ML_COL_X1, L.rv1, px, py, press, ph & 1, wheel, now, 1);
        if (L.rules_open && L.by1 > L.by0)
            ml_scroll_bar(&L.rules, 1, L.bx0, L.by0, L.bx1, L.by1, px, py, press, ph & 1, wheel, now, 1);
    }
    mui_scroll_update(&L.roster, 0, dt);
    mui_scroll_update(&L.rules, 0, dt);
    if ((pressed & MENU_BTN_START) && v->can_rejoin) {
        fprintf(stderr, "menu lobby: REJOIN: back into the race left\n");
        mo_act(MO_ACT_REJOIN, 0);
    } else if (pressed & MENU_BTN_START)
        mo_act(MO_ACT_READY, v->my_vote ? "0" : "1");
    if (pn != 1)
        L.col_pad = 0;
    else {
        /* the vote's: A, left, right; up, down inside its grid. Up or down past the grid's edge moves the column's focus
         * and the column keeps the pad: A is then the focused row's (CPU RACERS, READY, a racer), as the hints say, and
         * up, down stay the column's; left or right gives the pad back to the cards (that press moves no card). Before, A
         * always went to the vote: a press on CPU RACERS over the vote cast a vote for the card looked at, and after the
         * vote's end did nothing (0.7.0). (A without the step into the column stays the vote's, also after its end: an A
         * pressed late for a card never ticks a row.) */
        uint32_t to_vote = pressed;
        if (L.col_pad && (pressed & (MENU_BTN_LEFT | MENU_BTN_RIGHT))) {
            L.col_pad = 0;
            pressed &= ~(uint32_t)(MENU_BTN_LEFT | MENU_BTN_RIGHT);
            to_vote = 0;
        } else if (L.col_pad)
            to_vote &= ~(uint32_t)(MENU_BTN_OK | MENU_BTN_UP | MENU_BTN_DOWN);
        const uint32_t took = mv_update(to_vote);
        if ((to_vote & (MENU_BTN_UP | MENU_BTN_DOWN)) && !(took & (MENU_BTN_UP | MENU_BTN_DOWN)))
            L.col_pad = 1;                             /* (past the grid's edge: the column's rows take it) */
        pressed &= ~took;
    }
    if ((pressed & MENU_BTN_BACK) && L.rules_open)
        L.rules_open = 0;                              /* (B: the rules shut; held on, the lobby is left) */
    const int total = L.nk + L.nlist;
    if (L.focus < 0 || L.focus >= total) {             /* the followed racer's row, else READY */
        const int f = followed_index(v);
        L.focus = f >= 0 ? L.nk + f : 0;
    }
    if ((pressed & MENU_BTN_UP) && L.focus > 0)
        L.focus--;
    else if ((pressed & MENU_BTN_DOWN) && L.focus < total - 1)
        L.focus++;
    else if (pressed & MENU_BTN_OK) {
        if (L.focus < L.nk)
            row_act(v, L.kinds[L.focus]);
        else
            roster_act(v, L.focus - L.nk);
    } else if ((pressed & (MENU_BTN_CLEFT | MENU_BTN_CRIGHT)) && L.focus >= L.nk && v->custom &&
               v->player[L.list[L.focus - L.nk]].kickable) {
        const mo_player *p = &v->player[L.list[L.focus - L.nk]];   /* (the C-stick: X drives the menu's race) */
        fprintf(stderr, "menu lobby: kick %s (%s)\n", p->name, p->id);
        mo_act(MO_ACT_KICK, p->id);
    } else if (pressed & (MENU_BTN_L | MENU_BTN_R))   /* L R: the racer before, after, followed at once */
        racer_step(v, (pressed & MENU_BTN_R) ? 1 : -1);
    if ((pressed & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_L | MENU_BTN_R)) && L.focus >= L.nk)
        roster_show(L.focus - L.nk);
    return MO_STAY;
}

/* ==== the pointer (menu.c's regions) ==== */
int ml_owns(int id)
{
    const menu_online_view *v = mo_view();
    if (!v || !v->in_lobby)
        return 0;
    if (mv_owns(id))
        return 1;
    if (id >= HIT_ROW && id < HIT_ROW + L.nk)
        return 1;
    if (id >= HIT_ROSTER && id < HIT_ROSTER + L.nlist && id < HIT_ROSTER_END)
        return 1;
    if (id == HIT_KICK || id == HIT_TEAM)
        return L.focus >= L.nk && L.focus - L.nk < L.nlist;
    if (id == HIT_PLATE)
        return v->can_rejoin;
    return 0;
}
void ml_hover(int id)
{
    if (mv_owns(id)) {
        mv_hover(id);
        L.col_pad = 0;                                 /* (the pad's A follows what the pointer looked at last) */
        return;
    }
    if (id >= HIT_ROW && id < HIT_ROW + L.nk)
        L.focus = id - HIT_ROW, L.col_pad = 1;
    else if (id >= HIT_ROSTER && id < HIT_ROSTER + L.nlist)
        L.focus = L.nk + id - HIT_ROSTER, L.col_pad = 1;
}
void ml_click(int id)
{
    const menu_online_view *v = mo_view();
    if (!v || !ml_owns(id))
        return;
    if (mv_owns(id)) {
        mv_click(id);
        return;
    }
    if (L.roster.dragging && fabsf(L.roster.offset - L.roster.drag_offset) > 4)
        return;                                        /* (a drag, not a click) */
    if (id >= HIT_ROW && id < HIT_ROW + L.nk)
        L.focus = id - HIT_ROW, row_act(v, L.kinds[L.focus]);
    else if (id >= HIT_ROSTER && id < HIT_ROSTER + L.nlist)
        L.focus = L.nk + id - HIT_ROSTER, roster_act(v, id - HIT_ROSTER);
    else if (id == HIT_PLATE && v->can_rejoin) {
        fprintf(stderr, "menu lobby: REJOIN (the pointer): back into the race left\n");
        mo_act(MO_ACT_REJOIN, 0);
    } else if (id == HIT_KICK || id == HIT_TEAM) {
        const mo_player *p = &v->player[L.list[L.focus - L.nk]];
        if (id == HIT_KICK && p->kickable)
            fprintf(stderr, "menu lobby: kick %s (%s)\n", p->name, p->id), mo_act(MO_ACT_KICK, p->id);
        else if (id == HIT_TEAM && p->team_changes)
            mo_act(MO_ACT_NEXT_TEAM, p->id);
    }
}

/* ==== the hints ==== */
static int hints_of(const char *const **pairs, int n);
/* a hint's key word as the menu's buttons */
static uint32_t key_bits(const char *k)
{
    return !strcmp(k, "A") ? MENU_BTN_OK : !strcmp(k, "B") ? MENU_BTN_BACK : !strcmp(k, "X") ? MENU_BTN_X
         : !strcmp(k, "Y") ? MENU_BTN_Y : !strcmp(k, "C") ? MENU_BTN_CLEFT | MENU_BTN_CRIGHT
         : !strcmp(k, "L R") ? MENU_BTN_L | MENU_BTN_R : !strcmp(k, "START") ? MENU_BTN_START : 0;
}
static int hints_own(const char *const **pairs, int n);
int ml_hints(const char *const **pairs) { return hints_own(pairs, 0); }
/* (the column's hints, each offered only while the page takes its button: the pad's owner, app_padowner.c) */
static int hints_own(const char *const **pairs, int unused)
{
    (void)unused;
    const char *const *in;
    int n = hints_of(&in, 0);
    static const char *out[16];
    int k = 0;
    for (int i = 0; i < n && k < 7; i++) {
        const uint32_t b = key_bits(in[2 * i]);
        if (!b || menu_pad_hint(PO_MENU, b))
            out[2 * k] = in[2 * i], out[2 * k + 1] = in[2 * i + 1], k++;
        /* X Drive after the first (the owner, 2026-11-28: the lobby's wait is the menu's race, X drives it as on the main
         * page: menu.c "Driving in the lobby"), whenever the column takes it */
        if (i == 0 && n < 6 && menu_lobby_drive_may() && menu_pad_hint(PO_MENU, MENU_BTN_X))
            out[2 * k] = "X", out[2 * k + 1] = "Drive", k++;
    }
    *pairs = out;
    return k;
}
static int hints_of(const char *const **pairs, int unused)
{
    (void)unused;
    static const char *const h_vote[] = {"A", "Vote", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    static const char *const h_row[] = {"A", "Change", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    static const char *const h_open[] = {"A", "Open", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    static const char *const h_spectate[] = {"A", "Spectate", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    static const char *const h_follow[] = {"A", "Follow", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    static const char *const h_team[] = {"A", "Team", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    /* (the host's Kick: the C-stick, off X since X drives; the C-stick is a focused card's second act as in Create's
     * Show pack, menu_create.c) */
    static const char *const h_kick[] = {"A", "Follow", "C", "Kick", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    static const char *h_rejoin[] = {"START", "", "L R", "Racer", "Y", "Garage", "B", "Leave"};
    const menu_online_view *v = mo_view();
    if (!v || !v->in_lobby)
        return 0;
    {
        lw_record rec;                                 /* (REJOIN's word: the record's act) */
        lw_own(v, mo_panel_now(), &rec);
        h_rejoin[1] = rec.act_word;
    }
    if (mo_panel_now() == 1 && v->drawn < 0 && v->vote_ms > 0 && !L.col_pad) {   /* (the column's: its row's) */
        *pairs = h_vote;
        return 4;
    }
    if (v->can_rejoin) {
        *pairs = h_rejoin;
        return 4;
    }
    if (L.focus >= 0 && L.focus < L.nk) {
        const int k = L.kinds[L.focus];
        *pairs = k == R_READY || k == R_CPU ? h_row : k == R_WATCH ? h_spectate : h_open;
        return 4;
    }
    if (L.focus >= L.nk && L.focus - L.nk < L.nlist) {
        const mo_player *p = &v->player[L.list[L.focus - L.nk]];
        if (v->custom && v->teams > 0 && p->team_changes) {
            *pairs = h_team;
            return 4;
        }
        if (v->custom && p->kickable) {
            *pairs = h_kick;
            return 5;
        }
    }
    *pairs = h_follow;
    return 4;
}

/* ==== drawing ==== */
static void hairline(float y, float a) { mui_rect(ML_COL_X0 + 18, y, ML_COL_X1 - 18, y + 1, ml_alpha(ML_OUTLINE, a)); }

static void title(const menu_online_view *v, float a)
{
    const float most = ML_NP_X0 - 18 - 39;             /* (it ends before Now playing) */
    char big[112];
    if (v->custom) {
        ml_caps(v->custom_name, big, sizeof big);
        float x = 39;
        if (v->host_name[0]) {                         /* HOST and the host's name, small, over the name */
            const float hw = mui_text_width(MENU_DISPLAY, "HOST", ML_EM_TITLE(22)) + 16;
            mui_rrect(x, 72 - 15, x + hw, 72 + 15, 3, ml_alpha(TC(MENU_WHITE), a));
            mui_text(x + 8, 72, MENU_DISPLAY, "HOST", ML_EM_TITLE(22), ml_alpha(TC(MENU_BLACK), a));
            x += hw + 12;
            mui_text(x, 72, MENU_UI, v->host_name, ml_fit(MENU_UI, v->host_name, ML_EM_TITLE(30), ML_NP_X0 - 18 - x), ml_alpha(TC(MENU_DIM), a));
        }
        const float lock = v->custom_locked ? 40 : 0;
        const float ts = ml_fit(MENU_DISPLAY, big, ML_EM_TITLE(66), most - lock), tw = mui_text_width(MENU_DISPLAY, big, ts);
        mui_text(36, 129, MENU_DISPLAY, big, ts, ml_alpha(TC(MENU_WHITE), a));
        if (v->custom_locked) {                        /* the lock beside the name (the browser's) */
            const float lx = 36 + tw + 14, ly = 129;
            const uint32_t c = ml_alpha(TC(MENU_DIM), a);
            mui_rect(lx, ly - 2, lx + 24, ly + 20, c);
            mui_outline(lx + 4, ly - 18, lx + 20, ly + 2, 4, c);
        }
    } else {
        mui_text(39, 72, MENU_DISPLAY, "QUICK PLAY", ML_EM_TITLE(30), ml_alpha(TC(MENU_WHITE), a));   /* (white: over a bright track) */
        if (v->lobby_number > 0)
            snprintf(big, sizeof big, "LOBBY %d", v->lobby_number);
        else
            snprintf(big, sizeof big, "LOBBY");
        mui_text(36, 129, MENU_DISPLAY, big, ml_fit(MENU_DISPLAY, big, ML_EM_TITLE(66), most), ml_alpha(TC(MENU_WHITE), a));
    }
    /* the driver's tree: the title (a custom lobby's name, or QUICK PLAY over LOBBY n) */
    mt_node("title", MT_TEXT, v->custom ? big : "QUICK PLAY", 0, 0, v->custom ? (v->host_name[0] ? v->host_name : NULL) : big);
    mui_tree_rect(36, 72 - 24, most + 39, 129 + 36);
}

/* the members of the lobby (each id once: a racer of the race who races the next is in both lists) */
static int members(const menu_online_view *v)
{
    int n = 0;
    for (int i = 0; i < v->nplayer; i++) {
        if (!v->player[i].id[0])
            continue;
        int seen = 0;
        for (int j = 0; j < i && !seen; j++)
            seen = !strcmp(v->player[j].id, v->player[i].id);
        n += !seen;
    }
    return n;
}

static void check_box(float x, float cy, float s, int on, float a)
{
    if (on) {
        mui_rrect(x, cy - s / 2, x + s, cy + s / 2, 4, ml_alpha(TC(MENU_WHITE), a));
        mui_line(x + s * 0.22f, cy + s * 0.02f, x + s * 0.42f, cy + s * 0.22f, s * 0.15f, ml_alpha(TC(MENU_BLACK), a));
        mui_line(x + s * 0.42f, cy + s * 0.22f, x + s * 0.80f, cy - s * 0.24f, s * 0.15f, ml_alpha(TC(MENU_BLACK), a));
        /* (a line's ends are cut square: the tick's two strokes looked chopped at the top right and notched at the
         * elbow. Round ends and a round elbow: a disc of the stroke's width, its soft rim counted, at each of its three points) */
        const float tx[3] = {x + s * 0.22f, x + s * 0.42f, x + s * 0.80f}, ty[3] = {cy + s * 0.02f, cy + s * 0.22f, cy - s * 0.24f};
        for (int i = 0; i < 3; i++)
            mui_rrect(tx[i] - s * 0.05f, ty[i] - s * 0.05f, tx[i] + s * 0.05f, ty[i] + s * 0.05f, s * 0.05f, ml_alpha(TC(MENU_BLACK), a));
    } else
        mui_outline(x, cy - s / 2, x + s, cy + s / 2, 2.5f, ml_alpha(TC(MENU_FAINT), a));
}
static void bars_mark(float x, float cy, float s, float a)    /* the rules' three lines */
{
    for (int i = -1; i <= 1; i++)
        mui_rect(x, cy + i * s * 0.32f - 2, x + (i == 1 ? s * 0.7f : s), cy + i * s * 0.32f + 2, ml_alpha(TC(MENU_WHITE), a));
}

/* PICONET TV's LIGHT (the owner's 12-01 decisions; menu_online.h broadcast_live): while the stream watches this lobby (a
 * Quick Play lobby only: the server's broadcaster seat never joins a custom one), a recording light beside the lobby's
 * clock, on the plate's head line at its right: a red dot breathing softly (1.8 s; still under reduced motion) and LIVE ON
 * PICONET TV. It only tells: a press does nothing in this version (no browser opened from the game). The right edge it
 * ends at, its words' ink; returns the light's left edge (`right` when none is drawn) */
#define ML_LIVE_RED 0xFF4D4DFFu   /* (menu_quick.c LIVE_RED: a live race's dot) */
static float ml_live_light(const menu_online_view *v, float right, float cy, uint32_t ink, float a)
{
    if (!v || !v->broadcast_live || v->custom)
        return right;
    static const char *const WORD = "LIVE ON PICONET TV";
    const float ts = ML_EM(24), tw = mui_text_width(MENU_DISPLAY, WORD, ts), r = 7.5f;
    const float x0 = right - tw - 12 - 2 * r;
    const float beat = opt_reduced() ? 1.0f : 0.5f + 0.5f * cosf((float)fmod(L.now, 1.8) / 1.8f * 6.2831853f);
    mui_rrect(x0, cy - r, x0 + 2 * r, cy + r, r, ml_alpha(ML_LIVE_RED, a * (0.55f + 0.45f * beat)));
    mui_text(x0 + 2 * r + 12, cy, MENU_DISPLAY, WORD, ts, ml_alpha(ink, a));
    mt_node("live", MT_TEXT, WORD, 0, 0, NULL);
    mui_tree_rect(x0, cy - 15, right, cy + 15);
    return x0;
}

static float s_plate_h = 127.5f;   /* the plate's height as last drawn (ml_draw lays the column by it) */
static float status_plate(const menu_online_view *v, int pn, int host_start, float y, float a)
{
    float h = 127.5f;
    const float x0 = ML_COL_X0 + 18, x1 = ML_COL_X1 - 18;
    /* the record (menu_lobby_words.h lw_own): the player's next, its clock and its count; the plate's layout only here */
    lw_record rec;
    lw_own(v, pn, &rec);
    const lw_line *you = &rec.you;
    const char *head = you->caps, *big = you->term == LW_RACE_LEFT ? rec.act : you->clock, *foot = you->term == LW_RACE_LEFT ? "START" : "";
    const int clock_ms = you->clock[0] ? you->clock_ms : -1;
    const int vpips = you->term == LW_COURSE_VOTE ? you->m : 0, vpips_on = you->n;   /* the vote's pips: who has voted */
    const int seats = you->seats ? you->m : 0;             /* the lobby waits for players: the seats to fill */
    /* the one green plate: the player's next race (not a sheet's step), unless a host's START RACE takes it */
    const int green = you->term == LW_RACE_LEFT || (you->term != LW_COURSE_VOTE && you->term != LW_MACHINES &&
                                                  (v->stage == MO_RACING || !host_start));
    if (!big[0] && !foot[0] && !seats && !vpips)
        h = 66;                                        /* its name alone (no figure to show): no empty plate under it */
    s_plate_h = h;
    const uint32_t ink = green ? TC(MENU_BLACK) : TC(MENU_WHITE), dim = green ? TC(MENU_BLACK) : TC(MENU_DIM);
    if (green)   /* (the lean inside the column's box) */
        mui_plate(x0 + h * ML_LEAN / 2, y, x1 - h * ML_LEAN / 2, y + h, ml_alpha(TC(MENU_ACCENT), a));
    else
        mui_rrect(x0, y, x1, y + h, 6.75f, ml_alpha(ML_RAISED, a));
    const float lx = x0 + (green ? h * ML_LEAN * 0.55f : 0);
    const int rejoin = v->can_rejoin && v->stage == MO_RACING && pn == 0;
    mt_push("status", rejoin ? MT_BUTTON : MT_PANEL, head, rejoin ? HIT_PLATE : 0, MT_IF(green, MT_SELECTED));
    mui_tree_rect(x0, y, x1, y + h);
    /* Piconet TV's light at the head line's right (inside a green plate's leaning edge), the head's words before it */
    const float live = ml_live_light(v, green ? x1 - (33 + 14) * ML_LEAN - 12 : x1 - 18, y + 33, ink, a);
    mui_text(lx + 24, y + 33, MENU_DISPLAY, head, ml_fit(MENU_DISPLAY, head, ML_EM(33), live - 18 - (lx + 24)), ml_alpha(ink, a));
    mt_value(big[0] ? big : foot[0] ? foot : NULL);
    float bend = lx + 24;                              /* (the foot keeps right of the figure) */
    if (big[0]) {
        float bx = lx + 20;
        if (clock_ms >= 0) {   /* a clock: its ring draining beside it, no word (an estimate, "about": the ring in dashes) */
            static char key[160];
            static int most;
            char k[160];
            snprintf(k, sizeof k, "%s %s %s", head, v->lobby_id, pn == 1 ? v->vote_match : pn == 2 ? v->choice_match : "");
            if (strcmp(k, key) || clock_ms > most + 1500)
                snprintf(key, sizeof key, "%s", k), most = clock_ms;
            const float r = 27;
            ml_timer(lx + 24 + r, y + 85.5f, r, 7.5f, most > 0 ? (float)clock_ms / (float)most : 0,
                     you->kind == LW_ABOUT ? 12 : 0, ml_alpha(ink, 0.25f * a), ml_alpha(ink, a));
            bx = lx + 24 + 2 * r + 15;
        }
        mui_text(bx, y + 85.5f, MENU_DISPLAY, big, ML_EM(90), ml_alpha(ink, a));
        bend = bx + mui_text_width(MENU_DISPLAY, big, ML_EM(90));
    }
    if (seats) {   /* the lobby waits for players: the minimum's seats, filled as they arrive (the next one breathes), n/m */
        char nm[24];
        const int here = you->n;
        snprintf(nm, sizeof nm, "%s", you->count);
        const float fr = green ? x1 - (85.5f + 30) * ML_LEAN - 14 : x1 - 18, nw = mui_text_width(MENU_DISPLAY, nm, ML_EM(48));
        const float room = fr - nw - 24 - (lx + 24), gap = seats > 12 ? 5 : 10;
        const float s = fminf(40, (room - gap * (float)(seats - 1)) / (float)seats);
        if (s >= 6)
            ml_seats(lx + 24, y + 85.5f, s, gap, here, seats, L.now, ink, ink, a);
        mui_text_align(fr, y + 85.5f, MENU_DISPLAY, nm, ML_EM(48), 1, ml_alpha(ink, a));
    }
    if (vpips > 0) {   /* who has voted: pips at the foot's place */
        const float fr = x1 - 18, gap = vpips > 16 ? 3 : 6, s = fminf(13.5f, (fr - bend - 24 - gap * (float)(vpips - 1)) / (float)vpips);
        if (s >= 3)
            ml_seats(fr - ((float)vpips * (s + gap) - gap), y + 100.5f, s, gap, vpips_on > vpips ? vpips : vpips_on, vpips, -1, ink, dim, a);
    }
    if (foot[0])
    {   /* the foot, right-aligned inside the plate's leaning right edge (at its lowest line: the edge's leftmost) */
        const float fr = green ? x1 - (100.5f + 14) * ML_LEAN - 12 : x1 - 18;
        const float fs = ml_fit(MENU_UI, foot, ML_EM(28), fr - bend - 12);
        mui_text_align(fr, y + 100.5f, MENU_UI, foot, fs, 1, ml_alpha(dim, a));
    }
    if (v->can_rejoin && v->stage == MO_RACING && pn == 0)
        mui_hit(HIT_PLATE, x0, y, x1, y + h);
    mt_pop();
    return y + h;
}

static void lap_row(const menu_online_view *v, float y, float a)
{
    if (v->stage != MO_RACING || v->lap <= 0 || v->laps <= 0)
        return;                                        /* (no race, or no lap reported: blank) */
    char lead[96] = "";
    lw_record rec;                                     /* (the running race's LAP n/m, FINAL LAP: the record's) */
    lw_own(v, -1, &rec);
    const char *w = rec.lap;
    mui_text(ML_COL_X0 + 25.5f, y + 18, MENU_DISPLAY, w, ML_EM(33), ml_alpha(TC(MENU_WHITE), a));
    mt_node("lap", MT_METER, w, 0, 0, mt_k("%d/%d", v->lap, v->laps));
    mui_tree_rect(ML_COL_X0 + 18, y, ML_COL_X1 - 18, y + 56);
    if (v->leader_name[0]) {
        if (v->leader_ms >= 0) {
            const int ms = v->leader_ms;
            snprintf(lead, sizeof lead, "Leader %s \xC2\xB7 %d'%02d\"%03d", v->leader_name, ms / 60000, ms / 1000 % 60, ms % 1000);
        } else
            snprintf(lead, sizeof lead, "Leader %s", v->leader_name);
        const float room = ML_COL_X1 - 25.5f - (ML_COL_X0 + 25.5f + mui_text_width(MENU_DISPLAY, w, ML_EM(33)) + 24);
        mui_text_align(ML_COL_X1 - 25.5f, y + 18, MENU_UI, lead, ml_fit(MENU_UI, lead, ML_EM(30), room), 1, ml_alpha(TC(MENU_DIM), a));
    }
    /* the laps: one part a lap, the leader's laps done white (no share of a lap: none is sent) */
    const float bx0 = ML_COL_X0 + 25.5f, bx1 = ML_COL_X1 - 25.5f, by = y + 46.5f, gap = v->laps <= 12 ? 6 : 2;
    const float sw = (bx1 - bx0 - gap * (float)(v->laps - 1)) / (float)v->laps;
    for (int i = 0; i < v->laps && sw > 1; i++) {
        const float x = bx0 + (float)i * (sw + gap);
        mui_rrect(x, by, x + sw, by + 9, 4.5f, ml_alpha(i < v->lap - 1 ? TC(MENU_WHITE) : ML_OUTLINE, a));
    }
}

/* RULES' value in a Quick Play lobby: Quick Play's own rule lines (menu_online_view.qp_line) that the column does not
 * already say: the stat pack and laps are on the course's line, the mode is the title's QUICK PLAY. What is left are
 * the field's essentials (Racers, CPU racers) and any rule that deviates (none today: Quick Play's own lines have
 * nothing moved), "Label value" joined by a dot. Not known (a server from before): blank */
__attribute__((unused)) static void qp_rules_words(const menu_online_view *v, char *out, size_t n)
{
    out[0] = 0;
    for (int i = 0; v->qp_rules && i < v->qp_nline && i < MO_RULE_LINES; i++) {
        const mo_rule_line *l = &v->qp_line[i];
        if (!l->moved && (!strcmp(l->label, "Stats") || !strcmp(l->label, "Laps") || !strcmp(l->label, "Mode")))
            continue;
        const size_t at = strlen(out);
        snprintf(out + at, n - at, "%s%s %s", at ? " \xC2\xB7 " : "", l->label, l->value);
    }
}

/* The race's facts under the plate, label over value in cells that flow over as many lines as they need (the owner,
 * 2026-11-20: the smaller words make room for information): MODE, LAPS and STATS always (the race's own once it has a
 * course or a drawn card, else Quick Play's: menu_online_view.qp_line), then Quick Play's other rule lines (CPU racers,
 * and every rule that deviates). Racers is the head's n/m. Nothing known: no block. draw 0: only its height */
#define FACT_H 51.0f
typedef struct { char label[32], value[64]; int moved; } lfact;
static int facts_list(const menu_online_view *v, lfact *f, int most)
{
    int n = 0;
    const char *mode = "", *laps = "", *stats = v->pack;
    char lapsb[16];
    for (int i = 0; v->qp_rules && !v->custom && i < v->qp_nline && i < MO_RULE_LINES; i++) {
        const mo_rule_line *q = &v->qp_line[i];
        if (!strcmp(q->label, "Mode"))
            mode = q->value;
        else if (!strcmp(q->label, "Laps"))
            laps = q->value;
        else if (!strcmp(q->label, "Stats") && !stats[0])
            stats = q->value;
    }
    if (v->vote && v->drawn >= 0 && v->drawn < v->nopt && v->opt[v->drawn].mode[0])
        mode = v->opt[v->drawn].mode;
    if (v->laps > 0 && v->course >= 0)
        snprintf(lapsb, sizeof lapsb, "%d", v->laps), laps = lapsb;
    const char *lab[3] = {"MODE", "LAPS", "STATS"}, *val[3] = {mode, laps, stats};
    for (int i = 0; i < 3 && n < most; i++)
        if (val[i][0])
            snprintf(f[n].label, sizeof f[n].label, "%s", lab[i]), snprintf(f[n].value, sizeof f[n].value, "%s", val[i]), f[n++].moved = 0;
    for (int i = 0; v->qp_rules && !v->custom && i < v->qp_nline && i < MO_RULE_LINES && n < most; i++) {
        const mo_rule_line *q = &v->qp_line[i];
        if (!q->value[0] || !strcmp(q->label, "Mode") || !strcmp(q->label, "Laps") || !strcmp(q->label, "Stats") || !strcmp(q->label, "Racers"))
            continue;
        ml_caps(q->label, f[n].label, sizeof f[n].label);
        snprintf(f[n].value, sizeof f[n].value, "%s", q->value), f[n++].moved = q->moved;
    }
    return n;
}
static float facts_block(const menu_online_view *v, float y, float a, int draw)
{
    lfact f[10];
    const int n = facts_list(v, f, 10);
    if (!n)
        return 0;
    const float x0 = ML_COL_X0 + 25.5f, x1 = ML_COL_X1 - 25.5f;
    float x = x0, top = y + 6;
    if (draw)
        mt_push("facts", MT_LIST, NULL, 0, 0);
    for (int i = 0; i < n; i++) {
        const float w = fminf(x1 - x0, fmaxf(mui_text_width(MENU_UI, f[i].label, ML_EM(24)), mui_text_width(MENU_UI, f[i].value, ML_EM(30))));
        if (x > x0 && x + w > x1)
            x = x0, top += FACT_H;
        if (draw) {
            mui_text(x, top + 12, MENU_UI, f[i].label, ML_EM(24), ml_alpha(TC(MENU_FAINT), a));
            mui_text(x, top + 36, MENU_UI, f[i].value, ml_fit(MENU_UI, f[i].value, ML_EM(30), x1 - x0),
                     ml_alpha(f[i].moved ? ML_WARN : TC(MENU_WHITE), a));   /* (a rule off Quick Play's own: amber) */
            mt_node(mt_k("fact%d", i), MT_TEXT, f[i].label, 0, MT_IF(f[i].moved, MT_SELECTED), f[i].value);
            mui_tree_rect(x, top, x + w, top + FACT_H - 3);
        }
        x += w + 21;
    }
    if (draw)
        mt_pop();
    return top + FACT_H - y;
}

static float rows_draw(const menu_online_view *v, float y, float a)
{
    const float x0 = ML_COL_X0, x1 = ML_COL_X1;
    for (int k = 0; k < L.nk; k++, y += RH) {
        const int kind = L.kinds[k];
        const float cy = y + RH / 2;
        const int start = kind == R_START;
        if (start)
            mui_plate(x0 + 18 + RH * ML_LEAN / 2, y + 2, x1 - 18 - RH * ML_LEAN / 2, y + RH - 2, ml_alpha(TC(MENU_ACCENT), a));
        else if (k == L.focus)
            mui_rrect(x0 + 9, y + 1, x1 - 9, y + RH - 1, 6, ml_alpha(ML_HOVER, a));
        if (start && k == L.focus)
            mui_outline(x0 + 6, y - 1, x1 - 6, y + RH + 1, 2.25f, ml_alpha(TC(MENU_WHITE), a));
        const uint32_t ink = start ? TC(MENU_BLACK) : TC(MENU_WHITE);
        const float ix = x0 + 25.5f;
        const char *word = "", *val = "";
        char vb[256] = "";
        int pips = 0, pips_on = 0;                     /* the row's value as pips (who is ready, who voted for CPUs) */
        switch (kind) {
        case R_READY:
            check_box(ix, cy, 25.5f, v->my_vote, a), word = "READY";
            if (v->stage == MO_GATHERING)              /* a pip a racer of the next race, filled a start vote */
                pips = L.nnext > 0 ? L.nnext : members(v), pips_on = v->start_votes;   /* (the player's own tick in it at once: the link's count) */
            break;
        case R_CPU:
            check_box(ix, cy, 25.5f, v->my_cpu, a), word = "CPU RACERS";
            pips = v->cpu_needed_now, pips_on = v->cpu_votes_now;   /* (the votes it takes, those given) */
            break;
        case R_RULES:
            bars_mark(ix, cy, 25.5f, a), word = L.rules_open && mo_panel_now() != 1 ? "HIDE RULES" : "RULES";   /* (the vote has the panel's place) */
            if (v->custom)
                snprintf(vb, sizeof vb, "%s", v->rules_summary);   /* (a Quick Play lobby's rules: the facts over the rows) */
            break;
        case R_EDIT: bars_mark(ix, cy, 25.5f, a), word = "EDIT RULES"; break;
        case R_WATCH: word = "SPECTATE"; break;   /* (an action, as RULES: no box, no tick) */
        case R_START:
            word = "START RACE";
            {   /* a play mark */
                const uint32_t c = ml_alpha(TC(MENU_BLACK), a);
                mui_line(ix + 4, cy - 11, ix + 4, cy + 11, 4, c);
                mui_line(ix + 4, cy - 11, ix + 22, cy, 4, c);
                mui_line(ix + 4, cy + 11, ix + 22, cy, 4, c);
            }
            break;
        }
        val = vb;
        const float wx = x0 + 70.5f;
        mui_text(wx, cy, MENU_DISPLAY, word, ML_EM(33), ml_alpha(ink, a));
        {   /* the driver's tree: READY and CPU RACERS are switches (their box), the others buttons; a row's pips its own */
            static const char *const keys[] = {"", "ready", "cpu_racers", "rules", "edit_rules", "start_race", "watch_race"};
            const int sw = kind == R_READY || kind == R_CPU;
            const int on = kind == R_READY ? v->my_vote : kind == R_CPU ? v->my_cpu : 0;
            mt_push(keys[kind >= 1 && kind <= R_WATCH ? kind : 0], sw ? MT_SWITCH : MT_BUTTON, word, HIT_ROW + k,
                    MT_IF(k == L.focus, MT_FOCUSED) | MT_IF(sw && on, MT_CHECKED) | MT_IF(kind == R_RULES && L.rules_open, MT_OPEN));
            mui_tree_rect(x0, y, x1, y + RH);
            mt_value(sw ? (on ? "On" : "Off") : val[0] ? val : NULL);
        }
        if (val[0]) {                                  /* (the fit rule: smaller to the floor, then cut) */
            const float room = x1 - 25.5f - (wx + mui_text_width(MENU_DISPLAY, word, ML_EM(33)) + 24);
            char cut[256];
            const float sz = ml_fit_cut(MENU_UI, val, ML_EM(28), ML_EM(24), room, cut, sizeof cut);
            mui_text_align(x1 - 25.5f, cy, MENU_UI, cut, sz, 1, ml_alpha(TC(MENU_DIM), a));
        }
        if (pips > 0) {
            const float room = x1 - 25.5f - (wx + mui_text_width(MENU_DISPLAY, word, ML_EM(33)) + 24);
            const float gap = pips > 14 ? 3 : 6, s = fminf(15, (room - gap * (float)(pips - 1)) / (float)pips);
            if (s >= 3)
                ml_seats(x1 - 25.5f - ((float)pips * (s + gap) - gap), cy, s, gap, pips_on > pips ? pips : pips_on, pips, -1,
                         TC(MENU_WHITE), TC(MENU_FAINT), a);
        }
        mui_hit(HIT_ROW + k, x0, y, x1, y + RH);
        mt_pop();
    }
    return y;
}

static void roster_draw(const menu_online_view *v, float y0, float y1, float a)
{
    const float x0 = ML_COL_X0, x1 = ML_COL_X1, view = y1 - y0;
    L.rv0 = y0, L.rv1 = y1;
    /* (a list that fits once grown never scrolls while it grows: its content the view's) */
    mui_scroll_set_content(&L.roster, roster_per_col() <= L.rows_most ? fminf(roster_content(), view) : roster_content(), view);
    const float off = L.roster.offset;
    const int follow = followed_seat(), rpc = roster_per_col();
    const float cw = (x1 - x0 - 30) / 2;               /* a slot's width: two columns */
    mui_clip_push(x0, y0, x1, y1);
    mt_push("roster", MT_LIST, NULL, 0, 0);   /* (the driver's tree: a slot a seat, by its number; only those drawn) */
    if (MT_ON) {
        int first = -1;
        for (int k = 0; k < L.nlist && first < 0; k++) {
            const float y = y0 - off + roster_top(k);
            if (!(y + SLOT_H < y0 || y > y1))
                first = k;
        }
        mt_list(L.nlist, first < 0 ? 0 : first);
    }
    {   /* the head: who races the next race; while a race runs, its racers */
        char t[48];
        const float hy = y0 - off + HEAD_H / 2 + 2;
        lw_record rec;                                 /* (the two lists' heads: the record's terms) */
        lw_own(v, -1, &rec);
        snprintf(t, sizeof t, "%s  %d", rec.list_next, L.nnext);
        mui_text(x0 + 25.5f, hy, MENU_UI, t, ML_EM(28), ml_alpha(TC(MENU_FAINT), a));
        if (v->racing_count > 0) {
            snprintf(t, sizeof t, "%s  %d", rec.list_racing, v->racing_count);
            mui_text_align(x1 - 25.5f, hy, MENU_UI, t, ML_EM(28), 1, ml_alpha(TC(MENU_FAINT), a));
        }
    }
    for (int k = 0; k < L.nlist; k++) {   /* (its players only: a free seat draws nothing, the heads' counts say it) */
        const float y = y0 - off + roster_top(k), xs = x0 + 15 + (float)(k / rpc) * cw, xe = xs + cw - 9;
        if (y + SLOT_H < y0 || y > y1)
            continue;
        const float cy = y + SLOT_H / 2;
        char t[16];
        const mo_player *p = &v->player[L.list[k]];
        const int watching = p->racing && follow >= 0 && p->seat == follow, focused = L.focus == L.nk + k;
        if (focused || watching)
            mui_rrect(xs + 3, y + 1, xe + 3, y + SLOT_H - 1, 6, ml_alpha(focused ? ML_HOVER : ML_RAISED, a));
        if (watching)                                  /* the racer the camera follows: a white bar at the slot's edge, no word */
            mui_rect(xs + 3, y + 5, xs + 6.75f, y + SLOT_H - 5, ml_alpha(TC(MENU_WHITE), a));
        /* the player's face (ml_face), whole or not at all (images are not clipped) */
        const uint32_t pic = ml_face(v, p->avatar, p->avatar_state, p->emblem);
        const float pw = xe - 3 - (p->ping >= 0 ? 39 : 0);
        char cutn[64];
        float nx;
        const float nw = ml_name_row(xs + 12, cy, pw - 6, 24, y >= y0 && y + SLOT_H <= y1 ? pic : 0, p->name, 30, p->me,
                                     ml_alpha(p->out ? TC(MENU_FAINT) : TC(MENU_WHITE), a), a, &nx, cutn, sizeof cutn);
        /* the driver's tree: a member by its place in the list from 1 (the ids as before), its name as drawn; focused,
         * selected (the camera follows it), checked (the player's own) */
        mt_push(mt_k("%d", k + 1), MT_SLOT, cutn, k < HIT_ROSTER_END - HIT_ROSTER ? HIT_ROSTER + k : 0,
                MT_IF(focused, MT_FOCUSED) | MT_IF(watching, MT_SELECTED) | MT_IF(p->me, MT_CHECKED));
        mui_tree_rect(xs, fmaxf(y, y0), xe + 3, fminf(y + SLOT_H, y1));
        /* the slot's region before its chips': the last region made is the one found first (menu_gx.c hit_find), so a
         * slot made after its KICK and team chips took their clicks (a host's KICK click followed the racer instead) */
        if (k < HIT_ROSTER_END - HIT_ROSTER)
            mui_hit(HIT_ROSTER + k, xs, fmaxf(y, y0), xe + 3, fminf(y + SLOT_H, y1));
        float cx = nx + nw + 9;
        if (v->custom && p->host && cx + mui_text_width(MENU_UI, "HOST", ML_EM(20)) + 12 < pw) {
            ml_chip(cx, cy - 10.5f, 21, "HOST", ML_EM(20), TC(MENU_WHITE), TC(MENU_BLACK), a);
            cx += mui_text_width(MENU_UI, "HOST", ML_EM(20)) + 10.5f + 6;
        }
        if (v->custom && v->teams > 0 && p->team_word[0] && cx + mui_text_width(MENU_UI, p->team_word, ML_EM(20)) + 12 < pw) {
            const int btn = focused && p->team_changes;
            ml_chip(cx, cy - 10.5f, 21, p->team_word, ML_EM(20), btn ? TC(MENU_WHITE) : ML_RAISED, btn ? TC(MENU_BLACK) : TC(MENU_DIM), a);
            if (btn)
                mui_hit(HIT_TEAM, cx, cy - 10.5f, cx + mui_text_width(MENU_UI, p->team_word, ML_EM(20)) + 10.5f, cy + 10.5f);
            mt_node("team", btn ? MT_BUTTON : MT_TEXT, p->team_word, btn ? HIT_TEAM : 0, 0, NULL);
            cx += mui_text_width(MENU_UI, p->team_word, ML_EM(20)) + 10.5f + 6;
        }
        if (focused && v->custom && p->kickable && cx + mui_text_width(MENU_UI, "KICK", ML_EM(20)) + 12 < pw) {
            ml_chip(cx, cy - 10.5f, 21, "KICK", ML_EM(20), ML_WARN, TC(MENU_BLACK), a);
            mui_hit(HIT_KICK, cx, cy - 10.5f, cx + mui_text_width(MENU_UI, "KICK", ML_EM(20)) + 10.5f, cy + 10.5f);
            mt_node("kick", MT_BUTTON, "KICK", HIT_KICK, 0, NULL);
        }
        if (p->ping >= 0) {
            snprintf(t, sizeof t, "%d", p->ping);
            mui_text_align(xe - 3, cy, MENU_UI, t, ML_EM(26), 1, ml_alpha(p->ping >= 150 ? ML_WARN : TC(MENU_FAINT), a));
        }
        mt_pop();
    }
    mt_pop();
    mui_clip_pop();
    ml_scroll_bar(&L.roster, 0, x0, y0, x1, y1, 0, 0, 0, 0, 0, 0, a);
}

/* a rule's note wrapped to w: its lines (4 at most), their starts in st (NULL: only counted) */
static int note_lines(const mo_rule_row *r, float w, int *st)
{
    int tmp[4];
    return r->note[0] ? mui_wrap(MENU_UI, r->note, ML_EM(26), w, st ? st : tmp, 4) : 0;
}

/* RULES: the lobby's rules as label and value lines, a panel over the race's side (clear of the chat's corner) */
static void rules_panel(const menu_online_view *v, float W, float a)
{
    const float x0 = ML_COL_X1 + 36, x1 = fminf(x0 + 760, ML_CHAT_X0(W) - 27), y1 = 955;
    const float y0 = ML_NP_Y1 + 21 + (v->lobby_notice[0] ? 60 : 0);   /* (under the notice) */
    L.bx0 = x0, L.by0 = y0 + 84, L.bx1 = x1, L.by1 = y1 - 18;
    mui_rrect(x0, y0, x1, y1, 10.5f, ml_alpha(ML_WELL, a));   /* (opaque: nothing through it) */
    mui_text(x0 + 27, y0 + 45, MENU_DISPLAY, "RULES", ML_EM(48), ml_alpha(TC(MENU_WHITE), a));
    mui_rect(x0 + 27, y0 + 78, x1 - 27, y0 + 79, ml_alpha(ML_OUTLINE, a));
    const int n = menu_online_rule ? v->rules_rows : 0;
    const float step = 34.5f, vy0 = L.by0, vy1 = L.by1;
    float content = 0;
    mo_rule_row r;
    for (int i = 0; i < n; i++)
        if (menu_online_rule(MO_RULES_LOBBY, i, &r))
            content += step + (r.heading[0] ? step + 6 : 0) + step * (float)note_lines(&r, x1 - x0 - 54 - 230, 0);
    mui_scroll_set_content(&L.rules, content, vy1 - vy0);
    mui_hit(HIT_RULES_BOX, x0, y0, x1, y1);
    mt_push("rules", MT_PANEL, "RULES", HIT_RULES_BOX, MT_OPEN);
    mui_tree_rect(x0, y0, x1, y1);
    mt_list(n, 0);
    mui_clip_push(x0, vy0, x1, vy1);
    float y = vy0 - L.rules.offset;
    for (int i = 0; i < n; i++) {
        if (!menu_online_rule(MO_RULES_LOBBY, i, &r))
            continue;
        if (MT_ON && y + step >= vy0 && y <= vy1) {   /* (a rule in view: its label and value; by its place) */
            mt_node(mt_k("rule%d", i), MT_TEXT, r.label, 0, MT_IF(r.marked, MT_SELECTED), r.value);
            mui_tree_rect(x0 + 27, fmaxf(y + (r.heading[0] ? step + 6 : 0), vy0), x1 - 27, fminf(y + (r.heading[0] ? step + 6 : 0) + step, vy1));
        }
        if (r.heading[0]) {
            char hd[64];
            ml_caps(r.heading, hd, sizeof hd);
            mui_text(x0 + 27, y + step / 2 + 6, MENU_DISPLAY, hd, ML_EM(28), ml_alpha(TC(MENU_FAINT), a));
            y += step + 6;
        }
        mui_text(x0 + 27, y + step / 2, MENU_UI, r.label, ml_fit(MENU_UI, r.label, ML_EM(28), 220), ml_alpha(TC(MENU_FAINT), a));
        mui_text(x0 + 27 + 230, y + step / 2, MENU_UI, r.value, ml_fit(MENU_UI, r.value, ML_EM(30), x1 - 54 - 230),
                 ml_alpha(r.marked ? TC(MENU_WHITE) : TC(MENU_DIM), a));
        y += step;
        int st[4];
        const int nl = note_lines(&r, x1 - x0 - 54 - 230, st);
        for (int k = 0; k < nl; k++, y += step) {
            const int e = k + 1 < nl ? st[k + 1] : (int)strlen(r.note);
            mui_text_n(x0 + 27 + 230, y + step / 2, MENU_UI, r.note + st[k], e - st[k], ML_EM(26), ml_alpha(TC(MENU_FAINT), a));
        }
    }
    mui_clip_pop();
    ml_scroll_bar(&L.rules, 0, x0, vy0, x1, vy1, 0, 0, 0, 0, 0, 0, a);
    mt_pop();
}

void ml_draw(float appear, float aspect, uint32_t picture_width)
{
    init();
    const menu_online_view *v = mo_view();
    const float a = clampf(appear, 0, 1);
    const float W = mui_frame(aspect, picture_width);
    if (!v)
        return;
    refresh(v);
    const int pn = mo_panel_now();
    if (pn == 2 && mo_sheet_now())
        return;                                        /* (the machine choice's sheet has the left side: its own) */
    if (mcl_edit_shown())
        return;                                        /* (Edit rules over the page: its title and panels stand where the
                                                        * page's are, which would show at their edges and under its title) */
    title(v, a);
    if (!v->in_lobby)
        return;
    const float x0 = ML_COL_X0, x1 = ML_COL_X1, y0 = ML_COL_Y0;
    /* the column is as tall as what it holds (no blank lower half with few racers), to the page's foot at most */
    const int lap_shown = v->stage == MO_RACING && v->lap > 0 && v->laps > 0, has_course = v->course_name[0] != 0;
    const float head_h = has_course ? 129 : 51;
    const float above = y0 + head_h + s_plate_h + 15 + (lap_shown ? 67.5f : 0) + facts_block(v, 0, 0, 0) + 12 + (float)L.nk * RH + 9;
    /* the roster as tall as its names (one name: one row), the column with it; a name joining or leaving moves the
     * column's foot over ~200 ms, eased out (the house motion, ui-design-language) */
    L.rows_most = (int)((ML_COL_Y1 - above - 24 - HEAD_H) / SLOT_H);
    {
        const double now = mo_now();
        const float dt = L.rh_at > 0 && now > L.rh_at && now - L.rh_at < 0.25 ? (float)(now - L.rh_at) : 0;
        L.rh = L.rh <= 0 ? roster_content() : L.rh + (roster_content() - L.rh) * (1 - expf(-dt / 0.06f));
        if (fabsf(L.rh - roster_content()) < 0.25f)
            L.rh = roster_content();
        L.rh_at = now;
    }
    const float col_y1 = fminf(ML_COL_Y1, above + L.rh + 24);
    mui_rrect(x0, y0, x1, col_y1, 10.5f, ml_alpha(ML_WELL, a));   /* (opaque, over the menu's picture as over a race:
                                                    * at 0xEC a bright course showed through it, 2026-11-20) */
    {   /* the course: its venue big, its course, laps and the stat pack; the lobby's members of its room */
        char venue[48] = "", course[64] = "", big[48], line[160], count[24] = "";
        const char *c = strstr(v->course_name, ": ");
        if (c)
            snprintf(venue, sizeof venue, "%.*s", (int)(c - v->course_name), v->course_name), snprintf(course, sizeof course, "%s", c + 2);
        else
            snprintf(course, sizeof course, "%s", v->course_name);
        if (v->capacity > 0)
            snprintf(count, sizeof count, "%d/%d", members(v), v->capacity);
        const float cw = count[0] ? mui_text_width(MENU_UI, count, ML_EM(28)) + 20 : 0;
        ml_caps(venue[0] ? venue : course, big, sizeof big);
        if (big[0])
            mui_text(x0 + 24, y0 + 52.5f, MENU_DISPLAY, big, ml_fit(MENU_DISPLAY, big, ML_EM(60), x1 - x0 - 48 - cw), ml_alpha(TC(MENU_WHITE), a));
        if (count[0])
            mui_text_align(x1 - 25.5f, y0 + (has_course ? 48 : 27), MENU_UI, count, ML_EM(28), 1, ml_alpha(TC(MENU_FAINT), a));
        if (big[0]) {
            mt_node("course", MT_TEXT, big, 0, 0, venue[0] && course[0] ? course : NULL);
            mui_tree_rect(x0 + 18, y0 + 18, x1 - 18, y0 + head_h - 6);
        }
        if (count[0])
            mt_node("members", MT_METER, NULL, 0, 0, count);
        (void)cw;                                      /* (no course yet: the count alone; the seats are the roster's slots) */
        line[0] = 0;
        const char *parts[3];
        char laps[24] = "";
        int np = 0;
        if (venue[0] && course[0])
            parts[np++] = course;
        (void)laps;                                    /* (its laps and its stat pack: the facts under the plate) */
        for (int i = 0; i < np; i++)
            snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", i ? " \xC2\xB7 " : "", parts[i]);
        if (line[0])
            mui_text(x0 + 25.5f, y0 + 99, MENU_UI, line, ml_fit(MENU_UI, line, ML_EM(30), x1 - x0 - 51), ml_alpha(TC(MENU_DIM), a));
    }
    float y = y0 + head_h;
    int host_start = 0;
    for (int k = 0; k < L.nk; k++)
        host_start |= L.kinds[k] == R_START;
    y = status_plate(v, pn, host_start, y, a) + 15;
    if (lap_shown)
        lap_row(v, y, a), y += 67.5f;
    y += facts_block(v, y, a, 1);
    hairline(y + 6, a);
    y += 12;
    y = rows_draw(v, y, a);
    hairline(y + 4, a);
    roster_draw(v, y + 9, col_y1 - 12, a);
    if (v->lobby_notice[0] && pn != 1) {                          /* a custom lobby's last refusal, over the race's side */
        const float nx = ML_COL_X1 + 36, ny = ML_NP_Y1 + 40;
        const float w = mui_text_width(MENU_UI, v->lobby_notice, ML_EM(28)) + 36;
        mui_rrect(nx, ny - 24, nx + w, ny + 24, 6, ml_alpha(0x000000D8u, a));
        mui_text(nx + 18, ny, MENU_UI, v->lobby_notice, ML_EM(28), ml_alpha(ML_WARN, a));
    }
    if (pn == 1)
        mv_draw(a, aspect, picture_width);                          /* the course vote's cards and its line (menu_vote.c) */
    else if (L.rules_open)
        rules_panel(v, W, a);
    else
        L.bx0 = L.bx1 = L.by0 = L.by1 = 0;
}

/* ==== over a watched race ==== */
static void watch_state(void);
int ml_watching(void) { watch_state(); return s_watch; }
int ml_watch_shown(void) { watch_state(); return s_watch && !s_full; }
/* While the column shows, nothing of the game's race HUD is drawn under it (the HUD's one answer reads ml_watch_shown:
 * app/app_hud.h, APP_HUD_COLUMN): the race HUD fn_1_C7224 left out of the late frame (app-sites.tsv row in fn_1_37AA8) and the
 * colour writes off in the face board, the viewport banners, the HUD's message layer and the font queue (gfx-sites.tsv); every
 * one of them still runs, and no word the step reads is written. Full view and the watch's end give it back (the spectator's
 * whole HUD is the game's view again). The game's place icons over the machines (1ST, 2ND: fn_1_12999C, an accessory drawn in
 * the world's pass, not the HUD) stay part of the picture: the column's panel is opaque over the race (ml_draw), so none shows
 * through it. */
/* each update while the menu is off (menu.c menu_update): the watch's state, its pad */
/* the watch's state from what is shown, read at every question (render1-vk152: START off a watch whose race goes on as the
 * lobby's picture ends the watch shown at the way back's cut, the menu already on: a state kept only by the update while
 * the menu is off stood at "watching" and the column had no SPECTATE) */
static void watch_state(void)
{
    const menu_online_view *v = mo_view();
    /* (render1-vk166, flow-map.md finding 6: a SPECTATED race keeps its column to the watch's end, its racers' results
     * included, where the bar's spectator show has ended: the player is told START Lobby and B Leave all the while) */
    const int w = v && v->in_lobby && (mrb_live() || (v->watch_race == 2 && !menu_active()));   /* (shown: the menu off) */
    if (w != s_watch) {
        fprintf(stderr, "menu lobby: %s\n", w ? "the column over the watched race" : "the watch is over");
        s_watch = w, s_full = menu_tv;   /* (Piconet TV: the Full view always, menu.h menu_tv) */
        L.focus = -1, L.rules_open = 0;
        if (w)
            s_leaving = 0, s_leave_after = 0, mo_leave_hold(0, 1);   /* (a new watch: no hold carried in) */
        s_left = 0;
        mrb_column(!w ? 0 : 1);
    }
}
/* THE ONE WAY A WATCH IS LEFT (render1-vk169, flow-map.md finding 5), START (Lobby) and B held (Leave) alike, whatever
 * race the column is over: a race SPECTATED goes on as the lobby's picture (net_lobby.cpp MO_ACT_WATCH_RACE 0: the way
 * back keeps it, app_direct.c aside_frame), so the strip, SPECTATE again and, after a leave, the Quick Play card show that
 * same race (never launched again while it runs); the player's OWN race, done (finished or out) while others race, is left
 * as LEAVE RACE leaves it (the way back APP_WB_LEAVE: app_direct_leave_asked). then_leave: out of the lobby once the
 * column is back (ml_watch_leave_take) */
static void watch_left(int then_leave)
{
    const menu_online_view *v = mo_view();
    s_leave_after = then_leave;
    if (v && v->watch_race == 2) {
        s_left = 1;
        fprintf(stderr, "menu lobby: %s over the spectated race: it goes on as the lobby's picture (the way back keeps it)%s\n",
                then_leave ? "B held" : "START", then_leave ? ", then out of the lobby" : "");
        mo_act(MO_ACT_WATCH_RACE, "0");
    } else {
        s_leaving = 1;
        fprintf(stderr, "menu lobby: %s over the player's own race (done): the race is left (the way back)%s\n",
                then_leave ? "B held" : "START", then_leave ? ", then out of the lobby" : ", the column after");
    }
}
void ml_watch_update(double now, uint32_t pressed, uint32_t held, double dt)
{
    watch_state();
    const int w = s_watch;
    mrb_column(!w ? 0 : s_full ? 2 : 1);
    if (!w)
        return;
    mo_watch_frame(dt);                                /* (menu_online.c's vote clock while the menu stands) */
    if (menu_tv)
        return;                                        /* (Piconet TV: nobody at the pad, the column never shown) */
    if (s_leaving || s_left)
        return;                                        /* (the race is left: nothing more asked of it) */
    if (mo_leave_hold(held, dt)) {                     /* B held (Leave), as on the page: the race is left, then the page
                                                        * leaves the lobby (menu.c menu_show_lobby: mo_lobby_leave) */
        watch_left(1);
        return;
    }
    if (pressed & MENU_BTN_START) {                    /* START (the hint's "Lobby"): the lobby's column over the menu's race */
        watch_left(0);
        return;
    }
    if (pressed & MENU_BTN_X) {
        s_full = !s_full;
        fprintf(stderr, "menu lobby: the watch's %s\n", s_full ? "Full view" : "column again");
        mrb_column(s_full ? 2 : 1);
        return;
    }
    if (s_full && (pressed & (MENU_BTN_L | MENU_BTN_R))) {   /* (the Full view: L R step the racer as in the column) */
        const menu_online_view *v = mo_view();
        if (v && v->in_lobby) {
            refresh(v);
            racer_step(v, (pressed & MENU_BTN_R) ? 1 : -1);
        }
        return;
    }
    if (!s_full)
        ml_update(now, pressed & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_OK | MENU_BTN_L | MENU_BTN_R | MENU_BTN_LEFT | MENU_BTN_RIGHT),
                  held, dt);
}
int ml_watch_leaving(void) { return s_watch && s_leaving; }
float ml_watch_hold(void) { return s_watch ? mo_leave_amount() : 0; }
int ml_watch_leave_take(void)
{
    const int r = s_leave_after;
    s_leaving = 0, s_leave_after = 0;
    return r;
}
void ml_watch_draw(float aspect, uint32_t picture_width)
{
    if (!ml_watch_shown())
        return;
    ml_draw(1, aspect, picture_width);
    const float W = mui_width();
    static const unsigned acts[] = {MENU_BTN_UP | MENU_BTN_DOWN, MENU_BTN_OK, MENU_BTN_L | MENU_BTN_R, MENU_BTN_X, MENU_BTN_START,
                                    MENU_BTN_BACK};
    static const char *const words[] = {"Rows", "Follow", "Racer", "Full view", "Lobby", "Leave"};   /* (Leave fills as B is held) */
    unsigned a[6];
    const char *w[6];
    int n = 0;
    for (int i = 0; i < 6; i++)   /* (a hint offers what the column takes now: the pad's owner, app_padowner.c R_WATCH) */
        if (menu_pad_hint(PO_WATCH, acts[i]))
            a[n] = acts[i], w[n++] = words[i];
    mo_hint_row(a, w, n, W - 600, 1046, 1);
}
