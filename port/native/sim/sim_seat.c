/* sim_seat.c: the image's seat routines in C (port/image/routines standin*.py, outtest.py, raceend.py), instruction
 * for instruction (but for the stand-in seat's D-pad switch, left out: sim_img_seat_routine below says why): the
 * per-machine routine that wraps the rule hook ([CM+0x30] = fn_1_331EC), the rubber band's
 * references around the post-contact hook ([CM+0x150] = fn_1_32A40), the race-over test (R+0xCC), the game's out
 * verdict and "the race is over". Every word is read where the routine reads it: the slot 'FZSI' and the control
 * block in the arena's data window, the race block, the mode block, main.rel's .bss.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "sim_arena.h"
#include "sim_lanes.h"

#define FLAGS2 SIM_IMG_MACHINE_FLAGS2
#define MSIZE SIM_IMG_MACHINE_SIZE
#define PROG SIM_IMG_MACHINE_PROGRESS
#define SLOT SIM_IMG_SLOT
#define CONTROL SIM_IMG_CONTROL
#define PLAYER_RECORDS SIM_BSS(0x53F8)  /* a seat's player record pointer, hidden during the hook (uniform) */
#define SETTINGS_TABLE SIM_BSS(0x25C48) /* the per-seat machine setting the rule hook reads, halfwords */
#define PAD_RECORD SIM_BSS(0xA88)       /* port 0's 6-byte control record */
#define CAMERA_RECORD SIM_BSS(0xF6C)    /* viewport 0's camera record: +0x2 the machine it follows */
#define FN_HANDOVER SIM_TEXT(0x8D894)   /* a human's machine handed to a fresh CPU driver */
#define FN_RULE_HOOK SIM_TEXT(0x331EC)
#define FN_POST_CONTACT SIM_TEXT(0x32A40)
#define RACE_MAGIC 0x465A5243u          /* 'FZRC' */
#define PLAYERS (SLOT + 40u)

/* ---- outtest.py: the game's verdict (fn_1_32600 as fn_1_32A40 calls it) ---- */
int sim_img_out(uint32_t m, int restore)
{
    const uint32_t f = sim_g32(m);
    if (f & SIM_IMG_MACHINE_FLAG_FINISHED)
        return 0;
    if (f & SIM_IMG_MACHINE_FLAG_TIME_OVER)
        return 1;
    if (restore) {
        if (sim_g32(SIM_RULE) & 0x8000u)
            return 0;
        if (f & SIM_IMG_MACHINE_FLAG_RESTORE)
            return 0;
    }
    if (f & (SIM_IMG_MACHINE_FLAG_RETIRED | SIM_IMG_MACHINE_FLAG_OUT))
        return 1;
    if (sim_g32(m + FLAGS2) & SIM_IMG_MACHINE_FLAGS2_FALLEN)
        return 1;
    if (!(f & SIM_IMG_MACHINE_FLAG_BROKEN_DOWN))
        return 0;
    if (f & SIM_IMG_MACHINE_FLAG_CPU)
        return 1;
    if (sim_g8(SIM_RACE_TYPE) == 5)
        return 1;
    /* the speed against 1.0 as the float's bits (cmpw), a negative NaN not below */
    const int32_t s = (int32_t)sim_g32(m + SIM_IMG_MACHINE_SPEED);
    if (s >= 0x3F800000)
        return 0;
    if (s >= 0)
        return 1;
    return ((uint32_t)s & 0x7FFFFFFFu) > 0x7F800000u ? 0 : 1;
}

