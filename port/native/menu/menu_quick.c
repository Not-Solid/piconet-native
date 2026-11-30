/* menu_quick.c: Online -> QUICK PLAY (README.md "Quick Play"), the owner's layout B3 (qp-mockups R-B3-quick-play:
 * tools/r_b3.py; its px at 1440 lines are 1080ths x 3/4 here, its words' sizes ems: em() below), a flat page over the
 * race as Custom lobbies' is.
 *
 * Left, the hero card: the lobby ANY LOBBY names (menu_online.c any_lobby: the fullest joinable lobby with room,
 * gathering or racing), its race live in a 16:9 picture (menu_hero_frame: the course's still until the live view is
 * ready, then a cut), its progress over the picture's foot as the race's mode declares it (its `progress` word:
 * the laps, the time left, the players left, the score's leader; the laps when it declares none or the status has
 * no figure), its facts beside the picture as label over value (MODE, STATS, RELAY, RULES), its course, RACERS (every
 * racer by name, their emblem in front where it is here, a CPU by its pilot with a faint CPU, the player under a gold
 * line; three lines in view, more scroll with the shared scroll bar), and JOIN (A: the lobby, or with no lobby named
 * the queue, as ANY LOBBY did). Right, OTHER LOBBIES: every other lobby of the server's list in its order, a row each
 * (its number on its course's picture, the course and its mode's badge under it, its racers and seats, what it does
 * now, RACE IN, PING); four rows show, more scroll (the wheel, the pad's focus, the shared scroll bar dragged or
 * pressed: menu_ui.h mui_bar). A lobby of another release line is shown faded with its version, and cannot be joined.
 *
 * Real data only (net/lobby-screens-data.md): a place the server says nothing about stays blank, its layout kept.
 * Blank, each drawn only once its fact is there: PING and the RELAY line's ms (mo_lobby.ping_ms), the RULES row
 * (Quick Play's rule lines, menu_online_view.qp_line: what the card does not say elsewhere), the racers' emblems
 * (mo_lobby.racer: pictures here only), a race's progress (mo_lobby.progress); and with a server from before the
 * status's timing and mode facts, YOU RACE IN, "Starts at n racers", the vote's seconds, the mode, its badge and the
 * stat pack. YOU RACE IN (net/quick_when.h When): "at most" from the server's clocks, "about" from the race's end or live laps, "after this race" where a
 * server of the last facts says no end; SOONEST RACE FOR YOU names the hero card's lobby where any lobby has a number.
 *
 * Controls: Up/Down and L/R step through the hero card and the rows; A joins the focused lobby; B back to Online. The
 * pointer: hover is the focus, a click A, the wheel and the bars scroll (over RACERS its list, else the table).
 * Direction D: pure white words, true black, one green plate (JOIN). The chat's lines at rest: three at most here, under the table (menu_social.c ms_rest_most).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_tree.h"
#include "menu_ui.h"
#include "menu_titleart.h"
#include "menu_online.h"
#include "menu_social.h"
#include "menu_quick.h"
#include "menu_garage.h"
#include "menu_lobby.h"
#include "menu_lobby_words.h"

/* ---- the words' sizes: the still's (its px at 1440 lines x 3/4: an em in 1080ths). m2's size is Blender's, the font's
 * ascender to descender (menu_font.c em_per_size, 0.635 em for every Saira face): taken as the still's, the words
 * were 0.635 of its size (2026-11-20). Converted here, in this page's text calls only ---- */
static float em(int face, float size)
{
    const float k = menu_gx_atlas ? menu_gx_atlas->face[face].em_per_size : 0;
    return (k > 0 ? size / k : size) * ML_TEXT;   /* (the lobby pages' one text scale: menu_lobby.h) */
}
static void qtx(float x, float y, int face, const char *s, float size, int align, uint32_t rgba)
{
    m2_tx(x, y, face, s, em(face, size), align, rgba);
}
static float qtw(int face, const char *s, float size) { return m2_tw(face, s, em(face, size)); }

/* ---- the layout, 1080ths (qp-mockups tools/r_b3.py, layout B3: its px at 1440 lines x 3/4). The table is anchored at
 * the frame's right, its columns at what their content needs; the hero card fills the rest up to 30 from it, at most
 * B3's (a 16:9 frame: B3 exactly), its picture 16:9 and the facts' column beside it (a narrower frame: a smaller
 * picture, never the facts' column) ---- */
#define HX0 72.0f                 /* the hero card */
#define HY0 196.5f
#define HX1_MOST 954.0f           /* ... its right edge at most (B3's: 16:9) */
#define HY1 975.0f
#define IX0 90.0f                 /* its inner left edge (the picture's, the words') */
#define PX IX0                    /* its picture: 16:9, at most PW_MOST wide */
#define PY 214.5f
#define PW_MOST 588.0f
#define FACTS_GAP 21.0f           /* the picture to the facts' column */
#define FACTS_W 237.0f            /* the facts' column */
#define EMB 30.0f                 /* a racer's avatar emblem */
#define LINE 36.0f                /* a racers line's pitch */
#define LINES 4                   /* racers lines in view; more scroll */
#define TW 900.0f                 /* the table's width (its right edge: the frame's less 36) */
#define LTOP 196.5f
#define LHEAD (LTOP + 33.0f)
#define LY0 (LTOP + 63.0f)        /* its rows' top */
#define RH 111.0f
#define ROWS_SHOWN 4
#define C_PIC 18.0f               /* the columns, from the table's left edge */
#define PIC_W 108.0f
#define PIC_H 60.75f
#define C_NAME 141.0f
#define NAME_W 217.5f
#define C_SEATS 379.5f
#define C_NOW 502.5f
#define NOW_W 165.0f
#define C_WHEN 688.5f
#define PING_IN 27.0f             /* PING's right edge in from the table's (the scroll bar's lane) */
#define TITLE_X 72.0f
#define TITLE_Y 154.5f
#define TITLE_SIZE 66.0f
#define WELL 0x171917FFu
#define RAISED 0x232623FFu
#define HOVER 0x2F332FFFu
#define OUTLINE 0x3C413CFFu
#define WARN 0xFF9F1AFFu
#define LIVE_RED 0xFF4D4DFFu
#define OTHER_LINE_A 0.38f        /* a lobby of another release line: faded */

/* the pointer's items: 0x9800..0x98FF (README.md "Pointer item ranges") */
enum {
    HT_HERO = 0x9800,             /* the hero card (its JOIN) */
    HT_ROW = 0x9801,              /* + a row's index (MO_LOBBIES) */
    HT_TABLE = 0x9810,            /* the table's panel (the wheel) */
    HT_RACERS = 0x9811,           /* the hero card's RACERS list (its wheel; hover: the hero card) */
    HT_END = 0x9820
};

static struct {
    int ready;
    double now, last;
    const menu_online_view *v;
    int hero;                     /* the hero card's lobby (the view's index; -1: none named, A queues) */
    int soonest;                  /* ... named by its YOU RACE IN (else by ANY LOBBY's rule) */
    int row[MO_LOBBIES], nrow;    /* the table's lobbies (the view's indices), the server's order */
    int focus;                    /* 0 the hero card, 1.. a row */
    char focus_id[48];            /* the focused lobby's id, kept across the list's changes */
    int follow;                   /* the table scrolls to the focused row (the pad's step; not the pointer's hover) */
    mui_scroll sc;
    mui_scroll rsc;               /* the hero card's RACERS list */
    char rsc_id[48];              /* ... of this lobby (another hero: back to its top) */
    float W, lx1;
    /* the pointer: its place (1080ths), held, a click for the next update */
    float px, py;
    int pvalid, pheld, pwas;
    int click;
    uint32_t click_btn;
    char joined[48];
    int left;                     /* A has joined a lobby: the page goes (no live view asked for again) */
    int at_rest;                  /* the page at rest (no change of page): the live view is asked for only then */
    char why_id[48];              /* A on a lobby this game cannot join: that lobby, and when (its row says why a while) */
    /* a join on its way: the page waits here for the server's answer (the lobby's page only once the lobby is the
     * player's), so a refusal never opens an empty page */
    int asking;
    double ask_at;
    uint32_t ask_refusals;        /* the view's refused_count when asked */
    /* the last refusal, shown by state: FULL the lobby's row stands full (its seats all taken, no join); GONE the
     * lobby leaves the list at once and its row fades out, its seats empty */
    char ref_id[48];
    int ref_kind;                 /* MO_REFUSED_* (0 none) */
    double ref_at;
    mo_lobby ref_snap;            /* GONE: the lobby as last listed */
    double why_at;
    float hy1;                    /* the hero card's foot as drawn: eased to its content's (no lobby: a short card) */
    double hy1_at;
} Q;
#define WHY_S 2.5

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static uint32_t with_a(uint32_t c, float a) { return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f); }

