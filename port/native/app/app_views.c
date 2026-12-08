/* app_views.c: views, the program's side (app_views.h; README-views.md).
 *
 * A view is an instance of its own drawn into the shown frame as a tile the menu lays (app_races.h "Views": the
 * instance, its pacing and its layer; menu.c pip_overlay and menu_gx.c menu_gx_view_*: its key and its lay). This unit
 * says which views live and what they show. Today one: the picture in picture of the main page (view 0), a saved replay
 * played on a loop in the bottom-right corner while the demo races behind the menu. Test switch, off by default:
 *   APP_PIP=1              the main page's picture in picture
 *   APP_PIP_REPLAY=FILE    its replay (else the newest of the replay folder that the core takes)
 *   APP_PIP_MODE=still|drawn   its high refresh: still (default) its true frames only, its passes left out of the
 *                          pictures between (Aurora GX_AURORA_LAYER_STILL); drawn: drawn again as drawn in each
 *   APP_PIP_EVERY=N        its pictures: every N-th field drawn (1 each, 60 a second, the default; 2: 30 a second, the fields
 *                          between run and draw nothing)
 *   APP_VIEWS_LOG=1        a line every 10 s per view (its fields, sends, times), besides the end line
 * A view's replay holds the core's one session (app_core.cpp Beside): it lives while the main page is shown, and is let
 * go when the page is left or a race is asked (app_views_busy), booted again when the page comes back.
 * The second: the live lobby view (view 1, "the hero"; below and README-views.md "The live lobby view"), another lobby's
 * race as it runs now, for the Quick Play page's hero card. One view at a time holds the core: neither boots while the
 * other lives.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "app_core.h"
#include "app_races.h"
#include "app_views.h"
#include "gfx.h"
#include "menu.h"
#include "menu_replays.h"

void app_say(const char *fmt, ...);
uint64_t app_frame_number(void);
void app_replays_get(menu_replays_view *out);   /* app_replays_list.inc: the Replays page's list, newest first */
int app_menu_racing(void);                      /* app_direct.c */
extern __thread int app_demo_on;
const char *app_lobby_race_match(void);         /* net_lobby.h: a match start of the lobby's held for the game */
const char *app_lobby_server_host(void);        /* net_lobby.h: the coordinator's host ("" no link) */
int app_lobby_preview(const char *lobby_id, int yes);   /* net_lobby.h: the server's preview of a lobby's race */
int app_lobby_preview_start(const char *lobby_id, const char **match, const char **relay_host, const char **why,
                            const char **match_id);
int app_lobby_picture_held(const char *lobby_id);   /* net_lobby.h: the player's lobby's race held for the view (render1-vk150) */
static void hero_frame(void);
static void hero_busy(void);
enum { PIP_VIEW = 0, HERO_VIEW = 1 };

enum { REFUSED_MOST = 16, WANT_LEAVE_FRAMES = 20, START_FRAMES = 180 };
static struct {
    int read, on, still, every;
    char given[1040];                  /* APP_PIP_REPLAY */
    char path[1040];                   /* the replay view 0 plays now */
    char refused[REFUSED_MOST][520];   /* files the core did not take (tried once each) */
    int refused_n;
    uint32_t unwanted;                 /* frames the menu has not wanted it */
    uint32_t loops, boots, leaves;
    int lived;
    uint64_t next_log;
    int was_phase;
    double fields_all, field_ms_sum, draw_ms_sum;   /* across its lives (the end line) */
    app_view_stats last;
} V;

static void read_switches(void)
{
    if (V.read)
        return;
    V.read = 1;
    const char *e = getenv("APP_PIP");
    V.on = e && e[0] == '1';
    const char *m = getenv("APP_PIP_MODE");
    V.still = !(m && strcmp(m, "drawn") == 0);
    const char *ev = getenv("APP_PIP_EVERY");
    V.every = ev && ev[0] >= '1' && ev[0] <= '8' ? ev[0] - '0' : 1;
    const char *r = getenv("APP_PIP_REPLAY");
    if (r)
        snprintf(V.given, sizeof V.given, "%s", r);
    if (V.on)
        app_say("views: the main page's picture in picture is on (APP_PIP=1): %s, high refresh %s, drawn every %d field%s (%.0f pictures "
                "a second)", V.given[0] ? V.given : "the newest replay", V.still ? "still (its true frames only)" : "drawn again in each picture between",
                V.every, V.every == 1 ? "" : "s", 59.94 / V.every);
}

static int refused(const char *path)
{
    for (int i = 0; i < V.refused_n; i++)
        if (strcmp(V.refused[i], path) == 0)
            return 1;
    return 0;
}

