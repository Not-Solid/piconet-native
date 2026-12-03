/* app_input_int.h: what app_input.c, app_input_map.c and app_input_adapter.c share (app_input.h says what each is).
 * SDL is aurora-present's (one SDL, one window): its functions are looked up in the library that carries it and called
 * through pointers in the host library's convention (SIM_HOSTCALL), as app_sound.c and the menu did.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef APP_INPUT_INT_H
#define APP_INPUT_INT_H
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>
#ifdef _WIN32
#define strcasecmp _stricmp      /* the C runtime's names for them */
#define strncasecmp _strnicmp
#else
#include <strings.h>
#endif
#include <SDL3/SDL.h>
#include "sim_os.h"   /* SIM_HOSTCALL */
#include "app_input.h"

typedef struct app_input_sdl {
    SDL_InitFlags (SIM_HOSTCALL *WasInit)(SDL_InitFlags);
    bool (SIM_HOSTCALL *InitSubSystem)(SDL_InitFlags);
    bool (SIM_HOSTCALL *SetHintWithPriority)(const char *, const char *, SDL_HintPriority);
    const char *(SIM_HOSTCALL *GetError)(void);
    void (SIM_HOSTCALL *free)(void *);
    void (SIM_HOSTCALL *UpdateJoysticks)(void);
    SDL_JoystickID *(SIM_HOSTCALL *GetJoysticks)(int *);
    bool (SIM_HOSTCALL *IsGamepad)(SDL_JoystickID);
    SDL_Gamepad *(SIM_HOSTCALL *OpenGamepad)(SDL_JoystickID);
    SDL_Joystick *(SIM_HOSTCALL *OpenJoystick)(SDL_JoystickID);
    SDL_Joystick *(SIM_HOSTCALL *GetGamepadJoystick)(SDL_Gamepad *);
    void (SIM_HOSTCALL *CloseGamepad)(SDL_Gamepad *);
    void (SIM_HOSTCALL *CloseJoystick)(SDL_Joystick *);
    const char *(SIM_HOSTCALL *GetGamepadName)(SDL_Gamepad *);
    const char *(SIM_HOSTCALL *GetJoystickName)(SDL_Joystick *);
    bool (SIM_HOSTCALL *JoystickConnected)(SDL_Joystick *);
    bool (SIM_HOSTCALL *GamepadHasButton)(SDL_Gamepad *, SDL_GamepadButton);
    bool (SIM_HOSTCALL *GamepadHasAxis)(SDL_Gamepad *, SDL_GamepadAxis);
    bool (SIM_HOSTCALL *GetGamepadButton)(SDL_Gamepad *, SDL_GamepadButton);
    Sint16 (SIM_HOSTCALL *GetGamepadAxis)(SDL_Gamepad *, SDL_GamepadAxis);
    bool (SIM_HOSTCALL *IsJoystickVirtual)(SDL_JoystickID);
    int (SIM_HOSTCALL *GetNumJoystickButtons)(SDL_Joystick *);
    int (SIM_HOSTCALL *GetNumJoystickAxes)(SDL_Joystick *);
    int (SIM_HOSTCALL *GetNumJoystickHats)(SDL_Joystick *);
    bool (SIM_HOSTCALL *GetJoystickButton)(SDL_Joystick *, int);
    Sint16 (SIM_HOSTCALL *GetJoystickAxis)(SDL_Joystick *, int);
    Uint8 (SIM_HOSTCALL *GetJoystickHat)(SDL_Joystick *, int);
    bool (SIM_HOSTCALL *RumbleJoystick)(SDL_Joystick *, Uint16, Uint16, Uint32);
    SDL_JoystickID (SIM_HOSTCALL *AttachVirtualJoystick)(const SDL_VirtualJoystickDesc *);
    bool (SIM_HOSTCALL *DetachVirtualJoystick)(SDL_JoystickID);
    bool (SIM_HOSTCALL *SetJoystickVirtualButton)(SDL_Joystick *, int, bool);
    bool (SIM_HOSTCALL *SetJoystickVirtualAxis)(SDL_Joystick *, int, Sint16);
    SDL_hid_device_info *(SIM_HOSTCALL *hid_enumerate)(unsigned short, unsigned short);
    void (SIM_HOSTCALL *hid_free_enumeration)(SDL_hid_device_info *);
    SDL_hid_device *(SIM_HOSTCALL *hid_open)(unsigned short, unsigned short, const wchar_t *);
    int (SIM_HOSTCALL *hid_close)(SDL_hid_device *);
    int (SIM_HOSTCALL *hid_read_timeout)(SDL_hid_device *, unsigned char *, size_t, int);
    int (SIM_HOSTCALL *hid_write)(SDL_hid_device *, const unsigned char *, size_t);
    const bool *(SIM_HOSTCALL *GetKeyboardState)(int *);
    SDL_PropertiesID (SIM_HOSTCALL *GetJoystickProperties)(SDL_Joystick *);
    bool (SIM_HOSTCALL *GetBooleanProperty)(SDL_PropertiesID, const char *, bool);
    bool (SIM_HOSTCALL *IsJoystickHaptic)(SDL_Joystick *);
    SDL_GamepadType (SIM_HOSTCALL *GetGamepadType)(SDL_Gamepad *);
    Uint16 (SIM_HOSTCALL *GetGamepadVendor)(SDL_Gamepad *);
    Uint16 (SIM_HOSTCALL *GetGamepadProduct)(SDL_Gamepad *);
    SDL_GamepadButtonLabel (SIM_HOSTCALL *GetGamepadButtonLabel)(SDL_Gamepad *, SDL_GamepadButton);
    int (SIM_HOSTCALL *GetVersion)(void);
    const char *(SIM_HOSTCALL *GetRevision)(void);
} app_input_sdl;
extern app_input_sdl app_input_sdl_fns;
extern int app_input_sdl_on;   /* the table is bound and SDL's gamepads are up */

