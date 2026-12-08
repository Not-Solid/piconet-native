/* app_setup.c: the first start (app_setup.h; handbook/app.md "The first start"; app/README.md "The first start").
 *
 * The disc screen is drawn by the program itself (a picture of its own, B G R A, put into the window with GDI on
 * Windows, XPutImage on the window's own X connection on Linux) since it comes before the game boots, so before Aurora: Direction D's ground (true black), Saira (the menu's two faces, from
 * the fonts folder), pure white words, the one green accent with black words on it, leaning plates, tones not strokes,
 * eased motion (cubic-bezier(.2, .8, .2, 1): 200 ms in, 120 ms for the plate's slide). Nothing of the game's.
 * Every folder of the player's is app_paths.h's; the launcher's is only read. The game's own Disc folder
 * (APP_PATH_DISC, made when the screen opens) is looked in first and again each second while the screen is up: an
 * image put there (in Desktop Mode, say, for a Steam Deck's Gaming Mode) is offered with no dialog. Every look for the
 * disc is "the disc look" below: on a thread of its own, after the screen's first picture, bounded, its line on the
 * screen. Under gamescope (Gaming Mode) no system dialog is offered (a desktop's window may never be shown there): the
 * Disc folder and the path field. The words follow the house rule: labels and states (the folder's look a ring of dots), no helper lines;
 * the legend is the pad's button or the keyboard's key, by the last press.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_report.h"
#include "app_setup.h"
#include "app_core.h"
#include "app_disc.h"
#include "app_input.h"
#include "app_paths.h"
#include "app_version.h"
#include "disc_accept.h"
#include "menu.h"
#include "menu_emblem.h"
#include "menu_progress.h"
#include "menu_ui.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#include <shlobj.h>
#define SEP "\\"
#else
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#define SEP "/"
#endif

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "third_party/stb_truetype.h"

void app_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
const char *app_setup_script;
static int s_disc_asked;
int app_setup_disc_asked(void) { return s_disc_asked; }
uint64_t app_setup_frame;   /* the disc screen's frame while it runs (app_main.c app_frame_number), else 0 */

/* app_window.c / app_window_sdl.c */
extern int app_window_closed, app_window_width, app_window_height;
extern int app_window_typing_early;
extern void (*app_window_drop_to)(const char *utf8);
void app_window_pump(void);
int app_window_blits(void);
void app_window_blit(const void *bgra, int w, int h);
void app_window_post_drop(const char *utf8);
int app_window_mouse(float *x, float *y, int *held, int *pressed, int *released, float *wheel);
int app_window_shown(void);
/* app_dialog.cpp: the system's file dialog (0 a disc image), its answer taken once */
int app_dialog_open(int folder, const char *start);
int app_dialog_take(char *out, size_t n);
void app_dialog_pump(void);       /* (Linux before Aurora: SDL's pump while the dialog is open) */
int app_start_hidden_env(void);   /* entry_cpu.c: the start's hidden switches, latched at the process's entry */
int app_start_no_show_env(void);  /* entry_cpu.c: RECOMP_NO_SHOW at the start: the window never shown */
const char *app_start_latch_words(void);   /* entry_cpu.c: the latch in words (the start report) */
void app_window_early_end(void);  /* the window's own input given back (Linux: before SDL selects its own) */
#if !defined(_WIN32)
extern const char *app_sound_library;   /* app_main.c: aurora-present, which carries SDL3 */
#endif

/* ======================================================================================================== files */
#define PATH_MAX_ 1040
/* 0 none, 1 a file, 2 a folder, 3 a link of any kind (never followed); size and the last change when asked */
static int path_kind(const char *p, int64_t *size)
{
    if (!p || !*p)
        return 0;
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(p, GetFileExInfoStandard, &a))
        return 0;
    if (size)
        *size = (int64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    if (a.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        return 3;
    return (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
#else
    struct stat st;
    if (lstat(p, &st) != 0)
        return 0;
    if (size)
        *size = (int64_t)st.st_size;
    if (S_ISLNK(st.st_mode))
        return 3;
    return S_ISDIR(st.st_mode) ? 2 : S_ISREG(st.st_mode) ? 1 : 0;
#endif
}
static uint8_t *read_all(const char *p, size_t most, size_t *n)
{
    if (path_kind(p, NULL) != 1)
        return NULL;   /* (a link is never read through) */
    FILE *f = fopen(p, "rb");
    if (!f)
        return NULL;
    uint8_t *b = (uint8_t *)malloc(most + 1);
    size_t got = b ? fread(b, 1, most + 1, f) : 0;
    fclose(f);
    if (!b || got > most) {
        free(b);
        return NULL;
    }
    b[got] = 0;
    *n = got;
    return b;
}
/* written beside its place and named (a reader never sees half a file); never over a file that is there */
static int write_new(const char *p, const void *b, size_t n)
{
    if (path_kind(p, NULL) != 0)
        return 1;   /* (kept: one is there) */
    char tmp[PATH_MAX_ + 16];
    snprintf(tmp, sizeof tmp, "%s.copying", p);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    const int ok = fwrite(b, 1, n, f) == n;
    if (fclose(f) != 0 || !ok) {
        remove(tmp);
        return -1;
    }
    if (rename(tmp, p) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}
static void join(char *out, size_t n, const char *a, const char *b) { snprintf(out, n, "%s" SEP "%s", a, b); }
/* the names in a folder, each given to fn (is_dir 1 a folder; a file's size as the listing says it; links are left out) */
typedef void (*list_fn)(void *u, const char *dir, const char *name, int is_dir, int64_t size);
static void list_dir(const char *dir, list_fn fn, void *u)
{
#if defined(_WIN32)
    char pat[PATH_MAX_ + 4];
    snprintf(pat, sizeof pat, "%s\\*", dir);
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA(pat, &d);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..") || (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        fn(u, dir, d.cFileName, (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, (int64_t)d.nFileSizeHigh << 32 | d.nFileSizeLow);
    } while (FindNextFileA(h, &d));
    FindClose(h);
#else
    DIR *h = opendir(dir);
    if (!h)
        return;
    for (struct dirent *e; (e = readdir(h));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char full[PATH_MAX_];
        join(full, sizeof full, dir, e->d_name);
        int64_t size = 0;
        const int k = path_kind(full, &size);
        if (k == 1 || k == 2)
            fn(u, dir, e->d_name, k == 2, size);
    }
    closedir(h);
#endif
}
static int ends_with(const char *s, const char *end)
{
    const size_t a = strlen(s), b = strlen(end);
    if (b > a)
        return 0;
    for (size_t i = 0; i < b; i++)
        if ((s[a - b + i] | 0x20) != (end[i] | 0x20))
            return 0;
    return 1;
}
/* an INI's value (Dolphin.ini): [section] key = value */
static int ini_get(const char *text, const char *section, const char *key, char *out, size_t n)
{
    out[0] = 0;
    int in = 0;
    for (const char *l = text; l && *l;) {
        const char *end = strpbrk(l, "\r\n");
        const size_t len = end ? (size_t)(end - l) : strlen(l);
        char line[2048];
        snprintf(line, sizeof line, "%.*s", (int)(len < sizeof line - 1 ? len : sizeof line - 1), l);
        char *s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s == '[') {
            char *close = strchr(s, ']');
            in = close && (size_t)(close - s - 1) == strlen(section) && !strncmp(s + 1, section, strlen(section));
        } else if (in) {
            char *eq = strchr(s, '=');
            if (eq) {
                char *k = s, *ke = eq;
                while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t'))
                    ke--;
                if ((size_t)(ke - k) == strlen(key) && !strncmp(k, key, strlen(key))) {
                    char *v = eq + 1;
                    while (*v == ' ' || *v == '\t')
                        v++;
                    size_t vl = strlen(v);
                    while (vl && (v[vl - 1] == ' ' || v[vl - 1] == '\t'))
                        v[--vl] = 0;
                    snprintf(out, n, "%s", v);
                    return 1;
                }
            }
        }
        l = end ? end + 1 : NULL;
        while (l && (*l == '\r' || *l == '\n'))
            l++;
    }
    return 0;
}
/* a JSON file's top-level string member ("discPath", "replayFolder": the launcher's settings.json) */
static int json_text(const char *text, const char *key, char *out, size_t n)
{
    out[0] = 0;
    char pat[96];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(text, pat);
    if (!p)
        return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p)
        return 0;
    while (*++p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        ;
    if (*p != '"')
        return 0;
    size_t k = 0;
    for (p++; *p && *p != '"' && k + 1 < n; p++) {
        if (*p == '\\' && p[1]) {
            p++;
            out[k++] = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p;
        } else
            out[k++] = *p;
    }
    out[k] = 0;
    return k > 0;
}

/* ================================================================================================ Dolphin's places */
/* Dolphin's user folders (UICommon::SetUserDirectory's order on Windows: the Documents folder's "Dolphin Emulator" when
 * it is there, the old default; then %APPDATA%'s, the new one). Linux: $XDG_DATA_HOME/dolphin-emu,
 * ~/.local/share/dolphin-emu, the old ~/.dolphin-emu. PICONET_DOLPHIN_USER=DIR|none: a test's; a hidden or headless run
 * looks in none unless it is given (a test never finds the owner's own). */
static int dolphin_users(char out[][PATH_MAX_], int most)
{
    int n = 0;
    char p[PATH_MAX_];
    const char *e = getenv("PICONET_DOLPHIN_USER");
    if (e && *e) {
        if (strcmp(e, "none") && n < most)
            snprintf(out[n++], PATH_MAX_, "%s", e);
        return n;
    }
    if (app_start_hidden_env() || app_start_no_show_env() || (app_paths_layout() != APP_LAYOUT_INSTALLED && app_paths_layout() != APP_LAYOUT_PORTABLE) ||
        getenv("PICONET_LOCALAPPDATA"))   /* (a portable copy reads them too: read, never written) */
        return 0;
#if defined(_WIN32)
    char d[MAX_PATH];
    if (SHGetFolderPathA(NULL, CSIDL_PERSONAL, NULL, SHGFP_TYPE_CURRENT, d) == S_OK) {
        join(p, sizeof p, d, "Dolphin Emulator");
        if (path_kind(p, NULL) == 2 && n < most)
            snprintf(out[n++], PATH_MAX_, "%s", p);
    }
    if (SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, SHGFP_TYPE_CURRENT, d) == S_OK) {
        join(p, sizeof p, d, "Dolphin Emulator");
        if (path_kind(p, NULL) == 2 && n < most)
            snprintf(out[n++], PATH_MAX_, "%s", p);
    }
#else
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (x && *x) {
        snprintf(p, sizeof p, "%s/dolphin-emu", x);
        if (path_kind(p, NULL) == 2 && n < most)
            snprintf(out[n++], PATH_MAX_, "%s", p);
    }
    if (h && *h) {
        snprintf(p, sizeof p, "%s/.local/share/dolphin-emu", h);
        if (path_kind(p, NULL) == 2 && n < most)
            snprintf(out[n++], PATH_MAX_, "%s", p);
        snprintf(p, sizeof p, "%s/.dolphin-emu", h);
        if (path_kind(p, NULL) == 2 && n < most)
            snprintf(out[n++], PATH_MAX_, "%s", p);
    }
#endif
    return n;
}
/* the Dolphin.ini of a user folder (Config/Dolphin.ini; Linux keeps Config in ~/.config/dolphin-emu), malloc'd */
static char *dolphin_ini(const char *user)
{
    char p[PATH_MAX_];
    snprintf(p, sizeof p, "%s" SEP "Config" SEP "Dolphin.ini", user);
    size_t n = 0;
    char *t = (char *)read_all(p, 1 << 20, &n);
#if !defined(_WIN32)
    const char *h = getenv("HOME");
    if (!t && h && !getenv("PICONET_DOLPHIN_USER")) {
        snprintf(p, sizeof p, "%s/.config/dolphin-emu/Dolphin.ini", h);
        t = (char *)read_all(p, 1 << 20, &n);
    }
#endif
    return t;
}

