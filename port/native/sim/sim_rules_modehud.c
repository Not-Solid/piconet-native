/* sim_rules_modehud.c: the game mode's displays in the race's HUD (port/image/sites_modehud.py; rule-sites-modehud.tsv),
 * each the image's routine at the same place of the game's code, reading the window's words the core's HUD pass wrote
 * at the draw's start (DRAW_ASK 1, app_core.cpp; port/core/src/mode_hud.cpp). Drawing only: nothing a step reads.
 *
 *   mode_spare            fn_1_CA8FC's `bl fn_1_3F1D4`: the followed racer's show_number (its record's number + 1)
 *   mode_objects_of/gone  fn_1_CDC8C's two counts: show_objects's of and of - n
 *   mode_distance_label   fn_1_CDC8C's REST label (0xBA13): not drawn under `distance_label off`
 *   mode_distance_digits  fn_1_CDC8C's digit loop: six digits under `distance_label off`
 *   mode_look             fn_1_84860's `bl fn_1_870BC`: by the seat's look (normal, ghost, invisible, coloured)
 *   hud_lap_*             fn_1_C72D4 and fn_1_C771C: the lap shown never above the race's laps
 *   mode_clock_*          fn_1_CF5B0's ten digit places: y 128 (below the rank) in a race with a mode, not under ax
 *   mode_faces            fn_1_D27B8's entry: the faces board left out (the layout's FACES_HIDDEN, or the mode's FACES)
 *   mode_wrong            fn_1_CD51C's wrong-way test: the sign also made once when WRONG_WAY was asked
 *   mode_beep             fn_1_3A330's end: clock_limit's countdown tick below ten seconds
 *   ax_rank, ax_faces     sites_hudmove.py's: under `hud_layout ax` the AX layout's rank (fn_1_CA690 at 24, 412) and faces rows
 *   mode_banners          the mode point's (sim_rules_mode.c): stock_banner's banner raised, or its sound said, in the step
 *                         (not drawing: the game's own registration, as the image's routine)
 *
 * Each test is the image's: `test` (the window's MODE word, sim_img_race_on), then the block (MODES +4) where the
 * routine reads it, then the window's word. Without them every site is the game's own call.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

#define SEATS_AT 0x6010u          /* mode_hud.h: the display page's seat records, SEAT_DISPLAY bytes each */
#define SEAT_DISPLAY 0x20u
#define NUMBER 4u                 /* a record's show_number + 1 (0: none) */
#define AX_FLAG 4096u             /* MODE_HUD's `hud_layout ax` (sites_hudmove.py AX_FLAG) */
#define NO_BEEPS_FLAG 16384u      /* MODE_HUD's `clock_beeps off` (mode_hud.h NO_CLOCK_BEEPS) */
#define FACES_HIDDEN 2u           /* MODE_HUD_MOVE's bit: the layout hides the faces board (sites_hudmove.py) */
#define WRONG_ASKED (SIM_IMG_MODE_HUD + 0xCu)
#define BYTE_SCALE 0x3B808081u    /* 1 / 255 as the routine loads it */
#define CLOCK_Y 128.0f            /* the clock's digits below the rank (the owner's choice, 2026-10-30) */

extern int16_t camera_get_mode(void);

static uint32_t block(void) { return sim_img_race_on() ? sim_img_modes() : 0u; }

/* ---- mode_spare: the spare-machine icon's value, r3 the racer the HUD follows (fn_1_C72D4 passes camera_get_mode) */
int sim_rule_spare_on(void) { return block() != 0; }

int32_t sim_rule_spare(void)
{
    const uint32_t racer = (uint32_t)(int32_t)camera_get_mode();
    if (racer >= 30u)                                                  /* cmplwi 3, 30; bge: nothing drawn */
        return -1;
    return (int32_t)sim_g32(sim_img_modes() + racer * SEAT_DISPLAY + SEATS_AT + NUMBER) - 1;
}

/* ---- mode_objects_of, mode_objects_gone: the window's two words while its first is not 0 ---- */
int sim_rule_objects_on(void) { return block() != 0 && sim_g32(SIM_IMG_MODE_HUD_OBJECTS) != 0; }

int32_t sim_rule_objects(uint32_t which)
{
    return which == 0 ? (int32_t)sim_g32(SIM_IMG_MODE_HUD_OBJECTS) - 1 : (int32_t)sim_g32(SIM_IMG_MODE_HUD_OBJECTS + 4u);
}

