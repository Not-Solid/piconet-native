/* portable_devices.h: the devices behind the generated tree's volatile accesses (portable.h, PORTABLE_DEVICES), for
 * the native renderer's build (README.md, "The hardware the drawing writes").
 *
 * The decomp marks with `volatile` the GX write-gather pipe (0xCC008000) and also plain memory whose order MWCC must
 * keep. Only the pipe is a device here (every store of the tree is checked for it, volatile or not): every other
 * address, the CP, PE, PI and VI registers among them, is the arena's memory (gfx_dev.c commits their pages), because the decomp reaches those registers through volatile and
 * plain pointers alike (GXSetCPUFifo writes the PI's FIFO registers through a plain struct pointer).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef PORTABLE_DEVICES_H
#define PORTABLE_DEVICES_H
#include <stdint.h>
#include "sim_mem.h"

#define GFX_WGPIPE 0xCC008000u       /* the write-gather pipe: any store into its page is the next bytes of the stream */
#define GFX_WGPIPE_SIZE 0x1000u

void gfx_wg_put8(uint32_t v);
void gfx_wg_put16(uint32_t v);
void gfx_wg_put32(uint32_t v);

SIM_INLINE int gfx_wg_is(const void *p)
{
    return (uint32_t)((const uint8_t *)p - SIM_BIAS) - GFX_WGPIPE < GFX_WGPIPE_SIZE;
}

SIM_INLINE uint8_t vsim_ld8(const void *p) { return gfx_wg_is(p) ? 0 : sim_ld8(p); }
SIM_INLINE uint16_t vsim_ld16(const void *p) { return gfx_wg_is(p) ? 0 : sim_ld16(p); }
SIM_INLINE uint32_t vsim_ld32(const void *p) { return gfx_wg_is(p) ? 0 : sim_ld32(p); }
SIM_INLINE uint64_t vsim_ld64(const void *p) { return gfx_wg_is(p) ? 0 : sim_ld64(p); }
SIM_INLINE float vsim_ldf(const void *p) { return gfx_wg_is(p) ? 0.0f : sim_ldf(p); }
SIM_INLINE double vsim_ldd(const void *p) { return gfx_wg_is(p) ? 0.0 : sim_ldd(p); }

/* A volatile store (the decomp's `volatile`: GXWGFifo and the like) is always tested: VOL 1. */
#define PORTABLE_WG_STORES(VOL, PRE)                                                                                   \
    SIM_INLINE void PRE##st8(void *p, uint8_t v)                                                                       \
    {                                                                                                                  \
        if (__builtin_expect(gfx_wg_store_is(p, VOL), 0))                                                              \
            gfx_wg_put8(v);                                                                                            \
        else                                                                                                           \
            sim_st8(p, v);                                                                                             \
    }                                                                                                                  \
    SIM_INLINE void PRE##st16(void *p, uint16_t v)                                                                     \
    {                                                                                                                  \
        if (__builtin_expect(gfx_wg_store_is(p, VOL), 0))                                                              \
            gfx_wg_put16(v);                                                                                           \
        else                                                                                                           \
            sim_st16(p, v);                                                                                            \
    }                                                                                                                  \
    SIM_INLINE void PRE##st32(void *p, uint32_t v)                                                                     \
    {                                                                                                                  \
        if (__builtin_expect(gfx_wg_store_is(p, VOL), 0))                                                              \
            gfx_wg_put32(v);                                                                                           \
        else                                                                                                           \
            sim_st32(p, v);                                                                                            \
    }                                                                                                                  \
    SIM_INLINE void PRE##st64(void *p, uint64_t v)                                                                     \
    {                                                                                                                  \
        if (__builtin_expect(gfx_wg_store_is(p, VOL), 0)) {                                                            \
            gfx_wg_put32((uint32_t)(v >> 32));                                                                         \
            gfx_wg_put32((uint32_t)v);                                                                                 \
        } else                                                                                                         \
            sim_st64(p, v);                                                                                            \
    }                                                                                                                  \
    SIM_INLINE void PRE##stf(void *p, float f)                                                                         \
    {                                                                                                                  \
        uint32_t v;                                                                                                    \
        __builtin_memcpy(&v, &f, 4);                                                                                   \
        PRE##st32(p, v);                                                                                               \
    }                                                                                                                  \
    SIM_INLINE void PRE##std(void *p, double d)                                                                        \
    {                                                                                                                  \
        uint64_t v;                                                                                                    \
        __builtin_memcpy(&v, &d, 8);                                                                                   \
        PRE##st64(p, v);                                                                                               \
    }

/* Which stores are tested for the pipe (render1-vk66). The decomp also writes the pipe through plain pointers to its
 * address (GXInvalidateTexAll: `*(u8 *)(0xCC010000 - 0x8000) = 0x61`), as the console allows, so a plain store is a
 * pipe store when its address says so. In the game's own code (SIM_BIAS_ONCE: the base read once a function) a plain
 * store is tested where its place in the arena is known when it compiles (a literal address: the test is then folded
 * away, or into the pipe's call), and not tested where its address comes from data: a plain pointer to the pipe is
 * never made by the game's code from data (every such store is a volatile one, tested above, or a literal), and if one
 * were, it faults where it is, at once and loudly: the pipe's page is read-only in every arena that draws once its
 * GXInit is done (gfx_dev_open) and inaccessible in the rollback worker's (app_worker.cpp). An untested store's cold
 * call to the pipe is what made the compiler reload and spill around every store (what-made-it-run.md 8.3: form b).
 * PORTABLE_PIPE_AUDIT (a measuring build, FASTBUILD_SIM_DEFS): those stores are tested too and a hit is told
 * (gfx_wg_audit_hit) before it goes to the pipe as before; PORTABLE_PIPE_ALL_STORES: every store tested, as before.
 * Host code that includes this (port/native/gfx) tests every store. */
void gfx_wg_audit_hit(void) __attribute__((noinline, cold));
SIM_INLINE int gfx_wg_store_is(const void *p, int vol)
{
#if defined(SIM_BIAS_ONCE) && !defined(PORTABLE_PIPE_ALL_STORES)
    if (!vol) {
        const uint32_t off = (uint32_t)((const uint8_t *)p - SIM_BIAS) - GFX_WGPIPE;
        if (__builtin_constant_p(off))
            return off < GFX_WGPIPE_SIZE;
#if defined(PORTABLE_PIPE_AUDIT)
        if (__builtin_expect(off < GFX_WGPIPE_SIZE, 0)) {
            gfx_wg_audit_hit();
            return 1;
        }
#endif
        return 0;
    }
#endif
    (void)vol;
    return gfx_wg_is(p);
}
PORTABLE_WG_STORES(1, vsim_)
/* the plain stores (the functions above were written before these names change, so they call the arena's) */
PORTABLE_WG_STORES(0, portable_wg_)
#define sim_st8(p, v) portable_wg_st8((p), (v))
#define sim_st16(p, v) portable_wg_st16((p), (v))
#define sim_st32(p, v) portable_wg_st32((p), (v))
#define sim_st64(p, v) portable_wg_st64((p), (v))
#define sim_stf(p, v) portable_wg_stf((p), (v))
#define sim_std(p, v) portable_wg_std((p), (v))
#endif
