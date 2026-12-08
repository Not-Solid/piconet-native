/* menu_ui_test.c: the test page of the online screens' pieces (menu_ui.h), MENU_TEXT_TEST=1 only (never shown to
 * players): three fields (a chat line, a racer name, a lobby password), the on-screen keyboard and a chat history of
 * 500 lines (MENU_TEXT_TEST_LINES=N) with a new line every two seconds. The page takes every menu button while it
 * shows. Its clock counts the menu's updates, so a scripted lockstep run repeats. It says what it does on stderr
 * ("mui_test: ..."), which the checks read.
 *
 * Pad: the keyboard while it is open (menu_ui.h); B on an empty field closes it. Closed: L and R choose the field or
 * the list, A opens the keyboard on a field (on the list: back to the latest line), up and down scroll the list.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_gx.h"
#include "menu_ui.h"

enum { F_CHAT, F_NAME, F_PASSWORD, F_LIST, ITEMS };
static struct {
    int on;                  /* -1 not asked yet */
    double now;
    uint64_t frames;
    uint32_t held, was;
    mui_field field[3];
    mui_osk osk;
    mui_chat chat;
    int item;
    double next_line;
    int added;
    char sent[MUI_FIELD_BYTES + 16];
    char said[3][MUI_FIELD_BYTES];
    double draw_us;
    int draw_n, draw_max_rows;
    double draw_max_us;
    float px, py, wheel;
    int pvalid, pheld, pwas;
} T = {.on = -1};

static const char *const s_names[] = {"Sable", "Arto", "Okafor", "Hollis", "Tamsin", "ricepaper", "vexo", "Daley",
                                      "Ingrid K", "Pomelo", "Wren", "Brisk", "Dez", "Pell", "Zo\xC3\xAB", "\xC3\x98rjan"};
static const uint32_t s_colour[] = {0xFF6B5BFFu, 0xFF9A3DFFu, 0xFFB347FFu, 0xFF5E7AFFu, 0xFF7BD8FFu, 0x5B9DFFFFu,
                                    0xB57BFFFFu, 0x4FD6E8FFu, 0x9BE15DFFu, 0xFFD84DFFu};
static const char *const s_words[] = {
    "gg", "nope", "that last corner is evil", "rematch on this one", "who took the bag course", "knockout next pls", "lol",
    "\xC3\x87" "a roule, \xC3\xA0 toi !", "Gr\xC3\xBC\xC3\x9F" "e aus K\xC3\xB6ln", "\xC2\xBFQui\xC3\xA9n gana la pr\xC3\xB3xima?",
    "\xC5\x81\xC3\xB3" "d\xC5\xBA pozdrawia", "S\xC3\xA3o Paulo na \xC3\xA1rea", "\xE3\x82\x88\xE3\x82\x8D\xE3\x81\x97\xE3\x81\x8F (Japanese)",
    "\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 (Cyrillic)",
    "the boost pad before the jump is worth it if you hold the line through the second turn and skip the dash plate, "
    "otherwise you lose a tenth to the wall on landing and the pack behind catches you on the straight",
    "mines respawn is on here", "one more", "brb", "\xE2\x80\x9C" "quotes\xE2\x80\x9D and \xE2\x80\x93 dashes \xE2\x80\xA6 \xE2\x82\xAC 5"};

static uint32_t rnd(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return *s >> 8;
}

static void start(void)
{
    const char *e = getenv("MENU_TEXT_TEST");
    T.on = e && *e && *e != '0';
    if (!T.on)
        return;
    mui_field_init(&T.field[F_CHAT], MUI_FIELD_CHAT, MUI_CHAT_MAX, "Say something");
    mui_field_init(&T.field[F_NAME], MUI_FIELD_NAME, MUI_NAME_MAX, "Racer name");
    mui_field_init(&T.field[F_PASSWORD], MUI_FIELD_PASSWORD, MUI_PASSWORD_MAX, "Password");
    const char *ln = getenv("MENU_TEXT_TEST_LINES");
    const int lines = ln ? atoi(ln) : 500;
    mui_chat_init(&T.chat, lines > 0 ? lines + 64 : 564);
    uint32_t seed = 7;
    for (int i = 0; i < lines; i++) {
        const int who = (int)(rnd(&seed) % (sizeof s_names / sizeof s_names[0]));
        const char *w = s_words[rnd(&seed) % (sizeof s_words / sizeof s_words[0])];
        char t[400];
        if (i % 50 == 0)
            snprintf(t, sizeof t, "line %d: %s", i + 1, w);
        else
            snprintf(t, sizeof t, "%s", w);
        mui_chat_add(&T.chat, s_names[who], s_colour[who % 10], t);
    }
    T.item = F_CHAT;
    mui_focus(&T.field[F_CHAT]);
    mui_osk_open(&T.osk, 0);
    T.next_line = 2.0;
    fprintf(stderr, "mui_test: the test page is on (MENU_TEXT_TEST): %d chat lines\n", lines);
}

