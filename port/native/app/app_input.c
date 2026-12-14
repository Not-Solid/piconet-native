/* app_input.c: the controller ports of the native program (app_input.h): what is plugged into each, the devices SDL
 * has, the tests' scripted pads, the menu's buttons and the motors.
 *
 *   the ports     Config/Dolphin.ini [Core] SIDevice0..3 (6 a controller through GCPadNew.ini [GCPad1..4], 12 the
 *                 GameCube adapter read directly, 0 nothing; Dolphin's defaults: port 1 a controller, the others
 *                 nothing) and AdapterRumble0..3, from --user-dir. Without either file (a test's start, or a first
 *                 start before the launcher wrote them) port 1 is what the launcher's StandardLayouts.FirstStart
 *                 would write: the adapter when one is plugged in, else the first gamepad SDL knows with the standard
 *                 layout, else the keyboard with its own; it follows the devices as they come and go. A [GCPadN]
 *                 the file lacks is Dolphin's default, the keyboard.
 *   the devices   every SDL joystick (an SDL gamepad where SDL knows its layout), by the names the launcher writes
 *                 (SDL/INDEX/NAME: SPEC-input.md "Device names"), and the keyboard of the program's window
 *                 (DInput/0/Keyboard Mouse, there always, as DirectInput's is; its keys count while the window has
 *                 the focus). Controllers are read in the background, as the runner sets Dolphin's BackgroundInput.
 *   the bus       each port's status every field (SPEC-input.md "The ports' status"); the game's motor command
 *                 reaches the port's motor, held still while the core's RumbleAllowed says no (port/moderngekko
 *                 rumble.cpp: the launch file's
 *                 "rumble", the player drives, not spectating, not a replay), every motor stopped once when it turns
 *                 to no (RumbleField), the counts said at the end (ReportRumble)
 *   tests         FZGX_PAD (the recomp's FzgxProbe OverridePad, the same text): "FIELD:BUTTONS_HEX[:SX:SY[:CX:CY]],..."
 *                 drives port 1 from that field on, by the program's field count; buttons FFFF give it back.
 *                 FZGX_PAD2, FZGX_PAD3, FZGX_PAD4: ports 2..4 the same way (a pad connected there for the test).
 *                 APP_INPUT_VIRTUAL: an SDL virtual gamepad "Piconet Test Pad" (SDL_AttachVirtualJoystick), driven by
 *                 "FIELD:BUTTONS_HEX[:LX:LY[:RX:RY[:LT:RT]]],..." (SDL's button bits, axes -32768..32767), which goes
 *                 through the mapping like any pad: a test of the whole path with no controller of the PC's (its
 *                 motors said in the log); APP_INPUT_VIRTUAL_TYPE=xbox|playstation|switch|gamecube|steam|steam2026 gives it that
 *                 maker's USB ids, so SDL gives it that type (the glyphs); APP_INPUT_VIRTUAL_PLUG=F1,F2,... unplugs and
 *                 plugs it in again at those fields; APP_INPUT_VIRTUAL2 (_TYPE, _PLUG) a second one, "Piconet Test Pad
 *                 2". APP_INPUT_OPTIONS_TEST=FILE: the Controller page's calls from a script
 *                 (options_test_start; README.md "The Controller page's ports")
 *   the page      the Controller page's side (app_input.h "Options' CONTROLLER page"): the four ports read and written
 *                 as the launcher's Controller page does (Launcher.Core ControllerFiles, IniLines, StandardLayouts)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_report.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "app_input_int.h"
#include "app_core.h"
#include "menu.h"
#include "menu_art.h"
#include "menu_glyph.h"
#include "menu_ctl.h"
#include "app_launch.h"   /* app_at_end */
#include "app_seam.h"     /* app_seam_now (the hot-plug line) */

app_input_sdl app_input_sdl_fns;
int app_input_sdl_on;
app_input_device app_input_devices[APP_INPUT_DEVICES];
int app_input_device_count;
uint32_t app_input_device_gen = 1;

extern const char *app_sound_library;   /* the library that carries SDL3 (app_main.c, from --aurora) */
uint64_t app_frame_number(void);
uint32_t app_window_keys(void);         /* app_window.c: the menu's keys of the window (MENU_BTN_*) */
int app_window_key(int dik);            /* app_window.c: a key by its DirectInput code, while focused */

static char s_user[1024], s_card[1100];
static int s_settings_read, s_first_start, s_bind_tried, s_said_bind;
/* the controller helper (app_input_helper.c): no game, no window; its own tick for the frame, the keyboard read in the
 * background, SDL3 loaded by itself, the adapter only once the launcher asked, no rumble gate (no race) */
static int s_helper, s_helper_adapter;
/* A test's start (owner 2026-11-20: "The other games are taking my controller input"): a start that shows no window (no
 * --show, or RECOMP_NO_SHOW / AURORA_HIDDEN_WINDOW) never opens a real controller or the GameCube adapter, whatever
 * its environment says; only SDL's virtual joysticks (APP_INPUT_VIRTUAL) and the fake adapter (APP_INPUT_FAKE_ADAPTER)
 * drive it. The controller helper (no window, the launcher's) is not a test. */
extern int app_show_asked;          /* app_main.c */
/* a test's start: no --show, or a hidden run's variable at the start (app_main.c reads it then: gfx_aurora.c sets
 * AURORA_HIDDEN_WINDOW in every run later, for Aurora's own window, so reading it here would take every player's pads) */
static int hidden_run(void) { return !s_helper && !app_show_asked; }

static uint64_t s_helper_tick;
static uint64_t frame_now(void) { return s_helper ? s_helper_tick : app_frame_number(); }
static int s_motor_on[4];
static void rumble(int p, double strength);
static int adapter_wanted(void);
static uint64_t s_polled = ~0ull;
static int s_page_ok;          /* the Controller page's ports read (page_load) */
static uint64_t s_claim_frame = ~0ull;   /* the last frame the ports page waited for a press (ctl_claim) */
/* Dolphin.ini [Core]: the adapter's port (1..4) a game port set to the adapter reads; none: the same number. Piconet's
 * own key (Dolphin reads the adapter's port N on game port N): the ports page's choice, kept when the adapter or the
 * controller is unplugged */
#define ADAPTER_PORT_KEY "PiconetAdapterPort%d"
static int s_test_port = -1;   /* the page's rumble test runs on this port */
static int s_gc_hint;          /* SDL's own GameCube driver turned off for this module's adapter */
static void rumble_test_frame(void);
static void touch_frame(void);   /* the glyphs' device (below) */
static void rumble_test_stop(void);
static void options_test_start(void);
static void options_test_frame(uint64_t frame);
static int ctl_key_set(int p, int row, int slot, const char *name, int *swapped);   /* (app_input_ctl.inc) */
static void ctl_keys_say(int p);
static struct {
    int kind;
    int raw_kind;             /* SIDeviceN as the file has it (the helper's ports line) */
    app_input_map *map;
    int adapter_rumble;
    int chan;                 /* the adapter's port the game port reads, 0..3 (Dolphin.ini [Core] PiconetAdapterPortN) */
    app_gcpad pad;            /* the status this frame */
    /* the standard buttons (README.md "Menus keep the standard buttons"): an SDL gamepad port whose layout is not its
     * Default read with the Default's controls (std, made from the port's section `sec` for the devices as they are:
     * std_gen); std_pad this frame's status that way (the same as pad for every other port) */
    char *sec;
    app_input_map *std;
    unsigned std_gen;
    app_gcpad std_pad;
    int combo;                /* frames X+Y+Start has been held */
    int stick_dir, stick_x_dir;   /* the menu's stick hysteresis, along and across */
    int cstick_x_dir;             /* ... and the C-stick's across (the Garage's stations) */
} s_ports[4];
static char s_first_device[160];   /* FirstStart: the device port 1 follows ("" the adapter) */

/* ---- the user folder, the card folder ---- */
void app_input_set_user_folder(const char *dir)
{
    snprintf(s_user, sizeof s_user, "%s", dir ? dir : "");
    for (size_t n = strlen(s_user); n && (s_user[n - 1] == '/' || s_user[n - 1] == '\\'); n--)
        s_user[n - 1] = 0;
    s_settings_read = 0;
}
const char *app_input_user_folder(void) { return s_user[0] ? s_user : NULL; }

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > (4 << 20)) {
        fclose(f);
        return NULL;
    }
    char *t = malloc((size_t)n + 1);
    if (t && fread(t, 1, (size_t)n, f) != (size_t)n)
        free(t), t = NULL;
    if (t)
        t[n] = 0;
    fclose(f);
    return t;
}

/* an INI section's lines (case-blind name), copied out; NULL when the file has none */
static char *section(const char *text, const char *name)
{
    if (!text)
        return NULL;
    const size_t nn = strlen(name);
    for (const char *line = text; line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '[' && !strncasecmp(p + 1, name, nn) && p[1 + nn] == ']') {
            const char *from = eol ? eol + 1 : line + strlen(line), *to = from;
            for (const char *l = from; l && *l;) {
                const char *e = strchr(l, '\n'), *q = l;
                while (*q == ' ' || *q == '\t')
                    q++;
                if (*q == '[')
                    break;
                to = e ? e + 1 : l + strlen(l);
                l = e ? e + 1 : NULL;
            }
            char *out = malloc((size_t)(to - from) + 1);
            if (out)
                memcpy(out, from, (size_t)(to - from)), out[to - from] = 0;
            return out;
        }
        line = eol ? eol + 1 : NULL;
    }
    return NULL;
}

static int ini_int(const char *sec, const char *key, int fallback)
{
    if (!sec)
        return fallback;
    const size_t kn = strlen(key);
    for (const char *line = sec; line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!strncasecmp(p, key, kn)) {
            const char *q = p + kn;
            while (*q == ' ' || *q == '\t')
                q++;
            if (*q == '=') {
                q++;
                while (*q == ' ' || *q == '\t')
                    q++;
                if (!strncasecmp(q, "true", 4))
                    return 1;
                if (!strncasecmp(q, "false", 5))
                    return 0;
                return atoi(q);
            }
        }
        line = eol ? eol + 1 : NULL;
    }
    return fallback;
}

static void ini_text(const char *sec, const char *key, char *out, size_t size)
{
    out[0] = 0;
    const size_t kn = strlen(key);
    for (const char *line = sec; sec && line && *line;) {
        const char *eol = strchr(line, '\n');
        const char *end = eol ? eol : line + strlen(line);
        const char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!strncasecmp(p, key, kn)) {
            const char *q = p + kn;
            while (*q == ' ' || *q == '\t')
                q++;
            if (*q == '=') {
                q++;
                while (*q == ' ' || *q == '\t')
                    q++;
                const char *e = end;
                while (e > q && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
                    e--;
                snprintf(out, size, "%.*s", (int)(e - q), q);
                return;
            }
        }
        line = eol ? eol + 1 : NULL;
    }
}

const char *app_input_card_folder(void)
{
    if (!s_user[0])
        return "";
    if (!s_card[0]) {
        char path[1100];
        snprintf(path, sizeof path, "%s/Config/Dolphin.ini", s_user);
        char *ini = read_file(path), *core = section(ini, "Core");
        char over[1024];
        ini_text(core, "GCIFolderAPathOverride", over, sizeof over);
        if (over[0])
            snprintf(s_card, sizeof s_card, "%s", over);
        else
            snprintf(s_card, sizeof s_card, "%s/GC/USA/Card A", s_user);   /* Config::GetGCIFolderPath, NTSC-U */
        free(ini), free(core);
        for (size_t n = strlen(s_card); n && (s_card[n - 1] == '/' || s_card[n - 1] == '\\'); n--)
            s_card[n - 1] = 0;
    }
    return s_card;
}

/* ---- SDL ---- */
static void *sym(void *lib, const char *name)
{
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}

static void *helper_library(void)
{
#ifdef _WIN32
    /* the SDL3.dll beside the program, the one aurora-present.dll loads in a game */
    char path[MAX_PATH + 16];
    const DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
    char *slash = n ? strrchr(path, '\\') : NULL;
    if (!slash)
        return (void *)LoadLibraryA("SDL3.dll");
    strcpy(slash + 1, "SDL3.dll");
    return (void *)LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
#else
    void *lib = app_sound_library ? dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL) : NULL;
    return lib ? lib : dlopen("libSDL3.so.0", RTLD_NOW | RTLD_LOCAL);
#endif
}

static int bind_sdl(void)
{
    if (!app_sound_library && !s_helper)
        return -1;
#ifdef _WIN32
    void *lib = s_helper ? helper_library() : (void *)GetModuleHandleA("SDL3.dll");   /* aurora-present.dll links SDL3 as its own DLL */
#else
    void *lib = s_helper ? helper_library() : dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);
#endif
    if (!lib)
        return -1;
    app_input_sdl *f = &app_input_sdl_fns;
#define BIND(field, name) if (!(*(void **)&f->field = sym(lib, name))) return app_say("input: SDL has no %s", name), -1
    BIND(WasInit, "SDL_WasInit");
    BIND(InitSubSystem, "SDL_InitSubSystem");
    BIND(SetHintWithPriority, "SDL_SetHintWithPriority");
    BIND(GetError, "SDL_GetError");
    BIND(free, "SDL_free");
    BIND(UpdateJoysticks, "SDL_UpdateJoysticks");
    BIND(GetJoysticks, "SDL_GetJoysticks");
    BIND(IsGamepad, "SDL_IsGamepad");
    BIND(OpenGamepad, "SDL_OpenGamepad");
    BIND(OpenJoystick, "SDL_OpenJoystick");
    BIND(GetGamepadJoystick, "SDL_GetGamepadJoystick");
    BIND(CloseGamepad, "SDL_CloseGamepad");
    BIND(CloseJoystick, "SDL_CloseJoystick");
    BIND(GetGamepadName, "SDL_GetGamepadName");
    BIND(GetJoystickName, "SDL_GetJoystickName");
    BIND(JoystickConnected, "SDL_JoystickConnected");
    BIND(GamepadHasButton, "SDL_GamepadHasButton");
    BIND(GamepadHasAxis, "SDL_GamepadHasAxis");
    BIND(GetGamepadButton, "SDL_GetGamepadButton");
    BIND(GetGamepadAxis, "SDL_GetGamepadAxis");
    BIND(IsJoystickVirtual, "SDL_IsJoystickVirtual");
    BIND(GetNumJoystickButtons, "SDL_GetNumJoystickButtons");
    BIND(GetNumJoystickAxes, "SDL_GetNumJoystickAxes");
    BIND(GetNumJoystickHats, "SDL_GetNumJoystickHats");
    BIND(GetJoystickButton, "SDL_GetJoystickButton");
    BIND(GetJoystickAxis, "SDL_GetJoystickAxis");
    BIND(GetJoystickHat, "SDL_GetJoystickHat");
    BIND(RumbleJoystick, "SDL_RumbleJoystick");
    BIND(AttachVirtualJoystick, "SDL_AttachVirtualJoystick");
    BIND(DetachVirtualJoystick, "SDL_DetachVirtualJoystick");
    BIND(SetJoystickVirtualButton, "SDL_SetJoystickVirtualButton");
    BIND(SetJoystickVirtualAxis, "SDL_SetJoystickVirtualAxis");
    BIND(hid_enumerate, "SDL_hid_enumerate");
    BIND(hid_free_enumeration, "SDL_hid_free_enumeration");
    BIND(hid_open, "SDL_hid_open");
    BIND(hid_close, "SDL_hid_close");
    BIND(hid_read_timeout, "SDL_hid_read_timeout");
    BIND(hid_write, "SDL_hid_write");
    *(void **)&f->hid_get_device_info = sym(lib, "SDL_hid_get_device_info");   /* (optional: the adapter's driver word) */
    /* (optional: the touch pad and tilt, app_input_touch_sdl.c) */
    *(void **)&f->GetTouchDevices = sym(lib, "SDL_GetTouchDevices");
    *(void **)&f->GetTouchFingers = sym(lib, "SDL_GetTouchFingers");
    *(void **)&f->GetSensors = sym(lib, "SDL_GetSensors");
    *(void **)&f->GetSensorTypeForID = sym(lib, "SDL_GetSensorTypeForID");
    *(void **)&f->OpenSensor = sym(lib, "SDL_OpenSensor");
    *(void **)&f->GetSensorData = sym(lib, "SDL_GetSensorData");
    *(void **)&f->GetPrimaryDisplay = sym(lib, "SDL_GetPrimaryDisplay");
    *(void **)&f->GetCurrentDisplayOrientation = sym(lib, "SDL_GetCurrentDisplayOrientation");
    BIND(GetKeyboardState, "SDL_GetKeyboardState");
    BIND(GetJoystickProperties, "SDL_GetJoystickProperties");
    BIND(GetBooleanProperty, "SDL_GetBooleanProperty");
    BIND(IsJoystickHaptic, "SDL_IsJoystickHaptic");
    BIND(GetGamepadType, "SDL_GetGamepadType");
    BIND(GetGamepadButtonLabel, "SDL_GetGamepadButtonLabel");
    BIND(GetGamepadVendor, "SDL_GetGamepadVendor");
    BIND(GetGamepadProduct, "SDL_GetGamepadProduct");
    BIND(GetVersion, "SDL_GetVersion");
    BIND(GetRevision, "SDL_GetRevision");
#undef BIND
    return 0;
}

/* ---- the devices ---- */
const app_input_device *app_input_device_find(const char *id)
{
    if (!id || !id[0])
        return NULL;
    for (int i = 0; i < app_input_device_count; i++)
        if (!strcmp(app_input_devices[i].id, id))
            return &app_input_devices[i];
    return NULL;
}

int app_input_device_plugged(const char *id) { return app_input_device_find(id) != NULL; }

/* the menus read the keyboard port's pad without the Enter key (chatkey-1: the keyboard's Enter is the chat's, never a
 * menu's; its default Buttons/Start is RETURN): set around that read only (app_input_menu_sources) */
static int s_enter_hidden;
/* the helper has no window: the keyboard in the background, as DInput's DISCL_BACKGROUND reads it */
int app_input_key(int dik)
{
    if (s_enter_hidden && (dik == 0x1C || dik == 0x9C))
        return 0;
    if (!s_helper)
        return app_window_key(dik);
#ifdef _WIN32
    const UINT vk = MapVirtualKeyA((UINT)(dik & 0x7F) | ((dik & 0x80) ? 0xE000u : 0u), MAPVK_VSC_TO_VK_EX);
    return vk && (GetAsyncKeyState((int)vk) & 0x8000) ? 1 : 0;
#else
    return 0;
#endif
}

static void keyboard_device(void)
{
    if (app_input_device_count)
        return;
    memset(&app_input_devices[0], 0, sizeof app_input_devices[0]);
    snprintf(app_input_devices[0].id, sizeof app_input_devices[0].id, "DInput/0/Keyboard Mouse");
    app_input_devices[0].keyboard = 1;
    app_input_device_count = 1;
}

/* the index N of a new device's "SDL/N/Name" (SPEC-input.md "Device names"): the lowest from 0 that no device in the list
 * has with that same Name, as the launcher's controller helper (this program in --controllers mode) numbers them */
static int free_index(const char *name)
{
    for (int n = 0;; n++) {
        char id[sizeof app_input_devices[0].id];
        snprintf(id, sizeof id, "SDL/%d/%s", n, name);
        if (!app_input_device_find(id))
            return n;
    }
}

/* what update_devices found this call: pads added and gone (the hot-plug line in app_input_poll) */
static int s_dev_added, s_dev_gone;

static void update_devices(void)
{
    const app_input_sdl *f = &app_input_sdl_fns;
    int changed = 0;
    for (int i = 1; i < app_input_device_count; i++) {   /* the ones gone */
        app_input_device *d = &app_input_devices[i];
        if (f->JoystickConnected(d->joy))
            continue;
        app_say("input: device %s gone", d->id);
        if (d->pad)
            f->CloseGamepad(d->pad);
        else
            f->CloseJoystick(d->joy);
        memmove(d, d + 1, (size_t)(app_input_device_count - i - 1) * sizeof *d);
        app_input_device_count--, i--, changed = 1, s_dev_gone++;
    }
    int n = 0;
    SDL_JoystickID *ids = f->GetJoysticks(&n);
    for (int i = 0; ids && i < n && app_input_device_count < APP_INPUT_DEVICES; i++) {
        int have = 0;
        for (int k = 1; k < app_input_device_count; k++)
            have |= app_input_devices[k].jid == ids[i];
        if (have)
            continue;
        if (hidden_run() && !f->IsJoystickVirtual(ids[i])) {   /* (a test's start: the player's controllers are never opened) */
            static int said;
            if (!said++)
                app_say("input: a test's start (no window shown): real controllers are never opened, the virtual ones only");
            continue;
        }
        app_input_device *d = &app_input_devices[app_input_device_count];
        memset(d, 0, sizeof *d);
        d->jid = ids[i];
        if (f->IsGamepad(ids[i]) && (d->pad = f->OpenGamepad(ids[i])))
            d->joy = f->GetGamepadJoystick(d->pad);
        else
            d->joy = f->OpenJoystick(ids[i]);
        if (!d->joy)
            continue;
        const char *name = d->pad ? f->GetGamepadName(d->pad) : f->GetJoystickName(d->joy);
        name = name ? name : "Unknown";
        snprintf(d->id, sizeof d->id, "SDL/%d/%s", free_index(name), name);
        app_input_device_count++, changed = 1, s_dev_added++;
        app_say("input: device %s (%s)", d->id, d->pad ? "a gamepad SDL knows" : "a joystick");
    }
    if (ids)
        f->free(ids);
    if (changed)
        app_input_device_gen++;
}

/* ---- the ports ---- */
static void free_ports(void)
{
    for (int p = 0; p < 4; p++) {
        app_input_map_free(s_ports[p].map);
        s_ports[p].map = NULL;
        app_input_map_free(s_ports[p].std);
        s_ports[p].std = NULL;
        free(s_ports[p].sec);
        s_ports[p].sec = NULL;
        s_ports[p].std_gen = ~0u;
        s_ports[p].kind = APP_PORT_NONE;
    }
}

