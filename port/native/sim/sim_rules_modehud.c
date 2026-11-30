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
 *
 * Each test is the image's: `test` (the window's MODE word, sim_img_race_on), then the block (MODES +4) where the
 * routine reads it, then the window's word. Without them every site is the game's own call.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim_image.h"

#define SEATS_AT 0x6010u          /* mode_hud.h: the display page's seat records, SEAT_DISPLAY bytes each */
#define SEAT_DISPLAY 0x20u
#define NUMBER 4u                 /* a record's show_number + 1 (0: none) */
#define AX_FLAG 4096u             /* MODE_HUD's `hud_layout ax` (sites_hudmove.py AX_FLAG) */
#define FACES_HIDDEN 2u           /* MODE_HUD_MOVE's bit: the layout hides the faces board (sites_hudmove.py) */
#define WRONG_ASKED (SIM_IMG_MODE_HUD + 0xCu)
#define BYTE_SCALE 0x3B808081u    /* 1 / 255 as the routine loads it */
#define CLOCK_Y 128.0f            /* the clock's digits below the rank (the owner's choice, 2026-10-30) */
#define SIM_GHOST_TASK 0      /* 1 once sites_ghostdraw.py's ghost task is native (mode_look's ghost case) */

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
    const uint32_t seat = (uint32_t)(int32_t)sim_img_seat_of(SIM_A(car));   /* lha 11, 4(29); cmplwi 11, 30 */
    if (seat >= 30u)
        return 0;
    switch (sim_g8(SIM_IMG_MODE_HUD_LOOKS + seat)) {
    case 1:
#if SIM_GHOST_TASK
    {
        const uint32_t g = SIM_IMG_MODE_HUD_GHOSTS + seat * 8u;
        sim_s32(g, SIM_A(car));                                        /* stw 3, 0(12) */
        sim_s8(g + 4u, (uint8_t)detail);                               /* stb 4, 4(12) */
        return 1;
    }
#else
        /* the ghost task (sites_ghostdraw.py: ghost_make, ghost_disp's two passes) is not native yet: a ghost set
         * aside here would never be drawn, so until it is the seat is drawn as the game draws it */
        (void)detail;
        return 0;
#endif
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

/* ---- mode_beep: under clock_limit the countdown's tick (1) when the time left is a whole second below ten ---- */
int sim_rule_beep(void)
{
    const uint32_t blk = block();
    if (blk == 0)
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

/* ---- ax_rank, ax_faces (sites_hudmove.py): `hud_layout ax`, the window's MODE_HUD bit (tested alone, as the image) */
int sim_rule_ax(void) { return (sim_g32(SIM_IMG_MODE_HUD) & AX_FLAG) != 0; }

/* ---- mode_clock_label: fn_1_CF5B0 0xCF9EC: the TIME label's y store and its draw (`bl fn_1_4F734`) passed over
 * (`@b site + 8`) where the digits moved below the rank: no label there (1) ---- */
int sim_rule_clock_label_off(void)
{
    return block() != 0 && (sim_g32(SIM_IMG_MODE_HUD) & AX_FLAG) == 0;
}
