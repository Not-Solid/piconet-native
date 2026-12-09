/* nax/render.h: the sound renderer (sound-4): the game's voices made on the sound device's own clock, at each pull of
 * the device, straight into the device's buffer. No queue of mixed sound.
 *
 * The game's thread keeps the game's sound library, driver and ticks as they are, with the AX mixer's control step
 * (nax_set_control) as the game's DSP: every word the game reads back is exact, and nothing is decoded or mixed
 * there. For each 5 ms command list the game's thread hands over a record (nax_rnd_list: each voice's parameter block
 * as the DSP reads it, which words the CPU wrote, the aux effects' settings) and the writes it made into ARAM; the
 * renderer makes the sound from those alone, with its own voices:
 *   - decoding as the console's accelerator does (the exact mixer's ax_accel_read: one address, loop and ADPCM rule),
 *   - a band-limited pitch conversion (Kaiser-windowed sinc, render.c "The pitch conversion"),
 *   - the envelope and the bus volumes ramped per sample, every change of level slew-limited (no clicks),
 *   - the main and aux buses at the output rate in floating point, the game's aux effects as host code from the
 *     decompilation's own effect functions (render_fx.c), a soft limiter instead of the console's hard clip.
 * Time: each record stands for 5 ms of the game (one AI list, 160 samples at 32028.47 Hz); the records of one field
 * (made at once at the field's end) are rendered one list apart from the first pull that can take them; a voice steps
 * at the console's pitch (ratio x 32028.47 Hz). Written from the decompilation (CC0), the public DSP manual, SPEC-ax.md,
 * textbooks (windowed-sinc interpolation, Kaiser windows). No emulator source.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NAX_RENDER_H
#define NAX_RENDER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum
{
  NAX_RND_VOICES = 64,   /* the AX library's voices */
  NAX_RND_PB_WORDS = 104, /* the PB words the DSP reads */
  NAX_RND_ARAM = 0x01000000, /* 16 MiB */
};

/* the mix's rate (the output is converted once from it to the device's) */
#define NAX_RND_MIX_RATE 48000.0
/* the console's AI rate: 108 MHz / 3372 (app_sound.c) */
#define NAX_AI_RATE (108000000.0 / 3372.0)

/* One voice in one list's record. */
typedef struct nax_rnd_voice_in
{
  uint8_t voice;          /* 0..63 */
  uint8_t placed;         /* where it comes from (surround): 0 nowhere (placeless: music, menus, ...), 1 an engine (a
                           * machine by its slot), 2 a one-shot placed by the game (app/app_sound_dir.c) */
  int16_t az;             /* (placed) its direction from the listener (the game's camera), 1/65536 of a turn: 0 ahead,
                           * +0x4000 right, -0x4000 left, +-0x8000 behind */
  int16_t el;             /* (placed) the elevation (the game's pitch angle in view space, the same units: + up) */
  uint16_t src;           /* (placed) the source: voices with the same key are one sound source (a machine: 1 + its
                           * index; a place of the game's one-shot pass: 0x100 + a serial), 0 none */
  float dist;             /* (placed) the distance in the game's units (metres) */
  uint8_t block;          /* (acoustics) how blocked the source is from the listener, 0 clear .. 255 */
  uint8_t pad[3];
  int32_t gain;           /* Q15: how much of the voice is heard (the player's mix, the menus' gate) */
  uint32_t mask[4];       /* bit w: PB word w was written by the CPU since the DSP's write-back before */
  uint16_t pb[NAX_RND_PB_WORDS]; /* the PB as the game's DSP reads it for this list (host order) */
} nax_rnd_voice_in;

