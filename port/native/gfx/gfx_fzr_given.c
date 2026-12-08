/* gfx_fzr_given.c: WHAT THE RENDERER IS GIVEN (render1-vk133; fzgx-docs agent_docs/render1/no-late-reads.md, the cause in
 * replay-start-crash.md). THE RULE: a renderer thread never follows a game address later. What it needs from game memory is
 * taken HERE, on the race's own game thread, at the moment it is true, and travels in the stream as the renderer's own copy;
 * every death of game memory it holds is told in order. Aurora reads only what it was given (lib/fzr/geom.cpp, kit.cpp).
 *
 *   A MODEL FILE's COPY (gfx_given_file_copy, at its set-up: sim_rule_geom_load, fn_80078DA8's end, on the loading race's thread):
 *     the bytes the renderer's decode reads, walked here as geom.cpp load_file and kit.cpp make_mesh walk them (the header, the
 *     entries, each model from its header to its last mesh's end, the layer records), then the file's TEXTURES: each texture
 *     object its layers name (its 16 bytes of words) with its texels given an id (below). The copy rides the file's LOAD packet by
 *     reference (gfx_fzr_put_ref: the drain gives the buffer back); a file freed or its race's memory gone before its LOAD is told
 *     frees it here (sim_rules_geom.c).
 *   TEXELS (op 5, by id): an id names (a race's memory, a physical range) for good; its bytes are given when the id is new and again
 *     whenever the range was written since it was given (gfx_mem_written's ranges, seen by the writing race's own thread; the
 *     presentation part, one block every race shares, by any race's). The renderer keeps the newest bytes an id was given.
 *   A KIT OBJECT's CHANGE (op 3): at each race's frame start (gfx_given_frame, every race whose rows reach the renderer: the shown
 *     race, a race behind with a layer, a preview: NO "shown" test) its files' texture objects' 16 bytes are compared with the words
 *     last given; a change gives the new words with their texels' id (the game re-points the start monitors at the movie, a
 *     rollback restores); texels written since they were given are given again (the movie's frames, the Garage's paint).
 *   A RACE's MEMORY CLOSED (sim_arena_close): its tables go; the renderer hears its files' frees. A file set up over an earlier
 *     one's place: the earlier one's objects leave the watch here as geom.cpp drops the earlier file.
 * (render1-vk138) "GIVEN" IS THE RENDERER's WORD, NEVER OURS: a packet put is not a packet received (a layer race's frames reach
 * the renderer only when whole and laid, a background race's stream reaches no one, a loss drops a frame's rest). THE RECEIPTS
 * (aurora_present.h, Aurora's table: its stream thread writes what it took) say what the renderer holds: texels by (id, generation;
 * the generation moves at each write told over them), an object by its words. Ours is only what is IN FLIGHT in this race's own
 * stream: given at its epoch (a new epoch at each loss, at each frame of a background race, at its first frame shown) and not yet
 * decoded past (gfx_fence). Anything else not held is given again. A given packet decoded past and still not held is counted loud.
 * DEATHS: a race's memory closed (and a file's objects at its free) are told as their ids (op 6 GONE, from the shown race's frame
 * start): the renderer lets them go.
 * Only the committed parts are ever read (sim_arena.h: main memory, the presentation part): words naming texels anywhere else are
 * never given (counted). Host memory only; nothing a step or a picture reads is written. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_inst.h"
#include "gfx.h"
#include "gfx_internal.h"
#include <time.h>
#include "gxruntime/aurora_present.h"   /* (render1-vk138: THE RECEIPTS' table and the object receipt) */

enum { OP_TEX = 3, OP_TEXELS = 5, OP_GONE = 6 };
#define PRES_PHYS (SIM_ARENA_PRES - SIM_ARENA_RAM)
#define MAIN_BYTES SIM_ARENA_RAM_SIZE
#define SHARED_KEY (1ull << 63)
#define BG_FLIGHT (1ull << 63)   /* (render1-vk148: a flight's fence naming a race behind's layer frame: given_fence) */
int sim_geom_set_up_again(uint32_t gma);   /* sim_rules_geom.c (render1-vk148) */
void sim_geom_checked(void);

unsigned long long gfx_given_counts[16];   /* files copied, their bytes, texels given (puts), their bytes, objects changed (puts), texels
                                            * not given (outside the committed parts / a palette), objects watched now, ids given, races
                                            * closed, objects whose words name no texture, [10] (render1-vk148) texels a copy left out (held), copies dropped untold; (render1-vk138)
                                            * [12] given again (not held: in flight in another stream or an epoch before), [13] GIVEN AND
                                            * NEVER RECEIVED (decoded past, not held), [14] objects given again (not held), [15] ids told gone */
unsigned long long gfx_given_ns[4];        /* the game thread's time: file copies, frame watches, texel gives at the rows, the most a watch */

