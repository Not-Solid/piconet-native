/* disc_check.c: the launcher's disc checks over any source (disc_check.h): Files/DiscPrep.Game.cs (Refusal),
 * DiscPrep.Copy.cs (Extract, without writing), DiscPrep.Words.cs (the words tried), DiscPrep.Record.cs (the digests).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_check.h"
#include "disc_sha256.h"
#include "disc_text.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static int disc_strcasecmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        const int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b);
        if (x != y || !x)
            return x - y;
    }
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }

const char *disc_outcome_name(disc_outcome o)
{
    static const char *const names[] = {"Prepared", "AlreadyReady", "Refreshed", "ImageMissing", "NotADisc", "UnsupportedFormat",
                                        "WrongGame", "WrongVersion", "ModifiedFile", "DamagedImage", "NotEnoughSpace",
                                        "Cancelled", "Failed", "Busy"};
    return (unsigned)o < sizeof names / sizeof *names ? names[o] : "?";
}

const disc_named *disc_pins_named(const disc_pins *pins, const char *name)
{
    for (int i = 0; i < pins->nnamed; i++)
        if (!strcmp(pins->named[i].name, name))
            return &pins->named[i];
    return NULL;
}

static int say(disc_verdict *v, disc_outcome outcome, const char *file, const char *fmt, ...)
{
    v->outcome = outcome;
    snprintf(v->file, sizeof v->file, "%s", file ? file : "");
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(v->message, sizeof v->message, fmt, ap);
    va_end(ap);
    return 1;
}

/* ---- the digests (DiscPrep.Record.cs) ---- */
static int by_path(const void *a, const void *b)
{
    return strcmp((*(const disc_hashed *const *)a)->path, (*(const disc_hashed *const *)b)->path);
}

int disc_content_digest(const disc_hashed *files, size_t n, char hex[65])
{
    const disc_hashed **sorted = (const disc_hashed **)malloc((n ? n : 1) * sizeof *sorted);
    for (size_t i = 0; i < n; i++)
        sorted[i] = &files[i];
    qsort(sorted, n, sizeof *sorted, by_path);
    disc_sha256 whole;
    disc_sha256_begin(&whole);
    for (size_t i = 0; i < n; i++) {
        uint8_t number[8];
        const uint64_t len = strlen(sorted[i]->path), size = (uint64_t)sorted[i]->size;
        for (int b = 0; b < 8; b++)
            number[b] = (uint8_t)(len >> (56 - 8 * b));
        disc_sha256_add(&whole, number, 8);
        disc_sha256_add(&whole, sorted[i]->path, len);
        for (int b = 0; b < 8; b++)
            number[b] = (uint8_t)(size >> (56 - 8 * b));
        disc_sha256_add(&whole, number, 8);
        char lower[64];
        for (int c = 0; c < 64; c++)
            lower[c] = (char)tolower((unsigned char)sorted[i]->sha256[c]);
        disc_sha256_add(&whole, lower, 64);
    }
    free(sorted);
    uint8_t d[32];
    const int r = disc_sha256_end(&whole, d);
    disc_hex(d, 32, hex);
    return r;
}

int disc_folder_digest(const disc_hashed *system, size_t n, int64_t files_bytes, const char *files_sha256, char hex[65])
{
    disc_hashed *all = (disc_hashed *)malloc((n + 1) * sizeof *all);
    memcpy(all, system, n * sizeof *all);
    all[n].path = "files";
    all[n].size = files_bytes;
    snprintf(all[n].sha256, sizeof all[n].sha256, "%s", files_sha256);
    const int r = disc_content_digest(all, n + 1, hex);
    free(all);
    return r;
}

/* ---- Refusal (DiscPrep.Game.cs) ---- */
static int is_file(const char *path)
{
#ifdef _WIN32
    wchar_t w[4096];
    struct _stat64 st;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, 4096) && _wstat64(w, &st) == 0 &&
           (st.st_mode & _S_IFMT) == _S_IFREG;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
