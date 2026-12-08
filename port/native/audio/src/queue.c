/* queue.c: the sound's queue from the game's mixer to the speakers (nax/queue.h). Written fresh (clean-fifo-1).
 *
 * The ring: frames by 64-bit indices that only grow; the producer writes `wr`, the consumer `rd` and `keep` (the
 * oldest frame it may still read: the history it repeats from). The consumer reads through cursors (a place, a gain
 * and its ramp) and changes place only by a crossfade of `xfade` frames from the old cursor to the new one. Its frames
 * go through the band-limited converter (nax/resample.h) whose step is the rates' ratio with a small trim.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "nax/queue.h"

#include <math.h>
#include <string.h>

#define LOAD(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
#define PEEK(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define POKE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELAXED)

#define MASK ((uint64_t)NAX_QUEUE_CAP - 1)
static const double Q_PI = 3.14159265358979323846;

#define XFADE_MS 5.0
#define PIECE_MS 20.0
#define SEARCH_MS 5.0
#define HIST_MS 128.0
#define SMOOTH_S 0.25       /* the depth's smoothing time constant */
#define MAX_XFADE 1024      /* frames (5 ms up to 204 kHz) */

/* ---- the producer ---- */

void nax_queue_set_running(nax_queue* q, int running)
{
  STORE(q->running, running ? 1 : 0);
}

void nax_queue_push(nax_queue* q, const int16_t* lr, size_t frames)
{
  if (!frames)
    return;
  const uint64_t wr = q->wr, keep = LOAD(q->keep);
  const uint32_t sw = q->seam_w, sr = LOAD(q->seam_r);
  if (wr - keep + frames > NAX_QUEUE_CAP || (q->seam_next && sw - sr >= NAX_QUEUE_SEAMS))
  {
    /* no room: the consumer has not read for over a second. The push is let go and the next one taken starts a seam
     * (a break the consumer crossfades over) */
    q->seam_next = 1;
    POKE(q->n.dropped, PEEK(q->n.dropped) + frames);
    return;
  }
  if (q->seam_next)
  {
    q->seam_at[sw % NAX_QUEUE_SEAMS] = wr;
    STORE(q->seam_w, sw + 1);   /* (before wr: a consumer that sees the frames sees the seam) */
    q->seam_next = 0;
  }
  const uint64_t at = wr & MASK;
  const size_t first = frames < NAX_QUEUE_CAP - at ? frames : (size_t)(NAX_QUEUE_CAP - at);
  memcpy(q->ring + 2 * at, lr, first * 4);
  if (first < frames)
    memcpy(q->ring, lr + 2 * first, (frames - first) * 4);
  STORE(q->wr, wr + frames);
  POKE(q->n.pushed, PEEK(q->n.pushed) + frames);
}

/* ---- the consumer ---- */

static void ring_at(const nax_queue* q, uint64_t i, float o[2])
{
  if (i >= q->lim)
  {
    /* (never in normal play: a fade that outlives the frames there are holds the last one, so it ends without a step) */
    if (!q->lim)
    {
      o[0] = o[1] = 0;
      return;
    }
    i = q->lim - 1;
  }
  const int16_t* s = q->ring + 2 * (i & MASK);
  o[0] = s[0], o[1] = s[1];
}

static void cursor_read(const nax_queue* q, nax_queue_cursor* c, float o[2])
{
  if (c->silent)
  {
    o[0] = o[1] = 0;
    return;
  }
  ring_at(q, c->pos, o);
  o[0] *= c->gain, o[1] *= c->gain;
  c->pos++;
  if (c->gain_step != 0.0f)
  {
    c->gain += c->gain_step;
    if (c->gain <= 0.0f)
      c->gain = 0.0f, c->gain_step = 0.0f;
    else if (c->gain >= 1.0f)
      c->gain = 1.0f, c->gain_step = 0.0f;
  }
}

/* The place in [lo, hi] where `len` frames best match those from `a` on (the normalized cross-correlation of the two
 * channels' sum), so the crossfade joins two waveforms in phase. Quiet material: the nominal place. */
