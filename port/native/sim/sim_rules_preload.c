/* sim_rules_preload.c: what the image's frame routine reads from the disc on the black frame before the start gate,
 * after mines_preload and mode_preload (sites.py `frame`: mines_preload, mode_preload, mode_story, results_preload,
 * monitors_preload), and the results screen's loads of what results_preload read (sites.py results_load, at
 * fn_1_3B11C's three `bl fn_1_48004`; rule-sites-preload.tsv). Each function reads and writes the words its image
 * routine does, in the routine's order, and calls the game's own functions with the routine's arguments, so the main
 * heap is laid out as the recomp lays it (heap.py on m93's dumps). None of it is read by a step: the blocks are taken
 * from the top of the main heap's largest free block, and only when RESULTS_RESERVE stays beyond them (build.py).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

#define MAIN_HEAP 0x801A6410u                /* the executable's: the main heap's index */
#define HEAP_TABLE 0x801A6744u               /* the executable's: the heaps' table, 12 bytes a heap, +4 its free list */
#define LANGUAGE 0x801A66B4u                 /* the executable's: the language, an index into a group's names */
#define RESULTS_RESERVE 0x50000u             /* build.py */
#define FILE_NAME SIM_DATA(0x1A368)          /* results_preload's allocation tag ("bitmap.c") */
#define GROUPS SIM_DATA(0xFCD4)              /* bitmap.c's groups, 0x28 bytes each: +0 loaded, +4 the names by language */
#define PILOTS SIM_DATA(0x1A2B4)             /* the pilots' portrait groups, a word a character */
#define HEADER SIM_BSS(0x3E000)              /* lbl_1_bss_3E000: bitmap.c's 0x20 bytes for a packed file's header */
#define ARCHIVE SIM_DATA(0x3F188 + 0x1F4)    /* "jpeg/compo.arc" (sites_monitors.py) */
#define U8_MAGIC 0x55AA382Du

typedef uint32_t (*heap_alloc_fn)(uint32_t heap, uint32_t size);
typedef void (*heap_free_fn)(uint32_t heap, uint32_t block, const char *name, int line);
typedef int (*file_open_fn)(void *name, void *info);
typedef uint32_t (*file_read_fn)(void *info, void *buffer, uint32_t size, uint32_t offset);
typedef uint32_t (*file_close_fn)(void *info);
typedef void (*group_load_fn)(int32_t index);
typedef int16_t (*character_fn)(int16_t machine);

/* The file record fn_1_45730 fills (the routines' sp + 8): DVDFileInfo is 0x3C bytes; room to spare. */
typedef struct { _Alignas(8) uint8_t bytes[0x80]; } file_info;

static uint32_t heap_alloc(uint32_t heap, uint32_t size)
{
    /* fn_1_45D0: retail also passes the tag's name and a line in r5/r6, read only for its failure report */
    return ((heap_alloc_fn)sim_fn_host(SIM_TEXT(0x45D0)))(heap, size);
}
static void heap_free(uint32_t heap, uint32_t block, int line)
{
    ((heap_free_fn)sim_fn_host(SIM_TEXT(0x46B4)))(heap, block, SIM_P(const char, FILE_NAME), line);
}
static int file_open(uint32_t name, file_info *info)
{
    return ((file_open_fn)sim_fn_host(SIM_TEXT(0x45730)))(SIM_P(void, name), info);
}
static int32_t file_read(file_info *info, uint32_t buffer, uint32_t size, uint32_t offset)
{
    return (int32_t)((file_read_fn)sim_fn_host(SIM_TEXT(0x458A0)))(info, SIM_P(void, buffer), size, offset);
}
static void file_close(file_info *info) { ((file_close_fn)sim_fn_host(SIM_TEXT(0x45850)))(info); }

/* The main heap's largest free block (the routines' walk of its free list) */
static uint32_t largest_free(uint32_t heap)
{
    uint32_t node = sim_g32(sim_g32(HEAP_TABLE) + heap * 12u + 4u), largest = 0;
    for (; node != 0; node = sim_g32(node + 4u))
        if (sim_g32(node + 8u) > largest)
            largest = sim_g32(node + 8u);
    return largest;
}

/* The frame and the test every preload of the frame routine makes: the race's set-up (.bss 0x960 = 2), the phase 0x27
 * (the black frame before the start gate), .bss 0x26C28 = 1 */
