/* app_flat.c: flat parts for high refresh's pictures between (gfx/README.md "Flat parts").
 *
 * The game's own 2D (its banners, stamps and titles) is drawn from packets: a part's function places each picture from
 * a counter and queues it (fn_1_4F734), and the queue is drawn later in the frame (fn_1_4FD64). A picture between
 * redraws the held true frame, so such a part stood for three pictures and jumped at the fourth. Its place in the next
 * true frame is not in memory when the pictures are asked (the game computes it inside that frame's drawing), but it is
 * a law of the counter. So, at the part's draw site (rows in app-sites.tsv, the rules flat_* in sim_rules_picture.c):
 *   1. the game's own function is called once more with the counter one count on ("the call ahead"); the packets it
 *      queues are kept here and not queued, its sprite-grid words go to a copy of the rules', its sounds do not start.
 *      It writes no game memory (APP_TEST_FLAT_AHEAD=1 compares all of it around every call ahead);
 *   2. the part's own call follows; its packets are queued as ever and paired, in order, with the call ahead's;
 *   3. at the queue's draw each such packet goes out under a slot's mark (AURORA_TAG_FLAT);
 *   4. when the pictures between this frame and the next are asked (app_core.cpp Redraw, the next frame's draw-half
 *      start: its steps have run), a part whose counter now holds the value the call ahead was made for gets, for each
 *      of its packets, the move from where it was drawn to where the game's function put it one count on, at each
 *      picture's share of the way. Any other count (the part ended, the count jumped, a step stood): no move.
 * Nothing is invented (both ends are the game's own placements) and there is no frame of delay.
 *
 * Reads game memory, writes none of it: no step sees any of this. Values a part shows (a time, a rank) are the step's.
 * A packet's alpha is not moved (owner: fades are not worth a correction).
 * Kinds (the rule's `part`):
 *   0  FINISH! and the place stamp: fn_1_15C6C0(count, view) from the HUD's fn_1_15DFD4, `which` the view. The count is
 *      the view's finish countdown (.bss 0x50EC, a halfword a view), in a race of ours the local racer's own (the follow
 *      rule's FINISH_COUNT, written at every step boundary: sim_rules_follow.c finwatch).
 *   1  the course intro's title card (fn_1_D0428): a SHIFT part. Its bar's x (fn_1_CFB28, .data 0x3D554) and its name's x
 *      (.data 0x3D558) are eased by the draw itself, so nothing can be called ahead; the site's rows say each piece's move
 *      to the next true frame's place by the game's own expression applied once more (flat_shift), and every packet queued
 *      in the piece's span moves by it under ONE slot (a name is 30 to 140 glyphs). `which`: 0 the bar, 1 the name's
 *      outlines (placed at whole pixels), 2 the name. The count is the intro's countdown (.bss 0x26C28, fn_1_3F7D0), one
 *      less a step; the move is made only if the eased value is still the one the draw left.
 *   2  the lap banner's four pieces flying in (fn_1_15E7F4(entry, view) from fn_1_15EFEC, `which` the view): called
 *      ahead on a copy of the HUD entry in the rules' own memory (flat_copy), its count (the entry's byte 2, .bss
 *      0x8FDA8 + 0x34 a view, counted down by a task of the step; 255 "just started" is set to 120 by the draw) one on.
 *   3  the banner fn_1_15EFEC places in its own lines after the first lap (picture 0x940B, squeezed out over its last 8
 *      counts), count the entry's byte 1. No function of its own to call: the rows run the game's own lines twice (a
 *      loop around the block: the pass ahead reads the count one on, then the block as ever); the block writes only
 *      the function's locals. (The time-extension banner, picture 0x9431 and byte 0xA, is the same form of lines; it
 *      has no rows: no race of ours shows it, so its pass ahead could not be proven by a run.)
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
#include "app_flat.h"

uint64_t app_frame_number(void);   /* app_main.c */

