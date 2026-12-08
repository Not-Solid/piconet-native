/* app_replays.c: the program's side of the Replays page and of a replay that plays from it (menu/menu_replays.h;
 * menu/README.md "Replays").
 *
 * The page: the menu's pointers (menu_replays_get, _results, _act) over app_replays_list.inc's list (read off the game's
 * thread); PLAY asks the race path for the replay (app_direct.c app_replay_ask: the demo hands back, the core is entered
 * again with the launch text the launcher writes for a playback); SHOW opens the system's file browser on the file.
 *
 * A replay that plays: the core's scrubber and spectator controls run it from the player's pad (the game's PADStatus,
 * read with the standard buttons, app_pad.c: spectator_frame.cpp, A pauses or plays, the stick scrubs at the practice
 * rewind's speeds and L and R at four times the race's, the D-pad the racer and the camera, X the leader, Y the closest
 * battle, Z what is drawn over it; Start does nothing). The window's keyboard has the recomp's keys (app_replays_key,
 * from app_window.c's key messages: the core's fzgx/replay_keys.h table: Space, Left and Right five seconds, Home, End,
 * the full stop and the comma a frame) and, as the D-pad, the brackets for the racer and Up and Down for the camera.
 * This unit hands the bar's numbers to the menu's drawing (menu_replaybar.c) each frame and takes B (and the window's
 * Esc): the replay hands back to the Replays page, as a race from the menu hands back to the menu (app_step.c). A
 * scrubber that stands (paused, at the end) puts its memory back each frame: it is played first (the scrubber's
 * KeyPause), and the hand-back starts once it runs.
 *
 * Tests: APP_REPLAYS_SCRIPT="F:WORD,..." at this unit's frame F of a replay (from its first bar): keys:BITS (the
 * scrubber's ReplayKey bits, fzgx/host.h), key:VK (a key of the window's, Windows' virtual-key code), back (B). The core's own check settings: app_core.cpp
 * app_core_replay_begin (APP_REPLAY_END_QUITS, APP_REPLAY_SCRIPT, APP_REPLAY_BUFFER_STEPS).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "app_core.h"
#include "app_music.h"   /* Music On / Off: the viewer's Music (START, its hint) */
#include "app_sceneload.h"
#include "app_rt.h"
#include "sim_facts.h"
#include "menu.h"
#include "menu_lobby.h"
#include "menu_replays.h"
#include "sim_image.h"

void app_replays_act(int act, const char *path, const char *text);   /* app_replays_list.inc */
void app_replays_get(menu_replays_view *out);
int app_replays_results(const char *path, mr_result *out, int most);
int app_replay_ask(const char *path);   /* app_direct.c: 0 asked, else why not (-1 .. -4) */
int app_replay_cancel(void);                                          /* ... let go before its cut (Back on the page) */
int app_direct_race_behind(void);                                     /* ... a race of the menu's loads behind the demo */
int app_replays_start_state(void);
void app_replays_at_go(void);
void app_replays_start_seen(void);
void app_replays_start_covered(void);
int app_replays_start_unseen(void);
int app_window_shown(void);
uint32_t app_window_keys(void);
extern const char *app_menu_script;
void app_replays_key(unsigned vk, int repeat);

/* the wall clock, seconds (the start's measure in the log) */
static double wall_s(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
}

static struct {
    int asked;           /* PLAY taken: the replay is on its way (or plays) */
    int playing;         /* the core plays it */
    int leaving;         /* B: the hand-back asked (once the scrubber runs) */
    int quitting;        /* ... and the race hands back now */
    uint32_t frames, keys_was;
    double now;
    char path[520], course[64], notice[160];
    const char *script;
    int script_read;
    int opening;         /* (a file opened: its tries are not each said) */
    int start;           /* the replay's start as the menu shows it (menu_replays.h MR_START_*) */
    double start_at;     /* ... PLAY's time on this unit's clock, and the frames since (the log's measure) */
    uint32_t start_frames;
    int covered;         /* the menu has laid the start's cover once (its frames from then on are not drawn) */
    int behind;          /* the replay readies itself behind the demo, to its GO (app_direct.c): the demo shown and moving */
    int keep;            /* ... and waits there, warmed: the menu keeps the picture for the fade (MR_START_HELD from here) */
    uint32_t keep_frames;
    int at_go;           /* its GO has come and the scrubber was asked to stand on the race's first step */
    uint32_t follow_was; /* the racer followed at the frame before (the log's line at a change) */
    int scrubbing;       /* the bar is held by the pointer (the log's lines at its press and release) */
    /* the log's lines of the front edge (once a second while the race is simulated ahead of the picture, then once): the
     * race's first frame on the wall clock (0: not yet), this unit's frame then, and whether the end was said buffered */
    double race_at;
    uint32_t race_frame;
    int buffered_said;
    /* the window's keys since the last frame (app_replays_key): the scrubber's bits, the racer and the camera kind by */
    uint32_t keys;
    int key_racer, key_kind;
    /* leaving as a scene load (app_direct.c app_direct_way_back_ask(APP_WB_REPLAY), asked once at B): 1 the way back has it */
    int wb_asked, wb;
    int sl;              /* the start is a scene load (app_world_change APP_WORLD_REPLAY): no picture kept, no Back once it runs */
} S;