/* ---- devices (app_input.c): Dolphin's names, BACKEND/INDEX/NAME ---- */
#define APP_INPUT_DEVICES 16
typedef struct app_input_device {
    char id[160];             /* "SDL/0/Xbox One Controller", "DInput/0/Keyboard Mouse" */
    int keyboard;             /* the program window's keyboard */
    SDL_JoystickID jid;
    SDL_Gamepad *pad;         /* an SDL gamepad (SDL knows its layout) */
    SDL_Joystick *joy;        /* its joystick (the legacy inputs, the motors) */
    uint16_t motor_low, motor_high;   /* Motor L, Motor R as last sent */
} app_input_device;
extern app_input_device app_input_devices[APP_INPUT_DEVICES];
extern int app_input_device_count;
extern uint32_t app_input_device_gen;   /* bumped whenever the list changes: bindings resolve again */
const app_input_device *app_input_device_find(const char *id);
/* The program window's keys by DirectInput code (DIK_*: the scan code, 0x80 for the extended keys), 0 while the
 * window does not have the focus (app_window.c) */
int app_input_key(int dik);

/* ---- the mapping (app_input_map.c) ---- */
typedef struct app_input_map app_input_map;
/* [GCPadN] of GCPadNew.ini as text (the section's lines), or NULL: the standard layout for the device named */
app_input_map *app_input_map_load(const char *section_text, const char *device_for_standard);
void app_input_map_free(app_input_map *m);
app_input_map *app_input_map_with_layout(const char *section_text, const char *layout_text);
/* GCPadEmu::GetInput: the controller's status from the mapping (connected: its default device is there, or "Options/
 * Always Connected") */
