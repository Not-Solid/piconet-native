/* menu_garage_import.c: the EMBLEM station's import screens, FILES and PICTURE (menu_garage_import.h; README.md
 * "Emblems: imports"). The work is menu_emblem_import.c's; this is its look and its buttons.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_internal.h"
#include "menu.h"
#include "menu_tune.h"
#include "menu_2d.h"
#include "menu_gx.h"
#include "menu_glyph.h"
#include "menu_setrow.h"
#include "menu_ui.h"
#include "menu_emblem_import.h"
#include "menu_garage_import.h"
#include "menu_tree.h"

#define WHITE TC(MENU_WHITE)
#define DIM TC(MENU_DIM)
#define GREEN TC(MENU_ACCENT)
#define BLACK TC(MENU_BLACK)
#define CELL 0x141614F0u
#define VIEW_MAX 512                       /* the square's view: the picture kept at most this large */

/* the pointer's ids (menu_garage_import.h), from the station's base */
enum { G_FOLDER = 0x00, G_CELL = 0x08, G_VIEW = 0x20, G_RESULT, G_ROW = 0x40, G_SAVE = 0xF0 };
static int s_hit_base = -1;
void gimp_hits(int base) { s_hit_base = base; }
static void hit(int k, float x0, float y0, float x1, float y1)
{
    if (s_hit_base >= 0)
        m2_hit(s_hit_base + k, x0, y0, x1, y1);
}

/* ---- FILES ---- */
enum { F_COLS = 5, F_ROWS = 2 };
static struct {
    int folder, pick, top;
    int free_scroll;                       /* the wheel moved the rows: the focus is not brought into view */
    double t;
} F;

void gimp_files_open(double now)
{
    F.t = now, F.pick = 0, F.top = 0, F.free_scroll = 0;
    eimp_list_refresh();
}

int gimp_files_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    (void)held;
    F.t = now;
    const eimp_entry *at;
    int n;
    eimp_list(F.folder, &at, &n);
    const uint32_t mv = pr | repeat;
    if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        F.folder = (F.folder + ((pr & MENU_BTN_R) ? 1 : EIMP_LIST_FOLDERS - 1)) % EIMP_LIST_FOLDERS;
        F.pick = 0, F.top = 0, F.free_scroll = 0;
        return GIMP_STAY;
    }
    if (n > 0) {
        const int was = F.pick;
        if ((mv & MENU_BTN_LEFT) && F.pick > 0)
            F.pick--;
        else if ((mv & MENU_BTN_RIGHT) && F.pick < n - 1)
            F.pick++;
        else if ((mv & MENU_BTN_UP) && F.pick >= F_COLS)
            F.pick -= F_COLS;
        else if ((mv & MENU_BTN_DOWN) && F.pick + F_COLS < n)
            F.pick += F_COLS;
        if (F.pick >= n)
            F.pick = n - 1;
        if (F.pick != was)
            F.free_scroll = 0;
        const int row = F.pick / F_COLS;
        if (F.free_scroll)
            ;                                  /* (the wheel's rows stay until the focus moves) */
        else if (row < F.top)
            F.top = row;
        else if (row >= F.top + F_ROWS)
            F.top = row - F_ROWS + 1;
    }
    if ((pr & MENU_BTN_OK) && n > 0 && !eimp_busy())
        eimp_offer_path(at[F.pick].path, "list");
    else if (pr & MENU_BTN_Y) {
        if (eimp_browse() != 0)
            fprintf(stderr, "emblem: Browse: no open dialog on this system\n");
    } else if (pr & MENU_BTN_BACK) {
        eimp_list_close();
        return GIMP_BACK;
    }
    return GIMP_STAY;
}

static void image_box(int im, float x0, float y0, float x1, float y1, float a)
{
    if (!im || menu_gx_mask_pass)
        return;
    static const float uv[4] = {0, 0, 1, 1};
    menu_gx_image_rect(m2_x_efb(x0), m2_y_efb(y0), m2_x_efb(x1), m2_y_efb(y1), im, uv,
                       0xFFFFFF00u | (uint32_t)(255 * (a < 0 ? 0 : a > 1 ? 1 : a)));
}
static void checker(float x0, float y0, float s, int n, float a)
{
    m2_checker(x0, y0, x0 + s, y0 + s, n, 0x2A2C2A00u | (uint32_t)(255 * a), 0x1A1C1A00u | (uint32_t)(255 * a));
}
/* a text cut to a width (an ellipsis at its end) */
static void fit_text(char *s, int face, float size, float w)
{
    size_t n = strlen(s);
    if (m2_tw(face, s, size) <= w)
        return;
    while (n > 1) {
        n--;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
            n--;
        char t[200];
        snprintf(t, sizeof t, "%.*s\xE2\x80\xA6", (int)n, s);
        if (m2_tw(face, t, size) <= w) {
            snprintf(s, 200, "%s", t);
            return;
        }
    }
}

