/* sim_rules_ghost.c: `seat.look = ghost` drawn as Time Attack draws its ghosts, and the mode part GHOST_GAP
 * (port/image/sites_ghostdraw.py; rule-sites-ghost.tsv). Drawing and sound only: nothing a step reads is written here
 * (the one game word written, the car object's LOD halfword +0x3BA, is the value fn_1_870BC writes there when it draws
 * the same seat solid: rollback-state.tsv car-presentation).
 *
 *   ghost_make    fn_1_36330's `bl fn_1_E9770` (the race's set-up, r4 the draw tasks' set): after the game's call, under
 *                 the window's GHOST_TASK, one task of ours in that set at GhostDisp's priority 0x1A with its name, as
 *                 fn_1_E9770 makes Time Attack's (0xE98EC to 0xE9904). Every game of the race makes it at the same point
 *                 of the set-up, from the package alone
 *   ghost_disp    that task (bound at SIM_GHOST_DISP_GUEST): each seat mode_look set aside this frame (sim_rules_modehud.c),
 *                 fn_1_EE530's two passes, then GHOST_GAP as fn_1_ED540 0xEDF40 to 0xEE148 draws it
 *   ghost_pilot   fn_1_84860's `bl fn_1_A7854`: no pilot for a seat drawn as a ghost or invisible (Time Attack's draw path
 *                 has none)
 *   ghost_shadow  fn_1_568F8's entry (CarShadowPreRend, +0x48 the machine): no shadow picture for a seat drawn as a ghost
 *   ghost_voice   fn_1_A3D5C's distance test (obj the machine's index): a seat in the window's SILENT mask takes the path
 *                 of a machine out of hearing
 *
 * The two passes (fn_1_EE530, the image's routine read instruction by instruction):
 *   1. depth: the place pushed 0.05 away from the camera, the matrix scaled (d + 0.05) / d, alpha 0.01, the ordinary
 *      blend, through fn_1_875B4 (queued below alpha 1), so that only the front skin shows;
 *   2. visible: alpha min(0.5, 2 x clamp(d2 - 15, 0, 50) / 35) of the squared distance d2 from the camera, times
 *      clock / 60 over the race clock's first 60 frames, the blend fn_80074A60(4, 1), additive, through fn_1_875EC.
 *   A custom machine (car +0x390 bit 0x04000000) draws through fn_1_14E5E4 with the part's record +0x3A0 in both.
 * The tint: the window's word for the seat (MODE_HUD_TINTS, seat.ghost_tint), 0 Time Attack's (1, 1, 0.7).
 * Each seat's draws go out under its machine's body mark (sim_rule_mark_car), so high refresh's pictures between move them
 * with it.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "ppc_ops.h"
#include "ppc_mtx.h"

#define SEATS 30u
#define CAR_MACHINE 0x32Cu        /* the car object's machine block */
#define CAR_LOD 0x3BAu            /* the car object's level of detail (fn_1_870BC writes it) */
#define CAR_FLAGS 0x390u          /* bit 0x04000000: a custom machine */
#define CAR_CUSTOM 0x3A0u         /* a custom machine's part record */
#define CAR_MODELS 0x334u         /* the models by level of detail, 12 bytes each */
#define M_TURN 0x14Cu             /* the machine's matrix: 12 words, its place at +0x158, +0x168, +0x178 */
#define GHOST_PRIORITY 0x1Au      /* GhostDisp's */
#define TASK_NAME SIM_DATA(0x3E358u + 0x2E8u)     /* "GhostDisp", the name fn_1_E9770 gives it */
#define GAP_FORMAT SIM_DATA(0x3E358u + 0x3F8u)    /* fn_1_ED540's "%c%02d<%02d=%03d" */
#define PART_GHOST_GAP 11u        /* sites_hudmove.py PARTS */
#define FADE 60

