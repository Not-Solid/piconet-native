/* menu_emblem.c: F-Zero GX's emblems on the race's machines (menu_emblem.h; README.md, "Emblems").
 *
 * The game's path for a local player (car.c fn_1_82C70, called by the cars' set-up fn_1_82724 for cars 0-3 in
 * MD_GAME): the player's garage record (lbl_1_bss_5480 + port x 0x81C0, fn_1_36AD0) holds up to four emblem slots
 * (+0x20 + n x 0x2060: the part, the flags, the projector's two angles, eye and target, width and height, and the
 * 64 x 64 RGB5A3 picture at +0x60); the work area (0x10440 a player, four 0x4100 slots and the callbacks at +0x10420)
 * gets the car and the callbacks; fn_1_7F254 loads the machine's emblem shells (vehicle/<m>/<m>_emb.gma, _02emb,
 * _03emb; a parts machine's parts_<p>_emb) into car +0x3A4; fn_1_FD844 builds each slot's projector and texture object
 * and renders the machine's depth from it (fn_1_FC760, a 128 x 128 Z8 copy); the task fn_1_FCFA4 (priority 0x12) then
 * draws each used slot's shell with the picture projected on it every frame (fn_1_FDD7C).
 *
 * Here, for every seat of the race that has an emblem (the match start's, the player's own), the same steps with the
 * game's own functions, after fn_1_82724 has made the cars (an app-sites row): a work area of our own in presentation
 * memory (pooled across races), its garage record beside it (pooled too: the record holds the seat's four slots, the
 * work area's count is 4, the game's own, and fn_1_FD844 skips a slot not used), the shells loaded into presentation memory (pres_enter), the task registered in the race's
 * display manager. What differs from fn_1_82C70, and why:
 *   - any seat, not the four ports' (the game's records and work areas are by controller port: remote seats have none);
 *     fn_1_FDB40's own test of car index < 4 follows (a row: menu_emblems_seats);
 *   - the work area's mode is 0x20000000 (the Garage's: drawn in every view), not 0x40000000, which draws a car's
 *     emblem only in its own player's viewport and counts in lbl_1_data_3EFB0, 8 bytes for 8 cars (a seat past 8 would
 *     write over the next object);
 *   - the shells of all three detail levels (mask 7), not the local player's two (5 or 6): another seat's car is drawn
 *     at any level, and fn_1_7EB8C reads the level's shell without a test;
 *   - the placement is the game's own first one, the paste editor's (customize.rel fn_3_106FC: on the body, the
 *     projector at (0, 0, 5) looking at the machine's middle turned 0x3FFF about x, so from above, 0.35 x 0.35): there
 *     is no paste editor yet.
 * The teardown (fn_1_85688's start, a row) frees the shells as fn_1_7F658 would (fn_1_150464 / fn_1_810E4, fn_1_46B4)
 * from our heap and clears the car's pointer, so the race frees only its own; the work areas stay, emptied, so a late
 * run of the task finds no car (fn_1_FDB40 refuses it).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "sim_image.h"
#include "sim_arena.h"
#include "menu_emblem.h"
#include "app_paths.h"
#include "menu_pres.h"
#include "menu_inst.h"
#include "menu_progress.h"
#include "menu.h"
#include "gfx.h"
#include "menu_gx.h"

/* (render1-vk135) the long frames' named parts (app_seam.h; weak: a menu built into a program without it) and a wall clock */
void app_seam_part(const char *what, double seconds) __attribute__((weak));
static double em_wall_s(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

extern uint32_t fn_80032360(void);            /* GXGetCPUFifo */

/* main.rel's functions (the tree's units) */
extern void fn_1_FC4E0(void *work, int count);              /* work areas cleared */
extern void *fn_1_7F254(void *record, void *levels);         /* the emblem shells of a record's machine */
extern int fn_1_FD844(void *record, void *work);             /* the slots' projectors, textures, depth pictures */
extern uint32_t fn_1_435C(uint32_t manager);                 /* the task manager to register in; the one before */
extern void fn_1_FE004(void);                                /* the emblem draw's gate open (lbl_1_bss_850C6) */
extern int32_t fn_1_3F8C(uint32_t name, uint32_t func, uint32_t arg, uint32_t priority);   /* a task */
extern void fn_1_FCFA4(void *work);                          /* EmbProjectionDummyObjPutMain: the draw */
extern int32_t fn_1_FDB40(void **work);                      /* its per-frame test */
extern void fn_1_FDC00(void *work, void *slot, float alpha); /* the depth picture's machine draw */
extern void fn_1_FDD7C(void *work, void *slot);              /* a slot's shell drawn */
extern void fn_1_150464(uint32_t shells);                    /* a parts machine's shells freed */
extern void fn_1_810E4(uint32_t shells);                     /* a stock machine's */
extern void fn_1_46B4(uint32_t heap, uint32_t block, const char *file, int line);   /* a block given back */
uint8_t *sim_rule_custom_entry(int32_t seat);
int sim_rule_mark_car(uint32_t car);   /* sim_rules_picture.c: the car's machine's body mark around its draws ... */
void sim_rule_mark_end(void);          /* ... ended */

#define MODE SIM_BSS(0x960)               /* lbl_1_bss_960: the game's mode, 2 MD_GAME */
#define MD_GAME 2
#define CAR_OBJECTS SIM_BSS(0x6D83C)      /* the race's car objects (0x440 each, sorted by +0x320) */
#define CAR_SIZE 0x440u
#define CAR_INDEX 0x320u                  /* the car's index: its seat */
#define CAR_MACHINE 0x328u                /* the machine id (0x32 a parts machine) */
#define CAR_FLAGS 0x390u
#define CAR_PARTS 0x04000000u             /* a parts machine (the seat entry's +0xC flag, fn_1_818BC) */
#define CAR_SHELLS 0x3A4u                 /* the emblem shells (fn_1_7F254's list) */
#define CAR_LEVEL 0x3BAu                  /* the detail level last drawn */
#define CAR_ELEMS 0x338u                  /* a stock machine's models by detail level (12 bytes each, 7) */
#define CAR_PARTS_TABLE 0x3A0u            /* a parts machine's: three parts' 0x360-byte entries, models at +0x344 */
#define TASK_NAME SIM_DATA(0x206D8)       /* lbl_1_data_206D8, the task's name */
#define TASK_PRIORITY 0x12
#define HEAP_WORD 0x801A6410u             /* lbl_801A6410: the heap the game allocates from (ours under pres_enter) */
#define WORK_SIZE 0x10440u                /* a player's work area (fn_1_FC4E0) */
#define WORK_CAR 0x0u
#define WORK_COUNT 0x4u                   /* the slots drawn */
#define WORK_ALPHA 0x8u
#define WORK_MODE 0xCu                    /* 0x40000000 a player's viewport, 0x20000000 every view */
#define WORK_SLOT_TEX 0x4110u             /* slot 0's emblem (its record's slot +0x20), 0 none */
#define WORK_PRE 0x10420u                 /* the callbacks: a test before (none), the per-frame test, the depth */
#define WORK_TEST 0x10424u                /* picture's draw, a slot's draw */
#define WORK_DEPTH 0x10428u
#define WORK_DRAW 0x1042Cu
#define RECORD_SIZE 0x81C0u               /* a garage record (ours: pooled beside the work area) */
#define REC_FLAGS 0x0u                    /* bit 31 used, bit 30 a parts machine */
#define REC_MACHINE 0x5u                  /* fn_1_7F254's kind: the machine id */
#define REC_EMBLEMS 0x7u                  /* 0: no emblem work (fn_1_82C70) */
#define REC_SLOT 0x20u                    /* slot 0; slot n at + n x REC_SLOT_SIZE */
#define REC_SLOT_SIZE 0x2060u
#define REC_STOCK 0x81A0u                 /* a stock machine's id */
#define REC_PARTS 0x81A4u                 /* the three part entries (id byte, colour word), 8 bytes each */
#define SLOT_PART 0x0u                    /* 0 the body (a parts machine: 1 cockpit, 2 booster) */
#define SLOT_FLAGS 0x4u
#define SLOT_ROT_X 0x8u
#define SLOT_ROT_Y 0xAu
#define SLOT_EYE 0x28u
#define SLOT_TARGET 0x34u
#define SLOT_W 0x40u
#define SLOT_H 0x44u
#define SLOT_PICTURE 0x60u
#define LEVELS 7u                         /* the shells of detail levels 0, 1 and 2 (fn_1_80F80's mask) */
#define WORK_COUNT_GAME 4                 /* fn_1_82C70's count: the record's four slots */
_Static_assert(REC_SLOT + EMBLEM_SLOTS * REC_SLOT_SIZE <= REC_STOCK, "the four slots lie before the parts");

/* the paste editor's first placement (customize.rel fn_3_106FC) */
#define PASTE_ROT_X 0x3FFF
#define PASTE_EYE_Z 5.0f
#define PASTE_SIZE 0.35f

static struct {
    emblem_set set[EMBLEM_SEATS];         /* host memory: copied into the seat's record at the race's set-up */
    uint8_t has[EMBLEM_SEATS];
    int own;                              /* the player's seat, -1 none */
    int hide;                             /* Options: the others' hidden */
    uint8_t own_pic[EMBLEM_BYTES];
    int own_has;
} S = {.own = -1};

static struct {
    uint32_t work[EMBLEM_SEATS];          /* pooled work areas (presentation memory) */
    uint32_t rec[EMBLEM_SEATS];           /* pooled garage records (presentation memory: the game's code reads them) */
    uint32_t car[EMBLEM_SEATS];           /* this race's car objects set up, 0 none */
    uint8_t ready[EMBLEM_SEATS];          /* ... and passed fn_1_FD844 (drawn) */
    uint32_t lead;                        /* the work area of the one task (menu_emblems_task), 0 none */
    uint32_t objects;                     /* the race's car objects then */
    int active;                           /* seats set up this race */
    inst_ref own;                         /* that race (the shells' archive slots, the task: its tables) */
    /* the demo's followed seat changed in the running race (menu_emblems_demo_set) */
    uint8_t pend[EMBLEM_SEATS];           /* its record made again: the depth pictures at the task's next run */
    inst_ref manager;                     /* the race's car manager (the task registered there when none was) */
    uint32_t drivers;
    int demo;                             /* the race is the menu's demo */
    uint32_t stack;                       /* our own stack for the game's calls in a running race (presentation memory) */
    struct { uint32_t shells; uint64_t after; int parts; inst_ref own; } grave[4];   /* shells taken off a car, freed
                                          * once Aurora has decoded past their last picture (gfx_fence) */
} U;

/* ---- the save file ---- */
#define GCI_ENTRY 0x40u
#define EMBLEM_SAVE 0x6000u               /* 0x2060 + 0x2000 rounded up to blocks: 3 */
#define EMBLEM_KIND 4u                    /* main.rel's file kinds (.rodata 0x4AE0): 4 the emblem file, type 0x0152 */
#define EMBLEM_VERSION 1u
#define EMBLEM_PAYLOAD 0x2060u

int emblem_gci_check(const uint8_t *f, size_t size, uint8_t pic[EMBLEM_BYTES], char *why, size_t n)
{
    if (progress_gci_check(f, size, "fze", EMBLEM_SAVE, EMBLEM_KIND, EMBLEM_VERSION, "emblem file", why, n) != 0)
        return -1;
    memcpy(pic, f + GCI_ENTRY + EMBLEM_PAYLOAD, EMBLEM_BYTES);
    return 0;
}

int emblem_gci_read(const char *path, uint8_t pic[EMBLEM_BYTES], char *why, size_t n)
{
    static uint8_t buf[GCI_ENTRY + EMBLEM_SAVE + 1];
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(why, n, "The file %s cannot be read.", path);
        return -1;
    }
    const size_t got = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return emblem_gci_check(buf, got, pic, why, n);
}