#endif
}

static int blank(const char *s)
{
    for (; s && *s; s++)
        if (!isspace((unsigned char)*s))
            return 0;
    return 1;
}

int disc_identity(disc_source *s, const disc_pins *pins, disc_verdict *v)
{
    char why[DISC_WHY];
    uint32_t size = 0;
    uint8_t h[DISC_HEADER_SIZE];
    int r = s->ops->sys_size(s, DISC_SYS_BOOT, &size, why);
    if (r == DISC_OK && size != DISC_HEADER_SIZE) {
        snprintf(why, sizeof why, "Its sys/boot.bin is %u bytes, and the header is %u.", size, DISC_HEADER_SIZE);
        r = DISC_ENDS;
    }
    if (r == DISC_OK)
        r = s->ops->sys_read(s, DISC_SYS_BOOT, h, why);
    if (r != DISC_OK)
        return say(v, DISC_DAMAGED_IMAGE, NULL, "The game's header cannot be read: %s", why);
    char id[7], title[0x3E1];
    disc_ascii(h, 6, id);
    const uint8_t *t = h + 0x20, *end = (const uint8_t *)memchr(t, 0, 0x3E0);
    disc_ascii(t, end ? (size_t)(end - t) : 0x3E0, title);
    /* Trim: the white space at both ends */
    char *a = title, *z = title + strlen(title);
    while (*a && isspace((unsigned char)*a))
        a++;
    while (z > a && isspace((unsigned char)z[-1]))
        *--z = 0;
    const int disc = h[6], revision = h[7];
    if (memcmp(id, pins->game_id, 6) != 0) {
        const char *region = id[3] == 'E' ? "the USA" : id[3] == 'J' ? "Japan" : id[3] == 'P' ? "Europe" : NULL;
        const int same_game = !memcmp(id, pins->game_id, 3) && !memcmp(id + 4, pins->game_id + 4, 2);
        if (same_game && region)
            return say(v, DISC_WRONG_GAME, NULL, "This is the game's disc for %s (%s). The launcher needs %s, %s.", region, id,
                       pins->name, pins->game_id);
        return say(v, DISC_WRONG_GAME, NULL, "This is another game: %s (%s). The launcher needs %s, %s.", a, id, pins->name,
                   pins->game_id);
    }
    if (disc != pins->disc || revision != pins->revision)
        return say(v, DISC_WRONG_VERSION, NULL,
                   "This is %s, disc %d, revision %d. The launcher needs disc %d, revision %d: the game program was made from "
                   "that one.",
                   pins->name, disc + 1, revision, pins->disc + 1, pins->revision);
    return 0;
}

static const char k_convert[] = "The launcher reads plain ISO images only. In Dolphin, right-click the game, choose Convert "
                                "File, pick the format ISO, and choose the new file here.";

