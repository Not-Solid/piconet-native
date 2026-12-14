/* app_pad.c: the controllers' part of the SDK (SI and PAD, main.dol) natively, over the input module (app_input.c).
 *
 * The game's PAD reads (_prolog's PADRead into its pads, fn_8000691C's reset check) get what the console's SDK would
 * make of what the recomp's serial device sends, so a pad reads alike in both:
 *   the device     the controller's two status words on the serial bus in the SDK's analog mode, and its origin
 *                  (app_pad_words.c, with the SDK's unpacking of them: SPEC-input.md "The serial words", "The origin")
 *   the SDK        the decomp's PADRead (src/dol/PADRead.c), SPEC2_MakeStatus (the analog mode's unpacking, minus 128,
 *                  the origin taken off with ClampS8/ClampU8), UpdateOrigin, PADClamp and ClampStick (the clamp
 *                  region lbl_8008FF40, main.dol's own data), PADControlMotor (CMD_WRITE: 0x40, the analog mode, the
 *                  motor command); the analog mode is the SDK's word lbl_801A64BC (0x300 by PADInit's default)
 *   rumble         SISetCommand/SITransferCommands carry the motor command to the input module (CMD_WRITE's
 *                  parameter: 0 stop, 1 rumble, 2 stop hard), as SendCommand does: PADControlMotor and
 *                  PADControlAllMotors (fn_8001D32C, the results' stop) alike
 * A race's inputs come from the input ring (sim_seat.c): the local seat's record is the one the game makes from these
 * reads (.bss 0xA88), captured outside a session with the slot's delay, as the recomp's image does.
 * PADStatus, 12 bytes (the SDK's, decomp main_rel/_prolog.c Sig_fn_8001CF80_PADStatus): buttons u16 (bytes 0-1), stick
 * x, y (2, 3), c-stick x, y (4, 5) s8, L, R analog (6, 7), A, B analog (8, 9) u8, err s8 (10: PAD_ERR_*, the game's
 * own test of a port), padding (11: written 0, read by nobody).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_rt.h"
#include "app_races.h"
#include "app_input.h"
#include "app_mirror.h"
#include "app_pad_words.h"
#include "sim_image.h"
#include "sim_arena.h"   /* sim_on_worker */

#define PAD_ERR_NONE 0
#define PAD_ERR_NO_CONTROLLER (-1)
#define PAD_ERR_TRANSFER (-3)
#define PAD_ERR 10                   /* PADStatus.err's byte (byte 11 is padding) */
/* An error read, as the SDK's PADRead writes it (src/dol/PADRead.c): bytes 0-9 cleared, err, the padding 0 (a dropped
 * pad's last read is not kept) */
static void pad_error(uint8_t *out, int err)
{
    memset(out, 0, 12);
    out[PAD_ERR] = (uint8_t)err;
}
#define SI_GC_CONTROLLER 0x09000000u
#define SI_ERROR_NO_RESPONSE 0x08u
#define ANALOG_MODE 0x801A64BCu      /* the SDK's AnalogMode (PADSetAnalogMode: mode << 8) */
#define CLAMP_REGION 0x8008FF40u     /* PADClamp's ClampRegion */

static struct {
    app_pad_sdk sdk;           /* the device's origin and the SDK's (lbl_8015D0C0, as UpdateOrigin leaves it) */
    uint16_t mine;             /* buttons whose press is the game's: made while the game had them (app_padowner.c) */
    uint16_t down;             /* the buttons down at the last read */
    int layout;                /* the last read was the port's layout's (racing), not the standard buttons' */
    int racing;                /* the last read raced (its layout's), 0 after a read that was not the game's: app_pad_racing */
    int stood;                 /* the race stands for its pause, the pad away from it (ours) or the game's own pause */
    int counting;              /* a race's countdown was seen and its GO not yet (app_pad_status) */
} s_pad[4];
#define PAD_BUTTONS 0x1F7Fu          /* the buttons alone (no PAD_USE_ORIGIN, PAD_GET_ORIGIN) */
#include "app_padowner.h"   /* ONE OWNER OF THE PAD: what the game takes of each port */

static uint32_t analog_mode(void) { return app_pad_analog_mode(app_r32(ANALOG_MODE)); }