/* An aux effect as the game has it set up (the decompilation's AXFX structs, read on the game's thread). */
enum
{
  NAX_FX_NONE = 0,
  NAX_FX_REVERB_STD, /* fn_80024E3C */
  NAX_FX_REVERB_HI,  /* fn_800243C4 */
  NAX_FX_CHORUS,     /* fn_80025504 */
  NAX_FX_DELAY,      /* fn_80025854 */
};
typedef struct nax_rnd_fx
{
  uint32_t kind;
  uint32_t ctx;            /* the struct's guest address (a new set-up: a new address or a new serial) */
  uint32_t serial;         /* the settings' hash (another set-up: another serial) */
  uint8_t off;             /* the struct's own "temporarily off" byte */
  uint8_t pad[3];
  /* reverb (std and hi): the lines' delays in 32 kHz samples (comb 0..8, all-pass 0..8), the coefficients; the
   * standard reverb's per channel: combs 2c, 2c+1, all-pass 2c, 2c+1, its pre-delay `predelay` 32 kHz samples, its
   * low-pass input and output scale the game's own constants (k_in, k_mix: read from the game, fn_800248D4's) */
  uint32_t comb_len[9], ap_len[9];
  float comb_coef[9], ap_coef, level, lp_coef, crosstalk;
  uint32_t predelay;
  float k_in, k_mix;
  /* delay: per channel (L, R, S) the line in 5 ms frames, feedback and output in 1/128 */
  uint32_t frames[3];
  int32_t feedback[3], output[3];
  /* chorus (fn_80025504, set up by fn_80025440): raw[0] the base delay (ms), raw[1] the variation, raw[2] the period
   * (ms), as the game's struct has them (+0x90, +0x94, +0x98) */
  uint32_t raw[4];
} nax_rnd_fx;

/* (acoustics: acoustics-1, combo-1, bake-1) the place around the listener for one list, from a course's baked acoustics,
 * as the game's thread looked it up (app/app_sound_acou.c, app/app_acou.cpp; the renderer's side: src/render_acou.c).
 * `on` 0: nothing (every sample as without it). Levels are against the placed sound as heard at `ref_m` metres. */
typedef struct nax_rnd_acou
{
  uint8_t on;
  uint8_t aux_mute;       /* 1: the game's own aux returns (its reverb) muted while this is on */
  uint8_t level;          /* (bake-1) 0: the reflections and tail at the level acoustics-1 built (the send takes the
                           * mean of a voice's two main gains, then two linear interpolations: 5-7 dB under the record
                           * on the bench's noise); 1: at the level the record asks (the send takes the voices' power,
                           * as a placed source does; the carry's bank from the 32 kHz timeline; band-limited reads of
                           * the reflections' line) */
  uint8_t pad;
  float er_ms[6];         /* the six early reflections (the track's right, left, up, down, ahead, behind): delays */
  float er_amp[6];        /* their amplitudes (mid band) */
  float er_tilt[6];       /* their high band against the mid (amplitude ratio) */
  float er_az[6], er_el[6]; /* where each comes from in the listener's frame (radians: az + right, el + up) */
  float t60[3];           /* the tail's decay time, seconds, low / mid / high band */
  float tail_amp, tail_tilt; /* the tail's amplitude (its energy's square root) and its high band against the mid */
  float ref_m;            /* the distance the levels stand for (a voice farther sends more, up to 4 times) */
  float speed;            /* (bake-1) the speed of sound's factor on the playback (0 or 1: as baked): every time the
                           * acoustics add is divided by it (the reflections' delays, the tail's pre-delay and its
                           * decay times); no level changes with it */
  float block_gain, block_lp; /* a blocked voice's direct gain and low-pass coefficient at full blocking */
} nax_rnd_acou;

/* One command list's record. */
typedef struct nax_rnd_list
{
  uint64_t number;        /* the list's number in its race */
  uint64_t burst;         /* the field it was made in: one field's lists share it */
  double pushed_ms;       /* when it was handed over (the producer's clock, nax_rnd_clock_ms) */
  uint64_t aram_log;      /* the ARAM log's write position when it was handed over: the writes it comes after */
  int32_t aram_swap;      /* >= 0: the whole-ARAM copy (the link's buffer index) to take before this list */
  uint8_t heard;          /* 0: applied without being heard (a load, a frame that shows nothing): the output fades */
  uint8_t resync;         /* 1: the voices are this record's alone (another race, the first record) */
  uint8_t click;          /* --sound-click-test: a 1 ms click at this list's start */
  uint8_t pad;
  nax_rnd_fx fx[2];       /* aux A, aux B */
  nax_rnd_acou acou;      /* (acoustics) */
  int n;
  nax_rnd_voice_in v[NAX_RND_VOICES];
} nax_rnd_list;

