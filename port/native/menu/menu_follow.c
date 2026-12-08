/* menu_follow.c: the menu camera's follow of the machine, smoothed (menu_follow.h).
 *
 * Each tracker is the continuous system   x' = v + 2a e,   v' = a^2 e,   e = target - x
 * whose two poles are both at -a (critically damped: no ringing of its own). Its error vanishes for a target moving at
 * a steady velocity, so on a straight or a steady turn the camera sits where the rigid one sat; above a (1/tau) the
 * target's movement is let through less and less. The orientation's tracker is the same in rotation vectors, the
 * error e the turn from the smoothed orientation to the target's (world frame).
 *
 * Driven by elapsed time: dt is cut into equal sub-steps of at most 1/960 s, the target moved along from the last raw
 * frame to this one, so 60 and 240 pictures a second give the same camera. What is shown is held near the machine
 * (max_off, max_turn, a soft limit), so the machine never leaves its place in the picture whatever the trackers do.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <string.h>
#include "menu_follow.h"

#define SUBSTEP (1.0 / 960.0)
#define LONG_GAP 0.5   /* s: a gap this long (no views: a load) starts afresh */
#define TURN_JUMP 1.5  /* rad: a turn this big between two raw frames starts afresh */

/* ---- quaternions (x y z w), q maps the body's frame to the world's ---- */
static void q_mul(const double a[4], const double b[4], double o[4])
{
    const double r[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                         a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                         a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                         a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    memcpy(o, r, sizeof r);
}
static void q_conj(const double a[4], double o[4]) { o[0] = -a[0], o[1] = -a[1], o[2] = -a[2], o[3] = a[3]; }
static double q_dot(const double a[4], const double b[4]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }
static void q_norm(double q[4])
{
    const double l = sqrt(q_dot(q, q));
    if (l > 1e-300)
        for (int i = 0; i < 4; i++)
            q[i] /= l;
}
/* the rotation vector of a unit quaternion (axis x angle, the short way) */
static void q_log(const double q[4], double rv[3])
{
    const double s = q[3] < 0 ? -1 : 1;
    const double x = s * q[0], y = s * q[1], z = s * q[2], w = s * q[3];
    const double l = sqrt(x * x + y * y + z * z);
    const double k = l < 1e-12 ? 2.0 : 2.0 * atan2(l, w) / l;
    rv[0] = x * k, rv[1] = y * k, rv[2] = z * k;
}
static void q_exp(const double rv[3], double q[4])
{
    const double a = sqrt(rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2]);
    const double k = a < 1e-12 ? 0.5 : sin(a / 2) / a;
    q[0] = rv[0] * k, q[1] = rv[1] * k, q[2] = rv[2] * k, q[3] = cos(a / 2);
}
static double q_angle(const double a[4], const double b[4])
{
    const double d = fabs(q_dot(a, b));
    return 2.0 * acos(d > 1 ? 1 : d);
}
/* (render1-vk164, render1-vk168) THE TURN's LAG IS CONTINUOUS. A turn between the smoothed orientation and the machine's (the trackers'
 * error, and the soft hold of what is shown) was taken the short way each frame. Under a machine that spins (the Replays
 * page's demo, steps ~140-172) the smoothed one falls more than half a turn behind; the short way then swaps to the other
 * side in one frame, and the turn held within max_turn of the machine with it: the camera went over to the far side of the
 * machine, 14.7 units and 162 degrees in a frame (render1-vk162's ra1 frame 6973, the replay start's "flip"; the same 13.9
 * units and 131 degrees on the page itself, REPORTED as the menu's camera's own). So the lag is the way round nearest its own
 * last value: the short way, or the long way while that is the way it has been going; the trackers then catch up the way
 * they were catching up, and the held turn stays on its side. `rv` (a rotation vector, the short way) is put on the branch
 * nearest `prev` (menu_turn_near: whole turns added along its axis, as many as it takes; render1-vk168: one long way only, as
 * vk164 had it, fell back to the short way past a whole turn of lag); `on` 0: no last value (a fresh start), the short way */
