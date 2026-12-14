/* sim_rules_hud.c: the classic HUD's moves (port/image/sites_hudmove.py; rule-sites-hudmove.tsv), the C of its
 * routines at the same places of the game's code. The drawing only: every HUD picture and glyph is a packet queued by
 * fn_1_4F734 and drawn later in the frame by fn_1_4FD64; the sites tell the host which part is drawing while packets
 * are queued, and at the queue's draw the host (the core's hud_move.cpp, through HudMoveCall) rewrites the queued
 * packets of each part it has a move for. Nothing a step reads.
 *
 *   hm_* (27 wraps)     each part's call between the host's PUSH and POP
 *   hs_* (14)           a story block's viewport call (fn_1_5910) after the host's SET: the packets from here on
 *   hm_sprite           a pool sprite's packet: SPRITE (the host names the part by the sprite's step) and POP
 *   hm_flush            fn_1_4FD64's entry: FLUSH
 *
 * With the window's word MODE_HUD_MOVE 0 (no layout: every start but one with a layout or a mode's hud_move) each is
 * the game's call alone, as the image's routines are after their one load and test.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

/* the host's HUD point (sites_hudmove.py's host_hud), set by the program when the core is linked (app_core.cpp:
 * fzgx::HudMoveCall); none (the sim's own tools): no moves */
void (*sim_host_hud)(uint32_t op, uint32_t arg);

enum { HUD_PUSH = 1, HUD_POP = 2, HUD_SET = 3, HUD_SPRITE = 4, HUD_FLUSH = 5 };

static int hud_on(void) { return sim_host_hud && sim_g32(SIM_IMG_MODE_HUD_MOVE) != 0; }

void sim_rule_hud_push(uint32_t part)
{
    if (hud_on())
        sim_host_hud(HUD_PUSH, part);
}

void sim_rule_hud_pop(uint32_t part)
{
    if (hud_on())
        sim_host_hud(HUD_POP, part);
}

void sim_rule_hud_set(uint32_t part)
{
    if (hud_on())
        sim_host_hud(HUD_SET, part);
}

/* a story block's mask test (rule-sites-hudmove.tsv, FLAGS[fn_1_5910()] in fn_1_CDC8C and fn_1_CEB38): the part set
 * as sim_rule_hud_set, then the viewport index the test reads. A plain call in the subscript, so that the memory pass
 * reads the mask word as the console's (big-endian) */
extern uint8_t fn_1_5910(void);
uint8_t sim_rule_hud_at(uint32_t part)
{
    sim_rule_hud_set(part);
    return fn_1_5910();
}

/* r30 of fn_1_4DEC0: the pool sprite whose packet is queued (its guest address) */
void sim_rule_hud_sprite(const void *sprite)
{
    if (hud_on())
        sim_host_hud(HUD_SPRITE, SIM_A(sprite));
}

void sim_rule_hud_flush(void)
{
    if (hud_on())
        sim_host_hud(HUD_FLUSH, 0);
}

/* ============================================================================================================
 * race_time_score (sites_hudmove.py): after the race time's call (fn_1_CBC24, the wraps at 0xC73D8 and 0xC7820), in
 * a race with a mode and the HUD on (viewport 0's part mask), the mode's SCORE and TEXT (mode_hud.h WINDOW_SCORE,
 * WINDOW_TEXT), each between the host's PUSH and POP of its part. The image's routine read in order: the race time's
 * packet template, the label's letters cut from the HUD label pictures (or the text drawer for a letter they have
 * not got), the digits with their shadows, then the text at its home in the centre Wide Screen group.
 * ============================================================================================================ */
extern void fn_1_51E60(void *packet);
extern void fn_1_49410(void);
extern void fn_1_494DC(int16_t font);
extern void fn_1_4962C(void);
extern void fn_1_495C8(uint8_t align);
extern void fn_1_49514(uint32_t *colour);
extern void fn_1_4955C(float sx, float sy);
extern void fn_1_496FC(float x, float y);
extern void fn_1_4A0D8(const uint8_t *s);
extern uint8_t fn_1_58C4(void);     /* a u8 (alloc.c): read as a u32, Linux took eax's upper bits (research/unprototyped-calls.md B5) */
extern void fn_1_52070(int32_t anchor);
extern void fn_1_52088(void);

