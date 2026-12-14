/* sim_rules_follow.c: the game's presentation follows the local racer, not port 0 (port/image/routines/follow.py,
 * frame_hud.py, playernames.py; rule-sites-follow.tsv), each the image's routine in C at the same place of the game's
 * code, reading the same words.
 *
 * Every machine but seat 0 is a CPU with no pad port, so the parts of the race HUD and the results that pick their
 * racer by pad port (machine +0x475; port 0 = seat 0) showed seat 0's in every game. follow.py replaces each such
 * read: 0 for the local racer's machine (slot 'FZSI' +4), -1 for the others. The finish's own countdown (.bss
 * 0x50EC[port], the simulation's, seat 0's) is read by the picture through FINISH_COUNT, the local racer's
 * (frame_hud.py `finwatch`), and the HUD's "finished" bits through control block +268 (`hudstate`). The banner draws
 * the place at the finish as versus does (threshold 300, `place`), so "FINISH!" stands 480 to 300 and the place
 * zooms in from 300 and stays; its own call at 295 is the announcer's place (fn_1_A5244).
 *
 *   follow_port      the port reads (fn_1_327F8 lap event, fn_1_32600 RETIRED, fn_1_32A40 finish guard, time bonus,
 *                    live lap; fn_1_3A330 and fn_1_33A20 the results snapshot at race over)
 *   follow_fin       the HUD's per-port "finished" bits (.bss 0x26B1E): fn_1_15C36C, fn_1_1420E0, fn_1_15DFD4
 *   follow_count     the finish countdown's six picture readers: fn_1_15DFD4 (4), fn_1_15C36C, fn_1_14A028
 *   follow_place     fn_1_15C6C0's place threshold: versus's 300
 *   follow_machine   fn_1_15C6C0's racer for the record compare: the local seat's machine
 *   follow_name      fn_1_14267C's results board machine: the local seat's car object
 *   follow_results   fn_1_3B11C's results camera racer (and results_watch while the results run)
 *   follow_row       the results list's lit row (fn_1_145B58, fn_1_147188): the local seat's
 *   follow_seat      fn_1_14A328's first results page's list start: the local seat
 *   follow_state     fn_1_144F40's row state: DISQUALIFIED for a racer the host's rule ended the race for
 *   player_name      playernames.py: a row's player name in place of the pilot's (fn_1_147508, fn_1_147A04)
 *   car_name         native only: the result card's NAME (fn_1_14267C), the card's car's player name likewise
 *   finwatch, hudstate   frame_hud.py: the local racer's finish countdown and the HUD's state (app_step.c calls them)
 *   follow_banner    native only: fn_1_15C6C0's place in a replay played as the race, the racer watched's own
 *
 * In a plain start (the mode word 0) every site is the game's own. Nothing here writes what a step reads but what the
 * image writes too (hudstate's port-0 bits and part mask, the results slot 0, as frame_hud.py).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_facts.h"
#include "sim_image.h"

#define CTL(off) (SIM_IMG_CONTROL + (uint32_t)(off))
#define CTL_SPECTATOR_HUD CTL(56)         /* +56: the spectator HUD (frame_spectate.py) */
#define CTL_PART_MASK CTL(60)             /* +60: the race's own HUD part mask (spechud) */
#define CTL_SESSION CTL(116)              /* +116: a session's race */
#define CTL_STEP CTL(124)                 /* +124: the step about to run */
#define CTL_FINISHED CTL(268)             /* +268 (byte): the local racer finished, for the HUD (follow.py fin_*) */
#define CTL_KEPT CTL(276)                 /* +276: the local racer's results row kept at +0x400 */
#define CTL_KEPT_RECORD CTL(0x400)        /* its progress record, 0x1FC bytes */
#define CTL_KEPT_SPEED CTL(0x5FC)         /* its max speed */
#define CTL_KEPT_PLACE CTL(0x600)         /* its place (skulls byte), at most 30 */
#define CTL_STOPS CTL(716)                /* seatport.py STOPS: finish stops counted */
#define CTL_PRESS_A CTL(0xA34)            /* the frame routine's press of A on the next frame's entry */
#define RECORD_BYTES 0x1FCu
#define RESULTS_RECORD SIM_BSS(0x26314)   /* the results board's slot 0: progress record, max speed, place */
#define RESULTS_SPEED SIM_BSS(0x26304)
#define RESULTS_PLACE SIM_BSS(0x26B04)
#define RETIRED_4 SIM_BSS(0x26B18)        /* port 0's cause bits: 0x10000000 */
#define RETIRED_1 SIM_BSS(0x26B19)        /* 0x80 */
#define RETIRED_2 SIM_BSS(0x26B1A)        /* 0x800 */
#define COUNTDOWN SIM_BSS(0x50EC)         /* the game's finish countdown, port 0's */
#define PAGES_STATE SIM_BSS(0x8E51D)      /* the results pages' state (0: the first page) */
#define PART_MASK (SIM_BSS(0) - 0x10000u + 0xB04u)   /* .data 0x3D544[0], the HUD part mask (`addis 10, 30, -1`) */
#define CAR_OBJECTS SIM_BSS(0x6D83C)      /* [CM+0x1C]: the car objects, 0x440 each */
#define CAR_OBJECT 0x440u
#define CAR_HIDDEN 0x01000000u            /* car object +0x390: car_disp draws nothing (fn_1_25004) */
#define PLACE_FROM 300                    /* the banner's place threshold in versus (fn_1_15C6C0 0x15C758) */
#define RUNNING 0xFFu                     /* a racer's state in the results list: the game's two words for "no time" */
#define DISQUALIFIED 0xFEu
#define RULE_RESULTS 0x1000u              /* the results phase */
enum { RC_OWN = 1, RC_WRECK, RC_WINNER, RC_COURSE, RC_KEEP, RC_ALONE, RC_GONE };

