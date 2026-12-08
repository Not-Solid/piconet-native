/* menu_custom.c: Online -> CUSTOM LOBBIES (README.md "Custom lobbies"), a flat page over the demo race as Replays' is, and
 * the host's Edit rules over the lobby's page. The launcher 0.6.5's Custom lobbies page (Launcher.App
 * CustomLobbiesView.axaml, CustomLobbiesViewModel) and the custom lobby's host panels (LobbyView.axaml's, LobbyViewModel
 * .Custom), with its words: every lobby, rule, refusal and summary is the link's (menu_online.h: net_lobby.cpp words
 * them as the launcher does); this file lays them out and passes the player's acts on.
 *
 * Two faces. The browser: the lobbies the server lists, a row each (a lock where it has a password, its name, its host,
 * its players, its stage, under it the rules that differ from Quick Play's); A on a row joins it, a locked row asks its
 * password first (a panel under the list: the field, JOIN, CANCEL); CREATE (the one primary)
 * opens the create face. In Quick Play the page lists nothing and offers leaving it (the launcher's InQuickPlay). The
 * create face (NEW LOBBY): the PRESET row and the modes on the left (the mode under the cursor is the one chosen: one of
 * BUILT-IN, or one of YOURS as the host's own mode; a refusal on its row), the name, the password and the mode's
 * settings with CREATE at their foot, the lobby's own settings beside them; a fixed course shows the course cards
 * (menu_coursepick.h) in the rules' place, the PRESETS sheet (menu_presets.h) shows there too. Edit rules: the same
 * editor, SAVE RULES and Cancel, flat over the lobby's page. Every rule row is a setting row
 * (menu_setrow.h), read again from the link after every act (another mode brings other rows).
 *
 * Direction D (Theme.axaml), as Practice's: panels of the Well tone (corners 14), the focused row a Raised slab
 * with a green tick, the one primary a green leaning plate with black words, a refusal in the warning tone.
 *
 * Controls: Up/Down choose; the browser: A on a row joins, on CREATE the create face, B back to Online. The editor: on
 * the modes Up/Down choose the mode, A or Right its settings; Y the PRESETS sheet; on a row its own (Left/Right change it, A the next value,
 * a range's other end; A on a text row types: the pads' keyboard), L/R the panel before or after, START creates (saves);
 * B back to the modes, B again Back (Edit rules: Cancel). The course cards: A picks, B Done.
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
#include "menu_tree.h"
#include "menu_ui.h"
#include "menu_glyph.h"
#include "menu_setrow.h"
#include "menu_coursepick.h"
#include "menu_modepick.h"
#include "menu_presets.h"
#include "menu_online.h"
#include "menu_social.h"
#include "menu_custom.h"
#include "menu_lobby_words.h"

/* ---- the layout, 1080ths ---- */
#define PX0 64.0f
#define PY0 140.0f
#define HEAD_Y (PY0 + 38.0f)
#define LIST_Y0 (PY0 + 66.0f)
#define ROW_H 84.0f
#define ROWS_SHOWN 7
#define LIST_Y1 (LIST_Y0 + ROWS_SHOWN * ROW_H)
#define PY1 (LIST_Y1 + 18.0f)
#define AY0 (PY1 + 20.0f)        /* a locked lobby's password panel */
#define AHEAD_Y (AY0 + 36.0f)
#define FIELD_Y0 (AY0 + 62.0f)
#define FIELD_Y1 (FIELD_Y0 + 58.0f)
#define AY1 (FIELD_Y1 + 22.0f)
#define BTN_W 170.0f
#define HINT_Y 1030.0f
#define T_QUICK 0.12f
#define WELL 0x171917FFu
#define RAISED 0x232623FFu
#define EDGE 0x2A2E2AFFu
#define WARN 0xFF9F1AFFu
/* the editor's panels */
#define EY0 160.0f
#define EY1 980.0f
#define EHEAD 44.0f              /* a group's heading */
#define EGAP 18.0f               /* between groups (a hairline) */
#define NOTE_H 30.0f
#define FIXED_H 52.0f            /* a fixed course's name under its row */
#define ACTION_H 76.0f
#define MODE_W 340.0f
static float s_panel[2] = {1000.0f, 0.62f};   /* the browser's panel: its width at most, the share of the picture it ends before */
static float s_epanel[2] = {640.0f, 16.0f};   /* the editor's rules panels: a panel's width at most, the gap between */
static float s_px1 = PX0 + 1000.0f, s_W = 1920.0f;

/* the pointer's items: 0x9000..0x97FF (README.md "Pointer item ranges"; the lobby page's extras 0x9700.., menu_online.c) */
enum {
    HT_ROW = 0x9000,      /* + a lobby's index (64) */
    HT_CREATE = 0x9040,
    HT_LEAVE_QP = 0x9041,
    HT_PW_FIELD = 0x9042,
    HT_PW_JOIN = 0x9043,
    HT_PW_CANCEL = 0x9044,
    HT_PANEL = 0x9048,
    HT_HINT = 0x9050,     /* + slot */
    HT_FIXED = 0x9110,    /* + an editor row: its fixed course's name */
    HT_ACTION = 0x9150,   /* CREATE, SAVE RULES */
    HT_CANCEL = 0x9151,
    HT_DONE = 0x9152,
    HT_EPANEL = 0x9158,   /* + panel */
    HT_EHINT = 0x9160,    /* + slot */
    HT_ED = 0x9200,       /* + an editor row * MSR_HITS + its part (menu_setrow.h MSR_HIT_*) */
    HT_GRID = 0x9600,     /* the course cards (CPK_COURSES_MAX + 1) */
    HT_END = 0x9700
};
#define HT_EMODES 0x9B00         /* the editor's modes: the mode picker's ids, 0x9B00-0x9BFF (MMP_MAX) */
#define HINTS 6
#define ROWS_MAX 64
#define ITEMS_MAX (ROWS_MAX + 4)
#define LIST_MAX 64

/* an editor's item: a row (its index), its fixed course's name, the action, Cancel; in the modes' panel a mode */
enum { IT_FIXED = 0x100, IT_ACTION = 0x200, IT_CANCEL = 0x201 };

static struct {
    const menu_online_view *v;
    int have;
    double now;
    int shown;                /* the page shows (BROWSE sent "1") */
    int browse_sent;
    int was_custom;           /* the last lobby the player was in was a custom one */
    /* the browser */
    int n;                    /* the lobbies listed */
    mo_custom_lobby row[LIST_MAX];
    int focus;                /* 0 CREATE (or Leave Quick Play), 1.. a lobby */
    char focus_id[48];
    float focus_from, focus_to, top_from, top_to;
    double t_focus, t_scroll;
    int asked;                /* a create or a join sent from here: the lobby's page once it is taken */
    /* a locked lobby's password (CustomLobbiesViewModel.AskingFor) */
    int asking;
    char ask_id[48], ask_name[104];
    int ask_focus;            /* 0 the field, 1 JOIN, 2 CANCEL */
    int pw_typing;
    mui_field pw;
    mui_osk osk;
    /* the pointer */
    int click;
    uint32_t click_btn;
    float px, py, wheel;
    int pvalid, pheld, pwas;
    uint32_t hint_btn[HINTS], ehint_btn[HINTS];
    int ready;
    mui_bar bar;              /* the list's scroll bar (menu_ui.h) */
} B;

static struct {
    int face;                 /* MO_EDITOR_* shown */
    int n;
    mo_rule_row r[ROWS_MAX];
    int mode_row;             /* the mode's row (-1 none) */
    int panel;                /* the panel with the focus: 0 the modes (the create face), 1, 2 */
    int nitem[3], it[3][ITEMS_MAX], focus[3];
    float iy[3][ITEMS_MAX], ih[3][ITEMS_MAX], content[3];
    float top_from[3], top_to[3], f_from[3], f_to[3];
    double t_top[3], t_f[3];
    int end;                  /* a range's end being set */
    int drag;                 /* the row whose bar the pointer drags, + 1 */
    msr_drawn drawn[ROWS_MAX];
    float x0[3], x1[3];       /* the panels (1080ths) */
    int typing, type_row;
    mui_field field;
    char was[MUI_FIELD_BYTES], sent[MUI_FIELD_BYTES];
    int grid_on, grid_row;
    cpk_grid grid;
    double grid_t;
    int asked;                /* CREATE sent */
    mui_bar bar[3];           /* each panel's scroll bar (menu_ui.h) */
    /* the left panel (the create face and Edit rules alike): the PRESET row, then the modes (the mode picker's list:
     * BUILT-IN the server's official modes by name, YOURS the player's files) */
    mmp_picker pk;
    mps_sheet sheet;          /* the PRESETS sheet in panels 1 and 2's place (pad Y, a click on the PRESET row) */
    char names_key[MO_ROW_NAMES * 33];   /* the server's official modes as last read (the filter's) */
    char mode_seen[200];      /* the link's chosen mode as last followed by the list's cursor (its name, file, served) */
    char served_hash[72];     /* the lobby's own mode's hash (the editor's body's "modeHash" while it is served) */
    int asked_at;             /* the list row the player last asked for (its note's row: a refusal shows there), -1 */
    int pend;                 /* one of YOURS under the cursor, to be sent once the cursor rests there (list index + 1) */
    double pend_at;
    uint32_t key;             /* the rows as last read (the presets' list worked out again when it moves) */
    int mode_group;           /* the row that starts the mode's own settings (its name the heading, its about line under) */
    float about_h;
} E;
static const mps_source *s_ls; /* the lobby's presets (the store's, menu_presets.h; MENU_PRESETS_TEST=1: the made-up list) */
static mps_store s_lstore;
static const mps_page s_lspage;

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
    return from + (to - from) * ease((float)((B.now - t0) / len));
}
static uint32_t with_a(uint32_t c, float a)
{
    return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFFu) * clamp01(a) + 0.5f);
}
/* the editor's modes: the server's official ones (BUILT-IN, by name) and the player's own (YOURS); never the race with
 * no mode */
static int ed_mode_index(const char *name)   /* its place among the server's official modes, -1 none */
{
    if (E.mode_row < 0 || E.mode_row >= E.n)
        return -1;
    const mo_rule_row *r = &E.r[E.mode_row];
    for (int k = 0; k < r->count && k < MO_ROW_NAMES; k++)
        if (!strcmp(r->names[k], name))
            return k;
    return -1;
}
static int ed_allow(const menu_mode_row *m, void *user)
{
    (void)user;
    return m->group == MENU_MODE_YOURS || (m->group == MENU_MODE_BUILT_IN && ed_mode_index(m->name) >= 0);
}
static void ready(void)
{
    if (B.ready)
        return;
    mui_field_init(&B.pw, MUI_FIELD_PASSWORD, MUI_PASSWORD_MAX, "Password");
    cpk_grid_init(&E.grid, HT_GRID, 1000);
    E.mode_row = -1, E.asked_at = -1;
    s_ls = mps_test_source(MPS_TEST_LOBBY, "Quick Play");
    if (!s_ls)
        s_ls = mps_store_init(&s_lstore, &s_lspage);
    mmp_init(&E.pk, HT_EMODES, EY1 - EY0 - 40 - MPS_HEAD_H, ed_allow, NULL);
    E.pk.yours = 1;   /* (YOURS' heading with None when the player has no mode, as Practice's) */
    B.ready = 1;
}

/* ---- the link ---- */
static void act(int what, const char *arg)
{
    mo_act(what, arg);
    mo_refresh();                                     /* (the rows and the view as the act left them) */
    B.v = mo_view();
}
static int in_quick_play(void) { return B.v && (B.v->in_lobby || B.v->joining) && !B.v->custom && !B.asked; }