/* a .fzrp opened (app_open.h: the program started with it, or handed over by a later one): played as the page's PLAY
 * plays one, asked each frame until the demo can hand back (the program's start), 20 s at most */
static void act(int what, const char *path, const char *text);
static char s_open_path[520];
static double s_open_waited;
int app_replays_open_file(const char *path)
{
    if (!path || !path[0] || strlen(path) >= sizeof s_open_path)
        return -1;
    snprintf(s_open_path, sizeof s_open_path, "%s", path);
    s_open_waited = 0;
    return 0;
}
static void open_frame(double dt)
{
    int app_menu_racing(void);
    if (!s_open_path[0])
        return;
    int app_race_prepared(void);          /* app_direct.c: a race prepared before its START gives way to the file */
    void app_race_unprepare(void);
    if (app_race_prepared()) {
        app_race_unprepare();
        return;
    }
    if (app_menu_racing() || S.asked) {   /* a race or a replay is on: the file is not played over it */
        app_say("replays: %s opened while a race is on: not played", s_open_path);
        s_open_path[0] = 0;
        return;
    }
    S.opening = 1;
    act(MR_PLAY, s_open_path, "");
    S.opening = 0;
    if (S.asked) {
        app_say("replays: %s opened: it plays", s_open_path);
        s_open_path[0] = 0;
    } else if ((s_open_waited += dt) > 20.0) {
        app_say("replays: %s opened: it cannot be played (no --bundle?)", s_open_path);
        s_open_path[0] = 0;
    }
}

static void get(menu_replays_view *out)
{
    app_replays_get(out);
    if (S.notice[0] && !out->notice[0])
        snprintf(out->notice, sizeof out->notice, "%s", S.notice);
}
static int results(const char *path, mr_result *out, int most) { return app_replays_results(path, out, most); }

/* the file shown, chosen, in the system's file browser (Launcher.Core Replays.Reveal: explorer /select,"PATH") */
static void show_file(const char *path)
{
#ifdef _WIN32
    if (!app_window_shown()) {   /* a hidden run (an agent's): no window of Explorer's on the PC's desktop */
        app_say("replays: the file %s (not shown: a hidden run)", path);
        return;
    }
    char cmd[700];
    snprintf(cmd, sizeof cmd, "explorer.exe /select,\"%s\"", path);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si), si.cb = sizeof si;
    if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    else
        app_say("replays: the file %s cannot be shown", path);
#else
    app_say("replays: the file is %s", path);
#endif
}

/* any file shown, chosen, in the system's file browser (the emblem station's SHOW IN FOLDER; not in a hidden run) */
void app_menu_show_file(const char *path) { show_file(path); }

