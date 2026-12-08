/* menu_camplan.c: THE ONE CAMERA PLANNER (menu_camplan.h; render1-vk145). Before it, menu.c had six planners for a change
 * of world's camera (the race start's swing, the drive's load, the way back, the retry, the retry past the reach, the live
 * fade's carry), each with its own copy of the pose history, the stand-in end, the late read, the lead, the lens shift's
 * ease, the field's blend, the clock and "landed". Their one law, here:
 *
 *   the camera at time t = CURVE(source moved on by its own motion, destination, share u = t / span), in the anchor's frame;
 *   the destination is a stand-in until read, then the curve to it as read (each frame: as it is at that frame) is blended in
 *   from the share it was first read at (smoothstep: place and speed unbroken); read late (past late_u) it is settled onto
 *   from the way instead, over `settle`, and the landing waits for that; over the last LEAD window the destination's own
 *   motion at the landing (its next step) is taken up, so the camera arrives MOVING with it; at u 1 it is the destination
 *   exactly. The CURVE: an orbit round the machine's side (r, height, azimuth about its up, the aim's offset slerped: never
 *   over or through it), the way round the source turns (or the short way), plus the shape's swing (A sin^2) and turns; an
 *   end inside the machine (first person) reached from behind it (a push into the cockpit at the end, a pull out at the
 *   start), both inside a straight slide. Rest to rest unless the source moves (its rate: the start's slope) or the lead.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <string.h>
#include "menu_camplan.h"
#include "menu_follow.h"   /* (menu_turn_near) */

#define PI 3.14159265358979323846
#define TURNING 0.1      /* rad/s: a source turning round the machine faster than this sets the way round */
#define KMAX 2.0         /* the share curve's start slope at most (ease: monotone for 0..2) */
#define DRIFT_FADE 0.3   /* the source's own motion off the path fades out over this share of the curve */
#define IN_BACK 11.0     /* an inside end is reached from this far behind its eye, along its aim made level, */
#define IN_UP 2.5        /* ... and this far above it */
#define IN_SWING 0.85    /* the orbit to that framing is at rest there at this share */
#define IN_PUSH 0.55     /* the push into the cockpit runs from this share to the end */
#define LEAD_S 0.5       /* seconds: the lead's window at the landing (at most half the span) */
#define LEAD_MIN_S 0.25  /* a lead read later than this before the landing is not taken: the camera lands at rest */
#define LEAD_HOLD_S 0.1  /* past the landing the lead's motion is carried and gone over ~2.5x this */
#define HIST_JUMP 2.0    /* an eye moving more than this in a frame (the machine's units): a cut of the camera */