/* ==== the editor (LobbyRulesEditor's rows, from the link) ==== */
static int fixed_row(const mo_rule_row *r)
{
    return r->kind == MO_ROW_COURSE && r->chosen >= 0 && r->chosen < r->count && strcmp(r->value, r->names[r->chosen]);
}
/* a row's look for the setting rows (menu_setrow.h) */
static void look_of(const mo_rule_row *r, msr_look *lk)
{
    memset(lk, 0, sizeof *lk);
    snprintf(lk->value, sizeof lk->value, "%s", r->value);
    lk->first = r->first, lk->last = r->last;
    switch (r->kind) {
    case MO_ROW_SWITCH: lk->kind = MSR_SWITCH, lk->on = r->on; break;
    case MO_ROW_CHOICE:
    case MO_ROW_MODE:
    case MO_ROW_COURSE:
        lk->kind = MSR_CHOICE, lk->chosen = r->chosen;
        lk->count = r->count >= 2 && r->count <= 6 ? r->count : 0;
        for (int k = 0; k < lk->count; k++)
            lk->names[k] = r->names[k];
        if (r->kind == MO_ROW_COURSE && r->chosen >= 0 && r->chosen < r->count)
            snprintf(lk->value, sizeof lk->value, "%s", r->names[r->chosen]);
        break;
    case MO_ROW_STEPPER: lk->kind = MSR_STEPPER; break;
    case MO_ROW_RANGE:
        lk->kind = MSR_RANGE;
        if (r->maximum > r->minimum)
            lk->lo = (float)(r->low - r->minimum) / (float)(r->maximum - r->minimum),
            lk->hi = (float)(r->high - r->minimum) / (float)(r->maximum - r->minimum);
        break;
    default: lk->kind = MSR_NONE; break;
    }
}
static void ed_log_rows(const char *why)
{
    char t[2048];
    size_t n = 0;
    for (int i = 0; i < E.n && n < sizeof t - 160; i++)
        n += (size_t)snprintf(t + n, sizeof t - n, "%s%d:%d %s=%s", i ? " | " : "", i, E.r[i].panel, E.r[i].label,
                              E.r[i].kind == MO_ROW_TEXT && E.r[i].secret ? "(secret)" : E.r[i].value);
    fprintf(stderr, "menu custom: editor %s: %s; %d rows: %s\n", why, E.face == MO_EDITOR_EDIT ? "Edit rules" : "the create face",
            E.n, t);
}
static int same_words(const char *a, const char *b)   /* equal but for the letters' case (ASCII) */
{
    for (; *a && *b; a++, b++)
        if ((*a >= 'a' && *a <= 'z' ? *a - 32 : *a) != (*b >= 'a' && *b <= 'z' ? *b - 32 : *b))
            return 0;
    return !*a && !*b;
}
static void ed_places(void);
#define ABOUT_SIZE 24.0f
#define ABOUT_LH 28.0f
/* the panels' items and where each stands in its panel (y from the panel's content top) */
static void ed_layout(void)
{
    ed_places();
    {   /* the mode's about line under its settings' heading: its height at the first rules panel's width */
        int st[8];
        const char *about = B.v ? B.v->editor_about : "";
        const int lines = about[0] ? mui_wrap(MENU_UI, about, ABOUT_SIZE, E.x1[1] - E.x0[1] - 72, st, 8) : 0;
        E.about_h = lines > 0 ? (float)(lines < 3 ? lines : 3) * ABOUT_LH + 10 : 0;
    }
    for (int p = 0; p < 3; p++)
        E.nitem[p] = 0, E.content[p] = 0;
    float y[3] = {0, 0, 0};
    E.mode_row = -1, E.mode_group = -1;
    int carry = 0;
    for (int i = 0; i < E.n; i++) {
        mo_rule_row *r = &E.r[i];
        const int p = r->panel < 0 ? 0 : r->panel > 2 ? 2 : r->panel;
        if (r->kind == MO_ROW_MODE) {   /* the mode: the left panel's list (the mode picker's), not a row */
            E.mode_row = i;
            carry = r->group_start && p == 1;   /* (Edit rules: its group goes on from the next row) */
            continue;
        }
        if (p == 0)
            continue;
        /* the mode's own settings: its name the group's heading (the create face's already is), its about line under */
        const char *mode = B.v ? B.v->editor_mode : "";
        if (E.mode_group < 0 && p == 1 && ((carry && !r->group_start) || (r->group_start && mode[0] && same_words(r->heading, mode)))) {
            E.mode_group = i;
            r->group_start = 1;
            if (!r->heading[0])
                snprintf(r->heading, sizeof r->heading, "%s", mode);
        }
        carry = 0;
        if (r->group_start && y[p] > 0)
            y[p] += EGAP;
        if (r->group_start && r->heading[0])
            y[p] += EHEAD;
        if (i == E.mode_group)
            y[p] += E.about_h;
        if (E.nitem[p] >= ITEMS_MAX - 3)
            continue;
        int j = E.nitem[p]++;
        E.it[p][j] = i, E.iy[p][j] = y[p], E.ih[p][j] = MSR_ROW_H + (r->note[0] ? NOTE_H : 0);
        y[p] += E.ih[p][j];
        if (fixed_row(r)) {
            j = E.nitem[p]++;
            E.it[p][j] = IT_FIXED + i, E.iy[p][j] = y[p], E.ih[p][j] = FIXED_H;
            y[p] += FIXED_H;
        }
    }
    {   /* the action at the foot of the first rules panel, Cancel under it (Edit rules) */
        y[1] += 24;
        int j = E.nitem[1]++;
        E.it[1][j] = IT_ACTION, E.iy[1][j] = y[1], E.ih[1][j] = ACTION_H, y[1] += ACTION_H;
        if (E.face == MO_EDITOR_EDIT) {
            y[1] += 8;
            j = E.nitem[1]++;
            E.it[1][j] = IT_CANCEL, E.iy[1][j] = y[1], E.ih[1][j] = 60, y[1] += 60;
        }
    }
    for (int p = 0; p < 3; p++) {
        E.content[p] = y[p];
        if (E.focus[p] >= E.nitem[p])
            E.focus[p] = E.nitem[p] > 0 ? E.nitem[p] - 1 : 0;
    }
}
/* the list's cursor follows the link's chosen mode (the editor opened, a preset loaded, the server's answer); the list
 * read again when the server's official modes change */
/* the editor's mode is this row of the list: an official one by its name, one of YOURS by its file's name (the file is
 * the choice) or by its hash (the lobby's own mode as the server holds it is the choice) */
static int ed_on_choice(const menu_mode_row *m)
{
    if (!B.v || !m)
        return 0;
    if (m->group == MENU_MODE_YOURS)
        return (B.v->editor_mode_file[0] && m->file && !strcmp(m->file, B.v->editor_mode_file)) ||
               (B.v->editor_mode_served && !B.v->editor_mode_file[0] && E.served_hash[0] && m->hash &&
                !strcmp(m->hash, E.served_hash));
    return !B.v->editor_mode_file[0] && !B.v->editor_mode_served && !strcmp(m->name, B.v->editor_mode);
}
static void ed_modes_follow(void)
{
    char key[sizeof E.names_key] = "";
    size_t n = 0;
    if (E.mode_row >= 0)
        for (int k = 0; k < E.r[E.mode_row].count && k < MO_ROW_NAMES; k++)
            n += (size_t)snprintf(key + n, sizeof key - n, "%s\n", E.r[E.mode_row].names[k]);
    if (strcmp(key, E.names_key)) {
        snprintf(E.names_key, sizeof E.names_key, "%s", key);
        mmp_reread(&E.pk);
        E.mode_seen[0] = 0;
    }
    /* the link's choice moved (the editor opened, a mode taken, a preset loaded): the cursor goes to it; a refusal leaves
     * the choice as it was, so the cursor stays on the mode refused */
    char seen[sizeof E.mode_seen];
    snprintf(seen, sizeof seen, "%s\n%s\n%d\n%s", B.v ? B.v->editor_mode : "", B.v ? B.v->editor_mode_file : "",
             B.v ? B.v->editor_mode_served : 0, E.served_hash);
    if (!strcmp(seen, E.mode_seen))
        return;
    snprintf(E.mode_seen, sizeof E.mode_seen, "%s", seen);
    E.pend = 0;
    int at = -1;
    for (int i = 0; i < E.pk.n && at < 0; i++)
        if (ed_on_choice(&E.pk.row[i]))
            at = i;
    if (at >= 0)
        mmp_select(&E.pk, at, B.now);
    else if (B.v && (B.v->editor_mode_file[0] || B.v->editor_mode_served))
        mmp_unselect(&E.pk);   /* (the lobby's own mode, its file not among YOURS: no row; panel 1's heading names it) */
    E.asked_at = at;
    fprintf(stderr, "menu custom: the modes' cursor %s%s%s (the editor's mode %s%s%s%s)\n", at >= 0 ? "on " : "on no row",
            at >= 0 ? E.pk.row[at].name : "", at >= 0 && E.pk.row[at].group == MENU_MODE_YOURS ? " (YOURS)" : "",
            B.v ? B.v->editor_mode : "-", B.v && B.v->editor_mode_file[0] ? ", file " : "", B.v ? B.v->editor_mode_file : "",
            B.v && B.v->editor_mode_served ? ", the lobby's own as served" : "");
}
static void ed_read(void)
{
    B.v = mo_view();
    const int face = B.v ? B.v->editor : MO_EDITOR_NONE;
    if (face != E.face) {
        E.face = face;
        E.panel = face == MO_EDITOR_CREATE ? 0 : 1;
        for (int p = 0; p < 3; p++)
            E.focus[p] = 0, E.top_from[p] = E.top_to[p] = 0, E.f_from[p] = E.f_to[p] = 0, E.t_top[p] = E.t_f[p] = B.now;
        E.end = 0, E.drag = 0, E.typing = 0, E.grid_on = 0;
        mps_close(&E.sheet);
        E.names_key[0] = 0, E.mode_seen[0] = 0, E.served_hash[0] = 0, E.asked_at = -1, E.pend = 0, E.key = 0;
        mmp_note(&E.pk, -1, NULL);
        if (face == MO_EDITOR_NONE)
            E.asked = 0;
        else {
            mmp_enter(&E.pk, B.now);   /* (the Modes folder read again: a file just put there shows) */
            if (s_ls == &s_lstore.src)
                mps_store_open(&s_lstore);   /* (the Presets folder read again) */
        }
    }
    E.n = 0;
    if (face == MO_EDITOR_NONE || !menu_online_rule)
        return;
    const int n = B.v->editor_rows < ROWS_MAX ? B.v->editor_rows : ROWS_MAX;
    for (int i = 0; i < n; i++)
        if (menu_online_rule(MO_RULES_EDITOR, i, &E.r[E.n]))
            E.n++;
    {   /* the rows' key: what a preset's body says may have changed when it moves (the store works the list out again) */
        uint32_t h = 2166136261u;
        const char *t[3] = {B.v->editor_mode, B.v->editor_mode_file, E.names_key};
        for (int i = 0; i < E.n; i++) {
            const mo_rule_row *r = &E.r[i];
            const int32_t num[6] = {r->kind, r->chosen, r->on, r->low, r->high, r->number};
            for (const char *c = r->value; *c; c++)
                h = (h ^ (uint8_t)*c) * 16777619u;
            for (int k = 0; k < 6; k++)
                h = (h ^ (uint32_t)num[k]) * 16777619u;
        }
        for (int k = 0; k < 3; k++)
            for (const char *c = t[k]; *c; c++)
                h = (h ^ (uint8_t)*c) * 16777619u;
        h = (h ^ (uint32_t)B.v->editor_mode_served) * 16777619u;
        if (h != E.key) {
            E.key = h;
            E.served_hash[0] = 0;   /* (the lobby's own mode: its hash from the editor's body) */
            static char body[MENU_PRESET_BODY_MAX];
            if (B.v->editor_mode_served && menu_online_preset && menu_online_preset(body, sizeof body) > 0)
                mps_body_text(body, "modeHash", E.served_hash, sizeof E.served_hash);
        }
    }
    ed_layout();
    ed_modes_follow();
    if (s_ls == &s_lstore.src)
        mps_store_frame(&s_lstore, E.key);
    {   /* a refusal on the mode's row: the row the player last asked for (else the cursor's); its file being read */
        const char *note = B.v->editor_mode_note;
        const int at = E.asked_at >= 0 ? E.asked_at : E.pk.off ? -1 : E.pk.cur;
        mmp_note(&E.pk, note[0] && !B.v->editor_mode_reading ? at : -1, note);
        mmp_pending(&E.pk, B.v->editor_mode_reading ? at : -1);
    }
}
/* (menu.c) the program's list of modes changed (a scan done): the editor's list read again */
void mcl_modes_changed(void)
{
    if (B.ready && E.face != MO_EDITOR_NONE) {
        mmp_reread(&E.pk);
        E.mode_seen[0] = 0;   /* (the cursor on the editor's mode again: a file's row may be there now) */
        if (s_ls == &s_lstore.src)
            mps_store_dirty(&s_lstore);   /* (a preset's file there, changed or gone) */
    }
}
static int ed_item(void) { return E.nitem[E.panel] > 0 ? E.it[E.panel][E.focus[E.panel]] : -1; }
static int ed_view_h(int p);
static float ed_top(int p) { return glide(E.top_from[p], E.top_to[p], E.t_top[p], T_QUICK); }
static void ed_scroll(int p, float top)
{
    const float most = E.content[p] - ed_view_h(p);
    top = top > most ? most : top;
    top = top < 0 ? 0 : top;
    if (top == E.top_to[p])
        return;
    E.top_from[p] = ed_top(p), E.top_to[p] = top, E.t_top[p] = B.now;
}
/* a panel's scroll bar's asks (menu_ui.h mui_bar, in 1080ths): a drag there at once, a page as the panel's glide, the
 * wheel's turns a row a notch (as the wheel's) */
static void ed_bar_take(int p)
{
    float at, turns;
    const int a = mui_bar_take(&E.bar[p], &at, &turns);
    const float most = fmaxf(0, E.content[p] - (float)ed_view_h(p));
    if (a & MUI_BAR_DRAG)
        E.top_from[p] = E.top_to[p] = at < 0 ? 0 : at > most ? most : at, E.t_top[p] = B.now;
    else if (a & MUI_BAR_PAGE)
        ed_scroll(p, at);
    if (a & MUI_BAR_WHEEL)
        ed_scroll(p, E.top_to[p] - turns * MSR_ROW_H);
}
static void ed_focus(int p, int k)
{
    if (E.nitem[p] <= 0)
        return;
    k = k < 0 ? 0 : k >= E.nitem[p] ? E.nitem[p] - 1 : k;
    if (k != E.focus[p] || p != E.panel)
        E.end = 0;
    E.f_from[p] = glide(E.f_from[p], E.f_to[p], E.t_f[p], T_QUICK), E.f_to[p] = E.iy[p][k], E.t_f[p] = B.now;
    E.focus[p] = k, E.panel = p;
    const float y0 = E.iy[p][k], y1 = y0 + E.ih[p][k], vh = (float)ed_view_h(p);
    if (y0 - 50 < E.top_to[p])
        ed_scroll(p, y0 - 50);
    else if (y1 > E.top_to[p] + vh)
        ed_scroll(p, y1 - vh);
}
static void ed_panel(int p)
{
    p = p < 0 ? 0 : p > 2 ? 2 : p;
    if (p == 0) {   /* the left panel: the modes (the mode picker keeps its cursor) */
        E.panel = 0, E.end = 0;
        return;
    }
    if (E.nitem[p] <= 0)
        return;
    E.panel = p;
    ed_focus(p, E.focus[p]);
}

