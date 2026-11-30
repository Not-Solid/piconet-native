/* app_input_helper.c: the launcher's controller helper (`--controllers USER_FOLDER`), the runner's
 * (port/moderngekko/src/controllers.cpp RunControllerHelper, controllers_words.cpp) on the native program's input
 * module: no game, the module started on that user folder as a game start starts it, and lines of JSON with the
 * launcher's Controller page (Launcher.Core ControllerHelper.cs, Inbound/ControllerMessages.cs; protocol/formats.md
 * "The controller helper"), the same words and lines:
 *
 *   it says     {"is":"devices",...} {"is":"ports",...} {"is":"adapter",...} once, then {"is":"ready","version":1}
 *               once the device list has stood still 250 ms (2.5 s at most); the three again whenever they change
 *               (looked at every 250 ms); {"is":"pad",...} for the watched port as it moves; {"is":"captured",...};
 *               {"is":"problem","text":...} for a line that is no command
 *   it takes    {"do":"reload"} {"do":"adapter"} {"do":"watch","port":N|-1} {"do":"capture","id":N,"device":D,"ms":M}
 *               {"do":"rumble","port":N,"ms":M}
 *   it ends     when its input closes, with status 0 (the motor stopped, the adapter let go)
 *
 * Its inputs are read every 8 ms. It reads the settings and writes none, opens the GameCube adapter only once the
 * launcher asks and a port is set to it (the game's start does the same: the hand-off), and starts no race.
 * The capture is Dolphin's InputDetector (CoreDevice.cpp): every input of the device from its state at the start; the
 * first to rise more than 0.55 above where it rested is said, by its parent-most name (a Shift key: "Shift"), with the
 * expression the mapping window would write (MappingCommon GetExpressionForControl: the name, in backticks unless it
 * is all letters); none in time: null.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "app_input_int.h"

#define TICK_MS 8
#define SLOW_TICK_MS 250
#define SETTLE_MS 250
#define SETTLE_LIMIT_MS 2500
#define LONGEST_CAPTURE_MS 15000
#define LONGEST_RUMBLE_MS 1000
#define LONGEST_COMMAND 4096
#define DETECT 0.55   /* CoreDevice.cpp INPUT_DETECT_THRESHOLD */
#define MOST_INPUTS 512

static double now_ms(void)
{
#ifdef _WIN32
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec * 1e-6;
#endif
}

static void sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
#endif
}

/* ---- the words (controllers_words.cpp) ---- */
typedef struct {
    char *s;
    size_t n, cap;
} text;

static void put(text *t, const char *s, size_t n)
{
    if (t->n + n + 1 > t->cap) {
        size_t cap = t->cap ? t->cap : 256;
        while (t->n + n + 1 > cap)
            cap *= 2;
        char *g = realloc(t->s, cap);
        if (!g)
            return;
        t->s = g, t->cap = cap;
    }
    memcpy(t->s + t->n, s, n);
    t->n += n;
    t->s[t->n] = 0;
}
static void puts_(text *t, const char *s) { put(t, s, strlen(s)); }
static void putf(text *t, const char *fmt, int v)
{
    char b[256];
    snprintf(b, sizeof b, fmt, v);
    puts_(t, b);
}
static void quoted(text *t, const char *s)
{
    puts_(t, "\"");
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
        if (*c == '"' || *c == '\\') {
            const char e[2] = {'\\', (char)*c};
            put(t, e, 2);
        } else if (*c < 0x20) {
            char code[8];
            snprintf(code, sizeof code, "\\u%04x", (unsigned)*c);
            puts_(t, code);
        } else
            put(t, (const char *)c, 1);
    }
    puts_(t, "\"");
}
static const char *flag(int on) { return on ? "true" : "false"; }

/* A command: one flat JSON object (nothing nested), its values a text, a number, true/false or null. */
enum { V_NULL, V_TEXT, V_NUMBER, V_FLAG };
#define MOST_KEYS 16
typedef struct {
    int n;
    struct {
        char key[64];
        int kind;
        char text[LONGEST_COMMAND + 1];
        double number;
    } v[MOST_KEYS];
} command;

typedef struct {
    const char *s;
    size_t at, n;
} reader;

