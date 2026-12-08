/* sim_rules_spectate.c: a racer who has finished or is out watches the race (port/image/routines/frame_spectate.py
 * and frame_specwatch.py), each of the image's routines in C at its own place of the frame routine, reading and
 * writing the same words. The docstrings there are the account; in short:
 *
 *   spectate    after a frame's steps (frame_entry.py `done`, before finwatch; app_step.c): counts the frames the local
 *               seat has been out and at 180 picks the leader; a local racer who has finished watches from
 *               memmap.FINISH_SPECTATE steps after its finish (never once the results are on): the best-placed racer
 *               still racing, else the leader. Sets the out count (+248, held at 180), the spectating word (+56) and
 *               the racer asked for (+252).
 *   specstep    inside every step, after rt_cam and before the task manager's walk (frame_replay.py `manager`;
 *               sim_frame.c): writes the choices into the game's own cameras (the TV cameras' racer and style, a
 *               manual shot's type and variant, the chase camera's racer and view), and sets a camera up anew with the
 *               game's own fn_1_5370 in the step of a choice.
 *   specwatch   where the walk of a step `specstep` marked reaches the cameras' list, 20 (smooth.py's hook in
 *               fn_1_407C; sim_frame.c `walk`): a racer who went out in this step's race tasks is left for the next
 *               in race order that still races.
 *   spechud     after a frame's steps, last (frame_entry.py `done`): port 0 no longer marked retired and the HUD
 *               parts' mask (+60 keeps the race's own while nobody spectates).
 *
 * Not here: `speccontrols` (the image's own reading of the pad). The core's spectator controls take the pad for every
 * kind of race natively (spectator_frame.cpp, Role::KnockedOut: a playback's, a relay race's and a practice's alike) and
 * write the choices (+252, SPEC_MODE, SPEC_HEIGHT, SPEC_ASKED, SPEC_PENDING), so there is one set of controls; the
 * recomp's practice used the image's routine. The tests' log (memmap.SPEC_LOG) is not kept either.
 *
 * One thing the image does not do (`racing_again`): in a race the player drives (not a replay played as the race,
 * control +0xA38), a local racer who races again (a practice rewound to before its finish or its going out) has the
 * chase camera set up behind it again in the first step that finds it so, and the spectating words cleared. The
 * image's out count stayed at 180 for the rest of the race: its cameras stayed on another racer while the player drove.
 *
 * A second thing the image does not do (`replay_chase`): in a replay played as the race behind the game's own chase
 * camera (the image's cameras off), a change of the racer watched (the stand-in seat, the slot's +4: the core's
 * spectator controls, playback.cpp's move off a racer who is out) sets the chase camera up anew behind that racer with
 * the game's own fn_1_5370, as `specstep` does in a live watcher's chase mode, in the view it had. The image only wrote
 * the racer into the record (the seat routine, sim_seat.c), and the camera swung over from the racer before by its own
 * smoothing: its turn, its place and its lean to a side (+0x7C, +0x80: a machine that slides) were the other
 * machine's. A replay that stands (paused, at its end) puts its memory back every frame and runs one step, so there
 * the camera never came round: it stood beside the new racer for good (the owner, 2026-11-17: "irrecoverably ...
 * slightly to the side of the machine"). The rule is every step's: memory put back to before the change is set up
 * again by the step that runs on it, and the front edge's memory in its own next step.
 *
 * Picture only, as the image: the cameras' records and tasks, the control block, port 0's HUD bits. Never a machine's
 * block, a progress record, the slot's seat, the input rows or a generator.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

#define CTL(off) (SIM_IMG_CONTROL + (uint32_t)(off))
#define CTL_SPECTATING CTL(56)            /* +56: the spectator HUD */
#define CTL_PART_MASK CTL(60)             /* +60: the race's own HUD part mask, kept while nobody spectates */
#define CTL_HUD_OFF CTL(68)               /* +68: the spectator turned the HUD off */
#define CTL_SESSION CTL(116)
#define CTL_STEP CTL(124)
#define CTL_OUT_FRAMES CTL(248)           /* +248: frames the local seat has been out; 180: spectating */
#define CTL_RACER CTL(252)                /* +252: the racer asked for */
#define CTL_FINISHED CTL(268)             /* +268 (byte): the local racer finished, for the HUD */
#define CTL_AS_RACE CTL(0xA38)            /* 1: a replay played as the race (session.cpp TakeTheGo) */
#define CUT 180u
#define FIN_AFTER (734 - 480)             /* memmap.FINISH_SPECTATE less the countdown's 480 (FINISH_END is the finish + 480) */
#define SPEC_COURSE 1u
#define SPEC_MANUAL 2u
#define RULE_RESULTS 0x1000u
#define GAME_MODE SIM_BSS(0x960)          /* a halfword: 2 the game */
#define CAMERAS SIM_BSS(0xF68)            /* the camera block: +0x48 its mode (9 the TV cameras) */
#define CHASE SIM_BSS(0xF6C)              /* the chase camera's record: +0x2 its racer, +0xA4 its view */
#define LIVE SIM_BSS(0xF70)               /* the TV cameras' record: +0x0 style, +0x2/+0x4 type and variant in use,
                                             +0x8 the racer wanted, +0x12/+0x14 type and variant wanted */
