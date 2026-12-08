/* sim_rules_mines.c: the rule sites of mines that come back, the start grid, the leader's gap popup and the effects'
 * race-state clear (rule-sites-mines.tsv; the image's sites_mines.py, sites_grid.py, sites_leadergap.py and
 * routines/effects.py). Each function reads the words its image routine reads, in the routine's order, and in a plain
 * start (the mode word 0) or with its key word 0 leaves the game's own text to run.
 *
 * Classified and not here (image-sites.tsv): mine_shown and mine_fade (the course objects' draw, fn_1_9BBE4: pictures
 * only), starter_arq (the countdown movie's ARAM request: no step reads the movie or its request record), lap_scroll
 * (the lap list's drawing: only fn_1_CB028 reads the count; its count-down in the step is the frame routine's,
 * frame_replay.py `lapscroll`, so sim_frame.c's).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

/* ---- the course and the machines (main.rel's .bss, pinned) ---- */
#define COURSE_HEADER SIM_BSS(0x3BE0)        /* lbl_1_bss_3BE0: the loaded course's header (0: none) */
#define CAR_OBJECTS SIM_BSS(0x6D83C)         /* the car objects, 0x440 bytes a machine */
#define CAR_OBJECT_SIZE 0x440u

/* A float by its bits: the routines build whole numbers as 2^23 + k (0x4B000000 | k) less 2^23. */
static float f_of(uint32_t bits) { float f; __builtin_memcpy(&f, &bits, 4); return f; }
#define TWO_23 0x4B000000u

/* ============================================================================================================
 * Mines that come back (sites_mines.py). The countdowns' block: memmap.MINES +0 its state (0 not decided yet, 1 taken,
 * 3 decided without a block), +4 the block's address. The block: +0 passes, +4 mines that went off, +8 that came
 * back, +MINE_COUNTS a halfword countdown a mine (MINE_TABLE of them), MINE_BLOCK bytes, taken as SIZE.
 * ============================================================================================================ */
#define MINE_HIT 0x20000000u
#define MINE_SPENT 0x40000000u
#define MINE_COLLIDER 0x4000u                /* the collider's flag the mine walk tests */
#define MINE_WALK_START 0x50u                /* header +0x50: the mine walk's first object */
#define MINE_PASSES 0u
#define MINE_WENT_OFF 4u
#define MINE_CAME_BACK 8u
#define MINE_SIZE ((SIM_IMG_MINE_BLOCK + 31u) & ~31u)

/* mine_regen (fn_1_9AF80 0x9B0DC, `lwz r3, 0(r28)`: the per-step pass's "hit becomes spent"). Called right after
 * fn_1_9AF80_copy, where the routine stands: obj the object (r28), index the pass's index (r26), collider the object's
 * collider flags word (r5: [[obj +8] +0xC], the decomp's `flags`; NULL: none). On every path that passes the tests
 * the object's flags are stored without "hit", so the decomp's own turn after the call (which the routine's branch
 * back to 0x9B0E0 tests on the same value) finds nothing to do; on every other path nothing is written here and the
 * decomp's text is the game's. */
