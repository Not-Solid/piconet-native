/* menu_social.c: the chat box (menu_social.h; README.md "The chat box"). The owner, 2026-11-19: "I'm thinking it should
 * be like how WOW or FF14 have a single chat box that you can change channels. The global shout channel and then the
 * local channel, which would in this case be the lobby." Of three looks the owner took C, the tower ("Look C is what
 * I'm most going for").
 *   one log   both channels' lines in the order they came (menu_online.c's log), each its own black tile: a bar of its
 *             channel's colour down the left edge and the name in it (Lobby green, Global blue; the player's own name
 *             gold), the words under the name
 *   at rest   the newest tiles in the bottom right corner over the page, each for REST_SHOW s then fading
 *   solid     under the pointer, or focused (Tab, a pad's Z): a solid column with every line kept (the wheel, the pad's
 *             up and down), the line to type at its foot behind a leaning plate naming the channel; a fold button
 *   typing    Enter (anywhere the box shows), a click on the line, A when focused (the pad's on-screen keyboard);
 *             Tab, a click on the plate (its list) or /g /global /l /lobby /s /say change the channel; Esc leaves
 *   a name    a click or right-click on one (a pad: X on the chosen line): Reply, Mute (this program's own choice,
 *             never sent), View (a racer of the lobby), Hide emblems, Report (a player of the lobby)
 *   folded    a small mark in the corner, the green dot on it for lines come since (never a count)
 * No one's status beyond the lobby shows (no online list or count: it waits for accounts and status privacy).
 * The tiles are one function in two sizes (TILE_BOX, TILE_COMPACT): ms_feed_draw puts the newest in a caller's slot
 * (the race's feed). Direction D (Launcher.App Theme.axaml): true black, pure white, tiles 9, chips and inputs 6, the
 * floating panel 14, the leaning plate for what is active, 200 ms EaseOut. Our drawing only (host memory).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menu.h"
#include "menu_glyph.h"
#include "menu_internal.h"
#include "menu_social.h"
#include "menu_lobby.h"
#include "menu_lobby_words.h"
#include "menu_tree.h"
#include "menu_tune.h"

#define GOLD 0xFFD500FFu         /* Theme GoldColor: the player's own name only */
#define BLUE 0x4DA3FFFFu         /* Theme GemSapphire, at full strength: the Global channel */
#define PANEL 0x080908EBu        /* the solid column: near black over the race */
#define RAISED 0x232623FFu       /* a tile in the solid column, the name's menu (Theme Raised) */
#define HOVER 0x2F332FFFu        /* one tone up under the pointer (Theme Hover) */
#define WELL 0x171917FFu         /* the line's ground (Theme Well) */
#define OUTLINE 0x3C413CFFu      /* an input's line (Theme Outline) */
#define REST_TILE 0x000000D0u    /* a tile at rest */

enum { CH_LOBBY = 0, CH_GLOBAL = 1 };   /* menu_online's chat channels */
static uint32_t ch_colour(int ch) { return ch == CH_LOBBY ? TC(MENU_ACCENT) : BLUE; }
static const char *const CH_NAME[2] = {"Lobby", "Global"};

/* the box's place (1080ths): its right edge M in from the screen's, its foot over the hints' row, the solid column
 * COL_W wide up to COL_TOP (the page's top right words stay clear) */
#define M 28.0f
#define FOOT (1080.0f - 104.0f)
#define COL_W 560.0f
#define COL_TOP 470.0f
#define MARK 64.0f               /* the folded mark's square */
#define LINE_H 46.0f             /* the line typed (and the plate) */
#define REST_SHOW 10.0           /* a line at rest shows this long, then fades */
#define REST_FADE 1.5
#define REST_MOST 5              /* tiles at rest at most (a page may ask for fewer: ms_rest_most) */
static int s_rest_most = REST_MOST, s_rest_most_next = REST_MOST;
/* (the cap holds at once too, for the pictures until the next ms_update: a page change runs no ms_update, and a page
 * arriving or leaving drawn over the page before kept its five lines over the table) */
void ms_rest_most(int most)
{
    s_rest_most_next = most > 0 && most < REST_MOST ? most : REST_MOST;
    if (s_rest_most_next < s_rest_most)
        s_rest_most = s_rest_most_next;
}
#define CAME_IN 0.25             /* a new tile rises in */
#define NOTE_S 6.0               /* the server's reason for a refusal, a report's answer */

/* the tiles' two sizes: the box's (the name over the words, wrapped) and a feed's compact one (one line, the words cut) */
typedef struct tile_style {
    float maxw, bar, pad_l, pad_r, pad_t, pad_b, name_sz, name_h, sz, lh, gap;
    int one_line;
} tile_style;
static const tile_style TILE_BOX = {COL_W - 20, 5, 17, 14, 7, 7, 21, 23, 24, 27, 6, 0};
static const tile_style TILE_COMPACT = {470, 4, 14, 12, 0, 0, 20, 0, 22, 36, 5, 1};

static struct {
    int ready;
    int folded;                  /* folded to the mark (the fold button), until Tab, Z, Enter or a click on the mark */
    int focus;                   /* Tab or a pad's Z: the box takes the buttons */
    int typing;                  /* the line is open: ONE line for the box and the race's chat (chat-072: no page change,
                                    stage, load or hand-over closes it or empties it; only Enter (sent), Esc or B do) */
    int shown;                   /* the box shows (this update's page is one of its pages): an open line has the keys
                                    only where it shows (the box, or the race's chat: ms_race_typing) */
    int typed_from_focus;        /* Esc goes back to the focus (else out of the box) */
    double focus_at;             /* when the focus last came or went (ms_amount) */
    int hover;                   /* the pointer on the box: solid */
    double solid_at;
    int ch;                      /* the channel spoken in */
    int want;                    /* the channel chosen (Lobby: Global while in no lobby, Lobby again in one) */
    int list;                    /* the plate's list of channels is open */
    int back;                    /* lines scrolled back from the newest (solid) */
    uint32_t chosen;             /* the pad's chosen line (its seq; 0 none) */
    struct { int open, sel; uint32_t seq; double at; } menu;   /* a name's menu: the line it is of */
    int down;                    /* the place the left button went down on (PL_*), PL_NONE none */
    int dot;                     /* lines come while folded */
    mui_field field;
    mui_osk osk;
    char muted[64][52];          /* muted senders by id ("n:" + the name when no id): this program's own, never sent */
    int nmuted;
    int note_seen, emblem_note_seen;
    double note_at, emblem_note_at;
    uint32_t added;              /* mo_log_added when last taken */
    int seen_ready;
    int enter_asked;             /* the keyboard's Enter taken for the box's line (menu_chat_style; ms_race_update) */
    int pinned;                  /* "still" (menu_chat_style 2): the column opened by a click, until a click away or the fold */
    char sent[MUI_FIELD_BYTES];  /* the last line sent, until the server took it or refused it (a refusal gives it back) */
    double sent_at;
    int sent_refusals;           /* the view's chat_refused when it was sent */
} S;
static double s_now;
static float s_a = 1;            /* this drawing's alpha */
/* when each line came (by seq; 0 not yet shown: it starts when the box next shows; -1 from before the first view) */
#define CAME_N 512
static struct { uint32_t seq; double at; } s_came[CAME_N];
/* the pointer's places, from the last drawing (1080ths) */
#define HT 40
static struct {
    float tile[HT][4], name[HT][4];
    uint32_t seq[HT];
    int nt;
    int first_shown, last_shown;  /* the log's indices of the oldest and newest tile drawn solid (-1 none) */
    float col[4], plate[4], line[4], fold[4], mark[4], list[2][4], menu[4], row[8][4];
    int nrow;
} H;

static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static float ease(float x)       /* Direction D's EaseOut */
{
    x = clampf(x, 0, 1);
    return 1 - powf(1 - x, 3);
}
static uint32_t alpha(uint32_t rgba, float a)
{
    const float k = clampf(a, 0, 1) * (float)(rgba & 0xFFu);
    return (rgba & 0xFFFFFF00u) | (uint32_t)(k + 0.5f);
}
static uint32_t K(uint32_t rgba) { return alpha(rgba, s_a); }
static int in_box(const float b[4], float x, float y) { return x >= b[0] && x < b[2] && y >= b[1] && y < b[3]; }
static void set_box(float b[4], float x0, float y0, float x1, float y1) { b[0] = x0, b[1] = y0, b[2] = x1, b[3] = y1; }
static void no_box(float b[4]) { set_box(b, 0, 0, 0, 0); }

static int still(void) { return menu_chat_style == 2; }   /* menu.h: the box holds still */
static int rl(void) { return menu_chat_style == 3; }      /* menu.h: Rocket League's keys */
/* the key that opens the line, as the hints and the mark show it: rl's T on the keyboard, a chat style's Enter, else
 * Social (Tab, a pad's Z) */
static unsigned open_key(void)
{
    if (!menu_glyphs_keyboard() || !menu_chat_style)
        return MENU_BTN_SOCIAL;
    return rl() ? MENU_GLYPH_CHAT_KEY : MENU_BTN_ENTER;
}
static int is_solid(void)
{
    return (still() ? S.pinned : S.hover) || S.focus || (S.typing && S.shown) || S.menu.open;
}
static int is_focused(void) { return S.focus || (S.typing && S.shown); }
int ms_typing(void) { return S.typing && S.shown; }
/* an eased 0..1 for a state that came (on) or went at `at` */
static float amount(int on, double at)
{
    const float t = ease((float)(s_now - at) / 0.2f);
    return on ? t : 1 - t;
}
float ms_amount(void) { return amount(is_focused(), S.focus_at); }
static float solid_amount(void) { return amount(is_solid(), S.solid_at); }
/* a state turned: its time set so that its amount goes on from `cur` (a reversal mid-way starts where it is) */
static double turned_at(int on, float cur, double now) { return now - 0.2 * (on ? cur : 1 - cur); }

