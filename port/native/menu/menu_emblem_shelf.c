/* menu_emblem_shelf.c: the station's three shelves (menu_emblem_shelf.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif
#include "menu.h"
#include "menu_internal.h"
#include "menu_emblem.h"
#include "menu_emblem_shelf.h"
#include "menu_tree.h"
#include "menu_emblem_store.h"
#include "menu_progress.h"
#include "menu_garage.h"
#include "menu_2d.h"
#include "menu_tune.h"
#include "disc_sha256.h"

#define MINE_MAX 512
#define DISC_MAX 64
#define PILOT_THIRD_LAST_MACHINE 21                /* fn_3_F984: the third-last pilot emblem opens with machine 0x15 */
#define LAST2_MACHINE 33                   /* the last two with machine 0x21 */

typedef struct {
    uint8_t pic[EMBLEM_BYTES];
    char name[64];
    long long when;                        /* MINE: the file's time (newest first) */
    menu_gx_image im;
    unsigned used;                         /* the shelves' clock when last drawn */
    unsigned drawing;                      /* menu_gx_drawing's then */
    unsigned failed;                       /* im 0: menu_gx_image_frees when its image failed */
    char hex[65];                          /* its name (eshelf_pic_name), "" not worked out yet */
} shelf_pic;
static struct {
    int disc_read, mine_read;
    shelf_pic *at[ESHELVES];
    int n[ESHELVES];
} H;

static shelf_pic *slot_of(int shelf, int cap)
{
    if (!H.at[shelf])
        H.at[shelf] = calloc((size_t)cap, sizeof(shelf_pic));
    return H.at[shelf];
}

static void disc_read(void)
{
    if (H.disc_read || !menu_game_file)
        return;
    H.disc_read = 1;
    static const char *const file[2] = {"/emblem/sample.bin", "/emblem/chara.bin"};
    for (int k = 0; k < 2; k++) {
        const int shelf = k ? ESHELF_PILOTS : ESHELF_SAMPLES;
        uint32_t size = 0;
        uint8_t *b = menu_game_file(file[k], &size);
        shelf_pic *at = slot_of(shelf, DISC_MAX);
        const int n = b && at ? (int)(size / EMBLEM_BYTES) : 0;
        for (int i = 0; i < n && i < DISC_MAX; i++) {
            memcpy(at[i].pic, b + (size_t)i * EMBLEM_BYTES, EMBLEM_BYTES);
            if (shelf == ESHELF_PILOTS && i < 41) {
                char who[48];
                garage_pilot_name(i, who, sizeof who);
                snprintf(at[i].name, sizeof at[i].name, "%s", who);
            } else
                snprintf(at[i].name, sizeof at[i].name, "%s %d", shelf == ESHELF_PILOTS ? "Pilot" : "Sample", i + 1);
            H.n[shelf]++;
        }
        free(b);
        if (!n)
            fprintf(stderr, "emblem: the disc's %s is not there: that shelf is empty\n", file[k]);
    }
}

static int newest_first(const shelf_pic *a, const shelf_pic *b)   /* 1: a goes after b */
{
    return a->when != b->when ? a->when < b->when : strcmp(a->name, b->name) > 0;
}

/* newest first by insertion, through an order of indexes (a picture is 8 KiB). No qsort: the Windows build's comparator
 * would keep the program's convention where the C library's qsort calls it in Windows' (tools/winabi.py) */
static void sort_newest(shelf_pic *at, int n)
{
    static int order[MINE_MAX];
    for (int i = 0; i < n; i++) {
        int k = i;
        while (k > 0 && newest_first(&at[order[k - 1]], &at[i]))
            order[k] = order[k - 1], k--;
        order[k] = i;
    }
    shelf_pic *t = malloc(sizeof *t * (size_t)n);
    if (!t)
        return;
    for (int i = 0; i < n; i++)
        t[i] = at[order[i]];
    memcpy(at, t, sizeof *t * (size_t)n);
    free(t);
}

static void mine_add(const char *dir, const char *name, long long when)
{
    const size_t k = strlen(name);
    if (k < 5 || (strcmp(name + k - 4, ".gci") && strcmp(name + k - 4, ".GCI")))
        return;
    shelf_pic *at = slot_of(ESHELF_MINE, MINE_MAX);
    if (!at || H.n[ESHELF_MINE] >= MINE_MAX)
        return;
    shelf_pic *p = &at[H.n[ESHELF_MINE]];
    char path[1400], why[200];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (emblem_gci_read(path, p->pic, why, sizeof why) != 0)
        return;                            /* (another kind of file, or damaged: not an emblem) */
    if (p->im)
        menu_gx_image_free(p->im), p->im = 0;
    p->failed = 0, p->hex[0] = 0;
    snprintf(p->name, sizeof p->name, "%.*s", (int)(k - 4 < 60 ? k - 4 : 60), name);
    p->when = when;
    H.n[ESHELF_MINE]++;
}

