/* menu_garage.c: the Garage's scene and build (menu_garage.h, README.md "The Garage").
 *
 * The scene is customize.rel's fn_3_20B3C (the game's garage, a mode of its own on the console only for the
 * GameCube's memory), done here by main.rel's own functions, which native already has:
 *   - the camera: the game's look-at fn_8006F038, the view kept in mtxB (lbl_8006DCDC);
 *   - the light: the game's light record .data 0x1E5C0, its direction scaled by 0.7 and turned 45 degrees, set by
 *     fn_1_F7870;
 *   - the stand: init/custom.gma's first model (CUSTOM_BASE) drawn by fn_1_55210, its materials flagged 0x20000 lit
 *     by a texture matrix that pulses with the frame counter (fn_1_56018, fn_1_560F0);
 *   - the machine on it, turning: a stock machine is a car object of its own loaded by fn_1_80CC4 and drawn by
 *     fn_1_870BC; a custom one a garage record of its own (0x81C0 bytes, the game's: its flags at +0, the three part
 *     entries at +0x81A4) whose parts fn_1_14DB48 loads into a parts record (0xA20) drawn by fn_1_14E2DC, its paint
 *     the record's (fn_1_151BDC), as customize.rel does (detail level 1).
 * The build is the launcher's CustomBuild (menu_garage.h); its names are the game's (fn_1_14FEAC for a custom machine,
 * the machines' table .data 0x28060, the pilots' .data 0x212A8, a part's own fn_1_14EA74).
 * Everything the loaders allocate goes to presentation memory (menu_pres.h): the game's heaps are never touched, so the
 * race behind steps on byte for byte as without the Garage. One stand: the machine being edited (the game shows four).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "sim_image.h"
#include "sim_arena.h"
#include "ppc_mtx.h"
#include "menu_internal.h"
#include "menu_garage.h"
#include "menu_pres.h"
#include "menu_inst.h"
#include "menu_gx.h"
#include "gfx.h"
#include "app_core.h"
#include "menu_emblem.h"
#include "menu_emblem_store.h"

/* main.rel's and main.dol's functions (the tree's units) */
extern void *fn_1_D3884(uint32_t path);                    /* a texture set (.tpl) loaded */
extern void *fn_1_D358C(void *path, void *tpl);             /* a model set (.gma) loaded, its textures from tpl */
extern int32_t fn_1_80CC4(int32_t id, int32_t mode, int32_t suffix, void *car);   /* a stock machine into a car object */
extern void fn_1_7F658(void *car);                          /* a car object's models freed */
extern void fn_1_12A734(int32_t archive);                   /* an archive given back */
extern void fn_1_870BC(void *car, int32_t lod, int32_t self, int16_t own, uint8_t colour, float scale);
extern void fn_1_55210(void *model);
extern void fn_1_F7870(uint32_t light);
extern void fn_8006F038(void *eye, void *look, int16_t roll);
extern void fn_80072558(void);
extern void fn_1_545B8(void);
extern uint32_t fn_1_56018(int32_t on);
extern void fn_1_560F0(int32_t index, void *m);
extern void GXSetProjectionv(float *v);
extern void GXGetProjectionv(float *v);
extern void fn_80038F10(float *v);                          /* GXGetViewportv */
extern void fn_80038EEC(float x, float y, float w, float h, float n, float f);   /* GXSetViewport */
extern void GXGetScissor(uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
extern void fn_80074188(uint32_t x, uint32_t y, uint32_t w, uint32_t h);         /* GXSetScissor */
extern void fn_1_14DB48(void *record, void *parts, uint32_t levels);   /* a record's three parts loaded */
extern void fn_1_14DBCC(void *parts);                       /* a parts record's models freed */
extern void fn_1_14E2DC(void *parts, int16_t level, float alpha);
/* one part alone (PARTS' thumbnails): the parts loader's own steps (fn_1_14DB48's: the archives' folder, then the three
 * slots' part numbers, -1 none, with the detail levels' bits), and the three draws fn_1_14E2DC is made of (the body; a
 * cockpit or a booster at a point) */
extern void fn_1_12AB38(void *folder);
extern void fn_1_14D728(void *packet, void *parts);
extern void fn_1_14DEC8(void *parts, void *cockpit_point, void *booster_point, int16_t level, int32_t keep, float alpha);
extern void fn_1_14E09C(void *parts, void *point, int16_t level, int32_t keep, float alpha);
extern void fn_1_14E1E0(void *parts, void *point, int16_t level, int32_t keep, float alpha);
extern void fn_1_151BDC(uint32_t record);                   /* the paint's record for the next custom draw */
extern char *fn_1_14FEAC(int16_t body, int16_t cockpit, int16_t booster, char *out, int16_t language);
extern char *fn_1_14EA74(int16_t part, char *out, int16_t language);
extern void fn_1_133E04(int32_t frame_parts, int32_t short_bands);   /* the menus' backdrop (init/sel) */
/* the race's machine creation (the live swap): the set-up's model loader, the burner's records, the pilots, the
 * racer's creation and its CPU driver's, a custom machine's stats and the seat entry's parts */
extern void fn_1_818BC(void *entries, uint32_t count, int32_t mode);
extern void fn_1_983CC(void *runtime, void *entries);
extern void fn_1_98840(void *node);
extern void fn_1_987D0(uint32_t address);
extern void fn_1_A7294(void *objects, uint32_t count);
extern void fn_1_A744C(void *objects, uint32_t count);
extern void fn_1_A7728(void *object);
extern void fn_1_A75DC(void *object, void *colour);
extern uint32_t fn_80077D40(void *textures);
extern void fn_1_2277C(void *car, void *desc);
extern void fn_1_C489C(void *car);
extern void fn_1_14F6F8(void *body, void *cockpit, void *booster, void *out);
extern void fn_1_14F38C(void *entry, void *record);
int sim_rule_seat_row(int32_t seat, void *dest);
void sim_rule_host_band_hook(void (*hook)(uint32_t band));   /* sim_rules_picture.c: fn_1_133E04's parts told */
void *sim_rule_custom_record(int32_t seat);
void menu_tune_exe_dir(char *out, size_t size);
int app_core_car_copy(uint32_t from, uint32_t size, int machine, uint32_t *at, int *main, int *variant);
int app_core_car_paint(uint32_t at, int machine, int main, int variant, uint32_t rgb, int stock);
int app_core_machine_swatches(int machine, uint32_t out[4]);
void app_core_custom_entry(uint8_t *entry, const uint32_t parts[3], uint32_t pilot, const uint32_t colours[3]);
/* the Garage's own instance (app_races.c, README-instances.md "The Garage object"): weak, so a program without it
 * (gfx/build.sh's) loads in its one arena */
__attribute__((weak)) int app_garage_boot(void);
__attribute__((weak)) int app_garage_on(void);
__attribute__((weak)) void app_garage_call(void (*fn)(void *), void *arg);
__attribute__((weak)) int app_garage_post(void (*fn)(void *), void *arg);
__attribute__((weak)) int app_garage_busy(void);
__attribute__((weak)) void app_garage_yield(void);
extern void (*app_garage_away)(void) __attribute__((weak));
extern void (*app_garage_back)(void) __attribute__((weak));
static double wall_ms(void);
void app_dvd_mark(const char *what) __attribute__((weak));   /* app_dvd.c: the disc's counts in the log */
static int inst_on(void) { return app_garage_on && app_garage_on(); }
/* fn(arg) where the Garage's models live: inside its instance (its archive table, its common textures, the garage zone
 * of presentation memory), or here without one */
static void in_garage(void (*fn)(void *), void *arg)
{
    if (inst_on())
        app_garage_call(fn, arg);
    else
        fn(arg);
}
/* the program's sound (app_sound.c): weak, so a menu built into a program without it (gfx/build.sh's) has none */
__attribute__((weak)) void app_sound_garage_open(void);
__attribute__((weak)) void app_sound_garage(float to_garage);

#define LIGHT_RECORD SIM_DATA(0x1E5C0)    /* the game's light record (0x34 bytes) the garage starts from */
#define CAR_COMMON SIM_BSS(0x6D82C)       /* lbl_1_bss_6D82C: the machines' common textures (carcmntex.tpl): the Garage
                                           * instance's own (its first load's, fn_1_80294 / fn_1_14D8DC load them when
                                           * none), or without one the race's */
#define GARAGE_ROOM 0x000000FFu           /* the picture cleared before the backdrop draws over it */
#define MENU_SETS SIM_BSS(0x38460)        /* lbl_1_bss_38460: the menus' model sets by slot (fn_1_411D4), +0x38 their
                                           * texture sets; slot 1 init/sel, the backdrop's */
#define FRAME_COUNT 0x801A66A0u           /* lbl_801A66A0: the game's frame counter, the garage's turntable clock */
#define CAR_SIZE 0x440u
#define CAR_ARCHIVE 0x324u                /* the car object's archive number (customize.rel's CustomizeEntry.value) */
#define DEG2S 182.04444885253906f         /* degrees to the game's 16-bit angles */
#define PAINT_RECORD SIM_BSS(0x8ED88)     /* lbl_1_bss_8ED88: the record fn_1_151BDC names (the race's own after us) */
#define MACHINE_TABLE SIM_DATA(0x28060)   /* the 41 machines' 0xB4-byte records, +0 the name */
#define PILOT_NAMES SIM_DATA(0x212A8)     /* the 41 pilots' names, by machine id */
#define MACHINE_FILES SIM_DATA(0x1F4FC)   /* the 41 machines' file names (car.c lbl_1_data_1F4FC), by machine id */
#define PART_COLOURS SIM_RODATA(0xD048)   /* the 75 parts' four stock colour words (PartColours.cs) */
#define RECORD_SIZE 0x81C0u               /* a garage record */
#define RECORD_ENTRY 0x81A0u              /* its parts entry: the race block's custom entry's shape */
#define PARTS_SIZE 0xA20u                 /* a parts record */
#define PARTS_LEVEL 1                     /* customize.rel's detail level (lbl_3_bss_20848) */
#define PAINT_SLOT 1u                     /* a colour word's low byte (facts PART_PAINT_SLOT) */

static struct {
    int ready;
    uint32_t scratch;                     /* 0x400 bytes: paths, vectors, the light, the projection, two matrices,
                                           * names at 0x300 */
    uint32_t tpl, gma;                    /* init/custom */
    uint32_t base_model;                  /* CUSTOM_BASE */
    uint32_t sel_tpl, sel_gma;            /* init/sel: the backdrop the game's garage and select screens draw */
    uint32_t car;                         /* the stand's car object (0x440): a stock machine */
    int car_loaded, car_id;
    inst_ref car_own, parts_own;          /* the instance whose tables hold the loaded models' bookkeeping (their archive
                                           * slots): used or freed through no other (menu_inst.h) */
    struct car_copy *car_paint;           /* the stand's car's texture copy (own paint) */
    uint32_t record, parts;               /* the stand's garage record and parts record: a custom machine */
    int parts_loaded, parts_id[3];
    uint32_t common;                      /* the race's common textures when the stand was loaded (a course switch
                                           * makes them anew: the stand is loaded again) */
    garage_build edit;                    /* the build edited */
    garage_build view;                    /* what the stand shows: `edit`, or a preview of another */
    garage_build on;                      /* what the models above hold (the stand's set: `view` once shown) */
    int previewing;
    int shown;                            /* 1 when the stand shows `view` (or holds it loaded, to show at a flip) */
    int hold;                             /* garage_stand_hold: a new machine waits loaded for garage_stand_flip */
    garage_build raced;                   /* the build garage_race last gave the followed seat (its paint, which the
                                           * race block does not hold) */
    int raced_on;
    int emblems_again;                    /* a swap took the followed seat's emblems off: made again (demo_emblems_frame) */
    int look;                             /* garage_frame: 1 a race torn down (its step still running), 2 the next race
                                           * set up (the step stopped), 0 the seat has the look */
    int cut;                              /* a course switch's cut (garage_races_leaving): the new race's seat checked
                                           * against `raced` once it runs (a build raced while it loaded) */
    int painted;                          /* garage_races_shown painted the new race's seat before its first picture */
    garage_build kept;                    /* the build last kept in the player's settings (garage_keep) */
    int kept_on;
    uint32_t stats_record;                /* a garage record (RECORD_SIZE) the stats' letters are read through */
    int began;                            /* garage_begin once: a new player's setting is the game's default */
    float open[3][3];                     /* the parts' offsets (garage_open) */
    int drawn_parts;                      /* the last frame drew a parts machine: its turn, scale and points below */
    float drawn_turn, drawn_scale, drawn_point[2][3];
    int stand_parts;                      /* this frame's stand drew the parts record (garage_parts_measure) */
    /* the room's own clock and light, the race's never read while it draws: the race behind changes at a course
     * switch's cut (its frame counter starts again, its light is the course's), and the room went with it (the
     * backdrop's bands and the stand's pulse jumped, 2026-11-15) */
    uint32_t clock, clock_seen;           /* frames: the frame counter's steps, a jump of it (a cut) one frame */
    /* the backdrop as the last true picture drew it (garage_backdrop_host): the room's clock in it and its second
     * camera's view, the one its bands scroll under (the game's mtxB after fn_1_133E04; 3x4, row-major) */
    int band_ok;
    uint32_t band_clock;
    float band_view[12];
    uint8_t light[0x34];                  /* the light record as the room was loaded (in the Garage's instance) */
    int light_ok;
} G;

int garage_ready(void) { return G.ready; }

/* every write of ours into guest memory is told to the renderer (gfx_mem_written) */
static void put_str(uint32_t at, const char *s)
{
    memcpy(sim_host(at), s, strlen(s) + 1);
    gfx_mem_written(at, (uint32_t)strlen(s) + 1);
}
static void put_v3(uint32_t at, float x, float y, float z)
{
    sim_sf(at, x), sim_sf(at + 4, y), sim_sf(at + 8, z);
    gfx_mem_written(at, 12);
}
static void get_str(uint32_t at, char *out, size_t n)
{
    size_t i = 0;
    for (; at && i + 1 < n; i++)
        if (!(out[i] = (char)sim_g8(at + (uint32_t)i)))
            break;
    out[i] = 0;
}

/* ---- the build: the race block's words (core's CustomOfSeat) ---- */
static uint32_t stock_word(int part, int n) { return sim_g32(PART_COLOURS + (uint32_t)(part * 4 + n) * 4u); }

/* a part's colour word as a race carries it (CustomBuild.cs PartColourWords.Word) */
static uint32_t colour_word(const garage_build *b, int k)
{
    if (b->colour[k] == 0)
        return 0;
    if (b->colour[k] > 0)
        return (stock_word(b->part[k], b->colour[k] & 3) & 0xFFFFFF00u) | PAINT_SLOT;
    return (b->paint[k] & 0xFFFFFF00u) | PAINT_SLOT;
}

/* a custom build's three colour words as a garage record holds them (the game's own colour path, fn_1_151C9C, reads
 * the record: a part in its own colours is its stock colour 0 word there, never the race entry's 0) */
void garage_record_words(const garage_build *b, uint32_t out[3])
{
    for (int k = 0; k < 3; k++)
        out[k] = b->colour[k] == 0 ? (stock_word(b->part[k], 0) & 0xFFFFFF00u) | PAINT_SLOT : colour_word(b, k);
}

/* a part's colour from its colour word (colour_word's inverse): one of the part's stock colours when the word is
 * one, else its paint */
static void colour_of_word(garage_build *b, int k, uint32_t w)
{
    b->colour[k] = w ? -1 : 0;
    b->paint[k] = w & 0xFFFFFF00u;
    for (int n = 1; n < 4 && w; n++)
        if ((stock_word(b->part[k], n) & 0xFFFFFF00u) == (w & 0xFFFFFF00u))
            b->colour[k] = n, b->paint[k] = 0;
}

/* the TRAIL's colour and the race block's trail word (0x01RRGGBB, files.h RACE_TRAILS; 0 the game's own): RRGGBB00,
 * a hue at the trails' one level (menu_garage.h), wherever it comes from (the picker, the settings, the block) */
#define GARAGE_TRAIL_SEAT 0u
_Static_assert(SIM_TRAIL_BRIGHT == 204 && SIM_TRAIL_PALE == 51, "GARAGE_TRAIL_RICHNESS and _BRIGHTNESS are this level");
uint32_t garage_trail(uint32_t rgb) { return sim_trail_locked(rgb >> 8) << 8; }
static uint32_t trail_of_word(uint32_t w) { return garage_trail(w << 8); }
static uint32_t trail_word(uint32_t trail) { return trail ? 0x01000000u | trail >> 8 : 0; }

/* the followed seat's build now, from the race block (the demo's seat 0) */
static void read_racing(garage_build *b)
{
    memset(b, 0, sizeof *b);
    const uint32_t id = sim_g8(SIM_IMG_RACE + SIM_IMG_RACE_MACHINES + 0);
    b->machine = id <= 40 ? (int)id : 0;
    b->setting = sim_g8(SIM_IMG_RACE + SIM_IMG_RACE_SETTINGS + 0);
    const uint32_t e = SIM_IMG_RACE + SIM_IMG_RACE_CUSTOM;
    if (id == SIM_IMG_CUSTOM_ID && sim_g32(e) != 0) {
        b->custom = 1;
        for (int k = 0; k < 3; k++) {
            b->part[k] = sim_g8(e + 4 + 8u * (uint32_t)k) % 75;
            colour_of_word(b, k, sim_g32(e + 8 + 8u * (uint32_t)k));
        }
        b->pilot = sim_g8(e + 28) % 41;
        b->machine = b->pilot;
    }
    b->trail = trail_of_word(sim_g32(SIM_IMG_RACE + SIM_IMG_RACE_TRAILS + GARAGE_TRAIL_SEAT * SIM_IMG_TRAIL_ENTRY));
}

/* ---- own paint on a stock machine (core's paint.cpp, the race's rule for a racer's colour, one car at a time) ----
 * A car object's texture (+0x37C, one a colour slot) is a descriptor whose +8 is the loaded texture file; core finds
 * which stock file of the machine's two sets stands there, then paints it from that file or puts a stock file back. */
typedef struct car_copy {
    int found;                            /* 1 found, -1 looked for and none */
    inst_ref own;                         /* the car object's instance (the texture file is its model's) */
    uint32_t at;
    int main, variant, machine;
    uint32_t painted;                     /* on it now: 0 its own stock file, 1-4 stock file 0-3, else paint | 0xFF */
} car_copy;

static int car_copy_find(uint32_t obj, int machine, car_copy *c)
{
    memset(c, 0, sizeof *c);
    c->found = -1, c->machine = machine;
    c->own = inst_ref_here(obj);
    for (uint32_t k = 0; k < 4; k++) {
        const uint32_t t = sim_g32(obj + 0x37C + 4 * k), file = t ? sim_g32(t + 8) : 0;
        if (!file || !(pres_has(file, 32) || (file >= SIM_ARENA_RAM && file < SIM_ARENA_RAM + SIM_ARENA_RAM_SIZE)))
            continue;
        const uint32_t end = pres_has(file, 32) ? SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE : SIM_ARENA_RAM + SIM_ARENA_RAM_SIZE;
        const uint32_t size = end - file < 0x80000u ? end - file : 0x80000u;
        if (app_core_car_copy(file, size, machine, &c->at, &c->main, &c->variant) == 0 && c->at == file) {
            c->found = 1;
            return 0;
        }
    }
    fprintf(stderr, "garage: paint: no stock texture file of machine %d found on its car object\n", machine);
    return -1;
}

/* the copy in `rgb` (RRGGBB00 | FF), or (rgb 0) the set's stock file `stock` (0-3; -1 its own) in its place, as the
 * race's seat is (garage_frame) */
static void car_copy_paint(car_copy *c, uint32_t rgb, int stock)
{
    const int file = stock < 0 ? c->variant : stock & 3;
    const uint32_t key = rgb ? rgb : file == c->variant ? 0 : (uint32_t)file + 1;
    if (c->found != 1 || c->painted == key)
        return;
    if (!INST_OK(c->own, "the paint's texture copy")) {
        c->found = 0;
        return;
    }
    if (app_core_car_paint(c->at, c->machine, c->main, c->variant, rgb, rgb ? -1 : file) == 0)
        c->painted = key;
}

/* The room a load into the Garage zone asks before it starts, in ONE free block. The loads are the game's own (their
 * archive and LZ reads by OSAllocFromHeap on our heap): an allocation that fails there is written through as if it had
 * not (the owner's crash, 2026-11-30: a write at 0x12000 in fn_1_1304C, CHOOSE's archive with 8638 KiB of the zone free
 * but in pieces). A load short of room is not started (logged once until there is room again): the stand or CHOOSE's
 * cells stay as before a load, and are asked again. A machine (the stand): its archive, about 250-300 KiB, and its
 * read beside it (SWAP_ROOM's 1 MiB); CHOOSE: vehicle_sel.arc, 4778 KiB in one block, its two read buffers and the 41
 * machines' own blocks (49 KiB). The zone is never made anew here: it always holds the Garage's own (init/custom, the
 * stand's objects, the common textures), so it is never empty while the Garage's instance lives. */
#define MACHINE_ROOM 0x100000u
#define GRID_ROOM 0x580000u
static int room_short(uint32_t need, int *said, const char *what)
{
    const int zone = inst_on() ? PRES_GARAGE : pres_zone_here();
    const uint32_t largest = pres_zone_largest(zone);
    if (largest >= need) {
        *said = 0;
        return 0;
    }
    if (!*said)
        fprintf(stderr, "garage: %s not loaded: the %s zone's largest free block is %u KiB (%u KiB free), the load asks "
                "%u KiB in one block\n", what, pres_zone_name(zone), largest >> 10, pres_zone_free(zone) >> 10, need >> 10);
    *said = 1;
    return 1;
}

/* ---- the stand ---- */
static void free_car(void)
{
    if (!G.car_loaded)
        return;
    G.car_loaded = 0;
    if (!INST_OK(G.car_own, "the stand's car object"))
        return;                           /* (its archive slot is another table's: never freed through this one) */
    pres_enter();
    fn_1_7F658(sim_host(G.car));          /* fn_1_80F1C without its last step: the common textures stay the race's */
    const int32_t arc = (int32_t)sim_g32(G.car + CAR_ARCHIVE);
    if (arc != -1)
        fn_1_12A734(arc);
    pres_leave();
}

static void free_parts(void)
{
    if (!G.parts_loaded)
        return;
    G.parts_loaded = 0;
    if (!INST_OK(G.parts_own, "the stand's parts record"))
        return;
    pres_enter();
    fn_1_14DBCC(sim_host(G.parts));
    pres_leave();
}

/* a stock machine into the stand's car object (customize.rel fn_3_5D84's way: fn_1_80CC4(id, 1, 0, car)) */
static int load_stock(int id)
{
    free_car();
    memset(sim_host(G.car), 0, CAR_SIZE);
    gfx_mem_written(G.car, CAR_SIZE);
    pres_enter();
    const int32_t arc = fn_1_80CC4(id, 1, 0, sim_host(G.car));
    pres_leave();
    sim_s32(G.car + CAR_ARCHIVE, (uint32_t)arc);
    gfx_mem_written(G.car + CAR_ARCHIVE, 4);
    G.car_loaded = 1, G.car_id = id;
    G.car_own = inst_ref_here(G.car);
    G.car_paint->found = 0;               /* looked for at its first paint (before, it is the stock file) */
    return 0;
}

/* A custom build as the race block's entry, written by the match start's own writer (core's CustomEntry, through
 * app_core: the parts flag, each part's id and colour word, the pilot), or none (0s) for a stock one: both the stand's
 * record (its entry at +0x81A0, where the game's routines read a record's parts and colours) and the race block's
 * entry the followed seat races from (garage_leave) */
static void write_entry(uint32_t e, const garage_build *b)
{
    memset(sim_host(e), 0, 0x20);
    if (b->custom) {
        const uint32_t parts[3] = {(uint32_t)b->part[0], (uint32_t)b->part[1], (uint32_t)b->part[2]};
        const uint32_t words[3] = {colour_word(b, 0), colour_word(b, 1), colour_word(b, 2)};
        app_core_custom_entry((uint8_t *)sim_host(e), parts, (uint32_t)b->pilot, words);
    }
    gfx_mem_written(e, 0x20);
}

/* the stand's record (its flags word, which the game's loader reads, and its entry) and the parts' models
 * (customize.rel _prolog: fn_1_14DB48 with the detail level's bit) */
static void write_record(const garage_build *b)
{
    sim_s32(G.record, 0xC0000000u);
    gfx_mem_written(G.record, 4);
    write_entry(G.record + RECORD_ENTRY, b);
    /* a part in its own colours: the race entry's 0 (the race's custom_colour site reads it as the part's own), a
     * garage record's the part's stock colour 0 word, which the game's own path (fn_1_151C9C) paints with; a 0 there
     * painted the stand's parts white (g19: silver on the stand, yellow and pink in the race): garage_record_words */
    if (b->custom) {
        uint32_t words[3];
        garage_record_words(b, words);
        for (int k = 0; k < 3; k++)
            sim_s32(G.record + RECORD_ENTRY + 8 + 8u * (uint32_t)k, words[k]);
        gfx_mem_written(G.record + RECORD_ENTRY + 8, 0x18);
    }
}

static int load_custom(const garage_build *b)
{
    write_record(b);
    if (G.parts_loaded && G.parts_id[0] == b->part[0] && G.parts_id[1] == b->part[1] && G.parts_id[2] == b->part[2] &&
        inst_ref_mine(G.parts_own))
        return 0;                         /* a colour only: the record's words are read at each draw */
    free_parts();
    memset(sim_host(G.parts), 0, PARTS_SIZE);
    gfx_mem_written(G.parts, PARTS_SIZE);
    pres_enter();
    fn_1_14DB48(sim_host(G.record), sim_host(G.parts), 1u << PARTS_LEVEL);
    pres_leave();
    G.parts_loaded = 1;
    G.parts_own = inst_ref_here(G.parts);
    memcpy(G.parts_id, b->part, sizeof G.parts_id);
    return 0;
}

/* ---- the stand's sets: the models on it (a car object, a garage record and a parts record, and what is loaded into
 * them). Aurora decodes a frame after the game has gone on, from main memory as the game has left it by then (gfx_dev.c,
 * "Texture writes told"; the GPU reads a frame's list at the next frame's start), so a model the stand drew is never
 * freed at once: a change loads the new build into a set of its own (the next), shows it (stand_flip), and the set given
 * up is freed once Aurora has drawn every frame that drew it (stand_tick), as app_races.c frees a race after its cut.
 * Freed at once (before, 2026-11-15), the new model's load took its memory while Aurora still decoded the old model's
 * last two frames: the old machine drawn with the new one's bytes as its textures (confetti), two frames a change. The
 * shown set is G's own fields (car, record, parts and their flags: what every draw reads); a set is swapped into them
 * to be loaded or freed by the same code (set_swap, as thumb_swap does the thumbnail's). ---- */
typedef struct stand_set {
    uint32_t car, record, parts;
    int car_loaded, car_id, parts_loaded, parts_id[3];
    inst_ref car_own, parts_own;
    struct car_copy *car_paint;
    garage_build on;                      /* what it holds */
    int state;                            /* SET_FREE, SET_NEXT (loaded, never drawn), SET_GONE (drawn, given up) */
    uint64_t after;                       /* SET_GONE: its fence (gfx.h gfx_fence) when it was given up */
} stand_set;
enum { SET_FREE, SET_NEXT, SET_GONE };
#define STAND_SETS 3                      /* the next and two given up (a flip again within Aurora's two frames) */
static stand_set SETS[STAND_SETS];
static car_copy s_paints[STAND_SETS + 1];

static void set_swap(stand_set *x)
{
    uint32_t u;
    int i;
    u = G.car, G.car = x->car, x->car = u;
    u = G.record, G.record = x->record, x->record = u;
    u = G.parts, G.parts = x->parts, x->parts = u;
    i = G.car_loaded, G.car_loaded = x->car_loaded, x->car_loaded = i;
    i = G.car_id, G.car_id = x->car_id, x->car_id = i;
    i = G.parts_loaded, G.parts_loaded = x->parts_loaded, x->parts_loaded = i;
    for (int k = 0; k < 3; k++)
        i = G.parts_id[k], G.parts_id[k] = x->parts_id[k], x->parts_id[k] = i;
    inst_ref r;
    r = G.car_own, G.car_own = x->car_own, x->car_own = r;
    r = G.parts_own, G.parts_own = x->parts_own, x->parts_own = r;
    struct car_copy *c = G.car_paint;
    G.car_paint = x->car_paint, x->car_paint = c;
    const garage_build b = G.on;
    G.on = x->on, x->on = b;
}
static int grid_alloc(void);
static void grid_tick(void);
static void grid_drop(void);
static void set_free_in(void *arg)
{
    stand_set *x = (stand_set *)arg;
    set_swap(x);
    free_car(), free_parts();
    set_swap(x);
}
static void set_free(stand_set *x)
{
    in_garage(set_free_in, x);   /* (its models are the Garage's instance's: freed through its tables) */
    x->state = SET_FREE;
}
static stand_set *set_in(int state)
{
    for (int i = 0; i < STAND_SETS; i++)
        if (SETS[i].state == state)
            return &SETS[i];
    return 0;
}
/* each menu frame: the sets given up freed once Aurora has drawn the frames that drew them */
static void stand_tick(void)
{
    for (int i = 0; i < STAND_SETS; i++) {
        stand_set *x = &SETS[i];
        if (x->state != SET_GONE)
            continue;
        if (!gfx_fence_passed(x->after))
            continue;
        set_free(x);
    }
}
/* every set but the shown one freed at once (the race's tables go: garage_drop, a course switch's textures) */
static void stand_sets_drop(void)
{
    for (int i = 0; i < STAND_SETS; i++)
        if (SETS[i].state != SET_FREE)
            set_free(&SETS[i]);
}
/* the next set shown, the shown one given up */
static void stand_flip(void)
{
    stand_set *n = set_in(SET_NEXT);
    if (!n)
        return;
    set_swap(n);
    n->state = n->car_loaded || n->parts_loaded ? SET_GONE : SET_FREE;
    n->after = gfx_fence();
}

/* does the shown set (G's fields) hold b's models? (then a change is its colours only) */
static int holds(const garage_build *b)
{
    if (b->custom)
        return G.parts_loaded && G.parts_id[0] == b->part[0] && G.parts_id[1] == b->part[1] &&
               G.parts_id[2] == b->part[2] && inst_ref_mine(G.parts_own);
    return G.car_loaded && G.car_id == b->machine && inst_ref_mine(G.car_own);
}
/* b's models into the shown set: colours on the models it holds, else loaded anew (the parts record's colours are the
 * record's words, read at each draw; a stock machine's own paint on its texture copy) */
static void load_into(const garage_build *b)
{
    if (b->custom)
        load_custom(b);
    else if (!holds(b))
        load_stock(b->machine);
    if (!b->custom && G.car_loaded && G.car_paint) {
        /* a stock colour as own paint is: the copy given that colour's stock file (the game's draw's colour argument
         * left the stand in colour 1's look, 2026-11-15) */
        if (!G.car_paint->found && b->stock_colour != 0)
            car_copy_find(G.car, G.car_id, G.car_paint);
        car_copy_paint(G.car_paint, b->stock_colour < 0 ? b->stock_paint | 0xFFu : 0, b->stock_colour);
    }
    G.on = *b;
}

static int s_stand_short;                /* show_in: no room for the view's load (room_short): not shown */
/* the stand's build (`view`) onto it: on the shown models when they hold it, else into the next set, shown at once
 * or, held (THE ONE MACHINE CHANGE: menu.c garage_change), at garage_stand_flip (its loads in the Garage's instance) */
static void show_in(void *unused)
{
    const double t_load = wall_ms();
    (void)unused;
    if (!inst_on() && sim_g32(CAR_COMMON) != G.common) {   /* the race's textures made anew: everything again */
        free_car(), free_parts();
        stand_sets_drop();
        grid_drop();
        G.common = sim_g32(CAR_COMMON);
    }
    static int room_said;
    s_stand_short = !holds(&G.view) && room_short(MACHINE_ROOM, &room_said, "the stand's machine");
    if (s_stand_short)
        return;
    stand_set *n = set_in(SET_NEXT);
    if (holds(&G.view) || (!G.car_loaded && !G.parts_loaded)) {
        if (n)
            set_free(n);                  /* (back to the shown machine: the next one, never drawn, goes) */
        load_into(&G.view);
    } else {
        if (!n && (n = set_in(SET_FREE)) != 0)
            n->state = SET_NEXT;
        if (!n) {
            /* no set free (every one still drawn by Aurora): the oldest given up freed now, as before the sets */
            for (int i = 0; i < STAND_SETS && !n; i++)
                if (SETS[i].state == SET_GONE)
                    set_free(&SETS[i]), n = &SETS[i], n->state = SET_NEXT;
            fprintf(stderr, "garage: the stand's sets all in use: one given up freed before Aurora drew past it\n");
        }
        if (n) {
            set_swap(n);
            if (G.car_loaded && (G.view.custom || G.car_id != G.view.machine))
                free_car();               /* (its other kind's models: never drawn, freed at once) */
            if (G.parts_loaded && !G.view.custom)
                free_parts();
            load_into(&G.view);
            set_swap(n);
            if (!G.hold)
                stand_flip();
        } else
            load_into(&G.view);
    }
    static int said;
    char name[64];
    if (said++ < 40) {
        fprintf(stderr, "garage: %s on the stand%s, the %s zone %u KiB free (loaded in %.1f ms)\n", garage_name(&G.view, name, sizeof name),
                set_in(SET_NEXT) ? " (shown at the switch's fastest moment)" : "", pres_zone_name(pres_zone_here()),
                pres_free_bytes() >> 10, wall_ms() - t_load);
        if (app_dvd_mark)
            app_dvd_mark("the Garage's stand");
    }
}

/* ... once its common textures are there (without the Garage's instance, the race's: none during a course switch's
 * loader, when the stand is shown again at the next frame) */