/* UpdateOrigin: the device's origin as the SDK keeps it (app_pad_words.c) */
static void update_origin(int chan) { app_pad_update_origin(&s_pad[chan].sdk, analog_mode()); }

int app_pad_connected(int port)
{
    /* (a worker's thread, sim_arena.h sim_on_worker: the controller ports are the console's, the game thread's; a step
     * there finds what a background race finds, port 1 connected and at rest. The game's rumble task asks in a step) */
    if (sim_on_worker || app_race_background)   /* (and a background race's: a view's runner never polls the pads) */
        return port == 0;
    app_gcpad g;
    app_input_pad(port, &g);
    return g.connected;
}

static void clamp_stick(int8_t *px, int8_t *py, int max, int xy, int min);   /* ClampStick (below) */

/* PADRead for one channel: out the SDK's PADStatus, big-endian */
/* One press of port 0's buttons for the game's next read, whoever has the pad (app_pause.c: its START, the core's
 * practice pause and resume; the window's Esc in a practice race), let go at the read after */
static SIM_INST uint16_t s_press;
/* The drive's rewind (app_step.c drive_rewind, port/native/menu/README.md "Rewinding the drive"): while the player drives
 * the menu's demo, or a practice runs, port 0's C-stick is the rewind's (across), the save's (up) and the load's (down),
 * kept here, and the game reads it centred. The stock game reads no C-stick in the race with its default controls (runs
 * with it held across, up and down: every picture and record the same; menu/README.md "Save states in the drive"), but
 * its controller screen can give the C-stick's axes a control (fn_1_1DF0): the rewind wins while driving, and the game's
 * own use of it comes back with the seat. Whose the C-stick is: the pad's owner's (app_padowner.c: the rewind's in the drive
 * and a practice). */
static SIM_INST int8_t s_drive_c_stick, s_drive_c_stick_y;
int app_pad_drive_c_stick(void) { return s_drive_c_stick; }
int app_pad_drive_c_stick_y(void) { return s_drive_c_stick_y; }
/* port 0's buttons at its last read, for the C-stick's rewind (A resumes, L and R step): the game's own record of its
 * pad is the shown moment's while the picture stands */
static SIM_INST uint16_t s_rewind_buttons;
uint16_t app_pad_rewind_buttons(void) { return s_rewind_buttons; }
void app_pad_press(uint16_t buttons) { s_press |= buttons; }

/* The analog accelerator the game's last pad read took on each port (README.md "Input", "The analog accelerator"):
 * 0..100, or 0xFF none (no Piconet/Accelerator mapped, the pad not the game's, a background race). The input layer's
 * site after fn_1_21E4 (app-sites.tsv) puts it in the port's control record as the accelerator when it is more than
 * the record's own: the record is what the race, its replays and the online inputs carry. */
static SIM_INST uint8_t s_throttle[4] = {0xFF, 0xFF, 0xFF, 0xFF};
int app_pad_throttle(int port) { return port >= 0 && port < 4 && s_throttle[port] != 0xFF ? s_throttle[port] : -1; }

/* Layouts change racing only (owner 2026-11-16): a port's layout (Alternative, Custom) is read while the race is being
 * driven, and the standard buttons (its Default's: app_input_pad_standard) everywhere else, the game's own menus
 * included (its pause, results and screens; ours read them always, app_input_menu_sources). Driven: MD_GAME (.bss
 * 0x960 2), the phase the countdown (0x28) or the race (0x29) (.bss 0x3C2A, fn_1_3F0C8), and not paused (fn_1_3EFA8).
 * The game's state alone decides it, at the read (fn_1_3308's pad read, the frame's first step), so the record each
 * read makes is what the race, its replays and online carry, as before. A port on its Default reads the same either
 * way: nothing changes for it. The menu's race driven (X on the main page, the lobby's waiting race) is the game's race
 * phase too: it reads the layout (checked: tests/bugs/test_drive_game_controls.py, A and B swapped).
 * A replay that plays is watched, not driven: its controls (the core's spectator controls read this pad: A pauses, the
 * stick scrubs, the D-pad picks the racer and the camera) are on the standard buttons like any screen of ours, whatever
 * the port's racing layout (before 2026-11-17 an Alternative layout's throttle trigger was the viewer's A). And the
 * window's keyboard is the viewer's own keys there (app_replays.c app_replays_key: Space, the arrows, Home, End ...), so
 * a port whose device is that keyboard reads at rest: an arrow is five seconds, not the stick's scrub as well.
 * RACE_DRIVEN 1: driven; RACE_STOOD 2: the race in the game's own pause (Time Attack's, Grand Prix's), which comes back
 * to the race (app_pad_status's resume); 0 neither. */
