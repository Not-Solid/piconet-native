/* app_input_map.c: a controller port's mapping, as the recomp's Dolphin reads and applies it (app_input.h).
 *
 *   the file     [GCPadN] of Config/GCPadNew.ini, the launcher's keys (ControllerSettings.cs PadControls): Device,
 *                Buttons/A..Start, the D-Pad, Main Stick and C-Stick keys (directions, Modifier, Calibration, Center, Dead
 *                Zone, Gate Size, Virtual Notches, Modifier/Range), Triggers/L, R, L-Analog, R-Analog (Threshold,
 *                Dead Zone), Rumble/Motor, Options/Always Connected; any control's /Range
 *   expressions  ExpressionParser.cpp's language: `DEVICE:Input` or `Input` (the port's device), barewords, numbers and
 *                'literals', ! (not), unary - and +, * / %, + -, < >, & (min), ^, | (max), the comma; parentheses;
 *                C comments. A text that does not parse is one bareword, as there. Functions (toggle(), ...) are
 *                not read: such a control is that one name, which no device has (said once)
 *   input names  SDLGamepad.cpp's for an SDL device: Button S/E/W/N (and Button A/B/X/Y positionally), Back, Guide,
 *                Start, Thumb L/R, Shoulder L/R, Pad N/S/W/E, Misc 1, Paddle 1-4, Touchpad; Left/Right X/Y +/- (the
 *                vertical axes inverted, as XInput), Trigger L/R; the joystick's own Button i, Axis i+/-, Hat i N/E/S/W;
 *                outputs Motor, Motor L, Motor R. The keyboard: DInput's key names (NamedKeys.h) and Shift, Ctrl, Alt
 *   the maths    GCPadEmu::GetInput: Buttons (rounded), MixedTriggers (threshold 90 %, dead zone), the two
 *                OctagonAnalogSticks through ReshapableInput::Reshape (calibration, centre, gate, virtual notches,
 *                modifier, dead zone), MapFloat to the bus's bytes
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_input_int.h"

#define TAU 6.283185307179586476925286766559
#define PI 3.1415926535897932384626433832795

/* ---- the standard layouts (ControllerSettings.cs StandardLayouts.Keyboard, .Gamepad) ---- */
const char app_input_layout_keyboard[] =
    "Buttons/A = `X`\nButtons/B = `Z`\nButtons/X = `C`\nButtons/Y = `S`\nButtons/Z = `D`\nButtons/Start = `RETURN`\n"
    "Main Stick/Up = `UP`\nMain Stick/Down = `DOWN`\nMain Stick/Left = `LEFT`\nMain Stick/Right = `RIGHT`\n"
    "Main Stick/Modifier = `Shift`\nMain Stick/Calibration = 100.00 141.42 100.00 141.42 100.00 141.42 100.00 141.42\n"
    "C-Stick/Up = `I`\nC-Stick/Down = `K`\nC-Stick/Left = `J`\nC-Stick/Right = `L`\nC-Stick/Modifier = `Ctrl`\n"
    "C-Stick/Calibration = 100.00 141.42 100.00 141.42 100.00 141.42 100.00 141.42\n"
    "Triggers/L = `Q`\nTriggers/R = `W`\nD-Pad/Up = `T`\nD-Pad/Down = `G`\nD-Pad/Left = `F`\nD-Pad/Right = `H`\n";
/* GCPadEmu.cpp GCPad::LoadDefaults (Windows' names): a port the settings leave unset, as Dolphin reads it; an empty
 * section first (every other setting its default), the device the default one (the keyboard), both sticks calibrated
 * to SquareStickGate(1.0) (its 8 samples: 1 on the axes, sqrt 2 between). (The launcher's keyboard layout is the same
 * controls; this one is Dolphin's own.) */
const char app_input_layout_dolphin[] =
    "Buttons/A = `X`\nButtons/B = `Z`\nButtons/X = `C`\nButtons/Y = `S`\nButtons/Z = `D`\nButtons/Start = `RETURN`\n"
    "D-Pad/Up = `T`\nD-Pad/Down = `G`\nD-Pad/Left = `F`\nD-Pad/Right = `H`\n"
    "C-Stick/Up = `I`\nC-Stick/Down = `K`\nC-Stick/Left = `J`\nC-Stick/Right = `L`\nC-Stick/Modifier = `Ctrl`\n"
    "Main Stick/Up = `UP`\nMain Stick/Down = `DOWN`\nMain Stick/Left = `LEFT`\nMain Stick/Right = `RIGHT`\n"
    "Main Stick/Modifier = `Shift`\n"
    "C-Stick/Calibration = 100.00 141.42 100.00 141.42 100.00 141.42 100.00 141.42\n"
    "Main Stick/Calibration = 100.00 141.42 100.00 141.42 100.00 141.42 100.00 141.42\n"
    "Triggers/L = `Q`\nTriggers/R = `W`\n";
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

