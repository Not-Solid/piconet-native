/* (world-s2) THE HELD COURSE, the game thread's half (fzgx-docs research/renderer-held-course.md, stage 1; Aurora
 * lib/fzr/world.cpp the render worker's half; the wire: gfx_fzr_world.h).
 *
 * The course loop fn_1_9BBE4 (its main call, from fn_1_9CC6C) drew every placement itself: per placement the per-viewer
 * evaluation, the content tests, the matrix, the level of detail, the frustum, the draw settings and one of six routes,
 * translucent meshes queued into DrawOrdSys. Now the renderer holds the course as a PIECE and does the rest per VIEW:
 *   - told once (gfx_world_begin, the first loop of a race where its stream is drawn): the placements whose models the DOL
 *     renderer draws from their rows (no model of the scene object skinned, stitched or rewritten: attrs & 0x1C), their
 *     scene objects' level-of-detail tables and the models and meshes they name, the LOD rules' constants and the region data
 *     (the track nodes' groups and checkpoints, the trigger volumes);
 *   - a placement not held (a skinned model: its own route fn_1_9D3E8 and the flares' ray query fn_1_15578) is drawn by the
 *     loop as before;
 *   - the loop keeps the per-viewer evaluation for every placement (course 41 needs it) and the shown test; a held placement
 *     then leaves the loop (rows app-sites.tsv "world-s2"), its world matrix made by the game's own math when its pose moved;
 *   - each view (gfx_world_view, after the loop): a FRAME of what changed, then a HELD view record: the camera, the frustum
 *     planes, the game's group mask and lap bits, the clocks, the DrawOrdSys table in force, the per-route STATE templates,
 *     the object slots, and where the held placements stand among the queued nodes (the allocator's place at their turn);
 *   - the sorted pass (fn_1_547F8's walk): a HELD sort point before each queued node and its end, so the renderer draws a
 *     held translucent mesh where the game's queue would have.
 * MATERIAL STATE (approach b): once a view, before the loop, a STATE record per route signature (the light hook, destination
 * alpha 128 / 255, depth write on / off) made by the game's own setters (fn_1_566EC, fn_1_5638C, fn_1_5631C, fn_1_56000,
 * fn_1_563E4) and read as the rows read it (gfx_fzr_geom.c state_take); the draw settings block is put back after. The
 * per-placement words (scroll matrices and switches, scene colour, scene alpha) are the renderer's, by the game's rules.
 * Game memory is never written but the DOL renderer's draw-side globals the setters write and the matrix scratch mtxA, both
 * the loop's own. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <time.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_inst.h"
#include "gfx.h"
#include "gfx_internal.h"
#include "gfx_fzr_world.h"
#include "ppc_mtx.h"

extern int gfx_fzr_rows_here(void);
extern uint64_t gfx_fzr_mesh_key(uint32_t guest);
extern uint32_t gfx_fzr_state_template(uint32_t *hooked);
extern uint32_t gfx_fzr_view_now(void);
extern int gfx_fzr_world_rec(uint8_t kind, const void *a, uint32_t na, int tail);
extern uint32_t gfx_given_file_at(uint32_t model);
extern void gfx_given_drawn(uint32_t model);
extern void sim_geom_tell_drawn(void);   /* sim_rules_geom.c (shopfix-1) */
extern uint32_t sim_rule_mine_flags(const void *record, uint32_t flags);
extern float sim_rule_mine_fade(const void *record, float own);
extern uint32_t sim_rule_mark_thing(uint32_t *thing);
extern uint32_t (*sim_object_slot)(uint32_t at, uint32_t part);
extern void (*sim_draw_mark)(uint32_t tag);
/* the game's draw settings' setters (objput.c, font.c), run as the loop runs them */
extern void fn_1_566EC(int en, int a);
extern void fn_1_5638C(uint32_t hook);
extern void fn_1_5631C(const uint32_t *colour);
extern void fn_1_56000(uint8_t a, uint8_t b, uint8_t c);
extern void fn_1_55FC4(float scale);
extern void fn_1_55FF0(float alpha);
extern void fn_1_563E4(void *settings);
extern float fn_1_A71AC(void);
extern void gfx_fzr_rows_flush(void);
extern void gfx_fzr_view_rect(float out[4]);
extern int app_start_test_view(float out[4]);

static int ok(uint32_t a, uint32_t n)
{
    return a + n >= a && ((a >= 0x80000000u && a + n <= 0x84000000u) || (a >= SIM_ARENA_LC && a + n <= SIM_ARENA_LC + SIM_ARENA_LC_SIZE));
}
static uint32_t g32(uint32_t a) { const uint8_t *p = SIM_PA(const uint8_t, a); return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t g16(uint32_t a) { const uint8_t *p = SIM_PA(const uint8_t, a); return (uint16_t)(p[0] << 8 | p[1]); }
static float gf(uint32_t a) { const uint32_t v = g32(a); float f; memcpy(&f, &v, 4); return f; }

#define ST SIM_DATA(0x2A7E0u)   /* BurnerState (fzgx_pool_init_fzgx_obj_burner_state.v, lbl_1_data_2A7E0) */
#define DOS_P 0x801A66CCu       /* DrawOrdSys's globals: +0x30 table, +0x34 count, +0x38 value_38, +0x3C clamp, +0x4C K, +0x8C planes,
                                   +0x1A0 the node allocator */
#define MTXA_P 0x801A6D00u      /* mtxA (mtxB at +0x30) */

/* a held placement, as last sent */
typedef struct {
    WPlace w;
    uint8_t pose[0x20];   /* R+0xC .. +0x2C as last posed */
    float world[12];      /* its world matrix as last posed */
    uint32_t m3c, S, t;   /* R+0x3C as last posed; the allocator's place at its turn this view; its scene object (R+8) */
    uint8_t posed, moved, sent;
} Held;
typedef struct {
    uint32_t id, base, first, n, mine, mineIx;   /* the loop's placements (guest), the mine's model at the telling (piece index) */
    uint32_t *ix;                         /* by loop index: held index + 1 */
    Held *h;
    uint32_t nh;
    uint32_t *meshAt, nMesh;              /* each piece mesh's guest address, and its header as last sent */
    uint8_t (*hdr)[16];
    uint32_t *modelOf;                    /* by held index: the scene object's models (packed list, offsets) */
    uint32_t *mOff, *mList;
    uint32_t *meshFirst, *meshN;          /* by piece model: its meshes */
    uint32_t nModel, *modelGuest, *modelAttrs;
    uint32_t reps[8], nReps;              /* a model of each file, for its watch */
    uint32_t again;                       /* a rebuild asked (a scene object or the mine's model moved) */
    int32_t v0;
    uint32_t tpl[16][4], nTpl;            /* this view's templates: version, hook, dst, z */
    uint32_t open;                        /* a held view written in this frame, its sorted pass not ended */
    uint32_t cur;                         /* the walk's bucket now */
    uint8_t *blob;                        /* the PIECE as told: told again now and then (a run the renderer had no room for is lost) */
    uint32_t blobN, placesAt, meshesAt, views;
    uint32_t toldNow;                     /* the piece told in this view's frame (gfx_world_begin) */
    uint32_t behind;                      /* the last view was a race behind's (gfx_background) */
    float v38;                            /* DrawOrdSys's value_38 at the loop's start (the loop sets it on its way) */
    WRegion region;                       /* (world-s3) the last held view's region inputs (the other views' start) */
    uint32_t viewed;                      /* (world-s3) a held view written since the last sorted pass's end */
} World;
static SIM_INST World W;
static uint32_t s_ids;   /* piece ids, all instances */
static uint32_t s_owners;   /* owners, all instances: a race's own (W's address is every race's: SIM_INST is copied in and out) */
static SIM_INST uint32_t s_owner;
static SIM_INST uint8_t *s_buf;
static SIM_INST uint32_t s_n, s_cap;

static void *take(uint32_t n)
{
    if (s_n + n > s_cap) {
        uint32_t c = s_cap ? s_cap * 2u : 65536u;
        while (c < s_n + n)
            c *= 2u;
        uint8_t *g = (uint8_t *)realloc(s_buf, c);
        if (!g)
            return NULL;
        s_buf = g, s_cap = c;
    }
    void *p = s_buf + s_n;
    memset(p, 0, n);
    s_n += n;
    return p;
}

static void world_free(World *w)
{
    free(w->ix), free(w->h), free(w->meshAt), free(w->hdr), free(w->mOff), free(w->mList), free(w->meshFirst), free(w->meshN);
    free(w->modelGuest), free(w->modelAttrs), free(w->blob);
    memset(w, 0, sizeof *w);
}
/* (world-s3) A RACE FREED: its piece goes with it. The race's own run is never put (gfx_geom_race_free gives it back), so its DROP is
 * kept here for the process and written by the next race whose view reaches the renderer (the shown one: gfx_world_view); a DROP not
 * written (no room in that run) stays kept for the next view. Races free on any thread (a view's runner, the game thread) */
enum { DEAD_MOST = 64 };
static uint32_t s_dead[DEAD_MOST], s_dead_n;
static int s_dead_lock;
static void dead_lock(void)
{
    while (__atomic_exchange_n(&s_dead_lock, 1, __ATOMIC_ACQUIRE))
        ;
}
static void dead_unlock(void) { __atomic_store_n(&s_dead_lock, 0, __ATOMIC_RELEASE); }
void gfx_world_race_free(void)
{
    if (W.id) {
        dead_lock();
        if (s_dead_n == DEAD_MOST)   /* (64 races freed and no view since: the oldest gives way; a piece of an owner told again
                                        replaces its last in the renderer all the same) */
            memmove(s_dead, s_dead + 1, 4u * (DEAD_MOST - 1u)), s_dead_n--;
        s_dead[s_dead_n++] = W.id;
        dead_unlock();
    }
    world_free(&W);
    free(s_buf), s_buf = NULL, s_n = s_cap = 0;
}
static void dead_tell(void)
{
    if (!__atomic_load_n(&s_dead_n, __ATOMIC_RELAXED))
        return;
    dead_lock();
    uint32_t k = 0;
    while (k < s_dead_n && gfx_fzr_world_rec(WR_DROP, &s_dead[k], 4, 0))
        k++;
    memmove(s_dead, s_dead + k, 4u * (s_dead_n - k)), s_dead_n -= k;
    dead_unlock();
    if (k)
        fprintf(stderr, "[gfx] (world-s3) %u freed race%s piece let go (DROP)\n", k, k == 1 ? "'s" : "s'");
}

/* ---- the piece ---------------------------------------------------------------------------------------------------- */
typedef struct { uint32_t *k, *v, n; } Map;   /* guest -> index + 1, open addressing */
static uint32_t map_get(Map *m, uint32_t k)
{
    for (uint32_t i = (k * 0x9E3779B1u) & (m->n - 1u);; i = (i + 1u) & (m->n - 1u))
        if (!m->k[i] || m->k[i] == k)
            return m->k[i] ? m->v[i] : 0u;
}
static void map_put(Map *m, uint32_t k, uint32_t v)
{
    for (uint32_t i = (k * 0x9E3779B1u) & (m->n - 1u);; i = (i + 1u) & (m->n - 1u))
        if (!m->k[i] || m->k[i] == k) {
            m->k[i] = k, m->v[i] = v;
            return;
        }
}
/* a model drawn from its rows (the DOL renderer's baked path) */
static uint32_t mine_model(void)
{
    const uint32_t a = g32(SIM_BSS(0x38460u) + 8u), c = ok(a, 12) ? g32(a + 8u) : 0u;
    return ok(c, 0x104) ? g32(c + 0x100u) : 0u;
}
static int baked(uint32_t model) { return ok(model, 0x40) && (g32(model + 4u) & 0x1Cu) == 0; }
/* a scene object's table's models all baked (null entries are none drawn) */
static int table_baked(uint32_t t)
{
    if (!ok(t, 12))
        return 0;
    const uint32_t count = g32(t + 4u), e = g32(t + 8u);
    if (count > 64u || (count && !ok(e, 16u * count)))
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t m = g32(e + 16u * i + 8u);
        if (m && !baked(m))
            return 0;
    }
    return 1;
}

