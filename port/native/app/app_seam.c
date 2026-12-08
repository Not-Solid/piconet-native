/* app_seam.c: a race start measured, one line a start in every log (app_seam.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "app_rt.h"
#include "app_seam.h"
#include "gfx.h"
#include "sim_image.h"

enum { IDLE, ASKED, FIRST_SHOWN };
enum { NO_GO_FIELDS = 60 };          /* a start with no countdown: the line's end after its first picture */
enum { GO_CAP_FIELDS = 60 * 60 };    /* ... and a countdown that never comes (a minute) */
static int s_state;
static char s_what[48];
static double s_ask, s_last_picture, s_first, s_gap, s_gap_at;
static double s_wait_sum, s_wait_most;
static const char *s_wait_what = "";
static uint32_t s_unshown, s_fields_after;
static uint64_t s_pictures_at_ask;
static int s_new_race;
static __thread int t_game;

double app_seam_now(void)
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

void app_seam_game_thread(void) { t_game = 1; }
void app_seam_game_thread_set(int on) { t_game = on; }   /* (the shown race's thread from a cut on: app_races.c) */

static void line(const char *end)
{
    const double now = app_seam_now(), span = now - s_ask;
    char first[96];
    if (s_first > 0)
        snprintf(first, sizeof first, "the first picture %.0f ms after the ask", (s_first - s_ask) * 1e3);
    else
        snprintf(first, sizeof first, "no picture of it");
    app_say("start: %s: %s; %u fields showed nothing; the longest picture gap %.1f ms (at %.0f ms); %s %.0f ms at %.0f pictures/s; "
            "the game thread waited %.1f ms in our locks (the longest %.1f ms%s%s)", s_what, first, s_unshown, s_gap * 1e3,
            s_gap_at * 1e3, end, span * 1e3, span > 0 ? (double)(gfx_aurora_pictures() - s_pictures_at_ask) / span : 0.0,
            s_wait_sum * 1e3, s_wait_most * 1e3, s_wait_most > 0 ? ": " : "", s_wait_most > 0 ? s_wait_what : "");
    s_state = IDLE;
}

void app_seam_ask(const char *what)
{
    if (s_state != IDLE)
        line("another start asked after");
    snprintf(s_what, sizeof s_what, "%s", what);
    s_state = ASKED;
    s_ask = app_seam_now();
    if (s_last_picture == 0)
        s_last_picture = s_ask;
    s_first = 0, s_gap = 0, s_gap_at = 0, s_wait_sum = 0, s_wait_most = 0, s_wait_what = "";
    s_unshown = 0, s_fields_after = 0, s_new_race = 0;
    s_pictures_at_ask = gfx_aurora_pictures();
}

void app_seam_new_race(void)
{
    if (s_state == ASKED)
        s_new_race = 1;
}

/* the shown race's frame's parts (app_seam_part) and its waits, for the long frames' line */
enum { PARTS_MAX = 8 };
static struct { const char *what; double s; unsigned n; } s_parts[PARTS_MAX];
static int s_nparts;
static double s_frame_wait, s_frame_wait_most;
static const char *s_frame_wait_what = "";
void app_seam_part(const char *what, double seconds)
{
    if (!t_game || seconds < 0)
        return;
    int i = 0;
    while (i < s_nparts && s_parts[i].what != what)
        i++;
    if (i == s_nparts) {
        if (s_nparts == PARTS_MAX)
            return;
        s_parts[s_nparts].what = what, s_parts[s_nparts].s = 0, s_parts[s_nparts].n = 0, s_nparts++;
    }
    s_parts[i].s += seconds, s_parts[i].n++;
}
void app_seam_parts_take(char *out, unsigned size)
{
    unsigned k = 0;
    out[0] = 0;
#define PT(...) (k += k < size ? (unsigned)snprintf(out + k, size - k, __VA_ARGS__) : 0)
    for (int i = 0; i < s_nparts; i++) {
        PT("%s%s %.1f ms", k ? ", " : "", s_parts[i].what, s_parts[i].s * 1e3);
        if (s_parts[i].n > 1)
            PT(" (%u times)", s_parts[i].n);
    }
    if (s_frame_wait > 0)
        PT("%swaited %.1f ms in our locks (the longest %.1f ms: %s)", k ? ", " : "", s_frame_wait * 1e3, s_frame_wait_most * 1e3,
           s_frame_wait_what);
#undef PT
    s_nparts = 0, s_frame_wait = 0, s_frame_wait_most = 0, s_frame_wait_what = "";
}

void app_seam_waited(const char *what, double seconds)
{
    if (t_game && seconds > 0) {
        s_frame_wait += seconds;
        if (seconds > s_frame_wait_most)
            s_frame_wait_most = seconds, s_frame_wait_what = what;
    }
    if (!t_game || s_state == IDLE || seconds <= 0)
        return;
    s_wait_sum += seconds;
    if (seconds > s_wait_most)
        s_wait_most = seconds, s_wait_what = what;
}

void app_seam_frame(int unshown)
{
    const double now = app_seam_now();
    if (s_state == IDLE) {
        if (!unshown)
            s_last_picture = now;
        return;
    }
    if (unshown) {
        s_unshown++;
    } else {
        const double gap = now - s_last_picture;
        if (gap > s_gap)
            s_gap = gap, s_gap_at = s_last_picture - s_ask;
        s_last_picture = now;
        if (s_state == ASKED && s_new_race)
            s_state = FIRST_SHOWN, s_first = now;
    }
    if (s_state != FIRST_SHOWN)
        return;
    s_fields_after++;
    const int counted = strncmp(s_what, "back", 4) != 0;   /* (the demo's race has no countdown) */
    if (counted && app_r16(SIM_PHASE) == 0x29)
        line("to GO");
    else if (!counted && s_fields_after >= NO_GO_FIELDS)
        line("a second on");
    else if (s_fields_after >= GO_CAP_FIELDS)
        line("no GO within");
}
