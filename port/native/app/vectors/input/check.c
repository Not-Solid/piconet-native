/* check.c: the input vectors (this folder, README.md) run against the input module's code with no game: fake SDL
 * devices through app_input_sdl_fns (the module calls SDL only through that table), a fake HID adapter, the SDK's
 * serial words. Every row of every vector file is checked; the program says, per file, the rows checked and the rows
 * different, and exits 1 when any row differs. Built and run by check.sh (CI: .github/workflows/ci.yml).
 * Never opens a real device: there is no SDL here at all.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_input_int.h"
#include "app_input_expr.h"

static const char *s_dir;   /* this folder */

/* ---- the program's side the module needs (app_input.c's, app_window.c's) ---- */
app_input_sdl app_input_sdl_fns;
int app_input_sdl_on = 1;
app_input_device app_input_devices[APP_INPUT_DEVICES];
int app_input_device_count;
uint32_t app_input_device_gen = 1;
const app_input_device *app_input_device_find(const char *id)
{
    for (int i = 0; id && id[0] && i < app_input_device_count; i++)
        if (!strcmp(app_input_devices[i].id, id))
            return &app_input_devices[i];
    return NULL;
}
static int s_keys_down[256];
int app_input_key(int dik) { return dik >= 0 && dik < 256 && s_keys_down[dik]; }
static char s_said[64][512];
static int s_said_n;
void app_say(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vsnprintf(s_said[s_said_n % 64], sizeof s_said[0], fmt, a);
    va_end(a);
    s_said_n++;
}

/* ---- fake SDL devices: a gamepad "SDL/0/Fake Pad" (buttons 0..14, six axes), a joystick "SDL/0/Fake Stick" (12
 * buttons, 4 axes, 1 hat), both reading these arrays ---- */
static int s_btn[32];
static Sint16 s_axis[8];
static int s_jbtn[16];
static Sint16 s_jaxis[4];
static Uint8 s_hat;
static int s_rumble_calls;
static Uint16 s_rumble_low, s_rumble_high;
static Uint32 s_rumble_ms;
#define PAD ((SDL_Gamepad *)1)
#define PADJOY ((SDL_Joystick *)2)
#define STICK ((SDL_Joystick *)3)
static bool HasButton(SDL_Gamepad *g, SDL_GamepadButton b) { (void)g; return b >= 0 && b <= 14; }
static bool HasAxis(SDL_Gamepad *g, SDL_GamepadAxis a) { (void)g; return a >= 0 && a < 6; }
static bool GetButton(SDL_Gamepad *g, SDL_GamepadButton b) { (void)g; return b >= 0 && b < 32 && s_btn[b]; }
static Sint16 GetAxis(SDL_Gamepad *g, SDL_GamepadAxis a) { (void)g; return a >= 0 && a < 8 ? s_axis[a] : 0; }
static int NumButtons(SDL_Joystick *j) { return j == STICK ? 12 : 15; }
static int NumAxes(SDL_Joystick *j) { return j == STICK ? 4 : 6; }
static int NumHats(SDL_Joystick *j) { return j == STICK ? 1 : 0; }
static bool JButton(SDL_Joystick *j, int b) { return j == STICK ? (b >= 0 && b < 16 && s_jbtn[b]) : (b >= 0 && b < 32 && s_btn[b]); }
static Sint16 JAxis(SDL_Joystick *j, int a) { return j == STICK ? (a >= 0 && a < 4 ? s_jaxis[a] : 0) : (a >= 0 && a < 8 ? s_axis[a] : 0); }
static Uint8 JHat(SDL_Joystick *j, int h) { return j == STICK && h == 0 ? s_hat : 0; }
static bool Rumble(SDL_Joystick *j, Uint16 lo, Uint16 hi, Uint32 ms)
{
    (void)j;
    s_rumble_calls++, s_rumble_low = lo, s_rumble_high = hi, s_rumble_ms = ms;
    return true;
}
static SDL_PropertiesID Props(SDL_Joystick *j) { return j == PADJOY ? 1 : 2; }
static bool BoolProp(SDL_PropertiesID p, const char *n, bool d) { (void)n, (void)d; return p == 1; }
static bool Haptic(SDL_Joystick *j) { (void)j; return false; }