void gimp_files_draw(double now, float x0, float y0, float x1, float y1, float a)
{
    (void)now;
    m2_tx(x0 + 24, y0 + 40, MENU_DISPLAY, "IMPORT", 36, 0, WHITE);
    m2_tx(x0 + 40 + m2_tw(MENU_DISPLAY, "IMPORT", 36), y0 + 40, MENU_UI, "A picture or an F-Zero GX file", 28, 0, DIM);
    float tx = x0 + 24;
    /* the driver's tree: under garage/emblem: folders/ (import, emblems), files/ (a file by its name: file_NAME) */
    static const char *const folder_key[2] = {"import", "emblems"};
    mt_push("folders", MT_LIST, NULL, 0, 0);
    for (int k = 0; k < EIMP_LIST_FOLDERS; k++) {
        const char *w = eimp_list_word(k);
        const float ww = m2_tw(MENU_DISPLAY, w, 30);
        m2_tx(tx, y0 + 108, MENU_DISPLAY, w, 30, 0, k == F.folder ? WHITE : DIM);
        hit(G_FOLDER + k, tx - 20, y0 + 78, tx + ww + 20, y0 + 140);   /* (the gaps halved) */
        mt_node(k < 2 ? folder_key[k] : mt_k("folder_%d", k), MT_TAB, w, s_hit_base >= 0 ? s_hit_base + G_FOLDER + k : 0,
                MT_IF(k == F.folder, MT_SELECTED), NULL);
        if (k == F.folder)
            m2_rrect(tx, y0 + 130, tx + ww, y0 + 135, 2, WHITE);
        tx += ww + 40;
    }
    mt_pop();
    const eimp_entry *at;
    int n;
    const int read = eimp_list(F.folder, &at, &n);
    /* from the bottom: the notice's bar (the station's, y1 - 52), the hint, the chosen file's name; the grid above */
    const float hy = y1 - 76, ny = y1 - 118, gy = y0 + 160, gap = 12;
    const float cw = fminf(fminf((x1 - x0 - 48 - gap * (F_COLS - 1)) / F_COLS, (ny - 36 - gy - gap * (F_ROWS - 1)) / F_ROWS),
                           104.0f);
    mt_push("files", MT_LIST, NULL, 0, MT_IF(!read, MT_BUSY) | MT_FOCUSED);
    mt_list(read ? n : 0, F.top * F_COLS);
    if (!read)
        m2_tx(x0 + 24, gy + 50, MENU_UI, "Looking\xE2\x80\xA6", 28, 0, DIM);
    else if (n == 0)
        m2_tx(x0 + 24, gy + 50, MENU_UI, "No PNG, JPG or .gci files here", 28, 0, DIM);
    if (!read || n == 0)
        mt_node("empty", MT_TEXT, !read ? "Looking\xE2\x80\xA6" : "No PNG, JPG or .gci files here", 0, 0, NULL);
    for (int r = 0; r < F_ROWS; r++)
        for (int c = 0; c < F_COLS; c++) {
            const int i = (F.top + r) * F_COLS + c;
            if (i >= n)
                break;
            const float cx0 = x0 + 24 + c * (cw + gap), cy0 = gy + r * (cw + gap);
            m2_rrect(cx0, cy0, cx0 + cw, cy0 + cw, 6, CELL);
            hit(G_CELL + r * F_COLS + c, cx0, cy0, cx0 + cw, cy0 + cw);
            checker(cx0 + 6, cy0 + 6, cw - 12, 4, a * 0.6f);
            image_box(eimp_list_thumb(F.folder, i), cx0 + 6, cy0 + 6, cx0 + cw - 6, cy0 + cw - 6, a);
            const char *badge = at[i].bad ? "?" : at[i].kind == EIMP_KIND_GARAGE ? "GARAGE" : at[i].kind == EIMP_KIND_EMBLEM
                                                                                                ? "EMBLEM" : NULL;
            if (badge) {
                const float bw = m2_tw(MENU_UI, badge, 20) + 12;
                m2_rrect(cx0 + 4, cy0 + cw - 28, cx0 + 4 + bw, cy0 + cw - 4, 4, 0x000000C0u);
                m2_tx(cx0 + 10, cy0 + cw - 16, MENU_UI, badge, 28, 0, WHITE);
            }
            if (i == F.pick)                   /* (Direction D: the focus white) */
                m2_ring(cx0 - 3, cy0 - 3, cx0 + cw + 3, cy0 + cw + 3, 8, 4, WHITE);
            mt_node(mt_kid("file_", at[i].name), MT_ITEM, at[i].name, s_hit_base >= 0 ? s_hit_base + G_CELL + r * F_COLS + c : 0,
                    MT_IF(i == F.pick, MT_FOCUSED) | MT_IF(at[i].bad, MT_DISABLED), badge);
        }
    mt_pop();
    /* (rows below the grid, a bar's worth: more are there) */
    if (n > (F.top + F_ROWS) * F_COLS)
        m2_tx(x1 - 24, gy + F_ROWS * (cw + gap) - 2, MENU_UI, "\xE2\x96\xBC", 28, 1, DIM);
    if (n > 0) {
        char name[200], line[48];
        snprintf(name, sizeof name, "%s", at[F.pick].name);
        snprintf(line, sizeof line, "%d of %d", F.pick + 1, n);
        fit_text(name, MENU_UI, 28, x1 - x0 - 72 - m2_tw(MENU_UI, line, 28));
        m2_tx(x0 + 24, ny, MENU_UI, name, 28, 0, WHITE);
        m2_tx(x1 - 24, ny, MENU_UI, line, 28, 1, DIM);
    }
    if (eimp_busy())
        m2_tx(x0 + 24, hy, MENU_UI, "Opening\xE2\x80\xA6", 28, 0, GREEN);
    else
        m2_tx(x0 + 24, hy, MENU_UI, "Or paste a picture (Ctrl+V), or drop files on the window", 28, 0, DIM);
}

int gimp_files_hints(uint32_t *buttons, const char **words, int max)
{
    int n = 0;
#define H(b, w) do { if (n < max) buttons[n] = (b), words[n] = (w), n++; } while (0)
    H(MENU_BTN_OK, "Open");
    H(MENU_BTN_Y, "Browse\xE2\x80\xA6");
    H(MENU_BTN_L | MENU_BTN_R, "Folder");
    H(MENU_BTN_BACK, "Back");
#undef H
    return n;
}

/* a FILES cell's file: its index in the folder's list, -1 none */
static int file_at(int k)
{
    const eimp_entry *at;
    int n;
    eimp_list(F.folder, &at, &n);
    const int i = (F.top + (k - G_CELL) / F_COLS) * F_COLS + (k - G_CELL) % F_COLS;
    return k >= G_CELL && k < G_CELL + F_COLS * F_ROWS && i < n ? i : -1;
}
int gimp_files_hover(int k, int apply)
{
    if (k >= G_FOLDER && k < G_FOLDER + EIMP_LIST_FOLDERS)
        return 1;
    const int i = file_at(k);
    if (i >= 0 && apply)
        F.pick = i;
    return i >= 0;
}
uint32_t gimp_files_click(int k, uint32_t button)
{
    const int wheel = button != MENU_BTN_OK, up = button == MENU_BTN_RIGHT;
    if (k >= G_FOLDER && k < G_FOLDER + EIMP_LIST_FOLDERS) {
        if (wheel)
            return up ? MENU_BTN_L : MENU_BTN_R;
        if (F.folder != k - G_FOLDER)
            F.folder = k - G_FOLDER, F.pick = 0, F.top = 0, F.free_scroll = 0;
        return 0;
    }
    if (k < G_CELL || k >= G_CELL + F_COLS * F_ROWS)
        return 0;
    if (wheel) {                               /* a row up or down, when the folder has more than it shows */
        const eimp_entry *at;
        int n;
        eimp_list(F.folder, &at, &n);
        const int rows = (n + F_COLS - 1) / F_COLS, most = rows > F_ROWS ? rows - F_ROWS : 0, t = F.top + (up ? -1 : 1);
        F.top = t < 0 ? 0 : t > most ? most : t, F.free_scroll = 1;
        return 0;
    }
    const int i = file_at(k);
    if (i < 0)
        return 0;
    if (i == F.pick)
        return MENU_BTN_OK;
    F.pick = i;
    return 0;
}

