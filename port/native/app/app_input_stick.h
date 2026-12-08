/* app_input_stick.h: a controller port's stick and trigger maths (SPEC-input.md "The mapping": the main stick, the
 * C-stick, the triggers, the analog accelerator). Pure: control values in, bus bytes out; no SDL, no device. The
 * vectors (vectors/input: the 17 stick grids, triggers.tsv, live.tsv) pin every constant and every rounding here.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_INPUT_STICK_H
#define APP_INPUT_STICK_H
#include <stdint.h>

#define APP_STICK_MOST_SAMPLES 64   /* Calibration samples read (more are left out) */

/* one stick's settings, from its [GCPadN] keys (percent values / 100) */
typedef struct app_stick_cfg {
    double gate;                       /* Gate Size: the octagon's size (default: the stick's own, below) */
    double dead_zone;                  /* Dead Zone, 0: none */
    int has_outer;                     /* Piconet/Stick Outer set (below 100) */
    double outer;                      /* full from this distance on */
    int curve;                         /* Piconet/Stick Curve (APP_CURVE_*) */
    int has_center;                    /* Center set */
    double center_x, center_y;         /* (single precision, as the vectors pin: app_input_stick.c) */
    double modifier;                   /* Modifier/Range (default 0.5) */
    double notches;                    /* Virtual Notches, degrees (0 none) */
    int samples;                       /* Calibration samples, 0: none (the gate's shape is the reach) */
    double sample[APP_STICK_MOST_SAMPLES];
} app_stick_cfg;

/* the defaults of a stick (main 1, C-stick 0): no dead zone, the stick's own gate, Modifier/Range 50 % */
void app_stick_defaults(app_stick_cfg *c, int main_stick);

/* the stick's shaping for x = Right - Left, y = Up - Down (control values) and the modifier held or not: the
 * distance and direction before the dead zones (of the reach: raw_*), and after them (of the gate's whole: shaped) */
typedef struct app_stick_read {
    double raw_x, raw_y, raw_dist;     /* of the stick's reach, before the modifier and the dead zones */
    double x, y, dist;                 /* after the modifier, the notches, the dead zones and the curve (1: the gate) */
    double angle;                      /* the direction the result points (the notches may have moved it) */
} app_stick_read;
void app_stick_shape(const app_stick_cfg *c, double x, double y, int modifier_on, app_stick_read *out);
/* the bus's two bytes of a shaped read (0x80 the centre, y up larger) */
void app_stick_bytes(const app_stick_cfg *c, const app_stick_read *r, uint8_t *bx, uint8_t *by);

/* a value past a dead zone, the dead part's travel stretched so 1 stays 1 (never below 0) */
double app_past_dead_zone(double v, double dead_zone);
/* a 0..1 value as a byte 0..255, rounded to nearest */
uint8_t app_trigger_byte(double v);
/* the analog accelerator's amount 0..100 */
uint8_t app_accel_amount(double v, int curve);
#endif