void app_input_map_status(app_input_map *m, app_gcpad *out);
/* GCPad::SetOutput: the "Rumble/Motor" expression's outputs set to strength 0..1 */
void app_input_map_rumble(app_input_map *m, double strength);
const char *app_input_map_device(const app_input_map *m);
/* the Advanced page's response curves (Piconet/Stick Curve, Piconet/Accelerator Curve: their words) */
enum { APP_CURVE_LINEAR, APP_CURVE_SMOOTH, APP_CURVE_SHARP, APP_CURVES };
int app_input_curve_of(const char *word);       /* a word as its curve (anything else Linear) */
const char *app_input_curve_word(int curve);
double app_input_curve(int curve, double d);    /* 0..1 through the curve */
/* the Advanced page's live look of a port's mapping: the main stick read (raw, of the whole, before the dead zones) and
 * as the game gets it (shaped, of the gate's whole), the triggers (their analog 0..1, past Slide at), the analog
 * accelerator (-1 none mapped) */
typedef struct app_input_live {
    float stick_raw[2], stick[2], stick_raw_dist, stick_dist;
    float trigger[2], threshold;
    int trigger_on[2];
    float accel_raw, accel;
} app_input_live;
void app_input_map_live(app_input_map *m, app_input_live *out);
/* an input of a device by its name ("X", "Button S"): its state now, 0 none */
double app_input_named_state(const char *device_id, const char *name);
/* the standard layouts (ControllerSettings.cs StandardLayouts): of a keyboard, of a gamepad SDL knows */
extern const char app_input_layout_keyboard[], app_input_layout_gamepad[], app_input_layout_dolphin[];

/* ---- the adapter (app_input_adapter.c) ---- */
/* wanted: 1 a port is set to the adapter, 2 the ports page waits for a press (a look every 2 s), 0 closed. Each frame:
 * the scan (every half second while not open) and the payloads */
void app_input_adapter_poll(int wanted);
int app_input_adapter_open(void);
/* GCAdapter::Input: the pad of a channel (the origin once for a new connection); {} while the adapter is not open */
void app_input_adapter_input(int chan, app_gcpad *out);
/* GCAdapter::DeviceConnected */
int app_input_adapter_connected(int chan);
/* a channel's buttons now (APP_PAD_*: 0 none, or no controller there), its origin left for the game's read */
uint16_t app_input_adapter_buttons(int chan);
/* GCAdapter::Output: 1 run, 0 stop (AdapterRumbleN allows) */
void app_input_adapter_output(int chan, int on, int allowed);
/* an adapter is plugged in (SDL's hid enumeration; nothing is opened) */
int app_input_adapter_present(void);
/* SDL's start at a first start: the one presence scan on the game's thread (as 0.7.32), seeding the thread's answer */
int app_input_adapter_start_scan(void);
/* the presence scans' counts and times, said in the log (the input's end) */
void app_input_adapter_report(void);
void app_input_adapter_close(void);
extern int app_input_adapter_forbidden;
/* why the last try to open it failed ("" none plugged in), SDL's own words (the helper's adapter line) */
const char *app_input_adapter_error(void);

/* ---- the controller helper's use of the ports (app_input.c for app_input_helper.c) ---- */
void app_input_helper_mode(void);              /* before anything else: no game, no window */
void app_input_helper_tick(void);              /* one read of everything (the helper's 8 ms) */
void app_input_helper_ask_adapter(void);       /* the launcher asked for the adapter: from here it is looked for */
int app_input_helper_adapter_wanted(void);     /* a port is set to it */
void app_input_helper_reload(void);            /* the settings read again at the next tick */
int app_input_helper_kind(int port);           /* SIDeviceN as the file has it */
const char *app_input_helper_port_device(int port, int *connected);
void app_input_helper_rumble(int port, double strength);
/* a device's inputs one by one, as Dolphin's device lists them (app_input_map.c): the name, and its state now */
int app_input_device_inputs(const app_input_device *d);
int app_input_device_input(const app_input_device *d, int i, char *name, size_t size, double *state);
int app_input_device_rumble(const app_input_device *d);   /* SDL_JOYSTICK_HIDAPI_GAMECUBE=0 (agents' runs): never opened */

void app_say(const char *fmt, ...);
#endif