int mui_test_on(void)
{
    if (T.on < 0)
        start();
    return T.on;
}

void mui_test_buttons(uint32_t held) { T.held = held; }

void menu_ui_pointer(float x, float y, int valid, int held, float wheel)
{
    if (mui_test_on())
        mui_test_pointer(x, y, valid, held, wheel);
    else
        mo_pointer(x, y, valid, held, wheel);   /* the chat sidebar's (menu_online.c) */
}
void mui_test_pointer(float x, float y, int valid, int held, float wheel)
{
    T.px = x, T.py = y, T.pvalid = valid, T.pheld = held, T.wheel += wheel;
}

static void focus(int item)
{
    if (item == T.item)
        return;
    T.item = item;
    mui_focus(item < F_LIST ? &T.field[item] : NULL);
    if (item == F_LIST)
        mui_osk_close(&T.osk);
    fprintf(stderr, "mui_test: frame %llu: focus %s\n", (unsigned long long)T.frames,
            item == F_CHAT ? "chat" : item == F_NAME ? "name" : item == F_PASSWORD ? "password" : "list");
}

static void field_events(void)
{
    for (int i = 0; i < 3; i++) {
        mui_field *f = &T.field[i];
        const int e = mui_field_take(f);
        if (e == MUI_SENT && i == F_CHAT) {
            char t[MUI_FIELD_BYTES];
            mui_field_trimmed(f, t);
            if (t[0]) {
                mui_chat_add(&T.chat, "YOU", 0xFFFFFFFFu, t);
                mui_chat_latest(&T.chat);
                snprintf(T.sent, sizeof T.sent, "%s", t);
                fprintf(stderr, "mui_test: frame %llu: sent \"%s\" (%d units)\n", (unsigned long long)T.frames, t, mui_field_units(f));
            }
            mui_field_set(f, "");
        } else if (e == MUI_SENT)
            fprintf(stderr, "mui_test: frame %llu: %s done: \"%s\"\n", (unsigned long long)T.frames, i == F_NAME ? "name" : "password",
                    f->text);
        else if ((e == MUI_TAB || e == MUI_TAB_BACK) && i == T.item) {
            focus((T.item + (e == MUI_TAB ? 1 : ITEMS - 1)) % ITEMS);
            if (T.item < F_LIST)
                mui_focus(&T.field[T.item]);
        } else if (e == MUI_PAGE_UP || e == MUI_PAGE_DOWN) {
            mui_scroll_page(&T.chat.sc, e == MUI_PAGE_UP ? -1 : 1);
            fprintf(stderr, "mui_test: frame %llu: page %s; list offset %.0f of %.0f, more below %d\n", (unsigned long long)T.frames,
                    e == MUI_PAGE_UP ? "up" : "down", T.chat.sc.target, T.chat.sc.content - T.chat.sc.view, mui_scroll_more_below(&T.chat.sc));
        } else if (e == MUI_CANCEL) {
            mui_osk_close(&T.osk);
            fprintf(stderr, "mui_test: frame %llu: left the %s field\n", (unsigned long long)T.frames, i == F_CHAT ? "chat" : i == F_NAME ? "name" : "password");
            if (i == T.item)
                focus(F_LIST);
        }
        if (strcmp(T.said[i], f->text) != 0) {
            snprintf(T.said[i], sizeof T.said[i], "%s", f->text);
            fprintf(stderr, "mui_test: frame %llu: %s field \"%s\" (%d units, caret %d)\n", (unsigned long long)T.frames,
                    i == F_CHAT ? "chat" : i == F_NAME ? "name" : "password", f->text, mui_field_units(f), f->caret);
        }
    }
}