#define TV_MODE 9u
#define PART_MASK (SIM_BSS(0) - 0x10000u + 0xB04u)
#define RETIRED_4 SIM_BSS(0x26B18)
#define RETIRED_1 SIM_BSS(0x26B19)
#define RETIRED_2 SIM_BSS(0x26B1A)
#define HUD_WORD SIM_BSS(0x8FDA8)         /* `spechud`'s fourth byte: bit 0x04 off */

static uint32_t machines(void) { return sim_g32(SIM_MACHINE_ARRAY); }
static uint32_t machine_at(uint32_t i) { return machines() + i * SIM_IMG_MACHINE_SIZE; }
static int out(uint32_t m) { return sim_img_out(m, 1); }   /* outtest.py's clause, as everywhere in the image */

/* `sp_lead`: the racer in first place if it races, else racer 0 */
static uint32_t leader(void)
{
    const uint32_t n = sim_img_machine_n();
    if (machines() == 0)
        return 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t m = machine_at(i), progress = sim_g32(m + SIM_IMG_MACHINE_PROGRESS);
        if (progress != 0 && sim_g8(progress + SIM_IMG_PROGRESS_RANK) == 0 && !out(m))
            return i;
    }
    return 0;
}

void sim_rule_spectate(void)
{
    if (!sim_img_race_on() || sim_g32(CTL_SESSION) == 0 || (int16_t)sim_g16(SIM_PHASE) != 0x29)
        return;
    const uint32_t frames = sim_g32(CTL_OUT_FRAMES);
    if (frames >= CUT || machines() == 0)
        return;
    const uint32_t m = machine_at(sim_img_slot(4));
    if (sim_g32(SIM_IMG_FINISH_KIND) == 1 && !(sim_g32(SIM_RULE) & RULE_RESULTS) &&
        (int32_t)(sim_g32(CTL_STEP) - sim_g32(SIM_IMG_FINISH_END)) >= FIN_AFTER) {
        /* spf_on: a finished racer, its finish camera's first round of shots over */
        sim_s32(CTL_OUT_FRAMES, CUT);
        sim_s32(CTL_SPECTATING, 1);
        sim_s8(CTL_FINISHED, 0);
        const uint32_t n = sim_img_machine_n();
        uint32_t best = 255u, racer = ~0u;
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t mi = machine_at(i), progress = sim_g32(mi + SIM_IMG_MACHINE_PROGRESS);
            if (progress == 0 || (sim_g32(mi) & SIM_IMG_MACHINE_FLAG_FINISHED) || out(mi))
                continue;
            const uint32_t rank = sim_g8(progress + SIM_IMG_PROGRESS_RANK);
            if (rank < best)
                best = rank, racer = i;
        }
        sim_s32(CTL_RACER, racer != ~0u ? racer : leader());
        return;
    }
    const uint32_t count = out(m) ? frames + 1u : 0u;
    sim_s32(CTL_OUT_FRAMES, count);
    if (count < CUT)
        return;
    sim_s32(CTL_SPECTATING, 1);
    sim_s32(CTL_RACER, leader());
}