extern uint32_t fn_1_435C(uint32_t set);
extern int32_t fn_1_3F8C(uint32_t name, uint32_t fn, uint32_t arg, uint32_t priority);
extern uint8_t fn_1_5910(void);
extern void fn_1_681C(uint32_t viewport, uint32_t *out);
extern void fn_1_56298(float, float, float, float);
extern void fn_1_5621C(float, float, float, float);
extern void fn_1_56000(uint8_t, uint8_t, uint8_t);
extern void fn_1_55FF0(float);
extern void fn_1_556B8(void *model);
extern void fn_1_87610(void *object, void *data);
extern void fn_1_875B4(void *car, int car_at, int lod, float alpha);
extern void fn_1_875EC(void *car, void *data, int8_t lod, float alpha);
extern void fn_1_14E5E4(void *record, int16_t lod, float alpha);
extern void fn_80072558(void);
extern void fn_80074A60(uint32_t, uint32_t);
extern void fn_80074A6C(void);
extern void fn_1_49410(void);
extern void fn_1_495FC(void);
extern void fn_1_495C8(uint8_t);
extern void fn_1_494DC(int16_t);
extern void fn_1_495B0(uint32_t);
extern void fn_1_49514(uint32_t *colour);
extern void fn_1_4955C(float, float);
extern float fn_1_51AC0(float);
extern float fn_1_519FC(float);
extern void fn_1_496FC(float, float);
extern void fn_1_4AE0C(const char *format, ...);
extern int sim_rule_mark_car(uint32_t car);
extern void sim_rule_mark_end(void);
extern void sim_rule_hud_push(uint32_t part);
extern void sim_rule_hud_pop(uint32_t part);

/* the image's `test` and the block (MODES +4) where a routine reads it */
static int mode_block(void) { return sim_img_race_on() && sim_img_modes() != 0; }

/* ---- ghost_make: r4 of the game's call (the draw tasks' set) ---- */
void sim_rule_ghost_make(uint32_t set)
{
    if ((sim_g32(SIM_IMG_MODE_HUD_FLAGS) & SIM_IMG_MODE_GHOST_TASK) == 0)
        return;
    const uint32_t before = fn_1_435C(set);
    fn_1_3F8C(TASK_NAME, SIM_GHOST_DISP_GUEST, 0, GHOST_PRIORITY);
    fn_1_435C(before);
}

/* the seat's tint (the window's word, 0 Time Attack's), as fn_1_5621C's four */
static void tint(uint32_t word)
{
    if (word == 0) {
        fn_1_5621C(1.0f, 1.0f, 0.7f, 1.0f);
        return;
    }
    union { uint32_t u; float f; } scale;
    scale.u = 0x3B808081u;           /* BYTE_SCALE, 1 / 255 as the routine loads it; the byte through the double */
    const float k = scale.f;
    fn_1_5621C((float)(double)(word >> 24 & 0xFFu) * k, (float)(double)(word >> 16 & 0xFFu) * k,
               (float)(double)(word >> 8 & 0xFFu) * k, 1.0f);
}

/* the machine at `alpha` (sites_ghostdraw.py draw()): `now` fn_1_875EC, else fn_1_875B4 */
static void draw(uint32_t car, int8_t lod, float alpha, int now)
{
    if (sim_g16(car + CAR_FLAGS) & 0x0400u) {
        const uint32_t record = sim_g32(car + CAR_CUSTOM);
        if (record != 0)
            fn_1_14E5E4(SIM_P(void, record), lod, alpha);
        return;
    }
    fn_1_556B8(SIM_P(void, sim_g32(sim_g32(car + (uint32_t)(int32_t)lod * 12u + CAR_MODELS))));
    ppc_mtx_lbl_8006DAEC();
    fn_1_87610(SIM_P(void, car), SIM_P(void, car));
    if (now)
        fn_1_875EC(SIM_P(void, car), SIM_P(void, car), lod, alpha);
    else
        fn_1_875B4(SIM_P(void, car), (int)car, (int)lod, alpha);
    ppc_mtx_lbl_8006DC20();
}