static void blank(reader *r)
{
    while (r->at < r->n && isspace((unsigned char)r->s[r->at]))
        r->at++;
}
static int take(reader *r, char c)
{
    blank(r);
    if (r->at >= r->n || r->s[r->at] != c)
        return 0;
    r->at++;
    return 1;
}
static int word(reader *r, const char *w)
{
    const size_t k = strlen(w);
    if (r->at + k > r->n || strncmp(r->s + r->at, w, k) != 0)
        return 0;
    r->at += k;
    return 1;
}
static void out_char(char *out, size_t *o, size_t size, char c)
{
    if (*o + 1 < size)
        out[(*o)++] = c;
}
/* a JSON string, into UTF-8 */
static int read_text(reader *r, char *out, size_t size)
{
    size_t o = 0;
    if (!take(r, '"'))
        return 0;
    while (r->at < r->n && r->s[r->at] != '"') {
        char c = r->s[r->at++];
        if (c == '\\') {
            if (r->at >= r->n)
                return 0;
            const char e = r->s[r->at++];
            if (e == 'n')
                c = '\n';
            else if (e == 't')
                c = '\t';
            else if (e == 'r')
                c = '\r';
            else if (e == 'b')
                c = '\b';
            else if (e == 'f')
                c = '\f';
            else if (e == 'u') {
                /* one character of the basic plane as UTF-8 (half of a pair is none) */
                if (r->at + 4 > r->n)
                    return 0;
                char hex[5] = {r->s[r->at], r->s[r->at + 1], r->s[r->at + 2], r->s[r->at + 3], 0};
                const unsigned long code = strtoul(hex, NULL, 16);
                r->at += 4;
                if (code >= 0xD800 && code <= 0xDFFF)
                    return 0;
                if (code >= 0x800) {
                    out_char(out, &o, size, (char)(0xE0 | (code >> 12)));
                    out_char(out, &o, size, (char)(0x80 | ((code >> 6) & 0x3F)));
                    c = (char)(0x80 | (code & 0x3F));
                } else if (code >= 0x80) {
                    out_char(out, &o, size, (char)(0xC0 | (code >> 6)));
                    c = (char)(0x80 | (code & 0x3F));
                } else
                    c = (char)code;
            } else
                c = e;   /* \" \\ \/ */
        }
        out_char(out, &o, size, c);
    }
    out[o] = 0;
    return take(r, '"');
}

static int read_command(const char *line, command *c)
{
    reader r = {line, 0, strlen(line)};
    c->n = 0;
    if (r.n > LONGEST_COMMAND || !take(&r, '{'))
        return 0;
    if (!take(&r, '}')) {
        do {
            char key[64];
            if (!read_text(&r, key, sizeof key) || !take(&r, ':'))
                return 0;
            int k = 0;
            while (k < c->n && strcmp(c->v[k].key, key))
                k++;
            if (k == c->n) {
                if (c->n == MOST_KEYS)
                    return 0;
                c->n++;
            }
            snprintf(c->v[k].key, sizeof c->v[k].key, "%s", key);
            c->v[k].kind = V_NULL, c->v[k].text[0] = 0, c->v[k].number = 0;
            blank(&r);
            if (r.at >= r.n)
                return 0;
            if (r.s[r.at] == '"') {
                c->v[k].kind = V_TEXT;
                if (!read_text(&r, c->v[k].text, sizeof c->v[k].text))
                    return 0;
            } else if (word(&r, "null")) {
            } else if (word(&r, "true") || word(&r, "false")) {
                c->v[k].kind = V_FLAG;
            } else {
                char *end;
                c->v[k].number = strtod(r.s + r.at, &end);
                if (end == r.s + r.at)
                    return 0;
                c->v[k].kind = V_NUMBER;
                r.at = (size_t)(end - r.s);
            }
        } while (take(&r, ','));
        if (!take(&r, '}'))
            return 0;
    }
    blank(&r);
    return r.at == r.n;
}

static int number_of(const command *c, const char *key, int otherwise)
{
    for (int k = 0; k < c->n; k++)
        if (!strcmp(c->v[k].key, key))
            return c->v[k].kind == V_NUMBER ? (int)c->v[k].number : otherwise;
    return otherwise;
}
static const char *text_of(const command *c, const char *key)
{
    for (int k = 0; k < c->n; k++)
        if (!strcmp(c->v[k].key, key))
            return c->v[k].kind == V_TEXT ? c->v[k].text : "";
    return "";
}

