/* nax/queue.h: the sound's queue from the game's mixer to the speakers.
 *
 * The game's thread pushes the mixer's frames as it makes them (today 160 stereo frames a command list at the AI's
 * 32028.47 Hz, three or four lists at each field's end) and never waits; the audio device's thread pulls whatever its
 * device asks for, on the device's own clock, at the rate the stream was opened at (32000 Hz today; SDL converts that
 * to the device's). The queue converts between the two rates and keeps the time from a push to the device near a
 * target (NAX_FIFO_BUFFER_MS), without a click:
 *   - a small rate trim (at most NAX_QUEUE_TRIM_PPM) follows the two clocks' difference: no waveform is ever cut;
 *   - a queue far too short (the game slower than real time) gets a short piece repeated, one far too long gets a
 *     piece skipped; each change of place is a 5 ms crossfade at the best-matching point (waveform similarity);
 *   - running dry while the game runs (its thread stalled), the last piece is repeated so the gap is bridged, and
 *     after a few pieces it fades to silence; from silence it fades in again once a full target is queued;
 *   - not running (paused, hidden, loading, the end): a 5 ms fade out, then exact silence; what was queued is let go.
 * One producer thread, one consumer thread, no lock: the push only copies and returns. The rates and the push size
 * are the caller's (an enhanced mode may push 48 kHz frames): nothing here assumes 32 kHz.
 *
 * Written fresh (clean-fifo-1, 2026-12-06) from the callers' needs and textbook signal processing: our own
 * band-limited converter (nax/resample.h), raised-cosine overlap-add crossfades, and the splice point chosen by the
 * best normalized cross-correlation (the idea of WSOLA, Verhelst and Roelands 1993). The design and its reasons:
 * handbook/app.md ("The sound's queue").
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NAX_QUEUE_H
#define NAX_QUEUE_H

#include <stddef.h>
#include <stdint.h>

#include "nax/resample.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The target: the time from a push to the device's hand-off, measured, in ms; the caller gives it (nax_queue_config).
 * The program takes one field and one device period (app_sound.c, sound-2: 27 ms on a 10 ms WASAPI device); this is
 * the default when the device's period is not known, and what SDL's dummy device (23 ms periods) gets by that rule.
 * 40 since 2026-12-06: the removed queue, built with 80 here, measured 51 ms from push to hand-off (black box,
 * handbook/app.md). */
#ifndef NAX_FIFO_BUFFER_MS
#define NAX_FIFO_BUFFER_MS 40
#endif

#define NAX_QUEUE_CAP 65536        /* frames the ring holds (1.36 s at 48 kHz, 2.05 s at 32 kHz): a power of two */
#define NAX_QUEUE_SEAMS 16          /* breaks in the input (a push refused for room) pending at once */
#define NAX_QUEUE_TRIM_PPM 3000     /* the rate trim's limit: 0.3 % (5 cents) */

typedef struct nax_queue_config
{
  double in_rate;    /* the pushed frames' rate (the game's: 108e6 / 3372 = 32028.47 Hz) */
  double out_rate;   /* the pulled frames' rate (the stream's: 32000 Hz) */
  int target_ms;     /* NAX_FIFO_BUFFER_MS */
  int push_frames;   /* the frames of one push as the producer makes them (160): a pull's view of the producer's step */
} nax_queue_config;

enum
{
  NAX_QUEUE_SILENT = 0,   /* silence fed: not running, or waiting for a target's worth after a start or a long gap */
  NAX_QUEUE_PLAYING = 1,
  NAX_QUEUE_FILLING = 2,  /* ran dry while the game runs: the last piece repeated (fading after the first) */
};

