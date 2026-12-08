/* app_disc.c: the player's disc, a folder or a plain image, and its file system table (app_disc.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_disc.h"
#include "disc_check.h"
#include "disc_record.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

void app_sha1_hex(const void *data, uint64_t size, char hex[41]);   /* app_sha1.c */

/* ---- the clock of the disc's counts: nanoseconds, monotonic ---- */
static uint64_t now_ns(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
#endif
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static uint8_t *slurp(const char *path, uint32_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = n >= 0 ? (uint8_t *)malloc((size_t)n + 1) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    if (b && size)
        *size = (uint32_t)n;
    return b;
}

/* a system file of the image by its folder name (boot.bin, bi2.bin, apploader.img, main.dol, fst.bin), malloc'd; NULL
 * for any other name (an image has no main.dol.orig: its main.dol is the stock one) */
static uint8_t *image_sys(disc_source *s, const char *name, uint32_t *size)
{
    char why[DISC_WHY];
    for (int i = 0; i < DISC_SYS_COUNT; i++) {
        if (strcmp(disc_sys_names[i] + 4, name) != 0)
            continue;
        uint32_t n = 0;
        if (disc_source_sys_size(s, i, &n, why) != DISC_OK)
            break;
        uint8_t *b = (uint8_t *)malloc((size_t)n + 1);
        if (b && disc_source_sys_read(s, i, b, why) == DISC_OK) {
            *size = n;
            return b;
        }
        free(b);
        fprintf(stderr, "disc: %s of the image: %s\n", disc_sys_names[i], why);
        break;
    }
    return NULL;
}

typedef struct slurp_job {
    const app_disc *d;
    const char *path, *name;
    uint32_t size;
    uint8_t *b;
} slurp_job;
static void count_read(const app_disc *d, uint64_t took, uint64_t opening, uint64_t bytes, int aside);
static void slurp_now(void *arg)
{
    slurp_job *j = (slurp_job *)arg;
    const uint64_t t0 = now_ns();
    j->b = j->d->image ? image_sys(j->d->image, j->name, &j->size) : slurp(j->path, &j->size);
    if (j->d->count)   /* (the table read: counted from then on) */
        count_read(j->d, now_ns() - t0, 0, j->b ? j->size : 0, 0);
}

uint8_t *app_disc_sys_file(const app_disc *d, const char *name, uint32_t *size)
{
    char p[1200], file[256], why[DISC_WHY];
    snprintf(p, sizeof p, "%s/sys/%s", d->root, name);
    slurp_job j = {d, p, name, 0, NULL};
    app_disc_work(slurp_now, &j);
    uint32_t n = j.size;
    uint8_t *b = j.b;
    snprintf(file, sizeof file, "sys/%s", name);
    if (b && d->nwords && disc_words_restore(d->words, d->nwords, file, NULL, n, 0, b, n, why) != DISC_OK) {
        fprintf(stderr, "disc: %s\n", why);
        free(b);
        return NULL;
    }
    if (b && size)
        *size = n;
    return b;
}

static char *dup(const char *s)
{
    const size_t n = strlen(s) + 1;
    char *c = (char *)malloc(n);
    memcpy(c, s, n);
    return c;
}

static int say(char *why, size_t n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, n, fmt, ap);
    va_end(ap);
    return -1;
}

int app_disc_resolve(const char *dir, char *out, uint32_t size)
{
    if (disc_path_kind(dir) == DISC_PATH_FILE) {   /* an image is its own game */
        snprintf(out, size, "%s", dir);
        return 0;
    }
    disc_prepared p;
    if (disc_prepared_find(dir, &disc_pins_game, &p) != 0) {
        fprintf(stderr, "disc: %s\n", p.message);
        return -1;
    }
    snprintf(out, size, "%s", p.game);
    disc_prepared_free(&p);
    return 0;
}

