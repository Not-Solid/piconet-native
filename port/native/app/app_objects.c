/* app_objects.c: object slots for high refresh's pictures between (gfx/README.md "Object slots").
 *
 * A machine's draws are moved in the pictures between by the machine's own move, known because its next pose is in memory
 * when the pictures are asked. Other things of the race are in the same case: state the game advances before a frame's
 * drawing, drawn from that state alone: the course's placed models that move (fn_1_9BBE4's placements), Meteor Stream's
 * meteors, the countdown's starter. Each such draw site tells its object here (the rule object_slot,
 * sim_rules_picture.c; rows in app-sites.tsv), and ONE path serves them all:
 *
 *   - a kind (KINDS below) says how the thing's pose is read from its record: a short product of terms as the game's
 *     draw composes it (place, turns, scale, a matrix), and what the kind is like: whether every one of them moves
 *     (`always`) or only some, whether its draws are laid in the view from its place alone (`place_only`), whether its
 *     step keeps a velocity (`velocity`: then its move is its own exactly when its place is the drawn one plus that);
 *   - at a draw the object's pose is read and kept, in host memory, by its address and part. One that moves gets a slot
 *     for this true frame, in draw order, and its draws go out under Aurora's mark for that slot (AURORA_TAG_OBJECT):
 *     at once for an `always` kind, else from the frame after one in which its pose changed;
 *   - when the pictures between this frame and the next are asked (app_core.cpp Redraw, at the next frame's draw-half
 *     start: the game has advanced its state), each slot's object is read again and gets its own move in the world at
 *     each picture's share of the way (terms blended one by one: places and scales straight, angles the short way),
 *     which Redraw puts between the camera's correction and the true view (gfx.h gfx_redraw_objects). A move that is
 *     not the thing's next (an entry begun again, a loop's wrap: not its place plus its velocity, or for a kind without
 *     one out of line with the move before, the camera's flight rule in runahead.cpp Judge) gets none: the camera's
 *     correction alone, as before.
 *
 * Reads game memory, writes none of it: no step sees any of this. What a slot reads is this viewer's own memory: a kind
 * whose state differs between two viewers of one race (the meteors: placed from the viewer's camera, drawn from the
 * effects' generator; port/facts/rollback-state.tsv partial-guard-effects-generator) is simply moved as this viewer has it.
 *
 * Not covered (counted with APP_OBJECT_LOG): a placement evaluated at its draw, per viewer, by the game's own design (flag
 * 0x40000 or a list at +0x38: fn_1_9AF80(record, 1, 0) inside the loop), whose next pose is not in memory when the
 * pictures are asked, and a skinned placement's bones (the same); a placement drawn at a matrix its caller gave.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_rt.h"
#include "gfx.h"
#include "sim_image.h"
#include "app_objects.h"

uint64_t app_frame_number(void);   /* app_main.c */

/* ---- a pose: the product of its terms, left to right, as the game's draw multiplies them onto the view ---- */
enum { TERM_PLACE, TERM_SCALE, TERM_X, TERM_Y, TERM_Z, TERM_MATRIX };
typedef struct {
    uint8_t op;
    int16_t turn;      /* TERM_X/Y/Z: the game's angle, 0x10000 a turn */
    float v[3];        /* TERM_PLACE, TERM_SCALE */
} term_t;
#define TERMS 8
typedef struct {       /* (always cleared whole before it is filled: two are compared as bytes) */
    uint8_t n, readable;
    term_t t[TERMS];
    float m[12];       /* TERM_MATRIX's 3x4 (one a pose at most) */
    uint32_t sort;     /* the record's words that say it is still the same thing: one that must not change, */
    int32_t life;      /* and one that must stay above 0 (a kind without them: 0 and 1) */
} pose_t;