/* ---- raceend.py ---- */
int sim_img_raceend(uint32_t behind)
{
    if (sim_g32(SIM_IMG_MODES) == 3)                     /* the mode had no room: a mode error, over */
        return 1;
    const uint32_t modes = sim_img_modes();
    if (modes && sim_g32(modes + SIM_IMG_MODE_END) != 0)
        return 1;
    uint32_t limit = sim_img_race(SIM_IMG_RACE_FINISH_LIMIT);
    const uint32_t flow = sim_img_race(SIM_IMG_RACE_FLOW);
    const uint32_t n = sim_img_machine_n();
    const uint32_t first_m = sim_g32(SIM_MACHINE_ARRAY);
    if (n == 0)
        return 0;
    int all = 1;
    uint32_t first = 0xFFFFFFFFu;                         /* the first finish's frames (r5) */
    uint32_t m = first_m;
    if (!flow) {
        for (uint32_t i = 0; i < n; i++, m += MSIZE) {
            const uint32_t f = sim_g32(m);
            if (f & SIM_IMG_MACHINE_FLAG_FINISHED) {
                const uint32_t p = sim_g32(m + PROG);
                if (p && sim_g32(p + 0x1D8) < first)
                    first = sim_g32(p + 0x1D8);
            } else if (!(f & SIM_IMG_MACHINE_FLAG_BROKEN_DOWN))
                all = 0;
        }
        if (limit == 0)
            return all;
    } else {
        uint32_t players = sim_g32(PLAYERS);
        if (players == 0)
            players = 0xFFFFFFFFu;
        if (modes && sim_g32(modes + SIM_IMG_MODE_WAITS) != 0)
            players = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < n; i++, m += MSIZE) {
            const uint32_t f = sim_g32(m);
            if (f & SIM_IMG_MACHINE_FLAG_FINISHED) {
                const uint32_t p = sim_g32(m + PROG);
                if (p && sim_g32(p + 0x1D8) < first)
                    first = sim_g32(p + 0x1D8);
            } else if ((sim_srw(players, i) & 1u) && !sim_img_out(m, 1))
                all = 0;
        }
        if (limit == 0)
            limit = 0x7FFFFFFFu;
    }
    const uint32_t clock = sim_g32(SIM_CLOCK) + behind;
    if (first == 0xFFFFFFFFu)
        return all;
    const uint32_t end = first + limit;
    if (!all && clock < end + SIM_IMG_CLOCK_PAST_FINISH)
        return 0;
    uint32_t players = sim_g32(PLAYERS);
    if (players == 0)
        players = 0xFFFFFFFFu;
    uint32_t last = 0xFFFFFFFFu;
    m = first_m;
    for (uint32_t i = 0; i < n; i++, m += MSIZE) {
        if (!(sim_g32(m) & SIM_IMG_MACHINE_FLAG_FINISHED) || !(sim_srw(players, i) & 1u))
            continue;
        const uint32_t p = sim_g32(m + PROG);
        if (!p)
            continue;
        const uint32_t t = sim_g32(p + 0x1D8);
        if (t > end)
            continue;
        if (last == 0xFFFFFFFFu || t > last)
            last = t;
    }
    if (last == 0xFFFFFFFFu)
        return 1;
    return clock >= last + SIM_IMG_RESULTS_WAIT + SIM_IMG_CLOCK_PAST_FINISH;
}

/* frame_replay.py `endtest` (behind 0) and `endtest_extra` (behind 1) */
int sim_img_endtest(uint32_t behind)
{
    if (sim_img_control(120) == 0)
        return 0;
    if ((int16_t)sim_g16(SIM_PHASE) != 0x29)
        return 0;
    if (sim_g32(SIM_BSS(0x25BA0)) != 0)
        return 0;
    if (sim_g32(SIM_RULE) & 0x800u)
        return 0;
    return sim_img_raceend(behind) ? 1 : 0;
}

/* ---- standin_race.py `over`: the race-over test (R+0xCC), once a displayed frame ---- */
int32_t sim_img_race_over(void)
{
    if (sim_g32(SIM_BSS(0x25BA0)) != 0)
        return 0;
    if (sim_g32(SIM_RULE) & 0x800u)
        return 0;
    if (sim_img_raceend(0)) {
        if (sim_img_control(120) == 0)
            return 1;
        const uint32_t official = sim_g32(SIM_IMG_END_OFFICIAL);
        if (official == 0)
            return 1;
        if (sim_img_control(124) > official) {
            sim_s32(SIM_IMG_END_ASKED, 1);
            return 0;
        }
        sim_s32(SIM_IMG_END_OVER, 1);
        sim_img_control_set(488, 0);
        if (sim_img_race(SIM_IMG_RACE_FINISH_LIMIT) != 0)
            sim_s32(SIM_BSS(0x25B8C), 0);
        return 1;
    }
    /* not_all: the time limit (rule 0x04000000 clear) */
    const uint32_t rule = sim_g32(SIM_RULE);
    if (rule & 0x04000000u)
        return 0;
    if ((int32_t)sim_g32(SIM_CLOCK) <= 0x57030)
        return 0;
    sim_s32(SIM_RULE, rule | 0x80000u);
    return -1;
}