/* the replay to play: the switch's, else the newest race of the list (a practice or a short one only when nothing else) */
static int pick(void)
{
    if (V.given[0]) {
        if (refused(V.given))
            return 0;
        snprintf(V.path, sizeof V.path, "%s", V.given);
        return 1;
    }
    menu_replays_view l;
    memset(&l, 0, sizeof l);
    app_replays_get(&l);
    if (!l.read || l.count <= 0 || !l.rows)
        return 0;
    int best = -1;
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (int i = 0; i < l.count && best < 0; i++) {
            const mr_row *r = &l.rows[i];
            if (refused(r->path))
                continue;
            if (pass == 0 && (r->practice || r->length_s < 20))
                continue;
            best = i;
        }
    if (best < 0)
        return 0;
    snprintf(V.path, sizeof V.path, "%s", l.rows[best].path);
    return 1;
}

const char *app_views_replay(int v) { return v == 0 && V.path[0] ? V.path : NULL; }

int app_views_busy(void)
{
    int busy = 0;
    for (int v = 0; v < APP_VIEWS; v++)
        if (app_races_view_phase(v) != APP_VIEW_NONE) {
            app_races_view_leave(v, "a race is asked");
            busy |= app_races_view_phase(v) != APP_VIEW_NONE;
        }
    if (busy)
        V.unwanted = WANT_LEAVE_FRAMES;   /* (not booted again until the menu wants it anew) */
    if (busy)
        hero_busy();
    return busy;
}

static void take_stats(int v)
{
    app_view_stats st;
    app_races_view_stats(v, &st);
    if (st.id)
        V.last = st;
}

static void say_view(const char *when)
{
    const app_view_stats *s = &V.last;
    app_say("views: view 0 %s: race #%u, %u fields raced (%u frames whole), %llu layers sent (%llu the same frame again); "
            "its field on the game thread mean %.2f ms (p50 %.2f, p99 %.2f), of it its drawing (the game's draw code and our GX "
            "translation) mean %.2f ms (p50 %.2f, p99 %.2f); boot to its course's first frame %.0f ms; %u lives, %u loops",
            when, s->id, s->fields, s->drawn, (unsigned long long)s->sent, (unsigned long long)s->sent_again, s->field_ms_mean,
            s->field_ms_p50, s->field_ms_p99, s->draw_ms_mean, s->draw_ms_p50, s->draw_ms_p99, s->boot_ms, V.boots, V.loops);
}

void app_views_frame(void)
{
    read_switches();
    hero_frame();
    if (!V.on)
        return;
    const int v = 0;
    int scale = 4;
    const int menu_wants = menu_pip_wanted(&scale);
    const int may = menu_wants && app_demo_on && !app_menu_racing() && app_frame_number() > START_FRAMES &&
                    app_races_view_phase(HERO_VIEW) == APP_VIEW_NONE;   /* (one view holds the core at a time) */
    V.unwanted = may ? 0 : V.unwanted + 1;
    int phase = app_races_view_phase(v);
    if (phase != APP_VIEW_NONE)
        take_stats(v);
    /* its life ended: a loop (its replay's end), or a refusal (the next replay tried) */
    if (V.was_phase != APP_VIEW_NONE && phase == APP_VIEW_NONE) {
        if (V.was_phase == APP_VIEW_REFUSED || V.last.fields == 0) {
            if (V.refused_n < REFUSED_MOST)
                snprintf(V.refused[V.refused_n++], sizeof V.refused[0], "%.519s", V.path);
        } else if (V.unwanted == 0)
            V.loops++;
        V.fields_all += V.last.fields;
        V.field_ms_sum += V.last.field_ms_mean * V.last.fields, V.draw_ms_sum += V.last.draw_ms_mean * V.last.fields;
        say_view("ended");
    }
    if (phase == APP_VIEW_NONE && may && pick()) {
        if (app_races_view_boot(v) == 0) {
            V.boots++, V.lived = 1;
            memset(&V.last, 0, sizeof V.last);
            app_say("views: view 0 boots for %s", V.path);
        }
        phase = app_races_view_phase(v);
    }
    if (phase != APP_VIEW_NONE && phase != APP_VIEW_LEAVING && V.unwanted >= WANT_LEAVE_FRAMES) {
        V.leaves++;
        app_races_view_leave(v, "the main page was left");
        phase = app_races_view_phase(v);
    }
    const int racing = phase == APP_VIEW_RACING;
    menu_pip_racing(racing);
    app_races_view_show(v, racing && menu_wants, scale, V.still ? GFX_LAYER_STILL : 0, V.every);
    V.was_phase = phase;
    static int log = -1;
    if (log < 0)
        log = getenv("APP_VIEWS_LOG") != NULL;
    if (log && racing && app_frame_number() >= V.next_log) {
        V.next_log = app_frame_number() + 600;
        say_view("so far");
    }
}

void app_views_report(void)
{
    uint64_t caught = 0, placed = 0, uneven = 0;
    gfx_view_puts(&caught, &placed, &uneven);
    if (caught + placed)
        app_say("views: their layers put in after the shown race's bytes so far, all read first, %llu times; by their place "
                "in the stream %llu times; the stream's read and written counts uneven at %llu of them",
                (unsigned long long)caught, (unsigned long long)placed, (unsigned long long)uneven);
    if (!V.lived)
        return;
    if (app_races_view_phase(0) != APP_VIEW_NONE)
        say_view("at the program's end");
}