enum { RACE_NONE, RACE_DRIVEN, RACE_STOOD };
int app_core_playback(void);   /* app_core.cpp: the core plays a replay */
static int race_state(void)
{
    if (app_core_playback())
        return RACE_NONE;
    if ((int16_t)app_r16(SIM_BSS(0x960)) != 2)
        return RACE_NONE;
    const int16_t phase = (int16_t)app_r16(SIM_PHASE);
    if (phase != 0x28 && phase != 0x29)
        return RACE_NONE;
    return ((int32_t(*)(void))sim_fn_host(SIM_TEXT(0x3EFA8)))() == 0 ? RACE_DRIVEN : RACE_STOOD;
}

/* The one answer to "is port PORT's pad racing now" (its last read was the race's, through the port's racing layout):
 * app_input.c reads the drive's and the pause menu's own controls of a racing port (START, the D-pad's course) through
 * the same layout as the race, so one press is one control for the race and for them (a layout's control on the pad's
 * Start or D-pad is the race's alone) */
int app_pad_racing(int port) { return port >= 0 && port < 4 && s_pad[port].racing; }

/* A pause never changes the race (owner rule): the controls held as the race comes back from its pause are the race's
 * from its first step, as a console's level read of a held button gives them (the game reads its pad every frame
 * through its own pause). Without this a button pressed in the pause menu and held on (A on CONTINUE, then held to
 * accelerate) was a press "made under another owner": unread until let go (a player's report on 0.7.33, "if you hold
 * the A button before the pause countdown is finished, it will not buffer the A press input"); and in the game's own
 * pause the layout's switch back dropped a held button only the racing layout reads. The pause's own controls keep the
 * rule (a new press only): START (the core pauses again on its edge) and the D-pad (the pause menu's rows and timeline;
 * a practice's save and load, the race's view keys, by their edges). */
#define RESUME_HELD 0x0F70u   /* A B X Y, Z, R, L (not START, not the D-pad) */