/* The standard layout for a device. A gamepad's is positional (the launcher's StandardLayouts, the runner's SDL Gamepad
 * profile: Buttons/B = `Button B`, SDL's east), except on an SDL pad of type GameCube, whose face buttons are mapped by
 * the letter printed on them (SDL_GetGamepadButtonLabel): A confirms, B goes back, X is X, Y is Y, as the game reads a
 * GameCube pad (owner 2026-11-15; native only, the launcher keeps the positional one). The adapter needs none: 1:1. */
static const char *layout_for(const char *id)
{
    if (!strcmp(id, "DInput/0/Keyboard Mouse"))
        return app_input_layout_keyboard;
    const app_input_device *d = app_input_device_find(id);
    if (!d || !d->pad || !app_input_sdl_fns.GetGamepadType || !app_input_sdl_fns.GetGamepadButtonLabel ||
        app_input_sdl_fns.GetGamepadType(d->pad) != SDL_GAMEPAD_TYPE_GAMECUBE)
        return app_input_layout_gamepad;
    static const struct { SDL_GamepadButton b; const char *name; } face[4] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, "Button S"}, {SDL_GAMEPAD_BUTTON_EAST, "Button E"},
        {SDL_GAMEPAD_BUTTON_WEST, "Button W"}, {SDL_GAMEPAD_BUTTON_NORTH, "Button N"}};
    const char *of[4] = {0};   /* A B X Y: the face button printed with that letter */
    for (int i = 0; i < 4; i++) {
        const SDL_GamepadButtonLabel l = app_input_sdl_fns.GetGamepadButtonLabel(d->pad, face[i].b);
        const int k = l == SDL_GAMEPAD_BUTTON_LABEL_A ? 0 : l == SDL_GAMEPAD_BUTTON_LABEL_B ? 1
                      : l == SDL_GAMEPAD_BUTTON_LABEL_X ? 2 : l == SDL_GAMEPAD_BUTTON_LABEL_Y ? 3 : -1;
        if (k >= 0)
            of[k] = face[i].name;
    }
    if (!of[0] || !of[1] || !of[2] || !of[3])
        return app_input_layout_gamepad;   /* (labels SDL does not give: the positional one) */
    /* the gamepad layout with its first four lines (Buttons/A..Y) said by the labels */
    static char text[2048];
    const char *rest = strstr(app_input_layout_gamepad, "Buttons/Z");
    snprintf(text, sizeof text, "Buttons/A = `%s`\nButtons/B = `%s`\nButtons/X = `%s`\nButtons/Y = `%s`\n%s", of[0], of[1],
             of[2], of[3], rest ? rest : "");
    return text;
}

/* StandardLayouts.FirstStart's choice: the adapter ("": a controller sits on it), else the first gamepad SDL knows,
 * else the keyboard */
static void first_choice(char *want, size_t size)
{
    want[0] = 0;
    if (!app_input_adapter_present()) {
        for (int i = 1; i < app_input_device_count && !want[0]; i++)
            if (app_input_devices[i].pad)
                snprintf(want, size, "%s", app_input_devices[i].id);
        if (!want[0])
            snprintf(want, size, "DInput/0/Keyboard Mouse");
    }
}

/* StandardLayouts.FirstStart: port 1 the adapter, else the first gamepad SDL knows, else the keyboard */
static void first_start(void)
{
    char want[160];
    first_choice(want, sizeof want);
    if (s_ports[0].map && !strcmp(want, s_first_device))
        return;
    if (!want[0] && s_ports[0].kind == APP_PORT_ADAPTER)
        return;
    free_ports();
    snprintf(s_first_device, sizeof s_first_device, "%s", want);
    if (!want[0]) {
        s_ports[0].kind = APP_PORT_ADAPTER;
        s_ports[0].adapter_rumble = 1;
        s_ports[0].chan = 0;
        app_say("input: port 1 is the GameCube adapter (no controller settings: the launcher's first start)");
        return;
    }
    s_ports[0].kind = APP_PORT_CONTROLLER;
    s_ports[0].map = app_input_map_load(layout_for(want), want);
    app_say("input: port 1 is %s with the standard layout (no controller settings: the launcher's first start)", want);
}

static void read_settings(void)
{
    s_settings_read = 1;
    s_page_ok = 0;
    free_ports();
    char path[1100];
    char *dolphin = NULL, *pads = NULL;
    if (s_user[0]) {
        snprintf(path, sizeof path, "%s/Config/Dolphin.ini", s_user);
        dolphin = read_file(path);
        snprintf(path, sizeof path, "%s/Config/GCPadNew.ini", s_user);
        pads = read_file(path);
    }
    s_first_start = !s_helper && !dolphin && !pads;   /* (the helper says the files as they are: Dolphin's defaults) */
    if (s_first_start) {
        s_first_device[0] = 1, s_first_device[1] = 0;   /* nothing chosen yet */
        app_say("input: %s: port 1 as a first start gives it", s_user[0] ? "no controller settings in the user folder" : "no --user-dir");
        return;
    }
    char *core = section(dolphin, "Core");
    for (int p = 0; p < 4; p++) {
        char key[32];
        snprintf(key, sizeof key, "SIDevice%d", p);
        const int kind = ini_int(core, key, p == 0 ? APP_PORT_CONTROLLER : APP_PORT_NONE);
        s_ports[p].raw_kind = kind;
        snprintf(key, sizeof key, "AdapterRumble%d", p);
        s_ports[p].adapter_rumble = ini_int(core, key, 1);
        snprintf(key, sizeof key, ADAPTER_PORT_KEY, p);
        const int ap = ini_int(core, key, p + 1);
        s_ports[p].chan = ap >= 1 && ap <= 4 ? ap - 1 : p;
        if (kind == APP_PORT_CONTROLLER) {
            char name[16];
            snprintf(name, sizeof name, "GCPad%d", p + 1);
            char *sec = section(pads, name);
            /* the file has no section of the port: the default mapping on the default device (the keyboard), as the
             * recomp reads it (SPEC-input.md "A port with no section") */
            s_ports[p].map = sec ? app_input_map_load(sec, NULL) : app_input_map_load(app_input_layout_dolphin, app_input_devices[0].id);
            s_ports[p].sec = sec;   /* (the standard buttons are made from it: std_frame) */
            s_ports[p].kind = APP_PORT_CONTROLLER;
            app_say("input: port %d is a controller, %s", p + 1, app_input_map_device(s_ports[p].map));
        } else if (kind == APP_PORT_ADAPTER) {
            s_ports[p].kind = APP_PORT_ADAPTER;
            app_say("input: port %d is the GameCube adapter's port %d%s", p + 1, s_ports[p].chan + 1,
                    s_ports[p].adapter_rumble ? "" : " (its rumble off)");
        } else {
            s_ports[p].kind = APP_PORT_NONE;
            if (kind != APP_PORT_NONE)
                app_say("input: port %d's kind %d is not one the native program reads: nothing", p + 1, kind);
        }
        if (s_helper && !s_ports[p].map) {   /* the helper says every port's mapping, as Pad::GetConfig has them all */
            char name[16];
            snprintf(name, sizeof name, "GCPad%d", p + 1);
            char *sec = section(pads, name);
            s_ports[p].map = sec ? app_input_map_load(sec, NULL) : app_input_map_load(app_input_layout_dolphin, app_input_devices[0].id);
            free(sec);
        }
    }
    free(core), free(dolphin), free(pads);
}

static int adapter_wanted(void)
{
    for (int p = 0; p < 4; p++)
        if (s_ports[p].kind == APP_PORT_ADAPTER)
            return 1;
    return 0;
}

/* ---- the tests' pads ---- */
typedef struct { uint64_t field; uint32_t buttons; int v[6]; } script_step;
static script_step *s_fzgx, *s_virt;
static int s_fzgx_n, s_virt_n;
static script_step *s_fzgx_more[3];   /* FZGX_PAD2..4: ports 2..4 the same way (a test's Versus with more players) */
static int s_fzgx_more_n[3];
static SDL_JoystickID s_virt_id;
static SDL_Joystick *s_virt_joy;
static SDL_VirtualJoystickDesc s_virt_desc;
static uint64_t s_virt_plug[16];
static int s_virt_plug_n;
/* APP_INPUT_VIRTUAL2 (its script), APP_INPUT_VIRTUAL2_TYPE, APP_INPUT_VIRTUAL2_PLUG: a second test pad, "Piconet Test
 * Pad 2" (a second pad's tests: the menus read every pad, Solo's port 1 taken by another pad) */
static script_step *s_virt2;
static int s_virt2_n;
static SDL_JoystickID s_virt2_id;
static SDL_Joystick *s_virt2_joy;
static SDL_VirtualJoystickDesc s_virt2_desc;
static uint64_t s_virt2_plug[16];
static int s_virt2_plug_n;

static script_step *read_script(const char *text, int *count, int nv, int rest)
{
    script_step *out = NULL;
    int n = 0;
    for (const char *p = text; p && *p;) {
        char *end;
        script_step st = {strtoull(p, &end, 10), 0, {rest, rest, rest, rest, 0, 0}};
        if (end == p)
            break;
        p = end;
        if (*p == ':') {
            st.buttons = (uint32_t)strtoul(p + 1, &end, 16);
            p = end;
            for (int k = 0; k < nv && *p == ':'; k++) {
                st.v[k] = (int)strtol(p + 1, &end, 10);
                p = end;
            }
        }
        script_step *grown = realloc(out, (size_t)(n + 1) * sizeof *out);
        if (!grown)
            break;
        out = grown, out[n++] = st;
        while (*p == ',' || *p == ' ')
            p++;
        if (*p && (*p < '0' || *p > '9'))
            break;
    }
    *count = n;
    return out;
}

static const script_step *script_at(const script_step *s, int n, uint64_t field)
{
    const script_step *cur = NULL;
    for (int i = 0; i < n; i++)
        if (s[i].field <= field)
            cur = &s[i];
    return cur;
}

static void tests_start(void)
{
    const char *t = getenv("FZGX_PAD");
    if (t && *t) {
        if (!strcmp(t, "neutral"))
            s_fzgx = calloc(1, sizeof *s_fzgx), s_fzgx_n = 1, s_fzgx[0].v[0] = s_fzgx[0].v[1] = s_fzgx[0].v[2] = s_fzgx[0].v[3] = 0x80;
        else
            s_fzgx = read_script(t, &s_fzgx_n, 4, 0x80);
        app_say("input: FZGX_PAD: port 1 from a script of %d steps", s_fzgx_n);
    }
    for (int i = 0; i < 3; i++) {
        char name[16];
        snprintf(name, sizeof name, "FZGX_PAD%d", i + 2);
        const char *u = getenv(name);
        if (u && *u) {
            s_fzgx_more[i] = read_script(u, &s_fzgx_more_n[i], 4, 0x80);
            app_say("input: %s: port %d from a script of %d steps", name, i + 2, s_fzgx_more_n[i]);
        }
    }
}

/* the test pad's motors as SDL sets them (SDL calls it: on Windows it keeps Windows' convention, being in no IR
 * winabi's table reads, as app_window.c's window_proc) */
static void virt_motors(const char *who, Uint16 low, Uint16 high)
{
    app_say("input: %s's motors %u %u", who ? who : "APP_INPUT_VIRTUAL: the test pad", (unsigned)low, (unsigned)high);
}
#ifdef _WIN32
static bool virt_rumble_win(void *user, Uint16 low, Uint16 high)
{
    virt_motors((const char *)user, low, high);
    return true;
}
#define VIRT_RUMBLE virt_rumble_win
#else
static bool virt_rumble(void *user, Uint16 low, Uint16 high)
{
    virt_motors((const char *)user, low, high);
    return true;
}
#define VIRT_RUMBLE virt_rumble
#endif

/* a virtual pad's makers' USB ids by APP_INPUT_VIRTUAL_TYPE's word (SDL then gives the pad that type: the glyphs) */
static void virt_type(SDL_VirtualJoystickDesc *d, const char *ty)
{
    static const struct { const char *name; Uint16 vendor, product; } makers[] = {
        {"xbox", 0x045E, 0x02EA},          /* Xbox One controller */
        {"playstation", 0x054C, 0x0CE6},   /* DualSense */
        {"switch", 0x057E, 0x2009},        /* Switch Pro controller */
        {"gamecube", 0x20D6, 0xA711},      /* PowerA wired GameCube-style (SDL's GameCube list) */
        {"steam", 0x28DE, 0x1102},         /* the Steam Controller (2015), wired */
        {"steam2026", 0x28DE, 0x1302}};    /* the Steam Controller (2026), wired */
    for (size_t i = 0; ty && i < sizeof makers / sizeof makers[0]; i++)
        if (!strcmp(ty, makers[i].name))
            d->vendor_id = makers[i].vendor, d->product_id = makers[i].product;
}
static int plug_fields(const char *pl, uint64_t *out)
{
    int n = 0;
    for (const char *q = pl; q && *q && n < 16;) {
        char *e;
        const long long f = strtoll(q, &e, 10);
        if (e == q)
            break;
        out[n++] = (uint64_t)f;
        q = *e == ',' ? e + 1 : e;
    }
    return n;
}
/* a virtual gamepad's description: every button and axis SDL's gamepad has, that maker's ids (virt_type), motors of
 * its own (the rumble paths shown in the log: WHO names it there, NULL the test pad) */
static void virt_desc(SDL_VirtualJoystickDesc *d, const char *name, const char *type, const char *who)
{
    memset(d, 0, sizeof *d);
    d->version = (Uint32)sizeof *d;
    d->type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d->naxes = SDL_GAMEPAD_AXIS_COUNT;
    d->nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d->button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1u;
    d->axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1u;
    d->name = name;
    d->userdata = (void *)who;
    d->Rumble = VIRT_RUMBLE;
    virt_type(d, type);
}
/* one virtual pad: its script read, attached and opened */
static SDL_Joystick *virt_attach(const char *script_var, const char *type_var, const char *name, script_step **scr,
                                 int *scr_n, SDL_VirtualJoystickDesc *desc, SDL_JoystickID *id)
{
    const char *t = getenv(script_var);
    if (!t || !*t || !app_input_sdl_on)
        return NULL;
    *scr = read_script(t, scr_n, 6, 0);
    SDL_VirtualJoystickDesc d;
    virt_desc(&d, name, getenv(type_var), NULL);
    *desc = d;
    *id = app_input_sdl_fns.AttachVirtualJoystick(&d);
    SDL_Joystick *j = *id ? app_input_sdl_fns.OpenJoystick(*id) : NULL;
    app_say("input: %s: the virtual gamepad \"%s\" %s (%d steps)", script_var, name, j ? "attached" : "not attached", *scr_n);
    return j;
}
static void tests_virtual(void)
{
    s_virt_joy = virt_attach("APP_INPUT_VIRTUAL", "APP_INPUT_VIRTUAL_TYPE", "Piconet Test Pad", &s_virt, &s_virt_n,
                             &s_virt_desc, &s_virt_id);
    if (s_virt)   /* APP_INPUT_VIRTUAL_PLUG=F1,F2,...: at each field the test pad is unplugged, then plugged in again (a
                   * test of hot-plug: native/pad-audit) */
        s_virt_plug_n = plug_fields(getenv("APP_INPUT_VIRTUAL_PLUG"), s_virt_plug);
    if (s_virt_plug_n)
        app_say("input: APP_INPUT_VIRTUAL_PLUG: the test pad unplugged and plugged in again at %d fields", s_virt_plug_n);
    s_virt2_joy = virt_attach("APP_INPUT_VIRTUAL2", "APP_INPUT_VIRTUAL2_TYPE", "Piconet Test Pad 2", &s_virt2, &s_virt2_n,
                              &s_virt2_desc, &s_virt2_id);
    if (s_virt2)
        s_virt2_plug_n = plug_fields(getenv("APP_INPUT_VIRTUAL2_PLUG"), s_virt2_plug);
}

static void virtual_plug_one(uint64_t field, const uint64_t *plug, int plug_n, SDL_Joystick **joy, SDL_JoystickID *id,
                             const SDL_VirtualJoystickDesc *desc, const char *name)
{
    for (int i = 0; i < plug_n; i++) {
        if (plug[i] != field)
            continue;
        if (*joy) {
            app_input_sdl_fns.CloseJoystick(*joy);
            app_input_sdl_fns.DetachVirtualJoystick(*id);
            *joy = NULL, *id = 0;
            app_say("input: %s: field %llu: the test pad unplugged", name, (unsigned long long)field);
        } else {
            *id = app_input_sdl_fns.AttachVirtualJoystick(desc);
            *joy = *id ? app_input_sdl_fns.OpenJoystick(*id) : NULL;
            app_say("input: %s: field %llu: the test pad plugged in again (%s)", name, (unsigned long long)field,
                    *joy ? "attached" : "not attached");
        }
    }
}
static void virtual_plug(uint64_t field)
{
    virtual_plug_one(field, s_virt_plug, s_virt_plug_n, &s_virt_joy, &s_virt_id, &s_virt_desc, "APP_INPUT_VIRTUAL_PLUG");
    virtual_plug_one(field, s_virt2_plug, s_virt2_plug_n, &s_virt2_joy, &s_virt2_id, &s_virt2_desc, "APP_INPUT_VIRTUAL2_PLUG");
}

static void virtual_frame_one(SDL_Joystick *joy, const script_step *scr, int n, uint64_t field)
{
    if (!joy)
        return;
    static const script_step rest;
    const script_step *st = script_at(scr, n, field);
    if (!st)
        st = &rest;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
        app_input_sdl_fns.SetJoystickVirtualButton(joy, b, (st->buttons >> b & 1) != 0);
    for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; a++) {
        const int v = st->v[a] < -32768 ? -32768 : st->v[a] > 32767 ? 32767 : st->v[a];
        app_input_sdl_fns.SetJoystickVirtualAxis(joy, a, (Sint16)v);
    }
}
static void virtual_frame(uint64_t field)
{
    virtual_frame_one(s_virt_joy, s_virt, s_virt_n, field);
    virtual_frame_one(s_virt2_joy, s_virt2, s_virt2_n, field);
}

/* ---- the driver's pads (app_input.h app_input_driver_*; app_driver.c, PROTOCOL.md pad.plug, pad.unplug, pad): SDL
 * virtual gamepads as APP_INPUT_VIRTUAL's (virt_desc), plugged, set and unplugged while the program runs, at the
 * driver's place in the frame; each frame's poll gives SDL what the driver holds (as virtual_frame does a script's), so
 * SDL lists them, the device list finds them and the player's own port set-up and mapping decide what the game reads.
 * A pad asked for before SDL's gamepads start is plugged at the first poll that has them. ---- */
static const char *const s_drv_names[4] = {"Piconet Driver Pad 1", "Piconet Driver Pad 2", "Piconet Driver Pad 3",
                                           "Piconet Driver Pad 4"};
static const char *const s_drv_who[4] = {"the driver's pad 1", "the driver's pad 2", "the driver's pad 3", "the driver's pad 4"};
static struct drv_pad {
    int asked;                       /* plugged by the driver (and not unplugged since) */
    char type[16];
    SDL_VirtualJoystickDesc desc;
    SDL_JoystickID id;
    SDL_Joystick *joy;
    uint32_t buttons;                /* SDL_GamepadButton bits held */
    int16_t axes[SDL_GAMEPAD_AXIS_COUNT];
} s_drv[4];
static int s_drv_used;   /* a driver plugged a pad once: driver_pads_frame runs (no driver: one branch a poll) */
const char *app_input_driver_plug(int pad, const char *type)
{
    if (pad < 0 || pad > 3)
        return NULL;
    s_drv_used = 1;
    struct drv_pad *d = &s_drv[pad];
    if (!d->asked) {
        d->asked = 1;
        snprintf(d->type, sizeof d->type, "%s", type ? type : "xbox");
        d->buttons = 0;
        memset(d->axes, 0, sizeof d->axes);
    }
    return s_drv_names[pad];
}
int app_input_driver_attached(int pad) { return pad >= 0 && pad < 4 && s_drv[pad].joy != NULL; }
void app_input_driver_unplug(int pad)
{
    if (pad >= 0 && pad < 4)
        s_drv[pad].asked = 0;
}
int app_input_driver_plugged(int pad) { return pad >= 0 && pad < 4 && s_drv[pad].asked; }
void app_input_driver_set(int pad, int set_buttons, uint32_t buttons, uint32_t axes_given, const float axes[6])
{
    if (pad < 0 || pad > 3 || !s_drv[pad].asked)
        return;
    struct drv_pad *d = &s_drv[pad];
    if (set_buttons)
        d->buttons = buttons & ((1u << SDL_GAMEPAD_BUTTON_COUNT) - 1u);
    for (int a = 0; a < 6 && a < SDL_GAMEPAD_AXIS_COUNT; a++)
        if (axes_given >> a & 1) {
            /* sticks -1..1 to SDL's -32768..32767 (SDL's sides: x right +, y down +), triggers 0..1 to 0..32767 */
            const float v = axes[a] < -1 ? -1 : axes[a] > 1 ? 1 : axes[a];
            d->axes[a] = (int16_t)(a < 4 ? (v < 0 ? v * 32768.0f : v * 32767.0f) : (v < 0 ? 0 : v * 32767.0f));
        }
}
static void driver_pads_frame(void)
{
    for (int p = 0; p < 4; p++) {
        struct drv_pad *d = &s_drv[p];
        if (d->asked && !d->joy) {
            virt_desc(&d->desc, s_drv_names[p], d->type, s_drv_who[p]);
            d->id = app_input_sdl_fns.AttachVirtualJoystick(&d->desc);
            d->joy = d->id ? app_input_sdl_fns.OpenJoystick(d->id) : NULL;
            app_say("input: field %llu: the driver's pad %d plugged in (%s, \"%s\"): %s", (unsigned long long)frame_now(), p + 1,
                    d->type, s_drv_names[p], d->joy ? "attached" : "not attached");
            if (!d->joy && d->id)
                app_input_sdl_fns.DetachVirtualJoystick(d->id), d->id = 0;
            if (!d->joy)
                d->asked = 0;   /* (said; the driver's next plug tries again) */
        } else if (!d->asked && d->joy) {
            app_input_sdl_fns.CloseJoystick(d->joy);
            app_input_sdl_fns.DetachVirtualJoystick(d->id);
            d->joy = NULL, d->id = 0;
            app_say("input: field %llu: the driver's pad %d unplugged", (unsigned long long)frame_now(), p + 1);
        }
        if (!d->joy)
            continue;
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
            app_input_sdl_fns.SetJoystickVirtualButton(d->joy, b, (d->buttons >> b & 1) != 0);
        for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; a++)
            app_input_sdl_fns.SetJoystickVirtualAxis(d->joy, a, d->axes[a]);
    }
}

