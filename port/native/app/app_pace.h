/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* app_pace.h: the frame pace's own measure (app_window.c, app_window_sdl.c; handbook/app.md "The frame loop" and
 * "How a thread waits").
 *
 * The Windows pace (59.94 a second) waits on a high-resolution timer for the field less its margin (0.6 ms), then reads
 * the clock until the field's moment with Sleep(0) between reads (a spin); Linux's is one nanosleep, no spin. The
 * margin is what this PC's timer needs: measured 2026-11-21 (the system's timer at 0.5 ms, set by another program;
 * the same at a player's priority) the timer wakes late p50 ~300, p99 620-690, p99.9 890-980 us, uniformly over the
 * first 0.6 ms (no tick phase to aim at), so 1 ms is the p99.9 and the spin ~700 us a field. Aurora's measured rule
 * for its presenter (aurora_present.cpp sleep_then_spin: the latest wake decaying by 1/64 a wait, +50 us) gave a
 * margin of 600 us here and left 12% of the fields past their moment, p99 3.3 ms (1.3%, p99 30 us at 1 ms, the same
 * load): a cost, so the margin stayed. (render1-vk77, A9 / E10, 2026-11-27: the spin was ~0.7 ms of the game thread's CPU a
 * field on the owner's PC: the margin is 100 us now, so a field spins at most ~0.1 ms and ends past its moment by the timer's
 * lateness less 0.1 ms (p50 ~0.2 ms, p99 ~0.6 ms by the 11-21 measure); the schedule keeps its 59.94 (s_next += a field), so
 * no frame drifts.) (render1-vk81, main's ruling: steady frame timing ranks above ~0.6 ms of CPU: the margin is 600 us. Measured
 * 2026-11-27 on the owner's PC, driven race, prio 1, WSL load 1.2-1.6, 3160-3180 fields each: margin 100: spin 5 us a field, the
 * field's end past its moment p50 200 p99 550 us (2696 fields over 10 us); 400: 127 us, p50 10 p99 280 (1004); 500: 207 us,
 * p50 10 p99 170 (362); 600: 298 us, p50 10 p99 80 (96): the lateness of the 1 ms margin (p50 10, p99 ~70) at less than half its
 * spin (~700 us). The test knob APP_PACE_MARGIN_US is gone.) The end line (app_pace_say) gives
 * the wakes' lateness, the time spun and how far past its moment each field ended. Host timing only: nothing of the
 * race reads it. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_PACE_BINS 401   /* 10 us bins to 4 ms, the last one beyond */
typedef struct {
    uint64_t fields, timed;   /* paced fields; those that waited on the timer */
    double spun_us;           /* in the last part's clock reads */
    uint32_t late[APP_PACE_BINS], past[APP_PACE_BINS];
    int spins;                                   /* 1: a margin and a spin (Windows); 0: the measure only (Linux) */
    int margin_us;
} app_pace_stats;

static inline int app_pace_bin_of(double us) { return us < 0 ? 0 : us >= 4000 ? APP_PACE_BINS - 1 : (int)(us / 10); }

static inline void app_pace_open(app_pace_stats *p)
{
    if (p->spins)
        return;
    p->spins = 1;
    p->margin_us = 600;   /* (render1-vk81: 1000 until render1-vk77, then 100 (fields ended late); the measure above) */
}

/* a timer's wake LATE_US past what it was asked */
static inline void app_pace_woke(app_pace_stats *p, double late_us)
{
    p->timed++;
    p->late[app_pace_bin_of(late_us)]++;
}

/* a paced field's end: SPUN_US in the clock reads, PAST_US past its moment */
static inline void app_pace_ended(app_pace_stats *p, double spun_us, double past_us)
{
    p->fields++;
    p->spun_us += spun_us;
    p->past[app_pace_bin_of(past_us)]++;
}

static inline double app_pace_q(const uint32_t *h, uint64_t n, double q)
{
    if (!n)
        return 0;
    const uint64_t want = (uint64_t)(q * (double)n + 0.5);
    uint64_t got = 0;
    for (int b = 0; b < APP_PACE_BINS; b++)
        if ((got += h[b]) >= (want ? want : 1))
            return b == APP_PACE_BINS - 1 ? 4000 : (b + 1) * 10.0;
    return 4000;
}
static inline double app_pace_top(const uint32_t *h)
{
    for (int b = APP_PACE_BINS - 1; b >= 0; b--)
        if (h[b])
            return b == APP_PACE_BINS - 1 ? 4000 : (b + 1) * 10.0;
    return 0;
}

/* the end line (app_main.c's end): one line, "window: the pace: ..." (bins' top edges, us; 4000 = 4 ms or more) */
static inline void app_pace_say(const app_pace_stats *p, const char *how)
{
    if (!p->fields)
        return;
    uint64_t past_any = 0;
    for (int b = 1; b < APP_PACE_BINS; b++)
        past_any += p->past[b];
    char margin[96] = "";
    if (p->spins)
        snprintf(margin, sizeof margin, "margin %d us; ", p->margin_us);
    fprintf(stderr,
            "window: the pace: %llu fields (%s), %llu on the timer; its wakes late p50 %.0f p99 %.0f p99.9 %.0f max %.0f us; "
            "%sspun %.0f ms (%.0f us a field); the field's end past its moment p50 %.0f "
            "p99 %.0f p99.9 %.0f max %.0f us (%llu over 10 us)\n",
            (unsigned long long)p->fields, how, (unsigned long long)p->timed, app_pace_q(p->late, p->timed, 0.5),
            app_pace_q(p->late, p->timed, 0.99), app_pace_q(p->late, p->timed, 0.999), app_pace_top(p->late), margin,
            p->spun_us / 1000.0, p->spun_us / (double)p->fields, app_pace_q(p->past, p->fields, 0.5),
            app_pace_q(p->past, p->fields, 0.99), app_pace_q(p->past, p->fields, 0.999), app_pace_top(p->past),
            (unsigned long long)past_any);
}