static int preload_frame(void)
{
    return (int16_t)sim_g16(SIM_BSS(0x960)) == 2 && (int16_t)sim_g16(SIM_PHASE) == 0x27
        && sim_g32(SIM_BSS(0x26C28)) == 1;
}

/* mode_story (sites_modehud.py): the story's picture group 0xBA loaded once with fn_1_47F74, on the frame the mode's
 * block is taken (MODES +0 = 1), when the core says the mode shows one of them (MODE_HUD_FLAGS's
 * MODE_STORY_PICTURES); MODE_HUD_FLAGS +8 says it was. */
#define STORY_GROUP 0xBA
void sim_rule_mode_story(void)
{
    if (!sim_img_race_on())                  /* the frame routine is entered only in a race (sites.py `frame`) */
        return;
    if ((sim_g32(SIM_IMG_MODE_HUD_FLAGS) & SIM_IMG_MODE_STORY_PICTURES) == 0)
        return;
    if (sim_g32(SIM_IMG_MODE_HUD_FLAGS + 8u) != 0)
        return;
    if (sim_g32(SIM_IMG_MODES) != 1)
        return;
    sim_s32(SIM_IMG_MODE_HUD_FLAGS + 8u, 1);
    ((group_load_fn)sim_fn_host(SIM_TEXT(0x47F74)))(STORY_GROUP);
}

/* results_preload (sites.py): the results screen's three packed bitmap groups (0x97, 0x99 and the player's pilot's
 * portrait) read into the main heap once. PRELOAD +0 the state (0 not tried, 1 trying, 2 read, 3 not read), +4 + 8k
 * the group, +8 + 8k its packed file's address (0: not read), +28 loads served from memory, +32 the largest free block
 * when it was tried. The three are taken together at the top of the largest free block (a filler below them taken
 * first and given back), and only when RESULTS_RESERVE stays beyond them. */
#define P SIM_IMG_PRELOAD
static uint32_t group_name(uint32_t k)
{
    uint32_t entry = GROUPS + sim_g32(P + 4u + 8u * k) * 0x28u;
    return sim_g32(entry + sim_g32(LANGUAGE) * 4u + 4u);
}
void sim_rule_results_preload(void)
{
    if (!sim_img_race_on())
        return;
    if (sim_g32(P) != 0)
        return;
    if (!preload_frame())
        return;
    sim_s32(P, 1);
    sim_s32(P + 4u, 0x97);
    sim_s32(P + 12u, 0x99);
    int8_t machine = (int8_t)sim_g8(SIM_IMG_RACE + SIM_IMG_RACE_MACHINES);
    if ((uint8_t)machine == SIM_IMG_CUSTOM_ID)
        machine = (int8_t)sim_g8(SIM_IMG_RACE + SIM_IMG_RACE_CUSTOM + 28u);
    int16_t character = ((character_fn)sim_fn_host(SIM_TEXT(0x12C930)))(machine);
    sim_s32(P + 20u, sim_g32(PILOTS + (uint32_t)(int32_t)character * 4u));
    file_info info;
    uint32_t sizes[3], total = 0;
    for (uint32_t k = 0; k < 3; k++) {
        if (file_open(group_name(k), &info) == 0)
            goto none;
        int32_t got = file_read(&info, HEADER, 0x20, 0);
        file_close(&info);
        if (got < 0)
            goto none;
        sizes[k] = (__builtin_bswap32(sim_g32(HEADER)) + 0x27u) & ~0x1Fu;  /* lwbrx: the packed size, little-endian */
        total += sizes[k] + 0x20u;
    }
    uint32_t heap = sim_g32(MAIN_HEAP), largest = largest_free(heap);
    sim_s32(P + 32u, largest);
    if (largest < total + RESULTS_RESERVE)
        goto none;
    uint32_t filler = heap_alloc(heap, largest - total - 0x60u);
    if (filler == 0)
        goto none;
    uint32_t blocks[3];
    for (uint32_t k = 0; k < 3; k++)
        blocks[k] = heap_alloc(heap, sizes[k]);
    heap_free(heap, filler, 0x7003);
    for (uint32_t k = 0; k < 3; k++) {
        if (blocks[k] == 0 || file_open(group_name(k), &info) == 0)
            continue;
        int32_t got = file_read(&info, blocks[k], sizes[k], 0);
        file_close(&info);
        if (got >= 0)
            sim_s32(P + 8u + 8u * k, blocks[k]);
    }
    sim_s32(P, 2);
    return;
none:
    sim_s32(P, 3);
}