/* ---- DInput's key names (NamedKeys.h) and their codes (dinput.h DIK_*) ---- */
static const struct { const char *name; uint8_t dik; } s_keys[] = {
    {"A", 0x1E}, {"B", 0x30}, {"C", 0x2E}, {"D", 0x20}, {"E", 0x12}, {"F", 0x21}, {"G", 0x22}, {"H", 0x23},
    {"I", 0x17}, {"J", 0x24}, {"K", 0x25}, {"L", 0x26}, {"M", 0x32}, {"N", 0x31}, {"O", 0x18}, {"P", 0x19},
    {"Q", 0x10}, {"R", 0x13}, {"S", 0x1F}, {"T", 0x14}, {"U", 0x16}, {"V", 0x2F}, {"W", 0x11}, {"X", 0x2D},
    {"Y", 0x15}, {"Z", 0x2C}, {"0", 0x0B}, {"1", 0x02}, {"2", 0x03}, {"3", 0x04}, {"4", 0x05}, {"5", 0x06},
    {"6", 0x07}, {"7", 0x08}, {"8", 0x09}, {"9", 0x0A}, {"UP", 0xC8}, {"DOWN", 0xD0}, {"LEFT", 0xCB},
    {"RIGHT", 0xCD}, {"ABNT_C1", 0x73}, {"ABNT_C2", 0x7E}, {"ADD", 0x4E}, {"APOSTROPHE", 0x28}, {"APPS", 0xDD},
    {"AT", 0x91}, {"AX", 0x96}, {"BACK", 0x0E}, {"BACKSLASH", 0x2B}, {"CALCULATOR", 0xA1}, {"CAPITAL", 0x3A},
    {"COLON", 0x92}, {"COMMA", 0x33}, {"CONVERT", 0x79}, {"DECIMAL", 0x53}, {"DELETE", 0xD3}, {"DIVIDE", 0xB5},
    {"EQUALS", 0x0D}, {"ESCAPE", 0x01}, {"F1", 0x3B}, {"F2", 0x3C}, {"F3", 0x3D}, {"F4", 0x3E}, {"F5", 0x3F},
    {"F6", 0x40}, {"F7", 0x41}, {"F8", 0x42}, {"F9", 0x43}, {"F10", 0x44}, {"F11", 0x57}, {"F12", 0x58},
    {"F13", 0x64}, {"F14", 0x65}, {"F15", 0x66}, {"GRAVE", 0x29}, {"HOME", 0xC7}, {"END", 0xCF},
    {"INSERT", 0xD2}, {"KANA", 0x70}, {"KANJI", 0x94}, {"MAIL", 0xEC}, {"MEDIASELECT", 0xED},
    {"MEDIASTOP", 0xA4}, {"MINUS", 0x0C}, {"MULTIPLY", 0x37}, {"MUTE", 0xA0}, {"MYCOMPUTER", 0xEB},
    {"NEXTTRACK", 0x99}, {"NOCONVERT", 0x7B}, {"NUMLOCK", 0x45}, {"NUMPAD0", 0x52}, {"NUMPAD1", 0x4F},
    {"NUMPAD2", 0x50}, {"NUMPAD3", 0x51}, {"NUMPAD4", 0x4B}, {"NUMPAD5", 0x4C}, {"NUMPAD6", 0x4D},
    {"NUMPAD7", 0x47}, {"NUMPAD8", 0x48}, {"NUMPAD9", 0x49}, {"NUMPADCOMMA", 0xB3}, {"NUMPADENTER", 0x9C},
    {"NUMPADEQUALS", 0x8D}, {"OEM_102", 0x56}, {"PAUSE", 0xC5}, {"PERIOD", 0x34}, {"PLAYPAUSE", 0xA2},
    {"POWER", 0xDE}, {"PREVTRACK", 0x90}, {"PRIOR", 0xC9}, {"NEXT", 0xD1}, {"RETURN", 0x1C},
    {"LBRACKET", 0x1A}, {"RBRACKET", 0x1B}, {"LCONTROL", 0x1D}, {"RCONTROL", 0x9D}, {"LMENU", 0x38},
    {"RMENU", 0xB8}, {"LSHIFT", 0x2A}, {"RSHIFT", 0x36}, {"LWIN", 0xDB}, {"RWIN", 0xDC}, {"SCROLL", 0x46},
    {"SEMICOLON", 0x27}, {"SLASH", 0x35}, {"SLEEP", 0xDF}, {"SPACE", 0x39}, {"STOP", 0x95},
    {"SUBTRACT", 0x4A}, {"SYSRQ", 0xB7}, {"TAB", 0x0F}, {"UNDERLINE", 0x93}, {"UNLABELED", 0x97},
    {"VOLUMEDOWN", 0xAE}, {"VOLUMEUP", 0xB0}, {"WAKE", 0xE3}, {"WEBBACK", 0xEA}, {"WEBFAVORITES", 0xE6},
    {"WEBFORWARD", 0xE9}, {"WEBHOME", 0xB2}, {"WEBREFRESH", 0xE7}, {"WEBSEARCH", 0xE5}, {"WEBSTOP", 0xE8},
    {"YEN", 0x7D},
};
int app_input_key_code(const char *name)
{
    for (size_t i = 0; name && i < sizeof s_keys / sizeof s_keys[0]; i++)
        if (!strcmp(name, s_keys[i].name))
            return s_keys[i].dik;
    return 0;
}
/* DInputKeyboardMouse.cpp's combined inputs */
static const struct { const char *name; uint8_t a, b; } s_combined[] = {
    {"Alt", 0x38, 0xB8}, {"Shift", 0x2A, 0x36}, {"Ctrl", 0x1D, 0x9D}};

/* SDLGamepad.h's names */
static const char *const s_button_names[] = {
    "Button S", "Button E", "Button W", "Button N", "Back", "Guide", "Start", "Thumb L", "Thumb R", "Shoulder L",
    "Shoulder R", "Pad N", "Pad S", "Pad W", "Pad E", "Misc 1", "Paddle 1", "Paddle 2", "Paddle 3", "Paddle 4",
    "Touchpad"};
static const char *const s_axis_names[] = {"Left X", "Left Y", "Right X", "Right Y", "Trigger L", "Trigger R"};

/* ---- an input or an output of a device, by name ---- */
enum { IN_NONE, IN_GP_BUTTON, IN_GP_AXIS, IN_JOY_BUTTON, IN_JOY_AXIS, IN_JOY_HAT, IN_KEY, IN_KEYS2,
       OUT_MOTOR, OUT_MOTOR_L, OUT_MOTOR_R };
typedef struct { int kind, index, arg; } binding;   /* arg: an axis's range sign, a hat's direction, a second key */

