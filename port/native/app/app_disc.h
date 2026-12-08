/* app_disc.h: the player's disc: a plain disc image (ISO/GCM) read in place, or an extracted game folder (DIR/sys/...,
 * DIR/files/...) such as the one the launcher prepares.
 *
 * What app_disc_open takes (the player's "game disc" setting names either):
 *   a file      a plain GameCube image (ISO/GCM; told by its first bytes, not its name): the launcher's first look at it
 *               (port/native/disc disc_refusal: its kind, the header, the system files' places, GFZE01 disc 1 revision 0;
 *               RVZ, GCZ, WIA, CISO, WBFS, NKit and archives are refused with a sentence), then read in place: one handle,
 *               every read at its file's place in the image (positioned reads, so the races' two threads share it). The
 *               table the game sees is the image's own (the retail one, 75f27c43..., the same as a hand-extracted folder's
 *               sys/fst.bin), so a run from the image is byte-equal to one from that folder. Its main.dol is the retail one.
 *   a folder    a 0.6.5 launcher's data folder (DIR/recomp-game/GFZE01), its recomp-game folder, or a game folder itself.
 *               A launcher's prepared folder has the record beside it (recomp-game/prepared.json, disc_record.h): its cheap
 *               status is checked (the record against the pins, the 20 named files against the record), and the words the
 *               preparation wrote into main.dol and fze.sample.rel are put back to the stock words in memory at every read,
 *               so main.dol reads as the retail file the boot requires. A folder without a record (hand-extracted) is read as
 *               it is (app_boot.c prefers its main.dol.orig). Its table is DIR/sys/fst.bin; a file of the table is read from
 *               DIR/files/<its path>, kept open (KEPT_MOST); a table entry with no file there is an error when it is read.
 * Nothing is ever written to either, and no game byte leaves them: the native program reads the player's files in place.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_DISC_H
#define APP_DISC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct disc_word;   /* port/native/disc/disc_source.h */
struct disc_source; /* port/native/disc/disc_source.h */

/* F-Zero GX's retail executable (GFZE01 sys/main.dol), what the boot requires (app_boot.c) */
#define APP_DISC_RETAIL_DOL_SHA1 "421c88106697d3275a3fc26fb7a01bf6d816b271"

typedef struct app_disc_entry {
    uint8_t dir;       /* 1: a directory */
    uint32_t parent;   /* a directory's parent entry */
    uint32_t next;     /* a directory's end (one past its last entry) */
    uint32_t length;   /* a file's length */
    uint32_t disc_off; /* a file's offset on the retail disc (kept for DVDFileInfo.startAddr) */
    const char *name;  /* within the table's string block */
} app_disc_entry;

/* a mod's file over an entry (app_disc_overlay) */
typedef struct app_disc_over {
    char *host;       /* the mod's file (NULL: none over this entry) */
    uint32_t stock;   /* the disc's own length */
} app_disc_over;

typedef struct app_disc {
    char root[1024];   /* the folder (the game folder a data folder names), or the image's path */
    struct disc_source *image; /* a disc image read in place; NULL: a folder */
    double open_ms;    /* app_disc_open's time (the image's first look, or the record's status; the table) */
    uint8_t *fst;      /* sys/fst.bin */
    uint32_t count;
    app_disc_entry *e;
    uint32_t cwd;      /* the current directory (DVDChangeDir), entry 0 at boot */
    struct disc_word *words; /* a launcher's prepared folder: the words its record says were written, put back on reads */
    int nwords;
    struct app_disc_kept *kept; /* the files kept open between reads (app_disc.c), as an emulator keeps its disc image open */
    struct app_disc_over *over; /* mods' files laid over entries (app_disc_overlay), by entry; NULL: none */
    uint32_t nover;
} app_disc;

/* The game folder DIR names (the data folder's recomp-game/GFZE01, a recomp-game folder's GFZE01, or DIR) into out; a
 * file (an image) is copied as it is. 0, or -1 with a message on stderr. */
int app_disc_resolve(const char *dir, char *out, uint32_t size);

/* Opens PATH, an image or a folder (above); its table read. 0, or -1 with the sentence why on stderr ("disc: ..."). */
int app_disc_open(app_disc *d, const char *path);
void app_disc_close(app_disc *d);
/* Whether PATH is a usable game disc, without keeping it open (for the Storage page's check): what app_disc_open looks
 * at, and for a folder its header's game id, disc and revision, and the executable the boot takes is the retail one
 * (an image's 1.4 GB are not read: the reads stay a few MB). 0, or -1 with a plain sentence in why (n bytes). */
int app_disc_probe(const char *path, char *why, size_t n);

