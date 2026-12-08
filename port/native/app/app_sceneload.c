/* app_sceneload.c: the scene load, the host's side (~/projects/scene-load/README.md: the movie, the owner's decisions, the
 * design and section 3 "The contract"; HOST.md: the host's notes).
 *
 * Whenever a new scene appears, it "loads like VR": the old world goes out around the player's machine, a void with the
 * machine alone, the new world built in from under the machine outward. The picture is Aurora's (lib/gx/sload.cpp, one pass
 * at the world's place); this file gives it the numbers each frame: GX_AURORA_SCENE_LOAD (gfx.h gfx_set_scene_load), asked
 * at the shown race's post point and put in the stream right before GX_AURORA_POST.
 *
 * What a frame's numbers hold (app_scene_load, app_sceneload.h):
 *   - the anchor: the machine the shown camera follows (the menu's followed seat while the menu is on, else the camera
 *     record's racer), its drawn body frame in the view the frame's draws used (V * W_body: the view is the matrix library's
 *     mtxB as CarDisp fn_1_84860 draws the anchor, the body matrix its +0x14C, the matrix the game draws the body with:
 *     place, turn, tilt, the hit's wobble; the anchor not drawn: mtxB at the post point, the view fn_1_5948 built: its
 *     lbl_801A6D00 + 0x30, lbl_801A6D00 pointing at the locked cache);
 *   - every machine's place in that view (as gfx_redraw's `at`), the void's floor under the anchor (box[1]: no box is kept
 *     real; the anchor's own draws are, by their marks: "THE ONE REAL THING" below);
 *   - the clock and the steps (the sequence's, or a test's held numbers).
 * Presentation only: game memory is read, never written.
 *
 * Tests: APP_SCENE_LOAD_HOLD="clock=1.2,sweep=0.5,reach=4000,power=0.6,violet=1.0,blue=0.5,colour=1.1,dim=0,void=1,
 * flags=1[,motion=0..1][,look=a:b:c:...]" (motion absent: the anchor's real one): every frame of the shown race (the menu's demo and a race alike) sends these fixed
 * numbers with the real anchor, frame, floor and places (stills of any moment of the build). APP_SCENE_LOAD_LOG=N: every
 * N-th frame's numbers on a line (and the views compared). APP_SCENE_LOAD_STREAM_TEST=1 (gfx_frame.c): sent with no Aurora
 * too, for the device's reading and a --stream file. APP_SCENE_LOAD_GLOW=0: the world's glows left as before (built as any
 * surface: "The world's glows" below), the before of a glow comparison.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gfx.h"
#include "sim_image.h"
#include "sim_facts.h"
#include "app_sceneload.h"

_Static_assert(sizeof(app_scene_load) == 640, "the contract's v6 bytes (README section 3)");
_Static_assert(offsetof(app_scene_load, machine_mark) == 580, "v5 appends after v4's 580");
_Static_assert(offsetof(app_scene_load, extent) == 576, "v4 appends after v3's 576");
#define SL_V3_BYTES 576u   /* (what an Aurora without aurora_present_scene_load_extent is sent) */
_Static_assert(offsetof(app_scene_load, hud) == 572, "v3 appends after v2's 572");
_Static_assert(offsetof(app_scene_load, world) == 520, "v2 appends after v1's 520");

uint64_t app_frame_number(void);   /* app_main.c */
/* sim_rules_picture.c: CarDisp's entry (mark_body), with 1 + the machine */
extern void (*sim_scene_body)(uint32_t machine);
extern float (*sim_burner_share)(uint32_t machine);
extern float (*sim_glow_share)(const float centre[3]);   /* sim_rules_picture.c: the world's glows' share */
/* menu.c: the machine the menu's camera follows while the menu is on, else -1 (weak: a menu-less build) */
__attribute__((weak)) int menu_change_clock(double *t);

#define CAM_STATE SIM_BSS(0xF68)       /* the cameras' objects: +0 the state (+0x48 mode), +4 chase, +8 TV (menu.c REC_POINTERS) */
#define CAM_CHASE SIM_BSS(0xF6C)
#define CAM_TV SIM_BSS(0xF70)
#define BODY_POSE 0x14Cu               /* the machine block's drawn body matrix (fn_1_84860 loads it) */
#define MTX_B 0xE0000030u              /* the matrix library's view matrix (locked cache), as CarDisp draws under it */
#define SEATS 30u

static int arena_ok(uint32_t a, uint32_t size) { return a >= 0x80000000u && a + size <= 0x81800000u && a + size > a; }

/* ---- the anchor's drawn body, taken at its CarDisp in the shown race ---- */
static struct {
    uint64_t frame;      /* app_frame_number() when taken; 0 none */
    uint32_t machine;    /* 1 + the machine */
    float view[12], body[12];
} s_drawn;
static int s_want;       /* the anchor this frame (racer order), -1 none: asked at the post point, kept for the next */
/* the world change running (app_world_change, "THE ONE WORLD CHANGE" below) */
#define SL_NONE (-1)
static int s_to = SL_NONE;        /* its world (app_world), SL_NONE none (or the demo test's) */
static int s_anchor = -1;         /* its anchor asked (-1: the shown camera's own, followed()) */
static app_whole_by s_by;
static int s_cut_may;             /* the cut may come now (app_world_change_cut_may: a race behind reads it) */
static uint64_t s_taken, s_from_view;

static void mtx_read(uint32_t at, float m[12])
{
    for (uint32_t i = 0; i < 12; i++)
        m[i] = sim_gf(at + 4u * i);
}
/* the shown race's first viewport's world drawing (gfx.h gfx_set_view_watch: after fn_1_5948 built its view, until fn_1_627C
 * ended it): a machine drawn outside it (a countdown's portrait, another view) is under another view */
static int s_in_view;
/* the view and projection the shown race's first viewport was drawn with this frame, as the drawing has them right after
 * fn_1_5948 built them and the view hook made its changes (the motion log's camera: what was drawn, not a plan) */
#define GAME_PROJ 0x8019F008u   /* the game's projection, GXSetProjectionv's form: type, P00, P02, P11, P12, P22, P23 */
static struct {
    uint64_t frame;
    float view[12], proj[7];
    int kind;   /* (render1-vk164) whose camera it was (menu_view_kind) */
    float field;   /* (hfr-flip) the camera record's field the projection was made from (menu_record_field), 0 not known */
} s_vw;
__attribute__((weak)) int menu_view_kind(void);
__attribute__((weak)) int menu_record_field(float *fovy);
#include "app_tags.h"
static void view_watch(void *user, uint32_t viewport, int when)
{
    (void)user;
    app_tags_view(viewport, when);   /* (the name tags: each view's place at its start, its tags at its end, app_tags.h) */
    if (viewport == 0 && when != GFX_VIEW_BEFORE)
        s_in_view = when == 0;
    if (viewport == 0 && when == 0 && !gfx_background && !gfx_layer) {
        s_vw.frame = app_frame_number();
        mtx_read(MTX_B, s_vw.view);
        for (uint32_t i = 0; i < 7; i++)
            s_vw.proj[i] = sim_gf(GAME_PROJ + 4u * i);
        s_vw.kind = menu_view_kind ? menu_view_kind() : 0;
        if (!menu_record_field || !menu_record_field(&s_vw.field))
            s_vw.field = 0;
    }
}
int app_view_drawn(uint64_t *frame, float view[12], float proj[7], int *kind, float *field)
{
    if (!s_vw.frame)
        return 0;
    *frame = s_vw.frame, *kind = s_vw.kind, *field = s_vw.field;
    memcpy(view, s_vw.view, sizeof s_vw.view), memcpy(proj, s_vw.proj, sizeof s_vw.proj);
    return 1;
}
static void scene_body(uint32_t machine)
{
    if (gfx_background || gfx_layer || !s_in_view || s_want < 0 || machine != (uint32_t)s_want + 1u)
        return;
    const uint64_t f = app_frame_number();
    if (s_drawn.frame == f)
        return;   /* (the first viewport's: a frame's first drawing of it) */
    const uint32_t m = sim_img_machine(machine - 1u);
    if (!arena_ok(m, BODY_POSE + 48u))
        return;
    s_drawn.frame = f, s_drawn.machine = machine;
    mtx_read(MTX_B, s_drawn.view);
    mtx_read(m + BODY_POSE, s_drawn.body);
}

/* the racer the shown camera follows, in the race whose memory is read (the shown race, or a race behind under its bias):
 * the one answer (sim_image.h sim_seat_view; render1-vk142: it was the menu's own seat while the menu was on, else the camera
 * record's racer: machine 0 at a lobby race's start for a racer at another seat, a lobby race's seat on the lobby's page) */
static int followed(void) { return sim_seat_view(); }

/* a = b * c, 3x4 row-major with the last row 0 0 0 1 */
static void m34_mul(const float b[12], const float c[12], float a[12])
{
    float o[12];
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 4; k++)
            o[4 * r + k] = (float)((double)b[4 * r] * c[k] + (double)b[4 * r + 1] * c[4 + k] + (double)b[4 * r + 2] * c[8 + k] +
                                   (k == 3 ? b[4 * r + 3] : 0.0));
    memcpy(a, o, sizeof o);
}

/* a 3x4's inverse (the view's: world -> view to view -> world); the 3x3's own inverse, so any scale goes too */
static void m34_inverse(const float m[12], float o[12])
{
    const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g, det = a * A + b * B + c * C;
    if (!(fabs(det) > 1e-12)) {
        memset(o, 0, 12 * sizeof *o);
        o[0] = o[5] = o[10] = 1;
        return;
    }
    const double r[9] = {A / det, -(b * i - c * h) / det, (b * f - c * e) / det,
                         B / det, (a * i - c * g) / det, -(a * f - c * d) / det,
                         C / det, -(a * h - b * g) / det, (a * e - b * d) / det};
    for (int k = 0; k < 3; k++) {
        o[4 * k] = (float)r[3 * k], o[4 * k + 1] = (float)r[3 * k + 1], o[4 * k + 2] = (float)r[3 * k + 2];
        o[4 * k + 3] = (float)-(r[3 * k] * m[3] + r[3 * k + 1] * m[7] + r[3 * k + 2] * m[11]);
    }
}
/* motion's curve: linear in the speed, 1 at this and above */
#define MOTION_FULL_KMH 1000.0f
static const char *v_str(float v)
{
    static char b[32];
    snprintf(b, sizeof b, "%.3f", v);
    return b;
}

/* ---- the test's held numbers (APP_SCENE_LOAD_HOLD) ---- */
static struct {
    int on;
    app_scene_load n;   /* the numbers (the anchor, frame, places filled each frame) */
} s_hold;
static void hold_parse(const char *t)
{
    app_scene_load *n = &s_hold.n;
    memset(n, 0, sizeof *n);
    n->flags = APP_SCENE_LOAD_ON, n->power = 1, n->reach = 4000, n->burners = 1, n->motion = -1, n->hud = 1;   /* (motion -1: the real one) */
    static const struct { const char *k; size_t at; } F[] = {
        {"clock", offsetof(app_scene_load, clock)}, {"sweep", offsetof(app_scene_load, sweep)},
        {"reach", offsetof(app_scene_load, reach)}, {"power", offsetof(app_scene_load, power)},
        {"violet", offsetof(app_scene_load, violet)}, {"blue", offsetof(app_scene_load, blue)},
        {"colour", offsetof(app_scene_load, colour)}, {"color", offsetof(app_scene_load, colour)},
        {"dim", offsetof(app_scene_load, dim)}, {"void", offsetof(app_scene_load, voidLevel)},
        {"burners", offsetof(app_scene_load, burners)}, {"motion", offsetof(app_scene_load, motion)},
        {"hud", offsetof(app_scene_load, hud)},
    };
    char buf[512];
    snprintf(buf, sizeof buf, "%s", t);
    for (char *w = buf, *next; w && *w; w = next) {
        next = strpbrk(w, ", ");
        if (next)
            *next++ = 0;
        if (!*w)
            continue;
        char *eq = strchr(w, '=');
        if (!eq) {
            fprintf(stderr, "app: scene load: APP_SCENE_LOAD_HOLD: \"%s\" has no value\n", w);
            continue;
        }
        *eq = 0;
        const char *v = eq + 1;
        int known = 0;
        for (size_t i = 0; i < sizeof F / sizeof F[0]; i++)
            if (!strcmp(w, F[i].k)) {
                const float x = strtof(v, NULL);
                memcpy((char *)n + F[i].at, &x, 4);
                known = 1;
            }
        if (!strcmp(w, "flags"))
            n->flags = (uint32_t)strtoul(v, NULL, 0), known = 1;
        if (!strcmp(w, "look")) {   /* a:b:c... up to 9 tones */
            const char *p = v;
            for (int i = 0; i < 9 && *p; i++) {
                char *e;
                n->look[i] = strtof(p, &e);
                p = *e == ':' ? e + 1 : e;
                if (e == p && *e != ':')
                    break;
            }
            known = 1;
        }
        if (!known)
            fprintf(stderr, "app: scene load: APP_SCENE_LOAD_HOLD: unknown word \"%s\"\n", w);
    }
    s_hold.on = 1;
    fprintf(stderr, "app: scene load: held numbers (APP_SCENE_LOAD_HOLD): flags %u clock %.3f sweep %.3f reach %.1f power %.3f "
            "violet %.3f blue %.3f colour %.3f dim %.3f void %.3f motion %s hud %.3f\n", n->flags, n->clock, n->sweep, n->reach,
            n->power, n->violet, n->blue, n->colour, n->dim, n->voidLevel, n->motion < 0 ? "real" : v_str(n->motion), n->hud);
}

/* THE ONE REAL THING is the anchor machine's own draws, by their marks (render1-vk121: Aurora draws the anchor's BODY, BURNER
 * and EFFECT draws after the look, real, in every setting: lib/gx/sload.hpp). The box that was kept real round the machine
 * (with Motion Blur off on the road under it, "The box on the road", owner 2026-11-20) went with it: the road under the
 * machine builds as the rest. Of v1's box the pass reads box[1] alone: the void's floor points' plane, this far under the
 * body in its own frame */
#define FLOOR_UNDER (-1.5f)

/* the real parts of a frame's numbers: the anchor, its drawn frame, the places. 0 with no view */
static int fill_real(app_scene_load *n)
{
    const int a = s_to != SL_NONE && s_anchor >= 0 ? s_anchor : followed();
    const uint64_t f = app_frame_number();
    s_want = a;   /* (the next frame's CarDisp takes this one) */
    float view[12], body[12];
    const uint32_t m = a >= 0 ? sim_img_machine((uint32_t)a) : 0;
    int bodied = 0;
    if (a >= 0 && s_drawn.frame == f && s_drawn.machine == (uint32_t)a + 1u) {
        memcpy(view, s_drawn.view, sizeof view);
        memcpy(body, s_drawn.body, sizeof body);
        bodied = 1;
        s_taken++;
    } else {
        mtx_read(MTX_B, view);   /* (the view fn_1_5948 built: lbl_801A6D00 points at the locked cache, +0x30 is mtxB) */
        if (a >= 0 && arena_ok(m, BODY_POSE + 48u)) {
            mtx_read(m + BODY_POSE, body);
            bodied = 1;
        }
        s_from_view++;
    }
    n->anchor = a;
    memset(n->box, 0, sizeof n->box);
    n->box[1] = FLOOR_UNDER;
    if (!bodied)
        memcpy(n->frame, view, sizeof view);   /* (no anchor: the world's origin, unused) */
    else
        m34_mul(view, body, n->frame);
    m34_inverse(view, n->world);
    if (!(n->motion >= 0)) {   /* (the real one unless a test holds it) */
        const float kmh = a >= 0 && arena_ok(m, SIM_MACHINE_SPEED + 4u) ? fabsf(sim_gf(m + SIM_MACHINE_SPEED)) : 0;   /* (km/h, M+0x17C) */
        n->motion = isfinite(kmh) ? fminf(1.0f, kmh / MOTION_FULL_KMH) : 0;
    }
    n->machines = 0;
    const uint32_t count = sim_img_machine_n();
    for (uint32_t i = 0; i < SEATS; i++) {
        const uint32_t m = sim_img_machine(i);
        if (i >= count || !arena_ok(m, BODY_POSE + 48u)) {
            n->at[i][0] = n->at[i][1] = n->at[i][2] = 0;
            continue;
        }
        n->machines |= 1u << i;
        float p[3];
        for (int k = 0; k < 3; k++)
            p[k] = sim_gf(m + BODY_POSE + 4u * (uint32_t)(4 * k + 3));
        for (int r = 0; r < 3; r++)
            n->at[i][r] = (float)((double)view[4 * r] * p[0] + (double)view[4 * r + 1] * p[1] + (double)view[4 * r + 2] * p[2] +
                                  view[4 * r + 3]);
    }
    return 1;
}

static int s_log = -1;
static uint64_t s_frames;
static app_scene_load s_out;

/* ---- The sequence (the movie: ~/projects/scene-load/README.md section 1; the owner's: its own timing, no short variant) ----
 * A race's start (the owner, 2026-11-19: the race is never held, the build is whole as its "3" appears):
 *   OUT: the old world pulled back in (`reveal`: colour to blue to violet to black from the horizon inward, the floor under
 *     the machine last), the camera's whole swing to the race's own camera inside it, the pages and the flames going out;
 *   THE CUT at OUT's end (later only when the race behind is not ready: the void holds before it), the frame everything
 *     but the machine is black; from it the race is the shown one and runs, its camera the game's own, untouched;
 *   (land 1 only) THE VOID after the cut, D long: the race live in the black void while Aurora measures the farthest drawn
 *     thing (v4); D is chosen so the build, planned from that measure, is whole as the countdown's "3" appears (land 0, the
 *     default: IN from the cut's own frame, the measure taken in its first frames: race_plan);
 *   IN: the new world built in from under the machine outward: violet, then see-through blue, then the real picture;
 *     the HUD fades in over a second once the build is whole.
 * The menu's own sequences (the course switch, the demo test) keep their shape: OUT, a void of `void` seconds with their
 * cut in its middle, IN. Every length is here, in one place. */
/* The numbers (the owner, 2026-11-19: the FRONT is the event, "a growing circle", not the whole scene fading in: at any
 * moment bands move outward, real near the machine, then blue, violet at the edge, black beyond; so the front takes most
 * of IN and each spot's steps are short; the way out "with the same care as the build-in"). Each settable by one test word
 * for tuning from stills without a build:
 * APP_SCENE_LOAD_NUMBERS="sweep=2.2,power=0.3,reach=4000,violet=0.25,blue=0.2,colour=0.35,void=0.8,out=1.4,
 * out_steps=0.4,out_front=1.0,hud=1" (out: every way out's length; out_dim, out_sweep, out_reveal one each) */
