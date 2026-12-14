/* app_input.h: the native program's one input module. The game's PAD reads (app_pad.c, through app_hw.c's SDK layer)
 * and the start menu (app_menu.c) both read the controllers here, as the recomp reads them: the player's mapping from the
 * files the launcher writes for the recomp, the GameCube adapter read directly, rumble through the core's RumbleAllowed.
 *
 *   app_input.c          the ports: Dolphin.ini [Core] SIDeviceN (0 nothing, 6 a controller, 12 the adapter) and
 *                        AdapterRumbleN (the files the launcher writes); the motor command and the core's
 *                        RumbleAllowed (port/moderngekko rumble.cpp); FzgxProbe.cpp OverridePad's text (FZGX_PAD, the
 *                        recorded pad for tests); the launcher's StandardLayouts.FirstStart when the user folder has no
 *                        settings
 *   app_input_map.c      the mapping: GCPadNew.ini [GCPadN] (ControllerSettings.cs's keys) applied to the devices
 *   app_input_adapter.c  the GameCube adapter over SDL's hidapi (SDL_hid_*, the SDL aurora-present carries): the scan
 *                        every half second (the launcher's hand-off: its controller helper lets go as a game starts,
 *                        ControllerHelper.HoldForGame)
 *   app_input_names.c    the input names of each device kind, an input's state, the "press to set" capture
 *   app_input_expr.c     the mapping's expressions (app_input_expr.h); app_input_stick.c the stick and trigger maths
 *   app_pad_words.c      the controller's serial words, its origin, the SDK's unpacking (app_pad.c calls it)
 *   Written from SPEC-input.md and the measured vectors (vectors/input, checked by vectors/input/check.sh).
 *
 * Agents' runs set SDL_JOYSTICK_HIDAPI_GAMECUBE=0: then neither SDL nor this module opens the GameCube adapter.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_INPUT_H
#define APP_INPUT_H
#include <stddef.h>
#include <stdint.h>

/* a controller's status: its buttons, sticks 0..255 with 0x80 the centre, triggers and analog A/B 0..255 */
typedef struct app_gcpad {
    uint16_t button;                 /* APP_PAD_* */
    uint8_t stick_x, stick_y, substick_x, substick_y;
    uint8_t trigger_l, trigger_r, analog_a, analog_b;
    int connected;
    /* Piconet's analog accelerator (GCPadNew.ini Piconet/Accelerator, the Alternative layout): the amount 0..100 for
     * the game's control record (app_pad.c app_pad_throttle); has_throttle 0: none mapped */
    uint8_t has_throttle, throttle;
} app_gcpad;

#define APP_PAD_LEFT 0x0001u
#define APP_PAD_RIGHT 0x0002u
#define APP_PAD_DOWN 0x0004u
#define APP_PAD_UP 0x0008u
#define APP_PAD_Z 0x0010u
#define APP_PAD_R 0x0020u
#define APP_PAD_L 0x0040u
#define APP_PAD_USE_ORIGIN 0x0080u
#define APP_PAD_A 0x0100u
#define APP_PAD_B 0x0200u
#define APP_PAD_X 0x0400u
#define APP_PAD_Y 0x0800u
#define APP_PAD_START 0x1000u
#define APP_PAD_GET_ORIGIN 0x2000u
#define APP_PAD_ERR_STATUS 0x8000u

/* the port kinds of Dolphin.ini SIDeviceN (the launcher's PortSettings numbers) */
#define APP_PORT_NONE 0
#define APP_PORT_CONTROLLER 6
#define APP_PORT_ADAPTER 12

/* --user-dir DIR: the launcher's user folder for this game (DIR/Config/Dolphin.ini, DIR/Config/GCPadNew.ini, the card
 * folder DIR/GC/USA/Card A). NULL: none (a test's start): port 1 as the launcher's first start gives it. */
void app_input_set_user_folder(const char *dir);
const char *app_input_user_folder(void);
/* The card folder of slot A (Dolphin.ini [Core] GCIFolderAPathOverride, else DIR/GC/USA/Card A), "" without a user
 * folder: the core reads the player's controller options there (Host::CardFolder) */
