/* menu_online.c: the online screens (README.md "Online: Join, the lobby and chat"), the owner's design A "Trackside"
 * (lobbydesign/out DESIGN.md, 2026-11-15): the Online page's and Quick Play page's words (menu.c draws them as its
 * other pages, with their camera, anchor and motion), the lobby's page (the roster turned in the world on the left, the
 * title group turned the other way on the right, the actions, the hints) and
 * the chat's lines for Social (menu_social.c, the one flat piece), over the program's lobby link (menu_online.h). The behaviour is the launcher's (Launcher.Core's QuickPlaySession, the Play page's lobby
 * rows, StatusText's words; LobbyViewModel.Chat): this file only shows it and passes the player's acts on.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sim_image.h"
#include "menu_internal.h"
#include "menu_garage.h"
#include "menu_gx.h"
#include "menu_online.h"
#include "menu_nowplaying.h"
#include "menu_titleart.h"
#include "menu_tune.h"
#include "menu_ui.h"
#include "menu_glyph.h"
#include "menu_social.h"
#include "menu_mpick.h"
#include "menu_2d.h"
#include "menu_custom.h"
#include "menu_lobby.h"
#include "menu_lobby_words.h"
#include "menu_tree.h"
#include "menu_coursepick.h"

void (*menu_online_get)(menu_online_view *out);
int (*menu_online_chat)(int channel, uint32_t index, mo_chat_line *out);
void (*menu_online_act)(int act, const char *arg);
int (*menu_online_mask)(char *text, int bytes);
int (*menu_online_emblem)(uint32_t key, uint8_t *pic);
int (*menu_online_custom_lobby)(int i, mo_custom_lobby *out);
int (*menu_online_rule)(int list, int row, mo_rule_row *out);
int (*menu_online_preset)(char *out, int bytes);

#define GOLD 0xFFD500FFu        /* Theme GoldColor: the mark only (the bar over your name, your name in chat) */
#define WELL 0x171917FFu

static menu_online_view s_v;
static int s_have;               /* a view came (the program has a link) */
static int s_watching;
static double s_now;

static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static float ease(float x)       /* Direction D's EaseOut (.2,.8,.2,1), near enough for the screens' own motion */
{
    x = clampf(x, 0, 1);
    return 1 - powf(1 - x, 3);
}
static uint32_t alpha(uint32_t rgba, float a)
{
    const float k = clampf(a, 0, 1) * (float)(rgba & 0xFFu);
    return (rgba & 0xFFFFFF00u) | (uint32_t)(k + 0.5f);
}
static void act(int what, const char *arg)
{
    if (menu_online_act)
        menu_online_act(what, arg);
}

/* the player's avatar (menu_online_avatar_set): kept here until the program's link takes it, with its picture (the
 * caller's bytes copied): the link answers the server's ask for it (emblemsWanted) as it does the machine's emblems' */
static char s_avatar[65];
static uint8_t s_avatar_pic[8192];
static int s_avatar_has_pic;
static char s_avatar_arg[65 + 1 + 10924 + 1];   /* "NAME" or "NAME PICTURE" (its base64, as Online.Protocol's) */
static int s_avatar_set;         /* menu_online_avatar_set was called */
static int s_avatar_told;        /* ... and the link was handed that value */
static void avatar_tell(void)
{
    if (s_avatar_set && !s_avatar_told && menu_online_act) {
        menu_online_act(MO_ACT_AVATAR, s_avatar_arg);
        s_avatar_told = 1;
    }
}
static void base64(const uint8_t *in, int n, char *out)
{
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < n; i += 3) {
        const uint32_t a = in[i], b = i + 1 < n ? in[i + 1] : 0, c = i + 2 < n ? in[i + 2] : 0, v = a << 16 | b << 8 | c;
        *out++ = k[v >> 18], *out++ = k[v >> 12 & 63];
        *out++ = i + 1 < n ? k[v >> 6 & 63] : '=';
        *out++ = i + 2 < n ? k[v & 63] : '=';
    }
    *out = 0;
}
void menu_online_avatar_set(const char *hex64, const uint8_t *pic)
{
    char v[65] = "";
    if (hex64 && strlen(hex64) == 64) {
        for (int i = 0; i < 64; i++) {
            const char c = hex64[i];
            v[i] = c >= 'A' && c <= 'F' ? (char)(c - 'A' + 'a') : c;
        }
        v[64] = 0;
    }
    if (!v[0])
        pic = NULL;
    if (s_avatar_set && strcmp(v, s_avatar) == 0 && (pic != NULL) == s_avatar_has_pic &&
        (!pic || memcmp(pic, s_avatar_pic, sizeof s_avatar_pic) == 0))
        return;
    memcpy(s_avatar, v, sizeof s_avatar);
    memcpy(s_avatar_arg, v, sizeof v);
    s_avatar_has_pic = pic != NULL;
    if (pic) {
        memcpy(s_avatar_pic, pic, sizeof s_avatar_pic);
        s_avatar_arg[64] = ' ';
        base64(s_avatar_pic, (int)sizeof s_avatar_pic, s_avatar_arg + 65);
    }
    s_avatar_set = 1, s_avatar_told = 0;
    avatar_tell();
}

/* Options' "Show other players' emblems" off: the others' avatars hidden, as their emblems are (app_menu.c online_get
 * drops the others' emblem keys) */
static void avatars_shown(menu_online_view *v)
{
    menu_opt_look look;
    memset(&look, 0, sizeof look);
    if (!menu_option_look || menu_option_look(MENU_OPT_SHOW_EMBLEMS, 0, &look) != 0 || look.on)
        return;
    for (int i = 0; i < v->nplayer; i++)
        if (!v->player[i].me && v->player[i].avatar_state != MO_AVATAR_NONE)
            v->player[i].avatar = 0, v->player[i].avatar_state = MO_AVATAR_HIDDEN;
    for (int l = 0; l < v->nlobby; l++)
        for (int i = 0; i < v->lobby[l].nracer; i++)
            if (v->lobby[l].racer[i].avatar_state != MO_AVATAR_NONE)
                v->lobby[l].racer[i].avatar = 0, v->lobby[l].racer[i].avatar_state = MO_AVATAR_HIDDEN;
}
/* the view from the program, as the pages read it (mo_view) */
static void view_get(void)
{
    menu_online_get(&s_v);
    s_have = 1;
    avatars_shown(&s_v);
    avatar_tell();
}

/* "Port Town: Aero Dive" as the design writes it: "Port Town · Aero Dive" (venue, course): menu_lobby_words.c's */
static void course_words(const char *name, char *venue, size_t vn, char *course, size_t cn)
{
    lw_course_words(name, venue, vn, course, cn);
}

/* ==== the chat's one log, taken each frame: both channels' lines in the order they came (the chat box,
 * menu_social.c; README.md "The chat box") ==== */
#define LOG_CAP 400
#define LOG_TAKE 200                     /* a channel's lines taken again at most (the link keeps 200 a channel) */
static mo_log_line s_log[LOG_CAP];       /* a ring, the oldest at s_log_first (host memory: this program's own) */
static int s_log_first, s_log_n;
static uint32_t s_taken[2], s_added, s_fresh_from[2], s_take_order, s_log_seq;
static mo_log_line *log_at(int i) { return &s_log[(s_log_first + i) % LOG_CAP]; }
static void log_add(const mo_chat_line *l, int ch)
{
    if (s_log_n == LOG_CAP)
        s_log_first = (s_log_first + 1) % LOG_CAP, s_log_n--;
    mo_log_line *e = log_at(s_log_n++);
    snprintf(e->name, sizeof e->name, "%s", l->name);
    snprintf(e->id, sizeof e->id, "%s", l->id);
    snprintf(e->text, sizeof e->text, "%s", l->text);
    e->ch = ch, e->own = l->own != 0, e->notice = l->notice != 0;
    e->order = l->order ? l->order : ++s_take_order, e->seq = ++s_log_seq;
    for (int i = s_log_n - 1; i > 0 && log_at(i - 1)->order > log_at(i)->order; i--) {   /* (two channels' lines of one
                                                                                        * frame: into their order) */
        static mo_log_line t;
        t = *log_at(i), *log_at(i) = *log_at(i - 1), *log_at(i - 1) = t;
    }
}
static void take_chat(void)
{
    if (!menu_online_chat)
        return;
    {   /* Hide swear words switched: the lines kept are taken again, shown the new way (as the launcher shows them) */
        static int masking = -1;
        const int now = menu_online_mask ? menu_online_mask(NULL, 0) : 0;
        if (masking >= 0 && now != masking) {
            s_log_n = 0;
            for (int ch = 0; ch < 2; ch++)
                s_fresh_from[ch] = s_taken[ch],
                s_taken[ch] = s_v.chat_count[ch] > LOG_TAKE ? s_v.chat_count[ch] - LOG_TAKE : 0;
        }
        masking = now;
    }
    for (int ch = 0; ch < 2; ch++)
        while (s_taken[ch] < s_v.chat_count[ch]) {
            static mo_chat_line l;
            memset(&l, 0, sizeof l);
            if (menu_online_chat(ch, s_taken[ch], &l)) {
                if (menu_online_mask)                      /* (the launcher's Shown: every line, the player's own too) */
                    menu_online_mask(l.text, (int)sizeof l.text);
                log_add(&l, ch);
                if (s_taken[ch] >= s_fresh_from[ch])
                    s_added++;
            }
            s_taken[ch]++;
        }
}

/* the log's lines (tests read them): the lobbies listed and the player's lobby's members, each time they change */
static void log_changes(void)
{
    static char last_list[1024], last_roster[2048];
    char t[2048];
    size_t n = 0;
    for (int i = 0; i < s_v.nlobby && n < sizeof t - 128; i++) {
        char st[64];
        lw_record r;                                   /* (the log says the lobby as its row does: the record's words) */
        lw_listed(&s_v.lobby[i], 0, &r);
        snprintf(st, sizeof st, r.lap_word[0] ? "%s \xC2\xB7 %s" : "%s%s", r.now.word, r.lap_word);
        n += (size_t)snprintf(t + n, sizeof t - n, "%sQUICK PLAY %d %d/%d %s%s", i ? " | " : "", i + 1, s_v.lobby[i].players,
                              s_v.lobby[i].capacity, st, s_v.lobby[i].joinable ? "" : " (other version)");
    }
    t[n < sizeof t ? n : sizeof t - 1] = 0;
    if (s_v.status_ok && strcmp(t, last_list)) {
        snprintf(last_list, sizeof last_list, "%s", t);
        fprintf(stderr, "menu online: lobbies: %s\n", t[0] ? t : "none");
    }
    n = 0;
    if (s_v.in_lobby) {
        n += (size_t)snprintf(t, sizeof t, "%s, %s:", s_v.lobby_id, s_v.stage == MO_RACING ? "racing" : "gathering");
        for (int i = 0; i < s_v.nplayer && n < sizeof t - 96; i++) {
            const mo_player *p = &s_v.player[i];
            n += (size_t)snprintf(t + n, sizeof t - n, " %s%s%s%s", p->next_race ? "next:" : "", p->name, p->me ? "*" : "",
                                  p->emblem ? "(emblem)" : "");
        }
    } else
        snprintf(t, sizeof t, "%s", s_v.joining ? "joining" : s_v.refused[0] ? s_v.refused : "none");
    if (strcmp(t, last_roster)) {
        snprintf(last_roster, sizeof last_roster, "%s", t);
        fprintf(stderr, "menu online: lobby %s\n", t);
    }
}