static void init(void)
{
    if (S.ready)
        return;
    mui_field_init(&S.field, MUI_FIELD_CHAT, MUI_CHAT_MAX, "");
    memset(&S.osk, 0, sizeof S.osk);
    static const char *const no_quick[] = {NULL};   /* (rl: the owner, "no quick chat messages for us yet") */
    if (rl())
        mui_osk_set_quick(&S.osk, no_quick);
    S.ch = S.want = CH_LOBBY, S.focus_at = S.solid_at = -1, S.down = 0;
    H.first_shown = H.last_shown = -1;
    S.ready = 1;
}

/* ==== who a line is ==== */
static void mute_key(const char *id, const char *name, char *o, size_t n)
{
    if (id && id[0])
        snprintf(o, n, "%s", id);
    else
        snprintf(o, n, "n:%s", name);
}
static int muted_line(const mo_log_line *l)
{
    if (!S.nmuted)
        return 0;
    char k[52];
    mute_key(l->id, l->name, k, sizeof k);
    for (int i = 0; i < S.nmuted; i++)
        if (!strcmp(S.muted[i], k))
            return 1;
    return 0;
}
static void mute_toggle(const mo_log_line *l)
{
    char k[52];
    mute_key(l->id, l->name, k, sizeof k);
    for (int i = 0; i < S.nmuted; i++)
        if (!strcmp(S.muted[i], k)) {
            memmove(S.muted[i], S.muted[i + 1], sizeof S.muted[0] * (size_t)(S.nmuted - i - 1));
            S.nmuted--;
            fprintf(stderr, "menu chat: %s unmuted\n", l->name);
            return;
        }
    if (S.nmuted < (int)(sizeof S.muted / sizeof S.muted[0]))
        snprintf(S.muted[S.nmuted++], sizeof S.muted[0], "%s", k);
    fprintf(stderr, "menu chat: %s muted\n", l->name);
}
/* the lobby's player who sent it (by id, else by name), NULL none */
static const mo_player *player_of(const menu_online_view *v, const mo_log_line *l)
{
    if (!v || !v->in_lobby)
        return NULL;
    for (int i = 0; i < v->nplayer; i++)
        if (l->id[0] ? !strcmp(v->player[i].id, l->id) : !strcmp(v->player[i].name, l->name))
            return &v->player[i];
    return NULL;
}
static const mo_log_line *line_of(uint32_t seq)
{
    if (!seq)
        return NULL;
    for (int i = mo_log_count() - 1; i >= 0; i--) {
        const mo_log_line *l = mo_log_line_at(i);
        if (l->seq == seq)
            return l;
        if (l->seq < seq)
            break;
    }
    return NULL;
}
static double came_at(uint32_t seq)
{
    const int k = (int)(seq % CAME_N);
    return s_came[k].seq == seq ? s_came[k].at : -1;
}
static void came_set(uint32_t seq, double at) { s_came[seq % CAME_N].seq = seq, s_came[seq % CAME_N].at = at; }

/* ==== the keys ==== */
static void focus_set(int on)
{
    if (S.focus == on)
        return;
    S.focus = on;
    if (!on)
        S.chosen = 0, S.back = 0;
    fprintf(stderr, "menu chat: %s\n", on ? "focused" : "left");
}
static void type_start(double now, int pad, int from_focus)
{
    if (menu_chat_style && !pad)
        from_focus = 0;                                /* (a chat style, the keyboard: sent or left, the keys go back to the
                                                        * page, as WoW's and FF14's line; a pad's goes back to the focus) */
    S.folded = 0, S.typing = 1, S.typed_from_focus = from_focus, S.back = 0, S.list = 0, S.menu.open = 0;
    mui_focus(&S.field);
    if (pad)
        mui_osk_open(&S.osk, now);
    fprintf(stderr, "menu chat: typing (%s)\n", CH_NAME[S.ch]);
}
static void type_stop(void)
{
    S.typing = 0, S.list = 0;
    mui_osk_close(&S.osk);
    if (mui_focused() == &S.field)
        mui_focus(0);
    if (!S.typed_from_focus)
        focus_set(0);
}
static void channel_set(const menu_online_view *v, int ch)
{
    if (ch == CH_LOBBY && !v->in_lobby)
        return;
    if (S.ch != ch)
        fprintf(stderr, "menu chat: channel %s\n", CH_NAME[ch]);
    S.ch = S.want = ch;
}
static void next_channel(const menu_online_view *v) { channel_set(v, S.ch ^ 1); }
/* a slash command at the line's start (WoW's and FFXIV's): /g /global (Global), /l /lobby /s /say (the lobby, the
 * game's "say"); the channel changes and the words after it stay. `sending`: the command alone is taken too */
static void slash(const menu_online_view *v, int sending)
{
    static const struct { const char *w; int ch; } C[] = {{"/global", CH_GLOBAL}, {"/g", CH_GLOBAL}, {"/lobby", CH_LOBBY},
                                                          {"/l", CH_LOBBY}, {"/say", CH_LOBBY}, {"/s", CH_LOBBY}};
    const char *t = mui_field_text(&S.field);
    for (size_t i = 0; i < sizeof C / sizeof C[0]; i++) {
        const size_t n = strlen(C[i].w);
        if (strncmp(t, C[i].w, n) || (t[n] != ' ' && !(sending && t[n] == 0)))
            continue;
        channel_set(v, C[i].ch);
        static char rest[MUI_FIELD_BYTES];
        snprintf(rest, sizeof rest, "%s", t[n] ? t + n + 1 : "");
        mui_field_set(&S.field, rest);
        return;
    }
}
static void send_line(const menu_online_view *v)
{
    slash(v, 1);
    static char t[MUI_FIELD_BYTES];
    mui_field_trimmed(&S.field, t);
    mui_field_set(&S.field, "");
    S.back = 0;
    if (t[0]) {
        mo_act(S.ch == CH_LOBBY ? MO_ACT_CHAT_LOBBY : MO_ACT_CHAT_GLOBAL, t);
        snprintf(S.sent, sizeof S.sent, "%s", t), S.sent_at = s_now, S.sent_refusals = v->chat_refused;
    }
}
/* a line the server refused (too fast, a blocked word, a repeat, muted): its words back on the closed line, all chosen, for
 * its next open (Enter sends them again, typing replaces them), when nothing was typed since (chat-0731: they were lost,
 * the field emptied at the send); the box's note says why */
static void sent_refused(const menu_online_view *v, double now)
{
    if (!S.sent[0])
        return;
    if (v->chat_refused != S.sent_refusals) {
        if (!S.typing && !mui_field_text(&S.field)[0]) {   /* (the line closed: an open one may be a new line begun) */
            mui_field_set(&S.field, S.sent);
            S.field.anchor = 0;                        /* (all of it chosen: Enter sends it again, typing replaces it) */
            fprintf(stderr, "menu chat: the line refused: its words back on the line\n");
        }
        S.sent[0] = 0;
    } else if (now - S.sent_at > 5.0)
        S.sent[0] = 0;                                 /* (taken: no answer is a line the server let through) */
}

/* ==== a name's menu: Reply, Mute, View, Hide emblems, Report ==== */
enum { ACT_REPLY, ACT_MUTE, ACT_VIEW, ACT_HIDE, ACT_REPORT, ACTS };
static int act_on(const menu_online_view *v, const mo_log_line *l, int a)
{
    const mo_player *p = player_of(v, l);
    switch (a) {
    case ACT_REPLY: return 1;
    case ACT_MUTE: return 1;
    case ACT_VIEW: return p && p->racing && p->seat >= 0;
    default: return p && p->id[0];
    }
}
static void menu_open(const mo_log_line *l, double now)
{
    if (!l || l->own || l->notice)
        return;
    S.menu.open = 1, S.menu.seq = l->seq, S.menu.sel = 0, S.menu.at = now, S.list = 0;
    fprintf(stderr, "menu chat: the menu of %s\n", l->name);
}
static void menu_act(const menu_online_view *v, int a, double now)
{
    const mo_log_line *l = line_of(S.menu.seq);
    S.menu.open = 0;
    if (!l || !act_on(v, l, a))
        return;
    const mo_player *p = player_of(v, l);
    if (a == ACT_REPLY) {
        char t[64];
        snprintf(t, sizeof t, "@%s ", l->name);
        channel_set(v, l->ch == CH_LOBBY && v->in_lobby ? CH_LOBBY : CH_GLOBAL);
        type_start(now, !menu_glyphs_keyboard(), S.focus);
        mui_field_set(&S.field, t);
        fprintf(stderr, "menu chat: reply to %s (%s)\n", l->name, CH_NAME[S.ch]);
    } else if (a == ACT_MUTE)
        mute_toggle(l);
    else if (a == ACT_VIEW) {
        ml_follow_racer(p->seat);
        fprintf(stderr, "menu chat: view %s (seat %d)\n", l->name, p->seat);
    } else if (a == ACT_HIDE) {
        char t[64];
        snprintf(t, sizeof t, "%s %d", p->id, p->emblems_hidden ? 0 : 1);
        mo_act(MO_ACT_EMBLEMS_HIDE, t);
        fprintf(stderr, "menu chat: %s's emblems %s\n", l->name, p->emblems_hidden ? "shown" : "hidden");
    } else if (a == ACT_REPORT) {
        mo_act(MO_ACT_EMBLEMS_REPORT, p->id);
        fprintf(stderr, "menu chat: %s's emblems reported\n", l->name);
    }
}

