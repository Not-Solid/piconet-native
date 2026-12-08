/* menu_create.c: CREATE's flat pages, MODS and BALANCE (menu_create.h; README.md "Create"). menu.c's PAGE_MODS and
 * PAGE_BALANCE are this module's, as PAGE_REPLAYS is Replays': menu.c opens and leaves them (their parent the 3D rows
 * page CREATE, as Practice's is SOLO), this draws them in the picture's 1080ths (menu_2d.h) and takes their buttons and
 * their pointer. The lists are the program's (menu_mods_get, menu_balance_get: app/app_mods.cpp, app/app_balance.cpp);
 * nothing here reads a file or waits.
 *
 * What the pages ask and say is the launcher 0.6.5's Mods page (Views/ModsView.axaml, ViewModels/ModsViewModel.cs,
 * ModTreeViewModel.cs): Import... and Folder... (greyed while a mod is looked at, chosen or unpacked), the warn line,
 * the import's name, bar and Cancel, the chooser (the mod's tree to tick, Cancel and IMPORT), "No mods", "Mods on top
 * take priority", and a card a mod: its picture (its own, else the disc's picture of the first course it touches, else
 * its name's first letter), its name (an arrow where it has a tree), the tags "Single player" and "Code not used"
 * (their reasons on hover), "Stat pack" / "Show pack", its switch, up and down, and Remove, which asks Remove or Keep.
 * Pressed, a card with a tree opens it under itself: the top row the whole mod, its folders with a tick of all, some or
 * none and an arrow, its own text files, which open to their words. Open folder and "Restart to apply" are this
 * program's own (it is the game: the mods are laid at its start).
 *
 * Direction D (Theme.axaml): the page's word at the top left (the anchor's place), under it a line of chips, then one
 * panel of the Well tone with the list; the control line along the foot. BALANCE: the packs, built in first, then the
 * player's (a heading each), name and author; Add ("Choose a stat pack"), Open folder; Remove asks Remove or Keep, as
 * a mod's.
 *
 * Pad (MODS): Up Down a line (held, they go on; Up past the first: the chips, Left Right among them), on a card A
 * switches it on or off, Right opens its tree and Left shuts it, L R move it up or down in the order, Y Remove (then A
 * Remove, B Keep), C-stick right Stat pack or Show pack; on a tree's row A ticks it (a text file's: opens it), Right
 * opens it, Left shuts it; on the chooser's last line Left Right Cancel or IMPORT and A presses; X Import..., Z Open
 * folder, B back to CREATE (while the chooser shows: Cancel). BALANCE: Up Down, Y Remove (A Remove, B Keep), X Add,
 * Z Open folder, B back. Mouse: the pointer's line takes the focus; a click on a card's face opens its tree, on a
 * switch, a chip, a tick, an arrow, a button or a hint acts; the wheel scrolls.
 * Motion: 120 ms for the slab and the scroll, the EaseOut curve; none with reduced motion.
 *
 * MENU_CREATE_TEST=1: the hooks are this file's own made-up lists (8 mods, 5 packs) when the program set none, so the
 * pages can be seen and driven in a hidden run.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_2d.h"
#include "menu_ui.h"
#include "menu_glyph.h"
#include "menu_setrow.h"
#include "menu_titleart.h"
#include "menu_create.h"
#include "menu_tree.h"

void (*menu_mods_get)(menu_mods_view *out);
void (*menu_mods_act)(int act, const char *id, const char *text);
const uint8_t *(*menu_mods_picture)(const char *id);
void (*menu_mods_tree)(const char *id, menu_tree_view *out);
int (*menu_mods_machine)(const char *name);
void (*menu_balance_get)(menu_balance_view *out);
void (*menu_balance_act)(int act, int i);

#define PX0 64.0f
#define PY0 214.0f
#define PY1 994.0f
#define LIST_Y0 (PY0 + 12.0f)
#define LIST_Y1 (PY1 - 12.0f)
#define CHIP_Y 160.0f
#define HINT_Y 1030.0f
#define CARD_H 132.0f          /* a mod's card: its picture 16:9, 108 high */
#define PIC_W 192.0f
#define PIC_H 108.0f
#define TREE_H 52.0f           /* a tree's row */
#define WORDS_H 32.0f          /* a line of a text file's words */
#define WORDS_SIZE 22.0f
#define INDENT 30.0f           /* a tree's depth */
#define NOTE_H 48.0f           /* "Mods on top take priority" */
#define ACTS_H 80.0f           /* the chooser's Cancel and IMPORT */
#define PACK_H 84.0f           /* a pack's row: two lines */
#define HEAD_H 52.0f
#define WAIT_H 64.0f           /* a file of the Mods folder that is no mod yet */
#define T_QUICK 0.12f
#define WELL 0x171917FFu
#define RAISED 0x232623FFu
#define SURFACE 0x1E211EFFu
#define LINE 0x2A2E2AFFu
#define DANGER 0xFF4D4DFFu
#define DANGER_TINT 0x3A1A1AFFu
#define WARN 0xFF9F1AFFu
#define WARN_TINT 0x3A2A12FFu
#define LINES_MAX 768
#define CHIPS 4
#define HINTS 10
#define PICS 64
#define WORDS_MOST 240         /* a text file's words shown, in lines */

/* pointer items (README.md "Pointer item ranges": 0x7800-0x7FFF); a line's own items for the first 256 lines (128 for
 * the tags) */
enum {
    HM_CHIP = 0x7800,      /* + chip */
    HM_HINT = 0x7810,      /* + slot */
    HM_PANEL = 0x7820,
    HM_UP = 0x7821,        /* the focused card's arrows */
    HM_DOWN = 0x7822,
    HM_REMOVE = 0x7823,    /* the focused card's Remove; then Remove (for good) and Keep */
    HM_SURE = 0x7824,
    HM_KEEP = 0x7825,
    HM_PACK = 0x7826,      /* the focused card's Stat pack or Show pack */
    HM_CANCEL = 0x7827,    /* the chooser's Cancel and IMPORT */
    HM_IMPORT = 0x7828,
    HM_WAIT = 0x7829,      /* the focused waiting file's Import */
    HM_LINE = 0x7900,      /* + line: a card's face, a tree's row (its arrow), a line of words */
    HM_TICK = 0x7A00,      /* + line: a card's switch, a tree row's tick */
    HM_TAG = 0x7B00,       /* + line: a card's "Single player" */
    HM_CODE = 0x7B80,      /* + line: a card's "Code not used" */
    HM_END = 0x7BFF,
    HB_CHIP = 0x7C00,
    HB_HINT = 0x7C10,
    HB_PANEL = 0x7C20,
    HB_REMOVE = 0x7C21,
    HB_SURE = 0x7C22,
    HB_KEEP = 0x7C23,
    HB_ROW = 0x7D00,       /* + line */
    HB_END = 0x7FFF
};
enum { CH_ADD_FOLDER, CH_ADD_FILE, CH_SHOW, CH_STOP };   /* MODS' chips (BALANCE: Add, Open folder) */

/* a list's line: MODS' cards, tree rows, words, the note, the chooser's buttons, the Mods folder's files that are no
 * mod yet (LK_WAIT, under a heading); BALANCE's packs and headings */
enum { LK_CARD, LK_TREE, LK_WORDS, LK_NOTE, LK_ACTS, LK_PACK, LK_HEAD, LK_WAIT };
typedef struct {
    int kind;
    int row;               /* the view's row (a card's or a tree's mod: -1 the chooser's; a pack) */
    int t;                 /* LK_TREE, LK_WORDS: its tree row (s_trow) */
    int w0, w1;            /* LK_WORDS: its bytes of the words */
    float y, h;            /* its top in the list (from 0), its height */
} line_t;
static int focusable(const line_t *ln) { return ln->kind != LK_NOTE && ln->kind != LK_HEAD; }

/* a page's list: its lines, the focus (a line, or a chip), the slab's and the scroll's glides */
typedef struct {
    line_t line[LINES_MAX];
    int lines;
    float content;
    int in_chips, chip;    /* the focus on the chips' line (which chip), else on a line */
    int focus;             /* a line, -1 none */
    float focus_from, focus_to;
    double t_focus;
    float top_from, top_to;
    double t_scroll;
    uint32_t built;
    float built_w;         /* the panel's width the words were wrapped to */
    int sure;              /* Remove pressed on the focused line: Remove (for good) or Keep */
    int click;
    uint32_t click_btn;
    int leave;
    float px, py;
    int pvalid, pheld;
    uint32_t hint_btn[HINTS];
    int chip_n;
    int pad_focus;         /* the focus last moved by the pad or keys (MODS: the tags' reasons show) */
    mui_bar bar;           /* its scroll bar (menu_ui.h) */
} list_t;

typedef struct {
    char id[16];
    uint32_t version;
    menu_gx_image im;
    int w, h;
    int seen;
} pic_t;

static struct {
    menu_mods_view v;
    list_t l;
    char focus_key[48];    /* the focused line's (a card's id, a tree's row): kept as the lines are built again */
    int tag_over;          /* the line whose tag the pointer is on (HM_TAG / HM_CODE + line), -1 none */
    int tag_code;          /* ... "Code not used" */
    int act;               /* the chooser's buttons: 0 Cancel, 1 IMPORT */
    int any_on;            /* the chooser has a part ticked */
    char to_pack[64];      /* Show pack: the pack the Balance page opens at */
    int chips_forced;      /* the chips have the focus because the list had no line */
    pic_t pic[PICS];
} Mo = {.l = {.focus = -1}, .tag_over = -1, .act = 1};
static struct {
    menu_balance_view v;
    list_t l;
    char focus_name[64];
    char want[64];         /* a pack to focus once the list has it (a card's Show pack) */
} Ba = {.l = {.focus = -1}};

/* the trees' rows as the lines were built (copies: their words stay the program's, menu_mods_tree) */
static mc_tree_row s_trow[LINES_MAX];
static uint8_t s_trow_edit[LINES_MAX];
static int s_trow_n;

static double s_now;
static float s_W, s_px1 = PX0 + 1200;
static float s_panel[2] = {1200.0f, 0.70f};   /* tuned (create.panel): the list's width at most, the share of the picture's width */
static char s_row_value[2][32];

int opt_reduced(void);
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float ease(float x)   /* EaseOut, cubic-bezier(.2, .8, .2, 1) (MT.ease_d) */
{
    x = clamp01(x);
    const float *p = MT.ease_d;
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        t = 0.5f * (lo + hi);
        const float u = 1 - t, bx = 3 * u * u * t * p[0] + 3 * u * t * t * p[2] + t * t * t;
        if (bx < x)
            lo = t;
        else
            hi = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * p[1] + 3 * u * t * t * p[3] + t * t * t;
}
static float glide(float from, float to, double t0, float len)
{
    if (opt_reduced())
        return to;
    return from + (to - from) * ease((float)((s_now - t0) / len));
}
static uint32_t with_a(uint32_t c, float a)
{
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f);
}
/* a text cut to `room` with dots at its end (whole UTF-8 characters) */
static void fit(char *s, size_t cap, float room, int face, float size)
{
    if (m2_tw(face, s, size) <= room)
        return;
    size_t n = strlen(s);
    char t[300];
    while (n > 0) {
        while (n > 0 && ((unsigned char)s[n - 1] & 0xC0) == 0x80)
            n--;
        if (n > 0)
            n--;
        snprintf(t, sizeof t, "%.*s...", (int)n, s);
        if (m2_tw(face, t, size) <= room || n == 0)
            break;
    }
    snprintf(s, cap, "%s", t);
}
static void text_fit(float x, float y, int face, const char *s, float size, int align, uint32_t c, float room)
{
    char t[300];
    snprintf(t, sizeof t, "%s", s);
    fit(t, sizeof t, room, face, size);
    m2_tx(x, y, face, t, size, align, c);
}
static void upper(char *d, size_t n, const char *s)   /* (the display face has capitals only) */
{
    size_t k = 0;
    for (; s[k] && k + 1 < n; k++)
        d[k] = s[k] >= 'a' && s[k] <= 'z' ? (char)(s[k] - 32) : s[k];
    d[k] = 0;
}