static int resolve(const app_input_device *d, const char *name, binding *b)
{
    b->kind = IN_NONE;
    if (d->keyboard) {
        for (size_t i = 0; i < sizeof s_keys / sizeof s_keys[0]; i++)
            if (!strcmp(name, s_keys[i].name))
                return b->kind = IN_KEY, b->index = s_keys[i].dik, 1;
        for (size_t i = 0; i < sizeof s_combined / sizeof s_combined[0]; i++)
            if (!strcmp(name, s_combined[i].name))
                return b->kind = IN_KEYS2, b->index = s_combined[i].a, b->arg = s_combined[i].b, 1;
        return 0;
    }
    const app_input_sdl *f = &app_input_sdl_fns;
    if (!strcmp(name, "Motor"))
        return b->kind = OUT_MOTOR, 1;
    if (!strcmp(name, "Motor L"))
        return b->kind = OUT_MOTOR_L, 1;
    if (!strcmp(name, "Motor R"))
        return b->kind = OUT_MOTOR_R, 1;
    if (d->pad) {
        for (int i = 0; i < (int)(sizeof s_button_names / sizeof s_button_names[0]); i++)
            if (!strcmp(name, s_button_names[i]) && f->GamepadHasButton(d->pad, (SDL_GamepadButton)i))
                return b->kind = IN_GP_BUTTON, b->index = i, 1;
        /* positional XInput names (Gamepad::Button::IsMatchingName) */
        static const char *const xinput[] = {"Button A", "Button B", "Button X", "Button Y"};
        for (int i = 0; i < 4; i++)
            if (!strcmp(name, xinput[i]) && f->GamepadHasButton(d->pad, (SDL_GamepadButton)i))
                return b->kind = IN_GP_BUTTON, b->index = i, 1;
        for (int i = 0; i < 6; i++) {
            const size_t n = strlen(s_axis_names[i]);
            if (strncmp(name, s_axis_names[i], n) != 0 || !f->GamepadHasAxis(d->pad, (SDL_GamepadAxis)i))
                continue;
            if (i >= 4) {   /* the triggers: one input, no sign */
                if (name[n] == 0)
                    return b->kind = IN_GP_AXIS, b->index = i, b->arg = 1, 1;
                continue;
            }
            if ((name[n] == '+' || name[n] == '-') && name[n + 1] == 0) {
                int negative = name[n] == '-';
                if (i % 2 == 1)   /* "Respect XInput: the vertical axes are inverted on SDL" */
                    negative = !negative;
                return b->kind = IN_GP_AXIS, b->index = i, b->arg = negative ? -1 : 1, 1;
            }
        }
    }
    int i;
    char c, end;
    if (sscanf(name, "Button %d%c", &i, &end) == 1 && i >= 0 && i < f->GetNumJoystickButtons(d->joy))
        return b->kind = IN_JOY_BUTTON, b->index = i, 1;
    if (sscanf(name, "Axis %d%c%c", &i, &c, &end) == 2 && (c == '+' || c == '-') && i >= 0 &&
        i < f->GetNumJoystickAxes(d->joy))
        return b->kind = IN_JOY_AXIS, b->index = i, b->arg = c == '-' ? -1 : 1, 1;
    if (sscanf(name, "Hat %d %c%c", &i, &c, &end) == 2 && i >= 0 && i < f->GetNumJoystickHats(d->joy)) {
        const char *dirs = "NESW", *p = strchr(dirs, c);
        if (p && c)
            return b->kind = IN_JOY_HAT, b->index = i, b->arg = (int)(p - dirs), 1;
    }
    return 0;
}

static double input_state(const app_input_device *d, const binding *b)
{
    const app_input_sdl *f = &app_input_sdl_fns;
    switch (b->kind) {
    case IN_KEY: return app_input_key(b->index);
    case IN_KEYS2: return app_input_key(b->index) > app_input_key(b->arg) ? app_input_key(b->index) : app_input_key(b->arg);
    case IN_GP_BUTTON: return f->GetGamepadButton(d->pad, (SDL_GamepadButton)b->index) ? 1.0 : 0.0;
    case IN_GP_AXIS:
        return (double)f->GetGamepadAxis(d->pad, (SDL_GamepadAxis)b->index) / (b->arg < 0 ? -32768.0 : 32767.0);
    case IN_JOY_BUTTON: return f->GetJoystickButton(d->joy, b->index) ? 1.0 : 0.0;
    case IN_JOY_AXIS: return (double)f->GetJoystickAxis(d->joy, b->index) / (b->arg < 0 ? -32768.0 : 32767.0);
    case IN_JOY_HAT: return (f->GetJoystickHat(d->joy, b->index) & (1 << b->arg)) ? 1.0 : 0.0;
    default: return 0;
    }
}

/* Gamepad::Rumble / CombinedMotor: a motor's state 0..1 to SDL's 0..65535, sent when it changed */
static void output_state(app_input_device *d, const binding *b, double state)
{
    if (!d->joy)
        return;
    const long v = lround((state < 0 ? 0 : state > 1 ? 1 : state) * 65535.0);
    uint16_t lo = d->motor_low, hi = d->motor_high;
    if (b->kind == OUT_MOTOR || b->kind == OUT_MOTOR_L)
        lo = (uint16_t)v;
    if (b->kind == OUT_MOTOR || b->kind == OUT_MOTOR_R)
        hi = (uint16_t)v;
    if (lo == d->motor_low && hi == d->motor_high)
        return;
    d->motor_low = lo, d->motor_high = hi;
    app_input_sdl_fns.RumbleJoystick(d->joy, lo, hi, 1000 * 10);   /* CoreDevice.h RUMBLE_LENGTH_MS */
}

