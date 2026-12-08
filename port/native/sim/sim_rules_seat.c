/* sim_rules_seat.c: the rule sites of the seat data (rule-sites-seat.tsv): the machine setting's curve
 * (port/image/sites_curve.py), a stat pack a seat (sites_seats.py), the dash plate's and the energy boost's length
 * (sites_dash.py) and the seats' custom machines (sites_custom.py). Each function reads the words its image routine
 * reads, at the same guest addresses and with the same widths, and gives the stock value back where the routine
 * runs the game's own instruction (a plain start, a seat index outside 0..29, a word that says "none").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "sim_lanes.h"

#define SEATS 30u
#define SEAT_FLAGS SIM_IMG_SEAT_BLOCK                                   /* a byte a seat: its row is on */
#define SEAT_CONSTANTS (SIM_IMG_SEAT_BLOCK + SIM_IMG_SEAT_CONSTANTS)    /* a record of SEAT_CONSTANT bytes a seat */
#define SEAT_ROWS (SIM_IMG_SEAT_BLOCK + SIM_IMG_SEAT_ROWS)              /* a row of SEAT_ROW bytes a seat */
#define SEAT_SETTING (SIM_IMG_SEAT_BLOCK + SIM_IMG_SEAT_SETTING)        /* the record fn_1_22B10 reads, or 0 */
#define CUSTOM_TABLE (SIM_IMG_RACE + SIM_IMG_RACE_CUSTOM)               /* an entry of CUSTOM_ENTRY bytes a seat */
#define MACHINE_BOOST_DURATION 0x234u                                   /* fn_1_26F34's D (sites_dash.DURATION) */
/* seat.stat.boost_energy (sites_seats.py): its bit in a seat's stat record and its value's place on the stats page,
 * reached from the mode block + MODE_STATS_REACH as the image's routine reaches it */
#define BOOST_ENERGY_BIT 18u
#define BOOST_ENERGY_AT (SIM_IMG_MODE_STATS_TWO - SIM_IMG_MODE_STATS_REACH + 4u * (BOOST_ENERGY_BIT - SIM_IMG_MODE_STATS_FIRST))

_Static_assert(SIM_IMG_SEAT_ROW == 0xB4u && SIM_IMG_SEAT_ROW % 4u == 0u, "a seat's row is the game's 0xB4 block");
_Static_assert(SIM_IMG_SEAT_CURVE == 0x1Cu && SIM_IMG_SEAT_CURVE_DOUBLE + 8u <= SIM_IMG_SEAT_CONSTANT, "the curve");
_Static_assert(SIM_IMG_CUSTOM_RECORD == 0x81A0u && SIM_IMG_CUSTOM_ENTRY == 32u, "sites_custom.py's entry");
_Static_assert(4u * (BOOST_ENERGY_BIT - SIM_IMG_MODE_STATS_FIRST) < 0x40u, "sites_seats.py's boost energy place");

/* The machine's racer index (its block +4, `lha`) as an index of the seats, or -1 outside them (the image's
 * `cmplwi 30; bge`: a negative halfword is a large unsigned one). */
static int32_t seat_of(uint32_t m)
{
    int32_t seat = sim_img_seat_of(m);
    return (uint32_t)seat < SEATS ? seat : -1;
}

/* PowerPC's fctiwz as the recomp computes it (stage 1's ppc_ops.h ppc_fctiwz, the same text). */
static int32_t fctiwz(double x)
{
    if (__builtin_expect(!(x < 2147483647.0), 0))
        return x != x ? INT32_MIN : INT32_MAX;
    if (__builtin_expect(!(x > -2147483649.0), 0))
        return INT32_MIN;
    return (int32_t)x;
}

/* ---- the machine setting's curve (sites_curve.py) ---- */

/* setting_call_336b8 / setting_call_336f4: fn_1_331EC's two calls of fn_1_22B10 (the racer r27). In a race with a
 * racer index under 30, the seat's record goes into SEAT_SETTING for the call's length; else nothing is written.
 * begin gives 1 when it wrote the word, and end then writes 0 back, as the routine does after the call. */
static SIM_THREAD uint32_t s_lane_setting;   /* a lane's SEAT_SETTING (sim_lanes.h) */
uint32_t sim_rule_setting_begin(void *racer)
{
    if (!sim_img_race_on())
        return 0;
    int32_t seat = seat_of(SIM_A(racer));
    if (seat < 0)
        return 0;
    if (sim_on_lane())   /* (a lane: the word is the job's alone until its end, so the lane's own: sim_lanes.h) */
        s_lane_setting = SEAT_CONSTANTS + (uint32_t)seat * SIM_IMG_SEAT_CONSTANT;
    else
        sim_s32(SEAT_SETTING, SEAT_CONSTANTS + (uint32_t)seat * SIM_IMG_SEAT_CONSTANT);
    return 1;
}

void sim_rule_setting_end(uint32_t on)
{
    if (on && sim_on_lane())
        s_lane_setting = 0, sim_lane_setting_used = 1;
    else if (on)
        sim_s32(SEAT_SETTING, 0);
}

/* curve_*: every site tests the mode word, then SEAT_SETTING; neither changes in fn_1_22B10 (it writes only the
 * block on its caller's stack), so the C reads them once at its start. 0: every number is the game's own. */
uint32_t sim_rule_curve_base(void) { return !sim_img_race_on() ? 0 : sim_on_lane() ? s_lane_setting : sim_g32(SEAT_SETTING); }

/* A float of the record (`lfs fN, slot(r12)`), or the game's own number. */
float sim_rule_curve(uint32_t base, uint32_t slot, float stock) { return base ? sim_gf(base + slot) : stock; }

