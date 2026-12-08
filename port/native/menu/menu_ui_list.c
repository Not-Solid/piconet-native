/* menu_ui_list.c: scrolling and the chat history (menu_ui.h). A list keeps its rows' heights as running tops, so a
 * frame finds its first visible row by a binary search and draws only the rows in view: a list of thousands costs
 * what its visible rows cost (memory launcher-never-blocks: the UI never drops a frame).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_ui.h"
#include "menu_tree.h"

/* ==== scrolling ==== */
static float scroll_max(const mui_scroll *s) { return s->content > s->view ? s->content - s->view : 0; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

void mui_scroll_init(mui_scroll *s, float line, int follow)
{
    memset(s, 0, sizeof *s);
    s->line = line > 0 ? line : 40, s->follow = follow;
}

void mui_scroll_set_content(mui_scroll *s, float content, float view)
{
    s->content = content, s->view = view;
    const float mx = scroll_max(s);
    if (s->follow && !s->dragging)
        s->target = mx;
    s->target = clampf(s->target, 0, mx);
    s->offset = clampf(s->offset, 0, mx);
}
int mui_scroll_at_end(const mui_scroll *s) { return s->target >= scroll_max(s) - 0.5f; }
void mui_scroll_to_end(mui_scroll *s)
{
    s->follow = 1, s->vel = 0;
    s->target = scroll_max(s);
}

/* the player moved the list: following stops when it leaves the end and starts again when it gets back there */
static void moved(mui_scroll *s)
{
    s->target = clampf(s->target, 0, scroll_max(s));
    s->follow = mui_scroll_at_end(s);
}

void mui_scroll_update(mui_scroll *s, int pad_dir, double dt)
{
    const float t = (float)dt;
    {   /* its bar's asks: a drag is there at once, a page eases there, wheel turns as the wheel's */
        float at, turns;
        const int a = mui_bar_take(&s->bar, &at, &turns);
        if (a & MUI_BAR_DRAG)
            s->offset = s->target = clampf(at, 0, scroll_max(s)), s->vel = 0, moved(s);
        else if (a & MUI_BAR_PAGE)
            s->target = at, s->vel = 0, moved(s);
        if (a & MUI_BAR_WHEEL)
            mui_scroll_wheel(s, turns);
    }
    /* the pad: a tap a line; held past 0.3 s it runs, speeding up to five times over a second and a half */
    if (pad_dir && pad_dir != s->hold_dir)
        s->target += (float)pad_dir * s->line, s->hold_t = 0, s->vel = 0, moved(s);
    else if (pad_dir) {
        s->hold_t += dt;
        if (s->hold_t > 0.3) {
            const float speed = s->line * 12.0f * fminf(5.0f, 1.0f + (float)(s->hold_t - 0.3) * 2.7f);
            s->target += (float)pad_dir * speed * t;
            moved(s);
        }
    }
    s->hold_dir = pad_dir;
    if (s->dragging)
        return;
    if (s->vel != 0) {                             /* a fling: slowing by half every 0.15 s */
        s->target += s->vel * t;
        s->vel *= powf(0.5f, t / 0.15f);
        if (fabsf(s->vel) < 20)
            s->vel = 0;
        moved(s);
    }
    if (s->follow)
        s->target = scroll_max(s);
    /* the offset eases to its goal (a pad's run and a drag's fling are already smooth) */
    const float k = 1.0f - powf(0.5f, t / 0.045f);
    s->offset += (s->target - s->offset) * k;
    if (fabsf(s->target - s->offset) < 0.25f)
        s->offset = s->target;
}

void mui_scroll_wheel(mui_scroll *s, float turns)
{
    if (turns == 0)
        return;
    s->vel = 0;
    s->target -= turns * s->line * 3.0f;
    moved(s);
}

void mui_scroll_page(mui_scroll *s, int dir)
{
    s->vel = 0;
    s->target += (float)dir * fmaxf(s->line, s->view * 0.9f);
    moved(s);
}
void mui_scroll_stick(mui_scroll *s, float v, double dt)
{
    if (fabsf(v) < 0.2f)
        return;
    const float t = (fabsf(v) - 0.2f) / 0.8f;   /* past the dead zone: up to 40 lines a second at full tilt */
    s->vel = 0;
    s->target += (v < 0 ? -1.0f : 1.0f) * t * t * s->line * 40.0f * (float)dt;
    moved(s);
}
int mui_scroll_more_below(const mui_scroll *s) { return s->offset < scroll_max(s) - 0.5f; }
void mui_rows_visible(const mui_scroll *s, const float *top, int n, int *first, int *end)
{
    int lo = 0, hi = n - 1, r = n;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (top[mid + 1] > s->offset)
            r = mid, hi = mid - 1;
        else
            lo = mid + 1;
    }
    *first = r;
    int e = r;
    while (e < n && top[e] < s->offset + s->view)
        e++;
    *end = e;
}