static uint64_t align(const nax_queue* q, uint64_t a, uint64_t lo, uint64_t hi, uint64_t nominal, int len)
{
  float am[MAX_XFADE];
  double ea = 0;
  for (int k = 0; k < len; k++)
  {
    float f[2];
    ring_at(q, a + (uint64_t)k, f);
    am[k] = f[0] + f[1];
    ea += (double)am[k] * am[k];
  }
  if (ea < 16.0 * len)   /* (an RMS under 2: nothing to match) */
    return nominal < lo ? lo : nominal > hi ? hi : nominal;
  uint64_t best = nominal < lo ? lo : nominal > hi ? hi : nominal;
  double best_score = -2.0;
  for (uint64_t b = lo; b <= hi; b++)
  {
    double dot = 0, eb = 0;
    for (int k = 0; k < len; k++)
    {
      float f[2];
      ring_at(q, b + (uint64_t)k, f);
      const float m = f[0] + f[1];
      dot += (double)am[k] * m;
      eb += (double)m * m;
    }
    const double score = dot / sqrt(ea * eb + 1.0);
    if (score > best_score)
      best_score = score, best = b;
  }
  return best;
}

static void crossfade_to(nax_queue* q, nax_queue_cursor to, int len)
{
  q->old = q->cur;
  q->cur = to;
  q->xf_k = 0;
  q->xf_len = len < 1 ? 1 : len;
  q->since_splice = 0;
}

/* a change of place by a crossfade to the best match near `nominal` (within the search, never before `floor`, and
 * with the crossfade's frames there); 0 when there is no such place */
static int jump(nax_queue* q, int64_t nominal, uint64_t hi_limit, float gain, float gain_step)
{
  int64_t lo = nominal - q->search, hi = nominal + q->search;
  if (lo < (int64_t)q->floor)
    lo = (int64_t)q->floor;
  if (hi > (int64_t)hi_limit)
    hi = (int64_t)hi_limit;
  if (lo > hi || hi < 0)
    return 0;
  const uint64_t b = align(q, q->cur.pos, (uint64_t)lo, (uint64_t)hi, nominal < 0 ? 0 : (uint64_t)nominal, q->xfade);
  const nax_queue_cursor to = {b, gain, gain_step, 0};
  crossfade_to(q, to, q->xfade);
  return 1;
}

static void fade_to_silence(nax_queue* q)
{
  const nax_queue_cursor to = {q->cur.pos, 1.0f, 0.0f, 1};
  crossfade_to(q, to, q->xfade);
}

static void go_silent(nax_queue* q)
{
  /* (the gain already at 0: nothing changes in what is heard) */
  q->cur.silent = 1;
  q->cur.pos = q->fresh;
  q->cur.gain = 1.0f, q->cur.gain_step = 0.0f;
  q->mode = NAX_QUEUE_SILENT;
  q->dry = 0;
}

static int seam_pending(const nax_queue* q, uint64_t* at)
{
  if (q->seam_r == q->seam_lim)
    return 0;
  *at = q->seam_at[q->seam_r % NAX_QUEUE_SEAMS];
  return 1;
}

/* from silence: a fade in at max(the reader, newest - target - half this pull), after any break there (the depth at
 * the pull's middle is then the target) */
static void land(nax_queue* q, double half_pull)
{
  uint64_t s = q->cur.pos;
  const uint64_t t = (uint64_t)(q->target + half_pull);
  if (q->lim - s > t)
    s = q->lim - t;
  uint64_t at;
  while (seam_pending(q, &at) && at <= s + (uint64_t)q->xfade)
  {
    if (at > s)
      s = at;
    q->floor = q->floor > at ? q->floor : at;
    q->seam_r++;
  }
  if (q->floor > s)
    s = q->floor;
  const nax_queue_cursor to = {s, 1.0f, 0.0f, 0};
  q->cur.silent = 1;
  crossfade_to(q, to, q->xfade);
  q->mode = NAX_QUEUE_PLAYING;
  q->stopping = 0;
  q->dry = 0;
  q->fresh = q->fresh > s ? q->fresh : s;
  q->depth_avg = (double)(q->lim - s) - half_pull;
  q->own.starts++;
}

