/* disc_record.h: a 0.6.5 launcher's prepared game folder (Launcher.Core Files/DiscPrep.Record.cs, DiscPrep.Status.cs).
 *
 * The launcher's data folder holds recomp-game/GFZE01 (sys, files) and beside it recomp-game/prepared.json, the
 * record: which disc (its digest over the game files), which words were written into the copy with their stock
 * words, the SHA-256 of each named file as it stands, the folder's digest. The words are what makes the copy the
 * native program cannot boot as it is (main.dol is not the retail file): disc_prepared_open takes them back in memory
 * at every read (disc_folder_source), so the folder is read as the stock disc and never written.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef DISC_RECORD_H
#define DISC_RECORD_H
#include <stdint.h>
#include "disc_check.h"
#ifdef __cplusplus
extern "C" {
#endif

#define DISC_RECORD_NAME "prepared.json"
#define DISC_RECORD_FORMAT 2
#define DISC_RECORD_LARGEST (4 << 20)

typedef struct disc_record_hash {
    char *name;
    char sha256[65];
} disc_record_hash;

/* where a file no pin names has its last byte that is not zero (by its path under files/) */
typedef struct disc_record_end {
    char *path;
    int64_t end;
} disc_record_end;

typedef struct disc_record {
    int format;
    char game[16];
    int disc, revision;
    char content_sha256[65], folder_sha256[65], files_sha256[65];
    int files;
    int64_t bytes, files_bytes;
    disc_word *words; /* their strings owned here */
    int nwords;
    disc_record_hash *checked;
    int nchecked;
    char source[2048];
    int64_t source_bytes;
    disc_record_end *ends; /* sorted by path (ordinal); NULL in a record from before they were kept */
    int nends;
} disc_record;

/* The record in a file, as Record.Read takes it (the same members required, none read beyond 4 MiB). 0, or -1 with
 * why (then nothing to free). */
int disc_record_read(const char *path, disc_record *r, char *why);
void disc_record_free(disc_record *r);

/* ---- the prepared folder, found and looked at (Status's cheap part) ---- */
typedef enum disc_prepared_state { DISC_NOT_PREPARED, DISC_READY, DISC_STALE, DISC_DAMAGED } disc_prepared_state;

typedef struct disc_prepared {
    disc_prepared_state state;
    char message[1024];  /* Status's sentence */
    char file[1100];     /* the file a damaged state names */
    char game[2048];     /* the game folder (DIR/sys, DIR/files) */
    char record_path[2100];
    disc_record record;  /* when there is one (state READY or STALE) */
    int has_record;
} disc_prepared;

/* Finds the prepared game from any of: the launcher's data folder (DIR/recomp-game/GFZE01), its recomp-game folder,
 * or the game folder itself (DIR/sys, with DIR/../prepared.json). 0 with the folder found (p->state says what it
 * holds), -1 when DIR is none of them (then p->message says why and nothing is held). */
int disc_prepared_find(const char *dir, const disc_pins *pins, disc_prepared *p);
/* Status on the found folder, its checks in its order and its sentences: the record (format, game, disc, revision,
 * content digest against the pins); every named file there with its pinned size and the SHA-256 the record has for
 * it (4 MB read); every file of the folder's own table there with its size and no other file beside them, every
 * folder there; one byte of each other file (the last not zero, where the record says: a file emptied or cut short
 * and filled with zeros). Not compared: the record's words against a bundle's (the native program boots the stock
 * files, every word taken back). Sets p->state, p->message and p->file. */
void disc_prepared_status(disc_prepared *p, const disc_pins *pins);
/* The folder as a source with the record's words taken back (disc_folder_source). NULL with why. */
disc_source *disc_prepared_source(const disc_prepared *p, char *why);
void disc_prepared_free(disc_prepared *p);

#ifdef __cplusplus
}
#endif
#endif