void mui_scroll_pointer(mui_scroll *s, float y, int pressed, int held, double now)
{
    if (mui_bar_held(&s->bar)) {                   /* the bar has the pointer: no content drag */
        s->dragging = 0;
        return;
    }
    if (pressed) {
        s->dragging = 1, s->drag_y = y, s->drag_offset = s->offset, s->last_y = y, s->last_t = now, s->vel = 0;
        return;
    }
    if (!s->dragging)
        return;
    if (held) {
        const double dt = now - s->last_t;
        if (dt > 0)
            s->vel = s->vel * 0.5f + 0.5f * (float)(-(y - s->last_y) / dt);
        s->last_y = y, s->last_t = now;
        s->offset = s->target = clampf(s->drag_offset - (y - s->drag_y), 0, scroll_max(s));
        s->follow = 0;
        return;
    }
    s->dragging = 0;                               /* released: the fling (none after a still hold) */
    if (now - s->last_t > 0.1)
        s->vel = 0;
    moved(s);
}

void mui_scroll_draw_bar(mui_scroll *s, float x, float y0, float y1, float a)
{
    mui_bar_draw(&s->bar, x, y0, y1, s->content, s->view, s->offset, a, NULL);
}

/* ==== the scroll bar (menu_ui.h mui_bar) ==== */
static mui_bar *s_bars[MUI_BARS];   /* the bars by hit slot (each its list's, in storage that lasts) */
static double s_bar_now;            /* the menu's clock at the last pointer (the looks' easing) */
static int s_bar_was_held;
/* drawn in this drawing or the one before (a page left keeps its bar's slot until another takes it) */
static int bar_live(const mui_bar *b)
{
    const unsigned d = menu_gx_drawing();
    return b && b->drawn && d - b->drawn <= 1;
}
static float bar_max(const mui_bar *b) { return b->content > b->view ? b->content - b->view : 0; }
/* the thumb's length and top for an offset (1080ths) */
static float thumb_len(const mui_bar *b)
{
    const float h = b->y1 - b->y0;
    return fminf(h, fmaxf(MUI_BAR_THUMB_MIN, h * b->view / b->content));
}
static float thumb_top(const mui_bar *b, float offset)
{
    const float mx = bar_max(b);
    return b->y0 + (b->y1 - b->y0 - thumb_len(b)) * (mx > 0 ? clampf(offset, 0, mx) / mx : 0);
}
static void ask(mui_bar *b, int what, float offset)
{
    b->asked |= what, b->ask = offset;
}
int mui_bar_take(mui_bar *b, float *offset, float *wheel)
{
    const int a = b->asked;
    if (offset && (a & (MUI_BAR_DRAG | MUI_BAR_PAGE)))
        *offset = b->ask;
    if (wheel)
        *wheel = (a & MUI_BAR_WHEEL) ? b->wheel : 0;
    b->asked = 0, b->wheel = 0;
    return a;
}
int mui_bar_held(const mui_bar *b) { return b->grab != 0 && bar_live(b); }

