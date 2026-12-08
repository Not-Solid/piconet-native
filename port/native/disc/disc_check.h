/* disc_check.h: the player's disc checked as the 0.6.5 launcher checks it (Launcher.Core Files/DiscPrep*.cs,
 * DiscImage*.cs, DiscPins.cs + DiscPins.json, DiscCheck.cs), in C over any source (disc_source.h). The same checks in
 * the same order, the same verdicts and sentences, the same digests byte for byte (port/native/disc/M2DISC.md: the
 * gate against the C# run with dotnet).
 *
 *   the pins      disc_pins_game: GFZE01 disc 0 revision 0, the 20 files checked by name (size, SHA-256), the
 *                 digest over every game file, the header's layout words, the two pinned words. Generated from
 *                 DiscPins.json (the launcher's, copied unchanged) by tools/mkpins.py; nothing typed by hand.
 *   the table     disc_table_of (TableOf: sys/fst.bin read with every limit checked on the bytes),
 *                 disc_table_read (Table: the source's table, a path twice refused, sorted by path),
 *                 disc_canonical_table (CanonicalTable: the one form the preparation writes, for any image).
 *   the digests   disc_content_digest (ContentDigest: ModernGekko's assets_sha256 form), disc_folder_digest.
 *   the checks    disc_refusal (Refusal: the kind of file, the game id, disc and revision: what the disc page shows),
 *                 disc_identity (the same id checks on any source), disc_check (Extract without writing: the system
 *                 files' pins, the names, the table's one form, the named files' pins, the words tried, then every
 *                 file read and hashed and the content digest held against the pin; the folder's digest as the
 *                 preparation would write it). A sink sees every file's bytes as they go by: copying them out is
 *                 the sink's work, reading in place needs none.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef DISC_CHECK_H
#define DISC_CHECK_H
#include <stddef.h>
#include <stdint.h>
#include "disc_source.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- the pins (DiscPins) ---- */
typedef struct disc_named {
    const char *name; /* "sys/main.dol", "files/fze.sample.rel" */
    int64_t size;
    const char *sha256;
} disc_named;

typedef struct disc_pins {
    const char *game_id;
    int disc, revision;
    const char *name;
    int files, folders;
    int64_t bytes;
    const char *content_sha256;
    const disc_named *named; /* in DiscPins.json's order (the order the checks name them in) */
    int nnamed;
    const disc_word *words;
    int nwords;
    uint32_t layout[DISC_LAYOUT_WORDS];
} disc_pins;

extern const disc_pins disc_pins_game;
const disc_named *disc_pins_named(const disc_pins *pins, const char *name);

/* ---- the table ---- */
typedef struct disc_table {
    disc_file *files;
    uint32_t nfiles;
    char **folders;
    uint32_t nfolders;
} disc_table;

#define DISC_LARGEST_TABLE (4u << 20)
#define DISC_MOST_ENTRIES (1u << 16)
#define DISC_LONGEST_NAME 255
#define DISC_LONGEST_PATH 255
#define DISC_DEEPEST_FOLDER 32
#define DISC_CANONICAL_ALIGNMENT 0x8000u

/* TableOf: the files and folders, in the table's order. image_length: UINT64_MAX for a table without its image. */
int disc_table_of(const uint8_t *table, size_t size, uint64_t image_length, disc_table *out, char *why);
/* Table: the source's sys/fst.bin read and parsed, a path twice (or twice but for case) refused, files by path. */
int disc_table_read(disc_source *s, disc_table *out, char *why);
void disc_table_free(disc_table *t);
/* CanonicalTable: the table of these files and folders in one form (malloc'd into out). DISC_ENDS with why when
 * a path is there twice or the files do not fit a disc's 32-bit places. */
int disc_canonical_table(const disc_table *t, uint32_t files_at, uint8_t **out, size_t *size, char *why);

/* ---- the digests ---- */
typedef struct disc_hashed {
    const char *path;
    int64_t size;
    char sha256[65];
} disc_hashed;

/* ContentDigest: over files sorted by path (ordinal): per file the path's length (8 bytes, big-endian), the path,
 * the size (8 bytes, big-endian), the SHA-256 as 64 lower-case hex characters. 0, or -1 (the platform's hash). */
