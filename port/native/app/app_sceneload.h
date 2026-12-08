/* app_sceneload.h: the scene load, the host's side (app_sceneload.c; ~/projects/scene-load/README.md, HOST.md)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SCENELOAD_H
#define APP_SCENELOAD_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifdef APP_PROGRAM_ABI
#define APP_SCENELOAD_ABI APP_PROGRAM_ABI
#else
#define APP_SCENELOAD_ABI
#endif

/* GX_AURORA_SCENE_LOAD's bytes, v6 (the contract: README section 3; Aurora reads them with memcpy, the host's order; it
 * reads v1's 520 bytes, v2's 572, v3's 576, v4's 580, v5's 624 or v6's 640) */
#define APP_SCENE_LOAD_ON 1u          /* flags: the world's load on */
#define APP_SCENE_LOAD_MACHINE 2u     /* flags (v5): the machine's own load on (THE ONE MACHINE CHANGE below) */
typedef struct app_scene_load {
    uint32_t flags;
    int32_t anchor;       /* the anchor machine: racer order 0-29 (the draw marks' AURORA_TAG_BODY number less 1), -1 none:
                           * its own draws (BODY, BURNER, EFFECT marked with it) are the one real thing (Aurora, render1-vk121) */
    float frame[12];      /* the anchor's drawn body frame in this frame's view: 3x4 row-major, body -> view (V * W_body) */
    float box[6];         /* [1]: the void's floor under the body, body-local; the rest unread (v1's box kept nothing real since
                           * render1-vk121) */
    float clock;          /* seconds: the clock at the anchor */
    float sweep;          /* seconds the front takes to `reach` (negative: the reverse sweep) */
    float reach;          /* the horizon's distance, world units */
    float power;          /* the front's ease (1 linear) */
    float violet, blue, colour;   /* the steps' lengths, seconds */
    float dim;            /* 0..1 the whole world dimmed toward the void */
    float voidLevel;      /* 0..1 the void's own light */
    float burners;        /* (v1: the anchor's own burners' share; v2: not read, sent 1: the anchor's own effects stay real
                           * by their marks, sim_rules_picture.c "The effects' machine") */
    uint32_t machines;    /* a bit per machine with a place */
    float at[30][3];      /* machine i's place in this frame's view */
    float look[9];        /* optional tones, all 0: Aurora's defaults */
    /* v2 */
    float world[12];      /* this frame's view -> world, 3x4 row-major (the inverse of the view the frame's draws used) */
    float motion;         /* 0..1 how fast the anchor moves: its speed / 1000 km/h, held to 1 (0 standing) */
    /* v3 */
    float hud;            /* 0..1 what is drawn after the post point (and the HUD-marked draws before it) over the kept
                           * picture: 0 from the cut until the build is whole, then up over 1 s with the menu's ease-out;
                           * 1 before the cut (the menu's pages fade by themselves) and on the menu's own sequences */
    /* v4 (sent only to an Aurora with aurora_present_scene_load_extent; else the first 576 bytes, v3) */
    float extent;         /* world units: the farthest drawn thing's distance from the anchor as latched from Aurora's measure
                           * (times 1.02, at most `reach`): the sky comes up with it; 0 unknown (Aurora then as v3) */
    /* v5 (render1-vk135): the machine's own load (APP_SCENE_LOAD_MACHINE) */
    uint32_t machine_mark;  /* whose rows: 1 + a racer (its BODY, BURNER, EFFECT draws), or a VIEW mark (3 << 8 | sub-kind:
                             * the host's own drawing so marked, exactly: the Garage stand's machine MENU_MARK(4)) */
    float machine_clock;    /* seconds at its centre: <= 0 gone, rising builds it out from its centre (the world's law) */
    float machine_sweep, machine_reach, machine_power;   /* its front's time to its reach (view units), its ease */
    float machine_steps[3]; /* violet, blue, colour, seconds */
    float machine_at[3];    /* its centre in this frame's view */
    /* v6 (render1-vk165): THE CHANGE OWNS ITS COMMAND. A world change (app_world_change, or a menu sequence of this file's) has a
     * number for its whole life, from its BEGIN to its WHOLE (or its drop); Aurora draws every picture it presents in that life
     * under that change's command and counts the pictures of the change drawn without one (THE LOAD's COVER CHECK,
     * lib/gx/sload.cpp) */
    uint32_t change;        /* the change running: its number, 0 none (the machine's own load alone) */
    uint32_t ended;         /* a change that ended since the last command sent (0 none): Aurora's word that it is over */
    float allow;            /* seconds at the anchor: the most built the world may be in this frame's pictures (IN: the next
                             * true frame's clock; OUT and the void: this frame's own) */
    int32_t anchor_to;      /* the anchor of the world the change goes to (before its cut: read from the race behind when it may be
                             * read, -1 not known; from the cut: `anchor`): Aurora's for a frame of that world shown under this
                             * command (THE COVER: a frame drawn behind and shown at the cut) */
} app_scene_load;