enum { PART_SCORE = 25, PART_TEXT = 26 };
#define HUD_PARTS SIM_DATA(0x3D544)                    /* viewport 0's HUD part mask (port/facts/game.tsv HUD_PARTS) */
#define SCORE_TEMPLATE SIM_RODATA(0x26F8)              /* the race time's packet, 22 words */
#define SCORE_DIGITS SIM_RODATA(0x5E98)                /* its digit pictures, 0x9440 to 0x9449 */
#define SCORE_SHADOW_DZ SIM_RODATA(0x5DC8)             /* the shadow's z step */
#define SCORE_SHADOW 0x9430u
#define PK_IMAGE 0x0u
#define PK_X 0x4u
#define PK_Y 0x8u
#define PK_Z 0xCu
#define PK_SCALE_X 0x10u
#define PK_U0 0x18u
#define PK_U1 0x20u
#define LABEL_NO_PICTURE 15u

/* the letters' table (sites_hudmove.py label_table): the character, the picture (0x9400 + n), x0, x1, the width */
static const uint32_t s_letters[] = {
#define L(c, pic, x0, x1, w) ((uint32_t)(c) << 24 | (uint32_t)(pic) << 20 | (uint32_t)(x0) << 14 | (uint32_t)(x1) << 8 | (w))
    (uint32_t)' ' << 24 | LABEL_NO_PICTURE << 20 | 4u << 8 | 1u,
    L('.', 5, 24, 28, 28), L('A', 3, 8, 17, 36), L('D', 4, 8, 17, 20), L('E', 0, 0, 7, 48), L('G', 0, 30, 38, 48),
    L('H', 9, 8, 17, 20), L('I', 10, 8, 13, 32), L('L', 2, 0, 7, 24), L('M', 3, 17, 26, 36), L('N', 0, 7, 15, 48),
    L('O', 5, 8, 17, 28), L('P', 5, 0, 8, 28), L('R', 0, 22, 30, 48), L('S', 5, 17, 24, 28), L('T', 10, 0, 8, 32),
    L('Y', 0, 38, 47, 48), 0u
#undef L
};

static uint32_t letter(uint8_t c)
{
    for (const uint32_t *e = s_letters; *e != 0; e++)
        if ((*e >> 24) == c)
            return *e;
    return 0;
}

static float bits_f(uint32_t u) { float f; __builtin_memcpy(&f, &u, 4); return f; }

