/* app_input_touch.c: the on-screen pad and tilt steering (app_input_touch.h; handbook/app.md "Touch and tilt").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_input_touch.h"
#include <math.h>

/* no fused multiply-add: a*b+c rounds twice on every host (AArch64 compilers fuse by default) */
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

void app_touch_layout_default(app_touch_layout *l)
{
    l->stick_radius = 0.12f;
    l->stick_area = 0.45f;
    l->shoulder_height = 0.22f;
    /* the face buttons as on the pad: A big in the middle, B low left of it, X right, Y above, Z above X */
    l->a = (app_touch_zone){0.30f, 0.62f, 0.11f};
    l->b = (app_touch_zone){0.52f, 0.80f, 0.08f};
    l->x = (app_touch_zone){0.12f, 0.50f, 0.08f};
    l->y = (app_touch_zone){0.36f, 0.38f, 0.08f};
    l->z = (app_touch_zone){0.14f, 0.30f, 0.07f};
    l->start = (app_touch_zone){0.0f, 0.08f, 0.06f};
}

static int in_zone(float px, float py, float zx, float zy, float r)
{
    const float dx = px - zx, dy = py - zy;
    const float dx2 = dx * dx, dy2 = dy * dy, r2 = r * r;
    return dx2 + dy2 <= r2;
}

/* v (-1..1) -> SDL's axis, rounded half away from 0 */
static int16_t to_axis(float v)
{
    if (v > 1.0f)
        v = 1.0f;
    if (v < -1.0f)
        v = -1.0f;
    const float s = v * 32767.0f;
    const int i = (int)(s < 0.0f ? s - 0.5f : s + 0.5f);
    return (int16_t)i;
}

void app_touch_step(app_touch_state *s, const app_touch_layout *l, float aspect, const app_touch_finger *f, int n,
                    app_touch_out *out)
{
    for (int a = 0; a < APP_TOUCH_AXES; a++)
        out->axis[a] = 0;
    out->buttons = 0;
    if (!(aspect > 0.0f))
        aspect = 1.0f;
    const float split = l->stick_area * aspect;
    int stick_seen = 0;
    /* the stick's finger first: still down? */
    if (s->stick_on)
        for (int i = 0; i < n; i++)
            if (f[i].id == s->stick_id)
                stick_seen = 1;
    if (!stick_seen)
        s->stick_on = 0;
    for (int i = 0; i < n; i++) {
        const float px = f[i].x * aspect, py = f[i].y;
        if (s->stick_on && f[i].id == s->stick_id) {
            float dx = (px - s->stick_x0) / l->stick_radius, dy = (py - s->stick_y0) / l->stick_radius;
            const float dx2 = dx * dx, dy2 = dy * dy, d2 = dx2 + dy2;
            if (d2 > 1.0f) {
                const float d = sqrtf(d2);
                dx = dx / d, dy = dy / d;
            }
            out->axis[APP_TOUCH_AXIS_LEFTX] = to_axis(dx);
            out->axis[APP_TOUCH_AXIS_LEFTY] = to_axis(dy);
            continue;
        }
        /* the shoulders: the top band, left half L, right half R (full trigger, as a pad's trigger pressed home) */
        if (py < l->shoulder_height) {
            const float mid = 0.5f * aspect;
            if (in_zone(px, py, mid + l->start.x, l->start.y, l->start.r))
                out->buttons |= 1u << APP_TOUCH_BTN_START;
            else if (px < mid)
                out->axis[APP_TOUCH_AXIS_TRIGGER_L] = 32767;
            else
                out->axis[APP_TOUCH_AXIS_TRIGGER_R] = 32767;
            continue;
        }
        if (px < split) {
            if (!s->stick_on) {   /* a new finger on the left takes the stick, where it is (a floating stick) */
                s->stick_on = 1, s->stick_id = f[i].id, s->stick_x0 = px, s->stick_y0 = py;
            }
            continue;
        }
        const float rx = aspect - px;   /* from the right edge */
        if (in_zone(rx, py, l->a.x, l->a.y, l->a.r))
            out->buttons |= 1u << APP_TOUCH_BTN_SOUTH;
        else if (in_zone(rx, py, l->b.x, l->b.y, l->b.r))
            out->buttons |= 1u << APP_TOUCH_BTN_EAST;
        else if (in_zone(rx, py, l->x.x, l->x.y, l->x.r))
            out->buttons |= 1u << APP_TOUCH_BTN_WEST;
        else if (in_zone(rx, py, l->y.x, l->y.y, l->y.r))
            out->buttons |= 1u << APP_TOUCH_BTN_NORTH;
        else if (in_zone(rx, py, l->z.x, l->z.y, l->z.r))
            out->buttons |= 1u << APP_TOUCH_BTN_RSHOULDER;
    }
}

