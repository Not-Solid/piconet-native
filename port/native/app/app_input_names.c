/* app_input_names.c: what a mapping names (SPEC-input.md "Input names and values"): the inputs of each device by their
 * names, their states now, a device's inputs as a list, its motors, and the capture's watch over a device's inputs.
 *   the keyboard     "DInput/0/Keyboard Mouse": DirectInput's key names (dinput.h's DIK_ constants without the prefix)
 *                    with their scan codes, in the order the vectors list them (vectors/input/device_inputs.tsv), and
 *                    Shift, Ctrl, Alt (either key of the pair)
 *   an SDL gamepad   its buttons by where they are (SDL3's SDL_GamepadButton, in that order: SDL_gamepad.h), the four
 *                    face buttons also as A B X Y by position, the sticks' halves and the triggers; its motors
 *   a joystick       one SDL has no layout for (and a gamepad's own joystick): Button i, Axis i-/+, Hat i N/E/S/W
 * A stick axis is two inputs, its - and + half; an input's state is signed as the axis reads (the other half held reads
 * negative). SDL's axes: a value over 32767 above 0, over 32768 below.
 * Sources: SPEC-input.md, the vectors (device_inputs.tsv: the names, their order, the scan codes), SDL3's headers.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>

#include "app_input_int.h"

/* ---- the keyboard ---- */
static const struct { const char *name; int code; } s_keys[] = {
{"A", 0x1E}, {"B", 0x30}, {"C", 0x2E}, {"D", 0x20}, {"E", 0x12}, {"F", 0x21}, 
{"G", 0x22}, {"H", 0x23}, {"I", 0x17}, {"J", 0x24}, {"K", 0x25}, {"L", 0x26}, 
{"M", 0x32}, {"N", 0x31}, {"O", 0x18}, {"P", 0x19}, {"Q", 0x10}, {"R", 0x13}, 
{"S", 0x1F}, {"T", 0x14}, {"U", 0x16}, {"V", 0x2F}, {"W", 0x11}, {"X", 0x2D}, 
{"Y", 0x15}, {"Z", 0x2C}, {"0", 0x0B}, {"1", 0x02}, {"2", 0x03}, {"3", 0x04}, 
{"4", 0x05}, {"5", 0x06}, {"6", 0x07}, {"7", 0x08}, {"8", 0x09}, {"9", 0x0A}, 
{"UP", 0xC8}, {"DOWN", 0xD0}, {"LEFT", 0xCB}, {"RIGHT", 0xCD}, {"ABNT_C1", 0x73}, {"ABNT_C2", 0x7E}, 
{"ADD", 0x4E}, {"APOSTROPHE", 0x28}, {"APPS", 0xDD}, {"AT", 0x91}, {"AX", 0x96}, {"BACK", 0x0E}, 
{"BACKSLASH", 0x2B}, {"CALCULATOR", 0xA1}, {"CAPITAL", 0x3A}, {"COLON", 0x92}, {"COMMA", 0x33}, {"CONVERT", 0x79}, 
{"DECIMAL", 0x53}, {"DELETE", 0xD3}, {"DIVIDE", 0xB5}, {"EQUALS", 0x0D}, {"ESCAPE", 0x01}, {"F1", 0x3B}, 
{"F2", 0x3C}, {"F3", 0x3D}, {"F4", 0x3E}, {"F5", 0x3F}, {"F6", 0x40}, {"F7", 0x41}, 
{"F8", 0x42}, {"F9", 0x43}, {"F10", 0x44}, {"F11", 0x57}, {"F12", 0x58}, {"F13", 0x64}, 
{"F14", 0x65}, {"F15", 0x66}, {"GRAVE", 0x29}, {"HOME", 0xC7}, {"END", 0xCF}, {"INSERT", 0xD2}, 
{"KANA", 0x70}, {"KANJI", 0x94}, {"MAIL", 0xEC}, {"MEDIASELECT", 0xED}, {"MEDIASTOP", 0xA4}, {"MINUS", 0x0C}, 
{"MULTIPLY", 0x37}, {"MUTE", 0xA0}, {"MYCOMPUTER", 0xEB}, {"NEXTTRACK", 0x99}, {"NOCONVERT", 0x7B}, {"NUMLOCK", 0x45}, 
{"NUMPAD0", 0x52}, {"NUMPAD1", 0x4F}, {"NUMPAD2", 0x50}, {"NUMPAD3", 0x51}, {"NUMPAD4", 0x4B}, {"NUMPAD5", 0x4C}, 
{"NUMPAD6", 0x4D}, {"NUMPAD7", 0x47}, {"NUMPAD8", 0x48}, {"NUMPAD9", 0x49}, {"NUMPADCOMMA", 0xB3}, {"NUMPADENTER", 0x9C}, 
{"NUMPADEQUALS", 0x8D}, {"OEM_102", 0x56}, {"PAUSE", 0xC5}, {"PERIOD", 0x34}, {"PLAYPAUSE", 0xA2}, {"POWER", 0xDE}, 
{"PREVTRACK", 0x90}, {"PRIOR", 0xC9}, {"NEXT", 0xD1}, {"RETURN", 0x1C}, {"LBRACKET", 0x1A}, {"RBRACKET", 0x1B}, 
{"LCONTROL", 0x1D}, {"RCONTROL", 0x9D}, {"LMENU", 0x38}, {"RMENU", 0xB8}, {"LSHIFT", 0x2A}, {"RSHIFT", 0x36}, 
{"LWIN", 0xDB}, {"RWIN", 0xDC}, {"SCROLL", 0x46}, {"SEMICOLON", 0x27}, {"SLASH", 0x35}, {"SLEEP", 0xDF}, 
{"SPACE", 0x39}, {"STOP", 0x95}, {"SUBTRACT", 0x4A}, {"SYSRQ", 0xB7}, {"TAB", 0x0F}, {"UNDERLINE", 0x93}, 
{"UNLABELED", 0x97}, {"VOLUMEDOWN", 0xAE}, {"VOLUMEUP", 0xB0}, {"WAKE", 0xE3}, {"WEBBACK", 0xEA}, {"WEBFAVORITES", 0xE6}, 
{"WEBFORWARD", 0xE9}, {"WEBHOME", 0xB2}, {"WEBREFRESH", 0xE7}, {"WEBSEARCH", 0xE5}, {"WEBSTOP", 0xE8}, {"YEN", 0x7D},
};
#define KEYS ((int)(sizeof s_keys / sizeof s_keys[0]))
/* the pairs, either key: listed after the keys, in this order */
static const struct { const char *name; int left, right; } s_pairs[3] = {
    {"Alt", 0x38, 0xB8}, {"Shift", 0x2A, 0x36}, {"Ctrl", 0x1D, 0x9D}};

