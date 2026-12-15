/* app_tags.c: the name tags over the other racers' machines (app_tags.h says the rules, the look's numbers and why each place).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_tags.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_driver_proto.h"
#include "app_hud.h"
#include "app_mirror.h"
#include "entry_cpu.h"
#include "gfx.h"
#include "sim_image.h"

uint64_t app_frame_number(void);   /* app_main.c */
uint32_t app_flat_slots_now(void); /* app_flat.c: the game's own flat parts' slots in use this frame */

#define MTX_B 0xE0000030u          /* the matrix library's view matrix (locked cache): fn_1_5948 put the view's there */
#define GX_CONTEXT 0x801A7058u     /* the GX library's context pointer (__GXData) */
#define GX_PROJ 0x420u             /* +0x420 the projection's type (0 perspective), +0x424 P00 P02 P11 P12 P22 P23 */
#define GX_VIEWPORT 0x43Cu         /* +0x43C x, y, width, height, near, far (EFB pixels; the depth range 0..1) */
#define NAME_SIZE 32u              /* memmap.NAMES: 32 bytes a seat */
#define LOOK_INVISIBLE 2u          /* a mode's look `invisible` (the window's look byte) */
#define TAG_LOOK 20u               /* mode_hud.h WINDOW_TAG_LOOK */
#define FINISHED 0x10000u          /* the machine's state word: finished */
#define AI_DRIVES 0x80u            /* a seat's input row byte 1: "the AI drives" */
#define TAG_FIRST 2.0e8f           /* a mode tag's key below every name's (nametags.py TAG_FIRST: twice MOST_TAG_RANGE squared) */
#define NEVER 1.0e30f
#define SLOTS 64u                  /* the flat slots (app_flat.h APP_FLAT_SLOTS, aurora_present.h AURORA_REDRAW_FLAT_SLOTS) */
#define THROUGH (-1.0f)            /* zdepth: no depth test at all (APP_TEST_TAGS=cover's square only) */

/* APP_TEST_TAGS (a test, latched at the start: entry_cpu.h app_start_test_tags): "0" no tags (the cost's A/B), "all" a tag over
 * every seat but the followed one, CPUs too (a made-up name), at any distance and full strength, no limit and no overlap rule
 * (the cost of thirty); "probe" as "all", each drawn as the walls' probes (menu_tags.c: a square at its anchor tested at its
 * depth, and at a point APP_TAGS_PROBE_UNDER under its machine a square tested at that point's depth and one at the nearest);
 * "cover" one square over the whole picture where the tags are drawn (what comes after them: the HUD's order) */
enum { TEST_NONE = 1, TEST_ALL = 2, TEST_PROBE = 3, TEST_COVER = 4, TEST_NAMES = 5 };
static int test_word(void) { return app_start_test_tags(); }
static int every_seat(void) { return test_word() == TEST_ALL || test_word() == TEST_PROBE; }
/* "names": a CPU's seat counts as a player's with a made-up name, every rule as in a players' race (the range, three at most,
 * the overlap rule, the walls): the tags in motion in an offline race, where no seat has a name */
static int named_cpus(void) { return test_word() == TEST_NAMES; }

/* ---- each view's place: taken at its view's start ---- */
typedef struct {
    uint64_t frame;
    float view[12], proj[6], vp[6];
    int persp;
} view_t;
static view_t s_view[APP_TAGS_VIEWS];

/* ---- each view's tags' state (nametags.py's: the fade, when it came, its flags, the mode text it shows) ---- */
typedef struct {
    float fade;
    uint64_t since;     /* the view's drawn frame it was last chosen while not shown (nametags.py +4) */
    uint32_t flags;     /* 1 shown (chosen; nametags.py's word +8), 2 left out by the overlap rule (chosen and left out: 3) */
    uint32_t text;      /* the mode's tag text being shown, from 1 (0: none) */
} state_t;
static state_t s_state[APP_TAGS_VIEWS][APP_TAGS_MOST];
static struct { uint32_t running, step; int followed; uint64_t drawn; int ok; } s_key[APP_TAGS_VIEWS];

/* ---- this frame's tags (made view by view), and what the pictures between of the last copy need ---- */
static app_tag s_out[APP_TAGS_MOST * 2];
static float s_anchor[APP_TAGS_MOST * 2][3];   /* each one's anchor in its view's space */
static int s_n;
static uint64_t s_out_frame;
static uint32_t s_views_mask;   /* the views that made tags this frame */
typedef struct {
    int seat;
    float a[3];         /* the anchor in the true view's space */
    float x, y, z;      /* where it was drawn (EFB pixels) and its depth */
    int through;        /* a mode's tag: its depth the nearest a tag can be's, in every picture */
    float proj[6], vp[6];
} given_t;
static given_t s_given[APP_TAGS_MOST];
static uint32_t s_given_n;
static uint64_t s_given_frame;
/* the last request's places (the driver's state; the picture-between check): its copy's frame, each tag's seat, its true place
 * and the place told at each picture */
static struct {
    uint64_t frame;
    uint32_t n, pictures;
    int seat[APP_TAGS_MOST];
    float x0[APP_TAGS_MOST], y0[APP_TAGS_MOST], z0[APP_TAGS_MOST];
    float fraction[7], x[APP_TAGS_MOST][7], y[APP_TAGS_MOST][7], z[APP_TAGS_MOST][7];
    int next[APP_TAGS_MOST];                   /* 1 when the next true frame drew that tag too, at (x1, y1) */
    float x1[APP_TAGS_MOST], y1[APP_TAGS_MOST], z1[APP_TAGS_MOST];
} s_req;
static unsigned long long s_frames_tagged, s_tags_drawn, s_most, s_requests, s_slots_told, s_slots_refused, s_tested, s_through;