/* ---- The live lobby view (README-views.md "The live lobby view"): the Quick Play page's hero card ----
 * View 1 plays another lobby's race as it runs now: the core's spectator (app_core.cpp ViewWatchBegin), joined to the
 * race's relay with a spectator's token, catching up from step 0 on the relay's input log under LOADING, then watching
 * in lockstep behind live, muted, in an instance of its own on its runner. Nothing of it is drawn until it has caught up
 * (not visible: app_races_bg_unseen); then its next whole frame is kept, and app_hero_ready says so: the page has shown
 * the course's still until then and cuts to the live picture (no fade: the page's). The player is in no lobby and takes
 * no seat. On by default on this try branch (native/lobby-qp: the Quick Play page's hero card asks), and only where the
 * server offers previews (Welcome.previews; else nothing asks the server and nothing boots); off: stock untouched:
 *   APP_HERO=0                 the live lobby view off (APP_HERO=1, or unset: on)
 *   APP_HERO_MATCH=FILE        TEST: the spectator's match start it plays, whichever lobby is asked, from a file (a
 *                              watching bot's handoff, Online.Bots --watch --handoff FILE) instead of the server's
 *                              preview (lobby-preview-proposal.md: PreviewRace / PreviewStart through net_lobby.h)
 *   APP_HERO_RELAY=HOST        its relay's host when the start names none (else the lobby link's server host)
 *   APP_HERO_EVERY=N           its pictures: every N-th field drawn (1: 60 a second, the default; 2: 30; 3: 20)
 *   APP_HERO_MODE=still|drawn  its high refresh (as APP_PIP_MODE; still the default)
 * Lines: "views: the live lobby view ..." at each step (asked, booted, at its go, caught up, ready, let go), with times. */
enum { HERO_LEAVE_FRAMES = 2, HERO_BUSY_FRAMES = 30, HERO_LIVE_WAIT_S = 60, HERO_SILENT_S = 3, HERO_AGAIN_S = 10 };
#define HERO_STILL_S 1.0          /* a live picture with no new race frame drawn this long: let go (never a frozen picture) */
static struct {
    int read, on, still, every;
    char file[1040], relay[256];
    char *match;                  /* the start's text (APP_HERO_MATCH, read once) */
    char text[1 << 16];           /* the server's preview start, copied (the view's runner reads this, never the link) */
    char text_relay[256];         /* its relay's host */
    uint64_t text_hash;           /* the start's text (FNV-1a) */
    uint64_t text_match;          /* ... its RACE's (its match id's hash; APP_HERO_MATCH's file: its text's). THE RULE
                                   * (render1-vk169, flow-map.md finding 5): races are told apart by their match, never by
                                   * a start's text, which is per token: a second token of a race this game runs or ran is
                                   * the same race, never booted again */
    uint64_t spent_hash;          /* the last race spent (its match): it ended here, refused, silent */
    uint64_t booted_hash;         /* the race the view was booted with (its match) */
    char previewing[48];          /* the lobby whose preview the server was asked for ("" none) */
    double t_preview, again_at;   /* the last ask's time; no ask before again_at (a refusal, a silent relay) */
    int said_refusal;
    uint32_t heard;               /* the relay's frames received at the last look, and when it grew */
    double t_heard;
    char lobby[48];               /* the lobby the page asks for (its last ask) */
    uint64_t asked_frame;         /* the frame of its last ask */
    int scale;                    /* its picture's divisor (the page's: the box covered) */
    uint64_t busy_until;          /* a race asked: no boot before this frame */
    int was_phase, live, ready, said_state;
    uint64_t sent_at_live;
    double t_ask, t_boot, t_racing, t_live, t_ready;
    uint32_t lives;
    int saw_race, game_phase;     /* its game seen in the race (phase 0x29); its phase at the last look (said as it changes) */
    uint32_t drawn_seen;          /* its whole frames at the last look, and when that grew */
    double t_drawn;
    uint32_t step_seen;           /* its race's step at the last look (the relay's frames it has stepped), and when it grew */
    double t_step;
    int stood;                    /* live, but its race has not stepped for HERO_STILL_S: its picture not laid (no LIVE) */
    double handover_until;        /* a hand-over under way (JOIN on the card: app_hero_handover; the player leaving the
                                   * lobby whose race the view runs: hero_handed_back): its race kept until then */
    int handover_leave;           /* ... it is the leave's (the card shows it next) */
    int was_held;                 /* the lobby held the view's race as its picture at the last look */
    double t_back;                /* START off the watch gave the race back (app_views_watch_back): the picture's return */
} H;

static double hero_now(void)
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