static void term_place(pose_t *p, float x, float y, float z)
{
    term_t *t = &p->t[p->n++];
    t->op = TERM_PLACE, t->v[0] = x, t->v[1] = y, t->v[2] = z;
}
static void term_place_at(pose_t *p, uint32_t at) { term_place(p, sim_gf(at), sim_gf(at + 4), sim_gf(at + 8)); }
static void term_scale(pose_t *p, float x, float y, float z)
{
    term_t *t = &p->t[p->n++];
    t->op = TERM_SCALE, t->v[0] = x, t->v[1] = y, t->v[2] = z;
}
static void term_turn(pose_t *p, uint8_t op, int16_t turn)
{
    term_t *t = &p->t[p->n++];
    t->op = op, t->turn = turn;
}
static void term_matrix_at(pose_t *p, uint32_t at)
{
    p->t[p->n++].op = TERM_MATRIX;
    for (uint32_t i = 0; i < 12; i++)
        p->m[i] = sim_gf(at + 4 * i);
}

/* a = a * b (4x4s, row-major, the last row 0 0 0 1) */
static void mul(double a[16], const double b[16])
{
    double o[16];
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++)
            o[4 * i + k] = a[4 * i] * b[k] + a[4 * i + 1] * b[4 + k] + a[4 * i + 2] * b[8 + k] + a[4 * i + 3] * b[12 + k];
    memcpy(a, o, sizeof o);
}
static void one(double m[16])
{
    for (int i = 0; i < 16; i++)
        m[i] = i % 5 == 0 ? 1.0 : 0.0;
}
/* the inverse of an affine 4x4 (0 when it has none) */
static int inverse(const double m[16], double o[16])
{
    const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (!(fabs(det) > 1e-30) || !isfinite(det))
        return 0;
    one(o);
    o[0] = (e * i - f * h) / det, o[1] = (c * h - b * i) / det, o[2] = (b * f - c * e) / det;
    o[4] = (f * g - d * i) / det, o[5] = (a * i - c * g) / det, o[6] = (c * d - a * f) / det;
    o[8] = (d * h - e * g) / det, o[9] = (b * g - a * h) / det, o[10] = (a * e - b * d) / det;
    for (int r = 0; r < 3; r++)
        o[4 * r + 3] = -(o[4 * r] * m[3] + o[4 * r + 1] * m[7] + o[4 * r + 2] * m[11]);
    return 1;
}
#define TURN (6.283185307179586 / 65536.0)
/* one term's matrix (the game's rotations: ppc_mtx.c mathutil_mtxA_rotate_x/_y/_z) */
static void term_matrix(const term_t *t, const float m34[12], double turn, double r[16])
{
    one(r);
    const double c = cos(turn), s = sin(turn);
    switch (t->op) {
    case TERM_PLACE: r[3] = t->v[0], r[7] = t->v[1], r[11] = t->v[2]; break;
    case TERM_SCALE: r[0] = t->v[0], r[5] = t->v[1], r[10] = t->v[2]; break;
    case TERM_X: r[5] = c, r[6] = -s, r[9] = s, r[10] = c; break;
    case TERM_Y: r[0] = c, r[2] = s, r[8] = -s, r[10] = c; break;
    case TERM_Z: r[0] = c, r[1] = -s, r[4] = s, r[5] = c; break;
    default:
        for (int i = 0; i < 12; i++)
            r[i] = m34[i];
    }
}
static void pose_matrix(const pose_t *p, double m[16])
{
    one(m);
    for (uint32_t k = 0; k < p->n; k++) {
        double r[16];
        term_matrix(&p->t[k], p->m, p->t[k].turn * TURN, r);
        mul(m, r);
    }
}
/* the pose t of the way from a to b (the same terms in both) */
static void pose_between(const pose_t *a, const pose_t *b, double t, double m[16])
{
    one(m);
    for (uint32_t k = 0; k < a->n; k++) {
        const term_t *x = &a->t[k], *y = &b->t[k];
        term_t z = *x;
        float m34[12];
        for (int i = 0; i < 3; i++)
            z.v[i] = (float)(x->v[i] + ((double)y->v[i] - x->v[i]) * t);
        for (int i = 0; i < 12; i++)
            m34[i] = (float)(a->m[i] + ((double)b->m[i] - a->m[i]) * t);
        double r[16];
        term_matrix(&z, m34, x->turn * TURN + (int16_t)(y->turn - x->turn) * TURN * t, r);
        mul(m, r);
    }
}
static int pose_like(const pose_t *a, const pose_t *b)
{
    if (a->n != b->n)
        return 0;
    for (uint32_t k = 0; k < a->n; k++)
        if (a->t[k].op != b->t[k].op)
            return 0;
    return 1;
}
static void pose_read(void (*read)(uint32_t at, uint32_t word, pose_t *p), uint32_t at, uint32_t word, pose_t *p)
{
    memset(p, 0, sizeof *p);
    p->readable = 1, p->life = 1;
    read(at, word, p);
}