static int32_t local_seat(void) { return (int32_t)sim_img_slot(4); }
static uint32_t local_machine(void) { return sim_img_machine((uint32_t)local_seat()); }

/* ---- follow.py's helpers ---- */
int sim_rule_follow_on(void) { return sim_img_race_on(); }

/* f26_3, f27_0, ...: `lha dest, 4(machine)`, 0 when it is the local seat, else -1 */
int32_t sim_rule_follow_port(const void *m, int32_t port)
{
    if (!sim_img_race_on())
        return port;
    return sim_img_seat_of(SIM_A(m)) == local_seat() ? 0 : -1;
}

/* fin_4, fin_0: control block +268, the local racer's finished bit (port 0's bit) */
uint32_t sim_rule_follow_fin(uint32_t stock) { return sim_img_race_on() ? sim_g8(CTL_FINISHED) : stock; }

/* count_3, count_0: memmap.FINISH_COUNT, the local countdown */
uint32_t sim_rule_follow_count(uint32_t stock) { return sim_img_race_on() ? sim_g32(SIM_IMG_FINISH_COUNT) : stock; }

/* place: fn_1_15C6C0's r28 under rule flag 0x04000000, versus's threshold */
int32_t sim_rule_follow_place(int32_t stock) { return sim_img_race_on() ? PLACE_FROM : stock; }

/* banner (native only, no routine of the image's): the place the finish banner writes (fn_1_15C6C0: 1ST, 2ND ... and
 * its announcer). The game reads it from the results board's slot 0 (fn_1_149FB4: .bss 0x26314 +0x115), the copy of
 * port 0's progress record a step makes when the stand-in seat itself finishes. In a replay played as the race the
 * viewer watches any racer, and the scrubber shows memory in which another racer was the stand-in at that step: the
 * slot then holds that racer's place, or nothing, and the banner said 1ST for a racer who came third (the owner,
 * 2026-11-17: at the end "the 1st 2nd 3rd ... shows up but it's wrong"; run e2, m102 at its end: slot 0's place 0 for
 * racers placed 2 to 5). There the place is the racer watched's own, its progress record's (+0x115: a finished racer
 * keeps its place). A race the player drives keeps the game's slot. Picture only. */