/* ---- the helper ---- */
static struct {
    int adapter_asked;
    int watched;
    text said_devices, said_ports, said_adapter, said_pad;
    /* the capture (InputDetector) */
    int capturing, capture_id, complete;
    char capture_device[1024];
    double capture_start, capture_wait;
    int inputs;
    double initial[MOST_INPUTS], last[MOST_INPUTS];
    unsigned char ready[MOST_INPUTS];
    int rumbling;
    double rumble_end;
} H = {.watched = -1, .rumbling = -1};

static void say(const char *line)
{
    fputs(line, stdout);
    fputc('\n', stdout);
    fflush(stdout);
}

/* said only when it is not what was said last */
static void say_new(text *said, text *line)
{
    if (said->s && line->s && !strcmp(said->s, line->s)) {
        free(line->s);
        return;
    }
    free(said->s);
    *said = *line;
    say(said->s ? said->s : "");
}

static void problem(const char *what)
{
    text t = {0};
    puts_(&t, "{\"is\":\"problem\",\"text\":");
    quoted(&t, what);
    puts_(&t, "}");
    say(t.s);
    free(t.s);
}

static void devices_line(text *t)
{
    puts_(t, "{\"is\":\"devices\",\"default\":");
    quoted(t, app_input_device_count ? app_input_devices[0].id : "");
    puts_(t, ",\"devices\":[");
    for (int i = 0; i < app_input_device_count; i++) {
        const app_input_device *d = &app_input_devices[i];
        /* BACKEND/INDEX/NAME */
        char backend[64] = "";
        int index = 0;
        const char *s1 = strchr(d->id, '/'), *s2 = s1 ? strchr(s1 + 1, '/') : NULL;
        if (s1 && s2) {
            snprintf(backend, sizeof backend, "%.*s", (int)(s1 - d->id), d->id);
            index = atoi(s1 + 1);
        }
        /* SDL names a gamepad's buttons by where they are ("Button S"); a joystick it has no layout for is numbered */
        const int gamepad = d->pad && app_input_sdl_fns.GamepadHasButton(d->pad, SDL_GAMEPAD_BUTTON_SOUTH);
        puts_(t, i ? ",{\"id\":" : "{\"id\":");
        quoted(t, d->id);
        puts_(t, ",\"backend\":");
        quoted(t, backend);
        putf(t, ",\"index\":%d,\"name\":", index);
        quoted(t, s2 ? s2 + 1 : d->id);
        puts_(t, ",\"gamepad\":");
        puts_(t, flag(gamepad));
        puts_(t, ",\"rumble\":");
        puts_(t, flag(app_input_device_rumble(d)));
        puts_(t, "}");
    }
    puts_(t, "]}");
}

static void ports_line(text *t)
{
    puts_(t, "{\"is\":\"ports\",\"ports\":[");
    for (int p = 0; p < 4; p++) {
        int connected = 0;
        const char *device = app_input_helper_port_device(p, &connected);
        putf(t, p ? ",{\"kind\":%d,\"device\":" : "{\"kind\":%d,\"device\":", app_input_helper_kind(p));
        quoted(t, device);
        puts_(t, ",\"connected\":");
        puts_(t, flag(connected));
        puts_(t, "}");
    }
    puts_(t, "]}");
}

/* controllers_words.cpp AdapterState: found, or the opener's own words for why not: no driver ("not supported",
 * "not found"), another program holds it ("access", "busy"), anything else */
