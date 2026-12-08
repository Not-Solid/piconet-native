/* sim_ps.h: the Gekko's paired-single unit and the GQRs for the C written from assembly (sim_imgdec.c, sim_movie.c):
 * psq_l / psq_st through a GQR, the paired arithmetic lane by lane over ppc_ops.h, and the guest-address forms of
 * loads and stores. sim_imgdec.c's header says what a lane is, as the recomp computes it. Moved here unchanged from
 * sim_imgdec.c (2026-11-15) so the movie's routines use the same unit, not a second one.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_PS_H
#define SIM_PS_H
#include <stdint.h>
#include "sim_mem.h"
#include "ppc_ops.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef int16_t s16;
typedef int32_t s32;
typedef uint32_t u32;
typedef float f32;

#include "sim_inst.h"
extern SIM_INST uint32_t sim_gqr[8];   /* (per race: sim_imgdec.c) */

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
/* ---- the paired-single unit ---- */
typedef struct { f32 p0, p1; } pair;

static s32 scale_of(u32 field) { return (s32)((field & 0x3Fu) << 26) >> 26; }
/* 2^e as a single, for the scales' range (-32..31): the recomp's power, its exponent bits written */
static f32 power2(s32 e) { return ppc_f32_from_bits((u32)(e + 127) << 23); }
static unsigned type_width(u32 type) { return type == 0 ? 4 : (type == 5 || type == 7 ? 2 : 1); }

static f32 load_lane(const u8 *p, u32 type, s32 scale)
{
    f32 v;
    switch (type) {
    case 4: v = (f32)sim_ld8(p); break;
    case 5: v = (f32)sim_ld16(p); break;
    case 6: v = (f32)(int8_t)sim_ld8(p); break;
    case 7: v = (f32)(s16)sim_ld16(p); break;
    default: return ppc_psq_l((const f32 *)p);
    }
    return v * power2(-scale);
}

static void store_lane(u8 *p, f32 f, u32 type, s32 scale)
{
    f32 least, most, s;
    s32 q;
    if (type < 4) {
        ppc_psq_st((f32 *)p, f);
        return;
    }
    least = type == 6 ? -128.0f : type == 7 ? -32768.0f : 0.0f;
    most = type == 4 ? 255.0f : type == 5 ? 65535.0f : type == 6 ? 127.0f : 32767.0f;
    s = f * power2(scale);
    if (s != s)
        s = 0.0f;
    else if (s <= least)
        s = least;
    else if (s >= most)
        s = most;
    q = (s32)s;
    if (type_width(type) == 2)
        sim_st16(p, (u16)q);
    else
        sim_st8(p, (u8)q);
}

/* psq_l / psq_st at host address p through GQR qr; w is the instruction's W bit */
static pair psq_l(const u8 *p, int w, int qr)
{
    u32 g = sim_gqr[qr], type = (g >> 16) & 7u;
    s32 scale = scale_of(g >> 24);
    pair r;
    r.p0 = load_lane(p, type, scale);
    r.p1 = w ? 1.0f : load_lane(p + type_width(type), type, scale);
    return r;
}
static void psq_st(u8 *p, pair v, int w, int qr)
{
    u32 g = sim_gqr[qr], type = g & 7u;
    s32 scale = scale_of(g >> 8);
    store_lane(p, v.p0, type, scale);
    if (!w)
        store_lane(p + type_width(type), v.p1, type, scale);
}

static pair ps_add(pair a, pair b) { return (pair){ppc_fadds(a.p0, b.p0), ppc_fadds(a.p1, b.p1)}; }
static pair ps_sub(pair a, pair b) { return (pair){ppc_fsubs(a.p0, b.p0), ppc_fsubs(a.p1, b.p1)}; }
static pair ps_mul(pair a, pair c) { return (pair){ppc_fmuls(a.p0, c.p0), ppc_fmuls(a.p1, c.p1)}; }
static pair ps_muls0(pair a, pair c) { return (pair){ppc_fmuls(a.p0, c.p0), ppc_fmuls(a.p1, c.p0)}; }
static pair ps_madd(pair a, pair c, pair b) { return (pair){ppc_fmadds(a.p0, c.p0, b.p0), ppc_fmadds(a.p1, c.p1, b.p1)}; }
static pair ps_msub(pair a, pair c, pair b) { return (pair){ppc_fmsubs(a.p0, c.p0, b.p0), ppc_fmsubs(a.p1, c.p1, b.p1)}; }
static pair ps_nmsub(pair a, pair c, pair b) { return (pair){ppc_fnmsubs(a.p0, c.p0, b.p0), ppc_fnmsubs(a.p1, c.p1, b.p1)}; }
static pair ps_madds0(pair a, pair c, pair b) { return (pair){ppc_fmadds(a.p0, c.p0, b.p0), ppc_fmadds(a.p1, c.p0, b.p1)}; }
static pair ps_madds1(pair a, pair c, pair b) { return (pair){ppc_fmadds(a.p0, c.p1, b.p0), ppc_fmadds(a.p1, c.p1, b.p1)}; }
/* ps_sel frD, frA, frC, frB: frA >= 0 (-0 too) takes frC, otherwise (and a NaN) frB, lane by lane */
static pair ps_sel(pair a, pair c, pair b) { return (pair){a.p0 >= 0.0f ? c.p0 : b.p0, a.p1 >= 0.0f ? c.p1 : b.p1}; }
static pair ps_merge00(pair a, pair b) { return (pair){a.p0, b.p0}; }
static pair ps_merge01(pair a, pair b) { return (pair){a.p0, b.p1}; }
static pair ps_merge10(pair a, pair b) { return (pair){a.p1, b.p0}; }
static pair ps_merge11(pair a, pair b) { return (pair){a.p1, b.p1}; }

/* lfs of a constant at guest address a: the single through a register, in both lanes */
static pair lfs(u32 a) { f32 f = ppc_canon(sim_ldf(ppc_mem_bias + a)); return (pair){f, f}; }

/* guest-address forms for the assembly's own functions */
#define H(a) (ppc_mem_bias + (u32)(a))
#define LBZ(a) ((u32)sim_ld8(H(a)))
#define LHZ(a) ((u32)sim_ld16(H(a)))
#define LWZ(a) (sim_ld32(H(a)))
#define STH(a, v) sim_st16(H(a), (u16)(v))
#define STW(a, v) sim_st32(H(a), (u32)(v))
#define PSQ_L(a, w, qr) psq_l(H(a), (w), (qr))
#define PSQ_ST(a, v, w, qr) psq_st(H(a), (v), (w), (qr))
#define LT(a, b) ((s32)(a) < (s32)(b))        /* cmpw; blt */
#define LTU(a, b) ((u32)(a) < (u32)(b))       /* cmplw; blt */

static u32 sraw(u32 v, u32 n)
{
    n &= 63u;
    if (n > 31u)
        return (s32)v < 0 ? 0xFFFFFFFFu : 0u;
    return (u32)((s32)v >> n);
}

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#endif