/* curve_22d14, the one double (`lfd f4, SEAT_CURVE_DOUBLE(r12)`, the pool's 0xB8: (double)0.6f). */
double sim_rule_curve_gain(uint32_t base, double stock)
{
    return base ? sim_gd(base + SIM_IMG_SEAT_CURVE_DOUBLE) : stock;
}

/* ---- a stat pack a seat (sites_seats.py) ---- */

/* row_copy, for seat_row_create (fn_1_83070, into the block at sp + 0x2C) and custom_step's stock machine (fn_1_331EC,
 * into the block at sp + 8): in a race, a seat whose row is on (its byte of SEAT_FLAGS) has its row copied to `dest`
 * (a host pointer into the sim's stack), word for word as the console's bytes; 1 then, else 0 and nothing written. */
int sim_rule_seat_row(int32_t seat, void *dest)
{
    if (!sim_img_race_on() || (uint32_t)seat >= SEATS || sim_g8(SEAT_FLAGS + (uint32_t)seat) == 0)
        return 0;
    uint32_t src = SEAT_ROWS + (uint32_t)seat * SIM_IMG_SEAT_ROW;
    for (uint32_t k = 0; k < SIM_IMG_SEAT_ROW; k += 4u)
        sim_st32((uint8_t *)dest + k, sim_g32(src + k));
    return 1;
}

/* seat_energy (fn_1_26F34 0x27420, the machine r30): a boost frame's energy use. With a game mode (MODES +4) the
 * seat's stat record decides first: its BOOST_ENERGY_BIT set, the mode's value on the stats page. A seat outside the
 * 30 with a mode takes the game's own at once, as the routine branches to its stock path there. */
float sim_rule_seat_energy(uint32_t m, float stock)
{
    if (!sim_img_race_on())
        return stock;
    uint32_t modes = sim_img_modes();
    int32_t seat = seat_of(m);
    if (modes != 0) {
        if (seat < 0)
            return stock;
        uint32_t record = sim_g32(modes + (uint32_t)seat * SIM_IMG_MODE_STAT + SIM_IMG_MODE_STATS);
        if (record & (1u << BOOST_ENERGY_BIT))
            return sim_gf(modes + ((uint32_t)seat << SIM_IMG_MODE_STAT_TWO_SHIFT) + SIM_IMG_MODE_STATS_REACH +
                          BOOST_ENERGY_AT);
    }
    if (seat < 0)
        return stock;
    return sim_gf(SEAT_CONSTANTS + (uint32_t)seat * SIM_IMG_SEAT_CONSTANT + SIM_IMG_SEAT_ENERGY_USE);
}

/* seat_speed_cap (fn_1_294D0 0x29570, the machine r30): the speed cap, a double (`lfd`). */
double sim_rule_seat_speed_cap(void *m, double stock)
{
    if (!sim_img_race_on())
        return stock;
    int32_t seat = seat_of(SIM_A(m));
    if (seat < 0)
        return stock;
    return sim_gd(SEAT_CONSTANTS + (uint32_t)seat * SIM_IMG_SEAT_CONSTANT + SIM_IMG_SEAT_SPEED_CAP);
}

/* ---- the dash plate's and the energy boost's length (sites_dash.py) ---- */

/* fctiwz(A + single(B x D)): B x D by `fmuls` (a float product), A added by the double `fadd`, cut by the game's
 * own `fctiwz` with no rounding to single between (D the machine's +0x234, reloaded as the routine does). */
static int32_t seat_length(uint32_t m, int32_t stock, uint32_t base, uint32_t scale)
{
    if (!sim_img_race_on())
        return stock;
    int32_t seat = seat_of(m);
    if (seat < 0)
        return stock;
    uint32_t c = SEAT_CONSTANTS + (uint32_t)seat * SIM_IMG_SEAT_CONSTANT;
    float product = sim_gf(c + scale) * sim_gf(m + MACHINE_BOOST_DURATION);
    return fctiwz((double)sim_gf(c + base) + (double)product);
}

/* dash_plate (fn_1_26F34 0x271C4): the plate's boost frames, where the game has int(0.5 x single(60 x D)). */
int32_t sim_rule_dash_plate(uint32_t m, int32_t stock)
{
    return seat_length(m, stock, SIM_IMG_SEAT_DASH_BASE, SIM_IMG_SEAT_DASH_SCALE);
}

/* boost_length (fn_1_26F34 0x272D0): the energy boost's frames, where the game has int(single(60 x D)). */
int32_t sim_rule_boost_length(uint32_t m, int32_t stock)
{
    return seat_length(m, stock, SIM_IMG_SEAT_BOOST_BASE, SIM_IMG_SEAT_BOOST_SCALE);
}

/* ---- the seats' custom machines (sites_custom.py) ---- */

/* lookup: in a race, the seat's entry of the race block's table (a host pointer), or 0 for a seat outside the 30 or
 * an entry whose first word is 0 (no custom machine). */
uint8_t *sim_rule_custom_entry(int32_t seat)
{
    if (!sim_img_race_on() || (uint32_t)seat >= SEATS)
        return 0;
    uint32_t entry = CUSTOM_TABLE + (uint32_t)seat * SIM_IMG_CUSTOM_ENTRY;
    return sim_g32(entry) != 0 ? SIM_P(uint8_t, entry) : 0;
}

/* RECORD_OF: the garage record's address made up for the seat's entry (entry - CUSTOM_RECORD), whose +0x81A4,
 * +0x81AC and +0x81B4 are the entry's parts; 0 where lookup finds none. */
void *sim_rule_custom_record(int32_t seat)
{
    uint8_t *entry = sim_rule_custom_entry(seat);
    return entry ? sim_host(SIM_A(entry) - SIM_IMG_CUSTOM_RECORD) : 0;
}
