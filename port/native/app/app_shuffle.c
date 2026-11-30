/* app_shuffle.c: the track shuffle (experimental; app_shuffle.h, README.md "The track shuffle").
 * Process state (never SIM_INST): the race asked, the bag, the line watched and the machine taken at a cut are the
 * process's across the races that take turns being shown.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "app_races.h"
#include "app_rt.h"
#include "app_shuffle.h"
#include "sim_demo.h"
#include "sim_facts.h"
#include "sim_image.h"
#include "sim_step.h"

#define CTL_STEP (SIM_IMG_CONTROL + 0x7Cu)   /* the step about to run (app_step.c) */
#define HOLD_PAST_M 20.0f                    /* the background race waits once its machine is this far past its line */
#define BAG_MAX 64

/* the fields carried, by their place (port/facts/machine-state.csv; game.tsv where it names them) */
#define M_FLAGS 0x000u          /* the flags: 0x20 boosting, 0x40 boost asked */
#define M_FLAGS_BOOST 0x60u
#define M_MOMENTUM 0x094u       /* momentum P, vec3 (velocity = P / weight) */
#define M_BOOST_COUNTERS 0x188u /* +188 s16 boost counter, +18A dash-plate/boost countdown, +18B energy boost's */
#define M_BOOST_LOOK 0x18Cu     /* the boost's camera/visual amount */
#define M_BOOST_EFFECT 0x228u   /* the boost's effect value */
#define M_BASE_SPEED 0x224u     /* the "base speed", m a step (machine-state.csv; the mode's hold writes km/h / 216 there
                                 * with P, sim_rules_mode.c hold): without it the drive pulls the speed back to the new
                                 * race's own (1052 km/h fell to 585 within 0.2 s, wincheck tshuf-lock2) */
#define M_BOOST_DELAY 0x4C6u    /* the boost delay timer (u16) */
#define P_FORWARD 0x050u        /* the track's forward vector at the machine, vec3 */
#define P_DISTANCE 0x0F8u       /* the distance over all laps: lap length x P+0x11C + lap distance (race-map.md 3) */
#define P_LAP_LENGTH 0x0FCu
#define P_LAP_DISTANCE 0x100u
#define P_LAP_AT 0x11Cu         /* the lap number at the place (-1 before the line) */
#define P_LAPS_GROUND 0x154u    /* laps completed, ground */
#define P_LAP_AT_GROUND 0x158u  /* the lap number at the place, ground */
#define P_TIMES 0x160u          /* the current lap's time, the last eight laps', the best, their sum, the race's total */
#define P_TIMES_END 0x1F0u
#define CAMERA_RECORD SIM_BSS(0xF6C)   /* the chase camera's record: +0xA4 its view (app_step.c, the drive's) */

typedef struct carry {
    float speed, base_speed, energy, boost_look, boost_effect;
    float momentum[3];
    uint32_t boost_flags, boost_counters;
    uint16_t boost_delay;
    int32_t laps, lap_at, laps_ground, lap_at_ground;
    uint8_t times[P_TIMES_END - P_TIMES];
    uint32_t clock;
    int16_t view;
    uint32_t course;
} carry;

static int s_on;                 /* a race of the menu with the track shuffle was asked (and not handed back) */
static uint32_t s_laps;          /* its laps */
static uint32_t s_course;        /* the course shown */
static uint32_t s_bag[BAG_MAX], s_bag_n;
static uint32_t s_seed;
static int s_asked;              /* the next course's race asked (taken by app_races) */
static uint32_t s_next;          /* ... its course */
static int32_t s_laps_seen = -1; /* seat 0's laps completed at the last frame */
static int s_line;               /* a lap's line crossed, its switch not made yet */
static uint64_t s_line_frame;
static uint64_t s_arrived_frame; /* the frame the last switch's new race was first shown (the speed read-out after it) */
static double s_line_t;
static uint32_t s_wait_frames;   /* frames the switch waited for the next race at this line */
static carry s_c;
static int s_taken;
static uint32_t s_switches, s_waited, s_waited_frames;
static double s_shown_ms_most;

uint64_t app_frame_number(void);
static double now_s(void)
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

static float rf(uint32_t a) { return sim_gf(a); }
static void wf(uint32_t a, float v) { sim_sf(a, v); }

/* the bag: every course of the demo's list once (sim_demo_courses_now: Quick Play's), drawn without repeats, never the
 * one shown; filled again when empty */