/* ==== the lines' times ==== */
/* the new lines: they came now (shown), or when the box next shows; the dot while folded or hidden */
static void take_lines(double now, int shown)
{
    const uint32_t added = mo_log_added();
    const int n = mo_log_count();
    if (!S.seen_ready) {                               /* (the lines from before the first view never come fresh) */
        S.seen_ready = 1, S.added = added;
        for (int i = 0; i < n; i++)
            came_set(mo_log_line_at(i)->seq, -1);
    }
    uint32_t k = added - S.added;
    S.added = added;
    if (k > (uint32_t)n)
        k = (uint32_t)n;
    for (uint32_t j = k; j > 0; j--) {
        const mo_log_line *l = mo_log_line_at(n - (int)j);
        came_set(l->seq, shown && !S.folded ? now : 0);
        if (!l->own && !muted_line(l) && (S.folded || !shown))
            S.dot = 1;
        fprintf(stderr, "menu chat: [%s] %s%s: %s\n", CH_NAME[l->ch & 1], l->name, muted_line(l) ? " (muted)" : "",
                l->text);
    }
    if (shown && !S.folded)                            /* (come while it was hidden: from now) */
        for (int i = n - 1; i >= 0 && i >= n - 64; i--) {
            const mo_log_line *l = mo_log_line_at(i);
            if (came_at(l->seq) == 0)
                came_set(l->seq, now);
        }
}
/* a line's alpha at rest: in for CAME_IN, shown REST_SHOW, out over REST_FADE (0: not shown at rest) */
static float rest_alpha(const mo_log_line *l, double now)
{
    const double at = came_at(l->seq);
    if (at <= 0)
        return 0;
    const double age = now - at;
    float a = ease((float)(age / CAME_IN));
    if (age > REST_SHOW)
        a *= (float)(1 - (age - REST_SHOW) / REST_FADE);
    return a < 0 ? 0 : a;
}
static int faded(const mo_log_line *l, double now)   /* gone at rest for good (older lines are too) */
{
    const double at = came_at(l->seq);
    return at < 0 || (at > 0 && now - at > REST_SHOW + REST_FADE);
}

/* ==== the pointer ==== */
enum { PL_NONE = 0, PL_TILE = 0x100, PL_NAME = 0x200, PL_ROW = 0x300, PL_LIST = 0x400, PL_PLATE = 0x500, PL_LINE,
       PL_FOLD, PL_MARK, PL_COL, PL_MENU };
/* the place under the pointer (1080ths), by the last drawing's boxes */
static int place_at(float x, float y)
{
    if (S.menu.open && in_box(H.menu, x, y)) {
        for (int k = 0; k < H.nrow; k++)
            if (in_box(H.row[k], x, y))
                return PL_ROW + k;
        return PL_MENU;
    }
    if (S.list)
        for (int k = 0; k < 2; k++)
            if (in_box(H.list[k], x, y))
                return PL_LIST + k;
    if (S.folded)
        return in_box(H.mark, x, y) ? PL_MARK : PL_NONE;
    if (still() && in_box(H.mark, x, y))                       /* (still: the mark at rest, no line showing) */
        return PL_MARK;
    if (in_box(H.fold, x, y))
        return PL_FOLD;
    if (in_box(H.plate, x, y))
        return PL_PLATE;
    if (in_box(H.line, x, y))
        return PL_LINE;
    for (int i = 0; i < H.nt; i++)
        if (in_box(H.name[i], x, y))
            return PL_NAME + i;
    for (int i = 0; i < H.nt; i++)
        if (in_box(H.tile[i], x, y))
            return PL_TILE + i;
    if (in_box(H.col, x, y))
        return PL_COL;
    return PL_NONE;
}
static void fold(void)
{
    S.folded = 1, S.dot = 0, S.menu.open = 0, S.list = 0, S.pinned = 0;
    if (S.typing)
        S.typed_from_focus = 0, type_stop();
    focus_set(0);
    fprintf(stderr, "menu chat: folded\n");
}
static int pointer(const menu_online_view *v, int click, int release, int right, float x, float y, float wheel, double now)
{
    const int at = place_at(x, y);
    S.hover = at != PL_NONE && at != PL_MARK;
    if (still()) {   /* (still: nothing opens under the pointer; a click or the wheel on the box opens it, a click away closes
                      * it and goes on to the page) */
        if ((click || right) && at == PL_NONE && (S.pinned || S.typing || S.focus) && !S.osk.open) {
            S.pinned = 0, S.list = 0, S.menu.open = 0;
            if (S.typing)
                S.typed_from_focus = 0, type_stop();   /* (its words kept for the next open) */
            focus_set(0);
            fprintf(stderr, "menu chat: closed by a click away\n");
            return 0;
        }
        if ((click || wheel != 0) && at != PL_NONE && at != PL_FOLD && !S.pinned && !(click && at == PL_MARK)) {
            S.pinned = 1, S.folded = 0;                /* (the wheel on the mark too: it opens, the older lines come) */
            fprintf(stderr, "menu chat: opened by a %s\n", click ? "click" : "wheel");
        }
        if (wheel != 0 && at != PL_NONE) {
            S.back = wheel > 0 ? S.back + 1 : S.back > 0 ? S.back - 1 : 0;
            return 1;
        }
    }
    if (at >= PL_ROW && at < PL_ROW + H.nrow)                  /* (the pointer on a row of the name's menu: it) */
        S.menu.sel = at - PL_ROW;
    if (wheel != 0 && S.hover) {
        S.back = wheel > 0 ? S.back + 1 : S.back > 0 ? S.back - 1 : 0;
        return 1;
    }
    if (S.typing && mui_osk_pointer(&S.osk, &S.field, x, y, click, now))
        return 1;
    if (S.typing && at == PL_LINE && mui_field_pointer(&S.field, x, y, click, click, now))
        return 1;
    if (right && at >= PL_NAME && at < PL_NAME + H.nt) {     /* a right-click on a name: its menu at once */
        menu_open(line_of(H.seq[at - PL_NAME]), now);
        return 1;
    }
    if (click && still() && at >= PL_NAME && at < PL_NAME + H.nt) {   /* (still: a name's menu at the press, before
                                                                       * the column's opening moves the tiles) */
        menu_open(line_of(H.seq[at - PL_NAME]), now);
        S.down = PL_NONE;
        return 1;
    }
    if (click) {
        S.down = at;
        if (S.menu.open && !(at >= PL_ROW && at <= PL_MENU))   /* (a press off the name's menu closes it) */
            S.menu.open = 0;
        if (S.list && !(at >= PL_LIST && at < PL_LIST + 2) && at != PL_PLATE)
            S.list = 0;
        if (at == PL_LINE && !S.typing) {                      /* the line: typing, the press placing the caret */
            type_start(now, 0, S.focus);
            mui_field_pointer(&S.field, x, y, 1, 1, now);
        }
    }
    if (release) {
        const int down = S.down;
        S.down = PL_NONE;
        if (at == down && at != PL_NONE) {
            if (at >= PL_NAME && at < PL_NAME + H.nt)
                menu_open(line_of(H.seq[at - PL_NAME]), now);
            else if (at >= PL_ROW && at < PL_ROW + H.nrow)
                menu_act(v, at - PL_ROW, now);
            else if (at >= PL_LIST && at < PL_LIST + 2) {
                channel_set(v, at == PL_LIST ? CH_GLOBAL : CH_LOBBY);
                S.list = 0;
                if (!S.typing)
                    type_start(now, 0, S.focus);
            } else if (at == PL_PLATE)
                S.list = !S.list;
            else if (at == PL_FOLD)
                fold();
            else if (at == PL_MARK) {
                S.folded = 0, S.dot = 0;
                if (still())
                    S.pinned = 1;                      /* (still: the mark opens the column) */
                fprintf(stderr, "menu chat: unfolded\n");
            }
        }
    }
    return at != PL_NONE && (click || release || right);       /* (a click on the box goes no further) */
}
int ms_covers(float x, float y) { return place_at(mui_from_efb_x(x), mui_from_efb_y(y)) != PL_NONE; }
int ms_pointer_over(float x, float y)
{
    const int at = place_at(mui_from_efb_x(x), mui_from_efb_y(y));
    return at >= PL_NAME && at != PL_COL && at != PL_MENU;
}