static float gf(uint32_t a) { return sim_gf(a); }
static float ease(float t) { return t * (2.0f - t); }

/* a point of the view's space on the picture: EFB pixels and the view's own 640 x 480 units; 0 behind the camera */
static int to_screen(const float proj[6], const float vp[6], const float e[3], float *sx, float *sy, float *u, float *v)
{
    const float w = -e[2];
    if (!(w > 1e-4f))
        return 0;
    float xn = (proj[0] * e[0] + proj[1] * e[2]) / w;
    const float yn = (proj[2] * e[1] + proj[3] * e[2]) / w;
    if (app_mirror_on())   /* (Mirror mode, app_mirror.h: the view's picture is drawn left and right swapped, about its middle) */
        xn = -xn;
    *u = (xn + 1.0f) * 0.5f * 640.0f, *v = (1.0f - yn) * 0.5f * 480.0f;
    *sx = vp[0] + (xn + 1.0f) * 0.5f * vp[2], *sy = vp[1] + (1.0f - yn) * 0.5f * vp[3];
    return 1;
}
/* THE ANCHOR's DEPTH as the scene's depth buffer holds a point `depth` metres before the camera, drawn through the view's
 * perspective (P22, P23) and viewport (its depth range near..far): the renderer's depth is reversed (Aurora gx.hpp UseReversedZ:
 * 1 the near plane, 0 the far), its perspective row -(P22 z + P23) over w = depth (gen.cpp proj_rows: no scale for a
 * perspective), so P22 - P23 / depth; the viewport's range laid on it the reversed way (sload.cpp's: from 1 - far, far - near
 * wide). What the menu draws there in its 2D space is tested against it (menu_gx.c menu_gx_2d_at) */