/* ---- the lobbies: the hero's, the table's, the focus kept on its lobby ---- */
static const mo_lobby *lobby(int i) { return Q.v && i >= 0 && i < Q.v->nlobby ? &Q.v->lobby[i] : NULL; }
static const mo_lobby *focused(void) { return Q.focus == 0 ? lobby(Q.hero) : Q.focus <= Q.nrow ? lobby(Q.row[Q.focus - 1]) : NULL; }
#define REF_S 8.0                 /* a refusal's mark stands this long at most (the next status says the same by then) */
#define GONE_S 1.6                /* a gone lobby's row fades out over this */
#define PULSE_S 1.2               /* a row that did not take the A: its ring, amber, fading */
static int ref_is(const mo_lobby *l, int kind)
{
    return Q.ref_kind == kind && l && !strcmp(Q.ref_id, l->id) && Q.now - Q.ref_at < REF_S;
}
static int full(const mo_lobby *l) { return (l->capacity > 0 && l->players >= l->capacity) || ref_is(l, MO_REFUSED_FULL); }
static int shown_players(const mo_lobby *l) { return ref_is(l, MO_REFUSED_FULL) && l->capacity > 0 ? l->capacity : l->players; }
/* a lobby to name when the one named cannot be (refused full, gone): the first this game can join with room; -1 none */
static int another(void)
{
    for (int i = 0; Q.v && i < Q.v->nlobby; i++)
        if (Q.v->lobby[i].joinable && !full(&Q.v->lobby[i]) && !ref_is(&Q.v->lobby[i], MO_REFUSED_GONE))
            return i;
    return -1;
}
/* SOONEST RACE FOR YOU: the joinable lobby with room whose YOU RACE IN is the least (-1: none has a number) */
static int soonest(void)
{
    int best = -1;
    for (int i = 0; Q.v && i < Q.v->nlobby; i++) {
        const mo_lobby *l = &Q.v->lobby[i];
        if (l->joinable && !full(l) && l->when_ms >= 0 && (best < 0 || l->when_ms < Q.v->lobby[best].when_ms))
            best = i;
    }
    return best;
}
/* YOU RACE IN: the record's (menu_lobby_words.h lw_listed: the clock "1:24" and its kind, the seats, FULL) */
static lw_record listed(const mo_lobby *l)
{
    lw_record r;
    lw_listed(l, l && full(l), &r);
    return r;
}
/* a clock's share left, for its ring: of the most its lobby's figure has shown (a figure that jumps up starts again) */
static float when_share(const mo_lobby *l)
{
    static struct { char id[48]; int most; double seen; } w[MO_LOBBIES + 2];
    int at = 0;
    for (int i = 0; i < MO_LOBBIES + 2; i++) {
        if (!strcmp(w[i].id, l->id)) {
            at = i;
            break;
        }
        if (w[i].seen < w[at].seen)
            at = i;
    }
    if (strcmp(w[at].id, l->id) || l->when_ms > w[at].most + 1500)
        snprintf(w[at].id, sizeof w[at].id, "%s", l->id), w[at].most = l->when_ms;
    w[at].seen = Q.now;
    return w[at].most > 0 ? (float)l->when_ms / (float)w[at].most : 0;
}
/* a race runs and no figure is given (the server said no end, or no live laps): the words "after this race"
 * (net/quick_when.h When) */
static int after_race(const mo_lobby *l)
{
    return l->stage == MO_RACING && l->when_ms < 0 && l->starts_at <= 0;
}
/* the lobby list is the server's now: the link is up and the status's last ask was answered. Else (the server gone, the
 * link connecting, the status unanswered) the list kept is the past: no lobby, no count, no JOIN; the count line's
 * place says why in the Online page's own words (menu_online.c mo_online_line's: "No server", "Connecting", "No
 * answer"; that line itself still counts the list kept when an ask fails after one was answered) */
static int live_list(void) { return Q.v && Q.v->status_ok && !Q.v->status_failed && mo_server() >= 2; }
static const char *list_word(void)
{
    return mo_server() == 0 ? "No server" : mo_server() < 2 ? "Connecting" : Q.v && Q.v->status_failed ? "No answer" : "";
}
static void read_lobbies(void)
{
    Q.v = mo_view();
    if (!live_list()) {
        Q.hero = -1, Q.soonest = 0, Q.nrow = 0, Q.focus = 0;
        return;
    }
    Q.hero = soonest();
    Q.soonest = Q.hero >= 0;
    if (Q.hero < 0)
        Q.hero = Q.v ? mo_any_lobby() : -1;
    if (lobby(Q.hero) && (ref_is(lobby(Q.hero), MO_REFUSED_GONE) || ref_is(lobby(Q.hero), MO_REFUSED_FULL)))
        Q.hero = another(), Q.soonest = 0;   /* (the lobby that refused the player is not the one offered) */
    Q.nrow = 0;
    for (int i = 0; Q.v && i < Q.v->nlobby && i < MO_LOBBIES; i++)
        if (i != Q.hero && !ref_is(&Q.v->lobby[i], MO_REFUSED_GONE))
            Q.row[Q.nrow++] = i;
    if (Q.focus_id[0]) {   /* the focused lobby where the list has it now (the hero card's when it is the hero's) */
        int f = -1;
        if (lobby(Q.hero) && !strcmp(lobby(Q.hero)->id, Q.focus_id))
            f = 0;
        for (int r = 0; f < 0 && r < Q.nrow; r++)
            if (!strcmp(lobby(Q.row[r])->id, Q.focus_id))
                f = r + 1;
        if (f >= 0)
            Q.focus = f;
    }
    if (Q.focus > Q.nrow)
        Q.focus = Q.nrow;
    const mo_lobby *l = focused();
    snprintf(Q.focus_id, sizeof Q.focus_id, "%s", l ? l->id : "");
}
static void set_focus(int f, int follow)
{
    f = f < 0 ? 0 : f > Q.nrow ? Q.nrow : f;
    if (f != Q.focus)
        fprintf(stderr, "menu: quick play: the focus on %s %d (%s)\n", f ? "row" : "the hero card", f, follow ? "the pad" : "the pointer");
    Q.focus = f, Q.follow = follow;
    const mo_lobby *l = focused();
    snprintf(Q.focus_id, sizeof Q.focus_id, "%s", l ? l->id : "");
}
/* the table keeps the focused row in view */
static void follow_focus(void)
{
    if (!Q.follow || Q.focus < 1)
        return;
    const float top = (float)(Q.focus - 1) * RH, mx = fmaxf(0, Q.sc.content - Q.sc.view);
    if (top < Q.sc.target)
        Q.sc.target = top;
    else if (top + RH > Q.sc.target + Q.sc.view)
        Q.sc.target = top + RH - Q.sc.view;
    Q.sc.target = fminf(fmaxf(Q.sc.target, 0), mx), Q.sc.vel = 0;
}

void mqp_frame(double now, int shown)
{
    Q.now = now;
    if (!Q.ready)
        mui_scroll_init(&Q.sc, RH / 3, 0), mui_scroll_init(&Q.rsc, LINE, 0), Q.ready = 1;
    if (shown)
        ms_rest_most(3);   /* the chat's lines at rest: three here, under the table (README.md "The chat box") */
}
void mqp_enter(double now, const char *lobby_id)
{
    mqp_frame(now, 1);
    snprintf(Q.focus_id, sizeof Q.focus_id, "%s", lobby_id ? lobby_id : "");
    Q.focus = 0, Q.click = 0, Q.joined[0] = 0, Q.left = 0, Q.asking = 0;
    read_lobbies();
    Q.sc.offset = Q.sc.target = 0;
    Q.follow = 1;
    mui_scroll_set_content(&Q.sc, (float)Q.nrow * RH, ROWS_SHOWN * RH);
    follow_focus();
    Q.sc.offset = Q.sc.target;
}
void mqp_title_place(float *x, float *y, float *size) { *x = TITLE_X, *y = TITLE_Y, *size = em(MENU_DISPLAY, TITLE_SIZE) / ML_TEXT; }
const char *mqp_joined(void) { return Q.joined; }

/* A on the focused lobby: the hero card's (none named: the queue, as ANY LOBBY), a row's */
static int join(void)
{
    if (!live_list())
        return MQP_STAY;   /* (no list now: nothing to join, the queue not asked) */
    const int i = Q.focus == 0 ? Q.hero : Q.focus <= Q.nrow ? Q.row[Q.focus - 1] : -1;
    if (Q.focus > 0 && i < 0)
        return MQP_STAY;
    const mo_lobby *l = lobby(i);
    if (l && !l->joinable) {   /* (another version's: never joined; its row says why) */
        snprintf(Q.why_id, sizeof Q.why_id, "%s", l->id);
        Q.why_at = Q.now;
        fprintf(stderr, "menu: quick play: A on lobby %s, of another version (%s): not joined\n", l->id, l->line[0] ? l->line : "no line");
        return MQP_STAY;
    }
    if (l && full(l)) {   /* a full lobby takes nobody: no join asked; its row's ring says so */
        snprintf(Q.why_id, sizeof Q.why_id, "%s", l->id);
        Q.why_at = Q.now;
        fprintf(stderr, "menu: quick play: A on lobby %s, full (%d/%d): not joined\n", l->id, shown_players(l), l->capacity);
        return MQP_STAY;
    }
    const int mine = l && Q.v->in_lobby && !strcmp(Q.v->lobby_id, l->id);
    if (!mo_quick_join(l ? i : -1))
        return MQP_STAY;
    snprintf(Q.joined, sizeof Q.joined, "%s", l ? l->id : "");
    if (mine) {   /* (already the player's lobby: its page again) */
        Q.left = 1;
        return MQP_LOBBY;
    }
    Q.asking = 1, Q.ask_at = Q.now, Q.ask_refusals = (uint32_t)Q.v->refused_count;
    Q.ref_kind = 0;
    if (l)
        Q.ref_snap = *l;
    fprintf(stderr, "menu: quick play: %s asked: the page waits for the server's answer\n", l ? l->id : "the queue");
    return MQP_STAY;
}
int mqp_can_join(void)
{
    if (!live_list() || Q.asking)
        return 0;
    const mo_lobby *l = focused();
    return l ? l->joinable && !full(l) : Q.focus == 0 ? 2 : 0;   /* (2: no lobby named, A opens a new one) */
}
/* the server's answer to the join asked: the lobby is the player's (its page), or the refusal, shown by state */
static int answer(void)
{
    if (Q.v && Q.v->in_lobby) {
        Q.asking = 0, Q.left = 1;
        fprintf(stderr, "menu: quick play: joined %s after %.2f s: its page\n", Q.v->lobby_id, Q.now - Q.ask_at);
        return MQP_LOBBY;
    }
    if (Q.v && (uint32_t)Q.v->refused_count != Q.ask_refusals) {
        Q.asking = 0;
        Q.ref_kind = Q.v->refused_kind == MO_REFUSED_FULL ? MO_REFUSED_FULL : Q.joined[0] ? MO_REFUSED_GONE : 0;
        snprintf(Q.ref_id, sizeof Q.ref_id, "%s", Q.joined);
        Q.ref_at = Q.now;
        snprintf(Q.why_id, sizeof Q.why_id, "%s", Q.joined), Q.why_at = Q.now;
        if (Q.ref_kind == MO_REFUSED_FULL)
            snprintf(Q.focus_id, sizeof Q.focus_id, "%s", Q.joined);   /* (the focus on its row, now full) */
        fprintf(stderr, "menu: quick play: the join of %s was refused (%s): shown on Quick Play as %s\n",
                Q.joined[0] ? Q.joined : "the queue", Q.v->refused,
                Q.ref_kind == MO_REFUSED_FULL ? "a full row" : Q.ref_kind ? "a row that goes" : "nothing (the queue)");
        read_lobbies();
    } else if (Q.now - Q.ask_at > 6.0 || !live_list()) {
        Q.asking = 0;
        fprintf(stderr, "menu: quick play: no answer to the join after %.1f s: the page stays\n", Q.now - Q.ask_at);
    }
    return MQP_STAY;
}

