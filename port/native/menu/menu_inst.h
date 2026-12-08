/* menu_inst.h: handles with owners (app/README-instances.md, "Handles with owners").
 *
 * Every guest address the menu keeps across frames is a handle: the address, the instance it belongs to (a race, or
 * the Garage: app_races.c gives each an id never reused in the process) and that instance's epoch (moved on at each
 * reset of its memory in place: app_fresh_put_game). A guest address means the same place in every arena, so a stale
 * one never faults: it reads or frees another race's bytes without an error. A handle used while another instance
 * runs, or after its owner died or was reset, is refused: one log line every time (APP_INST_STRICT=1: the program
 * stops with it, app_fail), and the caller does not go on, so a refused free never reaches the game's free.
 * Owner 0 is the process (the menu's own blocks: pres_take, the menu zone): never refused.
 * Without the app (gfxrun: one arena, no races) every handle is the one instance's and always good.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_INST_H
#define MENU_INST_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { INST_KIND_RACE, INST_KIND_GARAGE };   /* what an instance is (app_races.h app_inst_kind: the same numbers) */

typedef struct inst_ref {
    uint32_t guest;    /* 0: none */
    uint16_t owner;    /* the instance's id, 0 the process */
    uint16_t epoch;
} inst_ref;

inst_ref inst_ref_here(uint32_t guest);        /* owned by the running instance, at its epoch */
inst_ref inst_ref_process(uint32_t guest);     /* the process's */
int inst_ref_live(inst_ref r);                 /* its owner exists and its epoch is current (the process: always) */
int inst_ref_mine(inst_ref r);                 /* ... and it is the running instance (no log) */
/* r may be used now (its owner runs, at its epoch): 1; else one line naming `what` and `where`, and 0 (r.guest 0: 0,
 * no line) */
int inst_ref_ok_at(inst_ref r, const char *what, const char *where);
void *inst_ref_host_at(inst_ref r, const char *what, const char *where);   /* sim_host(r.guest), or NULL refused */
/* r's bytes may be read now (drawn): r may be used (above), or its owner is the Garage's instance, alive at its epoch
 * (its models lie in the shared part: any race may draw them; their bookkeeping stays the Garage's) */
int inst_ref_see_at(inst_ref r, const char *what, const char *where);
int inst_ref_garage(inst_ref r);               /* owned by the Garage's instance */
/* the running instance's name for log lines ("race #4", "garage #2") */
const char *inst_now_name(char *out, unsigned n);

#define INST_STR2(x) #x
#define INST_STR(x) INST_STR2(x)
#define INST_OK(r, what) inst_ref_ok_at((r), (what), __FILE__ ":" INST_STR(__LINE__))
#define INST_HOST(r, what) inst_ref_host_at((r), (what), __FILE__ ":" INST_STR(__LINE__))
#define INST_SEE(r, what) inst_ref_see_at((r), (what), __FILE__ ":" INST_STR(__LINE__))

#ifdef __cplusplus
}
#endif
#endif
