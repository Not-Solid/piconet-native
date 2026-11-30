/* sim_rules_mute.c: the image's mute sites (port/image/routines/mute.py, inserted by sites.py `entries`, source "mute";
 * rule-sites-mute.tsv): what a step simulated before (a rollback's replay, a step run ahead) must not do again. In a
 * race of ours (the mode word not 0), with the control block's +488 (this step was simulated before: sim_frame.c's
 * manager) or +296 (tests: always) set, the function returns at once; else it runs as the game's.
 *
 *   rumble        fn_1_F7338, the rumble request: no rumble from a step simulated before
 *   sound_queue   fn_80067898 (main.dol), the sound command queue every sound start goes through: -1 at once, as when
 *                 its 64-entry queue is full, which callers handle; every command in a race is counted at the control
 *                 block's +36, the dropped ones at +32 (the core's playback line: "sound commands N, dropped as a
 *                 re-simulated step's M"). (mute.py's command log, +516 into 0x81B00000, is a test of the recomp's
 *                 only: not here.)
 *   sound_update  fn_1_A0978, the machine sound update (a frame's last step): neither sends nor remembers
 *   lean_sound    fn_1_A3654, the lean sound (the machine sound update fn_1_739C's): neither sends nor remembers
 * The last two start and stop loops on edges, against what they told the sound chip last (memory the undo log does not
 * hold): a muted run neither sends nor remembers, so the first unmuted run finds the edges (mute.py).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim_image.h"
#include "sim_lanes.h"

#define MUTE_ALWAYS 296u   /* tests: drop them all the time */
#define MUTE_AGAIN 488u    /* this step was simulated before */
#define SOUND_DROPPED 32u  /* sound commands dropped (mute.py snd) */
#define SOUND_ALL 36u      /* sound commands in a race */

static int muted(void)
{
    return sim_img_race_on() && (sim_img_control(MUTE_ALWAYS) | sim_img_control(MUTE_AGAIN)) != 0;
}

/* rumble (fn_1_F7338's first instruction): 1, return at once */
int sim_rule_rumble_muted(void) { return muted(); }

/* sound_queue (fn_80067898's first instruction): every command counted; 1, return -1 at once */
extern int sim_rule_flat_sound_reached(void);   /* sim_rules_picture.c: a flat part's call ahead */
int sim_rule_sound_queue_muted(void)
{
    if (sim_rule_flat_sound_reached())   /* (before any count: a call ahead writes nothing) */
        return 1;
    sim_rule_lane_serial(SIM_LANE_SOUND);   /* (the counts below, and the queue, are every job's) */
    if (!sim_img_race_on())
        return 0;
    sim_img_control_set(SOUND_ALL, sim_img_control(SOUND_ALL) + 1u);
    if (!muted())
        return 0;
    sim_img_control_set(SOUND_DROPPED, sim_img_control(SOUND_DROPPED) + 1u);
    return 1;
}

/* sound_update (fn_1_A0978's first instruction) and lean_sound (fn_1_A3654's): 1, return at once */
int sim_rule_sound_update_muted(void) { return muted(); }
int sim_rule_lean_sound_muted(void) { return muted(); }
