/* app_padowner.c: ONE OWNER OF THE PAD, decided in one place (render1-vk139; the owner 2026-11-29: "One singular way to
 * switch tracks and scenes. One singular way to load or unload a vehicle. Etc." on main's five, "who owns the pad" among
 * them: "Let's fix all 5."; fzgx-docs agent_docs/render1/pad-owner.md: the inventory, the design, the table).
 *
 * Every control has ONE owner a frame. The controls: the GameCube pad's buttons, its stick, C-stick and triggers (every
 * port alike: the ports' pads, any SDL gamepad and the keyboard port's mapping), the window's keys and its pointer. The
 * owners (menu.h PO_*): the game's race, the spectator's controls, the rewind, a menu page, the drive, a sheet over the
 * drive, the spectate column, the replay bar, the pause menu, a text field, the race's chat, a control being set, the
 * preparing screen. po_decide picks the frame's ARRANGEMENT from the program's state (one row of ARRANGEMENTS: who takes
 * each control) and its named modifiers (MODIFIERS: the drive's course off, the AI's wheel, the vote under the column,
 * typing over a race, an owner not yet seen). Two owners that share the pad by design are ONE row: the spectate column
 * and the spectator's controls (R_WATCH), the sheet over the drive and the drive's START (R_SHEET).
 *
 * The rules, for every owner alike:
 *   one owner: a press reaches the owner its control has in the frame's row, nobody else (the menu's share is the menu
 *     side's owners' controls; the game's PADRead writes the game side's only, so the core's spectator, practice and
 *     course map, which read the game's pad, read no more than their share)
 *   a press belongs to its owner for its whole hold: one made under another owner (or nobody) is not the new owner's
 *     until it is let go, and the owner loses it when the control moves away (app_pad.c's rule since M1 for the game,
 *     now every owner's)
 *   an owner takes the pad only once it is SEEN (23b7688's rule for the sheet, now the function's): until then its
 *     controls are nobody's (OWNERS[].seen)
 *   the hints a screen draws ask the table (menu_pad_hint): a hint offers only what its owner takes now
 * THE OWNER CHECK (always on): a press delivered to two owners in one frame, a press a hint drawn the frame before
 * offered and its owner did not take, or a read of the pad's sources outside this unit, is a "[pad] THE OWNER CHECK
 * FAILURE" line (at most 40), and the count line every 3600 frames and at a change of arrangement's first 200.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_PADOWNER_UNIT 1   /* (menu.h: the owner's own functions, not weak here) */
#include "app_padowner.h"
#include "app_input.h"
#include "app_core.h"
#include "app_rt.h"
#include "menu_lobby.h"
#include "menu_online.h"
#include "menu_social.h"
#include "menu_ui.h"

extern __thread int app_demo_on;           /* app_direct.c */
int app_menu_driving(void);                /* app_menu.c */
int app_menu_preparing(void);              /* app_menu.c: the preparing screen */
int app_menu_capturing(void);              /* app_menu.c: a control being set (Options' old rows) */
int mctl_capturing(void);                  /* menu_ctl.c: a control being set (Options > CONTROLLERS: an action, a key) */
int app_gameopts_pad(void);                /* app_gameopts.c: 0 between the game's own controller screens */
int app_pause_owns_pad(void);              /* app_pause.c: the pause menu up, or its quit or retry under way */
int app_direct_race_leaving(void);         /* app_direct.c: the race hands back (its fade, a way back, the retry past the reach) */
int app_replays_bar_on(void);              /* app_replays.c: a replay of the Replays page plays, its bar up */
uint32_t app_window_keys(void);            /* app_window*.c */
uint64_t app_frame_number(void);
extern const char *app_menu_script;        /* app_menu.c: a test's menu script */