static void reset_inputs(void)
{
    memset(s_btn, 0, sizeof s_btn), memset(s_axis, 0, sizeof s_axis), memset(s_jbtn, 0, sizeof s_jbtn);
    memset(s_jaxis, 0, sizeof s_jaxis), s_hat = 0, memset(s_keys_down, 0, sizeof s_keys_down);
}
/* the devices: the keyboard, then the fake pad and the fake stick (gone: only the keyboard and the pad) */
static void devices(int with_stick)
{
    memset(app_input_devices, 0, sizeof app_input_devices);
    snprintf(app_input_devices[0].id, sizeof app_input_devices[0].id, "DInput/0/Keyboard Mouse");
    app_input_devices[0].keyboard = 1;
    snprintf(app_input_devices[1].id, sizeof app_input_devices[1].id, "SDL/0/Fake Pad");
    app_input_devices[1].pad = PAD, app_input_devices[1].joy = PADJOY, app_input_devices[1].jid = 11;
    snprintf(app_input_devices[2].id, sizeof app_input_devices[2].id, "SDL/0/Fake Stick");
    app_input_devices[2].joy = STICK, app_input_devices[2].jid = 12;
    app_input_device_count = with_stick ? 3 : 2;
    app_input_device_gen++;
}
static void fake_sdl(void)
{
    app_input_sdl *f = &app_input_sdl_fns;
    f->GamepadHasButton = HasButton, f->GamepadHasAxis = HasAxis, f->GetGamepadButton = GetButton;
    f->GetGamepadAxis = GetAxis, f->GetNumJoystickButtons = NumButtons, f->GetNumJoystickAxes = NumAxes;
    f->GetNumJoystickHats = NumHats, f->GetJoystickButton = JButton, f->GetJoystickAxis = JAxis, f->GetJoystickHat = JHat;
    f->RumbleJoystick = Rumble, f->GetJoystickProperties = Props, f->GetBooleanProperty = BoolProp;
    f->IsJoystickHaptic = Haptic;
}

/* ---- the report ---- */
static int s_failed;
static long s_rows, s_bad;
static int s_shown;
static void begin(void) { s_rows = s_bad = 0, s_shown = 0; }
static void row(int ok, const char *fmt, ...)
{
    s_rows++;
    if (ok)
        return;
    s_bad++;
    if (s_shown++ < 5) {
        va_list a;
        va_start(a, fmt);
        printf("    differs: ");
        vprintf(fmt, a);
        printf("\n");
        va_end(a);
    }
}
static void end(const char *file)
{
    printf("%-36s rows checked %8ld, different %ld\n", file, s_rows, s_bad);
    if (s_bad || !s_rows)
        s_failed = 1;
}

static FILE *open_vector(const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", s_dir, name);
    FILE *f = fopen(path, "r");
    if (!f) {
        printf("%s: not found\n", path);
        s_failed = 1;
    }
    return f;
}

static app_input_map *pad_map(const char *extra)
{
    char sec[8192];
    snprintf(sec, sizeof sec, "Device = SDL/0/Fake Pad\n%s%s", app_input_layout_gamepad, extra ? extra : "");
    return app_input_map_load(sec, NULL);
}

/* ---- the 17 stick grids ---- */
static int v_of(int k) { return (int)floor(-32768 + k * 65535.0 / 255 + 0.5); }
static void stick_grid(const char *name)
{
    FILE *f = open_vector(name);
    if (!f)
        return;
    const int cstick = !strncmp(name, "stick_c_", 8);
    char line[8192], extra[2048] = "";
    int row_j = 0, points = 0, held = 0, in_lines = 0;
    app_input_map *m = NULL;
    begin();
    reset_inputs();
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') {
            if (strstr(line, "then:"))
                in_lines = 1;
            else if (in_lines && !strncmp(line, "#   ", 4) && strchr(line, '='))
                strncat(extra, line + 4, sizeof extra - strlen(extra) - 1);
            else
                in_lines = 0;
            if (strstr(line, "held all through: SDL gamepad button 0"))
                held = 1;
            if (!strncmp(line, "# POINTS", 8))
                points = 1;
            continue;
        }
        if (!m) {
            m = pad_map(extra);
            s_btn[0] = held;
        }
        const int ax = cstick ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX, ay = ax + 1;
        app_gcpad g;
        if (points) {
            int x, y;
            unsigned t;
            if (sscanf(line, "%d %d %x", &x, &y, &t) != 3)
                continue;
            s_axis[ax] = (Sint16)x, s_axis[ay] = (Sint16)y;
            app_input_map_status(m, &g);
            const unsigned got = cstick ? (unsigned)g.substick_x << 8 | g.substick_y : (unsigned)g.stick_x << 8 | g.stick_y;
            row(got == t, "%d %d: %04X, measured %04X", x, y, got, t);
            continue;
        }
        char *s = line;
        for (int i = 0; i < 256; i++) {
            const unsigned t = (unsigned)strtoul(s, &s, 16);
            s_axis[ax] = (Sint16)v_of(i), s_axis[ay] = (Sint16)v_of(row_j);
            app_input_map_status(m, &g);
            const unsigned got = cstick ? (unsigned)g.substick_x << 8 | g.substick_y : (unsigned)g.stick_x << 8 | g.stick_y;
            row(got == t, "%d %d: %04X, measured %04X", v_of(i), v_of(row_j), got, t);
        }
        row_j++;
    }
    fclose(f);
    app_input_map_free(m);
    reset_inputs();
    end(name);
}

