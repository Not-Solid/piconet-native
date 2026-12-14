/* sim_rules_mode.c: the game mode's rule sites (rule-sites-mode.tsv; the image's sites_mode.py, sites_combat.py and
 * sites_wreck.py). Each function is its image routine read instruction by instruction: the same words read in the same
 * order, the same float operations at the same widths (ppc_ops.h), the same fallbacks. With the mode word 0 (a plain
 * start), no mode block (memmap.MODES +4 is 0: every race made before modes) or a word of the block at 0, each gives
 * back the stock value or does nothing, so the game's own path runs unchanged. The race block's RACE_WRECK_SLIDE gates
 * the wreck's two sites the same way.
 *
 * The display sites (sites_modehud.py) are presentation: sim_rules_modehud.c (mode_banners, called by the mode point
 * here; mode_story is sim_rules_preload.c).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "sim_arena.h"
#include "ppc_ops.h"
#include "ppc_mtx.h"

/* a seat record's flags (sites_mode.py; port/core/src/mode.h) */
#define SEAT_HELD 4u
#define SEAT_EXPLODE 16u
#define SEAT_DAMAGE 128u
/* never held: frozen, broken down, out of the course, finished, retired, destroyed (sites_mode.py NOT_HELD) */
#define NOT_HELD (0x8000u | 0x80u | 0x800u | 0x10000u | 0x08000000u | 0x40000000u)
#define RESTORING 0x214u                         /* M+0x214: the restore's countdown (u16) */
#define FN_HURT 0x24F10u                         /* fn_1_24F10: the game's damage (r3 the machine, f1 the amount) */
#define FN_DESTROY 0x25004u                      /* fn_1_25004: the game's explosion (r3 the machine) */
#define DOUBLE_216 216.0                         /* the stack's 0x406B0000_00000000: 1 m a step = 216 km/h */

/* The mode test and the block: 0 when the site takes the stock way (`test` then MODES +4 and `cmplwi 12, 0`). */
static uint32_t mode_block(void) { return sim_img_race_on() ? sim_img_modes() : 0u; }

/* the host call HOST_MODE (`@bl host_mode`) */
static void host_mode(const char *site)
{
    if (sim_host_mode)
        sim_host_mode();
    else
        sim_missing(site);
}

/* ---- the hold (mode_held, mode_hold) ---- */

/* mode_held: the record says HELD this step and the machine is in none of the NOT_HELD states */
static int held(uint32_t m, uint32_t rec)
{
    if (!(sim_g32(rec) & SEAT_HELD))
        return 0;
    return (sim_g32(m) & NOT_HELD) == 0;
}

/* P's squared length as the routine sums it: fmuls, fmadds, fmadds */
static float momentum_squared(uint32_t m)
{
    float x = sim_gf(m + 0x94u), y = sim_gf(m + 0x98u), z = sim_gf(m + 0x9Cu);
    float s = ppc_fmuls(x, x);
    s = ppc_fmadds(y, y, s);
    return ppc_fmadds(z, z, s);
}

/* mode_hold: r3 the machine, r4 its record, r5 not 0 for the read-out too */
static void hold(uint32_t m, uint32_t rec, int readout)
{
    double d = (double)sim_gf(rec + 12u) / DOUBLE_216;                 /* lfs 1, 12(30); fdiv 3, 1, 2 */
    sim_sf(m + 0x224u, ppc_frsp(d));                                   /* frsp 4, 3; stfs 4, 0x224(31) */
    float t = ppc_frsp(d * (double)sim_gf(m + 0x8u));                  /* lfs 5, 8(31); fmul 6, 3, 5; frsp 6, 6 */
    float s2 = momentum_squared(m);
    if (s2 == 0.0f) {                                                  /* fcmpu 0, 1, 7 (0.0f); beq mhold_nose */
        float n = -t;                                                  /* fneg 6, 6 */
        sim_sf(m + 0x94u, ppc_fmuls(sim_gf(m + 0xF4u), n));
        sim_sf(m + 0x98u, ppc_fmuls(sim_gf(m + 0x104u), n));
        sim_sf(m + 0x9Cu, ppc_fmuls(sim_gf(m + 0x114u), n));
    } else {
        float k = ppc_fdivs(t, ppc_mtx_lbl_8006D0B4((double)s2));      /* bl SQRT; fdivs 0, 6, 1 */
        sim_sf(m + 0x94u, ppc_fmuls(sim_gf(m + 0x94u), k));
        sim_sf(m + 0x98u, ppc_fmuls(sim_gf(m + 0x98u), k));
        sim_sf(m + 0x9Cu, ppc_fmuls(sim_gf(m + 0x9Cu), k));
    }
    if (!readout)
        return;
    float r = ppc_mtx_lbl_8006D0B4((double)momentum_squared(m));
    float q = ppc_fdivs(r, sim_gf(m + 0x8u));                          /* lfs 0, 8(31); fdivs 0, 1, 0 */
    sim_sf(m + 0x17Cu, ppc_frsp(DOUBLE_216 * (double)q));              /* fmul 0, 2, 0; frsp 0, 0 */
}

/* mode_explode: the game's explosion with the motion written back as it was (P, +0xA0 to +0xA8, +0x224, +0x17C) */
static void explode(uint32_t m)
{
    static const uint32_t kept[8] = {0x94u, 0x98u, 0x9Cu, 0xA0u, 0xA4u, 0xA8u, 0x224u, 0x17Cu};
    uint32_t w[8];
    for (int i = 0; i < 8; i++)
        w[i] = sim_g32(m + kept[i]);
    sim_call_v1(SIM_TEXT(FN_DESTROY), m);
    for (int i = 0; i < 8; i++)
        sim_s32(m + kept[i], w[i]);
}

