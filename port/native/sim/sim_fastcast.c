/* sim_fastcast.c: the SDK's fast casts (dolphin/os/OSFastCast.h), which stage 0's kernel pass leaves for hand C
 * (tables/kernels.tsv: "quantised load", "quantised store"). OSInitFastCast loads GQR2..GQR5 with u8, u16, s8 and s16
 * at scale 0, and each cast is one quantised psq_st (or psq_l) of a single lane through a stack word, then an
 * integer load (or the float's use).
 *
 * The store is what the recomp computes for psq_st of an integer type (DolRecomp src/backend/llvm/psq_convert.cpp,
 * quantizePSQFloat): the single times 2^scale (scale 0: the value), a NaN gives 0, else at or below the type's least
 * value that value, at or above its greatest that value, otherwise converted toward zero (fptosi); the store keeps
 * the type's width. The load is the integer converted to a single times 2^-scale (scale 0: exact).
 *
 * The pointers are host addresses in the arena (the memory rule): a halfword is big-endian there.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include "sim_mem.h"

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef int16_t s16;
typedef float f32;

static int32_t quantise(f32 f, f32 least, f32 most)
{
    if (f != f)
        return 0;
    if (f <= least)
        f = least;
    else if (f >= most)
        f = most;
    return (int32_t)f;
}

u8 __OSf32tou8(f32 inF) { return (u8)quantise(inF, 0.0f, 255.0f); }
u16 __OSf32tou16(f32 inF) { return (u16)quantise(inF, 0.0f, 65535.0f); }
s8 __OSf32tos8(f32 inF) { return (s8)quantise(inF, -128.0f, 127.0f); }
s16 __OSf32tos16(f32 inF) { return (s16)quantise(inF, -32768.0f, 32767.0f); }

f32 __OSu8tof32(u8 *in) { return (f32)sim_ld8(in); }
f32 __OSu16tof32(u16 *in) { return (f32)sim_ld16(in); }
f32 __OSs8tof32(s8 *in) { return (f32)(s8)sim_ld8(in); }
f32 __OSs16tof32(s16 *in) { return (f32)(s16)sim_ld16(in); }
