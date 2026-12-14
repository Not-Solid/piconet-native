/* menu_emblem_store.c: the player's emblems kept (menu_emblem_store.h).
 *
 * garage-emblems.bin: "PCEMBLEM" and a version word, the entry count, then each entry: its key (ESTORE_KEY bytes, NUL
 * padded) and four slots, each 24 bytes of placement (used, part, flip, 0, tilt, turn as big-endian halfwords, x, y,
 * size as big-endian floats, 4 zero bytes) and the 8 KiB picture. Read whole at the first use, kept in host memory,
 * written whole (beside, then moved over) at every change: a few dozen machines at 33 KiB each. Every slot read is
 * checked again where it is raced (menu_emblem.c emblem_slot_check), so a damaged file costs the slot, nothing more.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "menu_emblem_store.h"
#include "menu_garage.h"
#include "menu_emblem_shelf.h"
#include "menu_online.h"
#include "menu.h"
#include "app_core.h"
#include "disc_sha256.h"

void menu_tune_exe_dir(char *out, size_t size);
extern uint16_t fn_1_1563E8(uint8_t *data, int32_t len);   /* the save's checksum (main.rel) */

#define MAGIC "PCEMBLEM"
#define VERSION 1u
#define SLOT_HEAD 24u
#define ENTRY_BYTES (ESTORE_KEY + EMBLEM_SLOTS * (SLOT_HEAD + EMBLEM_BYTES))
#define ENTRIES_MAX 4096

typedef struct {
    char key[ESTORE_KEY];
    emblem_set set;
} entry;
static struct {
    int read;
    int n, cap;
    entry *at;
} E;

void estore_key_stock(int machine, char out[ESTORE_KEY]) { snprintf(out, ESTORE_KEY, "stock %d", machine); }
void estore_key_parts(int body, int cockpit, int booster, char out[ESTORE_KEY])
{
    snprintf(out, ESTORE_KEY, "parts %d %d %d", body, cockpit, booster);
}
void estore_key(const garage_build *b, char out[ESTORE_KEY])
{
    if (b->custom)
        estore_key_parts(b->part[0], b->part[1], b->part[2], out);
    else
        estore_key_stock(b->machine, out);
}