enum { FLAT_AHEAD = 1, FLAT_NOW = 2, FLAT_END = 3, FLAT_PACKET = 4, FLAT_DRAW = 5, FLAT_SOUND = 6, FLAT_SHIFT = 7 };   /* sim_rules_picture.c */
#define PARTS 16u     /* part calls and shift spans a frame */
#define PACKETS 16u   /* packets a part call */
#define NOT_QUEUED 0xFFFFFFFFu
#define SHIFT_SLOT 0xFFu   /* a slot's packet: the slot is a shift part's, all its packets' */
/* a packet (font.h FontDrawPacket, 0x58 bytes, the console's byte order) */
#define PK_IMAGE 0x00u
#define PK_X 0x04u
#define PK_Y 0x08u
#define PK_SCALE_X 0x10u
#define PK_SCALE_Y 0x14u
#define PK_UV 0x18u   /* u0, v0, u1, v1 */
#define PK_ROT_Z 0x28u
#define PK_ROT_Y 0x2Au
#define PK_FLAGS 0x30u
#define PK_PIVOT 0x34u
#define PK_CALLBACK 0x50u   /* its vertex callback (flag 0x4000000), a guest address */
#define PK_USER 0x54u       /* the callback's own word */
#define FLAG_AT_ONCE 0x20000u       /* drawn by fn_1_4F734 itself, never queued */
#define FLAG_PERSPECTIVE 0x40000u   /* fn_1_4EDAC's draw_perspective */
#define FLAG_WIDE 0x8000000u        /* squeezed about its pivot in the Wide Screen modes (fn_1_4EDAC, fn_1_48D80) */
#define FLAG_CALLBACK 0x4000000u    /* its vertices pass through a callback before they are sent */
/* the callbacks known: fn_1_15C4EC sets the view's scissor alone; fn_1_15C5A4 sets it and slants the picture (its two top
 * vertices moved across by the word less the view's millions: FINISH!'s letters). Any other: the packet is left as drawn */
#define CB_SCISSOR SIM_TEXT(0x15C4EC)
#define CB_SLANT SIM_TEXT(0x15C5A4)
#define IMAGES SIM_DATA(0xFCD4)     /* the picture sets (0x28 bytes each: +0 loaded, +0x20 its pictures; fn_1_4FD64 reads a height so) */
#define FLAG_SHAPE (0x03u | 0x0Cu | 0xFF000000u)   /* its corner, and fn_1_492F0's shape */
#define ASPECT SIM_BSS(0x6F5F0)     /* fn_1_A6F1C's word: 1 and 2 the Wide Screen modes */

extern uint32_t sim_rule_follow_count(uint32_t stock);   /* sim_rules_follow.c */
/* a part's count as its draw site reads it, now */
static int32_t count_finish(uint32_t view) { return (int32_t)sim_rule_follow_count(app_r16(SIM_BSS(0x50EC) + 2u * view)); }
static int32_t count_pieces(uint32_t view) { return (int32_t)sim_ld8(app_g(SIM_BSS(0x8FDA8) + 0x34u * view + 2u)); }
static int32_t count_banner_1(uint32_t view) { return (int32_t)sim_ld8(app_g(SIM_BSS(0x8FDA8) + 0x34u * view + 1u)); }
static int32_t count_intro(uint32_t which) { (void)which; return (int32_t)app_r32(SIM_BSS(0x26C28)); }
/* a shift part's eased value as the draw left it (its bits), 0 when the kind has none */
static uint32_t state_title(uint32_t which) { return app_r32(SIM_DATA(which ? 0x3D558 : 0x3D554)); }
static const struct {
    int32_t (*count)(uint32_t which);
    uint32_t (*state)(uint32_t which);
    const char *what;
} KINDS[] = {
    {count_finish, NULL, "FINISH! and the place"},
    {count_intro, state_title, "the title card"},
    {count_pieces, NULL, "the lap banner's pieces"},
    {count_banner_1, NULL, "the lap banner (picture 0x940B)"},
};