static struct {
    double out_dim, out_sweep, out_reveal, void_s, violet, blue, colour, sweep, reach, power, out_steps, out_front, hud, land, pages;
    /* driving through a load (below, "Driving through a load"): its own timing, in place of the like-named numbers above
     * while it runs (drive_numbers), and its camera's */
    double drive_time, drive_out, drive_void, drive_out_steps, drive_steps, drive_swing, drive_turn, drive_settle;
    /* THE ONE CAMERA PLANNER (menu_camplan.h): a destination read past `cam_late` of the way is settled onto over `cam_settle` s */
    double cam_late, cam_settle;
    double back_page;   /* the way back (below, "The way back") */
    /* the retry within the rewind's reach (below, "The retry"): its own quicker timing, the one exception to the movie's
     * (the owner, 2026-11-19: "Just make it happen quicker": the race runs from the jump, the player steering under the
     * build); used by SL_RETRY alone, in place of the like-named numbers above while it runs (retry_numbers, own_numbers) */
    double retry_out, retry_out_front, retry_out_steps, retry_sweep, retry_power, retry_violet, retry_blue, retry_colour,
           retry_hud;
    /* THE ONE MACHINE CHANGE (below): its own timing and size */
    double machine_out, machine_in, machine_steps, machine_power, machine_reach, machine_hold;
} N = {
    .out_dim = 0.7,     /* (a test's way out) the movie's: the room dims to nothing around the machine (frames 16-36) */
    .out_sweep = 1.4,   /* (a test's way out) the build backwards, from the machine outward */
    .out_reveal = 1.4,  /* THE way out: the old world pulled back in, out_front + out_steps */
    .void_s = 0.8,      /* the menu's own sequences' void (the movie's frames 36-62); a race's is D, planned */
    .violet = 0.25,     /* a spot's steps once the front has passed it: violet glow, */
    .blue = 0.20,       /* see-through blue, */
    .colour = 0.35,     /* the real picture coming up */
    .sweep = 2.2,       /* the front's time from under the machine to the horizon: the event */
    .reach = 4000,      /* the horizon, world units */
    .power = 0.3,       /* the front's ease (0.3 since the second try copy: the front spends ~1 s on the near world, so the
                         * bands show on a short grid view too) */
    .out_steps = 0.4,   /* the way out's own steps (reveal, sweep): violet, blue, colour shortened to this in all, IN's
                         * proportions, */
    .out_front = 1.0,   /* ... and its front's time across, from the horizon to the machine (reveal; sweep's the other way) */
    .hud = 1.0,         /* the HUD's fade in, once the build is whole */
    .land = 0,          /* a race's IN: 0 from the cut's own frame (the coordinator's task 2, 2026-11-19 night: the plain black
                         * between the way out's tail and the build's head lingered ~1.3 s); 1 planned to be whole as the
                         * "3" appears (IN D seconds after the cut, the void's frames between measured: 1d3e5051) */
    .pages = 0.25,      /* a race start's menu pages fade out over this from START (the owner, 2026-11-19: the page goes out
                         * with the old world, never over its deconstruction); the menu's own sequences keep theirs */
    /* driving through a load (the owner, 2026-11-19; 2026-11-20: "the transition just overstays its welcome a bit ... the pan
     * around is cool, but maybe takes too long if you're in the middle of racing"; "I don't need the countdown"): its own
     * timing, the menu switch's shape (OUT, the void with the cut in its middle, IN) in `drive_time` seconds from its start
     * to the build whole, where the seat is the player's again (no countdown); the camera's move (no swing, no turn: from the
     * press to the new race's chase camera at its start, there by the cut, the game's own from the cut: the owner,
     * 2026-11-20, "moving to the position that the car starts to and be done as the level begins to load"), or its swing
     * round the machine and back, or whole turns, their ease into the new race's chase camera done at the whole. Before 2026-11-20: 5.2 s (out 1.4,
     * void 0.8, in 3.0), one whole turn, then 3, 2, 1, GO (a start file's numbers keep that: time=5.2, out 0.2692, void
     * 0.1538, out_steps 0.2857, swing 0, turn 1) */
    .drive_time = 2.0,        /* seconds from the load's start to the build whole: control back */
    .drive_out = 0.30,        /* the way out's share of it (reveal: front, then each spot's steps), */
    .drive_void = 0.05,       /* the void's (a blink; the cut in its middle), the build's the rest */
    .drive_out_steps = 0.30,  /* the way out's steps' share of the way out (the rest its front's time across) */
    .drive_steps = 0.27,      /* the build's steps' share of the build (violet, blue, colour in N's proportions; the rest
                               * its front's sweep) */
    .drive_swing = 0,         /* degrees the camera goes round the machine in all on its way to the new race's chase camera:
                               * out to one side and back (half each way; the side the chase camera was turning to); 0 none:
                               * the owner 2026-11-20, "not pan to the left at all just stay with the vehicle smoothly" */
    .drive_turn = 0,          /* whole turns round the machine added to that way (negative: the other way) */
    .drive_settle = 1.3,      /* seconds from the build's start it eases into the new race's own chase camera,
                               * done by the whole at the latest (1.3: at the whole; shorter shows the game's own close-in
                               * from its reset, menu.c dl_leg1_read) */
    .cam_late = 0.75,         /* THE ONE CAMERA PLANNER: a destination first read past this share of the way (a replay's at its
                               * GO, a race behind read late) is settled onto from where the camera is, */
    .cam_settle = 0.5,        /* ... over this many seconds, the cut waiting for it (menu_change_landed) */
    .back_page = 1,     /* the way back (quitting a race to the menu): the menu's page comes in (its own appear ease, its input
                         * live from then) 1 when the build is whole (the owner's HUD rule applied to the menu: nothing over
                         * the build), 0 at the cut (over the build) */
    /* the retry (about 1 s in all: the way out 0.4 s, the black under the machine a blink at its end, the build whole ~0.6 s
     * after the cut; a spot d units off real at sweep (d / reach)^power + 0.035 + violet + blue + colour: 30 units 0.32 s,
     * 200 units 0.40 s, Mute City's E 1531 0.58 s) */
    .retry_out = 0.4,         /* the way out (reveal): its whole length, */
    .retry_out_front = 0.3,   /* ... its front from the horizon to the machine, */
    .retry_out_steps = 0.1,   /* ... and each spot's steps backwards (IN's proportions) */
    .retry_sweep = 0.5,       /* the build's front to the horizon */
    .retry_power = 0.3,       /* its ease (the near road first) */
    .retry_violet = 0.05,     /* a spot's steps once the front has passed it */
    .retry_blue = 0.04,
    .retry_colour = 0.08,
    .retry_hud = 1.0,         /* the HUD's fade in from whole (as a race start's) */
    /* the machine's own change (the owner, 2026-11-23: "It should happen pretty quickly, so as to still feel seamless"; the
     * design's ~0.25 s out, ~0.3 s in; the owner tunes these by eye) */
    .machine_out = 0.25,      /* the old machine's way out, seconds: whole to gone, pulled in to its centre */
    .machine_in = 0.30,       /* the new machine's build, seconds: gone to whole, out from its centre */
    .machine_steps = 0.6,     /* each spot's steps' share of either (violet, blue, colour in the world's proportions); the
                               * rest its front's time across the machine */
    .machine_power = 0.8,     /* the front's ease across it (1 linear) */
    .machine_reach = 3.0,     /* the machine's reach from its centre, world units (the front's whole way) */
    .machine_hold = 0.5,      /* seconds a machine stays gone waiting for its caller's swap before the old one comes back */
};
#define SL_OUT_DIM_S N.out_dim
#define SL_OUT_SWEEP_S N.out_sweep
#define SL_OUT_REVEAL_S N.out_reveal
#define SL_VOID_S N.void_s
#define SL_VIOLET_S N.violet
#define SL_BLUE_S N.blue
#define SL_COLOUR_S N.colour
#define SL_SWEEP_S N.sweep
#define SL_REACH ((float)N.reach)
#define SL_POWER ((float)N.power)
#define SL_OUT_STEPS_S N.out_steps
#define SL_OUT_FRONT_S N.out_front
#define SL_HUD_S N.hud
static void numbers_read(void)
{
    static int done;
    const char *e = getenv("APP_SCENE_LOAD_NUMBERS");
    if (done++ || !e || !*e)
        return;
    static const struct { const char *k; double *v; } keys[] = {
        {"sweep", &N.sweep}, {"power", &N.power}, {"reach", &N.reach}, {"violet", &N.violet}, {"blue", &N.blue},
        {"colour", &N.colour}, {"void", &N.void_s}, {"out_steps", &N.out_steps}, {"out_front", &N.out_front}, {"hud", &N.hud},
        {"out_dim", &N.out_dim}, {"out_sweep", &N.out_sweep}, {"out_reveal", &N.out_reveal}, {"land", &N.land},
        {"pages", &N.pages}, {"drive_time", &N.drive_time}, {"drive_out", &N.drive_out}, {"drive_void", &N.drive_void},
        {"drive_out_steps", &N.drive_out_steps}, {"drive_steps", &N.drive_steps}, {"drive_swing", &N.drive_swing},
        {"drive_turn", &N.drive_turn}, {"drive_settle", &N.drive_settle}, {"cam_late", &N.cam_late},
        {"cam_settle", &N.cam_settle},
        {"back_page", &N.back_page}, {"retry_out", &N.retry_out}, {"retry_out_front", &N.retry_out_front},
        {"retry_out_steps", &N.retry_out_steps}, {"retry_sweep", &N.retry_sweep}, {"retry_power", &N.retry_power},
        {"retry_violet", &N.retry_violet}, {"retry_blue", &N.retry_blue}, {"retry_colour", &N.retry_colour},
        {"retry_hud", &N.retry_hud},
        {"machine_out", &N.machine_out}, {"machine_in", &N.machine_in}, {"machine_steps", &N.machine_steps},
        {"machine_power", &N.machine_power}, {"machine_reach", &N.machine_reach}, {"machine_hold", &N.machine_hold},
    };
    char buf[512];
    snprintf(buf, sizeof buf, "%s", e);
    for (char *kv = buf, *next; kv && *kv; kv = next) {
        next = strpbrk(kv, ", ");
        if (next)
            *next++ = 0;
        char *eq = strchr(kv, '=');
        if (!eq)
            continue;
        *eq = 0;
        const double v = atof(eq + 1);
        int found = 0;
        if (!strcmp(kv, "out"))   /* (the chosen way's length) */
            N.out_dim = N.out_sweep = N.out_reveal = v, found = 1;
        for (size_t i = 0; i < sizeof keys / sizeof keys[0] && !found; i++)
            if (!strcmp(kv, keys[i].k))
                *keys[i].v = v, found = 1;
        if (!found || !(v >= 0 || !strcmp(kv, "drive_turn")))
            fprintf(stderr, "app: scene load: APP_SCENE_LOAD_NUMBERS: '%s' not a number of the sequence's: left out\n", kv);
    }
    fprintf(stderr, "app: scene load: the numbers: out %.2f/%.2f/%.2f (steps %.2f, front %.2f), void %.2f, sweep %.2f, power %.2f, "
            "reach %.0f, violet %.2f, blue %.2f, colour %.2f, hud %.2f, land %.0f, pages %.2f, back_page %.0f; the machine's change: out "
            "%.2f, in %.2f, steps %.2f, power %.2f, reach %.2f, hold %.2f\n", N.out_dim, N.out_sweep,
            N.out_reveal, N.out_steps, N.out_front, N.void_s, N.sweep, N.power, N.reach, N.violet, N.blue, N.colour, N.hud, N.land, N.pages,
            N.back_page, N.machine_out, N.machine_in, N.machine_steps, N.machine_power, N.machine_reach, N.machine_hold);
}
/* A load's own numbers (the retry's, a drive's load's): the sequence's numbers in place while it runs, N's own given
 * back when it ends (app_sceneload_begin, _drop, _end); v NULL: N's own again */
#define OWN_N 10
static double *const own_fields[OWN_N] = {&N.out_reveal, &N.out_front, &N.out_steps, &N.void_s, &N.sweep,
                                          &N.power, &N.violet, &N.blue, &N.colour, &N.hud};
static struct {
    int on;
    double saved[OWN_N];
} s_rn;
static void own_numbers(const double *v)
{
    if (!v) {
        if (s_rn.on)
            for (int i = 0; i < OWN_N; i++)
                *own_fields[i] = s_rn.saved[i];
        s_rn.on = 0;
        return;
    }
    if (!s_rn.on)
        for (int i = 0; i < OWN_N; i++)
            s_rn.saved[i] = *own_fields[i];
    for (int i = 0; i < OWN_N; i++)
        *own_fields[i] = v[i];
    s_rn.on = 1;
}
#define SL_FLAGS APP_SCENE_LOAD_ON

static struct {
    int on, cut, out;
    double cut_t;      /* the cut's time (a race's start: OUT's end at the earliest; the menu's own: the void's middle) */
    int own;           /* the sequence keeps its own clock (true frames since its start; the menu's camera stays the
                        * menu's): SL_DEMO, APP_SCENE_LOAD_DEMO_AT's on the menu's demo itself with no cut; SL_SWITCH, the
                        * menu's course switch, its cut the races' plain cut; 0 a race's start (menu.c's clock and camera) */
    uint64_t f0;       /* ... its first frame */
    /* A race's start after its cut (race_plan): the void's frames, the farthest drawn thing as Aurora measured it in them
     * (v4: aurora_present_scene_load_extent, or APP_SCENE_LOAD_EXTENT_TEST's), and the plan made from it */
    int voids;         /* the void's frames sent since the cut, each its own clock (void_clock): a measure's must be one of these */
    double t0;         /* the time of the cut's first frame (the race's first shown) */
    unsigned cd0;      /* ... and its countdown word there (the "3" at SL_THREE_AT) */
    int seen;          /* the measure as it stood at the cut's first frame taken (Aurora keeps its newest across sequences) */
    float seen_e, seen_c;
    int latched;       /* 1 latched: `extent` sent (when Aurora measures) and the plan made */
    float extent;      /* E = min(measure * 1.02, reach), world units (reach: none came in SL_EXTENT_WAIT frames, or no measure) */
    int planned;       /* the plan: E latched, the build's length known (land 1: IN's start too) */
    int in_set;        /* IN's start known: land 0 at the cut's first frame, land 1 with the plan */
    double in_t;       /* IN's start: land 0 t0; land 1 t0 + max(the wait for E, lead - build) */
    /* land 0: the measure's clock is one of the IN clocks sent since the cut (exactly), never one of the way out's last */
    int nin;
    float in_clk[64], out_clk[8];
    unsigned nout;
    double lead;       /* seconds from the cut's first frame to the countdown's "3" */
    double build;      /* IN's start to the build whole: sweep (E / reach)^power + the grain's lead + violet + blue + colour */
    double wait;       /* seconds from the cut's first frame to E's frame */
    /* driving through a load (below): the course switch began under the drive at rest */
    int drive;         /* 1: the HUD's word is the drive's (drive_hud), the end waits for the drive (drive_over) */
    double hud0;       /* the drive's HUD share shown as the load began (1; 0 when one load follows another) */
    double ramp_t;     /* the HUD's fade in from here (the build whole and the drive holding nothing back); <0 not yet */
    /* a change that takes over from one running (world_begin): its way out starts from the picture shown, not from a whole
     * world: the clock at the anchor the running one last sent (its build part-way, or its own way out); 0 none */
    int out_from;
    double out_top;
} s_sq;
/* THE CHANGE OWNS ITS COMMAND (render1-vk165; the contract's v6): each sequence's number from its begin to its end or drop (s_change,
 * 0 none), the one ended and not yet told (s_ended), and the frames it had no clock of its own and sent its last numbers again */
static uint32_t s_changes, s_change, s_ended, s_out_of;   /* (s_out_of: the change s_out's sequence numbers are of) */
static uint64_t s_change_held;
static float s_last_clock;          /* the clock at the anchor last sent, and its frame (source) */
static uint64_t s_last_clock_f;
enum { SL_RACE = 0, SL_DEMO = 1, SL_SWITCH = 2, SL_BACK = 3, SL_RETRY = 4, SL_AGAIN = 5 };
static const char *const OWN_NAMES[] = {"", " (the demo test)", " (the course switch)", " (the way back)", " (the retry)",
                                        " (the retry past the reach)"};
/* a race's start's shape after the cut (the measure, the plan, IN from the cut): a race's start, and the retry within the
 * rewind's reach ("The retry" below: its own clock) */
static int race_kind(void) { return s_sq.own == SL_RACE || s_sq.own == SL_RETRY || s_sq.own == SL_AGAIN; }
/* the menu's own sequences' shape (the demo test, the course switch: a void with their cut in its middle); the way back
 * (SL_BACK, "The way back" below) keeps its own clock but a race start's shape: the cut at OUT's end, IN from it */
static int menu_own(void) { return s_sq.own == SL_DEMO || s_sq.own == SL_SWITCH; }
#define SL_FRAME_S (1001.0 / 60000.0)   /* a true frame (the demo test's clock: the frames since its start) */
/* the sequence's time now: the demo test's own frames, else the menu's clock for it (menu.c: the menu's before the cut, the
 * shown race's steps after it) */
static int sq_clock(double *t)
{
    if (s_sq.own) {
        *t = (double)(app_frame_number() - s_sq.f0) * SL_FRAME_S;
        return s_sq.on;
    }
    return s_sq.on && menu_change_clock && menu_change_clock(t);
}
#include "app_core.h"
extern int app_original_on;   /* app_original.c: this process is Classic (the game as it shipped): never a scene load */
/* (no setting and no switch: a renderer that draws it always plays it; Classic and a headless run draw nothing) */
int app_sceneload_wanted(void) { return !app_original_on && gfx_scene_load_on(); }
static int out_way(void)
{
    static int w = -1;
    if (w < 0) {
        const char *e = getenv("APP_SCENE_LOAD_OUT");
        w = e && !strcmp(e, "sweep") ? APP_SL_OUT_SWEEP : e && !strcmp(e, "dim") ? APP_SL_OUT_DIM : APP_SL_OUT_REVEAL;   /* (reveal: THE way out; dim and sweep tests' switches) */
    }
    return w;
}
static double out_s(void) { return s_sq.out == APP_SL_OUT_DIM ? SL_OUT_DIM_S : s_sq.out == APP_SL_OUT_SWEEP ? SL_OUT_SWEEP_S : SL_OUT_REVEAL_S; }
static const char *const OUT_NAMES[] = {"dim", "sweep", "reveal"};
static void motion_open(int baseline), motion_close(void);   /* (the motion log, below) */
static void own_numbers(const double *v);   /* (a load's own timing in place while it runs: "A load's own numbers" below) */
void app_sceneload_begin(void)
{
    own_numbers(NULL);
    memset(&s_sq, 0, sizeof s_sq);
    s_to = SL_NONE, s_anchor = -1, s_cut_may = 0;
    numbers_read();
    s_sq.on = 1, s_sq.out = out_way();
    s_change = ++s_changes;   /* (the change's number for its whole life: every command it sends carries it) */
    motion_open(0);
    fprintf(stderr, "app: scene load: begins (out by %s %.2f s, front %.2f s, steps %.2f s; in: sweep %.2f s, steps %.2f s)\n",
            OUT_NAMES[s_sq.out], out_s(), SL_OUT_FRONT_S, SL_OUT_STEPS_S, SL_SWEEP_S, SL_VIOLET_S + SL_BLUE_S + SL_COLOUR_S);
}
void app_sceneload_drop(void)
{
    if (s_sq.on)
        fprintf(stderr, "app: scene load: let go before its cut\n");
    if (s_sq.on && s_change)
        s_ended = s_change, s_change = 0;   /* (Aurora told with the next command: the change is over) */
    s_sq.on = 0, s_to = SL_NONE, s_cut_may = 0;
    own_numbers(NULL);
    motion_close();
}
/* the cut's planned time: a race's start, OUT's end (the floor under the machine black); the menu's own, the void's middle */
double app_sceneload_cut_due(void) { return out_s() + (menu_own() ? 0.5 * SL_VOID_S : 0); }
void app_sceneload_cut_at(double t)
{
    if (!s_sq.on || s_sq.cut)
        return;
    s_sq.cut = 1, s_sq.cut_t = t > app_sceneload_cut_due() ? t : app_sceneload_cut_due();
    fprintf(stderr, "app: scene load: the cut at %.3f s, frame %llu (the void held %.3f s longer for the race)\n", t,
            (unsigned long long)app_frame_number(), s_sq.cut_t - app_sceneload_cut_due());
}
int app_sceneload_on(void) { return s_sq.on; }
int app_sceneload_cut(void) { return s_sq.on && s_sq.cut; }
/* the menu's own sequences: the time from which the plan runs late (the void held for the race; before the cut: at its middle) */
static double held(double t)
{
    const double due = app_sceneload_cut_due();
    if (!s_sq.cut)
        return t > due ? t - due : 0;
    return s_sq.cut_t - due;
}
#define SL_NEVER 1e9   /* (a time not come: a race's IN before its plan) */
/* IN's start: a race's, planned after its cut (race_plan); the menu's own, the void's end */
static double in_at(double t)
{
    if (s_sq.own == SL_BACK)   /* (the way back: IN from the cut's own frame) */
        return s_sq.cut ? s_sq.cut_t : SL_NEVER;
    if (s_sq.own == SL_RETRY || s_sq.own == SL_AGAIN)   /* (the retry, either: a race start's, planned at its cut) */
        return s_sq.in_set ? s_sq.in_t : SL_NEVER;
    return s_sq.own ? out_s() + SL_VOID_S + held(t) : s_sq.in_set ? s_sq.in_t : SL_NEVER;
}
static int land_late(void) { return N.land >= 0.5; }   /* (the `land` number: 1 the old plan, IN after the measured void) */
static double smooth(double u) { u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * (3 - 2 * u); }
/* the menu's pages while a sequence runs: 1 shown, going to 0 (menu.c draw_menu): a race start's over the first `pages`
 * seconds after START, before the old world comes apart; the demo test's over OUT; the course switch keeps them */
static double back_pages(double t);   /* (the way back's page after the race: "The way back" below) */
double app_sceneload_pages(void)
{
    double t;
    if (s_sq.on && s_sq.own == SL_BACK && sq_clock(&t))
        return back_pages(t);
    if (!s_sq.on || s_sq.own == SL_SWITCH || !sq_clock(&t))
        return 1;
    if (s_sq.cut)
        return 0;
    const double span = s_sq.own == SL_RACE ? N.pages : out_s();
    return span > 0 ? 1 - smooth(t / span) : 0;
}
/* the camera's time share (menu.c "A scene load's camera" eases it itself, from the menu camera's own motion at START):
 * 0 at START, 1 a true frame before OUT's end (the last frame before the cut, the moment of the step the race behind waits
 * at: the cut's frame shows the race's next), on the race's own camera as the race behind has it; 1 while the void holds
 * before the cut */
double app_sceneload_camera_span(void) { return out_s() - SL_FRAME_S; }
/* the one camera planner's late read (menu_camplan.h): every change's, one pair */
int app_sceneload_camera_numbers(double *late, double *settle)
{
    numbers_read();
    *late = N.cam_late, *settle = N.cam_settle;
    return 1;
}
/* the build is whole (every pixel real, the horizon too): from here the HUD fades in (the owner, 2026-11-19: "fade in over
 * about a second"); a race's start plans it to be as its countdown's "3" appears */
#define SL_GRAIN_LEAD_S 0.035   /* Aurora's grain (AURORA_SLOAD_GRAIN 0.07, in [-0.5, 0.5)): the most a pixel's clock runs behind */
/* the front's time to a thing `e` world units off: sweep * (e / reach)^power (Aurora's pixel clock, sload.cpp) */
static double front_at(double e) { return SL_SWEEP_S * pow(e < SL_REACH ? e / SL_REACH : 1.0, SL_POWER); }
/* the build's length for a farthest drawn thing e units off */
static double build_of(double e) { return front_at(e) + SL_GRAIN_LEAD_S + SL_VIOLET_S + SL_BLUE_S + SL_COLOUR_S; }
static double whole_at(double t)
{
    if (s_sq.own && s_sq.own != SL_RETRY && s_sq.own != SL_AGAIN)
        return in_at(t) + SL_SWEEP_S + SL_VIOLET_S + SL_BLUE_S + SL_COLOUR_S;
    if (!s_sq.in_set)
        return SL_NEVER;
    /* (land 0 before E is latched: as if E were reach; it can only come earlier when E comes, ~4 frames after the cut, long
     * before this: race_plan keeps it if the HUD had begun) */
    return s_sq.in_t + (s_sq.planned ? s_sq.build : build_of(SL_REACH));
}
/* the HUD's share: 0 until the build is whole, then up over SL_HUD_S with the menu's ease-out */
double app_sceneload_hud_share(double t)
{
    if (!s_sq.cut)
        return 0;
    const double u = (t - whole_at(t)) / SL_HUD_S;
    return u <= 0 ? 0 : u >= 1 ? 1 : 1 - (1 - u) * (1 - u) * (1 - u);
}
/* driving through a load (below, after the menu's course switch) */
static int drive_over(double t);
static double drive_hud(double t);
static int drive_next(int ready);
static void drive_begin(double hud0);
static double s_dhud = 1;   /* the drive's HUD share shown at the last post point (1: no drive's load) */
int app_sceneload_over(double t) { return s_sq.drive ? drive_over(t) : s_sq.cut && t >= whole_at(t) + SL_HUD_S; }

