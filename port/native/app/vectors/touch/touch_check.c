/* touch_check.c: the touch pad's and tilt steering's vectors (L-ANDROID.5, L-ANDROID.6; app_input_touch.h).
 * Fixed checks first (a finger on A presses A, a stick at full lock, tilt inside the dead zone is 0, ...), then
 * seeded runs: fingers that go down, move and lift, and gravity vectors that sweep and shake, frame by frame. Each
 * run's outputs (every axis and the buttons, every frame) are hashed (FNV-1a 64) and compared with touch.tsv, which
 * the x86-64 build recorded. The same hashes on AArch64 show the rules give the same pad bytes on both.
 *   touch_check [--record] [--tsv FILE] [--dump RUN]
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_input_touch.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the inputs, too, are made without fused multiply-add, so every host feeds the rules the same fingers */
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

#ifndef TOUCH_TSV_DEFAULT
#define TOUCH_TSV_DEFAULT "touch.tsv"
#endif

static int s_fail;
#define CHECK(c, ...) do { if (!(c)) { s_fail++; fprintf(stderr, "touch_check: FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static uint64_t s_rng;
static uint32_t rnd(void)
{
    s_rng ^= s_rng << 13, s_rng ^= s_rng >> 7, s_rng ^= s_rng << 17;
    return (uint32_t)(s_rng >> 32);
}
static float rndf(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }   /* 0..1, exact */

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const unsigned char *b = p;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}
static uint64_t hash_out(uint64_t h, const app_touch_out *o)
{
    unsigned char b[APP_TOUCH_AXES * 2 + 4];
    for (int a = 0; a < APP_TOUCH_AXES; a++)
        b[2 * a] = (unsigned char)((uint16_t)o->axis[a] >> 8), b[2 * a + 1] = (unsigned char)o->axis[a];
    for (int i = 0; i < 4; i++)
        b[APP_TOUCH_AXES * 2 + i] = (unsigned char)(o->buttons >> (24 - 8 * i));
    return fnv(h, b, sizeof b);
}