typedef struct {
    uint32_t image, flags;
    float x, y, sx, sy, pivot;
    uint32_t uv[4];   /* its cut of the picture, as bits */
    uint32_t callback;
    float user;
    int16_t rz, ry;
} place_t;
typedef struct {
    uint32_t kind, which;     /* the rule's part and its own word (a view) */
    int32_t next;             /* its value one count on */
    uint32_t aheads, nows;
    int over, good;
    /* a shift part (FLAT_SHIFT): no call ahead, every packet queued in its span moves by (dx, dy) under one slot */
    int shift;
    float dx, dy;
    uint32_t lo, hi;          /* its packets' places in the queue, lo to hi - 1 */
    uint32_t slot;            /* its slot + 1, 0 until one of its packets is drawn */
    uint32_t wide;            /* FLAG_WIDE of the packet that took the slot (one that differs is left as drawn) */
    uint32_t state;           /* its eased value's bits as the draw left it (the kind's reader) */
    place_t ahead[PACKETS];
    struct {
        place_t in, out;      /* as its function gave it; as the queue held it at its draw */
        uint32_t queue;       /* its place in the queue, NOT_QUEUED once drawn (or drawn at once) */
        int pair;             /* the call ahead's packet that is this one a count on, -1 none */
    } now[PACKETS];
} part_t;
static struct {
    uint64_t frame;           /* the frame whose draws filled the table */
    uint32_t parts, slots;
    part_t part[PARTS];
    part_t *ahead, *open;     /* the part whose call ahead runs; whose own call runs */
    struct { uint8_t part, packet; } slot[APP_FLAT_SLOTS];
    /* since the start */
    uint64_t calls, kept, sounds, sounds_reached, full, unpaired, asked, refused, moved, stood, shaped, shifts, shifted;
    uint64_t checked, changed;
} T;
static int s_on = -1, s_check = -1;
static uint8_t *s_before;   /* APP_TEST_FLAT_AHEAD: main memory, the data window and the locked cache before a call ahead */
#define CHECK_RAM (SIM_ARENA_RAM_SIZE + SIM_ARENA_WINDOW_SIZE)

int app_flat_on(void)
{
    if (s_on < 0) {   /* APP_FLAT_PARTS=0 (a test): none, the picture before flat parts */
        const char *e = getenv("APP_FLAT_PARTS");
        s_on = !(e && e[0] == '0') && gfx_flat_slots();
    }
    return s_on;
}

static void place_read(const uint8_t *p, place_t *o)
{
    o->image = sim_ld32(p + PK_IMAGE), o->flags = sim_ld32(p + PK_FLAGS);
    o->x = sim_ldf(p + PK_X), o->y = sim_ldf(p + PK_Y), o->sx = sim_ldf(p + PK_SCALE_X), o->sy = sim_ldf(p + PK_SCALE_Y);
    o->pivot = sim_ldf(p + PK_PIVOT);
    o->rz = (int16_t)sim_ld16(p + PK_ROT_Z), o->ry = (int16_t)sim_ld16(p + PK_ROT_Y);
    for (uint32_t i = 0; i < 4; i++)
        o->uv[i] = sim_ld32(p + PK_UV + 4u * i);
    o->callback = o->flags & FLAG_CALLBACK ? sim_ld32(p + PK_CALLBACK) : 0u, o->user = sim_ldf(p + PK_USER);
}

/* APP_TEST_FLAT_AHEAD=1: every call ahead between two takes of the race's memory (main memory, the data window, the
 * locked cache); a byte that differs after it is counted and the first few said */
static void check_before(void)
{
    if (!s_before)
        s_before = malloc(CHECK_RAM + SIM_ARENA_LC_SIZE);
    if (!s_before)
        return;
    memcpy(s_before, app_g(SIM_ARENA_RAM), CHECK_RAM);
    memcpy(s_before + CHECK_RAM, app_g(SIM_ARENA_LC), SIM_ARENA_LC_SIZE);
}
static void check_after(const part_t *q)
{
    if (!s_before)
        return;
    T.checked++;
    const struct { const uint8_t *was; uint32_t at, size; } r[2] = {{s_before, SIM_ARENA_RAM, CHECK_RAM},
                                                                    {s_before + CHECK_RAM, SIM_ARENA_LC, SIM_ARENA_LC_SIZE}};
    for (uint32_t k = 0; k < 2; k++) {
        const uint8_t *now = app_g(r[k].at);
        if (!memcmp(r[k].was, now, r[k].size))
            continue;
        for (uint32_t i = 0; i < r[k].size; i++)
            if (r[k].was[i] != now[i]) {
                if (T.changed++ < 16)
                    fprintf(stderr, "app: flat parts: a call ahead (%s, frame %llu) changed game memory at %08X: %02X -> %02X\n",
                            KINDS[q->kind].what, (unsigned long long)T.frame, r[k].at + i, r[k].was[i], now[i]);
            }
    }
}

/* a part of this frame's table (`a`: the rule's part and its word, `b`: its count one count on), NULL when none is taken */
/* (app_tags.c) the slots this frame's parts hold so far: the name tags take theirs from the top (at the post point, before the
 * game's 2D), and the parts never take those (slots_room) */