static void act(int what, const char *path, const char *text)
{
    S.notice[0] = 0;
    if (what == MR_SHOW) {
        show_file(path);
        return;
    }
    if (what == MR_CANCEL) {
        /* Back while the replay readies itself behind the demo: let go, the page as it was. Not once the menu keeps the
         * picture for the fade (the cut is two or three frames away: B then hands the replay back, as ever), nor a
         * replay set up in the demo's place (the demo is gone) */
        if (S.asked && S.behind && S.start == MR_START_HELD && !S.keep && !S.sl && app_replay_cancel() == 0) {
            app_say("replays: Back %.2f s after PLAY: %s is let go before its GO, the page as it was", wall_s() - S.start_at, S.path);
            S.asked = 0, S.start = MR_START_NONE, S.behind = 0;
        }
        return;
    }
    if (what == MR_PLAY) {
        const int why = S.asked ? -2 : app_replay_ask(path);
        if (why != 0) {
            if (!S.opening) {
                /* the page's notice line says why (menu_replays.c draws it under the list) */
                snprintf(S.notice, sizeof S.notice, "%s",
                         why == -1 ? "Replays cannot play: this copy of the game has no race files"
                         : why == -2 ? "Another race is starting: try again once it is over"
                         : why == -3 ? "The race behind the menu is still getting ready: try again in a moment"
                                     : "This replay's file path is too long to play");
                app_say("replays: %s cannot be played now (%d): %s", path, why, S.notice);
            }
            return;
        }
        const char *script = S.script;
        const int script_read = S.script_read;
        memset(&S, 0, sizeof S);
        S.script = script, S.script_read = script_read;
        S.asked = 1, S.start = MR_START_HELD, S.start_at = wall_s();
        S.behind = app_direct_race_behind();
        snprintf(S.path, sizeof S.path, "%s", path);
        snprintf(S.course, sizeof S.course, "%s", text ? text : "");
        app_say("replays: PLAY %s%s", path, S.behind ? ": the demo stays shown while it readies itself behind it" : "");
        return;
    }
    app_replays_act(what, path, text);
}

/* app_menu.c, at the start: the page's pointers */
void app_replays_start(void)
{
    menu_replays_get = get, menu_replays_results = results, menu_replays_act = act;
    menu_replay_start = app_replays_start_state, menu_replay_start_seen = app_replays_start_seen;
    menu_replay_start_covered = app_replays_start_covered, menu_replay_start_unseen = app_replays_start_unseen;
    /* the list read once now, on its worker (app_replays_list.inc): a replay a stopped program left is made compact at
     * the start of the next run, not only once the page opens */
    app_replays_act(MR_READ, "", "");
}

/* app_direct.c: the core refused the replay (its log says why): back on the page */
void app_menu_replay_refused(const char *path)
{
    /* (refused behind the demo: the page never left the screen, there is no cover to blend back from) */
    S.asked = 0, S.start = S.behind ? MR_START_NONE : MR_START_BACK;
    snprintf(S.notice, sizeof S.notice, "This replay does not play");
    app_say("replays: %s was refused by the core", path);
}

/* app_menu.c app_menu_race_shown(0): the race that handed back was this replay; 1 once */
int app_replays_back(void)
{
    const int b = S.asked && !app_core_menu_replay();
    if (b) {
        S.asked = 0, S.playing = 0, S.leaving = 0, S.quitting = 0;
        /* (handed back before its race was shown: the page comes back from under the start's cover) */
        S.start = S.start == MR_START_HELD ? MR_START_BACK : MR_START_NONE;
    }
    return b;
}

/* The replay's start (menu_replays.h menu_replay_start, menu.c "A replay's start"). The owner, 2026-11-17: "Navigating
 * into a replay is rather jarring as it just cuts straight to it. Can we start it paused at frame 0 and fade into it":
 * - PLAY: the replay readies itself behind the demo, which stays on the screen and moving (S.behind; app_races.c
 *   race_field_end: its load, course intro and countdown in the background race, unseen). The page says so
 *   (MR_START_READYING: the chosen row's line, Back lets it go: MR_CANCEL).
 * - At its GO (app_replays_at_go, the replay's own call) the scrubber is asked to stand on the race's first step, so the
 *   frame the replay waits on, warmed, is the picture it opens with: paused, the first step the recording shows.
 * - It waits there, warmed (app_replays_cut_ok): the menu is told MR_START_HELD, keeps the picture on the screen (the
 *   demo and the page) and lays it whole; once it is laid the cut is asked, and from the replay's first bar
 *   (MR_START_SHOWN) the kept picture blends away over the standing replay and its bar. A plays, as ever.
 * A replay set up in the demo's place (no second race possible: app_direct.c next_race) is MR_START_HELD from PLAY, as
 * before: the kept picture covers the hand-back, the load, the intro and the countdown (the core runs them unseen and
 * unpaced: app_core_replay_held), and it opens the same way at its GO. */