static void adapter_line(text *t)
{
    const char *state = "notAsked";
    char detail[256] = "";
    if (H.adapter_asked) {
        if (!app_input_helper_adapter_wanted())
            state = "unused";
        else if (app_input_adapter_forbidden) {
            state = "error";
            snprintf(detail, sizeof detail, "not opened: SDL_JOYSTICK_HIDAPI_GAMECUBE=0");
        } else if (app_input_adapter_open())
            state = "found";
        else if (!app_input_adapter_error()[0])
            state = "none";
        else {
            snprintf(detail, sizeof detail, "%s", app_input_adapter_error());
            char low[256];
            size_t k = 0;
            for (; detail[k] && k + 1 < sizeof low; k++)
                low[k] = (char)tolower((unsigned char)detail[k]);
            low[k] = 0;
            state = strstr(low, "not supported") || strstr(low, "not found") ? "noDriver"
                    : strstr(low, "access") || strstr(low, "busy")         ? "inUse"
                                                                            : "error";
        }
    }
    puts_(t, "{\"is\":\"adapter\",\"state\":");
    quoted(t, state);
    puts_(t, ",\"detail\":");
    quoted(t, detail);
    puts_(t, ",\"ports\":[");
    for (int p = 0; p < 4; p++) {
        puts_(t, p ? "," : "");
        puts_(t, flag(!strcmp(state, "found") && app_input_adapter_connected(p)));
    }
    puts_(t, "]}");
}

static void pad_line(text *t, int port)
{
    static const struct { uint16_t bit; const char *name; } buttons[] = {
        {APP_PAD_A, "A"},   {APP_PAD_B, "B"},       {APP_PAD_X, "X"},       {APP_PAD_Y, "Y"},
        {APP_PAD_Z, "Z"},   {APP_PAD_START, "Start"}, {APP_PAD_L, "L"},     {APP_PAD_R, "R"},
        {APP_PAD_UP, "Up"}, {APP_PAD_DOWN, "Down"}, {APP_PAD_LEFT, "Left"}, {APP_PAD_RIGHT, "Right"},
    };
    const int kind = app_input_helper_kind(port);
    app_gcpad pad;
    memset(&pad, 0, sizeof pad);
    pad.stick_x = pad.stick_y = pad.substick_x = pad.substick_y = 0x80;
    if ((kind == APP_PORT_ADAPTER && H.adapter_asked) || (kind != APP_PORT_ADAPTER && kind != APP_PORT_NONE))
        app_input_pad(port, &pad);   /* the adapter's channel, or every other kind through the port's mapping */
    putf(t, "{\"is\":\"pad\",\"port\":%d", port);
    putf(t, ",\"kind\":%d,\"connected\":", kind);
    puts_(t, flag(pad.connected));
    puts_(t, ",\"buttons\":[");
    int first = 1;
    for (size_t i = 0; i < sizeof buttons / sizeof buttons[0]; i++)
        if (pad.connected && (pad.button & buttons[i].bit)) {
            puts_(t, first ? "" : ",");
            quoted(t, buttons[i].name);
            first = 0;
        }
    putf(t, "],\"stick\":[%d,", pad.stick_x);
    putf(t, "%d],\"cStick\":[", pad.stick_y);
    putf(t, "%d,", pad.substick_x);
    putf(t, "%d],\"l\":", pad.substick_y);
    putf(t, "%d,\"r\":", pad.trigger_l);
    putf(t, "%d}", pad.trigger_r);
}

static void say_state(void)
{
    text a = {0}, b = {0}, c = {0};
    devices_line(&a);
    say_new(&H.said_devices, &a);
    ports_line(&b);
    say_new(&H.said_ports, &b);
    adapter_line(&c);
    say_new(&H.said_adapter, &c);
}

/* ---- rumble ---- */
static void stop_rumble(void)
{
    if (H.rumbling < 0)
        return;
    app_input_helper_rumble(H.rumbling, 0.0);
    H.rumbling = -1;
}

static void start_rumble(int port, int ms)
{
    stop_rumble();
    const int kind = app_input_helper_kind(port);
    if (kind == APP_PORT_NONE || (kind == APP_PORT_ADAPTER && !H.adapter_asked))
        return;
    app_input_helper_rumble(port, 1.0);
    H.rumbling = port;
    H.rumble_end = now_ms() + (ms < 50 ? 50 : ms > LONGEST_RUMBLE_MS ? LONGEST_RUMBLE_MS : ms);
}

/* ---- the capture ---- */
static const app_input_device *capture_dev(void) { return app_input_device_find(H.capture_device); }