static int show(void)
{
    G.shown = 0;
    if (!G.ready || (!inst_on() && sim_g32(CAR_COMMON) == 0))
        return -1;
    in_garage(show_in, 0);
    G.shown = !s_stand_short;             /* (short of room: asked again at the next draw) */
    return G.shown ? 0 : -1;
}

void garage_stand_hold(int on)
{
    G.hold = on != 0;
    if (!G.hold)
        stand_flip();
}
int garage_stand_pending(void) { return set_in(SET_NEXT) != 0; }
void garage_stand_flip(void) { stand_flip(); }

/* ---- the game's data ---- */
const char *garage_machine_name(int id, char *out, size_t n)
{
    get_str(id >= 0 && id <= 40 ? sim_g32(MACHINE_TABLE + (uint32_t)id * 0xB4u) : 0, out, n);
    return out;
}

const char *garage_machine_file(int id, char *out, size_t n)
{
    get_str(id >= 0 && id <= 40 ? sim_g32(MACHINE_FILES + 4u * (uint32_t)id) : 0, out, n);
    return out;
}

const char *garage_pilot_name(int id, char *out, size_t n)
{
    get_str(id >= 0 && id <= 40 ? sim_g32(PILOT_NAMES + 4u * (uint32_t)id) : 0, out, n);
    return out;
}

const char *garage_part_name(int part, char *out, size_t n)
{
    char *s = part >= 0 && part < 75 ? fn_1_14EA74((int16_t)part, (char *)sim_host(G.scratch + 0x300), 0) : 0;
    snprintf(out, n, "%s", s ? s : "");
    return out;
}

const char *garage_name(const garage_build *b, char *out, size_t n)
{
    if (!b->custom)
        return garage_machine_name(b->machine, out, n);
    char *s = fn_1_14FEAC((int16_t)b->part[0], (int16_t)b->part[1], (int16_t)b->part[2], (char *)sim_host(G.scratch + 0x300), 0);
    snprintf(out, n, "%s", s ? s : "");
    return out;
}

uint32_t garage_part_colour(int part, int n)
{
    return part >= 0 && part < 75 && n >= 0 && n < 4 ? stock_word(part, n) & 0xFFFFFF00u : 0;
}

uint32_t garage_machine_colour(int machine, int n)
{
    uint32_t sw[4];
    return n >= 0 && n < 4 && app_core_machine_swatches(machine, sw) == 0 ? sw[n] : 0;
}

/* ---- colours ---- */
void garage_part_stock(garage_build *b, int k, int n)
{
    if (k >= 0 && k < 3)
        b->colour[k] = n & 3, b->paint[k] = 0;
}

void garage_part_paint(garage_build *b, int k, uint32_t rgb)
{
    if (k >= 0 && k < 3)
        b->colour[k] = -1, b->paint[k] = rgb & 0xFFFFFF00u;
}

void garage_machine_stock(garage_build *b, int n) { b->stock_colour = n & 3, b->stock_paint = 0; }
void garage_machine_paint(garage_build *b, uint32_t rgb) { b->stock_colour = -1, b->stock_paint = rgb & 0xFFFFFF00u; }

uint32_t garage_colour_word(const garage_build *b, int k) { return k >= 0 && k < 3 ? colour_word(b, k) : 0; }

uint32_t garage_part_shown(const garage_build *b, int k)
{
    if (k < 0 || k >= 3)
        return 0;
    return b->colour[k] < 0 ? b->paint[k] & 0xFFFFFF00u : garage_part_colour(b->part[k], b->colour[k] & 3);
}

static void part_colour(garage_build *b, int k, int n, uint32_t rgb)
{
    if (n < 0)
        garage_part_paint(b, k, rgb);
    else
        garage_part_stock(b, k, n);
}

void garage_set_part_colour(int k, int n, uint32_t rgb)
{
    garage_build b = G.edit;
    part_colour(&b, k, n, rgb);
    garage_set(&b);
}

void garage_preview_part_colour(int k, int n, uint32_t rgb)
{
    garage_build b = G.edit;
    part_colour(&b, k, n, rgb);
    garage_preview(&b);
}

/* ---- the build ---- */
/* a colour of GARAGE_TEST_BUILD: 0-3 a stock colour (n), #RRGGBB own paint (n -1, rgb) */
static int test_colour(const char *t, uint32_t *rgb)
{
    if (t[0] == '#') {
        *rgb = (uint32_t)strtoul(t + 1, 0, 16) << 8;
        return -1;
    }
    return atoi(t) & 3;
}

/* GARAGE_TEST_BUILD (tests: the engine driven without a page): the edited build at the Garage's opening,
 * "custom BODY COCKPIT BOOSTER PILOT C0 C1 C2 SETTING" or "stock MACHINE C SETTING", a colour 0-3 or #RRGGBB, or
 * "saved N" the saved list's build N; GARAGE_TEST_LIST=1 writes the saved list's labels into the log */
static void test_build(garage_build *b)
{
    const char *e = getenv("GARAGE_TEST_BUILD");
    if (getenv("GARAGE_TEST_LIST")) {
        char label[96];
        const int count = garage_saved_count();
        for (int i = 0; i < count; i++)
            fprintf(stderr, "garage: saved %d: %s (file %d)\n", i, garage_saved_label(i, label, sizeof label),
                    garage_saved_at(i)->index);
    }
    char w[9][16];
    if (!e || !e[0])
        return;
    const int n = sscanf(e, "%15s %15s %15s %15s %15s %15s %15s %15s %15s", w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]);
    garage_build t = {0};
    uint32_t rgb = 0;
    if (n == 9 && !strcmp(w[0], "custom")) {
        t.custom = 1;
        for (int k = 0; k < 3; k++) {
            t.part[k] = 25 * k + atoi(w[1 + k]) % 25;
            const int c = test_colour(w[5 + k], &rgb);
            if (c < 0)
                garage_part_paint(&t, k, rgb);
            else
                garage_part_stock(&t, k, c);
        }
        t.pilot = t.machine = atoi(w[4]) % 41;
        t.setting = atoi(w[8]);
    } else if (n == 4 && !strcmp(w[0], "stock")) {
        t.machine = atoi(w[1]) % 41;
        const int c = test_colour(w[2], &rgb);
        if (c < 0)
            garage_machine_paint(&t, rgb);
        else
            garage_machine_stock(&t, c);
        t.setting = atoi(w[3]);
    } else if (n == 2 && !strcmp(w[0], "saved") && garage_saved_at(atoi(w[1]))) {
        char label[96];
        t = garage_saved_at(atoi(w[1]))->build;
        fprintf(stderr, "garage: test build: saved %d, %s\n", atoi(w[1]), garage_saved_label(atoi(w[1]), label, sizeof label));
    } else {
        fprintf(stderr, "garage: GARAGE_TEST_BUILD \"%s\" not read\n", e);
        return;
    }
    *b = t;
}

static void test_stats(void)
{
    garage_stats st;
    char name[64];
    for (int m = 0; m <= 40; m++) {
        const garage_build b = {.machine = m};
        if (garage_stats_of(&b, &st) == 0)
            fprintf(stderr, "garage: stats machine %d %s: %s%s%s %d kg\n", m, garage_machine_name(m, name, sizeof name),
                    st.letter_text[0], st.letter_text[1], st.letter_text[2], st.weight);
    }
    for (int p = 0; p < 75; p++) {
        float w;
        int g;
        char t[8];
        if (garage_part_stats(p, &w, &g, t, sizeof t) == 0)
            fprintf(stderr, "garage: stats part %d %s: grade %d %s %.1f kg\n", p, garage_part_name(p, name, sizeof name), g,
                    t, w);
    }
    if (garage_stats_of(&G.edit, &st) == 0)
        fprintf(stderr, "garage: stats edited %s: %s%s%s %d kg (parts %s %s %s)\n", garage_name(&G.edit, name, sizeof name),
                st.letter_text[0], st.letter_text[1], st.letter_text[2], st.weight, st.part_grade_text[0],
                st.part_grade_text[1], st.part_grade_text[2]);
}

void garage_begin(void)
{
    read_racing(&G.edit);
    if (G.raced_on && G.raced.custom == G.edit.custom && (G.edit.custom ? !memcmp(G.raced.part, G.edit.part, sizeof G.edit.part)
                                                                         : G.raced.machine == G.edit.machine))
        G.edit = G.raced;                 /* the racing build as given: its own paint too */
    else if (!G.edit.custom && sim_g32(SIM_BSS(0x6D83C))) {
        /* a stock machine's colour: its bit in the seat entry's colour byte (.bss 0x25E9C +8, a nibble a detail) */
        const uint32_t sel = sim_g8(SIM_BSS(0x25E9C) + 8), nib = (sel & 0x0Fu) ? sel & 0x0Fu : sel >> 4;
        G.edit.stock_colour = nib ? __builtin_ctz(nib) & 3 : 0;
    }
    /* a new player (no build of theirs raced yet): the machine select's own setting, not the demo seat's */
    if (!G.raced_on && !G.began)
        G.edit.setting = GARAGE_SETTING_DEFAULT;
    G.began = 1;
    test_build(&G.edit);
    if (getenv("GARAGE_TEST_STATS"))      /* tests: every stock machine's and part's stats, and the edited build's */
        test_stats();
    G.view = G.edit, G.previewing = 0;
    show();
}

void garage_get(garage_build *o) { *o = G.edit; }

void garage_set(const garage_build *b)
{
    G.edit = *b;
    G.view = G.edit, G.previewing = 0;
    show();
}

/* the edited stock machine's colour alone (the machine choice's X and Y, menu_mpick.c): on the build edited; on the
 * stand when it holds that machine (nothing is loaded for a colour); and on the build the followed seat races when
 * that is this machine, its car painted in the running demo at the next frame as a new race's seat is (garage_frame:
 * no swap). The Garage then opens on the colour (garage_begin takes the build raced) */
void garage_edit_look(int stock_colour, uint32_t paint)
{
    if (G.edit.custom)
        return;
    const int own = stock_colour < 0 && (paint & 0xFFFFFF00u);
    G.edit.stock_colour = own ? -1 : stock_colour < 0 ? 0 : stock_colour & 3;
    G.edit.stock_paint = own ? paint & 0xFFFFFF00u : 0;
    if (!G.previewing) {
        G.view = G.edit;
        if (G.shown && !G.on.custom && G.car_loaded && G.car_id == G.edit.machine)
            show();
    }
    if (G.raced_on && !G.raced.custom && G.raced.machine == G.edit.machine) {
        G.raced.stock_colour = G.edit.stock_colour, G.raced.stock_paint = G.edit.stock_paint;
        if (!G.look)
            G.look = 2;                   /* (a race being torn down keeps its own turn: the next one's set-up paints) */
    }
}

void garage_preview(const garage_build *b)
{
    G.view = *b, G.previewing = 1;
    show();
}

void garage_preview_end(void)
{
    if (!G.previewing)
        return;
    G.view = G.edit, G.previewing = 0;
    show();
}

int garage_same(const garage_build *a, const garage_build *b)
{
    if (a->custom != b->custom || a->setting != b->setting)
        return 0;
    if (!a->custom)
        return a->machine == b->machine && a->stock_colour == b->stock_colour &&
               (a->stock_colour >= 0 || (a->stock_paint & 0xFFFFFF00u) == (b->stock_paint & 0xFFFFFF00u));
    if (a->pilot != b->pilot)
        return 0;
    for (int k = 0; k < 3; k++)
        if (a->part[k] != b->part[k] || garage_colour_word(a, k) != garage_colour_word(b, k))
            return 0;
    return 1;
}

void garage_first_custom(const garage_build *from, garage_build *o)
{
    *o = *from;
    if (from->custom)
        return;
    o->custom = 1;
    o->pilot = from->machine;             /* the stock machine's pilot stays in it */
    for (int k = 0; k < 3; k++)
        o->part[k] = 25 * k, o->colour[k] = 0, o->paint[k] = 0;   /* CustomBuild.First's parts */
}

/* ---- saved builds: garage-builds.json in the Machines folder (app_paths.h APP_PATH_MACHINES; a test's GARAGE_BUILDS
 * first; with no folders at all, a test run's, beside the program as before), the match file's members (files_match.cpp)
 * written by garage_save, read by core's JSON reader (app_core_garage_builds) ---- */
static void builds_path_made(char *path, size_t n, int make)
{
    char dir[1024];
    const char *p = getenv("GARAGE_BUILDS");
    if (p && p[0])
        snprintf(path, n, "%s", p);
    else if (app_path_file(APP_PATH_MACHINES, "garage-builds.json", make, path, n) == 0)
        return;
    else {
        menu_tune_exe_dir(dir, sizeof dir);
        snprintf(path, n, "%sgarage-builds.json", dir);
    }
}
static void builds_path(char *path, size_t n) { builds_path_made(path, n, 0); }   /* (the folder made only to write) */

#define SAVED_MAX 4096                    /* builds the list holds (the file may have more: the first SAVED_MAX) */
static struct {
    garage_saved *at;                     /* SAVED_MAX, allocated at the first read */
    app_core_build *raw;
    int count, read;
    long long mtime, size;                /* the file when it was read */
} S;

/* a build of the file as the Garage's: its parts checked by kind and its colours from their words; 0 when the build
 * cannot be one (a part of another kind, a machine past the 41) */
static int saved_build(const app_core_build *r, garage_build *b)
{
    memset(b, 0, sizeof *b);
    b->setting = r->setting < 0 ? 50 : r->setting > 100 ? 100 : r->setting;
    if (r->custom) {
        b->custom = 1;
        for (int k = 0; k < 3; k++) {
            if (r->part[k] < 25 * k || r->part[k] >= 25 * (k + 1))
                return 0;
            b->part[k] = r->part[k];
            colour_of_word(b, k, r->word[k]);
        }
        if (r->pilot < 0 || r->pilot > 40)
            return 0;
        b->pilot = b->machine = r->pilot;
        return 1;
    }
    if (r->machine < 0 || r->machine > 40)
        return 0;
    b->machine = r->machine;
    if (r->stock_colour == -1)
        b->stock_colour = -1, b->stock_paint = r->stock_rgb & 0xFFFFFF00u;
    else
        b->stock_colour = r->stock_colour >= 0 ? r->stock_colour & 3 : 0;
    return 1;
}

static void saved_read(void)
{
    char path[1100];
    builds_path(path, sizeof path);
    struct stat st;
    const int there = stat(path, &st) == 0;
    const long long mtime = there ? (long long)st.st_mtime : -1, size = there ? (long long)st.st_size : -1;
    if (S.read && mtime == S.mtime && size == S.size)
        return;
    if (!S.at) {
        S.at = calloc(SAVED_MAX, sizeof *S.at), S.raw = calloc(SAVED_MAX, sizeof *S.raw);
        if (!S.at || !S.raw)
            return;
    }
    S.read = 1, S.mtime = mtime, S.size = size, S.count = 0;
    const int n = there ? app_core_garage_builds(path, S.raw, SAVED_MAX) : 0;
    int bad = 0;
    for (int i = 0; i < n && i < SAVED_MAX; i++) {
        garage_saved *o = &S.at[S.count];
        memset(o, 0, sizeof *o);
        if (!saved_build(&S.raw[i], &o->build)) {
            bad++;
            continue;
        }
        if (S.raw[i].name[0])
            snprintf(o->name, sizeof o->name, "%s", S.raw[i].name);
        else
            garage_name(&o->build, o->name, sizeof o->name);
        o->index = i;
        S.count++;
    }
    /* same-name builds told apart: each one's place among the builds of its name (the file's order), and how many */
    for (int i = 0; i < S.count; i++) {
        int before = 0, all = 0;
        for (int j = 0; j < S.count; j++)
            if (!strcmp(S.at[j].name, S.at[i].name))
                all++, before += j < i;
        S.at[i].same_name = before + 1, S.at[i].same_names = all;
    }
    fprintf(stderr, "garage: %d saved builds in %s%s", S.count, path, n < 0 ? " (unreadable)" : "");
    if (bad || n > SAVED_MAX)
        fprintf(stderr, " (%d left out: not builds; %d past %d)", bad, n > SAVED_MAX ? n - SAVED_MAX : 0, SAVED_MAX);
    fprintf(stderr, "\n");
}

int garage_saved_count(void)
{
    saved_read();
    return S.count;
}

const garage_saved *garage_saved_at(int i)
{
    saved_read();
    return i >= 0 && i < S.count ? &S.at[i] : NULL;
}

const char *garage_saved_label(int i, char *out, size_t n)
{
    const garage_saved *s = garage_saved_at(i);
    if (!s)
        snprintf(out, n, "%s", "");
    else if (s->same_names > 1)
        snprintf(out, n, "%s %d/%d", s->name, s->same_name, s->same_names);
    else
        snprintf(out, n, "%s", s->name);
    return out;
}

/* a name as a JSON string's characters */
static void json_text(char *out, size_t n, const char *s)
{
    size_t o = 0;
    for (; *s && o + 7 < n; s++) {
        const unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\')
            out[o++] = '\\', out[o++] = (char)c;
        else if (c < 0x20)
            o += (size_t)snprintf(out + o, n - o, "\\u%04x", c);
        else
            out[o++] = (char)c;
    }
    out[o] = 0;
}

int garage_seat_members(const garage_build *b, char *out, size_t n)
{
    if (b->custom)
        return snprintf(out, n, "\"custom\": {\"body\": %d, \"cockpit\": %d, \"booster\": %d, \"pilot\": %d, "
                        "\"colors\": [%u, %u, %u]}, \"setting\": %d", b->part[0], b->part[1], b->part[2], b->pilot,
                        colour_word(b, 0), colour_word(b, 1), colour_word(b, 2), b->setting);
    if (b->stock_colour < 0)              /* the match file's members: "color" an own paint, "stockColor" 0-3 */
        return snprintf(out, n, "\"machine\": %d, \"color\": {\"r\": %u, \"g\": %u, \"b\": %u}, \"setting\": %d",
                        b->machine, b->stock_paint >> 24, (b->stock_paint >> 16) & 255, (b->stock_paint >> 8) & 255,
                        b->setting);
    return snprintf(out, n, "\"machine\": %d, \"stockColor\": %d, \"setting\": %d", b->machine, b->stock_colour,
                    b->setting);
}

int garage_race_seat(const garage_build *b, char *out, size_t n)
{
    char members[400];
    garage_seat_members(b, members, sizeof members);
    if (!b->trail)
        return snprintf(out, n, "{%s}", members);
    char c[48];
    snprintf(c, sizeof c, "{\"r\": %u, \"g\": %u, \"b\": %u}", b->trail >> 24, (b->trail >> 16) & 255, (b->trail >> 8) & 255);
    return snprintf(out, n, "{%s, \"trail\": {\"normal\": %s, \"boost\": %s, \"sparks\": %s}}", members, c, c, c);
}

int garage_saved_rewrite(const int *order, int n)
{
    char path[1100], tmp[1110];
    builds_path_made(path, sizeof path, 1);
    saved_read();
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    int ok = fprintf(f, "[\n") > 0, w = 0;
    for (int i = 0; i < n; i++) {
        const garage_saved *s = garage_saved_at(order[i]);
        if (!s)
            continue;
        char text[400], members[400];
        json_text(text, sizeof text, s->name);
        garage_seat_members(&s->build, members, sizeof members);
        ok = ok && fprintf(f, "%s  {\"name\": \"%s\", %s}", w++ ? ",\n" : "", text, members) > 0;
    }
    ok = ok && fprintf(f, "\n]\n") > 0;
    ok = (fclose(f) == 0) && ok;
#ifdef _WIN32
    if (ok)
        remove(path);
#endif
    if (!ok || rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    S.read = 0;
    saved_read();
    return 0;
}

int garage_save(const garage_build *build)
{
    char path[1100];
    builds_path_made(path, sizeof path, 1);
    char *old = NULL;
    size_t n = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        const long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        old = malloc(size > 0 ? (size_t)size + 1 : 1);
        if (!old) {
            fclose(f);
            return -1;
        }
        n = size > 0 ? fread(old, 1, (size_t)size, f) : 0;
        fclose(f);
        old[n] = 0;
    }
    char *end = old ? strrchr(old, ']') : NULL;
    if (end)
        *end = 0;
    const garage_build *b = build ? build : &G.edit;
    char one[512], name[64], text[400], members[400];
    garage_name(b, name, sizeof name);
    json_text(text, sizeof text, name);
    garage_seat_members(b, members, sizeof members);
    snprintf(one, sizeof one, "  {\"name\": \"%s\", %s}", text, members);
    /* written beside and renamed over, so a cut-off write never loses the builds before it */
    char tmp[1110];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = fopen(tmp, "wb");
    if (!f) {
        free(old);
        return -1;
    }
    int ok;
    if (end && strchr(old, '{'))
        ok = fprintf(f, "%s,\n%s\n]\n", old, one) > 0;
    else
        ok = fprintf(f, "[\n%s\n]\n", one) > 0;
    ok = (fclose(f) == 0) && ok;
    free(old);
#ifdef _WIN32
    if (ok)
        remove(path);
#endif
    if (!ok || rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    S.read = 0;                           /* the list reads the file again */
    fprintf(stderr, "garage: saved %s into %s\n", name, path);
    return 0;
}

/* ---- The 0.6.x launcher's custom machines, brought into garage-builds.json once (customs-072) ----
 * The launcher kept the player's saved customs in its settings.json, "racer" "customs" (app_core.h
 * app_core_launcher_custom); the take-over (app_setup.h) makes that file ours and the list stays in it, but the Garage
 * reads only garage-builds.json. At the first start that has the list and no marker of this (LAUNCHER_CUSTOMS_TAKEN,
 * beside settings.json and the take-over's own: a start of 0.7.2 whatever version took over), each build the launcher
 * kept is added after the file's own machines, in the launcher's order: its parts and pilot, its colours as the race's
 * words (a stock colour 1-3 the part's own word from the disc's table, as PartColourWords.Word made it; a paint the
 * same RRGGBB), the setting it raced with in the launcher (the look of the racer's machine: app_settings_racer_get, as
 * QuickPlaySession sent it with any custom; no racer: a new build's). A build the file holds already (the same parts,
 * pilot and colours) is not added again; one the Garage cannot make is left out; the launcher's raced machine
 * (racer.custom) is added last when it is none of them. The racer is left as it is. "favourite" has no place in 0.7:
 * dropped. The file is written beside, read back and checked, then named; the marker only after it, so a machine
 * deleted since never comes back. Here, at the Garage's start, as the stock colours and the names are the game's. */
#define LAUNCHER_CUSTOMS_TAKEN "launcher-customs-taken.txt"
#define LAUNCHER_CUSTOMS_READ 64          /* the list's builds read (the launcher kept 12) */

static char *file_text(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *t = size >= 0 ? malloc((size_t)size + 1) : NULL;
    *n = t ? fread(t, 1, (size_t)size, f) : 0;
    fclose(f);
    if (t && *n != (size_t)size) {
        free(t);
        return NULL;
    }
    if (t)
        t[*n] = 0;
    return t;
}

/* a launcher build as the Garage's (0: it cannot be one, *why says so) */
static int launcher_build(const app_core_launcher_custom *l, int setting, garage_build *b, const char **why)
{
    *why = l->refused;
    if (l->refused)
        return 0;
    garage_build t;
    memset(&t, 0, sizeof t);
    t.custom = 1;
    for (int k = 0; k < 3; k++)
        t.part[k] = l->part[k];           /* (each of its kind: app_settings_launcher_customs refused any other) */
    for (int k = 0; k < 3; k++)
        if (l->stock[k] < 0)
            garage_part_paint(&t, k, l->paint[k]);
        else
            garage_part_stock(&t, k, l->stock[k]);
    app_core_build r;
    memset(&r, 0, sizeof r);
    r.custom = 1, r.pilot = l->pilot, r.setting = setting;
    for (int k = 0; k < 3; k++)
        r.part[k] = t.part[k], r.word[k] = colour_word(&t, k);
    if (!saved_build(&r, b)) {             /* (the file's own check, as a build read back from it) */
        *why = "the Garage cannot make it";
        return 0;
    }
    return 1;
}

/* the same machine: parts, pilot and colours (the setting not: CustomBuild.Equals) */
static int launcher_same(const garage_build *a, const garage_build *b)
{
    if (a->custom != b->custom || a->pilot != b->pilot)
        return 0;
    for (int k = 0; k < 3; k++)
        if (a->part[k] != b->part[k] || colour_word(a, k) != colour_word(b, k))
            return 0;
    return 1;
}

static void launcher_customs(void)
{
    static int asked;
    if (asked)
        return;
    asked = 1;
    char marker[1100], path[1100];
    struct stat st;
    if (!app_settings_on() || app_path_file(APP_PATH_PROGRAM, LAUNCHER_CUSTOMS_TAKEN, 0, marker, sizeof marker) != 0 ||
        stat(marker, &st) == 0)
        return;                           /* (no settings or folders; or brought at an earlier start: never again) */
    static app_core_launcher_custom L[LAUNCHER_CUSTOMS_READ];
    const int all = app_settings_launcher_customs(L, LAUNCHER_CUSTOMS_READ);
    if (all < 0)
        return;                           /* (no launcher's list: nothing to bring, nothing written, no marker) */
    const int listed = all < LAUNCHER_CUSTOMS_READ ? all : LAUNCHER_CUSTOMS_READ;
    builds_path_made(path, sizeof path, 0);
    const int there = stat(path, &st) == 0, had = there ? app_core_garage_builds(path, NULL, 0) : 0;
    if (had < 0) {
        fprintf(stderr, "garage: the 0.6.x launcher's %d custom machine%s not brought in: %s cannot be read (it is left "
                "as it is; again at the next start)\n", all, all == 1 ? "" : "s", path);
        return;
    }
    S.read = 0;
    saved_read();                         /* (the file's own machines, to find the ones there already) */
    app_core_build racer;
    const int racer_set = app_settings_racer_get(&racer) == 0;
    const int setting = racer_set ? racer.setting : GARAGE_SETTING_DEFAULT;
    garage_build *add = calloc(LAUNCHER_CUSTOMS_READ + 1, sizeof *add);
    char *text = NULL;
    if (!add)
        return;
    int n = 0, same = 0, left = 0, hearts = 0, raced = 0;
    for (int i = 0; i <= listed; i++) {
        garage_build b;
        const char *why = NULL;
        char name[64];
        if (i < listed) {
            hearts += L[i].favourite;
            if (!launcher_build(&L[i], setting, &b, &why)) {
                left++;
                fprintf(stderr, "garage: the launcher's custom machine %d of %d left out: %s (body %d, cockpit %d, booster "
                        "%d, pilot %d)\n", i + 1, all, why, L[i].part[0], L[i].part[1], L[i].part[2], L[i].pilot);
                continue;
            }
        } else {                          /* the one the launcher raced, when it is none of its saved ones */
            app_core_build r = racer;
            r.setting = setting;
            if (!racer_set || !racer.custom || !saved_build(&r, &b))
                break;
            raced = 1;
        }
        int found = 0;
        for (int j = 0; j < S.count && !found; j++)
            found = launcher_same(&S.at[j].build, &b);
        for (int j = 0; j < n && !found; j++)
            found = launcher_same(&add[j], &b);
        if (i == listed) {
            raced = found ? 2 : 1;        /* (2: among the machines there already) */
            if (found)
                break;
        } else if (found) {
            same++;
            fprintf(stderr, "garage: the launcher's custom machine %d of %d is there already: %s\n", i + 1, all,
                    garage_name(&b, name, sizeof name));
            continue;
        }
        add[n++] = b;
    }
    /* the file: its own text kept as it is up to its last ']', the builds after it (garage_save's way) */
    int ok = 1;
    if (n) {
        size_t old_n = 0;
        char *old = there ? file_text(path, &old_n) : NULL;
        char *end = old ? strrchr(old, ']') : NULL;
        if (end)
            *end = 0;
        const int keep = end && strchr(old, '{');
        const size_t cap = (keep ? strlen(old) : 0) + (size_t)n * 1024 + 16;   /* (a build's line: under 800) */
        text = malloc(cap);
        size_t t = text ? (size_t)snprintf(text, cap, "%s", keep ? old : "[\n") : 0;
        for (int j = 0; text && j < n; j++) {
            char nm[64], esc[400], members[400];
            garage_name(&add[j], nm, sizeof nm);
            json_text(esc, sizeof esc, nm);
            garage_seat_members(&add[j], members, sizeof members);
            t += (size_t)snprintf(text + t, cap - t, "%s  {\"name\": \"%s\", %s}", keep || j ? ",\n" : "", esc, members);
        }
        if (text)
            t += (size_t)snprintf(text + t, cap - t, "\n]\n");
        free(old);
        ok = text && t < cap;
        if (!there)
            builds_path_made(path, sizeof path, 1);   /* (its folder made now: the same path) */
        /* beside, read back byte for byte and as builds (the file's own and these), then named */
        char part[1110];
        snprintf(part, sizeof part, "%s.new", path);
        FILE *f = ok ? fopen(part, "wb") : NULL;
        ok = f && fwrite(text, 1, t, f) == t;
        if (f)
            ok = (fclose(f) == 0) && ok;
        size_t back_n = 0;
        char *back = ok ? file_text(part, &back_n) : NULL;
        ok = back && back_n == t && !memcmp(back, text, t) && app_core_garage_builds(part, NULL, 0) == (keep ? had : 0) + n;
        free(back);
#ifdef _WIN32
        if (ok && there)
            ok = remove(path) == 0;
#endif
        if (!ok || rename(part, path) != 0) {
            remove(part);
            ok = 0;
        }
    }
    char line[1600];                      /* (the path, up to 1100, and the words) */
    snprintf(line, sizeof line, "the 0.6.x launcher's custom machines (settings.json racer.customs, %d there): %d brought "
             "into %s, %d there already, %d left out%s%s; %d marked favourite (the 0.7 Garage has no favourites: "
             "dropped); the setting %d (%s); the racer left as it was", all, n - (raced == 1), path, same, left,
             raced == 1 ? ", and the machine it raced (racer.custom) after them"
             : raced == 2 ? ", the machine it raced (racer.custom) among them" : "",
             all > listed ? " (the list's first 64 read)" : "", hearts, setting,
             racer_set ? "the racer's machine's, as the launcher raced every custom" : "a new build's: no racer");
    if (!ok) {
        fprintf(stderr, "garage: %s could not be written: %s NOT done, again at the next start\n", path, line);
    } else {
        for (int j = 0; j < n; j++) {
            char nm[64];
            fprintf(stderr, "garage: brought from the launcher: %s (body %d, cockpit %d, booster %d, pilot %d, colours %08X "
                    "%08X %08X, setting %d)\n", garage_name(&add[j], nm, sizeof nm), add[j].part[0], add[j].part[1],
                    add[j].part[2], add[j].pilot, colour_word(&add[j], 0), colour_word(&add[j], 1),
                    colour_word(&add[j], 2), add[j].setting);
        }
        char said[1700];
        snprintf(said, sizeof said, "%s\nthis file says so: never again (a machine deleted since stays deleted)\n", line);
        FILE *f = fopen(marker, "wb");
        int m = f && fputs(said, f) >= 0;
        if (f)
            m = (fclose(f) == 0) && m;
        fprintf(stderr, "garage: %s; %s\n", line, m ? marker : "its marker could not be written: again at the next start "
                "(what is in stays: nothing added twice)");
        S.read = 0;
        saved_read();
    }
    free(text);
    free(add);
}

/* ---- the live swap (route C): the followed seat's machine made anew in the running race ----
 * What the race's set-up does for a seat (fn_1_3522C: fn_1_83070 makes the racers, fn_1_82724 their car objects), done
 * again for the one seat with the game's own functions:
 *   - the racer (0x620): a creation of the old build and one of the new are made on two copies of it (fn_1_2277C with
 *     the stats fn_1_83070 takes: the machine table's row, or fn_1_14F6F8 of the parts; a custom machine's name
 *     fn_1_14FEAC; the machine id +6; the CPU driver's record by fn_1_C489C, as the stand-in fn_1_8D894 makes it), and
 *     the bits in which the two differ are written into the racer: what a creation derives from the build (the
 *     corners, inertia, name, id, stats, the CPU driver's personality), and nothing of the race's own state;
 *   - the car object (0x440): the set-up's loader fn_1_818BC on a one-seat list (the seat's entry of .bss 0x25E9C
 *     with the new id, colour and parts), loading into presentation memory; the pilot (fn_1_A7294, fn_1_A744C) and the
 *     burner's records (fn_1_983CC, the old ones taken out of the list first) as fn_1_82724 makes them.
 * The car object as the set-up made it is kept and put back before the race frees its cars (fn_1_85688, an app-sites
 * row calls menu_garage_cars_end), so the race's heap frees only what it allocated. */
/* the stand's machine: the menu's race's own seat (the one answer, sim_image.h sim_seat_own; render1-vk142: a constant 0) */
static uint32_t garage_seat(void)
{
    const int s = sim_seat_own();
    return s < 0 ? 0u : (uint32_t)s;
}
#define GARAGE_SEAT garage_seat()
#define CAR_OBJECTS SIM_BSS(0x6D83C)      /* the race's car objects (0x440 each, in seat order after fn_1_82724's sort);
                                           * +4 the parts pool (0xA20 each) */
#define CAR_ENTRIES SIM_BSS(0x25E9C)      /* the set-up's seat entries (0x20 each) fn_1_82724 was given */
#define CAR_BYTES SIM_BSS(0x6D830)        /* lbl_1_bss_6D82C +4, +8: the models' and textures' byte counts */
#define CAR_RUNTIME 0x32Cu                /* the car object's racer */
#define CAR_PILOT_SLOT 0x324u             /* the race's archive slot its pilot's files come from (fn_1_A7E60: -1 the disc) */
#define CAR_FLAGS 0x390u
#define CAR_SPECIAL 0x3A0u                /* a custom machine's parts record */
#define PARTS_FLAG 0x04000000u
#define BURNERS SIM_BSS(0x6EA04)          /* the burner's records: +4 the list's head, a node's +0 previous, +4 next */
#define BURNER_OWNER 0x48u                /* a record's racer */
#define RACER_SIZE 0x620u
#define RACER_ID 6u
#define RACER_NAME 0x3Cu
#define RACER_AI 0x484u                   /* the CPU driver's record (0x88) */
#define AI_SIZE 0x88u
#define DESC_SIZE 0xB4u
#define CARDATA 0x23800000u               /* the machine table (fn_1_83070's CopyDesc) */
#define WORK_SIZE 0x2000u
#define SWAP_STACK 0x100000u              /* the swap's own stack (garage_swap) */
#define LOCKED_CACHE 0xE0000000u
#define LOCKED_CACHE_SIZE 0x4000u

static struct {
    int on;                               /* the seat's car object holds our model (presentation memory) */
    uint32_t objects;                     /* the race's car objects then */
    uint32_t saved;                       /* the seat's car object as the set-up made it */
    uint32_t parts;                       /* a custom build's parts record (the set-up's pool has no slot for it) */
    /* with the Garage's instance the models are its own, lent to the race (README-instances.md "Lending"): two loans'
     * car objects and parts records, the race's car object a copy of one; a loan ended (a reswap, the race's teardown,
     * its cut) is given back in the Garage once the renderer has drawn past the borrower's last picture with it */
    uint32_t gcar[2], gparts[2];
    inst_ref model[2];                    /* the loan's models: the Garage's */
    int cur;                              /* the loan the race holds (W.on) */
    int ending[2];                        /* a loan ended, its models not given back yet */
    int held[2];                          /* ... ended by a course switch's cut: the outgoing race draws with them */
    uint64_t ending_at[2];                /* ... its fence (gfx.h gfx_fence): Aurora decodes past it first */
    uint32_t work;                        /* the entry, two stat blocks, two racers, two CPU records */
    uint32_t stack;                       /* SWAP_STACK bytes */
    int bits_racer, bits_ai, burners;     /* the last swap's changed bytes and the burner records taken out */
    inst_ref own;                         /* the race the seat's car object was swapped in (its car objects) */
} W;

/* The racer's blocks a creation writes: the racer and, through its pointers, its CPU driver's record and the four
 * 0xC0 wheel blocks, 0x194 and 0x1FC blocks fn_1_83070 allocates beside it (fn_1_22F90 resets them: fn_1_235C8,
 * fn_1_23610, fn_1_23640). A creation copy holds all of them, its pointers on its own. */
static const struct { uint32_t ptr, size; const char *name; } BLOCKS[] = {
    {0, RACER_SIZE, "racer"}, {RACER_AI, AI_SIZE, "CPU record"}, {0x488, 0xC0, "block 0x488"}, {0x48C, 0xC0, "block 0x48C"},
    {0x490, 0xC0, "block 0x490"}, {0x494, 0xC0, "block 0x494"}, {0x498, 0x194, "block 0x498"}, {0x49C, 0x1FC, "block 0x49C"},
};
#define NBLOCKS (sizeof BLOCKS / sizeof BLOCKS[0])
_Static_assert(RACER_SIZE + AI_SIZE + 4 * 0xC0 + 0x194 + 0x1FC <= 0xD40, "COPY_SIZE");
#define COPY_SIZE 0xD40u                  /* the blocks' sum (0xD38), rounded */

/* the racer's block k (0 the racer itself), or 0 */
static uint32_t block_of(uint32_t m, size_t k) { return k ? sim_g32(m + BLOCKS[k].ptr) : m; }

/* one creation of racer `m` with build `b` (fn_1_83070's for the seat, then the stand-in's CPU driver) on a copy of
 * its blocks at `copy` (COPY_SIZE), the stats block at `desc` */
static void create(const garage_build *b, int seat, uint32_t m, uint32_t desc, uint32_t copy)
{
    uint32_t at = copy;
    for (size_t k = 0; k < NBLOCKS; k++, at += BLOCKS[k - 1].size) {
        const uint32_t real = block_of(m, k);
        if (real)
            memcpy(sim_host(at), sim_host(real), BLOCKS[k].size);
        else
            memset(sim_host(at), 0, BLOCKS[k].size);
        if (k && real)
            sim_s32(copy + BLOCKS[k].ptr, at);
    }
    if (b->custom)
        fn_1_14F6F8(sim_host((uint32_t)b->part[0]), sim_host((uint32_t)b->part[1]), sim_host((uint32_t)b->part[2]),
                    sim_host(desc));        /* its ids as fn_1_83070 passes them: SIM_P of the id (the tree's void *) */
    else if (!sim_rule_seat_row(seat, sim_host(desc)))
        memcpy(sim_host(desc), sim_host(CARDATA + (uint32_t)b->machine * DESC_SIZE), DESC_SIZE);
    fn_1_2277C(sim_host(copy), sim_host(desc));
    if (b->custom) {
        char *s = fn_1_14FEAC((int16_t)b->part[0], (int16_t)b->part[1], (int16_t)b->part[2],
                              (char *)sim_host(G.scratch + 0x300), 0);
        strncpy((char *)sim_host(copy + RACER_NAME), s ? s : "", 31);
        *(char *)sim_host(copy + RACER_NAME + 31) = 0;
    }
    sim_s16(copy + RACER_ID, (uint16_t)(b->custom ? SIM_IMG_CUSTOM_ID : (uint32_t)b->machine));
    if (sim_g32(m + RACER_AI))
        fn_1_C489C(sim_host(copy));
    for (size_t k = 1; k < NBLOCKS; k++)    /* the real pointers again, in both copies alike */
        sim_s32(copy + BLOCKS[k].ptr, block_of(m, k));
}

/* the bits in which `to` and `from` differ, from `to` into `dst`; the bytes changed */
static int transplant(uint32_t dst, uint32_t to, uint32_t from, uint32_t n, const char *what)
{
    /* GARAGE_SWAP_MASK=FILE (tests): each byte written, "block offset mask value", appended */
    const char *mp = getenv("GARAGE_SWAP_MASK");
    FILE *mf = mp && mp[0] ? fopen(mp, "a") : 0;
    int changed = 0;
    char ranges[600];
    size_t at = 0;
    ranges[0] = 0;
    uint8_t *d = (uint8_t *)sim_host(dst);
    const uint8_t *t = (const uint8_t *)sim_host(to), *f = (const uint8_t *)sim_host(from);
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t x = t[i] ^ f[i];
        if (!x)
            continue;
        d[i] = (uint8_t)((d[i] & ~x) | (t[i] & x));
        changed++;
        if (mf)
            fprintf(mf, "%s %X %02X %02X\n", what, i, x, t[i] & x);
        if (at + 16 < sizeof ranges && (i == 0 || !(t[i - 1] ^ f[i - 1])))
            at += (size_t)snprintf(ranges + at, sizeof ranges - at, " %X", i);
    }
    if (mf)
        fclose(mf);
    gfx_mem_written(dst, n);
    fprintf(stderr, "garage: swap: %s: %d bytes of the creation differ, from:%s\n", what, changed, ranges);
    return changed;
}