/* ---- a device's inputs in a list (the controller helper's capture: InputDetector over Device::Inputs()) ----
 * In Dolphin's order: the keyboard's named keys, then its combined Alt, Shift, Ctrl (DInputKeyboardMouse.cpp); an SDL
 * gamepad's buttons and axes (each stick axis as its - then its + input, a trigger one), a joystick SDL has no layout for
 * its Button i, Axis i-/+ and Hat i N/E/S/W (SDLGamepad.cpp). Each is found again by its name, as a mapping finds it. */
static int list_input(const app_input_device *d, int i, char *name, size_t size)
{
    const app_input_sdl *f = &app_input_sdl_fns;
    if (d->keyboard) {
        const int nk = (int)(sizeof s_keys / sizeof s_keys[0]), nc = (int)(sizeof s_combined / sizeof s_combined[0]);
        if (i < nk)
            return snprintf(name, size, "%s", s_keys[i].name), 1;
        if (i < nk + nc)
            return snprintf(name, size, "%s", s_combined[i - nk].name), 1;
        return 0;
    }
    if (!app_input_sdl_on)
        return 0;
    int k = 0;
    if (d->pad) {
        for (int b = 0; b < (int)(sizeof s_button_names / sizeof s_button_names[0]); b++)
            if (f->GamepadHasButton(d->pad, (SDL_GamepadButton)b) && k++ == i)
                return snprintf(name, size, "%s", s_button_names[b]), 1;
        for (int a = 0; a < 6; a++) {
            if (!f->GamepadHasAxis(d->pad, (SDL_GamepadAxis)a))
                continue;
            if (a >= 4) {
                if (k++ == i)
                    return snprintf(name, size, "%s", s_axis_names[a]), 1;
                continue;
            }
            for (int r = 0; r < 2; r++) {   /* the -32768 input, then the 32767 one; "the vertical axes are inverted" */
                const int negative = (r == 0) != (a % 2 == 1);
                if (k++ == i)
                    return snprintf(name, size, "%s%c", s_axis_names[a], negative ? '-' : '+'), 1;
            }
        }
        return 0;
    }
    const int nb = f->GetNumJoystickButtons(d->joy), na = f->GetNumJoystickAxes(d->joy), nh = f->GetNumJoystickHats(d->joy);
    if (i < nb)
        return snprintf(name, size, "Button %d", i), 1;
    i -= nb > 0 ? nb : 0;
    if (i < 2 * na)
        return snprintf(name, size, "Axis %d%c", i / 2, i % 2 ? '+' : '-'), 1;
    i -= na > 0 ? 2 * na : 0;
    if (i < 4 * nh)
        return snprintf(name, size, "Hat %d %c", i / 4, "NESW"[i % 4]), 1;
    return 0;
}

int app_input_device_inputs(const app_input_device *d)
{
    char name[64];
    int n = 0;
    while (list_input(d, n, name, sizeof name))
        n++;
    return n;
}

int app_input_device_input(const app_input_device *d, int i, char *name, size_t size, double *state)
{
    binding b;
    if (!list_input(d, i, name, size) || !resolve(d, name, &b))
        return 0;
    *state = input_state(d, &b);
    return 1;
}

/* the device has outputs (Dolphin: a motor where SDL says it rumbles, effects where it has haptics); the keyboard none */
int app_input_device_rumble(const app_input_device *d)
{
    const app_input_sdl *f = &app_input_sdl_fns;
    if (d->keyboard || !d->joy || !app_input_sdl_on)
        return 0;
    return f->GetBooleanProperty(f->GetJoystickProperties(d->joy), SDL_PROP_JOYSTICK_CAP_RUMBLE_BOOLEAN, false) ||
           f->IsJoystickHaptic(d->joy);
}

/* ---- expressions ---- */
enum { E_CONTROL, E_LITERAL, E_NOT, E_NEG, E_BIN };
enum { T_EOF, T_LP, T_RP, T_NOT, T_CONTROL, T_LITERAL, T_BAREWORD, T_AND, T_OR, T_XOR, T_ADD, T_SUB, T_MUL, T_DIV,
       T_MOD, T_LT, T_GT, T_COMMA, T_BAD };
typedef struct node {
    int kind, op, a, b;
    double value;
    char device[160];   /* "" the port's device */
    char name[64];
    binding bind;
    int dev;            /* app_input_devices index, -1 none */
    uint32_t gen;       /* the device list's generation it was resolved for (0: never) */
} node;
#define EXPR_NODES 48
typedef struct expr {
    node n[EXPR_NODES];
    int count, root;    /* root -1: nothing bound */
    double range;
} expr;

typedef struct lexer {
    const char *p;
    int tok;
    char text[224];
} lexer;

static int binop_char(char c)
{
    switch (c) {
    case '&': return T_AND;
    case '|': return T_OR;
    case '^': return T_XOR;
    case '+': return T_ADD;
    case '-': return T_SUB;
    case '*': return T_MUL;
    case '/': return T_DIV;
    case '%': return T_MOD;
    case '<': return T_LT;
    case '>': return T_GT;
    case ',': return T_COMMA;
    default: return T_BAD;
    }
}

