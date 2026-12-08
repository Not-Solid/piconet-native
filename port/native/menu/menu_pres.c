/* menu_pres.c: presentation memory (menu_pres.h), in zones. Each zone's heap is the game's own kind: its SDK
 * allocator's heap array (0x801A6744, {size, free, allocated} each), its count (0x801A6740), its arena bounds
 * (0x801A673C, 0x801A6738) and the current heap (0x801A6410, which the game's allocation hook fn_80071C64 and free
 * hook fn_80071C8C use) are five words; pres_enter puts the zone's in their place (an array of one heap at the zone's
 * base, made by the game's own OSCreateHeap fn_80008FB0) and pres_leave puts the game's back. This is what the SDK's
 * own context switch does (fn_8000951C / fn_800095A4 with lbl_801A6730, unused by the game); doing it here leaves that
 * word alone.
 *
 * The part is one block shared by every arena (sim_arena.h), so a zone's cells and its five words (kept here) are the
 * same whichever instance runs. Which zone pres_enter takes follows who runs (app/README-instances.md, "zones"):
 *   - the Garage's instance: the garage zone (its stand, thumbnails, previews, the swap's models, its common textures);
 *   - a race: its lease (what the menu makes inside that race and what dies with it: the emblems' shells, the swap's
 *     pilot). A lease is made anew when another race (or the same one after a reset in place: its epoch) first enters
 *     it, so nothing of a race that is gone is ever found there;
 *   - without instances (gfxrun): the menu zone, as before zones.
 * pres_alloc and pres_free are the menu zone's: the process's own blocks (the Garage's containers, the thumbnails'
 * pictures, the course switch's kept picture), never a race's.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "sim_image.h"
#include "sim_arena.h"
#include "menu_pres.h"
#include "menu_inst.h"
#include "gfx.h"

extern uint32_t fn_80008FB0(uint32_t start, uint32_t end);   /* OSCreateHeap: the heap's number, -1 when none is free */
extern void *fn_80009830(int32_t heap, int32_t size);         /* OSAllocFromHeap */
extern unsigned int fn_80008E5C(uint32_t heap, uint32_t addr);  /* OSFreeToHeap */
/* the app's instances (app_races.c): weak, so a program without them (gfxrun) has the menu zone alone */
__attribute__((weak)) uint32_t app_inst_now(void);
__attribute__((weak)) int app_inst_slot(void);
__attribute__((weak)) int app_inst_kind(uint16_t id);

#define OS_CURR 0x801A6410u     /* __OSCurrHeap */
#define OS_ARRAY 0x801A6744u    /* HeapArray */
#define OS_NUM 0x801A6740u      /* NumHeaps */
#define OS_START 0x801A673Cu    /* ArenaStart */
#define OS_END 0x801A6738u      /* ArenaEnd */
static const uint32_t s_word[5] = {OS_CURR, OS_ARRAY, OS_NUM, OS_START, OS_END};

/* the zones, from the part's base up (38 MiB: sim_arena.h); pres_take's blocks above them, the GPU side's 2 MiB at the
 * top. 2026-11-15: the menu's GX block (the font atlas with Latin-1 and Latin Extended-A, and its copies' room) 3189
 * KiB, the Garage's swap stack 1 MiB, the rest small: 4293 KiB of pres_take's in all after the thumbnails and the
 * title's art (at 4 MiB the swap stack did not fit and every live swap was refused). The menu zone holds the
 * thumbnails' pictures (about 4.5 MiB with the 75 parts and the 41 machines) and the emblems' pooled work areas. */