/* ---- the committed parts (sim_arena.h): a physical range main memory holds, or the presentation part ---- */
static int phys_ok(uint32_t p, uint32_t n)
{
    if (n == 0 || p + n < p)
        return 0;
    return (p < MAIN_BYTES && n <= MAIN_BYTES - p) || (p >= PRES_PHYS && p - PRES_PHYS < SIM_ARENA_PRES_SIZE && n <= SIM_ARENA_PRES_SIZE - (p - PRES_PHYS));
}
static int guest_ok(uint32_t a, uint32_t n) { return a >= SIM_ARENA_RAM && a < 0xC0000000u && phys_ok(a - SIM_ARENA_RAM, n); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static const uint8_t *host(uint32_t guest) { return SIM_PA(const uint8_t, guest); }
static uint64_t now_ns(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* a texture's bytes as its words name them (GXGetTexBufferSize's tiling; the renderer's rec tex_bytes: the same rule), 0: a
 * palette format or none */
uint32_t gfx_given_tex_bytes(uint32_t mode0, uint32_t mode1, uint32_t image0)
{
    const uint32_t fmt = (image0 >> 20) & 15u;
    uint32_t w = (image0 & 0x3FFu) + 1, h = ((image0 >> 10) & 0x3FFu) + 1, bw = 4, bh = 4, tile = 32;
    if (fmt == 0 || fmt == 14)
        bw = 8, bh = 8;
    else if (fmt == 1 || fmt == 2)
        bw = 8;
    else if (fmt == 6)
        tile = 64;
    else if (fmt != 3 && fmt != 4 && fmt != 5)
        return 0;
    const uint32_t minf = (mode0 >> 5) & 7u;
    uint32_t levels = (minf & 3u) == 0 ? 1u : ((mode1 >> 8) & 0xFFu) / 16u + 1u;
    levels = levels > 11 ? 11 : levels;
    uint64_t total = 0;
    for (uint32_t l = 0; l < levels; l++) {
        total += (uint64_t)((w + bw - 1) / bw) * ((h + bh - 1) / bh) * tile;
        w = w > 1 ? w >> 1 : 1, h = h > 1 ? h >> 1 : 1;
    }
    return total > 0x02000000u ? 0u : (uint32_t)total;
}

/* ---- THE TABLES: one per race's memory (by its bias) and one for the presentation part (every race's), under one lock ---- */
/* (render1-vk138) a texture's texels: gen moves at each write told over them; ok: the generation a receipt showed held; fl_*: in
 * flight (the generation put, the epoch of the stream it was put in, the fence that covers it) */
typedef struct { uint32_t phys, bytes, id, gen, ok, fl_gen, fl_ep; uint64_t fl_fence; uint32_t carry, carry_gen; uint64_t carry_bias;
                 uint64_t fl_put, fl_laid; uint32_t fl_why, fl_frame; } gv_tex;
/* (render1-vk158) THE FLIGHT's STORY, said by its FAILURE line: fl_put the fence it was given at (a layer frame's: BG_FLIGHT), fl_laid
 * the shown fence it was moved to as laid (bg_resolve st 1; 0 never), fl_why who asked (1 a row's map, 2 the object watch), fl_frame
 * its race's frame start count then */
/* (render1-vk143) carry: the files' copies holding these texels whose LOAD is not told yet (carry_gen, carry_bias: the newest one's
 * generation and race). The watch leaves them to the LOAD (the watch's `carried`); a row's ask does not wait */
typedef struct gv_race gv_race;
typedef struct {   /* (file_*: its file's guest range; ok: the renderer holds these words (the file's copy, or a receipt); fl_*: put) */
    uint64_t key;
    uint32_t obj, w[4], id, file_lo, file_hi, ok, fl_ep, ti;
    uint64_t fl_fence;
    gv_race *tt;   /* (its texels' entry: tt->t[ti - 1] while its id is o->id) */
} gv_obj;
/* (render1-vk148) A FILE's READ SET: the bytes of the file the renderer's decode READ and draws by (gfx_given_file_copy's walk; the
 * head comment's "THE ONE WATCH"), as they were when its copy was taken: n ranges {guest, bytes, kind} and their bytes in snap */
typedef struct { uint32_t gma, flo, fhi, n; uint32_t *r; uint8_t *snap, *care; uint32_t drawn, told; } gv_file;   /* (care: a bit a byte of
    * snap, 1: read; render1-vk151: drawn, its table's frame at its last draw (0 none since its copy); told, its LOAD told with this copy) */
struct gv_race {
    uint64_t bias;                 /* 0: free; the presentation part's table: SHARED_KEY */
    gv_tex *t;
    uint32_t tn, tcap;
    uint32_t *hx, hcap;            /* (by (phys, bytes): index + 1 into t; 0 empty) */
    gv_obj *o;
    uint32_t on, ocap;
    uint32_t lo[64], hi[64], pn;   /* the ranges written since the last apply (physical; widened when full) */
    uint32_t ep;                   /* (render1-vk138) its stream's epoch now (unique for good: s_ep_serial) */
    int was_bg;                    /* (its frame start before ran as a background race) */
    gv_file *f;                    /* (render1-vk148) its files' read sets (by the memory they are in, as the objects) */
    uint32_t fn, fcap;
    int bg_layer;                  /* (render1-vk148) the layer its frames behind ride (0 none), and its flights there not resolved */
    uint32_t bg_pending;
    uint32_t frame;                /* (render1-vk151) its frame starts (the presentation part's: the race shown's), from 1 */
    uint32_t *ix, ixn, ixcap, ixver;   /* (render1-vk151) its files by their header's place, sorted (built again when s_fver moved) */
};
enum { GV_RACES = 16 };
static gv_race s_gv[GV_RACES];
static int s_gv_lock;
static uint32_t s_gv_id;           /* (the ids, under the lock) */
static unsigned long long s_rs_bytes, s_rs_files;   /* (render1-vk148: the read sets kept, their bytes: under the lock) */
static uint32_t s_fver = 1;        /* (render1-vk151: moves at every change of any table's files: their index is built again) */
static uint32_t s_ep_serial;       /* (render1-vk138: the streams' epochs, under the lock) */
static uint32_t *s_gone, s_gone_n, s_gone_cap;   /* (render1-vk138: ids whose memory died, told at the shown race's next frame start) */
static void gone_add(uint32_t id)
{
    if (s_gone_n == s_gone_cap) {
        const uint32_t cap = s_gone_cap ? s_gone_cap * 2u : 1024u;
        uint32_t *g = (uint32_t *)realloc(s_gone, (size_t)cap * 4u);
        if (!g)
            return;   /* (not told: the store keeps it, nothing reads it) */
        s_gone = g, s_gone_cap = cap;
    }
    s_gone[s_gone_n++] = id;
}
static void lock(void) { while (__atomic_exchange_n(&s_gv_lock, 1, __ATOMIC_ACQUIRE)) {} }
static void unlock(void) { __atomic_store_n(&s_gv_lock, 0, __ATOMIC_RELEASE); }
static gv_race *race_of(uint64_t bias, int make)
{
    for (unsigned i = 0; i < GV_RACES; i++)
        if (s_gv[i].bias == bias)
            return &s_gv[i];
    if (!make)
        return NULL;
    for (unsigned i = 0; i < GV_RACES; i++)
        if (s_gv[i].bias == 0) {
            memset(&s_gv[i], 0, sizeof s_gv[i]);
            s_gv[i].bias = bias;
            s_gv[i].frame = 1u;   /* (shopfix-1: from 1, as its files' `drawn` 0 is "never": a table made by its files' copies inside a
                                   * frame, before any frame start of its own, drew at frame 0 = "drawn 0", and its first draw compared
                                   * nothing: a race's first frame drew the files the game bound after their copy with no texture) */
            return &s_gv[i];
        }
    return NULL;
}
static uint64_t race_bias(void) { return (uint64_t)(uintptr_t)ppc_mem_bias; }
/* the table a physical range is kept in: the running race's (main memory) or the presentation part's */
static gv_race *table_of(uint32_t phys, int make) { return race_of(phys >= PRES_PHYS ? SHARED_KEY : race_bias(), make); }
static void pend(gv_race *r, uint32_t lo, uint32_t hi)
{
    unsigned best = 0;
    uint32_t gap = UINT32_MAX;
    for (unsigned i = 0; i < r->pn; i++) {
        if (lo <= r->hi[i] && hi >= r->lo[i]) {
            gap = 0, best = i;
            break;
        }
        const uint32_t g = hi < r->lo[i] ? r->lo[i] - hi : lo - r->hi[i];
        if (g < gap)
            gap = g, best = i;
    }
    if (gap != 0 && r->pn < 64u) {
        r->lo[r->pn] = lo, r->hi[r->pn] = hi, r->pn++;
        return;
    }
    r->lo[best] = lo < r->lo[best] ? lo : r->lo[best];
    r->hi[best] = hi > r->hi[best] ? hi : r->hi[best];
}
volatile uint64_t gfx_given_epoch;   /* (moves at every range told written: a caller's remembered id stands while it has not moved) */
/* (gfx_dev.c gfx_mem_written, the writing race's own thread; not the rollback worker's) a range of main memory or the presentation
 * part was written: the texels given over it are given again at their next use */
void gfx_given_written(uint32_t lo, uint32_t hi)
{
    if (hi <= lo)
        return;
    lock();
    gv_race *r = table_of(lo, 0);
    if (r && r->tn)
        pend(r, lo, hi);
    unlock();
    gfx_given_epoch++;
}
static void apply(gv_race *r)
{
    for (uint32_t i = 0; i < r->tn; i++)
        for (unsigned k = 0; k < r->pn; k++)
            if (r->t[i].phys < r->hi[k] && r->t[i].phys + r->t[i].bytes > r->lo[k]) {
                r->t[i].gen++;   /* (render1-vk138: its bytes now are another generation: not held until a receipt says so) */
                break;
            }
    r->pn = 0;
}
static uint32_t hx_of(uint32_t phys, uint32_t bytes, uint32_t cap) { return (uint32_t)(((uint64_t)phys * 0x9E3779B1u ^ bytes * 0x85EBCA77u) >> 7) & (cap - 1u); }
static void hx_build(gv_race *r)
{
    uint32_t cap = 512;
    while (cap < 2u * r->tn + 2u)
        cap *= 2u;
    uint32_t *g = (uint32_t *)calloc(cap, 4);
    if (!g)
        return;
    free(r->hx), r->hx = g, r->hcap = cap;
    for (uint32_t i = 0; i < r->tn; i++) {
        uint32_t h = hx_of(r->t[i].phys, r->t[i].bytes, cap);
        while (r->hx[h])
            h = (h + 1u) & (cap - 1u);
        r->hx[h] = i + 1u;
    }
}
static gv_tex *tex_find(gv_race *r, uint32_t phys, uint32_t bytes)
{
    if (!r->hcap)
        return NULL;
    for (uint32_t h = hx_of(phys, bytes, r->hcap); r->hx[h]; h = (h + 1u) & (r->hcap - 1u)) {
        gv_tex *t = &r->t[r->hx[h] - 1u];
        if (t->phys == phys && t->bytes == bytes)
            return t;
    }
    return NULL;
}
static gv_tex *tex_add(gv_race *r, uint32_t phys, uint32_t bytes)
{
    if (2u * (r->tn + 1u) >= r->hcap) {
        r->hcap = 0;   /* (rebuilt below, after the entry) */
    }
    if (r->tn == r->tcap) {
        const uint32_t cap = r->tcap ? r->tcap * 2u : 256u;
        gv_tex *g = (gv_tex *)realloc(r->t, (size_t)cap * sizeof *g);
        if (!g)
            return NULL;
        r->t = g, r->tcap = cap;
    }
    gv_tex *t = &r->t[r->tn++];
    memset(t, 0, sizeof *t);
    t->phys = phys, t->bytes = bytes, t->id = ++s_gv_id, t->gen = 1;
    gfx_given_counts[7]++;
    if (!r->hcap) {
        hx_build(r);
    } else {
        uint32_t h = hx_of(phys, bytes, r->hcap);
        while (r->hx[h])
            h = (h + 1u) & (r->hcap - 1u);
        r->hx[h] = r->tn;
    }
    return t;
}
/* (locked) the entry of texels [phys, phys + bytes) of the running race's memory (made when new); NULL: not in the committed parts */
static gv_tex *tex_get(uint32_t phys, uint32_t bytes)
{
    if (!phys_ok(phys, bytes))
        return NULL;
    gv_race *r = table_of(phys, 1);
    if (!r)
        return NULL;
    if (r->pn)
        apply(r);
    gv_tex *t = tex_find(r, phys, bytes);
    return t ? t : tex_add(r, phys, bytes);
}
/* ---- (render1-vk138) THE RECEIPTS and THE FLIGHTS (the head comment) ---- */
static int held_is(uint32_t id, uint32_t gen)
{
    return gfx_given_held && __atomic_load_n(&gfx_given_held[id & (AURORA_GIVEN_HELD_TEX - 1u)], __ATOMIC_ACQUIRE) == ((uint64_t)id << 32 | gen);
}
/* (locked) this race's stream epoch now */
static uint32_t stream_ep(void)
{
    gv_race *r = race_of(race_bias(), 1);
    if (!r)
        return 0;
    if (!r->ep)
        r->ep = ++s_ep_serial;
    return r->ep;
}
static unsigned s_never_told;
static uint32_t s_asker;   /* (render1-vk158: 1 a row's map, 2 the object watch; under the lock) */
/* (locked) 1: give t's texels now in the stream of epoch ep (the caller puts them and marks the flight) */
static int must_give(gv_tex *t, uint32_t ep)
{
    if (t->ok == t->gen)
        return 0;
    if (held_is(t->id, t->gen)) {
        t->ok = t->gen;
        return 0;
    }
    if (t->fl_gen == t->gen && t->fl_ep == ep && ep) {
        if (!gfx_given_held || (t->fl_fence & BG_FLIGHT) || !gfx_fence_passed(t->fl_fence))
            return 0;   /* (in flight in this stream, ahead of what will read it) */
        gfx_given_counts[13]++;
        if (s_never_told++ < 8) {
            const gv_race *own = race_of(race_bias(), 0);
            fprintf(stderr, "gfx: FAILURE: texels given and never received (render1-vk138, no-late-reads.md): id %u at %08X (%u bytes), "
                    "the renderer decoded past them; (render1-vk158) given by %s at its race's frame %u, %s (layer %u frame %u), laid: %s "
                    "(fence %llu); asked now by %s at frame %u (table %d, %s, layer %d), the game's frames handed %llu\n", t->id, t->phys, t->bytes,
                    t->fl_why == 1 ? "a row's map" : t->fl_why == 2 ? "the object watch" : "?", t->fl_frame,
                    (t->fl_put & BG_FLIGHT) ? "behind" : "shown", (unsigned)(t->fl_put >> 40 & 0xFFu), (unsigned)t->fl_put,
                    t->fl_laid ? "yes" : "no", (unsigned long long)t->fl_fence, s_asker == 1 ? "a row's map" : "the object watch",
                    own ? own->frame : 0u, own ? (int)(own - s_gv) : -1, gfx_background ? "behind" : "shown", gfx_layer,
                    (unsigned long long)(gfx_fence() - 2u));
        }
        return 1;
    }
    if (t->fl_gen == t->gen)
        gfx_given_counts[12]++;
    return 1;
}
/* (render1-vk143) THE FLIGHT's FENCE is its stream's: the shown race's packets are covered by the frames handed + 2 (gfx_fence); a
 * race behind's reach the renderer only with its frame, whole and laid at a later shown frame (or never), so no count of shown
 * frames covers them. (render1-vk148) Its flight names THE LAYER FRAME it rides (BG_FLIGHT | layer << 40 | the frame's number:
 * gfx_layer_frames + 1, the one being made) and lasts until that frame is laid (gfx_layer_laid: then a flight of the shown
 * stream, fenced from there) or left out (a newer one whole and it never sent, the race's layer changed, the race shown with it
 * unsent: given again): bg_resolve at each of the race's frame starts. Before, a race behind started a new epoch at EVERY frame,
 * so whatever no receipt had answered yet was given again each frame: 57,877 texels taken twice over 12 course switches */
static uint64_t given_fence(void)
{
    if (!gfx_background)
        return gfx_fence();
    return BG_FLIGHT | (uint64_t)(gfx_layer & 0xFF) << 40 | ((gfx_layer_frames(gfx_layer) + 1u) & 0xFFFFFFFFull);
}
static void shown_from_behind(void);   /* (render1-vk156, below) */
/* (locked; render1-vk148) a race behind's flight made: its race resolves it (bg_resolve; a race may run on another runner's thread
 * each frame: counted on the race, never on the thread) */
static void bg_made(void)
{
    gv_race *own = race_of(race_bias(), 0);
    if (own)
        own->bg_pending++;
}
static void flight(gv_tex *t, uint32_t ep)
{
    const gv_race *own = race_of(race_bias(), 0);
    t->fl_gen = t->gen, t->fl_ep = ep, t->fl_fence = t->fl_put = given_fence(), t->fl_laid = 0, t->fl_why = s_asker;
    t->fl_frame = own ? own->frame : 0u;
    if (t->fl_fence & BG_FLIGHT)
        bg_made();
}
/* (render1-vk158) A RACE BEHIND's FLIGHT RIDES THE LAYER FRAME ITS PACKET IS IN, taken where the packet lands (gfx_dev.c pk_splice_body: its
 * mark read by the race's GP side puts it into the layer's frame being filled, `no`), not the one being made when it was given
 * (given_fence: the frames whole + 1). The two differ when the mark is read after a copy to the display that the give came before (a
 * draw after the view's copy, a field's list read a frame late): the give said frame g, its bytes went into g + 1; g was laid, g + 1
 * never was (a newer frame whole before the next send), and bg_resolve fenced the flight in the shown stream as laid: GIVEN AND NEVER
 * RECEIVED 1-4 a lobby walk (the strip's live picture, the drive's end: render1-vk156's lv3 / lv4, my a3), given again after. A flight
 * resolved as laid before its packet landed goes back to riding its frame */
unsigned long long gfx_given_landed_n[2];   /* (texels' flights moved to the frame they landed in, objects') */
static unsigned s_landed_said;
int gfx_given_landed(const uint8_t *w, uint32_t z, int layer, uint64_t no)
{
    if (z < 20u + 16u || w[7] != GFX_FZR_PK_HOST || w[11] != 0x50 || w[12] != 0x00 || w[13] != 0x79 || w[14] != GFX_FZR_GEOM ||
        (w[15] != OP_TEXELS && w[15] != OP_TEX) || (w[15] == OP_TEX && z < 20u + 32u))
        return 0;   /* (render1-vk163: not one of the given store's packets) */
    const uint64_t f = BG_FLIGHT | (uint64_t)(layer & 0xFF) << 40 | (no & 0xFFFFFFFFull);
    lock();
    gv_race *own = race_of(race_bias(), 0);
    uint64_t *fence = NULL, *laid = NULL;
    uint32_t id = 0, fl_ep = 0;
    if (w[15] == OP_TEXELS) {   /* (u32 id, phys, bytes, the generation) */
        uint32_t h[4];
        memcpy(h, w + 20, 16);
        gv_race *r = table_of(h[1], 0);
        gv_tex *t = r ? tex_find(r, h[1], h[2]) : NULL;
        if (t && t->id == h[0] && t->fl_gen == h[3])
            fence = &t->fl_fence, laid = &t->fl_laid, id = t->id, fl_ep = t->fl_ep;
    } else {   /* (u64 the object's key, u32 obj, words[4], id) */
        uint64_t key;
        memcpy(&key, w + 20, 8);
        for (int pass = 0; pass < 2 && !fence; pass++) {
            gv_race *r = pass ? race_of(SHARED_KEY, 0) : own;
            for (uint32_t i = 0; r && i < r->on; i++)
                if (r->o[i].key == key) {
                    fence = &r->o[i].fl_fence, id = r->o[i].id, fl_ep = r->o[i].fl_ep;
                    break;
                }
        }
    }
    if (fence && own && fl_ep == own->ep && fl_ep && *fence != f && ((*fence & BG_FLIGHT) || (laid && *laid))) {
        if (!(*fence & BG_FLIGHT))
            own->bg_pending++;   /* (resolved as laid before it landed: resolved again by its own frame) */
        if (s_landed_said++ < 8)
            fprintf(stderr, "gfx: (render1-vk158) a flight behind landed in layer %d's frame %llu, given riding %s %llu: it rides the frame it is "
                    "in (%s id %u)\n", layer, (unsigned long long)no, (*fence & BG_FLIGHT) ? "frame" : "the shown fence (laid)",
                    (unsigned long long)(uint32_t)*fence, w[15] == OP_TEXELS ? "texels" : "an object's words", id);
        *fence = f;
        if (laid)
            *laid = 0;
        gfx_given_landed_n[w[15] == OP_TEXELS ? 0 : 1]++;
    }
    unlock();
    return 1;
}
/* (after a put refused) the flight undone, if it is still the one marked */
static void flight_undo(uint32_t phys, uint32_t bytes, uint32_t id, uint32_t ep)
{
    lock();
    gv_race *r = table_of(phys, 0);
    gv_tex *t = r ? tex_find(r, phys, bytes) : NULL;
    if (t && t->id == id && t->fl_ep == ep)
        t->fl_ep = 0;
    unlock();
}
/* the TEXELS packet: u32 id, phys, bytes, the generation, then the bytes (as the race's memory holds them now). 1: put */
static int put_texels(uint32_t id, uint32_t phys, uint32_t bytes, uint32_t gen)
{
    const uint32_t h[4] = {id, phys, bytes, gen};
    if (!gfx_fzr_put_pair(GFX_FZR_GEOM, OP_TEXELS, h, sizeof h, host(SIM_ARENA_RAM + phys), bytes))
        return 0;
    gfx_given_counts[2]++, gfx_given_counts[3] += bytes;
    return 1;
}
/* (gfx_fzr_geom.c, an immediate row's TEX record, the rows' own thread) the id a map's texels are given under; given now when new or
 * written since. 0: none (a palette format, outside the committed parts) */
uint32_t gfx_given_map(uint32_t mode0, uint32_t mode1, uint32_t image0, uint32_t image3)
{
    const uint64_t t0 = now_ns();
    const uint32_t bytes = gfx_given_tex_bytes(mode0, mode1, image0), phys = (image3 & 0xFFFFFFu) << 5;
    int give = 0;
    uint32_t id = 0, gen = 0, ep = 0;
    lock();
    shown_from_behind();
    gv_tex *t = bytes ? tex_get(phys, bytes) : NULL;
    if (t) {
        ep = stream_ep(), id = t->id, gen = t->gen;
        s_asker = 1;
        if ((give = must_give(t, ep)) != 0)
            flight(t, ep);
    }
    unlock();
    if (!id)
        gfx_given_counts[5]++;
    else if (give && !put_texels(id, phys, bytes, gen))
        flight_undo(phys, bytes, id, ep);
    gfx_given_ns[2] += now_ns() - t0;
    return id;
}

/* ---- A MODEL FILE's COPY ----
 * The copy (host order): u32 magic 'GIVN', u32 ranges, u32 textures, u32 bytes (the whole copy); the ranges {u32 guest, u32 size, u32 at}
 * (sorted, disjoint), the textures {u32 obj, u32 words[4], u32 id, u32 phys, u32 bytes, u32 at (its texels in the copy; UINT32_MAX:
 * none)}, then the bytes. Built behind GFX_RUN_HEAD bytes of room (gfx_fzr_put_ref writes the wire head there) */
#define COPY_MAGIC 0x4E564947u
enum { LOAD_HEAD = 20 };   /* (the LOAD's own head in front of the copy: written at its telling, gfx_given_put_load) */
typedef struct { uint32_t lo, hi; } rng;
typedef struct { rng *r; uint32_t n, cap; } rngs;
static int rng_add(rngs *s, uint32_t lo, uint32_t n)
{
    if (!guest_ok(lo, n))
        return 0;
    if (s->n == s->cap) {
        const uint32_t cap = s->cap ? s->cap * 2u : 64u;
        rng *g = (rng *)realloc(s->r, (size_t)cap * sizeof *g);
        if (!g)
            return 0;
        s->r = g, s->cap = cap;
    }
    s->r[s->n++] = (rng){lo, lo + n};
    return 1;
}
/* by their start (a Shell sort of our own: never the C library's qsort with our comparator, handbook/app.md "ABI rules": on
 * Windows it called a comparator of the program's own convention and the game's thread ran at address 7, my v2 r1) */
static void rng_sort(rng *r, uint32_t n)
{
    static const uint32_t gaps[] = {1750, 701, 301, 132, 57, 23, 10, 4, 1};
    for (unsigned g = 0; g < sizeof gaps / sizeof gaps[0]; g++)
        for (uint32_t i = gaps[g]; i < n; i++) {
            const rng v = r[i];
            uint32_t j = i;
            for (; j >= gaps[g] && r[j - gaps[g]].lo > v.lo; j -= gaps[g])
                r[j] = r[j - gaps[g]];
            r[j] = v;
        }
}
typedef struct { uint32_t obj, w[4], id, phys, bytes, at, gen; } cp_tex;   /* (40 bytes: geom.hpp Copy::Tex) */
/* (render1-vk148) THE READ SET's ranges: {guest lo, hi, kind} (the kinds below, for the line that names a late write) */
enum { RS_HEAD = 1, RS_MODEL, RS_MESH, RS_LIST, RS_LAYER, RS_KINDS };
static const char *const rs_kind[RS_KINDS] = {"?", "the file's header / entries", "a model's header", "a mesh's header",
                                              "a mesh's list header", "a layer record"};
typedef struct { uint32_t lo, hi, kind; } wrng;
typedef struct { wrng *r; uint32_t n, cap; } wrngs;
static void ws_add(wrngs *s, uint32_t lo, uint32_t n, uint32_t kind)
{
    if (!guest_ok(lo, n))
        return;
    if (s->n == s->cap) {
        const uint32_t cap = s->cap ? s->cap * 2u : 256u;
        wrng *g = (wrng *)realloc(s->r, (size_t)cap * sizeof *g);
        if (!g)
            return;
        s->r = g, s->cap = cap;
    }
    s->r[s->n++] = (wrng){lo, lo + n, kind};
}
/* the file's walk: geom.cpp load_file's (the models, their meshes and lists) and kit.cpp records_of's (the layer records), into the
 * copy's ranges `s`; and (render1-vk148) THE READ SET `w`: the bytes of those the decode interprets and draws by (geom.cpp
 * load_file, kit.cpp records_of / make_mesh), the words it reads. Not in it: the vertex lists' bodies (a baked model's: attrs & 0x18
 * clear, the game's own test for a model whose vertices it never rewrites, sim_rules_geom.c DOL_IMM; geom bakes them once) and a mesh
 * header's +4 .. +0x11, its colours, which every ROW carries as they are at its draw (gfx_fzr_geom.c R_ROW's 16 header bytes, models_
 * entry.cpp colours_of: the machines' colour hooks write them at each draw, fn_1_8E3A4 / fn_1_151C9C). The texture objects are the
 * object watch's (gv_obj) */
static void walk(uint32_t gma, rngs *s, wrngs *w, uint32_t **objs, uint32_t *nobj, uint32_t *ocap)
{
    if (!rng_add(s, gma, 0x20))
        return;
    ws_add(w, gma, 12, RS_HEAD);   /* (count, base, entries) */
    const uint8_t *h = host(gma);
    const uint32_t count = be32(h), entries = be32(h + 8);
    if (count > 0x10000u || !rng_add(s, entries, 8u * count))
        return;
    ws_add(w, entries, 8u * count, RS_HEAD);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t modelAt = be32(host(entries + 8u * i));
        if (modelAt == 0 || !guest_ok(modelAt, 0x40))
            continue;
        const uint8_t *model = host(modelAt);
        const uint32_t attrs = be32(model + 4), head = be32(model + 0x20);
        const uint32_t meshes = (uint32_t)be16(model + 0x1A) + be16(model + 0x1C);
        ws_add(w, modelAt, 0x30, RS_MODEL);   /* (attrs, the centre and radius, the mesh counts, the head, its bones) */
        if ((attrs & 0x18u) != 0 || head < 0x40 || head > 0x100000u) {
            rng_add(s, modelAt, 0x40);
            continue;
        }
        uint32_t meshAt = modelAt + head, end = meshAt;
        for (uint32_t k = 0; k < meshes; k++) {
            if (!guest_ok(meshAt, 0x60))
                break;
            const uint8_t *mh = host(meshAt);
            const uint8_t which = mh[0x13];
            /* (render1-vk148) the header's words the decode reads: +0 the render flags; +0x12 .. +0x2F the layer count, the lists'
             * mask, the code, the layers' indices, the vertex format, the bones, the lists' sizes; +0x3C .. +0x43 the distortion
             * and the blend. Not +4 .. +0x11 (the row's colours) */
            ws_add(w, meshAt, 4, RS_MESH), ws_add(w, meshAt + 0x12u, 0x1Eu, RS_MESH), ws_add(w, meshAt + 0x3Cu, 8, RS_MESH);
            uint32_t p = meshAt + 0x60;
            int ok = 1;
            for (uint32_t d = 0; d < 2; d++)
                if ((which >> d) & 1u) {
                    const uint32_t size = be32(mh + 0x28 + 4u * d);
                    ok = ok && size <= 0x1000000u;
                    p += size;
                }
            if (ok && (which & 12u) != 0) {
                if (!guest_ok(p, 0x20))
                    break;
                ws_add(w, p, 0x10, RS_LIST);   /* (its bones and the two lists' sizes) */
                const uint32_t s0 = be32(host(p + 8)), s1 = be32(host(p + 12));
                ok = s0 <= 0x1000000u && s1 <= 0x1000000u;
                p += 0x20u + s0 + s1;
            }
            if (!ok || p < meshAt || !guest_ok(meshAt, p - meshAt))
                break;
            const uint32_t layers = mh[0x12] < 3 ? mh[0x12] : 3u;   /* (records_of's layer records and their texture objects) */
            for (uint32_t l = 0; l < layers; l++) {
                const uint16_t index = be16(mh + 0x16 + 2u * l);
                if (index == 0xFFFF)
                    break;
                const uint32_t la = modelAt + 0x40u + 0x20u * index;
                if (!rng_add(s, la, 0x20))
                    continue;
                ws_add(w, la, 0x14, RS_LAYER);   /* (its flags, texture, LOD bias, anisotropy, OBJECT, reflection, combine) */
                const uint32_t obj = be32(host(la + 8));
                if (obj == 0 || !guest_ok(obj, 0x20))
                    continue;
                uint32_t k2 = 0;
                while (k2 < *nobj && (*objs)[k2] != obj)
                    k2++;
                if (k2 < *nobj)
                    continue;
                if (*nobj == *ocap) {
                    const uint32_t cap = *ocap ? *ocap * 2u : 64u;
                    uint32_t *g = (uint32_t *)realloc(*objs, (size_t)cap * 4u);
                    if (!g)
                        continue;
                    *objs = g, *ocap = cap;
                }
                (*objs)[(*nobj)++] = obj;
            }
            meshAt = end = p;
        }
        rng_add(s, modelAt, end - modelAt > 0x40u ? end - modelAt : 0x40u);
    }
}
/* (locked) the watched objects of a file: its texture objects as given at its copy, each in the table of the memory it is in (the
 * race's own; the presentation part's, which the shown race watches) */
static int in_pres(uint32_t guest) { return guest >= SIM_ARENA_PRES && guest - SIM_ARENA_PRES < SIM_ARENA_PRES_SIZE; }
static void watch_add(const cp_tex *t, uint32_t n, uint64_t bias, uint32_t flo, uint32_t fhi)
{
    gv_race *r = race_of(in_pres(flo) ? SHARED_KEY : bias, 1);
    if (r) {
        for (uint32_t i = 0; i < r->on;) {   /* (a file made again over an earlier one's place: the earlier one's objects go) */
            if (r->o[i].file_lo < fhi && flo < r->o[i].file_hi)
                r->o[i] = r->o[--r->on];
            else
                i++;
        }
    }
    for (uint32_t k = 0; k < n; k++) {
        r = race_of(in_pres(t[k].obj) ? SHARED_KEY : bias, 1);
        if (!r)
            continue;
        if (t[k].obj < flo || t[k].obj >= fhi) {   /* (an object outside the file, the game's fixed ones: watched once) */
            const uint64_t key = in_pres(t[k].obj) ? SHARED_KEY | t[k].obj : bias + t[k].obj;
            uint32_t i = 0;
            while (i < r->on && r->o[i].key != key)
                i++;
            if (i < r->on)
                continue;
        }
        if (r->on == r->ocap) {
            const uint32_t cap = r->ocap ? r->ocap * 2u : 256u;
            gv_obj *g = (gv_obj *)realloc(r->o, (size_t)cap * sizeof *g);
            if (!g)
                return;
            r->o = g, r->ocap = cap;
        }
        gv_obj *o = &r->o[r->on++];
        memset(o, 0, sizeof *o);
        o->obj = t[k].obj, memcpy(o->w, t[k].w, 16), o->id = t[k].id, o->file_lo = flo, o->file_hi = fhi;
        o->ok = 1;   /* (render1-vk138: the renderer takes these words with the file's copy) */
        o->key = in_pres(t[k].obj) ? SHARED_KEY | t[k].obj : bias + t[k].obj;
    }
}
/* (render1-vk148) THE READ SET kept: sorted, touching ranges merged, its bytes as the copy took them (the same moment) */
static void ws_sort(wrng *r, uint32_t n)
{
    static const uint32_t gaps[] = {1750, 701, 301, 132, 57, 23, 10, 4, 1};
    for (unsigned g = 0; g < sizeof gaps / sizeof gaps[0]; g++)
        for (uint32_t i = gaps[g]; i < n; i++) {
            const wrng v = r[i];
            uint32_t j = i;
            for (; j >= gaps[g] && r[j - gaps[g]].lo > v.lo; j -= gaps[g])
                r[j] = r[j - gaps[g]];
            r[j] = v;
        }
}
static void file_drop(gv_file *f) { free(f->r), free(f->snap), free(f->care), memset(f, 0, sizeof *f); }
/* (locked) a file's read set into the table of the memory its header is in; a file set up again at its place, or over an earlier
 * one's, takes its place */
static void read_set_add(uint64_t bias, uint32_t gma, uint32_t flo, uint32_t fhi, wrngs *w)
{
    gv_race *r = race_of(in_pres(gma) ? SHARED_KEY : bias, 1);
    if (!r)
        return;
    for (uint32_t i = 0; i < r->fn;) {
        if (r->f[i].gma == gma || (r->f[i].flo < fhi && flo < r->f[i].fhi)) {
            file_drop(&r->f[i]);
            r->f[i] = r->f[--r->fn];
            s_fver++;
        } else {
            i++;
        }
    }
    ws_sort(w->r, w->n);
    /* (ranges a few bytes apart compared as one: the bytes between are kept too, marked not read (care 0): a compare is one memcmp a
     * mesh header and one a model's layer records, not one a word group; the cost is the calls and the lines, not the bytes) */
    enum { GAP = 48 };
    uint32_t m = 0, bytes = 0;
    wrng *g = (wrng *)malloc((size_t)(w->n ? w->n : 1) * sizeof *g);
    if (!g)
        return;
    for (uint32_t i = 0; i < w->n; i++) {
        if (m && w->r[i].lo <= g[m - 1].hi + GAP) {
            if (w->r[i].hi > g[m - 1].hi)
                g[m - 1].hi = w->r[i].hi;
        } else {
            g[m++] = w->r[i];
        }
    }
    for (uint32_t i = 0; i < m; i++)
        bytes += g[i].hi - g[i].lo;
    if (r->fn == r->fcap) {
        const uint32_t cap = r->fcap ? r->fcap * 2u : 64u;
        gv_file *x = (gv_file *)realloc(r->f, (size_t)cap * sizeof *x);
        if (!x) {
            free(g);
            return;
        }
        r->f = x, r->fcap = cap;
    }
    gv_file f = {gma, flo, fhi, m, (uint32_t *)malloc((size_t)m * 12u + 4u), (uint8_t *)malloc((size_t)bytes + 4u),
                 (uint8_t *)calloc((size_t)bytes / 8u + 4u, 1)};
    if (!f.r || !f.snap || !f.care) {
        file_drop(&f), free(g);
        return;
    }
    uint32_t at = 0, k = 0;
    for (uint32_t i = 0; i < m; i++) {
        const uint32_t n = g[i].hi - g[i].lo;
        f.r[3 * i] = g[i].lo, f.r[3 * i + 1] = n, f.r[3 * i + 2] = g[i].kind;
        memcpy(f.snap + at, host(g[i].lo), n);
        for (; k < w->n && w->r[k].lo < g[i].hi; k++)   /* (the bytes read: their care bits) */
            for (uint32_t b = w->r[k].lo; b < w->r[k].hi; b++) {
                const uint32_t o = at + (b - g[i].lo);
                f.care[o >> 3] |= (uint8_t)(1u << (o & 7u));
            }
        at += n;
    }
    free(g);
    r->f[r->fn++] = f;
    s_rs_bytes += bytes, s_rs_files++;
    s_fver++;
}
/* (locked) the first range of a file's read set whose bytes differ from memory now, its byte's place; -1: none (it is true) */
static int read_set_differs(gv_file *f, uint32_t *where)
{
    uint32_t at = 0;
    for (uint32_t i = 0; i < f->n; i++) {
        const uint32_t lo = f->r[3 * i], n = f->r[3 * i + 1];
        const uint8_t *m = host(lo);
        if (memcmp(m, f->snap + at, n) != 0) {
            for (uint32_t k = 0; k < n; k++) {
                if (m[k] == f->snap[at + k])
                    continue;
                if ((f->care[(at + k) >> 3] >> ((at + k) & 7u)) & 1u) {
                    *where = lo + k;
                    return (int)i;
                }
                f->snap[at + k] = m[k];   /* (a byte between, not read: kept as it is now, so the next compare is one memcmp) */
            }
        }
        at += n;
    }
    return -1;
}
void *gfx_given_file_copy(uint32_t gma, uint32_t *size)
{
    *size = 0;
    if (sim_on_worker || !((gfx_fzr_parts() >> GFX_FZR_GEOM) & 1u))
        return NULL;
    const uint64_t t0 = now_ns();
    rngs s = {0};
    wrngs w = {0};
    uint32_t *objs = NULL, nobj = 0, ocap = 0;
    walk(gma, &s, &w, &objs, &nobj, &ocap);
    {   /* the game's fixed objects a file's program may load (kit.cpp make_mesh: gma.hpp kRampTexObj, kIndTexObj, kIndColourTexObj) */
        static const uint32_t fixed[3] = {0x8019F200u, 0x8019F158u, 0x8019F040u};
        for (int f = 0; f < 3; f++) {
            uint32_t k = 0;
            while (k < nobj && objs[k] != fixed[f])
                k++;
            if (k < nobj)
                continue;
            if (nobj == ocap) {
                const uint32_t cap = ocap ? ocap * 2u : 64u;
                uint32_t *g = (uint32_t *)realloc(objs, (size_t)cap * 4u);
                if (!g)
                    break;
                objs = g, ocap = cap;
            }
            objs[nobj++] = fixed[f];
        }
    }
    cp_tex *tx = nobj ? (cp_tex *)calloc(nobj, sizeof *tx) : NULL;
    uint32_t ntx = 0, texBytes = 0;
    for (uint32_t k = 0; k < nobj && tx; k++) {
        cp_tex *t = &tx[ntx++];
        const uint8_t *o = host(objs[k]);
        t->obj = objs[k];
        for (int i = 0; i < 4; i++)
            t->w[i] = be32(o + 4 * i);
        rng_add(&s, objs[k], 0x20);
        t->bytes = gfx_given_tex_bytes(t->w[0], t->w[1], t->w[2]), t->phys = (t->w[3] & 0xFFFFFFu) << 5;
        lock();
        gv_tex *e = t->bytes ? tex_get(t->phys, t->bytes) : NULL;
        t->id = e ? e->id : 0, t->gen = e ? e->gen : 0;   /* (render1-vk138: its texels ride the copy at this generation) */
        /* (render1-vk148) texels the renderer HOLDS at this generation (a receipt) do not ride again: the copy names their id and
         * the store has them. A file set up again (the read set's watch, below), the 77 set-ups of one race's machine file, a
         * course's textures shared by its files: each carried every texture's bytes again */
        const int held = e && (e->ok == e->gen || held_is(e->id, e->gen));
        if (held)
            e->ok = e->gen, gfx_given_counts[10]++;
        unlock();
        t->at = held ? UINT32_MAX : 0u;   /* (0: to ride; set to its place in the copy below) */
        if (t->id && !held)
            texBytes += t->bytes;
        else if (!t->id)
            gfx_given_counts[5]++;
    }
    rng_sort(s.r, s.n);
    uint32_t m = 0;
    for (uint32_t i = 0; i < s.n; i++) {   /* (merged: disjoint, sorted) */
        if (m && s.r[i].lo <= s.r[m - 1].hi) {
            if (s.r[i].hi > s.r[m - 1].hi)
                s.r[m - 1].hi = s.r[i].hi;
        } else {
            s.r[m++] = s.r[i];
        }
    }
    uint64_t total = 16u + 12ull * m + (uint64_t)sizeof(cp_tex) * ntx;
    for (uint32_t i = 0; i < m; i++)
        total += s.r[i].hi - s.r[i].lo;
    total += texBytes;
    uint8_t *buf = NULL;
    uint32_t got = 0;
    if (total < 0x40000000u)
        buf = gfx_tl_buffer(GFX_RUN_HEAD + LOAD_HEAD + (uint32_t)total, &got);
    if (buf && got >= GFX_RUN_HEAD + LOAD_HEAD + total) {
        uint8_t *c = buf + GFX_RUN_HEAD + LOAD_HEAD;
        const uint32_t hd[4] = {COPY_MAGIC, m, ntx, (uint32_t)total};
        memcpy(c, hd, 16);
        const uint64_t own = race_bias();   /* (render1-vk143: the copy's race, for its carried texels' end; the LOAD's head over it) */
        memcpy(buf + GFX_RUN_HEAD, &own, 8);
        uint32_t at = 16u + 12u * m + (uint32_t)sizeof(cp_tex) * ntx;
        for (uint32_t i = 0; i < m; i++) {
            const uint32_t w[3] = {s.r[i].lo, s.r[i].hi - s.r[i].lo, at};
            memcpy(c + 16 + 12u * i, w, 12);
            memcpy(c + at, host(s.r[i].lo), w[1]);
            at += w[1];
        }
        for (uint32_t k = 0; k < ntx; k++) {
            if (!tx[k].id)
                tx[k].at = UINT32_MAX;
            if (tx[k].id && tx[k].at != UINT32_MAX) {
                tx[k].at = at;
                memcpy(c + at, host(SIM_ARENA_RAM + tx[k].phys), tx[k].bytes);
                at += tx[k].bytes;
            }
            memcpy(c + 16 + 12u * m + (uint32_t)sizeof(cp_tex) * k, &tx[k], sizeof(cp_tex));
        }
        *size = (uint32_t)total;
        /* (render1-vk138) the file's own place: the range that holds its header. Not the copy's span: that starts at the game's
         * fixed objects (in the DOL's data), so every file's span covered every earlier file and each set-up dropped every
         * object watched before it (the start monitors' re-pointed objects among them: black monitors) */
        uint32_t fhi = gma + 0x20u;
        for (uint32_t i = 0; i < m; i++)
            if (s.r[i].lo <= gma && gma < s.r[i].hi)
                fhi = s.r[i].hi;
        lock();
        watch_add(tx, ntx, race_bias(), gma, fhi);
        read_set_add(race_bias(), gma, gma, fhi, &w);   /* (render1-vk148: THE READ SET, at the copy's moment) */
        for (uint32_t k = 0; k < ntx; k++) {   /* (render1-vk143: carried until the LOAD is told or the copy dropped: given_carry_end) */
            gv_race *r = tx[k].id && tx[k].at != UINT32_MAX ? table_of(tx[k].phys, 0) : NULL;
            gv_tex *e = r ? tex_find(r, tx[k].phys, tx[k].bytes) : NULL;
            if (e && e->id == tx[k].id)
                e->carry++, e->carry_gen = tx[k].gen, e->carry_bias = race_bias();
        }
        unlock();
        gfx_given_counts[0]++, gfx_given_counts[1] += total;
    } else {
        gfx_tl_buffer_free(buf);
        buf = NULL;
    }
    free(s.r), free(w.r), free(objs), free(tx);
    gfx_given_ns[0] += now_ns() - t0;
    return buf;
}
/* (render1-vk143) the copy's texels carried no more: its LOAD told (flight: in flight in this stream at epoch ep) or the copy dropped */
static void given_carry_end(const uint8_t *b, int fly, uint32_t ep)
{
    uint64_t bias;
    memcpy(&bias, b + GFX_RUN_HEAD, 8);   /* (the copy's race: written at the copy, gfx_given_file_copy) */
    uint32_t hd[4];
    memcpy(hd, b + GFX_RUN_HEAD + LOAD_HEAD, 16);
    if (hd[0] != COPY_MAGIC)
        return;
    const uint8_t *tab = b + GFX_RUN_HEAD + LOAD_HEAD + 16 + 12u * hd[1];
    for (uint32_t k = 0; k < hd[2]; k++) {
        cp_tex x;
        memcpy(&x, tab + (size_t)k * sizeof x, sizeof x);
        gv_race *r = x.id && x.at != UINT32_MAX ? race_of(x.phys >= PRES_PHYS ? SHARED_KEY : bias, 0) : NULL;
        gv_tex *t = r ? tex_find(r, x.phys, x.bytes) : NULL;
        if (!t || t->id != x.id)
            continue;
        if (t->carry)
            t->carry--;
        if (fly && t->gen == x.gen && t->ok != t->gen)
            flight(t, ep);
    }
}
void gfx_given_copy_free(void *copy)
{
    if (!copy)
        return;
    lock();
    given_carry_end((const uint8_t *)copy, 0, 0);
    unlock();
    gfx_tl_buffer_free((uint8_t *)copy), gfx_given_counts[11]++;
}
/* (gfx_fzr_geom.c, the shown race's thread) the copy rides the LOAD by reference: u64 bias, u32 file, u32 shared lo, hi (20 bytes),
 * then the copy. 1: put (the queue owns the buffer now); 0: not (the caller frees it) */
int gfx_given_put_load(void *copy, uint64_t bias, uint32_t gma)
{
    uint8_t *b = (uint8_t *)copy;
    if (!b)
        return 0;
    uint32_t total;
    memcpy(&total, b + GFX_RUN_HEAD + LOAD_HEAD + 12, 4);
    const uint32_t lo = SIM_ARENA_PRES, hi = SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE;
    uint8_t *h = b + GFX_RUN_HEAD;
    memcpy(h, &bias, 8), memcpy(h + 8, &gma, 4), memcpy(h + 12, &lo, 4), memcpy(h + 16, &hi, 4);
    uint32_t hd[4];
    memcpy(hd, b + GFX_RUN_HEAD + LOAD_HEAD, 16);
    const uint8_t *tab = b + GFX_RUN_HEAD + LOAD_HEAD + 16 + 12u * hd[1];
    /* (render1-vk138: its texels' entries, read before the put: the queue owns the buffer after it. render1-vk143: EVERY entry; the
     * first 64 alone left a course file's other textures not in flight, so the next frame's watch gave them all again: a race
     * start's longest watch, 1.6 ms, 218 texels given twice) */
    cp_tex few[64], *tx = hd[2] <= 64u ? few : (cp_tex *)malloc((size_t)hd[2] * sizeof(cp_tex));
    const uint32_t n = tx ? hd[2] : 0u;
    if (n)
        memcpy(tx, tab, n * sizeof(cp_tex));
    if (!gfx_fzr_put_ref(GFX_FZR_GEOM, 1u, b, LOAD_HEAD + total)) {
        if (tx != few)
            free(tx);
        return 0;
    }
    lock();   /* (render1-vk138) the copy's texels are in flight in this stream at their generation */
    {   /* (render1-vk151) its read set's copy is the renderer's now: compared from here only where it is drawn */
        gv_race *fr = race_of(in_pres(gma) ? SHARED_KEY : bias, 0);
        for (uint32_t i = 0; fr && i < fr->fn; i++)
            if (fr->f[i].gma == gma) {
                fr->f[i].told = 1, fr->f[i].drawn = 0;
                break;
            }
    }
    const uint32_t ep = stream_ep();
    for (uint32_t k = 0; k < n; k++) {
        gv_race *r = tx[k].id && tx[k].at != UINT32_MAX ? race_of(tx[k].phys >= PRES_PHYS ? SHARED_KEY : bias, 0) : NULL;
        gv_tex *t = r ? tex_find(r, tx[k].phys, tx[k].bytes) : NULL;
        if (!t || t->id != tx[k].id)
            continue;
        if (t->carry)   /* (render1-vk143: carried no more, in flight now) */
            t->carry--;
        if (t->gen == tx[k].gen && t->ok != t->gen)
            flight(t, ep);
    }
    unlock();
    if (tx != few)
        free(tx);
    return 1;
}

/* ---- A RACE's FRAME START: its files' texture objects asked (the game's own memory, at its own time) ---- */
/* (locked) an object's texels' entry (cached in the object while its id stands) */
static gv_tex *obj_tex(gv_obj *o, uint32_t phys, uint32_t bytes)
{
    if (!o->id)
        return NULL;
    if (o->tt && o->ti && o->ti <= o->tt->tn && o->tt->t[o->ti - 1u].id == o->id)
        return &o->tt->t[o->ti - 1u];
    gv_race *tt = table_of(phys, 0);
    gv_tex *t = tt ? tex_find(tt, phys, bytes) : NULL;
    if (!t || t->id != o->id)
        return NULL;
    o->tt = tt, o->ti = (uint32_t)(t - tt->t) + 1u;
    return t;
}
/* (locked) 1: put this object's words again (not held by the renderer, not in flight in this stream) */
static int obj_must(gv_obj *o, uint32_t ep)
{
    if (o->ok)
        return 0;
    if (gfx_given_held && __atomic_load_n(&gfx_given_held[aurora_given_obj_slot(o->key)], __ATOMIC_ACQUIRE) ==
                              aurora_given_obj_receipt(o->key, o->w, o->id)) {
        o->ok = 1;
        return 0;
    }
    if (o->fl_ep == ep && ep && (!gfx_given_held || (o->fl_fence & BG_FLIGHT) || !gfx_fence_passed(o->fl_fence)))
        return 0;
    gfx_given_counts[14]++;
    return 1;
}
/* (the shown race's frame start) the deaths told: the ids whose memory died since (op 6 GONE: u32 count, the ids) */
static void gone_tell(void)
{
    lock();
    uint32_t *ids = s_gone, n = s_gone_n;
    s_gone = NULL, s_gone_n = s_gone_cap = 0;
    unlock();
    if (!n)
        return;
    for (uint32_t at = 0; at < n;) {   /* (in packets of at most 64k ids) */
        const uint32_t k = n - at < 65536u ? n - at : 65536u;
        if (!gfx_fzr_put_pair(GFX_FZR_GEOM, OP_GONE, &k, 4, ids + at, 4u * k)) {
            lock();   /* (not put: told at the next frame start) */
            for (uint32_t i = at; i < n; i++)
                gone_add(ids[i]);
            unlock();
            break;
        }
        gfx_given_counts[15] += k, at += k;
    }
    free(ids);
}
/* (render1-vk148) A RACE BEHIND's FLIGHTS by the layer frame each rode (given_fence): 0 still on its way (the frame being made), 1 laid
 * (gfx_layer_laid: that frame went into the shown stream), 2 left out (any frame before the one being made and not laid, another layer,
 * or `final`: the race shown now and its frame not laid). (render1-vk156) A layer sends only its NEWEST whole frame (gfx_dev.c
 * gfx_layer_send: l->b[l->whole]); a whole frame not laid by the time the next one is begun may never be: what the next one asks is given
 * again in it. Counted "still on its way" until a NEWER one was whole, a lobby's race cut to at its next whole frame laid that frame
 * with its HUD's six textures given only in the frame before it, never laid: 36 FAILED binds at every lobby start (session 5's jo9) */
static int bg_state(uint64_t fence, int layer, uint32_t frames, uint64_t laid, int final)
{
    const uint32_t g = (uint32_t)fence, s = (uint32_t)(laid >> 32), mask = (uint32_t)laid;
    if (!layer || (int)(fence >> 40 & 0xFFu) != layer)
        return 2;
    if (g <= s && s - g < 32u && ((mask >> (s - g)) & 1u))
        return 1;
    if (final || g <= frames)
        return 2;
    return 0;
}
unsigned long long gfx_given_bg[3];   /* (render1-vk148) a race behind's flights: laid, left out (given again), resolves run */
/* (locked) the flights of race r (in its own table and the presentation part's) resolved by its layer's frames */
static void bg_resolve(gv_race *r, int final)
{
    const int layer = final ? r->bg_layer : (gfx_background ? gfx_layer : 0);
    if (!final && !r->bg_pending && layer == r->bg_layer)
        return;
    const uint64_t laid = layer ? gfx_layer_laid(layer) : 0;
    const uint32_t frames = layer ? (uint32_t)gfx_layer_frames(layer) : 0;
    uint32_t left = 0;
    gfx_given_bg[2]++;
    for (int pass = 0; pass < 2; pass++) {
        gv_race *x = pass ? race_of(SHARED_KEY, 0) : r;
        if (!x)
            continue;
        for (uint32_t i = 0; i < x->tn; i++) {
            gv_tex *t = &x->t[i];
            if (t->fl_ep != r->ep || !r->ep || !(t->fl_fence & BG_FLIGHT))
                continue;
            const int st = bg_state(t->fl_fence, layer, frames, laid, final);
            if (st == 0)
                left++;
            else if (st == 1)
                t->fl_fence = t->fl_laid = gfx_fence(), gfx_given_bg[0]++;   /* (in the shown stream now: fenced from here) */
            else
                t->fl_ep = 0, gfx_given_bg[1]++;   /* (its frame never laid: given again at its next ask) */
        }
        for (uint32_t i = 0; i < x->on; i++) {
            gv_obj *o = &x->o[i];
            if (o->fl_ep != r->ep || !r->ep || !(o->fl_fence & BG_FLIGHT))
                continue;
            const int st = bg_state(o->fl_fence, layer, frames, laid, final);
            if (st == 0)
                left++;
            else if (st == 1)
                o->fl_fence = gfx_fence(), gfx_given_bg[0]++;
            else
                o->fl_ep = 0, gfx_given_bg[1]++;
        }
    }
    r->bg_pending = left, r->bg_layer = final ? 0 : layer;
}
/* (locked; render1-vk156) A RACE SHOWN FROM BEHIND IN THE MIDDLE OF ITS FRAME (a cut: its frame start ran behind, its draws after the
 * cut are the shown stream's): its flights behind are resolved for good at its first ask as the race shown (laid: fenced in the shown
 * stream; not laid: given again now), not at its next frame start: until then a flight riding a layer frame that is never laid held
 * back the give its rows in the cut's frame needed. The frame start's own resolve then finds it done (was_bg 0) */
static void shown_from_behind(void)
{
    if (gfx_background)
        return;
    gv_race *own = race_of(race_bias(), 0);
    if (own && own->was_bg)
        bg_resolve(own, 1), own->was_bg = 0;
}
/* (render1-vk148) THE ONE WATCH: a renderer's copy is TRUE while its file's READ SET (walk: every byte the decode read and draws by,
 * but for the colours each row carries and the object words the object watch asks) holds what it held when the copy was taken. At each
 * race's frame start (its own thread: every race's, a race behind with no layer too: its copies not told yet must be true when the
 * shown race tells them), its files' read sets (the presentation part's by the race shown) are compared with memory; a file whose read
 * set moved is SET UP AGAIN for the renderer (sim_rules_geom.c sim_geom_set_up_again: a new copy now, while it is true; told as a free
 * and a load in order, or, its LOAD not told yet, in the old copy's place). Whatever the game writes into a file after its set-up, by
 * whatever function: the machines' parts bound to their paint and common textures (fn_800713E0 / fn_800712E4, which had a rule row
 * each), and the next kind nobody has listed. The cost a frame is the read sets' compare (their bytes: the window's line); a file set
 * up again costs its copy and its decode, said by a line (its place, the kind of record, the byte) for the first 48 */
unsigned long long gfx_given_again[5];   /* told files set up again, copies made again before their LOAD, files not known (their read sets
                                          * dropped), copies made again at their telling, the read set's bytes kept now */
static unsigned s_again_said;
/* a file whose read set moved (at `where`, the kind of record, the byte before and now): set up again (sim_geom_set_up_again) */
static void again_hit(uint64_t tb, uint32_t gma, uint32_t where, uint32_t kind, uint8_t was, uint8_t now, uint64_t bias, const char *at)
{
    const int how = sim_geom_set_up_again(gma);   /* (0 not known, 1 its LOAD not told yet: the copy replaced, 2 told) */
    if (how == 0) {   /* (a file the table no longer holds: its read set and objects go) */
        gfx_given_file_gone(tb == SHARED_KEY ? bias : tb, gma);
        gfx_given_again[2]++;
        return;
    }
    gfx_given_again[how == 2 ? 0 : 1]++;
    static uint32_t ring[64], rn;   /* (a file set up again a second time lately: said apart, its first 48) */
    int again = 0;
    for (unsigned k = 0; k < 64; k++)
        again |= ring[k] == gma;
    ring[rn++ & 63u] = gma;
    static unsigned s_again2;
    if (again ? s_again2++ < 48 : s_again_said++ < 48)
        fprintf(stderr, "gfx: (render1-vk148) THE READ SET moved%s: file %08x of %s%s: %s at %08x (+%x from the file) %02x -> %02x: %s\n",
                again ? " AGAIN (set up again lately)" : "", gma, gfx_background ? "a race behind" : "the race shown", at,
                rs_kind[kind < RS_KINDS ? kind : 0], where, where - gma, was, now,
                how == 2 ? "set up again (a free and a load told in order)" : "its copy taken again before its load is told");
}
/* (render1-vk151) A FILE DRAWN (sim_rules_geom.c's model entry, gfx_fzr_geom.c's rows: a model of it drawn on this thread): its table's
 * frame stamped; a told file not drawn in the last two frames (or never since its LOAD) is compared NOW, at its first draw, before its
 * rows: what moved while nobody drew it is set up again before anything draws by it (its free and load told ahead of the row). The
 * frame start then compares it while it is drawn. Its time is the watch's (added to this thread's next frame start) */
unsigned long long gfx_given_first[3];   /* first draws compared, of them set up again, models of no file known */
static __thread uint32_t s_dr_model;
static __thread uint64_t s_dr_ep, s_dr_ns;
static void ix_sort(const gv_file *f, uint32_t *x, uint32_t n)
{
    static const uint32_t gaps[] = {701, 301, 132, 57, 23, 10, 4, 1};
    for (unsigned g = 0; g < sizeof gaps / sizeof gaps[0]; g++)
        for (uint32_t i = gaps[g]; i < n; i++) {
            const uint32_t v = x[i];
            uint32_t j = i;
            for (; j >= gaps[g] && f[x[j - gaps[g]]].gma > f[v].gma; j -= gaps[g])
                x[j] = x[j - gaps[g]];
            x[j] = v;
        }
}
/* (locked; shopfix-1) whether file f holds `guest`: in the range that holds its header, or in one of its read set's ranges (a model's
 * words are in it: walk's RS_MODEL); the ranges are sorted by their start */
static int file_holds(const gv_file *f, uint32_t guest)
{
    if (guest >= f->flo && guest < f->fhi)
        return 1;
    uint32_t lo = 0, hi = f->n;   /* (the first range starting past `guest`) */
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2u;
        if (f->r[3 * mid] <= guest)
            lo = mid + 1u;
        else
            hi = mid;
    }
    return lo && guest - f->r[3 * (lo - 1u)] < f->r[3 * (lo - 1u) + 1];
}
/* (locked) the file that holds a model: the one whose header is the nearest at or below `guest` when it holds it (a model lies after
 * its file's header, before the next file's: the disc's files as the loader lays them), else (shopfix-1) the file whose read set
 * holds it: the loader of the select screens and the Customize's parts lays a file's header AFTER its models, so the nearest header
 * below was another file's, the drawn file was never stamped drawn, and its read set was never compared again once told: the texture
 * objects the game writes into its layer records after the copy were never seen (the shop's parts drawn with no texture) */