void eshelf_refresh(void)
{
    char dir[1100];
    shelf_pic *at = slot_of(ESHELF_MINE, MINE_MAX);
    for (int i = 0; at && i < H.n[ESHELF_MINE]; i++)
        if (at[i].im)
            menu_gx_image_free(at[i].im), at[i].im = 0;
    H.n[ESHELF_MINE] = 0;
    H.mine_read = 1;
    if (estore_emblem_dir(dir, sizeof dir) != 0)
        return;
#ifdef _WIN32
    char pattern[1110];
    snprintf(pattern, sizeof pattern, "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                mine_add(dir, fd.cFileName,
                         (long long)((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime));
        while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#else
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            char path[1400];
            struct stat st;
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
                mine_add(dir, e->d_name, (long long)st.st_mtime);
        }
        closedir(d);
    }
#endif
    if (at && H.n[ESHELF_MINE] > 1)
        sort_newest(at, H.n[ESHELF_MINE] < MINE_MAX ? H.n[ESHELF_MINE] : MINE_MAX);
}

int eshelf_count(int shelf)
{
    disc_read();
    return shelf >= 0 && shelf < ESHELVES ? H.n[shelf] : 0;
}

static shelf_pic *pic_at(int shelf, int i)
{
    return i >= 0 && i < eshelf_count(shelf) ? &H.at[shelf][i] : NULL;
}

const uint8_t *eshelf_pic(int shelf, int i)
{
    const shelf_pic *p = pic_at(shelf, i);
    return p ? p->pic : NULL;
}

int eshelf_locked(int shelf, int i)
{
    if (shelf != ESHELF_PILOTS || !pic_at(shelf, i))
        return 0;
    const int n = H.n[ESHELF_PILOTS];
    const int machine = i == n - 3 ? PILOT_THIRD_LAST_MACHINE : i >= n - 2 ? LAST2_MACHINE : i;
    return progress_machine_locked(machine);
}

const char *eshelf_name(int shelf, int i, char *out, size_t n)
{
    const shelf_pic *p = pic_at(shelf, i);
    snprintf(out, n, "%s", p ? p->name : "");
    return out;
}

/* The shelves' images: made when first drawn and kept, the image service's EMBLEMS cache (SHELF_KEPT slots with the
 * slots' and the lobby's few; a full pool asks it for its least recently drawn one back). A failure is remembered until
 * a slot has come back since (menu_gx.h). */
#define SHELF_KEPT 160
static unsigned s_shelf_clock;
static int shelf_evict(void)
{
    shelf_pic *old = NULL;
    for (int s = 0; s < ESHELVES; s++)
        for (int i = 0; H.at[s] && i < H.n[s]; i++)
            if (H.at[s][i].im && (!old || H.at[s][i].used < old->used))
                old = &H.at[s][i];
    if (!old || old->drawing == menu_gx_drawing())
        return 0;                          /* (never one drawn in this drawing: menu_gx.h) */
    menu_gx_image_free(old->im), old->im = 0;
    return 1;
}
menu_gx_image eshelf_image(int shelf, int i)
{
    shelf_pic *p = pic_at(shelf, i);
    if (!p)
        return 0;
    p->used = ++s_shelf_clock, p->drawing = menu_gx_drawing();
    if (!p->im && p->failed != menu_gx_image_frees()) {
        static int asked;
        if (!asked)
            asked = 1, menu_gx_image_budget(MENU_GX_OWN_EMBLEMS, SHELF_KEPT + 32, shelf_evict);
        const int was = menu_gx_image_owner(MENU_GX_OWN_EMBLEMS);
        p->im = menu_gx_image_copy(p->pic, EMBLEM_BYTES, 64, 64, 5, 0);
        menu_gx_image_owner(was);
        p->failed = p->im ? 0 : menu_gx_image_frees();
    }
    return p->im;
}