#define CTL_AS_RACE CTL(0xA38)            /* 1: a replay played as the race (session.cpp TakeTheGo) */
uint32_t sim_rule_follow_banner(uint32_t stock)
{
    if (!sim_img_race_on() || sim_g32(CTL_AS_RACE) == 0)
        return stock;
    const uint32_t machines = sim_g32(SIM_MACHINE_ARRAY), seat = (uint32_t)local_seat();
    if (machines == 0 || seat >= sim_img_machine_n())
        return stock;
    const uint32_t progress = sim_g32(machines + seat * SIM_IMG_MACHINE_SIZE + SIM_IMG_MACHINE_PROGRESS);
    return progress != 0 ? sim_g8(progress + SIM_IMG_PROGRESS_RANK) : stock;
}

/* machine: fn_1_86254(port) for the banner's racer: the local seat's machine (0 when there are none) */
void *sim_rule_follow_machine(void *stock)
{
    if (!sim_img_race_on())
        return stock;
    const uint32_t machines = sim_g32(SIM_MACHINE_ARRAY);
    return machines ? sim_host(machines + (uint32_t)local_seat() * SIM_IMG_MACHINE_SIZE) : (void *)0;
}

/* name: the car object whose machine ([+0x32C] +4) is the local seat; the first one if none is */
uint32_t sim_rule_follow_name(uint32_t stock)
{
    if (!sim_img_race_on())
        return stock;
    const uint32_t first = sim_g32(CAR_OBJECTS);
    uint32_t car = first;
    for (uint32_t n = sim_g8(SIM_MACHINE_N); n != 0; n--, car += CAR_OBJECT)
        if ((int16_t)sim_g16(sim_g32(car + 0x32Cu) + 4u) == local_seat())
            return car;
    return first;
}

/* seat_3: fn_1_8623C (racer 0 always) as the list's start: the local seat */
int32_t sim_rule_follow_seat(int32_t stock) { return sim_img_race_on() ? local_seat() : stock; }

/* row_4: in place of R+0x8 in `R+0x8 > row's racer`: the largest number for the local seat's row, the least else */
int32_t sim_rule_follow_row(int32_t stock, int32_t racer)
{
    if (!sim_img_race_on())
        return stock;
    return racer == local_seat() ? 0x7FFFFFFF : (int32_t)0x80000000u;
}

/* state_6, state_15: a racer's state byte; DISQUALIFIED for RUNNING when the host's rule ended the race */
uint32_t sim_rule_follow_state(uint32_t stock)
{
    if (!sim_img_race_on() || (stock & 0xFFu) != RUNNING)
        return stock;
    if (sim_g32(SIM_IMG_END_OVER) == 0 || sim_img_race(SIM_IMG_RACE_FINISH_LIMIT) == 0)
        return stock;
    return DISQUALIFIED;
}

/* ---- the results' cameras (follow.py `pick`, `results`, `watch`) ---- */

/* the racer the results' cameras follow, why << 8 in *why */
static int32_t pick(uint32_t *why)
{
    const int32_t local = local_seat();
    *why = RC_KEEP << 8;
    /* (render1-vk154) the racer the spectator watches is the view's (sim_image.h sim_seat_view, the one answer: the
     * spectator's follow, moved off a racer out to the game's own next), not the stand-in seat, which a watcher never
     * changes: the results' cameras on seat 0 while the view, the card and the scene load's anchor were on another */
    if (sim_g32(SIM_IMG_RESULTS_KEEP) != 0) {
        const int view = sim_seat_view();
        return view >= 0 && (uint32_t)view < sim_g8(SIM_MACHINE_N) ? view : local;
    }
    *why = RC_COURSE << 8;
    if (SIM_DRAWING_FEEDS_STEP(sim_img_race(SIM_IMG_RACE_COURSE)))   /* spectator.h RuleFor: no other racer followed */
        return local;
    const uint32_t machines = sim_g32(SIM_MACHINE_ARRAY), count = sim_g8(SIM_MACHINE_N);
    *why = RC_OWN << 8;
    if (machines == 0 || (uint32_t)local >= count)
        return local;
    const uint32_t m = machines + (uint32_t)local * SIM_IMG_MACHINE_SIZE;
    if (!sim_img_out(m, 1))
        return local;
    *why = RC_WRECK << 8;
    const uint32_t cars = sim_g32(CAR_OBJECTS);
    if (cars == 0)
        return local;
    const uint32_t index = sim_g8(m + 5u);
    if (index >= count || !(sim_g32(cars + index * CAR_OBJECT + 0x390u) & CAR_HIDDEN))
        return local;
    *why = RC_ALONE << 8;
    uint32_t best = 0x100u;
    int32_t winner = local;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t mi = machines + i * SIM_IMG_MACHINE_SIZE, progress = sim_g32(mi + SIM_IMG_MACHINE_PROGRESS);
        if (progress == 0 || sim_img_out(mi, 1))
            continue;
        const uint32_t rank = sim_g8(progress + SIM_IMG_PROGRESS_RANK);
        if (rank < best)
            best = rank, winner = (int32_t)i;
    }
    if (best >= 0x100u)
        return local;
    *why = RC_WINNER << 8;
    return winner;
}