/* ---- ghost_disp: the task, once a viewport a picture ---- */
static void ghost_seat(uint32_t seat, uint32_t car, int8_t lod)
{
    sim_s16(car + CAR_LOD, (uint16_t)(int16_t)lod);                        /* sth 27, 0x3BA(29) */
    const uint32_t m = sim_g32(car + CAR_MACHINE);
    const uint32_t word = sim_g32(SIM_IMG_MODE_HUD_TINTS + seat * 4u);
    float place[3], turn[12], cam[3], at[3];                               /* the game's bytes (big-endian) */
    sim_stf(&place[0], sim_gf(m + M_TURN + 0xCu));
    sim_stf(&place[1], sim_gf(m + M_TURN + 0x1Cu));
    sim_stf(&place[2], sim_gf(m + M_TURN + 0x2Cu));
    for (uint32_t i = 0; i < 12u; i++)
        sim_st32(&turn[i], sim_g32(m + M_TURN + i * 4u));
    sim_st32(&turn[3], 0);
    sim_st32(&turn[7], 0);
    sim_st32(&turn[11], 0);
    fn_1_56298(0.0f, 0.0f, 0.0f, 0.0f);
    fn_1_5621C(1.0f, 1.0f, 1.0f, 1.0f);
    fn_1_681C(fn_1_5910(), (uint32_t *)cam);
    const float dx = sim_ldf(&place[0]) - sim_ldf(&cam[0]);
    const float dy = sim_ldf(&place[1]) - sim_ldf(&cam[1]);
    const float dz = sim_ldf(&place[2]) - sim_ldf(&cam[2]);
    sim_stf(&at[0], dx);
    sim_stf(&at[1], dy);
    sim_stf(&at[2], dz);
    const float d2 = ppc_fmadds(dz, dz, ppc_fmadds(dy, dy, dx * dx));     /* fmuls, fmadds, fmadds */
    const float d = ppc_mtx_lbl_8006D0B4(d2);
    ppc_mtx_lbl_8006D668(at);
    for (int i = 0; i < 3; i++)
        sim_stf(&at[i], sim_ldf(&at[i]) * 0.05f + sim_ldf(&place[i]));
    fn_1_56000(1, 3, 1);
    /* 1. the depth pass */
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006E0A4(at);
    ppc_mtx_lbl_8006DFC4(turn);
    ppc_mtx_lbl_8006E14C((0.05f + d) / d);
    fn_80072558();
    fn_1_55FF0(0.01f);
    tint(word);
    draw(car, lod, 0.01f, 0);
    fn_1_5621C(0.0f, 0.0f, 0.0f, 0.0f);
    fn_1_56000(1, 3, 1);
    /* 2. the visible pass */
    float x = d2 - 15.0f;
    if (!(x >= 0.0f))
        x = 0.0f;
    if (x > 50.0f)
        x = 50.0f;
    float alpha = x / 35.0f * 2.0f;
    if (alpha > 0.5f)
        alpha = 0.5f;
    int32_t clock = (int32_t)sim_g32(SIM_CLOCK);
    if (clock < FADE) {
        if (clock < 0)
            clock = 0;
        alpha *= (float)clock / 60.0f;
    }
    ppc_mtx_lbl_8006DCA4();
    ppc_mtx_lbl_8006E0A4(place);
    ppc_mtx_lbl_8006DFC4(turn);
    fn_80072558();
    fn_80074A60(4, 1);
    tint(word);
    draw(car, lod, alpha, 1);
    fn_80074A6C();
    fn_1_5621C(1.0f, 1.0f, 1.0f, 1.0f);
    fn_1_56000(1, 3, 1);
}