/* one tone toward its goal: D's Quick (120 ms) as an exponential (half the way in 30 ms) */
static float tone_to(float v, float goal, float dt) { return v + (goal - v) * (1.0f - powf(0.5f, dt / 0.03f)); }
static uint32_t mix(uint32_t a, uint32_t b, float t)
{
    uint32_t o = 0;
    for (int k = 0; k < 32; k += 8) {
        const float x = (float)(a >> k & 0xFF), y = (float)(b >> k & 0xFF);
        o |= (uint32_t)(x + (y - x) * t + 0.5f) << k;
    }
    return o;
}
static uint32_t times_a(uint32_t c, float a) { return (c & 0xFFFFFF00u) | (uint32_t)((float)(c & 0xFF) * clampf(a, 0, 1) + 0.5f); }

void mui_bar_draw(mui_bar *b, float x, float y0, float y1, float content, float view, float offset, float alpha,
                  void (*rrect)(float, float, float, float, float, uint32_t))
{
    b->content = content, b->view = view, b->offset = offset, b->x = x, b->y0 = y0, b->y1 = y1;
    if (content <= view + 0.001f || y1 - y0 < 1) {   /* no bar: nothing held, nothing named */
        b->grab = 0, b->over = 0;
        return;
    }
    if (!rrect)
        rrect = mui_rrect;
    /* its hit slot: the one it had, else a free one (a bar not drawn lately) */
    if (!b->slot || s_bars[b->slot - 1] != b) {
        b->slot = 0;
        for (int i = 0; i < MUI_BARS && !b->slot; i++)
            if (!s_bars[i] || s_bars[i] == b || !bar_live(s_bars[i]))
                s_bars[i] = b, b->slot = i + 1;
    }
    b->drawn = menu_gx_drawing();
    const float dt = b->tone_t > 0 && s_bar_now > b->tone_t ? (float)fmin(0.1, s_bar_now - b->tone_t) : 0;
    b->tone_t = s_bar_now;
    b->tone_track = tone_to(b->tone_track, b->over || b->grab ? 1.0f : 0.0f, dt);
    b->tone_thumb = tone_to(b->tone_thumb, b->over == 2 || b->grab ? 1.0f : 0.0f, dt);
    b->tone_press = tone_to(b->tone_press, b->grab == 1 ? 1.0f : 0.0f, dt);
    /* at rest Options' bar (RAISED, the thumb DIM, 8 wide); under the pointer it widens to 12 and the track takes the
     * hover's white 24%, the thumb half way to white; held, the thumb is white */
    const uint32_t track = mix(0x232623FFu, 0xFFFFFFFFu, 0.24f * b->tone_track);
    const uint32_t thumb = mix(mix(TC(MENU_DIM), 0xFFFFFFFFu, 0.5f * b->tone_thumb), TC(MENU_WHITE), b->tone_press);
    const float w = MUI_BAR_W / 2 + 2 * b->tone_track, tl = thumb_len(b), ty = thumb_top(b, offset);
    rrect(x - w, y0, x + w, y1, w, times_a(track, alpha));
    rrect(x - w, ty, x + w, ty + tl, w, times_a(thumb, alpha));
    if (alpha >= 0.5f && b->slot) {
        mui_hit(MUI_BAR_HITS + b->slot - 1, x - MUI_BAR_HIT_W / 2, y0, x + MUI_BAR_HIT_W / 2, y1);
        /* the driver's tree: the open list's scroll bar, its value how far down it is (0 the top, 100 the end) */
        mt_node("scroll", MT_SLIDER, NULL, MUI_BAR_HITS + b->slot - 1, MT_IF(b->grab, MT_BUSY),
                mt_k("%d", (int)(100 * offset / (content - view) + 0.5f)));
    }
}