void sim_rule_mine_regen(void *obj_h, int32_t index, void *collider_h)
{
    uint32_t obj = SIM_A(obj_h), collider = SIM_A(collider_h);
    if (!sim_img_race_on())
        return;
    uint32_t rule = sim_img_race(SIM_IMG_RACE_MINE_REGEN);
    if (rule == 0 || collider == 0 || !(sim_g32(collider) & MINE_COLLIDER))
        return;
    uint32_t block = sim_g32(SIM_IMG_MINES + 4u);
    if (block == 0)
        return;
    uint32_t k = (uint32_t)index - sim_g32(sim_g32(COURSE_HEADER) + MINE_WALK_START);   /* subf, then cmplwi */
    if (k >= SIM_IMG_MINE_TABLE)
        return;
    sim_s32(block + MINE_PASSES, sim_g32(block + MINE_PASSES) + 1u);
    uint32_t count = block + SIM_IMG_MINE_COUNTS + 2u * k;
    uint32_t flags = sim_g32(obj);
    if (flags & MINE_HIT) {
        flags = (flags & ~MINE_HIT) | MINE_SPENT;
        sim_s32(block + MINE_WENT_OFF, sim_g32(block + MINE_WENT_OFF) + 1u);
        uint32_t c = sim_img_race(SIM_IMG_RACE_MINE_REGEN) - 1u;   /* reread, as the routine does */
        sim_s16(count, (uint16_t)c);
        if (c != 0) {                                              /* cmpwi on the whole word, not the halfword */
            sim_s32(obj, flags);
            return;
        }
    } else {
        if (!(flags & MINE_SPENT))
            return;
        uint32_t c = sim_g16(count);
        if (c == 0)
            return;
        c -= 1u;
        sim_s16(count, (uint16_t)c);
        if (c != 0)
            return;
    }
    /* mg_back: armed again */
    flags &= ~MINE_SPENT;
    sim_s32(block + MINE_CAME_BACK, sim_g32(block + MINE_CAME_BACK) + 1u);
    sim_s32(obj, flags);
}

/* mines_preload (the frame routine `frame`, on the black frame before the start gate, before mode_preload): the
 * countdowns' block, taken once from the top of the main heap's largest free block (a filler below it taken first and
 * given back), when the rule is not 0 and the block keeps RESULTS_RESERVE beyond it. Not a patched word: the frame
 * routine calls it (sim_frame.c, set-up of the race). It calls the game's heap functions as the routine does:
 * fn_1_45D0 (alloc: heap, size; retail also passes the tag's name and 0x7201/0x7202 in r5/r6, which it reads only for
 * its failure report) and fn_1_46B4 (free: heap, block, name, 0x7203). */
#define MAIN_HEAP 0x801A6410u                /* the executable's: the main heap's index */
#define HEAP_TABLE 0x801A6744u               /* the executable's: the heaps' table, 12 bytes a heap, +4 its free list */
#define RESULTS_RESERVE 0x50000u             /* build.py */
#define PRELOAD_NAME SIM_DATA(0x1A368)       /* results_preload's allocation tag */
typedef uint32_t (*sim_heap_alloc_fn)(uint32_t heap, uint32_t size);
typedef void (*sim_heap_free_fn)(uint32_t heap, uint32_t block, const char *name, int line);

static void mines_take(void);
void sim_rule_mines_preload(void)
{
    if (!sim_img_race_on())                  /* the frame routine is entered only in a race (sites.py `frame`) */
        return;
    if (sim_g32(SIM_IMG_MINES) != 0)
        return;
    if ((int16_t)sim_g16(SIM_BSS(0x960)) != 2 || (int16_t)sim_g16(SIM_PHASE) != 0x27
        || sim_g32(SIM_BSS(0x26C28)) != 1)
        return;
    mines_take();
}
/* The menu's demo race (sim_demo.h: its attract start has no course intro, so no frame of phase 0x27 with the intro's
 * countdown at 1, and mines_preload never took its block): the same block, taken on its first frame of the race start's
 * phase (0x28, or 0x29 the frame after), before its go. Its caller (app_step.c) calls it only for the demo's race,
 * before the go; sim_demo_begin clears the word for each demo race (the last one's block went with its heap). */