uint32_t app_flat_slots_now(void) { return app_flat_on() && T.frame == app_frame_number() ? T.slots : 0u; }
uint32_t app_tags_slots_held(void);   /* app_tags.c */
static uint32_t slots_room(void) { return APP_FLAT_SLOTS - app_tags_slots_held(); }
static part_t *part_new(uint32_t a, int32_t b)
{
    if (!app_flat_on() || gfx_background || gfx_layer || (a & 255u) >= sizeof KINDS / sizeof KINDS[0] || b < 0 || T.open || T.ahead)
        return NULL;
    const uint64_t frame = app_frame_number();
    if (T.frame != frame)
        T.frame = frame, T.parts = 0, T.slots = 0;
    if (T.parts == PARTS) {
        T.full++;
        return NULL;
    }
    part_t *q = &T.part[T.parts++];
    memset(q, 0, sizeof *q);
    q->kind = a & 255u, q->which = a >> 8, q->next = b;
    q->lo = q->hi = NOT_QUEUED;
    return q;
}

static uint32_t flat_hook(uint32_t op, const void *p, uint32_t a, int32_t b)
{
    switch (op) {
    case FLAT_SHIFT: {   /* p: the move to the next true frame's place, two floats of the host's */
        part_t *q = part_new(a, b);
        if (!q)
            return 0;
        q->shift = 1, q->dx = ((const float *)p)[0], q->dy = ((const float *)p)[1];
        q->state = KINDS[q->kind].state ? KINDS[q->kind].state(q->which) : 0u;
        T.open = q;
        T.shifts++;
        return 1;
    }
    case FLAT_AHEAD: {
        part_t *q = part_new(a, b);
        if (!q)
            return 0;
        T.ahead = q;
        T.calls++;
        if (s_check < 0)
            s_check = getenv("APP_TEST_FLAT_AHEAD") != NULL;
        if (s_check)
            check_before();
        return 1;
    }
    case FLAT_NOW:
        if (T.ahead && s_check > 0)
            check_after(T.ahead);
        T.open = T.ahead, T.ahead = NULL;
        return 0;
    case FLAT_END:
        if (T.open) {
            part_t *q = T.open;
            /* each of its packets with the call ahead's that is the same picture a count on: the next one in order with its
             * picture, cut and flags (a piece that comes in or goes out between the two counts has no pair, the rest keep
             * theirs) */
            uint32_t from = 0;
            for (uint32_t j = 0; j < q->nows; j++) {
                const place_t *n = &q->now[j].in;
                q->now[j].pair = -1;
                for (uint32_t k = from; !q->over && k < q->aheads; k++)
                    if (q->ahead[k].image == n->image && q->ahead[k].flags == n->flags && !memcmp(q->ahead[k].uv, n->uv, sizeof n->uv)) {
                        q->now[j].pair = (int)k, from = k + 1;
                        q->good = 1;
                        break;
                    }
                T.unpaired += q->now[j].pair < 0;
            }
            /* APP_TEST_FLAT_LOG=1 (a test): each part call's packets as placed, the call ahead's and its own */
            static int log = -1;
            if (log < 0)
                log = getenv("APP_TEST_FLAT_LOG") != NULL;
            if (log && q->shift)
                fprintf(stderr, "flatlog S %llu %d %u %.4f %.4f packets %u\n", (unsigned long long)T.frame, q->next, q->which, q->dx, q->dy,
                        q->hi - q->lo);
            if (log) {
                for (uint32_t k = 0; k < q->aheads; k++)
                    fprintf(stderr, "flatlog A %llu %d %u %04X %.3f %.3f %.5f %.5f %08X\n", (unsigned long long)T.frame, q->next, k, q->ahead[k].image,
                            q->ahead[k].x, q->ahead[k].y, q->ahead[k].sx, q->ahead[k].sy, q->ahead[k].flags);
                for (uint32_t j = 0; j < q->nows; j++)
                    fprintf(stderr, "flatlog N %llu %d %u %04X %.3f %.3f %.5f %.5f %08X pair %d\n", (unsigned long long)T.frame, q->next + 1, j,
                            q->now[j].in.image, q->now[j].in.x, q->now[j].in.y, q->now[j].in.sx, q->now[j].in.sy, q->now[j].in.flags, q->now[j].pair);
            }
            T.open = NULL;
        }
        return 0;
    case FLAT_PACKET:
        if (b) {   /* the call ahead's: kept, never queued */
            part_t *q = T.ahead;
            T.kept++;
            if (q && q->aheads < PACKETS)
                place_read(p, &q->ahead[q->aheads++]);
            else if (q)
                q->over = 1;
        } else if (T.open && T.open->shift) {
            part_t *q = T.open;   /* its span's packets are one run of the queue (nothing else queues inside it) */
            if (!(sim_ld32((const uint8_t *)p + PK_FLAGS) & FLAG_AT_ONCE)) {
                if (q->lo == NOT_QUEUED)
                    q->lo = a;
                q->hi = a + 1u, q->good = 1;
                T.shifted++;
            }
        } else if (T.open) {
            part_t *q = T.open;
            if (q->nows < PACKETS) {
                place_read(p, &q->now[q->nows].in);
                q->now[q->nows].queue = q->now[q->nows].in.flags & FLAG_AT_ONCE ? NOT_QUEUED : a;
                q->nows++;
            } else
                q->over = 1;
        }
        return 0;
    case FLAT_SOUND:
        *(a ? &T.sounds_reached : &T.sounds) += 1;
        return 0;
    case FLAT_DRAW: {
        if (T.frame != app_frame_number() || !T.parts)
            return 0;
        if (!p) {   /* the queue is drawn: its places mean nothing from here on */
            for (uint32_t i = 0; i < T.parts; i++) {
                for (uint32_t j = 0; j < T.part[i].nows; j++)
                    T.part[i].now[j].queue = NOT_QUEUED;
                T.part[i].lo = T.part[i].hi = NOT_QUEUED;
            }
            return 0;
        }
        for (uint32_t i = 0; i < T.parts; i++) {
            part_t *q = &T.part[i];
            if (q->shift) {
                if (a < q->lo || a >= q->hi)
                    continue;
                /* a move alone: right for any flat packet, whatever its turn, its scale and its callback (the ones of the
                 * title's text set texture matrices from the texture's own coordinates, never a vertex) */
                const uint32_t flags = sim_ld32((const uint8_t *)p + PK_FLAGS);
                if (flags & FLAG_PERSPECTIVE) {
                    T.shaped++;
                    return 0;
                }
                if (!q->slot) {
                    T.asked++;
                    if (T.slots >= slots_room()) {
                        T.refused++;
                        q->lo = q->hi = NOT_QUEUED;
                        return 0;
                    }
                    T.slot[T.slots].part = (uint8_t)i, T.slot[T.slots].packet = SHIFT_SLOT;
                    q->slot = ++T.slots, q->wide = flags & FLAG_WIDE;
                } else if ((flags & FLAG_WIDE) != q->wide) {
                    T.shaped++;
                    return 0;
                }
                return q->slot;
            }
            for (uint32_t j = 0; q->good && j < q->nows; j++) {
                if (q->now[j].queue != a)
                    continue;
                q->now[j].queue = NOT_QUEUED;
                if (q->now[j].pair < 0)
                    return 0;
                place_read(p, &q->now[j].out);
                const place_t *o = &q->now[j].out, *n = &q->ahead[q->now[j].pair];
                /* moved as a whole only where its placement is a move and a scale: the same picture, corner and shape,
                 * flat, not turned */
                if (o->image != n->image || ((o->flags ^ n->flags) & (FLAG_SHAPE | FLAG_WIDE)) || (o->flags & FLAG_PERSPECTIVE) || o->rz ||
                    o->ry || n->rz || n->ry || !(fabsf(o->sx) > 1e-6f) || !(fabsf(o->sy) > 1e-6f) || o->callback != n->callback ||
                    (o->callback && o->callback != CB_SCISSOR && o->callback != CB_SLANT)) {
                    T.shaped++;
                    return 0;
                }
                T.asked++;
                if (T.slots >= slots_room()) {
                    T.refused++;
                    return 0;
                }
                T.slot[T.slots].part = (uint8_t)i, T.slot[T.slots].packet = (uint8_t)j;
                return ++T.slots;
            }
        }
        return 0;
    }
    }
    return 0;
}

