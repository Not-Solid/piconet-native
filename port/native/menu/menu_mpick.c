/* menu_mpick.c: the machine picker (menu_mpick.h; GARAGE.md "The machine picker"). The grid that was CHOOSE's
 * (menu_garage_ui.c, choose3d and garagefps: README.md "CHOOSE's machines, live"), made one element: its lists, its
 * live 3D cells and the kept pictures of the cells at rest, the shelves, the focus and the chosen machine's outline.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_tree.h"
#include "menu_mpick.h"
#include "menu_2d.h"
#include "menu_glyph.h"
#include "menu_gx.h"
#include "menu_progress.h"
#include "menu_create.h"
#include "gfx.h"

#define WHITE TC(MENU_WHITE)
#define DIM TC(MENU_DIM)
#define GREEN TC(MENU_ACCENT)
#define FADE_T 0.2f                          /* a still just made fading in (s) */
#define FOCUS_T 0.12f                        /* the focused machine's growth (s) */
#define FOCUS_GROW 1.08f                     /* ... how much larger it stands */
#define FILL 0.90f                           /* a machine's share of its cell at rest (mpick_cfg.fill 0) */
#define TURN_REACH 1.4f                      /* how far from its cell's middle a turning, grown machine may reach
                                              * (the cell's half 1: a fifth of a cell past its edge) */
#define SLIDE_T 0.2f                         /* a shelf's rows sliding in (s), STAG apart */
#define STAG 0.02f

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)
{
    if (opt_reduced())                              /* Options' Reduced motion: a slide or a fade is at once */
        return x < 0 ? 0.0f : 1.0f;
    x = clamp01(x);
    return 1 - (1 - x) * (1 - x) * (1 - x);   /* D's EaseOut, near enough for a slide */
}

/* ---- the outlines (owner 2026-11-16: "go for something different to highlight the vehicle"; chosen: its own shape) ----
 * The machine chosen (what races) has Direction D's green round its own silhouette, the focus the pad's mark in white
 * (the chosen one focused keeps its green): menu_gx_edge_*, no box. Each eases in as the frames did */
#define EDGE_ROOM 8.0f                       /* EFB pixels round a still for its ring */
static struct live_edge {                    /* a moving cell's: its pair drawn each frame (two at most: the focus and
                                              * the chosen one turning back) */
    menu_gx_key black, white;
    uint32_t cap;
    menu_gx_edge edge;
} s_live[2];
static uint32_t edge_colour(int i, int sel, float sk, int cur, int focused, float fk, float a)
{
    uint32_t c;
    float k;
    if (i == sel && sk > 0.01f)
        c = GREEN, k = sk;
    else if (i == cur && focused && fk > 0.01f)
        c = WHITE, k = fk;
    else
        return 0;
    k *= a;
    return k < 0.004f ? 0 : (c & 0xFFFFFF00u) | (uint32_t)(255 * (k > 1 ? 1 : k) + 0.5f);
}
/* a kept outline's id: what it is made from, and a second's count (made again once a second: a pass the renderer left
 * out, its pipeline not ready, does not stay) */
static uint32_t edge_id(double now, uint32_t from) { return from * 2654435761u ^ (uint32_t)now * 40503u ^ 1u; }

/* ---- the lists ---- */
typedef struct entry {
    garage_build b;
    char label[72];
    int file;                                /* its place in garage-builds.json (customs) */
} entry;
static entry s_stock[41];
static entry *s_custom;                      /* SAVED (customs only) */
static int s_custom_n, s_lists_ok;
static char s_pilot[41][40];
#define SAVED 4096

static void modded_read(void);
void mpick_lists(void)
{
    modded_read();
    if (!s_lists_ok) {
        for (int m = 0; m < 41; m++) {
            entry *e = &s_stock[m];
            memset(&e->b, 0, sizeof e->b);
            e->b.machine = m, e->b.setting = GARAGE_SETTING_DEFAULT;
            garage_machine_name(m, e->label, sizeof e->label);
            garage_pilot_name(m, s_pilot[m], sizeof s_pilot[m]);
        }
        s_lists_ok = 1;
    }
    if (!s_custom && !(s_custom = calloc(SAVED, sizeof *s_custom)))
        return;
    s_custom_n = 0;
    const int n = garage_saved_count();
    for (int i = 0; i < n && s_custom_n < SAVED; i++) {
        const garage_saved *sv = garage_saved_at(i);
        if (!sv)
            break;
        if (!sv->build.custom)                /* (a painted stock machine stays on STOCK) */
            continue;
        entry *e = &s_custom[s_custom_n++];
        e->b = sv->build, e->file = i;
        garage_saved_label(i, e->label, sizeof e->label);
    }
}
int mpick_customs(void) { return s_custom_n; }

/* ---- MODS: the stock machines the mods lay files of (their model, textures: vehicle/NAME_e.arc.lz, NAME_p.arc.lz,
 * vehicle/NAME/...) in this start, as menu_mods_machine says (app_mods.h app_mods_machine). The overlay is the start's,
 * so the shelf is too: a mod switched on or off on the Mods page shows here from the next start ("Restart to apply"
 * there), and until then the shelf shows the machines as they look and race in this start. The same machines as on
 * STOCK (their ids, colours, picks); their cells are the Garage's stills (the thumbnail path: the stand's loader,
 * which reads the mod's files), not the live grid (vehicle_sel.arc, the select's own models, which a mod of a
 * machine's files does not change) ---- */
static unsigned char s_modded[41];
static int s_modded_n, s_modded_ok;
static void modded_read(void)
{
    if (s_modded_ok || !menu_mods_machine)
        return;
    s_modded_ok = 1;
    char names[41 * 12] = "", file[40];
    for (int m = 0; m < 41; m++) {
        s_modded[m] = (unsigned char)(menu_mods_machine(garage_machine_file(m, file, sizeof file)) != 0);
        if (s_modded[m] && strlen(names) + strlen(file) + 3 < sizeof names)
            snprintf(names + strlen(names), sizeof names - strlen(names), "%s%s (%d)", s_modded_n ? ", " : "", file, m);
        s_modded_n += s_modded[m];
    }
    if (s_modded_n)
        fprintf(stderr, "garage: the MODS shelf: %d machine%s the mods lay files of: %s\n", s_modded_n,
                s_modded_n == 1 ? "" : "s", names);
}

/* ---- the machines' looks (menu_mpick.h) ----
 * A STOCK entry's build carries its machine's colour (stock_colour, stock_paint); the machine's own paint is kept
 * beside (s_own) while a stock colour is chosen, so stepping never loses it. Read from the settings when a picker
 * opens (the Garage may have painted since), the Garage's build's own over its machine's. */