static void hero_switches(void)
{
    if (H.read)
        return;
    H.read = 1;
    const char *e = getenv("APP_HERO");
    H.on = !(e && e[0] == '0');
    const char *m = getenv("APP_HERO_MODE");
    H.still = !(m && strcmp(m, "drawn") == 0);
    const char *ev = getenv("APP_HERO_EVERY");
    H.every = ev && ev[0] >= '1' && ev[0] <= '8' ? ev[0] - '0' : 1;
    const char *f = getenv("APP_HERO_MATCH");
    if (f)
        snprintf(H.file, sizeof H.file, "%s", f);
    const char *r = getenv("APP_HERO_RELAY");
    if (r)
        snprintf(H.relay, sizeof H.relay, "%s", r);
    if (H.on)
        app_say("views: the live lobby view is on (APP_HERO=0 turns it off): high refresh %s, drawn every %d field%s (%.0f pictures a second); "
                "its source %s", H.still ? "still" : "drawn", H.every, H.every == 1 ? "" : "s", 59.94 / H.every,
                H.file[0] ? "APP_HERO_MATCH (a test: the spectator's match start from a file)" : "the server's preview");
}

static uint64_t hero_hash(const char *s)
{
    uint64_t h = 1469598103934665603ull;
    for (; *s; s++)
        h = (h ^ (uint8_t)*s) * 1099511628211ull;
    return h;
}

/* the server's preview stopped (the page let the card go, another lobby, JOIN): PreviewRace no */
static void hero_preview_stop(const char *why)
{
    if (!H.previewing[0])
        return;
    app_lobby_preview(H.previewing, 0);
    app_say("views: the live lobby view stops the server's preview of lobby %s (%s)", H.previewing, why);
    H.previewing[0] = 0;
}

/* the server's preview of lobby `id` (game thread): asked once (again after HERO_AGAIN_S when refused or silent, never
 * more than once a second), its start copied when it comes. NULL: none yet, or only a spent one */
static int hero_runs(const char *id);
static const char *hero_preview(const char *id, const char **relay)
{
    const double now = hero_now();
    if (hero_runs(id)) {   /* (THE RULE: the race the view runs is lobby id's race for every page; nothing asked) */
        *relay = H.relay[0] ? H.relay : H.text_relay[0] ? H.text_relay : app_lobby_server_host();
        return H.text;
    }
    if (strcmp(H.previewing, id) != 0 && now >= H.again_at && now - H.t_preview >= 1.0) {
        hero_preview_stop("another lobby is asked");
        if (app_lobby_preview(id, 1)) {
            snprintf(H.previewing, sizeof H.previewing, "%s", id);
            H.t_preview = now, H.said_refusal = 0;
            app_say("views: the live lobby view asks the server for lobby %s's preview", id);
        }
    }
    const char *match = NULL, *host = NULL, *why = NULL, *mid = NULL;
    const int got = H.previewing[0] && !strcmp(H.previewing, id) ? app_lobby_preview_start(id, &match, &host, &why, &mid) : 0;
    if (got < 0) {
        if (!H.said_refusal)
            app_say("views: the live lobby view's preview of lobby %s refused (%s): the course's still stays", id, why ? why : "-");
        H.said_refusal = 1, H.previewing[0] = 0, H.again_at = now + HERO_AGAIN_S;
        return NULL;
    }
    if (got == 0 || !match)
        return NULL;
    const uint64_t h = hero_hash(match), m = mid && mid[0] ? hero_hash(mid) : h;
    if (m == H.spent_hash)
        return NULL;   /* (that race is spent, whatever token came for it: its lobby's next race's start comes by itself) */
    if (h != H.text_hash) {
        const size_t n = strlen(match);
        if (n >= sizeof H.text)
            return NULL;
        memcpy(H.text, match, n + 1);
        snprintf(H.text_relay, sizeof H.text_relay, "%s", host ? host : "");
        H.text_hash = h, H.text_match = m;
        app_say("views: the live lobby view's preview start for lobby %s came (%zu bytes)", id, n);
    }
    *relay = H.relay[0] ? H.relay : H.text_relay[0] ? H.text_relay : app_lobby_server_host();
    return H.text;
}

/* the spectator's match start for lobby `id` (NULL none) and its relay's host: the server's preview (net_lobby.h), or
 * APP_HERO_MATCH's file for any lobby. Game thread only (app_views_watch hands the view's runner the copy) */
static const char *hero_source(const char *id, const char **relay)
{
    *relay = H.relay[0] ? H.relay : app_lobby_server_host();
    if (!id || !id[0])
        return NULL;
    if (!H.file[0])
        return hero_preview(id, relay);
    if (H.spent_hash && H.spent_hash == H.text_match)
        return NULL;
    if (!H.match) {
        FILE *f = fopen(H.file, "rb");
        if (!f)
            return NULL;   /* (not there yet: a bot writes it once the race it watches starts) */
        static char text[1 << 16];
        const size_t n = fread(text, 1, sizeof text - 1, f);
        fclose(f);
        if (n == 0 || n >= sizeof text - 1)
            return NULL;
        text[n] = 0;
        H.match = text;
        H.text_hash = H.text_match = hero_hash(text);
        app_say("views: the live lobby view's match start read from %s (%zu bytes)", H.file, n);
    }
    return H.match;
}

