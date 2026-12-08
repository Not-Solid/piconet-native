/* disc_table.c: the file table, read (TableOf, Table) and written in one form (CanonicalTable), as
 * Launcher.Core's Files/DiscImage.Table.cs and DiscImage.cs do it (disc_check.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_check.h"
#include "disc_text.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }

static char *dup_n(const char *s, size_t n)
{
    char *d = (char *)malloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

void disc_table_free(disc_table *t)
{
    for (uint32_t i = 0; i < t->nfiles; i++)
        free(t->files[i].path);
    for (uint32_t i = 0; i < t->nfolders; i++)
        free(t->folders[i]);
    free(t->files);
    free(t->folders);
    memset(t, 0, sizeof *t);
}

static void too_large(size_t size, char *why)
{
    char a[32], b[32];
    snprintf(why, DISC_WHY, "Its file table is %s bytes, and no GameCube disc's is read beyond %s.", disc_n0((int64_t)size, a),
             disc_n0(DISC_LARGEST_TABLE, b));
}

int disc_table_of(const uint8_t *t, size_t size, uint64_t image_length, disc_table *out, char *why)
{
    memset(out, 0, sizeof *out);
    if (size < 12) {
        snprintf(why, DISC_WHY, "The file table is too short.");
        return DISC_ENDS;
    }
    if (size > DISC_LARGEST_TABLE) {
        too_large(size, why);
        return DISC_LIMIT;
    }
    const uint32_t count = be32(t + 8);
    if (count == 0 || (uint64_t)count * 12 > size) {
        snprintf(why, DISC_WHY, "The file table's entry count does not fit it.");
        return DISC_ENDS;
    }
    if (count > DISC_MOST_ENTRIES) {
        char a[32], b[32];
        snprintf(why, DISC_WHY, "Its file table names %s files and folders, and no GameCube disc is read with more than %s.",
                 disc_n0(count, a), disc_n0(DISC_MOST_ENTRIES, b));
        return DISC_LIMIT;
    }
    const uint8_t *names = t + (size_t)count * 12;
    const size_t names_size = size - (size_t)count * 12;
    out->files = (disc_file *)calloc(count, sizeof *out->files);
    out->folders = (char **)calloc(count, sizeof *out->folders);
    /* the open folders, the root first: a folder is pushed only while fewer than DISC_DEEPEST_FOLDER + 1 are open */
    const char *open_path[DISC_DEEPEST_FOLDER + 2];
    uint32_t open_end[DISC_DEEPEST_FOLDER + 2];
    int open = 1;
    open_path[0] = "";
    open_end[0] = count;
    char path[DISC_LONGEST_PATH + 2];
    for (uint32_t i = 1; i < count; i++) {
        while (i >= open_end[open - 1])
            open--;
        const uint8_t *e = t + (size_t)i * 12;
        const uint32_t name_at = be32(e) & 0xFFFFFFu;
        /* the name's end is looked for in the bytes a name may have and no further */
        const size_t room = name_at < names_size ? (names_size - name_at < DISC_LONGEST_NAME + 1 ? names_size - name_at : DISC_LONGEST_NAME + 1) : 0;
        const uint8_t *name = names + (name_at < names_size ? name_at : 0);
        const uint8_t *end = room ? (const uint8_t *)memchr(name, 0, room) : NULL;
        if (!end) {
            if (room > DISC_LONGEST_NAME) {
                snprintf(why, DISC_WHY, "Its file table has a name longer than %d characters.", DISC_LONGEST_NAME);
                goto limit;
            }
            snprintf(why, DISC_WHY, "The file table has a name without an end.");
            goto ends;
        }
        const size_t length = (size_t)(end - name);
        if (memchr(name, '/', length)) {
            snprintf(why, DISC_WHY, "Its file table has a name with a '/' in it.");
            goto limit;
        }
        const char *parent = open_path[open - 1];
        const size_t plen = strlen(parent);
        if (plen + (plen == 0 ? 0 : 1) + length > DISC_LONGEST_PATH) {
            snprintf(why, DISC_WHY, "Its file table has a path longer than %d characters, under %s.", DISC_LONGEST_PATH, parent);
            goto limit;
        }
        size_t w = 0;
        if (plen) {
            memcpy(path, parent, plen);
            path[plen] = '/';
            w = plen + 1;
        }
        disc_ascii(name, length, path + w);
        w += length;
        const uint32_t first = be32(e + 4), second = be32(e + 8);
        if (e[0] == 0) {
            if (second > INT32_MAX) {
                snprintf(why, DISC_WHY, "The file table's file %s has no valid length.", path);
                goto ends;
            }
            if ((uint64_t)first + second > image_length) {
                snprintf(why, DISC_WHY, "The image ends inside %s.", path);
                goto ends;
            }
            disc_file *f = &out->files[out->nfiles++];
            f->path = dup_n(path, w);
            f->offset = first;
            f->length = second;
            continue;
        }
        if (second <= i || second > count) {
            snprintf(why, DISC_WHY, "The file table's folder %s has no valid end.", path);
            goto ends;
        }
        if (open > DISC_DEEPEST_FOLDER) {
            snprintf(why, DISC_WHY, "Its file table has folders more than %d deep, under %s.", DISC_DEEPEST_FOLDER, parent);
            goto limit;
        }
        char *folder = dup_n(path, w);
        out->folders[out->nfolders++] = folder;
        open_path[open] = folder;
        open_end[open] = second;
        open++;
    }
    return DISC_OK;
