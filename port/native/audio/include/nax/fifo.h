/* nax/fifo.h: the recomp's way from the game's samples to the speakers, Dolphin's Mixer::MixerFifo (the recomp's core,
 * forks/recompcore Source/Core/AudioCommon/Mixer.cpp and Mixer.h, ported to C).
 *
 * The game's side pushes its samples and never waits; the speakers' side (the audio device's thread) pulls what it
 * needs. Between them a queue of granules: 256 samples each, windowed, overlapping by half, so the pull can jump in
 * the queue without a click. Two rules keep the queue's length near its target, the frames on their own clock:
 *   - too long (more than buffer_ms, Dolphin's AudioBufferSize, 80 ms by default): the pull jumps to half the queue
 *     behind the newest granule (Dequeue's "the queue has gotten too long");
 *   - empty while running (Dolphin's AudioFillGaps, on by default): the pull goes back half the queue and plays the
 *     last granules again, fading out if it has to loop again (Dequeue's gap fill, Mix's fade).
 * One pusher thread and one puller thread; the counters are for the log and the tests.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later (Dolphin's Mixer: GPL-2.0-or-later, Copyright Dolphin Emulator Project) */
#ifndef NAX_FIFO_H
#define NAX_FIFO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NAX_FIFO_GRANULE 256u   /* GRANULE_SIZE */
#define NAX_FIFO_QUEUE 256u     /* MAX_GRANULE_QUEUE_SIZE */
#define NAX_FIFO_BUFFER_MS 80u  /* MAIN_AUDIO_BUFFER_SIZE's default (Core/Config/MainSettings.cpp) */

typedef struct nax_fifo_pair {
    float l, r;
} nax_fifo_pair;

typedef struct nax_fifo_counts {
    uint32_t jumps;    /* the queue too long: the pull jumped back to half a queue */
    uint32_t fills;    /* the queue empty while running: the last granules again */
    uint32_t silent;   /* the queue empty while not running: silence */
    uint32_t drops;    /* the queue's ring full: a granule dropped (Dolphin's "should not happen") */
    uint32_t granules; /* granules the pull took */
} nax_fifo_counts;

typedef struct nax_fifo {
    /* the settings (nax_fifo_init) */
    double in_rate, out_rate;
    unsigned buffer_ms;
    int fill_gaps;
    /* the push side */
    nax_fifo_pair next[NAX_FIFO_GRANULE];
    size_t next_index;
    /* the pull side */
    uint32_t current_index;
    nax_fifo_pair front[NAX_FIFO_GRANULE], back[NAX_FIFO_GRANULE];
    float fade_volume;
    nax_fifo_pair quantization_error;
    /* between them (atomic) */
    size_t head, tail, granule_queue_size;
    int fading, looping, running;
    nax_fifo_counts counts;
    nax_fifo_pair queue[NAX_FIFO_QUEUE][NAX_FIFO_GRANULE];
} nax_fifo;

/* in_rate the game's samples a second, out_rate the pull's; buffer_ms and fill_gaps as Dolphin's settings */
void nax_fifo_init(nax_fifo *f, double in_rate, double out_rate, unsigned buffer_ms, int fill_gaps);
/* the game's side: frames stereo pairs, host order, left first; never waits */
void nax_fifo_push(nax_fifo *f, const int16_t *lr, size_t frames);
/* whether the game runs (Dolphin fills gaps only then: a paused or hidden game goes silent) */
void nax_fifo_set_running(nax_fifo *f, int running);
/* the speakers' side: frames stereo pairs out (Mixer::Mix: silence, then this fifo mixed in) */
void nax_fifo_pull(nax_fifo *f, int16_t *lr, size_t frames);
/* the granules queued now, and the counters so far */
size_t nax_fifo_depth(const nax_fifo *f);
nax_fifo_counts nax_fifo_counts_now(const nax_fifo *f);

#ifdef __cplusplus
}
#endif
#endif