/* results_load (sites.py), at fn_1_3B11C's three `bl fn_1_48004` (each with image 1): a group whose packed file
 * results_preload read is unpacked from memory, as fn_1_48004 -> fn_1_47AD4 would read it from the disc. The rows
 * (rule-sites-preload.tsv) say when the game is at one of those calls (sim_rule_results_site), and fn_1_47AD4's row
 * asks sim_rule_results_packed for the packed file: the routine's own sequence then follows in the game's text
 * (fn_1_48418, the GX sync, the image heap's block of the unpacked size + 0x10, the unpacker fn_1_12860, the cache
 * flush, and fn_1_47AD4's second half from 0x47D58 with arg2 0). +28 counts the loads served. */
static SIM_THREAD int s_results_site;   /* (a caller's word for its callee: the running thread's, sim_inst.h) */
void sim_rule_results_site(int on) { s_results_site = on; }
uint32_t sim_rule_results_packed(void *entry)
{
    if (!sim_img_race_on() || !s_results_site)
        return 0;
    const uint32_t group = (sim_guest(entry) - GROUPS) / 0x28u;
    for (uint32_t k = 0; k < 3; k++)
        if (sim_g32(P + 4u + 8u * k) == group) {
            const uint32_t packed = sim_g32(P + 8u + 8u * k);
            if (packed != 0)
                sim_s32(P + 28u, sim_g32(P + 28u) + 1u);
            return packed;
        }
    return 0;
}
#undef P

/* monitors_preload (sites_monitors.py): the hand-back monitors' five frames of the start's movie (jpeg/compo.arc, a
 * U8 archive), read once into one block of the main heap (MONITORS_BLOCK: the 128 x 128 RGBA8 texture, the decoder's
 * 16 KiB, five slots of 4 KiB), at the top of its largest free block (a filler below it taken first and given back),
 * when RESULTS_RESERVE stays beyond it. MONITORS +4 the state (0, 1 trying, 2 read, 3 not), +8 the block, +12 + 4i
 * each JPEG's size. Any failure gives the block back. The hand-back's drawing (routines/monitors.py) is not native. */
static const uint32_t MONITOR_FRAMES[5] = {66, 90, 120, 150, 180};
#define M SIM_IMG_MONITORS
void sim_rule_monitors_preload(void)
{
    if (!sim_img_race_on())
        return;
    if (sim_g32(M + 4u) != 0)
        return;
    if (!preload_frame())
        return;
    sim_s32(M + 4u, 1);
    const uint32_t size = SIM_IMG_MONITORS_BLOCK;
    uint32_t heap = sim_g32(MAIN_HEAP), largest = largest_free(heap);
    if (largest < size + RESULTS_RESERVE + 0x60u)
        goto none;
    uint32_t filler = heap_alloc(heap, largest - (size + 0x60u));
    if (filler == 0)
        goto none;
    uint32_t block = heap_alloc(heap, size);
    heap_free(heap, filler, 0x7103);
    if (block == 0)
        goto none;
    sim_s32(M + 8u, block);
    file_info info;
    if (file_open(ARCHIVE, &info) == 0)
        goto give_back;
    const uint32_t jpegs = block + 0x14000u;
    if (file_read(&info, jpegs, 0x20, 0) < 0 || sim_g32(jpegs) != U8_MAGIC || sim_g32(jpegs + 4u) != 0x20)
        goto close;
    for (uint32_t i = 0; i < 5; i++) {
        const uint32_t slot = jpegs + i * 0x1000u, node = 0x20u + 12u * (MONITOR_FRAMES[i] + 3u);
        if (file_read(&info, slot, 0x20, node) < 0 || sim_g8(slot) != 0)
            goto close;
        const uint32_t offset = sim_g32(slot + 4u), length = sim_g32(slot + 8u);
        if (length == 0 || length > 0xFE0u)
            goto close;
        sim_s32(M + 12u + 4u * i, length);
        if (file_read(&info, slot, (length + 31u) & ~31u, offset) < 0)
            goto close;
    }
    file_close(&info);
    sim_s32(M + 4u, 2);
    return;
close:
    file_close(&info);
give_back:
    heap_free(heap, block, 0x7104);
    sim_s32(M + 8u, 0);
none:
    sim_s32(M + 4u, 3);
}
#undef M