void app_sceneload_end(void)
{
    if (s_sq.on)
        fprintf(stderr, "app: scene load: over%s\n", OWN_NAMES[s_sq.own]);
    if (s_sq.on && s_change)
        s_ended = s_change, s_change = 0;   /* (Aurora told with the next command: the change is over) */
    s_sq.on = 0, s_sq.own = 0, s_to = SL_NONE, s_cut_may = 0;
    own_numbers(NULL);
    motion_close();
}

/* the game's fade quad (fn_8006CE44, an app-sites row) not drawn while the scene load builds the race in: drawing only */
int app_fade_hidden(void) { return s_sq.on && s_sq.cut && !gfx_background; }

/* ---- A race's start (APP_WORLD_RACE: app_direct.c race_behind_frame, a race of the menu's or the lobby's waiting behind) ----
 * The menu's camera swings to the race's own inside the way out (menu.c "A scene load's camera"); the menu's clock */
/* menu.c "THE ONE CAMERA PLANNER's readers": every change's camera begun, cut, dropped with the change; the cut waits for its
 * landing on the new world's own camera */
__attribute__((weak)) void menu_change_begin(int to);
__attribute__((weak)) void menu_change_cut(void);
__attribute__((weak)) void menu_change_drop(void);
__attribute__((weak)) int menu_change_landed(double t);
/* ---- A replay's start (APP_WORLD_REPLAY: WORLDS.md entry 5, PLAY on the Replays page; app_replays.c; HOST.md Q) ----
 * A race start's shape on the menu's demo from PLAY: the pages out over `pages`, OUT (`reveal`), the camera swung in the
 * anchor's frame to the replay's own first camera on its watched racer (read from the race behind once it waits at its GO,
 * standing on its first step; menu.c "A replay's start's camera": no lead, the replay stands; read after OUT's end, the
 * camera settles onto it in the void); the void holds (black, the demo's machine drawn) while the replay readies; THE CUT
 * once it is ready, warm and the camera on it, at OUT's end at the earliest; from there exactly a race start's: IN from the
 * cut's frame (land 0; its countdown is past, so no lead to the "3"), the measure, whole = the cut + build(E), the HUD and
 * the replay's bar (after the post point: the hud word) held until whole and faded in over `hud` */

/* ---- A race's start after its cut: the void, and the plan (the owner, 2026-11-19: the race is never held; the build is
 * whole as its "3" appears, then the HUD fades in; the countdown is never delayed) ----
 * From the cut the race is the shown one and runs, its camera the game's own: its lead-in plays in the void (the chase camera
 * closing in from 9.5 to 7.9 behind the machine, the starter's monitors flying in). Each frame of the void after the cut is
 * sent with the HUD held (hud 0) and a clock of its own below 0 (void_clock), and Aurora (a16) measures the farthest drawn
 * thing in it and gives it back about two frames later with that frame's clock (aurora_present_scene_load_extent). The
 * first measure made after THIS cut (its clock one of the void's sent since it, not the one that stood at the cut's first
 * frame: Aurora keeps its newest across sequences) is E = min(extent * 1.02, reach); none in SL_EXTENT_WAIT frames (or an
 * Aurora without the measure): E = reach. Then:
 *   lead  = the time from the cut's first frame to the frame its countdown word reaches the "3" (SL_THREE_AT: the starter's
 *           monitors show "3" from the count 240; 420 at the go, one a step, a step a true frame: (countdown - 240) frames),
 *   build = sweep (E / reach)^power + the grain's lead + violet + blue + colour,
 *   IN starts at the cut's first frame + max(the wait for E, lead - build) (D), and the build is whole at IN + build; the
 *   HUD's fade runs from there for SL_HUD_S, and the sequence ends with it. A lead shorter than the wait and the build (a
 *   course with things at the horizon) starts IN as soon as E is known; the build is not shortened: it ends after the "3".
 * That is `land` 1. `land` 0, THE default since the coordinator's task 2 (2026-11-19 night: with the way out's tail and the
 * build's head the planned void left ~1.3 s of plain black, which lingered): IN starts at the cut's own frame (its clock 0,
 * no wait for the measure, no void frames after the cut); the measure is asked from the cut on as before, its clock now
 * one of the IN clocks sent since this cut (in_clock_ours: exactly, never one of the way out's last), latched when it
 * comes (~4 frames), and from then decides the sky's coming (`extent`) and the build's whole only: whole = the cut + build
 * (E), computed with E = reach until E is latched (it can only come earlier, and comes long before; if the HUD had begun it
 * is kept): the HUD's fade from whole, usually ~0.5 s before the "3" (after it on a course with things at the horizon). */
#define SL_THREE_AT 240u     /* the countdown word at the starter's "3" (420 at the go, "2" 180, "1" 120, GO below 60) */
#define SL_EXTENT_WAIT 6     /* frames after the cut's first a measure is waited for, at most */
#define SL_VOID_CLOCK(n) (-1.0f - (float)(n) / 1024.0f)   /* the n-th void frame's clock since the cut (exact in a float) */
/* a measure, -1 no measure in this Aurora, 0 none yet, 1 one: Aurora's newest, or as a test APP_SCENE_LOAD_EXTENT_TEST=<units>
 * standing in for it (as if the cut's first frame was measured and given back two frames later) */
static float s_extent_test = -1;   /* APP_SCENE_LOAD_EXTENT_TEST's units, -1 none */
static int measure_now(float *e, float *c)
{
    if (s_extent_test >= 0) {
        if (land_late() ? s_sq.voids < 2 : s_sq.nin < 2)
            return 0;
        *e = s_extent_test, *c = land_late() ? SL_VOID_CLOCK(0) : s_sq.in_clk[0];
        return 1;
    }
    return gfx_aurora_scene_load_extent(e, c);
}
/* a measure's clock is one of this cut's void frames' */
static int void_clock_ours(float c)
{
    const double n = ((double)-c - 1.0) * 1024.0;
    const int k = (int)lround(n);
    return k >= 0 && k < s_sq.voids && SL_VOID_CLOCK(k) == c;
}
/* land 0: a measure's clock is one of the IN clocks sent since this cut (exactly) and none of the way out's last frames' */
static int in_clock_ours(float c)
{
    for (unsigned i = 0; i < s_sq.nout && i < 8; i++)
        if (s_sq.out_clk[i] == c)
            return 0;
    for (int i = 0; i < s_sq.nin; i++)
        if (s_sq.in_clk[i] == c)
            return 1;
    return 0;
}
/* A race's camera from its cut to past the countdown's "3" (render1-vk132; the owner on try copy 9: "The camera is
 * sitting behind another machine, then jumps to mine"): the IN's anchor, the local seat (the seat slot's +4), the game's
 * camera mode, the chase and TV records' followed seats and the watch's control words (+56 spectating, +248 the out
 * count, +252 the racer the image's cameras follow), at the cut's first frame and at each change; a line of its own when
 * the chase camera follows another seat than the player's while the player races (not a watch, not a replay) */
#define SEAT_SLOT_SEAT 0x81800014u
static void cam_note(void)
{
    static struct { unsigned long long cut; int anchor, seat, mode, chase, tv, spec, racer, out, said_other; } w;
    if (!race_kind() || !s_sq.cut)
        return;
    const unsigned long long cut = (unsigned long long)(s_sq.cut_t * 1e6) ^ (unsigned long long)s_sq.own << 60;
    const unsigned step = sim_img_control(124);
    if (cut != w.cut)
        memset(&w, 0, sizeof w), w.cut = cut, w.anchor = -2;
    else if (step > 400)
        return;
    const uint32_t g = sim_g32(CAM_STATE), cr = sim_g32(CAM_CHASE), tr = sim_g32(CAM_TV);
    const int mode = arena_ok(g, 0x50) ? (int8_t)sim_g8(g + 0x48) : -1;
    const int chase = arena_ok(cr, 0x10) ? (int16_t)sim_g16(cr + 2u) : -1, tv = arena_ok(tr, 0x10) ? (int16_t)sim_g16(tr + 8u) : -1;
    const int seat = (int)sim_g32(SEAT_SLOT_SEAT), anchor = s_anchor >= 0 ? s_anchor : followed();
    const int spec = (int)sim_img_control(56), out = (int)sim_img_control(248), racer = (int)sim_img_control(252);
    if (anchor != w.anchor || seat != w.seat || mode != w.mode || chase != w.chase || tv != w.tv || spec != w.spec ||
        racer != w.racer || (out != w.out && (out == 0 || w.out == 0 || out >= 180))) {
        fprintf(stderr, "app: scene load: the race's camera at step %u (frame %llu): the anchor %d, the local seat %d, the "
                        "camera mode %d, the chase record's seat %d, the TV record's %d; the watch's words: spectating %d, "
                        "out count %d, racer %d\n", step, (unsigned long long)app_frame_number(), anchor, seat, mode, chase,
                tv, spec, out, racer);
        w.anchor = anchor, w.seat = seat, w.mode = mode, w.chase = chase, w.tv = tv, w.spec = spec, w.racer = racer, w.out = out;
    }
    if (!w.said_other && chase >= 0 && seat >= 0 && seat < (int)SEATS && chase != seat && mode != 9 && mode != 10) {
        w.said_other = 1;
        fprintf(stderr, "app: scene load: THE RACE'S CHASE CAMERA FOLLOWS SEAT %d, NOT THE PLAYER'S %d, at step %u (frame %llu)\n",
                chase, seat, step, (unsigned long long)app_frame_number());
    }
}
static void race_plan(double t)
{
    if (!race_kind() || !s_sq.cut || s_sq.planned)
        return;
    float e = 0, c = 0;
    const int r = measure_now(&e, &c);
    if (!s_sq.seen) {   /* (the cut's first frame: what stands now is not this cut's) */
        s_sq.seen = 1, s_sq.seen_e = r > 0 ? e : -1, s_sq.seen_c = r > 0 ? c : 1;
        s_sq.t0 = t;
        s_sq.cd0 = (int16_t)sim_g16(SIM_PHASE) == 0x28 ? sim_g16(SIM_MAIN_REL + SIM_START_COUNTDOWN) : 0;
        if (!land_late())   /* (land 0: IN from this frame, its clock 0; E asked from here and latched when it comes) */
            s_sq.in_t = t, s_sq.in_set = 1;
        fprintf(stderr, "app: scene load: the race's first frame after the cut: frame %llu, %.3f s, step %u, countdown %u%s\n",
                (unsigned long long)app_frame_number(), t, sim_img_control(124), s_sq.cd0,
                land_late() ? " (land 1: IN once the void is measured and planned)" : ": IN from this frame (land 0)");
    }
    const int ours = r > 0 && (land_late() ? void_clock_ours(c) : in_clock_ours(c)) &&
                     (s_extent_test >= 0 || !(e == s_sq.seen_e && c == s_sq.seen_c));
    const int waited = (int)lround((t - s_sq.t0) / SL_FRAME_S);
    const char *why;
    if (ours)
        s_sq.extent = fminf(e * 1.02f, SL_REACH), why = s_extent_test >= 0 ? "APP_SCENE_LOAD_EXTENT_TEST's" : "Aurora's measure";
    else if (r < 0)
        s_sq.extent = SL_REACH, why = "no measure in this Aurora: the horizon";
    else if (waited >= SL_EXTENT_WAIT)
        s_sq.extent = SL_REACH, why = "no measure came: the horizon";
    else
        return;
    s_sq.latched = r >= 0;   /* (v4's extent sent from here; an Aurora without the measure is sent v3) */
    s_sq.wait = t - s_sq.t0;
    s_sq.lead = s_sq.cd0 > SL_THREE_AT ? (double)(s_sq.cd0 - SL_THREE_AT) * SL_FRAME_S : 0;
    s_sq.build = build_of(s_sq.extent);
    double d = s_sq.lead - s_sq.build > s_sq.wait ? s_sq.lead - s_sq.build : s_sq.wait;
    if (land_late())
        s_sq.in_t = s_sq.t0 + d, s_sq.in_set = 1;
    else {
        d = s_sq.in_t - s_sq.t0;
        if (t >= s_sq.in_t + build_of(SL_REACH))   /* (the HUD already begun on E = reach: kept, never begun again) */
            s_sq.build = build_of(SL_REACH);
        else if (s_sq.in_t + s_sq.build < t)       /* (never a whole already past: the HUD's fade from its start) */
            s_sq.build = t - s_sq.in_t;
    }
    s_sq.planned = 1;
    fprintf(stderr, "app: scene load: the farthest drawn thing %.1f units off (%s, clock %.4f, %d frames after the cut's first): E %.1f; "
            "lead to the \"3\" %.3f s (countdown %u), build %.3f s (front %.3f of %.3f), D %.3f s: IN at %.3f s, whole at %.3f s (%+.3f s "
            "from the \"3\"), the HUD full at %.3f s\n", r > 0 ? e : 0.0f, why, r > 0 ? c : 0.0f, waited, s_sq.extent, s_sq.lead,
            s_sq.cd0, s_sq.build, front_at(s_sq.extent), SL_SWEEP_S, d, s_sq.in_t, s_sq.in_t + s_sq.build,
            s_sq.in_t + s_sq.build - (s_sq.t0 + s_sq.lead), s_sq.in_t + s_sq.build + SL_HUD_S);
}

/* The way out `reveal`, THE way out (the owner, 2026-11-19: "the old world pulled back in"; "tune it with the same care as
 * the build-in: the front is the event, and each spot changes quickly. Then the moment the floor under the machine goes
 * black and the void begins should feel like one continuous beat into the build"): the build-in's mirror. Aurora's law is
 * IN's, with IN's sweep, power and reach (a pixel's clock s = clock - sweep (d / reach)^power; the sky and all at or beyond
 * the horizon at the horizon's: they go first), so the far world goes first and quickly and the last ring closes on the
 * machine as the build's first ring opens; each spot's steps are IN's proportions shortened to out_steps in all, run
 * backwards (colour, blue, violet, black). Its clock runs down from everything real (the horizon's spot out_steps and the
 * grain's lead above its edge): eased in at its START only (its rate up from rest over SL_OUT_EASE_S), then fastest across
 * the far world and slowing (SL_OUT_SLOW: (1 - u)^3 toward) to the build's own rate (1 a second) as the front reaches the
 * machine at out_front, and at that rate to the end, no ease out: at the way's end the floor under the machine is black
 * (the grain's lead too), the cut's frame. Measured on the menu's demo (after5, a camera close by in a narrow place): with
 * a cubic ease at both ends' rates the near world (within 100 units: the last third of the front's measure) went in its
 * last 0.35 s, each spot's steps 0.14 s, a flash; front-loaded, the colour's edge takes 0.45 s from 100 units to the
 * machine and a spot there its steps 0.2-0.4 s */
#define SL_OUT_EASE_S 0.2   /* the way out's ease in at its START (seconds its rate takes to come up, smoothstep) */
#define SL_OUT_SLOW 3       /* ... and how front-loaded its slowing is, from its fastest to the build's rate */
static double reveal_clock(double t)
{
    const double G = SL_GRAIN_LEAD_S, low = SL_OUT_STEPS_S - G;
    double top = SL_SWEEP_S + SL_OUT_STEPS_S + G;
    if (s_sq.out_from && s_sq.out_top < top)
        top = s_sq.out_top;   /* (a take-over: from the picture shown; at or below `low`, already black: the void at once) */
    if (top <= low)
        return low - t;
    const double F = fmin(fmax(SL_OUT_FRONT_S, 1e-3), out_s()), a = fmin(SL_OUT_EASE_S, 0.5 * F), k = SL_OUT_SLOW;
    if (t >= F)
        return low - (t - F);
    if (t <= 0)
        return top;
    /* the rate: R smoothstep(t / a) up to a, then 1 + (R - 1) (1 - u)^k, u = (t - a) / (F - a); R so it runs top to low by F */
    const double D = top - low, R = fmax(1.0, (D - (F - a) * (1 - 1 / (k + 1))) / (a / 2 + (F - a) / (k + 1)));
    if (t < a) {
        const double x = t / a;
        return top - R * a * (x * x * x - 0.5 * x * x * x * x);
    }
    const double u = (t - a) / (F - a);
    return top - R * a / 2 - (F - a) * (u + (R - 1) * (1 - pow(1 - u, k + 1)) / (k + 1));
}

static double back_hud(double t);   /* (the way back's: "The way back" below) */
static double retry_hud(double t);  /* (the retry's: "The retry" below) */
/* THE HUD's WORD at t (app_sceneload.h app_sceneload_hud_word; the numbers' `hud`): the HUD (and, until render1-vk144, all drawn after
 * the post point) held out from the cut and faded in once the build is whole (a race's start); the menu's own sequences (the demo
 * test, the course switch) draw no HUD: 1 */
static double hud_word(double t)
{
    if (s_sq.drive)
        return drive_hud(t);   /* (driving through a load: out over `pages`, in once whole) */
    if (s_sq.own == SL_RETRY || s_sq.own == SL_AGAIN)
        return retry_hud(t);   /* (the retry: out over `pages` with the old world, in once whole: "The retry") */
    return s_sq.own == SL_BACK ? back_hud(t) : s_sq.own || !s_sq.cut ? 1 : app_sceneload_hud_share(t);
}
double app_sceneload_hud_word(void)
{
    double t;
    if (!s_sq.on || !sq_clock(&t))
        return -1;
    const double w = hud_word(t);
    return w < 0 ? 0 : w > 1 ? 1 : w;
}
/* the frame's numbers at time t (the anchor, frame, box, places filled apart) */
static void sequence_numbers(double t, app_scene_load *n)
{
    memset(n, 0, sizeof *n);
    n->allow = -1e30f;   /* (v6: IN's own below; elsewhere the frame's clock: source) */
    n->flags = SL_FLAGS, n->reach = SL_REACH, n->power = SL_POWER, n->voidLevel = 1;
    n->violet = SL_VIOLET_S, n->blue = SL_BLUE_S, n->colour = SL_COLOUR_S, n->sweep = SL_SWEEP_S;
    n->burners = 1, n->motion = -1;   /* (v2: burners not read, the anchor's effects stay real by their marks; motion the real one) */
    /* v3: the game's HUD's word (hud_word): Aurora keeps the picture at the post and lays it back at the HUD's end by it */
    n->hud = (float)hud_word(t);
    const double T = out_s(), whole = SL_VIOLET_S + SL_BLUE_S + SL_COLOUR_S;
    if (t < T && !(s_sq.cut && !menu_own())) {   /* OUT (a race's: until its cut, at OUT's end at the earliest) */
        const double u = t / T;
        n->voidLevel = (float)smooth((t - (T - 0.3)) / 0.5);
        if (s_sq.out == APP_SL_OUT_DIM) {
            n->clock = (float)(whole + SL_SWEEP_S + 1);   /* (the whole world real) */
            n->dim = (float)smooth(u);
            return;
        }
        /* the build backwards (its own short steps, IN's proportions): reveal, from the horizon inward (the machine's floor
         * last: reveal_clock); sweep (a test's), the front from the machine outward (the far end ahead, a negative sweep) */
        const double k = SL_OUT_STEPS_S / whole;
        n->violet = (float)(SL_VIOLET_S * k), n->blue = (float)(SL_BLUE_S * k), n->colour = (float)(SL_COLOUR_S * k);
        if (s_sq.out == APP_SL_OUT_REVEAL) {
            n->clock = (float)reveal_clock(t);
            if (race_kind())
                s_sq.out_clk[s_sq.nout++ % 8] = n->clock;   /* (a race's: its way out's last clocks, never taken for a measure's) */
            return;
        }
        const double front = SL_OUT_FRONT_S, top = SL_OUT_STEPS_S;
        n->sweep = (float)-front;
        n->clock = (float)(top - (top + front) * smooth(u));
        return;
    }
    const double in = in_at(t);
    n->extent = s_sq.latched ? s_sq.extent : 0;   /* (v4: 0 until latched, Aurora measuring meanwhile while the HUD is held) */
    if (t < in) {   /* VOID (a race's held before its cut too, while the race behind is not ready) */
        n->clock = -1, n->dim = s_sq.out == APP_SL_OUT_DIM ? 1 : 0;
        n->voidLevel = (float)smooth((t - (T - 0.3)) / 0.5);
        if (race_kind() && s_sq.cut) {   /* (a race's void after its cut: each frame its own clock, race_plan's) */
            n->clock = SL_VOID_CLOCK(s_sq.voids);
            if (s_sq.voids < 1023)
                s_sq.voids++;
        }
        return;
    }
    n->clock = (float)(t - in);   /* IN */
    n->allow = (float)(t - in + SL_FRAME_S);   /* (v6: the next true frame's clock: a picture between is never more built) */
    if (race_kind() && s_sq.cut && s_sq.nin < 64)
        s_sq.in_clk[s_sq.nin++] = n->clock;   /* (land 0: the measure comes back with one of these) */
}

/* APP_SCENE_LOAD_DEMO_AT=<frame> (a test: a rolling start at speed, and the menu's course switch's shape without its cut):
 * from that true frame the sequence runs on the menu's demo itself, the demo race driving on through OUT, the void and IN;
 * its "cut" at the void's middle switches nothing; the menu's camera stays the menu's */
