/* disc_prepared.c: a 0.6.5 launcher's prepared game folder found, looked at, and read as the stock disc
 * (disc_record.h). Nothing is written into it.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_record.h"
#include "disc_sha256.h"
#include "disc_text.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

static int exists(const char *path) { return disc_file_size(path) >= 0; }

static int same_text(const char *a, const char *b)
{
    for (;; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
        if (!*a)
            return 1;
    }
}

int disc_prepared_find(const char *dir, const disc_pins *pins, disc_prepared *p)
{
    memset(p, 0, sizeof *p);
    char probe[2300];
    /* the data folder, its recomp-game folder, or the game folder itself */
    snprintf(probe, sizeof probe, "%s/recomp-game/%s/sys/boot.bin", dir, pins->game_id);
    if (exists(probe)) {
        snprintf(p->game, sizeof p->game, "%s/recomp-game/%s", dir, pins->game_id);
        snprintf(p->record_path, sizeof p->record_path, "%s/recomp-game/%s", dir, DISC_RECORD_NAME);
        return 0;
    }
    snprintf(probe, sizeof probe, "%s/%s/sys/boot.bin", dir, pins->game_id);
    if (exists(probe)) {
        snprintf(p->game, sizeof p->game, "%s/%s", dir, pins->game_id);
        snprintf(p->record_path, sizeof p->record_path, "%s/%s", dir, DISC_RECORD_NAME);
        return 0;
    }
    snprintf(probe, sizeof probe, "%s/sys/boot.bin", dir);
    if (exists(probe)) {
        snprintf(p->game, sizeof p->game, "%s", dir);
        snprintf(p->record_path, sizeof p->record_path, "%s/../%s", dir, DISC_RECORD_NAME);
        return 0;
    }
    p->state = DISC_NOT_PREPARED;
    snprintf(p->message, sizeof p->message, "%s holds no game folder (sys/boot.bin), no recomp-game/%s and no %s/sys.", dir,
             pins->game_id, pins->game_id);
    return -1;
}

static void damaged(disc_prepared *p, const char *file, const char *fmt, const char *arg)
{
    char what[1100];
    snprintf(what, sizeof what, fmt, arg);
    p->state = DISC_DAMAGED;
    snprintf(p->message, sizeof p->message, "Game files damaged · %s · prepare again", what);
    snprintf(p->file, sizeof p->file, "%s", file ? file : "");
}

/* ---- every file under a folder (Unexpected's walk) ---- */
typedef struct found {
    char *path; /* under files/, with '/' */
    int64_t size;
    int taken;
} found;

typedef struct walk {
    found *f;
    size_t n, cap;
    int failed;
} walk;

static void add(walk *w, const char *path, int64_t size)
{
    if (w->n == w->cap)
        w->f = (found *)realloc(w->f, (w->cap = w->cap ? 2 * w->cap : 8192) * sizeof *w->f);
    const size_t len = strlen(path) + 1;
    w->f[w->n].path = (char *)malloc(len);
    memcpy(w->f[w->n].path, path, len);
    w->f[w->n].size = size;
    w->f[w->n++].taken = 0;
}

static void walk_dir(walk *w, const char *root, const char *rel, int depth)
{
    char dir[4096];
    snprintf(dir, sizeof dir, "%s%s%s", root, *rel ? "/" : "", rel);
    if (depth > 64)
        return;
#ifdef _WIN32
    wchar_t pattern[4096];
    char spec[4200];
    snprintf(spec, sizeof spec, "%s/*", dir);
    if (!MultiByteToWideChar(CP_UTF8, 0, spec, -1, pattern, 4096)) {
        w->failed = 1;
        return;
    }
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(pattern, &d);
    if (h == INVALID_HANDLE_VALUE) {
        w->failed = 1;
        return;
    }
    do {
        char name[1024], next[4096];
        if (!WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, name, sizeof name, NULL, NULL))
            continue;
        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        snprintf(next, sizeof next, "%s%s%s", rel, *rel ? "/" : "", name);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            walk_dir(w, root, next, depth + 1);
        else
            add(w, next, (int64_t)d.nFileSizeHigh << 32 | d.nFileSizeLow);
    } while (FindNextFileW(h, &d));
    FindClose(h);