static float scene_depth(const float proj[6], const float vp[6], float depth)
{
    const float d = proj[4] - proj[5] / depth;
    const float z = (1.0f - vp[5]) + d * (vp[5] - vp[4]);
    return z < 0.0f ? 0.0f : z > 1.0f ? 1.0f : z;
}
static void apply34(const float m[12], const float p[3], float o[3])
{
    for (int r = 0; r < 3; r++)
        o[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
}

static void view_take(uint32_t v, uint64_t f)
{
    view_t *w = &s_view[v];
    w->frame = 0;
    const uint32_t gx = sim_g32(GX_CONTEXT);
    if (gx < 0x80000000u || gx + 0x460u > 0x81800000u)
        return;
    for (uint32_t i = 0; i < 12; i++)
        w->view[i] = gf(MTX_B + 4u * i);
    w->persp = sim_g32(gx + GX_PROJ) == 0;
    for (uint32_t i = 0; i < 6; i++)
        w->proj[i] = gf(gx + GX_PROJ + 4u + 4u * i);
    for (uint32_t i = 0; i < 6; i++)
        w->vp[i] = gf(gx + GX_VIEWPORT + 4u * i);
    w->frame = f;
}

/* whether the HUD's answer draws tags. No opacity of their own: drawn in the HUD's pass, inside the scene load's hold, the HUD's
 * share fades them with the HUD (gfx.h gfx_set_hud_piece) */
static int shown_now(void)
{
    if (test_word() == TEST_NONE)
        return 0;
    const app_hud *h = app_hud_now();
    if (!h)
        return 1;
    return h->map || h->why == APP_HUD_TV;
}

typedef struct {
    int seat;
    uint32_t text;
    int leave, off, invisible;
    float u, v, sx, sy, a[3], depth, d2, fade_d, size, score, key, b[3];
    int chosen, placed;
} cand_t;

static void view_tags(uint32_t v, uint64_t f)
{
    state_t *S = s_state[v];
    const view_t *w = &s_view[v];
    /* on in a session's race (a lobby's, a watched one, Piconet TV's) and a replay; viewed at its own view's place */
    const int on = sim_img_race_on() && (sim_img_control(116) != 0 || sim_img_control(76) != 0) && w->frame == f && w->persp;
    const int followed = v == 0 ? sim_seat_view() : (int)v;   /* (split screen: Versus's screen v is player v's) */
    const uint32_t n = sim_img_machine_n() < APP_TAGS_MOST ? sim_img_machine_n() : APP_TAGS_MOST;
    if (!on || followed < 0 || (uint32_t)followed >= n) {
        memset(S, 0, sizeof s_state[0]);
        s_key[v].ok = 0;
        return;
    }
    /* the picture not continuous with the last (tagsfade.fresh): every tag afresh */
    const uint32_t running = sim_img_control(120), step = sim_img_control(124);
    if (!s_key[v].ok || s_key[v].running != running || s_key[v].followed != followed || step < s_key[v].step ||
        step - s_key[v].step > TAGS_JUMP)
        memset(S, 0, sizeof s_state[0]);
    s_key[v].ok = 1, s_key[v].running = running, s_key[v].step = step, s_key[v].followed = followed;
    const uint64_t drawn = ++s_key[v].drawn;
    const uint32_t mf = sim_img_machine((uint32_t)followed);
    const float fx = gf(mf + SIM_IMG_MACHINE_DRAWN_X), fy = gf(mf + SIM_IMG_MACHINE_DRAWN_Y), fz = gf(mf + SIM_IMG_MACHINE_DRAWN_Z);
    const uint32_t players = sim_img_slot(40);
    const int all = every_seat();
    cand_t c[APP_TAGS_MOST];
    int nc = 0;
    for (uint32_t s = 0; s < n; s++) {
        state_t *st = &S[s];
        if ((int)s == followed) {
            memset(st, 0, sizeof *st);
            continue;
        }
        const uint32_t m = sim_img_machine(s);
        uint32_t text = sim_g8(SIM_IMG_MODE_HUD_TAGS + s);
        int leave = 0;
        if (text)
            st->text = text;
        else if (st->text) {   /* the mode's word went: its text fades out as a racer leaving does, then a name may come */
            if (st->fade > 0)
                text = st->text, leave = 1;
            else
                st->text = 0;
        }
        /* a seat a mode draws invisible: no name over it (nothing there to name); a mode's own tag stands (a word about the seat) */
        const int invisible = sim_g8(SIM_IMG_MODE_HUD_LOOKS + s) == LOOK_INVISIBLE;
        if (!text && (all || (named_cpus() && !invisible))) {
            /* (APP_TEST_TAGS=all / probe: every seat, CPUs too, at any distance; a test's word, never a player's) */
        } else if (!text) {
            if (invisible || sim_g8(SIM_IMG_NAMES + s * NAME_SIZE) == 0 || !((players >> s) & 1u)) {
                memset(st, 0, sizeof *st);
                continue;
            }
            if (running && sim_g8(SIM_IMG_INPUTS + ((((step - 1u) & 1023u) * 30u + s) << 3) + 1u) == AI_DRIVES)
                leave = 1;
        }
        if ((sim_g32(m) & FINISHED) || sim_img_out(m, 1))
            leave = 1;
        /* distances between the machines' DRAWN places (the drawn matrix's translation, which a rollback's correction moves:
         * a corrected rival's tag slides with its body) */
        const float mx = gf(m + SIM_IMG_MACHINE_DRAWN_X), my = gf(m + SIM_IMG_MACHINE_DRAWN_Y), mz = gf(m + SIM_IMG_MACHINE_DRAWN_Z);
        const float dx = mx - fx, dy = my - fy, dz = mz - fz, d2 = dx * dx + dy * dy + dz * dz;
        float far2 = TAGS_FAR * TAGS_FAR, inv = 1.0f / (TAGS_FAR * TAGS_FAR - TAGS_NEAR * TAGS_NEAR), k40 = 0, least = 0, most = 0;
        if (text) {
            const uint32_t look = SIM_IMG_MODE_HUD_TAG_LOOKS + (text - 1u) * TAG_LOOK;
            far2 = gf(look), inv = gf(look + 4u), k40 = gf(look + 8u), least = gf(look + 12u), most = gf(look + 16u);
        }
        if (!(d2 < far2) && !all) {
            memset(st, 0, sizeof *st);
            continue;
        }
        /* the anchor: TAGS_HEIGHT over the drawn place along the machine's own up */
        const float up[3] = {gf(m + SIM_IMG_MACHINE_UP_X), gf(m + SIM_IMG_MACHINE_UP_X + 4u), gf(m + SIM_IMG_MACHINE_UP_X + 8u)};
        const float at[3] = {mx + up[0] * TAGS_HEIGHT, my + up[1] * TAGS_HEIGHT, mz + up[2] * TAGS_HEIGHT};
        float e[3];
        apply34(w->view, at, e);
        cand_t *k = &c[nc];
        if (-e[2] < TAGS_NEAREST_DEPTH || !to_screen(w->proj, w->vp, e, &k->sx, &k->sy, &k->u, &k->v)) {
            memset(st, 0, sizeof *st);
            continue;
        }
        k->seat = (int)s, k->text = text, k->leave = leave, k->invisible = invisible, k->d2 = d2, k->depth = -e[2];
        memcpy(k->a, e, sizeof e);
        if (test_word() == TEST_PROBE) {   /* (the probe's point under the machine, in the view's space) */
            const float under[3] = {mx - up[0] * APP_TAGS_PROBE_UNDER, my - up[1] * APP_TAGS_PROBE_UNDER, mz - up[2] * APP_TAGS_PROBE_UNDER};
            apply34(w->view, under, k->b);
        }
        k->off = !(k->u >= TAGS_SCREEN_X0 && k->u <= TAGS_SCREEN_X1 && k->v >= TAGS_SCREEN_Y0 && k->v <= TAGS_SCREEN_Y1);
        const float strength = fmaxf(0.0f, fminf(1.0f, (far2 - d2) * inv));
        k->fade_d = all && !text ? 1.0f : strength;   /* (APP_TEST_TAGS=all: every seat at full strength) */
        if (text) {   /* a mode tag's own size: its largest over the view depth, held between its least and largest */
            const float sz = k40 / k->depth;
            k->size = sz < least ? least : sz > most ? most : sz;
        } else
            k->size = TAGS_SIZE_LEAST + (1.0f - TAGS_SIZE_LEAST) * strength;
        /* the score (the smallest are shown): a shown tag its distance squared (0 within its hold), any other that times the
         * challenger's factor; a mode tag before every name; one leaving or off the screen never */
        const float K = 1.0f / ((1.0f - TAGS_MARGIN) * (1.0f - TAGS_MARGIN));
        const int shown = (st->flags & 1u) != 0;
        k->score = leave || k->off ? NEVER : shown ? (drawn - st->since < TAGS_HOLD ? 0.0f : d2) : d2 * K;
        if (text && k->score < NEVER)
            k->score -= TAG_FIRST;
        k->key = d2 * ((st->flags & 2u) ? K : 1.0f) - (text ? TAG_FIRST : 0.0f);
        k->chosen = k->placed = 0;
        nc++;
    }
    /* the SHOWN smallest scores chosen */
    const int most = all ? APP_TAGS_MOST : TAGS_SHOWN;
    for (int t = 0; t < most; t++) {
        int best = -1;
        for (int i = 0; i < nc; i++)
            if (!c[i].chosen && c[i].score < NEVER && (best < 0 || c[i].score < c[best].score))
                best = i;
        if (best < 0)
            break;
        c[best].chosen = 1;
    }
    /* placed in their keys' order; one standing on a placed tag's box left out this frame */
    float placed[APP_TAGS_MOST][2];
    int np = 0;
    for (;;) {
        int best = -1;
        for (int i = 0; i < nc; i++)
            if (c[i].chosen == 1 && (best < 0 || c[i].key < c[best].key))
                best = i;
        if (best < 0)
            break;
        cand_t *k = &c[best];
        k->chosen = 2;
        const float g = (S[k->seat].flags & 2u) ? TAGS_OVERLAP_GROW : 1.0f;
        int over = 0;
        for (int j = 0; j < np && !all; j++)
            over |= fabsf(k->u - placed[j][0]) < TAGS_OVERLAP_W * g && fabsf(k->v - placed[j][1]) < TAGS_OVERLAP_H * g;
        if (!over) {
            k->placed = 1;
            placed[np][0] = k->u, placed[np][1] = k->v, np++;
        }
    }
    /* each one's fade, and the frame's tags (nametags.py's draw: a chosen tag not shown the frame before takes the frame as its
     * arrival; placed, it is shown (1) and fades in; left out by the overlap rule it stays shown and is marked left out (3), so
     * its hold and score stay a shown tag's while it fades out; not chosen, neither (0)) */
    const int shown = shown_now();
    if (s_out_frame != f)
        s_out_frame = f, s_n = 0, s_views_mask = 0;
    s_views_mask |= 1u << v;
    for (int i = 0; i < nc; i++) {
        cand_t *k = &c[i];
        state_t *st = &S[k->seat];
        if (k->chosen) {
            if (!(st->flags & 1u))
                st->since = drawn;
            if (k->placed)
                st->flags = 1u, st->fade += 1.0f / TAGS_FADE_IN;
            else
                st->flags = 3u, st->fade -= 1.0f / (k->leave ? TAGS_FADE_LEAVE : TAGS_FADE_OUT);
        } else {
            st->flags = 0u;
            st->fade -= 1.0f / (k->leave ? TAGS_FADE_LEAVE : TAGS_FADE_OUT);
        }
        st->fade = st->fade < 0 ? 0 : st->fade > 1 ? 1 : st->fade;
        const float alpha = ease(st->fade) * k->fade_d;
        if (!shown || !(alpha > 0.004f) || s_n >= (int)(sizeof s_out / sizeof s_out[0]))
            continue;
        app_tag *o = &s_out[s_n++];
        memset(o, 0, sizeof *o);
        o->seat = k->seat, o->view = (int32_t)v;
        if (((players >> k->seat) & 1u) && !k->invisible) {   /* the name a player's seat has (a CPU's: none, its mode tag alone) */
            const uint32_t at = SIM_IMG_NAMES + (uint32_t)k->seat * NAME_SIZE;
            for (uint32_t b = 0; b + 1 < sizeof o->name && b < NAME_SIZE; b++)
                if (!(o->name[b] = (char)sim_g8(at + b)))
                    break;
        }
        if ((all || named_cpus()) && !o->name[0])   /* (APP_TEST_TAGS=all: a made-up name of a usual length for a seat with none) */
            snprintf(o->name, sizeof o->name, "Racer %02d", k->seat + 1);
        if (k->text) {
            const uint32_t at = SIM_IMG_MODE_HUD_TAG_TEXTS + (k->text - 1u) * SIM_IMG_MODE_HUD_TAG_TEXT;
            for (uint32_t b = 0; b + 1 < sizeof o->mode && b < SIM_IMG_MODE_HUD_TAG_TEXT; b++)
                if (!(o->mode[b] = (char)sim_g8(at + b)))
                    break;
        }
        o->x = k->sx, o->y = k->sy, o->size = k->size, o->alpha = alpha > 1 ? 1 : alpha;
        o->distance = sqrtf(k->d2), o->depth = k->depth;
        /* a name: at its anchor's depth; a mode's word: at the depth a point TAGS_NEAREST_DEPTH before the camera has (the old
         * routine's "through walls": the nearest a tag can be, so the scene's depth never hides it) */
        o->through = o->mode[0] != 0;
        /* (Mirror mode: the post mirrors the depth buffer with the picture, gx/mirror_vk.cpp, so a wall still hides a tag) */
        o->zdepth = scene_depth(w->proj, w->vp, o->through ? TAGS_NEAREST_DEPTH : k->depth);
        o->test = test_word();
        if (o->test == TEST_PROBE) {
            float u, vv;
            if (-k->b[2] >= TAGS_NEAREST_DEPTH && to_screen(w->proj, w->vp, k->b, &o->bx, &o->by, &u, &vv))
                o->bz = scene_depth(w->proj, w->vp, -k->b[2]), o->bn = scene_depth(w->proj, w->vp, TAGS_NEAREST_DEPTH);
            else
                o->bx = o->by = -1e4f, o->bz = o->bn = 0;
        }
        memcpy(s_anchor[s_n - 1], k->a, sizeof k->a);   /* (the pictures between's: the anchor in the view's space) */
    }
}

/* ---- A GAME MODE'S BEAMS (app_tags.h): made view by view at the view's end, as the tags ---- */
#define STORY_AT (7u * 0x1000u + 0xF10u)   /* mode_hud.h STORY: a seat's story record in the mode's block, STORY_RECORD bytes */
#define STORY_RECORD 8u
#define STORY_FLAGS 4u                     /* +4 the flags, +6 show_objects's n, +7 its of */
#define STORY_OBJECTS 2u
#define BEAM_OF_FIRST 68u                  /* party.fzmode's sign: of 68 to 83, n the seat drawn from + 1 */
#define BEAM_OF_LAST 83u
typedef struct {
    float fade;
    int from;   /* the seat it draws (or last drew) from */
} beam_state;
static beam_state s_beam_state[APP_TAGS_VIEWS][APP_TAGS_MOST];
static app_beam s_beams[APP_BEAMS_MOST];
static int s_beams_n, s_beams_own;
static uint64_t s_beams_frame;
static unsigned long long s_beams_drawn;

/* the part a0..a1 of a segment (0..1 along it) inside the box, or 0: none of it (Liang and Barsky's) */
static int cut_to_box(float x0, float y0, float x1, float y1, const float box[4], float *a0, float *a1)
{
    const float p[4] = {-(x1 - x0), x1 - x0, -(y1 - y0), y1 - y0};
    const float q[4] = {x0 - box[0], box[0] + box[2] - x0, y0 - box[1], box[1] + box[3] - y0};
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0.0f) {
            if (q[i] < 0.0f)
                return 0;
            continue;
        }
        const float r = q[i] / p[i];
        if (p[i] < 0.0f)
            lo = r > lo ? r : lo;
        else
            hi = r < hi ? r : hi;
    }
    if (!(lo < hi))
        return 0;
    *a0 = lo, *a1 = hi;
    return 1;
}

