/* app_pause.c: our pause menu over a practice (Solo's race, a practice launch file): the program's side of it
 * (menu/menu_pause.c draws it and reads its buttons; menu/README.md "The pause menu").
 *
 * The race stands the core's way and nothing else's: Start reaches the game's pad and the core's practice pauses
 * (practice_session.cpp: each displayed frame puts the memory back before the step shown and runs it again silently,
 * so the picture is that moment's, drawn whole). Once the core says it stands paused (app_core_practice), the menu
 * opens and takes the pad (app_padowner.c R_PAUSE: the game reads it at rest, so neither the stick nor Start reaches the
 * core's own scrub and resume). Its choices go to the core: the timeline's moment as the scrubber bar's
 * (Host::ReplayScrub), CONTINUE and RETRY as its resume (Host::PracticeAsk); QUIT hands the race back to the menu by
 * the hand-back a finished race takes (app_step.c). Nothing here writes the game's memory.
 *
 *   CONTINUE   the core's resume: its second of countdown on the picture (the figure drawn by menu_pause.c), then
 *              the race runs on from the moment shown (a branch when it is earlier than the present)
 *   RETRY      the race's first moment (the race phase's first step: the countdown) and on at once, when the rewind
 *              still reaches it; else, in a race from the menu, the race handed back and asked again as the RETRY
 *              of the page after a race does
 *   REWIND     the timeline (left and right, L and R, the pointer's drag); A goes on from the moment shown
 *   QUIT       a race from the menu: back to the menu (the core resumes at once, unheard and with the pad at rest,
 *              under the hand-back's fade); a practice launch file: the program ends, as the recomp's practice does
 *
 * Over a race of the lobby (app_core_online_shown: raced or watched here, past its catch-up) the race never stands: START
 * (or the window's Esc) opens the menu's live form, CONTINUE and LEAVE RACE, and the race goes on beneath it, the pad
 * at rest for the game while it is up (the seat's machine rolls on unsteered). LEAVE RACE hands the race back to the
 * menu as QUIT does: its core's end then says whether the racer raced (session.cpp Shutdown, EXIT_LEFT_RACING), and the
 * lobby keeps that race for a rejoin (net_lobby.h app_lobby_race_over), as the launcher kept a game closed in its race.
 *
 * Tests: APP_PAUSE_SCRIPT="F:WORD,..." at this unit's frame F (from the first frame a practice tells its bar): start
 * (Start on the game's pad: the core pauses), back:N / ahead:N / to:STEP (the timeline), continue, retry, quit,
 * here (A on REWIND), row:N (the focus to the row whose id is N: menu_pause.h MPZ_ROW_*), save / load (D-pad right /
 * left on the game's pad: the practice's saved moment). Each action is said in the log ("pause: ..."). Over a race of the lobby F counts the frames a race of
 * the lobby was shown, every one of the process's: start (the menu opens), continue, leave (LEAVE RACE), row:N.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_music.h"   /* Music On / Off: the pause menu's MUSIC */
#include "app_core.h"
#include "app_sceneload.h"
#include "app_rt.h"
#include "app_input.h"
#include "menu.h"
#include "menu_pause.h"
#include "menu_lobby.h"
#include "app_padowner.h"
#include "sim_image.h"

void app_pad_press(uint16_t buttons);   /* app_pad.c */
uint32_t app_pad_owner_keys_of(int owner);   /* app_padowner.c: the window's keys an owner takes now */
extern const char *app_menu_script;     /* app_menu.c: a test's menu script */

static struct {
    int on;               /* a practice tells its bar */
    int open;             /* the menu is up (the core stands paused) */
    int quitting;         /* QUIT taken: the race hands back */
    int retry_menu;       /* RETRY out of the rewind's reach: asked again from the page after the race */
    int kept;             /* the menu kept up after QUIT while the way back as a scene load has the race (mpz_keep) */
    int shutting;         /* the menu closing after the retry past the reach took the race (no practice to update it) */
    uint32_t race_first;  /* the rewind's first moment as the practice began (the race phase's first step) */
    uint32_t frames;      /* frames since the practice told its first bar (the script's clock) */
    double now;
    uint32_t keys_was;
    const char *script;
    int script_read;
} S;

