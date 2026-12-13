/* app_input_touch_sdl.c: the touch pad and tilt steering on SDL (app_input_touch.h; handbook/app.md "Touch and tilt").
 * Once a field (app_input.c poll_frame, after the test pads): SDL's fingers on every touch screen and the
 * accelerometer's gravity are turned into a gamepad's state by app_input_touch.c's rules, and that state is set on an
 * SDL virtual gamepad, "Piconet Touch", which the ports read and map like any other. Only the port's pad bytes enter a
 * race or a replay, as with any controller.
 * The accelerometer: SDL gives it in the device's own axes as held in its natural (portrait) orientation, x right and
 * y up, reading +g on the side that points up. The window's axes follow the display's orientation
 * (SDL_GetCurrentDisplayOrientation); gravity in them (x right, y down) is what app_tilt_step takes.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_input_int.h"
#include "app_input_touch.h"
#include <string.h>

extern int app_window_width, app_window_height;

#ifdef __ANDROID__
#define TOUCH_DEFAULT 1
#else
#define TOUCH_DEFAULT 0
#endif

static int s_touch_on = TOUCH_DEFAULT, s_tilt_on, s_recentre = 1;
static app_tilt_cfg s_tilt_cfg = {30, 3, 0.35f, 0};
static app_touch_layout s_layout;
static app_touch_state s_state;
static app_tilt_state s_tilt;
static app_touch_out s_out;
static SDL_JoystickID s_id;
static SDL_Joystick *s_joy;
static SDL_Sensor *s_accel;
static int s_accel_tried, s_shown;
static uint64_t s_frames_touched, s_frames_tilted;

static const app_input_sdl *fns(void) { return &app_input_sdl_fns; }
int app_input_touch_available(void)
{
    if (!app_input_sdl_on || !fns()->GetTouchDevices)
        return 0;
    int n = 0;
    SDL_TouchID *t = fns()->GetTouchDevices(&n);
    if (t)
        fns()->free(t);
    return n > 0;
}
int app_input_tilt_available(void)
{
    const app_input_sdl *f = fns();
    if (!app_input_sdl_on || !f->GetSensors || !f->GetSensorTypeForID || !f->OpenSensor || !f->GetSensorData)
        return 0;
    if (!f->WasInit(SDL_INIT_SENSOR) && !f->InitSubSystem(SDL_INIT_SENSOR))
        return 0;
    int n = 0, any = 0;
    SDL_SensorID *ids = f->GetSensors(&n);
    for (int i = 0; ids && i < n; i++)
        any |= f->GetSensorTypeForID(ids[i]) == SDL_SENSOR_ACCEL;
    if (ids)
        f->free(ids);
    return any;
}
void app_input_tilt_recentre(void) { s_recentre = 1; }
void app_input_touch_set(int touch_on, int tilt_on, int tilt_range, int tilt_dead)
{
    if (touch_on != s_touch_on || tilt_on != s_tilt_on)
        app_say("touch: the touch pad %s, tilt steering %s (range %d, dead zone %d degrees)", touch_on ? "on" : "off",
                tilt_on ? "on" : "off", tilt_range, tilt_dead);
    if (tilt_on && !s_tilt_on)
        s_recentre = 1;
    s_touch_on = touch_on != 0, s_tilt_on = tilt_on != 0;
    s_tilt_cfg.range_deg = tilt_range, s_tilt_cfg.dead_deg = tilt_dead;
}

static void plug(int on)
{
    const app_input_sdl *f = fns();
    if (on && !s_joy) {
        SDL_VirtualJoystickDesc d;
        memset(&d, 0, sizeof d);
        d.version = (Uint32)sizeof d;
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT;
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1u;
        d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1u;
        d.name = "Piconet Touch";
        s_id = f->AttachVirtualJoystick(&d);
        s_joy = s_id ? f->OpenJoystick(s_id) : NULL;
        if (!s_joy) {
            app_say("touch: the virtual pad could not be plugged: %s", f->GetError());
            if (s_id)
                f->DetachVirtualJoystick(s_id), s_id = 0;
            s_touch_on = 0, s_tilt_on = 0;   /* (once: the next setting's change tries again) */
            return;
        }
        app_say("touch: \"Piconet Touch\" plugged");
        memset(&s_state, 0, sizeof s_state);
    } else if (!on && s_joy) {
        f->CloseJoystick(s_joy), f->DetachVirtualJoystick(s_id);
        s_joy = NULL, s_id = 0;
        app_say("touch: \"Piconet Touch\" unplugged (%llu fields touched, %llu tilted)",
                (unsigned long long)s_frames_touched, (unsigned long long)s_frames_tilted);
    }
}

