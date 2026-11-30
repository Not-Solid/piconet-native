/* ppc_rel.c: see ppc_rel.h. Written from the functions' PowerPC instructions as the community
 * decompilation's build disassembles them; no game bytes are in this file. */
/* the game's own code: the arena's base read once a function (sim_mem.h SIM_BIAS) */
#define SIM_BIAS_ONCE 1
#include "ppc_rel.h"
#include "ppc_ops.h"

/* the memory rule (ppc_mem.h): the keys and the cached index are retail memory, big-endian */
#define LDF(p) sim_ldf(p)
#define ST32(p, v) sim_st32((p), (uint32_t)(v))

/* fn_1_9DFB8. The search starts at the cached index (clamped to 0..n-2) and walks forward or back to the
 * stretch that holds t; the comparisons are written as the branches take them, so a NaN goes where retail's
 * goes. The spike of 14 October made this function exact inside the recompiled game (native_9dfb8.c). */
float fn_1_9DFB8(int32_t n, const ppc_curve_key_t *keys, int32_t *cache, int32_t flag, float t) {
    const ppc_curve_key_t *k0, *k1; /* the stretch: from k0 to k1 */
    int32_t last = n - 2, i;
    if (last < 0 || !(t > LDF(&keys[0].time))) {
        /* before the curve (or fewer than two keys) */
        float out = LDF(&keys[0].tan_out);
        ST32(cache, 0);
        return ppc_canon(flag > 0 ? out : LDF(&keys[0].value));
    }
    {
        const ppc_curve_key_t *end = (const ppc_curve_key_t *)((const uint8_t *)keys + (uint32_t)n * 20u - 20u);
        if (!(t < LDF(&end->time))) {
            float out = LDF(&end->tan_in);
            ST32(cache, last);
            return ppc_canon(flag > 0 ? out : LDF(&end->value));
        }
    }
    i = (int32_t)sim_ld32(cache);
    if (i > 0) {
        if (!(i < last))
            i = last;
    } else {
        i = 0;
    }
    k1 = (const ppc_curve_key_t *)((const uint8_t *)keys + (uint32_t)i * 20u);
    if (LDF(&k1->time) > t) {
        for (;;) {
            k1--;
            i--;
            if (i < 0 || !(LDF(&k1->time) > t))
                break;
        }
        k0 = k1;
        k1 = k1 + 1;
        ST32(cache, i);
    } else {
        for (;;) {
            k1++;
            i++;
            if (!(i < n - 1) || LDF(&k1->time) > t)
                break;
        }
        k0 = k1 - 1;
        ST32(cache, i - 1);
    }
    if ((int32_t)sim_ld32(&k0->type) == 0)
        return ppc_canon(LDF(&k0->value));
    float one = LDF(&PPC_LC->one);
    if ((int32_t)sim_ld32(&k0->type) == 1) {
        float span = ppc_fsubs(LDF(&k1->time), LDF(&k0->time));
        float u = ppc_fdivs(ppc_fsubs(t, LDF(&k0->time)), span);
        float w = ppc_fsubs(one, u);
        return ppc_canon(ppc_fmadds(LDF(&k0->value), w, ppc_fmuls(LDF(&k1->value), u)));
    }
    {
        float span = ppc_fsubs(LDF(&k1->time), LDF(&k0->time));
        float u = ppc_fdivs(ppc_fsubs(t, LDF(&k0->time)), span);
        float u2 = ppc_fmuls(u, u);
        float u3 = ppc_fmuls(u, u2);
        float d = ppc_fsubs(u3, u2);                       /* u^3 - u^2 */
        float h = ppc_fmsubs(ppc_fadds(one, one), d, u2);  /* 2u^3 - 3u^2 */
        float b = ppc_fmuls(h, LDF(&k1->value));
        float r = ppc_fmsubs(LDF(&k0->value), ppc_fadds(h, one), b);
        float c = ppc_fadds(ppc_fsubs(d, u2), u);          /* u^3 - 2u^2 + u */
        float m = ppc_fmadds(LDF(&k0->tan_out), c, ppc_fmuls(d, LDF(&k1->tan_in)));
        return ppc_canon(ppc_fmadds(m, span, r));
    }
}

/* fn_1_4B6D4 and fn_1_4B788 (font.c, its glyph loop fn_1_4A0D8): a glyph's box joined into a text's extent, the two
 * functions the same but for the extent's place (lbl_1_bss_4BA30, lbl_1_bss_4BA44: +4 left, +8 right, +0xC top,
 * +0x10 bottom). The glyph's place is pkt +4 (x) and +8 (y); right = x + advance * state +0x1C (fmuls, fadds);
 * bottom = y + the font's height byte (font +5: lbz, made a double by the 0x43300000 word pair minus 2^52,
 * lbl_1_rodata_10E0, then fsubs: the byte's value exactly) * state +0x20. Each bound is stored when the new value is
 * not inside it, as the branches take it (bge / ble over fcmpo: a NaN is stored). */
#define REL_BSS 0x803746A0u
static float rd_f(uint32_t ea) { return sim_ldf(PPC_AT(ea)); }
static void wr_f(uint32_t ea, float v) { sim_stf(PPC_AT(ea), v); }
static void glyph_extent(uint32_t box, const void *pkt, const void *state, const void *font, float advance)
{
    const uint8_t *p = (const uint8_t *)pkt, *s = (const uint8_t *)state, *f = (const uint8_t *)font;
    const float x = LDF(p + 4);
    if (!(x >= rd_f(box + 0x4)))
        wr_f(box + 0x4, x);
    const float right = ppc_fadds(LDF(p + 4), ppc_fmuls(advance, LDF(s + 0x1C)));
    if (!(right <= rd_f(box + 0x8)))
        wr_f(box + 0x8, right);
    const float y = LDF(p + 8);
    if (!(y >= rd_f(box + 0xC)))
        wr_f(box + 0xC, y);
    const float height = (float)sim_ld8(f + 5);
    const float bottom = ppc_fadds(LDF(p + 8), ppc_fmuls(height, LDF(s + 0x20)));
    if (!(bottom <= rd_f(box + 0x10)))
        wr_f(box + 0x10, bottom);
}
void fn_1_4B6D4(void *pkt, void *state, void *font, float advance) { glyph_extent(REL_BSS + 0x4BA30u, pkt, state, font, advance); }
void fn_1_4B788(void *pkt, void *state, void *font, float advance) { glyph_extent(REL_BSS + 0x4BA44u, pkt, state, font, advance); }