/* the live form's (a race of the lobby: app_live_frame below) */
static struct {
    int on;               /* a race of the lobby is shown */
    int open;             /* the menu is up (the race goes on) */
    int quitting;         /* LEAVE RACE taken: the race hands back */
    uint32_t held_was, keys_was;
} L;
static uint32_t s_live_frames;   /* frames a race of the lobby was shown, every one of them (the script's clock: one
                                  * script for the process, so a rejoined race does not play it again) */

/* the player's pad (port 1) in a practice: a drop mid-race pauses it, the menu showing that pad (mpz_view.pad_*) */
static struct {
    char dev[160];  /* port 1's controller device while the player had it ("" none, or the adapter's) */
    int was;        /* the player had port 1's device last frame */
    int kb;         /* the player drives with the keyboard (port 1's at the race's start) */
    int kind;       /* its kind while it was there (menu_ctl.h MCTL_*) */
    int dropped;    /* the menu is up for a drop: the pad drawn until it closes */
} PD;
/* the app in the background (L-ANDROID.7: Android's home key, a call; app_window_sdl.c from SDL's
 * SDL_EVENT_DID_ENTER_BACKGROUND / WILL_ENTER_FOREGROUND): a practice pauses as for a dropped pad (the core's own
 * pause: a paused race is the straight race, P4); a race of the lobby goes on with the pad at rest */
static int s_background, s_background_seen;
void app_pause_background(int on)
{
    if (on != s_background)
        app_say("pause: the app %s the background", on ? "goes to" : "comes back from");
    s_background = on != 0;
}
int app_pause_in_background(void) { return s_background; }

static int retry_on(void);   /* ("The retry as a scene load" below) */
int app_pause_owns_pad(void) { return S.open || S.quitting || L.open || L.quitting || retry_on(); }
int app_direct_retry_far_lost(void);   /* app_direct.c "The retry past the reach as one load": its race lost: hand back */
int app_pause_quit(void) { return S.quitting || app_direct_retry_far_lost(); }
/* LEAVE RACE taken over a race of the lobby: the race is left (app_direct_leave_asked: the way back APP_WB_LEAVE) */
int app_pause_leave(void) { return L.quitting; }
int app_pause_open(void) { return S.open || L.open; }
/* RETRY out of the rewind's reach: once, to the page after the race (app_menu.c, as the menu comes back) */
int app_pause_take_retry(void)
{
    const int r = S.retry_menu;
    S.retry_menu = 0;
    return r;
}
/* app_direct.c "The retry past the reach as one load": taken there (0), or handed to the page after the race after all (1) */
void app_pause_retry_set(int on) { S.retry_menu = on; }

static void quit(const char *why)
{
    if (app_core_menu_race()) {
        S.quitting = 1;
        if (app_direct_way_back_ask(APP_WB_QUIT)) {   /* app_direct.c "The way back as a world change" */   /* (the race stands until the demo is ready behind it; app_direct.c resumes it) */
            mpz_keep(S.now), S.kept = 1;   /* (up, as QUIT left it, until the way out takes it with the race's HUD) */
            app_say("pause: %s: the race stands; the way back to the menu is a scene load", why);
            return;
        }
        app_core_practice_resume(1);   /* (the core must stop putting the memory back for the hand-back to run) */
        app_say("pause: %s: the race hands back to the menu", why);
    } else {
        void app_core_ask_stop(void);
        app_core_ask_stop();
        app_say("pause: %s: a practice from a launch file: the program ends", why);
    }
}

/* ---- The retry as a scene load (WORLDS.md entry 13; app_sceneload.c "The retry"; menu.c "The retry's camera"; HOST.md P) ----
 * RETRY within the rewind's reach, in a race of the menu's with the scene load on (app_sceneload_wanted): the jump to the
 * race's first moment is a scene load's cut, with the retry's own quick timing (app_sceneload.c, the owner 2026-11-19: "Just
 * make it happen quicker"). The race stands as the pause left it (the core paused: no resume yet), the pause menu kept up
 * as RETRY left it (mpz_keep: drawn, takes nothing) while the hud word takes it out with the race's HUD, the camera swung
 * to the first moment's (menu.c), the old world pulled back in; at OUT's end, at the start of the cut's own frame, the
 * plain RETRY itself: the core's seek to the race's first moment and its resume at once (the core takes both at its hook in
 * that frame: the step run in it is the race's first, step race_first + 1, the GO; the countdown is no part of the rewind),
 * so the race runs from the cut on, the player driving under the build; the HUD held until the build is whole
 * (the scene load's HUD word: app_hud.c's one answer, as a race start's) and faded in from there. The race's memory is the core's throughout: the stand,
 * the seek and the resume are its own, the camera of ours only in the stood steps before the jump (whose memory the jump
 * puts back). It is the one world change (app_sceneload.h app_world_change: APP_WORLD_SAME, the quicker load). Not for a
 * practice from a launch file, nothing drawn (Classic, headless), a race of the lobby: the plain RETRY. The next frame
 * checks the core runs (else a FAULT line and the resume asked again). */