/* ---- the kinds (the rule's `part`: the kind in its low byte, the site's own word above it) ---- */
typedef struct {
    const char *name;
    void (*read)(uint32_t at, uint32_t word, pose_t *p);
    uint8_t always;       /* every one drawn moves: a slot at its first draw (else from the frame after its pose changed) */
    uint8_t place_only;   /* its draws are laid in the view from its place: moved by the place alone */
    int16_t velocity;     /* its step's velocity in the record (-1 none): the move is its own when place = drawn + velocity */
} kind_t;

/* Meteor Stream's meteors (course 32, the background's draw fn_1_FF038). The entry (0x44C bytes, 100 of them at the
 * background object + 0x434): +0 kind, +4 life, +8 place, +0x20 velocity, +0x2C/+0x2E the angles about x and y (s16),
 * +0x38 scale; its step fn_1_FED34 adds the velocity to the place and the spins to the angles. */
static void read_streak(uint32_t at, uint32_t word, pose_t *p)   /* a sprite laid in the view from place and velocity */
{
    (void)word;
    term_place_at(p, at + 8);
    p->sort = app_r32(at), p->life = (int32_t)app_r32(at + 4);
}
static void read_rock(uint32_t at, uint32_t word, pose_t *p)     /* its model: T(place) S(scale) Ry Rx */
{
    (void)word;
    const float s = sim_gf(at + 0x38);
    term_place_at(p, at + 8);
    term_scale(p, s, s, s);
    term_turn(p, TERM_Y, (int16_t)app_r16(at + 0x2E));
    term_turn(p, TERM_X, (int16_t)app_r16(at + 0x2C));
    p->sort = app_r32(at), p->life = (int32_t)app_r32(at + 4);
}
/* A placement of the course loop fn_1_9BBE4, placed from its own record (0x40 bytes: +0 flags, +0xC place, +0x18 the
 * angles about x, y, z (s16), +0x20 scale, +0x30 its animation, +0x38 a list, +0x3C a matrix of its own). The
 * background's step (BackGroundCalc fn_1_9A5CC -> fn_1_9AF80, or the course's own update) writes place, angles and
 * scale from the animation's keys; the draw multiplies the matrix, or T Rz Ry Rx S. One evaluated at its draw (flag
 * 0x40000 or a list): not readable. The bob of flag 0x100000 (a circle of one unit about the place, 0.0245 units a
 * frame, by the background's step count) is left out of the pose: it stays at the true frames' rate, where it is under
 * a pixel beyond some 30 units; in the pose every such placement would take a slot every frame (84 on course 11). */
