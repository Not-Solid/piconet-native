/* menu_ui.h: the pieces the menu's online screens are built from (README.md "Text entry, the on-screen keyboard and
 * scrolling lists"): flat drawing in the picture's 1080ths, text fields typed by the keyboard (and an IME) or by the
 * pad's on-screen keyboard, and lists that scroll by pad, wheel and drag with clipping and only their visible rows
 * drawn (a chat history that stays at the latest line unless the player scrolled up).
 *
 * Space: the picture's 1080ths (x right, y down; the width is 1080 x the picture's shape), fixed to the view, as the
 * Garage's stations draw. Every drawing call is between menu_gx_begin and menu_gx_end (menu.c's overlay), after
 * mui_frame. Words draw in both of the menu's passes (the backing's mask, then the picture); shapes in the picture's
 * only. Times are the menu's clock (seconds). Text is UTF-8 throughout.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_UI_H
#define MENU_UI_H
#include <stdint.h>
#include "sim_os.h"   /* SIM_PROGCALL */
#include "menu_gx.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- the flat frame ---- */
/* menu_gx_2d and the frame's scale from the picture's shape and its pixels across on the screen (0: the EFB's at
 * render scale 2); returns the width in 1080ths */
float mui_frame(float aspect, uint32_t picture_width);
float mui_width(void);
float mui_screen_px(void);              /* the screen's pixels a 1080th (the words' and glyphs' sharpness) */
float mui_efb_x(float x);                 /* 1080ths to EFB pixels and back */
float mui_efb_y(float y);
float mui_from_efb_x(float x);
float mui_from_efb_y(float y);

/* ---- words (faces: MENU_DISPLAY 0, leaning capitals; MENU_UI 1) ----
 * size: the text's size in 1080ths (ascender to descender, as the Garage's); y is the caps' middle */
float mui_text_width(int face, const char *s, float size);
float mui_text_width_n(int face, const char *s, int bytes, float size);
/* left-aligned at x; returns the advance */
float mui_text(float x, float y, int face, const char *s, float size, uint32_t rgba);
float mui_text_n(float x, float y, int face, const char *s, int bytes, float size, uint32_t rgba);
void mui_text_align(float x, float y, int face, const char *s, float size, int align, uint32_t rgba);   /* 0 left, 1 right, 2 centre */
/* the byte offset of the character boundary nearest x (from the text's start) */
int mui_text_hit(int face, const char *s, int bytes, float size, float x);
/* where lines break to fit `width` (at spaces, else inside a word too long for a line): up to `max` byte offsets of
 * each line's start in `starts` (the first is 0); returns the line count */
int mui_wrap(int face, const char *s, float size, float width, int *starts, int max);

/* ---- shapes (the picture's pass only) ---- */
void mui_rect(float x0, float y0, float x1, float y1, uint32_t rgba);
void mui_rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgba);   /* round corners */
void mui_plate(float x0, float y0, float x1, float y1, uint32_t rgba);            /* Direction D's leaning plate in the box */
/* thin lines: a core `width` 1080ths wide with a one-pixel soft fringe (menu_gx_line); under a pixel, its alpha */
void mui_line(float x0, float y0, float x1, float y1, float width, uint32_t rgba);
void mui_outline(float x0, float y0, float x1, float y1, float width, uint32_t rgba);   /* inside the box */
/* clipping (nested, each inside the one before) */
void mui_clip_push(float x0, float y0, float x1, float y1);
void mui_clip_pop(void);
/* a hit region for the pointer (menu_gx_hit, next frame) */
void mui_hit(int id, float x0, float y0, float x1, float y1);
/* the driver's tree: the last node's rect (menu_tree.h mt_rect), 1080ths; off: nothing */
void mui_tree_rect(float x0, float y0, float x1, float y1);

/* ---- words and plates in a page's own 3D plane, clipped on the CPU before projection ----
 * A turned list (a roster, the lobbies) cannot be cut by a screen scissor: its glyphs and quads are cut against a
 * rectangle in the plane's own units here, and fade over `fade` units at its top and bottom edges. The caller loads
 * the plane's matrix first (menu_gx_load_mtx: plane units to the camera, x right, y up, the plane at z = 0) and says
 * the screen's pixels a plane unit (for the words' edges; menu.c's load() gives it). */
