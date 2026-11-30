/* test_fifo.c: nax/fifo.h (Dolphin's MixerFifo) offline: the game's side pushing 5 ms lists on its clock, the device
 * pulling 10 ms periods on its own, the two clocks a little apart, a stall; the queue's rules counted.
 *   nax_test_fifo [-v]   (-v: a line per simulated second: queue depth, jumps, fills)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "nax/fifo.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 32000.0
#define LIST 160    /* the AX list: 5 ms at 32 kHz */
#define PERIOD 320  /* the device's period: 10 ms */
static int failures, verbose;
static nax_fifo fifo;

#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

typedef struct {
    nax_fifo_counts counts;
    double peak_after_stall;   /* the output's peak in the last 100 ms of the stall */
    double worst_error;        /* steady state: the largest difference from the input, delayed */
    size_t depth_min, depth_max;
} run_result;

static int16_t tone(uint64_t n) { return (int16_t)lrint(12000.0 * sin(2.0 * M_PI * 440.0 * (double)n / RATE)); }

/* seconds of simulated time: the producer's clock runs (1 + ppm_game / 1e6) fast against the device's; a stall: no
 * pushes from stall_at for stall_s (the frame loop held up), then on from where it was, as app_window.c's pace starts
 * again from now after a stall */
static run_result run(double seconds, double ppm_game, double stall_at, double stall_s)
{
    nax_fifo_init(&fifo, RATE, RATE, NAX_FIFO_BUFFER_MS, 1);
    run_result r;
    memset(&r, 0, sizeof r);
    r.depth_min = (size_t)-1;
    const double list_s = LIST / RATE / (1.0 + ppm_game / 1e6), period_s = PERIOD / RATE;
    double next_push = 0, next_pull = 0.003;   /* the device's periods a little out of phase with the lists */
    uint64_t pushed = 0;
    int16_t in[LIST * 2], out[PERIOD * 2];
    static int16_t history[1 << 16][2];        /* the input as pushed, by sample number (wrapped) */
    uint64_t out_n = 0;
    int last_second = -1;
    long delay = -1;                           /* the steady state's delay, found once */
    for (;;) {
        const int push_next = next_push <= next_pull;
        const double now = push_next ? next_push : next_pull;
        if (now >= seconds)
            break;
        if (push_next) {
            if (now >= stall_at && now < stall_at + stall_s) {
                next_push = stall_at + stall_s;
                continue;
            }
            for (int i = 0; i < LIST; i++) {
                in[2 * i] = tone(pushed), in[2 * i + 1] = (int16_t)-in[2 * i];
                history[pushed & 0xFFFF][0] = in[2 * i], history[pushed & 0xFFFF][1] = in[2 * i + 1];
                pushed++;
            }
            nax_fifo_push(&fifo, in, LIST);
            next_push += list_s;
            continue;
        }
        nax_fifo_pull(&fifo, out, PERIOD);
        const size_t depth = nax_fifo_depth(&fifo);
        if (now > 1.0) {
            r.depth_min = depth < r.depth_min ? depth : r.depth_min;
            r.depth_max = depth > r.depth_max ? depth : r.depth_max;
        }
        if (stall_s > 0 && now >= stall_at + stall_s - 0.1 && now < stall_at + stall_s)
            for (int i = 0; i < PERIOD * 2; i++)
                r.peak_after_stall = fmax(r.peak_after_stall, fabs((double)out[i]));
        /* steady state, equal clocks, no stall: the output is the input, delayed (found at 2 s, checked after) */
        if (ppm_game == 0 && stall_s == 0 && now > 2.0) {
            if (delay < 0) {
                double best = 1e30;
                for (long d = 0; d < 8192; d++) {
                    double e = 0;
                    for (int i = 0; i < PERIOD; i++) {
                        const uint64_t at = out_n + (uint64_t)i - (uint64_t)d;
                        e += fabs((double)out[2 * i] - history[at & 0xFFFF][0]);
                    }
                    if (e < best)
                        best = e, delay = d;
                }
            }
            for (int i = 0; i < PERIOD; i++) {
                const uint64_t at = out_n + (uint64_t)i - (uint64_t)delay;
                r.worst_error = fmax(r.worst_error, fabs((double)out[2 * i] - history[at & 0xFFFF][0]));
                r.worst_error = fmax(r.worst_error, fabs((double)out[2 * i + 1] - history[at & 0xFFFF][1]));
            }
        }
        out_n += PERIOD;
        next_pull += period_s;
        if (verbose && (int)now != last_second) {
            last_second = (int)now;
            const nax_fifo_counts c = nax_fifo_counts_now(&fifo);
            printf("  %3d s: depth %2zu granules (%.0f ms), jumps %u, fills %u, silent %u, drops %u\n", last_second, depth,
                   depth * 128 / RATE * 1000, c.jumps, c.fills, c.silent, c.drops);
        }
    }
    r.counts = nax_fifo_counts_now(&fifo);
    if (delay >= 0 && verbose)
        printf("  delay %ld samples (%.1f ms)\n", delay, delay / RATE * 1000);
    return r;
}

