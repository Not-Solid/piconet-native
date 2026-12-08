/* menu_camplan.h: THE ONE CAMERA PLANNER (render1-vk145; fzgx-docs agent_docs/render1/camera-handover.md "Session 2: one
 * planner"). Every change of world's camera, and every hand-over between a camera of ours and a destination's own, goes
 * through this: a camera held in the ANCHOR machine's drawn frame (its body made rigid), from a SOURCE (the camera shown
 * as the change begins, moving as it moved) to a DESTINATION (the camera that takes over: read as it is at each frame,
 * a stand-in until it can be read), on the change's clock, in the change's SHAPE (numbers only: its span, swing, turns,
 * the lead and late windows, the lens shift's ends). Out: the camera at a moment (eye, turn, field), its lens shift,
 * and whether it has landed (on the destination exactly: the cut may come). Pure: nothing of the game's is read here; the
 * readers (menu.c "THE ONE CAMERA PLANNER's readers") hand in the cameras. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_CAMPLAN_H
#define MENU_CAMPLAN_H

#define CP_FIELD_S (1001.0 / 60000.0)   /* a true frame */
#define CP_IN_R 4.5                     /* an eye within this of the machine's centre (its units): inside it (first person) */

/* a camera in an anchor machine's drawn frame: its turn (unit quaternion w x y z: the camera's axes in the machine's), its
 * eye (the machine's units), its vertical half field's tangent */
typedef struct { double q[4], p[3], tan; } cp_local;
/* a camera's own motion, per second, in the orbit's coordinates (distance r, height y, azimuth phi about the machine's up,
 * the aim's offset turn w in its own frame, the field's tangent); on 0: none known */
typedef struct { int on; double r, y, phi, w[3], tan; } cp_rate;

/* a change's shape: its numbers (app_sceneload.c N, APP_SCENE_LOAD_NUMBERS), never a code path of its own */
typedef struct {
    double span;            /* seconds from the start to the landing (the last frame of ours; the destination's from then) */
    double swing;           /* degrees out to one side and back over the way (half each way; the side the source turns to) */
    double turns;           /* whole turns round the machine added to the way (sign: the way round) */
    int short_way;          /* the short way round even against the source's own turn */
    double late_u, settle;  /* the destination first read past share late_u: settled onto from the way over `settle` s */
    double shift0, shift1;  /* the lens shift at the start and at the landing */
    int eased;              /* (render1-vk149) the share handed in is eased already (the reader's own curve: X's flight's) */
    int ease_on;            /* (render1-vk153) the share's curve a cubic bezier (x1 y1 x2 y2; START's flight's title.ease); the
                             * source's own motion carried on top in time (its start slope taken from the curve's) */
    double ease[4];
    int log_r;              /* the distance on a log scale and the height as an angle (a far camera closing in) */
    double turn_within;     /* the way round only within this many times the destination's distance (0: all the way) */
} cp_shape;

typedef struct {
    int on;
    cp_shape sh;
    cp_local from;          /* the source as the change began (moved on by its own motion: rate) */
    cp_rate rate;
    cp_local stand;         /* the destination's stand-in until it is read */
    cp_local real;          /* the destination as last read: as it is at that frame */
    int real_on, never;     /* read; may land unread (it can never be read: the cut jumps to it, said by the reader) */
    double u_real;          /* the share it was first read at (its curve blended in from there) */
    int late;
    double late_t0;
    int lead_on;            /* the destination's own motion at the landing (its next step), taken up before it */
    double lead_t, lv[3], lw[3], ltan;
    double way;             /* (render1-vk153) the way round the machine to the destination as read, kept from read to read
                             * (NAN until read): a destination near the far side never swaps the side in a frame */
    int live;               /* (render1-vk157) the source read live (cp_live): the way round kept for the stand-in too */
    double aphi;            /* (render1-vk164) a live source's azimuth round the machine, unwrapped from view to view (NAN: none
                             * yet). The curve's azimuth is the source's plus the way's share; the way was kept from view to view
                             * but the source's own, an atan2, wrapped by a whole turn where it passed behind the machine: under the
                             * Replays page's spinning demo machine the live source (the menu's camera, steady in the world) goes
                             * round the machine's frame every ~16 frames, and each pass put a turn of 2 pi times the share into the
                             * camera: 121, 130 and 64 degrees at frames 4600, 4616 and 4633 of run c1ra1 (render1-vk162's 162) */
    cp_local rd0, rd1;      /* (render1-vk168) the destination's last two reads that moved, at rd_t0, rd_t1 (rd_n of them): a read
                             * equal to the last (the race behind stood) is the last carried on by its own last step: see cp_read */
    double rd_t0, rd_t1;
    int rd_n;
    double aim[3];          /* (render1-vk168) the aim's offset turn from the source's to the destination's (the orbit's look-at
                             * offset), kept from view to view on its branch (NAN: none yet). Taken the short way each view, it
                             * swapped sides where a live source looking away from the machine (the game's camera over a
                             * tumbling machine at a drive's load) passed half a turn from the destination's aim: 72.7 degrees
                             * in a frame, run g1cy1 frame 1066 */
} cp_plan;