static int votes_update(uint32_t pressed);
static int vote_panel(void);
static void votes_frame(void);
static void drawn_shift(double by);

/* each update (menu.c), whatever the page: the view and the chat's new lines; `pages` 1 while an Online page shows */
void mo_frame(double now, int pages)
{
    if (now < s_now)
        drawn_shift(now - s_now);                      /* (the clock went on over a watched race: the draw's time kept) */
    s_now = now;
    ms_test_install();                                 /* (MENU_SOCIAL_TEST: a made-up lobby for tests) */
    if (!menu_online_get) {
        s_have = 0;
        return;
    }
    view_get();
    if (pages != s_watching) {
        s_watching = pages;
        act(MO_ACT_WATCH, pages ? "1" : "0");
    }
    take_chat();
    log_changes();
    votes_frame();
}

/* each update while the menu is off (a race): the view and the chat's new lines only, for the race's chat */
void mo_chat_frame(void)
{
    ms_test_install();
    if (!menu_online_get)
        return;
    view_get();
    take_chat();
}

int mo_server(void) { return s_have ? s_v.server : 0; }
/* the view again, at once (menu_custom.c after an act: the rows and the words as the act left them) */
void mo_refresh(void)
{
    if (menu_online_get)
        view_get();
}

/* ==== the Online page: QUICK PLAY, CUSTOM LOBBIES; the lines are values (the design's 01) ==== */
static char s_online_line[2][64];
const char *mo_online_line(int row)
{
    char *o = s_online_line[row];
    if (row == 0) {
        if (!s_have || !s_v.server)
            snprintf(o, 64, "No server");
        else if (s_v.server < 2)
            snprintf(o, 64, "Connecting");
        else if (!s_v.status_ok)
            snprintf(o, 64, "%s", s_v.status_failed ? "No answer" : "");
        else if (!s_v.nlobby)   /* (CUSTOM LOBBIES' own words for none: net_lobby.cpp LobbiesWord) */
            snprintf(o, 64, "No lobbies");
        else
            snprintf(o, 64, "%d %s", s_v.nlobby, s_v.nlobby == 1 ? "lobby" : "lobbies");   /* (no one's count before accounts) */
    } else if (!s_have || !s_v.server)
        snprintf(o, 64, "No server");
    else if (s_v.server < 2)
        snprintf(o, 64, "Connecting");
    else   /* the last list's count (menu_custom.c's page); before any list came on this link the list is not sent (only
            * while browsing), so a plain line in its place, no ask of the server's */
        snprintf(o, 64, "%s", s_v.custom_line[0] ? s_v.custom_line : "Find or make a lobby");
    return o;
}
int mo_online_dim(int row) { return row == 1 ? !s_have || !s_v.server : !s_have || s_v.server < 2; }

/* ==== Quick Play (menu_quick.c's page): the lobby ANY LOBBY names, the join ==== */
/* the lobby Quick Play would put a new player in (Launcher.Core ServerStatusFeed.QuickPlayLobby): the fullest one
 * with room that is not starting a race, of this program's line; -1 none */
static int any_lobby(void)
{
    int best = -1;
    for (int i = 0; i < s_v.nlobby; i++) {
        const mo_lobby *l = &s_v.lobby[i];
        if (!l->joinable || l->players >= l->capacity || !(l->stage == MO_GATHERING || l->stage == MO_RACING))
            continue;
        if (best < 0 || l->players > s_v.lobby[best].players)
            best = i;
    }
    return best;
}

/* the lobby ANY LOBBY would join now, when its race runs (the hero card's live picture: menu.h menu_hero_frame): 1 */
int mo_quick_live(char *id, size_t n)
{
    const int pick = s_have && s_v.status_ok ? any_lobby() : -1;
    if (pick < 0 || s_v.lobby[pick].stage != MO_RACING || !s_v.lobby[pick].id[0])
        return 0;
    snprintf(id, n, "%s", s_v.lobby[pick].id);
    return 1;
}
static char s_asked_id[48];
/* the Quick Play page (menu_quick.c): the view, the lobby ANY LOBBY names (-1 none), and A on a lobby (-1: the queue,
 * as ANY LOBBY; else that lobby of the view, by its index): 0 when it joins nothing */
int mo_any_lobby(void) { return s_have && s_v.status_ok ? any_lobby() : -1; }
void mo_course_words(const char *name, char *venue, size_t vn, char *course, size_t cn) { course_words(name, venue, vn, course, cn); }
int mo_quick_join(int i)
{
    if (mo_server() < 2 || i >= s_v.nlobby)
        return 0;
    if (i < 0) {
        s_asked_id[0] = 0;
        act(MO_ACT_QUEUE, 0);
        return 1;
    }
    const mo_lobby *l = &s_v.lobby[i];
    if (!l->joinable)
        return 0;
    snprintf(s_asked_id, sizeof s_asked_id, "%s", l->id);
    if (s_v.in_lobby && !strcmp(s_v.lobby_id, l->id))
        return 1;
    act(MO_ACT_JOIN, l->id);
    return 1;
}

/* a race of the player's that the program before this one raced when it ended runs still (the server's offer, in no
 * lobby): ONLINE's QUICK PLAY asks for Quick Play at once (as ANY LOBBY), and the server puts the player in that race's
 * lobby, whose page offers RACE LEFT / REJOIN */
int mo_rejoin_offered(void) { return s_have && s_v.rejoin_offer && !s_v.in_lobby; }

/* ==== the lobby's page (A1-A6) ==== */
static mui_hold s_leave;
static char s_left_id[48];
static double s_entered;
static int custom_lobby(void) { return s_have && s_v.in_lobby && s_v.custom; }

static uint32_t s_told_entered;  /* the told line standing when the page was entered (menu_told.c says them) */
void mo_lobby_enter(double now)
{
    s_entered = now;
    s_told_entered = s_v.told_id;
    s_leave.amount = 0, s_leave.done = 0;
    ml_enter();                                       /* (the page C: menu_lobby.c) */
}
const char *mo_left_lobby(void) { return s_left_id; }

/* B held to leave (0.6 s, draining in 0.12 s): the page's and the watch's one hold (menu_lobby.c ml_watch_update), so
 * the hint row's Leave fills the same way on both (mo_hint_row); 1 the update it fills */
int mo_leave_hold(uint32_t held, double dt) { return mui_hold_update(&s_leave, (held & MENU_BTN_BACK) != 0, dt, 0.6f, 0.12f); }
float mo_leave_amount(void) { return s_leave.amount; }
/* out of the lobby, as the hold's filling asks (the page's B held; the watch's, back on the page: menu.c): MO_LEAVE */
int mo_lobby_leave(void)
{
    snprintf(s_left_id, sizeof s_left_id, "%s", s_v.in_lobby ? s_v.lobby_id : s_asked_id);
    act(MO_ACT_LEAVE, 0);
    return MO_LEAVE;
}

/* each update on the lobby's page: MO_STAY, MO_LEAVE (the hold filled: out of the lobby), MO_GARAGE */
int mo_lobby_update(double now, uint32_t pressed, uint32_t held, double dt)
{
    if (s_have && s_v.told_home && s_v.told_id != s_told_entered) {   /* (a lost link keeps its last lobby: no in_lobby test) */
        /* the lobby or the queue ended without the player's doing (sent home, the link lost, a server's last word):
         * back to Quick Play, where the told line stays said (the launcher's SentHome: home, which shows why) */
        snprintf(s_left_id, sizeof s_left_id, "%s", s_v.in_lobby ? s_v.lobby_id : s_asked_id);
        fprintf(stderr, "menu online: out of the lobby: %s\n", s_v.told);
        return MO_LEAVE;
    }
    if (mo_leave_hold(held, dt))
        return mo_lobby_leave();
    if (s_have && !s_v.in_lobby && !s_v.joining && !s_v.awaiting && !s_v.custom && now - s_entered > 0.5) {
        snprintf(s_left_id, sizeof s_left_id, "%s", s_asked_id);
        fprintf(stderr, "menu online: the lobby's page with no lobby and none on its way (%s): back to Quick Play\n",
                s_v.refused[0] ? s_v.refused : "none");
        return MO_LEAVE;
    }
    if ((pressed & MENU_BTN_Y) && !mo_sheet_now()) {   /* (on the machine choice's sheet Y is a colour: the Garage is
                                                        * its C-stick, MO_GARAGE from votes_update) */
        return MO_GARAGE;
    }
    if (vote_panel() != 2 /* PANEL_CHOICE */)          /* the page C and its vote D2 (menu_lobby.c, menu_vote.c) */
        return ml_update(now, pressed, held, dt);
    const int r = votes_update(pressed);               /* the machine choice takes the page's buttons */
    return r >= 0 ? r : MO_STAY;
}

/* the emblem in a roster row: the game's 64 x 64 RGB5A3 picture (menu_emblem.h), its bytes copied as they are into a
 * host image of the same format (the tiles are GX's in both), kept for the last EMBLEM_KEPT keys seen */