/* ---- the bus ---- */
static void port_status(int p, app_gcpad *out)
{
    memset(out, 0, sizeof *out);
    out->stick_x = out->stick_y = out->substick_x = out->substick_y = 0x80;
    if (s_ports[p].kind == APP_PORT_CONTROLLER && s_ports[p].map)
        app_input_map_status(s_ports[p].map, out);
    else if (s_ports[p].kind == APP_PORT_ADAPTER) {
        app_input_adapter_input(s_ports[p].chan, out);
        /* no controller in that channel of the adapter: no device on the port (SPEC-input.md "Adapter ports") */
        out->connected = app_input_adapter_connected(s_ports[p].chan);
    }
    /* FzgxProbe::OverridePad: port 1, by field (FZGX_PAD2..4: ports 2..4) */
    script_step *const scr = p == 0 ? s_fzgx : p < 4 ? s_fzgx_more[p - 1] : NULL;
    if (scr) {
        const script_step *st = script_at(scr, p == 0 ? s_fzgx_n : s_fzgx_more_n[p - 1], frame_now());
        if (st && st->buttons == 0xFFFF)
            return;
        app_gcpad o;
        memset(&o, 0, sizeof o);
        o.stick_x = o.stick_y = o.substick_x = o.substick_y = 0x80;
        if (st) {
            o.button = (uint16_t)st->buttons;
            o.stick_x = (uint8_t)st->v[0], o.stick_y = (uint8_t)st->v[1];
            o.substick_x = (uint8_t)st->v[2], o.substick_y = (uint8_t)st->v[3];
        }
        o.analog_a = (o.button & APP_PAD_A) ? 0xFF : 0;
        o.analog_b = (o.button & APP_PAD_B) ? 0xFF : 0;
        o.trigger_l = (o.button & APP_PAD_L) ? 0xFF : 0;
        o.trigger_r = (o.button & APP_PAD_R) ? 0xFF : 0;
        o.connected = 1;
        *out = o;
    }
}

/* SDL, once aurora-present has it loaded (Aurora starts at GXInit): tried again each second until it binds */
static void start_sdl(void)
{
    if (bind_sdl() != 0) {
        if (!s_said_bind)
            app_say("input: no SDL in %s yet: the keyboard and the tests' pads only", app_sound_library);
        s_said_bind = 1;
        return;
    }
    app_input_sdl_on = 1;
    /* SDL.cpp: SDL's own GameCube driver off while this module reads the adapter (the first opener shuts every other
     * out); agents' runs have it off by SDL_JOYSTICK_HIDAPI_GAMECUBE=0 anyway */
    if (hidden_run())   /* (a test's start: SDL's own GameCube driver never opens the adapter either) */
        app_input_adapter_forbidden = 1;
    const int ours = !app_input_adapter_forbidden && (adapter_wanted() || (s_first_start && app_input_adapter_start_scan()));
    if (app_input_adapter_forbidden && s_first_start)   /* (a hidden run: nothing, unless APP_TEST_ADAPTER_SCAN: the start's */
        app_input_adapter_start_scan();                  /*  scan against its VID:PID, never opened; ours stays 0) */
    if (ours || hidden_run())
        app_input_sdl_fns.SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_GAMECUBE, "0", SDL_HINT_OVERRIDE);
    s_gc_hint = ours;
    /* SDL's hints before its gamepads start (SPEC-input.md "SDL's settings"; SDL3's SDL_hints.h): SDL makes the devices,
     * and so the names, the launcher's helper sees (DirectInput's devices in, Windows Gaming Input out, a pair of Joy-Cons
     * one pad held upright, extended reports where SDL offers them, a PS5 pad's player light left alone), and
     * controllers keep counting while the window is not in front */
    static const struct { const char *name, *value; } hints[] = {
        {SDL_HINT_JOYSTICK_DIRECTINPUT, "1"},
        {SDL_HINT_JOYSTICK_WGI, "0"},
        {SDL_HINT_JOYSTICK_HIDAPI_COMBINE_JOY_CONS, "1"},
        {SDL_HINT_JOYSTICK_HIDAPI_VERTICAL_JOY_CONS, "1"},
        {SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "1"},
        {SDL_HINT_JOYSTICK_HIDAPI_PS5_PLAYER_LED, "0"},
        {SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"}};
    for (size_t i = 0; i < sizeof hints / sizeof hints[0]; i++)
        app_input_sdl_fns.SetHintWithPriority(hints[i].name, hints[i].value, SDL_HINT_NORMAL);
    if (!app_input_sdl_fns.WasInit(SDL_INIT_GAMEPAD) && !app_input_sdl_fns.InitSubSystem(SDL_INIT_GAMEPAD)) {
        app_say("input: SDL's gamepads do not start (%s): the keyboard and the tests' pads only", app_input_sdl_fns.GetError());
        app_input_sdl_on = 0;
        return;
    }
    /* which SDL the runtime carries (its HIDAPI drivers: the Steam Controllers, the GameCube adapter) */
    const int v = app_input_sdl_fns.GetVersion();
    app_say("input: SDL %d.%d.%d (%s)", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v),
            app_input_sdl_fns.GetRevision());
    app_say("input: SDL's controllers on%s", app_input_adapter_forbidden ? "; the GameCube adapter is never opened (SDL_JOYSTICK_HIDAPI_GAMECUBE=0)"
                                         : ours ? "; the GameCube adapter read directly (SDL's own driver for it off)" : "");
    tests_virtual();
}

/* the port's standard buttons this frame (s_ports' std): an SDL gamepad's Default controls over its own mapping, made
 * again when the devices change (a GameCube-type pad's Default follows its labels: layout_for) */
static void std_frame(int p)
{
    if (s_ports[p].kind == APP_PORT_CONTROLLER && s_ports[p].sec && s_ports[p].std_gen != app_input_device_gen) {
        s_ports[p].std_gen = app_input_device_gen;
        app_input_map_free(s_ports[p].std);
        s_ports[p].std = NULL;
        const char *dev = app_input_map_device(s_ports[p].map);
        if (dev && !strncmp(dev, "SDL/", 4)) {
            s_ports[p].std = app_input_map_with_layout(s_ports[p].sec, layout_for(dev));
            if (s_ports[p].std)
                app_say("input: port %d's layout is not its Default: the menus read it with the standard buttons", p + 1);
        }
    }
    if (s_ports[p].std && s_ports[p].kind == APP_PORT_CONTROLLER) {
        app_input_map_status(s_ports[p].std, &s_ports[p].std_pad);
        s_ports[p].std_pad.button |= s_ports[p].pad.button & APP_PAD_GET_ORIGIN;   /* (the combo's origin, as pad's) */
    } else
        s_ports[p].std_pad = s_ports[p].pad;
}

/* Every SDL gamepad read with its standard buttons (its Default layout: layout_for), whether a port has it or not
 * (README.md "Options > CONTROLLERS"): the menus (any pad works them), the ports page's held press (app_input_ctl.inc
 * ctl_claim), Solo's and Practice's port 1 (app_input_take_port1). Made again when the
 * devices change; read once a frame. */
static struct dev_std {
    char id[160];
    app_input_map *map;
    app_gcpad pad, was;                       /* this frame's, the last frame's (the glyphs' touch) */
    int stick_dir, stick_x_dir, cstick_x_dir; /* the menu's stick hysteresis (app_input_menu_sources) */
    uint16_t take_was;                        /* Solo's and Practice's port 1 (app_input_take_port1): last frame's */
    int left_out;                             /* online, no port's: its press held and left out (said once a press) */
} s_dstd[APP_INPUT_DEVICES];
static int s_dstd_n;
static unsigned s_dstd_gen;
static void dev_std_frame(void)
{
    if (s_dstd_gen != app_input_device_gen) {
        for (int i = 0; i < s_dstd_n; i++)
            app_input_map_free(s_dstd[i].map);
        s_dstd_n = 0;
        for (int i = 1; i < app_input_device_count && s_dstd_n < APP_INPUT_DEVICES; i++) {
            const app_input_device *d = &app_input_devices[i];
            if (!d->pad)
                continue;
            struct dev_std *s = &s_dstd[s_dstd_n++];
            memset(s, 0, sizeof *s);
            snprintf(s->id, sizeof s->id, "%s", d->id);
            s->map = app_input_map_load(layout_for(d->id), d->id);
        }
        s_dstd_gen = app_input_device_gen;
    }
    for (int i = 0; i < s_dstd_n; i++) {
        s_dstd[i].was = s_dstd[i].pad;
        memset(&s_dstd[i].pad, 0, sizeof s_dstd[i].pad);
        if (s_dstd[i].map)
            app_input_map_status(s_dstd[i].map, &s_dstd[i].pad);
    }
}
/* a device's standard buttons this frame (APP_PAD_*), 0 none or not an SDL gamepad */
static uint16_t dev_std_buttons(const char *id)
{
    for (int i = 0; i < s_dstd_n; i++)
        if (!strcmp(s_dstd[i].id, id))
            return s_dstd[i].pad.connected ? s_dstd[i].pad.button : 0;
    return 0;
}

/* the input's one start: its report, the settings, the keyboard (from the first poll, or earlier from app_input_start) */
static void input_first(void)
{
    if (!s_bind_tried) {
        s_bind_tried = 1;
        keyboard_device();
        const char *gc = getenv("SDL_JOYSTICK_HIDAPI_GAMECUBE");
        app_input_adapter_forbidden = (gc && gc[0] == '0') || hidden_run();
        {   /* the start report (app_report.h): what this run reads, and why */
            extern const char *app_show_asked_why;   /* app_main.c */
            const char *virt = getenv("APP_INPUT_VIRTUAL");
            app_report("pads", hidden_run() ? "virtual only" : "real controllers",
                       "%s%s; the GameCube adapter %s; virtual pads: %s", s_helper ? "the controller helper" : app_show_asked_why,
                       hidden_run() ? ": a real controller is never opened" : "",
                       (gc && gc[0] == '0') ? "never opened (SDL_JOYSTICK_HIDAPI_GAMECUBE=0)"
                       : hidden_run() ? "never opened (a test's start)" : "read when a port asks for it",
                       virt && virt[0] ? "APP_INPUT_VIRTUAL's" : "the driver's when it plugs them (pad.plug), else none");
        }
        tests_start();
        if (!s_helper)
            options_test_start();
        app_at_end(app_input_end);
    }
    if (!s_settings_read)
        read_settings();
}

/* (render1-a3r4, G1: main's order) the input's start and SDL's gamepads ONCE at the program's start, before the first picture:
 * gfx_aurora.c calls it (gfx_config.before_start) on this same main thread once the renderer library is loaded (SDL3 with it)
 * and before Aurora starts. SDL_InitSubSystem(SDL_INIT_GAMEPAD) enumerates the devices (~160 ms measured, a3r4-g5c): it ran in
 * the first PADRead, at copy 9 of the cold ring, held the game's frame there. The first poll then finds it done; with no SDL
 * loaded yet the poll tries each second as before */
void app_input_start(void)
{
    input_first();
    if (!app_input_sdl_on && (app_sound_library || s_helper))
        start_sdl();
}

static void poll_frame(uint64_t frame);
/* the game thread's time in the polls (two clock reads a frame): the long frame's line names it among its parts
 * (app_seam_part "the input's poll"), the input's end says the run's total and the longest (diag-1: the adapter's
 * presence scan of 0.7.32 hid here, 20-50 ms a frame named nowhere) */
static double s_poll_s, s_poll_most;
static uint64_t s_polls, s_poll_most_field;
void app_input_poll(void)
{
    const uint64_t frame = frame_now();
    if (frame == s_polled)
        return;
    s_polled = frame;
    const double t0 = app_seam_now();
    poll_frame(frame);
    const double s = app_seam_now() - t0;
    app_seam_part("the input's poll", s);
    s_poll_s += s, s_polls++;
    if (s > s_poll_most)
        s_poll_most = s, s_poll_most_field = frame;
}
#define COMBO_FIELDS 180   /* three seconds of fields, 59.94 a second (179.8: the 180th field held) */
static void poll_frame(uint64_t frame)
{
    input_first();
    if (!app_input_sdl_on && (app_sound_library || s_helper) && frame % 60 == 0)
        start_sdl();
    if (app_input_sdl_on) {
        virtual_plug(frame);
        virtual_frame(frame);
        app_input_touch_frame(hidden_run());
        if (s_drv_used)
            driver_pads_frame();
        /* a pad plugged in or out must never stall the game (decision 41): one line at each add or remove with what
           SDL's update and our device list cost on this thread, the longest update of the last 2 s beside it. Two clock
           reads a field. Our list follows SDL's every field (p351): a pad is in it the field SDL has it, so a press made
           right after a plug counts (it was every 30 fields with a pad plugged: a press in the half second after a
           plug was lost; with none plugged it was already every field, so the cost is the one the game already took). */
        static double upd_max;
        static uint64_t upd_max_field;
        const double t0 = app_seam_now();
        app_input_sdl_fns.UpdateJoysticks();
        const double t1 = app_seam_now();
        if ((t1 - t0) * 1e3 >= upd_max || frame - upd_max_field > 120)
            upd_max = (t1 - t0) * 1e3, upd_max_field = frame;
        s_dev_added = s_dev_gone = 0;
        update_devices();
        if (s_dev_added || s_dev_gone)
            app_say("[pad-time] game thread, field %llu: %d pad(s) added, %d gone: SDL_UpdateJoysticks %.2f ms (the longest "
                    "of the last 2 s %.2f ms, field %llu), our device list %.2f ms", (unsigned long long)frame, s_dev_added,
                    s_dev_gone, (t1 - t0) * 1e3, upd_max, (unsigned long long)upd_max_field, (app_seam_now() - t1) * 1e3);
        dev_std_frame();
    }
    if (s_first_start)
        first_start();
    /* a port set to the adapter while the game runs (the Controller page): SDL's own GameCube driver let go of it, as
     * at SDL's start (SDL's HIDAPI drivers follow their hints as they change) */
    /* the ports page waits for a press (app_input_ctl.inc ctl_claim): the adapter read too, so that a GameCube controller
     * on it can take a port no port of the adapter's has */
    const int claiming = s_claim_frame != ~0ull && frame <= s_claim_frame + 2;
    if (app_input_sdl_on && !s_helper && !s_gc_hint && !app_input_adapter_forbidden && (adapter_wanted() || claiming)) {
        app_input_sdl_fns.SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_GAMECUBE, "0", SDL_HINT_OVERRIDE);
        s_gc_hint = 1;
        app_say("input: a port is set to the GameCube adapter: SDL's own driver for it off, the adapter read directly");
    }
    app_input_adapter_poll(adapter_wanted() && (!s_helper || s_helper_adapter) ? 1 : claiming && !s_helper ? 2 : 0);
    for (int p = 0; p < 4; p++) {
        app_gcpad *pad = &s_ports[p].pad;
        port_status(p, pad);
        /* X+Y+Start held three seconds: the controller's own reset of its rest position (Nintendo's controller
         * documentation; SPEC-input.md "X+Y+Start"): on the field the three seconds are reached the status asks for the
         * origin, once a hold; letting go of one of the three, or another button joining, starts over */
        if (pad->connected && (pad->button & (uint16_t)~APP_PAD_GET_ORIGIN) == (APP_PAD_X | APP_PAD_Y | APP_PAD_START)) {
            if (++s_ports[p].combo == COMBO_FIELDS) {
                pad->button |= APP_PAD_GET_ORIGIN;
                app_say("input: port %d: X+Y+Start held three seconds: its rest position taken again", p + 1);
            }
        } else
            s_ports[p].combo = 0;
        std_frame(p);
    }
    if (!s_helper) {
        touch_frame();
        app_input_field();
        rumble_test_frame();
        options_test_frame(frame);
    }
}

/* ---- for the controller helper (app_input_helper.c) ---- */
void app_input_helper_mode(void)
{
    s_helper = 1;
    s_helper_tick = 59;   /* its first tick is 60: SDL starts at once (it is tried every 60) */
}
void app_input_helper_tick(void)
{
    s_helper_tick++;
    app_input_poll();
}
void app_input_helper_ask_adapter(void) { s_helper_adapter = 1; }
int app_input_helper_adapter_wanted(void) { return adapter_wanted(); }
void app_input_helper_reload(void) { s_settings_read = 0; }
int app_input_helper_kind(int port) { return s_ports[port & 3].raw_kind; }
/* the device a port's mapping names (Dolphin's default device when it names none) and whether it is there */
const char *app_input_helper_port_device(int port, int *connected)
{
    const app_input_map *m = s_ports[port & 3].map;   /* (every port has one in the helper) */
    const char *d = m ? app_input_map_device(m) : app_input_devices[0].id;   /* a section with no Device: "" as Dolphin's */
    *connected = d[0] && app_input_device_find(d) != NULL;
    return d;
}
/* Pad::Rumble / GCAdapter::Output, no race to ask */
void app_input_helper_rumble(int port, double strength)
{
    const int p = port & 3;
    s_motor_on[p] = strength > 0;
    rumble(p, strength);
}

void app_input_pad(int port, app_gcpad *out)
{
    app_input_poll();
    *out = s_ports[port & 3].pad;
}

void app_input_pad_standard(int port, app_gcpad *out)
{
    app_input_poll();
    *out = s_ports[port & 3].std_pad;
}

int app_input_port_kind(int port)
{
    app_input_poll();
    return s_ports[port & 3].kind;
}

/* ---- rumble ---- */
int app_core_rumble_allowed(void);        /* app_core.cpp: fzgx::RumbleAllowed */
int sim_rule_rumble_local_drives(void);   /* sim_rules_rumble.c: the AI does not drive the local seat, not finished */
static uint64_t s_rumble_passed, s_rumble_held;

/* net/rumble.cpp RumbleWanted: the core's RumbleAllowed (the Rumble option, not spectating, not a replay) and the
 * local seat driven by the player (the menu's demo race: the AI drives it, no rumble) */
/* Driving the demo (app_step.c app_demo_driving): no race of the core's, the player drives: allowed (each port's own
 * Rumble is its mapping's: app_input_tune) */
int app_demo_driving(void);
static int rumble_option(void)
{
    if (app_demo_driving())
        return 1;
    return app_core_rumble_allowed();
}
/* ... and the race not standing (a practice's pause or a mode's, app_step.c app_race_stands): the game's own paused
 * frame stops every motor (fn_1_37AA8's fn_1_F7578: PADControlAllMotors, stop hard) */
int app_race_stands(void);
static int rumble_allowed(void) { return rumble_option() && sim_rule_rumble_local_drives() && !app_race_stands(); }

static void rumble(int p, double strength)
{
    if (s_ports[p].kind == APP_PORT_ADAPTER)
        app_input_adapter_output(s_ports[p].chan, strength > 0, s_ports[p].adapter_rumble);
    else if (s_ports[p].kind == APP_PORT_CONTROLLER && s_ports[p].map)
        app_input_map_rumble(s_ports[p].map, strength);
}

void app_input_motor(int port, uint32_t command)
{
    const int p = port & 3;
    double strength = command == 1 ? 1.0 : 0.0;   /* SendCommand: 0 stop, 1 rumble, 2 stop hard */
    if (strength > 0) {
        const int allowed = rumble_allowed();
        ++*(allowed ? &s_rumble_passed : &s_rumble_held);
        if (!allowed)
            strength = 0;
    }
    s_motor_on[p] = strength > 0;
    if (p == s_test_port && strength <= 0)
        return;   /* the page's rumble test holds the motor for its 400 ms */
    rumble(p, strength);
}

void app_input_field(void)
{
    /* a motor running when rumble stops being allowed is stopped (only then: the game's memory is up once a motor
     * ran, the PAD calls being the game's) */
    int on = 0;
    for (int p = 0; p < 4; p++)
        on |= s_motor_on[p];
    if (!on || rumble_allowed())
        return;
    for (int p = 0; p < 4; p++)
        if (s_motor_on[p])
            rumble(p, 0.0), s_motor_on[p] = 0;
    app_say("input: rumble: held from here (the controllers' motors stopped)");
}

void app_input_end(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    rumble_test_stop();
    for (int p = 0; p < 4; p++)
        if (s_motor_on[p])
            rumble(p, 0.0);
    app_input_adapter_close();
    app_input_adapter_report();
    if (s_polls)
        app_say("input: the game thread's polls: %llu, %.0f ms in all (a mean of %.3f ms), the longest %.2f ms (field %llu)",
                (unsigned long long)s_polls, s_poll_s * 1e3, s_poll_s * 1e3 / (double)s_polls, s_poll_most * 1e3,
                (unsigned long long)s_poll_most_field);
    if (s_rumble_passed || s_rumble_held)
        app_say("input: rumble: %llu commands ran a motor, %llu were held back (held while the player does not drive or the race stands)",
                (unsigned long long)s_rumble_passed, (unsigned long long)s_rumble_held);
}