int app_replays_start_state(void) { return S.behind && S.start == MR_START_HELD && !S.keep ? MR_START_READYING : S.start; }
void app_replays_start_covered(void) { S.covered = S.start == MR_START_HELD; }
/* The replay's GO has come (app_direct.c app_direct_race_at_go: its own call in the background race, once; start_frame
 * below for a replay set up in the demo's place): it opens paused on its first step. The scrubber's own keys (fzgx/host.h
 * KeyPause | KeyFirst, taken at its next frame: scrub_move.cpp Wishes): the memory goes back to before the race's first
 * step from the play position's own log and the picture stands there, as after Home and Space. A replay with no
 * scrubber (a course whose drawing feeds the step) takes no keys and plays on. APP_REPLAY_OPEN=playing (a test): as
 * before, it plays from its GO. */
void app_replays_at_go(void)
{
    static int playing = -1;
    if (playing < 0) {
        const char *e = getenv("APP_REPLAY_OPEN");
        playing = e && !strcmp(e, "playing");
    }
    if (!S.asked || S.at_go)
        return;
    S.at_go = 1;
    if (playing) {
        app_say("replays: %s at its GO: APP_REPLAY_OPEN=playing, it plays on", S.path);
        return;
    }
    app_core_replay_keys(1u | 8u);   /* KeyPause | KeyFirst */
    app_say("replays: %s at its GO: the scrubber is asked to stand on the race's first step (it opens paused)", S.path);
}
/* the replay row's cut (app_direct.c THE ONE START), each frame of the shown demo while the replay is behind it, given the
 * world change's answer `change` (0 not yet, 1 now, -1 none can be drawn); `ready`: it waits at its GO, warmed. 1: the
 * cut may be asked. The menu keeps the picture first and lays it once (S.covered: the copy made a
 * frame before the cut is the one that comes over the new race, menu.c cw_overlay's finding); where no menu draws
 * (a run without one), KEEP_FRAMES frames on */
enum { KEEP_FRAMES = 4 };
int app_replays_cut_ok(int change, int ready)
{
    if (!S.asked || !S.behind || S.start != MR_START_HELD)
        return change != 0;
    /* (the world change, its row's in app_direct.c THE ONE START: begun (0 its cut not yet, 1 now); the menu keeps no
     * picture, S.keep never set; Back no longer lets it go once it runs) */
    if (change >= 0 && !S.keep) {
        if (!S.sl)
            app_say("replays: %s starts as a scene load (the menu's world out, the replay built in)", S.path);
        S.sl = 1;
        return change;
    }
    /* (none can be drawn: the menu keeps the picture first and lays it once) */
    if (!ready)
        return 0;
    if (!S.keep) {
        S.keep = 1, S.keep_frames = 0;
        return 0;
    }
    return S.covered || ++S.keep_frames > KEEP_FRAMES;
}
/* (app_core.cpp app_present_draw: the frames under the cover, once it is on the screen, draw and copy nothing, and
 * app_os.c runs no worker of theirs; but not on a course whose drawing feeds the step: the facts table's
 * DRAWING_FEEDS_STEP, course 41, whose drawing places scenery with a collider the step reads: core present.cpp) */
/* (only a replay set up in the demo's place: one that readied itself behind the demo is past its GO at its cut, and
 * its first frames are drawn under the kept picture: S.behind) */
int app_replays_start_unseen(void)
{
    return S.start == MR_START_HELD && S.covered && !S.behind && !app_direct_race_behind() &&
           !SIM_DRAWING_FEEDS_STEP(sim_img_race(SIM_IMG_RACE_COURSE));
}
void app_replays_start_seen(void)
{
    if (S.start == MR_START_BACK)
        S.start = MR_START_NONE;
}
static void start_frame(void)
{
    if (S.start == MR_START_HELD)
        S.start_frames++;
    if (S.start != MR_START_HELD || !S.asked || !app_core_menu_replay())
        return;
    if (!app_core_replay_held()) {
        app_core_replay_view cv;
        if (app_core_replay(&cv)) {
            S.start = MR_START_SHOWN;
            app_replays_at_go();   /* (a replay set up in the demo's place: asked here; behind the demo, at its GO) */
            app_say("replays: %s opens at GO (step %u shown, %s): its start ran %s, %.2f s and %u frames from PLAY", S.path,
                    cv.played, cv.standing ? "standing" : "playing", S.behind ? "behind the demo" : "unseen",
                    wall_s() - S.start_at, S.start_frames);
        }
    }
}

int app_replays_quit(void) { return S.quitting; }

