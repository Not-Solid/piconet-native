/* app_input_map.c: a controller port's mapping (app_input_int.h "the mapping"): the [GCPadN] section of
 * Config/GCPadNew.ini that the launcher writes, read and applied to the devices' inputs.
 *
 *   the section   key = value lines (keys case-blind; a key's first line is the one read); each control's text is a
 *                 mapping expression (app_input_expr.c) whose names are a device's inputs (app_input_names.c); a text
 *                 that is no expression is read as one input's name
 *   the status    SPEC-input.md "The mapping": the buttons from their controls, the sticks and triggers through the port's
 *                 own settings (app_input_stick.c), the analog accelerator, the motors (rumble)
 * A map is ONE allocation (app_input_map_free frees it): the settings, the controls' trees, their names and the texts.
 * Reading a status allocates nothing and waits for nothing: SDL's state now, through app_input_sdl_fns. Names are found
 * in the device list again whenever it changes (app_input_device_gen).
 * Written from SPEC-input.md and the measured vectors (vectors/input); the launcher's layouts and key names below are
 * the launcher's (ControllerSettings.cs).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_input_int.h"
#include "app_input_expr.h"
#include "app_input_stick.h"

/* ---- the standard layouts (ControllerSettings.cs StandardLayouts.Keyboard, .Gamepad) ---- */
/* the keyboard's lines: the launcher's keyboard layout, and the mapping a controller port with no [GCPadN] reads on the
 * default device (the keyboard): the same keys for every control and the same calibration lines (SPEC-input.md
 * app_input_layout_dolphin; buttons.tsv's "no section" rows) */
#define KEYBOARD_LINES\
    "Buttons/A = `X`\nButtons/B = `Z`\nButtons/X = `C`\nButtons/Y = `S`\nButtons/Z = `D`\nButtons/Start = `RETURN`\n"\
    "Main Stick/Up = `UP`\nMain Stick/Down = `DOWN`\nMain Stick/Left = `LEFT`\nMain Stick/Right = `RIGHT`\n"\
    "Main Stick/Modifier = `Shift`\nMain Stick/Calibration = 100.00 141.42 100.00 141.42 100.00 141.42 100.00 141.42\n"\
    "C-Stick/Up = `I`\nC-Stick/Down = `K`\nC-Stick/Left = `J`\nC-Stick/Right = `L`\nC-Stick/Modifier = `Ctrl`\n"\
    "C-Stick/Calibration = 100.00 141.42 100.00 141.42 100.00 141.42 100.00 141.42\n"\
    "Triggers/L = `Q`\nTriggers/R = `W`\nD-Pad/Up = `T`\nD-Pad/Down = `G`\nD-Pad/Left = `F`\nD-Pad/Right = `H`\n"
const char app_input_layout_keyboard[] = KEYBOARD_LINES;
const char app_input_layout_dolphin[] = KEYBOARD_LINES;
const char app_input_layout_gamepad[] =
    "Buttons/A = `Button A`\nButtons/B = `Button B`\nButtons/X = `Button X`\nButtons/Y = `Button Y`\n"
    "Buttons/Z = `Shoulder R`\nButtons/Start = `Start`\n"
    "Main Stick/Up = `Left Y+`\nMain Stick/Down = `Left Y-`\nMain Stick/Left = `Left X-`\nMain Stick/Right = `Left X+`\n"
    "Main Stick/Calibration = 100.00\n"
    "C-Stick/Up = `Right Y+`\nC-Stick/Down = `Right Y-`\nC-Stick/Left = `Right X-`\nC-Stick/Right = `Right X+`\n"
    "C-Stick/Calibration = 100.00\n"
    "Triggers/L = `Trigger L`\nTriggers/R = `Trigger R`\nTriggers/L-Analog = `Trigger L`\nTriggers/R-Analog = `Trigger R`\n"
    "D-Pad/Up = `Pad N`\nD-Pad/Down = `Pad S`\nD-Pad/Left = `Pad W`\nD-Pad/Right = `Pad E`\n"
    "Rumble/Motor = `Motor L` | `Motor R`\n";