extern uint32_t (*sim_flat_hook)(uint32_t op, const void *p, uint32_t a, int32_t b);   /* sim_rules_picture.c */
void app_flat_start(void) { sim_flat_hook = flat_hook; }

uint32_t app_flat_at(double share, int first, float out[APP_FLAT_SLOTS][16])
{
    if (!T.slots || T.frame + 1 != app_frame_number())
        return 0;
    const double t = share < 0 ? 0 : share > 1 ? 1 : share;   /* (never past the next true place) */
    const uint32_t aspect = app_r32(ASPECT);
    for (uint32_t i = 0; i < T.slots; i++) {
        const part_t *q = &T.part[T.slot[i].part];
        const uint32_t j = T.slot[i].packet;
        float *m = out[i];
        for (int k = 0; k < 16; k++)
            m[k] = k % 5 == 0 ? 1.0f : 0.0f;
        /* the count now: the one the call ahead was made for, or no move */
        const int32_t count = KINDS[q->kind].count(q->which);
        if (count != q->next || (q->shift && KINDS[q->kind].state && KINDS[q->kind].state(q->which) != q->state)) {
            T.stood += first != 0;
            continue;
        }
        T.moved += first != 0;
        if (q->shift) {   /* (the Wide Screen squeeze about a pivot takes a move across by its 0.75) */
            m[3] = (float)(q->dx * t * (q->wide && (aspect == 1 || aspect == 2) ? 0.75 : 1.0)), m[7] = (float)(q->dy * t);
            continue;
        }
        const place_t *a = &q->now[j].out, *in = &q->now[j].in, *b = &q->ahead[q->now[j].pair];
        /* (the queue's own shift of a packet, fn_1_4F734's, is the same one count on) */
        const double x0 = a->x, y0 = a->y, x1 = (double)b->x + ((double)a->x - in->x), y1 = (double)b->y + ((double)a->y - in->y);
        const double kx = (a->sx + ((double)b->sx - a->sx) * t) / a->sx, ky = (a->sy + ((double)b->sy - a->sy) * t) / a->sy;
        const double x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
        /* T(x, y) S(kx, ky) T(-x0, -y0) */
        double tx = x - kx * x0;
        const double ty = y - ky * y0;
        if ((a->flags & FLAG_WIDE) && (aspect == 1 || aspect == 2)) {
            /* the packet's place is squeezed about its pivot after it (W = T(p) S(0.75, 1) T(-p)): W C W^-1 */
            const double p = a->pivot;
            tx = -kx * p + 0.75 * (kx * p + tx - p) + p;
        }
        m[0] = (float)kx, m[3] = (float)tx, m[5] = (float)ky, m[7] = (float)ty;
        if (a->callback == CB_SLANT) {
            /* the slant is added after the placement, to the top edge alone, and is the same one count on: it must not
             * grow with the picture. Across the drawn picture's height it is s (top) to 0 (bottom), so the scale's share of
             * it is taken back by y: x' = kx x + tx + s (1 - kx) (bottom - y) / height */
            const double s = (double)a->user - 1e6 * (double)(int32_t)(a->user / 1e6f);
            const uint32_t set = app_r32(IMAGES + ((a->image >> 8) & 0xFFFFu) * 0x28u + 0x20u);
            const uint32_t info = set ? app_r32(set + 4u) : 0u;
            const double h = info ? (double)app_r16(info + (a->image & 0xFFu) * 16u + 0xAu) * a->sy : 0.0;
            const uint32_t corner = (a->flags >> 2) & 3u;
            const double bottom = corner == 2 ? y0 + h / 2 : corner == 3 ? y0 : y0 + h;
            if (fabs(h) > 1e-6) {
                m[1] = (float)(-s * (1 - kx) / h);
                m[3] = (float)(tx + s * (1 - kx) * bottom / h);
            }
        }
    }
    return T.slots;
}