void menu_retry_first(int which), menu_change_apply(void);   /* menu.c "THE ONE CAMERA PLANNER's readers" (begun, cut and dropped
                                                             * by the world change) */
uint64_t app_frame_number(void);
static struct {
    int on;               /* 1 OUT, the race standing as the pause left it */
    int check;            /* the frame after the cut: the core runs the race (said) */
    int first_taken;      /* the race's first moment's camera taken (menu_retry_first 0; 2: its next step's too) */
    int building;         /* from the cut until the build is whole (the scene load's HUD word no longer 0) */
    uint32_t to;          /* the step the race runs from at the jump */
    uint64_t f[2];        /* (the frames: RETRY, the cut; for the log) */
} R;
static int retry_on(void) { return R.on != 0; }
/* RETRY within the reach: 1 when it is a scene load (the race stands: nothing asked of the core yet) */
static int retry_ask(void)
{
    if (R.on || !app_core_menu_race() || app_core_online_shown() || !app_sceneload_wanted())
        return 0;
    memset(R.f, 0, sizeof R.f);
    R.on = 1, R.check = 0, R.to = S.race_first + 1, R.f[0] = app_frame_number();
    mpz_keep(S.now), S.kept = 1;   /* (up, as RETRY left it, until the hud word takes it with the race's HUD) */
    app_world_change(APP_WORLD_SAME, -1, APP_WHOLE_BY_QUICK, 1);   /* (begins: the way out on the race standing, its camera too) */
    app_say("pause: RETRY: a scene load: the race stands while its world is pulled back in; the jump to its first moment "
            "(step %u) at the way out's end, the race running from it (frame %llu)", R.to, (unsigned long long)R.f[0]);
    return 1;
}
/* each frame of a practice while the retry's way out runs (app_pause_frame, at the frame's start, before the core's hook):
 * the buttons left for the menu, none. The core takes a seek and a resume asked here at its hook in this same frame (run
 * rt-01: a seek asked at frame 1709 drawn in 1709), so the jump is asked in the cut's own frame and the cut made with it */
static void retry_frame(mpz_view *v)
{
    double seek;
    if (app_world_change(APP_WORLD_SAME, -1, APP_WHOLE_BY_QUICK, 1) == 1) {
        app_core_practice_seek(S.race_first);
        app_core_practice_resume(1);   /* (the plain RETRY's own two asks, in one frame) */
        app_world_change_cut();
        R.building = 1;
        if (S.kept)
            mpz_close(S.now), S.kept = 0;
        R.on = 0, R.check = 1, R.f[1] = app_frame_number();
        app_say("pause: RETRY: the jump to the race's first moment and the race running from it, asked in the cut's frame %llu "
                "(RETRY at %llu)", (unsigned long long)R.f[1], (unsigned long long)R.f[0]);
    } else
        menu_change_apply();   /* (the way out's stood steps run no camera task: our camera put in for the frame's draws) */
    mpz_update(S.now, 0, v, &seek);   /* (the menu kept up until the cut: drawn, nothing taken) */
}
/* the frames after the cut (app_pause_frame, the retry's way out over): the check, and the build's end */
static void retry_after(const app_core_practice_view *cv)
{
    if (R.building && app_sceneload_hud_word() != 0)
        R.building = 0;   /* (whole: the HUD fades in, app_hud.c) */
    if (R.check) {
        R.check = 0;
        if (cv->paused) {
            app_say("pause: RETRY: FAULT: the race still stands the frame after the cut (step %u shown): its resume asked again",
                    cv->shown);
            app_core_practice_resume(1);
        } else
            app_say("pause: RETRY: the race runs from its first moment since the cut's frame %llu (step %u now)",
                    (unsigned long long)R.f[1], cv->shown);
    }
}