#define MIB 0x00100000u
#define TAKE_MOST (5 * MIB - 0x10000u)   /* (64 KiB of it went to the GPU side's block, sim_arena.h, render1 step 6) */
static const struct {
    uint32_t lo, hi;
    const char *name;
} ZONE[PRES_ZONES] = {
    {SIM_ARENA_PRES, SIM_ARENA_PRES + 12 * MIB, "menu"},
    {SIM_ARENA_PRES + 12 * MIB, SIM_ARENA_PRES + 27 * MIB, "garage"},
    {SIM_ARENA_PRES + 27 * MIB, SIM_ARENA_PRES + 29 * MIB, "lease 0"},
    {SIM_ARENA_PRES + 29 * MIB, SIM_ARENA_PRES + 31 * MIB, "lease 1"},
};
_Static_assert(PRES_ZONES == 4, "a zone for each lease (menu_pres.h PRES_LEASES)");
_Static_assert(SIM_ARENA_PRES + 31 * MIB + TAKE_MOST <= SIM_ARENA_PRES_GPU, "the zones and pres_take's blocks fit");
#define PROBE 0x30u             /* a word of the menu zone's header, below its heap's cells (app_races.c's check) */
#define HEADER 0x40u            /* a zone's heap array (12 bytes) and the probe, then its cells */

static struct {
    int ready, depth, entered;  /* entered: the zone pres_enter took (while depth > 0) */
    uint32_t game[5];           /* the game's five words while a zone is entered */
    struct {
        uint32_t ours[5];
        uint32_t key;           /* a lease: the instance (id << 16 | epoch) it was made for, 0 none yet */
    } z[PRES_ZONES];
    uint32_t take_lo;           /* pres_take's blocks: from here up to the GPU side's base */
    uint32_t top;
} P;

/* pres_take's blocks: the room [take_lo, top) cut into pieces, each a block in use, one given back and waiting, or
 * free. A block given back waits until Aurora has drawn the frames that may have drawn from it (it reads a frame's
 * textures and lists when it draws the frame, after the CPU's: the frame being made when it was given back, and one
 * more for a layer, as app_races.c waits for the old race's memory). The book is the host's (nothing of it in guest
 * memory), in address order; free neighbours are joined. */
enum { PIECES = 4096 };
enum { PC_FREE, PC_USED, PC_WAIT };
static struct piece {
    uint32_t at, size;
    uint8_t kind;
    uint64_t after;             /* PC_WAIT: the frames handed to Aurora when it was given back */
} X[PIECES];
static int s_pieces, s_waiting;

int pres_has(uint32_t a, uint32_t size)
{
    return a >= SIM_ARENA_PRES && (uint64_t)a + size <= (uint64_t)SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE;
}

int pres_zone_has(int zone, uint32_t a, uint32_t size)
{
    return zone >= 0 && zone < PRES_ZONES && a >= ZONE[zone].lo && (uint64_t)a + size <= ZONE[zone].hi;
}

const char *pres_zone_name(int zone) { return zone >= 0 && zone < PRES_ZONES ? ZONE[zone].name : "none"; }

static void swap_in(const uint32_t *v, uint32_t *keep)
{
    for (int i = 0; i < 5; i++) {
        if (keep)
            keep[i] = sim_g32(s_word[i]);
        sim_s32(s_word[i], v[i]);
    }
}

/* the zone's heap made (again): one heap, free, at its base, by the game's own OSCreateHeap under the zone's words */
static int zone_make(int k)
{
    const uint32_t base = ZONE[k].lo, lo = base + HEADER, hi = ZONE[k].hi;
    sim_s32(base + 0, 0xFFFFFFFFu), sim_s32(base + 4, 0), sim_s32(base + 8, 0);
    const uint32_t ours[5] = {0xFFFFFFFFu, base, 1, lo, hi};
    uint32_t game[5];
    swap_in(ours, game);
    const uint32_t h = fn_80008FB0(lo, hi);
    if (h != 0) {
        swap_in(game, 0);
        fprintf(stderr, "pres: OSCreateHeap over the %s zone gave %d\n", ZONE[k].name, (int)h);
        return -1;
    }
    sim_s32(OS_CURR, 0);
    for (int i = 0; i < 5; i++)
        P.z[k].ours[i] = sim_g32(s_word[i]);
    swap_in(game, 0);
    return 0;
}