/* ---- the keys of a port's [GCPadN] section (the launcher's ControllerSettings.cs PadControls) ---- */
enum { B_A, B_B, B_X, B_Y, B_Z, B_START, D_UP, D_DOWN, D_LEFT, D_RIGHT, M_UP, M_DOWN, M_LEFT, M_RIGHT, M_MOD,
       C_UP, C_DOWN, C_LEFT, C_RIGHT, C_MOD, T_L, T_R, T_LA, T_RA, R_MOTOR, A_ACCEL,
       CONTROLS };
static const char *const s_keys_of[CONTROLS] = {
    "Buttons/A", "Buttons/B", "Buttons/X", "Buttons/Y", "Buttons/Z", "Buttons/Start", "D-Pad/Up", "D-Pad/Down",
    "D-Pad/Left", "D-Pad/Right", "Main Stick/Up", "Main Stick/Down", "Main Stick/Left", "Main Stick/Right",
    "Main Stick/Modifier", "C-Stick/Up", "C-Stick/Down", "C-Stick/Left", "C-Stick/Right", "C-Stick/Modifier",
    "Triggers/L", "Triggers/R", "Triggers/L-Analog", "Triggers/R-Analog", "Rumble/Motor",
    /* Piconet's own: the accelerator's amount from an analog input, the Alternative layout's RT (README.md "Input",
     * "The analog accelerator"); the game gets it in its control record (app_pad.c) */
    "Piconet/Accelerator"};

/* key = value lines; a key's lookup is case-blind */
static const char *find(const char *text, const char *key, char *out, size_t size)
{
    const size_t kn = strlen(key);
    for (const char *line = text; line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *end = eol ? eol : line + strlen(line);
        const char *eq = memchr(line, '=', (size_t)(end - line));
        if (eq) {
            const char *k = line, *ke = eq;
            while (k < ke && (*k == ' ' || *k == '\t'))
                k++;
            while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t'))
                ke--;
            if ((size_t)(ke - k) == kn && !strncasecmp(k, key, kn)) {
                const char *v = eq + 1, *ve = end;
                while (v < ve && (*v == ' ' || *v == '\t'))
                    v++;
                while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t' || ve[-1] == '\r'))
                    ve--;
                snprintf(out, size, "%.*s", (int)(ve - v), v);
                return out;
            }
        }
        line = eol ? eol + 1 : NULL;
    }
    return NULL;
}

void app_input_map_free(app_input_map *m) { free(m); }

/* The port's mapping with a layout's controls in place of its own (its buttons, D-pad, sticks' directions, triggers
 * and the analog accelerator; its device, calibrations, dead zones, modifiers and rumble kept): the standard buttons
 * the menus read (README.md "Menus keep the standard buttons"). NULL when the port's controls are the layout's own
 * already (then the port's mapping is the standard one, read as it is). */
app_input_map *app_input_map_with_layout(const char *section_text, const char *layout_text)
{
    static const int keys[] = {B_A, B_B, B_X, B_Y, B_Z, B_START, D_UP, D_DOWN, D_LEFT, D_RIGHT, M_UP, M_DOWN, M_LEFT,
                               M_RIGHT, C_UP, C_DOWN, C_LEFT, C_RIGHT, T_L, T_R, T_LA, T_RA, A_ACCEL};
    const size_t nk = sizeof keys / sizeof keys[0];
    int same = 1;
    for (size_t i = 0; i < nk && same; i++) {
        char a[1024], b[1024];
        if (!find(section_text, s_keys_of[keys[i]], a, sizeof a))
            a[0] = 0;
        if (!find(layout_text, s_keys_of[keys[i]], b, sizeof b))
            b[0] = 0;
        same = !strcmp(a, b);
    }
    if (same)
        return NULL;
    const size_t size = strlen(section_text) + 4096;
    char *text = malloc(size);
    if (!text)
        return NULL;
    size_t n = 0;
    for (size_t i = 0; i < nk; i++) {   /* the layout's lines first: a key's first line is the one read */
        char v[1024];
        if (!find(layout_text, s_keys_of[keys[i]], v, sizeof v))
            v[0] = 0;
        n += (size_t)snprintf(text + n, size - n, "%s = %s\n", s_keys_of[keys[i]], v);
    }
    snprintf(text + n, size - n, "%s", section_text);
    app_input_map *m = app_input_map_load(text, NULL);
    free(text);
    return m;
}

