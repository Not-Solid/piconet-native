/* sim_rules_lzss.c: the "som" module's LZSS decode (fn_1_1304C, decomp src/rel/main_rel/som/: a 4 KB ring, 12-bit
 * offsets, 4-bit lengths) in host C at the same place of the game's code (rule-sites-lzss.tsv), for decision 41: the
 * game's own decode read its stream one byte a call through fn_1_1361C, each call some 80 instructions of sim loads
 * (the stream ring's words are volatile: every read reloads the arena's base and checks the GX FIFO page), and the
 * boot's sound pack (frame 371) and a race start's (frame 1335) cost ~100 ms and ~50 ms of one game frame
 * (render1/load0.md rows d and k).
 *
 * The same bytes and the same memory: the ring's four words (lbl_1_bss_1800 +0x2328 read cursor, +0x232c next file
 * offset, +0x23b8 buffer toggle, +0x23bc read-done flag) take the values the game's reader gives them, in its order at
 * each refill, and the refills call the game's own functions with its arguments (fn_1_45B2C the length, DCInvalidate-
 * Range, fn_1_45964 the read with fn_1_1383C as its callback; the wait loop's four calls while the flag is 0, which
 * the native DVD layer never leaves, as its reads end within their call). Between refills nothing outside this file
 * runs, so the cursor lives in a local and is stored back at each refill and at the end. The output is written to
 * the game's destination byte by byte as its loop writes it; `size` is stored before the early return as there.
 * The window is zeroed whole (the game zeroes 0xFEE bytes and leaves its stack's 18 others; the compressor never reads
 * them before they are written: SIM_LZSS_CHECK=1 would show it).
 *
 * Switches (tests only): SIM_LZSS_CHECK=1 runs this decode, then puts the ring back as the game's entry left it and
 * runs the game's own (the same reads again from the file's start), and compares the output, its length, `size`, the
 * ring's words and both stream buffers' bytes; each call's numbers (input and output bytes, the reader calls, the
 * refills, both times) are taken by app_main.c's frame and logged "[lzss]". SIM_LZSS=game: the game's own decode only.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

extern void *fn_1_45B2C(void *data);
extern uint32_t fn_1_45964(void *file, void *buffer, uint32_t size, uint32_t offset, uint32_t callback);
extern void fn_1_1383C(void);
extern void DCInvalidateRange(void *addr, uint32_t len);
extern void fn_8000659C(void);
extern void fn_1_3308(void);
extern void fn_1_D3214(void);
extern void VIWaitForRetrace(void);

#define RING(off) (&SIM_REL(uint8_t, 6, 0x1800 + (off)))   /* lbl_1_bss_1800 + off */
#define CURSOR RING(0x2328)
#define NEXT RING(0x232c)
#define TOGGLE RING(0x23b8)
#define READY RING(0x23bc)
#define CHUNK (&SIM_REL(uint8_t, 5, 0x5184))                /* lbl_1_data_5184: a stream buffer's size */

enum { MODE_GAME, MODE_HOST, MODE_CHECK };
static int lzss_mode(void)
{
    static SIM_THREAD int mode = -1;
    if (mode < 0) {
        const char *c = getenv("SIM_LZSS_CHECK"), *g = getenv("SIM_LZSS");
        mode = c && c[0] == '1' ? MODE_CHECK : g && !strcmp(g, "game") ? MODE_GAME : MODE_HOST;
    }
    return mode;
}