void sim_rule_mines_preload_demo(void)
{
    if (!sim_img_race_on() || sim_g32(SIM_IMG_MINES) != 0 || (int16_t)sim_g16(SIM_BSS(0x960)) != 2)
        return;
    const int16_t phase = (int16_t)sim_g16(SIM_PHASE);
    if (phase != 0x28 && phase != 0x29)
        return;
    mines_take();
}
/* the countdowns' block: state 3, then (the rule not 0, room for it) taken from the main heap and state 1 */
static void mines_take(void)
{
    sim_s32(SIM_IMG_MINES, 3);
    if (sim_img_race(SIM_IMG_RACE_MINE_REGEN) == 0)
        return;
    uint32_t heap = sim_g32(MAIN_HEAP);
    uint32_t node = sim_g32(sim_g32(HEAP_TABLE) + heap * 12u + 4u), largest = 0;
    for (; node != 0; node = sim_g32(node + 4u))
        if (sim_g32(node + 8u) > largest)
            largest = sim_g32(node + 8u);
    if (largest < MINE_SIZE + RESULTS_RESERVE + 0x60u)
        return;
    sim_heap_alloc_fn alloc = (sim_heap_alloc_fn)sim_fn_host(SIM_TEXT(0x45D0));
    sim_heap_free_fn release = (sim_heap_free_fn)sim_fn_host(SIM_TEXT(0x46B4));
    uint32_t filler = alloc(heap, largest - (MINE_SIZE + 0x60u));
    if (filler == 0)
        return;
    uint32_t block = alloc(heap, MINE_SIZE);
    release(heap, filler, SIM_P(const char, PRELOAD_NAME), 0x7203);
    if (block == 0)
        return;
    for (uint32_t at = 0; at < MINE_SIZE; at += 4u)
        sim_s32(block + at, 0);
    sim_s32(SIM_IMG_MINES + 4u, block);
    sim_s32(SIM_IMG_MINES, 1);
}

/* the race's mines that went off and came back (its countdowns' block's counters: the driver's state, app_driver.c);
 * 0 with no block (the rule off, or not taken yet) */
int sim_img_mines_counts(uint32_t *went_off, uint32_t *came_back)
{
    const uint32_t block = sim_g32(SIM_IMG_MINES) == 1 ? sim_g32(SIM_IMG_MINES + 4u) : 0;
    if (block == 0)
        return 0;
    *went_off = sim_g32(block + MINE_WENT_OFF), *came_back = sim_g32(block + MINE_CAME_BACK);
    return 1;
}

/* mode_preload (sites_mode.py: the frame routine `frame`, on the black frame before the start gate, after
 * mines_preload): the game mode's block, once, when the host asked for one (memmap.MODES +0 = 4, or 5 with the stats
 * page), the frame and the test as mines_preload's. State 3 first (no room: the host's interpreter says it, a mode
 * error), then MODE_ALLOC (+ the stats page) from the top of the main heap's largest free block (a filler below it
 * taken first and given back), the block on its first whole page, zeroed (MODE_BLOCK + the stats page), state 1.
 * The routine's tags: 0x7211, 0x7212, 0x7213. */
#define MODE_WANTED 4u
#define MODE_WANTED_STATS 5u
void sim_rule_mode_preload(void)
{
    if (!sim_img_race_on())
        return;
    const uint32_t state = sim_g32(SIM_IMG_MODES);
    uint32_t extra;
    if (state == MODE_WANTED)
        extra = 0;
    else if (state == MODE_WANTED_STATS)
        extra = SIM_IMG_MODE_STATS_PAGE;
    else
        return;
    if ((int16_t)sim_g16(SIM_BSS(0x960)) != 2 || (int16_t)sim_g16(SIM_PHASE) != 0x27
        || sim_g32(SIM_BSS(0x26C28)) != 1)
        return;
    sim_s32(SIM_IMG_MODES, 3);
    uint32_t heap = sim_g32(MAIN_HEAP);
    uint32_t node = sim_g32(sim_g32(HEAP_TABLE) + heap * 12u + 4u), largest = 0;
    for (; node != 0; node = sim_g32(node + 4u))
        if (sim_g32(node + 8u) > largest)
            largest = sim_g32(node + 8u);
    if (largest < SIM_IMG_MODE_ALLOC + RESULTS_RESERVE + 0x60u + extra)
        return;
    sim_heap_alloc_fn alloc = (sim_heap_alloc_fn)sim_fn_host(SIM_TEXT(0x45D0));
    sim_heap_free_fn release = (sim_heap_free_fn)sim_fn_host(SIM_TEXT(0x46B4));
    uint32_t filler = alloc(heap, largest - (SIM_IMG_MODE_ALLOC + 0x60u + extra));
    if (filler == 0)
        return;
    uint32_t block = alloc(heap, SIM_IMG_MODE_ALLOC + extra);
    release(heap, filler, SIM_P(const char, PRELOAD_NAME), 0x7213);
    if (block == 0)
        return;
    block = (block + 0xFFFu) & ~0xFFFu;
    for (uint32_t at = 0; at < SIM_IMG_MODE_BLOCK + extra; at += 4u)
        sim_s32(block + at, 0);
    sim_s32(SIM_IMG_MODES + 4u, block);
    sim_s32(SIM_IMG_MODES, 1);
}