/* ---- rotations ---- */
static void cpl_quat_of(const double R[3][3], double q[4])
{
    const double tr = R[0][0] + R[1][1] + R[2][2];
    if (tr > 0) {
        const double k = 0.5 / sqrt(tr + 1);
        q[0] = 0.25 / k, q[1] = (R[2][1] - R[1][2]) * k, q[2] = (R[0][2] - R[2][0]) * k, q[3] = (R[1][0] - R[0][1]) * k;
    } else if (R[0][0] > R[1][1] && R[0][0] > R[2][2]) {
        const double k = 2 * sqrt(1 + R[0][0] - R[1][1] - R[2][2]);
        q[0] = (R[2][1] - R[1][2]) / k, q[1] = 0.25 * k, q[2] = (R[0][1] + R[1][0]) / k, q[3] = (R[0][2] + R[2][0]) / k;
    } else if (R[1][1] > R[2][2]) {
        const double k = 2 * sqrt(1 + R[1][1] - R[0][0] - R[2][2]);
        q[0] = (R[0][2] - R[2][0]) / k, q[1] = (R[0][1] + R[1][0]) / k, q[2] = 0.25 * k, q[3] = (R[1][2] + R[2][1]) / k;
    } else {
        const double k = 2 * sqrt(1 + R[2][2] - R[0][0] - R[1][1]);
        q[0] = (R[1][0] - R[0][1]) / k, q[1] = (R[0][2] + R[2][0]) / k, q[2] = (R[1][2] + R[2][1]) / k, q[3] = 0.25 * k;
    }
    const double n = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++)
        q[i] /= n > 0 ? n : 1;
}
static void cpl_rot_of(const double q[4], double R[3][3])
{
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    R[0][0] = 1 - 2 * (y * y + z * z), R[0][1] = 2 * (x * y - w * z), R[0][2] = 2 * (x * z + w * y);
    R[1][0] = 2 * (x * y + w * z), R[1][1] = 1 - 2 * (x * x + z * z), R[1][2] = 2 * (y * z - w * x);
    R[2][0] = 2 * (x * z - w * y), R[2][1] = 2 * (y * z + w * x), R[2][2] = 1 - 2 * (x * x + y * y);
}
static void cpl_slerp(const double a[4], const double b0[4], double u, double o[4])
{
    double d = a[0] * b0[0] + a[1] * b0[1] + a[2] * b0[2] + a[3] * b0[3], b[4];
    for (int i = 0; i < 4; i++)
        b[i] = d < 0 ? -b0[i] : b0[i];   /* (the short way) */
    d = fabs(d);
    double wa = 1 - u, wb = u;
    if (d < 0.9995) {
        const double th = acos(d), sn = sin(th);
        wa = sin((1 - u) * th) / sn, wb = sin(u * th) / sn;
    }
    double n = 0;
    for (int i = 0; i < 4; i++)
        o[i] = wa * a[i] + wb * b[i], n += o[i] * o[i];
    n = sqrt(n);
    for (int i = 0; i < 4; i++)
        o[i] /= n > 0 ? n : 1;
}
static void cpl_qmul(const double a[4], const double b[4], double o[4])
{
    const double w = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3], x = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
                 y = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1], z = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
    o[0] = w, o[1] = x, o[2] = y, o[3] = z;
}
static void cpl_qlog(const double q0[4], double v[3])   /* a unit quaternion's rotation vector (the short way) */
{
    const double k = q0[0] < 0 ? -1 : 1, q[4] = {k * q0[0], k * q0[1], k * q0[2], k * q0[3]};
    const double s = sqrt(q[1] * q[1] + q[2] * q[2] + q[3] * q[3]), a = 2 * atan2(s, q[0]);
    for (int i = 0; i < 3; i++)
        v[i] = s > 1e-12 ? q[1 + i] / s * a : 2 * q[1 + i];
}
static void cpl_qexp(const double v[3], double q[4])
{
    const double a = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), c = cos(0.5 * a), s = a > 1e-12 ? sin(0.5 * a) / a : 0.5;
    q[0] = c, q[1] = s * v[0], q[2] = s * v[1], q[3] = s * v[2];
}
/* the turn from a to b in a's own frame (b = a exp(v)) */
static void cpl_qdiff(const double a[4], const double b[4], double v[3])
{
    const double ai[4] = {a[0], -a[1], -a[2], -a[3]};
    double d[4];
    cpl_qmul(ai, b, d);
    cpl_qlog(d, v);
}
/* the camera's axes (columns x, y, back) looking from eye p at the machine's place, the machine's up (y) kept up */
static void cpl_lookat(const double p[3], double L[3][3])
{
    double z[3], x[3], y[3], n = sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    for (int i = 0; i < 3; i++)
        z[i] = n > 1e-9 ? p[i] / n : (i == 2);
    x[0] = z[2], x[1] = 0, x[2] = -z[0];
    n = sqrt(x[0] * x[0] + x[2] * x[2]);
    if (n < 1e-6)
        x[0] = 1, x[2] = 0, n = 1;
    x[0] /= n, x[2] /= n;
    y[0] = z[1] * x[2] - z[2] * x[1], y[1] = z[2] * x[0] - z[0] * x[2], y[2] = z[0] * x[1] - z[1] * x[0];
    for (int i = 0; i < 3; i++)
        L[i][0] = x[i], L[i][1] = y[i], L[i][2] = z[i];
}

/* ---- the anchor's frame: its drawn pose made rigid (place, axes right, up, back; the scale its up column's length) ---- */
typedef struct { double o[3], r[3][3], s; } frame;
static int cpl_frame_of(const float pose[12], frame *f)
{
    double up[3], back[3], x[3], y[3];
    for (int i = 0; i < 3; i++)
        up[i] = pose[4 * i + 1], back[i] = pose[4 * i + 2], f->o[i] = pose[4 * i + 3];
    const double s = sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]), b = sqrt(back[0] * back[0] + back[1] * back[1] + back[2] * back[2]);
    if (!(s > 1e-6) || !(s < 1e6) || !(b > 1e-9))
        return 0;
    for (int i = 0; i < 3; i++)
        up[i] /= s, back[i] /= b;
    x[0] = up[1] * back[2] - up[2] * back[1], x[1] = up[2] * back[0] - up[0] * back[2], x[2] = up[0] * back[1] - up[1] * back[0];
    const double n = sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (!(n > 1e-9))
        return 0;
    for (int i = 0; i < 3; i++)
        x[i] /= n;
    y[0] = back[1] * x[2] - back[2] * x[1], y[1] = back[2] * x[0] - back[0] * x[2], y[2] = back[0] * x[1] - back[1] * x[0];
    for (int i = 0; i < 3; i++)
        f->r[i][0] = x[i], f->r[i][1] = y[i], f->r[i][2] = back[i];
    f->s = s;
    return 1;
}
int cp_local_of(const float pose[12], const float view[12], double tanv, cp_local *l)
{
    frame f;
    if (!cpl_frame_of(pose, &f) || !(tanv > 0))
        return 0;
    double e[3], C[3][3], Q[3][3];   /* the eye; the camera's axes in the world (columns: the view's rows) */
    for (int i = 0; i < 3; i++)
        e[i] = -((double)view[i] * view[3] + (double)view[4 + i] * view[7] + (double)view[8 + i] * view[11]);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            C[i][j] = view[4 * j + i];
    for (int i = 0; i < 3; i++)       /* Q = Rf^T C, p = Rf^T (e - o) / s */
        for (int j = 0; j < 3; j++)
            Q[i][j] = f.r[0][i] * C[0][j] + f.r[1][i] * C[1][j] + f.r[2][i] * C[2][j];
    for (int i = 0; i < 3; i++)
        l->p[i] = (f.r[0][i] * (e[0] - f.o[0]) + f.r[1][i] * (e[1] - f.o[1]) + f.r[2][i] * (e[2] - f.o[2])) / f.s;
    cpl_quat_of(Q, l->q);
    l->tan = tanv;
    return isfinite(l->p[0] + l->p[1] + l->p[2] + l->q[0]);
}
int cp_view_of(const float pose[12], const cp_local *l, float view[12], float eye[3])
{
    frame f;
    if (!cpl_frame_of(pose, &f))
        return 0;
    double Q[3][3], C[3][3], e[3];
    cpl_rot_of(l->q, Q);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            C[i][j] = f.r[i][0] * Q[0][j] + f.r[i][1] * Q[1][j] + f.r[i][2] * Q[2][j];
    for (int i = 0; i < 3; i++)
        e[i] = f.o[i] + f.s * (f.r[i][0] * l->p[0] + f.r[i][1] * l->p[1] + f.r[i][2] * l->p[2]);
    for (int r = 0; r < 3; r++) {
        for (int j = 0; j < 3; j++)
            view[4 * r + j] = (float)C[j][r];
        view[4 * r + 3] = (float)-(C[0][r] * e[0] + C[1][r] * e[1] + C[2][r] * e[2]);
        eye[r] = (float)e[r];
    }
    return isfinite(e[0] + e[1] + e[2]);
}
double cp_radius(const cp_local *l) { return sqrt(l->p[0] * l->p[0] + l->p[1] * l->p[1] + l->p[2] * l->p[2]); }

