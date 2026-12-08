/* menu_follow.h: the menu camera's follow of the machine, smoothed (README.md, "The camera").
 *
 * The raw frame is the matrix the game draws the followed machine's body with: its place, its turn and every hit's
 * wobble and shake. The follow keeps a smoothed copy of that frame: a critically damped tracker on the position and
 * one on the orientation (a quaternion; its heading and its pitch and roll each with a time constant of its own), each
 * with a velocity estimate, so a machine going straight or
 * turning at a steady rate is followed with no lag on average, while what changes faster than the time constant (a
 * hit's wobble, a wall scrape's shake, the body's tilt jolts) is filtered out. It is driven by elapsed time only
 * (fixed sub-steps of at most 1/960 s), so it behaves the same at any rate of pictures. Pure math: no game memory.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_FOLLOW_H
#define MENU_FOLLOW_H

typedef struct menu_follow_params {
    float pos_tau;      /* s: the position tracker's time constant (its double pole at 1/pos_tau) */
    float turn_tau;     /* s: the orientation tracker's, for pitch and roll (the hits' wobble, the body's shake) */
    float yaw_tau;      /* s: ... for the turn about the machine's up axis (its heading: steering, less shake) */
    float max_off;      /* world units: the smoothed place is never further than this from the machine's */
    float max_turn;     /* degrees: the smoothed turn is never further than this from the machine's */
    float snap;         /* world units: a jump further than this (a course switch, a respawn) starts afresh */
} menu_follow_params;

typedef struct menu_follow {
    int primed;         /* 0 nothing yet, 1 one raw frame seen (the next gives the velocity), 2 tracking */
    double p[3], v[3];  /* the smoothed position and its velocity */
    double q[4], w[3];  /* the smoothed orientation (x y z w) and its angular velocity (world frame, rad/s) */
    double raw_p[3], raw_q[4];   /* the last raw frame (the sub-steps' targets go from it to the new one) */
    double err[3];      /* (render1-vk164) the orientation's last error, target from smoothed, the way round it has been going */
    int err_on;
} menu_follow;

/* a rotation's quaternion from its matrix's columns (right, up, back: orthonormal, right-handed), and back */
void menu_quat_from_axes(const float right[3], const float up[3], const float back[3], double q[4]);
void menu_quat_to_axes(const double q[4], float right[3], float up[3], float back[3]);
/* from a to b by t, the short way */
void menu_quat_slerp(const double a[4], const double b[4], double t, double out[4]);

void menu_follow_reset(menu_follow *f);
/* one picture: the machine's raw place and orientation now, the time since the last call; out: the smoothed ones */
void menu_follow_step(menu_follow *f, const float pos[3], const double q[4], double dt, const menu_follow_params *k,
                      float out_pos[3], double out_q[4]);

/* ---- the camera that rides the road (menucam, 2026-11-14; README.md "The camera rides the road") ----
 * The frame the camera is placed in is the road's at the machine, not the machine's body: its up the road's normal
 * under the machine (the ground query's), its heading the course's forward there turned by the machine's own heading
 * against it, its place the machine's less the machine's bounce over the road. So the road holds still in the
 * picture and the machine moves in it: its hover bounce, its body's tilt and shake, its hits. Smoothed: the frame's
 * turn by a critically damped tracker (pitch and roll, heading: time constants of their own; no lag at a steady turn
 * rate, so the course's own bends and loops are followed exactly on average), the bounce by one on the height.
 * Two calls, for high refresh's pictures between steps: menu_road_step on each true step only (the trackers' state),
 * menu_road_pose for any picture (pure: the state, the inputs at that picture, the time since the step). */
typedef struct menu_road_in {
    float pos[3], up[3], back[3];   /* the machine as drawn: its place, its up and back axes (unit) */
    int ground;                     /* the ground query found the road within its reach (M+0x1C8 > 0) */
    float g_at[3], g_up[3];         /* the road under the machine: the ground query's point and normal (held in the air) */
    float fwd[3];                   /* the course's forward at the machine's place on it (progress record +0x50) */
    float s;                        /* Blender units to the world's (the drawn matrix's scale) */
} menu_road_in;

typedef struct menu_road_params {
    float turn_tau;     /* s: the frame's pitch and roll (the road's normal under the machine: seams, kinks, landings) */
    float yaw_tau;      /* s: its heading (the machine's heading against the course's) */
    float height_tau;   /* s: the machine's height over the road (its hover bounce, landings) */
    float air_tau;      /* s: in the air the bounce taken out fades over this */
    float max_off;      /* Blender units: the bounce taken out is at most this (soft) */
    float max_turn;     /* degrees: the frame is never turned further than this from the road's (soft) */
    float h_lo, h_hi;   /* Blender units over the road: the frame's up is the road's below h_lo, the machine's above h_hi */
    float heading;      /* 0..1: how much of the machine's heading against the course's the frame turns with (0: the
                           course's heading alone, the machine turns in the picture; 1: the machine's) */
} menu_road_params;

typedef struct menu_road {
    int primed;
    double q[4], w[3];      /* the frame's smoothed orientation (x y z w; maps the frame's axes to the world's) and its rate */
    double tq[4];           /* the last step's target orientation (the sub-steps go from it to the next) */
    double hs, hv;          /* the smoothed height over the road and its rate */
    double off;             /* the bounce taken out: the machine's height over the smoothed one, held within max_off */
    int was_ground;
    float last_pos[3];
    double carry_q[4], carry_t, carry_span;   /* (render1-vk145) a carried target: menu_road_carry */
    double err[3];          /* (render1-vk164) the frame's last error, the way round it has been going (menu_follow's) */
    int err_on;
} menu_road;

void menu_road_reset(menu_road *r);
/* (render1-vk168) a turn's rotation vector `rv` (the short way) put on the branch nearest `prev` (whole turns added along its
 * axis): every angle a camera follows is carried continuous from view to view; prev not finite: left as it is */
void menu_turn_near(double rv[3], const double prev[3]);
/* (render1-vk145) a cut of the machine (a live course switch's: menu.c cam_rebase carried the state into the new machine's
 * frame): the road's frame there is not the old one's (its normal, the course's forward), and a target that steps puts a
 * kink into the camera (the tracker's rate taken up at once: 2 e / tau a second, 0.3 degrees a frame at the cut). The
 * target is instead carried from the old frame's (as the state was carried: r->tq) to the road's here over `span` s, eased
 * (smoothstep: no rate taken up at its start) */
void menu_road_carry(menu_road *r, const menu_road_in *in, const menu_road_params *k, double span);
/* a true step: the inputs now, the time since the last step (a gap of more than 0.5 s, a jump of more than snap world
 * units or a turn of the target of more than 1.5 rad starts afresh, and returns 1) */
int menu_road_step(menu_road *r, const menu_road_in *in, double dt, float snap, const menu_road_params *k);  /* 1: afresh */
/* the frame for a picture: the inputs at that picture, `since` s after the last step (0 for the step's own picture);
 * pure. Out: the frame's place and orientation (its axes as menu_quat_to_axes gives them: right, up, back) */
void menu_road_pose(const menu_road *r, const menu_road_in *in, double since, const menu_road_params *k, float pos[3],
                    double q[4]);

#endif
