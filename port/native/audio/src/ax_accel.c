/* The AX mixer's sample source (ax_internal.h): the DSP's accelerator as the ucode uses it. Addresses in ARAM, the
 * end of the data and the loop, and decoding to 16-bit input samples (4-bit ADPCM, PCM16, PCM8).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Sources: the public GameCube DSP manual (GFDL 1.2+: the accelerator's registers, FORMAT's bits, the reset to the
 * start address past the end); the ucode (which PB words it loads into the accelerator and writes back, and its
 * sample-end handler); the recordings (the PCM16 read order and the wrap, the ADPCM arithmetic, see each function). */
#include "ax_internal.h"

void ax_accel_load(ax_accel* a, const uint16_t pb[NAX_PB_WORDS])
{
  a->format = pb[NAX_PB_FORMAT];
  a->start = (uint32_t)pb[NAX_PB_LOOP_HI] << 16 | pb[NAX_PB_LOOP_HI + 1];
  a->end = (uint32_t)pb[NAX_PB_END_HI] << 16 | pb[NAX_PB_END_HI + 1];
  a->cur = (uint32_t)pb[NAX_PB_CUR_HI] << 16 | pb[NAX_PB_CUR_HI + 1];
  for (int i = 0; i < 16; i++)
    a->coef[i] = (int16_t)pb[NAX_PB_ADPCM + i];
  a->gain = pb[NAX_PB_ADPCM + 16];
  a->pred_scale = pb[NAX_PB_PRED_SCALE];
  a->yn1 = (int16_t)pb[NAX_PB_YN1];
  a->yn2 = (int16_t)pb[NAX_PB_YN2];
}

void ax_accel_store(const ax_accel* a, uint16_t pb[NAX_PB_WORDS])
{
  pb[NAX_PB_CUR_HI] = (uint16_t)(a->cur >> 16);
  pb[NAX_PB_CUR_HI + 1] = (uint16_t)a->cur;
  pb[NAX_PB_PRED_SCALE] = a->pred_scale;
  pb[NAX_PB_YN1] = (uint16_t)a->yn1;
  pb[NAX_PB_YN2] = (uint16_t)a->yn2;
}

/* The end of the data (ucode, its sample-end handler): a voice that does not loop (word 55 not 1) stops (word 7 =
 * 0); a looping voice of type 0 takes its loop's decoder state (words 90-92); a looping stream (type 1) takes only
 * the loop's predictor and scale, keeps its history and counts the loop in word 103. */
static void at_end(ax_accel* a, uint16_t pb[NAX_PB_WORDS])
{
  if (pb[NAX_PB_LOOPING] != 1) {
    pb[NAX_PB_RUNNING] = 0;
    return;
  }
  a->pred_scale = pb[NAX_PB_ADPCM_LOOP];
  if (pb[NAX_PB_IS_STREAM] != 1) {
    a->yn1 = (int16_t)pb[NAX_PB_ADPCM_LOOP + 1];
    a->yn2 = (int16_t)pb[NAX_PB_ADPCM_LOOP + 2];
  } else
    pb[NAX_PB_LOOP_COUNTER]++;
}

/* An ADPCM frame's header: at the start of each 8-byte frame (address a multiple of 16 nibbles) the header byte is
 * the predictor and scale, and the address moves past it. It is taken as soon as the address reaches the frame, so
 * the written-back address and predictor are already the next frame's (recordings). */
static void adpcm_header(const nax_mixer* m, ax_accel* a)
{
  if (a->format == 0x00 && (a->cur & 15) == 0) {
    a->pred_scale = m->cfg.aram[(a->cur >> 1) & (m->cfg.aram_size - 1)];
    a->cur += 2;
  }
}

/* The ADPCM decoder's limit: symmetric, +-32767 (recordings: every list where a decoded sample overshoots is exact
 * only with -32767 as the low limit, not -32768; the hardware's own limit is not documented in the manual). */
static int16_t ax_adpcm_sat(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v); }

/* One 4-bit ADPCM sample (manual: the header byte's predictor and scale; recordings: the arithmetic: the predictor
 * sum, the nibble times 2^scale in Q11, rounded by +1024 then >> 11). */
static int16_t adpcm(const nax_mixer* m, ax_accel* a)
{
  const uint32_t mask = m->cfg.aram_size - 1;
  adpcm_header(m, a);
  const uint8_t byte = m->cfg.aram[(a->cur >> 1) & mask];
  const int nibble = (int)(a->cur & 1 ? byte & 15 : byte >> 4);
  const int32_t signed4 = nibble >= 8 ? nibble - 16 : nibble;
  const int k = (a->pred_scale >> 4) & 7;
  const int32_t scale = 1 << (a->pred_scale & 15);
  const int32_t v = ((signed4 * scale) << 11) + a->coef[2 * k] * a->yn1 + a->coef[2 * k + 1] * a->yn2;
  return ax_adpcm_sat((v + 1024) >> 11);
}