/* the start the view boots with (its runner, at its title request): the copy hero_source made on the game thread */
const char *app_views_watch(int v, const char **relay)
{
    *relay = NULL;
    if (v != HERO_VIEW || !H.on || !H.text_hash || H.text_match == H.spent_hash)
        return NULL;
    *relay = H.relay[0] ? H.relay : H.file[0] ? app_lobby_server_host() : H.text_relay[0] ? H.text_relay : app_lobby_server_host();
    return H.file[0] ? H.match : H.text;
}

/* the start the view runs now is spent: not booted again (its lobby's next race's start is another) */
static void hero_spend(void) { H.spent_hash = H.booted_hash ? H.booted_hash : H.text_match; }
/* the view runs lobby id's race now (booted, not spent, not yet let go): THE RULE's question */
static int hero_runs(const char *id)
{
    return id && id[0] && H.t_boot > 0 && H.booted_hash && H.booted_hash != H.spent_hash && !strcmp(H.lobby, id) &&
           app_races_view_phase(HERO_VIEW) != APP_VIEW_NONE && app_races_view_phase(HERO_VIEW) != APP_VIEW_LEAVING &&
           app_races_view_phase(HERO_VIEW) != APP_VIEW_REFUSED;
}
/* THE REVERSE OF JOIN's HAND-OVER (render1-vk169, flow-map.md finding 5): the lobby let its picture go because the player
 * left it while the view ran its race, and the session holds that race's start as a preview's (net_lobby.cpp
 * PictureHandBack): 1. (Any other end of the picture: its race over in the lobby, the game's own race, none held) */
static int hero_handed_back(void)
{
    const char *match = NULL, *host = NULL, *why = NULL, *mid = NULL;
    return H.lobby[0] && app_lobby_preview_start(H.lobby, &match, &host, &why, &mid) == 1 && mid && mid[0] &&
           hero_hash(mid) == H.booted_hash;
}

static void hero_say(const char *what)
{
    app_say("views: the live lobby view %s (lobby %s): %.0f ms after the ask%s", what, H.lobby[0] ? H.lobby : "-",
            (hero_now() - H.t_ask) * 1e3, H.t_boot > 0 ? "" : " (not booted)");
}

static void hero_end(const char *why)
{
    if (app_races_view_phase(HERO_VIEW) != APP_VIEW_NONE)
        app_races_view_leave(HERO_VIEW, why);
    if (H.ready || H.t_boot > 0)
        app_say("views: the live lobby view let go (%s): %s", why, H.ready ? "it was shown" : "it was never shown");
    H.ready = 0, H.live = 0, H.t_boot = 0, H.t_racing = 0, H.t_live = 0, H.t_ready = 0, H.said_state = 0;
    H.heard = 0, H.t_heard = 0;
    H.saw_race = 0, H.game_phase = 0, H.drawn_seen = 0, H.t_drawn = 0;
    H.step_seen = 0, H.t_step = 0, H.stood = 0;
    H.was_held = 0, H.handover_until = 0, H.handover_leave = 0;
}

int app_hero_ask(const char *lobby_id, int scale)
{
    hero_switches();
    if (!H.on || !lobby_id || !lobby_id[0])
        return -1;
    if (strcmp(H.lobby, lobby_id) != 0) {
        if (H.lobby[0])
            hero_end("another lobby is asked");
        H.again_at = 0;
        snprintf(H.lobby, sizeof H.lobby, "%s", lobby_id);
        H.t_ask = hero_now();
        app_say("views: the live lobby view is asked for lobby %s (drawn at 1/%d of the picture)", lobby_id, scale);
    } else if (app_frame_number() > H.asked_frame + HERO_LEAVE_FRAMES)
        H.t_ask = hero_now();   /* (asked anew after a gap) */
    H.asked_frame = app_frame_number();
    H.scale = scale < 1 ? 1 : scale > 15 ? 15 : scale;
    const char *relay;
    return hero_source(lobby_id, &relay) ? 0 : -1;
}
int app_hero_ready(const char *lobby_id) { return H.on && H.ready && !H.stood && lobby_id && !strcmp(lobby_id, H.lobby); }
int app_hero_view(void) { return HERO_VIEW; }
void app_hero_let_go(const char *why)
{
    if (!H.on)
        return;
    hero_end(why ? why : "the page let it go");
    hero_preview_stop(why ? why : "the page let it go");
    H.lobby[0] = 0;
}
/* JOIN on the hero card (render1-vk152; race-shown.md "Session 4"): the card's race goes on into the lobby. The relay keeps
 * feeding the preview's token after its owner joins (session 3's relay test), so the view is kept while the join is under
 * way (HERO_HANDOVER_S at most) and, once the player is in, the lobby holds that start as its picture (net_lobby.cpp
 * PictureFrame: the preview's start is the lobby's picture; app_lobby_picture_held): the strip's picture and SPECTATE are
 * that same race, already caught up. One race instance and one join of its relay from the first preview to its end. A JOIN
 * on another lobby than the card's lets the card's go, as the page leaving it does */