/* the slots' pictures: a few kept by their bytes (a slot changes rarely; the oldest given back) */
#define KEPT 16
static struct {
    uint32_t sum[KEPT];
    menu_gx_image im[KEPT];
    uint32_t age[KEPT], clock;
} K;
static uint32_t fnv(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}
menu_gx_image eshelf_image_of(const uint8_t pic[EMBLEM_BYTES])
{
    const uint32_t s = fnv(pic, EMBLEM_BYTES);
    int old = 0;
    for (int i = 0; i < KEPT; i++) {
        if (K.im[i] && K.sum[i] == s) {
            K.age[i] = ++K.clock;
            return K.im[i];
        }
        if (!K.im[i] || K.age[i] < K.age[old])
            old = i;
    }
    if (K.im[old])
        menu_gx_image_free(K.im[old]);
    const int was = menu_gx_image_owner(MENU_GX_OWN_EMBLEMS);
    K.im[old] = menu_gx_image_copy(pic, EMBLEM_BYTES, 64, 64, 5, 0);
    menu_gx_image_owner(was);
    K.sum[old] = s, K.age[old] = ++K.clock;
    return K.im[old];
}

int eshelf_find(const uint8_t pic[EMBLEM_BYTES], int *shelf, int *i)
{
    for (int s = 0; s < ESHELVES; s++)
        for (int k = 0; k < eshelf_count(s); k++)
            if (!memcmp(H.at[s][k].pic, pic, EMBLEM_BYTES)) {
                *shelf = s, *i = k;
                return 0;
            }
    return -1;
}

/* ---- the pictures' names ---- */
int eshelf_pic_name(const uint8_t pic[EMBLEM_BYTES], char hex[65])
{
    hex[0] = 0;
    return disc_sha256_hex(pic, EMBLEM_BYTES, hex) == 0 && strlen(hex) == 64 ? 0 : -1;
}
int eshelf_find_name(const char *hex, int *shelf, int *i)
{
    if (!hex || strlen(hex) != 64)
        return -1;
    if (!H.mine_read)
        eshelf_refresh();
    for (int s = 0; s < ESHELVES; s++)
        for (int k = 0; k < eshelf_count(s); k++) {
            shelf_pic *p = &H.at[s][k];
            if (!p->hex[0] && eshelf_pic_name(p->pic, p->hex) != 0)
                continue;
            if (!strcmp(p->hex, hex)) {
                *shelf = s, *i = k;
                return 0;
            }
        }
    return -1;
}

/* ---- the shelf as a page shows it (menu_emblem_shelf.h): the station's home's look (menu_garage_emblem.c until
 * 2026-11-20), now the one both pages draw ---- */
static const char *const s_shelf_title[ESHELVES] = {"MY EMBLEMS", "SAMPLES", "PILOTS"};
#define CELL_GROUND 0x141614F0u           /* a picture's ground (the station's slots' too) */
#define SHELF_IN 24.0f                    /* the grid's margin in its box */
#define CELL_GAP 12.0f

void eshelf_picture(menu_gx_image im, float x0, float y0, float x1, float y1, float a, int dark)
{
    if (menu_gx_mask_pass || !im)
        return;
    const float s = (x1 - x0) < (y1 - y0) ? x1 - x0 : y1 - y0, cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    static const float uv[4] = {0, 0, 1, 1};
    const uint32_t alpha = (uint32_t)(255 * (a < 0 ? 0 : a > 1 ? 1 : a));
    const float ex0 = m2_x_efb(cx - s / 2), ey0 = m2_y_efb(cy - s / 2), ex1 = m2_x_efb(cx + s / 2), ey1 = m2_y_efb(cy + s / 2);
    m2_checker(cx - s / 2, cy - s / 2, cx + s / 2, cy + s / 2, 8, 0x22242200u | alpha, 0);
    const uint32_t tint = dark ? 0x40404000u : 0xFFFFFF00u;
    menu_gx_image_rect(ex0, ey0, ex1, ey1, im, uv, tint | alpha);
}