/* results_4: fn_1_3B11C's fn_1_5370(1, racer), the results' TV cameras on the picked racer (RESULTS_CAMERA says it) */
int32_t sim_rule_follow_results(int32_t stock)
{
    if (!sim_img_race_on())
        return stock;
    uint32_t why;
    const int32_t racer = pick(&why);
    sim_s32(SIM_IMG_RESULTS_CAMERA, 0x80000000u | why | (uint32_t)racer);
    return racer;
}

/* results_watch (frame_entry.py `done`): while the results run and the TV cameras follow the local seat, a wreck
 * that went during them gives the winner then. Picture only: the live camera's wanted racer. */
void sim_rule_results_watch(void)
{
    if (!sim_img_race_on() || sim_g32(CTL_SESSION) == 0 || (int16_t)sim_g16(SIM_BSS(0x960)) != 2 ||
        !(sim_g32(SIM_RULE) & RULE_RESULTS))
        return;
    const uint32_t cameras = sim_g32(SIM_BSS(0xF68));
    if (cameras == 0 || sim_g8(cameras + 0x48u) != 9)
        return;
    const uint32_t live = sim_g32(SIM_BSS(0xF70));
    if (live == 0 || (int16_t)sim_g16(live + 8u) != local_seat())
        return;
    uint32_t why;
    const int32_t racer = pick(&why);
    if (why != RC_WINNER << 8)
        return;
    sim_s16(live + 8u, (uint16_t)racer);
    sim_s32(SIM_IMG_RESULTS_CAMERA, 0x80000000u | RC_GONE << 8 | (uint32_t)racer);
}

/* ---- playernames.py: the row's racer's player name (memmap.NAMES, seat order) when it has one ---- */
static uint32_t name_of(int32_t racer)
{
    if (!sim_img_race_on() || (uint32_t)racer >= 30u)
        return 0;
    const uint32_t at = SIM_IMG_NAMES + (uint32_t)racer * SIM_IMG_NAME_SIZE;
    return sim_g8(at) != 0 ? at : 0;
}
char *sim_rule_player_name(int32_t racer, char *stock)
{
    const uint32_t at = name_of(racer);
    return at ? (char *)sim_host(at) : stock;
}
uint32_t sim_rule_player_name_at(int32_t racer, uint32_t stock)
{
    const uint32_t at = name_of(racer);
    return at ? at : stock;
}
/* the result card's NAME (fn_1_14267C 0x14285C, the card's car in r29): the car's seat's player name in place of its
 * pilot's, as the rows above; a seat without one (a CPU racer, a plain start) keeps the pilot's. Drawing only. */
uint32_t sim_rule_car_name_at(uint32_t stock, uint32_t car)
{
    if (!sim_img_race_on() || car == 0)
        return stock;
    return sim_rule_player_name_at((int16_t)sim_g16(sim_g32(car + 0x32Cu) + 4u), stock);
}

/* ---- frame_hud.py ---- */