void mui_test_update(double seconds)
{
    if (!mui_test_on())
        return;
    T.now += seconds, T.frames++;
    const uint32_t pressed = T.held & ~T.was;
    T.was = T.held;
    int pad_dir = 0;
    mui_field *f = T.item < F_LIST ? &T.field[T.item] : NULL;
    if (T.osk.open && f)
        mui_osk_input(&T.osk, f, T.held, pressed, T.now);
    else if (f && (pressed & MENU_BTN_BACK))
        f->event = MUI_CANCEL;                     /* (the keyboard closed: B again leaves the field) */
    else {
        if (pressed & MENU_BTN_L)
            focus((T.item + ITEMS - 1) % ITEMS);
        if (pressed & MENU_BTN_R)
            focus((T.item + 1) % ITEMS);
        if ((pressed & MENU_BTN_OK) && T.item < F_LIST)
            mui_osk_open(&T.osk, T.now);
        else if ((pressed & MENU_BTN_OK) && T.item == F_LIST)
            mui_chat_latest(&T.chat);
        if (T.item == F_LIST)
            pad_dir = (T.held & MENU_BTN_UP) ? -1 : (T.held & MENU_BTN_DOWN) ? 1 : 0;
    }
    field_events();
    /* a new line every two seconds (the list follows unless it was scrolled up) */
    if (T.now >= T.next_line) {
        char t[64];
        snprintf(t, sizeof t, "new line %d", ++T.added);
        mui_chat_add(&T.chat, "Pomelo", s_colour[9], t);
        T.next_line += 2.0;
    }
    mui_chat_update(&T.chat, pad_dir, seconds);
    /* the pointer (EFB pixels, in the last drawing's frame) */
    if (T.pvalid || T.pwas) {
        const float x = mui_from_efb_x(T.px), y = mui_from_efb_y(T.py);
        const int pr = T.pheld & ~T.pwas & 1, held = T.pheld & 1;
        const float *cb = T.chat.latest_box;
        const int over_chat = x >= 1180 && x < mui_width() - 72 && y >= 150 && y < 1000;
        (void)cb;
        for (int i = 0; i < 3; i++)
            if (mui_field_pointer(&T.field[i], x, y, pr, held && T.item == i, T.now) && pr) {
                focus(i);
            }
        if (T.osk.open && f)
            mui_osk_pointer(&T.osk, f, x, y, pr, T.now);
        if (over_chat || T.chat.sc.dragging)
            mui_chat_pointer(&T.chat, x, y, pr && over_chat, held, over_chat ? T.wheel : 0, T.now);
        if (pr || T.wheel != 0)
            fprintf(stderr, "mui_test: frame %llu: pointer %.0f %.0f%s wheel %.1f; list offset %.0f of %.0f%s\n",
                    (unsigned long long)T.frames, x, y, pr ? " pressed" : "", T.wheel, T.chat.sc.target,
                    T.chat.sc.content - T.chat.sc.view, T.chat.sc.follow ? " (following)" : "");
        T.pwas = T.pheld & 1;
    }
    T.wheel = 0;
    field_events();
}

static double now_us(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1e6 + (double)ts.tv_nsec / 1e3;
}

/* a roster in a turned plane (8 degrees), cut on the CPU in the plane's own units (mui_plane_*): 30 rows through a
 * window of six, scrolling on its own, the rows fading over 16 units at the window's edges */
static void roster(double now)
{
    const float X0 = 880, Y0 = 600, a = -8.0f * 3.14159265f / 180.0f, row = 44, shown = 6;
    const float ux = mui_efb_x(1), uy = mui_efb_y(1);
    mtx34 m = {{{ux * cosf(a), ux * sinf(a), 0, ux * X0}, {uy * sinf(a), -uy * cosf(a), 0, uy * Y0}, {0, 0, 0, -0.5f}}};
    menu_gx_load_mtx(&m);
    const float h = row * shown, off = (float)(0.5 - 0.5 * cos(now * 0.7)) * (30 * row - h);
    mui_plane_rect(-12, -h - 12, 260, 12, 0x000000B0u);   /* (its window, unclipped) */
    mui_plane p = {{-12, -h, 260, 0}, 16, 1};
    p.px_per_unit = (float)menu_gx_efb_width() * 2.0f / mui_width();
    mui_plane_set(&p);
    for (int i = 0; i < 30; i++) {
        const float y = -(float)i * row - row / 2 + off;
        if (y > row || y < -h - row)
            continue;                              /* (only the rows near the window: the rest cost nothing) */
        char t[48];
        snprintf(t, sizeof t, "%d  %s", i + 1, s_names[i % 16]);
        if (i == 2)                                /* (the display face holds capitals only) */
            for (char *c = t; *c; c++)
                *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
        if (i == 2)
            mui_plane_rect(-6, y - row / 2 + 3, 254, y + row / 2 - 3, TC(MENU_ACCENT));
        mui_plane_text(4, y, i == 2 ? MENU_DISPLAY : MENU_UI, t, 30, i == 2 ? TC(MENU_BLACK) : TC(MENU_WHITE));
    }
    mui_plane none = {{0, 0, 0, 0}, 0, 0};
    mui_plane_set(&none);
    mtx34 id;
    m34_identity(&id);
    menu_gx_load_mtx(&id);
}