static uint64_t s_demo_at;
/* menu.c: the Garage's room is drawn over the race (weak: a menu-less build); app_world_change's rule below */
__attribute__((weak)) int menu_room_shown(void);
static int room_shown(void) { return menu_room_shown && menu_room_shown(); }
static void demo_test(void)
{
    if (!s_demo_at || s_sq.on || gfx_background || app_frame_number() < s_demo_at)
        goto running;
    s_demo_at = 0;   /* (once) */
    app_sceneload_begin();
    s_sq.own = SL_DEMO, s_sq.f0 = app_frame_number();
    fprintf(stderr, "app: scene load: the demo test at frame %llu (the same race through it all, no cut)\n", (unsigned long long)s_sq.f0);
running:
    if (!s_sq.own || !s_sq.on)
        return;
    double t;
    sq_clock(&t);
    if (s_sq.own == SL_DEMO && !s_sq.cut && t >= app_sceneload_cut_due())
        app_sceneload_cut_at(t);
    if (s_sq.own == SL_SWITCH && !s_sq.drive && s_sq.cut && room_shown()) {
        fprintf(stderr, "app: scene load: the course switch's build ended at once: the Garage's room is over the race\n");
        app_sceneload_end();   /* (emb-2: app_world_change's rule after the cut: the new course whole under the room) */
        return;
    }
    if (app_sceneload_over(t))
        app_sceneload_end();
}

/* ---- The menu's course switch (APP_WORLD_MENU: app_races.c app_races_want_cut, each frame while the demo's next course is
 * wanted; the lobby's course the same) ----
 * Once the next course's race is ready and warm the sequence begins on the demo shown (OUT), and the cut comes in the void's
 * middle as the races' plain cut (no two worlds drawn together); the new demo race builds in (IN). The menu's camera stays
 * the menu's: it is in the followed machine's frame, in both races. The menu's pages stay (the player may be at the picker,
 * or in the lobby). Under the lobby's page too: its camera is the menu's own since render1-vk127 (the held TV camera, which
 * did not frame the anchor and so had a plain cut here, is gone). Its own clock (true frames since its start). */

/* ---- Driving through a load (the owner, 2026-11-19: "if the player is driving when a load starts, the AI drives; the
 * camera orbits the player's machine through the whole unbuild and build"; 2026-11-20: shorter, no countdown: control
 * back at the whole; menu.c "Driving through a load" has the camera and the seat) ----
 * A course switch that begins under the drive at rest (the D-pad's course: menu.c asks, app_races.c's cut) is a drive's
 * load (menu_drive_load_begin says so as it begins). Its shape is the menu's course switch's (OUT, the void with the cut
 * in its middle, IN) in its own timing (N's drive_* numbers: drive_numbers, in place while it runs), and on top:
 *   - the HUD: the drive's own HUD goes out with the old world (its word from the share shown, 1, to 0 over `pages`,
 *     smooth), stays out through the void and the build, and fades in over `hud` (the menu's ease-out) once the build is
 *     whole and the drive holds nothing back (menu_drive_load_hold: another pick waiting, or START kept); a sequence after
 *     another starts from the share shown (0, or the fade's share when a switch comes during it);
 *   - the end: the HUD full (or the drive over: START, the flight back); while the drive holds, the sequence stays on,
 *     whole, its HUD out, and the next switch's sequence begins from it once its race is ready (drive_next);
 *   - the player's own flames stay real (flame_at: no let-off).
 * With nothing drawn (Classic, headless) nothing here runs: the switch
 * is a plain cut. Presentation only: the seat's driver is menu.c's and app_step.c's (the demo race only). */
__attribute__((weak)) int menu_driving(void);              /* menu.c */
__attribute__((weak)) int menu_drive_load_begin(void);     /* menu.c: 1 when the switch begins under the drive at rest */
__attribute__((weak)) int menu_drive_load_hold(void);      /* menu.c: 1 while the drive keeps the HUD out past the whole */
/* the drive's load's own timing (N's drive_* numbers): `drive_time` from its start to the whole, shared out as the menu
 * switch's shape (OUT: front, steps; the void; IN: sweep, steps in N's violet/blue/colour proportions) */
static void drive_numbers(void)
{
    const double T = N.drive_time > 0.1 ? N.drive_time : 0.1, sh = N.violet + N.blue + N.colour;
    const double o = fmin(fmax(N.drive_out, 0.0), 0.9), d = fmin(fmax(N.drive_void, 0.0), 0.9 - o);
    const double out = T * o, vd = T * d, in = T - out - vd, steps = in * fmin(fmax(N.drive_steps, 0.0), 1.0);
    const double os = fmin(fmax(N.drive_out_steps, 0.0), 1.0), k = sh > 0 ? steps / sh : 0;
    const double v[OWN_N] = {out, out * (1 - os), out * os, vd, in - steps, N.power, N.violet * k, N.blue * k, N.colour * k, N.hud};
    own_numbers(v);
}
static void drive_begin(double hud0)
{
    s_sq.drive = hud0 >= 0 && menu_drive_load_begin && menu_drive_load_begin();   /* (hud0 < 0: not a drive's: by != quick) */
    s_sq.hud0 = hud0 < 0 ? 0 : hud0 > 1 ? 1 : hud0, s_sq.ramp_t = -1;
    if (!s_sq.drive)
        return;
    drive_numbers();
    fprintf(stderr, "app: scene load: driving through the load (the AI drives; control back at the whole, no countdown): its own "
            "timing, %.2f s to the whole: out %.2f s (front %.2f, steps %.2f), void %.2f s (the cut in its middle, %.2f s), in %.2f s "
            "(sweep %.2f, steps %.2f/%.2f/%.2f); the camera %s %.2f s; the HUD out from %.2f over %.2f s, in over %.2f s from the "
            "whole\n", out_s() + SL_VOID_S + SL_SWEEP_S + SL_VIOLET_S + SL_BLUE_S + SL_COLOUR_S, out_s(), SL_OUT_FRONT_S,
            SL_OUT_STEPS_S, SL_VOID_S, app_sceneload_cut_due(), SL_SWEEP_S + SL_VIOLET_S + SL_BLUE_S + SL_COLOUR_S, SL_SWEEP_S,
            SL_VIOLET_S, SL_BLUE_S, SL_COLOUR_S,
            "moves to the new race's chase camera at its start by the build's start, then eases into the game's own over",
            N.drive_settle, s_sq.hud0, N.pages, SL_HUD_S);
}
static double drive_hud(double t)
{
    if (s_sq.ramp_t < 0 && s_sq.cut && t >= whole_at(t) && !(menu_drive_load_hold && menu_drive_load_hold())) {
        s_sq.ramp_t = t;
        fprintf(stderr, "app: scene load: the drive's load is whole at %.3f s, frame %llu: its HUD fades in over %.2f s\n", t,
                (unsigned long long)app_frame_number(), SL_HUD_S);
    }
    if (s_sq.ramp_t >= 0 && t >= s_sq.ramp_t) {
        const double u = SL_HUD_S > 0 ? (t - s_sq.ramp_t) / SL_HUD_S : 1;
        return u >= 1 ? 1 : 1 - (1 - u) * (1 - u) * (1 - u);
    }
    return N.pages > 0 ? s_sq.hud0 * (1 - smooth(t / N.pages)) : 0;
}
static int drive_over(double t)
{
    if (!(menu_driving && menu_driving())) {   /* (the drive is over, START's flight back: let go once whole) */
        if (!s_sq.cut || t < whole_at(t))
            return 0;
        fprintf(stderr, "app: scene load: the drive is over: its load let go\n");
        return 1;
    }
    return s_sq.ramp_t >= 0 && t >= s_sq.ramp_t + SL_HUD_S;
}
/* the next switch under a drive's load that is whole (held for it, or fading its HUD in): 1 wait (its race not ready),
 * 0 go on (the whole one ended: the next begins from the HUD's share shown) */
static int drive_next(int ready)
{
    double t;
    if (!s_sq.on || s_sq.own != SL_SWITCH || !s_sq.drive || !s_sq.cut || !sq_clock(&t) || t < whole_at(t))
        return 0;
    if (!ready)
        return 1;
    fprintf(stderr, "app: scene load: the drive's load is whole and another switch is ready: it ends, the next begins\n");
    app_sceneload_end();
    return 0;
}
/* Now playing (menu.c np_frame): held from a load's start until its new world is whole (the HUD's fade or the page from
 * there), a drive's load past it while the drive keeps its HUD out */
int app_sceneload_np_held(void)
{
    double t;
    if (!s_sq.on || !sq_clock(&t))
        return 0;
    if (s_sq.cut && t >= whole_at(t))
        return s_sq.drive && menu_drive_load_hold && menu_drive_load_hold();
    return 1;
}
/* menu.c's: the numbers, and a drive's load now (its time and its whole, the sequence's seconds), its HUD's word */
int app_sceneload_drive_numbers(double *swing, double *turn, double *settle)
{
    numbers_read();
    *swing = N.drive_swing, *turn = N.drive_turn, *settle = N.drive_settle;
    return 1;
}
int app_sceneload_drive_times(double *t, double *whole)
{
    if (!s_sq.on || !s_sq.drive || !sq_clock(t))
        return 0;
    *whole = whole_at(*t);
    return s_sq.cut ? 2 : 1;
}
/* ... and its build's start (IN's: the void's end), the sequence's seconds; -1 no drive's load */
double app_sceneload_drive_build(void)
{
    double t;
    if (!s_sq.on || !s_sq.drive || !sq_clock(&t))
        return -1;
    return in_at(t);
}

/* ---- The way back (WORLDS.md Path B, entry 8: QUIT on the pause menu of a race of the menu's; app_direct.c "The way back
 * as a scene load"; HOST.md O) ----
 * The menu's demo is readied behind the race first (the race stands paused meanwhile, its picture drawn); then the
 * sequence begins on the race shown: OUT (the race's world pulled back into the player's machine, `reveal`, out_reveal), the
 * race's HUD and the pause menu going with the old world over its first `pages` seconds (the hud word: everything drawn
 * after the post point), the camera swung in the machine's frame from the race's own camera to the menu's framing of the
 * page after the race (menu.c "The way back's camera"); THE CUT at OUT's end at the earliest (the races' plain cut,
 * app_races_back_cut: the void holds, the old machine drawn, while it cannot come), the anchor the demo's followed seat from
 * the cut's frame; IN from that frame, the menu's own build (no measure: the whole reach, as the course switch's); the
 * menu's page (and all after the post point) held out until `back_page` says (whole, by default), then shown at once, the
 * page with its own appear ease (menu.c). Its own clock: true frames since its start (the menu is off before the cut). */
static uint64_t s_back_page_f;   /* (the frame the page came in, 0 not yet: said once) */
static double back_page_at(void) { return N.back_page >= 0.5 ? whole_at(0) : in_at(0); }
static int back_page_in(double t) { return s_sq.cut && t >= back_page_at() - 1e-9; }
static double back_pages(double t)
{
    if (!back_page_in(t))
        return 0;
    if (!s_back_page_f) {
        s_back_page_f = app_frame_number();
        fprintf(stderr, "app: scene load: the way back's page comes in at %.3f s, frame %llu (%s)\n", t,
                (unsigned long long)s_back_page_f, N.back_page >= 0.5 ? "the build whole" : "at the cut");
    }
    return 1;
}
/* the hud word: 1 at START, gone over `pages` (the race's HUD and the pause menu with the old world); after the cut 0 (the
 * menu's page and all over the picture held out) until the page comes in, then 1 */
static double back_hud(double t)
{
    if (!s_sq.cut)
        return N.pages > 0 ? 1 - smooth(t / N.pages) : 0;
    return back_page_in(t) ? 1 : 0;
}
/* menu.c: the menu's page after the race may come in (and take its input): 1 with no way back running, or once it is in */
int app_sceneload_back_page(void)
{
    double t;
    if (!s_sq.on || s_sq.own != SL_BACK || !sq_clock(&t))
        return 1;
    return back_page_in(t);
}

/* ---- The retry (WORLDS.md entry 13: RETRY on the pause menu of a race of the menu's, within the rewind's reach; app_pause.c
 * "The retry as a scene load"; menu.c "The retry's camera"; HOST.md P) ----
 * The owner, 2026-11-19: "Retry plays the scene load, even when it jumps back within the rewind's reach"; later that day: "Just
 * make it happen quicker": the one load with its own timing (N's retry_* numbers, in place of the like-named ones while it
 * runs: retry_numbers, own_numbers), about a second in all. The race stands as the pause left it (the core paused: its picture drawn
 * every frame, nothing moving); OUT pulls its world back into the player's machine (`reveal`, retry_out), the race's HUD
 * and the pause menu going with the old world over the first `pages` seconds (the hud word), the camera going in the
 * machine's frame from the race's camera as the pause left it to the race's camera at its first moment (menu.c); THE CUT at
 * OUT's end IS the jump: the core's seek to the race's first moment and its resume at once, both asked at the cut's
 * frame's start (the core takes them at its hook in that frame), exactly the plain RETRY's: the race runs from the cut's
 * own frame on (the race's first moment is its GO: the countdown is no part of the rewind), the player driving under the
 * build. From the cut a race start's shape with the retry's numbers: IN from the cut's own frame (land 0), the measure
 * (race_plan), whole = the cut + build(E), the HUD held until whole then faded in over retry_hud. Its own clock: true
 * frames since RETRY. */
static void retry_numbers(void)
{
    const double v[OWN_N] = {N.retry_out, N.retry_out_front, N.retry_out_steps, N.void_s, N.retry_sweep, N.retry_power,
                             N.retry_violet, N.retry_blue, N.retry_colour, N.retry_hud};
    own_numbers(v);
}
static double retry_hud(double t)
{
    if (!s_sq.cut)
        return N.pages > 0 ? 1 - smooth(t / N.pages) : 0;
    return app_sceneload_hud_share(t);
}
/* ---- The retry past the reach (WORLDS.md entries 10 and 2: RETRY on the pause menu once the rewind no longer reaches the
 * race's start; app_direct.c "The retry past the reach as one load"; menu.c "The retry past the reach's camera"; HOST.md P) ----
 * One load (main's order: "past the reach it must be one load, not two"): the same race is readied behind the race shown
 * (app_direct.c), and from the hand-over (the old race's core ended, the new race entered behind it) the sequence runs on
 * the old race: OUT (`reveal`), its HUD and the pause menu out over `pages` (retry_hud, as the retry's), the camera swung in
 * the player's machine's frame to the new race's own camera at the step it waits at (menu.c); THE CUT at OUT's end at the
 * earliest, through race_behind_frame's own path (app_races_want_cut(1)), the void holding (black, the machine drawn) while
 * the new race is not ready; from the cut a race start's shape exactly: IN from the cut's frame (land 0), the measure
 * (race_plan), whole = the cut + build(E), the HUD held until whole (app_direct.c) and faded in over `hud`, the countdown
 * running under the build, never held. Its own clock: true frames since the hand-over (the menu is off throughout). */
/* ---- THE ONE MACHINE CHANGE (app_sceneload.h app_machine_change; render1-vk135, fzgx-docs agent_docs/render1/machine-change.md) ----
 * The owner (2026-11-23: "the deconstruct/reconstruct animation should play for that machine. It should happen pretty quickly, so
 * as to still feel seamless"; "the Garage should be the same thing"; 2026-11-29: it replaces the Garage's spin and every other
 * instance of a machine loading, unloading or changing). One sequence on the machine's own clock, sent with the frame's numbers
 * (v5, APP_SCENE_LOAD_MACHINE; Aurora draws it in its machine mode: the picture without the machine kept, the machine's own draws,
 * its look over the pixels they changed, the kept picture its void):
 *   OUT: the old machine un-builds in machine_out seconds: colour, see-through blue, violet, gone, from its far ends in to its
 *     centre (the world's way out's law on the machine's reach); a build running is taken over from the picture shown;
 *   GONE: the caller swaps (app_machine_change returned 1; app_machine_change_swapped); waiting longer than machine_hold, the
 *     build comes back without it (said in the log: a caller that never swaps);
 *   IN: the new machine builds out from its centre in machine_in seconds: violet, see-through blue, colour.
 * Each spot's steps are machine_steps of either phase (in the world's violet / blue / colour proportions), its front the rest;
 * the grain (Aurora's sload_numbers.cpp machine_params_of, 0.02 s) at both ends. The machine's burners, trail and effects are its own draws:
 * they go and come with it (Aurora: the pixels they change), live through it. Whose machine: its rows' MARK (1 + a racer; the
 * Garage stand's VIEW mark); 0 here: the world's anchor, each frame (a machine changing at a world change's cut). */
#define MC_GRAIN_HALF 0.01   /* Aurora's machine grain, half (its clock's most ahead or behind a spot's) */
enum { MC_NONE, MC_OUT, MC_GONE, MC_IN };
static const char *const MC_NAMES[] = {"none", "out", "gone", "in"};
static struct {
    int phase;
    uint32_t mark;           /* whose rows (0: the world's anchor) */
    uint64_t f0;             /* the phase's first true frame */
    double from;             /* OUT: its clock at its start (seconds, OUT's own numbers) */
    float at[3], unit;       /* a VIEW mark's centre in its view and its units (app_machine_change_place) */
    uint64_t at_f;
    int world;               /* 1: the world change's own (its anchor's machine differs across its cut) */
    uint64_t begun, swaps, taken, unswapped, frames;   /* (the run's end line) */
} s_mc;
static double mc_t(void) { return (double)(app_frame_number() - s_mc.f0) * SL_FRAME_S; }
/* a phase's numbers: its length L, its steps (violet, blue, colour), its front's sweep; whole = sweep + steps + grain's half */
static void mc_numbers(double L, double *sweep, double st[3])
{
    const double sh = N.violet + N.blue + N.colour, steps = L * fmin(fmax(N.machine_steps, 0.05), 0.95);
    st[0] = sh > 0 ? steps * N.violet / sh : steps / 3, st[1] = sh > 0 ? steps * N.blue / sh : steps / 3;
    st[2] = sh > 0 ? steps * N.colour / sh : steps / 3;
    *sweep = fmax(L - steps - 2 * MC_GRAIN_HALF, 0.0);
}
/* the clock now and the phase's numbers (OUT: from `from` down at a second a second, gone at -grain; IN: from -grain up, whole
 * at sweep + steps + grain; GONE: gone) */
static double mc_clock(double *sweep, double st[3])
{
    const int out = s_mc.phase == MC_OUT || s_mc.phase == MC_GONE;
    mc_numbers(out ? N.machine_out : N.machine_in, sweep, st);
    if (s_mc.phase == MC_GONE)
        return -1;
    return s_mc.phase == MC_OUT ? s_mc.from - mc_t() : mc_t() - MC_GRAIN_HALF;
}
static double mc_whole(double L)
{
    double sw, st[3];
    mc_numbers(L, &sw, st);
    return sw + st[0] + st[1] + st[2] + MC_GRAIN_HALF;
}
static void mc_begin_out(uint32_t mark, int world)
{
    double from = mc_whole(N.machine_out);
    if (s_mc.phase == MC_IN) {   /* (a build running: taken over from the picture shown, its share built) */
        double sw, st[3];
        const double c = mc_clock(&sw, st), w = mc_whole(N.machine_in);
        const double share = fmin(fmax((c + MC_GRAIN_HALF) / (w + MC_GRAIN_HALF), 0.0), 1.0);
        from = share * (from + MC_GRAIN_HALF) - MC_GRAIN_HALF;
        s_mc.taken++;
    }
    s_mc.phase = MC_OUT, s_mc.mark = mark, s_mc.f0 = app_frame_number(), s_mc.from = from, s_mc.world = world;
    s_mc.begun++;
    fprintf(stderr, "app: machine change: %s's way out begins at frame %llu (its clock %.3f s, gone in %.3f s; out %.2f s, in %.2f s, "
            "reach %.2f)%s\n", mark == 0 ? "the anchor" : mark > 0xFFu ? "the Garage stand" : "a racer",
            (unsigned long long)s_mc.f0, from, from + MC_GRAIN_HALF, N.machine_out, N.machine_in, N.machine_reach,
            world ? ": the anchor's machine differs across the world change's cut" : "");
}
/* each frame at the post point (source): OUT ends gone; gone held past machine_hold builds again; IN ends whole */
static void mc_advance(void)
{
    if (s_mc.phase == MC_NONE)
        return;
    double sw, st[3];
    const double c = mc_clock(&sw, st);
    if (s_mc.phase == MC_OUT && c <= -MC_GRAIN_HALF)
        s_mc.phase = MC_GONE, s_mc.f0 = app_frame_number();
    else if (s_mc.phase == MC_GONE && mc_t() > N.machine_hold && !s_mc.world) {
        s_mc.unswapped++;
        fprintf(stderr, "app: machine change: gone %.2f s and no swap came: the machine builds again\n", mc_t());
        s_mc.phase = MC_IN, s_mc.f0 = app_frame_number();
    } else if (s_mc.phase == MC_IN && c >= sw + st[0] + st[1] + st[2] + MC_GRAIN_HALF) {
        fprintf(stderr, "app: machine change: whole at frame %llu\n", (unsigned long long)app_frame_number());
        s_mc.phase = MC_NONE, s_mc.world = 0;
    }
}
int app_machine_change(uint32_t mark, int waiting)
{
    if (!app_sceneload_wanted() || gfx_background)
        return -1;   /* (nothing drawn: Classic, a headless run: the swap at once) */
    numbers_read();
    if (!waiting)
        return 0;
    if (s_mc.phase == MC_NONE || s_mc.phase == MC_IN || s_mc.mark != mark)
        mc_begin_out(mark, 0);
    if (s_mc.phase == MC_OUT && s_mc.from - mc_t() <= -MC_GRAIN_HALF)
        s_mc.phase = MC_GONE, s_mc.f0 = app_frame_number();
    return s_mc.phase == MC_GONE;
}
void app_machine_change_swapped(void)
{
    if (s_mc.phase == MC_NONE)
        return;
    s_mc.swaps++;
    fprintf(stderr, "app: machine change: the swap at frame %llu (%s): the new machine builds in\n", (unsigned long long)app_frame_number(),
            MC_NAMES[s_mc.phase]);
    s_mc.phase = MC_IN, s_mc.f0 = app_frame_number();
}
void app_machine_change_place(uint32_t mark, const float at[3], float unit)
{
    (void)mark;
    memcpy(s_mc.at, at, sizeof s_mc.at), s_mc.unit = unit > 0 ? unit : 1, s_mc.at_f = app_frame_number();
}
int app_machine_change_on(void) { return s_mc.phase != MC_NONE; }
/* the frame's machine numbers (v5) into n, its world part filled (fill_real: the anchor, the machines' places); 0 none */
static int mc_numbers_put(app_scene_load *n)
{
    if (s_mc.phase == MC_NONE)
        return 0;
    double sw, st[3];
    const double c = mc_clock(&sw, st);
    uint32_t mark = s_mc.mark;
    float unit = 1, at[3] = {0, 0, 0};
    if (mark == 0)
        mark = n->anchor >= 0 ? APP_MACHINE_SEAT(n->anchor) : 0;
    if (mark == 0)
        return 0;
    if (mark <= 0xFFu) {   /* (a racer's: its place in this frame's view) */
        const uint32_t i = mark - 1u;
        if (i >= SEATS || !(n->machines >> i & 1u))
            return 0;
        memcpy(at, n->at[i], sizeof at);
    } else {
        if (s_mc.at_f + 2 < app_frame_number())
            return 0;   /* (not drawn lately: nothing of it to shade) */
        memcpy(at, s_mc.at, sizeof at), unit = s_mc.unit;
    }
    n->flags |= APP_SCENE_LOAD_MACHINE;
    n->machine_mark = mark;
    n->machine_clock = (float)c, n->machine_sweep = (float)sw, n->machine_power = (float)N.machine_power;
    n->machine_reach = (float)(N.machine_reach * unit);
    for (int k = 0; k < 3; k++)
        n->machine_steps[k] = (float)st[k], n->machine_at[k] = at[k];
    s_mc.frames++;
    return 1;
}
/* THE ANCHOR's MACHINE ACROSS A WORLD CHANGE's CUT: what the machine is (its id, and a custom's name: the build), read in the
 * memory ppc_mem_bias names; 0 none there */