typedef struct mui_plane {
    float clip[4];                    /* x0 y0 x1 y1, plane units (y up); x1 <= x0: no clip */
    float fade;                       /* units over which a row fades at the clip's top and bottom (0 none) */
    float px_per_unit;
} mui_plane;
void mui_plane_set(const mui_plane *p);
float mui_plane_screen_px(void);        /* the set plane's px_per_unit */
float mui_plane_text(float x, float y, int face, const char *s, float size, uint32_t rgba);   /* caps' middle on y */
void mui_plane_rect(float x0, float y0, float x1, float y1, uint32_t rgba);
void mui_plane_quad(const menu_gx_vert v[4], menu_gx_image im);   /* an emblem, a flag, a plate (menu_gx.h's vertices) */

/* ---- hold to act: B held 0.6 s leaves (the lobby design's A6). Each update: returns 1 once when the hold fills; it
 * drains when let go (amount 0..1 for the fill drawn); a new hold needs a release first ---- */
typedef struct mui_hold {
    float amount;
    int done;
} mui_hold;
int mui_hold_update(mui_hold *h, int held, double dt, float fill_s, float drain_s);

/* ---- a held direction repeats (README.md "Held directions repeat"): the menu's one repeat, for every slider and
 * stepper (Options' sliders, the RACE page's laps, the Garage's colour ring and bars and its setting) and the on-screen
 * keyboard's keys. A direction pressed and held steps again after MUI_REPEAT_DELAY s, then MUI_REPEAT_RATE times a
 * second, MUI_REPEAT_FAST once held MUI_REPEAT_FAST_AT s; each direction on its own (a stick's corner touched on the way
 * stops nothing). Each update with the buttons held now and those pressed this update (menu.h MENU_BTN_*): returns the
 * directions (MENU_BTN_UP DOWN LEFT RIGHT) that step again now, never the press itself (that step is the caller's, as
 * before), at most one step each an update. Only a hold the caller saw pressed repeats (one held from before, as into the
 * menu from a race, does not). Choices and toggles do not repeat: a press a step. Times are the menu's clock. ---- */
#define MUI_REPEAT_DELAY 0.40
#define MUI_REPEAT_RATE 10.0
#define MUI_REPEAT_FAST 20.0
#define MUI_REPEAT_FAST_AT 1.40
typedef struct mui_repeat {
    uint32_t armed;                   /* the directions pressed and held since */
    double since[4], next[4];         /* (up, down, left, right): pressed at, the next step at */
} mui_repeat;
uint32_t mui_repeat_update(mui_repeat *r, uint32_t held, uint32_t pressed, double now);

/* ---- text fields ---- */
enum {
    MUI_FIELD_PLAIN,      /* any printable text */
    MUI_FIELD_CHAT,       /* a chat line: the server's ChatText rule (no control or direction-turning characters) */
    MUI_FIELD_NAME,       /* a racer name: PlayerNames (A-Z 0-9 space . - &, shown in capitals, 16 at most) */
    MUI_FIELD_PASSWORD,   /* masked with dots; never copied */
};
/* the limits (Online.Protocol PlayerNames.MaxLength and CustomLobbies.MaxName / MaxPassword: counted as the server
 * counts, in UTF-16 units). A chat line: WoW's, 255 bytes of UTF-8 (its chat edit box, ChatFrameEditBox.xml
 * visibleBytes="255"; SendChatMessage's limit), counted in bytes, a character never split (chatscroll-1; the owner,
 * 2026-12-05: "there should be a character limit but not short, what's wow's?"). The service's own check (ServerOptions
 * .ChatMaxLength, 200 UTF-16 units) refuses a longer line whole: the box shows its words back and its reason */