/* The counts so far (the device thread's, read on any thread; each one is read whole, not the set at one instant) */
typedef struct nax_queue_counts
{
  uint64_t pushed;      /* input frames taken */
  uint64_t dropped;     /* input frames refused: no room (the device stopped asking for over a second) */
  uint64_t pulled;      /* output frames handed to the device */
  uint64_t silent;      /* output frames of silence among them */
  uint64_t filled;      /* input frames played again to fill gaps */
  uint32_t gaps;        /* times it ran dry while the game ran */
  uint32_t repeats;     /* pieces played again to lengthen a short queue */
  uint32_t cuts;        /* pieces skipped to shorten a long queue */
  uint32_t seams;       /* crossfades over a break in the input */
  uint32_t starts;      /* fades in from silence */
  int32_t trim_ppm;     /* the rate trim now (+: read faster, the queue was long) */
  int32_t state;        /* NAX_QUEUE_SILENT, _PLAYING or _FILLING */
} nax_queue_counts;

typedef struct nax_queue_cursor
{
  uint64_t pos;         /* the next input frame it reads */
  float gain, gain_step;
  int silent;           /* reads zeros */
} nax_queue_cursor;

/* Whole for a static instance; its members are the queue's own. */
typedef struct nax_queue
{
  nax_queue_config cfg;
  /* the producer's (written by it alone) */
  uint64_t wr;                        /* frames written so far */
  uint64_t seam_at[NAX_QUEUE_SEAMS];  /* where a push after a refused one began */
  uint32_t seam_w;
  int running;
  int seam_next;                      /* the next accepted push starts a seam */
  /* the consumer's, published */
  uint64_t rd;                        /* the next frame it plays (the depth's reference) */
  uint64_t keep;                      /* the oldest frame it may still read (the producer leaves it) */
  uint32_t seam_r;
  nax_queue_counts n;                 /* the counts as published (pushed, dropped: the producer's) */
  nax_queue_counts own;               /* the consumer's, published at each pull's end */
  /* the consumer's own */
  int mode, stopping, dry;
  nax_queue_cursor cur;               /* the stream playing (during a crossfade: the one faded in) */
  nax_queue_cursor old;               /* during a crossfade: the one faded out */
  int xf_k, xf_len;                   /* crossfade progress */
  uint64_t fresh;                     /* the first frame never played */
  uint64_t floor;                     /* the oldest frame a jump back may reach (after a flush or a seam) */
  uint64_t lim;                       /* the pull's snapshot of wr */
  uint32_t seam_lim;                  /* the pull's snapshot of seam_w */
  int run_now;                        /* the pull's snapshot of running */
  double depth_avg;                   /* the smoothed depth, input frames */
  double since_splice;                /* input frames read since the last repeat or cut */
  int xfade, piece, search, hist;     /* in input frames: 5 ms, 20 ms, 5 ms, 128 ms */
  double target, low, low_now, high, too_far;   /* in input frames: low on the smoothed depth, low_now on a pull's */
  uint64_t dry_lim;                   /* wr at the last repeat while dry */
  double nominal;                     /* in_rate / out_rate */
  nax_resampler rs;
  int16_t ring[2 * NAX_QUEUE_CAP];
} nax_queue;

/* 0, or -1 when the rates or the target make no sense (or need a ring larger than NAX_QUEUE_CAP). Not running. */
int nax_queue_init(nax_queue* q, const nax_queue_config* cfg);

/* the producer's thread */
void nax_queue_set_running(nax_queue* q, int running);
void nax_queue_push(nax_queue* q, const int16_t* lr, size_t frames);

/* the consumer's thread: `frames` stereo frames at out_rate, always filled */
void nax_queue_pull(nax_queue* q, int16_t* lr, size_t frames);

/* any thread: the frames queued ahead of the reader, as time at in_rate; the time from a push to the hand-off is this
 * plus the converter's delay (nax_queue_delay_ms) */
double nax_queue_depth_ms(const nax_queue* q);
double nax_queue_delay_ms(const nax_queue* q);
nax_queue_counts nax_queue_counts_now(const nax_queue* q);

#ifdef __cplusplus
}
#endif
#endif
