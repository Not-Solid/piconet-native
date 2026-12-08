/* app_solo_machine.h: the player's machine in a Solo mode of the game's own (Time Attack, Grand Prix), laid as the
 * game's machine select lays it, so a Garage build races as itself: a custom (three parts, their colours, a pilot) and
 * the emblems the build wears (README.md "Time Attack", "Custom machines race as themselves").
 *
 * The game keeps a player's garage machine in the port's profile (fn_1_36AD0() + port * 0x81C0, .bss 0x5480: the
 * customize module's record, 0x81C0 bytes) and the menu state's machine word (.bss 0x8B3A0 + 32 * port + 0xE) above 40.
 * sel.rel's machine select copies the chosen garage record into the profile (fn_10_B2C8's restore: fn_1_36A94, then
 * the profile's +5 the select screen's slot, 41.., and the machine word 0x36 + port); its exit (fn_10_D2C) makes a
 * port's entry machine 50 + port for a parts machine (+0 bit 30) or the record's +0x81A0 for a stock one. The race reads
 * the record by port from there: the parts' models (fn_1_3181C: fn_1_14F38C), stats (fn_1_82EDC: +0x81A4, +0x81AC,
 * +0x81B4), colours (fn_1_151C9C: +0x81A8 + 8k), name, paint, the results' pilot (+0x81A0) and machine (+5), the
 * emblems (fn_1_82C70: +7 their count, the slots from +0x20). Our build is kept here in host memory; at the mode's set-up
 * it is written there in that shape (the game's own structure as its own select screen leaves it) and nowhere else.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SOLO_MACHINE_H
#define APP_SOLO_MACHINE_H
#include <stdint.h>
#include "menu_emblem.h"

typedef struct app_solo_build {
    int custom;            /* 0 a stock machine, 1 a parts machine */
    uint32_t machine;      /* stock: 0-40 */
    uint32_t colour;       /* stock: its colour 0-3 */
    uint8_t part[3];       /* custom: body 0-24, cockpit 25-49, booster 50-74 */
    uint32_t word[3];      /* custom: each part's colour word as the game's garage record holds it (RRGGBB, its slot) */
    uint32_t pilot;        /* custom: 0-40, the stock machine whose pilot drives it */
    uint32_t setting;      /* 0-100, the machine's setting slider */
    emblem_set emblems;    /* the emblems the build wears (none: every slot unused) */
} app_solo_build;

/* the visit's build, kept (copied) until the next; 0, or -1 when it is not one the game can race (a part or pilot out
 * of range) */
int app_solo_machine_take(const app_solo_build *b);
const app_solo_build *app_solo_machine_now(void);
/* the race block's machine word for the title request's line and pipelines: the stock id, or the race's custom id */
uint32_t app_solo_machine_race_id(void);
/* the set-up, after the player's save is the game's data and before fn_1_34E08: the four profiles cleared as the
 * select module clears them at its start (fn_10_3350), then `port`'s player's machine as the machine select leaves it:
 * a stock machine with no emblem its id in the machine word, its colour; a parts machine, or a stock one with emblems,
 * the garage record in the port's profile and the machine word 0x36 + port. The setting slider (+0x9F + port) too */
void app_solo_machine_lay(uint32_t port);
/* a port's entry machine as the select module's exit makes it (fn_10_D2C): the machine word above 40 is the
 * profile's (50 + port for a parts machine, else its +0x81A0), written back to the machine word as it writes it */
uint8_t app_solo_machine_entry(uint32_t port);
/* the log's words for the build ("custom: parts 3 27 61, pilot 12" / "stock 5") */
void app_solo_machine_words(char *out, unsigned n);
/* a log line: seat 0's machine as the race holds it (its id, the race block's player 0, its car), `who` the mode */
void app_solo_machine_log(const char *who);

#endif