typedef struct {
    uint8_t *b;   /* growing arrays, in host memory */
    uint32_t n, cap, size;
} Arr;
static void *arr_add(Arr *a)
{
    if (a->n == a->cap) {
        const uint32_t c = a->cap ? a->cap * 2u : 64u;
        uint8_t *g = (uint8_t *)realloc(a->b, (size_t)c * a->size);
        if (!g)
            return NULL;
        a->b = g, a->cap = c;
    }
    void *p = a->b + (size_t)a->n++ * a->size;
    memset(p, 0, a->size);
    return p;
}

typedef struct {
    Map models, tables;
    Arr tab, ent, mod, mesh, meshAt;
} Build;
static uint32_t add_model(Build *b, uint32_t m)
{
    const uint32_t have = map_get(&b->models, m);
    if (have)
        return have - 1u;
    WModel *o = (WModel *)arr_add(&b->mod);
    if (!o)
        return W_NONE;
    const uint32_t ix = b->mod.n - 1u;
    map_put(&b->models, m, ix + 1u);
    o->guest = m, o->attrs = g32(m + 4u);
    for (int k = 0; k < 3; k++)
        o->centre[k] = gf(m + 8u + 4u * k);
    o->radius = gf(m + 0x14u);
    o->countA = g16(m + 0x1Au), o->countB = g16(m + 0x1Cu);
    o->firstMesh = b->mesh.n;
    /* the meshes (geom.cpp's walk, fn_800789D8's sizes): a 0x60 header, the lists of bits 1 and 2 of +0x13, a 0x20 header and
     * two lists when + 0x13 & 12 */
    uint32_t at = m + g32(m + 0x20u);
    const uint32_t count = o->countA + o->countB;
    for (uint32_t i = 0; i < count && ok(at, 0x60); i++) {
        WMesh *me = (WMesh *)arr_add(&b->mesh);
        uint32_t *ma = (uint32_t *)arr_add(&b->meshAt);
        if (!me || !ma)
            break;
        const uint64_t key = gfx_fzr_mesh_key(at);
        me->keyLo = (uint32_t)key, me->keyHi = (uint32_t)(key >> 32);
        memcpy(me->hdr, SIM_PA(const uint8_t, at + 4u), 16);
        *ma = at;
        if (i == 0)
            o->w[0] = g32(at + 0xCu), o->w[1] = g32(at), o->w[2] = g32(at + 0x40u);
        const uint8_t which = *SIM_PA(const uint8_t, at + 0x13u);
        uint32_t next = at + 0x60u;
        if (which & 1u)
            next += g32(at + 0x28u);
        if (which & 2u)
            next += g32(at + 0x2Cu);
        if (which & 12u)
            next += 0x20u + g32(next + 8u) + g32(next + 12u);
        at = next;
    }
    o->nMesh = b->mesh.n - o->firstMesh;
    return ix;
}
/* a table (a scene object's, or the fx tables'): its entries' models told as models when `models` */
static uint32_t add_table(Build *b, uint32_t t, int models)
{
    const uint32_t have = map_get(&b->tables, t);
    if (have)
        return have - 1u;
    WTable *o = (WTable *)arr_add(&b->tab);
    if (!o)
        return W_NONE;
    const uint32_t ix = b->tab.n - 1u;
    map_put(&b->tables, t, ix + 1u);
    if (!ok(t, 12))
        return ix;
    o->flags = g32(t), o->count = g32(t + 4u), o->first = b->ent.n;
    const uint32_t e = g32(t + 8u);
    if (o->count > 64u || (o->count && !ok(e, 16u * o->count))) {
        o->count = 0;
        return ix;
    }
    for (uint32_t i = 0; i < o->count; i++) {
        WEntry *x = (WEntry *)arr_add(&b->ent);
        if (!x)
            break;
        const uint32_t m = g32(e + 16u * i + 8u);
        x->id = g32(e + 16u * i);
        x->time = gf(e + 16u * i + 12u);
        x->model = !m ? W_NONE : models ? add_model(b, m) : W_SOME;
        o = (WTable *)(b->tab.b + (size_t)ix * b->tab.size);   /* (the array may have moved) */
    }
    return ix;
}

