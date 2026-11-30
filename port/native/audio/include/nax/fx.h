/* The aux effects F-Zero GX registers as AX aux callbacks (AX's CPU side: the game's AXFX), in C:
 *  - aux A: the high-quality reverb (AXFXReverbHi, callback fn_800243C4): the optional crosstalk (fn_80023B70) and the
 *    per-channel reverb (fn_80023D00), two routines the SDK wrote in paired-single assembly, here in C with retail's
 *    rounding: each product and sum rounded to single, the fused multiply-adds fused (fmaf), float to int as the
 *    Gekko converts (crosstalk: to nearest; reverb: toward zero, saturating).
 *  - aux B: the delay (AXFXDelay, callback fn_80025854), integer.
 * Each runs on one 5 ms frame of the bus (left, right, surround: 160 32-bit samples each, host order) in place, as the
 * callbacks do on the buffers the mixer uploaded. The parameters are the derived ones the game's init routines leave
 * in their structs (the lines' lengths, the coefficients), not the user-facing time/damping. */
#ifndef NAX_FX_H
#define NAX_FX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nax_reverb_hi_params
{
  uint32_t ap_len[9];    /* all-pass lines, per channel three (index ch*3+k), in samples */
  uint32_t comb_len[9];  /* comb lines, likewise */
  uint32_t lead;         /* how far each line's read point is ahead of its write point, in samples (2 in the game) */
  float ap_coef;         /* the all-pass coefficient (the struct's 0x168) */
  float comb_coef[9];    /* 0x16C: per channel three */
  float level;           /* 0x19C: the wet level; the dry gets 0.6 - 0.6 * level, the wet 0.6 * level */
  float lp_coef;         /* 0x1A0: the low-pass's feedback */
  uint32_t predelay;     /* 0x1A4: nonzero turns the pre-delay on (as retail runs it: a one-sample delay, see fx.c) */
  float crosstalk;       /* 0x1A8 */
} nax_reverb_hi_params;

typedef struct nax_reverb_hi
{
  nax_reverb_hi_params p;
  float* ap[9];
  float* comb[9];
  uint32_t ap_in[9], ap_out[9], comb_in[9], comb_out[9];
  float ap_last[9], comb_last[9];
  float lp_last[3];
  float predelay_cell[3];
} nax_reverb_hi;

int nax_reverb_hi_init(nax_reverb_hi* r, const nax_reverb_hi_params* p); /* lines zeroed; 0 on no memory */
void nax_reverb_hi_free(nax_reverb_hi* r);
void nax_reverb_hi_process(nax_reverb_hi* r, int32_t* left, int32_t* right, int32_t* surround);

typedef struct nax_delay_params
{
  uint32_t frames[3];  /* line length per channel, in 5 ms frames */
  int32_t feedback[3]; /* /128 */
  int32_t output[3];   /* /128 */
} nax_delay_params;

typedef struct nax_delay
{
  nax_delay_params p;
  int32_t* line[3];
  uint32_t idx[3];
} nax_delay;

int nax_delay_init(nax_delay* d, const nax_delay_params* p);
void nax_delay_free(nax_delay* d);
void nax_delay_process(nax_delay* d, int32_t* left, int32_t* right, int32_t* surround);

#ifdef __cplusplus
}
#endif

#endif
