/* Piconet TV (app_tv.h). */
/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_tv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_paths.h"
#include "entry_cpu.h"
#include "app_races.h"
#include "../net/net_lobby.h"
#include "../net/tv_feed.h"

void app_say(const char *fmt, ...);
int app_step_demo_running(void);   /* app_step.c: the demo race runs (shown) */
int app_core_online_shown(void);   /* app_core.h: a race of the lobby shown past its catch-up */

static const char *s_url, *s_key_file, *s_state, *s_director = "auto";
static int s_names = 1;
static int s_map, s_tags;            /* --tv-map game, --tv-tags on (off, the clean picture, by default) */
static int s_feed_port = 47920;      /* --tv-feed-port: the live feed's (0 off) */
/* the restart point's limits (app_tv.h): MiB the process holds, hours it has run; 0 off */
static double s_restart_mib = 3072, s_restart_hours = 12;
static double s_music_test_s;   /* --tv-music-test-seconds (a test's) */
static time_t s_t0;   /* (the TV's begin: the hours' clock) */

int app_tv_on(void) { return s_url != NULL; }
const char *app_tv_url(void) { return s_url; }
const char *app_tv_director(void) { return s_url ? s_director : NULL; }
int app_tv_names(void) { return !s_url || s_names; }
double app_tv_music_test_seconds(void) { return s_url ? s_music_test_s : 0; }
int app_tv_map(void) { return s_url && s_map; }
int app_tv_tags(void) { return s_url && s_tags; }
int app_tv_feed_port(void) { return s_url ? s_feed_port : 0; }

int app_tv_words(int argc, char **argv, int *i)
{
    const char *w = argv[*i];
    if (strcmp(w, "--tv") && strcmp(w, "--tv-key-file") && strcmp(w, "--tv-state") && strcmp(w, "--tv-names") &&
        strcmp(w, "--tv-director") && strcmp(w, "--tv-restart-mib") && strcmp(w, "--tv-restart-hours") &&
        strcmp(w, "--tv-music-test-seconds") && strcmp(w, "--tv-map") && strcmp(w, "--tv-tags") && strcmp(w, "--tv-feed-port"))
        return 0;
    if (*i + 1 >= argc) {
        fprintf(stderr, "piconet-native: %s needs its value\n", w);
        return -1;
    }
    const char *v = argv[++*i];
    if (!strcmp(w, "--tv-feed-port")) {
        char *end = NULL;
        const long port = strtol(v, &end, 10);
        if (!end || end == v || *end || port < 0 || port > 65535) {
            fprintf(stderr, "piconet-native: --tv-feed-port takes a port, 1 to 65535, or 0 (no feed), not %s\n", v);
            return -1;
        }
        s_feed_port = (int)port;
        return 1;
    }
    if (!strcmp(w, "--tv-map") || !strcmp(w, "--tv-tags")) {
        const int map = !strcmp(w, "--tv-map");
        if (strcmp(v, "off") && strcmp(v, map ? "game" : "on")) {
            fprintf(stderr, "piconet-native: %s off or %s (not %s)\n", w, map ? "game" : "on", v);
            return -1;
        }
        *(map ? &s_map : &s_tags) = strcmp(v, "off") != 0;
        return 1;
    }
    if (!strcmp(w, "--tv-restart-mib") || !strcmp(w, "--tv-restart-hours") || !strcmp(w, "--tv-music-test-seconds")) {
        char *end = NULL;
        const double x = strtod(v, &end);
        if (!end || end == v || *end || !(x >= 0) || x > 1e7) {
            fprintf(stderr, "piconet-native: %s takes a number, 0 or more (0: off), not %s\n", w, v);
            return -1;
        }
        *(!strcmp(w, "--tv-restart-mib") ? &s_restart_mib : !strcmp(w, "--tv-restart-hours") ? &s_restart_hours : &s_music_test_s) = x;
        return 1;
    }
    if (!strcmp(w, "--tv"))
        s_url = v;
    else if (!strcmp(w, "--tv-key-file"))
        s_key_file = v;
    else if (!strcmp(w, "--tv-state"))
        s_state = v;
    else if (!strcmp(w, "--tv-names")) {
        if (strcmp(v, "on") && strcmp(v, "off")) {
            fprintf(stderr, "piconet-native: --tv-names on or off (not %s)\n", v);
            return -1;
        }
        s_names = !strcmp(v, "on");
    } else {
        if (strcmp(v, "auto") && strcmp(v, "leader") && strcmp(v, "off")) {
            fprintf(stderr, "piconet-native: --tv-director auto, leader or off (not %s)\n", v);
            return -1;
        }
        s_director = v;
    }
    return 1;
}

static int picture_ready(void) { return app_step_demo_running(); }
static int race_shown(void) { return app_core_online_shown(); }
const char *app_music_tv_track(const char **kind);   /* app_music.h */
static const char *APP_LOBBY_PROGCALL music_now(const char **kind) { return app_music_tv_track(kind); }