enum { HERO_HANDOVER_S = 10 };
void app_hero_handover(const char *lobby_id)
{
    if (!H.on || !lobby_id || !lobby_id[0] || !H.lobby[0])
        return;
    if (strcmp(H.lobby, lobby_id) != 0) {
        app_hero_let_go("JOIN on another lobby");
        return;
    }
    H.handover_until = hero_now() + HERO_HANDOVER_S, H.handover_leave = 0;
    app_say("views: the live lobby view goes on into the lobby: JOIN on lobby %s (%s): the lobby's picture once the player is in",
            lobby_id, app_races_view_phase(HERO_VIEW) == APP_VIEW_RACING ? "its race kept as it runs" : "its start kept");
}
/* START off the watch SPECTATE took (app_direct.c watch_aside, at the way back's cut): the race is view 1's again as it
 * runs (app_races.c keep_as_view), live, the lobby's picture held for it: the strip draws it when the player drives, the
 * column runs it on unseen, SPECTATE takes it again */
void app_views_watch_back(const char *lobby_id)
{
    hero_switches();
    if (!H.on || !lobby_id || !lobby_id[0]) {
        app_say("views: FAULT: the watched race came back with no lobby to show it for");
        return;
    }
    const double now = hero_now();
    snprintf(H.lobby, sizeof H.lobby, "%s", lobby_id);
    H.t_ask = now, H.asked_frame = 0, H.handover_until = 0, H.handover_leave = 0, H.t_back = now;
    H.was_held = 1;   /* (the lobby holds it as its picture from here: app_lobby_picture_back came first; a leave in the same
                       * frame, B held over the watch, is the reverse hand-over's: hero_frame) */
    H.t_boot = now, H.t_racing = now, H.t_live = now, H.live = 1, H.ready = 0, H.sent_at_live = 0, H.said_state = 1;
    H.heard = 0, H.t_heard = now, H.saw_race = 0, H.game_phase = 0, H.drawn_seen = 0, H.t_drawn = now;
    H.step_seen = 0, H.t_step = now, H.stood = 0, H.was_phase = APP_VIEW_RACING, H.booted_hash = H.text_match;
    H.lives++;
    app_say("views: the live lobby view has the lobby's race again (lobby %s, START off the watch): it runs on as it ran, no "
            "new join, no catch-up", lobby_id);
}

static void hero_busy(void) { H.busy_until = app_frame_number() + HERO_BUSY_FRAMES; }