/* the burner's records of racer `m` out of the list (fn_1_98840) and their slots given back (fn_1_987D0) */
static int burners_drop(uint32_t m)
{
    const uint32_t block = sim_g32(BURNERS);
    int n = 0;
    for (uint32_t node = block ? sim_g32(block + 4) : 0; node;) {
        const uint32_t next = sim_g32(node + 4);
        if (sim_g32(node + BURNER_OWNER) == m) {
            fn_1_98840(sim_host(node));
            fn_1_987D0(node);
            n++;
        }
        node = next;
    }
    return n;
}

/* our model out of the car object (the presentation heap's), as the race's teardown frees one (fn_1_85688) */
static void free_swapped(uint32_t obj)
{
    pres_enter();
    fn_1_7F658(sim_host(obj));
    /* fn_1_7F658 frees nothing of a parts machine whose body has no texture of its own (its guard reads the parts
     * record's +0x340): the pilot and the parts' models by the functions it would call (both clear what they free) */
    fn_1_A7728(sim_host(obj));
    if ((sim_g32(obj + CAR_FLAGS) & PARTS_FLAG) && sim_g32(obj + CAR_SPECIAL))
        fn_1_14DBCC(sim_host(sim_g32(obj + CAR_SPECIAL)));
    const int32_t arc = (int32_t)sim_g32(obj + CAR_ARCHIVE);
    if (arc != -1)
        fn_1_12A734(arc);
    pres_leave();
}

/* the loan's end in the borrowing race (running): the pilot, which the race made in its lease, freed there (both
 * fn_1_A7728 and fn_1_7F658's own call of it clear what they free), then the car object as the race leaves it handed
 * back to the loan's own, whose models the Garage gives back once the renderer has drawn past this picture.
 * At a course switch's cut (`cut`) the race goes on: its live fade runs it and draws it for 0.8 s more, its machine
 * with the loan's models and its pilot. So the pilot stays (it is in the race's lease, which goes with the race) and
 * only the loan's copy forgets it, and the models are held until the outgoing race is freed (loans_frame). Given
 * back three frames after the cut, they were still drawn and written by the fading race: its machine's body in coloured
 * noise (the owner's menu-dev, 2026-11-16), and in 6 of 6 hidden runs a memory fault a few frames later (a write
 * through a heap link gone bad, in fn_80009AA8): fadeemblem, menu/README.md */
#define CAR_PILOTS 0x394u                 /* the pilot's three blocks (fn_1_A7728) */
static void loan_end(uint32_t obj, int cut)
{
    if (!cut) {
        pres_enter();
        fn_1_A7728(sim_host(obj));
        pres_leave();
    }
    const int k = W.cur;
    /* the loan's archive kept: the race's copy names -1 there (CAR_PILOT_SLOT is the same word: its pilot from the
     * disc, swap_model), and with -1 free_swapped never gave the machine's archive back: about 290 KiB of the Garage
     * zone lost at every swap (the owner's crash, 2026-11-30: the zone ran out after about 17 lobby races) */
    const uint32_t arc = sim_g32(W.gcar[k] + CAR_ARCHIVE);
    memcpy(sim_host(W.gcar[k]), sim_host(obj), CAR_SIZE);
    sim_s32(W.gcar[k] + CAR_ARCHIVE, arc);
    if (cut)
        memset(sim_host(W.gcar[k] + CAR_PILOTS), 0, 12);
    W.ending[k] = 1, W.held[k] = cut, W.ending_at[k] = gfx_fence();
}

/* The pilot in a stock colour's texture, as the game's own colour change does it (stcoli.c fn_1_38CF4, the machine
 * select between two races: the car's colour moved by fn_1_81408, then fn_1_A75DC(car, N)): driver.c fn_1_A75DC reads
 * <pilot>_100_cvN.tpl (colour 0: <pilot>_100.tpl) from the disc into a buffer of its own (fn_80071484: a copy, never an
 * archive's file in place), copies it over the texture of each of the pilot's three models (+0x394) and frees it. The
 * race's set-up does the same once from the seat's colour bit (fn_1_A744C, car +0x3B8 % 4), which the live swap and
 * the demo's own set-up leave at colour 0 (the stock colour is put on the machine's texture after its load: core's
 * paint), so the pilot kept colour 0's texture whatever colour was chosen (face-2). Own paint is colour 0's: the game
 * knows no own paint, and a race gives such a seat no colour bit (app_direct.c app_seats_list). The buffer is
 * presentation memory's (the race's lease), freed at once; the pilot's texture is told to the renderer, which drew the
 * old one. Run on the swap's stack with the locked cache put back (swap_call). Picture only: no step reads it. */
#define PILOT_TEXTURES 0x108u             /* a pilot model's texture set (fn_1_A75DC: +8 the file, its +8 texture 0) */
/* on the stack the caller is on (the swap's: swap_model) */
static void pilot_texture(uint32_t obj, int colour)
{
    pres_enter();
    fn_1_A75DC(sim_host(obj), (void *)(intptr_t)(colour & 3));
    pres_leave();
    for (uint32_t k = 0; k < 3; k++) {
        const uint32_t model = sim_g32(obj + CAR_PILOTS + 4 * k);
        const uint32_t set = model ? sim_g32(model + PILOT_TEXTURES) : 0, file = set ? sim_g32(set + 8) : 0;
        if (file)
            gfx_mem_written(file + sim_g32(file + 8), fn_80077D40(sim_host(set)));
    }
}
struct pilot_call { uint32_t obj; int colour; };
static void pilot_call(void *p)
{
    const struct pilot_call *c = (const struct pilot_call *)p;
    static uint8_t lc[LOCKED_CACHE_SIZE];
    memcpy(lc, sim_host(LOCKED_CACHE), sizeof lc);
    pilot_texture(c->obj, c->colour);
    memcpy(sim_host(LOCKED_CACHE), lc, sizeof lc);
}
/* from the menu's frame: on the swap's stack; 0 done, -1 no pilot (or no stack) */
static int pilot_colour(uint32_t obj, int colour)
{
    if (!W.stack || !sim_g32(obj + CAR_PILOTS))
        return -1;
    struct pilot_call c = {obj, colour};
    sim_call_on_stack(sim_host(W.stack + SWAP_STACK - 64), pilot_call, &c);
    return 0;
}

/* the loan's models given back (in the Garage's instance), as the race's teardown frees a car object's (fn_1_85688) */
static void loan_free_in(void *arg)
{
    const int k = *(const int *)arg;
    if (!INST_OK(W.model[k], "the live swap's models"))
        return;
    free_swapped(W.gcar[k]);
    W.model[k].guest = 0;
}
static void loan_free(int k)
{
    in_garage(loan_free_in, &k);
    W.ending[k] = 0, W.held[k] = 0;
}
__attribute__((weak)) int app_races_outgoing(void);   /* app_races.h: an outgoing race still holds its memory */
/* each menu frame: ended loans whose last pictures the renderer has drawn; one ended at a cut once the outgoing race
 * is freed too (its last frames counted from then) */
static void loans_frame(void)
{
    for (int k = 0; k < 2; k++) {
        if (W.ending[k] && W.held[k]) {
            if (app_races_outgoing && app_races_outgoing()) {
                W.ending_at[k] = gfx_fence();
                continue;
            }
            W.held[k] = 0;
            fprintf(stderr, "garage: the live swap's models the outgoing race drew are given back once drawn past\n");
        }
        if (W.ending[k] && gfx_fence_passed(W.ending_at[k]))
            loan_free(k);
    }
}

/* the race's teardown is about to free its cars (fn_1_85688's first line, app-sites.tsv): the set-up's car object back */
void menu_garage_cars_end(void)
{
    G.look = 1;                           /* the next race's seat is the set-up's again (garage_frame) */
    if (!W.on)
        return;
    const uint32_t objs = sim_g32(CAR_OBJECTS);
    if (INST_OK(W.own, "the live swap's car object") && objs && objs == W.objects) {
        const uint32_t obj = objs + GARAGE_SEAT * CAR_SIZE;
        menu_emblems_seat_off(GARAGE_SEAT, 1);   /* (ours, from our heap: never by the object's teardown) */
        if (inst_on())
            loan_end(obj, 0);
        else
            free_swapped(obj);
        memcpy(sim_host(obj), sim_host(W.saved), CAR_SIZE);
        gfx_mem_written(obj, CAR_SIZE);
        fprintf(stderr, "garage: swap: the set-up's car object put back for the race's teardown\n");
    }
    W.on = 0;
}

/* a one-seat list's models (the set-up's loader fn_1_818BC on the seat entry `entry`) into car object `obj` and parts
 * record `parts`, with this instance's car objects named the two for the call (in the Garage's instance: its own) */
struct model_req {
    uint32_t obj, parts, entry;
    inst_ref own;
};
static void model_in(void *arg)
{
    struct model_req *q = (struct model_req *)arg;
    memset(sim_host(q->obj), 0, CAR_SIZE);
    sim_s32(q->obj + CAR_ARCHIVE, 0xFFFFFFFFu);
    memset(sim_host(q->parts), 0, PARTS_SIZE);
    gfx_mem_written(q->parts, PARTS_SIZE);
    const uint32_t keep_objs = sim_g32(CAR_OBJECTS), keep_pool = sim_g32(CAR_OBJECTS + 4);
    const uint32_t keep_b4 = sim_g32(CAR_BYTES), keep_b8 = sim_g32(CAR_BYTES + 4);
    pres_enter();
    sim_s32(CAR_OBJECTS, q->obj), sim_s32(CAR_OBJECTS + 4, q->parts);
    fn_1_818BC(sim_host(q->entry), 1, 1);
    sim_s32(CAR_OBJECTS, keep_objs), sim_s32(CAR_OBJECTS + 4, keep_pool);
    sim_s32(CAR_BYTES, keep_b4), sim_s32(CAR_BYTES + 4, keep_b8);
    pres_leave();
    q->own = inst_ref_here(q->obj);
}

/* The seat's drop shadow drawn again from its new model. The game draws a machine's shadow picture (its silhouette from
 * above, copied into the 64x64 texture of its shadow record: facts CAR_SHADOWS, racer order, CAR_SHADOW_SIZE each) once:
 * CarShadowPreRend (fn_1_568F8, a picture task fn_1_82724 makes for each record) returns at once while the record's
 * +4 bit 0 says it is drawn, and draws the model of the car object the record's +0x44 names (fn_1_568EC), which is
 * the seat's car object the swap loads anew in place. With the bit left set, the shadow kept the silhouette of the
 * machine the race was set up with (the owner's screenshot, 2026-11-16: Blue Falcon over Golden Fox's shadow, the title
 * demo's machine 2 swapped for the kept racer at the start). With it cleared the game's own task draws the new
 * machine's silhouette in its next picture, as at a race's start, and sets the bit again: memory of the drawing only
 * (app_races.c shown_shadows_again does the same after a cut). */
#define SHADOW_CAR 0x44u                  /* a shadow record's car object (fn_1_568EC) */
__attribute__((weak)) void app_races_picture_asked(void);   /* app_races.h: no full cover until it is drawn */
static void shadow_again(int seat, uint32_t obj)
{
    const uint32_t records = sim_g32(SIM_MAIN_REL + SIM_CAR_SHADOWS);
    if (records < 0x80000000u || records >= 0x81800000u || (uint32_t)seat >= sim_img_machine_n())
        return;
    const uint32_t rec = records + (uint32_t)seat * SIM_CAR_SHADOW_SIZE, done = sim_g32(rec + 4u);
    if (sim_g32(rec + SHADOW_CAR) != obj) {
        fprintf(stderr, "garage: swap: seat %d's shadow record names car object %08X, not %08X: not drawn again\n", seat,
                sim_g32(rec + SHADOW_CAR), obj);
        return;
    }
    if (done & 1u) {
        sim_s32(rec + 4u, done & ~1u);
        gfx_mem_written(rec + 4u, 4);
        if (app_races_picture_asked)
            app_races_picture_asked();   /* (drawn once, read every frame after: never under a full cover) */
    }
    fprintf(stderr, "garage: swap: seat %d's shadow drawn again from its new model\n", seat);
}

static void swap_model(int seat, const garage_build *b)
{
    const uint32_t objs = sim_g32(CAR_OBJECTS), m = sim_img_machine((uint32_t)seat);
    const uint32_t obj = objs + (uint32_t)seat * CAR_SIZE, entry = W.work;
    if (W.on && !INST_OK(W.own, "the live swap's car object"))
        W.on = 0;                         /* another race's, or this one's before a reset: never freed here */
    if (W.on && W.objects != objs)
        W.on = 0;                         /* another race's: that race's teardown has run */
    if (W.on && inst_on()) {
        loan_end(obj, 0);                 /* (given back once drawn past: the next loan takes the other pair) */
        if (W.ending[1 - W.cur])
            loan_free(1 - W.cur);         /* (the one before, not drawn past yet: given back now) */
        W.cur = 1 - W.cur;
    } else if (W.on) {
        const uint32_t before = pres_free_bytes();
        free_swapped(obj);
        fprintf(stderr, "garage: swap: our last model freed (presentation memory %u -> %u KiB free)\n", before >> 10,
                pres_free_bytes() >> 10);
    }
    else {
        memcpy(sim_host(W.saved), sim_host(obj), CAR_SIZE);
        W.on = 1, W.objects = objs;
        W.own = inst_ref_here(objs);
        if (W.ending[W.cur] && !W.held[1 - W.cur])
            W.cur = 1 - W.cur;            /* (the other pair: this one's last pictures are not drawn yet; never one an
                                           * outgoing race still draws, when both wait) */
    }
    /* the seat's entry as the set-up would have made it for the build: the id, the parts (fn_1_14F38C, as the
     * custom_seat row does from the race block's entry), the colour's bit in the entry's own detail group */
    memcpy(sim_host(entry), sim_host(CAR_ENTRIES + (uint32_t)seat * 0x20u), 0x20);
    const uint8_t sel = sim_g8(entry + 8);
    sim_s16(entry + 2, (uint16_t)(b->custom ? SIM_IMG_CUSTOM_ID : (uint32_t)b->machine));
    sim_s32(entry + 0xC, sim_g32(entry + 0xC) & ~PARTS_FLAG);
    sim_s16(entry + 0x10, 0), sim_s16(entry + 0x12, 0), sim_s16(entry + 0x14, 0);
    if (b->custom && sim_rule_custom_record(seat))
        fn_1_14F38C(sim_host(entry), sim_rule_custom_record(seat));
    /* the seat's own colour group at its stock colour 0: a stock colour is put on after the load as the race puts it
     * (core's paint, below), never by this bit. With the bit at colour N the loader (fn_1_818BC's fn_1_81164) copies
     * the group's file N, the opponents' small set (<machine>_svN.tpl) for the 0x10 group, over the texture file the
     * car object holds, which for the followed seat is the main set (<machine>.tpl, twice the size and laid out
     * otherwise): its highest-detail model then drew scrambled textures (the owner, 2026-11-15: Wild Goose colour 2) */
    *(uint8_t *)sim_host(entry + 8) = (uint8_t)((sel & 0x0Fu) ? 0x01u : 0x10u);
    memcpy(sim_host(CAR_ENTRIES + (uint32_t)seat * 0x20u), sim_host(entry), 0x20);
    gfx_mem_written(CAR_ENTRIES + (uint32_t)seat * 0x20u, 0x20);
    W.burners = burners_drop(m);
    if (inst_on()) {
        /* the Garage's models into the loan's car object, then the race's a copy of it */
        const int k = W.cur;
        if (W.ending[k])
            loan_free(k);
        struct model_req q = {.obj = W.gcar[k], .parts = W.gparts[k], .entry = entry};
        in_garage(model_in, &q);
        W.model[k] = q.own;
        memcpy(sim_host(obj), sim_host(W.gcar[k]), CAR_SIZE);
    } else {
        struct model_req q = {.obj = obj, .parts = W.parts, .entry = entry};
        model_in(&q);
    }
    pres_enter();                         /* the pilot: the race's own, in its lease */
    sim_s32(obj + CAR_RUNTIME, m);
    /* the pilot's files from the disc, never from one of the race's archives (crash4b, 2026-11-16). fn_1_A7E60 with the
     * object's slot != -1 takes the pilot's .tpl and .gma out of that archive in memory, and the game relocates a file
     * there in place (fn_80071100 -> fn_80078DA8: its offsets made addresses), once: the race's set-up loads each
     * seat's pilot from its slot once. The object copied from the Garage's instance carried the Garage's slot number,
     * which names another of the race's archives: while it held another pilot the file was not found and the disc
     * served it, but when it was the slot of a CPU racing the same pilot (Wild Goose's 5, seat 20 in the Solo demo) its
     * files were relocated a second time and the next read went through an address made twice (a read fault at guest
     * 0x01B87718, the second race's hand-back). The set-up's object, with its own slot, is put back for the teardown */
    sim_s32(obj + CAR_PILOT_SLOT, 0xFFFFFFFFu);
    fn_1_A7294(sim_host(obj), 1);
    fn_1_A744C(sim_host(obj), 1);
    pres_leave();
    const uint32_t special = sim_g32(obj + CAR_SPECIAL);
    fn_1_983CC(sim_host(m), (sim_g32(obj + CAR_FLAGS) & PARTS_FLAG) && special ? sim_host(special + 0x6E0) : sim_host(obj));
    gfx_mem_written(obj, CAR_SIZE);
    gfx_mem_written(CAR_OBJECTS, 8), gfx_mem_written(CAR_BYTES, 8);
    if (!b->custom) {   /* own paint, or a stock colour: its stock file from the copy's own set (core's paint) */
        car_copy racer;
        int done = -1;
        if (car_copy_find(obj, b->machine, &racer) == 0)
            done = app_core_car_paint(racer.at, b->machine, racer.main, racer.variant,
                                      b->stock_colour < 0 ? b->stock_paint | 0xFFu : 0,
                                      b->stock_colour < 0 ? -1 : b->stock_colour & 3);
        /* the pilot's texture of the stock colour (fn_1_A744C above gave it colour 0's, the entry's bit) */
        const int pilot = b->stock_colour > 0 && sim_g32(obj + CAR_PILOTS) ? (pilot_texture(obj, b->stock_colour), 0) : -1;
        fprintf(stderr, "garage: swap: %s %X on seat %d's %s copy %d at %08X: %s; the pilot in colour %d's texture%s\n",
                b->stock_colour < 0 ? "own paint" : "stock colour",
                b->stock_colour < 0 ? b->stock_paint >> 8 : (uint32_t)(b->stock_colour & 3), seat,
                racer.main ? "main" : "opponent", racer.variant, racer.at, done == 0 ? "painted" : "not painted",
                pilot == 0 ? b->stock_colour & 3 : 0, pilot == 0 || b->stock_colour <= 0 ? "" : " (no pilot: not set)");
    }
    shadow_again(seat, obj);
    fprintf(stderr, "garage: swap: seat %d's car object loaded anew (id %u, entry %08X %08X %08X, %d burner records "
            "replaced), %u KiB free in the %s zone\n", seat, sim_g16(entry + 2), sim_g32(entry + 4), sim_g32(entry + 8),
            sim_g32(entry + 0xC), W.burners, pres_free_bytes() >> 10, pres_zone_name(pres_zone_here()));
}

/* the seat's racer and car object made anew from `to` (the racer's present build `from`) */
/* a creation copy's pointers into itself (the blocks' own links, fn_1_235C8 and the others) made the real blocks' */
static void relocate(uint32_t m, uint32_t copy)
{
    for (uint32_t i = 0; i + 4 <= COPY_SIZE; i += 4) {
        const uint32_t v = sim_g32(copy + i);
        if (v < copy || v >= copy + COPY_SIZE)
            continue;
        uint32_t at = 0;
        for (size_t k = 0; k < NBLOCKS; at += BLOCKS[k].size, k++)
            if (v - copy >= at && v - copy < at + BLOCKS[k].size) {
                sim_s32(copy + i, block_of(m, k) + (v - copy - at));
                break;
            }
    }
}

static void swap_now(int seat, const garage_build *from, const garage_build *to)
{
    const uint32_t m = sim_img_machine((uint32_t)seat);
    const uint32_t d0 = W.work + 0x20, d1 = d0 + DESC_SIZE, c0 = d1 + DESC_SIZE, c1 = c0 + COPY_SIZE;
    /* GARAGE_SWAP_CHECK=1 (tests): main memory compared before and after the two creations (they write only the copies) */
    const char *check = getenv("GARAGE_SWAP_CHECK");
    uint8_t *snap = check && check[0] == '1' ? malloc(SIM_ARENA_RAM_SIZE) : 0;
    if (snap)
        memcpy(snap, sim_host(0x80000000u), SIM_ARENA_RAM_SIZE);
    create(from, seat, m, d0, c0);
    create(to, seat, m, d1, c1);
    if (snap) {
        int n = 0;
        for (uint32_t i = 0; i < SIM_ARENA_RAM_SIZE; i += 4)
            if (memcmp(snap + i, (uint8_t *)sim_host(0x80000000u) + i, 4) && n++ < 8)
                fprintf(stderr, "garage: swap check: the creations wrote main memory at %08X\n", 0x80000000u + i);
        fprintf(stderr, "garage: swap check: %d words of main memory written by the creations\n", n);
        free(snap);
    }
    relocate(m, c0), relocate(m, c1);
    W.bits_racer = W.bits_ai = 0;
    uint32_t o0 = c0, o1 = c1;
    for (size_t k = 0; k < NBLOCKS; k++) {
        const uint32_t real = block_of(m, k);
        if (real) {
            const int n = transplant(real, o1, o0, BLOCKS[k].size, BLOCKS[k].name);
            *(k == 1 ? &W.bits_ai : &W.bits_racer) += n;
        }
        o0 += BLOCKS[k].size, o1 += BLOCKS[k].size;
    }
    swap_model(seat, to);
}

/* On a stack of its own (presentation memory) and with the locked cache put back after: the game's functions leave
 * their locals below the stack pointer and their matrices in the matrix stack's free slots, and the race's step reads
 * some stale stack (a CPU seat's stat block, which fn_1_82EDC leaves unfilled: fn_1_331EC copies what the stack holds
 * there into the racer each step). Neither is left changed for the race to find. */
struct swap_call { int seat; const garage_build *from, *to; };
static void swap_call(void *p)
{
    const struct swap_call *c = (const struct swap_call *)p;
    /* the locked cache (the matrix library's mtxA, mtxB and stack) as the race left it: the creation's pushes and
     * pops leave their matrices in the stack's free slots, which the race reads */
    static uint8_t lc[LOCKED_CACHE_SIZE];
    memcpy(lc, sim_host(LOCKED_CACHE), sizeof lc);
    swap_now(c->seat, c->from, c->to);
    memcpy(sim_host(LOCKED_CACHE), lc, sizeof lc);
}

/* the presentation heap's room a swap's car load asks before it starts. The load is the game's own (fn_1_818BC, its
 * archive and LZ reads by OSAllocFromHeap on our heap): an allocation that fails there is written through as if it had
 * not (the owner's crash, 2026-11-15: 366 KiB left, a write at 0 in fn_1_1304C under fn_1_12FD4). A car's load took
 * 217 KiB (its file read beside it while it decodes); 1 MiB leaves it room over that */
#define SWAP_ROOM 0x100000u
/* with the Garage's instance the car's load is the Garage zone's (model_in) and the race's lease takes the pilot
 * alone (about 14 KiB measured): the lease asks this much, the Garage zone SWAP_ROOM */
#define PILOT_ROOM 0x40000u
static const char *swap_room_short(void)
{
    if (!inst_on())
        return pres_free_bytes() < SWAP_ROOM ? "too little room in the presentation heap for the car's load" : 0;
    if (pres_zone_largest(PRES_GARAGE) < SWAP_ROOM)
        return "too little room in one block of the Garage zone for the car's load";
    return pres_free_bytes() < PILOT_ROOM ? "too little room in the race's lease for the pilot" : 0;
}

static int garage_swap(int seat, const garage_build *from, const garage_build *to)
{
    const char *off = getenv("GARAGE_SWAP");
    const char *why = off && off[0] == '0' ? "GARAGE_SWAP=0" : !W.work || !W.stack ? "no work area"
                    : !sim_g32(SIM_MACHINE_ARRAY) ? "no machine array" : !sim_g32(CAR_OBJECTS) ? "no car objects"
                    : (uint32_t)seat >= sim_img_machine_n() ? "the seat is past the race's machines"
                    : swap_room_short();
    if (why) {                            /* no race racing (a course switch's loader): the next race's set-up */
        fprintf(stderr, "garage: swap: not now (%s; machines %08X n %u, car objects %08X)\n", why,
                sim_g32(SIM_MACHINE_ARRAY), sim_img_machine_n(), sim_g32(CAR_OBJECTS));
        return -1;
    }
    /* our emblem shells off the car object first (menu_emblem.c): the swap hands the object on (the loan, the set-up's
     * copy) and frees what it holds by the game's own teardown; the seat's emblems are made again on the new one */
    menu_emblems_seat_off(seat, 0);
    G.emblems_again = 1;
    struct swap_call c = {seat, from, to};
    sim_call_on_stack(sim_host(W.stack + SWAP_STACK - 64), swap_call, &c);
    return 0;
}

/* ---- the TRAIL on a seat that keeps its machine: the seat's burner records made anew ----
 * A burner record takes its idle and boost colours once, at its creation (fn_1_9885C, where the trail_record site
 * reads the race block's words: sim_rules_picture.c); only the sparks are read at each spawn. A build whose TRAIL alone
 * changed is no swap (racing_already), so the block had the new colour and the flame kept the old one until the next
 * race's set-up or the program's next start (the owner, 2026-11-17: "The flame trail doesn't update until the game
 * restarts"). The records are made again as the set-up and the swap make them (fn_1_82724: fn_1_983CC from the car
 * object's nozzles, a parts machine's from its parts record), the old ones taken out of the list first; on the swap's
 * stack and with the locked cache put back, as the swap (swap_call). Picture only: the demo's race. */
struct trail_call { int seat, made; };
static void trail_call(void *p)
{
    struct trail_call *c = (struct trail_call *)p;
    static uint8_t lc[LOCKED_CACHE_SIZE];
    memcpy(lc, sim_host(LOCKED_CACHE), sizeof lc);
    const uint32_t m = sim_img_machine((uint32_t)c->seat);
    const uint32_t obj = sim_g32(CAR_OBJECTS) + (uint32_t)c->seat * CAR_SIZE, special = sim_g32(obj + CAR_SPECIAL);
    c->made = burners_drop(m);
    fn_1_983CC(sim_host(m), (sim_g32(obj + CAR_FLAGS) & PARTS_FLAG) && special ? sim_host(special + 0x6E0) : sim_host(obj));
    memcpy(sim_host(LOCKED_CACHE), lc, sizeof lc);
}

/* the seat's burner records made anew from the race block's trail words: the records replaced, or -1 with no race
 * racing (its set-up makes them from the block) */