/* an act on the row (menu_setrow.h's msr_act): the link's step, next, set or a range end's number */
static void ed_row_act(int row, const msr_act *a)
{
    if (row < 0 || row >= E.n)
        return;
    const mo_rule_row *r = &E.r[row];
    char arg[64];
    switch (a->what) {
    case MSR_DO_STEP: snprintf(arg, sizeof arg, "%d %d %d", row, r->kind == MO_ROW_RANGE ? a->end : 0, a->step); break;
    case MSR_DO_NEXT: snprintf(arg, sizeof arg, "%d 0 0", row); break;
    case MSR_DO_PREV: snprintf(arg, sizeof arg, "%d 0 %d", row, MO_STEP_PREV); break;
    case MSR_DO_SET: snprintf(arg, sizeof arg, "%d 0 %d", row, a->value); break;
    case MSR_DO_AMOUNT: {
        const int span = r->maximum - r->minimum, v = r->minimum + (int)lroundf(clamp01(a->amount) * (float)span);
        snprintf(arg, sizeof arg, "%d %d %d", row, a->end, v);
        break;
    }
    default: return;
    }
    const int set = a->what == MSR_DO_SET || a->what == MSR_DO_AMOUNT;
    char label[48];
    snprintf(label, sizeof label, "%s", r->label);
    act(set ? MO_ACT_RULE_SET : MO_ACT_RULE_STEP, arg);
    ed_read();
    const mo_rule_row *now = row < E.n ? &E.r[row] : NULL;
    fprintf(stderr, "menu custom: %s %s: %s; summary \"%s\"\n", label, set ? "set" : "stepped", now ? now->value : "-",
            B.v ? B.v->editor_summary : "");
}
/* the mode under the list's cursor is the one chosen (the create face's way): one of BUILT-IN is sent to the link by its
 * place among the server's official modes; one of YOURS only moves the cursor until a host's own mode is sent
 * (MO_ACT_RULE_MODE_FILE, menu_mode_row.path: native/presets-own-mode) */
static void ed_mode(int k);
/* one of YOURS sent as the host's own mode (MO_ACT_RULE_MODE_FILE, its path): the link reads and compiles it; taken, the
 * editor's rows are the file's parameters, else the editor's mode stays and editor_mode_note says why */
static void ed_mode_file(int i)
{
    E.pend = 0;
    if (i < 0 || i >= E.pk.n || !E.pk.row[i].path || !E.pk.row[i].path[0])
        return;
    E.asked_at = i;
    char name[96];
    snprintf(name, sizeof name, "%s", E.pk.row[i].name);
    act(MO_ACT_RULE_MODE_FILE, E.pk.row[i].path);
    ed_read();
    fprintf(stderr, "menu custom: mode %s (%s): %s%s\n", name, E.pk.row[i].file,
            B.v && B.v->editor_mode_reading ? "being read and compiled" : B.v && B.v->editor_mode_note[0] ? "refused: " : "taken; mode ",
            !B.v || B.v->editor_mode_reading ? "" : B.v->editor_mode_note[0] ? B.v->editor_mode_note : B.v->editor_mode);
}
/* the mode under the list's cursor is the one chosen (as Practice's): one of BUILT-IN is sent at once by its place among
 * the server's official modes; one of YOURS once the cursor rests on it (a held stick passes over the files without
 * reading each), or at once (`now`: a click, A, CREATE). The mode already the editor's is not sent again (a file sent
 * again would put its values back to its defaults), only its row set again to take a refusal's note down */
static void ed_mode_pick(int now)
{
    const menu_mode_row *m = mmp_current(&E.pk);
    E.pend = 0;
    if (!m || !B.v)
        return;
    const int note = B.v->editor_mode_note[0] != 0;
    if (ed_on_choice(m)) {
        E.asked_at = E.pk.cur;
        if (note && E.mode_row >= 0)
            ed_mode(E.r[E.mode_row].chosen);
        return;
    }
    if (m->group == MENU_MODE_BUILT_IN) {
        const int k = ed_mode_index(m->name);
        E.asked_at = E.pk.cur;
        if (k >= 0 && E.mode_row >= 0)
            ed_mode(k);
    } else if (m->group == MENU_MODE_YOURS) {
        if (now)
            ed_mode_file(E.pk.cur);
        else
            E.pend = E.pk.cur + 1, E.pend_at = B.now;
    }
}
#define PEND_REST 0.15   /* the cursor's rest before one of YOURS is sent (s) */
static void ed_pend_frame(int flush)
{
    if (E.pend && (flush || B.now - E.pend_at >= PEND_REST) && E.pend - 1 == E.pk.cur && !E.pk.off)
        ed_mode_file(E.pk.cur);
    else if (E.pend && (E.pend - 1 != E.pk.cur || E.pk.off))
        E.pend = 0;
}
/* the cursor stands on a mode the editor does not have: one of YOURS not yet sent, or refused (its note on the row):
 * CREATE / SAVE RULES are dimmed and do nothing, as Practice's START with a file that does not compile */
static int ed_blocked(void)
{
    const menu_mode_row *m = mmp_current(&E.pk);
    if (!m || ed_on_choice(m))
        return 0;
    return E.pend || (B.v && B.v->editor_mode_reading) || (B.v && B.v->editor_mode_note[0] && E.asked_at == E.pk.cur);
}
static void ed_mode_move(int step)
{
    if (mmp_move(&E.pk, step, B.now))
        ed_mode_pick(0);
}
static void ed_mode(int k)
{
    if (E.mode_row < 0)
        return;
    char arg[32];
    snprintf(arg, sizeof arg, "%d 0 %d", E.mode_row, k);
    act(MO_ACT_RULE_SET, arg);
    ed_read();
    fprintf(stderr, "menu custom: mode %s\n", B.v ? B.v->editor_mode : "");
}
/* ---- the lobby's presets (menu_presets.h): the editor's body (the link's), its Default (a new lobby's on this server),
 * a preset's state, a load ---- */
static int ls_body(void *u, char *out, int bytes)
{
    (void)u;
    return menu_online_preset ? menu_online_preset(out, bytes) : 0;
}
static int ls_default(void *u, char *out, int bytes)
{
    (void)u;
    return menu_online_preset_default ? menu_online_preset_default(out, bytes) : 0;
}
static const char *ls_default_mode(void *u)
{
    (void)u;
    return E.mode_row >= 0 && E.r[E.mode_row].count > 0 ? E.r[E.mode_row].names[0] : "";
}
/* one of YOURS by its file (Changed: another hash); else a mode the server's mode row names; else Missing */
static int ls_state(void *u, const menu_preset *p)
{
    (void)u;
    if (p->mode_file[0])
        return mps_file_state(p->mode_file, p->mode_hash, NULL, 0);
    return ed_mode_index(p->mode) >= 0 ? MPS_OK : MPS_MISSING;
}
/* a body laid on the editor: its file sent first (one of YOURS: MO_ACT_RULE_MODE_FILE), then the body
 * (MO_ACT_PRESET_LOAD); the rows read again, the list's cursor on the editor's mode; a refusal is the mode's note */
static void ls_load(void *u, const char *body, const menu_preset *p)
{
    (void)u;
    char path[520] = "";
    if (p && p->mode_file[0] && mps_file_state(p->mode_file, p->mode_hash, path, sizeof path) == MPS_MISSING)
        return;
    E.pend = 0;
    if (path[0])
        act(MO_ACT_RULE_MODE_FILE, path);
    act(MO_ACT_PRESET_LOAD, body);
    E.mode_seen[0] = 0;   /* (the cursor follows the editor's mode, whatever it stood on) */
    ed_read();
    if (B.v && B.v->editor_mode_reading)
        fprintf(stderr, "menu custom: preset \"%s\": its mode file %s being read; the preset laid once it is taken\n",
                p ? p->name : "Default", p ? p->mode_file : "-");
    else
        fprintf(stderr, "menu custom: preset \"%s\" loaded: mode %s%s%s; summary \"%s\"%s%s\n", p ? p->name : "Default",
                B.v ? B.v->editor_mode : "-", path[0] ? " from " : "", path[0] ? p->mode_file : "", B.v ? B.v->editor_summary : "",
                B.v && B.v->editor_mode_note[0] ? "; refused: " : "", B.v ? B.v->editor_mode_note : "");
}
static const mps_page s_lspage = {MENU_PRESETS_LOBBY, NULL, ls_body, ls_default, ls_default_mode, ls_state, ls_load};
static void ed_sheet_open(void)
{
    if (!s_ls)
        return;
    ed_pend_frame(1);
    if (s_ls == &s_lstore.src)
        mps_store_frame(&s_lstore, E.key);
    mps_open(&E.sheet, s_ls, B.now);
}

static void ed_action(void)
{
    ed_pend_frame(1);   /* (one of YOURS under the cursor, not yet sent: now) */
    if (ed_blocked()) {
        fprintf(stderr, "menu custom: %s: not sent (the mode under the cursor is not the editor's: %s)\n",
                E.face == MO_EDITOR_EDIT ? "SAVE RULES" : "CREATE", B.v && B.v->editor_mode_note[0] ? B.v->editor_mode_note : "-");
        return;
    }
    if (E.face == MO_EDITOR_CREATE) {
        if (B.v && B.v->awaiting)
            return;                                   /* (a create on its way) */
        fprintf(stderr, "menu custom: CREATE (summary \"%s\")\n", B.v ? B.v->editor_summary : "");
        E.asked = 1, B.asked = 1;
        act(MO_ACT_CREATE, 0);
    } else if (E.face == MO_EDITOR_EDIT) {
        fprintf(stderr, "menu custom: SAVE RULES (summary \"%s\")\n", B.v ? B.v->editor_summary : "");
        act(MO_ACT_SAVE, 0);
    }
    ed_read();
}
static void ed_cancel(void)
{
    fprintf(stderr, "menu custom: %s\n", E.face == MO_EDITOR_EDIT ? "Edit rules: Cancel" : "the create face: Back");
    act(MO_ACT_EDITOR_CANCEL, 0);
    ed_read();
}

/* ---- typing a text row (the name, the password): the keyboard types at once, a pad's A opens the pads' keyboard; each
 * change goes to the link as typed (the launcher's binding), Esc puts the words back ---- */
static void ed_type_begin(int row, int pad)
{
    const mo_rule_row *r = &E.r[row];
    E.typing = 1, E.type_row = row;
    mui_field_init(&E.field, r->secret ? MUI_FIELD_PASSWORD : MUI_FIELD_PLAIN, r->most > 0 ? r->most : MUI_LOBBY_NAME_MAX,
                   r->hint[0] ? r->hint : NULL);
    mui_field_set(&E.field, r->text);
    snprintf(E.was, sizeof E.was, "%s", r->text);
    snprintf(E.sent, sizeof E.sent, "%s", r->text);
    mui_focus(&E.field);
    if (pad)
        mui_osk_open(&B.osk, B.now);
}
static void ed_type_send(void)
{
    const char *t = mui_field_text(&E.field);
    if (!strcmp(t, E.sent))
        return;
    snprintf(E.sent, sizeof E.sent, "%s", t);
    char arg[MUI_FIELD_BYTES + 16];
    snprintf(arg, sizeof arg, "%d %s", E.type_row, t);
    act(MO_ACT_RULE_TEXT, arg);
    ed_read();
}
static void ed_type_end(int keep)
{
    if (!keep)
        mui_field_set(&E.field, E.was);
    ed_type_send();
    E.typing = 0;
    mui_osk_close(&B.osk);
    if (mui_focused() == &E.field)
        mui_focus(NULL);
    if (E.type_row < E.n)
        fprintf(stderr, "menu custom: %s %s\n", E.r[E.type_row].label, E.r[E.type_row].secret ? "(secret)" : E.r[E.type_row].value);
}