/* a launcher's prepared folder: its record checked (Status's cheap part) and its words taken for the reads */
static int prepared(app_disc *d, const char *dir, char *why, size_t n)
{
    disc_prepared p;
    if (disc_prepared_find(dir, &disc_pins_game, &p) != 0)
        return say(why, n, "%s", p.message);
    snprintf(d->root, sizeof d->root, "%s", p.game);
    disc_prepared_status(&p, &disc_pins_game);
    if (p.state == DISC_NOT_PREPARED) {
        disc_prepared_free(&p);   /* no record: a hand-extracted folder, read as it is */
        return 0;
    }
    if (p.state != DISC_READY) {
        say(why, n, "%s (%s%s%s): prepare the game's files again from the disc image", p.message, p.game, p.file[0] ? ", " : "",
            p.file);
        disc_prepared_free(&p);
        return -1;
    }
    d->words = (disc_word *)calloc((size_t)p.record.nwords + 1, sizeof *d->words);
    for (int i = 0; i < p.record.nwords; i++) {
        d->words[i] = p.record.words[i];
        d->words[i].file = dup(p.record.words[i].file);
        d->words[i].what = dup(p.record.words[i].what);
    }
    d->nwords = p.record.nwords;
    fprintf(stderr, "disc: the launcher's prepared game at %s: %d written words read as the stock ones\n", p.game, d->nwords);
    disc_prepared_free(&p);
    return 0;
}

/* DISC_ISO_MAP=1 (a measuring switch, M2DISC.md "The image read in place"): the image mapped whole, not read by place */
static int map_wanted(void)
{
    const char *e = getenv("DISC_ISO_MAP");
    return e && e[0] == '1';
}

/* a plain GameCube image (ISO/GCM): the launcher's first look (Refusal: its kind, the header, the system files' places, the
 * game id, disc and revision), then read in place through its own layout (port/native/disc disc_image.c) */
static int image(app_disc *d, const char *path, char *why, size_t n)
{
    disc_verdict v;
    disc_source *s = NULL;
    if (disc_refusal(path, &disc_pins_game, &v, &s) != 0)
        return say(why, n, "%s", v.message);
    if (map_wanted()) {
        char w[DISC_WHY];
        disc_source_free(s);
        disc_raw *raw = disc_iso_map(path, w);
        if (!raw || disc_image_source(raw, &s, w) != DISC_OK)
            return say(why, n, "The disc image cannot be read: %s", w);
    }
    snprintf(d->root, sizeof d->root, "%s", path);
    d->image = s;
    return 0;
}

static int open_disc(app_disc *d, const char *path, char *why, size_t n)
{
    memset(d, 0, sizeof *d);
    const uint64_t t0 = now_ns();
    const int kind = disc_path_kind(path);
    if (kind == DISC_PATH_NONE)
        return say(why, n, "There is no game disc at %s: name a disc image (ISO or GCM) or an extracted game folder.", path);
    if ((kind == DISC_PATH_FILE ? image(d, path, why, n) : prepared(d, path, why, n)) != 0)
        return -1;
    const char *dir = d->root;
    uint32_t size = 0;
    d->fst = app_disc_sys_file(d, "fst.bin", &size);
    if (!d->fst || size < 12)
        return say(why, n, d->image ? "The disc image %s has no file system table." : "There is no file system table at %s/sys/fst.bin.",
                   dir);
    d->count = be32(d->fst + 8);
    if (d->count == 0 || (uint64_t)d->count * 12 > size)
        return say(why, n, "%s%s is not a file system table (%u entries).", dir, d->image ? "'s table" : "/sys/fst.bin", d->count);
    if (d->image) {
        /* the image's own table (the retail one, as a hand-extracted folder's sys/fst.bin): every file inside the image */
        disc_table t;
        char w[DISC_WHY];
        const int r = disc_table_of(d->fst, size, d->image->length, &t, w);
        disc_table_free(&t);
        if (r != DISC_OK)
            return say(why, n, "The disc image %s is damaged: %s", dir, w);
    }
    const char *names = (const char *)d->fst + d->count * 12;
    const uint32_t names_size = size - d->count * 12;
    d->e = (app_disc_entry *)calloc(d->count, sizeof *d->e);
    /* parents: a directory entry names its parent; a file's parent is the innermost directory around it */
    uint32_t stack[64], ends[64];
    int depth = 0;
    stack[0] = 0;
    ends[0] = d->count;
    for (uint32_t i = 0; i < d->count; i++) {
        const uint8_t *r = d->fst + i * 12;
        app_disc_entry *e = &d->e[i];
        const uint32_t name_off = be32(r) & 0xFFFFFFu;
        e->dir = r[0] != 0;
        e->name = i == 0 ? "" : (name_off < names_size ? names + name_off : "");
        while (depth > 0 && i >= ends[depth])
            depth--;
        if (e->dir) {
            e->parent = be32(r + 4);
            e->next = be32(r + 8);
            if (i && depth < 63) {
                stack[++depth] = i;
                ends[depth] = e->next;
            }
        } else {
            e->parent = stack[depth];
            e->disc_off = be32(r + 4);
            e->length = be32(r + 8);
        }
    }
    d->open_ms = (double)(now_ns() - t0) / 1e6;
    return 0;
}