void menu_turn_near(double rv[3], const double prev[3])
{
    const double a = sqrt(rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2]), tau = 2.0 * 3.14159265358979323846;
    if (!(a > 1e-9) || !isfinite(prev[0] + prev[1] + prev[2]))
        return;
    const double along = (rv[0] * prev[0] + rv[1] * prev[1] + rv[2] * prev[2]) / a;
    const double k = (a + tau * round((along - a) / tau)) / a;
    for (int i = 0; i < 3; i++)
        rv[i] *= k;
}
static void lag_on(double rv[3], const double prev[3], int on)
{
    if (on)
        menu_turn_near(rv, prev);
}
/* what is shown: `target` turned toward `smooth` by its lag held softly within `alim` (radians), the lag the way nearest
 * `err` negated (the trackers' last error, target from smooth) */
static void held_turn(const double target[4], const double smooth[4], double alim, const double err[3], int err_on, double out[4])
{
    double it[4], d[4], L[3], e[4];
    q_conj(target, it);
    q_mul(smooth, it, d);
    q_log(d, L);
    const double prev[3] = {-err[0], -err[1], -err[2]};
    lag_on(L, prev, err_on);
    const double a = sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]), s = a > 1e-9 ? alim * tanh(a / alim) / a : 1.0;
    for (int i = 0; i < 3; i++)
        L[i] *= s;
    q_exp(L, e);
    q_mul(e, target, out);
    q_norm(out);
}

void menu_quat_slerp(const double a[4], const double b[4], double t, double out[4])
{
    double bb[4];
    memcpy(bb, b, sizeof bb);
    if (q_dot(a, b) < 0)
        for (int i = 0; i < 4; i++)
            bb[i] = -bb[i];
    double ia[4], d[4], rv[3], step[4];
    q_conj(a, ia);
    q_mul(bb, ia, d);
    q_log(d, rv);
    for (int i = 0; i < 3; i++)
        rv[i] *= t;
    q_exp(rv, step);
    q_mul(step, a, out);
    q_norm(out);
}

void menu_quat_from_axes(const float r[3], const float u[3], const float b[3], double q[4])
{
    /* the matrix's columns are r, u, b: m[i][j] = column j's row i */
    const double m00 = r[0], m10 = r[1], m20 = r[2], m01 = u[0], m11 = u[1], m21 = u[2], m02 = b[0], m12 = b[1], m22 = b[2];
    const double tr = m00 + m11 + m22;
    if (tr > 0) {
        const double s = sqrt(tr + 1.0) * 2;
        q[3] = 0.25 * s, q[0] = (m21 - m12) / s, q[1] = (m02 - m20) / s, q[2] = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const double s = sqrt(1.0 + m00 - m11 - m22) * 2;
        q[3] = (m21 - m12) / s, q[0] = 0.25 * s, q[1] = (m01 + m10) / s, q[2] = (m02 + m20) / s;
    } else if (m11 > m22) {
        const double s = sqrt(1.0 + m11 - m00 - m22) * 2;
        q[3] = (m02 - m20) / s, q[0] = (m01 + m10) / s, q[1] = 0.25 * s, q[2] = (m12 + m21) / s;
    } else {
        const double s = sqrt(1.0 + m22 - m00 - m11) * 2;
        q[3] = (m10 - m01) / s, q[0] = (m02 + m20) / s, q[1] = (m12 + m21) / s, q[2] = 0.25 * s;
    }
    q_norm(q);
}

void menu_quat_to_axes(const double q[4], float r[3], float u[3], float b[3])
{
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    r[0] = (float)(1 - 2 * (y * y + z * z)), r[1] = (float)(2 * (x * y + z * w)), r[2] = (float)(2 * (x * z - y * w));
    u[0] = (float)(2 * (x * y - z * w)), u[1] = (float)(1 - 2 * (x * x + z * z)), u[2] = (float)(2 * (y * z + x * w));
    b[0] = (float)(2 * (x * z + y * w)), b[1] = (float)(2 * (y * z - x * w)), b[2] = (float)(1 - 2 * (x * x + y * y));
}

void menu_follow_reset(menu_follow *f) { memset(f, 0, sizeof *f); }