/* ================================================================================================ the disc look */
/* The automatic look for the disc: ONE look, on a thread of its own, started once the disc screen has shown its first
 * picture (nothing that reads the player's drives runs before it; the owner's portable copy, 2026-11-29, showed a black
 * window for two and a half minutes while this walked Dolphin's folders on a slow drive before any picture). In order:
 * the game's Disc folder (APP_PATH_DISC and a folder inside it), the 0.6.x launcher's disc (its discPath when it still
 * reads, else its prepared game), Dolphin's game folders (Dolphin.ini [General] ISOPaths, ISOPathN, RecursiveISOPaths).
 * Every folder is listed first, and each image is judged by what its listing says before it is opened: its kind by its
 * name's end (.iso .gcm; .rvz .gcz .wia .ciso), its size (a GameCube disc is never larger than GC_DISC_BYTES: a Wii
 * image is never opened), its name (one naming F-Zero or GFZE first). Only then its id: the first 256 bytes (GFZE01 at
 * the start: a plain image, offered at once; inside a compressed one's header: offered when no plain one is found).
 * What it offers is checked as before (the player's USE THIS: the whole check). Its bounds, for the whole look:
 * LOOK_SECONDS (the screen keeps that clock too: a drive that holds one open longer does not hold the screen's words)
 * and LOOK_OPENS images opened, LOOK_NAMES names listed; the player's own file (chosen, dropped, typed) ends it. After
 * it, the Disc folder again each second until the screen ends: an image put there is offered. The screen reads the
 * look's news each frame (look_news) and the look never touches the screen. */
#define GC_DISC_BYTES 1459978240LL   /* a whole GameCube disc (the US F-Zero GX's image is exactly this) */
#define LOOK_SECONDS 15.0
#define LOOK_OPENS 2000
#define LOOK_NAMES 20000
enum { LOOK_DISC_FOLDER, LOOK_LAUNCHER, LOOK_DOLPHIN, LOOK_OVER };
enum { LOOK_BOUND_TIME = 1, LOOK_BOUND_OPENS, LOOK_BOUND_NAMES };
static double clock_s(void);

typedef struct disc_look {
    int lock;                    /* a spin lock over phase, seq, path, where */
    int refs;                    /* the screen's and the thread's: the last to let go frees it */
    int stop;                    /* the search is over (the player's own file, the screen's clock) */
    int end;                     /* the screen has ended: the thread ends */
    int bound;                   /* LOOK_BOUND_*: where the search stopped by itself */
    int phase, seq;              /* LOOK_*; each find published, counted */
    char path[PATH_MAX_], where[64];
    char disc_dir[PATH_MAX_], launcher[PATH_MAX_];   /* (copied at the start: the look reads no shared state) */
    double t0;
    int opens, names;            /* the search's */
} disc_look;
static void look_lock(disc_look *j)
{
    while (__atomic_exchange_n(&j->lock, 1, __ATOMIC_ACQUIRE))
        ;
}
static void look_unlock(disc_look *j) { __atomic_store_n(&j->lock, 0, __ATOMIC_RELEASE); }
static void look_release(disc_look *j)
{
    if (__atomic_sub_fetch(&j->refs, 1, __ATOMIC_ACQ_REL) == 0)
        free(j);
}
static int look_ended(disc_look *j) { return __atomic_load_n(&j->end, __ATOMIC_ACQUIRE); }
/* the search's own test between two reads: stopped, the screen ended, or its time up */
static int look_search_over(disc_look *j)
{
    if (__atomic_load_n(&j->stop, __ATOMIC_ACQUIRE) || look_ended(j))
        return 1;
    if (clock_s() - j->t0 >= LOOK_SECONDS) {
        __atomic_store_n(&j->bound, LOOK_BOUND_TIME, __ATOMIC_RELEASE);
        return 1;
    }
    return 0;
}
static void look_phase(disc_look *j, int phase)
{
    look_lock(j);
    j->phase = phase;
    look_unlock(j);
}
static void look_publish(disc_look *j, const char *path, const char *where)
{
    look_lock(j);
    snprintf(j->path, sizeof j->path, "%s", path);
    snprintf(j->where, sizeof j->where, "%s", where);
    j->seq++;
    look_unlock(j);
}

/* ---- a walk: the folders listed, the images that may be the disc, then opened in their order ---- */
typedef struct look_cand {
    char *path;
    int rank;    /* 0 named for the game and plain, 1 named and compressed, 2 plain, 3 compressed */
} look_cand;
typedef struct look_walk {
    disc_look *j;
    int search;                  /* the search's walk (bounded), else the Disc folder's look after it */
    int depth, folders, names;
    look_cand *c;
    int n, cap;
} look_walk;
static int look_kind(const char *name)   /* 1 a plain image's name, 2 a compressed one's, 0 neither */
{
    static const char *const plain[] = {".iso", ".gcm"}, *const packed[] = {".rvz", ".gcz", ".wia", ".ciso"};
    for (int i = 0; i < 2; i++)
        if (ends_with(name, plain[i]))
            return 1;
    for (int i = 0; i < 4; i++)
        if (ends_with(name, packed[i]))
            return 2;
    return 0;
}
static int look_named(const char *name)   /* the name says F-Zero (F-Zero GX (USA).iso, fzero.gcm) or its id */
{
    char low[PATH_MAX_];
    size_t i = 0;
    for (; name[i] && i + 1 < sizeof low; i++)
        low[i] = (char)(name[i] >= 'A' && name[i] <= 'Z' ? name[i] + 32 : name[i]);
    low[i] = 0;
    return strstr(low, "zero") || strstr(low, "gfze");
}
static void look_list(look_walk *w, const char *dir, int depth);
static void look_entry(void *u, const char *dir, const char *name, int is_dir, int64_t size)
{
    look_walk *w = (look_walk *)u;
    if (w->search && (w->j->bound || look_search_over(w->j)))
        return;
    if (!w->search && look_ended(w->j))
        return;
    if (++w->names > LOOK_NAMES) {
        if (w->search)
            __atomic_store_n(&w->j->bound, LOOK_BOUND_NAMES, __ATOMIC_RELEASE);
        return;
    }
    char full[PATH_MAX_];
    join(full, sizeof full, dir, name);
    if (is_dir) {
        if (w->depth > 0)
            look_list(w, full, w->depth - 1);
        return;
    }
    const int kind = look_kind(name);
    if (!kind || size < 0x100 || size > GC_DISC_BYTES + (kind == 2 ? (64LL << 20) : 0))
        return;   /* (not an image's name, or not a GameCube disc's size: never opened) */
    if (w->n == w->cap) {
        const int cap = w->cap ? 2 * w->cap : 64;
        look_cand *c = (look_cand *)realloc(w->c, (size_t)cap * sizeof *c);
        if (!c)
            return;
        w->c = c, w->cap = cap;
    }
    char *p = (char *)malloc(strlen(full) + 1);
    if (!p)
        return;
    strcpy(p, full);
    w->c[w->n].path = p;
    w->c[w->n].rank = (look_named(name) ? 0 : 2) + (kind == 2);
    w->n++;
}
static void look_list(look_walk *w, const char *dir, int depth)
{
    const int d = w->depth;
    w->depth = depth;
    w->folders++;
    list_dir(dir, look_entry, w);
    w->depth = d;
}
/* an image's id: 1 GFZE01 at its start (a plain image), 2 inside its first 256 bytes or a CISO's first block (another
 * kind naming the game), 0 not the game */
static int look_id(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    uint8_t b[0x100];
    const size_t got = fread(b, 1, sizeof b, f);
    int plain = got >= 6 && !memcmp(b, "GFZE01", 6), other = 0;
    for (size_t i = 0; !plain && i + 6 <= got; i++)
        other |= !memcmp(b + i, "GFZE01", 6);
    if (!plain && !other && got >= 4 && !memcmp(b, "CISO", 4) && fseek(f, 0x8000, SEEK_SET) == 0 && fread(b, 1, 6, f) == 6)
        other = !memcmp(b, "GFZE01", 6);
    fclose(f);
    return plain ? 1 : other ? 2 : 0;
}
/* the folders (each with its depth) listed, then their images opened in order (named for the game first; plain
 * before compressed): the first plain one found, else the first compressed one. 1 found (out) */