/* ---- the link from the game's thread (the producer) to the device's (the consumer): lock-free, one producer and
 * one consumer; the producer never waits (no room: the record is dropped and counted; the next record carries every
 * running voice whole, so the renderer heals). ---- */
typedef struct nax_rnd_link nax_rnd_link;
nax_rnd_link* nax_rnd_link_create(void);
void nax_rnd_link_destroy(nax_rnd_link* k);
/* (producer) a write into ARAM, logged for the renderer's own view; `aram` is the game's ARAM (whole), `dst` the
 * offset. A write too long for the log, or no room: the next record carries a whole-ARAM copy instead. */
void nax_rnd_link_aram(nax_rnd_link* k, const uint8_t* aram, uint32_t dst, uint32_t len);
/* (producer) a record; the link fills aram_log and aram_swap (a whole copy of `aram` when the log could not keep up,
 * when `resync` is set, or at the first record). 0: dropped (no room). */
int nax_rnd_link_push(nax_rnd_link* k, nax_rnd_list* l, const uint8_t* aram);
/* (producer) the counts: records pushed, dropped, ARAM bytes logged, whole copies */
typedef struct nax_rnd_link_counts
{
  uint64_t pushed, dropped, aram_bytes, aram_entries, aram_copies, aram_overflows;
} nax_rnd_link_counts;
nax_rnd_link_counts nax_rnd_link_counts_now(const nax_rnd_link* k);

/* ---- the renderer (the consumer's side) ---- */
typedef struct nax_rnd nax_rnd;
#define NAX_RND_HANDOFF_BINS 256
#define NAX_RND_HANDOFF_BIN_MS 0.5
/* (fidelity-1) the mix's headroom by stage, each at the mix's 48 kHz (the conversion's at the device's rate), full scale
 * 1, the largest channel of a frame: GAME the game's own mix on the main pair (its voices and its effects' returns, at
 * the output's level, before the console's compressor); ACOU with the acoustics' tail and (Stereo) reflections on the
 * main pair; COMP after the console's compressor (what Stereo hands the limiter); PLACED with Spatial audio's placed
 * sources and reflections (the limiter's input; on Stereo the same as COMP); CONV the conversion to the device's rate
 * before its clip (none when the device runs at the mix's rate). */