int pres_mem_init(void)
{
    if (P.ready)
        return 0;
    if (!sim_arena_has(SIM_ARENA_PRES, SIM_ARENA_PRES_SIZE)) {
        fprintf(stderr, "pres: the arena has no presentation part\n");
        return -1;
    }
    P.top = SIM_ARENA_PRES_GPU;   /* the part's top 2 MiB + 64 KiB are the GPU side's (sim_arena.h) */
    P.take_lo = P.top - TAKE_MOST;
    X[0].at = P.take_lo, X[0].size = TAKE_MOST, X[0].kind = PC_FREE, s_pieces = 1;
    for (int k = 0; k < PRES_ZONES; k++)
        if (zone_make(k) != 0)
            return -1;
    P.ready = 1;
    fprintf(stderr, "pres: presentation memory %08X..%08X (one block for every arena): zones menu %u KiB, garage %u KiB, "
            "%d leases of %u KiB; blocks %08X..%08X\n", SIM_ARENA_PRES, SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE,
            (ZONE[0].hi - ZONE[0].lo) >> 10, (ZONE[1].hi - ZONE[1].lo) >> 10, PRES_LEASES, (ZONE[2].hi - ZONE[2].lo) >> 10, P.take_lo,
            P.top);
    return 0;
}

uint32_t pres_probe(void) { return SIM_ARENA_PRES + PROBE; }

/* piece i cut at `at` (inside it): the part from `at` on becomes piece i + 1; 0 when the book is full */
static int cut(int i, uint32_t at)
{
    if (at <= X[i].at || at >= X[i].at + X[i].size)
        return 1;
    if (s_pieces == PIECES)
        return 0;
    memmove(&X[i + 2], &X[i + 1], (size_t)(s_pieces - i - 1) * sizeof X[0]);
    s_pieces++;
    X[i + 1] = X[i];
    X[i + 1].at = at, X[i + 1].size = X[i].at + X[i].size - at;
    X[i].size = at - X[i].at;
    return 1;
}

/* free neighbours joined into one piece */
static void join_all(void)
{
    int o = 0;
    for (int i = 0; i < s_pieces; i++)
        if (o > 0 && X[i].kind == PC_FREE && X[o - 1].kind == PC_FREE)
            X[o - 1].size += X[i].size;
        else
            X[o++] = X[i];
    s_pieces = o;
}

/* the given-back pieces Aurora has decoded past (their fence, gfx.h gfx_fence): free again */
static void settle(void)
{
    if (!s_waiting)
        return;
    int any = 0;
    for (int i = 0; i < s_pieces; i++)
        if (X[i].kind == PC_WAIT && gfx_fence_passed(X[i].after))
            X[i].kind = PC_FREE, s_waiting--, any = 1;
    if (any)
        join_all();
}

/* MENU_MEM_LOG=1: what presentation memory and the menu's program memory hold, every 600 menu frames */
static void mem_log(void)
{
    static int on = -1;
    static unsigned n;
    if (on < 0)
        on = getenv("MENU_MEM_LOG") && getenv("MENU_MEM_LOG")[0] == '1';
    if (!on || !P.ready || n++ % 600)
        return;
    pres_take_stat t;
    pres_take_stats(&t);
    host_take_stat h;
    host_take_stats(&h);
    fprintf(stderr, "pres: menu frame %u: zones used (KiB of KiB):", n - 1);
    for (int k = 0; k < PRES_ZONES; k++)
        fprintf(stderr, " %s %u/%u", ZONE[k].name, (ZONE[k].hi - ZONE[k].lo - HEADER - pres_zone_free(k)) >> 10,
                (ZONE[k].hi - ZONE[k].lo) >> 10);
    fprintf(stderr, "; blocks %u/%u KiB in %u; the menu's drawing in program memory %llu KiB in %u blocks (at most %llu), "
            "%llu KiB waiting\n", t.used >> 10, t.room >> 10, t.blocks, (unsigned long long)(h.used >> 10), h.blocks,
            (unsigned long long)(h.most_used >> 10), (unsigned long long)(h.waiting >> 10));
}

void pres_tick(void) { settle(), mem_log(); }

uint32_t pres_take_left(void)
{
    uint32_t n = 0;
    for (int i = 0; P.ready && i < s_pieces; i++)
        n += X[i].kind == PC_FREE ? X[i].size : 0;
    return n;
}