static void take_raw(menu_follow *f, const float pos[3], const double q[4])
{
    for (int i = 0; i < 3; i++)
        f->raw_p[i] = pos[i];
    memcpy(f->raw_q, q, sizeof f->raw_q);
}

void menu_follow_step(menu_follow *f, const float pos[3], const double qin[4], double dt, const menu_follow_params *k,
                      float out_pos[3], double out_q[4])
{
    double q[4];
    memcpy(q, qin, sizeof q);
    q_norm(q);
    double jump = 0;
    for (int i = 0; i < 3; i++)
        jump += ((double)pos[i] - f->raw_p[i]) * ((double)pos[i] - f->raw_p[i]);
    jump = sqrt(jump);
    const int fresh = !f->primed || !(dt <= LONG_GAP) || jump > k->snap || q_angle(q, f->raw_q) > TURN_JUMP;
    if (fresh || f->primed == 1) {
        /* the first frame (or one after a jump) is taken as it is; the second gives the velocities */
        if (!fresh && dt > 1e-6) {
            double d[4], iq[4], rv[3];
            q_conj(f->raw_q, iq);
            q_mul(q, iq, d);
            q_log(d, rv);
            for (int i = 0; i < 3; i++)
                f->v[i] = ((double)pos[i] - f->raw_p[i]) / dt, f->w[i] = rv[i] / dt;
            f->primed = 2;
        } else {
            memset(f->v, 0, sizeof f->v), memset(f->w, 0, sizeof f->w);
            f->primed = 1;
        }
        f->err_on = 0;
        for (int i = 0; i < 3; i++)
            f->p[i] = pos[i];
        memcpy(f->q, q, sizeof f->q);
        take_raw(f, pos, q);
        memcpy(out_pos, pos, 3 * sizeof(float));
        memcpy(out_q, q, sizeof f->q);
        return;
    }
    if (dt > 0) {
        const int n = (int)ceil(dt / SUBSTEP - 1e-9);
        const double h = dt / n;
        const double a = 1.0 / (k->pos_tau > 1e-4f ? k->pos_tau : 1e-4f), b = 1.0 / (k->turn_tau > 1e-4f ? k->turn_tau : 1e-4f),
                     by = 1.0 / (k->yaw_tau > 1e-4f ? k->yaw_tau : 1e-4f);
        for (int j = 0; j < n; j++) {
            /* the target at the sub-step's start (explicit Euler: a target taken at its end would lead by v h) */
            const double t = (double)j / n;
            for (int i = 0; i < 3; i++) {
                const double target = f->raw_p[i] + ((double)pos[i] - f->raw_p[i]) * t;
                const double e = target - f->p[i];
                f->p[i] += (f->v[i] + 2 * a * e) * h;
                f->v[i] += a * a * e * h;
            }
            double tq[4], iq[4], d[4], rv[3], om[3], step[4];
            menu_quat_slerp(f->raw_q, q, t, tq);
            q_conj(f->q, iq);
            q_mul(tq, iq, d);
            q_log(d, rv);
            lag_on(rv, f->err, f->err_on);   /* (the lag continuous: never the other way round in a sub-step) */
            memcpy(f->err, rv, sizeof f->err), f->err_on = 1;
            /* the error's part about the target's up axis (its heading) and the rest (pitch, roll) */
            const double up[3] = {2 * (tq[0] * tq[1] - tq[2] * tq[3]), 1 - 2 * (tq[0] * tq[0] + tq[2] * tq[2]), 2 * (tq[1] * tq[2] + tq[0] * tq[3])};
            const double dy = rv[0] * up[0] + rv[1] * up[1] + rv[2] * up[2];
            double ey[3], er[3];
            for (int i = 0; i < 3; i++)
                ey[i] = dy * up[i], er[i] = rv[i] - ey[i];
            for (int i = 0; i < 3; i++)
                om[i] = (f->w[i] + 2 * b * er[i] + 2 * by * ey[i]) * h;
            q_exp(om, step);
            q_mul(step, f->q, f->q);
            q_norm(f->q);
            for (int i = 0; i < 3; i++)
                f->w[i] += (b * b * er[i] + by * by * ey[i]) * h;
        }
    }
    take_raw(f, pos, q);
    /* what is shown: held softly within max_off and max_turn of the machine */
    double off[3], l = 0;
    for (int i = 0; i < 3; i++)
        off[i] = f->p[i] - pos[i], l += off[i] * off[i];
    l = sqrt(l);
    const double lim = k->max_off > 1e-6f ? k->max_off : 1e-6;
    const double ks = l > 1e-12 ? lim * tanh(l / lim) / l : 1.0;
    for (int i = 0; i < 3; i++)
        out_pos[i] = (float)(pos[i] + off[i] * ks);
    const double alim = (k->max_turn > 0.01f ? k->max_turn : 0.01f) * (3.14159265358979323846 / 180.0);
    held_turn(q, f->q, alim, f->err, f->err_on, out_q);
}