#define RACER_MACHINE_ID 6u      /* the racer's machine id (u16; menu_garage.c RACER_ID) */
#define RACER_MACHINE_NAME 0x3Cu /* ... its name (a custom machine's own; menu_garage.c RACER_NAME) */
static int machine_of(int seat, uint8_t out[34])
{
    const uint32_t m = seat >= 0 ? sim_img_machine((uint32_t)seat) : 0;
    if (seat < 0 || (uint32_t)seat >= sim_img_machine_n() || !arena_ok(m, 0x620))
        return 0;
    const uint16_t id = sim_g16(m + RACER_MACHINE_ID);
    memset(out, 0, 34);
    out[0] = (uint8_t)(id >> 8), out[1] = (uint8_t)id;
    if (id == SIM_IMG_CUSTOM_ID)
        for (uint32_t k = 0; k < 31; k++)
            out[2 + k] = sim_g8(m + RACER_MACHINE_NAME + k);
    return 1;
}
__attribute__((weak)) const uint8_t *app_races_ready_bias(void);   /* app_races.c: the race behind at rest, read only */
__attribute__((weak)) int menu_machine_after(void);                /* menu.c: ... the machine it shows there (its build's id) */
extern __thread uint8_t *ppc_mem_bias;
/* 1: the world coming (the race behind, at rest) shows its anchor with another machine than the shown anchor's; 0 the same or
 * not known (nothing read: the machine stays as the world's anchor, real) */
static int anchor_machine_differs(app_world to)
{
    uint8_t now[34], next[34];
    const int shown = s_anchor >= 0 ? s_anchor : followed();
    const uint8_t *b = app_races_ready_bias ? app_races_ready_bias() : NULL;
    if (!b || to == APP_WORLD_SAME || to == APP_WORLD_AGAIN || !machine_of(shown, now))
        return 0;
    uint8_t *const was = ppc_mem_bias;
    ppc_mem_bias = (uint8_t *)b;   /* (its memory read, nothing written; the shown race's base put back at once) */
    const int menu = to == APP_WORLD_BACK || to == APP_WORLD_MENU;
    const int seat = followed();   /* (the coming world's own answer, in its memory) */
    int have = machine_of(seat, next);
    ppc_mem_bias = was;
    /* (the menu's race: its followed seat is given the build raced after the cut, whatever its set-up had (menu.c race_back,
     * menu_garage.c garage_frame): that build's machine is the one shown; a custom's by its id alone) */
    const int after = menu && menu_machine_after ? menu_machine_after() : -1;
    if (after >= 0) {
        memset(next, 0, sizeof next), next[0] = (uint8_t)(after >> 8), next[1] = (uint8_t)after, have = 1;
        if (after == (int)SIM_IMG_CUSTOM_ID)
            memset(now + 2, 0, sizeof now - 2);
    }
    const int differs = have && memcmp(now, next, sizeof now) != 0;
    fprintf(stderr, "app: machine change: the anchor's machine across the cut: shown seat %d machine %u, coming seat %d machine %s%u: %s\n",
            shown, (unsigned)(now[0] << 8 | now[1]), seat, have ? "" : "(not read) ", have ? (unsigned)(next[0] << 8 | next[1]) : 0u,
            differs ? "another: the old one out before the cut, the new one in from it" : "the same (or not known): no machine change");
    return differs;
}
/* (v6) the anchor of the world a change goes to, before its cut: the race behind's own followed seat, read in its memory where it may
 * be read (at rest, app_races_ready_bias; or running on unseen between whole steps, app_races_behind_bias), latched for the change;
 * the change's own anchor when it names one; -1 not known */
__attribute__((weak)) const uint8_t *app_races_behind_bias(void);
static int anchor_to(void)
{
    static int seat = -1;
    static uint32_t of;
    if (s_anchor >= 0)
        return s_anchor;
    if (of != s_change)
        of = s_change, seat = -1;
    const uint8_t *b = app_races_ready_bias ? app_races_ready_bias() : NULL;
    if (!b && app_races_behind_bias)
        b = app_races_behind_bias();
    if (b) {
        uint8_t *const was = ppc_mem_bias;
        ppc_mem_bias = (uint8_t *)b;   /* (its memory read, nothing written; the shown race's base put back at once) */
        seat = followed();
        ppc_mem_bias = was;
    }
    return seat;
}
/* the world change's machine (app_world_change: once its new world is ready, before the cut) */
static struct {
    int decided, differs;
} s_wm;

/* ---- THE ONE WORLD CHANGE (app_sceneload.h app_world_change; fzgx-docs agent_docs/online-flow/world-changes.md) ----
 * Every change of the world shown is this one sequence (OUT, the void, the cut, IN, whole, the HUD's fade): what differs
 * between the worlds is data: whose clock and camera (the menu's for a race or a replay to come, the sequence's own for the
 * rest), where the cut sits (OUT's end; the menu's own switch: the void's middle), the HUD's word, and the design's two
 * named quicker timings (RETRY within the reach, the menu drive). The moment it must be whole: `by`. */
static const int OWN_OF[] = {SL_RACE, SL_RACE, SL_SWITCH, SL_BACK, SL_RETRY, SL_AGAIN};
static const char *const WORLD_NAMES[] = {"a race", "a replay", "the menu's race on another course", "the menu's race again",
                                          "the same race at its first moment", "the same race anew"};
static const char *const BY_NAMES[] = {"by the countdown's \"3\"", "as soon as built", "the quicker load"};
static int menu_clocked(void) { return s_to == APP_WORLD_RACE || s_to == APP_WORLD_REPLAY; }
static void ho_begin(const char *world);   /* ("THE HAND-OVER CHECK", below) */
static void world_begin(app_world to, int anchor, app_whole_by by)
{
    const double hud0 = s_dhud;   /* (a drive's HUD as shown: one load after another starts from it) */
    /* (one running, its picture shown last frame: the new way out goes on from it, no flash of a whole world) */
    const int over = s_sq.on && s_last_clock_f + 2 >= app_frame_number();
    const double from = s_last_clock;
    if (s_sq.on)
        app_sceneload_end();      /* (a demo test's, a course switch's build, or a drive's whole load held for this one) */
    app_sceneload_begin();
    if (over)
        s_sq.out_from = 1, s_sq.out_top = from;
    s_to = to, s_anchor = anchor, s_by = by;
    if (s_mc.world && (s_mc.phase == MC_OUT || s_mc.phase == MC_GONE))
        app_machine_change_swapped();     /* (a change taken over before its cut: its anchor's machine builds back) */
    s_wm.decided = s_wm.differs = 0;   /* (the anchor's machine across the cut: decided once the new world is ready) */
    ho_begin(WORLD_NAMES[to]);   /* ("THE HAND-OVER CHECK": its way watched) */
    s_sq.own = OWN_OF[to];
    if (s_sq.own)
        s_sq.f0 = app_frame_number();
    if (menu_change_begin)
        menu_change_begin((int)to);   /* (the change's camera: the one planner's, menu.c) */
    switch (to) {
    case APP_WORLD_RACE:
    case APP_WORLD_REPLAY:
        break;
    case APP_WORLD_MENU:
        drive_begin(by == APP_WHOLE_BY_QUICK ? hud0 : -1);
        break;
    case APP_WORLD_BACK:
        s_back_page_f = 0;
        break;
    case APP_WORLD_SAME:
        retry_numbers();
        break;
    case APP_WORLD_AGAIN:
        break;
    }
    if (s_sq.out_from)
        fprintf(stderr, "app: world change: it takes over from a change running: its way out from the picture shown (the clock at "
                "the anchor %.3f)\n", s_sq.out_top);
    fprintf(stderr, "app: world change: to %s, anchor %s%d, whole %s, at frame %llu (out %.2f s, front %.2f, steps %.2f; in: sweep "
            "%.2f s, power %.2f, steps %.2f/%.2f/%.2f; the cut %s)\n", WORLD_NAMES[to], anchor < 0 ? "the shown camera's, " : "",
            anchor < 0 ? followed() : anchor, BY_NAMES[by], (unsigned long long)app_frame_number(), out_s(), SL_OUT_FRONT_S,
            SL_OUT_STEPS_S, SL_SWEEP_S, SL_POWER, SL_VIOLET_S, SL_BLUE_S, SL_COLOUR_S,
            menu_own() ? "in the void's middle" : "at OUT's end at the earliest, the void holding until the new world is ready");
}
int app_world_change(app_world to, int anchor, app_whole_by by, int ready)
{
    if (!app_sceneload_wanted() || gfx_background) {
        s_cut_may = ready;
        return -1;   /* (nothing drawn: Classic, a headless run) */
    }
    /* (emb-2) The menu's course switch (the D-pad's, the picker's, a lobby's course) is not played under the Garage's room:
     * the room is drawn before the post point, so the scene load took it for the course, unbuilt it to the void and built it
     * back with the stand and the machine (a player placing an emblem: "it acts like it's generating a track"). Nobody sees
     * the race behind the room: the switch waits, its race ready behind, and plays on the page the player goes back to; one
     * begun before its cut is let go and begins again then; one past its cut ends at once (demo_test) */
    if (to == APP_WORLD_MENU && room_shown()) {
        if (s_sq.on && s_to == (int)to && !s_sq.cut) {
            fprintf(stderr, "app: world change: the course switch let go before its cut: the Garage's room is over the race\n");
            app_world_change_drop();
        }
        if (!(s_sq.on && s_to == (int)to))
            return s_cut_may = 0;
    }
    if (to == APP_WORLD_MENU && drive_next(ready))
        return s_cut_may = 0;   /* (a drive's load held whole for this one: it begins once the race is ready) */
    if (to == APP_WORLD_MENU && s_sq.on && s_to != (int)to && s_to != SL_NONE)
        return s_cut_may = 0;   /* (the menu's own switch waits for a change running to end: it never takes one over) */
    if (to == APP_WORLD_MENU && !ready && (!s_sq.on || s_to != (int)to))
        return s_cut_may = 0;   /* (the menu's own switch begins once the coming race is warm: its void is short) */
    if (!s_sq.on || s_to != (int)to)
        world_begin(to, anchor, by);
    double t;
    int may;
    if (!s_sq.cut && ready && !s_wm.decided)
        s_wm.decided = 1, s_wm.differs = anchor_machine_differs(to);
    if (menu_clocked()) {
        if (!menu_change_clock || !menu_change_clock(&t))
            return s_cut_may = 1;   /* (no camera of the menu's to play it on: the cut at once) */
        may = !s_sq.cut && ready && t + SL_FRAME_S >= app_sceneload_cut_due() - 1e-6;
    } else {
        if (!sq_clock(&t))
            return s_cut_may = 0;
        /* (the menu's own switch: in the void's middle; the jump of a RETRY: at its own frame's start; the rest: the new
         * world's first frame at OUT's end) */
        const double lead = to == APP_WORLD_MENU || to == APP_WORLD_SAME ? 0 : SL_FRAME_S;
        may = !s_sq.cut && ready && t + lead >= app_sceneload_cut_due() - 1e-6;
    }
    may = may && (!menu_change_landed || menu_change_landed(t));   /* (the camera on the new world's own: every change's) */
    /* (render1-vk135) the anchor's machine differs across the cut: the old one out so it is gone by the cut (OUT's last
     * machine_out seconds, or at once once the void holds), the cut only once it is gone; the new one in from the cut */
    if (s_wm.differs && !s_sq.cut) {
        if (!(s_mc.world && (s_mc.phase == MC_OUT || s_mc.phase == MC_GONE)) &&
            t + SL_FRAME_S >= app_sceneload_cut_due() - N.machine_out - 1e-6)
            mc_begin_out(0, 1);
        if (s_mc.phase == MC_OUT && s_mc.from - mc_t() <= -MC_GRAIN_HALF)
            s_mc.phase = MC_GONE, s_mc.f0 = app_frame_number();
        may = may && s_mc.world && s_mc.phase == MC_GONE;
    }
    return s_cut_may = may;
}
static void ho_cut(const char *world);   /* ("THE HAND-OVER CHECK", below) */
void app_world_change_cut(void)
{
    double t;
    if (!s_sq.on || s_sq.cut || s_to == SL_NONE || !(menu_clocked() ? menu_change_clock && menu_change_clock(&t) : sq_clock(&t)))
        return;
    app_sceneload_cut_at(t);
    if (s_wm.differs && s_mc.world)
        app_machine_change_swapped();   /* (render1-vk135: the new world's anchor builds in from the cut) */
    if (menu_change_cut)
        menu_change_cut();
    gfx_motion_cut();   /* (no motion across the cut: only the machine is seen, and it stands where it stood) */
    s_cut_may = 0;
    ho_cut(WORLD_NAMES[s_to]);   /* ("THE HAND-OVER CHECK": the next drawn frame is the new world's) */
    fprintf(stderr, "app: world change: the cut to %s at %.3f s, frame %llu\n", WORLD_NAMES[s_to], t, (unsigned long long)app_frame_number());
}
void app_world_change_drop(void)
{
    if (!s_sq.on || s_to == SL_NONE)
        return;
    if (s_mc.world && (s_mc.phase == MC_OUT || s_mc.phase == MC_GONE))
        app_machine_change_swapped();   /* (render1-vk135: let go before its cut: the old machine builds back) */
    s_wm.decided = s_wm.differs = 0;
    app_sceneload_drop();
    if (menu_change_drop)
        menu_change_drop();
    s_to = SL_NONE, s_cut_may = 0;
}
int app_world_change_clock(app_world to, double *t) { return s_sq.on && s_to == (int)to && !s_sq.cut && sq_clock(t); }
int app_world_change_cut_may(void) { return __atomic_load_n(&s_cut_may, __ATOMIC_RELAXED); }

/* The anchor's flames (sim_rules_picture.c "The flames' share"): as a throttle let off, they go out over OUT and the void's
 * first half (to nothing at the cut, smooth); after the cut they come back to the new race's own over SL_FLAME_IN_S (a race
 * at its gate has none: nothing to come back; the menu's next demo race at speed has its flames ease on). The share is the
 * sequence's at the last post point (the draws of a frame come before its post point: a frame behind, as smooth). The demo
 * test's "cut" switches nothing: its flames go out and come back on the same race */
#define SL_FLAME_IN_S 0.5
static float s_flame = 1;
static int s_flame_anchor = -1;
static float burner_share(uint32_t machine) { return (int)machine - 1 == s_flame_anchor ? s_flame : 1.0f; }
static void flame_at(double t, int running)
{
    if (!running || s_hold.on || s_sq.drive) {   /* (driving through a load: the player's own flames stay real) */
        s_flame = 1, s_flame_anchor = -1;
        return;
    }
    s_flame_anchor = s_want;
    s_flame = (float)(s_sq.cut ? smooth((t - s_sq.cut_t) / SL_FLAME_IN_S) : 1 - smooth(t / app_sceneload_cut_due()));
}

/* The world's glows (the owner, 2026-11-19: "the lights switch on"; sim_rules_picture.c "The world's glows"): a glow mesh's
 * share at its centre, as Aurora's pass reads its place's clock: s = clock - sweep (far)^power, far = d / reach held to 1 (at
 * or beyond the horizon: v4's extent's, as the sky's), d its distance from the anchor's body; 0 before the blue step, up
 * across it (smoothstep, the pass's own blue ease), 1 from the colour on; the whole world's dim too. The numbers are the
 * last post point's (the draws of a frame come before its post point), its clock run on by its last step (a field's; none
 * across a jump: the cut); the anchor's place is this frame's (its drawn body's place under this frame's view, mtxB). No
 * load at the last post point: < 0, nothing changes. Aurora keeps glow-marked draws aside after a frame with the command:
 * the same frames */
static struct {
    int on;
    float clock, step, sweep, reach, power, violet, blue, dim, extent;
    int anchor;
    float frame[12];
} s_glow;
static void glow_note(const app_scene_load *n)
{
    if (!n) {
        s_glow.on = 0;
        return;
    }
    const float d = n->clock - s_glow.clock;
    s_glow.step = s_glow.on && fabsf(d) < 0.05f ? d : 0.f;
    s_glow.on = 1, s_glow.clock = n->clock, s_glow.sweep = n->sweep, s_glow.reach = n->reach, s_glow.power = n->power;
    s_glow.violet = n->violet, s_glow.blue = n->blue, s_glow.dim = n->dim, s_glow.extent = n->extent;
    s_glow.anchor = n->anchor;
    memcpy(s_glow.frame, n->frame, sizeof s_glow.frame);
}
static float glow_share(const float c[3])
{
    if (!s_glow.on)
        return -1;
    if (!c)
        return 0;   /* (a load runs) */
    float a[3] = {s_glow.frame[3], s_glow.frame[7], s_glow.frame[11]};   /* (no anchor: the frame's, as Aurora's) */
    const uint32_t m = s_glow.anchor >= 0 ? sim_img_machine((uint32_t)s_glow.anchor) : 0;
    if (s_glow.anchor >= 0 && arena_ok(m, BODY_POSE + 48u)) {
        float v[12];
        mtx_read(MTX_B, v);
        for (int r = 0; r < 3; r++)
            a[r] = v[4 * r] * sim_gf(m + BODY_POSE + 12u) + v[4 * r + 1] * sim_gf(m + BODY_POSE + 28u) +
                   v[4 * r + 2] * sim_gf(m + BODY_POSE + 44u) + v[4 * r + 3];
    }
    const float dx = c[0] - a[0], dy = c[1] - a[1], dz = c[2] - a[2];
    const float reach = fmaxf(s_glow.reach, 1.f), d = sqrtf(dx * dx + dy * dy + dz * dz);
    float far = fminf(fmaxf(d / reach, 0.f), 1.f);
    if (far >= 1.f)
        far = s_glow.extent > 0.f ? fminf(s_glow.extent / reach, 1.f) : 1.f;
    const float s = s_glow.clock + s_glow.step - s_glow.sweep * powf(far, s_glow.power);
    const float g = (float)smooth((s - s_glow.violet) / fmaxf(s_glow.blue, 1e-4f));
    return g * (1.f - fminf(fmaxf(s_glow.dim, 0.f), 1.f));
}

/* ---- The motion log (APP_SCENE_LOAD_MOTION_LOG=1, a test: before/after graphs of the camera across a load) ----
 * One "slmotion:" line per true frame, key=value, from 60 frames before a sequence begins (kept in a ring until then)
 * until 240 frames after it ends; with the scene load off, from the race's start (the cut) for 600 frames, so a plain
 * start is logged the same way. The camera is the one the frame was drawn with (view watch: mtxB and the projection
 * right after fn_1_5948 and the view hook), read back, not planned. Reads only. */