/* ---- the list's motion (as Replays') ---- */
static float top_now(const list_t *l) { return glide(l->top_from, l->top_to, l->t_scroll, T_QUICK); }
static void scroll_to(list_t *l, float top)
{
    const float room = LIST_Y1 - LIST_Y0, most = l->content > room ? l->content - room : 0;
    top = top < 0 ? 0 : top > most ? most : top;
    if (top == l->top_to)
        return;
    l->top_from = top_now(l), l->top_to = top, l->t_scroll = s_now;
}
static int first_row(const list_t *l)
{
    for (int i = 0; i < l->lines; i++)
        if (focusable(&l->line[i]))
            return i;
    return -1;
}
static void focus_line(list_t *l, int line, int glide_it)
{
    if (line < 0 || line >= l->lines || !focusable(&l->line[line]))
        return;
    const float y = l->line[line].y, h = l->line[line].h;
    if (line != l->focus || l->in_chips)
        l->sure = 0;                                       /* (a Remove asked of another line is kept no more) */
    if (line != l->focus || l->focus_to != y) {
        l->focus_from = glide_it && l->focus >= 0 ? glide(l->focus_from, l->focus_to, l->t_focus, T_QUICK) : y;
        l->focus = line, l->focus_to = y, l->t_focus = s_now;
    }
    l->in_chips = 0;
    const float room = LIST_Y1 - LIST_Y0, above = line > 0 && !focusable(&l->line[line - 1]) ? l->line[line - 1].h : 0;
    if (y - above < l->top_to)
        scroll_to(l, y - above);
    else if (y + h > l->top_to + room)
        scroll_to(l, y + h - room);
}
/* the next row's line from `line` by `step` rows (headings passed over), held at the ends */
static int step_rows(const list_t *l, int line, int step)
{
    int at = line, left = step < 0 ? -step : step;
    const int d = step < 0 ? -1 : 1;
    for (int i = line + d; i >= 0 && i < l->lines && left > 0; i += d)
        if (focusable(&l->line[i]))
            at = i, left--;
    return at;
}
static int line_of_row(const list_t *l, int row)
{
    for (int i = 0; i < l->lines; i++)
        if (l->line[i].row == row)
            return i;
    return -1;
}
/* the row's line at `line` or the nearest after it, else before it (-1: none; line < 0: the first) */
static int nearest_row(const list_t *l, int line)
{
    if (l->lines <= 0)
        return -1;
    line = line < 0 ? 0 : line >= l->lines ? l->lines - 1 : line;
    if (focusable(&l->line[line]))
        return line;
    const int down = step_rows(l, line, 1);
    if (down != line)
        return down;
    const int up = step_rows(l, line, -1);
    return up != line ? up : -1;
}
static int row_at(const list_t *l, int line) { return line >= 0 && line < l->lines ? l->line[line].row : -1; }
static int kind_at(const list_t *l, int line) { return line >= 0 && line < l->lines ? l->line[line].kind : -1; }
static void list_enter(list_t *l, double now)
{
    l->click = 0, l->leave = 0, l->sure = 0;
    l->top_from = l->top_to = 0, l->t_scroll = now;
    l->built = (uint32_t)-1, l->focus = -1, l->in_chips = 0, l->chip = 0;
}

/* ---- MODS: the view, its lines, its pictures ---- */
static pic_t *pic_of(const char *id)
{
    for (int i = 0; i < PICS; i++)
        if (Mo.pic[i].im && !strcmp(Mo.pic[i].id, id))
            return &Mo.pic[i];
    return NULL;
}
/* the mods' pictures into host images (the image service, owner MODS): a new or changed picture's pixels are the
 * program's until the next get, so they are written now, a few a refresh; pictures of mods no longer listed go */
static void pics_take(void)
{
    for (int i = 0; i < PICS; i++)
        Mo.pic[i].seen = 0;
    int made = 0;
    for (int r = 0; r < Mo.v.count; r++) {
        const mc_mod *m = &Mo.v.rows[r];
        pic_t *p = pic_of(m->id);
        if (p)
            p->seen = 1;
        if (!m->picture || !menu_mods_picture || m->pic_w <= 0 || m->pic_h <= 0 || m->pic_w > 512 || m->pic_h > 288)
            continue;
        if (p && p->version == m->picture && p->w == m->pic_w && p->h == m->pic_h)
            continue;
        if (made >= 4)
            continue;                                      /* (the rest at the next refreshes) */
        const uint8_t *px = menu_mods_picture(m->id);
        if (!px)
            continue;
        if (p && (p->w != m->pic_w || p->h != m->pic_h)) {
            menu_gx_image_free(p->im);
            p->im = 0;
        }
        if (!p || !p->im) {
            pic_t *slot = p;
            for (int i = 0; !slot && i < PICS; i++)
                if (!Mo.pic[i].im)
                    slot = &Mo.pic[i];
            if (!slot)
                continue;
            const int was = menu_gx_image_owner(MENU_GX_OWN_MODS);
            slot->im = menu_gx_image_new(m->pic_w, m->pic_h, MENU_GX_RGBA8, 0);
            menu_gx_image_owner(was);
            if (!slot->im)
                continue;
            p = slot;
        }
        snprintf(p->id, sizeof p->id, "%s", m->id);
        p->w = m->pic_w, p->h = m->pic_h, p->version = m->picture, p->seen = 1;
        menu_gx_image_write(p->im, 0, 0, p->w, p->h, px, p->w * 4);
        made++;
    }
    for (int i = 0; i < PICS; i++)
        if (Mo.pic[i].im && !Mo.pic[i].seen) {
            menu_gx_image_free(Mo.pic[i].im);
            memset(&Mo.pic[i], 0, sizeof Mo.pic[i]);
        }
}
static void test_hooks(void);
static const mc_mod *mod_at(int line)
{
    const int r = row_at(&Mo.l, line);
    return kind_at(&Mo.l, line) == LK_CARD && r >= 0 && r < Mo.v.count ? &Mo.v.rows[r] : NULL;
}
/* a tree's or a words' line: its mod's id ("" the chooser's), its row */
static const char *tree_id(const line_t *ln) { return ln->row >= 0 && ln->row < Mo.v.count ? Mo.v.rows[ln->row].id : ""; }
static const mc_tree_row *trow_at(int line)
{
    const int k = kind_at(&Mo.l, line);
    return k == LK_TREE || k == LK_WORDS ? &s_trow[Mo.l.line[line].t] : NULL;
}
/* a line's key, kept across the lines built again: "c:ID" a card, "t:ID:NODE" a tree's row, "w:ID:NODE:N" a line of
 * its words, "a" the chooser's buttons */
static void key_of(int line, char *out, size_t n)
{
    const line_t *ln = &Mo.l.line[line];
    if (ln->kind == LK_CARD)
        snprintf(out, n, "c:%s", Mo.v.rows[ln->row].id);
    else if (ln->kind == LK_TREE || ln->kind == LK_WORDS)
        snprintf(out, n, "%c:%s:%d:%d", ln->kind == LK_TREE ? 't' : 'w', tree_id(ln), s_trow[ln->t].node, ln->w0);
    else if (ln->kind == LK_WAIT)
        snprintf(out, n, "f:%.44s", Mo.v.waits[ln->row].name);
    else
        snprintf(out, n, "a");
}
static float words_room(int depth) { return s_px1 - 40 - (PX0 + 40 + 56 + (float)depth * INDENT + 40) - 20; }
/* a tree's rows into the lines (`row` its card's, -1 the chooser's), each open text file's words after its row */
static float tree_lines(list_t *l, const char *id, int row, float y)
{
    if (!menu_mods_tree)
        return y;
    menu_tree_view tv;
    memset(&tv, 0, sizeof tv);
    menu_mods_tree(id, &tv);
    if (row < 0)
        Mo.any_on = tv.any_on;
    for (int i = 0; i < tv.count && l->lines < LINES_MAX - 1 && s_trow_n < LINES_MAX; i++) {
        const int t = s_trow_n++;
        s_trow[t] = tv.rows[i];
        s_trow_edit[t] = (uint8_t)tv.editable;
        l->line[l->lines++] = (line_t){LK_TREE, row, t, 0, 0, y, TREE_H};
        y += TREE_H;
        const char *w = s_trow[t].words;
        if (!s_trow[t].text || !s_trow[t].open || !w)
            continue;
        /* the words as the author wrote them, wrapped to the panel: a line each ('\n' ends one) */
        const float room = words_room(s_trow[t].depth);
        int shown = 0;
        for (const char *p = w; *p && shown < WORDS_MOST && l->lines < LINES_MAX - 1;) {
            const char *end = strchr(p, '\n');
            const int len = end ? (int)(end - p) : (int)strlen(p);
            char para[1200];
            const int take = len < (int)sizeof para - 1 ? len : (int)sizeof para - 1;
            memcpy(para, p, (size_t)take), para[take] = 0;
            int starts[64];
            const int n = take ? mui_wrap(MENU_UI, para, WORDS_SIZE, room, starts, 64) : 1;
            for (int k = 0; k < (n > 0 ? n : 1) && shown < WORDS_MOST && l->lines < LINES_MAX - 1; k++, shown++) {
                const int s0 = take && n > 0 ? starts[k] : 0, s1 = take && k + 1 < n ? starts[k + 1] : take;
                l->line[l->lines++] = (line_t){LK_WORDS, row, t, (int)(p - w) + s0, (int)(p - w) + s1, y, WORDS_H};
                y += WORDS_H;
            }
            p = end ? end + 1 : p + len;
        }
    }
    return y;
}
static void mods_refresh(void)
{
    test_hooks();
    if (!menu_mods_get) {
        memset(&Mo.v, 0, sizeof Mo.v);
        Mo.l.lines = 0, Mo.l.focus = -1;
        return;
    }
    menu_mods_get(&Mo.v);
    pics_take();
    list_t *l = &Mo.l;
    if (Mo.v.version == l->built && l->built_w == s_px1)
        return;
    l->built = Mo.v.version, l->built_w = s_px1;
    char was[48];
    snprintf(was, sizeof was, "%s", Mo.focus_key);
    const int sure = l->sure;
    l->lines = 0, s_trow_n = 0;
    float y = 0;
    /* the chooser (the mod being imported has several parts): its tree, then Cancel and IMPORT */
    if (Mo.v.choosing) {
        y = tree_lines(l, "", -1, y);
        l->line[l->lines++] = (line_t){LK_ACTS, -1, 0, 0, 0, y, ACTS_H};
        y += ACTS_H;
    }
    if (Mo.v.count > 0 && l->lines < LINES_MAX) {
        l->line[l->lines++] = (line_t){LK_NOTE, -1, 0, 0, 0, y, NOTE_H};
        y += NOTE_H;
    }
    for (int i = 0; i < Mo.v.count && l->lines < LINES_MAX; i++) {
        l->line[l->lines++] = (line_t){LK_CARD, i, 0, 0, 0, y, CARD_H};
        y += CARD_H;
        if (Mo.v.rows[i].tree_open)
            y = tree_lines(l, Mo.v.rows[i].id, i, y);
    }
    /* the Mods folder's files that are no mod yet: under their heading, each ready to import */
    if (Mo.v.waiting > 0 && l->lines < LINES_MAX - 1) {
        l->line[l->lines++] = (line_t){LK_HEAD, -1, 0, 0, 0, y, HEAD_H};
        y += HEAD_H;
    }
    for (int i = 0; i < Mo.v.waiting && l->lines < LINES_MAX; i++) {
        l->line[l->lines++] = (line_t){LK_WAIT, i, 0, 0, 0, y, WAIT_H};
        y += WAIT_H;
    }
    l->content = y;
    int at = -1;
    char k[48];
    for (int i = 0; was[0] && i < l->lines && at < 0; i++)
        if (focusable(&l->line[i]) && (key_of(i, k, sizeof k), !strcmp(k, was)))
            at = i;
    if (at < 0)
        at = nearest_row(l, l->focus);                     /* (a removed card: the next takes its place) */
    const int chips = l->in_chips, had = l->focus >= 0, same = at >= 0 && at == l->focus;
    l->focus = -1;
    if (at >= 0)
        focus_line(l, at, had);
    l->sure = same ? sure : 0;
    /* (the chips had the focus only because the list was empty, an import's or the chooser's end: the first line
     * takes it; while a mod is read, Cancel) */
    l->in_chips = (chips && !(Mo.chips_forced && at >= 0)) || at < 0;
    Mo.chips_forced = at < 0;
    if (at < 0 && Mo.v.importing)
        l->chip = CH_STOP;
    if (at >= 0)
        key_of(at, Mo.focus_key, sizeof Mo.focus_key);
}
static void mods_focus(int line, int glide_it, int pad)
{
    focus_line(&Mo.l, line, glide_it);
    if (Mo.l.focus >= 0)
        key_of(Mo.l.focus, Mo.focus_key, sizeof Mo.focus_key);
    Mo.l.pad_focus = pad;
}
static void mods_act(int act, const mc_mod *m)
{
    char id[sizeof m->id];   /* (a copy: the act may change the rows the id is in) */
    snprintf(id, sizeof id, "%s", m ? m->id : "");
    if (menu_mods_act)
        menu_mods_act(act, id, "");
}
/* a tree's row ticked (MC_TICK) or opened (MC_OPEN) */
static void tree_act(int act, int line)
{
    const mc_tree_row *r = trow_at(line);
    if (!r || !menu_mods_act)
        return;
    char id[16], node[16];
    snprintf(id, sizeof id, "%s", tree_id(&Mo.l.line[line]));
    snprintf(node, sizeof node, "%d", r->node);
    menu_mods_act(act, id, node);
}
static int mods_busy(void) { return Mo.v.importing || Mo.v.choosing; }   /* (the launcher's !Idle: Import and Folder wait) */
static int mods_chips(void) { return Mo.v.importing ? 4 : 3; }
/* a waiting file's line: its file ("" none) */
static const mc_waiting *wait_at(int line)
{
    const int r = row_at(&Mo.l, line);
    return kind_at(&Mo.l, line) == LK_WAIT && r >= 0 && r < Mo.v.waiting ? &Mo.v.waits[r] : NULL;
}
/* a waiting file imported: looked at as a picked one is (MC_ADD_PATH: the chooser, or the import) */
static void wait_import(int line)
{
    const mc_waiting *w = wait_at(line);
    char path[sizeof w->path];
    if (!w || mods_busy() || !menu_mods_act)
        return;
    snprintf(path, sizeof path, "%s", w->path);   /* (a copy: the act may change the list it is in) */
    menu_mods_act(MC_ADD_PATH, "", path);
}
static void mods_chip(int c)
{
    if (c == CH_ADD_FILE && !mods_busy())
        mods_act(MC_ADD_FILE, NULL);
    else if (c == CH_ADD_FOLDER && !mods_busy())
        mods_act(MC_ADD_FOLDER, NULL);
    else if (c == CH_SHOW)
        mods_act(MC_SHOW, NULL);
    else if (c == CH_STOP && Mo.v.importing)
        mods_act(MC_CANCEL, NULL);
}
/* the chooser's buttons: Cancel, or IMPORT (with a part ticked) */
static void mods_choice(int which)
{
    if (which == 0)
        mods_act(MC_CANCEL, NULL);
    else if (Mo.any_on)
        mods_act(MC_IMPORT, NULL);
}
/* a card's Stat pack (a pack made of its car data) or, once made, Show pack (the Balance page at it): 1 to go there */
static int mods_pack(const mc_mod *m)
{
    if (!m)
        return 0;
    if (m->pack[0]) {
        snprintf(Mo.to_pack, sizeof Mo.to_pack, "%s", m->pack);
        return 1;
    }
    if (m->can_pack)
        mods_act(MC_PACK, m);
    return 0;
}