static void bag_fill(void)
{
    const sim_demo_courses *l = sim_demo_courses_now();
    s_bag_n = 0;
    for (uint32_t i = 0; l && i < l->n && s_bag_n < BAG_MAX; i++) {
        int seen = l->at[i].stage == s_course;   /* (the course shown is raced already: the first, or a new round's) */
        for (uint32_t k = 0; k < s_bag_n; k++)
            seen |= s_bag[k] == l->at[i].stage;
        if (!seen)
            s_bag[s_bag_n++] = l->at[i].stage;
    }
}
static uint32_t bag_draw(void)
{
    for (int round = 0; round < 2; round++) {
        if (s_bag_n == 0 || (s_bag_n == 1 && s_bag[0] == s_course))
            bag_fill();
        for (int tries = 0; tries < 64 && s_bag_n; tries++) {
            s_seed = s_seed * 0x676A4B6Bu + 0x33CBu;
            const uint32_t k = (s_seed >> 16) % s_bag_n, c = s_bag[k];
            if (c == s_course && s_bag_n > 1)
                continue;
            s_bag[k] = s_bag[--s_bag_n];
            return c;
        }
    }
    return s_course;
}

void app_shuffle_arm(uint32_t laps, uint32_t course)
{
    memset(&s_c, 0, sizeof s_c);
    s_on = 1, s_laps = laps, s_course = course, s_asked = 0, s_laps_seen = -1, s_line = 0, s_taken = 0;
    s_switches = 0, s_waited = 0, s_waited_frames = 0, s_shown_ms_most = 0, s_arrived_frame = 0;
    const char *fixed = getenv("APP_RACE_SEED");
    s_seed = fixed ? (uint32_t)strtoul(fixed, NULL, 0) : (uint32_t)time(NULL) ^ (uint32_t)(now_s() * 1e6);
    bag_fill();
    app_say("track shuffle: %u laps from course %u, a new course at every line but the last (%u courses in the bag)", laps,
            course, s_bag_n);
}

void app_shuffle_end(void)
{
    if (!s_on)
        return;
    app_say("track shuffle: over after %u switches; %u waited at the line for the next course (%u frames in all); the line "
            "to the new course's first picture %.0f ms at most", s_switches, s_waited, s_waited_frames, s_shown_ms_most);
    s_on = 0, s_asked = 0, s_line = 0;
    app_races_drop();   /* (a next course's race still out goes the way every dropped one does) */
}

int app_shuffle_on(void) { return s_on; }

static uint32_t progress_of(uint32_t m) { return app_r32(m + SIM_MACHINE_PROGRESS); }
static int machine_ok(uint32_t m) { return sim_img_machine_n() > 0 && m >= 0x80000000u && m < 0x81800000u; }

void app_shuffle_frame(int running)
{
    if (!s_on || !running || (int16_t)app_r16(SIM_PHASE) != 0x29)
        return;
    const uint32_t m = sim_img_machine(0);
    if (!machine_ok(m))
        return;
    const uint32_t p = progress_of(m);
    const int32_t laps = (int32_t)app_r32(p + SIM_PROGRESS_LAPS);
    /* (APP_RACES_LOG: the carried speed held, a few frames after a switch) */
    const uint64_t since = s_arrived_frame ? app_frame_number() - s_arrived_frame : 0;
    if ((since == 1 || since == 10 || since == 30) && getenv("APP_RACES_LOG"))
        app_say("track shuffle: %llu frames after switch %u: %.1f km/h, energy %.1f", (unsigned long long)since,
                s_switches, rf(m + SIM_MACHINE_SPEED), rf(m + SIM_MACHINE_ENERGY));
    /* the next course asked once a race may take it (the last switch's old race let go first) while a lap with a line
     * to switch at is ahead: laps done up to the total less two */
    if (!s_asked && laps + 2 <= (int32_t)s_laps) {
        const uint32_t next = bag_draw();
        if (app_races_want_shuffle(next)) {
            s_asked = 1, s_next = next;
            app_say("track shuffle: lap %d: course %u loads beside the race for the next lap", laps + 1, next);
        } else if (s_bag_n < BAG_MAX)
            s_bag[s_bag_n++] = next;   /* (back in the bag: asked again next frame) */
    }
    if (s_laps_seen >= 0 && laps > s_laps_seen && laps < (int32_t)s_laps && !s_line) {
        s_line = 1, s_line_frame = app_frame_number(), s_line_t = now_s(), s_wait_frames = 0;
        app_say("track shuffle: lap %d done at step %u: the switch to course %u", laps, app_r32(CTL_STEP), s_next);
    }
    s_laps_seen = laps;   /* (a rewind back across a line: that lap is to be done again) */
    if (s_line) {
        if (!app_races_shuffle_ready()) {
            if (s_wait_frames++ == 0)
                app_say("track shuffle: the next course is not ready at the line: the switch waits for it");
        }
        app_races_want_cut(1);
    }
}