/* ran dry while the game runs: the last piece again (the first at full level, then fading), then silence */
static void on_dry(nax_queue* q)
{
  if (q->mode != NAX_QUEUE_FILLING)
  {
    q->mode = NAX_QUEUE_FILLING;
    q->own.gaps++;
    q->dry = 0;
  }
  if (q->cur.gain <= 0.0f)
  {
    go_silent(q);
    return;
  }
  if (q->dry < 0)   /* (sinking: no place to repeat from; the gain falls to 0) */
    return;
  /* new frames since the last repeat: the game is slow, not stopped. The repeats go on at full level (a time stretch);
   * none since: it stalled, and the second and later repeats fade out */
  const int moving = q->dry > 0 && q->lim > q->dry_lim;
  if (moving)
    q->dry = 0;
  q->dry_lim = q->lim;
  q->dry++;
  const float step = q->dry >= 2 ? -1.0f / (2.0f * (float)q->piece) : q->cur.gain < 1.0f ? 1.0f / (float)q->xfade : 0.0f;
  const uint64_t pos = q->cur.pos;
  if (pos < (uint64_t)q->xfade || !jump(q, (int64_t)pos - q->piece, pos - (uint64_t)q->xfade, q->cur.gain, step))
  {
    q->dry = -1;
    q->cur.gain_step = -1.0f / (float)q->xfade;
  }
}

/* before each input frame, when no crossfade runs: the stop, a break, running dry, coming back */
static void decide(nax_queue* q)
{
  if (q->mode == NAX_QUEUE_SILENT)
    return;
  if (!q->run_now)
  {
    if (!q->stopping)
    {
      q->stopping = 1;
      fade_to_silence(q);
    }
    return;
  }
  if (q->mode == NAX_QUEUE_FILLING && q->cur.gain <= 0.0f)
  {
    go_silent(q);   /* (faded out while still reading: silence, and wait for a target's worth) */
    return;
  }
  uint64_t lim = q->lim, at;
  if (seam_pending(q, &at))
  {
    if (q->cur.pos >= at)
    {
      q->floor = q->floor > at ? q->floor : at;   /* (jumped past it) */
      q->seam_r++;
    }
    else if (q->cur.pos + (uint64_t)q->xfade >= at && q->lim >= at + (uint64_t)q->xfade + 1)
    {
      const nax_queue_cursor to = {at, q->cur.gain, q->cur.gain_step, 0};
      crossfade_to(q, to, (int)(at - q->cur.pos));
      q->floor = at;
      q->seam_r++;
      q->own.seams++;
      return;
    }
    else if (q->lim < at + (uint64_t)q->xfade + 1)
      lim = at;   /* (only the frames before the break count until enough are there after it) */
  }
  const uint64_t avail = lim > q->cur.pos ? lim - q->cur.pos : 0;
  if (avail <= (uint64_t)q->xfade + 1)
  {
    on_dry(q);
    return;
  }
  if (q->mode == NAX_QUEUE_FILLING && lim >= q->fresh + (uint64_t)(q->target - q->low_now))
  {
    /* the game's frames are back: the reader goes on into them (the repeat ran up to them, no break) */
    q->mode = NAX_QUEUE_PLAYING;
    q->dry = 0;
    if (q->cur.gain < 1.0f)
      q->cur.gain_step = 1.0f / (float)q->xfade;
    q->depth_avg = (double)(lim - q->cur.pos);
  }
}