/* ---- the menus by touch ---- */
int app_touch_scroll_step(app_touch_scroll *s, int ev, uint64_t id, float y, int *notches)
{
    *notches = 0;
    if (ev == APP_TOUCH_EV_DOWN) {
        if (!s->down)
            s->down = 1, s->dragging = 0, s->id = id, s->y0 = y, s->y_used = y;
        return 0;
    }
    if (!s->down || id != s->id)
        return 0;
    if (ev == APP_TOUCH_EV_UP) {
        s->down = 0, s->dragging = 0;
        return 0;
    }
    int started = 0;
    if (!s->dragging) {
        const float d = y - s->y0;
        if (d > APP_TOUCH_DRAG_START || d < -APP_TOUCH_DRAG_START)
            s->dragging = 1, started = 1, s->y_used = s->y0;
    }
    if (s->dragging) {
        const float d = y - s->y_used;
        const int n = (int)(d / APP_TOUCH_NOTCH);   /* (toward 0: the rest waits for more movement) */
        if (n) {
            const float step = (float)n * APP_TOUCH_NOTCH;
            s->y_used = s->y_used + step;
            *notches = n;
        }
    }
    return started;
}

/* ---- tilt ---- */
static const float k_sine[91] = {
0.0f, 0.017452405765652657f, 0.03489949554204941f, 0.0523359552025795f, 0.06975647062063217f, 0.08715574443340302f,
0.10452846437692642f, 0.12186934053897858f, 0.13917310535907745f, 0.15643446147441864f, 0.1736481785774231f, 0.1908089965581894f,
0.2079116851091385f, 0.22495105862617493f, 0.24192190170288086f, 0.258819043636322f, 0.27563735842704773f, 0.2923716902732849f,
0.30901700258255005f, 0.32556816935539246f, 0.3420201539993286f, 0.3583679497241974f, 0.37460657954216003f, 0.3907311260700226f,
0.4067366421222687f, 0.4226182699203491f, 0.4383711516857147f, 0.45399048924446106f, 0.4694715738296509f, 0.48480960726737976f,
0.5f, 0.5150380730628967f, 0.5299192667007446f, 0.5446390509605408f, 0.5591928958892822f, 0.5735764503479004f,
0.5877852439880371f, 0.6018150448799133f, 0.6156615018844604f, 0.6293203830718994f, 0.6427876353263855f, 0.6560590267181396f,
0.6691306233406067f, 0.6819983720779419f, 0.6946583986282349f, 0.7071067690849304f, 0.7193397879600525f, 0.7313537001609802f,
0.7431448101997375f, 0.7547096014022827f, 0.7660444378852844f, 0.7771459817886353f, 0.7880107760429382f, 0.7986354827880859f,
0.80901700258255f, 0.8191520571708679f, 0.8290375471115112f, 0.838670551776886f, 0.8480480909347534f, 0.8571673035621643f,
0.8660253882408142f, 0.874619722366333f, 0.882947564125061f, 0.8910065293312073f, 0.8987940549850464f, 0.9063078165054321f,
0.9135454297065735f, 0.9205048680305481f, 0.9271838665008545f, 0.9335803985595703f, 0.9396926164627075f, 0.9455185532569885f,
0.9510565400123596f, 0.9563047289848328f, 0.9612616896629333f, 0.9659258127212524f, 0.9702957272529602f, 0.9743700623512268f,
0.9781476259231567f, 0.9816271662712097f, 0.9848077297210693f, 0.9876883625984192f, 0.9902680516242981f, 0.9925461411476135f,
0.9945219159126282f, 0.9961947202682495f, 0.9975640773773193f, 0.9986295104026794f, 0.9993908405303955f, 0.9998477101325989f,
1.0f
};
float app_tilt_sine(int deg)
{
    return k_sine[deg < 0 ? 0 : deg > 90 ? 90 : deg];
}
void app_tilt_defaults(app_tilt_cfg *c)
{
    c->range_deg = 30;
    c->dead_deg = 3;
    c->smooth = 0.35f;
    c->invert = 0;
}

/* the sine of the tilt, or 2 (no answer) when the device lies flat */
static float tilt_sine_of(float gx, float gy)
{
    const float gx2 = gx * gx, gy2 = gy * gy, g2 = gx2 + gy2;
    if (!(g2 >= 4.0f))
        return 2.0f;
    return gx / sqrtf(g2);
}
void app_tilt_calibrate(app_tilt_state *t, float gx, float gy)
{
    const float s = tilt_sine_of(gx, gy);
    t->centre = s > 1.5f ? 0.0f : s;
    t->s_f = t->centre;
    t->primed = 1;
}
int16_t app_tilt_step(app_tilt_state *t, const app_tilt_cfg *c, float gx, float gy)
{
    float sm = c->smooth;
    if (!(sm > 0.0f) || sm > 1.0f)
        sm = 1.0f;
    float s = tilt_sine_of(gx, gy);
    if (s > 1.5f)
        s = t->primed ? t->centre : 0.0f;   /* flat: fade back to straight */
    if (!t->primed)
        t->s_f = s, t->primed = 1;
    const float d = s - t->s_f, step = d * sm;
    t->s_f = t->s_f + step;
    float steer = t->s_f - t->centre;
    int range = c->range_deg < 5 ? 5 : c->range_deg > 90 ? 90 : c->range_deg;
    int dead = c->dead_deg < 0 ? 0 : c->dead_deg >= range ? range - 1 : c->dead_deg;
    const float r = app_tilt_sine(range), dz = app_tilt_sine(dead);
    const float sign = steer < 0.0f ? -1.0f : 1.0f;
    const float mag = steer * sign;
    float v = mag <= dz ? 0.0f : (mag - dz) / (r - dz);
    if (v > 1.0f)
        v = 1.0f;
    v = v * sign;
    if (c->invert)
        v = -v;
    return to_axis(v);
}