/* the response curves (the Advanced page): Linear as it is, Smooth finer near the middle, Sharp quicker off it */
static const char *const s_curve_word[APP_CURVES] = {"Linear", "Smooth", "Sharp"};
int app_input_curve_of(const char *word)
{
    for (int i = 1; i < APP_CURVES; i++)
        if (!strcasecmp(word, s_curve_word[i]))
            return i;
    return APP_CURVE_LINEAR;
}
const char *app_input_curve_word(int curve) { return s_curve_word[curve > 0 && curve < APP_CURVES ? curve : 0]; }
double app_input_curve(int curve, double d)
{
    if (curve == APP_CURVE_LINEAR)
        return d;
    d = d < 0 ? 0 : d > 1 ? 1 : d;
    return curve == APP_CURVE_SMOOTH ? d * d : d * (2 - d);
}

/* ---- the mapping engine ---- */
#define LONGEST_VALUE 4096   /* a control's text (longer: cut) */
#define RUMBLE_MS 10000      /* SDL's rumble call's duration (from the vectors: rumble.tsv); the next change or stop ends it */

typedef struct map_name {
    const char *s;           /* in the map's texts */
    int len;
    app_input_ref ref;
    int found;
} map_name;

struct app_input_map {
    char device[160];        /* the device a name without one reads ("" none named) */
    int always;              /* Options/Always Connected */
    struct {
        int root;            /* the text's tree (-1: nothing mapped) */
        double range;        /* KEY/Range, as a fraction (1: none) */
    } ctl[CONTROLS];
    app_stick_cfg stick[2];  /* the main stick, the C-stick */
    double trig_dead, threshold;
    int accel_curve;
    uint32_t gen;            /* the device list the names were found in (app_input_device_gen) */
    int names, names_cap, nodes, nodes_cap;
    map_name *name;
    app_expr_node *node;
    char *text;              /* every control's text, one after another */
};

/* a value that must be a plain number: 1 read, 0 left out */
static int plain_number(const char *s, double *out)
{
    char *end;
    if (!s || !*s)
        return 0;
    const double v = strtod(s, &end);
    while (*end == ' ' || *end == '\t')
        end++;
    if (end == s || *end)
        return 0;
    *out = v;
    return 1;
}

static int number_key(const char *text, const char *key, double *out)
{
    char v[256];
    return find(text, key, v, sizeof v) && plain_number(v, out);
}

/* a percent key as a fraction, or `otherwise` */
static double percent(const char *text, const char *key, double otherwise)
{
    double v;
    return number_key(text, key, &v) ? v / 100 : otherwise;
}

/* a control's Range as a fraction (1: none) */
static double range_of(const char *text, const char *control)
{
    char key[96];
    snprintf(key, sizeof key, "%s/Range", control);
    double v;
    return number_key(text, key, &v) ? v / 100 : 1.0;
}