enum
{
  NAX_RND_HEAD_GAME,
  NAX_RND_HEAD_ACOU,
  NAX_RND_HEAD_COMP,
  NAX_RND_HEAD_PLACED,
  NAX_RND_HEAD_CONV,
  NAX_RND_HEAD_STAGES
};
typedef struct nax_rnd_head
{
  float peak;        /* the largest sample */
  uint64_t over;     /* frames over full scale */
  uint64_t moments;  /* separate moments over it (frames over it 100 ms or more apart are two) */
  uint64_t over09;   /* frames over 0.9 (the soft limiter's knee) */
  int64_t last;      /* (the last frame over full scale) */
} nax_rnd_head;
typedef struct nax_rnd_counts
{
  uint64_t lists, pulls, frames;
  uint64_t bursts, late_flushed;  /* lists applied at once (their field came before the last was done) */
  uint64_t hitches;               /* times no record came in time (the voices went on with their last settings) */
  uint64_t reanchored;            /* streams moved to the game's place (outside the lead's window, with a crossfade) */
  uint64_t reanchored_behind;     /* ... of them, ours behind the game's place (the rest: too far ahead) */
  uint64_t joins;                 /* running voices joined at the game's place, faded in (unheard, a resync, a drop) */
  uint64_t starts, stops, ghosts_stolen;
  uint64_t limiter_samples;       /* output samples the soft limiter bent */
  float peak;                     /* the largest output sample before the limiter (full scale 1) */
  uint64_t compressor_hits;       /* the console's compressor's falls (a sample at full scale) */
  uint64_t compressor_frames;     /* (the mix's frames, 48 kHz) under the compressor's gain (below 0 dB) */
  uint64_t resyncs, unheard_lists;
  uint64_t fx_unsupported;        /* lists with an effect not rendered (said once) */
  uint64_t silent_spans;          /* voice spans skipped: nothing of the voice heard (its input decoded only) */
  uint64_t placed_starts;         /* (surround) voices started or joined with a direction */
  uint64_t behind_frames;         /* (surround on) mix frames in which some voice's sound was off the front pair */
  uint64_t sources_opened;        /* (surround) sound sources given a place of their own (NAX_RND_SOURCES at once) */
  uint64_t sources_full;          /* ... voices left in plain stereo: every source's place was taken */
  uint32_t sources_most;          /* ... the most sources heard at once */
  uint64_t source_frames;         /* ... mix frames rendered for sources (one source's frame counts one) */
  uint64_t filter_moves;          /* ... head-related filter changes (each crossfaded over one sub-block) */
  uint64_t acou_refl_frames;      /* (acoustics) mix frames rendered for the reflections' sources */
  uint64_t acou_refl_moves;       /* ... their filter changes */
  uint64_t stream_writes;         /* the game's writes into a stream's ring */
  uint64_t stream_stale;          /* ... landing where we had read already (between the game's place and ours) */
  uint64_t stream_held;           /* ... held back until ours had passed the lap they write over (stream_hold) */
  uint64_t stream_held_full;      /* ... not held: no room (written at once) */
  double stream_stale_most_ms;    /* ... the most of one write read before it came, ms */
  double stream_write_rel_lo_ms, stream_write_rel_hi_ms; /* a write's start against the game's place, ms */
  double stream_write_len_ms;     /* the longest write, ms */
  double click_handoff_ms;        /* (--sound-click-test) the last click's push -> hand-off, ms */
  double click_offset_ms;         /* ... and its place in that pull's buffer, ms */
  uint64_t clicks;
  double last_lateness_ms;        /* the last field's first list: its hand-off minus its push, ms */
  double handoff_sum_ms, handoff_max_ms;  /* over fields: first list push -> its hand-off */
  uint64_t handoff_n;
  uint32_t handoff_bins[NAX_RND_HANDOFF_BINS]; /* the same by NAX_RND_HANDOFF_BIN_MS (the last: that and more) */
  /* (crackle-1) discontinuities at the renderer's output (the mix, after the limiter; the front pair or the ears): a
   * sample whose second difference passes NAX_RND_CK_RATIO times its RMS over the 10 ms before and after (judged 10 ms
   * later) and NAX_RND_CK_FLOOR of full scale, those closer than 5 ms one. A sound's own sharp attack out of silence
   * counts too. */
  uint64_t crackles;
  float crackle_most;             /* ... the largest second difference among them (full scale 1) */
  uint64_t crackle_most_frame;    /* ... where (the mix's frames, 48 kHz, from the renderer's start) */
  nax_rnd_head head[NAX_RND_HEAD_STAGES]; /* (fidelity-1) the headroom by stage (above) */
} nax_rnd_counts;
#define NAX_RND_CK_RATIO 8.0f
#define NAX_RND_CK_FLOOR 0.004f

/* `rate`: the device's rate (44100, 48000, ...). The renderer reads its records from `link` (NULL: records are given
 * with nax_rnd_apply, offline). */
nax_rnd* nax_rnd_create(double rate, nax_rnd_link* link);
void nax_rnd_destroy(nax_rnd* r);
/* (the device's thread) `frames` frames of nax_rnd_channels() channels into `lr` (interleaved, float, full scale +-1), at wall time `now_ms`
 * (the producer's clock): the records that have come are applied at their places (their field's first at the start
 * of this pull, the rest one list apart), the voices rendered, the effects, the limiter. */