#define MUI_CHAT_MAX 255
#define MUI_NAME_MAX 16
#define MUI_LOBBY_NAME_MAX 32
#define MUI_PASSWORD_MAX 64
#define MUI_FIELD_BYTES 1024
/* a field's events (mui_field_take): Enter or SEND; Esc; and the keys that pass through to the screen while it types:
 * Tab (Shift+Tab), PgUp and PgDn; a chat line's Shift+PgDn (WoW's Chat Bottom) MUI_PAGE_BOTTOM */
enum { MUI_NONE, MUI_SENT, MUI_CANCEL, MUI_TAB, MUI_TAB_BACK, MUI_PAGE_UP, MUI_PAGE_DOWN, MUI_PAGE_BOTTOM };
typedef struct mui_field {
    int kind, max_units;
    char text[MUI_FIELD_BYTES];
    int len, caret, anchor;           /* bytes; the selection lies between anchor and caret */
    char compose[256];                /* an IME's composition, shown at the caret (not yet text) */
    int compose_caret;                /* its caret, bytes */
    const char *placeholder;
    int reveal;                       /* a password shown as typed */
    int event;                        /* MUI_SENT (Enter, the keyboard's SEND), MUI_CANCEL (Esc): mui_field_take */
    double edited_at, refused_at;     /* the caret's blink restarts on an edit; a refused key flashes the box */
    float scroll;                     /* 1080ths the text is moved left so the caret shows */
    float box[4], size;               /* the last drawing's box and text size (pointer, IME place) */
    float row_h;                      /* the last drawing wrapped its words: a row's step (mui_field_draw_wrapped); 0 one
                                         line moved sideways */
    int dragging;
} mui_field;
void mui_field_init(mui_field *f, int kind, int max_units, const char *placeholder);
void mui_field_set(mui_field *f, const char *utf8);
const char *mui_field_text(const mui_field *f);
/* the text as it is sent: the chat's rule applied, spaces trimmed at both ends (out holds MUI_FIELD_BYTES) */
void mui_field_trimmed(const mui_field *f, char *out);
int mui_field_units(const mui_field *f);      /* what the limit counts: UTF-16 units; a chat line's bytes */
/* typed text (the keyboard's characters, an IME's result, the on-screen keyboard's key, a paste): filtered by the
 * field's kind, cut at its limit, replacing the selection; returns the characters taken */
int mui_field_insert(mui_field *f, const char *utf8);
enum { MUI_KEY_LEFT = 1, MUI_KEY_RIGHT, MUI_KEY_HOME, MUI_KEY_END, MUI_KEY_BACKSPACE, MUI_KEY_DELETE, MUI_KEY_ENTER,
       MUI_KEY_ESCAPE, MUI_KEY_A, MUI_KEY_C, MUI_KEY_X, MUI_KEY_V, MUI_KEY_TAB, MUI_KEY_PAGE_UP, MUI_KEY_PAGE_DOWN };
#define MUI_MOD_SHIFT 1
#define MUI_MOD_CTRL 2
/* an editing key (Ctrl+A all, Ctrl+C copy, Ctrl+X cut, Ctrl+V paste through mui_clipboard_*; Shift selects; Ctrl moves
 * by words) */
void mui_field_key(mui_field *f, int key, int mods);
void mui_field_compose(mui_field *f, const char *utf8, int caret_bytes);
int mui_field_take(mui_field *f);             /* an event once (MUI_SENT ...), then MUI_NONE */
/* drawn in the box (1080ths), the text `size` high, the caret blinking while focused */
void mui_field_draw(mui_field *f, float x0, float y0, float x1, float y1, float size, int focused, double now);
/* the words wrapped at the box's width, never moved sideways (a chat line: the whole message in view): its height for
 * one row `one_h`, `row_h` more for each further row, the rows at most `most`. _height: the height the words take at
 * that width (the caller grows the box upward); _draw: drawn with its foot at y1 */
float mui_field_wrapped_height(const mui_field *f, float x0, float x1, float size, float one_h, float row_h, int most);
void mui_field_draw_wrapped(mui_field *f, float x0, float x1, float y1, float size, float one_h, float row_h, int most,
                            int focused, double now);
