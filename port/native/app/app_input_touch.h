/* app_input_touch.h: the on-screen pad and tilt steering (L-ANDROID.5, L-ANDROID.6; handbook/app.md "Touch and tilt").
 * Pure: finger positions and the gravity vector in, an SDL gamepad's state out (axes -32768..32767, buttons by SDL's
 * gamepad button numbers). app_input.c feeds that state to a virtual gamepad ("Piconet Touch"), which the port maps
 * with its ordinary mapping: the game sees ordinary pad input and only the pad's bytes enter a race or a replay, so a
 * race with touch or tilt is as exact as any other, on every host. The rules use + - * / and sqrt only, every result
 * rounded to an integer: the same on x86-64 and AArch64 (vectors/touch, CI on both).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_INPUT_TOUCH_H
#define APP_INPUT_TOUCH_H
#include <stdint.h>

/* the virtual gamepad's controls: SDL3's SDL_GamepadAxis and SDL_GamepadButton numbers (SDL_gamepad.h) */
enum { APP_TOUCH_AXIS_LEFTX, APP_TOUCH_AXIS_LEFTY, APP_TOUCH_AXIS_RIGHTX, APP_TOUCH_AXIS_RIGHTY,
       APP_TOUCH_AXIS_TRIGGER_L, APP_TOUCH_AXIS_TRIGGER_R, APP_TOUCH_AXES };
#define APP_TOUCH_BTN_SOUTH 0u     /* the pad's A (the gamepad layout: Buttons/A = `Button A`) */
#define APP_TOUCH_BTN_EAST 1u      /* B */
#define APP_TOUCH_BTN_WEST 2u      /* X */
#define APP_TOUCH_BTN_NORTH 3u     /* Y */
#define APP_TOUCH_BTN_START 6u     /* Start */
#define APP_TOUCH_BTN_RSHOULDER 10u   /* Z (Buttons/Z = `Shoulder R`) */

typedef struct app_touch_finger {
    uint64_t id;    /* SDL's finger id: the same finger from down to up */
    float x, y;     /* 0..1 of the window, y down */
} app_touch_finger;

/* the pad as drawn (window coordinates: x 0..aspect, y 0..1, both in window heights, so circles stay round) */
typedef struct app_touch_zone { float x, y, r; } app_touch_zone;
typedef struct app_touch_layout {
    float stick_radius;        /* a finger this far from where it went down is the stick at its end (default 0.12) */
    float stick_area;          /* the stick takes a finger going down left of this fraction of the width (0.45) */
    float shoulder_height;     /* L and R: the top band of the left and right side (0.22 of the height) */
    app_touch_zone a, b, x, y, z, start;   /* x measured from the right edge for a..z, from the middle for start */
} app_touch_layout;
void app_touch_layout_default(app_touch_layout *l);

/* what the pad remembers between frames: the stick's finger and where it went down */
typedef struct app_touch_state {
    uint64_t stick_id;
    int stick_on;
    float stick_x0, stick_y0;   /* window heights */
} app_touch_state;

/* the gamepad's state from this frame's fingers. aspect: the window's width / height. */
typedef struct app_touch_out {
    int16_t axis[APP_TOUCH_AXES];
    uint32_t buttons;           /* 1 << APP_TOUCH_BTN_* */
} app_touch_out;
void app_touch_step(app_touch_state *s, const app_touch_layout *l, float aspect, const app_touch_finger *f, int n,
                    app_touch_out *out);

/* ---- tilt steering: the gravity vector in the window's own axes (x right, y down; m/s^2) -> the stick's x ----
 * s = gx / |(gx, gy)| is the sine of the tilt in the window's plane; s - centre is steered on, with a dead zone and a
 * range in whole degrees (their sines from a table: no libm). Smoothing: s_f += (s - s_f) * smooth a frame. Flat
 * (|(gx, gy)| under 2 m/s^2): the last value fades to 0. */
typedef struct app_tilt_cfg {
    int range_deg;      /* tilt for full lock, 5..90 (default 30) */
    int dead_deg;       /* 0..range-1 (default 3) */
    float smooth;       /* 0 < smooth <= 1 (default 0.35; 1: none) */
    int invert;         /* 1: the other way round */
} app_tilt_cfg;
typedef struct app_tilt_state {
    float centre;       /* the sine taken as straight (app_tilt_calibrate) */
    float s_f;          /* the smoothed sine */
    int primed;
} app_tilt_state;
void app_tilt_defaults(app_tilt_cfg *c);
/* the sine of whole degrees 0..90 (rounded to single from the exact value) */
float app_tilt_sine(int deg);
/* straight is the device's tilt now */
void app_tilt_calibrate(app_tilt_state *t, float gx, float gy);
/* the stick's x (-32768..32767 as SDL's axis; 0 straight) */
int16_t app_tilt_step(app_tilt_state *t, const app_tilt_cfg *c, float gx, float gy);

/* ---- the menus by touch (L-ANDROID.4): a finger dragged up or down scrolls, as the mouse's wheel ----
 * SDL makes a tap the left button's press and release (SDL_HINT_TOUCH_MOUSE_EVENTS), so taps need nothing here. A
 * finger that moves more than APP_TOUCH_DRAG_START of the height from where it went down is a drag: from then on each
 * APP_TOUCH_NOTCH of the height it moves is one notch of the wheel (down: +, the list follows the finger), and the
 * press it began with is no click (app_window_sdl.c drops its release). One finger at a time: the first one down. */
#define APP_TOUCH_DRAG_START 0.03f
#define APP_TOUCH_NOTCH 0.06f
typedef struct app_touch_scroll {
    uint64_t id;
    int down, dragging;
    float y0, y_used;   /* where it went down; how far the notches given so far took it */
} app_touch_scroll;
enum { APP_TOUCH_EV_DOWN, APP_TOUCH_EV_MOVE, APP_TOUCH_EV_UP };
/* one finger event (y: 0..1 of the window); *notches: the wheel's notches it gives (whole); returns 1 at the moment a
 * drag starts (the press is no click then) */
int app_touch_scroll_step(app_touch_scroll *s, int ev, uint64_t id, float y, int *notches);

/* ---- the program's side (app_input_touch_sdl.c): SDL's touch screens and accelerometer -> the virtual gamepad ----
 * Options > GAME "Touch pad" (settings.json touchPad: on by default on Android, off elsewhere) and "Tilt steering"
 * (tiltSteering, off by default; tiltRange and tiltDeadZone in whole degrees, default 30 and 3). The pad "Piconet
 * Touch" is plugged while either is on and the device has a touch screen; tilt steers its stick's x while no finger
 * holds the on-screen stick. Each row shows only when the device has what it needs. */
void app_input_touch_set(int touch_on, int tilt_on, int tilt_range, int tilt_dead);
int app_input_touch_available(void);   /* SDL knows a touch screen */
int app_input_tilt_available(void);    /* SDL knows an accelerometer */
void app_input_tilt_recentre(void);    /* the device's tilt now is straight (also each time tilt turns on) */
/* the on-screen pad's look for the overlay this frame: 0 when it is not shown; held: 1 << APP_TOUCH_BTN_* pressed,
 * stick: the stick's finger down (x0, y0 where it went down, x, y where it is, in window fractions) */
int app_input_touch_overlay(app_touch_layout *l, uint32_t *held, int *stick, float st[4]);
#endif