extern __thread int sim_frame_stands;   /* sim_step.h */
__attribute__((weak)) int menu_view_kind(void);   /* menu.c: 1 the menu's camera drawn, 2 ours in the game's record, 0 the game's */
__attribute__((weak)) int menu_view_planned(void);   /* menu.c: the view drawn is a change's camera of ours (render1-vk153) */
#define ML_RING 60
#define ML_TAIL 240
#define ML_BASE 600
#define ML_LINE 1024
static struct {
    int on, open, baseline;
    uint64_t until;          /* the last frame logged once the end is known; 0 not yet */
    char ring[ML_RING][ML_LINE];
    unsigned n, at;
} s_ml;
static void motion_open(int baseline)
{
    if (s_ml.on <= 0 || s_ml.open)
        return;
    for (unsigned i = 0; i < s_ml.n; i++)
        fputs(s_ml.ring[(s_ml.at + ML_RING - s_ml.n + i) % ML_RING], stderr);
    s_ml.n = 0, s_ml.open = 1, s_ml.baseline = baseline;
    s_ml.until = baseline ? app_frame_number() + ML_BASE : 0;
    fprintf(stderr, "slmotion: open frame=%llu baseline=%d\n", (unsigned long long)app_frame_number(), baseline);
}
static void motion_close(void)
{
    if (s_ml.open && !s_ml.until)
        s_ml.until = app_frame_number() + ML_TAIL;
}
static const char *ml_phase(int running, double t)
{
    if (!running)
        return s_ml.open && !s_ml.baseline && s_ml.until ? "after" : "none";
    if (t < out_s() && !(s_sq.cut && !menu_own()))
        return "out";
    return t < in_at(t) ? "void" : t < whole_at(t) ? "in" : "hud";
}
const char *app_sceneload_phase(void)
{
    double t = 0;
    if (!s_sq.on)
        return NULL;
    return s_hold.on ? "held" : sq_clock(&t) ? ml_phase(1, t) : "waiting";
}
static void motion_line(int running, double t, const app_scene_load *n)
{
    if (!s_ml.on)
        return;
    const uint64_t f = app_frame_number();
    char b[ML_LINE];
    int k = 0;
#define ML(...) (k += k < ML_LINE ? snprintf(b + k, (size_t)(ML_LINE - k), __VA_ARGS__) : 0)
    ML("slmotion: f=%llu", (unsigned long long)f);
    if (running)
        ML(" t=%.4f ph=%s u=%.4f", t, ml_phase(running, t), s_sq.own == SL_RACE ? fmin(fmax(t / app_sceneload_camera_span(), 0.0), 1.0) : -1.0);
    else
        ML(" t=- ph=%s u=-", ml_phase(running, t));
    const int kind = menu_view_kind ? menu_view_kind() : -1;
    ML(" cam=%s", kind == 1 ? "menu" : kind == 2 ? "ours" : kind == 3 ? "held" : kind == 0 ? "game" : "?");
    /* the drawn view: the view watch's this frame, else mtxB at the post point */
    float V[12], P[7] = {0};
    const int watched = s_vw.frame == f;
    if (watched)
        memcpy(V, s_vw.view, sizeof V), memcpy(P, s_vw.proj, sizeof P);
    else
        mtx_read(MTX_B, V);
    float Vi[12];
    m34_inverse(V, Vi);
    const float eye[3] = {Vi[3], Vi[7], Vi[11]};
    float dir[3] = {-V[8], -V[9], -V[10]}, up[3] = {V[4], V[5], V[6]};
    const double tn = watched && P[0] == 0.0f && P[3] > 0 ? 1.0 / P[3] : 0;
    ML(" src=%s eye=%.3f,%.3f,%.3f dir=%.4f,%.4f,%.4f fovy=%.3f tan=%.5f shift=%.4f", watched ? "drawn" : "post", eye[0], eye[1],
       eye[2], dir[0], dir[1], dir[2], tn > 0 ? 2.0 * atan(tn) * 57.29577951308232 : 0.0, tn, watched ? P[2] : 0.0f);
    /* the anchor: the followed racer, its drawn body (+0x14C) */
    const int a = followed();
    const uint32_t m = a >= 0 ? sim_img_machine((uint32_t)a) : 0;
    if (a >= 0 && arena_ok(m, 0x620)) {
        float W[12], Wi[12], F[12], el[3], dl[3], ul[3];
        mtx_read(m + BODY_POSE, W);
        m34_inverse(W, Wi);
        m34_mul(V, W, F);
        for (int r = 0; r < 3; r++) {
            el[r] = Wi[4 * r] * eye[0] + Wi[4 * r + 1] * eye[1] + Wi[4 * r + 2] * eye[2] + Wi[4 * r + 3];
            dl[r] = Wi[4 * r] * dir[0] + Wi[4 * r + 1] * dir[1] + Wi[4 * r + 2] * dir[2];
            ul[r] = Wi[4 * r] * up[0] + Wi[4 * r + 1] * up[1] + Wi[4 * r + 2] * up[2];
        }
        const float nd = sqrtf(dl[0] * dl[0] + dl[1] * dl[1] + dl[2] * dl[2]), nu = sqrtf(ul[0] * ul[0] + ul[1] * ul[1] + ul[2] * ul[2]);
        for (int r = 0; r < 3; r++)
            dl[r] /= nd > 0 ? nd : 1, ul[r] /= nu > 0 ? nu : 1;
        ML(" anchor=%d eyel=%.3f,%.3f,%.3f dirl=%.4f,%.4f,%.4f upl=%.4f,%.4f,%.4f av=%.3f,%.3f,%.3f mw=%.2f,%.2f,%.2f kmh=%.1f", a,
           el[0], el[1], el[2], dl[0], dl[1], dl[2], ul[0], ul[1], ul[2], F[3], F[7], F[11], W[3], W[7], W[11],
           sim_gf(m + SIM_MACHINE_SPEED));
    } else
        ML(" anchor=%d", a);
    if (n)
        ML(" sent=1 clk=%.4f sweep=%.3f reach=%.0f power=%.3f dim=%.3f void=%.3f hud=%.3f ext=%.1f whole=%.4f cut=%d inat=%.4f "
           "lead=%.4f build=%.4f", n->clock, n->sweep, n->reach, n->power, n->dim, n->voidLevel, n->hud, n->extent,
           running && whole_at(t) < SL_NEVER ? whole_at(t) : -1.0, s_sq.cut, running && in_at(t) < SL_NEVER ? in_at(t) : -1.0,
           s_sq.planned ? s_sq.lead : -1.0, s_sq.planned ? s_sq.build : -1.0);
    if (!n)
        ML(" sent=0");
    ML(" flame=%.3f stands=%d step=%u cd=%u phase=%X", s_flame, sim_frame_stands, sim_img_control(124),
       sim_g16(SIM_MAIN_REL + SIM_START_COUNTDOWN), sim_g16(SIM_PHASE));
    /* the game's camera: its mode (state +0x48), the chase record's view (+0xA4) and kind (+0xA8: fn_1_6514's, 0 the
     * chase's own; the starter places itself only then), its field (+8) */
    const uint32_t g = sim_g32(CAM_STATE), c = sim_g32(CAM_CHASE);
    ML(" cmode=%d", arena_ok(g, 0x50) ? (int8_t)sim_g8(g + 0x48) : -99);
    if (arena_ok(c, 0x200))   /* (and its eased state: +0x8C the eye's offset, +6 the pitch, +0x70 the lerp, +0x7C/+0x80) */
        ML(" cview=%d ckind=%d cfov=%.3f c8c=%.4f,%.4f,%.4f c6=%d c70=%.4f c7c=%.4f c80=%.4f", (int16_t)sim_g16(c + 0xA4),
           (int16_t)sim_g16(c + 0xA8), sim_gf(c + 8), sim_gf(c + 0x8C), sim_gf(c + 0x90), sim_gf(c + 0x94), (int16_t)sim_g16(c + 6),
           sim_gf(c + 0x70), sim_gf(c + 0x7C), sim_gf(c + 0x80));
    /* the countdown's starter, viewport 0's record (.bss 0x85298: +0 its place, +0x7C the count it last ran at, +0x7F done) */
    const uint32_t st = SIM_BSS(0x85298);
    ML(" st=%.1f,%.1f,%.1f st7c=%u st7f=%u\n", sim_gf(st), sim_gf(st + 4), sim_gf(st + 8), sim_g16(st + 0x7C), sim_g8(st + 0x7F));
#undef ML
    if (k >= ML_LINE)
        b[ML_LINE - 2] = '\n', b[ML_LINE - 1] = 0;
    if (s_ml.open) {
        fputs(b, stderr);
        if (s_ml.until && f >= s_ml.until)
            s_ml.open = 0, fprintf(stderr, "slmotion: closed frame=%llu\n", (unsigned long long)f);
        return;
    }
    memcpy(s_ml.ring[s_ml.at], b, sizeof b);
    s_ml.at = (s_ml.at + 1) % ML_RING;
    if (s_ml.n < ML_RING)
        s_ml.n++;
}

/* ---- THE HAND-OVER CHECK (render1-vk136; the owner 2026-11-29 on try copy 9: "Should the camera not always be perfectly
 * keyframed to whatever camera it is going into? ... the transition from the lobby camera to the player camera in a race is
 * not perfect, there's a small jump") ----
 * THE RULE: at every hand-over between one camera and the next (a world change's cut; the camera's owner changing: the
 * menu's camera path, a camera of ours in the game's record, the game's own) the last frame of the one and the first of the
 * next are ONE continuous camera: place, direction, field, the lens shift and the aspect. Measured on what was DRAWN (the
 * view watch: the view and projection right after the game built them, every true frame) as the jump against what a
 * continuous camera would do: the second difference over three true frames (a camera moving steadily jumps 0). The place
 * and direction: the smaller of the jump in the world and in the anchor machine's frame (its drawn body made rigid): a frame
 * that ran two steps or none moves the machine and its camera alike (the world's jump, not the machine's), and a driven
 * machine's body wobbles under a smooth camera (the machine's, not the world's); across a cut only the machine's frame (the
 * world is another). The anchor's place on the screen (px at 2560x1440), the field's tangent, the lens shift and the aspect
 * as drawn. A camera has a roughness of its own (a driven machine's chase camera: ~0.3 units, ~2 degrees a frame): a jump is
 * one above HO_LIMIT plus HO_ROUGH times the larger median of the 6 frames before and the 3 after (the hand-over's own frame
 * and the next, which holds the jump's mirror, left out). The next HO_WATCH true frames are watched the same way against the
 * 8 before each, so the game's own camera moving discontinuously after the hand-over (its set-up again as the countdown
 * starts) shows as a jump with its step; and the change's own way from its start to its cut is watched the same way (the
 * swing onto the destination's camera jumping inside: a read of it taken mid-step). A long frame (the host held, over
 * HO_LONG times the frames' usual interval) and the one after it are not judged, said in the summary: a camera clocked in
 * time moves more over it, a hitch of the frame's, not the camera's. Above: "[camera] THE HAND-OVER CHECK FAILURE", in every
 * build, every change; the thresholds are this table. APP_CAMCHECK_LOG=1 (a test): one "camck:" line per true frame. Reads
 * only; ~2 us a frame. */
#define HO_PLACE 0.05    /* game units: the eye's jump */
#define HO_DIR 0.2       /* degrees: the aim's or the up's jump */
#define HO_TAN 0.002     /* the vertical half field's tangent's jump */
#define HO_SHIFT 0.002   /* the lens shift's jump (the projection's P02) */
#define HO_ASPECT 0.001  /* the aspect's change */
#define HO_SCREEN 4.0    /* px at 2560x1440: the anchor's place on the screen, its jump */
#define HO_ROUGH 3.0     /* a jump: over the limit plus this many times the camera's own roughness there */
#define HO_WATCH 180     /* true frames watched after a hand-over (3 s) */
#define HO_FLIP 20.0     /* degrees: a camera of ours or the menu's own turning over this in one frame's jump: a flip, a FAILURE */
#define HO_LONG 1.8      /* a frame this many times the usual interval (the median of the last 8) and over 8 ms: long */
enum { HO_P, HO_D, HO_T, HO_S, HO_A, HO_X, HO_N };
static const double HO_LIMIT[HO_N] = {HO_PLACE, HO_DIR, HO_TAN, HO_SHIFT, HO_ASPECT, HO_SCREEN};
typedef struct {
    uint64_t f;
    int kind, anchor, on_screen;
    int planned;                     /* (render1-vk153) a change's camera of ours drawn (menu_view_planned): judged in a watch */
    unsigned world;                  /* the cuts so far: a sample of another world is compared in the machine's frame only */
    uint32_t step, cd;
    double e[3], d[3], u[3], el[3], dl[3], ul[3], tan, shift, aspect, sx, sy;
    double t;                        /* seconds (the frame's own clock: a camera clocked in time) */
    double o[3], p2, p4;             /* (render1-vk157) the anchor's place, the projection's P02 and P12 (a design's screen place) */
} ho_sample;
#define HO_RING 8
static struct {
    int log;
    unsigned world;
    ho_sample h[3];
    int n;                           /* consecutive true frames kept (h[2] the newest) */
    double r[HO_RING][HO_N];         /* the last frames' jumps (the roughness), newest at rn - 1 */
    int rn;
    int cut;                         /* a world change's cut made: the next drawn frame is the new world's */
    char cut_what[64];
    /* the hand-over being judged: its jump, the roughness before, the frames after still to come */
    int judging;
    double J[HO_N], Rb[HO_N], ra[3][HO_N];
    int ran, skip;
    char what[96];
    uint64_t f0;
    uint32_t step0, cd0;
    int anchor0;
    /* the watch after it */
    int watch, wopen, wn;   /* (wn: the frames watched so far) */
    char wwhat[96];         /* (what the watch is after: a hand-over, or a change's way from its start) */
    double mx[HO_N];
    uint32_t mx_step[HO_N];
    int failed;
    unsigned events, failures;
    /* the frames' intervals (a long frame not judged) and the change's way watched from its start (ho_begin) */
    double t_last, dt[HO_RING];
    int dtn, long_skip;
    unsigned longs;
    int begin;
    char begin_what[64];
    uint64_t f_event;       /* the frame of the last hand-over (the pictures between near it: s_bw) */
    /* (render1-vk153) a watch's frames drawn by a camera's OWN (the destination's after it took over: the game's, the menu's
     * own follow and road camera) are not a hand-over's: their jumps are REPORTED with their size and whose camera, not
     * counted as FAILURES; the hand-over itself (our last frame against the destination's first) and every frame of ours are
     * judged as before */
    int own_said;           /* this watch's first report said */
    double own_mx[HO_N];
    uint32_t own_mx_step[HO_N];
    int own_kind;
    unsigned reported;      /* watches with a camera's own jump reported */
    /* (render1-vk157) a plan of ours judged against its own design (menu_view_design): the frames so judged, the largest
     * residual jumps; a hand-over into a plan from a live source judged by equality with the source's own camera (eq) */
    unsigned designed;
    double des_mx[HO_N];
    uint64_t des_mx_f[HO_N];
    int eq;
} s_ho;
static double ho_angle(const double a[3], const double p[3])   /* degrees between a and p (p not unit) */
{
    const double n = sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    if (!(n > 1e-9))
        return 0;
    double c = (a[0] * p[0] + a[1] * p[1] + a[2] * p[2]) / n;
    c = c > 1 ? 1 : c < -1 ? -1 : c;
    return acos(c) * 57.29577951308232;
}
static void ho_pd(const double *ea, const double *eb, const double *ec, const double *da, const double *db, const double *dc,
                  const double *ua, const double *ub, const double *uc, double r, double *place, double *dir)
{
    double p = 0, pd[3], pu[3];   /* (r: the motion from b on is r times the motion from a to b: 1 by frames, else by time) */
    for (int i = 0; i < 3; i++) {
        const double k = ec[i] - (eb[i] + r * (eb[i] - ea[i]));
        p += k * k;
        pd[i] = db[i] + r * (db[i] - da[i]), pu[i] = ub[i] + r * (ub[i] - ua[i]);
    }
    const double ad = ho_angle(dc, pd), au = ho_angle(uc, pu);
    *place = sqrt(p), *dir = ad > au ? ad : au;
}
/* the jumps of c against the steady motion of a, b at ratio r */
static void ho_jumps_r(const ho_sample *a, const ho_sample *b, const ho_sample *c, double r, double j[HO_N])
{
    double pl, dl, pw, dw;
    ho_pd(a->el, b->el, c->el, a->dl, b->dl, c->dl, a->ul, b->ul, c->ul, r, &pl, &dl);
    if (a->world == c->world) {
        ho_pd(a->e, b->e, c->e, a->d, b->d, c->d, a->u, b->u, c->u, r, &pw, &dw);
        pl = pw < pl ? pw : pl, dl = dw < dl ? dw : dl;
    }
    j[HO_P] = pl, j[HO_D] = dl;
    j[HO_T] = fabs(c->tan - (b->tan + r * (b->tan - a->tan)));
    j[HO_S] = fabs(c->shift - (b->shift + r * (b->shift - a->shift)));
    j[HO_A] = fabs(c->aspect - b->aspect);
    j[HO_X] = a->on_screen && b->on_screen && c->on_screen ?
                  hypot(c->sx - (b->sx + r * (b->sx - a->sx)), c->sy - (b->sy + r * (b->sy - a->sy))) : 0;
}
/* ... the smaller of the two: steady by frames (a camera that moves by the game's steps) and steady in time (one clocked by
 * the menu's clock, under frames of uneven length: run l3, the race start's swing, a frame 0.6 of the next) */
static void ho_jumps(const ho_sample *a, const ho_sample *b, const ho_sample *c, double j[HO_N])
{
    ho_jumps_r(a, b, c, 1.0, j);
    const double ab = b->t - a->t, bc = c->t - b->t;
    if (!(ab > 1e-4 && bc > 1e-4))
        return;
    const double r = bc / ab;
    if (!(r > 0.2 && r < 5.0) || fabs(r - 1) < 1e-3)
        return;
    double k[HO_N];
    ho_jumps_r(a, b, c, r, k);
    for (int i = 0; i < HO_N; i++)
        j[i] = k[i] < j[i] ? k[i] : j[i];
}
static double ho_median(double v[], int n)
{
    for (int i = 1; i < n; i++)
        for (int k = i; k > 0 && v[k] < v[k - 1]; k--) {
            const double t = v[k];
            v[k] = v[k - 1], v[k - 1] = t;
        }
    return n ? (n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2])) : 0;
}
/* the roughness of the last `n` frames kept (each measure's median) */
static void ho_rough(int n, double R[HO_N])
{
    n = n < s_ho.rn ? n : s_ho.rn;
    for (int i = 0; i < HO_N; i++) {
        double v[HO_RING];
        for (int k = 0; k < n; k++)
            v[k] = s_ho.r[(s_ho.rn - 1 - k) % HO_RING][i];
        R[i] = ho_median(v, n);
    }
}
static int ho_over(const double j[HO_N], const double R[HO_N], int *which)
{
    for (int i = 0; i < HO_N; i++)
        if (!(j[i] <= HO_LIMIT[i] + HO_ROUGH * R[i])) {
            *which = i;
            return 1;
        }
    return 0;
}
static int ho_line(char *b, size_t n, const double j[HO_N], const double R[HO_N])
{
    return snprintf(b, n, "place %.3f, direction %.3f deg, field %.4f, shift %.4f, aspect %.4f, screen %.1f px (its own roughness: "
                    "%.3f, %.3f deg, %.4f, %.4f, -, %.1f px)", j[HO_P], j[HO_D], j[HO_T], j[HO_S], j[HO_A], j[HO_X], R[HO_P], R[HO_D],
                    R[HO_T], R[HO_S], R[HO_X]);
}
static const char *const HO_WORD[HO_N] = {"place", "direction", "field", "shift", "aspect", "screen"};
/* (render1-vk153) whose camera a sample's is: a change's of ours, or a camera's own */
static const char *ho_whose(const ho_sample *s)
{
    return s->kind == 2 ? "our camera in the game's record" : s->kind == 1 ? (s->planned ? "our camera on the menu's path (a change's plan)"
                                                                                       : "the menu's own camera")
                                                                          : "the game's camera";
}
static void ho_watch_end(void)
{
    if (!s_ho.wopen)
        return;
    s_ho.wopen = 0;
    fprintf(stderr, "[camera] the hand-over check: after %s: the camera's largest jumps over the next frames: place %.3f (step %u), "
            "direction %.3f deg (step %u), field %.4f (step %u), shift %.4f, aspect %.4f, screen %.1f px (step %u): %s\n", s_ho.wwhat,
            s_ho.mx[HO_P], s_ho.mx_step[HO_P], s_ho.mx[HO_D], s_ho.mx_step[HO_D], s_ho.mx[HO_T], s_ho.mx_step[HO_T], s_ho.mx[HO_S],
            s_ho.mx[HO_A], s_ho.mx[HO_X], s_ho.mx_step[HO_X], s_ho.failed ? "a jump (said above)" : "continuous");
    if (s_ho.own_said)
        fprintf(stderr, "[camera] the hand-over check: after %s: REPORTED, not a hand-over's: %s's own bends over the next frames, the "
                "largest: place %.3f (step %u), direction %.3f deg (step %u), field %.4f (step %u), screen %.1f px (step %u)\n", s_ho.wwhat,
                s_ho.own_kind == 3 ? "our plan's design and its ends" : s_ho.own_kind == 1 ? "the menu's camera" : "the game's camera",
                s_ho.own_mx[HO_P], s_ho.own_mx_step[HO_P],
                s_ho.own_mx[HO_D], s_ho.own_mx_step[HO_D], s_ho.own_mx[HO_T], s_ho.own_mx_step[HO_T], s_ho.own_mx[HO_X],
                s_ho.own_mx_step[HO_X]);
    s_ho.watch = 0, s_ho.own_said = 0;
}
/* the hand-over's own verdict, once the frames after it are in (or another hand-over comes first) */
static void ho_judge(void)
{
    if (!s_ho.judging)
        return;
    s_ho.judging = 0;
    double v[3], R[HO_N];
    for (int i = 0; i < HO_N; i++) {
        for (int k = 0; k < s_ho.ran; k++)
            v[k] = s_ho.ra[k][i];
        const double ra = ho_median(v, s_ho.ran);
        R[i] = s_ho.eq ? 0 : s_ho.Rb[i] > ra ? s_ho.Rb[i] : ra;   /* (an equality: no roughness) */
    }
    s_ho.eq = 0;
    int which = 0;
    const int over = ho_over(s_ho.J, R, &which);
    char b[320];
    ho_line(b, sizeof b, s_ho.J, R);
    s_ho.failures += over;
    fprintf(stderr, "[camera] %s: %s at frame %llu (step %u, countdown %u, anchor %d)%s%s: %s\n",
            over ? "THE HAND-OVER CHECK FAILURE" : "the hand-over check", s_ho.what, (unsigned long long)s_ho.f0, s_ho.step0, s_ho.cd0,
            s_ho.anchor0, over ? ", its " : "", over ? HO_WORD[which] : "", b);
}
/* a world change's start (world_begin): its way to the cut is watched (the next drawn frame on) */
static void ho_begin(const char *world)
{
    s_ho.begin = 1;
    snprintf(s_ho.begin_what, sizeof s_ho.begin_what, "%s", world);
}
/* the frame's interval against the usual: a long frame (it and the next not judged: long_skip); its time */
static double ho_long(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);   /* (as app_step.c's step_now_ns) */
    const double t = ts.tv_sec + ts.tv_nsec * 1e-9, dt = s_ho.t_last > 0 ? t - s_ho.t_last : 0;
    s_ho.t_last = t;
    double v[HO_RING];
    const int n = s_ho.dtn < HO_RING ? s_ho.dtn : HO_RING;
    for (int k = 0; k < n; k++)
        v[k] = s_ho.dt[k];
    const double usual = ho_median(v, n);
    const int is_long = n >= 4 && dt > 0.008 && dt > HO_LONG * usual;
    if (!is_long && dt > 0)
        s_ho.dt[s_ho.dtn++ % HO_RING] = dt, s_ho.dtn = s_ho.dtn > 2 * HO_RING ? s_ho.dtn - HO_RING : s_ho.dtn;
    if (is_long)
        s_ho.long_skip = 2, s_ho.longs++;
    return t;
}
/* the cut of a world change (app_world_change_cut): the next drawn frame is the new world's */
static void ho_cut(const char *world)
{
    s_ho.cut = 1;
    snprintf(s_ho.cut_what, sizeof s_ho.cut_what, "%s", world);
}
int app_sceneload_cut_pending(void) { return s_ho.cut; }
static int ho_take(ho_sample *s)
{
    const uint64_t f = app_frame_number();
    const int a = followed();
    const uint32_t m = a >= 0 ? sim_img_machine((uint32_t)a) : 0;
    if (s_vw.frame != f || gfx_background || a < 0 || !arena_ok(m, 0x620) || s_vw.proj[0] != 0.0f || !(s_vw.proj[3] > 0))
        return 0;   /* (nothing drawn this frame, or no anchor) */
    memset(s, 0, sizeof *s);
    s->f = f, s->anchor = a, s->step = sim_img_control(124), s->cd = sim_g16(SIM_MAIN_REL + SIM_START_COUNTDOWN);
    s->kind = menu_view_kind ? menu_view_kind() : 0;
    s->planned = menu_view_planned ? menu_view_planned() : s->kind == 2;
    const float *V = s_vw.view, *P = s_vw.proj;
    float Vi[12];
    m34_inverse(V, Vi);
    for (int i = 0; i < 3; i++)
        s->e[i] = Vi[4 * i + 3], s->d[i] = -V[8 + i], s->u[i] = V[4 + i];
    s->tan = 1.0 / P[3], s->shift = P[2], s->aspect = P[1] > 0 ? P[3] / P[1] : 0;
    float W[12];   /* the anchor's drawn body made rigid (its axes normalised, Gram-Schmidt) */
    mtx_read(m + BODY_POSE, W);
    double R[3][3], o[3] = {W[3], W[7], W[11]};
    s->o[0] = o[0], s->o[1] = o[1], s->o[2] = o[2], s->p2 = P[2], s->p4 = P[4];
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++)
            R[r][c] = W[4 * r + c];
    for (int c = 0; c < 3; c++) {
        for (int k = 0; k < c; k++) {
            const double dt = R[0][c] * R[0][k] + R[1][c] * R[1][k] + R[2][c] * R[2][k];
            for (int r = 0; r < 3; r++)
                R[r][c] -= dt * R[r][k];
        }
        const double nn = sqrt(R[0][c] * R[0][c] + R[1][c] * R[1][c] + R[2][c] * R[2][c]);
        for (int r = 0; r < 3; r++)
            R[r][c] /= nn > 1e-12 ? nn : 1;
    }
    for (int c = 0; c < 3; c++) {
        s->el[c] = R[0][c] * (s->e[0] - o[0]) + R[1][c] * (s->e[1] - o[1]) + R[2][c] * (s->e[2] - o[2]);
        s->dl[c] = R[0][c] * s->d[0] + R[1][c] * s->d[1] + R[2][c] * s->d[2];
        s->ul[c] = R[0][c] * s->u[0] + R[1][c] * s->u[1] + R[2][c] * s->u[2];
    }
    /* its place on the screen: the view, then the projection (GX's form: P00 x + P02 z, P11 y + P12 z over -z); counted only
     * well in front of the eye and near the picture (a machine behind the eye or far outside jumps by its projection alone) */
    double v[3];
    for (int r = 0; r < 3; r++)
        v[r] = V[4 * r] * o[0] + V[4 * r + 1] * o[1] + V[4 * r + 2] * o[2] + V[4 * r + 3];
    if (v[2] < -1.0) {
        const double x = (P[1] * v[0] + P[2] * v[2]) / -v[2], y = (P[3] * v[1] + P[4] * v[2]) / -v[2];
        s->on_screen = fabs(x) < 1.25 && fabs(y) < 1.25;
        s->sx = x * 1280.0, s->sy = y * 720.0;
    }
    return 1;
}
/* ---- (render1-vk157) a move of ours judged against its own plan (menu.c "THE CHECK's design of our plans") ----
 * A plan of ours draws a designed curve: its second difference is the design's (START's swing round the machine from far
 * out: 0.217 a frame at part b 1405), not a jump. Its frames are judged instead by the second difference of drawn less
 * designed, the design being the plan as it stands now at each of the last three true frames with that frame's own ends: 0
 * for a plan that carries its ends (the source and destination cameras' own motion is theirs), the step itself where the plan
 * changed (a span moved, a late read's switch, a way round flipped, a source replaced, a lead taken up at once). Judged
 * against HO_LIMIT alone (a plan has no roughness of its own; the shift and the aspect by their plain jumps and roughness, as
 * every camera's); the plain second difference over the limit is REPORTED as
 * the ends' own motion and the design's bend. A hand-over into a plan from a live source: our first frame against the
 * source's own camera at that frame, by equality (HO_LIMIT alone). The screen place: the design's view with the drawn
 * projection's lens terms and the design's field. */