int app_input_key_code(const char *name)
{
    for (int i = 0; name && i < KEYS; i++)
        if (!strcmp(name, s_keys[i].name))
            return s_keys[i].code;
    return 0;
}

/* ---- an SDL gamepad ---- */
static const char *const s_buttons[SDL_GAMEPAD_BUTTON_COUNT] = {
    [SDL_GAMEPAD_BUTTON_SOUTH] = "Button S", [SDL_GAMEPAD_BUTTON_EAST] = "Button E",
    [SDL_GAMEPAD_BUTTON_WEST] = "Button W", [SDL_GAMEPAD_BUTTON_NORTH] = "Button N",
    [SDL_GAMEPAD_BUTTON_BACK] = "Back", [SDL_GAMEPAD_BUTTON_GUIDE] = "Guide", [SDL_GAMEPAD_BUTTON_START] = "Start",
    [SDL_GAMEPAD_BUTTON_LEFT_STICK] = "Thumb L", [SDL_GAMEPAD_BUTTON_RIGHT_STICK] = "Thumb R",
    [SDL_GAMEPAD_BUTTON_LEFT_SHOULDER] = "Shoulder L", [SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER] = "Shoulder R",
    [SDL_GAMEPAD_BUTTON_DPAD_UP] = "Pad N", [SDL_GAMEPAD_BUTTON_DPAD_DOWN] = "Pad S",
    [SDL_GAMEPAD_BUTTON_DPAD_LEFT] = "Pad W", [SDL_GAMEPAD_BUTTON_DPAD_RIGHT] = "Pad E",
    [SDL_GAMEPAD_BUTTON_MISC1] = "Misc 1",
    /* the paddles by SDL's own numbers for them (SDL_gamepad.h: the Xbox Elite's P1..P4) */
    [SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1] = "Paddle 1", [SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2] = "Paddle 2",
    [SDL_GAMEPAD_BUTTON_LEFT_PADDLE1] = "Paddle 3", [SDL_GAMEPAD_BUTTON_LEFT_PADDLE2] = "Paddle 4",
    [SDL_GAMEPAD_BUTTON_TOUCHPAD] = "Touchpad"};