/* at the program's start (app_core.cpp, beside app_objects_start): the post point's source (gfx_set_scene_load) and the
 * draw rule's hook (sim_rules_picture.c sim_scene_body) */
APP_SCENELOAD_ABI void app_sceneload_start(void);
/* the run's end line */
APP_SCENELOAD_ABI void app_sceneload_say(void);
/* THE HAND-OVER CHECK's pictures between (app_core.cpp's redraw request, each picture between the true view `view` and the
 * next: its rigid view `between`, picture k of n at `fraction`; n 0: a request with none) */
APP_SCENELOAD_ABI void app_camcheck_between(uint32_t k, uint32_t n, float fraction, const float view[12], const float between[12]);
/* (render1-vk164) the request's pictures between are held at its true view by a declared cut (the core's own of the game's
 * camera: runahead.cpp Judge; the host's: a world change's cut): not judged against the way between its true views */
APP_SCENELOAD_ABI void app_camcheck_between_held(int held);
/* (render1-vk164, THE ONE BETWEEN: app_menu.c app_menu_view_between) the view and projection last drawn (the shown race's
 * first viewport: GXSetProjectionv's form) and whose camera it was (menu.h menu_view_kind); 0 none drawn yet. `field`: (hfr-flip)
 * the camera record's field (degrees) that projection was made from (menu.h menu_record_field), 0 not known */
APP_SCENELOAD_ABI int app_view_drawn(uint64_t *frame, float view[12], float proj[7], int *kind, float *field);
/* a world change's cut has come and its first frame is not drawn yet (the next true view is the new world's) */
APP_SCENELOAD_ABI int app_sceneload_cut_pending(void);

/* ---- the sequence (the movie's timing: app_sceneload.c "The sequence") ----
 * Times are seconds from the sequence's start (START): the clock the menu keeps for it (menu.c "A scene load's camera":
 * the menu's own before the cut, the shown race's steps after it). */
enum { APP_SL_OUT_DIM, APP_SL_OUT_SWEEP, APP_SL_OUT_REVEAL };
/* a scene load can be drawn: never in Classic (its own process), never in a run without a renderer that draws it (headless):
 * there nothing is shown, so nothing is played. No setting and no switch picks a cut instead (render1-vk127) */
APP_SCENELOAD_ABI int app_sceneload_wanted(void);
/* the sequence begins (START) / is let go / the cut came at time t (a race's: OUT's end at the earliest; the menu's own: the
 * void's middle) */
APP_SCENELOAD_ABI void app_sceneload_begin(void);
APP_SCENELOAD_ABI void app_sceneload_drop(void);
APP_SCENELOAD_ABI void app_sceneload_cut_at(double t);
APP_SCENELOAD_ABI int app_sceneload_on(void);            /* begun and not over */
APP_SCENELOAD_ABI const char *app_sceneload_phase(void);   /* its phase in words (out, void, in, hud: the long frames' line), NULL none */
APP_SCENELOAD_ABI double app_sceneload_pages(void);     /* the menu's pages: 1 shown, to 0 over OUT (menu.c draw_menu) */
APP_SCENELOAD_ABI int app_sceneload_cut(void);           /* the cut has come */
APP_SCENELOAD_ABI double app_sceneload_cut_due(void);    /* the cut's planned time */
/* a race start's camera: the way's length in seconds (OUT's less a frame: the last frame of ours), and the one camera
 * planner's late read (menu_camplan.h: past `late` of the way, settled onto over `settle` s) */