/* ---- triggers.tsv: a case's words are its settings ---- */
static void triggers(void)
{
    FILE *f = open_vector("triggers.tsv");
    if (!f)
        return;
    char line[512], last[128] = "";
    app_input_map *m = NULL;
    int side = 0;
    begin();
    reset_inputs();
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#')
            continue;
        char c[128];
        int from, to, byte, dig, acc;
        if (sscanf(line, "%127[^\t]\t%d\t%d\t%d\t%d\t%d", c, &from, &to, &byte, &dig, &acc) != 6)
            continue;
        if (strcmp(c, last)) {   /* a new case: its lines */
            snprintf(last, sizeof last, "%s", c);
            char extra[1024] = "", w[8][32];
            const int nw = sscanf(c, "%31s %31s %31s %31s %31s %31s", w[0], w[1], w[2], w[3], w[4], w[5]);
            side = w[0][0] == 'R';
            int accel = 0;
            for (int i = 1; i < nw; i++) {
                char *e = extra + strlen(extra);
                const size_t room = sizeof extra - strlen(extra);
                if (!strncmp(w[i], "threshold", 9))
                    snprintf(e, room, "Triggers/Threshold = %s\n", w[i] + 9);
                else if (!strncmp(w[i], "deadzone", 8))
                    snprintf(e, room, "Triggers/Dead Zone = %s\n", w[i] + 8);
                else if (!strcmp(w[i], "accel")) {
                    accel = 1;
                    snprintf(e, room, "Piconet/Accelerator = `Trigger %c`\n", side ? 'R' : 'L');
                } else if (accel && (!strcmp(w[i], "smooth") || !strcmp(w[i], "sharp") || !strcmp(w[i], "linear")))
                    snprintf(e, room, "Piconet/Accelerator Curve = %c%s\n", w[i][0] - 32, w[i] + 1);
                else if (!strncmp(w[i], "range", 5))
                    snprintf(e, room, "%s/Range = %s\n", accel ? "Piconet/Accelerator" : side ? "Triggers/R-Analog" : "Triggers/L-Analog", w[i] + 5);
            }
            app_input_map_free(m);
            m = pad_map(extra);
        }
        for (int v = from; v <= to; v++) {
            app_gcpad g;
            s_axis[side ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = (Sint16)v;
            app_input_map_status(m, &g);
            const int gb = side ? g.trigger_r : g.trigger_l;
            const int gd = !!(g.button & (side ? APP_PAD_R : APP_PAD_L));
            const int ga = g.has_throttle ? g.throttle : -1;
            row(gb == byte && gd == dig && ga == acc, "%s %d: %d %d %d, measured %d %d %d", c, v, gb, gd, ga, byte, dig, acc);
        }
    }
    fclose(f);
    app_input_map_free(m);
    reset_inputs();
    end("triggers.tsv");
}

