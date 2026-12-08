/* disc_source.h: where the game's files come from, for the disc checks (disc_check.h) and the native start.
 *
 * One interface, three kinds behind it:
 *   an image      a disc image read by its own layout (disc_image_source, DiscImage.cs's reader): the header, the
 *                 four system files whose places and sizes the header and the executable's header give, and every
 *                 file of the image's own table at its place. Under it a block reader (disc_raw): disc_iso_raw is
 *                 the plain ISO/GCM file (the launcher's one kind, exact parity); nod's disc reader is another
 *                 (its GameCube partition read by offset: RVZ, GCZ, WIA, CISO, WBFS ...), not written yet.
 *   a folder      a prepared game folder (DIR/sys, DIR/files): the launcher's (recomp-game/GFZE01, its patched words
 *                 taken back in memory from the record beside it, disc_record.h) or a hand-extracted one (its *.orig
 *                 files preferred). Nothing is ever written into the folder.
 *
 * The checks see only this interface: the system files by number, the table (sys/fst.bin) parsed by the one table
 * reader (disc_check.h), and a file of the table read by its entry. Every failure is one of three kinds with a
 * sentence, the three the launcher's C# tells apart: DISC_ENDS (InvalidDataException: the image ends inside a
 * file, a broken table), DISC_LIMIT (DiscLimitException: more than any GameCube disc holds), DISC_IO (IOException).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef DISC_SOURCE_H
#define DISC_SOURCE_H
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { DISC_OK = 0, DISC_ENDS = -1, DISC_LIMIT = -2, DISC_IO = -3 };
/* The room every `why` has: a sentence, as the C# exception's Message. */
#define DISC_WHY 768

/* The system area's files, by number, as the prepared folder names them. */
enum { DISC_SYS_BOOT, DISC_SYS_BI2, DISC_SYS_APPLOADER, DISC_SYS_DOL, DISC_SYS_FST, DISC_SYS_COUNT };
extern const char *const disc_sys_names[DISC_SYS_COUNT]; /* "sys/boot.bin", ... "sys/fst.bin" */

#define DISC_HEADER_SIZE 0x440u   /* sys/boot.bin */
#define DISC_INFO_SIZE 0x2000u    /* sys/bi2.bin */
#define DISC_LAYOUT_AT 0x420u     /* the header's eight layout words */
#define DISC_LAYOUT_WORDS 8
#define DISC_LAYOUT_FILES_AT 5
#define DISC_CONSOLE_MEMORY (24u << 20)

/* A file of a table: its path from the disc's root with '/' (ASCII, a byte past 0x7F read as '?', as .NET's ASCII
 * decoder reads it), its place in the image, its length. */
typedef struct disc_file {
    char *path;
    uint64_t offset;
    uint32_t length;
} disc_file;

typedef struct disc_source disc_source;
typedef struct disc_source_ops {
    /* The system file `which` (DISC_SYS_*): its size, nothing read. */
    int (*sys_size)(disc_source *s, int which, uint32_t *size, char *why);
    /* The whole system file into buf (its sys_size bytes). */
    int (*sys_read)(disc_source *s, int which, uint8_t *buf, char *why);
    /* len bytes at `at` inside a file of this source's table. */
    int (*file_read)(disc_source *s, const disc_file *f, uint64_t at, void *buf, uint32_t len, char *why);
    void (*close)(disc_source *s);
} disc_source_ops;

struct disc_source {
    const disc_source_ops *ops;
    uint64_t length; /* the image's bytes, which every file of its table must lie inside; UINT64_MAX: a folder */
    int image;       /* 1: an image; 0: a folder */
};

static inline void disc_source_close(disc_source *s)
{
    if (s)
        s->ops->close(s);
}

/* The ops called from this library's own code (disc_image.c), for callers built with another calling convention than
 * this library's (the native program's units on Windows are SysV, tools/winabi.py: a call through s->ops from there
 * would not match the ops' convention; README-windows.md "Calls"). The same as the ops; free closes s (NULL: none). */
int disc_source_sys_size(disc_source *s, int which, uint32_t *size, char *why);
int disc_source_sys_read(disc_source *s, int which, uint8_t *buf, char *why);
int disc_source_file_read(disc_source *s, const disc_file *f, uint64_t at, void *buf, uint32_t len, char *why);
void disc_source_free(disc_source *s);

