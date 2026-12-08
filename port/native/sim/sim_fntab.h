/* sim_fntab.h: retail code addresses <-> native functions (sim_mem.h SIM_FN / SIM_FA). The rows are generated
 * (mklink.py -> sim_fntab.c); sim_step.c sorts them once main.rel's .text is known.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_FNTAB_H
#define SIM_FNTAB_H
#include "sim_mem.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct sim_fn_row {
    uint32_t module;  /* 0 main.dol (offset is the address), 1 main.rel, 2.. another module (offset from its .text) */
    uint32_t offset;
    sim_fn_any fn;
} sim_fn_row;

extern const sim_fn_row sim_fn_rows[];
extern const unsigned sim_fn_row_count;

/* Builds the two lookups from the rows with main.rel's .text at text. 0 on success. */
int sim_fntab_init(uint32_t text);
/* Another module linked at text (its rows join the lookups) or unlinked (text 0: they leave). 0 on success. */
int sim_fntab_module(uint32_t module, uint32_t text);
/* 1 when the generated code has functions of this module (simset.MODULE_NUMBER) */
int sim_fntab_has_module(uint32_t module);

#ifdef __cplusplus
}
#endif
#endif
