/* app_solo_machine.c: the player's machine in a Solo mode of the game's own, laid as the game's machine select lays it
 * (app_solo_machine.h; README.md "Custom machines race as themselves").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>

#include "app_rt.h"
#include "app_solo_machine.h"
#include "menu_emblem.h"
#include "sim_facts.h"
#include "sim_image.h"

#define BSS(x) (SIM_MAIN_REL + SIM_REL_BSS + (uint32_t)(x))
#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))
#define MENU BSS(0x8B3A0)             /* the select screens' state: a port's 32 bytes, +0xE its machine word */
#define PROFILE_SIZE 0x81C0u          /* a port's profile: the customize module's garage record */
#define REC_FLAGS 0x0u                /* bit 31 a machine, bit 30 a parts machine */
#define REC_SLOT 0x5u                 /* the select screen's machine slot it came from (fn_10_B2C8's restore) */
#define REC_EMBLEMS 0x7u              /* the emblems' count (0: none, fn_1_82C70) */
#define REC_PARTS_N 0x8u              /* the parts emblems can go on (customize fn_3_4C58: 3 a parts machine) */
#define REC_BASE 0x81A0u              /* a stock machine's id, a parts machine's pilot (customize fn_3_990C) */
#define GARAGE_SLOT 41                /* the select screen's first garage machine (its machine words 41..49) */
#define PORT_MACHINE 0x36             /* the machine word of a port's garage machine (fn_10_B2C8's restore) */
#define PARTS_MACHINE 50              /* a port's parts machine's id in the race (fn_10_D2C): 50 + port */

typedef uint32_t (*fn_r)(void);

static app_solo_build s_build;        /* host memory: the visit's build */
static int s_have;

int app_solo_machine_take(const app_solo_build *b)
{
    if (b->custom ? b->part[0] > 24 || b->part[1] < 25 || b->part[1] > 49 || b->part[2] < 50 || b->part[2] > 74 ||
                        b->pilot > 40
                  : b->machine > 40)
        return -1;
    s_build = *b;
    s_build.colour &= 3u;
    if (s_build.setting > 100)
        s_build.setting = 100;
    s_have = 1;
    return 0;
}

const app_solo_build *app_solo_machine_now(void) { return s_have ? &s_build : NULL; }

uint32_t app_solo_machine_race_id(void) { return s_build.custom ? SIM_IMG_CUSTOM_ID : s_build.machine; }

void app_solo_machine_words(char *out, unsigned n)
{
    const int emblems = emblem_set_used(&s_build.emblems);
    if (s_build.custom)
        snprintf(out, n, "custom: parts %u %u %u, colours %08X %08X %08X, pilot %u, %d emblem(s)", s_build.part[0],
                 s_build.part[1], s_build.part[2], s_build.word[0], s_build.word[1], s_build.word[2], s_build.pilot, emblems);
    else
        snprintf(out, n, "stock %u, colour %u, %d emblem(s)", s_build.machine, s_build.colour, emblems);
}

