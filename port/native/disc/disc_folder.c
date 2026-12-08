/* disc_folder.c: a prepared game folder as a source (disc_source.h). Read only: the words the launcher's
 * preparation wrote are put back to their stock values in the bytes read, never in the folder.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_source.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct folder_source {
    disc_source src;
    char root[2048];
    int prefer_orig;
    disc_word *words;
    char **word_strings;
    int nwords;
    /* the file read last, held open: a file is read in pieces */
    char open_path[2300];
    FILE *open;
} folder_source;

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static char *dup(const char *s)
{
    const size_t n = strlen(s ? s : "") + 1;
    char *d = (char *)malloc(n);
    memcpy(d, s ? s : "", n);
    return d;
}

/* DIR/NAME on the host, NAME's .orig when the folder is a hand-extracted one and has it */
static void host_path(const folder_source *s, const char *name, char *out, size_t size)
{
    if (s->prefer_orig) {
        snprintf(out, size, "%s/%s.orig", s->root, name);
        if (disc_file_size(out) >= 0)
            return;
    }
    snprintf(out, size, "%s/%s", s->root, name);
}

int disc_words_restore(const disc_word *words, int nwords, const char *name, FILE *f, uint64_t file_size, uint64_t at,
                       uint8_t *buf, uint32_t len, char *why)
{
    for (int i = 0; i < nwords; i++) {
        const disc_word *w = &words[i];
        if (strcmp(w->file, name) != 0)
            continue;
        const uint64_t start = (uint64_t)(int64_t)w->offset;
        if (w->offset < 0 || start + 4 > file_size) {
            snprintf(why, DISC_WHY, "The word at 0x%X (%s) is outside %s.", (unsigned)w->offset, w->what, name);
            return DISC_ENDS;
        }
        if (start + 4 <= at || start >= at + len)
            continue;
        uint8_t word[4];
        if (start >= at && start + 4 <= at + len) {
            memcpy(word, buf + (start - at), 4);
        } else {
            const long back = f ? ftell(f) : -1;
            if (back < 0 || fseek(f, (long)start, SEEK_SET) != 0 || fread(word, 1, 4, f) != 4 || fseek(f, back, SEEK_SET) != 0) {
                snprintf(why, DISC_WHY, "%s cannot be read.", name);
                return DISC_IO;
            }
        }
        const uint32_t found = be32(word);
        if (found != w->written && found != w->original) {
            snprintf(why, DISC_WHY,
                     "%s holds %08X at 0x%X (%s), neither %08X nor %08X: the record of what was prepared does not fit "
                     "these game files.",
                     name, found, (unsigned)w->offset, w->what, w->written, w->original);
            return DISC_ENDS;
        }
        const uint8_t stock[4] = {(uint8_t)(w->original >> 24), (uint8_t)(w->original >> 16), (uint8_t)(w->original >> 8),
                                  (uint8_t)w->original};
        for (int b = 0; b < 4; b++)
            if (start + b >= at && start + b < at + len)
                buf[start + b - at] = stock[b];
    }
    return DISC_OK;
}

static int folder_sys_size(disc_source *src, int which, uint32_t *size, char *why)
{
    folder_source *s = (folder_source *)src;
    char p[2300];
    host_path(s, disc_sys_names[which], p, sizeof p);
    const int64_t n = disc_file_size(p);
    if (n < 0) {
        snprintf(why, DISC_WHY, "The folder has no %s.", disc_sys_names[which]);
        return DISC_ENDS;
    }
    if (n > DISC_CONSOLE_MEMORY) {
        snprintf(why, DISC_WHY, "Its %s is larger than the console's memory.", disc_sys_names[which]);
        return DISC_LIMIT;
    }
    *size = (uint32_t)n;
    return DISC_OK;
}

static int folder_sys_read(disc_source *src, int which, uint8_t *buf, char *why)
{
    folder_source *s = (folder_source *)src;
    uint32_t size = 0;
    int r = folder_sys_size(src, which, &size, why);
    if (r != DISC_OK)
        return r;
    char p[2300];
    host_path(s, disc_sys_names[which], p, sizeof p);
    FILE *f = disc_fopen(p, "rb");
    if (!f || fread(buf, 1, size, f) != size) {
        snprintf(why, DISC_WHY, "%s cannot be read.", p);
        r = DISC_IO;
    }
    if (r == DISC_OK)
        r = disc_words_restore(s->words, s->nwords, disc_sys_names[which], f, size, 0, buf, size, why);
    if (f)
        fclose(f);
    return r;
}

static int folder_file_read(disc_source *src, const disc_file *file, uint64_t at, void *buf, uint32_t len, char *why)
{
    folder_source *s = (folder_source *)src;
    char name[1100], p[2300];
    snprintf(name, sizeof name, "files/%s", file->path);
    host_path(s, name, p, sizeof p);
    if (!s->open || strcmp(p, s->open_path) != 0) {
        if (s->open)
            fclose(s->open);
        s->open = disc_fopen(p, "rb");
        snprintf(s->open_path, sizeof s->open_path, "%s", p);
        if (!s->open) {
            snprintf(why, DISC_WHY, "The folder has no %s.", name);
            return DISC_ENDS;
        }
        if (fseek(s->open, 0, SEEK_END) != 0 || ftell(s->open) != (long)file->length) {
            fclose(s->open);
            s->open = NULL;
            snprintf(why, DISC_WHY, "%s has another size than the file table says.", name);
            return DISC_ENDS;
        }
    }
    if (at + len > file->length) {
        snprintf(why, DISC_WHY, "The image ends inside %s.", file->path);
        return DISC_ENDS;
    }
    if (fseek(s->open, (long)at, SEEK_SET) != 0 || fread(buf, 1, len, s->open) != len) {
        snprintf(why, DISC_WHY, "%s cannot be read.", p);
        return DISC_IO;
    }
    return disc_words_restore(s->words, s->nwords, name, s->open, file->length, at, (uint8_t *)buf, len, why);
}

static void folder_close(disc_source *src)
{
    folder_source *s = (folder_source *)src;
    if (s->open)
        fclose(s->open);
    for (int i = 0; i < 2 * s->nwords; i++)
        free(s->word_strings[i]);
    free(s->word_strings);
    free(s->words);
    free(s);
}

static const disc_source_ops folder_ops = {folder_sys_size, folder_sys_read, folder_file_read, folder_close};

disc_source *disc_folder_source(const char *dir, const disc_word *restore_words, int nrestore, int prefer_orig, char *why)
{
    char p[2300];
    snprintf(p, sizeof p, "%s/sys/boot.bin", dir);
    if (disc_file_size(p) < 0) {
        snprintf(why, DISC_WHY, "%s is not a game folder: it has no sys/boot.bin.", dir);
        return NULL;
    }
    folder_source *s = (folder_source *)calloc(1, sizeof *s);
    s->src.ops = &folder_ops;
    s->src.length = UINT64_MAX;
    s->src.image = 0;
    snprintf(s->root, sizeof s->root, "%s", dir);
    s->prefer_orig = prefer_orig;
    if (nrestore > 0) {
        s->words = (disc_word *)calloc((size_t)nrestore, sizeof *s->words);
        s->word_strings = (char **)calloc(2 * (size_t)nrestore, sizeof *s->word_strings);
        for (int i = 0; i < nrestore; i++) {
            s->words[i] = restore_words[i];
            s->words[i].file = s->word_strings[2 * i] = dup(restore_words[i].file);
            s->words[i].what = s->word_strings[2 * i + 1] = dup(restore_words[i].what);
        }
        s->nwords = nrestore;
    }
    return &s->src;
}