void sim_img_ghost_disp(void *arg)
{
    (void)arg;
    for (uint32_t seat = 0; seat < SEATS; seat++) {
        const uint32_t g = SIM_IMG_MODE_HUD_GHOSTS + seat * 8u;
        const uint32_t car = sim_g32(g);
        if (car == 0)
            continue;
        sim_s32(g, 0);
        const int pushed = sim_rule_mark_car(car);
        ghost_seat(seat, car, (int8_t)sim_g8(g + 4u));
        if (pushed)
            sim_rule_mark_end();
    }
    /* GHOST_GAP (the window's +0xD0: its colour, 0 not drawn; its sign, minutes, seconds, thousandths) */
    const uint32_t gap = SIM_IMG_MODE_HUD_GAP;
    if (sim_g32(gap) == 0)
        return;
    sim_rule_hud_push(PART_GHOST_GAP);
    fn_1_49410();
    fn_1_495FC();
    fn_1_495C8(2);
    fn_1_494DC(0xA);
    fn_1_495B0(0x80000000u);
    uint32_t colour;
    sim_st32(&colour, sim_g32(gap));
    fn_1_49514(&colour);
    fn_1_4955C(0.5f, 0.5f);
    const float y = fn_1_51AC0(270.0f);
    const float x = fn_1_519FC(617.0f);
    fn_1_496FC(x, y);
    fn_1_4AE0C(SIM_P(const char, GAP_FORMAT), (int)sim_g32(gap + 4u), (int)sim_g32(gap + 8u), (int)sim_g32(gap + 0xCu),
               (int)sim_g32(gap + 0x10u));
    sim_rule_hud_pop(PART_GHOST_GAP);
}

/* ---- ghost_pilot: 1 no pilot (the seat drawn as a ghost or invisible) ---- */
int sim_rule_ghost_pilot(const void *car)
{
    if (!mode_block())
        return 0;
    const uint32_t seat = (uint32_t)(int32_t)sim_img_seat_of(sim_g32(SIM_A(car) + CAR_MACHINE));   /* lha 11, 4(29): r29 the machine */
    if (seat >= SEATS)
        return 0;
    const uint8_t look = sim_g8(SIM_IMG_MODE_HUD_LOOKS + seat);
    return look == 1 || look == 2;
}

/* ---- ghost_shadow: 1 no shadow picture (the record's machine +0x48 drawn as a ghost) ---- */
int sim_rule_ghost_shadow(const void *record)
{
    if (!mode_block())
        return 0;
    const uint32_t machine = sim_g32(SIM_A(record) + 0x48u);
    if (machine == 0)
        return 0;
    const uint32_t seat = (uint32_t)(int32_t)sim_img_seat_of(machine);
    if (seat >= SEATS)
        return 0;
    return sim_g8(SIM_IMG_MODE_HUD_LOOKS + seat) == 1;
}

/* ---- ghost_burner (native, no recomp row): 1 the burner's flames not drawn (its machine drawn invisible).
 * The burner is its own task's deferred draw (fn_1_98F28), not CarDisp's, so look 2 left a seat's flames
 * on: before GO the 29 invisible seats on slot 0's spot added up to one white blob over the own machine.
 * Drawing only: the callback returns before it draws; nothing the step reads is written. ---- */
int sim_rule_ghost_burner(const void *machine)
{
    if (!mode_block() || !machine)
        return 0;
    const uint32_t seat = (uint32_t)(int32_t)sim_img_seat_of(SIM_A(machine));
    if (seat >= SEATS)
        return 0;
    return sim_g8(SIM_IMG_MODE_HUD_LOOKS + seat) == 2;
}

/* ---- ghost_voice: 1 the machine (its index, the routine's obj) is not heard ---- */
int sim_rule_ghost_silent(const void *obj)
{
    if (!sim_img_race_on())
        return 0;
    return (sim_srw(sim_g32(SIM_IMG_MODE_HUD_SILENT), SIM_A(obj)) & 1u) != 0;
}