__attribute__((weak)) int app_settings_look_get(int machine, int *stock_colour, uint32_t *paint);   /* app_core.h */
__attribute__((weak)) int app_settings_look_put(int machine, int stock_colour, uint32_t paint);
static uint32_t s_own[41];
static void looks_read(void)
{
    if (!s_lists_ok)
        return;
    for (int m = 0; m < 41; m++) {
        int n = 0;
        uint32_t paint = 0;
        if (app_settings_look_get)
            app_settings_look_get(m, &n, &paint);
        s_own[m] = paint & 0xFFFFFF00u;
        s_stock[m].b.stock_colour = n < 0 && s_own[m] ? -1 : n < 0 ? 0 : n & 3;
        s_stock[m].b.stock_paint = n < 0 ? s_own[m] : 0;
    }
    garage_build e;
    if (!garage_ready())
        return;
    garage_get(&e);
    if (e.custom || e.machine < 0 || e.machine > 40)
        return;
    const int own = e.stock_colour < 0 && (e.stock_paint & 0xFFFFFF00u);
    if (own)
        s_own[e.machine] = e.stock_paint & 0xFFFFFF00u;
    s_stock[e.machine].b.stock_colour = own ? -1 : e.stock_colour < 0 ? 0 : e.stock_colour & 3;
    s_stock[e.machine].b.stock_paint = own ? s_own[e.machine] : 0;
}
int mpick_look_count(int m) { return m < 0 || m > 40 ? 0 : s_own[m] ? 5 : 4; }
int mpick_look_index(int m) { return m < 0 || m > 40 ? 0 : s_stock[m].b.stock_colour < 0 ? 4 : s_stock[m].b.stock_colour & 3; }
uint32_t mpick_look_colour(int m, int i)
{
    if (m < 0 || m > 40 || i < 0 || i >= mpick_look_count(m))
        return 0;
    return i == 4 ? s_own[m] : garage_machine_colour(m, i);
}
int mpick_look_set(int m, int i)
{
    if (m < 0 || m > 40 || i < 0 || i >= mpick_look_count(m) || i == mpick_look_index(m))
        return 0;
    garage_build *b = &s_stock[m].b;
    b->stock_colour = i == 4 ? -1 : i, b->stock_paint = i == 4 ? s_own[m] : 0;
    garage_grid_look(m, b->stock_colour, b->stock_paint);   /* (its cell shows it from this picture on) */
    garage_build e;
    memset(&e, 0, sizeof e);
    if (garage_ready())
        garage_get(&e);
    if (app_settings_look_put)
        app_settings_look_put(m, b->stock_colour, s_own[m]);
    if (garage_ready() && !e.custom && e.machine == m) {
        /* the machine raced: the Garage's build has the colour too, and the lobby link's copy of the racer (the
         * settings' racer has it: its machine's look is that entry) */
        garage_edit_look(b->stock_colour, b->stock_paint);
        mo_racer_kept();
    }
    fprintf(stderr, "menu: machine %d's colour: %s %X\n", m, i == 4 ? "its own paint" : "stock colour",
            i == 4 ? s_own[m] >> 8 : (uint32_t)i);
    return 1;
}
/* each picture a grid shows: one machine whose cell is not in its colour yet painted (a new load of the models, a
 * colour set in the Garage) */
static void looks_show(void)
{
    static int at;
    garage_build e;
    memset(&e, 0, sizeof e);
    e.custom = 1;
    if (garage_ready())
        garage_get(&e);
    if (!e.custom && e.machine >= 0 && e.machine <= 40) {   /* (the Garage's own machine: as PAINT has it now) */
        const int own = e.stock_colour < 0 && (e.stock_paint & 0xFFFFFF00u);
        if (own)
            s_own[e.machine] = e.stock_paint & 0xFFFFFF00u;
        s_stock[e.machine].b.stock_colour = own ? -1 : e.stock_colour < 0 ? 0 : e.stock_colour & 3;
        s_stock[e.machine].b.stock_paint = own ? s_own[e.machine] : 0;
    }
    for (int k = 0; k < 41; k++) {
        const int m = (at + k) % 41;
        const garage_build *b = &s_stock[m].b;
        const uint32_t key = b->stock_colour < 0 ? b->stock_paint | 0xFFu : b->stock_colour ? (uint32_t)b->stock_colour + 1 : 0;
        if (garage_grid_look_key(m) == key)
            continue;
        garage_grid_look(m, b->stock_colour, b->stock_paint);
        at = m + 1;
        return;
    }
}
const garage_build *mpick_custom(int i, const char **label, int *file_index)
{
    if (i < 0 || i >= s_custom_n)
        return NULL;
    if (label)
        *label = s_custom[i].label;
    if (file_index)
        *file_index = s_custom[i].file;
    return &s_custom[i].b;
}
const char *mpick_pilot(int id) { return id >= 0 && id < 41 ? s_pilot[id] : ""; }
const garage_build *mpick_stock(int machine) { return machine >= 0 && machine < 41 && s_lists_ok ? &s_stock[machine].b : NULL; }

/* a shelf's cells in order: STOCK the machines offered (or all, those not offered greyed), CUSTOM "+ NEW" then the
 * customs, MODS the machines the mods lay files of (as STOCK: offered, or all greyed); each an entry, or NULL for
 * "+ NEW" */
static int is_offered(const mpick *p, int m) { return !p->cfg.offered || p->cfg.offered(m); }
static int cells_of(const mpick *p, int shelf, const entry **out, int max)
{
    int n = 0;
    if (shelf == MPICK_STOCK) {
        for (int m = 0; m < 41 && n < max; m++)     /* (the game's ids are the racing numbers less one) */
            if (p->cfg.show_all || is_offered(p, m))
                out[n++] = &s_stock[m];
    } else if (shelf == MPICK_MODS) {
        for (int m = 0; m < 41 && n < max; m++)
            if (s_modded[m] && (p->cfg.show_all || is_offered(p, m)))
                out[n++] = &s_stock[m];
    } else if (shelf == MPICK_CUSTOM) {
        if (!p->cfg.no_new && n < max)
            out[n++] = NULL;
        for (int i = 0; i < s_custom_n && n < max; i++)
            if (is_offered(p, s_custom[i].b.pilot) || p->cfg.offered == NULL)
                out[n++] = &s_custom[i];
    }
    return n;
}
#define LIST_MAX (SAVED + 1)
static const entry *s_cells[LIST_MAX];
static int count_of(const mpick *p, int shelf) { return cells_of(p, shelf, s_cells, LIST_MAX); }
static const entry *entry_at(const mpick *p, int shelf, int i, int *is_new)
{
    const int n = cells_of(p, shelf, s_cells, LIST_MAX);
    if (is_new)
        *is_new = 0;
    if (i < 0 || i >= n)
        return NULL;
    if (!s_cells[i] && is_new)
        *is_new = 1;
    return s_cells[i];
}
int mpick_may_pick(const mpick *p, const garage_build *b)
{
    if (!b || progress_build_locked(b))
        return 0;
    return is_offered(p, b->custom ? b->pilot : b->machine) || (b->custom && !p->cfg.offered);
}

/* ---- opening, the focus ---- */
static void cell_to(mpick *p, double now, int i)
{
    const int n = count_of(p, p->shelf);
    if (n <= 0)
        return;
    i = i < 0 ? 0 : i >= n ? n - 1 : i;
    if (i == p->cell[p->shelf])
        return;
    p->cell_from = p->cell[p->shelf], p->cell[p->shelf] = i, p->rest_t = now;
    const int row = i / p->cfg.cols;
    if (row < p->top[p->shelf])
        p->top[p->shelf] = row;
    if (row >= p->top[p->shelf] + p->cfg.rows)
        p->top[p->shelf] = row - p->cfg.rows + 1;
}
void mpick_relist(mpick *p, double now)
{
    mpick_lists();
    for (int s = 0; s < MPICK_SHELVES; s++) {
        const int n = count_of(p, s), last_row = n > 0 ? (n - 1) / p->cfg.cols : 0;
        if (p->cell[s] >= n)
            p->cell[s] = n > 0 ? n - 1 : 0;
        if (p->top[s] > last_row - p->cfg.rows + 1)
            p->top[s] = last_row - p->cfg.rows + 1 > 0 ? last_row - p->cfg.rows + 1 : 0;
        if (p->cell[s] / p->cfg.cols < p->top[s])
            p->top[s] = p->cell[s] / p->cfg.cols;
    }
    p->cell_from = -1, p->rest_t = now;
}
void mpick_shelf(mpick *p, int s, double now)
{
    s = s < 0 ? 0 : s >= MPICK_SHELVES ? MPICK_SHELVES - 1 : s;
    if (s == p->shelf || !(p->cfg.shelves & MPICK_SHELF_BIT(s)))
        return;
    p->shelf_dir = s > p->shelf ? 1 : -1, p->shelf_from = p->shelf, p->shelf = s, p->shelf_t0 = now, p->rest_t = now;
    p->cell_from = -1;
}
void mpick_open(mpick *p, const mpick_cfg *cfg, const garage_build *on, double now)
{
    mpick_kept kept[MPICK_CELLS];
    memcpy(kept, p->kept, sizeof kept);       /* (the kept pictures stay: their keys say whether they still hold) */
    memset(p, 0, sizeof *p);
    memcpy(p->kept, kept, sizeof kept);
    p->cfg = *cfg;
    if (p->cfg.cols < 1)
        p->cfg.cols = 6;
    if (p->cfg.rows < 1)
        p->cfg.rows = 7;
    if (p->cfg.cols * p->cfg.rows > MPICK_CELLS)
        p->cfg.rows = MPICK_CELLS / p->cfg.cols;
    if (!p->cfg.shelves)
        p->cfg.shelves = MPICK_SHELF_BIT(MPICK_STOCK);
    mpick_lists();
    looks_read();
    p->look_of = -1, p->look_t = -1e9;
    p->shelf = p->shelf_from = (p->cfg.shelves & MPICK_SHELF_BIT(MPICK_STOCK)) ? MPICK_STOCK : MPICK_CUSTOM;
    p->shelf_t0 = -1e9, p->cell_from = -1, p->rest_t = now, p->focused = 1;
    p->turn_cell = p->turn_from = -1, p->sel_was = -2, p->sel_t = -1e9, p->grid_seen = p->grid_t = -1e9;
    if (on) {
        const int want = on->custom ? on->pilot : on->machine;
        const int n = count_of(p, MPICK_STOCK);
        for (int i = 0; i < n; i++)
            if (s_cells[i] && s_cells[i]->b.machine == want)
                p->cell[MPICK_STOCK] = i;
        const int nc = count_of(p, MPICK_CUSTOM);
        for (int i = 0; i < nc; i++)
            if (s_cells[i] && garage_same(&s_cells[i]->b, on)) {
                p->cell[MPICK_CUSTOM] = i;
                if (on->custom && (p->cfg.shelves & MPICK_SHELF_BIT(MPICK_CUSTOM)))
                    p->shelf = p->shelf_from = MPICK_CUSTOM;
                break;
            }
        if (on->custom && !(p->cfg.shelves & MPICK_SHELF_BIT(MPICK_CUSTOM)))
            p->shelf = MPICK_STOCK;
    }
    for (int s = 0; s < MPICK_SHELVES; s++) {
        const int row = p->cell[s] / p->cfg.cols;
        p->top[s] = row >= p->cfg.rows ? row - p->cfg.rows + 1 : 0;
    }
}
void mpick_chosen(mpick *p, const garage_build *b)
{
    p->chosen_on = b != NULL;
    if (b)
        p->chosen = *b;
}
const garage_build *mpick_focus(const mpick *p, int *is_new)
{
    const entry *e = entry_at(p, p->shelf, p->cell[p->shelf], is_new);
    return e ? &e->b : NULL;
}
double mpick_rested(const mpick *p, double now) { return now - p->rest_t; }