/* the placement's state now: flags (the mine's rule on 0x40000000), groups, fade (the mine's), scroll */
static void place_now(uint32_t rec, WPlace *p)
{
    const void *host = SIM_PA(const void, rec);
    const uint32_t raw = g32(rec);
    p->flags = (raw & ~0x40000000u) | (sim_rule_mine_flags(host, raw) & 0x40000000u);
    p->groups = g32(rec + 4u);
    p->fade = sim_rule_mine_fade(host, gf(rec + 0x2Cu));
    const float sx = gf(rec + 0x20u), sy = gf(rec + 0x24u), sz = gf(rec + 0x28u);
    const float mxy = sx > sy ? sx : sy;
    p->maxScale = mxy > sz ? mxy : sz;   /* (BURNER_MAX(BURNER_MAX(x, y), z)) */
    p->smask = 0;
    memset(p->scroll, 0, sizeof p->scroll);
    const uint32_t s = g32(rec + 0x34u);
    if (s && ok(s, 16)) {
        for (uint32_t i = 0; i < 4; i++) {
            const uint32_t q = g32(s + 4u * i);
            if (q && ok(q, 8))
                p->scroll[2 * i] = gf(q), p->scroll[2 * i + 1] = gf(q + 4u), p->smask |= 1u << i;
        }
        if (raw & 0x1E000u)
            p->smask |= 0x10u;
    }
}

static uint32_t s_fx[4];
static double s_fade;
static uint32_t s_c4c;
static float s_s5c, s_t60;

/* the piece told: placements first..last of the loop's array at `base` */
static void piece_tell(uint32_t base, uint32_t n)
{
    World *w = &W;
    if (w->id) {
        const uint32_t id = w->id;
        gfx_fzr_world_rec(WR_DROP, &id, 4, 0);
    }
    world_free(w);
    Build b;
    memset(&b, 0, sizeof b);
    b.models.n = b.tables.n = 4096;
    b.models.k = (uint32_t *)calloc(4096, 4), b.models.v = (uint32_t *)calloc(4096, 4);
    b.tables.k = (uint32_t *)calloc(4096, 4), b.tables.v = (uint32_t *)calloc(4096, 4);
    b.tab.size = sizeof(WTable), b.ent.size = sizeof(WEntry), b.mod.size = sizeof(WModel), b.mesh.size = sizeof(WMesh), b.meshAt.size = 4;
    w->ix = (uint32_t *)calloc(n ? n : 1, 4);
    w->h = (Held *)calloc(n ? n : 1, sizeof(Held));
    w->mOff = (uint32_t *)calloc(n + 1u, 4);
    uint32_t *mlist = NULL, mlN = 0, mlCap = 0;
    if (!b.models.k || !b.models.v || !b.tables.k || !b.tables.v || !w->ix || !w->h || !w->mOff)
        goto out;
    for (int k = 0; k < 4; k++)
        add_table(&b, s_fx[k], 0);
    w->mine = mine_model();   /* (lbl_1_bss_38460[2] + 8 -> + 0x100) */
    const uint32_t mine = w->mine && baked(w->mine) ? add_model(&b, w->mine) : W_NONE;
    w->mineIx = mine;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t rec = base + 0x40u * i, t = g32(rec + 8u);
        if (!table_baked(t))
            continue;
        Held *h = &w->h[w->nh];
        place_now(rec, &h->w);
        if ((h->w.flags & 0x40000000u) && mine == W_NONE && w->mine)
            continue;   /* (a mine whose model is not baked: the loop draws it) */
        h->w.loop = i, h->w.rec = rec;
        h->w.table = add_table(&b, t, 1), h->t = t;
        w->ix[i] = ++w->nh;
        /* its models, for the hooks' places */
        const WTable *tb = (const WTable *)(b.tab.b + (size_t)h->w.table * b.tab.size);
        w->mOff[w->nh - 1u] = mlN;
        for (uint32_t e = 0; e < tb->count; e++) {
            const uint32_t m = ((const WEntry *)b.ent.b)[tb->first + e].model;
            if (m >= W_SOME)
                continue;
            if (mlN == mlCap) {
                mlCap = mlCap ? mlCap * 2u : 256u;
                uint32_t *g = (uint32_t *)realloc(mlist, 4u * mlCap);
                if (!g)
                    goto out;
                mlist = g;
            }
            mlist[mlN++] = m;
        }
    }
    w->mOff[w->nh] = mlN, w->mList = mlist, mlist = NULL;
    w->id = __atomic_add_fetch(&s_ids, 1u, __ATOMIC_RELAXED), w->base = base, w->n = n;
    if (!s_owner)
        s_owner = __atomic_add_fetch(&s_owners, 1u, __ATOMIC_RELAXED);
    /* the blob */
    s_n = 0;
    WPieceHead *hd = (WPieceHead *)take(sizeof *hd);
    if (!hd)
        goto out;
    hd->magic = W_MAGIC, hd->id = w->id, hd->owner = s_owner, hd->look = 0;
    hd->nPlace = w->nh, hd->nTable = b.tab.n, hd->nEntry = b.ent.n, hd->nModel = b.mod.n, hd->nMesh = b.mesh.n;
    hd->lod54 = gf(SIM_RODATA(0x3278u) + 0x54u), hd->lod70 = gf(SIM_RODATA(0x3278u) + 0x70u), hd->lod80 = gf(SIM_RODATA(0x3278u) + 0x80u);
    hd->lodAC = gf(SIM_RODATA(0x3278u) + 0xACu), hd->lodB0 = gf(SIM_RODATA(0x3278u) + 0xB0u), hd->data4 = gf(SIM_DATA(4u));
    hd->far = gf(SIM_RODATA(0x4260u)), hd->volScale = gf(SIM_RODATA(0x708u)), hd->scrollF = s_s5c, hd->v38Track = s_t60;
    memcpy(hd->fadeBase, &s_fade, 8);
    hd->colDefault = s_c4c;
    for (int k = 0; k < 4; k++)
        hd->fx[k] = (uint32_t)k;
    hd->mineModel = mine;
    /* the region: the track nodes (lbl_1_bss_3BE0 +0x08 count, +0x0C 12-byte entries: checkpoints' count and array, the part with
     * its group bits at +0x38) and the trigger volumes (+0x94 count, +0x98 0x24-byte entries: fn_1_1FC98) */
    const uint32_t H = g32(SIM_BSS(0x3BE0u));
    uint32_t nNode = 0, nVol = 0, nodes = 0, vols = 0;
    if (ok(H, 0x9C)) {
        nNode = g32(H + 8u), nodes = g32(H + 0xCu);
        if (nNode > 4096u || !ok(nodes, 12u * nNode))
            nNode = 0;
        nVol = g32(H + 0x94u), vols = g32(H + 0x98u);
        if (nVol > 4096u || !ok(vols, 0x24u * nVol))
            nVol = 0;
    }
    const uint32_t places = s_n;
    for (uint32_t k = 0; k < w->nh; k++) {
        WPlace *p = (WPlace *)take(sizeof(WPlace));
        if (!p)
            goto out;
        *p = w->h[k].w;
        w->h[k].sent = 1;
    }
    (void)places;
    void *t = take(b.tab.n * sizeof(WTable));
    if (b.tab.n && t)
        memcpy(t, b.tab.b, b.tab.n * sizeof(WTable));
    t = take(b.ent.n * sizeof(WEntry));
    if (b.ent.n && t)
        memcpy(t, b.ent.b, b.ent.n * sizeof(WEntry));
    t = take(b.mod.n * sizeof(WModel));
    if (b.mod.n && t)
        memcpy(t, b.mod.b, b.mod.n * sizeof(WModel));
    t = take(b.mesh.n * sizeof(WMesh));
    if (b.mesh.n && t)
        memcpy(t, b.mesh.b, b.mesh.n * sizeof(WMesh));
    /* (world-s3) each volume's frame made as fn_1_1FC98 makes it: mtxA = its place, then the game's rotations z, y, x (their sines
     * the game's table: a sine of the C library's differs, and a place by a volume's edge was tested otherwise); mtxA put back */
    const uint32_t ma = g32(MTXA_P);
    uint8_t keep[48];
    if (nVol && ok(ma, 48))
        memcpy(keep, SIM_PA(const uint8_t, ma), 48);
    else
        nVol = 0;
    int roomless = 0;
    for (uint32_t k = 0; k < nVol && !roomless; k++) {
        WVol *v = (WVol *)take(sizeof(WVol));
        if (!v) {
            roomless = 1;
            break;
        }
        const uint32_t a = vols + 0x24u * k;
        ppc_mtx_lbl_8006D7DC(SIM_PA(const float, a));
        const int32_t rz = (int16_t)g16(a + 0x10u), ry = (int16_t)g16(a + 0xEu), rx = (int16_t)g16(a + 0xCu);
        if (rz)
            ppc_mtx_mathutil_mtxA_rotate_z(rz);
        if (ry)
            ppc_mtx_mathutil_mtxA_rotate_y(ry);
        if (rx)
            ppc_mtx_mathutil_mtxA_rotate_x(rx);
        for (int j = 0; j < 12; j++)
            v->m[j] = gf(ma + 4u * j);
        for (int j = 0; j < 3; j++)
            v->half[j] = gf(a + 0x14u + 4u * j);
        v->flags = g32(a + 0x20u);
    }
    if (nVol)
        memcpy(SIM_PA(uint8_t, ma), keep, 48);
    if (roomless)
        goto out;
    for (uint32_t k = 0; k < nNode; k++) {
        uint32_t *g = (uint32_t *)take(4);
        if (!g)
            goto out;
        const uint32_t part = g32(nodes + 12u * k + 8u);
        *g = ok(part, 0x3C) ? g32(part + 0x38u) : 0u;
    }
    hd = (WPieceHead *)s_buf;
    hd->nVol = nVol, hd->nNode = nNode;
    const int put = gfx_fzr_world_rec(WR_PIECE, s_buf, s_n, 0);
    w->toldNow = 1;
    fprintf(stderr, "[gfx] (world-s2) a piece told: id %u, %u placements of the loop's %u held (%u models, %u meshes, %u volumes, "
            "%u track nodes), %u bytes%s\n", w->id, w->nh, n, b.mod.n, b.mesh.n, nVol, nNode, s_n,
            put ? "" : ": NOT WRITTEN (no room in the run)");
    if ((w->blob = (uint8_t *)malloc(s_n)) != NULL)
        memcpy(w->blob, s_buf, s_n), w->blobN = s_n;
    w->placesAt = sizeof(WPieceHead);
    w->meshesAt = w->placesAt + w->nh * (uint32_t)sizeof(WPlace) + b.tab.n * (uint32_t)sizeof(WTable) + b.ent.n * (uint32_t)sizeof(WEntry) +
                  b.mod.n * (uint32_t)sizeof(WModel);
    /* the meshes' headers, as told; each model's meshes; a model of each file */
    w->nMesh = b.mesh.n, w->meshAt = (uint32_t *)b.meshAt.b, b.meshAt.b = NULL;
    w->hdr = (uint8_t (*)[16])malloc(16u * (b.mesh.n ? b.mesh.n : 1u));
    if (w->hdr)
        for (uint32_t k = 0; k < b.mesh.n; k++)
            memcpy(w->hdr[k], ((const WMesh *)b.mesh.b)[k].hdr, 16);
    w->nModel = b.mod.n;
    w->meshFirst = (uint32_t *)malloc(4u * (b.mod.n + 1u)), w->meshN = (uint32_t *)malloc(4u * (b.mod.n + 1u));
    w->modelGuest = (uint32_t *)malloc(4u * (b.mod.n + 1u)), w->modelAttrs = (uint32_t *)malloc(4u * (b.mod.n + 1u));
    if (w->meshFirst && w->meshN && w->modelGuest && w->modelAttrs)
        for (uint32_t k = 0; k < b.mod.n; k++) {
            const WModel *m = (const WModel *)b.mod.b + k;
            w->meshFirst[k] = m->firstMesh, w->meshN[k] = m->nMesh, w->modelGuest[k] = m->guest, w->modelAttrs[k] = m->attrs;
            const uint32_t f = gfx_given_file_at(m->guest), rep = f ? f : m->guest;
            uint32_t j = 0;
            while (j < w->nReps && w->reps[2 * j] != rep)
                j++;
            if (j == w->nReps && w->nReps < 4)
                w->reps[2 * w->nReps] = rep, w->reps[2 * w->nReps + 1] = m->guest, w->nReps++;
        }