limit:
    disc_table_free(out);
    return DISC_LIMIT;
ends:
    disc_table_free(out);
    return DISC_ENDS;
}

/* ---- Table ---- */
static const disc_file *s_sort_files;

static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static int cmp_upper(const char *a, const char *b)
{
    for (;; a++, b++) {
        const int x = up((unsigned char)*a), y = up((unsigned char)*b);
        if (x != y || !x)
            return x - y;
    }
}

static int by_upper_then_index(const void *pa, const void *pb)
{
    const uint32_t a = *(const uint32_t *)pa, b = *(const uint32_t *)pb;
    const int c = cmp_upper(s_sort_files[a].path, s_sort_files[b].path);
    return c ? c : (a < b ? -1 : a > b);
}

static int by_path(const void *pa, const void *pb)
{
    return strcmp(((const disc_file *)pa)->path, ((const disc_file *)pb)->path);
}

int disc_table_read(disc_source *s, disc_table *out, char *why)
{
    memset(out, 0, sizeof *out);
    uint32_t size = 0;
    int r = s->ops->sys_size(s, DISC_SYS_FST, &size, why);
    if (r != DISC_OK)
        return r;
    if (size > DISC_LARGEST_TABLE) {
        too_large(size, why);   /* before its bytes are allocated */
        return DISC_LIMIT;
    }
    uint8_t *bytes = (uint8_t *)malloc(size ? size : 1);
    r = s->ops->sys_read(s, DISC_SYS_FST, bytes, why);
    if (r == DISC_OK)
        r = disc_table_of(bytes, size, s->length, out, why);
    free(bytes);
    if (r != DISC_OK)
        return r;
    /* a path twice, or twice but for upper and lower case, which Windows would write into one file: the first file,
     * in the table's order, whose path came before */
    uint32_t *order = (uint32_t *)malloc((out->nfiles ? out->nfiles : 1) * sizeof *order);
    for (uint32_t i = 0; i < out->nfiles; i++)
        order[i] = i;
    s_sort_files = out->files;
    qsort(order, out->nfiles, sizeof *order, by_upper_then_index);
    uint32_t twice = UINT32_MAX;
    for (uint32_t i = 1; i < out->nfiles; i++)
        if (cmp_upper(out->files[order[i - 1]].path, out->files[order[i]].path) == 0 && order[i] < twice &&
            (i < 2 || cmp_upper(out->files[order[i - 2]].path, out->files[order[i]].path) != 0))
            twice = order[i];
    free(order);
    if (twice != UINT32_MAX) {
        snprintf(why, DISC_WHY, "The file table names %s twice.", out->files[twice].path);
        disc_table_free(out);
        return DISC_ENDS;
    }
    qsort(out->files, out->nfiles, sizeof *out->files, by_path);
    return DISC_OK;
}