void sim_rule_race_time_score(void)
{
    if (!sim_img_race_on() || sim_img_modes() == 0 || sim_g32(HUD_PARTS) == 0)
        return;
    const uint32_t score = sim_g32(SIM_IMG_MODE_HUD_SCORE);
    if (score != 0) {
        uint32_t n = score - 1;
        sim_rule_hud_push(PART_SCORE);
        uint8_t pk[88];
        for (uint32_t i = 0; i < 88; i += 4)
            sim_st32(pk + i, sim_g32(SCORE_TEMPLATE + i));
        const uint32_t label = sim_g32(SIM_IMG_MODE_HUD_SCORE_LABEL);
        static const uint8_t none[1] = {0};
        const uint8_t *s = label != 0 ? SIM_P(const uint8_t, label) : none;   /* (the core always writes one) */
        uint32_t len = 0;
        int all = 1;
        for (; s[len] != 0; len++)
            if (letter(s[len]) == 0) {
                all = 0;
                break;
            }
        if (all) {
            float x = 615.0f;                                         /* SCORE_LABEL_RIGHT: right to left */
            sim_stf(pk + PK_Y, 67.0f);                                /* SCORE_LABEL_Y */
            for (uint32_t i = len; i-- > 0;) {
                const uint32_t e = letter(s[i]);
                const float x0 = (float)(e >> 14 & 63u), x1 = (float)(e >> 8 & 63u);
                const float wide = x1 - x0;
                x -= wide;
                if ((e >> 20 & 15u) == LABEL_NO_PICTURE)
                    continue;
                sim_st32(pk + PK_IMAGE, 0x9400u | (e >> 20 & 15u));
                sim_stf(pk + PK_X, x);
                const float w = (float)(e & 0xFFu);
                const float u0 = x0 / w, sx = wide / w;
                sim_stf(pk + PK_U0, u0);
                sim_stf(pk + PK_SCALE_X, sx);
                sim_stf(pk + PK_U1, u0 + sx);
                fn_1_51E60(pk);
            }
        } else {
            /* the text drawer (fn_1_4A0D8) in the window's font, the HUD labels' cyan, two thirds of the size, its
             * right edge at 615 */
            fn_1_49410();
            fn_1_494DC((int16_t)sim_g32(SIM_IMG_MODE_HUD_SCORE_FONT));
            fn_1_4962C();
            fn_1_495C8(2);
            uint32_t colour;
            sim_st32(&colour, 0x00FFFFFFu);
            fn_1_49514(&colour);
            const float third2 = bits_f(0x3F2AAAABu);                  /* 2.0 / 3.0 as a binary32 */
            fn_1_4955C(third2, third2);
            fn_1_496FC(615.0f, 67.0f);
            fn_1_4A0D8(s);
        }
        if (sim_g32(SIM_IMG_MODE_HUD_SCORE_TIME) != 0) {
            /* show_time (api 0.7.60): the number is a time in thousandths, drawn as the race time's call draws its time
             * (fn_1_CBC24 at x 444, y 67 + 14): a fresh packet of its template; two digits of minutes, the ' picture,
             * two of seconds, the " picture, three of thousandths, at its places from x 444 to 596; each over its shadow
             * (0x9430 a digit's, 0x942F a mark's), the depth stepping on by the shadow's z step at each shadow as it does */
            static const uint8_t at[9] = {0, 22, 44, 54, 78, 98, 108, 130, 152};
            const uint32_t minutes = n / 60000u, seconds = n / 1000u % 60u, thousandths = n % 1000u;
            const uint32_t shown[9] = {minutes / 10u % 10u, minutes % 10u, 10u, seconds / 10u % 10u, seconds % 10u, 11u,
                                       thousandths / 100u % 10u, thousandths / 10u % 10u, thousandths % 10u};
            for (uint32_t i = 0; i < 88; i += 4)
                sim_st32(pk + i, sim_g32(SCORE_TEMPLATE + i));
            sim_stf(pk + PK_Y, 81.0f);
            const float dz = sim_gf(SCORE_SHADOW_DZ);
            for (uint32_t k = 0; k < 9; k++) {
                const uint32_t d = shown[k];
                sim_st32(pk + PK_IMAGE, d == 10u ? 0x943Eu : d == 11u ? 0x943Fu : sim_g32(SCORE_DIGITS + d * 4u));
                sim_stf(pk + PK_X, 444.0f + (float)at[k]);
                fn_1_51E60(pk);
                sim_st32(pk + PK_IMAGE, d >= 10u ? 0x942Fu : SCORE_SHADOW);
                sim_stf(pk + PK_Z, sim_ldf(pk + PK_Z) + dz);
                fn_1_51E60(pk);
            }
            sim_rule_hud_pop(PART_SCORE);
            goto score_done;
        }
        /* the digits: the race time's pictures over their shadows, right-aligned at x 596, 22 a digit */
        sim_st32(pk + PK_U0, 0);
        sim_stf(pk + PK_U1, 1.0f);
        sim_stf(pk + PK_SCALE_X, 1.0f);
        sim_stf(pk + PK_Y, 81.0f);
        const float dz = sim_gf(SCORE_SHADOW_DZ);
        float x = 596.0f;
        do {
            const uint32_t next = n / 10u;
            sim_st32(pk + PK_IMAGE, sim_g32(SCORE_DIGITS + (n - next * 10u) * 4u));
            sim_stf(pk + PK_X, x);
            fn_1_51E60(pk);
            sim_st32(pk + PK_IMAGE, SCORE_SHADOW);
            const float z = sim_ldf(pk + PK_Z);
            sim_stf(pk + PK_Z, z + dz);
            fn_1_51E60(pk);
            sim_stf(pk + PK_Z, z);
            x -= 22.0f;
            n = next;
        } while (n != 0);
        sim_rule_hud_pop(PART_SCORE);
    }
score_done:;
    const uint32_t text = sim_g32(SIM_IMG_MODE_HUD_TEXT);
    if (text == 0)
        return;
    sim_rule_hud_push(PART_TEXT);
    const uint32_t views = fn_1_58C4();
    if (views == 1) {
        fn_1_52088();
        fn_1_52070(0x140);                                            /* the centre group */
    }
    fn_1_49410();
    fn_1_494DC((int16_t)sim_g32(SIM_IMG_MODE_HUD_TEXT_FONT));
    fn_1_4962C();
    uint32_t white;
    sim_st32(&white, 0xFFFFFFFFu);
    fn_1_49514(&white);
    fn_1_495C8(9);                                                    /* centred on the point */
    fn_1_496FC(320.0f, 116.0f);
    fn_1_4A0D8(SIM_P(const uint8_t, text));
    if (views == 1) {
        fn_1_52088();
        fn_1_52070(0x220);                                            /* the right group back */
    }
    sim_rule_hud_pop(PART_TEXT);
}
