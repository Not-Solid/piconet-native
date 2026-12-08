/* app_sound_acou.c: the course's baked acoustics for the renderer's list (acoustics-1, combo-1, bake-1; Options' "Acoustics", off by default; app_sound_acou.h says
 * what). Reads the race read-only (the course word, the machines' drawn places and ups, the listener machine's lap
 * distance, the sound driver's voices as app_sound_dir.c reads them); writes only the list's own fields (l->acou, a
 * placed engine voice's pad byte). The bake and the rays are app_acou.cpp's.
 *
 * The listener: the machine of the engine pass's slot 0 (the player's own, the one the camera follows), at its drawn
 * place. Its lap distance (its progress record's distance over the laps, modulo the lap's length) keeps the look on its
 * own road where roads cross. A rival: an engine voice on another slot's track; blocked when the course's scene lies
 * between 1.5 m above the listener and 1 m above the rival (the machines' own up).
 *
 * combo-1 (2026-12-07): the reflections' directions are turned into the game's camera's frame (its eye, the point it
 * looks at and its up: the frame the listener pass gives the machines' directions in), so the renderer places them
 * with the machines' own sources; where the camera's record is not read (its kinds 9 and 10) they stay in the track's
 * frame turned to the machine's up, as acoustics-1 had them. The check of that frame: each rival's direction from the
 * camera's record against the direction the game's own listener pass gave it (the log's "camera frame" counts). The
 * blocking goes in the record's `block` byte. Off while the menu is up, on while the player drives the menu's race
 * (menu_driving). Any course: the course file the game reads starts that course's bake, the race block's course word
 * says which bake a race looks up, and the start waits at most HOLD_MAX_MS.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_acou.h"
#include "app_disc.h"
#include "app_rt.h"
#include "sim_image.h"   /* SIM_BSS, SIM_R */
#include "app_sound_acou.h"

int app_sound_acoustics = 0;
int app_sound_acoustics_forced;
float app_sound_acoustics_speed = APP_SOUND_ACOUSTICS_SPEED_DEFAULT;
static int s_ever_on;   /* the acoustics were on at some time of the run (the end's lines) */