/* ---- CanonicalTable ---- */
/* A path's parts compared as the table is written: inside each folder by the name in upper case (ordinal), two
 * names that differ in case only by the name itself; a folder before what is in it (a path before its longer ones) */
static int part_cmp(const char *a, size_t an, const char *b, size_t bn)
{
    const size_t n = an < bn ? an : bn;
    for (size_t i = 0; i < n; i++) {
        const int x = up((unsigned char)a[i]), y = up((unsigned char)b[i]);
        if (x != y)
            return x < y ? -1 : 1;
    }
    if (an != bn)
        return an < bn ? -1 : 1;
    const int c = memcmp(a, b, n);
    return c < 0 ? -1 : c > 0;
}

static int tree_cmp(const char *a, const char *b)
{
    for (;;) {
        if (!*a || !*b)
            return !*a && !*b ? 0 : !*a ? -1 : 1;
        const char *ae = strchr(a, '/'), *be = strchr(b, '/');
        const size_t an = ae ? (size_t)(ae - a) : strlen(a), bn = be ? (size_t)(be - b) : strlen(b);
        const int c = part_cmp(a, an, b, bn);
        if (c)
            return c;
        a += an + (ae ? 1 : 0);
        b += bn + (be ? 1 : 0);
        if (!ae && !be)
            return 0;
    }
}

typedef struct node {
    const char *path;
    int64_t length; /* -1: a folder */
} node;

static int node_tree_cmp(const void *pa, const void *pb)
{
    const node *a = (const node *)pa, *b = (const node *)pb;
    const int c = tree_cmp(a->path, b->path);
    /* the same path as a folder and a file is refused before the sort; a folder named twice sorts together */
    return c;
}