/* ---- what kind of file an image is, by its first bytes (DiscImageKind) ---- */
typedef enum disc_kind {
    DISC_KIND_UNKNOWN, DISC_KIND_GAMECUBE, DISC_KIND_WII, DISC_KIND_RVZ, DISC_KIND_WIA, DISC_KIND_GCZ,
    DISC_KIND_CISO, DISC_KIND_WBFS, DISC_KIND_NKIT, DISC_KIND_ARCHIVE,
} disc_kind;
/* The kind of a file that starts with these bytes (its first DISC_HEADER_SIZE, or all it has). */
disc_kind disc_kind_of(const uint8_t *start, size_t size);
/* The kind of the file at path: DISC_OK, or DISC_IO with why when it cannot be read. */
int disc_kind_path(const char *path, disc_kind *kind, char *why);
const char *disc_kind_name(disc_kind kind); /* "GameCube", "Rvz", ... as the C# enum */

/* ---- the block reader under an image ---- */
typedef struct disc_raw disc_raw;
struct disc_raw {
    uint64_t length;
    /* len bytes at offset (inside length): DISC_OK or DISC_IO with why */
    int (*read_at)(disc_raw *r, uint64_t offset, void *buf, uint32_t len, char *why);
    void (*close)(disc_raw *r);
};

/* The plain file at path (UTF-8), read as it is: an ISO/GCM image. NULL with why when it cannot be opened. One handle,
 * read by place (Windows ReadFile with an OVERLAPPED offset, else pread): reads from several threads at once are safe. */
disc_raw *disc_iso_raw(const char *path, char *why);
/* The same file mapped whole into memory (read only): a read copies out of the view. NULL with why when it cannot be
 * opened or mapped. (Measured against disc_iso_raw in M2DISC.md "The image read in place".) */
disc_raw *disc_iso_map(const char *path, char *why);

/* What is at path (UTF-8): nothing, a file or a folder. */
enum { DISC_PATH_NONE, DISC_PATH_FILE, DISC_PATH_FOLDER };
int disc_path_kind(const char *path);

/* An image over a block reader, as DiscImage.Open: the header (DISC_HEADER_SIZE bytes, or DISC_ENDS "The image ends
 * inside its header."), then the system files' places from the header and the executable's section table, each
 * held against the image's length and the console's memory. The raw reader is the source's (closed with it, and on
 * a failure). Assumes the kind was told already (disc_kind: a plain GameCube image). */
int disc_image_source(disc_raw *raw, disc_source **out, char *why);

/* ---- a prepared folder ---- */
/* A word the launcher's preparation wrote into a file of the folder, put back in memory to its stock value
 * whenever those bytes are read (prepared.json's words: file, offset, the stock word, the written word). */
typedef struct disc_word {
    const char *file;   /* "sys/main.dol", "files/fze.sample.rel" */
    int32_t offset;
    uint32_t original;  /* the stock word */
    uint32_t written;   /* the word in the prepared file ("new") */
    const char *what;
    uint32_t address;
    int has_address;
} disc_word;

/* DIR (DIR/sys, DIR/files) as a source. restore: words to put back on every read (copied; may be NULL); a read
 * that finds neither the written nor the stock word there fails (DISC_ENDS) naming it. prefer_orig: a file with
 * an .orig beside it is read from the .orig (a hand-extracted folder). NULL with why when DIR/sys/boot.bin is
 * not there. */
disc_source *disc_folder_source(const char *dir, const disc_word *restore, int nrestore, int prefer_orig, char *why);

/* The stock words back into bytes [at, at + len) of the file NAME ("sys/main.dol", "files/...") held in buf, each
 * checked first: the file holds the written word there or the stock one (a word never written, a hand-extracted
 * .orig), else DISC_ENDS naming it. A word only partly inside the range is read whole from f (open on the file);
 * a word past file_size is DISC_ENDS. */
int disc_words_restore(const disc_word *words, int nwords, const char *name, FILE *f, uint64_t file_size, uint64_t at,
                       uint8_t *buf, uint32_t len, char *why);

/* fopen for a UTF-8 path (Windows: the wide-character call, so any path a file dialog gives opens). */
FILE *disc_fopen(const char *path, const char *mode);
/* The size of a file, or -1. */
int64_t disc_file_size(const char *path);

#ifdef __cplusplus
}
#endif
#endif