/* `ss_cameras`: the game's own set-up of the cameras (fn_1_5370(kind, racer): 1 the TV cameras, 0 the chase camera),
 * then bit 1 on the two cameras' tasks it made anew in list 20, so they run in the very step that made them */
static void cameras(int32_t kind, int32_t racer)
{
    typedef void (*fn_cameras)(int32_t, int32_t);
    ((fn_cameras)sim_fn_host(SIM_TEXT(0x5370)))(kind, racer);
    const uint32_t head = sim_g32(sim_g32(SIM_TASKS) + 0x68u);
    if (head == 0)
        return;
    for (uint32_t node = sim_g32(head + 8u); node != 0; node = sim_g32(node + 8u)) {
        const uint32_t fn = sim_g32(node);
        if (fn == SIM_TEXT(0x90E0) || fn == SIM_TEXT(0xEE44))
            sim_s32(node + 0x14u, sim_g32(node + 0x14u) | 1u);
    }
}

/* `ss_watched`: the racer the cameras take. The racer asked for while it races; else the racer the cameras are on
 * (the halfword at `shown`) if that one races; else the next in race order after the one asked for that races
 * (*moved 1); with nobody left racing, the racer asked for. */
static uint32_t watched(uint32_t shown, int *moved)
{
    const uint32_t n = sim_img_machine_n(), asked = sim_g32(CTL_RACER);
    *moved = 0;
    if (asked >= n || !out(machine_at(asked)))
        return asked;
    const uint32_t on = (uint32_t)(int32_t)(int16_t)sim_g16(shown);
    if (on < n && !out(machine_at(on)))
        return on;
    const uint32_t progress = sim_g32(machine_at(asked) + SIM_IMG_MACHINE_PROGRESS);
    if (progress == 0)
        return asked;
    uint32_t rank = sim_g8(progress + SIM_IMG_PROGRESS_RANK);
    for (uint32_t tries = n; tries != 0; tries--) {
        if (++rank >= n)
            rank = 0;
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t m = machine_at(i), p = sim_g32(m + SIM_IMG_MACHINE_PROGRESS);
            if (p == 0 || sim_g8(p + SIM_IMG_PROGRESS_RANK) != rank)
                continue;
            if (!out(m)) {
                *moved = 1;
                return i;
            }
            break;   /* (the racer of this place is out: the next place) */
        }
    }
    return asked;
}

/* The local racer races again in a race the player drives: the chase camera behind it as racing has it, the
 * spectating words cleared (this file's header). 1: done, the step writes no spectator's choice. */
static int racing_again(uint32_t mode)
{
    /* (render1-vk159) nor a live watcher (a spectator's session: the results' word the core writes each frame,
     * spectator_frame.cpp ResultsCamera): its stand-in seat is another player's racer, which races; this put the chase
     * camera back on it and cleared the spectating words in every step while it raced, so a watched race's view (the
     * strip's picture, the card's preview, SPECTATE's whole view) stayed on racer 0 whatever the spectator followed:
     * run w4, at SPECTATE's cut "spectating 0 ... the chase record's seat 0, racer 8" */
    if (sim_g32(CTL_AS_RACE) != 0 || sim_g32(SIM_IMG_RESULTS_KEEP) != 0 || machines() == 0)
        return 0;
    const uint32_t seat = sim_img_slot(4);
    if (seat >= sim_img_machine_n())
        return 0;
    const uint32_t m = machine_at(seat);
    if ((sim_g32(m) & SIM_IMG_MACHINE_FLAG_FINISHED) || out(m))
        return 0;
    const uint32_t chase = sim_g32(CHASE);
    if (mode == TV_MODE || chase == 0 || (int16_t)sim_g16(chase + 2u) != (int32_t)seat)
        cameras(0, (int32_t)seat);
    sim_s32(CTL_OUT_FRAMES, 0);
    sim_s32(CTL_SPECTATING, 0);
    const uint32_t kept = sim_g32(CTL_PART_MASK);
    if (kept != 0)
        sim_s32(PART_MASK, kept);
    return 1;
}