/* ---- base64 ---- */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_value(char ch)
{
    const char *p = ch ? strchr(B64, ch) : NULL;
    return p ? (int)(p - B64) : -1;
}

int emblem_b64_decode(const char *t, size_t len, uint8_t pic[EMBLEM_BYTES])
{
    /* 8192 = 3 x 2730 + 2: 2730 whole groups, then one of two bytes and one '=' */
    if (!t || len != EMBLEM_TEXT || t[len - 1] != '=' || t[len - 2] == '=')
        return -1;
    size_t o = 0;
    for (size_t i = 0; i < len; i += 4) {
        const int last = i + 4 == len;
        int v[4];
        for (int k = 0; k < 4; k++)
            v[k] = last && k == 3 ? 0 : b64_value(t[i + k]);
        if (v[0] < 0 || v[1] < 0 || v[2] < 0 || v[3] < 0)
            return -1;
        if (last && (v[2] & 3))           /* the last group's unused bits are 0 (the one encoding of the bytes) */
            return -1;
        const uint32_t w = (uint32_t)v[0] << 18 | (uint32_t)v[1] << 12 | (uint32_t)v[2] << 6 | (uint32_t)v[3];
        pic[o++] = (uint8_t)(w >> 16), pic[o++] = (uint8_t)(w >> 8);
        if (!last)
            pic[o++] = (uint8_t)w;
    }
    return o == EMBLEM_BYTES ? 0 : -1;
}

/* ---- the player's own ---- */

static char s_data_dir[1024];
const char *emblem_data_dir(void) { return s_data_dir; }

int emblem_own_open(const char *dir, const char *import_path)
{
    char path[1100], why[256];
    S.own_has = 0;
    snprintf(s_data_dir, sizeof s_data_dir, "%s", dir ? dir : "");
    if (dir && *dir)
        snprintf(path, sizeof path, "%s/" EMBLEM_OWN_FILE, dir);   /* (dir: the Emblems folder, app_paths.h) */
    else
        path[0] = 0;
    if (import_path && *import_path) {
        static uint8_t buf[GCI_ENTRY + EMBLEM_SAVE + 1];
        FILE *f = fopen(import_path, "rb");
        size_t got = 0;
        if (f) {
            got = fread(buf, 1, sizeof buf, f);
            fclose(f);
        }
        if (!f)
            fprintf(stderr, "emblem: --import-emblem %s refused: the file cannot be read\n", import_path);
        else if (emblem_gci_check(buf, got, S.own_pic, why, sizeof why) != 0)
            fprintf(stderr, "emblem: --import-emblem %s refused: %s\n", import_path, why);
        else {
            S.own_has = 1;
            if (path[0]) {             /* kept as it came, beside and moved over (a reader never sees half a file) */
                char tmp[1110];
                app_paths_make_dirs(dir);
                snprintf(tmp, sizeof tmp, "%s.tmp", path);
                FILE *o = fopen(tmp, "wb");
                int ok = o && fwrite(buf, 1, got, o) == got;
                ok = o && fclose(o) == 0 && ok;
#ifdef _WIN32
                if (ok)
                    remove(path);
#endif
                if (!ok || rename(tmp, path) != 0) {
                    remove(tmp);
                    fprintf(stderr, "emblem: the emblem is used, but %s cannot be written\n", path);
                }
            }
            fprintf(stderr, "emblem: --import-emblem %s taken as the player's emblem\n", import_path);
            return 1;
        }
    }
    if (path[0]) {
        FILE *f = fopen(path, "rb");
        if (f) {
            fclose(f);
            if (emblem_gci_read(path, S.own_pic, why, sizeof why) == 0) {
                S.own_has = 1;
                fprintf(stderr, "emblem: the player's emblem %s\n", path);
            }
            else
                fprintf(stderr, "emblem: %s is not used: %s\n", path, why);
        }
    }
    return S.own_has;
}