static int trail_again(int seat)
{
    if (!W.stack || !sim_g32(SIM_MACHINE_ARRAY) || !sim_g32(CAR_OBJECTS) || !sim_g32(BURNERS) ||
        (uint32_t)seat >= sim_img_machine_n())
        return -1;
    struct trail_call c = {seat, 0};
    sim_call_on_stack(sim_host(W.stack + SWAP_STACK - 64), trail_call, &c);
    return c.made;
}

/* the followed seat's entry of the race block: one colour for its flame, boost and sparks (picture only: no step
 * reads it) */
static void trail_words(uint32_t trail)
{
    const uint32_t tw = SIM_IMG_RACE + SIM_IMG_RACE_TRAILS + GARAGE_TRAIL_SEAT * SIM_IMG_TRAIL_ENTRY;
    for (uint32_t k = 0; k < 3; k++)
        sim_s32(tw + 4 * k, trail_word(trail));
    gfx_mem_written(tw, 12);
}
static const char *trail_text(uint32_t trail, char *out, size_t n)
{
    if (trail)
        snprintf(out, n, "%06X", trail >> 8);
    else
        snprintf(out, n, "the game's own");
    return out;
}

/* ---- the stats the game's garage shows (customize.rel fn_3_1C278, the parts list fn_3_24138), by the game's own
 * functions ----
 *   - the letters (body, boost, grip; 1 A .. 5 E): fn_1_137288, the machine select's: a stock machine's from .data
 *     0x416B8 (fn_1_137364), a parts machine's from its garage record's parts (fn_1_1373B0: the body's grade, the
 *     booster's, the cockpit's). The record is ours (STATS_RECORD), named to the game for the one call through
 *     lbl_1_bss_8B5EC (fn_1_12F118, the garage records' base), put back at once.
 *   - the weight: a parts machine's the garage's sum fn_1_14EF40 (each part's fn_1_14E9E4 weight, as the garage's
 *     panel prints it); a stock machine's its row of the machine table (+4, the weight the race reads).
 *   - a part's grade and weight as the parts list shows them: fn_1_14E9E4 (+4 the weight, +8 the grade 0-9) and the
 *     grade's text fn_1_14EE00. */
extern void fn_1_137288(int index, void *body, void *boost, void *grip, int16_t selector);
extern void fn_1_14E9E4(int part, void *out);
extern int16_t fn_1_14EF40(void *body, void *cockpit, void *booster);
extern int fn_1_14EE00(int16_t grade, void *out, int16_t language);
#define GARAGE_RECORDS SIM_BSS(0x8B5EC)  /* lbl_1_bss_8B5EC: the garage records' base (fn_1_12F118) */
#define RECORD_PARTS_MACHINE 0x40000000u /* a garage record's flag: a parts machine (fn_1_137288) */
#define STATS_WORK 0x200u                /* the work area's place for the stats' results (W.work) */

struct stats_call {
    const garage_build *b;
    garage_stats *out;
    int part;                             /* garage_part_stats: the part, else -1 */
};

static void part_entry(int part, float *weight, int *grade, char *text, size_t n)
{
    const uint32_t e = W.work + STATS_WORK + 0x40;   /* (the letters' three bytes stay at STATS_WORK) */
    fn_1_14E9E4(part, sim_host(e));
    *weight = sim_gf(e + 4);
    *grade = (int16_t)sim_g16(e + 8);
    fn_1_14EE00((int16_t)*grade, sim_host(e + 0x20), 0);
    get_str(e + 0x20, text, n);
}

static void stats_call(void *p)
{
    const struct stats_call *c = (const struct stats_call *)p;
    garage_stats *o = c->out;
    memset(o, 0, sizeof *o);
    if (c->part >= 0) {
        part_entry(c->part, &o->part_weight[0], &o->part_grade[0], o->part_grade_text[0], sizeof o->part_grade_text[0]);
        return;
    }
    const garage_build *b = c->b;
    const uint32_t e = W.work + STATS_WORK;
    if (b->custom) {
        /* the letters through a garage record of our own, named as the records' base for the one call */
        const uint32_t r = G.stats_record, was = sim_g32(GARAGE_RECORDS);
        sim_s32(r, RECORD_PARTS_MACHINE);
        for (int k = 0; k < 3; k++)
            sim_s8(r + 0x81A4u + 8u * (uint32_t)k, (uint8_t)b->part[k]);
        gfx_mem_written(r, 4), gfx_mem_written(r + 0x81A4u, 0x18);
        sim_s32(GARAGE_RECORDS, r);
        gfx_mem_written(GARAGE_RECORDS, 4);
        fn_1_137288(0x29, sim_host(e), sim_host(e + 1), sim_host(e + 2), 0);
        sim_s32(GARAGE_RECORDS, was);
        gfx_mem_written(GARAGE_RECORDS, 4);
        o->weight = fn_1_14EF40(sim_host((uint32_t)b->part[0]), sim_host((uint32_t)b->part[1]),
                                sim_host((uint32_t)b->part[2]));
        for (int k = 0; k < 3; k++)
            part_entry(b->part[k], &o->part_weight[k], &o->part_grade[k], o->part_grade_text[k],
                       sizeof o->part_grade_text[k]);
    } else {
        fn_1_137288(b->machine, sim_host(e), sim_host(e + 1), sim_host(e + 2), 0);
        o->weight = (int)sim_gf(CARDATA + (uint32_t)b->machine * DESC_SIZE + 4);
    }
    for (int k = 0; k < 3; k++) {
        o->letter[k] = sim_g8(e + (uint32_t)k);
        o->letter_text[k][0] = o->letter[k] >= 1 && o->letter[k] <= 5 ? (char)('A' + o->letter[k] - 1) : '?';
    }
}

static int stats_run(struct stats_call *c)
{
    if (!G.ready || !W.work || !W.stack || !G.stats_record)
        return -1;
    sim_call_on_stack(sim_host(W.stack + SWAP_STACK - 64), stats_call, c);
    return 0;
}

int garage_stats_of(const garage_build *b, garage_stats *out)
{
    struct stats_call c = {b ? b : &G.edit, out, -1};
    if (c.b->custom ? c.b->part[0] < 0 || c.b->part[0] >= 25 || c.b->part[1] < 25 || c.b->part[1] >= 50 ||
                          c.b->part[2] < 50 || c.b->part[2] >= 75
                    : c.b->machine < 0 || c.b->machine > 40)
        return -1;
    return stats_run(&c);
}

/* ---- the speed curve the machine select draws under its setting bar (sel_static_disp fn_1_139440, called by
 * fn_1_1392E0 as the panel's background callback): the machine's parameters (a stock machine's row of the machine
 * table, .data 0x28060; a parts machine's from its three parts, fn_1_14F6F8, as fn_1_14FC80 does), the setting put
 * in by fn_1_22B10 (setting / 100), then 750 steps of fn_1_229EC, the speed of every tenth step and the last one
 * kept: 76 values, drawn by the game as strips h * speed / 1.0 (.rodata 0x87DC) tall. The curve's constants are the
 * game's own (SEAT_SETTING 0 for the call: a race's seat record never reaches it). ---- */
extern void fn_1_22B10(void *params, float setting);
extern void fn_1_229EC(void *params, float *speed, float *pull);
#define CURVE_WORK 0x1D00u               /* the work area's place for the curve (after the swap's blocks) */
#define SEAT_SETTING_AT (SIM_IMG_SEAT_BLOCK + SIM_IMG_SEAT_SETTING)
struct curve_call {
    const garage_build *b;
    int setting;
    float *out;
};
static void curve_call(void *p)
{
    const struct curve_call *c = (const struct curve_call *)p;
    const uint32_t prm = W.work + CURVE_WORK, sp = prm + 0xC0, pl = prm + 0xC4;
    if (c->b->custom)
        fn_1_14F6F8(sim_host((uint32_t)c->b->part[0]), sim_host((uint32_t)c->b->part[1]), sim_host((uint32_t)c->b->part[2]),
                    sim_host(prm));
    else {
        memcpy(sim_host(prm), sim_host(MACHINE_TABLE + (uint32_t)c->b->machine * DESC_SIZE), DESC_SIZE);
        gfx_mem_written(prm, DESC_SIZE);
    }
    const uint32_t seat = sim_g32(SEAT_SETTING_AT);
    sim_s32(SEAT_SETTING_AT, 0);
    fn_1_22B10(sim_host(prm), (float)c->setting / sim_gf(SIM_RODATA(0x85F4)));
    sim_s32(SEAT_SETTING_AT, seat);
    sim_sf(sp, sim_gf(SIM_RODATA(0x861C))), sim_sf(pl, sim_gf(SIM_RODATA(0x861C)));
    const float top = sim_gf(SIM_RODATA(0x87DC));
    for (int i = 0, n = 0; i < 750; i++) {
        fn_1_229EC(sim_host(prm), (float *)sim_host(sp), (float *)sim_host(pl));
        if (i % 10 == 0 || i == 749)
            c->out[n++] = sim_gf(sp) / top;
    }
}
int garage_curve(const garage_build *b, int setting, float out[GARAGE_CURVE_N])
{
    if (!b)
        b = &G.edit;
    if (b->custom ? b->part[0] < 0 || b->part[0] >= 25 || b->part[1] < 25 || b->part[1] >= 50 || b->part[2] < 50 ||
                        b->part[2] >= 75
                  : b->machine < 0 || b->machine > 40)
        return -1;
    if (!G.ready || !W.work || !W.stack)
        return -1;
    struct curve_call c = {b, setting < 0 ? 0 : setting > 100 ? 100 : setting, out};
    sim_call_on_stack(sim_host(W.stack + SWAP_STACK - 64), curve_call, &c);
    return 0;
}

/* the game's own numbers, read where the game keeps them (sel_static_disp .rodata): the colours, 1, 0.5, 2, 750, 220 */
int garage_curve_colours(float frame, uint32_t out[GARAGE_CURVE_N])
{
    if (!G.ready)
        return -1;
    const uint32_t ca = sim_g32(SIM_RODATA(0x8B88)), cb = sim_g32(SIM_RODATA(0x8B8C));
    const float one = sim_gf(SIM_RODATA(0x863C)), half = sim_gf(SIM_RODATA(0x85F0)), two = sim_gf(SIM_RODATA(0x8638));
    const float steps = sim_gf(SIM_RODATA(0x8B98)), period = sim_gf(SIM_RODATA(0x88B8));
    const float fr = fmodf(frame < 0 ? 0 : frame, period);
    for (int n = 0; n < GARAGE_CURVE_N; n++) {
        const int i = n < GARAGE_CURVE_N - 1 ? n * 10 : 749;
        float ph = one + half * ((float)i / steps) - fr / period;
        ph -= truncf(ph);
        const uint32_t a = ph < half ? ca : cb, b = ph < half ? cb : ca;
        const float t = ph < half ? one - two * ph : one - (two * ph - one);
        uint32_t c = 0;
        for (int sh = 24; sh >= 8; sh -= 8)       /* fn_1_539CC: a t + b (1 - t), each channel cut to a whole */
            c |= (uint32_t)(int)((float)((a >> sh) & 0xFF) * t + (float)((b >> sh) & 0xFF) * (one - t)) << sh;
        out[n] = c | 0xA0u;
    }
    return 0;
}

int garage_part_stats(int part, float *weight, int *grade, char *text, size_t n)
{
    garage_stats s;
    struct stats_call c = {0, &s, part};
    if (part < 0 || part >= 75 || stats_run(&c) != 0)
        return -1;
    if (weight)
        *weight = s.part_weight[0];
    if (grade)
        *grade = s.part_grade[0];
    if (text)
        snprintf(text, n, "%s", s.part_grade_text[0]);
    return 0;
}

/* ---- leaving: the build races (the demo only) ----
 * The race block takes the build (the machine setting and a custom machine's stats are read from it each step:
 * sim_seat.c, custom_step), and the followed seat's machine is made anew in the running race (garage_swap). */
/* the build as the player's settings keep the machine raced (settings.json "racer", app_settings_racer_put: the
 * launcher's RacerProfile), when it changed: it races from the program's next start too */
static void garage_keep(const garage_build *b)
{
    if (G.kept_on && garage_same(&G.kept, b) && G.kept.trail == b->trail)
        return;
    app_core_build k;
    memset(&k, 0, sizeof k);
    k.custom = b->custom, k.machine = b->custom ? b->pilot : b->machine, k.setting = b->setting;
    k.stock_colour = b->stock_colour, k.stock_rgb = b->stock_paint;
    for (int i = 0; i < 3; i++)
        k.part[i] = b->part[i], k.word[i] = b->custom ? colour_word(b, i) : 0;
    k.pilot = b->pilot, k.trail = b->trail;
    char name[64];
    if (app_settings_racer_put(&k) == 0) {
        G.kept = *b, G.kept_on = 1;
        mo_racer_kept();                  /* (the lobby link's copy: the next online race's look and TRAIL) */
        fprintf(stderr, "garage: %s kept in the player's settings\n", garage_name(b, name, sizeof name));
    } else if (app_settings_on())
        fprintf(stderr, "garage: %s not kept: the player's settings were not written\n", garage_name(b, name, sizeof name));
}

static int race_build_of(const garage_build *build, int keep);
static int race_build(int keep) { return race_build_of(&G.edit, keep); }

int garage_race(void) { return race_build(1); }
/* (render1-vk135) the machine the followed seat races (its id as the racer has it: a stock machine's, or the custom id); -1 none
 * raced yet; b given: that build's */
int garage_machine_id(const garage_build *b)
{
    if (!b && !G.raced_on)
        return -1;
    const garage_build *x = b ? b : &G.raced;
    return x->custom ? (int)SIM_IMG_CUSTOM_ID : x->machine;
}
void garage_keep_edit(void) { garage_keep(&G.edit); }

/* the followed seat races b already: its machine (or parts and pilot) in the race block, and the look and colours the
 * last swap gave it (the race block has no stock machine's colour). Then nothing is made anew: a swap to the same build
 * is the identity (byte-equal to none, "Proven equal" in README.md) but loaded the car object and the pilot from the
 * disc again on the window's thread, which once stood 4.9 s (the owner's leave from the Garage after looking at other
 * machines, 2026-11-15: a cold file open). The setting acts from the race block alone. */
static int racing_already(const garage_build *from, const garage_build *b)
{
    if (!G.raced_on || from->custom != b->custom)
        return 0;
    garage_build x = G.raced, y = *b;
    x.setting = y.setting = 0;
    if (!garage_same(&x, &y))
        return 0;
    if (!b->custom)
        return from->machine == b->machine;
    for (int k = 0; k < 3; k++)
        if (from->part[k] != b->part[k] || colour_word(from, k) != colour_word(b, k))
            return 0;
    return from->pilot == b->pilot;
}

/* the disc's counts (app_disc.c; weak: a menu built into a program without it, gfx/build.sh's, has none) */
void app_dvd_counts(uint64_t *opens, uint64_t *reads) __attribute__((weak));
static double wall_ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static int race_build_of(const garage_build *build, int keep)
{
    const garage_build copy = *build, *b = &copy;
    garage_build from;
    read_racing(&from);
    const char *same = getenv("GARAGE_SWAP_SAME");    /* tests: =1 swaps a build the seat races already, the way before */
    const int already = !(same && same[0] == '1') && racing_already(&from, b);
    const uint32_t race = SIM_IMG_RACE;
    const uint32_t id = b->custom ? SIM_IMG_CUSTOM_ID : (uint32_t)b->machine;
    sim_s32(race + SIM_IMG_RACE_MACHINE0, id);
    *(uint8_t *)sim_host(race + SIM_IMG_RACE_MACHINES) = (uint8_t)id;
    *(uint8_t *)sim_host(race + SIM_IMG_RACE_SETTINGS) = (uint8_t)b->setting;
    write_entry(race + SIM_IMG_RACE_CUSTOM, b);
    trail_words(b->trail);
    gfx_mem_written(race + SIM_IMG_RACE_MACHINE0, 4);
    gfx_mem_written(race + SIM_IMG_RACE_MACHINES, 1);
    gfx_mem_written(race + SIM_IMG_RACE_SETTINGS, 1);
    char name[64], took[96] = "";
    uint64_t o0 = 0, r0 = 0, o1 = 0, r1 = 0;
    if (app_dvd_counts)
        app_dvd_counts(&o0, &r0);
    const double t0 = wall_ms();
    const int swapped = !already && garage_swap(GARAGE_SEAT, &from, b) == 0;
    /* (a swap makes the seat's burner records from the block's words; a seat that keeps its machine has them made anew) */
    const int trailed = !swapped && from.trail != b->trail ? trail_again(GARAGE_SEAT) : -1;
    if (swapped) {
        if (app_dvd_counts)
            app_dvd_counts(&o1, &r1);
        snprintf(took, sizeof took, " (%.1f ms, %llu disc reads, %llu files opened)", wall_ms() - t0,
                 (unsigned long long)(r1 - r0), (unsigned long long)(o1 - o0));
    }
    G.raced = *b, G.raced_on = 1;
    fprintf(stderr, "garage: the followed seat races %s from now (setting %d)%s%s\n", garage_name(b, name, sizeof name),
            b->setting, already ? ", already racing it (nothing made anew)"
                        : swapped ? ", swapped in the running race" : ", from the next race's set-up", took);
    if (from.trail != b->trail && trailed >= 0)
        fprintf(stderr, "garage: the followed seat's trail is %s from now: its %d burner records made anew in the running "
                "race\n", trail_text(b->trail, name, sizeof name), trailed);
    else if (from.trail != b->trail)
        fprintf(stderr, "garage: the followed seat's trail is %s from now: %s\n", trail_text(b->trail, name, sizeof name),
                swapped ? "its burner records made with the swap" : "from the next race's set-up");
    if (swapped && app_dvd_mark)
        app_dvd_mark("the Garage's swap");
    if (keep)
        garage_keep(b);
    return 0;
}

/* the seat's block holds b's machine: a stock machine's id, or a custom's parts, colours and pilot */
static int block_machine_is(const garage_build *now, const garage_build *b)
{
    return now->custom == b->custom &&
           (b->custom ? now->pilot == b->pilot && !memcmp(now->part, b->part, sizeof now->part) &&
                            colour_word(now, 0) == colour_word(b, 0) && colour_word(now, 1) == colour_word(b, 1) &&
                            colour_word(now, 2) == colour_word(b, 2)
                      : now->machine == b->machine);
}

/* Each menu frame: a stock machine's colour or own paint on the followed seat of a new demo race. The race block
 * carries the machine, its setting and a custom's parts and colours, but not a stock machine's look, which the set-up
 * leaves the machine's own; it is painted on the seat's car copy as the core paints a race's racers after their load
 * (boot.cpp PaintMachines: the stock file in place, or the paint), once the race runs. A race the build was swapped
 * into has the look from the swap. */
int app_step_demo_running(void) __attribute__((weak));
int app_step_demo_on(void) __attribute__((weak));       /* app_step.c: the running race is the demo's */
static int seat_paint(const garage_build *b, const char *when);
/* The demo's followed seat wears the emblems of the build it races (menu_emblem.c, each demo race's set-up), and a
 * change of them shows at once: each menu frame the build in the race block and the kept emblems (estore_changes) are
 * looked at, and on a change, or after a swap took the seat's emblems off, the set goes on the seat in the running race
 * (menu_emblems_demo_set: picture only) and the lobby link is told the racer's (the next online race's). Before
 * (owner, 2026-11-19: "I put an emblem on and didn't see my vehicle with it") the demo's races carried none, and a
 * change of emblems alone was no change of the build (racing_already), so nothing was made anew. */
int menu_demo_emblems(emblem_set *set)
{
    garage_build b;
    read_racing(&b);
    emblem_build_set(&b, set);
    return GARAGE_SEAT;
}
static void demo_emblems_frame(void)
{
    static uint32_t changes;
    static char key_was[ESTORE_KEY];
    static int said;
    garage_build b;
    read_racing(&b);
    char key[ESTORE_KEY];
    estore_key(&b, key);
    const uint32_t now = estore_changes();
    if (said && now == changes && !strcmp(key, key_was) && !G.emblems_again)
        return;
    if (said && now != changes)
        mo_racer_kept();                  /* (the lobby link's copy of the racer's emblems: app_lobby_racer_emblems) */
    said = 1, changes = now, G.emblems_again = 0;
    snprintf(key_was, sizeof key_was, "%s", key);
    static emblem_set set;
    emblem_build_set(&b, &set);
    menu_emblems_demo_set(GARAGE_SEAT, &set);
}

/* the way back's cut (menu.c wb_shown): the emblems put on the followed seat at once, before the demo's first draw */
void garage_demo_emblems_now(void)
{
    if (G.ready)
        demo_emblems_frame();
}

/* The way back's cut (menu.c wb_shown, in the demo's first step at its gate, before its frame routine draws): the cut's
 * swap of garage_frame below, at once, when the new race's seat was set up with another machine than the build raced
 * (leaving a replay: the demo's next race set up from the window main() left for it, and the build the menu kept for
 * race_back the race block's as the replay left it, so race_back found nothing to swap; the stock machine showed in the
 * demo's first picture, run rq-05 copy 1204). Only that swap; the rest stays garage_frame's. 1 swapped */
int garage_demo_look_now(void)
{
    if (G.look != 2 || !G.cut || !G.ready || !G.raced_on || !app_step_demo_running || !app_step_demo_running())
        return 0;
    garage_build now;
    read_racing(&now);
    if (block_machine_is(&now, &G.raced) && now.setting == G.raced.setting)
        return 0;
    G.look = 0, G.cut = 0;
    fprintf(stderr, "garage: the way back's cut: the new race's seat was set up with another machine: the raced build swapped "
            "in before its first picture\n");
    race_build_of(&G.raced, 0);
    return 1;
}

void garage_frame(void)
{
    loans_frame();
    menu_emblems_frame();
    demo_emblems_frame();
    const garage_build *b = &G.raced;
    stand_tick();
    grid_tick();
    if (!G.look || !app_step_demo_running)
        return;
    const int running = app_step_demo_running();
    if (G.look == 1 && !running)
        G.look = 2;                       /* between two races (app_step_demo_next), a race from the menu, the options */
    if (G.look != 2 || !running)
        return;
    G.look = 0;
    const int cut = G.cut;
    G.cut = 0;
    if (!G.ready || !G.raced_on)
        return;
    garage_build now;
    read_racing(&now);
    const int mine = block_machine_is(&now, b);
    if (cut && !(mine && now.setting == b->setting)) {
        /* after a course switch's cut: the new race was set up from the race block as it stood when its load began
         * (app_races.c); a build raced while it loaded went into the old race's block, so it is swapped in now */
        fprintf(stderr, "garage: the new race's seat was set up with another machine (raced while it loaded): "
                "the raced build swapped in\n");
        race_build_of(b, 0);
        return;                           /* (the swap gives the seat its look) */
    }
    if (mine && now.trail != b->trail) {
        /* the racer's machine, set up from a block without the racer's TRAIL: the demo after a race from the menu (its
         * window is the start's again, app_direct.c: the block as it was before the Garage's first word), or a TRAIL
         * changed while a course switch loaded. The block's words and the seat's flames (no swap) */
        char text[16];
        trail_words(b->trail);
        const int made = trail_again(GARAGE_SEAT);
        fprintf(stderr, "garage: the new race's seat was set up with another trail: the racer's (%s) put on, %d burner "
                "records made anew\n", trail_text(b->trail, text, sizeof text), made);
    }
    if (b->custom)
        return;
    if (G.painted) {   /* (painted before the race's first picture: garage_races_shown) */
        G.painted = 0;
        return;
    }
    seat_paint(b, "");
}

/* the followed seat's paint (its stock colour or own) on its car copy in the running race: presentation only (the car
 * copy's texture data, app_core_car_paint); 0 painted */
static int seat_paint(const garage_build *b, const char *when)
{
    const uint32_t objs = sim_g32(CAR_OBJECTS);
    if (W.on || !objs || (uint32_t)GARAGE_SEAT >= sim_img_machine_n() ||
        sim_g8(SIM_IMG_RACE + SIM_IMG_RACE_MACHINES + GARAGE_SEAT) != (uint32_t)b->machine)
        return -1;
    car_copy c;
    const uint32_t obj = objs + GARAGE_SEAT * CAR_SIZE;
    int done = -1;
    if (car_copy_find(obj, b->machine, &c) == 0)
        done = app_core_car_paint(c.at, b->machine, c.main, c.variant, b->stock_colour < 0 ? b->stock_paint | 0xFFu : 0,
                                  b->stock_colour < 0 ? -1 : b->stock_colour & 3);
    /* the pilot's texture of the colour (own paint: colour 0's), the set-up's colour 0 or the colour before replaced */
    const int pilot = b->stock_colour > 0 ? b->stock_colour & 3 : 0, piloted = pilot_colour(obj, pilot);
    char name[64];
    fprintf(stderr, "garage: the followed seat's %s in its %s %X in this race: %s, the pilot in colour %d's texture%s%s\n",
            garage_name(b, name, sizeof name), b->stock_colour < 0 ? "paint" : "stock colour",
            b->stock_colour < 0 ? b->stock_paint >> 8 : (uint32_t)b->stock_colour, done == 0 ? "painted" : "not painted",
            pilot, piloted == 0 ? "" : " (no pilot: not set)", when);
    return done;
}

/* A course switch's cut (app_races.c hold_shown: the new demo race's first frame shown, before it draws). That frame
 * resumes at its gate, past app_mode_hook, so garage_frame (in the menu's update, from the mode hook) and the emblems'
 * set-up (menu_emblems_shown, the same hook) came a frame late: the first picture had the machine in its stock colours,
 * no emblems (the owner, 2026-11-20: "The original color machine appears for a single frame"; runs w5-dv2, w5-dv3, with
 * or without the scene load). The paint is put on here, the seat's machine being the build raced: presentation only.
 * A swap of the machine (another build raced while the race loaded) or of its trail stays garage_frame's, in the step
 * after: the simulation reads the machine and its burner records, and a step earlier would change the race */
void garage_races_shown(void)
{
    if (!G.ready || G.look != 2 || !G.cut || !G.raced_on || G.raced.custom || !app_step_demo_on || !app_step_demo_on())
        return;
    garage_build now;
    read_racing(&now);
    if (!block_machine_is(&now, &G.raced) || now.setting != G.raced.setting || now.trail != G.raced.trail)
        return;   /* (garage_frame swaps or puts the trail on, and paints, as before) */
    G.painted = seat_paint(&G.raced, " (before its first picture)") == 0;
}

/* at the start: the machine the player's settings keep races (the launcher's racer, or the last left in the Garage);
 * none chosen, the default one (Wild Goose) */
static void race_kept(void)
{
    app_core_build k;
    garage_build b;
    if (app_settings_racer_get(&k) < 0)
        return;
    if (!saved_build(&k, &b)) {
        fprintf(stderr, "garage: the player's settings keep a machine the Garage cannot make: the demo's own\n");
        return;
    }
    b.trail = garage_trail(k.trail);
    G.edit = b;
    G.kept = b, G.kept_on = 1;
    race_build(0);
}

/* the room's models (init/custom: the stand; init/sel: the backdrop), for the session */
static void room_in(void *unused)
{
    (void)unused;
    pres_enter();
    void *tpl = fn_1_D3884(G.scratch);
    void *gma = tpl ? fn_1_D358C(sim_host(G.scratch + 0x20), tpl) : 0;
    void *stpl = gma ? fn_1_D3884(G.scratch + 0x40) : 0;
    void *sgma = stpl ? fn_1_D358C(sim_host(G.scratch + 0x60), stpl) : 0;
    pres_leave();
    G.tpl = tpl ? sim_guest(tpl) : 0, G.gma = gma ? sim_guest(gma) : 0;
    G.sel_tpl = stpl ? sim_guest(stpl) : 0, G.sel_gma = sgma ? sim_guest(sgma) : 0;
    memcpy(G.light, sim_host(LIGHT_RECORD), sizeof G.light), G.light_ok = 1;
}

static void stand_trail_init(void);
int garage_init(void)
{
    if (G.ready)
        return 0;
    if (pres_mem_init() != 0)
        return -1;
    /* the Garage's own instance (none: its loads in the race shown, given back before each race's end) */
    if (app_garage_boot && app_garage_boot() != 0)
        fprintf(stderr, "garage: no instance of its own: its models are loaded in the race shown\n");
    G.scratch = pres_take(0x400, 32);
    G.car = pres_alloc(CAR_SIZE);
    G.record = pres_alloc(RECORD_SIZE);
    G.parts = pres_alloc(PARTS_SIZE);
    W.saved = pres_alloc(CAR_SIZE);
    W.parts = pres_alloc(PARTS_SIZE);
    for (int k = 0; k < 2; k++)
        W.gcar[k] = pres_alloc(CAR_SIZE), W.gparts[k] = pres_alloc(PARTS_SIZE);
    W.work = pres_alloc(WORK_SIZE);
    W.stack = pres_take(SWAP_STACK, 64);
    G.stats_record = pres_alloc(RECORD_SIZE);
    stand_trail_init();                    /* (the stand's trail's sprites: none without them) */
    G.car_paint = &s_paints[0];
    for (int i = 0; i < STAND_SETS; i++) {
        SETS[i].car = pres_alloc(CAR_SIZE), SETS[i].record = pres_alloc(RECORD_SIZE), SETS[i].parts = pres_alloc(PARTS_SIZE);
        SETS[i].car_paint = &s_paints[i + 1];
        if (!SETS[i].car || !SETS[i].record || !SETS[i].parts) {
            fprintf(stderr, "garage: presentation memory has no room for the stand's sets\n");
            return -1;
        }
        memset(sim_host(SETS[i].record), 0, RECORD_SIZE);
        gfx_mem_written(SETS[i].record, RECORD_SIZE);
    }
    if (grid_alloc() != 0) {
        fprintf(stderr, "garage: presentation memory has no room for CHOOSE's machines' objects\n");
        return -1;
    }
    if (!G.scratch || !G.car || !G.record || !G.parts || !W.saved || !W.parts || !W.work || !W.stack || !G.stats_record ||
        !W.gcar[0] || !W.gcar[1] || !W.gparts[0] || !W.gparts[1]) {
        fprintf(stderr, "garage: presentation memory has no room for the Garage's blocks (the swap's stack %s)\n",
                W.stack ? "taken" : "not taken");
        return -1;
    }
    memset(sim_host(G.record), 0, RECORD_SIZE);
    gfx_mem_written(G.record, RECORD_SIZE);
    put_str(G.scratch, "init/custom.tpl");
    put_str(G.scratch + 0x20, "init/custom.gma");
    put_str(G.scratch + 0x40, "init/sel.tpl");
    put_str(G.scratch + 0x60, "init/sel.gma");
    in_garage(room_in, 0);
    if (!G.gma) {
        fprintf(stderr, "garage: init/custom did not load\n");
        return -1;
    }
    if (!G.sel_gma)
        fprintf(stderr, "garage: init/sel did not load: no backdrop\n");
    const uint32_t entries = sim_g32(G.gma + 8);
    G.base_model = pres_has(entries, 8) ? sim_g32(entries) : 0;
    fprintf(stderr, "garage: init/custom at %08X (the stand %08X), %u KiB of the %s zone free, %u KiB of the blocks\n",
            G.gma, G.base_model, pres_zone_free(inst_on() ? PRES_GARAGE : pres_zone_here()) >> 10,
            pres_zone_name(inst_on() ? PRES_GARAGE : pres_zone_here()), pres_take_left() >> 10);
    if (!pres_has(G.base_model, 0x40))
        return -1;
    G.ready = 1;
    launcher_customs();                   /* (once: the 0.6.x launcher's saved customs into garage-builds.json) */
    if (&app_garage_away && &app_garage_back)
        app_garage_away = pres_away, app_garage_back = pres_back;   /* (a sliced load leaves its zone between slices) */
    read_racing(&G.edit);
    race_kept();
    G.view = G.edit;
    if (app_sound_garage_open)
        app_sound_garage_open();          /* Feather read now, not while the sweep plays */
    return 0;
}

/* ---- the scene ---- */

/* a point of the menu's frame (Blender: the machine at the origin facing -Y, its left +X, Z up, 0.12 under it) in the
 * room's (the stand's machine at `at`, unturned: x right, y up, z back), at the machine's scale (menu.c world_point) */
static void room_point(const float b[3], const float at[3], float s, float o[3])
{
    o[0] = at[0] + s * -b[0], o[1] = at[1] + s * (b[2] - 0.12f), o[2] = at[2] + s * b[1];
}

/* the room's view from the menu camera's place and look point (Blender units, the machine's frame), as garage_draw
 * makes it with the game's lookAt fn_8006F038 (mtxA = Rx(-pitch) Ry(-yaw) T(-eye), no roll; its angles unquantised
 * here): a 4x4, row-major */