static void next(lexer *x)
{
    for (;;) {
        while (*x->p == ' ' || *x->p == '\t' || *x->p == '\r' || *x->p == '\n')
            x->p++;
        if (x->p[0] == '/' && x->p[1] == '*') {
            const char *e = strstr(x->p + 2, "*/");
            if (!e) {
                x->tok = T_BAD;
                return;
            }
            x->p = e + 2;
            continue;
        }
        break;
    }
    const char c = *x->p;
    x->text[0] = 0;
    if (!c) {
        x->tok = T_EOF;
        return;
    }
    x->p++;
    if (c == '`' || c == '\'') {
        size_t n = 0;
        while (*x->p && *x->p != c && n + 1 < sizeof x->text)
            x->text[n++] = *x->p++;
        x->text[n] = 0;
        if (*x->p != c) {
            x->tok = T_BAD;
            return;
        }
        x->p++;
        x->tok = c == '`' ? T_CONTROL : T_LITERAL;
        return;
    }
    if (c == '(') { x->tok = T_LP; return; }
    if (c == ')') { x->tok = T_RP; return; }
    if (c == '!') { x->tok = T_NOT; return; }
    const int op = binop_char(c);
    if (op != T_BAD) {
        x->tok = *x->p == '=' ? T_BAD : op;   /* compound assignments: not read */
        return;
    }
    if (isalpha((unsigned char)c)) {
        size_t n = 0;
        x->text[n++] = c;
        while ((isalnum((unsigned char)*x->p) || *x->p == '_') && n + 1 < sizeof x->text)
            x->text[n++] = *x->p++;
        x->text[n] = 0;
        x->tok = T_BAREWORD;
        return;
    }
    if (isdigit((unsigned char)c)) {
        size_t n = 0;
        x->text[n++] = c;
        while ((isdigit((unsigned char)*x->p) || *x->p == '.') && n + 1 < sizeof x->text)
            x->text[n++] = *x->p++;
        x->text[n] = 0;
        x->tok = T_LITERAL;
        return;
    }
    x->tok = T_BAD;
}

static int prec(int tok)
{
    switch (tok) {
    case T_MUL: case T_DIV: case T_MOD: return 1;
    case T_ADD: case T_SUB: return 2;
    case T_LT: case T_GT: return 3;
    case T_AND: return 4;
    case T_XOR: return 5;
    case T_OR: return 6;
    case T_COMMA: return 8;
    default: return 999;
    }
}

static int add(expr *e, int kind)
{
    if (e->count >= EXPR_NODES)
        return -1;
    node *n = &e->n[e->count];
    memset(n, 0, sizeof *n);
    n->kind = kind, n->a = n->b = -1, n->dev = -1;
    return e->count++;
}

/* a control's text "DEVICE:Input" or "Input" (ControlQualifier::FromString: the first colon) */
static int control(expr *e, const char *text)
{
    const int i = add(e, E_CONTROL);
    if (i < 0)
        return -1;
    const char *colon = strchr(text, ':');
    if (colon) {
        snprintf(e->n[i].device, sizeof e->n[i].device, "%.*s", (int)(colon - text), text);
        snprintf(e->n[i].name, sizeof e->n[i].name, "%s", colon + 1);
    } else
        snprintf(e->n[i].name, sizeof e->n[i].name, "%s", text);
    return i;
}

static int infix(expr *e, lexer *x, int precedence);

static int atom(expr *e, lexer *x)
{
    const int tok = x->tok;
    if (tok == T_CONTROL || tok == T_BAREWORD) {
        char text[224];
        snprintf(text, sizeof text, "%s", x->text);
        next(x);
        if (tok == T_BAREWORD && x->tok == T_LP)
            return -1;   /* a function: not read */
        return control(e, text);
    }
    if (tok == T_LITERAL) {
        char *end;
        const double v = strtod(x->text, &end);
        const int i = add(e, E_LITERAL);
        if (i >= 0)
            e->n[i].value = *end ? 0 : v;
        next(x);
        return i;
    }
    if (tok == T_LP) {
        next(x);
        const int i = infix(e, x, 999);
        if (i < 0 || x->tok != T_RP)
            return -1;
        next(x);
        return i;
    }
    if (tok == T_NOT || tok == T_SUB || tok == T_ADD) {
        next(x);
        const int a = atom(e, x);
        if (a < 0 || tok == T_ADD)
            return a;
        const int i = add(e, tok == T_NOT ? E_NOT : E_NEG);
        if (i >= 0)
            e->n[i].a = a;
        return i;
    }
    return -1;
}

static int infix(expr *e, lexer *x, int precedence)
{
    int lhs = atom(e, x);
    while (lhs >= 0 && x->tok >= T_AND && x->tok <= T_COMMA && prec(x->tok) < precedence) {
        const int op = x->tok;
        next(x);
        const int rhs = infix(e, x, prec(op));
        if (rhs < 0)
            return -1;
        const int i = add(e, E_BIN);
        if (i < 0)
            return -1;
        e->n[i].op = op, e->n[i].a = lhs, e->n[i].b = rhs;
        lhs = i;
    }
    return lhs;
}

static int parse(expr *e, const char *text)
{
    e->count = 0, e->root = -1;
    while (*text == ' ' || *text == '\t')
        text++;
    if (!*text)
        return 1;
    lexer x = {.p = text};
    next(&x);
    e->root = infix(e, &x, 999);
    if (e->root >= 0 && x.tok == T_EOF)
        return 1;
    /* ParseExpression: a text that does not parse is a bareword, the whole text a control's name */
    char name[224];
    snprintf(name, sizeof name, "%s", text);
    for (size_t n = strlen(name); n && (name[n - 1] == ' ' || name[n - 1] == '\t'); n--)
        name[n - 1] = 0;
    e->count = 0;
    e->root = control(e, name);
    return 0;
}

/* the node's device and input for the device list as it is now */
static app_input_device *bound(node *n, const char *port_device)
{
    if (n->gen != app_input_device_gen) {
        n->gen = app_input_device_gen;
        n->dev = -1;
        const app_input_device *d = app_input_device_find(n->device[0] ? n->device : port_device);
        if (d && resolve(d, n->name, &n->bind))
            n->dev = (int)(d - app_input_devices);
    }
    return n->dev >= 0 ? &app_input_devices[n->dev] : NULL;
}