/* ---- the owners: their names, their side (the menu's buttons or the game's pad), and whether they are seen ---- */
enum { SIDE_NONE, SIDE_MENU, SIDE_GAME };
static int po_sheet_seen(void);
static const struct {
    const char *name;
    int side;
    int (*seen)(void);   /* (an owner that appears with motion: it takes the pad only once seen; NULL: no motion) */
} OWNERS[PO_OWNERS] = {
    [PO_NOBODY] = {"nobody", SIDE_NONE, NULL},
    [PO_GAME] = {"the game's race", SIDE_GAME, NULL},
    [PO_SPECTATOR] = {"the spectator's controls", SIDE_GAME, NULL},
    [PO_REWIND] = {"the rewind", SIDE_GAME, NULL},
    [PO_MENU] = {"a menu page", SIDE_MENU, NULL},   /* (its pages' flights are its own: a change takes no input) */
    [PO_DRIVE] = {"the drive", SIDE_MENU, NULL},
    [PO_SHEET] = {"the sheet over the drive", SIDE_MENU, po_sheet_seen},
    [PO_WATCH] = {"the spectate column", SIDE_MENU, NULL},
    [PO_REPLAY] = {"the replay bar", SIDE_MENU, NULL},
    [PO_PAUSE] = {"the pause menu", SIDE_MENU, NULL},
    [PO_TEXT] = {"a text field", SIDE_MENU, NULL},
    [PO_CHAT] = {"the race's chat", SIDE_MENU, NULL},
    [PO_CAPTURE] = {"a control being set", SIDE_NONE, NULL},   /* (it reads the device itself: app_input_capture_poll) */
    [PO_PREPARING] = {"the preparing screen", SIDE_NONE, NULL},
    [PO_SETUP] = {"the disc setup screen", SIDE_MENU, NULL},
};
static const char *const CONTROL_NAME[PO_CONTROLS] = {"A", "B", "X", "Y", "Z", "L", "R", "START", "D-pad up", "D-pad down",
                                                       "D-pad left", "D-pad right", "the stick", "the C-stick", "the triggers",
                                                       "the window's keys", "the window's Enter", "the pointer"};

/* ---- THE ARRANGEMENTS: who takes each control (`all` every control not named) ---- */
enum { R_NONE, R_SETUP, R_PREPARING, R_CAPTURE, R_PAUSE, R_TEXT, R_REPLAY, R_WATCH, R_WATCH_FULL, R_ONLINE, R_PRACTICE,
       R_RACE, R_DRIVE, R_DRIVE_ASKED, R_SHEET, R_MENU, R_ROWS };