/* ---- the menu ---- */
/* The keys on a window that is SDL's and not the program's (Windows, and Linux's shown window: app_window_keys), as
 * menu_sdl.c read them: the arrows, Space chooses, Esc back; Enter the chat's (menu.h menu_keys_off) */
static uint32_t sdl_menu_keys(void)
{
#ifdef _WIN32
    return 0;
#else
    int app_window_shown(void);
    if (app_window_shown())
        return 0;   /* the program's own window's keys are app_window_keys (app_window_sdl.c), typing kept out of them */
    int nk = 0;
    const bool *k = app_input_sdl_on ? app_input_sdl_fns.GetKeyboardState(&nk) : NULL;
    if (!k || nk <= SDL_SCANCODE_UP)
        return 0;
    uint32_t b = 0;
    if (k[SDL_SCANCODE_UP])
        b |= MENU_BTN_UP;
    if (k[SDL_SCANCODE_DOWN])
        b |= MENU_BTN_DOWN;
    if (k[SDL_SCANCODE_SPACE])
        b |= MENU_BTN_OK;
    if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_KP_ENTER])
        b |= MENU_BTN_ENTER;   /* (the chat's, never a menu's confirm: menu.h menu_keys_off) */
    if (k[SDL_SCANCODE_ESCAPE])
        b |= MENU_BTN_BACK;
    if (k[SDL_SCANCODE_LEFT])
        b |= MENU_BTN_LEFT;
    if (k[SDL_SCANCODE_RIGHT])
        b |= MENU_BTN_RIGHT;
    if (k[SDL_SCANCODE_Q])
        b |= MENU_BTN_L;
    if (k[SDL_SCANCODE_E])
        b |= MENU_BTN_R;
    if (k[SDL_SCANCODE_X])
        b |= MENU_BTN_X;
    if (k[SDL_SCANCODE_Y])
        b |= MENU_BTN_Y;
    if (k[SDL_SCANCODE_Z])
        b |= MENU_BTN_Z;
    if (k[SDL_SCANCODE_TAB])
        b |= MENU_BTN_SOCIAL;   /* (Social: menu_social.c) */
    if (k[SDL_SCANCODE_LEFTBRACKET])
        b |= MENU_BTN_CLEFT;
    if (k[SDL_SCANCODE_RIGHTBRACKET])
        b |= MENU_BTN_CRIGHT;
    return b;
#endif
}

/* the stick (menu_sdl.c's rule): past half way it counts, back under a quarter it lets go */
static int stick_dir(int *dir, int v)
{
    if (v > 64)
        *dir = 1;
    else if (v < -64)
        *dir = -1;
    else if (v > -32 && v < 32)
        *dir = 0;
    return *dir;
}

static const app_input_device *port_device(int p);
/* one pad's standard buttons as the menu's (MENU_BTN_*); dir: its stick hysteresis (along, across, the C-stick across);
 * no_course, no_social: the keyboard port's mapped pad (no D-pad course; no Social) */
static uint32_t menu_bits(const app_gcpad *pad, int dir[3], int no_course, int no_social, uint32_t *st)
{
    uint32_t b = 0;
    if (pad->button & APP_PAD_UP)
        b |= MENU_BTN_UP;
    if (pad->button & APP_PAD_DOWN)
        b |= MENU_BTN_DOWN;
    /* (the keyboard port's mapped D-pad across: its arrows' LEFT / RIGHT, with the sticks' (no course): the owner's
     * stick, app_padowner.c) */
    if (pad->button & APP_PAD_LEFT)
        *(no_course ? st : &b) |= MENU_BTN_LEFT;
    if (pad->button & APP_PAD_RIGHT)
        *(no_course ? st : &b) |= MENU_BTN_RIGHT;
    /* the D-pad's sides alone (menu.h MENU_BTN_DLEFT: the demo's course), a pad's: not the keyboard port's mapped
     * D-pad keys (no course keys on the keyboard; its keys stay the arrows' MENU_BTN_LEFT / MENU_BTN_RIGHT) */
    if ((pad->button & (APP_PAD_LEFT | APP_PAD_RIGHT)) && !no_course)
        b |= (pad->button & APP_PAD_LEFT ? MENU_BTN_DLEFT : 0) | (pad->button & APP_PAD_RIGHT ? MENU_BTN_DRIGHT : 0);
    if (pad->button & APP_PAD_A)
        b |= MENU_BTN_OK;
    if (pad->button & APP_PAD_START)
        b |= MENU_BTN_START;   /* (START alone: never A too; a screen gives it its own job or it does nothing) */
    if (pad->button & APP_PAD_L)
        b |= MENU_BTN_L;
    if (pad->button & APP_PAD_R)
        b |= MENU_BTN_R;
    if (pad->button & APP_PAD_X)
        b |= MENU_BTN_X;
    if (pad->button & APP_PAD_Y)
        b |= MENU_BTN_Y;
    if (pad->button & APP_PAD_Z)
        b |= MENU_BTN_Z | (no_social ? 0 : MENU_BTN_SOCIAL);   /* Social: a pad's Z, never the keyboard port's key */
    if (pad->button & APP_PAD_B)
        b |= MENU_BTN_BACK;
    const int y = stick_dir(&dir[0], (int)pad->stick_y - 0x80);   /* the GameCube's y: up is + */
    if (y > 0)
        *st |= MENU_BTN_UP;
    if (y < 0)
        *st |= MENU_BTN_DOWN;
    const int x = stick_dir(&dir[1], (int)pad->stick_x - 0x80);
    if (x < 0)
        *st |= MENU_BTN_LEFT;
    if (x > 0)
        *st |= MENU_BTN_RIGHT;
    const int c = stick_dir(&dir[2], (int)pad->substick_x - 0x80);
    if (c < 0)
        *st |= MENU_BTN_CLEFT;
    if (c > 0)
        *st |= MENU_BTN_CRIGHT;
    return b;
}
/* a port the menus read through its own pad: not one whose device is an SDL gamepad (every one of those is read as a
 * device below), unless a test's script drives it */
static int port_menu_read(int p)
{
    const app_input_device *d = port_device(p);
    const int scripted = p == 0 ? s_fzgx != NULL : s_fzgx_more[p - 1] != NULL;
    return scripted || !d || !d->pad;
}
static int device_on_port(const char *id);
int app_pad_racing(int port);   /* app_pad.c: the port's pad races now (its racing layout) */
/* the device is a port's whose pad races now: the menus read it through that port's racing layout */
static int device_racing(const char *id)
{
    for (int p = 0; p < 4; p++) {
        const app_input_device *d = port_device(p);
        if (d && !strcmp(d->id, id) && app_pad_racing(p))
            return 1;
    }
    return 0;
}
/* online (its pages, the lobby, a race of the lobby raced or watched): the menus read the ports' pads only
 * (app_input_menu_ports_only) */
static int s_menu_ports_only;
void app_input_menu_ports_only(int on) { s_menu_ports_only = on != 0; }
/* The menus' buttons: the window's keys, the ports' pads that are not SDL gamepads (the keyboard port's mapping, the
 * adapter's ports, a test's script), and every connected SDL gamepad with its standard buttons, whether a port has it
 * or not (pad audit 2026-11-20: a second pad, or a PlayStation pad when the Xbox pad died, did nothing in the menus
 * once the settings named one pad: the menus read the four ports only). Online only the ports' SDL gamepads: a second
 * pad bumped mid-race opened the race's pause menu, took the racer's control from the port's pad and its A could
 * reach LEAVE RACE (review 2026-11-20 item 4). */
int app_pad_owner_inside(void);              /* app_padowner.c: the owner reading */
void app_pad_owner_around(const char *what);   /* ... a read around it: THE OWNER CHECK's FAILURE */
uint32_t app_input_menu_sources(uint32_t *sticks, uint32_t *keys, uint32_t down[2])
{
    if (!app_pad_owner_inside())
        app_pad_owner_around("the menus' buttons");
    app_input_poll();
    const uint32_t mask = menu_keys_mask();   /* (a chat style on keyboard and mouse: menu.h menu_keys_off) */
    down[1] = app_window_keys() | sdl_menu_keys();
    *keys = down[1] & mask;
    *sticks = 0;
    uint32_t b = 0, kb_port = 0;   /* (kb_port: the keyboard port's buttons a covered page leaves out, held all the same) */
    for (int p = 0; p < 4; p++) {
        /* (the standard buttons on any layout: layouts change racing only. A port whose pad races now (app_pad.c
         * app_pad_racing: the drive seated, a race of the lobby) reads its racing layout here too, SDL gamepad or not:
         * the drive's START and D-pad course, the live pause menu's START, are then the controls the race reads, and a
         * layout's race control on the pad's Start or D-pad is the race's alone, never a menu's press as well) */
        const int racing = app_pad_racing(p);
        const app_gcpad *pad = racing ? &s_ports[p].pad : &s_ports[p].std_pad;
        if (!pad->connected || !(racing || port_menu_read(p)))
            continue;
        const app_input_device *d = port_device(p);
        const int left_out = d && d->keyboard && mask != ~0u;   /* (the keyboard port's letters move no menu there) */
        app_gcpad kb;
        if (!racing && app_input_port_keyboard(p) && s_ports[p].map) {   /* (no menu reads the keyboard's Enter) */
            s_enter_hidden = 1;
            app_input_map_status(s_ports[p].map, &kb);
            s_enter_hidden = 0;
            kb.button |= pad->button & APP_PAD_GET_ORIGIN;
            pad = &kb;
        }
        int dir[3] = {s_ports[p].stick_dir, s_ports[p].stick_x_dir, s_ports[p].cstick_x_dir};
        if (left_out) {
            uint32_t st = 0;
            kb_port |= menu_bits(pad, dir, app_input_port_keyboard(p), 1, &st);   /* (its stick's hysteresis kept) */
            continue;
        }
        b |= menu_bits(pad, dir, app_input_port_keyboard(p), d && d->keyboard, sticks);
        s_ports[p].stick_dir = dir[0], s_ports[p].stick_x_dir = dir[1], s_ports[p].cstick_x_dir = dir[2];
    }
    for (int i = 0; i < s_dstd_n; i++) {
        struct dev_std *s = &s_dstd[i];
        if (!s->pad.connected || device_racing(s->id))
            continue;                                 /* (a racing port's pad: read above, by its racing layout) */
        if (s_menu_ports_only && !device_on_port(s->id)) {
            const uint16_t keys = s->pad.button & 0x1F7Fu;   /* (its buttons, as a touch reads them) */
            if (keys && !s->left_out)
                app_say("input: menus: online: %s is no port's pad: its press is left out", s->id);
            s->left_out = keys != 0;
            continue;
        }
        s->left_out = 0;
        int dir[3] = {s->stick_dir, s->stick_x_dir, s->cstick_x_dir};
        b |= menu_bits(&s->pad, dir, 0, 0, sticks);
        s->stick_dir = dir[0], s->stick_x_dir = dir[1], s->cstick_x_dir = dir[2];
    }
    down[0] = b | kb_port;
    return b;
}

/* ---- the glyphs (menu/menu_glyph.h): the device the player last touched, and its button for a menu action ----
 * The menu's actions are the GameCube's buttons as the ports read them (app_input_menu_sources), or the window's own
 * keys. A port is touched when its pad changes (a button, a stick or trigger pushed well past its rest); the window's
 * keyboard or mouse when a key, a button or the wheel is pressed or the mouse moves (app_window_touches). The glyph is
 * then that port's device's: the adapter's (or an SDL GameCube pad's) m-overlay art; a gamepad's Kenney prompt by
 * SDL's type and its button's label, through the port's own mapping (Buttons/A = `Button B`: the action OK shows that
 * pad's B); the keyboard's keys (the window's menu keys: Enter, Esc, Q, E ...; START the port's mapped Start). */
unsigned app_window_touches(void);   /* app_window.c */
enum { GLYPHS_KEYBOARD, GLYPHS_GAMECUBE, GLYPHS_XBOX, GLYPHS_PLAYSTATION, GLYPHS_SWITCH, GLYPHS_STEAM };
static struct {
    int port;                 /* the port last touched (-1 none yet) */
    int keyboard;             /* the window's keyboard or mouse touched after it */
    unsigned window_touches;
    app_gcpad was[4];
    unsigned gen;             /* menu_glyph_generation */
    int set, said_set, said_port;
    char dev[160];            /* an SDL gamepad no port reads, touched after the port (its glyphs: its standard layout's) */
} s_touch = {.port = -1, .said_set = -1, .said_port = -2};

static int pad_touched(const app_gcpad *was, const app_gcpad *now)
{
    if (((was->button ^ now->button) & 0x1F7Fu) && (now->button & 0x1F7Fu))
        return 1;
    const int sticks[2][2] = {{now->stick_x, now->stick_y}, {now->substick_x, now->substick_y}};
    const int before[2][2] = {{was->stick_x, was->stick_y}, {was->substick_x, was->substick_y}};
    for (int k = 0; k < 2; k++)
        for (int a = 0; a < 2; a++)
            if (abs(sticks[k][a] - 128) > 48 && abs(before[k][a] - 128) <= 48)
                return 1;
    return (now->trigger_l > 100 && was->trigger_l <= 100) || (now->trigger_r > 100 && was->trigger_r <= 100);
}
/* a port's device as its mapping names it: the keyboard, an SDL gamepad, or none (the adapter's port, nothing) */
static const app_input_device *port_device(int p)
{
    if (s_ports[p].kind != APP_PORT_CONTROLLER || !s_ports[p].map)
        return NULL;
    const char *d = app_input_map_device(s_ports[p].map);
    return d && d[0] ? app_input_device_find(d) : &app_input_devices[0];   /* (no Device: Dolphin's default, the keyboard) */
}
int app_input_port_keyboard(int port)
{
    const app_input_device *d = port_device(port & 3);
    return d && d->keyboard && !((port & 3) == 0 && s_fzgx);   /* (a test's FZGX_PAD is port 1's pad, whatever its device) */
}
/* SDL_GAMEPAD_TYPE_STEAM: every Steam pad since SDL 3.4.11, appended after GAMECUBE (our SDL headers are 3.4.10's) */
#define APP_GAMEPAD_TYPE_STEAM ((SDL_GamepadType)(SDL_GAMEPAD_TYPE_GAMECUBE + 1))
/* the one answer to "what kind of device is this" (MCTL_*, menu_ctl.h): the glyphs and Options > CONTROLLERS' pictures
 * follow it. Valve's pads by their USB ids (SDL's own: the 2015 Steam Controller 28de:1101 legacy, 1102 wired, 1105/1106
 * Bluetooth, 1142 the dongle; the 2026 one ("Triton") 1302 wired, 1303 BLE, 1304/1305 the dongles; the Steam Deck 1205,
 * drawn as the 2026 pad, the closest of Kenney's shapes); through Steam Input SDL reports the real device's ids, type and
 * name. Then SDL's type; a device with no gamepad of SDL's by its name. */
static int device_kind(const app_input_device *d)
{
    if (!d)
        return MCTL_NONE;
    if (d->keyboard)
        return MCTL_KEYBOARD;
    const char *s1 = strchr(d->id, '/'), *s2 = s1 ? strchr(s1 + 1, '/') : NULL, *name = s2 ? s2 + 1 : d->id;
    if (d->pad && app_input_sdl_fns.GetGamepadVendor && app_input_sdl_fns.GetGamepadVendor(d->pad) == 0x28DE) {
        switch (app_input_sdl_fns.GetGamepadProduct(d->pad)) {
        case 0x1101: case 0x1102: case 0x1105: case 0x1106: case 0x1142: return MCTL_STEAM;
        case 0x1302: case 0x1303: case 0x1304: case 0x1305: case 0x1205: return MCTL_STEAM2026;
        default: break;
        }
    }
    if (!d->pad || !app_input_sdl_fns.GetGamepadType)
        return strstr(name, "Steam Deck") ? MCTL_STEAM2026 : strstr(name, "Steam Controller") ? MCTL_STEAM : MCTL_GENERIC;
    switch (app_input_sdl_fns.GetGamepadType(d->pad)) {
    case SDL_GAMEPAD_TYPE_XBOX360: case SDL_GAMEPAD_TYPE_XBOXONE: return MCTL_XBOX;
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return MCTL_PLAYSTATION;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return MCTL_SWITCH;
    case SDL_GAMEPAD_TYPE_GAMECUBE: return MCTL_GAMECUBE;
    default:
        return app_input_sdl_fns.GetGamepadType(d->pad) == APP_GAMEPAD_TYPE_STEAM ? (strstr(name, "Steam Deck") ? MCTL_STEAM2026 : MCTL_STEAM)
               : MCTL_GENERIC;
    }
}
static int set_of_device(const app_input_device *d)
{
    switch (device_kind(d)) {
    case MCTL_NONE: case MCTL_KEYBOARD: return GLYPHS_KEYBOARD;
    case MCTL_GAMECUBE: return GLYPHS_GAMECUBE;
    case MCTL_PLAYSTATION: return GLYPHS_PLAYSTATION;
    case MCTL_SWITCH: return GLYPHS_SWITCH;
    case MCTL_STEAM: case MCTL_STEAM2026: return GLYPHS_STEAM;
    default: return GLYPHS_XBOX;
    }
}
static int set_of_port(int p)
{
    if (p < 0)
        return GLYPHS_KEYBOARD;
    if (s_ports[p].kind == APP_PORT_ADAPTER)
        return GLYPHS_GAMECUBE;
    return set_of_device(port_device(p));
}
/* the SDL gamepad of a game port (not scripted) */
static int device_on_port(const char *id)
{
    for (int p = 0; p < 4; p++) {
        const app_input_device *d = port_device(p);
        if (d && !strcmp(d->id, id) && !port_menu_read(p))
            return 1;
    }
    return 0;
}
/* each frame (app_input_poll): who was touched */
static void touch_frame(void)
{
    for (int p = 0; p < 4; p++) {
        const app_gcpad *now = &s_ports[p].pad;
        if (now->connected && pad_touched(&s_touch.was[p], now))
            s_touch.port = p, s_touch.keyboard = 0, s_touch.dev[0] = 0;
        s_touch.was[p] = *now;
    }
    for (int i = 0; i < s_dstd_n; i++)   /* a pad no port reads (it works the menus; online it does not) */
        if (!s_menu_ports_only && s_dstd[i].pad.connected && pad_touched(&s_dstd[i].was, &s_dstd[i].pad) &&
            !device_on_port(s_dstd[i].id))
            snprintf(s_touch.dev, sizeof s_touch.dev, "%s", s_dstd[i].id), s_touch.keyboard = 0;
    const app_input_device *td = s_touch.dev[0] ? app_input_device_find(s_touch.dev) : NULL;
    if (s_touch.dev[0] && !td)
        s_touch.dev[0] = 0;
    const unsigned t = app_window_touches();
    if (t != s_touch.window_touches)
        s_touch.window_touches = t, s_touch.keyboard = 1;
    int p = s_touch.port;
    if (p < 0)   /* nothing touched yet: the first port with a controller in it */
        for (int q = 0; q < 4 && p < 0; q++)
            if (s_ports[q].pad.connected)
                p = q;
    int set = s_touch.keyboard ? GLYPHS_KEYBOARD : td ? set_of_device(td) : set_of_port(p);
    {   /* tests: APP_GLYPHS_TEST=gamecube|keyboard: that set whatever was touched (a still's hints; the adapter's art) */
        static const char *t = (const char *)1;
        if (t == (const char *)1)
            t = getenv("APP_GLYPHS_TEST");
        if (t && !strcmp(t, "gamecube"))
            set = GLYPHS_GAMECUBE;
        else if (t && !strcmp(t, "keyboard"))
            set = GLYPHS_KEYBOARD;
    }
    if (set != s_touch.set || p != s_touch.said_port) {
        s_touch.set = set, s_touch.gen++;
        static const char *const names[] = {"the keyboard's keys", "GameCube (m-overlay)", "Xbox", "PlayStation", "Switch",
                                            "Steam"};
        if (set != s_touch.said_set)
            app_say("input: the glyphs are %s (port %d%s)", names[set], p + 1, s_touch.keyboard ? ", the window's keyboard or mouse" : "");
        s_touch.said_set = set, s_touch.said_port = p;
    }
}
static unsigned glyph_generation(void) { return s_touch.gen + app_input_device_gen; }

/* the generic place of an SDL input name (Dolphin's SDLGamepad.cpp names) */
enum { G_NONE, G_FACE, G_LSHOULDER, G_RSHOULDER, G_LTRIGGER, G_RTRIGGER, G_START, G_BACK, G_DPAD, G_LSTICK, G_RSTICK,
       G_LTHUMB, G_RTHUMB };