static gv_file *file_of(gv_race *r, uint32_t guest)
{
    if (r->ixver != s_fver || r->ixn != r->fn) {
        if (r->ixcap < r->fn) {
            uint32_t *g = (uint32_t *)realloc(r->ix, (size_t)r->fn * 4u);
            if (!g)
                return NULL;
            r->ix = g, r->ixcap = r->fn;
        }
        for (uint32_t i = 0; i < r->fn; i++)
            r->ix[i] = i;
        ix_sort(r->f, r->ix, r->fn);
        r->ixn = r->fn, r->ixver = s_fver;
    }
    uint32_t lo = 0, hi = r->ixn;   /* (the first whose header is past `guest`) */
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2u;
        if (r->f[r->ix[mid]].gma <= guest)
            lo = mid + 1u;
        else
            hi = mid;
    }
    if (lo) {
        gv_file *f = &r->f[r->ix[lo - 1u]];
        if (guest - f->gma < 0x01000000u && file_holds(f, guest))
            return f;
    }
    for (uint32_t i = 0; i < r->fn; i++)
        if (file_holds(&r->f[i], guest))
            return &r->f[i];
    return NULL;
}
/* (world-s2, gfx_fzr_world.c) the file a model is in (its header's guest address; 0: none known): the held course names one model
 * of each file to gfx_given_drawn a frame, as the DOL renderer's entries named every model they drew */
