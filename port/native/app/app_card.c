/* app_card.c: the SDK's memory card library (main.dol CARD*) natively: slot A holds a card whose files are the player's
 * save, the record port/native/menu/menu_progress.c keeps (DATA/progression/8P-GFZE-f_zero.dat.gci), and the player's
 * ghosts and replays, each a .gci file of the Ghosts folder (APP_PATH_GHOSTS) or of the Saves folder (APP_PATH_SAVES);
 * slot B is empty (README.md, "The game's own controller options", "Time Attack").
 *
 * The recomp's card is Dolphin's folder of .gci files (GCMemcardDirectory, slot A, 2043 blocks), under the SDK's own
 * library. Natively the library's calls are answered here, at its interface, over the same files:
 *   - the card: 2043 blocks of 8 KiB (Dolphin's size for a folder; CARDProbeEx's memSize 128 Mbit), formatted, 127
 *     files; its file f_zero.dat of GFZE/8P is the record (always there: menu_progress makes the game's new save in
 *     memory); its serial number the one the save holds (below);
 *   - the game saves as on a console (memcard.c's save, kind 0): its new save into a second file, f_zero.000
 *     (fn_1_ABCE8 creates it, then it is written and its status set), then f_zero.dat deleted (fn_1_AC328) and
 *     f_zero.000 renamed f_zero.dat (fn_1_AC3DC); a load deletes a f_zero.000 left over (fn_1_AB8D8). Here both files
 *     live in memory, and the record changes once: at the rename, the finished save taken as the record
 *     (progress_card_write: checked as the game checks a save, then written as menu_progress writes it). The record on
 *     the disk is never deleted; a save the game writes into f_zero.dat itself reaches the record when it is closed;
 *   - the game's other files of this game (main.rel's file kinds, .rodata 0x4AE0: "fzg" ghosts, "fzr" replays, "fzc"
 *     the garage data, "fze" emblems) are each a .gci file named as Dolphin names one (MAKER-GAME-NAME.gci:
 *     8P-GFZE-fzg....gci), so a player can take it to Dolphin or a real card: ghosts in the Ghosts folder, replays, the
 *     garage data and emblems in the Saves folder (DATA/progression, beside the save's record). The folder is read at each
 *     mount (every card task of the game's mounts first), so the card shows what the folder holds; a file the game
 *     wrote reaches its .gci when it is closed, its status or attributes set, or renamed: written beside as
 *     NAME.native-tmp and moved over (a reader never sees half a file); a delete removes the .gci. With no folder (a
 *     run with no user folders: app_paths.h APP_LAYOUT_NONE) they live in memory for the session. Other names (no
 *     kind of the table) cannot be made (CARD_RESULT_INSSPACE: the game says the card is full);
 *   - every call ends at once (the result is final when the call returns, and CARDGetResultCode/__CARDSync give it);
 *     a callback is called at the start of the next frame (app_card_frame), as the console's comes from its interrupt
 *     after the call returned; __CARDSyncCallback (the sync calls' own) is a function that does nothing;
 *   - the save's serial words: the game keeps the card's serial number (CARDGetSerialNo) in four halfwords of its save
 *     (0x2066, 0x2060, 0x7580, 0x2200 from the top) and a load refuses a save whose words are another card's (-124:
 *     B03CC's state 23). Dolphin rewrites them in its copy when it loads the file (GCMemcardDirectory's F-Zero GX fix,
 *     with its card's serial, made from the time the folder card was formatted); here the card's serial is made from
 *     the save's words instead, so the player's file is taken as it is and the game writes the same words back;
 *   - formatting is refused (CARD_RESULT_NOPERM);
 *   - the game's save after a race's results is not taken (app_card_save_held, below): a race's game data is not the
 *     player's save, unless the race loaded it and opted in (app_card_race_saves: the game's own Solo modes), or the
 *     process is the original game (its title loaded the save);
 * File numbers: 0 f_zero.dat, 1 f_zero.000 (the save's two, per race: SIM_INST), 2..126 the folders' files (one table
 * for every race, as the folders are: only the game's own Time Attack and its menus open them).
 * The game's code around it is its own (memcard.c's driver, generated: simset.OPT).
 * The ghosts are a store, not a card's files (app_card.h): the card shows the game a view of the Ghosts folder (only
 * what the Time Attack's set-up asks for: its course's ghosts, the fastest first, at most APP_CARD_VIEW_MAX; else no
 * ghost file), so any number of ghosts can be kept and a save always has room; a file the game makes is written under a
 * name no stored file has (Dolphin's name, "-2" ... added when it is taken); the auto-saved best of a course goes to the
 * Best subfolder and replaces the course's earlier one there. In the original game (no view asked) the card shows each
 * course's fastest ghosts of the store, as a card holding them would (original_ghosts). The Time Attack page's list of ghosts (app_card_ghosts)
 * is the Ghosts folder read on a thread of its own.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#define SEP "\\"
#else
#include <dirent.h>
#include <pthread.h>
#define SEP "/"
#endif

#include "app_card.h"
#include "app_paths.h"
#include "app_rt.h"
#include "menu_progress.h"

#define done(chan, result, cb) done_as(__func__, chan, result, cb)
#define CARD_RESULT_READY 0
#define CARD_RESULT_NOCARD (-3)
#define CARD_RESULT_NOFILE (-4)
#define CARD_RESULT_EXIST (-7)
#define CARD_RESULT_NOENT (-8)
#define CARD_RESULT_INSSPACE (-9)
#define CARD_RESULT_NOPERM (-10)
#define CARD_RESULT_LIMIT (-11)

#define SECTOR 0x2000u
#define CARD_BLOCKS 2043u            /* user blocks of Dolphin's folder card (128 Mbit: 2048 less the 5 system ones) */
#define CARD_MBITS 128
#define CARD_FILES 127
#define CARD_BLOCK0 0x80177960u      /* __CARDBlock: 0x110 a channel (CARDInit's disc ID pointer at +0x10C) */
#define XFERRED 0xB8u                /* its bytes transferred (fn_8002C0A0 reads it) */
#define FAST_MODE 0x801A6BC0u        /* the halfword fn_8002A744 reads and fn_8002A74C sets */

#define ENTRY 0x40u
#define SAVE_SIZE 0x8000u
#define FILE_SIZE (ENTRY + SAVE_SIZE)
static const char *const s_names[2] = {"f_zero.dat", "f_zero.000"};   /* file 0: the save; 1: the save being made */

/* the folders' kinds: the name's start (main.rel's file kinds, .rodata 0x4AE0, 0x4C bytes each: "f_zero_debug" and
 * "f_zero" the save, "fzg" ghosts, "fzc" the garage data, "fze" emblems, "fzr" replays) and the folder. The garage data
 * and the emblems (the original game's Customize: its machines and the emblem editor) are kept in the Saves folder
 * beside the save, the folder the replays are in: the card's own files of the player's progression */
enum { KIND_SAVE, KIND_GHOST, KIND_REPLAY, KIND_GARAGE, KIND_EMBLEM, KINDS };
static const struct { const char *start; int folder; } s_kinds[KINDS] = {
    {"f_zero", -1}, {"fzg", APP_PATH_GHOSTS}, {"fzr", APP_PATH_SAVES}, {"fzc", APP_PATH_SAVES}, {"fze", APP_PATH_SAVES}};
#define GCI_PREFIX "8P-GFZE-"        /* Dolphin's .gci names: maker, game, the file's name */