int mpick_input(mpick *p, double now, uint32_t pr)
{
    const int i = p->cell[p->shelf], n = count_of(p, p->shelf), C = p->cfg.cols;
    const int was_i = i, was_s = p->shelf;
    if (pr & MENU_BTN_UP)
        cell_to(p, now, i - C >= 0 ? i - C : i);
    if (pr & MENU_BTN_DOWN)
        cell_to(p, now, i + C < n ? i + C : (i / C < (n - 1) / C ? n - 1 : i));
    if ((pr & MENU_BTN_LEFT) && i % C > 0)
        cell_to(p, now, i - 1);
    if (pr & MENU_BTN_RIGHT) {
        if (i % C < C - 1 && i + 1 < n)
            cell_to(p, now, i + 1);
        else if (p->cfg.out_right)
            return MPICK_OUT;
    }
    if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        const int dir = (pr & MENU_BTN_R) ? 1 : -1;
        for (int s = p->shelf + dir; s >= 0 && s < MPICK_SHELVES; s += dir)
            if (p->cfg.shelves & MPICK_SHELF_BIT(s)) {
                mpick_shelf(p, s, now);
                break;
            }
    }
    if (pr & (MENU_BTN_OK | MENU_BTN_START)) {
        int is_new = 0;
        const garage_build *b = mpick_focus(p, &is_new);
        if (is_new)
            return MPICK_NEW;
        if (b)
            return mpick_may_pick(p, b) ? MPICK_PICKED : MPICK_REFUSED;
    }
    return p->cell[p->shelf] != was_i || p->shelf != was_s ? MPICK_MOVED : MPICK_NONE;
}

int mpick_stats(mpick *p, garage_stats *out)
{
    const garage_build *b = mpick_focus(p, NULL);
    if (!b)
        return 0;
    garage_build k = *b;
    if (!k.custom)
        k.stock_colour = 0, k.stock_paint = 0;   /* (a machine's stats are its own in any colour) */
    if (!p->st_ok || memcmp(&p->st_of, &k, sizeof k)) {
        p->st_of = k;
        p->st_ok = garage_stats_of(&k, &p->st) == 0 ? 1 : -1;
    }
    if (p->st_ok == 1 && out)
        *out = p->st;
    return p->st_ok == 1;
}

/* ---- the focused machine's block ---- */
static void letter_tile(float x, float y, const char *t, float h)
{
    const int best = t[0] == 'A';
    m2_plate(x, y, h * 0.86f, h, best ? GREEN : 0x1B1D1BFFu);
    m2_tx(x + h * 0.43f, y, MENU_DISPLAY, t, h * 0.62f, 2, best ? 0x000000FFu : WHITE);
}
float mpick_info_draw(mpick *p, float x, float y, int hit0, double now, float a)
{
    const garage_build *b = mpick_focus(p, NULL);
    if (!b || a < 0.004f)
        return 0;
    m2_group(x, 1, a);
    char name[64], up[64];
    garage_name(b, name, sizeof name);
    size_t i = 0;
    for (; name[i] && i + 1 < sizeof up; i++)
        up[i] = (char)(name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i]);
    up[i] = 0;
    m2_tx(x, y, MENU_DISPLAY, up, 56, 0, WHITE);
    mt_push("info", MT_PANEL, up, 0, 0);   /* (the driver's tree: the focused machine's block; its colours by number) */
    float lx = x + m2_tw(MENU_DISPLAY, up, 56) + 30;
    garage_stats st;
    if (mpick_stats(p, &st)) {
        static const char *const lab[3] = {"BODY", "BOOST", "GRIP"};
        for (int k = 0; k < 3; k++) {
            m2_tx(lx, y + 4, MENU_UI, lab[k], 30, 0, 0xD7DCD7FFu);
            lx += m2_tw(MENU_UI, lab[k], 30) + 12;
            letter_tile(lx, y + 4, st.letter_text[k], 44);
            lx += 44 + 22;
        }
        char wt[24];
        snprintf(wt, sizeof wt, "%d kg", st.weight);
        m2_tx(lx, y + 4, MENU_UI, wt, 32, 0, WHITE);
        mt_node("stats", MT_TEXT, NULL, 0, 0,
                mt_k("BODY %s BOOST %s GRIP %s %s", st.letter_text[0], st.letter_text[1], st.letter_text[2], wt));
    }
    /* the colours: a row of dots. A stock machine's are the ones it can race in, the one it has larger with a white
     * ring (it grows as it is taken); Y and X at the row's ends step through them (previous, next), a click on a dot
     * takes it. A custom's are its three parts' as they are */
    const float sy = y + 78, d = 30, big = 42, pitch = 54;
    float sx = x + 4;
    if (b->custom) {
        for (int k = 0; k < 3; k++) {
            const uint32_t c = garage_part_shown(b, k);
            m2_rrect(sx, sy - d / 2, sx + d, sy + d / 2, d / 2, (c ? c : 0x9BA29B00u) | 0xFF);
            mt_node(mt_k("part_%d", k), MT_PIP, NULL, 0, 0, mt_k("#%06X", (c ? c : 0x9BA29B00u) >> 8));
            sx += pitch;
        }
    } else {
        const int m = b->machine, n = mpick_look_count(m), cur = mpick_look_index(m), may = mpick_may_pick(p, b);
        if (p->look_of != m)
            p->look_of = m, p->look_was = cur, p->look_t = -1e9;
        else if (p->look_was != cur)
            p->look_was = cur, p->look_t = now;
        const float grow = ease(clamp01((float)(now - p->look_t) / FOCUS_T));
        const float cap = menu_label_cap(MENU_UI, 30);
        if (may) {
            const float w = menu_button_glyph_width(MENU_BTN_Y, cap);
            menu_button_glyph(MENU_BTN_Y, sx, sy, cap, a);
            if (hit0)
                m2_hit(hit0, sx - 8, sy - 30, sx + w + 8, sy + 30);
            mt_node("colour_prev", MT_BUTTON, NULL, hit0, 0, NULL);
            sx += w + 22;
        }
        for (int k = 0; k < n; k++) {
            const uint32_t c = mpick_look_colour(m, k);
            const float s = k == cur ? d + (big - d) * grow : d, cx = sx + big / 2;
            if (k == cur)
                m2_ring(cx - s / 2 - 7, sy - s / 2 - 7, cx + s / 2 + 7, sy + s / 2 + 7, s / 2 + 7, 3,
                        (WHITE & 0xFFFFFF00u) | (uint32_t)(255 * grow + 0.5f));
            m2_rrect(cx - s / 2, sy - s / 2, cx + s / 2, sy + s / 2, s / 2, (c ? c : 0x9BA29B00u) | 0xFF);
            if (hit0 && may)
                m2_hit(hit0 + 2 + k, cx - pitch / 2, sy - 30, cx + pitch / 2, sy + 30);
            mt_node(mt_k("colour_%d", k), MT_PIP, NULL, hit0 && may ? hit0 + 2 + k : 0, MT_IF(k == cur, MT_SELECTED),
                    mt_k("#%06X", (c ? c : 0x9BA29B00u) >> 8));
            sx += pitch;
        }
        if (may) {
            sx += 22 - (pitch - big);
            const float w = menu_button_glyph_width(MENU_BTN_X, cap);
            menu_button_glyph(MENU_BTN_X, sx, sy, cap, a);
            if (hit0)
                m2_hit(hit0 + 1, sx - 8, sy - 30, sx + w + 8, sy + 30);
            mt_node("colour_next", MT_BUTTON, NULL, hit0 + 1, 0, NULL);
        }
    }
    mt_pop();
    m2_group(0, 1, 1);
    return 78 + big / 2 + 10;
}