uint32_t gfx_given_file_at(uint32_t model)
{
    const uint64_t bias = race_bias();
    lock();
    gv_race *r = race_of(in_pres(model) ? SHARED_KEY : bias, 0);
    gv_file *f = r ? file_of(r, model) : NULL;
    const uint32_t g = f ? f->gma : 0u;
    unlock();
    return g;
}
void gfx_given_drawn(uint32_t model)
{
    if (sim_on_worker || (gfx_background && !gfx_layer) || !((gfx_fzr_parts() >> GFX_FZR_GEOM) & 1u))
        return;
    const uint64_t ep = gfx_given_epoch;
    if (model == s_dr_model && ep == s_dr_ep)
        return;
    s_dr_model = model, s_dr_ep = ep;
    const uint64_t t0 = now_ns(), bias = race_bias();
    uint32_t gma = 0, where = 0, kind = 0;
    uint8_t was = 0, now = 0;
    uint64_t tb = 0;
    lock();
    tb = in_pres(model) ? SHARED_KEY : bias;
    gv_race *r = race_of(tb, 0);
    gv_file *f = r ? file_of(r, model) : NULL;
    if (!f)
        gfx_given_first[2]++;
    else if (f->drawn != r->frame) {
        if (f->told && (!f->drawn || r->frame - f->drawn > 2u)) {
            gfx_given_first[0]++;
            const int k = read_set_differs(f, &where);
            if (k >= 0) {
                uint32_t at = 0;
                for (int j = 0; j < k; j++)
                    at += f->r[3 * j + 1];
                gma = f->gma, kind = f->r[3 * k + 2], was = f->snap[at + (where - f->r[3 * k])], now = *host(where);
            }
        }
        f->drawn = r->frame;
    }
    unlock();
    if (gma)
        gfx_given_first[1]++, again_hit(tb, gma, where, kind, was, now, bias, " (at its first draw)");
    s_dr_ns += now_ns() - t0;
}
static void read_sets_check(uint64_t bias, uint32_t work[8])
{
    enum { MOST = 64 };
    struct { uint64_t tb; uint32_t gma, where, kind; uint8_t was, now; } hit[MOST];
    uint32_t nh = 0;
    lock();
    for (int pass = 0; pass < 2 && nh < MOST; pass++) {
        if (pass == 1 && gfx_background)
            break;
        gv_race *r = race_of(pass ? SHARED_KEY : bias, 0);
        if (!r)
            continue;
        for (uint32_t i = 0; i < r->fn && nh < MOST; i++) {
            gv_file *f = &r->f[i];
            uint32_t where = 0;
            /* (render1-vk151) THE COMPARE BELONGS TO WHAT IS DRAWN: a told file is compared here only if it was drawn in this table's
             * last two frames; one not drawn since is compared at its first draw (gfx_given_drawn); one not told yet, here every
             * frame start until it is (its race's thread keeps it true for the shown race's telling) */
            if (f->told && !(f->drawn && r->frame - f->drawn <= 2u))
                continue;
            work[5]++;
            for (uint32_t k = 0; k < f->n; k++)
                work[6] += f->r[3 * k + 1];
            const int k = read_set_differs(f, &where);
            if (k < 0)
                continue;
            uint32_t at = 0;
            for (int j = 0; j < k; j++)
                at += f->r[3 * j + 1];
            hit[nh].tb = pass ? SHARED_KEY : bias, hit[nh].gma = f->gma, hit[nh].where = where, hit[nh].kind = f->r[3 * k + 2];
            hit[nh].was = f->snap[at + (where - f->r[3 * k])], hit[nh].now = *host(where);
            nh++;
        }
    }
    gfx_given_again[4] = s_rs_bytes;
    unlock();
    sim_geom_checked();   /* (this race's copies not told yet are true now: the shown race may tell them) */
    for (uint32_t i = 0; i < nh; i++)
        work[7]++, again_hit(hit[i].tb, hit[i].gma, hit[i].where, hit[i].kind, hit[i].was, hit[i].now, bias, "");
}
/* (render1-vk148, gfx_fzr_geom.c's told: the LOAD about to be told on the shown race's thread) the copy TRUE AT ITS TELLING: a file of
 * this race's own memory or the presentation part whose read set moved since its copy (a set-up, a late write, the rows in the same
 * frame) is copied again now. A race behind's file is not read here (its own thread keeps its copy true: read_sets_check) */