/* ---- the fixed course's cards in the rules' place ---- */
static void grid_frame(void)
{
    const int on = B.v && B.v->editor_picking && B.v->editor_picking_row >= 0 && B.v->editor_picking_row < E.n;
    if (on && !E.grid_on) {
        const mo_rule_row *r = &E.r[B.v->editor_picking_row];
        uint32_t l[MO_ROW_COURSES];
        for (int i = 0; i < r->ncourse; i++)
            l[i] = (uint32_t)r->courses[i];
        const float w = E.x1[2] - E.x0[1] - 40;
        cpk_grid_init(&E.grid, HT_GRID, w);
        cpk_grid_set(&E.grid, l, r->ncourse, 0, (uint32_t)r->course, EY1 - EY0 - 120, B.now);
        E.grid_row = B.v->editor_picking_row, E.grid_t = B.now;
        fprintf(stderr, "menu custom: the course cards: %d courses, on %d\n", r->ncourse, r->course);
    }
    E.grid_on = on;
}
static void grid_pick(uint32_t course)
{
    char arg[32];
    snprintf(arg, sizeof arg, "%d %u", E.grid_row, course);
    act(MO_ACT_RULE_COURSE, arg);
    ed_read();
    E.grid_on = 0;
    fprintf(stderr, "menu custom: course %u picked: %s\n", course, E.grid_row < E.n ? E.r[E.grid_row].value : "-");
}
static void grid_done(void)
{
    char arg[32];
    snprintf(arg, sizeof arg, "%d 0", E.grid_row);
    act(MO_ACT_RULE_PICKER, arg);
    ed_read();
    E.grid_on = 0;
}