void pres_take_stats(pres_take_stat *t)
{
    memset(t, 0, sizeof *t);
    for (int i = 0; P.ready && i < s_pieces; i++) {
        if (X[i].kind == PC_FREE) {
            t->free += X[i].size;
            t->largest = X[i].size > t->largest ? X[i].size : t->largest;
        } else if (X[i].kind == PC_USED)
            t->used += X[i].size, t->blocks++;
        else
            t->waiting += X[i].size;
    }
    t->room = P.ready ? P.top - P.take_lo : 0;
}

static uint32_t s_take_deepest;   /* MENU_MEM_LOG: the deepest a block has reached below the blocks' top */
/* the free piece that holds the block with the least left over (of equals the highest), the block at its top */
uint32_t pres_take(uint32_t size, uint32_t align)
{
    if (!P.ready && pres_mem_init() != 0)
        return 0;
    if (align < 32)
        align = 32;
    size = (size + 31u) & ~31u;
    settle();
    int best = -1;
    uint32_t best_at = 0;
    for (int i = 0; size && i < s_pieces; i++) {
        if (X[i].kind != PC_FREE || X[i].size < size)
            continue;
        const uint32_t at = (X[i].at + X[i].size - size) & ~(align - 1);
        if (at < X[i].at)
            continue;
        if (best < 0 || X[i].size < X[best].size || (X[i].size == X[best].size && at > best_at))
            best = i, best_at = at;
    }
    if (best < 0) {
        pres_take_stat t;
        pres_take_stats(&t);
        fprintf(stderr, "pres: no block of %u KiB: %u KiB of the blocks' %u KiB free (the largest %u KiB), %u KiB given "
                "back and waiting, %u blocks in use\n", size >> 10, t.free >> 10, t.room >> 10, t.largest >> 10,
                t.waiting >> 10, t.blocks);
        return 0;
    }
    /* the piece cut into [its start, at) free, [at, at + size) the block, the rest above it free */
    const uint32_t end = best_at + size;
    if (!cut(best, best_at))
        goto full;
    const int b = X[best].at == best_at ? best : best + 1;
    if (!cut(b, end))
        goto full;
    X[b].kind = PC_USED;
    if (P.top - best_at > s_take_deepest) {   /* the deepest block yet, below the blocks' top: what TAKE_MOST must hold */
        const uint32_t was = s_take_deepest;
        s_take_deepest = P.top - best_at;
        if (s_take_deepest >> 16 != was >> 16 && getenv("MENU_MEM_LOG") && getenv("MENU_MEM_LOG")[0] == '1')
            fprintf(stderr, "pres: the blocks reach %u KiB below their top (of %u KiB)\n", s_take_deepest >> 10, TAKE_MOST >> 10);
    }
    return best_at;
full:
    join_all();   /* (the book full: whatever was cut stays free and is joined back) */
    fprintf(stderr, "pres: no block of %u KiB: the blocks' book is full (%d pieces)\n", size >> 10, PIECES);
    return 0;
}

void pres_give(uint32_t addr)
{
    if (!addr || !P.ready)
        return;
    int lo = 0, hi = s_pieces - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (X[mid].at == addr) {
            if (X[mid].kind != PC_USED)
                break;
            X[mid].kind = PC_WAIT, X[mid].after = gfx_fence(), s_waiting++;
            return;
        }
        if (X[mid].at < addr)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    fprintf(stderr, "pres: a block given back at %08X is not one in use\n", addr);
}

int pres_zone_here(void)
{
    if (!app_inst_slot)
        return PRES_MENU;
    if (app_inst_kind && app_inst_now && app_inst_kind((uint16_t)(app_inst_now() >> 16)) == INST_KIND_GARAGE)
        return PRES_GARAGE;
    const int slot = app_inst_slot();
    if (slot < 0 || slot >= PRES_LEASES) {
        fprintf(stderr, "pres: a race in slot %d has no lease (%d leases): the menu zone\n", slot, PRES_LEASES);
        return PRES_MENU;
    }
    return PRES_LEASE0 + slot;   /* (a race's lease is its slot's) */
}