static void stick_of(const char *text, const char *stick, int main_stick, app_stick_cfg *c)
{
    char key[96], v[LONGEST_VALUE];
    double n;
    app_stick_defaults(c, main_stick);
    snprintf(key, sizeof key, "%s/Dead Zone", stick);
    c->dead_zone = percent(text, key, 0);
    if (c->dead_zone < 0)
        c->dead_zone = 0;
    snprintf(key, sizeof key, "%s/Gate Size", stick);
    c->gate = percent(text, key, c->gate);
    snprintf(key, sizeof key, "%s/Modifier/Range", stick);
    c->modifier = percent(text, key, c->modifier);
    snprintf(key, sizeof key, "%s/Virtual Notches", stick);
    if (number_key(text, key, &n) && n > 0)
        c->notches = n;
    snprintf(key, sizeof key, "%s/Center", stick);
    if (find(text, key, v, sizeof v)) {
        char *end;
        const double x = strtod(v, &end), y = strtod(end, &end);
        while (*end == ' ' || *end == '\t')
            end++;
        if (end != v && !*end)
            c->has_center = 1, c->center_x = x / 100, c->center_y = y / 100;
    }
    snprintf(key, sizeof key, "%s/Calibration", stick);
    if (find(text, key, v, sizeof v)) {
        int k = 0, ok = 1;
        for (char *p = v; *p && ok;) {
            char *end;
            const double s = strtod(p, &end);
            if (end == p)
                ok = 0;
            else if (k < APP_STICK_MOST_SAMPLES)
                c->sample[k++] = s / 100;
            for (p = end; *p == ' ' || *p == '\t'; p++)
                ;
        }
        c->samples = ok ? k : 0;   /* (a value that is not numbers: left out) */
    }
    if (main_stick) {   /* the Advanced page's own (the main stick's): set only when their keys are */
        if (number_key(text, "Piconet/Stick Outer", &n) && n < 100)
            c->has_outer = 1, c->outer = n / 100;
        if (find(text, "Piconet/Stick Curve", v, sizeof v))
            c->curve = app_input_curve_of(v);
    }
}

static int add_name(void *ctx, const char *s, size_t len)
{
    app_input_map *m = ctx;
    if (m->names >= m->names_cap)
        return -1;
    map_name *n = &m->name[m->names];
    n->s = s, n->len = (int)len, n->found = 0;
    memset(&n->ref, 0, sizeof n->ref);
    n->ref.dev = -1;
    return m->names++;
}

app_input_map *app_input_map_load(const char *section_text, const char *device_for_standard)
{
    const char *sec = section_text ? section_text : "";
    static char v[LONGEST_VALUE];   /* (a load is the game thread's or the helper's: one at a time) */
    size_t total = 0;
    for (int k = 0; k < CONTROLS; k++)
        if (find(sec, s_keys_of[k], v, sizeof v))
            total += strlen(v);
    const size_t nodes_cap = total + CONTROLS, names_cap = total + 2 * CONTROLS, text_cap = total + CONTROLS;
    const size_t size = sizeof(app_input_map) + nodes_cap * sizeof(app_expr_node) + names_cap * sizeof(map_name) + text_cap;
    app_input_map *m = calloc(1, size);
    if (!m)
        return NULL;
    m->node = (app_expr_node *)(m + 1);
    m->name = (map_name *)(m->node + nodes_cap);
    m->text = (char *)(m->name + names_cap);
    m->nodes_cap = (int)nodes_cap, m->names_cap = (int)names_cap;
    m->gen = app_input_device_gen - 1;   /* (names found at the first read) */
    if (device_for_standard)
        snprintf(m->device, sizeof m->device, "%s", device_for_standard);
    else if (!find(sec, "Device", m->device, sizeof m->device))
        m->device[0] = 0;
    if (find(sec, "Options/Always Connected", v, sizeof v))
        m->always = !strcasecmp(v, "true") || !strcmp(v, "1");
    size_t at = 0;
    for (int k = 0; k < CONTROLS; k++) {
        m->ctl[k].root = -1;
        m->ctl[k].range = range_of(sec, s_keys_of[k]);
        if (!find(sec, s_keys_of[k], v, sizeof v))
            continue;
        char *t = m->text + at;
        const size_t len = strlen(v);
        memcpy(t, v, len + 1);
        at += len + 1;
        const int names = m->names, nodes = m->nodes;
        const int root = app_expr_parse(t, len, m->node, &m->nodes, m->nodes_cap, add_name, m);
        if (root >= -1) {
            m->ctl[k].root = root;
            continue;
        }
        /* not an expression the mapping reads: the whole text is one input's name (which no device has) */
        m->names = names, m->nodes = nodes;
        size_t n = len;
        while (n && t[n - 1] == ' ')
            n--;
        const int id = add_name(m, t, n);
        app_expr_node *e = &m->node[m->nodes];
        e->op = EX_NAME, e->a = id, e->b = -1, e->num = 0;
        m->ctl[k].root = m->nodes++;
        app_say("input: %s = %s is read as one input's name (not an expression the mapping reads)", s_keys_of[k], t);
    }
    stick_of(sec, "Main Stick", 1, &m->stick[0]);
    stick_of(sec, "C-Stick", 0, &m->stick[1]);
    m->trig_dead = percent(sec, "Triggers/Dead Zone", 0);
    m->threshold = percent(sec, "Triggers/Threshold", 0.9);   /* Slide at: 90 % when left out */
    if (find(sec, "Piconet/Accelerator Curve", v, sizeof v))
        m->accel_curve = app_input_curve_of(v);
    return m;
}