static void view_beams(uint32_t v, uint64_t f)
{
    beam_state *B = s_beam_state[v];
    const view_t *w = &s_view[v];
    if (s_beams_frame != f)
        s_beams_frame = f, s_beams_n = 0, s_beams_own = 0;
    const uint32_t block = sim_img_race_on() ? sim_img_modes() : 0u;
    const uint32_t n = sim_img_machine_n() < APP_TAGS_MOST ? sim_img_machine_n() : APP_TAGS_MOST;
    if (block < 0x80000000u || block + STORY_AT + APP_TAGS_MOST * STORY_RECORD > 0x81800000u || w->frame != f || !w->persp || n < 2u) {
        memset(B, 0, sizeof s_beam_state[0]);
        return;
    }
    const int followed = v == 0 ? sim_seat_view() : (int)v;
    const int shown = shown_now();
    const float phase = (float)(sim_img_control(124) % (uint32_t)BEAM_PERIOD) / (float)BEAM_PERIOD;
    for (uint32_t s = 0; s < n; s++) {
        beam_state *st = &B[s];
        const uint32_t rec = block + STORY_AT + s * STORY_RECORD;
        const uint32_t of = (sim_g8(rec + STORY_FLAGS) & STORY_OBJECTS) ? sim_g8(rec + 7u) : 0u, drawn_from = sim_g8(rec + 6u);
        if (of >= BEAM_OF_FIRST && of <= BEAM_OF_LAST && drawn_from >= 1u && drawn_from <= n && drawn_from - 1u != s) {
            st->from = (int)drawn_from - 1;
            st->fade += 1.0f / BEAM_FADE_IN;
            if (v == 0 && followed >= 0)
                s_beams_own |= ((int)s == followed ? 1 : 0) | (st->from == followed ? 2 : 0);
        } else
            st->fade -= 1.0f / BEAM_FADE_OUT;
        st->fade = st->fade < 0 ? 0 : st->fade > 1 ? 1 : st->fade;
        if (!shown || !(st->fade > 0.004f) || st->from < 0 || (uint32_t)st->from >= n || s_beams_n >= APP_BEAMS_MOST)
            continue;
        /* the two ends in the view's space: BEAM_HEIGHT over each machine's drawn place along its own up (the tags' anchor's
         * way), from the machine drawn from (e[0]) to the drawer (e[1]) */
        float e[2][3];
        for (int k = 0; k < 2; k++) {
            const uint32_t m = sim_img_machine(k == 0 ? (uint32_t)st->from : s);
            const float at[3] = {gf(m + SIM_IMG_MACHINE_DRAWN_X) + gf(m + SIM_IMG_MACHINE_UP_X) * BEAM_HEIGHT,
                                 gf(m + SIM_IMG_MACHINE_DRAWN_Y) + gf(m + SIM_IMG_MACHINE_UP_X + 4u) * BEAM_HEIGHT,
                                 gf(m + SIM_IMG_MACHINE_DRAWN_Z) + gf(m + SIM_IMG_MACHINE_UP_X + 8u) * BEAM_HEIGHT};
            apply34(w->view, at, e[k]);
        }
        /* cut at BEAM_NEAREST before the camera (the part behind it has no place on the picture) */
        const float d0 = -e[0][2], d1 = -e[1][2];
        float c0 = 0.0f, c1 = 1.0f;
        if (!(d0 >= BEAM_NEAREST) && !(d1 >= BEAM_NEAREST))
            continue;
        if (d0 < BEAM_NEAREST)
            c0 = (BEAM_NEAREST - d0) / (d1 - d0);
        if (d1 < BEAM_NEAREST)
            c1 = (BEAM_NEAREST - d0) / (d1 - d0);
        if (!(c0 < c1))
            continue;
        app_beam *o = &s_beams[s_beams_n];
        memset(o, 0, sizeof *o);
        o->view = (int32_t)v, o->to = (int32_t)s, o->from = st->from, o->alpha = ease(st->fade), o->phase = phase;
        for (int i = 0; i < BEAM_PIECES; i++) {
            const float t0 = c0 + (c1 - c0) * (float)i / BEAM_PIECES, t1 = c0 + (c1 - c0) * (float)(i + 1) / BEAM_PIECES;
            float p0[3], p1[3], x0, y0, x1, y1, u, vv, a0, a1;
            for (int r = 0; r < 3; r++)
                p0[r] = e[0][r] + (e[1][r] - e[0][r]) * t0, p1[r] = e[0][r] + (e[1][r] - e[0][r]) * t1;
            if (!to_screen(w->proj, w->vp, p0, &x0, &y0, &u, &vv) || !to_screen(w->proj, w->vp, p1, &x1, &y1, &u, &vv) ||
                !cut_to_box(x0, y0, x1, y1, w->vp, &a0, &a1))
                continue;
            const float depth = -0.5f * (p0[2] + p1[2]);   /* (its middle's, at least BEAM_NEAREST: both ends are) */
            const float thick = BEAM_THICK * w->proj[2] * 540.0f / depth;   /* (P11: half the picture's height a metre at depth 1) */
            o->piece[o->n].x0 = x0 + (x1 - x0) * a0, o->piece[o->n].y0 = y0 + (y1 - y0) * a0;
            o->piece[o->n].x1 = x0 + (x1 - x0) * a1, o->piece[o->n].y1 = y0 + (y1 - y0) * a1;
            o->piece[o->n].t0 = t0 + (t1 - t0) * a0, o->piece[o->n].t1 = t0 + (t1 - t0) * a1;
            o->piece[o->n].width = thick < BEAM_LEAST ? BEAM_LEAST : thick > BEAM_MOST ? BEAM_MOST : thick;
            o->piece[o->n].zdepth = scene_depth(w->proj, w->vp, depth);
            o->n++;
        }
        if (o->n > 0)
            s_beams_n++;
    }
}