static void enter(int k)
{
    if (!P.ready)
        return;
    if (P.depth++ > 0) {
        if (k != P.entered)
            fprintf(stderr, "pres: the %s zone entered inside the %s zone: the outer one kept\n", ZONE[k].name,
                    ZONE[P.entered].name);
        return;
    }
    if (k >= PRES_LEASE0) {
        /* a lease is the running race's alone: made anew for another race, or for this one after a reset in place */
        const uint32_t key = app_inst_now ? app_inst_now() : 1;
        if (P.z[k].key != key) {
            if (P.z[k].key)
                fprintf(stderr, "pres: the %s zone made anew for race #%u (epoch %u): %u KiB were in use in it\n",
                        ZONE[k].name, key >> 16, key & 0xFFFF, (ZONE[k].hi - ZONE[k].lo - HEADER - pres_zone_free(k)) >> 10);
            zone_make(k);
            P.z[k].key = key;
        }
    }
    P.entered = k;
    swap_in(P.z[k].ours, P.game);
}

void pres_enter(void) { enter(pres_zone_here()); }
void pres_enter_menu(void) { enter(PRES_MENU); }

void pres_leave(void)
{
    if (!P.ready || P.depth == 0 || --P.depth > 0)
        return;
    for (int i = 0; i < 5; i++)
        P.z[P.entered].ours[i] = sim_g32(s_word[i]);
    swap_in(P.game, 0);
}

/* a Garage job gives the thread back mid-way (app_races.h app_garage_away): the zone it is in left whole (its words
 * kept, the game's put back in its instance) and the depth kept aside, so the instance shown next enters and leaves as
 * it would; pres_back enters it again as it was */
static int s_away_depth, s_away_zone;
void pres_away(void)
{
    if (!P.ready || P.depth == 0 || s_away_depth)
        return;
    s_away_depth = P.depth, s_away_zone = P.entered;
    P.depth = 1;
    pres_leave();
}
void pres_back(void)
{
    if (!s_away_depth)
        return;
    const int d = s_away_depth;
    s_away_depth = 0;
    if (P.depth > 0)
        fprintf(stderr, "pres: a Garage job came back inside the %s zone (left at its step)\n", ZONE[P.entered].name);
    enter(s_away_zone);
    P.depth = d;
}

uint32_t pres_alloc(uint32_t size)
{
    if (!P.ready)
        return 0;
    pres_enter_menu();
    void *p = fn_80009830(0, (int32_t)size);
    pres_leave();
    return p ? sim_guest(p) : 0;
}

void pres_free(uint32_t addr)
{
    if (!P.ready || !addr)
        return;
    pres_enter_menu();
    fn_80008E5C(0, addr);
    pres_leave();
}

uint32_t pres_zone_free(int k)
{
    if (!P.ready || k < 0 || k >= PRES_ZONES)
        return 0;
    uint32_t n = 0, guard = 0;
    for (uint32_t c = sim_g32(ZONE[k].lo + 4); c && pres_zone_has(k, c, 12) && guard++ < 100000; c = sim_g32(c + 4))
        n += sim_g32(c + 8);
    return n;
}

uint32_t pres_free_bytes(void) { return pres_zone_free(pres_zone_here()); }

uint32_t pres_zone_largest(int k)
{
    if (!P.ready || k < 0 || k >= PRES_ZONES)
        return 0;
    uint32_t n = 0, guard = 0;
    for (uint32_t c = sim_g32(ZONE[k].lo + 4); c && pres_zone_has(k, c, 12) && guard++ < 100000; c = sim_g32(c + 4))
        n = sim_g32(c + 8) > n ? sim_g32(c + 8) : n;
    return n;
}

/* ---- the menu's own drawing data in program memory (menu_pres.h host_take) ----
 * Each block is the C library's (calloc, aligned here); the book of blocks is a list in address order of taking, a
 * given-back block marked with its fence (gfx.h gfx_fence) and freed once Aurora has decoded past it (pres_give's
 * wait: Aurora reads a frame's textures when it decodes the frame, after the CPU has made it). Only the menu's thread
 * takes and gives.
 * MENU_TEST_HOST_GUARD=1 (a test, Windows): each block in pages of its own, its end against a page no one may read
 * (within 63 bytes: the 64-byte alignment), and its pages released when freed, so that a read past a block's end or of a
 * block freed too early faults at once in Aurora (its access violation line) instead of reading a neighbour's bytes
 * (the copy keys' room, menu_gx.c copy_room, 2026-11-16) */