#define PLACED_AT_DRAW 0x40000u
#define PLACED_BOBS 0x100000u
static void read_placed(uint32_t at, uint32_t word, pose_t *p)
{
    (void)word;
    if ((app_r32(at) & PLACED_AT_DRAW) || app_r32(at + 0x38) != 0) {
        p->readable = 0;
        return;
    }
    if (app_r32(at + 0x3C) != 0) {
        term_matrix_at(p, app_r32(at + 0x3C));
        return;
    }
    term_place_at(p, at + 0xC);
    term_turn(p, TERM_Z, (int16_t)app_r16(at + 0x1C));
    term_turn(p, TERM_Y, (int16_t)app_r16(at + 0x1A));
    term_turn(p, TERM_X, (int16_t)app_r16(at + 0x18));
    term_scale(p, sim_gf(at + 0x20), sim_gf(at + 0x24), sim_gf(at + 0x28));
}
/* The countdown's starter (StarterDisp fn_1_1050D0; its step fn_1_1049E0 moves it). The viewport's record (0x88 bytes
 * at .bss 0x85298): +0 place, +0x48 a 3x4, +0x78 an angle in degrees, +0x80 the angle about y (s16). A piece is drawn
 * at T(place) Ry M [the second pass's scale] Rx(the piece's turn): four pieces turn by the executable's count of passes
 * (the periods and signs below are the draw's own expressions, unsigned as there), one stands, three turn by the
 * record's angle. `word`: the pass (0 to 2) in its low four bits, the piece above. (With four viewports the draw adds a
 * shift: no pictures between are made then.) */
#define STARTER_CONSTANTS SIM_RODATA(0x78D0)   /* +4 the degrees' scale, +0x24 and +0x10 the second pass's scale */
#define PASS_COUNT 0x801A66A0u                 /* facts GAME_PASSES */
static void read_starter(uint32_t at, uint32_t word, pose_t *p)
{
    const uint32_t pass = word & 0xFu, piece = word >> 4, c = app_r32(PASS_COUNT);
    term_place_at(p, at);
    term_turn(p, TERM_Y, (int16_t)app_r16(at + 0x80));
    term_matrix_at(p, at + 0x48);
    if (pass == 1)
        term_scale(p, sim_gf(STARTER_CONSTANTS + 0x24), sim_gf(STARTER_CONSTANTS + 0x10), sim_gf(STARTER_CONSTANTS + 0x10));
    switch (piece) {
    case 0: term_turn(p, TERM_X, (int16_t)(((c % 300u) << 16) / 300u)); break;
    case 1: term_turn(p, TERM_X, (int16_t)((0u - ((c % 300u) << 16)) / 300u)); break;
    case 2: term_turn(p, TERM_X, (int16_t)((0u - ((c % 100u) << 16)) / 100u)); break;
    case 3: term_turn(p, TERM_X, (int16_t)(((c % 60u) << 16) / 60u)); break;
    case 4: break;
    default: term_turn(p, TERM_X, (int16_t)(int32_t)(sim_gf(STARTER_CONSTANTS + 4) * sim_gf(at + 0x78)));
    }
}
static void read_none(uint32_t at, uint32_t word, pose_t *p)
{
    (void)at, (void)word;
    p->readable = 0;
}
static const kind_t KINDS[] = {
    {"a meteor's streak", read_streak, 1, 1, 0x20},
    {"a meteor's rock", read_rock, 1, 0, 0x20},
    {"a placement by its record", read_placed, 0, 0, -1},
    {"a placement by its caller's matrix", read_none, 0, 0, -1},
    {"the starter's piece", read_starter, 0, 0, -1},
};
#define KIND_COUNT (sizeof KINDS / sizeof KINDS[0])
/* a move without a velocity to hold it to is the thing's own when in line with the move before: at most twice it and a
 * unit (runahead.cpp FLIGHT_SHARE, FLIGHT_MARGIN: the camera's flights are judged the same way) */
#define LINE_SHARE 2.0
#define LINE_MARGIN 1.0

/* ---- the things drawn: by address and part, kept from one frame to the next ---- */
typedef struct {
    uint32_t at, part;
    uint64_t frame;      /* the frame it was last drawn in (0: never) */
    pose_t pose;         /* as drawn then */
    double before;       /* how far its place had moved from the frame before's (below 0: not drawn in the frame before) */
    uint32_t slot;       /* its slot + 1 in that frame, 0 none */
    double world[12];    /* (APP_OBJECT_LOG) its first draw's matrix in the world, from the game's own two */
} thing_t;
#define THINGS 16384u
#define PROBES 16u
static thing_t s_things[THINGS];
static struct {
    uint64_t frame;      /* the frame whose draws filled the slots */
    uint32_t n, most;
    thing_t *s[APP_OBJECT_SLOTS];
    uint64_t asked, full, moved, stood, lost;   /* since the start: slots asked for, refused, moved, left; things not kept */
} T;
static int s_on = -1, s_log = -1;