int app_beams_frame(app_beam *out, int most)
{
    if (s_beams_frame != app_frame_number() || s_beams_n <= 0 || most <= 0)
        return 0;
    const int n = s_beams_n < most ? s_beams_n : most;
    memcpy(out, s_beams, (size_t)n * sizeof *out);
    s_beams_drawn += (unsigned long long)n;
    return n;
}
/* (the last frame's that made beams: the frame's own while its views are drawn, so the menu's frame after them reads it whole) */
int app_beams_own(void)
{
    const uint64_t f = app_frame_number();
    return s_beams_frame == f || s_beams_frame + 1u == f ? s_beams_own : 0;
}

void app_tags_view(uint32_t viewport, int when)
{
    if (gfx_background || gfx_layer || viewport >= APP_TAGS_VIEWS)
        return;
    const uint64_t f = app_frame_number();
    if (when == 0)
        view_take(viewport, f);
    else if (when == 1) {
        view_tags(viewport, f);
        view_beams(viewport, f);
    }
}

uint32_t app_tags_slots_held(void) { return s_given_frame == app_frame_number() ? s_given_n : 0u; }

int app_tags_frame(app_tag *out, int most)
{
    const uint64_t f = app_frame_number();
    s_given_n = 0, s_given_frame = f;
    if (s_req.frame + 1u == f && s_out_frame == f)   /* the last request's copy's next true frame: where each tag is drawn now */
        for (uint32_t t = 0; t < s_req.n; t++)
            for (int i = 0; i < s_n; i++)
                if (s_out[i].seat == s_req.seat[t] && s_out[i].view == 0) {
                    s_req.next[t] = 1, s_req.x1[t] = s_out[i].x, s_req.y1[t] = s_out[i].y, s_req.z1[t] = s_out[i].zdepth;
                    break;
                }
    if (test_word() == TEST_COVER && most > 0 && shown_now()) {   /* (one square over the whole picture: the HUD's order's test) */
        memset(out, 0, sizeof *out);
        out->seat = -1, out->test = TEST_COVER, out->alpha = 1, out->zdepth = THROUGH;
        s_frames_tagged++, s_tags_drawn++;
        return 1;
    }
    if (s_out_frame != f || s_n == 0)
        return 0;
    /* the flat slots from the top (one view only: a split screen has no pictures between); the game's own parts take theirs from
     * the bottom later in the frame, and those it holds already are left to it */
    const int slots = gfx_flat_slots() && s_views_mask == 1u;
    const uint32_t room = slots ? SLOTS - app_flat_slots_now() : 0u;
    int n = 0;
    for (int i = 0; i < s_n && n < most; i++) {
        out[n] = s_out[i];
        if (slots && (uint32_t)n < room && n < APP_TAGS_MOST) {
            given_t *g = &s_given[n];
            memcpy(g->a, s_anchor[i], sizeof g->a);
            g->seat = out[n].seat, g->x = out[n].x, g->y = out[n].y, g->z = out[n].zdepth, g->through = out[n].through;
            memcpy(g->proj, s_view[0].proj, sizeof g->proj), memcpy(g->vp, s_view[0].vp, sizeof g->vp);
            out[n].slot = SLOTS - (uint32_t)n;   /* (slot + 1: the top slot first) */
            s_given_n = (uint32_t)n + 1u;
        } else if (slots)
            s_slots_refused++;
        if (out[n].through)
            s_through++;
        else
            s_tested++;
        n++;
    }
    s_frames_tagged++, s_tags_drawn += (unsigned long long)n;
    if ((unsigned long long)n > s_most)
        s_most = (unsigned long long)n;
    return n;
}