/* ---- BALANCE: the view and its lines (built in, then the player's, a heading each) ---- */
static const mc_pack *pack_at(int line)
{
    const int r = row_at(&Ba.l, line);
    return kind_at(&Ba.l, line) == LK_PACK && r >= 0 && r < Ba.v.count ? &Ba.v.rows[r] : NULL;
}
static void balance_refresh(void)
{
    test_hooks();
    if (!menu_balance_get) {
        memset(&Ba.v, 0, sizeof Ba.v);
        Ba.l.lines = 0, Ba.l.focus = -1;
        return;
    }
    menu_balance_get(&Ba.v);
    list_t *l = &Ba.l;
    if (Ba.v.version == l->built)
        return;
    l->built = Ba.v.version;
    l->lines = 0;
    float y = 0;
    int group = -1;
    for (int i = 0; i < Ba.v.count && l->lines + 2 <= LINES_MAX; i++) {
        const int g = Ba.v.rows[i].group == MC_PACK_YOURS;
        if (g != group) {
            group = g;
            l->line[l->lines++] = (line_t){LK_HEAD, -1, 0, 0, 0, y, HEAD_H};
            y += HEAD_H;
        }
        l->line[l->lines++] = (line_t){LK_PACK, i, 0, 0, 0, y, PACK_H};
        y += PACK_H;
    }
    l->content = y;
    int at = -1;
    const char *want = Ba.want[0] ? Ba.want : Ba.focus_name;
    for (int i = 0; want[0] && i < l->lines && at < 0; i++)
        if (l->line[i].kind == LK_PACK && !strcmp(Ba.v.rows[l->line[i].row].name, want))
            at = i;
    if (at >= 0 && Ba.want[0])
        Ba.want[0] = 0, l->in_chips = 0;                   /* (Show pack's pack is there: focused) */
    else if (Ba.want[0])
        for (int i = 0; Ba.focus_name[0] && i < l->lines && at < 0; i++)
            if (l->line[i].kind == LK_PACK && !strcmp(Ba.v.rows[l->line[i].row].name, Ba.focus_name))
                at = i;
    if (at < 0)
        at = nearest_row(l, l->focus);
    const int chips = l->in_chips, had = l->focus >= 0;
    l->focus = -1;
    if (at >= 0)
        focus_line(l, at, had);
    l->in_chips = chips || at < 0;
    if (at >= 0)
        snprintf(Ba.focus_name, sizeof Ba.focus_name, "%s", Ba.v.rows[l->line[at].row].name);
}
static void balance_focus(int line, int glide_it)
{
    focus_line(&Ba.l, line, glide_it);
    const mc_pack *p = pack_at(Ba.l.focus);
    if (p)
        snprintf(Ba.focus_name, sizeof Ba.focus_name, "%s", p->name);
    Ba.want[0] = 0;
}
static int pack_removable(const mc_pack *p) { return p && p->group == MC_PACK_YOURS && p->file[0]; }
static void balance_chip(int c)
{
    if (!menu_balance_act)
        return;
    if (c == 0)
        menu_balance_act(MB_ADD, -1);
    else if (c == 1)
        menu_balance_act(MB_SHOW, -1);
}

/* ---- the pages' entries (menu_create.h) ---- */
void mc_enter(int page, double now)
{
    s_now = now;
    test_hooks();
    if (page == MC_PAGE_MODS) {
        list_enter(&Mo.l, now);
        Mo.tag_over = -1;
        title_art_venues_release();                        /* (the cards' course pictures made again as they show) */
        if (menu_mods_act)
            menu_mods_act(MC_READ, "", "");                /* (the list shown meanwhile is the last one read) */
        mods_refresh();
        if (Mo.l.focus < 0)
            Mo.l.in_chips = 1;
    } else {
        const int to_pack = Mo.to_pack[0] != 0;
        if (to_pack)   /* a card's Show pack: the page at that pack (once the list has it: the scan may still run) */
            snprintf(Ba.want, sizeof Ba.want, "%s", Mo.to_pack), Mo.to_pack[0] = 0;
        list_enter(&Ba.l, now);
        if (menu_balance_act)
            menu_balance_act(MB_READ, -1);
        balance_refresh();
        if (Ba.l.focus < 0)
            Ba.l.in_chips = 1;
    }
}
const char *mc_row_value(int page)
{
    if (page != MC_PAGE_MODS)
        return "";
    test_hooks();
    if (!menu_mods_get)
        return "";
    mods_refresh();
    int on = 0;
    for (int i = 0; i < Mo.v.count; i++)
        on += Mo.v.rows[i].on != 0;
    if (on)
        snprintf(s_row_value[0], sizeof s_row_value[0], "%d on", on);
    else
        s_row_value[0][0] = 0;
    return s_row_value[0];
}
void mc_tune(void)
{
    menu_tune_float("create.panel", s_panel, 2, 0, 0, "MODS' and BALANCE's list: its width at most (1080ths), the share of the picture's width it ends before");
}

/* ---- the pad ---- */
static void mods_click(int it, uint32_t btn);
static void balance_click(int it, uint32_t btn);
static int s_to_balance;   /* a card's Show pack, taken by mc_update's return */
/* Remove on the focused line, asked (Remove or Keep), or done */
static void remove_now(int mods)
{
    list_t *l = mods ? &Mo.l : &Ba.l;
    l->sure = 0;
    if (mods) {
        const mc_mod *m = mod_at(l->focus);
        if (m)
            mods_act(MC_REMOVE, m);
        Mo.focus_key[0] = 0;                               /* (the next card takes the focus: mods_refresh) */
    } else if (menu_balance_act && pack_removable(pack_at(l->focus))) {
        menu_balance_act(MB_REMOVE, row_at(l, l->focus));
        Ba.focus_name[0] = 0;
    }
}
static int mods_line_pad(list_t *l, uint32_t pr, uint32_t step)
{
    const int k = kind_at(l, l->focus);
    if (k == LK_CARD) {
        const mc_mod *m = mod_at(l->focus);
        if (!m)
            return GUI_STAY;
        if (pr & MENU_BTN_OK)
            mods_act(m->on ? MC_OFF : MC_ON, m);
        else if ((step & MENU_BTN_RIGHT) && m->tree && !m->tree_open)
            mods_act(MC_TREE, m);
        else if ((step & MENU_BTN_LEFT) && m->tree && m->tree_open)
            mods_act(MC_TREE, m);
        else if (pr & (MENU_BTN_L | MENU_BTN_R)) {
            const int first = m == &Mo.v.rows[0], last = m == &Mo.v.rows[Mo.v.count - 1];
            if ((pr & MENU_BTN_L) ? !first : !last)
                mods_act((pr & MENU_BTN_L) ? MC_UP : MC_DOWN, m);
        } else if (pr & MENU_BTN_Y)
            l->sure = 1;
        else if (pr & MENU_BTN_CRIGHT)
            return mods_pack(m) ? MC_TO_BALANCE : GUI_STAY;
    } else if (k == LK_TREE) {
        const mc_tree_row *r = trow_at(l->focus);
        if ((pr & MENU_BTN_OK) && r->box && s_trow_edit[l->line[l->focus].t] && !r->text)
            tree_act(MC_TICK, l->focus);
        else if ((pr & MENU_BTN_OK) && r->arrow && (r->text || !r->box))
            tree_act(MC_OPEN, l->focus);                   /* (a text file, or a folder of only those: it opens) */
        else if ((step & MENU_BTN_RIGHT) && r->arrow && !r->open)
            tree_act(MC_OPEN, l->focus);
        else if ((step & MENU_BTN_LEFT) && r->arrow && r->open)
            tree_act(MC_OPEN, l->focus);
    } else if (k == LK_WAIT) {
        if (pr & MENU_BTN_OK)
            wait_import(l->focus);
    } else if (k == LK_ACTS) {
        if (step & MENU_BTN_LEFT)
            Mo.act = 0;
        else if (step & MENU_BTN_RIGHT)
            Mo.act = 1;
        else if (pr & MENU_BTN_OK)
            mods_choice(Mo.act);
    }
    return GUI_STAY;
}
int mc_update(int page, double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    (void)held;
    s_now = now;
    const int mods = page == MC_PAGE_MODS;
    list_t *l = mods ? &Mo.l : &Ba.l;
    if (mods)
        mods_refresh();
    else
        balance_refresh();
    l->chip_n = mods ? mods_chips() : 2;
    if (l->chip >= l->chip_n)
        l->chip = l->chip_n - 1;
    if (mods) {   /* the tag under the pointer (its reasons float under it) */
        const int id = l->pvalid ? menu_gx_hit(l->px, l->py, NULL, NULL) : -1;
        Mo.tag_over = id >= HM_TAG && id <= HM_END ? (id - HM_TAG) & 0x7F : -1;
        Mo.tag_code = id >= HM_CODE && id <= HM_END;
    }
    if (l->click) {
        const int it = l->click;
        const uint32_t b = l->click_btn;
        l->click = 0;
        if (mods)
            mods_click(it, b);
        else
            balance_click(it, b);
    }
    if (s_to_balance) {
        s_to_balance = 0;
        return MC_TO_BALANCE;
    }
    if (l->leave) {
        l->leave = 0;
        return GUI_LEAVE;
    }
    /* Remove asked: A removes, B (or Y again) keeps */
    if (l->sure) {
        if (pr & MENU_BTN_OK)
            remove_now(mods);
        else if (pr & (MENU_BTN_BACK | MENU_BTN_Y))
            l->sure = 0;
        if (pr & (MENU_BTN_OK | MENU_BTN_BACK | MENU_BTN_Y))
            return GUI_STAY;
    }
    if (pr & MENU_BTN_BACK) {
        if (mods && Mo.v.choosing) {                       /* (the chooser shows: B is its Cancel) */
            mods_act(MC_CANCEL, NULL);
            return GUI_STAY;
        }
        return GUI_LEAVE;
    }
    const uint32_t step = pr | (repeat & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT | MENU_BTN_RIGHT));
    if (pr & MENU_BTN_X) {
        if (mods)
            mods_chip(CH_ADD_FILE);
        else
            balance_chip(0);
        return GUI_STAY;
    }
    if (pr & MENU_BTN_Z) {
        if (mods)
            mods_act(MC_SHOW, NULL);
        else
            balance_chip(1);
        return GUI_STAY;
    }
    if (l->in_chips) {   /* the chips' line */
        if ((step & MENU_BTN_LEFT) && l->chip > 0)
            l->chip--;
        else if ((step & MENU_BTN_RIGHT) && l->chip < l->chip_n - 1)
            l->chip++;
        else if ((step & MENU_BTN_DOWN) && first_row(l) >= 0) {
            const int at = l->focus >= 0 ? l->focus : first_row(l);
            if (mods)
                mods_focus(at, 0, 1);
            else
                balance_focus(at, 0);
        } else if (pr & MENU_BTN_OK) {
            if (mods)
                mods_chip(l->chip);
            else
                balance_chip(l->chip);
        }
        return GUI_STAY;
    }
    if (l->focus < 0)
        return GUI_STAY;
    if (step & MENU_BTN_UP) {
        const int at = step_rows(l, l->focus, -1);
        if (at == l->focus)
            l->in_chips = 1, l->sure = 0;                  /* (past the first: the chips) */
        else if (mods)
            mods_focus(at, 1, 1);
        else
            balance_focus(at, 1);
    } else if (step & MENU_BTN_DOWN) {
        if (mods)
            mods_focus(step_rows(l, l->focus, 1), 1, 1);
        else
            balance_focus(step_rows(l, l->focus, 1), 1);
    } else if (mods)
        return mods_line_pad(l, pr, step);
    else if ((pr & MENU_BTN_Y) && pack_removable(pack_at(l->focus)))
        l->sure = 1;
    return GUI_STAY;
}