/* ============================================================================================================
 * The start grid (sites_grid.py), fn_1_85934. Set-up: run once at the race's start, so for the loader route.
 * ============================================================================================================ */
#define GRID_SEATS 30u

/* grid_sort (0x85B1C, `bl qsort`): 1 when the list `order` (halfwords, sp + 8) is the race block's grid and the sort is
 * not made; 0: the decomp's qsort runs. n is the count as retail passes it (`extsb r4`). */
int sim_rule_grid_sort(void *order_h, uint32_t n)
{
    if (!sim_img_race_on() || n > GRID_SEATS || sim_img_race(SIM_IMG_RACE_GRID_ON) == 0)
        return 0;
    uint32_t grid = SIM_IMG_RACE + SIM_IMG_RACE_GRID;
    for (int32_t k = 0; k < (int32_t)n; k++)
        if ((int32_t)sim_g8(grid + (uint32_t)k) >= (int32_t)n)
            return 0;
    uint8_t *order = order_h;
    for (int32_t k = 0; k < (int32_t)n; k++)
        sim_st16(order + 2 * k, sim_g8(grid + (uint32_t)k));
    return 1;
}

/* grid_place (0x85BF4, `mr r3, r28`): the slot fn_1_85C58 places machine k on; 0 for every k under start_gap 0. */
int32_t sim_rule_grid_place(int32_t k)
{
    if (sim_img_race_on() && (sim_g32(SIM_IMG_MODE_HUD_FLAGS) & SIM_IMG_MODE_SAME_SPOT))
        return 0;
    return k;
}

/* grid_spread (0x85C0C, `bl fn_1_85F70`): the game's placing, then, under the window's SPREAD, the story's mid-course
 * placement at lap distance d0 - k x gap, lane k mod 3. car and speed are the call's (r3, f1), k the loop's r28. The
 * callees take the routine's own frame (here `fr`, at the routine's offsets, big-endian as the console's stack: the
 * callees read and write it through the memory rule). The declarations are the decomp's (its callers' externs). */
typedef void (*grid_place_car_fn)(void *car, float speed);                          /* fn_1_85F70 */
typedef int (*grid_slot_point_fn)(void *point, float *out);                         /* fn_1_20994 */
typedef int32_t (*grid_at_distance_fn)(float *out, int32_t start, float x);         /* fn_1_214C4 */
typedef void (*grid_course_frame_fn)(int32_t index, void *arg1, float t);           /* fn_1_17920 */
typedef uint8_t *(*grid_work_fn)(void);                                             /* fn_1_14F04 */
typedef void (*grid_on_road_fn)(void *frame, void *out, float x);                   /* fn_1_207DC */
typedef void (*grid_put_racer_fn)(void *car, float a, float b, float c, float d, int mode);   /* fn_1_85F90 */
typedef void (*grid_light_reset_fn)(void *progress, int value);                     /* fn_1_23640 */
typedef void (*grid_seed_fn)(void *car, void *arg1);                                /* fn_1_8A190 */
#define GRID_SLOT_0_Z 0x41980000u            /* 19.0 */
#define GRID_STEP 0x41A00000u                /* 20.0 m */
#define GRID_STEPS 64
#define GRID_ROAD_KINDS 0x03E00000u          /* 0x1C00000 | 0x2200000 */
#define GRID_MACHINES SIM_BSS(0x6D84A)