int disc_content_digest(const disc_hashed *files, size_t n, char hex[65]);
/* FolderDigest: ContentDigest of the system files and one more entry, ("files", files_bytes, files_sha256). */
int disc_folder_digest(const disc_hashed *system, size_t n, int64_t files_bytes, const char *files_sha256, char hex[65]);

/* ---- the verdicts (DiscPrepOutcome, DiscPrepResult) ---- */
typedef enum disc_outcome {
    DISC_PREPARED, DISC_ALREADY_READY, DISC_REFRESHED, DISC_IMAGE_MISSING, DISC_NOT_A_DISC, DISC_UNSUPPORTED_FORMAT,
    DISC_WRONG_GAME, DISC_WRONG_VERSION, DISC_MODIFIED_FILE, DISC_DAMAGED_IMAGE, DISC_NOT_ENOUGH_SPACE,
    DISC_CANCELLED, DISC_FAILED, DISC_BUSY,
} disc_outcome;
const char *disc_outcome_name(disc_outcome o); /* "Prepared", ... as the C# enum */

typedef struct disc_verdict {
    disc_outcome outcome;
    char message[1536];
    char file[1100]; /* the file a refusal names, "" for none */
} disc_verdict;

/* Refusal: why the file at path is not the game's disc at first look (missing, its kind, the game id, disc and
 * revision). 0: nothing against it, and *image (when asked for) is the image opened as a source (the plain-ISO
 * reader); 1: refused, v says why. */
int disc_refusal(const char *path, const disc_pins *pins, disc_verdict *v, disc_source **image);
/* DiscCheck.Check: what the disc page shows for a path, from Refusal (Missing; Unsupported: another kind of file, a
 * damaged one; WrongGame: another game, region, disc or revision; Ok). v (may be NULL) gets the refusal's sentence,
 * DiscCheck.Problem. */
typedef enum disc_status { DISC_STATUS_MISSING, DISC_STATUS_UNSUPPORTED, DISC_STATUS_WRONG_GAME, DISC_STATUS_OK } disc_status;
disc_status disc_page_status(const char *path, const disc_pins *pins, disc_verdict *v);
const char *disc_status_name(disc_status s); /* "Missing", ... as the C# enum */

/* The id checks of Refusal on any source's sys/boot.bin: 0, or 1 with v (WrongGame, WrongVersion, DamagedImage). */
int disc_identity(disc_source *s, const disc_pins *pins, disc_verdict *v);

/* ---- the whole check ---- */
typedef struct disc_sink {
    void *user;
    /* each file of the table, in the image's order; nonzero from any of these stops the check (Cancelled) */
    int (*file_begin)(void *user, const disc_file *f);
    int (*file_bytes)(void *user, const disc_file *f, uint64_t at, const void *bytes, uint32_t len);
    /* sha256: the file's as read (stock); last: where its last byte that is not zero lies, -1 for none */
    int (*file_end)(void *user, const disc_file *f, const char sha256[65], int64_t last);
    /* how far: bytes of the files read of all of them, files done of all */
    int (*progress)(void *user, int64_t done, int64_t total, uint32_t files_done, uint32_t files_total);
} disc_sink;

typedef struct disc_checked {
    char content_sha256[65]; /* over the stock files: equal to the pins' when the verdict is Prepared */
    char files_sha256[65];   /* files/ with the words in: the record's files_sha256 */
    char folder_sha256[65];  /* the game folder with the words in: the record's folder_sha256 */
    int64_t files_bytes;     /* the game files' bytes */
    int64_t total_bytes;     /* with the system files (canonical table) */
    uint32_t files;
    uint32_t folders;
} disc_checked;

/* Everything the preparation checks, nothing written: 0 and v Prepared ("Game files ready") with out filled, or 1
 * and v the refusal. words: the words the prepared folder holds (pins + the bundle's executable words); NULL takes
 * the pins' own (a preparation without a bundle). sink may be NULL. */
int disc_check(disc_source *s, const disc_pins *pins, const disc_word *words, int nwords, const disc_sink *sink,
               disc_verdict *v, disc_checked *out);

#ifdef __cplusplus
}
#endif
#endif