/* the face buttons by position as well */
static const struct { const char *name; SDL_GamepadButton b; } s_by_position[4] = {
    {"Button A", SDL_GAMEPAD_BUTTON_SOUTH}, {"Button B", SDL_GAMEPAD_BUTTON_EAST},
    {"Button X", SDL_GAMEPAD_BUTTON_WEST}, {"Button Y", SDL_GAMEPAD_BUTTON_NORTH}};
/* the axes' inputs, in the listed order (device_inputs.tsv): the half by its sign as a stick reads it (y: + is up,
 * SDL's negative) */
static const struct { const char *name; SDL_GamepadAxis axis; int8_t sign; } s_axes[10] = {
    {"Left X-", SDL_GAMEPAD_AXIS_LEFTX, -1}, {"Left X+", SDL_GAMEPAD_AXIS_LEFTX, 1},
    {"Left Y+", SDL_GAMEPAD_AXIS_LEFTY, -1}, {"Left Y-", SDL_GAMEPAD_AXIS_LEFTY, 1},
    {"Right X-", SDL_GAMEPAD_AXIS_RIGHTX, -1}, {"Right X+", SDL_GAMEPAD_AXIS_RIGHTX, 1},
    {"Right Y+", SDL_GAMEPAD_AXIS_RIGHTY, -1}, {"Right Y-", SDL_GAMEPAD_AXIS_RIGHTY, 1},
    {"Trigger L", SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0}, {"Trigger R", SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0}};
static const char s_hat_dir[4] = {'N', 'E', 'S', 'W'};
static const uint8_t s_hat_bit[4] = {SDL_HAT_UP, SDL_HAT_RIGHT, SDL_HAT_DOWN, SDL_HAT_LEFT};

enum { K_NONE, K_KEY, K_PAIR, K_PAD_BUTTON, K_PAD_AXIS, K_JOY_BUTTON, K_JOY_AXIS, K_JOY_HAT, K_MOTOR };

static int index_of(const app_input_device *d) { return d ? (int)(d - app_input_devices) : -1; }

/* "Button 3" -> 3 (a whole number after the word and one space), -1 otherwise */
static int numbered(const char *name, size_t len, const char *word, const char **rest)
{
    const size_t w = strlen(word);
    if (len <= w + 1 || strncmp(name, word, w) || name[w] != ' ')
        return -1;
    size_t k = w + 1;
    int v = 0;
    if (name[k] < '0' || name[k] > '9')
        return -1;
    for (; k < len && name[k] >= '0' && name[k] <= '9'; k++)
        if ((v = v * 10 + (name[k] - '0')) > 100000)
            return -1;
    *rest = name + k;
    return v;
}

/* the raw joystick's names (a joystick SDL has no layout for, or a gamepad's own) */
static int resolve_joystick(const app_input_device *d, const char *name, size_t len, app_input_ref *r)
{
    const app_input_sdl *f = &app_input_sdl_fns;
    const char *rest;
    int i;
    if ((i = numbered(name, len, "Button", &rest)) >= 0 && rest == name + len && i < f->GetNumJoystickButtons(d->joy)) {
        r->kind = K_JOY_BUTTON, r->a = (int16_t)i;
        return 1;
    }
    if ((i = numbered(name, len, "Axis", &rest)) >= 0 && rest + 1 == name + len && (*rest == '+' || *rest == '-') &&
        i < f->GetNumJoystickAxes(d->joy)) {
        r->kind = K_JOY_AXIS, r->a = (int16_t)i, r->sign = *rest == '+' ? 1 : -1;
        return 1;
    }
    if ((i = numbered(name, len, "Hat", &rest)) >= 0 && rest + 2 == name + len && rest[0] == ' ' &&
        i < f->GetNumJoystickHats(d->joy))
        for (int k = 0; k < 4; k++)
            if (rest[1] == s_hat_dir[k]) {
                r->kind = K_JOY_HAT, r->a = (int16_t)i, r->b = s_hat_bit[k];
                return 1;
            }
    return 0;
}