void app_flat_say(void)
{
    if (!T.calls && !T.shifts)
        return;
    fprintf(stderr, "app: flat parts: %llu shift spans (their packets %llu); %llu calls ahead (their packets kept back %llu, their sounds %llu; sounds that reached the sound "
            "queue %llu), %llu a frame too many, %llu of the parts' own packets without one of the call ahead's; slots asked for by the draws %llu, refused "
            "%llu (all %d in use), left as drawn for their shape %llu; of the slots a request read, %llu moved, %llu left (the count "
            "not the next)\n",
            (unsigned long long)T.shifts, (unsigned long long)T.shifted, (unsigned long long)T.calls, (unsigned long long)T.kept,
            (unsigned long long)T.sounds, (unsigned long long)T.sounds_reached,
            (unsigned long long)T.full, (unsigned long long)T.unpaired, (unsigned long long)T.asked, (unsigned long long)T.refused,
            APP_FLAT_SLOTS, (unsigned long long)T.shaped, (unsigned long long)T.moved, (unsigned long long)T.stood);
    if (s_check > 0)
        fprintf(stderr, "app: flat parts: APP_TEST_FLAT_AHEAD: %llu calls ahead checked, %llu bytes of game memory changed by them\n",
                (unsigned long long)T.checked, (unsigned long long)T.changed);
}