/* CARDStat (SDK card.h), 0x6C bytes */
#define ST_NAME 0x00
#define ST_LENGTH 0x20
#define ST_TIME 0x24
#define ST_GAME 0x28
#define ST_COMPANY 0x2C
#define ST_BANNER_FORMAT 0x2E
#define ST_ICON_ADDR 0x30
#define ST_ICON_FORMAT 0x34
#define ST_ICON_SPEED 0x36
#define ST_COMMENT 0x38
#define ST_OFF_BANNER 0x3C
#define ST_OFF_BANNER_TLUT 0x40
#define ST_OFF_ICON 0x44
#define ST_OFF_ICON_TLUT 0x64
#define ST_OFF_DATA 0x68
/* the directory entry (Dolphin's .gci header) */
#define DE_BANNER_FORMAT 0x07
#define DE_NAME 0x08
#define DE_TIME 0x28
#define DE_ICON_ADDR 0x2C
#define DE_ICON_FORMAT 0x30
#define DE_ICON_SPEED 0x32
#define DE_PERMISSION 0x34
#define DE_COPY_TIMES 0x35
#define DE_START 0x36
#define DE_LENGTH 0x38
#define DE_COMMENT 0x3C

typedef struct {
    int present, open, written;
    int kind;                 /* KIND_SAVE (files 0 and 1), else a folder's kind (s_kinds) */
    uint32_t size;            /* the data's bytes (whole blocks) */
    uint8_t *bytes;           /* the directory entry, then the data (the save's: its SIM_INST bytes; else host memory) */
    char disk[200];           /* a folder file's .gci name in its folder ("" none yet; "Best/NAME" an auto-saved best) */
    int seen;                 /* (the folder's read: its file is still there) */
    int best, best_course;    /* an auto-saved best (app_card_ghost_auto): kept in the Best folder, for this course */
} card_file;
static SIM_INST card_file s_save[2];
static SIM_INST uint8_t s_save_bytes[2][FILE_SIZE];
static card_file s_more[CARD_FILES - 2];   /* files 2..126 (plain: the folders are every race's) */
static SIM_INST int s_mounted, s_result[2];
static SIM_INST struct { uintptr_t cb; int32_t chan, result; } s_queue[16];
static SIM_INST int s_queued;
static int s_changes;                       /* a ghost file written or removed (the page's list read again) */

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
static uint32_t now_seconds(void) { return (uint32_t)(time(NULL) - 946684800); }   /* the card's clock: since 2000 */

/* the sync calls' callback (CARDMount and the others wait in __CARDSync): nothing to do */
void __CARDSyncCallback(int32_t chan, int32_t result) { (void)chan, (void)result; }

/* APP_CARD_LOG=1 (tests): a line per call */
static int logging(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("APP_CARD_LOG");
        on = e && *e == '1';
    }
    return on;
}

static int32_t done_as(const char *name, int32_t chan, int32_t result, uintptr_t cb)
{
    if (logging())
        app_say("card: %s(%d) -> %d", name, (int)chan, (int)result);
    s_result[chan & 1] = result;
    if (cb && cb != (uintptr_t)&__CARDSyncCallback) {
        if (s_queued == (int)(sizeof s_queue / sizeof s_queue[0]))
            app_fail("card: more than %d callbacks waiting", s_queued);
        s_queue[s_queued].cb = cb, s_queue[s_queued].chan = chan, s_queue[s_queued].result = result;
        s_queued++;
    }
    return result;
}

/* once a frame (app_frame): the callbacks of the calls since the last frame */
void app_card_frame(void)
{
    const int n = s_queued;
    s_queued = 0;
    for (int i = 0; i < n; i++) {
        typedef void (*card_cb)(int32_t, int32_t);
        const card_cb f = (card_cb)app_fn(s_queue[i].cb);
        if (f)
            f(s_queue[i].chan, s_queue[i].result);
    }
}

/* ---- The game's save after a race's results ----
 * The results screens end with the game's save of its data (sel_static_disp.c: state 9 of .bss 0x8E51D, entered by
 * fn_1_14C968, which arms it, and run by fn_1_14C9A0 each frame: fn_1_C24A4 starts the card task fn_1_AA6D8(0, 0, ..)
 * and draws its wait; once it has ended the practice menu opens, fn_1_320A4). On a console the title's card sequence
 * loaded the save at the boot, which notes the card on its slot (the driver's entry +0x50 = 1, the card's serial at
 * +0x48, the slot in .bss 0x7730A). A race of this program starts at the race: nothing loads the save through the
 * game's card code (only the game's own Options do, app_gameopts.c), and the race's game data (.bss 0x718E0) is the
 * save's defaults (app_direct.c: fn_1_C3378), not the player's record. The game's save task then mounts the card,
 * finds its entry's +0x50 0 at its state 7 (memcard.c fn_1_AD264) and ends with -119: the driver's message "Either
 * Game Data was not loaded or the original Memory Card, from which the Game data was loaded, has been removed" with
 * "Continue without saving / Try again", drawn over the race's fade after every race (the owner, 2026-11-17: "After
 * every race the memory card is missing window comes up"; there since races hand back in this process). Had the
 * task not refused, it would have written the defaults over the player's record.
 * The recomp never reaches the step: its process ends where the core stops, the results left (state 8: app_step.c).
 * So here the step waits instead (app-sites.tsv, fn_1_14C9A0): no card task is started, and the race stays at the
 * end of its results until its hand-back's title request, as the recomp's last picture does.
 * A mode whose race is to save through the game (Time Attack's records, a Grand Prix's or the Story's progression
 * with "Follow the game's progression") first loads the player's save into that race as the title's card sequence
 * does (app_gameopts.c's step 3: fn_1_AA6D8(2, 0, ..), then fn_1_C34F0), then asks app_card_race_saves(1); its
 * hand-back must then wait for the task's end (fn_1_B7C00() == 0) before the race's arena goes. Every race's set-up
 * puts the word back to 0 (app_direct.c). */
static SIM_INST int s_race_saves, s_held_said;
void app_card_race_saves(int on) { s_race_saves = on != 0, s_held_said = 0; }
int app_card_save_held(void)
{
    /* (the original game: the title loaded the player's save into the game, as the console's card sequence does
     * (app_original.c), so every save the game makes is the player's, the one after a race's results among them; held,
     * its Grand Prix stood at the end of race 1's results, there being no hand-back in that start) */
    extern int app_original_on;
    if (s_race_saves || app_original_on)
        return 0;
    if (!s_held_said) {
        s_held_said = 1;
        app_say("card: the game's save after the results is not taken: this race's game data was not loaded from the card (the results wait for the hand-back)");
    }
    return 1;
}

static uint32_t block_of(int32_t chan) { return CARD_BLOCK0 + 0x110u * (uint32_t)(chan & 1); }
static void xferred(int32_t chan, uint32_t bytes) { app_w32(block_of(chan) + XFERRED, bytes); }

/* file no's record (NULL: no such number); the save's bytes are its race's (SIM_INST) */
static card_file *slot_no(int32_t no)
{
    if (no == 0 || no == 1) {
        card_file *f = &s_save[no];
        f->bytes = s_save_bytes[no], f->size = SAVE_SIZE, f->kind = KIND_SAVE;
        return f;
    }
    return no >= 2 && no < CARD_FILES ? &s_more[no - 2] : NULL;
}
static card_file *file_no(int32_t no)
{
    card_file *f = slot_no(no);
    return f && f->present ? f : NULL;
}
static int number_of(const card_file *f)
{
    if (f >= s_more && f < s_more + (CARD_FILES - 2))
        return 2 + (int)(f - s_more);
    return f == &s_save[1];
}

/* f_zero.dat as the record is now, when the game has nothing of its own pending on the card (the Shop may have changed
 * the record since the last mount) */
static void refresh(void)
{
    card_file *f = slot_no(0), *g = slot_no(1);
    if (!progress_ready() || f->open || f->written || g->present || g->open)
        return;
    memcpy(f->bytes, progress_card_file(), FILE_SIZE);
    f->present = 1;
}