void sim_rule_grid_spread(void *car_h, float speed, int32_t k)
{
    grid_place_car_fn place_car = (grid_place_car_fn)sim_fn_host(SIM_TEXT(0x85F70));
    if (!sim_img_race_on() || !(sim_g32(SIM_IMG_MODE_HUD_FLAGS) & SIM_IMG_MODE_SPREAD)) {
        place_car(car_h, speed);
        return;
    }
    uint32_t hdr = sim_g32(COURSE_HEADER);
    if (hdr == 0 || sim_g8(hdr + 0x7Du) != 0 || (int32_t)sim_g32(hdr + 8u) <= 0) {
        place_car(car_h, speed);
        return;
    }
    uint32_t fr32[0x50 / 4];                 /* the routine's frame: +0x10 point/spot, +0x1C fraction */
    uint8_t *fr = (uint8_t *)fr32;
    __builtin_memset(fr32, 0, sizeof fr32);
    uint32_t car = SIM_A(car_h);
    place_car(car_h, speed);
    uint32_t placed = sim_g32(car);          /* the flags after the game's placing */
    sim_st32(fr + 0x10, 0);
    sim_st32(fr + 0x14, 0);
    sim_st32(fr + 0x18, GRID_SLOT_0_Z);
    int32_t cp = ((grid_slot_point_fn)sim_fn_host(SIM_TEXT(0x20994)))(fr + 0x10, (float *)(fr + 0x1C));
    uint32_t seg = sim_g32(sim_g32(hdr + 0xCu) + (uint32_t)cp * 12u + 4u);
    float a = sim_gf(seg + 0x40u), b = sim_gf(seg + 0x44u);
    float t = sim_ldf(fr + 0x1C);
    float span = b - a;
    span = t * span;
    float d0 = a + span;
    float lap = sim_gf(sim_g32(hdr + 0x90u));
    float n = f_of(TWO_23 | sim_g8(GRID_MACHINES)) - f_of(TWO_23);
    float most = lap / n;
    float gap = sim_gf(SIM_IMG_MODE_HUD_START_GAP);
    if (sim_g32(SIM_IMG_MODE_HUD_START_GAP) == 0 || gap > most)   /* `even`, or a gap over the lap's share */
        gap = most;
    float back = f_of(TWO_23 | (uint32_t)k) - f_of(TWO_23);
    back = back * gap;
    float d = d0 - back;
    uint8_t *frame;
    for (int steps = GRID_STEPS;;) {
        sim_stf(fr + 0x48, d);
        cp = ((grid_at_distance_fn)sim_fn_host(SIM_TEXT(0x214C4)))((float *)(fr + 0x1C), cp, d);
        ((grid_course_frame_fn)sim_fn_host(SIM_TEXT(0x17920)))(cp, 0, sim_ldf(fr + 0x1C));
        frame = ((grid_work_fn)sim_fn_host(SIM_TEXT(0x14F04)))() + 0x400;
        if (sim_ld32(frame + 0x7C) & GRID_ROAD_KINDS)
            break;
        if (--steps == 0)
            return;                          /* spread_end: the game's grid place stays */
        d = sim_ldf(fr + 0x48) + f_of(GRID_STEP);
        if (d > d0)                          /* `ble spread_retry`: unordered retries too */
            return;
    }
    int32_t lane3 = k;
    while (lane3 >= 3)
        lane3 -= 3;
    uint32_t lane = lane3 == 0 ? 0xBE800000u : lane3 == 2 ? 0x3E800000u : 0u;
    ((grid_on_road_fn)sim_fn_host(SIM_TEXT(0x207DC)))(frame, fr + 0x10, f_of(lane));
    ((grid_put_racer_fn)sim_fn_host(SIM_TEXT(0x85F90)))(car_h, speed, sim_ldf(fr + 0x10), sim_ldf(fr + 0x14),
                                                       sim_ldf(fr + 0x18), cp);
    uint32_t p = sim_g32(car + 0x49Cu);
    if (p != 0) {
        sim_s32(p + 0x140u, (uint32_t)cp);
        sim_s32(p + 0x144u, sim_ld32(fr + 0x1C));
        sim_s32(p + 0x148u, sim_g32(car + 0x7Cu));
        sim_s32(p + 0x14Cu, sim_g32(car + 0x80u));
        sim_s32(p + 0x150u, sim_g32(car + 0x84u));
        ((grid_light_reset_fn)sim_fn_host(SIM_TEXT(0x23640)))(sim_host(p), 0);
        ((grid_seed_fn)sim_fn_host(SIM_TEXT(0x8A190)))(car_h, (void *)(uintptr_t)1);
    }
    sim_s32(car, (sim_g32(car) & 0x400u) | placed);
}