#define EMBLEM_KEPT 48         /* (a lobby's faces: its members' emblems and avatars) */
static struct { uint32_t key, used; menu_gx_image im; } s_emb[EMBLEM_KEPT];
static uint32_t s_emb_clock;
static menu_gx_image emblem_image(uint32_t key)
{
    int slot = 0;
    for (int i = 0; i < EMBLEM_KEPT; i++) {
        if (s_emb[i].key == key && s_emb[i].im) {
            s_emb[i].used = ++s_emb_clock;
            return s_emb[i].im;
        }
        if (s_emb[i].used < s_emb[slot].used)
            slot = i;
    }
    static uint8_t pic[8192];
    if (!menu_online_emblem || !menu_online_emblem(key, pic))
        return 0;
    if (!s_emb[slot].im) {
        const int was = menu_gx_image_owner(MENU_GX_OWN_EMBLEMS);
        s_emb[slot].im = menu_gx_image_new(64, 64, MENU_GX_RGB5A3, 0);
        menu_gx_image_owner(was);
    }
    uint32_t bytes = 0;
    void *data = s_emb[slot].im ? menu_gx_image_bytes(s_emb[slot].im, &bytes) : 0;
    if (!data || bytes != sizeof pic)
        return 0;
    memcpy(data, pic, sizeof pic);
    menu_gx_image_written(s_emb[slot].im);
    s_emb[slot].key = key, s_emb[slot].used = ++s_emb_clock;
    return s_emb[slot].im;
}

/* a leaning plate in the plane, x0..x1 at its foot, h tall about y */
static void plane_plate(float x0, float x1, float y, float h, uint32_t rgba)
{
    const float d = h * MT.plate_lean;
    const menu_gx_vert v[4] = {{x0 - d / 2, y - h / 2, 0, rgba, 0, 0}, {x1 - d / 2, y - h / 2, 0, rgba, 0, 0},
                               {x1 + d / 2, y + h / 2, 0, rgba, 0, 0}, {x0 + d / 2, y + h / 2, 0, rgba, 0, 0}};
    mui_plane_quad(v, 0);
}

/* ==== the lobby's votes: the course vote, the CPU vote and the machine choice (README.md "The lobby's votes") ====
 * The behaviour is the launcher's (LobbyViewModel.Stages: the vote's cards with each option's votes and chance, and
 * the draw; LobbyViewModel's CPU vote; LobbyViewModel.Machine: the machine stage with Ready and its buzzer): the left
 * plane shows the vote's options or the machine choice in the roster's place while the lobby is at that step. */
#define DRAW_RUN 2.8             /* CourseDraw.RunMs: the draw's pointer runs, then stands on the option drawn */
#define DRAW_HOLD 0.9            /* CourseDraw.HoldMs */
#define DRAW_PASSES 3            /* CourseDraw.Passes */
#define BUZZER_MS 3000           /* LobbyViewModel.BuzzerLead: the choice sent this long before its end, unless sent */
#define SPICY 0xFF9F1AFFu        /* Theme SpicyBrush (WarnColor): a spicy card's badge */
enum { PANEL_ROSTER, PANEL_VOTE, PANEL_CHOICE };
enum { HIT_PICK = 0, HIT_PREV = 2, HIT_NEXT = 3 };   /* (the machine choice's regions)*/
static struct {
    char match[24];              /* the vote shown */
    int focus;                   /* the option with the plate */
    double drawn_at;             /* the result came (-1 not yet) */
    double panel_at;             /* the left plane's panel changed (its rows swing open) */
    int panel;
    char choice_match[24];
    int pick;                    /* the machine the choice stands on (an index of s_v.machine) */
    int buzzed;
    int hit0;                    /* the hit regions' first id (menu.c's row ids of the lobby's page) */
    int pick_c;                  /* the machine choice's place in its hand, not wrapped (the hand slides by it) */
    float scroll;
    int resync;                  /* back from the Garage: the hand moves to the machine it sent (mo_racer_changed) */
} V = {.drawn_at = -1};

/* the Garage left back to the lobby (by the player, or by itself before the race: mo_strip_close): the racer kept goes to
 * the server, which takes it at once as the machine choice while it is open; the hand then stands on that machine */
void mo_racer_changed(void)
{
    act(MO_ACT_RACER, "");
    V.resync = 1;
}

/* the Garage kept the racer in the player's settings (menu_garage.c garage_keep, wherever the Garage was left): the
 * link's copy follows, so the next online race has the machine's look and TRAIL as they are now */
void mo_racer_kept(void) { act(MO_ACT_RACER_KEPT, ""); }

/* the course the lobby's vote chose, once its draw has landed on it (menu_online.h; -1: no draw, or still running) */
int menu_online_drawn_course(void)
{
    if (!s_v.in_lobby || !s_v.vote || s_v.drawn < 0 || s_v.drawn >= s_v.nopt || V.drawn_at < 0 || s_now < V.drawn_at + DRAW_RUN)
        return -1;
    return s_v.opt[s_v.drawn].course;
}

int menu_online_lobby_course(void)
{
    if (!s_have || !s_v.in_lobby)
        return -1;
    if (s_v.stage == MO_RACING)   /* (the player's own race: its course, the drawn one; a race without them: free) */
        return mo_strip_race_started() && s_v.course >= 0 ? s_v.course : -1;
    if (s_v.stage == MO_GATHERING)
        return -1;
    const int drawn = menu_online_drawn_course();
    return drawn >= 0 ? drawn : s_v.choice && s_v.choice_course >= 0 ? s_v.choice_course : -1;
}

static int vote_panel(void)
{
    if (!s_v.in_lobby)
        return PANEL_ROSTER;
    const int drawing = V.drawn_at >= 0 && s_now < V.drawn_at + DRAW_RUN + DRAW_HOLD;
    if (s_v.choice && !drawing)
        return PANEL_CHOICE;
    if (s_v.vote && s_v.nopt > 0 && s_v.stage != MO_RACING && s_v.stage != MO_GATHERING &&
        (s_v.stage == MO_STARTING || s_v.drawn >= 0))
        return PANEL_VOTE;
    return PANEL_ROSTER;
}

/* ---- the draw (Launcher.Core CourseDraw): the strip of the options that can be drawn, each as wide as its chance,
 * a slot a vote; the pointer passes it DRAW_PASSES times, ever slower, and stops in a slot of the option drawn ---- */
static void chances(double *c)
{
    long all = 0;
    for (int i = 0; i < s_v.nopt; i++)
        all += s_v.opt[i].votes > 0 ? s_v.opt[i].votes : 0;
    for (int i = 0; i < s_v.nopt; i++)
        c[i] = all == 0 ? 1.0 / s_v.nopt : (s_v.opt[i].votes > 0 ? s_v.opt[i].votes : 0) / (double)all;
}
typedef struct { int opt, slots; double start, width; } draw_part;
static int draw_parts(draw_part *p)
{
    double c[MO_OPTIONS], at = 0;
    chances(c);
    int n = 0;
    for (int i = 0; i < s_v.nopt; i++)
        if (c[i] > 0) {
            p[n].opt = i, p[n].start = at, p[n].width = c[i], p[n].slots = s_v.opt[i].votes > 1 ? s_v.opt[i].votes : 1;
            at += c[i], n++;
        }
    return n;
}
static uint32_t draw_spin(void)  /* any number, the same for the same draw (the launcher's: the match id's hash ^ course) */
{
    uint32_t h = 2166136261u;
    for (const char *s = s_v.vote_match; *s; s++)
        h = (h ^ (uint8_t)*s) * 16777619u;
    return h ^ (uint32_t)s_v.opt[s_v.drawn].course;
}
static double draw_landing(const draw_part *p, int n)
{
    for (int k = 0; k < n; k++)
        if (p[k].opt == s_v.drawn) {
            const uint32_t spin = draw_spin();
            const uint32_t slot = spin % (uint32_t)p[k].slots;
            const double within = 0.2 + 0.6 * ((spin / (uint32_t)p[k].slots) % 1000 / 999.0);
            return p[k].start + p[k].width / p[k].slots * (slot + within);
        }
    return 0;
}
/* the step the draw's frame is on now: its option (-1: no draw, or it has landed) and which of its votes */
static int draw_step(int *vote)
{
    *vote = -1;
    if (s_v.drawn < 0 || V.drawn_at < 0)
        return -1;
    const double t = (s_now - V.drawn_at) / DRAW_RUN;
    if (t >= 1)
        return -1;
    draw_part p[MO_OPTIONS];
    const int n = draw_parts(p);
    if (n == 0)
        return -1;
    const double left = 1 - (t < 0 ? 0 : t);
    double at = fmod(draw_landing(p, n) - DRAW_PASSES * left * left * left, 1.0);
    if (at < 0)
        at += 1;
    for (int k = 0; k < n; k++)
        if (at < p[k].start + p[k].width || k == n - 1) {
            int v = (int)floor((at - p[k].start) / p[k].width * p[k].slots);
            *vote = v < 0 ? 0 : v >= p[k].slots ? p[k].slots - 1 : v;
            return p[k].opt;
        }
    return -1;
}
/* the draw has landed: 0..1 over Emphasis (320 ms) after it, the drawn option widening as the others step back */
static float draw_landed(void)
{
    if (s_v.drawn < 0 || V.drawn_at < 0)
        return 0;
    return ease((float)(s_now - V.drawn_at - DRAW_RUN) / 0.32f);
}

static int choice_index(int machine)
{
    for (int i = 0; i < s_v.nmachine; i++)
        if (s_v.machine[i] == machine)
            return i;
    return -1;
}
static int picked(void) { return V.pick >= 0 && V.pick < s_v.nmachine ? s_v.machine[V.pick] : s_v.choice_start; }
static void send_pick(void)
{
    char a[16];
    snprintf(a, sizeof a, "%d", picked());
    act(MO_ACT_MACHINE, a);
}

/* The machine choice (L1): the machine picker as a sheet over the lobby's race (menu_mpick.h), on the machines the
 * race takes (the others hidden; Z "All 41" shows them greyed), the CUSTOM shelf's builds of an offered pilot too.
 * X and Y step the focused machine's colour (next, previous: the owner, 2026-11-17, "like selecting a color/skin in
 * Smash"), kept a machine. A is the choice sent (READY): the Garage's build changed to the machine (a stock one in its
 * colour) and sent as the racer (a custom: the server then starts the choice on its pilot's machine, sent with it). The
 * C-stick the Garage (Y until Y stepped the colours), B the sheet put away (A shows it again, and there Y is the Garage
 * as on the rest of the page; B held leaves the lobby, as before). */
static mpick_sheet s_sheet;
static int s_sheet_away;
static int lobby_offers(int m) { return choice_index(m) >= 0; }
static void sheet_open(void)
{
    garage_build on;
    memset(&on, 0, sizeof on);
    if (garage_ready())
        garage_get(&on);
    if (on.custom ? !lobby_offers(on.pilot) : !lobby_offers(on.machine)) {
        memset(&on, 0, sizeof on);
        on.machine = picked() >= 0 ? picked() : 0;
    }
    mpick_sheet_open(&s_sheet, "MACHINE", &on, lobby_offers, 0x5000, s_now);
    s_sheet.extra = "GARAGE", s_sheet.own_hints = 1;
    s_sheet_away = 0;
}
static int sheet_shown(void) { return s_sheet.open && !s_sheet_away && s_v.choice; }