typedef struct { int control, owner; } po_pair;
static const struct {
    const char *name;
    int all;
    po_pair to[14];
} ARRANGEMENTS[R_ROWS] = {
    [R_NONE] = {"nothing reads the pad (a race handing back, the game's screens between)", PO_NOBODY, {{-1, 0}}},
    [R_SETUP] = {"the disc setup screen", PO_SETUP, {{-1, 0}}},
    [R_PREPARING] = {"the preparing screen", PO_PREPARING, {{-1, 0}}},
    [R_CAPTURE] = {"a control being set", PO_CAPTURE, {{-1, 0}}},
    [R_PAUSE] = {"the pause menu (the race at rest under it)", PO_PAUSE, {{-1, 0}}},
    [R_TEXT] = {"a text field (the window's keys its letters, the pads type)", PO_TEXT, {{-1, 0}}},
    [R_REPLAY] = {"a replay with its bar: B, START (Music), the keys and the pointer the bar's, the rest the spectator's",
                  PO_SPECTATOR, {{PO_B, PO_REPLAY}, {PO_START, PO_REPLAY}, {PO_KEYS, PO_REPLAY}, {PO_ENTER, PO_REPLAY},
                                 {PO_POINTER, PO_REPLAY}, {-1, 0}}},
    [R_WATCH] = {"the spectate column over the race (its rows, Follow, Racer, Full view, Lobby, Leave), the spectator's "
                 "racer and camera keys beside it", PO_SPECTATOR,
                 {{PO_START, PO_WATCH}, {PO_X, PO_WATCH}, {PO_B, PO_WATCH}, {PO_A, PO_WATCH}, {PO_DUP, PO_WATCH},
                  {PO_DDOWN, PO_WATCH}, {PO_STICK, PO_WATCH}, {PO_L, PO_WATCH}, {PO_R, PO_WATCH}, {PO_TRIG, PO_WATCH},
                  {PO_KEYS, PO_WATCH}, {PO_ENTER, PO_CHAT}, {PO_POINTER, PO_WATCH}, {-1, 0}}},
    [R_WATCH_FULL] = {"the spectated race in Full view (X the column, L R the racer, START Lobby, B held Leave; the rest the "
                      "spectator's)", PO_SPECTATOR,
                      {{PO_START, PO_WATCH}, {PO_X, PO_WATCH}, {PO_B, PO_WATCH}, {PO_L, PO_WATCH}, {PO_R, PO_WATCH},
                       {PO_TRIG, PO_WATCH}, {PO_KEYS, PO_WATCH}, {PO_ENTER, PO_CHAT}, {PO_POINTER, PO_REPLAY}, {-1, 0}}},
    [R_ONLINE] = {"a race of the lobby (START and Esc the pause menu's)", PO_GAME,
                  {{PO_START, PO_PAUSE}, {PO_KEYS, PO_PAUSE}, {PO_ENTER, PO_CHAT}, {PO_POINTER, PO_REPLAY}, {-1, 0}}},
    [R_PRACTICE] = {"a practice (START the core's pause, Esc the pause menu's, the C-stick the rewind)", PO_GAME,
                    {{PO_KEYS, PO_PAUSE}, {PO_ENTER, PO_NOBODY}, {PO_CSTICK, PO_REWIND}, {PO_POINTER, PO_NOBODY}, {-1, 0}}},
    [R_RACE] = {"a race (the game's own screens too)", PO_GAME, {{PO_KEYS, PO_NOBODY}, {PO_ENTER, PO_NOBODY},
                                                                {PO_POINTER, PO_NOBODY}, {-1, 0}}},
    [R_DRIVE] = {"the drive (START, Esc and the D-pad's course the drive's, the C-stick the rewind)", PO_GAME,
                 {{PO_START, PO_DRIVE}, {PO_KEYS, PO_DRIVE}, {PO_ENTER, PO_NOBODY}, {PO_DLEFT, PO_DRIVE},
                  {PO_DRIGHT, PO_DRIVE}, {PO_CSTICK, PO_REWIND}, {PO_POINTER, PO_NOBODY}, {-1, 0}}},
    [R_DRIVE_ASKED] = {"the drive with the lobby's race asked (the AI drives, START refused)", PO_GAME,
                       {{PO_START, PO_NOBODY}, {PO_KEYS, PO_NOBODY}, {PO_ENTER, PO_NOBODY}, {PO_DLEFT, PO_NOBODY},
                        {PO_DRIGHT, PO_NOBODY},
                        {PO_DUP, PO_NOBODY}, {PO_DDOWN, PO_NOBODY}, {PO_CSTICK, PO_NOBODY}, {PO_POINTER, PO_NOBODY}, {-1, 0}}},
    [R_SHEET] = {"a sheet over the drive (the vote, the machines; START the drive's: the column; the AI drives)", PO_SHEET,
                 {{PO_START, PO_DRIVE}, {PO_Y, PO_NOBODY}, {-1, 0}}},
    [R_MENU] = {"a menu page (the demo at rest under it)", PO_MENU, {{-1, 0}}},
};
/* THE MODIFIERS: named changes to a row, each with its fact (po_decide) */
enum { M_COURSE_OFF, M_AI_WHEEL, M_VOTE, M_TYPING, M_MODS };
static const struct {
    const char *name;
    po_pair to[4];
} MODIFIERS[M_MODS] = {
    [M_COURSE_OFF] = {"the drive's course off (the lobby's course drawn, or the game's setup has the D-pad): the D-pad across "
                      "the game's", {{PO_DLEFT, PO_GAME}, {PO_DRIGHT, PO_GAME}, {-1, 0}}},
    [M_AI_WHEEL] = {"the AI's wheel through a load: the D-pad's view keys its, with the seat", {{PO_DUP, PO_NOBODY},
                                                                                              {PO_DDOWN, PO_NOBODY}, {-1, 0}}},
    [M_VOTE] = {"the course vote under the column: the D-pad across its cards", {{PO_DLEFT, PO_WATCH}, {PO_DRIGHT, PO_WATCH},
                                                                                  {-1, 0}}},
    [M_TYPING] = {"typing over a race: the window's keys the chat's letters (the menu side's controls nobody's)",
                  {{PO_KEYS, PO_CHAT}, {PO_ENTER, PO_CHAT}, {-1, 0}}},
};

/* ---- the frame's decision ---- */
typedef struct {
    int row, mods;            /* the arrangement and its modifiers (bits) */
    uint8_t to[PO_CONTROLS];  /* the owner of each control */
    int kb_rest;              /* a keyboard port's pad at rest for the game (a replay: the window's keys are the bar's) */
    int ports_only;           /* online: the menus read the ports' pads only (app_input_menu_ports_only) */
    int text_pads;            /* a field: the pads type (typing_buttons), the window's keys are its letters */
} po_route;

static int s_inside;   /* (this unit reading the sources: app_input_menu_sources' guard) */
int app_pad_owner_inside(void) { return s_inside; }

static int po_sheet_seen(void)
{
    menu_drive_fact f;
    menu_drive_facts(&f);
    return f.sheet_seen;
}