/* gravity in the window's axes (x right, y down) from the accelerometer's reading (device axes, natural orientation) */
static void window_gravity(const float a[3], float *gx, float *gy)
{
    const app_input_sdl *f = fns();
    SDL_DisplayOrientation o = SDL_ORIENTATION_LANDSCAPE;   /* (Android's manifest: landscape) */
    if (f->GetPrimaryDisplay && f->GetCurrentDisplayOrientation) {
        const SDL_DisplayOrientation k = f->GetCurrentDisplayOrientation(f->GetPrimaryDisplay());
        if (k != SDL_ORIENTATION_UNKNOWN)
            o = k;
    }
    switch (o) {
    case SDL_ORIENTATION_PORTRAIT: *gx = -a[0], *gy = a[1]; break;
    case SDL_ORIENTATION_PORTRAIT_FLIPPED: *gx = a[0], *gy = -a[1]; break;
    case SDL_ORIENTATION_LANDSCAPE_FLIPPED: *gx = -a[1], *gy = -a[0]; break;
    default: *gx = a[1], *gy = a[0]; break;   /* landscape: the device's right side up */
    }
}

static int read_tilt(int16_t *x)
{
    const app_input_sdl *f = fns();
    if (!s_accel && !s_accel_tried) {
        s_accel_tried = 1;
        if (app_input_tilt_available()) {
            int n = 0;
            SDL_SensorID *ids = f->GetSensors(&n);
            for (int i = 0; ids && i < n && !s_accel; i++)
                if (f->GetSensorTypeForID(ids[i]) == SDL_SENSOR_ACCEL)
                    s_accel = f->OpenSensor(ids[i]);
            if (ids)
                f->free(ids);
        }
        app_say("touch: %s", s_accel ? "the accelerometer opened" : "no accelerometer: tilt steers nothing");
    }
    float a[3];
    if (!s_accel || !f->GetSensorData(s_accel, a, 3))
        return 0;
    float gx, gy;
    window_gravity(a, &gx, &gy);
    if (s_recentre)
        app_tilt_calibrate(&s_tilt, gx, gy), s_recentre = 0;
    *x = app_tilt_step(&s_tilt, &s_tilt_cfg, gx, gy);
    return 1;
}

void app_input_touch_frame(int hidden)
{
    const app_input_sdl *f = fns();
    const int want = !hidden && (s_touch_on || s_tilt_on) && f->GetTouchFingers && app_input_touch_available();
    if (want != (s_joy != NULL))
        plug(want);
    if (!s_joy) {
        s_shown = 0;
        return;
    }
    app_touch_finger fing[16];
    int n = 0;
    if (s_touch_on) {
        int nt = 0;
        SDL_TouchID *t = f->GetTouchDevices(&nt);
        for (int d = 0; t && d < nt; d++) {
            int nf = 0;
            SDL_Finger **fs = f->GetTouchFingers(t[d], &nf);
            for (int i = 0; fs && i < nf && n < 16; i++)
                fing[n++] = (app_touch_finger){(uint64_t)fs[i]->id ^ (uint64_t)t[d] << 40, fs[i]->x, fs[i]->y};
            if (fs)
                f->free(fs);
        }
        if (t)
            f->free(t);
    }
    if (!s_layout.stick_radius)
        app_touch_layout_default(&s_layout);
    const float aspect = app_window_width > 0 && app_window_height > 0 ? (float)app_window_width / (float)app_window_height
                                                                       : 16.0f / 9.0f;
    int app_pause_in_background(void);   /* app_pause.c: the app away (L-ANDROID.7): no finger, no tilt */
    const int away = app_pause_in_background();
    if (away)
        n = 0;
    app_touch_step(&s_state, &s_layout, aspect, fing, n, &s_out);
    s_frames_touched += n > 0;
    int16_t tx;
    if (s_tilt_on && !away && !s_state.stick_on && read_tilt(&tx)) {
        s_out.axis[APP_TOUCH_AXIS_LEFTX] = tx;
        s_frames_tilted++;
    }
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
        f->SetJoystickVirtualButton(s_joy, b, (s_out.buttons >> b & 1) != 0);
    for (int a = 0; a < APP_TOUCH_AXES; a++)
        f->SetJoystickVirtualAxis(s_joy, a, s_out.axis[a]);
    s_shown = s_touch_on;
}

int app_input_touch_overlay(app_touch_layout *l, uint32_t *held, int *stick, float st[4])
{
    if (!s_shown)
        return 0;
    *l = s_layout;
    *held = s_out.buttons;
    *stick = s_state.stick_on;
    const float aspect = app_window_width > 0 && app_window_height > 0 ? (float)app_window_width / (float)app_window_height
                                                                       : 16.0f / 9.0f;
    st[0] = s_state.stick_x0 / aspect, st[1] = s_state.stick_y0;
    st[2] = st[0] + (float)s_out.axis[APP_TOUCH_AXIS_LEFTX] / 32767.0f * s_layout.stick_radius / aspect;
    st[3] = st[1] + (float)s_out.axis[APP_TOUCH_AXIS_LEFTY] / 32767.0f * s_layout.stick_radius;
    return 1;
}