out:
    free(b.models.k), free(b.models.v), free(b.tables.k), free(b.tables.v);
    free(b.tab.b), free(b.ent.b), free(b.mod.b), free(b.mesh.b), free(b.meshAt.b), free(mlist);
}

/* ---- the loop's rows ---------------------------------------------------------------------------------------------- */
static SIM_INST uint32_t s_on_view;   /* the loop running now is a held one */

/* fn_1_9BBE4's start (its main call): the piece told when it is new or moved, then this view's STATE templates */
void gfx_world_begin(void *arg0, uint32_t first, uint32_t last, int32_t v0, const void *fx0, const void *fx1, const void *fx2,
                     const void *fx3, double fadeBase, uint32_t c4c, float s5c, float t60)
{
    s_on_view = 0;
    if (!gfx_fzr_rows_here() || first != 0 || last >= 0x10000u)
        return;
    s_fx[0] = SIM_A(fx0), s_fx[1] = SIM_A(fx1), s_fx[2] = SIM_A(fx2), s_fx[3] = SIM_A(fx3);
    s_fade = fadeBase, s_c4c = c4c, s_s5c = s5c, s_t60 = t60;
    const uint32_t base = SIM_A(arg0), n = last + 1u;
    World *w = &W;
    if (!w->id || w->base != base || w->n != n || w->again)
        piece_tell(base, n);
    if (!w->id)
        return;
    w->v0 = v0;
    {
        const uint32_t dos = g32(DOS_P);
        w->v38 = ok(dos, 0x1A4) ? gf(dos + 0x38u) : 0.f;
    }
    s_on_view = 1;
    /* THE TEMPLATES (approach b): the route signatures the held placements use, by the game's setters as the loop sets them */
    uint32_t lights[3];
    for (int k = 0; k < 3; k++)
        lights[k] = g32(ST + 0x2Cu + 4u * k);
    uint32_t hooks[4] = {0}, nh = 1, dst128 = 0, zoff = 0;
    for (uint32_t k = 0; k < w->nh; k++) {
        const uint32_t f = w->h[k].w.flags;
        uint32_t hk = 0;
        for (int j = 0; j < 3; j++)
            if (lights[j] && (f >> (25 + j) & 1u))
                hk = lights[j];
        uint32_t j = 0;
        while (j < nh && hooks[j] != hk)
            j++;
        if (j == nh && nh < 4)
            hooks[nh++] = hk;
        if (!(f & 0x400000u) && (f & 0x80010u))
            dst128 = 1;
        if (f & 0x800u || f & 0x400000u)
            zoff = 1;
    }
    uint8_t keep[0x28];
    const uint32_t S = SIM_BSS(0x6C7A4u);
    memcpy(keep, SIM_PA(const uint8_t, S), sizeof keep);
    w->nTpl = 0;
    const uint32_t one = 0x3F800000u;
    float f1;
    memcpy(&f1, &one, 4);
    for (uint32_t j = 0; j < nh; j++)
        for (uint32_t d = 0; d <= dst128; d++)
            for (uint32_t z = 0; z <= zoff; z++) {
                if (w->nTpl >= 16)
                    break;
                fn_1_566EC(1, d ? 128 : 255);
                fn_1_5638C(hooks[j]);
                uint32_t c;
                sim_st32(&c, c4c);
                fn_1_5631C(&c);
                fn_1_56000(1, 3, z ? 0 : 1);
                fn_1_55FC4(f1);
                fn_1_55FF0(f1);
                fn_1_563E4(SIM_PA(void, S));
                uint32_t hooked = 0;
                const uint32_t v = gfx_fzr_state_template(&hooked);
                uint32_t *t = w->tpl[w->nTpl++];
                t[0] = v, t[1] = hooks[j], t[2] = d ? 128u : 255u, t[3] = z;
            }
    /* the settings block put back, and what the setters told from it */
    memcpy(SIM_PA(uint8_t, S), keep, sizeof keep);
    fn_1_5638C(g32(S + 0x20u));
    fn_1_5631C(SIM_PA(const uint32_t, S + 4u));
    fn_1_566EC(keep[0x10], keep[0x11]);
}

/* in the loop, a placement past its shown test: held (it leaves the loop); its turn's place among the queued nodes kept */
int gfx_world_held(uint32_t i, const void *rec)
{
    (void)rec;
    if (!s_on_view || i >= W.n || !W.ix[i])
        return 0;
    Held *h = &W.h[W.ix[i] - 1u];
    const uint32_t dos = g32(DOS_P);
    h->S = ok(dos, 0x1A4) ? g32(dos + 0x1A0u) : 0u;
    return 1;
}
/* its pose moved (or was never made): 1 when the game's math is to make its world matrix now (gfx_world_pose); a matrix of its
 * own (R+0x3C) is taken here */
