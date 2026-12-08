/* One voice's control in the AX mixer (ax_internal.h): the PB read and written back, the per-millisecond updates,
 * running or not, and the order of the stages for each millisecond. Nothing here depends on the sample format or
 * the output rate: the sample source (ax_accel.c), the pitch conversion (ax_src.c) and the mix (ax_mix.c) do.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Sources: the ucode's command 3 (the PB loop) read as a description; the game library (fn_800224EC and
 * axrna_update_play read the write-back); the recordings (every written-back word, field by field). */
#include "ax_internal.h"

/* The per-millisecond updates (ucode): the data (at words 39-40) holds (word index, value) pairs, taken in order;
 * at the start of millisecond `ms`, the next pb[34 + ms] pairs are written into the PB. The ucode copies 0x80 bytes
 * of data, so at most 32 pairs in all. */
typedef struct updates
{
  const uint8_t* data;
  int used;
} updates;

static void updates_apply(nax_mixer* m, updates* u, uint16_t pb[NAX_PB_WORDS], int ms)
{
  const int n = pb[NAX_PB_UPDATES + ms];
  for (int k = 0; k < n && u->data && u->used < 32; k++, u->used++) {
    const uint16_t index = ax_get16(m, u->data + 4 * u->used), value = ax_get16(m, u->data + 4 * u->used + 2);
    if (index < AX_PB_DSP_WORDS)
      pb[index] = value;
    else
      ax_unsupported(m, AX_U_UPDATE_IDX);
  }
}

/* The inter-aural delay's shifts (words 30-31) step by one toward their targets (32-33) after each millisecond
 * (ucode). The delay itself is not done: L and R take the undelayed samples. */
static void itd_step(uint16_t pb[NAX_PB_WORDS])
{
  for (int k = 0; k < 2; k++) {
    const int16_t shift = (int16_t)pb[NAX_PB_ITD + 3 + k], target = (int16_t)pb[NAX_PB_ITD + 5 + k];
    if (shift > target)
      pb[NAX_PB_ITD + 3 + k] = (uint16_t)(shift - 1);
    else if (shift < target)
      pb[NAX_PB_ITD + 3 + k] = (uint16_t)(shift + 1);
  }
}

/* One PB through the list's five milliseconds (ucode): updates, then, while state (word 7) is 1, the samples, the
 * envelope and the mix. A voice that stops in a millisecond (its data ended, not looping) is mixed to the end of
 * that millisecond and not after. */
static void voice_run(nax_mixer* m, uint16_t pb[NAX_PB_WORDS], int32_t gain)
{
  updates u = {0, 0};
  int any = 0;
  for (int ms = 0; ms < AX_MS; ms++)
    any |= pb[NAX_PB_UPDATES + ms];
  if (any) {
    ax_unsupported(m, AX_U_UPDATES);
    u.data = ax_map(m, (uint32_t)pb[NAX_PB_UPDATES + 5] << 16 | pb[NAX_PB_UPDATES + 6], 0x80);
  }
  for (int ms = 0; ms < AX_MS; ms++) {
    updates_apply(m, &u, pb, ms);
    if (pb[NAX_PB_RUNNING] != 1)
      continue;
    m->stats.voice_ms_running++;
    ax_accel a;
    ax_accel_load(&a, pb);
    if (m->control) { /* the control step: every word the game reads back, nothing heard (nax_set_control) */
      ax_src_ms_skip(m, &a, pb);
      ax_accel_store(&a, pb);
      ax_envelope_ms_skip(pb);
      ax_mix_ms_skip(pb);
      if (pb[NAX_PB_ITD]) {
        ax_unsupported(m, AX_U_ITD);
        itd_step(pb);
      }
      continue;
    }
    int16_t s[AX_MS_SAMPLES];
    ax_src_ms(m, &a, pb, s);
    ax_accel_store(&a, pb);
    ax_envelope_ms(pb, s);
    ax_mix_ms(m, pb, s, ms * AX_MS_SAMPLES, gain);
    if (pb[NAX_PB_ITD]) {
      ax_unsupported(m, AX_U_ITD);
      itd_step(pb);
    }
  }
}

/* Command 3 (ucode): every PB of the chain from command 2's address, each read, run and written back (its first
 * 104 words, as the ucode copies them back) before the next, whose address is words 0-1 after the run. */
void ax_voices_run(nax_mixer* m)
{
  uint32_t addr = m->first_pb;
  for (int n = 0; addr; n++) {
    if (n == AX_MAX_PBS) {
      ax_unsupported(m, AX_U_CHAIN);
      return;
    }
    uint8_t* p = ax_map(m, addr, NAX_PB_WORDS * 2);
    if (!p)
      return;
    if (m->control && !m->cfg.pb_hook) {
      /* the control step: a voice that does not run and has no per-ms updates is left as it is (its write-back would
       * be the same words); only its link to the next PB is read */
      int idle = ax_get16(m, p + 2 * NAX_PB_RUNNING) != 1;
      for (int ms = 0; idle && ms < AX_MS; ms++)
        idle = ax_get16(m, p + 2 * (NAX_PB_UPDATES + ms)) == 0;
      if (idle) {
        m->stats.voices++;
        addr = (uint32_t)ax_get16(m, p) << 16 | ax_get16(m, p + 2);
        continue;
      }
    }
    uint16_t pb[NAX_PB_WORDS];
    for (int i = 0; i < NAX_PB_WORDS; i++)
      pb[i] = ax_get16(m, p + 2 * i);
    m->stats.voices++;
    if (m->cfg.pb_hook)
      m->cfg.pb_hook(m->cfg.hook_user, addr, pb, 0);
    /* (the control step mixes nothing: no gain is asked) */
    const int32_t gain = m->cfg.voice_gain && !m->control ? m->cfg.voice_gain(m->cfg.gain_user, addr, pb) : 32768;
    voice_run(m, pb, gain);
    for (int i = 0; i < AX_PB_DSP_WORDS; i++)
      ax_put16(m, p + 2 * i, pb[i]);
    if (m->cfg.pb_hook)
      m->cfg.pb_hook(m->cfg.hook_user, addr, pb, 1);
    addr = (uint32_t)pb[NAX_PB_NEXT_HI] << 16 | pb[NAX_PB_NEXT_HI + 1];
  }
}