/* ---- the orbit's coordinates: distance r, height y, horizontal radius h, azimuth phi (atan2(x, z)), the aim's offset d from
 * "look at the machine with its up kept up" (D = L^T Q), the field ---- */
typedef struct { double r, y, h, phi, d[4], tan; } orb;
static void cpl_orb_of(const cp_local *l, orb *o)
{
    o->r = cp_radius(l);
    o->y = l->p[1], o->h = sqrt(l->p[0] * l->p[0] + l->p[2] * l->p[2]);
    o->phi = atan2(l->p[0], l->p[2]);
    double L[3][3], Q[3][3], D[3][3];
    cpl_lookat(l->p, L);
    cpl_rot_of(l->q, Q);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            D[i][j] = L[0][i] * Q[0][j] + L[1][i] * Q[1][j] + L[2][i] * Q[2][j];
    cpl_quat_of(D, o->d);
    o->tan = l->tan;
}
static void cpl_of_orb(const orb *o, cp_local *l)
{
    const double h = sqrt(fmax(0.0, o->r * o->r - o->y * o->y));
    l->p[0] = h * sin(o->phi), l->p[1] = o->y, l->p[2] = h * cos(o->phi);
    double L[3][3], D[3][3], Q[3][3];
    cpl_lookat(l->p, L);
    cpl_rot_of(o->d, D);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            Q[i][j] = L[i][0] * D[0][j] + L[i][1] * D[1][j] + L[i][2] * D[2][j];
    cpl_quat_of(Q, l->q);
    l->tan = o->tan;
}
static double cpl_wrap(double a)
{
    while (a > PI)
        a -= 2 * PI;
    while (a <= -PI)
        a += 2 * PI;
    return a;
}
void cp_orbit_words(const cp_local *l, double *r, double *y, double *phi_deg, double *fov_deg)
{
    orb o;
    cpl_orb_of(l, &o);
    *r = o.r, *y = o.y, *phi_deg = o.phi * 180 / PI, *fov_deg = 2 * atan(o.tan) * 180 / PI;
}
/* the share curve from 0 to 1 starting with slope k (and no acceleration), ending at rest: S'(x) = (1 - x)^2 (k + 2k x +
 * (30 - 15k) x^2), monotone for 0 <= k <= 2; k = 0 is smootherstep */