/* ---- PICTURE ---- */
/* the rows (emblem-flow step 12, mockup E4): STYLE in the player's words for the shrink and dithering (LOGO: smooth,
 * no dithering; PHOTO: smooth, dithered; PIXEL ART: each pixel, nearest), BACKGROUND KEEP / REMOVE, NAME the file's */
enum { R_FRAME, R_STYLE, R_BG, R_TOL, R_BRIGHT, R_CONTRAST, R_ERASER, R_NAME, ROWS };
enum { M_ROWS, M_MOVE, M_ERASE, M_NAME };
static const char *const s_row_word[ROWS] = {"FRAME", "STYLE", "BACKGROUND", "TOLERANCE", "BRIGHTNESS", "CONTRAST",
                                             "ERASER", "NAME"};
static const char *const s_style[3] = {"LOGO", "PHOTO", "PIXEL ART"};
static const char *const s_style_says[3] = {"Flat colours, sharp edges", "Smooth shading, dithered",
                                            "Each pixel kept as it is"};
static const char *const s_bg[2] = {"KEEP", "REMOVE"};
static const int s_brush[3] = {1, 3, 5};
static struct {
    int has;
    eimp_src src;
    eimp_opts o;
    int row, mode, brush;
    int ex, ey, held_x, held_y, erasing;
    int held_pan, held_zoom;
    uint8_t pic[EMBLEM_BYTES], shown[64 * 64 * 4];
    uint32_t changes, made;                /* settings changed; the result made at */
    menu_gx_image view, res;
    int view_w, view_h;
    uint32_t res_at;
    /* the pointer: what it drags (G_VIEW, G_RESULT, a slider's G_ROW + its row; 0 none) and its last place; the
     * view's scale (1080ths a picture pixel), the result's place, the rows' bars as drawn */
    int drag;
    float px, py;
    int ptr_ok;
    float view_k, res_x0, res_y0, res_t;
    msr_drawn bar[ROWS];
    mui_field name;
    mui_osk osk;
    double t;
} P;
static int style_of(void) { return P.o.pixel ? 2 : P.o.dither ? 1 : 0; }
static void style_set(int v)
{
    P.o.pixel = v == 2, P.o.dither = v == 1;
    P.changes++;
}
const char *gimp_name(void)
{
    static char t[MUI_FIELD_BYTES];
    mui_field_trimmed(&P.name, t);
    return t;
}
static void name_end(void)
{
    mui_osk_close(&P.osk);
    if (mui_focused() == &P.name)
        mui_focus(NULL);
    P.mode = M_ROWS;
}

void gimp_close(void)
{
    if (P.view)
        menu_gx_image_free(P.view), P.view = 0;
    if (P.res)
        menu_gx_image_free(P.res), P.res = 0;
    if (P.has)
        eimp_src_free(&P.src), P.has = 0;
    if (P.mode == M_NAME)
        name_end();
}

int gimp_open(double now)
{
    eimp_src s;
    if (eimp_picture_take(&s) != 0)
        return -1;
    gimp_close();
    P.src = s, P.has = 1, P.t = now;
    eimp_opts_default(&P.src, &P.o);
    P.row = R_STYLE, P.mode = M_ROWS, P.brush = 1, P.ex = P.ey = 32, P.drag = 0, P.view_k = 0, P.res_t = 0;
    {                                          /* NAME: the file's, without its kind */
        char stem[96];
        snprintf(stem, sizeof stem, "%s", P.src.name);
        char *dot = strrchr(stem, '.');
        if (dot && dot != stem)
            *dot = 0;
        mui_field_init(&P.name, MUI_FIELD_PLAIN, 40, "Name");
        mui_field_set(&P.name, stem);
        P.osk.no_hints = 1;
    }
    P.changes++;
    /* the square's view: the picture at most VIEW_MAX on its longer side */
    int vw = P.src.w, vh = P.src.h;
    if (vw > VIEW_MAX || vh > VIEW_MAX) {
        if (vw >= vh)
            vh = (int)((long long)vh * VIEW_MAX / vw), vw = VIEW_MAX;
        else
            vw = (int)((long long)vw * VIEW_MAX / vh), vh = VIEW_MAX;
        vw = vw < 1 ? 1 : vw, vh = vh < 1 ? 1 : vh;
    }
    uint8_t *v = vw == P.src.w && vh == P.src.h ? P.src.rgba : malloc((size_t)vw * vh * 4);
    if (v && v != P.src.rgba)
        eimp_shrink(P.src.rgba, P.src.w, P.src.h, v, vw, vh);
    P.view = v ? menu_gx_image_new(vw, vh, MENU_GX_RGBA8, P.o.pixel ? MENU_GX_NEAREST : 0) : 0;
    if (P.view)
        menu_gx_image_write(P.view, 0, 0, vw, vh, v, vw * 4);
    if (v != P.src.rgba)
        free(v);
    P.view_w = vw, P.view_h = vh;
    fprintf(stderr, "emblem: import screen: %s, %d x %d (%s)\n", P.src.name, P.src.file_w, P.src.file_h,
            P.src.alpha ? "with alpha" : "no alpha");
    return 0;
}

static void make(void)
{
    if (!P.has || P.made == P.changes)
        return;
    eimp_render(&P.src, &P.o, P.pic, P.shown);
    P.made = P.changes;
}

const uint8_t *gimp_result(uint32_t *changes)
{
    if (!P.has)
        return NULL;
    make();
    *changes = P.made;
    return P.pic;
}

static int row_shown(int r)
{
    if (r == R_BG)
        return !P.src.alpha;
    if (r == R_TOL)
        return !P.src.alpha && P.o.remove_bg;
    return 1;
}

static float zoom_amount(void)
{
    const float zmin = eimp_zoom_min(&P.src);
    return zmin >= EIMP_ZOOM_MAX ? 0 : logf(P.o.zoom / zmin) / logf(EIMP_ZOOM_MAX / zmin);
}