static void room_view(const float eye_b[3], const float look_b[3], float scale, double v[16])
{
    static const float at[3] = {0.0f, -0.5f, 0.0f};
    float e[3], l[3];
    room_point(eye_b, at, scale, e);
    room_point(look_b, at, scale, l);
    const double dx = (double)e[0] - l[0], dy = (double)l[1] - e[1], dz = (double)e[2] - l[2];
    const double ax = -atan2(dy, sqrt(dx * dx + dz * dz)), ay = -atan2(dx, dz);
    const double cx = cos(ax), sx = sin(ax), cy = cos(ay), sy = sin(ay);
    /* Rx(ax) Ry(ay) */
    const double r[3][3] = {{cy, 0, sy}, {sx * sy, cx, -sx * cy}, {-cx * sy, sx, cx * cy}};
    for (int i = 0; i < 3; i++) {
        v[4 * i + 0] = r[i][0], v[4 * i + 1] = r[i][1], v[4 * i + 2] = r[i][2];
        v[4 * i + 3] = -(r[i][0] * e[0] + r[i][1] * e[1] + r[i][2] * e[2]);
    }
    v[12] = v[13] = v[14] = 0, v[15] = 1;
}
static void m4_mul(double o[16], const double a[16], const double b[16])
{
    double t[16];
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++)
            t[4 * i + k] = a[4 * i] * b[k] + a[4 * i + 1] * b[4 + k] + a[4 * i + 2] * b[8 + k] + a[4 * i + 3] * b[12 + k];
    memcpy(o, t, sizeof t);
}
/* a rigid 4x4's inverse */
static void m4_rigid_inverse(double o[16], const double a[16])
{
    double t[16];
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            t[4 * i + k] = a[4 * k + i];
    for (int i = 0; i < 3; i++)
        t[4 * i + 3] = -(t[4 * i] * a[3] + t[4 * i + 1] * a[7] + t[4 * i + 2] * a[11]);
    t[12] = t[13] = t[14] = 0, t[15] = 1;
    memcpy(o, t, sizeof t);
}
void garage_host(const float eye_n[3], const float look_n[3], const float eye_t[3], const float look_t[3], float scale,
                 float spin_by, float machine_by, float host[3][16])
{
    double vn[16], vt[16], inv[16], h[16];
    room_view(eye_n, look_n, scale, vn);
    room_view(eye_t, look_t, scale, vt);
    m4_rigid_inverse(inv, vn);
    m4_mul(h, vt, inv);
    for (int k = 0; k < 16; k++)
        host[0][k] = (float)h[k];
    /* the stand turns by -turn about the stand's point, the machine on it by +turn (garage_draw): T(at) Ry(-+by) T(-at) */
    for (int j = 1; j < 3; j++) {
        const double a = (j == 1 ? -(double)spin_by : (double)machine_by) * 3.14159265358979 / 180.0, c = cos(a), s = sin(a);
        const double atx = 0.0, aty = -0.5, atz = 0.0;
        const double w[16] = {c, 0, s, atx - (c * atx + s * atz), 0, 1, 0, 0, -s, 0, c, atz - (-s * atx + c * atz), 0, 0, 0, 1};
        (void)aty;
        double m[16];
        m4_mul(m, vt, w);
        m4_mul(m, m, inv);
        for (int k = 0; k < 16; k++)
            host[j][k] = (float)m[k];
    }
}

/* the materials flagged 0x20000 lit by the pulsing texture matrix (fn_3_20B3C's inline model draw) */
static void draw_pulsing_model(uint32_t model, uint32_t frame)
{
    const uint32_t n = sim_g16(model + 0x18);
    const uint32_t m = sim_g32(0x801A6D00u);   /* lbl_801A6D00 */
    for (uint32_t j = 0; j < n && j < 64; j++)
        if (sim_g32(model + 0x40 + 0x20u * j) & 0x20000u) {
            fn_1_56018(1);
            ppc_mtx_lbl_8006D784((float *)sim_host(m + 0x60));
            sim_sf(m + 0x6C, 1.0f - ppc_mtx_lbl_8006D188((int32_t)(DEG2S * (float)(frame % 180u)) + 0x4000));
            gfx_mem_written(m + 0x6C, 4);
            fn_1_560F0(0, sim_host(m + 0x60));
        }
    fn_80072558();
    fn_1_55210(sim_host(model));
}

/* ---- the machine opened (garage_open): the body's two attachment points (its entry's +0x23C the cockpit's, +0x228 the
 * booster's, as fn_1_14E2DC's body draw finds them) moved by the parts' offsets less the body's for the one draw, the
 * body's own offset a translation of mtxA (the machine's frame, after its scale) ---- */
#define PART_ENTRY 0x360u
#define POINT_COCKPIT 0x23Cu
#define POINT_BOOSTER 0x228u
static uint32_t body_entry(void)
{
    for (uint32_t e = 0; e < 3; e++)
        if ((int16_t)sim_g16(G.parts + e * PART_ENTRY) >= 0 && (int16_t)sim_g16(G.parts + e * PART_ENTRY) < 25)
            return G.parts + e * PART_ENTRY;
    return 0;
}
void garage_open(const float off[3][3])
{
    if (off)
        memcpy(G.open, off, sizeof G.open);
    else
        memset(G.open, 0, sizeof G.open);
}
static uint32_t parts_open_begin(float spin, float scale)
{
    const uint32_t e = body_entry();
    G.drawn_parts = e != 0, G.drawn_turn = spin, G.drawn_scale = scale;
    if (!e)
        return 0;
    for (int i = 0; i < 3; i++)
        G.drawn_point[0][i] = sim_gf(e + POINT_COCKPIT + 4u * (uint32_t)i), G.drawn_point[1][i] = sim_gf(e + POINT_BOOSTER + 4u * (uint32_t)i);
    int any = 0;
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 3; i++)
            any |= G.open[k][i] != 0.0f;
    if (!any)
        return 0;                         /* closed: the draw exactly as before */
    const uint32_t s = G.scratch;
    put_v3(s + 0xB0, G.open[0][0], G.open[0][1], G.open[0][2]);
    ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xB0));
    for (int i = 0; i < 3; i++) {
        sim_sf(e + POINT_COCKPIT + 4u * (uint32_t)i, G.drawn_point[0][i] + G.open[1][i] - G.open[0][i]);
        sim_sf(e + POINT_BOOSTER + 4u * (uint32_t)i, G.drawn_point[1][i] + G.open[2][i] - G.open[0][i]);
    }
    return e;
}
static void parts_open_end(uint32_t e)
{
    if (!e)
        return;
    for (int i = 0; i < 3; i++) {
        sim_sf(e + POINT_COCKPIT + 4u * (uint32_t)i, G.drawn_point[0][i]);
        sim_sf(e + POINT_BOOSTER + 4u * (uint32_t)i, G.drawn_point[1][i]);
    }
}
/* a point of the machine's own frame (x across, y up, z back) on the stand turned `turn` degrees, in the menu's units:
 * the turntable's turn (mtxA_rotate_y: x' = c x + s z, z' = -s x + c z), then the room to the menu's units (room_point
 * backwards: b = (-x, z, y + 0.12) of the turned point) */
void garage_stand_point(const float l[3], float turn, float out[3])
{
    const float a = turn * 3.14159265f / 180.0f, c = cosf(a), sn = sinf(a);
    const float x = c * l[0] + sn * l[2], y = l[1], z = -sn * l[0] + c * l[2];
    out[0] = -x, out[1] = z, out[2] = y + GARAGE_STAND_Z;
}
int garage_part_anchor(int k, float out[3])
{
    if (!G.drawn_parts || k < 0 || k > 2 || !G.on.custom)
        return 0;
    /* the part's point in the machine's frame (the body's: a little over its origin) */
    float l[3];
    for (int i = 0; i < 3; i++)
        l[i] = (k == 0 ? (i == 1 ? 0.25f : 0.0f) : G.drawn_point[k - 1][i]) + G.open[k][i];
    garage_stand_point(l, G.drawn_turn, out);
    return 1;
}

/* ---- the stand's emblems (README.md "Emblems: the station") ----
 * The machine on the stand wears the station's four slots as the game's paste editor shows them (customize.rel
 * fn_3_11FF0's set-up of fn_1_82C70's steps): a garage record of ours (menu_emblem.c emblem_record_fill), the emblem
 * shells loaded by the game's fn_1_7F254, a work area whose projectors and depth pictures fn_1_FD844 makes (again at
 * each change: the depth pass's 128 x 128 corner of the EFB put aside and laid back, as the thumbnails' tile), and
 * after the machine each frame the game's own emblem draw fn_1_FCFA4 (mode 0x20000000, no per-frame test: the stand's
 * car has no race position, so fn_1_FDD7C draws in mtxB, set to the machine's). A custom machine is a parts record,
 * not a car object: a car object of ours carries it (+0x390 the parts flag, +0x3A0 the parts record, +0x328 0x32, the
 * level), the fields the emblem code reads. All in presentation memory (game-code data). */
extern void fn_1_FC4E0(void *work, int count);
extern void *fn_1_7F254(void *record, void *levels);
extern int fn_1_FD844(void *record, void *work);
extern void fn_1_FCFA4(void *work);
extern void fn_1_FDC00(void *work, void *slot, float alpha);
extern void fn_1_FDD7C(void *work, void *slot);
extern void fn_1_150464(uint32_t shells);
extern void fn_1_810E4(uint32_t shells);
extern void fn_1_46B4(uint32_t heap, uint32_t block, const char *file, int line);
#define EMB_HEAP_WORD 0x801A6410u
#define EMB_CAR_FLAGS 0x390u
#define EMB_CAR_PARTS 0x04000000u
#define EMB_CAR_PARTS_TABLE 0x3A0u
#define EMB_CAR_SHELLS 0x3A4u
#define EMB_CAR_LEVEL 0x3BAu
#define EMB_CAR_MACHINE 0x328u
#define EMB_CAR_POSITION 0x32Cu
#define EMB_WORK_CAR 0x0u
#define EMB_WORK_COUNT 0x4u
#define EMB_WORK_ALPHA 0x8u
#define EMB_WORK_MODE 0xCu
#define EMB_WORK_PRE 0x10420u
#define EMB_WORK_TEST 0x10424u
#define EMB_WORK_DEPTH 0x10428u
#define EMB_WORK_DRAW 0x1042Cu
#define EMB_LEVELS 7u
#define EMB_WORK_SLOT 0x4100u            /* the work area's slots (bg_cas.c FD844_Slot) */
#define EMB_SLOT_MTX 0xC0u                /* the projector's view, 3 x 4 */
#define EMB_SLOT_W 0x4104u
#define EMB_SLOT_H 0x4108u
#define EMB_SLOT_TEX 0x4110u              /* the record's slot, 0 when off */
#define EMB_PROJ_NEAR 2.0f
#define EMB_PROJ_FAR 8.0f
#define EMB_PROJ_EYE 5.0f                 /* the eye's distance from the target (menu_emblem.c PASTE_EYE_Z) */
static struct {
    uint32_t work, rec, fake;             /* pooled: the work area, the record, the car object the emblems are on */
    uint32_t car;                         /* the car object drawn (GE.fake), 0 none */
    uint32_t shells;                      /* the shells loaded on it (0 none), for the machine of `shells_for` */
    int shells_parts;
    inst_ref own;
    emblem_set set;
    int want;                             /* garage_stand_emblems: the set changed (or the stand did) */
    int on;                               /* drawn each frame */
    uint32_t sig_car, sig_parts;          /* what the shells were made for */
    garage_build sig_build;
    int sig_ok;
    int manual;                           /* the station's set, not the kept one */
    char auto_key[ESTORE_KEY];
    uint32_t auto_changes;
    uint32_t frames;                      /* garage_draw's calls */
    uint32_t made_at;                     /* the call the projectors were last made in (GARAGE_HALO_LOG) */
    int project;                          /* the record made: fn_1_FD844 after the machine's next draw */
    float mv[12];                         /* the machine's model-view at its last draw (garage_stand_emblem_frame) */
    float lens[3];                        /* garage_draw's projection: 1 / tan(half fov), the shift x 2, the aspect */
    uint32_t mv_at;                       /* GE.frames when mv was taken */
    struct { uint32_t shells; uint64_t after; int parts; inst_ref own; } grave[4];   /* shells given back, freed once
                                                                          * Aurora has decoded past their fence (gfx_fence) */
} GE;

void garage_stand_emblems(const emblem_set *set)
{
    if (set)
        GE.set = *set;
    else
        memset(&GE.set, 0, sizeof GE.set);
    GE.want = 1, GE.manual = 1;
}
void garage_stand_emblems_auto(void) { GE.manual = 0, GE.want = 1, GE.auto_changes = estore_changes() - 1; }

/* each machine shown wears its own kept set (the station closed) */
static void stand_emblems_auto_set(void)
{
    if (GE.manual)
        return;
    char key[ESTORE_KEY];
    estore_key(&G.on, key);
    if (GE.want || strcmp(key, GE.auto_key) || GE.auto_changes != estore_changes()) {
        snprintf(GE.auto_key, sizeof GE.auto_key, "%s", key);
        GE.auto_changes = estore_changes();
        if (!estore_get(key, &GE.set) && !G.on.custom && emblem_own())
            emblem_slot_default(&GE.set.slot[0], emblem_own(), 0);   /* the emblem file from before the station */
        GE.want = 1;
    }
}

static void grave_free(int all)
{
    for (int i = 0; i < 4; i++) {
        if (!GE.grave[i].shells || (!all && !gfx_fence_passed(GE.grave[i].after)))
            continue;
        if (INST_SEE(GE.grave[i].own, "the stand's emblem shells")) {
            pres_enter();
            if (GE.grave[i].parts)
                fn_1_150464(GE.grave[i].shells);
            else
                fn_1_810E4(GE.grave[i].shells);
            fn_1_46B4(sim_g32(EMB_HEAP_WORD), GE.grave[i].shells, "menu_garage.c", __LINE__);
            pres_leave();
        }
        GE.grave[i].shells = 0;
    }
}
static void stand_emblems_free(void)
{
    if (GE.shells) {
        int i = 0;
        while (i < 4 && GE.grave[i].shells)
            i++;
        if (i == 4) {
            grave_free(0);                  /* (those Aurora has decoded past first) */
            for (i = 0; i < 4 && GE.grave[i].shells; i++)
                ;
        }
        if (i == 4) {
            fprintf(stderr, "garage: four sets of emblem shells given back and Aurora past none of them: freed at once\n");
            grave_free(1), i = 0;
        }
        GE.grave[i].shells = GE.shells, GE.grave[i].after = gfx_fence(), GE.grave[i].parts = GE.shells_parts;
        GE.grave[i].own = GE.own;
    }
    if (GE.car) {
        sim_s32(GE.car + EMB_CAR_SHELLS, 0);
        gfx_mem_written(GE.car + EMB_CAR_SHELLS, 4);
    }
    GE.shells = 0, GE.car = 0, GE.on = 0;
}

/* the stand's machine now as a car object of ours (the stand's own is freed by fn_1_7F658, shells and all): a stock
 * machine's a copy of the stand's (its models lent), a custom's made over the parts record; its machine and entries */
static uint32_t stand_car(int *machine, int *parts, const uint8_t **entries)
{
    if (!G.shown || (G.on.custom ? !G.parts_loaded : !G.car_loaded))
        return 0;
    if (!GE.fake && !(GE.fake = pres_alloc(0x440)))
        return 0;
    if (G.on.custom) {
        memset(sim_host(GE.fake), 0, 0x440);
        sim_s32(GE.fake + EMB_CAR_FLAGS, EMB_CAR_PARTS);
        sim_s32(GE.fake + EMB_CAR_PARTS_TABLE, G.parts);
        sim_s8(GE.fake + EMB_CAR_MACHINE, 0x32);
        *machine = 0x32, *parts = 1, *entries = (const uint8_t *)sim_host(G.record + RECORD_ENTRY + 4);
    } else {
        memcpy(sim_host(GE.fake), sim_host(G.car), 0x440);
        *machine = G.on.machine, *parts = 0, *entries = NULL;
    }
    sim_s32(GE.fake + EMB_CAR_SHELLS, 0);
    sim_s32(GE.fake + EMB_CAR_POSITION, 0);
    sim_s16(GE.fake + EMB_CAR_LEVEL, PARTS_LEVEL);
    gfx_mem_written(GE.fake, 0x440);
    return GE.fake;
}

/* at the top of garage_draw (the picture is the race's; the depth pass's corner put aside and laid back): the shells
 * loaded when the machine changes, the record and its projectors made again when the slots change */
static void stand_emblems_make(void)
{
    GE.frames++;
    grave_free(0);
    if (!G.shown || (G.on.custom ? !G.parts_loaded : !G.car_loaded)) {
        if (GE.shells)
            stand_emblems_free();
        GE.sig_ok = 0;
        return;
    }
    stand_emblems_auto_set();
    const int machine_same = GE.sig_ok && G.car == GE.sig_car && G.parts == GE.sig_parts &&
                             !memcmp(&G.on, &GE.sig_build, sizeof G.on);
    if (!GE.want && machine_same)
        return;
    GE.want = 0;
    if (!machine_same)
        stand_emblems_free();
    GE.sig_ok = 1, GE.sig_car = G.car, GE.sig_parts = G.parts, GE.sig_build = G.on;
    GE.on = 0;
    if (!emblem_set_used(&GE.set))
        return;
    if ((!GE.work && !(GE.work = pres_alloc(EMBLEM_WORK_BYTES))) || (!GE.rec && !(GE.rec = pres_alloc(EMBLEM_RECORD_BYTES))))
        return;
    int machine = 0, parts = 0;
    const uint8_t *entries = NULL;
    if (!GE.shells) {
        const uint32_t car = stand_car(&machine, &parts, &entries);
        if (!car || emblem_record_fill(GE.rec, machine, parts, entries, &GE.set, "the stand's") < 0)
            return;
        pres_enter();
        void *shells = fn_1_7F254(sim_host(GE.rec), sim_host(EMB_LEVELS));
        pres_leave();
        if (!shells)
            return;
        GE.car = car, GE.shells = SIM_A(shells), GE.shells_parts = parts, GE.own = inst_ref_here(car);
        sim_s32(car + EMB_CAR_SHELLS, GE.shells);
        gfx_mem_written(car + EMB_CAR_SHELLS, 4);
    } else {
        machine = G.on.custom ? 0x32 : G.on.machine, parts = G.on.custom;
        entries = parts ? (const uint8_t *)sim_host(G.record + RECORD_ENTRY + 4) : NULL;
    }
    if (emblem_record_fill(GE.rec, machine, parts, entries, &GE.set, "the stand's") <= 0)
        return;
    const uint32_t w = GE.work, car = GE.car;
    fn_1_FC4E0(sim_host(w), 1);
    sim_s32(w + EMB_WORK_PRE, 0);
    sim_s32(w + EMB_WORK_TEST, 0);                /* (no race position: always drawn) */
    sim_s32(w + EMB_WORK_DEPTH, SIM_FA(fn_1_FDC00));
    sim_s32(w + EMB_WORK_DRAW, SIM_FA(fn_1_FDD7C));
    sim_s8(w + EMB_WORK_COUNT, 4);
    sim_s32(w + EMB_WORK_CAR, car);
    sim_sf(w + EMB_WORK_ALPHA, 1.0f);
    sim_s32(w + EMB_WORK_MODE, 0x20000000u);
    gfx_mem_written(w, EMBLEM_WORK_BYTES);
    GE.project = 1;                               /* (after the machine's draw: stand_emblems_draw) */
}

/* after the machine, its model's matrix in mtxA: the emblems drawn in it (fn_1_FDD7C reads mtxB without a race
 * position), mtxB given back */
static void stand_emblems_draw(void)
{
    if (!GE.car || !INST_SEE(GE.own, "the stand's emblems"))
        return;
    const uint32_t s = G.scratch;                           /* (0x280 and 0x2C0: two matrices, free while this draws) */
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x2C0));   /* mtxA: the machine's */
    for (int i = 0; i < 12; i++)
        GE.mv[i] = sim_gf(s + 0x2C0 + 4u * (uint32_t)i);
    GE.mv_at = GE.frames;
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x280));   /* mtxB: the view */
    if (GE.project) {
        /* the projectors and depth pictures, right after the machine's own draw (the game's state for its models as
         * the race's set-up has it): the depth pass's 128 x 128 corner of the EFB put aside and laid back. The room's
         * projection, viewport and scissor are kept around it and put back after: the corner's own and the menu's 2D
         * (menu_gx_rect_aside/_back, menu_gx_tile_end) were left in place, so what the room draws after it in this
         * frame (the emblems, the trail, and the sorted list's translucent parts, fn_1_545B8: the stand's blue ring,
         * the glass) went out under the wrong projection and was not seen. A frame with the projectors made is every
         * change of the stand's machine (paint, emblem, part, setting, another machine: the shells made again):
         * the ring blinked out for one picture at each (the owner, 2026-11-20). */
        GE.project = 0, GE.made_at = GE.frames;
        const uint32_t keep = s + 0x340;                    /* (0x340: projection 7, viewport 6, scissor 4 words) */
        GXGetProjectionv((float *)sim_host(keep));
        fn_80038F10((float *)sim_host(keep + 0x1C));
        GXGetScissor((uint32_t *)sim_host(keep + 0x34), (uint32_t *)sim_host(keep + 0x38), (uint32_t *)sim_host(keep + 0x3C),
                     (uint32_t *)sim_host(keep + 0x40));
        uint32_t r[4];
        menu_gx_rect_exact(0, 0, 128, 128, r);
        menu_gx_tile_begin(0, 0, 128, 128);
        menu_gx_rect_aside(r, 0x000000FFu);
        menu_emblems_depth_wait(1);                         /* (drawn once: no draw of it left out, menu_emblem.c) */
        GE.on = fn_1_FD844(sim_host(GE.rec), sim_host(GE.work)) != 0;
        menu_emblems_depth_wait(0);
        menu_gx_rect_back(r);
        menu_gx_tile_end();
        ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x280));
        ppc_mtx_lbl_8006DCDC();
        static int old = -1;                                /* GARAGE_HALO_OLD=1 (a test): not put back, as before */
        if (old < 0)
            old = getenv("GARAGE_HALO_OLD") != NULL;
        if (!old) {
            GXSetProjectionv((float *)sim_host(keep));
            fn_80038EEC(sim_gf(keep + 0x1C), sim_gf(keep + 0x20), sim_gf(keep + 0x24), sim_gf(keep + 0x28), sim_gf(keep + 0x2C),
                    sim_gf(keep + 0x30));
            fn_80074188(sim_g32(keep + 0x34), sim_g32(keep + 0x38), sim_g32(keep + 0x3C), sim_g32(keep + 0x40));
        }
    }
    if (GE.on) {
        ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x2C0));
        ppc_mtx_lbl_8006DCDC();                             /* mtxB = the machine's */
        fn_1_FCFA4(sim_host(GE.work));
        ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x280));
        ppc_mtx_lbl_8006DCDC();                             /* mtxB back */
    }
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x2C0));
}

int garage_stand_emblem_frame(int slot, const float lo[3], const float hi[3], float mv[12], float lens[3],
                              float nearq[4][3], float farq[4][3])
{
    if (!GE.on || !GE.work || slot < 0 || slot >= EMBLEM_SLOTS || !GE.set.slot[slot].used || GE.mv_at != GE.frames)
        return 0;
    uint32_t n = 0;                                         /* the record's slots are the used ones, in order */
    for (int i = 0; i < slot; i++)
        n += GE.set.slot[i].used != 0;
    const uint32_t w = GE.work + n * EMB_WORK_SLOT;
    if (!sim_g32(w + EMB_SLOT_TEX))
        return 0;
    float m[12];
    for (int i = 0; i < 12; i++)
        m[i] = sim_gf(w + EMB_SLOT_MTX + 4u * (uint32_t)i);
    /* the projector is a frustum of half size W x H at distance 2 (fn_1_FC760: C_MTXFrustum, near 2, far 8, FD844's
     * lbl_1_bss_850D4 / D8) looking from (x, y, 5) at (x, y, 0). Its middle ray (the eye R^T (-t), the way
     * R^T (0, 0, -1): the view is rigid, lookAt x Rx x Ry) enters the part's box at `d0` and goes on to the target
     * (5), or leaves the box before it */
    float e[3], r[3], t0 = EMB_PROJ_NEAR, t1 = EMB_PROJ_FAR;
    for (int i = 0; i < 3; i++)
        e[i] = -(m[i] * m[3] + m[4 + i] * m[7] + m[8 + i] * m[11]), r[i] = -m[8 + i];
    int hit = lo && hi;
    for (int i = 0; i < 3 && hit; i++) {
        if (fabsf(r[i]) < 1e-6f) {
            hit = e[i] >= lo[i] && e[i] <= hi[i];
            continue;
        }
        float a = (lo[i] - e[i]) / r[i], b = (hi[i] - e[i]) / r[i];
        if (a > b) {
            const float x = a;
            a = b, b = x;
        }
        t0 = a > t0 ? a : t0, t1 = b < t1 ? b : t1;
        hit = t0 <= t1;
    }
    const float d0 = hit ? t0 : EMB_PROJ_EYE, d1 = hit ? fmaxf(t0, fminf(EMB_PROJ_EYE, t1)) : EMB_PROJ_EYE;
    const float W = sim_gf(w + EMB_SLOT_W) / EMB_PROJ_NEAR, H = sim_gf(w + EMB_SLOT_H) / EMB_PROJ_NEAR;
    static const float corner[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 2; k++) {
            const float d = k ? d1 : d0;
            const float v[3] = {corner[c][0] * W * d - m[3], corner[c][1] * H * d - m[7], -d - m[11]};
            float *p = k ? farq[c] : nearq[c];
            for (int i = 0; i < 3; i++)
                p[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2];
        }
    memcpy(mv, GE.mv, sizeof GE.mv);
    memcpy(lens, GE.lens, sizeof GE.lens);
    return 1;
}

/* ---- "from this face" (the EMBLEM station, README.md "Emblems: snapping, faces, mouse and keys") ----
 * The machine's surface under a ray, from the game's own drawing of it: at the stand's next draw gfx's vertex tap (gfx.h
 * gfx_vertex_tap_begin, gfx_vertex_tap_prims) tells every vertex of the machine's draws where it lands in the camera's
 * space and which primitive it is in; the faces are made from them (quads, triangles, strips, fans) into host memory,
 * then the ray is met with each (both sides: the model's winding is not read) and the nearest is the face. Its normal is
 * the faces round the point that lie within 25 degrees of it, averaged by area (a tessellated panel reads as one face, a
 * crease stays a crease), turned towards the ray's start. Point and normal go back into the machine's frame by the
 * machine's model-view (mtxA after its draw, as stand_emblems_draw reads it). One frame's tap, only when asked: the
 * drawing is not changed (the bytes go on to the renderer as ever). Translucent parts (glass, sorted into the game's
 * list) are not in it. */
#define PICK_MOST (1u << 18)                  /* faces kept at most (a machine has some 4,000-20,000) */
#define PICK_COS 0.906f                       /* cos 25 degrees: the faces taken into the normal */
#define PICK_ROUND 0.18f                      /* ... within this of the point (the machine's units) */
static struct {
    int asked, kind, answered, hit;
    float a[3], b[3];                         /* kind 1: the picture's point (1080ths); kind 2: a ray (from, way) */
    float at[3], n[3];                        /* the answer, in the machine's frame */
    float *tri;                               /* faces as drawn: 9 floats each (host memory) */
    uint32_t tris, cap;
    unsigned op, count, k;                    /* the draw being told: its primitive, its vertices, the vertex now */
    float v0[3], v1[3], v2[3];
} GP;
static void pick_face(const float *a, const float *b, const float *c)
{
    if (GP.tris >= PICK_MOST)
        return;
    if (GP.tris == GP.cap) {
        const uint32_t cap = GP.cap ? GP.cap * 2 : 8192;
        float *t = (float *)realloc(GP.tri, (size_t)cap * 9 * sizeof(float));
        if (!t)
            return;
        GP.tri = t, GP.cap = cap;
    }
    float *t = GP.tri + (size_t)GP.tris++ * 9;
    memcpy(t, a, 12), memcpy(t + 3, b, 12), memcpy(t + 6, c, 12);
}
static void pick_prim(void *user, unsigned op, unsigned count)
{
    (void)user;
    GP.op = op, GP.count = count, GP.k = 0;
}
static void pick_vertex(void *user, const float at[3])
{
    (void)user;
    const unsigned k = GP.k++;
    switch (GP.op) {
    case 0x80:                                /* quads: (0 1 2) (0 2 3) */
        if (k % 4 == 0)
            memcpy(GP.v0, at, 12);
        else if (k % 4 == 1)
            memcpy(GP.v1, at, 12);
        else if (k % 4 == 2)
            memcpy(GP.v2, at, 12), pick_face(GP.v0, GP.v1, GP.v2);
        else
            pick_face(GP.v0, GP.v2, at);
        break;
    case 0x90:                                /* triangles */
        if (k % 3 == 0)
            memcpy(GP.v0, at, 12);
        else if (k % 3 == 1)
            memcpy(GP.v1, at, 12);
        else
            pick_face(GP.v0, GP.v1, at);
        break;
    case 0x98:                                /* a strip: each vertex with the two before it */
        if (k >= 2)
            pick_face(GP.v0, GP.v1, at);
        memcpy(GP.v0, GP.v1, 12), memcpy(GP.v1, at, 12);
        break;
    case 0xA0:                                /* a fan: the first, the one before, this */
        if (k == 0)
            memcpy(GP.v0, at, 12);
        else {
            if (k >= 2)
                pick_face(GP.v0, GP.v1, at);
            memcpy(GP.v1, at, 12);
        }
        break;
    default: break;                           /* (lines and points: no faces) */
    }
}
static void v3_sub(const float *a, const float *b, float *o) { o[0] = a[0] - b[0], o[1] = a[1] - b[1], o[2] = a[2] - b[2]; }
static void v3_cross(const float *a, const float *b, float *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}
static float v3_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
/* the ray (camera space) met with the faces kept: the nearest, its point and its area-averaged normal facing `o` */
static int pick_meet(const float o[3], const float d[3], float round, float at[3], float n[3])
{
    float best = 1e30f;
    int hit = -1;
    for (uint32_t i = 0; i < GP.tris; i++) {
        const float *t = GP.tri + (size_t)i * 9;
        float e1[3], e2[3], p[3], q[3], s0[3];
        v3_sub(t + 3, t, e1), v3_sub(t + 6, t, e2);
        v3_cross(d, e2, p);
        const float det = v3_dot(e1, p);
        if (fabsf(det) < 1e-12f)
            continue;
        const float inv = 1.0f / det;
        v3_sub(o, t, s0);
        const float u = v3_dot(s0, p) * inv;
        if (u < 0 || u > 1)
            continue;
        v3_cross(s0, e1, q);
        const float v = v3_dot(d, q) * inv;
        if (v < 0 || u + v > 1)
            continue;
        const float w = v3_dot(e2, q) * inv;
        if (w > 1e-4f && w < best)
            best = w, hit = (int)i;
    }
    if (hit < 0)
        return 0;
    for (int i = 0; i < 3; i++)
        at[i] = o[i] + d[i] * best;
    float n0[3], e1[3], e2[3];
    const float *t = GP.tri + (size_t)hit * 9;
    v3_sub(t + 3, t, e1), v3_sub(t + 6, t, e2), v3_cross(e1, e2, n0);
    float l = sqrtf(v3_dot(n0, n0));
    if (l < 1e-20f)
        return 0;
    for (int i = 0; i < 3; i++)
        n0[i] /= l * (v3_dot(n0, d) > 0 ? -1.0f : 1.0f);
    float sum[3] = {0, 0, 0};
    const float r2 = round * round;
    for (uint32_t i = 0; i < GP.tris; i++) {
        const float *f = GP.tri + (size_t)i * 9;
        float c[3], m[3];
        for (int k = 0; k < 3; k++)
            c[k] = (f[k] + f[3 + k] + f[6 + k]) / 3 - at[k];
        if (v3_dot(c, c) > r2)
            continue;
        v3_sub(f + 3, f, e1), v3_sub(f + 6, f, e2), v3_cross(e1, e2, m);   /* (|m|: twice the area) */
        if (v3_dot(m, d) > 0)
            m[0] = -m[0], m[1] = -m[1], m[2] = -m[2];
        const float ml = sqrtf(v3_dot(m, m));
        if (ml < 1e-20f || v3_dot(m, n0) < PICK_COS * ml)
            continue;
        for (int k = 0; k < 3; k++)
            sum[k] += m[k];
    }
    l = sqrtf(v3_dot(sum, sum));
    for (int i = 0; i < 3; i++)
        n[i] = l > 1e-20f ? sum[i] / l : n0[i];
    return 1;
}
/* the stand's draw: before the machine's own draw (the tap on, when asked) and after it (`mv` its model-view now) */
static int pick_begin(void)
{
    if (!GP.asked || GP.answered)
        return 0;
    if (!gfx_vertex_tap_begin(pick_vertex, 0))
        return 0;
    gfx_vertex_tap_prims(pick_prim);
    GP.tris = 0, GP.op = 0, GP.k = 0;
    return 1;
}
static void pick_end(const float mv[12])
{
    gfx_vertex_tap_stats st;
    gfx_vertex_tap_end(&st);
    /* the ray in the camera's space: through the picture's point (the stand's lens, garage_stand_emblem_frame's
     * picture rule turned round), or the machine's ray by its model-view */
    float o[3] = {0, 0, 0}, d[3];
    if (GP.kind == 1) {
        d[0] = (GP.a[0] / (540.0f * GE.lens[2]) - 1.0f + GE.lens[1]) / GE.lens[0];
        d[1] = (1.0f - GP.a[1] / 540.0f) / (GE.lens[0] * GE.lens[2]);
        d[2] = -1.0f;
    } else
        for (int i = 0; i < 3; i++) {
            o[i] = mv[4 * i] * GP.a[0] + mv[4 * i + 1] * GP.a[1] + mv[4 * i + 2] * GP.a[2] + mv[4 * i + 3];
            d[i] = mv[4 * i] * GP.b[0] + mv[4 * i + 1] * GP.b[1] + mv[4 * i + 2] * GP.b[2];
        }
    const float scale = sqrtf(mv[0] * mv[0] + mv[4] * mv[4] + mv[8] * mv[8]);
    float at[3], n[3];
    GP.hit = pick_meet(o, d, PICK_ROUND * scale, at, n);
    if (GP.hit) {
        /* back into the machine's frame: the inverse of mv's 3 x 3 (a turn and the stand's scale), the normal by its
         * transpose (the inverse's own inverse transposed) */
        const float a = mv[0], b = mv[1], c = mv[2], dd = mv[4], e = mv[5], f = mv[6], g = mv[8], h = mv[9], k = mv[10];
        const float A = e * k - f * h, B = -(dd * k - f * g), C = dd * h - e * g;
        const float det = a * A + b * B + c * C;
        if (fabsf(det) < 1e-12f)
            GP.hit = 0;
        else {
            const float inv[9] = {A / det, -(b * k - c * h) / det, (b * f - c * e) / det,
                                  B / det, (a * k - c * g) / det, -(a * f - c * dd) / det,
                                  C / det, -(a * h - b * g) / det, (a * e - b * dd) / det};
            const float p[3] = {at[0] - mv[3], at[1] - mv[7], at[2] - mv[11]};
            for (int i = 0; i < 3; i++)
                GP.at[i] = inv[3 * i] * p[0] + inv[3 * i + 1] * p[1] + inv[3 * i + 2] * p[2];
            float m[3];
            for (int i = 0; i < 3; i++)
                m[i] = mv[i] * n[0] + mv[4 + i] * n[1] + mv[8 + i] * n[2];
            const float l = sqrtf(v3_dot(m, m));
            for (int i = 0; i < 3; i++)
                GP.n[i] = l > 1e-20f ? m[i] / l : 0;
        }
    }
    GP.answered = 1;
    if (getenv("GARAGE_PICK_LOG"))
        fprintf(stderr, "garage: pick (%s): %u draws, %u vertices (%u not read), %u faces: %s at %.3f %.3f %.3f, normal %.3f %.3f %.3f\n",
                GP.kind == 1 ? "the pointer" : "a ray", st.draws, st.vertices, st.unread, GP.tris, GP.hit ? "hit" : "nothing",
                GP.at[0], GP.at[1], GP.at[2], GP.n[0], GP.n[1], GP.n[2]);
    if (GP.cap > 65536) {                     /* (a large buffer is not kept between picks) */
        free(GP.tri);
        GP.tri = NULL, GP.cap = 0;
    }
    GP.tris = 0;
}
void garage_stand_pick_ask(int kind, const float a[3], const float b[3])
{
    GP.asked = 1, GP.answered = 0, GP.hit = 0, GP.kind = kind;
    memcpy(GP.a, a, 12);
    if (b)
        memcpy(GP.b, b, 12);
}
int garage_stand_pick_take(float at[3], float normal[3])
{
    if (!GP.asked)
        return 0;
    if (!GP.answered)
        return -1;
    GP.asked = 0;
    if (GP.hit)
        memcpy(at, GP.at, 12), memcpy(normal, GP.n, 12);
    return GP.hit;
}
void garage_stand_pick_drop(void) { GP.asked = 0; }