static int look_folders(disc_look *j, int search, const char *const *dirs, const int *depths, int nd, const char *where,
                        char *out, size_t n)
{
    const double t = clock_s();
    look_walk w;
    memset(&w, 0, sizeof w);
    w.j = j, w.search = search;
    for (int i = 0; i < nd; i++)
        if (dirs[i][0] && path_kind(dirs[i], NULL) == 2)
            look_list(&w, dirs[i], depths[i]);
    int found = 0, opened = 0;
    out[0] = 0;
    for (int k = 0; k < 4 * w.n && found != 1; k++) {   /* (rank by rank, each in the listing's order: no sort, no callback) */
        const int i = k % w.n;
        if (w.c[i].rank != k / w.n)
            continue;
        if (search ? (j->bound || look_search_over(j)) : look_ended(j))
            break;
        if (search && j->opens >= LOOK_OPENS) {
            __atomic_store_n(&j->bound, LOOK_BOUND_OPENS, __ATOMIC_RELEASE);
            break;
        }
        j->opens += search, opened++;
        const int id = look_id(w.c[i].path);
        if (id && (id == 1 || !found)) {
            snprintf(out, n, "%s", w.c[i].path);
            found = id;
        }
    }
    if (search) {
        j->names += w.names;
        app_say("setup: the look in %s: %d folder%s listed, %d names, %d image%s that may be the disc by name and size, %d "
                "opened for the disc's id: %s (%.0f ms)", where, w.folders, w.folders == 1 ? "" : "s", w.names, w.n,
                w.n == 1 ? "" : "s", opened, found ? out : "none", (clock_s() - t) * 1000);
    }
    for (int i = 0; i < w.n; i++)
        free(w.c[i].path);
    free(w.c);
    return found != 0;
}
/* the search (the Disc folder, the launcher's, Dolphin's): its find published; nothing when it was stopped */
static void look_search(disc_look *j)
{
    char path[PATH_MAX_], why[256];
    const char *const disc_dir[1] = {j->disc_dir};
    const int one[1] = {1};
    look_phase(j, LOOK_DISC_FOLDER);
    if (look_folders(j, 1, disc_dir, one, 1, "the Disc folder", path, sizeof path)) {
        if (!__atomic_load_n(&j->stop, __ATOMIC_ACQUIRE))
            look_publish(j, path, "the Disc folder");
        return;
    }
    if (j->launcher[0] && path_kind(j->launcher, NULL) == 2 && !look_search_over(j)) {
        look_phase(j, LOOK_LAUNCHER);
        char s[PATH_MAX_];
        join(s, sizeof s, j->launcher, "settings.json");
        size_t len = 0;
        char *t = (char *)read_all(s, 1 << 20, &len);
        const int named = t && json_text(t, "discPath", path, sizeof path);
        free(t);
        const int r = named && app_disc_probe(path, why, sizeof why) == 0 ? 1
                      : !look_search_over(j) && app_disc_probe(j->launcher, why, sizeof why) == 0 ? 2 : 0;
        app_say("setup: the look in the launcher's folder %s: %s", j->launcher,
                r == 1 ? "its discPath reads" : r == 2 ? "its prepared game reads (recomp-game/GFZE01, read in place)" : "none that reads");
        if (r == 2)
            snprintf(path, sizeof path, "%s", j->launcher);
        if (r && !__atomic_load_n(&j->stop, __ATOMIC_ACQUIRE)) {
            look_publish(j, path, "the launcher");
            return;
        }
    }
    if (look_search_over(j))
        return;
    look_phase(j, LOOK_DOLPHIN);
    char users[4][PATH_MAX_];
    const int nu = dolphin_users(users, 4);
    enum { MOST = 64 };
    char (*dirs)[PATH_MAX_] = (char (*)[PATH_MAX_])malloc((size_t)4 * MOST * PATH_MAX_);
    const char *dp[4 * MOST];
    if (!dirs)
        return;
    int depths[4 * MOST], nd = 0;
    for (int u = 0; u < nu; u++) {
        char *ini = dolphin_ini(users[u]);
        if (!ini)
            continue;
        char v[PATH_MAX_];
        const int count = ini_get(ini, "General", "ISOPaths", v, sizeof v) ? atoi(v) : 0;
        const int deep = ini_get(ini, "General", "RecursiveISOPaths", v, sizeof v) && (v[0] == 'T' || v[0] == 't' || v[0] == '1');
        for (int i = 0; i < count && i < MOST && nd < 4 * MOST; i++) {
            char key[32];
            snprintf(key, sizeof key, "ISOPath%d", i);
            if (!ini_get(ini, "General", key, v, sizeof v) || !v[0])
                continue;
            snprintf(dirs[nd], PATH_MAX_, "%s", v);
            dp[nd] = dirs[nd], depths[nd] = deep ? 4 : 0, nd++;
        }
        free(ini);
    }
    if (nd && look_folders(j, 1, dp, depths, nd, "Dolphin's folders", path, sizeof path) &&
        !__atomic_load_n(&j->stop, __ATOMIC_ACQUIRE))
        look_publish(j, path, "Dolphin");
    free(dirs);
}
static void look_nap(int ms)
{
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
#endif
}
static void look_run(disc_look *j)
{
    look_search(j);
    const int bound = __atomic_load_n(&j->bound, __ATOMIC_ACQUIRE);
    app_say("setup: the look's search ended after %.0f ms (%d names listed, %d images opened)%s", (clock_s() - j->t0) * 1000,
            j->names, j->opens, bound == LOOK_BOUND_TIME ? ": its time bound" : bound == LOOK_BOUND_OPENS ? ": its bound of images opened"
            : bound == LOOK_BOUND_NAMES ? ": its bound of names listed" : __atomic_load_n(&j->stop, __ATOMIC_ACQUIRE) ? ": stopped" : "");
    look_phase(j, LOOK_OVER);
    /* the Disc folder each second until the screen ends: an image put there is offered */
    const char *const disc_dir[1] = {j->disc_dir};
    const int one[1] = {1};
    for (double last = clock_s(); !look_ended(j); look_nap(100)) {
        if (clock_s() - last < 1.0)
            continue;
        char path[PATH_MAX_];
        if (look_folders(j, 0, disc_dir, one, 1, "the Disc folder", path, sizeof path) && !look_ended(j))
            look_publish(j, path, "the Disc folder");
        last = clock_s();
    }
    look_release(j);
}
#if defined(_WIN32)
static DWORD WINAPI look_thread(LPVOID j)
{
    look_run((disc_look *)j);
    return 0;
}
#else
static void *look_thread(void *j)
{
    look_run((disc_look *)j);
    return NULL;
}
#endif
static disc_look *look_start(void)
{
    disc_look *j = (disc_look *)calloc(1, sizeof *j);
    if (!j)
        return NULL;
    j->refs = 2, j->t0 = clock_s();
    snprintf(j->disc_dir, sizeof j->disc_dir, "%s", app_path(APP_PATH_DISC));
    snprintf(j->launcher, sizeof j->launcher, "%s", app_paths_launcher_data());
#if defined(_WIN32)
    HANDLE th = CreateThread(NULL, 256 * 1024, look_thread, j, 0, NULL);
    if (th) {
        SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
        CloseHandle(th);
        return j;
    }
#else
    pthread_t th;
    if (pthread_create(&th, NULL, look_thread, j) == 0) {
        pthread_detach(th);
        return j;
    }
#endif
    app_say("setup: the look's thread could not be made: no automatic look");
    free(j);
    return NULL;
}
/* the screen's side: the phase (LOOK_*), the bound it stopped at, and the last find when *seq is behind */
static int look_news(disc_look *j, int *seq, char *path, size_t n, char *where, size_t wn, int *bound)
{
    look_lock(j);
    const int phase = j->phase, moved = j->seq != *seq;
    if (moved) {
        *seq = j->seq;
        snprintf(path, n, "%s", j->path);
        snprintf(where, wn, "%s", j->where);
    }
    look_unlock(j);
    *bound = __atomic_load_n(&j->bound, __ATOMIC_ACQUIRE);
    return moved ? phase | 0x100 : phase;
}
static void look_stop(disc_look *j, int bound)
{
    if (bound)
        __atomic_store_n(&j->bound, bound, __ATOMIC_RELEASE);
    __atomic_store_n(&j->stop, 1, __ATOMIC_RELEASE);
}
static void look_end(disc_look *j)
{
    __atomic_store_n(&j->stop, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&j->end, 1, __ATOMIC_RELEASE);
    look_release(j);
}

/* ================================================================================================ the take-over */
/* the card's files (Dolphin's .gci: a 64-byte directory entry, then the blocks) */
#define GCI_HEAD 0x40
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static int gci_is(const uint8_t *d, size_t size, const char *prefix)
{
    char name[33];
    if (size < GCI_HEAD)
        return 0;
    memcpy(name, d + 8, 32), name[32] = 0;
    return !memcmp(d, "GFZE", 4) && !memcmp(d + 4, "8P", 2) && !strncmp(name, prefix, strlen(prefix));
}
static struct {
    char from[PATH_MAX_];        /* the launcher's data folder taken (s_take.from[0]: a take-over this start) */
    char save[PATH_MAX_], emblem[PATH_MAX_];
    uint32_t save_when, emblem_when;
    int ghosts, game_replays, card_kept, card_failed;
    int settings_copied;         /* the launcher's settings.json became ours this start (app_setup_take_settings follows) */
    int mods;                    /* the Mods library is taken (decided once, when the take-over began: launcher-taking.txt) */
    int replays;                 /* the launcher's own replays folder is taken (its settings name no folder of the player's) */
} s_take;
/* The launcher's save and emblem, only when the native program has none of its own: the record (Saves/
 * PROGRESS_FILE_NAME) and the emblem (Emblems/EMBLEM_OWN_FILE) are newer than anything of the launcher's once there
 * (a take-over begun again after an end in the middle, or by an older build's settings.json taken away, never puts
 * 0.6.5's save over 0.7's progress). Asked after app_setup_take_settings, so in the folders the settings chose */
static const char *taken_unless(const char *taken, int kind, const char *name, const char *what)
{
    char mine[PATH_MAX_];
    if (!taken[0])
        return NULL;
    if (app_path_file(kind, name, 0, mine, sizeof mine) == 0 && path_kind(mine, NULL) != 0) {
        app_say("setup: the launcher's %s %s not taken: the native %s is there (%s)", what, taken, what, mine);
        return NULL;
    }
    return taken;
}
const char *app_setup_taken_save(void) { return taken_unless(s_take.save, APP_PATH_SAVES, PROGRESS_FILE_NAME, "save"); }
const char *app_setup_taken_emblem(void) { return taken_unless(s_take.emblem, APP_PATH_EMBLEMS, EMBLEM_OWN_FILE, "emblem"); }
/* a card file of the launcher's: the newest save and emblem noted (read in place later), ghosts and the game's replays
 * copied into the Ghosts and Saves folders by their own names */
static void card_file(void *u, const char *dir, const char *name, int is_dir, int64_t size)
{
    (void)u, (void)size;
    if (is_dir || !ends_with(name, ".gci"))
        return;
    char full[PATH_MAX_], why[256];
    join(full, sizeof full, dir, name);
    size_t n = 0;
    uint8_t *b = read_all(full, 1 << 20, &n);
    if (!b)
        return;
    const uint32_t when = n >= GCI_HEAD ? be32(b + 0x28) : 0;
    uint8_t pic[EMBLEM_BYTES];
    if (gci_is(b, n, "f_zero.dat") &&
        progress_gci_check(b, n, "f_zero.dat", 0x8000, 1, 11, "save", why, sizeof why) == 0) {
        if (!s_take.save[0] || when > s_take.save_when)
            snprintf(s_take.save, sizeof s_take.save, "%s", full), s_take.save_when = when;
    } else if (gci_is(b, n, "fze") && emblem_gci_check(b, n, pic, why, sizeof why) == 0) {
        if (!s_take.emblem[0] || when > s_take.emblem_when)
            snprintf(s_take.emblem, sizeof s_take.emblem, "%s", full), s_take.emblem_when = when;
    } else if (gci_is(b, n, "fzg") || gci_is(b, n, "fzr")) {
        const int ghost = gci_is(b, n, "fzg");
        char to[PATH_MAX_];
        if (app_path_file(ghost ? APP_PATH_GHOSTS : APP_PATH_SAVES, name, 1, to, sizeof to) == 0) {
            const int r = write_new(to, b, n);
            if (r == 0)
                ghost ? s_take.ghosts++ : s_take.game_replays++;
            else
                r > 0 ? s_take.card_kept++ : s_take.card_failed++;
        }
    }
    free(b);
}

/* ---- the take-over's own marker, in APP_PATH_PROGRAM beside settings.json ----
 *   TAKING  written first, when a take-over begins: what it takes (the Mods library or not, decided then, while the
 *           native program has no list of its own); read again by a take-over begun again
 *   TAKEN   written last, once every file is in and checked (the replays and the Mods library, copied on a thread of
 *           their own after the window is up: app_setup_take_files); then TAKING goes.
 * Until TAKEN is there every start takes over again: a start ended in the middle (a big Mods library being copied and
 * the player ending the process) loses nothing, and nothing copied is copied twice (a file of the same bytes there
 * counts as copied; one half copied, NAME.copying, is made again). Our settings.json says nothing about it (until
 * native/r070-fix-a it was the marker, written first: an end during the copies left the rest untaken for good, and a
 * settings.json taken away took 0.6.5's save and emblem over 0.7's again). */
#define TAKE_TAKING "launcher-taking.txt"
#define TAKE_TAKEN "launcher-taken.txt"
static int marker_path(const char *name, char *out, size_t n) { return app_path_file(APP_PATH_PROGRAM, name, 0, out, n); }
static int marker_write(const char *name, const char *text)
{
    char p[PATH_MAX_];
    if (marker_path(name, p, sizeof p) != 0)
        return -1;
    remove(p);   /* (TAKING again: the same words) */
    return write_new(p, text, strlen(text));
}