static void look(int r, msr_look *lk)
{
    memset(lk, 0, sizeof *lk);
    switch (r) {
    case R_FRAME:
        lk->kind = MSR_SLIDER, lk->amount = zoom_amount();
        if (P.o.zoom <= eimp_zoom_min(&P.src) * 1.001f)
            snprintf(lk->value, sizeof lk->value, "Whole");
        else
            snprintf(lk->value, sizeof lk->value, "\xC3\x97%.1f", P.o.zoom);
        lk->first = lk->amount <= 0.001f, lk->last = lk->amount >= 0.999f;
        break;
    case R_STYLE: {
        const int v = style_of();
        lk->kind = MSR_CHOICE, lk->count = 3, lk->chosen = v;
        for (int i = 0; i < 3; i++)
            lk->names[i] = s_style[i];
        snprintf(lk->value, sizeof lk->value, "%s", s_style[v]);
        lk->first = v == 0, lk->last = v == 2;
        break;
    }
    case R_BG:
        lk->kind = MSR_CHOICE, lk->count = 2, lk->chosen = P.o.remove_bg, lk->names[0] = s_bg[0], lk->names[1] = s_bg[1];
        snprintf(lk->value, sizeof lk->value, "%s", s_bg[P.o.remove_bg != 0]);
        lk->first = !P.o.remove_bg, lk->last = P.o.remove_bg != 0;
        break;
    case R_NAME:
        lk->kind = MSR_STEPPER, lk->first = lk->last = 1;
        snprintf(lk->value, sizeof lk->value, "%s", mui_field_text(&P.name));
        break;
    case R_BRIGHT:
    case R_CONTRAST: {
        const int v = r == R_BRIGHT ? P.o.bright : P.o.contrast;
        lk->kind = MSR_SLIDER, lk->amount = (v + 100) / 200.0f, lk->first = v <= -100, lk->last = v >= 100;
        snprintf(lk->value, sizeof lk->value, "%+d", v);
        if (!v)
            snprintf(lk->value, sizeof lk->value, "0");
        break;
    }
    case R_TOL:
        lk->kind = MSR_SLIDER, lk->amount = P.o.tolerance / 100.0f, lk->first = P.o.tolerance <= 0, lk->last = P.o.tolerance >= 100;
        snprintf(lk->value, sizeof lk->value, "%d", P.o.tolerance);
        break;
    default: {
        int erased = 0;
        for (int i = 0; i < 64 * 64; i++)
            erased += P.o.erased[i];
        lk->kind = MSR_STEPPER, lk->first = P.brush == 0, lk->last = P.brush == 2;
        snprintf(lk->value, sizeof lk->value, "%d px brush%s", s_brush[P.brush], erased ? " (used)" : "");
        break;
    }
    }
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void step(int r, int d)
{
    switch (r) {
    case R_FRAME: P.o.zoom *= powf(2.0f, d / 8.0f); break;
    case R_STYLE: style_set(d ? clampi(style_of() + d, 0, 2) : (style_of() + 1) % 3); return;
    case R_BG: P.o.remove_bg = d < 0 ? 0 : d > 0 ? 1 : !P.o.remove_bg; break;
    case R_NAME: return;
    case R_BRIGHT: P.o.bright = clampi(P.o.bright + 5 * d, -100, 100); break;
    case R_CONTRAST: P.o.contrast = clampi(P.o.contrast + 5 * d, -100, 100); break;
    case R_TOL: P.o.tolerance = clampi(P.o.tolerance + 5 * d, 0, 100); break;
    case R_ERASER: P.brush = clampi(P.brush + d, 0, 2); return;
    }
    P.changes++;
}
/* a stepper's round at its ends (menu_setrow.h: A's next and its mirror) walked by the element through these rows */
static int src_look(void *u, int r, msr_look *out) { (void)u, look(r, out); return 1; }
static void src_step(void *u, int r, int end, int d) { (void)u, (void)end, step(r, d); }
static const msr_source s_src = {NULL, src_look, src_step, NULL};
static int round_act(int r, const msr_look *lk, const msr_act *act)
{
    if (lk->kind != MSR_STEPPER || (act->what != MSR_DO_NEXT && act->what != MSR_DO_PREV))
        return 0;
    msr_do(&s_src, r, act);
    return 1;
}

static float axis(uint8_t v)
{
    const float a = ((float)v - 128.0f) / 100.0f;
    return a < -1 ? -1 : a > 1 ? 1 : a;
}

/* the square moved by (dx, dy) of its side, zoomed by z (a factor) */
static void frame_move(float dx, float dy, float z)
{
    float x0, y0, side;
    eimp_square(&P.src, &P.o, &x0, &y0, &side);
    if (dx || dy)
        P.o.cx += dx * side, P.o.cy += dy * side;
    if (z != 1.0f)
        P.o.zoom *= z;
    if (dx || dy || z != 1.0f)
        P.changes++;
}

static int cursor_step(int n) { return n == 1 ? 1 : n < 14 ? 0 : n < 40 ? (n & 1) : n < 90 ? 1 : 2; }

static void erase_at(int cx, int cy)
{
    const int r = s_brush[P.brush] / 2;
    for (int y = cy - r; y <= cy + r; y++)
        for (int x = cx - r; x <= cx + r; x++)
            if (x >= 0 && y >= 0 && x < 64 && y < 64 && !P.o.erased[y * 64 + x])
                P.o.erased[y * 64 + x] = 1, P.changes++;
}

int gimp_update(double now, uint32_t pr, uint32_t held, uint32_t repeat, uint8_t pic[EMBLEM_BYTES])
{
    P.t = now;
    if (!P.has)
        return GIMP_BACK;
    /* anywhere: the C-stick pans the square, L / R held zoom (not while erasing: L / R the brush) */
    struct menu_pad_view pv;
    const int pad = menu_pad_raw(&pv);
    float cx = pad ? axis(pv.substick_x) : 0, cy = pad ? axis(pv.substick_y) : 0;
    if (held & MENU_BTN_CLEFT)
        cx = -1;
    if (held & MENU_BTN_CRIGHT)
        cx = 1;
    if (fabsf(cx) > 0.3f || fabsf(cy) > 0.3f) {
        P.held_pan++;
        const float sp = P.held_pan > 40 ? 0.03f : 0.012f;
        frame_move(fabsf(cx) > 0.3f ? cx * sp : 0, fabsf(cy) > 0.3f ? -cy * sp : 0, 1.0f);
    } else
        P.held_pan = 0;
    if (P.mode != M_ERASE && (held & (MENU_BTN_L | MENU_BTN_R))) {
        P.held_zoom++;
        frame_move(0, 0, (held & MENU_BTN_R) ? 1.02f : 1.0f / 1.02f);
    } else
        P.held_zoom = 0;
    if (P.mode == M_NAME) {                    /* NAME typed (the pads' keyboard; START or Enter ends it) */
        if (P.osk.open)
            mui_osk_input(&P.osk, &P.name, held, pr, now);
        else if (pr & MENU_BTN_OK)
            mui_osk_open(&P.osk, now);
        else if (pr & MENU_BTN_BACK)
            P.name.event = MUI_CANCEL;
        const int e = mui_field_take(&P.name);
        if (e == MUI_SENT || e == MUI_CANCEL)
            name_end();
        return GIMP_STAY;
    }
    if (pr & (MENU_BTN_START | MENU_BTN_Y)) {  /* START: SAVE EMBLEM; Y: draw on it */
        make();
        memcpy(pic, P.pic, EMBLEM_BYTES);
        P.mode = M_ROWS;
        return (pr & MENU_BTN_START) ? GIMP_SAVE : GIMP_DRAW;
    }
    if (P.mode == M_MOVE) {                    /* MOVE: the arrows move the square, A or B the rows again */
        const float sp = 0.01f;
        frame_move((held & MENU_BTN_LEFT) ? -sp : (held & MENU_BTN_RIGHT) ? sp : 0,
                   (held & MENU_BTN_UP) ? -sp : (held & MENU_BTN_DOWN) ? sp : 0, 1.0f);
        if (pr & (MENU_BTN_OK | MENU_BTN_BACK))
            P.mode = M_ROWS;
        return GIMP_STAY;
    }
    if (P.mode == M_ERASE) {                   /* ERASE: a cursor on the result, A held erases, Y gives all back */
        const int dx = (held & MENU_BTN_LEFT) ? -1 : (held & MENU_BTN_RIGHT) ? 1 : 0;
        const int dy = (held & MENU_BTN_UP) ? -1 : (held & MENU_BTN_DOWN) ? 1 : 0;
        P.held_x = dx ? P.held_x + 1 : 0, P.held_y = dy ? P.held_y + 1 : 0;
        P.ex = clampi(P.ex + dx * cursor_step(P.held_x), 0, 63), P.ey = clampi(P.ey + dy * cursor_step(P.held_y), 0, 63);
        if (pr & (MENU_BTN_L | MENU_BTN_R))
            P.brush = clampi(P.brush + ((pr & MENU_BTN_R) ? 1 : -1), 0, 2);
        if (held & MENU_BTN_OK)
            erase_at(P.ex, P.ey);
        if (pr & MENU_BTN_Y) {
            memset(P.o.erased, 0, sizeof P.o.erased);
            P.changes++;
        }
        if (pr & MENU_BTN_BACK)
            P.mode = M_ROWS;
        return GIMP_STAY;
    }
    /* the rows */
    const uint32_t mv = pr | repeat;
    if (mv & (MENU_BTN_UP | MENU_BTN_DOWN)) {
        int r = P.row;
        do
            r = (r + ((mv & MENU_BTN_DOWN) ? 1 : ROWS - 1)) % ROWS;
        while (!row_shown(r));
        P.row = r;
        return GIMP_STAY;
    }
    if (pr & MENU_BTN_BACK)
        return GIMP_BACK;
    if ((pr & MENU_BTN_OK) && P.row == R_FRAME) {
        P.mode = M_MOVE;
        return GIMP_STAY;
    }
    if ((pr & MENU_BTN_OK) && P.row == R_ERASER) {
        P.mode = M_ERASE, P.held_x = P.held_y = 0;
        return GIMP_STAY;
    }
    if ((pr & MENU_BTN_OK) && P.row == R_NAME) {
        P.mode = M_NAME;
        mui_focus(&P.name);
        mui_osk_open(&P.osk, now);
        return GIMP_STAY;
    }
    msr_look lk;
    look(P.row, &lk);
    int end = 0;
    msr_act act;
    if (msr_keys(&lk, &end, pr & ~(MENU_BTN_L | MENU_BTN_R), repeat, &act)) {
        if (round_act(P.row, &lk, &act))
            ;
        else if (act.what == MSR_DO_STEP)
            step(P.row, act.step);
        else if (act.what == MSR_DO_NEXT)
            step(P.row, 0);
        else if (act.what == MSR_DO_SET && P.row == R_STYLE)
            style_set(act.value);
        else if (act.what == MSR_DO_SET && P.row == R_BG)
            P.o.remove_bg = act.value != 0, P.changes++;
    }
    return GIMP_STAY;
}

uint32_t gimp_own_buttons(void) { return MENU_BTN_START | MENU_BTN_CLEFT | MENU_BTN_CRIGHT; }

int gimp_hints(uint32_t *buttons, const char **words, int max)
{
    int n = 0;
#define H(b, w) do { if (n < max) buttons[n] = (b), words[n] = (w), n++; } while (0)
    if (P.mode == M_MOVE) {
        H(MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT | MENU_BTN_RIGHT, "Move");
        H(MENU_BTN_L | MENU_BTN_R, "Zoom");
        H(MENU_BTN_OK, "Done");
    } else if (P.mode == M_ERASE) {
        H(MENU_BTN_OK, "Erase");
        H(MENU_BTN_L | MENU_BTN_R, "Brush");
        H(MENU_BTN_Y, "Restore all");
        H(MENU_BTN_BACK, "Done");
    } else if (P.mode == M_NAME) {
        H(MENU_BTN_OK, P.osk.open ? "Type" : "Keyboard");
        H(MENU_BTN_START, "Done");
        H(MENU_BTN_BACK, P.osk.open ? "Close keyboard" : "Done");
    } else {
        if (P.row == R_FRAME)
            H(MENU_BTN_OK, "Move");
        else if (P.row == R_ERASER)
            H(MENU_BTN_OK, "Erase");
        else if (P.row == R_NAME)
            H(MENU_BTN_OK, "Type");
        else
            H(MENU_BTN_OK, "Choose");
        H(MENU_BTN_CLEFT | MENU_BTN_CRIGHT, "Pan");
        H(MENU_BTN_L | MENU_BTN_R, "Zoom");
        H(MENU_BTN_Y, "Draw on it");
        H(MENU_BTN_START, "Save");
        H(MENU_BTN_BACK, "Back");
    }
#undef H
    return n;
}

/* (mockup E4) the title and where the picture is from; the square's view, under it YOUR PICTURE / ON THE MACHINE /
 * REAL SIZE; the rows right of it; the green SAVE EMBLEM plate (START) */
enum { VIEW_SIDE = 380 };
void gimp_draw(double now, float x0, float y0, float x1, float y1, float a)
{
    (void)y1;
    if (!P.has)
        return;
    make();
    char name[200];
    m2_tx(x0 + 24, y0 + 40, MENU_DISPLAY, "IMPORT", 36, 0, WHITE);
    const float nx = x0 + 40 + m2_tw(MENU_DISPLAY, "IMPORT", 36);
    snprintf(name, sizeof name, "%s", P.src.name);
    fit_text(name, MENU_UI, 30, x1 - 24 - nx);
    m2_tx(nx, y0 + 40, MENU_UI, name, 30, 0, WHITE);
    snprintf(name, sizeof name, "%d \xC3\x97 %d%s", P.src.file_w, P.src.file_h,
             P.src.alpha ? ", its see-through edges kept" : "");
    m2_tx(x0 + 24, y0 + 78, MENU_UI, name, 28, 0, DIM);
    /* the square's view: the picture and the square over it, the rest dimmed */
    const float V = VIEW_SIDE, vx0 = x0 + 24, vy0 = y0 + 110;
    m2_rrect(vx0, vy0, vx0 + V, vy0 + V, 6, 0x0C0D0CFFu);
    float sx0, sy0, side;
    eimp_square(&P.src, &P.o, &sx0, &sy0, &side);
    const float ux0 = fminf(0, sx0), uy0 = fminf(0, sy0), ux1 = fmaxf((float)P.src.w, sx0 + side),
                uy1 = fmaxf((float)P.src.h, sy0 + side);
    const float k = V / fmaxf(ux1 - ux0, uy1 - uy0);
    P.view_k = k;
    hit(G_VIEW, vx0, vy0, vx0 + V, vy0 + V);   /* (dragged: the square goes with the pointer; the wheel zooms) */
    /* the driver's tree: under garage/emblem: the picture's view, the result (erasing), its rows by key, NAME, SAVE */
    mt_node("source", MT_TEXT, "IMPORT", 0, 0, P.src.name);
    mt_node("view", MT_IMAGE, NULL, s_hit_base >= 0 ? s_hit_base + G_VIEW : 0, MT_IF(P.mode == M_MOVE, MT_FOCUSED), NULL);
    const float ox = vx0 + (V - (ux1 - ux0) * k) / 2 - ux0 * k, oy = vy0 + (V - (uy1 - uy0) * k) / 2 - uy0 * k;
    image_box(P.view, ox, oy, ox + P.src.w * k, oy + P.src.h * k, a);
    const float qx0 = ox + sx0 * k, qy0 = oy + sy0 * k, qx1 = qx0 + side * k, qy1 = qy0 + side * k;
    const uint32_t shade = 0x000000A0u;
    m2_rrect(vx0, vy0, vx0 + V, fmaxf(vy0, qy0), 0, shade);
    m2_rrect(vx0, fminf(vy0 + V, qy1), vx0 + V, vy0 + V, 0, shade);
    m2_rrect(vx0, fmaxf(vy0, qy0), fmaxf(vx0, qx0), fminf(vy0 + V, qy1), 0, shade);
    m2_rrect(fminf(vx0 + V, qx1), fmaxf(vy0, qy0), vx0 + V, fminf(vy0 + V, qy1), 0, shade);
    m2_ring(qx0 - 2, qy0 - 2, qx1 + 2, qy1 + 2, 0, P.mode == M_MOVE ? 4 : 2, P.mode == M_MOVE ? GREEN : WHITE);
    for (int c = 0; c < 4; c++) {              /* the square's corner handles */
        const float hx = (c & 1) ? qx1 : qx0, hy = (c & 2) ? qy1 : qy0;
        m2_rrect(hx - 6, hy - 6, hx + 6, hy + 6, 0, 0x000000FFu);
        m2_rrect(hx - 4, hy - 4, hx + 4, hy + 4, 0, WHITE);
    }
    /* YOUR PICTURE (the square's part of it), ON THE MACHINE (as the game draws it), REAL SIZE */
    const float pr = 128, py = vy0 + V + 50, px1 = vx0 + pr + 16, ax0 = px1 + pr + 30;   /* (the words at 28 fit) */
    m2_tx(vx0, py - 20, MENU_UI, "YOUR PICTURE", 28, 0, DIM);
    m2_tx(px1, py - 20, MENU_UI, "ON THE MACHINE", 28, 0, DIM);
    m2_tx(ax0, py - 20, MENU_UI, "REAL SIZE", 28, 0, DIM);
    checker(vx0, py, pr, 8, a);
    if (P.view && !menu_gx_mask_pass) {        /* the square's part of the picture: its overlap, where it lies */
        const float cx0 = fmaxf(sx0, 0), cy0 = fmaxf(sy0, 0), cx1 = fminf(sx0 + side, (float)P.src.w),
                    cy1 = fminf(sy0 + side, (float)P.src.h), t = pr / side;
        if (cx1 > cx0 && cy1 > cy0) {
            const float uv[4] = {cx0 / P.src.w, cy0 / P.src.h, cx1 / P.src.w, cy1 / P.src.h};
            menu_gx_image_rect(m2_x_efb(vx0 + (cx0 - sx0) * t), m2_y_efb(py + (cy0 - sy0) * t),
                               m2_x_efb(vx0 + (cx1 - sx0) * t), m2_y_efb(py + (cy1 - sy0) * t), P.view, uv,
                               0xFFFFFF00u | (uint32_t)(255 * a));
        }
    }
    checker(px1, py, pr, 8, a);
    if (!P.res)
        P.res = menu_gx_image_new(64, 64, MENU_GX_RGBA8, MENU_GX_NEAREST), P.res_at = 0;
    if (P.res && P.res_at != P.made + 1) {
        menu_gx_image_write(P.res, 0, 0, 64, 64, P.shown, 64 * 4);
        P.res_at = P.made + 1;
    }
    image_box(P.res, px1, py, px1 + pr, py + pr, a);
    P.res_x0 = px1, P.res_y0 = py, P.res_t = pr / 64;
    if (P.mode == M_ERASE)
        hit(G_RESULT, px1, py, px1 + pr, py + pr);   /* (erasing: pressed and dragged, A held) */
    mt_node("result", MT_IMAGE, "ON THE MACHINE", P.mode == M_ERASE && s_hit_base >= 0 ? s_hit_base + G_RESULT : 0,
            MT_IF(P.mode == M_ERASE, MT_FOCUSED), NULL);
    m2_tree_rect(px1, py, px1 + pr, py + pr);
    if (P.mode == M_ERASE) {
        const float t = pr / 64, r = (float)(s_brush[P.brush] / 2);
        const float ex0 = px1 + (P.ex - r) * t, ey0 = py + (P.ey - r) * t, ex1 = px1 + (P.ex + r + 1) * t,
                    ey1 = py + (P.ey + r + 1) * t;
        m2_ring(ex0 - 3, ey0 - 3, ex1 + 3, ey1 + 3, 0, 2, 0x000000FFu);
        m2_ring(ex0 - 1, ey0 - 1, ex1 + 1, ey1 + 1, 0, 2, GREEN);
    }
    m2_rrect(ax0, py, ax0 + 64, py + 64, 0, 0x1A1C1A00u | (uint32_t)(255 * a));
    image_box(P.res, ax0, py, ax0 + 64, py + 64, a);
    /* the style in words under them */
    snprintf(name, sizeof name, "%s: %s", s_style[style_of()], s_style_says[style_of()]);
    m2_tx(vx0, py + pr + 36, MENU_UI, name, 28, 0, WHITE);
    /* the rows */
    const float cx0 = vx0 + V + 28;
    float y = vy0 + 24;
    for (int r = 0; r < ROWS; r++) {
        if (!row_shown(r))
            continue;
        const char *label = s_row_word[r];
        const float lw = m2_tw(MENU_UI, label, MSR_LABEL);
        const int focused = (P.mode == M_ROWS || P.mode == M_NAME) && r == P.row;
        if (focused)
            m2_rrect(cx0 - 12, y - 28, x1 - 12, y + 28, 8, 0x22242AFFu);
        if (r == R_NAME) {                     /* NAME: its field (typing: the pads' keyboard under the rows) */
            m2_tx(cx0, y, MENU_UI, label, MSR_LABEL, 0, WHITE);
            const float fx0 = cx0 + fmaxf(lw + 20, 168.0f);
            mui_field_draw(&P.name, fx0, y - 24, x1 - 24, y + 24, 30, P.mode == M_NAME, now);
            hit(G_ROW + r * MSR_HITS + MSR_HIT_ROW, cx0 - 12, y - 28, x1 - 12, y + 28);
            mt_node("name", MT_FIELD, label, s_hit_base >= 0 ? s_hit_base + G_ROW + r * MSR_HITS + MSR_HIT_ROW : 0,
                    MT_IF(focused, MT_FOCUSED) | MT_IF(P.mode == M_NAME, MT_EDITING), P.name.text);
            if (P.mode == M_NAME && P.osk.open) {
                m2_rrect(cx0 - 16, y + 34, x1 - 8, y + 44 + mui_osk_height(&P.osk, &P.name, x1 - cx0 - 24), 8,
                         0x0B0C0BF6u);
                mui_osk_draw(&P.osk, &P.name, cx0 - 8, y + 40, x1 - cx0 - 8, now);
            }
            y += 60;
            continue;
        }
        msr_look lk;
        look(r, &lk);
        static const char *const row_key[ROWS] = {"frame", "style", "background", "tolerance", "brightness", "contrast",
                                                  "eraser", "name"};
        const msr_place pl = {cx0 - 12, x1 - 12, y, cx0, cx0 + fmaxf(lw + 20, 168.0f), x1 - 24, row_key[r]};
        msr_draw(&pl, label, &lk, focused, 0, s_hit_base >= 0 ? s_hit_base + G_ROW + r * MSR_HITS : -1, a, &P.bar[r]);
        y += 60;
    }
    /* SAVE EMBLEM: the screen's one green plate */
    if (!(P.mode == M_NAME && P.osk.open)) {
        const float pw = 260, ph = 56, sy = py + pr + 30, sx = x1 - 24 - pw - ph * 0.2f;
        m2_plate(sx, sy, pw, ph, GREEN);
        m2_tx(sx + pw / 2, sy, MENU_DISPLAY, "SAVE EMBLEM", 34, 2, TC(MENU_BLACK));
        hit(G_SAVE, sx - ph * 0.2f, sy - ph / 2, sx + pw + ph * 0.2f, sy + ph / 2);
        mt_node("save", MT_BUTTON, "SAVE EMBLEM", s_hit_base >= 0 ? s_hit_base + G_SAVE : 0, 0, NULL);
    }
}
/* the screen's height under y0 (its rows, the previews; RENAME's keyboard) */
float gimp_bottom(float x0, float y0, float x1)
{
    const float rows_end = y0 + 110 + 24 + ROWS * 60 + (P.mode == M_NAME && P.osk.open
                                                          ? mui_osk_height(&P.osk, &P.name, x1 - x0 - VIEW_SIDE - 76) : 0);
    return fmaxf(y0 + 110 + VIEW_SIDE + 50 + 128 + 70, rows_end + 20);
}

/* ---- PICTURE: the pointer ---- */
static int row_of(int k) { return k >= G_ROW && k < G_ROW + ROWS * MSR_HITS ? (k - G_ROW) / MSR_HITS : -1; }

/* a slider's amount (0..1) set, as its bar dragged */
static void set_amount(int r, float a)
{
    const eimp_opts was = P.o;
    switch (r) {
    case R_FRAME: {
        const float zmin = eimp_zoom_min(&P.src);
        if (zmin < EIMP_ZOOM_MAX)
            P.o.zoom = zmin * powf(EIMP_ZOOM_MAX / zmin, a);
        break;
    }
    case R_BRIGHT: P.o.bright = clampi((int)lroundf((a * 200 - 100) / 5) * 5, -100, 100); break;
    case R_CONTRAST: P.o.contrast = clampi((int)lroundf((a * 200 - 100) / 5) * 5, -100, 100); break;
    case R_TOL: P.o.tolerance = clampi((int)lroundf(a * 20) * 5, 0, 100); break;
    default: return;
    }
    if (memcmp(&was, &P.o, sizeof was))
        P.changes++;
}
static void row_act(int r, const msr_act *act)
{
    msr_look lk;
    look(r, &lk);
    if (round_act(r, &lk, act))
        return;
    if (act->what == MSR_DO_STEP)
        step(r, act->step);
    else if (act->what == MSR_DO_NEXT)
        step(r, 0);
    else if (act->what == MSR_DO_SET && r == R_STYLE)
        style_set(act->value);
    else if (act->what == MSR_DO_SET && r == R_BG)
        P.o.remove_bg = act->value != 0, P.changes++;
    else if (act->what == MSR_DO_AMOUNT)
        set_amount(r, act->amount);
}
/* the result's texel under a place (1080ths) */
static void result_texel(float x, float y, int *tx, int *ty)
{
    *tx = clampi((int)floorf((x - P.res_x0) / P.res_t), 0, 63), *ty = clampi((int)floorf((y - P.res_y0) / P.res_t), 0, 63);
}

int gimp_hover(int k, int apply)
{
    if (!P.has)
        return 0;
    if (k == G_VIEW || k == G_SAVE)
        return 1;
    if (k == G_RESULT)
        return P.mode == M_ERASE;
    const int r = row_of(k);
    if (r < 0 || !row_shown(r))
        return 0;
    if (apply && P.mode == M_ROWS)
        P.row = r;
    return 1;
}
uint32_t gimp_click(int k, uint32_t button, float x, float y)
{
    const int wheel = button != MENU_BTN_OK, up = button == MENU_BTN_RIGHT;
    if (!P.has)
        return 0;
    if (k == G_VIEW) {
        if (wheel)                             /* a notch: an eighth of a doubling, in or out */
            frame_move(0, 0, powf(2.0f, up ? 0.125f : -0.125f));
        else
            P.drag = G_VIEW, P.px = x, P.py = y;
        return 0;
    }
    if (k == G_SAVE)
        return wheel ? 0 : MENU_BTN_START;
    if (P.mode == M_NAME && row_of(k) != R_NAME && !wheel)
        name_end();                            /* (a click elsewhere: the name as typed) */
    if (k == G_RESULT) {
        if (P.mode == M_ERASE && !wheel) {
            result_texel(x, y, &P.ex, &P.ey);
            erase_at(P.ex, P.ey);
            P.drag = G_RESULT;
        }
        return 0;
    }
    const int r = row_of(k), part = (k - G_ROW) % MSR_HITS;
    if (r < 0 || !row_shown(r))
        return 0;
    if (wheel) {                               /* the wheel over a row steps it (up: on, more) */
        if (P.mode == M_ROWS)
            P.row = r;
        step(r, up ? 1 : -1);
        return 0;
    }
    if (P.mode == M_ERASE && r == R_ERASER) {  /* (erasing: its row's arrows change the brush, the eraser stays) */
        if (part == MSR_HIT_DEC || part == MSR_HIT_INC)
            step(r, part == MSR_HIT_INC ? 1 : -1);
        return 0;
    }
    const int was = P.mode == M_ROWS && P.row == r;
    if (r != R_NAME)
        P.mode = M_ROWS;
    P.row = r;                /* (another row clicked while moving or erasing: the rows again) */
    if ((r == R_FRAME || r == R_ERASER) && part == MSR_HIT_ROW)
        return was ? MENU_BTN_OK : 0;          /* (A on them: MOVE, ERASE) */
    if (r == R_NAME) {                         /* NAME: typing at once (the keyboard; a pad's A opens its keyboard) */
        if (P.mode != M_NAME)
            P.mode = M_NAME, mui_focus(&P.name);
        return 0;
    }
    msr_look lk;
    look(r, &lk);
    int end = 0, drag = 0;
    msr_act act;
    if (msr_click(&lk, part, was, &end, &drag, &act))
        row_act(r, &act);
    if (drag) {
        P.drag = G_ROW + r;
        if (msr_drag(&lk, &P.bar[r], &end, m2_x_efb(x), &act))
            row_act(r, &act);
    }
    return 0;
}
int gimp_drags(int k)
{
    if (!P.has)
        return 0;
    if (k == G_VIEW)
        return 1;
    if (k == G_RESULT)
        return P.mode == M_ERASE;
    const int r = row_of(k), part = (k - G_ROW) % MSR_HITS;
    if (r < 0)
        return 0;
    msr_look lk;
    look(r, &lk);
    return lk.kind == MSR_SLIDER && part == MSR_HIT_RAIL;
}
void gimp_pointer(float x, float y, int valid, int held)
{
    const int moved = valid && P.ptr_ok && (x != P.px || y != P.py);
    const float lx = P.px, ly = P.py;
    if (valid)
        P.px = x, P.py = y, P.ptr_ok = 1;
    if (!P.has || (P.drag && !held)) {
        P.drag = 0;
        return;
    }
    if (P.drag == G_VIEW) {
        if (moved && P.view_k > 0) {          /* (the square in the picture's pixels: it goes with the pointer) */
            P.o.cx += (x - lx) / P.view_k, P.o.cy += (y - ly) / P.view_k;
            P.changes++;
        }
    } else if (P.drag == G_RESULT || (P.mode == M_ERASE && !P.drag && moved && P.res_t > 0 && x >= P.res_x0 &&
                                      y >= P.res_y0 && x < P.res_x0 + 64 * P.res_t && y < P.res_y0 + 64 * P.res_t)) {
        int tx, ty;
        result_texel(x, y, &tx, &ty);
        if (P.drag == G_RESULT && P.mode == M_ERASE) {   /* (each texel between, as the stroke went) */
            const int n = abs(tx - P.ex) > abs(ty - P.ey) ? abs(tx - P.ex) : abs(ty - P.ey);
            for (int i = 1; i <= n; i++)
                erase_at(P.ex + (tx - P.ex) * i / n, P.ey + (ty - P.ey) * i / n);
        }
        P.ex = tx, P.ey = ty;
    } else if (P.drag >= G_ROW && moved) {
        const int r = P.drag - G_ROW;
        msr_look lk;
        look(r, &lk);
        int end = 0;
        msr_act act;
        if (msr_drag(&lk, &P.bar[r], &end, m2_x_efb(x), &act))
            row_act(r, &act);
    }
}
int gimp_dragging(void) { return P.has && P.drag != 0; }
/* what each drag is (menu.h enum menu_look): the picture's square and the eraser's stroke are moved freely (grab), a
 * slider's rail slides */
int gimp_look(int k)
{
    if (!P.has || (!P.drag && !gimp_drags(k)))
        return 0;
    const int at = P.drag ? P.drag : k;
    return menu_look_drag(at >= G_ROW ? MENU_LOOK_SLIDE : MENU_LOOK_GRAB, P.drag != 0);
}