/* ---- the rolling start's one placing (core mode.cpp RollLines) ----
 * The rolling start on the racing lines (the owner, 2026-11-13: "Try5 we keep"): at the countdown's first step the core
 * asks, by a seat record's ROLL_PLACE, for its machine to be put at its spot (memmap.MODE_ROLL_SPOTS: +0 the course
 * distance, +4 the place across the road, a fraction of its width). The 0.6.5 image put it there with the game's
 * "put racer at course distance" (fn_1_85F90, the restore's placing fn_1_892FC inside); natively that lost seats before
 * GO on four courses (rollstart-2, 2026-12-05), for two reasons of that routine's and one of what follows it in a
 * restore, so the placing is now composed here of the game's own pieces:
 * - fn_1_85F90 calls the start set-up fn_1_23500 through a declaration without a prototype (car.c `extern void
 *   fn_1_23500();`), so natively the speed reaches it as a double and the callee reads the low half of its bits: 0 for
 *   1000 km/h exactly (the set-up's moving half skipped: the machine hops off the road for two steps, and on a climb
 *   falls through it: Trident), garbage otherwise (a tiny, a huge or a non-finite momentum: the NaN guard below). Here
 *   fn_1_23500 is called with its real prototype, as fn_1_85F70 (the grid's start) does.
 * - fn_1_892FC, a restore's placing, puts the machine at the line's x and z but the centre line's height, and looks for
 *   the road along the record's up from 1000 m below to 1000 m above, keeping the lowest surface: on a split into
 *   decks the lower deck's (Serial Gaps, where the upper deck's lines were put 250 m down), and on a banked bend a point
 *   up to 8 m beside the line (Meteor Stream). Here the ray goes through the line's own point (fn_1_207DC on the line's
 *   own record, as the game builds its CPU lines in fn_1_C3A0C) and reaches ROLL_REACH either side of it, then
 *   farther in slabs twice as deep each time, so the surface found is the nearest to the line's point: the line's
 *   road there (on Surface Slide the right half of the road runs 20 m under the course's surface); the rest is
 *   fn_1_892FC's own way (the four hover corners' rays for the
 *   surface's normal, the restore's height over it), but in the point's own road frame (fn_1_207DC's mtxA: on a pipe
 *   or a curved edge the surface's, turned about the road; fn_1_892FC's record frame is the floor's, so on a pipe's
 *   wall or roof the corners' rays ran along the wrong up and the machine was put upside down: Long Pipe).
 * - a restore does not end at its placing: its drop (fn_1_2BF8C) settles the machine with one corner sweep before it
 *   drives (roll_settle below). Without it the first step's corner queries have no history, and where decks or
 *   branches meet the game takes the corners for off the road and the machine falls through (Serial Gaps' lower deck,
 *   Meteor Stream's second branch).
 * - the spot's checkpoint (P+0x140) is the one the machine's position is in (fn_1_21644), not the distance's: at a
 *   seam they differ by a hair, and the seeding's checkpoint list (P+0x9C, fn_1_216F0) is then empty, so the sweep
 *   takes the machine for off the road and it drops 0.4 m in two steps (Intersection, Spiral, Sonic Oval). */
#define ROLL_PROGRESS 0x49Cu                     /* M+0x49C the progress record P */
#define ROLL_P_CHECKPOINTS 0x120u                /* P+0x120 a record's checkpoint (4), +0x130 its fraction (4) */
#define ROLL_P_SPOT 0x140u                       /* P+0x140 checkpoint, +0x144 fraction, +0x148 position */
#define ROLL_P_LAP_STEPS 0x160u                  /* P+0x160: the lap's clock, kept over the placing */
#define ROLL_CORNERS 0x244u                      /* M+0x244: the four hover corners, 0x5C each, +8 the offset */
#define ROLL_MTXA 0xE0000000u                    /* mtxA, the locked cache's current matrix (float[3][4]) */
#define ROLL_REACH 5.0f                          /* m either side of the line's point the road is looked for first */
#define ROLL_FAR 1000.0f                         /* m: no farther (fn_1_892FC's ray, 1000 m either side) */
#define ROLL_HEIGHT 1.0f                         /* m over the road (fn_1_892FC's last translate) */
#define ROLL_ROAD_MASK 0x880001u                 /* fn_1_892FC's ray kinds; + 0x80000000 >> the record */
typedef int32_t (*roll_at_distance_fn)(float *out, int32_t start, float x);              /* fn_1_214C4 */
typedef int32_t (*roll_find_fn)(void *pos, float *frac, intptr_t start);  /* fn_1_21644 (void *start, returns it) */
typedef void (*roll_course_frame_fn)(int32_t index, void *arg1, float t);                /* fn_1_17920 */
typedef uint8_t *(*roll_work_fn)(void);                                                  /* fn_1_14F04 */
typedef void (*roll_on_road_fn)(void *frame, void *out, float x);                       /* fn_1_207DC */
typedef int32_t (*roll_ray_fn)(void *from, void *to, float *t, void *normal, uint32_t kinds, void *checkpoints,
                               int32_t records, void *a7, void *a8, void *car);         /* fn_1_15578 */
