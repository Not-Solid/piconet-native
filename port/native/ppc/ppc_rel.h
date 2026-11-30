/* ppc_rel.h: main.rel's functions that exist only as assembly (no C in the decompilation), in C.
 * Names are the decompilation's (fn_1_XXXXX = main.rel .text offset). Each gives the same bits as the
 * recompiled game's body (test/t_rel.c). */
#ifndef PPC_REL_H
#define PPC_REL_H
#include <stdint.h>
#include "ppc_mem.h"
#ifdef __cplusplus
extern "C" {
#endif

/* A key of an animation curve (20 bytes): how the stretch after it is blended, its time, its value, and the
 * two tangents. */
typedef struct {
    int32_t type;  /* 0 hold, 1 linear, anything else cubic */
    float time, value, tan_in, tan_out;
} ppc_curve_key_t;

/* fn_1_9DFB8 (0x802586F4): the curve of n keys at time t. *cache is the caller's key index from the last
 * call, read and rewritten. Outside the curve: the end key's value, or with flag > 0 its outer tangent.
 * Retail takes t in f1 and leaves the result there; the decompilation declares it void with four integer
 * arguments, so a call site there needs t and the result put back by the portable pass. */
float fn_1_9DFB8(int32_t n, const ppc_curve_key_t *keys, int32_t *cache, int32_t flag, float t);

/* fn_1_4B6D4, fn_1_4B788 (0x80205E10, 0x80205EC4): a glyph's box (pkt +4, +8; the advance and state +0x1C, +0x20; the
 * font's height byte +5) joined into a text's extent at lbl_1_bss_4BA30 / lbl_1_bss_4BA44 (font.c's glyph loop) */
void fn_1_4B6D4(void *pkt, void *state, void *font, float advance);
void fn_1_4B788(void *pkt, void *state, void *font, float advance);

/* fn_1_163BC and fn_1_15578 were here until the decomp pin 15729eaa, which has their C (2026-11-14). */

#ifdef __cplusplus
}
#endif
#endif