/* ---- THE RETRY (render1-vk147, one-way-inventory.md 3): ONE decision, its outcomes as rows ----
 * RETRY on the pause menu of a practice decides here, once, what it is; nothing else picks a retry's way:
 *   SAME     the rewind reaches the race's start: the jump to its first moment. With a scene load drawn it is the world
 *            change APP_WORLD_SAME (retry_ask: the race stands, the way out, the jump at the cut); with none drawn, at once
 *   AGAIN    past the reach, a race of the menu's with a second race possible (app_direct.c "The retry past the reach as
 *            one load"): the same race anew behind the race standing, the world change APP_WORLD_AGAIN
 *   MENU     past the reach otherwise (no second race, a scene load not drawn, the course intro shown ...): QUIT's way back
 *            to the menu, the page after the race taking RETRY as it comes back (S.retry_menu; also AGAIN's fallback when
 *            its race is lost after the hand-over: app_pause_retry_set)
 *   (none)   a practice from a launch file past the reach: refused, the menu itself says why (mpz_view.retry_off) */
enum { RETRY_SAME, RETRY_AGAIN, RETRY_MENU, RETRY_NONE };
static const char *const RETRY_ROWS[] = {"SAME (the jump to its first moment)", "AGAIN (the same race anew behind it)",
                                         "MENU (the way back, then the page after's RETRY)", "none (refused)"};
static void retry(const app_core_practice_view *cv)
{
    int app_direct_retry_far_ask(void);   /* app_direct.c: 1 the same race is asked behind (the race stands) */
    const int row = cv->first == S.race_first ? RETRY_SAME : !app_core_menu_race() ? RETRY_NONE
                  : app_direct_retry_far_ask() ? RETRY_AGAIN : RETRY_MENU;
    app_say("pause: RETRY: %s (the race's start at step %u, the rewind's reach from %u)", RETRY_ROWS[row], S.race_first, cv->first);
    switch (row) {
    case RETRY_SAME:
        if (retry_ask())
            return;
        app_core_practice_seek(S.race_first);
        app_core_practice_resume(1);
        app_say("pause: RETRY: the race from its first moment, step %u, at once (no scene load drawn)", S.race_first);
        return;
    case RETRY_AGAIN:
        S.quitting = 1, S.retry_menu = 1;   /* (MENU again only if its race is lost: app_direct.c retry_far_lose) */
        mpz_keep(S.now), S.kept = 1;        /* (up, as RETRY left it, until the way out takes it with the race's HUD) */
        app_say("pause: RETRY past the rewind's reach: the race stands; the same race is readied behind it: one scene load");
        return;
    case RETRY_MENU:
        S.retry_menu = 1;
        quit("RETRY past the rewind's reach");
        return;
    default:
        return;
    }
}

static void act(int what, const app_core_practice_view *cv)
{
    if (what == MPZ_CONTINUE) {
        app_core_practice_resume(0);
        app_say("pause: CONTINUE from step %u (the present %u): the core's countdown, then the race runs on", cv->shown, cv->front);
    } else if (what == MPZ_RETRY)
        retry(cv);
    else if (what == MPZ_QUIT)
        quit("QUIT");
}

