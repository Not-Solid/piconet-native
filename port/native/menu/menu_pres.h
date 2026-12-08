/* menu_pres.h: presentation memory, the arena's part for our own drawing data (sim_arena.h SIM_ARENA_PRES, 38 MiB at
 * 0x81A00000, one block shared by every arena of the process), outside every heap of the game's: the menu's GX
 * objects, the Garage's room, machines and parts (the font atlas, and the copy keys with host copies, are host
 * memory: host_take below). No mode change (fn_1_451C), demo course switch, snapshot or
 * restore of the race touches it, and no step reads it. The GPU reads it as main memory (gfx_dev.c ram_at,
 * gfx_aurora.c's range).
 *
 * Zones (app/README-instances.md): the menu's (the process's own blocks), the Garage's (everything its instance
 * loads), and a lease for each race slot (what the menu makes inside that race; made anew for each race).
 *   pres_take(size)       a block of our own GX data, from the part's top (5 MiB): the menu's GX objects (texture
 *                         objects, colours, matrices: menu_gx_init), the Garage's scratch, swap stack and stand
 *                         trail, progress's record and block (texels, keys and lists are host_take's, below). pres_give gives one back; it
 *                         is free again once Aurora has drawn the frames that may have drawn from it (looked at by
 *                         pres_tick, each menu frame, and by pres_take). The book of blocks is host memory.
 *   pres_alloc/pres_free  a block of the menu zone (the process's)
 *   pres_enter/pres_leave the game's own allocator (its SDK OSAlloc, heap array 0x801A6744) pointed at the running
 *                         instance's zone (the Garage's in its instance, the race's lease in a race; the menu zone in a
 *                         program without instances) while the game's loaders run (fn_80071484's textures, a car's
 *                         models, a parts record): what they allocate and free between the two lands in that zone, by
 *                         the game's own code. Outside them the game's heaps are exactly as the game left them.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_PRES_H
#define MENU_PRES_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* the zones: the menu's, the Garage's, then one lease per race slot (app_races.c's RACE_SLOTS) */
enum { PRES_LEASES = 2, PRES_MENU = 0, PRES_GARAGE, PRES_LEASE0, PRES_ZONES = PRES_LEASE0 + PRES_LEASES };

/* The menu's own drawing data in program (host) memory, never the guest's (README.md "The menu's drawing data in
 * program memory"): its textures' texels, its EFB copies' names, its display lists. Aurora reads them by host address
 * (aurora_present.h AURORA_FEATURE_HOST_COPIES; the lists' bytes go to it through gfx_dev's list cache). A block given
 * back is free once Aurora has drawn the frames that may have drawn from it, as pres_give's (host_tick, each menu
 * frame, and host_take). */
void *host_take(uint32_t size);              /* zeroed, 64-byte aligned; NULL when the program has no memory left */
void host_give(void *p);                     /* (NULL: nothing) */
void host_tick(void);
typedef struct host_take_stat {
    uint64_t used, waiting;                  /* bytes in use, given back and waiting */
    uint32_t blocks, waiting_blocks, most_blocks;
    uint64_t most_used;                      /* the most in use at once */
} host_take_stat;
void host_take_stats(host_take_stat *t);

int pres_mem_init(void);                     /* once, after the game's allocator exists (at the menu's start); 0 ok */
uint32_t pres_take(uint32_t size, uint32_t align);   /* a guest address, 0 when full */
void pres_give(uint32_t addr);               /* a pres_take block given back (0: nothing) */
void pres_tick(void);                        /* a menu frame: given-back blocks whose frames are drawn are free */
uint32_t pres_take_left(void);               /* the bytes pres_take has free */
typedef struct pres_take_stat {
    uint32_t room, free, largest, used, waiting, blocks;   /* bytes, but `blocks`: the blocks in use */
} pres_take_stat;
void pres_take_stats(pres_take_stat *t);
void pres_enter(void);                       /* the game's allocator on the running instance's zone (nests: counted) */
void pres_enter_menu(void);                  /* ... on the menu zone's */
void pres_leave(void);
void pres_away(void);                        /* a Garage job's step given back mid-way: its zone left, kept aside */
void pres_back(void);                        /* ... and entered again (app_races.h app_garage_away/_back) */
uint32_t pres_alloc(uint32_t size);          /* in our heap by the game's OSAllocFromHeap (enters itself); 0 when full */
void pres_free(uint32_t addr);
uint32_t pres_free_bytes(void);              /* the running instance's zone's free bytes (the cells' sum) */
uint32_t pres_zone_free(int zone);
uint32_t pres_zone_largest(int zone);        /* its largest free block (a cell's size, its header in): one load's room */
int pres_zone_here(void);                    /* the zone pres_enter takes now */
const char *pres_zone_name(int zone);
int pres_has(uint32_t addr, uint32_t size);  /* 1 when the range lies in the part */
int pres_zone_has(int zone, uint32_t addr, uint32_t size);
uint32_t pres_probe(void);                   /* a word of the part no one uses (the shared mapping's check) */
#ifdef __cplusplus
}
#endif
#endif