/* the finished save taken as the record */
static void commit(card_file *f, const char *how)
{
    f->written = 0;
    if (progress_card_write(f->bytes) != 0)
        app_say("card: the game's save (%s) was not taken: menu_progress refused it (above); the record stays", how);
    else if (logging())
        app_say("card: the game's save (%s) is the record now", how);
}

/* ---- the folders' files ---- */
static void name_of(const card_file *f, char *out, size_t n) { snprintf(out, n, "%.32s", (const char *)f->bytes + DE_NAME); }
/* the kind a card name belongs to (-1: none of the folders'); the save's two names are KIND_SAVE */
static int kind_named(const char *n)
{
    if (!n)
        return -1;
    if (!strncmp(n, s_names[0], 32) || !strncmp(n, s_names[1], 32))
        return KIND_SAVE;
    for (int k = KIND_GHOST; k < KINDS; k++)
        if (!strncmp(n, s_kinds[k].start, strlen(s_kinds[k].start)))
            return k;
    return -1;
}
static const char *folder_of(int kind) { return kind > KIND_SAVE ? app_path(s_kinds[kind].folder) : ""; }

/* Dolphin's file name for a card file: 8P-GFZE-NAME.gci (a character a file name cannot hold given as '_') */
static void disk_name(const char *card, char *out, size_t n)
{
    char safe[33];
    size_t i = 0;
    for (; i < 32 && card[i]; i++) {
        const unsigned char c = (unsigned char)card[i];
        safe[i] = (char)(isalnum(c) || c == '.' || c == '_' || c == '-' || c == ' ' ? c : '_');
    }
    safe[i] = 0;
    snprintf(out, n, "%s%s.gci", GCI_PREFIX, safe);
}