/* DVDConvertPathToEntrynum's rule: a path relative to the current directory (or absolute with '/'), case
 * insensitive, "." and ".." honoured. -1 when there is no such entry. */
int32_t app_disc_entry_of(const app_disc *d, const char *path);
/* the same from the directory `cwd`, the table's own current directory not read (a worker's thread, app_dvd.c) */
int32_t app_disc_entry_from(const app_disc *d, uint32_t cwd, const char *path);
/* The disc path of entry n under files/ ("stage/st01.gma.lz", '/' between, as the table spells it) into out; 0, or -1. */
int app_disc_name(const app_disc *d, uint32_t n, char *out, uint32_t size);
/* The host path of entry n (DIR/files/a/b) into out; 0, or -1 for a directory, a bad entry, or an image (which has no
 * host file per entry: read through app_disc_read*). */
int app_disc_host_path(const app_disc *d, uint32_t n, char *out, uint32_t size);
/* Reads len bytes at offset of entry n into buf. Returns the bytes read (short only at the file's end), or -1. */
int64_t app_disc_read(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len);
/* the same read on the caller's own thread, never handed to the races' I/O thread (app_disc_work): for a thread of the
 * program's own (the course map's machine colours, app_core.cpp), which must not take a race's I/O slot */
int64_t app_disc_read_here(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len);
/* ---- mods' files over the disc's (Create's Mods: app_mods.h; the recomp's launch key `overlay`, fzgx/mod_files.h) ----
 * Entry n reads as the host file `host` (its `length` bytes) from now on: its length in the table is the file's, every
 * read of it is the file's (opened, read at its place and closed in the read: any thread). The disc itself is never
 * written. Only before the game starts (the table is read without a lock). 0, or -1 (a directory, no such entry, no
 * memory). */
int app_disc_overlay(app_disc *d, uint32_t n, const char *host, uint32_t length);
/* 1 when entry n is a mod's file */
int app_disc_overlaid(const app_disc *d, uint32_t n);
/* the disc's own file under a mod's: its length, and a read of it on the caller's thread (a folder's file opened and closed,
 * never kept: the kept files stay the game's; counted apart, "aside"); an entry with no mod's file over it read the same way.
 * For the mods' import, which compares with the disc. */
uint32_t app_disc_stock_length(const app_disc *d, uint32_t n);
int64_t app_disc_read_stock(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len);
/* (gpu-1 piece 6) the renderer's walk's read: entry n as the game reads it (a mod's file where one is laid over it), on the
 * caller's own thread, a folder's file opened and closed (never kept), counted "aside" */
int64_t app_disc_read_aside(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len);
/* (gpu-1 C) what entry n's bytes are read from, one line into out: "mod <host path> <size> <time written>" (a mod's file),
 * "file <host path> <size> <time written>" (a game folder's) or "image <path> <size> <time written>"; 0, or -1 */
int app_disc_source(const app_disc *d, uint32_t n, char *out, uint32_t size);
/* the files opened and the reads served so far (the kept files' counts: a read of a kept file opens none) */
void app_disc_counts(const app_disc *d, uint64_t *opens, uint64_t *reads);
/* the counts with their times: the game's reads (app_disc_read, _here) and the walks' (_aside) apart */
typedef struct app_disc_stat {
    uint64_t opens, reads, bytes;   /* the game's: files opened (a folder's), reads, bytes */
    double read_ms, opening_ms;     /* the time inside those reads (summed over threads), the part of it in opens */
    uint64_t aside_reads, aside_bytes;
    double aside_ms;
    double open_ms;                 /* app_disc_open's */
} app_disc_stat;
void app_disc_stats(const app_disc *d, app_disc_stat *out);
/* A line "disc: WHAT at T ms: ..." with the time since the process started and the counts so far (the start, the
 * first race, the Garage's loads, the course switches: README "The disc's files kept open") */
void app_disc_mark(const app_disc *d, const char *what);
double app_disc_process_ms(void);   /* those lines' clock: the time since the process started, in ms */
/* A file of the disc's system area (boot.bin, bi2.bin, apploader.img, main.dol, fst.bin; a folder's main.dol.orig too)
 * whole, malloc'd; NULL when missing (an image has no main.dol.orig). */
uint8_t *app_disc_sys_file(const app_disc *d, const char *name, uint32_t *size);

/* Host work that touches nothing but its own buffers (a file's read, a hash, a decoding): run here, or, when the hook
 * is set (app_races.c), handed to its I/O thread while a background race gives the game thread back meanwhile. The
 * reads above go this way. */
extern void (*app_disc_off)(void (*work)(void *), void *arg);
void app_disc_work(void (*work)(void *), void *arg);

#ifdef __cplusplus
}
#endif
#endif