/* the pointer (1080ths): a press places the caret (and focuses the field), a drag selects; returns 1 over the box */
int mui_field_pointer(mui_field *f, float x, float y, int pressed, int held, double now);
/* the clipboard (the program's: Windows' CF_UNICODETEXT; a test's script). get: malloc'd UTF-8 or NULL */
/* (SIM_PROGCALL, sim_os.h: the program's Windows-only clipboard functions are assigned here, app_window.c) */
extern char *(SIM_PROGCALL *mui_clipboard_get)(void);
extern void (SIM_PROGCALL *mui_clipboard_set)(const char *utf8);

/* The keyboard's field: the one the window's keys type into (NULL none). While one is set, menu_text_active says so
 * and the window's keys are its own, not the menu's buttons (menu.h menu_text_*). */
void mui_focus(mui_field *f);
mui_field *mui_focused(void);

/* The program's side (app_window.c: the window's keys and its IME; app_menu.c: a test script's): while
 * menu_text_active, the window's keys are the field's and none of the menu's buttons (nor the keyboard's pad). */
int menu_text_active(void);
void menu_text_input(const char *utf8);                     /* typed characters, an IME's result */
void menu_text_key(int key, int mods);                      /* MUI_KEY_*, MUI_MOD_* */
void menu_text_compose(const char *utf8, int caret_bytes);  /* an IME's composition ("" when it ends) */
int menu_text_caret(float rect[4]);                         /* the caret's box in EFB pixels (the IME's lists beside it) */
/* the pointer each frame (EFB pixels; valid 0 off the picture), with the wheel's turns: the online screens' lists */
void menu_ui_pointer(float x, float y, int valid, int held, float wheel);

/* ---- the on-screen keyboard (the pad; the lobby design's A4) ----
 * A row of quick lines (a chat's: gg, gl, nice, one more; mui_osk_set_quick), four rows of ten keys, then shift,
 * &123 (symbols), space, accents and del. D-pad or stick: move (held: repeats); A: the key (a quick line is said at
 * once into an empty field, else added at the caret); X: delete; Y: space; START: send; B: close (the field keeps the
 * keyboard's keys); L, R: the caret left, right; Z: the next page. A pointer clicks keys. For a name only the letters
 * (capitals) and the name's marks; no quick lines. */
typedef struct mui_osk {
    int open;
    int page, row, col, shift;        /* shift: 0 off, 1 the next letter, 2 locked */
    mui_repeat rep;                   /* the directions held (mui_repeat_update) */
    double opened_at, shift_at;
    float box[4];                     /* the last drawing's box (1080ths) */
    int pressed_key;                  /* the key last typed, lit for a moment */
    double pressed_at;
    const char *const *quick;         /* the quick lines (NULL-ended; NULL: a chat field's own) */
    int no_hints;                     /* 1: no button hints under it (the screen shows them) */
} mui_osk;
void mui_osk_set_quick(mui_osk *k, const char *const *lines);
void mui_osk_open(mui_osk *k, double now);
void mui_osk_close(mui_osk *k);
/* the buttons held now and pressed this frame (menu.h MENU_BTN_*); returns 1 while the keyboard takes them */
int mui_osk_input(mui_osk *k, mui_field *f, uint32_t held, uint32_t pressed, double now);
/* drawn with its top-left at x, y and `w` wide (ten keys across); returns its height */
float mui_osk_draw(mui_osk *k, const mui_field *f, float x, float y, float w, double now);
/* its height at width `w`, for placing it before drawing */
float mui_osk_height(mui_osk *k, const mui_field *f, float w);
/* the pointer (1080ths): a press on a key types it; returns 1 over the keyboard */
int mui_osk_pointer(mui_osk *k, mui_field *f, float x, float y, int pressed, double now);