void app_pad_status(int port, uint8_t out[12])
{
    memset(out, 0, 12);
    s_throttle[port] = 0xFF;
    app_gcpad g, other;   /* the read's mapping, and the other one (layout or standard buttons) */
    app_pad_route route;   /* ONE OWNER OF THE PAD: what the game (or the spectator) takes of this port now */
    app_pad_owner_game(port, &route);
    const int race = route.reads && route.owner == PO_GAME ? race_state() : RACE_NONE;
    const int layout = race == RACE_DRIVEN;
    /* GO: the controls held as the countdown ends are the race's from its first step, as a console's level read gives
     * them (the fork's owner, 2026-12-13: "if I hold A before the race begins there is no acceleration; I have to press
     * it again once it runs"): a button held since before the game had it (the press that started the race, one made
     * while the menu still covered the countdown) stayed unread until let go. The same rule as a pause's end, below. */
    int go = 0;
    {
        const int16_t ph = !app_core_playback() && (int16_t)app_r16(SIM_BSS(0x960)) == 2 ? (int16_t)app_r16(SIM_PHASE) : 0;
        if (ph == 0x28)
            s_pad[port].counting = 1;
        else if (ph != 0x29)
            s_pad[port].counting = 0;
        if (ph == 0x29 && s_pad[port].counting && layout && route.reads)
            go = 1, s_pad[port].counting = 0;
    }
    if (route.paused || race == RACE_STOOD)
        s_pad[port].stood = 1;   /* (the race stands for its pause: the controls still held come back with it) */
    else if (!layout)
        s_pad[port].stood = 0;   /* (no race to come back to: a QUIT's way back, the menus) */
    s_pad[port].racing = layout;
    if (layout)
        app_input_pad(port, &g), app_input_pad_standard(port, &other);
    else
        app_input_pad_standard(port, &g), app_input_pad(port, &other);
    /* the controller's words and the SDK's read of them (app_pad_words.c) */
    app_pad_read rd;
    const int err = app_pad_sdk_read(&s_pad[port].sdk, &g, analog_mode(), &rd);
    if (err == APP_PAD_ERR_NO_CONTROLLER) {
        if (port == 0 && s_press) {   /* the pause menu's one press reaches the game with its pad gone (a pad that
                                       * dropped mid-race pauses it: app_pause.c), the read at rest */
            memset(out, 0, 12);
            out[0] = (uint8_t)(s_press >> 8), out[1] = (uint8_t)s_press, s_press = 0;
            return;
        }
        pad_error(out, PAD_ERR_NO_CONTROLLER);
        return;
    }
    if (err == APP_PAD_ERR_TRANSFER) {   /* PAD_ERR_STATUS: no controller in that adapter channel */
        pad_error(out, PAD_ERR_TRANSFER);
        return;
    }
    uint16_t button = rd.button;
    int8_t sx = rd.sx, sy = rd.sy, cx = rd.cx, cy = rd.cy;
    uint8_t tl = rd.tl, tr = rd.tr, aa = rd.aa, ab = rd.ab;
    /* The game's share of the pad (app_padowner.c): what no game side owner has is read at rest, connected (an origin
     * asked for is taken without the read's transfer error). A press is the game's only when it was made while the game
     * had its button: one held when the button comes to the game (the press that started a race, the A that picked a
     * machine on the sheet over the drive) stays unread until it is let go, and a press is lost when its button goes to
     * another owner (the D-pad's view keys under the AI's wheel) */
    const uint16_t pressed = button & PAD_BUTTONS;
    if (!route.reads) {
        s_pad[port].mine = 0, s_pad[port].down = pressed;
        if (button & APP_PAD_GET_ORIGIN)
            update_origin(port);
        memset(out, 0, 12);
        if (port == 0 && s_press)   /* (the pause menu's one press: app_pad_press) */
            out[0] = (uint8_t)(s_press >> 8), out[1] = (uint8_t)s_press, s_press = 0;
        return;
    }
    const uint16_t newly = pressed & (uint16_t)~s_pad[port].down;
    s_pad[port].mine = (uint16_t)(((s_pad[port].mine & pressed) | newly) & route.buttons);
    const int resume = layout && (s_pad[port].stood || go);   /* (the race back from its pause, or its GO: above, RESUME_HELD) */
    if (go)
        app_say("input: port %d: GO with buttons %04X down, %04X of them the race's already, the route's %04X", port + 1, pressed,
                s_pad[port].mine & pressed, route.buttons);
    if (layout != s_pad[port].layout) {   /* the switch: a button that only the new mapping reads held stays unread until let go */
        s_pad[port].mine &= (uint16_t)~(pressed & (uint16_t)~(other.button & PAD_BUTTONS) & (resume ? ~RESUME_HELD : 0xFFFFu));
        s_pad[port].layout = layout;
    }
    if (resume) {
        const uint16_t held = (uint16_t)(pressed & route.buttons & RESUME_HELD);
        if (held & (uint16_t)~s_pad[port].mine)
            app_say("input: port %d: the race %s with buttons %04X held: the race's from its first "
                    "step (a pause never changes the race)", port + 1, go ? "starts" : "comes back from its pause", held);
        s_pad[port].mine |= held;
        s_pad[port].stood = 0;
    }
    s_pad[port].down = pressed;
    if (newly & s_pad[port].mine)
        app_pad_owner_game_pressed(port, newly & s_pad[port].mine);
    button = (uint16_t)((button & (uint16_t)~PAD_BUTTONS) | (pressed & s_pad[port].mine));
    if (!route.stick)
        sx = sy = 0;
    if (!route.trig)
        tl = tr = 0;
    if (!(route.buttons & 0x0100))
        aa = 0;   /* (A's and B's analog words with their buttons) */
    if (!(route.buttons & 0x0200))
        ab = 0;
    if (port == 0 && s_press)
        button |= s_press, s_press = 0;
    /* PADRead: an origin asked for is read again (PADOriginUpdateCallback), this read a transfer error */
    if (button & APP_PAD_GET_ORIGIN) {
        update_origin(port);
        pad_error(out, PAD_ERR_TRANSFER);
        return;
    }
    button &= (uint16_t)~APP_PAD_USE_ORIGIN;
    if (port == 0) {
        /* the rewind's C-stick is the game's own clamp of it (PADClamp's C-stick region, main.dol's data: 15 of the raw
         * value off, the octagon of 59), never the raw value: a GameCube controller's C-stick rests a few counts off
         * its origin, which the rewind once took for a tilt (owner 2026-11-19: stuck in the rewind at every drive) */
        const int takes = route.rewind;
        int8_t kx = cx, ky = cy;
        const uint8_t *r = app_g(CLAMP_REGION);
        clamp_stick(&kx, &ky, (int8_t)r[6], (int8_t)r[7], (int8_t)r[5]);
        static SIM_INST int s_took;
        if (takes && !s_took)   /* a drive's or a practice's start: where this pad's C-stick rests */
            app_say("input: the C-stick for the rewind: raw %d %d (the origin %d %d), %d %d off it, clamped %d %d",
                    g.substick_x, g.substick_y, s_pad[port].sdk.stick[2] + 128, s_pad[port].sdk.stick[3] + 128, cx, cy, kx, ky);
        s_took = takes;
        s_drive_c_stick = takes ? kx : 0, s_drive_c_stick_y = takes ? ky : 0;
        s_rewind_buttons = takes ? button : 0;
    }
    if (!route.cstick)
        cx = 0, cy = 0;   /* (the rewind's, or another owner's: the game reads it centred) */
    if (layout && app_mirror_steer()) {   /* (Mirror mode's, or a game mode's inverted controls: app_mirror.h) */
        /* MIRROR MODE (app_mirror.h): a driven race's steering is the mirrored course's, so the record the race, its replays and
         * the online inputs carry is what the course as it is needs: the stick across negated (-128 as 127: the game's clamp is
         * symmetric), L and R swapped, their triggers too. The menus, a pause and a replay's controls read the pad as it is. */
        sx = sx == -128 ? (int8_t)127 : (int8_t)-sx;
        const uint16_t l = button & APP_PAD_L, r = button & APP_PAD_R;
        button = (uint16_t)((button & (uint16_t)~(APP_PAD_L | APP_PAD_R)) | (l ? APP_PAD_R : 0u) | (r ? APP_PAD_L : 0u));
        const uint8_t t = tl;
        tl = tr, tr = t;
    }
    out[0] = (uint8_t)(button >> 8), out[1] = (uint8_t)button;
    out[2] = (uint8_t)sx, out[3] = (uint8_t)sy, out[4] = (uint8_t)cx, out[5] = (uint8_t)cy;
    out[6] = tl, out[7] = tr, out[8] = aa, out[9] = ab;
    out[PAD_ERR] = PAD_ERR_NONE;
    out[11] = 0;
    if (g.has_throttle)
        s_throttle[port] = g.throttle > 100 ? 100 : g.throttle;
}