/* the key's file: its first line, its ends' spaces dropped. 0, or -1 (why in `why`) */
static int key_of_file(const char *path, char *key, size_t n, const char **why)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        *why = "it cannot be opened";
        return -1;
    }
    const size_t got = fread(key, 1, n - 1, f);
    fclose(f);
    key[got] = 0;
    char *end = key + strcspn(key, "\r\n");
    *end = 0;
    while (end > key && (end[-1] == ' ' || end[-1] == '\t'))
        *--end = 0;
    size_t lead = strspn(key, " \t");
    memmove(key, key + lead, strlen(key + lead) + 1);
    if (!key[0]) {
        *why = "its first line is empty";
        return -1;
    }
    return 0;
}

int app_tv_begin(void)
{
    if (!s_url)
        return 0;
    static char key[264];
    int set = 0;
    const char *from;
    if (s_key_file) {
        const char *why = "";
        if (key_of_file(s_key_file, key, sizeof key, &why) != 0) {
            app_say("Piconet TV: the key file %s: %s: not started", s_key_file, why);
            fprintf(stderr, "piconet-native: Piconet TV: the key file %s: %s\n", s_key_file, why);
            return -1;
        }
        from = "the key file";
    } else {
        const char *k = app_start_tv_key(&set);
        if (!k || !k[0]) {
            const char *why = set == 2 ? "PICONET_TV_KEY is longer than a key" : "no --tv-key-file and no PICONET_TV_KEY";
            app_say("Piconet TV: %s: not started (the broadcaster seat takes a key)", why);
            fprintf(stderr, "piconet-native: Piconet TV: %s\n", why);
            return -1;
        }
        snprintf(key, sizeof key, "%s", k);
        from = "PICONET_TV_KEY";
    }
    app_start_tv_key_forget();
    s_t0 = time(NULL);
    /* the live feed for the overlay's race page (net/tv_feed.h): its socket only here, a TV's start */
    if (s_feed_port > 0 && tv_feed_start(s_feed_port) == 0)
        atexit(tv_feed_stop);
    static char state[1100];
    if (s_state)
        snprintf(state, sizeof state, "%s", s_state);
    else if (app_path_file(APP_PATH_PROGRAM, "tv-state.json", 1, state, sizeof state) != 0)
        state[0] = 0;
    app_lobby_tv_ready = picture_ready, app_lobby_tv_shown = race_shown, app_lobby_tv_music = music_now;
    app_lobby_set_tv(key, state, s_names);
    {   /* (the link holds its own copy now) */
        volatile char *p = key;
        for (size_t i = 0; i < sizeof key; i++)
            p[i] = 0;
    }
    app_say("Piconet TV: the server %s, the key from %s (never said), the state file %s, names %s, director %s, the race's "
            "picture clean (our course map %s, the tags over machines %s), the live feed %s%d; started "
            "again at a quiet point past %.0f MiB held or %.1f h run (0: off)%s", s_url, from,
            state[0] ? state : "(none: no folder for it)", s_names ? "on" : "off", s_director, s_map ? "kept: --tv-map game" : "off",
            s_tags ? "kept: --tv-tags on" : "off", s_feed_port ? "on 127.0.0.1:" : "off: --tv-feed-port ", s_feed_port, s_restart_mib, s_restart_hours,
            s_music_test_s > 0 ? "; a test's music: each track cut short (--tv-music-test-seconds)" : "");
    return 0;
}

/* (a clock of whole seconds since the TV's begin: the hours' limit) */
static double since_begin(void) { return s_t0 ? difftime(time(NULL), s_t0) : 0; }

int app_tv_restart_now(void)
{
    static int due_said, done, raced_since_due;
    static time_t looked;
    if (!s_url || done)
        return done;
    const double ran = since_begin();
    const time_t now = time(NULL);
    if (now == looked)
        return 0;   /* (looked once a second) */
    looked = now;
    const double held = s_restart_mib > 0 ? app_races_process_mib() : 0;
    const int over_mib = s_restart_mib > 0 && held >= s_restart_mib;
    const int over_hours = s_restart_hours > 0 && ran >= s_restart_hours * 3600.0;
    if (!over_mib && !over_hours)
        return 0;
    /* (back-to-back races with quick votes leave no quiet point: once a whole race has been watched since the restart
     * came due, the next moment between races takes it) */
    if (app_core_online_shown())
        raced_since_due = 1;
    char why[160] = "";
    char reason[200];
    if (over_mib)
        snprintf(reason, sizeof reason, "the process holds %.0f MiB (the limit %.0f MiB)", held, s_restart_mib);
    else
        snprintf(reason, sizeof reason, "it has run %.1f h (the limit %.1f h)", ran / 3600.0, s_restart_hours);
    if (!app_lobby_tv_quiet(why, (int)sizeof why, raced_since_due)) {
        if (!due_said++)
            app_say("Piconet TV: a restart is due (%s): at the next quiet point (no race running or about to start)", reason);
        return 0;
    }
    app_say("Piconet TV: RESTART NOW: %s; the quiet point: %s; the program ends with exit code %d (the start script "
            "starts it again at once)", reason, why, APP_TV_RESTART_EXIT);
    app_lobby_tv_restarting();
    done = 1;
    return 1;
}