/* ---- standin_race.py `refs`: the rubber band's references, then the post-contact hook ---- */
void sim_img_rank_refs(void *arg)
{
    if (sim_img_slot(8) != 0 && sim_img_slot(36) != 0) {
        uint32_t mask = sim_img_slot(40);
        if (mask == 0) {
            mask = 0xFFFFFFFFu;
            if (sim_img_slot(32) == 0 || (int32_t)sim_g32(SIM_CLOCK) < (int32_t)sim_img_slot(32))
                mask = sim_slw(1u, sim_img_slot(4));
        }
        const uint32_t n = sim_img_machine_n();
        uint32_t m = sim_g32(SIM_MACHINE_ARRAY);
        uint32_t best = 255, best_seat = 0, worst_seat = 0;
        int32_t worst = -1;
        for (uint32_t i = 0; (int32_t)i < (int32_t)n; i++, m += MSIZE) {
            if (!(sim_srw(mask, i) & 1u))
                continue;
            const uint32_t rank = sim_g8(sim_g32(m + PROG) + SIM_IMG_PROGRESS_RANK);
            if (rank < best) {
                best = rank;
                best_seat = i;
            }
            if ((int32_t)rank > worst) {
                worst = (int32_t)rank;
                worst_seat = i;
            }
        }
        if (worst != -1) {
            sim_s8(SIM_BSS(0x6DA7A), (uint8_t)best);
            sim_s8(SIM_BSS(0x6DA7B), (uint8_t)worst);
            sim_s8(SIM_BSS(0x6DA7C), (uint8_t)best_seat);
            sim_s8(SIM_BSS(0x6DA7D), (uint8_t)worst_seat);
        }
    }
    ((sim_fn_v1)sim_fn_host(FN_POST_CONTACT))(arg);
}

/* ---- standin_routine.py + standin_inputs.py: the per-machine routine ---- */
#define MODE_SEAT_SHIFT 4
#define MODE_BOOST 8u
#define MODE_HAND 32u
#define MODE_ROLL 64u
#define ROLL_ACCEL 0x3F19999Au  /* 0.6: the game's own accelerator before GO */
/* a machine's field for each stat, by its bit in the stat record (standin_inputs.py STAT_FIELDS) */
static const uint16_t stat_fields[18] = {0x8, 0x220, 0x22C, 0xC, 0x14, 0x1C, 0x23C, 0x230, 0x234,
                                         0x30, 0x24, 0x28, 0x10, 0x20, 0x18, 0x2C, 0x238, 0x477};
#define BYTE_FIELD 0x477u

/* A control byte as the pad layer turns it into a float: int -> double with the 0x43300000 bias, fsubs, fdivs by
 * slot +48 (100.0). The difference of the two doubles is the integer exactly, so fsubs gives (float)v. */
static float axis(int32_t v, float hundred) { return (float)v / hundred; }

static void stat_writes(uint32_t M, uint32_t modes, int32_t seat)
{
    const uint32_t rec = modes + (uint32_t)seat * SIM_IMG_MODE_STAT;
    const uint32_t bits = sim_g32(rec + SIM_IMG_MODE_STATS);
    if (bits == 0)
        return;
    for (unsigned i = 0; i < SIM_IMG_MODE_STATS_FIRST; i++)
        if (bits & (1u << i))
            sim_s32(M + stat_fields[i], sim_g32(rec + SIM_IMG_MODE_STATS + 4u + 4u * i));
    const unsigned last = 17;
    if (!(bits & (((2u << last) - 1u) & ~((1u << SIM_IMG_MODE_STATS_FIRST) - 1u))))
        return;
    const uint32_t page = modes + ((uint32_t)seat << SIM_IMG_MODE_STAT_TWO_SHIFT) + SIM_IMG_MODE_STATS_TWO;
    for (unsigned i = SIM_IMG_MODE_STATS_FIRST; i <= last; i++)
        if (bits & (1u << i)) {
            const uint32_t v = sim_g32(page + 4u * (i - SIM_IMG_MODE_STATS_FIRST));
            if (stat_fields[i] == BYTE_FIELD)
                sim_s8(M + stat_fields[i], (uint8_t)v);
            else
                sim_s32(M + stat_fields[i], v);
        }
}