static void say_captured(const char *input)
{
    text t = {0};
    putf(&t, "{\"is\":\"captured\",\"id\":%d,\"device\":", H.capture_id);
    quoted(&t, H.capture_device);
    if (input) {
        puts_(&t, ",\"input\":");
        quoted(&t, input);
        /* GetExpressionForControl: the default device's own control, quoted unless all letters */
        int alpha = 1;
        for (const char *c = input; *c; c++)
            alpha &= (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z');
        text e = {0};
        if (!alpha)
            puts_(&e, "`");
        puts_(&e, input);
        if (!alpha)
            puts_(&e, "`");
        puts_(&t, ",\"expression\":");
        quoted(&t, e.s ? e.s : "");
        free(e.s);
    } else
        puts_(&t, ",\"input\":null,\"expression\":null");
    puts_(&t, "}");
    say(t.s);
    free(t.s);
}

/* the parent-most input of a key: DInputKeyboardMouse's combined Alt, Shift, Ctrl over their left and right keys */
static const char *parent_most(const app_input_device *d, const char *name)
{
    static const char *const combined[][3] = {
        {"Alt", "LMENU", "RMENU"}, {"Shift", "LSHIFT", "RSHIFT"}, {"Ctrl", "LCONTROL", "RCONTROL"}};
    if (d->keyboard)
        for (int i = 0; i < 3; i++)
            if (!strcmp(name, combined[i][1]) || !strcmp(name, combined[i][2]))
                return combined[i][0];
    return name;
}

static void start_capture(const char *device, int ms, int id)
{
    if (H.capturing)
        say_captured(NULL);   /* the one before is over, with nothing */
    H.capturing = 0;
    snprintf(H.capture_device, sizeof H.capture_device, "%s", device);
    H.capture_id = id;
    if (!device[0])
        return;
    H.capturing = 1, H.complete = 0;
    H.capture_wait = ms < 500 ? 500 : ms > LONGEST_CAPTURE_MS ? LONGEST_CAPTURE_MS : ms;
    H.capture_start = now_ms();
    const app_input_device *d = capture_dev();
    H.inputs = d ? app_input_device_inputs(d) : 0;
    if (H.inputs > MOST_INPUTS)
        H.inputs = MOST_INPUTS;
    for (int i = 0; i < H.inputs; i++) {
        char name[64];
        double v = 0;
        app_input_device_input(d, i, name, sizeof name, &v);
        H.initial[i] = H.last[i] = v;
        H.ready[i] = 1;
    }
    if (!H.inputs)
        H.complete = 1;   /* no device, or no input: complete at once, with nothing */
}

static void capture(void)
{
    if (!H.capturing)
        return;
    const app_input_device *d = capture_dev();
    const char *found = NULL;
    char name[64];
    if (!H.complete && (now_ms() - H.capture_start >= H.capture_wait || !d))
        H.complete = 1;
    for (int i = 0; !H.complete && d && i < H.inputs && !found; i++) {
        double v = 0;
        if (!app_input_device_input(d, i, name, sizeof name, &v))
            continue;
        if (!H.ready[i] && v < 1 - DETECT)
            H.ready[i] = 1;
        H.last[i] = v;
        if (H.ready[i] && H.last[i] - fabs(H.initial[i]) > DETECT)
            found = parent_most(d, name);
    }
    if (!found && !H.complete)
        return;
    say_captured(found);
    H.capturing = 0;
}

/* ---- the launcher's lines, read on a thread of their own (reading blocks) ---- */
#define MOST_LINES 256
static struct {
    char *line[MOST_LINES];
    int head, count, closed;
#ifdef _WIN32
    CRITICAL_SECTION lock;
#else
    pthread_mutex_t lock;
#endif
} L;

static void lock(void)
{
#ifdef _WIN32
    EnterCriticalSection(&L.lock);
#else
    pthread_mutex_lock(&L.lock);
#endif
}
static void unlock(void)
{
#ifdef _WIN32
    LeaveCriticalSection(&L.lock);
#else
    pthread_mutex_unlock(&L.lock);
#endif
}

static void read_lines(void)
{
    char buf[LONGEST_COMMAND + 2];
    text line = {0};
    while (fgets(buf, sizeof buf, stdin)) {
        const size_t n = strlen(buf);
        const int whole = n && buf[n - 1] == '\n';
        if (line.n < 2 * LONGEST_COMMAND)   /* a longer line is none anyway: only its start is kept */
            put(&line, buf, whole ? n - 1 : n);
        if (!whole && !feof(stdin))
            continue;
        if (line.n && line.s[line.n - 1] == '\r')
            line.s[--line.n] = 0;
        lock();
        if (L.count < MOST_LINES) {
            L.line[(L.head + L.count) % MOST_LINES] = line.s ? line.s : calloc(1, 1);
            L.count++;
        } else
            free(line.s);
        unlock();
        line = (text){0};
    }
    lock();
    L.closed = 1;
    unlock();
}

#ifdef _WIN32
static DWORD WINAPI lines_thread(LPVOID p) { (void)p; read_lines(); return 0; }
#else
static void *lines_thread(void *p) { (void)p; read_lines(); return NULL; }
#endif

/* one line of the launcher's, or NULL with *closed: there will be no more */
static char *next_line(int *closed)
{
    char *s = NULL;
    lock();
    if (L.count) {
        s = L.line[L.head];
        L.head = (L.head + 1) % MOST_LINES, L.count--;
    } else
        *closed = L.closed;
    unlock();
    return s;
}

static void obey(const char *line)
{
    static command c;   /* (large: not on the stack) */
    const int ok = read_command(line, &c);
    const char *what = ok ? text_of(&c, "do") : "";
    const int port = ok ? number_of(&c, "port", -1) : -1;
    if (!strcmp(what, "reload")) {
        app_input_helper_reload();
        app_input_helper_tick();
        free(H.said_pad.s), H.said_pad = (text){0};
        free(H.said_ports.s), H.said_ports = (text){0};
    } else if (!strcmp(what, "adapter")) {
        if (!H.adapter_asked) {
            H.adapter_asked = 1;
            app_input_helper_ask_adapter();
        }
    } else if (!strcmp(what, "watch") && port >= -1 && port < 4) {
        H.watched = port;   /* -1: nothing watched */
        free(H.said_pad.s), H.said_pad = (text){0};
    } else if (!strcmp(what, "capture"))
        start_capture(text_of(&c, "device"), number_of(&c, "ms", 5000), number_of(&c, "id", 0));
    else if (!strcmp(what, "rumble") && port >= 0 && port < 4)
        start_rumble(port, number_of(&c, "ms", 300));
    else {
        char shown[256];
        snprintf(shown, sizeof shown, "not a command: %.200s", line);
        problem(shown);
    }
}

/* "ready" once the device list has stood still */
static void wait_for_devices(void)
{
    const double start = now_ms();
    double changed = start;
    text before = {0};
    for (;;) {
        app_input_helper_tick();
        text d = {0};
        devices_line(&d);
        const double now = now_ms();
        if (!before.s || strcmp(before.s, d.s)) {
            free(before.s);
            before = d;
            changed = now;
        } else
            free(d.s);
        if (now - changed >= SETTLE_MS || now - start >= SETTLE_LIMIT_MS)
            break;
        sleep_ms(25);
    }
    free(before.s);
}

/* app_main.c: `--controllers USER_FOLDER`; never returns */
int app_pad_controller_helper(const char *user_folder)
{
#ifdef _WIN32
    /* no system box (the runner's NoSystemBoxes) */
    SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    InitializeCriticalSection(&L.lock);
#else
    pthread_mutex_init(&L.lock, NULL);
#endif
    app_input_set_user_folder(user_folder);
    app_input_helper_mode();
    wait_for_devices();
    say_state();
    say("{\"is\":\"ready\",\"version\":1}");
#ifdef _WIN32
    CloseHandle(CreateThread(NULL, 0, lines_thread, NULL, 0, NULL));
#else
    pthread_t t;
    pthread_create(&t, NULL, lines_thread, NULL);
    pthread_detach(t);
#endif
    double slow = now_ms();
    for (int closed = 0; !closed;) {
        char *line;
        while ((line = next_line(&closed))) {
            obey(line);
            free(line);
        }
        app_input_helper_tick();
        capture();
        const double now = now_ms();
        if (H.rumbling >= 0 && now >= H.rumble_end)
            stop_rumble();
        if (H.watched >= 0) {
            text p = {0};
            pad_line(&p, H.watched);
            say_new(&H.said_pad, &p);
        }
        if (now - slow >= SLOW_TICK_MS) {
            slow = now;
            say_state();
        }
        sleep_ms(TICK_MS);
    }
    stop_rumble();
    app_input_adapter_close();
    fflush(stdout);
    _Exit(0);
}