/* each frame (mo_frame): a new vote, its result, a new machine choice, the buzzer; their log lines (the tests') */
static void votes_frame(void)
{
    if (!s_v.vote)
        V.match[0] = 0, V.drawn_at = -1;
    else if (strcmp(V.match, s_v.vote_match)) {
        snprintf(V.match, sizeof V.match, "%s", s_v.vote_match);
        V.focus = s_v.vote_mine >= 0 ? s_v.vote_mine : 0;
        V.drawn_at = -1;
        title_art_venues_release();                   /* (the last vote's pictures, if it never left the screen) */
        char t[512];
        size_t n = 0;
        for (int i = 0; i < s_v.nopt && n < sizeof t - 96; i++)
            n += (size_t)snprintf(t + n, sizeof t - n, "%s%d %s%s%s%s", i ? ", " : "", s_v.opt[i].course,
                                  s_v.opt[i].venue[0] ? s_v.opt[i].venue : "Random", s_v.opt[i].venue[0] ? ": " : "",
                                  s_v.opt[i].venue[0] ? s_v.opt[i].track : "", s_v.opt[i].badge[0] ? " (spicy)" : "");
        fprintf(stderr, "menu online: course vote %s: %s; %d s\n", s_v.vote_match, t, (s_v.vote_ms + 500) / 1000);
        /* (render1-vk130; render1-vk148 at the join: the old layout's hand went with 449d78a) no disc pictures read here: the
         * page C's vote tiles (menu_vote.c) draw the course's track (cpk_tile_draw), never these; made here they were 8 x 1.7 ms
         * on its first frame, a 28 ms wait for nothing */
    }
    if (s_v.vote) {
        static char last[160];
        char t[160];
        size_t n = 0;
        for (int i = 0; i < s_v.nopt && n < sizeof t - 16; i++)
            n += (size_t)snprintf(t + n, sizeof t - n, "%s%d", i ? "," : "", s_v.opt[i].votes);
        snprintf(t + n, sizeof t - n, " mine %d, %d of %d voted", s_v.vote_mine, s_v.voted, s_v.voters);
        if (strcmp(t, last))
            snprintf(last, sizeof last, "%s", t), fprintf(stderr, "menu online: votes %s\n", t);
    }
    if (s_v.vote && s_v.drawn < 0) {                  /* the server's new end (every racer has voted: over 5 s later) */
        static char at[24];
        static int32_t last = -1;
        if (strcmp(at, s_v.vote_match))
            snprintf(at, sizeof at, "%s", s_v.vote_match), last = s_v.vote_ms;
        else if (s_v.vote_ms + 1500 < last) {
            fprintf(stderr, "menu online: course vote %s: its end came nearer: %d ms left (it had %d)\n", s_v.vote_match,
                    s_v.vote_ms, last);
            last = s_v.vote_ms;
        } else
            last = s_v.vote_ms;
    }
    if (s_v.vote && s_v.drawn >= 0 && V.drawn_at < 0) {
        V.drawn_at = s_now;
        fprintf(stderr, "menu online: drawn option %d: course %d %s%s%s\n", s_v.drawn, s_v.opt[s_v.drawn].course,
                s_v.opt[s_v.drawn].venue, s_v.opt[s_v.drawn].venue[0] ? ": " : "", s_v.opt[s_v.drawn].track);
    }
    if (!s_v.choice)
        V.choice_match[0] = 0;
    else if (strcmp(V.choice_match, s_v.choice_match)) {
        snprintf(V.choice_match, sizeof V.choice_match, "%s", s_v.choice_match);
        V.pick = choice_index(s_v.choice_sent >= 0 ? s_v.choice_sent : s_v.choice_start);
        V.pick_c = V.pick < 0 ? 0 : V.pick, V.scroll = (float)V.pick_c;
        V.buzzed = 0;
        sheet_open();
        fprintf(stderr, "menu online: machine choice %s: course %d, %d machines, starts on %d%s, %d s\n", s_v.choice_match,
                s_v.choice_course, s_v.nmachine, s_v.choice_start, s_v.choice_sent >= 0 ? " (sent)" : "",
                (s_v.choice_ms + 500) / 1000);
    }
    if (V.resync) {                                   /* (back from the Garage: the machine it sent is the one shown) */
        V.resync = 0;
        const int i = s_v.choice && s_v.choice_sent >= 0 ? choice_index(s_v.choice_sent) : -1;
        if (i >= 0 && i != V.pick)
            V.pick = i, V.pick_c = i, fprintf(stderr, "menu online: machine choice: the hand on %d, sent from the Garage\n",
                                                s_v.choice_sent);
    }
    if (s_v.choice && s_v.choice_sent < 0 && s_v.choice_ms <= BUZZER_MS && !V.buzzed) {
        V.buzzed = 1;                                 /* the buzzer: what the choice stands on is what races */
        send_pick();
        fprintf(stderr, "menu online: machine choice: %d sent at the buzzer\n", picked());
    }
    {
        static int last = -2;
        if (s_v.choice_sent != last) {
            last = s_v.choice_sent;
            if (s_v.choice_sent >= 0)
                fprintf(stderr, "menu online: machine sent: %d\n", s_v.choice_sent);
        }
    }
    const int pn = vote_panel();
    if (pn != V.panel) {
        if (V.panel == PANEL_VOTE)
            title_art_venues_release();               /* the cards' pictures are ours only while the vote shows */
        V.panel = pn, V.panel_at = s_now;
    }
}

/* ---- the cards (the owner's pick, 2026-11-15: direction 1, the hand): every option a card held in a fanned hand at
 * the foot of the picture, each card its own plane of the view (menu.c menu_view_plane_local) so it turns in the
 * fan and over (X) in true 3D. Rows of five at most; Random course its own row under them. The draw lights the cards
 * as the launcher's pointer passes them, then the card drawn comes up to the middle as the rest drop and darken. The
 * machine choice is a hand of the machines (L R through it), the gathering's READY and CPU RACERS two small cards */
#define CARD_W 300.0f            /* a card's face, the hand plane's 1080ths */
#define CARD_H 450.0f
#define CARD_R 16.0f
#define FAN_STEP 8.6f            /* degrees between neighbours in a hand */
#define FAN_R 1650.0f            /* the hand's radius (its pivot under the picture) */
#define HAND_D 2.5f              /* the hand plane's depth (the lobby's planes') */
#define ROW_TOP 640.0f           /* the first row's middle, and the last's (it shows its top, the rest when focused) */
#define ROW_FOOT 1010.0f
#define PI_F 3.14159265f

static double s_cards_t;         /* the cards' clock (their easing) */
static float s_cards_k;          /* this frame's easing share */

/* a card's plane: at (x, y) of the hand plane (1080ths from the picture's top middle, y down), turned `rot` degrees
 * clockwise in the fan, scaled, turned `flip` degrees about its upright (its back at 180); its middle the origin */
static void card_load(float x, float y, float rot, float scale, float flip)
{
    mtx34 t, r, s, f, a, b, l;
    m34_translate(&t, x, -y, 0);
    m34_rot(&r, 'z', -rot);
    m34_scale(&s, scale, scale, scale);
    m34_rot(&f, 'y', flip);
    m34_mul(&a, &t, &r);
    m34_mul(&b, &a, &s);
    m34_mul(&l, &b, &f);
    const mui_plane p = {{0, 0, 0, 0}, 0, menu_view_plane_local(0, 0, 0, HAND_D, &l)};
    mui_plane_set(&p);
}

/* a round-cornered rectangle about the origin (a card's body, its ring) */
static void card_shape(float hw, float hh, float r, uint32_t c)
{
    mui_plane_rect(-hw + r, -hh, hw - r, hh, c);
    mui_plane_rect(-hw, -hh + r, -hw + r, hh - r, c);
    mui_plane_rect(hw - r, -hh + r, hw, hh - r, c);
    static const float from[4] = {180, 270, 90, 0};
    for (int k = 0; k < 4; k++) {
        const float cx = (k & 1) ? hw - r : -hw + r, cy = (k & 2) ? hh - r : -hh + r;
        for (int s = 0; s < 4; s++) {
            const float t0 = (from[k] + s * 22.5f) * PI_F / 180, t1 = (from[k] + (s + 1) * 22.5f) * PI_F / 180;
            const menu_gx_vert v[4] = {{cx, cy, 0, c, 0, 0}, {cx + r * cosf(t0), cy + r * sinf(t0), 0, c, 0, 0},
                                       {cx + r * cosf(t1), cy + r * sinf(t1), 0, c, 0, 0},
                                       {cx + r * cosf(t1), cy + r * sinf(t1), 0, c, 0, 0}};
            mui_plane_quad(v, 0);
        }
    }
}

