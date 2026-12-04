/* menu_social.c: the chat box (menu_social.h; README.md "The chat box"). ONE box, the race's, everywhere it shows: the
 * menu's pages over the race, the lobby with its vote and machine choice, the loads, the lobby's race and its results.
 * The owner, 2026-12-03: "WoW/Counter Strike is what most players will be familiar with on PC. ... It's simple, it's a
 * text box with chat. That's all. The one used in races looks good. Additionally, the chat box should never
 * disappear/fade away even during transitions. It operates 'on its own clock'."
 *   the place   a fixed zone (ms_race_zone: right edge 81 in, foot 627, 1080ths; above the course map in a race), the same
 *               on every page and in every race, never moved, never faded with a page or a load
 *   the lines   the newest RACE_MOST as one-line tiles (the channel's colour as a bar and on the name; the player's own
 *               name gold) stacked up from the zone's foot; each comes in over CAME_IN, shows RACE_SHOW s, fades over
 *               RACE_FADE s, on the box's own clock (real time: box_clock), never reset by a page, a load or a race
 *   typing      Enter opens the line at the zone's foot (a plate naming the channel, the field); Enter sends (an empty
 *               line closes), Esc closes (the words kept for the next open); Tab or /g /global /l /lobby /s /say change
 *               the channel; Page Up, Page Down and the wheel read back while typing (the newest stay shown then).
 *               Nothing but the player closes it: no page, sheet, load, race start or end does (chat-072)
 *   a pad       its Z (Social) opens the line with the on-screen keyboard (the menu's pages only: no pad types in a race)
 *   a name      a click or right-click on one: Reply, Mute (this program's own choice, never sent), View (a racer of
 *               the lobby), Hide emblems, Report (a player of the lobby)
 * Where it shows: online, on the menu's pages over the race (menu.c chat_page) and over the lobby's race (Options >
 * Online > Chat in races: Off none, Lobby its lines only, All). Piconet TV: never.
 * Direction D (Launcher.App Theme.axaml): true black, pure white, tiles 6, the leaning plate for what is active.
 * Our drawing only (host memory).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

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
#define RAISED 0x232623FFu       /* the name's menu (Theme Raised) */
#define HOVER 0x2F332FFFu        /* one tone up under the pointer (Theme Hover) */
#define REST_TILE 0x000000D0u    /* a tile */

enum { CH_LOBBY = 0, CH_GLOBAL = 1 };   /* menu_online's chat channels */
static uint32_t ch_colour(int ch) { return ch == CH_LOBBY ? TC(MENU_ACCENT) : BLUE; }
static const char *const CH_NAME[2] = {"Lobby", "Global"};

#define LINE_H 46.0f             /* the line typed (and the plate) */
#define RACE_SHOW 6.0            /* a line shows this long, then fades */
#define RACE_FADE 1.0
#define RACE_MOST 3              /* lines at once (typing: as many as the zone holds) */
#define CAME_IN 0.25             /* a new tile rises in */
#define LINE_EASE_S 0.12         /* the typed line comes in */
#define NOTE_S 6.0               /* the server's reason for a refusal, a report's answer */

/* the tiles' two sizes: the box's own (one line, the words cut) and a feed's tall one (the name over the words) */
typedef struct tile_style {
    float maxw, bar, pad_l, pad_r, pad_t, pad_b, name_sz, name_h, sz, lh, gap;
    int one_line;
} tile_style;
static const tile_style TILE_BOX = {540, 5, 17, 14, 7, 7, 21, 23, 24, 27, 6, 0};
static const tile_style TILE_COMPACT = {MS_RACE_W, 4, 14, 12, 0, 0, 20, 0, 22, 36, 5, 1};