/* ---- the camera that rides the road (menu_follow.h) ---- */
static double d3_dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void d3_cross(const double a[3], const double b[3], double o[3])
{
    const double r[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(o, r, sizeof r);
}
static double d3_unit(double a[3])
{
    const double l = sqrt(d3_dot(a, a));
    if (l > 1e-12)
        for (int i = 0; i < 3; i++)
            a[i] /= l;
    return l;
}
/* a in the plane across u, unit; 0 when a lies along u */
static double d3_across(const float a[3], const double u[3], double o[3])
{
    double v[3] = {a[0], a[1], a[2]};
    const double d = d3_dot(v, u);
    for (int i = 0; i < 3; i++)
        o[i] = v[i] - d * u[i];
    return d3_unit(o);
}

/* the frame the camera would ride now: its orientation, its up, the machine's height over the road and whether it
 * is on the road (near it, the ground query's point and normal fresh) */
static void road_target(const menu_road_in *in, const menu_road_params *k, double qt[4], double U[3], double *h, int *on)
{
    double N[3] = {in->g_up[0], in->g_up[1], in->g_up[2]}, d[3];
    if (d3_unit(N) < 1e-6)
        memcpy(N, (double[3]){in->up[0], in->up[1], in->up[2]}, sizeof N);
    for (int i = 0; i < 3; i++)
        d[i] = (double)in->pos[i] - in->g_at[i];
    *h = d3_dot(d, N);
    /* the up: the road's normal near it, the machine's own high over it (a jump, a fall across a pipe), blended by
     * the height in between; with no ground in the query's reach (its point and normal stale) the machine's */
    const double lo = k->h_lo * in->s, hi = (k->h_hi > k->h_lo ? k->h_hi : k->h_lo + 1) * in->s;
    double t = (*h - lo) / (hi - lo);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const double wg = in->ground ? 1 - t * t * (3 - 2 * t) : 0;
    double u[3];
    for (int i = 0; i < 3; i++)
        u[i] = wg * N[i] + (1 - wg) * in->up[i];
    if (d3_unit(u) < 0.2)
        memcpy(u, (double[3]){in->up[0], in->up[1], in->up[2]}, sizeof u);
    memcpy(U, u, sizeof u);
    *on = in->ground && *h < lo;
    /* the heading: the course's forward across the up, turned by the angle whose sine is `heading` times the sine of the machine's nose against it
     * (render1-vk168). The angle itself (an atan2) scaled by heading 0.5 jumped by half a turn where the nose passed straight
     * back against the course: a machine spinning on the Replays page's demo turned the target 169 degrees in a frame, the
     * road tracker restarted on it (TURN_JUMP) and the camera went over to the far side (run d1ra1g frame 2615: 15.9 units, 128
     * degrees; c3ra1 2058). A half angle has no value continuous round the circle, and unwrapped from view to view it leaves the
     * camera facing back down the course after a spin of an odd number of turns. asin(h sin psi) is continuous round it, turns
     * the camera at most h times as fast as the machine turns, is h psi for the small angles of a drift (20 degrees: 9.9 for
     * 10) and the machine's own heading at h 1 up to a quarter turn; a machine turned right round leaves the camera on the
     * course's way */
    double F[3], n[3];
    const float nose[3] = {-in->back[0], -in->back[1], -in->back[2]};
    const int has_n = d3_across(nose, U, n) > 1e-6;
    if (!(d3_across(in->fwd, U, F) > 1e-6))
        memcpy(F, n, sizeof F);
    if (has_n) {
        double c[3];
        d3_cross(F, n, c);
        const double psi = asin(fmax(-1.0, fmin(1.0, d3_dot(c, U) * (k->heading < 0 ? 0 : k->heading > 1 ? 1 : k->heading))));
        const double cs = cos(psi), sn = sin(psi);
        double uf[3];
        d3_cross(U, F, uf);   /* (F across U already: the Rodrigues turn's last term is 0) */
        for (int i = 0; i < 3; i++)
            F[i] = F[i] * cs + uf[i] * sn;
        d3_unit(F);
    }
    float r[3], uu[3], b[3];
    double rr[3];
    const double bb[3] = {-F[0], -F[1], -F[2]};
    d3_cross(U, bb, rr);
    for (int i = 0; i < 3; i++)
        r[i] = (float)rr[i], uu[i] = (float)U[i], b[i] = (float)bb[i];
    menu_quat_from_axes(r, uu, b, qt);
}

void menu_road_reset(menu_road *r) { memset(r, 0, sizeof *r); }

void menu_road_carry(menu_road *r, const menu_road_in *in, const menu_road_params *k, double span)
{
    double qt[4], U[3], h, it[4];
    int on;
    if (!r->primed || !(span > 0))
        return;
    road_target(in, k, qt, U, &h, &on);
    q_conj(qt, it);
    q_mul(it, r->tq, r->carry_q);   /* (the carried target in the road's frame here: tq = qt carry_q) */
    q_norm(r->carry_q);
    r->carry_t = 0, r->carry_span = span;
}
/* the target with the carry (at `t` s into it): qt turned by what is left of the carried offset */
static void follow_road_carried(const menu_road *r, double t, double qt[4])
{
    if (!(r->carry_span > 0) || t >= r->carry_span)
        return;
    const double u = t <= 0 ? 0 : t / r->carry_span, w = 1 - u * u * (3 - 2 * u);
    static const double one[4] = {0, 0, 0, 1};
    double d[4], o[4];
    menu_quat_slerp(one, r->carry_q, w, d);
    q_mul(qt, d, o);
    q_norm(o);
    memcpy(qt, o, sizeof o);
}

int menu_road_step(menu_road *r, const menu_road_in *in, double dt, float snap, const menu_road_params *k)
{
    double qt[4], U[3], h;
    int on;
    road_target(in, k, qt, U, &h, &on);
    if (r->carry_span > 0) {   /* (a carried target: menu_road_carry) */
        r->carry_t += dt > 0 ? dt : 0;
        if (r->carry_t >= r->carry_span)
            r->carry_span = 0;
        follow_road_carried(r, r->carry_t, qt);
    }
    double jump = 0;
    for (int i = 0; i < 3; i++)
        jump += ((double)in->pos[i] - r->last_pos[i]) * ((double)in->pos[i] - r->last_pos[i]);
    memcpy(r->last_pos, in->pos, sizeof r->last_pos);
    if (!r->primed || !(dt <= LONG_GAP) || sqrt(jump) > snap || q_angle(qt, r->tq) > TURN_JUMP) {
        memcpy(r->q, qt, sizeof r->q), memcpy(r->tq, qt, sizeof r->tq);
        memset(r->w, 0, sizeof r->w);
        r->hs = h, r->hv = 0, r->off = 0, r->was_ground = on, r->primed = 1, r->carry_span = 0, r->err_on = 0;
        return 1;
    }
    if (r->primed == 1 && dt > 1e-6) {
        /* (render1-vk145) the second step after a fresh start gives the rates, as the follow's does (menu_follow_step): the
         * frame still the road's, turning at the road's rate, the height's tracker at the machine's. From rest instead, a
         * machine under way turned away from it at once (2 degrees at the cut of the way back into a demo race already
         * running, run b2a) */
        double it[4], d[4], rv[3];
        q_conj(r->tq, it);
        q_mul(qt, it, d);
        q_log(d, rv);
        for (int i = 0; i < 3; i++)
            r->w[i] = rv[i] / dt;
        memcpy(r->q, qt, sizeof r->q), memcpy(r->tq, qt, sizeof r->tq);
        r->hv = on && r->was_ground ? (h - r->hs) / dt : 0, r->hs = h;
        r->was_ground = on, r->primed = 2, r->err_on = 0;
        return 0;
    }
    if (dt > 0) {
        const int n = (int)ceil(dt / SUBSTEP - 1e-9);
        const double hh = dt / n;
        const double a = 1.0 / (k->turn_tau > 1e-4f ? k->turn_tau : 1e-4f), ay = 1.0 / (k->yaw_tau > 1e-4f ? k->yaw_tau : 1e-4f),
                     ah = 1.0 / (k->height_tau > 1e-4f ? k->height_tau : 1e-4f);
        for (int j = 0; j < n; j++) {
            /* the orientation: the target at the sub-step's start, its error split about the target's up (the
             * heading) and the rest (pitch and roll), as menu_follow_step */
            double tq[4], iq[4], d[4], rv[3], om[3], step[4];
            menu_quat_slerp(r->tq, qt, (double)j / n, tq);
            q_conj(r->q, iq);
            q_mul(tq, iq, d);
            q_log(d, rv);
            lag_on(rv, r->err, r->err_on);   /* (the lag continuous, as the follow's) */
            memcpy(r->err, rv, sizeof r->err), r->err_on = 1;
            const double up[3] = {2 * (tq[0] * tq[1] - tq[2] * tq[3]), 1 - 2 * (tq[0] * tq[0] + tq[2] * tq[2]), 2 * (tq[1] * tq[2] + tq[0] * tq[3])};
            const double dy = d3_dot(rv, up);
            double ey[3], er[3];
            for (int i = 0; i < 3; i++)
                ey[i] = dy * up[i], er[i] = rv[i] - ey[i];
            for (int i = 0; i < 3; i++)
                om[i] = (r->w[i] + 2 * a * er[i] + 2 * ay * ey[i]) * hh;
            q_exp(om, step);
            q_mul(step, r->q, r->q);
            q_norm(r->q);
            for (int i = 0; i < 3; i++)
                r->w[i] += (a * a * er[i] + ay * ay * ey[i]) * hh;
        }
        if (on) {
            if (!r->was_ground)                        /* landing: the height's tracker takes up where the bounce is */
                r->hs = h - r->off, r->hv = 0;
            for (int j = 0; j < n; j++) {
                const double e = h - r->hs;
                r->hs += (r->hv + 2 * ah * e) * hh;
                r->hv += ah * ah * e * hh;
            }
            const double m = k->max_off * in->s;
            r->off = m > 1e-9 ? m * tanh((h - r->hs) / m) : 0;
        } else
            r->off *= exp(-dt / (k->air_tau > 1e-4f ? k->air_tau : 1e-4f));
    }
    memcpy(r->tq, qt, sizeof r->tq);
    r->was_ground = on;
    return 0;
}

void menu_road_pose(const menu_road *r, const menu_road_in *in, double since, const menu_road_params *k, float pos[3],
                    double q[4])
{
    double qt[4], U[3], h;
    int on;
    road_target(in, k, qt, U, &h, &on);
    follow_road_carried(r, r->carry_t + (since > 0 ? since : 0), qt);
    double qs[4];
    memcpy(qs, r->primed ? r->q : qt, sizeof qs);
    if (r->primed && since > 0) {                      /* a picture between steps: the frame turned on at its rate */
        double rv[3], step[4];
        for (int i = 0; i < 3; i++)
            rv[i] = r->w[i] * since;
        q_exp(rv, step);
        q_mul(step, qs, qs);
        q_norm(qs);
    }
    /* held softly within max_turn of the road's frame */
    const double alim = (k->max_turn > 0.01f ? k->max_turn : 0.01f) * (3.14159265358979323846 / 180.0);
    held_turn(qt, qs, alim, r->err, r->primed && r->err_on, q);
    /* the place: the machine's, less the bounce taken out (along the frame's up) */
    float fr[3], fu[3], fb[3];
    menu_quat_to_axes(q, fr, fu, fb);
    const double off = r->primed ? r->off : 0;
    for (int i = 0; i < 3; i++)
        pos[i] = (float)(in->pos[i] - off * fu[i]);
}
