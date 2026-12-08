/* app_input_stick.c: a port's stick and trigger maths (app_input_stick.h). Written from SPEC-input.md "The mapping"
 * and fitted to the measured vectors (vectors/input/stick_*.txt, triggers.tsv, live.tsv); each constant below that is
 * not a setting says where it comes from.
 *
 * A stick read, in order:
 *   1. Center: the rest point moved (only when the key is set: then the stick's x, y pass through single precision
 *      around the subtraction, as stick_main_center.txt pins at its rounding edges)
 *   2. the distance from it, of the stick's reach in that direction: the Calibration samples as points at their angles
 *      (the first along +x, counter-clockwise) joined by straight lines; with no Calibration, the gate's shape
 *   3. the Modifier, when on, scales the distance by its Range
 *   4. Virtual Notches: from a distance of 0.9 on (stick_main_notches20.txt), a direction within half the notch angle of
 *      one of the eight directions 45 degrees apart is that direction
 *   5. the Dead Zone and the Outer dead zone: the travel between them stretched to 0..1 (beyond Outer: 1; with no Outer
 *      key the distance is not capped, so a corner reads past the gate's edge and each axis is capped instead)
 *   6. the Response curve (app_input_curve)
 *   7. scaled to the gate: an octagon with its corners at the eight directions, of size Gate Size
 *   8. each axis limited to -1..1, then the byte: 128 + the axis x 127, rounded to nearest, halves away from zero
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <string.h>

#include "app_input_stick.h"

double app_input_curve(int curve, double d);   /* app_input_map.c (the Advanced page's curves) */
enum { CURVE_LINEAR = 0 };

#define PI 3.14159265358979323846
#define EIGHTH (PI / 4)
/* The default gate sizes (no Gate Size key): from the vectors (stick_main_default.txt, stick_c_default.txt). Every one
 * of their 66,753 points holds for a main-stick size between 0.7937123358 and 0.7937125339 and a C-stick size between
 * 0.7221374120 and 0.7221376520 (full tilt along an axis: 128 -/+ 101 and 128 -/+ 92) */
#define GATE_MAIN 0.79371243
#define GATE_C 0.72213753
#define NOTCH_FROM 0.9          /* the notches act from this distance on (from the vectors: stick_main_notches20.txt) */
#define MODIFIER_DEFAULT 0.5    /* Modifier/Range left out (from the vectors: stick_main_modifier.txt) */

void app_stick_defaults(app_stick_cfg *c, int main_stick)
{
    memset(c, 0, sizeof *c);
    c->gate = main_stick ? GATE_MAIN : GATE_C;
    c->outer = 1;
    c->modifier = MODIFIER_DEFAULT;
}

/* the octagon's radius in direction a, its corners (at the eight directions) at radius size */
static double octagon(double a, double size)
{
    double t = fmod(a, EIGHTH);
    if (t < 0)
        t += EIGHTH;
    return size * cos(PI / 8) / cos(t - PI / 8);
}

/* the stick's reach in direction a: the Calibration polygon (one sample: a circle; two: its radius between them by
 * angle), or the gate's shape at size 1 */
static double reach(const app_stick_cfg *c, double a)
{
    const int n = c->samples;
    if (n <= 0)
        return octagon(a, 1.0);
    if (n == 1)
        return c->sample[0];
    const double step = 2 * PI / n;
    double w = a < 0 ? a + 2 * PI : a;
    int i = (int)floor(w / step);
    if (i >= n)
        i = n - 1;
    if (i < 0)
        i = 0;
    const int j = (i + 1) % n;
    if (n == 2) {
        const double f = (w - i * step) / step;
        return c->sample[i] + (c->sample[j] - c->sample[i]) * f;
    }
    const double x1 = c->sample[i] * cos(i * step), y1 = c->sample[i] * sin(i * step);
    const double x2 = c->sample[j] * cos((i + 1) * step), y2 = c->sample[j] * sin((i + 1) * step);
    const double dx = cos(a), dy = sin(a), ex = x2 - x1, ey = y2 - y1;
    const double den = dx * ey - dy * ex;
    if (den == 0)
        return c->sample[i];
    const double r = (x1 * ey - y1 * ex) / den;
    return r > 0 ? r : c->sample[i];
}

void app_stick_shape(const app_stick_cfg *c, double x, double y, int modifier_on, app_stick_read *out)
{
    memset(out, 0, sizeof *out);
    if (c->has_center) {
        x = (float)((float)x - (float)c->center_x);
        y = (float)((float)y - (float)c->center_y);
    }
    double d = sqrt(x * x + y * y);
    if (d == 0)
        return;
    double a = atan2(y, x);
    const double r = reach(c, a);
    if (r > 0)
        d /= r, x /= r, y /= r;
    out->raw_x = x, out->raw_y = y, out->raw_dist = d;
    if (modifier_on)
        d *= c->modifier;
    int snapped = 0;
    if (c->notches > 0 && d >= NOTCH_FROM) {
        const double q = floor(a / EIGHTH + 0.5) * EIGHTH;
        if (fabs(a - q) <= c->notches / 2 * PI / 180)
            a = q, snapped = 1;
    }
    if (c->dead_zone > 0 || c->has_outer) {
        const double top = c->has_outer ? c->outer : 1.0;
        d = (d - c->dead_zone) / (top - c->dead_zone);
        if (d < 0)
            d = 0;
        if (c->has_outer && d > 1)
            d = 1;
    }
    if (c->curve != CURVE_LINEAR)
        d = app_input_curve(c->curve, d);
    out->dist = d, out->angle = a;
    if (snapped)
        out->x = d * cos(a), out->y = d * sin(a);
    else {
        const double k = d / out->raw_dist;
        out->x = out->raw_x * k, out->y = out->raw_y * k;
    }
}

static uint8_t axis_byte(double v)
{
    v = v < -1 ? -1 : v > 1 ? 1 : v;
    const double s = v * 127;
    return (uint8_t)(128 + (int)(s >= 0 ? floor(s + 0.5) : -floor(-s + 0.5)));
}

void app_stick_bytes(const app_stick_cfg *c, const app_stick_read *r, uint8_t *bx, uint8_t *by)
{
    if (r->dist == 0) {
        *bx = *by = 0x80;
        return;
    }
    const double g = r->dist * octagon(r->angle, c->gate);
    *bx = axis_byte(g * cos(r->angle));
    *by = axis_byte(g * sin(r->angle));
}

double app_past_dead_zone(double v, double dead_zone)
{
    if (dead_zone > 0)
        v = (v - dead_zone) / (1 - dead_zone);
    return v > 0 ? v : 0;
}

uint8_t app_trigger_byte(double v)
{
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    return (uint8_t)floor(v * 255 + 0.5);
}

uint8_t app_accel_amount(double v, int curve)
{
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    return (uint8_t)floor(100 * app_input_curve(curve, v) + 0.5);
}