/* ---- the pointer ---- */
enum { H_CELL = 0, H_SHELF = 0x70, H_L = 0x78, H_R = 0x79 };
int mpick_hover(mpick *p, int id, int apply, double now)
{
    const int k = id - p->cfg.hit_base;
    if (k < H_CELL || k >= p->cfg.cols * p->cfg.rows)
        return 0;
    const int i = p->top[p->shelf] * p->cfg.cols + k;
    if (i >= count_of(p, p->shelf))
        return 0;
    if (apply && i != p->cell[p->shelf])
        cell_to(p, now, i), p->focused = 1;
    return 1;
}
uint32_t mpick_click(mpick *p, int id, uint32_t btn, double now)
{
    const int k = id - p->cfg.hit_base, wheel = btn != MENU_BTN_OK, up = btn == MENU_BTN_RIGHT;
    if (k >= H_CELL && k < p->cfg.cols * p->cfg.rows) {
        if (wheel) {                          /* a row up or down, when the shelf has more than it shows */
            const int rows = (count_of(p, p->shelf) + p->cfg.cols - 1) / p->cfg.cols;
            const int most = rows > p->cfg.rows ? rows - p->cfg.rows : 0;
            const int t = p->top[p->shelf] + (up ? -1 : 1);
            p->top[p->shelf] = t < 0 ? 0 : t > most ? most : t;
            return 0;
        }
        const int i = p->top[p->shelf] * p->cfg.cols + k;
        p->focused = 1;
        if (i == p->cell[p->shelf])
            return MENU_BTN_OK;
        cell_to(p, now, i);
        return 0;
    }
    if (wheel)
        return 0;
    if (k >= H_SHELF && k < H_SHELF + MPICK_SHELVES) {
        mpick_shelf(p, k - H_SHELF, now);
        return 0;
    }
    return k == H_L ? MENU_BTN_L : k == H_R ? MENU_BTN_R : 0;
}

/* ---- the thumbnails: a saved custom's still (its own parts: one load each), a MODS machine's (in its colour), a part's
 * picture (menu_ppick.c) ---- */
enum { THUMBS = 128 };
static struct {
    garage_build b;
    int im;
    double t;
} s_thumb[THUMBS];
static int s_thumbs, s_thumb_last_made;
static struct {
    int im;
    double t;
} s_pthumb[75];
static int thumb_at(const garage_build *b)
{
    for (int i = 0; i < s_thumbs; i++)
        if (!memcmp(&s_thumb[i].b, b, sizeof *b))
            return i;
    return -1;
}
int mpick_thumb(const garage_build *b, double *t)
{
    const int i = thumb_at(b);
    if (i < 0)
        return 0;
    if (t)
        *t = s_thumb[i].t;
    return s_thumb[i].im;
}
int mpick_part_thumb(int part, double *t)
{
    if (part < 0 || part >= 75)
        return 0;
    if (t)
        *t = s_pthumb[part].t;
    return s_pthumb[part].im;
}
/* a slot for a new still: one whose build is no longer saved nor a MODS machine's as it stands (its image copied over),
 * else a new one; -1 none */
static int thumb_slot(void)
{
    for (int i = 0; i < s_thumbs; i++) {
        int saved = 0;
        for (int j = 0; j < s_custom_n && !saved; j++)
            saved = !memcmp(&s_custom[j].b, &s_thumb[i].b, sizeof s_thumb[i].b);
        for (int m = 0; m < 41 && !saved; m++)
            saved = s_modded[m] && !memcmp(&s_stock[m].b, &s_thumb[i].b, sizeof s_thumb[i].b);
        if (!saved)
            return i;
    }
    return s_thumbs < THUMBS ? s_thumbs : -1;
}
static int thumb_wanted(const garage_build **b, int parts_kind)
{
    *b = NULL;
    int first = -1;
    for (int kk = 0; kk < 3 && first < 0; kk++) {
        const int k = ((parts_kind < 0 ? 0 : parts_kind) + kk) % 3;
        for (int i = 0; i < 25 && first < 0; i++)
            if (!s_pthumb[25 * k + i].im)
                first = 25 * k + i;
    }
    if (first >= 0 && parts_kind >= 0)
        return first;
    for (int i = 0; i < s_custom_n; i++)
        if (thumb_at(&s_custom[i].b) < 0)
            return *b = &s_custom[i].b, -1;
    for (int m = 0; m < 41; m++)
        if (s_modded[m] && thumb_at(&s_stock[m].b) < 0)
            return *b = &s_stock[m].b, -1;
    return first;
}
void mpick_thumbs(double now, int parts_kind)
{
    /* one every fourth picture: a still's models stay three pictures after their draws (the renderer reads them late) */
    static unsigned tick;
    static int asked, slot, apart;
    static garage_build ab;
    if (menu_gx_mask_pass)
        return;
    static int budget;   /* the image service's THUMBS: every still and part picture kept, the one copied over beside */
    if (!budget)
        budget = 1, menu_gx_image_budget(MENU_GX_OWN_THUMBS, THUMBS + 75 + 1, NULL);
    garage_grid_prepare();                    /* (the live machines loaded ahead, in slices: the Garage opens on them) */
    if (tick++ % 4)
        return;
    if (!s_lists_ok || !s_custom)
        mpick_lists();
    static unsigned failed;                   /* menu_gx_image_frees when one failed with the pool full (0 none) */
    if (asked) {
        const int im = garage_thumb_take();
        if (im < 0)
            return;                           /* not made yet */
        asked = 0;
        if (im <= 0) {                        /* (not now: a course switch's loader, asked again next time; or no slot) */
            menu_gx_image_count c;
            menu_gx_image_counts(&c, 0);
            failed = c.in_use >= c.pool ? menu_gx_image_frees() : 0;
            return;
        }
        if (apart >= 0) {
            static int made;
            static double first;
            s_pthumb[apart].im = im, s_pthumb[apart].t = now;
            first = made++ ? first : now;
            if (made == 75)
                fprintf(stderr, "garage: the 75 parts' thumbnails made in %.1f s\n", now - first);
        } else {
            s_thumb[slot].b = ab, s_thumb[slot].im = im, s_thumb[slot].t = now;
            if (slot == s_thumbs)
                s_thumbs++;
        }
    }
    if (failed && failed == menu_gx_image_frees())
        return;                               /* the pool full since one failed: not drawn again for nothing (menu_gx.h) */
    failed = 0;
    const garage_build *w;
    const int pt = thumb_wanted(&w, parts_kind);
    if (pt >= 0) {
        apart = pt, asked = 1, s_thumb_last_made = 1;
        garage_thumb_reuse(0);
        garage_thumb_ask_part(pt);
        return;
    }
    if (w && (slot = thumb_slot()) >= 0) {
        ab = *w, apart = -1, asked = 1, s_thumb_last_made = 1;
        garage_thumb_reuse(slot < s_thumbs ? s_thumb[slot].im : 0);
        if (ab.custom)
            garage_thumb_ask(&ab);
        else   /* (a MODS machine: as it races, the mod's look) */
            garage_thumb_ask_raced(&ab);
        return;
    }
    if (s_thumb_last_made) {                  /* all made: the last one's models freed */
        garage_thumb_ask(NULL);
        s_thumb_last_made = 0;
    }
}