/* ps_yes: a player seat's controls from the input buffer. Returns 0 when the seat keeps the AI's controls. */
static void player_inputs(uint32_t M, int32_t seat, uint32_t standin)
{
    const uint32_t modes = sim_img_modes();
    if (modes && (sim_g32(modes + ((uint32_t)seat << MODE_SEAT_SHIFT)) & MODE_HAND))
        return;
    if (sim_g32(M) & SIM_IMG_MACHINE_FLAG_FINISHED)
        return;
    uint32_t idx;
    if (sim_img_control(116) != 0)
        idx = sim_img_control(120) != 0 ? sim_img_control(124) : 1023u;
    else
        idx = sim_g32(SIM_CLOCK);
    /* the local seat's capture (outside a session only, never while re-simulating) */
    if ((uint32_t)seat == standin && sim_img_control(116) == 0 && sim_img_control(12) == 0) {
        const uint32_t at = SIM_IMG_INPUTS + ((((sim_img_slot(44) + idx) & 1023u) * 30u + (uint32_t)seat) << 3);
        sim_s32(at, sim_g32(PAD_RECORD));
        sim_s16(at + 4, sim_g16(PAD_RECORD + 4));
    }
    const uint32_t rec = SIM_IMG_INPUTS + (((idx & 1023u) * 30u + (uint32_t)seat) << 3);
    if (sim_g8(rec + 1) == 0x80)                          /* "the AI drives" */
        return;
    const uint32_t prev = SIM_IMG_INPUTS + ((((idx - 1u) & 1023u) * 30u + (uint32_t)seat) << 3);
    const float hundred = sim_gf(SLOT + 48);
    const float steer = axis((int8_t)sim_g8(rec + 1), hundred);
    sim_sf(M + 0x1F4, axis((int8_t)sim_g8(rec + 2), hundred));
    sim_sf(M + 0x1F8, axis((int8_t)sim_g8(rec + 3), hundred));
    sim_sf(M + 0x200, axis(sim_g8(rec + 4), hundred));
    sim_sf(M + 0x204, axis(sim_g8(rec + 5), hundred));
    const float mag = __builtin_fabsf(steer);
    sim_sf(M + 0x1FC, steer * mag);
    uint32_t flags = sim_g32(M) & ~0x1048u;
    if (sim_g32(M + 0x190) != 0)                          /* a spin under way keeps its flag */
        flags |= 8u;
    const uint32_t b0 = sim_g8(rec);
    if (b0 & 0x80u) {
        const float side = sim_gf(SLOT + 16);             /* 0.8 */
        if (!(mag <= side)) {                             /* fcmpo; ble: a NaN takes the attack */
            flags |= 0x20000u;
            sim_sf(M + 0x610, sim_gf(SLOT + 24) * steer); /* 0.4 x steer */
            sim_s8(M + 0x614, (int8_t)sim_g8(rec + 1) > 0 ? 1 : (uint8_t)-1);
        }
    }
    if (!(flags & 0x8000u) && sim_g8(M + 0x481) > 60 && (b0 & 0x20u)) {
        if (!(mag <= sim_gf(SLOT + 20)))                  /* 0.2 */
            flags |= 8u;
    }
    const uint32_t newly = b0 & ~(uint32_t)sim_g8(prev);
    if (newly & 4u)
        flags |= 0x2000u;
    if (newly & 0x40u)
        flags |= 0x40u;
    if (b0 & 0x10u)
        flags |= 0x1000u;
    sim_s32(M, flags);
    sim_s32(M + FLAGS2, sim_g32(M + FLAGS2) & ~4u);
}