const char *app_input_card_folder(void);

/* Once a frame, from the PAD read (or the menu when no PAD read came): SDL's devices, the adapter's payloads, the
 * tests' scripts. Idempotent within a frame. */
void app_input_poll(void);
/* (render1-a3r4) the input's start and SDL's gamepads once, before the first picture (gfx_config.before_start) */
void app_input_start(void);
/* The port's status as the serial device has it (port 0..3) */
void app_input_pad(int port, app_gcpad *out);
/* The port's status with the standard buttons (README.md "Menus keep the standard buttons"): an SDL gamepad on a layout
 * other than its Default read with the Default's controls; any other port as app_input_pad */
void app_input_pad_standard(int port, app_gcpad *out);
/* The port's kind (APP_PORT_*) */
int app_input_port_kind(int port);
/* a keyboard key's DirectInput code (DIK_*) by its name in the keyboard's bindings ("RETURN", "T", "SLASH"); 0 none */
int app_input_key_code(const char *name);
/* 1 when the port is a controller whose device is the program window's keyboard */
int app_input_port_keyboard(int port);
/* The motor command the game sent a port (the SI's CMD_WRITE parameter: 0 stop, 1 rumble, 2 stop hard), held still
 * while the core's RumbleAllowed says no */
void app_input_motor(int port, uint32_t command);
/* Once a field: every motor stopped once when RumbleAllowed turns to no (rumble.cpp RumbleField) */
void app_input_field(void);
/* The menu's held buttons (MENU_BTN_*): every connected SDL gamepad with its standard buttons, a port's or not, the
 * ports' other pads (the keyboard port's mapping, the adapter's) (D-pad or stick up/down, A or Start choose, B back) and
 * the program window's keys */
/* (app_padowner.c's alone, THE OWNER CHECK's FAILURE from any other caller): the pads' buttons (the return), the bits
 * their sticks and the keyboard port's D-pad across give (*sticks), the window's keys (*keys); down[0] the pads' buttons
 * and down[1] the window's keys held whatever a covered page lets through (the owner follows each hold on them) */
uint32_t app_input_menu_sources(uint32_t *sticks, uint32_t *keys, uint32_t down[2]);
/* Set once a frame before app_input_menu_sources (app_padowner.c): 1 online (the Online pages, Quick Play, the lobby, the
 * custom lobbies, a race of the lobby raced or watched): the menus read only the SDL gamepads a port has, never
 * another pad; 0 offline: any pad works the menus */
void app_input_menu_ports_only(int on);
/* Solo and Practice, once a frame: port 1's device missing, the first press of another SDL gamepad takes port 1 (its
 * old port off); that device's kind (menu_ctl.h MCTL_*), or -1 */
int app_input_take_port1(void);
/* ---- Options' CONTROLLER page: the four ports as the launcher's Controller page sets them (README.md "Input",
 * "The Controller page"). Ports 0..3 (the page shows 1..4). What a call reads is the user folder's files
 * (Config/Dolphin.ini [Core] SIDeviceN, Config/GCPadNew.ini [GCPadN]), or with no controller settings at all
 * (no GCPadNew.ini) what the launcher's first start gives port 1. Every write is ControllerFiles.Write's: the
 * port's lines the page knows set, every other line of the file kept, written beside and moved over (Config/ made
 * when missing), the first start's port 1 written first when there are no controller settings at all; the ports are
 * read again at the next poll; each write is said in the log. A write returns 0, or -1 (refused, or not saved). ---- */
/* SIDeviceN as the files say: APP_PORT_NONE / _CONTROLLER / _ADAPTER, or another number (a kind the page does not
 * offer: "Other", kept as it is) */
int app_input_port_setting(int port);
/* The page's kind choice (APP_PORT_NONE / _CONTROLLER / _ADAPTER; -1 for any other). A port made a controller that
 * names no device gets the first gamepad no other controller port uses, with its standard layout (OnKindIndexChanged;
 * with none free it is a controller with no device, which the game reads with Dolphin's default mapping on the
 * keyboard). A port made off or the adapter's keeps its [GCPadN] for the day it is a controller again. The same kind
 * again writes nothing. */