/* One PCM16 sample: big-endian at byte address 2 * cur (recordings), times the gain in 1/2048 (manual: FORMAT 0x0A's
 * gain scale; the game's voices carry 2048). */
static int16_t pcm16(const nax_mixer* m, const ax_accel* a)
{
  const uint32_t mask = m->cfg.aram_size - 1, at = (a->cur * 2) & mask;
  const int16_t raw = (int16_t)(m->cfg.aram[at] << 8 | m->cfg.aram[(at + 1) & mask]);
  return ax_sat16((int32_t)(((int64_t)raw * a->gain) >> 11));
}

/* One PCM8 sample (ucode reading, not measured): the byte as the high byte, times the gain in 1/2048. */
static int16_t pcm8(const nax_mixer* m, const ax_accel* a)
{
  const int8_t raw = (int8_t)m->cfg.aram[a->cur & (m->cfg.aram_size - 1)];
  return ax_sat16((int32_t)(((int64_t)raw * 256 * a->gain) >> 11));
}

/* The address after each sample, whatever the format: past the end it goes back to the start and the handler runs
 * (manual, ucode); then an ADPCM frame's header is taken at once (above). The control step (ax_accel_skip) and the
 * decoder (ax_accel_read) share it, so a voice's place is the same rule in both. */
static void accel_advance(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS])
{
  if (a->cur == a->end) {
    a->cur = a->start;
    at_end(a, pb);
  } else
    a->cur++;
  adpcm_header(m, a);
}

/* The control step's sample (nax_set_control): the address, the frame header's predictor, the end and the loop move
 * exactly as ax_accel_read moves them, and nothing is decoded (yn1 / yn2 stay as they are). */
void ax_accel_skip(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS])
{
  if (pb[NAX_PB_RUNNING] != 1)
    return;
  switch (a->format) {
  case 0x00:
    adpcm_header(m, a);
    break;
  case 0x0A:
    break;
  case 0x19:
    ax_unsupported(m, AX_U_PCM8);
    break;
  default:
    ax_unsupported(m, AX_U_FORMAT);
    break;
  }
  accel_advance(m, a, pb);
}

/* `n` samples of the control step at once: the same place ax_accel_skip reaches in n calls. Where the data's end may
 * come within the n (the address passes the end word) it goes sample by sample; otherwise the address moves in one
 * step: PCM16 and PCM8 by n, ADPCM by n samples over 14-sample frames whose 2-nibble headers are passed, the
 * predictor the last frame's header (as each frame's header is taken when the address reaches it). */
void ax_accel_skip_n(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS], uint32_t n)
{
  if (!n || pb[NAX_PB_RUNNING] != 1)
    return;
  if (a->format == 0x00) {
    adpcm_header(m, a); /* (a frame start the game set: taken first, as the first read takes it) */
    const uint32_t i = (a->cur & 15) - 2, total = i + n, frames = total / 14;
    const uint32_t to = (a->cur & ~15u) + 16u * frames + 2u + total % 14;
    if (!(a->cur <= a->end && a->end < to) && to > a->cur) {
      if (frames)
        a->pred_scale = m->cfg.aram[(((a->cur & ~15u) + 16u * frames) >> 1) & (m->cfg.aram_size - 1)];
      a->cur = to;
      return;
    }
  } else if ((a->format == 0x0A) && !(a->cur <= a->end && a->end < a->cur + n) && a->cur + n > a->cur) {
    a->cur += n;
    return;
  }
  for (uint32_t k = 0; k < n; k++)
    ax_accel_skip(m, a, pb);
}

int16_t ax_accel_read(nax_mixer* m, ax_accel* a, uint16_t pb[NAX_PB_WORDS])
{
  /* A voice that stopped at its end earlier in this millisecond reads silence for the rest of it; its address and
   * decoder history stay where the end left them (recordings; manual: "when there is no data left, returns 0"). */
  if (pb[NAX_PB_RUNNING] != 1)
    return 0;
  int16_t s;
  switch (a->format) {
  case 0x00:
    s = adpcm(m, a);
    break;
  case 0x0A:
    s = pcm16(m, a);
    break;
  case 0x19:
    ax_unsupported(m, AX_U_PCM8);
    s = pcm8(m, a);
    break;
  default:
    ax_unsupported(m, AX_U_FORMAT);
    s = 0;
    break;
  }
  /* the decoder's history follows every sample, whatever the format (manual: YN1, YN2) */
  a->yn2 = a->yn1;
  a->yn1 = s;
  accel_advance(m, a, pb);
  return s;
}