/* ==== each update ==== */
/* the buttons while the box has them (focused, typing or a name's menu open); 1 taken */
static int buttons(const menu_online_view *v, uint32_t pressed, uint32_t held, double now)
{
    if (S.menu.open) {                                 /* the name's menu takes the buttons */
        if (pressed & MENU_BTN_UP)
            S.menu.sel = (S.menu.sel + ACTS - 1) % ACTS;
        else if (pressed & MENU_BTN_DOWN)
            S.menu.sel = (S.menu.sel + 1) % ACTS;
        else if (pressed & MENU_BTN_OK)
            menu_act(v, S.menu.sel, now);
        else if (pressed & (MENU_BTN_BACK | MENU_BTN_X))
            S.menu.open = 0;
        return pressed != 0 || is_focused();
    }
    if (S.typing) {
        switch (mui_field_take(&S.field)) {            /* the window's keys while the line has them */
        case MUI_SENT: send_line(v), type_stop(), rl() ? focus_set(0) : (void)0; break;   /* (sent: the line closes, as the
                                                        * games' chat; rl: the page has the keys at once, a pad's too) */
        case MUI_CANCEL: type_stop(); break;           /* Esc: out of the line (back to the focus it came from) */
        case MUI_TAB: case MUI_TAB_BACK: next_channel(v); break;
        case MUI_PAGE_UP: S.back += 4; break;
        case MUI_PAGE_DOWN: S.back = S.back > 4 ? S.back - 4 : 0; break;
        default: break;
        }
        if (S.typing)
            slash(v, 0);
        if (S.osk.open) {                              /* the pad's keyboard takes the pad */
            mui_osk_input(&S.osk, &S.field, held, pressed, now);
            if (S.field.event == MUI_SENT) {
                mui_field_take(&S.field), send_line(v), type_stop();
                if (rl())
                    focus_set(0);
            }
            if (!S.osk.open)
                type_stop();
        } else if (S.typing && (pressed & MENU_BTN_BACK))
            type_stop();
        return 1;
    }
    if (!S.focus)
        return 0;
    if (pressed & (MENU_BTN_SOCIAL | MENU_BTN_BACK))
        focus_set(0), S.pinned = 0;
    else if (pressed & MENU_BTN_ENTER)
        type_start(now, 0, 1);
    else if (pressed & MENU_BTN_OK)
        type_start(now, !menu_glyphs_keyboard(), 1);
    else if (pressed & MENU_BTN_Y)
        next_channel(v);
    else if ((pressed & MENU_BTN_X) && S.chosen)
        menu_open(line_of(S.chosen), now);
    else if (pressed & (MENU_BTN_UP | MENU_BTN_DOWN)) {   /* the chosen line: up older, down newer */
        const int n = mo_log_count(), dir = (pressed & MENU_BTN_UP) ? -1 : 1;
        int at = n;
        for (int i = n - 1; i >= 0 && S.chosen; i--)
            if (mo_log_line_at(i)->seq == S.chosen)
                at = i;
        int i = at + dir;
        while (i >= 0 && i < n && muted_line(mo_log_line_at(i)))
            i += dir;
        if (i >= 0 && i < n) {
            S.chosen = mo_log_line_at(i)->seq;
            if (H.first_shown >= 0 && i <= H.first_shown)
                S.back++;
            else if (H.last_shown >= 0 && i > H.last_shown && S.back > 0)
                S.back--;
        } else if (dir > 0)
            S.chosen = 0, S.back = 0;
    }
    return 1;
}
int ms_update(double now, uint32_t pressed, uint32_t held, double dt, int allowed)
{
    s_rest_most = s_rest_most_next, s_rest_most_next = REST_MOST;   /* (the update's page's cap for every picture until
                                                                      * the next update; then the box's own) */
    init();
    s_now = now;
    (void)dt;
    float px, py, wheel;
    int valid, release, right;
    const int click = mo_pointer_take(&px, &py, &valid, &wheel, &release, &right);
    const menu_online_view *v = mo_view();
    const int on = v && v->server >= 2 && allowed;
    {   /* MENU_CHAT_POINTER_LOG=1: the pointer as the box takes it, each press and every 60 updates */
        static int log = -1, k;
        if (log < 0)
            log = getenv("MENU_CHAT_POINTER_LOG") != NULL;
        if (log && (click || release || k++ % 60 == 0))
            fprintf(stderr, "menu chat: pointer %.0f %.0f valid %d click %d release %d (place 0x%x, on %d)\n", px, py, valid,
                    click, release, place_at(px, py), on);
    }
    const int was_focused = is_focused(), was_solid = is_solid();
    const float cur_focus = ms_amount(), cur_solid = solid_amount();
    if (v && v->server >= 2)
        take_lines(now, on), sent_refused(v, now);
    int took = 0;
    S.shown = on;
    if (!on) {                                         /* (a page the box does not show on, or no link: an open line is
                                                        * kept, words and caret, and gives the keys back until it shows) */
        if (S.typing) {
            S.typed_from_focus = 0;
            mui_osk_close(&S.osk);
            if (mui_focused() == &S.field)
                mui_focus(0);
        }
        focus_set(0);
        S.hover = 0, S.menu.open = 0, S.list = 0, S.pinned = 0, S.enter_asked = 0;
    } else {
        S.ch = v->in_lobby ? S.want : CH_GLOBAL;
        if (S.typing && mui_focused() != &S.field)    /* (the line open across a page, a race or a load: its keys again) */
            mui_focus(&S.field);
        if (S.enter_asked && !S.typing) {            /* (a chat style: the keyboard's Enter, given to the box by the window;
                                                        * rl: T the line in Lobby, Y (2) in Global) */
            if (rl())
                channel_set(v, S.enter_asked == 2 ? CH_GLOBAL : CH_LOBBY);
            type_start(now, 0, S.focus);
            took = 1;
        }
        S.enter_asked = 0;
        if (valid && !took)
            took = pointer(v, click, release, right, px, py, wheel, now);
        else if (!valid)
            S.hover = 0;
        if (S.menu.open && !line_of(S.menu.seq))
            S.menu.open = 0;
        if (!took)
            took = buttons(v, pressed, held, now);
        /* Tab or a pad's Z: the box focused (unfolded); Enter (A) there types. The keyboard's Enter on the page is the
         * page's A, as its hints show it (chat-072: in 0.7.0 Enter opened the chat on every page the box shows on, so a
         * keyboard's Enter never pressed READY, a vote or a row there: the hints' "Enter Vote" opened the chat) */
        if (!took && (pressed & MENU_BTN_SOCIAL)) {
            S.folded = 0, S.dot = 0;
            focus_set(1);
            if (rl() && !menu_glyphs_keyboard())     /* (rl, a pad: Z opens the line with its keyboard at once, as the
                                                        * console's chat button; B steps back to the box's lines, B again
                                                        * the page; a send gives the page the pad at once) */
                type_start(now, 1, 1);
            took = 1;
        }
        if (!S.folded && is_solid())
            S.dot = 0;
    }
    if (was_focused != is_focused())
        S.focus_at = turned_at(is_focused(), cur_focus, now);
    if (was_solid != is_solid())
        S.solid_at = turned_at(is_solid(), cur_solid, now);
    return took;
}

/* ==== the tiles ==== */
/* a line's tile laid out (and drawn when a > 0): its right edge at x1, its foot at yb, `w` its width (0: fitted to its
 * words, maxw at most); returns its height; `box` and `name` get the tile's and the name's boxes */
static float tile(const mo_log_line *l, const tile_style *t, float x1, float yb, float w, float a, uint32_t ground,
                  int ring, float box[4], float name[4])
{
    const float words_w = t->maxw - t->bar - t->pad_l - t->pad_r;   /* (the words wrap at the most: the width eases) */
    const float nw = mui_text_width(MENU_UI, l->name, t->name_sz);
    int starts[24], nl = 1;
    starts[0] = 0;
    if (!t->one_line)
        nl = mui_wrap(MENU_UI, l->text, t->sz, words_w, starts, 24);
    if (nl < 1)
        nl = 1, starts[0] = 0;
    const int len = (int)strlen(l->text);
    float tw = 0;
    int cut = len;                                     /* (one line: the words cut with an ellipsis) */
    const float ell = mui_text_width(MENU_UI, "\xE2\x80\xA6", t->sz);
    if (t->one_line) {
        const float room = words_w - nw - 12;
        if (mui_text_width(MENU_UI, l->text, t->sz) > room) {
            while (cut > 0 && mui_text_width_n(MENU_UI, l->text, cut, t->sz) + ell > room)
                do cut--; while (cut > 0 && ((unsigned char)l->text[cut] & 0xC0) == 0x80);
            tw = nw + 12 + mui_text_width_n(MENU_UI, l->text, cut, t->sz) + ell;
        } else
            tw = nw + 12 + mui_text_width(MENU_UI, l->text, t->sz);
    } else {
        for (int k = 0; k < nl; k++) {
            const int e = k + 1 < nl ? starts[k + 1] : len;
            const float x = mui_text_width_n(MENU_UI, l->text + starts[k], e - starts[k], t->sz);
            tw = x > tw ? x : tw;
        }
        tw = tw > nw ? tw : nw;
    }
    const float bw = w > 0 ? w : t->bar + t->pad_l + tw + t->pad_r;
    const float bh = t->one_line ? t->lh : t->pad_t + t->name_h + (float)nl * t->lh + t->pad_b;
    const float x0 = x1 - bw, y0 = yb - bh, tx = x0 + t->bar + t->pad_l;
    if (box)
        set_box(box, x0, y0, x1, yb);
    if (name) {
        const float ny = t->one_line ? y0 : y0 + t->pad_t;
        set_box(name, tx - 4, ny, tx + nw + 4, ny + (t->one_line ? bh : t->name_h));
    }
    if (a <= 0.003f)
        return bh;
    const float keep = s_a;
    s_a = a;
    if (ring) {                                        /* the pad's mark: 2 px of white over a gap of the ground */
        mui_rrect(x0 - 5, y0 - 5, x1 + 5, yb + 5, 13, K(TC(MENU_WHITE)));
        mui_rrect(x0 - 2, y0 - 2, x1 + 2, yb + 2, 11, K(0x080908FFu));
    }
    const float r = t->one_line ? 6 : 9;
    mui_rrect(x0, y0, x1, yb, r, K(ground));
    mui_rrect(x0, y0, x0 + t->bar, yb, t->bar / 2, K(ch_colour(l->ch)));   /* the bar down its left edge */
    const uint32_t nc = l->own ? GOLD : l->notice ? TC(MENU_WHITE) : ch_colour(l->ch);
    if (t->one_line) {
        const float my = y0 + bh / 2;
        mui_text(tx, my, MENU_UI, l->name, t->name_sz, K(nc));
        const float wx = mui_text_n(tx + nw + 12, my, MENU_UI, l->text, cut, t->sz, K(TC(MENU_WHITE)));
        if (cut < len)
            mui_text(tx + nw + 12 + wx, my, MENU_UI, "\xE2\x80\xA6", t->sz, K(TC(MENU_WHITE)));
    } else {
        mui_text(tx, y0 + t->pad_t + t->name_h / 2, MENU_UI, l->name, t->name_sz, K(nc));
        for (int k = 0; k < nl; k++) {
            const int e = k + 1 < nl ? starts[k + 1] : len;
            mui_text_n(tx, y0 + t->pad_t + t->name_h + t->lh * (float)k + t->lh / 2, MENU_UI, l->text + starts[k],
                       e - starts[k], t->sz, K(TC(MENU_WHITE)));
        }
    }
    s_a = keep;
    return bh;
}