/* the camera `view` (world to camera 3x4 rows) of field tangent `tanv` in the frame of the machine drawn with `pose`, and back */
int cp_local_of(const float pose[12], const float view[12], double tanv, cp_local *l);
int cp_view_of(const float pose[12], const cp_local *l, float view[12], float eye[3]);
double cp_radius(const cp_local *l);

void cp_begin(cp_plan *p, const cp_shape *sh, const cp_local *from, const cp_rate *rate, const cp_local *stand);
/* the destination as it is at time t (each frame it can be read); `next`: its own next step's camera (its motion: the lead) */
void cp_read(cp_plan *p, double t, const cp_local *dest, const cp_local *next);
double cp_share(const cp_plan *p, double t);
/* the camera at time t (t past the span: the destination carried on by its own motion, the lead's); 0 none */
int cp_at(const cp_plan *p, double t, cp_local *out, double *shift);
int cp_landed(const cp_plan *p, double t);
/* (render1-vk157) the source as it is at time t (a live camera: the one the change leaves, read each view as the destination
 * is): the curve starts ON it and goes on from it, no motion of its own carried (it has its own); the way round to the
 * destination (or its stand-in) kept from view to view. A picture between: on a copy of the plan */
void cp_live(cp_plan *p, double t, const cp_local *src);
/* (render1-vk162) a camera's way from a to b, its two last views a step apart, at x steps from a (x past 1: carried on by
 * that step, as a source whose next view is not known yet: the pictures between, a source that cut held on its own way) */
void cp_carry(const cp_local *a, const cp_local *b, double x, cp_local *o);
/* (render1-vk149) the curve between two cameras both read as they are now (a title flight's two ends, each moving on its own:
 * the menu's camera and the game's), at share s of the way from a to b; `way` (in / out; NULL none, NAN chosen now): the
 * way round the machine kept from the last true view's, so the azimuth never flips sides mid-way. 0: none */
int cp_between(const cp_local *a, const cp_local *b, double s, const cp_shape *sh, double *way, cp_local *out);
/* two framings of one moment mixed (w 0 a, 1 b): in the orbit's coordinates round the machine (straight for an eye inside it) */
void cp_mix(const cp_local *a, const cp_local *b, double w, cp_local *o);
/* the same camera put straight behind (or before) the machine, with the field `tanv` (an eye inside it kept) */
void cp_put_behind(const cp_local *l, double tanv, cp_local *o);
/* the orbit's coordinates of a framing (for the logs): distance, height, azimuth (degrees), field (degrees) */
void cp_orbit_words(const cp_local *l, double *r, double *y, double *phi_deg, double *fov_deg);

/* the source's own motion: its last step between its two newest drawn views (a cut of the camera, a gap or another seat
 * starts it anew) */
#define CP_HIST 12
typedef struct { int n, at, seat; double t[CP_HIST]; cp_local l[CP_HIST]; } cp_history;
void cp_history_add(cp_history *h, int seat, const cp_local *l, double now);
int cp_rate_at(const cp_history *h, double now, cp_rate *rate, cp_local *from);
#endif
