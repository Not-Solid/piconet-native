/* check_more.c: the second half of check.c: the controller helper's capture (capture_helper.tsv), the GameCube adapter
 * over a fake HID layer (adapter_io.tsv, adapter_reports.tsv: the real app_input_adapter.c and its thread, no USB), and
 * the serial words (padstatus.tsv: app_pad_words.c). check.c's fakes (devices, inputs, app_say) are used here too.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_input_int.h"
#include "app_pad_words.h"

/* check.c's */
void check_begin(void);
void check_row(int ok, const char *fmt, ...);
void check_end(const char *file);
FILE *check_open(const char *name);
void check_reset_inputs(void);
void check_devices(int with_stick);
void check_button(int b, int on);
void check_axis(int a, int v);
void check_key(int code, int on);
int check_said_count(void);
const char *check_said(int i);

static void sleep_ms(int ms)
{
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

/* ---- capture_helper.tsv: 19 scripted cases in a row (a capture left running ends at the next one's start) ----
 * Each case's script is its row's words. The helper's clock here is 50 ms a read: ASSUMED (the measured session's
 * clock is not in the file; with 50 ms the 500 ms wait ends at read 11, as measured). Script lengths: 8 reads, 10 and
 * 12 where the row names a later read; the 100 ms case's script is shorter than the 500 ms the helper waits at least */
#define TICK_MS 50
static char s_lines[8][512];
static int s_line_tick[8], s_lines_n, s_tick;
static void say_line(int id, const char *device, const char *input, const char *expr)
{
    if (s_lines_n >= 8)
        return;
    char in[128], ex[128];
    if (input)
        snprintf(in, sizeof in, "\"%s\"", input);
    else
        snprintf(in, sizeof in, "null");
    if (expr)
        snprintf(ex, sizeof ex, "\"%s\"", expr);
    else
        snprintf(ex, sizeof ex, "null");
    snprintf(s_lines[s_lines_n], sizeof s_lines[0], "{\"is\":\"captured\",\"id\":%d,\"device\":\"%s\",\"input\":%s,\"expression\":%s}",
             id, device, in, ex);
    s_line_tick[s_lines_n++] = s_tick;
}
typedef struct { int tick, kind, which, value; } act;   /* kind 0 a pad button, 1 a pad axis, 2 a key */
static const struct {
    const char *device;
    int ms, ticks;
    act a[6];
} s_cases[19] = {
    {"SDL/0/Fake Pad", 5000, 8, {{3, 0, SDL_GAMEPAD_BUTTON_EAST, 1}, {-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 5000, 10, {{0, 0, SDL_GAMEPAD_BUTTON_SOUTH, 1}, {2, 0, SDL_GAMEPAD_BUTTON_SOUTH, 0},
                                  {4, 0, SDL_GAMEPAD_BUTTON_SOUTH, 1}, {7, 0, SDL_GAMEPAD_BUTTON_NORTH, 1}, {-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 5000, 8, {{1, 1, SDL_GAMEPAD_AXIS_LEFTX, -16000}, {3, 1, SDL_GAMEPAD_AXIS_LEFTX, -18000},
                                 {5, 1, SDL_GAMEPAD_AXIS_LEFTX, -18100}, {-1, 0, 0, 0}}},
    /* (the row names no read for it: the measured one) */
    {"SDL/0/Fake Pad", 5000, 8, {{2, 1, SDL_GAMEPAD_AXIS_LEFTY, 30000}, {-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 5000, 8, {{0, 1, SDL_GAMEPAD_AXIS_LEFTY, -30000}, {2, 1, SDL_GAMEPAD_AXIS_LEFTY, 30000}, {-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 5000, 8, {{1, 1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 18000}, {3, 1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 18100},
                                 {-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 5000, 8, {{0, 1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 5000}, {2, 1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 23000},
                                 {4, 1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 23200}, {-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 5000, 8, {{2, 0, SDL_GAMEPAD_BUTTON_EAST, 1}, {2, 0, SDL_GAMEPAD_BUTTON_SOUTH, 1}, {-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 5000, 8, {{2, 0, SDL_GAMEPAD_BUTTON_START, 1}, {2, 1, SDL_GAMEPAD_AXIS_RIGHTX, 32767}, {-1, 0, 0, 0}}},
    {"DInput/0/Keyboard Mouse", 5000, 8, {{1, 2, 0x2A, 1}, {-1, 0, 0, 0}}},   /* LSHIFT */
    {"DInput/0/Keyboard Mouse", 5000, 8, {{1, 2, 0x9D, 1}, {-1, 0, 0, 0}}},   /* RCONTROL */
    {"DInput/0/Keyboard Mouse", 5000, 8, {{1, 2, 0x1C, 1}, {-1, 0, 0, 0}}},   /* RETURN */
    {"DInput/0/Keyboard Mouse", 5000, 8, {{1, 2, 0x02, 1}, {-1, 0, 0, 0}}},   /* 1 */
    {"DInput/0/Keyboard Mouse", 5000, 8, {{1, 2, 0x3F, 1}, {-1, 0, 0, 0}}},   /* F5 */
    {"DInput/0/Keyboard Mouse", 5000, 8, {{1, 2, 0x1E, 1}, {-1, 0, 0, 0}}},   /* A */
    {"SDL/0/Fake Stick", 5000, 8, {{-1, 0, 0, 0}}},
    {"SDL/0/Gone", 5000, 8, {{-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 500, 12, {{-1, 0, 0, 0}}},
    {"SDL/0/Fake Pad", 100, 8, {{-1, 0, 0, 0}}}};
static void apply(int c, int tick)
{
    for (int i = 0; i < 6 && s_cases[c].a[i].tick >= 0; i++) {
        const act *a = &s_cases[c].a[i];
        if (a->tick != tick)
            continue;
        if (a->kind == 0)
            check_button(a->which, a->value);
        else if (a->kind == 1)
            check_axis(a->which, a->value);
        else
            check_key(a->which, a->value);
    }
}
static void capture_helper(void)
{
    FILE *f = check_open("capture_helper.tsv");
    if (!f)
        return;
    char line[1024], want[8][512];
    int want_n = 0, c = 0;
    static app_input_hcap cap;
    check_begin();
    check_devices(1);
    while (fgets(line, sizeof line, f) && c < 19) {
        if (line[0] == '#')
            continue;
        line[strcspn(line, "\n")] = 0;
        if (line[0] == '{') {   /* a line said during the case whose row follows */
            if (want_n < 8)
                snprintf(want[want_n++], sizeof want[0], "%s", line);
            continue;
        }
        const char *at = strstr(line, "said at tick ");
        if (!at)
            continue;
        const int said_at = atoi(at + 13);
        check_reset_inputs();
        s_lines_n = 0, s_tick = 0;
        apply(c, 0);   /* the inputs as the capture starts */
        const int was_on = cap.on;
        app_input_hcap_start(&cap, s_cases[c].device, s_cases[c].ms, 15000, 7, 0, say_line);
        const int previous = was_on && s_lines_n ? 1 : 0;   /* the line that ended the one before */
        for (s_tick = 1; s_tick <= s_cases[c].ticks; s_tick++) {
            apply(c, s_tick);
            app_input_hcap_tick(&cap, (double)s_tick * TICK_MS, say_line);
        }
        int ok = s_lines_n == want_n;
        for (int i = 0; ok && i < want_n; i++)
            ok = !strcmp(s_lines[i], want[i]);
        const int own_tick = s_lines_n > previous ? s_line_tick[previous] : -1;
        check_row(ok && own_tick == said_at, "case %d (%s): %d lines (%s), said at %d; measured %d lines (%s), said at %d", c,
                  line, s_lines_n, s_lines_n ? s_lines[s_lines_n - 1] : "", own_tick, want_n, want_n ? want[want_n - 1] : "",
                  said_at);
        want_n = 0, c++;
    }
    fclose(f);
    check_reset_inputs();
    check_end("capture_helper.tsv");
}

/* ---- the adapter over a fake HID layer ---- */
#define FAKE_DEV ((SDL_hid_device *)0x5)
static unsigned char s_queue[16][64];
static int s_queue_len[16], s_queue_n, s_queue_at;
static char s_writes[32][64];
static int s_writes_n, s_closes;
static pthread_mutex_t s_hid_mx = PTHREAD_MUTEX_INITIALIZER;
static SDL_hid_device_info s_info;
static SDL_hid_device_info *hid_enumerate(unsigned short v, unsigned short p) { (void)v, (void)p; return &s_info; }
static void hid_free_enumeration(SDL_hid_device_info *i) { (void)i; }
static SDL_hid_device *hid_open(unsigned short v, unsigned short p, const wchar_t *s)
{
    (void)s;
    return v == 0x057e && p == 0x0337 ? FAKE_DEV : NULL;
}
static int hid_close(SDL_hid_device *d)
{
    (void)d;
    pthread_mutex_lock(&s_hid_mx);
    s_closes++;
    pthread_mutex_unlock(&s_hid_mx);
    return 0;
}
static int hid_write(SDL_hid_device *d, const unsigned char *b, size_t n)
{
    (void)d;
    pthread_mutex_lock(&s_hid_mx);
    if (s_writes_n < 32) {
        char *o = s_writes[s_writes_n++];
        o[0] = 0;
        for (size_t i = 0; i < n && i < 30; i++)
            sprintf(o + 2 * i, "%02x", b[i]);
    }
    pthread_mutex_unlock(&s_hid_mx);
    return (int)n;
}
static int hid_read_timeout(SDL_hid_device *d, unsigned char *b, size_t size, int ms)
{
    (void)d, (void)ms;
    if (s_queue_at >= s_queue_n)
        return 0;
    const int n = s_queue_len[s_queue_at];
    memcpy(b, s_queue[s_queue_at++], (size_t)n < size ? (size_t)n : size);
    return n;
}
static const char *get_error(void) { return "fake"; }
static SDL_hid_device_info s_dev_info;
static SDL_hid_device_info *get_device_info(SDL_hid_device *d) { (void)d; return &s_dev_info; }
static void queue(const unsigned char *r, int n)
{
    if (s_queue_n < 16)
        memcpy(s_queue[s_queue_n], r, (size_t)n), s_queue_len[s_queue_n++] = n;
}
static void queue_hex(const char *hex)
{
    unsigned char r[64];
    int n = 0;
    for (; hex[2 * n] && hex[2 * n + 1] && n < 64; n++)
        sscanf(hex + 2 * n, "%2hhx", &r[n]);
    queue(r, n);
}
static void poll_queued(void)
{
    app_input_adapter_poll(1);
    s_queue_n = s_queue_at = 0;
}
static int writes_now(void)
{
    pthread_mutex_lock(&s_hid_mx);
    const int n = s_writes_n;
    pthread_mutex_unlock(&s_hid_mx);
    return n;
}
static int open_adapter(void)
{
    for (int i = 0; i < 2000 && !app_input_adapter_open(); i++)
        app_input_adapter_poll(1), sleep_ms(1);
    return app_input_adapter_open();
}
static void read_text(int chan, char *out, size_t size)
{
    app_gcpad g;
    app_input_adapter_input(chan, &g);
    snprintf(out, size, "%04X %02X %02X %02X %02X %02X %02X %02X %02X %d", g.button, g.stick_x, g.stick_y, g.substick_x,
             g.substick_y, g.trigger_l, g.trigger_r, g.analog_a, g.analog_b, g.connected);
}
static void fake_hid(void)
{
    app_input_sdl *f = &app_input_sdl_fns;
    f->hid_enumerate = hid_enumerate, f->hid_free_enumeration = hid_free_enumeration, f->hid_open = hid_open;
    f->hid_close = hid_close, f->hid_write = hid_write, f->hid_read_timeout = hid_read_timeout, f->GetError = get_error;
    f->hid_get_device_info = get_device_info;
}
/* a 37-byte report: channel 1 wired with buttons byte b1 and its sticks as given; the session's other channels
 * (not in the file, read from its writes): 2 wireless (its motor never written), 3 and 4 wired */
static void session_report(unsigned char *r, uint8_t first, uint8_t b1, uint8_t stick)
{
    memset(r, 0, 37);
    r[0] = first;
    for (int c = 0; c < 4; c++) {
        uint8_t *ch = r + 1 + 9 * c;
        ch[0] = c == 1 ? 0x20 : 0x10;
        if (c)
            ch[3] = ch[4] = ch[5] = ch[6] = 0x80;
    }
    r[2] = b1;
    r[4] = r[5] = r[6] = r[7] = stick;
}

static void adapter_io(void)
{
    FILE *f = check_open("adapter_io.tsv");
    if (!f)
        return;
    check_begin();
    s_writes_n = s_closes = 0;
    const int opened = open_adapter();
    for (int i = 0; i < 200 && writes_now() < 1; i++)   /* (the start byte: the thread's) */
        sleep_ms(1);
    char line[512];
    int ask_i = 0, said_counts = 0;
    static const struct { int chan, on, allowed; } asks[9] = {{0, 1, 1}, {0, 1, 1}, {1, 1, 1}, {2, 1, 1}, {3, 1, 0},
                                                             {3, 1, 1}, {0, 0, 1}, {2, 0, 1}, {3, 0, 1}};
    char expect_writes[32][64];
    int expect_n = 0, closes = -1, good = -1, bad = -1;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#')
            continue;
        line[strcspn(line, "\n")] = 0;
        char *t = strchr(line, '\t');
        if (!t)
            continue;
        *t++ = 0;
        if (!strcmp(line, "opened"))
            check_row(opened == atoi(t), "opened %d, measured %s", opened, t);
        else if (!strcmp(line, "read")) {
            /* "short(10), first byte 0x22 (A), good (A), good (B, sticks 0x80), 40 bytes (X)" */
            unsigned char r[40];
            session_report(r, 0x21, 0x01, 0);
            queue(r, 10);
            session_report(r, 0x22, 0x01, 0);
            queue(r, 37);
            session_report(r, 0x21, 0x01, 0);
            queue(r, 37);
            session_report(r, 0x21, 0x02, 0x80);
            queue(r, 37);
            memset(r, 0, sizeof r), session_report(r, 0x21, 0x04, 0);
            queue(r, 40);
            poll_queued();
            char got[128];
            read_text(0, got, sizeof got);
            char *want = t, *counts = NULL;
            char *tab = strchr(want, '\t');   /* the description, the read, the counts */
            if (tab)
                want = tab + 1, tab = strchr(want, '\t');
            if (tab)
                *tab = 0, counts = tab + 1;
            check_row(!strcmp(got, want), "the read: %s, measured %s", got, want);
            if (counts && sscanf(counts, "bad reports counted %d, good %d", &bad, &good) == 2)
                said_counts = 1;
        } else if (!strcmp(line, "ask") && ask_i < 9) {
            const int before = writes_now();
            app_input_adapter_output(asks[ask_i].chan, asks[ask_i].on, asks[ask_i].allowed);
            for (int i = 0; i < 50 && writes_now() == before; i++)   /* (the thread's write, when one is due) */
                sleep_ms(1);
            ask_i++;
        } else if (!strcmp(line, "write") && expect_n < 32)
            snprintf(expect_writes[expect_n++], sizeof expect_writes[0], "%s", t);
        else if (!strcmp(line, "closes"))
            closes = atoi(t);
    }
    fclose(f);
    const int said = check_said_count();
    app_input_adapter_close();
    int payloads = -1, unread = -1;   /* the close's line: "N payloads, M not read" */
    for (int i = said; i < check_said_count(); i++)
        if (sscanf(check_said(i), "input: the GameCube adapter closed (%d payloads, %d not read)", &payloads, &unread) == 2)
            break;
    check_row(said_counts && payloads == good && unread == bad, "reports: %d good, %d not read; measured %d, %d", payloads,
              unread, good, bad);
    for (int i = 0; i < expect_n || i < s_writes_n; i++)
        check_row(i < expect_n && i < s_writes_n && !strcasecmp(s_writes[i], expect_writes[i]), "write %d: %s, measured %s", i,
                  i < s_writes_n ? s_writes[i] : "(none)", i < expect_n ? expect_writes[i] : "(none)");
    check_row(s_closes == closes, "closes %d, measured %d", s_closes, closes);
    check_end("adapter_io.tsv");
}

static void adapter_reports(void)
{
    FILE *f = check_open("adapter_reports.tsv");
    if (!f)
        return;
    check_begin();
    const int opened = open_adapter();
    char line[4096];
    static const char empty[] = "21000000000000000000000000000000000000000000000000000000000000000000000000";
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#')
            continue;
        line[strcspn(line, "\n")] = 0;
        char *col[8];
        int n = 0;
        for (char *p = line; p && n < 8;) {
            col[n++] = p;
            p = strchr(p, '\t');
            if (p)
                *p++ = 0;
        }
        if (n < 6)
            continue;
        /* from no controller: a 'reset' row, and (inferred from the file) a section's first row, "seq step 0" and
         * "random 0": there a channel wireless before and wired now (or the other way) asks for its origin, as a new
         * one does, while the same change inside a section never does (1,128 times) */
        const size_t len = strlen(col[0]);
        if (!strncmp(col[0], "reset", 5) || (len > 2 && !strcmp(col[0] + len - 2, " 0"))) {
            queue_hex(empty);
            poll_queued();
        }
        queue_hex(col[1]);
        poll_queued();
        for (int c = 0; c < 4; c++) {
            char a[64], b[64], got[256];
            read_text(c, a, sizeof a);
            read_text(c, b, sizeof b);
            snprintf(got, sizeof got, "%d %04X | %s | %s", app_input_adapter_connected(c), app_input_adapter_buttons(c), a, b);
            check_row(opened && !strcmp(got, col[2 + c]), "%s channel %d: %s, measured %s", col[0], c + 1, got, col[2 + c]);
        }
    }
    fclose(f);
    app_input_adapter_close();
    check_end("adapter_reports.tsv");
}

/* ---- the adapter's read counted (not a vector file: the coordinator's ask of 2026-12-06): the line's numbers for a
 * known pattern. (1) Through the real read over the fake HID layer: two reports a poll for ten polls, then none for
 * five, then one malformed and one good; the close line's totals. The open's own poll (the one that takes the device)
 * reads nothing: counted, so 17 polls, 6 with none. (2) The 10-second line's words with a clock of the test's own. ---- */
static void adapter_stats(void)
{
    check_begin();
    s_dev_info.path = (char *)"\\\\?\\HID#VID_057E&PID_0337#7&1a2b3c4d&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}";
    const int opened = open_adapter();
    check_row(opened, "the adapter opened over the fake HID layer");
    unsigned char r[37];
    for (int i = 0; i < 10; i++) {
        session_report(r, 0x21, 0x01, 0x80), queue(r, 37), queue(r, 37);
        poll_queued();
    }
    for (int i = 0; i < 5; i++)
        poll_queued();
    session_report(r, 0x21, 0x01, 0x80), queue(r, 10), queue(r, 37);
    poll_queued();
    const int said = check_said_count();
    app_input_adapter_close();
    const char *line = NULL;
    for (int i = said; i < check_said_count(); i++)
        if (strstr(check_said(i), "adapter closed"))
            line = check_said(i);
    unsigned long long reports = 0, polls = 0, none = 0, one = 0, two = 0, more = 0, longest = 0, bad = 0;
    char way[96] = "";
    const char *w = line ? strstr(line, "while it was open: ") : NULL;
    const int n = w ? sscanf(w, "while it was open: %*f reports a second (%llu in %*f s); of %llu polls %llu found no new "
                             "report (the pad state repeated), %llu exactly one, %llu two, %llu more than two; the longest "
                             "run with no new report %llu polls; %llu reports refused as malformed; opened through %95[^\n]",
                             &reports, &polls, &none, &one, &two, &more, &longest, &bad, way) : 0;
    check_row(n == 9 && reports == 21 && polls == 17 && none == 6 && one == 1 && two == 10 && more == 0 && longest == 5 &&
                  bad == 1 && !strcmp(way, "Windows' own HID driver"),
              "the close line: %s", line ? line : "(none)");
    /* the 10-second line with the test's clock: the same pattern from 0 s, said at 10 s; then three in one poll */
    app_adapter_stats st = {0};
    for (int i = 0; i < 10; i++)
        app_adapter_stats_poll(&st, 2, 0);
    for (int i = 0; i < 5; i++)
        app_adapter_stats_poll(&st, 0, 0);
    app_adapter_stats_poll(&st, 3, 2);
    char text[512];
    app_adapter_stats_text(&st, 10.0, app_adapter_way("1-4:1.0"), text, sizeof text);
    static const char want[] = "2.3 reports a second (23 in 10.0 s); of 16 polls 5 found no new report (the pad state "
                               "repeated), 0 exactly one, 10 two, 1 more than two; the longest run with no new report 5 "
                               "polls; 2 reports refused as malformed; opened through the generic USB driver (WinUSB or "
                               "libusb, installed for other programs)";
    check_row(!strcmp(text, want), "the 10-second line: %s", text);
    check_row(!strcmp(app_adapter_way(NULL), "unknown") && !strcmp(app_adapter_way("/dev/hidraw3"), "Linux's hidraw driver") &&
                  !strcmp(app_adapter_way("something else"), "unknown"),
              "the driver words");
    s_dev_info.path = NULL;
    check_end("(the adapter's read counted)");
}

/* ---- padstatus.tsv: a status -> the 12 bytes, as app_pad_status makes them for a port the game owns whole outside a
 * race (app_pad.c: the SDK's read; an origin asked for taken again with a transfer error; PAD_USE_ORIGIN off) ---- */
static void padstatus(void)
{
    FILE *f = check_open("padstatus.tsv");
    if (!f)
        return;
    char line[512];
    app_pad_sdk sdk;
    memset(&sdk, 0, sizeof sdk);
    check_begin();
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#')
            continue;
        char c[128], want[32];
        unsigned mode, b, v[8];
        int conn;
        if (sscanf(line, "%127[^\t]\t%x\t%x %x %x %x %x %x %x %x %x %d\t%31s", c, &mode, &b, &v[0], &v[1], &v[2], &v[3], &v[4],
                   &v[5], &v[6], &v[7], &conn, want) != 13)
            continue;
        if (!strncmp(c, "fresh", 5))
            memset(&sdk, 0, sizeof sdk);
        app_gcpad g = {(uint16_t)b, (uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2], (uint8_t)v[3], (uint8_t)v[4], (uint8_t)v[5],
                       (uint8_t)v[6], (uint8_t)v[7], conn, 0, 0};
        const uint32_t m = app_pad_analog_mode(mode);
        uint8_t out[12] = {0};
        app_pad_read r;
        const int err = app_pad_sdk_read(&sdk, &g, m, &r);
        if (err)
            out[10] = (uint8_t)err;
        else if (r.button & APP_PAD_GET_ORIGIN) {
            app_pad_update_origin(&sdk, m);
            out[10] = (uint8_t)APP_PAD_ERR_TRANSFER;
        } else {
            const uint16_t bt = r.button & (uint16_t)~APP_PAD_USE_ORIGIN;
            out[0] = (uint8_t)(bt >> 8), out[1] = (uint8_t)bt, out[2] = (uint8_t)r.sx, out[3] = (uint8_t)r.sy;
            out[4] = (uint8_t)r.cx, out[5] = (uint8_t)r.cy, out[6] = r.tl, out[7] = r.tr, out[8] = r.aa, out[9] = r.ab;
        }
        char got[32];
        for (int i = 0; i < 12; i++)
            sprintf(got + 2 * i, "%02X", out[i]);
        check_row(!strcmp(got, want), "%s mode %03X status %04X: %s, measured %s", c, mode, b, got, want);
    }
    fclose(f);
    check_end("padstatus.tsv");
}

/* the adapter file's own needs */
int app_start_test_adapter_scan(unsigned *vid, unsigned *pid)
{
    (void)vid, (void)pid;
    return 0;
}
uint64_t app_frame_number(void) { return 0; }

int check_more(const char *dir)
{
    (void)dir;
    capture_helper();
    unsetenv("APP_INPUT_FAKE_ADAPTER");
    fake_hid();
    adapter_io();
    adapter_reports();
    adapter_stats();
    padstatus();
    return 0;
}