static void fixed(void)
{
    app_touch_layout l;
    app_touch_layout_default(&l);
    app_touch_state s = {0};
    app_touch_out o;
    const float aspect = 2.0f;
    /* A's centre, measured from the right edge, in window fractions */
    app_touch_finger f = {1, (aspect - l.a.x) / aspect, l.a.y};
    app_touch_step(&s, &l, aspect, &f, 1, &o);
    CHECK(o.buttons == 1u << APP_TOUCH_BTN_SOUTH, "A: buttons %#x", o.buttons);
    f = (app_touch_finger){2, (aspect - l.y.x) / aspect, l.y.y};
    app_touch_step(&s, &l, aspect, &f, 1, &o);
    CHECK(o.buttons == 1u << APP_TOUCH_BTN_NORTH, "Y: buttons %#x", o.buttons);
    /* the stick: down at (0.2, 0.6), then right by twice its radius: full right, y 0 */
    app_touch_finger st = {7, 0.1f, 0.6f};
    app_touch_step(&s, &l, aspect, &st, 1, &o);
    CHECK(o.axis[APP_TOUCH_AXIS_LEFTX] == 0 && o.axis[APP_TOUCH_AXIS_LEFTY] == 0, "stick down: not centred");
    st.x = 0.1f + 2.0f * l.stick_radius / aspect;
    app_touch_step(&s, &l, aspect, &st, 1, &o);
    CHECK(o.axis[APP_TOUCH_AXIS_LEFTX] == 32767 && o.axis[APP_TOUCH_AXIS_LEFTY] == 0, "stick right: %d %d",
          o.axis[APP_TOUCH_AXIS_LEFTX], o.axis[APP_TOUCH_AXIS_LEFTY]);
    /* a second finger on the left while the stick is held: nothing; the button finger with it: both */
    app_touch_finger two[3] = {st, {8, 0.2f, 0.5f}, f};
    app_touch_step(&s, &l, aspect, two, 3, &o);
    CHECK(o.axis[APP_TOUCH_AXIS_LEFTX] == 32767 && o.buttons == 1u << APP_TOUCH_BTN_NORTH, "stick + Y");
    /* lifted: centred again */
    app_touch_step(&s, &l, aspect, NULL, 0, &o);
    CHECK(o.axis[APP_TOUCH_AXIS_LEFTX] == 0 && !s.stick_on, "lifted");
    /* shoulders and Start */
    app_touch_finger sh[2] = {{9, 0.1f, 0.05f}, {10, 0.9f, 0.1f}};
    app_touch_step(&s, &l, aspect, sh, 2, &o);
    CHECK(o.axis[APP_TOUCH_AXIS_TRIGGER_L] == 32767 && o.axis[APP_TOUCH_AXIS_TRIGGER_R] == 32767 && !s.stick_on,
          "L+R");
    app_touch_finger stt = {11, 0.5f, l.start.y};
    app_touch_step(&s, &l, aspect, &stt, 1, &o);
    CHECK(o.buttons == 1u << APP_TOUCH_BTN_START && o.axis[APP_TOUCH_AXIS_TRIGGER_L] == 0, "Start");

    /* the menus' drag: a tap is no drag; 0.2 of the height down is a drag and 3 notches (0.06 each) */
    app_touch_scroll sc = {0};
    int notch, got = 0;
    app_touch_scroll_step(&sc, APP_TOUCH_EV_DOWN, 5, 0.5f, &notch);
    CHECK(!app_touch_scroll_step(&sc, APP_TOUCH_EV_MOVE, 5, 0.51f, &notch) && notch == 0, "tap wobble");
    CHECK(app_touch_scroll_step(&sc, APP_TOUCH_EV_MOVE, 5, 0.54f, &notch) == 1 && notch == 0, "drag starts");
    for (int k = 1; k <= 20; k++) {
        app_touch_scroll_step(&sc, APP_TOUCH_EV_MOVE, 5, 0.54f + 0.008f * (float)k, &notch);
        got += notch;
    }
    CHECK(got == 3, "drag notches %d", got);
    app_touch_scroll_step(&sc, APP_TOUCH_EV_MOVE, 6, 0.1f, &notch);
    CHECK(notch == 0, "a second finger scrolls nothing");
    app_touch_scroll_step(&sc, APP_TOUCH_EV_UP, 5, 0.7f, &notch);
    CHECK(!sc.down, "lifted");
    app_touch_scroll_step(&sc, APP_TOUCH_EV_DOWN, 7, 0.8f, &notch);
    app_touch_scroll_step(&sc, APP_TOUCH_EV_MOVE, 7, 0.6f, &notch);
    CHECK(notch == -3 && sc.dragging, "up: %d", notch);

    /* tilt */
    CHECK(app_tilt_sine(30) == 0.5f && app_tilt_sine(90) == 1.0f && app_tilt_sine(0) == 0.0f, "sine table");
    app_tilt_cfg c;
    app_tilt_defaults(&c);
    c.smooth = 1.0f;
    app_tilt_state t = {0};
    app_tilt_calibrate(&t, 0.0f, 9.81f);
    CHECK(app_tilt_step(&t, &c, 0.0f, 9.81f) == 0, "straight");
    /* 2 degrees: inside the dead zone */
    CHECK(app_tilt_step(&t, &c, 9.81f * app_tilt_sine(2), 9.81f) == 0, "dead zone");
    /* gx = g sin 30, gy = g cos 30: full lock right; the other way left */
    CHECK(app_tilt_step(&t, &c, 4.905f, 8.4957f) == 32767, "full right");
    CHECK(app_tilt_step(&t, &c, -4.905f, 8.4957f) == -32767, "full left");
    c.invert = 1;
    CHECK(app_tilt_step(&t, &c, -4.905f, 8.4957f) == 32767, "inverted");
    c.invert = 0;
    /* flat on the table: straight */
    CHECK(app_tilt_step(&t, &c, 0.1f, 0.1f) == 0, "flat");
    /* calibrated tilted: that tilt is straight */
    app_tilt_calibrate(&t, 3.0f, 9.0f);
    CHECK(app_tilt_step(&t, &c, 3.0f, 9.0f) == 0, "calibrated");
}

/* ---- seeded runs ---- */
enum { FRAMES = 2400 };
static uint64_t run_touch(uint64_t seed, float aspect, FILE *dump)
{
    s_rng = seed * 0x9E3779B97F4A7C15ull + 1;
    app_touch_layout l;
    app_touch_layout_default(&l);
    app_touch_state s = {0};
    app_touch_finger f[10];
    int n = 0;
    uint64_t next_id = 1, h = 0xcbf29ce484222325ull;
    for (int fr = 0; fr < FRAMES; fr++) {
        const uint32_t r = rnd() % 16;
        if (r == 0 && n < 10)   /* a finger goes down */
            f[n++] = (app_touch_finger){next_id++, rndf(), rndf()};
        else if (r == 1 && n > 0) {   /* one lifts */
            const int k = (int)(rnd() % (uint32_t)n);
            f[k] = f[--n];
        }
        for (int i = 0; i < n; i++) {   /* every finger moves a little */
            f[i].x += (rndf() - 0.5f) * 0.03f, f[i].y += (rndf() - 0.5f) * 0.03f;
            f[i].x = f[i].x < 0.0f ? 0.0f : f[i].x > 1.0f ? 1.0f : f[i].x;
            f[i].y = f[i].y < 0.0f ? 0.0f : f[i].y > 1.0f ? 1.0f : f[i].y;
        }
        app_touch_out o;
        app_touch_step(&s, &l, aspect, f, n, &o);
        h = hash_out(h, &o);
        if (dump)
            fprintf(dump, "%d\t%d\t%d\t%d\t%d\t%d\t%d\t%#x\n", fr, o.axis[0], o.axis[1], o.axis[2], o.axis[3],
                    o.axis[4], o.axis[5], o.buttons);
    }
    return h;
}
static uint64_t run_tilt(uint64_t seed, int range, int dead, float smooth, int invert, FILE *dump)
{
    s_rng = seed * 0x9E3779B97F4A7C15ull + 7;
    app_tilt_cfg c = {range, dead, smooth, invert};
    app_tilt_state t = {0};
    uint64_t h = 0xcbf29ce484222325ull;
    float gx = 0.0f, gy = 9.81f;
    for (int fr = 0; fr < FRAMES; fr++) {
        if (fr == 600)
            app_tilt_calibrate(&t, gx, gy);
        /* a slow sweep with shake; now and then flat on the table */
        const float sweep = (float)((fr % 400) - 200) * (1.0f / 200.0f);
        const float shake = (rndf() - 0.5f) * 0.6f;
        if ((fr / 300) % 5 == 4)
            gx = shake, gy = shake * 0.5f;
        else
            gx = sweep * 9.0f + shake, gy = 9.81f - (sweep < 0 ? -sweep : sweep) * 4.0f;
        app_touch_out o = {{0}, 0};
        o.axis[APP_TOUCH_AXIS_LEFTX] = app_tilt_step(&t, &c, gx, gy);
        h = hash_out(h, &o);
        if (dump)
            fprintf(dump, "%d\t%d\n", fr, o.axis[0]);
    }
    return h;
}