float ms_feed_draw(const float slot[4], int size, int most, float a, double now)
{
    tile_style ts = size == MS_TILES_COMPACT ? TILE_COMPACT : TILE_BOX;
    if (ts.maxw > slot[2] - slot[0])
        ts.maxw = slot[2] - slot[0];
    float yb = slot[3];
    int shown = 0;
    for (int i = mo_log_count() - 1; i >= 0 && shown < most; i--) {
        const mo_log_line *l = mo_log_line_at(i);
        if (muted_line(l) || (size == MS_TILES_COMPACT && l->own))
            continue;
        if (faded(l, now))
            break;
        const float la = rest_alpha(l, now) * a;
        if (la <= 0.003f)
            continue;
        const float grow = ease((float)((now - came_at(l->seq)) / CAME_IN));
        const float h = tile(l, &ts, slot[2], yb, 0, 0, 0, 0, NULL, NULL);
        if (yb - h < slot[1])
            break;
        tile(l, &ts, slot[2], yb + (h + ts.gap) * (1 - grow), 0, la, REST_TILE, 0, NULL, NULL);
        yb -= (h + ts.gap) * grow;
        shown++;
    }
    return slot[3] - yb;
}

/* ==== drawing pieces ==== */
static void dot(float cx, float cy, float r, uint32_t rgba) { mui_rrect(cx - r, cy - r, cx + r, cy + r, r, rgba); }
static int light(uint32_t rgb)                         /* black words read better than white on it */
{
    const float r = (float)(rgb >> 24 & 0xFF), g = (float)(rgb >> 16 & 0xFF), b = (float)(rgb >> 8 & 0xFF);
    return 0.299f * r + 0.587f * g + 0.114f * b > 150;
}
/* the player's face (ml_face: the lists' one rule) on the machine's colour in a soft tile (no face: the name's first
 * letter) */
static void avatar(const mo_player *p, const char *name, float x, float y, float s)
{
    mui_rrect(x, y, x + s, y + s, 9, K((p ? p->rgb : 0x2A2D2A00u) | 0xFFu));
    const uint32_t face = p ? ml_face(mo_view(), p->avatar, p->avatar_state, p->emblem) : 0;
    const menu_gx_image im = face ? mo_emblem_image(face) : 0;
    if (im) {
        const float k = s * 0.07f;
        if (!menu_gx_mask_pass)
            menu_gx_image_rect(mui_efb_x(x + k), mui_efb_y(y + k), mui_efb_x(x + s - k), mui_efb_y(y + s - k), im, NULL,
                               K(0xFFFFFFFFu));
    } else if (name && name[0]) {
        const char c[2] = {name[0], 0};
        mui_text_align(x + s / 2, y + s / 2, MENU_DISPLAY, c, s * 0.6f, 2,
                       K(p && light(p->rgb) ? TC(MENU_BLACK) : TC(MENU_WHITE)));
    }
}
/* what a lobby's player is doing, short ("Racing · Lap 2/3"): the record's (menu_lobby_words.h lw_player); its dot's
 * colour */
static uint32_t doing(const menu_online_view *v, const mo_player *p, char *o, size_t n)
{
    lw_record r;
    lw_player(v, p, &r);
    if (r.you.term == LW_RACING) {
        const char *c = strstr(r.course, " \xC2\xB7 ");   /* (no lap said: the course alone, "Multiplex") */
        snprintf(o, n, "%s \xC2\xB7 %s", r.you.word, r.lap_word[0] ? r.lap_word : c ? c + 4 : r.course);
        return TC(MENU_ACCENT);
    }
    snprintf(o, n, "%s", r.you.word);
    return r.you.term == LW_SPECTATING || r.you.term == LW_NEXT_RACE || r.you.term == LW_IN_THE_LOBBY ? TC(MENU_WHITE)
                                                                                                    : TC(MENU_FAINT);
}
/* the name's menu (a float: Raised, corners 14, its shadow): the player, then the acts; its right edge at xr */
static void name_menu(const menu_online_view *v, float xr, float y, double now)
{
    const mo_log_line *l = line_of(S.menu.seq);
    H.nrow = 0;
    no_box(H.menu);
    if (!S.menu.open || !l)
        return;
    const mo_player *p = player_of(v, l);
    const float w = 300, rh = 48, sep = 14, hh = 92 + 5 * rh + sep + 10, x0 = xr - w;
    if (y + hh > FOOT)
        y = FOOT - hh;
    const float keep = s_a;
    s_a *= ease((float)(now - S.menu.at) / 0.12f);
    mui_rrect(x0 + 6, y + 8, xr + 6, y + hh + 8, 14, K(0x00000080u));
    mui_rrect(x0, y, xr, y + hh, 14, K(RAISED));
    set_box(H.menu, x0, y, xr, y + hh);
    avatar(p, l->name, x0 + 16, y + 16, 60);
    mui_text(x0 + 90, y + 34, MENU_DISPLAY, l->name, 30, K(TC(MENU_WHITE)));
    {
        char d[96];
        uint32_t c = ch_colour(l->ch);
        if (p)
            c = doing(v, p, d, sizeof d);
        else
            snprintf(d, sizeof d, "%s", l->ch == CH_LOBBY ? "Not in your lobby" : "Global");
        dot(x0 + 96, y + 64, 6, K(c));
        mui_text(x0 + 110, y + 64, MENU_UI, d, 21, K(TC(MENU_DIM)));
    }
    static const char *const word[ACTS] = {"Reply", "Mute", "View", "Hide emblems", "Report"};
    static const char *const key[ACTS] = {"reply", "mute", "view", "hide", "report"};
    mt_push("menu", MT_DIALOG, l->name, 0, MT_OPEN);   /* (the driver's tree: chat/menu/reply ...; chat-0731: none before) */
    mui_tree_rect(x0, y, xr, y + hh);
    float yy = y + 92;
    for (int a = 0; a < ACTS; a++) {
        if (a == ACT_HIDE) {
            mui_rect(x0 + 16, yy + 6, xr - 16, yy + 8, K(0x2A2E2AFFu));
            yy += sep;
        }
        const int ok = act_on(v, l, a);
        const char *t = word[a];
        if (a == ACT_MUTE && muted_line(l))
            t = "Unmute";
        if (a == ACT_HIDE && p && p->emblems_hidden)
            t = "Show emblems";
        if (a == S.menu.sel)
            mui_rrect(x0 + 8, yy + 2, xr - 8, yy + rh - 2, 6, K(HOVER));
        mui_text(x0 + 24, yy + rh / 2, MENU_UI, t, 25, K(ok ? TC(MENU_WHITE) : TC(MENU_OFF)));
        set_box(H.row[H.nrow++], x0 + 8, yy, xr - 8, yy + rh);
        mt_node(key[a], MT_BUTTON, t, 0, MT_IF(!ok, MT_DISABLED) | MT_IF(a == S.menu.sel, MT_FOCUSED), NULL);
        mui_tree_rect(x0 + 8, yy, xr - 8, yy + rh);
        yy += rh;
    }
    mt_pop();
    s_a = keep;
}
/* the folded mark: the box's key on it, the green dot while lines have come */
static void corner_mark(float a)
{
    const float W = mui_width(), x1 = W - M, y1 = FOOT, x0 = x1 - MARK, y0 = y1 - MARK;
    const float dx = 24 * (1 - a);
    mui_rrect(x0 + dx, y0, x1 + dx, y1, 14, alpha(0x000000E6u, a));
    const unsigned key = open_key();   /* (the key that opens it) */
    float cap = menu_label_cap(MENU_UI, 34), gw = menu_button_glyph_width(key, cap);
    if (gw > MARK - 14)
        cap *= (MARK - 14) / gw, gw = MARK - 14;
    menu_button_glyph(key, (x0 + x1 - gw) / 2 + dx, (y0 + y1) / 2, cap, a);
    if (S.dot) {
        dot(x1 - 6 + dx, y0 + 6, 9, alpha(0x000000FFu, a));
        dot(x1 - 6 + dx, y0 + 6, 6, alpha(TC(MENU_ACCENT), a));
    }
    set_box(H.mark, x0, y0, x1, y1);
}
/* the line typed at the column's foot: the leaning plate with the channel (a click: the list), the line itself */
static void line_row(const menu_online_view *v, float x0, float x1, float y0, double now)
{
    const float y1 = y0 + LINE_H, my = (y0 + y1) / 2;
    float x = x0;
    if (!menu_glyphs_keyboard() && is_focused())       /* the pad's Y beside it */
        x += menu_button_glyph(MENU_BTN_Y, x, my, menu_label_cap(MENU_UI, 28), s_a) + 8;
    const char *word = S.ch == CH_LOBBY ? "LOBBY" : "GLOBAL";
    const float pw = mui_text_width(MENU_DISPLAY, word, 23) + 54;
    mui_plate(x, y0, x + pw, y1, K(ch_colour(S.ch)));
    mui_text(x + 16, my, MENU_DISPLAY, word, 23, K(TC(MENU_BLACK)));
    {   /* its arrow: a chevron down (the list) */
        const float ax = x + pw - 24, ay = my;
        mui_line(ax - 6, ay - 3, ax, ay + 3, 3, K(TC(MENU_BLACK)));
        mui_line(ax, ay + 3, ax + 6, ay - 3, 3, K(TC(MENU_BLACK)));
    }
    set_box(H.plate, x - 8, y0, x + pw + 4, y1);
    mt_node("channel", MT_CHOICE, NULL, 0, MT_IF(S.list, MT_OPEN), word);
    mui_tree_rect(x - 8, y0, x + pw + 4, y1);
    const float fx = x + pw + 14;
    set_box(H.line, fx, y0, x1, y1);
    /* the driver's tree: the field, its placeholder its label, what is typed its value */
    mt_node("field", MT_FIELD, S.ch == CH_LOBBY ? "Say something to the lobby" : "Say something to everyone", 0,
            MT_IF(S.typing, MT_EDITING) | MT_IF(is_focused(), MT_FOCUSED), S.typing ? mui_field_text(&S.field) : "");
    mui_tree_rect(fx, y0, x1, y1);
    if (S.typing)
        mui_field_draw(&S.field, fx, y0, x1, y1, 25, !S.osk.open, now);   /* (its box and ring its own) */
    else {
        mui_rrect(fx, y0, x1, y1, 6, K(WELL));
        mui_outline(fx, y0, x1, y1, 1.5f, K(OUTLINE));
        mui_text(fx + 14, my, MENU_UI, S.ch == CH_LOBBY ? "Say something to the lobby" : "Say something to everyone", 24,
                 K(TC(MENU_OFF)));
    }
    no_box(H.list[0]), no_box(H.list[1]);
    if (S.list) {                                      /* the channels: Global /g, Lobby /l (not in a lobby: off) */
        const float lw = 270, rh = 46, ly1 = y0 - 8, ly0 = ly1 - 2 * rh - 12;
        mui_rrect(x + 6, ly0 + 8, x + lw + 6, ly1 + 8, 14, K(0x00000080u));
        mui_rrect(x, ly0, x + lw, ly1, 14, K(RAISED));
        for (int k = 0; k < 2; k++) {
            const int ch = k == 0 ? CH_GLOBAL : CH_LOBBY, off = ch == CH_LOBBY && !v->in_lobby;
            const float ry = ly0 + 6 + (float)k * rh;
            if (ch == S.ch)
                mui_rrect(x + 6, ry, x + lw - 6, ry + rh, 6, K(HOVER));
            mui_rrect(x + 18, ry + 15, x + 24, ry + rh - 15, 3, K(off ? TC(MENU_OFF) : ch_colour(ch)));
            mui_text(x + 36, ry + rh / 2, MENU_UI, off ? "Lobby (not in one)" : CH_NAME[ch], 25,
                     K(off ? TC(MENU_OFF) : TC(MENU_WHITE)));
            if (!off) {
                mui_text_align(x + lw - 18, ry + rh / 2, MENU_UI, ch == CH_GLOBAL ? "/g" : "/l", 21, 1, K(TC(MENU_FAINT)));
                set_box(H.list[k], x + 6, ry, x + lw - 6, ry + rh);
            }
        }
    }
}
/* the fold button: a small square with a bar, at the column's top right */
static void fold_button(float x1, float y0)
{
    const float s = 34, x0 = x1 - s;
    mui_rrect(x0, y0, x1, y0 + s, 6, K(RAISED));
    mui_rect(x0 + 10, y0 + s / 2 - 1.5f, x1 - 10, y0 + s / 2 + 1.5f, K(TC(MENU_WHITE)));
    set_box(H.fold, x0, y0, x1, y0 + s);
    mt_node("fold", MT_BUTTON, NULL, 0, 0, NULL);
    mui_tree_rect(x0, y0, x1, y0 + s);
}