/* ---- mode_distance_label, mode_distance_digits: `distance_label off` ---- */
int sim_rule_no_distance_label(void)
{
    return sim_img_race_on() && (sim_g32(SIM_IMG_MODE_HUD_FLAGS) & SIM_IMG_MODE_NO_DISTANCE_LABEL) != 0;
}

/* ---- mode_look: 0 the game's draw, 1 none here (ghost: the car and its level of detail kept for this frame's ghost
 * task in MODE_HUD_GHOSTS; invisible), 3 the draw between the seat's tint and the tint's reset (rgb the tint) ---- */
int sim_rule_look(const void *car, int32_t detail, float rgb[3])
{
    if (block() == 0)
        return 0;
    /* r29 is the machine (fn_1_84860 0x84890: lwz r29, 0x32C(r25)), the car object's +0x32C: its seat at +4. Until
     * 2026-12-01 this read the car object's own +4, a pad word, so every seat took one look: no seat was ever drawn
     * invisible, as a ghost or coloured natively */
    const uint32_t seat = (uint32_t)(int32_t)sim_img_seat_of(sim_g32(SIM_A(car) + 0x32Cu));   /* lha 11, 4(29); cmplwi 11, 30 */
    if (seat >= 30u)
        return 0;
    switch (sim_g8(SIM_IMG_MODE_HUD_LOOKS + seat)) {
    case 1: {   /* drawn by the ghost task this frame (sim_rules_ghost.c sim_img_ghost_disp) */
        const uint32_t g = SIM_IMG_MODE_HUD_GHOSTS + seat * 8u;
        sim_s32(g, SIM_A(car));                                        /* stw 3, 0(12) */
        sim_s8(g + 4u, (uint8_t)detail);                               /* stb 4, 4(12) */
        return 1;
    }
    case 2:
        return 1;
    case 3: {
        const uint32_t tint = sim_g32(SIM_IMG_MODE_HUD_TINTS + seat * 4u);
        union { uint32_t u; float f; } scale;
        scale.u = BYTE_SCALE;
        /* the byte through the stack's 0x43300000 double less 2^52, then fmuls by 1/255 */
        rgb[0] = (float)(double)(tint >> 24 & 0xFFu) * scale.f;
        rgb[1] = (float)(double)(tint >> 16 & 0xFFu) * scale.f;
        rgb[2] = (float)(double)(tint >> 8 & 0xFFu) * scale.f;
        return 3;
    }
    default:
        return 0;
    }
}

/* ---- hud_lap_*: the lap shown (r5 = P+0x118 + 1), never above the race's laps (r6; 0: as it was) ---- */
int32_t sim_rule_hud_lap(int32_t lap, int32_t laps)
{
    if (!sim_img_race_on() || laps == 0 || lap <= laps)
        return lap;
    return laps;
}

/* ---- mode_clock_*: the digits' y (f2 of fn_1_496FC) ---- */
float sim_rule_clock_y(float y)
{
    if (block() == 0 || (sim_g32(SIM_IMG_MODE_HUD) & AX_FLAG) != 0)
        return y;
    return CLOCK_Y;
}

/* ---- mode_faces: the faces board's task left out this frame (1) ---- */
int sim_rule_faces_off(void)
{
    if ((sim_g32(SIM_IMG_MODE_HUD_MOVE) & FACES_HIDDEN) != 0)         /* tested first, in every start */
        return 1;
    return sim_img_race_on() && sim_g32(SIM_IMG_MODE_HUD_FACES) != 0;
}

/* ---- mode_wrong: WRONG_WAY asked (MODE_HUD +0xC, cleared here): the sign made as when the machine goes the wrong way */
int sim_rule_wrong_asked(void)
{
    if (!sim_img_race_on() || sim_g32(WRONG_ASKED) == 0)
        return 0;
    sim_s32(WRONG_ASKED, 0);
    return 1;
}

/* ---- mode_beep: under clock_limit the countdown's tick (1) when the time left is a whole second below ten; none under
 * `clock_beeps off` (sound only) ---- */
int sim_rule_beep(void)
{
    const uint32_t blk = block();
    if (blk == 0 || (sim_g32(SIM_IMG_MODE_HUD) & NO_BEEPS_FLAG) != 0)
        return 0;
    const int32_t limit = (int32_t)sim_g32(blk + SIM_IMG_MODE_CLOCK);
    if (limit == 0)
        return 0;
    const int32_t clock = (int32_t)sim_g32(SIM_CLOCK);
    if (clock <= 0)
        return 0;
    const int32_t left = limit - clock;
    if (left < 0 || left > 9 * 60)
        return 0;
    return (uint32_t)left / 60u * 60u == (uint32_t)left;
}