static double now_s(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static uint32_t file_length(void *file) { return sim_guest(fn_1_45B2C(file)); }
static uint8_t *buffer_at(const uint8_t *buffers, uint32_t which) { return SIM_P(uint8_t, sim_ld32(buffers + 4u * which)); }

/* fn_1_1361C's refill at its first call (first) or at a cursor of 0: its loads and stores in its order */
static void refill(void *file, const uint8_t *buffers, int first)
{
    int32_t n = (int32_t)sim_ld32(CHUNK);
    if (first)
        sim_st8(TOGGLE, 0);
    if (sim_ld32(NEXT) + sim_ld32(CHUNK) > file_length(file))
        n = (int32_t)(((file_length(file) - sim_ld32(NEXT)) + 0x1fu) & ~0x1fu);
    if (!first)
        while ((int32_t)sim_ld32(READY) == 0) {
            fn_8000659C();
            fn_1_3308();
            fn_1_D3214();
            VIWaitForRetrace();
        }
    if (n > 0) {
        DCInvalidateRange(buffer_at(buffers, sim_ld8(TOGGLE)), sim_ld32(CHUNK));
        sim_st32(READY, 0);
        fn_1_45964(file, buffer_at(buffers, sim_ld8(TOGGLE)), (uint32_t)n, sim_ld32(NEXT), sim_fn_guest((sim_fn_any)fn_1_1383C));
    }
    sim_st32(NEXT, sim_ld32(NEXT) + sim_ld32(CHUNK));
    sim_st8(TOGGLE, (uint8_t)(1 - sim_ld8(TOGGLE)));
}

typedef struct {
    void *file;
    const uint8_t *buffers;
    const uint8_t *buf;   /* the toggle's buffer */
    uint32_t cursor, chunk, calls, refills;
    int started;
} reader;

/* fn_1_1361C: one byte */
static inline uint8_t read_byte(reader *r)
{
    r->calls++;
    if (__builtin_expect(!r->started || r->cursor == 0, 0)) {
        sim_st32(CURSOR, r->cursor);
        if (!r->started && sim_ld32(NEXT) == 0)
            refill(r->file, r->buffers, 1), r->refills++;
        r->started = 1;
        if (sim_ld32(CURSOR) == 0)
            refill(r->file, r->buffers, 0), r->refills++;
        r->chunk = sim_ld32(CHUNK);
        r->cursor = sim_ld32(CURSOR);
        r->buf = buffer_at(r->buffers, sim_ld8(TOGGLE));
    }
    const uint8_t c = r->buf[r->cursor];
    if (++r->cursor >= r->chunk)
        r->cursor = 0;
    return c;
}

typedef struct {
    uint32_t end, out, size, calls, refills;
    int early;
} result;

/* fn_1_1304C from its first reader call to the loop's end: 0 when it returned early (end or size 0) */
static int decode(void *file, const uint8_t *buffers, uint8_t *dst, uint32_t *size, result *res)
{
    reader r = {file, buffers, 0, 0, 0, 0, 0, 0};
    uint8_t h[8], window[0x1000];
    for (int i = 0; i < 8; i++)
        h[i] = read_byte(&r);
    const uint32_t end = ((uint32_t)h[0] | (uint32_t)h[1] << 8 | (uint32_t)h[2] << 16 | (uint32_t)h[3] << 24) + 8u;
    const uint32_t n = (uint32_t)h[4] | (uint32_t)h[5] << 8 | (uint32_t)h[6] << 16 | (uint32_t)h[7] << 24;
    sim_st32(size, n);
    res->end = end, res->size = n, res->out = 0;
    if (end == 0 || n == 0) {
        sim_st32(CURSOR, r.cursor);
        res->calls = r.calls, res->refills = r.refills, res->early = 1;
        return 0;
    }
    memset(window, 0, sizeof window);
    uint8_t *out = dst;
    uint32_t pos = 8, flags = 0, w = 0xfee;
    for (;;) {
        flags >>= 1;
        if ((flags & 0x100) == 0) {
            if (pos >= end)
                break;
            flags = read_byte(&r) | 0xff00u;
            pos++;
        }
        if (flags & 1) {
            if (pos >= end)
                break;
            const uint8_t c = read_byte(&r);
            *out++ = c;
            pos++;
            window[w] = c;
            w = (w + 1) & 0xfff;
        } else {
            if (pos >= end)
                break;
            uint32_t offset = read_byte(&r);
            if (pos + 1 >= end)
                break;
            uint32_t len = read_byte(&r);
            pos += 2;
            offset |= (len & 0xf0) << 4;
            len = (len & 0xf) + 2;
            for (uint32_t k = 0; k <= len; k++) {
                const uint8_t c = window[(offset + k) & 0xfff];
                *out++ = c;
                window[w] = c;
                w = (w + 1) & 0xfff;
            }
        }
    }
    sim_st32(CURSOR, r.cursor);
    res->out = (uint32_t)(out - dst), res->calls = r.calls, res->refills = r.refills, res->early = 0;
    return 1;
}

/* SIM_LZSS_CHECK's records, taken by the frame (app_main.c: no stdio in a step's objects) */
#define RECORDS 64
static SIM_THREAD double rec[RECORDS][10];
static SIM_THREAD uint32_t rec_n, rec_taken, calls_n;
static SIM_THREAD struct {
    int on;
    double host_s, t0;
    result res;
    uint8_t *out;
    uint8_t *bufs[2];
    uint32_t ring[4], chunk;
    uint32_t size;
} chk;

static void record(const result *res, double host_s, double game_s, int equal)
{
    if (rec_n - rec_taken >= RECORDS)
        return;
    double *v = rec[rec_n++ % RECORDS];
    v[0] = calls_n, v[1] = res->end, v[2] = res->out, v[3] = res->size, v[4] = res->calls, v[5] = res->refills;
    v[6] = host_s * 1e3, v[7] = game_s * 1e3, v[8] = equal, v[9] = res->early;
}
int sim_rule_lzss_take(double v[10])
{
    if (rec_taken == rec_n)
        return 0;
    memcpy(v, rec[rec_taken++ % RECORDS], sizeof rec[0]);
    return 1;
}

/* the site at fn_1_1304C's first reader call: 1 when the host decoded (the game's header and loop are skipped; *early
 * set when the game would have returned 0 there), 0 when the game's own code runs */
int sim_rule_lzss_site(void *file, void *buffers, uint8_t *dst, uint32_t *size, int32_t *early)
{
    const int mode = lzss_mode();
    calls_n++;
    if (chk.on) {   /* the one before returned early in both: nothing to compare but the host's numbers */
        record(&chk.res, chk.host_s, 0, -1);
        free(chk.out), free(chk.bufs[0]), free(chk.bufs[1]);
        chk.on = 0;
    }
    const uint32_t chunk = sim_ld32(CHUNK);
    if (mode == MODE_GAME || (uintptr_t)dst < SIM_LOW || chunk == 0 || !sim_ld32((uint8_t *)buffers) ||
        !sim_ld32((uint8_t *)buffers + 4))
        return 0;
    const uint32_t ready = sim_ld32(READY);
    result res;
    const double t0 = now_s();
    const int full = decode(file, buffers, dst, size, &res);
    const double host_s = now_s() - t0;
    if (mode == MODE_HOST) {
        if (!full)
            sim_st32(early, 1);
        return 1;
    }
    chk.on = 1, chk.res = res, chk.host_s = host_s, chk.chunk = chunk, chk.size = sim_ld32(size);
    chk.out = malloc(res.out ? res.out : 1), memcpy(chk.out, dst, res.out);
    for (int b = 0; b < 2; b++)
        chk.bufs[b] = malloc(chunk), memcpy(chk.bufs[b], buffer_at(buffers, (uint32_t)b), chunk);
    chk.ring[0] = sim_ld32(CURSOR), chk.ring[1] = sim_ld32(NEXT), chk.ring[2] = sim_ld8(TOGGLE), chk.ring[3] = sim_ld32(READY);
    /* back to the ring the game's entry left (fn_1_1304C stored the three zeros before its first reader call) */
    sim_st32(CURSOR, 0), sim_st32(NEXT, 0), sim_st8(TOGGLE, 0), sim_st32(READY, ready);
    chk.t0 = now_s();
    return 0;
}

/* the site after the game's loop (before fn_1_45850): SIM_LZSS_CHECK's comparison */
void sim_rule_lzss_check(uint8_t *dst, uint8_t *out, uint32_t size, void *buffers)
{
    if (!chk.on)
        return;
    const double game_s = now_s() - chk.t0;
    const uint32_t n = (uint32_t)(out - dst);
    int equal = n == chk.res.out && !memcmp(dst, chk.out, n) && size == chk.size &&
                sim_ld32(CURSOR) == chk.ring[0] && sim_ld32(NEXT) == chk.ring[1] && sim_ld8(TOGGLE) == chk.ring[2] &&
                sim_ld32(READY) == chk.ring[3];
    for (int b = 0; b < 2; b++)
        equal = equal && !memcmp(buffer_at(buffers, (uint32_t)b), chk.bufs[b], chk.chunk);
    record(&chk.res, chk.host_s, game_s, equal);
    free(chk.out), free(chk.bufs[0]), free(chk.bufs[1]);
    chk.on = 0;
}