/* the box: at rest the fresh tiles fitted to their words; solid the column with every line */
static void box_now(const menu_online_view *v, float a, double now);
static void box(const menu_online_view *v, float a, double now)
{
    mt_away();   /* (the driver's tree: the chat box is over every page, a root node, not the page's) */
    mt_push("chat", MT_PANEL, NULL, 0, MT_IF(is_solid(), MT_OPEN) | MT_IF(is_focused(), MT_FOCUSED));
    box_now(v, a, now);
    mt_pop();
    mt_home();
}
static void box_now(const menu_online_view *v, float a, double now)
{
    const float W = mui_width(), x1 = W - M, s = solid_amount();
    H.nt = 0, H.first_shown = H.last_shown = -1;
    no_box(H.col), no_box(H.plate), no_box(H.line), no_box(H.fold), no_box(H.mark), no_box(H.list[0]),
        no_box(H.list[1]);
    if (S.folded) {
        corner_mark(a);
        if (MT_ON) {
            mt_node("mark", MT_BUTTON, NULL, 0, MT_IF(S.dot, MT_CHECKED), NULL);
            mui_tree_rect(H.mark[0], H.mark[1], H.mark[2], H.mark[3]);
        }
        no_box(H.menu);
        H.nrow = 0;
        return;
    }
    const float kh = S.osk.open ? mui_osk_height(&S.osk, &S.field, COL_W - 40) + 12 : 0;
    const float top = COL_TOP - kh > 120 ? COL_TOP - kh : 120;
    const float x0 = x1 - COL_W, line_y0 = FOOT - 16 - kh - LINE_H;
    float foot = FOOT + (line_y0 - 12 - FOOT) * s;     /* (the tiles' foot rises with the line's coming) */
    if (s > 0.002f) {
        s_a = s * a;
        mui_rrect(x0, top, x1, FOOT, 14, K(PANEL));
        set_box(H.col, x0, top, x1, FOOT);
        if (S.osk.open)
            mui_osk_draw(&S.osk, &S.field, x0 + 20, FOOT - 6 - kh, COL_W - 40, now);
        fold_button(x1 - 12, top + 12);
        /* the notes: why the last line was refused (the server's words), a report's answer */
        if (v->chat_refused != S.note_seen)
            S.note_seen = v->chat_refused, S.note_at = now;
        if (v->emblem_notes != S.emblem_note_seen)
            S.emblem_note_seen = v->emblem_notes, S.emblem_note_at = now;
        const char *note = v->chat_note[0] && now - S.note_at < NOTE_S ? v->chat_note
                         : v->emblem_note[0] && now - S.emblem_note_at < NOTE_S ? v->emblem_note : NULL;
        if (note) {
            mui_text(x0 + 20, foot - 14, MENU_UI, note, 22, K(TC(MENU_WHITE)));
            foot -= 36;
        }
        s_a = 1;
    }
    /* the tiles, the newest at the foot */
    const tile_style *t = &TILE_BOX;
    const float tx1 = x1 - 10 * s, full = COL_W - 20, tiles_top = top + 56;
    mui_clip_push(x0 - 8, s > 0.002f ? tiles_top + (COL_TOP - 60 - tiles_top) * (1 - s) : 0, W, foot + 6);
    float yb = foot;
    const int n = mo_log_count();
    {   /* (back no further than the oldest line: the wheel past it left an empty column, chat-0731) */
        int shown_n = 0;
        for (int i = 0; i < n; i++)
            shown_n += !muted_line(mo_log_line_at(i));
        if (S.back > shown_n - 1)
            S.back = shown_n > 0 ? shown_n - 1 : 0;
    }
    int skip = s > 0.5f ? S.back : 0, rest_n = 0;
    /* the history: a line by its own number (the log's seq), only those drawn; count all kept, first the oldest drawn
     * (said once the lines are laid: mt_list below) */
    mt_push("history", MT_LIST, NULL, 0, 0);
    if (s > 0.5f)   /* (the box open: the history's place, so an empty history is there too, count 0) */
        mui_tree_rect(x0, tiles_top, x1, foot);
    int oldest_drawn = -1;
    for (int i = n - 1; i >= 0 && yb > tiles_top; i--) {
        const mo_log_line *l = mo_log_line_at(i);
        if (muted_line(l))
            continue;
        if (skip > 0) {
            skip--;
            continue;
        }
        float ra = rest_n < s_rest_most ? rest_alpha(l, now) : 0;
        const float la = (ra + (1 - ra) * s) * a;
        if (la <= 0.003f) {
            if (faded(l, now) || rest_n >= s_rest_most)
                break;
            continue;
        }
        rest_n += ra > 0;
        float fb[4];
        tile(l, t, tx1, yb, 0, 0, 0, 0, fb, NULL);
        const float fw = fb[2] - fb[0], w = fw + (full - fw) * s;
        const float grow = s > 0.5f || came_at(l->seq) <= 0 ? 1 : ease((float)((now - came_at(l->seq)) / CAME_IN));
        const float h = tile(l, t, tx1, yb, w, 0, 0, 0, NULL, NULL);
        const uint32_t ground = S.menu.open && S.menu.seq == l->seq ? HOVER : s > 0.5f ? RAISED : REST_TILE;
        const int ring = S.focus && !S.typing && S.chosen == l->seq && !menu_glyphs_keyboard();
        if (H.nt < HT) {
            tile(l, t, tx1, yb + (h + t->gap) * (1 - grow), w, la, ground, ring, H.tile[H.nt], H.name[H.nt]);
            if (MT_ON) {
                mt_node_(mt_k("%u", l->seq), MT_ITEM, l->name, 0, MT_IF(ring, MT_FOCUSED) | MT_IF(l->own, MT_CHECKED), l->text);
                mui_tree_rect(H.tile[H.nt][0], H.tile[H.nt][1], H.tile[H.nt][2], H.tile[H.nt][3]);
                oldest_drawn = i;
            }
            if (la > 0.3f) {
                if (H.tile[H.nt][1] < tiles_top)       /* (cut by the column's top: no pointer above it) */
                    H.tile[H.nt][1] = tiles_top, H.name[H.nt][1] = H.name[H.nt][1] > tiles_top ? H.name[H.nt][1] : tiles_top;
                H.seq[H.nt++] = l->seq;
                if (s > 0.5f) {
                    if (H.last_shown < 0)
                        H.last_shown = i;
                    H.first_shown = i;
                }
            }
        }
        yb -= (h + t->gap) * grow;
    }
    if (s > 0.5f && S.back > 0 && skip > 0)
        S.back -= skip;                                /* (no further back than the first line) */
    mt_list(n, oldest_drawn < 0 ? n : oldest_drawn);
    mt_pop();
    mui_clip_pop();
    if (still() && s <= 0.002f && rest_n == 0 && !S.menu.open) {   /* (still: no line showing, the mark stays: always a place
                                                                  * to click) */
        corner_mark(a);
        if (MT_ON) {
            mt_node("mark", MT_BUTTON, NULL, 0, MT_IF(S.dot, MT_CHECKED), NULL);
            mui_tree_rect(H.mark[0], H.mark[1], H.mark[2], H.mark[3]);
        }
    }
    if (s > 0.002f) {
        s_a = s * a;
        if (n == 0)
            mui_text(x0 + 20, foot - 20, MENU_UI, "No chat yet", 24, K(TC(MENU_OFF)));
        line_row(v, x0 + 18, x1 - 18, line_y0, now);   /* (after the tiles: its list over them) */
        s_a = 1;
    }
    /* the name's menu by its line, left of the box */
    float my = (top + FOOT) / 2;
    for (int k = 0; k < H.nt; k++)
        if (H.seq[k] == S.menu.seq)
            my = H.tile[k][1] - 30;
    s_a = a;
    name_menu(v, x0 - 12, my, now);
    s_a = 1;
}