int app_input_set_port_kind(int port, int kind);
/* The port's Device as the files name it ("SDL/0/Name", "DInput/0/Keyboard Mouse"; "" none): valid until the next
 * write. Its label as the page's device list shows it: the device's Label when plugged in, else "NAME (not plugged
 * in)", "" none. */
const char *app_input_port_device(int port);
const char *app_input_port_device_label(int port, char *out, size_t size);
/* What the game reads on the port now: a controller's device is there (its mapping's status), or a controller is in
 * that channel of the adapter */
int app_input_port_connected(int port);
/* 1 while the device of that id ("SDL/0/Name") is plugged in: a pad the player had, still there (app_pause.c: a drop) */
int app_input_device_plugged(const char *id);
/* The i-th device the page offers (ControllerDevice.Offered: the keyboard and SDL's, a GameCube controller SDL shows
 * from the adapter left out; gamepads first, then the keyboard, then sticks and wheels): its id, its Label ("Keyboard",
 * the pad's name, "NAME (SDL)" for a device SDL has no layout for), SDL knows its layout, it has a motor. 0 past the
 * end. Any pointer may be NULL. */
int app_input_offered_device(int i, char *id, size_t id_size, char *label, size_t label_size, int *gamepad, int *rumble);
/* The page's device choice on a controller port (OnSelectedDeviceChanged): another controller of the same make keeps
 * the mapping; any other device gets its standard layout, or with none (a stick, a wheel) an empty table. -1 unless the
 * port is a controller and the device is plugged in and offered; the same device again writes nothing. */
int app_input_set_port_device(int port, const char *id);
/* The GameCube adapter's port (0..3) a game port set to the adapter reads (Dolphin.ini [Core] PiconetAdapterPortN, the
 * same number when not set), -1 the port is not the adapter's. Setting one: the game port becomes the adapter's on that
 * port, and any other game port that read it is turned off (two never share one); 0, or -1. The next: an adapter port
 * no other game port reads, from the port's own number (a port not yet the adapter's) or after the one it reads. */
int app_input_port_adapter_chan(int port);
int app_input_set_port_adapter(int port, int chan);
int app_input_next_port_adapter(int port);
/* "Reset": the port's device's standard layout (its dead zones kept). -1 unless a controller port whose device is
 * plugged in and has one. */
int app_input_reset_port(int port);
/* What the page says of the layout (ControllerWords.Layout): "Standard", "Your own layout", "No standard layout", or ""
 * (not a controller, or its device not plugged in) */
const char *app_input_port_layout(int port);
/* The dead zones in percent, "Main Stick/Dead Zone" (cstick 0) and "C-Stick/Dead Zone" (1), 0..50 (0: no line);
 * set only on a controller port */
int app_input_dead_zone(int port, int cstick);
int app_input_set_dead_zone(int port, int cstick, int percent);
/* The input a control (its key, "Buttons/A") is set to as the page shows it (PadControls.Plain: one quoted name
 * without its quotes); "" not set */
const char *app_input_control_text(int port, const char *key, char *out, size_t size);
/* The capture ("press to set"): the device a capture on the port listens on (NULL: the port is no controller; a port
 * naming no device: Dolphin's default device, the keyboard); a capture started (-1: none possible: the device not
 * plugged in, or no user folder); its poll (1 found, the expression in expr; -1 over with none: 5 s, the device gone,
 * or Esc / Alt / the Windows key, which are no choice; 0 waiting); a control's key bound to an expression on a
 * controller port (for L and R their -Analog key too), written as the page writes it (0, or -1). */
const char *app_input_capture_device_of(int port);
int app_input_capture_start_port(int port);
int app_input_capture_poll(char *expr, size_t size);
int app_input_bind_port(int port, const char *key, const char *expr);
/* (port 1's, as M1's BUTTONS row calls them) */
const char *app_input_capture_device(void);
int app_input_capture_start(void);
int app_input_bind(const char *key, const char *expr);
/* "Test rumble" is offered (CanRumble): the adapter's port, or a controller whose device is plugged in, has a motor and
 * has Rumble/Motor mapped. The test: the port's motor on for 400 ms (the mapped device's Rumble/Motor, or the adapter's
 * channel as AdapterRumbleN allows), outside RumbleAllowed's hold, stopped by the module's own poll */