/* A replay played as the race, the game's own chase camera (configuration 0): the record's racer is not the racer
 * watched, so the camera is set up anew behind that one (this file's header). The view kept: the record's own when it
 * is a chase view of a racer racing (state 0, views 0 to 3), else the one the record kept last (+0xA6: the game's own
 * memory of the view under its finish camera and its special shots). */
static void replay_chase(void)
{
    if (sim_g32(CTL_AS_RACE) == 0 || (int16_t)sim_g16(SIM_PHASE) != 0x29 || machines() == 0)
        return;
    const uint32_t block = sim_g32(CAMERAS), seat = sim_img_slot(4);
    uint32_t chase = sim_g32(CHASE);
    if (block == 0 || sim_g8(block + 0x48u) != 0 || chase == 0 || seat >= sim_img_machine_n() ||
        (int16_t)sim_g16(chase + 2u) == (int32_t)seat)
        return;
    const uint16_t own = sim_g16(chase + 0xA4u), kept = sim_g16(chase + 0xA6u);
    const uint16_t view = sim_g16(chase + 0xA8u) == 0 && own <= 3u ? own : kept;
    cameras(0, (int32_t)seat);
    chase = sim_g32(CHASE);
    if (chase == 0)
        return;
    sim_s16(chase + 2u, (uint16_t)seat);
    if (view <= 3u)
        sim_s16(chase + 0xA4u, view), sim_s16(chase + 0xA6u, view);
}

void sim_rule_specstep(void)
{
    if (sim_g32(CTL_OUT_FRAMES) < CUT || (int16_t)sim_g16(SIM_PHASE) != 0x29) {
        replay_chase();
        return;
    }
    const uint32_t block = sim_g32(CAMERAS);
    if (block == 0)
        return;
    const uint32_t camera_mode = sim_g8(block + 0x48u);
    if (racing_again(camera_mode))
        return;
    sim_s32(SIM_IMG_SPEC_STEP, 1);
    const uint32_t step = sim_g32(CTL_STEP) + 1u;
    if (sim_g32(SIM_IMG_SPEC_PENDING) != 0) {
        sim_s32(SIM_IMG_SPEC_PENDING, 0);
        sim_s32(SIM_IMG_SPEC_CHANGE, step);
    }
    const int changed = sim_g32(SIM_IMG_SPEC_CHANGE) == step;
    const uint32_t mode = sim_g32(SIM_IMG_SPEC_MODE);
    int moved;
    if (mode != SIM_IMG_SPEC_CHASE) {
        /* ss_tv: the TV cameras */
        if (camera_mode != TV_MODE)
            cameras(1, (int32_t)sim_g32(CTL_RACER));
        const uint32_t live = sim_g32(LIVE);
        if (live == 0)
            return;
        sim_s16(live + 8u, (uint16_t)watched(live + 8u, &moved));
        sim_s8(live, mode < SPEC_COURSE ? 5 : mode == SPEC_COURSE ? 1 : 4);
        if (mode < SPEC_MANUAL)
            return;
        const int32_t type = (int32_t)(mode - SPEC_MANUAL), in_use = (int16_t)sim_g16(live + 2u);
        uint32_t variant = sim_g32(SIM_IMG_SPEC_HEIGHT);
        if (changed) {
            sim_s16(live + 0x12u, (uint16_t)type);
            if (in_use == type) {
                sim_s16(live + 0x14u, (uint16_t)variant);
                return;
            }
        } else if (in_use == (int16_t)sim_g16(live + 0x12u)) {
            if (in_use == type)
                sim_s16(live + 0x14u, (uint16_t)variant);
            return;
        } else
            variant = (uint32_t)(int32_t)(int16_t)sim_g16(live + 4u);   /* ss_pending: the game's own pick wanted */
        if (variant > 1u)   /* ss_low: 1 at most, which every type has */
            variant = 1;
        sim_s16(live + 4u, (uint16_t)variant);
        sim_s16(live + 0x14u, (uint16_t)variant);
        return;
    }
    /* ss_chase: the chase camera behind the racer */
    if (changed || camera_mode == TV_MODE)
        cameras(0, (int32_t)sim_g32(CTL_RACER));
    uint32_t chase = sim_g32(CHASE);
    if (chase == 0)
        return;
    uint32_t racer = watched(chase + 2u, &moved);
    if (moved) {
        cameras(0, (int32_t)racer);
        chase = sim_g32(CHASE);
        if (chase == 0)
            return;
        racer = watched(chase + 2u, &moved);
    }
    sim_s16(chase + 2u, (uint16_t)racer);
    sim_s16(chase + 0xA4u, (uint16_t)((sim_g32(SIM_IMG_SPEC_HEIGHT) + 1u) & 3u));   /* height 3: view 0, first person */
}