/* the editor's buttons: 1 when the create face's Back was taken (the browser face again) */
static void ed_click(int it, uint32_t btn);
static int ed_update(double now, uint32_t pr, uint32_t held, uint32_t rep)
{
    ed_read();
    grid_frame();
    if (E.face == MO_EDITOR_NONE)
        return 1;
    if (E.sheet.open) {   /* the PRESETS sheet in the rules' place takes the buttons and the pointer (a load closes it) */
        if (B.click > 0)
            mps_click(&E.sheet, B.click, B.click_btn);
        else if (B.wheel != 0)   /* (the wheel as the sheet takes it: a click's LEFT / RIGHT, up RIGHT) */
            mps_click(&E.sheet, MPS_HIT_PANEL, B.wheel > 0 ? MENU_BTN_RIGHT : MENU_BTN_LEFT);
        B.click = 0, B.wheel = 0;
        mps_pointer(&E.sheet, B.px, B.py, B.pvalid, B.pheld);
        if (mps_update(&E.sheet, s_ls, now, pr, held, rep) == MPS_LOADED)
            ed_read();
        return 0;
    }
    if (E.typing) {
        const float px = mui_from_efb_x(B.px), py = mui_from_efb_y(B.py);
        const int pressed = B.pvalid && B.pheld && !B.pwas;
        int over = 0;
        if (B.pvalid) {
            over = mui_osk_pointer(&B.osk, &E.field, px, py, pressed, now);
            over |= mui_field_pointer(&E.field, px, py, pressed, B.pheld, now);
        }
        B.pwas = B.pheld;
        if (B.osk.open)
            mui_osk_input(&B.osk, &E.field, held, pr, now);
        else if (pr & MENU_BTN_OK)
            mui_osk_open(&B.osk, now);
        else if (pr & MENU_BTN_BACK)
            E.field.event = MUI_CANCEL;
        ed_type_send();
        const int e = mui_field_take(&E.field);
        if (e == MUI_SENT || e == MUI_TAB)
            ed_type_end(1);
        else if (e == MUI_CANCEL)
            ed_type_end(0);
        else if (B.click && !over && B.click != HT_ED + E.type_row * MSR_HITS + MSR_HIT_ROW)
            ed_type_end(1);   /* a click off the field and the keyboard: done */
        B.click = 0;
        return 0;
    }
    B.pwas = B.pheld;
    if (B.click) {
        const int it = B.click;
        const uint32_t b = B.click_btn;
        B.click = 0;
        if (it == -2)
            return 1;
        ed_click(it, b);
        return 0;
    }
    if (B.wheel != 0) {
        if (E.grid_on)
            cpk_grid_wheel(&E.grid, B.wheel);
        else
            ed_scroll(E.panel, E.top_to[E.panel] - B.wheel * MSR_ROW_H);
        B.wheel = 0;
    }
    if (E.grid_on) {
        cpk_grid_update(&E.grid, now - E.grid_t > 0.1 ? 0.1 : now - E.grid_t);
        E.grid_t = now;
        uint32_t c;
        if (pr & MENU_BTN_BACK)
            grid_done();
        else if (cpk_grid_input(&E.grid, pr | (rep & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT | MENU_BTN_RIGHT)), now, &c))
            grid_pick(c);
        return 0;
    }
    ed_pend_frame(0);
    if (pr & MENU_BTN_START) {
        ed_action();
        return 0;
    }
    if ((pr & MENU_BTN_Y) && s_ls) {   /* Y: the PRESETS sheet, from anywhere on the editor */
        ed_sheet_open();
        return 0;
    }
    if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        ed_panel(E.panel + ((pr & MENU_BTN_R) ? 1 : -1));
        return 0;
    }
    const uint32_t ud = pr | (rep & (MENU_BTN_UP | MENU_BTN_DOWN));
    if (E.panel == 0) {   /* the left panel: the modes (the PRESET row over them is the pointer's and Y's) */
        if (pr & MENU_BTN_BACK) {
            ed_cancel();
            return E.face == MO_EDITOR_CREATE;
        }
        if (ud & (MENU_BTN_UP | MENU_BTN_DOWN))
            ed_mode_move((ud & MENU_BTN_UP) ? -1 : 1);
        else if (pr & (MENU_BTN_OK | MENU_BTN_RIGHT)) {
            ed_pend_frame(1);   /* (one of YOURS under the cursor: sent now) */
            if (!ed_blocked())
                ed_panel(1);
        }
        return 0;
    }
    if (pr & MENU_BTN_BACK) {   /* (B the modes, B again Back or Cancel: the three faces alike) */
        ed_panel(0);
        return 0;
    }
    if (ud & MENU_BTN_UP) {
        ed_focus(E.panel, E.focus[E.panel] - 1);
        return 0;
    }
    if (ud & MENU_BTN_DOWN) {
        ed_focus(E.panel, E.focus[E.panel] + 1);
        return 0;
    }
    const int it = ed_item();
    if (it == IT_ACTION || it == IT_CANCEL || (it >= IT_FIXED && it < IT_FIXED + ROWS_MAX) ||
        (it >= 0 && it < E.n && E.r[it].kind == MO_ROW_VALUE)) {
        if (pr & MENU_BTN_OK) {
            if (it == IT_ACTION)
                ed_action();
            else if (it == IT_CANCEL)
                ed_cancel();
            else if (it >= IT_FIXED) {
                char arg[32];
                snprintf(arg, sizeof arg, "%d 1", it - IT_FIXED);
                act(MO_ACT_RULE_PICKER, arg);
                ed_read();
            }
        } else if (pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT))
            ed_panel(E.panel + ((pr & MENU_BTN_RIGHT) ? 1 : -1));
        return 0;
    }
    if (it < 0 || it >= E.n)
        return 0;
    if (E.r[it].kind == MO_ROW_TEXT) {
        if (pr & MENU_BTN_OK)
            ed_type_begin(it, 1);
        else if (pr & (MENU_BTN_LEFT | MENU_BTN_RIGHT))
            ed_panel(E.panel + ((pr & MENU_BTN_RIGHT) ? 1 : -1));
        return 0;
    }
    msr_look lk;
    look_of(&E.r[it], &lk);
    msr_act a;
    if (msr_keys(&lk, &E.end, pr, rep, &a))
        ed_row_act(it, &a);
    return 0;
}
static void ed_click(int it, uint32_t btn)
{
    if (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {   /* the wheel over a panel */
        const float w = (btn & MENU_BTN_RIGHT) ? 1.0f : -1.0f;
        if (E.grid_on)
            cpk_grid_wheel(&E.grid, w);
        else if (it >= HT_EPANEL && it < HT_EPANEL + 3)
            ed_scroll(it - HT_EPANEL, E.top_to[it - HT_EPANEL] - w * MSR_ROW_H);
        return;
    }
    uint32_t c;
    if (E.grid_on) {
        if (cpk_grid_owns(&E.grid, it) && cpk_grid_click(&E.grid, it, B.now, &c))
            grid_pick(c);
        else if (it == HT_DONE)
            grid_done();
        return;
    }
    if (mmp_hit(&E.pk, it) >= 0) {
        E.panel = 0;
        mmp_select(&E.pk, mmp_hit(&E.pk, it), B.now);
        ed_mode_pick(1);
    } else if (it == MPS_HIT_ROW && s_ls)
        ed_sheet_open();
    else if (it == HT_ACTION)
        ed_action();
    else if (it == HT_CANCEL)
        ed_cancel();
    else if (it >= HT_FIXED && it < HT_FIXED + ROWS_MAX) {
        char arg[32];
        snprintf(arg, sizeof arg, "%d 1", it - HT_FIXED);
        act(MO_ACT_RULE_PICKER, arg);
        ed_read();
    } else if (it >= HT_ED && it < HT_ED + ROWS_MAX * MSR_HITS) {
        const int row = (it - HT_ED) / MSR_HITS, part = (it - HT_ED) % MSR_HITS;
        if (row >= E.n)
            return;
        const int p = E.r[row].panel;
        int was = 0;
        for (int k = 0; k < E.nitem[p]; k++)
            if (E.it[p][k] == row)
                was = E.panel == p && E.focus[p] == k, ed_focus(p, k);
        if (E.r[row].kind == MO_ROW_TEXT) {
            ed_type_begin(row, 0);
            return;
        }
        msr_look lk;
        look_of(&E.r[row], &lk);
        msr_act a;
        int drag = 0;
        if (msr_click(&lk, part, was, &E.end, &drag, &a))
            ed_row_act(row, &a);
        if (drag)
            E.drag = row + 1;
    } else if (it >= HT_EHINT && it < HT_EHINT + HINTS) {
        const uint32_t b = B.ehint_btn[it - HT_EHINT];
        if (b == MENU_BTN_START)
            ed_action();
        else if (b == MENU_BTN_Y)
            ed_sheet_open();
        else if (b == MENU_BTN_BACK) {
            if (E.grid_on)
                grid_done();
            else if (E.panel != 0)
                ed_panel(0);
            else
                ed_cancel();
        }
    }
}
static int ed_view_h(int p)
{
    (void)p;
    return (int)(EY1 - EY0 - 40);
}

/* ---- the editor's drawing ---- */
static void text_fit(float x, float y, int face, const char *s, float size, int align, uint32_t c, float room)
{
    char t[300];
    snprintf(t, sizeof t, "%s", s);
    if (room > 0 && m2_tw(face, t, size) > room) {
        size_t n = strlen(t);
        while (n > 0) {
            while (n > 0 && ((unsigned char)t[n - 1] & 0xC0) == 0x80)
                n--;
            if (n > 0)
                n--;
            char u[304];
            snprintf(u, sizeof u, "%.*s...", (int)n, s);
            if (m2_tw(face, u, size) <= room || n == 0) {
                snprintf(t, sizeof t, "%s", u);
                break;
            }
        }
    }
    m2_tx(x, y, face, t, size, align, c);
}
/* words wrapped to `w` from y (the caps' middle of the first line), `lh` apart; the lines drawn */
static int wrap_tx(float x, float y, const char *s, float size, float w, float lh, uint32_t c, int most)
{
    int st[12];
    const int n = mui_wrap(MENU_UI, s, size, w, st, 12);
    int k = 0;
    for (; k < n && k < most; k++) {
        const int b = k + 1 < n ? st[k + 1] : (int)strlen(s);
        char line[256];
        snprintf(line, sizeof line, "%.*s", b - st[k], s + st[k]);
        m2_tx(x, y + k * lh, MENU_UI, line, size, 0, c);
    }
    return k;
}
static void hint(float *x, int right, unsigned action, const char *word, uint32_t btn, int id, uint32_t *slot, float a)
{
    const float cap = menu_label_cap(MENU_UI, 30), gap = menu_button_glyph_gap(cap);
    const float h = 52, kw = menu_button_glyph_width(action, cap), ww = m2_tw(MENU_UI, word, 30);
    const float total = kw + gap + ww, x0 = right ? *x - total : *x, y = HINT_Y;
    m2_group(0, 1, a);
    menu_button_glyph(action, x0, y, cap, a);
    m2_tx(x0 + kw + gap, y, MENU_UI, word, 30, 0, TC(MENU_WHITE));
    *slot = btn;
    m2_hit(id, x0 - 6, y - h / 2 - 6, x0 + total + 6, y + h / 2 + 6);
    mt_node(menu_hint_key(action), MT_BUTTON, word, id, 0, NULL);
    *x = right ? x0 - 34 : x0 + total + 34;
}
/* the panels' places now (the left panel: the PRESET row and the modes; then two rules panels) */
static void ed_places(void)
{
    const float gap = s_epanel[1];
    float x = PX0;
    E.x0[0] = x, E.x1[0] = x + MODE_W, x += MODE_W + gap;   /* (the left panel on both faces: the presets, the modes) */
    float w = (s_W - 64 - x - gap) / 2;
    w = w > s_epanel[0] ? s_epanel[0] : w;
    E.x0[1] = x, E.x1[1] = x + w;
    E.x0[2] = x + w + gap, E.x1[2] = x + 2 * w + gap;
}
static void draw_lock(float x, float y, float s, uint32_t c)   /* the browser's lock: x its left, y its middle, s tall */
{
    const float w = s * 0.82f;
    m2_ring(x + w * 0.16f, y - s * 0.5f, x + w * 0.84f, y + s * 0.15f, w * 0.34f, s * 0.13f, c);
    m2_rrect(x, y - s * 0.06f, x + w, y + s * 0.5f, s * 0.1f, c);
}
static void ed_draw_row(int i, float x0, float x1, float y0, int focused, float a)
{
    const mo_rule_row *r = &E.r[i];
    const float y = y0 + MSR_ROW_H / 2;
    /* (the driver's tree: the row by its stable name, custom_rules.h RowId, as net_lobby.cpp says it) */
    const char *key = !MT_ON ? NULL : r->key[0] ? mt_kid("", r->key) : mt_k("row%d", i);
    const msr_place pl = {x0 + 16, x1 - 16, y, x0 + 36, x0 + 36 + (x1 - x0) * 0.42f, x1 - 28, key};
    if (r->kind == MO_ROW_TEXT || r->kind == MO_ROW_VALUE) {
        m2_group(0, 1, a);
        const float col = pl.col_x, vx1 = pl.value_x1;
        text_fit(pl.label_x, y, MENU_UI, r->label, MSR_LABEL, 0, TC(MENU_WHITE), col - pl.label_x - 16);
        m2_hit(HT_ED + i * MSR_HITS + MSR_HIT_ROW, pl.x0, y - MSR_ROW_H / 2, pl.x1, y + MSR_ROW_H / 2);
        mt_node(key, r->kind == MO_ROW_TEXT ? MT_FIELD : MT_ROW, r->label, HT_ED + i * MSR_HITS + MSR_HIT_ROW,
                MT_IF(focused, MT_FOCUSED) | MT_IF(E.typing && E.type_row == i, MT_EDITING),
                r->kind == MO_ROW_TEXT && E.typing && E.type_row == i && !r->secret ? E.field.text
                : r->kind == MO_ROW_TEXT && !r->text[0] ? "" : r->value);
        if (r->kind == MO_ROW_VALUE)
            text_fit(vx1, y, MENU_UI, r->value, 30, 1, r->marked ? TC(MENU_ACCENT) : TC(MENU_DIM), vx1 - col);
        else if (E.typing && E.type_row == i)
            mui_field_draw(&E.field, col, y - 24, vx1, y + 24, 30, 1, B.now);
        else {
            m2_rrect(col, y - 24, vx1, y + 24, 6, focused ? 0x2E322EFFu : RAISED);
            if (r->text[0])
                text_fit(col + 16, y, MENU_UI, r->value, 30, 0, TC(MENU_WHITE), vx1 - col - 32);
            else if (r->hint[0])
                text_fit(col + 16, y, MENU_UI, r->hint, 30, 0, TC(MENU_OFF), vx1 - col - 32);
        }
    } else {
        msr_look lk;
        look_of(r, &lk);
        msr_draw(&pl, r->label, &lk, focused, E.end, HT_ED + i * MSR_HITS, a, &E.drawn[i]);
    }
    if (r->note[0]) {
        m2_group(0, 1, a);
        text_fit(pl.label_x, y0 + MSR_ROW_H + 6, MENU_UI, r->note, 24, 0, TC(MENU_DIM), pl.value_x1 - pl.label_x);
    }
}
/* the rules panel p: its groups' headings and hairlines, the rows, the action; clipped and scrolled */
static void ed_draw_panel(int p, float f, float a)
{
    const float x0 = E.x0[p], x1 = E.x1[p], cy0 = EY0 + 20, cy1 = EY1 - 20;
    m2_group(x0, f, a);
    m2_rrect(x0, EY0, x1, EY1, 14, WELL);   /* (opaque, as every panel) */
    m2_hit(HT_EPANEL + p, x0, EY0, x1, EY1);
    mt_push(mt_k("panel%d", p), MT_PANEL, NULL, HT_EPANEL + p, MT_IF(E.panel == p, MT_FOCUSED));
    mt_list(E.nitem[p], 0);
    ed_bar_take(p);
    const float top = ed_top(p);
    mui_clip_push(x0, cy0, x1, cy1);
    if (E.panel == p && !E.grid_on && E.nitem[p] > 0) {   /* the focused item's slab and tick, gliding */
        const int k = E.focus[p], it = E.it[p][k];
        const float fy = cy0 + glide(E.f_from[p], E.f_to[p], E.t_f[p], T_QUICK) - top;
        if (it != IT_ACTION && it != IT_CANCEL) {
            m2_group(x0, f, a);
            m2_rrect(x0 + 16, fy + 4, x1 - 16, fy + E.ih[p][k] - 4, 6, RAISED);
            m2_plate(x0 + 16, fy + E.ih[p][k] / 2, 10, 34, TC(MENU_ACCENT));
        }
    }
    float prev_y = -1;
    for (int k = 0; k < E.nitem[p]; k++) {
        const int it = E.it[p][k];
        const float y0 = cy0 + E.iy[p][k] - top;
        if (it >= 0 && it < E.n) {
            const mo_rule_row *r = &E.r[it];
            if (r->group_start && k > 0) {   /* the gap before a group: a hairline, then its heading */
                const float hy = y0 - (r->heading[0] ? EHEAD : 0) - (it == E.mode_group ? E.about_h : 0) - EGAP / 2;
                m2_group(x0, f, a);
                if (hy > cy0 && hy < cy1)
                    m2_line(x0 + 24, hy, x1 - 24, hy, 2, EDGE);
            }
            if (r->group_start && r->heading[0]) {
                char h[64];
                size_t q = 0;
                for (; r->heading[q] && q < sizeof h - 1; q++)
                    h[q] = (r->heading[q] >= 'a' && r->heading[q] <= 'z') ? (char)(r->heading[q] - 32) : r->heading[q];
                h[q] = 0;
                m2_group(x0, f, a);
                const float hy = y0 - EHEAD / 2 + 4 - (it == E.mode_group ? E.about_h : 0);
                m2_tx(x0 + 36, hy, MENU_DISPLAY, h, 26, 0, TC(MENU_FAINT));
                if (it == E.mode_group && E.about_h > 0 && B.v)   /* the mode's about line under its name */
                    wrap_tx(x0 + 36, hy + EHEAD / 2 + 6 + ABOUT_LH / 2, B.v->editor_about, ABOUT_SIZE, x1 - x0 - 72, ABOUT_LH,
                            TC(MENU_DIM), 3);
            }
        }
        (void)prev_y;
        if (y0 + E.ih[p][k] < cy0 - 1 || y0 > cy1 + 1)
            continue;
        const int focused = E.panel == p && E.focus[p] == k && !E.grid_on;
        if (it >= 0 && it < E.n)
            ed_draw_row(it, x0, x1, y0, focused, a);
        else if (it >= IT_FIXED && it < IT_FIXED + ROWS_MAX) {   /* the fixed course's name: pressed, the cards again */
            const mo_rule_row *r = &E.r[it - IT_FIXED];
            m2_group(0, 1, a);
            text_fit(x1 - 44, y0 + FIXED_H / 2, MENU_UI, r->value, 30, 1, focused ? TC(MENU_WHITE) : TC(MENU_ACCENT),
                     x1 - x0 - 120);
            m2_hit(HT_FIXED + it - IT_FIXED, x0 + 16, y0, x1 - 16, y0 + FIXED_H);
            mt_node("fixed_course", MT_BUTTON, NULL, HT_FIXED + it - IT_FIXED, MT_IF(focused, MT_FOCUSED), r->value);
        } else if (it == IT_ACTION) {   /* CREATE / SAVE RULES: the one primary (the focus on it: a white plate under) */
            const char *w = E.face == MO_EDITOR_EDIT ? "SAVE RULES" : "CREATE";
            const float sw = m2_tw(MENU_DISPLAY, w, 40) + 96, sy = y0 + ACTION_H / 2, sx = x1 - 36 - sw;
            const int dim = (B.v && B.v->awaiting) || (B.v && !B.v->editor_name_valid) || ed_blocked();
            m2_group(x0, f, a);
            if (focused)
                m2_plate(sx - 6, sy, sw + 12, ACTION_H - 8 + 12, TC(MENU_WHITE));
            m2_plate(sx, sy, sw, ACTION_H - 8, dim ? with_a(TC(MENU_ACCENT), 0.6f) : TC(MENU_ACCENT));
            m2_tx(sx + sw / 2, sy, MENU_DISPLAY, w, 40, 2, TC(MENU_BLACK));
            m2_hit(HT_ACTION, sx - 10, sy - ACTION_H / 2, sx + sw + 10, sy + ACTION_H / 2);
            mt_node(E.face == MO_EDITOR_EDIT ? "save" : "create", MT_BUTTON, w, HT_ACTION,
                    MT_IF(focused, MT_FOCUSED) | MT_IF(dim, MT_DISABLED) | MT_IF(B.v && B.v->awaiting, MT_BUSY), NULL);
            /* what a joiner will read (the link's summary), beside it */
            if (B.v && B.v->editor_summary[0] && E.face == MO_EDITOR_CREATE)
                wrap_tx(x0 + 36, sy - 16, B.v->editor_summary, 24, sx - x0 - 60, 30, TC(MENU_DIM), 2);
        } else if (it == IT_CANCEL) {
            const float sw = m2_tw(MENU_UI, "Cancel", 30) + 64, sy = y0 + 30, sx = x1 - 36 - sw;
            m2_group(x0, f, a);
            if (focused)
                m2_rrect(sx - 4, sy - 28, sx + sw + 4, sy + 28, 8, TC(MENU_WHITE));
            m2_rrect(sx, sy - 24, sx + sw, sy + 24, 6, RAISED);
            m2_tx(sx + sw / 2, sy, MENU_UI, "Cancel", 30, 2, TC(MENU_WHITE));
            m2_hit(HT_CANCEL, sx - 6, sy - 28, sx + sw + 6, sy + 28);
            mt_node("cancel", MT_BUTTON, "Cancel", HT_CANCEL, MT_IF(focused, MT_FOCUSED), NULL);
        }
    }
    mui_clip_pop();
    m2_group(x0, f, a);   /* the scroll bar: only with more than the panel shows (menu_ui.h) */
    mui_bar_draw(&E.bar[p], x1 - 10, cy0, cy1, E.content[p], cy1 - cy0, top, 1, m2_rrect);
    mt_pop();
}
/* the left panel (the create face's and Edit rules'): the PRESET row (menu_presets.h), then the modes (the mode picker's
 * list, menu_modepick.h: BUILT-IN the server's official modes, YOURS the player's files) */
static void ed_draw_left(float f, float a)
{
    const float x0 = E.x0[0], x1 = E.x1[0];
    m2_group(x0, f, a);
    m2_rrect(x0, EY0, x1, EY1, 14, WELL);
    const int left = E.panel == 0 && !E.grid_on && !E.sheet.open;
    mt_push("panel0", MT_PANEL, NULL, 0, MT_IF(left, MT_FOCUSED));
    m2_tree_rect(x0, EY0, x1, EY1);
    const float head = mps_head_draw(s_ls, x0 + 20, EY0 + 20, x1 - 20, f, a, E.sheet.open ? 2 : 0);
    mmp_draw_list(&E.pk, x0 + 20, EY0 + 20 + head, x1 - 20, EY1 - 20, f, a, left, B.now);
    mt_pop();
}
/* the fixed course's cards in the rules' place: CHOOSE THE COURSE, the cards, Done */
static void ed_draw_grid(float f, float a)
{
    const float x0 = E.x0[1], x1 = E.x1[2];
    m2_group(x0, f, a);
    m2_rrect(x0, EY0, x1, EY1, 14, WELL);   /* (opaque, as every panel) */
    m2_tx(x0 + 36, EY0 + 44, MENU_DISPLAY, "CHOOSE THE COURSE", 34, 0, TC(MENU_WHITE));
    const float dw = m2_tw(MENU_UI, "Done", 30) + 64, dy = EY0 + 44, dx = x1 - 36 - dw;
    m2_rrect(dx, dy - 24, dx + dw, dy + 24, 6, RAISED);
    m2_tx(dx + dw / 2, dy, MENU_UI, "Done", 30, 2, TC(MENU_WHITE));
    m2_hit(HT_DONE, dx - 6, dy - 28, dx + dw + 6, dy + 28);
    mt_node("done", MT_BUTTON, "Done", HT_DONE, 0, NULL);
    const cpk_band b = {x0 + 20, EY0 + 90, x1 - 20, EY1 - 20, a, x0, f, a};
    cpk_grid_draw(&E.grid, &b, B.now);
}
static void ed_draw_controls(float a)
{
    float x = 56;
    for (int i = 0; i < HINTS; i++)
        B.ehint_btn[i] = 0;
    const int create = E.face == MO_EDITOR_CREATE;
    if (E.typing) {
        hint(&x, 0, MENU_BTN_OK, B.osk.open ? "Type" : "Keyboard", MENU_BTN_OK, HT_EHINT + 0, &B.ehint_btn[0], a);
        hint(&x, 0, MENU_BTN_BACK, B.osk.open ? "Close" : "Cancel", 0, HT_EHINT + 1, &B.ehint_btn[1], a);
        return;
    }
    if (E.grid_on) {
        hint(&x, 0, MENU_BTN_OK, "Choose", 0, HT_EHINT + 0, &B.ehint_btn[0], a);
        hint(&x, 0, MENU_BTN_BACK, "Done", MENU_BTN_BACK, HT_EHINT + 1, &B.ehint_btn[1], a);
        return;
    }
    const int it = ed_item();
    const char *aw = NULL;
    int changes = 0;
    uint32_t ab = 0;
    if (E.panel == 0)
        aw = ed_blocked() ? NULL : "Settings";
    else if (it == IT_ACTION)
        aw = create ? "Create" : "Save";
    else if (it == IT_CANCEL)
        aw = "Cancel";
    else if (it >= IT_FIXED && it < IT_FIXED + ROWS_MAX)
        aw = "Choose";
    else if (it >= 0 && it < E.n && E.r[it].kind == MO_ROW_TEXT)
        aw = "Keyboard";
    else if (it >= 0 && it < E.n && E.r[it].kind != MO_ROW_VALUE) {
        msr_look lk;
        look_of(&E.r[it], &lk);
        aw = msr_ok_word(&lk), changes = msr_changes(&lk);
    }
    if (aw)
        hint(&x, 0, MENU_BTN_OK, aw, ab, HT_EHINT + 0, &B.ehint_btn[0], a);
    hint(&x, 0, MENU_BTN_BACK, E.panel != 0 ? "Modes" : create ? "Back" : "Cancel", MENU_BTN_BACK, HT_EHINT + 1,
         &B.ehint_btn[1], a);
    if (s_ls)
        hint(&x, 0, MENU_BTN_Y, "Presets", MENU_BTN_Y, HT_EHINT + 5, &B.ehint_btn[5], a);
    float xr = s_W - 52;
    hint(&xr, 1, MENU_BTN_START, create ? "Create" : "Save", MENU_BTN_START, HT_EHINT + 2, &B.ehint_btn[2], a);
    if (changes)
        hint(&xr, 1, MENU_BTN_LEFT | MENU_BTN_RIGHT, "Change", 0, HT_EHINT + 3, &B.ehint_btn[3], a);
    hint(&xr, 1, MENU_BTN_L | MENU_BTN_R, "Panel", 0, HT_EHINT + 4, &B.ehint_btn[4], a);
}
static void ed_draw(float appear, int word_at_rest)
{
    ed_places();
    const float a = clamp01(appear * 1.5f), f = opt_reduced() ? 1 : ease(appear);
    m2_group(0, 1, word_at_rest && appear >= 0.999f ? 1 : 0);
    m2_tx(GUI_ANCHOR_X, GUI_ANCHOR_Y, MENU_DISPLAY, E.face == MO_EDITOR_EDIT ? "EDIT RULES" : "NEW LOBBY", GUI_ANCHOR_SIZE, 0,
          TC(MENU_WHITE));
    ed_draw_left(f, a);
    if (E.sheet.open) {   /* the PRESETS sheet over the two rules panels (menu_presets.h) */
        mps_draw(&E.sheet, s_ls, E.x0[1], EY0, E.x1[2], EY1, f, a);
        mps_draw_controls(&E.sheet, s_ls, a);
        m2_group(0, 1, 1);
        return;
    }
    if (E.grid_on)
        ed_draw_grid(f, a);
    else {
        ed_draw_panel(1, f, a);
        ed_draw_panel(2, f, a);
    }
    /* the notice (a refusal: "Lobby name not taken", the lobby's own on Edit rules) under the first rules panel's foot */
    const char *notice = !B.v ? "" : E.face == MO_EDITOR_EDIT ? B.v->lobby_notice : B.v->custom_notice;
    if (B.v && B.v->editor_mode_note[0]) {   /* the mode's note is on its row: never twice (the notice that says its
                                              * words, or their head: "Mode not taken"); with no row, it is the notice */
        const char *mn = B.v->editor_mode_note;
        if (E.pk.note_at < 0)
            notice = mn;
        else if (notice[0] && !strncmp(mn, notice, strlen(notice)))
            notice = "";
    }
    if (notice[0]) {
        m2_group(0, 1, a);
        text_fit(E.x0[1] + 20, EY1 + 24, MENU_UI, notice, 26, 0, WARN, E.x1[2] - E.x0[1]);
    }
    mt_push("hints", MT_LIST, NULL, 0, 0);
    ed_draw_controls(a);
    mt_pop();
    m2_group(0, 1, 1);
    if (E.typing && B.osk.open) {   /* the pads' keyboard over the rules, its foot at the panels' */
        const float x0 = E.x0[1], w = E.x1[1] - x0 - 48, h = mui_osk_height(&B.osk, &E.field, w);
        mui_rrect(x0 + 12, EY1 - h - 20, E.x1[1] - 12, EY1 + 4, 10, with_a(WELL, 0.97f));
        mui_osk_draw(&B.osk, &E.field, x0 + 24, EY1 - h - 8, w, B.now);
    }
}

/* ==== the browser ==== */
static int n_lobbies(void) { return in_quick_play() ? 0 : B.n; }
static int item_rows(void) { return 1; }   /* the first lobby's item (0 is CREATE) */
static float top_now(void) { return glide(B.top_from, B.top_to, B.t_scroll, T_QUICK); }
static void scroll_to(float top)
{
    const float most = (float)(n_lobbies() - ROWS_SHOWN) * ROW_H;
    top = top > most ? most : top;
    top = top < 0 ? 0 : top;
    if (top == B.top_to)
        return;
    B.top_from = top_now(), B.top_to = top, B.t_scroll = B.now;
}
/* the list's scroll bar's asks (menu_ui.h mui_bar, in 1080ths): a drag there at once, a page as the list's glide, the
 * wheel's turns a row a notch (as the wheel's) */
static void bar_take(void)
{
    float at, turns;
    const int a = mui_bar_take(&B.bar, &at, &turns);
    const float most = fmaxf(0, (float)(n_lobbies() - ROWS_SHOWN) * ROW_H);
    if (a & MUI_BAR_DRAG)
        B.top_from = B.top_to = at < 0 ? 0 : at > most ? most : at, B.t_scroll = B.now;
    else if (a & MUI_BAR_PAGE)
        scroll_to(at);
    if (a & MUI_BAR_WHEEL)
        scroll_to(B.top_to - turns * ROW_H);
}
static void focus_set(int item, int glide_it)
{
    const int most = n_lobbies();
    item = item < 0 ? 0 : item > most ? most : item;
    if (item >= item_rows())
        snprintf(B.focus_id, sizeof B.focus_id, "%s", B.row[item - 1].id);
    else
        B.focus_id[0] = 0;
    const float y = item >= item_rows() ? (float)(item - 1) * ROW_H : 0;
    B.focus_from = glide_it ? glide(B.focus_from, B.focus_to, B.t_focus, T_QUICK) : y;
    B.focus_to = y, B.t_focus = B.now;
    B.focus = item;
    if (item >= item_rows()) {
        if (y < B.top_to)
            scroll_to(y);
        else if (y + ROW_H > B.top_to + ROWS_SHOWN * ROW_H)
            scroll_to(y + ROW_H - ROWS_SHOWN * ROW_H);
    }
}
static void list_read(void)
{
    const int had = B.n;
    char old[LIST_MAX][48];
    for (int i = 0; i < had; i++)
        memcpy(old[i], B.row[i].id, sizeof old[i]);
    B.n = 0;
    const int n = B.v && menu_online_custom_lobby ? (B.v->ncustom < LIST_MAX ? B.v->ncustom : LIST_MAX) : 0;
    for (int i = 0; i < n; i++)
        if (menu_online_custom_lobby(i, &B.row[B.n]))
            B.n++;
    int same = had == B.n;
    for (int i = 0; same && i < had; i++)
        same = !strcmp(old[i], B.row[i].id);
    if (same)
        return;
    {   /* (the tests' log line: the list, each time it changes) */
        char t[1536];
        size_t q = 0;
        for (int i = 0; i < B.n && q < sizeof t - 200; i++)
            q += (size_t)snprintf(t + q, sizeof t - q, "%s%s\"%s\" %s %s %s%s%s", i ? " | " : "", B.row[i].locked ? "(locked) " : "",
                                  B.row[i].name, B.row[i].host, B.row[i].count, B.row[i].stage, B.row[i].rules[0] ? "; " : "",
                                  B.row[i].rules);
        fprintf(stderr, "menu custom: browser: %d listed%s%s\n", B.n, B.n ? ": " : "", B.n ? t : "");
    }
    if (B.focus >= item_rows() && B.focus_id[0]) {   /* the lobby focused, found again; gone: the row in its place */
        for (int i = 0; i < B.n; i++)
            if (!strcmp(B.row[i].id, B.focus_id)) {
                focus_set(i + 1, 1);
                return;
            }
        focus_set(B.focus <= B.n ? B.focus : B.n, 1);
        return;
    }
    if (had == 0 && B.n > 0 && B.focus == 0 && !B.asking)
        focus_set(1, 0);   /* (the first lobby listed: on its row) */
    scroll_to(B.top_to);
}

void mcl_frame(double now, int shown)
{
    B.now = now;
    ready();
    B.v = mo_view();
    B.have = B.v != NULL;
    if (B.v && B.v->in_lobby)
        B.was_custom = B.v->custom != 0;
    if (shown != B.browse_sent && B.have) {
        B.browse_sent = shown;
        fprintf(stderr, "menu custom: the page %s\n", shown ? "shows: the list asked for" : "goes: no more list");
        mo_act(MO_ACT_BROWSE, shown ? "1" : "0");
    }
    B.shown = shown;
    if (!shown)
        return;
    list_read();
    if (B.v && !B.v->awaiting && B.v->custom_notice[0] && !(B.v->in_lobby && B.v->custom))
        B.asked = 0, E.asked = 0;   /* (refused: no lobby comes) */
}
int mcl_lobby_custom(void) { return B.was_custom; }

static void ask_end(void)
{
    if (B.pw_typing) {
        B.pw_typing = 0;
        mui_osk_close(&B.osk);
    }
    if (mui_focused() == &B.pw)
        mui_focus(NULL);
    B.asking = 0;
}
void mcl_enter(double now)
{
    B.now = now;
    ready();
    B.v = mo_view();
    ask_end();
    B.click = 0;
    B.top_from = B.top_to = 0, B.t_scroll = now;
    list_read();
    focus_set(n_lobbies() > 0 ? 1 : 0, 0);
    fprintf(stderr, "menu custom: the browser%s\n", in_quick_play() ? " (in Quick Play: nothing listed)" : "");
}
void mcl_tune(void)
{
    menu_tune_float("custom.panel", s_panel, 2, 0, 0, "Custom lobbies' panel: width at most (1080ths), the share of the picture's width it ends before");
    menu_tune_float("custom.rules", s_epanel, 2, 0, 0, "Custom lobbies' rules panels: a panel's width at most, the gap between (1080ths)");
}

/* ---- joining ---- */
static int busy(void) { return B.v && B.v->awaiting; }
static void join(int i, const char *password)
{
    if (i < 0 || i >= B.n || busy() || !B.v || B.v->server < 2)
        return;
    char arg[48 + 4 + MUI_FIELD_BYTES];
    if (password)
        snprintf(arg, sizeof arg, "%s %s", B.row[i].id, password);
    else
        snprintf(arg, sizeof arg, "%s", B.row[i].id);
    fprintf(stderr, "menu custom: join \"%s\" (%s)%s\n", B.row[i].name, B.row[i].id, password ? " with its password" : "");
    B.asked = 1;
    act(MO_ACT_CUSTOM_JOIN, arg);
}
static void open_row(int i)
{
    if (i < 0 || i >= B.n || busy())
        return;
    if (!B.row[i].locked) {
        ask_end();
        join(i, NULL);
        return;
    }
    B.asking = 1, B.ask_focus = 0;   /* (AskingFor: the password first, the keyboard's at once) */
    snprintf(B.ask_id, sizeof B.ask_id, "%s", B.row[i].id);
    snprintf(B.ask_name, sizeof B.ask_name, "%s", B.row[i].name);
    mui_field_set(&B.pw, "");
    mui_focus(&B.pw);
    B.pw_typing = 1;
    fprintf(stderr, "menu custom: \"%s\" is locked: its password asked\n", B.row[i].name);
}
static void join_locked(void)
{
    for (int i = 0; i < B.n; i++)
        if (!strcmp(B.row[i].id, B.ask_id)) {
            char t[MUI_FIELD_BYTES];
            snprintf(t, sizeof t, "%s", mui_field_text(&B.pw));
            ask_end();
            join(i, t);
            return;
        }
    ask_end();
}
static void create_face(void)
{
    if (busy() || !B.v || B.v->server < 2 || B.v->custom_status[0])
        return;
    ask_end();
    act(MO_ACT_EDITOR_NEW, 0);
    ed_read();
    if (E.face == MO_EDITOR_CREATE)
        ed_log_rows("opened");
}

static void click(int it, uint32_t btn);
int mcl_update(double now, uint32_t pr, uint32_t held, uint32_t repeat)
{
    B.now = now;
    ready();
    B.v = mo_view();
    if (B.v && B.v->in_lobby && B.v->custom) {   /* the lobby taken (made, or joined): its page */
        fprintf(stderr, "menu custom: in the lobby \"%s\": the lobby's page\n", B.v->custom_name);
        ask_end();
        B.asked = 0, E.asked = 0;
        return MCL_LOBBY;
    }
    if (B.v && B.v->editor == MO_EDITOR_CREATE) {   /* the create face */
        ed_update(now, pr, held, repeat);
        return MCL_STAY;
    }
    if (E.face != MO_EDITOR_NONE)
        ed_read();
    if (B.pw_typing) {
        const float px = mui_from_efb_x(B.px), py = mui_from_efb_y(B.py);
        const int pressed = B.pvalid && B.pheld && !B.pwas;
        int over = 0;
        if (B.pvalid) {
            over = mui_osk_pointer(&B.osk, &B.pw, px, py, pressed, now);
            over |= mui_field_pointer(&B.pw, px, py, pressed, B.pheld, now);
        }
        B.pwas = B.pheld;
        if (B.osk.open)
            mui_osk_input(&B.osk, &B.pw, held, pr, now);
        else if (pr & MENU_BTN_OK)
            mui_osk_open(&B.osk, now);
        else if (pr & MENU_BTN_BACK)
            B.pw.event = MUI_CANCEL;
        const int e = mui_field_take(&B.pw);
        if (e == MUI_SENT)
            join_locked();
        else if (e == MUI_CANCEL)
            ask_end();
        else if (B.click == HT_PW_JOIN)
            join_locked();
        else if (B.click == HT_PW_CANCEL)
            ask_end();
        else if (B.click && !over && B.click != HT_PW_FIELD) {
            B.pw_typing = 0;   /* a click off the field and the keyboard: the keyboard put away, the strip kept */
            mui_osk_close(&B.osk);
            if (mui_focused() == &B.pw)
                mui_focus(NULL);
        }
        B.click = 0;
        return MCL_STAY;
    }
    B.pwas = B.pheld;
    if (B.click) {
        const int it = B.click;
        const uint32_t b = B.click_btn;
        B.click = 0;
        if (it == -1)
            return MCL_LEAVE;
        click(it, b);
        return MCL_STAY;
    }
    if (B.wheel != 0) {
        scroll_to(B.top_to - B.wheel * ROW_H);
        B.wheel = 0;
    }
    const uint32_t step = pr | (repeat & (MENU_BTN_UP | MENU_BTN_DOWN));
    if (B.asking) {   /* the password's strip, the keyboard put away: the field, JOIN, CANCEL */
        if (pr & MENU_BTN_BACK)
            ask_end();
        else if (step & (MENU_BTN_LEFT | MENU_BTN_UP))
            B.ask_focus = B.ask_focus > 0 ? B.ask_focus - 1 : 0;
        else if (step & (MENU_BTN_RIGHT | MENU_BTN_DOWN))
            B.ask_focus = B.ask_focus < 2 ? B.ask_focus + 1 : 2;
        else if (pr & MENU_BTN_OK) {
            if (B.ask_focus == 0) {
                B.pw_typing = 1;
                mui_focus(&B.pw);
                mui_osk_open(&B.osk, now);
            } else if (B.ask_focus == 1)
                join_locked();
            else
                ask_end();
        } else if (pr & MENU_BTN_START)
            join_locked();
        return MCL_STAY;
    }
    if (pr & MENU_BTN_BACK)
        return MCL_LEAVE;
    if (step & MENU_BTN_UP)
        focus_set(B.focus - 1, 1);
    else if (step & MENU_BTN_DOWN)
        focus_set(B.focus + 1, 1);
    else if (pr & MENU_BTN_OK) {
        if (in_quick_play()) {
            fprintf(stderr, "menu custom: Leave Quick Play\n");
            act(MO_ACT_LEAVE, 0);
        } else if (B.focus == 0)
            create_face();
        else
            open_row(B.focus - 1);
    }
    return MCL_STAY;
}
int mcl_leave_asked(void)
{
    if (B.click != -1)
        return 0;
    B.click = 0;
    return 1;
}

/* ---- the pointer (the browser, the create face and Edit rules alike) ---- */
static void click(int it, uint32_t btn)
{
    if (btn & (MENU_BTN_LEFT | MENU_BTN_RIGHT)) {   /* the wheel: the list scrolls (up: RIGHT) */
        scroll_to(B.top_to + ((btn & MENU_BTN_RIGHT) ? -ROW_H : ROW_H));
        return;
    }
    if (it >= HT_ROW && it < HT_ROW + LIST_MAX && it - HT_ROW < n_lobbies()) {
        focus_set(it - HT_ROW + 1, 1);
        open_row(it - HT_ROW);
    } else if (it == HT_CREATE) {
        focus_set(0, 1);
        create_face();
    } else if (it == HT_LEAVE_QP && in_quick_play())
        act(MO_ACT_LEAVE, 0);
    else if (it == HT_PW_FIELD && B.asking) {
        B.ask_focus = 0, B.pw_typing = 1;
        mui_focus(&B.pw);
    } else if (it == HT_PW_JOIN && B.asking)
        join_locked();
    else if (it == HT_PW_CANCEL && B.asking)
        ask_end();
    else if (it >= HT_HINT && it < HT_HINT + HINTS) {
        const uint32_t b = B.hint_btn[it - HT_HINT];
        if (b == MENU_BTN_BACK) {
            if (B.asking)
                ask_end();
            else
                B.click = -1;   /* (mcl_leave_asked) */
        } else if (b == MENU_BTN_OK)
            mcl_update(B.now, MENU_BTN_OK, 0, 0);
    }
}
int mcl_pointer_at(float x, float y, int *look)
{
    *look = 0;
    if (E.drag)
        return *look = MENU_LOOK_SLIDING, HT_ED + (E.drag - 1) * MSR_HITS + MSR_HIT_RAIL;
    const int id = menu_gx_hit(x, y, NULL, NULL);
    if (E.face != MO_EDITOR_NONE && E.sheet.open) {   /* (the sheet's alone while it shows) */
        *look = mps_owns(id) && id != MPS_HIT_PANEL;
        return mps_owns(id) ? id : -1;
    }
    if (E.face != MO_EDITOR_NONE && ((id == MPS_HIT_ROW && s_ls) || mmp_hit(&E.pk, id) >= 0))
        return *look = 1, id;
    if (id < HT_ROW || id >= HT_END)
        return -1;
    if (id == HT_PANEL || (id >= HT_EPANEL && id < HT_EPANEL + 3))
        return id;   /* (the plain pointer: the wheel only) */
    if (id >= HT_ED && id < HT_ED + ROWS_MAX * MSR_HITS) {
        const int part = (id - HT_ED) % MSR_HITS;
        *look = part == MSR_HIT_RAIL || part == MSR_HIT_LO || part == MSR_HIT_HI ? MENU_LOOK_SLIDE : 1;
        return id;
    }
    *look = 1;
    return id;
}
int mcl_hover(int it, int apply)
{
    if (E.face != MO_EDITOR_NONE) {
        if (E.grid_on)
            return cpk_grid_owns(&E.grid, it) && cpk_grid_hover(&E.grid, it, apply, B.now);
        if (E.sheet.open)
            return mps_hover(&E.sheet, it, apply);
        if (E.typing || E.drag)
            return 0;
        if (it == MPS_HIT_ROW)   /* the PRESET row: the pointer's look, a click opens its sheet (the focus stays) */
            return s_ls != NULL;
        if (mmp_hit(&E.pk, it) >= 0)
            return 1;
        int row = -1;
        if (it >= HT_ED && it < HT_ED + ROWS_MAX * MSR_HITS)
            row = (it - HT_ED) / MSR_HITS;
        else if (it >= HT_FIXED && it < HT_FIXED + ROWS_MAX)
            row = IT_FIXED + it - HT_FIXED;
        else if (it == HT_ACTION)
            row = IT_ACTION;
        else if (it == HT_CANCEL)
            row = IT_CANCEL;
        if (row < 0)
            return 0;
        for (int p = 1; p < 3; p++)
            for (int k = 0; k < E.nitem[p]; k++)
                if (E.it[p][k] == row) {
                    if (apply && (E.panel != p || E.focus[p] != k))
                        ed_focus(p, k);
                    return 1;
                }
        return 0;
    }
    if (B.asking) {   /* the password's question: the field, JOIN and CANCEL take its focus, as Up and Down give it */
        const int f = it == HT_PW_FIELD ? 0 : it == HT_PW_JOIN ? 1 : it == HT_PW_CANCEL ? 2 : -1;
        if (apply && f >= 0 && !B.pw_typing)
            B.ask_focus = f;
        return f >= 0;
    }
    int item = -1;
    if (it >= HT_ROW && it < HT_ROW + LIST_MAX && it - HT_ROW < n_lobbies())
        item = it - HT_ROW + 1;
    else if (it == HT_CREATE || it == HT_LEAVE_QP)
        item = 0;
    if (item < 0 || B.asking)
        return 0;
    if (apply && item != B.focus)
        focus_set(item, 1);
    return 1;
}
void mcl_click(int item, uint32_t button)
{
    if ((item >= HT_ROW && item < HT_END) || item == MPS_HIT_ROW || mps_owns(item) || mmp_hit(&E.pk, item) >= 0)
        B.click = item, B.click_btn = button;
}
void mcl_pointer(float x, float y, int valid, int held, float wheel)
{
    (void)y;
    B.px = x, B.py = y, B.pvalid = valid;
    B.pheld = held & 1;
    B.wheel += wheel;
    if (!E.drag)
        return;
    if (!B.pheld) {
        E.drag = 0;
        return;
    }
    const int k = E.drag - 1;
    if (k >= E.n || !valid)
        return;
    msr_look lk;
    look_of(&E.r[k], &lk);
    msr_act a;
    if (msr_drag(&lk, &E.drawn[k], &E.end, x, &a))
        ed_row_act(k, &a);
}

/* ---- the browser's drawing ---- */
static void draw_row(int i, float y, float a, int focused)
{
    const mo_custom_lobby *l = &B.row[i];
    const float x0 = PX0 + 40, x1 = s_px1 - 40;
    const float stage_x = x1 - 140, count_x = stage_x - 24, host_x = count_x - 110 - 200;
    const float y1 = l->rules[0] ? y + ROW_H * 0.36f : y + ROW_H * 0.5f;
    m2_group(0, 1, a);
    float nx = x0;
    if (l->locked) {
        draw_lock(x0, y1, 26, focused ? TC(MENU_WHITE) : TC(MENU_DIM));
        nx += 34;
    }
    text_fit(nx, y1, MENU_UI, l->name, 34, 0, TC(MENU_WHITE), host_x - 20 - nx);
    text_fit(host_x, y1, MENU_UI, l->host, 30, 0, TC(MENU_DIM), count_x - 110 - host_x);
    m2_tx(count_x, y1, MENU_UI, l->count, 30, 1, TC(MENU_WHITE));
    lw_record now;                                     /* (its stage: the record's term, as every lobby screen's) */
    lw_custom(l, &now);
    text_fit(stage_x, y1, MENU_UI, now.now.word, 30, 0, now.now.term == LW_RACING ? TC(MENU_ACCENT) : TC(MENU_WHITE), x1 - stage_x);
    if (l->rules[0])
        text_fit(x0, y + ROW_H * 0.72f, MENU_UI, l->rules, 26, 0, TC(MENU_DIM), x1 - x0);
    m2_hit(HT_ROW + i, PX0 + 16, y, s_px1 - 30, y + ROW_H);
    /* the driver's tree: the row by the lobby's id; its name the label, its players the value */
    mt_node(mt_kid("", l->id), MT_ROW, l->name, HT_ROW + i, MT_IF(focused, MT_FOCUSED) | MT_IF(l->locked, MT_CHECKED), l->count);
}
/* no lobby to show: a dot (breathing while the list is asked for) and the words */
static void draw_none(const char *words, float a)
{
    const float y = LIST_Y0 + ROW_H / 2;
    float k = 1;
    if (B.v && B.v->browsing && !opt_reduced()) {   /* SineEaseInOut over 1.8 s: 0.25 -> 1 -> 0.25 */
        const double ph = fmod(B.now, 1.8) / 1.8;
        const float u = (float)(ph < 0.5 ? ph * 2 : 2 - ph * 2);
        k = 0.25f + 0.75f * (float)(0.5 - 0.5 * cos(3.14159265 * u));
    }
    m2_group(0, 1, a);
    m2_disc(PX0 + 44, y, 5, with_a(B.v && B.v->browsing ? TC(MENU_ACCENT) : TC(MENU_OFF), k * a));
    m2_tx(PX0 + 64, y, MENU_UI, words, 30, 0, TC(MENU_DIM));
    mt_node("none", MT_TEXT, words, 0, MT_IF(B.v && B.v->browsing, MT_BUSY), NULL);
    m2_tree_rect(PX0 + 32, y - ROW_H / 2, s_px1 - 40, y + ROW_H / 2);
}
static void draw_controls(float a)
{
    float x = 56;
    for (int i = 0; i < HINTS; i++)
        B.hint_btn[i] = 0;
    if (B.pw_typing) {
        hint(&x, 0, MENU_BTN_OK, B.osk.open ? "Type" : "Keyboard", MENU_BTN_OK, HT_HINT + 0, &B.hint_btn[0], a);
        if (B.osk.open)
            hint(&x, 0, MENU_BTN_START, "Join", 0, HT_HINT + 1, &B.hint_btn[1], a);
        hint(&x, 0, MENU_BTN_BACK, B.osk.open ? "Close" : "Cancel", MENU_BTN_BACK, HT_HINT + 2, &B.hint_btn[2], a);
        return;
    }
    if (B.asking) {
        hint(&x, 0, MENU_BTN_OK, B.ask_focus == 0 ? "Keyboard" : B.ask_focus == 1 ? "Join" : "Cancel", MENU_BTN_OK,
             HT_HINT + 0, &B.hint_btn[0], a);
        hint(&x, 0, MENU_BTN_BACK, "Cancel", MENU_BTN_BACK, HT_HINT + 2, &B.hint_btn[2], a);
        return;
    }
    const char *aw = in_quick_play() ? "Leave Quick Play" : B.focus == 0 ? "Create" : "Join";
    if (in_quick_play() || B.focus > 0 || (B.v && B.v->server >= 2 && !B.v->custom_status[0]))
        hint(&x, 0, MENU_BTN_OK, aw, MENU_BTN_OK, HT_HINT + 0, &B.hint_btn[0], a);
    hint(&x, 0, MENU_BTN_BACK, "Back", MENU_BTN_BACK, HT_HINT + 3, &B.hint_btn[3], a);
}
/* the locked lobby's password: a panel under the list (the launcher's strip): the lock and its name, the field, JOIN and
 * CANCEL */
static void draw_ask(float a)
{
    const float x0 = PX0 + 40, x1 = s_px1 - 40, cx1 = x1, cx0 = cx1 - BTN_W, jx1 = cx0 - 12, jx0 = jx1 - BTN_W, fx1 = jx0 - 16;
    m2_group(0, 1, a);
    m2_rrect(PX0, AY0, s_px1, AY1, 14, with_a(WELL, 0.94f));
    draw_lock(x0, AHEAD_Y, 26, TC(MENU_WHITE));
    text_fit(x0 + 36, AHEAD_Y, MENU_UI, B.ask_name, 30, 0, TC(MENU_WHITE), x1 - x0 - 36);
    if (B.ask_focus == 0 && !B.pw_typing)
        m2_rrect(x0 - 24, FIELD_Y0 - 6, fx1 + 8, FIELD_Y1 + 6, 6, with_a(RAISED, a));
    mui_field_draw(&B.pw, x0, FIELD_Y0, fx1, FIELD_Y1, 30, B.pw_typing, B.now);
    m2_hit(HT_PW_FIELD, x0, FIELD_Y0, fx1, FIELD_Y1);
    mt_push("password", MT_DIALOG, B.ask_name, 0, MT_OPEN);
    m2_tree_rect(PX0, AY0, s_px1, AY1);
    mt_node("field", MT_FIELD, B.pw.placeholder, HT_PW_FIELD, MT_IF(B.ask_focus == 0, MT_FOCUSED) | MT_IF(B.pw_typing, MT_EDITING), NULL);
    const float jy = (FIELD_Y0 + FIELD_Y1) / 2;
    const int jf = B.ask_focus == 1 && !B.pw_typing, cf = B.ask_focus == 2 && !B.pw_typing;
    if (jf)
        m2_plate(jx0, jy, BTN_W, FIELD_Y1 - FIELD_Y0, with_a(TC(MENU_ACCENT), a));
    else
        m2_rrect(jx0, FIELD_Y0, jx1, FIELD_Y1, 8, with_a(RAISED, a));
    m2_tx(jx0 + BTN_W / 2, jy, MENU_DISPLAY, "JOIN", 32, 2, jf ? TC(MENU_BLACK) : TC(MENU_WHITE));
    m2_hit(HT_PW_JOIN, jx0, FIELD_Y0, jx1, FIELD_Y1);
    mt_node("join", MT_BUTTON, "JOIN", HT_PW_JOIN, MT_IF(B.ask_focus == 1, MT_FOCUSED), NULL);
    if (cf)
        m2_rrect(cx0 - 4, FIELD_Y0 - 4, cx1 + 4, FIELD_Y1 + 4, 10, TC(MENU_WHITE));
    m2_rrect(cx0, FIELD_Y0, cx1, FIELD_Y1, 8, with_a(RAISED, a));
    m2_tx(cx0 + BTN_W / 2, jy, MENU_UI, "Cancel", 30, 2, TC(MENU_WHITE));
    m2_hit(HT_PW_CANCEL, cx0, FIELD_Y0, cx1, FIELD_Y1);
    mt_node("cancel", MT_BUTTON, "Cancel", HT_PW_CANCEL, MT_IF(B.ask_focus == 2, MT_FOCUSED), NULL);
    mt_pop();
}
void mcl_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width)
{
    B.now = now;
    if (appear <= 0.002f)
        return;
    ready();
    s_W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    if (E.face == MO_EDITOR_CREATE) {
        ed_draw(appear, word_at_rest);
        return;
    }
    {   /* the panel's right edge: its width, a share of the picture's width at most, 760 at least */
        float r = PX0 + s_panel[0];
        if (r > s_panel[1] * s_W)
            r = s_panel[1] * s_W;
        s_px1 = r < PX0 + 760 ? PX0 + 760 : r;
    }
    const float a = clamp01(appear * 1.5f);
    m2_group(0, 1, word_at_rest && appear >= 0.999f ? 1 : 0);
    m2_tx(GUI_ANCHOR_X, GUI_ANCHOR_Y, MENU_DISPLAY, "CUSTOM LOBBIES", GUI_ANCHOR_SIZE, 0, TC(MENU_WHITE));
    if (word_at_rest && appear >= 0.999f)
        mt_node("heading", MT_TEXT, "CUSTOM LOBBIES", 0, 0, NULL);
    const float f = opt_reduced() ? 1 : ease(appear);
    const int qp = in_quick_play();
    m2_group(PX0, f, a);
    if (!qp) {   /* CREATE: the page's one primary, beside the table's head (a white plate under it with the focus) */
        const float sw = m2_tw(MENU_DISPLAY, "CREATE", 36) + 80, sy = PY0 - 40, sx = s_px1 - sw;
        const int on = B.focus == 0 && !B.asking, dim = busy() || !B.v || B.v->server < 2 || B.v->custom_status[0];
        if (on)
            m2_plate(sx - 6, sy, sw + 12, 64 + 12, TC(MENU_WHITE));
        m2_plate(sx, sy, sw, 64, dim ? with_a(TC(MENU_ACCENT), 0.5f) : TC(MENU_ACCENT));
        m2_tx(sx + sw / 2, sy, MENU_DISPLAY, "CREATE", 36, 2, TC(MENU_BLACK));
        m2_hit(HT_CREATE, sx - 10, sy - 36, sx + sw + 10, sy + 36);
        mt_node("create", MT_BUTTON, "CREATE", HT_CREATE, MT_IF(on, MT_FOCUSED) | MT_IF(dim, MT_DISABLED), NULL);
    }
    m2_rrect(PX0, PY0, s_px1, PY1, 14, with_a(WELL, 0.94f));
    m2_hit(HT_PANEL, PX0, PY0, s_px1, PY1);
    mt_push("lobbies", MT_LIST, NULL, HT_PANEL, 0);
    {   /* the table's heads (the launcher's), over their columns */
        const float x0 = PX0 + 40, x1 = s_px1 - 40, stage_x = x1 - 140, count_x = stage_x - 24, host_x = count_x - 110 - 200;
        m2_tx(x0, HEAD_Y, MENU_DISPLAY, "LOBBY", 26, 0, TC(MENU_FAINT));
        if (!qp) {
            m2_tx(host_x, HEAD_Y, MENU_DISPLAY, "HOST", 26, 0, TC(MENU_FAINT));
            m2_tx(count_x, HEAD_Y, MENU_DISPLAY, "PLAYERS", 26, 1, TC(MENU_FAINT));
            m2_tx(stage_x, HEAD_Y, MENU_DISPLAY, "NOW", 26, 0, TC(MENU_FAINT));
        }
    }
    bar_take();
    const float top = top_now();
    const int n = n_lobbies();
    if (qp) {   /* In Quick Play: nothing to list until it is left (the launcher's row and its button) */
        const float y = LIST_Y0 + ROW_H / 2, bw = m2_tw(MENU_UI, "Leave Quick Play", 30) + 64, bx = s_px1 - 40 - bw;
        m2_group(0, 1, a);
        m2_tx(PX0 + 40, y, MENU_UI, "In Quick Play", 34, 0, TC(MENU_WHITE));
        m2_rrect(bx - 4, y - 28, bx + bw + 4, y + 28, 10, TC(MENU_WHITE));
        m2_rrect(bx, y - 24, bx + bw, y + 24, 8, RAISED);
        m2_tx(bx + bw / 2, y, MENU_UI, "Leave Quick Play", 30, 2, TC(MENU_WHITE));
        m2_hit(HT_LEAVE_QP, bx - 6, y - 28, bx + bw + 6, y + 28);
        mt_node("leave_quick_play", MT_BUTTON, "Leave Quick Play", HT_LEAVE_QP, MT_FOCUSED, NULL);
    } else if (n > 0) {
        if (B.focus >= 1 && !B.asking) {   /* the slab under the focused row, gliding */
            const float fy = LIST_Y0 + glide(B.focus_from, B.focus_to, B.t_focus, T_QUICK) - top;
            float y0 = fy + 4, y1 = fy + ROW_H - 4;
            y0 = y0 < LIST_Y0 ? LIST_Y0 : y0, y1 = y1 > LIST_Y1 ? LIST_Y1 : y1;
            if (y1 > y0) {
                m2_group(PX0, f, a);
                m2_rrect(PX0 + 16, y0, s_px1 - 30, y1, 6, with_a(RAISED, a));
                m2_plate(PX0 + 16, (y0 + y1) / 2, 10, 36, with_a(TC(MENU_ACCENT), a));
            }
        }
        for (int i = 0; i < n; i++) {
            const float y = LIST_Y0 + (float)i * ROW_H - top;
            if (y + ROW_H < LIST_Y0 - 1 || y > LIST_Y1 + 1)
                continue;
            const float edge = y < LIST_Y0 ? 1 - (LIST_Y0 - y) / ROW_H : y + ROW_H > LIST_Y1 ? 1 - (y + ROW_H - LIST_Y1) / ROW_H : 1;
            draw_row(i, y, a * clamp01(edge) * (busy() ? 0.5f : 1), B.focus == i + 1 && !B.asking);
        }
    } else if (!B.v || !B.v->server)
        draw_none("No server", a);
    else if (B.v->custom_status[0])
        draw_none(B.v->custom_status, a);
    else if (B.v->custom_empty)
        draw_none("No lobbies yet", a);
    else
        draw_none("Looking for lobbies", a);   /* (asked: MO_ACT_BROWSE; the list not here yet: the panel was empty) */
    m2_group(PX0, f, a);
    /* the scroll bar: only with more than the panel shows (menu_ui.h) */
    mui_bar_draw(&B.bar, s_px1 - 14, LIST_Y0, LIST_Y1, (float)n * ROW_H, LIST_Y1 - LIST_Y0, top, 1, m2_rrect);
    if (MT_ON) {   /* (the list's count and its first row drawn: a row's first above the list's top is still drawn) */
        int first = 0;
        while (first < n && LIST_Y0 + (float)(first + 1) * ROW_H - top < LIST_Y0 - 1)
            first++;
        mt_list_(n, first);
    }
    mt_pop();
    if (B.asking)
        draw_ask(a * f);
    if (B.v && B.v->custom_notice[0]) {   /* the one line: a refusal, or why the last lobby was left */
        m2_group(0, 1, a);
        text_fit(PX0 + 40, (B.asking ? AY1 : PY1) + 30, MENU_UI, B.v->custom_notice, 26, 0, WARN, s_px1 - PX0 - 80);
    }
    mt_push("hints", MT_LIST, NULL, 0, 0);
    draw_controls(a);
    mt_pop();
    m2_group(0, 1, 1);
    if (B.pw_typing && B.osk.open) {   /* the pads' keyboard over the list, its foot at the list's */
        const float w = s_px1 - PX0 - 48, h = mui_osk_height(&B.osk, &B.pw, w);
        mui_rrect(PX0 + 12, PY1 - h - 20, s_px1 - 12, PY1 + 4, 10, with_a(WELL, 0.97f));
        mui_osk_draw(&B.osk, &B.pw, PX0 + 24, PY1 - h - 8, w, now);
    }
}