static int file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* a folder's .gci files (plain files, never through a link), each given to fn by its name */
static void list_gci(const char *dir, void (*fn)(void *u, const char *dir, const char *name), void *u)
{
#if defined(_WIN32)
    char spec[1300];
    snprintf(spec, sizeof spec, "%s\\*.gci", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(spec, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
        if (!(fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            fn(u, dir, fd.cFileName);
    while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d))) {
        const size_t l = strlen(e->d_name);
        if (l < 5 || (strcmp(e->d_name + l - 4, ".gci") && strcmp(e->d_name + l - 4, ".GCI")))
            continue;
        char path[1300];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (lstat(path, &st) == 0 && S_ISREG(st.st_mode))
            fn(u, dir, e->d_name);
    }
    closedir(d);
#endif
}

/* ---- the ghost store (app_card.h) ----
 * A ghost file (memcard.c fn_1_C062C, kind 2): the 0x40-byte entry, the 0x2060 bytes of the file's frame (checksum, kind
 * 2, version 1, the date, the banner and icon), then the ghost's 0x28-byte header (ghost.c fn_1_EF5E0: +0 the machine,
 * +1 the course, +0x24 minutes, +0x25 seconds, +0x26 the milliseconds, big-endian) and its samples. Read here for the
 * store's order and the page's words only: the race reads its ghosts through the game's own card driver. */
#define GHOST_HEAD (ENTRY + 0x2060u)
#define GHOST_HEAD_SIZE 0x28u
#define STORE_HEAD (GHOST_HEAD + GHOST_HEAD_SIZE)
static int ghost_head_ok(const uint8_t *h)
{
    return !memcmp(h, "GFZE", 4) && !memcmp(h + 4, "8P", 2) && !strncmp((const char *)h + DE_NAME, "fzg", 3) &&
           h[ENTRY + 2] == 2;
}
static uint32_t head_time(const uint8_t *g) { return (uint32_t)g[0x24] << 20 | (uint32_t)g[0x25] << 12 | (be16(g + 0x26) & 0xFFFu); }
static uint32_t ms_of(uint32_t t) { return (t >> 20 & 0xFFu) * 60000u + (t >> 12 & 0xFFu) * 1000u + (t & 0xFFFu); }

/* every ghost of the store (DIR and DIR/Best, or only DIR/Best), fn given its place under DIR and the file's first
 * STORE_HEAD bytes */
typedef void (*store_fn)(void *u, const char *rel, const uint8_t *h);
typedef struct { store_fn fn; void *u; const char *sub; } store_walk;
static void store_one(void *u, const char *dir, const char *name)
{
    const store_walk *w = (const store_walk *)u;
    char path[1400], rel[300];
    snprintf(path, sizeof path, "%s%s%s", dir, SEP, name);
    if (w->sub)
        snprintf(rel, sizeof rel, "%s%s%s", w->sub, SEP, name);
    else
        snprintf(rel, sizeof rel, "%s", name);
    FILE *in = fopen(path, "rb");
    if (!in)
        return;
    uint8_t h[STORE_HEAD];
    const int got = fread(h, 1, sizeof h, in) == sizeof h;
    fclose(in);
    if (got && ghost_head_ok(h))
        w->fn(w->u, rel, h);
}
static void store_each(const char *dir, int best_only, store_fn fn, void *u)
{
    if (!dir[0])
        return;
    store_walk w = {fn, u, NULL};
    if (!best_only)
        list_gci(dir, store_one, &w);
    char best[1300];
    snprintf(best, sizeof best, "%s%s%s", dir, SEP, APP_CARD_BEST_FOLDER);
    w.sub = APP_CARD_BEST_FOLDER;
    list_gci(best, store_one, &w);
}

/* the view (app_card_ghost_view): the course's ghosts the card shows, read at the set-up; and the store's fastest of the
 * course, kept up to date by the ghosts written since */
typedef struct { char rel[300]; uint32_t ms; uint8_t head[GHOST_HEAD_SIZE]; } view_ghost;
static view_ghost s_view[APP_CARD_VIEW_MAX];
static int s_view_n, s_view_on, s_view_wanted;   /* s_view_wanted: s_view[0] is the file asked for */
static int s_store_course = -1;
static uint32_t s_store_ms;
static int s_auto_course = -1;                   /* app_card_ghost_auto: the next ghost made is this course's best */
static char s_last[300];

typedef struct { int course; const char *wanted; view_ghost *all; int n, cap; } view_read;
static void view_one(void *u, const char *rel, const uint8_t *h)
{
    view_read *v = (view_read *)u;
    const uint8_t *g = h + GHOST_HEAD;
    if (g[1] != (uint8_t)v->course || !head_time(g))
        return;
    if (v->n == v->cap) {
        const int cap = v->cap ? 2 * v->cap : 32;
        view_ghost *m = (view_ghost *)realloc(v->all, (size_t)cap * sizeof *m);
        if (!m)
            return;
        v->all = m, v->cap = cap;
    }
    view_ghost *e = &v->all[v->n++];
    snprintf(e->rel, sizeof e->rel, "%s", rel);
    e->ms = ms_of(head_time(g));
    memcpy(e->head, g, GHOST_HEAD_SIZE);
}

uint32_t app_card_ghost_view(int course, const char *wanted)
{
    view_read v = {course, wanted && *wanted ? wanted : NULL, NULL, 0, 0};
    store_each(folder_of(KIND_GHOST), 0, view_one, &v);
    /* the wanted file first, then the fastest (a plain sort: the store's few ghosts of one course) */
    s_view_n = 0, s_view_wanted = 0;
    if (v.wanted)
        for (int i = 0; i < v.n; i++)
            if (!strcmp(v.all[i].rel, v.wanted)) {
                s_view[s_view_n++] = v.all[i];
                v.all[i] = v.all[--v.n];
                s_view_wanted = 1;
                break;
            }
    uint32_t best = s_view_wanted ? s_view[0].ms : 0;
    while (s_view_n < APP_CARD_VIEW_MAX && v.n > 0) {
        int k = 0;
        for (int i = 1; i < v.n; i++)
            if (v.all[i].ms < v.all[k].ms)
                k = i;
        s_view[s_view_n++] = v.all[k];
        v.all[k] = v.all[--v.n];
    }
    for (int i = 0; i < s_view_n; i++)
        if (!best || s_view[i].ms < best)
            best = s_view[i].ms;
    free(v.all);
    s_view_on = 1;
    s_store_course = course, s_store_ms = best;
    app_say("card: the ghost store's view: course %d, %d ghost(s) on the card%s, the fastest %u ms", course, s_view_n,
            s_view_wanted ? " (the one asked for first)" : wanted && *wanted ? " (the one asked for is not in the store)" : "",
            best);
    for (int i = 0; i < s_view_n; i++)
        app_say("card: the view's ghost %d: %s, %u'%02u\"%03u", i, s_view[i].rel, s_view[i].ms / 60000u,
                s_view[i].ms / 1000u % 60u, s_view[i].ms % 1000u);
    return best;
}
void app_card_ghost_view_end(void) { s_view_on = 0, s_view_n = 0, s_view_wanted = 0; }
const uint8_t *app_card_ghost_view_wanted(void) { return s_view_on && s_view_wanted ? s_view[0].head : NULL; }
uint32_t app_card_store_best(int course) { return course == s_store_course ? s_store_ms : 0; }
void app_card_ghost_auto(int course) { s_auto_course = course; }
const char *app_card_ghost_last(void) { return s_last; }

/* the Best folder made (an auto-saved best's place) */
static void make_best_folder(void)
{
    char path[1300];
    if (app_path_file(APP_PATH_GHOSTS, APP_CARD_BEST_FOLDER, 1, path, sizeof path) != 0 || file_exists(path))
        return;
#if defined(_WIN32)
    CreateDirectoryA(path, NULL);
#else
    mkdir(path, 0777);
#endif
}

/* a new folder file's place: Dolphin's name, in the Best folder for an auto-saved best, under a name no file of the
 * folder has (the game's names come from the console's clock, which this program's runs repeat: "-2", "-3" ...) */
static void store_name(card_file *f)
{
    char name[40], base[120], rel[200], path[1300];
    name_of(f, name, sizeof name);
    disk_name(name, base, sizeof base);
    const char *sub = f->kind == KIND_GHOST && f->best ? APP_CARD_BEST_FOLDER SEP : "";
    snprintf(rel, sizeof rel, "%s%s", sub, base);
    for (int k = 2; k < 1000; k++) {
        if (app_path_file(s_kinds[f->kind].folder, rel, 0, path, sizeof path) != 0 || !file_exists(path))
            break;
        snprintf(rel, sizeof rel, "%s%.*s-%d.gci", sub, (int)(strlen(base) - 4), base, k);
    }
    snprintf(f->disk, sizeof f->disk, "%s", rel);
}

/* an auto-saved best written: the course's other auto-saved bests removed (only the Best folder's: a ghost the player
 * kept is never touched) */
typedef struct { int course; const char *keep; } best_drop;
static void drop_one(void *u, const char *rel, const uint8_t *h)
{
    const best_drop *b = (const best_drop *)u;
    char path[1300];
    if (h[GHOST_HEAD + 1] != (uint8_t)b->course || !strcmp(rel, b->keep) ||
        app_path_file(APP_PATH_GHOSTS, rel, 0, path, sizeof path) != 0)
        return;
    if (remove(path) == 0)
        app_say("card: the course's earlier auto-saved best removed: %s", path);
    else
        app_say("card: the course's earlier auto-saved best %s could not be removed", path);
}
static void ghost_written(card_file *f)
{
    const uint8_t *g = f->bytes + GHOST_HEAD;
    const uint32_t ms = ms_of(head_time(g));
    snprintf(s_last, sizeof s_last, "%s", f->disk);
    if (g[1] == (uint8_t)s_store_course && ms && (!s_store_ms || ms < s_store_ms))
        s_store_ms = ms;
    if (f->best) {
        const best_drop b = {f->best_course, f->disk};
        store_each(folder_of(KIND_GHOST), 1, drop_one, (void *)&b);
    }
}

/* the file's .gci written beside its place and moved over it; 0, or -1 (said) */
static int put_file(card_file *f, const char *how)
{
    f->written = 0;
    char name[40];
    name_of(f, name, sizeof name);
    if (!folder_of(f->kind)[0]) {
        app_say("card: %s (%s) kept for this session only: no %s folder", name, how,
                f->kind == KIND_GHOST ? "Ghosts" : "Saves (progression)");
        return 0;
    }
    if (f->best)
        make_best_folder();
    if (!f->disk[0])
        store_name(f);
    char path[1300], tmp[1320];
    if (app_path_file(s_kinds[f->kind].folder, f->disk, 1, path, sizeof path) != 0) {
        app_say("card: %s not written: its folder cannot be made", name);
        return -1;
    }
    snprintf(tmp, sizeof tmp, "%s.native-tmp", path);
    FILE *o = fopen(tmp, "wb");
    const size_t all = ENTRY + f->size;
    int ok = o && fwrite(f->bytes, 1, all, o) == all;
    if (o && fclose(o) != 0)
        ok = 0;
    if (ok) {
#if defined(_WIN32)
        remove(path);   /* (rename does not replace on Windows) */
#endif
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        app_say("card: %s not written to %s (%s)", name, path, how);
        return -1;
    }
    app_say("card: %s written: %s (%s%s)", name, path, how, f->best ? "; the course's auto-saved best" : "");
    if (f->kind == KIND_GHOST) {
        ghost_written(f);
        __atomic_add_fetch(&s_changes, 1, __ATOMIC_RELEASE);
    }
    return 0;
}
static void remove_file(card_file *f)
{
    char path[1300], name[40];
    name_of(f, name, sizeof name);
    if (folder_of(f->kind)[0] && f->disk[0] && app_path_file(s_kinds[f->kind].folder, f->disk, 0, path, sizeof path) == 0) {
        if (remove(path) != 0)
            app_say("card: %s's file %s could not be removed", name, path);
        else
            app_say("card: %s removed: %s", name, path);
        if (f->kind == KIND_GHOST)
            __atomic_add_fetch(&s_changes, 1, __ATOMIC_RELEASE);
    }
    free(f->bytes);
    memset(f, 0, sizeof *f);
}

/* a .gci of the folder's kind read whole: 0, or -1 (not this game's, not the kind's, not whole: left out) */
static int gci_read(const char *path, int kind, uint8_t **bytes, uint32_t *size)
{
    FILE *in = fopen(path, "rb");
    if (!in)
        return -1;
    uint8_t e[ENTRY];
    int r = -1;
    if (fread(e, 1, ENTRY, in) == ENTRY && !memcmp(e, "GFZE", 4) && !memcmp(e + 4, "8P", 2)) {
        char n[33];
        snprintf(n, sizeof n, "%.32s", (const char *)e + DE_NAME);
        const uint32_t blocks = be16(e + DE_LENGTH);
        if (kind_named(n) == kind && blocks >= 1 && blocks <= CARD_BLOCKS) {
            uint8_t *b = (uint8_t *)malloc(ENTRY + blocks * SECTOR);
            if (b) {
                memcpy(b, e, ENTRY);
                if (fread(b + ENTRY, 1, blocks * SECTOR, in) == blocks * SECTOR && fgetc(in) == EOF)
                    *bytes = b, *size = blocks * SECTOR, r = 0;
                else
                    free(b);
            }
        }
    }
    fclose(in);
    return r;
}

static card_file *named(const char *n);
/* one file of a folder (its place under the folder: a name, or "Best/NAME"): taken onto the card when the card has no
 * file of its name */
static void folder_file(int kind, const char *dir, const char *file)
{
    for (int i = 0; i < CARD_FILES - 2; i++)
        if (s_more[i].present && s_more[i].kind == kind && !strcmp(s_more[i].disk, file)) {
            s_more[i].seen = 1;   /* (on the card already: the card's copy is the same or the newer) */
            return;
        }
    char path[1300];
    snprintf(path, sizeof path, "%s%s%s", dir, SEP, file);
    uint8_t *b = NULL;
    uint32_t size = 0;
    if (gci_read(path, kind, &b, &size) != 0)
        return;
    char n[33];
    snprintf(n, sizeof n, "%.32s", (const char *)b + DE_NAME);
    if (named(n)) {
        app_say("card: %s left out: the card has a file named %s already", path, n);
        free(b);
        return;
    }
    for (int i = 0; i < CARD_FILES - 2; i++)
        if (!s_more[i].present) {
            card_file *f = &s_more[i];
            memset(f, 0, sizeof *f);
            f->present = 1, f->kind = kind, f->size = size, f->bytes = b, f->seen = 1;
            snprintf(f->disk, sizeof f->disk, "%s", file);
            const size_t sub = strlen(APP_CARD_BEST_FOLDER);
            if (kind == KIND_GHOST && !strncmp(file, APP_CARD_BEST_FOLDER, sub) && (file[sub] == '/' || file[sub] == '\\'))
                f->best = 1, f->best_course = ENTRY + size > GHOST_HEAD + 1 ? b[GHOST_HEAD + 1] : -1;
            return;
        }
    app_say("card: %s left out: the card holds %d files", path, CARD_FILES);
    free(b);
}
/* a file of the Saves folder: a replay, the garage data or an emblem by its card name (gci_read leaves out the other
 * kinds' files, the save's record among them) */
static void saves_file(void *u, const char *dir, const char *name)
{
    (void)u;
    for (int k = KIND_GHOST + 1; k < KINDS; k++)
        if (s_kinds[k].folder == APP_PATH_SAVES)
            folder_file(k, dir, name);
}

/* the folders read at a mount: the card's ghosts are the store's view (app_card_ghost_view: none without one), its
 * replays, garage data and emblems what the Saves folder holds (a file the game has open or not yet written out stays) */
/* the original game's card: no set-up of ours asks for a view, so the card shows the store as a card full of ghosts
 * would: each course's fastest APP_CARD_VIEW_MAX, at most ORIGINAL_GHOSTS files (room left for the save, replays,
 * garage data and emblems). The game's own Time Attack lists them (fn_1_EB330) and offers the course's */
#define ORIGINAL_GHOSTS 96
static void view_any(void *u, const char *rel, const uint8_t *h)
{
    view_read *v = (view_read *)u;
    const int course = v->course;
    v->course = h[GHOST_HEAD + 1];   /* (view_one keeps a ghost of v->course: this one's own) */
    view_one(u, rel, h);
    v->course = course;
}
static void original_ghosts(const char *ghosts)
{
    view_read v = {-1, NULL, NULL, 0, 0};
    store_each(ghosts, 0, view_any, &v);
    uint8_t per[256] = {0};
    int shown = 0;
    while (v.n > 0 && shown < ORIGINAL_GHOSTS) {   /* the fastest first */
        int k = 0;
        for (int i = 1; i < v.n; i++)
            if (v.all[i].ms < v.all[k].ms)
                k = i;
        const uint8_t c = v.all[k].head[1];
        if (per[c] < APP_CARD_VIEW_MAX)
            per[c]++, shown++, folder_file(KIND_GHOST, ghosts, v.all[k].rel);
        v.all[k] = v.all[--v.n];
    }
    free(v.all);
    static int s_said = -1;
    if (shown != s_said)
        app_say("card: the original game's card shows %d ghost(s) of the store (each course's fastest %d)", s_said = shown,
                APP_CARD_VIEW_MAX);
}

static void read_folders(void)
{
    for (int i = 0; i < CARD_FILES - 2; i++)
        s_more[i].seen = 0;
    const char *ghosts = folder_of(KIND_GHOST);
    extern int app_original_on;
    if (ghosts[0] && s_view_on)
        for (int i = 0; i < s_view_n; i++)
            folder_file(KIND_GHOST, ghosts, s_view[i].rel);
    else if (ghosts[0] && app_original_on)
        original_ghosts(ghosts);
    if (folder_of(KIND_REPLAY)[0])
        list_gci(folder_of(KIND_REPLAY), saves_file, NULL);
    for (int i = 0; i < CARD_FILES - 2; i++) {
        card_file *f = &s_more[i];
        if (f->present && !f->seen && !f->open && !f->written && f->disk[0] && folder_of(f->kind)[0]) {
            free(f->bytes);   /* (its .gci is gone from the folder or out of the view: the store keeps it) */
            memset(f, 0, sizeof *f);
        }
    }
}

/* the present file named n (the save's two by their numbers) */
static card_file *named(const char *n)
{
    if (!n)
        return NULL;
    for (int i = 0; i < 2; i++)
        if (!strncmp(n, s_names[i], 32))
            return file_no(i);
    for (int i = 0; i < CARD_FILES - 2; i++)
        if (s_more[i].present && !strncmp(n, (const char *)s_more[i].bytes + DE_NAME, 32))
            return &s_more[i];
    return NULL;
}
static card_file *file_named(uintptr_t name) { return named((const char *)app_hostp(name)); }

static uint32_t blocks_used(void)
{
    uint32_t used = 0;
    for (int i = 0; i < CARD_FILES; i++) {
        const card_file *f = file_no(i);
        if (f)
            used += be16(f->bytes + DE_LENGTH);
    }
    return used;
}

/* ---- the card ---- */
void CARDInit(void)
{
    /* each channel's disc ID pointer (__CARDBlock[chan] +0x10C; __CARDSetDiskID(OSGetDiskID())): the disc's ID at
     * 0x80000000. _prolog copies it (fn_8002A7AC) and gives the card its own maker code (fn_8002A7C4) */
    for (uint32_t chan = 0; chan < 2; chan++)
        app_w32(block_of((int32_t)chan) + 0x10Cu, 0x80000000u);
}

int32_t CARDProbeEx(int32_t chan, uintptr_t mem, uintptr_t sector)
{
    if (chan != 0)
        return CARD_RESULT_NOCARD;
    if (mem)
        app_w32(app_ga(mem), CARD_MBITS);
    if (sector)
        app_w32(app_ga(sector), SECTOR);
    return CARD_RESULT_READY;
}

int32_t CARDMountAsync(int32_t chan, uintptr_t work, uintptr_t detach, uintptr_t attach)
{
    (void)work, (void)detach;
    if (chan != 0)
        return done(chan, CARD_RESULT_NOCARD, 0);
    s_mounted = 1;
    refresh();
    read_folders();
    return done(chan, CARD_RESULT_READY, attach);
}

int32_t CARDUnmount(int32_t chan)
{
    if (chan != 0)
        return done(chan, CARD_RESULT_NOCARD, 0);
    s_mounted = 0;
    for (int i = 0; i < CARD_FILES; i++) {
        card_file *f = slot_no(i);
        if (f->present && f->kind != KIND_SAVE && f->written)
            put_file(f, "the card unmounted");
        f->open = 0;
    }
    return done(chan, CARD_RESULT_READY, 0);
}

int32_t CARDCheck(int32_t chan) { return done(chan, chan == 0 && s_mounted ? CARD_RESULT_READY : CARD_RESULT_NOCARD, 0); }
int32_t CARDCheckAsync(int32_t chan, uintptr_t cb)
{
    return chan == 0 && s_mounted ? done(chan, CARD_RESULT_READY, cb) : done(chan, CARD_RESULT_NOCARD, 0);
}
int32_t CARDGetResultCode(int32_t chan) { return chan == 0 ? s_result[0] : CARD_RESULT_NOCARD; }
int32_t __CARDSync(int32_t chan) { return chan == 0 ? s_result[0] : CARD_RESULT_NOCARD; }

int32_t CARDFreeBlocks(int32_t chan, uintptr_t bytes, uintptr_t files)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    uint32_t n = 0;
    for (int i = 0; i < CARD_FILES; i++)
        n += file_no(i) != NULL;
    if (bytes)
        app_w32(app_ga(bytes), (CARD_BLOCKS - blocks_used()) * SECTOR);
    if (files)
        app_w32(app_ga(files), CARD_FILES - n);
    return done(chan, CARD_RESULT_READY, 0);
}