/* ---- buttons.tsv ---- */
static void status_text(const app_gcpad *g, char *out, size_t size)
{
    snprintf(out, size, "%04X\t%02X\t%02X\t%02X\t%02X\t%02X\t%02X\t%02X\t%02X\t%d\t%d\t%d", g->button, g->stick_x, g->stick_y,
             g->substick_x, g->substick_y, g->trigger_l, g->trigger_r, g->analog_a, g->analog_b, g->connected,
             g->has_throttle, g->throttle);
}
static void buttons(void)
{
    FILE *f = open_vector("buttons.tsv");
    if (!f)
        return;
    char line[512];
    begin();
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n')
            continue;
        line[strcspn(line, "\n")] = 0;
        char *tab = strchr(line, '\t');
        if (!tab)
            continue;
        *tab = 0;
        const char *c = line, *want = tab + 1;
        reset_inputs();
        devices(1);
        app_input_map *m = NULL;
        if (!strcmp(c, "button on axis")) {   /* the SDL value from which A is on */
            m = pad_map("");
            app_input_map_free(m);
            m = app_input_map_load("Device = SDL/0/Fake Pad\nButtons/A = `Left X+`\n", NULL);
            int from = -1;
            for (int v = 0; v <= 32767 && from < 0; v++) {
                app_gcpad g;
                s_axis[SDL_GAMEPAD_AXIS_LEFTX] = (Sint16)v;
                app_input_map_status(m, &g);
                if (g.button & APP_PAD_A)
                    from = v;
            }
            char got[64];
            snprintf(got, sizeof got, "A on from LEFTX %d", from);
            row(!strcmp(got, want), "%s: %s, measured %s", c, got, want);
            app_input_map_free(m);
            continue;
        }
        if (!strncmp(c, "gamepad", 7)) {
            int b;
            if (sscanf(c, "gamepad SDL button %d", &b) == 1)
                s_btn[b] = 1;
            m = pad_map("");
        } else if (!strncmp(c, "joystick", 8)) {
            /* the measurement's own section is not in the file: a joystick mapping that names these inputs */
            m = app_input_map_load("Device = SDL/0/Fake Stick\nButtons/A = `Button 3`\nButtons/B = `Hat 0 N`\n"
                                   "Main Stick/Left = `Axis 1-`\nMain Stick/Right = `Axis 1+`\n", NULL);
            if (strstr(c, "Button 3"))
                s_jbtn[3] = 1, s_hat = SDL_HAT_UP, s_jaxis[1] = 16384;
            else
                s_jaxis[1] = -32768;
        } else if (!strncmp(c, "device not plugged in", 21)) {
            m = app_input_map_load(strstr(c, "Always") ? "Device = SDL/0/Gone\nOptions/Always Connected = True\nButtons/A = `Button A`\n"
                                                      : "Device = SDL/0/Gone\nButtons/A = `Button A`\n", NULL);
        } else {
            const int nosec = !strncmp(c, "no section", 10);
            const char *keys = strstr(c, "keyboard ") + 9;
            char sec[4096];
            snprintf(sec, sizeof sec, "Device = DInput/0/Keyboard Mouse\n%s", app_input_layout_keyboard);
            m = nosec ? app_input_map_load(app_input_layout_dolphin, "DInput/0/Keyboard Mouse") : app_input_map_load(sec, NULL);
            char k[32];
            for (const char *p = keys; sscanf(p, "%31s", k) == 1;) {
                s_keys_down[app_input_key_code(k)] = 1;
                p = strstr(p, k) + strlen(k);
            }
        }
        app_gcpad g;
        char got[256];
        app_input_map_status(m, &g);
        status_text(&g, got, sizeof got);
        row(!strcmp(got, want), "%s: %s, measured %s", c, got, want);
        app_input_map_free(m);
    }
    fclose(f);
    reset_inputs();
    devices(1);
    end("buttons.tsv");
}

/* ---- expressions.tsv ---- */
static void expressions(void)
{
    FILE *f = open_vector("expressions.tsv");
    if (!f)
        return;
    char line[1024];
    begin();
    reset_inputs();
    s_btn[SDL_GAMEPAD_BUTTON_SOUTH] = 1, s_btn[SDL_GAMEPAD_BUTTON_WEST] = 1;
    s_axis[SDL_GAMEPAD_AXIS_LEFTX] = 16384, s_axis[SDL_GAMEPAD_AXIS_LEFTY] = -8192;
    s_axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = 32767;
    s_keys_down[0x1E] = 1, s_keys_down[0x2A] = 1;   /* A, LSHIFT */
    while (fgets(line, sizeof line, f)) {
        if (line[0] != '|')
            continue;
        char *close = strrchr(line, '|');
        *close = 0;
        const char *text = line + 1;
        int parsed;
        char want[64];
        if (sscanf(close + 1, "%d %63s", &parsed, want) != 2)
            continue;
        char sec[2048];
        snprintf(sec, sizeof sec, "Device = SDL/0/Fake Pad\nButtons/A = %s\n", text);
        const int said = s_said_n;
        app_input_map *m = app_input_map_load(sec, NULL);
        const int whole = s_said_n > said && strstr(s_said[said % 64], "is read as one input's name");
        char got[64];
        snprintf(got, sizeof got, "%.17g", app_input_map_value(m, "Buttons/A"));
        row((!whole) == parsed && !strcmp(got, want), "|%s|: %d %s, measured %d %s", text, !whole, got, parsed, want);
        app_input_map_free(m);
    }
    fclose(f);
    reset_inputs();
    end("expressions.tsv");
}

