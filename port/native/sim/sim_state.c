/* sim_state.c: MachineState and StateChecksum over the arena (sim_state.h). The order of words and the masks are
 * port/core/src/checksum.cpp's, the masks themselves the facts table's (sim_facts.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_state.h"
#include "sim_facts.h"

#define FNV_OFFSET_BASIS 2166136261u
#define FNV_PRIME 16777619u

static const uint32_t BLOCK_SKIP[SIM_BLOCK_SKIP_N] = SIM_BLOCK_SKIP_INIT;
static const uint32_t PROGRESS_SKIP[SIM_PROGRESS_SKIP_N] = SIM_PROGRESS_SKIP_INIT;

int sim_in_checksum(int progress, uint32_t off)
{
    const uint32_t k = off / 4;
    if (progress)
        return off < SIM_PROGRESS_SIZE && ((PROGRESS_SKIP[k >> 5] << (k & 31)) & 0x80000000u) == 0;
    return off < SIM_MACHINE_SIZE && ((BLOCK_SKIP[k >> 5] << (k & 31)) & 0x80000000u) == 0;
}

static uint32_t module_of(const sim_arena *a) { return sim_r32(a, SIM_MODULE_LIST); }

uint32_t sim_machine_count(const sim_arena *a)
{
    const uint32_t m = module_of(a);
    if (!m)
        return 0;
    const uint32_t n = sim_r8(a, m + SIM_MACHINE_COUNT);
    return n > 30 ? 30 : n;
}

uint32_t sim_machines(const sim_arena *a)
{
    const uint32_t m = module_of(a);
    return m ? sim_r32(a, m + SIM_MACHINES) : 0;
}

uint32_t sim_machine_state(const sim_arena *a, uint8_t *out)
{
    const uint32_t machines = sim_machines(a), count = sim_machine_count(a);
    if (machines == 0)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t *o = out + i * SIM_SEAT_STATE;
        const uint32_t block = machines + i * SIM_MACHINE_SIZE;
        __builtin_memcpy(o, sim_at(a, block), SIM_MACHINE_SIZE);
        const uint32_t progress = sim_r32(a, block + SIM_MACHINE_PROGRESS);
        if (progress != 0)
            __builtin_memcpy(o + SIM_MACHINE_SIZE, sim_at(a, progress), SIM_PROGRESS_SIZE);
        else
            __builtin_memset(o + SIM_MACHINE_SIZE, 0, SIM_PROGRESS_SIZE);
    }
    return count * SIM_SEAT_STATE;
}

static uint32_t hash_words(uint32_t h, const sim_arena *a, uint32_t at, uint32_t size, int progress)
{
    for (uint32_t off = 0; off < size; off += 4)
        if (sim_in_checksum(progress, off))
            h = (h ^ sim_r32(a, at + off)) * FNV_PRIME;
    return h;
}

uint32_t sim_checksum(const sim_arena *a)
{
    const uint32_t m = module_of(a);
    uint32_t h = FNV_OFFSET_BASIS;
    if (!m)
        return h;
    const uint32_t machines = sim_r32(a, m + SIM_MACHINES);
    const uint32_t count = sim_r8(a, m + SIM_MACHINE_COUNT);  /* the core does not cap it either */
    if (machines == 0)
        return h;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t block = machines + i * SIM_MACHINE_SIZE;
        h = hash_words(h, a, block, SIM_MACHINE_SIZE, 0);
        h = hash_words(h, a, sim_r32(a, block + SIM_MACHINE_PROGRESS), SIM_PROGRESS_SIZE, 1);
    }
    const uint32_t mode = sim_r32(a, SIM_MODES + 4);
    if (mode != 0) {
        const uint32_t size = sim_r32(a, mode + SIM_MODE_STATS_ON) != 0 ? SIM_MODE_BLOCK_WITH_STATS : SIM_MODE_BLOCK;
        for (uint32_t off = 0; off < size; off += 4)
            h = (h ^ sim_r32(a, mode + off)) * FNV_PRIME;
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t most = sim_r16(a, machines + i * SIM_MACHINE_SIZE + SIM_MACHINE_MAX_ENERGY);
            if (most != 100 && most != 0)
                h = (h ^ most) * FNV_PRIME;
        }
    }
    return h;
}