static void hero_frame(void)
{
    hero_switches();
    if (!H.on)
        return;
    const int v = HERO_VIEW;
    int phase = app_races_view_phase(v);
    /* (render1-vk150) the player's own lobby's race is KEPT while the lobby holds it for the view (the strip let it go, the
     * column, the drive again): ONE join of that race, run on unseen, which the strip shows again and SPECTATE takes
     * (app_views_watch_take); a lobby the player is not in (the card's) is let go as before */
    const int asked = H.lobby[0] && app_frame_number() <= H.asked_frame + HERO_LEAVE_FRAMES;
    const int held = H.lobby[0] && app_lobby_picture_held(H.lobby);
    if (H.was_held && !held && phase == APP_VIEW_RACING && hero_handed_back()) {
        /* (render1-vk169) the player left the lobby: its race goes on for the card (the reverse of JOIN's hand-over). The
         * server previews nothing for this player now (it forgot at the JOIN): the view's end asks it again */
        H.handover_until = hero_now() + HERO_HANDOVER_S, H.handover_leave = 1, H.previewing[0] = 0;
        app_say("views: the live lobby view goes on out of the lobby: the player left lobby %s while its race ran here: the "
                "card's view of that lobby is that race (no new join, no catch-up)", H.lobby);
    }
    H.was_held = held;
    if (held && H.handover_until > 0 && !H.handover_leave) {
        app_say("views: the live lobby view's race is the lobby's picture (lobby %s): JOIN kept it", H.lobby);
        H.handover_until = 0;
    }
    if (asked && H.handover_until > 0 && H.handover_leave) {
        app_say("views: the live lobby view's race is the card's (lobby %s): the leave kept it", H.lobby);
        H.handover_until = 0, H.handover_leave = 0;
    }
    const int handing = H.lobby[0] && H.handover_until > 0 && hero_now() < H.handover_until;   /* (a hand-over under way) */
    const int wanted = asked || held || handing;
    if (!asked)
        H.t_drawn = hero_now();   /* (not drawn while nobody shows it: no "no new frame" from that) */
    if (!wanted && H.lobby[0]) {
        hero_end("the page no longer asks for it");
        hero_preview_stop("the page no longer asks for it");
        H.lobby[0] = 0;
        phase = app_races_view_phase(v);
    }
    /* its life ended by itself (the race over, refused, the relay gone): that start is spent */
    if (H.was_phase != APP_VIEW_NONE && phase == APP_VIEW_NONE && H.t_boot > 0) {
        app_view_stats st;
        app_races_view_stats(v, &st);
        hero_spend();
        hero_end(H.was_phase == APP_VIEW_REFUSED ? "its race was refused" : "its race ended");
    }
    const char *relay;
    const int may = wanted && app_demo_on && !app_menu_racing() && !app_lobby_race_match() &&
                    app_frame_number() >= H.busy_until && app_races_view_phase(PIP_VIEW) == APP_VIEW_NONE &&
                    hero_source(H.lobby, &relay);
    if (phase == APP_VIEW_NONE && may) {
        if (app_races_view_boot(v) == 0) {
            H.t_boot = hero_now(), H.lives++, H.booted_hash = H.text_match;
            hero_say("boots");
        }
        phase = app_races_view_phase(v);
    }
    const int st = phase == APP_VIEW_RACING ? app_core_view_watch_state() : 0;
    if (phase == APP_VIEW_RACING && !H.t_racing)
        H.t_racing = hero_now(), hero_say("races (its course's first frame; its relay's go and catch-up next)");
    if (st == 1 && H.said_state < 1)
        H.said_state = 1;
    if (st == 2 && !H.live) {
        app_view_stats s;
        app_races_view_stats(v, &s);
        H.live = 1, H.t_live = hero_now(), H.sent_at_live = s.sent;
        app_say("views: the live lobby view caught up (lobby %s): %.0f ms after the ask, %.0f after its boot, %.0f after its "
                "course's first frame; %u fields raced, %u of them at once after another; the relay's frames %u (its race %.1f s in)",
                H.lobby, (H.t_live - H.t_ask) * 1e3, (H.t_live - H.t_boot) * 1e3, H.t_racing > 0 ? (H.t_live - H.t_racing) * 1e3 : 0.0,
                s.fields, s.catch_up_fields, app_core_view_watch_have(), app_core_view_watch_have() / 59.94);
    }
    if (st == 3 && H.live) {
        hero_spend();
        hero_end("its race is over");
        phase = app_races_view_phase(v);
    }
    /* not live a minute after its course's first frame (no go: a token the relay does not take, a relay gone; a catch-up
     * that never ends): let go, that start spent (a 5-minute race catches up in ~15 s at the relay's ceiling) */
    if (phase == APP_VIEW_RACING && !H.live && H.t_racing > 0 && hero_now() - H.t_racing > HERO_LIVE_WAIT_S) {
        hero_spend();
        hero_end("not live a minute after its course's first frame");
        phase = app_races_view_phase(v);
    }
    /* its relay went silent (nothing new for HERO_SILENT_S once frames came): let go without a word, the card back on the
     * course's still; that start spent, the server asked again after HERO_AGAIN_S (its lobby's next race comes then) */
    if (phase == APP_VIEW_RACING) {
        const uint32_t have = app_core_view_watch_have();
        if (have != H.heard)
            H.heard = have, H.t_heard = hero_now();
        else if (have > 0 && H.t_heard > 0 && hero_now() - H.t_heard > HERO_SILENT_S) {
            app_say("views: the live lobby view's relay went silent (lobby %s, %u frames received, nothing for %d s)", H.lobby,
                    have, HERO_SILENT_S);
            hero_spend();
            hero_end("its relay went silent");
            hero_preview_stop("its relay went silent");
            H.again_at = hero_now() + HERO_AGAIN_S;
            phase = app_races_view_phase(v);
        }
    }
    if (H.live && !H.ready) {
        app_view_stats s;
        app_races_view_stats(v, &s);
        if (s.sent > H.sent_at_live) {
            H.ready = 1, H.t_ready = hero_now();
            app_say("views: the live lobby view is ready (lobby %s): its first live picture kept %.0f ms after the ask (%.0f after "
                    "it caught up%s)", H.lobby, (H.t_ready - H.t_ask) * 1e3, (H.t_ready - H.t_live) * 1e3,
                    H.t_back > 0 ? ", which was START off the watch: the same race, no catch-up" : "");
            H.t_back = 0;
        }
    }
    /* LIVE only with a race picture to show: the race over in the view (its game's phase left the race, 0x29, for the
     * finish and its results, whose pictures are not the race's: black or still behind LIVE), or no new race frame drawn
     * for HERO_STILL_S: let go without a word, the card back on the course's still; that start spent, the preview kept,
     * so the lobby's next race's start comes by itself (the server sends it to a previewer) and is booted then */
    if (H.live && phase == APP_VIEW_RACING) {
        const int gp = app_races_view_game_phase(v);
        if (gp != H.game_phase) {
            if (H.saw_race || gp == 0x29)
                app_say("views: the live lobby view's race phase 0x%x (lobby %s)", (unsigned)gp, H.lobby);
            H.game_phase = gp;
        }
        if (gp == 0x29)
            H.saw_race = 1;
        app_view_stats s;
        app_races_view_stats(v, &s);
        if (s.drawn != H.drawn_seen || !H.ready)
            H.drawn_seen = s.drawn, H.t_drawn = hero_now();
        /* its race standing (the relay's frames stopped: a server gone, a relay stalled): the lockstep frame stands and is
         * drawn again, new whole frames of one still picture, so the drawn count above goes on. Its picture is not laid
         * (no LIVE: the course's still) while its race has not stepped for HERO_STILL_S, and laid again once it steps;
         * the relay's silence (HERO_SILENT_S) lets it go */
        const uint32_t step = app_core_view_watch_have() - app_core_view_watch_ahead();
        if (step != H.step_seen || !H.ready) {
            if (H.stood)
                app_say("views: the live lobby view's race steps again (lobby %s, step %u): its picture laid again", H.lobby, step);
            H.step_seen = step, H.t_step = hero_now(), H.stood = 0;
        } else if (!H.stood && H.t_step > 0 && hero_now() - H.t_step > HERO_STILL_S) {
            H.stood = 1;
            app_say("views: the live lobby view's race has not stepped for a second (lobby %s, step %u): the course's still, "
                    "no LIVE, until it steps", H.lobby, step);
        }
        const char *over = H.saw_race && gp != 0x29 ? "its race is over in the view (its phase left the race)"
                         : H.ready && H.t_drawn > 0 && hero_now() - H.t_drawn > HERO_STILL_S ? "no new race frame drawn for a second"
                         : NULL;
        if (over) {
            app_say("views: the live lobby view cuts back to the course's still (lobby %s): %s", H.lobby, over);
            hero_spend();
            hero_end(over);
            phase = app_races_view_phase(v);
        }
    }
    app_races_view_hurry(v, !H.live);   /* (unseen until live: its fields one after another on its runner) */
    app_races_view_show(v, H.live && asked && phase == APP_VIEW_RACING, H.scale, H.still ? GFX_LAYER_STILL : 0, H.every);
    H.was_phase = app_races_view_phase(v);
    static int log = -1;
    if (log < 0)
        log = getenv("APP_VIEWS_LOG") != NULL;
    static uint64_t next_log;
    if (log && H.live && app_frame_number() >= next_log) {
        next_log = app_frame_number() + 600;
        app_view_stats s;
        app_races_view_stats(v, &s);
        app_say("views: view 1 so far: race #%u, %u fields raced (%u frames whole), %llu layers sent; its field on its runner "
                "mean %.2f ms (p50 %.2f, p99 %.2f), of it its drawing mean %.2f ms; scale 1/%d; %u second fields (behind live); "
                "%u of the relay's frames in hand", s.id, s.fields, s.drawn, (unsigned long long)s.sent, s.field_ms_mean,
                s.field_ms_p50, s.field_ms_p99, s.draw_ms_mean, H.scale, s.behind_fields, app_core_view_watch_ahead());
    }
}