APP_SCENELOAD_ABI double app_sceneload_camera_span(void);
APP_SCENELOAD_ABI int app_sceneload_camera_numbers(double *late, double *settle);
APP_SCENELOAD_ABI double app_sceneload_hud_share(double t);   /* the HUD's fade: 0 until the build is whole, 1 a second later */
APP_SCENELOAD_ABI int app_sceneload_over(double t);           /* the build is whole: the sequence ends */
APP_SCENELOAD_ABI void app_sceneload_end(void);          /* (menu.c: the build is whole) */
/* ---- THE ONE WORLD CHANGE (render1-vk127; fzgx-docs agent_docs/online-flow/world-changes.md) ----
 * app_world_change(to, anchor, by, ready) is the ONLY way the world on screen changes: every caller (a race's start, a
 * lobby's race, a watched race, a replay in and out, QUIT and a race's end, the lobby's race's end, a course switch, the
 * lobby's course, RETRY) asks it, each frame while its change is wanted. Its first call begins the scene load: the way out
 * on the world shown (the old world pulled back in onto the anchor, the pages and the HUD out with it), the camera on its
 * way to the new world's. `ready`: the new world is prepared behind and may be shown; the void holds (black, the anchor
 * real) until it is, and until the caller's own moment (a lobby's race: the relay's GO, which the caller waits for before
 * it asks the races' cut). It returns 1 when the cut may come now (the way out over and `ready`): the caller makes the
 * races' cut, and in it calls app_world_change_cut(): from that frame the new world is shown and runs (never held), and
 * builds in from under the anchor, whole by `by`. -1: no scene load can be drawn (Classic, a run with no renderer): the
 * caller cuts at once. app_world_change_drop(): the change let go before its cut.
 *   to:     what is going to be shown (its camera and its clock follow from it)
 *   anchor: the machine everything collapses onto and builds from (racer order); -1 the shown camera's own (the menu's
 *           followed seat, a race's chase camera's racer: the player's, a watched racer's)
 *   by:     the moment the new world must be whole */
typedef enum {
    APP_WORLD_RACE,    /* a race prepared behind the shown one (Practice START, the page after's RETRY / NEXT, a lobby's race,
                        * a watched race); the menu's camera swings to the race's own */
    APP_WORLD_REPLAY,  /* a replay readied behind (PLAY on the Replays page): it stands at its GO */
    APP_WORLD_MENU,    /* the menu's race on another course (a course switch, the lobby's course); a drive's load when driving */
    APP_WORLD_BACK,    /* the menu's race again from a race (QUIT, a race's end, a lobby's race's end, B in a replay) */
    APP_WORLD_SAME,    /* the same race at its first moment (RETRY within the rewind's reach: the jump is the cut) */
    APP_WORLD_AGAIN,   /* the same race anew behind it (RETRY past the reach) */
} app_world;
typedef enum {
    APP_WHOLE_BY_THREE,  /* whole as the countdown's "3" appears (a race's start; online: the cut at the relay's GO, the build
                          * fitted into the lead; a cut later than the GO leaves less: the build is never shortened, it
                          * finishes over the lead-in and the HUD comes after it) */
    APP_WHOLE_BY_READY,  /* as soon as it is built (a course switch, the way back, a replay, a race joined mid-flight) */
    APP_WHOLE_BY_QUICK,  /* the design's quicker load (RETRY within the reach, about 1 s; the menu drive's, about 2 s) */
} app_whole_by;
APP_SCENELOAD_ABI int app_world_change(app_world to, int anchor, app_whole_by by, int ready);
APP_SCENELOAD_ABI void app_world_change_cut(void);
APP_SCENELOAD_ABI void app_world_change_drop(void);
/* the way back from a race of the menu's to the menu's race, as this world change (app_direct.c "The way back as a world
 * change"): who asks it. 1 it has the race (nothing else hands it back), 0 none could be had (the game's own hand-back).
 * APP_WB_LEAVE: the player leaves a race of the lobby that goes on there (LEAVE RACE, B held over a watch, START off the
 * player's own race done): asked, as every end of a shown race, by app_step.c's one block (render1-vk166, flow-map.md) */
