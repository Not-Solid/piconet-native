/* menu_inst.c: handles with owners (menu_inst.h). The instances are the app's (app_races.c); weak, so a program
 * without them (gfxrun) has one instance, id 1, and every handle is good.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>
#include "sim_mem.h"
#include "menu_inst.h"

__attribute__((weak)) uint32_t app_inst_now(void);
__attribute__((weak)) int app_inst_alive(uint16_t id, uint16_t epoch);
__attribute__((weak)) const char *app_inst_name(uint16_t id, char *out, unsigned n);
__attribute__((weak)) void app_inst_refused(const char *line);
__attribute__((weak)) int app_inst_kind(uint16_t id);

static uint32_t now(void) { return app_inst_now ? app_inst_now() : 1u << 16; }

inst_ref inst_ref_here(uint32_t guest)
{
    const uint32_t k = now();
    inst_ref r = {guest, (uint16_t)(k >> 16), (uint16_t)k};
    return r;
}

inst_ref inst_ref_process(uint32_t guest)
{
    inst_ref r = {guest, 0, 0};
    return r;
}

int inst_ref_live(inst_ref r)
{
    if (r.owner == 0)
        return 1;
    return app_inst_alive ? app_inst_alive(r.owner, r.epoch) == 1 : 1;
}

int inst_ref_mine(inst_ref r)
{
    if (!r.guest)
        return 0;
    if (r.owner == 0)
        return 1;
    const uint32_t k = now();
    return r.owner == (uint16_t)(k >> 16) && r.epoch == (uint16_t)k;
}

static const char *name(uint16_t id, char *out, unsigned n)
{
    if (app_inst_name)
        return app_inst_name(id, out, n);
    snprintf(out, n, "instance #%u", id);
    return out;
}

const char *inst_now_name(char *out, unsigned n) { return name((uint16_t)(now() >> 16), out, n); }

int inst_ref_ok_at(inst_ref r, const char *what, const char *where)
{
    if (!r.guest)
        return 0;
    if (inst_ref_mine(r))
        return 1;
    char owner[48], running[48], line[400];
    const uint32_t k = now();
    const int alive = app_inst_alive ? app_inst_alive(r.owner, r.epoch) : 1;
    const char *why = alive == 0   ? " (its owner is gone)"
                      : alive == 2 ? " (its owner's memory was reset since)"
                                   : "";
    const char *file = strrchr(where, '/');   /* (the source's own name: __FILE__ is a whole path in some builds) */
    if (!file)
        file = strrchr(where, '\\');
    snprintf(line, sizeof line, "inst: %s 0x%08X of %s (epoch %u)%s used while %s (epoch %u) runs: refused (%s)", what,
             r.guest, name(r.owner, owner, sizeof owner), r.epoch, why, name((uint16_t)(k >> 16), running, sizeof running),
             (unsigned)(uint16_t)k, file ? file + 1 : where);
    if (app_inst_refused)
        app_inst_refused(line);
    else
        fprintf(stderr, "%s\n", line);
    return 0;
}

void *inst_ref_host_at(inst_ref r, const char *what, const char *where)
{
    return inst_ref_ok_at(r, what, where) ? sim_host(r.guest) : 0;
}

int inst_ref_garage(inst_ref r) { return r.owner && app_inst_kind && app_inst_kind(r.owner) == INST_KIND_GARAGE; }

int inst_ref_see_at(inst_ref r, const char *what, const char *where)
{
    if (r.guest && inst_ref_garage(r) && inst_ref_live(r))
        return 1;
    return inst_ref_ok_at(r, what, where);
}