static int sdl_place(const char *n, int *button, char *dir)
{
    static const struct { const char *name; int place, button; char dir; } t[] = {
        {"Button S", G_FACE, SDL_GAMEPAD_BUTTON_SOUTH, 0}, {"Button E", G_FACE, SDL_GAMEPAD_BUTTON_EAST, 0},
        {"Button W", G_FACE, SDL_GAMEPAD_BUTTON_WEST, 0}, {"Button N", G_FACE, SDL_GAMEPAD_BUTTON_NORTH, 0},
        {"Button A", G_FACE, SDL_GAMEPAD_BUTTON_SOUTH, 0}, {"Button B", G_FACE, SDL_GAMEPAD_BUTTON_EAST, 0},
        {"Button X", G_FACE, SDL_GAMEPAD_BUTTON_WEST, 0}, {"Button Y", G_FACE, SDL_GAMEPAD_BUTTON_NORTH, 0},
        {"Shoulder L", G_LSHOULDER, 0, 0}, {"Shoulder R", G_RSHOULDER, 0, 0}, {"Trigger L", G_LTRIGGER, 0, 0},
        {"Trigger R", G_RTRIGGER, 0, 0}, {"Start", G_START, 0, 0}, {"Back", G_BACK, 0, 0}, {"Thumb L", G_LTHUMB, 0, 0},
        {"Thumb R", G_RTHUMB, 0, 0}, {"Pad N", G_DPAD, 0, 'u'}, {"Pad S", G_DPAD, 0, 'd'}, {"Pad W", G_DPAD, 0, 'l'},
        {"Pad E", G_DPAD, 0, 'r'}, {"Left X-", G_LSTICK, 0, 'l'}, {"Left X+", G_LSTICK, 0, 'r'},
        {"Left Y+", G_LSTICK, 0, 'u'}, {"Left Y-", G_LSTICK, 0, 'd'}, {"Right X-", G_RSTICK, 0, 'l'},
        {"Right X+", G_RSTICK, 0, 'r'}, {"Right Y+", G_RSTICK, 0, 'u'}, {"Right Y-", G_RSTICK, 0, 'd'}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (!strcmp(n, t[i].name)) {
            *button = t[i].button, *dir = t[i].dir;
            return t[i].place;
        }
    return G_NONE;
}
static void art1(menu_glyph_look *g, const char *art, uint32_t rgb)
{
    if (g->n < 3)
        g->art[g->n] = art, g->rgb[g->n] = rgb, g->n++;
}
/* the GameCube's own (m-overlay's skin; L and R Kenney's GameCube triggers): a button by its letter, the D-pad by its
 * sides ('h' across, 'v' up and down), the sticks */
static void gc_art(menu_glyph_look *g, char b, char dir)
{
    switch (b) {
    case 'A': art1(g, "m-overlay/a-pressed", 0x00E196); break;
    case 'B': art1(g, "m-overlay/b-pressed", 0xE60000); break;
    case 'X': art1(g, "m-overlay/x-pressed", 0xFFFFFF); break;
    case 'Y': art1(g, "m-overlay/y-pressed", 0xFFFFFF); break;
    case 'Z': art1(g, "m-overlay/z-pressed", 0xA54BA5); break;
    case 'S': art1(g, "m-overlay/start-pressed", 0xFFFFFF); break;
    case 'L': art1(g, "kenney/gamecube_trigger_l", 0xFFFFFF); break;
    case 'R': art1(g, "kenney/gamecube_trigger_r", 0xFFFFFF); break;
    case 'D':
        art1(g, "m-overlay/d-pad-gate", 0xFFFFFF);
        if (dir == 'u' || dir == 'v')
            art1(g, "m-overlay/d-pad-pressed-up", 0xFFFFFF);
        if (dir == 'd' || dir == 'v')
            art1(g, "m-overlay/d-pad-pressed-down", 0xFFFFFF);
        if (dir == 'l' || dir == 'h')
            art1(g, "m-overlay/d-pad-pressed-left", 0xFFFFFF);
        if (dir == 'r' || dir == 'h')
            art1(g, "m-overlay/d-pad-pressed-right", 0xFFFFFF);
        break;
    case 'M': art1(g, "m-overlay/joystick-gate", 0xFFFFFF), art1(g, "m-overlay/joystick", 0xFFFFFF); break;
    case 'C': art1(g, "m-overlay/c-stick-gate", 0xFFEB00), art1(g, "m-overlay/c-stick", 0xFFEB00); break;
    default: break;
    }
}
static const char *dir_word(char d)
{
    return d == 'u' ? "up" : d == 'd' ? "down" : d == 'l' ? "left" : d == 'r' ? "right" : d == 'h' ? "horizontal" : d == 'v' ? "vertical" : "";
}
/* a gamepad's Kenney prompt for a place */
static void pad_art(menu_glyph_look *g, int set, int place, int label, char dir)
{
    static char name[64];   /* (art1 keeps the pointer: names from a table below, or this one's single use) */
    const char *k = set == GLYPHS_PLAYSTATION ? "playstation" : set == GLYPHS_SWITCH ? "switch" : set == GLYPHS_STEAM ? "steam" : "xbox";
    /* Valve's pads (both Steam Controllers, the Deck): Kenney's Steam Controller set; its left stick is "steam_stick",
     * the right stick's place the right trackpad's ("steam_pad", no axis pictures) */
    const int ti = set == GLYPHS_PLAYSTATION ? 1 : set == GLYPHS_SWITCH ? 2 : set == GLYPHS_STEAM ? 3 : 0;
    switch (place) {
    case G_FACE: {
        static const char *const xbox[] = {"", "kenney/xbox_button_color_a", "kenney/xbox_button_color_b", "kenney/xbox_button_color_x",
                                           "kenney/xbox_button_color_y", "kenney/playstation_button_color_cross",
                                           "kenney/playstation_button_color_circle", "kenney/playstation_button_color_square",
                                           "kenney/playstation_button_color_triangle"};
        static const char *const sw[] = {"", "kenney/switch_button_a", "kenney/switch_button_b", "kenney/switch_button_x",
                                         "kenney/switch_button_y"};
        static const char *const st[] = {"", "kenney/steam_button_color_a", "kenney/steam_button_color_b",
                                         "kenney/steam_button_color_x", "kenney/steam_button_color_y"};
        if (label <= 0 || label > 8)
            break;
        art1(g, set == GLYPHS_SWITCH && label <= 4 ? sw[label] : set == GLYPHS_STEAM && label <= 4 ? st[label] : xbox[label], 0xFFFFFF);
        break;
    }
    case G_LSHOULDER: case G_RSHOULDER: case G_LTRIGGER: case G_RTRIGGER: {
        static const char *const t[4][4] = {
            {"kenney/xbox_lb", "kenney/xbox_rb", "kenney/xbox_lt", "kenney/xbox_rt"},
            {"kenney/playstation_trigger_l1", "kenney/playstation_trigger_r1", "kenney/playstation_trigger_l2", "kenney/playstation_trigger_r2"},
            {"kenney/switch_button_l", "kenney/switch_button_r", "kenney/switch_button_zl", "kenney/switch_button_zr"},
            {"kenney/steam_lb", "kenney/steam_rb", "kenney/steam_lt", "kenney/steam_rt"}};
        art1(g, t[ti][place - G_LSHOULDER], 0xFFFFFF);
        break;
    }
    case G_START:
        art1(g, set == GLYPHS_PLAYSTATION ? "kenney/playstation5_button_options" : set == GLYPHS_SWITCH ? "kenney/switch_button_plus"
                : set == GLYPHS_STEAM ? "kenney/steam_button_start_icon" : "kenney/xbox_button_menu", 0xFFFFFF);
        break;
    case G_BACK:
        art1(g, set == GLYPHS_PLAYSTATION ? "kenney/playstation5_button_create" : set == GLYPHS_SWITCH ? "kenney/switch_button_minus"
                : set == GLYPHS_STEAM ? "kenney/steam_button_back_icon" : "kenney/xbox_button_view", 0xFFFFFF);
        break;
    case G_LTHUMB: case G_RTHUMB: {
        static const char *const t[4][2] = {{"kenney/xbox_ls", "kenney/xbox_rs"}, {"kenney/playstation_button_l3", "kenney/playstation_button_r3"},
                                            {"kenney/switch_stick_l_press", "kenney/switch_stick_r_press"},
                                            {"kenney/steam_stick_l_press", "kenney/steam_pad_center"}};
        art1(g, t[ti][place - G_LTHUMB], 0xFFFFFF);
        break;
    }
    case G_DPAD:   /* (no side: the whole D-pad) */
        snprintf(name, sizeof name, "kenney/%s_dpad%s%s", k, dir ? "_" : "", dir_word(dir));
        art1(g, name, 0xFFFFFF);
        break;
    case G_LSTICK: case G_RSTICK:   /* (no side: the stick) */
        if (set == GLYPHS_STEAM) {
            const int pad = place == G_RSTICK, axis = dir == 'h' || dir == 'v';
            snprintf(name, sizeof name, "kenney/steam_%s%s%s", pad ? "pad" : "stick", dir && !(pad && axis) ? "_" : "",
                     pad && axis ? "" : dir_word(dir));
            art1(g, name, 0xFFFFFF);
            break;
        }
        snprintf(name, sizeof name, "kenney/%s_stick_%c%s%s", k, place == G_LSTICK ? 'l' : 'r', dir ? "_" : "", dir_word(dir));
        art1(g, name, 0xFFFFFF);
        break;
    default: break;
    }
}
/* an SDL GameCube pad's place as the GameCube's own button (its labels A X B Y; Z its right shoulder) */
static char gc_of_place(int place, int label)
{
    switch (place) {
    case G_FACE: return label == SDL_GAMEPAD_BUTTON_LABEL_A ? 'A' : label == SDL_GAMEPAD_BUTTON_LABEL_B ? 'B'
                        : label == SDL_GAMEPAD_BUTTON_LABEL_X ? 'X' : label == SDL_GAMEPAD_BUTTON_LABEL_Y ? 'Y' : 0;
    case G_LSHOULDER: case G_RSHOULDER: return 'Z';
    case G_LTRIGGER: return 'L';
    case G_RTRIGGER: return 'R';
    case G_START: return 'S';
    case G_DPAD: return 'D';
    case G_LSTICK: return 'M';
    case G_RSTICK: return 'C';
    default: return 0;
    }
}
/* DInput's key names (app_input_map.c) as Kenney's keys */
static const char *key_art(const char *n)
{
    static char name[48];
    if (strlen(n) == 1 && ((n[0] >= 'A' && n[0] <= 'Z') || (n[0] >= '0' && n[0] <= '9'))) {
        snprintf(name, sizeof name, "kenney/keyboard_%c", n[0] >= 'A' && n[0] <= 'Z' ? n[0] - 'A' + 'a' : n[0]);
        return name;
    }
    if (n[0] == 'F' && n[1] >= '1' && n[1] <= '9' && atoi(n + 1) >= 1 && atoi(n + 1) <= 12 && strlen(n) <= 3) {
        snprintf(name, sizeof name, "kenney/keyboard_f%d", atoi(n + 1));
        return name;
    }
    static const char *const t[][2] = {
        {"RETURN", "enter"}, {"SPACE", "space"}, {"ESCAPE", "escape"}, {"BACK", "backspace"}, {"TAB", "tab"},
        {"LSHIFT", "shift"}, {"RSHIFT", "shift"}, {"Shift", "shift"}, {"LCONTROL", "ctrl"}, {"RCONTROL", "ctrl"},
        {"Ctrl", "ctrl"}, {"LMENU", "alt"}, {"RMENU", "alt"}, {"Alt", "alt"}, {"UP", "arrow_up"}, {"DOWN", "arrow_down"},
        {"LEFT", "arrow_left"}, {"RIGHT", "arrow_right"}, {"MINUS", "minus"}, {"EQUALS", "equals"}, {"COMMA", "comma"},
        {"PERIOD", "period"}, {"SLASH", "slash_forward"}, {"BACKSLASH", "slash_back"}, {"SEMICOLON", "semicolon"},
        {"APOSTROPHE", "apostrophe"}, {"LBRACKET", "bracket_open"}, {"RBRACKET", "bracket_close"}, {"GRAVE", "tilde"},
        {"HOME", "home"}, {"END", "end"}, {"INSERT", "insert"}, {"DELETE", "delete"}, {"PRIOR", "page_up"},
        {"NEXT", "page_down"}, {"CAPITAL", "capslock"}, {"NUMPADENTER", "numpad_enter"}, {"ADD", "numpad_plus"},
        {"MULTIPLY", "asterisk"}, {"LWIN", "win"}, {"RWIN", "win"}, {"Click 0", "mouse_left"}, {"Click 1", "mouse_right"},
        {"Click 2", "mouse_scroll"}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (!strcmp(n, t[i][0])) {
            snprintf(name, sizeof name, "kenney/keyboard_%s", t[i][1]);
            if (!strncmp(t[i][1], "mouse", 5))
                snprintf(name, sizeof name, "kenney/%s", t[i][1]);
            return name;
        }
    return NULL;
}
/* the GameCube control an action is, as the Controller page names it, and the letter of it */
static const char *control_of(unsigned action, char *gc, char *dir)
{
    *dir = 0;
    switch (action) {
    case MENU_BTN_OK: *gc = 'A'; return "Buttons/A";
    case MENU_BTN_ENTER: *gc = 'A'; return "Buttons/A";   /* (typing: the keyboard's Enter, a pad's A) */
    case MENU_BTN_SOCIAL: *gc = 'Z'; return "Buttons/Z";
    case MENU_BTN_BACK: *gc = 'B'; return "Buttons/B";
    case MENU_BTN_X: *gc = 'X'; return "Buttons/X";
    case MENU_BTN_Y: *gc = 'Y'; return "Buttons/Y";
    case MENU_BTN_Z: *gc = 'Z'; return "Buttons/Z";
    case MENU_BTN_START: *gc = 'S'; return "Buttons/Start";
    case MENU_BTN_L: *gc = 'L'; return "Triggers/L";
    case MENU_BTN_R: *gc = 'R'; return "Triggers/R";
    case MENU_BTN_UP: *gc = 'D', *dir = 'u'; return "D-Pad/Up";
    case MENU_BTN_DOWN: *gc = 'D', *dir = 'd'; return "D-Pad/Down";
    case MENU_BTN_LEFT: *gc = 'D', *dir = 'l'; return "D-Pad/Left";
    case MENU_BTN_RIGHT: *gc = 'D', *dir = 'r'; return "D-Pad/Right";
    case MENU_BTN_LEFT | MENU_BTN_RIGHT: *gc = 'D', *dir = 'h'; return "D-Pad/Left";
    case MENU_BTN_UP | MENU_BTN_DOWN: *gc = 'D', *dir = 'v'; return "D-Pad/Up";
    case MENU_BTN_CLEFT: *gc = 'C', *dir = 'l'; return "C-Stick/Left";
    case MENU_BTN_CRIGHT: *gc = 'C', *dir = 'r'; return "C-Stick/Right";
    case MENU_BTN_CLEFT | MENU_BTN_CRIGHT: *gc = 'C', *dir = 'h'; return "C-Stick/Left";
    case MENU_GLYPH_STICK: *gc = 'M', *dir = 'h'; return "Main Stick/Left";
    case MENU_GLYPH_RACE_CLEFT: *gc = 'C', *dir = 'l'; return "C-Stick/Left";
    case MENU_GLYPH_RACE_CUP: *gc = 'C', *dir = 'u'; return "C-Stick/Up";
    case MENU_GLYPH_RACE_CDOWN: *gc = 'C', *dir = 'd'; return "C-Stick/Down";
    case MENU_GLYPH_RACE_A: *gc = 'A'; return "Buttons/A";
    case MENU_GLYPH_RACE_L: *gc = 'L'; return "Triggers/L";
    case MENU_GLYPH_RACE_R: *gc = 'R'; return "Triggers/R";
    default: *gc = 0; return NULL;
    }
}
static void keyboard_glyph(unsigned action, int port, menu_glyph_look *g)
{
    /* the window's own menu keys (app_window.c key_bit) */
    const char *k = NULL;
    switch (action) {
    case MENU_BTN_OK: k = "kenney/keyboard_space"; break;   /* (Enter is the chat's, never a confirm: menu.h menu_keys_off) */
    case MENU_BTN_ENTER: k = "kenney/keyboard_enter"; break;
    case MENU_BTN_SOCIAL: k = "kenney/keyboard_tab"; break;
    case MENU_GLYPH_CLICK: k = "kenney/mouse_left"; break;   /* (menu.h menu_hint_glyph: a click where keys no longer act) */
    case MENU_BTN_BACK: k = "kenney/keyboard_escape"; break;
    case MENU_BTN_L: k = "kenney/keyboard_q"; break;
    case MENU_BTN_R: k = "kenney/keyboard_e"; break;
    case MENU_BTN_X: k = "kenney/keyboard_x"; break;
    case MENU_BTN_Y: k = "kenney/keyboard_y"; break;
    case MENU_BTN_Z: k = "kenney/keyboard_z"; break;
    case MENU_BTN_UP: k = "kenney/keyboard_arrow_up"; break;
    case MENU_BTN_DOWN: k = "kenney/keyboard_arrow_down"; break;
    case MENU_BTN_LEFT: k = "kenney/keyboard_arrow_left"; break;
    case MENU_BTN_RIGHT: k = "kenney/keyboard_arrow_right"; break;
    case MENU_BTN_LEFT | MENU_BTN_RIGHT: case MENU_GLYPH_STICK: k = "kenney/keyboard_arrows_horizontal"; break;
    case MENU_BTN_UP | MENU_BTN_DOWN: k = "kenney/keyboard_arrows_vertical"; break;
    case MENU_BTN_CLEFT: k = "kenney/keyboard_bracket_open"; break;
    case MENU_BTN_CRIGHT: k = "kenney/keyboard_bracket_close"; break;
    case MENU_BTN_START: case MENU_GLYPH_RACE_CLEFT: case MENU_GLYPH_RACE_CUP: case MENU_GLYPH_RACE_CDOWN:
    case MENU_GLYPH_RACE_A: case MENU_GLYPH_RACE_L: case MENU_GLYPH_RACE_R: {   /* no window key of its own: the keyboard port's mapped Start
                                                         * (Enter when none), or its C-stick's left (the drive's rewind) */
        const char *control = action == MENU_BTN_START ? "Buttons/Start" : action == MENU_GLYPH_RACE_A ? "Buttons/A"
                              : action == MENU_GLYPH_RACE_L ? "Triggers/L" : action == MENU_GLYPH_RACE_R ? "Triggers/R"
                              : action == MENU_GLYPH_RACE_CUP ? "C-Stick/Up" : action == MENU_GLYPH_RACE_CDOWN ? "C-Stick/Down"
                              : "C-Stick/Left";
        char t[64];
        for (int p = 0; p < 4 && !k; p++) {
            const app_input_device *d = port_device(p);
            if (d && d->keyboard && app_input_control_text(p, control, t, sizeof t)[0])
                k = key_art(t);
        }
        if (!k && action == MENU_BTN_START)
            k = "kenney/keyboard_enter";
        /* (START on Enter: the menus never read it there (app_input_menu_sources): the hint's click; over a race where
         * the chat may open Esc does Start's job (app_window.c); a racing port's (a Solo race's pause) Enter as mapped) */
        if (action == MENU_BTN_START && k && !strcmp(k, "kenney/keyboard_enter")) {
            extern int app_window_chat_ready;   /* app_window.c */
            int racing = 0;
            for (int p = 0; p < 4; p++)
                racing |= app_input_port_keyboard(p) && app_pad_racing(p);
            k = app_window_chat_ready == 1 ? "kenney/keyboard_escape" : racing ? k : "kenney/mouse_left";
        }
        if (!k) {   /* (no keyboard pad maps it: its name in a key) */
            snprintf(g->text, sizeof g->text, "%s", action == MENU_GLYPH_RACE_A ? "A" : action == MENU_GLYPH_RACE_L ? "L"
                                                    : action == MENU_GLYPH_RACE_R ? "R" : "C");
            return;
        }
        break;
    }
    default: break;
    }
    (void)port;
    if (action == (MENU_BTN_CLEFT | MENU_BTN_CRIGHT))
        snprintf(g->text, sizeof g->text, "[ ]");   /* (two keys: their names in one key) */
    else if (k)
        art1(g, k, 0xFFFFFF);
}
static void app_glyph(unsigned action, menu_glyph_look *g)
{
    int p = s_touch.port;
    if (p < 0)
        for (int q = 0; q < 4 && p < 0; q++)
            if (s_ports[q].pad.connected)
                p = q;
    const int set = s_touch.set;
    if (action == MENU_GLYPH_CLICK) {   /* (no control of a pad's: the mouse's click, menu.h menu_hint_glyph) */
        keyboard_glyph(action, p, g);
        return;
    }
    char gc, dir;
    const char *control = control_of(action, &gc, &dir);
    if (!control)
        return;
    if (set == GLYPHS_KEYBOARD) {
        keyboard_glyph(action, p, g);
        return;
    }
    const app_input_device *td = s_touch.dev[0] ? app_input_device_find(s_touch.dev) : NULL;
    const app_input_device *d = td ? td : p >= 0 ? port_device(p) : NULL;
    if (set == GLYPHS_GAMECUBE && (!d || !d->pad)) {   /* the adapter: no mapping of ours, the buttons 1:1 */
        gc_art(g, gc, dir);
        return;
    }
    /* a gamepad: the input its Default layout gives the control (the menus' standard buttons on any layout:
     * app_input_menu_sources); a device of no layout: its mapping's */
    char t[96];
    if (d && d->pad && (td || s_ports[p].kind == APP_PORT_CONTROLLER)) {
        char v[256];
        ini_text(layout_for(d->id), control, v, sizeof v);
        size_t n = 0;
        for (const char *q = v; *q && n + 1 < sizeof t; q++)   /* (its name without the quotes, as the mapping's text) */
            if (*q != '`')
                t[n++] = *q;
        t[n] = 0;
    } else
        app_input_control_text(p, control, t, sizeof t);
    {   /* an expression ("`Trigger R` > 0.97", "`Button A` | `Button B`"): its first input's glyph */
        const char *q0 = strchr(t, '`'), *q1 = q0 ? strchr(q0 + 1, '`') : NULL;
        if (q1 && (q0 != t || q1[1]))
            memmove(t, q0 + 1, (size_t)(q1 - q0 - 1)), t[q1 - q0 - 1] = 0;
    }
    int button = 0;
    char d2 = 0;
    const int place = sdl_place(t, &button, &d2);
    if (place == G_NONE || !d || !d->pad) {
        snprintf(g->text, sizeof g->text, "%s", t[0] ? t : "?");
        return;
    }
    if (dir == 'h' || dir == 'v')
        d2 = dir;   /* (both sides: the same pad's D-pad or stick, across or up and down) */
    const int label = place == G_FACE && app_input_sdl_fns.GetGamepadButtonLabel
                          ? (int)app_input_sdl_fns.GetGamepadButtonLabel(d->pad, (SDL_GamepadButton)button) : 0;
    if (set == GLYPHS_GAMECUBE) {
        const char b = gc_of_place(place, label);
        if (b)
            gc_art(g, b, d2);
        else
            snprintf(g->text, sizeof g->text, "%s", t);
        return;
    }
    pad_art(g, set, place, label, d2);
}
/* menu_glyph.h's look, once a frame for each action asked (the frame's answers kept) */
static void glyph_look(unsigned action, menu_glyph_look *out)
{
    static struct { unsigned action, gen; uint64_t frame; menu_glyph_look g; } kept[24];
    static int next;
    const uint64_t f = frame_now();
    const unsigned gen = glyph_generation();
    for (int i = 0; i < 24; i++)
        if (kept[i].action == action && kept[i].frame == f && kept[i].gen == gen) {
            *out = kept[i].g;
            return;
        }
    memset(out, 0, sizeof *out);
    app_glyph(action, out);
    /* names built in a shared buffer: kept as the table's own strings */
    for (int i = 0; i < out->n; i++) {
        const menu_art *a = menu_art_find(out->art[i]);
        out->art[i] = a ? a->name : NULL;
        if (!a) {
            app_say("input: no glyph picture named %s", out->art[i] ? out->art[i] : "?");
            out->n = 0;
        }
    }
    kept[next].action = action, kept[next].frame = f, kept[next].gen = gen, kept[next].g = *out;
    next = (next + 1) % 24;
}
void app_input_glyphs_on(void)
{
    menu_glyph_look_of = glyph_look;
    menu_glyph_generation = glyph_generation;
}

/* ---- the pointer (app_input.h) ---- */
int app_window_mouse(float *x, float *y, int *held, int *pressed, int *released, float *wheel);   /* app_window.c */
void app_window_pointer_wanted(int kind);
void app_window_pointer_kind(int kind);
void app_window_pointer_analog(int on);
extern int app_window_width, app_window_height;
float app_picture_shape(void);       /* app_main.c: 16/9 Wide Screen, 4/3 Normal */
uint32_t menu_gx_efb_width(void);    /* menu_gx.c */
uint32_t menu_gx_efb_height(void);

static struct {
    int source, analog_on;
    float ax, ay;            /* the analog cursor, EFB pixels */
    float last_mx, last_my;  /* the mouse's last place, to tell when it moves */
    int seen_mouse;
} s_pointer;

void app_input_pointer_wanted(int kind) { app_window_pointer_wanted(kind); }
void app_input_pointer_kind(int kind) { app_window_pointer_kind(kind); }

static void pointer_read(app_pointer *out);
/* once a frame: a second call in the same frame gives the same (the window's clicks are taken once) */
void app_input_pointer(app_pointer *out)
{
    static app_pointer said;
    static uint64_t said_at = ~0ull;
    app_input_poll();
    if (said_at != frame_now()) {
        said_at = frame_now();
        pointer_read(&said);
    }
    *out = said;
}

static void pointer_read(app_pointer *out)
{
    memset(out, 0, sizeof *out);
    const float ew = (float)menu_gx_efb_width(), eh = (float)menu_gx_efb_height();
    float mx = 0, my = 0, wheel = 0;
    int held = 0, pressed = 0, released = 0;
    const int in = app_window_mouse(&mx, &my, &held, &pressed, &released, &wheel);
    out->held = held, out->pressed = pressed, out->released = released, out->wheel = wheel;
    if (ew <= 0 || eh <= 0)
        return;
    /* the picture's rectangle in the window: the game's shape, centred, bars at the sides or above and below */
    const float W = (float)app_window_width, H = (float)app_window_height, shape = app_picture_shape();
    float pw = W > 0 ? W : ew, ph = H > 0 ? H : eh, x0 = 0, y0 = 0;   /* (no window: the EFB itself) */
    if (W > 0 && H > 0) {
        if (W / H > shape)
            pw = H * shape, x0 = (W - pw) * 0.5f;
        else
            ph = W / shape, y0 = (H - ph) * 0.5f;
    }
    const float ex = (mx - x0) / pw * ew, ey = (my - y0) / ph * eh;
    const int moved = in && (!s_pointer.seen_mouse || mx != s_pointer.last_mx || my != s_pointer.last_my);
    if (in)
        s_pointer.seen_mouse = 1, s_pointer.last_mx = mx, s_pointer.last_my = my;
    /* the analog cursor: a connected pad's C-stick past a quarter, full tilt the picture's width in a second */
    float cx = 0, cy = 0;
    for (int p = 0; p < 4; p++) {
        const app_gcpad *pad = &s_ports[p].pad;
        if (!pad->connected)
            continue;
        const float x = ((float)pad->substick_x - 128.0f) / 127.0f, y = ((float)pad->substick_y - 128.0f) / 127.0f;
        if (x * x + y * y > cx * cx + cy * cy)
            cx = x, cy = y;
    }
    int app_pad_owner_cursor(void);       /* app_padowner.c: the C-stick's owner moves the pointer */
    if (menu_cstick_buttons() || !app_pad_owner_cursor())   /* the Garage's station flick; the C-stick another owner's (the */
        cx = cy = 0;                                        /* rewind, the spectator's variant): no analog cursor */
    const float tilt = sqrtf(cx * cx + cy * cy);
    if (tilt > 0.25f) {
        if (!s_pointer.analog_on) {   /* it starts where the pointer is */
            s_pointer.analog_on = 1;
            s_pointer.ax = in ? ex : ew * 0.5f, s_pointer.ay = in ? ey : eh * 0.5f;
        }
        const float speed = (tilt - 0.25f) / 0.75f * ew / 60.0f / tilt;
        s_pointer.ax += cx * speed, s_pointer.ay -= cy * speed;   /* the GameCube's y: up is + */
        s_pointer.ax = s_pointer.ax < 0 ? 0 : s_pointer.ax > ew - 1 ? ew - 1 : s_pointer.ax;
        s_pointer.ay = s_pointer.ay < 0 ? 0 : s_pointer.ay > eh - 1 ? eh - 1 : s_pointer.ay;
        s_pointer.source = 1;
    }
    if (moved || pressed)
        s_pointer.source = 0, s_pointer.analog_on = 0;
    out->source = s_pointer.source;
    app_window_pointer_analog(s_pointer.source == 1);   /* (the system pointer hidden for this frame's read) */
    if (s_pointer.source == 1) {
        out->valid = 1, out->x = s_pointer.ax, out->y = s_pointer.ay;
        return;
    }
    out->x = ex, out->y = ey;
    out->valid = in && ex >= 0 && ey >= 0 && ex < ew && ey < eh;
}

/* ---- the Controller page (app_input.h): the four ports as the launcher's Controller page sets them ----
 * Ported from Launcher.Core (release-065): Files/IniFiles.cs (IniText, IniFiles.Read/Write, IniLines.Get/Set),
 * Files/ControllerFiles.cs (PortOf, Write, WriteFirstStart, WithKind, WithPort, the dead zones' Percent/PercentText),
 * ControllerSettings.cs (PortSettings, PadControls, ControllerDevice, StandardLayouts) and the page's own rules
 * (Launcher.App ViewModels/ControllerViewModel*.cs: OnKindIndexChanged, OnSelectedDeviceChanged, ResetLayout,
 * DeadZonesChanged, Captured, ShowDevices' CanRumble, ShowAdapter; ControllerStart.cs ControllerWords). */

/* ---- the files' lines (IniFiles, IniLines) ---- */
typedef struct {
    char **l;
    int n, cap;
    int mark;          /* the file starts with UTF-8's byte order mark (kept) */
    int exists;
    const char *end;   /* its line ends ("\r\n" or "\n"); a new file: the system's (Environment.NewLine) */
} ini_lines;

static int ini_ws(int c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f' || c == 0x85 || c == 0xA0; }

/* s[0..n) trimmed (.NET's Trim) into out */
static void ini_trim(const char *s, size_t n, char *out, size_t size)
{
    while (n && ini_ws((unsigned char)*s))
        s++, n--;
    while (n && ini_ws((unsigned char)s[n - 1]))
        n--;
    snprintf(out, size, "%.*s", (int)n, s);
}

static void ini_free(ini_lines *t)
{
    for (int i = 0; i < t->n; i++)
        free(t->l[i]);
    free(t->l);
    t->l = NULL, t->n = t->cap = 0;
}

static int ini_insert(ini_lines *t, int at, const char *s, size_t len)
{
    if (t->n == t->cap) {
        const int cap = t->cap ? t->cap * 2 : 64;
        char **grown = realloc(t->l, (size_t)cap * sizeof *grown);
        if (!grown)
            return -1;
        t->l = grown, t->cap = cap;
    }
    char *line = malloc(len + 1);
    if (!line)
        return -1;
    memcpy(line, s, len), line[len] = 0;
    memmove(t->l + at + 1, t->l + at, (size_t)(t->n - at) * sizeof *t->l);
    t->l[at] = line, t->n++;
    return 0;
}

static void ini_remove(ini_lines *t, int at)
{
    free(t->l[at]);
    memmove(t->l + at, t->l + at + 1, (size_t)(t->n - at - 1) * sizeof *t->l);
    t->n--;
}

#define INI_MOST (1 << 20)   /* ControllerFiles.MaxBytes: a longer file is not read, and not written over */
/* IniFiles.Read: 0 (a file not there reads as none), -1 it cannot be read or is too long */
static int ini_read(const char *path, ini_lines *t)
{
    memset(t, 0, sizeof *t);
#ifdef _WIN32
    t->end = "\r\n";
#else
    t->end = "\n";
#endif
    FILE *f = fopen(path, "rb");
    if (!f)
        return errno == ENOENT ? 0 : -1;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = n >= 0 && n <= INI_MOST ? malloc((size_t)n + 1) : NULL;
    const int ok = text && fread(text, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    if (!ok) {
        free(text);
        return -1;
    }
    text[n] = 0;
    t->exists = 1;
    size_t from = 0;
    if (n >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        t->mark = 1, from = 3;
    if (strstr(text + from, "\r\n"))
        t->end = "\r\n";
    else if (strchr(text + from, '\n'))
        t->end = "\n";
    for (size_t i = from; i <= (size_t)n;) {   /* Split('\n'), each line's '\r's at its end taken off */
        size_t j = i;
        while (j < (size_t)n && text[j] != '\n')
            j++;
        size_t len = j - i;
        while (len && text[i + len - 1] == '\r')
            len--;
        if (!(j == (size_t)n && len == 0) && ini_insert(t, t->n, text + i, len) != 0) {   /* (the last line's own end) */
            free(text);
            ini_free(t);
            return -1;
        }
        i = j + 1;
    }
    free(text);
    return 0;
}

/* the text as written: the mark, each line and its end */
static char *ini_join(const ini_lines *t, size_t *len)
{
    size_t n = t->mark ? 3 : 0;
    for (int i = 0; i < t->n; i++)
        n += strlen(t->l[i]) + strlen(t->end);
    char *out = malloc(n + 1), *p = out;
    if (!out)
        return NULL;
    if (t->mark)
        memcpy(p, "\xEF\xBB\xBF", 3), p += 3;
    for (int i = 0; i < t->n; i++)
        p += sprintf(p, "%s%s", t->l[i], t->end);
    *p = 0;
    *len = n;
    return out;
}

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0777)
#endif

/* IniFiles.Write: beside the file, then moved over it (one cut short leaves the file as it was, nothing beside it) */
static int ini_write(const char *path, const char *bytes, size_t len)
{
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.native-tmp", path);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(bytes, 1, len, f) == len;
    if (f && fclose(f) != 0)
        ok = 0;
#ifdef _WIN32
    ok = ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
#else
    ok = ok && rename(tmp, path) == 0;
#endif
    if (!ok)
        remove(tmp);
    return ok ? 0 : -1;
}

/* a "[Section]" line: 1 of that section, 0 another's, -1 no header (IniLines.Names: the trimmed line, case-blind) */
static int ini_header(const char *line, const char *section)
{
    char t[256];
    ini_trim(line, strlen(line), t, sizeof t);
    if (t[0] != '[')
        return -1;
    const size_t n = strlen(section);
    return strlen(t) == n + 2 && t[n + 1] == ']' && !strncasecmp(t + 1, section, n);
}

/* the line is the key's ("key = value": the part before the first '=' trimmed, case-blind): its value's start */
static const char *ini_key_of(const char *line, const char *key)
{
    const char *eq = strchr(line, '=');
    if (!eq)
        return NULL;
    char k[128];
    ini_trim(line, (size_t)(eq - line), k, sizeof k);
    return strcasecmp(k, key) ? NULL : eq + 1;
}

/* every line of a key, in every section of the name, in the file's order */
static int ini_all(const ini_lines *t, const char *section, const char *key, int *at, int most)
{
    int n = 0, inside = 0;
    for (int i = 0; i < t->n; i++) {
        const int h = ini_header(t->l[i], section);
        if (h >= 0)
            inside = h;
        else if (inside && ini_key_of(t->l[i], key) && n < most)
            at[n++] = i;
    }
    return n;
}

/* IniLines.Get: the last line's value, trimmed; 0 when the section or the key is not there */
static int ini_get(const ini_lines *t, const char *section, const char *key, char *out, size_t size)
{
    int at[64];
    const int n = ini_all(t, section, key, at, 64);
    out[0] = 0;
    if (!n)
        return 0;
    const char *v = ini_key_of(t->l[at[n - 1]], key);
    ini_trim(v, strlen(v), out, size);
    return 1;
}

/* IniLines.Set: one line of the key left (the last, the one read), set; a line that says the value already left as it
 * stands; NULL takes every line of the key out; a key not there added after its section's last line that says
 * something (a new section at the file's end when there is none). Every other line kept, in its place. */
static void ini_set(ini_lines *t, const char *section, const char *key, const char *value)
{
    int at[64];
    int n = ini_all(t, section, key, at, 64);
    const int had = n;
    char line[1200];
    if (value && n > 0) {
        const int last = at[--n];
        char was[1024];
        const char *v = ini_key_of(t->l[last], key);
        ini_trim(v, strlen(v), was, sizeof was);
        if (strcmp(was, value)) {
            const int len = snprintf(line, sizeof line, "%s = %s", key, value);
            char *grown = malloc((size_t)len + 1);
            if (grown)
                memcpy(grown, line, (size_t)len + 1), free(t->l[last]), t->l[last] = grown;
        }
    }
    for (int i = n - 1; i >= 0; i--)
        ini_remove(t, at[i]);
    if (!value || had)
        return;
    int start = -1, end = -1;
    for (int i = 0; i < t->n; i++) {
        const int h = ini_header(t->l[i], section);
        if (h < 0)
            continue;
        if (start >= 0 && end < 0)
            end = i;
        if (h == 1)
            start = i + 1, end = -1;
    }
    const int len = snprintf(line, sizeof line, "%s = %s", key, value);
    if (start < 0) {
        char head[160];
        const int hl = snprintf(head, sizeof head, "[%s]", section);
        ini_insert(t, t->n, head, (size_t)hl);
        ini_insert(t, t->n, line, (size_t)len);
        return;
    }
    if (end < 0)
        end = t->n;
    for (char b[8]; end > start; end--) {   /* blank lines before the next section stay where they are */
        ini_trim(t->l[end - 1], strlen(t->l[end - 1]), b, sizeof b);
        if (b[0])
            break;
    }
    ini_insert(t, end, line, (size_t)len);
}

/* ---- a port as the page has it (PortSettings) ---- */
/* PadControls.LayoutKeys: the page's controls (PadControls.All, in its order), their second keys, the motor, the
 * modifiers and the calibrations: every key a standard layout owns. A key not here is never touched. */
#define PAGE_KEYS 28
#define PAGE_CONTROLS 20
static const char *const s_page_keys[PAGE_KEYS] = {
    "Buttons/A", "Buttons/B", "Buttons/X", "Buttons/Y", "Buttons/Z", "Buttons/Start", "Triggers/L", "Triggers/R",
    "Main Stick/Up", "Main Stick/Down", "Main Stick/Left", "Main Stick/Right",
    "C-Stick/Up", "C-Stick/Down", "C-Stick/Left", "C-Stick/Right",
    "D-Pad/Up", "D-Pad/Down", "D-Pad/Left", "D-Pad/Right",
    "Triggers/L-Analog", "Triggers/R-Analog", "Rumble/Motor",
    "Main Stick/Modifier", "C-Stick/Modifier", "Main Stick/Calibration", "C-Stick/Calibration",
    "Piconet/Accelerator",   /* (Piconet's own: the analog accelerator, app_input_ctl.inc's Alternative layout) */
};
#define PAGE_RUMBLE 22   /* (a port's own: on or off, kept by a layout's change and Reset, never part of a layout's match) */
static const char *const s_dead_zone_keys[2] = {"Main Stick/Dead Zone", "C-Stick/Dead Zone"};
/* the Advanced page's own keys (a port's, kept by a layout's change and Reset; "" not set: the default) */
enum { TUNE_OUTER, TUNE_CURVE, TUNE_THRESHOLD, TUNE_ACCEL_CURVE, TUNE_RANGE, TUNES };
static const char *const s_tune_keys[TUNES] = {"Piconet/Stick Outer", "Piconet/Stick Curve", "Triggers/Threshold",
                                               "Piconet/Accelerator Curve", "Rumble/Motor/Range"};

typedef struct {
    int number;                    /* SIDeviceN (PortSettings.Number; RawKind kept for a kind the page does not offer) */
    char device[160];              /* "" none named */
    char map[PAGE_KEYS][256];      /* "" not mapped */
    double dead_zone[2];           /* percent, the stick's and the C-Stick's */
    char tune[TUNES][32];          /* the Advanced page's keys, "" not set */
    int chan;                      /* the adapter's port (0..3) when number is the adapter's */
    int adapter_rumble;            /* AdapterRumbleN (Dolphin.ini): the adapter's port rumbles (on when left out) */
} page_port;

static int page_key(const char *key)
{
    for (int i = 0; key && i < PAGE_KEYS; i++)
        if (!strcmp(s_page_keys[i], key))
            return i;
    return -1;
}

/* a layout's lines ("KEY = VALUE\n", app_input_map.c's) as the port's mapping */
static void page_layout(page_port *ps, const char *layout)
{
    memset(ps->map, 0, sizeof ps->map);
    for (const char *line = layout; line && *line;) {
        const char *eol = strchr(line, '\n'), *end = eol ? eol : line + strlen(line), *eq = strstr(line, " = ");
        if (eq && eq < end) {
            char key[64];
            snprintf(key, sizeof key, "%.*s", (int)(eq - line), line);
            const int k = page_key(key);
            if (k >= 0)
                snprintf(ps->map[k], sizeof ps->map[k], "%.*s", (int)(end - eq - 3), eq + 3);
        }
        line = eol ? eol + 1 : NULL;
    }
}

/* ControllerDevice as the helper says one (app_input_helper.c devices_line) */
typedef struct {
    const app_input_device *d;
    char backend[32];
    const char *name;
    int gamepad, keyboard, rumble, on_adapter, offered;
} page_dev;

static void page_dev_of(const app_input_device *d, page_dev *o)
{
    memset(o, 0, sizeof *o);
    o->d = d;
    const char *s1 = strchr(d->id, '/'), *s2 = s1 ? strchr(s1 + 1, '/') : NULL;
    snprintf(o->backend, sizeof o->backend, "%.*s", s1 ? (int)(s1 - d->id) : 0, d->id);
    o->name = s2 ? s2 + 1 : d->id;
    o->keyboard = !strcasecmp(o->name, "Keyboard Mouse");
    o->gamepad = d->pad && app_input_sdl_on && app_input_sdl_fns.GamepadHasButton(d->pad, SDL_GAMEPAD_BUTTON_SOUTH);
    o->rumble = app_input_device_rumble(d);
    o->on_adapter = !strcmp(o->backend, "SDL") && !strcasecmp(o->name, "Nintendo GameCube Controller");
    o->offered = (!strcmp(o->backend, "SDL") || !strcmp(o->backend, "DInput")) && !o->on_adapter;
}

/* ControllerDevice.Label */
static void page_dev_label(const page_dev *o, char *out, size_t size)
{
    if (o->keyboard)
        snprintf(out, size, "Keyboard");
    else if (o->gamepad)
        snprintf(out, size, "%s", o->name);
    else
        snprintf(out, size, "%s (%s)", o->name, !strcmp(o->backend, "DInput") ? "DirectInput" : o->backend);
}

/* StandardLayouts.For: the keyboard's, a gamepad's (the launcher's copy of the runner's SDL Gamepad profile), or none */
static const char *page_standard(const page_dev *o)
{
    return o->keyboard ? app_input_layout_keyboard : o->gamepad ? layout_for(o->d->id) : NULL;
}

/* StandardLayouts.Applied: the port a controller on the device with its standard layout; a device with none keeps the
 * port's mapping */
static void page_applied(page_port *ps, const page_dev *o)
{
    ps->number = APP_PORT_CONTROLLER;
    snprintf(ps->device, sizeof ps->device, "%s", o->d->id);
    if (page_standard(o))
        page_layout(ps, page_standard(o));
}

/* ControllerWords.DeviceName: the last part of BACKEND/INDEX/NAME ("the keyboard" for the keyboard) */
static void page_device_name(const char *id, char *out, size_t size)
{
    const char *s1 = strchr(id, '/'), *s2 = s1 ? strchr(s1 + 1, '/') : NULL;
    const char *name = s2 ? s2 + 1 : id;
    snprintf(out, size, "%s", !strcasecmp(name, "Keyboard Mouse") ? "the keyboard" : name);
}

/* the device of the port's id that is plugged in, or 0 */
static int page_plugged(const char *id, page_dev *o)
{
    const app_input_device *d = id[0] ? app_input_device_find(id) : NULL;
    if (d)
        page_dev_of(d, o);
    return d != NULL;
}

/* ControllerFiles' Percent: 0 to 50 as the emulator takes it, anything else none */
static double page_percent(const char *text)
{
    char *end;
    if (!text[0] || strpbrk(text, "xXpP"))
        return 0;
    const double v = strtod(text, &end);
    while (*end && ini_ws((unsigned char)*end))
        end++;
    return !*end && v >= 0 && v <= 50 ? v : 0;
}

/* ControllerFiles.PortOf: a port the main settings do not name has the emulator's own kind (a controller in port 1,
 * nothing in the others) */
static void page_port_of(const ini_lines *main, const ini_lines *pad, int p, page_port *out)
{
    memset(out, 0, sizeof *out);
    char key[32], v[1024], section[16];
    snprintf(key, sizeof key, "SIDevice%d", p);
    out->number = p == 0 ? APP_PORT_CONTROLLER : APP_PORT_NONE;
    if (ini_get(main, "Core", key, v, sizeof v) && v[0] && strlen(v) <= 9 && strspn(v, "0123456789") == strlen(v) && atoi(v) < 64)
        out->number = atoi(v);
    snprintf(key, sizeof key, ADAPTER_PORT_KEY, p);
    out->chan = p;
    if (ini_get(main, "Core", key, v, sizeof v) && strlen(v) == 1 && v[0] >= '1' && v[0] <= '4')
        out->chan = v[0] - '1';
    snprintf(key, sizeof key, "AdapterRumble%d", p);
    out->adapter_rumble = !ini_get(main, "Core", key, v, sizeof v) || !strcasecmp(v, "true") || (strcasecmp(v, "false") && atoi(v));
    snprintf(section, sizeof section, "GCPad%d", p + 1);
    ini_get(pad, section, "Device", out->device, sizeof out->device);
    for (int k = 0; k < PAGE_KEYS; k++)
        ini_get(pad, section, s_page_keys[k], out->map[k], sizeof out->map[k]);
    for (int c = 0; c < 2; c++)
        out->dead_zone[c] = ini_get(pad, section, s_dead_zone_keys[c], v, sizeof v) ? page_percent(v) : 0;
    for (int t = 0; t < TUNES; t++)
        ini_get(pad, section, s_tune_keys[t], out->tune[t], sizeof out->tune[t]);
}

/* ControllerFiles.OneLine: a value is one line of the file */
static void page_one_line(const char *value, char *out, size_t size)
{
    char t[1024];
    size_t n = 0;
    for (const char *c = value; *c && n + 1 < sizeof t; c++)
        if (*c == '\r' && c[1] == '\n')
            continue;
        else
            t[n++] = *c == '\r' || *c == '\n' ? ' ' : *c;
    t[n] = 0;
    ini_trim(t, n, out, size);
}

/* ControllerFiles.WithKind */
static void page_with_kind(ini_lines *main, int p, const page_port *ps)
{
    char key[32], v[16];
    snprintf(key, sizeof key, "SIDevice%d", p);
    snprintf(v, sizeof v, "%d", ps->number);
    ini_set(main, "Core", key, v);
    if (ps->number == APP_PORT_ADAPTER) {   /* (another kind keeps the line: the port's adapter port again later) */
        snprintf(key, sizeof key, ADAPTER_PORT_KEY, p);
        snprintf(v, sizeof v, "%d", ps->chan + 1);
        ini_set(main, "Core", key, v);
        snprintf(key, sizeof key, "AdapterRumble%d", p);   /* (on: the line left out, Dolphin's default) */
        ini_set(main, "Core", key, ps->adapter_rumble ? NULL : "False");
    }
}

/* ControllerFiles.WithPort: the device, every layout key (one the port does not map taken out), the dead zones */
static void page_with_port(ini_lines *pad, int p, const page_port *ps)
{
    char section[16], v[1024];
    snprintf(section, sizeof section, "GCPad%d", p + 1);
    page_one_line(ps->device, v, sizeof v);
    ini_set(pad, section, "Device", ps->device[0] ? v : NULL);
    for (int k = 0; k < PAGE_KEYS; k++) {
        page_one_line(ps->map[k], v, sizeof v);
        ini_set(pad, section, s_page_keys[k], v[0] ? v : NULL);
    }
    for (int c = 0; c < 2; c++) {   /* PercentText: "0.0#" */
        const double z = ps->dead_zone[c];
        snprintf(v, sizeof v, "%.2f", z);
        const size_t n = strlen(v);
        if (n > 3 && v[n - 1] == '0' && v[n - 3] == '.')
            v[n - 1] = 0;
        ini_set(pad, section, s_dead_zone_keys[c], z > 0 && z <= 50 ? v : NULL);
    }
    for (int t = 0; t < TUNES; t++) {
        page_one_line(ps->tune[t], v, sizeof v);
        ini_set(pad, section, s_tune_keys[t], v[0] ? v : NULL);
    }
}

/* StandardLayouts.FirstStart, by first_choice's rule (the port the game reads with no settings) */
static void page_first(page_port *ps)
{
    char want[160];
    first_choice(want, sizeof want);
    memset(ps, 0, sizeof *ps);
    ps->number = want[0] ? APP_PORT_CONTROLLER : APP_PORT_ADAPTER;
    snprintf(ps->device, sizeof ps->device, "%s", want);
    if (want[0])
        page_layout(ps, layout_for(want));
}

/* ControllerFiles.WriteFirstStart on the lines: with no controller settings (no GCPadNew.ini) port 1 the first start's,
 * its kind only where Dolphin.ini names none. 1 when it applied */
static int page_first_start(ini_lines *main, ini_lines *pad)
{
    if (pad->exists)
        return 0;
    page_port first;
    char v[16];
    page_first(&first);
    if (!ini_get(main, "Core", "SIDevice0", v, sizeof v))
        page_with_kind(main, 0, &first);
    page_with_port(pad, 0, &first);
    return 1;
}

static page_port s_page[4];
static int s_page_first;        /* the cache came from the first start's choice (it follows the devices) */
static uint32_t s_page_gen;

static void page_paths(char *main, char *pad, size_t size)
{
    snprintf(main, size, "%s/Config/Dolphin.ini", s_user);
    snprintf(pad, size, "%s/Config/GCPadNew.ini", s_user);
}

/* the four ports as the files have them (a first start's port 1 when there are none), cached until a write, a new
 * user folder, or (for a first start) a change of the devices */
static void page_load(void)
{
    if (s_page_ok && (!s_page_first || s_page_gen == app_input_device_gen))
        return;
    ini_lines main, pad;
    char mp[1100], pp[1100];
    page_paths(mp, pp, sizeof mp);
    memset(&main, 0, sizeof main), memset(&pad, 0, sizeof pad);
    int bad = 0;
    if (s_user[0]) {
        bad = ini_read(mp, &main) != 0;
        bad |= ini_read(pp, &pad) != 0;
    }
    if (bad) {   /* one that cannot be read: the ports off, as the page shows them */
        app_say("input: the controller settings in %s could not be read: the page shows the ports off", s_user);
        ini_free(&main), ini_free(&pad);
    }
    s_page_first = bad ? 0 : page_first_start(&main, &pad);
    for (int p = 0; p < 4; p++)
        page_port_of(&main, &pad, p, &s_page[p]);
    if (bad)
        for (int p = 0; p < 4; p++)
            memset(&s_page[p], 0, sizeof s_page[p]);
    ini_free(&main), ini_free(&pad);
    s_page_ok = 1, s_page_gen = app_input_device_gen;
}

static const char *page_kind_words(int number)
{
    return number == APP_PORT_NONE ? "Off" : number == APP_PORT_CONTROLLER ? "a controller" : number == APP_PORT_ADAPTER ? "the GameCube adapter" : "another kind";
}

/* ControllerFiles.Write for one port (the first start's port 1 first when there are no controller settings at all): the
 * kind into Dolphin.ini, a controller's device, mapping and dead zones into GCPadNew.ini (a port off or the adapter's
 * keeps its mapping for the day it is a controller again); a file is written only when a line differs or it is not
 * there. The ports are read again at the next poll. 0, or -1 */
static int page_write(int p, const page_port *ps, const char *what)
{
    if (!s_user[0])
        return -1;
    char mp[1100], pp[1100];
    make_dir(s_user);
    snprintf(mp, sizeof mp, "%s/Config", s_user);
    make_dir(mp);
    page_paths(mp, pp, sizeof mp);
    ini_lines main, pad;
    if (ini_read(mp, &main) != 0 || ini_read(pp, &pad) != 0) {
        app_say("input: port %d: not saved: %s could not be read", p + 1, mp);
        return -1;
    }
    size_t ml0 = 0, pl0 = 0, ml = 0, pl = 0;
    char *m0 = ini_join(&main, &ml0), *p0 = ini_join(&pad, &pl0);
    const int first = page_first_start(&main, &pad);
    page_with_kind(&main, p, ps);
    if (ps->number == APP_PORT_CONTROLLER)
        page_with_port(&pad, p, ps);
    char *m1 = ini_join(&main, &ml), *p1 = ini_join(&pad, &pl);
    int rc = m0 && p0 && m1 && p1 ? 0 : -1;
    const int write_main = rc == 0 && (!main.exists || ml != ml0 || memcmp(m0, m1, ml));
    const int write_pad = rc == 0 && (first || ps->number == APP_PORT_CONTROLLER) && (!pad.exists || pl != pl0 || memcmp(p0, p1, pl));
    if (first)
        app_say("input: no controller settings in %s: port 1's first start written first (%s)", s_user,
                s_page[0].number == APP_PORT_ADAPTER ? "the GameCube adapter" : s_page[0].device);
    if (write_main && ini_write(mp, m1, ml) != 0)
        rc = -1;
    if (rc == 0 && write_pad && ini_write(pp, p1, pl) != 0)
        rc = -1;
    free(m0), free(p0), free(m1), free(p1);
    ini_free(&main), ini_free(&pad);
    s_settings_read = 0;   /* the ports read again at the next poll */
    s_page_ok = 0;
    if (rc != 0)
        app_say("input: port %d: not saved:%s", p + 1, what);
    else
        app_say("input: port %d%s (%s%s%s)", p + 1, what, write_main ? "Dolphin.ini" : "",
                write_main && write_pad ? ", GCPadNew.ini" : write_pad ? "GCPadNew.ini" : "",
                write_main || write_pad ? " written" : "no line differs: nothing written");
    return rc;
}

/* ---- the page's calls ---- */
int app_input_port_setting(int port)
{
    app_input_poll();
    page_load();
    return s_page[port & 3].number;
}

const char *app_input_port_device(int port)
{
    app_input_poll();
    page_load();
    return s_page[port & 3].device;
}

int app_input_port_connected(int port)
{
    app_input_poll();
    return s_ports[port & 3].pad.connected;
}

int app_input_offered_device(int i, char *id, size_t id_size, char *label, size_t label_size, int *gamepad, int *rumble)
{
    app_input_poll();
    /* the page's order (ShowDevices): gamepads, the keyboard, then sticks and wheels */
    for (int pass = 0, n = 0; pass < 3; pass++)
        for (int k = 0; k < app_input_device_count; k++) {
            page_dev o;
            page_dev_of(&app_input_devices[k], &o);
            if (!o.offered || (o.gamepad ? 0 : o.keyboard ? 1 : 2) != pass || n++ != i)
                continue;
            if (id)
                snprintf(id, id_size, "%s", o.d->id);
            if (label)
                page_dev_label(&o, label, label_size);
            if (gamepad)
                *gamepad = o.gamepad;
            if (rumble)
                *rumble = o.rumble;
            return 1;
        }
    return 0;
}

const char *app_input_port_device_label(int port, char *out, size_t size)
{
    app_input_poll();
    page_load();
    const page_port *ps = &s_page[port & 3];
    page_dev o;
    out[0] = 0;
    if (page_plugged(ps->device, &o))
        page_dev_label(&o, out, size);
    else if (ps->device[0]) {
        char name[160];
        page_device_name(ps->device, name, sizeof name);
        snprintf(out, size, "%s (not plugged in)", name);
    }
    return out;
}

/* an adapter's port no game port but `p` reads, from `from` on (round), -1 none */
static int adapter_chan_free(int p, int from)
{
    for (int k = 0; k < 4; k++) {
        const int c = (from + k) % 4;
        int used = 0;
        for (int q = 0; q < 4; q++)
            used |= q != p && s_page[q].number == APP_PORT_ADAPTER && s_page[q].chan == c;
        if (!used)
            return c;
    }
    return -1;
}

int app_input_set_port_kind(int port, int kind)
{
    const int p = port & 3;
    if (kind != APP_PORT_NONE && kind != APP_PORT_CONTROLLER && kind != APP_PORT_ADAPTER)
        return -1;
    app_input_poll();
    page_load();
    page_port ps = s_page[p];
    if (ps.number == kind)
        return 0;
    ps.number = kind;
    char what[256];
    snprintf(what, sizeof what, " is now %s", page_kind_words(kind));
    if (kind == APP_PORT_ADAPTER) {   /* its adapter's port as before, or the next no other game port reads */
        const int c = adapter_chan_free(p, ps.chan);
        if (c < 0)
            return -1;
        ps.chan = c;
        snprintf(what, sizeof what, " is now the GameCube adapter's port %d", c + 1);
    }
    if (kind == APP_PORT_CONTROLLER && !ps.device[0]) {
        /* a port made a controller's for the first time: a gamepad no other port uses, with its standard layout */
        for (int k = 0; k < app_input_device_count; k++) {
            page_dev o;
            page_dev_of(&app_input_devices[k], &o);
            int used = 0;
            for (int q = 0; q < 4; q++)
                used |= s_page[q].number == APP_PORT_CONTROLLER && !strcmp(s_page[q].device, o.d->id);
            if (o.offered && o.gamepad && !used) {
                page_applied(&ps, &o);
                memset(ps.tune, 0, sizeof ps.tune);   /* (a new controller: the Advanced page's defaults, rumble on) */
                snprintf(what, sizeof what, " is now a controller: %s with its standard layout", o.d->id);
                break;
            }
        }
        if (!ps.device[0])
            snprintf(what, sizeof what, " is now a controller (no gamepad free for it: no device set)");
    }
    return page_write(p, &ps, what);
}

int app_input_port_adapter_chan(int port)
{
    app_input_poll();
    page_load();
    return s_page[port & 3].number == APP_PORT_ADAPTER ? s_page[port & 3].chan : -1;
}

int app_input_set_port_adapter(int port, int chan)
{
    const int p = port & 3;
    app_input_poll();
    page_load();
    if (chan < 0 || chan > 3)
        return -1;
    if (s_page[p].number == APP_PORT_ADAPTER && s_page[p].chan == chan)
        return 0;
    for (int q = 0; q < 4; q++)   /* two game ports never read one adapter port: the other one off */
        if (q != p && s_page[q].number == APP_PORT_ADAPTER && s_page[q].chan == chan) {
            page_port off = s_page[q];
            off.number = APP_PORT_NONE;
            char what[96];
            snprintf(what, sizeof what, " is now Off (game port %d reads the adapter's port %d)", p + 1, chan + 1);
            if (page_write(q, &off, what) != 0)
                return -1;
            page_load();
        }
    page_port ps = s_page[p];
    ps.number = APP_PORT_ADAPTER, ps.chan = chan;
    char what[96];
    snprintf(what, sizeof what, " is now the GameCube adapter's port %d", chan + 1);
    return page_write(p, &ps, what);
}

int app_input_next_port_adapter(int port)
{
    const int p = port & 3;
    app_input_poll();
    page_load();
    const int is = s_page[p].number == APP_PORT_ADAPTER;
    const int c = adapter_chan_free(p, is ? s_page[p].chan + 1 : p);
    return c < 0 || (is && c == s_page[p].chan) ? -1 : app_input_set_port_adapter(p, c);
}

int app_input_set_port_device(int port, const char *id)
{
    const int p = port & 3;
    app_input_poll();
    page_load();
    page_port ps = s_page[p];
    page_dev o;
    if (ps.number != APP_PORT_CONTROLLER || !id)
        return -1;
    if (!strcmp(id, ps.device))
        return 0;
    if (!page_plugged(id, &o) || !o.offered)
        return -1;
    /* another controller of the same make keeps the mapping; any other device gets its standard layout, or, with none
     * (a stick, a wheel), an empty table to set by hand */
    char a[160], b[160];
    page_device_name(ps.device, a, sizeof a);
    page_device_name(id, b, sizeof b);
    const char *slash = strchr(ps.device, '/');
    const int same = ps.device[0] && !strcmp(a, b) && slash && (size_t)(slash - ps.device) == strlen(o.backend) &&
                     !strncmp(ps.device, o.backend, strlen(o.backend));
    char what[300];
    if (same) {
        snprintf(ps.device, sizeof ps.device, "%s", id);
        snprintf(what, sizeof what, "'s device is now %s (the same make: the mapping kept)", id);
    } else {
        memset(ps.map, 0, sizeof ps.map);
        memset(ps.tune, 0, sizeof ps.tune);   /* (another controller: the Advanced page's defaults, rumble on) */
        page_applied(&ps, &o);
        snprintf(what, sizeof what, "'s device is now %s %s", id, page_standard(&o) ? "with its standard layout" : "(no standard layout: an empty table)");
    }
    return page_write(p, &ps, what);
}

int app_input_reset_port(int port)
{
    const int p = port & 3;
    app_input_poll();
    page_load();
    page_port ps = s_page[p];
    page_dev o;
    if (ps.number != APP_PORT_CONTROLLER || !page_plugged(ps.device, &o) || !page_standard(&o))
        return -1;
    const int rumble_off = !ps.map[PAGE_RUMBLE][0];
    page_applied(&ps, &o);
    if (rumble_off)   /* (rumble stays as the port had it: the Advanced page's) */
        ps.map[PAGE_RUMBLE][0] = 0;
    return page_write(p, &ps, " has its device's standard layout again (Reset)");
}

/* StandardLayouts.IsStandard: key for key, every key a layout owns */
static int page_is_standard(const page_port *ps, const page_dev *o)
{
    page_port std;
    if (!page_standard(o))
        return 0;
    page_layout(&std, page_standard(o));
    for (int k = 0; k < PAGE_KEYS; k++) {
        if (k == PAGE_RUMBLE)
            continue;   /* (rumble on or off is the port's own, not its layout's) */
        char a[256], b[256];
        ini_trim(ps->map[k], strlen(ps->map[k]), a, sizeof a);
        ini_trim(std.map[k], strlen(std.map[k]), b, sizeof b);
        if (strcmp(a, b))
            return 0;
    }
    return 1;
}

const char *app_input_port_layout(int port)
{
    app_input_poll();
    page_load();
    const page_port *ps = &s_page[port & 3];
    page_dev o;
    if (ps->number != APP_PORT_CONTROLLER || !page_plugged(ps->device, &o))
        return "";
    return !page_standard(&o) ? "No standard layout" : !page_is_standard(ps, &o) ? "Your own layout" : "Standard";
}

int app_input_dead_zone(int port, int cstick)
{
    app_input_poll();
    page_load();
    return (int)nearbyint(s_page[port & 3].dead_zone[cstick ? 1 : 0]);   /* Math.Round: to even */
}

int app_input_set_dead_zone(int port, int cstick, int percent)
{
    const int p = port & 3, c = cstick ? 1 : 0;
    app_input_poll();
    page_load();
    page_port ps = s_page[p];
    if (ps.number != APP_PORT_CONTROLLER || percent < 0 || percent > 50)
        return -1;
    if ((int)nearbyint(ps.dead_zone[c]) == percent && ps.dead_zone[c] == percent)
        return 0;
    ps.dead_zone[c] = percent;
    char what[96];
    snprintf(what, sizeof what, "'s %s dead zone is now %d%%", c ? "C-Stick" : "Stick", percent);
    return page_write(p, &ps, what);
}

/* ---- a port's own settings (app_input.h app_input_tune; the Advanced page) ---- */
/* what the port is for them: 2 a controller of ours not on the keyboard (sticks, triggers), 1 the keyboard, 3 the
 * adapter's port, 0 nothing; *o its device when plugged in */
static int tune_kind(const page_port *ps, page_dev *o, int *plugged)
{
    *plugged = 0;
    if (ps->number == APP_PORT_ADAPTER)
        return 3;
    if (ps->number != APP_PORT_CONTROLLER || !ps->device[0])
        return 0;
    *plugged = page_plugged(ps->device, o);
    char name[160];
    page_device_name(ps->device, name, sizeof name);
    return !strcmp(name, "the keyboard") ? 1 : 2;
}
static int tune_int(const char *t, int fallback)
{
    char *end;
    if (!t[0])
        return fallback;
    const double v = strtod(t, &end);
    return *end ? fallback : (int)nearbyint(v);
}
int app_input_tune(int port, int which)
{
    app_input_poll();
    page_load();
    const page_port *ps = &s_page[port & 3];
    page_dev o;
    int plugged;
    const int kind = tune_kind(ps, &o, &plugged);
    switch (which) {
    case APP_TUNE_INNER: case APP_TUNE_CSTICK_INNER:
        return kind == 2 ? (int)nearbyint(ps->dead_zone[which == APP_TUNE_CSTICK_INNER]) : -1;
    case APP_TUNE_OUTER: {
        const int v = tune_int(ps->tune[TUNE_OUTER], 100);
        return kind == 2 ? (v >= 50 && v <= 100 ? v : 100) : -1;
    }
    case APP_TUNE_CURVE:
        return kind == 2 ? app_input_curve_of(ps->tune[TUNE_CURVE]) : -1;
    case APP_TUNE_SLIDE_AT: {
        const int v = tune_int(ps->tune[TUNE_THRESHOLD], 90);
        return kind == 2 ? (v < 0 ? 0 : v > 100 ? 100 : v) : -1;
    }
    case APP_TUNE_ACCEL_CURVE:
        return kind == 2 && ps->map[page_key("Piconet/Accelerator")][0] ? app_input_curve_of(ps->tune[TUNE_ACCEL_CURVE]) : -1;
    case APP_TUNE_RUMBLE:
        return kind == 3 ? ps->adapter_rumble : kind == 2 && plugged && o.rumble ? ps->map[PAGE_RUMBLE][0] != 0 : -1;
    case APP_TUNE_RUMBLE_STRENGTH: {
        const int v = tune_int(ps->tune[TUNE_RANGE], 100);
        return kind == 2 && plugged && o.rumble ? (v < 0 ? 0 : v > 100 ? 100 : v) : -1;
    }
    default: return -1;
    }
}
/* a tune's text ("" its default: the line left out) */
static void tune_text(char *out, size_t size, int v, int fallback)
{
    if (v == fallback)
        out[0] = 0;
    else
        snprintf(out, size, "%d", v);
}
int app_input_set_tune(int port, int which, int value)
{
    const int p = port & 3;
    if (app_input_tune(p, which) < 0)
        return -1;
    if (app_input_tune(p, which) == value)
        return 0;
    page_port ps = s_page[p];
    page_dev o;
    int plugged;
    const int kind = tune_kind(&ps, &o, &plugged);
    char what[128];
    switch (which) {
    case APP_TUNE_INNER: case APP_TUNE_CSTICK_INNER:
        return app_input_set_dead_zone(p, which == APP_TUNE_CSTICK_INNER, value);
    case APP_TUNE_OUTER:
        if (value < 50 || value > 100)
            return -1;
        tune_text(ps.tune[TUNE_OUTER], sizeof ps.tune[0], value, 100);
        snprintf(what, sizeof what, "'s stick is full past %d%%", value);
        break;
    case APP_TUNE_CURVE: case APP_TUNE_ACCEL_CURVE: {
        if (value < 0 || value >= APP_CURVES)
            return -1;
        char *t = ps.tune[which == APP_TUNE_CURVE ? TUNE_CURVE : TUNE_ACCEL_CURVE];
        snprintf(t, sizeof ps.tune[0], "%s", value ? app_input_curve_word(value) : "");
        snprintf(what, sizeof what, "'s %s response curve is %s", which == APP_TUNE_CURVE ? "stick" : "accelerator",
                 app_input_curve_word(value));
        break;
    }
    case APP_TUNE_SLIDE_AT:
        if (value < 5 || value > 100)
            return -1;
        tune_text(ps.tune[TUNE_THRESHOLD], sizeof ps.tune[0], value, 90);
        snprintf(what, sizeof what, "'s triggers slide at %d%%", value);
        break;
    case APP_TUNE_RUMBLE:
        if (kind == 3) {
            ps.adapter_rumble = value != 0;
        } else {
            page_port std;
            memset(&std, 0, sizeof std);
            if (page_standard(&o))
                page_layout(&std, page_standard(&o));
            snprintf(ps.map[PAGE_RUMBLE], sizeof ps.map[0], "%s", !value ? "" : std.map[PAGE_RUMBLE][0] ? std.map[PAGE_RUMBLE] : "`Motor`");
        }
        snprintf(what, sizeof what, "'s rumble is %s", value ? "on" : "off");
        break;
    case APP_TUNE_RUMBLE_STRENGTH:
        if (value < 10 || value > 100)
            return -1;
        tune_text(ps.tune[TUNE_RANGE], sizeof ps.tune[0], value, 100);
        snprintf(what, sizeof what, "'s rumble strength is %d%%", value);
        break;
    default: return -1;
    }
    return page_write(p, &ps, what);
}
int app_input_reset_tune(int port)
{
    const int p = port & 3;
    app_input_poll();
    page_load();
    page_port ps = s_page[p];
    page_dev o;
    int plugged;
    const int kind = tune_kind(&ps, &o, &plugged);
    if (kind != 2 && kind != 3)
        return -1;
    if (kind == 3)
        ps.adapter_rumble = 1;
    else {
        ps.dead_zone[0] = ps.dead_zone[1] = 0;
        memset(ps.tune, 0, sizeof ps.tune);
        if (plugged && o.rumble && !ps.map[PAGE_RUMBLE][0]) {
            page_port std;
            memset(&std, 0, sizeof std);
            if (page_standard(&o))
                page_layout(&std, page_standard(&o));
            snprintf(ps.map[PAGE_RUMBLE], sizeof ps.map[0], "%s", std.map[PAGE_RUMBLE][0] ? std.map[PAGE_RUMBLE] : "`Motor`");
        }
    }
    return page_write(p, &ps, "'s Advanced settings are their defaults again");
}
/* the Advanced page's live look of a controller port's mapping (app_input_int.h app_input_live); 0, or -1 none */
int app_input_tune_live(int port, app_input_live *out)
{
    const int p = port & 3;
    app_input_poll();
    memset(out, 0, sizeof *out);
    if (s_ports[p].kind != APP_PORT_CONTROLLER || !s_ports[p].map)
        return -1;
    app_input_map_live(s_ports[p].map, out);
    return 0;
}

const char *app_input_control_text(int port, const char *key, char *out, size_t size)
{
    app_input_poll();
    page_load();
    const int k = page_key(key);
    out[0] = 0;
    if (k < 0)
        return out;
    /* PadControls.Plain: one quoted name without its quotes, anything longer as it is */
    char t[256];
    ini_trim(s_page[port & 3].map[k], strlen(s_page[port & 3].map[k]), t, sizeof t);
    const size_t n = strlen(t);
    if (n > 2 && t[0] == '`' && t[n - 1] == '`' && strchr(t + 1, '`') == t + n - 1)
        snprintf(out, size, "%.*s", (int)(n - 2), t + 1);
    else
        snprintf(out, size, "%s", t);
    return out;
}

int app_input_can_rumble(int port)
{
    app_input_poll();
    page_load();
    const page_port *ps = &s_page[port & 3];
    page_dev o;
    return (ps->number == APP_PORT_ADAPTER && ps->adapter_rumble) ||
           (ps->number == APP_PORT_CONTROLLER && page_plugged(ps->device, &o) && o.rumble && ps->map[PAGE_RUMBLE][0]);
}

/* ControllerWords.Adapter / AdapterValue / AdapterPort over the adapter's state as the controller helper names it
 * (app_input_helper.c adapter_line); the game holds the adapter itself here, so it is never "In use by the game" */
int app_input_adapter_line(int port, char *text, size_t text_size, char *value, size_t value_size)
{
    const int p = port & 3;
    app_input_poll();
    page_load();
    text[0] = value[0] = 0;
    if (s_page[p].number != APP_PORT_ADAPTER)
        return 0;
    const char *t, *v = "", *err = app_input_adapter_error();
    int rc = -1;
    char detail[256] = "";
    /* (open first: the test's own adapter, APP_INPUT_FAKE_ADAPTER, is open whatever SDL_JOYSTICK_HIDAPI_GAMECUBE says;
     * a real one is never open while that forbids it) */
    if (app_input_adapter_open()) {
        t = "Adapter ready", rc = 1;
        snprintf(detail, sizeof detail, "%s in port %d", app_input_adapter_connected(s_page[p].chan) ? "Controller" : "No controller",
                 s_page[p].chan + 1);
        v = detail;
    } else if (!err[0] && !app_input_sdl_on && !app_input_adapter_forbidden)
        t = "Looking for the adapter\xE2\x80\xA6", rc = 0;
    else if (!err[0] && app_input_adapter_forbidden)
        t = "Adapter not opened", v = "not opened: SDL_JOYSTICK_HIDAPI_GAMECUBE=0";
    else if (!err[0])
        t = "No GameCube adapter", v = "Wii U switch";
    else {
        char low[256];
        size_t k = 0;
        for (; err[k] && k + 1 < sizeof low; k++)
            low[k] = (char)((err[k] >= 'A' && err[k] <= 'Z') ? err[k] + 32 : err[k]);
        low[k] = 0;
        if (strstr(low, "not supported") || strstr(low, "not found"))
            t = "No driver: WinUSB", v = "Zadig";
        else if (strstr(low, "access") || strstr(low, "busy"))
            t = "In use by another program";
        else
            t = "Adapter not opened", v = err;
    }
    snprintf(text, text_size, "%s", t);
    snprintf(value, value_size, "%s", v);
    return rc;
}

/* ---- the rumble test (the page's Test rumble: the helper's Rumble(port, 400)) ---- */
#define RUMBLE_TEST_MS 400
static double s_test_end;

static double now_ms(void)
{
#ifdef _WIN32
    return (double)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
#endif
}

static void rumble_test_stop(void)
{
    const int p = s_test_port;
    if (p < 0)
        return;
    s_test_port = -1;
    rumble(p, s_motor_on[p] ? 1.0 : 0.0);   /* (a motor the game runs, allowed, keeps running) */
    app_say("input: rumble test: port %d's motor off", p + 1);
}

static void rumble_test_frame(void)
{
    if (s_test_port >= 0 && now_ms() >= s_test_end)
        rumble_test_stop();
}

void app_input_rumble_test(int port)
{
    const int p = port & 3;
    app_input_poll();
    rumble_test_stop();
    const int kind = s_ports[p].kind;
    if (kind == APP_PORT_NONE || (kind == APP_PORT_CONTROLLER && !s_ports[p].map)) {
        app_say("input: rumble test: port %d has no controller", p + 1);
        return;
    }
    rumble(p, 1.0);   /* outside RumbleAllowed's hold: the page's test, not the game's */
    s_test_port = p, s_test_end = now_ms() + RUMBLE_TEST_MS;
    app_say("input: rumble test: port %d's motor on for %d ms (%s)", p + 1, RUMBLE_TEST_MS,
            kind == APP_PORT_ADAPTER ? (s_ports[p].adapter_rumble ? "the adapter's channel" : "the adapter's channel, its rumble off: AdapterRumble")
                                     : app_input_map_device(s_ports[p].map));
}

/* ---- the capture: a control of a port set by the next input of its device (the page's "press to set";
 * SPEC-input.md "The capture"): the device's inputs watched (app_input_names.c app_input_watch_*) for 300 fields ---- */
#define CAPTURE_FIELDS 300   /* 5 s (the helper's default wait): then the control stays as it was */

const char *app_input_capture_device_of(int port)
{
    app_input_poll();
    page_load();
    const page_port *ps = &s_page[port & 3];
    if (ps->number != APP_PORT_CONTROLLER)
        return NULL;
    return ps->device[0] ? ps->device : app_input_devices[0].id;   /* no Device: Dolphin's default device (the keyboard) */
}

const char *app_input_capture_device(void) { return app_input_capture_device_of(0); }
int app_input_capture_start(void) { return app_input_capture_start_port(0); }

/* ControllerWords.IsChoice: Esc cancels; Alt and the Windows key are how a player leaves the window; the mouse sets
 * nothing */
static int capture_choice(const char *input)
{
    static const char *const no[] = {"ESCAPE", "Escape", "Alt", "LMENU", "RMENU", "Alt_L", "Alt_R", "LWIN", "RWIN", "Super_L", "Super_R"};
    for (size_t i = 0; i < sizeof no / sizeof no[0]; i++)
        if (!strcasecmp(input, no[i]))
            return 0;
    return strncmp(input, "Click ", 6) && strncmp(input, "Cursor ", 7);
}

static struct {
    int on, port;
    char device[160];          /* (options_test_frame names it) */
    uint64_t start;            /* the field it started on */
    app_input_watch watch;
} s_cap;

int app_input_capture_start_port(int port)
{
    const int p = port & 3;
    s_cap.on = 0;
    const char *dev = app_input_capture_device_of(p);
    if (!dev || !s_user[0] || app_input_watch_start(&s_cap.watch, dev) != 0)
        return -1;
    snprintf(s_cap.device, sizeof s_cap.device, "%s", dev);
    s_cap.on = 1, s_cap.port = p, s_cap.start = frame_now();
    return 0;
}

int app_input_capture_poll(char *expr, size_t size)
{
    if (!s_cap.on)
        return -1;
    if (frame_now() - s_cap.start >= CAPTURE_FIELDS) {
        s_cap.on = 0;
        return -1;
    }
    char name[64];
    const int r = app_input_watch_step(&s_cap.watch, name, sizeof name);
    if (r == 0)
        return 0;
    s_cap.on = 0;
    if (r < 0)
        return -1;   /* the device went */
    if (!capture_choice(name)) {
        app_say("input: port %d's capture: %s is no choice (Esc cancels; Alt and the Windows key leave the window; the "
                "mouse sets nothing)", s_cap.port + 1, name);
        return -1;
    }
    app_input_capture_expr(name, expr, size);
    return 1;
}

/* key (a layout key: "Buttons/A" ...) of a controller port set to `expr`, for L and R their -Analog key too (the page's
 * Captured), the port written whole as ControllerFiles.Write writes it. A port with no mapping at all (no Device, no
 * layout key: GCPadNew.ini without its section) reads Dolphin's default mapping on the default device: that is written
 * out first, so one control set leaves the others as they were. 0, or -1 */
int app_input_bind_port(int port, const char *key, const char *expr)
{
    const int p = port & 3, k = page_key(key);
    app_input_poll();
    page_load();
    if (!s_user[0] || s_page[p].number != APP_PORT_CONTROLLER || k < 0 || !expr)
        return -1;
    page_port ps = s_page[p];
    int empty = !ps.device[0];
    for (int i = 0; i < PAGE_KEYS; i++)
        empty &= !ps.map[i][0];
    if (empty) {
        snprintf(ps.device, sizeof ps.device, "%s", app_input_devices[0].id);
        page_layout(&ps, app_input_layout_dolphin);
    }
    snprintf(ps.map[k], sizeof ps.map[k], "%s", expr);
    if (!strcmp(key, "Triggers/L") || !strcmp(key, "Triggers/R"))   /* PadControl.Also */
        snprintf(ps.map[page_key(!strcmp(key, "Triggers/L") ? "Triggers/L-Analog" : "Triggers/R-Analog")], sizeof ps.map[0], "%s", expr);
    char what[400];
    snprintf(what, sizeof what, "'s %s is now %s", key, expr);
    return page_write(p, &ps, what);
}

int app_input_bind(const char *key, const char *expr) { return app_input_bind_port(0, key, expr); }

/* ---- APP_INPUT_OPTIONS_TEST=FILE: the page's calls driven by a script, for agents' runs (README.md "Input") ----
 * One step a line, "FRAME VERB [PORT [ARG]]", ports 1..4 as the page shows them, '#' a comment:
 *   say                      every port as the page would show it, and the devices offered
 *   kind P off|controller|adapter      device P ID      reset P      rumble P
 *   deadzone P stick|cstick PERCENT    capture P KEY (the next input bound to KEY when it comes, 5 s at most)
 *   tune P WHICH VALUE (app_input.h APP_TUNE_*: inner outer curve cstick slide accel rumble strength)   tunereset P
 *   key P ROW SLOT NAME (the keyboard page's row's key 0 primary 1 second set to NAME)   keyclear P ROW SLOT */
typedef struct { uint64_t frame; char verb[16]; int port; char arg[200]; } options_step;
static options_step *s_opt;
static int s_opt_n, s_opt_next, s_opt_cap = -1;
static char s_opt_key[64];

static void options_test_start(void)
{
    const char *path = getenv("APP_INPUT_OPTIONS_TEST");
    char *text = path && *path ? read_file(path) : NULL;
    if (path && *path && !text)
        app_say("input: APP_INPUT_OPTIONS_TEST: %s not read", path);
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        if (eol)
            *eol = 0;
        options_step st;
        memset(&st, 0, sizeof st);
        unsigned long long f;
        int used = 0;
        if (line[0] != '#' && sscanf(line, "%llu %15s %n", &f, st.verb, &used) >= 2) {
            st.frame = f;
            char *rest = line + used;
            st.port = (int)strtol(rest, &rest, 10) - 1;
            while (*rest == ' ')
                rest++;
            snprintf(st.arg, sizeof st.arg, "%s", rest);
            for (size_t n = strlen(st.arg); n && (st.arg[n - 1] == '\r' || st.arg[n - 1] == ' '); n--)
                st.arg[n - 1] = 0;
            options_step *grown = realloc(s_opt, (size_t)(s_opt_n + 1) * sizeof *s_opt);
            if (grown)
                s_opt = grown, s_opt[s_opt_n++] = st;
        }
        line = eol ? eol + 1 : NULL;
    }
    free(text);
    if (s_opt_n)
        app_say("input: APP_INPUT_OPTIONS_TEST: %d steps of the Controller page's calls from %s", s_opt_n, path);
}

static void options_test_say(void)
{
    for (int p = 0; p < 4; p++) {
        char label[200], text[128], value[256], controls[1600] = "", c[256];
        const int n = app_input_port_setting(p);
        app_input_port_device_label(p, label, sizeof label);
        const int ad = app_input_adapter_line(p, text, sizeof text, value, sizeof value);
        app_say("input: page: port %d: %d (%s), device \"%s\" \"%s\", connected %d, layout \"%s\", dead zones %d %d, "
                "can rumble %d, adapter \"%s\" \"%s\" (%d)", p + 1, n, page_kind_words(n), app_input_port_device(p), label,
                app_input_port_connected(p), app_input_port_layout(p), app_input_dead_zone(p, 0), app_input_dead_zone(p, 1),
                app_input_can_rumble(p), text, value, ad);
        for (int k = 0; k < PAGE_CONTROLS; k++) {
            app_input_control_text(p, s_page_keys[k], c, sizeof c);
            snprintf(controls + strlen(controls), sizeof controls - strlen(controls), "%s%s=%s", k ? ", " : "", s_page_keys[k], c[0] ? c : "Not set");
        }
        if (n == APP_PORT_CONTROLLER)
            app_say("input: page: port %d's controls: %s", p + 1, controls);
        static const char *const tn[APP_TUNE_KINDS] = {"inner", "outer", "curve", "cstick", "slide", "accel", "rumble", "strength"};
        char tunes[256] = "";
        for (int t = 0; t < APP_TUNE_KINDS; t++)
            snprintf(tunes + strlen(tunes), sizeof tunes - strlen(tunes), "%s%s %d", t ? ", " : "", tn[t], app_input_tune(p, t));
        app_say("input: page: port %d's own settings: %s", p + 1, tunes);
        ctl_keys_say(p);
    }
    char id[160], label[200];
    int gp = 0, rb = 0;
    for (int i = 0; app_input_offered_device(i, id, sizeof id, label, sizeof label, &gp, &rb); i++)
        app_say("input: page: device %d offered: %s \"%s\" (gamepad %d, rumble %d)", i, id, label, gp, rb);
}

static void options_test_frame(uint64_t frame)
{
    if (s_opt_cap >= 0) {
        char e[160];
        const int r = app_input_capture_poll(e, sizeof e);
        if (r == 1)
            app_say("input: page: port %d's capture for %s heard %s: bound %s", s_opt_cap + 1, s_opt_key, e,
                    app_input_bind_port(s_opt_cap, s_opt_key, e) == 0 ? "and written" : "but NOT written");
        else if (r < 0)
            app_say("input: page: port %d's capture for %s over with nothing", s_opt_cap + 1, s_opt_key);
        if (r != 0)
            s_opt_cap = -1;
    }
    for (; s_opt_next < s_opt_n && s_opt[s_opt_next].frame <= frame; s_opt_next++) {
        const options_step *st = &s_opt[s_opt_next];
        const int p = st->port & 3;
        int rc = 0;
        app_say("input: page: frame %llu: %s %d %s", (unsigned long long)frame, st->verb, st->port + 1, st->arg);
        if (!strcmp(st->verb, "say"))
            options_test_say();
        else if (!strcmp(st->verb, "kind"))
            rc = app_input_set_port_kind(p, !strcmp(st->arg, "controller") ? APP_PORT_CONTROLLER : !strcmp(st->arg, "adapter") ? APP_PORT_ADAPTER : APP_PORT_NONE);
        else if (!strcmp(st->verb, "device"))
            rc = app_input_set_port_device(p, st->arg);
        else if (!strcmp(st->verb, "reset"))
            rc = app_input_reset_port(p);
        else if (!strcmp(st->verb, "rumble"))
            app_input_rumble_test(p);
        else if (!strcmp(st->verb, "deadzone"))
            rc = app_input_set_dead_zone(p, !strncmp(st->arg, "cstick", 6), atoi(st->arg + strcspn(st->arg, " ")));
        else if (!strcmp(st->verb, "tune")) {
            static const char *const tn[APP_TUNE_KINDS] = {"inner", "outer", "curve", "cstick", "slide", "accel", "rumble", "strength"};
            int t = -1;
            for (int i = 0; i < APP_TUNE_KINDS; i++)
                if (!strncmp(st->arg, tn[i], strlen(tn[i])) && st->arg[strlen(tn[i])] == ' ')
                    t = i;
            rc = t < 0 ? -1 : app_input_set_tune(p, t, atoi(st->arg + strcspn(st->arg, " ")));
        } else if (!strcmp(st->verb, "tunereset"))
            rc = app_input_reset_tune(p);
        else if (!strcmp(st->verb, "key") || !strcmp(st->verb, "keyclear")) {
            int row = -1, slot = -1, used = 0, swapped = -1;
            sscanf(st->arg, "%d %d %n", &row, &slot, &used);
            rc = ctl_key_set(p, row, slot, st->verb[3] == 'c' ? "" : st->arg + used, &swapped);
            if (rc == 0 && swapped >= 0)
                app_say("input: page: port %d's keyboard row %d swapped with row %d", p + 1, row, swapped);
        } else if (!strcmp(st->verb, "capture")) {
            snprintf(s_opt_key, sizeof s_opt_key, "%s", st->arg);
            rc = app_input_capture_start_port(p);
            s_opt_cap = rc == 0 ? p : -1;
            app_say("input: page: port %d's capture for %s on %s", p + 1, st->arg, rc == 0 ? s_cap.device : "(none possible)");
        } else
            rc = -1;
        if (rc != 0)
            app_say("input: page: %s %d %s: refused (%d)", st->verb, st->port + 1, st->arg, rc);
    }
}

#include "app_input_ctl.inc"   /* Options > CONTROLLERS (menu/menu_ctl.h) */
