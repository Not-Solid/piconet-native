/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "ppc_mem.h"
#include "ppc_ops.h"
__thread uint8_t *ppc_mem_bias;   /* per thread: the rollback worker's thread has its own arena (app/app_worker.cpp) */
/* the locked cache's record (sim_mem.h SIM_LC): the batch's scratch, and the host's record of an access (per-machine
 * rollback: port/native/app/app_partial.cpp sets it); none: the access as it is */
SIM_THREAD uint8_t *sim_lc_from;
/* a measuring build's side (tools/fastbuild.py FASTBUILD_LC_AB, app_step.c APP_COPIES): its thunks pick the tracked
 * units' second copies while this is set. Nothing reads it in any other build. */
SIM_THREAD uint8_t *sim_ab_side;
void *(*sim_lc_hook)(const void *p, unsigned size, int write);
SIM_THREAD sim_lc_rec_t *sim_lc_rec;   /* the record's buffer and bits (sim_mem.h sim_lc_access): the running thread's lane */
/* a lane's test of a copy out of the batch's scratch into main memory (app_partial.cpp LaneCopy, set on a lane's
 * thread while it runs a job): a copy outside the job's own records stops the job there (sim_lanes.h) */
SIM_THREAD void (*sim_lane_copy_hook)(const void *dst, uint32_t n);
void *sim_lc_at(const void *p, unsigned size, int write)
{
    return sim_lc_hook ? sim_lc_hook(p, size, write) : (void *)(uintptr_t)p;
}
/* ppc_mtx.c's sim_lc_move: the matrix library's copy of whole words within the batch's scratch, made by the record
 * (app_partial.cpp LaneMove), which keeps where a moved word's value came from; 0: not in the scratch (or no batch),
 * the caller copies as it always does */
int (*sim_lc_move_hook)(uint32_t dst, uint32_t src, const uint8_t *idx, unsigned n, uint32_t canon);
int sim_lc_move(void *dst, const void *src, const uint8_t *idx, unsigned n, uint32_t canon)
{
    uint8_t *const from = sim_lc_from;
    if (!from || !sim_lc_move_hook || n == 0)
        return 0;
    const uintptr_t d = (uintptr_t)((uint8_t *)dst - from), s = (uintptr_t)((const uint8_t *)src - from);
    const uintptr_t span = idx[n - 1] * 4u + 4u;
    if (((d | s) & 3u) != 0 || d > 0x4000u - span || s > 0x4000u - span)
        return 0;
    return sim_lc_move_hook((uint32_t)d, (uint32_t)s, idx, n, canon);
}
/* a float word as the matrix library's copies leave it (ppc_ops.h ppc_canon_bits): the record's put-back of a moved one */
uint32_t sim_lc_canon(uint32_t bits) { return ppc_canon_bits(bits); }
/* the lanes' audit (sim_mem.h SIM_MEM_AUDIT, a measuring build): the host's hook (app_lanes.cpp sets it), told every
 * access of game memory with the access's own place (this function's return address); none: nothing */
void (*sim_audit_hook)(const void *p, unsigned n, int w, const void *pc);
#if defined(SIM_MEM_AUDIT)
__attribute__((noinline)) void sim_audit_at(const void *p, unsigned n, int w)
{
    if (sim_audit_hook)
        sim_audit_hook(p, n, w, __builtin_return_address(0));
}
#define AUDIT_RANGE(p, n, w) sim_audit_at((p), (n), (w))
#else
#define AUDIT_RANGE(p, n, w) ((void)0)
#endif
/* the pipe's audit (gfx/portable_devices.h PORTABLE_PIPE_AUDIT, a measuring build): a plain store of the game's code
 * whose address came from data and was the pipe's. The first 32 places (the store's own: this function's return
 * address) and how often each was met; the host's hook, when set, told each. Never called outside that build. */
const void *gfx_wg_audit_at[32];
uint64_t gfx_wg_audit_n[32];
void (*gfx_wg_audit_hook)(const void *pc);
__attribute__((noinline, cold)) void gfx_wg_audit_hit(void)
{
    const void *pc = __builtin_return_address(0);
    for (unsigned i = 0; i < 32; i++)
        if (gfx_wg_audit_at[i] == pc || gfx_wg_audit_at[i] == 0) {
            gfx_wg_audit_at[i] = pc;
            __atomic_fetch_add(&gfx_wg_audit_n[i], 1, __ATOMIC_RELAXED);
            break;
        }
    if (gfx_wg_audit_hook)
        gfx_wg_audit_hook(pc);
}
/* sim_mem.h's memset of a tracked unit: a fill of the batch's scratch a word (or a byte) at a time through the record,
 * every other fill the C library's (this unit is not tracked: its memset is the library's) */
void *sim_lc_memset(void *p, int c, uint32_t n)
{
    AUDIT_RANGE(p, n, 1);
    if (n == 0 || !sim_lc_from || (uint32_t)(uintptr_t)p - 0xE0000000u >= 0x4000u)
        return __builtin_memset(p, c, n);
    uint8_t *q = (uint8_t *)p;
    const uint8_t v = (uint8_t)c;
    const uint32_t word = 0x01010101u * v;
    uint32_t i = 0;
    for (; i < n && ((uintptr_t)(q + i) & 3u) != 0; i++)
        *(uint8_t *)sim_lc_at(q + i, 1, 1) = v;
    for (; i + 4 <= n; i += 4)
        __builtin_memcpy(sim_lc_at(q + i, 4, 1), &word, 4);
    for (; i < n; i++)
        *(uint8_t *)sim_lc_at(q + i, 1, 1) = v;
    return p;
}
/* sim_mem.h's memcpy of a tracked unit: a copy from or into the batch's scratch (fn_1_8A1B4's copy of a course frame's
 * 0x80-byte block into its locked-cache record) through the record, a word where both ends are word-aligned (else a
 * byte), each end through it only where it is in the scratch; every other copy the C library's */
static int sim_lc_in(const void *p, uint32_t n)
{
    const uint32_t a = (uint32_t)(uintptr_t)p;
    return a - 0xE0000000u < 0x4000u || (a < 0xE0000000u && n > 0xE0000000u - a);
}
void *sim_lc_memcpy(void *dst, const void *src, uint32_t n)
{
    AUDIT_RANGE(src, n, 0);
    AUDIT_RANGE(dst, n, 1);
    if (n == 0 || !sim_lc_from || (!sim_lc_in(dst, n) && !sim_lc_in(src, n)))
        return __builtin_memcpy(dst, src, n);
    if (sim_lane_copy_hook && !sim_lc_in(dst, n))
        sim_lane_copy_hook(dst, n);
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0; i < n;) {
        const unsigned k = (n - i >= 4 && (((uintptr_t)(d + i) | (uintptr_t)(s + i)) & 3u) == 0) ? 4u : 1u;
        const void *from = (uint32_t)(uintptr_t)(s + i) - 0xE0000000u < 0x4000u ? sim_lc_at(s + i, k, 0) : s + i;
        uint8_t v[4];
        __builtin_memcpy(v, from, k);
        void *to = (uint32_t)(uintptr_t)(d + i) - 0xE0000000u < 0x4000u ? sim_lc_at(d + i, k, 1) : d + i;
        __builtin_memcpy(to, v, k);
        i += k;
    }
    return dst;
}
#ifdef PPC_COVERAGE
unsigned long ppc_cover[256];
#endif