/* seatport.py finish_stop: pad 0's rumble stopped hard at the local racer's finish, as fn_1_32A40 asks for a versus
 * player's port (fn_1_F7338(port, 5, 0)), written as fn_1_F73A8 writes kind 5 into pad 0's request */
static void finish_stop(uint32_t m)
{
    if (!(sim_g8(SIM_BSS(0x7F028)) & 1u) || !(sim_g8(SIM_BSS(0) - 0x10000u + 0x1EB0u) & 1u) ||
        (sim_g32(m + SIM_IMG_MACHINE_FLAGS2) & 0x10u))
        return;
    sim_s8(SIM_BSS(0x7F02C), 5);
    sim_s16(SIM_BSS(0x7F02E), 0);
    sim_s32(CTL_STOPS, sim_g32(CTL_STOPS) + 1u);
}

static void keep_row(uint32_t m)
{
    const uint32_t record = sim_g32(m + SIM_IMG_MACHINE_PROGRESS);
    for (uint32_t k = 0; k < RECORD_BYTES; k += 4)
        sim_s32(CTL_KEPT_RECORD + k, sim_g32(record + k));
    sim_s32(CTL_KEPT_SPEED, sim_g32(m + SIM_IMG_MACHINE_TOP_SPEED));
    const uint32_t place = sim_g8(m + SIM_IMG_MACHINE_SKULLS);
    sim_s8(CTL_KEPT_PLACE, (uint8_t)(place > 30u ? 30u : place));
    sim_s32(CTL_KEPT, 1);
}

/* `finwatch`: the local racer's own finish, at every step boundary of a frame (after the network hook of every step and
 * after the frame's last step). FINISH_KIND 1 finished, 2 out, 0 else; FINISH_END the step at which its countdown
 * reaches 0; FINISH_COUNT what the picture reads in place of the game's countdown. */
void sim_rule_finwatch(void)
{
    if (!sim_img_race_on())
        return;
    uint32_t kind = 0, wait = 0, m = 0;
    int row = 0;
    if (sim_g32(CTL_SESSION) != 0 && (int16_t)sim_g16(SIM_PHASE) >= 0x29) {
        m = local_machine();
        if (sim_g32(CTL_SPECTATOR_HUD) != 0) {
            /* fw_out_row: the kind stands while spectating */
            row = sim_g32(SIM_IMG_FINISH_KIND) == 2 && sim_g32(SIM_IMG_END_OVER) != 0;
            goto count;
        }
        if (sim_g32(m) & SIM_IMG_MACHINE_FLAG_FINISHED)
            kind = 1, wait = 480;
        else if (sim_img_out(m, 1))
            kind = 2, wait = 300;
        else if (sim_g32(SIM_IMG_END_OVER) != 0 && sim_g32(SIM_IMG_FINISH_KIND) == 0) {
            row = 1;   /* fw_row: still racing when "over" was said */
            goto count;
        }
    }
    if (sim_g32(SIM_IMG_FINISH_KIND) == kind) {
        row = kind == 2 && sim_g32(SIM_IMG_END_OVER) != 0;
        goto count;
    }
    sim_s32(SIM_IMG_FINISH_KIND, kind);
    sim_s32(CTL_KEPT, 0);
    if (kind == 0)
        goto count;
    sim_s32(SIM_IMG_FINISH_END, sim_g32(CTL_STEP) + wait);
    if (kind != 1)
        goto count;
    finish_stop(m);
    if (sim_g32(RESULTS_SPEED) == 0)
        keep_row(m);
    goto put;
count:
    if (row && sim_g32(CTL_KEPT) == 0 && sim_g32(RESULTS_SPEED) == 0)
        keep_row(m);
put:;
    uint32_t v;
    if (sim_g32(SIM_IMG_FINISH_KIND) == 0)
        v = (sim_g32(SIM_RULE) & RULE_RESULTS) ? 0u : sim_g16(COUNTDOWN);
    else if (sim_g32(SIM_RULE) & RULE_RESULTS)
        v = 0;
    else {
        const int32_t left = (int32_t)(sim_g32(SIM_IMG_FINISH_END) - sim_g32(CTL_STEP));
        v = left > 0 ? (uint32_t)left : 0u;
    }
    sim_s32(SIM_IMG_FINISH_COUNT, v);
}