typedef struct run { char name[32]; uint64_t hash; } run;
static int all_runs(run *r, const char *dump_name, FILE *dump)
{
    int n = 0;
    static const float aspects[] = {1.0f, 1.7777778f, 2.1666667f, 2.4f};
    for (int a = 0; a < 4; a++)
        for (uint64_t seed = 1; seed <= 4; seed++) {
            snprintf(r[n].name, sizeof r[n].name, "touch_a%d_s%u", a, (unsigned)seed);
            r[n].hash = run_touch(seed, aspects[a], dump_name && !strcmp(dump_name, r[n].name) ? dump : NULL);
            n++;
        }
    static const struct { int range, dead; float smooth; int invert; } cfgs[] = {
        {30, 3, 0.35f, 0}, {15, 0, 1.0f, 0}, {45, 5, 0.1f, 1}, {90, 89, 0.5f, 0}, {5, 4, 0.8f, 0}};
    for (int k = 0; k < 5; k++)
        for (uint64_t seed = 1; seed <= 3; seed++) {
            snprintf(r[n].name, sizeof r[n].name, "tilt_c%d_s%u", k, (unsigned)seed);
            r[n].hash = run_tilt(seed, cfgs[k].range, cfgs[k].dead, cfgs[k].smooth, cfgs[k].invert,
                                 dump_name && !strcmp(dump_name, r[n].name) ? dump : NULL);
            n++;
        }
    return n;
}

int main(int argc, char **argv)
{
    int record = 0;
    const char *tsv = TOUCH_TSV_DEFAULT, *dump = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--record"))
            record = 1;
        else if (!strcmp(argv[i], "--tsv") && i + 1 < argc)
            tsv = argv[++i];
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc)
            dump = argv[++i];
        else {
            fprintf(stderr, "usage: touch_check [--record] [--tsv FILE] [--dump RUN]\n");
            return 2;
        }
    }
    fixed();
    run r[64];
    const int n = all_runs(r, dump, stdout);
    if (dump)
        return s_fail != 0;
    if (record) {
        printf("# run\thash (touch_check.c; recorded by the x86-64 build)\n");
        for (int i = 0; i < n; i++)
            printf("%s\t%016" PRIx64 "\n", r[i].name, r[i].hash);
        return s_fail != 0;
    }
    FILE *fp = fopen(tsv, "r");
    if (!fp) {
        fprintf(stderr, "touch_check: no %s\n", tsv);
        return 1;
    }
    char line[256];
    int seen = 0, diff = 0;
    while (fgets(line, sizeof line, fp)) {
        char name[64];
        uint64_t h;
        if (line[0] == '#' || sscanf(line, "%63s %" SCNx64, name, &h) != 2)
            continue;
        int found = 0;
        for (int i = 0; i < n; i++)
            if (!strcmp(r[i].name, name)) {
                found = 1, seen++;
                if (r[i].hash != h) {
                    diff++;
                    fprintf(stderr, "touch_check: %s differs (%016" PRIx64 ", recorded %016" PRIx64 ")\n", name,
                            r[i].hash, h);
                }
            }
        if (!found)
            diff++, fprintf(stderr, "touch_check: %s in the file but not run\n", name);
    }
    fclose(fp);
    if (seen != n)
        diff++, fprintf(stderr, "touch_check: %d runs, %d in the file\n", n, seen);
    printf("touch_check: %d fixed checks failed, %d runs, %d different\n", s_fail, n, diff);
    return s_fail || diff;
}