__attribute__((weak)) int menu_view_design(float view[3][12], double tan[3], double our[3], uint64_t f[3], float src[12],
                                           double *src_tan, int *src_on);
static void ho_view_words(const float V[12], double tan, const ho_sample *s, double e[3], double d[3], double u[3], double *sx,
                          double *sy, int *on)
{
    float Vi[12];
    m34_inverse(V, Vi);
    for (int i = 0; i < 3; i++)
        e[i] = Vi[4 * i + 3], d[i] = -V[8 + i], u[i] = V[4 + i];
    double v[3];
    for (int r = 0; r < 3; r++)
        v[r] = V[4 * r] * s->o[0] + V[4 * r + 1] * s->o[1] + V[4 * r + 2] * s->o[2] + V[4 * r + 3];
    *on = 0, *sx = *sy = 0;
    const double p3 = tan > 0 ? 1.0 / tan : 0, p1 = s->aspect > 0 ? p3 / s->aspect : 0;
    if (v[2] < -1.0 && p3 > 0) {
        const double x = (p1 * v[0] + s->p2 * v[2]) / -v[2], y = (p3 * v[1] + s->p4 * v[2]) / -v[2];
        *on = fabs(x) < 1.25 && fabs(y) < 1.25;
        *sx = x * 1280.0, *sy = y * 720.0;
    }
}
static double ho_dd(const double a[3], const double b[3], const double c[3])   /* |c - 2b + a| */
{
    double n = 0;
    for (int i = 0; i < 3; i++) {
        const double k = c[i] - 2 * b[i] + a[i];
        n += k * k;
    }
    return sqrt(n);
}
/* the jumps of drawn less designed over a, b, c (consecutive frames of one plan): 1 when the design is there */
static int ho_design_jumps(const ho_sample *a, const ho_sample *b, const ho_sample *c, double j[HO_N])
{
    float V[3][12], src[12];
    double tn[3], our[3], st;
    uint64_t f[3];
    int so;
    if (!menu_view_design || menu_view_design(V, tn, our, f, src, &st, &so) != 3 || f[0] != a->f || f[1] != b->f || f[2] != c->f)
        return 0;
    const ho_sample *k3[3] = {a, b, c};
    for (int k = 0; k < 3; k++) {   /* (the planner's field to the drawn one: that frame's own ratio, the page's lens) */
        if (!(our[k] > 0))
            return 0;
        tn[k] *= k3[k]->tan / our[k];
    }
    double re[3][3], rd[3][3], ru[3][3], rt[3], rx[3][3];
    int on = 1;
    for (int k = 0; k < 3; k++) {
        double e[3], d[3], u[3], sx, sy;
        int o;
        ho_view_words(V[k], tn[k], k3[k], e, d, u, &sx, &sy, &o);
        for (int i = 0; i < 3; i++)
            re[k][i] = k3[k]->e[i] - e[i], rd[k][i] = k3[k]->d[i] - d[i], ru[k][i] = k3[k]->u[i] - u[i];
        rt[k] = k3[k]->tan - tn[k];
        rx[k][0] = k3[k]->sx - sx, rx[k][1] = k3[k]->sy - sy, rx[k][2] = 0;
        on = on && o && k3[k]->on_screen;
    }
    const double dd = ho_dd(rd[0], rd[1], rd[2]), du = ho_dd(ru[0], ru[1], ru[2]);
    j[HO_P] = ho_dd(re[0], re[1], re[2]);
    j[HO_D] = (dd > du ? dd : du) * (180.0 / 3.14159265358979323846);
    j[HO_T] = fabs(rt[2] - 2 * rt[1] + rt[0]);
    j[HO_X] = on ? ho_dd(rx[0], rx[1], rx[2]) : 0;
    return 1;   /* (the shift and the aspect: the plain jumps, the caller's) */
}
/* a hand-over into a plan from a live source: our first frame against the source's own camera at that frame (1: measured) */
static int ho_source_equal(const ho_sample *s, double j[HO_N])
{
    float V[3][12], src[12];
    double tn[3], our[3], st;
    uint64_t f[3];
    int so = 0;
    const int n = menu_view_design ? menu_view_design(V, tn, our, f, src, &st, &so) : 0;
    if (n < 1 || !so || f[n - 1] != s->f || !(our[n - 1] > 0))
        return 0;
    st *= s->tan / our[n - 1];   /* (the planner's field to the drawn one) */
    double e[3], d[3], u[3], sx, sy;
    int on;
    ho_view_words(src, st, s, e, d, u, &sx, &sy, &on);
    double pe = 0;
    for (int i = 0; i < 3; i++)
        pe += (s->e[i] - e[i]) * (s->e[i] - e[i]);
    const double ad = ho_angle(s->d, d), au = ho_angle(s->u, u);
    memset(j, 0, sizeof(double) * HO_N);
    j[HO_P] = sqrt(pe), j[HO_D] = ad > au ? ad : au, j[HO_T] = fabs(s->tan - st);
    j[HO_X] = on && s->on_screen ? hypot(s->sx - sx, s->sy - sy) : 0;
    return 1;
}
/* a hand-over out of a plan of ours into a camera's own (the game's, the menu's): our last frame against the destination's
 * own camera at that frame (the owner's rule: equal there, read as it is at that frame), 1 measured. The destination's
 * own next frames are its own (a jump of theirs REPORTED: X's landing, the game's camera's field held a frame there) */
__attribute__((weak)) int menu_view_last_dest(uint64_t *f, float dst[12], double *tan, double *our_tan);
static int ho_dest_equal(const ho_sample *last, double j[HO_N])
{
    float dst[12];
    double st, ot;
    uint64_t f;
    if (!menu_view_last_dest || !menu_view_last_dest(&f, dst, &st, &ot) || f != last->f)
        return 0;
    st *= last->tan / ot;   /* (the planner's field to the drawn one) */
    double e[3], d[3], u[3], sx, sy;
    int on;
    ho_view_words(dst, st, last, e, d, u, &sx, &sy, &on);
    double pe = 0;
    for (int i = 0; i < 3; i++)
        pe += (last->e[i] - e[i]) * (last->e[i] - e[i]);
    const double ad = ho_angle(last->d, d), au = ho_angle(last->u, u);
    memset(j, 0, sizeof(double) * HO_N);
    j[HO_P] = sqrt(pe), j[HO_D] = ad > au ? ad : au, j[HO_T] = fabs(last->tan - st);
    j[HO_X] = on && last->on_screen ? hypot(last->sx - sx, last->sy - sy) : 0;
    return 1;
}
__attribute__((weak)) int app_menu_veiled(void);   /* app_menu.c: the start's veil holds (nothing drawn is seen) */
static unsigned s_ho_veiled;
static void ho_frame(void)
{
    if (!s_ho.log)
        s_ho.log = getenv("APP_CAMCHECK_LOG") ? 1 : 2;   /* (2: on, no per-frame lines) */
    if (app_menu_veiled && app_menu_veiled()) {
        /* (render1-vk149) under the start's veil nothing drawn is seen (the boot's demo settles under it): not judged, the
         * first three frames seen start the watch */
        s_ho.n = 0, s_ho_veiled++;
        return;
    }
    ho_sample s;
    if (!ho_take(&s)) {
        s_ho.n = 0;   /* (the next three drawn frames start anew) */
        return;
    }
    s.t = ho_long();
    const int unjudged = s_ho.long_skip > 0;   /* (a long frame or the one after it) */
    if (unjudged)
        s_ho.long_skip--;
    if (s_ho.cut)
        s_ho.world++;
    s.world = s_ho.world;
    const uint64_t f = s.f;
    if (s_ho.log == 1)
        fprintf(stderr, "camck: f %llu kind %d anchor %d step %u cd %u eye %.4f %.4f %.4f dir %.6f %.6f %.6f local %.4f %.4f %.4f "
                "%.6f %.6f %.6f tan %.5f shift %.4f aspect %.4f screen %.1f %.1f%s%s up %.6f %.6f %.6f upl %.6f %.6f %.6f\n",
                (unsigned long long)f, s.kind, s.anchor, s.step, s.cd, s.e[0], s.e[1], s.e[2], s.d[0], s.d[1], s.d[2], s.el[0], s.el[1],
                s.el[2], s.dl[0], s.dl[1], s.dl[2], s.tan, s.shift, s.aspect, s.sx, s.sy, s.on_screen ? "" : " (off screen)",
                s.planned ? " planned" : "", s.u[0], s.u[1], s.u[2], s.ul[0], s.ul[1], s.ul[2]);
    if (!(s_ho.n > 0 && s_ho.h[2].f + 1 == f))
        s_ho.n = 0, s_ho.rn = 0;
    double j[HO_N], jd[HO_N];
    const int have = s_ho.n >= 2;
    if (have)
        ho_jumps(&s_ho.h[1], &s_ho.h[2], &s, j);
    /* (render1-vk157) a plan of ours over its last three frames: judged against its own design ("a move of ours", above) */
    const int designed = have && s.planned && s_ho.h[1].planned && s_ho.h[2].planned && s.kind == s_ho.h[2].kind &&
                         s.kind == s_ho.h[1].kind && s.world == s_ho.h[1].world && ho_design_jumps(&s_ho.h[1], &s_ho.h[2], &s, jd);
    if (designed) {
        jd[HO_S] = j[HO_S], jd[HO_A] = j[HO_A];
        s_ho.designed++;
        for (int i = 0; i < HO_N; i++)
            if (jd[i] > s_ho.des_mx[i])
                s_ho.des_mx[i] = jd[i], s_ho.des_mx_f[i] = f;
        if (s_ho.log == 1)
            fprintf(stderr, "camck design: f %llu against its plan: place %.5f dir %.5f field %.6f screen %.2f (plain %.5f %.5f %.6f %.2f)\n",
                    (unsigned long long)f, jd[HO_P], jd[HO_D], jd[HO_T], jd[HO_X], j[HO_P], j[HO_D], j[HO_T], j[HO_X]);
    }
    /* the hand-over this frame: the cut's first frame of the new world, or the camera's owner changing */
    char what[96];
    what[0] = 0;
    int mirror = 0;
    if (s_ho.cut)
        snprintf(what, sizeof what, "the cut to %s", s_ho.cut_what), s_ho.cut = 0;
    else if (s_ho.n > 0 && (s.kind != s_ho.h[2].kind || s.planned != s_ho.h[2].planned))
        snprintf(what, sizeof what, "%s to %s", ho_whose(&s_ho.h[2]), ho_whose(&s));   /* (render1-vk153: a plan of ours begun
                                                                                           * or ended on the menu's path too) */
    if (what[0]) {
        ho_judge();
        ho_watch_end();
        s_ho.events++, s_ho.f_event = f;
        snprintf(s_ho.what, sizeof s_ho.what, "%s", what);
        double je[HO_N];
        const int into = s.planned && s_ho.n > 0 && !s_ho.h[2].planned && s.world == s_ho.h[2].world && ho_source_equal(&s, je);
        const int out = !into && !s.planned && s_ho.n > 0 && s_ho.h[2].planned && s.world == s_ho.h[2].world &&
                        ho_dest_equal(&s_ho.h[2], je);
        if (into || out) {
            /* (render1-vk157) into a plan from a live source: our first frame against the source's own camera at this frame;
             * out of one: our last frame against the destination's own camera at that frame. By equality (no roughness) */
            memcpy(s_ho.J, je, sizeof je), memset(s_ho.Rb, 0, sizeof s_ho.Rb);
            s_ho.judging = 1, s_ho.ran = 0, s_ho.skip = 1, s_ho.eq = 1;
            s_ho.f0 = f, s_ho.step0 = s.step, s_ho.cd0 = s.cd, s_ho.anchor0 = s.anchor;
            snprintf(s_ho.what, sizeof s_ho.what, "%.60s, %s", what, into ? "against the source's own" : "ours against its own");
            if (have && out) {
                double R[HO_N];
                int which = 0;
                ho_rough(6, R);
                if (ho_over(j, R, &which)) {   /* (the plain jump: the destination's own, from a frame equal to ours) */
                    char b[320];
                    ho_line(b, sizeof b, j, R);
                    s_ho.reported++;
                    fprintf(stderr, "[camera] the hand-over check: REPORTED (the destination's own camera moving on from our last "
                            "frame, equal to it: place %.4f, direction %.4f deg, field %.5f): %s at frame %llu, its %s: %s\n", je[HO_P],
                            je[HO_D], je[HO_T], what, (unsigned long long)f, HO_WORD[which], b);
                }
            }
        } else if (have) {
            memcpy(s_ho.J, j, sizeof j);
            ho_rough(6, s_ho.Rb);
            s_ho.judging = 1, s_ho.ran = 0, s_ho.skip = 1;
            s_ho.f0 = f, s_ho.step0 = s.step, s_ho.cd0 = s.cd, s_ho.anchor0 = s.anchor;
        } else
            fprintf(stderr, "[camera] the hand-over check: %s at frame %llu (step %u): not measured (fewer than two drawn frames "
                    "before it)\n", what, (unsigned long long)f, s.step);
        s_ho.watch = HO_WATCH, s_ho.wopen = 1, s_ho.wn = 0, s_ho.failed = 0;
        snprintf(s_ho.wwhat, sizeof s_ho.wwhat, "%s", what);
        memset(s_ho.mx, 0, sizeof s_ho.mx), memset(s_ho.own_mx, 0, sizeof s_ho.own_mx);
    } else if (have && s_ho.skip)
        s_ho.skip = 0, mirror = 1;   /* (the frame after a hand-over: its jump's mirror) */
    else if (have && unjudged)
        mirror = 1;   /* (not judged, nor counted in the roughness) */
    else if (have) {
        if (s_ho.judging) {
            memcpy(s_ho.ra[s_ho.ran++], j, sizeof j);
            if (s_ho.ran == 3)
                ho_judge();
        }
        if (s_ho.watch > 0) {
            s_ho.wn++;
            double R[HO_N];
            ho_rough(HO_RING, R);
            int which = 0;
            for (int i = 0; i < HO_N; i++)
                if (j[i] > s_ho.mx[i])
                    s_ho.mx[i] = j[i], s_ho.mx_step[i] = s.step;
            if ((s.planned || s.kind == 1) && j[HO_D] > HO_FLIP && !s_ho.failed) {
                /* (render1-vk164) a camera of ours or the menu's own that turns over in a frame is a FAILURE whatever its design
                 * residual: a designed curve bends over frames, a flip in one (the replay start's 162 degrees, render1-vk162 ra1
                 * 6973, was REPORTED as the design's: its source, the menu's own camera, had flipped) */
                char b[320];
                ho_line(b, sizeof b, j, R);
                s_ho.failed = 1, s_ho.failures++;
                fprintf(stderr, "[camera] THE HAND-OVER CHECK FAILURE: the camera turns over in a frame (a flip, over %.0f deg) %d frames "
                        "after %s, at frame %llu (step %u, countdown %u, %s): %s\n", HO_FLIP, s_ho.wn, s_ho.wwhat, (unsigned long long)f,
                        s.step, s.cd, ho_whose(&s), b);
            } else if (designed) {
                double R0[HO_N] = {0};   /* (the shift and the aspect: their plain jumps, against their roughness as before) */
                R0[HO_S] = s_ho.rn >= 4 ? R[HO_S] : 0, R0[HO_A] = s_ho.rn >= 4 ? R[HO_A] : 0;
                if (ho_over(jd, R0, &which) && !s_ho.failed && (s_ho.rn >= 4 || (which != HO_S && which != HO_A))) {
                    char b[320];
                    ho_line(b, sizeof b, jd, R0);
                    s_ho.failed = 1, s_ho.failures++;
                    fprintf(stderr, "[camera] THE HAND-OVER CHECK FAILURE: the camera leaves its own plan %d frames after %s, at frame "
                            "%llu (step %u, countdown %u, %s), its %s: %s\n", s_ho.wn, s_ho.wwhat, (unsigned long long)f, s.step, s.cd,
                            ho_whose(&s), HO_WORD[which], b);
                } else if (s_ho.rn >= 4 && ho_over(j, R, &which)) {
                    /* (the plain second difference: the ends' own motion and the design's bend, REPORTED) */
                    for (int i = 0; i < HO_N; i++)
                        if (j[i] > s_ho.own_mx[i])
                            s_ho.own_mx[i] = j[i], s_ho.own_mx_step[i] = s.step;
                    if (!s_ho.own_said) {
                        char b[320];
                        ho_line(b, sizeof b, j, R);
                        s_ho.own_said = 1, s_ho.own_kind = 3, s_ho.reported++;
                        fprintf(stderr, "[camera] the hand-over check: REPORTED (our plan's own design and its ends' cameras' own "
                                "motion, the plan followed: against it place %.4f, direction %.4f deg, screen %.2f px): it bends %d "
                                "frames after %s, at frame %llu (step %u, countdown %u), its %s: %s\n", jd[HO_P], jd[HO_D], jd[HO_X],
                                s_ho.wn, s_ho.wwhat, (unsigned long long)f, s.step, s.cd, HO_WORD[which], b);
                    }
                }
            } else if (!s.planned && s_ho.rn >= 4 && ho_over(j, R, &which)) {
                /* (render1-vk153) a camera's own frame (the destination's after it took over): REPORTED, not a FAILURE */
                for (int i = 0; i < HO_N; i++)
                    if (j[i] > s_ho.own_mx[i])
                        s_ho.own_mx[i] = j[i], s_ho.own_mx_step[i] = s.step;
                if (!s_ho.own_said) {
                    char b[320];
                    ho_line(b, sizeof b, j, R);
                    s_ho.own_said = 1, s_ho.own_kind = s.kind, s_ho.reported++;
                    fprintf(stderr, "[camera] the hand-over check: REPORTED (%s's own, not a hand-over's): it bends %d frames after %s, "
                            "at frame %llu (step %u, countdown %u), its %s: %s\n", ho_whose(&s), s_ho.wn, s_ho.wwhat, (unsigned long long)f,
                            s.step, s.cd, HO_WORD[which], b);
                }
            } else if (s_ho.rn >= 4 && ho_over(j, R, &which) && !s_ho.failed) {
                char b[320];
                ho_line(b, sizeof b, j, R);
                s_ho.failed = 1, s_ho.failures++;
                fprintf(stderr, "[camera] THE HAND-OVER CHECK FAILURE: the camera jumps %d frames after %s, at frame %llu (step %u, "
                        "countdown %u, %s), its %s: %s\n", s_ho.wn, s_ho.wwhat, (unsigned long long)f, s.step, s.cd,
                        ho_whose(&s), HO_WORD[which], b);
            }
            if (--s_ho.watch == 0)
                ho_watch_end();
        }
    }
    if (s_ho.begin && !what[0]) {   /* (the change's way from its start: watched until its cut, a hand-over, ends it) */
        s_ho.begin = 0;
        ho_watch_end();
        snprintf(s_ho.wwhat, sizeof s_ho.wwhat, "the start of the way to %s", s_ho.begin_what);
        s_ho.watch = 1 << 30, s_ho.wopen = 1, s_ho.wn = 0, s_ho.failed = 0;
        memset(s_ho.mx, 0, sizeof s_ho.mx), memset(s_ho.own_mx, 0, sizeof s_ho.own_mx);
    }
    if (have && !what[0] && !mirror)   /* (the roughness: the camera's own frames, never a hand-over's) */
        memcpy(s_ho.r[s_ho.rn++ % HO_RING], j, sizeof j), s_ho.rn = s_ho.rn > 2 * HO_RING ? s_ho.rn - HO_RING : s_ho.rn;
    s_ho.h[0] = s_ho.h[1], s_ho.h[1] = s_ho.h[2], s_ho.h[2] = s;   /* (the newest last; n of them consecutive) */
    s_ho.n = s_ho.n < 3 ? s_ho.n + 1 : 3;
}