/* the bar under an EFB point (its hit region, topmost: nothing drawn over it), NULL none */
static mui_bar *bar_under(float x, float y)
{
    const int id = menu_gx_hit(x, y, NULL, NULL) - MUI_BAR_HITS;
    mui_bar *b = id >= 0 && id < MUI_BARS ? s_bars[id] : NULL;
    return bar_live(b) && b->content > b->view ? b : NULL;
}
static mui_bar *bar_held(void)
{
    for (int i = 0; i < MUI_BARS; i++)
        if (s_bars[i] && mui_bar_held(s_bars[i]))
            return s_bars[i];
    return NULL;
}

int mui_bars_pointer_at(float x, float y, int *look)
{
    const mui_bar *b = bar_held();
    if (b) {
        *look = 0;                                 /* the plain pointer, held or not (owner 11-20: "a normal mouse") */
        return 1;
    }
    b = bar_under(x, y);
    if (!b)
        return 0;
    *look = 0;                                     /* over the track or the thumb alike: the bar's own tones show it */
    return 1;
}

/* a page step toward the pointer from where the pages asked so far, while the thumb is short of it */
static void page_step(mui_bar *b, float py)
{
    const float ty = thumb_top(b, b->aim), tl = thumb_len(b);
    if (b->page_dir < 0 ? py >= ty : py < ty + tl)
        return;                                    /* the thumb has reached the pointer: no more */
    b->aim = clampf(b->aim + (float)b->page_dir * b->view, 0, bar_max(b));
    ask(b, MUI_BAR_PAGE, b->aim);
}

int mui_bars_pointer(float x, float y, int valid, int held, double now)
{
    s_bar_now = now;
    held &= 1;
    const int pressed = held && !s_bar_was_held;
    s_bar_was_held = held;
    for (int i = 0; i < MUI_BARS; i++)             /* the pointer's place for the looks */
        if (s_bars[i])
            s_bars[i]->over = 0;
    mui_bar *b = bar_held();
    if (b) {
        const float py = mui_from_efb_y(y);
        if (!held) {                               /* released: the bar lets go (this frame is still its own) */
            b->grab = 0;
        } else if (valid && b->grab == 1) {        /* the thumb: the list follows the pointer, the grab's place kept */
            const float room = b->y1 - b->y0 - thumb_len(b), mx = bar_max(b);
            const float at = room > 0 ? clampf((py - b->grab_dy - b->y0) / room, 0, 1) * mx : 0;
            ask(b, MUI_BAR_DRAG, at);
        } else if (valid && b->grab == 2 && now >= b->page_at) {   /* the track held: a page every 50 ms */
            page_step(b, py);
            b->page_at = now + 0.05;
        }
        if (valid && bar_under(x, y) == b)
            b->over = 2;
        return 1;
    }
    for (int i = 0; i < MUI_BARS; i++)             /* (a bar not held lets go: its page was left while held) */
        if (s_bars[i] && !bar_live(s_bars[i]))
            s_bars[i]->grab = 0;
    if (!valid)
        return 0;
    b = bar_under(x, y);
    if (!b)
        return 0;
    const float py = mui_from_efb_y(y), ty = thumb_top(b, b->offset), tl = thumb_len(b);
    const int on_thumb = py >= ty && py < ty + tl;
    b->over = on_thumb ? 2 : 1;
    if (!pressed)
        return 0;
    if (on_thumb)
        b->grab = 1, b->grab_dy = py - ty;
    else {                                         /* the track: a page now, more after 0.35 s held */
        b->grab = 2, b->page_dir = py < ty ? -1 : 1, b->aim = b->offset;
        page_step(b, py);
        b->page_at = now + 0.35;
    }
    return 1;
}

int mui_bars_wheel(float x, float y, float turns)
{
    mui_bar *b = turns != 0 ? bar_under(x, y) : NULL;
    if (!b)
        return 0;
    b->asked |= MUI_BAR_WHEEL, b->wheel += turns;
    return 1;
}