static void po_apply(po_route *r, const po_pair *p)
{
    for (; p->control >= 0; p++)
        r->to[p->control] = (uint8_t)p->owner;
}

/* THE FUNCTION: who owns each control now, from the program's state */
static void po_decide(po_route *r, int setup)
{
    memset(r, 0, sizeof *r);
    if (setup) {   /* (before the menu and the game: the setup screen's, all of it) */
        r->row = R_SETUP;
        memset(r->to, PO_SETUP, sizeof r->to);
        return;
    }
    app_core_practice_view pv;
    const int menu_on = menu_active(), online = app_core_online_shown();
    const int practice = !menu_on && app_core_practice(&pv) && !online;
    menu_drive_fact d;
    menu_drive_facts(&d);
    /* the game reads the pad: a race, or the drive (never the demo under the menu), not while it hands back */
    const int race = (!app_demo_on || app_menu_driving()) && app_gameopts_pad() && !app_direct_race_leaving();
    int row;
    if (menu_on && app_menu_preparing() && !app_menu_script)
        row = R_PREPARING;
    else if (menu_on && (app_menu_capturing() || mctl_capturing()))
        row = R_CAPTURE;
    else if (app_pause_owns_pad())
        row = R_PAUSE;
    else if (menu_on && menu_text_active() && !app_menu_script)
        row = R_TEXT;
    else if (menu_on && d.driving)
        row = d.sheet ? R_SHEET : d.race_asked ? R_DRIVE_ASKED : R_DRIVE;
    else if (menu_on)
        row = R_MENU;
    else if (app_replays_bar_on())
        row = R_REPLAY;
    else if (ml_watching())
        row = ml_watch_shown() ? R_WATCH : R_WATCH_FULL;
    else if (!race)
        row = R_NONE;
    else if (online)
        row = R_ONLINE;
    else if (practice)
        row = R_PRACTICE;
    else
        row = R_RACE;
    r->row = row;
    memset(r->to, ARRANGEMENTS[row].all, sizeof r->to);
    po_apply(r, ARRANGEMENTS[row].to);
    if (row == R_DRIVE && !d.course)
        r->mods |= 1 << M_COURSE_OFF, po_apply(r, MODIFIERS[M_COURSE_OFF].to);
    if (row == R_DRIVE && d.load)
        r->mods |= 1 << M_AI_WHEEL, po_apply(r, MODIFIERS[M_AI_WHEEL].to);
    if (row == R_WATCH && mo_panel_now() == 1)
        r->mods |= 1 << M_VOTE, po_apply(r, MODIFIERS[M_VOTE].to);
    if (!menu_on && ms_race_typing()) {   /* (the race goes on: the game's and the spectator's controls are kept) */
        r->mods |= 1 << M_TYPING;
        for (int c = 0; c < PO_CONTROLS; c++)
            if (OWNERS[r->to[c]].side == SIDE_MENU)
                r->to[c] = PO_NOBODY;
        po_apply(r, MODIFIERS[M_TYPING].to);
    }
    /* an owner not yet seen takes nothing: its controls nobody's until it is (23b7688's rule, every owner's) */
    for (int c = 0; c < PO_CONTROLS; c++)
        if (OWNERS[r->to[c]].seen && !OWNERS[r->to[c]].seen())
            r->to[c] = PO_NOBODY;
    r->kb_rest = row == R_REPLAY || app_core_playback();   /* (a replay plays: the keyboard is the bar's or the scrub's keys) */
    r->ports_only = menu_on_online() || online;
    r->text_pads = row == R_TEXT;
}

/* ---- the menu's side ---- */
/* the control each menu button comes from: pads' buttons (B), the pads' sticks (S), the window's keys (K) */
static int control_of_button(uint32_t bit)
{
    switch (bit) {
    case MENU_BTN_UP: return PO_DUP;
    case MENU_BTN_DOWN: return PO_DDOWN;
    case MENU_BTN_LEFT: case MENU_BTN_DLEFT: return PO_DLEFT;
    case MENU_BTN_RIGHT: case MENU_BTN_DRIGHT: return PO_DRIGHT;
    case MENU_BTN_OK: return PO_A;
    case MENU_BTN_BACK: return PO_B;
    case MENU_BTN_X: return PO_X;
    case MENU_BTN_Y: return PO_Y;
    case MENU_BTN_Z: case MENU_BTN_SOCIAL: return PO_Z;
    case MENU_BTN_L: return PO_L;
    case MENU_BTN_R: return PO_R;
    case MENU_BTN_START: return PO_START;
    case MENU_BTN_CLEFT: case MENU_BTN_CRIGHT: return PO_CSTICK;
    default: return PO_KEYS;
    }
}
static int control_of_stick(uint32_t bit) { return bit & (MENU_BTN_CLEFT | MENU_BTN_CRIGHT) ? PO_CSTICK : PO_STICK; }
static int control_of_key(uint32_t bit) { return bit == MENU_BTN_ENTER ? PO_ENTER : PO_KEYS; }
static int control_of_pointer(uint32_t bit) { (void)bit; return PO_POINTER; }

