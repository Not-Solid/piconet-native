/* sim_rules_results.c: the game mode's results pages (port/image/sites_modehud.py; rule-sites-results.tsv), each the
 * image's routine at the same place of the game's code, reading the window's words the core's boot wrote (boot.cpp:
 * MODE_HUD flags, the results title and heading). Drawing and the results pages' own state only: nothing a step reads.
 *
 *   mode_heading         fn_1_1461C8's times-list string (PRACTICE): the window's heading (results_heading, or RESULTS)
 *   mode_title           fn_1_1461C8's VS TOTAL RANKING: the window's title, when there is one
 *   mode_points          fn_1_14A328's rule 0x04000000 read as clear while the mode needs its points page
 *   mode_points_free     fn_1_14A328's race type switch: `laps unlimited` (type 3) to VS RESULTS as type 6
 *   mode_only            fn_1_14A328's first page's A as pressed under `results points`
 *   mode_rows_*          the points page's rows: R+0x9 (the racers) where the pages read R+0x8 for page 4 (29 sites)
 *   mode_sort_*          the points page's order: award's points into the records, the game's sort as a Grand Prix's
 *   mode_results_skip/quiet/back   `results_times off`: VS RESULTS passed over, without its sound, B not back to it
 *   tag_cell, tag_cpu    the row's tag: the local seat's row P1; a row with a player's name no CPU tag
 *   mode_card            fn_1_1424E8's mode label on the result card: VS BATTLE for PRACTICE in a race that is not a
 *                        practice (MODE_VERSUS_WORDS, the core's); native only. The times page's heading for such a race
 *                        is mode_heading's (the core writes VS RESULTS into the window's heading when there is no mode)
 *
 * Each test is the image's: `test` (the window's MODE word, sim_img_race_on), then the window's word.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

#define RECORDS 0xD4u          /* R's results records, one a seat, RECORD bytes each */
#define RECORD 0xA0u

static uint32_t flags(void) { return sim_img_race_on() ? sim_g32(SIM_IMG_MODE_HUD_FLAGS) : 0u; }

/* ---- mode_heading, mode_title: the window's string, NUL-terminated, when its first byte is not 0 ---- */
const char *sim_rule_mode_heading(const char *stock)
{
    return sim_img_race_on() && sim_g8(SIM_IMG_MODE_HUD_HEADING) != 0 ? (const char *)sim_host(SIM_IMG_MODE_HUD_HEADING)
                                                                         : stock;
}
const char *sim_rule_mode_title(const char *stock)
{
    return sim_img_race_on() && sim_g8(SIM_IMG_MODE_HUD_TITLE) != 0 ? (const char *)sim_host(SIM_IMG_MODE_HUD_TITLE)
                                                                       : stock;
}

/* ---- mode_points: the points page wanted (award, results_title) ---- */
int sim_rule_points_page(void) { return (flags() & SIM_IMG_MODE_POINTS_PAGE) != 0; }

/* mode_points_free: the race type as the first page's switch reads it; a type with no page of its own (3, 4, 5, 7
 * and on: the switch's "leave") is VS RESULTS's (6) in a race of ours. Reached only with the rule read as clear,
 * which only mode_points does. */
int32_t sim_rule_points_free(int32_t type)
{
    return sim_img_race_on() && type > 2 && type != 6 ? 6 : type;
}

/* mode_only: `results points`, the first page's A as pressed */
int sim_rule_points_only(void) { return (flags() & SIM_IMG_MODE_POINTS_ONLY) != 0; }

/* mode_rows_*: R+0x9 (the racers) for R+0x8 (the race's players) while the points page is wanted */
uint32_t sim_rule_ranking_count(uint32_t stock) { return sim_rule_points_page() ? sim_g8(SIM_R + 9u) : stock; }

/* mode_sort_*: before the game's sort as page 4 opens, every record's +0x4 from award's points (below 0 as 0, above
 * 0xFFFF as 0xFFFF) and the race type set to a Grand Prix's for the call (sim_rule_mode_sort_done puts it back).
 * Gives the type to put back, or -1 when the sort is the game's own. */
int32_t sim_rule_mode_sort(void)
{
    if (!sim_rule_points_page())
        return -1;
    const uint32_t block = sim_img_modes();
    if (block == 0)
        return -1;
    uint32_t racers = sim_g8(SIM_R + 9u);
    if (racers > 30u)
        racers = 30u;
    for (uint32_t seat = 0; seat < racers; seat++) {
        int32_t points = (int32_t)sim_g32(block + SIM_IMG_MODE_POINTS + 4u * seat);
        if (points < 0)
            points = 0;
        if ((uint32_t)points > 0xFFFFu)
            points = -1;
        sim_s16(SIM_R + RECORDS + seat * RECORD + 4u, (uint16_t)points);
    }
    const int32_t type = sim_g8(SIM_RACE_TYPE);
    sim_s8(SIM_RACE_TYPE, 1);
    return type;
}
void sim_rule_mode_sort_done(int32_t type)
{
    if (type >= 0)
        sim_s8(SIM_RACE_TYPE, (uint8_t)type);
}

/* ---- `results_times off`: VS RESULTS passed over ---- */
int sim_rule_results_skip(void) { return (flags() & SIM_IMG_MODE_NO_RESULTS_TIMES) != 0; }

/* ---- mode_card: the result card's mode label (bmp_resgc's label strip, rows 0-4 the cups, 5 VS BATTLE, 6 TIME ATTACK,
 * 7 PRACTICE): row 7 is the race type's default (3, free run, every race of ours), so a race that is not a practice
 * takes the game's versus row ---- */
int32_t sim_rule_mode_card(int32_t row)
{
    return row == 7 && (flags() & SIM_IMG_MODE_VERSUS_WORDS) != 0 ? 5 : row;
}

/* ---- tag_cell: the P tag's cell is P1's for the lit row (follow.py's row_4 lights the local seat's) ---- */
int32_t sim_rule_tag_cell(int32_t racer) { return sim_img_race_on() ? 0 : racer; }

/* tag_cpu: a row whose racer has a player's name (memmap.NAMES) draws no CPU tag */
int sim_rule_tag_named(int32_t racer)
{
    return sim_img_race_on() && sim_g8(SIM_IMG_NAMES + (uint32_t)racer * SIM_IMG_NAME_SIZE) != 0;
}
