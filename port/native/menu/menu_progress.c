/* menu_progress.c: the game's progression, kept as the game's own save file (menu_progress.h, README.md "The game's
 * progression").
 *
 * Where the game keeps it (decomp names; spline.c is the progression's TU, named after a neighbour):
 *   - main.rel .bss 0x7F0C0 (lbl_1_bss_7F0C0, 0x5360 bytes): +0 the machines owned (41 bits, fn_1_F7BE4), +8/+0x10 the
 *     parts owned (75, fn_1_F809C), +0x18 the machines on sale (fn_1_F7EDC with +0), +0x20/+0x28 the parts on sale
 *     (fn_1_F8334), +0x48 and +0x50/+0x58 the shop's NEW marks, +0x60 the story's three difficulties (0x30 each:
 *     chapters open +4, cleared +6), +0xF4 the course records, +0x48F8 the tickets (fn_1_F8D10, at most 99999), +0x4900
 *     the AX courses and +0x4910/+0x4914 the last two items, +0x4956 the cups cleared per machine (fn_1_F9F2C), and
 *     lbl_1_bss_84420 pointing at +0x4B5C (more flags). A new save's: fn_1_F7A20.
 *   - the save (memcard.c): the game data, main.rel .bss 0x718E0 (0x59E0 bytes; its defaults fn_1_C3378), with the block
 *     scrambled at +0x1C0 by fn_1_F85A0 (a key from the clock at +0x60, every other byte XORed by the game's generator
 *     0x801A63C0 seeded from it) and read back by fn_1_F8918 (fn_1_F79C8 at the title's load). The file around it
 *     (fn_1_C062C): the checksum (fn_1_1563E8 over bytes 2..), the kind (1) and version (0x0B), two comment lines, the
 *     banner and icon, the game data at 0x2060; four blocks. Dolphin's .gci puts the card's 64-byte entry in front.
 *
 * Every read and change is the game's own function, run with the record's block in the block's own place
 * (with_block): the arena's bytes of spline.c's .bss (0x7F0A0..0x84454) and the generator's word are saved first and
 * put back after, so the running race never sees the record.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "sim_image.h"
#include "menu_progress.h"
#include "menu_garage.h"
#include "menu_pres.h"

/* ---- the game's functions (main.rel; signatures as the generated tree's) ---- */
extern int32_t fn_1_F7BE4(int16_t id);        /* a machine owned */
extern int32_t fn_1_F7EDC(int16_t id);        /* a machine on sale or owned */
extern int16_t fn_1_F7C48(int16_t id);        /* a machine's NEW mark */
extern int32_t fn_1_F809C(int32_t part);      /* a part owned */
extern int32_t fn_1_F8334(int16_t part);      /* a part on sale */
extern int32_t fn_1_F9028(int16_t item);      /* an item owned */
extern int32_t fn_1_F9244(int16_t item);      /* an item on sale */
extern int32_t fn_1_F965C(int16_t item);      /* an item's NEW mark */
extern uint32_t fn_1_F8D10(void);             /* the tickets */
extern void fn_1_F8D38(uint32_t tickets);     /* the tickets set (held at 99999) */
extern void fn_1_F7CAC(int16_t id);           /* a machine owned (its NEW mark off) */
extern void fn_1_F8214(int16_t part);         /* a part owned (its NEW mark off) */
extern void fn_1_F946C(int16_t item);         /* an item owned */
extern void fn_1_F9888(int16_t item);         /* an item's NEW mark off */
extern void fn_1_F7A20(void);                 /* a new save's progression */
extern void fn_1_F8918(uint8_t *src, uint8_t *dst);   /* the save's block read back */
extern void fn_1_F85A0(void *block, uint8_t *dst);    /* the block scrambled into the save */
extern char *fn_1_F8E30(int16_t item, int16_t language, char *out);   /* an item's name */
extern uint16_t fn_1_1563E8(uint8_t *data, int32_t len);             /* the save's checksum */
extern uint32_t fn_1_F9FEC(void);             /* the Master class open (the options record +1 bit 0; sel's fn_10_6518) */
extern uint32_t fn_1_FA070(void);             /* the Diamond cup open (the options record +2 bit 0; sel's fn_10_A7DC) */
extern uint32_t fn_1_FA0BC(int32_t gp);       /* the AX cup open, for Grand Prix (1): the block's +0x4900 bits */