void nax_rnd_pull(nax_rnd* r, float* lr, int frames, double now_ms);
/* (offline) one record applied now; then nax_rnd_render for the list's length (nax_rnd_list_frames) */
void nax_rnd_apply(nax_rnd* r, const nax_rnd_list* l, const uint8_t* aram);
/* (offline) an ARAM write made before the next nax_rnd_apply, into `aram` (the view given to nax_rnd_apply) or held
 * back while a stream still plays the lap it writes over */
void nax_rnd_aram_write(nax_rnd* r, uint8_t* aram, uint32_t dst, const uint8_t* bytes, uint32_t len);
void nax_rnd_render(nax_rnd* r, float* lr, int frames); /* (nax_rnd_channels() a frame) */
double nax_rnd_list_frames(const nax_rnd* r); /* one list at the output rate (rate / 200.18) */
/* The voices' character (any thread; changed by a 10 ms crossfade, nothing else moves: the same places, delay,
 * levels): 0 the clean conversion (the band-limited sinc from each voice's rate to the mix's), 1 the console's (each
 * voice linearly interpolated onto the AI's 32 kHz timeline as the console's DSP does, its high-end droop and its
 * fold-back included, then carried to the mix by the same sinc). `at_once`: before the first pull, no crossfade.
 * Created: 0. */
void nax_rnd_set_conversion(nax_rnd* r, int console, int at_once);
int nax_rnd_conversion(const nax_rnd* r);
nax_rnd_counts nax_rnd_counts_now(const nax_rnd* r);

/* ---- surround (surround-2: the positional sound) ----
 * The placed voices (nax_rnd_voice_in.placed) are put where the game says they are: the voices with the same source
 * key are one sound source, given a place of its own (NAX_RND_SOURCES at most; a voice beyond them stays plain stereo,
 * counted). A placed voice's own stereo leaves the main pair (the console's compressor still measures the console's
 * stereo, its one gain on every channel) and its power, sqrt(L^2 + R^2) of its main-bus levels (the game's level and
 * distance fade; the game's pan is replaced by the true direction), goes to its source. Each source's direction
 * (azimuth all the way round and elevation, in view space) glides toward the game's newest one (8 ms), and its distance
 * gives it the air's high-frequency loss (ISO 9613-1 at 4 kHz, a one-pole low-pass; on when NAX_RND_AIR is 1, off for
 * a way with the test flag NAX_SUR_NO_AIR).
 *   NAX_SUR_HEADPHONES (2 channels): binaural. Each source through the head-related filters of SADIE II's KU100
 *     (render_hrtf.h: a 5-degree grid, minimum phase, diffuse-field equalised) interpolated between the four nearest
 *     measured directions, and the between-ears time difference measured for those directions as a per-sample
 *     fractional delay of each ear (no comb from blending delays, no step: Hoffmann and Moller 2008 hear 5-9 us
 *     jumps; it glides every sub-block). The filters change after a move of 1 degree, crossfaded over one sub-block
 *     (32 frames, 0.67 ms). Added delay of the placed sounds:
 *     the fractional delay's half length, NAX_RND_HRTF_DELAY frames (0.125 ms); none for anything else.
 *   NAX_SUR_SPEAKERS (4, 6, 8 channels): amplitude panning by the true azimuth between the two nearest speakers of the
 *     device's layout, centre included (Pulkki's VBAP in two dimensions), spread over +-15 degrees (three directions,
 *     Pulkki's MDAP) so a source's colour does not change between a speaker and a phantom; toward overhead or below
 *     (the elevation's sine squared) it spreads to every speaker. Layouts (degrees, + right): 4 FL FR BL BR at
 *     -45 45 -135 135; 6 FL FR FC LFE BL BR at -30 30 0 - -110 110; 8 FL FR FC LFE BL BR SL SR at -30 30 0 - -145 145
 *     -100 100. No added delay.
 * Placeless voices (music, menus, the followed machine's own layers, split screen), the effects' returns and the host's
 * sound stay the main pair (the front pair on speakers), dry. The output's channels in SDL's order: 2 L R; 4 FL FR BL
 * BR; 6 FL FR FC LFE BL BR; 8 FL FR FC LFE BL BR SL SR (the LFE silent); the soft limiter is linked across the
 * speakers' channels (one gain), per channel on 2. With NAX_SUR_OFF the output is the plain stereo, sample for sample;
 * a change of way moves every voice within 2 ms (the levels' slew). */