int app_disc_open(app_disc *d, const char *path)
{
    char why[DISC_WHY + 1200];
    if (open_disc(d, path, why, sizeof why) != 0) {
        fprintf(stderr, "disc: %s\n", why);
        app_disc_close(d);
        return -1;
    }
    if (d->image)
        fprintf(stderr, "disc: the disc image %s read in place (%.0f MiB, its own file table: %u entries; %s), opened in %.1f ms\n",
                d->root, (double)d->image->length / 1048576.0, d->count, map_wanted() ? "mapped" : "one handle, read by place",
                d->open_ms);
    else
        fprintf(stderr, "disc: the game folder %s (its sys/fst.bin: %u entries), opened in %.1f ms\n", d->root, d->count,
                d->open_ms);
    return 0;
}

int app_disc_probe(const char *path, char *why, size_t n)
{
    app_disc d;
    char w[DISC_WHY + 1200];
    int r = open_disc(&d, path, w, sizeof w);
    if (r == 0 && !d.image) {
        /* a folder: the game's id, disc and revision in its header (an image's were looked at by its opening) */
        disc_source *s = disc_folder_source(d.root, NULL, 0, 1, w);
        disc_verdict v;
        if (!s)
            r = -1;
        else if (disc_identity(s, &disc_pins_game, &v) != 0)
            r = say(w, sizeof w, "%s", v.message);
        disc_source_free(s);
    }
    if (r == 0) {
        /* the executable the boot takes (app_boot.c: a folder's main.dol.orig first) must be the retail one */
        uint32_t size = 0;
        uint8_t *dol = app_disc_sys_file(&d, "main.dol.orig", &size);
        if (!dol)
            dol = app_disc_sys_file(&d, "main.dol", &size);
        char hex[41] = "";
        if (dol)
            app_sha1_hex(dol, size, hex);
        free(dol);
        if (strcmp(hex, APP_DISC_RETAIL_DOL_SHA1) != 0)
            r = say(w, sizeof w, dol ? "The game's program on this disc (main.dol) is not F-Zero GX's retail one: the disc was changed."
                                     : "This disc has no game program (sys/main.dol).");
    }
    app_disc_close(&d);
    if (r != 0)
        snprintf(why, n, "%s", w);
    else if (n)
        why[0] = 0;
    return r;
}

static void kept_close(app_disc *d);
void app_disc_close(app_disc *d)
{
    kept_close(d);
    disc_source_free(d->image);
    for (int i = 0; i < d->nwords; i++) {
        free((char *)d->words[i].file);
        free((char *)d->words[i].what);
    }
    free(d->words);
    free(d->fst);
    free(d->e);
    for (uint32_t i = 0; d->over && i < d->count; i++)
        free(d->over[i].host);
    free(d->over);
    memset(d, 0, sizeof *d);
}

static int name_eq(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]) || !b[i])
            return 0;
    return b[n] == 0;
}

int32_t app_disc_entry_of(const app_disc *d, const char *path) { return app_disc_entry_from(d, d->cwd, path); }

int32_t app_disc_entry_from(const app_disc *d, uint32_t cwd, const char *path)
{
    uint32_t dir = cwd;
    const char *p = path;
    if (*p == '/') {
        dir = 0;
        p++;
    }
    for (;;) {
        while (*p == '/')
            p++;
        if (!*p)
            return (int32_t)dir;
        const char *end = p;
        while (*end && *end != '/')
            end++;
        const size_t n = (size_t)(end - p);
        if (n == 1 && p[0] == '.') {
        } else if (n == 2 && p[0] == '.' && p[1] == '.') {
            dir = d->e[dir].parent;
        } else {
            if (!d->e[dir].dir)
                return -1;
            int32_t found = -1;
            for (uint32_t i = dir + 1; i < d->e[dir].next;) {
                if (name_eq(p, d->e[i].name, n)) {
                    found = (int32_t)i;
                    break;
                }
                i = d->e[i].dir ? d->e[i].next : i + 1;
            }
            if (found < 0)
                return -1;
            dir = (uint32_t)found;
        }
        p = end;
    }
}