/* ---- places ---- */
#define BLOCK SIM_BSS(0x7F0C0)                /* lbl_1_bss_7F0C0 */
#define BLOCK_SIZE 0x5360u
#define BLOCK_PTR SIM_BSS(0x84420)            /* lbl_1_bss_84420: the block + 0x4B5C */
#define SPAN_LO SIM_BSS(0x7F0A0)              /* spline.c's .bss objects, in retail order */
#define SPAN_SIZE (0x84454u - 0x7F0A0u)
#define GAME_SEED 0x801A63C0u                 /* lbl_801A63C0: the executable's generator */
#define GAME_DATA SIM_BSS(0x718E0)            /* lbl_1_bss_718E0: the save's game data, as fn_1_C3378 set it */
#define PRICE_MACHINE SIM_RODATA(0x3DD8)      /* 41 s16 (car.c fn_1_8D640) */
#define PART_TABLE SIM_RODATA(0x9CDC)         /* 75 x 16: +0 id, +2 kind, +10 price */
#define ITEM_TABLE SIM_RODATA(0x6E38)         /* 44 x 10: id, type, price, two arguments */

/* the save file (Dolphin's .gci) */
#define ENTRY 0x40u
#define SAVE_SIZE 0x8000u                     /* four blocks of 8 KiB */
#define FILE_SIZE (ENTRY + SAVE_SIZE)
#define SAVE_KIND 1u                          /* game data (main.rel's file kinds, .rodata 0x4AE0) */
#define SAVE_VERSION 0x0Bu
#define AT_DATA 0x2060u                       /* the game data in the save */
#define DATA_SIZE 0x59E0u
#define AT_BLOCK 0x1C0u                       /* the progression block in the game data */
#define FILE_NAME PROGRESS_FILE_NAME

static struct {
    char folder[1024];                        /* DIR/progression ("": in memory only) */
    char import[1024];
    int started, follow, writes, last_write;
    int sealed;                               /* the file's block and checksum are the work's (a new save's are not) */
    /* The record and the block are handed to the game's functions (fn_1_F85A0, fn_1_F8918, fn_1_1563E8), so they lie
     * in presentation memory: kept as guest addresses, made host pointers at each use (pfile, pwork). The part is one
     * block seen by every arena at its own bias, and a course switch's cut frees the old race's arena with its view: a
     * host pointer kept from the arena current at the start wrote into freed memory at the next card mount (crash4,
     * 2026-11-16: the game's save after the results of a race that followed a cut). The keep is ours alone: host memory */
    uint32_t file;                            /* the record: FILE_SIZE bytes, the save file as kept (pres) */
    uint32_t work;                            /* BLOCK_SIZE: the block read back (pres) */
    uint8_t *keep;                            /* SPAN_SIZE: the arena's own bytes while the record's are in place (host) */
    progress_entry machine[PROGRESS_MACHINES], part[PROGRESS_PARTS], item[PROGRESS_ITEMS];
    uint32_t tickets;
    int master, diamond, ax;                  /* Grand Prix: the Master class, the Diamond and AX cups open */
} P;

static uint8_t *host(uint32_t guest) { return (uint8_t *)sim_host(guest); }
static uint8_t *pfile(void) { return host(P.file); }
static uint8_t *pwork(void) { return host(P.work); }
static uint8_t *pkeep(void) { return P.keep; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }

void progress_set_folder(const char *dir)
{
    snprintf(P.folder, sizeof P.folder, "%s", dir ? dir : "");   /* the Saves folder (app_paths.h APP_PATH_SAVES) */
}
void progress_set_import(const char *path) { snprintf(P.import, sizeof P.import, "%s", path ? path : ""); }
void progress_set_follow(int on) { P.follow = on != 0; }
int progress_follow(void) { return P.follow; }
int progress_ready(void) { return P.started; }
const char *progress_folder(void) { return P.folder; }
int progress_writes(void) { return P.writes; }