#define NAX_RND_SOURCES 12
#define NAX_RND_HRTF_DELAY 6
#define NAX_RND_AIR 1 /* the air's loss by distance: 1 on (the default for every way), 0 off; the only switch for it */
enum
{
  NAX_SUR_OFF = 0,
  NAX_SUR_SPEAKERS = 1,
  NAX_SUR_HEADPHONES = 2,
  NAX_SUR_WAY = 0xFF,     /* (the way's bits; above them the flags) */
  NAX_SUR_NO_AIR = 0x100, /* (a test flag: --sound-surround headphones-noair) no air absorption by distance */
};
/* the output's channel count: 2, 4, 6 or 8 (others: 2). Before the first pull (made with the device: 2). */
void nax_rnd_set_channels(nax_rnd* r, int channels);
int nax_rnd_channels(const nax_rnd* r);
/* (any thread) the way: NAX_SUR_* (and its flags); speakers need more than 2 channels, headphones exactly 2 (else off).
 * A change moves each placed voice to its new place within 2 ms (the levels' slew): nothing else moves. */
void nax_rnd_set_surround(nax_rnd* r, int mode);
int nax_rnd_surround(const nax_rnd* r);
/* (tests) the placed voices now: how many, and the largest "behind" among them (0 ahead .. 1 straight behind) */
void nax_rnd_placed_now(const nax_rnd* r, int* placed, float* most_behind);
/* (tests) the sources now: how many have a place */
int nax_rnd_sources_now(const nax_rnd* r);
/* (tests) the first stream voice's lead over the game's place at its last record, ms (NaN: none) */
double nax_rnd_stream_lead_ms(const nax_rnd* r);
/* the output's level (the device thread's fade): 1 heard; the renderer fades to it over 5 ms */
void nax_rnd_set_level(nax_rnd* r, float level);
/* a line about something said once (an effect not rendered, ...), polled by the game's thread */
const char* nax_rnd_said(nax_rnd* r);
/* (tests, crackle-1: --sound-crackle-trace) each discontinuity counted (nax_rnd_counts.crackles) also said as a line:
 * where, how large, the output's level, the compressor and limiter, and what the renderer did in the 10 ms before it
 * (S a voice started by the game, J one joined running (faded in), G a voice's gain from its record changed by more
 * than a quarter, X a voice stopped or let go, A a stream moved to the game's place, L a record applied, H a stall,
 * C the compressor's fall). The lines wait in a ring the game's thread empties (nax_rnd_trace_take: 0 none). */
void nax_rnd_set_trace(nax_rnd* r, int on);
/* (tests, fidelity-1: --sound-headroom-trace) each moment some stage of the mix went over full scale (until 100 ms
 * without) also said as a line in the same ring, starting "headroom:": where, how long, each stage's largest sample and
 * frames over full scale in it, the compressor's gain at its start, the voices and placed sources heard */
void nax_rnd_set_headroom_trace(nax_rnd* r, int on);
/* (fidelity-1) the output's headroom (render.c HEAD_DB): wherever the output is not the console's own mix (Console
 * sound off, Spatial audio Headphones or speakers, Acoustics on) the same sound 3.5 dB lower before the limiter (4.3 dB
 * while the acoustics run on Stereo), so the game's own peaks stay under full scale; with Console sound on, Stereo and
 * Acoustics off nothing changes. Created on; 0 (tests: --sound-headroom-off): the levels before it. */
void nax_rnd_set_headroom(nax_rnd* r, int on);
int nax_rnd_trace_take(nax_rnd* r, char* out, int n);
uint64_t nax_rnd_trace_lost(const nax_rnd* r);

/* the shared clock (ms, monotonic) */
double nax_rnd_clock_ms(void);

#ifdef __cplusplus
}
#endif

#endif