/* the card's serial number: the save's four words (the top of the u64 first: 0x2066, 0x2060, 0x7580, 0x2200, as
 * B03CC's state 23 compares them), so the save on this card is the game's own */
int32_t CARDGetSerialNo(int32_t chan, uintptr_t out)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    refresh();
    const card_file *f = file_no(0) ? file_no(0) : file_no(1);
    const uint8_t *s = f ? f->bytes + ENTRY : NULL;
    const uint64_t serial = s ? (uint64_t)be16(s + 0x2066) << 48 | (uint64_t)be16(s + 0x2060) << 32 |
                                    (uint64_t)be16(s + 0x7580) << 16 | be16(s + 0x2200)
                              : 0;
    app_w32(app_ga(out), (uint32_t)(serial >> 32));
    app_w32(app_ga(out) + 4, (uint32_t)serial);
    return done(chan, CARD_RESULT_READY, 0);
}

int32_t CARDFormatAsync(int32_t chan, uintptr_t cb) { return done(chan, chan == 0 ? CARD_RESULT_NOPERM : CARD_RESULT_NOCARD, chan == 0 ? cb : 0); }

/* ---- files: CARDFileInfo is chan, fileNo, offset, length, iBlock ---- */
static void file_info(uintptr_t fi, card_file *f)
{
    const uint32_t g = app_ga(fi);
    app_w32(g + 0x0, 0);
    app_w32(g + 0x4, (uint32_t)number_of(f));
    app_w32(g + 0x8, 0);
    app_w32(g + 0xC, be16(f->bytes + DE_LENGTH) * SECTOR);
    app_w16(g + 0x10, be16(f->bytes + DE_START));
}
static card_file *file_of(uintptr_t fi, int32_t *chan)
{
    *chan = (int32_t)app_r32(app_ga(fi));
    card_file *f = file_no((int32_t)app_r32(app_ga(fi) + 4));
    return *chan == 0 && f && f->open ? f : NULL;
}