typedef void (*roll_start_fn)(void *car, float speed);                                  /* fn_1_23500 */
typedef void (*roll_light_reset_fn)(void *progress, int value);                         /* fn_1_23640 */
typedef void (*roll_seed_fn)(void *car, void *arg1);                                    /* fn_1_8A190 */

/* mode_roll_road: the road record of the frame just asked for (fn_1_17920), for machine m: record 0 on a single road;
 * on a split, where record 0 is empty (fn_1_207DC panics on it: `coli.c m_search`, the game stands), its driver's own
 * branch as the game's pre-pass has it (fn_1_C42F4: its line number % the branches + 1; fn_1_C3A0C builds the line's
 * points on the same record). The work's +0x1C is the frame's record count (a split: one more than its branches); the
 * records are 0x80 bytes from work + 0x400. */
static uint8_t *roll_road(uint32_t m)
{
    uint8_t *work = ((roll_work_fn)sim_fn_host(SIM_TEXT(0x14F04)))();
    uint32_t records = sim_ld32(work + 0x1C);                          /* lwz 9, 0x1C(3) */
    uint8_t *road = work + 0x400;
    if ((int32_t)records <= 1)                                         /* cmpwi 9, 1; ble */
        return road;
    uint32_t cb = sim_g32(m + 0x484u), line = 0;
    if (cb != 0)
        line = sim_g8(cb + 0x31u);                                     /* lbz 11, 0x31(12) */
    uint32_t branches = records - 1;
    return road + (((line % branches) + 1u) << 7);                     /* divwu, mullw, subf; +1; slwi 7 */
}

/* a 3-vector of the routines' memory (big-endian: the callees read and write it through the memory rule) */
static void roll_cross(const uint8_t *a, const uint8_t *b, uint8_t *out)   /* fn_1_892FC_cross: out = a x b */
{
    float ax = sim_ldf(a), ay = sim_ldf(a + 4), az = sim_ldf(a + 8);
    float bx = sim_ldf(b), by = sim_ldf(b + 4), bz = sim_ldf(b + 8);
    float x = ay * bz, y = az * bx, z = ax * by;
    x -= az * by;
    z -= ay * bx;
    y -= ax * bz;
    sim_stf(out, x);
    sim_stf(out + 4, y);
    sim_stf(out + 8, z);
}

static int roll_finite(float x) { return __builtin_isfinite(x); }

/* Machine m put on the road of its line at the point fn_1_207DC just gave (`pt`, mtxA its road's frame there), the
 * checkpoint and fraction of its distance (cp, frac), and started at `speed` (fn_1_23500: position, frame, momentum
 * along the nose, the start words). As fn_1_892FC from its choice of the road on: the record checkpoints of P for the
 * ray, the ray (the record's own kind first, then any), the corners' normal, in the point's road frame at the hit. */