static struct {
    int ready;
    int typing;                  /* the line is open: only Enter (sent), Esc or a pad's B close it (chat-072) */
    int shown;                   /* the box shows now (menu_social.h ms_frame): an open line has the keys only then */
    int menu_on;                 /* ... over the menu's pages (else over a race) */
    int wanted;                  /* the box belongs on the screen this frame (its frames counted: ms_frame_said) */
    int setting;                 /* Options > Online > Chat in races: 0 Off, 1 Lobby, 2 All */
    int ch;                      /* the channel spoken in */
    int want;                    /* the channel chosen (Lobby: Global while in no lobby, Lobby again in one) */
    int back;                    /* lines read back from the newest while typing */
    double typing_at;            /* when the line opened (its ease) */
    struct { int open, sel; uint32_t seq; double at; } menu;   /* a name's menu: the line it is of */
    int down;                    /* the place the left button went down on (PL_*), PL_NONE none */
    mui_field field;
    mui_osk osk;
    char muted[64][52];          /* muted senders by id ("n:" + the name when no id): this program's own, never sent */
    int nmuted;
    int note_seen, emblem_note_seen;
    double note_at, emblem_note_at;
    uint32_t added;              /* mo_log_added when last taken */
    int seen_ready;
    int enter_asked;             /* the keyboard's Enter given to the box by the window (menu.h menu_chat_key) */
    char sent[MUI_FIELD_BYTES];  /* the last line sent, until the server took it or refused it (a refusal gives it back) */
    double sent_at;
    int sent_refusals;           /* the view's chat_refused when it was sent */
} S;
static float s_a = 1;            /* this drawing's alpha */
/* the frames the box belonged on the screen, was drawn in, and was missing from (ms_frame_said; the driver's state) */
static struct { unsigned long long wanted, drawn, missed; int drawn_now; } F;

/* ==== the box's own clock (the owner: "It operates 'on its own clock'"): real seconds, never the menu's or a race's,
 * so no page, load or race start stops, restarts or jumps a line's time ==== */
static double box_clock(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}