void *gfx_given_load_true(uint64_t bias, uint32_t gma, void *copy)
{
    if (sim_on_worker || (bias != race_bias() && !in_pres(gma)))
        return copy;
    lock();
    gv_race *r = race_of(in_pres(gma) ? SHARED_KEY : bias, 0);
    int moved = 0;
    for (uint32_t i = 0; r && i < r->fn; i++)
        if (r->f[i].gma == gma) {
            uint32_t where;
            moved = read_set_differs(&r->f[i], &where) >= 0;
            break;
        }
    unlock();
    if (!moved)
        return copy;
    uint32_t size = 0;
    void *fresh = gfx_given_file_copy(gma, &size);
    if (!fresh)
        return copy;
    gfx_given_copy_free(copy);
    gfx_given_again[3]++;
    return fresh;
}
/* (render1-vk143) THE WATCH's COST a frame, by window of 600 of its frames (every race's): mean, p99, the most, and the worst frame's
 * work (objects read, changed, texels put and their bytes, words put); under the lock */
static struct { uint64_t n, sum, top[7]; uint32_t frame0; uint64_t worst; uint32_t w[8]; uint64_t wb, rs, dr, rsTop, drTop; } s_win;
static unsigned long long s_watch_frames;
static void given_watch_window(uint64_t ns, const uint32_t w[8], uint64_t wb, uint64_t rs, uint64_t dr)
{
    lock();
    s_win.n++, s_win.sum += ns, s_watch_frames++;
    s_win.rs += rs, s_win.dr += dr;   /* (render1-vk151: the read sets at the frame start; the compares at first draws) */
    if (rs > s_win.rsTop)
        s_win.rsTop = rs;
    if (dr > s_win.drTop)
        s_win.drTop = dr;
    for (int i = 0; i < 7; i++)
        if (ns > s_win.top[i]) {
            for (int k = 6; k > i; k--)
                s_win.top[k] = s_win.top[k - 1];
            s_win.top[i] = ns;
            break;
        }
    if (ns >= s_win.worst)
        s_win.worst = ns, memcpy(s_win.w, w, sizeof s_win.w), s_win.wb = wb;
    static unsigned s_over;
    if (ns > 300000u && s_over++ < 48)
        fprintf(stderr, "gfx: (render1-vk143) THE WATCH over 0.3 ms at its frame %llu (%s): %.3f ms: objects read %u, changed %u, texels put %u "
                "(%.2f MB), words put %u; (render1-vk148) the read sets compared %u (%u KB), files set up again %u\n", s_watch_frames,
                gfx_background ? "a race behind" : "the race shown", ns / 1e6, w[0], w[1], w[2], wb / 1e6, w[3], w[5], w[6] >> 10, w[7]);
    if (s_win.n == 600) {
        fprintf(stderr, "gfx: (render1-vk143) THE WATCH, frames %llu..%llu (every race's): mean %.3f ms, p99 %.3f, the most %.3f (its work: objects "
                "read %u, changed %u, texels put %u (%.2f MB), words put %u, the ranges written applied %u; (render1-vk148) the read sets compared %u "
                "(%u KB), files set up again %u); (render1-vk151) of the mean: the read sets at the frame start %.3f ms (the most %.3f), at first "
                "draws %.3f ms (the most %.3f)\n", s_watch_frames - 599, s_watch_frames, s_win.sum / 600e6, s_win.top[6] / 1e6, s_win.top[0] / 1e6,
                s_win.w[0], s_win.w[1], s_win.w[2], s_win.wb / 1e6, s_win.w[3], s_win.w[4], s_win.w[5], s_win.w[6] >> 10, s_win.w[7],
                s_win.rs / 600e6, s_win.rsTop / 1e6, s_win.dr / 600e6, s_win.drTop / 1e6);
        memset(&s_win, 0, sizeof s_win);
    }
    unlock();
}
void sim_geom_shown_frame(void);   /* sim_rules_geom.c */
void gfx_given_frame(void)
{
    if (sim_on_worker || !((gfx_fzr_parts() >> GFX_FZR_GEOM) & 1u))
        return;
    if (!gfx_background)
        sim_geom_shown_frame();   /* (render1-vk167: a shown frame's share of the races behind's files told: sim_rules_geom.c) */
    const uint64_t t0 = now_ns();
    const uint64_t bias = race_bias();
    uint32_t ep = 0, work[8] = {0};   /* (render1-vk143: read, changed, texels put, words put, applies; render1-vk148: [5] read sets
                                        * compared, [6] their bytes, [7] files set up again) */
    uint64_t workBytes = 0;
    lock();
    gfx_given_epoch++;   /* (every map's id asked again once a frame: what is not held is given again) */
    {   /* (render1-vk138) THIS STREAM's EPOCH: new at a loss only (gfx_given_stream_broke). (render1-vk148) A race behind's flights ride
         * its layer frames and are resolved by them here (bg_resolve: laid, or left out and given again), and once more, for good, at
         * its first frame shown: what its last frames behind put is in flight only if their frame was laid */
        gv_race *own = race_of(bias, 1);
        if (own) {
            const int bg = gfx_background != 0;
            if (!own->ep)
                own->ep = ++s_ep_serial;
            if (bg || own->was_bg)
                bg_resolve(own, !bg);
            own->was_bg = bg, ep = own->ep;
            own->frame++;   /* (render1-vk151: its files' draws are stamped by it) */
        }
        gv_race *sh = gfx_background ? NULL : race_of(SHARED_KEY, 0);
        if (sh)
            sh->frame++;   /* (the presentation part's files: by the race shown's frames) */
    }
    unlock();
    const uint64_t t_rs = now_ns();
    read_sets_check(bias, work);   /* (render1-vk148: THE ONE WATCH's read sets, every race's but a worker's) */
    const uint64_t rs_ns = now_ns() - t_rs, dr_ns = s_dr_ns;   /* (render1-vk151: the read sets' share; the first draws' since) */
    s_dr_ns = 0;
    if (!gfx_background)
        gone_tell();
    if (gfx_background && !gfx_layer) {   /* (its stream reaches no one: nothing given) */
        given_watch_window(now_ns() - t0 + dr_ns, work, 0, rs_ns, dr_ns);
        return;
    }
    for (int pass = 0; pass < 2; pass++) {   /* (the race's own table; then the presentation part's, by the shown race) */
        if (pass == 1 && gfx_background)
            break;
        lock();
        gv_race *r = race_of(pass ? SHARED_KEY : bias, 0);
        if (!r || !r->on) {
            unlock();
            continue;
        }
        gv_race *tr = race_of(bias, 0), *ts = race_of(SHARED_KEY, 0);
        work[4] += (tr && tr->pn) + (ts && ts->pn);
        if (tr && tr->pn)
            apply(tr);
        if (ts && ts->pn)
            apply(ts);
        work[0] += r->on;
        for (uint32_t i = 0; i < r->on; i++) {
            gv_obj *o = &r->o[i];
            const uint8_t *p = host(o->obj);
            uint32_t w[4];
            for (int k = 0; k < 4; k++)
                w[k] = be32(p + 4 * k);
            const int changed = memcmp(w, o->w, 16) != 0;
            if (!changed && o->ok && o->tt && o->ti && o->ti <= o->tt->tn && o->tt->t[o->ti - 1u].id == o->id &&
                o->tt->t[o->ti - 1u].ok == o->tt->t[o->ti - 1u].gen)
                continue;   /* (render1-vk143: its words as given, held; its texels held at their generation: nothing to ask) */
            const uint32_t phys = (w[3] & 0xFFFFFFu) << 5;
            /* (render1-vk143) the texels' size worked out only when the words moved or no entry is cached: the levels' walk was most
             * of a held object's cost while its receipt was still on its way */
            const int cached = !changed && o->tt && o->ti && o->ti <= o->tt->tn && o->tt->t[o->ti - 1u].id == o->id;
            const uint32_t bytes = cached ? o->tt->t[o->ti - 1u].bytes : gfx_given_tex_bytes(w[0], w[1], w[2]);
            if (changed) {
                work[1]++;
                gv_tex *n = bytes ? tex_get(phys, bytes) : NULL;
                memcpy(o->w, w, 16);
                o->id = n ? n->id : 0, o->ok = 0, o->fl_ep = 0, o->tt = NULL, o->ti = 0;
                if (!o->id)
                    gfx_given_counts[9]++;
                gfx_given_counts[4]++;
            }
            gv_tex *t = obj_tex(o, phys, bytes);
            /* (render1-vk143) texels a file's copy carries, its LOAD not told yet (told at this race's first draw, after this frame
             * start: a race readied behind its cover, shown now): they go with the LOAD. Given here first, every such texture went
             * twice: a menu's first shown frame's watch, 1.9 ms, 266 texels (3.5 MB) */
            const int carried = t && t->carry && t->carry_gen == t->gen && t->carry_bias == bias;
            s_asker = 2;
            const int give = t && !carried && must_give(t, ep), put = changed || obj_must(o, ep);
            if (!give && !put)
                continue;
            const uint64_t key = o->key;
            const uint32_t obj = o->obj, id = o->id, gen = t ? t->gen : 0;
            if (give)
                flight(t, ep);
            if (put)
                {
                o->fl_ep = ep, o->fl_fence = given_fence();
                if (o->fl_fence & BG_FLIGHT)
                    bg_made();
            }
            unlock();   /* (the puts outside the lock: a put may flush the run, which reads nothing of these tables) */
            if (give && !put_texels(id, phys, bytes, gen))
                flight_undo(phys, bytes, id, ep);
            if (give)
                work[2]++, workBytes += bytes;
            work[3] += put != 0;
            int put_ok = 1;
            if (put) {
                uint8_t m[8 + 4 + 16 + 4];
                memcpy(m, &key, 8), memcpy(m + 8, &obj, 4), memcpy(m + 12, w, 16), memcpy(m + 28, &id, 4);
                put_ok = gfx_fzr_put_pair(GFX_FZR_GEOM, OP_TEX, m, sizeof m, NULL, 0);
            }
            lock();
            r = race_of(pass ? SHARED_KEY : bias, 0);
            if (!r)
                break;
            if (!put_ok && i < r->on && r->o[i].key == key)
                r->o[i].fl_ep = 0;
        }
        if (r)
            gfx_given_counts[6] = r->on;
        unlock();
    }
    const uint64_t ns = now_ns() - t0 + dr_ns;
    gfx_given_ns[1] += ns;
    if (ns > gfx_given_ns[3])
        gfx_given_ns[3] = ns;
    given_watch_window(ns, work, workBytes, rs_ns, dr_ns);
}