/* ---- a scroll bar (README.md "Scroll bars"): every scrolling list's, one look and one feel ----
 * A track at the list's right edge with a thumb, drawn only when the content is taller than the view. The mouse drags
 * the thumb (the list follows the pointer exactly, keeping where on the thumb it was taken), a press on the track
 * pages toward the press and repeats while held until the thumb reaches the pointer (Windows' and Steam's lists), the
 * wheel over it scrolls the list as over the list. The pointer's area is wider than the drawn bar. A press that starts
 * on the bar is the bar's alone: no row is chosen or clicked, no content dragged (menu.c asks the bars first).
 * Units: offset, content and view in the list's own (1080ths, rows: any, the same three). Place: 1080ths.
 * A list keeps a mui_bar (zeroed, in storage that lasts: the menu keeps a pointer to it) and each frame:
 *   mui_bar_take   before using its offset: what the bar asked since (a drag: be there now; a page: go there as the
 *                  list's own page step goes; wheel turns: as the list's wheel)
 *   mui_bar_draw   after the rows, the track's middle line at x from y0 to y1 (its pointer area is named there)
 * mui_scroll keeps one (mui_scroll_draw_bar; mui_scroll_update takes its asks), so its lists need nothing more. */
#define MUI_BAR_W 8.0f                /* the drawn track's width at rest (1080ths; 12 under the pointer) */
#define MUI_BAR_HIT_W 28.0f           /* the pointer's area across it */
#define MUI_BAR_THUMB_MIN 48.0f       /* the thumb's least length */
#define MUI_BAR_HITS 0xF00000         /* the bars' hit ids, 0xF00000-0xF0000F (README.md "Pointer item ranges") */
#define MUI_BARS 16
enum { MUI_BAR_DRAG = 1, MUI_BAR_PAGE = 2, MUI_BAR_WHEEL = 4 };   /* mui_bar_take's answer (bits) */
typedef struct mui_bar {
    float content, view, offset;      /* the last drawing's numbers (the list's units) */
    float x, y0, y1;                  /* ... and place: the track's middle line and ends (1080ths) */
    int slot;                         /* its hit id's (+1; 0 none yet) */
    unsigned drawn;                   /* menu_gx_drawing at the last drawing */
    int grab;                         /* 1 the thumb dragged, 2 the track pressed (paging) */
    float grab_dy;                    /* the pointer below the thumb's top at the press (1080ths) */
    float aim;                        /* paging: where the pages asked so far go (the list's units) */
    int page_dir;
    double page_at;                   /* the next page step's time */
    int over;                         /* 1 the pointer over the track, 2 over the thumb */
    float tone_track, tone_thumb, tone_press;   /* the eased looks, 0..1 */
    double tone_t;
    int asked;                        /* MUI_BAR_DRAG / _PAGE / _WHEEL since the last take */
    float ask, wheel;
} mui_bar;
/* what the bar asked since the last take (MUI_BAR_* bits, 0 nothing): *offset the place (a drag's or a page's), *wheel
 * the wheel's turns (+ up) */
int mui_bar_take(mui_bar *b, float *offset, float *wheel);
/* this frame's numbers and the drawing (nothing when content <= view). alpha: times its colours (1 with an rrect that
 * fades its own: m2_rrect in a group); the pointer's area is named at alpha 0.5 and over. rrect: its shapes' drawing
 * (NULL mui_rrect; m2_rrect folds it with its page) */
void mui_bar_draw(mui_bar *b, float x, float y0, float y1, float content, float view, float offset, float alpha,
                  void (*rrect)(float x0, float y0, float x1, float y1, float r, uint32_t rgba));
int mui_bar_held(const mui_bar *b);   /* the pointer is the bar's: a drag, or a page held */
/* the menu's pointer (menu.c; EFB pixels, the menu's clock), asked before the pages'. pointer_at: 1 when a bar has it
 * (under it, or held from a press on one), *look 0 (the plain pointer always: owner 11-20). pointer: the bars' presses
 * and drags, 1 while a bar has the pointer (the pages take nothing then). wheel: 1 when a bar under it took it. */
int mui_bars_pointer_at(float x, float y, int *look);
int mui_bars_pointer(float x, float y, int valid, int held, double now);
int mui_bars_wheel(float x, float y, float turns);