/* when each line came on the box's clock (by seq; -1 from before the first view: never fresh) */
#define CAME_N 512
static struct { uint32_t seq; double at; } s_came[CAME_N];
/* the pointer's places, from the last drawing (1080ths) */
#define HT 40
static struct {
    float tile[HT][4], name[HT][4];
    uint32_t seq[HT];
    int nt;
    float zone[4], plate[4], line[4], menu[4], row[8][4];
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

int ms_typing(void) { return S.typing && S.shown; }
int ms_race_typing(void) { return S.typing && S.shown && !S.menu_on; }
void ms_race_zone(float W, float out[4])
{
    out[0] = W - MS_RACE_RIGHT - MS_RACE_W, out[1] = MS_RACE_TOP, out[2] = W - MS_RACE_RIGHT, out[3] = MS_RACE_FOOT;
}

static void init(void)
{
    if (S.ready)
        return;
    mui_field_init(&S.field, MUI_FIELD_CHAT, MUI_CHAT_MAX, "");
    memset(&S.osk, 0, sizeof S.osk);
    S.ch = S.want = CH_LOBBY, S.down = 0, S.setting = 1;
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
static void type_start(double now, int pad)
{
    S.typing = 1, S.back = 0, S.menu.open = 0, S.typing_at = now;
    mui_focus(&S.field);
    if (pad)
        mui_osk_open(&S.osk, now);
    fprintf(stderr, "menu chat: typing (%s)%s\n", CH_NAME[S.ch], S.menu_on ? "" : " over the race");
}
static void type_stop(void)
{
    S.typing = 0, S.back = 0;
    mui_osk_close(&S.osk);
    if (mui_focused() == &S.field)
        mui_focus(0);
    fprintf(stderr, "menu chat: typing closed\n");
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
static void send_line(const menu_online_view *v, double now)
{
    slash(v, 1);
    static char t[MUI_FIELD_BYTES];
    mui_field_trimmed(&S.field, t);
    mui_field_set(&S.field, "");
    if (t[0]) {
        mo_act(S.ch == CH_LOBBY ? MO_ACT_CHAT_LOBBY : MO_ACT_CHAT_GLOBAL, t);
        snprintf(S.sent, sizeof S.sent, "%s", t), S.sent_at = now, S.sent_refusals = v->chat_refused;
    }
}
/* a line the server refused (too fast, a blocked word, a repeat, muted): its words back on the closed line, all chosen, for
 * its next open (Enter sends them again, typing replaces them), when nothing was typed since (chat-0731) */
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
/* the line's keys while it is open (the window's keys through the field; a pad's through its on-screen keyboard) */
static void typing_keys(const menu_online_view *v, uint32_t pressed, uint32_t held, double now)
{
    if (mui_focused() != &S.field)
        mui_focus(&S.field);
    switch (mui_field_take(&S.field)) {
    case MUI_SENT: send_line(v, now), type_stop(); return;   /* (sent, or empty: the line closes, as WoW's and CS's) */
    case MUI_CANCEL: type_stop(); return;                    /* Esc: closed, its words kept for the next open */
    case MUI_TAB: case MUI_TAB_BACK: next_channel(v); break;
    case MUI_PAGE_UP: S.back += 2; break;
    case MUI_PAGE_DOWN: S.back = S.back > 2 ? S.back - 2 : 0; break;
    default: break;
    }
    slash(v, 0);
    if (S.osk.open) {                                  /* the pad's keyboard takes the pad (the menu's pages only) */
        mui_osk_input(&S.osk, &S.field, held, pressed, now);
        if (S.field.event == MUI_SENT) {
            mui_field_take(&S.field), send_line(v, now), type_stop();
            return;
        }
        if (!S.osk.open)
            type_stop();                               /* (B: closed, its words kept) */
    } else if (pressed & MENU_BTN_BACK)
        type_stop();                                   /* (a pad's B on a line the keyboard types: closed, as Esc) */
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
    S.menu.open = 1, S.menu.seq = l->seq, S.menu.sel = 0, S.menu.at = now;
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
        type_start(now, !menu_glyphs_keyboard());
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

/* ==== the lines' times (the box's own clock) ==== */
/* the new lines: they came now, wherever the player is (shown or not: a line's time is its own) */
static void take_lines(double now)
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
        came_set(l->seq, now);
        fprintf(stderr, "menu chat: [%s] %s%s: %s\n", CH_NAME[l->ch & 1], l->name, muted_line(l) ? " (muted)" : "",
                l->text);
    }
}
/* a line's alpha by its age: in for CAME_IN, shown RACE_SHOW, out over RACE_FADE (0: not shown) */
static float line_alpha(const mo_log_line *l, double now)
{
    const double at = came_at(l->seq);
    if (at <= 0)
        return 0;
    const double age = now - at;
    float a = ease((float)(age / CAME_IN));
    if (age > RACE_SHOW)
        a *= (float)(1 - (age - RACE_SHOW) / RACE_FADE);
    return a < 0 ? 0 : a;
}
/* the setting's channels over a race (Chat in races: Lobby, the lobby's lines only); never a muted player's */
static int line_shows(const mo_log_line *l) { return !muted_line(l) && (S.menu_on || S.setting == 2 || l->ch == CH_LOBBY); }
/* the lines shown now, newest first, their alphas: typing, every line the zone holds from S.back on, whole; else the
 * fresh ones fading by their age */
static int lines_now(double now, const mo_log_line **out, float *a, int most)
{
    int k = 0, skip = S.typing ? S.back : 0, shown_n = 0;
    for (int i = mo_log_count() - 1; i >= 0 && k < most; i--) {
        const mo_log_line *l = mo_log_line_at(i);
        if (!line_shows(l))
            continue;
        shown_n++;
        if (S.typing) {
            if (skip > 0) {
                skip--;
                continue;
            }
            out[k] = l, a[k++] = 1;
            continue;
        }
        const double at = came_at(l->seq);
        if (at < 0)
            break;                                     /* (from before the first view: older ones too) */
        const float al = line_alpha(l, now);
        if (al <= 0.003f) {
            if (now - at > RACE_SHOW + RACE_FADE)
                break;                                 /* (gone for good: older lines are too) */
            continue;
        }
        out[k] = l, a[k++] = al > 1 ? 1 : al;
    }
    if (S.typing && skip > 0 && S.back > 0)
        S.back -= skip;                                /* (no further back than the oldest line) */
    (void)shown_n;
    return k;
}

/* ==== the pointer (the menu's pages; over a race nothing of the box takes it) ==== */
enum { PL_NONE = 0, PL_NAME = 0x200, PL_ROW = 0x300, PL_PLATE = 0x500, PL_LINE, PL_ZONE, PL_MENU };
static int place_at(float x, float y)
{
    if (S.menu.open && in_box(H.menu, x, y)) {
        for (int k = 0; k < H.nrow; k++)
            if (in_box(H.row[k], x, y))
                return PL_ROW + k;
        return PL_MENU;
    }
    if (in_box(H.plate, x, y))
        return PL_PLATE;
    if (in_box(H.line, x, y))
        return PL_LINE;
    for (int i = 0; i < H.nt; i++)
        if (in_box(H.name[i], x, y))
            return PL_NAME + i;
    /* (a line at rest is words over the page, as WoW's chat frame: only its name takes the pointer; its tile, a hover or
     * a click there, is the page's. pick-1: 0.7.33's and chatkey-1's tiles took the click, so a machine or a vote under
     * a fresh line could not be clicked) */
    if (!S.typing)
        return PL_NONE;
    for (int i = 0; i < H.nt; i++)
        if (in_box(H.tile[i], x, y))
            return PL_ZONE;
    return in_box(H.zone, x, y) ? PL_ZONE : PL_NONE;
}
static int pointer(const menu_online_view *v, int click, int release, int right, float x, float y, float wheel, double now)
{
    const int at = place_at(x, y);
    if (at >= PL_ROW && at < PL_ROW + H.nrow)                  /* (the pointer on a row of the name's menu: it) */
        S.menu.sel = at - PL_ROW;
    if (wheel != 0 && at != PL_NONE && S.typing) {             /* the wheel reads back while typing */
        S.back = wheel > 0 ? S.back + 1 : S.back > 0 ? S.back - 1 : 0;
        return 1;
    }
    if (S.typing && mui_osk_pointer(&S.osk, &S.field, x, y, click, now))
        return 1;
    if (S.typing && at == PL_LINE && mui_field_pointer(&S.field, x, y, click, click, now))
        return 1;
    if (S.typing && (click || right) && at == PL_NONE) {   /* a click off the open line closes it (its words kept) and
                                                         * goes on to the page under it (pick-1: the page took the click
                                                         * and the line went on holding every key and the pad) */
        type_stop();
        return 0;
    }
    if (right && at >= PL_NAME && at < PL_NAME + H.nt) {     /* a right-click on a name: its menu at once */
        menu_open(line_of(H.seq[at - PL_NAME]), now);
        return 1;
    }
    if (click) {
        S.down = at;
        if (S.menu.open && !(at >= PL_ROW && at <= PL_MENU))   /* (a press off the name's menu closes it) */
            S.menu.open = 0;
    }
    if (release) {
        const int down = S.down;
        S.down = PL_NONE;
        if (at == down && at != PL_NONE) {
            if (at >= PL_NAME && at < PL_NAME + H.nt)
                menu_open(line_of(H.seq[at - PL_NAME]), now);
            else if (at >= PL_ROW && at < PL_ROW + H.nrow)
                menu_act(v, at - PL_ROW, now);
            else if (at == PL_PLATE && S.typing)
                next_channel(v);                       /* (a click on the plate: the other channel) */
        }
    }
    return at != PL_NONE && (click || release || right);   /* (a click on the box goes no further) */
}
int ms_covers(float x, float y) { return S.shown && S.menu_on && place_at(mui_from_efb_x(x), mui_from_efb_y(y)) != PL_NONE; }
int ms_pointer_over(float x, float y)
{
    if (!S.shown || !S.menu_on)
        return 0;
    const int at = place_at(mui_from_efb_x(x), mui_from_efb_y(y));
    return at >= PL_NAME && at != PL_ZONE && at != PL_MENU;
}

/* ==== each frame ==== */
static int race_setting(void)
{
    menu_opt_look o;
    memset(&o, 0, sizeof o);
    if (!menu_option_look || menu_option_look(MENU_OPT_RACE_CHAT, 0, &o) != 0 || o.kind != MENU_OPT_CHOICE)
        return 1;
    return o.chosen;
}
int ms_frame(int menu_on, int placed, uint32_t race_pressed)
{
    init();
    const double now = box_clock();
    const menu_online_view *v = mo_view();
    const int online = v && v->server >= 2;
    S.setting = race_setting();
    const int was_menu = S.menu_on, was_shown = S.shown;
    S.menu_on = menu_on;
    S.shown = online && !menu_tv && placed && (menu_on || (v->in_lobby && S.setting > 0));
    S.wanted = S.shown;
    if (online)
        take_lines(now), sent_refused(v, now);
    if (S.shown != was_shown || (S.shown && menu_on != was_menu))
        fprintf(stderr, "menu chat: the box %s\n", !S.shown ? "away (no page of its)" : menu_on ? "over the menu's pages"
                                                    : S.setting == 2 ? "over the race (all)" : "over the race (the lobby's)");
    if (!S.shown) {                                    /* (an open line is kept, words and caret, and gives the keys back
                                                        * until the box shows again) */
        if (S.typing) {
            mui_osk_close(&S.osk);
            if (mui_focused() == &S.field)
                mui_focus(0);
        }
        S.menu.open = 0, S.enter_asked = 0;
        if (menu_chat_key)
            menu_chat_key(0);
        return 0;
    }
    S.ch = v->in_lobby ? S.want : CH_GLOBAL;
    /* the keyboard's Enter: the window gives it to the line while it may open (menu.h menu_chat_key: 2 over the pages,
     * Esc the menu's Back; 1 over a race, Esc then the keyboard's Start) */
    const int asked = menu_chat_key ? menu_chat_key(S.typing ? 0 : menu_on ? 2 : 1) : 0;
    if (menu_on) {
        S.enter_asked |= asked;                        /* (taken by ms_update, the page's own update) */
        if (S.typing && mui_focused() != &S.field)
            mui_focus(&S.field);
        return 0;
    }
    S.enter_asked = 0, S.menu.open = 0;
    if (S.typing && S.osk.open)                        /* (no pad types in a race: its keyboard closes, the words kept;
                                                        * the keyboard's Enter opens the line again as it was) */
        type_stop();
    if (!S.typing && (asked || (race_pressed & MENU_BTN_ENTER))) {
        type_start(now, 0);
        return 1;
    }
    if (S.typing)
        typing_keys(v, 0, 0, now);
    return S.typing;
}
int ms_update(double now_menu, uint32_t pressed, uint32_t held, double dt, int allowed)
{
    (void)now_menu, (void)dt, (void)allowed;
    init();
    const double now = box_clock();
    float px, py, wheel;
    int valid, release, right;
    const int click = mo_pointer_take(&px, &py, &valid, &wheel, &release, &right);
    const menu_online_view *v = mo_view();
    if (!S.shown || !S.menu_on || !v)
        return 0;
    /* the keyboard's Enter (the window's, or a press the window did not take: the box's first frame) opens the line at
     * once and confirms nothing on the page (chatkey-1; the owner, 2026-12-03: "Can we just not use enter for anything
     * other than chat?"); a pad's Z (Tab too) opens it, with the pad's on-screen keyboard for a pad */
    if (!S.typing && (S.enter_asked || (pressed & MENU_BTN_ENTER))) {
        S.enter_asked = 0;
        type_start(now, 0);
        return 1;
    }
    S.enter_asked = 0;
    if (!S.typing && (pressed & MENU_BTN_SOCIAL)) {   /* (the hint's "Chat" clicked: the line, the pad's keyboard with it
                                                        * when a pad was the last touched) */
        type_start(now, !menu_glyphs_keyboard());
        return 1;
    }
    int took = 0;
    if (valid)
        took = pointer(v, click, release, right, px, py, wheel, now);
    if (S.menu.open && !line_of(S.menu.seq))
        S.menu.open = 0;
    if (S.menu.open) {                                 /* the name's menu takes the buttons */
        if (pressed & MENU_BTN_UP)
            S.menu.sel = (S.menu.sel + ACTS - 1) % ACTS;
        else if (pressed & MENU_BTN_DOWN)
            S.menu.sel = (S.menu.sel + 1) % ACTS;
        else if (pressed & MENU_BTN_OK)
            menu_act(v, S.menu.sel, now);
        else if (pressed & (MENU_BTN_BACK | MENU_BTN_X))
            S.menu.open = 0;
        return 1;
    }
    if (S.typing) {
        typing_keys(v, pressed, held, now);
        return 1;
    }
    return took;
}

/* ==== the tiles ==== */
/* a line's tile laid out (and drawn when a > 0): its right edge at x1, its foot at yb, `w` its width (0: fitted to its
 * words, maxw at most); returns its height; `box` and `name` get the tile's and the name's boxes */
static float tile(const mo_log_line *l, const tile_style *t, float x1, float yb, float w, float a, uint32_t ground,
                  float box[4], float name[4])
{
    const float words_w = t->maxw - t->bar - t->pad_l - t->pad_r;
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

float ms_feed_draw(const float slot[4], int size, int most, float a, double now_unused)
{
    (void)now_unused;
    const double now = box_clock();
    tile_style ts = size == MS_TILES_COMPACT ? TILE_COMPACT : TILE_BOX;
    if (ts.maxw > slot[2] - slot[0])
        ts.maxw = slot[2] - slot[0];
    float yb = slot[3];
    int shown = 0;
    for (int i = mo_log_count() - 1; i >= 0 && shown < most; i--) {
        const mo_log_line *l = mo_log_line_at(i);
        if (muted_line(l) || (size == MS_TILES_COMPACT && l->own))
            continue;
        const double at = came_at(l->seq);
        if (at < 0 || now - at > RACE_SHOW + RACE_FADE)
            break;
        const float la = line_alpha(l, now) * a;
        if (la <= 0.003f)
            continue;
        const float grow = ease((float)((now - at) / CAME_IN));
        const float h = tile(l, &ts, slot[2], yb, 0, 0, 0, NULL, NULL);
        if (yb - h < slot[1])
            break;
        tile(l, &ts, slot[2], yb + (h + ts.gap) * (1 - grow), 0, la, REST_TILE, NULL, NULL);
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
    if (y + hh > 1080 - 104)
        y = 1080 - 104 - hh;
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
    mt_push("menu", MT_DIALOG, l->name, 0, MT_OPEN);   /* (the driver's tree: chat/menu/reply ...) */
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

/* ==== the box: one drawing for the pages and the race ==== */
int ms_box_wanted(void) { return S.shown; }
void ms_box_draw(float aspect, uint32_t picture_width)
{
    H.nt = 0, H.nrow = 0;
    no_box(H.zone), no_box(H.plate), no_box(H.line), no_box(H.menu);
    if (!S.shown || menu_tv)
        return;
    init();
    F.drawn_now = 1;
    const double now = box_clock();
    const menu_online_view *v = mo_view();
    mui_frame(aspect, picture_width);
    float z[4];
    ms_race_zone(mui_width(), z);
    set_box(H.zone, z[0], z[1], z[2], z[3]);
    mt_away();   /* (the driver's tree: the chat box is over every page and race, a root node) */
    mt_push("chat", MT_PANEL, NULL, 0, MT_IF(S.typing, MT_OPEN));
    mui_tree_rect(z[0], z[1], z[2], z[3]);
    float foot = z[3];
    if (S.typing) {                                    /* the line typed at the zone's foot: the channel's plate, the words */
        const float y0 = z[3] - LINE_H, my = z[3] - LINE_H / 2;
        s_a = ease((float)((now - S.typing_at) / LINE_EASE_S));
        const char *word = S.ch == CH_LOBBY ? "LOBBY" : "GLOBAL";
        const float pw = mui_text_width(MENU_DISPLAY, word, 23) + 30;
        mui_rrect(z[0] - 6, y0 - 6, z[2] + 6, z[3] + 6, 9, K(0x000000C0u));
        mui_plate(z[0], y0, z[0] + pw, z[3], K(ch_colour(S.ch)));
        mui_text(z[0] + 14, my, MENU_DISPLAY, word, 23, K(TC(MENU_BLACK)));
        set_box(H.plate, z[0], y0, z[0] + pw, z[3]);
        set_box(H.line, z[0] + pw + 10, y0, z[2], z[3]);
        mui_field_draw(&S.field, z[0] + pw + 10, y0, z[2], z[3], 24, !S.osk.open, now);
        mt_node("channel", MT_CHOICE, NULL, 0, 0, word);
        mui_tree_rect(z[0], y0, z[0] + pw, z[3]);
        mt_node("field", MT_FIELD, S.ch == CH_LOBBY ? "Say something to the lobby" : "Say something to everyone", 0,
                 MT_FOCUSED | MT_EDITING, mui_field_text(&S.field));
        mui_tree_rect(z[0] + pw + 10, y0, z[2], z[3]);
        if (S.osk.open) {                              /* a pad's keyboard: above the line, the zone's width */
            const float kh = mui_osk_height(&S.osk, &S.field, z[2] - z[0]);
            mui_osk_draw(&S.osk, &S.field, z[0], y0 - 12 - kh, z[2] - z[0], now);
            foot = y0 - 24 - kh;
        } else
            foot = y0 - 12;
        s_a = 1;
    }
    /* the notes: why the last line was refused (the server's words), a report's answer */
    if (v) {
        if (v->chat_refused != S.note_seen)
            S.note_seen = v->chat_refused, S.note_at = now;
        if (v->emblem_notes != S.emblem_note_seen)
            S.emblem_note_seen = v->emblem_notes, S.emblem_note_at = now;
        const char *note = v->chat_note[0] && now - S.note_at < NOTE_S ? v->chat_note
                         : v->emblem_note[0] && now - S.emblem_note_at < NOTE_S ? v->emblem_note : NULL;
        if (note) {
            mui_rrect(z[0] - 6, foot - 40, z[2] + 6, foot - 4, 6, 0x000000C0u);
            mui_text(z[0] + 8, foot - 22, MENU_UI, note, 22, TC(MENU_WHITE));
            foot -= 46;
        }
    }
    /* the lines, the newest at the foot (typing: as many as the zone holds, read back by Page Up / Down, the wheel) */
    mt_push("history", MT_LIST, NULL, 0, 0);
    mui_tree_rect(z[0], z[1], z[2], foot);             /* (the list's place: the zone above the line, lines or none) */
    const mo_log_line *l[HT];
    float a[HT];
    const int n = lines_now(now, l, a, S.typing ? HT : RACE_MOST);
    tile_style ts = TILE_COMPACT;
    ts.maxw = z[2] - z[0];
    const float top = S.typing ? fminf(z[1], foot - 3 * (ts.lh + ts.gap)) : z[1];
    float yb = foot;
    for (int i = 0; i < n; i++) {
        const double at = came_at(l[i]->seq);
        const float grow = S.typing || at <= 0 ? 1 : ease((float)((now - at) / CAME_IN));
        const float h = tile(l[i], &ts, z[2], yb, 0, 0, 0, NULL, NULL);
        if (yb - h < top - 1)
            break;
        if (H.nt < HT) {
            tile(l[i], &ts, z[2], yb + (h + ts.gap) * (1 - grow), 0, a[i], REST_TILE, H.tile[H.nt], H.name[H.nt]);
            H.seq[H.nt++] = l[i]->seq;
        }
        if (MT_ON) {   /* (its rect the tile's own: the name at its left) */
            mt_node_(mt_k("%u", l[i]->seq), MT_ITEM, l[i]->name, 0, MT_IF(l[i]->own, MT_CHECKED), l[i]->text);
            if (H.nt > 0 && H.seq[H.nt - 1] == l[i]->seq)
                mui_tree_rect(H.tile[H.nt - 1][0], H.tile[H.nt - 1][1], H.tile[H.nt - 1][2], H.tile[H.nt - 1][3]);
            else
                mui_tree_rect(z[0], yb - h, z[2], yb);
        }
        yb -= (h + ts.gap) * grow;
    }
    {   /* (the list says every line kept and the oldest drawn: its log index) */
        int first = mo_log_count();
        for (int i = mo_log_count() - 1, k = n; i >= 0 && k > 0; i--)
            if (mo_log_line_at(i) == l[k - 1])
                first = i, k = 0;
        mt_list(mo_log_count(), first);
    }
    mt_pop();
    /* the name's menu, left of the zone by its line (the menu's pages) */
    float my = z[1];
    for (int k = 0; k < H.nt; k++)
        if (H.seq[k] == S.menu.seq)
            my = H.tile[k][1] - 30;
    if (S.menu_on && v)
        name_menu(v, z[0] - 12, my, now);
    mt_pop();
    mt_home();
}

/* the hints: the page's, with the box's key added ("Chat": the keyboard's Enter, a pad's Z) */
static void hints(const char *const *pairs, int n, float page_a, int chat)
{
    unsigned acts[10];
    const char *words[10];
    int k = 0;
    if (page_a <= 0.002f || !pairs || n <= 0)
        return;
    for (int i = 0; i < n && k < 7; i++)
        acts[k] = menu_button_action_of(pairs[2 * i]), words[k++] = pairs[2 * i + 1];
    if (chat)
        acts[k] = menu_glyphs_keyboard() ? MENU_BTN_ENTER : MENU_BTN_SOCIAL, words[k++] = "Chat";
    mo_hint_row(acts, words, k, mui_width() - 40, 1080 - 56, page_a);
}
void ms_draw(double now, float aspect, uint32_t picture_width, const char *const *page_hints, int nhints, float hints_a)
{
    (void)now;
    init();
    mui_frame(aspect, picture_width);
    /* (no "Chat" on a pad where the page's Z is its own: the MACHINE sheet's All 41, menu.c) */
    hints(page_hints, nhints, hints_a, S.shown && S.menu_on && (menu_glyphs_keyboard() || !mo_sheet_uses_z()));
}

/* ==== the frames the box was missing from (the driver's state: handbook/driver.md "State") ==== */
void ms_frame_said(void)
{
    if (S.wanted) {
        F.wanted++;
        if (F.drawn_now)
            F.drawn++;
        else {
            F.missed++;
            static unsigned long long said;
            if (F.missed - said >= 1 && (said == 0 || F.missed - said >= 60))
                fprintf(stderr, "menu chat: the box missing from a frame it belonged on (%llu so far)\n", F.missed), said = F.missed;
        }
    }
    F.drawn_now = 0;
}
void ms_frames_counted(unsigned long long *wanted, unsigned long long *drawn, unsigned long long *missed)
{
    *wanted = F.wanted, *drawn = F.drawn, *missed = F.missed;
}