/* ---- the record's block in its place for the game's functions ---- */
static uint8_t *save_of(void) { return pfile() + ENTRY; }
static uint8_t *block_in_file(void) { return save_of() + AT_DATA + AT_BLOCK; }

static uint32_t s_seed;
static void block_in(void)
{
    memcpy(pkeep(), host(SPAN_LO), SPAN_SIZE);
    s_seed = sim_g32(GAME_SEED);
    memcpy(host(BLOCK), pwork(), BLOCK_SIZE);
    sim_s32(BLOCK_PTR, BLOCK + 0x4B5Cu);       /* as fn_1_F79C8 and fn_1_F7A20 set it */
}
static void block_out(int changed)
{
    if (changed)
        memcpy(pwork(), host(BLOCK), BLOCK_SIZE);
    memcpy(host(SPAN_LO), pkeep(), SPAN_SIZE);
    sim_s32(GAME_SEED, s_seed);
}

/* a part's NEW mark, as fn_1_F8158 reads it (the block's +0x50 for parts 0..63, +0x58 for 64..74, big-endian 64-bit
 * words): read here, as that function calls MWCC's __shl2i, which has no C in the program (stage 1's ppc_rt) */
static int part_fresh(int i)
{
    const uint8_t *w = pwork() + (i > 63 ? 0x58 : 0x50);
    const int bit = i > 63 ? i - 64 : i;
    return (w[7 - bit / 8] >> (bit % 8)) & 1;
}

/* the cached answers, by the game's functions over the record's block */
static void read_state(void)
{
    block_in();
    for (int i = 0; i < PROGRESS_MACHINES; i++) {
        progress_entry *e = &P.machine[i];
        e->owned = fn_1_F7BE4((int16_t)i) != 0;
        e->offered = fn_1_F7EDC((int16_t)i) != 0;
        e->fresh = fn_1_F7C48((int16_t)i) != 0;
        e->price = (int16_t)sim_g16(PRICE_MACHINE + 2u * (uint32_t)i);
        e->kind = 0;
    }
    for (int i = 0; i < PROGRESS_PARTS; i++) {
        progress_entry *e = &P.part[i];
        e->owned = fn_1_F809C(i) != 0;
        e->offered = e->owned || fn_1_F8334((int16_t)i) != 0;
        e->fresh = part_fresh(i);
        e->price = sim_g16(PART_TABLE + 16u * (uint32_t)i + 10u);
        e->kind = sim_g16(PART_TABLE + 16u * (uint32_t)i + 2u);
    }
    for (int i = 0; i < PROGRESS_ITEMS; i++) {
        progress_entry *e = &P.item[i];
        e->owned = fn_1_F9028((int16_t)i) != 0;
        e->offered = e->owned || fn_1_F9244((int16_t)i) != 0;
        e->fresh = fn_1_F965C((int16_t)i) != 0;
        e->kind = (int16_t)sim_g16(ITEM_TABLE + 10u * (uint32_t)i + 2u);
        e->price = (int16_t)sim_g16(ITEM_TABLE + 10u * (uint32_t)i + 4u);
    }
    P.tickets = fn_1_F8D10();
    P.master = fn_1_F9FEC() != 0, P.diamond = fn_1_FA070() != 0, P.ax = fn_1_FA0BC(1) != 0;
    block_out(0);
}

/* ---- the file ---- */
/* A GameCube save of the US game in Dolphin's frame (.gci: the card's 64-byte entry, then the save), checked as the
 * game's load checks one (memcard.c's load, fn_1_B03CC): the checksum fn_1_1563E8 over the save from its third byte,
 * the kind byte and the version byte (main.rel's file kinds, .rodata 0x4AE0); and as Dolphin names it: the game
 * GFZE, the maker 8P, the file name's start, the blocks. `what` names the file for the words ("save", "emblem file").
 * Shared with the emblems (menu_emblem.c). */