/* the hints: the box's while focused, else the page's with the box's key added ("Chat") */
static void hints(const char *const *pairs, int n, float page_a, float box_a, int chat)
{
    unsigned acts[10];
    const char *words[10];
    int k = 0;
    if (page_a > 0.002f) {
        if (!pairs || n <= 0)
            return;
        for (int i = 0; i < n && k < 7; i++)
            acts[k] = menu_button_action_of(pairs[2 * i]), words[k++] = pairs[2 * i + 1];
        if (chat)   /* (a chat style, the keyboard: Enter opens the line) */
            acts[k] = open_key(), words[k++] = "Chat";
        mo_hint_row(acts, words, k, mui_width() - 40, 1080 - 56, page_a);
        return;
    }
    if (box_a <= 0.002f)
        return;
    const int kb = menu_glyphs_keyboard();
    if (S.menu.open) {
        acts[k] = MENU_BTN_UP | MENU_BTN_DOWN, words[k++] = "Choose";
        acts[k] = MENU_BTN_OK, words[k++] = "OK";
        acts[k] = MENU_BTN_BACK, words[k++] = "Back";
    } else if (S.typing) {
        if (!kb)
            return;                                    /* (the pad's keyboard shows its own keys' hints) */
        acts[k] = MENU_BTN_ENTER, words[k++] = "Send";
        acts[k] = MENU_BTN_SOCIAL, words[k++] = "Channel";
        acts[k] = MENU_BTN_BACK, words[k++] = "Back";
    } else {
        acts[k] = kb ? MENU_BTN_ENTER : MENU_BTN_OK, words[k++] = "Type";
        acts[k] = MENU_BTN_Y, words[k++] = "Channel";
        if (!kb)
            acts[k] = MENU_BTN_X, words[k++] = "Player";
        acts[k] = MENU_BTN_BACK, words[k++] = "Back";
    }
    mo_hint_row(acts, words, k, mui_width() - 40, 1080 - 56, box_a);
}

static float s_box_a;            /* the box's share this frame (ms_draw), drawn by ms_draw_top */
void ms_draw(double now, float aspect, uint32_t picture_width, const char *const *page_hints, int nhints, float hints_a,
             float mark_a)
{
    init();
    s_now = now;
    const menu_online_view *v = mo_view();
    mui_frame(aspect, picture_width);
    const int on = v && v->server >= 2 && mark_a > 0.002f;
    const float amt = on ? ms_amount() : 0;
    if (amt < 0.5f)
        hints(page_hints, nhints, hints_a * (1 - 2 * amt), 0, on);
    else
        hints(NULL, 0, 0, (amt - 0.5f) * 2, 0);
    s_box_a = on ? mark_a : 0;                         /* (the box itself: ms_draw_top, last) */
}
/* the box, flat, at the end of the menu's frame: over every page, sheet, question and notice (chat-072: "It should just
 * stay above everything all the time"); its share as the frame's ms_draw said it */
void ms_draw_top(double now, float aspect, uint32_t picture_width)
{
    if (menu_tv)
        return;   /* (Piconet TV: the chat box never on the stream) */
    init();
    s_now = now;
    const menu_online_view *v = mo_view();
    const float mark_a = s_box_a;
    s_box_a = 0;
    if (!v || v->server < 2 || !(mark_a > 0.002f)) {
        H.nt = 0, H.nrow = 0;
        no_box(H.col), no_box(H.plate), no_box(H.line), no_box(H.fold), no_box(H.mark), no_box(H.menu),
            no_box(H.list[0]), no_box(H.list[1]);
        return;
    }
    mui_frame(aspect, picture_width);
    static int said;
    if (!said++)                                       /* (a test's pointer lines are in EFB pixels) */
        fprintf(stderr, "menu chat: the picture %u x %u EFB pixels, %.0f 1080ths across\n", menu_gx_efb_width(),
                menu_gx_efb_height(), mui_width());
    box(v, mark_a, now);
}

/* ==== the race's chat (README.md "The chat box", "In races"; the owner, 2026-11-19: "It should just be placed at the
 * right side above the minimap as there's nothing there (and should fade after a bit of time so it doesn't stay there
 * and get in the way of a race)"; "typing IMO should just be restricted to keyboard only. So that way your inputs can
 * flow through") ====
 * Over an online race the player sees (racing or watching), with Options' Chat in races (Off, Lobby the default, All):
 * the newest lines as one-line tiles in a fixed zone above our course map, RACE_MOST at once, each RACE_SHOW s then
 * fading; none before the go (the lines of the intro and the countdown show at GO, or never if older than RACE_HOLD s).
 * The keyboard's Enter opens the typing line there (menu_chat_key: the window gives that Enter to the chat, never to the
 * keyboard's pad, and Esc does Enter's job on the pad instead: Start, the race's menu; the key is app_menu.c's CHAT_KEY,
 * PICONET_CHAT_KEY=NAME in a try); while it is open the keyboard types (menu_text_active: the keyboard's pad reads released, every
 * other controller drives on), Enter sends, Esc leaves, Tab changes the channel. The race's own times (its clock) by
 * line, apart from the box's. */