int gfx_world_pose_due(uint32_t i, const void *rec)
{
    Held *h = &W.h[W.ix[i] - 1u];
    const uint32_t r = SIM_A(rec), m3c = g32(r + 0x3Cu);
    if (m3c) {
        if (!ok(m3c, 48))
            return 0;
        float m[12];
        for (int k = 0; k < 12; k++)
            m[k] = gf(m3c + 4u * k);
        if (!h->posed || h->m3c != m3c || memcmp(m, h->world, 48) != 0)
            memcpy(h->world, m, 48), h->m3c = m3c, h->posed = 1;
        return 0;
    }
    if (h->posed && !h->m3c && memcmp(h->pose, SIM_PA(const uint8_t, r + 0xCu), 0x20) == 0)
        return 0;
    memcpy(h->pose, SIM_PA(const uint8_t, r + 0xCu), 0x20), h->m3c = 0;
    return 1;
}
void gfx_world_pose(uint32_t i)
{
    Held *h = &W.h[W.ix[i] - 1u];
    const uint32_t a = g32(MTXA_P);
    if (!ok(a, 48))
        return;
    for (int k = 0; k < 12; k++)
        h->world[k] = gf(a + 4u * k);
    h->posed = 1;
}

/* ---- the view ----------------------------------------------------------------------------------------------------- */
/* (world-s3) THE REGION's inputs, where fn_1_9C724 uses them (gfx.h gfx_world_region_seen; its site at its end, app-sites.tsv):
 * its last call's (the mask the course loop reads is that call's), and the groups the native program adds after it (menu.c).
 * Read here instead (the machine's place and progress at the held view, the branch chosen again), the trigger volumes found
 * differed from the game's in 1.6-1.9% of views (courses 1 and 3): the place it had tested was not the place read here.
 * Presentation only: copied, nothing written back */
static SIM_INST WRegion s_seen = {-1, {0, 0, 0}, WRM_ALL, 0};
void gfx_world_region_seen(const void *pos, uint32_t group, uint32_t stored, uint32_t mask)
{
    s_seen.index = -1, s_seen.group = group | stored;
    s_seen.mode = mask == 0x80000000u && !(group | stored) ? WRM_ALL : WRM_AT;
    for (int k = 0; k < 3; k++)
        s_seen.pos[k] = sim_ldf((const uint8_t *)pos + 4 * k);
}
void gfx_world_region_more(uint32_t groups)
{
    s_seen.group |= groups;
    if (groups)
        s_seen.mode = WRM_AT;
}

/* fn_1_9CC6C, after the loop: the FRAME, then the held view */
void gfx_world_view(uint32_t venue, uint32_t course)
{
    if (!s_on_view)
        return;
    s_on_view = 0;
    World *w = &W;
    if (!gfx_background)
        dead_tell();   /* (world-s3: freed races' pieces let go, by the race whose view reaches the renderer) */
    /* the piece told again now and then, as it stands (a run the renderer had no room for is lost: its records with it), and at
     * a race's first view in front after views behind (a course switch's coming race: what it told behind did not reach the
     * renderer, its frames there go to a layer or nowhere) */
    const uint32_t behind = gfx_background != 0;
    const int front = w->behind && !behind;
    w->behind = behind;
    if ((++w->views == 30u || w->views % 600u == 0u || front) && !w->toldNow) {
        if (w->blob) {
            for (uint32_t k = 0; k < w->nh; k++)
                memcpy(w->blob + w->placesAt + k * sizeof(WPlace), &w->h[k].w, sizeof(WPlace));
            for (uint32_t k = 0; k < w->nMesh && w->hdr; k++)
                memcpy(w->blob + w->meshesAt + k * sizeof(WMesh) + 8u, w->hdr[k], 16);
            gfx_fzr_world_rec(WR_PIECE, w->blob, w->blobN, 0);
        }
    }
    w->toldNow = 0;
    /* FRAME: the placements and mesh headers that changed */
    s_n = 0;
    WFrameHead *fh = (WFrameHead *)take(sizeof *fh);
    if (!fh)
        return;
    uint32_t np = 0, nm = 0;
    const uint32_t mineNow = mine_model();
    for (uint32_t k = 0; k < w->nh; k++) {
        Held *h = &w->h[k];
        WPlace now = h->w;
        place_now(h->w.rec, &now);
        memcpy(now.world, h->world, 48), now.posed = h->posed;
        if (g32(h->w.rec + 8u) != h->t || ((now.flags & 0x40000000u) && mineNow != w->mine))
            w->again = 1;   /* (its scene object moved, or the mine's model: told again at the next view) */
        if (memcmp(&now, &h->w, sizeof now) != 0 || !h->sent || (k & 63u) == (w->views & 63u)) {   /* (and a 64th again each view) */
            if (h->w.posed && memcmp(now.world, h->w.world, 48) != 0)
                h->moved = 1;   /* (its pose moved after its first: a thing that moves, for the object slots) */
            h->w = now, h->sent = 1;
            uint32_t *ix = (uint32_t *)take(4u + sizeof(WPlace));
            if (!ix)
                return;
            ix[0] = k;
            memcpy(ix + 1, &now, sizeof now);
            np++;
        }
    }
    for (uint32_t k = 0; k < w->nMesh && w->hdr; k++) {
        const uint8_t *now = SIM_PA(const uint8_t, w->meshAt[k] + 4u);
        if (memcmp(now, w->hdr[k], 16) != 0 || (k & 63u) == (w->views & 63u)) {
            memcpy(w->hdr[k], now, 16);
            uint32_t *ix = (uint32_t *)take(20);
            if (!ix)
                return;
            ix[0] = k;
            memcpy(ix + 1, now, 16);
            nm++;
        }
    }
    fh = (WFrameHead *)s_buf;
    fh->id = w->id, fh->nPlace = np, fh->nMesh = nm;
    if (np || nm)
        gfx_fzr_world_rec(WR_FRAME, s_buf, s_n, 0);
    /* the files' watch (the DOL renderer's entries named every model they drew); (shopfix-1) its files told first, as a model entry's */
    sim_geom_tell_drawn();
    for (uint32_t k = 0; k < w->nReps; k++)
        gfx_given_drawn(w->reps[2 * k + 1]);
    /* THE HELD VIEW */
    const uint32_t vv = gfx_fzr_view_now();
    s_n = 0;
    WHeldView *v = (WHeldView *)take(sizeof *v);
    if (!v)
        return;
    v->sub = WH_VIEW, v->id = w->id, v->viewVer = vv, v->nTpl = w->nTpl;
    v->mask = g32(ST + 0x50u), v->lap = g32(ST + 0x48u), v->rev = g32(ST + 0x54u), v->views = g32(ST + 0x88u), v->v0 = (uint32_t)w->v0;
    v->bob = g32(ST + 0x44u), v->clock = gf(ST + 0x1Cu), v->underwater = g32(ST + 0x58u), v->off = g32(ST + 0x64u);
    for (int k = 0; k < 3; k++)
        v->lights[k] = g32(ST + 0x2Cu + 4u * k);
    v->colour = g32(ST + 2u);
    const uint32_t dos = g32(DOS_P);
    if (ok(dos, 0x1A4)) {
        v->inBase = g32(dos + 0x30u), v->inCount = g32(dos + 0x34u), v->fullBase = g32(ST + 0x68u);
        v->v38 = w->v38, v->clamp = gf(dos + 0x3Cu), v->K = gf(dos + 0x4Cu);
        for (int k = 0; k < 12; k++)
            v->planes[k] = gf(dos + 0x8Cu + 4u * k);
    }
    const uint32_t ma = g32(MTXA_P);
    if (ok(ma, 0x60))
        for (int k = 0; k < 12; k++)
            v->mtxB[k] = gf(ma + 0x30u + 4u * k);
    v->tan = fn_1_A71AC();
    uint32_t thing = 0;
    v->mark = sim_rule_mark_thing(&thing);
    v->rowFlags = (g32(0x801A6D94u) ? 2u : 0u) | (g32(0x801A6D90u) ? 4u : 0u);
    v->venue = venue, v->course = course;
    {   /* the followed machine's place (fn_1_9C724's slot copy), for the region check */
        const uint32_t slot = g32(ST + 0x60u);
        if (slot < 4u) {
            for (int k = 0; k < 3; k++)
                v->machine[k] = gf(SIM_BSS(0x6EA10u) + 12u * slot + 4u * k);
            v->hasMachine = g32(ST + 0x5Cu) < 0x80u;
        }
    }
    v->region = s_seen;
    w->region = v->region;
    for (uint32_t k = 0; k < w->nTpl; k++) {
        uint32_t *t = (uint32_t *)take(16);
        if (!t)
            return;
        memcpy(t, w->tpl[k], 16);
    }
    /* the object slots: a held placement that has moved, shown in this view (the main view's tests) */
    uint32_t nSlot = 0;
    if (sim_draw_mark && sim_object_slot)
        for (uint32_t k = 0; k < w->nh; k++) {
            const Held *h = &w->h[k];
            const uint32_t f = h->w.flags;
            if (!h->moved || !(f & 0x800000u) || !(h->w.groups & v->mask) || ((f & 0xE0u) && !(f & v->lap)) || (f & 0x80000000u))
                continue;
            const uint32_t slot = sim_object_slot(h->w.rec, 2u);
            if (!slot)
                continue;
            uint32_t *t = (uint32_t *)take(8);
            if (!t)
                return;
            t[0] = k, t[1] = slot, nSlot++;
        }
    /* where the held placements stood among the queued nodes: runs of the allocator's place */
    uint32_t nS = 0, last = UINT32_MAX;
    for (uint32_t k = 0; k < w->nh; k++)
        if (w->h[k].S != last) {
            uint32_t *t = (uint32_t *)take(8);
            if (!t)
                return;
            t[0] = k, t[1] = last = w->h[k].S, nS++;
        }
    /* the hooks' places: each hooked template's meshes (the stream thread makes their sampler pages) */
    uint32_t nHook = 0;
    for (uint32_t j = 0; j < w->nTpl; j++) {
        if (!w->tpl[j][1] || w->tpl[j][2] != 255u || w->tpl[j][3] != 0u)
            continue;
        for (uint32_t k = 0; k < w->nh; k++) {
            const uint32_t f = w->h[k].w.flags;
            uint32_t hk = 0;
            for (int i = 0; i < 3; i++)
                if (v->lights[i] && (f >> (25 + i) & 1u))
                    hk = v->lights[i];
            if (hk != w->tpl[j][1])
                continue;
            for (uint32_t e = w->mOff[k]; e < w->mOff[k + 1u]; e++) {
                const uint32_t m = w->mList[e];
                for (uint32_t s = 0; s < w->meshN[m]; s++) {
                    const uint32_t at = w->meshAt[w->meshFirst[m] + s];
                    const uint64_t key = gfx_fzr_mesh_key(at);
                    uint32_t *t = (uint32_t *)take(20);
                    if (!t)
                        return;
                    t[0] = j, t[1] = (uint32_t)key, t[2] = (uint32_t)(key >> 32);
                    t[3] = g32(w->meshAt[w->meshFirst[m]] + 0xCu), t[4] = (w->modelAttrs[m] & 1u) ? 8u : 0u;
                    nHook++;
                }
            }
        }
    }
    v = (WHeldView *)s_buf;
    v->nSlot = nSlot, v->nS = nS, v->nHook = nHook;
    if (gfx_fzr_world_rec(WR_HELD, s_buf, s_n, 1))
        w->open = 1, w->cur = 0;
}