/* ---- THE HAND-OVER CHECK's pictures between (render1-vk145: a between that jumps is counted; the true frames alone never
 * see one) ----
 * At high refresh each true frame is followed by pictures between it and the next (app_core.cpp's redraw request: each one's
 * camera as the redraw makes it, made rigid). A continuous camera's pictures between lie on its way from the one true view to
 * the next: off the chord between them by no more than the way's own bend, c f (1 - f) for a way of second difference c (the
 * true views' own, Z - 2A + B). A picture between off it by more than HO_PLACE / HO_DIR plus twice that is a jump the true
 * frames do not show (a between blended from the wrong camera across a change of the camera's owner). Judged in the world's
 * frame, so not across a world change's cut (another world: the cut's own picture); counted as FAILURES within HO_BW_NEAR
 * true frames of a hand-over, the largest elsewhere said in the summary. ~1 us a picture. */
#define HO_BW_NEAR 4
static struct {
    int n;                       /* the pictures kept for the last true view (A), judged once the next (B) comes */
    double a_e[3], a_d[3], z_e[3], z_d[3];
    int have_a, have_z;
    unsigned world;
    uint64_t f;                  /* the frame the request came in */
    double e[7][3], d[7][3], fr[7];
    unsigned judged, near, failures;
    double worst_p, worst_d, worst_near_p, worst_near_d;
    uint64_t worst_f, worst_near_f;   /* (the frames of the largest, place: named in the summary) */
    int held, next_held;         /* (render1-vk164) the pictures kept were held by a declared cut; the coming request's */
    char who[96];                /* (render1-vk164) who answered the pictures kept (app_menu.c app_menu_between_who) */
    unsigned held_n;             /* requests held by a declared cut, not judged */
} s_bw;
__attribute__((weak)) const char *app_menu_between_who(void);   /* app_menu.c: who answered this request's pictures */
void app_camcheck_between_held(int held) { s_bw.next_held = held; }
static void ho_bw_of(const float v[12], double e[3], double d[3])
{
    for (int i = 0; i < 3; i++)
        e[i] = -((double)v[i] * v[3] + (double)v[4 + i] * v[7] + (double)v[8 + i] * v[11]), d[i] = -v[8 + i];
}
static double ho_bw_angle(const double a[3], const double b[3])
{
    const double na = sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), nb = sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
    if (!(na > 1e-9 && nb > 1e-9))
        return 0;
    double c = (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (na * nb);
    c = c > 1 ? 1 : c < -1 ? -1 : c;
    return acos(c) * 57.29577951308232;
}
/* the kept pictures judged against the chord from A to the next true view B */
static void ho_bw_judge(const double be[3], const double bd[3])
{
    if (!s_bw.have_a || !s_bw.n || s_bw.world != s_ho.world)
        return;
    double c = 0, cd = 0;   /* (the way's own bend: the true views' second difference, place and direction) */
    if (s_bw.have_z) {
        double k[3], m[3];
        for (int i = 0; i < 3; i++)
            k[i] = s_bw.z_e[i] - 2 * s_bw.a_e[i] + be[i], m[i] = s_bw.a_d[i] + (s_bw.a_d[i] - s_bw.z_d[i]);
        c = sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2]), cd = ho_bw_angle(m, bd);
    }
    const int64_t since = (int64_t)s_bw.f - (int64_t)s_ho.f_event;
    const int near = s_ho.events && since >= -1 && since <= HO_BW_NEAR;
    if (s_bw.held) {   /* (render1-vk164: held at its true view by a declared cut: its true views are two worlds or two shots) */
        s_bw.held_n++;
        return;
    }
    for (int k = 0; k < s_bw.n; k++) {
        const double f = s_bw.fr[k], bend = 2 * f * (1 - f);
        double q[3], dq[3], pl = 0;
        for (int i = 0; i < 3; i++) {
            q[i] = s_bw.a_e[i] + (be[i] - s_bw.a_e[i]) * f, dq[i] = s_bw.a_d[i] + (bd[i] - s_bw.a_d[i]) * f;
            pl += (s_bw.e[k][i] - q[i]) * (s_bw.e[k][i] - q[i]);
        }
        pl = sqrt(pl);
        const double dr = ho_bw_angle(s_bw.d[k], dq);
        const int over = !(pl <= HO_PLACE + bend * c) || !(dr <= HO_DIR + bend * cd);
        s_bw.judged++;
        if (near) {
            s_bw.near++;
            if (pl > s_bw.worst_near_p)
                s_bw.worst_near_p = pl, s_bw.worst_near_f = s_bw.f;
            s_bw.worst_near_d = dr > s_bw.worst_near_d ? dr : s_bw.worst_near_d;
        } else {
            if (pl > s_bw.worst_p)
                s_bw.worst_p = pl, s_bw.worst_f = s_bw.f;
            s_bw.worst_d = dr > s_bw.worst_d ? dr : s_bw.worst_d;
        }
        if (s_ho.log == 1)
            fprintf(stderr, "camck between: f %llu k %d/%d fraction %.3f off its way %.4f units %.3f deg (its bend %.4f, %.3f deg)%s\n",
                    (unsigned long long)s_bw.f, k + 1, s_bw.n, f, pl, dr, c, cd, near ? " near a hand-over" : "");
        /* (render1-vk164) every picture between is judged, near a hand-over or not: the one between's rule holds everywhere */
        if (over) {
            s_bw.failures++, s_ho.failures++;
            if (near)
                fprintf(stderr, "[camera] THE HAND-OVER CHECK FAILURE: a picture between jumps %lld frames after %s, at frame %llu "
                        "(picture %d of %d, at %.3f): %.3f units and %.3f deg off its way between its true pictures (its bend %.3f, "
                        "%.3f deg; answered by %s)\n", (long long)since, s_ho.what, (unsigned long long)s_bw.f, k + 1, s_bw.n, f, pl, dr,
                        c, cd, s_bw.who);
            else
                fprintf(stderr, "[camera] THE HAND-OVER CHECK FAILURE: a picture between jumps at frame %llu, away from a hand-over "
                        "(picture %d of %d, at %.3f): %.3f units and %.3f deg off its way between its true pictures (its bend %.3f, "
                        "%.3f deg; answered by %s)\n", (unsigned long long)s_bw.f, k + 1, s_bw.n, f, pl, dr, c, cd, s_bw.who);
        }
    }
}
void app_camcheck_between(uint32_t k, uint32_t n, float fraction, const float view[12], const float between[12])
{
    double ve[3], vd[3];
    ho_bw_of(view, ve, vd);
    const uint64_t f = app_frame_number();
    if (k <= 1) {   /* (a new request: its true view is the next true view of the last one's pictures) */
        const int same = s_bw.have_a && fabs(ve[0] - s_bw.a_e[0]) + fabs(ve[1] - s_bw.a_e[1]) + fabs(ve[2] - s_bw.a_e[2]) +
                                            fabs(vd[0] - s_bw.a_d[0]) + fabs(vd[1] - s_bw.a_d[1]) + fabs(vd[2] - s_bw.a_d[2]) < 1e-9;
        if (!same) {
            ho_bw_judge(ve, vd);
            s_bw.have_z = s_bw.have_a && s_bw.world == s_ho.world && f == s_bw.f + 1;
            memcpy(s_bw.z_e, s_bw.a_e, sizeof s_bw.z_e), memcpy(s_bw.z_d, s_bw.a_d, sizeof s_bw.z_d);
            memcpy(s_bw.a_e, ve, sizeof ve), memcpy(s_bw.a_d, vd, sizeof vd);
            s_bw.have_a = 1;
        }
        s_bw.held = s_bw.next_held;   /* (the pictures kept from here: this request's) */
        snprintf(s_bw.who, sizeof s_bw.who, "%s", app_menu_between_who ? app_menu_between_who() : "the core's blend of the game's camera");
        s_bw.n = 0, s_bw.world = s_ho.world, s_bw.f = f;
    }
    if (n == 0 || !between || k == 0 || k > 7 || s_bw.n >= 7)
        return;
    ho_bw_of(between, s_bw.e[s_bw.n], s_bw.d[s_bw.n]);
    s_bw.fr[s_bw.n++] = fraction;
}

/* the post point's source (gfx_set_scene_load): this frame's numbers, or none */
static const void *source(uint32_t *size)
{
    double t = 0;
    demo_test();
    ho_frame();
    {   /* APP_SCENE_LOAD_COUNT_LOG=1 (a test): the shown race's step and countdown word each frame of its countdown */
        static int on = -1;
        if (on < 0)
            on = getenv("APP_SCENE_LOAD_COUNT_LOG") != NULL;
        if (on && (int16_t)sim_g16(SIM_PHASE) == 0x28)
            fprintf(stderr, "slcount: frame %llu step %u countdown %u phase frames %u\n", (unsigned long long)app_frame_number(),
                    sim_img_control(124), sim_g16(SIM_MAIN_REL + SIM_START_COUNTDOWN), sim_g32(SIM_BSS(0x26B4C)));
    }
    const int running = !s_hold.on && sq_clock(&t);
    flame_at(t, running);
    mc_advance();
    /* THE CHANGE OWNS ITS COMMAND (render1-vk165): a change on with no clock of its own this frame (its sequence's clock not
     * readable) sends its newest numbers again, the anchor's frame and places this frame's: never a frame of its without them */
    const int held = !s_hold.on && !running && s_sq.on && s_change && s_out_of == s_change;
    static app_scene_load s_end_word;   /* (a change ended and nothing else to send: the word alone, flags 0) */
    if (!s_hold.on && !running && !held && s_mc.phase == MC_NONE && s_ended) {
        memset(&s_end_word, 0, sizeof s_end_word);
        s_end_word.anchor = -1, s_end_word.ended = s_ended, s_ended = 0;
        motion_line(0, 0, NULL);
        glow_note(NULL);
        *size = (uint32_t)sizeof s_end_word;
        return &s_end_word;
    }
    if (!s_hold.on && !running && !held && s_mc.phase != MC_NONE) {
        /* (render1-vk135) the machine's own change alone: the world's numbers off, its machine's on */
        s_dhud = 1;
        memset(&s_out, 0, sizeof s_out);
        s_out.motion = 0, s_out.hud = 1;
        if (!fill_real(&s_out) || !mc_numbers_put(&s_out)) {
            motion_line(0, 0, NULL);
            glow_note(NULL);
            return NULL;
        }
        s_out.flags = APP_SCENE_LOAD_MACHINE;
        s_out.change = 0, s_out.ended = s_ended, s_ended = 0, s_out_of = 0;
        motion_line(0, 0, NULL);
        glow_note(NULL);
        *size = (uint32_t)sizeof s_out;
        return &s_out;
    }
    if (!s_hold.on && !running && !held) {
        s_dhud = 1;
        s_want = followed();   /* (kept warm: the sequence's first frame has the anchor's drawn frame) */
        motion_line(0, 0, NULL);
        glow_note(NULL);
        return NULL;
    }
    if (running) {
        race_plan(t);
        cam_note();
        sequence_numbers(t, &s_out);
        s_dhud = s_sq.drive ? s_out.hud : 1;
        s_last_clock = s_out.clock, s_last_clock_f = app_frame_number();
        s_out_of = s_change;
    } else if (held) {
        if (s_change_held++ < 8)
            fprintf(stderr, "app: scene load: change %u at frame %llu has no clock of its own: its newest numbers again (clock %.3f)\n",
                    s_change, (unsigned long long)app_frame_number(), s_out.clock);
    } else
        s_out = s_hold.n;
    s_out.change = s_hold.on ? 0 : s_change, s_out.ended = s_ended, s_ended = 0;
    if (!(s_out.allow >= s_out.clock))
        s_out.allow = s_out.clock;   /* (v6: OUT and the void: this frame's own clock) */
    if (!fill_real(&s_out)) {
        motion_line(running, t, NULL);
        glow_note(NULL);
        return NULL;
    }
    motion_line(running, t, &s_out);
    s_frames++;
    if (s_log > 0 && (s_frames - 1) % (uint64_t)s_log == 0) {
        const float *F = s_out.frame;
        const float bx = F[3], by = F[7], bz = F[11];
        /* the view's two sources against each other, when CarDisp's was taken: mtxB at the anchor's draw and fn_1_5948's */
        float d = -1;
        if (s_drawn.frame == app_frame_number()) {
            d = 0;
            for (uint32_t i = 0; i < 12; i++)
                d = fmaxf(d, fabsf(sim_gf(MTX_B + 4u * i) - s_drawn.view[i]));
        }
        fprintf(stderr, "app: scene load: frame %llu anchor %d (%s) body in view at %.2f %.2f %.2f axes x %.3f %.3f %.3f y %.3f %.3f "
                "%.3f z %.3f %.3f %.3f, motion %.3f, hud %.3f, world origin %.1f %.1f %.1f, machines %08x, mtxB now and at its draw differ by %g%s\n",
                (unsigned long long)app_frame_number(), s_out.anchor, s_drawn.frame == app_frame_number() ? "as drawn" : "from the view",
                bx, by, bz, F[0], F[4], F[8], F[1], F[5], F[9], F[2], F[6], F[10], s_out.motion, s_out.hud, s_out.world[3], s_out.world[7], s_out.world[11], s_out.machines, d, d < 0 ? " (not drawn)" : "");
    }
    mc_numbers_put(&s_out);   /* (render1-vk135: a machine changing while the world loads: both) */
    s_out.anchor_to = s_change && s_sq.on && !s_sq.cut && s_to != SL_NONE ? anchor_to() : s_out.anchor;
    *size = gfx_aurora_scene_load_extent(NULL, NULL) < 0 ? SL_V3_BYTES : (uint32_t)sizeof s_out;   /* (v3's bytes to an older Aurora) */
    glow_note(&s_out);
    return &s_out;
}

void app_sceneload_start(void)
{
    const char *h = getenv("APP_SCENE_LOAD_HOLD");
    if (h && *h)
        hold_parse(h);
    const char *l = getenv("APP_SCENE_LOAD_LOG");
    s_log = l ? atoi(l) : 0;
    if (s_log < 0)
        s_log = 0;
    s_want = -1;
    {
        const char *e = getenv("APP_SCENE_LOAD_MOTION_LOG");
        s_ml.on = e && atoi(e) != 0;
    }
    {
        const char *e = getenv("APP_SCENE_LOAD_EXTENT_TEST");
        s_extent_test = e && *e ? (float)atof(e) : -1;
        if (s_extent_test >= 0)
            fprintf(stderr, "app: scene load: APP_SCENE_LOAD_EXTENT_TEST: %.1f units stand in for Aurora's measure\n", s_extent_test);
    }
    const char *d = getenv("APP_SCENE_LOAD_DEMO_AT");
    s_demo_at = d && *d ? strtoull(d, NULL, 0) : 0;
    sim_scene_body = scene_body;
    sim_burner_share = burner_share;
    {   /* APP_SCENE_LOAD_GLOW=0 (a test): the world's glows left as before (built as any surface) */
        const char *e = getenv("APP_SCENE_LOAD_GLOW");
        sim_glow_share = e && *e == '0' ? NULL : glow_share;
    }
    gfx_set_view_watch(view_watch);
    gfx_set_scene_load(source);
}

void app_sceneload_say(void)
{
    ho_judge();
    ho_watch_end();
    if (s_ho.events)
        fprintf(stderr, "[camera] THE HAND-OVER CHECK: %u hand-overs, %u FAILURES (a jump: over place %.2f, direction %.2f deg, "
                "field %.4f, shift %.4f, aspect %.4f, screen %.1f px, plus %.0f times the camera's own roughness there; %d frames "
                "watched after each and over each change's way, a camera's own bends there reported in %u of them; %u long frames not judged; %u "
                "frames under the start's veil, unseen)\n",
                s_ho.events, s_ho.failures, HO_PLACE, HO_DIR, HO_TAN, HO_SHIFT, HO_ASPECT, HO_SCREEN, HO_ROUGH, HO_WATCH, s_ho.reported,
                s_ho.longs, s_ho_veiled);
    if (s_ho.designed)
        fprintf(stderr, "[camera] the hand-over check: %u frames of our plans judged against their own design (render1-vk157); the "
                "largest: place %.4f (frame %llu), direction %.4f deg (frame %llu), field %.5f (frame %llu), screen %.2f px (frame %llu)\n",
                s_ho.designed, s_ho.des_mx[HO_P], (unsigned long long)s_ho.des_mx_f[HO_P], s_ho.des_mx[HO_D],
                (unsigned long long)s_ho.des_mx_f[HO_D], s_ho.des_mx[HO_T], (unsigned long long)s_ho.des_mx_f[HO_T], s_ho.des_mx[HO_X],
                (unsigned long long)s_ho.des_mx_f[HO_X]);
    if (s_bw.judged)
        fprintf(stderr, "[camera] the hand-over check's pictures between: %u judged, %u within %d true frames of a hand-over, %u "
                "FAILURES (counted above, every picture judged: render1-vk164); the largest off its way near a hand-over %.4f units "
                "(frame %llu), %.3f deg; elsewhere %.4f units (frame %llu), %.3f deg; %u requests held by a declared cut, not judged\n",
                s_bw.judged, s_bw.near, HO_BW_NEAR, s_bw.failures, s_bw.worst_near_p, (unsigned long long)s_bw.worst_near_f,
                s_bw.worst_near_d, s_bw.worst_p, (unsigned long long)s_bw.worst_f, s_bw.worst_d, s_bw.held_n);
    uint64_t asked = 0, sent = 0, read = 0, bytes = 0;
    gfx_scene_load_sent_counts(&asked, &sent);
    gfx_scene_load_read_counts(&read, &bytes);
    if (s_mc.begun)
        fprintf(stderr, "app: machine change: %llu begun (%llu taking over a build), %llu swaps, %llu frames with its numbers, %llu "
                "gone with no swap\n", (unsigned long long)s_mc.begun, (unsigned long long)s_mc.taken, (unsigned long long)s_mc.swaps,
                (unsigned long long)s_mc.frames, (unsigned long long)s_mc.unswapped);
    if (!asked && !read)
        return;
    fprintf(stderr, "app: scene load: %llu frames with numbers (%llu with the anchor as drawn, %llu from the view), %llu sent, "
            "%llu read by the device (%llu bytes, %s)\n", (unsigned long long)asked, (unsigned long long)s_taken,
            (unsigned long long)s_from_view, (unsigned long long)sent, (unsigned long long)read, (unsigned long long)bytes,
            read && bytes == read * sizeof(app_scene_load) ? "each the contract's v6 640" : read && bytes == read * SL_V3_BYTES ?
            "each the contract's v3 576" : read ? "NOT each 576 or 640" : "none");
}