static struct {
    po_route r;              /* the frame's, as the menu's buttons were taken */
    uint32_t down[4];        /* the menu's sources' bits down last frame: the pads' buttons, their sticks, the keys, the pointer */
    uint8_t own[4][32];      /* the owner each down bit's press belongs to (its control's at its edge) */
    uint32_t takes[PO_OWNERS];   /* this frame: the MENU_BTN_* each owner was given (held) */
    uint32_t keys_to[PO_OWNERS]; /* ... of them the window's keys' */
    /* the ledger: the controls pressed (an edge) in a frame and to whom, this frame's and the frame before's */
    uint64_t at;
    uint32_t pressed[2];
    uint8_t to[2][PO_CONTROLS];
    /* the hints drawn: this frame's, the frame before's, and the one before that (their presses come a frame later) */
    struct { int owner; uint32_t bits; } hint[3][24];
    int hints[3];
    int said_row, said_mods;
    /* THE OWNER CHECK */
    unsigned long long frames, presses, two, hint_untaken, around, lines;
} M = {.said_row = -1};

static void po_failure(const char *fmt, const char *a, const char *b, const char *c)
{
    if (M.lines >= 40)
        return;
    M.lines++;
    char w[320];
    snprintf(w, sizeof w, fmt, a, b, c);
    app_say("[pad] THE OWNER CHECK FAILURE: frame %llu, %s (the arrangement: %s)", (unsigned long long)app_frame_number(), w,
            ARRANGEMENTS[M.r.row].name);
}
static void po_count_line(int force)
{
    const unsigned long long fail = M.two + M.hint_untaken + M.around;
    if (!force && M.frames % 3600 != 0)
        return;
    app_say("[pad] THE OWNER CHECK%s: frames %llu, presses %llu; FAILURES: a press to two owners %llu, a hint's press its "
            "owner did not take %llu, reads around the owner %llu", fail ? " FAILURE" : " PASS", M.frames, M.presses, M.two,
            M.hint_untaken, M.around);
}

static int po_hint_has(uint32_t bits, int c)
{
    for (int i = 0; i < 32; i++)
        if ((bits >> i & 1) && (control_of_button(1u << i) == c || ((1u << i) & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT |
                                MENU_BTN_RIGHT | MENU_BTN_CLEFT | MENU_BTN_CRIGHT) && control_of_stick(1u << i) == c)))
            return 1;
    return 0;
}
/* a new frame (any entry point): the ledger and the hints move on; the hints drawn two frames ago against the presses of
 * the frame before (a hint drawn in a frame offers the next frame's press) */
static void po_roll(void)
{
    const uint64_t now = app_frame_number();
    if (now == M.at)
        return;
    M.at = now;
    for (int k = 0; k < M.hints[2]; k++) {
        const int owner = M.hint[2][k].owner;
        for (int c = 0; c < PO_CONTROLS; c++)
            if ((M.pressed[0] >> c & 1) && M.to[0][c] != owner && po_hint_has(M.hint[2][k].bits, c)) {
                M.hint_untaken++;
                po_failure("a hint offered %s for %s; the press went to %s", CONTROL_NAME[c], OWNERS[owner].name, OWNERS[M.to[0][c]].name);
            }
    }
    M.pressed[1] = M.pressed[0], memcpy(M.to[1], M.to[0], sizeof M.to[0]);
    M.pressed[0] = 0;
    memcpy(M.hint[2], M.hint[1], sizeof M.hint[1]), M.hints[2] = M.hints[1];
    memcpy(M.hint[1], M.hint[0], sizeof M.hint[0]), M.hints[1] = M.hints[0], M.hints[0] = 0;
}
/* a press of control `c` delivered to `owner` (either side): two owners in one frame = a FAILURE */
static void po_delivered(int c, int owner)
{
    po_roll();
    M.presses++;
    if (M.pressed[0] >> c & 1) {
        if (M.to[0][c] != owner) {
            M.two++;
            po_failure("%s pressed: delivered to %s and to %s", CONTROL_NAME[c], OWNERS[M.to[0][c]].name, OWNERS[owner].name);
        }
        return;
    }
    M.pressed[0] |= 1u << c, M.to[0][c] = (uint8_t)owner;
}
void app_pad_owner_around(const char *what)
{
    M.around++;
    po_failure("a read of %s around the owner%s%s", what, "", "");
}