int disc_refusal(const char *path, const disc_pins *pins, disc_verdict *v, disc_source **image)
{
    if (image)
        *image = NULL;
    memset(v, 0, sizeof *v);
    if (blank(path) || !is_file(path))
        return say(v, DISC_IMAGE_MISSING, NULL, "There is no disc image at %s.", path ? path : "");
    char why[DISC_WHY];
    disc_kind kind = DISC_KIND_UNKNOWN;
    if (disc_kind_path(path, &kind, why) != DISC_OK)
        return say(v, DISC_DAMAGED_IMAGE, NULL, "The disc image cannot be read: %s", why);
    switch (kind) {
    case DISC_KIND_RVZ: return say(v, DISC_UNSUPPORTED_FORMAT, NULL, "This is a compressed disc image (RVZ). %s", k_convert);
    case DISC_KIND_WIA: return say(v, DISC_UNSUPPORTED_FORMAT, NULL, "This is a compressed disc image (WIA). %s", k_convert);
    case DISC_KIND_GCZ: return say(v, DISC_UNSUPPORTED_FORMAT, NULL, "This is a compressed disc image (GCZ). %s", k_convert);
    case DISC_KIND_CISO: return say(v, DISC_UNSUPPORTED_FORMAT, NULL, "This is a compact disc image (CISO). %s", k_convert);
    case DISC_KIND_NKIT:
        return say(v, DISC_UNSUPPORTED_FORMAT, NULL,
                   "This is an NKit image: a shrunk copy whose header holds NKit's own data where the original's was. Restore "
                   "it to a full ISO with the NKit tools (Dolphin's Convert File does not put the original back), or dump the "
                   "disc again.");
    case DISC_KIND_ARCHIVE:
        return say(v, DISC_UNSUPPORTED_FORMAT, NULL, "This is an archive (.zip, .7z or .rar). Unpack it and choose the disc image inside.");
    case DISC_KIND_WBFS:
    case DISC_KIND_WII:
        return say(v, DISC_WRONG_GAME, NULL, "This is a Wii disc image. The launcher needs %s for the GameCube (%s).", pins->name,
                   pins->game_id);
    case DISC_KIND_UNKNOWN: return say(v, DISC_NOT_A_DISC, NULL, "This file is not a GameCube disc image.");
    case DISC_KIND_GAMECUBE: break;
    }
    disc_raw *raw = disc_iso_raw(path, why);
    if (!raw)
        return say(v, DISC_DAMAGED_IMAGE, NULL, "The disc image cannot be read: %s", why);
    const uint64_t length = raw->length;
    disc_source *s = NULL;
    const int r = disc_image_source(raw, &s, why);
    char n[32];
    if (r == DISC_LIMIT)
        return say(v, DISC_DAMAGED_IMAGE, NULL,
                   "This disc image was changed or is damaged. %s Dump the disc again, or check the image in Dolphin "
                   "(Properties, Verify).",
                   why);
    if (r == DISC_ENDS)
        return say(v, DISC_DAMAGED_IMAGE, NULL, "This disc image is incomplete: %s It is %s bytes.", why, disc_n0((int64_t)length, n));
    if (r != DISC_OK)
        return say(v, DISC_DAMAGED_IMAGE, NULL, "The disc image cannot be read: %s", why);
    if (disc_identity(s, pins, v)) {
        disc_source_close(s);
        return 1;
    }
    if (image)
        *image = s;
    else
        disc_source_close(s);
    return 0;
}

disc_status disc_page_status(const char *path, const disc_pins *pins, disc_verdict *v)
{
    disc_verdict own;
    if (!v)
        v = &own;
    if (!disc_refusal(path, pins, v, NULL))
        return DISC_STATUS_OK;
    switch (v->outcome) {
    case DISC_IMAGE_MISSING: return DISC_STATUS_MISSING;
    case DISC_WRONG_GAME:
    case DISC_WRONG_VERSION: return DISC_STATUS_WRONG_GAME;
    default: return DISC_STATUS_UNSUPPORTED;
    }
}

const char *disc_status_name(disc_status s)
{
    static const char *const names[] = {"Missing", "Unsupported", "WrongGame", "Ok"};
    return (unsigned)s < 4 ? names[s] : "?";
}

/* ---- Extract, nothing written (DiscPrep.Copy.cs) ---- */
static int incomplete(disc_verdict *v, const disc_source *s, const char *why)
{
    char n[32];
    if (!s->image)
        return say(v, DISC_DAMAGED_IMAGE, NULL, "These game files are incomplete: %s", why);
    return say(v, DISC_DAMAGED_IMAGE, NULL, "This disc image is incomplete: %s It is %s bytes.", why, disc_n0((int64_t)s->length, n));
}

static int no_disc(disc_verdict *v, const char *why)
{
    return say(v, DISC_DAMAGED_IMAGE, NULL,
               "This disc image was changed or is damaged. %s Dump the disc again, or check the image in Dolphin (Properties, "
               "Verify).",
               why);
}