/* ---- the SDK's PAD calls ---- */
uint32_t PADInit(void) { return 1; }
/* 1 when the last PADRead gave the game the pad (its owner, app_padowner.c): the demo's driven seat takes the game's record of
 * the pad only from then (app_step.c), so the step of the press that started it is the CPU's, not a pad read at rest */
static SIM_INST int s_game_read;
int app_pad_game_read(void) { return s_game_read; }
/* The game's own view of its four ports, said when it changes: the err byte of its copy of the last read (.bss 0x9C8,
 * fn_1_3308's InputPad array: -1 = no controller, the port's input cleared and PADReset asked; 0 = a pad) */
uint64_t app_frame_number(void);
static void say_game_ports(void)
{
    static SIM_INST uint32_t s_said = 0xFFFFFFFFu;
    uint32_t now = 0;
    for (uint32_t p = 0; p < 4; p++)
        now = now << 8 | *app_g(SIM_BSS(0x9C8u) + 12u * p + PAD_ERR);
    if (now == s_said)
        return;
    s_said = now;
    char w[4][12];
    for (int p = 0; p < 4; p++) {
        const int8_t e = (int8_t)(now >> (8 * (3 - p)));
        if (e == PAD_ERR_NONE)
            snprintf(w[p], sizeof w[p], "pad");
        else if (e == PAD_ERR_NO_CONTROLLER)
            snprintf(w[p], sizeof w[p], "none");
        else
            snprintf(w[p], sizeof w[p], "err %d", e);
    }
    app_say("input: the game's ports (field %llu): 1 %s, 2 %s, 3 %s, 4 %s", (unsigned long long)app_frame_number(), w[0], w[1],
            w[2], w[3]);
}
uint32_t PADRead(uintptr_t status)
{
    uint32_t motor = 0;
    if (sim_on_worker) {   /* (a worker's thread: as a background race's below, and nothing of the console's written) */
        for (int p = 0; p < 4; p++) {
            uint8_t *s = app_hostp(status) + 12 * p;
            memset(s, 0, 12), s[PAD_ERR] = p == 0 ? 0 : (uint8_t)PAD_ERR_NO_CONTROLLER;
        }
        return 0x80000000u;
    }
    app_pad_route r0 = {0};
    if (!app_race_background)   /* (the owner is the shown race's thread's: a background race's pads stay at rest below) */
        app_pad_owner_game(0, &r0);
    s_game_read = !app_race_background && r0.reads && r0.owner == PO_GAME;
    if (!app_race_background)
        say_game_ports();
    for (int p = 0; p < 4; p++) {
        uint8_t *s = app_hostp(status) + 12 * p;
        if (app_race_background)   /* a background race's pads: port 1 connected, at rest (app_races.h) */
            memset(s, 0, 12), s[PAD_ERR] = p == 0 ? 0 : (uint8_t)PAD_ERR_NO_CONTROLLER, s_throttle[p] = 0xFF;
        else
            app_pad_status(p, s);
        if (p == 0 && !app_race_background) {   /* --sound-click-test: a D-pad press on port 1 (app_sound.c) */
            extern int app_sound_click_test;
            void app_sound_click_press(void);
            static uint16_t dpad;
            const uint16_t now = (uint16_t)(s[0] << 8 | s[1]) & 0x000Fu;
            if (app_sound_click_test && (now & ~dpad))
                app_sound_click_press();
            dpad = now;
        }
        if ((int8_t)s[PAD_ERR] != PAD_ERR_NO_CONTROLLER)
            motor |= 0x80000000u >> p;   /* a standard controller: it has a motor (SIGetType without 0x20000000) */
    }
    return motor;
}
int32_t PADReset(uint32_t mask)
{
    (void)mask;
    return 1;
}
int32_t PADRecalibrate(uint32_t mask)
{
    (void)mask;
    return 1;
}
uintptr_t PADSetSamplingCallback(uintptr_t cb)
{
    (void)cb;
    return 0;
}
void PADSetAnalogMode(uint32_t mode) { app_w32(ANALOG_MODE, (mode & 7u) << 8); }