/* ============================================================================================================
 * The effects' race-state clear (routines/effects.py `eo_clear`, fn_1_68284 0x68554).
 * ============================================================================================================
 * Why it exists: the contact pass destroys a machine of a touching pair whose car object has 0x00200000 (fn_1_850C4
 * 0x8518C; set when a broken-down machine comes to rest, fn_1_2BA48 and fn_1_24A4C), and the game's own clear of it
 * (0x685F8) stands past a camera check (fn_1_66B8 at 0x6855C: in the local view, or a machine with a viewport). Left
 * to the game, a machine put back after a wreck explodes at its next contact unless the local camera saw it since: the
 * race then depends on which seat is local and on the racer watched.
 *
 * Two places, one rule:
 * - the program runs the effects task (fn_1_58694) whole, in every step, so the helper stands where the image puts it:
 *   the row `eo_clear` of rule-sites-mines.tsv calls sim_rule_effects_clear_site at 0x68554, before the camera check;
 * - a step that does not run the task (the comparison tool, sim_frame.c's EFFECTS with no presentation) makes the same
 *   write for every machine by sim_rule_effects_clear, as the update of each car effect would make it in this step.
 * Until 2026-11-17 the program had only the second, which it never reached: two games of one online race then split
 * at a wreck's next contact (the seat-swap check of app/tools/exact-gate.sh holds this).
 *
 * Which records: the effects task (fn_1_58694) walks the two pools, [.bss 0x6C848] 0xBE records and [.bss 0x6C84C]
 * 0xC8 records of 0xE8 bytes, when the phase (fn_1_3F0C8: .bss 0x3C2A, `extsh`) is not 0x28. A record is live when its
 * byte +0 (`extsb`) is not 0; the task counts its word +0x10 down and runs the update of its kind (+0xC, `lha`;
 * table .data 0x1D2EC) only when the count is not 0 after it and the byte +0 (`lbz`) is not 3 (else the record ends).
 * Kind 1's update is fn_1_5944C -> fn_1_68284. The car effects are made by fn_1_82724 (car model sets), one a machine
 * (+0x18 the racer index, +0x38 the machine's block, +0x10 0 from the memset), in pool 0 by fn_1_58E3C, while there is
 * room: the walk finds exactly the records the task would update. The pools are read, never written: natively the
 * counts +0x10 are not stepped, which for a car effect (0 at creation, so 0 again only after 2^32 steps) gives the
 * same answer as the stepped count.
 *
 * The update (fn_1_68284, r24 the record): r28 = (s16) +0x18, r27 = [+0x38] the machine, r30 = fn_1_868C0((s8) r28)
 * the car object (car objects + index x 0x440 while index < the machine count (s8) .bss 0x6D84A and the array is not
 * 0), r25 = 0 until 0x68580 (so 0 at the site), r31 = fn_1_864E8(r28) = the machine's flags word ([.bss 0x6D838] +
 * index x 0x620, +0). Every path reaches 0x68554 but one: with M+0x214 (`lhz`) not 0 the update returns while it is
 * below 180 (fn_1_71CA0, between the two reads, writes the record and makes effects, not M+0x214). At 0x68554 the
 * helper clears car object +0x390 bits 0x00200000 | 0x01000000 when r25 == 0 and r31 & 0x80 is clear; the game's own
 * clear past the camera check (0x685F8) then has nothing left to clear, and it is the same condition. */