static int same(const char *a, size_t len, const char *b) { return strlen(b) == len && !strncmp(a, b, len); }

int app_input_resolve(const char *device_id, const char *name, size_t len, app_input_ref *r)
{
    memset(r, 0, sizeof *r);
    r->dev = -1;
    const app_input_device *d = app_input_device_find(device_id);
    if (!d)
        return 0;
    r->dev = index_of(d);
    if (d->keyboard) {
        for (int i = 0; i < KEYS; i++)
            if (same(name, len, s_keys[i].name)) {
                r->kind = K_KEY, r->a = (int16_t)s_keys[i].code;
                return 1;
            }
        for (int i = 0; i < 3; i++)
            if (same(name, len, s_pairs[i].name)) {
                r->kind = K_PAIR, r->a = (int16_t)s_pairs[i].left, r->b = (int16_t)s_pairs[i].right;
                return 1;
            }
        return r->kind = K_NONE, 0;
    }
    if (!app_input_sdl_on || !d->joy)
        return 0;
    const app_input_sdl *f = &app_input_sdl_fns;
    if (d->pad) {
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
            if (s_buttons[b] && same(name, len, s_buttons[b]) && f->GamepadHasButton(d->pad, (SDL_GamepadButton)b)) {
                r->kind = K_PAD_BUTTON, r->a = (int16_t)b;
                return 1;
            }
        for (int k = 0; k < 4; k++)
            if (same(name, len, s_by_position[k].name) && f->GamepadHasButton(d->pad, s_by_position[k].b)) {
                r->kind = K_PAD_BUTTON, r->a = (int16_t)s_by_position[k].b;
                return 1;
            }
        for (int k = 0; k < 10; k++)
            if (same(name, len, s_axes[k].name) && f->GamepadHasAxis(d->pad, s_axes[k].axis)) {
                r->kind = K_PAD_AXIS, r->a = (int16_t)s_axes[k].axis, r->sign = s_axes[k].sign;
                return 1;
            }
    }
    static const char *const motors[3] = {"Motor", "Motor L", "Motor R"};
    for (int k = 0; k < 3; k++)
        if (same(name, len, motors[k])) {
            r->kind = K_MOTOR, r->a = (int16_t)k;
            return 1;
        }
    if (resolve_joystick(d, name, len, r))
        return 1;
    r->kind = K_NONE;
    return 0;
}

/* an SDL axis value as a half: over 32767 above 0, over 32768 below (signed) */
static double half(Sint16 v) { return v > 0 ? v / 32767.0 : v / 32768.0; }

double app_input_ref_state(const app_input_ref *r)
{
    if (r->dev < 0 || r->dev >= app_input_device_count || r->kind == K_NONE || r->kind == K_MOTOR)
        return 0;
    const app_input_device *d = &app_input_devices[r->dev];
    const app_input_sdl *f = &app_input_sdl_fns;
    switch (r->kind) {
    case K_KEY: return app_input_key(r->a) ? 1 : 0;
    case K_PAIR: return app_input_key(r->a) || app_input_key(r->b) ? 1 : 0;
    default: break;
    }
    if (!app_input_sdl_on)
        return 0;
    switch (r->kind) {
    case K_PAD_BUTTON: return d->pad && f->GetGamepadButton(d->pad, (SDL_GamepadButton)r->a) ? 1 : 0;
    case K_PAD_AXIS: {
        if (!d->pad)
            return 0;
        const double v = half(f->GetGamepadAxis(d->pad, (SDL_GamepadAxis)r->a));
        return r->sign < 0 ? -v : v;
    }
    case K_JOY_BUTTON: return d->joy && f->GetJoystickButton(d->joy, r->a) ? 1 : 0;
    case K_JOY_AXIS: {
        if (!d->joy)
            return 0;
        const double v = half(f->GetJoystickAxis(d->joy, r->a));
        return r->sign < 0 ? -v : v;
    }
    case K_JOY_HAT: return d->joy && (f->GetJoystickHat(d->joy, r->a) & r->b) ? 1 : 0;
    default: return 0;
    }
}