int app_disc_name(const app_disc *d, uint32_t n, char *out, uint32_t size)
{
    if (n == 0 || n >= d->count || !size)
        return -1;
    const char *parts[64];
    int k = 0;
    for (uint32_t i = n; i != 0 && k < 64; i = d->e[i].parent)
        parts[k++] = d->e[i].name;
    int w = 0;
    out[0] = 0;
    while (k-- > 0 && w >= 0 && (uint32_t)w < size)
        w += snprintf(out + w, size - (uint32_t)w, w ? "/%s" : "%s", parts[k]);
    return w > 0 && (uint32_t)w < size ? 0 : -1;
}

int app_disc_host_path(const app_disc *d, uint32_t n, char *out, uint32_t size)
{
    if (d->image || n == 0 || n >= d->count || d->e[n].dir)
        return -1;
    const int w = snprintf(out, size, "%s/files/", d->root);
    return w > 0 && (uint32_t)w < size && app_disc_name(d, n, out + w, size - (uint32_t)w) == 0 ? 0 : -1;
}

/* the host work's hook (app_races.c sets it; none in the tools) */
void (*app_disc_off)(void (*work)(void *), void *arg);
void app_disc_work(void (*work)(void *), void *arg)
{
    if (app_disc_off)
        app_disc_off(work, arg);
    else
        work(arg);
}

typedef struct read_job {
    const app_disc *d;
    uint32_t n, len;
    uint64_t offset;
    void *buf;
    int64_t got;
    int aside;   /* (app_disc_read_stock) the file not kept open, counted apart */
    int stock;   /* app_disc_read_stock: the disc's own file, whatever mod's file lies over it */
} read_job;

/* ---- mods' files over the disc's (app_disc.h) ---- */
int app_disc_overlay(app_disc *d, uint32_t n, const char *host, uint32_t length)
{
    if (n == 0 || n >= d->count || d->e[n].dir || !host || !host[0])
        return -1;
    if (!d->over && !(d->over = (app_disc_over *)calloc(d->count, sizeof *d->over)))
        return -1;
    char *copy = (char *)malloc(strlen(host) + 1);
    if (!copy)
        return -1;
    strcpy(copy, host);
    if (d->over[n].host)
        free(d->over[n].host);                             /* (named again: the later one, the stock length kept) */
    else
        d->over[n].stock = d->e[n].length, d->nover++;
    d->over[n].host = copy;
    d->e[n].length = length;
    return 0;
}

int app_disc_overlaid(const app_disc *d, uint32_t n) { return d->over && n < d->count && d->over[n].host != NULL; }

uint32_t app_disc_stock_length(const app_disc *d, uint32_t n)
{
    return n >= d->count ? 0 : app_disc_overlaid(d, n) ? d->over[n].stock : d->e[n].length;
}

/* a read of a mod's file: opened, read at its place and closed here (any thread; no handle kept) */
static int64_t over_read(const app_disc *d, const read_job *j)
{
    FILE *f = fopen(d->over[j->n].host, "rb");
    if (!f) {
        fprintf(stderr, "disc: entry %u: the mod's file %s cannot be opened\n", j->n, d->over[j->n].host);
        return -1;
    }
    int64_t got = -1;
    if (fseek(f, (long)j->offset, SEEK_SET) == 0)
        got = (int64_t)fread(j->buf, 1, j->len, f);
    fclose(f);
    return got;
}