static void report(const char *name, const run_result *r)
{
    printf("%-34s jumps %4u  fills %4u  silent %4u  drops %u  depth %zu..%zu granules (%.0f..%.0f ms)", name, r->counts.jumps,
           r->counts.fills, r->counts.silent, r->counts.drops, r->depth_min, r->depth_max, r->depth_min * 128 / RATE * 1000,
           r->depth_max * 128 / RATE * 1000);
    if (r->worst_error > 0)
        printf("  worst error %.0f", r->worst_error);
    if (r->peak_after_stall > 0)
        printf("  stall's end peak %.0f", r->peak_after_stall);
    printf("\n");
}

int main(int argc, char **argv)
{
    verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    /* equal clocks: after the start's gap fills (the queue starts empty), nothing; the sound passes as it was pushed */
    run_result r = run(120, 0, 0, 0);
    report("equal clocks, 120 s", &r);
    CHECK(r.counts.jumps == 0, "jumps %u", r.counts.jumps);
    CHECK(r.counts.fills <= 4, "fills %u (only the start's)", r.counts.fills);
    CHECK(r.counts.drops == 0, "drops %u", r.counts.drops);
    CHECK(r.worst_error <= 64, "worst error %.0f of 12000 (the window's overlap: under 0.5%%)", r.worst_error);
    CHECK(r.depth_max <= 21, "depth %zu over the 80 ms target", r.depth_max);
    /* the game's clock 0.2% fast (far more than two quartz clocks differ): the queue grows to 80 ms, the pull jumps back
     * to half of it: 64 samples a second too many, ~36 ms (1152 samples) taken by each jump: ~6-7 in 120 s */
    r = run(120, 2000, 0, 0);
    report("game 2000 ppm fast, 120 s", &r);
    CHECK(r.counts.jumps >= 4 && r.counts.jumps <= 9, "jumps %u (expected ~6-7)", r.counts.jumps);
    CHECK(r.depth_max <= 21, "depth %zu over the 80 ms target", r.depth_max);
    CHECK(r.counts.drops == 0, "drops %u", r.counts.drops);
    /* 0.2% slow: the queue runs dry; each gap filled from the last granules (~36 ms back), which also takes the queue up */
    r = run(120, -2000, 0, 0);
    report("game 2000 ppm slow, 120 s", &r);
    CHECK(r.counts.jumps == 0, "jumps %u", r.counts.jumps);
    CHECK(r.counts.fills >= 4 && r.counts.fills <= 12, "fills %u (expected ~7)", r.counts.fills);
    /* a stall of 400 ms (a load): the last granules looped, fading out (the fade's 64 ms time constant): quiet by the
     * stall's last 100 ms; afterwards on as before */
    r = run(30, 0, 10.0, 0.4);
    report("equal clocks, a 400 ms stall at 10 s", &r);
    CHECK(r.peak_after_stall < 600, "peak %.0f in the stall's last 100 ms (expected faded out)", r.peak_after_stall);
    CHECK(r.counts.jumps == 0, "jumps %u", r.counts.jumps);
    /* not running (a hidden or paused game): silence, no loop */
    nax_fifo_init(&fifo, RATE, RATE, NAX_FIFO_BUFFER_MS, 1);
    nax_fifo_set_running(&fifo, 0);
    int16_t out[PERIOD * 2];
    nax_fifo_pull(&fifo, out, PERIOD);
    int quiet = 1;
    for (int i = 0; i < PERIOD * 2; i++)
        quiet &= out[i] == 0;
    CHECK(quiet && nax_fifo_counts_now(&fifo).fills == 0, "not running: silence and no fills");
    printf("%s\n", failures ? "test_fifo: FAILED" : "test_fifo: all passed");
    return failures != 0;
}