/* fn_1_547F8's walk: a queued node (an entry of the table: the bucket now) */
void gfx_world_walk(const void *node)
{
    if (!W.open)
        return;
    const uint32_t g = SIM_A(node), dos = g32(DOS_P);
    if (!ok(dos, 0x40))
        return;
    const uint32_t base = g32(dos + 0x30u), count = g32(dos + 0x34u);
    if (g >= base && g < base + 8u * count) {   /* (a bucket: its index in the whole table, as the held view's buckets are) */
        const uint32_t full = g32(ST + 0x68u);
        W.cur = g >= full ? (g - full) / 8u : 0u;
        return;
    }
    const WHeldSort s = {WH_SORT, W.cur, g};
    gfx_fzr_world_rec(WR_HELD, &s, sizeof s, 0);
}
/* (world-s3) THE OTHER VIEWS of this frame (gfx.h gfx_world_more): set by a host each frame, presentation only, copied */
enum { MORE_MOST = 4 };
static SIM_INST gfx_world_more_view s_more[MORE_MOST];
static SIM_INST uint32_t s_more_n;
void gfx_world_more(const gfx_world_more_view *v, uint32_t n)
{
    s_more_n = n < MORE_MOST ? n : MORE_MOST;
    if (s_more_n)
        memcpy(s_more, v, s_more_n * sizeof *v);
}
/* APP_TEST_VIEW (a test's: entry_cpu.h app_start_test_view): one more view, a rectangle at x, y (shares of the picture's width and
 * height from its top left), w its width's share (its height the same share: the picture's own shape and lens), the camera turned
 * `deg` degrees about the up axis through the followed machine (0: the game's own camera). Its region the main view's inputs */
static void test_view(void)
{
    float t[4];
    if (!app_start_test_view(t) || s_more_n >= MORE_MOST)
        return;
    gfx_world_more_view *m = &s_more[s_more_n++];
    memset(m, 0, sizeof *m);
    float vp[4];
    gfx_fzr_view_rect(vp);
    m->flags = WM_RECT, m->view = 1;
    m->rect[0] = vp[0] + t[0] * vp[2], m->rect[1] = vp[1] + t[1] * vp[3], m->rect[2] = t[2] * vp[2], m->rect[3] = t[2] * vp[3];
    m->lod = t[2] > 0.01f ? 1.f / t[2] : 100.f;
    const float a = t[3] * 3.14159265f / 180.f, c = cosf(a), s = sinf(a);
    const float *p = W.region.pos;
    const float R[9] = {c, 0, s, 0, 1, 0, -s, 0, c};
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++)
            m->move[4 * r + k] = R[3 * r + k];
        m->move[4 * r + 3] = p[r] - (R[3 * r] * p[0] + R[3 * r + 1] * p[1] + R[3 * r + 2] * p[2]);
    }
    _Static_assert(sizeof m->region == sizeof W.region, "gfx.h gfx_world_more_view.region is a WRegion");
    memcpy(&m->region, &W.region, sizeof W.region);
}

/* the test view once a frame, at the frame's first need of the other views (the machines' level of detail, gfx_machines_lod, comes
 * before the course and its sorted pass); the walk's end, which writes the frame's views and lets them go, lets it be set again.
 * (A guard on the frame marks (gfx_pk_frame_marks) never set it: they do not move in every start) */
static SIM_INST int s_test_set;
static void more_frame(void)
{
    if (s_test_set)
        return;
    s_test_set = 1;
    test_view();
    static int s_said;
    if (!s_said && s_more_n) {
        s_said = 1;
        fprintf(stderr, "gfx: (world-s4) other views of the held course this frame: %u (the test view %s)\n", s_more_n,
                app_start_test_view((float[4]){0}) ? "on" : "off");
    }
}

/* ==== (world-s4) THE MACHINES FOR ANY VIEW (fzgx-docs research/renderer-held-course.md stage 3; agent_docs/world-s4/NOTES.md) ====
 * The game draws a machine in CarDisp fn_1_84860 at the level of detail SetAllCarLOD fn_1_8DD54 chose for ITS camera (car +0x3BA: 5 =
 * off its screen, not drawn), tests that detail's sphere against its view (fn_1_54E34) and draws: the pilot, the custom parts, the
 * flash, the body and its parts posed by the machine's own part callbacks (which read +0x3BA: fn_1_87610 and the pilot fn_1_A77DC
 * switch on it). So a machine's pose depends on the detail, and only the game can pose it. Here, per frame:
 *   - each other view of the frame (gfx_world_more, the test view) gets ITS detail of every machine from the game's own rule run under
 *     its camera (gfx_machines_lod: mtxB = the game's camera times the view's move, the rule's words (+0x3BA of every machine, its
 *     memory .bss 0x6D980 / 0x6D9A0 kept per view here, .data 0x1FFE0, the matrix scratch) put back after), and its view test of that
 *     detail's sphere (gfx_machine_need);
 *   - CarDisp no longer stops at the game's view: it poses each machine once for every distinct detail a view sees it at (the game's
 *     own drawing at that detail, +0x3BA set to it as the rule left it for that view, the game's own value last), and the rows of a pose
 *     another view needs are bracketed (WH_POSE .. WH_POSE_END): the renderer keeps them and draws them in every view that names them
 *     (WH_MORE's list) through that view's camera; a pose only another view needs is not drawn in the game's view.
 * With no other view nothing is written and CarDisp draws exactly as before (the rows the same, in the same place of the stream).
 * Presentation only: every word of the game the rule or the pose writes is put back or written as the game's own rule leaves it */
