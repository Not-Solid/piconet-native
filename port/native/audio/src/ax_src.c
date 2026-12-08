/* The AX mixer's pitch conversion (ax_internal.h): a voice's input samples at its ratio to 32 output samples per
 * millisecond.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Sources: the ucode (srcSelect's three converters, the words they write back: 85 the fraction, 86-89 the four
 * newest inputs, oldest first); the recordings (the linear converter's sample pair and rounding, below). */
#include "ax_internal.h"

/* The four newest inputs (words 86-89, oldest first) and the 16-bit fraction (word 85). */
typedef struct history
{
  int16_t h[4];
  uint32_t frac;
} history;

static void history_load(history* x, const uint16_t pb[NAX_PB_WORDS])
{
  x->frac = pb[NAX_PB_SRC + 2];
  for (int i = 0; i < 4; i++)
    x->h[i] = (int16_t)pb[NAX_PB_SRC + 3 + i];
}

static void history_store(const history* x, uint16_t pb[NAX_PB_WORDS])
{
  pb[NAX_PB_SRC + 2] = (uint16_t)x->frac;
  for (int i = 0; i < 4; i++)
    pb[NAX_PB_SRC + 3 + i] = (uint16_t)x->h[i];
}

static void history_push(history* x, int16_t s)
{
  x->h[0] = x->h[1], x->h[1] = x->h[2], x->h[2] = x->h[3], x->h[3] = s;
}

/* Linear (srcSelect 1). For each output sample the fraction moves on by the ratio (words 83-84, 16.16); each whole
 * step takes one input sample; the output lies between the two OLDEST of the four newest inputs, floor
 * (recordings: exact over the corpus; the ucode's own reading interpolates between the two newest, see the notes'
 * "console would differ" list). */
static void src_linear(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS], int16_t out[AX_MS_SAMPLES])
{
  history x;
  history_load(&x, pb);
  const uint32_t ratio = (uint32_t)pb[NAX_PB_SRC] << 16 | pb[NAX_PB_SRC + 1];
  for (int i = 0; i < AX_MS_SAMPLES; i++) {
    x.frac += ratio;
    for (; x.frac >= 0x10000; x.frac -= 0x10000)
      history_push(&x, ax_accel_read(m, a, pb));
    out[i] = (int16_t)(x.h[0] + (int32_t)(((int64_t)(x.h[1] - x.h[0]) * x.frac) >> 16));
  }
  history_store(&x, pb);
}

/* No conversion (srcSelect 2; ucode reading, never measured): 32 inputs as they are; the fraction is kept. */
static void src_none(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS], int16_t out[AX_MS_SAMPLES])
{
  history x;
  history_load(&x, pb);
  for (int i = 0; i < AX_MS_SAMPLES; i++) {
    out[i] = ax_accel_read(m, a, pb);
    history_push(&x, out[i]);
  }
  history_store(&x, pb);
}

void ax_src_ms(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS], int16_t out[AX_MS_SAMPLES])
{
  switch (pb[NAX_PB_SRC_TYPE]) {
  case 1:
    src_linear(m, a, pb, out);
    break;
  case 2:
    ax_unsupported(m, AX_U_SRC_NONE);
    src_none(m, a, pb, out);
    break;
  default: /* 0, polyphase: its coefficients are the DSP's ROM, not available */
    ax_unsupported(m, AX_U_POLYPHASE);
    src_linear(m, a, pb, out);
    break;
  }
}

/* The control step's millisecond (nax_set_control): the fraction (word 85) and the input address move exactly as the
 * converter above moves them, one input per whole step (32 inputs with srcSelect 2), and nothing is decoded or
 * interpolated: words 86-89 (the inputs) stay as they are. */
void ax_src_ms_skip(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS])
{
  if (pb[NAX_PB_SRC_TYPE] == 2) {
    ax_unsupported(m, AX_U_SRC_NONE);
    for (int i = 0; i < AX_MS_SAMPLES; i++)
      ax_accel_skip(m, a, pb);
    return;
  }
  if (pb[NAX_PB_SRC_TYPE] != 1)
    ax_unsupported(m, AX_U_POLYPHASE);
  /* the 32 steps of the fraction: frac + 32 * ratio in all, one input per whole 0x10000 (the fraction is 16 bits as
   * the PB keeps it, the ratio at most 4.0, so the sum fits 32 bits) */
  const uint64_t sum = (uint64_t)pb[NAX_PB_SRC + 2] + (uint64_t)AX_MS_SAMPLES * ((uint32_t)pb[NAX_PB_SRC] << 16 | pb[NAX_PB_SRC + 1]);
  ax_accel_skip_n(m, a, pb, (uint32_t)(sum >> 16));
  pb[NAX_PB_SRC + 2] = (uint16_t)sum;
}