/* PADClamp and ClampStick (src/dol/PADClamp.c, ClampStick.c): the region from main.dol's data */
static void clamp_stick(int8_t *px, int8_t *py, int max, int xy, int min)
{
    int x = *px, y = *py, sign_x, sign_y, d;
    if (0 <= x)
        sign_x = 1;
    else
        sign_x = -1, x = -x;
    if (0 <= y)
        sign_y = 1;
    else
        sign_y = -1, y = -y;
    x = x <= min ? 0 : x - min;
    y = y <= min ? 0 : y - min;
    if (x == 0 && y == 0) {
        *px = *py = 0;
        return;
    }
    if (xy * y <= xy * x) {
        d = xy * x + (max - xy) * y;
        if (xy * max < d)
            x = (int8_t)(xy * max * x / d), y = (int8_t)(xy * max * y / d);
    } else {
        d = xy * y + (max - xy) * x;
        if (xy * max < d)
            x = (int8_t)(xy * max * x / d), y = (int8_t)(xy * max * y / d);
    }
    *px = (int8_t)(sign_x * x);
    *py = (int8_t)(sign_y * y);
}

static void clamp_trigger(uint8_t *t, uint8_t min, uint8_t max)
{
    if (*t <= min) {
        *t = 0;
        return;
    }
    if (max < *t)
        *t = max;
    *t = (uint8_t)(*t - min);
}