/* ---- the stand's trail (PAINT > TRAIL, owner 2026-11-16: the machine fires its trail in the colour picked, live) ----
 * The race's flames are its burner records (burner.c: fn_1_983CC makes one per nozzle of the machine's file, fn_1_988DC
 * steps it, fn_1_98F28 draws it), and its sparks are effects in the race's pool: all the race's, and they draw the
 * race's random numbers. None of it is used. The stand's flames are drawn here, picture only: the nozzles as the stand's
 * machine's file has them (the entries fn_1_983CC reads: a stock machine's car object, a custom's parts record +0x6E0;
 * each 0x38 bytes, +0x40 its kind, +0x44 its point and +0x50 its way in the machine's frame, +0x5C its size, +0x60 and
 * +0x6C its own idle and boost colours), their sprites laid out as fn_1_98F28 lays out its nozzle flame, glow and trail
 * of blobs (its sizes, steps and fades), with the race's own effect textures (lbl_1_bss_38458's emitters +0x88, +0x70,
 * +0x168, read only) and the game's own sprite draw (fn_1_9E608, the race's: billboards in mtxA's frame), under its
 * blend; our clock and our random numbers. The sparks are ours: blobs thrown from the nozzles while it boosts. A boost
 * every BOOST_EVERY s shows the boost flame. Nothing is written but our sprites (presentation memory) and the
 * drawing's state. The race's own TRAIL stays the race block's (RACE_TRAILS, set when the build is kept). */
extern void fn_1_9E608(int32_t count, void *list);
extern uint32_t fn_800720B0(uint32_t);
extern void fn_80072864(uint32_t);
extern void fn_80072AB0(int32_t, int32_t, int32_t);
extern void fn_80072C24(int32_t, int32_t, int32_t, int32_t, int32_t);
extern void fn_80072CC4(int32_t, int32_t, int32_t, int32_t, int32_t);
extern void fn_80072D64(int32_t, int32_t, int32_t, int32_t, uint8_t, int32_t);
extern void fn_80072E20(int32_t, int32_t, int32_t, int32_t, uint8_t, int32_t);
extern float fn_800728A8(int32_t, int32_t, int32_t, int32_t);
extern void fn_800734A8(uint32_t, int32_t, int32_t, int32_t);
extern void fn_800735C8(int32_t, int32_t);
extern void fn_80073620(int32_t, int32_t);
extern void fn_80073678(uint32_t);
extern void fn_80073778(void *, int32_t);
extern void fn_80073898(uint32_t);
extern void fn_80073C6C(int32_t);
extern void fn_800745A4(uint32_t, int32_t, int32_t, uint32_t, uint32_t, uint32_t);
extern void fn_80074660(uint32_t);
extern void fn_80074788(uint32_t);
extern void fn_80074918(uint8_t, int32_t, uint8_t);
#define FX_RES SIM_BSS(0x38458)           /* lbl_1_bss_38458: the effects' resources, +8 the emitters' table */
#define FX_FLAME 0x88u                    /* the nozzle's flame (fn_1_98F28's first sprite) */
#define FX_GLOW 0x70u                     /* the nozzle's glow */
#define FX_BLOB 0x168u                    /* the trail's blobs */
#define FX_EMIT_POS 0x8u
#define FX_EMIT_TEX 0x24u
#define BURNER_SCALE SIM_RODATA(0x4100)   /* fn_1_983CC: a nozzle's size is its file's +0x5C over this */
#define BURNER_ENTRY 0x38u
#define BURNER_MAX 8
#define SPRITE 0x18u                      /* fn_1_9E608's sprite: point, size, turn (s16), flags (u16), RGBA */
#define SPRITES 96
#define SPARKS 40
#define BOOST_EVERY 2.6                   /* s between the stand's boosts */
#define BOOST_FRAMES 60.0f                /* the game's boost count (fn_1_988DC: 0x3C for a boost) */
#define BOOST_TOP 6.0f                    /* the flame's speed at most (fn_1_988DC: 10) */
static struct {
    int want;
    uint32_t rgb;                         /* RRGGBB00, 0 the machine's own colours */
    float level;                          /* eased in and out */
    uint32_t buf;                         /* SPRITES sprites, then a matrix */
    double t, boost_at;
    float speed, boost;                   /* fn_1_988DC's +0x74 and +0x4A8 as the stand's boost has them */
    float col[BURNER_MAX][3];             /* each nozzle's colour (0..255), toward its boost colour while it boosts */
    uint32_t rng;
    struct { float p[3], v[3], age, life; } spark[SPARKS];
    float spawn;
    int logged;
} FL;

static void stand_trail_init(void) { FL.buf = pres_take(SPRITES * SPRITE + 0x40, 32); }
void garage_stand_trail(int on, uint32_t rgb)
{
    FL.want = on != 0;
    if (on)
        FL.rgb = garage_trail(rgb);
}
static float fl_rand(void)                /* 0..1, our own (xorshift32) */
{
    uint32_t x = FL.rng ? FL.rng : 0x9E3779B9u;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    FL.rng = x;
    return (float)(x >> 8) / 16777216.0f;
}
static uint8_t fl_u8(float v) { return (uint8_t)(v <= 0 ? 0 : v >= 255 ? 255 : v); }
static void fl_sprite(int i, const float p[3], float size, int16_t rot, const float c[3])
{
    const uint32_t s = FL.buf + (uint32_t)i * SPRITE;
    put_v3(s, p[0], p[1], p[2]);
    sim_sf(s + 0xC, size);
    sim_s16(s + 0x10, (uint16_t)rot);
    sim_s16(s + 0x12, 0);
    sim_s32(s + 0x14, (uint32_t)fl_u8(c[0]) << 24 | (uint32_t)fl_u8(c[1]) << 16 | (uint32_t)fl_u8(c[2]) << 8 | 0xFFu);
}
static int fl_addr(uint32_t a) { return a >= 0x80000000u && a < 0x84000000u; }
/* an emitter's texture (0 none) and its point */
static uint32_t fl_emitter(uint32_t table, uint32_t at, float pos[3])
{
    const uint32_t e = sim_g32(table + at);
    if (!fl_addr(e) || !fl_addr(sim_g32(e + FX_EMIT_TEX)))
        return 0;
    for (int i = 0; i < 3; i++)
        pos[i] = sim_gf(e + FX_EMIT_POS + 4u * (uint32_t)i);
    return sim_g32(e + FX_EMIT_TEX);
}
static void fl_batch(uint32_t tex, int n)
{
    if (n <= 0 || !tex)
        return;
    gfx_mem_written(FL.buf, (uint32_t)n * SPRITE);
    fn_80073778(sim_host(tex), 0);
    fn_1_9E608(n, sim_host(FL.buf));
}
/* the stand's clock: the boost, the speed and the colours stepped as fn_1_988DC steps them (a frame = 1/60 s) */
static void fl_step(double now, int nozzles, const uint32_t *entries)
{
    double dt = now - FL.t;
    dt = FL.t <= 0 || dt < 0 ? 0 : dt > 0.1 ? 0.1 : dt;
    FL.t = now;
    FL.level += ((float)FL.want - FL.level) * (float)(1.0 - exp(-dt / 0.12));
    if (FL.want && FL.level < 0.02f)
        FL.boost_at = now + 0.5;          /* (the first boost soon after the tab opens) */
    if (FL.want && now >= FL.boost_at)
        FL.boost = BOOST_FRAMES, FL.boost_at = now + BOOST_EVERY;
    const float frames = (float)(dt * 60.0);
    FL.boost = FL.boost > frames ? FL.boost - frames : 0;
    const float ratio = FL.boost * FL.boost / 900.0f;
    float want = 2.6f * (1.0f + (FL.boost > 0 ? 0.8f * ratio : 0));
    want = want > BOOST_TOP ? BOOST_TOP : want;   /* (the game's top is 10: on a still stand its plume filled the room) */
    FL.speed += (want - FL.speed) * (1.0f - powf(0.85f, frames));
    for (int i = 0; i < nozzles; i++) {
        const uint32_t e = entries[i];
        float to[3];
        for (int k = 0; k < 3; k++)
            to[k] = FL.rgb ? (float)(FL.rgb >> (24 - 8 * k) & 0xFFu)
                           : sim_gf(e + (FL.boost > 0 ? 0x6Cu : 0x60u) + 4u * (uint32_t)k);
        static const float rate[3] = {0.1f, 0.11f, 0.12f};
        for (int k = 0; k < 3; k++)
            FL.col[i][k] += (to[k] - FL.col[i][k]) * (FL.rgb ? 1.0f : 1.0f - powf(1.0f - rate[k], frames));
    }
    /* the sparks: thrown while it boosts, slowed, gone in their life */
    const float drag = expf(-(float)dt * 3.0f);
    for (int i = 0; i < SPARKS; i++)
        if (FL.spark[i].life > 0) {
            FL.spark[i].age += (float)dt;
            if (FL.spark[i].age >= FL.spark[i].life)
                FL.spark[i].life = 0;
            for (int k = 0; k < 3; k++)
                FL.spark[i].p[k] += FL.spark[i].v[k] * (float)dt, FL.spark[i].v[k] *= drag;
        }
    FL.spawn += FL.boost > 0 && FL.want ? (float)dt * 70.0f : 0;
    for (int i = 0; i < SPARKS && FL.spawn >= 1 && nozzles > 0; i++)
        if (FL.spark[i].life <= 0) {
            const uint32_t e = entries[(int)(fl_rand() * (float)nozzles) % nozzles];
            float d[3], l = 0;
            for (int k = 0; k < 3; k++)
                FL.spark[i].p[k] = sim_gf(e + 0x44u + 4u * (uint32_t)k), d[k] = sim_gf(e + 0x50u + 4u * (uint32_t)k), l += d[k] * d[k];
            l = l > 1e-8f ? 1.0f / sqrtf(l) : 0;
            const float sp = 3.0f + 3.0f * fl_rand();
            for (int k = 0; k < 3; k++)
                FL.spark[i].v[k] = d[k] * l * sp + (fl_rand() - 0.5f) * 2.4f;
            FL.spark[i].age = 0, FL.spark[i].life = 0.22f + 0.25f * fl_rand();
            FL.spawn -= 1;
        }
    if (FL.spawn > 1)
        FL.spawn = 1;
}
/* in garage_draw after the machine: mtxB the room's view; `at` the stand's place (guest), the machine's turn and scale */
static void stand_trail_draw(uint32_t at, int32_t turn, float scale)
{
    if (!FL.buf)
        return;
    uint32_t base = 0;
    if (G.shown && G.on.custom && G.parts_loaded)
        base = G.parts + 0x6E0u;
    else if (G.shown && !G.on.custom && G.car_loaded)
        base = G.car;
    uint32_t entries[BURNER_MAX];
    int n = base ? (int)(int8_t)sim_g8(base + 3) : 0;
    n = n < 0 ? 0 : n > BURNER_MAX ? BURNER_MAX : n;
    for (int i = 0; i < n; i++)
        entries[i] = base + (uint32_t)i * BURNER_ENTRY;
    fl_step(wall_ms() / 1000.0, n, entries);
    const uint32_t res = sim_g32(FX_RES);
    const uint32_t table = fl_addr(res) ? sim_g32(res + 8) : 0;
    if (!FL.logged && FL.want) {
        FL.logged = 1;
        fprintf(stderr, "garage: the stand's trail: %d nozzles", n);
        for (int i = 0; i < n; i++)
            fprintf(stderr, "%s kind %d at (%.2f %.2f %.2f) way (%.2f %.2f %.2f) size %.3f", i ? ";" : ":",
                    (int)(int8_t)sim_g8(entries[i] + 0x40), sim_gf(entries[i] + 0x44), sim_gf(entries[i] + 0x48),
                    sim_gf(entries[i] + 0x4C), sim_gf(entries[i] + 0x50), sim_gf(entries[i] + 0x54),
                    sim_gf(entries[i] + 0x58), sim_gf(entries[i] + 0x5C) / sim_gf(BURNER_SCALE));
        fprintf(stderr, "; the effects' emitters %s\n", fl_addr(table) ? "found" : "not found (no trail drawn)");
    }
    if (FL.level < 0.004f || !n || !fl_addr(table))
        return;
    float fpos[3], gpos[3], bpos[3];
    const uint32_t ftex = fl_emitter(table, FX_FLAME, fpos), gtex = fl_emitter(table, FX_GLOW, gpos),
                   btex = fl_emitter(table, FX_BLOB, bpos);
    /* the machine's frame in mtxA (as its draw had it), kept to turn the nozzles' ways into the view */
    const uint32_t mtx = FL.buf + SPRITES * SPRITE;
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006E0A4((float *)sim_host(at));
    ppc_mtx_mathutil_mtxA_rotate_y(turn);
    ppc_mtx_lbl_8006E14C(scale);
    ppc_mtx_lbl_8006DB74((float *)sim_host(mtx));
    float mv[12];
    for (int i = 0; i < 12; i++)
        mv[i] = sim_gf(mtx + 4u * (uint32_t)i);
    /* fn_1_98F28's drawing state: its blend (additive), its stages, no depth writes */
    fn_80074788(0);
    fn_80072864(0);
    fn_800745A4(0, 1, 4, 60, 0, 125);
    fn_800734A8(0, 0, 0, 255);
    fn_80072AB0(0, 0, 0);
    fn_800735C8(0, 12);
    fn_80073620(0, 28);
    fn_80073C6C(0);
    fn_80072C24(0, 15, 14, 12, 15);
    fn_80072D64(0, 0, 0, 0, 1, 0);
    fn_80072CC4(0, 7, 6, 4, 7);
    fn_80072E20(0, 0, 0, 0, 1, 0);
    fn_80073678(1);
    fn_80074660(1);
    fn_80073898(0);
    fn_80073C6C(0);
    fn_80074918(1, 3, 0);
    fn_800720B0(0);
    fn_800728A8(1, 4, 1, 0);
    const float speed = FL.speed, bright = FL.level;
    int nf = 0, ng = 0;
    for (int i = 0; i < n; i++) {
        const uint32_t e = entries[i];
        float lp[3], ld[3], l = 0;
        for (int k = 0; k < 3; k++)
            lp[k] = sim_gf(e + 0x44u + 4u * (uint32_t)k), ld[k] = sim_gf(e + 0x50u + 4u * (uint32_t)k), l += ld[k] * ld[k];
        l = l > 1e-8f ? 1.0f / sqrtf(l) : 0;
        for (int k = 0; k < 3; k++)
            ld[k] *= l;
        float size = sim_gf(e + 0x5C) / sim_gf(BURNER_SCALE);
        if (speed > 1.0f)
            size *= 1.0f + (speed - 1.0f) / 40.0f;
        if (FL.boost > 0)
            size *= 1.0f + FL.boost * FL.boost / 900.0f / 5.0f;
        float fz = mv[8] * ld[0] + mv[9] * ld[1] + mv[10] * ld[2];   /* (the way's toward the camera, the view's z) */
        fz /= scale > 1e-6f ? scale : 1;
        float c[3], p[3];
        /* the flame (its turn the game's random one each frame) and the glow, in the flame's and the glow's batch */
        if (speed > 1.0f && ftex && nf < 16) {
            const float t = speed - 1.0f < 1.0f ? speed - 1.0f : 1.0f, sz = size * (0.8f + 1.6000001f / speed);
            for (int k = 0; k < 3; k++)
                c[k] = bright * FL.col[i][k] * t, p[k] = lp[k] + fpos[k];
            fl_sprite(nf++, p, 0.70710677f * sz * scale, (int16_t)(fl_rand() * 65536.0f - 32768.0f), c);
        }
        if ((1.0f + fz) * speed > 0.0f && gtex && ng < 16) {
            const float t = (speed < 1.0f ? speed : 1.0f) * 0.5f * (1.0f + fz), sz = 1.7f * size;
            for (int k = 0; k < 3; k++)
                c[k] = bright * FL.col[i][k] * t, p[k] = lp[k] + gpos[k];
            fl_sprite(16 + ng++, p, 0.70710677f * sz * scale, 0, c);
        }
    }
    fl_batch(ftex, nf);
    if (ng) {
        /* (the glows from sprite 16: moved down to the buffer's start) */
        memmove(sim_host(FL.buf), sim_host(FL.buf + 16 * SPRITE), (size_t)ng * SPRITE);
        fl_batch(gtex, ng);
    }
    /* the trail of blobs from each nozzle along its way, and the sparks: one batch */
    int nb = 0;
    for (int i = 0; i < n && btex; i++) {
        const uint32_t e = entries[i];
        float pos[3], ld[3], l = 0;
        for (int k = 0; k < 3; k++)
            pos[k] = sim_gf(e + 0x44u + 4u * (uint32_t)k), ld[k] = sim_gf(e + 0x50u + 4u * (uint32_t)k), l += ld[k] * ld[k];
        l = l > 1e-8f ? 1.0f / sqrtf(l) : 0;
        float size = sim_gf(e + 0x5C) / sim_gf(BURNER_SCALE);
        if (FL.boost > 0)
            size *= 1.0f + FL.boost * FL.boost / 900.0f / 5.0f;
        float rem = speed, sz = 0.11313709f * (1.0f + 0.9f * speed) * size;
        int16_t ang = (int16_t)(fl_rand() * 65536.0f - 32768.0f);
        while (rem > 0.0f && nb < SPRITES - SPARKS) {
            float c[3], p[3];
            const float g = rem < 4.0f ? rem / 4.0f : 1.0f;
            for (int k = 0; k < 3; k++)
                c[k] = bright * FL.col[i][k] * g, p[k] = pos[k] + 0.2f * (fl_rand() - 0.5f);
            fl_sprite(nb++, p, 0.70710677f * sz * scale, ang, c);
            rem -= 0.5f;
            for (int k = 0; k < 3; k++)
                pos[k] += 0.4f * ld[k] * l * sz;
            ang = (int16_t)(ang + 0x2345);
            sz *= 0.95f;
        }
    }
    for (int i = 0; i < SPARKS && btex && nb < SPRITES; i++)
        if (FL.spark[i].life > 0) {
            const float f = 1.0f - FL.spark[i].age / FL.spark[i].life;
            const int nz = n > 0 ? i % n : 0;
            float c[3];
            for (int k = 0; k < 3; k++)
                c[k] = bright * (FL.col[nz][k] * 0.8f + 60.0f) * f;
            fl_sprite(nb++, FL.spark[i].p, (0.05f + 0.06f * f) * scale, (int16_t)(i * 0x2345), c);
        }
    fl_batch(btex, nb);
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(mtx));    /* (mtxA the machine's again) */
}

/* The Garage's frames (menu.h MENU_MARK; menu_host_at's kinds 1 to 3: the room, its stand, the machine on the stand).
 * A draw is in a frame only after the call here that loads that frame's camera or turn into the game's matrices, and
 * the same call tells the frame's mark: what a draw is drawn with and what high refresh's pictures between move it by
 * are said in one place and cannot differ. Before the room's camera is loaded the scene is in no frame, fixed to the
 * view (menu_gx_scene_begin starts every scene so). (Until 2026-11-16 the room's mark was told at the scene's start,
 * apart from its camera: the backdrop, which the game's fn_1_133E04 draws with cameras of its own, the same in every
 * true picture while the menu's camera sweeps, went out as the room's; the pictures between moved it with the menu's
 * camera and each true picture put it back: the Garage's background doubled on the way in and on the way out. Aurora's
 * redraw check, redraw.cpp check_next, now counts any such draw: gfx/README.md "The pictures between checked".) */
/* the backdrop's (the game's fn_1_133E04, played by the room's clock a field a true picture): its two planes stand
 * under its first camera; its three bands scroll toward the eye under its second by the frame counter, band i's piece n
 * at z = (n - 5) * spacing - spacing * (clock % wrap) / period. The function says where each part begins (app-sites.tsv's
 * host_band rows, sim_rules_picture.c sim_rule_host_band) and each part takes its own frame here: 0 the planes, no
 * frame; 1 the rings, MENU_MARK(7); 2 the side frames and the last band, which scroll alike, MENU_MARK(8)
 * (menu_host_at's kinds 6 and 7: garage_backdrop_host). (Until native/btwscroll the whole backdrop went out as moving
 * by itself, no correction told: at 240 its bands stepped at the true pictures' rate.) */
static const struct {
    double spacing, period;
    uint32_t wrap;
} BANDS[2] = {
    {4.0, 160.0 / 3.0, 53},   /* the rings: 4 * (clock % 53) / 53.3333, 0.075 a field (0.1 over its wrap: the game's own) */
    {3.2, 64.0, 64},          /* the side frames: 3.2 * (clock % 64) / 64, 0.05 a field; the last band 8 * (clock % 160)
                                 / 160 moves as far each field, and a wrap of either is the same pattern again */
};
static void backdrop_band(uint32_t band) { gfx_draw_mark((3u << 8) | (band == 1 ? 7u : band == 2 ? 8u : 0u)); }
/* band k's pieces' move along the view's z from the room's clock `drawn` to `next`: the game's own law at both, less
 * the whole spacings a wrap brings (the pattern is the same a spacing on) */
static double band_move(int k, uint32_t drawn, uint32_t next)
{
    const double d = BANDS[k].spacing * ((double)(drawn % BANDS[k].wrap) - (double)(next % BANDS[k].wrap)) / BANDS[k].period;
    return d - BANDS[k].spacing * nearbyint(d / BANDS[k].spacing);
}
void garage_backdrop_host(double share, float host[2][16])
{
    static double test = -1;   /* GARAGE_BAND_X=N (a test): the pictures between scrolled N times as far (seen by the check) */
    if (test < 0)
        test = getenv("GARAGE_BAND_X") ? atof(getenv("GARAGE_BAND_X")) : 1;
    /* the fields the room's clock steps at the coming true picture: garage_draw's own count, known now (the game's
     * frame counter moves at a frame's end, the pictures are asked at the next one's start) */
    const uint32_t stepped = sim_g32(FRAME_COUNT) - G.clock_seen, next = G.band_clock + (stepped <= 4 ? stepped : 1);
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < 16; i++)
            host[k][i] = i % 5 == 0 ? 1.0f : 0.0f;
        if (!G.band_ok)
            continue;
        /* V T(0, 0, move) V^-1: the move along the view's third column, in the picture's own space */
        const double move = band_move(k, G.band_clock, next) * share * test;
        for (int r = 0; r < 3; r++)
            host[k][4 * r + 3] = (float)(move * G.band_view[4 * r + 2]);
    }
}
/* the room's: the menu's camera in it (eye and look, the game's units; `s` the scratch block) */
static void frame_room(uint32_t s, const float eye[3], const float look[3])
{
    put_v3(s + 0x80, eye[0], eye[1], eye[2]);
    put_v3(s + 0x90, look[0], look[1], look[2]);
    fn_8006F038(sim_host(s + 0x80), sim_host(s + 0x90), 0);
    ppc_mtx_lbl_8006DCDC();
    gfx_draw_mark((3u << 8) | 2u);                  /* MENU_MARK(2): the room, in the menu camera's frame (kind 1) */
}
/* a turning thing's on the turntable's place (s + 0xA0), turned `turn`: the stand's (mark 3) or the machine's (4) */
static void frame_turning(uint32_t s, int32_t turn, uint32_t mark)
{
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xA0));
    ppc_mtx_mathutil_mtxA_rotate_y(turn);
    gfx_draw_mark((3u << 8) | mark);
}

/* GARAGE_HALO_LOG=1 (a test): each picture of the room, the projection the sorted list's translucent parts (the stand's
 * blue ring, its glass) are about to be drawn with against the room's own (s + 0x100), and whether the stand's emblem
 * projectors were made in this picture (a change of the stand's machine) */
static void halo_log(uint32_t s)
{
    static int on = -1;
    if (on < 0)
        on = getenv("GARAGE_HALO_LOG") != NULL;
    if (!on)
        return;
    gfx_counts gc;
    gfx_get_counts(&gc);
    GXGetProjectionv((float *)sim_host(s + 0x340));
    int same = 1;
    for (uint32_t i = 0; i < 7; i++)
        same &= sim_g32(s + 0x340 + 4u * i) == sim_g32(s + 0x100 + 4u * i);
    fprintf(stderr, "halo: copy %llu: the ring drawn under the %s projection%s (room %.3f %.3f, now %.3f %.3f)\n",
            (unsigned long long)gc.xfb_copies + 1, same ? "room's" : "WRONG", GE.made_at == GE.frames ? ", the emblem projectors made" : "",
            sim_gf(s + 0x100 + 4), sim_gf(s + 0x100 + 24), sim_gf(s + 0x340 + 4), sim_gf(s + 0x340 + 24));
}

/* (render1-vk135) THE ONE MACHINE CHANGE's stand machine (app_sceneload.h app_machine_change_place): its centre in the room's
 * view (mtxA's place: the machine's model-view, turned and scaled) and its units (mtxA's scale), told each picture it is drawn */
__attribute__((weak)) void app_machine_change_place(uint32_t mark, const float at[3], float unit);
static void machine_place(uint32_t s)
{
    if (!app_machine_change_place)
        return;
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x3C0));   /* (mtxA; the pick's place, which reads it again after the draw) */
    float m[12];
    for (int i = 0; i < 12; i++)
        m[i] = sim_gf(s + 0x3C0 + 4u * (uint32_t)i);
    const float at[3] = {m[3], m[7], m[11]};
    app_machine_change_place((3u << 8) | 4u, at, sqrtf(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]));
}

int garage_draw(const float eye_b[3], const float look_b[3], float tan_half_hfov, float aspect, float shift, float amount,
                float spin, float scale)
{
    if (!G.ready || amount <= 0.0f)
        return 0;
    if (amount > 1.0f)
        amount = 1.0f;
    if (!G.shown || (!inst_on() && sim_g32(CAR_COMMON) != G.common))
        show();                                     /* the stand after a course switch's loader */
    G.stand_parts = 0;
    stand_emblems_make();
    menu_gx_scene_begin(GARAGE_ROOM, 1.0f - amount);   /* (opaque, amount 1: a full cover, the race not drawn) */
    const uint32_t s = G.scratch;
    /* the game's matrices put aside (mtxA, mtxB), as they were after the race's drawing */
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x200));
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x240));
    /* the backdrop: the game's own (fn_1_133E04, what customize.rel's garage task fn_3_29C94 draws first, through
     * fn_1_133DBC), its bands from init/sel in slot 1 of the menus' sets while it draws (the race has its own there);
     * its 2D frame parts (its first argument) left out: they go to the game's 2D list, the race's */
    const uint32_t race_frame = sim_g32(FRAME_COUNT), stepped = race_frame - G.clock_seen;
    G.clock_seen = race_frame;
    G.clock += stepped <= 4 ? stepped : 1;          /* (pictures between two steps: 0) */
    if (G.sel_gma) {
        /* its bands move with the frame counter: the room's clock in it while it draws */
        const uint32_t gma = sim_g32(MENU_SETS + 4), tpl = sim_g32(MENU_SETS + 0x38 + 4);
        sim_s32(MENU_SETS + 4, G.sel_gma), sim_s32(MENU_SETS + 0x38 + 4, G.sel_tpl);
        sim_s32(FRAME_COUNT, G.clock);
        sim_rule_host_band_hook(backdrop_band);     /* its parts' frames, told as it draws them */
        fn_1_133E04(0, 0);
        sim_rule_host_band_hook(NULL);
        backdrop_band(0);                           /* (the room's frame comes with its camera, frame_room below) */
        sim_s32(FRAME_COUNT, race_frame);
        /* its bands' view for the pictures between: the second camera's, still the game's mtxB */
        ppc_mtx_lbl_8006DCA4();
        ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x280));
        for (int i = 0; i < 12; i++)
            G.band_view[i] = sim_gf(s + 0x280 + 4u * (uint32_t)i);
        G.band_clock = G.clock, G.band_ok = 1;
        sim_s32(MENU_SETS + 4, gma), sim_s32(MENU_SETS + 0x38 + 4, tpl);
        gfx_mem_written(MENU_SETS + 4, 4), gfx_mem_written(MENU_SETS + 0x38 + 4, 4);
    }
    /* the projection: the menu camera's lens and shift, the game's units */
    const float n = GARAGE_NEAR, f = GARAGE_FAR, sx = 1.0f / tan_half_hfov;
    const float pv[7] = {0, sx, 2.0f * shift, sx * aspect, 0, -n / (f - n), -(f * n) / (f - n)};
    for (int i = 0; i < 7; i++)
        sim_sf(s + 0x100 + 4u * (uint32_t)i, pv[i]);
    gfx_mem_written(s + 0x100, 28);
    GXSetProjectionv((float *)sim_host(s + 0x100));
    GE.lens[0] = sx, GE.lens[1] = 2.0f * shift, GE.lens[2] = aspect;
    /* the camera: the menu's, in the room (the stand's machine where the racing one is in the menu's frame) */
    const float at[3] = {0.0f, -0.5f, 0.0f};
    float eye[3], look[3];
    room_point(eye_b, at, scale, eye);
    room_point(look_b, at, scale, look);
    frame_room(s, eye, look);
    /* the light: the garage's (its direction x 0.7, turned 45 degrees) */
    memcpy(sim_host(s + 0x140), G.light_ok ? G.light : (const uint8_t *)sim_host(LIGHT_RECORD), 0x34);
    const float lx = sim_gf(LIGHT_RECORD + 0xC) * 0.7f, ly = sim_gf(LIGHT_RECORD + 0x10) * 0.7f;
    sim_sf(s + 0x140 + 0xC, lx - ly), sim_sf(s + 0x140 + 0x10, lx + ly);
    gfx_mem_written(s + 0x140, 0x34);
    fn_1_F7870(s + 0x140);
    const uint32_t frame = G.clock;
    const int32_t turn = (int32_t)(DEG2S * spin);
    /* the stand, turning against the machine as the game's does */
    put_v3(s + 0xA0, at[0], at[1], at[2]);
    frame_turning(s, -turn, 3u);                    /* MENU_MARK(3): the stand, turning (menu_host_at kind 2) */
    draw_pulsing_model(G.base_model, frame);
    /* models loaded in another race, or in this one before its reset: refused and forgotten (never freed here: their
     * slots are another table's), the stand loaded again at the next frame */
    if (G.shown && G.on.custom && G.parts_loaded && !INST_SEE(G.parts_own, "the stand's parts record"))
        G.parts_loaded = 0, G.shown = 0;
    if (G.shown && !G.on.custom && G.car_loaded && !INST_SEE(G.car_own, "the stand's car object"))
        G.car_loaded = 0, G.shown = 0;
    /* the machine on it, at the racing machine's scale */
    if (G.shown) {
        /* MENU_MARK(4): the machine on it, turning the other way (kind 3) */
        frame_turning(s, (int32_t)(DEG2S * fmodf(spin, 360.0f)), 4u);
        ppc_mtx_lbl_8006E14C(scale);
        machine_place(s);                       /* (its centre for THE ONE MACHINE CHANGE: render1-vk135) */
        const int picking = pick_begin();       /* ("from this face": the machine's faces told, when asked) */
        if (G.on.custom && G.parts_loaded) {
            const uint32_t paint = sim_g32(PAINT_RECORD);
            fn_1_151BDC(G.record);
            const uint32_t pt = parts_open_begin(spin, scale);
            /* (the body's model-view kept: fn_1_14E2DC leaves mtxA at the booster's point, and the emblems, the
             * square and the face pick below read mtxA as the machine's. Left there, a custom's emblems stood in the
             * air behind its tail, the body under them bare: the player's report, emb-1 2026-12-01) */
            ppc_mtx_lbl_8006DAEC();
            fn_1_14E2DC(sim_host(G.parts), PARTS_LEVEL, 1.0f);
            ppc_mtx_lbl_8006DB30();
            parts_open_end(pt);
            G.stand_parts = 1;
            sim_s32(PAINT_RECORD, paint);           /* the race's own again */
            gfx_mem_written(PAINT_RECORD, 4);
        } else if (!G.on.custom && G.car_loaded) {
            fn_1_870BC(sim_host(G.car), 1, (int32_t)G.car, 0, 4, 1.0f);   /* colour 0's: the copy carries the colour (show) */
        }
        if (picking) {
            float mv[12];
            ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x3C0));   /* mtxA: the machine's (as stand_emblems_draw) */
            for (int i = 0; i < 12; i++)
                mv[i] = sim_gf(s + 0x3C0 + 4u * (uint32_t)i);
            pick_end(mv);
        }
        stand_emblems_draw();
        gfx_draw_mark((3u << 8) | 4u);              /* (the trail turns with the machine) */
        stand_trail_draw(s + 0xA0, (int32_t)(DEG2S * fmodf(spin, 360.0f)), scale);
    }
    /* the translucent parts (the stand's glass, the cockpit's) were sorted into the game's list: drawn now, as the
     * game's viewport does after its scene (car.c's viewport draw calls fn_1_545B8 after the callback); the stand's
     * and the machine's together in one sorted list: taken as the room's (the turn between two pictures is under 0.3
     * degrees at the turntable's 24 a second) */
    gfx_draw_mark((3u << 8) | 2u);
    halo_log(s);
    fn_1_545B8();
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x240));
    ppc_mtx_lbl_8006DCDC();
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x200));
    menu_gx_scene_end(1.0f - amount);
    return 1;
}