static void caps(const char *s, char *o, size_t n)
{
    size_t i = 0;
    for (; s[i] && i < n - 1; i++)
        o[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    o[i] = 0;
}
/* a size that fits `s` in `w` (the size asked, or smaller) */
static float fit(int face, const char *s, float size, float w)
{
    const float t = mui_text_width(face, s, size);
    return t > w ? size * w / t : size;
}

/* a chip on a card's picture: a leaning plate with its word */
static float card_chip(float x, float y, const char *word, uint32_t plate, uint32_t ink, int right)
{
    const float w = mui_text_width(MENU_DISPLAY, word, 26) + 26;
    const float x0 = right ? x - w : x;
    plane_plate(x0, x0 + w, y, 38, plate);
    mui_plane_text(x0 + 13, y, MENU_DISPLAY, word, 26, ink);
    return w;
}
static void card_hit_id(int id)
{
    const float hw = CARD_W / 2 + 9, hh = CARD_H / 2 + 9;   /* (to the ring's outer edge, card_ring: one box focused or not) */
    const float q[4][3] = {{-hw, -hh, 0}, {hw, -hh, 0}, {hw, hh, 0}, {-hw, hh, 0}};
    menu_gx_hit_quad(id, q);
}
static void card_hit(int row)
{
    if (V.hit0 > 0)
        card_hit_id(V.hit0 + row);
}
/* the card's ring: the focus's green, the draw's white */
static void card_ring(uint32_t c)
{
    card_shape(CARD_W / 2 + 9, CARD_H / 2 + 9, CARD_R + 9, c);
}

/* a card's place in its row's fan; `lift` out of the hand along its turn */
static void fan_pose(float rowy, float c, int n, float lift, float *x, float *y, float *rot)
{
    const float a = (c - (n - 1) / 2.0f) * FAN_STEP, rad = a * PI_F / 180;
    *x = (FAN_R + lift) * sinf(rad);
    *y = rowy + FAN_R - (FAN_R + lift) * cosf(rad);
    *rot = a;
}

static void ease_to(float *v, float to) { *v += (to - *v) * s_cards_k; }

/* a machine's stats as the game's machine select shows them (body, boost, grip; its weight), asked once a machine */
static int machine_stats(int m, garage_stats *out)
{
    static struct { int tried, ok; garage_stats st; } c[MO_MACHINES];
    if (m < 0 || m >= MO_MACHINES || !garage_ready())
        return 0;
    if (!c[m].tried) {
        garage_build b;
        memset(&b, 0, sizeof b);
        b.machine = m;
        c[m].ok = garage_stats_of(&b, &c[m].st) == 0;
        c[m].tried = 1;
    }
    if (c[m].ok)
        *out = c[m].st;
    return c[m].ok;
}
/* a machine's card: its stats' three letters in the window (BODY BOOST GRIP), GARAGE on the Garage's own, its name,
 * pilot and weight; READY in gold once it is the one sent */
static void machine_face(int m, int garage, int sent, float a)
{
    const float hw = CARD_W / 2, hh = CARD_H / 2, px0 = -hw + 12, px1 = hw - 12, py1 = hh - 12, py0 = 0;
    const uint32_t white = alpha(TC(MENU_WHITE), a);
    card_shape(hw, hh, CARD_R, alpha(TC(MENU_BLACK), a));
    mui_plane_rect(px0, py0, px1, py1, alpha(WELL, a));
    char name[64] = "", pilot[64] = "";
    if (garage_ready()) {
        garage_machine_name(m, name, sizeof name);
        garage_pilot_name(m, pilot, sizeof pilot);
    }
    if (!name[0])
        snprintf(name, sizeof name, "Machine %d", m);
    const int custom = garage && s_v.choice_custom;
    garage_stats st;
    if (!custom && machine_stats(m, &st)) {
        static const char *const words[3] = {"BODY", "BOOST", "GRIP"};
        for (int k = 0; k < 3; k++) {
            const float cx = px0 + (px1 - px0) * (k + 0.5f) / 3;
            mui_plane_text(cx - mui_text_width(MENU_DISPLAY, st.letter_text[k], 96) / 2, 128, MENU_DISPLAY,
                           st.letter_text[k], 96, white);
            mui_plane_text(cx - mui_text_width(MENU_UI, words[k], 22) / 2, 48, MENU_UI, words[k], 22, white);
        }
    } else {
        const char *w = custom ? "CUSTOM" : "?";
        mui_plane_text(-mui_text_width(MENU_DISPLAY, w, 60) / 2, 106, MENU_DISPLAY, w, 60, white);
    }
    if (garage)
        card_chip(px0 + 10, py1 - 28, "GARAGE", white, alpha(TC(MENU_BLACK), a), 0);
    char cn[64];
    caps(name, cn, sizeof cn);
    mui_plane_text(-hw + 18, -40, MENU_DISPLAY, cn, fit(MENU_DISPLAY, cn, 42, CARD_W - 36), white);
    const char *who = custom ? "Custom" : pilot;
    if (who[0])
        mui_plane_text(-hw + 20, -82, MENU_UI, who, fit(MENU_UI, who, 30, CARD_W - 40), white);
    if (!custom && machine_stats(m, &st) && st.weight > 0) {
        char kg[24];
        snprintf(kg, sizeof kg, "%d kg", st.weight);
        mui_plane_text(-hw + 20, -122, MENU_UI, kg, 26, white);
    }
    if (sent)
        card_chip(-hw + 18, -hh + 40, "READY", alpha(GOLD, a), alpha(TC(MENU_BLACK), a), 0);
}
/* the machine choice as a hand of the machines the race takes, the one it stands on lifted out in the middle; L R (or
 * the pointer on a neighbour) passes the hand along */
static void draw_machine_hand(float appear)
{
    const int n = s_v.nmachine;
    if (n <= 0)
        return;
    const int wrap = n >= 6;
    ease_to(&V.scroll, (float)V.pick_c);
    const int c0 = (int)floorf(V.scroll + 0.5f);
    int js[7], nj = 0;
    for (int d = -3; d <= 3; d++)                      /* the far cards first, the middle one last */
        js[nj++] = c0 + d;
    for (int i = 1; i < nj; i++)
        for (int j = i; j > 0 && fabsf(js[j - 1] - V.scroll) < fabsf(js[j] - V.scroll); j--) {
            const int t = js[j];
            js[j] = js[j - 1], js[j - 1] = t;
        }
    const int focused = !ms_typing();
    for (int k = 0; k < nj; k++) {
        const int j = js[k];
        if (!wrap && (j < 0 || j >= n))
            continue;
        const int idx = ((j % n) + n) % n, m = s_v.machine[idx];
        const float d = (float)j - V.scroll, ad = fabsf(d);
        if (ad > 2.7f)
            continue;
        const float near = ad < 1 ? 1 - ad : 0;
        float x, y, rot;
        fan_pose(700, d + 2, 5, near * 80, &x, &y, &rot);
        const float deal = ease((float)(s_now - V.panel_at) * 2.5f - (float)(nj - k) * 0.06f);
        const float a = appear * deal * (ad > 2.2f ? (2.7f - ad) / 0.5f : 1);
        card_load(x, y + (1 - deal) * 420, rot, 1 + 0.08f * near, 0);
        if (ad < 0.5f && focused)
            card_ring(alpha(TC(MENU_ACCENT), a));
        machine_face(m, m == s_v.choice_start, s_v.choice_sent >= 0 && s_v.choice_sent == m, a);
        if (j == c0)
            card_hit(HIT_PICK);
        else if (j == c0 - 1)
            card_hit(HIT_PREV);
        else if (j == c0 + 1)
            card_hit(HIT_NEXT);
    }
}

/* the gathering's small cards at the picture's foot on the right: READY (the start vote: the launcher's count of the
 * lobby's minimum) and CPU RACERS while the lobby votes on CPUs (the launcher's "n of m"); in a custom lobby ALL RULES
 * (the launcher's All rules / Hide rules: every rule in the roster's place) and, for the host while the lobby waits, EDIT
 * RULES and START RACE (the custom bar's). A card played (yes, open) is white with black words; START RACE is the green
 * one primary; Right from the roster gives them the focus */
enum { TG_READY = 1, TG_CPU, TG_RULES, TG_EDIT, TG_START };

/* the lobby's cards (menu.c draws them over the page C): the machines' hand of a mode that sets the machines */
void mo_draw_cards(float appear)
{
    const double dt = s_cards_t > 0 ? s_now - s_cards_t : 0;
    s_cards_t = s_now;
    s_cards_k = 1 - expf(-(float)(dt < 0 ? 0 : dt > 0.1 ? 0.1 : dt) * 12);
    if (appear < 0.002f || !s_v.in_lobby)
        return;
    if (vote_panel() == PANEL_CHOICE && s_v.mode_sets)
        draw_machine_hand(appear);                    /* (a mode that sets the machines: the hand shows them) */
    const mui_plane none = {{0, 0, 0, 0}, 0, 0};
    mui_plane_set(&none);
}

/* the page's buttons on the machine choice (mo_lobby_update): MO_STAY, MO_GARAGE; -1 not taken */
static int votes_update(uint32_t pressed)
{
    const int pn = vote_panel();
    if (pn == PANEL_CHOICE && !s_v.mode_sets) {
        if (!s_sheet.open)
            sheet_open();
        if (s_sheet_away) {
            if (pressed & MENU_BTN_OK)
                s_sheet_away = 0;
            else if (pressed & MENU_BTN_START)
                send_pick();
            return MO_STAY;
        }
        const int r = mpick_sheet_update(&s_sheet, s_now, pressed);
        if (r == MPICK_SHEET_CLOSED)
            s_sheet_away = 1;
        else if (r == MPICK_SHEET_EXTRA)
            return MO_GARAGE;                         /* the C-stick, or a click on GARAGE */
        else if (r == MPICK_SHEET_LOOK) {
            /* X, Y or a dot: the focused machine's colour changed (kept already: menu_mpick.h "the machines' looks").
             * On the machine already sent, the choice goes again with the colour, at once */
            const garage_build *f = mpick_focus(&s_sheet.p, NULL);
            garage_build e;
            garage_get(&e);
            if (f && !f->custom && !e.custom && e.machine == f->machine && s_v.choice_sent == f->machine)
                mo_racer_changed();
        } else if (r == MPICK_SHEET_PICKED) {
            const garage_build *f = mpick_focus(&s_sheet.p, NULL);
            if (f) {
                /* the Garage's build (a custom, or a stock machine in the colour it has: X and Y on the sheet): kept,
                 * and sent as the racer, so the others see that colour; then READY: the machine chosen is the one raced */
                mpick_use(f, NULL);
                garage_keep_edit();
                V.pick = choice_index(f->custom ? f->pilot : f->machine), V.pick_c = V.pick < 0 ? 0 : V.pick;
                mo_racer_changed();
                send_pick();
            }
            garage_build e;
            garage_get(&e);
            mpick_chosen(&s_sheet.p, f && !f->custom ? f : &e);
        } else if ((pressed & MENU_BTN_START) && s_v.choice_sent < 0)
            send_pick();
        return MO_STAY;
    }
    if (pn == PANEL_CHOICE) {
        if ((pressed & (MENU_BTN_LEFT | MENU_BTN_RIGHT | MENU_BTN_L | MENU_BTN_R)) && s_v.nmachine > 1 && !s_v.mode_sets) {
            const int d = (pressed & (MENU_BTN_RIGHT | MENU_BTN_R)) ? 1 : -1, n = s_v.nmachine;
            if (n >= 6 || (V.pick_c + d >= 0 && V.pick_c + d < n))
                V.pick_c += d;                        /* (a short hand stops at its ends; a long one goes round) */
            V.pick = ((V.pick_c % n) + n) % n;
            if (s_v.choice_sent >= 0)
                send_pick();                          /* once ready, every pick is sent at once (the launcher's) */
        } else if (pressed & (MENU_BTN_START | MENU_BTN_OK))
            send_pick();                              /* READY: the machine shown is the one raced */
        return MO_STAY;                               /* (Y the Garage, B held to leave: taken before) */
    }
    return -1;
}

/* the machine choice's sheet under the pointer (menu.c: its items 0x5000.. + MPICK_SHEET_HITS, as Practice's and Solo
 * RACE's sheets): shown now; the item under the pointer has a focus (apply: takes it); a click, taken by the sheet's
 * next update as the pad's press */
int mo_sheet_now(void) { return vote_panel() == PANEL_CHOICE && !s_v.mode_sets && sheet_shown(); }
int mo_sheet_uses_z(void) { return mo_sheet_now() && s_sheet.all; }
int mo_sheet_item(int id) { return mo_sheet_now() && id >= 0x5000 && id < 0x5000 + MPICK_SHEET_HITS; }
int mo_sheet_hover(int id, int apply) { return mo_sheet_now() && mpick_sheet_hover(&s_sheet, id, apply, s_now); }
void mo_sheet_click(int id, uint32_t button)
{
    if (mo_sheet_now())
        mpick_sheet_click(&s_sheet, id, button, s_now);
}

/* the pointer over the lobby's page (menu.c menu_pointer_at, menu_click): 1 when `row` is a region shown now */
int mo_lobby_pointer(int row)
{
    return vote_panel() == PANEL_CHOICE && (row == HIT_PICK || row == HIT_PREV || row == HIT_NEXT);   /* (the page C's
                                                                                * regions: mo_lobby_extra) */
}
/* the pointer moved onto a region (menu.h menu_hover): it takes the focus; the plate only (never the camera) */
void mo_lobby_hover(int row)
{
    if (ml_owns(row))
        ml_hover(row);
}
int mo_lobby_extra(int id)
{
    return vote_panel() != PANEL_CHOICE && ml_owns(id);
}
/* a click on a region: MO_STAY or MO_GARAGE */
int mo_lobby_click(int row)
{
    if (ml_owns(row)) {
        ml_click(row);
        return MO_STAY;
    }
    if (!mo_lobby_pointer(row))
        return MO_STAY;
    return row == HIT_PREV ? votes_update(MENU_BTN_LEFT) : row == HIT_NEXT ? votes_update(MENU_BTN_RIGHT)
         : votes_update(MENU_BTN_OK);
}
void mo_lobby_hits(int id0) { V.hit0 = id0; }

/* the page's hints now: A Vote on the vote, A Ready and L R Machine at the machine choice, else the lobby's */
int mo_lobby_hints(const char *const **pairs)
{
    static const char *const h_choice[] = {"A", "Ready", "L R", "Machine"};
    static const char *const h_sheet[] = {"A", "Choose", "Z", "All 41", "L R", "Shelf", "B", "Leave"};
    static const char *const h_away[] = {"A", "Machine", "START", "Ready", "B", "Leave"};
    if (!mcl_edit_shown() && vote_panel() != PANEL_CHOICE)
        return ml_hints(pairs);                        /* (the page C's) */
    if (mcl_edit_shown())
        return 0;                                      /* (Edit rules over the page: its own) */
    if (!s_v.mode_sets) {
        *pairs = sheet_shown() ? h_sheet : h_away;
        return sheet_shown() ? 4 : 3;
    }
    *pairs = h_choice;
    return 2;                                          /* (Social adds its own: menu_social.c) */
}


/* ==== the hints row (flat, bottom right): the pad's buttons and their acts ==== */
static int leave_hint(unsigned action, const char *word) { return action == MENU_BTN_BACK && !strcmp(word, "Leave"); }
static float leave_ring_r(float cap) { return fminf(26.5f, fmaxf(menu_button_glyph_width(MENU_BTN_BACK, cap), cap * 1.3f) * 0.5f + 8); }
static void hint(float *x, float y, unsigned action, const char *word, float a)
{
    const float sz = 32, cap = menu_label_cap(MENU_UI, sz);   /* (the button's glyph for the device last touched: menu_glyph.h) */
    /* B held to leave: the accent's plate fills the hint from the left as it is held, its word black once past half
     * (the old page's B LEAVE plate, mo_draw_cards) */
    if (leave_hint(action, word)) {   /* a hold: a ring round the key, lit from the first press, filling as it is held */
        const float gw = menu_button_glyph_width(action, cap), r = leave_ring_r(cap), pad = r + 4 - gw / 2;
        const float hold = s_leave.amount;
        *x += pad > 0 ? pad : 0;
        ml_ring(*x + gw / 2, y, r, 4.5f, 0, 1, alpha(hold > 0.001f ? TC(MENU_WHITE) : ML_OUTLINE, a));
        ml_ring(*x + gw / 2, y, r, 4.5f, 0, hold, alpha(TC(MENU_ACCENT), a));
        *x += menu_button_glyph(action, *x, y, cap, a) + (pad > 0 ? pad : 0) + menu_button_glyph_gap(cap);
    } else
        *x += menu_button_glyph(action, *x, y, cap, a) + menu_button_glyph_gap(cap);
    mui_text(*x, y, MENU_UI, word, sz, alpha(TC(MENU_WHITE), a));
    *x += mui_text_width(MENU_UI, word, sz) + 34;
}
/* the row's pointer: a one-button hint is HIT_HINT + its slot, a click its button pressed (menu.c menu_click); the
 * hold (Leave) the pointer held on it as the button held (mo_hint_held); two buttons (L R, Rows) take none */
#define HIT_HINT 0x9760          /* + a slot (README.md "Pointer item ranges") */
static uint32_t s_hint_btn[10];
static int s_hint_hold = -1, s_hint_hover = -1;   /* the hold's slot; the slot hovered while the menu is off (the watch) */
int mo_hint_owns(int id) { return id >= HIT_HINT && id < HIT_HINT + 10 && s_hint_btn[id - HIT_HINT]; }
uint32_t mo_hint_click(int id) { return mo_hint_owns(id) && id - HIT_HINT != s_hint_hold ? s_hint_btn[id - HIT_HINT] : 0; }
void mo_hint_hover(int id) { s_hint_hover = mo_hint_owns(id) ? id - HIT_HINT : -1; }
/* the row by actions (MENU_BTN_*), its right end at `right`; returns its left end */
float mo_hint_row(const unsigned *acts_in, const char *const *words_in, int n_in, float right, float y, float a)
{
    /* (a chat style's pointer, menu.h menu_hint_glyph: a key that no longer acts shows the click where the hint takes
     * one, and a hint that takes no click (two buttons: L R, Rows) is not drawn) */
    unsigned acts[10];
    const char *words[10];
    int n = 0;
    for (int i = 0; i < n_in && n < 10; i++) {
        const int one = !(acts_in[i] & (acts_in[i] - 1));
        if (menu_hint_glyph(acts_in[i]) == MENU_GLYPH_CLICK && !one)
            continue;
        acts[n] = acts_in[i], words[n++] = words_in[i];
    }
    s_hint_hold = -1;
    float w = 0;
    for (int i = 0; i < n; i++)
        w += menu_button_glyph_width(menu_hint_glyph(acts[i]), menu_label_cap(MENU_UI, 32)) + menu_button_glyph_gap(menu_label_cap(MENU_UI, 32)) +
             mui_text_width(MENU_UI, words[i], 32) + 34 +
             (leave_hint(acts[i], words[i])
                  ? 2 * fmaxf(0, leave_ring_r(menu_label_cap(MENU_UI, 32)) + 4 - menu_button_glyph_width(acts[i], menu_label_cap(MENU_UI, 32)) / 2)
                  : 0);
    float x = right - w + 34;
    const float left = x - 14;
    /* a true black band under the row, so the white keys and words read over a bright course as over a dark one */
    mui_rrect(x - 14, y - 30, right + 14, y + 30, 30, alpha(0x000000E6u, a));
    mt_push("hints", MT_LIST, NULL, 0, 0);   /* (the driver's tree: the open page's hints, each by its button) */
    for (int i = 0; i < n; i++) {
        const float hx = x;
        hint(&x, y, menu_hint_glyph(acts[i]), words[i], a);
        const uint32_t b = i < 10 && !(acts[i] & (acts[i] - 1)) ? acts[i] : 0;   /* (one button) */
        if (i < 10)
            s_hint_btn[i] = b, s_hint_hold = leave_hint(acts[i], words[i]) ? i : s_hint_hold;
        if (b)
            mui_hit(HIT_HINT + i, hx - 6, y - 30, x - 28, y + 30);
        if (b && i == s_hint_hover)   /* (the menu off: the tone of the replay bar's hints; on, menu.c draw_tone's) */
            mui_rrect(hx - 6, y - 30, x - 28, y + 30, 6, alpha(0xFFFFFF3Cu, a));
        mt_node(menu_hint_key(acts[i]), MT_BUTTON, words[i], b ? HIT_HINT + i : 0, MT_IF(leave_hint(acts[i], words[i]) && s_leave.amount > 0.001f, MT_BUSY), menu_glyph_said(menu_hint_glyph(acts[i])));   /* (its value: the key drawn) */
        mui_tree_rect(hx, y - 30, x - 34, y + 30);
    }
    mt_pop();
    return left;
}
/* ==== the pointer (menu.c each frame, EFB pixels): Social takes it (mo_pointer_take) ==== */
static struct { float x, y, wheel, wheel_page; int valid, held, was; } s_ptr;
void mo_pointer(float x, float y, int valid, int held, float wheel)
{
    s_ptr.x = x, s_ptr.y = y, s_ptr.valid = valid, s_ptr.held = held, s_ptr.wheel += wheel, s_ptr.wheel_page += wheel;
}
/* the hold's button while the pointer's left button is held on its hint (its hold fills as the pad's: mo_leave_hold) */
uint32_t mo_hint_held(void)
{
    return s_hint_hold >= 0 && s_ptr.valid && (s_ptr.held & 1) && menu_gx_hit(s_ptr.x, s_ptr.y, NULL, NULL) == HIT_HINT + s_hint_hold
               ? s_hint_btn[s_hint_hold] : 0;
}

/* ==== Social's share (menu_social.h) ==== */
/* ==== the lobby strip in the Garage (README.md "The lobby strip in the Garage"; the owner: "When the player goes into
 * the garage from a lobby, there is no information there about how the lobby is going") ====
 * A small black tile at the top right, under the machine's name: the lobby (QUICK PLAY 2) and its players (3/6), what
 * it is doing with its clock in the lobby's own labels, the column's: the record's (menu_lobby_words.h; Gathering n/m, Next race
 * 0:40, Course vote 0:12, the course drawn, Machines 0:25, Racing LAP 1/3; the owner 2026-11-29: labels, not sentences),
 * and in amber from LW_NEAR_MS before the machine choice ends: MACHINES, and the Garage's own clock (Garage 0:04). At STRIP_CLOSE_MS (before the buzzer, BUZZER_MS) the Garage closes by itself (menu.c, mo_strip_close) and
 * sends its build as the machine choice; a race that starts sooner (every racer chose) closes it at once. */
#define STRIP_CLOSE_MS 5000
static int me_racing(void)
{
    for (int i = 0; i < s_v.nplayer; i++)
        if (s_v.player[i].me && s_v.player[i].racing)
            return 1;
    return 0;
}
/* the lobby's match has started with the player in it (its race takes the program: app_direct.c online_ask) */
/* (not the race the player left while they raced it: their row still says racing, but no game of theirs runs it, and
 * REJOIN is offered; nor the race this game ran and is done with, finished or out while others race on (render1-vk169,
 * flow-map.md finding 7: B held did nothing and X was not offered until the lobby formed again): the page, the drive and
 * the Garage are theirs meanwhile) */
int mo_strip_race_started(void)
{
    return s_have && s_v.in_lobby && s_v.stage == MO_RACING && me_racing() && !s_v.can_rejoin && !s_v.race_done;
}
int mo_strip_close(void)
{
    if (!s_have || !s_v.in_lobby)
        return 0;
    return (s_v.choice && s_v.choice_ms <= STRIP_CLOSE_MS) || mo_strip_race_started();
}
/* the lobby's members (the view lists a racer who races the next race too twice, and the race's CPUs without an id) */
static int strip_members(void)
{
    int n = 0;
    for (int i = 0; i < s_v.nplayer; i++) {
        int seen = !s_v.player[i].id[0];
        for (int j = 0; j < i && !seen; j++)
            seen = !strcmp(s_v.player[j].id, s_v.player[i].id);
        n += !seen;
    }
    return n;
}
typedef struct strip_words {
    char name[112], count[16];
    char phase[48], right[32];   /* what the lobby is doing, and its clock (or its count) at the right */
    int right_clock;             /* the right is a clock (the display face), else words */
    char course[112];            /* the course drawn, or the race's ("" none known) */
    int warn;                    /* 1 the race is near (amber), 2 it has started */
    char closes[48];             /* when the Garage closes ("" not said) */
    char badge[24];              /* the drawn card's mode flag ("" the normal mode, or none drawn) */
} strip_words;
static void strip_words_now(strip_words *w)
{
    memset(w, 0, sizeof *w);
    if (custom_lobby())
        caps(s_v.custom_name, w->name, sizeof w->name);   /* (the display face has capitals only) */
    else if (s_v.lobby_number > 0)
        snprintf(w->name, sizeof w->name, "QUICK PLAY %d", s_v.lobby_number);
    else
        snprintf(w->name, sizeof w->name, "QUICK PLAY");
    if (s_v.capacity > 0)
        snprintf(w->count, sizeof w->count, "%d/%d", strip_members(), s_v.capacity);
    /* the record (menu_lobby_words.h lw_own): the player's next with its clock; the lobby's race with its lap while it
     * runs without them; the course drawn or raced, the drawn card's flag */
    lw_record r;
    lw_own(&s_v, vote_panel(), &r);
    snprintf(w->course, sizeof w->course, "%s", r.course);
    snprintf(w->badge, sizeof w->badge, "%s", r.flag);
    const lw_line *l = r.now.term == LW_RACING && !r.theirs ? &r.now : &r.you;
    w->right_clock = 1;
    if (l->term == LW_RACE_STARTING) {
        w->warn = 2;
        snprintf(w->phase, sizeof w->phase, "%s", l->caps);
    } else if (l == &r.now) {
        snprintf(w->phase, sizeof w->phase, "%s", l->word);
        snprintf(w->right, sizeof w->right, "%s", r.lap);
    } else {
        snprintf(w->phase, sizeof w->phase, "%s", r.soon ? l->caps : l->word);
        w->warn = r.soon;
        if (l->clock[0])
            snprintf(w->right, sizeof w->right, "%s", l->clock);
        else if (l->term == LW_GATHERING && l->count[0])
            w->right_clock = 0, snprintf(w->right, sizeof w->right, "%s", l->count);
    }
    if (r.soon) {   /* the Garage's own clock: it closes STRIP_CLOSE_MS before the choice ends */
        char c[16];
        lw_clock(s_v.choice_ms > STRIP_CLOSE_MS ? s_v.choice_ms - STRIP_CLOSE_MS : 0, c, sizeof c);
        snprintf(w->closes, sizeof w->closes, "Garage %s", c);
    }
}

/* The live picture on the drive's strip (render1-vk137; the owner, 2026-11-29, on "what if somebody wanted to spectate the
 * race while they are practicing?": a small live picture of the lobby's race on the strip; START then SPECTATE stays the
 * whole view). The Quick Play page's live lobby view (menu.c menu_hero_frame_lean, app_views.c: one view, the same
 * catch-up from frame 0, unseen, and the same rules for when it shows), asked while the lobby's race runs without the
 * player (the view's can_watch: running, not over, not theirs, the server's spectators on) and laid once it is ready, in
 * the menus' slanted card (the course tiles' lean, menu_coursepick.h cpk_lean_quad) on the strip's black: beside it at
 * its right while the strip is at the top's middle, under it while a sheet has moved the strip aside (drive 2 / 3). No
 * word: the strip says Racing and the course, the picture its leader and laps. It comes in out of the strip over
 * LIVE_IN_S once ready and goes back the same way (its last kept picture) when the race ends or the strip goes. Its height
 * the strip's own (202 of 1080 while driving), the whole 16:9 picture in the slanted card's box; in the menu's picture
 * pass only (no shape in the words' backing mask) */
#define LIVE_IN_S 0.32
#define LIVE_GAP 12.0f
#define LIVE_RIM 5.0f
static void strip_live(double now, float a, float aspect, uint32_t picture_width, int drive, float sx0, float sy0, float sx1,
                       float sy1, float *bx0, float *by0, float *bx1, float *by1)
{
    static double was = -1;
    static float in;              /* 0..1: the picture's way in (eased), the clock's own */
    static int said = -1;
    if (menu_gx_mask_pass)
        return;   /* (the words' backing mask: no shape there, and the clock once a frame) */
    if (was < 0 || now < was || now - was > 0.25)
        in = 0;   /* (not drawn a while: the strip was away; its picture comes in anew once ready) */
    const double dt = was < 0 || now < was ? 0 : now - was > 0.1 ? 0.1 : now - was;
    was = now;
    const int want = s_have && s_v.in_lobby && s_v.can_watch && s_v.lobby_id[0] && !s_v.watch_race;
    const float h = sy1 - sy0, lean = h * MT.plate_lean, bw = h * (aspect > 0.5f ? aspect : 16.0f / 9.0f), w = bw - lean;
    const int beside = drive == 1;
    float px = beside ? sx1 + LIVE_GAP : sx0, py = beside ? sy0 : sy1 + LIVE_GAP;
    const float e = ease(in);
    if (beside)
        px -= 24 * (1 - e);
    else
        py -= 24 * (1 - e);
    m2_frame(aspect, picture_width);
    const uint32_t X0 = (uint32_t)(m2_x_efb(px) + 0.5f), Y0 = (uint32_t)(m2_y_efb(py) + 0.5f);
    const uint32_t W = (uint32_t)(m2_x_efb(px + w) + 0.5f) - X0, H = (uint32_t)(m2_y_efb(py + h) + 0.5f) - Y0;
    const uint32_t L = (uint32_t)(m2_x_efb(px + bw) + 0.5f) - X0 - W;
    const float k = a * e;
    if (k > 0.002f) {   /* (its ground: the strip's black, a rim round the card; the picture; its slanted edges softened) */
        cpk_lean_quad(px - LIVE_RIM, py - LIVE_RIM, py + h + LIVE_RIM, w + 2 * LIVE_RIM, alpha(0x000000D9u, k));
    }
    const int ready = menu_hero_frame_lean(want ? s_v.lobby_id : NULL, X0, Y0, W, H, L, k);
    if (k > 0.002f) {
        const uint32_t rim = alpha(0x000000D9u, k);
        m2_line(px + lean, py, px, py + h, 3, rim);
        m2_line(px + bw, py, px + w, py + h, 3, rim);
        *bx0 = px, *by0 = py, *bx1 = px + bw, *by1 = py + h;
    }
    const int up = want && ready;
    in = up ? (float)fmin(1.0, in + dt / LIVE_IN_S) : (float)fmax(0.0, in - dt / LIVE_IN_S);
    if (up != said && (said >= 0 || up)) {
        fprintf(stderr, "menu online: the drive's strip: the live picture of the lobby's race %s (lobby %s, %u x %u + %u px lean, %s)\n",
                up ? "comes in" : "goes", s_v.lobby_id, W, H, L, beside ? "beside the strip" : "under the strip");
        said = up;
    }
    mui_frame(aspect, picture_width);   /* (the strip's frame again for what follows) */
}

/* menu.c, over the Garage's stations while the player is in a lobby (flat, fixed to the view); `appear` the Garage's.
 * `drive`: the slim strip over the lobby's drive (menu.c "Driving in the lobby"): the same words, the drawn card's mode
 * flag beside the course, no Garage line, and the way back to the column (START Lobby) on its last row */
void mo_draw_strip(double now, float appear, float aspect, uint32_t picture_width, int drive)
{
    static int warn_was;
    static double warn_at = -1e9;
    if (!s_have || !s_v.in_lobby) {
        warn_was = 0;
        return;
    }
    strip_words w;
    strip_words_now(&w);
    if (drive)
        w.closes[0] = 0;                                 /* (the Garage's own line) */
    else
        w.badge[0] = 0;
    if (w.warn != warn_was)
        warn_at = w.warn > warn_was ? now : -1e9, warn_was = w.warn;
    {   /* (the tests' log line: what it says, each time its words other than the clocks change) */
        static char last[256];
        char t[256];
        snprintf(t, sizeof t, "%s%s %s | %s%s%s | %s%s%s", drive ? "(the drive's) " : "", w.name, w.count, w.phase,
                 w.right_clock ? "" : " ", w.right_clock ? "" : w.right, w.course[0] ? w.course : "-", w.badge[0] ? " | " : "", w.badge);
        if (strcmp(t, last))
            snprintf(last, sizeof last, "%s", t), fprintf(stderr, "menu online: lobby strip: %s\n", t);
    }
    if (appear <= 0.002f)
        return;
    const float W = mui_frame(aspect, picture_width);
    /* its place (the owner, 2026-11-20: "moved to the top of the screen where there's all that empty space"): the top
     * band's middle on the top plates' line (menu_told.c TOP, 24), clear right of Now playing's box (mnp_box, left of
     * the middle), coming down 16 as the Garage comes in; under it the machine's name and the stations stay clear */
    const float a = ease(appear), pad = 18;
    float y0 = 24 - 16 * (1 - a);
    const float nsz = 34, sz = 28, csz = 32;              /* (the Garage's: no text under 28/1080) */
    const int warn = w.warn != 0;
    const int pface = warn ? MENU_DISPLAY : MENU_UI;
    /* the widths: the widest row and the pad, 420 at least, 620 at most (a long course name is fitted) */
    float need = mui_text_width(MENU_DISPLAY, w.name, nsz) + 24 + mui_text_width(MENU_UI, w.count, sz);
    const float rw = w.right[0] ? mui_text_width(w.right_clock ? MENU_DISPLAY : MENU_UI, w.right, w.right_clock ? csz : sz) : 0;
    const float pw = mui_text_width(pface, w.phase, warn ? csz : sz) + (rw > 0 ? 24 + rw : 0) + (warn ? 24 : 0);
    need = need > pw ? need : pw;
    const float bw = w.badge[0] ? mui_text_width(MENU_UI, w.badge, 24) + 14 + 16 : 0;   /* (the flag's chip, after the course) */
    const float cw = w.course[0] ? mui_text_width(MENU_UI, w.course, sz) + bw : 0, kw = mui_text_width(MENU_UI, w.closes, sz);
    need = need > cw ? need : cw;
    need = need > kw ? need : kw;
    const float sw = need + 2 * pad < 420 ? 420 : need + 2 * pad > 620 ? 620 : need + 2 * pad;
    float nx0, ny0, nx1, ny1;
    mnp_box(W, &nx0, &ny0, &nx1, &ny1);
    /* (the drive's strip beside a sheet over the drive: left of the vote's cards, under Now playing (drive 2); right of
     * the machine choice's picker (drive 3)) */
    const float x0 = drive == 2 ? nx0 : drive == 3 ? W - 36 - sw : fmaxf(W / 2 - sw / 2, nx1 + 24), x1 = x0 + sw;
    if (drive == 2)
        y0 += ny1 - 24 + 16;
    const float row1 = y0 + pad + 18, row2 = row1 + 50, row3 = row2 + 46, row4 = row3 + (w.course[0] ? 42 : 0);
    const float y1 = (w.closes[0] || drive ? row4 : w.course[0] ? row3 : row2) + 28;
    mui_rrect(x0, y0, x1, y1, 9, alpha(0x000000D9u, a));   /* (Social's feed tile: black, corners 9) */
    mui_text(x0 + pad, row1, MENU_DISPLAY, w.name, nsz, alpha(TC(MENU_WHITE), a));
    mui_text_align(x1 - pad, row1, MENU_UI, w.count, sz, 1, alpha(TC(MENU_WHITE), a));
    if (warn) {                                          /* (amber warns: the band comes in over 0.2 s) */
        const float ba = a * ease((float)((now - warn_at) / 0.2));
        mui_rrect(x0 + 8, row2 - 22, x1 - 8, row2 + 22, 6, alpha(SPICY, ba));
        const uint32_t ink = alpha(TC(MENU_BLACK), a);
        mui_text(x0 + pad, row2, MENU_DISPLAY, w.phase, csz, ba > 0.5f ? ink : alpha(SPICY, a));
        if (w.right[0])
            mui_text_align(x1 - pad, row2, MENU_DISPLAY, w.right, csz, 1, ba > 0.5f ? ink : alpha(SPICY, a));
    } else {
        mui_text(x0 + pad, row2, MENU_UI, w.phase, sz, alpha(TC(MENU_DIM), a));
        if (w.right[0])
            mui_text_align(x1 - pad, row2, w.right_clock ? MENU_DISPLAY : MENU_UI, w.right, w.right_clock ? csz : sz, 1,
                           alpha(TC(MENU_WHITE), a));
    }
    if (w.course[0]) {
        const float fit = cw > sw - 2 * pad ? (sw - 2 * pad) / cw : 1;
        mui_text(x0 + pad, row3, MENU_UI, w.course, sz * fit, alpha(TC(MENU_WHITE), a));
        if (w.badge[0])                                  /* the mode's flag, the vote card's chip */
            ml_chip(x0 + pad + (cw - bw) * fit + 16, row3 - 15, 30, w.badge, 24, SPICY, TC(MENU_BLACK), a);
    }
    if (w.closes[0])
        mui_text(x0 + pad, row4, MENU_UI, w.closes, sz, alpha(TC(MENU_WHITE), a));
    /* (the way back to the column, START Lobby: the drive's own hint row's, every drive's one owner: menu_pause.c
     * mpz_draw_drive; render1-vk173) */
    float lx0 = 0, ly0 = 0, lx1 = 0, ly1 = 0;   /* (the live picture's box, for the tree: none while 0) */
    if (drive)
        strip_live(now, a, aspect, picture_width, drive, x0, y0, x1, y1, &lx0, &ly0, &lx1, &ly1);
    {   /* (the driver's tree: the strip's words, as drawn) */
        mt_push(drive ? "lobby_strip" : "garage_lobby_strip", MT_PANEL, w.name, 0, 0);
        mui_tree_rect(x0, y0, x1, y1);
        mt_node("phase", MT_TEXT, w.phase, 0, 0, w.right[0] ? w.right : NULL);
        if (w.course[0])
            mt_node("course", MT_TEXT, w.course, 0, 0, w.badge[0] ? w.badge : NULL);
        if (lx1 > lx0) {                                 /* (the live picture of the lobby's race, while laid) */
            mt_node("live", MT_IMAGE, NULL, 0, 0, NULL);
            mui_tree_rect(lx0, ly0, lx1, ly1);
        }
        mt_pop();
    }
}

const menu_online_view *mo_view(void) { return s_have ? &s_v : NULL; }
int mo_log_count(void) { take_chat(); return s_log_n; }
const mo_log_line *mo_log_line_at(int i) { return i >= 0 && i < s_log_n ? log_at(i) : NULL; }
uint32_t mo_log_added(void) { take_chat(); return s_added; }
menu_gx_image mo_emblem_image(uint32_t key) { return key ? emblem_image(key) : 0; }
void mo_act(int what, const char *arg) { act(what, arg); }
/* the pointer this update (1080ths): 1 on a fresh press of its left button; `valid` 0 off the picture; the wheel's
 * turns since the last */
int mo_pointer_take(float *x, float *y, int *valid, float *wheel, int *released, int *right)
{
    const int press = s_ptr.valid && (s_ptr.held & 1) && !(s_ptr.was & 1);
    *released = !(s_ptr.held & 1) && (s_ptr.was & 1);
    *right = s_ptr.valid && (s_ptr.held & 2) && !(s_ptr.was & 2);
    *x = mui_from_efb_x(s_ptr.x), *y = mui_from_efb_y(s_ptr.y), *valid = s_ptr.valid, *wheel = s_ptr.wheel;
    s_ptr.was = s_ptr.held, s_ptr.wheel = 0;
    return press;
}

/* the machine choice's sheet (L1), flat over the lobby's race, after its planes (menu.c draw_online) */
void mo_draw_sheet(float appear, float aspect, uint32_t picture_width)
{
    if (appear < 0.002f || vote_panel() != PANEL_CHOICE || s_v.mode_sets || !sheet_shown())
        return;
    m2_frame(aspect, picture_width);
    mpick_sheet_draw(&s_sheet, s_now, appear, 0.0f);
    {   /* beside the title: the choice's clock (a ring draining, amber as the Garage's strip warns) and who has chosen */
        mui_frame(aspect, picture_width);
        const float a = appear < 0 ? 0 : appear > 1 ? 1 : appear, cy = 84;
        float x = 72 + m2_tw(MENU_DISPLAY, "MACHINE", 70) + 60;
        const int total = s_v.choice_total_ms > 0 ? s_v.choice_total_ms : 40000;
        const uint32_t ink = s_v.choice_ms <= LW_NEAR_MS ? ML_WARN : TC(MENU_WHITE);
        char c[16];
        lw_clock(s_v.choice_ms, c, sizeof c);         /* (0:28: every lobby clock's one form) */
        ml_timer(x + 21, cy, 21, 6, (float)s_v.choice_ms / (float)total, 0, alpha(ML_OUTLINE, a), alpha(ink, a));
        x += 42 + 15;
        mui_text(x, cy, MENU_DISPLAY, c, ML_EM(45), alpha(ink, a));
        x += mui_text_width(MENU_DISPLAY, "0:00", ML_EM(45)) + 36;
        int n = 0;
        for (int i = 0; i < s_v.nplayer; i++)
            n += s_v.player[i].in_match != 0;
        const float gap = n > 16 ? 5 : 9, s = n > 16 ? 13 : 18;
        for (int i = 0, k = 0; i < s_v.nplayer; i++) {
            const mo_player *p = &s_v.player[i];
            if (!p->in_match)
                continue;
            const float px = x + (float)k++ * (s + gap);
            ml_pip(px, cy, s, p->chosen || (p->me && s_v.choice_sent >= 0), alpha(TC(MENU_WHITE), a), alpha(TC(MENU_FAINT), a), 1);
            if (p->me)                                 /* (the player's own: the roster's gold bar under it) */
                mui_rect(px, cy + s / 2 + 5, px + s, cy + s / 2 + 8, alpha(ML_GOLD, a));
        }
    }
}

/* ==== the lobby page C and the vote D2 (menu_lobby.c, menu_vote.c; README.md "The lobby page C and the course vote
 * D2"): this file's state they read ==== */
int mo_panel_now(void) { return s_have ? vote_panel() : PANEL_ROSTER; }
int mo_vote_focus(void) { return V.focus; }
void mo_vote_focus_set(int option) { V.focus = option; }
int mo_vote_drawn_shown(void) { return s_have && s_v.drawn >= 0 && V.drawn_at >= 0; }
int mo_vote_draw_lit(void)
{
    int vote;
    return s_have ? draw_step(&vote) : -1;
}
float mo_vote_draw_landed(void) { return s_have ? draw_landed() : 0; }
double mo_now(void) { return s_now; }
static void drawn_shift(double by)
{
    if (V.drawn_at >= 0)
        V.drawn_at += by;
}
void mo_watch_frame(double dt)   /* over a watched race (the menu stands): this file's clock goes on, the vote's frame */
{
    s_now += dt > 0 && dt < 0.25 ? dt : 1.0 / 60.0;
    votes_frame();
}
void mo_pointer_peek(float *x, float *y, int *valid, int *held, float *wheel)
{
    *x = mui_from_efb_x(s_ptr.x), *y = mui_from_efb_y(s_ptr.y), *valid = s_ptr.valid, *held = s_ptr.held;
    *wheel = s_ptr.wheel_page, s_ptr.wheel_page = 0;
}