/* ---- drawing ---- */

static int same_raced(const garage_build *a, const garage_build *b)
{
    if (a->custom != b->custom)
        return 0;
    if (!a->custom)
        return a->machine == b->machine;
    if (memcmp(a->part, b->part, sizeof a->part) || a->pilot != b->pilot)
        return 0;
    for (int k = 0; k < 3; k++)
        if (garage_colour_word(a, k) != garage_colour_word(b, k))
            return 0;
    return 1;
}

void mpick_draw(mpick *p, double now, float fold, float alpha, int live_ok)
{
    static const char *const word[MPICK_SHELVES] = {"CUSTOM", "STOCK", "MODS"};
    static const char *const shelf_key[MPICK_SHELVES] = {"custom", "stock", "mods"};
    const mpick_cfg *c = &p->cfg;
    const int H = c->hit_base;
    if (fold < 0.02f || alpha < 0.004f)
        return;
    /* the shelves: L, the shelves with their counts, R; the current one white with D's bar */
    int shelves = 0;
    for (int s = 0; s < MPICK_SHELVES; s++)
        shelves += (c->shelves & MPICK_SHELF_BIT(s)) != 0;
    if (shelves > 1) {
        m2_group(c->x, fold, alpha);
        float x = c->x + 22;
        const float cap = menu_label_cap(MENU_DISPLAY, 34), y = c->shelf_y;
        float gw = menu_button_glyph_width(MENU_BTN_L, cap);
        menu_button_glyph(MENU_BTN_L, c->x + (x - gw / 2 - c->x) * fold, y, cap, alpha);
        m2_hit(H + H_L, x - 28, y - 28, x + 28, y + 28);
        /* (the driver's tree: the shelves by key under PAGE/machines/shelves, their counts as values; the grid below) */
        mt_push("shelves", MT_LIST, NULL, 0, 0);
        mt_node("prev", MT_BUTTON, NULL, H + H_L, 0, NULL);
        x += 22 + 30;
        for (int s = 0; s < MPICK_SHELVES; s++) {
            if (!(c->shelves & MPICK_SHELF_BIT(s)))
                continue;
            const int on = s == p->shelf;
            const uint32_t col = on ? WHITE : MENU_FAINT;
            char n[16];
            snprintf(n, sizeof n, "%d", s == MPICK_CUSTOM ? s_custom_n : count_of(p, s));
            const float w = m2_tw(MENU_DISPLAY, word[s], 38), wn = m2_tw(MENU_UI, n, 30);
            m2_tx(x, y, MENU_DISPLAY, word[s], 38, 0, col);
            m2_tx(x + w + 12, y + 4, MENU_UI, n, 30, 0, col);
            if (on)
                m2_plate(x, y + 42, w + 12 + wn, 8, WHITE);
            m2_hit(H + H_SHELF + s, x - 8, y - 34, x + w + 20 + wn, y + 52);
            mt_node(shelf_key[s], MT_TAB, word[s], H + H_SHELF + s, MT_IF(on, MT_SELECTED), n);
            x += w + 12 + wn + 48;
        }
        x += -48 + 30 + 22;
        gw = menu_button_glyph_width(MENU_BTN_R, cap);
        menu_button_glyph(MENU_BTN_R, c->x + (x - gw / 2 - c->x) * fold, y, cap, alpha);
        m2_hit(H + H_R, x - 28, y - 28, x + 28, y + 28);
        mt_node("next", MT_BUTTON, NULL, H + H_R, 0, NULL);
        mt_pop();
    }
    const int n = count_of(p, p->shelf);
    if (n <= 0) {
        m2_group(c->x, fold, alpha * clamp01((float)((now - p->shelf_t0) / SLIDE_T)));
        /* (MODS with mods installed whose files are no machine's, or none on: the shelf's other empty words) */
        int mods = 0;
        if (p->shelf == MPICK_MODS && menu_mods_get) {
            static menu_mods_view v;
            menu_mods_get(&v);
            mods = v.count;
        }
        m2_tx(c->x, c->y + 40, MENU_UI, p->shelf == MPICK_MODS && !mods ? "No mods installed" : "No machines here", 34, 0, DIM);
        mt_push("grid", MT_LIST, NULL, 0, MT_IF(p->focused, MT_FOCUSED));   /* (empty: its place, count 0, and the words) */
        mt_list(0, 0);
        mt_node("empty", MT_TEXT, p->shelf == MPICK_MODS && !mods ? "No mods installed" : "No machines here", 0, 0, NULL);
        mt_pop();
        return;
    }
    const entry **cell = (const entry **)malloc(sizeof(entry *) * (size_t)n);
    if (!cell)
        return;
    cells_of(p, p->shelf, cell, n);
    const int top = p->top[p->shelf], cur = p->cell[p->shelf], C = c->cols, R = c->rows;
    const float fk = ease(clamp01((float)(now - p->rest_t) / FOCUS_T));
    /* the live machines (loaded in slices: the cells empty until then, then they fade in a cell after another) */
    if (p->shelf == MPICK_STOCK && !menu_gx_mask_pass) {
        int ready = garage_grid_ready();
        if (ready == 2 && !garage_grid_measured())
            ready = 1;                        /* (loaded, their bounds not measured yet: a few frames) */
        if (ready == 2 && p->grid_was != 2)
            p->grid_t = now - p->grid_seen > 0.5 ? -1e9 : now;
        p->grid_was = ready, p->grid_seen = now;
    }
    if (cur != p->turn_cell) {                /* the focused one turns as the select's; the one it left turns back */
        if (p->turn_cell >= 0) {
            const float t = fmodf(60.0f * (float)(now - p->turn_t0), 360.0f);
            p->turn_from = p->turn_cell, p->turn_was = t > 180 ? t - 360 : t;
        }
        p->turn_cell = cur, p->turn_t0 = now;
    }
    int sel = -1;
    for (int i = 0; i < n && sel < 0 && p->chosen_on; i++)
        if (cell[i] && same_raced(&cell[i]->b, &p->chosen))
            sel = i;
    if (sel != p->sel_was)
        p->sel_was = sel, p->sel_t = now;
    const float sk = ease(clamp01((float)(now - p->sel_t) / 0.2f));
    const float half = (c->cell_w - c->gap) / 2;      /* the still's square: the cell's width less the gap */
    const int turning_focus = p->focused;
    static int keep_on = -1;                   /* GARAGE_GRID_KEEP=0 (tests): every cell live, the way before */
    if (keep_on < 0) {
        const char *e = getenv("GARAGE_GRID_KEEP");
        keep_on = !(e && e[0] == '0');
    }
    enum { CAPTURES = 4, KEEP_AGAIN = 10 };
    struct cellplan {
        int i, r, machine, dark, turning, rest, laid;
        float cx, cy, h, hs, spin, a, k;
        uint32_t rect[4], bytes, key;
    } plan[MPICK_CELLS];
    int planned = 0, lays = 0;
    uint32_t lay_rect[MPICK_CELLS][4];
    menu_gx_key lay_black[MPICK_CELLS], lay_white[MPICK_CELLS];
    unsigned char laid_now[MPICK_CELLS], edged[MPICK_CELLS];
    memset(laid_now, 0, sizeof laid_now);
    memset(edged, 0, sizeof edged);
    /* each machine's room in its cell, as shares of its box's half (garage_grid_room): at rest its drawn bounds fill
     * `fill` of the cell's width or height, whichever comes first, so a margin of (1 - fill) / 2 of the cell is left
     * on every side; turning and grown (the focus) it may reach TURN_REACH of the cell's half from its middle: over
     * the neighbours' margins and at most their bodies' rims (most machines never leave their cell; a wide-winged one
     * would otherwise stand half the size at rest, or sweep over both neighbours) */
    static float test_fill = -1;               /* GARAGE_GRID_FILL=F (a test): every grid's fill F instead */
    if (test_fill == -1)
        test_fill = getenv("GARAGE_GRID_FILL") ? (float)atof(getenv("GARAGE_GRID_FILL")) : -2;
    const float fill = test_fill > 0 ? test_fill : c->fill > 0 ? c->fill : FILL, box = half * GARAGE_GRID_ROOM;
    garage_grid_room(fill * c->cell_w / 2 / box, fill * c->cell_h / 2 / box,
                     TURN_REACH * c->cell_w / 2 / (box * FOCUS_GROW), TURN_REACH * c->cell_h / 2 / (box * FOCUS_GROW));
    const int loaded = p->shelf == MPICK_STOCK && garage_grid_state() == 2 && !menu_gx_mask_pass && garage_grid_can();
    if (loaded && live_ok && !garage_grid_measured())
        garage_grid_measure();                 /* (once: a few machines a frame, their drawing laid back) */
    const int can = loaded && garage_grid_measured();
    if (can && live_ok)
        looks_show();                          /* (a machine not in its colour yet: one a picture, before the keys) */
    const int measuring = live_ok && p->shelf == MPICK_STOCK && garage_grid_state() == 2 && !garage_grid_measured();
    const uint32_t fillkey = (uint32_t)(fill * 1000.0f) * 40503u ^ (uint32_t)(c->cell_w * 64.0f) * 2246822519u ^
                             (uint32_t)(c->cell_h * 64.0f) * 3266489917u;
    const uint32_t light = can ? garage_grid_key() ^ (menu_gx_efb_width() * 2654435761u) ^ menu_gx_efb_height() ^
                                     menu_gx_render_key() ^ fillkey
                               : 0;
    for (int r = 0; r < R && can; r++) {
        const float k = ease((float)((now - p->shelf_t0 - (opt_reduced() ? 0 : r * STAG)) / SLIDE_T));   /* (reduced motion: the rows together) */
        m2_group(c->x, fold, alpha * k);
        if (k < 0.004f)
            continue;
        const float dx = (1 - k) * 90.0f * (float)p->shelf_dir;
        for (int q = 0; q < C; q++) {
            const int i = (top + r) * C + q;
            const entry *e = i < n ? cell[i] : 0;
            if (!e || e->b.custom)
                continue;
            struct cellplan *pl = &plan[planned];
            const float f = i == cur && turning_focus ? fk : i == p->cell_from ? 1 - fk : 0;
            pl->i = (r * C + q), pl->r = r, pl->machine = e->b.machine;
            pl->dark = progress_build_locked(&e->b) || !is_offered(p, e->b.machine);
            pl->cx = c->x + q * c->cell_w + c->cell_w / 2 + dx, pl->cy = c->y + r * c->cell_h + c->cell_h / 2;
            pl->hs = half * (1 + (FOCUS_GROW - 1) * f), pl->h = pl->hs * GARAGE_GRID_ROOM, pl->k = k;
            pl->spin = i == cur && turning_focus ? 60.0f * (float)(now - p->turn_t0)
                       : i == p->turn_from ? p->turn_was * (1 - ease(clamp01((float)(now - p->turn_t0) / 0.25f))) : 0.0f;
            pl->turning = i == cur && turning_focus ? 1 : i == p->turn_from && i != cur ? 2 : 0;
            const float in = ease(clamp01((float)(now - p->grid_t - 0.012 * (r * C + q)) / 0.25f));
            pl->a = k * in * alpha;
            if (pl->a < 0.004f)
                continue;
            pl->rest = keep_on && k >= 0.999f && in >= 0.999f && fold >= 0.999f && alpha >= 0.999f && f == 0.0f &&
                       !(i == cur && turning_focus) && (pl->turning == 0 || fabsf(pl->spin) < 1e-3f);
            pl->laid = 0;
            pl->bytes = menu_gx_rect_exact(m2_x_efb(pl->cx - pl->h), m2_y_efb(pl->cy - pl->h), m2_x_efb(pl->cx + pl->h),
                                           m2_y_efb(pl->cy + pl->h), pl->rect);
            pl->key = (light ^ (uint32_t)pl->machine * 2654435761u ^ garage_grid_look_key(pl->machine) * 2246822519u) +
                      (uint32_t)pl->dark;
            planned++;
        }
    }
    /* kept: a few a frame, those not kept first, then one kept cell again in turn (a pass the renderer left out, its
     * pipeline not ready, does not stay) */
    int captures = 0;
    const int again = planned && p->keep_frame % KEEP_AGAIN == 0 ? (int)(p->keep_frame / KEEP_AGAIN % (unsigned)planned) : -1;
    for (int pass = 0; pass < 2 && can && keep_on && live_ok; pass++)
        for (int q = pass ? again : 0; q >= 0 && q < planned && captures < CAPTURES; q = pass ? -1 : q + 1) {
            struct cellplan *pl = &plan[q];
            mpick_kept *kp = &p->kept[pl->i];
            if (!pl->rest || !pl->bytes)
                continue;
            const int same = kp->ok && pl->bytes == kp->bytes && pl->key == kp->key && !memcmp(pl->rect, kp->rect, sizeof pl->rect);
            if (pass == 0 ? same : !same)
                continue;
            if (pl->bytes != kp->bytes) {
                menu_gx_key_free(kp->black), menu_gx_key_free(kp->white);
                kp->black = menu_gx_key_new(pl->bytes), kp->white = menu_gx_key_new(pl->bytes);
                kp->bytes = kp->black && kp->white ? pl->bytes : 0, kp->ok = 0;
                if (!kp->bytes)
                    continue;
            }
            m2_group(c->x, 1, 1);
            if (garage_grid_capture(pl->machine, m2_x_efb(pl->cx - pl->h), m2_y_efb(pl->cy - pl->h),
                                    m2_x_efb(pl->cx + pl->h), m2_y_efb(pl->cy + pl->h), pl->spin, pl->dark, 0, pl->rect,
                                    kp->black, kp->white)) {
                kp->key = pl->key;
                memcpy(kp->rect, pl->rect, sizeof pl->rect);
                kp->ok = 1, kp->made++;
                captures++;
            }
        }
    if (can)
        p->keep_frame++;
    for (int q = 0; q < planned; q++) {      /* laid: each kept one over what is under it, in the grid's order */
        struct cellplan *pl = &plan[q];
        const mpick_kept *kp = &p->kept[pl->i];
        if (pl->rest && kp->ok && pl->bytes == kp->bytes && pl->key == kp->key && !memcmp(pl->rect, kp->rect, sizeof pl->rect)) {
            memcpy(lay_rect[lays], pl->rect, sizeof pl->rect);
            lay_black[lays] = kp->black, lay_white[lays++] = kp->white;
            pl->laid = 1, laid_now[pl->i] = 1;
        }
    }
    /* the outlines, under the machines (each covers its own inside): a kept cell's from its pair, a live one's from a
     * pair drawn now with its turn (its pictures between turn with it) */
    int lives = 0;
    for (int q = 0; q < planned; q++) {
        struct cellplan *pl = &plan[q];
        const int at = top * C + pl->i;
        const uint32_t col = edge_colour(at, sel, sk, cur, p->focused, fk, pl->a);
        if (!col || menu_gx_mask_pass)
            continue;
        mpick_kept *kp = &p->kept[pl->i];
        if (pl->laid) {
            if (menu_gx_edge_kept(&kp->edge, kp->rect, kp->black, kp->white, edge_id(now, kp->key + kp->made), 0))
                menu_gx_edge_lay(&kp->edge, col), edged[pl->i] = 1;
        } else if (can && live_ok && lives < 2 && pl->bytes) {
            struct live_edge *L = &s_live[lives++];
            if (L->cap < pl->bytes) {          /* (room for twice: the opening's fold grows the box a frame at a time) */
                menu_gx_key_free(L->black), menu_gx_key_free(L->white);
                L->black = menu_gx_key_new(2 * pl->bytes), L->white = menu_gx_key_new(2 * pl->bytes);
                L->cap = L->black && L->white ? 2 * pl->bytes : 0;
                if (!L->cap)
                    continue;
            }
            m2_group(c->x, fold, 1);
            if (garage_grid_capture(pl->machine, m2_x_efb(pl->cx - pl->h), m2_y_efb(pl->cy - pl->h),
                                    m2_x_efb(pl->cx + pl->h), m2_y_efb(pl->cy + pl->h), pl->spin, pl->dark,
                                    pl->turning, pl->rect, L->black, L->white) &&
                menu_gx_edge_kept(&L->edge, pl->rect, L->black, L->white, 0, 1))
                menu_gx_edge_lay(&L->edge, col);
        }
    }
    menu_gx_lay_kept(lays, (const uint32_t (*)[4])lay_rect, lay_black, lay_white);
    /* the live scene's region: the boxes of the cells drawn live (GARAGE_GRID_KEEP=0: the whole grid's) */
    float reg[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    int to_draw = 0;
    m2_group(c->x, fold, 1);
    for (int q = 0; q < planned; q++)
        if (!plan[q].laid) {
            const struct cellplan *pl = &plan[q];
            reg[0] = fminf(reg[0], m2_x_efb(pl->cx - pl->h)), reg[1] = fminf(reg[1], m2_y_efb(pl->cy - pl->h));
            reg[2] = fmaxf(reg[2], m2_x_efb(pl->cx + pl->h)), reg[3] = fmaxf(reg[3], m2_y_efb(pl->cy + pl->h));
            to_draw++;
        }
    const int live = can && live_ok && to_draw && garage_grid_begin(reg[0], reg[1], reg[2], reg[3]);
    float fade[MPICK_CELLS][5];
    int fades = 0;
    {   /* high refresh: the turning ones' speeds now (degrees a second), for the pictures between (garage_grid_host) */
        const double t = now - p->turn_t0;
        const float b0 = p->turn_was * (1 - ease(clamp01((float)t / 0.25f)));
        const float b1 = p->turn_was * (1 - ease(clamp01((float)(t + 1.0 / 60) / 0.25f)));
        garage_grid_turns(turning_focus ? 60.0f : 0.0f, p->turn_from >= 0 && p->turn_from != cur ? (b1 - b0) * 60.0f : 0.0f);
    }
    for (int q = 0; q < planned && live; q++) {
        struct cellplan *pl = &plan[q];
        if (pl->laid)
            continue;
        m2_group(c->x, fold, 1);
        if (pl->a < 0.996f) {
            fade[fades][0] = m2_x_efb(pl->cx - pl->hs), fade[fades][1] = m2_y_efb(pl->cy - pl->hs);
            fade[fades][2] = m2_x_efb(pl->cx + pl->hs), fade[fades][3] = m2_y_efb(pl->cy + pl->hs), fade[fades][4] = pl->a;
            fades++;
        }
        garage_grid_cell(pl->machine, m2_x_efb(pl->cx - pl->h), m2_y_efb(pl->cy - pl->h), m2_x_efb(pl->cx + pl->h),
                         m2_y_efb(pl->cy + pl->h), pl->spin, pl->dark, pl->turning);
    }
    if (live)
        garage_grid_end((const float (*)[5])fade, fades);
    garage_grid_room(0, 0, 0, 0);
    static int keep_log = -1;
    if (keep_log < 0)
        keep_log = getenv("GARAGE_GRID_KEEP_LOG") != NULL;
    if (keep_log && can && p->keep_frame % 60 == 1) {
        int nl = 0, nr = 0;
        for (int q = 0; q < planned; q++)
            nl += plan[q].laid, nr += plan[q].rest;
        fprintf(stderr, "garage: the machine picker's cells: %d planned, %d at rest, %d laid, live %d\n", planned, nr, nl, live);
    }
    /* each cell's still (customs; the stock ones when they cannot be drawn live), "+ NEW", the frames. The driver's tree:
     * the grid's cells by key (a stock machine by its number, a custom by its place in garage-builds.json, "+ NEW") */
    mt_push("grid", MT_LIST, NULL, 0, MT_IF(p->focused, MT_FOCUSED));
    mt_list(n, top * C);
    for (int r = 0; r < R; r++) {
        const float k = ease((float)((now - p->shelf_t0 - (opt_reduced() ? 0 : r * STAG)) / SLIDE_T));   /* (reduced motion: the rows together) */
        const float dx = (1 - k) * 90.0f * (float)p->shelf_dir;
        m2_group(c->x, fold, alpha * k);
        for (int q = 0; q < C; q++) {
            const int i = (top + r) * C + q;
            if (i >= n)
                break;
            const float x0 = c->x + q * c->cell_w + dx, y0 = c->y + r * c->cell_h;
            const float cx = x0 + c->cell_w / 2, cy = y0 + c->cell_h / 2;
            const float f = i == cur && turning_focus ? fk : i == p->cell_from ? 1 - fk : 0, h = half * (1 + (FOCUS_GROW - 1) * f);
            const entry *e = cell[i];
            if (!e) {                          /* CUSTOM's "+ NEW" */
                const uint32_t col = i == cur && p->focused ? GREEN : WHITE;
                const float a = 18 * (1 + 0.1f * f), t = 4, py = cy - 14;
                m2_rrect(cx - a, py - t, cx + a, py + t, t, col);
                m2_rrect(cx - t, py - a, cx + t, py + a, t, col);
                m2_tx(cx, cy + 26, MENU_UI, "NEW", 28, 2, col);
            } else if (!e->b.custom && (live || laid_now[r * C + q] || (can && keep_on && !to_draw) || measuring)) {
                /* (drawn live or laid above; or about to be, once measured) */
            } else {
                double t0 = 0;
                const int im = mpick_thumb(&e->b, &t0);
                const float in = im ? clamp01((float)(now - t0) / FADE_T) : 0;
                static const float inner[4] = {2.0f / 128, 2.0f / 128, 126.0f / 128, 126.0f / 128};
                const int dark = progress_build_locked(&e->b) || !mpick_may_pick(p, &e->b);
                if (in > 0 && !menu_gx_mask_pass) {
                    const float ex0 = m2_x_efb(cx - h), ey0 = m2_y_efb(cy - h), ex1 = m2_x_efb(cx + h), ey1 = m2_y_efb(cy + h);
                    const uint32_t col = edge_colour(i, sel, sk, cur, p->focused, fk, ease(in) * alpha * k);
                    uint32_t er[4];
                    mpick_kept *kp = &p->kept[r * C + q];
                    if (col && menu_gx_rect_exact(ex0 - EDGE_ROOM, ey0 - EDGE_ROOM, ex1 + EDGE_ROOM, ey1 + EDGE_ROOM, er) &&
                        menu_gx_edge_image(&kp->edge, er, ex0, ey0, ex1, ey1, im, inner,
                                           edge_id(now, (uint32_t)im * 2654435761u ^ (uint32_t)(t0 * 1000.0)), 0))
                        menu_gx_edge_lay(&kp->edge, col), edged[r * C + q] = 1;
                    menu_gx_image_rect(ex0, ey0, ex1, ey1, im, inner,
                                       ((dark ? 0x24282400u : 0xFFFFFF00u) | (uint32_t)(255 * ease(in) * alpha * k)));
                }
            }
            m2_hit(H + H_CELL + r * C + q, x0, y0, x0 + c->cell_w, y0 + c->cell_h);
            mt_node(!e ? "new" : e->b.custom ? mt_k("custom_%d", e->file) : mt_k("machine_%d", e->b.machine), MT_ITEM,
                    e ? e->label : "NEW", H + H_CELL + r * C + q,
                    MT_IF(i == cur && p->focused, MT_FOCUSED) | MT_IF(i == sel, MT_SELECTED) |
                        MT_IF(e && (progress_build_locked(&e->b) || !mpick_may_pick(p, &e->b)), MT_DISABLED),
                    NULL);
        }
    }
    mt_pop();
    free(cell);
    for (int k = 0; k < MPICK_CELLS && !menu_gx_mask_pass; k++)   /* (an outline no cell shows now: let go) */
        if (!edged[k] && p->kept[k].edge.mask)
            menu_gx_edge_free(&p->kept[k].edge);
    m2_group(0, 1, 1);
}

/* ---- the racer's rule for a machine picked ---- */
void mpick_use(const garage_build *pick, garage_build *out)
{
    garage_build c = *pick, e;
    garage_get(&e);
    if (!c.custom) {                       /* a stock machine keeps the edited setting, its own look when it is the same
                                            * (another machine comes in its own colour: its cell's build has it) */
        if (!e.custom && e.machine == c.machine)
            c.stock_colour = e.stock_colour, c.stock_paint = e.stock_paint;
        c.setting = e.setting;
    }
    c.trail = e.trail;
    garage_set(&c);
    if (out)
        *out = c;
}

/* ---- the sheet ---- */
enum { SH_HINT = MPICK_HITS, SH_LOOK = MPICK_HITS + 8 };   /* + slot; Y, X, then a colour's dot each */
void mpick_sheet_open(mpick_sheet *s, const char *title, const garage_build *on, int (*offered)(int), int hit_base,
                      double now)
{
    s->open = 1, s->t0 = now, s->title = title, s->hit_base = hit_base, s->click = 0, s->extra = NULL, s->own_hints = 0;
    s->dot_click = 0;
    s->all = offered != NULL;
    mpick_cfg c;
    memset(&c, 0, sizeof c);
    c.cols = 6, c.rows = 7, c.cell_w = 137, c.cell_h = 82, c.gap = 14;
    c.x = 72, c.y = 238, c.shelf_y = 168;
    c.shelves = MPICK_ALL_SHELVES, c.no_new = 1, c.offered = offered, c.hit_base = hit_base;
    mpick_open(&s->p, &c, on, now);
    garage_build e;
    garage_get(&e);
    mpick_chosen(&s->p, &e);
}
int mpick_sheet_update(mpick_sheet *s, double now, uint32_t pr)
{
    if (!s->open)
        return MPICK_SHEET_STAY;
    pr |= (uint32_t)s->click, s->click = 0;
    const int dot = s->dot_click - 1;
    s->dot_click = 0;
    if (pr & MENU_BTN_BACK)
        return MPICK_SHEET_CLOSED;
    if ((pr & MPICK_SHEET_EXTRA_BTN) && s->extra)
        return MPICK_SHEET_EXTRA;
    if (dot >= 0 || (pr & (MENU_BTN_X | MENU_BTN_Y))) {
        /* the focused machine's colour: X the next, Y the one before (round its four stock colours and its own
         * paint), a dot clicked that one; a custom, or a machine that may not be picked, has none to step */
        const garage_build *f = mpick_focus(&s->p, NULL);
        if (f && !f->custom && mpick_may_pick(&s->p, f)) {
            const int m = f->machine, n = mpick_look_count(m), i = mpick_look_index(m);
            const int to = dot >= 0 ? dot : (i + ((pr & MENU_BTN_X) ? 1 : n - 1)) % n;
            if (mpick_look_set(m, to))
                return MPICK_SHEET_LOOK;
        }
        return MPICK_SHEET_STAY;
    }
    if ((pr & MENU_BTN_Z) && s->all) {
        const int focus_was = s->p.cell[MPICK_STOCK];
        const garage_build *f = mpick_focus(&s->p, NULL);
        const garage_build keep = f ? *f : (garage_build){0};
        s->p.cfg.show_all = !s->p.cfg.show_all;
        mpick_cfg c = s->p.cfg;
        mpick_open(&s->p, &c, f ? &keep : NULL, now);   /* (the focus stays on its machine) */
        (void)focus_was;
        garage_build e;
        garage_get(&e);
        mpick_chosen(&s->p, &e);
        return MPICK_SHEET_STAY;
    }
    const int r = mpick_input(&s->p, now, pr & ~(uint32_t)(MENU_BTN_Y | MENU_BTN_Z | MENU_BTN_X));
    return r == MPICK_PICKED ? MPICK_SHEET_PICKED : MPICK_SHEET_STAY;
}
static float sheet_hint(mpick_sheet *s, float x, int right, unsigned action, const char *word, int big, int slot, float a)
{
    const float size = big ? 46 : 30;
    const int face = big ? MENU_DISPLAY : MENU_UI;
    const float cap = menu_label_cap(face, size), gap = menu_button_glyph_gap(cap);
    const unsigned glyph = menu_hint_glyph(action);   /* (a chat style's pointer: the click where the key no longer acts) */
    const float kw = menu_button_glyph_width(glyph, cap), ww = m2_tw(face, word, size), total = kw + gap + ww;
    const float x0 = right ? x - total : x, y = 1020;
    menu_button_glyph(glyph, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, face, word, size, 0, WHITE);
    s->hint_btn[slot] = action;
    m2_hit(s->hit_base + SH_HINT + slot, x0 - 6, y - 32, x0 + total + 6, y + 32);
    mt_node(menu_hint_key(action), MT_BUTTON, word, s->hit_base + SH_HINT + slot, 0, menu_glyph_said(glyph));
    return right ? x0 - 40 : x0 + total + 48;
}
static void sheet_draw(mpick_sheet *s, double now, float appear, float scrim);
void mpick_sheet_draw(mpick_sheet *s, double now, float appear, float scrim)
{
    if (!s->open || appear < 0.004f)
        return;
    /* the driver's tree: the sheet is PAGE/machines (the page that opened it: practice, lobby, race), its picker's
     * shelves and grid under it as the Garage's, the focused machine's block (info) and the buttons (hints) */
    mt_push("machines", MT_DIALOG, s->title, 0, MT_OPEN);
    sheet_draw(s, now, appear, scrim);
    mt_pop();
}
static void sheet_draw(mpick_sheet *s, double now, float appear, float scrim)
{
    const float W = m2_width();
    const float a = appear;
    if (scrim > 0) {
        m2_group(0, 1, 1);
        m2_rrect(-20, -20, W + 20, 1100, 0, 0x00000000u | (uint32_t)(255 * scrim * a));
    }
    m2_group(0, 1, a);
    if (s->title)
        m2_tx(72, 84, MENU_DISPLAY, s->title, 70, 0, WHITE);
    mpick_draw(&s->p, now, 1, a, 1);
    mpick_info_draw(&s->p, 76, 852, s->hit_base + SH_LOOK, now, a);
    m2_group(0, 1, a);
    memset(s->hint_btn, 0, sizeof s->hint_btn);
    mt_push("hints", MT_LIST, NULL, 0, 0);
    float x = 76;
    if (s->extra)
        x = sheet_hint(s, x, 0, MPICK_SHEET_EXTRA_BTN, s->extra, 1, 0, a);
    sheet_hint(s, x, 0, MENU_BTN_BACK, "BACK", 1, 1, a);
    float xr = W - 52;
    if (s->own_hints) {
        mt_pop();
        m2_group(0, 1, 1);
        return;
    }
    xr = sheet_hint(s, xr, 1, MENU_BTN_L | MENU_BTN_R, "Shelf", 0, 2, a);
    if (s->all)
        xr = sheet_hint(s, xr, 1, MENU_BTN_Z, s->p.cfg.show_all ? "Offered only" : "All 41", 0, 3, a);
    sheet_hint(s, xr, 1, MENU_BTN_OK, "Choose", 0, 4, a);
    mt_pop();
    m2_group(0, 1, 1);
}
int mpick_sheet_hover(mpick_sheet *s, int id, int apply, double now)
{
    if (!s->open || id < s->hit_base || id >= s->hit_base + MPICK_SHEET_HITS)
        return 0;
    if (id >= s->hit_base + SH_HINT)
        return 1;
    mpick_hover(&s->p, id, apply, now);
    return 1;
}
int mpick_sheet_click(mpick_sheet *s, int id, uint32_t button, double now)
{
    if (!s->open || id < s->hit_base || id >= s->hit_base + MPICK_SHEET_HITS)
        return 0;
    const int k = id - s->hit_base - SH_HINT, look = id - s->hit_base - SH_LOOK;
    if (look >= 0) {                       /* Y, X, a colour's dot */
        if (button == MENU_BTN_OK && look < 2)
            s->click |= look ? MENU_BTN_X : MENU_BTN_Y;
        else if (button == MENU_BTN_OK)
            s->dot_click = look - 2 + 1;
        return 1;
    }
    if (k >= 0) {
        if (button == MENU_BTN_OK && k < 6)
            s->click |= (int)s->hint_btn[k];
        return 1;
    }
    s->click |= (int)mpick_click(&s->p, id, button, now);
    return 1;
}