/* A key of the window's goes down while a replay plays (app_window.c, each key-down message; `repeat`: the system's
 * repeat of a key held): the scrubber's keys as the recomp's window had them (the core's table: Space pauses or plays,
 * Left and Right five seconds back and on, Home and End the start and the end, the full stop and the comma a frame on
 * and back; the arrows, the full stop and the comma repeat). The brackets take the racer before and after in the race
 * order and Up and Down the camera kind, as the D-pad (the core's own bracket keys go by seat number). Taken at the
 * next frame. Nothing while the start is covered or the replay leaves. */
void app_replays_key(unsigned vk, int repeat)
{
    if (!S.playing || S.leaving || S.start == MR_START_HELD)
        return;
    if (vk == 0xDB || vk == 0xDD) {           /* [ and ] */
        if (!repeat)
            S.key_racer = vk == 0xDD ? 1 : -1;
    } else if (vk == 0x26 || vk == 0x28) {    /* Up and Down */
        if (!repeat)
            S.key_kind = vk == 0x28 ? 1 : -1;
    } else
        S.keys |= app_core_replay_key(vk, repeat);
}

/* the script's word for this frame (as app_pause.c's) */
static int script_word(char *word, size_t n, long *arg)
{
    if (!S.script_read)
        S.script = getenv("APP_REPLAYS_SCRIPT"), S.script_read = 1;
    for (const char *p = S.script; p && *p;) {
        char *end;
        const unsigned long f = strtoul(p, &end, 0);
        const char *next = strchr(p, ',');
        if (*end == ':' && f == S.frames) {
            const char *w = end + 1;
            size_t k = 0;
            while (w[k] && w[k] != ',' && w[k] != ':' && k + 1 < n)
                word[k] = w[k], k++;
            word[k] = 0;
            *arg = w[k] == ':' ? strtol(w + k + 1, NULL, 0) : 0;
            return 1;
        }
        p = next ? next + 1 : NULL;
    }
    return 0;
}

/* Leaving as a scene load (WORLDS.md 12; app_direct.c "The way back as a world change", app_direct_way_back_ask):
 * asked once, where the replay begins to leave. 1 while the way back has it: no hand-back is set (S.quitting stays 0, so
 * app_step.c's hand-back never runs for it), a standing scrubber is not played (it stands, drawn, as it was), and the
 * core's race ends at the way back's cut (app_replays_back then). 0: the hand-back as before, also when the way back was
 * asked and let go (the demo's next race not ready in time) */
int app_direct_way_back_replay(void);
static int way_back(uint32_t played)
{
    if (!S.wb_asked) {
        S.wb_asked = 1;
        S.wb = app_direct_way_back_ask(APP_WB_REPLAY);
        if (S.wb)
            app_say("replays: B at step %u: the replay leaves as a scene load (the way back)", played);
    }
    if (S.wb && !app_direct_way_back_replay()) {
        S.wb = 0;
        app_say("replays: the way back was let go at step %u: the replay hands back as before", played);
    }
    return S.wb;
}

/* the core's view (the bar, the spectator controls' show) as the drawing takes it */
static void view_of(const app_core_replay_view *cv, mrb_view *v)
{
    memset(v, 0, sizeof *v);
    v->first = cv->first, v->last = cv->last, v->played = cv->played, v->buffered = cv->buffered;
    v->standing = cv->standing, v->end_known = cv->end_known, v->heard = cv->heard, v->laps = cv->laps;
    memcpy(v->lap_at, cv->lap_at, sizeof v->lap_at);
    v->go = cv->go, v->spec_on = cv->spec_on, v->view = cv->view, v->follow = cv->follow, v->how = cv->how, v->kind = cv->kind;
    v->kinds = cv->kinds;
    v->kind_chosen = cv->kind_chosen, v->lap = cv->lap, v->race_laps = cv->race_laps, v->speed = cv->speed;
    memcpy(v->machine, cv->machine, sizeof v->machine);
    v->count = cv->count;
    for (uint32_t i = 0; i < cv->count && i < 30; i++) {
        const app_core_replay_racer *r = &cv->rows[i];
        mrb_racer *o = &v->rows[i];
        o->seat = r->seat, o->rank = r->rank, o->laps = r->laps, o->out = r->out, o->finished = r->finished;
        o->pickable = r->pickable;
        o->colour = r->colour, o->gap_kind = r->gap_kind, o->gap_ms = r->gap_ms, o->gap_laps = r->gap_laps;
        memcpy(o->name, r->name, sizeof o->name);
    }
}