extern int32_t fn_1_54E34(void *centre, float radius);
extern int32_t fn_1_58C4(void);
extern void ppc_mtx_lbl_8006DFE8(const float *m);
#define CARS SIM_BSS(0x6D820u)   /* SetAllCarLOD's manager: +0x1C the machines (0x440 bytes each), +0x2A their count, +0x218 the costs' count */
enum { CAR_SIZE = 0x440u, MACH_MOST = 32 };
typedef struct {
    float move[12], inv[12];           /* the view's move (the view sees move x the world) and its inverse (the eye's own move) */
    uint8_t lod[MACH_MOST], seen[MACH_MOST];
    uint8_t h980[32], h9A0[32];        /* this view's memory of the rule (fn_1_83D28's words, per machine) */
    uint32_t view, made;
} MView;
static SIM_INST MView s_mv[MORE_MOST];
static SIM_INST uint32_t s_mv_n, s_mv_cars;   /* (set by the rule, let go at the walk's end) */
static SIM_INST int32_t s_mv_cur = -1;
unsigned long long gfx_machines_counts[7];   /* (views evaluated, poses kept, of them only for other views, machines named to other views,
                                                game's view poses, frames with other views, wrecks another view saw and does not show) */
/* the game thread's cost of the other views' machines (a measure: the counter read only under GFX_ROW_TSC=1, gfx_pk_timed): the rule run
 * again, the view tests, the poses only another view needs (the game's drawing of them, from their pose to the next) */
static unsigned long long s_tk_lod, s_tk_need, s_tk_pose, s_tk_pose0, s_tk_at0;
static struct timespec s_tk_wall0;
static void mx3_mul(const float a[12], const float b[12], float o[12])
{
    float t[12];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            t[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.f);
    memcpy(o, t, sizeof t);
}
static void mx3_inv_rigid(const float a[12], float o[12])
{
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            o[4 * r + c] = a[4 * c + r];
    for (int r = 0; r < 3; r++)
        o[4 * r + 3] = -(o[4 * r] * a[3] + o[4 * r + 1] * a[7] + o[4 * r + 2] * a[11]);
}
static void put_mtx(uint32_t a, const float m[12])
{
    for (int k = 0; k < 12; k++)
        sim_stf(SIM_PA(void, a + 4u * k), m[k]);
}
static int mv_active(void)
{
    return s_mv_n && *SIM_PA(const uint8_t, CARS + 0x218u) == 0;
}
/* the sphere of machine `car`'s detail `L` (CarDisp's target: the alternative set's when flags 0x4000000); 0 none */
static uint32_t target_of(uint32_t car, uint32_t L)
{
    if (L >= 5u)
        return 0;
    uint32_t tp;
    if (g32(car + 0x390u) & 0x4000000u) {
        const uint32_t alt = g32(car + 0x3A0u), sl = ok(alt, 0x360) ? g32(alt + 0x344u + 4u * L) : 0u;
        tp = ok(sl, 12) ? g32(sl + 8u) : 0u;
    } else {
        tp = g32(car + 0x330u + 12u * L + 4u);
    }
    const uint32_t t = ok(tp, 4) ? g32(tp) : 0u;
    return ok(t, 0x18) ? t : 0u;
}
/* SetAllCarLOD's end (its row, app-sites.tsv "world-s4"): `rule` is its body, run again for each other view under that view's camera */
void gfx_machines_lod(void (*rule)(void))
{
    s_mv_n = 0;
    if (!gfx_fzr_rows_here() || gfx_background || fn_1_58C4() != 1)
        return;
    more_frame();
    if (!s_more_n)
        return;
    const unsigned long long tk0 = gfx_pk_t0();
    if (tk0 && !s_tk_at0)   /* (the counter's rate: from here to each line, against the wall clock) */
        s_tk_at0 = tk0, timespec_get(&s_tk_wall0, TIME_UTC);
    const uint32_t cars = g32(CARS + 0x1Cu), n0 = *SIM_PA(const uint8_t, CARS + 0x2Au), n = n0 < MACH_MOST ? n0 : MACH_MOST;
    const uint32_t ma = g32(MTXA_P), h980 = SIM_BSS(0x6D980u), h9A0 = SIM_BSS(0x6D9A0u), w1FFE0 = SIM_DATA(0x1FFE0u);
    if (!n || !ok(cars, CAR_SIZE * n) || !ok(ma, 0x60))
        return;
    uint8_t keepM[0x60], keep980[32], keep9A0[32], keepW[4], slot[MACH_MOST][2];
    memcpy(keepM, SIM_PA(const uint8_t, ma), sizeof keepM);
    memcpy(keep980, SIM_PA(const uint8_t, h980), 32), memcpy(keep9A0, SIM_PA(const uint8_t, h9A0), 32);
    memcpy(keepW, SIM_PA(const uint8_t, w1FFE0), 4);
    for (uint32_t i = 0; i < n; i++)
        memcpy(slot[i], SIM_PA(const uint8_t, cars + CAR_SIZE * i + 0x3BAu), 2);
    float B[12];
    for (int k = 0; k < 12; k++)
        B[k] = gf(ma + 0x30u + 4u * k);
    for (uint32_t k = 0; k < s_more_n; k++) {
        MView *v = &s_mv[k];
        if (!v->made || v->view != s_more[k].view)   /* (a view new to the race: its memory starts as the game's view's) */
            memcpy(v->h980, keep980, 32), memcpy(v->h9A0, keep9A0, 32), v->view = s_more[k].view, v->made = 1;
        memcpy(v->move, s_more[k].move, 48);
        mx3_inv_rigid(v->move, v->inv);
        float Bk[12];
        mx3_mul(B, v->move, Bk);
        put_mtx(ma + 0x30u, Bk);
        memcpy(SIM_PA(uint8_t, h980), v->h980, 32), memcpy(SIM_PA(uint8_t, h9A0), v->h9A0, 32);
        s_mv_cur = (int32_t)k;
        rule();
        s_mv_cur = -1;
        for (uint32_t i = 0; i < n; i++) {
            const int16_t L = (int16_t)g16(cars + CAR_SIZE * i + 0x3BAu);
            v->lod[i] = L >= 0 && L < 5 ? (uint8_t)L : 5u;
            v->seen[i] = 0;
            memcpy(SIM_PA(uint8_t, cars + CAR_SIZE * i + 0x3BAu), slot[i], 2);
        }
        memcpy(v->h980, SIM_PA(const uint8_t, h980), 32), memcpy(v->h9A0, SIM_PA(const uint8_t, h9A0), 32);
        memcpy(SIM_PA(uint8_t, w1FFE0), keepW, 4);
        gfx_machines_counts[0]++;
    }
    memcpy(SIM_PA(uint8_t, ma), keepM, sizeof keepM);
    memcpy(SIM_PA(uint8_t, h980), keep980, 32), memcpy(SIM_PA(uint8_t, h9A0), keep9A0, 32);
    s_mv_n = s_more_n, s_mv_cars = n;
    gfx_machines_counts[5]++;
    GFX_PK_ADD(s_tk_lod, tk0);
}
/* fn_1_84644's camera (its row): the eye and the point it looks at, guest-endian, taken by the view's own move while the rule runs for
 * another view (the game's view: untouched) */
void gfx_machine_view_cam(void *eye, void *at)
{
    if (s_mv_cur < 0)
        return;
    const float *m = s_mv[s_mv_cur].inv;
    float *ps[2] = {(float *)eye, (float *)at};
    for (int j = 0; j < 2; j++) {
        const float p[3] = {sim_ldf(ps[j]), sim_ldf(ps[j] + 1), sim_ldf(ps[j] + 2)};
        for (int r = 0; r < 3; r++)
            sim_stf(ps[j] + r, m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3]);
    }
}
/* CarDisp, at its level of detail (its row): each other view's test of the detail it chose for this machine (fn_1_54E34 under that
 * view's camera, as CarDisp tests the game's); a detail some other view sees it at, -1 none */