int32_t CARDOpen(int32_t chan, uintptr_t name, uintptr_t fi)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    refresh();
    card_file *f = file_named(name);
    if (logging())
        app_say("card: CARDOpen %.32s", (const char *)app_hostp(name));
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, 0);
    file_info(fi, f);
    f->open = 1;
    return done(chan, CARD_RESULT_READY, 0);
}

/* SDK __CARDCreate's entry: the disc's game and maker (as f_zero.dat's), the name, public, no icon nor comment,
 * the icon speed fast, the time; the save's blocks first, the others' after all the card holds */
int32_t CARDCreateAsync(int32_t chan, uintptr_t name, uint32_t size, uintptr_t fi, uintptr_t cb)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    refresh();
    const char *n = (const char *)app_hostp(name);
    const int kind = kind_named(n);
    if (kind < 0 || size == 0 || size % SECTOR || (kind == KIND_SAVE && size != SAVE_SIZE))
        return done(chan, CARD_RESULT_INSSPACE, cb);
    if (named(n))
        return done(chan, CARD_RESULT_EXIST, cb);
    if (size / SECTOR > CARD_BLOCKS - blocks_used())
        return done(chan, CARD_RESULT_INSSPACE, cb);
    card_file *f = NULL;
    uint16_t start;
    if (kind == KIND_SAVE) {
        const int no = strncmp(n, s_names[0], 32) ? 1 : 0;
        f = slot_no(no);
        start = (uint16_t)(5 + 4 * no);
    } else {
        for (int i = 0; i < CARD_FILES - 2 && !f; i++)
            if (!s_more[i].present)
                f = &s_more[i];
        if (!f)
            return done(chan, CARD_RESULT_NOENT, cb);
        uint8_t *b = (uint8_t *)malloc(ENTRY + size);
        if (!b)
            return done(chan, CARD_RESULT_INSSPACE, cb);
        start = (uint16_t)(5 + 8 + blocks_used());
        memset(f, 0, sizeof *f);
        f->bytes = b, f->size = size, f->kind = kind;
        if (kind == KIND_GHOST && s_auto_course >= 0) {   /* (app_card_ghost_auto: the course's auto-saved best) */
            f->best = 1, f->best_course = s_auto_course;
            s_auto_course = -1;
            app_say("card: %.32s is the auto-saved best of course %d (the Best folder)", n, f->best_course);
        }
    }
    memset(f->bytes, 0, ENTRY + f->size);
    uint8_t *e = f->bytes;
    memcpy(e, "GFZE", 4), memcpy(e + 4, "8P", 2), e[6] = 0xFF;
    strncpy((char *)e + DE_NAME, n, 32);
    put32(e + DE_TIME, now_seconds());
    put32(e + DE_ICON_ADDR, 0xFFFFFFFFu);
    put16(e + DE_ICON_SPEED, 3);
    e[DE_PERMISSION] = 0x04;
    put16(e + DE_START, start);
    put16(e + DE_LENGTH, (uint16_t)(f->size / SECTOR));
    put16(e + 0x3A, 0xFFFF);
    put32(e + DE_COMMENT, 0xFFFFFFFFu);
    f->present = 1, f->open = 1, f->written = 0;
    file_info(fi, f);
    if (logging())
        app_say("card: %.32s made (%u blocks)", n, size / SECTOR);
    return done(chan, CARD_RESULT_READY, cb);
}
int32_t CARDCreate(int32_t chan, uintptr_t name, uint32_t size, uintptr_t fi)
{
    return CARDCreateAsync(chan, name, size, fi, 0);
}

int32_t CARDClose(uintptr_t fi)
{
    int32_t chan;
    card_file *f = file_of(fi, &chan);
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, 0);
    f->open = 0;
    if (f->kind != KIND_SAVE && f->written)
        put_file(f, "written and closed");
    else if (f == slot_no(0) && f->written)
        commit(f, "f_zero.dat written and closed");
    return done(chan, CARD_RESULT_READY, 0);
}

int32_t CARDReadAsync(uintptr_t fi, uintptr_t buf, int32_t length, int32_t offset, uintptr_t cb)
{
    int32_t chan;
    card_file *f = file_of(fi, &chan);
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, 0);
    if (offset < 0 || length < 0 || (uint32_t)offset + (uint32_t)length > f->size)
        return done(chan, CARD_RESULT_LIMIT, 0);
    memcpy(app_g(app_ga(buf)), f->bytes + ENTRY + offset, (size_t)length);
    gfx_mem_written(app_ga(buf), (uint32_t)length);
    xferred(chan, (uint32_t)length);
    return done(chan, CARD_RESULT_READY, cb);
}