int progress_gci_check(const uint8_t *f, size_t size, const char *name, uint32_t save_size, uint8_t kind,
                       uint8_t version, const char *what, char *why, size_t n)
{
    if (size != ENTRY + save_size) {
        snprintf(why, n, "This is not an F-Zero GX %s: it is %zu bytes and the game's %s is %u.", what, size, what,
                 ENTRY + save_size);
        return -1;
    }
    if (memcmp(f, "GFZE", 4) != 0) {
        if (memcmp(f, "GFZ", 3) == 0)
            snprintf(why, n, "This %s is from another region's F-Zero GX: only the US game's (GFZE) can be used.", what);
        else
            snprintf(why, n, "This is not an F-Zero GX %s: it belongs to another game.", what);
        return -1;
    }
    if (memcmp(f + 4, "8P", 2) != 0 || memcmp(f + 8, name, strlen(name)) != 0 || be16(f + 0x38) != save_size / 0x2000u) {
        snprintf(why, n, "This is an F-Zero GX file, but not the game's %s (a save, ghost, replay, garage or emblem file?).",
                 what);
        return -1;
    }
    const uint8_t *s = f + ENTRY;
    const uint16_t sum = fn_1_1563E8((uint8_t *)s + 2, (int32_t)(save_size - 2));
    if (sum != be16(s)) {
        snprintf(why, n, "This %s is damaged: its checksum does not match (the game would refuse it too).", what);
        return -1;
    }
    if (s[2] != kind || s[3] != version) {
        snprintf(why, n, "This %s has another kind or version (%u, %u) than the game's (%u, %u).", what, s[2], s[3], kind,
                 version);
        return -1;
    }
    return 0;
}

static int file_check(const uint8_t *f, size_t size, char *why, size_t n)
{
    return progress_gci_check(f, size, "f_zero.dat", SAVE_SIZE, SAVE_KIND, SAVE_VERSION, "save", why, n);
}

static int read_file(const char *path, uint8_t *to, size_t cap, size_t *got)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    *got = fread(to, 1, cap, f);
    if (*got == cap && fgetc(f) != EOF)
        *got = cap + 1;   /* longer than any save */
    fclose(f);
    return 0;
}

static void mkdirs(const char *dir)
{
    char p[1024];
    snprintf(p, sizeof p, "%s", dir);
    for (char *c = p + 1; *c; c++)
        if (*c == '/' || *c == '\\') {
            const char k = *c;
            *c = 0;
#if defined(_WIN32)
            extern int _mkdir(const char *);
            _mkdir(p);
#else
            mkdir(p, 0777);
#endif
            *c = k;
        }
#if defined(_WIN32)
    extern int _mkdir(const char *);
    _mkdir(p);
#else
    mkdir(p, 0777);
#endif
}