int app_shuffle_at_line(void)
{
    if ((int16_t)app_r16(SIM_PHASE) != 0x29)
        return 0;
    const uint32_t m = sim_img_machine(0);
    if (!machine_ok(m))
        return 0;
    const uint32_t p = progress_of(m);
    const float d = rf(p + P_LAP_DISTANCE);
    return (int32_t)app_r32(p + P_LAP_AT) >= 0 && d >= HOLD_PAST_M && d < 10 * HOLD_PAST_M;
}

void app_shuffle_take(void)
{
    const uint32_t m = sim_img_machine(0);
    if (!machine_ok(m))
        return;
    const uint32_t p = progress_of(m), cam = app_r32(CAMERA_RECORD);
    carry *c = &s_c;
    c->speed = rf(m + SIM_MACHINE_SPEED), c->base_speed = rf(m + M_BASE_SPEED);
    for (int i = 0; i < 3; i++)
        c->momentum[i] = rf(m + M_MOMENTUM + 4u * (uint32_t)i);
    c->energy = rf(m + SIM_MACHINE_ENERGY);
    c->boost_flags = app_r32(m + M_FLAGS) & M_FLAGS_BOOST;
    c->boost_counters = app_r32(m + M_BOOST_COUNTERS);
    c->boost_look = rf(m + M_BOOST_LOOK), c->boost_effect = rf(m + M_BOOST_EFFECT);
    c->boost_delay = app_r16(m + M_BOOST_DELAY);
    c->laps = (int32_t)app_r32(p + SIM_PROGRESS_LAPS), c->lap_at = (int32_t)app_r32(p + P_LAP_AT);
    c->laps_ground = (int32_t)app_r32(p + P_LAPS_GROUND), c->lap_at_ground = (int32_t)app_r32(p + P_LAP_AT_GROUND);
    memcpy(c->times, app_g(p + P_TIMES), sizeof c->times);
    c->clock = app_r32(SIM_CLOCK);
    c->view = cam ? (int16_t)app_r16(cam + 0xA4) : -1;
    c->course = s_course;
    s_taken = 1, s_line = 0, s_asked = 0;
    s_switches++;
    if (s_wait_frames)
        s_waited++, s_waited_frames += s_wait_frames;
}

/* The player's machine into the new race's seat 0, all in one place. The new machine is where the game put it: its
 * CPU drove it from the grid to just past the line, on the racing line, facing the track (race-map.md 7: a teleport of
 * M+0x7C leaves the track caches stale, so none). Data writes only, at the step's start, before the machine's step:
 *   speed:   the momentum P (M+0x94) scaled to the player's speed along the new machine's own heading, and M+0x17C
 *            with it (race-map.md 7 "Speed scale"; the speed is 216 |P| / weight, the same machine's weight); with the
 *            new machine at rest, the player's |P| along the track's forward vector (P+0x50); the base speed M+0x224
 *            the player's (the mode's hold writes it with P the same way: sim_rules_mode.c hold);
 *   energy:  M+0x184 (race-map.md 7 "Energy": written whole, the player's, never below 0; the same max energy);
 *   boost:   the flags' 0x20 boosting and 0x40 boost asked, M+0x188 (its counter and countdowns), M+0x18C, M+0x228 and
 *            M+0x4C6 (machine-state.csv);
 *   laps:    P+0x118 laps completed, P+0x11C the lap number at the place, P+0x154/0x158 their ground copies, and the
 *            distance over all laps P+0xF8 made again from them (lap length x lap number + lap distance: race-map.md 3);
 *   clocks:  the race clock R+0x1474 (game.tsv RACE_CLOCK) and P+0x160..0x1EC, the current lap's time, the last laps',
 *            the best, their sum and the race's total (machine-state.csv);
 *   view:    the chase camera's view (up/down), set by the game's own setter fn_1_715C as the drive's end sets it. */