uint32_t app_tags_between(uint32_t first, const void *request, float (*told)[64][16])
{
    const gfx_redraw *q = (const gfx_redraw *)request;
    if (!s_given_n || s_given_frame + 1u != app_frame_number() || first + s_given_n > SLOTS)
        return first;
    const uint32_t pictures = q->pictures < 7u ? q->pictures : 7u;
    s_requests++;
    s_req.frame = s_given_frame, s_req.n = s_given_n, s_req.pictures = pictures;
    for (uint32_t k = 0; k < pictures; k++) {
        s_req.fraction[k] = q->picture[k].fraction;
        for (uint32_t j = first; j < SLOTS - s_given_n; j++)   /* (the slots between the game's parts and the tags: none) */
            for (int i = 0; i < 16; i++)
                told[k][j][i] = i % 5 == 0 ? 1.0f : 0.0f;
    }
    for (uint32_t t = 0; t < s_given_n; t++) {
        const given_t *g = &s_given[t];
        s_req.seat[t] = g->seat, s_req.x0[t] = g->x, s_req.y0[t] = g->y, s_req.z0[t] = g->z, s_req.next[t] = 0;
        const int placed = g->seat >= 0 && g->seat < 30 && ((q->machines >> g->seat) & 1u);
        for (uint32_t k = 0; k < pictures; k++) {
            /* the anchor in picture k: the camera's correction, and the machine's own move on top (not turned with it) */
            const float *cam = q->picture[k].camera;
            float a[3], d[3] = {0, 0, 0};
            for (int r = 0; r < 3; r++)
                a[r] = cam[4 * r] * g->a[0] + cam[4 * r + 1] * g->a[1] + cam[4 * r + 2] * g->a[2] + cam[4 * r + 3];
            if (placed) {
                const float *mc = q->picture[k].machine[g->seat], *p = q->at[g->seat];
                for (int r = 0; r < 3; r++)
                    d[r] = (mc[4 * r] * p[0] + mc[4 * r + 1] * p[1] + mc[4 * r + 2] * p[2] + mc[4 * r + 3]) -
                           (cam[4 * r] * p[0] + cam[4 * r + 1] * p[1] + cam[4 * r + 2] * p[2] + cam[4 * r + 3]);
            }
            for (int r = 0; r < 3; r++)
                a[r] += d[r];
            float sx, sy, u, v, z = g->z;
            float *m = told[k][SLOTS - 1u - t];
            for (int i = 0; i < 16; i++)
                m[i] = i % 5 == 0 ? 1.0f : 0.0f;
            if (to_screen(g->proj, g->vp, a, &sx, &sy, &u, &v)) {
                m[3] = sx - g->x, m[7] = sy - g->y;
                /* an ordinary tag's depth there: its depth row moved by the change (menu_gx.c menu_gx_2d_at: the menu's 2D depth
                 * is ClipDepthScale x (z - P23), so a depth change dd is a z move of dd / ClipDepthScale) */
                if (!g->through && -a[2] >= TAGS_NEAREST_DEPTH) {
                    z = scene_depth(g->proj, g->vp, -a[2]);
                    m[11] = (z - g->z) / (1.0f - 1e-7f);
                }
            } else
                sx = g->x, sy = g->y;
            s_req.x[t][k] = sx, s_req.y[t][k] = sy, s_req.z[t][k] = z;
        }
    }
    s_slots_told += s_given_n;
    return SLOTS;
}