/* the script's word for frame `frames`, if any: 1 when one was taken (*word, *arg) */
static int script_word(uint32_t frames, char *word, size_t n, long *arg)
{
    if (!S.script_read)
        S.script = getenv("APP_PAUSE_SCRIPT"), S.script_read = 1;
    for (const char *p = S.script; p && *p;) {
        char *end;
        const unsigned long f = strtoul(p, &end, 0);
        const char *next = strchr(p, ',');
        if (*end == ':' && f == frames) {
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

/* Each frame of the menu (app_menu.c app_menu_frame, before the menu takes its buttons): `held` the pause menu's share of
 * the buttons (app_padowner.c: the whole of them while it is up, START and Esc over a race of the lobby) */
static void app_live_frame(uint32_t held, int shown);
void app_pause_frame(uint32_t held, double dt)
{
    app_core_practice_view cv;
    const int on = app_core_practice(&cv);
    S.now += dt > 0 && dt < 0.25 ? dt : 1.0 / 60.0;
    {
        const int shown = !on && app_core_online_shown();
        if (shown || L.on) {
            app_live_frame(held, shown);
            return;
        }
    }
    if (!on) {
        if (R.on || R.building)   /* (the practice gone under a retry: let go) */
            app_world_change_drop(), R.on = 0, R.check = 0, R.building = 0;
        if (S.open || S.kept)
            mpz_close(S.now), S.open = 0, S.kept = 0;
        if (S.on)   /* (the practice over, by QUIT or the retry past the reach: no practice updates the menu after it) */
            S.shutting = 1;
        if (S.shutting) {   /* (... so the menu's close runs on its own clock here, until it is gone: mpz_now is mpz_update's,
                             * which the next replay or race draws it by) */
            double seek;
            mpz_update(S.now, 0, NULL, &seek);
            S.shutting = mpz_shown(S.now);
        }
        if (S.on)
            app_say("pause: the practice is over (its bar gone)%s", S.quitting ? ": the quit is done" : "");
        S.on = 0, S.quitting = 0;
        return;
    }
    if (!S.on) {
        S.on = 1, S.frames = 0, S.race_first = cv.first, S.quitting = 0, R.first_taken = 0;
        PD.was = app_input_port_connected(0), PD.dropped = 0, PD.dev[0] = 0, PD.kb = app_input_port_keyboard(0);
        app_say("pause: a practice tells its bar: the race's first moment step %u; START opens the pause menu", cv.first);
    }
    mpz_view v;
    memset(&v, 0, sizeof v);
    v.first = cv.first, v.front = cv.front, v.shown = cv.shown, v.figure = cv.figure;
    v.shown_s = (float)app_r32(SIM_CLOCK) / 60.0f;   /* (the memory holds the moment shown: the race clock as the HUD) */
    /* the one save as it is now (out of the reach or past a branch: none), its place along the bar as the bar is now */
    v.can_save = cv.can_save;
    v.save_on = cv.save != 0xFFFFFFFFu && cv.front > cv.first, v.save_at = cv.save;
    if (v.save_on)
        v.save_along = (float)((double)(cv.save > cv.first ? cv.save - cv.first : 0) / (double)(cv.front - cv.first));
    extern const char *app_race_pack_name(void);   /* app_menu.c: the race's stat pack, by its name */
    extern const char *app_balance_label(const char *name);   /* app_balance.h: as shown, "GX Unleashed v5" */
    v.stats = app_balance_label(app_race_pack_name());
    /* RETRY past the rewind's reach in a practice from a launch file: no race to ask again (a race from the menu is) */
    v.retry_off = cv.first != S.race_first && !app_core_menu_race() ? "Too far into the race to go back to its start" : NULL;
    v.music = app_music_on();   /* MUSIC's value (app_music.h) */
    char word[16];
    long arg = 0;
    const int scripted = script_word(S.frames, word, sizeof word, &arg);
    S.frames++;
    if (scripted)
        app_say("pause: the script at its frame %u: %s %ld (step %u shown, %s)", S.frames - 1, word, arg, cv.shown,
                S.open ? "open" : cv.paused ? "paused" : "racing");
    if (scripted && !strcmp(word, "start"))
        app_pad_press(0x1000);   /* Start on the game's pad: the core pauses (or, in its countdown, stands again) */
    else if (scripted && (!strcmp(word, "save") || !strcmp(word, "load")))
        app_pad_press(!strcmp(word, "save") ? 0x0002 : 0x0001);   /* D-pad right saves, left loads (the core's practice) */
    /* the player's pad dropped mid-race (owner rule 2026-11-20: as other games do): Start, the pause menu over it. Gone:
     * the controller device port 1 had is no longer plugged in (a first start's port 1, with no controller settings,
     * follows the devices: it may have another pad or the keyboard already), or the adapter's controller is out */
    {
        static int as_online = -1;   /* APP_TEST_ONLINE_CHIP (app_menu.c): the online chip's test, no pause */
        if (as_online < 0)
            as_online = getenv("APP_TEST_ONLINE_CHIP") != NULL;
        const int conn = app_input_port_connected(0);
        const int live = conn && (!app_input_port_keyboard(0) || PD.kb);
        const int gone = PD.dev[0] ? !app_input_device_plugged(PD.dev) : PD.was && !live;
        if (gone && !as_online) {
            if (!S.open && !S.quitting && cv.heard && !cv.paused) {
                app_pad_press(0x1000);
                app_say("pause: port 1's controller is gone at step %u: the race pauses", cv.shown);
            }
            PD.dropped = 1;
        }
        if (gone)
            PD.dev[0] = 0;
        if (live) {
            if (!PD.was && PD.dropped)
                app_say("pause: port 1 has a controller again (kind %d)", app_input_port_device_kind(0));
            const char *dev = app_input_port_setting(0) == APP_PORT_CONTROLLER ? app_input_port_device(0) : "";
            snprintf(PD.dev, sizeof PD.dev, "%s", dev ? dev : "");
            PD.kind = app_input_port_device_kind(0);
        }
        PD.was = live;
        v.pad_shown = PD.dropped, v.pad_kind = PD.kind, v.pad_out = !live, v.pad_port = 0;
    }
    if (s_background && !s_background_seen && !S.open && !S.quitting && cv.heard && !cv.paused) {
        app_pad_press(0x1000);
        app_say("pause: in the background at step %u: the race pauses", cv.shown);
    }
    s_background_seen = s_background;
    /* the window's Esc in the race: Start, as a PC game's (the pause menu's key: app_padowner.c R_PRACTICE) */
    const uint32_t keys = app_menu_script ? 0 : app_pad_owner_keys_of(PO_PAUSE);
    if (!S.open && !S.quitting && cv.heard && (keys & ~S.keys_was & MENU_BTN_BACK))
        app_pad_press(0x1000);
    S.keys_was = keys;
    if (R.first_taken < 2 && sim_img_control(124) == S.race_first + 1u + (uint32_t)R.first_taken)
        menu_retry_first(R.first_taken), R.first_taken++;   /* (the record and the body as the race's first two steps drew
                                                             * them: the retry's camera and its lead) */
    if (R.on) {
        retry_frame(&v);
        return;
    }
    retry_after(&cv);
    int app_direct_way_back(void);   /* app_direct.c: the way back as a scene load still has the race */
    if (S.kept && !app_direct_way_back())
        mpz_close(S.now), S.kept = 0;   /* (its cut came, or it was thrown away: QUIT's hand-back as before) */
    if (S.quitting) {
        double seek;
        mpz_update(S.now, 0, &v, &seek);
        return;
    }
    if (!S.open && cv.paused && !cv.held) {   /* (the C-stick's rewind stands with no menu: menu.c draws its bar) */
        mpz_open(S.now, &v, held);
        S.open = 1;
        app_say("pause: the core stands paused at step %u (the reach %u to %u): the pause menu opens", cv.shown, cv.first, cv.front);
    } else if (S.open && !cv.paused) {
        mpz_close(S.now), S.open = 0;
        app_say("pause: the core left the pause by itself at step %u: the menu closes", cv.shown);
    }
    if (!S.open) {
        double seek;
        if (cv.held)   /* (the C-stick's countdown: menu.c draws its figure over the timeline, as the drive's) */
            v.figure = 0;
        mpz_update(S.now, 0, &v, &seek);   /* (the drawing's view: the countdown's figure) */
        return;
    }
    if (scripted) {
        if (!strcmp(word, "back") || !strcmp(word, "ahead") || !strcmp(word, "to")) {
            const long to = !strcmp(word, "to") ? arg : (long)cv.shown + (!strcmp(word, "back") ? -arg : arg);
            mpz_set_pos((double)to);
        } else if (!strcmp(word, "continue"))
            held |= MENU_BTN_START;
        else if (!strcmp(word, "here"))
            mpz_choose_row(MPZ_ROW_REWIND), held |= MENU_BTN_OK;
        else if (!strcmp(word, "retry"))
            mpz_choose_row(MPZ_ROW_RETRY), held |= MENU_BTN_OK;
        else if (!strcmp(word, "quit"))
            mpz_choose_row(MPZ_ROW_QUIT), held |= MENU_BTN_OK;
        else if (!strcmp(word, "row"))
            mpz_choose_row((int)arg);
    }
    double seek;
    const int what = mpz_update(S.now, held, &v, &seek);
    if (seek >= 0)
        app_core_practice_seek((uint32_t)seek);
    if (what == MPZ_MUSIC_OFF || what == MPZ_MUSIC_ON) {   /* (MUSIC: the setting, the menu stays up) */
        app_music_set(what == MPZ_MUSIC_ON, 0, "the pause menu");
        return;
    }
    if (what != MPZ_NONE) {
        S.open = 0, PD.dropped = 0;
        act(what, &cv);
    }
}

/* A race of the lobby shown (app_core_online_shown): START or Esc opens the live form (menu_pause.h mpz_view.live), the
 * race going on beneath it; CONTINUE (START, B) closes it; LEAVE RACE hands the race back to the menu (app_step.c, as
 * QUIT on a practice: app_pause_quit). `held`: the pause menu's share (START and Esc over the race, all while it is up;
 * while spectating START is the column's, app_padowner.c R_WATCH, and Esc's tap is this menu's, its hold the column's) */
static void app_live_frame(uint32_t held, int shown)
{
    if (!shown) {
        if (L.open)
            mpz_close(S.now);
        app_say("pause: the race of the lobby is no longer shown%s", L.quitting ? ": LEAVE RACE is done" : "");
        memset(&L, 0, sizeof L);
        return;
    }
    if (!L.on) {
        memset(&L, 0, sizeof L);
        L.on = 1, L.held_was = held;
        app_say("pause: a race of the lobby is shown: START opens the pause menu (CONTINUE, LEAVE RACE; the race goes on)");
    }
    mpz_view v;
    memset(&v, 0, sizeof v);
    v.live = 1;
    v.music = app_music_on();   /* MUSIC's value (app_music.h) */
    v.stats = app_core_race_pack();   /* (the lobby's pack, from the race's match start: never the menu's last race's) */
    char word[16];
    long arg = 0;
    const int scripted = script_word(s_live_frames, word, sizeof word, &arg);
    s_live_frames++;
    if (scripted)
        app_say("pause: the script at its frame %u over the race of the lobby: %s %ld (%s)", s_live_frames - 1, word, arg,
                L.open ? "open" : "racing");
    const uint32_t pressed = held & ~L.held_was;
    L.held_was = held;
    /* the window's Esc: Start, as a PC game's (the pause menu's key; while spectating the column's, its tap this menu's) */
    const uint32_t keys = app_menu_script ? 0 : app_pad_owner_keys_of(ml_watching() ? PO_WATCH : PO_PAUSE);
    int esc = (keys & ~L.keys_was & MENU_BTN_BACK) != 0;
    if (ml_watching())   /* the lobby's watch: Esc / Backspace held is its Leave (menu_lobby.c, the pad's B held); a tap
                          * opens this menu at its release, before the hold is half full */
        esc = (L.keys_was & ~keys & MENU_BTN_BACK) != 0 && !ml_watch_leaving() && ml_watch_hold() < 0.5f;
    L.keys_was = keys;
    double seek;
    if (L.quitting) {
        mpz_update(S.now, 0, &v, &seek);
        return;
    }
    if (!L.open) {
        /* (START is this menu's share only where it is: app_padowner.c; spectating it is the column's, "START Lobby") */
        const int start = (pressed & MENU_BTN_START) != 0;
        if (!(start || esc || (scripted && !strcmp(word, "start")))) {
            mpz_update(S.now, 0, &v, &seek);
            return;
        }
        mpz_open(S.now, &v, held);
        L.open = 1;
        app_say("pause: the pause menu opens over the race of the lobby (it goes on: CONTINUE, LEAVE RACE)");
        return;
    }
    if (scripted) {
        if (!strcmp(word, "continue"))
            held |= MENU_BTN_START;
        else if (!strcmp(word, "leave"))
            mpz_choose_row(MPZ_ROW_QUIT), held |= MENU_BTN_OK;
        else if (!strcmp(word, "row"))
            mpz_choose_row((int)arg);
    }
    const int what = mpz_update(S.now, held, &v, &seek);
    if (what == MPZ_MUSIC_OFF || what == MPZ_MUSIC_ON) {   /* (MUSIC: the setting, the menu stays up, the race goes on) */
        app_music_set(what == MPZ_MUSIC_ON, 0, "the pause menu over a race of the lobby");
        return;
    }
    if (what == MPZ_QUIT) {
        L.quitting = 1;
        app_say("pause: LEAVE RACE: the race of the lobby hands back to the menu (kept for a rejoin while its racer raced)");
    } else if (what == MPZ_CONTINUE)
        app_say("pause: CONTINUE: back to the race of the lobby");
    if (what != MPZ_NONE)
        L.open = 0;
}