const uint8_t *emblem_own(void) { return S.own_has ? S.own_pic : NULL; }

/* ---- the race's seats ---- */
void emblem_race_clear(void)
{
    memset(S.has, 0, sizeof S.has);
    S.own = -1;
}

void emblem_race_seat(int seat, const uint8_t pic[EMBLEM_BYTES])
{
    if (seat < 0 || seat >= EMBLEM_SEATS || !pic)
        return;
    memset(&S.set[seat], 0, sizeof S.set[seat]);
    emblem_slot_default(&S.set[seat].slot[0], pic, 0);
    S.has[seat] = 1;
}

void emblem_race_seat_slot(int seat, int slot, const int32_t place[4], const float target[3], const uint8_t pic[EMBLEM_BYTES])
{
    if (seat < 0 || seat >= EMBLEM_SEATS || slot < 0 || slot >= EMBLEM_SLOTS || !place || !target || !pic)
        return;
    if (!S.has[seat])
        memset(&S.set[seat], 0, sizeof S.set[seat]);
    emblem_slot *s = &S.set[seat].slot[slot];
    memset(s, 0, sizeof *s);
    s->used = 1, s->part = (uint8_t)(place[0] < 0 || place[0] > 255 ? 255 : place[0]), s->flip = place[1] != 0;
    s->tilt = (int16_t)(place[2] < -32768 || place[2] > 32767 ? 0 : place[2]);   /* (0 is under EMBLEM_TILT_MIN: refused at the set-up) */
    s->turn = (int16_t)place[3];
    s->x = target[0], s->y = target[1], s->size = target[2];
    memcpy(s->pic, pic, EMBLEM_BYTES);
    S.has[seat] = 1;
}

void emblem_race_seat_set(int seat, const emblem_set *set)
{
    if (seat < 0 || seat >= EMBLEM_SEATS || !set)
        return;
    S.set[seat] = *set;
    S.has[seat] = emblem_set_used(set) > 0;
}

/* ---- four slots ---- */
#define PASTE_TARGET 0.0f

void emblem_slot_default(emblem_slot *s, const uint8_t pic[EMBLEM_BYTES], int part)
{
    memset(s, 0, sizeof *s - EMBLEM_BYTES);
    s->used = 1;
    s->part = (uint8_t)part;
    s->tilt = PASTE_ROT_X;
    s->turn = 0;
    s->x = s->y = PASTE_TARGET;
    s->size = PASTE_SIZE;
    if (pic)
        memcpy(s->pic, pic, EMBLEM_BYTES);
}

int emblem_set_used(const emblem_set *set)
{
    int n = 0;
    for (int i = 0; i < EMBLEM_SLOTS; i++)
        n += set->slot[i].used != 0;
    return n;
}

#define MACHINE_FIRE_STINGRAY 4
#define MACHINE_RAINBOW_PHOENIX 40
#define MACHINES 41
#define MACHINE_PARTS 0x32
int emblem_part_count(int machine, int parts_machine)
{
    if (parts_machine)
        return 3;
    return machine == MACHINE_FIRE_STINGRAY ? 2 : machine == MACHINE_RAINBOW_PHOENIX ? 3 : 1;
}

/* customize.rel's two box tables (fn_3_12E4C), read once from the player's disc into the host: .data 0x1EEC, 44 rows
 * of 0x20 bytes (two floats, then the low and high corners) by machine (rows 41 and 42 Rainbow Phoenix's two parts
 * through its row 40 + 8 + part x 0x20, row 43 Fire Stingray's second), and .data 0x246C, 75 rows by part id */
