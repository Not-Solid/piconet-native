/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* ppc_mem.h: where the hand-written functions find guest memory, and how they read and write it.
 *
 * The functions here follow the native sim's memory rule (stage 2: port/native/sim/README.md, "The memory rule";
 * its header sim_mem.h, included below): retail memory holds the console's bytes, big-endian, and every scalar
 * load or store of it goes through sim_ld* / sim_st*; a pointer in memory is a 4-byte guest address (0 = NULL);
 * C values (registers, arguments by value, results) are host values.
 *
 * Retail memory here is: the arena (main RAM, the data window, the locked cache at 0xE0000000) and the sim's own
 * stack, which is inside the arena's window too. So every pointer argument of the functions in this folder points
 * into retail memory and is read and written big-endian; a caller's local whose address it passes (a vec3, an
 * out-parameter) is retail memory as well (stage 2's README, "The sim's stack"). Floats passed and returned by
 * value stay host values.
 * The one exception, chosen and written down: the matrix library's three constant tables (ppc_mtx.h,
 * ppc_mtx_sin_table and the rest) are host-order copies the embedder makes once from main.dol's data. They are
 * never written, so a copy is exact, and the sine lookup is the library's hottest load.
 * Locals of the functions here whose address never leaves the function (a matrix being built) are host values.
 *
 * The embedder sets ppc_mem_bias once, to the host address that stands for guest address 0 (sim_mem.h).
 *
 * sim_mem.h is stage 2's (port/native/sim). Until the stages' branches meet in one tree it is found on the include
 * path (stage 2's build passes its folder); in one tree it is ../sim/sim_mem.h. */
#ifndef PPC_MEM_H
#define PPC_MEM_H
#include <stdint.h>
#if __has_include("../sim/sim_mem.h")
#include "../sim/sim_mem.h"
#else
#include "sim_mem.h"
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* guest address -> host pointer (0 -> NULL), and back (NULL -> 0; no check that p is in the window) */
#define PPC_PTR(T, guest_addr) SIM_P(T, (uint32_t)(guest_addr))
#define PPC_ADDR(host_ptr) ((host_ptr) ? (uint32_t)((const uint8_t *)(host_ptr) - SIM_BIAS) : 0u)
/* the host address of guest address ea, for a load or store there (no NULL case: guest 0 is unmapped and faults
 * with its address in stage 2's reporter) */
#define PPC_AT(ea) ((void *)(SIM_BIAS + (uint32_t)(ea)))

/* The locked cache (guest 0xE0000000), as the matrix library uses it: the layout only. Its members are retail
 * memory: read and write them with sim_ld* / sim_st* (&PPC_LC->mtx_sp and so on), never as C lvalues. */
typedef struct ppc_lc {
    float mtxA[3][4];       /* 0x000 */
    float mtxB[3][4];       /* 0x030 */
    uint8_t pad_060[0x34];  /* 0x060 */
    uint32_t mtx_sp;        /* 0x094: guest address of the matrix stack's top (it grows down, 0x30 a matrix) */
    uint8_t scratch[0xB0];  /* 0x098: retail's register scratch; the native functions never touch it */
    uint8_t pad_148[0x50];  /* 0x148 */
    float zero;             /* 0x198: 0.0f */
    float one;              /* 0x19C: 1.0f */
    float half;             /* 0x1A0: 0.5f */
    uint8_t pad_1A4[8];     /* 0x1A4 */
    uint8_t pair_a[2];      /* 0x1AC: two unsigned bytes read as a pair of floats (GQR2: u8, scale 0): 0, 1 */
    uint8_t pair_b[2];      /* 0x1AE: 1, 0 (the values that make the library's identity an identity) */
} ppc_lc_t;
#ifndef __cplusplus
_Static_assert(__builtin_offsetof(ppc_lc_t, mtx_sp) == 0x94, "ppc_lc_t: mtx_sp");
_Static_assert(__builtin_offsetof(ppc_lc_t, zero) == 0x198, "ppc_lc_t: zero");
_Static_assert(__builtin_offsetof(ppc_lc_t, pair_b) == 0x1AE, "ppc_lc_t: pair_b");
#endif

#define PPC_LC ((ppc_lc_t *)PPC_AT(0xE0000000u))

#ifdef __cplusplus
}
#endif
#endif