static void roll_put(uint32_t m, uint8_t *work, uint8_t *road, const uint8_t *pt, int32_t cp, float frac, float speed)
{
    roll_ray_fn ray = (roll_ray_fn)sim_fn_host(SIM_TEXT(0x15578));
    void *car = sim_host(m);
    uint32_t p = sim_g32(m + ROLL_PROGRESS);
    int32_t records = (int32_t)sim_ld32(work + 0x1C);
    uint32_t branch = (uint32_t)((road - (work + 0x400)) >> 7);
    uint32_t v32[4 * 3], to32[3], t32[1], n32[3], nrm32[3], e32[3], u32v[3], w32[3];
    uint8_t *v = (uint8_t *)v32, *to = (uint8_t *)to32, *nrm = (uint8_t *)nrm32, *e2 = (uint8_t *)e32;
    uint8_t *u = (uint8_t *)u32v, *w = (uint8_t *)w32;
    __builtin_memset(v32, 0, sizeof v32);
    __builtin_memset(t32, 0, sizeof t32);
    __builtin_memset(n32, 0, sizeof n32);
    int32_t hit = 0;
    /* fn_1_203E4 gives a frame (its noOut 0) turned half about the road for a record drawn from its other side (+0x7C
     * bit 1) on a pipe or a curved edge (0x1C00000): a cylinder's outside, whose up is away from the axis. fn_1_207DC
     * asks only for the point, so the turn is made here (fn_1_203E4_flip), before the rays: they find the road when
     * they cross it upward in its own frame */
    uint32_t rflags = sim_ld32(road + 0x7C);
    if ((rflags & 1u) && (rflags & 0x1C00000u))
        ppc_mtx_mathutil_mtxA_rotate_z__fzgx_offset_C(0.0f, -1.0f);
    if (p != 0) {
        for (int32_t i = 0; i < records && i < 4; i++) {
            sim_s32(p + ROLL_P_CHECKPOINTS + 4u * (uint32_t)i, (uint32_t)cp);
            sim_sf(p + ROLL_P_CHECKPOINTS + 0x10u + 4u * (uint32_t)i, frac);
        }
        for (uint32_t i = 0; i < 3; i++)
            sim_s32(p + ROLL_P_SPOT + 8u + 4u * i, sim_ld32(pt + 4u * i));
        uint32_t kinds = ROLL_ROAD_MASK | (branch < 4 ? 0x80000000u >> branch : 0u);
        /* the road nearest the point along its up: ROLL_REACH either side first, then slabs twice as far each time,
         * the one below before the one above, out to fn_1_892FC's own reach (a road shaped below its course's surface:
         * Surface Slide's sunken half, 20 m under the point) */
        for (float r = 0.0f; hit == 0 && r < ROLL_FAR; r = r == 0.0f ? ROLL_REACH : r * 2.0f) {
            for (int side = r == 0.0f ? 1 : 0; hit == 0 && side < 2; side++) {
                float lo = r == 0.0f ? -ROLL_REACH : side == 0 ? -2.0f * r : r;
                float hi = r == 0.0f ? ROLL_REACH : side == 0 ? -r : 2.0f * r;
                lo = lo < -ROLL_FAR ? -ROLL_FAR : lo;
                hi = hi > ROLL_FAR ? ROLL_FAR : hi;
                ppc_mtx_lbl_8006E1D8((float *)v, 0.0f, lo, 0.0f);
                ppc_mtx_lbl_8006E1D8((float *)to, 0.0f, hi, 0.0f);
                ppc_mtx_lbl_8006DAEC();
                hit = ray(v, to, (float *)t32, n32, kinds, sim_host(p + ROLL_P_CHECKPOINTS), records, 0, 0, car);
                ppc_mtx_lbl_8006DBE4();
                if (hit == 0)
                    hit = ray(v, to, (float *)t32, n32, kinds & 0x07FFFFFFu, sim_host(p + ROLL_P_CHECKPOINTS), records,
                              0, 0, car);
                ppc_mtx_lbl_8006DB30();
            }
        }
    }
    if (hit != 0) {
        sim_sf(ROLL_MTXA + 0x0Cu, sim_ldf(v));
        sim_sf(ROLL_MTXA + 0x1Cu, sim_ldf(v + 4));
        sim_sf(ROLL_MTXA + 0x2Cu, sim_ldf(v + 8));
        static const uint8_t quads[5][4] = {{2, 1, 0, 3}, {2, 3, 1, 3}, {0, 2, 3, 2}, {3, 1, 0, 1}, {1, 0, 2, 0}};
        uint32_t bits = 0;
        for (uint32_t k = 0; k < 4; k++) {
            uint32_t c = m + ROLL_CORNERS + 0x5Cu * k + 8u;
            float cx = sim_gf(c), cy = sim_gf(c + 4u), cz = sim_gf(c + 8u);
            ppc_mtx_lbl_8006E1D8((float *)(v + 12u * k), cx, cy - ROLL_REACH, cz);
            ppc_mtx_lbl_8006E1D8((float *)to, cx, ROLL_REACH + cy, cz);
            ppc_mtx_lbl_8006DAEC();
            if (ray(v + 12u * k, to, (float *)t32, n32, ROLL_ROAD_MASK, sim_host(p + ROLL_P_CHECKPOINTS), records, 0, 0,
                    car) != 0)
                bits |= 1u << k;
            ppc_mtx_lbl_8006DB30();
        }
        const uint8_t *q = bits == 0xF ? quads[0] : bits == 0xE ? quads[1] : bits == 0xD ? quads[2]
                         : bits == 0xB ? quads[3] : bits == 0x7 ? quads[4] : 0;
        if (q != 0) {
            for (uint32_t i = 0; i < 3; i++) {
                sim_stf(nrm + 4u * i, sim_ldf(v + 12u * q[0] + 4u * i) - sim_ldf(v + 12u * q[1] + 4u * i));
                sim_stf(e2 + 4u * i, sim_ldf(v + 12u * q[2] + 4u * i) - sim_ldf(v + 12u * q[3] + 4u * i));
            }
            roll_cross(nrm, e2, nrm);
            if (roll_finite(ppc_mtx_lbl_8006D668((float *)nrm))) {
                /* the normal on the road's side: the frame of a record drawn from its other side is mirrored (fn_1_203E4
                 * scales its up by -1), and the corners' cross product turns with it */
                float up = sim_ldf(nrm) * sim_gf(ROLL_MTXA + 0x04u) + sim_ldf(nrm + 4) * sim_gf(ROLL_MTXA + 0x14u) +
                           sim_ldf(nrm + 8) * sim_gf(ROLL_MTXA + 0x24u);
                if (up < 0.0f)
                    for (uint32_t i = 0; i < 3; i++)
                        sim_stf(nrm + 4u * i, -sim_ldf(nrm + 4u * i));
                sim_stf(u, sim_gf(ROLL_MTXA + 0x08u));
                sim_stf(u + 4, sim_gf(ROLL_MTXA + 0x18u));
                sim_stf(u + 8, sim_gf(ROLL_MTXA + 0x28u));
                roll_cross(nrm, u, w);
                int bad = !roll_finite(ppc_mtx_lbl_8006D668((float *)w));
                roll_cross(w, nrm, u);
                if (!bad && roll_finite(ppc_mtx_lbl_8006D668((float *)u))) {
                    static const uint32_t col[3] = {0x00u, 0x10u, 0x20u};
                    for (uint32_t i = 0; i < 3; i++) {
                        sim_sf(ROLL_MTXA + col[i] + 0x0u, sim_ldf(w + 4u * i));
                        sim_sf(ROLL_MTXA + col[i] + 0x4u, sim_ldf(nrm + 4u * i));
                        sim_sf(ROLL_MTXA + col[i] + 0x8u, sim_ldf(u + 4u * i));
                    }
                }
            }
        }
    }
    ppc_mtx_lbl_8006E0B4(0.0f, ROLL_HEIGHT, 0.0f);
    ((roll_start_fn)sim_fn_host(SIM_TEXT(0x23500)))(car, speed);
}