/* ---- the files kept open: a read takes its file's handle from here and gives it back after, so a file is opened once,
 * not at every read (before, 2026-11-15: each DVD read opened its file anew, _wfopen's CreateFileW on the window's
 * thread; the owner's leave from the Garage stood 4.9 s in NtCreateFile while a swap read the pilot's model). Dolphin
 * opens the disc image once and serves every read from it (DiscIO's BlobReader); the extracted folder's files are kept
 * open the same way, at most KEPT_MOST at once (the least recently used one closed past that: the C runtime's streams
 * are 512 on Windows). The background race reads on the I/O thread while the shown race may read on the window's (app_races.c):
 * a handle in use is out of the table, so two readers never share one (the second opens its own, kept or closed after);
 * the table's lock is held only to take or give back, never across a read. ---- */
#define KEPT_MOST 192u
typedef struct app_disc_kept {
    uint32_t count, open;
    FILE **f;                     /* by entry */
    uint64_t *used, clock;        /* by entry: the last give-back */
    uint64_t opens, reads;        /* the files opened and the reads served (the log's counts) */
    uint64_t bytes, read_ns, open_ns; /* the bytes read, the time inside the reads (their opens included), inside the opens */
    uint64_t aside_reads, aside_bytes, aside_ns; /* the reads aside's (app_disc_read_stock: the mods' import) */
    int lock;
} app_disc_kept;
static void kept_lock(app_disc_kept *k)
{
    while (__atomic_exchange_n(&k->lock, 1, __ATOMIC_ACQUIRE))
        ;
}
static void kept_unlock(app_disc_kept *k) { __atomic_store_n(&k->lock, 0, __ATOMIC_RELEASE); }
static int s_keep = -1;           /* DISC_KEEP=0 (tests): every read opens its file, the way before */
static app_disc_kept *kept_of(const app_disc *d)
{
    app_disc_kept *k = d->kept;
    if (k)
        return k;
    if (s_keep < 0) {
        const char *e = getenv("DISC_KEEP");
        s_keep = !(e && e[0] == '0');
    }
    k = (app_disc_kept *)calloc(1, sizeof *k);
    if (!k || !(k->f = (FILE **)calloc(d->count, sizeof *k->f)) || !(k->used = (uint64_t *)calloc(d->count, sizeof *k->used))) {
        if (k)
            free(k->f), free(k);
        return NULL;
    }
    k->count = s_keep && !d->image ? d->count : 0;   /* (0: counts only, nothing kept; an image is one handle, the source's) */
    app_disc_kept *none = NULL;   /* (the first read makes it: two at once keep one, the other freed) */
    if (!__atomic_compare_exchange_n(&((app_disc *)d)->kept, &none, k, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        free(k->f), free(k->used), free(k);
        k = none;
    }
    return k;
}
/* entry n's kept handle (taken out of the table), or NULL */
static FILE *kept_take(app_disc_kept *k, uint32_t n)
{
    if (!k)
        return NULL;
    if (n >= k->count)
        return NULL;
    kept_lock(k);
    FILE *f = k->f[n];
    if (f)
        k->f[n] = NULL, k->open--;
    kept_unlock(k);
    return f;
}
/* f back into the table for entry n; past KEPT_MOST the least recently used one is closed */
static void kept_give(app_disc_kept *k, uint32_t n, FILE *f)
{
    FILE *drop = f;
    if (k && n < k->count) {
        kept_lock(k);
        if (!k->f[n]) {
            k->f[n] = f, k->open++, k->used[n] = ++k->clock, drop = NULL;
            if (k->open > KEPT_MOST) {
                uint32_t old = n;
                for (uint32_t i = 0; i < k->count; i++)
                    if (k->f[i] && k->used[i] < k->used[old])
                        old = i;
                drop = k->f[old], k->f[old] = NULL, k->open--;
            }
        }
        kept_unlock(k);
    }
    if (drop)
        fclose(drop);
}
static void kept_close(app_disc *d)
{
    app_disc_kept *k = d->kept;
    if (!k)
        return;
    for (uint32_t i = 0; i < k->count; i++)
        if (k->f[i])
            fclose(k->f[i]);
    free(k->f), free(k->used), free(k);
    d->kept = NULL;
}
void app_disc_counts(const app_disc *d, uint64_t *opens, uint64_t *reads)
{
    const app_disc_kept *k = d->kept;
    *opens = k ? __atomic_load_n(&k->opens, __ATOMIC_RELAXED) : 0;
    *reads = k ? __atomic_load_n(&k->reads, __ATOMIC_RELAXED) : 0;
}

void app_disc_stats(const app_disc *d, app_disc_stat *out)
{
    memset(out, 0, sizeof *out);
    out->open_ms = d->open_ms;
    const app_disc_kept *k = d->kept;
    if (!k)
        return;
    out->opens = __atomic_load_n(&k->opens, __ATOMIC_RELAXED);
    out->reads = __atomic_load_n(&k->reads, __ATOMIC_RELAXED);
    out->bytes = __atomic_load_n(&k->bytes, __ATOMIC_RELAXED);
    out->read_ms = (double)__atomic_load_n(&k->read_ns, __ATOMIC_RELAXED) / 1e6;
    out->opening_ms = (double)__atomic_load_n(&k->open_ns, __ATOMIC_RELAXED) / 1e6;
    out->aside_reads = __atomic_load_n(&k->aside_reads, __ATOMIC_RELAXED);
    out->aside_bytes = __atomic_load_n(&k->aside_bytes, __ATOMIC_RELAXED);
    out->aside_ms = (double)__atomic_load_n(&k->aside_ns, __ATOMIC_RELAXED) / 1e6;
}

/* the milliseconds since the process started (Windows: its creation time; elsewhere since the first call) */
static double process_ms(void)
{
#ifdef _WIN32
    FILETIME c, e, k, u, now;
    if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
        GetSystemTimePreciseAsFileTime(&now);
        const uint64_t a = (uint64_t)c.dwHighDateTime << 32 | c.dwLowDateTime, b = (uint64_t)now.dwHighDateTime << 32 | now.dwLowDateTime;
        return (double)(b - a) / 1e4;
    }
#endif
    static uint64_t t0;
    if (!t0)
        t0 = now_ns();
    return (double)(now_ns() - t0) / 1e6;
}