static void shuffle_carry(const carry *c)
{
    const uint32_t m = sim_img_machine(0);
    if (!machine_ok(m))
        return;
    const uint32_t p = progress_of(m);
    float mo[3], len = 0, want = 0;
    for (int i = 0; i < 3; i++)
        mo[i] = rf(m + M_MOMENTUM + 4u * (uint32_t)i), len += mo[i] * mo[i], want += c->momentum[i] * c->momentum[i];
    const float speed_new = rf(m + SIM_MACHINE_SPEED);
    if (speed_new > 1.0f && len > 0) {
        const float f = c->speed / speed_new;
        for (int i = 0; i < 3; i++)
            wf(m + M_MOMENTUM + 4u * (uint32_t)i, mo[i] * f);
    } else {
        float fw[3], fl = 0;
        for (int i = 0; i < 3; i++)
            fw[i] = rf(p + P_FORWARD + 4u * (uint32_t)i), fl += fw[i] * fw[i];
        const float k = fl > 0 ? __builtin_sqrtf(want / fl) : 0;
        for (int i = 0; i < 3; i++)
            wf(m + M_MOMENTUM + 4u * (uint32_t)i, fw[i] * k);
    }
    wf(m + SIM_MACHINE_SPEED, c->speed);
    wf(m + M_BASE_SPEED, c->base_speed);
    wf(m + SIM_MACHINE_ENERGY, c->energy < 0 ? 0 : c->energy);
    app_w32(m + M_FLAGS, (app_r32(m + M_FLAGS) & ~M_FLAGS_BOOST) | c->boost_flags);
    app_w32(m + M_BOOST_COUNTERS, c->boost_counters);
    wf(m + M_BOOST_LOOK, c->boost_look), wf(m + M_BOOST_EFFECT, c->boost_effect);
    sim_s16(m + M_BOOST_DELAY, c->boost_delay);
    app_w32(p + SIM_PROGRESS_LAPS, (uint32_t)c->laps), app_w32(p + P_LAP_AT, (uint32_t)c->lap_at);
    app_w32(p + P_LAPS_GROUND, (uint32_t)c->laps_ground), app_w32(p + P_LAP_AT_GROUND, (uint32_t)c->lap_at_ground);
    wf(p + P_DISTANCE, rf(p + P_LAP_LENGTH) * (float)c->lap_at + rf(p + P_LAP_DISTANCE));
    memcpy(app_g(p + P_TIMES), c->times, sizeof c->times);
    app_w32(SIM_CLOCK, c->clock);
    const uint32_t cam = app_r32(CAMERA_RECORD);
    if (cam && c->view >= 0 && (int16_t)app_r16(cam + 0xA4) != c->view) {
        typedef void (*fn_view)(int32_t, int32_t);
        ((fn_view)sim_fn_host(SIM_MAIN_REL + SIM_REL_TEXT + 0x715Cu))(0, c->view);
    }
}

void app_shuffle_arrive(void)
{
    if (!s_taken)
        return;
    s_taken = 0;
    const uint32_t from = s_c.course;
    s_course = app_r32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE);
    shuffle_carry(&s_c);
    s_laps_seen = s_c.laps;
    s_arrived_frame = app_frame_number();
    const double ms = (now_s() - s_line_t) * 1e3;
    if (ms > s_shown_ms_most)
        s_shown_ms_most = ms;
    app_say("track shuffle: switch %u: course %u to %u at lap %d of %u, %.1f km/h, energy %.1f; from the line %.0f ms, %llu "
            "frames (%u of them waiting for the load)", s_switches, from, s_course, s_c.laps + 1, s_laps, s_c.speed,
            s_c.energy, ms, (unsigned long long)(app_frame_number() - s_line_frame), s_wait_frames);
    s_wait_frames = 0;
}

void app_shuffle_outgoing_row(void)
{
    const uint32_t step = app_r32(CTL_STEP);
    if (step == 0)
        return;
    const uint32_t at = SIM_INPUTS + ((step & 1023u) * 30u) * SIM_INPUT_SLOT,
                   was = SIM_INPUTS + (((step - 1u) & 1023u) * 30u) * SIM_INPUT_SLOT;
    memcpy(app_g(at), app_g(was), SIM_RECORD);
}