/* mode_results_list (fn_1_14A328's first results page, the A: `if (v2 >= 2)`, v2 the racers, .bss 0x3C30 +9): with two
 * racers or more the A opens every racer's page (state 7, the times list), with one it leaves (state 8). In a session's
 * race whose one racer was still racing when the results began (a clock's end: no finish, not out) the A is hudstate's
 * own press below (or the player's), and the list opens as with more racers: a one-racer Fast lap showed no results. A
 * finish, an out racer, two racers or more and a spectator: the game's own test. Drawing only: the results are after
 * the race. */
int sim_rule_results_list(uint32_t racers)
{
    if (racers >= 2)
        return 1;
    if (!sim_img_race_on() || sim_g32(CTL_SESSION) == 0 || sim_g32(CTL_SPECTATOR_HUD) != 0)
        return 0;
    const uint32_t m = local_machine();
    return !(sim_g32(m) & SIM_IMG_MACHINE_FLAG_FINISHED) && !sim_img_out(m, 1);
}

/* `hudstate`, after a frame's steps in a session's race and results: port 0's retired bits and the HUD part mask from
 * the local machine, the results board's slot 0 kept for the local racer, and a finished racer's HUD from the results'
 * start for a racer still racing or out (with the first results page passed by the press of A). */
void sim_rule_hudstate(void)
{
    if (!sim_img_race_on() || sim_g32(CTL_SESSION) == 0 || (int16_t)sim_g16(SIM_PHASE) < 0x29)
        return;
    const uint32_t spectator = sim_g32(CTL_SPECTATOR_HUD), results = sim_g32(SIM_RULE) & RULE_RESULTS;
    if (spectator != 0 && !results)
        return;
    const uint32_t m = local_machine();
    uint32_t flags = sim_g32(m);
    int out = 0;
    if (!(flags & SIM_IMG_MACHINE_FLAG_FINISHED)) {
        if (sim_img_out(m, 1)) {
            if (!results)
                out = 1;
            else
                goto shown;
        } else {
            if (spectator != 0)
                return;
            if (results)
                goto shown;
        }
    }
    goto flags_;
shown:   /* hs_results: shown as a finished racer's; the first page passed by A */
    flags |= SIM_IMG_MACHINE_FLAG_FINISHED;
    if (sim_g8(PAGES_STATE) == 0)
        sim_s32(CTL_PRESS_A, 1);
flags_:
    sim_s8(CTL_FINISHED, (uint8_t)(flags >> 16 & 1u));
    if (sim_g32(CTL_KEPT) != 0) {
        for (uint32_t k = 0; k < RECORD_BYTES; k += 4)
            sim_s32(RESULTS_RECORD + k, sim_g32(CTL_KEPT_RECORD + k));
        sim_s32(RESULTS_SPEED, sim_g32(CTL_KEPT_SPEED));
        sim_s8(RESULTS_PLACE, sim_g8(CTL_KEPT_PLACE));
    }
    if (!out)
        flags &= ~(0x10000000u | 0x800u | 0x80u);
    else if (flags & 0x10000000u)
        flags &= ~(0x800u | 0x80u);
    else if (flags & 0x80u)
        flags &= ~0x800u;
    sim_s8(RETIRED_1, (uint8_t)((sim_g8(RETIRED_1) & ~1u) | (flags >> 7 & 1u)));
    sim_s8(RETIRED_2, (uint8_t)((sim_g8(RETIRED_2) & ~1u) | (flags >> 11 & 1u)));
    sim_s8(RETIRED_4, (uint8_t)((sim_g8(RETIRED_4) & ~1u) | (flags >> 28 & 1u)));
    if ((flags & SIM_IMG_MACHINE_FLAG_FINISHED) || out) {
        sim_s32(PART_MASK, 0);
        return;
    }
    const uint32_t mask = sim_g32(CTL_PART_MASK);
    if (mask != 0)
        sim_s32(PART_MASK, mask);
}