/* a replay of the Replays page plays, its bar up (app_padowner.c: the arrangement whose B, keys and pointer are the bar's) */
int app_replays_bar_on(void)
{
    app_core_replay_view cv;
    return app_core_menu_replay() && app_core_replay(&cv);
}
/* Each frame of the menu (app_menu.c app_menu_frame): while a replay of the page plays, its bar to the drawing and B
 * taken; `held` the bar's share of the buttons (app_padowner.c: B, the window's keys and the pointer) */
void app_replays_frame(uint32_t held, double dt)
{
    app_core_replay_view cv;
    S.now += dt > 0 && dt < 0.25 ? dt : 1.0 / 60.0;
    open_frame(dt > 0 && dt < 0.25 ? dt : 1.0 / 60.0);
    start_frame();
    if (!app_core_menu_replay() || !app_core_replay(&cv)) {
        /* a live race the local racer watches (finished or out, the race still on): the observer's parts with no bar */
        static int watching;
        if (!app_core_menu_replay() && app_core_watch(&cv)) {
            mrb_view v;
            view_of(&cv, &v);
            v.live = 1;
            /* the pointer over the observer's parts: a racer or a camera kind asked, to the same controls */
            mrb_ask ask;
            if (watching && mrb_asked(&ask) && (ask.follow != 0xFFFFFFFFu || ask.kind >= 0)) {
                app_core_replay_click(ask.follow, ask.kind);
                app_say("replays: a live race watched: the pointer asked%s%s", ask.follow != 0xFFFFFFFFu ? " a racer" : "",
                        ask.kind >= 0 ? " a camera kind" : "");
            }
            mrb_set(&v, S.now);
            if (!watching)
                app_say("replays: a live race watched: the observer's parts shown (%u racers, racer %u followed)", cv.count, cv.follow);
            watching = 1;
            return;
        }
        /* no replay of the page and no watched race running: the bar is off, every frame, whatever way the replay
         * ended. (Until 11-28 it was cleared only while S.playing stood; app_replays_back, at the race's hand-back
         * (app_menu_race_shown(0)), clears S.playing BEFORE this frame's call, so a replay left through the menu kept
         * its bar, its pointer and its live flags over every race after it: the owner's Practice rewind view.) The
         * rule: the bar's view follows what the core runs, asked at each call of this frame function, never a flag
         * of ours (menu_replays.h mrb_set). A replay still running whose view the core does not give this frame
         * keeps its bar (no flicker). */
        if (!app_core_menu_replay())
            mrb_set(NULL, S.now);
        watching = 0;
        return;
    }
    if (!S.playing) {
        S.playing = 1, S.frames = 0, S.keys_was = held;
        S.race_at = 0, S.buffered_said = 0;
        app_say("replays: %s plays: steps %u to %u%s", S.path, cv.first, cv.last, cv.end_known ? "" : " (its end not yet found)");
    }
    /* (the log: each change of the racer followed, whoever made it) */
    if (cv.spec_on && cv.follow != S.follow_was) {
        if (S.frames)
            app_say("replays: the racer followed is seat %u, from seat %u (frame %u, step %u shown)", cv.follow, S.follow_was,
                    S.frames, cv.played);
        S.follow_was = cv.follow;
    }
    /* (the log: the front edge while the rest of the race is simulated ahead of the picture, the core's scrubber: once
     * a second from the race's first frame (before it the bar is one step long: the start, run unseen), and once when
     * the whole replay is buffered and any step of it can be shown at once) */
    if (!S.buffered_said && cv.last > cv.first + 1) {
        if (S.race_at == 0)
            S.race_at = wall_s(), S.race_frame = S.frames;
        const uint32_t f = S.frames - S.race_frame;
        if (cv.end_known) {
            S.buffered_said = 1;
            app_say("replays: the whole replay is buffered (steps %u to %u) %.1f s and %u frames after its first picture (step %u shown)",
                    cv.first, cv.last, wall_s() - S.race_at, f, cv.played);
        } else if (f % 60 == 0)
            app_say("replays: buffering: the front edge at step %u of %u recorded, step %u shown (%.1f s and %u frames after the first picture)",
                    cv.buffered, cv.last, cv.played, wall_s() - S.race_at, f);
    }
    char word[16];
    long arg = 0;
    const int scripted = script_word(word, sizeof word, &arg);
    S.frames++;
    if (scripted) {
        app_say("replays: the script at its frame %u: %s %ld (step %u shown, %s)", S.frames - 1, word, arg, cv.played,
                cv.standing ? "standing" : "playing");
        if (!strcmp(word, "keys"))
            app_core_replay_keys((uint32_t)arg);
        if (!strcmp(word, "key"))
            app_replays_key((unsigned)arg, 0);
    }
    /* the window's keys (app_replays_key) */
    if (S.keys || S.key_racer || S.key_kind) {
        const uint32_t follow = S.key_racer ? mrb_racer_by(S.key_racer) : 0xFFFFFFFFu;
        const int kind = S.key_kind ? mrb_kind_by(S.key_kind) : -1;
        app_say("replays: the keyboard at frame %u: the scrubber's keys %#x%s%s (step %u shown)", S.frames - 1, S.keys,
                S.key_racer ? ", a racer" : "", S.key_kind ? ", a camera kind" : "", cv.played);
        if (S.keys)
            app_core_replay_keys(S.keys);
        if (follow != 0xFFFFFFFFu || kind >= 0)
            app_core_replay_click(follow, kind);
        S.keys = 0, S.key_racer = S.key_kind = 0;
    }
    /* B (the pad's, the window's Esc): back to the Replays page */
    const uint32_t pressed = held & ~S.keys_was;
    S.keys_was = held;
    if (!S.leaving && ((pressed & MENU_BTN_BACK) || (scripted && !strcmp(word, "back")))) {
        S.leaving = 1;
        app_say("replays: B at step %u: the replay hands back to the Replays page", cv.played);
    }
    /* START (the pad's: app_padowner.c R_REPLAY): Music On / Off, as the M key anywhere (app_music.h), told by the notice */
    if (!S.leaving && (pressed & MENU_BTN_START))
        app_music_set(!app_music_on(), 1, "the replay viewer's START");
    /* the bar's pointer (menu_replaybar.c): what it asked since the last frame, to the core's own controls; nothing
     * while the start is still covered (a second click of the PLAY that started it would pause a replay nobody sees) */
    mrb_ask ask;
    if (mrb_asked(&ask) && !S.leaving && S.start != MR_START_HELD) {
        if (ask.pause)
            app_core_replay_keys(1u);   /* KeyPause */
        if (ask.follow != 0xFFFFFFFFu || ask.kind >= 0)
            app_core_replay_click(ask.follow, ask.kind);
        if (ask.scrub != 0xFFFFFFFFu)
            app_core_replay_scrub(ask.scrub);
        if (ask.music)
            app_music_set(!app_music_on(), 1, "the replay viewer's Music");
        if (ask.scrub == 0xFFFFFFFFu || !S.scrubbing)
            app_say("replays: the pointer at frame %u:%s%s%s%s%s%s (step %u shown)", S.frames - 1, ask.pause ? " pause or play" : "",
                    ask.leave ? " back" : "", ask.follow != 0xFFFFFFFFu ? " a racer" : "",
                    ask.kind >= 0 ? " a camera kind" : "", ask.scrub != 0xFFFFFFFFu ? " the bar held" : "",
                    ask.music ? " Music" : "", cv.played);
        if (ask.leave) {
            S.leaving = 1;
            app_say("replays: Back clicked at step %u: the replay hands back to the Replays page", cv.played);
        }
    }
    if (S.scrubbing && ask.scrub == 0xFFFFFFFFu)
        app_say("replays: the bar let go at step %u", cv.played);
    S.scrubbing = ask.scrub != 0xFFFFFFFFu && !S.leaving && S.start != MR_START_HELD;
    if (S.leaving && !S.quitting && way_back(cv.played)) {
        /* (the way back as a scene load has the replay: it plays on, or stands, drawn, until its cut; its camera put in) */
        void menu_change_apply(void);   /* menu.c "THE ONE CAMERA PLANNER's readers" */
        menu_change_apply();
    } else if (S.leaving && !S.quitting) {
        if (cv.standing)
            app_core_replay_keys(1u);   /* KeyPause: the scrubber runs again (a standing one puts its memory back) */
        else
            S.quitting = 1;
    }
    mrb_view v;
    view_of(&cv, &v);
    snprintf(v.course, sizeof v.course, "%s", S.course);
    v.leaving = S.leaving;
    mrb_set(&v, S.now);
}