void PADClamp(uintptr_t status)
{
    const uint8_t *r = app_g(CLAMP_REGION);
    const uint8_t min_trigger = r[0], max_trigger = r[1];
    const int8_t min_stick = (int8_t)r[2], max_stick = (int8_t)r[3], xy_stick = (int8_t)r[4];
    const int8_t min_sub = (int8_t)r[5], max_sub = (int8_t)r[6], xy_sub = (int8_t)r[7];
    /* tests: APP_PAD_LOG=N: every N-th call, port 1's main stick as the game read it and after this clamp (the
     * game's own dead zone: min_stick); the inner dead zone's measure (README.md "The inner dead zone") */
    static int log_every = -1;
    static unsigned calls;
    if (log_every < 0) {
        const char *e = getenv("APP_PAD_LOG");
        log_every = e ? atoi(e) : 0;
    }
    const uint8_t *s0 = app_hostp(status);
    const int8_t in_x = (int8_t)s0[2], in_y = (int8_t)s0[3];
    for (int i = 0; i < 4; i++) {
        uint8_t *s = app_hostp(status) + 12 * i;
        if (s[PAD_ERR] != 0)   /* PADClamp: only a status with no error */
            continue;
        clamp_stick((int8_t *)&s[2], (int8_t *)&s[3], max_stick, xy_stick, min_stick);
        clamp_stick((int8_t *)&s[4], (int8_t *)&s[5], max_sub, xy_sub, min_sub);
        clamp_trigger(&s[6], min_trigger, max_trigger);
        clamp_trigger(&s[7], min_trigger, max_trigger);
    }
    if (log_every > 0 && calls++ % (unsigned)log_every == 0 && s0[PAD_ERR] == 0)
        app_say("input: PADClamp: port 1's stick %d %d, after the game's clamp (min %d) %d %d", in_x, in_y, min_stick,
                (int8_t)s0[2], (int8_t)s0[3]);
}

/* ---- SI ---- */
uint32_t SIProbe(int32_t chan) { return app_pad_connected(chan) ? SI_GC_CONTROLLER : SI_ERROR_NO_RESPONSE; }
uint32_t SIGetType(int32_t chan) { return SIProbe(chan); }
typedef void (*si_type_cb)(int32_t chan, uint32_t type);
void SIGetTypeAsync(int32_t chan, uintptr_t cb)
{
    sim_fn_any f = app_fn(cb);
    if (f)
        ((si_type_cb)f)(chan, SIProbe(chan));
}
uint32_t SIGetStatus(int32_t chan)
{
    (void)chan;
    return 0;
}
int32_t SIGetResponse(int32_t chan, uintptr_t data)
{
    (void)chan;
    memset(app_hostp(data), 0, 8);
    return 1;
}

/* SISetCommand, SITransferCommands: the command each channel sends next; a CMD_WRITE (0x40) carries the motor's.
 * Nothing on a worker's thread (sim_arena.h sim_on_worker: the rollback worker's steps, the replay's front edge's): the
 * controller port is the console's, the game thread's; the game's rumble task (fn_1_F7128) runs in every step, and a
 * step run there sent its motor command into these words under the game's thread and on to the pad's motor */
static uint32_t s_command[4], s_pending;
void SISetCommand(int32_t chan, uint32_t cmd)
{
    if (chan < 0 || chan > 3 || sim_on_worker || app_race_background)   /* (a background race's motors: none) */
        return;
    s_command[chan] = cmd;
    s_pending |= 1u << chan;
}
void SITransferCommands(void)
{
    /* (a background race's motors: none, and the shown race's pending commands stay: a view's runner, DESIGN.md B) */
    if (sim_on_worker || app_race_background)
        return;
    for (int c = 0; c < 4; c++)
        if ((s_pending >> c & 1) && (s_command[c] >> 16 & 0xFF) == 0x40)
            app_input_motor(c, s_command[c] & 0xFF);
    s_pending = 0;
}
uint32_t SIDisablePolling(uint32_t mask)
{
    (void)mask;
    return 0;
}
int32_t SIIsChanBusy(int32_t chan)
{
    (void)chan;
    return 0;
}

/* PADControlMotor (src/dol/PADControlMotor.c): a standard controller's motor (no wireless type 0x20000000) */
void PADControlMotor(int32_t chan, uint32_t command)
{
    if (chan < 0 || chan > 3 || !app_pad_connected(chan))
        return;
    if (SIGetType(chan) & 0x20000000u)
        return;
    SISetCommand(chan, analog_mode() | 0x400000u | (command & 3u));
    SITransferCommands();
}

/* --controllers USER_FOLDER, the launcher's controller helper: app_input_helper.c */