static double value(expr *e, int i, const char *dev)
{
    node *n = &e->n[i];
    switch (n->kind) {
    case E_CONTROL: {
        app_input_device *d = bound(n, dev);
        if (!d || n->bind.kind >= OUT_MOTOR)
            return 0;
        const double s = input_state(d, &n->bind);
        return s > 0 ? s : 0;   /* ControlExpression: negative states clamped off */
    }
    case E_LITERAL: return n->value;
    case E_NOT: return 1.0 - value(e, n->a, dev);
    case E_NEG: return -value(e, n->a, dev);
    default: break;
    }
    const double l = value(e, n->a, dev);
    const double r = value(e, n->b, dev);
    switch (n->op) {
    case T_AND: return l < r ? l : r;
    case T_OR: return l > r ? l : r;
    case T_ADD: return l + r;
    case T_SUB: return l - r;
    case T_MUL: return l * r;
    case T_DIV: { const double q = l / r; return isinf(q) ? 0.0 : q; }
    case T_MOD: { const double q = fmod(l, r); return isnan(q) ? 0.0 : q; }
    case T_LT: return l < r;
    case T_GT: return l > r;
    case T_XOR: {
        const double a = (1 - l) < r ? (1 - l) : r, b = l < (1 - r) ? l : (1 - r);
        return a > b ? a : b;
    }
    case T_COMMA: return r;
    default: return 0;
    }
}

static void set_value(expr *e, int i, const char *dev, double v)
{
    if (i < 0)
        return;
    node *n = &e->n[i];
    if (n->kind == E_CONTROL) {
        app_input_device *d = bound(n, dev);
        if (d && n->bind.kind >= OUT_MOTOR)
            output_state(d, &n->bind, v);
        return;
    }
    set_value(e, n->a, dev, v);   /* "A & B" the same as "A | B": both set */
    set_value(e, n->b, dev, v);
}

/* InputReference::State: the expression times the control's range */
static double state(expr *e, const char *dev) { return e->root >= 0 ? value(e, e->root, dev) * e->range : 0.0; }

/* ---- a port's controller (GCPadEmu.cpp, its groups) ---- */
enum { B_A, B_B, B_X, B_Y, B_Z, B_START, D_UP, D_DOWN, D_LEFT, D_RIGHT, M_UP, M_DOWN, M_LEFT, M_RIGHT, M_MOD,
       C_UP, C_DOWN, C_LEFT, C_RIGHT, C_MOD, T_L, T_R, T_LA, T_RA, R_MOTOR, A_ACCEL,
       CONTROLS };
static const char *const s_keys_of[CONTROLS] = {
    "Buttons/A", "Buttons/B", "Buttons/X", "Buttons/Y", "Buttons/Z", "Buttons/Start", "D-Pad/Up", "D-Pad/Down",
    "D-Pad/Left", "D-Pad/Right", "Main Stick/Up", "Main Stick/Down", "Main Stick/Left", "Main Stick/Right",
    "Main Stick/Modifier", "C-Stick/Up", "C-Stick/Down", "C-Stick/Left", "C-Stick/Right", "C-Stick/Modifier",
    "Triggers/L", "Triggers/R", "Triggers/L-Analog", "Triggers/R-Analog", "Rumble/Motor",
    /* Piconet's own (not Dolphin's): the accelerator's amount from an analog input, the Alternative layout's RT
     * (README.md "Input", "The analog accelerator"); the game gets it in its control record (app_pad.c) */
    "Piconet/Accelerator"};

typedef struct stick {
    double dead, gate, notch, center[2];
    double outer;   /* Piconet's own (the Advanced page): full past this distance, 0 none (Dolphin's Reshape as it is) */
    int curve;      /* Piconet's own: APP_CURVE_* on the distance past the dead zones (Linear: Dolphin's as it is) */
    double cal[64];
    int cal_n;
} stick;

struct app_input_map {
    char device[160];
    expr c[CONTROLS];
    stick main, cstick;
    double trig_threshold, trig_dead;
    int accel_curve;   /* Piconet's own: APP_CURVE_* on the analog accelerator's amount */
    int always_connected;
};

const char *app_input_map_device(const app_input_map *m) { return m->device; }

/* key = value lines; a key's lookup is case-blind, as Dolphin's IniFile's */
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

static double number(const char *text, const char *key, double fallback)
{
    char v[64], *end;
    if (!find(text, key, v, sizeof v) || !v[0])
        return fallback;
    const double d = strtod(v, &end);
    return *end ? fallback : d;   /* a setting bound to an expression: not read (its default) */
}

static void load_stick(stick *s, const char *text, const char *group, double gate_radius)
{
    char key[96], v[1024];
    snprintf(key, sizeof key, "%s/Dead Zone", group);
    s->dead = number(text, key, 0) / 100;
    snprintf(key, sizeof key, "%s/Gate Size", group);
    s->gate = number(text, key, gate_radius * 100) / 100;
    snprintf(key, sizeof key, "%s/Virtual Notches", group);
    s->notch = number(text, key, 0) * TAU / 360;
    s->cal_n = 0;
    snprintf(key, sizeof key, "%s/Calibration", group);
    if (find(text, key, v, sizeof v))
        for (char *p = strtok(v, " "); p && s->cal_n < 64; p = strtok(NULL, " ")) {
            char *end;
            const double d = strtod(p, &end);
            s->cal[s->cal_n++] = *end ? 1.0 : d / 100;   /* CALIBRATION_DEFAULT_VALUE, CALIBRATION_CONFIG_SCALE */
        }
    s->center[0] = s->center[1] = 0;
    snprintf(key, sizeof key, "%s/Center", group);
    if (find(text, key, v, sizeof v)) {
        double x, y;
        if (sscanf(v, "%lf %lf", &x, &y) == 2)
            s->center[0] = x / 100, s->center[1] = y / 100;
    }
}