#define RACE_SHOW 6.0
#define RACE_FADE 1.0
#define RACE_MOST 3
#define RACE_HOLD 4.0            /* a line of the countdown older than this at GO is dropped */
static struct {
    int on;                      /* over an online race the player sees now (its load, count-down, race and results) */
    int setting;                 /* Chat in races: 0 Off, 1 Lobby, 2 All */
    int go;
    uint32_t added;
    double typing_at;            /* when the line came into the race's view (its plate's ease) */
    struct { uint32_t seq; double at; int held; } came[64];   /* the race's times by line (seq % 64) */
} R;
/* the one line (S.typing) has the keyboard over the race (chat-072: the box's line and the race's are one line) */
int ms_race_typing(void) { return R.on && S.typing; }
void ms_race_zone(float W, float out[4])
{
    out[0] = W - MS_RACE_RIGHT - MS_RACE_W, out[1] = MS_RACE_TOP, out[2] = W - MS_RACE_RIGHT, out[3] = MS_RACE_FOOT;
}
static int race_setting(void)
{
    menu_opt_look o;
    memset(&o, 0, sizeof o);
    if (!menu_option_look || menu_option_look(MENU_OPT_RACE_CHAT, 0, &o) != 0 || o.kind != MENU_OPT_CHOICE)
        return 1;
    return o.chosen;
}
static int race_shows(const mo_log_line *l)          /* the setting's channels, never a muted player's */
{
    return !muted_line(l) && (R.setting == 2 || l->ch == CH_LOBBY);
}
static double race_at(const mo_log_line *l)          /* when it shows in the race (-1 never, 0 held for the go) */
{
    const int k = (int)(l->seq % 64);
    return R.came[k].seq == l->seq ? (R.came[k].held ? 0 : R.came[k].at) : -1;
}
/* the line closed by the player over the race (Enter sent it, Esc): its words stay unless sent (the box's rule) */
static void race_stop_typing(void)
{
    if (!S.typing)
        return;
    S.typed_from_focus = 0;
    type_stop();
    fprintf(stderr, "menu chat: race typing closed\n");
}
int ms_race_key_enter = 1;
int ms_race_update(double now, int race, uint32_t pressed)
{
    init();
    const menu_online_view *v = mo_view();
    const int was = R.on;
    R.setting = race_setting();
    /* (chat-072: the whole of the lobby's race the menu is off for, its results and its way back included; 0.7.0 ended
     * at the lobby's stage change, which comes at the race's end, under the results: an open line closed there) */
    R.on = race && v && v->server >= 2 && v->in_lobby && R.setting > 0;
    if (!R.on) {                                       /* (an open line is kept: words, caret, channel) */
        /* (a chat style, menu.h menu_chat_style: wherever the box shows the window gives the keyboard's Enter to its line,
         * never to the menu: 2, Enter alone) */
        const int ready = menu_chat_style && S.shown && !S.typing && !menu_tv ? (rl() ? 3 : 2) : 0;
        const int asked = menu_chat_key ? menu_chat_key(ready) : 0;
        if (asked && ready)
            S.enter_asked = asked;                     /* (rl: 2 for Y, the line in Global) */
        return 0;
    }
    if (v)
        take_lines(now, 0), sent_refused(v, now);      /* (for the box: come while it was hidden) */
    const uint32_t added = mo_log_added();
    const int n = mo_log_count();
    if (!was) {                                        /* (the lines from before the race never show in it) */
        R.added = added, R.go = 0;
        for (int i = 0; i < n; i++)
            R.came[mo_log_line_at(i)->seq % 64].seq = 0;
        /* (the line open in the box goes on over the race, keyboard only; one the pad's on-screen keyboard was typing is
         * closed with its words kept: no pad types in a race, so it would hold the menu side's buttons with no way out
         * for the pad; the keyboard's Enter opens it again as it was) */
        if (S.typing && S.osk.open)
            S.typed_from_focus = 0, type_stop();
        fprintf(stderr, "menu chat: over the race (%s)%s\n", R.setting == 2 ? "all" : "the lobby's",
                S.typing ? ": the open line goes on there" : "");
        if (S.typing)
            R.typing_at = now;
    }
    const int go = menu_race_go ? menu_race_go() : 1;
    uint32_t k = added - R.added;
    R.added = added;
    if (k > (uint32_t)n)
        k = (uint32_t)n;
    for (uint32_t j = k; j > 0; j--) {
        const mo_log_line *l = mo_log_line_at(n - (int)j);
        const int s = (int)(l->seq % 64);
        R.came[s].seq = l->seq, R.came[s].at = now, R.came[s].held = !go;
    }
    if (go && !R.go)                                   /* GO: the countdown's lines now, or dropped when old */
        for (int i = 0; i < 64; i++)
            if (R.came[i].seq && R.came[i].held) {
                R.came[i].held = 0;
                if (now - R.came[i].at > RACE_HOLD)
                    R.came[i].seq = 0;
                else
                    R.came[i].at = now;
            }
    R.go = go;
    S.ch = v->in_lobby ? S.want : CH_GLOBAL;           /* (as the box) */
    const int asked = menu_chat_key ? menu_chat_key(S.typing ? 0 : rl() ? 4 : 1) : 0;   /* (rl: T, Y; menu.h) */
    if (!S.typing && (asked || (ms_race_key_enter && (pressed & MENU_BTN_ENTER)))) {
        if (rl() && asked)
            channel_set(v, asked == 2 ? CH_GLOBAL : CH_LOBBY);
        S.typing = 1, S.typed_from_focus = 0, S.back = 0, S.list = 0, S.menu.open = 0, R.typing_at = now;
        mui_focus(&S.field);                           /* (the words kept from before: the line as it was left) */
        fprintf(stderr, "menu chat: race typing (%s)\n", CH_NAME[S.ch]);
        return 1;
    }
    if (S.typing) {
        if (mui_focused() != &S.field)
            mui_focus(&S.field);
        switch (mui_field_take(&S.field)) {
        case MUI_SENT: send_line(v), race_stop_typing(); break;
        case MUI_CANCEL: race_stop_typing(); break;
        case MUI_TAB: case MUI_TAB_BACK: next_channel(v); break;
        default: break;
        }
        if (S.typing)
            slash(v, 0);
    }
    return S.typing;
}
/* the lines shown now: their alphas (newest first) */
static int race_lines(double now, const mo_log_line **out, float *a, int most)
{
    int k = 0;
    for (int i = mo_log_count() - 1; i >= 0 && k < most; i--) {
        const mo_log_line *l = mo_log_line_at(i);
        const double at = race_at(l);
        if (at < 0)
            break;                                     /* (from before the race: older ones too) */
        if (at == 0 || !race_shows(l))
            continue;
        const double age = now - at;
        float al = ease((float)(age / CAME_IN));
        if (age > RACE_SHOW)
            al *= (float)(1 - (age - RACE_SHOW) / RACE_FADE);
        if (ms_race_typing())
            al = 1;                                    /* (typing: the newest stay) */
        if (al <= 0.003f) {
            if (!ms_race_typing())
                break;
            continue;
        }
        out[k] = l, a[k++] = al > 1 ? 1 : al;
    }
    return k;
}
int ms_race_wanted(double now)
{
    if (!R.on || menu_tv)   /* (Piconet TV: the lobby's chat never on the stream) */
        return 0;
    const mo_log_line *l[RACE_MOST];
    float a[RACE_MOST];
    return ms_race_typing() || race_lines(now, l, a, RACE_MOST) > 0;
}
void ms_race_draw(double now, float aspect, uint32_t picture_width)
{
    if (!R.on || menu_tv)
        return;
    mui_frame(aspect, picture_width);
    float z[4];
    ms_race_zone(mui_width(), z);
    float foot = z[3];
    if (ms_race_typing()) {                                    /* the line typed at the zone's foot: the channel's plate, the words */
        const float y0 = z[3] - LINE_H, my = z[3] - LINE_H / 2;
        s_a = ease((float)((now - R.typing_at) / 0.12));
        const char *word = S.ch == CH_LOBBY ? "LOBBY" : "GLOBAL";
        const float pw = mui_text_width(MENU_DISPLAY, word, 23) + 30;
        mui_rrect(z[0] - 6, y0 - 6, z[2] + 6, z[3] + 6, 9, K(0x000000C0u));
        mui_plate(z[0], y0, z[0] + pw, z[3], K(ch_colour(S.ch)));
        mui_text(z[0] + 14, my, MENU_DISPLAY, word, 23, K(TC(MENU_BLACK)));
        mui_field_draw(&S.field, z[0] + pw + 10, y0, z[2], z[3], 24, 1, now);
        s_a = 1;
        foot = y0 - 12;
    }
    /* the driver's tree: the race's chat (race/chat over a race, menu.c): the line typed, the lines shown by their
     * sequence numbers as the box's (chat/history/41) */
    mt_push("chat", MT_PANEL, NULL, 0, MT_IF(ms_race_typing(), MT_OPEN));
    if (MT_ON && ms_race_typing()) {
        mt_node_("channel", MT_TEXT, NULL, 0, 0, S.ch == CH_LOBBY ? "LOBBY" : "GLOBAL");
        mt_node_("field", MT_FIELD, NULL, 0, MT_FOCUSED | MT_EDITING, mui_field_text(&S.field));
        mui_tree_rect(z[0], z[3] - LINE_H, z[2], z[3]);
    }
    mt_push("history", MT_LIST, NULL, 0, 0);
    const mo_log_line *l[RACE_MOST];
    float a[RACE_MOST];
    const int n = race_lines(now, l, a, RACE_MOST);
    tile_style ts = TILE_COMPACT;
    ts.maxw = z[2] - z[0];
    float yb = foot;
    for (int i = 0; i < n; i++) {
        const double at = race_at(l[i]);
        const float grow = ms_race_typing() ? 1 : ease((float)((now - at) / CAME_IN));
        const float h = tile(l[i], &ts, z[2], yb, 0, 0, 0, 0, NULL, NULL);
        if (yb - h < z[1] - (ms_race_typing() ? 0 : 1))
            break;
        tile(l[i], &ts, z[2], yb + (h + ts.gap) * (1 - grow), 0, a[i], REST_TILE, 0, NULL, NULL);
        if (MT_ON) {
            mt_node_(mt_k("%u", l[i]->seq), MT_ITEM, l[i]->name, 0, MT_IF(l[i]->own, MT_CHECKED), l[i]->text);
            mui_tree_rect(z[0], yb - h, z[2], yb);
        }
        yb -= (h + ts.gap) * grow;
    }
    mt_list(n, 0);
    mt_pop();
    mt_pop();
}
