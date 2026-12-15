/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* beam_check.c: a game mode's beams (app/app_tags.h, "A GAME MODE'S BEAMS": party.fzmode's energy drain) made by the
 * program's own unit, app_tags.c, over a made-up race: no game, no disc, no renderer. The unit reads the race's memory
 * through sim_image.h; here that memory is an empty arena with only the words the beams read written into it: the
 * machines' drawn places, the view's matrix, projection and viewport, and the mode's block with the sign the mode
 * writes for a drawing seat (a seat's story record: of 68 to 83, n the seat drawn from + 1). What the rest of the
 * program would answer is answered below (the frame's number, the HUD, Mirror mode).
 *
 * Checked: who gets a beam (only a seat with the sign, a seat drawn from that is there and not itself); where its ends
 * are on the picture, against the projection worked here; its pieces (joined, in order, each inside the view, the
 * nearer the thicker and the greater its depth word); the cut before the camera and at the view's edges; a second
 * view of a split screen; Mirror mode; the fade in and out; and the followed racer's own word for the sound.
 * What it cannot check: the drawing (menu/menu_tags.c: the lines and points of light) and the sound, which need the
 * program. Built and run by beam_check.sh. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "app_driver_proto.h"
#include "app_hud.h"
#include "app_tags.h"
#include "sim_image.h"

/* ---- what the rest of the program answers ---- */
__thread uint8_t *ppc_mem_bias;
__thread int gfx_background, gfx_layer;
static uint64_t s_frame = 100;
static int s_mirror;
uint64_t app_frame_number(void) { return s_frame; }
uint32_t app_flat_slots_now(void) { return 0; }
const app_hud *app_hud_now(void) { return NULL; }   /* (no answer: drawn) */
int app_mirror_on(void) { return s_mirror; }
int app_start_test_tags(void) { return 0; }
int gfx_flat_slots(void) { return 0; }
int sim_img_out(uint32_t m, int restore) { (void)m, (void)restore; return 0; }
void ao_raw(adp_out *o, const char *s) { (void)o, (void)s; }
void ao_int(adp_out *o, long long v) { (void)o, (void)v; }
void ao_num(adp_out *o, double v) { (void)o, (void)v; }
void ao_str(adp_out *o, const char *s) { (void)o, (void)s; }

/* ---- the made-up race ---- */
#define SEATS 8u
#define MACHINES 0x80400000u
#define BLOCK 0x80500000u
#define GX 0x80600000u
#define STORY (7u * 0x1000u + 0xF10u)   /* mode_hud.h STORY, STORY_RECORD 8: +4 the flags (2: OBJECTS), +6 n, +7 of */
#define P00 1.3f                        /* the view's projection (perspective): x, y scales, the depth's two */
#define P11 1.7320508f
#define P22 (-0.0001f)
#define P23 (-0.10001f)

static int s_fails, s_checks;
static void check(int ok, const char *what, double a, double b)
{
    s_checks++;
    if (!ok) {
        s_fails++;
        printf("FAIL: %s: %f, wanted %f\n", what, a, b);
    }
}
static int near(double a, double b, double tol) { return fabs(a - b) <= tol; }

static void place(uint32_t seat, float x, float y, float z)
{
    const uint32_t m = MACHINES + seat * SIM_IMG_MACHINE_SIZE;
    sim_sf(m + SIM_IMG_MACHINE_DRAWN_X, x), sim_sf(m + SIM_IMG_MACHINE_DRAWN_Y, y), sim_sf(m + SIM_IMG_MACHINE_DRAWN_Z, z);
    sim_sf(m + SIM_IMG_MACHINE_UP_X, 0), sim_sf(m + SIM_IMG_MACHINE_UP_X + 4u, 1), sim_sf(m + SIM_IMG_MACHINE_UP_X + 8u, 0);
}
/* the mode's sign: `seat` draws from `from` (of 68 + bits); from -1: no sign; -2: the other signs' word (84 + bits) */
static void sign(uint32_t seat, int from, uint32_t bits)
{
    const uint32_t rec = BLOCK + STORY + seat * 8u;
    sim_s8(rec + 4u, from == -1 ? 0 : 2), sim_s8(rec + 6u, from >= 0 ? (uint8_t)(from + 1) : 0);
    sim_s8(rec + 7u, from == -1 ? 0 : (uint8_t)((from >= 0 ? 68u : 84u) + bits));
}
static void viewport(float x, float y, float w, float h)
{
    sim_sf(GX + 0x43Cu, x), sim_sf(GX + 0x440u, y), sim_sf(GX + 0x444u, w), sim_sf(GX + 0x448u, h);
    sim_sf(GX + 0x44Cu, 0), sim_sf(GX + 0x450u, 1);
}
static void setup(void)
{
    const size_t size = 0xE0001000u;
    ppc_mem_bias = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (ppc_mem_bias == MAP_FAILED) {
        perror("beam_check: the arena");
        _exit(2);
    }
    sim_s32(SIM_IMG_MODE, 1);                  /* a race of the image's */
    sim_s32(SIM_IMG_MODES + 4u, BLOCK);        /* with a game mode */
    sim_s32(SIM_MACHINE_ARRAY, MACHINES);
    sim_s8(SIM_MACHINE_N, (uint8_t)SEATS);
    sim_s32(SIM_IMG_SLOT + 4u, 0);             /* the view follows seat 0 */
    sim_s32(0x801A7058u, GX);                  /* the GX context */
    sim_s32(GX + 0x420u, 0);                   /* a perspective */
    sim_sf(GX + 0x424u, P00), sim_sf(GX + 0x428u, 0), sim_sf(GX + 0x42Cu, P11), sim_sf(GX + 0x430u, 0);
    sim_sf(GX + 0x434u, P22), sim_sf(GX + 0x438u, P23);
    viewport(0, 0, 640, 480);
    for (uint32_t i = 0; i < 12; i++)          /* the view matrix: the camera at the origin, looking down -z */
        sim_sf(0xE0000030u + 4u * i, i % 5u == 0 ? 1.0f : 0.0f);
    for (uint32_t s = 0; s < SEATS; s++)
        place(s, -6.0f + 3.0f * (float)s, -1.5f, -25.0f - 4.0f * (float)s);
}
static app_beam s_b[APP_BEAMS_MOST];
static int frame(uint32_t views)
{
    s_frame++;
    sim_s32(SIM_IMG_CONTROL + 124u, (uint32_t)s_frame);
    for (uint32_t v = 0; v < views; v++) {
        if (views == 2)
            viewport(320.0f * (float)v, 0, 320, 480);
        app_tags_view(v, 0);
        app_tags_view(v, 1);
    }
    return app_beams_frame(s_b, APP_BEAMS_MOST);
}
static void settle(void)   /* (a beam's fade is whole after BEAM_FADE_IN frames) */
{
    for (int i = 0; i < BEAM_FADE_IN + 2; i++)
        frame(1);
}
static void clear(void)
{
    for (uint32_t s = 0; s < SEATS; s++)
        sign(s, -1, 0);
    for (int i = 0; i < BEAM_FADE_OUT + 2; i++)
        frame(1);
}
/* a point of the world on the picture, worked here (the camera at the origin: the world is the view's space) */
static void project(float x, float y, float z, const float vp[4], int mirror, float *sx, float *sy)
{
    float xn = P00 * x / -z;
    const float yn = P11 * y / -z;
    if (mirror)
        xn = -xn;
    *sx = vp[0] + (xn + 1.0f) * 0.5f * vp[2], *sy = vp[1] + (1.0f - yn) * 0.5f * vp[3];
}
static const app_beam *beam_of(int n, int to, int view)
{
    for (int i = 0; i < n; i++)
        if (s_b[i].to == to && s_b[i].view == view)
            return &s_b[i];
    return NULL;
}
/* a whole beam's pieces: joined end to end, t rising from t_first to 1, inside the box */
static void pieces_hold(const app_beam *b, const float vp[4], const char *what)
{
    char w[96];
    for (int k = 0; k < b->n; k++) {
        snprintf(w, sizeof w, "%s: piece %d", what, k);
        check(b->piece[k].t1 > b->piece[k].t0, w, b->piece[k].t1, b->piece[k].t0);
        if (k > 0) {
            check(near(b->piece[k].x0, b->piece[k - 1].x1, 0.01) && near(b->piece[k].y0, b->piece[k - 1].y1, 0.01), w, b->piece[k].x0,
                  b->piece[k - 1].x1);
            check(near(b->piece[k].t0, b->piece[k - 1].t1, 1e-5), w, b->piece[k].t0, b->piece[k - 1].t1);
        }
        check(b->piece[k].x0 >= vp[0] - 0.01f && b->piece[k].x0 <= vp[0] + vp[2] + 0.01f && b->piece[k].x1 >= vp[0] - 0.01f &&
              b->piece[k].x1 <= vp[0] + vp[2] + 0.01f, w, b->piece[k].x1, vp[0] + vp[2]);
        check(b->piece[k].y0 >= vp[1] - 0.01f && b->piece[k].y1 <= vp[1] + vp[3] + 0.01f, w, b->piece[k].y1, vp[1] + vp[3]);
        check(b->piece[k].width >= BEAM_LEAST && b->piece[k].width <= BEAM_MOST, w, b->piece[k].width, BEAM_LEAST);
        check(b->piece[k].zdepth >= 0.0f && b->piece[k].zdepth <= 1.0f, w, b->piece[k].zdepth, 1);
    }
}

int main(void)
{
    static const float whole[4] = {0, 0, 640, 480}, left[4] = {0, 0, 320, 480}, right[4] = {320, 0, 320, 480};
    float x, y;
    setup();

    /* 1. no sign: no beam; the other signs' word (84 + bits, with a number in n) is no beam either */
    check(frame(1) == 0, "no sign: beams", 0, 0);
    sign(3, -2, 5);
    sim_s8(BLOCK + STORY + 3u * 8u + 6u, 2);
    check(frame(1) == 0, "the other signs' word: beams", 0, 0);
    check(app_beams_own() == 0, "no beam: the followed racer's word", app_beams_own(), 0);
    clear();

    /* 2. seat 1 draws from seat 2, both before the camera: the ends where the projection has them, the pieces whole */
    place(1, -4.0f, -1.0f, -20.0f), place(2, 6.0f, -2.0f, -60.0f);
    sign(1, 2, 0);
    int n = frame(1);
    check(n == 1, "one sign: beams", n, 1);
    check(near(s_b[0].alpha, 1.0 / BEAM_FADE_IN * (2.0 - 1.0 / BEAM_FADE_IN), 1e-4), "the first frame's fade", s_b[0].alpha, 0.234);
    settle();
    n = frame(1);
    const app_beam *b = beam_of(n, 1, 0);
    check(b != NULL && n == 1, "seat 1's beam", n, 1);
    if (b) {
        check(b->from == 2 && b->n == BEAM_PIECES && near(b->alpha, 1, 1e-6), "seat 1's beam: from, pieces, fade", b->n, BEAM_PIECES);
        project(6.0f, -2.0f + BEAM_HEIGHT, -60.0f, whole, 0, &x, &y);
        check(near(b->piece[0].x0, x, 0.02) && near(b->piece[0].y0, y, 0.02), "its start: the machine drawn from", b->piece[0].x0, x);
        project(-4.0f, -1.0f + BEAM_HEIGHT, -20.0f, whole, 0, &x, &y);
        check(near(b->piece[b->n - 1].x1, x, 0.02) && near(b->piece[b->n - 1].y1, y, 0.02), "its end: the drawer", b->piece[b->n - 1].x1, x);
        check(near(b->piece[0].t0, 0, 1e-6) && near(b->piece[b->n - 1].t1, 1, 1e-6), "its run: 0 to 1", b->piece[b->n - 1].t1, 1);
        pieces_hold(b, whole, "seat 1's beam");
        /* toward the drawer the pieces come nearer: thicker (or held at the least), their depth word greater (1 is the nearest) */
        for (int k = 1; k < b->n; k++) {
            check(b->piece[k].width >= b->piece[k - 1].width, "nearer: thicker", b->piece[k].width, b->piece[k - 1].width);
            check(b->piece[k].zdepth > b->piece[k - 1].zdepth, "nearer: the depth word greater", b->piece[k].zdepth, b->piece[k - 1].zdepth);
        }
        /* the last piece's thickness: BEAM_THICK metres at its middle's depth, in 1080ths of the picture's height */
        const float depth = 20.0f + 40.0f * 0.5f / BEAM_PIECES, thick = BEAM_THICK * P11 * 540.0f / depth;
        check(near(b->piece[b->n - 1].width, thick < BEAM_LEAST ? BEAM_LEAST : thick, 0.01), "the nearest piece's thickness",
              b->piece[b->n - 1].width, thick);
        check(b->phase >= 0.0f && b->phase < 1.0f, "the points' place", b->phase, 0);
    }
    check(app_beams_own() == 0, "others' beam: the followed racer's word", app_beams_own(), 0);

    /* 3. Mirror mode: the same beam, left and right swapped */
    s_mirror = 1;
    n = frame(1);
    b = beam_of(n, 1, 0);
    if (b) {
        project(-4.0f, -1.0f + BEAM_HEIGHT, -20.0f, whole, 1, &x, &y);
        check(near(b->piece[b->n - 1].x1, x, 0.02) && near(b->piece[b->n - 1].y1, y, 0.02), "Mirror mode: the drawer's end", b->piece[b->n - 1].x1, x);
    } else
        check(0, "Mirror mode: seat 1's beam", 0, 1);
    s_mirror = 0;

    /* 4. the sign gone: the beam fades out over BEAM_FADE_OUT frames, then is none */
    sign(1, -1, 0);
    n = frame(1);
    check(n == 1 && s_b[0].alpha < 1.0f && s_b[0].alpha > 0.8f, "the sign gone: the first frame of the fade", n ? s_b[0].alpha : -1, 0.99);
    int gone = 0;
    for (int i = 0; i < BEAM_FADE_OUT + 2 && !gone; i++)
        if (frame(1) == 0)
            gone = i + 2;
    check(gone > 0 && gone <= BEAM_FADE_OUT + 1, "the fade's end (frames)", gone, BEAM_FADE_OUT);

    /* 5. the machine drawn from behind the camera: the beam is cut BEAM_NEAREST before the camera */
    place(3, 2.0f, -1.0f, -30.0f), place(4, -3.0f, -1.0f, 10.0f);
    sign(3, 4, 0);
    settle();
    n = frame(1);
    b = beam_of(n, 3, 0);
    check(b != NULL, "one end behind the camera: a beam", n, 1);
    if (b) {
        const float c0 = (BEAM_NEAREST + 10.0f) / 40.0f;   /* (depths -10 to 30: where the beam passes BEAM_NEAREST) */
        check(b->n >= 1 && b->piece[0].t0 >= c0 - 1e-5f, "its first piece starts at or after the cut", b->piece[0].t0, c0);
        check(near(b->piece[b->n - 1].t1, 1, 1e-6), "and it reaches the drawer", b->piece[b->n - 1].t1, 1);
        pieces_hold(b, whole, "the cut beam");
    }
    /* both behind: none */
    place(3, 2.0f, -1.0f, 30.0f);
    for (int i = 0; i < 3; i++)
        n = frame(1);
    check(beam_of(n, 3, 0) == NULL, "both ends behind the camera: beams", n, 0);
    clear();

    /* 6. an end far off to the side: cut at the view's edge */
    place(5, 0.0f, -1.0f, -20.0f), place(6, 200.0f, -1.0f, -20.0f);
    sign(5, 6, 2);   /* (with another sign standing: the mode's 68 + bits) */
    settle();
    n = frame(1);
    b = beam_of(n, 5, 0);
    check(b != NULL, "one end off the picture: a beam", n, 1);
    if (b) {
        check(near(b->piece[0].x0, 640.0, 0.02), "cut at the right edge", b->piece[0].x0, 640);
        check(b->piece[0].t0 > 0.5f, "its run starts where it comes into the view", b->piece[0].t0, 0.9);
        pieces_hold(b, whole, "the edge's beam");
    }
    clear();

    /* 7. signs the program must not follow: a seat drawing from itself, from a seat that is not there, from seat 0 - 1 */
    sign(2, 2, 0), sign(3, (int)SEATS, 0);
    sim_s8(BLOCK + STORY + 4u * 8u + 4u, 2), sim_s8(BLOCK + STORY + 4u * 8u + 6u, 0), sim_s8(BLOCK + STORY + 4u * 8u + 7u, 70);
    for (int i = 0; i < 4; i++)
        n = frame(1);
    check(n == 0, "signs that name no other machine: beams", n, 0);
    clear();

    /* 8. the followed racer (seat 0): drawn from (2), drawing (1), both (3); and gone a frame after the last beam */
    place(0, 0.0f, -1.5f, -8.0f), place(1, -4.0f, -1.0f, -20.0f), place(2, 6.0f, -2.0f, -60.0f);
    sign(2, 0, 0);
    frame(1);
    check(app_beams_own() == 2, "the followed racer is drawn from", app_beams_own(), 2);
    sign(0, 1, 0);
    frame(1);
    check(app_beams_own() == 3, "and draws too", app_beams_own(), 3);
    sign(2, -1, 0);
    frame(1);
    check(app_beams_own() == 1, "draws alone", app_beams_own(), 1);
    sign(0, -1, 0);
    frame(1);
    check(app_beams_own() == 0, "neither", app_beams_own(), 0);
    clear();

    /* 9. a split screen's two views: each its own beam of the same pair, inside its own half */
    place(1, -4.0f, -1.0f, -20.0f), place(2, 6.0f, -2.0f, -60.0f);
    sign(1, 2, 0);
    for (int i = 0; i < BEAM_FADE_IN + 2; i++)
        n = frame(2);
    check(n == 2, "two views: beams", n, 2);
    const app_beam *b0 = beam_of(n, 1, 0), *b1 = beam_of(n, 1, 1);
    check(b0 && b1, "a beam a view", n, 2);
    if (b0 && b1) {
        pieces_hold(b0, left, "the left view's beam");
        pieces_hold(b1, right, "the right view's beam");
        project(-4.0f, -1.0f + BEAM_HEIGHT, -20.0f, right, 0, &x, &y);
        check(near(b1->piece[b1->n - 1].x1, x, 0.02) && near(b1->piece[b1->n - 1].y1, y, 0.02), "the right view's drawer's end",
              b1->piece[b1->n - 1].x1, x);
    }

    /* 10. no game mode in the race: nothing, whatever the memory holds */
    sim_s32(SIM_IMG_MODES + 4u, 0);
    viewport(0, 0, 640, 480);
    n = frame(1);
    check(n == 0 && app_beams_own() == 0, "no mode's block: beams", n, 0);

    printf("beam_check: %d checks, %d failed\n", s_checks, s_fails);
    printf(s_fails ? "beam_check: FAILED\n" : "beam_check: PASS\n");
    return s_fails ? 1 : 0;
}