#define EFFECT_POOL_0 SIM_BSS(0x6C848)
#define EFFECT_POOL_1 SIM_BSS(0x6C84C)
#define EFFECT_SIZE 0xE8u
#define EFFECT_CAR 1
#define CAR_BITS (0x00200000u | 0x01000000u)

/* eo_clear's helper at 0x68554 (r30 the car object, r31 the machine's flags, r25 the update's `active`): in a race
 * (the helper is installed by the frame routine), `cmpwi 25, 0; bne` / `andi. 0, 31, 0x80; bne`, then the two bits */
void sim_rule_effects_clear_site(void *car_h, uint32_t flags, int32_t active)
{
    if (!sim_img_race_on())
        return;
    if (active != 0 || (flags & 0x80u))
        return;
    uint32_t car = SIM_A(car_h);
    sim_s32(car + 0x390u, sim_g32(car + 0x390u) & ~CAR_BITS);
}

static void effects_car_clear(uint32_t e)
{
    int32_t id = (int16_t)sim_g16(e + 0x18u);
    uint32_t machine = sim_g32(e + 0x38u);
    uint32_t car = 0;                                            /* fn_1_868C0 */
    if ((int8_t)id < (int8_t)sim_g8(SIM_MACHINE_N) && sim_g32(CAR_OBJECTS) != 0)
        car = sim_g32(CAR_OBJECTS) + (uint32_t)(int32_t)(int8_t)id * CAR_OBJECT_SIZE;
    uint32_t flags = sim_g32(sim_g32(SIM_MACHINE_ARRAY) + (uint32_t)id * SIM_IMG_MACHINE_SIZE);   /* fn_1_864E8 */
    uint32_t restoring = sim_g16(machine + 0x214u);
    if (restoring != 0 && restoring < 180u)
        return;
    /* car 0 is the game's own fault (it reads +0x3BA of it first): the arena stops on the unmapped address too */
    sim_rule_effects_clear_site(sim_host(car), flags, 0);
}

void sim_rule_effects_clear(void)
{
    if (!sim_img_race_on())                  /* the helper is installed by the frame routine: a race only */
        return;
    if ((int16_t)sim_g16(SIM_PHASE) == 0x28)
        return;
    static const struct { uint32_t pool, count; } pools[2] = {{EFFECT_POOL_0, 0xBE}, {EFFECT_POOL_1, 0xC8}};
    for (int p = 0; p < 2; p++) {
        uint32_t e = sim_g32(pools[p].pool);
        for (uint32_t n = pools[p].count; n > 0; n--, e += EFFECT_SIZE) {
            if ((int8_t)sim_g8(e) == 0)
                continue;
            if (sim_g32(e + 0x10u) - 1u == 0 || sim_g8(e) == 3)
                continue;                    /* the record ends in this step: no update */
            if ((int16_t)sim_g16(e + 0xCu) == EFFECT_CAR)
                effects_car_clear(e);
        }
    }
}

/* ============================================================================================================
 * The leader's gap popup (sites_leadergap.py, fn_1_327F8 0x32A00): in a race the popup is started in the step right
 * after its flag is set (fn_1_15E44C, the frame's own taker), so the HUD entry, its timer and the countdown task it
 * adds to list 13 are the step's, as the recomp's image makes them. The row calls fn_1_15E44C itself under
 * sim_rule_race_on() (sim_rules_core.c): no C of its own here.
 * ============================================================================================================ */