/* mode_roll_settle: the restore's settle (fn_1_2BF8C, its drop at 20 steps left, after fn_1_8A190): the four body
 * points' last points (+0xC) set to the point ROLL_SETTLE over the machine (its matrix, M+0x594, translated along its
 * up), then one corner sweep, fn_1_25A14, from there. It leaves what a machine on the road has from the step before:
 * the corners' track queries (M+0x488's pairs), so the first step's queries have their history. Without it the first
 * step queries with none, and where two decks or branches meet (Serial Gaps' decks, Meteor Stream's split) the game
 * takes the corners for off the road (fn_1_25A14's found path: all four flagged 0x20, a push of the hover height down
 * the up) and the machine falls through. It comes after the progress seeding, as in the restore: the queries search
 * from P's record checkpoints (P+0x98, P+0x9C). */
#define ROLL_SETTLE 1.0f                         /* m over the machine (fn_1_2BF8C: lbl_1_rodata_854) */
#define ROLL_MATRIX 0x594u                       /* M+0x594 the machine's matrix with its position */
#define ROLL_BODY 0x3B4u                         /* M+0x3B4 the four body points, 0x30 each, +0xC the last point */
typedef int32_t (*roll_sweep_fn)(void *car);                                            /* fn_1_25A14 */
static void roll_settle(uint32_t m)
{
    ppc_mtx_lbl_8006DAEC();                                            /* bl lbl_8006DAEC */
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(m + ROLL_MATRIX));
    ppc_mtx_lbl_8006E0B4(0.0f, ROLL_SETTLE, 0.0f);                     /* lfs 1, 0x84C; lfs 2, 0x854; fmr 3, 1 */
    for (uint32_t i = 0; i < 4; i++) {                                 /* psvec_set(M + 0x3C0 + 0x30 i, mtxA's T) */
        uint32_t last = m + ROLL_BODY + 0x30u * i + 0xCu;
        sim_sf(last, sim_gf(ROLL_MTXA + 0x0Cu));
        sim_sf(last + 4u, sim_gf(ROLL_MTXA + 0x1Cu));
        sim_sf(last + 8u, sim_gf(ROLL_MTXA + 0x2Cu));
    }
    ((roll_sweep_fn)sim_fn_host(SIM_TEXT(0x25A14)))(sim_host(m));     /* bl fn_1_25A14 */
    ppc_mtx_lbl_8006DB30();                                            /* bl lbl_8006DB30 */
}

/* mode_roll_place: machine m put at spot's course distance (+0) and place across the road (+4) on its line's road
 * (roll_put); the progress record seeded from the spot, so the first crossing of the line counts no lap; its flags
 * (but 0x400, the start set-up's), energy, KOs, top speed and lap clock kept; started at its speed M+0x17C and the
 * momentum along the nose; settled as a restore's drop does (roll_settle). The routine's frame (`fr`, big-endian: the
 * callees read and write it through the memory rule) holds +0x10 the point, +0x1C the fraction, +0x28 the checkpoint. */
static void roll_place(uint32_t m, uint32_t spot)
{
    uint32_t fr32[0x30 / 4];
    uint8_t *fr = (uint8_t *)fr32;
    __builtin_memset(fr32, 0, sizeof fr32);
    void *car = sim_host(m);
    uint32_t flags = sim_g32(m);
    uint32_t energy = sim_g32(m + 0x184u);
    uint32_t kos = sim_g8(m + 0x482u);
    uint32_t top = sim_g32(m + 0xD8u);
    uint32_t p = sim_g32(m + ROLL_PROGRESS);
    uint32_t lap_steps = p != 0 ? sim_g32(p + ROLL_P_LAP_STEPS) : 0;
    float speed = ppc_canon(sim_gf(m + 0x17Cu));
    int32_t cp = ((roll_at_distance_fn)sim_fn_host(SIM_TEXT(0x214C4)))((float *)(fr + 0x1C), 0,
                                                                      ppc_canon(sim_gf(spot)));
    sim_st32(fr + 0x28, (uint32_t)cp);
    ((roll_course_frame_fn)sim_fn_host(SIM_TEXT(0x17920)))(cp, 0, ppc_canon(sim_ldf(fr + 0x1C)));
    uint8_t *work = ((roll_work_fn)sim_fn_host(SIM_TEXT(0x14F04)))();
    uint8_t *road = roll_road(m);
    ((roll_on_road_fn)sim_fn_host(SIM_TEXT(0x207DC)))(road, fr + 0x10, ppc_canon(sim_gf(spot + 4u)));
    roll_put(m, work, road, fr + 0x10, cp, ppc_canon(sim_ldf(fr + 0x1C)), speed);
    /* the spot's checkpoint is the one the machine is in, found from the distance's as fn_1_8A1B4 finds it each step
     * (fn_1_21644). At a seam the distance's own can end a hair before the machine's position across the road; the
     * seeding's query (fn_1_216F0 on the spot's checkpoint, P+0x9C) then has none, the settle's sweep takes the machine
     * for off the road and it drops for two steps (Intersection, Spiral, Sonic Oval) */
    sim_st32(fr + 0x28, (uint32_t)((roll_find_fn)sim_fn_host(SIM_TEXT(0x21644)))(sim_host(m + 0x7Cu),
                                                                                (float *)(fr + 0x1C), (intptr_t)cp));
    p = sim_g32(m + ROLL_PROGRESS);
    if (p != 0) {
        sim_s32(p + ROLL_P_SPOT, sim_ld32(fr + 0x28));
        sim_s32(p + ROLL_P_SPOT + 4u, sim_ld32(fr + 0x1C));
        sim_s32(p + ROLL_P_SPOT + 8u, sim_g32(m + 0x7Cu));
        sim_s32(p + ROLL_P_SPOT + 12u, sim_g32(m + 0x80u));
        sim_s32(p + ROLL_P_SPOT + 16u, sim_g32(m + 0x84u));
        ((roll_light_reset_fn)sim_fn_host(SIM_TEXT(0x23640)))(sim_host(p), 0);
        ((roll_seed_fn)sim_fn_host(SIM_TEXT(0x8A190)))(car, (void *)(uintptr_t)1);
        sim_s32(sim_g32(m + ROLL_PROGRESS) + ROLL_P_LAP_STEPS, lap_steps);
    }
    sim_s32(m, (sim_g32(m) & 0x400u) | flags);
    sim_s32(m + 0x184u, energy);
    sim_s8(m + 0x482u, (uint8_t)kos);
    sim_s32(m + 0xD8u, top);
    float length = ppc_mtx_lbl_8006D0B4((double)momentum_squared(m)); /* fmuls, fmadds, fmadds; bl SQRT */
    /* (a guard: a non-finite length would make the momentum along the nose inf and NaN and lose the machine at once.
     * The start set-up called through fn_1_85F90 left such momenta (Slim-Line Slits, Screw Drive, Thunder Road); with
     * its real prototype it gives speed / 216 x the weight. Such a length is 0: the mode's hold right after this turns
     * a still machine along its nose at the held speed) */
    if (!(length <= 3.4028234663852886e38f))
        length = 0.0f;
    float n = -length;                                                 /* fneg 1, 1 */
    sim_sf(m + 0x94u, ppc_fmuls(sim_gf(m + 0xF4u), n));
    sim_sf(m + 0x98u, ppc_fmuls(sim_gf(m + 0x104u), n));
    sim_sf(m + 0x9Cu, ppc_fmuls(sim_gf(m + 0x114u), n));
    roll_settle(m);
}