int app_input_ref_motor(const app_input_ref *r) { return r->kind == K_MOTOR ? 1 + r->a : 0; }

double app_input_named_state(const char *device_id, const char *name)
{
    app_input_ref r;
    if (!name || !app_input_resolve(device_id, name, strlen(name), &r))
        return 0;
    return app_input_ref_state(&r);
}

/* ---- a device's inputs as a list ---- */
/* the i-th input of d: its name (into name) and its reference; 0 past the end */
static int nth(const app_input_device *d, int i, char *name, size_t size, app_input_ref *r)
{
    memset(r, 0, sizeof *r);
    r->dev = index_of(d);
    if (d->keyboard) {
        if (i < KEYS) {
            snprintf(name, size, "%s", s_keys[i].name);
            r->kind = K_KEY, r->a = (int16_t)s_keys[i].code;
            return 1;
        }
        if ((i -= KEYS) < 3) {
            snprintf(name, size, "%s", s_pairs[i].name);
            r->kind = K_PAIR, r->a = (int16_t)s_pairs[i].left, r->b = (int16_t)s_pairs[i].right;
            return 1;
        }
        return 0;
    }
    if (!app_input_sdl_on || !d->joy || i < 0)
        return 0;
    const app_input_sdl *f = &app_input_sdl_fns;
    if (d->pad) {
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
            if (s_buttons[b] && f->GamepadHasButton(d->pad, (SDL_GamepadButton)b) && i-- == 0) {
                snprintf(name, size, "%s", s_buttons[b]);
                r->kind = K_PAD_BUTTON, r->a = (int16_t)b;
                return 1;
            }
        for (int k = 0; k < 10; k++)
            if (f->GamepadHasAxis(d->pad, s_axes[k].axis) && i-- == 0) {
                snprintf(name, size, "%s", s_axes[k].name);
                r->kind = K_PAD_AXIS, r->a = (int16_t)s_axes[k].axis, r->sign = s_axes[k].sign;
                return 1;
            }
        return 0;
    }
    const int nb = f->GetNumJoystickButtons(d->joy), na = f->GetNumJoystickAxes(d->joy), nh = f->GetNumJoystickHats(d->joy);
    if (i < nb) {
        snprintf(name, size, "Button %d", i);
        r->kind = K_JOY_BUTTON, r->a = (int16_t)i;
        return 1;
    }
    i -= nb > 0 ? nb : 0;
    if (i < 2 * na) {
        snprintf(name, size, "Axis %d%c", i / 2, i % 2 ? '+' : '-');
        r->kind = K_JOY_AXIS, r->a = (int16_t)(i / 2), r->sign = i % 2 ? 1 : -1;
        return 1;
    }
    i -= na > 0 ? 2 * na : 0;
    if (i < 4 * nh) {
        snprintf(name, size, "Hat %d %c", i / 4, s_hat_dir[i % 4]);
        r->kind = K_JOY_HAT, r->a = (int16_t)(i / 4), r->b = s_hat_bit[i % 4];
        return 1;
    }
    return 0;
}

int app_input_device_inputs(const app_input_device *d)
{
    if (!d)
        return 0;
    if (d->keyboard)
        return KEYS + 3;
    if (!app_input_sdl_on || !d->joy)
        return 0;
    int n = 0;
    char name[64];
    app_input_ref r;
    while (nth(d, n, name, sizeof name, &r))
        n++;
    return n;
}

int app_input_device_input(const app_input_device *d, int i, char *name, size_t size, double *state)
{
    app_input_ref r;
    char n[64];
    if (!d || i < 0 || !nth(d, i, n, sizeof n, &r)) {
        if (size)
            name[0] = 0;
        *state = 0;
        return 0;
    }
    snprintf(name, size, "%s", n);
    *state = app_input_ref_state(&r);
    return 1;
}

int app_input_device_rumble(const app_input_device *d)
{
    if (!d || d->keyboard || !d->joy || !app_input_sdl_on)
        return 0;
    const app_input_sdl *f = &app_input_sdl_fns;
    const SDL_PropertiesID p = f->GetJoystickProperties(d->joy);
    return (p && f->GetBooleanProperty(p, SDL_PROP_JOYSTICK_CAP_RUMBLE_BOOLEAN, false)) || f->IsJoystickHaptic(d->joy);
}