void estore_path(char *out, size_t n)
{
    const char *t = getenv("ESTORE_FILE");
    if (t && *t) {
        snprintf(out, n, "%s", t);
        return;
    }
    const char *b = getenv("GARAGE_BUILDS");           /* beside the builds' file wherever that is */
    if (b && *b) {
        const char *slash = strrchr(b, '/'), *back = strrchr(b, '\\');
        const char *cut = slash > back ? slash : back;
        const size_t k = cut ? (size_t)(cut - b) + 1 : 0;
        snprintf(out, n, "%.*sgarage-emblems.bin", (int)k, b);
        return;
    }
    if (app_path_file(APP_PATH_MACHINES, "garage-emblems.bin", 0, out, n) == 0)   /* beside the builds (app_paths.h) */
        return;
    char dir[1024];
    menu_tune_exe_dir(dir, sizeof dir);
    snprintf(out, n, "%sgarage-emblems.bin", dir);
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
static float rdf(const uint8_t *p)
{
    const uint32_t v = rd32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
static void wrf(uint8_t *p, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    wr32(p, v);
}

static entry *grow(void)
{
    if (E.n == E.cap) {
        const int cap = E.cap ? E.cap * 2 : 64;
        entry *at = realloc(E.at, (size_t)cap * sizeof *at);
        if (!at)
            return NULL;
        E.at = at, E.cap = cap;
    }
    return &E.at[E.n++];
}

static void store_read(void)
{
    if (E.read)
        return;
    E.read = 1;
    char path[1100];
    estore_path(path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    uint8_t head[16];
    if (fread(head, 1, 16, f) != 16 || memcmp(head, MAGIC, 8) != 0 || rd32(head + 8) != VERSION) {
        fclose(f);
        fprintf(stderr, "emblem: %s is not an emblem store of this version: not read\n", path);
        return;
    }
    const uint32_t count = rd32(head + 12);
    static uint8_t buf[ENTRY_BYTES];
    for (uint32_t i = 0; i < count && i < ENTRIES_MAX; i++) {
        if (fread(buf, 1, ENTRY_BYTES, f) != ENTRY_BYTES)
            break;
        entry *e = grow();
        if (!e)
            break;
        memset(e, 0, sizeof *e);
        memcpy(e->key, buf, ESTORE_KEY - 1);
        const uint8_t *p = buf + ESTORE_KEY;
        for (int k = 0; k < EMBLEM_SLOTS; k++, p += SLOT_HEAD + EMBLEM_BYTES) {
            emblem_slot *s = &e->set.slot[k];
            s->used = p[0] != 0, s->part = p[1], s->flip = p[2] != 0;
            s->tilt = (int16_t)(p[4] << 8 | p[5]), s->turn = (int16_t)(p[6] << 8 | p[7]);
            s->x = rdf(p + 8), s->y = rdf(p + 12), s->size = rdf(p + 16);
            memcpy(s->pic, p + SLOT_HEAD, EMBLEM_BYTES);
        }
    }
    fclose(f);
    fprintf(stderr, "emblem: %d machines' emblems kept (%s)\n", E.n, path);
}

static int store_write(void)
{
    char path[1100], tmp[1110];
    estore_path(path, sizeof path);
    app_path_make(APP_PATH_MACHINES);   /* (the folder made only to write: none in a test run) */
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    uint8_t head[16];
    memcpy(head, MAGIC, 8), wr32(head + 8, VERSION), wr32(head + 12, (uint32_t)E.n);
    int ok = fwrite(head, 1, 16, f) == 16;
    static uint8_t buf[ENTRY_BYTES];
    for (int i = 0; i < E.n && ok; i++) {
        memset(buf, 0, sizeof buf);
        memcpy(buf, E.at[i].key, ESTORE_KEY);
        uint8_t *p = buf + ESTORE_KEY;
        for (int k = 0; k < EMBLEM_SLOTS; k++, p += SLOT_HEAD + EMBLEM_BYTES) {
            const emblem_slot *s = &E.at[i].set.slot[k];
            if (!s->used)
                continue;
            p[0] = 1, p[1] = s->part, p[2] = s->flip;
            p[4] = (uint8_t)((uint16_t)s->tilt >> 8), p[5] = (uint8_t)s->tilt;
            p[6] = (uint8_t)((uint16_t)s->turn >> 8), p[7] = (uint8_t)s->turn;
            wrf(p + 8, s->x), wrf(p + 12, s->y), wrf(p + 16, s->size);
            memcpy(p + SLOT_HEAD, s->pic, EMBLEM_BYTES);
        }
        ok = fwrite(buf, 1, ENTRY_BYTES, f) == ENTRY_BYTES;
    }
    ok = (fclose(f) == 0) && ok;
    if (!ok || app_file_replace(tmp, path) != 0) {   /* (never a moment with neither: app_paths.h) */
        remove(tmp);
        fprintf(stderr, "emblem: %s cannot be written: the emblems are kept until the program ends\n", path);
        return -1;
    }
    return 0;
}

static uint32_t s_changes;
uint32_t estore_changes(void) { return s_changes; }

static entry *find(const char *key)
{
    store_read();
    for (int i = 0; i < E.n; i++)
        if (!strncmp(E.at[i].key, key, ESTORE_KEY))
            return &E.at[i];
    return NULL;
}

int estore_get(const char *key, emblem_set *out)
{
    const entry *e = find(key);
    if (!e) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    *out = e->set;
    return 1;
}

int estore_put(const char *key, const emblem_set *set)
{
    entry *e = find(key);
    if (!emblem_set_used(set)) {
        if (!e)
            return 0;
        *e = E.at[--E.n];                            /* forgotten */
        s_changes++;
        return store_write();
    }
    if (!e) {
        if (E.n >= ENTRIES_MAX || !(e = grow()))
            return -1;
        memset(e->key, 0, ESTORE_KEY);
        snprintf(e->key, ESTORE_KEY, "%s", key);
    }
    e->set = *set;
    s_changes++;
    return store_write();
}

/* the set kept for a build's key; none kept, a stock machine wears the player's emblem file from before the station */
static int key_set(const char *key, int custom, emblem_set *set)
{
    if (!estore_get(key, set) && !custom && emblem_own())
        emblem_slot_default(&set->slot[0], emblem_own(), 0);
    return emblem_set_used(set);
}

int emblem_racer_set(emblem_set *set)
{
    app_core_build r;
    char key[ESTORE_KEY];
    memset(set, 0, sizeof *set);
    if (app_settings_racer_get(&r) < 0)
        return 0;
    if (r.custom)
        estore_key_parts(r.part[0], r.part[1], r.part[2], key);
    else
        estore_key_stock(r.machine, key);
    return key_set(key, r.custom, set);
}

int emblem_build_set(const garage_build *b, emblem_set *set)
{
    char key[ESTORE_KEY];
    memset(set, 0, sizeof *set);
    estore_key(b, key);
    return key_set(key, b->custom, set);
}

int emblem_race_player(int seat)
{
    static emblem_set set;
    if (!emblem_racer_set(&set))
        return 0;
    emblem_race_seat_set(seat, &set);
    emblem_race_own(seat);
    return 1;
}

/* ---- emblem files ---- */
const char *emblem_data_dir(void);                  /* menu_emblem.c: the Emblems folder emblem_own_open was given */

int estore_emblem_dir(char *out, size_t n)
{
    const char *d = emblem_data_dir();
    if (!d || !*d)
        return -1;
    snprintf(out, n, "%s", d);   /* (app_paths.h APP_PATH_EMBLEMS: the one place that names it) */
    return app_paths_make_dirs(out);
}

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v; }
void emblem_gci_make(const uint8_t pic[EMBLEM_BYTES], uint32_t now, uint8_t out[EMBLEM_GCI_BYTES])
{
    emblem_gci_make_named(pic, now, "EMBLEM", out);
}
void emblem_gci_make_named(const uint8_t pic[EMBLEM_BYTES], uint32_t now, const char *comment,
                           uint8_t out[EMBLEM_GCI_BYTES])
{
    enum { ENTRY = 0x40, SAVE = 0x6000, PAYLOAD = 0x2060 };
    memset(out, 0, EMBLEM_GCI_BYTES);
    uint8_t *e = out, *s = out + ENTRY;
    char name[33];
    snprintf(name, sizeof name, "fze%05X%05X%06X%08X.dat", 0x2000, 0x2000, now & 0xFFFFFFu, now);
    memcpy(e, "GFZE8P", 6);
    e[6] = 0xFF, e[7] = 0x02;                          /* the banner: RGB5A3 */
    memcpy(e + 8, name, strlen(name));
    wr32(e + 0x28, now - 946684800u);                  /* seconds since 2000 */
    wr32(e + 0x2C, 0x60);                              /* the banner's place */
    put16(e + 0x30, 0x0002), put16(e + 0x32, 0x0003); /* one icon, RGB5A3; its speed */
    e[0x34] = 0x04;
    put16(e + 0x38, SAVE / 0x2000);
    wr32(e + 0x3C, 4);                                 /* the comment */
    s[2] = 4, s[3] = 1;                                /* kind 4, version 1 */
    memcpy(s + 4, "F-ZERO GX", 9);
    const size_t cl = strlen(comment);
    memcpy(s + 0x24, comment, cl < 32 ? cl : 32);
    memcpy(s + PAYLOAD, pic, EMBLEM_BYTES);
    put16(s, fn_1_1563E8(s + 2, SAVE - 2));
}

int estore_emblem_path(const char *name, char *out, size_t n)
{
    char dir[1100];
    if (!name || !name[0] || strchr(name, '/') || strchr(name, '\\') || estore_emblem_dir(dir, sizeof dir) != 0)
        return -1;
    snprintf(out, n, "%s/%s.gci", dir, name);
    return 0;
}

int estore_emblem_name(const char *typed, char *out, size_t n)
{
    char t[48];
    size_t k = 0;
    for (const char *c = typed; *c && k < 40 && k + 1 < sizeof t; c++)
        t[k++] = (unsigned char)*c < 0x20 || strchr("/\\:*?\"<>|", *c) ? '-' : *c;
    t[k] = 0;
    char *a = t;
    while (*a == ' ' || *a == '.')
        a++;                              /* (Windows drops trailing dots and spaces; leading ones look odd) */
    size_t e = strlen(a);
    while (e > 0 && (a[e - 1] == ' ' || a[e - 1] == '.'))
        a[--e] = 0;
    if (!*a)
        return -1;
    snprintf(out, n, "%s", a);
    return 0;
}

static int file_there(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}
static int write_named(const uint8_t pic[EMBLEM_BYTES], const char *path, const char *name)
{
    static uint8_t file[EMBLEM_GCI_BYTES];
    emblem_gci_make_named(pic, (uint32_t)time(NULL), name, file);
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    const int ok = fwrite(file, 1, sizeof file, f) == sizeof file;
    return (fclose(f) == 0 && ok) ? 0 : -1;
}

int estore_emblem_rename(const char *name, const char *to)
{
    char from[1300], dest[1300], why[200];
    static uint8_t pic[EMBLEM_BYTES];
    if (estore_emblem_path(name, from, sizeof from) != 0 || estore_emblem_path(to, dest, sizeof dest) != 0)
        return -1;
    if (strcmp(name, to) == 0)
        return 0;
    if (file_there(dest))
        return -2;
    if (emblem_gci_read(from, pic, why, sizeof why) != 0 || write_named(pic, dest, to) != 0)
        return -1;
    remove(from);
    return 0;
}

int estore_emblem_copy(const char *name, char *made, size_t n)
{
    char from[1300], dest[1300], why[200], to[64];
    static uint8_t pic[EMBLEM_BYTES];
    if (estore_emblem_path(name, from, sizeof from) != 0 || emblem_gci_read(from, pic, why, sizeof why) != 0)
        return -1;
    for (int k = 1; k < 100; k++) {
        if (k == 1)
            snprintf(to, sizeof to, "%.40s copy", name);
        else
            snprintf(to, sizeof to, "%.40s copy %d", name, k);
        if (estore_emblem_path(to, dest, sizeof dest) != 0)
            return -1;
        if (file_there(dest))
            continue;
        if (write_named(pic, dest, to) != 0)
            return -1;
        snprintf(made, n, "%s", to);
        return 0;
    }
    return -1;
}

int estore_emblem_save_as(const uint8_t pic[EMBLEM_BYTES], const char *name, char *made, size_t n)
{
    char dest[1300], to[64];
    for (int k = 1; k < 100; k++) {
        if (k == 1)
            snprintf(to, sizeof to, "%.40s", name);
        else
            snprintf(to, sizeof to, "%.40s %d", name, k);
        if (estore_emblem_path(to, dest, sizeof dest) != 0)
            return -1;
        if (file_there(dest))
            continue;
        if (write_named(pic, dest, to) != 0)
            return -1;
        snprintf(made, n, "%s", to);
        return 0;
    }
    return -1;
}

int estore_emblem_delete(const char *name)
{
    char path[1300];
    return estore_emblem_path(name, path, sizeof path) == 0 && remove(path) == 0 ? 0 : -1;
}

int estore_emblem_save_over(const uint8_t pic[EMBLEM_BYTES], const char *name)
{
    char dir[1100], path[1300];
    if (!name || !name[0] || strchr(name, '/') || strchr(name, '\\') || estore_emblem_dir(dir, sizeof dir) != 0)
        return -1;
    snprintf(path, sizeof path, "%s/%s.gci", dir, name);
    static uint8_t file[EMBLEM_GCI_BYTES];
    emblem_gci_make(pic, (uint32_t)time(NULL), file);
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    const int ok = fwrite(file, 1, sizeof file, f) == sizeof file;
    return (fclose(f) == 0 && ok) ? 0 : -1;
}
int estore_emblem_save(const uint8_t pic[EMBLEM_BYTES], char *path, size_t n)
{
    char dir[1100];
    if (estore_emblem_dir(dir, sizeof dir) != 0)
        return -1;
    const time_t t = time(NULL);
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    for (int k = 0; k < 100; k++) {
        if (k == 0)
            snprintf(path, n, "%s/emblem-%04d%02d%02d-%02d%02d%02d.gci", dir, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                     tm.tm_hour, tm.tm_min, tm.tm_sec);
        else
            snprintf(path, n, "%s/emblem-%04d%02d%02d-%02d%02d%02d-%d.gci", dir, tm.tm_year + 1900, tm.tm_mon + 1,
                     tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, k);
        FILE *f = fopen(path, "rb");
        if (f) {
            fclose(f);
            continue;
        }
        static uint8_t file[EMBLEM_GCI_BYTES];
        emblem_gci_make(pic, (uint32_t)t, file);
        f = fopen(path, "wb");
        if (!f)
            return -1;
        const int ok = fwrite(file, 1, sizeof file, f) == sizeof file;
        return (fclose(f) == 0 && ok) ? 0 : -1;
    }
    return -1;
}

/* ---- the avatar (menu_emblem_store.h) ---- */
static char s_avatar_kept[68];   /* the setting without settings.json (a tool, a test without --data): this run's only */
const char *emblem_avatar_setting(void)
{
    static app_settings st;
    if (!app_settings_on())
        return s_avatar_kept;
    app_settings_get(&st);
    return st.avatar;
}
/* Machine emblem's picture: the raced build's first placed emblem (emblem_racer_set), NULL none. Why none, for the log */
static const uint8_t *machine_emblem(const char **why)
{
    static emblem_set set;
    if (!emblem_racer_set(&set)) {
        static char w[96];
        app_core_build r;
        const int got = app_settings_racer_get(&r);
        snprintf(w, sizeof w, "the raced build wears no emblem (racer %d: machine %d, custom %d)", got, r.machine, r.custom);
        *why = w;
        return NULL;
    }
    for (int k = 0; k < EMBLEM_SLOTS; k++)
        if (set.slot[k].used)
            return set.slot[k].pic;
    *why = "the raced build wears no emblem";
    return NULL;
}
static const char *s_avatar_why = "";   /* (the log's reason for none) */
int emblem_avatar(char hex[65], uint8_t pic[EMBLEM_BYTES], char *name, size_t n)
{
    const char *v = emblem_avatar_setting();
    hex[0] = 0;
    s_avatar_why = "";
    if (name && n)
        name[0] = 0;
    if (!strcmp(v, "none")) {
        s_avatar_why = "the setting is None";
        return EMBLEM_AVATAR_NONE;
    }
    int shelf, i;
    if (v[0] && eshelf_find_name(v, &shelf, &i) == 0) {
        memcpy(pic, eshelf_pic(shelf, i), EMBLEM_BYTES);
        snprintf(hex, 65, "%s", v);
        if (name && n)
            eshelf_name(shelf, i, name, n);
        return EMBLEM_AVATAR_PICTURE;
    }
    /* Machine emblem (or a picture no longer on the shelves): the raced build's first emblem, whether or not the
     * picture is on a shelf. Its name is the SHA-256 of its own 8192 bytes (as an emblem slot names one), worked out
     * once for its bytes; the shelf's name is only for the log and the Options row's words */
    static uint8_t named[EMBLEM_BYTES];
    static char named_hex[65];
    const uint8_t *m = machine_emblem(&s_avatar_why);
    if (!m)
        return EMBLEM_AVATAR_MACHINE;
    memcpy(pic, m, EMBLEM_BYTES);
    if (!named_hex[0] || memcmp(named, pic, EMBLEM_BYTES)) {
        memcpy(named, pic, EMBLEM_BYTES);
        if (disc_sha256_hex(pic, EMBLEM_BYTES, named_hex) != 0 || strlen(named_hex) != 64)
            named_hex[0] = 0, s_avatar_why = "its picture's name could not be worked out";
    }
    snprintf(hex, 65, "%s", named_hex);
    if (name && n && eshelf_find(pic, &shelf, &i) == 0)
        eshelf_name(shelf, i, name, n);
    return EMBLEM_AVATAR_MACHINE;
}
void emblem_avatar_choose(const char *value)
{
    if (!app_settings_on())
        snprintf(s_avatar_kept, sizeof s_avatar_kept, "%s", value ? value : "");
    else if (menu_option_text)
        menu_option_text(MENU_OPT_AVATAR, value ? value : "");
}
void emblem_avatar_frame(void)
{
    /* the test hook (PICONET_TEST_AVATAR, net_lobby.cpp): its made-up avatar stands; the setting is not told */
    static int hook = -1;
    if (hook < 0) {
        hook = getenv("PICONET_TEST_AVATAR") != NULL;
        if (hook)
            fprintf(stderr, "emblem: avatar: PICONET_TEST_AVATAR is set: the test's avatar stands, the setting is not told\n");
    }
    if (hook)
        return;
    /* told at the first frame and again at each change: the setting, the raced build, its emblems (estore_changes),
     * the shelves read later (MY EMBLEMS: its name for the log). The avatar is worked out every frame (its name only
     * when its bytes change), so a first frame before the kept emblems are read is told again once they are */
    static int told;
    static char told_hex[65], told_name[64];
    static uint8_t pic[EMBLEM_BYTES];
    static unsigned tick;
    char hex[65], name[64];
    emblem_avatar(hex, pic, NULL, 0);                  /* (no shelf look-up each frame: its name only below) */
    if (told && !strcmp(hex, told_hex)) {
        int shelf, i;                                  /* the same picture: its shelf's name found since (MY EMBLEMS
                                                        * read after the first frame), looked for once a second */
        if (hex[0] && !told_name[0] && ++tick % 60 == 0 && eshelf_find(pic, &shelf, &i) == 0) {
            eshelf_name(shelf, i, told_name, sizeof told_name);
            fprintf(stderr, "emblem: avatar: %s is %s on the shelves\n", hex, told_name);
        }
        return;
    }
    const int kind = emblem_avatar(hex, pic, name, sizeof name);   /* (again with its shelf's name, for the log) */
    told = 1;
    snprintf(told_hex, sizeof told_hex, "%s", hex);
    snprintf(told_name, sizeof told_name, "%s", name);
    menu_online_avatar_set(hex[0] ? hex : NULL, hex[0] ? pic : NULL);   /* (the bytes copied by the link) */
    static const char *const kinds[] = {"Machine emblem", "None", "a picture"};
    fprintf(stderr, "emblem: avatar told to the link: %s (%s%s%s%s%s)\n", hex[0] ? hex : "none", kinds[kind],
            name[0] ? ": " : "", name, !hex[0] && s_avatar_why[0] ? ": " : "", !hex[0] ? s_avatar_why : "");
}