double app_disc_process_ms(void) { return process_ms(); }
void app_disc_mark(const app_disc *d, const char *what)
{
    app_disc_stat s;
    app_disc_stats(d, &s);
    fprintf(stderr, "disc: %s at %.0f ms: %llu reads, %.1f MiB, %.1f ms in them (%llu files opened, %.1f ms of it); aside %llu reads, "
            "%.1f MiB, %.1f ms\n", what, process_ms(), (unsigned long long)s.reads, (double)s.bytes / 1048576.0, s.read_ms,
            (unsigned long long)s.opens, s.opening_ms, (unsigned long long)s.aside_reads, (double)s.aside_bytes / 1048576.0, s.aside_ms);
}

/* (a job of its own: it touches the disc's files and buf only, and may run on another thread) */
static void read_now(void *arg)
{
    read_job *j = (read_job *)arg;
    const app_disc *d = j->d;
    const uint64_t t0 = now_ns();
    uint64_t opening = 0;
    j->got = -1;
    app_disc_kept *k = kept_of(d);
    if (!j->stock && app_disc_overlaid(d, j->n)) {         /* a mod's file over this entry */
        j->got = over_read(d, j);
        count_read(d, now_ns() - t0, 0, j->got > 0 ? (uint64_t)j->got : 0, j->aside);
        return;
    }
    if (d->image) {
        /* the image: the entry's own place in it, one handle for every thread (disc_iso_raw reads by place) */
        if (j->n == 0 || j->n >= d->count || d->e[j->n].dir)
            return;
        const app_disc_entry *e = &d->e[j->n];
        const uint32_t elen = app_disc_stock_length(d, j->n);   /* (the disc's own, under a mod's file) */
        const uint32_t len = j->offset >= elen ? 0 : (uint32_t)(elen - j->offset < j->len ? elen - j->offset : j->len);
        char name[1024], why[DISC_WHY];
        if (app_disc_name(d, j->n, name, sizeof name) != 0)
            return;
        const disc_file f = {name, e->disc_off, elen};
        if (len && disc_source_file_read(d->image, &f, j->offset, j->buf, len, why) != DISC_OK) {
            fprintf(stderr, "disc: entry %u (%s): %s\n", j->n, name, why);
            return;
        }
        j->got = len;
    } else {
        char p[1400];
        if (app_disc_host_path(d, j->n, p, sizeof p) != 0)
            return;
        FILE *f = j->aside ? NULL : kept_take(k, j->n);
        if (!f) {
            const uint64_t o0 = now_ns();
            f = fopen(p, "rb");
            opening = now_ns() - o0;
            if (!f) {
                fprintf(stderr, "disc: entry %u (%s) is in the table but not in the folder\n", j->n, p);
                return;
            }
            if (k && !j->aside)
                __atomic_add_fetch(&k->opens, 1, __ATOMIC_RELAXED);
        }
        int64_t got = -1;
        if (fseek(f, (long)j->offset, SEEK_SET) == 0)
            got = (int64_t)fread(j->buf, 1, j->len, f);
        if (got > 0 && d->nwords) {
            /* the written words back to the stock ones: the file's name in the folder, files/... */
            char why[DISC_WHY];
            const char *name = p + strlen(d->root) + 1;
            if (disc_words_restore(d->words, d->nwords, name, f, app_disc_stock_length(d, j->n), j->offset, (uint8_t *)j->buf, (uint32_t)got,
                                   why) != DISC_OK) {
                fprintf(stderr, "disc: %s\n", why);
                got = -1;
            }
        }
        clearerr(f);
        if (j->aside)
            fclose(f);
        else
            kept_give(k, j->n, f);
        j->got = got;
    }
    count_read(d, now_ns() - t0, opening, j->got > 0 ? (uint64_t)j->got : 0, j->aside);
}

