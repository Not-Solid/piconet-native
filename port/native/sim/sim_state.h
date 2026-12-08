/* sim_state.h: what the comparison reads out of an arena, the same bytes and the same hash as the core reads out of
 * the recomp's memory (port/core/src/instruments.cpp MachineState, checksum.cpp StateChecksum).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_STATE_H
#define SIM_STATE_H
#include <stdint.h>
#include "sim_arena.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SIM_SEAT_STATE 0x81Cu  /* a machine's block (0x620) and its progress record (0x1FC) */

/* The race's machines: count (at most 30) and the guest address of the blocks (0 before a race). */
uint32_t sim_machine_count(const sim_arena *a);
uint32_t sim_machines(const sim_arena *a);

/* The machines' blocks and progress records, one after the other, as the core's debug.traceStates writes them:
 * count * SIM_SEAT_STATE bytes into out (room for 30). Returns the bytes written. */
uint32_t sim_machine_state(const sim_arena *a, uint8_t *out);

/* The state checksum of the arena as it is now (FNV-1a over the machines', progress records' and mode block's
 * big-endian words, the facts table's skip masks). */
uint32_t sim_checksum(const sim_arena *a);

/* 1 when the word at byte offset off of a block (progress = 0) or progress record (progress = 1) is in the hash. */
int sim_in_checksum(int progress, uint32_t off);

#ifdef __cplusplus
}
#endif
#endif