int app_input_can_rumble(int port);
void app_input_rumble_test(int port);
/* A port's own settings (the Advanced page, and the GameCube page's Rumble; README.md "The Advanced page"), in whole
 * numbers: INNER and CSTICK_INNER the dead zones 0..50 %; OUTER full past 50..100 % (100: none); CURVE and ACCEL_CURVE
 * 0 Linear, 1 Smooth, 2 Sharp (the analog accelerator's only when one is mapped); SLIDE_AT the triggers' threshold
 * 5..100 % (Dolphin's 90 when not set); RUMBLE 0 off, 1 on (a controller with a motor: Rumble/Motor mapped or empty;
 * the adapter's port: AdapterRumbleN); RUMBLE_STRENGTH 10..100 % (a controller's Rumble/Motor/Range; the GameCube
 * controller's motor has none). app_input_tune: the value now, -1 not on this port. Set: 0, or -1. Reset: every one of
 * them its default (rumble on at 100 %). */
enum { APP_TUNE_INNER, APP_TUNE_OUTER, APP_TUNE_CURVE, APP_TUNE_CSTICK_INNER, APP_TUNE_SLIDE_AT, APP_TUNE_ACCEL_CURVE,
       APP_TUNE_RUMBLE, APP_TUNE_RUMBLE_STRENGTH, APP_TUNE_KINDS };
int app_input_tune(int port, int which);
int app_input_set_tune(int port, int which, int value);
int app_input_reset_tune(int port);
/* The adapter's line for an adapter port, the launcher's words (AdapterText into text, AdapterValue into value):
 * 1 ready (the page's green dot), -1 a problem (red), 0 otherwise (amber; also "" "" for a port not the adapter's) */
int app_input_adapter_line(int port, char *text, size_t text_size, char *value, size_t value_size);

/* The button glyphs (menu/menu_glyph.h): the menu's glyphs follow the device last touched, through its mapping
 * (app_input.c "the glyphs"); called once the menu starts */
void app_input_glyphs_on(void);
/* Options > CONTROLLERS (menu/menu_ctl.h): the program's answers set (app_input_ctl.inc); called once the menu starts */
void app_input_ctl_on(void);
/* the port's device kind (menu_ctl.h MCTL_*): the one function every page that shows a controller asks */
int app_input_port_device_kind(int port);

/* At the end: the motors stopped, the adapter closed, the counts said */
void app_input_end(void);

/* The pointer (the menu's draw layer, menu_gx_hit): once a frame, from the same poll as the buttons. x, y in EFB pixels
 * (the window's point through the picture's rectangle, the bars left out: menu_gx_efb_width/height); valid 0 outside
 * the picture or with no window in front. held, pressed, released: bit 0 left, 1 right, 2 middle; pressed and released
 * keep clicks between two frames. wheel: turns since the last call. source 0 the mouse, 1 the analog cursor a pad's
 * C-stick moves (no buttons of its own: the pad's A is the menu's OK). */
typedef struct {
    int valid;
    float x, y;
    int held, pressed, released;
    float wheel;
    int source;
} app_pointer;
void app_input_pointer(app_pointer *out);

/* The system pointer's look (Piconet's cursor set, app/cursors, embedded at build time: app_cursor.c; the window
 * shows it, app_window.c). Grouped by the screens that use them; README.md "The pointer" says which is for what. */