static thing_t *thing(uint32_t at, uint32_t part, uint64_t frame)
{
    uint32_t h = ((at >> 2) * 2654435761u ^ part * 40503u) & (THINGS - 1u);
    thing_t *room = NULL;
    for (uint32_t k = 0; k < PROBES; k++, h = (h + 1u) & (THINGS - 1u)) {
        thing_t *e = &s_things[h];
        if (e->at == at && e->part == part && e->frame != 0)
            return e;
        if (!room && e->frame + 1 < frame)   /* (drawn neither in this frame nor in the one before: its place is free) */
            room = e;
    }
    if (room) {
        memset(room, 0, sizeof *room);
        room->at = at, room->part = part;
    }
    return room;
}
static void place_of(const pose_t *p, double at[3])
{
    double m[16];
    pose_matrix(p, m);
    at[0] = m[3], at[1] = m[7], at[2] = m[11];
}
static double apart(const double a[3], const double b[3])
{
    return sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

/* ---- APP_OBJECT_LOG=1|2 (a measuring tool): what moves by itself at the draw sites, whatever its kind can read. The
 * draw's matrix in the world is the game's own two (the maths area's mtxA = view x model, mtxB = view) and is compared
 * with the same thing's of the frame before. 1: the run's end table by kind and sort; 2: each such draw as well. ---- */
#define SORTS 16u
static struct { uint64_t draws, movers, slots; double most, sum; } s_seen[KIND_COUNT][SORTS];
static uint64_t s_log_frames, s_log_frame;
/* a placement's sort (log_sort's bits): 1 with an animation, 2 evaluated at its draw, 4 with a matrix of its own, 8 it bobs */
static const char *const SORT_NAMES[SORTS] = {"plain", "animated", "at its draw", "animated, at its draw", "own matrix", "animated, own matrix",
    "at its draw, own matrix", "animated, at its draw, own matrix", "bobs", "animated, bobs", "at its draw, bobs", "animated, at its draw, bobs",
    "own matrix, bobs", "animated, own matrix, bobs", "at its draw, own matrix, bobs", "all four"};
static uint32_t log_sort(uint32_t kind, uint32_t at)
{
    if (kind != 2 && kind != 3)
        return 0;
    const uint32_t flags = app_r32(at);
    return (uint32_t)(app_r32(at + 0x30) != 0) | (uint32_t)((flags & PLACED_AT_DRAW) || app_r32(at + 0x38) != 0) << 1 |
           (uint32_t)(app_r32(at + 0x3C) != 0) << 2 | (uint32_t)((flags & PLACED_BOBS) != 0) << 3;
}
static void log_world(double w[12])
{
    double a[16], b[16], bi[16];
    one(a), one(b);
    for (uint32_t i = 0; i < 12; i++)
        a[i] = sim_gf(0xE0000000u + 4 * i), b[i] = sim_gf(0xE0000030u + 4 * i);
    if (!inverse(b, bi))
        one(bi);
    mul(bi, a);
    memcpy(w, bi, 12 * sizeof(double));
}
static void log_draw(const thing_t *e, uint32_t kind, uint64_t frame, int first, int drawn_before, const double was[12])
{
    if (s_log_frame != frame)
        s_log_frame = frame, s_log_frames++;
    const uint32_t sort = log_sort(kind, e->at);
    s_seen[kind][sort].draws++;
    if (!first)
        return;
    s_seen[kind][sort].slots += e->slot != 0;
    if (!drawn_before)
        return;
    /* how far the draw's frame moved in the world: its origin and a point 10 out on each axis */
    static const double pts[4][3] = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}, {0, 0, 10}};
    double most = 0, size = 0;
    for (uint32_t k = 0; k < 4; k++) {
        double a[3], b[3];
        for (uint32_t r = 0; r < 3; r++) {
            a[r] = was[4 * r] * pts[k][0] + was[4 * r + 1] * pts[k][1] + was[4 * r + 2] * pts[k][2] + was[4 * r + 3];
            b[r] = e->world[4 * r] * pts[k][0] + e->world[4 * r + 1] * pts[k][1] + e->world[4 * r + 2] * pts[k][2] + e->world[4 * r + 3];
            size += fabs(b[r]);
        }
        const double d = apart(a, b);
        most = d > most ? d : most;
    }
    /* (the game's single floats: a thing that stands differs by its coordinates' last bits as the view moves) */
    const double eye = fabs(sim_gf(0xE000003Cu)) + fabs(sim_gf(0xE000004Cu)) + fabs(sim_gf(0xE000005Cu));
    if (!(most > 0.02 + 4e-6 * (size + eye)))
        return;
    s_seen[kind][sort].movers++;
    s_seen[kind][sort].sum += most;
    if (most > s_seen[kind][sort].most)
        s_seen[kind][sort].most = most;
    if (s_log >= 2)
        fprintf(stderr, "objects: frame %llu: %s %08X word %u sort %u flags %08X: moved %.3f in the world, to %.1f %.1f %.1f; at view %.2f %.2f "
                "%.2f; slot %u\n", (unsigned long long)frame, KINDS[kind].name, e->at, e->part >> 8, sort, kind == 2 || kind == 3 ? app_r32(e->at) : 0u, most,
                e->world[3], e->world[7], e->world[11], sim_gf(0xE000000Cu), sim_gf(0xE000001Cu), sim_gf(0xE000002Cu), e->slot);
}