/* ---- device_inputs.tsv ---- */
static void device_inputs(void)
{
    FILE *f = open_vector("device_inputs.tsv");
    if (!f)
        return;
    char line[512];
    begin();
    devices(1);
    int counted[3] = {0};
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#')
            continue;
        char a[160], b[64], c[64];
        if (sscanf(line, "%159[^\t]\t%63[^\t]\t%63[^\t\n]", a, b, c) != 3)
            continue;
        if (!strcmp(a, "key")) {
            const int code = (int)strtol(c, NULL, 16), got = app_input_key_code(b);
            row(got == code, "key %s: %02X, measured %02X", b, got, code);
            continue;
        }
        const app_input_device *d = app_input_device_find(a);
        char name[64];
        double st;
        const int i = atoi(b);
        const int ok = d && app_input_device_input(d, i, name, sizeof name, &st) && !strcmp(name, c);
        if (d)
            counted[d - app_input_devices]++;
        row(ok, "%s %d: %s, measured %s", a, i, d ? name : "(no device)", c);
    }
    fclose(f);
    for (int k = 0; k < 3; k++)   /* each list ends where the vector's does */
        row(app_input_device_inputs(&app_input_devices[k]) == counted[k], "%s: %d inputs, measured %d", app_input_devices[k].id,
            app_input_device_inputs(&app_input_devices[k]), counted[k]);
    end("device_inputs.tsv");
}

/* ---- rumble.tsv ---- */
static void rumble(void)
{
    FILE *f = open_vector("rumble.tsv");
    if (!f)
        return;
    char line[512], key[256] = "";
    app_input_map *m = NULL;
    int garbled = 0;
    begin();
    devices(1);
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#')
            continue;
        line[strcspn(line, "\n")] = 0;
        char motor[128], range[32];
        /* the file's Range cells of two blocks are broken over two lines ("`Motor`\t.0", then the rest): those blocks are
         * Range 50 and 10 (their measured levels say so: 32768 and 6554 at strength 1) */
        if (sscanf(line, "%127[^\t]\t%31[^\t]", motor, range) == 2 && !strcmp(range, ".0") && !strchr(line + strlen(motor) + 4, '\t')) {
            snprintf(range, sizeof range, "%s", garbled++ < 7 ? "50" : "10");   /* (7 steps a block) */
            char rest[256];
            if (!fgets(rest, sizeof rest, f))
                break;
            rest[strcspn(rest, "\n")] = 0;
            snprintf(line, sizeof line, "%s\t%s%s", motor, range, rest);
        }
        char *t1 = strchr(line, '\t');
        if (!t1)
            continue;
        *t1 = 0;
        double strength;
        int calls, low, high, ms;
        if (sscanf(t1 + 1, "%31[^\t]\t%lf\t%d\t%d\t%d\t%d", range, &strength, &calls, &low, &high, &ms) != 6)
            continue;
        char k[256];
        snprintf(k, sizeof k, "%s|%s", line, range);
        if (strcmp(k, key)) {   /* a new block: its mapping, the pad's motors at rest */
            snprintf(key, sizeof key, "%s", k);
            app_input_map_free(m);
            char extra[1100];
            if (range[0] == '(')
                snprintf(extra, sizeof extra, "Rumble/Motor = %s\n", line);
            else
                snprintf(extra, sizeof extra, "Rumble/Motor = %s\nRumble/Motor/Range = %s\n", line, range);
            char sec[4096];
            snprintf(sec, sizeof sec, "Device = SDL/0/Fake Pad\n%s", extra);
            m = app_input_map_load(sec, NULL);
            app_input_devices[1].motor_low = app_input_devices[1].motor_high = 0;
        }
        s_rumble_calls = 0, s_rumble_low = s_rumble_high = 0, s_rumble_ms = 0;
        app_input_map_rumble(m, strength);
        row(s_rumble_calls == calls && s_rumble_low == low && s_rumble_high == high && (int)s_rumble_ms == ms,
            "%s (%s) %g: %d %u %u %u, measured %d %d %d %d", line, range, strength, s_rumble_calls, s_rumble_low,
            s_rumble_high, s_rumble_ms, calls, low, high, ms);
    }
    fclose(f);
    app_input_map_free(m);
    end("rumble.tsv");
}