/* (gfx_fzr.c, a loss in this race's stream) what it put may not arrive: a new epoch, so nothing in flight in it is trusted */
void gfx_given_stream_broke(void)
{
    lock();
    gv_race *r = race_of(race_bias(), 0);
    if (r)
        r->ep = ++s_ep_serial;
    unlock();
}
/* ---- DEATHS (render1-vk138: no-late-reads.md's second half) ----
 * A RACE's MEMORY CLOSED (sim_rules_geom.c sim_geom_arena_gone): its tables go and every id given of its memory is told gone (op 6, at
 * the shown race's next frame start: the renderer lets them go). The renderer hears its files' frees (their FREE packets, in order). */
void gfx_given_gone(uint64_t bias)
{
    lock();
    gv_race *r = race_of(bias, 0);
    if (r) {
        for (uint32_t i = 0; i < r->tn; i++)
            gone_add(r->t[i].id);
        for (uint32_t i = 0; i < r->fn; i++)
            file_drop(&r->f[i]);
        free(r->t), free(r->o), free(r->hx), free(r->f), free(r->ix);
        memset(r, 0, sizeof *r);
        s_fver++;
    }
    unlock();
    gfx_given_counts[8]++;
}
/* A RANGE GIVEN BACK (sim_rules_geom.c sim_rule_heap_made: a heap made over guest [lo, hi) of the race at `bias`, or of the presentation
 * part): every texel range given that touches it, and every watched object in it or of a file in it, go; the ids are told gone */