void sim_img_seat_routine(void *m_host)
{
    const uint32_t M = SIM_A(m_host);
    if (sim_img_slot(8) == 0)
        goto call_orig;
    if (sim_img_slot(36) != 0) {                          /* uniform rules */
        const uint32_t n = sim_img_machine_n();
        uint32_t m = sim_g32(SIM_MACHINE_ARRAY);
        if (n != 0) {
            const int flow = sim_img_race(SIM_IMG_RACE_FLOW) != 0;
            for (uint32_t i = 0; i < n; i++, m += MSIZE) {
                int out;
                /* (a lane: its own machine only. Each machine's records change only in its own job, so a pass sees a
                 * machine as it started up to that machine's job and as it ended after; the pass of a later job on
                 * the game's thread, the batch's last always, does every machine as it ended: sim_lanes.h) */
                if (m != M && sim_on_lane())
                    continue;
                if (!flow)
                    out = (sim_g32(m + FLAGS2) & 0x90u) && !(sim_g32(m) & SIM_IMG_MACHINE_FLAG_FINISHED);
                else
                    out = sim_img_out(m, 1);
                if (out)
                    sim_s32(m, sim_g32(m) | SIM_IMG_MACHINE_FLAG_RETIRED);
            }
        }
        sim_s32(M, sim_g32(M) & ~0x200u);                 /* human damage, contact and immunity rules */
        const int32_t seat = sim_img_seat_of(M);
        uint32_t setting = 50;
        const uint32_t players = sim_img_slot(40);
        if (players != 0) {
            if (sim_srw(players, (uint32_t)seat) & 1u)
                setting = 100;
        } else if (!(sim_img_slot(32) != 0 && (int32_t)sim_g32(SIM_CLOCK) >= (int32_t)sim_img_slot(32))) {
            if (seat == (int32_t)sim_img_slot(4))
                setting = 100;
        }
        if (sim_img_race(0) == RACE_MAGIC)
            setting = sim_g8(SIM_IMG_RACE + SIM_IMG_RACE_SETTINGS + (uint32_t)seat);
        sim_s16(SETTINGS_TABLE + (uint32_t)seat * 2u, (uint16_t)setting);
    }
    /* the test knock-out (control +240 seat + 1, 31 every seat but 0; +244 from that race frame) */
    {
        const uint32_t ko = sim_img_control(240);
        if (ko != 0) {
            const int32_t seat = sim_img_seat_of(M);
            int hit;
            if (ko == 31)
                hit = seat != 0 && !(sim_g32(M) & SIM_IMG_MACHINE_FLAG_BROKEN_DOWN);
            else
                hit = (uint32_t)(seat + 1) == ko;
            if (hit && (int32_t)sim_g32(SIM_CLOCK) >= (int32_t)sim_img_control(244))
                sim_s32(M + SIM_IMG_MACHINE_ENERGY, ko == 31 ? 0x3F800000u : 0u);
        }
    }
    if (sim_img_seat_of(M) == 0) {
        /* racer 0 is handed to a CPU driver once (a Practice race's human) */
        if (!(sim_g32(M) & SIM_IMG_MACHINE_FLAG_AI) && (int8_t)sim_g8(M + SIM_IMG_MACHINE_PAD) != -1) {
            sim_call_v1(FN_HANDOVER, M);
            sim_s32(SLOT + 28, sim_img_slot(28) + 1u);
        }
        /* the stand-in seat kept among the machines, and viewport 0's camera record following it.
         * Not here, the one part of the image's routine left out: its own D-pad switch of the stand-in seat (standin.py
         * `switch`: pad 1's raw buttons, .bss 0x998, right and left newly pressed against the slot's +12, on outside a
         * session and in a replay played as the race, control +0xA38). The racer watched has one owner natively, the
         * core's spectator controls (port/core spectator_frame.cpp: the D-pad once a displayed frame, a click), which
         * write the slot's +4. The image's switch ran beside them, inside every step: its "pressed before" word is
         * the slot's, which all steps share, while the game reads the pad into the play position's memory alone. With
         * the replay scrubber's front steps in a frame a D-pad held was newly pressed at every play step: a racer on
         * every frame for as long as the replay buffered (the owner, 2026-11-16: "cycles through all the racers super
         * fast"), and a second racer on at every press after. */
        uint32_t s = sim_img_slot(4);
        const uint32_t n = sim_img_machine_n();
        if (!(s < n))
            s = 0;
        sim_s32(SLOT + 4, s);
        const uint32_t cam = sim_g32(CAMERA_RECORD);
        if (cam != 0 && !((int32_t)sim_img_control(248) >= 180 && sim_g32(SIM_IMG_SPEC_MODE) == SIM_IMG_SPEC_CHASE))
            sim_s16(cam + 2, (uint16_t)s);
    }
    /* seat_check: a player seat's controls come from the input buffer */
    if (!(sim_img_slot(32) != 0 && (int32_t)sim_g32(SIM_CLOCK) >= (int32_t)sim_img_slot(32))) {
        const int32_t seat = sim_img_seat_of(M);
        const uint32_t standin = sim_img_slot(4);
        const uint32_t players = sim_img_slot(40);
        if (players == 0 ? seat == (int32_t)standin : (sim_srw(players, (uint32_t)seat) & 1u) != 0)
            player_inputs(M, seat, standin);
    }
call_orig:;
    /* the rule hook, with the player record and flag 0x04000000 hidden (uniform), wrapped by the mode's words */
    const int32_t seat = sim_img_seat_of(M);
    uint32_t saved = 0, hidden = 0;
    const int uniform = sim_img_slot(36) != 0;
    if (uniform) {
        const uint32_t p = PLAYER_RECORDS + ((uint32_t)seat << 2);
        saved = sim_g32(p);
        sim_s32(p, 0);
        const uint32_t f = sim_g32(M);
        hidden = f & SIM_IMG_MACHINE_FLAG_AI;
        sim_s32(M, f & ~SIM_IMG_MACHINE_FLAG_AI);
    }
    uint32_t modes = sim_img_modes();
    if (modes) {
        const uint32_t rec = modes + ((uint32_t)seat << MODE_SEAT_SHIFT);
        const uint32_t mf = sim_g32(rec);
        const uint32_t save = modes + (uint32_t)seat * 8u + SIM_IMG_MODE_ROLL_SAVE;
        if (mf & MODE_ROLL) {
            sim_s32(save, sim_g32(M + 0x1FC));
            sim_s32(save + 4, sim_g32(M + 0x1F8));
        }
        if (mf & MODE_BOOST)
            sim_s32(M, sim_g32(M) | 0x40u);
        if (mf & 1u) {                                    /* pedals locked */
            sim_s32(M + 0x200, sim_g32(rec + 4));
            sim_s32(M + 0x204, sim_g32(rec + 8));
            sim_s32(M, sim_g32(M) & ~0x2000u);
        }
    }
    sim_call_v1(FN_RULE_HOOK, M);
    modes = sim_img_modes();
    if (modes) {
        stat_writes(M, modes, seat);
        const uint32_t mf = sim_g32(modes + ((uint32_t)seat << MODE_SEAT_SHIFT));
        if (mf & MODE_ROLL) {
            const uint32_t save = modes + (uint32_t)seat * 8u + SIM_IMG_MODE_ROLL_SAVE;
            sim_s32(M + 0x1FC, sim_g32(save));
            sim_s32(M + 0x1F8, sim_g32(save + 4));
            sim_s32(M + 0x200, ROLL_ACCEL);
            sim_s32(M + 0x204, 0);
            sim_s32(M, sim_g32(M) & ~8u);
        }
        if (mf & 2u)                                      /* boost off */
            sim_s32(M, sim_g32(M) & ~0x40u);
    }
    if (uniform) {
        sim_s32(M, sim_g32(M) | hidden);
        if (saved != 0)
            sim_s32(PLAYER_RECORDS + ((uint32_t)seat << 2), saved);
    }
}