/* ---- live.tsv ---- */
static void live(void)
{
    FILE *f = open_vector("live.tsv");
    if (!f)
        return;
    char line[1024], last[128] = "";
    app_input_map *m = NULL;
    begin();
    reset_inputs();
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#')
            continue;
        line[strcspn(line, "\n")] = 0;
        char c[128];
        int lx, ly, used = 0;
        if (sscanf(line, "%127[^\t]\t%d\t%d\t%n", c, &lx, &ly, &used) != 3)
            continue;
        if (strcmp(c, last)) {
            snprintf(last, sizeof last, "%s", c);
            app_input_map_free(m);
            /* the case's lines are not in the file: "dz25 outer90 smooth accel" by its name and its threshold column */
            m = pad_map(!strcmp(c, "default") ? ""
                        : "Main Stick/Dead Zone = 25.0\nPiconet/Stick Outer = 90\nPiconet/Stick Curve = Smooth\n"
                          "Triggers/Threshold = 50\nPiconet/Accelerator = `Trigger R`\n");
        }
        s_axis[SDL_GAMEPAD_AXIS_LEFTX] = (Sint16)lx, s_axis[SDL_GAMEPAD_AXIS_LEFTY] = (Sint16)ly;
        s_axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = s_axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 20000;
        app_input_live o;
        app_input_map_live(m, &o);
        char got[512];
        snprintf(got, sizeof got, "%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%d\t%d\t%.9g\t%.9g\t%.9g", o.stick_raw[0],
                 o.stick_raw[1], o.stick[0], o.stick[1], o.stick_raw_dist, o.stick_dist, o.trigger[0], o.trigger[1],
                 o.trigger_on[0], o.trigger_on[1], o.threshold, o.accel_raw, o.accel);
        row(!strcmp(got, line + used), "%s %d %d:\n      %s\n      measured %s", c, lx, ly, got, line + used);
    }
    fclose(f);
    app_input_map_free(m);
    reset_inputs();
    end("live.tsv");
}

/* ---- for check_more.c: the report, the vectors and the fakes above ---- */
void check_begin(void) { begin(); }
void check_row(int ok, const char *fmt, ...)
{
    char text[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(text, sizeof text, fmt, a);
    va_end(a);
    row(ok, "%s", text);
}
void check_end(const char *file) { end(file); }
FILE *check_open(const char *name) { return open_vector(name); }
void check_reset_inputs(void) { reset_inputs(); }
void check_devices(int with_stick) { devices(with_stick); }
void check_button(int b, int on) { if (b >= 0 && b < 32) s_btn[b] = on; }
void check_axis(int a, int v) { if (a >= 0 && a < 8) s_axis[a] = (Sint16)v; }
void check_key(int code, int on) { if (code >= 0 && code < 256) s_keys_down[code] = on; }
int check_said_count(void) { return s_said_n; }
const char *check_said(int i) { return s_said[i % 64]; }

int check_more(const char *dir);   /* check_more.c: the capture, the adapter, the serial words */

int main(int argc, char **argv)
{
    s_dir = argc > 1 ? argv[1] : ".";
    fake_sdl();
    devices(1);
    static const char *const grids[] = {
        "stick_main_default.txt", "stick_main_dz15.txt", "stick_main_dz25_outer90_smooth.txt", "stick_main_sharp.txt",
        "stick_main_outer70.txt", "stick_main_notches20.txt", "stick_main_gate90.txt", "stick_main_center.txt",
        "stick_main_nocal.txt", "stick_main_square8.txt", "stick_main_cal32.txt", "stick_main_modifier.txt",
        "stick_main_modifier70.txt", "stick_main_range80.txt", "stick_c_default.txt", "stick_c_dz20.txt",
        "stick_c_square8.txt"};
    for (size_t i = 0; i < sizeof grids / sizeof grids[0]; i++)
        stick_grid(grids[i]);
    triggers();
    buttons();
    expressions();
    device_inputs();
    rumble();
    live();
    s_failed |= check_more(s_dir);
    printf(s_failed ? "input vectors: SOME ROWS DIFFER\n" : "input vectors: every row the same\n");
    return s_failed;
}