#define HOLD_MAX_MS 20000.0        /* (combo-1) the longest a race's start waits for its course's bake: then the race
                                    * plays without acoustics (the bake goes on and is kept for the course's next load) */
#define REF_M 6.0f                 /* the reference distance the bake's levels are put at (the chase camera's) */
#define BLOCK_GAIN 0.5f            /* a blocked rival's direct sound: -6 dB (a start value, by ear later) */
#define BLOCK_LP 0.7f              /* and its one-pole at 32 kHz (about 1.6 kHz) */

/* the game's (facts.h; app_sound_dir.c) */
#define MACHINES SIM_BSS(0x6D838u)       /* the machine array's pointer (0x620 bytes each) */
#define MACHINE_COUNT SIM_BSS(0x6D84Au)  /* (a byte) */
#define MACHINE_SIZE 0x620u
#define MACHINE_DRAWN_X 0x158u           /* the drawn matrix's translation (+0x168 y, +0x178 z) */
#define MACHINE_UP 0x1BCu                /* the road's normal under it (x, y, z) */
#define MACHINE_PROGRESS 0x49Cu
#define PROGRESS_DISTANCE 0xF8u
#define PROGRESS_LAP_LENGTH 0xFCu
#define DRV_STATE 0x801A6C80u
#define DRV_VOICES 0x1408u
#define DRV_VOICE_SIZE 0x118u
#define AX_VPB_BASE (0x80164D60u + 0x8B00u)
#define AX_VPB_STRIDE 0x224u
#define SLOTS 0x6F1E4u
#define SLOT_SIZE 20u

__attribute__((weak)) int menu_active(void);
__attribute__((weak)) int menu_driving(void);
/* the menu up and the player not driving its race (the menu's race driven is a race: the place is heard) */
static int menu_up(void) { return menu_active && menu_active() && !(menu_driving && menu_driving()); }

/* the game's camera (camera.c, decompilation CC0: fn_1_5910, fn_1_681C, fn_1_6914; the camera's look-at at its
 * update): .bss F68 the state's pointer (+0 flags: bit 31 camera 0; +0x48 its kind; +0x4A the camera's index), +4 the
 * cameras (0x1FC each): +0x10 the eye, +0x28 the point looked at, +0x64 the up */
#define CAM_STATE 0xF68u
#define CAM_SIZE 0x1FCu
#define CAM_EYE 0x10u
#define CAM_AT 0x28u
#define CAM_UP 0x64u

/* ---- the disc, for the bake's thread ---- */
extern app_disc app_the_disc;
uint8_t *app_acou_file(const char *path, uint32_t *size)
{
    const int32_t n = app_disc_entry_of(&app_the_disc, path);
    if (n < 0 || app_the_disc.e[n].dir || app_the_disc.e[n].length == 0)
        return NULL;
    const uint32_t len = app_the_disc.e[n].length;
    uint8_t *raw = (uint8_t *)malloc(len);
    if (!raw || app_disc_read_here(&app_the_disc, (uint32_t)n, 0, raw, len) != (int64_t)len) {
        free(raw);
        return NULL;
    }
    *size = len;
    return raw;
}
int app_acou_folder(const char *dir, char (*names)[64], int max)
{
    const int32_t d = app_disc_entry_of(&app_the_disc, dir);
    if (d < 0 || !app_the_disc.e[d].dir)
        return 0;
    int k = 0;
    for (uint32_t i = (uint32_t)d + 1; i < app_the_disc.e[d].next && i < app_the_disc.count && k < max; i++) {
        if (app_the_disc.e[i].dir) {
            i = app_the_disc.e[i].next - 1;   /* (a folder inside: passed over) */
            continue;
        }
        snprintf(names[k++], 64, "%s", app_the_disc.e[i].name);
    }
    return k;
}

/* ---- the course's load (combo-1: whichever course the game loads) ---- */
static int32_t s_stage = -2;           /* the disc's /stage folder's entry (-2: not looked up yet) */
static uint32_t s_file_course;         /* the course of the last COLI_COURSEnn file the game read (0: none yet) */
static double s_hold_ms = -1.0;        /* this load's start: -1 not waited yet, >= 0 waiting since, -2 decided */
static uint32_t s_plain_course;        /* a course whose race plays without acoustics (its start not waited longer) */
/* the course number of disc entry `entry` when it is /stage/COLI_COURSEnn.lz, else 0 */
static uint32_t coli_course(int32_t entry)
{
    if (s_stage == -2)
        s_stage = app_disc_entry_of(&app_the_disc, "/stage");
    if (s_stage < 0 || entry <= s_stage || (uint32_t)entry >= app_the_disc.e[s_stage].next ||
        (uint32_t)entry >= app_the_disc.count || app_the_disc.e[entry].dir)
        return 0;
    const char *n = app_the_disc.e[entry].name;
    unsigned c = 0;
    char tail[8] = "";
    if (!n || sscanf(n, "COLI_COURSE%u%7s", &c, tail) != 2 || strcmp(tail, ".lz") != 0 || c == 0 || c > 255)
        return 0;
    return c;
}
uint32_t app_direct_race_course(void);   /* app_direct.c */
void snd_acou_opened(int32_t entry)
{
    if (!app_sound_acoustics || entry <= 0)
        return;
    const uint32_t c = coli_course(entry);
    if (!c)
        return;
    {   /* (bake-1) a Practice or Solo race stands behind the demo (prepared on its page, or asked): its course's bake
         * is the one wanted; the demo's own course file read meanwhile starts none over it */
        const uint32_t behind = app_direct_race_course();
        if (behind && c != behind) {
            static uint32_t said;
            if (said != c * 1000u + behind)
                app_say("sound: acoustics: course %u's file read while a race of course %u stands behind the demo: no "
                        "bake started over that race's", c, behind);
            said = c * 1000u + behind;
            return;
        }
    }
    if (c != s_file_course || s_hold_ms == -2.0) {   /* (a load: not each of one load's reads) */
        s_file_course = c, s_hold_ms = -1.0, s_plain_course = 0;   /* (a new race's start decides anew) */
    }
    if (app_acou_course() == c && app_acou_state() != APP_ACOU_FAILED)
        return;
    app_acou_bake(c, 0);
    app_say("sound: acoustics: course %u's bake started at its load (/stage/%s, entry %d)", c, app_the_disc.e[entry].name,
            entry);
}
void app_sound_set_acoustics(int on)
{
    on = on != 0;
    if (app_sound_acoustics_forced || (app_sound_acoustics != 0) == on)
        return;
    app_sound_acoustics = on;
    /* (a course file read while they were off started no bake: the race now's course is baked at its next list, and no
     * start waits on a file read before) */
    s_file_course = 0, s_hold_ms = -2.0, s_plain_course = 0;
    s_ever_on |= on;
    app_say("sound: acoustics: turned %s (Options' Acoustics)%s", on ? "on" : "off",
            on ? " (the course of the race heard is baked or read from the cache; plain until it is ready)"
               : " (the reflections and the tail glide out)");
}
int snd_acou_hold(void)
{
    if (!app_sound_acoustics || !s_file_course || s_hold_ms == -2.0)
        return 0;
    const double now = nax_rnd_clock_ms();
    if (app_acou_course() == s_file_course && app_acou_state() == APP_ACOU_BAKING) {
        if (s_hold_ms < 0.0) {
            s_hold_ms = now;
            app_say("sound: acoustics: the race's start waits for course %u's bake (at most %.0f s)", s_file_course,
                    HOLD_MAX_MS / 1000.0);
        } else if (now - s_hold_ms > HOLD_MAX_MS) {
            s_hold_ms = -2.0, s_plain_course = s_file_course;
            app_say("sound: acoustics: course %u's bake not done after %.0f s: the race starts and plays without "
                    "acoustics (the bake goes on and is kept for the course's next load)", s_file_course, HOLD_MAX_MS / 1000.0);
            return 0;
        }
        return 1;
    }
    if (s_hold_ms >= 0.0) {
        double sec;
        int pts, tris;
        app_acou_bake_facts(&sec, &pts, &tris);
        app_say("sound: acoustics: the race's start waited %.2f s for course %u's bake (the bake %.2f s)",
                (now - s_hold_ms) / 1000.0, s_file_course, sec);
    }
    s_hold_ms = -2.0;
    return 0;
}

/* ---- the race, read-only ---- */
static float rf(uint32_t g)
{
    const uint32_t v = app_r32(g);
    float f;
    memcpy(&f, &v, 4);
    return isfinite(f) ? f : 0.0f;
}
static void drawn(uint32_t blk, float p[3])
{
    p[0] = rf(blk + MACHINE_DRAWN_X), p[1] = rf(blk + MACHINE_DRAWN_X + 0x10u), p[2] = rf(blk + MACHINE_DRAWN_X + 0x20u);
}
static void up_of(uint32_t blk, float u[3])
{
    u[0] = rf(blk + MACHINE_UP), u[1] = rf(blk + MACHINE_UP + 4u), u[2] = rf(blk + MACHINE_UP + 8u);
}

/* the camera's frame now: right, up, ahead (unit) and the eye; 0 when not read */
static void v_cross(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}
static int v_norm(float a[3])
{
    const float l = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (!(l > 1e-6f))
        return 0;
    a[0] /= l, a[1] /= l, a[2] /= l;
    return 1;
}
static int camera_frame(float r[3], float u[3], float f[3], float eye[3])
{
    const uint32_t st = app_r32(SIM_BSS(CAM_STATE)), cams = app_r32(SIM_BSS(CAM_STATE) + 4u);
    if (!st || !cams)
        return 0;
    const int8_t kind = (int8_t)*app_g(st + 0x48);
    if (kind == 9 || kind == 10)
        return 0;   /* (the camera's place is another record's then: not read here) */
    const uint32_t idx = (app_r32(st) & 0x80000000u) ? 0u : *app_g(st + 0x4A);
    const uint32_t c = cams + CAM_SIZE * idx;
    float at[3], up[3];
    for (int k = 0; k < 3; k++)
        eye[k] = rf(c + CAM_EYE + 4u * (uint32_t)k), at[k] = rf(c + CAM_AT + 4u * (uint32_t)k), up[k] = rf(c + CAM_UP + 4u * (uint32_t)k);
    for (int k = 0; k < 3; k++)
        f[k] = at[k] - eye[k];
    if (!v_norm(f) || !v_norm(up))
        return 0;
    v_cross(f, up, r);   /* (the view's right: ahead x up, the GameCube's right-handed frame) */
    if (!v_norm(r))
        return 0;
    v_cross(r, f, u);
    return 1;
}
/* a world direction `d` in the camera's frame: az (+ right) and el (+ up), radians */
static void in_camera(const float d[3], const float r[3], const float u[3], const float f[3], float *az, float *el)
{
    const float x = d[0] * r[0] + d[1] * r[1] + d[2] * r[2], y = d[0] * u[0] + d[1] * u[1] + d[2] * u[2],
                z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    const float h = sqrtf(x * x + y * y + z * z);
    *az = atan2f(x, z);
    *el = h > 1e-6f ? asinf(y / h < -1.0f ? -1.0f : y / h > 1.0f ? 1.0f : y / h) : 0.0f;
}

static struct {
    uint64_t lists, lists_on, lists_waiting, rays, blocked, az_agree, az_disagree;
    uint64_t cam_lists, track_lists, cam_checks, cam_err_10, cam_err_30, el_err_10;   /* (combo-1) the frame's check */
    double cam_err_sum, el_err_sum;
    double ms, ms_most;
    int said_baking, said_ready, bucket;
    uint32_t last_lists_say;
    /* (combo-1) the course now's: its lists plain while its bake ran, the listener's distance to the point looked up */
    uint32_t course;
    uint64_t c_lists, c_waiting, c_on, c_plain_limit, c_other, c_nolistener, c_nolook;
    double gap_sum, gap_most, gap_most_lap;
} S = {.bucket = -1};

/* (combo-1) the course's line: its lists, how many were plain, the listener's distance to its points */
static void course_say(void)
{
    if (!S.course || !S.c_lists)
        return;
    double held, peak;
    float lap_gap;
    app_acou_bake_memory(&held, &peak, &lap_gap);
    app_say("sound: acoustics: course %u: race lists %llu, with the place %llu, plain while its bake ran %llu, plain for "
            "the start's limit %llu, plain with another course loading %llu, with no listener machine yet %llu, with no "
            "point found %llu; the listener to the point looked up: %.1f m on average, most %.1f m (lap %.0f m)",
            S.course, (unsigned long long)S.c_lists, (unsigned long long)S.c_on, (unsigned long long)S.c_waiting,
            (unsigned long long)S.c_plain_limit, (unsigned long long)S.c_other, (unsigned long long)S.c_nolistener,
            (unsigned long long)S.c_nolook, S.c_on ? S.gap_sum / (double)S.c_on : 0.0, S.gap_most, S.gap_most_lap);
}

int snd_acou_ever(void) { return s_ever_on || app_sound_acoustics; }
void snd_acou_say(void)
{
    if (!snd_acou_ever())
        return;
    course_say();
    app_say("sound: acoustics: lists %llu, with the place %llu, waiting for the bake %llu; the game thread's cost "
            "%.4f ms a list (most %.3f); rivals' rays %llu, blocked %llu; rivals' side against the game's pan: %llu "
            "agree, %llu not; reflections in the camera's frame %llu lists, the track's %llu; the camera frame "
            "against the game's direction of a rival: %llu checks, azimuth off %.2f degrees on average (over 10: "
            "%llu, over 30: %llu), elevation off %.2f (over 10: %llu)",
            (unsigned long long)S.lists, (unsigned long long)S.lists_on, (unsigned long long)S.lists_waiting,
            S.lists_on ? S.ms / (double)S.lists_on : 0.0, S.ms_most, (unsigned long long)S.rays,
            (unsigned long long)S.blocked, (unsigned long long)S.az_agree, (unsigned long long)S.az_disagree,
            (unsigned long long)S.cam_lists, (unsigned long long)S.track_lists, (unsigned long long)S.cam_checks,
            S.cam_checks ? S.cam_err_sum / (double)S.cam_checks : 0.0, (unsigned long long)S.cam_err_10,
            (unsigned long long)S.cam_err_30, S.cam_checks ? S.el_err_sum / (double)S.cam_checks : 0.0,
            (unsigned long long)S.el_err_10);
}

void snd_acou_fill(nax_rnd_list *l)
{
    memset(&l->acou, 0, sizeof l->acou);
    if (!app_sound_acoustics)
        return;
    S.lists++;
    {   /* (a line at each change: the menu up turns the place off, the menu's race driven turns it on) */
        static int was = -1;
        const int up = menu_up();
        if (up != was) {
            was = up;
            app_say("sound: acoustics: %s", up ? "off while the menu is up" : menu_active && menu_active()
                    ? "on: the player drives the menu's race" : "on: a race");
        }
        if (up)
            return;
    }
    /* the course the race runs (the race block's course word: the game's course number, as its course files are
     * numbered) */
    const uint32_t course = *app_g(SIM_R + 6u);
    const uint32_t machines = app_r32(MACHINES), count = *app_g(MACHINE_COUNT);
    if (!course || !machines || !count || count > 30)
        return;
    if (course != S.course) {   /* (a new course: its own counts) */
        course_say();
        S.course = course, S.said_baking = S.said_ready = 0, S.bucket = -1;
        S.c_lists = S.c_waiting = S.c_on = S.c_plain_limit = S.c_other = S.c_nolistener = S.c_nolook = 0, S.gap_sum = S.gap_most = S.gap_most_lap = 0.0;
        if (s_file_course && s_file_course != course)
            app_say("sound: acoustics: the race's course word is %u, the course file read last was course %u's: plain "
                    "until this race's course file is read", course, s_file_course);
    }
    S.c_lists++;
    if (course == s_plain_course) {
        S.c_plain_limit++;
        return;
    }
    const double t0 = nax_rnd_clock_ms();
    /* another course's file read since this race's (the menu's race loading behind the race's end): this race's
     * lists stay plain, and its course's bake is not started again over the loading one's */
    if (s_file_course && s_file_course != course) {
        S.c_other++;
        return;
    }
    /* (a race started from a launch file has its first list before the game reads the course: the bake starts here
     * then, as at the load, and no start waits for it) */
    if (app_acou_course() != course)
        app_say("sound: acoustics: course %u's bake started at the race's first list", course);
    const int st = app_acou_bake(course, 0);
    if (st != APP_ACOU_READY) {
        if (st == APP_ACOU_FAILED)
            return;   /* (the race plays without acoustics: the bake's line said why) */
        S.lists_waiting++, S.c_waiting++;
        if (!S.said_baking) {
            S.said_baking = 1;
            app_say("sound: acoustics: course %u's bake not ready at the race's lists: the sound is plain until it is", course);
        }
        return;
    }
    if (!S.said_ready) {
        double s, held, peak;
        int pts, tris;
        float lap_gap;
        app_acou_bake_facts(&s, &pts, &tris);
        app_acou_bake_memory(&held, &peak, &lap_gap);
        S.said_ready = 1;
        app_say("sound: acoustics: course %u ready after %.1f s (%d points, %d triangles; held %.1f MB); %llu lists of "
                "the race were plain before", course, s, pts, tris, held, (unsigned long long)S.c_waiting);
    }
    const uint32_t m0 = *app_g(SIM_BSS(SLOTS) + 1u);
    if (m0 >= count) {
        S.c_nolistener++;   /* (no listener machine yet: the engine pass's slot 0 not given one) */
        return;
    }
    const uint32_t blk0 = machines + MACHINE_SIZE * m0;
    float pos[3], up[3];
    drawn(blk0, pos), up_of(blk0, up);
    float lap = -1.0f;
    const uint32_t prog = app_r32(blk0 + MACHINE_PROGRESS);
    if (prog) {
        const float d = rf(prog + PROGRESS_DISTANCE), len = rf(prog + PROGRESS_LAP_LENGTH);
        if (len > 1.0f) {
            lap = fmodf(d, len);
            if (lap < 0.0f)
                lap += len;
        }
    }
    app_acou_where w;
    if (!app_acou_look(pos, up, lap, REF_M, app_sound_acoustics == 4 ? APP_ACOU_NO_OPEN_TAIL : 0, &l->acou, &w)) {
        S.c_nolook++;
        return;
    }
    /* (combo-1) the reflections in the camera's frame, where the machines' directions are */
    float cr[3], cu[3], cf[3], eye[3];
    const int cam = camera_frame(cr, cu, cf, eye);
    if (cam) {
        for (int s = 0; s < 6; s++) {
            float d[3];
            app_acou_slot_world(s, d);
            if (l->acou.er_amp[s] > 0.0f && (d[0] != 0.0f || d[1] != 0.0f || d[2] != 0.0f))
                in_camera(d, cr, cu, cf, &l->acou.er_az[s], &l->acou.er_el[s]);
        }
        S.cam_lists++;
    } else
        S.track_lists++;
    S.c_on++, S.gap_sum += w.gap;
    if (w.gap > S.gap_most)
        S.gap_most = w.gap, S.gap_most_lap = w.lap;
    l->acou.aux_mute = app_sound_acoustics == 3;
    l->acou.level = app_sound_acoustics == 5;   /* (bake-1: `full`, the level the bake's record asks) */
    l->acou.speed = app_sound_acoustics_speed;  /* (bake-1: --sound-acoustics-speed, the renderer divides the times) */
    l->acou.block_gain = BLOCK_GAIN, l->acou.block_lp = BLOCK_LP;
    S.lists_on++;

    /* the rivals' engines: blocked or not (one ray a machine a list), and their side against the game's own */
    const uint32_t ds = app_r32(DRV_STATE);
    if (ds) {
        int8_t drv[64];
        memset(drv, -1, sizeof drv);
        for (int d = 0; d < 64; d++) {
            const uint32_t v = ds + DRV_VOICES + DRV_VOICE_SIZE * (uint32_t)d;
            if (*app_g(v) == 0xFF)
                continue;
            const uint32_t obj = app_r32(v + 0x2C);
            if (obj < AX_VPB_BASE || obj >= AX_VPB_BASE + 64u * AX_VPB_STRIDE || (obj - AX_VPB_BASE) % AX_VPB_STRIDE)
                continue;
            drv[(obj - AX_VPB_BASE) / AX_VPB_STRIDE] = (int8_t)d;
        }
        int8_t done[64];   /* per machine: -1 not yet, else blocked 0/1 */
        memset(done, -1, sizeof done);
        float ear[3] = {pos[0] + up[0] * 1.5f, pos[1] + up[1] * 1.5f, pos[2] + up[2] * 1.5f};
        for (int i = 0; i < l->n; i++) {
            nax_rnd_voice_in *e = &l->v[i];
            if (e->placed != 1)
                continue;
            const int d = e->voice < 64 ? drv[e->voice] : -1;
            if (d < 0)
                continue;
            const uint32_t v = ds + DRV_VOICES + DRV_VOICE_SIZE * (uint32_t)d;
            const uint8_t track = *app_g(v + 6);
            if (track >= 4)
                continue;
            const uint32_t m = *app_g(SIM_BSS(SLOTS) + SLOT_SIZE * track + 1u);
            if (m >= count || m == m0)
                continue;
            if (done[m] < 0) {
                const uint32_t b = machines + MACHINE_SIZE * m;
                float rp[3], ru[3];
                drawn(b, rp), up_of(b, ru);
                for (int k = 0; k < 3; k++)
                    rp[k] += ru[k] * 1.0f;
                done[m] = 0;
                if (app_sound_acoustics != 2) {
                    done[m] = (int8_t)app_acou_blocked(ear, rp);
                    S.rays++, S.blocked += (uint64_t)done[m];
                }
                /* the side check: the rival's direction in the listener's frame against the game's own pan */
                const float dw[3] = {rp[0] - pos[0], rp[1] - pos[1], rp[2] - pos[2]};
                float dl[3];
                app_acou_to_listener(dw, dl);
                if (e->az > 0x1000 && e->az < 0x7000)
                    dl[0] > 0 ? S.az_agree++ : S.az_disagree++;
                else if (e->az < -0x1000 && e->az > -0x7000)
                    dl[0] < 0 ? S.az_agree++ : S.az_disagree++;
                if (cam) {   /* (the camera's frame against the game's own direction for this rival) */
                    const float dc[3] = {rp[0] - ru[0] - eye[0], rp[1] - ru[1] - eye[1], rp[2] - ru[2] - eye[2]};
                    float az, el;
                    in_camera(dc, cr, cu, cf, &az, &el);
                    const float game_az = (float)e->az * (6.28318531f / 65536.0f), game_el = (float)e->el * (6.28318531f / 65536.0f);
                    float da = fabsf(az - game_az) * 57.2957795f;
                    da = da > 180.0f ? 360.0f - da : da;
                    const float de = fabsf(el - game_el) * 57.2957795f;
                    S.cam_checks++, S.cam_err_sum += da, S.el_err_sum += de;
                    S.cam_err_10 += da > 10.0f, S.cam_err_30 += da > 30.0f, S.el_err_10 += de > 10.0f;
                }
            }
            e->block = done[m] ? 255u : 0u;
        }
    }
    const double ms = nax_rnd_clock_ms() - t0;
    S.ms += ms;
    if (ms > S.ms_most)
        S.ms_most = ms;
    /* the table: a line each 250 m of the lap the listener enters */
    const int bucket = (int)(w.lap / 250.0f);
    if (bucket != S.bucket) {
        S.bucket = bucket;
        float early = 0.0f;
        for (int s = 0; s < 6; s++)
            early += l->acou.er_amp[s] * l->acou.er_amp[s];
        app_say("sound: acoustics: lap %5.0f m (%s, place %s, %.1f m from the point): T60 %.2f/%.2f/%.2f s, early %.1f dB, "
                "tail %.1f dB (against the direct sound at %.0f m); rivals' rays %llu, blocked %llu",
                w.lap, w.enclosed == 1 ? "closed pipe" : w.enclosed == 2 ? "cylinder" : w.enclosed == 3 ? "open tube"
                : "road", w.place == 0 ? "open" : w.place == 1 ? "close scenery" : w.place == 2 ? "roofed" : w.place == 3
                ? "tube" : "?", w.gap, l->acou.t60[0], l->acou.t60[1], l->acou.t60[2],
                early > 0 ? 10.0f * log10f(early) : -120.0f,
                l->acou.tail_amp > 0 ? 20.0f * log10f(l->acou.tail_amp) : -120.0f, REF_M,
                (unsigned long long)S.rays, (unsigned long long)S.blocked);
    }
    if (S.lists - S.last_lists_say >= 4000) {
        S.last_lists_say = (uint32_t)S.lists;
        snd_acou_say();
    }
}