int app_setup_take_launcher(void)
{
    const char *lf = app_paths_launcher_data();
    char mine[PATH_MAX_], theirs[PATH_MAX_], taken[PATH_MAX_], taking[PATH_MAX_];
    if (!*lf || marker_path(TAKE_TAKEN, taken, sizeof taken) != 0 || path_kind(taken, NULL) != 0 ||
        marker_path(TAKE_TAKING, taking, sizeof taking) != 0 || app_path_file(APP_PATH_PROGRAM, "settings.json", 0, mine, sizeof mine) != 0)
        return 0;   /* (not the installed layout or Velopack's portable zip, or taken over already: once) */
    join(theirs, sizeof theirs, lf, "settings.json");
    size_t len = 0;
    uint8_t *t = path_kind(lf, NULL) == 2 ? read_all(theirs, 1 << 20, &len) : NULL;
    if (!t)
        return 0;
    if (!*app_path_make(APP_PATH_PROGRAM)) {
        free(t);
        return 0;
    }
    char rf[PATH_MAX_];
    const int replay_folder = json_text((const char *)t, "replayFolder", rf, sizeof rf);
    s_take.replays = !replay_folder || app_path_inside(rf, lf);
    /* begun before (an end in the middle): its choice kept; else made now, before anything is copied */
    size_t ml = 0;
    char *said = (char *)read_all(taking, 4096, &ml);
    const int again = said != NULL;
    char list[PATH_MAX_];
    if (again)
        s_take.mods = strstr(said, "mods 1") != NULL;
    else
        s_take.mods = app_path_file(APP_PATH_MODS, "mods.json", 0, list, sizeof list) == 0 && path_kind(list, NULL) == 0;
    free(said);
    if (!again) {
        char text[PATH_MAX_ + 200];
        snprintf(text, sizeof text, "the take-over of %s, begun (launcher-taken.txt once it is all in)\nmods %d\n", lf, s_take.mods);
        if (marker_write(TAKE_TAKING, text) != 0) {
            app_say("setup: %s could not be written: the launcher's files are not taken over", taking);
            free(t);
            return 0;
        }
    }
    snprintf(s_take.from, sizeof s_take.from, "%s", lf);
    app_say("setup: a launcher player: taking over %s (read only: copied, never moved)%s", lf,
            again ? "; begun at an earlier start and not finished: again (what is in stays)" : "");
    const int w = write_new(mine, t, len);
    free(t);
    if (w == 0) {
        s_take.settings_copied = 1;
        app_say("setup: the launcher's settings.json copied (the name, the racer, the picture and sound)");
    } else if (w > 0)
        app_say("setup: the launcher's settings.json not copied: the native program's own is there (%s)", mine);
    else
        app_say("setup: the launcher's settings.json could not be copied to %s", mine);
    /* the controllers (Dolphin.ini: the ports; GCPadNew.ini: the mappings) */
    static const char *const cfg[] = {"Dolphin.ini", "GCPadNew.ini"};
    int controllers = 0;
    for (int k = 0; k < 2; k++) {
        char from[PATH_MAX_], dir[PATH_MAX_], to[PATH_MAX_];
        snprintf(from, sizeof from, "%s" SEP "recomp-user" SEP "Config" SEP "%s", lf, cfg[k]);
        if (app_path_file(APP_PATH_INPUT, "Config", 1, dir, sizeof dir) != 0 || app_paths_make_dirs(dir) != 0)
            continue;
        join(to, sizeof to, dir, cfg[k]);
        size_t m = 0;
        uint8_t *b = read_all(from, 1 << 20, &m);
        if (b && write_new(to, b, m) == 0)
            controllers++;
        free(b);
    }
    app_say("setup: the launcher's controllers: %d of Dolphin.ini, GCPadNew.ini copied", controllers);
    /* the card (recomp-user/GC/USA/Card A, Dolphin's GCI folder): the save, the emblem, ghosts, the game's replays */
    char card[PATH_MAX_];
    snprintf(card, sizeof card, "%s" SEP "recomp-user" SEP "GC" SEP "USA" SEP "Card A", lf);
    list_dir(card, card_file, NULL);
    app_say("setup: the launcher's card %s: the save %s, the emblem %s, %d ghost%s, %d of the game's replays copied%s", card,
            s_take.save[0] ? s_take.save : "(none)", s_take.emblem[0] ? s_take.emblem : "(none)", s_take.ghosts,
            s_take.ghosts == 1 ? "" : "s", s_take.game_replays, s_take.card_failed ? " (some could not be copied)" : "");
    if (!s_take.replays)
        app_say("setup: the launcher's replays stay in the player's own folder %s", rf);
    app_say("setup: the launcher's %s%s%s: copied after the window is up, on a thread of their own",
            s_take.replays ? "replays" : "", s_take.replays && s_take.mods ? " and " : "", s_take.mods ? "Mods library" : "");
    return 1;
}
void app_setup_take_settings(void)
{
    if (!s_take.from[0] || !s_take.settings_copied || !app_settings_on())
        return;   /* (the launcher's settings became ours at an earlier start: what they said is in them already) */
    app_storage st;
    app_settings_get_storage(&st);
    char why[256];
    /* a replay folder inside the launcher's (an early build wrote its own as a full path): ours instead */
    if (st.paths.kind[APP_PATH_REPLAYS][0] && app_path_inside(st.paths.kind[APP_PATH_REPLAYS], s_take.from))
        st.paths.kind[APP_PATH_REPLAYS][0] = 0;
    /* the disc: the launcher's image when it still reads (read in place from now on), else its prepared game */
    const int image = st.disc[0] && app_disc_probe(st.disc, why, sizeof why) == 0;
    if (!image) {
        if (st.disc[0])
            app_say("setup: the launcher's disc %s does not read (%s)", st.disc, why);
        if (app_disc_probe(s_take.from, why, sizeof why) == 0)
            snprintf(st.disc, sizeof st.disc, "%s", s_take.from);
        else
            st.disc[0] = 0;
    }
    app_paths_choose(&st.paths);
    app_settings_put_storage(&st);
    app_say("setup: the launcher's disc: %s", st.disc[0] ? st.disc : "none that reads (the disc screen asks)");
}

/* ---- the take-over's copies: the replays and the Mods library, on a thread of their own once the window is up ---- */
static struct {
    char from[2][PATH_MAX_], to[2][PATH_MAX_], taken[PATH_MAX_], taking[PATH_MAX_];
    const char *what[2];
    int n;
    int hold_ms;   /* APP_TEST_TAKEOVER_HOLD_MS: the thread waits this long after the first folder (a test's end in the middle) */
} s_files;
static void files_run(void)
{
    int failed = 0;
    for (int k = 0; k < s_files.n; k++) {
        if (k == 1 && s_files.hold_ms > 0) {
            app_say("setup: APP_TEST_TAKEOVER_HOLD_MS: the take-over's thread waits %d ms before the %s (a test)", s_files.hold_ms,
                    s_files.what[1]);
#if defined(_WIN32)
            Sleep((DWORD)s_files.hold_ms);
#else
            struct timespec w = {s_files.hold_ms / 1000, (long)(s_files.hold_ms % 1000) * 1000000L};
            nanosleep(&w, NULL);
#endif
        }
        if (path_kind(s_files.from[k], NULL) != 2) {
            app_say("setup: the launcher's %s: none (%s)", s_files.what[k], s_files.from[k]);
            continue;
        }
        app_move_state st;
        const char *f[1] = {s_files.from[k]}, *t[1] = {s_files.to[k]};
        const int r = app_copy_now(f, t, 1, &st);
        failed |= r != 0;
        app_say("setup: the launcher's %s: %d file%s copied, %d there already, from %s to %s%s%s", s_files.what[k], st.copied,
                st.copied == 1 ? "" : "s", st.same + st.kept, s_files.from[k], s_files.to[k], r ? ": " : "", r ? st.line : "");
    }
    if (failed) {
        app_say("setup: the take-over is not finished (a copy failed): again at the next start");
        return;
    }
    static const char text[] = "the take-over of the 0.6.x launcher's files: all in (this file says so: never again)\n";
    if (write_new(s_files.taken, text, sizeof text - 1) < 0) {
        app_say("setup: %s could not be written: the take-over again at the next start", s_files.taken);
        return;
    }
    remove(s_files.taking);
    app_say("setup: the take-over is finished: %s", s_files.taken);
}
#if defined(_WIN32)
static DWORD WINAPI files_thread(LPVOID unused)
{
    (void)unused;
    files_run();
    return 0;
}
#else
static void *files_thread(void *unused)
{
    (void)unused;
    files_run();
    return NULL;
}
#endif
void app_setup_take_files(void)
{
    if (!s_take.from[0])
        return;
    memset(&s_files, 0, sizeof s_files);
    const char *to;
    if (s_take.replays && *(to = app_path(APP_PATH_REPLAYS))) {
        join(s_files.from[s_files.n], PATH_MAX_, s_take.from, "replays");
        snprintf(s_files.to[s_files.n], PATH_MAX_, "%s", to);
        s_files.what[s_files.n++] = "replays";
    }
    if (s_take.mods && *(to = app_path(APP_PATH_MODS))) {
        join(s_files.from[s_files.n], PATH_MAX_, s_take.from, "Mods");
        snprintf(s_files.to[s_files.n], PATH_MAX_, "%s", to);
        s_files.what[s_files.n++] = "Mods library";
    }
    if (marker_path(TAKE_TAKEN, s_files.taken, sizeof s_files.taken) != 0 ||
        marker_path(TAKE_TAKING, s_files.taking, sizeof s_files.taking) != 0)
        return;
    const char *hold = getenv("APP_TEST_TAKEOVER_HOLD_MS");
    s_files.hold_ms = hold && atoi(hold) > 0 ? atoi(hold) : 0;
#if defined(_WIN32)
    HANDLE th = CreateThread(NULL, 256 * 1024, files_thread, NULL, 0, NULL);
    if (th) {
        SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
        CloseHandle(th);
        return;
    }
#else
    pthread_t th;
    if (pthread_create(&th, NULL, files_thread, NULL) == 0) {
        pthread_detach(th);
        return;
    }
#endif
    app_say("setup: the take-over's thread could not be made: again at the next start");
}