/* ---- mode_point: fn_1_850C4 0x8548C, after the race pass's callbacks ---- */
typedef int32_t (*sim_fn_hurt)(void *, float);
void sim_rule_mode_banners(void);   /* sim_rules_modehud.c: stock_banner's banner for the local seat */

void sim_rule_mode_point(void)
{
    if (!mode_block())
        return;
    host_mode("mode_point: the host's mode engine (memmap.HOST_MODE)");
    sim_rule_mode_banners();                                           /* bl mode_banners (sim_rules_modehud.c) */
    uint32_t blk = sim_img_modes();                                    /* lwz 28, 4(28): read again after the host */
    uint32_t rec = blk + SIM_IMG_MODE_SEATS;
    uint32_t m = sim_g32(SIM_CM + 0x18u);                              /* lwz 27, 0x18(31), r31 the car manager */
    int32_t n = (int8_t)sim_g8(SIM_CM + 0x2Au);                        /* lbz 26, 0x2A(31); extsb. */
    if (n <= 0)
        return;
    uint32_t stat = blk + SIM_IMG_MODE_STATS;                          /* addi 25, 28, MODE_STATS */
    uint32_t spot = blk + SIM_IMG_MODE_ROLL_SPOTS;                     /* addi 24, 28, MODE_ROLL_SPOTS (0.6.5's image) */
    do {
        if (sim_g32(rec) & SEAT_DAMAGE)
            ((sim_fn_hurt)sim_fn_host(SIM_TEXT(FN_HURT)))(sim_host(m),
                ppc_canon(sim_gf(stat + SIM_IMG_MODE_STAT_DAMAGE)));  /* lfs 1, STAT_DAMAGE(25); bl fn_1_24F10 */
        if (sim_g32(rec) & SEAT_EXPLODE)
            explode(m);
        if (sim_g32(rec) & SIM_IMG_MODE_ROLL_PLACE)                    /* the rolling start's one placing */
            roll_place(m, spot);
        if (held(m, rec) && sim_g16(m + RESTORING) == 0)
            hold(m, rec, 1);
        m += SIM_IMG_MACHINE_SIZE;
        rec += SIM_IMG_MODE_SEAT;
        stat += SIM_IMG_MODE_STAT;
        spot += SIM_IMG_MODE_ROLL_SPOT;
    } while (--n != 0);                                                /* addic. 26, 26, -1; bne */
}

/* ---- mode_pair: fn_1_850C4 0x8514C, a pair's contact (i, j; a = M[i], b = M[j]) ---- */

/* the no-contact row's bit for the other seat: rlwnm. 0, row, (other + 1), 31, 31 */
static uint32_t row_bit(uint32_t row, uint32_t other)
{
    uint32_t n = (other + 1u) & 31u;
    return (n ? (row << n) | (row >> (32u - n)) : row) & 1u;
}

/* 1: the mode keeps the pair apart (no call, the answer 0; both machines get the game's own immunity bit) */
int32_t sim_rule_pair_apart(void *a, void *b, uint32_t i, uint32_t j)
{
    uint32_t blk = mode_block();
    if (!blk || sim_g32(blk + SIM_IMG_MODE_NC_ANY) == 0)
        return 0;
    if (!row_bit(sim_g32(blk + SIM_IMG_MODE_NC + (i << 2)), j) &&
        !row_bit(sim_g32(blk + SIM_IMG_MODE_NC + (j << 2)), i))
        return 0;
    uint32_t ma = SIM_A(a), mb = SIM_A(b);
    sim_s32(ma + 0x514u, sim_g32(ma + 0x514u) | sim_srw(0x80000000u, j));
    sim_s32(mb + 0x514u, sim_g32(mb + 0x514u) | sim_srw(0x80000000u, i));
    return 1;
}