/* ==== Edit rules over the lobby's page ==== */
int mcl_edit_shown(void)
{
    const menu_online_view *v = mo_view();
    return v && v->editor == MO_EDITOR_EDIT && v->in_lobby && v->custom;
}
void mcl_edit_open(double now)
{
    B.now = now;
    ready();
    B.v = mo_view();
    if (!B.v || !B.v->host_can_edit)
        return;
    act(MO_ACT_EDITOR_EDIT, 0);
    ed_read();
    if (E.face == MO_EDITOR_EDIT) {
        ed_panel(1);
        ed_log_rows("opened");
    }
}
void mcl_edit_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat)
{
    B.now = now;
    ready();
    ed_update(now, pressed, held, repeat);
}
void mcl_edit_draw(double now, float appear, float aspect, uint32_t picture_width)
{
    B.now = now;
    if (appear <= 0.002f || !mcl_edit_shown())
        return;
    ready();
    if (E.face != MO_EDITOR_EDIT)
        ed_read();
    s_W = m2_frame(aspect, picture_width);
    mui_frame(aspect, picture_width);
    m2_group(0, 1, appear);
    m2_rrect(0, 0, s_W, 1080, 0, with_a(0x000000FFu, 0.62f * appear));   /* (the race behind it darkened, as the sheets') */
    ed_draw(appear, 1);
}