extern uint32_t (*sim_object_slot)(uint32_t at, uint32_t part);   /* sim_rules_picture.c */
void app_objects_start(void) { sim_object_slot = app_objects_slot; }

int app_objects_on(void)
{
    if (s_on < 0) {   /* APP_OBJECT_SLOTS=0 (a test): none, the picture before object slots */
        const char *e = getenv("APP_OBJECT_SLOTS");
        const int room = gfx_object_slots();
        s_on = e && e[0] == '0' ? 0 : room > APP_OBJECT_SLOTS ? APP_OBJECT_SLOTS : room;
    }
    return s_on;
}

uint32_t app_objects_slot(uint32_t at, uint32_t part)
{
    if (s_log < 0) {
        const char *e = getenv("APP_OBJECT_LOG");
        s_log = e ? atoi(e) : 0;
    }
    const uint32_t kind = part & 0xFFu;
    if ((!app_objects_on() && !s_log) || gfx_background || !at || kind >= KIND_COUNT)
        return 0;
    const kind_t *k = &KINDS[kind];
    const uint64_t frame = app_frame_number() + 1u;   /* (from 1: a thing's frame 0 is "never drawn") */
    if (T.frame != frame)
        T.frame = frame, T.n = 0;
    thing_t *e = thing(at, part, frame);
    if (!e) {
        T.lost++;
        return 0;
    }
    if (e->frame == frame) {   /* drawn again in this frame (a second pass, a second viewport): the slot it has */
        if (s_log)
            log_draw(e, kind, frame, 0, 0, NULL);
        return e->slot;
    }
    const int drawn_before = e->frame + 1 == frame;
    pose_t now;
    pose_read(k->read, at, part >> 8, &now);
    int moves = k->always && now.readable;
    double before = -1;
    if (drawn_before && now.readable && e->pose.readable && pose_like(&e->pose, &now)) {
        before = 0;
        if (memcmp(&e->pose, &now, sizeof now) != 0) {
            double a[3], b[3];
            place_of(&e->pose, a), place_of(&now, b);
            before = apart(a, b);
            moves = 1;
        }
    }
    memcpy(&e->pose, &now, sizeof now);
    e->frame = frame, e->before = before, e->slot = 0;
    if (moves && app_objects_on()) {
        T.asked++;
        if (T.n >= (uint32_t)app_objects_on())
            T.full++;
        else {
            T.s[T.n] = e;
            e->slot = ++T.n;
            T.most = T.n > T.most ? T.n : T.most;
        }
    }
    if (s_log) {
        double was[12];
        memcpy(was, e->world, sizeof was);
        log_world(e->world);
        log_draw(e, kind, frame, 1, drawn_before, was);
    }
    return e->slot;
}