void mui_test_draw(float aspect, uint32_t picture_width)
{
    if (!mui_test_on() || menu_gx_mask_pass)
        return;
    const float W = mui_frame(aspect, picture_width);
    mui_rect(0, 0, W, 1080, 0x000000B0u);
    mui_text(72, 78, MENU_DISPLAY, "TEXT ENTRY", 60, TC(MENU_WHITE));
    mui_text(72, 118, MENU_UI, "Test page (MENU_TEXT_TEST), never shown to players", 22, TC(MENU_FAINT));
    static const char *const label[3] = {"CHAT", "RACER NAME", "LOBBY PASSWORD"};
    for (int i = 0; i < 3; i++) {
        const float y = 168 + (float)i * 104;
        mui_text(72, y, MENU_UI, label[i], 22, T.item == i ? TC(MENU_WHITE) : TC(MENU_DIM));
        mui_field_draw(&T.field[i], 72, y + 18, 1008, y + 74, 30, T.item == i, T.now);
    }
    mui_text(72, 494, MENU_UI, T.sent[0] ? "Last sent:" : "Nothing sent yet", 22, TC(MENU_FAINT));
    if (T.sent[0]) {
        mui_clip_push(190, 470, 1008, 520);
        mui_text(190, 494, MENU_UI, T.sent, 22, TC(MENU_DIM));
        mui_clip_pop();
    }
    if (T.item < F_LIST)
        mui_osk_draw(&T.osk, &T.field[T.item], 72, 530, 760, T.now);
    if (!T.osk.open) {
        mui_text(72, 560, MENU_UI, "L R  field or list     A  keyboard     up/down  scroll the list", 22, TC(MENU_DIM));
    }
    roster(T.now);
    /* the chat history: only its visible rows drawn (timed) */
    const float cx0 = 1180, cx1 = W - 72;
    mui_text(cx0, 118, MENU_DISPLAY, "LOBBY", 40, T.item == F_LIST ? TC(MENU_WHITE) : TC(MENU_DIM));
    mui_rrect(cx0, 150, cx1, 1000, 10, 0x000000C8u);
    if (T.item == F_LIST)
        mui_outline(cx0, 150, cx1, 1000, 2, TC(MENU_ACCENT));
    const double t0 = now_us();
    mui_chat_draw(&T.chat, cx0, 150, cx1, 1000, 28, T.now);
    const double us = now_us() - t0;
    T.draw_us += us, T.draw_n++;
    if (us > T.draw_max_us)
        T.draw_max_us = us;
    if (T.chat.drawn_rows > T.draw_max_rows)
        T.draw_max_rows = T.chat.drawn_rows;
    char st[160];
    snprintf(st, sizeof st, "%d lines, %d drawn, %.0f us", T.chat.n, T.chat.drawn_rows, us);
    mui_text(cx0, 1030, MENU_UI, st, 20, TC(MENU_OFF));
    if (T.draw_n == 120) {
        fprintf(stderr, "mui_test: frame %llu: chat %d lines, at most %d drawn; its drawing %.0f us a frame on average, %.0f at most"
                        " (120 frames); list offset %.0f of %.0f%s\n",
                (unsigned long long)T.frames, T.chat.n, T.draw_max_rows, T.draw_us / T.draw_n, T.draw_max_us, T.chat.sc.offset,
                T.chat.sc.content - T.chat.sc.view, T.chat.sc.follow ? " (following)" : "");
        T.draw_us = 0, T.draw_n = 0, T.draw_max_us = 0, T.draw_max_rows = 0;
    }
}
