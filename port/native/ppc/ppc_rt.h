/* ppc_rt.h: main.dol's sim-reachable functions outside the math library that exist only as assembly (the
 * compiler runtime, the SDK's paired-single matrix code, two string compares), in C. Names are the
 * decompilation's. Each gives the same results as the recompiled game's body (test/t_rt.c).
 *
 * Not here, on purpose (no sim result depends on them):
 *   fn_8000B8AC  waits for the locked cache's DMA queue (HID2); natively there is no DMA: the caller's copy is
 *                done when it returns. Stage 0 maps it to a no-op returning 0.
 *   fn_80072558  writes mtxA to the graphics FIFO: drawing.
 *   __OSf32tou8  the OS's quantised store (psq_st with a u8 GQR), used by sound only.
 * The float to unsigned conversion (__cvt_fp2unsigned) is ppc_cvt_fp2unsigned in ppc_ops.h; the name here
 * calls it. */
#ifndef PPC_RT_H
#define PPC_RT_H
#include <stdint.h>
#include "ppc_mem.h"
#ifdef __cplusplus
extern "C" {
#endif

/* __div2i (0x800799DC): MWCC's signed 64-bit division, a / b with b = (b_hi << 32) | b_lo, as the stage-0
 * call sites declare it. Bit-serial, as retail: its result for b == 0 (and for the most negative a over -1)
 * is what retail's loop leaves, not a trap. */
uint64_t __div2i(uint64_t a, uint32_t b_hi, uint32_t b_lo);

/* __cvt_fp2unsigned (0x80079764): x to an unsigned 32-bit integer, truncating; below 0 is 0, 2^32 and above
 * and NaN are 0xFFFFFFFF. Retail takes x in f1 as a double. */
uint32_t __cvt_fp2unsigned(double x);

/* PSMTXScale (0x80015B50): m = the scale (x, y, z), float[12]. */
void PSMTXScale(float *m, float x, float y, float z);

/* PSMTXQuat (0x80015B78): m = the rotation of the quaternion q (x, y, z, w), normalised through the
 * reciprocal estimate and one Newton step, as retail; float[12]. q is read entirely before m is written. */
void PSMTXQuat(float *m, const float *q);

/* fn_8006FC1C: 1 when the strings a and b are equal, else 0. Retail compares the first characters before it
 * looks for the end, so two empty strings are compared on past their terminators (as here). */
int32_t fn_8006FC1C(const char *a, const char *b);

/* fn_8006FC5C: the same over at most n characters; n == 0 gives 0 (not 1). n is counted down as a 32-bit
 * word, so a negative n compares to the end of the strings. The first characters again do not stop it. */
int32_t fn_8006FC5C(const char *a, const char *b, int32_t n);

#ifdef __cplusplus
}
#endif
#endif