enum app_cursor {
    APP_CURSOR_NONE = 0, APP_CURSOR_POINTER = 1,          /* app_input_pointer_wanted's 0 and 1 as before */
    /* everywhere (menus, Garage) */
    APP_CURSOR_ACTIVE, APP_CURSOR_TEXT, APP_CURSOR_NOT_ALLOWED, APP_CURSOR_BUSY,
    APP_CURSOR_GRAB, APP_CURSOR_GRABBING,
    /* Garage: the emblem editor and the parts on the stand */
    APP_CURSOR_CROSS, APP_CURSOR_EYEDROPPER, APP_CURSOR_ROTATE,
    APP_CURSOR_SCALE_EW, APP_CURSOR_SCALE_NS, APP_CURSOR_SCALE_NWSE, APP_CURSOR_SCALE_NESW,
    /* both editors */
    APP_CURSOR_ZOOM_IN, APP_CURSOR_ZOOM_OUT, APP_CURSOR_ORBIT,
    /* the track editor */
    APP_CURSOR_CROSS_TICKS, APP_CURSOR_ADD_POINT, APP_CURSOR_REMOVE_POINT,
    APP_CURSOR_MOVE_AXIS_X, APP_CURSOR_MOVE_AXIS_Y, APP_CURSOR_MOVE_HEIGHT, APP_CURSOR_CURVE_HANDLE,
    APP_CURSOR_PAN, APP_CURSOR_SELECT_BOX, APP_CURSOR_SELECT_ADD, APP_CURSOR_SELECT_REMOVE,
    APP_CURSOR_SNAP, APP_CURSOR_MEASURE,
    /* the replay editor and the spectator */
    APP_CURSOR_SCRUB, APP_CURSOR_TRIM_IN, APP_CURSOR_TRIM_OUT, APP_CURSOR_SPLIT, APP_CURSOR_KEYFRAME_ADD,
    APP_CURSOR_TARGET_PICK, APP_CURSOR_SPEED_DRAG, APP_CURSOR_BOOKMARK, APP_CURSOR_SLIP,
    APP_CURSOR_FREE_CAM,   /* no system pointer: hidden (the game is to draw the centre reticle, cursors/set/free_cam_*) */
    APP_CURSOR_COUNT
};

/* A screen takes the pointer: `kind` (enum app_cursor) other than APP_CURSOR_NONE (the Garage, the editors). It shows
 * that kind and is not hidden at rest, and the clicks are the screen's (not passed on to the F1 panel). With
 * APP_CURSOR_NONE (0) no screen takes it, as in a race and over the menu's demo race: the pointer shows on a move and
 * hides once it has rested over the picture for 2 s (the recomp's rule, fzgx::strip::Pointer), back at its next move
 * or press. While the pad's analog cursor is the pointer (app_pointer source 1) the system pointer is hidden: it is
 * not where the pointer is. Said when it changes or every frame alike (a change shows at once; the same kind again
 * costs nothing). */
void app_input_pointer_wanted(int kind);
/* This frame's look under the pointer (enum app_cursor), asked each frame by the screen under it (the menu from its
 * hit regions: pointer_active over a row): it holds until the next frame's ask, and with none falls back to the kind
 * taken (app_input_pointer_wanted), else APP_CURSOR_POINTER. It does not take the pointer: the rest rule still holds. */
void app_input_pointer_kind(int kind);

/* The driver's pads (app_driver.c; PROTOCOL.md pad.plug, pad.unplug, pad): SDL virtual gamepads plugged in, set and
 * unplugged while the program runs, on the game's thread at the driver's place in the frame; the next poll gives SDL
 * what is held (app_input.c driver_pads_frame). PAD 0..3. Plug: TYPE xbox, playstation, switch, gamecube or steam (that
 * maker's ids: SDL gives the pad that type), the pad's name as SDL lists it; a pad asked before SDL's gamepads start is
 * plugged in at the first poll that has them (attached then). Set: the buttons (SDL_GamepadButton bits, when SET_BUTTONS)
 * and each axis whose bit is in AXES_GIVEN (lx ly rx ry -1..1 as SDL's: x right +, y down +; lt rt 0..1); a pad not
 * plugged is not set */
const char *app_input_driver_plug(int pad, const char *type);
int app_input_driver_attached(int pad);
int app_input_driver_plugged(int pad);
void app_input_driver_unplug(int pad);
void app_input_driver_set(int pad, int set_buttons, uint32_t buttons, uint32_t axes_given, const float axes[6]);

#endif