/* the call's answer: not 0 goes into both touching rows; the answer is given back as it was */
int32_t sim_rule_pair_touch(int32_t answer, uint32_t i, uint32_t j)
{
    uint32_t blk = mode_block();
    if (!blk || answer == 0)
        return answer;
    uint32_t ti = blk + SIM_IMG_MODE_TOUCH + (i << 2), tj = blk + SIM_IMG_MODE_TOUCH + (j << 2);
    sim_s32(ti, sim_g32(ti) | sim_srw(0x80000000u, j));                /* lis 0, 0x8000; srw 0, 0, 27 */
    sim_s32(tj, sim_g32(tj) | sim_srw(0x80000000u, i));
    return answer;
}

/* ---- mode_begin: fn_1_34924's entry, the countdown task ---- */
void sim_rule_mode_begin(void)
{
    uint32_t blk = mode_block();
    if (!blk || sim_g32(blk + SIM_IMG_MODE_RUNS) != 0)
        return;
    host_mode("mode_begin: the host's mode engine, game_start (memmap.HOST_MODE)");
}

/* ---- mode_rolls (fn_1_34924 0x34988), mode_monitors (fn_1_1049E0 0x104BFC): a rolling start ---- */
/* The window flag alone, after the mode test (no block test, as the image's two routines) */
int sim_rule_rolling(void)
{
    return sim_img_race_on() && (sim_g32(SIM_IMG_MODE_HUD_FLAGS) & SIM_IMG_MODE_ROLLING) != 0;
}

int sim_rule_monitors_turn(int stock) { return sim_rule_rolling() ? 1 : stock; }

/* ---- mode_speed: fn_1_236CC 0x23854, after the air drag ---- */
void sim_rule_mode_speed(void *machine)
{
    uint32_t m = SIM_A(machine);
    uint32_t blk = mode_block();
    if (!blk)
        return;
    uint32_t seat = (uint32_t)(int32_t)(int16_t)sim_g16(m + 4u);       /* lha 4, 4(30) */
    uint32_t rec = blk + seat * SIM_IMG_MODE_SEAT;                     /* mulli 4, 4, SEAT; add 4, 4, 12 */
    if (held(m, rec))
        hold(m, rec, 0);
    uint32_t mv = sim_img_modes() + seat * SIM_IMG_MODE_MOVE + SIM_IMG_MODE_MOVES;
    uint32_t kind = sim_g32(mv);
    if (kind == 0 || sim_g16(m + RESTORING) != 0 || (sim_g32(m) & NOT_HELD) != 0)
        return;
    if (kind == 1u) {                                                  /* a push: P += the move (fadds) */
        sim_sf(m + 0x94u, ppc_fadds(sim_gf(m + 0x94u), sim_gf(mv + 4u)));
        sim_sf(m + 0x98u, ppc_fadds(sim_gf(m + 0x98u), sim_gf(mv + 8u)));
        sim_sf(m + 0x9Cu, ppc_fadds(sim_gf(m + 0x9Cu), sim_gf(mv + 12u)));
    } else {                                                           /* a velocity: the words as they are */
        sim_s32(m + 0x94u, sim_g32(mv + 4u));
        sim_s32(m + 0x98u, sim_g32(mv + 8u));
        sim_s32(m + 0x9Cu, sim_g32(mv + 12u));
    }
}

/* ---- respawns: fn_1_32600 0x32628, the game's verdict: the rule's Restore bit, or in a race the machine's flag 0x1 */
uint32_t sim_rule_respawns(uint32_t rule_bit, void *machine)
{
    if (!sim_img_race_on())
        return rule_bit;
    return rule_bit | (sim_g32(SIM_A(machine)) & SIM_IMG_MACHINE_FLAG_RESTORE);
}

/* ---- mode_timer: fn_1_3A330 0x3A36C: under a mode's clock_limit the game's countdown is skipped ---- */
uint32_t sim_rule_mode_timer(uint32_t timed)
{
    if (!sim_img_race_on() || timed == 0)
        return timed;
    uint32_t blk = sim_img_modes();
    if (blk && sim_g32(blk + SIM_IMG_MODE_CLOCK) != 0)
        return 0;
    return timed;
}

/* ---- the combat values (sites_combat.py): the mode's live word, 0 the game's own ---- */
#define COMBAT(off) (SIM_IMG_MODE_COMBAT + (off))

/* the block when the word at `off` is not 0 (`guarded`), else 0 */
static uint32_t combat_on(uint32_t off)
{
    uint32_t blk = mode_block();
    return blk && sim_g32(blk + off) != 0 ? blk : 0u;
}

float sim_rule_combat_factor(float stock)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_FACTOR));
    return blk ? sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_FACTOR)) : stock;
}

float sim_rule_combat_knock(float scale)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_KNOCK));
    return blk ? ppc_fmuls(scale, sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_KNOCK))) : scale;  /* fmuls 31, 31, 0 */
}

float sim_rule_combat_wall(float damage)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_WALL));
    return blk ? ppc_fmuls(damage, sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_WALL))) : damage;  /* fmuls 3, 3, 0 */
}