/* the record written beside the file and moved over it (a reader never sees half a save) */
static int write_record(void)
{
    if (!P.folder[0])
        return 0;
    char path[1100], tmp[1120];
    mkdirs(P.folder);
    snprintf(path, sizeof path, "%s/%s", P.folder, FILE_NAME);
    snprintf(tmp, sizeof tmp, "%s.native-tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    const int wrote = fwrite(pfile(), 1, FILE_SIZE, f) == FILE_SIZE;
    if (fclose(f) != 0 || !wrote) {
        remove(tmp);
        return -1;
    }
#if defined(_WIN32)
    remove(path);   /* (rename does not replace on Windows; the record is rebuilt from the game's if this is lost) */
#endif
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

/* the block scrambled back into the save with the game's fn_1_F85A0, and the save's checksum (fn_1_1563E8) */
static void seal(void)
{
    block_in();
    fn_1_F85A0(host(BLOCK), block_in_file());
    block_out(0);
    uint8_t *s = save_of();
    put16(s, fn_1_1563E8(s + 2, (int32_t)(SAVE_SIZE - 2)));
    P.sealed = 1;
}

static void changed(void)
{
    seal();
    P.last_write = write_record();
    P.writes++;
    read_state();
    fprintf(stderr, "progress: the record changed: %u tickets%s\n", P.tickets, P.last_write ? " (not written: the folder?)" : "");
}

/* a new save as the game makes one: the game data's defaults as the title's exit set them (fn_1_C3378, which the
 * program runs there: app_direct.c), the progression's new save (fn_1_F7A20), the frame of fn_1_C062C (the kind,
 * the version, "F-ZERO GX" and the date as the comment; no banner or icon), Dolphin's directory entry */
static void new_record(void)
{
    memset(pfile(), 0, FILE_SIZE);
    P.sealed = 0;
    uint8_t *e = pfile();
    memcpy(e, "GFZE", 4), memcpy(e + 4, "8P", 2), e[6] = 0xFF;
    memcpy(e + 8, "f_zero.dat", 10);
    const time_t now = time(NULL);
    put32(e + 0x28, (uint32_t)(now - 946684800));   /* seconds since 2000 (the card's clock) */
    put32(e + 0x2C, 0x60);                          /* the banner's place (none drawn) */
    e[0x34] = 0x04;                                 /* public */
    put16(e + 0x36, 5);
    put16(e + 0x38, SAVE_SIZE / 0x2000u);
    put16(e + 0x3A, 0xFFFF);
    put32(e + 0x3C, 4);                             /* the comment at 4 */
    uint8_t *s = save_of();
    s[2] = SAVE_KIND, s[3] = SAVE_VERSION;
    memcpy(s + 4, "F-ZERO GX", 9);
    struct tm *t = localtime(&now);
    if (t)
        snprintf((char *)s + 0x24, 0x20, "%02d/%02d/%02d", t->tm_year % 100, t->tm_mon + 1, t->tm_mday);
    memcpy(s + AT_DATA, host(GAME_DATA), DATA_SIZE);
    memset(pwork(), 0, BLOCK_SIZE);
    block_in();
    fn_1_F7A20();
    block_out(1);
}

/* the save's block read back with the game's fn_1_F8918 (as fn_1_F79C8 does at the title's load) */
static void unseal(void)
{
    const uint32_t seed = sim_g32(GAME_SEED);
    fn_1_F8918(block_in_file(), pwork());
    sim_s32(GAME_SEED, seed);
}

int progress_import(const char *gci, char *why, size_t n)
{
    if (!P.started) {
        snprintf(why, n, "The game has not started yet.");
        return -1;
    }
    static uint8_t buf[FILE_SIZE + 1];
    size_t got = 0;
    if (read_file(gci, buf, sizeof buf, &got) != 0) {
        snprintf(why, n, "The file %s cannot be read.", gci);
        return -1;
    }
    if (file_check(buf, got, why, n) != 0)
        return -1;
    memcpy(pfile(), buf, FILE_SIZE);
    P.sealed = 1;
    unseal();
    P.last_write = write_record();
    P.writes++;
    read_state();
    fprintf(stderr, "progress: the save %s taken over%s: %u tickets\n", gci, P.last_write ? " (not written: the folder?)" : "", P.tickets);
    return 0;
}

/* the memory card's file (app_card.c): the record as the game's save, sealed first when it is a new save's */
const uint8_t *progress_card_file(void)
{
    if (!P.started)
        return NULL;
    if (!P.sealed)
        seal();
    return pfile();
}

/* the game's save as it wrote it on the card (its Options' save): checked as an imported save, then the record */
int progress_card_write(const uint8_t *file)
{
    char why[256];
    if (!P.started)
        return -1;
    if (file_check(file, FILE_SIZE, why, sizeof why) != 0) {
        fprintf(stderr, "progress: the game's save on the card is not taken: %s\n", why);
        return -1;
    }
    memcpy(pfile(), file, FILE_SIZE);
    P.sealed = 1;
    unseal();
    P.last_write = write_record();
    P.writes++;
    read_state();
    fprintf(stderr, "progress: the game saved to the card%s: %u tickets\n", P.last_write ? " (not written: the folder?)" : "", P.tickets);
    return P.last_write;
}

int progress_start(void)
{
    if (P.started)
        return 0;
    if (pres_mem_init() != 0)
        return -1;
    const uint32_t f = pres_take(FILE_SIZE, 32), w = pres_take(BLOCK_SIZE, 32);
    uint8_t *k = malloc(SPAN_SIZE);
    if (!f || !w || !k) {
        free(k);
        fprintf(stderr, "progress: no presentation memory for the record\n");
        return -1;
    }
    P.file = f, P.work = w, P.keep = k;
    P.started = 1;
    int have = 0;
    if (P.folder[0]) {
        char path[1100], why[200];
        snprintf(path, sizeof path, "%s/%s", P.folder, FILE_NAME);
        static uint8_t buf[FILE_SIZE + 1];
        size_t got = 0;
        if (read_file(path, buf, sizeof buf, &got) == 0) {
            if (file_check(buf, got, why, sizeof why) == 0) {
                memcpy(pfile(), buf, FILE_SIZE);
                P.sealed = 1;
                unseal();
                have = 1;
            } else
                fprintf(stderr, "progress: %s is not used: %s A new save's progression until it changes.\n", path, why);
        }
    }
    if (!have)
        new_record();
    read_state();
    int mo = 0, po = 0, io = 0;
    for (int i = 0; i < PROGRESS_MACHINES; i++)
        mo += P.machine[i].owned;
    for (int i = 0; i < PROGRESS_PARTS; i++)
        po += P.part[i].owned;
    for (int i = 0; i < PROGRESS_ITEMS; i++)
        io += P.item[i].owned;
    fprintf(stderr, "progress: %s: %u tickets, %d machines, %d parts and %d items owned (%s)\n",
            have ? "the record read" : "a new save's progression", P.tickets, mo, po, io,
            P.follow ? "followed" : "everything unlocked");
    if (P.import[0]) {
        char why[256];
        if (progress_import(P.import, why, sizeof why) != 0)
            fprintf(stderr, "progress: --import-gci %s refused: %s\n", P.import, why);
    }
    /* tests: PROGRESS_TEST_TICKETS=N gives the record N tickets (by the game's fn_1_F8D38) and writes it */
    const char *t = getenv("PROGRESS_TEST_TICKETS");
    if (t && *t) {
        block_in();
        fn_1_F8D38((uint32_t)strtoul(t, NULL, 0));
        block_out(1);
        changed();
    }
    return 0;
}

/* ---- reads ---- */
/* A course's best Time Attack time in the record (min << 20 | sec << 12 | ms, as the game packs it; 0 none): the first
 * of its ten in the save's game data (the course's place by fn_1_12EF80's table, as fn_1_30054 finds it: + a * 0x900 +
 * b * 0x180 + 0xF8), read from the record's block as the game has it unpacked (unseal) */
extern void fn_1_12EF80(int16_t course, int16_t *row, int16_t *column);
uint32_t progress_course_time(uint32_t course)
{
    if (!P.started || course > 0x7FFF)
        return 0;
    uint8_t ab[4];   /* (the game's two halfwords, stored big-endian through the pointers as every store) */
    fn_1_12EF80((int16_t)course, (int16_t *)ab, (int16_t *)(ab + 2));
    const int16_t a = (int16_t)be16(ab), b = (int16_t)be16(ab + 2);
    if (a < 0 || b < 0)
        return 0;
    const uint32_t at = (uint32_t)a * 0x900u + (uint32_t)b * 0x180u + 0xF8u;
    if (at + 4 > BLOCK_SIZE)
        return 0;
    const uint8_t *t = pwork() + at;
    return (uint32_t)t[0] << 24 | (uint32_t)t[1] << 16 | (uint32_t)t[2] << 8 | t[3];
}
/* the name of the course's record (one of its ten, as progress_course_time reads them: +0 the time, +8 the name the
 * player gave at the results, 16 characters) whose time is TIME: 0, or -1 (no record of that time) */
int progress_record_name(uint32_t course, uint32_t time, char *out, size_t n)
{
    if (!P.started || course > 0x7FFF || !time || !n)
        return -1;
    uint8_t ab[4];
    fn_1_12EF80((int16_t)course, (int16_t *)ab, (int16_t *)(ab + 2));
    const int16_t a = (int16_t)be16(ab), b = (int16_t)be16(ab + 2);
    if (a < 0 || b < 0)
        return -1;
    const uint32_t at = (uint32_t)a * 0x900u + (uint32_t)b * 0x180u + 0xF8u;
    if (at + 10 * 0x20u > BLOCK_SIZE)
        return -1;
    for (uint32_t i = 0; i < 10; i++) {
        const uint8_t *t = pwork() + at + 0x20u * i;
        if (((uint32_t)t[0] << 24 | (uint32_t)t[1] << 16 | (uint32_t)t[2] << 8 | t[3]) != time)
            continue;
        /* (the name is Shift-JIS as the name entry writes it: full-width letters and digits, 0x8260 'A' .. 0x8279 'Z',
         * 0x824F '0' .. 0x8258 '9', 0x8140 the space; ASCII as it is; anything else left out) */
        size_t k = 0;
        for (uint32_t j = 0; j < 16 && t[8 + j] && k + 1 < n; j++) {
            const uint8_t c = t[8 + j], d = j + 1 < 16 ? t[9 + j] : 0;
            if (c >= 0x20 && c < 0x7F)
                out[k++] = (char)c;
            else if (c == 0x82 && d >= 0x60 && d <= 0x79)
                out[k++] = (char)('A' + d - 0x60), j++;
            else if (c == 0x82 && d >= 0x81 && d <= 0x9A)
                out[k++] = (char)('a' + d - 0x81), j++;
            else if (c == 0x82 && d >= 0x4F && d <= 0x58)
                out[k++] = (char)('0' + d - 0x4F), j++;
            else if (c == 0x81 && (d == 0x40 || d == 0x44 || d == 0x7C || d == 0x95))
                out[k++] = d == 0x40 ? ' ' : d == 0x44 ? '.' : d == 0x7C ? '-' : '&', j++;
            else if (c >= 0x81)
                j++;   /* (a character with no plain form: left out) */
        }
        out[k] = 0;
        while (k > 0 && out[k - 1] == ' ')
            out[--k] = 0;
        return 0;
    }
    return -1;
}

/* The course's staff ghost (ghost.c): bought in the shop (the game's fn_1_F21B8 over the record's block: its course
 * flags' bit 2), and its time (the game's staff times, .data 0x3E5B4, packed as a record's; 0: the course has none) */
extern int32_t fn_1_F21B8(int32_t course);
int progress_staff_bought(uint32_t course)
{
    if (!P.started || course > 0x7FFF || progress_staff_time(course) == 0)
        return 0;
    block_in();
    const int r = fn_1_F21B8((int32_t)course) != 0;
    block_out(0);
    return r;
}
uint32_t progress_staff_time(uint32_t course)
{
    if (course > 0x7FFF)
        return 0;
    uint8_t ab[4];
    fn_1_12EF80((int16_t)course, (int16_t *)ab, (int16_t *)(ab + 2));
    const int16_t a = (int16_t)be16(ab), b = (int16_t)be16(ab + 2);
    if (a < 1 || b < 0 || b > 5)
        return 0;
    return sim_g32(SIM_DATA(0x3E5B4) + 4u * (uint32_t)((a - 1) * 6 + b));
}
const progress_entry *progress_machine(int id) { return P.started && id >= 0 && id < PROGRESS_MACHINES ? &P.machine[id] : NULL; }
const progress_entry *progress_part(int p) { return P.started && p >= 0 && p < PROGRESS_PARTS ? &P.part[p] : NULL; }
const progress_entry *progress_item(int i) { return P.started && i >= 0 && i < PROGRESS_ITEMS ? &P.item[i] : NULL; }
uint32_t progress_tickets(void) { return P.started ? P.tickets : 0; }

const char *progress_item_name(int item, char *out, size_t n)
{
    if (!P.started || item < 0 || item >= PROGRESS_ITEMS || n == 0)
        return "";
    static uint32_t scratch;   /* the name is made in the arena, as the Garage's names are */
    if (!scratch)
        scratch = pres_take(0x100, 32);
    if (!scratch)
        return "";
    char *s = fn_1_F8E30((int16_t)item, 0, (char *)host(scratch));
    snprintf(out, n, "%s", s ? s : "");
    return out;
}

/* ---- locks ---- */
int progress_machine_locked(int id) { return P.follow && P.started && id >= 0 && id < PROGRESS_MACHINES && !P.machine[id].owned; }
/* Grand Prix (sel.rel fn_10_A7DC: Ruby, Sapphire and Emerald always; fn_10_6518: Master only once opened) */
int progress_cup_locked(int cup) { return P.follow && P.started && ((cup == 4 && !P.diamond) || (cup == 5 && !P.ax)); }
int progress_class_locked(int cls) { return P.follow && P.started && cls == 3 && !P.master; }
int progress_part_locked(int p) { return P.follow && P.started && p >= 0 && p < PROGRESS_PARTS && !P.part[p].owned; }
int progress_build_locked(const garage_build *b)
{
    if (!b || !P.follow || !P.started)
        return 0;
    if (!b->custom)
        return progress_machine_locked(b->machine);
    for (int k = 0; k < 3; k++)
        if (progress_part_locked(b->part[k]))
            return 1;
    return progress_machine_locked(b->pilot);
}

int progress_keep_build(void)
{
    garage_build b;
    garage_get(&b);
    if (!progress_build_locked(&b))
        return 0;
    for (int m = 0; m < PROGRESS_MACHINES; m++)
        if (P.machine[m].owned) {
            const int setting = b.setting;
            memset(&b, 0, sizeof b);
            b.machine = m, b.setting = setting;
            garage_set(&b);
            fprintf(stderr, "progress: the build was locked: machine %d instead (the first the save owns)\n", m);
            return 1;
        }
    return 0;
}

/* ---- buying: customize.rel's shops (car shop customize.c fn_3_AE74's A; parts _prolog.c fn_3_7038's; items
 * fn_3_680C's) ---- */
int progress_buy_machine(int id)
{
    if (!P.started || id < 0 || id >= PROGRESS_MACHINES)
        return -1;
    block_in();
    int r = -1;
    const int price = (int16_t)sim_g16(PRICE_MACHINE + 2u * (uint32_t)id);
    if (fn_1_F7EDC((int16_t)id) != 0 && fn_1_F7BE4((int16_t)id) == 0 && fn_1_F8D10() >= (uint32_t)price) {
        fn_1_F8D38(fn_1_F8D10() - (uint32_t)price);
        fn_1_F7CAC((int16_t)id);
        r = 0;
    }
    block_out(r == 0);
    if (r == 0)
        changed();
    return r;
}
int progress_buy_part(int part)
{
    if (!P.started || part < 0 || part >= PROGRESS_PARTS || !P.part[part].offered)
        return -1;
    block_in();
    int r = -1;
    const int price = sim_g16(PART_TABLE + 16u * (uint32_t)part + 10u);
    if (fn_1_F809C(part) == 0 && fn_1_F8D10() >= (uint32_t)price) {
        fn_1_F8D38(fn_1_F8D10() - (uint32_t)price);
        fn_1_F8214((int16_t)part);
        r = 0;
    }
    block_out(r == 0);
    if (r == 0)
        changed();
    return r;
}
int progress_buy_item(int item)
{
    if (!P.started || item < 0 || item >= PROGRESS_ITEMS || !P.item[item].offered)
        return -1;
    block_in();
    int r = -1;
    const int price = (int16_t)sim_g16(ITEM_TABLE + 10u * (uint32_t)item + 4u);
    if (fn_1_F9028((int16_t)item) == 0 && fn_1_F8D10() >= (uint32_t)price) {
        fn_1_F8D38(fn_1_F8D10() - (uint32_t)price);
        fn_1_F946C((int16_t)item);
        fn_1_F9888((int16_t)item);
        r = 0;
    }
    block_out(r == 0);
    if (r == 0)
        changed();
    return r;
}
