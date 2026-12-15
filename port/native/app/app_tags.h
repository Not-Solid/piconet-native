/* app_tags.h: THE NAME TAGS over the other racers' machines (tags-1, 2026-12-05; the owner: "tags above players like before but
 * better looking now that we're on native"). ONE tag system for every place a race is shown: a race of a lobby, a replay, a
 * spectated race, Piconet TV (its --tv-tags), each view of a split screen, first person; drawn by OUR drawing (the menu's
 * type and shapes, menu/menu_tags.c), never the game's own text.
 *
 * Who gets a tag, where and how strongly (THE RULES: the old image routine's, port/image/routines/nametags.py and tagsfade.py,
 * kept as they were; they never ran natively before this file: the image's `tags` site is presentation, native "-",
 * sim/image-sites.tsv):
 *   - only another racer: never the machine the view follows (its own, or the one a replay or a spectator follows);
 *   - a player's seat (the seat slot's player seats) with a player name (the data window's names: a CPU seat's is empty) that
 *     the AI does not drive (its last step's row is not "the AI drives"), that has not finished and is not out by the game's own
 *     verdict, and that a game mode does not draw invisible (an invisible seat keeps only a mode's tag);
 *   - within TAGS_FAR of the followed machine (the machines' drawn places), full to TAGS_NEAR, its strength falling as the
 *     squares do between, and its size TAGS_SIZE_LEAST + (1 - TAGS_SIZE_LEAST) x that;
 *   - TAGS_SHOWN at most, the nearest; one shown keeps its place TAGS_HOLD frames and a challenger takes it only when TAGS_MARGIN
 *     nearer; one that would stand on another already placed (TAGS_OVERLAP_W x TAGS_OVERLAP_H) is left out this frame;
 *   - in and out by a fade (TAGS_FADE_IN, _OUT, _LEAVE frames, eased): never a pop;
 *   - on in a race of a session (a lobby's race, a watched race, Piconet TV) and a replay; never in the menu's own race (no
 *     seat there has a player name) nor a plain game.
 * A GAME MODE's `tag` (the window's tag byte a seat and its texts, mode_hud.h WINDOW_TAGS; their settings WINDOW_TAG_LOOKS):
 * over any seat but the followed one, a CPU's too, with its own range (full to three quarters of it) and its size by the view
 * depth (its largest to 40 m from the camera, then 40 / depth, held between its least and largest); it comes first in the
 * TAGS_SHOWN; drawn above the name (a player's) or alone (a CPU's) in TAGS_MODE_COLOUR, the colour the mode's tags had.
 * `hud clean` and Piconet TV's clean picture take the names and tag bytes out before the drawing (port/core clean_picture.cpp):
 * with nothing to name, nothing is drawn.
 *
 * Where (the one rule of the game's HUD, app_hud.h): drawn when the HUD's answer draws our course map (a race, a replay, the
 * drive, a scene load's fade, the lobby's column over a watched race) or for Piconet TV's watched race.
 * WHEN IN THE FRAME (tags-2; the owner 12-05: "We know how the game currently handles tags, should be similar with a better ui"):
 * as the old routine, which drew its tags before the HUD: right after the post point (gfx.h gfx_set_hud_piece, menu.c
 * menu_hud_piece), so after the world, its motion blur and the scene load's look (a tag is never blurred), FIRST in the HUD's
 * pass: the game's HUD (the lap time, the place icons' 2D) and every part of ours (the course map, the frame rate, the chat, a
 * mode's HUD) come over it. Inside the scene load's hold, so the HUD's share fades a tag with the HUD (no opacity of its own).
 * WALLS (the old routine depth-tested its text against the scene, "so a wall in front hides the tag"): an ordinary tag's every
 * pixel, backing and words, is tested against the scene's depth at its anchor's depth (`zdepth`: the anchor's view depth through
 * the view's own projection and viewport, as the scene's depth buffer holds a point there), LEQUAL as the game's models, never
 * written; with MSAA each sample is tested, so a wall's edge cuts a tag as smoothly as it cuts the scene. A game mode's tag is
 * tested at the depth a point TAGS_NEAREST_DEPTH before the camera has (the old routine's: "the nearest a tag can be, so the
 * scene's depth never hides it"), so a tag holding a mode's word is never hidden by a wall.
 * In a picture between the anchor's depth there moves with the tag (its flat slot's depth row): the test is that picture's.
 *
 * The place: computed per view at the view's end (gfx's view watch, after fn_1_627C: the drawn bodies, the view matrix
 * fn_1_5948 left in the locked cache's mtxB, the GX projection and viewport the view was drawn with), so a tag stands where
 * that view's picture has its machine. In the pictures between (high refresh) each tag's draws carry a FLAT SLOT's mark
 * (AURORA_TAG_FLAT, host scope: gfx_fzr_geom.c imm_motion), the slots from the top (the game's own flat parts' from the bottom,
 * app_flat.c), and the request
 * for that copy (app_core.cpp Redraw) tells each slot's shift on the screen: the anchor moved as its machine's place is in that
 * picture (the camera's correction, the machine's own move added, not turned with it: the place icons' rule), through the
 * view's projection: the picture's own place, its own projection. Nothing about the pacing changes; a view's tag moves only
 * in a race with pictures between (one view).
 *
 * Presentation only: every word read is drawing's or the race's own as drawn; nothing a step reads is written.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_TAGS_H
#define APP_TAGS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifdef APP_PROGRAM_ABI
#define APP_TAGS_ABI APP_PROGRAM_ABI
#else
#define APP_TAGS_ABI
#endif

/* ---- THE RULES (nametags.py's numbers; game units: 1 = 1 m) ---- */
#define TAGS_NEAR 15.0f              /* a name full to this from the followed machine */
#define TAGS_FAR 40.0f               /* a name gone at this */
#define TAGS_HEIGHT 2.5f             /* the anchor over the machine, along its own up */
#define TAGS_SIZE_LEAST 0.6f         /* a name's size at its faintest (1 at full strength) */
#define TAGS_SHOWN 3                 /* tags at most a view */
#define TAGS_HOLD 30                 /* frames a tag shown keeps its place */
#define TAGS_MARGIN 0.2f             /* a challenger must be this share of the distance nearer */
#define TAGS_OVERLAP_W 70.0f         /* a placed tag's box another may not stand in (640 x 480 units) */
#define TAGS_OVERLAP_H 16.0f
#define TAGS_OVERLAP_GROW 1.25f      /* the box for a tag left out last frame */
#define TAGS_FADE_IN 12              /* frames to come in (about 200 ms), eased */
#define TAGS_FADE_OUT 9              /* frames to go when not chosen, left out or off the screen */
#define TAGS_FADE_LEAVE 6            /* frames to go when its racer left the race (finished, out, the AI drives) */
#define TAGS_JUMP 60                 /* steps: a move of the race further than this (a seek, a new race) starts every tag afresh */
#define TAGS_SCREEN_X0 (-100.0f)     /* the anchor counts as on the screen within these (640 x 480 units) */
#define TAGS_SCREEN_X1 740.0f
#define TAGS_SCREEN_Y0 0.0f
#define TAGS_SCREEN_Y1 520.0f
#define TAGS_NEAREST_DEPTH 1.0f      /* the anchor at least this far before the camera */
#define TAGS_MODE_REFERENCE 40.0f    /* a mode tag's largest size to this depth (mode_hud.h TAG_REFERENCE_DEPTH) */
#define TAGS_MODE_COLOUR 0xFFD800u   /* a mode tag's text (nametags.py TAG_COLOUR) */

