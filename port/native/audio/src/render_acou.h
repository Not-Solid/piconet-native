/* render_acou.h: baked acoustics in the sound renderer (acoustics-1, combo-1, bake-1; Options' "Acoustics", off by default:
 * app/app_sound_acou.h): the place around the listener put on the placed sounds (the machines' engines, the placed
 * one-shots): six early reflections from their directions and a late tail with the place's decay times, from the
 * course's bake (audio/acoustics/acou_bake.h) as the game's thread looks it up each list (app/app_sound_acou.c).
 *
 * The direct sound's path is not touched (no delay added to it): the reflections and the tail are made from a send of
 * the placed voices. Each early reflection is a sound from a direction, placed by the renderer's one placement
 * (combo-1, 2026-12-07): on headphones and on speakers it is a source of the renderer's own (render.c src_render, the
 * code that places a machine: head-related filters with the between-ears delay, or the speakers' panning), its
 * direction in the camera's frame as the machines' are; on plain stereo (Spatial audio Stereo, or a speaker choice played as stereo on 2 channels) a
 * constant-power pan on the main pair, as plain stereo has no placement. The tail (diffuse) goes to the main pair. A
 * blocked rival's direct sound is made duller and quieter on the voice, before the voice goes to its source, so it is
 * placed like any other. Off (no list with `on`): nothing here runs and every sample is as before.
 * Two levels (bake-1, nax_rnd_acou.level): 0 as acoustics-1 built it (the send at the mean of a voice's two main gains,
 * read from the 32 kHz timeline and from the reflections' line by linear interpolation), 1 the level the bake's record
 * asks (the send at the voice's power, as a placed source takes it; read through the renderer's own carry bank and
 * fractional delay, acou_kit). Nothing else differs between them.
 * Methods (sources in fzgx-docs agent_docs/acoustics-1/STATE.md): tapped delay line for the early reflections; the
 * tail a feedback delay network of 8 lines with a Householder matrix and per-line two-band decay filters (Jot and
 * Chaigne 1991).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef RENDER_ACOU_H
#define RENDER_ACOU_H
#include <stdint.h>

#include "nax/render.h"

#define ACOU_SLOTS 6 /* the early reflections (the track's right, left, up, down, ahead, behind) */

typedef struct acou_voice
{
  float w;               /* the voice's send (0: none) */
  float b, b_to;         /* how blocked its direct sound is now and where it goes (0 clear .. 1) */
  float gmin, lpmax;     /* at full blocking: the direct gain and the low-pass coefficient (32 kHz) */
  float lp48;            /* ... the low-pass coefficient at the mix's rate (the clean character's) */
  float z, z48;          /* the low-passes' states (32 kHz, the mix's rate) */
} acou_voice;

typedef struct acou_state acou_state;

/* (bake-1) the renderer's own interpolators, for the record's level (nax_rnd_acou.level 1): the carry from the 32 kHz
 * timeline (render.c's carry bank, the one the voices' and the sources' 32 kHz rings go through) and the fractional
 * delay (render.c's, the ears' delays) */
typedef struct acou_kit
{
  float (*carry)(const float* ring, int size, int64_t i, double f); /* a ring's band-limited sample at index i + f */
  int carry_back;          /* how far before i it reads (samples) */
  const float* fd;         /* the fractional delay's kernel by phase: fd_phases + 1 rows of fd_taps; for a read at
                            * t = i + p / fd_phases, row p's tap m weighs x[i - fd_taps / 2 + 1 + m] */
  int fd_taps, fd_phases;
} acou_kit;

/* `kit` NULL: the record's level falls back to the built one's interpolation (the send's power still taken) */
acou_state* acou_create(double rate, const acou_kit* kit);
void acou_destroy(acou_state* a);
/* a list's settings (the device's thread, as the list is applied) */
void acou_list(acou_state* a, const nax_rnd_acou* p);
/* a voice's send and blocking from its record (as the voice is placed) */
void acou_voice_place(const acou_state* a, acou_voice* v, const nax_rnd_voice_in* in);
/* the voice's sample `x` on the 32 kHz timeline at index `g`, at its main-bus level `level`, into the send */
void acou_send32(acou_state* a, int64_t g, float x);
/* (bake-1) the level the lists ask (nax_rnd_acou.level: 0 as built, 1 the record's) */
int acou_level(const acou_state* a);
/* the direct sound of a blocked voice on the 32 kHz timeline: quieter and duller (its blocking moves here, full in 64
 * ms); a clear voice's sample comes back as it is */
static inline float acou_occlude(acou_voice* v, float x)
{
  if (v->b == 0.0f && v->b_to == 0.0f)
    return x;
  const float d = v->b_to - v->b;
  v->b = d > 0.0005f ? v->b + 0.0005f : d < -0.0005f ? v->b - 0.0005f : v->b_to; /* (full in 64 ms at 32 kHz) */
  const float a = v->b * v->lpmax;
  v->z = x + a * (v->z - x);
  return v->z * (1.0f - v->b * (1.0f - v->gmin));
}
/* the same at the mix's rate (the clean character's samples; the blocking as the 32 kHz timeline moved it) */
static inline float acou_occlude48(acou_voice* v, float x)
{
  if (v->b == 0.0f)
  {
    v->z48 = x;
    return x;
  }
  const float a = v->b * v->lp48;
  v->z48 = x + a * (v->z48 - x);
  return v->z48 * (1.0f - v->b * (1.0f - v->gmin));
}
/* reflection `q`'s direction now, in the listener's frame (radians: az + right, el + up), and whether it sounds */
int acou_refl_dir(const acou_state* a, int q, float* az, float* el);
/* the reflections and the tail for `n` output samples: the send read at the 32 kHz timeline's places t32 + s * k
 * (s = 0 .. n-1). `refl`: each reflection's input for its source (added), or NULL: the reflections panned on the main
 * pair L, R; the tail always into L, R */
void acou_render(acou_state* a, double t32, double k, int n, float* L, float* R, float* const refl[ACOU_SLOTS]);
/* the game's own aux returns' gain for the next `n` samples: 1 exactly unless a list with `on` and `aux_mute` asks
 * them down (over 100 ms, and back up after) */
float acou_aux_gain(acou_state* a, int n);
/* is anything here running (a list with `on`, or a tail still sounding) */
int acou_active(const acou_state* a);
#endif