static int str_cmp(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

int disc_canonical_table(const disc_table *t, uint32_t files_at, uint8_t **out, size_t *size, char *why)
{
    *out = NULL;
    *size = 0;
    /* every folder: those named and every one a path goes through */
    size_t nf = 0, cap = 16;
    char **folders = (char **)malloc(cap * sizeof *folders);
#define ADD_PREFIXES(p, whole)                                                                                         \
    do {                                                                                                               \
        const char *q_ = (p);                                                                                          \
        for (const char *c_ = q_; ; c_++) {                                                                            \
            if (*c_ == '/' || (!*c_ && (whole))) {                                                                     \
                if (nf == cap)                                                                                         \
                    folders = (char **)realloc(folders, (cap *= 2) * sizeof *folders);                                \
                folders[nf++] = dup_n(q_, (size_t)(c_ - q_));                                                          \
            }                                                                                                          \
            if (!*c_)                                                                                                  \
                break;                                                                                                 \
        }                                                                                                              \
    } while (0)
    for (uint32_t i = 0; i < t->nfolders; i++)
        ADD_PREFIXES(t->folders[i], 1);
    for (uint32_t i = 0; i < t->nfiles; i++)
        ADD_PREFIXES(t->files[i].path, 0);
#undef ADD_PREFIXES
    qsort(folders, nf, sizeof *folders, str_cmp);
    size_t unique = 0;
    for (size_t i = 0; i < nf; i++) {
        if (unique && strcmp(folders[unique - 1], folders[i]) == 0) {
            free(folders[i]);
            continue;
        }
        folders[unique++] = folders[i];
    }
    nf = unique;
    int r = DISC_OK;
    /* a path twice: a file and a folder of one name (two files of one name, the table's reader refused) */
    for (uint32_t i = 0; i < t->nfiles && r == DISC_OK; i++) {
        const char *p = t->files[i].path;
        if (bsearch(&p, folders, nf, sizeof *folders, str_cmp)) {
            snprintf(why, DISC_WHY, "The file table names %s as a file and as a folder.", p);
            r = DISC_ENDS;
        }
        if (i > 0 && strcmp(t->files[i - 1].path, p) == 0) {
            snprintf(why, DISC_WHY, "The file table names %s twice.", p);
            r = DISC_ENDS;
        }
    }
    const size_t count = nf + t->nfiles;
    node *nodes = (node *)malloc((count ? count : 1) * sizeof *nodes);
    uint8_t *table = NULL;
    char *names = NULL;
    if (r != DISC_OK)
        goto done;
    for (size_t i = 0; i < nf; i++)
        nodes[i] = (node){folders[i], -1};
    for (uint32_t i = 0; i < t->nfiles; i++)
        nodes[nf + i] = (node){t->files[i].path, t->files[i].length};
    qsort(nodes, count, sizeof *nodes, node_tree_cmp);
    /* entry 0 is the root; entry k + 1 is nodes[k]. A folder's parent and end from the open folders */
    const size_t entries = count + 1;
    size_t names_size = 0;
    for (size_t k = 0; k < count; k++) {
        const char *slash = strrchr(nodes[k].path, '/');
        names_size += strlen(slash ? slash + 1 : nodes[k].path) + 1;
    }
    if (names_size > 0xFFFFFFu) {
        snprintf(why, DISC_WHY, "The file names do not fit a file table.");
        r = DISC_ENDS;
        goto done;
    }
    table = (uint8_t *)calloc(1, entries * 12 + names_size);
    names = (char *)table + entries * 12;
    size_t name_at = 0;
    uint64_t place = files_at;
    uint32_t open[DISC_LONGEST_PATH + 2];
    const char *open_path[DISC_LONGEST_PATH + 2];
    int depth = 0; /* open[0..depth-1]: the folders around the current node, by entry */
    for (size_t k = 0; k < count; k++) {
        const uint32_t self = (uint32_t)(k + 1);
        const char *p = nodes[k].path;
        /* close the folders this node is not inside */
        while (depth > 0) {
            const size_t n = strlen(open_path[depth - 1]);
            if (strncmp(p, open_path[depth - 1], n) == 0 && p[n] == '/')
                break;
            put32(table + (size_t)open[depth - 1] * 12 + 8, self);
            depth--;
        }
        const char *slash = strrchr(p, '/');
        const char *leaf = slash ? slash + 1 : p;
        const size_t len = strlen(leaf);
        memcpy(names + name_at, leaf, len);
        names[name_at + len] = 0;
        uint8_t *e = table + (size_t)self * 12;
        if (nodes[k].length < 0) {
            put32(e, 1u << 24 | (uint32_t)name_at);
            put32(e + 4, depth ? open[depth - 1] : 0);
            open[depth] = self;
            open_path[depth] = p;
            depth++;
        } else {
            if (place > UINT32_MAX) {
                snprintf(why, DISC_WHY, "The files do not fit a GameCube disc.");
                r = DISC_ENDS;
                goto done;
            }
            put32(e, (uint32_t)name_at);
            put32(e + 4, (uint32_t)place);
            put32(e + 8, (uint32_t)nodes[k].length);
            place = (place + (uint64_t)nodes[k].length + DISC_CANONICAL_ALIGNMENT - 1) / DISC_CANONICAL_ALIGNMENT *
                    DISC_CANONICAL_ALIGNMENT;
        }
        name_at += len + 1;
    }
    while (depth > 0) {
        put32(table + (size_t)open[depth - 1] * 12 + 8, (uint32_t)entries);
        depth--;
    }
    put32(table, 1u << 24);
    put32(table + 4, 0);
    put32(table + 8, (uint32_t)entries);
    *out = table;
    *size = entries * 12 + names_size;
    table = NULL;
done:
    free(table);
    free(nodes);
    for (size_t i = 0; i < nf; i++)
        free(folders[i]);
    free(folders);
    return r;
}