/* ---- THE LOOK (the owner's call: every number of it here; 1080ths of the picture's height; menu/menu_tags.c draws it) ---- */
#define TAGS_LOOK_TEXT 30.0f         /* the name's size at size 1 (MENU_UI) */
#define TAGS_LOOK_MODE_TEXT 0.78f    /* the mode's word against the name's size */
#define TAGS_LOOK_PAD_X 0.48f        /* the backing's room left and right of the words, in the text's size */
#define TAGS_LOOK_PAD_Y 0.36f        /* above and below the words */
#define TAGS_LOOK_LINE_GAP 0.18f     /* between the mode's word and the name */
#define TAGS_LOOK_RADIUS 0.32f       /* the backing's corners, in its height (soft, not a pill) */
#define TAGS_LOOK_BACKING 0x121412u  /* the backing: the menu's dark ground */
#define TAGS_LOOK_BACKING_A 0.62f    /* its strength at a tag's full strength */
#define TAGS_LOOK_NAME 0xF4F6F4u     /* the name's colour */
#define TAGS_LOOK_POINTER 0.30f      /* the small point under the backing toward the machine, in the text's size (0: none) */
#define TAGS_LOOK_LIFT 0.10f         /* the point's tip above the anchor, in the text's size */

/* ---- A GAME MODE'S BEAMS (party-3, 2026-12-15: the fork's party.fzmode, its energy drain: "wer rempelt erzeugt einen
 * sichtbaren duennen energiestrahl zwischen sich und dem gerempelten ... mit animation und sound") ----
 * A thin beam of light between two machines, the one that draws energy and the one it draws from, in every view that shows
 * them, from the same place in the frame as the tags and by the same view's matrix, projection and viewport.
 * WHO: the mode's sign, words no player sees (app_mirror.h, the OBJECTS part's, never shown): a seat whose `of` is 68 to 83
 * (the other signs' 84 + bits, 16 less) draws from the seat n - 1. Read from the mode's block for EVERY seat (the story
 * record of a seat, mode_hud.h STORY: the window holds the viewed racer's alone), so the block's like the rest: every game
 * in the race and the replay show the same beams at the same step.
 * WHERE: from BEAM_HEIGHT over the one's drawn place to that over the other's, cut at BEAM_NEAREST before the camera and at
 * the view's own edges (a split screen's views keep their beams), in BEAM_PIECES pieces, each tested against the scene at its
 * own middle's depth (a wall, a hill or a machine in front hides that piece; never written).
 * HOW: a soft wide line under a thin bright one, as thick as BEAM_THICK metres are at the piece's depth (held between
 * BEAM_LEAST and BEAM_MOST), and BEAM_PULSES points of light that run from the machine drawn from to the drawer, once every
 * BEAM_PERIOD steps of the race (the race's own step: a replay and a paused race show it as it was); in over BEAM_FADE_IN
 * frames, out over BEAM_FADE_OUT.
 * The pictures between (high refresh) show a beam where the true picture had it: a beam has no flat slot. */