/* A build's thumbnail (CHOOSE's grids): the build loaded into objects of its own (a car object, a garage record and
 * a parts record beside the stand's, which stay as they are), drawn alone (no room, no stand, nothing behind it: alpha
 * 0 there) from one three-quarter view at one scale for every machine (their sizes compare) in a tile of the EFB's
 * top-left corner (THUMB_PX square, EFB pixels), kept as an image (menu_gx_tile_keep), the tile's picture laid back.
 * Asked for by garage_thumb_ask, made by garage_thumbs_make over two pictures (drawn, then drawn again and kept: the
 * parts' paint callback patches their colours as they draw, which the renderer has from the next picture on), taken by
 * garage_thumb_take; the models are freed at the next ask, and only once Aurora has decoded past the frames that drew
 * them (T.drawn, gfx_fence: a frame count was no fence when Aurora fell behind; the ask waits for it).
 * A part's (PARTS' grids, garage_thumb_ask_part) is the same with the part alone in the parts record (its slot, the
 * others none), its kind's view and scale (PART_VIEW), centred on its model's bounding sphere, GARAGE_PART_W x _H. */
#define THUMB_BG 0x00000000u
#define THUMB_PX 128
#define THUMB_SPIN -60.0f
/* each kind's view: the turntable's turn (degrees; the machines' is THUMB_SPIN; the boosters' from behind), the eye's
 * height over the machines' (a factor), and the bounding sphere's radius (game units) that fills the picture's height
 * (chosen by looking at all 75: bodies' spheres are 1.7-3.3, cockpits' 0.8-2.3) */
static const float PART_VIEW[3][3] = {{-60.0f, 1.0f, 1.7f}, {-60.0f, 1.4f, 0.85f}, {120.0f, 1.0f, 1.1f}};
static garage_build s_thumb_b;
static int s_thumb_want, s_thumb_got = -1, s_thumb_into, s_thumb_part = -1;
static int s_thumb_raced;   /* a stock machine's as it races (garage_thumb_ask_raced): its race set, not the select's */
static struct {
    uint32_t car, record, parts, common;
    int car_loaded, parts_loaded, parts_id[3];
    inst_ref car_own, parts_own;
    uint64_t drawn;                       /* the fence (gfx.h gfx_fence) after the models' last draw */
} T;
/* the stand's objects and the thumbnail's swapped (load_custom and free_parts work on G's) */
static void thumb_swap(void)
{
    uint32_t u;
    int i;
    u = G.car, G.car = T.car, T.car = u;
    u = G.record, G.record = T.record, T.record = u;
    u = G.parts, G.parts = T.parts, T.parts = u;
    i = G.car_loaded, G.car_loaded = T.car_loaded, T.car_loaded = i;
    i = G.parts_loaded, G.parts_loaded = T.parts_loaded, T.parts_loaded = i;
    for (int k = 0; k < 3; k++)
        i = G.parts_id[k], G.parts_id[k] = T.parts_id[k], T.parts_id[k] = i;
    inst_ref r;
    r = G.car_own, G.car_own = T.car_own, T.car_own = r;
    r = G.parts_own, G.parts_own = T.parts_own, T.parts_own = r;
}
static void thumb_free(void)
{
    thumb_swap();
    free_parts();
    if (G.car_loaded && !INST_OK(G.car_own, "a thumbnail's car object"))
        G.car_loaded = 0;
    if (G.car_loaded) {
        pres_enter();
        fn_1_7F658(sim_host(G.car));
        const int32_t arc = (int32_t)sim_g32(G.car + CAR_ARCHIVE);
        if (arc != -1)
            fn_1_12A734(arc);
        pres_leave();
        G.car_loaded = 0;
    }
    thumb_swap();
}
/* before a race from the menu (Solo, a lobby's): the stand's and the thumbnail's models given back while the game's
 * archive table still holds them. The race starts from the boot's state (app_fresh.c: main.rel's .bss, the archive
 * table lbl_1_bss_897AC with it), so a model loaded before it could never be freed after it: the next stand change
 * after the race freed a slot the table no longer held (OSPanic "ArchiveFreeARC: Current work is already freed", the
 * demo's set-up after a Solo race raced with a machine other than the demo's). The stand loads again when shown. */
void garage_drop(void)
{
    if (!G.ready || inst_on())
        return;                           /* (the Garage's instance's models: no race's table holds them) */
    free_car();
    free_parts();
    stand_sets_drop();
    grid_drop();
    if (T.record)
        thumb_free();
    G.shown = 0;
    fprintf(stderr, "garage: the stand's models given back before the race (presentation heap %u KiB free)\n",
            pres_free_bytes() >> 10);
}

/* A course switch behind the menu runs the next race in an arena of its own and frees the old one whole at the cut
 * (app_races.c): presentation memory is copied across, but the game's tables the stand's loads wrote into (the archive
 * table lbl_1_bss_897AC, the race's car objects) are the old race's. A model kept over the cut was freed later in the
 * new race's table, which never held it: OSPanic "ArchiveFreeARC: Current work is already freed" (the owner's crash,
 * 2026-11-15: the Shop's preview after a course change behind the Garage). So everything is given back here, in the
 * old race, as before a race from the menu (garage_drop) and at the race's teardown (menu_garage_cars_end); the
 * stand loads again at its next draw, in the new race. */
void garage_races_leaving(void)
{
    if (!G.ready)
        return;
    G.look = 2;                           /* the new race is set up (it waits at its gate): its seat's look when it runs */
    G.cut = 1, G.painted = 0;
    if (inst_on()) {
        /* the Garage's models are its own: only the live swap's loan ends, in the old race (its pilot, in its lease);
         * the race's car objects and the rest of its lease go with it */
        const uint32_t objs = sim_g32(CAR_OBJECTS);
        if (W.on && INST_OK(W.own, "the live swap's car object") && objs && objs == W.objects) {
            menu_emblems_seat_off(GARAGE_SEAT, 2);   /* (in the race's lease: they go with it, never with the loan) */
            loan_end(objs + GARAGE_SEAT * CAR_SIZE, 1);
        }
        W.on = 0;
        fprintf(stderr, "garage: a course switch's cut: the live swap's loan ends with the old race\n");
        return;
    }
    garage_drop();
    menu_garage_cars_end();               /* the live swap's model, the set-up's car object put back (W.on off) */
    G.look = 2;
    fprintf(stderr, "garage: a course switch's cut: the Garage's models given back in the old race\n");
}

/* the part's custom build: the first parts with this one in its kind's place, each in its own colours */
static void part_build(int part, garage_build *b)
{
    memset(b, 0, sizeof *b);
    b->custom = 1, b->part[0] = 0, b->part[1] = 25, b->part[2] = 50, b->part[part / 25] = part;
    b->setting = GARAGE_SETTING_DEFAULT;
}
/* the thumbnail's build (b) or part (part >= 0) into its objects: 1, or 0 not now */
struct thumb_req {
    const garage_build *b;
    int part;
};
static void thumb_load_in(void *arg);
static void thumb_free_call(void *unused)
{
    (void)unused;
    thumb_free();
}
static int thumb_load(const garage_build *b, int part)
{
    if (!G.ready)
        return 0;
    if (!T.record) {
        T.car = pres_alloc(CAR_SIZE), T.record = pres_alloc(RECORD_SIZE), T.parts = pres_alloc(PARTS_SIZE);
        if (!T.car || !T.record || !T.parts) {
            fprintf(stderr, "garage: no room for the thumbnails' objects\n");
            return 0;
        }
        memset(sim_host(T.record), 0, RECORD_SIZE);
        gfx_mem_written(T.record, RECORD_SIZE);
    }
    if (!b && part < 0) {
        in_garage(thumb_free_call, 0);              /* the last one's given back */
        return 0;
    }
    if (!inst_on() && sim_g32(CAR_COMMON) == 0) {
        thumb_free();
        return 0;                                   /* a course switch's loader: asked again */
    }
    struct thumb_req q = {b, part};
    in_garage(thumb_load_in, &q);
    return 1;
}
/* ... its loads (in the Garage's instance) */
static void thumb_load_in(void *arg)
{
    const struct thumb_req *q = (const struct thumb_req *)arg;
    const garage_build *b = q->b;
    const int part = q->part;
    thumb_free();                                   /* the last one's, drawn a frame ago */
    T.common = sim_g32(CAR_COMMON);
    thumb_swap();
    if (part >= 0) {
        /* the record for the paint (the part's own colours in its kind's place), the part alone into the parts record:
         * fn_1_14DB48's steps with the other two slots none */
        garage_build pb;
        part_build(part, &pb);
        write_record(&pb);
        memset(sim_host(G.parts), 0, PARTS_SIZE);
        gfx_mem_written(G.parts, PARTS_SIZE);
        const uint32_t pk = G.scratch + 0x180;
        for (int k = 0; k < 3; k++)
            sim_s16(pk + 2u * (uint32_t)k, k == part / 25 ? (uint16_t)part : 0xFFFFu);
        sim_s16(pk + 6, 0);
        sim_s32(pk + 8, 1u << PARTS_LEVEL);
        pres_enter();
        fn_1_12AB38(sim_host(SIM_DATA(0x45204)));   /* lbl_1_data_45204: the parts' folder */
        fn_1_14D728(sim_host(pk), sim_host(G.parts));
        fn_1_12AB38(sim_host(SIM_DATA(0x45200)));   /* lbl_1_data_45200: back */
        pres_leave();
        G.parts_loaded = 1;
        G.parts_own = inst_ref_here(G.parts);
        G.parts_id[0] = G.parts_id[1] = G.parts_id[2] = -1;   /* (never a build's: load_custom loads anew) */
    } else if (b->custom) {
        load_custom(b);
    } else {                                        /* (as load_stock, the stand's paint copy left alone) */
        memset(sim_host(G.car), 0, CAR_SIZE);
        gfx_mem_written(G.car, CAR_SIZE);
        pres_enter();
        /* (mode 1: vehicle/NAME_e.arc.lz with the select's small texture set, 0x10, as the stand; a machine as it races,
         * mode 0: vehicle/NAME_p.arc.lz with its own full set, 1: what a mod of the machine's look changes) */
        const int32_t arc = fn_1_80CC4(b->machine, s_thumb_raced ? 0 : 1, 0, sim_host(G.car));
        pres_leave();
        sim_s32(G.car + CAR_ARCHIVE, (uint32_t)arc);
        gfx_mem_written(G.car + CAR_ARCHIVE, 4);
        G.car_loaded = 1;
        G.car_own = inst_ref_here(G.car);
    }
    thumb_swap();
}
/* the loaded part's model (the parts record's entry in its kind's slot, at the detail level: +0x344 + 4 level, +8, +0),
 * as fn_1_14E2DC finds it; 0 none */
static uint32_t part_model(int part)
{
    const uint32_t e = G.parts + (uint32_t)(part / 25) * PART_ENTRY;
    if ((int16_t)sim_g16(e) != part)
        return 0;
    const uint32_t h = sim_g32(e + 0x344 + 4u * PARTS_LEVEL);
    const uint32_t v = h ? sim_g32(h + 8) : 0;
    return v ? sim_g32(v) : 0;
}
/* the loaded thumbnail's machine (b) or part (part >= 0) drawn in the tile; kept as an image when `keep` (else drawn
 * only: the game's paint callback patches the parts' colours as it draws, which the renderer has from the next frame
 * on) */
static int thumb_draw(const garage_build *b, int part, int keep)
{
    if (!inst_on() && sim_g32(CAR_COMMON) != T.common)
        return 0;                                   /* the race's textures made anew since the load */
    if ((T.car_loaded && !INST_SEE(T.car_own, "a thumbnail's car object")) ||
        (T.parts_loaded && !INST_SEE(T.parts_own, "a thumbnail's parts record")))
        return 0;
    thumb_swap();
    const int pw = part >= 0 ? GARAGE_PART_W : THUMB_PX, ph = part >= 0 ? GARAGE_PART_H : THUMB_PX, kind = part >= 0 ? part / 25 : 0;
    menu_gx_picture_keep();                         /* (a part's drawing cleared the picture past the tile) */
    menu_gx_tile_begin(0, 0, (float)pw, (float)ph);
    menu_gx_scene_begin(THUMB_BG, 1.0f);
    gfx_draw_mark((3u << 8) | 0u);                  /* MENU_MARK(0): fixed to the view (a picture between moves nothing) */
    const uint32_t s = G.scratch;
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x200));
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x240));
    const float n = 0.1f, f = 3000.0f, sx = 1.0f / 0.30f;
    const float pv[7] = {0, sx * (float)ph / (float)pw, 0, sx, 0, -n / (f - n), -(f * n) / (f - n)};
    for (int i = 0; i < 7; i++)
        sim_sf(s + 0x100 + 4u * (uint32_t)i, pv[i]);
    gfx_mem_written(s + 0x100, 28);
    GXSetProjectionv((float *)sim_host(s + 0x100));
    /* three-quarter front, a little above (Blender units, the menu's nose -Y), on the machine's right: the side the Garage's camera sees it from at
     * CHOOSE, so the garage's light falls on it as on the stand (the left side caught less of it: darker). A part:
     * the same eye round its sphere's centre (put where the turntable's is), its kind's height */
    const float at[3] = {0.0f, -0.5f, 0.0f};
    float eye_b[3] = {-3.7f, -4.7f, 2.7f}, look_b[3] = {0.0f, 0.0f, 0.5f};
    float spin = THUMB_SPIN, scale = 1.0f;          /* (a machine's picture is the same at any scale: the eye moves with it) */
    float centre[3] = {0, 0, 0};
    const uint32_t model = part >= 0 ? part_model(part) : 0;
    if (part >= 0) {
        look_b[2] = 0.12f, eye_b[2] = 0.12f + 2.2f * PART_VIEW[kind][1];
        spin = PART_VIEW[kind][0];
        /* the eye's distance x the lens's half height: the height seen; the kind's radius fills 0.92 of it (the parts are
         * long and flat: their pictures are wider than high, and the kind's largest still fit across) */
        const float d = sqrtf(3.7f * 3.7f + 4.7f * 4.7f + (eye_b[2] - 0.12f) * (eye_b[2] - 0.12f));
        scale = d * 0.30f * 0.92f / PART_VIEW[kind][2];
        if (model)
            for (int i = 0; i < 3; i++)
                centre[i] = -sim_gf(model + 8 + 4u * (uint32_t)i);
    }
    float eye[3], look[3];
    room_point(eye_b, at, 1.0f, eye);
    room_point(look_b, at, 1.0f, look);
    put_v3(s + 0x80, eye[0], eye[1], eye[2]);
    put_v3(s + 0x90, look[0], look[1], look[2]);
    fn_8006F038(sim_host(s + 0x80), sim_host(s + 0x90), 0);
    ppc_mtx_lbl_8006DCDC();
    memcpy(sim_host(s + 0x140), sim_host(LIGHT_RECORD), 0x34);
    const float lx = sim_gf(LIGHT_RECORD + 0xC) * 0.7f, ly = sim_gf(LIGHT_RECORD + 0x10) * 0.7f;
    sim_sf(s + 0x140 + 0xC, lx - ly), sim_sf(s + 0x140 + 0x10, lx + ly);
    gfx_mem_written(s + 0x140, 0x34);
    fn_1_F7870(s + 0x140);
    const int32_t turn = (int32_t)(DEG2S * spin);
    ppc_mtx_lbl_8006DCA4();
    put_v3(s + 0xA0, at[0], at[1], at[2]);
    ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xA0));
    ppc_mtx_mathutil_mtxA_rotate_y(turn);
    ppc_mtx_lbl_8006E14C(scale);
    if (part >= 0 && G.parts_loaded && model) {
        put_v3(s + 0xB0, centre[0], centre[1], centre[2]);
        ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xB0));
        const uint32_t paint = sim_g32(PAINT_RECORD);
        fn_1_151BDC(G.record);
        put_v3(s + 0x1A0, 0, 0, 0);                 /* a cockpit's or a booster's point: here */
        sim_s32(s + 0x1B0, 0), sim_s32(s + 0x1B4, 0);
        if (kind == 0)
            fn_1_14DEC8(sim_host(G.parts), sim_host(s + 0x1B0), sim_host(s + 0x1B4), PARTS_LEVEL, 0, 1.0f);
        else if (kind == 1)
            fn_1_14E09C(sim_host(G.parts), sim_host(s + 0x1A0), PARTS_LEVEL, 0, 1.0f);
        else
            fn_1_14E1E0(sim_host(G.parts), sim_host(s + 0x1A0), PARTS_LEVEL, 0, 1.0f);
        sim_s32(PAINT_RECORD, paint);
        gfx_mem_written(PAINT_RECORD, 4);
    } else if (part < 0 && b->custom && G.parts_loaded) {
        const uint32_t paint = sim_g32(PAINT_RECORD);
        fn_1_151BDC(G.record);
        fn_1_14E2DC(sim_host(G.parts), PARTS_LEVEL, 1.0f);
        sim_s32(PAINT_RECORD, paint);
        gfx_mem_written(PAINT_RECORD, 4);
    } else if (part < 0 && !b->custom && G.car_loaded) {
        const int c = b->stock_colour < 0 ? 0 : b->stock_colour & 3;
        if (s_thumb_raced)   /* (its own set: the detail and the colour group a race's own machine has) */
            fn_1_870BC(sim_host(G.car), 0, (int32_t)G.car, 0, 0, 1.0f);
        else
            fn_1_870BC(sim_host(G.car), 1, (int32_t)G.car, 0, (uint8_t)(c ? c : 4), 1.0f);
    }
    fn_1_545B8();
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x240));
    ppc_mtx_lbl_8006DCDC();
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x200));
    const int was = menu_gx_image_owner(MENU_GX_OWN_THUMBS);
    const int im = keep ? menu_gx_tile_keep(s_thumb_into) : 0;
    menu_gx_image_owner(was);
    menu_gx_scene_end(1.0f);
    menu_gx_tile_end();
    menu_gx_picture_back();
    thumb_swap();
    T.drawn = gfx_fence();
    return im;
}

void garage_thumb_ask_raced(const garage_build *b)
{
    garage_thumb_ask(b);
    s_thumb_raced = b && !b->custom;
}
void garage_thumb_ask(const garage_build *b)
{
    s_thumb_raced = 0;
    if (b)
        s_thumb_b = *b, s_thumb_want = 1;
    else
        s_thumb_want = 2;
    s_thumb_part = -1, s_thumb_got = -1;
}
void garage_thumb_ask_part(int part)
{
    if (part < 0 || part >= 75)
        return;
    s_thumb_part = part, s_thumb_want = 1, s_thumb_got = -1;
}
void garage_thumb_reuse(int image) { s_thumb_into = image; }
int garage_thumb_take(void)
{
    const int r = s_thumb_got;
    s_thumb_got = -1;
    return r;
}
static int grid_loading(void);
void garage_thumbs_make(void)
{
    static int warm;
    if (grid_loading())
        return;                           /* (CHOOSE's machines loading in the Garage's instance: asked again after) */
    if ((s_thumb_want == 2 || (s_thumb_want == 1 && !warm)) && (T.car_loaded || T.parts_loaded) &&
        !gfx_fence_passed(T.drawn))
        return;                           /* (the last one's models freed next: Aurora not yet past their draws) */
    if (s_thumb_want == 2)
        thumb_load(NULL, -1), s_thumb_want = 0, warm = 0;
    else if (s_thumb_want == 1 && !warm)
        warm = thumb_load(&s_thumb_b, s_thumb_part) ? (thumb_draw(&s_thumb_b, s_thumb_part, 0), 1)
                                                    : (s_thumb_got = 0, s_thumb_want = 0, 0);
    else if (s_thumb_want == 1)
        s_thumb_got = thumb_draw(&s_thumb_b, s_thumb_part, 1), s_thumb_want = 0, warm = 0;
}

/* ---- CHOOSE's live machines: the machine select's own (sel.rel fn_10_924C's load, fn_10_13128's draw, fn_10_95A0's
 * free; README.md "CHOOSE's machines, live") ----
 * The 41 stock machines from one archive, vehicle/vehicle_sel.arc (each at the select's detail, 1, with the small
 * texture set, 0x10), loaded by fn_1_80C18 into 41 car objects of the menu's own inside the Garage's instance (its
 * archive table, its zone of presentation memory). Each cell draws its machine live (garage_grid_cell) through
 * fn_1_870BC as the select does, from the stills' view. Loaded ahead (garage_grid_prepare, the menu's start) or at
 * CHOOSE's first draw, in slices of the frame's spare time (app_garage_post: the archive's reads and unpacking a chunk
 * at a time, then a machine a step), never in one frame; given back GRID_KEEP_S frames after CHOOSE's last draw (PARTS
 * and PAINT between keep them; one loaded ahead is kept until CHOOSE has drawn it), and then only once Aurora has drawn
 * past the last frame that drew them (as the stand's sets). */
extern uint32_t fn_1_12A32C(void *name);                  /* an archive opened: its number */
extern void fn_1_12A2B8(uint32_t on);                     /* loads from the archive chosen (1) or the disc (0) */
extern void fn_1_12A2D0(int32_t archive);                 /* the archive chosen */
extern void fn_1_80058(int8_t id, void *entry);           /* a car entry for machine id */
extern void fn_1_80C18(void *objects, void *entries, int8_t n);   /* n machines into car objects */
extern void fn_1_12C5E4(void *objects);                   /* the 41 objects' colour textures given back, cleared */
extern void fn_1_5621C(float r, float g, float b, float a);   /* the models' tint */
#define GRID_N 41
#define LIGHT_COUNTS (SIM_BSS(0x6D7A8) + 0x14u)  /* lbl_1_bss_6D7A8: the frame's light objects and specular lights put in (2 u16) */
#define GRID_LOD 1           /* sel.rel lbl_10_data_458 */
#define GRID_COLOUR 4        /* sel.rel lbl_10_data_45A: the entries' 1 << 4, the draw's colour */
#define GRID_KEEP_S 600      /* frames after CHOOSE's last draw (10 s) */
enum { GRID_NONE, GRID_LOADING, GRID_ON, GRID_GONE };
static struct {
    uint32_t objs, entries, path;
    int state, failed, ahead, shown;   /* ahead: loaded ahead (prepared) once; shown: CHOOSE has drawn them since */
    double t0;
    int32_t arc;
    inst_ref own;
    uint32_t common;
    uint64_t drawn, after;            /* the fence (gfx.h gfx_fence) at its last drawing, and when given up */
    int idle;
    uint32_t loads;                   /* loads made (the cells kept at rest: garage_grid_key) */
} GR;

static int grid_alloc(void)
{
    GR.objs = pres_alloc(GRID_N * CAR_SIZE), GR.entries = pres_alloc(GRID_N * 0x20u), GR.path = pres_alloc(0x20);
    if (!GR.objs || !GR.entries || !GR.path)
        return -1;
    memset(sim_host(GR.objs), 0, GRID_N * CAR_SIZE);
    put_str(GR.path, "vehicle/vehicle_sel.arc.lz");
    GR.arc = -1;
    return 0;
}

/* Each cell's machine fitted by its real drawn bounds (owner 2026-11-16: "fit each machine to its cell"; then "some
 * vehicles ... take up a lot of room ... it overlaps": the first fit was a sphere round its models' header spheres,
 * which says neither where the game places a machine's separate parts nor what shape it shows from the cells' view).
 * Measured once a machine, from the game's own drawing of it: drawn once as a cell at rest, unscaled, in a corner put
 * aside and laid back, with gfx's vertex tap on (gfx.h): every vertex the game draws, placed by its own matrix, comes
 * back in the view's space and is taken to the machine's own (the cell's matrix at rest backwards). Kept of them: the
 * outermost along GRID_DIRS directions, in host memory (GS): the points any view's bounds are made of. A fit is then
 * arithmetic (grid_fit): the scale at which the machine's bounds on the screen, at rest, just fill the room the cell
 * gives it (both ways: the cells are wider than high), cut down if a turn (the focused cell's) would reach past the
 * room it may turn in, and the shift that centres those bounds in the cell (the lens's own, garage_grid_cell). Kept
 * across loads (the models are the same files). A machine the tap cannot read whole falls back to its models' header
 * spheres as points (GCMF +0x08 centre, +0x14 radius: the first fit's), said in the log. */
#define CAR_LEVELS 0x338u
#define GCMF_MAGIC 0x47434D46u            /* "GCMF" */
#define GRID_DIRS 192
#define GRID_TURNS 16
#define GRID_MEASURES 4                   /* machines measured a frame */
struct grid_fit {
    float room[4], s, ox, oy;             /* the room it was made for; the scale; the bounds' centre (tangents) */
    int ok;
};
static struct {
    int dirs_made, measured, tries, by_sphere;
    uint32_t vertices;
    double ms;
    float dir[3][GRID_DIRS];              /* the directions (a Fibonacci sphere), by component */
    uint8_t got[GRID_N];                  /* 1 measured from its drawing, 2 from its models' spheres */
    uint16_t n[GRID_N];
    float pt[GRID_N][GRID_DIRS][3];       /* its outermost vertices, in the machine's own space */
    float c[GRID_N][3];                   /* their box's centre: the point it turns and grows about */
    float rest[12];                       /* a cell's matrix at rest, unscaled (3x4: the view, the place, the stills' turn) */
    struct grid_fit fit[GRID_N];
} GS;
static struct {
    float best[GRID_DIRS], pt[GRID_DIRS][3];
} s_grid_tap;
static void grid_dirs(void)
{
    if (GS.dirs_made)
        return;
    for (int k = 0; k < GRID_DIRS; k++) {
        const double y = 1.0 - 2.0 * (k + 0.5) / GRID_DIRS, r = sqrt(1.0 - y * y), a = 2.399963229728653 * k;
        GS.dir[0][k] = (float)(r * cos(a)), GS.dir[1][k] = (float)y, GS.dir[2][k] = (float)(r * sin(a));
    }
    GS.dirs_made = 1;
}
/* a point of the machine's own space: kept where it is the outermost along a direction */
static void grid_tap_point(const float o[3])
{
    float d[GRID_DIRS];
    for (int k = 0; k < GRID_DIRS; k++)
        d[k] = GS.dir[0][k] * o[0] + GS.dir[1][k] * o[1] + GS.dir[2][k] * o[2];
    for (int k = 0; k < GRID_DIRS; k++)
        if (d[k] > s_grid_tap.best[k])
            s_grid_tap.best[k] = d[k], s_grid_tap.pt[k][0] = o[0], s_grid_tap.pt[k][1] = o[1], s_grid_tap.pt[k][2] = o[2];
}
/* gfx's vertex tap: a vertex in the view's space, taken back through the cell's matrix at rest (a rotation and a place) */
static void grid_tap_vertex(void *user, const float at[3])
{
    (void)user;
    const float *m = GS.rest, e[3] = {at[0] - m[3], at[1] - m[7], at[2] - m[11]};
    const float o[3] = {m[0] * e[0] + m[4] * e[1] + m[8] * e[2], m[1] * e[0] + m[5] * e[1] + m[9] * e[2],
                        m[2] * e[0] + m[6] * e[1] + m[10] * e[2]};
    grid_tap_point(o);
}
static int guest_ptr(uint32_t p) { return p >= 0x80000000u && p < 0x83000000u && !(p & 3u); }
static int gcmf_sphere(uint32_t m, float c[3], float *r)
{
    if (!guest_ptr(m) || sim_g32(m) != GCMF_MAGIC)
        return 0;
    for (int i = 0; i < 3; i++)
        c[i] = sim_gf(m + 8 + 4u * (uint32_t)i);
    *r = sim_gf(m + 0x14);
    return *r > 0.01f && *r < 100.0f;
}
/* the fallback: the machine's models' header spheres at the grid's level (the car object's models by level,
 * CAR_LEVELS + 12 a level: the GMA as the game keeps it loaded, +0 its count, +8 its entries of 8 bytes, each a GCMF or
 * 0), each given as points along the directions */
static void grid_sphere_points(int m)
{
    const uint32_t lv = GR.objs + (uint32_t)m * CAR_SIZE + CAR_LEVELS + 12u * GRID_LOD;
    int any = 0;
    for (int w = 0; w < 3 && !any; w++) {
        const uint32_t h = sim_g32(lv + 4u * (uint32_t)w);
        if (!guest_ptr(h) || sim_g32(h) == GCMF_MAGIC)
            continue;
        const uint32_t n = sim_g32(h), e = sim_g32(h + 8);   /* a GMA: its count and entries */
        if (n == 0 || n > 64 || !guest_ptr(e))
            continue;
        for (uint32_t i = 0; i < n; i++) {
            float c[3], r;
            if (!gcmf_sphere(sim_g32(e + 8u * i), c, &r))
                continue;
            for (int k = 0; k < GRID_DIRS; k++) {
                const float o[3] = {c[0] + r * GS.dir[0][k], c[1] + r * GS.dir[1][k], c[2] + r * GS.dir[2][k]};
                grid_tap_point(o);
            }
            any = 1;
        }
    }
    if (!any)                             /* (nothing known of it: a machine's usual size) */
        for (int k = 0; k < GRID_DIRS; k++) {
            const float o[3] = {2.5f * GS.dir[0][k], 0.7f + 2.5f * GS.dir[1][k], 2.5f * GS.dir[2][k]};
            grid_tap_point(o);
        }
}
static void grid_tap_clear(void)
{
    grid_dirs();
    for (int k = 0; k < GRID_DIRS; k++)
        s_grid_tap.best[k] = -1e30f;
}
/* the tap's points kept as machine m's: each once, and their box's centre */
static void grid_points_keep(int m, int how)
{
    int n = 0;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (int k = 0; k < GRID_DIRS; k++) {
        const float *o = s_grid_tap.pt[k];
        int seen = s_grid_tap.best[k] <= -1e29f;
        for (int j = 0; j < n && !seen; j++)
            seen = GS.pt[m][j][0] == o[0] && GS.pt[m][j][1] == o[1] && GS.pt[m][j][2] == o[2];
        if (seen)
            continue;
        for (int i = 0; i < 3; i++)
            GS.pt[m][n][i] = o[i], lo[i] = fminf(lo[i], o[i]), hi[i] = fmaxf(hi[i], o[i]);
        n++;
    }
    for (int i = 0; i < 3; i++)
        GS.c[m][i] = n ? (lo[i] + hi[i]) / 2 : 0;
    GS.n[m] = (uint16_t)n, GS.got[m] = (uint8_t)how, GS.fit[m].ok = 0;
    GS.measured++, GS.by_sphere += how == 2;
    if (getenv("GARAGE_GRID_FIT_LOG"))
        fprintf(stderr, "garage: grid fit: machine %d %s: %d outermost points, box x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f\n",
                m, how == 1 ? "from its drawing" : "from its models' spheres", n, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]);
    if (GS.measured == GRID_N && getenv("GARAGE_GRID_FIT_LOG"))
        fprintf(stderr, "garage: grid fit: a cell's matrix at rest: %.3f %.3f %.3f %.3f / %.3f %.3f %.3f %.3f / %.3f %.3f %.3f %.3f\n",
                GS.rest[0], GS.rest[1], GS.rest[2], GS.rest[3], GS.rest[4], GS.rest[5], GS.rest[6], GS.rest[7], GS.rest[8],
                GS.rest[9], GS.rest[10], GS.rest[11]);
    if (GS.measured == GRID_N)
        fprintf(stderr, "garage: grid fit: %d machines' drawn bounds measured (%u vertices read, %d by their models' "
                "spheres) in %.1f ms\n", GRID_N, GS.vertices, GS.by_sphere, GS.ms);
}
static void grid_view_begin(void);
static void grid_view_end(void);
/* machine m measured: 1 done (or given up on: its spheres), 0 not now (the tap cannot tell: asked again) */
static int grid_measure_one(int m)
{
    uint32_t r[4];
    if (!menu_gx_rect_exact(0, 0, 32, 32, r))
        return 0;
    const double t0 = wall_ms();
    const uint32_t obj = GR.objs + (uint32_t)m * CAR_SIZE, s = G.scratch;
    grid_tap_clear();
    GR.drawn = gfx_fence();
    menu_gx_tile_begin(0, 0, 32, 32);
    menu_gx_rect_aside(r, 0x000000FFu);
    gfx_draw_mark((3u << 8) | 0u);                  /* MENU_MARK(0): fixed to the view, as the page */
    grid_view_begin();
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x280));
    ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xA0));
    ppc_mtx_mathutil_mtxA_rotate_y((int32_t)(DEG2S * THUMB_SPIN));
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x2C0));
    for (int i = 0; i < 12; i++)
        GS.rest[i] = sim_gf(s + 0x2C0 + 4u * (uint32_t)i);
    gfx_vertex_tap_stats st = {0, 0, 0};
    const int on = gfx_vertex_tap_begin(grid_tap_vertex, 0);
    if (on) {
        fn_1_870BC(sim_host(obj), GRID_LOD, (int32_t)obj, 0, GRID_COLOUR, 1.0f);
        fn_1_545B8();
        gfx_vertex_tap_end(&st);
    }
    grid_view_end();
    menu_gx_rect_back(r);
    menu_gx_tile_end();
    if (!on)
        return 0;
    const int whole = st.vertices > 0 && st.unread == 0;
    if (!whole) {
        fprintf(stderr, "garage: grid fit: machine %d's drawing not read whole (%u draws, %u vertices, %u not read): "
                "fitted by its models' spheres\n", m, st.draws, st.vertices, st.unread);
        grid_tap_clear();
        grid_sphere_points(m);
    }
    GS.vertices += st.vertices, GS.ms += wall_ms() - t0;
    grid_points_keep(m, whole ? 1 : 2);
    return 1;
}