/* ==== the chat history ==== */
#define WRAPS 64
static float line_h(float size) { return size * 1.28f; }
static mui_chat_line *at(mui_chat *c, int i) { return &c->line[(c->first + i) % c->cap]; }

void mui_chat_init(mui_chat *c, int capacity)
{
    memset(c, 0, sizeof *c);
    c->cap = capacity > 0 ? capacity : 500;
    c->line = (mui_chat_line *)calloc((size_t)c->cap, sizeof *c->line);
    mui_scroll_init(&c->sc, 40, 1);
}
void mui_chat_free(mui_chat *c)
{
    for (int i = 0; i < c->n; i++)
        free(at(c, i)->name), free(at(c, i)->text), free(at(c, i)->starts);
    free(c->line);
    memset(c, 0, sizeof *c);
}

/* one line's height at the layout's width (its name over it when the sender changed) */
static void lay_one(mui_chat *c, int i)
{
    mui_chat_line *l = at(c, i);
    const mui_chat_line *p = i > 0 ? at(c, i - 1) : 0;
    l->named = !p || strcmp(p->name, l->name) != 0 || p->name_rgba != l->name_rgba;
    int starts[WRAPS];
    l->lines = mui_wrap(MENU_UI, l->text, c->size, c->width, starts, WRAPS);
    free(l->starts);
    l->starts = (int *)malloc(sizeof(int) * (size_t)l->lines);
    if (l->starts)
        memcpy(l->starts, starts, sizeof(int) * (size_t)l->lines);
    else
        l->lines = 0;
    const float lh = line_h(c->size);
    l->h = (float)(l->named + l->lines) * lh + (l->named ? lh * 0.25f : 0);
    l->top = p ? p->top + p->h : 0;
}
static void lay_all(mui_chat *c)
{
    for (int i = 0; i < c->n; i++)
        lay_one(c, i);
}
static float content_h(mui_chat *c) { return c->n ? at(c, c->n - 1)->top + at(c, c->n - 1)->h : 0; }

void mui_chat_add(mui_chat *c, const char *name, uint32_t name_rgba, const char *text)
{
    if (c->n == c->cap) {                          /* the oldest leaves; the view stays on the same lines */
        mui_chat_line *o = at(c, 0);
        const float gone = c->n > 1 ? at(c, 1)->top : 0;
        free(o->name), free(o->text), free(o->starts);
        c->first = (c->first + 1) % c->cap, c->n--;
        if (c->width > 0) {
            lay_all(c);                            /* (the next one may now show its name) */
            if (!c->sc.follow)
                c->sc.offset = fmaxf(0, c->sc.offset - gone), c->sc.target = fmaxf(0, c->sc.target - gone);
        }
    }
    mui_chat_line *l = at(c, c->n++);
    memset(l, 0, sizeof *l);
    l->name = strdup(name ? name : ""), l->text = strdup(text ? text : ""), l->name_rgba = name_rgba;
    if (c->width > 0)
        lay_one(c, c->n - 1), mui_scroll_set_content(&c->sc, content_h(c), c->sc.view);
    if (!c->sc.follow)
        c->newer++;
}

void mui_chat_latest(mui_chat *c)
{
    mui_scroll_to_end(&c->sc);
    c->newer = 0;
}

void mui_chat_update(mui_chat *c, int pad_dir, double dt)
{
    mui_scroll_update(&c->sc, pad_dir, dt);
    if (c->sc.follow)
        c->newer = 0;
}

/* the first line whose bottom is below y (binary search over the running tops) */
static int first_below(mui_chat *c, float y)
{
    int lo = 0, hi = c->n - 1, r = c->n;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        const mui_chat_line *l = at(c, mid);
        if (l->top + l->h > y)
            r = mid, hi = mid - 1;
        else
            lo = mid + 1;
    }
    return r;
}