/* ================================================================================================ the picture */
typedef struct canvas {
    int w, h;
    uint32_t *px;     /* B G R A (0xAARRGGBB in memory order) */
    float *cov;
    float s;          /* pixels per 1080th */
} canvas;
static canvas C;
static void blend(uint32_t *p, uint32_t rgb, float a)
{
    if (a <= 0)
        return;
    if (a >= 1) {
        *p = 0xFF000000u | rgb;
        return;
    }
    const uint32_t d = *p;
    const float b = 1 - a;
    const uint32_t r = (uint32_t)(((rgb >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * b + 0.5f);
    const uint32_t g = (uint32_t)(((rgb >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * b + 0.5f);
    const uint32_t bl = (uint32_t)((rgb & 0xFF) * a + (d & 0xFF) * b + 0.5f);
    *p = 0xFF000000u | r << 16 | g << 8 | bl;
}
/* a convex polygon in 1080ths, its edges smooth (4 rows a pixel, each row's ends covered by their share) */
static void poly(const float (*q)[2], int n, uint32_t rgb, float alpha)
{
    if (alpha <= 0.002f || n < 3)
        return;
    float pt[64][2], y0 = 1e9f, y1 = -1e9f;
    n = n > 64 ? 64 : n;
    for (int i = 0; i < n; i++) {
        pt[i][0] = q[i][0] * C.s, pt[i][1] = q[i][1] * C.s;
        y0 = fminf(y0, pt[i][1]), y1 = fmaxf(y1, pt[i][1]);
    }
    int ya = (int)floorf(y0), yb = (int)ceilf(y1);
    ya = ya < 0 ? 0 : ya, yb = yb > C.h ? C.h : yb;
    for (int y = ya; y < yb; y++) {
        int xa = C.w, xb = 0;
        for (int sub = 0; sub < 4; sub++) {
            const float sy = (float)y + (sub + 0.5f) * 0.25f;
            float l = 1e9f, r = -1e9f;
            for (int i = 0; i < n; i++) {
                const float *a = pt[i], *b = pt[(i + 1) % n];
                if ((a[1] <= sy && b[1] > sy) || (b[1] <= sy && a[1] > sy)) {
                    const float x = a[0] + (sy - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                    l = fminf(l, x), r = fmaxf(r, x);
                }
            }
            if (r <= l)
                continue;
            l = fmaxf(l, 0), r = fminf(r, (float)C.w);
            if (r <= l)
                continue;
            const int il = (int)l, ir = (int)r;
            if (il == ir)
                C.cov[il] += (r - l) * 0.25f;
            else {
                C.cov[il] += ((float)(il + 1) - l) * 0.25f;
                for (int x = il + 1; x < ir; x++)
                    C.cov[x] += 0.25f;
                if (ir < C.w)
                    C.cov[ir] += (r - (float)ir) * 0.25f;
            }
            xa = il < xa ? il : xa, xb = ir + 1 > xb ? ir + 1 : xb;
        }
        xb = xb > C.w ? C.w : xb;
        uint32_t *row = C.px + (size_t)y * C.w;
        for (int x = xa; x < xb; x++) {
            blend(row + x, rgb, fminf(C.cov[x], 1.0f) * alpha);
            C.cov[x] = 0;
        }
    }
}
static void rect(float x0, float y0, float x1, float y1, uint32_t rgb, float a)
{
    const float q[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    poly(q, 4, rgb, a);
}
static void rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgb, float a)
{
    float q[40][2];
    int n = 0;
    const float cx[4] = {x1 - r, x1 - r, x0 + r, x0 + r}, cy[4] = {y0 + r, y1 - r, y1 - r, y0 + r};
    for (int c = 0; c < 4; c++)
        for (int k = 0; k <= 8; k++) {
            const float t = (float)((c - 1) * 0.5 * 3.14159265358979 + k * (3.14159265358979 / 16));
            q[n][0] = cx[c] + r * cosf(t), q[n][1] = cy[c] + r * sinf(t), n++;
        }
    poly(q, n, rgb, a);
}
#define LEAN 0.2125f   /* D's lean (the menu's plates and its display words) */
/* D's leaning plate: x its left at mid-height */
static void plate(float x, float y0, float w, float h, uint32_t rgb, float a)
{
    const float d = LEAN * h * 0.5f;
    const float q[4][2] = {{x + d, y0}, {x + w + d, y0}, {x + w - d, y0 + h}, {x - d, y0 + h}};
    poly(q, 4, rgb, a);
}

/* ---- words: Saira, the menu's two faces (display: Saira Condensed ExtraBold, capitals, leaning; UI: Saira Semi
 * Condensed SemiBold) ---- */
enum { F_DISPLAY, F_UI };
static stbtt_fontinfo s_font[2];
static uint8_t *s_font_data[2];
static int s_fonts_ok;
typedef struct glyph {
    int face, size, cp, sub;
    int w, h, xo, yo;
    uint8_t *bits;
    uint32_t used;
} glyph;
#define GLYPHS 768
static glyph s_glyph[GLYPHS];
static uint32_t s_glyph_clock;
static const glyph *glyph_of(int face, int size, int cp, int sub)
{
    uint32_t h = (uint32_t)(face * 7919 + size * 131 + cp * 31 + sub) % GLYPHS;
    for (int k = 0; k < 8; k++) {
        glyph *g = &s_glyph[(h + (uint32_t)k) % GLYPHS];
        if (g->bits && g->face == face && g->size == size && g->cp == cp && g->sub == sub) {
            g->used = ++s_glyph_clock;
            return g;
        }
    }
    glyph *g = &s_glyph[h];   /* the oldest of the eight */
    for (int k = 1; k < 8; k++) {
        glyph *o = &s_glyph[(h + (uint32_t)k) % GLYPHS];
        if (!o->bits || o->used < g->used)
            g = o;
    }
    free(g->bits);
    const float sc = stbtt_ScaleForMappingEmToPixels(&s_font[face], (float)size);
    g->bits = stbtt_GetCodepointBitmapSubpixel(&s_font[face], sc, sc, sub * 0.25f, 0, cp, &g->w, &g->h, &g->xo, &g->yo);
    if (!g->bits)
        g->bits = (uint8_t *)calloc(1, 1), g->w = g->h = 0;
    g->face = face, g->size = size, g->cp = cp, g->sub = sub, g->used = ++s_glyph_clock;
    return g;
}
static int utf8_next(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    int c = *p++;
    if (c >= 0xF0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80)
        c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63), p += 3;
    else if (c >= 0xE0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80)
        c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63), p += 2;
    else if (c >= 0xC0 && (p[0] & 0xC0) == 0x80)
        c = (c & 31) << 6 | (p[0] & 63), p += 1;
    *s = (const char *)p;
    return c;
}
/* the width of a text in 1080ths at em size `size` (1080ths) */
static float text_w(int face, const char *t, float size)
{
    if (!s_fonts_ok)
        return 0;
    const float sc = stbtt_ScaleForMappingEmToPixels(&s_font[face], size);
    float x = 0;
    int prev = 0;
    for (const char *p = t; *p;) {
        const int c = utf8_next(&p);
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&s_font[face], c, &adv, &lsb);
        if (prev)
            x += stbtt_GetCodepointKernAdvance(&s_font[face], prev, c) * sc;
        x += adv * sc;
        prev = c;
    }
    return x;
}
/* a text with its baseline at y (1080ths), from x (align 0 left, 1 right, 2 centre); the display face leans */
static void text(float x, float y, int face, const char *t, float size, int align, uint32_t rgb, float a)
{
    if (!s_fonts_ok || a <= 0.002f)
        return;
    if (align)
        x -= align == 1 ? text_w(face, t, size) : 0.5f * text_w(face, t, size);
    const int px = (int)lrintf(size * C.s);
    const float sc = stbtt_ScaleForMappingEmToPixels(&s_font[face], (float)px);
    const float lean = face == F_DISPLAY ? LEAN : 0;
    float pen = x * C.s;
    const float base = y * C.s;
    int prev = 0;
    for (const char *p = t; *p;) {
        const int c = utf8_next(&p);
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&s_font[face], c, &adv, &lsb);
        if (prev)
            pen += stbtt_GetCodepointKernAdvance(&s_font[face], prev, c) * sc;
        prev = c;
        const int ip = (int)floorf(pen), sub = (int)((pen - (float)ip) * 4) & 3;
        const glyph *g = glyph_of(face, px, c, sub);
        for (int r = 0; r < g->h; r++) {
            const int yy = (int)base + g->yo + r;
            if (yy < 0 || yy >= C.h)
                continue;
            const float shift = lean * (base - (float)yy);
            const int si = (int)floorf(shift);
            const float sf = shift - (float)si;
            uint32_t *row = C.px + (size_t)yy * C.w;
            const uint8_t *src = g->bits + (size_t)r * g->w;
            for (int k = -1; k < g->w; k++) {
                const float v = ((k >= 0 ? src[k] : 0) * (1 - sf) + (k + 1 < g->w ? src[k + 1] : 0) * sf) / 255.0f;
                const int xx = ip + g->xo + si + k + 1;
                if (v > 0 && xx >= 0 && xx < C.w)
                    blend(row + xx, rgb, v * a);
            }
        }
        pen += adv * sc;
    }
}
/* a text cut to `most` 1080ths, its middle left out ("C:\Users\…\F-Zero GX.iso") */
static void text_fit(const char *t, int face, float size, float most, char *out, size_t n)
{
    snprintf(out, n, "%s", t);
    if (text_w(face, out, size) <= most)
        return;
    const size_t len = strlen(t);
    for (size_t cut = 4; cut < len; cut++) {
        const size_t keep = len - cut, head = keep / 3;
        snprintf(out, n, "%.*s\xE2\x80\xA6%s", (int)head, t, t + len - (keep - head));
        if (text_w(face, out, size) <= most)
            return;
    }
}
/* word wrap: up to `most` lines of `width`; returns the lines' count */
static int wrap(const char *t, int face, float size, float width, char lines[][320], int most)
{
    int n = 0;
    const char *p = t;
    while (*p && n < most) {
        while (*p == ' ')
            p++;
        const char *best = NULL;
        for (const char *q = p;; q++) {
            if (*q == ' ' || !*q) {
                char tmp[320];
                snprintf(tmp, sizeof tmp, "%.*s", (int)(q - p), p);
                if (text_w(face, tmp, size) > width && best)
                    break;
                best = q;
                if (!*q)
                    break;
            }
        }
        snprintf(lines[n++], 320, "%.*s", (int)(best - p), p);
        p = best;
    }
    return n;
}
static int fonts_load(const char *dir)
{
    static const char *const files[2] = {"SairaCondensed-ExtraBold.ttf", "SairaSemiCondensed-SemiBold.ttf"};
    for (int i = 0; i < 2; i++) {
        char p[PATH_MAX_];
        snprintf(p, sizeof p, "%s" SEP "%s", dir ? dir : "fonts", files[i]);
        size_t n = 0;
        s_font_data[i] = read_all(p, 8 << 20, &n);
        if (!s_font_data[i] || !stbtt_InitFont(&s_font[i], s_font_data[i], stbtt_GetFontOffsetForIndex(s_font_data[i], 0))) {
            app_say("setup: no font %s: the disc screen's words are not drawn", p);
            return -1;
        }
    }
    s_fonts_ok = 1;
    return 0;
}

/* ---- a PNG of the picture (the tests' shots): stored blocks, no compression ---- */
static uint32_t crc_tab[256];
static uint32_t crc(uint32_t c, const uint8_t *b, size_t n)
{
    if (!crc_tab[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t k = i;
            for (int j = 0; j < 8; j++)
                k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1;
            crc_tab[i] = k;
        }
    c = ~c;
    for (size_t i = 0; i < n; i++)
        c = crc_tab[(c ^ b[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n)
{
    uint8_t h[8];
    put32(h, n), memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f), fwrite(data, 1, n, f);
    uint32_t c = crc(0, (const uint8_t *)type, 4);
    c = crc(c, data, n);
    put32(h, c), fwrite(h, 1, 4, f);
}
/* a PNG of W x H packed RGB pixels (3 bytes each, top row first) into F: stored blocks, no compression, so the same
 * pixels always give the same bytes (the tests' shots; app_driver.c's `shot`). 0 written, -1 not (no memory, a write
 * that failed) */
int app_png_write_rgb(FILE *f, const uint8_t *rgb, int w, int h)
{
    const size_t row = (size_t)w * 3 + 1, raw = row * (size_t)h;
    const size_t blocks = (raw + 65534) / 65535, z = 2 + raw + blocks * 5 + 4;
    uint8_t *img = (uint8_t *)malloc(raw), *zb = (uint8_t *)malloc(z);
    if (!img || !zb || w <= 0 || h <= 0) {
        free(img), free(zb);
        return -1;
    }
    for (int y = 0; y < h; y++) {
        uint8_t *o = img + row * (size_t)y;
        *o++ = 0;
        memcpy(o, rgb + (size_t)y * (size_t)w * 3, (size_t)w * 3);
    }
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw; i++)
        a = (a + img[i]) % 65521, b = (b + a) % 65521;
    size_t k = 0;
    zb[k++] = 0x78, zb[k++] = 0x01;
    for (size_t at = 0; at < raw; at += 65535) {
        const size_t len = raw - at < 65535 ? raw - at : 65535;
        zb[k++] = at + len == raw;
        zb[k++] = (uint8_t)len, zb[k++] = (uint8_t)(len >> 8), zb[k++] = (uint8_t)~len, zb[k++] = (uint8_t)(~len >> 8);
        memcpy(zb + k, img + at, len), k += len;
    }
    put32(zb + k, b << 16 | a), k += 4;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    uint8_t ih[13];
    put32(ih, (uint32_t)w), put32(ih + 4, (uint32_t)h);
    ih[8] = 8, ih[9] = 2, ih[10] = ih[11] = ih[12] = 0;
    chunk(f, "IHDR", ih, 13);
    chunk(f, "IDAT", zb, (uint32_t)k);
    chunk(f, "IEND", NULL, 0);
    free(img), free(zb);
    return ferror(f) ? -1 : 0;
}
static void shot(const char *path)
{
    uint8_t *rgb = (uint8_t *)malloc((size_t)C.w * (size_t)C.h * 3);
    FILE *f = rgb ? fopen(path, "wb") : NULL;
    if (!f) {
        free(rgb);
        app_say("setup: the shot %s cannot be written", path);
        return;
    }
    for (size_t i = 0; i < (size_t)C.w * (size_t)C.h; i++) {
        const uint32_t p = C.px[i];
        rgb[3 * i] = (uint8_t)(p >> 16), rgb[3 * i + 1] = (uint8_t)(p >> 8), rgb[3 * i + 2] = (uint8_t)p;
    }
    app_png_write_rgb(f, rgb, C.w, C.h);
    fclose(f);
    free(rgb);
    app_say("setup: shot %s (%dx%d)", path, C.w, C.h);
}

/* ================================================================================================ the screen */
/* Direction D's tones (Theme.axaml, the site's da07ae2) */
#define T_GROUND 0x000000u
#define T_SURFACE 0x171917u
#define T_RAISED 0x232623u
#define T_TEXT 0xFFFFFFu
#define T_SECOND 0xBCC2BCu
#define T_FAINT 0x9BA29Bu
#define T_ACCENT 0x3DFF6Au
#define T_DANGER 0xFF4D4Du

static float ease(float x)   /* cubic-bezier(.2, .8, .2, 1) */
{
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = 0.5f * (lo + hi);
        const float u = 1 - t, bx = 3 * u * u * t * 0.2f + 3 * u * t * t * 0.2f + t * t * t;
        if (bx < x)
            lo = t;
        else
            hi = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * 0.8f + 3 * u * t * t * 1.0f + t * t * t;
}


enum { S_IDLE, S_FOUND, S_CHECKING, S_REFUSED, S_ACCEPTED };
enum { B_USE, B_CHOOSE, B_PATH, B_COUNT };   /* the two buttons, then the path field under them */
static struct {
    int state;
    double now, state_at, opened_at;
    char found[PATH_MAX_], found_where[64];
    char path[PATH_MAX_];            /* the one being checked or refused */
    char note[400];                  /* the disc kept before no longer reads: said over the rest */
    disc_job *job;
    double share;
    char title[200], detail[1700];   /* a refusal's plain answer */
    int focus;                       /* B_* */
    float plate_from_x, plate_from_w;
    double plate_at;
    float bx[B_COUNT], bw[B_COUNT];  /* the last drawing's buttons and field (1080ths) */
    float by0, by1, fy0, fy1;
    int shown[B_COUNT];
    int folder;
    int dialog;                      /* the file dialog asked and not answered */
    mui_field field;                 /* the path typed or pasted */
    char dropped[PATH_MAX_];         /* a drop (app_window_drop_to), taken at the frame */
    int drop_ready;
    disc_look *look;                 /* the automatic look (its thread's), from the first picture to the screen's end */
    int searching;                   /* its search under way: the panel's line says where */
    int look_phase, look_seq, look_bound;
    int no_dialog;                   /* no system dialog here (gamescope's Gaming Mode: a desktop's window may never show) */
    int pad_used;                    /* the last press was a pad's (the legend's glyphs) */
} S;

/* ---- the plain answers (the checks' sentences say "the launcher": put in the program's words) ---- */
static void replace_all(char *s, size_t n, const char *from, const char *to)
{
    char out[2048];
    size_t k = 0;
    for (const char *p = s; *p && k + 1 < sizeof out;) {
        if (!strncmp(p, from, strlen(from))) {
            k += (size_t)snprintf(out + k, sizeof out - k, "%s", to);
            p += strlen(from);
        } else
            out[k++] = *p++;
    }
    out[k < sizeof out ? k : sizeof out - 1] = 0;
    snprintf(s, n, "%s", out);
}
static void answer_of(const disc_verdict *v, int kind)
{
    char d[1700];
    snprintf(d, sizeof d, "%s", v->message);
    replace_all(d, sizeof d, "The launcher", APP_NAME);
    replace_all(d, sizeof d, "the launcher", APP_NAME);
    S.detail[0] = 0;
    switch (v->outcome) {
    case DISC_UNSUPPORTED_FORMAT:
        if (kind == 3 || kind == 4 || kind == 5 || kind == 6) {   /* RVZ, WIA, GCZ, CISO */
            char up[16];
            snprintf(up, sizeof up, "%s", disc_kind_word(kind));
            for (char *c = up; *c; c++)
                *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
            snprintf(S.title, sizeof S.title, "This image is compressed (%s).", up);
            snprintf(S.detail, sizeof S.detail, "Convert it to ISO in Dolphin: right-click it, Convert File.");
            return;
        }
        snprintf(S.title, sizeof S.title, "%s can't read this kind of image.", APP_NAME);
        break;
    case DISC_IMAGE_MISSING: snprintf(S.title, sizeof S.title, "There is no file there."); break;
    case DISC_NOT_A_DISC:
        snprintf(S.title, sizeof S.title, "This is not a GameCube disc image.");
        return;
    case DISC_WRONG_GAME: snprintf(S.title, sizeof S.title, "This is not the US F-Zero GX."); break;
    case DISC_WRONG_VERSION: snprintf(S.title, sizeof S.title, "This is another version of F-Zero GX."); break;
    case DISC_MODIFIED_FILE: snprintf(S.title, sizeof S.title, "This image has been modified."); break;
    case DISC_DAMAGED_IMAGE: snprintf(S.title, sizeof S.title, "This image is damaged or incomplete."); break;
    default: snprintf(S.title, sizeof S.title, "%s can't use this image.", APP_NAME); break;
    }
    snprintf(S.detail, sizeof S.detail, "%s", d);
}

static void state_set(int st)
{
    S.state = st, S.state_at = S.now;
    if (st == S_FOUND && S.focus != B_PATH)   /* (a find while the player types keeps the field) */
        S.focus = B_USE;
    else if ((st == S_IDLE || st == S_REFUSED) && S.focus != B_PATH)
        S.focus = S.no_dialog ? (st == S_REFUSED && S.found[0] && strcmp(S.found, S.path) ? B_USE : B_PATH) : B_CHOOSE;
}
/* a path as a player gives it: spaces and the quotes of Windows' "Copy as path" around it left out */
static void path_clean(const char *in, char *out, size_t n)
{
    while (*in == ' ' || *in == '\t')
        in++;
    snprintf(out, n, "%s", in);
    size_t k = strlen(out);
    while (k && (out[k - 1] == ' ' || out[k - 1] == '\t' || out[k - 1] == '\r' || out[k - 1] == '\n'))
        out[--k] = 0;
    if (k >= 2 && ((out[0] == '"' && out[k - 1] == '"') || (out[0] == '\'' && out[k - 1] == '\''))) {
        memmove(out, out + 1, k - 2);
        out[k - 2] = 0;
    }
}
/* the automatic look's search ended by the player's own file (or the screen's clock): its line goes, its later find
 * is not offered; the Disc folder is still looked in each second */
static void search_end(const char *how)
{
    if (!S.searching)
        return;
    S.searching = 0;
    if (S.look)
        look_stop(S.look, 0);
    app_say("setup: the look's search ended: a file of the player's (%s), %.1f s after the first picture", how, S.now);
}
static void check_start(const char *given, const char *how)
{
    if (S.state == S_CHECKING || S.state == S_ACCEPTED)
        return;
    char p[PATH_MAX_];
    path_clean(given, p, sizeof p);
    if (!p[0])
        return;
    search_end(how);
    if (app_path_from_utf8(p, S.path, sizeof S.path) != 0)
        snprintf(S.path, sizeof S.path, "%s", p);
    S.note[0] = 0;
    S.job = disc_job_start(S.path);
    S.share = 0;
    state_set(S_CHECKING);
    app_say("setup: checking %s (%s)", S.path, how);
}
static void typing(int on)
{
    app_window_typing_early = on;
    mui_focus(on ? &S.field : NULL);
}
static void dialog_open(void)
{
    if (S.dialog)
        return;
    search_end("CHOOSE FILE");
    if (app_dialog_open(0, NULL) != 0) {
        app_say("setup: no file dialog here (no SDL3): drop the file or type its path");
        return;
    }
    S.dialog = 1;
    app_say("setup: the system's file dialog opened");
}
static void press(int b)
{
    if (b < 0 || b >= B_COUNT || !S.shown[b])
        return;
    if (b == B_USE && (S.state == S_FOUND || (S.state == S_REFUSED && S.found[0] && strcmp(S.found, S.path))))
        check_start(S.found, "the one found");
    else if (b == B_CHOOSE && (S.state == S_IDLE || S.state == S_FOUND || S.state == S_REFUSED))
        dialog_open();
    else if (b == B_PATH && S.state != S_CHECKING && S.state != S_ACCEPTED)
        typing(1);
}
static void on_drop(const char *utf8)
{
    snprintf(S.dropped, sizeof S.dropped, "%s", utf8);
    S.drop_ready = 1;
    app_say("setup: a file dropped on the window: %s", utf8);
}

/* The legend at the bottom right: each a pad's button (a disc with its letter) or the keyboard's key (a cap), then
 * what it does; the pad's when the last press was a pad's or in gamescope's Gaming Mode */
static float glyph_at(float xr, float base, const char *pad, const char *key, int as_pad, float a)
{
    if (as_pad) {
        const float r = 20, cx = xr - r, cy = base - 10;
        float q[24][2];
        for (int i = 0; i < 24; i++)
            q[i][0] = cx + r * cosf((float)i * 6.2831853f / 24), q[i][1] = cy + r * sinf((float)i * 6.2831853f / 24);
        poly((const float (*)[2])q, 24, T_RAISED, a);
        text(cx, base, F_UI, pad, 26, 2, T_TEXT, a);
        return 2 * r;
    }
    const float w = text_w(F_UI, key, 24) + 28;
    rrect(xr - w, base - 32, xr, base + 12, 8, T_RAISED, a);
    text(xr - w * 0.5f, base, F_UI, key, 24, 2, T_TEXT, a);
    return w;
}
static void legend(float xr, float base, float a)
{
    const int as_pad = S.pad_used || S.no_dialog;
    const int typing_now = app_window_typing_early;
    const char *verb[2] = {typing_now ? "BACK" : "QUIT", typing_now ? "CHECK" : "CHOOSE"};
    const char *pad[2] = {"B", "A"}, *key[2] = {"Esc", "Enter"};
    float x = xr;
    for (int i = 0; i < 2; i++) {
        text(x, base, F_UI, verb[i], 26, 1, T_FAINT, a);
        x -= text_w(F_UI, verb[i], 26) + 14;
        x -= glyph_at(x, base, pad[i], key[i], as_pad && !typing_now, a) + 44;
    }
}

static void draw(void)
{
    const float W = (float)C.w / C.s;
    for (size_t i = 0, n = (size_t)C.w * C.h; i < n; i++)
        C.px[i] = 0xFF000000u;
    const float in = ease((float)((S.now - S.opened_at) / 0.200)),
                leave = S.state == S_ACCEPTED ? 1 - ease((float)((S.now - S.state_at - 0.55) / 0.30)) : 1;
    const float a = in * leave, dx = (1 - in) * -24;
    const float L = 150 + dx;
    char name[64];
    snprintf(name, sizeof name, "%s NEEDS YOUR", APP_NAME);
    for (char *c = name; *c; c++)
        *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    text(L, 330, F_DISPLAY, name, 112, 0, T_TEXT, a);
    text(L, 448, F_DISPLAY, "F-ZERO GX DISC IMAGE", 112, 0, T_TEXT, a);
    text(L, 520, F_UI, "F-Zero GX (USA)  \xC2\xB7  ISO  \xC2\xB7  GCM", 34, 0, T_SECOND, a);
    /* the panel: what was found, the check under way, its answer */
    const float pa = a * ease((float)((S.now - S.state_at) / 0.150));
    float y = 580;
    const float PW = fminf(1260, W - 2 * 150);
    char line[PATH_MAX_ + 8];
    if (S.note[0] && (S.state == S_IDLE || S.state == S_FOUND)) {
        rrect(L, y, L + PW, y + 72, 10, T_SURFACE, a);
        rect(L, y + 10, L + 6, y + 62, T_DANGER, a);
        text_fit(S.note, F_UI, 28, PW - 80, line, sizeof line);
        text(L + 40, y + 46, F_UI, line, 28, 0, T_TEXT, a);
        y += 92;
    }
    if (S.state == S_FOUND) {
        /* the image found: its name, its folder, where it was found as a tag */
        rrect(L, y, L + PW, y + 140, 10, T_SURFACE, pa);
        rect(L, y + 12, L + 6, y + 128, T_ACCENT, pa);
        char tag[64], dir[PATH_MAX_];
        snprintf(tag, sizeof tag, "%s", strncmp(S.found_where, "the ", 4) ? S.found_where : S.found_where + 4);
        for (char *c = tag; *c; c++)
            *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
        const float tw = text_w(F_UI, tag, 26);
        text(L + PW - 40, y + 56, F_UI, tag, 26, 1, T_FAINT, pa);
        snprintf(dir, sizeof dir, "%s", S.found);
        char *cut = strrchr(dir, SEP[0]);
        const char *base = cut ? cut + 1 : S.found;
        if (cut)
            *cut = 0;
        text_fit(base, F_UI, 34, PW - 120 - tw, line, sizeof line);
        text(L + 40, y + 58, F_UI, line, 34, 0, T_TEXT, pa);
        text_fit(cut ? dir : "", F_UI, 28, PW - 80, line, sizeof line);
        text(L + 40, y + 104, F_UI, line, 28, 0, T_SECOND, pa);
        y += 140;
    } else if (S.state == S_IDLE) {
        /* the look's line (where it looks; that it found nothing), the game's Disc folder (looked in each second), the ring */
        static const char *const where[] = {"the Disc folder", "the launcher's folder", "Dolphin's folders"};
        char say[160];
        if (S.searching)
            snprintf(say, sizeof say, "Looking for your disc in %s...", where[S.look_phase < LOOK_OVER ? S.look_phase : LOOK_DOLPHIN]);
        else
            snprintf(say, sizeof say, "No disc found by itself: %s", S.no_dialog ? "put it in the Disc folder" : "choose your disc file");
        rrect(L, y, L + PW, y + 120, 10, T_SURFACE, pa);
        text_fit(say, F_UI, 28, PW - 200, line, sizeof line);
        text(L + 40, y + 52, F_UI, line, 28, 0, T_TEXT, pa);
        if (app_path(APP_PATH_DISC)[0]) {
            const float lw = text_w(F_UI, "DISC FOLDER", 26) + 24;
            text(L + 40, y + 96, F_UI, "DISC FOLDER", 26, 0, T_FAINT, pa);
            text_fit(app_path(APP_PATH_DISC), F_UI, 28, PW - 200 - lw, line, sizeof line);
            text(L + 40 + lw, y + 96, F_UI, line, 28, 0, T_SECOND, pa);
        }
        const float cx = L + PW - 72, cy = y + 60, r = 24;
        for (int i = 0; i < 12; i++) {
            const float an = (float)i * 6.2831853f / 12.0f;
            const float ph = fmodf((float)S.now * 1.2f - (float)i / 12.0f + 10.0f, 1.0f);
            const float dx = cx + r * sinf(an), dy = cy - r * cosf(an);
            rrect(dx - 4, dy - 4, dx + 4, dy + 4, 4, ph < 0.25f ? T_ACCENT : T_RAISED, pa);
        }
        y += 120;
    } else if (S.state == S_CHECKING || S.state == S_ACCEPTED) {
        rrect(L, y, L + PW, y + 150, 10, T_SURFACE, pa);
        if (S.state == S_CHECKING) {
            char head[96];
            snprintf(head, sizeof head, "Checking  %d%%", (int)(S.share * 100 + 0.5));
            text(L + 40, y + 58, F_UI, head, 34, 0, T_TEXT, pa);
        } else {
            rect(L, y + 12, L + 6, y + 138, T_ACCENT, pa);
            text(L + 40, y + 58, F_UI, "F-Zero GX is ready.", 34, 0, T_TEXT, pa);
        }
        text_fit(S.path, F_UI, 28, PW - 80, line, sizeof line);
        text(L + 40, y + 102, F_UI, line, 28, 0, T_SECOND, pa);
        const float share = S.state == S_ACCEPTED ? 1.0f : (float)S.share;
        rrect(L + 40, y + 122, L + PW - 40, y + 130, 4, T_RAISED, pa);
        if (share > 0.01f)
            rrect(L + 40, y + 122, L + 40 + (PW - 80) * share, y + 130, 4, T_ACCENT, pa);
        y += 150;
    } else if (S.state == S_REFUSED) {
        char lines[4][320];
        const int nl = S.detail[0] ? wrap(S.detail, F_UI, 28, PW - 80, lines, 4) : 0;
        const float h = 96 + 40 * (float)nl;
        rrect(L, y, L + PW, y + h, 10, T_SURFACE, pa);
        rect(L, y + 12, L + 6, y + h - 12, T_DANGER, pa);
        text(L + 40, y + 58, F_UI, S.title, 34, 0, T_TEXT, pa);
        for (int i = 0; i < nl; i++)
            text(L + 40, y + 102 + 40 * (float)i, F_UI, lines[i], 28, 0, T_SECOND, pa);
        y += h;
    }
    /* the buttons: words on raised plates, the chosen one on the green plate (black words), the plate sliding */
    const float by = fmaxf(y + 56, 790), bh = 84, bs = 44;
    S.by0 = by, S.by1 = by + bh;
    float x = L;
    memset(S.shown, 0, sizeof S.shown);
    const int busy = S.state == S_CHECKING || S.state == S_ACCEPTED;
    const int found_too = S.state == S_REFUSED && S.found[0] && strcmp(S.found, S.path);   /* the one found, still offered */
    const char *word[2] = {S.state == S_FOUND ? "USE THIS" : "USE THE ONE FOUND", S.state == S_FOUND ? "CHOOSE ANOTHER" : "CHOOSE FILE"};
    for (int b = 0; b < 2; b++) {
        if ((b == B_USE && S.state != S_FOUND && !found_too) || (b == B_CHOOSE && S.no_dialog) || busy)
            continue;
        S.shown[b] = 1;
        const float w = text_w(F_DISPLAY, word[b], bs) + 2 * 44;
        S.bx[b] = x, S.bw[b] = w;
        plate(x, by, w, bh, T_RAISED, a);
        x += w + 28;
    }
    /* the path field: a path typed or pasted (Enter checks it) */
    S.fy0 = by + bh + 36, S.fy1 = S.fy0 + 72;
    if (!busy) {
        S.shown[B_PATH] = 1;
        S.bx[B_PATH] = L, S.bw[B_PATH] = PW;
        const int on = S.focus == B_PATH;
        rrect(L, S.fy0, L + PW, S.fy1, 10, on ? T_RAISED : T_SURFACE, a);
        if (on)
            rect(L, S.fy0 + 10, L + 6, S.fy1 - 10, T_ACCENT, a);
        const char *t = mui_field_text(&S.field);
        const float tx = L + 32, most = PW - 64, base = S.fy0 + 47;
        if (!t[0] && !app_window_typing_early)
            text(tx, base, F_UI, "PATH", 26, 0, T_FAINT, a);
        else {
            /* the text's end shown when it is longer than the field (the caret is where one types: at the end) */
            const char *from = t;
            while (*from && text_w(F_UI, from, 28) > most)
                from++;
            text(tx, base, F_UI, from, 28, 0, T_TEXT, a);
            if (app_window_typing_early && fmod(S.now, 1.0) < 0.6) {
                char head[MUI_FIELD_BYTES];
                const int c = S.field.caret - (int)(from - t);
                snprintf(head, sizeof head, "%.*s", c > 0 ? c : 0, from);
                const float cx = tx + text_w(F_UI, head, 28);
                rect(cx, S.fy0 + 18, cx + 3, S.fy1 - 18, T_ACCENT, a);
            }
        }
    }
    if (S.shown[S.focus] && S.focus != B_PATH) {
        const float t = ease((float)((S.now - S.plate_at) / 0.120));
        const float px = S.plate_from_x + (S.bx[S.focus] - S.plate_from_x) * t, pw = S.plate_from_w + (S.bw[S.focus] - S.plate_from_w) * t;
        plate(px, by, pw, bh, T_ACCENT, a);
    }
    for (int b = 0; b < 2; b++)
        if (S.shown[b])
            text(S.bx[b] + S.bw[b] * 0.5f, by + bh * 0.5f + bs * 0.36f, F_DISPLAY, word[b], bs, 2, b == S.focus ? T_GROUND : T_TEXT, a);
    (void)x;
    legend(W - 150, 1030, a * 0.9f);
}
static void focus_to(int b)
{
    if (b == S.focus || !S.shown[b])
        return;
    if (b != B_PATH && S.focus != B_PATH) {
        const float t = ease((float)((S.now - S.plate_at) / 0.120));
        S.plate_from_x = S.plate_from_x + (S.bx[S.focus] - S.plate_from_x) * t;
        S.plate_from_w = S.plate_from_w + (S.bw[S.focus] - S.plate_from_w) * t;
    } else if (b != B_PATH)
        S.plate_from_x = S.bx[b], S.plate_from_w = S.bw[b];
    if (S.focus == B_PATH)
        typing(0);
    S.focus = b, S.plate_at = S.now;
}

/* the script (tests): FRAME drop PATH / choose PATH / type TEXT / paste TEXT / enter / keys KEYS / shot FILE */
typedef struct sline {
    unsigned at;
    char what[8];
    char arg[PATH_MAX_];
} sline;
static sline *s_lines;
static int s_nlines;
static void script_read(void)
{
    if (!app_setup_script || s_nlines)
        return;
    FILE *f = fopen(app_setup_script, "r");
    if (!f) {
        app_say("setup: the script %s cannot be read", app_setup_script);
        return;
    }
    char l[PATH_MAX_ + 64];
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        unsigned at;
        char what[8];
        int used = 0;
        if (sscanf(l, "%u %7s %n", &at, what, &used) < 2)
            continue;
        s_lines = (sline *)realloc(s_lines, (size_t)(s_nlines + 1) * sizeof *s_lines);
        sline *s = &s_lines[s_nlines++];
        s->at = at;
        snprintf(s->what, sizeof s->what, "%s", what);
        snprintf(s->arg, sizeof s->arg, "%s", l + used);
    }
    fclose(f);
    app_say("setup: the script %s: %d lines", app_setup_script, s_nlines);
}
static uint32_t keys_of(const char *k)
{
    uint32_t b = 0;
    for (; *k; k++)
        b |= *k == 'u' ? MENU_BTN_UP : *k == 'd' ? MENU_BTN_DOWN : *k == 'l' ? MENU_BTN_LEFT : *k == 'r' ? MENU_BTN_RIGHT
             : *k == 'a' ? MENU_BTN_OK : *k == 'b' ? MENU_BTN_BACK : 0;
    return b;
}
static void nap(void)
{
#if defined(_WIN32)
    Sleep(15);
#else
    struct timespec t = {0, 15000000};
    nanosleep(&t, NULL);
#endif
}
static double clock_s(void)
{
#if defined(_WIN32)
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec * 1e-9;
#endif
}
#if !defined(_WIN32)
/* Linux: SDL is aurora-present's own (linked into it): that library loaded now, as Aurora's start loads it later (the
 * same handle), so that the pads (app_input.c binds it once loaded) and the file dialog (app_dialog.cpp) work on this
 * screen. Their SDL starts on this thread (its events), which stays SDL's main thread until Aurora starts SDL's video
 * on its own (SDL_IsMainThread: the video's thread first). Nothing else of Aurora's starts here. */
static void sdl_early(void)
{
    if (!app_sound_library || !*app_sound_library)
        return;
    if (!dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL))
        app_say("setup: %s does not load (%s): no pads and no file dialog on this screen", app_sound_library, dlerror());
}
/* gamescope (the Steam Deck's Gaming Mode): a desktop's dialog window may never be shown there, so none is offered */
static int in_gamescope(void)
{
    const char *g = getenv("GAMESCOPE_WAYLAND_DISPLAY"), *d = getenv("XDG_CURRENT_DESKTOP");
    return (g && *g) || (d && strstr(d, "gamescope"));
}
#endif
#if defined(_WIN32)
/* the SDL3.dll beside the program loaded now (aurora-present.dll loads the same one later): the pads (app_input.c) and
 * the file dialog (app_dialog.cpp) on this screen, before Aurora */
static void sdl_early(void)
{
    char p[MAX_PATH + 16];
    const DWORD n = GetModuleFileNameA(NULL, p, MAX_PATH);
    char *slash = n ? strrchr(p, '\\') : NULL;
    if (!slash || GetModuleHandleA("SDL3.dll"))
        return;
    strcpy(slash + 1, "SDL3.dll");
    if (!LoadLibraryExA(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH))
        app_say("setup: no SDL3.dll beside the program: no pads and no file dialog on this screen");
}
#endif

int app_setup_disc(const char *kept, const char *font_dir, uint64_t frame_limit, char *out, size_t n)
{
    char why[600];
    memset(&S, 0, sizeof S);
    if (kept && kept[0]) {
        if (app_disc_probe(kept, why, sizeof why) == 0) {
            app_report("disc", "the settings", "settings.json discPath %s reads", kept);
            snprintf(out, n, "%s", kept);
            return 0;
        }
        app_say("setup: the disc kept in settings.json, %s, does not read: %s", kept, why);
        snprintf(S.note, sizeof S.note, path_kind(kept, NULL) == 0 ? "The disc used before is gone: %s"
                                                                    : "The disc used before can't be read: %s", kept);
    }
    const int window = app_window_blits();
    script_read();
    if ((!window || app_start_hidden_env() || app_start_no_show_env()) && !s_nlines) {   /* (a hidden window has nobody at it: never a wait there) */
        app_say("setup: no disc yet, and nobody to ask (no window, or a hidden run with no --setup-script)");
        app_report("disc", "not asked", "no disc in settings.json that reads, and nobody to ask: %s",
                   !window ? "no window" : app_start_hidden_env() ? app_start_latch_words() : "RECOMP_NO_SHOW at the start");
        return -1;
    }
    s_disc_asked = 1;
    fonts_load(font_dir);
    C.w = window ? app_window_width : 1920, C.h = window ? app_window_height : 1080;
    C.s = (float)C.h / 1080.0f;
    C.px = (uint32_t *)malloc((size_t)C.w * C.h * 4);
    C.cov = (float *)calloc((size_t)C.w + 2, sizeof(float));
    if (!C.px || !C.cov)
        return -1;
    sdl_early();
#if !defined(_WIN32)
    S.no_dialog = in_gamescope();
    if (S.no_dialog)
        app_say("setup: gamescope (Gaming Mode): no system dialog offered; the Disc folder and the path field");
#endif
    {
        const char *dd = app_path_make(APP_PATH_DISC);   /* (the game's Disc folder, there for the player to fill) */
        if (*dd)
            app_say("setup: the Disc folder: %s", dd);
    }
    mui_field_init(&S.field, MUI_FIELD_PLAIN, 1000, NULL);
    app_window_drop_to = on_drop;
    const double t0 = clock_s();
    S.now = 0, S.opened_at = 0, S.plate_at = -1;
    S.searching = 1;   /* (the look starts at the first picture: its line says so from that picture on) */
    state_set(S_IDLE);
    app_say("setup: the disc screen (%dx%d%s); the automatic look on a thread of its own from its first picture",
            C.w, C.h, window ? "" : ", no window: the script's");
    uint32_t held_was = 0, script_keys = 0;
    unsigned last_line = 0;
    for (int i = 0; i < s_nlines; i++)
        last_line = s_lines[i].at > last_line ? s_lines[i].at : last_line;
    int result = 1;
    for (unsigned frame = 0;; frame++) {
        app_setup_frame = frame + 1;
        app_window_pump();
        if (app_window_closed)
            break;
        if (frame_limit && frame >= frame_limit) {
            app_say("setup: the frame limit on the disc screen");
            result = -1;
            break;
        }
        S.now = clock_s() - t0;
        const char *shot_at = NULL;
        for (int i = 0; i < s_nlines; i++) {
            const sline *l = &s_lines[i];
            if (l->at != frame)
                continue;
            app_say("setup: script frame %u: %s %s", frame, l->what, l->arg);
            if (!strcmp(l->what, "drop"))
                app_window_post_drop(l->arg);
            else if (!strcmp(l->what, "choose"))
                check_start(l->arg, "the file dialog's answer (the script's)");
            else if (!strcmp(l->what, "type") || !strcmp(l->what, "paste")) {
                focus_to(B_PATH), typing(1);
                mui_field_insert(&S.field, l->arg);
            } else if (!strcmp(l->what, "enter"))
                mui_field_key(&S.field, MUI_KEY_ENTER, 0);   /* (the Enter key in the field) */
            else if (!strcmp(l->what, "keys"))
                script_keys = keys_of(l->arg);
            else if (!strcmp(l->what, "shot"))
                shot_at = l->arg;
        }
        uint32_t app_pad_owner_setup_frame(uint32_t *pads);   /* app_padowner.c: the setup screen's, all of the pad */
        uint32_t pads;
        const uint32_t held = script_keys | app_pad_owner_setup_frame(&pads), pr = held & ~held_was;
        held_was = held;
        if (pr)
            S.pad_used = (pr & pads & ~script_keys) != 0;   /* (a pad's press, not the keyboard's) */
        app_dialog_pump();
        /* the look's news: a disc it found is offered (while nothing is, or after a refusal of another); its search's
         * end (nothing found, a bound) and the screen's own clock over it */
        if (S.look) {
            char f[PATH_MAX_], w[64];
            int bound;
            const int news = look_news(S.look, &S.look_seq, f, sizeof f, w, sizeof w, &bound);
            S.look_phase = news & 0xFF;
            if (S.searching && S.look_phase == LOOK_OVER && !(news & 0x100)) {
                S.searching = 0, S.look_bound = bound;
                app_say("setup: the automatic look found no F-Zero GX disc in %.1f s%s", S.now,
                        bound ? ": it stopped at its bound (no disc found by itself)" : "");
            } else if (S.searching && S.now >= LOOK_SECONDS) {
                S.searching = 0, S.look_bound = LOOK_BOUND_TIME;
                look_stop(S.look, LOOK_BOUND_TIME);
                app_say("setup: the automatic look stopped at its bound of %.0f s (no disc found by itself)", LOOK_SECONDS);
            }
            if ((news & 0x100) && !(kept && !strcmp(kept, f)) &&
                (S.state == S_IDLE || (S.state == S_REFUSED && strcmp(f, S.path) && strcmp(f, S.found)))) {
                snprintf(S.found, sizeof S.found, "%s", f);
                snprintf(S.found_where, sizeof S.found_where, "%s", w);
                app_say("setup: found F-Zero GX in %s: %s (%.1f s after the first picture)", S.found_where, S.found, S.now);
                S.searching = 0;
                state_set(S_FOUND);
            }
        }
        if (S.drop_ready) {
            S.drop_ready = 0;
            if (S.state != S_CHECKING && S.state != S_ACCEPTED)
                S.state = S_IDLE;
            check_start(S.dropped, "dropped on the window");
        }
        if (S.dialog) {
            char chosen[PATH_MAX_];
            const int r = app_dialog_take(chosen, sizeof chosen);
            if (r != 0)
                S.dialog = 0;
            if (r == 1) {
                app_say("setup: chosen in the dialog: %s", chosen);
                check_start(chosen, "the file dialog");
            }
        }
        /* the path field: Enter checks the path typed, Esc leaves the field */
        const int ev = mui_field_take(&S.field);
        if (ev == MUI_SENT && app_window_typing_early) {
            char p[MUI_FIELD_BYTES];
            snprintf(p, sizeof p, "%s", mui_field_text(&S.field));
            typing(0);
            check_start(p, "typed or pasted");
        } else if (ev == MUI_CANCEL)
            typing(0);
        /* the pointer: over a button it chooses it, a click presses it; a click on the field types there */
        float mx, my, wheel;
        int mheld, mpr, mrel;
        if (window && app_window_mouse(&mx, &my, &mheld, &mpr, &mrel, &wheel)) {
            const float ux = mx / C.s, uy = my / C.s;
            for (int b = 0; b < 2; b++)
                if (S.shown[b] && uy >= S.by0 && uy <= S.by1 && ux >= S.bx[b] - 10 && ux <= S.bx[b] + S.bw[b] + 10) {
                    focus_to(b);
                    if (mrel & 1)
                        press(b);
                }
            if (S.shown[B_PATH] && (mpr & 1) && uy >= S.fy0 && uy <= S.fy1 && ux >= S.bx[B_PATH] && ux <= S.bx[B_PATH] + S.bw[B_PATH])
                focus_to(B_PATH), press(B_PATH);
        }
        if (!app_window_typing_early) {
            if (pr & MENU_BTN_LEFT)
                focus_to(S.focus == B_PATH ? B_CHOOSE : B_USE);
            if (pr & MENU_BTN_RIGHT)
                focus_to(B_CHOOSE);
            if (pr & MENU_BTN_UP)
                focus_to(S.focus == B_PATH ? (S.shown[B_CHOOSE] ? B_CHOOSE : B_USE) : B_USE);
            if (pr & MENU_BTN_DOWN)
                focus_to(B_PATH);
            if (pr & MENU_BTN_OK)
                press(S.focus);
            if ((pr & MENU_BTN_BACK) && S.state != S_CHECKING && S.state != S_ACCEPTED && app_window_shown())
                break;   /* Esc: the program closes, as from the window's close */
        }
        if (S.state == S_CHECKING && S.job) {
            disc_verdict v;
            int kind = 0;
            char content[65];
            const int st = disc_job_poll(S.job, &S.share, &v, &kind, &S.folder, content);
            if (st != DISC_JOB_RUNNING) {
                disc_job_free(S.job), S.job = NULL;
                if (st == DISC_JOB_ACCEPTED && app_disc_probe(S.path, why, sizeof why) != 0) {
                    v.outcome = DISC_FAILED, snprintf(v.message, sizeof v.message, "%s", why);
                    kind = 0;
                }
                if (st == DISC_JOB_ACCEPTED && v.outcome != DISC_FAILED) {
                    app_say("setup: the disc accepted after %.1f s: %s%s", S.now - S.state_at, S.path,
                            S.folder ? " (a game folder)" : ", read in place");
                    state_set(S_ACCEPTED);
                } else {
                    answer_of(&v, kind);
                    app_say("setup: refused (%s): %s %s", disc_outcome_name(v.outcome), S.title, S.detail);
                    state_set(S_REFUSED);
                }
            }
        }
        draw();
        app_window_blit(C.px, C.w, C.h);
        if (frame == 0) {   /* the first picture is up: only now the look reads the player's drives */
            app_say("setup: the disc screen's first picture at %.0f ms of the process", app_disc_process_ms());
            S.look = look_start();
            if (!S.look)
                S.searching = 0;
        }
        if (shot_at)
            shot(shot_at);
        if (S.state == S_ACCEPTED && S.now - S.state_at > 0.9) {
            result = 0;
            break;
        }
        if (!window && frame > last_line + 1200 && S.state != S_CHECKING && S.state != S_ACCEPTED) {
            app_say("setup: the script ended with no disc accepted");
            result = -1;
            break;
        }
        nap();
    }
    app_setup_frame = 0;
    typing(0);
    app_window_drop_to = NULL;
    if (S.look)   /* (its thread ends at its next test; a read it is in is left to finish) */
        look_end(S.look), S.look = NULL;
    /* the window black again for Aurora's start */
    for (size_t i = 0, k = (size_t)C.w * C.h; i < k; i++)
        C.px[i] = 0xFF000000u;
    app_window_blit(C.px, C.w, C.h);
    app_window_early_end();
    free(C.px), free(C.cov);
    C.px = NULL, C.cov = NULL;
    for (int i = 0; i < GLYPHS; i++)
        free(s_glyph[i].bits), s_glyph[i].bits = NULL;
    if (S.job) {   /* (closed while a check ran: the job's thread holds it until it ends; left to the process's end) */
        S.job = NULL;
    }
    if (result != 0)
        return result;
    if (app_settings_on()) {
        app_storage st;
        app_settings_get_storage(&st);
        snprintf(st.disc, sizeof st.disc, "%s", S.path);
        if (app_settings_put_storage(&st) == 0)
            app_say("setup: settings.json discPath %s", S.path);
        else
            app_say("setup: settings.json could not be written: the disc is asked again at the next start");
    }
    app_report("disc", "the disc screen", "chosen on the disc screen%s: %s", s_nlines ? " (by --setup-script)" : "", S.path);
    snprintf(out, n, "%s", S.path);
    return 0;
}