#define BEAM_HEIGHT 0.6f             /* the beam's ends over the machines' drawn places, along their own up (metres) */
#define BEAM_NEAREST 1.0f            /* cut this far before the camera */
#define BEAM_PIECES 8                /* pieces a beam, each with its own depth */
#define BEAM_THICK 0.09f             /* the bright line's thickness in the world (metres) */
#define BEAM_LEAST 1.6f              /* and at least, at most (1080ths of the picture's height) */
#define BEAM_MOST 7.0f
#define BEAM_GLOW 3.4f               /* the soft line's width, in the bright one's */
#define BEAM_GLOW_A 0.30f            /* its strength */
#define BEAM_PULSES 3                /* points of light on a beam at a time */
#define BEAM_PULSE 2.6f              /* a point's radius, in the bright line's width */
#define BEAM_PERIOD 36               /* steps for a point to run the whole beam */
#define BEAM_FADE_IN 8               /* frames */
#define BEAM_FADE_OUT 12
#define BEAM_COLOUR 0x30FF60u        /* the soft line and the points: the drawer's green (party.fzmode's seat.colour) */
#define BEAM_CORE 0xE8FFF0u          /* the bright line */
#define APP_BEAMS_MOST 30            /* beams a frame at most (a seat draws from one machine; every view's count) */
typedef struct {
    int32_t view;                    /* the view (split screen: 0 to 3) */
    int32_t to, from;                /* the drawer's seat, and the seat it draws from */
    float alpha;                     /* 0..1: its fade */
    float phase;                     /* 0..1: where the first point of light is on its run, from the race's step */
    int32_t n;                       /* its pieces */
    struct {
        float x0, y0, x1, y1;        /* EFB pixels (menu_gx's 2D space), from the machine drawn from toward the drawer */
        float t0, t1;                /* the ends' places on the whole beam: 0 at the machine drawn from, 1 at the drawer */
        float width;                 /* the bright line's, 1080ths of the picture's height */
        float zdepth;                /* the depth it is tested at (as app_tag's) */
    } piece[BEAM_PIECES];
} app_beam;

