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
 *   mode_sort_*          the points page's order: award's points into the records (the total and this race's +N),
 *                        the game's sort as a Grand Prix's
 *   mode_gain            fn_1_148444's +N on the points page (its mode 3, two digits: 99 at most): the row's seat's
 *                        points from award, held to 999 as the same drawer holds a Grand Prix page's (p353)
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

/* mode_sort_*: before the game's sort as page 4 opens, every record's +0x4 (the total) and +0x9 (this race's points,
 * the page's +N; entry R+0xA7, the race of the cup: 0 in a race of ours) from award's points (below 0 as 0, above
 * 0xFFFF and 0xFF as the field's end) and the race type set to a Grand Prix's for the call (sim_rule_mode_sort_done
 * puts it back). Both whatever the race left there: the game books a finish (fn_1_2E928) with a race of ours' type (3
 * or 6, not VS's 0) as a Grand Prix's, the cup's points by finishing order into +0x9 and onto +0x4, and the core's end
 * clause (mode.cpp EndClause) writes award's points over them only when the mode ends the race; a race whose racers
 * have all finished ends by itself and kept the cup's points as the +N (modeprop-3, a 30-seat Timed race).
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
    const uint32_t slot = sim_g8(SIM_R + 0xA7u);
    for (uint32_t seat = 0; seat < racers; seat++) {
        const int32_t points = (int32_t)sim_g32(block + SIM_IMG_MODE_POINTS + 4u * seat);
        const uint32_t shown = points < 0 ? 0u : (uint32_t)points;
        const uint32_t record = SIM_R + RECORDS + seat * RECORD;
        sim_s16(record + 4u, (uint16_t)(shown > 0xFFFFu ? 0xFFFFu : shown));
        if (slot < 5u)
            sim_s8(record + 9u + slot, (uint8_t)(shown > 0xFFu ? 0xFFu : shown));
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

/* ---- mode_gain: the points page's +N ----
 * fn_1_148444 draws a row's +N from the row's byte +0x56 (the record's +0x9: one byte), held to 99 on the points page
 * (its mode 3) where its Grand Prix pages (modes 0 and 1) hold it to 999: a winner's 100 (`points_table game`) was
 * drawn +99. On the page a mode wants it is the row's seat's (+0x4C, the record's index: the seat) points from award,
 * the mode's block (the same as mode_sort wrote into +0x9 and the total: the race's points are the whole total), held
 * to 0..999 as the Grand Prix pages': the same drawer, font and place, its digits right-aligned growing left (three:
 * the game's own widest +N, clear of the name). Elsewhere the game's own. */
#define GAIN_MOST 999
static int32_t gain_of(uint32_t block, uint32_t seat)
{
    const int32_t points = (int32_t)sim_g32(block + SIM_IMG_MODE_POINTS + 4u * seat);
    return points < 0 ? 0 : points > GAIN_MOST ? GAIN_MOST : points;
}
int32_t sim_rule_points_gain(const void *row, int32_t stock)
{
    const uint32_t block = sim_img_modes();
    if (!sim_rule_points_page() || block == 0)
        return stock;
    const uint32_t seat = sim_g32(SIM_A(row) + 0x4Cu);
    return seat < 30u ? gain_of(block, seat) : stock;
}

/* ---- the points page as it draws its rows, for the driver's state (app_driver.c): nothing written ----
 * The page is open when the results pages' state (.bss 0x8E51D) and the page shown (.bss 0x8E524) are both 4; it then
 * draws (fn_1_144F40 as fn_1_149F04 calls it, its mode 3) row i from the record of the racer at R+0x1394 + i (the order
 * the sort above left): the place from the record's +0x8, the +N as mode_gain draws it (none for a racer RUNNING,
 * +0xE 0xFF), the total from its +0x4 (fn_1_148950). Every racer's row, the ones
 * the page has not scrolled to included. */
#define PAGES_STATE SIM_BSS(0x8E51D)
#define PAGE_SHOWN SIM_BSS(0x8E524)
#define POINTS_PAGE 4u
#define PAGE_ORDER 0x1394u
int sim_img_points_row(uint32_t row, sim_points_row *out)
{
    const uint32_t block = sim_img_modes();
    if (!sim_rule_points_page() || block == 0 || sim_g8(PAGES_STATE) != POINTS_PAGE || sim_g8(PAGE_SHOWN) != POINTS_PAGE)
        return 0;
    uint32_t racers = sim_g8(SIM_R + 9u);
    if (racers > 30u)
        racers = 30u;
    if (row >= racers)
        return 0;
    const uint32_t seat = sim_g8(SIM_R + PAGE_ORDER + row);
    if (seat >= 30u)
        return 0;
    const uint32_t rec = SIM_R + RECORDS + seat * RECORD, slot = sim_g8(SIM_R + 0xA7u);
    out->seat = (int32_t)seat;
    out->place = (int32_t)sim_g8(rec + 8u) + 1;
    out->gain = slot < 5u && sim_g8(rec + 0xEu + slot) == 0xFFu ? -1 : gain_of(block, seat);
    out->total = (int32_t)sim_g16(rec + 4u);
    out->award = (int32_t)sim_g32(block + SIM_IMG_MODE_POINTS + 4u * seat);
    return 1;
}

/* ---- a racer's lap times in thousandths, for the driver's state (app_driver.c): nothing written ----
 * The game's: the progress record's time records (frames, fraction, minutes u8 +8, seconds u8 +9, thousandths u16
 * +10; fn_1_8A1B4 splits the lap's time, the line's crossing taken within the step), the best at +0x1CC, the lap list
 * from +0x16C on, 0xC each. The mode's: seat.result_time (mode.h RESULT_TIME, the stat record's +0x5C: thousandths + 1).
 * The results list's: the seat's record's time word for the race's slot (minutes << 20 | seconds << 12 | thousandths,
 * as mode.cpp EndClause writes it). */
#define RESULT_TIME 0x5Cu
static int32_t record_ms(uint32_t at)
{
    return (int32_t)(sim_g8(at + 8u) * 60000u + sim_g8(at + 9u) * 1000u + sim_g16(at + 10u));
}
int sim_img_lap_times(uint32_t seat, sim_lap_times *out)
{
    if (!sim_img_race_on() || seat >= 30u || seat >= sim_g8(SIM_R + 9u))
        return 0;
    const uint32_t p = sim_g32(sim_img_machine(seat) + SIM_IMG_MACHINE_PROGRESS);
    if (p == 0)
        return 0;
    out->best = record_ms(p + SIM_IMG_PROGRESS_BEST_LAP);
    for (uint32_t k = 0; k < 8u; k++)
        out->laps[k] = record_ms(p + SIM_IMG_PROGRESS_LAP_TIME + 0xCu * (k + 1u));
    const uint32_t block = sim_img_modes();
    out->given = block == 0 ? -1 : (int32_t)sim_g32(block + SIM_IMG_MODE_STATS + seat * SIM_IMG_MODE_STAT + RESULT_TIME) - 1;
    const uint32_t slot = sim_g8(SIM_R + 0xA7u), rec = SIM_R + RECORDS + seat * RECORD;
    const uint32_t w = slot < 5u ? sim_g32(rec + 0x24u + 4u * slot) : 0;
    out->column = w == 0 ? -1 : (int32_t)((w >> 20 & 0xFFu) * 60000u + (w >> 12 & 0xFFu) * 1000u + (w & 0xFFFu));
    out->row = slot < 5u ? (int32_t)sim_g8(rec + 0xEu + slot) : -1;
    out->order = (int32_t)sim_g8(SIM_R + 0xEu + seat);
    return 1;
}
int32_t sim_img_score_time(void)
{
    const uint32_t score = sim_g32(SIM_IMG_MODE_HUD_SCORE);
    return score != 0 && sim_g32(SIM_IMG_MODE_HUD_SCORE_TIME) != 0 ? (int32_t)(score - 1u) : -1;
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