app_input_map *app_input_map_load(const char *text, const char *device_for_standard)
{
    app_input_map *m = calloc(1, sizeof *m);
    if (!m)
        return NULL;
    char v[1024];
    if (device_for_standard)
        snprintf(m->device, sizeof m->device, "%s", device_for_standard);
    else if (find(text, "Device", v, sizeof v))
        snprintf(m->device, sizeof m->device, "%s", v);
    for (int i = 0; i < CONTROLS; i++) {
        if (!parse(&m->c[i], find(text, s_keys_of[i], v, sizeof v) ? v : ""))
            app_say("input: %s = %s is read as one input's name (functions and the rest of Dolphin's expressions "
                    "beyond its operators are not read natively)", s_keys_of[i], v);
        char key[96];
        snprintf(key, sizeof key, "%s/Range", s_keys_of[i]);
        const double fallback = (i == M_MOD || i == C_MOD) ? 50.0 : 100.0;   /* ReshapableInput: the modifier's 50 % */
        m->c[i].range = number(text, key, fallback) / 100;
    }
    load_stick(&m->main, text, "Main Stick", 0.7937125);   /* GCPad::MAIN_STICK_GATE_RADIUS */
    load_stick(&m->cstick, text, "C-Stick", 0.7221375);    /* C_STICK_GATE_RADIUS */
    /* the Advanced page's own keys (README.md "The Advanced page"): read only when set, so a port without them is
     * Dolphin's maths exactly */
    const double outer = number(text, "Piconet/Stick Outer", 100);
    m->main.outer = outer >= 50 && outer < 100 ? outer / 100 : 0;
    m->main.curve = app_input_curve_of(find(text, "Piconet/Stick Curve", v, sizeof v) ? v : "");
    m->accel_curve = app_input_curve_of(find(text, "Piconet/Accelerator Curve", v, sizeof v) ? v : "");
    m->trig_threshold = number(text, "Triggers/Threshold", 90) / 100;
    m->trig_dead = number(text, "Triggers/Dead Zone", 0) / 100;
    m->always_connected = find(text, "Options/Always Connected", v, sizeof v) && (!strcasecmp(v, "true") || !strcmp(v, "1"));
    return m;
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

static double apply_deadzone(double input, double dz)
{
    const double a = fabs(input) - dz;
    return copysign((a > 0 ? a : 0) / (1 - dz), input);
}

/* OctagonStickGate(1.0) at an angle, times the gate size */
static double gate_radius(const stick *s, double angle)
{
    const double half_int_angle = (8 - 2) * PI / 8 / 2;
    angle = fmod(angle, TAU / 8);
    return s->gate * (1.0 / sin(PI - angle - half_int_angle) * sin(half_int_angle));
}

/* ReshapableInput::GetCalibrationDataRadiusAtAngle */
static double calibration_radius(const stick *s, double angle)
{
    const double pos = angle / TAU * s->cal_n;
    const int i1 = (int)((unsigned)pos % (unsigned)s->cal_n), i2 = (i1 + 1) % s->cal_n;
    const double a1 = i1 * TAU / s->cal_n, a2 = i2 * TAU / s->cal_n;
    const double rx = cos(angle), ry = sin(angle);
    const double p1x = cos(a1) * s->cal[i1], p1y = sin(a1) * s->cal[i1];
    const double p2x = cos(a2) * s->cal[i2], p2y = sin(a2) * s->cal[i2];
    /* GetRayLineIntersection(ray, point1, point2) */
    const double dx = p2x - p1x, dy = p2y - p1y;
    const double dot = dx * -ry + dy * rx;
    if (fabs(dot) < 0.00001)
        return s->cal[i1];
    const double seg = (p1x * ry + p1y * -rx) / dot;
    if (seg < -0.00001 || seg > 1.00001)
        return s->cal[i1];
    return (dx * -p1y - dy * -p1x) / dot;   /* diff.Cross(-point1) / dot */
}

static double nearest_notch(double angle, double notch)
{
    const double rounding = TAU / 8;
    const double closest = round(angle / rounding) * rounding;
    const double diff = fmod(angle - closest + PI, TAU) - PI;
    return fabs(diff) < notch / 2 ? closest : angle;
}

/* ReshapableInput::Reshape(x, y, modifier), clamp 1 (raw: the distance read, of the input's whole, before the dead
 * zones; shaped: after them, of the gate's whole) */
static void reshape(const stick *s, double x, double y, double modifier, double *ox, double *oy, double *raw, double *shaped)
{
    x -= s->center[0];
    y -= s->center[1];
    double angle = atan2(y, x) + TAU;
    const double input_max = s->cal_n ? calibration_radius(s, angle) : gate_radius(s, angle);
    double gate_max = gate_radius(s, angle);
    const double max_dist = input_max ? input_max : gate_max;
    double dist = sqrt(x * x + y * y) / max_dist;
    if (s->notch > 0.0 && dist >= 0.9) {   /* MINIMUM_NOTCH_DISTANCE */
        angle = nearest_notch(angle, s->notch);
        gate_max = gate_radius(s, angle);
    }
    if (modifier)
        dist *= modifier;
    if (raw)
        *raw = dist;
    dist = apply_deadzone(dist, s->dead);
    if (s->outer > 0) {   /* the outer dead zone: full at `outer` of the whole */
        dist *= (1 - s->dead) / (s->outer - s->dead);
        dist = dist < 1 ? dist : 1;
    }
    dist = s->curve ? app_input_curve(s->curve, dist) : dist;
    if (shaped)
        *shaped = dist;
    dist *= gate_max;
    const double cx = cos(angle) * dist, cy = sin(angle) * dist;
    *ox = cx < -1 ? -1 : cx > 1 ? 1 : cx;
    *oy = cy < -1 ? -1 : cy > 1 ? 1 : cy;
}

/* ControllerEmu::MapFloat<u8> */
static uint8_t map_float(double v, int zero, int neg1, int pos1)
{
    if (v > 0)
        return (uint8_t)llround((pos1 - zero) * v + zero);
    return (uint8_t)llround((zero - neg1) * v + zero);
}

void app_input_map_status(app_input_map *m, app_gcpad *out)
{
    memset(out, 0, sizeof *out);
    out->stick_x = out->stick_y = out->substick_x = out->substick_y = 0x80;
    if (!(m->always_connected || app_input_device_find(m->device))) {
        out->connected = 0;
        return;
    }
    out->connected = 1;
    const char *dev = m->device;
    static const uint16_t buttons[6] = {APP_PAD_A, APP_PAD_B, APP_PAD_X, APP_PAD_Y, APP_PAD_Z, APP_PAD_START};
    for (int i = 0; i < 6; i++)
        if (lround(state(&m->c[B_A + i], dev)) > 0)
            out->button |= buttons[i];
    if (out->button & APP_PAD_A)
        out->analog_a = 0xFF;
    if (out->button & APP_PAD_B)
        out->analog_b = 0xFF;
    static const uint16_t dpad[4] = {APP_PAD_UP, APP_PAD_DOWN, APP_PAD_LEFT, APP_PAD_RIGHT};
    for (int i = 0; i < 4; i++)
        if (lround(state(&m->c[D_UP + i], dev)) > 0)
            out->button |= dpad[i];
    double x, y;
    reshape(&m->main, state(&m->c[M_RIGHT], dev) - state(&m->c[M_LEFT], dev),
            state(&m->c[M_UP], dev) - state(&m->c[M_DOWN], dev), state(&m->c[M_MOD], dev), &x, &y, NULL, NULL);
    out->stick_x = map_float(x, 0x80, 1, 255), out->stick_y = map_float(y, 0x80, 1, 255);
    reshape(&m->cstick, state(&m->c[C_RIGHT], dev) - state(&m->c[C_LEFT], dev),
            state(&m->c[C_UP], dev) - state(&m->c[C_DOWN], dev), state(&m->c[C_MOD], dev), &x, &y, NULL, NULL);
    out->substick_x = map_float(x, 0x80, 1, 255), out->substick_y = map_float(y, 0x80, 1, 255);
    /* MixedTriggers: L, R digital, then their analog */
    static const uint16_t bits[2] = {APP_PAD_L, APP_PAD_R};
    double analog[2];
    for (int i = 0; i < 2; i++) {
        const double b = apply_deadzone(state(&m->c[T_L + i], dev), m->trig_dead);
        double a = apply_deadzone(state(&m->c[T_LA + i], dev), m->trig_dead);
        a = a < 1.0 ? a : 1.0;
        if (b >= m->trig_threshold) {
            a = 1.0;
            out->button |= bits[i];
        }
        analog[i] = a;
    }
    out->trigger_l = map_float(analog[0], 0, 0, 255);
    out->trigger_r = map_float(analog[1], 0, 0, 255);
    /* the analog accelerator: the amount 0..100 the game's control record takes (its accelerator byte), with the
     * triggers' dead zone */
    if (m->c[A_ACCEL].root >= 0) {
        double a = apply_deadzone(state(&m->c[A_ACCEL], dev), m->trig_dead);
        a = a < 0 ? 0 : a > 1 ? 1 : a;
        a = m->accel_curve ? app_input_curve(m->accel_curve, a) : a;
        out->has_throttle = 1, out->throttle = (uint8_t)lround(a * 100.0);
    }
}

void app_input_map_rumble(app_input_map *m, double strength)
{
    expr *e = &m->c[R_MOTOR];
    if (e->root >= 0)
        set_value(e, e->root, m->device, strength * e->range);
}

/* the Advanced page's live look (app_input_int.h app_input_map_live) */
void app_input_map_live(app_input_map *m, app_input_live *out)
{
    memset(out, 0, sizeof *out);
    out->accel_raw = out->accel = -1;
    if (!(m->always_connected || app_input_device_find(m->device)))
        return;
    const char *dev = m->device;
    const double x = state(&m->c[M_RIGHT], dev) - state(&m->c[M_LEFT], dev), y = state(&m->c[M_UP], dev) - state(&m->c[M_DOWN], dev);
    double ox, oy, raw = 0, shaped = 0;
    reshape(&m->main, x, y, state(&m->c[M_MOD], dev), &ox, &oy, &raw, &shaped);
    const double angle = atan2(y - m->main.center[1], x - m->main.center[0]);
    out->stick_raw[0] = (float)(cos(angle) * raw), out->stick_raw[1] = (float)(sin(angle) * raw);
    out->stick[0] = (float)(cos(angle) * shaped), out->stick[1] = (float)(sin(angle) * shaped);
    out->stick_raw_dist = (float)raw, out->stick_dist = (float)shaped;
    for (int i = 0; i < 2; i++) {
        const double b = state(&m->c[T_L + i], dev), a = m->c[T_LA + i].root >= 0 ? state(&m->c[T_LA + i], dev) : b;
        out->trigger[i] = (float)(a < 0 ? 0 : a > 1 ? 1 : a);
        out->trigger_on[i] = apply_deadzone(b, m->trig_dead) >= m->trig_threshold;
    }
    out->threshold = (float)m->trig_threshold;
    if (m->c[A_ACCEL].root >= 0) {
        const double r = state(&m->c[A_ACCEL], dev);
        double a = apply_deadzone(r, m->trig_dead);
        a = a < 0 ? 0 : a > 1 ? 1 : a;
        out->accel_raw = (float)(r < 0 ? 0 : r > 1 ? 1 : r);
        out->accel = (float)(m->accel_curve ? app_input_curve(m->accel_curve, a) : a);
    }
}

/* an input of a device by its name, its state now (0 none, or not that device's) */
double app_input_named_state(const char *device_id, const char *name)
{
    const app_input_device *d = app_input_device_find(device_id);
    binding b;
    return d && name && name[0] && resolve(d, name, &b) ? input_state(d, &b) : 0;
}