int32_t CARDWriteAsync(uintptr_t fi, uintptr_t buf, int32_t length, int32_t offset, uintptr_t cb)
{
    int32_t chan;
    card_file *f = file_of(fi, &chan);
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, 0);
    if (offset < 0 || length < 0 || (uint32_t)offset + (uint32_t)length > f->size)
        return done(chan, CARD_RESULT_LIMIT, 0);
    memcpy(f->bytes + ENTRY + offset, app_g(app_ga(buf)), (size_t)length);
    f->written = 1;
    put32(f->bytes + DE_TIME, now_seconds());
    xferred(chan, (uint32_t)length);
    return done(chan, CARD_RESULT_READY, cb);
}

/* a delete of the save leaves the record on the disk as it is: the file goes from the card in memory (the save's rename
 * follows); a folder's file is removed from its folder */
static int32_t delete_file(int32_t chan, card_file *f, uintptr_t cb)
{
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, cb);
    if (f->kind != KIND_SAVE)
        remove_file(f);
    else
        f->present = f->open = f->written = 0;
    return done(chan, CARD_RESULT_READY, cb);
}
int32_t CARDDeleteAsync(int32_t chan, uintptr_t name, uintptr_t cb)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    refresh();
    return delete_file(chan, file_named(name), cb);
}
int32_t CARDFastDeleteAsync(int32_t chan, int32_t no, uintptr_t cb)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    return delete_file(chan, file_no(no), cb);
}

/* the save's last step: f_zero.000 renamed f_zero.dat, the record; a folder's file renamed within its kind (its .gci
 * written by the new name, the old one removed) */
int32_t CARDRenameAsync(int32_t chan, uintptr_t from, uintptr_t to, uintptr_t cb)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    const char *nf = (const char *)app_hostp(from), *nt = (const char *)app_hostp(to);
    card_file *a = file_named(from);
    if (!a)
        return done(chan, CARD_RESULT_NOFILE, cb);
    if (kind_named(nt) != a->kind || !strncmp(nf, nt, 32))
        return done(chan, CARD_RESULT_NOPERM, cb);
    if (named(nt))
        return done(chan, CARD_RESULT_EXIST, cb);
    if (a->kind == KIND_SAVE) {
        const int b = strncmp(nt, s_names[0], 32) ? 1 : 0;
        card_file *fb = slot_no(b);
        memcpy(fb->bytes, a->bytes, FILE_SIZE);
        fb->present = a->present, fb->open = a->open, fb->written = a->written;
        memset(fb->bytes + DE_NAME, 0, 32);
        strncpy((char *)fb->bytes + DE_NAME, s_names[b], 32);
        a->present = a->open = a->written = 0;
        if (b == 0)
            commit(fb, "f_zero.000 renamed f_zero.dat");
        return done(chan, CARD_RESULT_READY, cb);
    }
    char old[sizeof a->disk];
    snprintf(old, sizeof old, "%s", a->disk);
    memset(a->bytes + DE_NAME, 0, 32);
    strncpy((char *)a->bytes + DE_NAME, nt, 32);
    a->disk[0] = 0;
    char path[1300];
    if (put_file(a, "renamed") == 0 && old[0] && strcmp(old, a->disk) && folder_of(a->kind)[0] &&
        app_path_file(s_kinds[a->kind].folder, old, 0, path, sizeof path) == 0)
        remove(path);
    return done(chan, CARD_RESULT_READY, cb);
}

/* ---- the status: the SDK's __CARDUpdateIconOffsets, CARDGetStatus and CARDSetStatusAsync over the entry ---- */
static void icon_offsets(uint8_t *e, uint8_t *st)
{
    uint32_t off = be32(e + DE_ICON_ADDR);
    if (off == 0xFFFFFFFFu) {
        e[DE_BANNER_FORMAT] = 0;
        put16(e + DE_ICON_FORMAT, 0);
        put16(e + DE_ICON_SPEED, 0);
        off = 0;
    }
    switch (e[DE_BANNER_FORMAT] & 3) {
    case 1: /* C8 */
        put32(st + ST_OFF_BANNER, off), off += 96 * 32;
        put32(st + ST_OFF_BANNER_TLUT, off), off += 2 * 256;
        break;
    case 2: /* RGB5A3 */
        put32(st + ST_OFF_BANNER, off), off += 2 * 96 * 32;
        put32(st + ST_OFF_BANNER_TLUT, 0xFFFFFFFFu);
        break;
    default:
        put32(st + ST_OFF_BANNER, 0xFFFFFFFFu);
        put32(st + ST_OFF_BANNER_TLUT, 0xFFFFFFFFu);
        break;
    }
    int tlut = 0;
    const uint16_t formats = be16(e + DE_ICON_FORMAT);
    for (int i = 0; i < 8; i++) {
        switch ((formats >> (2 * i)) & 3) {
        case 1: put32(st + ST_OFF_ICON + 4 * i, off), off += 32 * 32, tlut = 1; break;
        case 2: put32(st + ST_OFF_ICON + 4 * i, off), off += 2 * 32 * 32; break;
        default: put32(st + ST_OFF_ICON + 4 * i, 0xFFFFFFFFu); break;
        }
    }
    if (tlut)
        put32(st + ST_OFF_ICON_TLUT, off), off += 2 * 256;
    else
        put32(st + ST_OFF_ICON_TLUT, 0xFFFFFFFFu);
    put32(st + ST_OFF_DATA, off);
}

int32_t CARDGetStatus(int32_t chan, int32_t no, uintptr_t stat)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    refresh();
    card_file *f = file_no(no);
    if (!f && no > 1) {   /* (the list asks for every number: an empty one unlogged) */
        s_result[0] = CARD_RESULT_NOFILE;
        return CARD_RESULT_NOFILE;
    }
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, 0);
    uint8_t *st = app_g(app_ga(stat)), *e = f->bytes;
    memcpy(st + ST_GAME, e, 4);
    memcpy(st + ST_COMPANY, e + 4, 2);
    put32(st + ST_LENGTH, be16(e + DE_LENGTH) * SECTOR);
    memcpy(st + ST_NAME, e + DE_NAME, 32);
    memcpy(st + ST_TIME, e + DE_TIME, 4);
    icon_offsets(e, st);
    st[ST_BANNER_FORMAT] = e[DE_BANNER_FORMAT];
    memcpy(st + ST_ICON_ADDR, e + DE_ICON_ADDR, 4);
    memcpy(st + ST_ICON_FORMAT, e + DE_ICON_FORMAT, 2);
    memcpy(st + ST_ICON_SPEED, e + DE_ICON_SPEED, 2);
    memcpy(st + ST_COMMENT, e + DE_COMMENT, 4);
    return done(chan, CARD_RESULT_READY, 0);
}

int32_t CARDSetStatusAsync(int32_t chan, int32_t no, uintptr_t stat, uintptr_t cb)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    card_file *f = file_no(no);
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, cb);
    uint8_t *st = app_g(app_ga(stat)), *e = f->bytes;
    e[DE_BANNER_FORMAT] = st[ST_BANNER_FORMAT];
    memcpy(e + DE_ICON_ADDR, st + ST_ICON_ADDR, 4);
    memcpy(e + DE_ICON_FORMAT, st + ST_ICON_FORMAT, 2);
    memcpy(e + DE_ICON_SPEED, st + ST_ICON_SPEED, 2);
    memcpy(e + DE_COMMENT, st + ST_COMMENT, 4);
    icon_offsets(e, st);
    if (be32(e + DE_ICON_ADDR) == 0xFFFFFFFFu)
        put16(e + DE_ICON_SPEED, (uint16_t)((be16(e + DE_ICON_SPEED) & ~3u) | 3u));   /* CARDSetIconSpeed(0, FAST) */
    put32(e + DE_TIME, now_seconds());   /* OSTicksToSeconds(OSGetTime()) */
    f->written = 1;
    if (f->kind != KIND_SAVE && !f->open)
        put_file(f, "its status set");
    else if (f == slot_no(0) && !f->open)
        commit(f, "f_zero.dat's status set");
    return done(chan, CARD_RESULT_READY, cb);
}