typedef struct {
    uint32_t car, seat, n, at, open;
    uint8_t lod[MORE_MOST + 1], flags[MORE_MOST + 1];
} MPose;
static SIM_INST MPose s_ps;
static uint32_t seat_of(uint32_t car)
{
    const uint32_t cars = g32(CARS + 0x1Cu);
    return car >= cars && (car - cars) % CAR_SIZE == 0 && (car - cars) / CAR_SIZE < s_mv_cars ? (car - cars) / CAR_SIZE : UINT32_MAX;
}
int gfx_machine_need(const void *carp)
{
    s_ps.car = 0;
    if (!mv_active())
        return -1;
    const uint32_t car = SIM_A(carp), i = seat_of(car), ma = g32(MTXA_P), body = g32(car + 0x32Cu);
    if (i == UINT32_MAX || !ok(ma, 0x60) || !ok(body, 0x180))
        return -1;
    const unsigned long long tk0 = gfx_pk_t0();
    uint8_t keepM[0x60];
    memcpy(keepM, SIM_PA(const uint8_t, ma), sizeof keepM);
    float B[12];
    for (int k = 0; k < 12; k++)
        B[k] = gf(ma + 0x30u + 4u * k);
    int first = -1;
    for (uint32_t k = 0; k < s_mv_n; k++) {
        MView *v = &s_mv[k];
        v->seen[i] = 0;
        const uint32_t t = target_of(car, v->lod[i]);
        if (!t)
            continue;
        float Bk[12];
        mx3_mul(B, v->move, Bk);
        put_mtx(ma + 0x30u, Bk);
        ppc_mtx_lbl_8006DFE8(SIM_PA(const float, body + 0x14Cu));
        if (fn_1_54E34(SIM_PA(void, t + 8u), gf(t + 0x14u)) != 0) {
            v->seen[i] = 1;
            if (first < 0)
                first = v->lod[i];
        }
    }
    memcpy(SIM_PA(uint8_t, ma), keepM, sizeof keepM);
    GFX_PK_ADD(s_tk_need, tk0);
    return first;
}
/* CarDisp's pose loop (its row): 1 while there is a detail to pose (*idx), the game's view's last; the rows of a pose another view
 * sees are bracketed for the renderer. With no other view: the game's view's pose alone when it sees the machine, nothing written */
int gfx_machine_pose(void *carp, int32_t main, int32_t seen, int8_t *idx)
{
    const uint32_t car = SIM_A(carp);
    MPose *s = &s_ps;
    if (s_tk_pose0) {
        GFX_PK_ADD(s_tk_pose, s_tk_pose0);
        s_tk_pose0 = 0;
    }
    if (s->car != car) {
        memset(s, 0, sizeof *s);
        s->car = car, s->seat = mv_active() ? seat_of(car) : UINT32_MAX;
        /* a wreck (flags 0x200000) is drawn through the game's sorted pass (fn_1_55210: a node taken from DrawOrdSys's pool and queued
         * into the game's view's sorted walk): posed for another view it would take the game's pool and draw in the game's view. So a
         * wreck is posed for the game's view alone and another view does not show it (counted) */
        if (s->seat != UINT32_MAX && (g32(car + 0x390u) & 0x200000u) != 0) {
            for (uint32_t k = 0; k < s_mv_n; k++)
                gfx_machines_counts[6] += s_mv[k].seen[s->seat] != 0;
            s->seat = UINT32_MAX;
        }
        uint32_t held = 0;
        if (s->seat != UINT32_MAX)
            for (uint32_t k = 0; k < s_mv_n; k++) {
                if (!s_mv[k].seen[s->seat])
                    continue;
                const uint8_t L = s_mv[k].lod[s->seat];
                if (seen && L == (uint32_t)main) {
                    held = 1;
                    continue;
                }
                uint32_t j = 0;
                while (j < s->n && s->lod[j] != L)
                    j++;
                if (j == s->n)
                    s->lod[s->n] = L, s->flags[s->n] = 2u, s->n++;
            }
        if (seen)
            s->lod[s->n] = (uint8_t)main, s->flags[s->n] = 1u | (held ? 2u : 0u), s->n++;
    }
    if (s->open) {
        const WHeldPose e = {WH_POSE_END, s->seat, 0, 0};
        gfx_fzr_world_rec(WR_HELD, &e, sizeof e, 0);
        s->open = 0;
    }
    if (s->at >= s->n) {
        s->car = 0;
        return 0;
    }
    const uint32_t L = s->lod[s->at], f = s->flags[s->at];
    s->at++;
    *idx = (int8_t)L;
    if (f & 2u) {
        const WHeldPose e = {WH_POSE, s->seat, L, (f & 1u) ? WP_MAIN : 0u};
        if (gfx_fzr_world_rec(WR_HELD, &e, sizeof e, 0))
            s->open = 1, gfx_machines_counts[1]++, gfx_machines_counts[2] += !(f & 1u);
    }
    if (f & 1u)
        gfx_machines_counts[4]++;
    else
        s_tk_pose0 = gfx_pk_t0();
    return 1;
}
/* the pilot's pose (fn_1_A77DC) once a frame a machine, at its first pose that draws a pilot (its row): a second pose of the frame
 * reads the pose the first made, as the game's one call leaves it */
int gfx_machine_pilot_once(const void *carp)
{
    if (!s_ps.car || s_ps.car != SIM_A(carp) || s_ps.at <= 1u)
        return 1;
    for (uint32_t j = 0; j + 1u < s_ps.at; j++)
        if (s_ps.lod[j] <= 1u)
            return 0;
    return 1;
}
/* the machines another view sees, for its WH_MORE: seat | detail << 8 */
static uint32_t machines_of(uint32_t k, uint32_t *out)
{
    if (!mv_active() || k >= s_mv_n)
        return 0;
    uint32_t n = 0;
    for (uint32_t i = 0; i < s_mv_cars; i++)
        if (s_mv[k].seen[i])
            out[n++] = i | (uint32_t)s_mv[k].lod[i] << 8;
    gfx_machines_counts[3] += n;
    return n;
}

/* the other views' machines said every 1800 frames that have them (the counts; the game thread's cost under GFX_ROW_TSC=1) */
static void machines_said(void)
{
    static unsigned long long s_at;
    const unsigned long long *c = gfx_machines_counts, fr = c[5];
    if (fr == 0 || fr == s_at || fr % 1800u != 0)
        return;
    s_at = fr;
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    const unsigned long long tk = gfx_pk_timed && s_tk_at0 ? gfx_pk_tsc() : 0;
    const double wall = (double)(now.tv_sec - s_tk_wall0.tv_sec) + 1e-9 * (double)(now.tv_nsec - s_tk_wall0.tv_nsec);
    const double us = tk > s_tk_at0 && wall > 0.5 ? 1e6 * wall / (double)(tk - s_tk_at0) : 0.0;   /* (us a tick) */
    const double f = (double)fr;
    fprintf(stderr, "gfx: (world-s4) THE MACHINES FOR OTHER VIEWS over %llu frames with them: rule runs %.2f, machines named %.2f, poses kept %.2f "
            "(only for other views %.2f), the game's view's poses %.2f, wrecks not shown %llu a frame each; the game thread a frame: %s",
            fr, (double)c[0] / f, (double)c[3] / f, (double)c[1] / f, (double)c[2] / f, (double)c[4] / f, c[6],
            us > 0 ? "" : "not timed (GFX_ROW_TSC=1)\n");
    if (us > 0)
        fprintf(stderr, "the rule again %.1f us, the view tests %.1f us, the poses only other views need %.1f us\n", (double)s_tk_lod * us / f,
                (double)s_tk_need * us / f, (double)s_tk_pose * us / f);
}
/* fn_1_545B8, after its walk: the sorted pass's end (the held translucent meshes nearer than every queued node); then (world-s3) the
 * other views, each a run of its own (the stream thread clears its rectangle before it: part_models.cpp), (world-s4) each with the
 * machines it sees */
void gfx_world_walk_end(void)
{
    if (!W.open)
        return;
    W.open = 0;
    const WHeldSort s = {WH_END, 0, 0};
    gfx_fzr_world_rec(WR_HELD, &s, sizeof s, 0);
    if (gfx_background)
        s_more_n = 0;
    else
        more_frame();
    for (uint32_t k = 0; k < s_more_n; k++) {
        const gfx_world_more_view *m = &s_more[k];
        struct {
            WHeldMore o;
            uint32_t mach[MACH_MOST];
        } b;
        memset(&b, 0, sizeof b);
        WHeldMore *o = &b.o;
        o->sub = WH_MORE, o->id = W.id, o->view = m->view, o->flags = m->flags;
        memcpy(o->move, m->move, sizeof o->move), memcpy(o->rect, m->rect, sizeof o->rect);
        o->lod = m->lod > 0.f ? m->lod : 1.f;
        memcpy(&o->region, &m->region, sizeof o->region);
        o->nMach = machines_of(k, b.mach);
        gfx_fzr_rows_flush();
        gfx_fzr_world_rec(WR_HELD, &b, (uint32_t)(sizeof *o + 4u * o->nMach), 1);
        gfx_fzr_rows_flush();
    }
    s_more_n = 0;   /* (a host sets them again each frame) */
    s_mv_n = 0, s_test_set = 0;
    machines_said();
}