/* ---- the pointer ---- */
static void wheel(list_t *l, uint32_t btn, float line_h)
{
    scroll_to(l, l->top_to + ((btn & MENU_BTN_RIGHT) ? -line_h : line_h));
}
static void hint_press(list_t *l, int slot, int mods)
{
    const uint32_t b = l->hint_btn[slot];
    if (b & MENU_BTN_BACK) {
        if (l->sure)
            l->sure = 0;
        else if (mods && Mo.v.choosing)
            mods_act(MC_CANCEL, NULL);
        else
            l->leave = 1;
    } else if (b & MENU_BTN_Y)
        l->sure = 1;
    else if ((b & MENU_BTN_OK) && l->sure)
        remove_now(mods);
    else if (b & MENU_BTN_X)
        mods ? mods_chip(CH_ADD_FILE) : balance_chip(0);
    else if (b & MENU_BTN_Z)
        mods ? mods_act(MC_SHOW, NULL) : balance_chip(1);
    else if (mods && (b & MENU_BTN_CRIGHT))
        s_to_balance = mods_pack(mod_at(l->focus));
    else if (mods && (b & (MENU_BTN_OK | MENU_BTN_LEFT | MENU_BTN_RIGHT)))
        mods_line_pad(l, b & MENU_BTN_OK, b & (MENU_BTN_LEFT | MENU_BTN_RIGHT));
}
static void mods_click(int it, uint32_t btn)
{
    list_t *l = &Mo.l;
    if (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {   /* the wheel: the list scrolls (up: RIGHT) */
        wheel(l, btn, CARD_H);
        return;
    }
    if (it >= HM_CHIP && it < HM_CHIP + CHIPS) {
        l->in_chips = 1, l->chip = it - HM_CHIP;
        mods_chip(l->chip);
    } else if (it >= HM_HINT && it < HM_HINT + HINTS)
        hint_press(l, it - HM_HINT, 1);
    else if ((it == HM_UP || it == HM_DOWN) && mod_at(l->focus))
        mods_act(it == HM_UP ? MC_UP : MC_DOWN, mod_at(l->focus));
    else if (it == HM_REMOVE && mod_at(l->focus))
        l->sure = 1;
    else if (it == HM_SURE && l->sure)
        remove_now(1);
    else if (it == HM_KEEP)
        l->sure = 0;
    else if (it == HM_PACK)
        s_to_balance = mods_pack(mod_at(l->focus));
    else if (it == HM_CANCEL || it == HM_IMPORT)
        mods_choice(it == HM_IMPORT);
    else if (it == HM_WAIT)
        wait_import(l->focus);
    else if (it >= HM_TICK && it < HM_TAG) {   /* a card's switch, a tree row's tick */
        const int line = it - HM_TICK;
        mods_focus(line, 1, 0);
        if (mod_at(line))
            mods_act(mod_at(line)->on ? MC_OFF : MC_ON, mod_at(line));
        else if (trow_at(line) && trow_at(line)->box && s_trow_edit[l->line[line].t])
            tree_act(MC_TICK, line);
    } else if (it >= HM_LINE && it < HM_TICK) {   /* a card's face (its tree), a tree row's arrow, words */
        const int line = it - HM_LINE;
        mods_focus(line, 1, 0);
        if (mod_at(line) && mod_at(line)->tree)
            mods_act(MC_TREE, mod_at(line));
        else if (kind_at(l, line) == LK_TREE && trow_at(line)->arrow)
            tree_act(MC_OPEN, line);
    } else if (it >= HM_TAG && it <= HM_END)
        mods_focus((it - HM_TAG) & 0x7F, 1, 0);
}
static void balance_click(int it, uint32_t btn)
{
    list_t *l = &Ba.l;
    if (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {
        wheel(l, btn, PACK_H);
        return;
    }
    if (it >= HB_CHIP && it < HB_CHIP + 2) {
        l->in_chips = 1, l->chip = it - HB_CHIP;
        balance_chip(l->chip);
    } else if (it >= HB_HINT && it < HB_HINT + HINTS)
        hint_press(l, it - HB_HINT, 0);
    else if (it == HB_REMOVE && pack_removable(pack_at(l->focus)))
        l->sure = 1;
    else if (it == HB_SURE && l->sure)
        remove_now(0);
    else if (it == HB_KEEP)
        l->sure = 0;
    else if (it >= HB_ROW && it <= HB_END)
        balance_focus(it - HB_ROW, 1);
}
int mc_pointer_at(int page, float x, float y, int *look)
{
    *look = 0;
    const int id = menu_gx_hit(x, y, NULL, NULL);
    const int lo = page == MC_PAGE_MODS ? HM_CHIP : HB_CHIP, hi = page == MC_PAGE_MODS ? HM_END : HB_END;
    if (id < lo || id > hi)
        return -1;
    if (id == HM_PANEL || id == HB_PANEL)
        return id;   /* (the plain pointer: the wheel only) */
    *look = 1;
    return id;
}
int mc_hover(int page, int it, int apply)
{
    if (page == MC_PAGE_MODS) {
        list_t *l = &Mo.l;
        int line = -1;
        if (it >= HM_TAG && it <= HM_END)
            line = (it - HM_TAG) & 0x7F;
        else if (it >= HM_LINE && it < HM_TAG)
            line = (it - HM_LINE) & 0xFF;
        if (line >= 0 && line < l->lines && focusable(&l->line[line])) {
            if (apply && (line != l->focus || l->in_chips))
                mods_focus(line, 1, 0);
            return 1;
        }
        if (it >= HM_CHIP && it < HM_CHIP + mods_chips()) {
            if (apply)
                l->in_chips = 1, l->chip = it - HM_CHIP;
            return 1;
        }
        return it >= HM_UP && it <= HM_WAIT;
    }
    list_t *l = &Ba.l;
    if (it >= HB_ROW && it <= HB_END && pack_at(it - HB_ROW)) {
        if (apply && (it - HB_ROW != l->focus || l->in_chips))
            balance_focus(it - HB_ROW, 1);
        return 1;
    }
    if (it >= HB_CHIP && it < HB_CHIP + 2) {
        if (apply)
            l->in_chips = 1, l->chip = it - HB_CHIP;
        return 1;
    }
    return it >= HB_REMOVE && it <= HB_KEEP;
}
void mc_click(int page, int item, uint32_t button)
{
    list_t *l = page == MC_PAGE_MODS ? &Mo.l : &Ba.l;
    l->click = item, l->click_btn = button;
}
void mc_pointer(int page, float x, float y, int valid, int held, float wheel_turns)
{
    list_t *l = page == MC_PAGE_MODS ? &Mo.l : &Ba.l;
    l->px = x, l->py = y, l->pvalid = valid, l->pheld = held & 1;
    if (wheel_turns != 0)
        scroll_to(l, l->top_to - wheel_turns * (page == MC_PAGE_MODS ? CARD_H : PACK_H));
}

/* ---- drawing ---- */
/* a chip: a surface button of the chips' line (D's 6 corners), toned when it has the focus, dim and taking no click
 * when it cannot be pressed now; returns its right end */
/* the driver's tree: a chip's or a button's key by its pointer item (its act's name: MODS' CH_* lower case, BALANCE's) */
static const char *item_key(int id)
{
    switch (id) {
    case HM_CHIP + CH_ADD_FOLDER: return "add_folder";
    case HM_CHIP + CH_ADD_FILE: return "add_file";
    case HM_CHIP + CH_SHOW: case HB_CHIP + 1: return "show";
    case HM_CHIP + CH_STOP: return "stop";
    case HB_CHIP: return "add";
    case HM_KEEP: case HB_KEEP: return "keep";
    case HM_SURE: case HB_SURE: return "sure";
    case HM_REMOVE: case HB_REMOVE: return "remove";
    case HM_PACK: return "pack";
    case HM_IMPORT: case HM_WAIT: return "import";
    case HM_CANCEL: return "cancel";
    default: return "item";
    }
}
static float chip_can(float x, const char *word, int id, int focused, float a, int can)
{
    const float size = 28, pad = 18, h = 48, w = m2_tw(MENU_UI, word, size) + 2 * pad;
    m2_group(0, 1, a);
    m2_rrect(x, CHIP_Y - h / 2, x + w, CHIP_Y + h / 2, 6, with_a(focused ? 0x2E322EFFu : RAISED, a));
    if (focused) {   /* D's pad mark: a ring in the text colour over a gap of the ground (it reads on a bright race too) */
        m2_ring(x - 7, CHIP_Y - h / 2 - 7, x + w + 7, CHIP_Y + h / 2 + 7, 12, 5, with_a(TC(MENU_BLACK), a));
        m2_ring(x - 5, CHIP_Y - h / 2 - 5, x + w + 5, CHIP_Y + h / 2 + 5, 10, 2, with_a(TC(MENU_WHITE), a));
    }
    m2_tx(x + pad, CHIP_Y, MENU_UI, word, size, 0, can ? TC(MENU_WHITE) : TC(MENU_FAINT));
    if (can)
        m2_hit(id, x - 4, CHIP_Y - h / 2 - 4, x + w + 4, CHIP_Y + h / 2 + 4);
    if (MT_ON) {
        mt_node_(item_key(id), MT_BUTTON, word, can ? id : 0, MT_IF(focused, MT_FOCUSED) | MT_IF(!can, MT_DISABLED), NULL);
        m2_tree_rect(x - 4, CHIP_Y - h / 2 - 4, x + w + 4, CHIP_Y + h / 2 + 4);
    }
    return x + w;
}
static float chip(float x, const char *word, int id, int focused, float a) { return chip_can(x, word, id, focused, a, 1); }
/* a button on a line (the launcher's secondary, primary and danger buttons): its width, or drawn with its right end at
 * x1 (the line's middle y); `look` 0 secondary, 1 primary, 2 danger; `ring` the pad's mark */
enum { BT_SECONDARY, BT_PRIMARY, BT_DANGER };
static float button_w(const char *word) { return m2_tw(MENU_UI, word, 26) + 32; }
static float button(float x1, float y, const char *word, int id, int look, int can, int ring, float a)
{
    const float w = button_w(word), x0 = x1 - w, h = 44;
    m2_group(0, 1, a);
    const uint32_t fill = look == BT_PRIMARY && can ? TC(MENU_ACCENT) : look == BT_DANGER ? DANGER_TINT : 0x2E322EFFu;
    m2_rrect(x0, y - h / 2, x1, y + h / 2, 6, with_a(fill, a));
    if (look == BT_DANGER)
        m2_ring(x0, y - h / 2, x1, y + h / 2, 6, 2, with_a(DANGER, a));
    if (ring) {
        m2_ring(x0 - 7, y - h / 2 - 7, x1 + 7, y + h / 2 + 7, 12, 5, with_a(TC(MENU_BLACK), a));
        m2_ring(x0 - 5, y - h / 2 - 5, x1 + 5, y + h / 2 + 5, 10, 2, with_a(TC(MENU_WHITE), a));
    }
    const uint32_t ink = !can ? TC(MENU_FAINT) : look == BT_PRIMARY ? TC(MENU_BLACK) : TC(MENU_WHITE);
    m2_tx(x0 + 16, y, MENU_UI, word, 26, 0, with_a(ink, a));
    if (can && id)
        m2_hit(id, x0 - 4, y - h / 2 - 4, x1 + 4, y + h / 2 + 4);
    if (MT_ON) {
        mt_node_(item_key(id), MT_BUTTON, word, can ? id : 0, MT_IF(ring, MT_FOCUSED) | MT_IF(!can, MT_DISABLED), NULL);
        m2_tree_rect(x0 - 4, y - h / 2 - 4, x1 + 4, y + h / 2 + 4);
    }
    return x0;
}
/* a control's hint: the button's glyph, then its word (Replays' hint) */
static void hint(list_t *l, float *x, unsigned action, const char *word, uint32_t btn, int slot, int base, float a)
{
    if (slot >= HINTS)
        return;
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
    const float h = 52, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float total = kw + gap + ww, x0 = *x, y = HINT_Y;
    m2_group(0, 1, a);
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    l->hint_btn[slot] = btn;
    if (btn)   /* (a hint with no action takes no click: MODS' Move, L and R) */
        m2_hit(base + slot, x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    if (MT_ON) {
        mt_node_(menu_hint_key(action), MT_BUTTON, word, btn ? base + slot : 0, 0, NULL);
        m2_tree_rect(x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    }
    *x = x0 + total + 34;
}
/* the page's frame: the word at the anchor's place, the panel, the slab under the focused line; returns the fold */
static float frame(const char *word, list_t *l, float appear, int word_at_rest, float aspect, uint32_t picture_width,
                   int panel_id, float *a_out)
{
    s_W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    float r = PX0 + s_panel[0];
    if (r > s_panel[1] * s_W)
        r = s_panel[1] * s_W;
    s_px1 = r < PX0 + 760 ? PX0 + 760 : r;
    const float a = clamp01(appear * 1.5f);
    m2_group(0, 1, word_at_rest && appear >= 0.999f ? 1 : 0);
    m2_tx(GUI_ANCHOR_X, GUI_ANCHOR_Y, MENU_DISPLAY, word, GUI_ANCHOR_SIZE, 0, TC(MENU_WHITE));
    if (word_at_rest && appear >= 0.999f)
        mt_node("heading", MT_TEXT, word, 0, 0, NULL);
    const float f = opt_reduced() ? 1 : ease(appear);
    m2_group(PX0, f, a);
    m2_rrect(PX0, PY0, s_px1, PY1, 14, WELL);
    m2_hit(panel_id, PX0, PY0, s_px1, PY1);
    if (l->focus >= 0 && l->focus < l->lines && l->line[l->focus].kind != LK_ACTS) {   /* the slab under the focused line, gliding */
        const float top = top_now(l), h = l->line[l->focus].h;
        const float fy = LIST_Y0 + glide(l->focus_from, l->focus_to, l->t_focus, T_QUICK) - top;
        float y0 = fy + 4, y1 = fy + h - 4;
        y0 = y0 < LIST_Y0 ? LIST_Y0 : y0, y1 = y1 > LIST_Y1 ? LIST_Y1 : y1;
        if (y1 > y0) {
            /* (the focus on the chips: the slab stays, a tone quieter; solid tones only over the panel) */
            m2_rrect(PX0 + 16, y0, s_px1 - 30, y1, 6, l->in_chips ? SURFACE : RAISED);
            if (!l->in_chips)
                m2_plate(PX0 + 16, (y0 + y1) / 2, 10, y1 - y0 > 44 ? 36 : y1 - y0 - 8, TC(MENU_ACCENT));
        }
    }
    *a_out = a;
    return f;
}
/* a line's alpha at the list's ends (its fade as it leaves the panel) */
static float edge_alpha(float y, float h)
{
    return clamp01(y < LIST_Y0 ? 1 - (LIST_Y0 - y) / h : y + h > LIST_Y1 ? 1 - (y + h - LIST_Y1) / h : 1);
}
/* the scroll bar's asks (menu_ui.h mui_bar, in 1080ths): a drag there at once, a page as the list's glide, the wheel's
 * turns a line a notch (as the wheel's clicks); before the list's top is read */
static void bar_take(list_t *l, float line_h)
{
    float at, turns;
    const int a = mui_bar_take(&l->bar, &at, &turns);
    const float room = LIST_Y1 - LIST_Y0, most = l->content > room ? l->content - room : 0;
    if (a & MUI_BAR_DRAG)
        l->top_from = l->top_to = at < 0 ? 0 : at > most ? most : at, l->t_scroll = s_now;
    else if (a & MUI_BAR_PAGE)
        scroll_to(l, at);
    if (a & MUI_BAR_WHEEL)
        scroll_to(l, l->top_to - turns * line_h);
}
static void scroll_bar(list_t *l)
{
    mui_bar_draw(&l->bar, s_px1 - 14, LIST_Y0, LIST_Y1, l->content, LIST_Y1 - LIST_Y0, top_now(l), 1, m2_rrect);
}

/* a picture's part uv in the box x0 y0 x1 y1 (1080ths), cut to the list's ends (its uv with it) */
static void picture_uv(menu_gx_image im, float x0, float y0, float x1, float y1, const float uv_in[4], uint32_t tint)
{
    if (!im || menu_gx_mask_pass || y1 <= y0)
        return;
    const float h = y1 - y0;
    float uv[4] = {uv_in[0], uv_in[1], uv_in[2], uv_in[3]};
    if (y0 < LIST_Y0)
        uv[1] = uv_in[1] + (uv_in[3] - uv_in[1]) * (LIST_Y0 - y0) / h, y0 = LIST_Y0;
    if (y1 > LIST_Y1)
        uv[3] = uv_in[3] - (uv_in[3] - uv_in[1]) * (y1 - LIST_Y1) / h, y1 = LIST_Y1;
    if (y1 <= y0)
        return;
    menu_gx_image_rect(m2_x_efb(x0), m2_y_efb(y0), m2_x_efb(x1), m2_y_efb(y1), im, uv, tint);
}
static void picture(menu_gx_image im, float x0, float y0, float x1, float y1, uint32_t tint)
{
    static const float whole[4] = {0, 0, 1, 1};
    picture_uv(im, x0, y0, x1, y1, whole, tint);
}
/* a tree's tick: all (a check), some (a bar) or none (an outline) */
static void tick_box(float x, float y, int tick, int can, float a)
{
    const float s = 28;
    const uint32_t on = can ? TC(MENU_ACCENT) : 0x2E5A38FFu;
    if (tick == 0) {
        m2_ring(x, y - s / 2, x + s, y + s / 2, 6, 2, with_a(can ? TC(MENU_DIM) : TC(MENU_FAINT), a));
        return;
    }
    m2_rrect(x, y - s / 2, x + s, y + s / 2, 6, with_a(on, a));
    if (tick == 1)
        m2_line(x + 7, y, x + s - 7, y, 3.5f, with_a(TC(MENU_BLACK), a));
    else {
        m2_line(x + 6, y + 1, x + 12, y + 7, 3.5f, with_a(TC(MENU_BLACK), a));
        m2_line(x + 12, y + 7, x + s - 6, y - 7, 3.5f, with_a(TC(MENU_BLACK), a));
    }
}
/* an arrow that turns open: right shut, down open */
static void arrow(float cx, float cy, int open, uint32_t c, float a)
{
    if (open) {
        m2_line(cx - 7, cy - 3, cx, cy + 4, 2.5f, with_a(c, a));
        m2_line(cx, cy + 4, cx + 7, cy - 3, 2.5f, with_a(c, a));
    } else {
        m2_line(cx - 3, cy - 7, cx + 4, cy, 2.5f, with_a(c, a));
        m2_line(cx + 4, cy, cx - 3, cy + 7, 2.5f, with_a(c, a));
    }
}
/* a tag: a small chip of state ("Single player" amber on its tint, "Code not used" quiet); returns its right end */
static float tag(float x, float y, const char *word, int warn, int id, float a, float e)
{
    const float tw = m2_tw(MENU_UI, word, 24) + 24;
    m2_rrect(x, y - 17, x + tw, y + 17, 6, with_a(warn ? WARN_TINT : RAISED, a));
    m2_tx(x + 12, y, MENU_UI, word, 24, 0, with_a(warn ? WARN : TC(MENU_DIM), e));
    m2_hit(id, x, y - 17, x + tw, y + 17);
    if (MT_ON) {   /* (a tag: its reasons show on the pointer) */
        mt_node_(warn ? "single" : "code", MT_TEXT, word, id, 0, NULL);
        m2_tree_rect(x, y - 17, x + tw, y + 17);
    }
    return x + tw;
}
/* the picture box of a card: the mod's own picture, else the disc's picture of the first course it touches (filling
 * the box), else its name's first letter on the Raised tone */
static void card_picture(const mc_mod *m, float px0, float py0, float px1, float py1, float a, float e)
{
    const pic_t *p = pic_of(m->id);
    const uint32_t tint = (m->on ? 0xFFFFFF00u : 0x5A5A5A00u) | (uint32_t)(255 * clamp01(a) + 0.5f);   /* (off: darker) */
    if (p && p->im && m->picture) {
        m2_rrect(px0, py0, px1, py1, 9, with_a(SURFACE, a));
        /* the picture filling the box (UniformToFill), its middle kept */
        const float A = (float)p->w / (float)p->h, B = PIC_W / PIC_H;
        float uv[4] = {0, 0, 1, 1};
        if (A > B)
            uv[0] = (1 - B / A) / 2, uv[2] = 1 - uv[0];
        else
            uv[1] = (1 - A / B) / 2, uv[3] = 1 - uv[1];
        picture_uv(p->im, px0, py0, px1, py1, uv, tint);
        return;
    }
    for (int k = 0; k < 4 && m->course[k] >= 0 && !menu_gx_mask_pass; k++) {
        float uv[4];
        const menu_gx_image im = title_art_venue(m->course[k], uv);
        if (!im)
            continue;
        int iw = 1, ih = 1;
        menu_gx_image_size(im, &iw, &ih);
        const float A = (float)iw * (uv[2] - uv[0]) / ((float)ih * (uv[3] - uv[1])), B = PIC_W / PIC_H;
        if (B < A) {
            const float c = (1 - B / A) / 2 * (uv[2] - uv[0]);
            uv[0] += c, uv[2] -= c;
        } else {
            const float c = (1 - A / B) / 2 * (uv[3] - uv[1]);
            uv[1] += c, uv[3] -= c;
        }
        m2_rrect(px0, py0, px1, py1, 9, with_a(SURFACE, a));
        picture_uv(im, px0, py0, px1, py1, uv, tint);   /* (its top row at the box's top, as Quick Play's cards draw it) */
        return;
    }
    m2_rrect(px0, py0, px1, py1, 9, with_a(RAISED, a));
    m2_tx((px0 + px1) / 2, (py0 + py1) / 2, MENU_UI, m->initial[0] ? m->initial : "M", 48, 2, with_a(TC(MENU_FAINT), e));
}
/* a mod's card: its picture, its name (an arrow where it has a tree), its tags, then at its right end the focused
 * card's Stat pack or Show pack, the focused card's up and down and Remove (or Remove and Keep), and last its switch */
static void draw_card(int line, float y, float a, float e)
{
    const mc_mod *m = mod_at(line);
    if (!m)
        return;
    const list_t *l = &Mo.l;
    const int focused = line == l->focus && !l->in_chips, ids = line < 256, tag_ids = line < 128;
    const float x0 = PX0 + 40, x1 = s_px1 - 40;
    const float my = y + CARD_H / 2;
    m2_group(0, 1, a);
    /* the card's face first: the last region drawn wins a point (menu_gx.c hit_find), so the tags, the buttons and the
     * switch, drawn after it, take their own clicks */
    if (ids)
        m2_hit(HM_LINE + line, PX0 + 16, y, s_px1 - 30, y + CARD_H);
    /* the driver's tree: a mod's card by its id (the manifest's: its folder's name), its name, on (checked), its tree open */
    if (MT_ON) {
        mt_push_(mt_kid("", m->id), MT_CARD, m->name, ids ? HM_LINE + line : 0,
                MT_IF(focused, MT_FOCUSED) | MT_IF(m->on, MT_CHECKED) | MT_IF(m->tree && m->tree_open, MT_OPEN));
        m2_tree_rect(PX0 + 16, y, s_px1 - 30, y + CARD_H);
    }
    const float px0 = x0 + 16, py0 = my - PIC_H / 2, px1 = px0 + PIC_W, py1 = py0 + PIC_H;
    card_picture(m, px0, py0, px1, py1, a, e);
    /* the right end, right to left: the switch first, so it stands at the same place on every card whether the card
     * is focused or not (a player's report: the switch moved left under the pointer as Remove and the arrows came up
     * at its right); then the focused card's Remove (or Remove and Keep) and its up and down, at the switch's left */
    float cur = x1 - 8;
    /* the switch (setting rows' look) */
    msr_look lk;
    memset(&lk, 0, sizeof lk);
    lk.kind = MSR_SWITCH, lk.on = m->on;
    const msr_place pl = {x0, x1, my, x0, cur - 76, cur};
    msr_draw(&pl, NULL, &lk, focused, 0, -1, a, NULL);
    m2_group(0, 1, a);
    if (ids)
        m2_hit(HM_TICK + line, cur - 84, my - 28, cur + 8, my + 28);
    if (MT_ON) {
        mt_node_("switch", MT_SWITCH, NULL, ids ? HM_TICK + line : 0, MT_IF(m->on, MT_CHECKED), m->on ? "On" : "Off");
        m2_tree_rect(cur - 84, my - 28, cur + 8, my + 28);
    }
    cur -= 76 + 24;
    if (focused && l->sure) {
        cur = button(cur, my, "Keep", HM_KEEP, BT_SECONDARY, 1, 0, a) - 12;
        cur = button(cur, my, "Remove", HM_SURE, BT_DANGER, 1, 1, a) - 20;
    } else if (focused)
        cur = button(cur, my, "Remove", HM_REMOVE, BT_SECONDARY, 1, 0, a) - 20;
    if (focused) {   /* up and down: its place in the order */
        for (int k = 1; k >= 0; k--) {
            const float bx = cur - 44, by = my;
            const int can = k == 0 ? m != &Mo.v.rows[0] : m != &Mo.v.rows[Mo.v.count - 1];
            m2_rrect(bx, by - 22, bx + 44, by + 22, 6, with_a(0x2E322EFFu, a));
            const float d = k == 0 ? -1 : 1, cx = bx + 22;
            const float tri[3][2] = {{cx - 9, by - 5 * d}, {cx + 9, by - 5 * d}, {cx, by + 7 * d}};
            m2_poly(tri, 3, with_a(can ? TC(MENU_WHITE) : TC(MENU_FAINT), a));
            if (can)
                m2_hit(k == 0 ? HM_UP : HM_DOWN, bx - 2, by - 26, bx + 46, by + 26);
            if (MT_ON) {
                mt_node_(k == 0 ? "up" : "down", MT_BUTTON, NULL, can ? (k == 0 ? HM_UP : HM_DOWN) : 0, MT_IF(!can, MT_DISABLED), NULL);
                m2_tree_rect(bx - 2, by - 26, bx + 46, by + 26);
            }
            cur = bx - 12;
        }
        cur -= 8;
    }
    if (focused && (m->pack[0] || m->can_pack))
        cur = button(cur, my, m->pack[0] ? "Show pack" : "Stat pack", HM_PACK, BT_SECONDARY, 1, 0, a) - 20;
    /* the name, the arrow of its tree; the tags under them */
    const int tags = m->single || m->code;
    const float nx = px1 + 28, name_y = tags ? my - 20 : my;
    char name[80];
    snprintf(name, sizeof name, "%s", m->name);
    const float room = cur - nx - (m->tree ? 40 : 0) - 8;
    fit(name, sizeof name, room, MENU_UI, 34);
    m2_tx(nx, name_y, MENU_UI, name, 34, 0, with_a(m->on ? TC(MENU_WHITE) : TC(MENU_DIM), e));
    if (m->tree)
        arrow(nx + m2_tw(MENU_UI, name, 34) + 24, name_y, m->tree_open, focused ? TC(MENU_WHITE) : TC(MENU_DIM), e);
    float tx = nx;
    if (m->single)
        tx = tag(tx, my + 24, "Single player", 1, tag_ids ? HM_TAG + line : 0, a, e) + 10;
    if (m->code)
        tag(tx, my + 24, "Code not used", 0, tag_ids ? HM_CODE + line : 0, a, e);
    mt_pop();
}
/* a tree's row: its arrow, its tick and its name (a text file's or a plain folder's glyph where a tick would be) */
static void draw_tree_row(int line, float y, float a, float e)
{
    const list_t *l = &Mo.l;
    const mc_tree_row *r = trow_at(line);
    const int focused = line == l->focus && !l->in_chips, can = s_trow_edit[l->line[line].t], ids = line < 256;
    const float my = y + TREE_H / 2, x = PX0 + 40 + 56 + (float)r->depth * INDENT;
    m2_group(0, 1, a);
    if (ids)
        m2_hit(HM_LINE + line, PX0 + 16, y, s_px1 - 30, y + TREE_H);
    if (r->arrow)
        arrow(x + 12, my, r->open, focused ? TC(MENU_WHITE) : TC(MENU_DIM), e);
    const float bx = x + 34;
    float nx = bx;
    if (r->box && !r->text) {
        tick_box(bx, my, r->tick, can, a);
        nx = bx + 28 + 14;
    } else {   /* a text file: a page; a folder of only those: a folder */
        const uint32_t c = with_a(focused ? TC(MENU_WHITE) : TC(MENU_DIM), e);
        if (r->text) {
            m2_ring(bx + 5, my - 12, bx + 23, my + 12, 3, 2, c);
            m2_line(bx + 9, my - 3, bx + 19, my - 3, 2, c);
            m2_line(bx + 9, my + 4, bx + 19, my + 4, 2, c);
        } else
            m2_ring(bx + 1, my - 9, bx + 27, my + 10, 3, 2, c);
        nx = bx + 28 + 14;
    }
    text_fit(nx, my, MENU_UI, r->name, 28, 0, with_a(r->top ? TC(MENU_WHITE) : focused ? TC(MENU_WHITE) : TC(MENU_DIM), e),
             s_px1 - 60 - nx);
    if (ids && r->box && !r->text && can)
        m2_hit(HM_TICK + line, bx - 6, y + 4, nx + m2_tw(MENU_UI, r->name, 28) + 6, y + TREE_H - 4);
    if (MT_ON) {   /* (a tree's row by its mod and its node, the chooser's by its node: 0123456789ab.7, chooser.7) */
        const char *id = tree_id(&l->line[line]);
        mt_node_(id[0] ? mt_k("%s.%d", mt_kid("", id), r->node) : mt_k("chooser.%d", r->node), MT_ROW, r->name,
                 ids ? HM_LINE + line : 0,
                 MT_IF(focused, MT_FOCUSED) | MT_IF(r->box && !r->text && r->tick == 2, MT_CHECKED) |
                     MT_IF(r->arrow && r->open, MT_OPEN) | MT_IF(r->box && !r->text && !can, MT_DISABLED),
                 r->box && !r->text ? (r->tick == 2 ? "On" : r->tick == 1 ? "Some" : "Off") : NULL);
        m2_tree_rect(PX0 + 16, y, s_px1 - 30, y + TREE_H);
        if (ids && r->box && !r->text && can)
            mt_claim_(HM_TICK + line);
    }
}
/* a line of a text file's words, on the Raised tone (the launcher's words box) */
static void draw_words(int line, float y, float a, float e)
{
    const line_t *ln = &Mo.l.line[line];
    const mc_tree_row *r = &s_trow[ln->t];
    const float x0 = PX0 + 40 + 56 + (float)r->depth * INDENT + 40, x1 = s_px1 - 40;
    const int first = line == 0 || Mo.l.line[line - 1].kind != LK_WORDS, last = line + 1 >= Mo.l.lines || Mo.l.line[line + 1].kind != LK_WORDS;
    m2_group(0, 1, a);
    m2_rrect(x0, y - (first ? 0 : 7), x1, y + ln->h + (last ? 0 : 7), first || last ? 8 : 0, with_a(RAISED, a));
    if (line < 256)
        m2_hit(HM_LINE + line, PX0 + 16, y, s_px1 - 30, y + ln->h);
    if (MT_ON) {   /* (a line of a text file's words: by its tree row and its first byte) */
        const char *id = tree_id(ln);
        mt_node_(mt_k("%s.%d.w%d", id[0] ? mt_kid("", id) : "chooser", r->node, ln->w0), MT_TEXT, NULL,
                 line < 256 ? HM_LINE + line : 0, MT_IF(line == Mo.l.focus && !Mo.l.in_chips, MT_FOCUSED), NULL);
        m2_tree_rect(PX0 + 16, y, s_px1 - 30, y + ln->h);
    }
    if (!r->words)
        return;
    char t[400];
    int n = ln->w1 - ln->w0;
    n = n < (int)sizeof t - 1 ? n : (int)sizeof t - 1;
    memcpy(t, r->words + ln->w0, (size_t)(n > 0 ? n : 0)), t[n > 0 ? n : 0] = 0;
    for (char *c = t; *c; c++)
        if (*c == '\t')
            *c = ' ';
    m2_tx(x0 + 14, y + ln->h / 2, MENU_UI, t, WORDS_SIZE, 0, with_a(TC(MENU_WHITE), e));
    mt_value(t);
}
/* the chooser's Cancel and IMPORT, at the right */
static void draw_acts(int line, float y, float a)
{
    const list_t *l = &Mo.l;
    const int focused = line == l->focus && !l->in_chips;
    const float my = y + ACTS_H / 2;
    float x = s_px1 - 48;
    mt_push("chooser", MT_LIST, NULL, 0, MT_IF(focused, MT_FOCUSED));   /* (its buttons: list/chooser/import, cancel) */
    x = button(x, my, "IMPORT", HM_IMPORT, BT_PRIMARY, Mo.any_on, focused && Mo.act == 1, a) - 16;
    button(x, my, "Cancel", HM_CANCEL, BT_SECONDARY, 1, focused && Mo.act == 0, a);
    mt_pop();
}
/* the tags' reasons, floating under the tag (the focused card's with the pad, or the tag the pointer is on) */
static void draw_why(float a)
{
    const list_t *l = &Mo.l;
    const int line = Mo.tag_over >= 0 ? Mo.tag_over : l->pad_focus && !l->in_chips ? l->focus : -1;
    const mc_mod *m = mod_at(line);
    if (!m || (!m->single && !m->code))
        return;
    const char *lines[MC_WHYS + 1];
    int n = 0;
    const int code_only = Mo.tag_over >= 0 && Mo.tag_code, single_only = Mo.tag_over >= 0 && !Mo.tag_code;
    for (int k = 0; k < MC_WHYS && m->single && !code_only; k++)
        if (m->why[k][0])
            lines[n++] = m->why[k];
    if (m->code && m->code_why[0] && !single_only)
        lines[n++] = m->code_why;
    if (!n)
        return;
    const float y = LIST_Y0 + l->line[line].y - top_now(l), my = y + CARD_H / 2;
    if (my < LIST_Y0 || my > LIST_Y1)
        return;
    /* under the tags, its left the name's: kept inside the panel, never below the list's end */
    const float nx = PX0 + 40 + 16 + PIC_W + 28;
    float wmax = 0;
    for (int k = 0; k < n; k++)
        wmax = fmaxf(wmax, m2_tw(MENU_UI, lines[k], 22));
    const float bw = fminf(wmax + 40, s_px1 - 24 - nx), bh = 16 + 30 * (float)n;
    const float y0 = fmaxf(LIST_Y0, fminf(my + 24 + 22, LIST_Y1 - bh));
    m2_group(0, 1, a);
    m2_rrect(nx, y0, nx + bw, y0 + bh, 14, with_a(0x2E322EFFu, a));
    float ly = y0 + 8 + 15;
    for (int k = 0; k < n; k++) {
        text_fit(nx + 20, ly, MENU_UI, lines[k], 22, 0, TC(MENU_WHITE), bw - 40);
        ly += 30;
    }
    if (MT_ON) {   /* (the tags' reasons, their first line its value) */
        mt_node_("why", MT_TEXT, NULL, 0, 0, lines[0]);
        m2_tree_rect(nx, y0, nx + bw, y0 + bh);
    }
}
static void draw_mods_top(list_t *l, float a)
{
    const menu_mods_view *v = &Mo.v;
    static const char *const words[CHIPS] = {"Folder\xE2\x80\xA6", "Import\xE2\x80\xA6", "Open folder", "Cancel"};
    const int busy = mods_busy();
    float x = PX0;
    mt_push("chips", MT_LIST, NULL, 0, MT_IF(l->in_chips, MT_FOCUSED));
    for (int c = 0; c < 3; c++)
        x = chip_can(x, words[c], HM_CHIP + c, l->in_chips && l->chip == c, a, c == CH_SHOW || !busy) + 16;
    mt_pop();
    x += 24;
    m2_group(0, 1, a);
    if (v->importing) {   /* a mod looked at or unpacked: its name, a bar, Cancel */
        const float stop_w = m2_tw(MENU_UI, words[CH_STOP], 28) + 36, bar_x1 = s_px1 - stop_w - 24, bar_x0 = bar_x1 - 220;
        text_fit(x, CHIP_Y, MENU_UI, v->import_name, 28, 0, TC(MENU_WHITE), bar_x0 - x - 20);
        mt_node("importing", MT_METER, v->import_name, 0, MT_BUSY, mt_k("%d/%d", v->done, v->total));
        const float k = v->total > 0 ? clamp01((float)v->done / (float)v->total) : 0;
        m2_rrect(bar_x0, CHIP_Y - 5, bar_x1, CHIP_Y + 5, 5, with_a(RAISED, a));
        if (k > 0)
            m2_rrect(bar_x0, CHIP_Y - 5, bar_x0 + (bar_x1 - bar_x0) * k, CHIP_Y + 5, 5, with_a(TC(MENU_ACCENT), a));
        mt_push("chips", MT_LIST, NULL, 0, MT_IF(l->in_chips, MT_FOCUSED));   /* (its Cancel: the chips' again) */
        chip(bar_x1 + 24, words[CH_STOP], HM_CHIP + CH_STOP, l->in_chips && l->chip == CH_STOP, a);
        mt_pop();
    } else if (v->choosing) {   /* the chooser: the mod's name */
        text_fit(x, CHIP_Y, MENU_UI, v->import_name, 28, 0, TC(MENU_WHITE), s_px1 - x);
        mt_node("choosing", MT_TEXT, v->import_name, 0, 0, NULL);
    } else if (!l->in_chips && mod_at(l->focus) && mod_at(l->focus)->pack_why[0]) {   /* (the launcher's Stat pack tooltip) */
        text_fit(x, CHIP_Y, MENU_UI, mod_at(l->focus)->pack_why, 26, 0, WARN, s_px1 - x);
        mt_node("notice", MT_TEXT, mod_at(l->focus)->pack_why, 0, 0, NULL);
    } else if (v->notice[0]) {
        text_fit(x, CHIP_Y, MENU_UI, v->notice, 26, 0, WARN, s_px1 - x);
        mt_node("notice", MT_TEXT, v->notice, 0, 0, NULL);
    }
    if (v->restart) {   /* the mods are from the next start: a plain status mark at the right of the page's word */
        const char *t = "Restart to apply";
        const float tw = m2_tw(MENU_UI, t, 28);
        m2_disc(s_px1 - tw - 22, GUI_ANCHOR_Y, 7, with_a(WARN, a));
        m2_tx(s_px1, GUI_ANCHOR_Y, MENU_UI, t, 28, 1, TC(MENU_WHITE));
        mt_node("restart", MT_TEXT, t, 0, 0, NULL);
    }
}
/* a file of the Mods folder that is no mod yet: its name; focused, Import (greyed while a mod is read or chosen) */
static void draw_wait(int line, float y, float a)
{
    const mc_waiting *w = wait_at(line);
    if (!w)
        return;
    const list_t *l = &Mo.l;
    const int focused = line == l->focus && !l->in_chips;
    const float x0 = PX0 + 42, my = y + WAIT_H / 2;
    m2_group(0, 1, a);
    if (line < 256)
        m2_hit(HM_LINE + line, PX0 + 16, y, s_px1 - 30, y + WAIT_H);
    /* the driver's tree: a file of the Mods folder by its name (wait_NAME), its Import while focused */
    if (MT_ON) {
        mt_push_(mt_kid("wait_", w->name), MT_ROW, w->name, line < 256 ? HM_LINE + line : 0, MT_IF(focused, MT_FOCUSED));
        m2_tree_rect(PX0 + 16, y, s_px1 - 30, y + WAIT_H);
    }
    float right = s_px1 - 48;
    if (focused)
        right = button(right, my, "Import", HM_WAIT, BT_SECONDARY, !mods_busy(), l->pad_focus, a) - 20;
    text_fit(x0, my, MENU_UI, w->name, 30, 0, TC(MENU_WHITE), right - x0);
    mt_pop();
}
/* the driver's tree: a page's list (the panel's region), its lines (count) and the first drawn (first) */
static void list_open(const list_t *l, int panel_id, float top)
{
    mt_push("list", MT_LIST, NULL, panel_id, MT_IF(!l->in_chips, MT_FOCUSED));
    if (MT_ON) {
        int first = -1;
        for (int i = 0; i < l->lines && first < 0; i++)
            if (!(LIST_Y0 + l->line[i].y - top + l->line[i].h < LIST_Y0 - 1))
                first = i;
        mt_list(l->lines, first < 0 ? 0 : first);
    }
}
static void draw_mods_hints(list_t *l, float a);
static void draw_mods(float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    list_t *l = &Mo.l;
    float a;
    const float f = frame("MODS", l, appear, word_at_rest, aspect, picture_width, HM_PANEL, &a);
    mods_refresh();   /* (an act in this frame's update changed the lists: drawn as they are now) */
    draw_mods_top(l, a);
    bar_take(l, CARD_H);
    const float top = top_now(l);
    list_open(l, HM_PANEL, top);
    menu_gx_clip_push(m2_x_efb(PX0), m2_y_efb(LIST_Y0 - 8), m2_x_efb(s_px1), m2_y_efb(LIST_Y1 + 8));   /* (cut at the panel) */
    for (int i = 0; i < l->lines; i++) {
        const float y = LIST_Y0 + l->line[i].y - top, h = l->line[i].h;
        if (y + h < LIST_Y0 - 1 || y > LIST_Y1 + 1)
            continue;
        const float e = edge_alpha(y, h);
        switch (l->line[i].kind) {
        case LK_CARD: draw_card(i, y, a, e); break;
        case LK_TREE: draw_tree_row(i, y, a, e); break;
        case LK_WORDS: draw_words(i, y, a, e); break;
        case LK_ACTS: draw_acts(i, y, a * e); break;
        case LK_NOTE:
            m2_group(0, 1, a);
            m2_tx(PX0 + 42, y + h / 2 + 4, MENU_UI, "Mods on top take priority", 24, 0, with_a(TC(MENU_FAINT), e));
            mt_node("note", MT_TEXT, "Mods on top take priority", 0, 0, NULL);
            break;
        case LK_HEAD:
            m2_group(0, 1, a * e);
            m2_tx(PX0 + 40, y + HEAD_H - 18, MENU_DISPLAY, "IN THE MODS FOLDER", 28, 0, TC(MENU_DIM));
            mt_node("waiting", MT_TEXT, "IN THE MODS FOLDER", 0, 0, NULL);
            break;
        case LK_WAIT: draw_wait(i, y, a * e); break;
        }
    }
    menu_gx_clip_pop();
    m2_group(PX0, f, a);
    if (Mo.v.read && Mo.v.count == 0 && Mo.v.waiting == 0 && !Mo.v.importing && !Mo.v.choosing) {
        m2_tx(PX0 + 40, LIST_Y0 + 50, MENU_UI, "No mods", 30, 0, TC(MENU_FAINT));
        mt_node("empty", MT_TEXT, "No mods", 0, 0, NULL);
    }
    scroll_bar(l);
    mt_pop();   /* (the list: list_open) */
    draw_why(a);
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_mods_hints(l, a);
    mt_pop();
}
static void draw_mods_hints(list_t *l, float a)
{
    /* the controls */
    float x = 56;
    int n = 0;
    for (int i = 0; i < HINTS; i++)
        l->hint_btn[i] = 0;
    const int k = l->in_chips ? -1 : kind_at(l, l->focus);
    if (l->sure && k == LK_CARD) {
        hint(l, &x, MENU_BTN_OK, "Remove", MENU_BTN_OK, n++, HM_HINT, a);
        hint(l, &x, MENU_BTN_BACK, "Keep", MENU_BTN_BACK, n++, HM_HINT, a);
        return;
    }
    if (k == LK_CARD) {
        const mc_mod *m = mod_at(l->focus);
        hint(l, &x, MENU_BTN_OK, m->on ? "Turn off" : "Turn on", MENU_BTN_OK, n++, HM_HINT, a);
        if (m->tree)
            hint(l, &x, m->tree_open ? MENU_BTN_LEFT : MENU_BTN_RIGHT, m->tree_open ? "Close" : "Open",
                 m->tree_open ? MENU_BTN_LEFT : MENU_BTN_RIGHT, n++, HM_HINT, a);
        hint(l, &x, MENU_BTN_L | MENU_BTN_R, "Move", 0, n++, HM_HINT, a);
        hint(l, &x, MENU_BTN_Y, "Remove", MENU_BTN_Y, n++, HM_HINT, a);
        if (m->pack[0] || m->can_pack)
            hint(l, &x, MENU_BTN_CRIGHT, m->pack[0] ? "Show pack" : "Stat pack", MENU_BTN_CRIGHT, n++, HM_HINT, a);
    } else if (k == LK_TREE) {
        const mc_tree_row *r = trow_at(l->focus);
        if (r->box && !r->text && s_trow_edit[l->line[l->focus].t])
            hint(l, &x, MENU_BTN_OK, r->tick == 2 ? "Turn off" : "Turn on", MENU_BTN_OK, n++, HM_HINT, a);
        else if (r->arrow)
            hint(l, &x, MENU_BTN_OK, r->open ? "Close" : "Open", MENU_BTN_OK, n++, HM_HINT, a);
        if (r->arrow && r->box && !r->text)
            hint(l, &x, r->open ? MENU_BTN_LEFT : MENU_BTN_RIGHT, r->open ? "Close" : "Open", r->open ? MENU_BTN_LEFT : MENU_BTN_RIGHT,
                 n++, HM_HINT, a);
    } else if (k == LK_ACTS)
        hint(l, &x, MENU_BTN_OK, Mo.act == 1 ? "Import" : "Cancel", MENU_BTN_OK, n++, HM_HINT, a);
    else if (k == LK_WAIT && !mods_busy())
        hint(l, &x, MENU_BTN_OK, "Import", MENU_BTN_OK, n++, HM_HINT, a);
    if (!mods_busy())
        hint(l, &x, MENU_BTN_X, "Import\xE2\x80\xA6", MENU_BTN_X, n++, HM_HINT, a);
    hint(l, &x, MENU_BTN_Z, "Open folder", MENU_BTN_Z, n++, HM_HINT, a);
    hint(l, &x, MENU_BTN_BACK, Mo.v.choosing ? "Cancel" : "Back", MENU_BTN_BACK, n++, HM_HINT, a);
}

static void draw_pack(int line, float y, float a)
{
    const mc_pack *p = pack_at(line);
    if (!p)
        return;
    const list_t *l = &Ba.l;
    const int focused = line == l->focus && !l->in_chips;
    const float x0 = PX0 + 40, x1 = s_px1 - 40;
    m2_group(0, 1, a);
    m2_hit(HB_ROW + line, PX0 + 16, y, s_px1 - 30, y + PACK_H);
    /* the driver's tree: a stat pack by its file (a player's), else its name (a built-in's, Stock) */
    if (MT_ON) {
        mt_push_(mt_kid("", p->file[0] ? p->file : p->name), MT_ROW, p->label[0] ? p->label : p->name, HB_ROW + line,
                 MT_IF(focused, MT_FOCUSED));
        mt_value_(p->author[0] ? p->author : NULL);
        m2_tree_rect(PX0 + 16, y, s_px1 - 30, y + PACK_H);
    }
    float right = x1 - 8;
    if (focused && pack_removable(p)) {   /* Remove, then Remove (for good) and Keep, as a mod's */
        const float my = y + PACK_H / 2;
        if (l->sure) {
            right = button(right, my, "Keep", HB_KEEP, BT_SECONDARY, 1, 0, a) - 12;
            right = button(right, my, "Remove", HB_SURE, BT_DANGER, 1, 1, a) - 20;
        } else
            right = button(right, my, "Remove", HB_REMOVE, BT_SECONDARY, 1, 0, a) - 20;
    }
    const float y1 = p->author[0] ? y + PACK_H * 0.36f : y + PACK_H / 2, y2 = y + PACK_H * 0.70f;
    text_fit(x0, y1, MENU_UI, p->label[0] ? p->label : p->name, 34, 0, TC(MENU_WHITE), right - x0);
    if (p->author[0])
        text_fit(x0, y2, MENU_UI, p->author, 26, 0, focused ? TC(MENU_DIM) : TC(MENU_FAINT), right - x0);
    mt_pop();
}
static void draw_head(int line, float y, float a)
{
    const mc_pack *first = pack_at(line + 1);
    if (!first)
        return;
    m2_group(0, 1, a);
    m2_tx(PX0 + 40, y + HEAD_H - 18, MENU_DISPLAY, first->group == MC_PACK_YOURS ? "YOURS" : "BUILT IN", 28, 0, TC(MENU_DIM));
    mt_node(first->group == MC_PACK_YOURS ? "yours" : "built_in", MT_TEXT, first->group == MC_PACK_YOURS ? "YOURS" : "BUILT IN",
            0, 0, NULL);
}
static void draw_balance_hints(list_t *l, float a);
static void draw_balance(float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    list_t *l = &Ba.l;
    float a;
    const float f = frame("BALANCE", l, appear, word_at_rest, aspect, picture_width, HB_PANEL, &a);
    balance_refresh();
    float x = PX0;
    mt_push("chips", MT_LIST, NULL, 0, MT_IF(l->in_chips, MT_FOCUSED));
    x = chip(x, "Add", HB_CHIP, l->in_chips && l->chip == 0, a) + 16;
    x = chip(x, "Open folder", HB_CHIP + 1, l->in_chips && l->chip == 1, a) + 40;
    mt_pop();
    if (Ba.v.notice[0]) {
        m2_group(0, 1, a);
        text_fit(x, CHIP_Y, MENU_UI, Ba.v.notice, 26, 0, WARN, s_px1 - x);
        mt_node("notice", MT_TEXT, Ba.v.notice, 0, 0, NULL);
    }
    bar_take(l, PACK_H);
    const float top = top_now(l);
    list_open(l, HB_PANEL, top);
    menu_gx_clip_push(m2_x_efb(PX0), m2_y_efb(LIST_Y0 - 8), m2_x_efb(s_px1), m2_y_efb(LIST_Y1 + 8));   /* (cut at the panel, as MODS') */
    for (int i = 0; i < l->lines; i++) {
        const float y = LIST_Y0 + l->line[i].y - top, h = l->line[i].h;
        if (y + h < LIST_Y0 - 1 || y > LIST_Y1 + 1)
            continue;
        if (l->line[i].kind == LK_HEAD)
            draw_head(i, y, a * edge_alpha(y, h));
        else
            draw_pack(i, y, a * edge_alpha(y, h));
    }
    menu_gx_clip_pop();
    m2_group(PX0, f, a);
    scroll_bar(l);
    mt_pop();   /* (the list: list_open) */
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_balance_hints(l, a);
    mt_pop();
}
static void draw_balance_hints(list_t *l, float a)
{
    float hx = 56;
    int n = 0;
    for (int i = 0; i < HINTS; i++)
        l->hint_btn[i] = 0;
    if (l->sure && !l->in_chips && pack_removable(pack_at(l->focus))) {
        hint(l, &hx, MENU_BTN_OK, "Remove", MENU_BTN_OK, n++, HB_HINT, a);
        hint(l, &hx, MENU_BTN_BACK, "Keep", MENU_BTN_BACK, n++, HB_HINT, a);
        return;
    }
    if (!l->in_chips && pack_removable(pack_at(l->focus)))
        hint(l, &hx, MENU_BTN_Y, "Remove", MENU_BTN_Y, n++, HB_HINT, a);
    hint(l, &hx, MENU_BTN_X, "Add", MENU_BTN_X, n++, HB_HINT, a);
    hint(l, &hx, MENU_BTN_Z, "Open folder", MENU_BTN_Z, n++, HB_HINT, a);
    hint(l, &hx, MENU_BTN_BACK, "Back", MENU_BTN_BACK, n++, HB_HINT, a);
}
void mc_draw(int page, double now, float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    s_now = now;
    if (appear <= 0.002f)
        return;
    if (page == MC_PAGE_MODS)
        draw_mods(appear, word_at_rest, aspect, picture_width);
    else
        draw_balance(appear, word_at_rest, aspect, picture_width);
    m2_group(0, 1, 1);
}
/* ---- MENU_CREATE_TEST=1: made-up lists, so the pages can be seen and driven before the program's side is there ---- */
static mc_mod s_tm[8];
static int s_tm_n;
static mc_pack s_tp[5];
static int s_tp_n;
static menu_mods_view s_tmv;
static menu_balance_view s_tbv;
static uint8_t s_tpic[320 * 180 * 4];
static void test_mods_get(menu_mods_view *o)
{
    s_tmv.rows = s_tm, s_tmv.count = s_tm_n, s_tmv.read = 1;
    *o = s_tmv;
}
static uint8_t s_ttick[5] = {1, 2, 0, 0, 0}, s_topen[5] = {1, 0, 0, 0, 0};
static mc_tree_row s_trows[5];
/* a made-up tree: the mod, two folders (one of them open with an alternative inside), a readme */
static void test_mods_tree(const char *id, menu_tree_view *o)
{
    (void)id;
    static const char *const names[5] = {"Sharp Track Textures", "Step 1", "Step 2A", "Step 2B", "readme.txt"};
    static const uint8_t depth[5] = {0, 1, 1, 1, 1};
    int n = 0;
    for (int k = 0; k < 5; k++) {
        if (k > 0 && !s_topen[0])
            break;
        mc_tree_row *r = &s_trows[n++];
        memset(r, 0, sizeof *r);
        snprintf(r->name, sizeof r->name, "%s", names[k]);
        r->node = k, r->depth = depth[k], r->box = k < 4, r->tick = k == 0 ? 1 : s_ttick[k], r->text = k == 4;
        r->arrow = k == 0 || k == 4, r->open = s_topen[k], r->top = k == 0;
        r->words = k == 4 && s_topen[4] ? "Sharp Track Textures 1.2\n\nPut Step 1 on, then one of Step 2A or 2B." : NULL;
    }
    o->count = n, o->rows = s_trows, o->editable = 1, o->any_on = 1;
}
static void test_mods_act(int act, const char *id, const char *text)
{
    int i = 0;
    while (i < s_tm_n && strcmp(s_tm[i].id, id))
        i++;
    if (act == MC_ON || act == MC_OFF) {
        if (i < s_tm_n)
            s_tm[i].on = act == MC_ON;
    } else if (act == MC_UP || act == MC_DOWN) {
        const int j = act == MC_UP ? i - 1 : i + 1;
        if (i < s_tm_n && j >= 0 && j < s_tm_n) {
            const mc_mod t = s_tm[i];
            s_tm[i] = s_tm[j], s_tm[j] = t;
        }
    } else if (act == MC_REMOVE) {
        if (i < s_tm_n) {
            memmove(&s_tm[i], &s_tm[i + 1], sizeof s_tm[0] * (size_t)(s_tm_n - i - 1));
            s_tm_n--;
        }
    } else if (act == MC_CANCEL)
        s_tmv.importing = 0;
    else if (act == MC_TREE) {
        if (i < s_tm_n)
            s_tm[i].tree_open = !s_tm[i].tree_open;
    } else if (act == MC_PACK) {
        if (i < s_tm_n)
            snprintf(s_tm[i].pack, sizeof s_tm[i].pack, "%s", s_tm[i].name);
    } else if (act == MC_TICK || act == MC_OPEN) {
        const int node = atoi(text ? text : "");
        if (node >= 0 && node < 5)
            act == MC_TICK ? (void)(s_ttick[node] = s_ttick[node] == 2 ? 0 : 2) : (void)(s_topen[node] = !s_topen[node]);
    }
    else if (act == MC_ADD_FILE || act == MC_ADD_FOLDER)
        snprintf(s_tmv.notice, sizeof s_tmv.notice, "%s", "No game files");
    else
        return;   /* (MC_READ, MC_SHOW: nothing to change) */
    if (act != MC_CANCEL && act != MC_ADD_FILE && act != MC_ADD_FOLDER && act != MC_TREE && act != MC_OPEN && act != MC_PACK)
        s_tmv.restart = 1;
    s_tmv.version++;
    fprintf(stderr, "menu: create test: mods act %d on \"%s\"\n", act, id);
}
static const uint8_t *test_mods_picture(const char *id)
{
    return !strcmp(id, "00000000000b") ? s_tpic : NULL;
}
static void test_balance_get(menu_balance_view *o)
{
    s_tbv.rows = s_tp, s_tbv.count = s_tp_n;
    *o = s_tbv;
}
static void test_balance_act(int act, int i)
{
    if (act == MB_REMOVE && i >= 0 && i < s_tp_n && s_tp[i].group == MC_PACK_YOURS) {
        memmove(&s_tp[i], &s_tp[i + 1], sizeof s_tp[0] * (size_t)(s_tp_n - i - 1));
        s_tp_n--;
    } else if (act == MB_ADD)
        snprintf(s_tbv.notice, sizeof s_tbv.notice, "%s", "Not a stat pack");
    else
        return;
    s_tbv.version++;
    fprintf(stderr, "menu: create test: balance act %d on row %d\n", act, i);
}
static void test_hooks(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    const char *e = getenv("MENU_CREATE_TEST");
    if (!e || !*e || *e == '0')
        return;
    static const char *const names[8] = {"Widescreen HUD", "Sharp Track Textures", "Blue Falcon Classic Paint",
                                         "Menu Voice Pack", "Mute City Lights", "HD Pilots", "Ruby Cup Music",
                                         "Port Town Night"};
    s_tm_n = 8;
    for (int i = 0; i < 8; i++) {
        mc_mod *m = &s_tm[i];
        memset(m, 0, sizeof *m);
        snprintf(m->id, sizeof m->id, "%012x", 10 + i);
        snprintf(m->name, sizeof m->name, "%s", names[i]);
        m->on = i == 0 || i == 1 || i == 3 || i == 6;
    }
    s_tm[3].single = 1, s_tm[3].code = 1;
    snprintf(s_tm[3].code_why, sizeof s_tm[3].code_why, "%s", "Code changes are not used: Piconet runs its own compiled game");
    s_tm[1].tree = 1, s_tm[2].can_pack = 1;
    for (int i = 0; i < 8; i++) {
        s_tm[i].initial[0] = s_tm[i].name[0], s_tm[i].initial[1] = 0;
        for (int k = 0; k < 4; k++)
            s_tm[i].course[k] = -1;
    }
    snprintf(s_tm[3].why[0], sizeof s_tm[3].why[0], "%s", "Its sounds are the menus' only");
    snprintf(s_tm[3].why[1], sizeof s_tm[3].why[1], "%s", "Its voices replace the announcer's in Story");
    s_tm[1].picture = 1, s_tm[1].pic_w = 320, s_tm[1].pic_h = 180;   /* (id 00000000000b) */
    for (int y = 0; y < 180; y++)
        for (int x = 0; x < 320; x++) {
            uint8_t *p = &s_tpic[(y * 320 + x) * 4];
            const int band = ((x + y) / 24) & 1;
            p[0] = (uint8_t)(30 + x * 200 / 320), p[1] = (uint8_t)(band ? 180 : 60), p[2] = (uint8_t)(90 + y * 160 / 180), p[3] = 255;
        }
    s_tmv.version = 1, s_tmv.importing = 1, s_tmv.done = 40, s_tmv.total = 100;
    snprintf(s_tmv.import_name, sizeof s_tmv.import_name, "%s", "Big Blue Retexture");
    snprintf(s_tmv.folder, sizeof s_tmv.folder, "%s", "Mods");
    static const char *const packs[5][2] = {{"GX Unleashed", ""}, {"F-Zero GX+", ""}, {"Stock", ""},
                                            {"Heavy Machines", "Pilot 7"}, {"Fast Starts", ""}};
    s_tp_n = 5;
    for (int i = 0; i < 5; i++) {
        mc_pack *p = &s_tp[i];
        memset(p, 0, sizeof *p);
        snprintf(p->name, sizeof p->name, "%s", packs[i][0]);
        snprintf(p->author, sizeof p->author, "%s", packs[i][1]);
        p->group = i < 2 ? MC_PACK_BUILT_IN : i == 2 ? MC_PACK_STOCK : MC_PACK_YOURS;
        if (i >= 3)
            snprintf(p->file, sizeof p->file, "%s.fzstats", packs[i][0]);
    }
    s_tbv.version = 1;
    snprintf(s_tbv.folder, sizeof s_tbv.folder, "%s", "Balance");
    if (!menu_mods_get)
        menu_mods_get = test_mods_get, menu_mods_act = test_mods_act, menu_mods_picture = test_mods_picture,
        menu_mods_tree = test_mods_tree;
    if (!menu_balance_get)
        menu_balance_get = test_balance_get, menu_balance_act = test_balance_act;
    fprintf(stderr, "menu: create test: made-up mods (8) and packs (5)\n");
}