/* a read's counts (and a system file's whole read): the game's or the walks' */
static void count_read(const app_disc *d, uint64_t took, uint64_t opening, uint64_t bytes, int aside)
{
    app_disc_kept *k = kept_of(d);
    if (!k)
        return;
    if (aside) {
        __atomic_add_fetch(&k->aside_reads, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch(&k->aside_bytes, bytes, __ATOMIC_RELAXED);
        __atomic_add_fetch(&k->aside_ns, took, __ATOMIC_RELAXED);
    } else {
        __atomic_add_fetch(&k->reads, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch(&k->bytes, bytes, __ATOMIC_RELAXED);
        __atomic_add_fetch(&k->read_ns, took, __ATOMIC_RELAXED);
        __atomic_add_fetch(&k->open_ns, opening, __ATOMIC_RELAXED);
    }
}

int64_t app_disc_read(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len)
{
    read_job j = {d, n, len, offset, buf, -1, 0, 0};
    app_disc_work(read_now, &j);
    return j.got;
}

int64_t app_disc_read_here(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len)
{
    read_job j = {d, n, len, offset, buf, -1, 0, 0};
    read_now(&j);
    return j.got;
}

int64_t app_disc_read_stock(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len)
{
    read_job j = {d, n, len, offset, buf, -1, 1, 1};
    read_now(&j);
    return j.got;
}

int64_t app_disc_read_aside(const app_disc *d, uint32_t n, uint64_t offset, void *buf, uint32_t len)
{
    read_job j = {d, n, len, offset, buf, -1, 1, 0};
    read_now(&j);
    return j.got;
}

/* a host file's size and time written (100 ns since 1601 on Windows, ns since 1970 elsewhere): 0, or -1 */
static int file_stamp(const char *path, uint64_t *size, uint64_t *when)
{
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return -1;
    *size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    *when = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return -1;
    *size = (uint64_t)st.st_size;
    *when = (uint64_t)st.st_mtim.tv_sec * 1000000000ull + (uint64_t)st.st_mtim.tv_nsec;
#endif
    return 0;
}

int app_disc_source(const app_disc *d, uint32_t n, char *out, uint32_t size)
{
    if (n == 0 || n >= d->count || d->e[n].dir || !size)
        return -1;
    char p[1400];
    const char *kind;
    if (app_disc_overlaid(d, n))
        kind = "mod", snprintf(p, sizeof p, "%s", d->over[n].host);
    else if (d->image)
        kind = "image", snprintf(p, sizeof p, "%s", d->root);
    else if (kind = "file", app_disc_host_path(d, n, p, sizeof p) != 0)
        return -1;
    uint64_t bytes = 0, when = 0;
    if (file_stamp(p, &bytes, &when) != 0)
        return -1;
    const int w = snprintf(out, size, "%s %s %llu %llu", kind, p, (unsigned long long)bytes, (unsigned long long)when);
    return w > 0 && (uint32_t)w < size ? 0 : -1;
}