/* ---- scrolling ---- */
typedef struct mui_scroll {
    float offset;                     /* 1080ths of content above the view's top */
    float content, view;              /* heights */
    float target;                     /* the wheel's goal (the offset eases to it) */
    float vel;                        /* a fling's speed after a drag, 1080ths a second */
    float line;                       /* a step: the pad's tap, a wheel notch's third */
    int follow;                       /* stays at the end (a chat at its latest line) */
    int dragging;
    float drag_y, drag_offset, last_y;
    double last_t, hold_t;
    int hold_dir;
    mui_bar bar;                      /* its scroll bar (mui_scroll_draw_bar) */
} mui_scroll;
void mui_scroll_init(mui_scroll *s, float line, int follow);
/* each update: the pad's direction held (-1 up, +1 down, 0 none; a tap is a line, a hold speeds up), the motion */
void mui_scroll_update(mui_scroll *s, int pad_dir, double dt);
void mui_scroll_wheel(mui_scroll *s, float turns);          /* + up (Windows' wheel), - down */
void mui_scroll_page(mui_scroll *s, int dir);               /* PgUp -1, PgDn +1: most of a view */
void mui_scroll_stick(mui_scroll *s, float v, double dt);   /* a stick's -1..1 (+ down): speed by its tilt */
int mui_scroll_more_below(const mui_scroll *s);             /* content below the view (the pill) */
/* the rows in view of a list of variable heights: top[0..n] the running tops (top[n] the content's height); the
 * first row in view and one past the last (a binary search: a long list costs its visible rows) */
void mui_rows_visible(const mui_scroll *s, const float *top, int n, int *first, int *end);
/* a pointer's press/hold over the list at y (1080ths); a release flings (nothing while its bar has the pointer) */
void mui_scroll_pointer(mui_scroll *s, float y, int pressed, int held, double now);
void mui_scroll_set_content(mui_scroll *s, float content, float view);
void mui_scroll_to_end(mui_scroll *s);
int mui_scroll_at_end(const mui_scroll *s);
/* its scroll bar (mui_bar_draw), the track's middle line at x from y0 to y1, at alpha a */
void mui_scroll_draw_bar(mui_scroll *s, float x, float y0, float y1, float a);

/* ---- a chat history: a name line then the words, wrapped; consecutive lines of one sender under one name ---- */
typedef struct mui_chat_line {
    char *name, *text;                /* malloc'd */
    uint32_t name_rgba;
    int lines;                        /* wrapped lines of the text (at the last layout) */
    int *starts;                      /* ... each one's first byte (malloc'd) */
    int named;                        /* 1: its name shown above it */
    float top, h;                     /* in the content (1080ths) */
} mui_chat_line;
typedef struct mui_chat {
    mui_chat_line *line;
    int cap, n, first;                /* a ring: the oldest at `first` */
    mui_scroll sc;
    float width, size;                /* the layout's (re-laid when they change) */
    int newer;                        /* lines added since the view left the latest (the "latest" button shows) */
    double latest_at;                 /* the button's appearance */
    float latest_box[4];
    int drawn_rows;                   /* rows drawn by the last mui_chat_draw (the visible ones only) */
} mui_chat;
void mui_chat_init(mui_chat *c, int capacity);
void mui_chat_free(mui_chat *c);
void mui_chat_add(mui_chat *c, const char *name, uint32_t name_rgba, const char *text);
void mui_chat_latest(mui_chat *c);                          /* back to the latest line, following again */
void mui_chat_update(mui_chat *c, int pad_dir, double dt);
void mui_chat_draw(mui_chat *c, float x0, float y0, float x1, float y1, float size, double now);
/* the pointer (1080ths, the frame's state): wheel, drag, the latest button; returns 1 over the list */
int mui_chat_pointer(mui_chat *c, float x, float y, int pressed, int held, float wheel, double now);

/* ---- the test page (menu_ui_test.c): MENU_TEXT_TEST=1 only, never shown to players ---- */
int mui_test_on(void);
void mui_test_buttons(uint32_t held);                       /* menu_input's buttons, while the page is on */
void mui_test_update(double seconds);
void mui_test_pointer(float x, float y, int valid, int held, float wheel);   /* EFB pixels */
void mui_test_draw(float aspect, uint32_t picture_width);

#ifdef __cplusplus
}
#endif
#endif
