/* The aux effects (see nax/fx.h): the SDK's AXFX high-quality reverb and delay as F-Zero GX runs them, from the
 * decomp's fn_800243C4, fn_80023B70 and fn_80023D00 (assembly) and fn_80025854. */
#include "nax/fx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* fctiwz: toward zero, saturating (NaN as the most negative word). */
static int32_t f2i_trunc(float f)
{
  if (f != f)
    return INT32_MIN;
  if (f >= 2147483648.0f)
    return INT32_MAX;
  if (f <= -2147483648.0f)
    return INT32_MIN;
  return (int32_t)f;
}

/* fctiw with the rounding mode to nearest (ties to even), saturating. */
static int32_t f2i_near(float f)
{
  if (f != f)
    return INT32_MIN;
  if (f >= 2147483648.0f)
    return INT32_MAX;
  if (f <= -2147483648.0f)
    return INT32_MIN;
  return (int32_t)nearbyintf(f);
}

/* fnmsubs d = -(a*c - b), one rounding */
static float fnmsubs(float a, float c, float b)
{
  return -fmaf(a, c, -b);
}

int nax_reverb_hi_init(nax_reverb_hi* r, const nax_reverb_hi_params* p)
{
  memset(r, 0, sizeof(*r));
  r->p = *p;
  for (int i = 0; i < 9; ++i)
  {
    r->ap[i] = (float*)calloc(p->ap_len[i] ? p->ap_len[i] : 1, sizeof(float));
    r->comb[i] = (float*)calloc(p->comb_len[i] ? p->comb_len[i] : 1, sizeof(float));
    if (!r->ap[i] || !r->comb[i])
    {
      nax_reverb_hi_free(r);
      return 0;
    }
    r->ap_out[i] = p->ap_len[i] ? p->lead % p->ap_len[i] : 0;
    r->comb_out[i] = p->comb_len[i] ? p->lead % p->comb_len[i] : 0;
  }
  return 1;
}

void nax_reverb_hi_free(nax_reverb_hi* r)
{
  for (int i = 0; i < 9; ++i)
  {
    free(r->ap[i]);
    free(r->comb[i]);
    r->ap[i] = r->comb[i] = NULL;
  }
}

/* fn_80023B70: the crosstalk, two samples a step as the paired singles do; each product rounded, then the sum. */
static void crosstalk(int32_t* l, int32_t* r, float a, float b)
{
  /* f3 = (b, a), f4 = (a, b) * 1.0 */
  const float c3_0 = b, c3_1 = a;
  const float c4_0 = a * 1.0f, c4_1 = b * 1.0f;
  for (int i = 0; i < 160; ++i)
  {
    const float L = (float)l[i], R = (float)r[i];
    const float nl = (L * c3_0) + (R * c3_1);
    const float nr = (L * c4_0) + (R * c4_1);
    l[i] = f2i_near(nl);
    r[i] = f2i_near(nr);
  }
}

static uint32_t step(uint32_t i, uint32_t len)
{
  ++i;
  return i == len ? 0 : i;
}

/* fn_80023D00: one channel. Three combs in parallel, then two all-pass, the low-pass, a third all-pass; out = wet *
 * 0.6 level + dry * (0.6 - 0.6 level). The pre-delay: retail's routine stores the advanced pointer at the line's own
 * address + 0x1B8 instead of the struct's, so the pointer never moves: each sample reads the word the previous one
 * left at the line's start, a one-sample delay (and a pointer is written into the line, never read). */