static int modified(disc_verdict *v, const disc_pins *pins, const char *name)
{
    return say(v, DISC_MODIFIED_FILE, name, "This disc image is not an unchanged %s: its file %s is modified or damaged.", pins->name,
               name);
}

/* a failed read of the source, as a refusal */
static int read_failed(disc_verdict *v, const disc_source *s, int r, const char *why)
{
    return r == DISC_ENDS ? incomplete(v, s, why) : r == DISC_LIMIT ? no_disc(v, why)
                                                                     : say(v, DISC_DAMAGED_IMAGE, NULL, "The disc image cannot be read: %s", why);
}

/* Pinned: the bytes are what the pin says (or no pin names them) */
static int pinned(disc_verdict *v, const disc_pins *pins, const char *name, const uint8_t *bytes, uint32_t size)
{
    const disc_named *pin = disc_pins_named(pins, name);
    if (!pin)
        return 0;
    char hex[65];
    disc_sha256_hex(bytes, size, hex);
    if (pin->size != (int64_t)size || disc_strcasecmp(pin->sha256, hex) != 0)
        return modified(v, pins, name);
    return 0;
}

/* a name the launcher will not write: an empty part, "." or "..", a character Windows refuses, a control one */
static int bad_name(const char *path)
{
    const char *p = path;
    for (;;) {
        const char *e = strchr(p, '/');
        const size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n == 0 || (n == 1 && p[0] == '.') || (n == 2 && p[0] == '.' && p[1] == '.'))
            return 1;
        for (size_t i = 0; i < n; i++) {
            const unsigned char c = (unsigned char)p[i];
            if (strchr("\\/:*?\"<>|", c) || c < 0x20 || c == 0x7F)
                return 1;
        }
        if (!e)
            return 0;
        p = e + 1;
    }
}

static int find_file(const disc_table *t, const char *path)
{
    size_t lo = 0, hi = t->nfiles;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        const int c = strcmp(t->files[mid].path, path);
        if (c == 0)
            return (int)mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return -1;
}

typedef struct held {
    const char *name;
    uint8_t *bytes;
    uint32_t size;
    uint8_t *patched; /* NULL: no word in it */
} held;

static held *held_of(held *h, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(h[i].name, name))
            return &h[i];
    return NULL;
}

typedef struct order_item {
    uint32_t index;
    uint64_t offset;
} order_item;

static int by_offset(const void *pa, const void *pb)
{
    const order_item *a = (const order_item *)pa, *b = (const order_item *)pb;
    if (a->offset != b->offset)
        return a->offset < b->offset ? -1 : 1;
    return a->index < b->index ? -1 : a->index > b->index; /* OrderBy is stable */
}

static int word_cmp(const void *pa, const void *pb)
{
    const disc_word *a = (const disc_word *)pa, *b = (const disc_word *)pb;
    const int c = strcmp(a->file, b->file);
    return c ? c : (a->offset < b->offset ? -1 : a->offset > b->offset);
}