void app_solo_machine_lay(uint32_t port)
{
    const uint32_t profiles = ((fn_r)sim_fn_host(TEXT(0x36AD0)))();
    const uint32_t m = MENU + 32u * port, rec = profiles + PROFILE_SIZE * port;
    /* the select module's start clears the four (fn_10_3350) */
    for (uint32_t p = 0; p < 4; p++)
        memset(app_g(profiles + PROFILE_SIZE * p), 0, PROFILE_SIZE);
    app_g(MENU + 0x9F + port)[0] = (uint8_t)s_build.setting;
    const int emblems = emblem_set_used(&s_build.emblems);
    if (!s_build.custom && !emblems) {
        /* a stock machine of the machine select's grid: its id and colour, the profile empty */
        app_w16(m + 0xE, (uint16_t)s_build.machine);
        app_g(m + 0x14)[0] = (uint8_t)s_build.colour;
        return;
    }
    /* a garage machine: its record in the port's profile, as the customize module makes one (the parts' entries, id
     * and colour word, from +0x81A4; the emblems' slots from +0x20 and their count at +7: emblem_record_fill, the
     * menu's maker of a garage record for a seat, each slot checked against the machine as the editor keeps them) */
    uint8_t entries[24] = {0};
    for (int k = 0; k < 3; k++) {
        entries[8 * k] = s_build.part[k];
        sim_st32(entries + 8 * k + 4, s_build.word[k]);
    }
    const int parts = s_build.custom != 0;
    const int machine = parts ? PARTS_MACHINE : (int)s_build.machine;
    const int n = emblem_record_fill(rec, machine, parts, parts ? entries : NULL, &s_build.emblems, "the player's");
    /* then as the customize module keeps them (fn_3_990C, fn_3_4C58) and the machine select leaves them (fn_10_B2C8's
     * restore: the record copied in, +5 the select screen's slot, the machine word 0x36 + port) */
    app_g(rec + REC_BASE)[0] = (uint8_t)(parts ? s_build.pilot : s_build.machine);
    app_g(rec + REC_SLOT)[0] = GARAGE_SLOT;
    app_g(rec + REC_PARTS_N)[0] = n > 0 ? (uint8_t)emblem_part_count((int)s_build.machine, parts) : 0;
    app_w16(m + 0xE, (uint16_t)(PORT_MACHINE + port));
    app_g(m + 0x14)[0] = parts ? 0 : (uint8_t)s_build.colour;
    /* the select module's own (fn_10_436C): the profiles are the table the game names a garage machine's pilot from
     * (fn_1_12F10C: archive.c fn_1_12D404, the race's portrait; none, it names Blue Falcon's), and their colours'
     * table (fn_1_12AF7C) */
    ((void (*)(uint32_t))sim_fn_host(TEXT(0x12F10C)))(profiles);
    ((void (*)(void))sim_fn_host(TEXT(0x12AF7C)))();
    char words[160];
    app_solo_machine_words(words, sizeof words);
    app_say("solo: port %u's machine is a garage machine (%s): its record in the profile (flags %08X, slot %u, base %u, "
            "%d emblem(s) set), the machine word 0x%X", port, words, app_r32(rec + REC_FLAGS), app_g(rec + REC_SLOT)[0],
            app_g(rec + REC_BASE)[0], n, app_r16(m + 0xE));
}

uint8_t app_solo_machine_entry(uint32_t port)
{
    const uint32_t m = MENU + 32u * port;
    int16_t machine = (int16_t)app_r16(m + 0xE);
    if (machine > 40) {
        const uint32_t rec = ((fn_r)sim_fn_host(TEXT(0x36AD0)))() + PROFILE_SIZE * port;
        machine = (int16_t)(PARTS_MACHINE + port);
        if (!(app_r32(rec + REC_FLAGS) & 0x40000000u))
            machine = app_g(rec + REC_BASE)[0];
        app_w16(m + 0xE, (uint16_t)machine);
    }
    return (uint8_t)machine;
}

/* seat 0's machine as the race holds it (the machine's id, +6; the race block's player 0, R+0xD4: its parts +0x7C..,
 * pilot +0x80, machine +0x82, from the port's profile: fn_1_3181C) and its car (.bss 0x6D83C, 0x440 each: the machine
 * id +0x328, its emblem shells +0x3A4 (fn_1_82C70: fn_1_7F254), the emblem set-up's result .bss 0x6D854 (fn_1_FD844)) */
void app_solo_machine_log(const char *who)
{
    if (!sim_img_machine_n())
        return;
    const uint32_t m = sim_img_machine(0), pl = BSS(0x3C30) + 0xD4;
    app_say("%s: seat 0's machine: id %d (50 a parts machine of port 0), flags %08X; the race block's player 0: "
            "machine %u, pilot %u, parts %u %u %u, setting %u; the profile's flags %08X", who,
            (int16_t)app_r16(m + 6), app_r32(m), app_g(pl + 0x82)[0], app_g(pl + 0x80)[0], app_g(pl + 0x7C)[0],
            app_g(pl + 0x7D)[0], app_g(pl + 0x7E)[0], app_g(pl + 0x81)[0],
            app_r32(((fn_r)sim_fn_host(TEXT(0x36AD0)))()));
    const uint32_t cars = app_r32(BSS(0x6D83C));
    if (cars)
        app_say("%s: seat 0's car: machine %u, emblem shells %08X, the emblems' set-up %u", who, app_g(cars + 0x328)[0],
                app_r32(cars + 0x3A4), app_g(BSS(0x6D854))[0]);
}