void mui_chat_draw(mui_chat *c, float x0, float y0, float x1, float y1, float size, double now)
{
    const float pad = size * 0.6f, w = x1 - x0 - 2 * pad - 10;
    if (fabsf(w - c->width) > 0.5f || size != c->size) {
        c->width = w, c->size = size;
        lay_all(c);
    }
    c->sc.line = line_h(size);
    mui_scroll_set_content(&c->sc, content_h(c), y1 - y0 - 2 * pad);
    const float lh = line_h(size), top = y0 + pad - c->sc.offset;
    mui_clip_push(x0, y0 + 2, x1, y1 - 2);
    int drawn = 0;
    for (int i = first_below(c, c->sc.offset); i < c->n; i++) {
        mui_chat_line *l = at(c, i);
        float y = top + l->top;
        if (y > y1)
            break;
        drawn++;
        if (l->named) {
            y += lh * 0.25f;
            mui_text(x0 + pad, y + lh / 2, MENU_UI, l->name, size, l->name_rgba);
            y += lh;
        }
        const int n = l->lines, len = (int)strlen(l->text);   /* (the layout's wraps: nothing measured here) */
        for (int k = 0; k < n; k++, y += lh)
            if (y + lh >= y0 && y <= y1)
                mui_text_n(x0 + pad, y + lh / 2, MENU_UI, l->text + l->starts[k], (k + 1 < n ? l->starts[k + 1] : len) - l->starts[k],
                           size, TC(MENU_WHITE));
    }
    c->drawn_rows = drawn;
    mui_clip_pop();
    mui_scroll_draw_bar(&c->sc, x1 - 8, y0 + pad, y1 - pad, 1);
    /* scrolled up: a LATEST button instead of a pull down (the owner's chat design), a dot on it for lines since */
    if (!c->sc.follow && c->sc.content > c->sc.view) {
        if (c->latest_at <= 0)
            c->latest_at = now;
        const float t = fminf(1.0f, (float)(now - c->latest_at) / 0.15f), bh = size * 1.5f;
        const float bw = mui_text_width(MENU_UI, "LATEST", size * 0.8f) + bh * 1.4f, cx = (x0 + x1) / 2;
        const float by1 = y1 - pad * 0.6f - (1 - t) * bh * 0.5f, by0 = by1 - bh;
        c->latest_box[0] = cx - bw / 2, c->latest_box[1] = by0, c->latest_box[2] = cx + bw / 2, c->latest_box[3] = by1;
        mui_rrect(cx - bw / 2, by0, cx + bw / 2, by1, bh / 2, TC(MENU_WHITE));
        mui_text_align(cx - bh * 0.2f, (by0 + by1) / 2, MENU_UI, "LATEST", size * 0.8f, 2, TC(MENU_BLACK));
        const float ax = cx + bw / 2 - bh * 0.55f, ay = (by0 + by1) / 2, s = bh * 0.14f;   /* a down chevron */
        mui_line(ax - s * 1.3f, ay - s * 0.6f, ax, ay + s * 0.7f, 2.5f, TC(MENU_BLACK));
        mui_line(ax, ay + s * 0.7f, ax + s * 1.3f, ay - s * 0.6f, 2.5f, TC(MENU_BLACK));
        if (c->newer > 0)                             /* new lines since: a dot, never a count */
            mui_rrect(cx + bw / 2 - 6, by0 - 2, cx + bw / 2 + 6, by0 + 10, 6, TC(MENU_ACCENT));
    } else
        c->latest_at = 0, c->latest_box[2] = c->latest_box[0];
}

int mui_chat_pointer(mui_chat *c, float x, float y, int pressed, int held, float wheel, double now)
{
    const float *b = c->latest_box;
    if (pressed && b[2] > b[0] && x >= b[0] && x < b[2] && y >= b[1] && y < b[3]) {
        mui_chat_latest(c);
        return 1;
    }
    if (wheel != 0)
        mui_scroll_wheel(&c->sc, wheel);
    mui_scroll_pointer(&c->sc, y, pressed, held, now);
    return 1;
}