int mqp_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat)
{
    (void)held;
    const double dt = Q.last > 0 && now > Q.last ? now - Q.last : 0;
    Q.now = now, Q.last = now;
    read_lobbies();
    mui_scroll_set_content(&Q.sc, (float)Q.nrow * RH, ROWS_SHOWN * RH);
    int r = MQP_STAY;
    if (Q.asking) {   /* (a join on its way: nothing else is asked until its answer) */
        if (answer() == MQP_LOBBY)
            return MQP_LOBBY;
        if (Q.asking)
            pressed = 0, repeat = 0, Q.click = 0;
    }
    const uint32_t step = pressed | repeat;
    if (pressed & MENU_BTN_BACK)
        return MQP_LEAVE;
    if (step & (MENU_BTN_UP | MENU_BTN_L))
        set_focus(Q.focus - 1, 1);
    if (step & (MENU_BTN_DOWN | MENU_BTN_R))
        set_focus(Q.focus + 1, 1);
    if (pressed & MENU_BTN_OK)
        r = join();
    /* the pointer: a click A on its lobby, the wheel the table (up: RIGHT); the bar's drag and paging are the shared
     * bar's (menu_ui.h mui_bar: mui_scroll_update takes its asks) */
    if (Q.click) {
        const int it = Q.click;
        const uint32_t b = Q.click_btn;
        Q.click = 0;
        if (b & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {
            if (it == HT_RACERS)
                mui_scroll_wheel(&Q.rsc, (b & MENU_BTN_RIGHT) ? 1.0f : -1.0f);
            else if (it >= HT_ROW && it < HT_END)
                mui_scroll_wheel(&Q.sc, (b & MENU_BTN_RIGHT) ? 1.0f : -1.0f), Q.follow = 0;
        } else if (b == MENU_BTN_OK && r == MQP_STAY && (it == HT_HERO || it == HT_RACERS || (it >= HT_ROW && it < HT_ROW + Q.nrow))) {
            set_focus(it == HT_HERO || it == HT_RACERS ? 0 : it - HT_ROW + 1, 0);
            r = join();
        }
    }
    follow_focus();
    mui_scroll_update(&Q.sc, 0, dt);
    {   /* the RACERS list: back to its top when the hero card names another lobby */
        const mo_lobby *h = lobby(Q.hero);
        if (strcmp(Q.rsc_id, h ? h->id : "")) {
            snprintf(Q.rsc_id, sizeof Q.rsc_id, "%s", h ? h->id : "");
            Q.rsc.offset = Q.rsc.target = Q.rsc.vel = 0;
        }
        mui_scroll_update(&Q.rsc, 0, dt);
    }
    return r;
}

/* ---- the pointer ---- */
int mqp_pointer_at(float x, float y, int *look)
{
    *look = 0;
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (id < HT_HERO || id >= HT_END)
        return -1;
    if (id == HT_TABLE)
        return id;   /* (the plain pointer: the wheel only) */
    *look = 1;
    return id;
}
int mqp_hover(int it, int apply)
{
    int f = -1;
    if (it == HT_HERO || it == HT_RACERS)
        f = 0;
    else if (it >= HT_ROW && it < HT_ROW + Q.nrow)
        f = it - HT_ROW + 1;
    if (f < 0)
        return 0;
    if (apply && f != Q.focus)
        set_focus(f, 0);
    return 1;
}
void mqp_click(int item, uint32_t button)
{
    if (item >= HT_HERO && item < HT_END)
        Q.click = item, Q.click_btn = button;
}
void mqp_pointer(float x, float y, int valid, int held)
{
    Q.px = mui_from_efb_x(x), Q.py = mui_from_efb_y(y), Q.pvalid = valid, Q.pheld = held & 1;
}

/* ==== the drawing ==== */
/* the house fit rule: a word too long for its room shrinks to FIT_FLOOR of its size, then is cut with "..." (never
 * over its neighbour) */
#define FIT_FLOOR 0.8f
static void text_fit(float x, float y, int face, const char *s, float size, int align, uint32_t c, float room)
{
    char t[160];
    snprintf(t, sizeof t, "%s", s);
    if (room > 0 && qtw(face, t, size) > room)
        size = fmaxf(size * FIT_FLOOR, size * room / qtw(face, t, size));
    if (room > 0 && qtw(face, t, size) > room) {
        size_t n = strlen(t);
        while (n > 0) {
            while (n > 0 && ((unsigned char)t[n - 1] & 0xC0) == 0x80)
                n--;
            if (n > 0)
                n--;
            char u[168];
            snprintf(u, sizeof u, "%.*s...", (int)n, s);
            if (qtw(face, u, size) <= room || n == 0) {
                snprintf(t, sizeof t, "%s", u);
                break;
            }
        }
    }
    qtx(x, y, face, t, size, align, c);
}
/* a chip: x its left end, y its middle; its width */
static float chip(float x, float y, const char *word, uint32_t bg, uint32_t fg, int face, float size, float h)
{
    const float w = qtw(face, word, size) + 22.5f;
    m2_rrect(x, y - h / 2, x + w, y + h / 2, 4.5f, bg);
    qtx(x + w / 2 + (face == MENU_DISPLAY ? 1.5f : 0), y, face, word, size, 2, fg);
    return w;
}
/* the race's progress cut into its laps, by laps only: the laps done whole, the rest empty */
static void lap_bar(float x, float y, float w, int lap, int laps, float h, float gap, float a)
{
    if (laps < 1)
        return;
    const float seg = (w - gap * (float)(laps - 1)) / (float)laps;
    for (int i = 0; i < laps; i++) {
        const float sx = x + (float)i * (seg + gap);
        m2_rrect(sx, y, sx + seg, y + h, h / 2, with_a(i < lap - 1 ? TC(MENU_WHITE) : OUTLINE, a));
    }
}
/* a progress that is no laps (a clock run down, the racers out): the share done white over the outline tone */
static void share_bar(float x, float y, float w, float done, float h, float a)
{
    done = clamp01(done);
    m2_rrect(x, y, x + w, y + h, h / 2, with_a(OUTLINE, a));
    if (done * w >= h)
        m2_rrect(x, y, x + done * w, y + h, h / 2, with_a(TC(MENU_WHITE), a));
}
/* the seats as dots, ten a row: the racers white, the rest the outline tone */
static void seat_dots(float x, float y, int filled, int total, float a)
{
    const float r = 3.375f, pitch = 10.5f;
    for (int i = 0; i < total && i < 60; i++)
        m2_disc(x + (float)(i % 10) * pitch + r, y + (float)(i / 10) * pitch + r, r,
                with_a(i < filled ? TC(MENU_WHITE) : OUTLINE, a));
}
/* a course's picture (the disc's) over the box, cut to the box's shape and to the band y0c..y1c; 0 with none */
static int course_still(int course, float x0, float y0, float x1, float y1, float y0c, float y1c, float a)
{
    if (menu_gx_mask_pass || course < 0)
        return 0;
    float uv[4];
    const menu_gx_image im = title_art_venue(course, uv);
    if (!im)
        return 0;
    int iw = 1, ih = 1;
    menu_gx_image_size(im, &iw, &ih);
    const float A = (float)iw * (uv[2] - uv[0]) / ((float)ih * (uv[3] - uv[1])), B = (x1 - x0) / (y1 - y0);
    float s0 = uv[0], s1 = uv[2], t0 = uv[1], t1 = uv[3];
    if (B < A) {
        const float c = (1 - B / A) / 2 * (s1 - s0);
        s0 += c, s1 -= c;
    } else {
        const float c = (1 - A / B) / 2 * (t1 - t0);
        t0 += c, t1 -= c;
    }
    const float c0 = fmaxf(y0, y0c), c1 = fminf(y1, y1c);
    if (!(c1 > c0))
        return 1;
    const float k0 = (c0 - y0) / (y1 - y0), k1 = (c1 - y0) / (y1 - y0), u0 = t0 + (t1 - t0) * k0, u1 = t0 + (t1 - t0) * k1;
    const uint32_t tint = with_a(0xFFFFFFFFu, a);
    menu_gx_vert v[4] = {{m2_x_efb(x0), m2_y_efb(c0), -0.5f, tint, s0, u0}, {m2_x_efb(x1), m2_y_efb(c0), -0.5f, tint, s1, u0},
                         {m2_x_efb(x1), m2_y_efb(c1), -0.5f, tint, s1, u1}, {m2_x_efb(x0), m2_y_efb(c1), -0.5f, tint, s0, u1}};
    menu_gx_draw(MENU_GX_QUADS, v, 4, im);
    return 1;
}
static void race_time(int ms, char *out, size_t n)   /* 1'02" (the race's own way of saying a time) */
{
    const int s = ms / 1000;
    snprintf(out, n, "%d'%02d\"", s / 60, s % 60);
}

/* ---- a race's progress, as its mode says it (mo_lobby.progress; the hero's picture and the table's NOW alike) ---- */
/* a CPU's name: its machine's pilot ("CPU" when not known) */
static const char *pilot(int machine, char *out, size_t n)
{
    out[0] = 0;
    if (machine >= 0)
        garage_pilot_name(machine, out, n);
    if (!out[0])
        snprintf(out, n, "CPU");
    return out;
}
typedef struct {
    char big[48];                 /* "LAP 2/3", "3:12 LEFT", "8 LEFT", "23 POINTS" */
    char sub[64];                 /* under it: "Leader 1'02"", "4 knocked out", "Leader Okafor" */
    char leader[64];              /* the hero's picture's right: "Leader Okafor" ("" none) */
    float share;                  /* the bar: the share done (0..1); BAR_LAPS by laps; BAR_NONE no bar */
} qprog;
#define BAR_LAPS (-1.0f)
#define BAR_NONE (-2.0f)
/* 0: no progress to say (no live data from its race yet: the stage's word stands). The laps when the mode says none
 * (a server from before, a kind this game does not know: the laps too) */
static int progress_words(const mo_lobby *l, qprog *p)
{
    memset(p, 0, sizeof *p);
    char who[64] = "", t[24];
    if (l->leader[0])
        snprintf(who, sizeof who, "%s", l->leader_machine >= 0 ? pilot(l->leader_machine, t, sizeof t) : l->leader);
    if (l->progress == MO_PROGRESS_TIME && l->length_ms > 0) {
        char c[16];
        lw_clock(l->left_ms, c, sizeof c);
        snprintf(p->big, sizeof p->big, "%s LEFT", c);
        p->share = 1.0f - (float)l->left_ms / (float)l->length_ms;
        if (who[0])
            snprintf(p->sub, sizeof p->sub, "Leader %s", who);
        else if (l->knocked > 0)
            snprintf(p->sub, sizeof p->sub, "%d knocked out", l->knocked);
    } else if (l->progress == MO_PROGRESS_PLAYERS && l->left >= 0) {
        snprintf(p->big, sizeof p->big, "%d LEFT", l->left);
        p->share = (float)l->out / (float)(l->left + l->out > 1 ? l->left + l->out - 1 : 1);
        if (l->out > 0)
            snprintf(p->sub, sizeof p->sub, "%d knocked out", l->out);
    } else if (l->progress == MO_PROGRESS_SCORE) {
        snprintf(who, sizeof who, "%s", l->score_machine >= 0 ? pilot(l->score_machine, t, sizeof t) : l->score_leader);
        if (l->score_metres)
            snprintf(p->big, sizeof p->big, "%.0f M", (double)l->score);
        else
            snprintf(p->big, sizeof p->big, "%.0f %s", (double)l->score, l->score_label[0] ? l->score_label : "POINTS");
        p->share = BAR_NONE;
        snprintf(p->sub, sizeof p->sub, "Leader %s", who);
    } else if (l->lap > 0 && l->laps > 0) {   /* the laps: the mode says none, or a kind this game does not know */
        snprintf(p->big, sizeof p->big, "%s", listed(l).lap);   /* (LAP 2/3, FINAL LAP: the record's) */
        p->share = BAR_LAPS;
        if (l->knocked > 0)
            snprintf(p->sub, sizeof p->sub, "%d knocked out", l->knocked);
        else if (l->leader_ms >= 0) {
            race_time(l->leader_ms, t, sizeof t);
            snprintf(p->sub, sizeof p->sub, "Leader %s", t);
        }
    } else
        return 0;
    if (who[0])
        snprintf(p->leader, sizeof p->leader, "Leader %s", who);
    return 1;
}
static void progress_bar(const mo_lobby *l, const qprog *p, float x, float y, float w, float h, float gap, float a)
{
    if (p->share == BAR_LAPS)
        lap_bar(x, y, w, l->lap, l->laps, h, gap, a);
    else if (p->share >= 0)
        share_bar(x, y, w, p->share, h, a);
}

/* ---- the hero card ---- */
/* its places on this frame: the table's left edge less 30 at most B3's; the picture as wide as leaves the facts'
 * column its room, at most B3's, 16:9 */
static float hx1(void) { return fminf(HX1_MOST, Q.lx1 - TW - 30); }
static float ix1(void) { return hx1() - 18; }
static float pw(void) { return fmaxf(160, fminf(PW_MOST, ix1() - IX0 - FACTS_GAP - FACTS_W)); }
static float ph(void) { return pw() * 9.0f / 16.0f; }

/* one fact beside the picture: its label, its value under it over as many lines as it needs (broken at its " · ",
 * then at words), none past y_most (the last cut with "..."); the y after it. No value: nothing, its place to the next */
static float fact_col(float x, float y, const char *label, const char *value, float room, float y_most, float a)
{
    if (!value || !value[0] || y + 27 > y_most)
        return y;
    qtx(x, y, MENU_UI, label, 27.75f, 0, with_a(TC(MENU_FAINT), a));
    if (MT_ON) {   /* (the driver's tree: the fact by its label's code word, MODE: "mode"; its value whole) */
        char k[16];
        size_t n = 0;
        for (; label[n] && n + 1 < sizeof k; n++)
            k[n] = (char)(label[n] >= 'A' && label[n] <= 'Z' ? label[n] + 32 : label[n]);
        k[n] = 0;
        mt_node_(mt_k("%s", k), MT_TEXT, label, 0, 0, value);
        m2_tree_rect(x, y - 15, x + room, y + 42);
    }
    /* the value's pieces: its parts between " · ", each part's words when the part alone is too wide */
    char line[160] = "";
    float ly = y + 27;
    const char *s = value;
    while (*s) {
        const char *dot = strstr(s, " \xC2\xB7 ");
        const size_t n = dot ? (size_t)(dot - s) : strlen(s);
        char part[160];
        snprintf(part, sizeof part, "%.*s", (int)n, s);
        s = dot ? dot + 4 : s + n;
        /* the part's words, each laid where it fits: after the line with " · " (the part's first) or " " */
        int first = 1;
        for (char *w = strtok(part, " "); w; w = strtok(NULL, " "), first = 0) {
            char t[200];
            snprintf(t, sizeof t, "%s%s%s", line, line[0] ? (first ? " \xC2\xB7 " : " ") : "", w);
            if (!line[0] || qtw(MENU_UI, t, 30) <= room) {
                snprintf(line, sizeof line, "%s", t);
                continue;
            }
            if (ly + 28.5f > y_most) {   /* (no room for another line: this one says the rest is cut) */
                snprintf(t, sizeof t, "%s ...", line);
                text_fit(x, ly, MENU_UI, t, 30, 0, with_a(TC(MENU_WHITE), a), room);
                return ly + 42.0f;
            }
            text_fit(x, ly, MENU_UI, line, 30, 0, with_a(TC(MENU_WHITE), a), room);
            ly += 28.5f;
            snprintf(line, sizeof line, "%s", w);
        }
    }
    text_fit(x, ly, MENU_UI, line, 30, 0, with_a(TC(MENU_WHITE), a), room);
    return ly + 42.0f;
}
/* Quick Play's rule line `label` ("Mode", "Stats": menu_online.h mo_rule_line), NULL none */
static const mo_rule_line *qp_rule(const char *label)
{
    for (int i = 0; Q.v && Q.v->qp_rules && i < Q.v->qp_nline && i < MO_RULE_LINES; i++)
        if (!strcmp(Q.v->qp_line[i].label, label))
            return &Q.v->qp_line[i];
    return NULL;
}
/* the hero's RULES row: Quick Play's rule lines (the link's helper, net/custom_rules.h rules::Lines: the essentials
 * always, every other rule only as its deviation) less the essentials the card says elsewhere (Mode and Laps in MODE,
 * Stats in STATS, Racers in RACERS n/m): "CPU racers: Vote", then each deviation, " · " between. Only where the lobby's
 * race is Quick Play's own: a race with a mode's badge, or of a mode not Quick Play's, races a card's rules, which the
 * status does not carry: no row then. l NULL: a new lobby's (Quick Play's own). 0: no row (no rules said, or none left
 * to say) */
static int rules_words(const mo_lobby *l, char *out, size_t n)
{
    out[0] = 0;
    if (!Q.v || !Q.v->qp_rules || (l && l->badge[0]))
        return 0;
    const mo_rule_line *m = qp_rule("Mode");
    if (l && l->mode[0] && (!m || strcmp(m->value, l->mode)))
        return 0;
    size_t k = 0;
    for (int i = 0; i < Q.v->qp_nline && i < MO_RULE_LINES; i++) {
        const mo_rule_line *r = &Q.v->qp_line[i];
        if (!r->value[0] || !strcmp(r->label, "Mode") || !strcmp(r->label, "Laps") || !strcmp(r->label, "Stats") ||
            !strcmp(r->label, "Racers"))
            continue;
        const int w = snprintf(out + k, n - k, "%s%s: %s", k ? " \xC2\xB7 " : "", r->label, r->value);
        if (w < 0 || (size_t)w >= n - k)
            break;
        k += (size_t)w;
    }
    return k > 0;
}

/* RACERS: every racer of the lobby as a name (a CPU its machine's pilot, a faint CPU after it), the avatar's emblem in
 * front where its face is here (ml_face, its image made; none, hidden or on its way: no emblem, no room),
 * the player themself under a gold line; flowing left to right over lines of LINE, LINES in view, the list scrolling
 * past that (the wheel over it, the shared scroll bar: menu_ui.h mui_bar). Never "+n more" */
typedef struct {
    float x, w;
    int line;
    const mo_racer *r;
    menu_gx_image im;
    char name[48];
} qracer;
__attribute__((unused)) static int racers_flow(const mo_lobby *l, float x0, float x1, qracer *out)
{
    float x = x0;
    int line = 0, n = 0;
    for (int i = 0; i < l->nracer && i < MO_LOBBY_RACERS; i++) {
        qracer *q = &out[n++];
        q->r = &l->racer[i];
        const uint32_t face = q->r->cpu_machine < 0 ? ml_face(Q.v, q->r->avatar, q->r->avatar_state, 0) : 0;
        q->im = !menu_gx_mask_pass && face ? mo_emblem_image(face) : 0;   /* (the status names no emblem: the avatar) */
        if (q->r->cpu_machine >= 0)
            pilot(q->r->cpu_machine, q->name, sizeof q->name);
        else
            snprintf(q->name, sizeof q->name, "%s", q->r->name);
        q->w = (q->im ? EMB + 10.5f : 0) + qtw(MENU_UI, q->name, 30) + (q->r->cpu_machine >= 0 ? 9 + qtw(MENU_UI, "CPU", 27.75f) : 0);
        q->w = fminf(q->w, x1 - x0);
        if (x > x0 && x + q->w > x1)
            x = x0, line++;
        q->x = x, q->line = line;
        x += q->w + 27;
    }
    return n;
}
/* A lobby's players by name in the area of its seats (the owner, 2026-11-20: "Every player is a slot in those 30 ...
 * CPUs don't count"; 2026-11-29: no seat number, no box around an empty seat): a player's emblem and name (the player
 * themself over a gold line), across, row by row. A CPU takes no row */
static void seat_grid(const mo_lobby *l, float gx0, float gy0, float gx1, int cols, float pitch, float a)
{
    const float cw = (gx1 - gx0) / (float)cols, eh = fminf(EMB, pitch - 4.5f);
    const mo_racer *who[30];
    int n = 0;
    for (int i = 0; i < l->nracer && i < MO_LOBBY_RACERS && n < 30; i++)
        if (l->racer[i].cpu_machine < 0)
            who[n++] = &l->racer[i];
    /* its players only (a free seat draws nothing: RACERS n/m beside says it), across the card's width row by row (12
     * names, 5 across: 5 + 5 + 2), only the rows needed; each by the one row (ml_name_row) */
    const int shown = n < 30 ? n : 30;
    mt_push("seats", MT_LIST, NULL, 0, 0);
    mt_list(shown, 0);
    for (int k = 0; k < shown; k++) {
        const float x = gx0 + (float)(k % cols) * cw, cy = gy0 + (float)(k / cols) * pitch + pitch / 2, xe = x + cw - 12;
        const mo_racer *r = who[k];
        const int me = r->me;
        const uint32_t pic = ml_face(Q.v, r->avatar, r->avatar_state, 0);   /* (the status names no emblem) */
        char drawn[64];
        ml_name_row(x, cy, xe, eh, pic, r->name, 27.75f, me, with_a(TC(MENU_WHITE), a), a, NULL, drawn, sizeof drawn);
        /* the driver's tree: a racer by its place in the list from 1 (the ids as before), its name as drawn */
        mt_node(mt_k("%d", k + 1), MT_SLOT, drawn, 0, MT_IF(me, MT_CHECKED), NULL);
        m2_tree_rect(x, cy - pitch / 2, xe, cy + pitch / 2);
    }
    mt_pop();
}
/* RACERS: the lobby's seats (seat_grid), five across; its players of its room, and its race's CPUs as a count apart */
static void racers_list(const mo_lobby *l, float y0, float a, int grid)
{
    const float lx0 = IX0 + qtw(MENU_UI, "RACERS", 27.75f) + 27, lx1 = ix1() - 3;
    char s[32];
    int cpus = 0;
    for (int i = 0; i < l->nracer && i < MO_LOBBY_RACERS; i++)
        cpus += l->racer[i].cpu_machine >= 0;
    qtx(IX0, y0 + 12, MENU_UI, "RACERS", 27.75f, 0, with_a(TC(MENU_FAINT), a));
    snprintf(s, sizeof s, "%d/%d", l->players, l->capacity > 0 ? l->capacity : 30);
    qtx(IX0, y0 + 12 + 36, MENU_DISPLAY, s, 30, 0, with_a(TC(MENU_WHITE), a));
    if (cpus > 0) {   /* (CPUs take no seat: counted apart) */
        snprintf(s, sizeof s, "CPU %d", cpus);
        qtx(IX0, y0 + 12 + 72, MENU_UI, s, 27.75f, 0, with_a(TC(MENU_FAINT), a));
    }
    mui_scroll_set_content(&Q.rsc, 1, 1);   /* (every seat is in view: nothing scrolls) */
    if (!grid)
        return;   /* (the seats stand in the picture's place: a lobby with no course yet) */
    m2_hit(HT_RACERS, lx0 - 9, y0, ix1() + 15, y0 + 6 * 24);
    mt_push("racers", MT_PANEL, "RACERS", HT_RACERS, 0);
    snprintf(s, sizeof s, "%d/%d", l->players, l->capacity > 0 ? l->capacity : 30);
    mt_value(s);
    seat_grid(l, lx0, y0, lx1, 5, 24, a);
    mt_pop();
}

static void draw_hero(float a)
{
    const mo_lobby *l = lobby(Q.hero);
    const float HX1 = hx1(), IX1 = ix1(), PW = pw(), PH = ph(), FX = PX + PW + FACTS_GAP, foot = PY + PH;
    /* no lobby (A makes a new one): no list, no picture; the card is what a new lobby would be (Quick Play's MODE,
     * STATS and RULES, as the server says them; none known: nothing) over NEW LOBBY, as tall as that and no taller.
     * Its foot eases (~200 ms, out) between that and a lobby's card; its top and the page's other cards stay put */
    char nmode[64] = "", npack[64] = "", nrules[256] = "";
    float target = HY1;
    if (!l && live_list()) {
        const mo_rule_line *qm = qp_rule("Mode"), *qs = qp_rule("Stats");
        snprintf(nmode, sizeof nmode, "%s", qm ? qm->value : "");
        snprintf(npack, sizeof npack, "%s", qs ? qs->value : "");
        rules_words(NULL, nrules, sizeof nrules);
        const int nf = (nmode[0] != 0) + (npack[0] != 0) + (nrules[0] != 0);
        target = PY + (nf ? 16.5f + 69.0f * (float)nf + (nrules[0] && qtw(MENU_UI, nrules, 30) > IX1 - IX0 ? 28.5f : 0) : 0)
                 + 18 + 84 + 18;   /* (the facts, then NEW LOBBY's plate and its margins) */
    }
    {
        const float dt = Q.hy1_at > 0 && Q.now > Q.hy1_at && Q.now - Q.hy1_at < 0.25 ? (float)(Q.now - Q.hy1_at) : 0;
        Q.hy1 = Q.hy1 <= 0 ? target : Q.hy1 + (target - Q.hy1) * (1 - expf(-dt / 0.06f));
        if (fabsf(Q.hy1 - target) < 0.25f)
            Q.hy1 = target;
        Q.hy1_at = Q.now;
    }
    const float hy1 = Q.hy1;
    m2_group(0, 1, a);
    m2_rrect(HX0, HY0, HX1, hy1, 14, with_a(WELL, a));
    m2_hit(HT_HERO, HX0, HY0, HX1, hy1);
    if (!live_list()) {   /* (the list is not the server's now: the card empty, no JOIN) */
        mt_node("hero", MT_CARD, NULL, HT_HERO, MT_IF(Q.focus == 0, MT_FOCUSED) | MT_BUSY, NULL);
        m2_tree_rect(HX0, HY0, HX1, hy1);
        if (!menu_gx_mask_pass)
            m2_rrect(PX, PY, PX + PW, foot, 6.75f, with_a(RAISED, a));
        return;
    }
    /* the driver's tree: the hero card (the lobby it offers: its number the label, its venue the value), its facts,
     * RACERS and its seats, JOIN */
    mt_push("hero", MT_CARD, l ? mt_k("Lobby %d", l->number) : NULL, HT_HERO, MT_IF(Q.focus == 0, MT_FOCUSED));
    m2_tree_rect(HX0, HY0, HX1, hy1);
    if (!l && hy1 < HY1 - 1) {   /* (a new lobby's facts, down the card's top; clipped to its foot while it moves) */
        float fy = PY + 16.5f;
        fy = fact_col(IX0, fy, "MODE", nmode, IX1 - IX0, hy1 - 102, a);
        fy = fact_col(IX0, fy, "STATS", npack, IX1 - IX0, hy1 - 102, a);
        fact_col(IX0, fy, "RULES", nrules, IX1 - IX0, hy1 - 102, a);
    }
    /* the picture: the live race once the view is ready (a cut), the course's still until then, else the well */
    int live = 0;
    /* a lobby with no course yet has no picture to show: its seats stand in the picture's place (never an empty box) */
    const int seats_big = l && !l->course_name[0] && l->stage != MO_RACING;
    if (seats_big)
        seat_grid(l, PX, PY + 3, PX + PW, 3, (PH - 6) / 10, a);
    if (!menu_gx_mask_pass && l && !seats_big) {   /* (no lobby: no picture and no box in its place: the seats below) */
        if (l && l->stage == MO_RACING && Q.at_rest && !Q.left) {   /* (not while the page comes or goes) */
            const float x0 = m2_x_efb(PX), y0 = m2_y_efb(PY), x1 = m2_x_efb(PX + PW), y1 = m2_y_efb(foot);
            live = menu_hero_frame(l->id, (uint32_t)(x0 + 0.5f), (uint32_t)(y0 + 0.5f), (uint32_t)(x1 - x0 + 0.5f),
                                   (uint32_t)(y1 - y0 + 0.5f));
        }
        if (!live && !(l && course_still(l->course_name[0] ? l->course : -1, PX, PY, PX + PW, foot, PY, foot, a)))
            m2_rrect(PX, PY, PX + PW, foot, 6.75f, with_a(RAISED, a));
        /* its foot darkened so the race's state reads on any course */
        for (int i = 0; i < 24; i++) {   /* (strips edge to edge: none drawn twice) */
            const float y0 = foot - 127.5f + (float)i * 127.5f / 24, y1 = foot - 127.5f + (float)(i + 1) * 127.5f / 24;
            m2_rrect(PX, y0, PX + PW, y1, 0, with_a(0x000000FFu, a * 0.784f * powf(((float)i + 0.5f) / 24, 1.3f)));
        }
    }
    float cx = 105;
    if (live) {   /* LIVE, the red dot: only while the live picture shows */
        cx += chip(cx, 249, "LIVE", with_a(0x000000FFu, 0.86f * a), with_a(TC(MENU_WHITE), a), MENU_DISPLAY, 27.75f, 37.5f) + 18;
        m2_disc(cx, 249, 6.75f, with_a(LIVE_RED, a));
        cx += 16.5f;
    }
    char s[96];
    if (l) {
        snprintf(s, sizeof s, "Lobby %d", l->number);
        if (seats_big)   /* (no picture to stand on: over the lobby's state word) */
            qtx(IX0, foot + 33, MENU_UI, s, 27.75f, 0, with_a(TC(MENU_FAINT), a));
        else
            qtx(cx, 249, MENU_UI, s, 27.75f, 0, with_a(TC(MENU_WHITE), a));
    }
    /* the race's state over the picture's foot: its progress as its mode says it (the laps when it says none) */
    qprog p;
    if (l && l->stage == MO_RACING && progress_words(l, &p)) {
        qtx(PX + 18, foot - 60, MENU_DISPLAY, p.big, 33, 0, with_a(TC(MENU_WHITE), a));
        progress_bar(l, &p, PX + 18, foot - 30, PW - 36, 7.5f, 6, a);
        if (p.leader[0])
            text_fit(PX + PW - 18, foot - 60, MENU_UI, p.leader, 27.75f, 1, with_a(TC(MENU_WHITE), a),
                     PW - 36 - qtw(MENU_DISPLAY, p.big, 33) - 24);
    } else if (l && l->course_name[0]) {   /* (racing with no live data from its race yet; with no course yet the
                                            *  card's big line says what the lobby does) */
        qtx(PX + 18, foot - 60, MENU_DISPLAY, listed(l).now.caps, 33, 0, with_a(TC(MENU_WHITE), a));
    }
    /* the facts beside the picture, label over value: the race's mode and laps, its stat pack, the relay, the rules */
    if (l) {
        char mode[64] = "";
        if (l->mode[0] && l->stage == MO_RACING && l->laps > 0)
            snprintf(mode, sizeof mode, "%s \xC2\xB7 %d lap%s", l->mode, l->laps, l->laps == 1 ? "" : "s");
        else if (l->mode[0])
            snprintf(mode, sizeof mode, "%s", l->mode);
        else if (l->stage == MO_RACING && l->laps > 0)
            snprintf(mode, sizeof mode, "%d lap%s", l->laps, l->laps == 1 ? "" : "s");
        /* a lobby still gathering races Quick Play's own rules: its mode and stat pack are Quick Play's (the server's
         * LobbyList.quickPlay) until a race says its own */
        const mo_rule_line *qm = qp_rule("Mode"), *qs = qp_rule("Stats");
        if (!mode[0] && l->stage == MO_GATHERING && !l->course_name[0] && qm)
            snprintf(mode, sizeof mode, "%s", qm->value);
        const char *pack = l->pack[0] ? l->pack : l->stage == MO_GATHERING && !l->course_name[0] && qs ? qs->value : "";
        /* the relay: its region and this game's round trip to it (each only where known) */
        char relay[64] = "";
        if (l->region[0] && l->ping_ms >= 0)
            snprintf(relay, sizeof relay, "%s \xC2\xB7 %d ms", l->region, l->ping_ms);
        else if (l->region[0])
            snprintf(relay, sizeof relay, "%s", l->region);
        else if (l->ping_ms >= 0)
            snprintf(relay, sizeof relay, "%d ms", l->ping_ms);
        char rules[256];
        rules_words(l, rules, sizeof rules);
        const float room = IX1 - FX, most = foot - 6;
        float fy = PY + 16.5f;
        fy = fact_col(FX, fy, "MODE", mode, room, most, a);
        fy = fact_col(FX, fy, "STATS", pack, room, most, a);
        fy = fact_col(FX, fy, "RELAY", relay, room, most, a);
        fact_col(FX, fy, "RULES", rules, room, most, a);
    }
    /* what it is: the soonest race for the player where the server's facts give one, else ANY LOBBY's rule */
    /* (no caption over the lobby named: the owner, 2026-11-20, found ANY LOBBY / A NEW LOBBY confusing) */
    char venue[64] = "", course[64] = "";
    if (l && l->course_name[0])
        mo_course_words(l->course_name, venue, sizeof venue, course, sizeof course);
    for (char *c = venue; *c; c++)
        *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    if (l && !l->course_name[0]) {
        /* no course yet: what the lobby does in the venue's place, and under it only what the status says (the vote's
         * or the machine choice's time left, the start vote's minimum; nothing when it says none) */
        const lw_record r = listed(l);
        snprintf(venue, sizeof venue, "%s", r.now.caps);
        snprintf(course, sizeof course, "%s", r.now.clock);
    }
    text_fit(IX0 - 1.5f, foot + 78, MENU_DISPLAY, venue, 66, 0, with_a(TC(MENU_WHITE), a), IX1 - IX0);
    if (MT_ON && l) {   /* (the driver's tree: the card's value is its venue and course as drawn) */
        mt_node_("venue", MT_TEXT, NULL, 0, 0, venue);
        m2_tree_rect(IX0, foot + 45, IX1, foot + 105);
        mt_node_("course", MT_TEXT, NULL, 0, 0, course);
        m2_tree_rect(IX0, foot + 105, IX1, foot + 141);
    }
    text_fit(IX0, foot + 123, MENU_UI, course, 30, 0, with_a(TC(MENU_DIM), a), IX1 - IX0);
    if (l) {   /* who is in it */
        m2_line(IX0, foot + 156, IX1, foot + 156, 1.5f, with_a(OUTLINE, 0.78f * a));
        racers_list(l, foot + 165, a, !seats_big);
    }
    /* JOIN: the page's one primary (a white plate under it with the focus); YOU RACE IN at its right where a fact
     * gives it (the time, at most or about; "Starts at n racers"), else JOIN alone */
    const float gh = 84, d = gh * MT.plate_lean, gw = IX1 - IX0 - 34.5f, gy = hy1 - (HY1 - 913.5f), gx = 96 + d / 2;   /* (on the card's foot) */
    if (Q.focus == 0)
        m2_plate(gx - 6, gy, gw + 12, gh + 12, with_a(TC(MENU_WHITE), a));
    m2_plate(gx, gy, gw, gh, with_a(TC(MENU_ACCENT), a));
    m2_disc(145.5f, gy, 22.5f, with_a(TC(MENU_BLACK), a));
    if (Q.asking && !menu_gx_mask_pass) {   /* the join on its way: a ring turning round A */
        const float t = (float)fmod(Q.now - Q.ask_at, 0.9) / 0.9f;
        ml_ring(145.5f, gy, 29.25f, 4.5f, t, t + 0.3f, with_a(TC(MENU_BLACK), a));
    }
    qtx(145.5f, gy, MENU_UI, "A", 27.75f, 2, with_a(TC(MENU_ACCENT), a));
    qtx(184.5f, gy, MENU_DISPLAY, l ? "JOIN" : "NEW LOBBY", 45, 0, with_a(TC(MENU_BLACK), a));   /* (the word is what A does) */
    mt_node("join", MT_BUTTON, l ? "JOIN" : "NEW LOBBY", 0, MT_IF(Q.focus == 0, MT_FOCUSED) | MT_IF(Q.asking, MT_BUSY), NULL);
    m2_tree_rect(gx - d / 2, gy - gh / 2, gx + gw + d / 2, gy + gh / 2);
    /* when the player would race, drawn, no words: a clock with its ring draining (an estimate: the ring in dashes);
     * a lobby waiting for racers as the seats it takes to start, filled by those there, n/m; a race with no figure as
     * the race's own progress running to its end */
    char t[24];
    const float wx = gx + gw - 12 - d / 2, left = 184.5f + qtw(MENU_DISPLAY, "JOIN", 45) + 30;
    const uint32_t ink = with_a(TC(MENU_BLACK), a), track = with_a(TC(MENU_BLACK), 0.25f * a);
    const lw_record you = listed(l);
    if (l && you.you.clock[0]) {
        qtx(wx, gy, MENU_DISPLAY, you.you.clock, 45, 1, ink);
        const float tw = fmaxf(qtw(MENU_DISPLAY, you.you.clock, 45), qtw(MENU_DISPLAY, "0:00", 45));
        ml_timer(wx - tw - 16.5f - 21, gy, 21, 6.75f, when_share(l), you.you.kind == LW_ABOUT ? 12 : 0, track, ink);
    } else if (l && you.you.seats) {
        snprintf(t, sizeof t, "%s", you.you.count);
        qtx(wx, gy, MENU_DISPLAY, t, 45, 1, ink);
        const float room = wx - qtw(MENU_DISPLAY, t, 45) - 21 - left, gap = l->starts_at > 12 ? 4.5f : 9;
        const float s = fminf(30, (room - gap * (float)(l->starts_at - 1)) / (float)l->starts_at);
        if (s >= 5 && !menu_gx_mask_pass)
            ml_seats(wx - qtw(MENU_DISPLAY, t, 45) - 21 - ((float)l->starts_at * (s + gap) - gap), gy, s, gap, l->players,
                     l->starts_at, Q.now, TC(MENU_BLACK), TC(MENU_BLACK), a);
    } else if (l && after_race(l) && !menu_gx_mask_pass) {
        qprog p;
        const float bw = fminf(240, wx - left), bx = wx - bw;
        if (progress_words(l, &p) && p.share == BAR_LAPS && l->laps > 0) {
            const float gap2 = 6, seg = (bw - gap2 * (float)(l->laps - 1)) / (float)l->laps;
            for (int i = 0; i < l->laps && seg > 2; i++)
                m2_rrect(bx + (float)i * (seg + gap2), gy - 5.25f, bx + (float)i * (seg + gap2) + seg, gy + 5.25f, 5.25f, i < l->lap - 1 ? ink : track);
        } else if (progress_words(l, &p) && p.share >= 0) {
            m2_rrect(bx, gy - 5.25f, bx + bw, gy + 5.25f, 5.25f, track);
            if (clamp01(p.share) * bw >= 10.5f)
                m2_rrect(bx, gy - 5.25f, bx + clamp01(p.share) * bw, gy + 5.25f, 5.25f, ink);
        }
    }
    mt_pop();
}

/* ---- the table ---- */
static void draw_row(int r, float y, float a, float y0c, float y1c)
{
    const mo_lobby *l = r < 0 ? &Q.ref_snap : lobby(Q.row[r]);   /* (r < 0: the lobby that went, as last listed) */
    if (!l)
        return;
    const lw_record rec = listed(l);                   /* (its words and clocks: the record's) */
    const float x1 = Q.lx1, x = x1 - TW, cy = y + RH / 2;
    const int other = !l->joinable, takes = r >= 0 && l->joinable && !full(l);
    const float la = other ? a * OTHER_LINE_A : a;   /* (the lobby that went: a is its fade) */
    m2_group(0, 1, a);
    if (r >= 0 && Q.focus == r + 1) {   /* the focus: the raised slab and its ring (white only where A joins) */
        m2_rrect(x + 9, fmaxf(y + 4.5f, y0c), x1 - 9, fminf(y + RH - 4.5f, y1c), 6.75f, with_a(HOVER, a));
        if (y + 4.5f >= y0c - 0.5f && y + RH - 4.5f <= y1c + 0.5f)
            m2_ring(x + 9 - 5.25f, y + 4.5f - 5.25f, x1 - 9 + 5.25f, y + RH - 4.5f + 5.25f, 12, 2.25f,
                    with_a(takes ? TC(MENU_WHITE) : OUTLINE, a));
    }
    if (r >= 0 && !other && Q.why_id[0] && !strcmp(Q.why_id, l->id) && Q.now - Q.why_at < PULSE_S && !menu_gx_mask_pass
        && y + 4.5f >= y0c - 0.5f && y + RH - 4.5f <= y1c + 0.5f)   /* it did not take the A: the ring amber, fading */
        m2_ring(x + 9 - 5.25f, y + 4.5f - 5.25f, x1 - 9 + 5.25f, y + RH - 4.5f + 5.25f, 12, 3.0f,
                with_a(WARN, a * (1 - (float)((Q.now - Q.why_at) / PULSE_S))));
    if (r > 0 && y >= y0c - 0.5f)
        m2_line(x + 18, y, x1 - 18, y, 1.5f, with_a(OUTLINE, 0.63f * a));
    if (r >= 0)
        m2_hit(HT_ROW + r, x + 9, fmaxf(y, y0c), x1 - 9, fminf(y + RH, y1c));
    const float px0 = x + C_PIC, py0 = cy - PIC_H / 2;
    if (!course_still(l->course_name[0] ? l->course : -1, px0, py0, px0 + PIC_W, py0 + PIC_H, y0c, y1c, la)
        && !menu_gx_mask_pass && py0 >= y0c && py0 + PIC_H <= y1c)
        m2_rrect(px0, py0, px0 + PIC_W, py0 + PIC_H, 6.75f, with_a(RAISED, la));
    char s[64];
    snprintf(s, sizeof s, "%d", l->number);
    chip(px0 + 4.5f, py0 + 18.75f, s, with_a(0x000000FFu, 0.82f * la), with_a(TC(MENU_WHITE), la), MENU_DISPLAY, 27.75f, 30);
    char venue[64] = "", course[64] = "";
    if (l->course_name[0])
        mo_course_words(l->course_name, venue, sizeof venue, course, sizeof course);
    for (char *p = venue; *p; p++)
        *p = (char)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
    /* the driver's tree: the row by the lobby's id; its number the label, its venue the value */
    if (r >= 0)
        mt_node(mt_kid("", l->id), MT_ROW, mt_k("Lobby %d", l->number), HT_ROW + r,
                MT_IF(Q.focus == r + 1, MT_FOCUSED) | MT_IF(other, MT_DISABLED), venue);
    /* the course, and the race's mode's badge under it (a spicy mode's): the venue's line has no room for it */
    const float vy = cy - 31.5f;
    text_fit(x + C_NAME, vy, MENU_DISPLAY, venue, 33, 0, with_a(TC(MENU_WHITE), la), NAME_W);
    text_fit(x + C_NAME, vy + 30, MENU_UI, course, 27.75f, 0, with_a(TC(MENU_DIM), la), NAME_W);
    if (l->badge[0])
        chip(x + C_NAME, vy + 63, l->badge, with_a(WARN, la), with_a(TC(MENU_BLACK), la), MENU_UI, 27.75f, 27);
    else if (r >= 0 && (l->pack[0] || (l->stage == MO_RACING && l->laps > 0))) {   /* its laps and its stat pack, always */
        char f[96] = "";
        if (l->stage == MO_RACING && l->laps > 0)
            snprintf(f, sizeof f, "%d lap%s", l->laps, l->laps == 1 ? "" : "s");
        if (l->pack[0])
            snprintf(f + strlen(f), sizeof f - strlen(f), "%s%s", f[0] ? " \xC2\xB7 " : "", l->pack);
        text_fit(x + C_NAME, vy + 60, MENU_UI, f, 27.75f, 0, with_a(TC(MENU_FAINT), la), NAME_W);
    }
    const int cap = l->capacity > 0 ? l->capacity : 30;
    const int here = r < 0 ? 0 : shown_players(l);   /* (the lobby that went: its seats empty) */
    snprintf(s, sizeof s, "%d/%d", here, cap);
    qtx(x + C_SEATS, cy - 22.5f, MENU_DISPLAY, s, 30, 0, with_a(TC(MENU_WHITE), la));
    if (!menu_gx_mask_pass)
        seat_dots(x + C_SEATS, cy - 4.5f, here, cap, la);
    if (r < 0)
        return;
    if (other) {   /* another version (a line not this game's, or no line and another build): its version, faded */
        if (l->line[0])
            snprintf(s, sizeof s, "Version %s", l->line);
        else
            snprintf(s, sizeof s, "Other version");   /* (it names no line: no number to say) */
        chip(x + C_NOW, cy - 16.5f, s, with_a(WARN, a), with_a(TC(MENU_BLACK), a), MENU_UI, 27.75f, 34.5f);
        if (Q.why_id[0] && !strcmp(Q.why_id, l->id) && Q.now - Q.why_at < WHY_S)   /* (A on it: why it does nothing) */
            qtx(x + C_NOW, cy + 24, MENU_UI, "Can't join from this version", 27.75f, 0, with_a(TC(MENU_WHITE), a));
        return;
    }
    /* NOW: the race's progress as its mode says it (the laps when it says none) and what it means; or what the lobby
     * does */
    qprog p;
    if (l->stage == MO_RACING && progress_words(l, &p)) {
        text_fit(x + C_NOW, cy - 27, MENU_DISPLAY, p.big, 30, 0, with_a(TC(MENU_WHITE), a), NOW_W);
        if (!menu_gx_mask_pass)
            progress_bar(l, &p, x + C_NOW, cy - 3, NOW_W, 6.75f, 4.5f, a);
        text_fit(x + C_NOW, cy + 28.5f, MENU_UI, p.sub, 27.75f, 0, with_a(TC(MENU_DIM), a), NOW_W);
    } else if (l->stage == MO_RACING)
        qtx(x + C_NOW, cy - 16.5f, MENU_DISPLAY, rec.now.caps, 30, 0, with_a(TC(MENU_WHITE), a));
    else {
        text_fit(x + C_NOW, cy - 16.5f, MENU_DISPLAY, rec.now.caps, 30, 0, with_a(TC(MENU_WHITE), a), NOW_W);
        if (l->stage == MO_GATHERING) {
            if (rec.now.count[0])
                snprintf(s, sizeof s, "%s", rec.now.count);
            else
                snprintf(s, sizeof s, "%d racer%s", l->players, l->players == 1 ? "" : "s");
            text_fit(x + C_NOW, cy + 19.5f, MENU_UI, s, 27.75f, 0, with_a(TC(MENU_DIM), a), NOW_W);
        }
    }
    /* RACE IN: FULL; the time (at most, about) where a fact gives it; "Starts at n racers"; else blank */
    char t[24];
    const float when_w = x1 - PING_IN - qtw(MENU_UI, "000", 33) - 12 - (x + C_WHEN);
    if (rec.you.term == LW_FULL)
        qtx(x + C_WHEN, cy - 12, MENU_DISPLAY, rec.you.caps, 42, 0, with_a(TC(MENU_FAINT), a));
    else if (rec.you.clock[0]) {   /* a clock, its ring draining (an estimate: dashes) */
        ml_timer(x + C_WHEN + 15, cy, 15, 4.5f, when_share(l), rec.you.kind == LW_ABOUT ? 12 : 0, with_a(OUTLINE, a),
                 with_a(TC(MENU_WHITE), a));
        qtx(x + C_WHEN + 30 + 12, cy, MENU_DISPLAY, rec.you.clock, 45, 0, with_a(TC(MENU_WHITE), a));
    } else if (rec.you.seats && !menu_gx_mask_pass) {   /* waiting for racers: the seats it takes to start */
        const float gap = l->starts_at > 8 ? 3 : 6, s = fminf(18, (when_w - gap * (float)(l->starts_at - 1)) / (float)l->starts_at);
        if (s >= 4)
            ml_seats(x + C_WHEN, cy, s, gap, l->players, l->starts_at, Q.now, TC(MENU_WHITE), TC(MENU_FAINT), a);
    }   /* (a race with no figure: its progress is the NOW column's bar) */
    /* PING: this game's round trip to the lobby's relay, where measured (else blank) */
    if (l->ping_ms >= 0) {
        snprintf(t, sizeof t, "%d", l->ping_ms);
        const int rel = l->region[0] != 0;   /* (its relay under the ping, where the server names it) */
        text_fit(x1 - PING_IN, cy - (rel ? 13.5f : 0), MENU_UI, t, 33, 1, with_a(TC(MENU_WHITE), a), x1 - PING_IN - (x + C_WHEN) - qtw(MENU_DISPLAY, "0:00", 45) - 12);
        if (rel)
            text_fit(x1 - PING_IN, cy + 16.5f, MENU_UI, l->region, 27.75f, 1, with_a(TC(MENU_FAINT), a), 96);
    }
}
static void draw_table(float a)
{
    /* the lobby that went (a join refused: no such lobby): its row a moment more, fading, where the table has room */
    const float gone = Q.ref_kind == MO_REFUSED_GONE && Q.nrow < ROWS_SHOWN ? 1 - (float)((Q.now - Q.ref_at) / GONE_S) : 0;
    const int nshow = Q.nrow + (gone > 0 ? 1 : 0);
    const float x1 = Q.lx1, x0 = x1 - TW, shown = (float)(nshow < ROWS_SHOWN ? (nshow > 0 ? nshow : 1) : ROWS_SHOWN);
    const float y1 = LY0 + shown * RH, py1 = y1 + 7.5f;
    m2_group(0, 1, a);
    m2_rrect(x0, LTOP, x1, py1, 14, with_a(WELL, a));
    m2_hit(HT_TABLE, x0, LTOP, x1, py1);
    mt_push("table", MT_LIST, "OTHER LOBBIES", HT_TABLE, 0);
    qtx(x0 + 21, LHEAD, MENU_DISPLAY, "OTHER LOBBIES", 33, 0, with_a(TC(MENU_WHITE), a));
    qtx(x0 + C_SEATS, LHEAD, MENU_UI, "RACERS", 27.75f, 0, with_a(TC(MENU_FAINT), a));
    qtx(x0 + C_NOW, LHEAD, MENU_UI, "NOW", 27.75f, 0, with_a(TC(MENU_FAINT), a));
    qtx(x0 + C_WHEN, LHEAD, MENU_UI, "RACE IN", 27.75f, 0, with_a(TC(MENU_FAINT), a));
    qtx(x1 - PING_IN, LHEAD, MENU_UI, "PING", 27.75f, 1, with_a(TC(MENU_FAINT), a));
    /* the rows in view (a row partly out fades, gone a third of the way out: its words never reach the head or past
     * the panel; its picture is cut at the edge) */
    int first = 0, end = 0;
    float top[MO_LOBBIES + 1];
    for (int i = 0; i <= Q.nrow; i++)
        top[i] = (float)i * RH;
    mui_rows_visible(&Q.sc, top, Q.nrow, &first, &end);
    mt_list(Q.nrow, first);
    for (int r = first; r < end; r++) {
        const float y = LY0 + top[r] - Q.sc.offset;
        const float out = y < LY0 ? LY0 - y : y + RH > y1 ? y + RH - y1 : 0, k = clamp01(1 - out / (RH * 0.33f));
        if (k > 0.004f)
            draw_row(r, y, a * k, LY0, y1);
    }
    if (gone > 0)
        draw_row(-1, LY0 + (float)Q.nrow * RH, a * gone, LY0, y1);
    m2_group(0, 1, a);
    mui_scroll_draw_bar(&Q.sc, x1 - 10, LY0 + 6, y1 - 6, a);   /* (the shared scroll bar, menu_ui.h mui_bar) */
    mt_pop();
}

/* the still's soft black falloffs (qp.py gradient: from the left over 1500, the top over 285, the bottom over 240):
 * the race stays seen, quieter under the page's words; strips edge to edge */
static void falloff(float a)
{
    if (menu_gx_mask_pass)
        return;
    enum { N = 40 };
    for (int i = 0; i < N; i++) {
        const float u0 = (float)i / N, u1 = (float)(i + 1) / N, k = powf(1 - (u0 + u1) / 2, 1.5f);
        m2_rrect(1500 * u0, 0, 1500 * u1, 1080, 0, with_a(0x000000FFu, a * 0.745f * k));
        m2_rrect(0, 285 * u0, Q.W, 285 * u1, 0, with_a(0x000000FFu, a * 0.667f * k));
        m2_rrect(0, 1080 - 240 * u1, Q.W, 1080 - 240 * u0, 0, with_a(0x000000FFu, a * 0.667f * k));
    }
}

void mqp_draw(double now, float appear, int word_at_rest, int title_own, float aspect, uint32_t picture_width)
{
    Q.now = now;
    if (appear <= 0.002f)
        return;
    Q.W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    Q.lx1 = Q.W - 36;
    if (!Q.v)
        read_lobbies();
    const float a = clamp01(appear * 1.5f);
    Q.at_rest = word_at_rest;
    m2_group(0, 1, 1);
    falloff(a);
    /* the title (Online's anchor glides into it: drawn here when no anchor does, at the count line's alpha: the two
     * come in together; from the lobby's page there is no anchor), the parent over it, the counts beside it */
    m2_group(0, 1, a);
    qtx(75, 78, MENU_DISPLAY, "ONLINE", 30 / ML_TEXT, 0, TC(MENU_FAINT));   /* (the titles: the menu's own size) */
    m2_group(0, 1, title_own ? a : 0);
    qtx(TITLE_X, TITLE_Y, MENU_DISPLAY, "QUICK PLAY", TITLE_SIZE / ML_TEXT, 0, TC(MENU_WHITE));
    if (title_own)
        mt_node("heading", MT_TEXT, "QUICK PLAY", 0, 0, NULL);
    if (Q.v && (Q.v->status_ok || Q.v->status_failed)) {
        char s[64];
        if (live_list())
            snprintf(s, sizeof s, "%d lobb%s \xC2\xB7 %d racing", Q.v->nlobby_all, Q.v->nlobby_all == 1 ? "y" : "ies", Q.v->racing_all);
        else
            snprintf(s, sizeof s, "%s", list_word());
        m2_group(0, 1, a);
        qtx(TITLE_X + qtw(MENU_DISPLAY, "QUICK PLAY", TITLE_SIZE / ML_TEXT) + 30, 160.5f, MENU_UI, s, 30, 0, TC(MENU_DIM));
        mt_node("counts", MT_TEXT, NULL, 0, 0, s);
    }
    draw_hero(a);
    draw_table(a);
    m2_group(0, 1, 1);
}