const char *app_input_map_device(const app_input_map *m) { return m ? m->device : ""; }

/* the names found again in the device list as it is now */
static void refresh(app_input_map *m)
{
    if (m->gen == app_input_device_gen)
        return;
    m->gen = app_input_device_gen;
    for (int i = 0; i < m->names; i++) {
        map_name *n = &m->name[i];
        const char *colon = NULL;
        for (int k = n->len - 1; k >= 0 && !colon; k--)
            if (n->s[k] == ':')
                colon = n->s + k;
        if (colon) {   /* DEVICE:Name */
            char dev[160];
            snprintf(dev, sizeof dev, "%.*s", (int)(colon - n->s), n->s);
            n->found = app_input_resolve(dev, colon + 1, (size_t)(n->len - (colon + 1 - n->s)), &n->ref);
        } else
            n->found = app_input_resolve(m->device, n->s, (size_t)n->len, &n->ref);
    }
}

static double name_state(void *ctx, int id)
{
    const map_name *n = &((app_input_map *)ctx)->name[id];
    return n->found ? app_input_ref_state(&n->ref) : 0;
}

/* a control's value: its expression's value times its Range. A Range other than 1 is applied in single precision (from
 * the vectors: stick_main_range80.txt at its rounding edges; with no Range the value stays double, as live.tsv's
 * distances need) */
static double value(app_input_map *m, int k)
{
    if (m->ctl[k].root < 0)
        return 0;
    const double v = app_expr_value(m->node, m->ctl[k].root, name_state, m);
    return m->ctl[k].range == 1 ? v : (double)((float)v * (float)m->ctl[k].range);
}

static int mapped(const app_input_map *m, int k) { return m->ctl[k].root >= 0; }

static int connected(const app_input_map *m)
{
    return m->always || app_input_device_find(m->device) != NULL;
}

static void stick_read(app_input_map *m, int which, app_stick_read *r)
{
    const int up = which ? C_UP : M_UP, down = which ? C_DOWN : M_DOWN, left = which ? C_LEFT : M_LEFT;
    const int right = which ? C_RIGHT : M_RIGHT, mod = which ? C_MOD : M_MOD;
    const double x = value(m, right) - value(m, left), y = value(m, up) - value(m, down);
    app_stick_shape(&m->stick[which], x, y, value(m, mod) >= 0.5, r);
}

void app_input_map_status(app_input_map *m, app_gcpad *out)
{
    memset(out, 0, sizeof *out);
    out->stick_x = out->stick_y = out->substick_x = out->substick_y = 0x80;
    if (!m || !connected(m))
        return;
    refresh(m);
    out->connected = 1;
    static const struct { int ctl; uint16_t bit; } buttons[] = {
        {B_A, APP_PAD_A}, {B_B, APP_PAD_B}, {B_X, APP_PAD_X}, {B_Y, APP_PAD_Y}, {B_Z, APP_PAD_Z},
        {B_START, APP_PAD_START}, {D_UP, APP_PAD_UP}, {D_DOWN, APP_PAD_DOWN}, {D_LEFT, APP_PAD_LEFT},
        {D_RIGHT, APP_PAD_RIGHT}};
    for (size_t i = 0; i < sizeof buttons / sizeof buttons[0]; i++)
        if (value(m, buttons[i].ctl) >= 0.5)
            out->button |= buttons[i].bit;
    out->analog_a = (out->button & APP_PAD_A) ? 0xFF : 0;
    out->analog_b = (out->button & APP_PAD_B) ? 0xFF : 0;
    app_stick_read r;
    stick_read(m, 0, &r);
    app_stick_bytes(&m->stick[0], &r, &out->stick_x, &out->stick_y);
    stick_read(m, 1, &r);
    app_stick_bytes(&m->stick[1], &r, &out->substick_x, &out->substick_y);
    for (int t = 0; t < 2; t++) {   /* L, R */
        const int digital = app_past_dead_zone(value(m, t ? T_R : T_L), m->trig_dead) >= m->threshold;
        const double analog = app_past_dead_zone(value(m, t ? T_RA : T_LA), m->trig_dead);
        const uint8_t byte = digital ? 0xFF : app_trigger_byte(analog);
        if (t)
            out->trigger_r = byte, out->button |= digital ? APP_PAD_R : 0;
        else
            out->trigger_l = byte, out->button |= digital ? APP_PAD_L : 0;
    }
    if (mapped(m, A_ACCEL)) {
        out->has_throttle = 1;
        out->throttle = app_accel_amount(app_past_dead_zone(value(m, A_ACCEL), m->trig_dead), m->accel_curve);
    }
}

