/* sim_image.c: the image's routines that are entered through a pointer in the arena, bound to their C (sim_image.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"
#include "sim_demo.h"

void (*sim_host_mode)(void);

typedef struct {
    const char *name;
    sim_fn_any fn;
    uint32_t guest;  /* the address the arena's image has it at; 0 until bound */
} routine;

static routine s_routines[] = {
    {"seat_routine", (sim_fn_any)sim_img_seat_routine, 0},
    {"rank_refs", (sim_fn_any)sim_img_rank_refs, 0},
    {"race_over", (sim_fn_any)sim_img_race_over, 0},
    {"demo_rule", (sim_fn_any)sim_demo_rule, 0},   /* the native program's (sim_demo.h), not the image's */
    {"demo_rules", (sim_fn_any)sim_demo_rules, 0},
    {"ghost_disp", (sim_fn_any)sim_img_ghost_disp, 0},   /* the native program's key (SIM_GHOST_DISP_GUEST) */
};
#define N_ROUTINES (sizeof s_routines / sizeof s_routines[0])

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

int sim_image_bind(const char *name, uint32_t guest)
{
    for (unsigned i = 0; i < N_ROUTINES; i++)
        if (same(name, s_routines[i].name)) {
            if (s_routines[i].guest != guest)   /* (the same constants each race: written once, then only read, by a
                                                 * view's runner too, DESIGN.md piece B) */
                s_routines[i].guest = guest;
            return 1;
        }
    return 0;
}

sim_fn_any sim_image_fn(uint32_t guest)
{
    for (unsigned i = 0; i < N_ROUTINES; i++)
        if (s_routines[i].guest == guest && guest != 0)
            return s_routines[i].fn;
    return 0;
}

uint32_t sim_image_guest(sim_fn_any fn)
{
    for (unsigned i = 0; i < N_ROUTINES; i++)
        if (s_routines[i].fn == fn)
            return s_routines[i].guest;
    return 0;
}