uint32_t app_objects_at(double share, int first, float out[APP_OBJECT_SLOTS][16])
{
    const double t = share < 0 ? 0 : share > 1 ? 1 : share;   /* (never past the next true pose) */
    for (uint32_t i = 0; i < T.n; i++) {
        const thing_t *e = T.s[i];
        const kind_t *k = &KINDS[e->part & 0xFFu];
        const pose_t *a = &e->pose;
        pose_t b;
        pose_read(k->read, e->at, e->part >> 8, &b);
        double w[16], pa[3], pb[3];
        one(w);
        /* the same thing, a step on */
        int own = b.readable && pose_like(a, &b) && b.sort == a->sort && a->life > 0 && b.life > 0;
        if (own) {
            place_of(a, pa), place_of(&b, pb);
            if (k->velocity >= 0) {
                /* where its step put it: the drawn place plus its velocity */
                double off = 0, size = 1;
                for (uint32_t r = 0; r < 3; r++) {
                    const double v = sim_gf(e->at + (uint32_t)k->velocity + 4 * r);
                    off += fabs(pb[r] - (pa[r] + v)), size += fabs(v) + fabs(pa[r]);
                }
                own = isfinite(off) && off <= 1e-3 * size;
            } else {
                const double d = apart(pa, pb);
                own = isfinite(d) && e->before >= 0 && d <= LINE_SHARE * e->before + LINE_MARGIN;
            }
        }
        if (own) {
            T.moved += first != 0;
            if (k->place_only) {
                for (uint32_t r = 0; r < 3; r++)
                    w[4 * r + 3] = (pb[r] - pa[r]) * t;
            } else {
                /* M(t) M(0)^-1 */
                double m0[16], inv[16];
                pose_matrix(a, m0);
                if (inverse(m0, inv)) {
                    pose_between(a, &b, t, w);
                    mul(w, inv);
                }
            }
        } else
            T.stood += first != 0;
        for (int j = 0; j < 16; j++)
            out[i][j] = (float)w[j];
    }
    return T.n;
}

void app_objects_say(void)
{
    if (T.asked || T.lost)
        fprintf(stderr, "app: object slots: %llu asked for by the draws, %llu refused (all %d in use; %u the most in a frame), %llu things not "
                "kept; of the slots a request read, %llu moved by their own step, %llu left to the camera (begun again, out of line, or "
                "standing)\n", (unsigned long long)T.asked, (unsigned long long)T.full, app_objects_on(), T.most, (unsigned long long)T.lost,
                (unsigned long long)T.moved, (unsigned long long)T.stood);
    if (s_log > 0) {
        fprintf(stderr, "objects: %llu frames with such draws; by kind and sort: draws a frame, of them moving by themselves a frame (the "
                "furthest and the mean move in the world, units a frame), slots a frame\n", (unsigned long long)s_log_frames);
        const double f = s_log_frames ? (double)s_log_frames : 1.0;
        for (uint32_t k = 0; k < KIND_COUNT; k++)
            for (uint32_t s = 0; s < SORTS; s++)
                if (s_seen[k][s].draws)
                    fprintf(stderr, "objects:   %s (%s): %.2f draws, %.3f moving (%.2f, %.2f), %.3f with a slot\n", KINDS[k].name, SORT_NAMES[s],
                            s_seen[k][s].draws / f, s_seen[k][s].movers / f, s_seen[k][s].most,
                            s_seen[k][s].movers ? s_seen[k][s].sum / s_seen[k][s].movers : 0.0, s_seen[k][s].slots / f);
    }
}