int disc_check(disc_source *s, const disc_pins *pins, const disc_word *words, int nwords, const disc_sink *sink,
               disc_verdict *v, disc_checked *out)
{
    memset(v, 0, sizeof *v);
    memset(out, 0, sizeof *out);
    char why[DISC_WHY];
    int refused = 0, r;
    held named[64 + DISC_SYS_COUNT];
    int nheld = 0;
    disc_table table = {0};
    uint8_t *canon = NULL;
    size_t canon_size = 0;
    disc_hashed *hashes = NULL;
    disc_word *all = NULL;
    uint8_t *buffer = NULL;

    /* the system area but the table, each held against its pin; the header's layout words the pinned ones first */
    for (int which = DISC_SYS_BOOT; which < DISC_SYS_FST && !refused; which++) {
        const char *name = disc_sys_names[which];
        uint32_t size = 0;
        if ((r = s->ops->sys_size(s, which, &size, why)) != DISC_OK) {
            refused = read_failed(v, s, r, why);
            break;
        }
        const disc_named *pin = disc_pins_named(pins, name);
        if (pin && pin->size != (int64_t)size) {
            refused = modified(v, pins, name);
            break;
        }
        uint8_t *bytes = (uint8_t *)malloc(size ? size : 1);
        named[nheld++] = (held){name, bytes, size, NULL};
        if ((r = s->ops->sys_read(s, which, bytes, why)) != DISC_OK) {
            refused = read_failed(v, s, r, why);
            break;
        }
        for (int i = 0; which == DISC_SYS_BOOT && i < DISC_LAYOUT_WORDS; i++)
            put32(bytes + DISC_LAYOUT_AT + 4 * i, pins->layout[i]);
        refused = pinned(v, pins, name, bytes, size);
    }

    /* the files and folders by the table; a name the launcher will not write is a refusal */
    if (!refused && (r = disc_table_read(s, &table, why)) != DISC_OK)
        refused = r == DISC_LIMIT ? no_disc(v, why) : r == DISC_ENDS ? incomplete(v, s, why) : read_failed(v, s, r, why);
    for (uint32_t i = 0; !refused && i < table.nfiles + table.nfolders; i++) {
        const char *path = i < table.nfiles ? table.files[i].path : table.folders[i - table.nfiles];
        if (bad_name(path))
            refused = say(v, DISC_MODIFIED_FILE, path, "This disc image has a file name the launcher will not write: %s.", path);
    }

    /* the files a pin names, each found and of its pin's size */
    int named_at[64];
    int nnamed = 0;
    for (int i = 0; !refused && i < pins->nnamed; i++) {
        const disc_named *pin = &pins->named[i];
        if (!strncmp(pin->name, "sys/", 4))
            continue;
        const int at = strncmp(pin->name, "files/", 6) == 0 ? find_file(&table, pin->name + 6) : -1;
        if (at < 0)
            refused = say(v, DISC_MODIFIED_FILE, pin->name, "This disc image is not an unchanged %s: its file %s is missing.",
                          pins->name, pin->name);
        else if ((int64_t)table.files[at].length != pin->size)
            refused = modified(v, pins, pin->name);
        else if (nnamed < 64)
            named_at[nnamed++] = at;
    }

    /* the table in its one form, when it is the pinned one */
    if (!refused) {
        const int made = disc_canonical_table(&table, pins->layout[DISC_LAYOUT_FILES_AT], &canon, &canon_size, why) == DISC_OK;
        const disc_named *pin = disc_pins_named(pins, "sys/fst.bin");
        char hex[65] = "";
        if (made)
            disc_sha256_hex(canon, canon_size, hex);
        if (!made || (pin && (pin->size != (int64_t)canon_size || disc_strcasecmp(pin->sha256, hex) != 0))) {
            char what[512], a[32], b[32], c[32], d[32];
            if ((int)table.nfiles != pins->files || (int)table.nfolders != pins->folders)
                snprintf(what, sizeof what, "it holds %s files in %s folders, and the game has %s in %s: a file was added or removed",
                         disc_n0(table.nfiles, a), disc_n0(table.nfolders, b), disc_n0(pins->files, c), disc_n0(pins->folders, d));
            else
                snprintf(what, sizeof what, "one of its files has another name or another size than the game's");
            refused = say(v, DISC_MODIFIED_FILE, "sys/fst.bin",
                          "This disc image is not an unchanged %s: %s. Dump the disc again, or check the image in Dolphin "
                          "(Properties, Verify).",
                          pins->name, what);
        } else {
            named[nheld++] = (held){"sys/fst.bin", canon, (uint32_t)canon_size, NULL};
            canon = NULL;
        }
    }

    /* the named files' bytes, held against their pins */
    for (int i = 0; !refused && i < nnamed; i++) {
        const disc_file *f = &table.files[named_at[i]];
        const disc_named *pin = NULL;
        for (int k = 0; k < pins->nnamed; k++)
            if (!strncmp(pins->named[k].name, "files/", 6) && !strcmp(pins->named[k].name + 6, f->path))
                pin = &pins->named[k];
        uint8_t *bytes = (uint8_t *)malloc(f->length ? f->length : 1);
        named[nheld++] = (held){pin->name, bytes, f->length, NULL};
        if ((r = s->ops->file_read(s, f, 0, bytes, f->length, why)) != DISC_OK)
            refused = read_failed(v, s, r, why);
        else
            refused = pinned(v, pins, pin->name, bytes, f->length);
    }

    /* the words, tried on the stock files before anything else is read: the pins and the ones given, one list */
    int nall = 0;
    if (!refused) {
        all = (disc_word *)malloc(((size_t)pins->nwords + (size_t)(words ? nwords : 0) + 1) * sizeof *all);
        for (int i = 0; i < pins->nwords; i++)
            all[nall++] = pins->words[i];
        for (int i = 0; words && i < nwords; i++)
            all[nall++] = words[i];
        qsort(all, (size_t)nall, sizeof *all, word_cmp);
        int unique = 0;
        for (int i = 0; i < nall && !refused; i++) {
            if (unique && !word_cmp(&all[unique - 1], &all[i])) {
                if (all[unique - 1].original != all[i].original || all[unique - 1].written != all[i].written)
                    refused = say(v, DISC_FAILED, NULL, "The game program's patch list and the launcher's pins disagree about %s at 0x%X.",
                                  all[i].file, (unsigned)all[i].offset);
                continue;
            }
            all[unique++] = all[i];
        }
        nall = unique;
        for (int i = 0; i < nall && !refused; i++) {
            const disc_word *w = &all[i];
            held *h = held_of(named, nheld, w->file);
            if (!h) {
                refused = say(v, DISC_FAILED, NULL, "A patched word is in %s, which is not a file the launcher checks by name.", w->file);
                break;
            }
            if (!h->patched) {
                h->patched = (uint8_t *)malloc(h->size ? h->size : 1);
                memcpy(h->patched, h->bytes, h->size);
            }
            if (w->offset < 0 || (uint64_t)w->offset + 4 > h->size) {
                refused = say(v, DISC_FAILED, NULL, "The word at 0x%X (%s) is outside %s.", (unsigned)w->offset, w->what, w->file);
                break;
            }
            const uint32_t found = be32(h->patched + w->offset);
            if (found != w->original && found != w->written) {
                refused = say(v, DISC_FAILED, NULL,
                              "%s holds %08X at 0x%X (%s), neither %08X nor %08X: the game program's patch list does not fit these "
                              "game files.",
                              w->file, found, (unsigned)w->offset, w->what, w->original, w->written);
                break;
            }
            put32(h->patched + w->offset, w->written);
        }
    }

    /* every file read in the image's order and hashed as it goes by */
    int64_t files_bytes = 0, done = 0;
    if (!refused) {
        hashes = (disc_hashed *)calloc(table.nfiles ? table.nfiles : 1, sizeof *hashes);
        order_item *order = (order_item *)malloc((table.nfiles ? table.nfiles : 1) * sizeof *order);
        for (uint32_t i = 0; i < table.nfiles; i++) {
            order[i] = (order_item){i, table.files[i].offset};
            files_bytes += table.files[i].length;
        }
        qsort(order, table.nfiles, sizeof *order, by_offset);
        enum { PIECE = 1 << 20 };
        buffer = (uint8_t *)malloc(PIECE);
        for (uint32_t k = 0; k < table.nfiles && !refused; k++) {
            const disc_file *f = &table.files[order[k].index];
            if (sink && sink->progress && sink->progress(sink->user, done, files_bytes, k, table.nfiles)) {
                refused = say(v, DISC_CANCELLED, NULL, "Stopped · nothing kept");
                break;
            }
            if (sink && sink->file_begin && sink->file_begin(sink->user, f)) {
                refused = say(v, DISC_CANCELLED, NULL, "Stopped · nothing kept");
                break;
            }
            disc_sha256 h;
            disc_sha256_begin(&h);
            int64_t last = -1;
            for (uint64_t at = 0; at < f->length && !refused;) {
                const uint32_t n = f->length - at < PIECE ? (uint32_t)(f->length - at) : (uint32_t)PIECE;
                if ((r = s->ops->file_read(s, f, at, buffer, n, why)) != DISC_OK) {
                    char file[1100];
                    snprintf(file, sizeof file, "files/%s", f->path);
                    refused = r == DISC_IO ? say(v, DISC_DAMAGED_IMAGE, file, "This disc image cannot be read at %s: %s", f->path, why)
                                           : read_failed(v, s, r, why);
                    break;
                }
                disc_sha256_add(&h, buffer, n);
                if (sink && sink->file_bytes && sink->file_bytes(sink->user, f, at, buffer, n)) {
                    refused = say(v, DISC_CANCELLED, NULL, "Stopped · nothing kept");
                    break;
                }
                for (int64_t i = (int64_t)n - 1; i >= 0; i--)
                    if (buffer[i]) {
                        last = (int64_t)at + i;
                        break;
                    }
                at += n;
                done += n;
            }
            uint8_t d[32];
            disc_sha256_end(&h, d);
            if (refused)
                break;
            disc_hashed *e = &hashes[order[k].index];
            e->path = f->path;
            e->size = f->length;
            disc_hex(d, 32, e->sha256);
            if (sink && sink->file_end && sink->file_end(sink->user, f, e->sha256, last))
                refused = say(v, DISC_CANCELLED, NULL, "Stopped · nothing kept");
        }
        free(order);
    }

    /* one digest over every file, which must be the pinned one */
    if (!refused) {
        disc_content_digest(hashes, table.nfiles, out->content_sha256);
        if (disc_strcasecmp(out->content_sha256, pins->content_sha256) != 0)
            refused = say(v, DISC_MODIFIED_FILE, NULL,
                          "This disc image is not an unchanged %s: one of its game files is modified or damaged. The %d files the "
                          "launcher checks by name are intact; which of the other %d differs it cannot say. Dump the disc again, or "
                          "check the image in Dolphin (Properties, Verify).",
                          pins->name, pins->nnamed, (int)table.nfiles + DISC_SYS_COUNT - pins->nnamed);
    }

    /* the digests of the folder as the preparation writes it: the words in */
    if (!refused) {
        for (int i = 0; i < nheld; i++) {
            if (!named[i].patched || strncmp(named[i].name, "files/", 6) != 0)
                continue;
            const int at = find_file(&table, named[i].name + 6);
            disc_sha256_hex(named[i].patched, named[i].size, hashes[at].sha256);
        }
        disc_content_digest(hashes, table.nfiles, out->files_sha256);
        disc_hashed system[DISC_SYS_COUNT];
        int nsys = 0;
        int64_t total = files_bytes;
        for (int i = 0; i < nheld; i++) {
            if (strncmp(named[i].name, "sys/", 4) != 0)
                continue;
            system[nsys].path = named[i].name;
            system[nsys].size = named[i].size;
            disc_sha256_hex(named[i].patched ? named[i].patched : named[i].bytes, named[i].size, system[nsys].sha256);
            total += named[i].size;
            nsys++;
        }
        disc_folder_digest(system, (size_t)nsys, files_bytes, out->files_sha256, out->folder_sha256);
        out->files_bytes = files_bytes;
        out->total_bytes = total;
        out->files = table.nfiles;
        out->folders = table.nfolders;
        say(v, DISC_PREPARED, NULL, "Game files ready");
    }

    for (int i = 0; i < nheld; i++) {
        free(named[i].bytes);
        free(named[i].patched);
    }
    free(canon);
    free(hashes);
    free(all);
    free(buffer);
    disc_table_free(&table);
    return refused ? 1 : 0;
}