void app_input_map_live(app_input_map *m, app_input_live *out)
{
    memset(out, 0, sizeof *out);
    out->accel_raw = out->accel = -1;
    if (!m || !connected(m))
        return;
    refresh(m);
    app_stick_read r;
    stick_read(m, 0, &r);
    out->stick_raw[0] = (float)r.raw_x, out->stick_raw[1] = (float)r.raw_y, out->stick_raw_dist = (float)r.raw_dist;
    out->stick[0] = (float)r.x, out->stick[1] = (float)r.y, out->stick_dist = (float)r.dist;
    out->threshold = (float)m->threshold;
    for (int t = 0; t < 2; t++) {
        const int analog_key = t ? T_RA : T_LA, key = t ? T_R : T_L;
        double v = app_past_dead_zone(value(m, mapped(m, analog_key) ? analog_key : key), m->trig_dead);
        out->trigger[t] = (float)(v > 1 ? 1 : v);
        out->trigger_on[t] = app_past_dead_zone(value(m, key), m->trig_dead) >= m->threshold;
    }
    if (mapped(m, A_ACCEL)) {
        double a = app_past_dead_zone(value(m, A_ACCEL), m->trig_dead);
        a = a > 1 ? 1 : a;
        out->accel_raw = (float)a;
        out->accel = (float)app_input_curve(m->accel_curve, a);
    }
}

/* the motors named in a tree, in the text's order (a left side before its right) */
static void motors(app_input_map *m, int node, uint16_t level)
{
    if (node < 0)
        return;
    const app_expr_node *e = &m->node[node];
    if (e->op == EX_NUM)
        return;
    if (e->op != EX_NAME) {
        motors(m, e->a, level);
        if (e->op >= EX_MUL)
            motors(m, e->b, level);
        return;
    }
    const map_name *n = &m->name[e->a];
    const int which = n->found ? app_input_ref_motor(&n->ref) : 0;
    if (!which || n->ref.dev < 0 || n->ref.dev >= app_input_device_count)
        return;
    app_input_device *d = &app_input_devices[n->ref.dev];
    const uint16_t low = which == 3 ? d->motor_low : level, high = which == 2 ? d->motor_high : level;
    if (low == d->motor_low && high == d->motor_high)
        return;
    d->motor_low = low, d->motor_high = high;
    if (d->joy && app_input_sdl_on)
        app_input_sdl_fns.RumbleJoystick(d->joy, low, high, RUMBLE_MS);
}

void app_input_map_rumble(app_input_map *m, double strength)
{
    if (!m || m->ctl[R_MOTOR].root < 0)
        return;
    refresh(m);
    double level = strength * m->ctl[R_MOTOR].range;
    level = level < 0 ? 0 : level > 1 ? 1 : level;
    motors(m, m->ctl[R_MOTOR].root, (uint16_t)floor(level * 65535 + 0.5));
}

double app_input_map_value(app_input_map *m, const char *key)
{
    if (!m || !connected(m))
        return 0;
    refresh(m);
    for (int k = 0; k < CONTROLS; k++)
        if (!strcasecmp(key, s_keys_of[k]))
            return value(m, k);
    return 0;
}
