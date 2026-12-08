/* disccheck: the disc checks (disc_check.h) from the command line, one key=value a line, for the gate against the
 * 0.6.5 launcher's C# (tools/gate/) and for a look at a player's image or folder. Reads only.
 *   disccheck kind FILE             the kind of file by its first bytes
 *   disccheck refusal FILE          the first look (the disc page): kind, game id, disc, revision
 *   disccheck check FILE [--record prepared.json]
 *                                   the first look, then the whole check of a plain image; the folder's digests with
 *                                   the pins' words, or with the record's words
 *   disccheck folder DIR [--orig]   the whole check over a game folder: a launcher's prepared one (its record found
 *                                   beside it: the words taken back on reading, the folder's digest with them) or a
 *                                   hand-extracted one (--orig: its *.orig files read)
 *   disccheck prepared DIR          a launcher's prepared folder found and its cheap status (the named files)
 *   disccheck canonical FILE|DIR    the table in its one form: size and SHA-256
 *   disccheck sha256 FILE           a file's SHA-256, read in pieces (the platform's hash on 1.4 GB)
 * Exit: 0 ready / nothing against it, 1 refused, 2 usage or a failure of the tool.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "disc_check.h"
#include "disc_record.h"
#include "disc_sha256.h"

static void verdict(const disc_verdict *v)
{
    printf("outcome=%s\nmessage=%s\nfile=%s\n", disc_outcome_name(v->outcome), v->message, v->file);
}

static void checked(const disc_checked *c)
{
    printf("content_sha256=%s\nfiles_sha256=%s\nfolder_sha256=%s\nfiles_bytes=%lld\ntotal_bytes=%lld\nfiles=%u\nfolders=%u\n",
           c->content_sha256, c->files_sha256, c->folder_sha256, (long long)c->files_bytes, (long long)c->total_bytes, c->files,
           c->folders);
}

static double now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + t.tv_nsec / 1e9;
}

static int canonical(disc_source *s)
{
    char why[DISC_WHY];
    disc_table t;
    if (disc_table_read(s, &t, why) != DISC_OK) {
        printf("table=%s\n", why);
        return 1;
    }
    uint8_t *bytes;
    size_t size;
    if (disc_canonical_table(&t, disc_pins_game.layout[DISC_LAYOUT_FILES_AT], &bytes, &size, why) != DISC_OK) {
        printf("canonical=%s\n", why);
        disc_table_free(&t);
        return 1;
    }
    char hex[65];
    disc_sha256_hex(bytes, size, hex);
    printf("files=%u\nfolders=%u\ncanonical_size=%zu\ncanonical_sha256=%s\n", t.nfiles, t.nfolders, size, hex);
    free(bytes);
    disc_table_free(&t);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "disccheck kind|refusal|check|folder|prepared|canonical|sha256 PATH [--record FILE] [--orig]\n");
        return 2;
    }
    const char *what = argv[1], *path = argv[2], *record = NULL;
    int orig = 0;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--record") && i + 1 < argc)
            record = argv[++i];
        else if (!strcmp(argv[i], "--orig"))
            orig = 1;
    }
    const disc_pins *pins = &disc_pins_game;
    char why[DISC_WHY];
    disc_verdict v;
    disc_checked c;
    if (!strcmp(what, "kind")) {
        disc_kind k;
        if (disc_kind_path(path, &k, why) != DISC_OK) {
            printf("kind=error %s\n", why);
            return 2;
        }
        printf("kind=%s\n", disc_kind_name(k));
        return 0;
    }
    if (!strcmp(what, "sha256")) {
        FILE *f = disc_fopen(path, "rb");
        if (!f)
            return 2;
        static uint8_t piece[1 << 20];
        disc_sha256 h;
        disc_sha256_begin(&h);
        size_t n;
        const double t0 = now();
        while ((n = fread(piece, 1, sizeof piece, f)) > 0)
            disc_sha256_add(&h, piece, n);
        fclose(f);
        uint8_t d[32];
        char hex[65];
        const int r = disc_sha256_end(&h, d);
        disc_hex(d, 32, hex);
        printf("sha256=%s\nseconds=%.2f\n", hex, now() - t0);
        return r ? 2 : 0;
    }
    if (!strcmp(what, "refusal") || !strcmp(what, "check") || (!strcmp(what, "canonical") && disc_file_size(path) >= 0)) {
        disc_source *s = NULL;
        if (disc_refusal(path, pins, &v, &s)) {
            printf("refusal=yes\n");
            verdict(&v);
            if (!strcmp(what, "refusal"))
                printf("status=%s\n", disc_status_name(disc_page_status(path, pins, NULL)));
            return 1;
        }
        if (!strcmp(what, "refusal")) {
            printf("refusal=none\n");
            printf("status=%s\n", disc_status_name(disc_page_status(path, pins, NULL)));
            disc_source_close(s);
            return 0;
        }
        if (!strcmp(what, "canonical")) {
            const int r = canonical(s);
            disc_source_close(s);
            return r;
        }
        disc_record rec;
        int has = 0;
        if (record) {
            if (disc_record_read(record, &rec, why) != 0) {
                fprintf(stderr, "disccheck: %s\n", why);
                disc_source_close(s);
                return 2;
            }
            has = 1;
        }
        const double t0 = now();
        const int r = disc_check(s, pins, has ? rec.words : NULL, has ? rec.nwords : 0, NULL, &v, &c);
        verdict(&v);
        if (!r)
            checked(&c);
        printf("seconds=%.2f\n", now() - t0);
        if (has)
            disc_record_free(&rec);
        disc_source_close(s);
        return r;
    }
    if (!strcmp(what, "folder") || !strcmp(what, "prepared") || !strcmp(what, "canonical")) {
        disc_prepared p;
        disc_source *s = NULL;
        int words_from_record = 0;
        if (!orig && disc_prepared_find(path, pins, &p) == 0) {
            disc_prepared_status(&p, pins);
            printf("game=%s\nrecord=%s\nstatus=%s\nstatus_file=%s\n", p.game, p.record_path, p.message, p.file);
            if (p.has_record)
                printf("record_folder_sha256=%s\nrecord_files_sha256=%s\nrecord_words=%d\n", p.record.folder_sha256,
                       p.record.files_sha256, p.record.nwords);
            if (!strcmp(what, "prepared")) {
                const int ready = p.state == DISC_READY;
                disc_prepared_free(&p);
                return ready ? 0 : 1;
            }
            s = disc_prepared_source(&p, why);
            words_from_record = p.has_record;
        } else {
            memset(&p, 0, sizeof p);
            s = disc_folder_source(path, NULL, 0, orig, why);
        }
        if (!s) {
            printf("source=%s\n", why);
            disc_prepared_free(&p);
            return 2;
        }
        int r;
        if (!strcmp(what, "canonical")) {
            r = canonical(s);
        } else if ((r = disc_identity(s, pins, &v)) == 0) {
            const double t0 = now();
            r = disc_check(s, pins, words_from_record ? p.record.words : NULL, words_from_record ? p.record.nwords : 0, NULL, &v, &c);
            verdict(&v);
            if (!r)
                checked(&c);
            printf("seconds=%.2f\n", now() - t0);
        } else {
            verdict(&v);
        }
        disc_source_close(s);
        disc_prepared_free(&p);
        return r;
    }
    fprintf(stderr, "disccheck: no command %s\n", what);
    return 2;
}