static void reverb_channel(nax_reverb_hi* r, int32_t* io, int ch)
{
  const nax_reverb_hi_params* p = &r->p;
  const float f3 = p->level * 0.6f;
  const float f4 = 0.6f - f3;
  const float apc = p->ap_coef;
  const int c0 = ch * 3, c1 = ch * 3 + 1, c2 = ch * 3 + 2;
  const float cc0 = p->comb_coef[c0], cc1 = p->comb_coef[c1], cc2 = p->comb_coef[c2];
  float cl0 = r->comb_last[c0], cl1 = r->comb_last[c1], cl2 = r->comb_last[c2];
  float al0 = r->ap_last[c0], al1 = r->ap_last[c1], al2 = r->ap_last[c2];
  float lp = r->lp_last[ch];
  for (int i = 0; i < 160; ++i)
  {
    const float x = (float)io[i];
    float d = x;
    if (p->predelay)
    {
      d = r->predelay_cell[ch];
      r->predelay_cell[ch] = x;
    }
    /* combs */
    r->comb[c0][r->comb_in[c0]] = fmaf(cc0, cl0, d);
    r->comb[c1][r->comb_in[c1]] = fmaf(cc1, cl1, d);
    const float o0 = r->comb[c0][r->comb_out[c0]];
    const float o1 = r->comb[c1][r->comb_out[c1]];
    r->comb_in[c0] = step(r->comb_in[c0], p->comb_len[c0]);
    r->comb_out[c0] = step(r->comb_out[c0], p->comb_len[c0]);
    r->comb_in[c1] = step(r->comb_in[c1], p->comb_len[c1]);
    r->comb_out[c1] = step(r->comb_out[c1], p->comb_len[c1]);
    cl0 = o0;
    cl1 = o1;
    float s = o0 + o1;
    r->comb[c2][r->comb_in[c2]] = fmaf(cc2, cl2, d);
    const float o2 = r->comb[c2][r->comb_out[c2]];
    r->comb_in[c2] = step(r->comb_in[c2], p->comb_len[c2]);
    r->comb_out[c2] = step(r->comb_out[c2], p->comb_len[c2]);
    cl2 = o2;
    s = s + o2;
    /* all-pass 1 */
    float w = fmaf(apc, al0, s);
    r->ap[c0][r->ap_in[c0]] = w;
    s = fnmsubs(apc, w, al0);
    al0 = r->ap[c0][r->ap_out[c0]];
    r->ap_in[c0] = step(r->ap_in[c0], p->ap_len[c0]);
    r->ap_out[c0] = step(r->ap_out[c0], p->ap_len[c0]);
    /* all-pass 2 */
    w = fmaf(apc, al1, s);
    r->ap[c1][r->ap_in[c1]] = w;
    s = fnmsubs(apc, w, al1);
    al1 = r->ap[c1][r->ap_out[c1]];
    r->ap_in[c1] = step(r->ap_in[c1], p->ap_len[c1]);
    r->ap_out[c1] = step(r->ap_out[c1], p->ap_len[c1]);
    /* the low-pass */
    s = s * 0.3f;
    s = fmaf(p->lp_coef, lp, s);
    lp = s;
    /* all-pass 3 */
    w = fmaf(apc, al2, s);
    r->ap[c2][r->ap_in[c2]] = w;
    s = fnmsubs(apc, w, al2);
    al2 = r->ap[c2][r->ap_out[c2]];
    r->ap_in[c2] = step(r->ap_in[c2], p->ap_len[c2]);
    r->ap_out[c2] = step(r->ap_out[c2], p->ap_len[c2]);
    /* wet and dry */
    const float dry = f4 * x;
    io[i] = f2i_trunc(fmaf(f3, s, dry));
  }
  r->comb_last[c0] = cl0;
  r->comb_last[c1] = cl1;
  r->comb_last[c2] = cl2;
  r->ap_last[c0] = al0;
  r->ap_last[c1] = al1;
  r->ap_last[c2] = al2;
  r->lp_last[ch] = lp;
}

void nax_reverb_hi_process(nax_reverb_hi* r, int32_t* left, int32_t* right, int32_t* surround)
{
  if (r->p.crosstalk != 0.0f)
  {
    const float t = 0.5f * r->p.crosstalk;
    crosstalk(left, right, t, 1.0f - t);
  }
  reverb_channel(r, left, 0);
  reverb_channel(r, right, 1);
  reverb_channel(r, surround, 2);
}

int nax_delay_init(nax_delay* d, const nax_delay_params* p)
{
  memset(d, 0, sizeof(*d));
  d->p = *p;
  for (int c = 0; c < 3; ++c)
  {
    d->line[c] = (int32_t*)calloc((p->frames[c] ? p->frames[c] : 1) * 160u, sizeof(int32_t));
    if (!d->line[c])
    {
      nax_delay_free(d);
      return 0;
    }
  }
  return 1;
}

void nax_delay_free(nax_delay* d)
{
  for (int c = 0; c < 3; ++c)
  {
    free(d->line[c]);
    d->line[c] = NULL;
  }
}

/* mullw then srawi 7 */
static int32_t mul7(int32_t a, int32_t b)
{
  return (int32_t)((uint32_t)a * (uint32_t)b) >> 7;
}

void nax_delay_process(nax_delay* d, int32_t* left, int32_t* right, int32_t* surround)
{
  int32_t* io[3] = {left, right, surround};
  for (int c = 0; c < 3; ++c)
  {
    int32_t* line = d->line[c] + d->idx[c] * 160u;
    for (int i = 0; i < 160; ++i)
    {
      const int32_t x = line[i];
      line[i] = (int32_t)((uint32_t)io[c][i] + (uint32_t)mul7(x, d->p.feedback[c]));
      io[c][i] = mul7(x, d->p.output[c]);
    }
    d->idx[c] = d->p.frames[c] ? (d->idx[c] + 1) % d->p.frames[c] : 0;
  }
}