static int lead_of(const eshelf_view *v) { return v->shelf == ESHELF_MINE ? v->lead : 0; }
void eshelf_view_to(eshelf_view *v, int shelf)
{
    v->shelf = shelf;
    v->pick = 0, v->top = 0, v->free_scroll = 0;
}
int eshelf_view_count(const eshelf_view *v) { return eshelf_count(v->shelf) + lead_of(v); }
int eshelf_view_index(const eshelf_view *v, int cell) { return cell < lead_of(v) ? -1 : cell - lead_of(v); }
int eshelf_view_cell(const eshelf_view *v, int shelf, int i) { return i + (shelf == ESHELF_MINE ? v->lead : 0); }
void eshelf_view_follow(eshelf_view *v)
{
    const int row = v->pick / ESHELF_COLS;
    if (v->free_scroll)
        return;
    if (row < v->top)
        v->top = row;
    else if (row >= v->top + ESHELF_ROWS)
        v->top = row - ESHELF_ROWS + 1;
}
void eshelf_view_step(eshelf_view *v, int dir)
{
    eshelf_view_to(v, (v->shelf + (dir > 0 ? 1 : ESHELVES - 1)) % ESHELVES);
}
int eshelf_view_move(eshelf_view *v, uint32_t mv)
{
    const int n = eshelf_view_count(v), was = v->pick;
    int r = 1;
    if ((mv & MENU_BTN_LEFT) && v->pick > 0)
        v->pick--;
    else if ((mv & MENU_BTN_RIGHT) && v->pick < n - 1)
        v->pick++;
    else if (mv & MENU_BTN_UP) {
        if (v->pick >= ESHELF_COLS)
            v->pick -= ESHELF_COLS;
        else
            r = ESHELF_UP;
    } else if ((mv & MENU_BTN_DOWN) && v->pick + ESHELF_COLS < n)
        v->pick += ESHELF_COLS;
    if (v->pick != was)
        v->free_scroll = 0;
    eshelf_view_follow(v);
    return r;
}
int eshelf_view_shelf_at(const eshelf_view *v, int k)
{
    (void)v;
    return k >= ESHELF_HIT_SHELF && k < ESHELF_HIT_SHELF + ESHELVES ? k - ESHELF_HIT_SHELF : -1;
}
int eshelf_view_is_cell(int k) { return k >= ESHELF_HIT_CELL && k < ESHELF_HITS; }
int eshelf_view_cell_at(const eshelf_view *v, int k)
{
    if (!eshelf_view_is_cell(k))
        return -1;
    const int c = k - ESHELF_HIT_CELL, i = (v->top + c / ESHELF_COLS) * ESHELF_COLS + c % ESHELF_COLS;
    return i < eshelf_view_count(v) ? i : -1;
}
void eshelf_view_wheel(eshelf_view *v, int up)
{
    const int rows = (eshelf_view_count(v) + ESHELF_COLS - 1) / ESHELF_COLS, most = rows > ESHELF_ROWS ? rows - ESHELF_ROWS : 0;
    const int t = v->top + (up ? -1 : 1);
    v->top = t < 0 ? 0 : t > most ? most : t, v->free_scroll = 1;
}
float eshelf_view_draw(const eshelf_view *v, float x0, float y, float x1, float a, const eshelf_draw *d)
{
    const uint32_t white = TC(MENU_WHITE), dim = TC(MENU_DIM);
    float tx = x0 + SHELF_IN;
    /* the driver's tree: the shelves by key (shelves/mine, samples, pilots: their counts as values), then the shelf's
     * pictures (shelf/...): MY EMBLEMS' by their file (file_NAME), the disc's by their place in its file (sample_N,
     * pilot_N from 0), a page's lead cells lead_N */
    static const char *const shelf_key[ESHELVES] = {"mine", "samples", "pilots"};
    mt_push("shelves", MT_LIST, NULL, 0, 0);
    for (int k = 0; k < ESHELVES; k++) {
        char cnt[8];
        snprintf(cnt, sizeof cnt, "%d", eshelf_count(k));
        const float ww = m2_tw(MENU_DISPLAY, s_shelf_title[k], 32), cw = m2_tw(MENU_UI, cnt, 28);
        m2_tx(tx, y, MENU_DISPLAY, s_shelf_title[k], 32, 0, k == v->shelf ? white : dim);
        m2_tx(tx + ww + 8, y, MENU_UI, cnt, 28, 0, dim);
        m2_hit(v->hit_base + ESHELF_HIT_SHELF + k, tx - 12, y - 28, tx + ww + 8 + cw + 12, y + 28);
        mt_node(shelf_key[k], MT_TAB, s_shelf_title[k], v->hit_base + ESHELF_HIT_SHELF + k, MT_IF(k == v->shelf, MT_SELECTED), cnt);
        if (k == v->shelf)
            m2_rrect(tx, y + 22, tx + ww + 8 + cw, y + 27, 2, white);
        tx += ww + cw + 44;
    }
    mt_pop();
    const int n = eshelf_view_count(v);
    mt_push("shelf", MT_LIST, NULL, 0, MT_IF(!d || d->focused, MT_FOCUSED));
    mt_list(n, v->top * ESHELF_COLS);
    const float gy = y + ESHELF_GRID_DY, cw = (x1 - x0 - 2 * SHELF_IN - CELL_GAP * (ESHELF_COLS - 1)) / ESHELF_COLS;
    if (n == 0)
        m2_tx(x0 + SHELF_IN, gy + 50, MENU_UI, v->shelf == ESHELF_MINE ? "Your drawings and imports show here" : "None on this disc",
              28, 0, dim);
    if (n == 0)
        mt_node("empty", MT_TEXT, v->shelf == ESHELF_MINE ? "Your drawings and imports show here" : "None on this disc", 0, 0, NULL);
    int tag_r = -1, tag_c = 0;
    for (int r = 0; r < ESHELF_ROWS; r++)
        for (int c = 0; c < ESHELF_COLS; c++) {
            const int i = (v->top + r) * ESHELF_COLS + c;
            if (i >= n)
                break;
            const float cx0 = x0 + SHELF_IN + c * (cw + CELL_GAP), cy0 = gy + r * (cw + CELL_GAP);
            const int at = eshelf_view_index(v, i);
            m2_rrect(cx0, cy0, cx0 + cw, cy0 + cw, 6, CELL_GROUND);
            m2_hit(v->hit_base + ESHELF_HIT_CELL + r * ESHELF_COLS + c, cx0, cy0, cx0 + cw, cy0 + cw);
            if (at < 0) {
                if (d && d->lead_draw)
                    d->lead_draw(i, cx0, cy0, cx0 + cw, cy0 + cw, a);
            } else
                eshelf_picture(eshelf_image(v->shelf, at), cx0 + 6, cy0 + 6, cx0 + cw - 6, cy0 + cw - 6, a,
                               eshelf_locked(v->shelf, at));
            if (d && i == d->chosen)
                m2_ring(cx0 - 3, cy0 - 3, cx0 + cw + 3, cy0 + cw + 3, 8, 4, TC(MENU_ACCENT));
            if ((!d || d->focused) && i == v->pick)
                m2_ring(cx0 - 3, cy0 - 3, cx0 + cw + 3, cy0 + cw + 3, 8, 4, white);
            const int tagged = d && d->tag && d->tag_pic && at >= 0 && tag_r < 0 &&
                               !memcmp(eshelf_pic(v->shelf, at), d->tag_pic, EMBLEM_BYTES);
            if (tagged)
                tag_r = r, tag_c = c;
            if (MT_ON) {
                char name[64] = "";
                if (at >= 0)
                    eshelf_name(v->shelf, at, name, sizeof name);
                mt_node(at < 0                       ? mt_k("lead_%d", i)
                        : v->shelf == ESHELF_MINE    ? mt_kid("file_", name)
                        : v->shelf == ESHELF_SAMPLES ? mt_k("sample_%d", at)
                                                     : mt_k("pilot_%d", at),
                        MT_ITEM, at >= 0 ? name : NULL, v->hit_base + ESHELF_HIT_CELL + r * ESHELF_COLS + c,
                        MT_IF((!d || d->focused) && i == v->pick, MT_FOCUSED) | MT_IF(d && i == d->chosen, MT_SELECTED) |
                            MT_IF(at >= 0 && eshelf_locked(v->shelf, at), MT_DISABLED),
                        tagged ? d->tag : NULL);
            }
        }
    mt_pop();
    if (tag_r >= 0) {   /* the tag astride its cell's foot (the picture kept whole): a dark chip, its word white */
        const float cx0 = x0 + SHELF_IN + tag_c * (cw + CELL_GAP), cy0 = gy + tag_r * (cw + CELL_GAP);
        const float w = m2_tw(MENU_DISPLAY, d->tag, 28) + 24, bx0 = cx0 + (cw - w) / 2, by1 = cy0 + cw + 13;
        m2_rrect(bx0, by1 - 34, bx0 + w, by1, 6, 0x0B0C0BF0u);
        m2_ring(bx0, by1 - 34, bx0 + w, by1, 6, 2, 0x3A3C3AFFu);
        m2_tx(bx0 + w / 2, by1 - 17, MENU_DISPLAY, d->tag, 28, 2, white);
    }
    return gy + ESHELF_ROWS * (cw + CELL_GAP) + 20;
}