#define REL_DATA_SECTION 5
#define BOX_STOCK_AT 0x1EECu
#define BOX_STOCK_ROWS 44
#define BOX_PARTS_AT 0x246Cu
#define BOX_PARTS_ROWS 75
#define BOX_FIRE_SECOND 43
static struct {
    int tried, ok;
    float stock[BOX_STOCK_ROWS][6];
    float parts[BOX_PARTS_ROWS][6];
} B;

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float bef(const uint8_t *p)
{
    const uint32_t v = be32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static int box_load(void)
{
    if (B.tried || !menu_game_file)
        return B.ok;
    B.tried = 1;
    uint32_t n = 0;
    uint8_t *rel = menu_game_file("/fze.customize.rel", &n);
    if (rel && n >= 0x14) {
        const uint32_t count = be32(rel + 0xC), info = be32(rel + 0x10);
        if (count > REL_DATA_SECTION && info + 8u * (REL_DATA_SECTION + 1) <= n) {
            const uint32_t at = be32(rel + info + 8u * REL_DATA_SECTION) & ~1u;
            const uint32_t size = be32(rel + info + 8u * REL_DATA_SECTION + 4);
            if (at && at + size <= n && BOX_PARTS_AT + 0x20u * BOX_PARTS_ROWS <= size) {
                for (int r = 0; r < BOX_STOCK_ROWS; r++)
                    for (int k = 0; k < 6; k++)
                        B.stock[r][k] = bef(rel + at + BOX_STOCK_AT + 0x20u * (uint32_t)r + 8u + 4u * (uint32_t)k);
                for (int r = 0; r < BOX_PARTS_ROWS; r++)
                    for (int k = 0; k < 6; k++)
                        B.parts[r][k] = bef(rel + at + BOX_PARTS_AT + 0x20u * (uint32_t)r + 8u + 4u * (uint32_t)k);
                B.ok = 1;
            }
        }
    }
    free(rel);
    if (!B.ok)
        fprintf(stderr, "emblem: the disc's customize module has no part boxes: placements are not checked\n");
    return B.ok;
}

int emblem_part_box(int machine, int parts_machine, int part, const uint8_t part_ids[3], float lo[3], float hi[3])
{
    if (!box_load() || part < 0 || part >= emblem_part_count(machine, parts_machine))
        return -1;
    const float *row;
    if (parts_machine) {
        if (!part_ids || part_ids[part] >= BOX_PARTS_ROWS)
            return -1;
        row = B.parts[part_ids[part]];
    } else if (machine < 0 || machine >= MACHINES)
        return -1;
    else if (machine == MACHINE_RAINBOW_PHOENIX)
        row = B.stock[MACHINE_RAINBOW_PHOENIX + part];         /* fn_3_12E4C's SpecialData: +0x508 + part x 0x20 */
    else if (machine == MACHINE_FIRE_STINGRAY && part != 0)
        row = B.stock[BOX_FIRE_SECOND];
    else
        row = B.stock[machine];
    memcpy(lo, row, 12), memcpy(hi, row + 3, 12);
    return 0;
}

/* fn_3_11A38's matrix: mtxA = identity, rotated about y by the turn, then about x by the tilt (mathutil's angles:
 * 0x10000 a full turn) */
static void turn_tilt(int16_t turn, int16_t tilt, float m[3][3])
{
    const double a = turn * (6.283185307179586 / 65536.0), b = tilt * (6.283185307179586 / 65536.0);
    const float cy = (float)cos(a), sy = (float)sin(a), cx = (float)cos(b), sx = (float)sin(b);
    /* Ry x Rx, Ry = [c 0 s; 0 1 0; -s 0 c], Rx = [1 0 0; 0 c -s; 0 s c] (ppc_mtx.c's rotate_y, rotate_x) */
    m[0][0] = cy, m[0][1] = sy * sx, m[0][2] = sy * cx;
    m[1][0] = 0, m[1][1] = cx, m[1][2] = -sx;
    m[2][0] = -sy, m[2][1] = cy * sx, m[2][2] = cy * cx;
}

void emblem_slot_point(const emblem_slot *s, float out[3])
{
    float m[3][3];
    turn_tilt(s->turn, s->tilt, m);
    for (int i = 0; i < 3; i++)
        out[i] = m[i][0] * s->x + m[i][1] * s->y;
}

void emblem_slot_clamp(emblem_slot *s, const float lo[3], const float hi[3])
{
    float m[3][3], p[3];
    turn_tilt(s->turn, s->tilt, m);
    for (int i = 0; i < 3; i++) {
        p[i] = m[i][0] * s->x + m[i][1] * s->y;
        p[i] = p[i] < lo[i] ? lo[i] : p[i] > hi[i] ? hi[i] : p[i];
    }
    /* back by the transpose (fn_8006E250: a point into mtxA's frame), the depth (z) dropped */
    s->x = m[0][0] * p[0] + m[1][0] * p[1] + m[2][0] * p[2];
    s->y = m[0][1] * p[0] + m[1][1] * p[1] + m[2][1] * p[2];
}

int emblem_slot_check(const emblem_slot *s, int machine, int parts_machine, const uint8_t part_ids[3], char *why,
                      size_t n)
{
    if (!s->used)
        return 0;
    const int parts = emblem_part_count(machine, parts_machine);
    if (s->part >= parts) {
        snprintf(why, n, "it is on part %d, and the machine has %d", s->part + 1, parts);
        return -1;
    }
    if (s->tilt < EMBLEM_TILT_MIN || s->tilt > EMBLEM_TILT_MAX) {
        snprintf(why, n, "its tilt is outside 11.25 to 90 degrees");
        return -1;
    }
    if (!isfinite(s->x) || !isfinite(s->y) || !isfinite(s->size)) {
        snprintf(why, n, "its placement is not a number");
        return -1;
    }
    if (!(s->size >= EMBLEM_SIZE_MIN - 1e-6f && s->size <= EMBLEM_SIZE_MAX + 1e-6f)) {
        snprintf(why, n, "its size is outside 0.05 to 0.35");
        return -1;
    }
    float lo[3], hi[3], p[3];
    if (emblem_part_box(machine, parts_machine, s->part, part_ids, lo, hi) != 0) {
        if (!B.ok)
            return 0;                     /* (no table on this disc: logged once) */
        snprintf(why, n, "its part has no box");
        return -1;
    }
    emblem_slot_point(s, p);
    for (int i = 0; i < 3; i++)
        if (p[i] < lo[i] - EMBLEM_BOX_MARGIN || p[i] > hi[i] + EMBLEM_BOX_MARGIN) {
            snprintf(why, n, "it aims outside its part");
            return -1;
        }
    return 0;
}

static uint32_t texel_at(int x, int y) { return (uint32_t)(((x >> 2) + (y >> 2) * 16) * 32 + ((x & 3) + (y & 3) * 4) * 2); }
void emblem_pic_flip(const uint8_t in[EMBLEM_BYTES], uint8_t out[EMBLEM_BYTES])
{
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            memcpy(out + texel_at(x, y), in + texel_at(63 - x, y), 2);
}

/* The outer ring of texels made clear, as the game's drawing editor leaves it (customize.rel fn_3_16FD0: rows 0 and 63
 * and columns 0 and 63 put clear after a shape is drawn; each of the disc's 85 pictures has it clear). The emblem's
 * draw depends on it: fn_1_FD844 makes each slot's texture with GX_CLAMP both ways, and the shell it is drawn on is the
 * machine's whole part, so past the picture's square every fragment takes the nearest edge texel. A picture with a
 * coloured edge (one drawn or fitted here, or made elsewhere) painted its edge colour over the whole part. */
void emblem_pic_ring_clear(uint8_t pic[EMBLEM_BYTES])
{
    for (int i = 0; i < 64; i++) {
        memset(pic + texel_at(i, 0), 0, 2), memset(pic + texel_at(i, 63), 0, 2);
        memset(pic + texel_at(0, i), 0, 2), memset(pic + texel_at(63, i), 0, 2);
    }
}

void emblem_race_own(int seat) { S.own = seat; }
void emblem_show_others(int on) { S.hide = !on; }

/* tests: EMBLEM_TEST_GCI=FILE puts that emblem on the seats EMBLEM_TEST_SEATS names ("0,3,7", or "all"; default all)
 * of every race (the demo's too); FILE;FILE2;... gives race n (counted from the program's start) the n-th file, round
 * (a race after a race with another picture: the pooled work areas rewritten); EMBLEM_TEST_OWN=N the player's seat for
 * the hide switch */
#define TEST_FILES 4
static void test_seats(void)
{
    const char *g = getenv("EMBLEM_TEST_GCI");
    if (!g || !*g)
        return;
    static uint8_t pics[TEST_FILES][EMBLEM_BYTES];
    static int nfiles = -1, races;
    if (nfiles < 0) {
        nfiles = 0;
        for (const char *p = g; *p && nfiles < TEST_FILES;) {
            const char *end = strchr(p, ';');
            const size_t n = end ? (size_t)(end - p) : strlen(p);
            char path[1024], why[256];
            if (n > 0 && n < sizeof path) {
                memcpy(path, p, n), path[n] = 0;
                if (emblem_gci_read(path, pics[nfiles], why, sizeof why) == 0)
                    nfiles++;
                else
                    fprintf(stderr, "emblem: EMBLEM_TEST_GCI %s refused: %s\n", path, why);
            }
            p = end ? end + 1 : p + n;
        }
    }
    if (nfiles == 0)
        return;
    /* EMBLEM_TEST_SLOTS=N (1-4, default 1): N slots each, the n-th race's file in slot 0, the next files after it: the
     * paste default, then the two sides at 45 degrees (the second flipped), then a smaller one further back */
    static emblem_set set;
    const char *ns = getenv("EMBLEM_TEST_SLOTS");
    const int nslots = ns && *ns ? (atoi(ns) < 1 ? 1 : atoi(ns) > EMBLEM_SLOTS ? EMBLEM_SLOTS : atoi(ns)) : 1;
    static const struct { int16_t tilt, turn; float y, size; uint8_t flip; } place[EMBLEM_SLOTS] = {
        {PASTE_ROT_X, 0, 0.0f, PASTE_SIZE, 0}, {0x2000, 0x4000, 0.0f, 0.25f, 0},
        {0x2000, (int16_t)0xC000, 0.0f, 0.25f, 1}, {PASTE_ROT_X, 0, -1.0f, 0.2f, 0}};
    memset(&set, 0, sizeof set);
    for (int k = 0; k < nslots; k++) {
        emblem_slot *sl = &set.slot[k];
        emblem_slot_default(sl, pics[(races + k) % nfiles], 0);
        sl->tilt = place[k].tilt, sl->turn = place[k].turn, sl->y = place[k].y, sl->size = place[k].size;
        sl->flip = place[k].flip;
    }
    races++;
    const char *s = getenv("EMBLEM_TEST_SEATS");
    if (!s || !*s || !strcmp(s, "all"))
        for (int i = 0; i < EMBLEM_SEATS; i++)
            emblem_race_seat_set(i, &set);
    else
        for (const char *p = s; *p;) {
            char *end;
            const long v = strtol(p, &end, 10);
            if (end == p)
                break;
            emblem_race_seat_set((int)v, &set);
            p = *end == ',' ? end + 1 : end;
        }
    const char *o = getenv("EMBLEM_TEST_OWN");
    if (o && *o)
        S.own = atoi(o);
}

static void put_f(uint32_t a, float v) { sim_sf(a, v); }

/* the seat's garage record (ours) at `rec`, as the game's would be for its machine with the seat's slots pasted: each
 * used slot checked against the machine (emblem_slot_check), a refused one left off and logged. The slots written, or
 * -1 when the seat's parts cannot be named */
int emblem_record_fill(uint32_t rec, int machine, int parts, const uint8_t entries[24], const emblem_set *set,
                       const char *whose)
{
    static uint8_t flipped[EMBLEM_BYTES];
    memset(sim_host(rec), 0, RECORD_SIZE);
    uint8_t ids[3] = {0};
    if (parts) {
        if (!entries)
            return -1;
        memcpy(sim_host(rec + REC_PARTS), entries, 24);   /* a race block's entry is a record's three entries */
        for (int k = 0; k < 3; k++)
            ids[k] = entries[8 * k];
    }
    sim_s32(rec + REC_FLAGS, parts ? 0xC0000000u : 0x80000000u);
    sim_s8(rec + REC_MACHINE, (uint8_t)machine);
    sim_s8(rec + REC_STOCK, (uint8_t)machine);
    int n = 0;
    for (int i = 0; i < EMBLEM_SLOTS; i++) {
        const emblem_slot *sl = &set->slot[i];
        if (!sl->used)
            continue;
        char why[96];
        if (emblem_slot_check(sl, machine, parts, ids, why, sizeof why) != 0) {
            fprintf(stderr, "emblem: %s emblem %d left off: %s\n", whose, i + 1, why);
            continue;
        }
        const uint32_t s = rec + REC_SLOT + (uint32_t)n * REC_SLOT_SIZE;
        sim_s16(s + SLOT_PART, sl->part);
        sim_s32(s + SLOT_FLAGS, 0x80000000u);
        sim_s16(s + SLOT_ROT_X, (uint16_t)sl->tilt);
        sim_s16(s + SLOT_ROT_Y, (uint16_t)sl->turn);
        put_f(s + SLOT_EYE, sl->x), put_f(s + SLOT_EYE + 4, sl->y), put_f(s + SLOT_EYE + 8, PASTE_EYE_Z);
        put_f(s + SLOT_TARGET, sl->x), put_f(s + SLOT_TARGET + 4, sl->y), put_f(s + SLOT_TARGET + 8, 0.0f);
        put_f(s + SLOT_W, sl->size), put_f(s + SLOT_H, sl->size);
        const uint8_t *pic = sl->pic;
        if (sl->flip)
            emblem_pic_flip(sl->pic, flipped), pic = flipped;
        memcpy(sim_host(s + SLOT_PICTURE), pic, EMBLEM_BYTES);
        emblem_pic_ring_clear(sim_host(s + SLOT_PICTURE));   /* (any picture: another player's, a file from elsewhere) */
        n++;
    }
    sim_s8(rec + REC_EMBLEMS, (uint8_t)n);        /* fn_3_113AC's count of the used slots */
    gfx_mem_written(rec, RECORD_SIZE);
    return n;
}

/* the seat's garage record (ours) at `rec`, as the game's would be for its machine with the seat's slots pasted (each
 * used slot checked against the machine, a refused one left off and logged). The slots written, or -1 when the seat's
 * parts cannot be named */
static int make_record(uint32_t rec, uint32_t obj, int seat, const emblem_set *set)
{
    const int parts = (sim_g32(obj + CAR_FLAGS) & CAR_PARTS) != 0;
    const uint8_t *entry = parts ? sim_rule_custom_entry(seat) : NULL;
    if (parts && !entry)
        return -1;
    char whose[24];
    snprintf(whose, sizeof whose, "seat %d's", seat);
    return emblem_record_fill(rec, sim_g8(obj + CAR_MACHINE), parts, entry ? entry + 4 : NULL, set, whose);
}

/* ---- the GPU's FIFO ----
 * The race's load writes all of its commands, the first frame's draws among them, into one unlinked FIFO; thirty
 * depth passes and the first frame's thirty emblems overran it (the draw-done lost, the game reset by its GPU
 * watchdog). gfx_fifo_catch_up (gfx_frame.c) runs the GPU over it, in order, after each depth pass and before the
 * first frame's draws: only the time the GPU reads the game's commands moves. */
#define FIFO_SIZE 0x08u
/* fn_1_FD844's test of the car (its model at the level it draws the body's depth from is loaded), at `level` */
static int level_loaded(uint32_t obj, int level)
{
    if (sim_g32(obj + CAR_FLAGS) & CAR_PARTS) {
        const uint32_t table = sim_g32(obj + CAR_PARTS_TABLE);
        if (!table)
            return 0;
        for (uint32_t j = 0; j < 3; j++)
            if (!sim_g32(table + ((uint32_t)level << 2) + j * 0x360 + 0x344))
                return 0;
        return 1;
    }
    return sim_g32(obj + CAR_ELEMS + (uint32_t)level * 12) != 0;
}

/* the level fn_1_82C70 gives (0 with one player, else 1: a player's car has those); a CPU's car, which has only its
 * lower levels loaded, the first it has (the depth pass only: the draw sets the level it draws, fn_1_870BC) */
static int setup_level(uint32_t obj, uint32_t drivers)
{
    const int want = drivers == 1 ? 0 : 1;
    if (level_loaded(obj, want))
        return want;
    for (int l = 0; l < 7; l++)
        if (level_loaded(obj, l))
            return l;
    return want;
}

/* net_lobby.h: a seat whose player's emblems this player hid during the race (Social's HIDE EMBLEMS, REPORT) is no
 * longer drawn; weak: a program without the link has none */
__attribute__((weak)) int app_lobby_seat_emblems_hidden(int seat);

static void project_pending(void);
int menu_emblems_task(void *work)
{
    static int inside;
    if (getenv("EMBLEM_TRACE")) {
        static uint32_t said_lead, said_other;
        if (U.lead && SIM_A(work) == U.lead && said_lead != U.lead)
            fprintf(stderr, "emblem: the task of lead %08X runs\n", U.lead), said_lead = U.lead;
        if (SIM_A(work) != U.lead && said_other != SIM_A(work))
            fprintf(stderr, "emblem: a task of work %08X runs (lead %08X)\n", SIM_A(work), U.lead), said_other = SIM_A(work);
    }
    if (inside || !U.lead || SIM_A(work) != U.lead)
        return 0;
    if (!inst_ref_mine(U.own))
        return 1;                         /* (a race still drawn after another's set-up took the pooled work area: a
                                           * course switch's fade, the demo before a race of the menu's: nothing) */
    inside = 1;
    gfx_fifo_catch_up(sim_g32(fn_80032360() + FIFO_SIZE) / 2);   /* a FIFO more than half full (the race's first frame) */
    project_pending();
    int drew = 0;
    for (int seat = 0; seat < EMBLEM_SEATS; seat++)
        if (U.car[seat] && U.ready[seat] && !(seat != S.own && app_lobby_seat_emblems_hidden && app_lobby_seat_emblems_hidden(seat))) {
            const int marked = sim_rule_mark_car(U.car[seat]);   /* (its machine's body mark: sim_rules_picture.c mark_car) */
            fn_1_FCFA4(sim_host(U.work[seat])), drew++;
            if (marked)
                sim_rule_mark_end();
        }
    static int drew_was = -1;
    if (drew != drew_was && getenv("EMBLEM_TRACE"))
        fprintf(stderr, "emblem: the task draws %d seats' emblems\n", drew);
    drew_was = drew;
    inside = 0;
    return 1;
}

int menu_emblems_seats(void) { return U.active ? EMBLEM_SEATS : 4; }

/* app_races.c: 1 while a background race runs (a course switch's next race, loading behind the shown one); weak: a
 * program without it has one race */
__attribute__((weak)) int app_races_background(void);
__attribute__((weak)) int app_races_on_runner(void);

/* A race whose cars are made while it is still a background race (a replay that readies itself to its GO behind the
 * demo, a race of the lobby held to its gate there: app_races.h): the set-up's words are kept, and its emblems are set
 * up in its first frame as the shown race (menu_emblems_shown, from the mode hook: the same place in a frame as the
 * cars' set-up). The work areas, the task and the pictures drawn here are the shown race's, so not before. The words are
 * the thread's (a race never moves between threads: the course switch's race on a thread of its own, APP_RACE_THREAD=1,
 * keeps them there while it loads beside the shown race and reads them back on the same thread once it shows the race) */
static __thread struct {
    inst_ref manager;                     /* that race's car manager (its own instance's) */
    uint32_t count, drivers;
    int on;
} L;

void menu_emblems_shown(void)
{
    if ((app_races_background && app_races_background()) || !L.on || !inst_ref_mine(L.manager))   /* (L: this thread's) */
        return;
    L.on = 0;
    menu_emblems_setup(sim_host(L.manager.guest), L.count, L.drivers);
}

/* the seat's record, work area and shells on car `obj` (each used slot checked against its machine), as fn_1_82C70
 * sets a player's up (its MD_GAME branch), but for the mode and the count (above). `now`: the depth pictures at once
 * (the race's set-up), else at the task's next run (a running race: menu_emblems_task). The shells a car has from us
 * are kept (the machine is the same). 0 made, else the refusal: 1 memory, 2 parts or none left, 3 models, 4 the
 * game's check; *slots the emblems written */
__attribute__((weak)) void app_races_picture_asked(void);   /* app_races.h: no full cover until it is drawn */
static int seat_make(uint32_t obj, int seat, uint32_t drivers, int now, int *slots)
{
    *slots = 0;
    if (!U.work[seat])
        U.work[seat] = pres_alloc(WORK_SIZE);
    if (!U.rec[seat])
        U.rec[seat] = pres_alloc(RECORD_SIZE);
    const uint32_t w = U.work[seat], rec = U.rec[seat];
    if (!w || !rec)
        return 1;
    U.ready[seat] = 0, U.pend[seat] = 0;
    fn_1_FC4E0(sim_host(w), 1);
    *slots = make_record(rec, obj, seat, &S.set[seat]);
    if (*slots <= 0) {
        gfx_mem_written(w, WORK_SIZE);
        return 2;
    }
    sim_s32(w + WORK_PRE, 0);
    sim_s32(w + WORK_DEPTH, SIM_FA(fn_1_FDC00));
    sim_s32(w + WORK_DRAW, SIM_FA(fn_1_FDD7C));
    sim_s32(w + WORK_TEST, SIM_FA(fn_1_FDB40));
    sim_s8(w + WORK_COUNT, WORK_COUNT_GAME);
    sim_s32(w + WORK_CAR, obj);
    sim_sf(w + WORK_ALPHA, 1.0f);
    sim_s32(w + WORK_MODE, 0x20000000u);
    if (now)
        sim_s16(obj + CAR_LEVEL, (int16_t)setup_level(obj, drivers));
    gfx_mem_written(w, WORK_SIZE);
    if (!sim_g32(obj + CAR_SHELLS)) {
        pres_enter();
        void *shells = fn_1_7F254(sim_host(rec), sim_host(LEVELS));
        pres_leave();
        sim_s32(obj + CAR_SHELLS, SIM_A(shells));
        gfx_mem_written(obj + CAR_SHELLS, 4);
        if (!shells)
            return 3;
    }
    if (!U.car[seat])
        U.active++;                       /* (fn_1_FD844's per-frame test passes our seats from here) */
    U.car[seat] = obj;
    if (!now) {
        U.pend[seat] = 1;
        return 0;
    }
    menu_emblems_depth_wait(1);           /* (drawn once, read every frame after: project_call's note) */
    const int drawn = fn_1_FD844(sim_host(rec), sim_host(w));
    menu_emblems_depth_wait(0);
    gfx_fifo_catch_up(0);
    if (!drawn)
        return 4;
    U.ready[seat] = 1;
    /* the depth pictures are copied once and read every frame after: the frame they are drawn in is never under a full
     * cover (a race set up as it is shown, under the menu's page: its emblems were drawn nowhere) */
    if (app_races_picture_asked)
        app_races_picture_asked();
    return 0;
}

/* the one task for them all, the lead seat's (menu_emblems_task): the car manager's task pool is the game's fixed one */
static void lead_task(uint32_t manager)
{
    U.lead = 0;
    for (int seat = 0; seat < EMBLEM_SEATS && !U.lead; seat++)
        if (U.car[seat] && (U.ready[seat] || U.pend[seat]))
            U.lead = U.work[seat];
    if (U.lead) {
        const uint32_t was = fn_1_435C(manager);
        fn_1_FE004();
        if (fn_1_3F8C(TASK_NAME, SIM_FA(fn_1_FCFA4), U.lead, TASK_PRIORITY) == -1) {
            fprintf(stderr, "emblem: the car manager has no free task: no emblems this race\n");
            U.lead = 0;
        }
        fn_1_435C(was);
    }
}

/* menu_garage.c: the demo's followed seat and the emblems of the build it races (-1 none); app_step.c: the running race
 * is the menu's demo; app_core.cpp: a race of the menu's (the lobby's, a replay, a Solo or Practice race). Weak: a
 * program without them has no demo */
__attribute__((weak)) int menu_demo_emblems(emblem_set *set);
__attribute__((weak)) int app_step_demo_on(void);
__attribute__((weak)) int app_core_menu_race(void);
static int demo_race(void)
{
    return app_step_demo_on && app_step_demo_on() && !(app_core_menu_race && app_core_menu_race()) && menu_demo_emblems;
}

void menu_emblems_setup(void *manager, uint32_t count, uint32_t drivers)
{
    /* a background race's set-up: nothing of ours yet (the work areas and the task here are the shown race's): at its
     * first frame shown (above) */
    if (app_races_on_runner && app_races_on_runner())
        return;   /* (a view on its runner: never shown, so never the race the set-up waits for, DESIGN.md piece B. The course
                   * switch's race on its own thread is a background race there: its words kept below, on its thread) */
    if (app_races_background && app_races_background()) {
        L.manager = inst_ref_here(SIM_A(manager)), L.count = count, L.drivers = drivers, L.on = 1;
        return;
    }
    L.on = 0;
    U.active = 0;
    U.lead = 0;
    U.demo = 0, U.objects = 0;
    memset(U.car, 0, sizeof U.car);
    memset(U.ready, 0, sizeof U.ready);
    memset(U.pend, 0, sizeof U.pend);
    if ((int16_t)sim_g16(MODE) != MD_GAME)
        return;
    /* the demo's followed seat wears the emblems of the build it races, as a race of the menu's gives the player's seat
     * (emblem_race_player); changed in the running race by menu_emblems_demo_set */
    if (demo_race()) {
        static emblem_set ds;
        const int seat = menu_demo_emblems(&ds);
        if (seat >= 0 && seat < EMBLEM_SEATS) {
            emblem_race_seat_set(seat, &ds);
            fprintf(stderr, "emblem: the demo's followed seat %d wears its build's %d emblems\n", seat, emblem_set_used(&ds));
        }
        U.demo = 1;
    }
    test_seats();
    const uint32_t objs = sim_g32(CAR_OBJECTS);
    if (objs) {                           /* (kept for a change in the running race: menu_emblems_demo_set) */
        U.objects = objs;
        U.own = inst_ref_here(objs);
        U.manager = inst_ref_here(SIM_A(manager));
        U.drivers = drivers;
    }
    int any = 0;
    for (int i = 0; i < EMBLEM_SEATS; i++)
        any |= S.has[i] && (!S.hide || i == S.own);
    if (!objs || !any)
        return;
    if (pres_mem_init() != 0)
        return;
    const uint32_t before = pres_free_bytes();
    int made = 0, refused = 0, why[4] = {0}, nslots = 0;
    for (uint32_t i = 0; i < count && i < EMBLEM_SEATS; i++) {
        const uint32_t obj = objs + i * CAR_SIZE;
        const int seat = (int16_t)sim_g16(obj + CAR_INDEX);
        if (seat < 0 || seat >= EMBLEM_SEATS || !S.has[seat] || (S.hide && seat != S.own))
            continue;
        if (sim_g32(obj + CAR_SHELLS))
            continue;                     /* the game's own set-up gave this car emblems (a port's record) */
        int slots;
        const int r = seat_make(obj, seat, drivers, 1, &slots);
        nslots += slots > 0 ? slots : 0;
        if (r) {
            refused++, why[r - 1]++;
            continue;
        }
        made++;
    }
    lead_task(SIM_A(manager));
    fprintf(stderr, "emblem: %d seats' emblems set up, %d emblems (%d refused: memory %d, parts or none left %d, models %d, "
            "the game's check %d), presentation heap %u -> %u KiB free\n", made, nslots, refused, why[0], why[1], why[2],
            why[3], before >> 10,
            pres_free_bytes() >> 10);
}

/* ---- the demo's followed seat changed in the running race (menu/README.md "Emblems on the demo's machine") ----
 * Picture only, as at the set-up: our record, work area and shells in presentation memory, the car's shell pointer
 * (+0x3A4, read by drawing and loading code only), the task in the car manager's draw list. The game's calls run on a
 * stack of our own with the locked cache (the matrix library's mtxA, mtxB and stack) put back after, as the Garage's
 * swap: the race's step reads stale stack and the stack's free matrix slots, so neither is left changed for it. */
#define LOCKED_CACHE 0xE0000000u
#define LOCKED_CACHE_SIZE 0x4000u
#define OWN_STACK 0x40000u
static int own_call(void (*fn)(void *), void *arg)
{
    if (!U.stack && !(U.stack = pres_alloc(OWN_STACK)))
        return -1;
    static uint8_t lc[LOCKED_CACHE_SIZE];
    memcpy(lc, sim_host(LOCKED_CACHE), sizeof lc);
    sim_call_on_stack(sim_host((U.stack + OWN_STACK - 64) & ~15u), fn, arg);
    memcpy(sim_host(LOCKED_CACHE), lc, sizeof lc);
    return 0;
}

/* the car whose index is `seat` in the running race (0 none) */
static uint32_t seat_car(int seat)
{
    for (uint32_t i = 0; i < EMBLEM_SEATS; i++) {
        const uint32_t obj = U.objects + i * CAR_SIZE;
        if ((int16_t)sim_g16(obj + CAR_INDEX) == seat)
            return obj;
    }
    return 0;
}

static void shells_free(uint32_t shells, int parts)
{
    pres_enter();                         /* as fn_1_7F658 frees them, from our heap */
    if (parts)
        fn_1_150464(shells);
    else
        fn_1_810E4(shells);
    fn_1_46B4(sim_g32(HEAP_WORD), shells, "menu_emblem.c", __LINE__);
    pres_leave();
}
struct grave_call { int all, freed; };
static void grave_call(void *p)
{
    struct grave_call *c = (struct grave_call *)p;
    for (int i = 0; i < 4; i++) {
        if (!U.grave[i].shells || (!c->all && !gfx_fence_passed(U.grave[i].after)))
            continue;
        if (inst_ref_mine(U.grave[i].own))
            shells_free(U.grave[i].shells, U.grave[i].parts), c->freed++;
        U.grave[i].shells = 0;            /* (another race's: its lease went with it) */
    }
}

/* the seat's shells taken off its car: `how` 0 freed once Aurora is past the pictures that drew them (a machine
 * swapped in the running race: menu_garage.c), 1 freed now (the race's teardown), 2 forgotten (a cut: they go with the
 * race's lease) */
void menu_emblems_seat_off(int seat, int how)
{
    if (seat < 0 || seat >= EMBLEM_SEATS || !U.car[seat] || !U.objects || !inst_ref_mine(U.own))
        return;
    const uint32_t obj = U.car[seat], shells = sim_g32(obj + CAR_SHELLS);
    const int parts = (sim_g32(obj + CAR_FLAGS) & CAR_PARTS) != 0;
    U.ready[seat] = 0, U.pend[seat] = 0;
    if (U.work[seat])
        sim_s32(U.work[seat] + WORK_CAR, 0), sim_s32(U.work[seat] + WORK_SLOT_TEX, 0), sim_s8(U.work[seat] + WORK_COUNT, 0);
    U.car[seat] = 0;
    if (U.active > 0)
        U.active--;
    if (!shells)
        return;
    sim_s32(obj + CAR_SHELLS, 0);
    gfx_mem_written(obj + CAR_SHELLS, 4);
    if (how == 1) {
        shells_free(shells, parts);
    } else if (how == 0) {
        int i = 0;
        while (i < 4 && U.grave[i].shells)
            i++;
        if (i == 4) {                     /* (four waiting and Aurora past none: the oldest freed at once) */
            struct grave_call c = {1, 0};
            own_call(grave_call, &c);
            i = 0;
        }
        U.grave[i].shells = shells, U.grave[i].after = gfx_fence(), U.grave[i].parts = parts, U.grave[i].own = U.own;
    }
    fprintf(stderr, "emblem: seat %d's emblems taken off its car (%s)\n", seat,
            how == 1 ? "freed" : how == 0 ? "freed once drawn past" : "with the race");
}

struct live_call { int seat, r, slots; uint32_t obj; };
static void live_call(void *p)
{
    struct live_call *c = (struct live_call *)p;
    c->r = seat_make(c->obj, c->seat, U.drivers, 0, &c->slots);
    if (!c->r && !U.lead && INST_OK(U.manager, "the emblems' car manager"))
        lead_task(U.manager.guest);
}

void menu_emblems_demo_set(int seat, const emblem_set *set)
{
    if (seat < 0 || seat >= EMBLEM_SEATS || !set || !U.demo || !U.objects || U.objects != sim_g32(CAR_OBJECTS) ||
        !inst_ref_mine(U.own) || (int16_t)sim_g16(MODE) != MD_GAME)
        return;                           /* (no demo race running: its set-up asks menu_demo_emblems) */
    const int used = emblem_set_used(set) > 0;
    if (used == S.has[seat] && (!used || (U.car[seat] && !memcmp(&S.set[seat], set, sizeof *set))))
        return;
    emblem_race_seat_set(seat, set);
    if (!used) {
        if (U.car[seat])
            U.ready[seat] = 0, U.pend[seat] = 0;   /* (its shells kept for the next: drawn no more) */
        fprintf(stderr, "emblem: the demo's followed seat %d wears no emblems now\n", seat);
        return;
    }
    const uint32_t obj = seat_car(seat);
    if (!obj || pres_mem_init() != 0)
        return;
    if (sim_g32(obj + CAR_SHELLS) && U.car[seat] != obj)
        return;                           /* the game's own set-up gave this car emblems */
    struct live_call c = {seat, 0, 0, obj};
    const double t0 = em_wall_s();
    if (own_call(live_call, &c) != 0)
        c.r = 1;
    const double took = em_wall_s() - t0;
    if (app_seam_part)
        app_seam_part("the emblems put on in the running race", took);
    /* the depth pictures are drawn and copied once, in the race's next drawing, and read every frame after: never under
     * a full cover (the Garage's scene over the race: the race's drawing left out, the copies with it, and the emblems
     * compared with a depth picture never made were drawn nowhere) */
    if (!c.r && app_races_picture_asked)
        app_races_picture_asked();
    static const char *const why[] = {"", "no memory", "no slot fits the machine", "no models", ""};
    if (c.r)
        fprintf(stderr, "emblem: the demo's followed seat %d: its %d emblems not put on in the running race (%s)\n", seat,
                emblem_set_used(set), why[c.r]);
    else
        fprintf(stderr, "emblem: the demo's followed seat %d wears %d emblems from its next picture (the running race)%s"
                " [lead %08X car %08X shells %08X] (%.1f ms)\n", seat, c.slots, U.lead ? "" : ", but the car manager has no free task",
                U.lead, U.car[seat], sim_g32(U.car[seat] + CAR_SHELLS), took * 1e3);
}

/* each menu frame: shells taken off a car freed once drawn past */
void menu_emblems_frame(void)
{
    int any = 0;
    for (int i = 0; i < 4; i++)
        any |= U.grave[i].shells && gfx_fence_passed(U.grave[i].after);
    if (any) {
        struct grave_call c = {0, 0};
        own_call(grave_call, &c);
    }
}

/* in the task (the game's draw: the cars just drawn, their models' state set): a record made again in the running race
 * gets its depth pictures, the EFB's 128 x 128 corner they are drawn in put aside and laid back (as the Garage's
 * stand); the car's detail level the depth pass reads as at the set-up, then put back.
 * The depth pass's draws wait for their pipelines (gfx_draws_blocking), here and at the set-up (seat_make): its copy is
 * made once and read every frame after. Aurora leaves a draw out of its frame while its pipeline compiles; the machine's
 * depth draws left out, the copy held the corner's clear, far everywhere, and the emblem's depth test passed on every
 * surface under its projector: through the rear wing, large on the panel below it, until a course switch's set-up made
 * the pictures again. It struck at the program's start: the followed seat's machine swapped in (the Garage) and its
 * emblems projected in the first menu frame, the frame after the start's veil, with that machine's pipelines still
 * compiling (the owner's log: 113 draws left out of it, 16 pipelines missing; the owner, 2026-11-20). A wait of a few
 * ms each, once per change. EMBLEM_PROJECT_NOWAIT=1 (a test): as before */
void menu_emblems_depth_wait(int on)
{
    static int nowait = -1;
    if (nowait < 0)
        nowait = getenv("EMBLEM_PROJECT_NOWAIT") != NULL;
    if (!nowait)
        gfx_draws_blocking(on);
}
static void project_call(void *p)
{
    const int seat = *(int *)p;
    const uint32_t obj = U.car[seat];
    const int16_t level = (int16_t)sim_g16(obj + CAR_LEVEL);
    sim_s16(obj + CAR_LEVEL, (int16_t)setup_level(obj, U.drivers));
    menu_emblems_depth_wait(1);
    U.ready[seat] = fn_1_FD844(sim_host(U.rec[seat]), sim_host(U.work[seat])) != 0;
    menu_emblems_depth_wait(0);
    sim_s16(obj + CAR_LEVEL, level);
}
static void project_pending(void)
{
    for (int seat = 0; seat < EMBLEM_SEATS; seat++) {
        if (!U.pend[seat] || !U.car[seat])
            continue;
        U.pend[seat] = 0;
        uint32_t r[4];
        menu_gx_rect_exact(0, 0, 128, 128, r);
        menu_gx_tile_begin(0, 0, 128, 128);
        menu_gx_rect_aside(r, 0x000000FFu);
        const double t0 = em_wall_s();
        if (own_call(project_call, &seat) != 0)
            U.ready[seat] = 0;
        const double took = em_wall_s() - t0;
        if (app_seam_part)
            app_seam_part("the emblems projected", took);
        menu_gx_rect_back(r);
        menu_gx_tile_end();
        gfx_counts gc;                    /* (the picture it is drawn in: Aurora's frame copies + 1, its "[pipelines] frame") */
        gfx_get_counts(&gc);
        fprintf(stderr, U.ready[seat] ? "emblem: seat %d's emblems projected in the running race (in picture %llu; %.1f ms)\n"
                                      : "emblem: seat %d's emblems: the game's check refused them in the running race (in picture %llu; %.1f ms)\n",
                seat, (unsigned long long)gc.xfb_copies + 1, took * 1e3);
    }
}

/* a course switch's cut (app_races.c app_races_leaving): the old race is freed whole, its shells with its lease
 * (menu_pres.c) and their slots with its archive table, so nothing is given back: forgotten, the work areas emptied */
void menu_emblems_forget(void)
{
    for (int seat = 0; seat < EMBLEM_SEATS; seat++)
        if (U.work[seat]) {
            sim_s32(U.work[seat] + WORK_CAR, 0);
            sim_s32(U.work[seat] + WORK_SLOT_TEX, 0);
            sim_s8(U.work[seat] + WORK_COUNT, 0);
        }
    if (U.active)
        fprintf(stderr, "emblem: the old race's %d seats' emblems go with it (its lease)\n", U.active);
    memset(U.car, 0, sizeof U.car);
    memset(U.ready, 0, sizeof U.ready);
    memset(U.pend, 0, sizeof U.pend);
    for (int i = 0; i < 4; i++)
        U.grave[i].shells = 0;            /* (shells taken off before: in the lease too) */
    U.lead = 0, U.active = 0, U.own.guest = 0, U.objects = 0, U.demo = 0;
}

void menu_emblems_end(void)
{
    const uint32_t objs = sim_g32(CAR_OBJECTS);
    int freed = 0;
    /* the shells were loaded in another race (or in this one before a reset): their slots are not this race's to free */
    const int theirs = U.active && !INST_OK(U.own, "the emblems' shells");
    for (int seat = 0; seat < EMBLEM_SEATS; seat++) {
        const uint32_t obj = U.car[seat], w = U.work[seat];
        if (w) {                          /* emptied: a later run of the task finds no car */
            sim_s32(w + WORK_CAR, 0);
            sim_s32(w + WORK_SLOT_TEX, 0);
            sim_s8(w + WORK_COUNT, 0);
        }
        if (!obj)
            continue;
        U.car[seat] = 0;
        if (theirs || objs != U.objects)
            continue;                     /* not this race's cars */
        const uint32_t shells = sim_g32(obj + CAR_SHELLS);
        if (!shells)
            continue;
        pres_enter();                     /* as fn_1_7F658 frees them, from our heap */
        if (sim_g32(obj + CAR_FLAGS) & CAR_PARTS)
            fn_1_150464(shells);
        else
            fn_1_810E4(shells);
        fn_1_46B4(sim_g32(HEAP_WORD), shells, "menu_emblem.c", __LINE__);
        pres_leave();
        sim_s32(obj + CAR_SHELLS, 0);
        freed++;
    }
    {   /* shells taken off a car of this race before: freed with the rest */
        struct grave_call c = {1, 0};
        if (!theirs && (U.grave[0].shells || U.grave[1].shells || U.grave[2].shells || U.grave[3].shells))
            own_call(grave_call, &c);
        freed += c.freed;
    }
    U.lead = 0;
    memset(U.ready, 0, sizeof U.ready);
    memset(U.pend, 0, sizeof U.pend);
    U.objects = 0, U.demo = 0;
    if (U.active || freed)
        fprintf(stderr, "emblem: the race's emblems given back (%d shells), presentation heap %u KiB free\n", freed,
                pres_free_bytes() >> 10);
    U.active = 0;
}