/* the walk reached the cameras' list in a step `specstep` marked (sim_frame.c takes the mark) */
void sim_rule_specwatch(void)
{
    if (sim_g32(CTL_OUT_FRAMES) < CUT || (int16_t)sim_g16(SIM_PHASE) != 0x29 || (int16_t)sim_g16(GAME_MODE) != 2)
        return;
    const uint32_t block = sim_g32(CAMERAS);
    if (block == 0)
        return;
    int moved;
    if (sim_g8(block + 0x48u) == TV_MODE) {
        const uint32_t live = sim_g32(LIVE);
        if (live != 0)
            sim_s16(live + 8u, (uint16_t)watched(live + 8u, &moved));
        return;
    }
    if (sim_g32(SIM_IMG_SPEC_MODE) != SIM_IMG_SPEC_CHASE)
        return;
    uint32_t chase = sim_g32(CHASE);
    if (chase == 0)
        return;
    uint32_t racer = watched(chase + 2u, &moved);
    if (!moved)
        return;
    cameras(0, (int32_t)racer);
    chase = sim_g32(CHASE);
    if (chase == 0)
        return;
    racer = watched(chase + 2u, &moved);
    sim_s16(chase + 2u, (uint16_t)racer);
    /* (the image writes the height + 1 unmasked here, 4 for first person; `specstep`'s masked view is meant) */
    sim_s16(chase + 0xA4u, (uint16_t)((sim_g32(SIM_IMG_SPEC_HEIGHT) + 1u) & 3u));
}

void sim_rule_spechud(void)
{
    if (!sim_img_race_on())
        return;
    if (sim_g32(CTL_SPECTATING) == 0) {
        const uint32_t mask = sim_g32(PART_MASK);
        if (mask != 0)
            sim_s32(CTL_PART_MASK, mask);
        return;
    }
    sim_s8(RETIRED_4, (uint8_t)(sim_g8(RETIRED_4) & 0xFEu));
    sim_s8(RETIRED_1, (uint8_t)(sim_g8(RETIRED_1) & 0xFEu));
    sim_s8(RETIRED_2, (uint8_t)(sim_g8(RETIRED_2) & 0xFEu));
    sim_s8(HUD_WORD, (uint8_t)(sim_g8(HUD_WORD) & 0xFBu));
    uint32_t mask = 0;
    if (sim_g32(CTL_HUD_OFF) == 0 && !(sim_g32(SIM_RULE) & RULE_RESULTS) &&
        sim_g32(SIM_IMG_SPEC_MODE) != SIM_IMG_SPEC_CHASE)
        mask = sim_g32(CTL_PART_MASK);
    sim_s32(PART_MASK, mask);
}