#else
    DIR *h = opendir(dir);
    if (!h) {
        w->failed = 1;
        return;
    }
    struct dirent *e;
    while ((e = readdir(h)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char next[4096], full[8200];
        snprintf(next, sizeof next, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
        snprintf(full, sizeof full, "%s/%s", root, next);
        struct stat st;
        if (stat(full, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode))
            walk_dir(w, root, next, depth + 1);
        else if (S_ISREG(st.st_mode))
            add(w, next, (int64_t)st.st_size);
    }
    closedir(h);
#endif
}

static int by_found(const void *a, const void *b) { return strcmp(((const found *)a)->path, ((const found *)b)->path); }

static int is_dir(const char *path)
{
#ifdef _WIN32
    wchar_t w[4096];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 4096))
        return 0;
    const DWORD a = GetFileAttributesW(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

/* Unexpected: what the folder holds that its own table does not name, or lacks of it; names and sizes only */
static int unexpected(disc_prepared *p, const disc_table *t)
{
    char root[2300];
    snprintf(root, sizeof root, "%s/files", p->game);
    if (!is_dir(root)) {
        damaged(p, "files", "%s", "the folder files is missing");
        return 1;
    }
    walk w = {0};
    walk_dir(&w, root, "", 0);
    qsort(w.f, w.n, sizeof *w.f, by_found);
    int bad = 0;
    char file[1100];
    for (uint32_t i = 0; i < t->nfiles && !bad; i++) {
        found key = {t->files[i].path, 0, 0};
        found *f = (found *)bsearch(&key, w.f, w.n, sizeof *w.f, by_found);
        snprintf(file, sizeof file, "files/%s", t->files[i].path);
        if (!f || f->taken)
            bad = (damaged(p, file, "%s is missing", file), 1);
        else if (f->size != (int64_t)t->files[i].length)
            bad = (damaged(p, file, "%s has another size", file), 1);
        else
            f->taken = 1;
    }
    for (size_t i = 0; i < w.n && !bad; i++)
        if (!w.f[i].taken) {
            snprintf(file, sizeof file, "files/%s", w.f[i].path);
            bad = (damaged(p, file, "%s does not belong to the game", file), 1);
        }
    for (uint32_t i = 0; i < t->nfolders && !bad; i++) {
        char dir[2600];
        snprintf(dir, sizeof dir, "%s/%s", root, t->folders[i]);
        if (!is_dir(dir)) {
            snprintf(file, sizeof file, "files/%s", t->folders[i]);
            snprintf(dir, sizeof dir, "the folder %s is missing", file);
            bad = (damaged(p, file, "%s", dir), 1);
        }
    }
    for (size_t i = 0; i < w.n; i++)
        free(w.f[i].path);
    free(w.f);
    return bad;
}

static int by_end(const void *a, const void *b)
{
    return strcmp(((const disc_record_end *)a)->path, ((const disc_record_end *)b)->path);
}

/* Emptied: the first file with a zero where the record says its last byte that is not zero is */
static int emptied(disc_prepared *p, const disc_table *t)
{
    const disc_record *r = &p->record;
    if (!r->ends)
        return 0;
    for (uint32_t i = 0; i < t->nfiles; i++) {
        disc_record_end key = {t->files[i].path, 0};
        const disc_record_end *e = (const disc_record_end *)bsearch(&key, r->ends, (size_t)r->nends, sizeof *r->ends, by_end);
        if (!e)
            continue;
        char path[2600], file[1100];
        snprintf(path, sizeof path, "%s/files/%s", p->game, t->files[i].path);
        FILE *f = disc_fopen(path, "rb");
        int c = EOF;
        if (f && e->end >= 0 && fseek(f, 0, SEEK_END) == 0 && e->end < (int64_t)ftell(f) && fseek(f, (long)e->end, SEEK_SET) == 0)
            c = fgetc(f);
        if (f)
            fclose(f);
        if (c == EOF || c == 0) {
            snprintf(file, sizeof file, "files/%s", t->files[i].path);
            damaged(p, file, "%s was emptied or cut short", file);
            return 1;
        }
    }
    return 0;
}

void disc_prepared_status(disc_prepared *p, const disc_pins *pins)
{
    p->file[0] = 0;
    if (!exists(p->record_path)) {
        p->state = DISC_NOT_PREPARED;
        snprintf(p->message, sizeof p->message, "Game files not prepared");
        return;
    }
    char why[DISC_WHY];
    if (!p->has_record) {
        if (disc_record_read(p->record_path, &p->record, why) != 0) {
            damaged(p, DISC_RECORD_NAME, "%s", "the record of what was prepared cannot be read");
            return;
        }
        p->has_record = 1;
    }
    const disc_record *r = &p->record;
    if (r->format != DISC_RECORD_FORMAT || strcmp(r->game, pins->game_id) != 0 || r->disc != pins->disc ||
        r->revision != pins->revision || !same_text(r->content_sha256, pins->content_sha256)) {
        p->state = DISC_STALE;
        snprintf(p->message, sizeof p->message, "Game files from another launcher version · prepare again");
        return;
    }
    for (int i = 0; i < pins->nnamed; i++) {
        const disc_named *pin = &pins->named[i];
        const char *expected = NULL;
        for (int k = 0; k < r->nchecked; k++)
            if (!strcmp(r->checked[k].name, pin->name))
                expected = r->checked[k].sha256;
        char path[3200];
        snprintf(path, sizeof path, "%s/%s", p->game, pin->name);
        const int64_t size = disc_file_size(path);
        if (!expected || size < 0) {
            damaged(p, pin->name, "%s is missing", pin->name);
            return;
        }
        if (size != pin->size) {
            damaged(p, pin->name, "%s has another size", pin->name);   /* and is not read: it could be of any size */
            return;
        }
        uint8_t *bytes = (uint8_t *)malloc(size ? (size_t)size : 1);
        FILE *f = disc_fopen(path, "rb");
        const int read = f && fread(bytes, 1, (size_t)size, f) == (size_t)size;
        if (f)
            fclose(f);
        char hex[65];
        if (read)
            disc_sha256_hex(bytes, (size_t)size, hex);
        free(bytes);
        if (!read) {
            damaged(p, NULL, "they cannot be read: %s", path);
            return;
        }
        if (!same_text(hex, expected)) {
            damaged(p, pin->name, "%s is changed", pin->name);
            return;
        }
    }
    /* the folder's own table (DiscImage.TableOf, no image): a table that is not one says the words can not be
     * looked at (C#: Stale with the sentence), one that cannot be read is damaged */
    char fst[2300];
    snprintf(fst, sizeof fst, "%s/sys/fst.bin", p->game);
    const int64_t size = disc_file_size(fst);
    disc_table t;
    int r2 = DISC_IO;
    if (size > (int64_t)DISC_LARGEST_TABLE) {
        char a[32], b[32];
        snprintf(why, sizeof why, "fst.bin is %s bytes, and no such file is longer than %s.", disc_n0(size, a), disc_n0(DISC_LARGEST_TABLE, b));
        r2 = DISC_ENDS;
    } else if (size >= 0) {
        uint8_t *bytes = (uint8_t *)malloc(size ? (size_t)size : 1);
        FILE *f = disc_fopen(fst, "rb");
        if (f && fread(bytes, 1, (size_t)size, f) == (size_t)size)
            r2 = disc_table_of(bytes, (size_t)size, UINT64_MAX, &t, why);
        else
            snprintf(why, sizeof why, "%s cannot be read.", fst);
        if (f)
            fclose(f);
        free(bytes);
    } else {
        snprintf(why, sizeof why, "%s cannot be read.", fst);
    }
    if (r2 == DISC_ENDS) {
        p->state = DISC_STALE;
        snprintf(p->message, sizeof p->message, "%s", why);
        return;
    }
    if (r2 != DISC_OK) {
        damaged(p, NULL, "they cannot be read: %s", why);
        return;
    }
    const int bad = unexpected(p, &t) || emptied(p, &t);
    disc_table_free(&t);
    if (bad)
        return;
    p->state = DISC_READY;
    snprintf(p->message, sizeof p->message, "Game files ready");
}

disc_source *disc_prepared_source(const disc_prepared *p, char *why)
{
    return disc_folder_source(p->game, p->has_record ? p->record.words : NULL, p->has_record ? p->record.nwords : 0, 0, why);
}

void disc_prepared_free(disc_prepared *p)
{
    if (p->has_record)
        disc_record_free(&p->record);
    memset(p, 0, sizeof *p);
}