float sim_rule_combat_bounce(float e)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_BOUNCE));
    if (!blk)
        return e;
    float b = sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_BOUNCE)), one = sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_ONE));
    return ppc_fadds(ppc_fmuls(ppc_fsubs(e, one), b), one);            /* fsubs 1, 1, 2; fmuls 1, 1, 0; fadds 1, 1, 2 */
}

/* an attack's switch for this machine (api 0.7.60): the seat's own value when the mode gave it one (bit set in `own`:
 * off when set in `off`), else the race's word at `race_off`; 0 off the race or without a mode, the game's own way. The recomp image's combat_spin and
 * combat_side (sites_combat.py, retired with the recomp) read only the race's word */
static int attack_off(uint32_t m, uint32_t own, uint32_t off, uint32_t race_off)
{
    const uint32_t blk = mode_block();
    if (blk == 0)
        return 0;
    const uint32_t seat = (uint32_t)sim_img_seat_of(m);
    const uint32_t mine = sim_g32(blk + own);
    if (seat < 30u && (mine >> seat & 1u))
        return (int)(sim_g32(blk + off) >> seat & 1u);
    return sim_g32(blk + race_off) != 0;
}

void sim_rule_combat_spin(void *machine)
{
    uint32_t m = SIM_A(machine);
    if (attack_off(m, SIM_IMG_MODE_SPIN_OWN, SIM_IMG_MODE_SPIN_OFF, COMBAT(SIM_IMG_MODE_COMBAT_SPIN)))
        sim_s32(m, sim_g32(m) & ~SIM_IMG_MACHINE_FLAG_SPIN);
}

void sim_rule_combat_side(void *machine)
{
    uint32_t m = SIM_A(machine);
    if (attack_off(m, SIM_IMG_MODE_SIDE_OWN, SIM_IMG_MODE_SIDE_OFF, COMBAT(SIM_IMG_MODE_COMBAT_SIDE)))
        sim_s32(m, sim_g32(m) & ~SIM_IMG_MACHINE_FLAG_SIDE_ATTACK);
}

/* combat_immune_a/_b: the machine does not take the pair's damage (the compare's "equal": 0) */
int sim_rule_combat_immune(void *machine, int take)
{
    if (combat_on(COMBAT(SIM_IMG_MODE_COMBAT_IMMUNE)) && (sim_g32(SIM_A(machine)) & SIM_IMG_MACHINE_FLAG_SPIN))
        return 0;
    return take;
}

/* combat_cap: the image tells a contact's call (fn_1_239C4 0x245D8, 0x246C4) by the link register in the leaf
 * fn_1_24F10; here the two calls set this flag around themselves (rule-sites-mode.tsv), every other call has it 0.
 * The running thread's own (SIM_THREAD, sim_inst.h), as the link register is: the rollback worker steps on threads of
 * its own while the game's thread steps, and a call outside a contact on one must never see the other's contact (it
 * would take the mode's cap: other damage, a desync). Cleared at every step's start (sim_frame.c), so a step left in
 * the middle of a contact (a worker's job given up at a fault) leaves nothing for the thread's next step. */
static SIM_THREAD int contact_call;

void sim_rule_contact_clear(void) { contact_call = 0; }

void *sim_rule_contact_begin(void *machine)
{
    contact_call = 1;
    return machine;
}

int sim_rule_contact_end(int answer)
{
    contact_call = 0;
    return answer;
}

float sim_rule_combat_cap(float stock)
{
    uint32_t blk = mode_block();
    if (!blk)
        return stock;
    if (sim_g32(blk + SIM_IMG_MODE_NO_CAP) != 0)                       /* damage_cap off: every caller */
        return sim_gf(blk + SIM_IMG_MODE_NO_CAP);
    if (sim_g32(blk + COMBAT(SIM_IMG_MODE_COMBAT_CAP)) == 0 || !contact_call)
        return stock;
    return sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_CAP));
}

/* ---- the wreck's slide (sites_wreck.py), gated on the race block's RACE_WRECK_SLIDE ---- */
static int wreck_on(void) { return sim_img_race_on() && sim_img_race(SIM_IMG_RACE_WRECK_SLIDE) != 0; }

/* wreck_slide: fn_1_24A4C 0x24CB8, before fn_1_248C0(car, 1) */
void sim_rule_wreck_slide(void *machine)
{
    uint32_t m = SIM_A(machine);
    if (!wreck_on())
        return;
    uint32_t f = sim_g32(m);
    if (!(f & SIM_IMG_MACHINE_FLAG_RESTORE) || !(f & SIM_IMG_MACHINE_FLAG_BROKEN_DOWN) ||
        (f & SIM_IMG_MACHINE_FLAG_FINISHED) || sim_g16(m + RESTORING) != 0)
        return;
    if (sim_img_out(m, 0))                                             /* out without Restore: the restore starts */
        return;
    sim_s32(m, sim_g32(m) & ~SIM_IMG_MACHINE_FLAG_RESTORE);            /* racing: slides as without Restore */
}

/* wreck_step: fn_1_850C4 0x85260, around fn_1_24A4C(car): a machine that had flag 0x1 has it again after */
int32_t sim_rule_wreck_had(void *machine)
{
    return wreck_on() && (sim_g32(SIM_A(machine)) & SIM_IMG_MACHINE_FLAG_RESTORE) != 0;
}

void sim_rule_wreck_back(void *machine)
{
    uint32_t m = SIM_A(machine);
    sim_s32(m, sim_g32(m) | SIM_IMG_MACHINE_FLAG_RESTORE);
}
