/* nax/resample.h: a band-limited sample rate converter for the host's music players (app_sound.c's decks: Piconet TV's
 * bag, the Garage's Feather, the playlists, the preview), a track of the disc (ADX, 44,100 Hz) to the rate the music is
 * mixed at (the device's 32,000 Hz, or the game's lists' 32,028.47 Hz).
 *
 * A Kaiser-windowed sinc (beta 7.857: 80 dB stopband) folded into NAX_RS_PHASES phases, the coefficients between two
 * phases taken by linear interpolation. Cutoff under the lower rate's Nyquist so that nothing above it folds back:
 * for 44,100 -> 32,000 Hz 160 taps, -6 dB at 15.25 kHz, flat to 14.5 kHz, at least 80 dB down from 15.94 kHz (every
 * component that would alias is in the stopband). The game's own voices are not this (their AX converter is linear,
 * as the console's DSP is); this is the host's own playing only.
 *
 * Use: a table for the rate pair (nax_resample_table_get; built once, kept for the program's life), a resampler per
 * player (nax_resampler_reset, then nax_resampler_step per output frame: it pulls the input frames it needs through
 * `pull`). The resampler's output at a step is the input's time `delay` samples behind the newest frame pulled (half the
 * taps); nax_resampler_prime fills the history so that the first output stands at the first frame the caller pulls
 * after `lead` (a seek: the frames before the place in the history, as a continuous play would have them).
 * `step` (input frames an output frame) may be changed between two steps by a fraction of a percent: the sound's queue
 * (nax/queue.h) trims it to follow the two clocks; the table's cutoff stays where the rate pair put it.
 * Not thread-safe: one thread at a time (app_sound.c holds its players' lock).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NAX_RESAMPLE_H
#define NAX_RESAMPLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NAX_RS_PHASES 256
#define NAX_RS_MAX_TAPS 256

typedef struct nax_resample_table
{
  double in_rate, out_rate;
  double cutoff_hz;       /* the filter's -6 dB point */
  double pass_hz, stop_hz; /* its passband's edge and its stopband's (80 dB) */
  int taps;               /* even */
  double delay;           /* input samples between the newest pulled and the output's time: taps / 2 */
  float* coef;            /* (NAX_RS_PHASES + 1) x taps, oldest sample first */
} nax_resample_table;

/* The table for in_rate -> out_rate (built at its first ask, kept); NULL when the rates make no sense */
const nax_resample_table* nax_resample_table_get(double in_rate, double out_rate);
/* the taps for the pair, without building the table */
int nax_resample_taps(double in_rate, double out_rate);

typedef struct nax_resampler
{
  const nax_resample_table* t;
  double step, frac;
  int w, taps;
  float hist[2][2 * NAX_RS_MAX_TAPS];
} nax_resampler;

typedef void (*nax_resample_pull)(void* user, int16_t lr[2]);
/* empty history (silence before the first frame pulled) */
void nax_resampler_reset(nax_resampler* r, const nax_resample_table* t);
/* history filled: `taps` frames pulled now (the caller placed its source `taps / 2 - 1` frames before the frame the
 * first output is to stand at) */
void nax_resampler_prime(nax_resampler* r, nax_resample_pull pull, void* user);
/* one output frame (stereo, float, the input's scale) */
void nax_resampler_step(nax_resampler* r, nax_resample_pull pull, void* user, float out[2]);

#ifdef __cplusplus
}
#endif
#endif