/* ---- mode_banners: the banner stock_banner asked at this run for the local seat (sites_modehud.py; called by the mode
 * point after the host's run, sim_rules_mode.c, as sites_mode.py's mode_point does), raised by the game's own
 * registration on port 0's HUD entry (follow.py: port 0's presentation is the local racer's): FINAL_LAP fn_1_15E5E4,
 * BOOST_POWER fn_1_15E540 (each refuses a second time in a race by the entry's bit, cleared first), TIME_BONUS
 * fn_1_15E764, GAP the gap popup fn_1_15E330 with the seat's lap time, WRONG_WAY's voice, TICK the timed race's
 * countdown beep. In the step, as the game raises its own: the registrations' countdowns run in every step
 * (sim_rules_banners.c) and a step run again sends no sound (sim_rules_mute.c), so each is said once. To 0.7.33 the
 * native program had no such routine (only the core's HUD pass's half of GAP and WRONG_WAY: the popup's part shown, the
 * sign started): FINAL_LAP, BOOST_POWER, TIME_BONUS and the gap popup's time were never raised, WRONG_WAY's voice and
 * TICK never said (Knockout's beep each second under DANGER, which 0.6.5 played). The record's byte is the banner + 1
 * (mode_hud.h BANNER; 0: none asked). ---- */
#define BANNER 10u                /* a record's stock_banner + 1 asked at this run */
#define GAP_TIME 24u              /* a record's GAP time, packed as the game's lap words */
#define HUD_ENTRIES 0x8FDA8u      /* main.rel .bss: port 0's HUD entry (+0 the banners raised once) */
#define BANNER_HEAP 0x25B88u      /* main.rel .bss: the banners' heap word */
#define VOICE_WRONG_WAY 0xA9061800u  /* fn_1_A4BC8's */
#define VOICE_TICK 0xA9092700u       /* fn_1_3A330's (mode_beep's) */
extern void fn_1_15E5E4(int32_t index, void *heap);
extern void fn_1_15E540(int32_t index, void *heap);
extern void fn_1_15E764(int32_t index, void *heap);
extern void fn_1_15E330(int32_t index, uint32_t value, void *heap);
extern void fn_1_A2D84(uint32_t);
void sim_rule_mode_banners(void)
{
    const uint32_t blk = sim_img_modes();
    if (blk == 0)
        return;
    const uint32_t seat = sim_img_slot(4u);                            /* SLOT_SEAT: the local seat */
    if (seat >= 30u)
        return;
    const uint32_t rec = blk + SEATS_AT + seat * SEAT_DISPLAY;
    const uint8_t asked = sim_g8(rec + BANNER);
    if (asked == 0 || asked > 6u)
        return;
    const uint32_t entry = SIM_BSS(HUD_ENTRIES);
    void *heap = SIM_P(void, sim_g32(SIM_BSS(BANNER_HEAP)));
    switch (asked) {
    case 1:                                                            /* FINAL_LAP */
        sim_s8(entry, (uint8_t)(sim_g8(entry) & (0xFFu ^ 0x2u)));
        fn_1_15E5E4(0, heap);
        break;
    case 2:                                                            /* BOOST_POWER */
        sim_s8(entry, (uint8_t)(sim_g8(entry) & (0xFFu ^ 0x1u)));
        fn_1_15E540(0, heap);
        break;
    case 3:                                                            /* TIME_BONUS */
        fn_1_15E764(0, heap);
        break;
    case 4:                                                            /* GAP */
        fn_1_15E330(0, sim_g32(rec + GAP_TIME), heap);
        break;
    case 5:                                                            /* WRONG_WAY: its voice */
        fn_1_A2D84(VOICE_WRONG_WAY);
        break;
    default:                                                           /* TICK */
        fn_1_A2D84(VOICE_TICK);
        break;
    }
}

/* ---- ax_rank, ax_faces (sites_hudmove.py): `hud_layout ax`, the window's MODE_HUD bit (tested alone, as the image) */
int sim_rule_ax(void) { return (sim_g32(SIM_IMG_MODE_HUD) & AX_FLAG) != 0; }

/* ---- mode_clock_label: fn_1_CF5B0 0xCF9EC: the TIME label's y store and its draw (`bl fn_1_4F734`) passed over
 * (`@b site + 8`) where the digits moved below the rank: no label there (1) ---- */
int sim_rule_clock_label_off(void)
{
    return block() != 0 && (sim_g32(SIM_IMG_MODE_HUD) & AX_FLAG) == 0;
}