static void src_next(void* user, int16_t lr[2])
{
  nax_queue* q = (nax_queue*)user;
  if (!q->xf_len)
    decide(q);
  float b[2];
  cursor_read(q, &q->cur, b);
  if (q->xf_len)
  {
    float a[2];
    cursor_read(q, &q->old, a);
    const float w = (float)(0.5 - 0.5 * cos(Q_PI * (q->xf_k + 0.5) / q->xf_len));
    b[0] = a[0] + w * (b[0] - a[0]);
    b[1] = a[1] + w * (b[1] - a[1]);
    if (++q->xf_k >= q->xf_len)
    {
      q->xf_len = 0;
      if (q->cur.silent)
      {
        q->mode = NAX_QUEUE_SILENT;
        q->stopping = 0;
        q->dry = 0;
      }
    }
  }
  if (!q->cur.silent && q->cur.pos > q->fresh)
    q->fresh = q->cur.pos;
  if (q->mode == NAX_QUEUE_FILLING)
    q->own.filled++;
  q->since_splice += 1.0;
  for (int c = 0; c < 2; c++)
  {
    const long v = lrintf(b[c]);
    lr[c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
  }
}

/* once a pull, playing: the rate's trim and the coarse corrections, on the smoothed depth */
static void control(nax_queue* q, size_t frames)
{
  const double in_frames = (double)frames * q->rs.step;
  const double d = (double)(q->lim - q->cur.pos) - 0.5 * in_frames;   /* (the depth at the pull's middle) */
  double a = in_frames / (SMOOTH_S * q->cfg.in_rate);
  a = a > 1.0 ? 1.0 : a;
  q->depth_avg += a * (d - q->depth_avg);
  const double span = q->cfg.target_ms * q->cfg.in_rate / 1000.0;
  const double lim = NAX_QUEUE_TRIM_PPM * 1e-6;
  double trim = 4.0 * lim * (q->depth_avg - q->target) / span;   /* (full trim a quarter of the target off) */
  trim = trim > lim ? lim : trim < -lim ? -lim : trim;
  q->rs.step = q->nominal * (1.0 + trim);
  q->own.trim_ppm = (int32_t)lrint(trim * 1e6);
  if (q->xf_len || q->mode != NAX_QUEUE_PLAYING || q->since_splice < q->piece + q->xfade)
    return;
  uint64_t at;
  const int seam = seam_pending(q, &at);
  const uint64_t pos = q->cur.pos, ahead = q->lim - pos;
  /* the trim past half its range: when the clocks differ by more than the trim can follow (SDL's dummy device runs
   * 1.4 % slow) the pieces do the rest from three quarters of a piece off the target, so a piece lands a quarter piece
   * short of it, never on the other mark (a cut then a repeat, back and forth) */
  const double low = trim <= -0.5 * lim ? q->target - 0.75 * q->piece : q->low;
  const double high = trim >= 0.5 * lim ? q->target + 0.75 * q->piece : q->high;
  if (!seam && (double)ahead > q->too_far)
  {
    /* far too long (after the device stopped asking, or a burst): straight back to the target */
    const int64_t to = (int64_t)(q->lim - (uint64_t)q->target);
    if (jump(q, to, q->lim - (uint64_t)q->xfade - 1, q->cur.gain, q->cur.gain_step))
    {
      q->own.cuts++;
      q->depth_avg = q->target;
    }
  }
  else if ((q->depth_avg < low || (d < q->low_now && q->depth_avg < q->target)) && pos >= (uint64_t)q->xfade)
  {
    if (jump(q, (int64_t)pos - q->piece, pos - (uint64_t)q->xfade, q->cur.gain, q->cur.gain_step))
    {
      q->own.repeats++;
      q->depth_avg += (double)(pos - q->cur.pos);
    }
  }
  else if (q->depth_avg > high && d > high && !seam && ahead > (uint64_t)(q->piece + q->search + 2 * q->xfade + 1))
  {
    if (jump(q, (int64_t)pos + q->piece, q->lim - (uint64_t)q->xfade - 1, q->cur.gain, q->cur.gain_step))
    {
      q->own.cuts++;
      q->depth_avg -= (double)(q->cur.pos - pos);
    }
  }
}

void nax_queue_pull(nax_queue* q, int16_t* lr, size_t frames)
{
  /* the order: frames, then breaks, then running (a "not running" seen here was set before those frames came) */
  q->lim = LOAD(q->wr);
  q->seam_lim = LOAD(q->seam_w);
  q->run_now = LOAD(q->running);
  if (!q->run_now && q->mode == NAX_QUEUE_SILENT && !q->xf_len)
  {
    /* stopped and silent: what is queued is stale, let go */
    q->cur.pos = q->fresh = q->floor = q->lim;
    q->seam_r = q->seam_lim;
  }
  else if (q->run_now && q->mode == NAX_QUEUE_SILENT && !q->xf_len && q->lim >= q->cur.pos &&
           (double)(q->lim - q->cur.pos) >= q->target + 0.5 * (double)frames * q->nominal)
    land(q, 0.5 * (double)frames * q->nominal);
  if (q->mode == NAX_QUEUE_PLAYING && q->run_now)
    control(q, frames);
  for (size_t i = 0; i < frames; i++)
  {
    if (q->mode == NAX_QUEUE_SILENT && !q->xf_len)
      q->own.silent++;
    float o[2];
    nax_resampler_step(&q->rs, src_next, q, o);
    for (int c = 0; c < 2; c++)
    {
      const long v = lrintf(o[c]);
      lr[2 * i + c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
  }
  q->own.pulled += frames;
  q->own.state = q->mode;
  /* publish: the reader's place, the oldest frame still wanted, the counts */
  uint64_t low = q->fresh < q->cur.pos ? q->fresh : q->cur.pos;
  if (q->xf_len && !q->old.silent && q->old.pos < low)
    low = q->old.pos;
  const uint64_t keep = low > (uint64_t)q->hist ? low - (uint64_t)q->hist : 0;
  STORE(q->seam_r, q->seam_r);
  STORE(q->keep, keep);
  STORE(q->rd, q->cur.pos);
  POKE(q->n.pulled, q->own.pulled);
  POKE(q->n.silent, q->own.silent);
  POKE(q->n.filled, q->own.filled);
  POKE(q->n.gaps, q->own.gaps);
  POKE(q->n.repeats, q->own.repeats);
  POKE(q->n.cuts, q->own.cuts);
  POKE(q->n.seams, q->own.seams);
  POKE(q->n.starts, q->own.starts);
  POKE(q->n.trim_ppm, q->own.trim_ppm);
  POKE(q->n.state, q->own.state);
}

/* ---- any thread ---- */

double nax_queue_depth_ms(const nax_queue* q)
{
  const uint64_t w = PEEK(q->wr), r = PEEK(q->rd);
  return w > r ? (double)(w - r) * 1000.0 / q->cfg.in_rate : 0.0;
}

double nax_queue_delay_ms(const nax_queue* q)
{
  return q->rs.t ? q->rs.t->delay * 1000.0 / q->cfg.in_rate : 0.0;
}

nax_queue_counts nax_queue_counts_now(const nax_queue* q)
{
  nax_queue_counts c;
  c.pushed = PEEK(q->n.pushed);
  c.dropped = PEEK(q->n.dropped);
  c.pulled = PEEK(q->n.pulled);
  c.silent = PEEK(q->n.silent);
  c.filled = PEEK(q->n.filled);
  c.gaps = PEEK(q->n.gaps);
  c.repeats = PEEK(q->n.repeats);
  c.cuts = PEEK(q->n.cuts);
  c.seams = PEEK(q->n.seams);
  c.starts = PEEK(q->n.starts);
  c.trim_ppm = PEEK(q->n.trim_ppm);
  c.state = PEEK(q->n.state);
  return c;
}

int nax_queue_init(nax_queue* q, const nax_queue_config* cfg)
{
  if (!q || !cfg || !(cfg->in_rate >= 1000.0) || !(cfg->out_rate >= 1000.0) || cfg->target_ms <= 0 ||
      cfg->push_frames <= 0)
    return -1;
  const nax_resample_table* t = nax_resample_table_get(cfg->in_rate, cfg->out_rate);
  if (!t)
    return -1;
  memset(q, 0, sizeof(*q));
  q->cfg = *cfg;
  nax_resampler_reset(&q->rs, t);
  q->nominal = cfg->in_rate / cfg->out_rate;
  const double per_ms = cfg->in_rate / 1000.0;
  q->xfade = (int)lrint(XFADE_MS * per_ms);
  /* a piece is at most half the target (a short target gets short pieces), never under two crossfades; the search a
   * quarter of a piece at most */
  const double span_ms = (double)cfg->target_ms;
  double piece_ms = PIECE_MS < 0.5 * span_ms ? PIECE_MS : 0.5 * span_ms;
  piece_ms = piece_ms > 2.0 * XFADE_MS ? piece_ms : 2.0 * XFADE_MS;
  q->piece = (int)lrint(piece_ms * per_ms);
  q->search = (int)lrint((SEARCH_MS < 0.25 * piece_ms ? SEARCH_MS : 0.25 * piece_ms) * per_ms);
  q->hist = (int)lrint(HIST_MS * per_ms);
  const double span = cfg->target_ms * per_ms;
  /* the converter's own delay is inside the target, not added to it */
  q->target = span - t->delay;
  q->low = q->target - 0.25 * span;
  q->low_now = q->target - 0.5 * span;
  q->high = q->target + 0.375 * span;
  q->too_far = q->target + 2.0 * span;
  /* the target must hold a push and a crossfade on each side (whether it holds the game's bursts is the caller's
   * choice of target: handbook/app.md has what lower targets cost) */
  if (q->xfade > MAX_XFADE || q->target < cfg->push_frames + 2.0 * q->xfade ||
      q->too_far + q->hist + 4.0 * cfg->push_frames > NAX_QUEUE_CAP)
    return -1;
  q->mode = NAX_QUEUE_SILENT;
  q->cur.silent = 1;
  q->cur.gain = q->old.gain = 1.0f;
  q->own.state = q->n.state = NAX_QUEUE_SILENT;
  return 0;
}