/* a field typed in: the pads still type (the on-screen keyboard), never the keyboard's own port (its keys are letters) */
static uint32_t po_typing_buttons(void)
{
    uint32_t b = 0;
    for (int p = 0; p < 4; p++) {
        const char *d = app_input_port_device(p);
        if (app_input_port_setting(p) == APP_PORT_CONTROLLER && (!d || !d[0] || strstr(d, "Keyboard")))
            continue;
        app_gcpad pad;
        app_input_pad(p, &pad);
        if (!pad.connected)
            continue;
        b |= (pad.button & APP_PAD_UP) ? MENU_BTN_UP : 0;
        b |= (pad.button & APP_PAD_DOWN) ? MENU_BTN_DOWN : 0;
        b |= (pad.button & APP_PAD_LEFT) ? MENU_BTN_LEFT : 0;
        b |= (pad.button & APP_PAD_RIGHT) ? MENU_BTN_RIGHT : 0;
        b |= (pad.button & APP_PAD_A) ? MENU_BTN_OK : 0;
        b |= (pad.button & APP_PAD_START) ? MENU_BTN_START : 0;
        b |= (pad.button & APP_PAD_B) ? MENU_BTN_BACK : 0;
        b |= (pad.button & APP_PAD_X) ? MENU_BTN_X : 0;
        b |= (pad.button & APP_PAD_Y) ? MENU_BTN_Y : 0;   /* (the on-screen keyboard's: menu_ui.h) */
        b |= (pad.button & APP_PAD_Z) ? MENU_BTN_Z : 0;
        b |= (pad.button & APP_PAD_L) ? MENU_BTN_L : 0;
        b |= (pad.button & APP_PAD_R) ? MENU_BTN_R : 0;
    }
    return b;
}

/* one source's bits: the share of the menu side's owners, a press its owner's for its whole hold. NOW is every bit down
 * (held, whatever this frame lets through), OFFER the bits this frame lets through to an owner (a covered page's mask,
 * a field's letters, the drive's one key). A hold is followed on NOW, so a bit that is held and not offered (masked,
 * or nobody's) is spent: it is nobody's until let go, and comes back to no owner as a press (fix-2: Space held while
 * the drive's Esc handed the pad back was the main page's A as the flight landed: PRACTICE opened by itself) */
static uint32_t po_share(int src, uint32_t now, uint32_t offer, int (*control)(uint32_t), uint32_t *taken_by)
{
    uint32_t out = 0;
    for (int i = 0; i < 32; i++) {
        const uint32_t bit = 1u << i;
        const int c = control(bit), owner = M.r.to[c];
        if (!(now & bit)) {
            M.own[src][i] = PO_NOBODY;
            continue;
        }
        /* its edge: the press is its control's owner's. (A press held through the preparing screen is the next owner's
         * when the screen lifts, as before the owner: the screen is a cover, no owner of its own presses; the driver's
         * tests press as the menu's first frame comes. An open question for main: pad-owner.md) */
        if (!(M.down[src] & bit) || (M.own[src][i] == PO_PREPARING && owner != PO_PREPARING)) {
            M.own[src][i] = (uint8_t)((offer & bit) ? owner : PO_NOBODY);
            if ((offer & bit) && OWNERS[owner].side == SIDE_MENU)
                po_delivered(c, owner);
        } else if (M.own[src][i] != owner || !(offer & bit))
            M.own[src][i] = PO_NOBODY;   /* (its control moved away, or it was not let through, while held: nobody's until let go) */
        if (M.own[src][i] == owner && OWNERS[owner].side == SIDE_MENU)
            out |= bit, taken_by[owner] |= bit;
    }
    M.down[src] = now;
    return out;
}