static void grid_load_in(void *unused)
{
    (void)unused;
    const int zone = pres_zone_here();
    const uint32_t free0 = pres_zone_free(zone);
    for (int i = 0; i < GRID_N; i++) {   /* fn_10_924C's entries: machine i, detail 1's bit, colour group 1 << 4 */
        const uint32_t e = GR.entries + 0x20u * (uint32_t)i;
        fn_1_80058((int8_t)i, sim_host(e));
        sim_s16(e, (uint16_t)i);
        sim_s32(e + 4, 1u << GRID_LOD);
        *(uint8_t *)sim_host(e + 8) = (uint8_t)(1u << GRID_COLOUR);
    }
    memset(sim_host(GR.objs), 0, GRID_N * CAR_SIZE);
    /* the archive opened (its file read and unpacked a chunk at a time: in a job, each chunk's read on the I/O thread,
     * the thread given back between when the slice is used), then fn_1_80C18's loop a machine a step (its common
     * textures at the first, its directory changes around each: as the loop does them) */
    const double t0 = wall_ms();
    pres_enter();
    GR.arc = (int32_t)fn_1_12A32C(sim_host(GR.path));
    pres_leave();
    const double t1 = wall_ms();
    for (int i = 0; i < GRID_N; i++) {
        if (app_garage_yield)
            app_garage_yield();
        pres_enter();
        fn_1_12A2B8(1);
        fn_1_80C18(sim_host(GR.objs + (uint32_t)i * CAR_SIZE), sim_host(GR.entries + 0x20u * (uint32_t)i), 1);
        fn_1_12A2B8(0);
        pres_leave();
    }
    for (int i = 0; i < GRID_N; i++)
        sim_s32(GR.objs + (uint32_t)i * CAR_SIZE + CAR_ARCHIVE, (uint32_t)GR.arc);
    gfx_mem_written(GR.objs, GRID_N * CAR_SIZE);
    GR.own = inst_ref_here(GR.objs);
    GR.common = sim_g32(CAR_COMMON);
    GR.state = GRID_ON, GR.idle = 0, GR.loads++;
    const uint32_t free1 = pres_zone_free(zone);
    fprintf(stderr, "garage: CHOOSE's 41 machines loaded (vehicle_sel.arc, archive %d%s) in %.1f ms (the archive "
            "%.1f ms, %.0f ms after the ask): %u KiB of the %s zone (%u KiB free of it)\n", (int)GR.arc,
            GR.ahead && !GR.shown ? ", ahead" : "", wall_ms() - t0, t1 - t0, wall_ms() - GR.t0, (free0 - free1) >> 10,
            pres_zone_name(zone), free1 >> 10);
    if (app_dvd_mark)
        app_dvd_mark("CHOOSE's machines");
}
static void grid_free_in(void *unused)
{
    (void)unused;
    if (!INST_OK(GR.own, "CHOOSE's machines"))
        return;                           /* (another table's: never freed through this one) */
    const int zone = pres_zone_here();
    pres_enter();
    /* each object's own models first, as fn_1_80F1C's first step (the stand's free_car): fn_10_95A0 clears the objects
     * with them in (its scene's heap goes whole after it), which left about 47 KiB of the Garage zone at every
     * give-back (texture objects and model records beside the archive) */
    for (int i = 0; i < GRID_N; i++)
        fn_1_7F658(sim_host(GR.objs + (uint32_t)i * CAR_SIZE));
    if (GR.arc != -1) {                   /* fn_10_95A0's steps (the common textures stay the stand's) */
        fn_1_12A2B8(1);
        fn_1_12A2D0(GR.arc);
    }
    fn_1_12C5E4(sim_host(GR.objs));
    fn_1_12A2B8(0);
    if (GR.arc != -1)
        fn_1_12A734(GR.arc);
    pres_leave();
    gfx_mem_written(GR.objs, GRID_N * CAR_SIZE);
    GR.arc = -1;
    fprintf(stderr, "garage: CHOOSE's machines given back (%u KiB of the %s zone free)\n", pres_zone_free(zone) >> 10,
            pres_zone_name(zone));
}
static void grid_drop(void)
{
    if (GR.state != GRID_NONE)
        in_garage(grid_free_in, 0);
    GR.state = GRID_NONE;
}
/* each menu frame: given up after CHOOSE's last draw, freed once Aurora has drawn past it */
static void grid_tick(void)
{
    if (GR.state != GRID_NONE && GR.state != GRID_LOADING && !inst_ref_live(GR.own)) {
        GR.state = GRID_NONE;             /* (its instance went: its memory with it) */
        return;
    }
    if (GR.state == GRID_ON && GR.shown && ++GR.idle > GRID_KEEP_S)
        GR.state = GRID_GONE, GR.after = GR.drawn;
    if (GR.state != GRID_GONE)
        return;
    if (!gfx_fence_passed(GR.after))
        return;
    grid_drop();
}

/* the load asked: in slices in the Garage's instance (GRID_LOADING until it ends), or at once without one */
static void grid_load(void)
{
    if (GR.state != GRID_NONE || !G.ready || GR.failed || !(inst_on() || sim_g32(CAR_COMMON) != 0))
        return;
    static int room_said;
    if (room_short(GRID_ROOM, &room_said, "CHOOSE's 41 machines"))
        return;                           /* (the cells stay empty, as before the machines come: asked again) */
    GR.t0 = wall_ms();
    if (inst_on() && app_garage_post && app_garage_post(grid_load_in, 0) == 0) {
        GR.state = GRID_LOADING;
        return;
    }
    if (inst_on() && app_garage_busy && app_garage_busy())
        return;                           /* (another job out: asked again next frame) */
    in_garage(grid_load_in, 0);
    if (GR.state != GRID_ON)
        GR.failed = 1;
}
static int grid_loading(void)
{
    if (GR.state == GRID_LOADING && !(app_garage_busy && app_garage_busy()) && GR.state == GRID_LOADING)
        GR.state = GRID_NONE, GR.failed = 1;   /* (the job ended without them: never asked again) */
    return GR.state == GRID_LOADING;
}

void garage_grid_prepare(void)
{
    static int no = -1;
    if (no < 0)
        no = getenv("GARAGE_GRID_AHEAD") && getenv("GARAGE_GRID_AHEAD")[0] == '0';   /* (tests: at CHOOSE's ask only) */
    if (GR.ahead || no)
        return;
    grid_load();
    GR.ahead = GR.state != GRID_NONE;
}

int garage_grid_ready(void)
{
    GR.idle = 0, GR.shown = 1;
    if (GR.state == GRID_GONE)
        GR.state = GRID_ON;               /* (not freed yet: kept) */
    grid_load();
    if (grid_loading())
        return 1;
    if (GR.failed)
        return -1;
    return GR.state == GRID_ON && inst_ref_live(GR.own) && (inst_on() || sim_g32(CAR_COMMON) == GR.common) ? 2 : 0;
}

int garage_grid_state(void)
{
    if (grid_loading())
        return 1;
    if (GR.failed)
        return -1;
    return GR.state == GRID_ON || GR.state == GRID_GONE ? 2 : 0;
}

/* CHOOSE's machines drawn live (inside the menu's drawing): garage_grid_begin over the region x0 y0 x1 y1 (EFB pixels)
 * that holds every box (its picture kept under them, its depth cleared: one copy a frame), garage_grid_cell for each,
 * garage_grid_end. The view, lens and light are the stills' (thumb_draw's), the lens over a square GARAGE_GRID_ROOM
 * times larger than the still's: the box's own shape squeezes the machine with it (the page's fold) */
static struct {
    int on, viewed;
    uint32_t lights;
    float region[4];
    double view[16], at[3];   /* the cells' view (4x4) and the machines' place in it, as last drawn */
    float dps[2];             /* the turning cells' speeds (garage_grid_turns) */
    float room[4];            /* garage_grid_room (0: none said) */
} GD;
void garage_grid_room(float rest_x, float rest_y, float turn_x, float turn_y)
{
    GD.room[0] = rest_x, GD.room[1] = rest_y, GD.room[2] = turn_x, GD.room[3] = turn_y;
}
int garage_grid_measured(void) { return GS.measured >= GRID_N; }
/* machine m's bounds on the screen (tangents of the view: x right, y up) at scale s about its centre, turned `turn`
 * (radians) from rest: 0 when a part of it comes too near the eye */
static int grid_extent(int m, float s, float turn, float e[4])
{
    const float *M = GS.rest, *c = GS.c[m], cs = cosf(turn), sn = sinf(turn), znear = -0.05f * M[11];
    e[0] = e[2] = 1e30f, e[1] = e[3] = -1e30f;
    for (int k = 0; k < GS.n[m]; k++) {
        const float *p = GS.pt[m][k], qx = p[0] - c[0], qy = p[1] - c[1], qz = p[2] - c[2];
        const float rx = s * (qx * cs + qz * sn), ry = s * qy, rz = s * (qz * cs - qx * sn);
        const float z = -(M[11] + M[8] * rx + M[9] * ry + M[10] * rz);
        if (z < znear)
            return 0;
        const float x = (M[3] + M[0] * rx + M[1] * ry + M[2] * rz) / z, y = (M[7] + M[4] * rx + M[5] * ry + M[6] * rz) / z;
        e[0] = fminf(e[0], x), e[1] = fmaxf(e[1], x), e[2] = fminf(e[2], y), e[3] = fmaxf(e[3], y);
    }
    return GS.n[m] > 0;
}
/* machine m's fit to the room said (garage_grid_room), made once a room: 0 when it is not measured or no room is said */
static const struct grid_fit *grid_fit(int m)
{
    if (m < 0 || m >= GRID_N || !GS.got[m] || !GS.n[m] || !(GD.room[0] > 0 && GD.room[1] > 0))
        return 0;
    struct grid_fit *f = &GS.fit[m];
    if (f->ok && !memcmp(f->room, GD.room, sizeof f->room))
        return f;
    /* the room in tangents: a share of the box's half, the box the lens's whole width (grid_view_begin's sx) */
    const float k = 0.30f * GARAGE_GRID_ROOM, ax = GD.room[0] * k, ay = GD.room[1] * k;
    const float tx = fmaxf(GD.room[2] * k, ax), ty = fmaxf(GD.room[3] * k, ay);
    float reach = 0, e[4];
    for (int i = 0; i < GS.n[m]; i++) {
        const float *p = GS.pt[m][i], *c = GS.c[m];
        reach = fmaxf(reach, sqrtf((p[0] - c[0]) * (p[0] - c[0]) + (p[1] - c[1]) * (p[1] - c[1]) + (p[2] - c[2]) * (p[2] - c[2])));
    }
    /* at rest: from small, each step by the room over the bounds (they grow faster than the scale: from below) */
    float s = 0.25f * fminf(ax, ay) * -GS.rest[11] / fmaxf(reach, 1e-3f);
    for (int it = 0; it < 16; it++) {
        if (!grid_extent(m, s, 0, e)) {
            s *= 0.5f;
            continue;
        }
        const float by = fminf(2 * ax / fmaxf(e[1] - e[0], 1e-6f), 2 * ay / fmaxf(e[3] - e[2], 1e-6f));
        s *= by;
        if (fabsf(by - 1) < 2e-4f)
            break;
    }
    /* turning (the focused cell): its bounds over a whole turn, about the centre of its bounds at rest, inside the
     * room it may turn in; else smaller */
    for (int pass = 0; pass < 3; pass++) {
        if (!grid_extent(m, s, 0, e)) {
            s *= 0.5f;
            continue;
        }
        const float cx = (e[0] + e[1]) / 2, cy = (e[2] + e[3]) / 2;
        float ex = (e[1] - e[0]) / 2, ey = (e[3] - e[2]) / 2, t[4];
        int ok = 1;
        for (int j = 1; j < GRID_TURNS && ok; j++)
            if ((ok = grid_extent(m, s, 6.2831853f * (float)j / GRID_TURNS, t)))
                ex = fmaxf(ex, fmaxf(t[1] - cx, cx - t[0])), ey = fmaxf(ey, fmaxf(t[3] - cy, cy - t[2]));
        const float by = ok ? fminf(1.0f, fminf(tx / ex, ty / ey)) : 0.7f;
        if (by > 0.999f)
            break;
        s *= by;
    }
    if (!grid_extent(m, s, 0, e))
        return 0;
    memcpy(f->room, GD.room, sizeof f->room);
    f->s = s, f->ox = (e[0] + e[1]) / 2, f->oy = (e[2] + e[3]) / 2, f->ok = 1;
    if (getenv("GARAGE_GRID_FIT_LOG"))
        fprintf(stderr, "garage: grid fit: machine %d scale %.3f, at rest %.0f%% x %.0f%% of its room\n", m, s,
                100 * (e[1] - e[0]) / (2 * ax), 100 * (e[3] - e[2]) / (2 * ay));
    return f;
}
/* whether garage_grid_begin would draw now (CHOOSE's cells at rest are laid before it: menu_garage_ui.c) */
int garage_grid_can(void)
{
    return !menu_gx_mask_pass && GR.state == GRID_ON && inst_ref_live(GR.own) && INST_SEE(GR.own, "CHOOSE's machines");
}
/* what a cell drawn at rest depends on besides its machine, its darkening and its place: the light the cells are drawn
 * under (garage_grid_begin's, from the game's light record) and the load of the models (a new one: new objects) */
uint32_t garage_grid_key(void)
{
    uint32_t h = 2166136261u;
    const uint8_t *l = (const uint8_t *)sim_host(LIGHT_RECORD);
    for (int i = 0; i < 0x34; i++)
        h = (h ^ l[i]) * 16777619u;
    h = (h ^ GR.loads) * 16777619u;
    return (h ^ GR.objs) * 16777619u;
}
/* ---- a machine's colour in the grid (owner 2026-11-17: the machine choice's X and Y step a machine's colours "like
 * selecting a color/skin in Smash") ----
 * A grid machine holds one texture file, the opponent set's first (<name>_sv0.tpl: the select's colour group 1 << 4
 * is fn_1_80294's n 4, slot 0), in the Garage's zone. Its colour is that copy painted as the stand's and a race's
 * racers are (core's paint: the set's stock file 0-3 in its place, or the file recoloured), told to the renderer. The
 * copy is looked for at a machine's first colour other than its own (the set's files read from the disc: some
 * milliseconds, the machine's first step only while it stays the last machine painted). */
static struct {
    car_copy c[GRID_N];
    uint32_t asked[GRID_N];           /* the colour last asked (a kept cell's key): 0 its own, 1-3, else paint | 0xFF */
    uint32_t loads;                   /* GR.loads they are of (a new load: the files as the disc has them again) */
} GL;
struct grid_look_q {
    int machine, stock;
    uint32_t paint;
    int done;
};
static void grid_look_in(void *arg)
{
    struct grid_look_q *q = arg;
    car_copy *c = &GL.c[q->machine];
    const double t0 = wall_ms();
    if (!c->found)
        car_copy_find(GR.objs + (uint32_t)q->machine * CAR_SIZE, q->machine, c);
    const uint32_t was = c->painted;
    car_copy_paint(c, q->stock < 0 ? q->paint | 0xFFu : 0, q->stock);
    q->done = c->found == 1 && c->painted == GL.asked[q->machine];
    static int said;
    if (said < 24 && (c->painted != was || !q->done)) {
        said++;
        fprintf(stderr, "garage: the grid's machine %d in %s %X: %s (%.1f ms)\n", q->machine,
                q->stock < 0 ? "paint" : "stock colour", q->stock < 0 ? q->paint >> 8 : (uint32_t)q->stock,
                q->done ? "painted" : "not painted", wall_ms() - t0);
    }
}
int garage_grid_look(int machine, int stock_colour, uint32_t paint)
{
    if (machine < 0 || machine >= GRID_N)
        return -1;
    if (GR.state != GRID_ON || !inst_ref_live(GR.own))
        return 0;
    if (GL.loads != GR.loads) {
        memset(GL.c, 0, sizeof GL.c), memset(GL.asked, 0, sizeof GL.asked);
        GL.loads = GR.loads;
    }
    paint &= 0xFFFFFF00u;
    if (stock_colour < 0 && !paint)
        stock_colour = 0;
    const uint32_t key = stock_colour < 0 ? paint | 0xFFu : (uint32_t)(stock_colour & 3) ? (uint32_t)(stock_colour & 3) + 1 : 0;
    if (GL.asked[machine] == key)
        return 1;
    GL.asked[machine] = key;
    struct grid_look_q q = {machine, stock_colour < 0 ? -1 : stock_colour & 3, paint, 0};
    in_garage(grid_look_in, &q);
    return q.done ? 1 : -1;
}
uint32_t garage_grid_look_key(int machine)
{
    return machine >= 0 && machine < GRID_N && GL.loads == GR.loads ? GL.asked[machine] : 0;
}

/* the cells' view, lens and light set up (the game's matrices put aside), and taken down again */
static void grid_view_begin(void)
{
    const uint32_t s = G.scratch;
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x200));
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x240));
    const float n = 0.1f, f = 3000.0f, sx = 1.0f / (0.30f * GARAGE_GRID_ROOM);
    const float pv[7] = {0, sx, 0, sx, 0, -n / (f - n), -(f * n) / (f - n)};
    for (int i = 0; i < 7; i++)
        sim_sf(s + 0x100 + 4u * (uint32_t)i, pv[i]);
    GXSetProjectionv((float *)sim_host(s + 0x100));
    const float at[3] = {0.0f, -0.5f, 0.0f};
    static const float eye_b[3] = {-3.7f, -4.7f, 2.7f}, look_b[3] = {0.0f, 0.0f, 0.5f};
    float eye[3], look[3];
    room_point(eye_b, at, 1.0f, eye);
    room_point(look_b, at, 1.0f, look);
    put_v3(s + 0x80, eye[0], eye[1], eye[2]);
    put_v3(s + 0x90, look[0], look[1], look[2]);
    fn_8006F038(sim_host(s + 0x80), sim_host(s + 0x90), 0);
    ppc_mtx_lbl_8006DCDC();
    ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x280));   /* the view, each cell's start */
    for (int i = 0; i < 12; i++)
        GD.view[i] = sim_gf(s + 0x280 + 4u * (uint32_t)i);
    GD.view[12] = GD.view[13] = GD.view[14] = 0, GD.view[15] = 1;
    for (int i = 0; i < 3; i++)
        GD.at[i] = at[i];
    GD.viewed = 1;
    memcpy(sim_host(s + 0x140), sim_host(LIGHT_RECORD), 0x34);
    const float lx = sim_gf(LIGHT_RECORD + 0xC) * 0.7f, ly = sim_gf(LIGHT_RECORD + 0x10) * 0.7f;
    sim_sf(s + 0x140 + 0xC, lx - ly), sim_sf(s + 0x140 + 0x10, lx + ly);
    /* the frame's light objects and specular lights (fn_1_7BB80's and fn_1_7BCCC's counts: OSPanic "light obj over",
     * "spec light over" past their room) put back as they stood at the end */
    GD.lights = sim_g32(LIGHT_COUNTS);
    fn_1_F7870(s + 0x140);
    put_v3(s + 0xA0, at[0], at[1], at[2]);
    GD.on = 1;
}
static void grid_view_end(void)
{
    GD.on = 0;
    const uint32_t s = G.scratch;
    sim_s32(LIGHT_COUNTS, GD.lights);
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x240));
    ppc_mtx_lbl_8006DCDC();
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x200));
}
int garage_grid_begin(float x0, float y0, float x1, float y1)
{
    GD.on = 0;
    if (!garage_grid_can())
        return 0;
    GD.region[0] = x0, GD.region[1] = y0, GD.region[2] = x1, GD.region[3] = y1;
    GR.drawn = gfx_fence();
    menu_gx_tile_begin(x0, y0, x1, y1);
    menu_gx_scene_over();
    gfx_draw_mark((3u << 8) | 0u);                  /* MENU_MARK(0): fixed to the view, as the page */
    grid_view_begin();
    return 1;
}
/* machine (0-40) in its box, turned `spin` degrees from the stills' view, darkened when `dark` (not owned, as the
 * select draws one) */
void garage_grid_turns(float focused_dps, float back_dps) { GD.dps[0] = focused_dps, GD.dps[1] = back_dps; }

/* turning cell k's correction: the cells' view V, the machine at `at` in it turned on about its own up axis, as the cell
 * draws it (V T(at) Ry(turn)): V T(at) Ry(by) T(-at) V^-1 (garage_host's stand, the same turn's sense) */
void garage_grid_host(double seconds, float host[2][16])
{
    static double test = -1;   /* GARAGE_GRID_TURN_X=N (a test): the pictures between turned N times as far (seen) */
    if (test < 0)
        test = getenv("GARAGE_GRID_TURN_X") ? atof(getenv("GARAGE_GRID_TURN_X")) : 1;
    seconds *= test;
    for (int k = 0; k < 2; k++) {
        double m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        if (GD.viewed && GD.dps[k] != 0.0f) {
            const double a = (double)GD.dps[k] * seconds * 3.14159265358979 / 180.0, c = cos(a), sn = sin(a);
            const double x = GD.at[0], z = GD.at[2];
            const double w[16] = {c, 0, sn, x - (c * x + sn * z), 0, 1, 0, 0, -sn, 0, c, z - (-sn * x + c * z), 0, 0, 0, 1};
            double inv[16];
            m4_rigid_inverse(inv, GD.view);
            m4_mul(m, GD.view, w);
            m4_mul(m, m, inv);
        }
        for (int i = 0; i < 16; i++)
            host[k][i] = (float)m[i];
    }
}

void garage_grid_cell(int machine, float x0, float y0, float x1, float y1, float spin, int dark, int turning)
{
    if (!GD.on || machine < 0 || machine >= GRID_N)
        return;
    const uint32_t obj = GR.objs + (uint32_t)machine * CAR_SIZE, s = G.scratch;
    menu_gx_tile_begin(x0, y0, x1, y1);             /* (the viewport and scissor alone: the box's) */
    ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x280));
    ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xA0));
    ppc_mtx_mathutil_mtxA_rotate_y((int32_t)(DEG2S * fmodf(THUMB_SPIN + spin, 360.0f)));
    /* fitted (grid_fit): grown about its bounds' centre, and the lens shifted so its bounds at rest sit in the box's
     * middle (the perspective's own shift terms: the picture moved whole, the same from any turn) */
    const struct grid_fit *f = grid_fit(machine);
    const float zn = 0.1f, zf = 3000.0f, sx = 1.0f / (0.30f * GARAGE_GRID_ROOM);
    const float pv[7] = {0, sx, f ? sx * f->ox : 0, sx, f ? sx * f->oy : 0, -zn / (zf - zn), -(zf * zn) / (zf - zn)};
    for (int i = 0; i < 7; i++)
        sim_sf(s + 0x100 + 4u * (uint32_t)i, pv[i]);
    GXSetProjectionv((float *)sim_host(s + 0x100));
    if (f) {
        ppc_mtx_lbl_8006E14C(f->s);
        put_v3(s + 0xB0, -GS.c[machine][0], -GS.c[machine][1], -GS.c[machine][2]);
        ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xB0));
    }
    if (dark)
        fn_1_5621C(0.14f, 0.16f, 0.14f, 1.0f);
    if (turning == 1 || turning == 2)
        gfx_draw_mark((3u << 8) | (uint32_t)(4 + turning));   /* MENU_MARK(5), (6): menu_host_at's kinds 4, 5 */
    fn_1_870BC(sim_host(obj), GRID_LOD, (int32_t)obj, 0, GRID_COLOUR, 1.0f);
    if (turning == 1 || turning == 2)
        gfx_draw_mark((3u << 8) | 0u);
    if (dark)
        fn_1_5621C(1.0f, 1.0f, 1.0f, 1.0f);
    fn_1_545B8();
}
void garage_grid_end(const float (*fade)[5], int n)
{
    if (!GD.on)
        return;
    grid_view_end();
    menu_gx_tile_begin(GD.region[0], GD.region[1], GD.region[2], GD.region[3]);
    menu_gx_scene_end_rects(fade, n);
    menu_gx_tile_end();
}

/* the machines not measured yet, a few a call (inside the menu's drawing, outside the live grid's scene, as
 * garage_grid_capture); after 600 calls the tap could not answer, the rest by their models' spheres */
void garage_grid_measure(void)
{
    if (GD.on || !garage_grid_can() || garage_grid_measured())
        return;
    int made = 0;
    for (int m = 0; m < GRID_N && made < GRID_MEASURES; m++) {
        if (GS.got[m])
            continue;
        if (grid_measure_one(m)) {
            made++;
            continue;
        }
        if (++GS.tries < 600)
            return;
        grid_tap_clear();
        grid_sphere_points(m);
        grid_points_keep(m, 2);
    }
}

/* ---- the stand's parts as boxes (the Workshop's own view of the opened machine: menu_garage_ui.c "the opened
 * machine's own view") ----
 * Each part's box in its own space (the body's: the machine's; a cockpit's or a booster's: from its attachment point),
 * measured once a part from the game's own drawing of it, as the grid's machines are (grid_measure_one): the stand's
 * three parts drawn one at a time (the three draws fn_1_14E2DC is made of, as a part's thumbnail draws one) in a
 * corner put aside and laid back, gfx's vertex tap on. Kept for the session in host memory (the models are the same
 * files). A part the tap cannot read whole: its model's header sphere as a box, said in the log. */
#define PART_IDS 75
static struct {
    uint8_t got[PART_IDS];                /* 1 from its drawing, 2 from its model's sphere */
    float lo[PART_IDS][3], hi[PART_IDS][3];
    int tries;
    float rest[12];                       /* the measure's matrix (3x4: the view, the place) */
    float tlo[3], thi[3];
} PB;
static void part_tap_vertex(void *user, const float at[3])
{
    (void)user;
    const float *m = PB.rest, e[3] = {at[0] - m[3], at[1] - m[7], at[2] - m[11]};
    for (int i = 0; i < 3; i++) {
        const float o = m[i] * e[0] + m[4 + i] * e[1] + m[8 + i] * e[2];
        PB.tlo[i] = fminf(PB.tlo[i], o), PB.thi[i] = fmaxf(PB.thi[i], o);
    }
}
/* the stand's three part numbers (its parts record's slots, by kind): 0 unless a whole machine */
static int stand_part_ids(int id[3])
{
    if (!G.on.custom || !G.parts_loaded)
        return 0;
    for (int k = 0; k < 3; k++) {
        id[k] = (int16_t)sim_g16(G.parts + (uint32_t)k * PART_ENTRY);
        if (id[k] < 25 * k || id[k] >= 25 * k + 25)
            return 0;
    }
    return 1;
}
void garage_parts_measure(void)
{
    int id[3];
    if (menu_gx_mask_pass || GD.on || !G.stand_parts || !stand_part_ids(id))
        return;
    G.stand_parts = 0;
    if (PB.got[id[0]] && PB.got[id[1]] && PB.got[id[2]])
        return;
    uint32_t r[4];
    gfx_vertex_tap_stats st[3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    float lo[3][3], hi[3][3];
    int on = 0;
    if (menu_gx_rect_exact(0, 0, 32, 32, r)) {
        const uint32_t s = G.scratch;
        menu_gx_tile_begin(0, 0, 32, 32);
        menu_gx_rect_aside(r, 0x000000FFu);
        gfx_draw_mark((3u << 8) | 0u);              /* MENU_MARK(0): fixed to the view, as the page */
        grid_view_begin();
        ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x280));
        ppc_mtx_lbl_8006E0A4((float *)sim_host(s + 0xA0));
        ppc_mtx_lbl_8006DB74((float *)sim_host(s + 0x2C0));
        for (int i = 0; i < 12; i++)
            PB.rest[i] = sim_gf(s + 0x2C0 + 4u * (uint32_t)i);
        const uint32_t paint = sim_g32(PAINT_RECORD);
        fn_1_151BDC(G.record);
        on = 1;
        for (int k = 0; k < 3 && on; k++) {
            ppc_mtx_lbl_8006DBAC((const float *)sim_host(s + 0x2C0));
            for (int i = 0; i < 3; i++)
                PB.tlo[i] = 1e30f, PB.thi[i] = -1e30f;
            on = gfx_vertex_tap_begin(part_tap_vertex, 0);
            if (!on)
                break;
            put_v3(s + 0x1A0, 0, 0, 0);             /* a cockpit's or a booster's point: here */
            sim_s32(s + 0x1B0, 0), sim_s32(s + 0x1B4, 0);
            if (k == 0)
                fn_1_14DEC8(sim_host(G.parts), sim_host(s + 0x1B0), sim_host(s + 0x1B4), PARTS_LEVEL, 0, 1.0f);
            else if (k == 1)
                fn_1_14E09C(sim_host(G.parts), sim_host(s + 0x1A0), PARTS_LEVEL, 0, 1.0f);
            else
                fn_1_14E1E0(sim_host(G.parts), sim_host(s + 0x1A0), PARTS_LEVEL, 0, 1.0f);
            fn_1_545B8();
            gfx_vertex_tap_end(&st[k]);
            for (int i = 0; i < 3; i++)
                lo[k][i] = PB.tlo[i], hi[k][i] = PB.thi[i];
        }
        sim_s32(PAINT_RECORD, paint);               /* the race's own again */
        gfx_mem_written(PAINT_RECORD, 4);
        grid_view_end();
        menu_gx_rect_back(r);
        menu_gx_tile_end();
    }
    if (!on && ++PB.tries < 120)
        return;                           /* (the tap cannot tell now: asked again at the next picture) */
    PB.tries = 0;
    for (int k = 0; k < 3; k++) {
        const int p = id[k];
        if (PB.got[p])
            continue;
        const int whole = on && st[k].vertices > 0 && st[k].unread == 0;
        if (whole) {
            for (int i = 0; i < 3; i++)
                PB.lo[p][i] = lo[k][i], PB.hi[p][i] = hi[k][i];
        } else {
            float c[3] = {0, 0.3f, 0}, rad = 1.5f;
            gcmf_sphere(part_model(p), c, &rad);
            for (int i = 0; i < 3; i++)
                PB.lo[p][i] = c[i] - rad, PB.hi[p][i] = c[i] + rad;
            fprintf(stderr, "garage: part %d's drawing not read whole (%u draws, %u vertices, %u not read): its box "
                    "from its model's sphere\n", p, st[k].draws, st[k].vertices, st[k].unread);
        }
        PB.got[p] = whole ? 1 : 2;
        if (getenv("GARAGE_VIEW_LOG"))
            fprintf(stderr, "garage: part %d's box: x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f (%u vertices)\n", p, PB.lo[p][0],
                    PB.hi[p][0], PB.lo[p][1], PB.hi[p][1], PB.lo[p][2], PB.hi[p][2], st[k].vertices);
    }
}
int garage_part_boxes(int id[3], float lo[3][3], float hi[3][3])
{
    const uint32_t e = stand_part_ids(id) ? body_entry() : 0;
    if (!e || !PB.got[id[0]] || !PB.got[id[1]] || !PB.got[id[2]])
        return 0;
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 3; i++) {
            const float at = k == 0 ? 0.0f : sim_gf(e + (k == 1 ? POINT_COCKPIT : POINT_BOOSTER) + 4u * (uint32_t)i);
            lo[k][i] = PB.lo[id[k]][i] + at, hi[k][i] = PB.hi[id[k]][i] + at;
        }
    return 1;
}

/* CHOOSE's machine kept (menu_garage_ui.c draw_choose: the cells at rest): drawn alone in its box (x0 y0 x1 y1, EFB
 * pixels) as garage_grid_cell draws it, once over black and once over white, each pass's rectangle r (around the box,
 * menu_gx_rect_exact: copied 1:1) copied into `black` and `white`, the picture under it put back after each (nothing of
 * it shows). Over black a pixel is the machine's colour times its cover, over white that plus what shows through
 * (white - black): menu_gx_lay_kept lays it back over whatever is under it then, as the machine drawn there would
 * blend. Outside the live grid's scene (its own view and light set up and taken down) */
int garage_grid_capture(int machine, float x0, float y0, float x1, float y1, float spin, int dark, int turning,
                        const uint32_t r[4], menu_gx_key black, menu_gx_key white)
{
    if (GD.on || !garage_grid_can() || machine < 0 || machine >= GRID_N || !black || !white)
        return 0;
    GR.drawn = gfx_fence();
    for (int k = 0; k < 2; k++) {
        menu_gx_tile_begin(x0, y0, x1, y1);
        menu_gx_rect_aside(r, k ? 0xFFFFFFFFu : 0x000000FFu);
        gfx_draw_mark((3u << 8) | 0u);              /* MENU_MARK(0): fixed to the view, as the page */
        grid_view_begin();                          /* (after the scene's own 2D state: its lens) */
        garage_grid_cell(machine, x0, y0, x1, y1, spin, dark, turning);
        grid_view_end();
        menu_gx_keep_rect(r, k ? white : black);
        menu_gx_rect_back(r);
        menu_gx_tile_end();
    }
    return 1;
}

void garage_music(float to_garage)
{
    if (app_sound_garage)
        app_sound_garage(to_garage);
}