#ifdef _WIN32
static int host_guard(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("MENU_TEST_HOST_GUARD");
        on = e && e[0] == '1';
        if (on)
            fprintf(stderr, "menu: MENU_TEST_HOST_GUARD: each block of the menu's drawing against a page no one may read\n");
    }
    return on;
}
static void *guard_take(uint32_t size, void **p)
{
    const size_t page = 4096, room = ((size_t)size + 63 + page - 1) / page * page;
    uint8_t *raw = (uint8_t *)VirtualAlloc(NULL, room + page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD was;
    if (!raw || !VirtualProtect(raw + room, page, PAGE_NOACCESS, &was))
        return NULL;
    *p = raw + ((room - size) & ~(size_t)63);   /* (zeroed: fresh pages) */
    return raw;
}
#endif
static void raw_free(void *raw)
{
#ifdef _WIN32
    if (host_guard()) {
        VirtualFree(raw, 0, MEM_RELEASE);
        return;
    }
#endif
    free(raw);
}
static struct hblock {
    void *raw, *p;
    uint32_t size;
    uint8_t waiting;
    uint64_t after;
} *HB;
static int s_hb_n, s_hb_cap, s_hb_waiting;
static uint64_t s_hb_used, s_hb_wait_bytes, s_hb_most;
static int s_hb_most_n;

static void host_settle(void)
{
    if (!s_hb_waiting)
        return;
    int o = 0;
    for (int i = 0; i < s_hb_n; i++) {
        if (HB[i].waiting && gfx_fence_passed(HB[i].after)) {
            raw_free(HB[i].raw);
            s_hb_waiting--, s_hb_wait_bytes -= HB[i].size;
            continue;
        }
        HB[o++] = HB[i];
    }
    s_hb_n = o;
}

void host_tick(void) { host_settle(); }

void *host_take(uint32_t size)
{
    host_settle();
    if (s_hb_n == s_hb_cap) {
        const int cap = s_hb_cap ? 2 * s_hb_cap : 256;
        struct hblock *b = (struct hblock *)realloc(HB, (size_t)cap * sizeof *b);
        if (!b)
            return NULL;
        HB = b, s_hb_cap = cap;
    }
    void *raw, *p = NULL;
#ifdef _WIN32
    if (host_guard())
        raw = guard_take(size, &p);
    else
#endif
        raw = calloc(1, (size_t)size + 64);
    if (!raw) {
        fprintf(stderr, "menu: the program has no %u bytes for the menu's drawing\n", size);
        return NULL;
    }
    if (!p)
        p = (void *)(((uintptr_t)raw + 63) & ~(uintptr_t)63);
    HB[s_hb_n++] = (struct hblock){raw, p, size, 0, 0};
    s_hb_used += size;
    if (s_hb_used > s_hb_most)
        s_hb_most = s_hb_used;
    if (s_hb_n - s_hb_waiting > s_hb_most_n)
        s_hb_most_n = s_hb_n - s_hb_waiting;
    return p;
}

void host_give(void *p)
{
    if (!p)
        return;
    for (int i = s_hb_n - 1; i >= 0; i--)
        if (HB[i].p == p && !HB[i].waiting) {
            HB[i].waiting = 1, HB[i].after = gfx_fence(), s_hb_waiting++;
            s_hb_used -= HB[i].size, s_hb_wait_bytes += HB[i].size;
            return;
        }
    fprintf(stderr, "menu: a block of program memory given back at %p is not one in use\n", p);
}

void host_take_stats(host_take_stat *t)
{
    memset(t, 0, sizeof *t);
    t->used = s_hb_used, t->waiting = s_hb_wait_bytes, t->blocks = (uint32_t)(s_hb_n - s_hb_waiting);
    t->waiting_blocks = (uint32_t)s_hb_waiting, t->most_used = s_hb_most, t->most_blocks = (uint32_t)s_hb_most_n;
}