static void po_said(void)
{
    if (M.r.row == M.said_row && M.r.mods == M.said_mods)
        return;
    char mods[400] = "";
    for (int m = 0, k = 0; m < M_MODS; m++)
        if ((M.r.mods >> m & 1) && k < (int)sizeof mods)
            k += snprintf(mods + k, sizeof mods - (size_t)k, "; %s", MODIFIERS[m].name);
    static unsigned changes;
    if (changes++ < 200 && M.frames > 1)   /* (the check's count to here, at each of the first 200 changes) */
        po_count_line(1);
    app_say("[pad] the owner at frame %llu: %s%s", (unsigned long long)app_frame_number(), ARRANGEMENTS[M.r.row].name, mods);
    M.said_row = M.r.row, M.said_mods = M.r.mods;
}

static uint32_t po_menu_frame(int setup, int scripted, uint32_t script, uint32_t *pads)
{
    po_roll();
    M.frames++;
    memset(M.takes, 0, sizeof M.takes), memset(M.keys_to, 0, sizeof M.keys_to);
    po_decide(&M.r, setup);
    po_said();
    uint32_t buttons, sticks = 0, keys = 0, down[2] = {0, 0};
    s_inside = 1;
    app_input_menu_ports_only(M.r.ports_only);
    /* (the sources are read in every arrangement, so each control's hold is followed across a hand-over: down[] are the
     * buttons and keys held whatever this frame lets through) */
    if (scripted)
        buttons = down[0] = script;            /* (a test's: the pads' buttons, routed alike) */
    else
        buttons = app_input_menu_sources(&sticks, &keys, down);
    uint32_t offer_buttons = buttons, offer_keys = keys, offer_sticks = sticks;
    if (M.r.text_pads && !scripted) {
        offer_buttons = po_typing_buttons();   /* (a field: the pads type, never the keyboard's own port) */
        offer_sticks = 0;
        down[0] |= offer_buttons;
    }
    s_inside = 0;
    uint32_t pointer = 0;
    if (!scripted && !M.r.text_pads && !setup) {
        /* the right button is Back, as B (a press: one frame held), the pointer's owner's, unless the item under it takes
         * the right button itself (the EMBLEM station's 3D view: its right drag orbits, its right click is Back at the
         * release) */
        app_pointer pt;
        app_input_pointer(&pt);
        if (pt.valid && (pt.pressed & 2) && !menu_pointer_owns_right(pt.x, pt.y))
            pointer = MENU_BTN_BACK;
    }
    if (M.r.text_pads)
        offer_keys = 0;   /* (a field's: the window's keys are its letters) */
    /* the drive takes the window's Esc or Backspace as START (no race key: the keyboard's B is Z), no other key */
    const int drive_keys = M.r.to[PO_KEYS] == PO_DRIVE;
    if (drive_keys)
        offer_keys &= MENU_BTN_BACK;
    if (pads)
        *pads = offer_buttons | offer_sticks;
    uint32_t held = po_share(0, down[0], offer_buttons, control_of_button, M.takes);
    held |= po_share(1, sticks, offer_sticks, control_of_stick, M.takes);
    uint32_t held_keys = po_share(2, down[1], offer_keys, control_of_key, M.keys_to);
    if (drive_keys && (held_keys & MENU_BTN_BACK))
        held_keys = (held_keys & ~MENU_BTN_BACK) | MENU_BTN_START, M.keys_to[PO_DRIVE] = MENU_BTN_START;
    held |= held_keys;
    held |= po_share(3, pointer, pointer, control_of_pointer, M.takes);
    for (int o = 0; o < PO_OWNERS; o++)
        M.takes[o] |= M.keys_to[o];
    po_count_line(0);
    return held;
}
uint32_t app_pad_owner_menu_frame(int scripted, uint32_t script) { return po_menu_frame(0, scripted, script, NULL); }
/* the disc setup screen (app_setup.c, before the menu): every control its; *pads the pads' share */
uint32_t app_pad_owner_setup_frame(uint32_t *pads) { return po_menu_frame(1, 0, 0, pads); }
uint32_t app_pad_owner_menu_keys(uint32_t window_keys)
{
    const int o = M.r.to[PO_KEYS];
    return OWNERS[o].side == SIDE_MENU && o != PO_TEXT && o != PO_DRIVE ? window_keys : 0;
}
uint32_t app_pad_owner_keys_of(int owner) { return owner >= 0 && owner < PO_OWNERS ? M.keys_to[owner] : 0; }
/* the MENU_BTN_* an owner takes now: what it was given this frame, and what its controls give (a hint's click) */
static uint32_t po_route_mask(int owner)
{
    uint32_t m = 0;
    for (int i = 0; i < 32; i++) {
        const uint32_t bit = 1u << i;
        const int dir = bit & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT | MENU_BTN_RIGHT | MENU_BTN_CLEFT | MENU_BTN_CRIGHT);
        const int c = control_of_button(bit);
        if ((c != PO_KEYS && M.r.to[c] == owner) || (dir && M.r.to[control_of_stick(bit)] == owner))
            m |= bit;
    }
    return m;
}
uint32_t app_pad_owner_takes(int owner) { return owner >= 0 && owner < PO_OWNERS ? M.takes[owner] | po_route_mask(owner) : 0; }
/* a hint drawn (menu.h menu_pad_hint): the bits its owner takes now (the drawer draws only those), kept for the check */
uint32_t app_pad_owner_hint(int owner, uint32_t bits)
{
    po_roll();
    uint32_t out = 0;
    for (int i = 0; i < 32; i++) {
        const uint32_t bit = 1u << i;
        if (!(bits & bit))
            continue;
        const int dir = bit & (MENU_BTN_UP | MENU_BTN_DOWN | MENU_BTN_LEFT | MENU_BTN_RIGHT | MENU_BTN_CLEFT | MENU_BTN_CRIGHT);
        if (M.r.to[control_of_button(bit)] == owner || (dir && M.r.to[control_of_stick(bit)] == owner) ||
            (bit & (MENU_BTN_START | MENU_BTN_BACK) && M.r.to[PO_KEYS] == owner && M.r.to[PO_KEYS] == PO_DRIVE))
            out |= bit;
    }
    if (out && M.hints[0] < 24)
        M.hint[0][M.hints[0]].owner = owner, M.hint[0][M.hints[0]].bits = out, M.hints[0]++;
    return out;
}
const char *app_pad_owner_now(void) { return ARRANGEMENTS[M.r.row].name; }