/* SPECTATE over the lobby's picture (app_direct.c watch_take; render1-vk150, race-shown.md "Session 3"): the live lobby
 * view's race, the player's lobby's running race, is taken AS IT RUNS as the race behind the shown one (app_races.c
 * app_races_view_take: no new join, no catch-up). 1 taken; 0 not yet (it still catches up: asked again next frame);
 * -1 no such view (its held start then goes to the game: its launch) */
int app_views_watch_take(void)
{
    hero_switches();
    const int phase = app_races_view_phase(HERO_VIEW);
    if (!H.on || !H.lobby[0] || phase == APP_VIEW_NONE || phase == APP_VIEW_LEAVING || phase == APP_VIEW_REFUSED)
        return -1;
    if (!H.live || phase != APP_VIEW_RACING)
        return 0;
    const int r = app_races_view_take(HERO_VIEW);
    if (r <= 0)
        return r;
    app_say("views: the live lobby view's race (lobby %s) is SPECTATE's: taken as it runs, %.0f ms after its first ask (live "
            "%.0f ms); the view is empty from here", H.lobby, (hero_now() - H.t_ask) * 1e3, H.t_live > 0 ? (hero_now() - H.t_live) * 1e3 : 0.0);
    H.booted_hash = 0;   /* (no view boots while the race is the game's: app_menu_racing; START off the watch gives
                          * the race back as it runs, app_views_watch_back; the race's end: the lobby's next race) */
    H.ready = 0, H.live = 0, H.t_boot = 0, H.t_racing = 0, H.t_live = 0, H.t_ready = 0, H.said_state = 0;
    H.heard = 0, H.t_heard = 0, H.saw_race = 0, H.game_phase = 0, H.drawn_seen = 0, H.t_drawn = 0;
    H.step_seen = 0, H.t_step = 0, H.stood = 0, H.was_phase = APP_VIEW_NONE;
    H.previewing[0] = 0, H.lobby[0] = 0;
    return 1;
}