/* ---- the capture's watch ("press to set"; SPEC-input.md "The capture") ----
 * An input is taken when its state rose more than DETECT above where it was at the start. One held at the start (either
 * way: more than DETECT off rest) counts only after it has come back within DETECT of rest. Of the inputs that qualify
 * in one look, the first in the device's list. */
#define DETECT 0.55   /* from the vectors (capture_helper.tsv: an axis taken at 18100/32768, not at 18000; a trigger
                       * resting at 5000 taken at 23200/32767, not at 23000) */
int app_input_watch_start(app_input_watch *w, const char *device_id)
{
    memset(w, 0, sizeof *w);
    snprintf(w->device, sizeof w->device, "%s", device_id ? device_id : "");
    const app_input_device *d = app_input_device_find(w->device);
    if (!d)
        return -1;
    char name[64];
    for (int i = 0; i < APP_INPUT_WATCH_MOST; i++) {
        app_input_ref r;
        if (!nth(d, i, name, sizeof name, &r))
            break;
        const double s = app_input_ref_state(&r);
        w->before[i] = s;
        w->held[i] = s > DETECT || s < -DETECT;
        w->n = i + 1;
    }
    return 0;
}

int app_input_watch_step(app_input_watch *w, char *name, size_t size)
{
    const app_input_device *d = app_input_device_find(w->device);
    if (!d)
        return -1;
    char n[64];
    for (int i = 0; i < w->n; i++) {
        app_input_ref r;
        if (!nth(d, i, n, sizeof n, &r))
            break;
        const double s = app_input_ref_state(&r);
        if (w->held[i]) {
            if (s <= DETECT && s >= -DETECT)
                w->held[i] = 0;   /* let go: it counts from the next look */
            continue;
        }
        if (s - w->before[i] > DETECT) {
            const char *parent = n;
            if (d->keyboard)   /* a key of a pair: the pair's name (the parent-most) */
                for (int k = 0; k < 3; k++)
                    if (r.a == s_pairs[k].left || r.a == s_pairs[k].right)
                        parent = s_pairs[k].name;
            snprintf(name, size, "%s", parent);
            return 1;
        }
    }
    return 0;
}

void app_input_capture_expr(const char *name, char *expr, size_t size)
{
    int letters = name[0] != 0;
    for (const char *c = name; *c; c++)
        letters &= (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z');
    snprintf(expr, size, letters ? "%s" : "`%s`", name);
}

/* ---- the controller helper's capture ({"do":"capture"}: SPEC-input.md "The helper's capture") ----
 * One at a time: a new one ends the one still running first, said with nothing. The wait limited to 500 ms ..
 * `longest`; an empty device: no capture, nothing said; a device that is not there or has no inputs: said at once with
 * nothing. Then at each of the helper's reads: the first input found is said, or nothing once the wait is over or the
 * device went. `say` is told (id, device, input, expression), the last two NULL for nothing. */
void app_input_hcap_start(app_input_hcap *c, const char *device, int ms, int longest, int id, double now, app_input_hcap_say say)
{
    if (c->on) {
        c->on = 0;
        say(c->id, c->watch.device, NULL, NULL);
    }
    if (!device || !device[0])
        return;
    ms = ms < 500 ? 500 : ms > longest ? longest : ms;
    if (app_input_watch_start(&c->watch, device) != 0 || c->watch.n == 0) {
        say(id, device, NULL, NULL);
        return;
    }
    c->on = 1, c->id = id, c->until = now + ms;
}

void app_input_hcap_tick(app_input_hcap *c, double now, app_input_hcap_say say)
{
    if (!c->on)
        return;
    char name[64], expr[80];
    const int r = app_input_watch_step(&c->watch, name, sizeof name);
    if (r == 1) {
        c->on = 0;
        app_input_capture_expr(name, expr, sizeof expr);
        say(c->id, c->watch.device, name, expr);
    } else if (r < 0 || now > c->until) {
        c->on = 0;
        say(c->id, c->watch.device, NULL, NULL);
    }
}