unsigned long long gfx_given_range_ids;
void gfx_given_range_gone(uint64_t bias, uint32_t lo, uint32_t hi)
{
    if (lo < SIM_ARENA_RAM)
        return;
    const uint32_t plo = lo - SIM_ARENA_RAM, phi = hi - SIM_ARENA_RAM;
    lock();
    gv_race *r = race_of(in_pres(lo) ? SHARED_KEY : bias, 0);
    if (r) {
        if (r->pn)
            apply(r);
        uint32_t n = 0;
        for (uint32_t i = 0; i < r->tn; i++) {
            if (r->t[i].phys < phi && r->t[i].phys + r->t[i].bytes > plo) {
                gone_add(r->t[i].id), gfx_given_range_ids++;
                continue;
            }
            r->t[n++] = r->t[i];
        }
        if (n != r->tn) {
            r->tn = n;
            hx_build(r);
        }
        for (uint32_t i = 0; i < r->on;) {
            const gv_obj *o = &r->o[i];
            if ((o->obj >= lo && o->obj < hi) || (o->file_lo < hi && lo < o->file_hi))
                r->o[i] = r->o[--r->on];
            else
                i++;
        }
        for (uint32_t i = 0; i < r->fn;) {   /* (render1-vk148: the read sets of the files in it) */
            if (r->f[i].flo < hi && lo < r->f[i].fhi)
                file_drop(&r->f[i]), r->f[i] = r->f[--r->fn], s_fver++;
            else
                i++;
        }
    }
    unlock();
}
/* A FILE FREED (sim_rules_geom.c, at its free or its race's memory closed: the file at `gma` of the race at `bias`, or of the
 * presentation part): its objects leave the watch (they name memory that is dead now) */
