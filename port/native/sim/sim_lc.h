/* sim_lc.h: the locked cache's record as the tracked units' inline path (sim_mem.h sim_lc_access) and per-machine
 * rollback's lane (port/native/app/app_partial.cpp) both see it: the batch's buffer of the scratch, and a nibble a word
 * of it (bit i its byte i) for the bytes written and for the bytes read before written.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_LC_H
#define SIM_LC_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct sim_lc_rec_t {
    uint8_t lane[0x4000] __attribute__((aligned(64)));
    uint8_t written[0x1000], read[0x1000];
} sim_lc_rec_t;
extern __thread sim_lc_rec_t *sim_lc_rec;   /* ppc_mem.c, per thread (a lane's own: app_partial.cpp "Lanes"); app_partial.cpp
                                             * sets it with sim_lc_hook, before a batch's sim_lc_from */
#ifdef __cplusplus
}
#endif
#endif