enum { APP_WB_QUIT, APP_WB_REPLAY, APP_WB_OVER, APP_WB_LEAVE };
APP_SCENELOAD_ABI int app_direct_way_back_ask(int why);
/* the change running is `to`'s and its cut has not come: 1 and its time (menu.c: each world's camera before the cut) */
APP_SCENELOAD_ABI int app_world_change_clock(app_world to, double *t);
/* THE HUD's WORD (app_hud.c's one answer reads it; render1-vk144): -1 no scene load; else this frame's share of the game's HUD, 0 .. 1
 * (sent to Aurora as the numbers' `hud`: held at 0 from a cut until the build is whole, fading in over `hud` from there; a way out's
 * HUD going with the old world over `pages`; the drive's own) */
APP_SCENELOAD_ABI double app_sceneload_hud_word(void);
/* the cut may come now (written by the shown thread each frame, read by a race behind: app_races.c's gate) */
APP_SCENELOAD_ABI int app_world_change_cut_may(void);
/* driving through a load (app_sceneload.c, menu.c "Driving through a load"): the camera's numbers (the swing in degrees, whole
 * turns, the settle into the game's own from the build's start, seconds); a drive's load now (its time and its whole, seconds; 1 before its cut, 2 after),
 * its build's start (-1 none) (its HUD's word: app_sceneload_hud_word) */
APP_SCENELOAD_ABI int app_sceneload_drive_numbers(double *swing, double *turn, double *settle);
APP_SCENELOAD_ABI int app_sceneload_drive_times(double *t, double *whole);
APP_SCENELOAD_ABI double app_sceneload_drive_build(void);
/* Now playing held through a load (menu.c np_frame): 1 from its start until its new world is whole */
APP_SCENELOAD_ABI int app_sceneload_np_held(void);
/* menu.c: the menu's page after a way back may come in (and take its input): 1 also with none running */
APP_SCENELOAD_ABI int app_sceneload_back_page(void);
/* ---- THE ONE MACHINE CHANGE (render1-vk135; fzgx-docs agent_docs/render1/machine-change.md) ----
 * The owner (2026-11-23, 11-29): every machine appearing, leaving or changing on screen "deconstructs / reconstructs": the old
 * machine un-builds (colour, see-through blue, violet, gone: pulled in to its centre) into what is behind it, the swap is made
 * unseen, and the new one builds out of it (violet, blue, colour), quickly. The same look as the world's load (Aurora's pass in
 * its machine mode), on the machine's own clock; presentation only. app_machine_change(mark, waiting) is the ONLY way: asked
 * each frame while the caller holds a new machine waiting (`waiting` 1); its first ask begins the old one's way out (or takes
 * over a build running, from the picture shown). It returns 1 when the old machine is gone: the caller makes its swap now and
 * calls app_machine_change_swapped(), and the new one builds in; 0 not yet; -1 nothing can be drawn (Classic, a headless run):
 * the caller swaps at once. A machine's change at a world change's cut (the anchor's machine differs between the worlds: a
 * watched racer's for your own, a race's machine for the menu's) is the world change's own (app_world_change: the old one out
 * before the cut, the new one in from it). Its numbers: APP_SCENE_LOAD_NUMBERS machine_out, machine_in, machine_steps,
 * machine_power, machine_reach, machine_hold (app_sceneload.c, beside the world's). */
#define APP_MACHINE_SEAT(seat) (1u + (uint32_t)(seat))   /* a racer's machine (its draws marked 1 + the racer) */
#define APP_MACHINE_STAND ((3u << 8) | 4u)               /* the Garage stand's machine (menu.h MENU_MARK(4)) */
APP_SCENELOAD_ABI int app_machine_change(uint32_t mark, int waiting);
APP_SCENELOAD_ABI void app_machine_change_swapped(void);
/* a VIEW mark's machine's centre in the view it is drawn under and its units (view units a world unit: its matrix's scale),
 * told each frame it is drawn (the Garage's stand, garage_draw) */
APP_SCENELOAD_ABI void app_machine_change_place(uint32_t mark, const float at[3], float unit);
APP_SCENELOAD_ABI int app_machine_change_on(void);   /* one runs (its way out, gone, or its build) */

/* the menu's clock for a race start's scene load at this true frame (menu.c): 1 and t while one runs */
APP_SCENELOAD_ABI int menu_change_clock(double *t);

#ifdef __cplusplus
}
#endif
#endif