static double cpl_ease(double x, double k)
{
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * (k + x * x * ((10 - 6 * k) + x * ((-15 + 8 * k) + x * (6 - 3 * k))));
}
static double cpl_smooth(double x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
/* (render1-vk153) a cubic bezier share curve from (0, 0) to (1, 1) through (e0, e1), (e2, e3): the share at x (Newton on the
 * curve's x, as menu.c's bezier) and its slope at the start (e1 / e0) */
static double cpl_bezier(double x, const double e[4])
{
    if (x <= 0)
        return 0;
    if (x >= 1)
        return 1;
    double t = x;
    for (int i = 0; i < 14; i++) {
        const double bx = 3 * (1 - t) * (1 - t) * t * e[0] + 3 * (1 - t) * t * t * e[2] + t * t * t - x;
        const double dx = 3 * (1 - t) * (1 - t) * e[0] + 6 * (1 - t) * t * (e[2] - e[0]) + 3 * t * t * (1 - e[2]);
        if (fabs(dx) < 1e-9)
            break;
        t -= bx / dx;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
    }
    return 3 * (1 - t) * (1 - t) * t * e[1] + 3 * (1 - t) * t * t * e[3] + t * t * t;
}
static double cpl_bezier_k(const double e[4]) { return e[0] > 1e-6 ? e[1] / e[0] : e[1] > 0 ? KMAX : 0; }
/* the shape's share at x: the bezier's, or the planner's own (start slope k) */
static double cpl_share_curve(double x, double k, const cp_shape *sh)
{
    if (sh && sh->eased)
        return x < 0 ? 0 : x > 1 ? 1 : x;
    if (sh && sh->ease_on)
        return cpl_bezier(x, sh->ease);
    return cpl_ease(x, k);
}
/* the integral of 1 - smoothstep(s / DRIFT_FADE): the source's own motion carried at full speed at the start, gone by the fade's end */
static double cpl_fade(double x)
{
    const double w = DRIFT_FADE;
    if (x <= 0)
        return 0;
    if (x >= w)
        return 0.5 * w;
    const double X = x / w;
    return x - w * (X * X * X - 0.5 * X * X * X * X);
}
/* the orbit from a to b at share X (T seconds the whole), from the source's own motion `rate` at its start: the eased share
 * starts at the source's own rate along the path (k), the rest of its motion carried and faded out (fade, times 1 - share, so
 * gone with no speed at the end); the shape's turns added to the way round and its swing (A sin^2 of the share) out to the
 * side the source turns to and back: no rate at either end */
static void cpl_orbit(const cp_local *a, const cp_local *b, double X, double T, const cp_rate *rate, const cp_shape *sh, double *way,
                      double *aphi, double *aim, cp_local *o)
{
    orb A, B, O;
    cpl_orb_of(a, &A), cpl_orb_of(b, &B);
    if (A.h < 1e-3 * A.r)   /* (an end's eye straight above or under the machine: no azimuth of its own) */
        A.phi = B.phi;
    if (B.h < 1e-3 * B.r)
        B.phi = A.phi;
    if (aphi) {   /* (render1-vk164: a live source's azimuth unwrapped from view to view: see cp_plan.aphi) */
        if (isfinite(*aphi))
            A.phi += 2 * PI * round((*aphi - A.phi) / (2 * PI));
        *aphi = A.phi;
    }
    double dphi = cpl_wrap(B.phi - A.phi);
    const int moving = rate && rate->on;
    const double side = moving && rate->phi < 0 ? -1 : 1;
    if (moving && !(sh && sh->short_way) && fabs(rate->phi) > TURNING) {   /* (the way round the source turns) */
        if (rate->phi > 0 && dphi < 0)
            dphi += 2 * PI;
        else if (rate->phi < 0 && dphi > 0)
            dphi -= 2 * PI;
    }
    if (sh && sh->turns != 0)
        dphi += 2 * PI * sh->turns * side;
    if (way) {   /* (two live ends: the way round nearest the last view's, never the other side's in a frame) */
        if (isfinite(*way))
            dphi += 2 * PI * round((*way - dphi) / (2 * PI));
        *way = dphi;
    }
    const double dr = B.r - A.r, dy = B.y - A.y, dt = B.tan - A.tan;
    double Lv[3];
    cpl_qdiff(A.d, B.d, Lv);   /* (the offset's whole turn, in A's own frame: cpl_slerp(A, B, s) = A exp(s Lv)) */
    if (aim) {   /* (render1-vk168: kept from view to view as the way round: see cp_plan.aim) */
        menu_turn_near(Lv, aim);
        memcpy(aim, Lv, sizeof Lv);
    }
    double k = 0, vr = 0, vy = 0, vp = 0, vt = 0, vw[3] = {0, 0, 0};
    if (moving) {
        vr = rate->r * T, vy = rate->y * T, vp = rate->phi * T, vt = rate->tan * T;
        for (int i = 0; i < 3; i++)
            vw[i] = rate->w[i] * T;
        const double h2 = A.h * A.h, den = dr * dr + dy * dy + h2 * dphi * dphi;
        if (den > 1e-9)
            k = (vr * dr + vy * dy + h2 * vp * dphi) / den;
        k = k < 0 ? 0 : k > KMAX ? KMAX : k;
        if (sh && sh->ease_on)
            k = cpl_bezier_k(sh->ease);   /* (the curve's own start slope: the rest of the source's motion carried on it) */
        else if (sh && sh->eased)
            k = 0;
    }
    const double S = cpl_share_curve(X, k, sh), G = cpl_fade(X < 0 ? 0 : X > 1 ? 1 : X) * (1 - S);
    O.r = A.r + dr * S + (vr - k * dr) * G;
    O.y = A.y + dy * S + (vy - k * dy) * G;
    O.phi = A.phi + dphi * S + (vp - k * dphi) * G;
    if (sh && sh->log_r && A.r > 1e-3 && B.r > 1e-3) {
        /* (render1-vk149, the title flights' shape: title_blend's, as numbers) the distance on a log scale, so a far camera
         * closes in steadily; the way round and the height's angle turned only within turn_within times the destination's
         * distance (further out it closes in along its own line of sight to the machine, which is clear); the motion terms
         * as above (none for two live ends) */
        const double la = log(A.r), lb = log(B.r), ld = la + (lb - la) * S;
        double ut = S;
        if (sh->turn_within > 0) {
            /* (render1-vk153) from a source further out, the turn starts where the distance crosses turn_within, mid-way
             * at speed: cubed there, so it starts from rest with no push (linear, its rate jumped from none at that frame:
             * 1.5 units, 4.2 degrees in part b's START, step 398; squared, its push: 0.12 units, 0.34 degrees; a power
             * under 2, a lobby START from 54 units: 1.1 units). A source within it turns from the way's start, which is at
             * rest: the share's power goes from 1 (half turn_within or nearer) to 3 (at turn_within), so a live source
             * crossing it (X's: the game's camera) never jumps */
            const double lw = log(sh->turn_within * B.r);
            if (la > lw) {
                ut = fabs(lw - lb) > 1e-6 ? (lw - ld) / (lw - lb) : S;
                ut = ut < 0 ? 0 : ut > 1 ? 1 : ut;
                ut = ut * ut * ut;
            } else {
                const double q = 1 + 2 * fmax(0.0, fmin(1.0, (la - lw + log(2.0)) / log(2.0)));
                ut = pow(S < 0 ? 0 : S > 1 ? 1 : S, q);
            }
        }
        const double ea = asin(fmax(-1.0, fmin(1.0, A.y / A.r))), eb = asin(fmax(-1.0, fmin(1.0, B.y / B.r)));
        /* (the height from the path's own distance: the source's motion in r and in y each carried once; from O.r it had
         * the distance's rate in the height twice) */
        const double rp = exp(ld);
        O.r = rp + (vr - k * dr) * G;
        O.y = rp * sin(ea + (eb - ea) * ut) + (vy - k * dy) * G;
        O.phi = A.phi + dphi * ut + (vp - k * dphi) * G;
    }
    if (sh && sh->swing != 0) {
        const double s = sin(PI * S);
        O.phi += 0.5 * sh->swing * PI / 180 * side * s * s;
    }
    O.tan = A.tan + dt * S + (vt - k * dt) * G;
    const double rmin = 0.5 * fmin(A.r, B.r);
    O.r = O.r > rmin ? O.r : rmin;
    O.y = O.y > O.r ? O.r : O.y < -O.r ? -O.r : O.y;
    O.tan = O.tan > 0.01 ? O.tan : 0.01;
    double vs[3], vg[3], es[4], eg[4], t1[4];
    for (int i = 0; i < 3; i++)
        vs[i] = Lv[i] * S, vg[i] = (vw[i] - k * Lv[i]) * G;
    cpl_qexp(vs, es), cpl_qexp(vg, eg);
    cpl_qmul(A.d, es, t1);
    cpl_qmul(t1, eg, O.d);
    cpl_of_orb(&O, o);
}
/* two framings blended straight (the eye on a line, the turn by slerp, the field by its tangent) */
static void cpl_blend(const cp_local *a, const cp_local *b, double w, cp_local *o)
{
    for (int i = 0; i < 3; i++)
        o->p[i] = a->p[i] + (b->p[i] - a->p[i]) * w;
    cpl_slerp(a->q, b->q, w, o->q);
    o->tan = a->tan + (b->tan - a->tan) * w;
}
void cp_mix(const cp_local *a, const cp_local *b, double w, cp_local *o)
{
    if (cp_radius(a) < CP_IN_R || cp_radius(b) < CP_IN_R) {
        cpl_blend(a, b, w, o);
        return;
    }
    orb A, B, M;
    cpl_orb_of(a, &A), cpl_orb_of(b, &B);
    M.r = A.r + (B.r - A.r) * w, M.y = A.y + (B.y - A.y) * w, M.phi = A.phi + cpl_wrap(B.phi - A.phi) * w;
    M.tan = A.tan + (B.tan - A.tan) * w, M.h = 0;
    cpl_slerp(A.d, B.d, w, M.d);
    cpl_of_orb(&M, o);
}
/* THE CURVE from a to b at share x (T seconds the whole). An end inside the machine (the first person view: looking from
 * the front at the machine and turning to look ahead from inside it, the camera looked sideways and the machine left the
 * picture, run after1fp) is reached from behind: the orbit goes to a framing behind and above that eye looking at the
 * machine (at rest there by IN_SWING), and from IN_PUSH the eye goes straight into the cockpit and the aim turns ahead
 * (smootherstep: no acceleration at either end); an inside start is the same backwards (pulled out first); both inside, a
 * straight slide */
static void cpl_curve(const cp_local *a, const cp_local *b, double x, double T, const cp_rate *rate, const cp_shape *sh, double *way,
                      double *aphi, double *aim, cp_local *o)
{
    const double ra = cp_radius(a), rb = cp_radius(b);
    if (ra < CP_IN_R && rb < CP_IN_R) {
        cpl_blend(a, b, cpl_share_curve(x, 0, sh), o);
        return;
    }
    if (ra < CP_IN_R) {   /* (pulled out of the cockpit first: the push, backwards in time; its way round its own) */
        cp_shape m;
        if (sh)
            m = *sh, m.turns = -sh->turns;
        cpl_curve(b, a, 1 - x, T, NULL, sh ? &m : NULL, NULL, NULL, NULL, o);
        return;
    }
    if (!(rb < CP_IN_R)) {
        cpl_orbit(a, b, x, T, rate, sh, way, aphi, aim, o);
        return;
    }
    double B[3][3], f[3], L[3][3];
    cpl_rot_of(b->q, B);
    f[0] = B[0][2], f[1] = 0, f[2] = B[2][2];   /* (the camera's back axis, made level in the machine's frame) */
    double n = sqrt(f[0] * f[0] + f[2] * f[2]);
    if (n < 1e-6)
        f[0] = 0, f[2] = 1, n = 1;
    cp_local v = *b;
    v.p[0] = b->p[0] + IN_BACK * f[0] / n, v.p[1] = b->p[1] + IN_UP, v.p[2] = b->p[2] + IN_BACK * f[2] / n;
    cpl_lookat(v.p, L);
    cpl_quat_of(L, v.q);
    const double s2 = cpl_ease((x - IN_PUSH) / (1 - IN_PUSH), 0);
    cp_local w;
    cpl_orbit(a, &v, x / IN_SWING, T * IN_SWING, rate, sh, way, aphi, aim, &w);
    for (int i = 0; i < 3; i++)
        o->p[i] = w.p[i] + (b->p[i] - w.p[i]) * s2;
    cpl_slerp(w.q, b->q, s2, o->q);
    o->tan = w.tan + (b->tan - w.tan) * s2;
}

/* ---- the plan ---- */
void cp_begin(cp_plan *p, const cp_shape *sh, const cp_local *from, const cp_rate *rate, const cp_local *stand)
{
    memset(p, 0, sizeof *p);
    p->sh = *sh;
    if (!(p->sh.span > 1e-3))
        p->sh.span = 1e-3;
    p->from = *from;
    if (rate)
        p->rate = *rate;
    p->stand = stand ? *stand : *from;
    p->way = NAN, p->aphi = NAN, p->aim[0] = p->aim[1] = p->aim[2] = NAN;
    p->on = 1;
}
void cp_put_behind(const cp_local *l, double tanv, cp_local *o)
{
    orb O;
    cpl_orb_of(l, &O);
    if (!(O.r < CP_IN_R))
        O.phi = cos(O.phi) >= 0 ? 0 : PI, O.tan = tanv;
    cpl_of_orb(&O, o);
}
#define RD_CARRY_S 0.25   /* (render1-vk168) s: a destination that stood is carried on by its own last step this long at most */
double cp_share(const cp_plan *p, double t)
{
    const double x = t / p->sh.span;
    return x < 0 ? 0 : x > 1 ? 1 : x;
}
void cp_read(cp_plan *p, double t, const cp_local *dest, const cp_local *next)
{
    if (!p->on || !dest || !(dest->tan > 0))
        return;
    const double u = cp_share(p, t);
    if (!p->real_on) {
        p->u_real = u;
        if (u <= 0)
            p->stand = *dest;   /* (read before the curve moved: it is the curve's end itself) */
        if (p->sh.late_u > 0 && u >= p->sh.late_u)
            p->late = 1, p->late_t0 = t;
    }
    /* (render1-vk168) THE DESTINATION AS IT IS AT THIS FRAME, ALSO WHERE THE RACE BEHIND STOOD. A read equal to the last one
     * (its frame not stepped: a watched race waiting on its inputs) is the last read carried on by its own last step, as a
     * source is (cp_carry), for at most RD_CARRY_S: held as read, ours landed on it and stood with it while the race behind
     * stood, and the race caught up its steps at once just before the cut: 0.33 units, 7.6 degrees in the plan's last frame,
     * 6.3 degrees at SPECTATE's cut (run g2mo1 frames 2816-2822; c3mo1's 2.16 degrees the same). A destination at rest reads
     * equal steps of nothing: carried, it stays */
    if (p->real_on && p->rd_n && !memcmp(dest, &p->rd1, sizeof *dest)) {
        const double dt = p->rd_t1 - p->rd_t0, k = t - p->rd_t1;
        if (p->rd_n >= 2 && dt > 1e-6 && k > 0)
            cp_carry(&p->rd0, &p->rd1, 1 + fmin(k, RD_CARRY_S) / dt, &p->real);
        else
            p->real = *dest;
    } else {
        if (p->rd_n)
            p->rd0 = p->rd1, p->rd_t0 = p->rd_t1;
        p->rd1 = *dest, p->rd_t1 = t, p->rd_n++;
        p->real = *dest;
    }
    p->real_on = 1;
    {   /* (the way round to it, nearest the last read's: cpl_orbit keeps it) */
        cp_local o;
        double ap = p->aphi;
        cpl_curve(&p->from, &p->real, u, p->sh.span, &p->rate, &p->sh, &p->way, &ap, p->aim, &o);
    }
    if (!next || !(next->tan > 0) || p->late)
        return;
    double w[3];   /* the destination's own motion at the landing: its next step from it, per second */
    cpl_qdiff(dest->q, next->q, w);
    for (int i = 0; i < 3; i++)
        p->lv[i] = (next->p[i] - dest->p[i]) / CP_FIELD_S, p->lw[i] = w[i] / CP_FIELD_S;
    p->ltan = (next->tan - dest->tan) / CP_FIELD_S;
    if (!p->lead_on && t <= p->sh.span - fmin(LEAD_MIN_S, 0.5 * p->sh.span))
        p->lead_on = 1, p->lead_t = t;
}
/* the lead: an offset riding on the curve, the destination's motion times g(t) = -(Te - t) w(x) over the window (w
 * smootherstep from its start, or from the time the lead was read): g 0 and g' 0 at the window's start, g 0 and g' 1 at the
 * landing Te: the camera comes in along the destination's own motion and moves at its speed as it takes over. Past Te
 * g(s) = s exp(-(s / LEAD_HOLD_S)^2): the motion carried on and gone */
static void cpl_lead(const cp_plan *p, double t, cp_local *l)
{
    if (!p->lead_on)
        return;
    const double Te = p->sh.span;
    double g;
    if (t <= Te) {
        const double ws = fmax(Te - fmin(LEAD_S, 0.5 * Te), p->lead_t), W = Te - ws;
        if (!(W > 0) || t <= ws)
            return;
        g = -(Te - t) * cpl_ease((t - ws) / W, 0);
    } else {
        const double x = (t - Te) / LEAD_HOLD_S;
        g = (t - Te) * exp(-x * x);
    }
    double v[3], e[4], q[4];
    for (int i = 0; i < 3; i++)
        l->p[i] += p->lv[i] * g, v[i] = p->lw[i] * g;
    cpl_qexp(v, e);
    cpl_qmul(l->q, e, q);
    memcpy(l->q, q, sizeof q);
    l->tan += p->ltan * g;
}
int cp_at(const cp_plan *p, double t, cp_local *out, double *shift)
{
    if (!p->on || !(p->from.tan > 0))
        return 0;
    const double T = p->sh.span, u = cp_share(p, t);
    cp_local l;
    double ws = p->way, ap = p->aphi, as[3] = {p->aim[0], p->aim[1], p->aim[2]};   /* (a live source: the way round kept for the stand-in too: cp_live) */
    cpl_curve(&p->from, &p->stand, u, T, &p->rate, &p->sh, p->live && isfinite(ws) ? &ws : NULL, p->live ? &ap : NULL, p->live ? as : NULL, &l);
    if (p->real_on && p->late) {
        /* (read late: settled onto from the way, rest to rest in the orbit's coordinates) */
        const double w = cpl_ease((t - p->late_t0) / (p->sh.settle > 1e-3 ? p->sh.settle : 1e-3), 0);
        cp_local o;
        cp_mix(&l, &p->real, w, &o);
        l = o;
    } else if (p->real_on) {
        /* the curve to the destination as read, blended in from the share it was first read at (from nothing and with no speed
         * of its own there: place and speed unbroken); at the end the destination exactly */
        cp_local r, o;
        double way = p->way, ar = p->aphi, aa[3] = {p->aim[0], p->aim[1], p->aim[2]};   /* (the way round as the reads kept it) */
        cpl_curve(&p->from, &p->real, u, T, &p->rate, &p->sh, &way, p->live ? &ar : NULL, aa, &r);
        const double w = p->u_real < 1 ? cpl_smooth((u - p->u_real) / (1 - p->u_real)) : 1;
        cpl_blend(&l, &r, p->u_real <= 0 ? 1 : w, &o);
        l = o;
    }
    cpl_lead(p, t, &l);
    *out = l;
    if (shift)
        *shift = p->sh.shift0 + (p->sh.shift1 - p->sh.shift0) * cpl_smooth(u);
    return 1;
}
int cp_between(const cp_local *a, const cp_local *b, double s, const cp_shape *sh, double *way, cp_local *out)
{
    if (!(a->tan > 0) || !(b->tan > 0))
        return 0;
    cpl_curve(a, b, s < 0 ? 0 : s > 1 ? 1 : s, sh && sh->span > 0 ? sh->span : 1, NULL, sh, way, NULL, NULL, out);
    return isfinite(out->p[0] + out->p[1] + out->p[2] + out->q[0] + out->tan);
}
void cp_live(cp_plan *p, double t, const cp_local *src)
{
    if (!p->on || !src || !(src->tan > 0))
        return;
    p->from = *src, p->rate.on = 0, p->live = 1;
    cp_local o;   /* (the way round to the end the curve goes to now, nearest the last view's: cpl_orbit keeps it) */
    cpl_curve(&p->from, p->real_on ? &p->real : &p->stand, cp_share(p, t), p->sh.span, &p->rate, &p->sh, &p->way, &p->aphi, p->aim, &o);
}
void cp_carry(const cp_local *a, const cp_local *b, double x, cp_local *o)
{
    double v[3], e[4], q[4];
    cpl_qdiff(a->q, b->q, v);   /* (b = a exp(v): x of it, x past 1 the step carried on) */
    for (int i = 0; i < 3; i++)
        o->p[i] = a->p[i] + (b->p[i] - a->p[i]) * x, v[i] *= x;
    cpl_qexp(v, e);
    cpl_qmul(a->q, e, q);
    memcpy(o->q, q, sizeof q);
    o->tan = a->tan + (b->tan - a->tan) * x;
    o->tan = o->tan > 0.01 ? o->tan : 0.01;
}
int cp_landed(const cp_plan *p, double t)
{
    if (!p->on || !(p->from.tan > 0))
        return 1;
    if (!p->real_on)
        return p->never;
    return !p->late || t >= p->late_t0 + p->sh.settle - 1e-9;
}

/* ---- the source's own motion (the coordinator's task 2: the camera moved at START, 0.087 units and 0.54 degrees a frame in
 * the machine's frame, and the curve started from rest: it stopped for ~10 frames and then sped up). Each drawn view of the
 * source is kept in the machine's frame; at the start its motion is its last step (cp_rate_at; render1-vk153) ---- */
void cp_history_add(cp_history *h, int seat, const cp_local *l, double now)
{
    if (!l) {
        h->n = 0;
        return;
    }
    if (h->n) {
        /* (a jump: off the way the last two views go, by more than HIST_JUMP; a fast camera's steps themselves are no jump: a
         * far chase view receding 5 units a frame lost its history each frame, and the drive's load started it standing) */
        const int k = (h->at + CP_HIST - 1) % CP_HIST, k1 = (h->at + CP_HIST - 2) % CP_HIST;
        const double dt = now - h->t[k];
        double d2 = 0;
        for (int i = 0; i < 3; i++) {
            const double pred = h->n >= 2 ? h->l[k].p[i] + (h->l[k].p[i] - h->l[k1].p[i]) * (dt / fmax(h->t[k] - h->t[k1], 1e-6))
                                          : h->l[k].p[i];
            d2 += (l->p[i] - pred) * (l->p[i] - pred);
        }
        /* (with one view only, no way yet: a step within a quarter of the camera's distance is its motion) */
        const double lim = h->n >= 2 ? HIST_JUMP : fmax(HIST_JUMP, 0.25 * cp_radius(&h->l[k]));
        if (!(dt > 0 && dt < 0.1) || d2 > lim * lim || h->seat != seat)
            h->n = 0;
    }
    h->seat = seat, h->t[h->at] = now, h->l[h->at] = *l;
    h->at = (h->at + 1) % CP_HIST;
    if (h->n < CP_HIST)
        h->n++;
}
int cp_rate_at(const cp_history *h, double now, cp_rate *rate, cp_local *from)
{
    memset(rate, 0, sizeof *rate);
    if (h->n < 2)
        return 0;
    const int k0 = (h->at + CP_HIST - 1) % CP_HIST, k1 = (h->at + CP_HIST - 2) % CP_HIST;
    const double t0 = h->t[k0], dts = t0 - h->t[k1];
    if (!(dts > 1e-6))
        return 0;
    orb N, P;
    cpl_orb_of(&h->l[k0], &N);
    cpl_orb_of(&h->l[k1], &P);
    /* (render1-vk153) the source's motion is its LAST STEP: the two newest views, per second. The check (and the eye) see a
     * hand-over's jump against the source's own last step (a steady camera's next frame is its last one's step again), so a
     * curve carrying on by that step starts with no jump; a fit over the last 0.14 s (render1-vk145) carried its mean, the
     * motion of ~0.07 s before: on a source speeding up (part b's START: the game's camera on a machine the Restore lifts
     * back) 0.2 units a frame short, on the page's own sweep at a race start 0.3 units, 1.8 degrees off at the way's first
     * frame. The carried motion fades out over the way's first share (DRIFT_FADE), so a rough last step is gone smoothly */
    double w[3];
    cpl_qdiff(P.d, N.d, w);   /* (the newest's turn from the one before, in the one before's frame) */
    double slope[7] = {(N.r - P.r) / dts, (N.y - P.y) / dts, cpl_wrap(N.phi - P.phi) / dts, (N.tan - P.tan) / dts, w[0] / dts,
                       w[1] / dts, w[2] / dts};
    rate->r = slope[0], rate->y = slope[1], rate->phi = slope[2], rate->tan = slope[3];
    for (int i = 0; i < 3; i++)
        rate->w[i] = slope[4 + i];
    const double speed = sqrt(rate->r * rate->r + rate->y * rate->y + N.h * N.h * rate->phi * rate->phi),
                 turn = sqrt(rate->w[0] * rate->w[0] + rate->w[1] * rate->w[1] + rate->w[2] * rate->w[2]);
    /* (a sane motion, only garbage refused: a cut is the history's own (HIST_JUMP). render1-vk153: a fixed 60 units/s left the
     * lobby's START from a receding far view, 56 units off, at rest: 1.0 units at its first frame; 60 + 4 r units/s and 8
     * rad/s left a lobby race start from the menu's camera over a spinning machine (2.8 units, 18 rad/s a frame in its frame)
     * at rest: 2.66 units, 16 degrees at the hand-over, run l11 g2 frame 3871) */
    if (!isfinite(speed + turn + rate->tan) || speed > 300.0 + 20.0 * N.r || turn > 40.0)
        return 0;
    rate->on = 1;
    double dt = now - t0;
    dt = dt < 0 ? 0 : dt > 0.05 ? 0.05 : dt;
    orb O = N;
    O.r += rate->r * dt, O.y += rate->y * dt, O.phi += rate->phi * dt, O.tan += rate->tan * dt;
    O.y = O.y > O.r ? O.r : O.y < -O.r ? -O.r : O.y;
    double v[3] = {rate->w[0] * dt, rate->w[1] * dt, rate->w[2] * dt}, e[4];
    cpl_qexp(v, e);
    cpl_qmul(N.d, e, O.d);
    cpl_of_orb(&O, from);
    return 1;
}