/* CARDSetAttributesAsync (main.dol fn_80030754: the entry's permission byte, through __CARDGetStatusEx and
 * __CARDSetStatusExAsync) */
int32_t fn_80030754(int32_t chan, int32_t no, uint32_t attr, uintptr_t cb)
{
    if (chan != 0 || !s_mounted)
        return done(chan, CARD_RESULT_NOCARD, 0);
    card_file *f = file_no(no);
    if (!f)
        return done(chan, CARD_RESULT_NOFILE, cb);
    f->bytes[DE_PERMISSION] = (uint8_t)attr;
    f->written = 1;
    if (f->kind != KIND_SAVE && !f->open)
        put_file(f, "its attributes set");
    else if (f == slot_no(0) && !f->open)
        commit(f, "f_zero.dat's attributes set");
    return done(chan, CARD_RESULT_READY, cb);
}

/* main.dol's small CARD functions with no C in the decomp, translated as their assembly reads:
 *   fn_8002A744: lhz r3, lbl_801A6BC0; blr                                   (the card library's mode word)
 *   fn_8002A74C: the word set to the argument when it is 0 or 1; the old word returned
 *   fn_8002C0A0: lwz r3, 0xB8(__CARDBlock + chan * 0x110); blr             (CARDGetXferredBytes)
 *   fn_80019C48: lis r3, 0x8000; blr                                          (DVDGetCurrentDiskID: the disc's ID; only
 *                the card driver calls it, to compare a file's game code with the disc's) */
uint32_t fn_8002A744(void) { return app_r16(FAST_MODE); }
uint32_t fn_8002A74C(uint32_t mode)
{
    const uint16_t old = app_r16(FAST_MODE);
    const int32_t m = (int32_t)(uint16_t)mode;
    if (m >= 0 && m < 2)
        app_w16(FAST_MODE, (uint16_t)mode);
    return old;
}
uint32_t fn_8002C0A0(int32_t chan) { return app_r32(block_of(chan) + XFERRED); }
uintptr_t fn_80019C48(void) { return (uintptr_t)app_g(0x80000000u); }

/* ---- the Time Attack page's list: every ghost of the store, read on a thread of its own ---- */
typedef struct { uint8_t course; uint32_t time; int automatic; char rel[260]; } list_ghost;
typedef struct { list_ghost *e; int n, cap; } ghost_list;
static ghost_list s_lists[2];
static int s_list_pub = -1;                   /* the list published (-1 none yet) */
static int s_list_running, s_list_for = -1;   /* a read under way; the changes it was started for */
static char s_list_dir[1100];

static void list_one(void *u, const char *rel, const uint8_t *h)
{
    ghost_list *l = (ghost_list *)u;
    const uint8_t *g = h + GHOST_HEAD;
    if (!head_time(g))
        return;
    if (l->n == l->cap) {
        const int cap = l->cap ? 2 * l->cap : 64;
        list_ghost *m = (list_ghost *)realloc(l->e, (size_t)cap * sizeof *m);
        if (!m)
            return;
        l->e = m, l->cap = cap;
    }
    list_ghost *e = &l->e[l->n++];
    e->course = g[1], e->time = head_time(g);
    const size_t sub = strlen(APP_CARD_BEST_FOLDER);
    e->automatic = !strncmp(rel, APP_CARD_BEST_FOLDER, sub) && (rel[sub] == '/' || rel[sub] == '\\');
    snprintf(e->rel, sizeof e->rel, "%s", rel);
}

#if defined(_WIN32)
static DWORD WINAPI list_thread(LPVOID arg)
#else
static void *list_thread(void *arg)
#endif
{
    ghost_list *l = (ghost_list *)arg;
    l->n = 0;
    store_each(s_list_dir, 0, list_one, l);
    __atomic_store_n(&s_list_pub, (int)(l - s_lists), __ATOMIC_RELEASE);
    __atomic_store_n(&s_list_running, 0, __ATOMIC_RELEASE);
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

int app_card_ghosts(uint32_t course, app_card_ghost *out, int max, int again)
{
    if (again)
        __atomic_add_fetch(&s_changes, 1, __ATOMIC_RELEASE);
    const int changes = __atomic_load_n(&s_changes, __ATOMIC_ACQUIRE);
    const int pub = __atomic_load_n(&s_list_pub, __ATOMIC_ACQUIRE);
    const char *dir = app_path(APP_PATH_GHOSTS);
    if (changes != s_list_for && dir[0] && !__atomic_load_n(&s_list_running, __ATOMIC_ACQUIRE)) {
        s_list_for = changes;
        snprintf(s_list_dir, sizeof s_list_dir, "%s", dir);
        ghost_list *l = &s_lists[pub == 0 ? 1 : 0];   /* (the one not published: the page reads only on this thread) */
        __atomic_store_n(&s_list_running, 1, __ATOMIC_RELEASE);
#if defined(_WIN32)
        HANDLE h = CreateThread(NULL, 256 * 1024, list_thread, l, 0, NULL);
        if (h)
            CloseHandle(h);
        else
#else
        pthread_t t;
        if (pthread_create(&t, NULL, list_thread, l) == 0)
            pthread_detach(t);
        else
#endif
            __atomic_store_n(&s_list_running, 0, __ATOMIC_RELEASE);
    }
    if (pub < 0)
        return dir[0] ? -1 : 0;
    /* the course's ghosts, fastest first (inserted in order: a course has few) */
    const ghost_list *l = &s_lists[pub];
    int n = 0;
    for (int i = 0; i < l->n; i++) {
        const list_ghost *e = &l->e[i];
        if (e->course != course)
            continue;
        const uint32_t ms = ms_of(e->time);
        int at = n;
        while (at > 0 && ms_of(out[at - 1].time) > ms)
            at--;
        if (at >= max)
            continue;
        for (int k = (n < max ? n : max - 1); k > at; k--)
            out[k] = out[k - 1];
        out[at].time = e->time, out[at].automatic = e->automatic;
        snprintf(out[at].file, sizeof out[at].file, "%s", e->rel);
        if (n < max)
            n++;
    }
    return n;
}

/* ---- an export: the store's file itself ---- */
int app_card_ghost_export(const char *file, const char *path, char *why, size_t n)
{
    char from[1300];
    if (!file || !*file || app_path_file(APP_PATH_GHOSTS, file, 0, from, sizeof from) != 0) {
        snprintf(why, n, "The ghost is not in the Ghosts folder.");
        return -1;
    }
    uint8_t *b = NULL;
    uint32_t size = 0;
    if (gci_read(from, KIND_GHOST, &b, &size) != 0 || size < GHOST_HEAD + GHOST_HEAD_SIZE - ENTRY || !ghost_head_ok(b)) {
        free(b);
        snprintf(why, n, "The ghost's file could not be read.");
        return -1;
    }
    char tmp[1320];
    snprintf(tmp, sizeof tmp, "%s.native-tmp", path);
    FILE *o = fopen(tmp, "wb");
    const size_t all = ENTRY + size;
    int ok = o && fwrite(b, 1, all, o) == all;
    if (o && fclose(o) != 0)
        ok = 0;
    free(b);
    if (ok) {
#if defined(_WIN32)
        remove(path);   /* (rename does not replace on Windows) */
#endif
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        snprintf(why, n, "The file could not be written there.");
        return -1;
    }
    app_say("card: the ghost %s exported to %s (%u bytes, as stored)", file, path, (unsigned)all);
    return 0;
}