/* ---- the program's side ---- */
#define APP_TAGS_MOST 30             /* tags a frame at most (every seat) */
#define APP_TAGS_VIEWS 4
typedef struct {
    int32_t seat;                    /* the racer (its machine) */
    int32_t view;                    /* the view (split screen: 0 to 3) */
    char name[32];                   /* the player's name ("" none: a mode tag alone) */
    char mode[16];                   /* the mode's tag text ("" none) */
    float x, y;                      /* the anchor on the picture, EFB pixels (menu_gx's 2D space) */
    float size;                      /* 1 a name at its largest (TAGS_LOOK_TEXT); a mode tag's by its own rule */
    float alpha;                     /* 0..1: its fade and its distance's (the HUD's share fades it with the HUD) */
    float distance;                  /* metres from the followed machine */
    float depth;                     /* metres before the camera */
    float zdepth;                    /* the depth its every pixel is tested at, as the scene's depth buffer holds a point (0..1,
                                      * 1 the near plane): a name's its anchor's; a mode's tag's TAGS_NEAREST_DEPTH's (through) */
    int32_t through;                 /* a mode's tag: at the nearest a tag can be, so no wall hides it */
    uint32_t slot;                   /* its flat slot + 1 for the pictures between (0: none: drawn as the true picture) */
    int32_t test;                    /* APP_TEST_TAGS's word (entry_cpu.h): 3 probe (bx, by, bz the point 3 m under the machine,
                                      * bn the nearest depth: TAGS_NEAREST_DEPTH's), 4 cover */
    float bx, by, bz, bn;
} app_tag;
#define APP_TAGS_PROBE_UNDER 3.0f    /* (APP_TEST_TAGS=probe) metres under the machine, along its own up: under the road it floats on */
#define APP_TAGS_PROBE_PX 12.0f      /* (APP_TEST_TAGS=probe) a probe square's side, EFB pixels */

/* gfx's view watch (app_sceneload.c's, which calls this after its own): `when` 0 the view set (its matrix, projection and
 * viewport taken), 1 the view's draws done (its tags made) */
APP_TAGS_ABI void app_tags_view(uint32_t viewport, int when);
/* the HUD piece's ask (menu.c menu_hud_piece, at the post point): this frame's tags to draw, `most` at most; 0 none. Each one's
 * flat slot is given here FROM THE TOP (the slots' last, 64, then 63 ...): the game's own flat parts take theirs from the bottom
 * later in the frame (app_flat.c, which leaves the tags' to them: app_tags_slots_held) */
APP_TAGS_ABI int app_tags_frame(app_tag *out, int most);
APP_TAGS_ABI uint32_t app_tags_slots_held(void);   /* the slots the tags hold this frame, at the top (app_flat.c) */
/* the HUD piece's ask after the tags (menu_tags.c): this frame's beams to draw, `most` at most; 0 none */
APP_TAGS_ABI int app_beams_frame(app_beam *out, int most);
/* the racer the first view follows and a beam, at the last frame drawn: 1 it draws, 2 it is drawn from (3 both), 0 neither
 * (menu.h menu_mode_drain: the sound) */
APP_TAGS_ABI int app_beams_own(void);
/* app_core.cpp's request for a copy's pictures between (`request`: gfx.h's gfx_redraw, app_core.cpp's app_redraw: the same
 * layout): the tags' slots' corrections (4x4, row-major, column vectors, in the menu's 2D space: a shift in EFB pixels and, for
 * an ordinary tag, its depth row's move to the anchor's depth there) at each picture, into told[picture][slot] at the top slots,
 * the slots from `first` (the game's own flat parts' count) up to them told as none (identity). Returns the slots in use (64 when
 * a tag of that copy has a slot), or `first` */
APP_TAGS_ABI uint32_t app_tags_between(uint32_t first, const void *request, float (*told)[64][16]);
/* the driver's state "tags" (app_driver.c), JSON members after an open brace: the frame's tags and the last request's places */
typedef struct adp_out adp_out;
APP_TAGS_ABI void app_tags_said(adp_out *o);
APP_TAGS_ABI void app_tags_say(void);   /* the run's end line */

#ifdef __cplusplus
}
#endif
#endif