/* ---- the game's side ---- */
static const struct { uint16_t bit; int control; } GC[] = {
    {0x0100, PO_A}, {0x0200, PO_B}, {0x0400, PO_X}, {0x0800, PO_Y}, {0x1000, PO_START}, {0x0010, PO_Z}, {0x0020, PO_R},
    {0x0040, PO_L}, {0x0001, PO_DLEFT}, {0x0002, PO_DRIGHT}, {0x0004, PO_DDOWN}, {0x0008, PO_DUP}};
static int po_game_side(int o) { return o == PO_GAME || o == PO_SPECTATOR; }
static po_route s_game;   /* (the last read's, for its pressed) */
void app_pad_owner_game(int port, app_pad_route *r)
{
    memset(r, 0, sizeof *r);
    po_decide(&s_game, 0);
    if (s_game.kb_rest && app_input_port_keyboard(port))
        return;   /* (a replay: the keyboard is the bar's keys, its port's pad at rest) */
    for (unsigned k = 0; k < sizeof GC / sizeof GC[0]; k++)
        if (po_game_side(s_game.to[GC[k].control]))
            r->buttons |= GC[k].bit;
    r->stick = (uint8_t)po_game_side(s_game.to[PO_STICK]);
    r->cstick = (uint8_t)po_game_side(s_game.to[PO_CSTICK]);
    r->rewind = s_game.to[PO_CSTICK] == PO_REWIND;
    r->trig = (uint8_t)po_game_side(s_game.to[PO_TRIG]);
    r->reads = r->buttons || r->stick || r->cstick || r->trig || r->rewind;
    r->paused = s_game.row == R_PAUSE;
    r->owner = (uint8_t)(s_game.row == R_REPLAY || s_game.row == R_WATCH || s_game.row == R_WATCH_FULL ? PO_SPECTATOR : PO_GAME);
}
void app_pad_owner_game_pressed(int port, uint16_t buttons)
{
    (void)port;
    for (unsigned k = 0; k < sizeof GC / sizeof GC[0]; k++)
        if (buttons & GC[k].bit)
            po_delivered(GC[k].control, s_game.to[GC[k].control]);
}
/* the C-stick's analog cursor (app_input.c): the pointer moves by it while the C-stick is a menu owner's (a page's flick and
 * its cursor, one owner) or the replay bar's pointer under the spectator's (the bar is the pointer's); never the rewind's,
 * the spectate column's spectator's variant, or a race's */
int app_pad_owner_cursor(void)
{
    return OWNERS[M.r.to[PO_CSTICK]].side == SIDE_MENU || M.r.row == R_REPLAY;
}