static double r2(double v) { return round(v * 100.0) / 100.0; }
static double r6(double v) { return round(v * 1e6) / 1e6; }
void app_tags_said(adp_out *o)
{
    const uint64_t f = app_frame_number();
    ao_raw(o, "\"frame\":"), ao_int(o, (long long)s_out_frame);
    ao_raw(o, ",\"views\":"), ao_int(o, (long long)s_views_mask);
    ao_raw(o, ",\"test\":"), ao_int(o, test_word());
    ao_raw(o, ",\"probe_px\":"), ao_num(o, APP_TAGS_PROBE_PX);
    ao_raw(o, ",\"efb\":[");   /* (the view 0's viewport: x, y, width, height in EFB pixels, its depth range) */
    for (int i = 0; i < 6; i++)
        ao_raw(o, i ? "," : ""), ao_num(o, r2(s_view[0].vp[i]));
    ao_raw(o, "],\"shown\":[");
    if (s_out_frame + 1u >= f)
        for (int i = 0; i < s_n; i++) {
            const app_tag *t = &s_out[i];
            ao_raw(o, i ? ",{\"seat\":" : "{\"seat\":"), ao_int(o, t->seat);
            ao_raw(o, ",\"view\":"), ao_int(o, t->view);
            ao_raw(o, ",\"name\":"), ao_str(o, t->name);
            ao_raw(o, ",\"mode\":"), ao_str(o, t->mode);
            ao_raw(o, ",\"x\":"), ao_num(o, r2(t->x));
            ao_raw(o, ",\"y\":"), ao_num(o, r2(t->y));
            ao_raw(o, ",\"size\":"), ao_num(o, round(t->size * 1000.0) / 1000.0);
            ao_raw(o, ",\"alpha\":"), ao_num(o, round(t->alpha * 1000.0) / 1000.0);
            ao_raw(o, ",\"distance\":"), ao_num(o, r2(t->distance));
            ao_raw(o, ",\"depth\":"), ao_num(o, r2(t->depth));
            ao_raw(o, ",\"zdepth\":"), ao_num(o, r6(t->zdepth));
            ao_raw(o, ",\"through\":"), ao_raw(o, t->through ? "true" : "false");
            if (t->test == TEST_PROBE)
                ao_raw(o, ",\"bx\":"), ao_num(o, r2(t->bx)), ao_raw(o, ",\"by\":"), ao_num(o, r2(t->by)),
                ao_raw(o, ",\"bz\":"), ao_num(o, r6(t->bz)), ao_raw(o, ",\"bn\":"), ao_num(o, r6(t->bn));
            ao_raw(o, "}");
        }
    ao_raw(o, "],\"between\":{\"frame\":"), ao_int(o, (long long)s_req.frame);
    ao_raw(o, ",\"fractions\":[");
    for (uint32_t k = 0; k < s_req.pictures; k++)
        ao_raw(o, k ? "," : ""), ao_num(o, round(s_req.fraction[k] * 10000.0) / 10000.0);
    ao_raw(o, "],\"tags\":[");
    for (uint32_t t = 0; t < s_req.n; t++) {
        ao_raw(o, t ? ",{\"seat\":" : "{\"seat\":"), ao_int(o, s_req.seat[t]);
        ao_raw(o, ",\"x0\":"), ao_num(o, r2(s_req.x0[t])), ao_raw(o, ",\"y0\":"), ao_num(o, r2(s_req.y0[t]));
        ao_raw(o, ",\"z0\":"), ao_num(o, r6(s_req.z0[t]));
        ao_raw(o, ",\"x\":[");
        for (uint32_t k = 0; k < s_req.pictures; k++)
            ao_raw(o, k ? "," : ""), ao_num(o, r2(s_req.x[t][k]));
        ao_raw(o, "],\"y\":[");
        for (uint32_t k = 0; k < s_req.pictures; k++)
            ao_raw(o, k ? "," : ""), ao_num(o, r2(s_req.y[t][k]));
        ao_raw(o, "],\"z\":[");
        for (uint32_t k = 0; k < s_req.pictures; k++)
            ao_raw(o, k ? "," : ""), ao_num(o, r6(s_req.z[t][k]));
        ao_raw(o, "]");
        if (s_req.next[t])   /* (the next true frame's place: the pictures between should lie between x0 and it, evenly) */
            ao_raw(o, ",\"x1\":"), ao_num(o, r2(s_req.x1[t])), ao_raw(o, ",\"y1\":"), ao_num(o, r2(s_req.y1[t])),
            ao_raw(o, ",\"z1\":"), ao_num(o, r6(s_req.z1[t]));
        ao_raw(o, "}");
    }
    ao_raw(o, "]}");
    ao_raw(o, ",\"requests\":"), ao_int(o, (long long)s_requests);
    ao_raw(o, ",\"beams\":[");   /* (a game mode's beams: each one's seats, its fade and its ends on the picture) */
    if (s_beams_frame + 1u >= f)
        for (int i = 0; i < s_beams_n; i++) {
            const app_beam *b = &s_beams[i];
            ao_raw(o, i ? ",{\"to\":" : "{\"to\":"), ao_int(o, b->to);
            ao_raw(o, ",\"from\":"), ao_int(o, b->from);
            ao_raw(o, ",\"view\":"), ao_int(o, b->view);
            ao_raw(o, ",\"alpha\":"), ao_num(o, round(b->alpha * 1000.0) / 1000.0);
            ao_raw(o, ",\"pieces\":"), ao_int(o, b->n);
            ao_raw(o, ",\"x0\":"), ao_num(o, r2(b->piece[0].x0)), ao_raw(o, ",\"y0\":"), ao_num(o, r2(b->piece[0].y0));
            ao_raw(o, ",\"x1\":"), ao_num(o, r2(b->piece[b->n - 1].x1)), ao_raw(o, ",\"y1\":"), ao_num(o, r2(b->piece[b->n - 1].y1));
            ao_raw(o, "}");
        }
    ao_raw(o, "]");
}

void app_tags_say(void)
{
    fprintf(stderr, "tags: %llu frames with tags, %llu tags drawn (most in a frame %llu; at their anchor's depth %llu, through walls "
            "%llu); pictures between: %llu requests, %llu slots told, %llu tags past the flat slots (drawn as the true picture)%s\n",
            s_frames_tagged, s_tags_drawn, s_most, s_tested, s_through, s_requests, s_slots_told, s_slots_refused,
            test_word() == TEST_NONE ? " (APP_TEST_TAGS=0: none)" : test_word() == TEST_ALL ? " (APP_TEST_TAGS=all: every seat)"
            : test_word() == TEST_PROBE ? " (APP_TEST_TAGS=probe: the walls' probes)" : test_word() == TEST_COVER
            ? " (APP_TEST_TAGS=cover: one square over the picture)" : "");
    if (s_beams_drawn)
        fprintf(stderr, "tags: a game mode's beams: %llu drawn\n", s_beams_drawn);
}