void gfx_given_file_gone(uint64_t bias, uint32_t gma)
{
    lock();
    gv_race *r = race_of(in_pres(gma) ? SHARED_KEY : bias, 0);
    if (r) {
        for (uint32_t i = 0; i < r->on;) {
            if (r->o[i].file_lo <= gma && gma < r->o[i].file_hi)
                r->o[i] = r->o[--r->on];
            else
                i++;
        }
        for (uint32_t i = 0; i < r->fn;) {   /* (render1-vk148: its read set) */
            if (r->f[i].gma == gma)
                file_drop(&r->f[i]), r->f[i] = r->f[--r->fn], s_fver++;
            else
                i++;
        }
    }
    unlock();
}

void gfx_given_line(void)
{
    const unsigned long long *c = gfx_given_counts;
    fprintf(stderr,
            "gfx: (render1-vk133) given to the renderer (no-late-reads.md): model files copied %llu (%.1f MB, %llu dropped untold), texels given %llu "
            "(%.1f MB), ids %llu, kit objects changed %llu (words naming no texture %llu), watched now %llu, texels not given (a palette, "
            "outside the committed parts) %llu, race memories closed %llu; the game thread's time: file copies %.2f ms in all, frame watches "
            "%.2f ms in all (the most %.1f us), the rows' texels %.2f ms\n",
            c[0], c[1] / 1e6, c[11], c[2], c[3] / 1e6, c[7], c[4], c[9], c[6], c[5], c[8], gfx_given_ns[0] / 1e6, gfx_given_ns[1] / 1e6,
            gfx_given_ns[3] / 1e3, gfx_given_ns[2] / 1e6);
    fprintf(stderr,
            "gfx: (render1-vk138) THE RECEIPTS (no-late-reads.md): %s; given again, not held (in flight in another stream, or an epoch "
            "before) %llu; objects given again, not held %llu; ids told gone %llu; GIVEN AND NEVER RECEIVED %llu%s\n",
            gfx_given_held ? "the renderer's table read" : "NO TABLE (an Aurora without aurora_present_given_held)", c[12], c[14], c[15],
            c[13], c[13] ? " FAILURE" : "");
    extern unsigned long long sim_geom_worker_files[2], sim_geom_heaps_made[2];   /* sim_rules_geom.c */
    fprintf(stderr, "gfx: (render1-vk138) DEATHS TOLD: heaps made over game memory %llu (model files they freed %llu, texel ranges given "
            "of them told gone %llu), races' memories closed %llu\n", sim_geom_heaps_made[0], sim_geom_heaps_made[1], gfx_given_range_ids, c[8]);
    fprintf(stderr, "gfx: (render1-vk148) THE ONE WATCH (no-late-reads.md): read sets kept now %llu bytes (%llu made in all); files whose read "
            "set moved, SET UP AGAIN: told %llu, before their load %llu, at their telling %llu (files not known %llu); texels a copy did not carry "
            "(the renderer held them) %llu; a race behind's flights: laid %llu, left out with their frame (given again) %llu, resolves %llu; (render1-vk158) "
            "moved to the frame they landed in: texels %llu, objects %llu\n",
            gfx_given_again[4], s_rs_files, gfx_given_again[0], gfx_given_again[1], gfx_given_again[3], gfx_given_again[2], c[10], gfx_given_bg[0],
            gfx_given_bg[1], gfx_given_bg[2], gfx_given_landed_n[0], gfx_given_landed_n[1]);
    extern unsigned long long sim_geom_lazy[2];   /* sim_rules_geom.c (render1-vk151) */
    fprintf(stderr, "gfx: (render1-vk151) THE WATCH BY WHAT IS DRAWN: files compared at their first draw after a gap %llu (set up again there "
            "%llu; models of no file known %llu); copies taken after the set-up (once, at the race's next frame start or the LOAD's telling) "
            "%llu, files freed before their copy was due %llu\n", gfx_given_first[0], gfx_given_first[1], gfx_given_first[2], sim_geom_lazy[0],
            sim_geom_lazy[1]);
    fprintf(stderr, "gfx: (render1-vk138) a sim worker's model files (the replay's front edge, a rollback job: its own memory, never drawn, "
            "never told): loads %llu, frees %llu\n", sim_geom_worker_files[0], sim_geom_worker_files[1]);
}
